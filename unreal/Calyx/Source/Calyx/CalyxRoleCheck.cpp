#include "CalyxRoleCheck.h"

#if WITH_EDITOR

#include "BellowBull.h"
#include "BellowBullRules.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxGear.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileTypes.h"
#include "CalyxSupportComponent.h"
#include "CalyxWeaponData.h"
#include "CalyxWeaponKind.h"
#include "CalyxWorld.h"
#include "HuntClientGroup.h"
#include "HuntPlayerComponent.h"
#include "WeaverWorkshop.h"

#include "AssetCompilingManager.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "GameFramework/PlayerInput.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace CalyxRoleCheck
{
namespace
{
	// =========================================================================
	// Role Roster & Controlled Setup Constants (4- or 5-world isolated loopback)
	// =========================================================================

	constexpr int32 MaxRoleCount = 5;
	constexpr int32 RoleVanguard = 1; // Slot 1: Arc-Spear + Kinetic Shield (default Spear/Bow)
	constexpr int32 RoleBruiser  = 2; // Slot 2: Shock-Maul (all 4 Maul skills)
	constexpr int32 RoleRanger   = 3; // Slot 3: Hunter Bow (genuine Q swap from starter Spear -> Bow)
	constexpr int32 RoleMender   = 4; // Slot 4: Mender's Staff (Circle, Purge, Mark, HealBeam, Beacon)
	constexpr int32 RoleCaster   = 5; // Slot 5: Pulse Staff (all 4 Pulse skills: Blaze, Tether, Nova, Beam)

	constexpr double OnboardingTimeoutSec = 60.0;
	constexpr double ArmorySetupTimeoutSec = 75.0;
	constexpr double FightTimeoutSec = 145.0;
	constexpr double ServerMaxDurationSec = 205.0;
	constexpr double PostKillClaimMaxWaitSec = 19.0; // Strictly < BellowBullRules::ResetDelaySec (25.0s)
	constexpr double RpcRetryIntervalSec = 1.25;
	constexpr double SeatSettleSec = 0.40;
	constexpr float HoldDpsCapSec = 38.0f;

	// Foundry combat floor clamps (inside 2900 cm yard & outside safe arrival alcove <= -1820 X).
	constexpr float CombatFloorRadiusCm = 2150.f;
	constexpr float SafeAlcoveMinFightX = -1580.f;

	// Non-overlapping Sunreach workshop terrace offsets (matching CalyxProfileComponent CampRestoreOffsets,
	// all <= 220 cm from WeaverLoomPosition(), well inside 500 cm AtCamp()).
	const FVector2D CampOffsets[MaxRoleCount] = {
		FVector2D(0.0, 0.0),
		FVector2D(70.0, 105.0),
		FVector2D(0.0, 185.0),
		FVector2D(100.0, 185.0),
		FVector2D(-60.0, 110.0),
	};

	struct FRoleSpec
	{
		int32 Role;
		const TCHAR* Name;
		const TCHAR* Tag;
		ECalyxWeapon Primary;
		ECalyxWeapon Secondary;
		ECalyxWeapon CombatWeapon;
		bool bNeedsArmoryCall;
		int32 ExpectedItemsAfterArmory;
	};

	constexpr FRoleSpec RoleSpecs[MaxRoleCount] = {
		{ RoleVanguard, TEXT("Bram Vanguard"), TEXT("vanguard"), ECalyxWeapon::Spear,  ECalyxWeapon::Bow, ECalyxWeapon::Spear,  false, 8 },
		{ RoleBruiser,  TEXT("Korr Bruiser"),  TEXT("bruiser"),  ECalyxWeapon::Maul,   ECalyxWeapon::Bow, ECalyxWeapon::Maul,   true,  9 },
		{ RoleRanger,   TEXT("Vex Ranger"),    TEXT("ranger"),   ECalyxWeapon::Spear,  ECalyxWeapon::Bow, ECalyxWeapon::Bow,    false, 8 },
		{ RoleMender,   TEXT("Sera Mender"),   TEXT("mender"),   ECalyxWeapon::Mender, ECalyxWeapon::Bow, ECalyxWeapon::Mender, true,  9 },
		{ RoleCaster,   TEXT("Nyx Caster"),    TEXT("caster"),   ECalyxWeapon::Pulse,  ECalyxWeapon::Bow, ECalyxWeapon::Pulse,  true,  9 },
	};

	bool UsesIsolatedTestProfiles()
	{
		const TCHAR* Args = FCommandLine::Get();
		FString Id;
		if (!FParse::Param(Args, TEXT("CalyxProfiles")) || !FParse::Param(Args, TEXT("CalyxLocalGuests"))
			|| !FParse::Value(Args, TEXT("CalyxProfileTest="), Id) || Id.Len() < 4 || Id.Len() > 40) return false;
		for (TCHAR C : Id)
		{
			if (C > 127 || !FChar::IsAlnum(C)) return false;
		}
		return true;
	}

	int32 ParseConfiguredRoleCount()
	{
		int32 Count = MaxRoleCount;
		if (FParse::Value(FCommandLine::Get(), TEXT("CalyxRolePlayers="), Count))
		{
			return FMath::Clamp(Count, 4, MaxRoleCount);
		}
		int32 Extra = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("CalyxRoleExtra="), Extra))
		{
			return FMath::Clamp(Extra + 1, 4, MaxRoleCount);
		}
		return MaxRoleCount;
	}

	const FRoleSpec& SpecForRole(int32 Role)
	{
		return RoleSpecs[FMath::Clamp(Role, 1, MaxRoleCount) - 1];
	}

	FCalLook MakeLookForRole(int32 Role)
	{
		const int32 Idx = FMath::Clamp(Role - 1, 0, MaxRoleCount - 1);
		FCalLook Look;
		Look.Build = static_cast<uint8>(Idx % 3);
		Look.Face = static_cast<uint8>(Idx % 5);
		Look.Tone = static_cast<uint8>((Idx * 2) % 7);
		Look.Style = static_cast<uint8>(Idx % 5);
		Look.Hair = static_cast<uint8>((Idx * 2 + 1) % 9);
		Look.Iris = static_cast<uint8>(Idx % 6);
		Look.Freckles = static_cast<uint8>(Idx % 3);
		Look.Mark = static_cast<uint8>(Idx % 5);
		Look.Pigment = static_cast<uint8>(Idx % 4);
		Look.Dye = static_cast<uint8>((Idx * 2) % 8);
		Look.bHideHelmet = false;
		return Look;
	}

	/**
	 * Controlled Foundry staging transforms outside Bull's 1050 cm auto-aggro radius and outside
	 * the safe arrival alcove. Vanguard starts EAST of Boss Home (+500, 0) while Bruiser, Ranger,
	 * Mender, and Pulse Caster start WEST so the tank pulls and turns Cone sweeps away from all allies.
	 */
	FTransform FoundryStageTransform(int32 Role, const FVector& ArenaCenter)
	{
		FVector LocalOffset;
		switch (Role)
		{
		case RoleVanguard: LocalOffset = FVector(1620.0, 0.0, 95.0);     break; // 1120 cm east of Bull
		case RoleBruiser:  LocalOffset = FVector(-640.0, -240.0, 95.0);  break; // 1165 cm west-SW of Bull
		case RoleRanger:   LocalOffset = FVector(-760.0, 360.0, 95.0);   break; // 1310 cm west-NW of Bull
		case RoleMender:   LocalOffset = FVector(-640.0, 180.0, 95.0);   break; // 1154 cm west-NW of Bull
		case RoleCaster:
		default:           LocalOffset = FVector(-780.0, -360.0, 95.0);  break; // 1330 cm west-SW of Bull
		}
		const FVector WorldPos = ArenaCenter + LocalOffset;
		const FVector BossHome = ArenaCenter + BellowBullRules::HomeOffset();
		FRotator Facing = (BossHome - WorldPos).Rotation();
		Facing.Pitch = 0.f;
		Facing.Roll = 0.f;
		return FTransform(Facing, WorldPos);
	}

	int32 ParseClientRole()
	{
		int32 Role = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("CalyxRoleCheckRole="), Role) && Role >= 1 && Role <= MaxRoleCount)
		{
			return Role;
		}
		return 0;
	}

	bool IsGroupedClientMode()
	{
		return FParse::Param(FCommandLine::Get(), TEXT("CalyxRoleGroup"))
			&& FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))
			&& !IsRunningDedicatedServer();
	}

	FString EscapeJson(const FString& In)
	{
		FString Out;
		Out.Reserve(In.Len());
		for (const TCHAR Ch : In)
		{
			if (Ch == TEXT('"') || Ch == TEXT('\\') || Ch < 32)
			{
				Out.AppendChar(TEXT('_'));
			}
			else
			{
				Out.AppendChar(Ch);
			}
		}
		return Out;
	}

	const TCHAR* StepName(ECalProfileStep Step)
	{
		switch (Step)
		{
		case ECalProfileStep::Guest:   return TEXT("Guest");
		case ECalProfileStep::Choose:  return TEXT("Choose");
		case ECalProfileStep::Loading: return TEXT("Loading");
		case ECalProfileStep::Create:  return TEXT("Create");
		case ECalProfileStep::Ready:   return TEXT("Ready");
		case ECalProfileStep::Playing: return TEXT("Playing");
		case ECalProfileStep::Failed:  return TEXT("Failed");
		default:                       return TEXT("Unknown");
		}
	}

	ABellowBull* FindBull(const UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}
		for (TActorIterator<ABellowBull> It(World); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed())
			{
				return *It;
			}
		}
		return nullptr;
	}

	FString ResolveStableGuestId(const ACalyxCharacter* Player)
	{
		if (!IsValid(Player))
		{
			return FString();
		}
		const FString Id = Player->HuntGuestId();
		return !Id.IsEmpty() ? Id : FString::Printf(TEXT("seat:%u"), static_cast<uint32>(Player->Seat));
	}

	bool IsPulseAction(ECalAction Action)
	{
		return Action == ECalAction::PulseBolt
			|| Action == ECalAction::PulseLob
			|| Action == ECalAction::Blaze
			|| Action == ECalAction::Tether
			|| Action == ECalAction::Nova
			|| Action == ECalAction::Beam;
	}

	bool IsBowAction(ECalAction Action)
	{
		return CalyxWeapons::IsBow(Action);
	}

	FVector ClampToCombatFloor(const FVector& Point, const FVector& ArenaCenter)
	{
		FVector Local = Point - ArenaCenter;
		Local.Z = 0.0;
		const double Dist = Local.Size2D();
		if (Dist > static_cast<double>(CombatFloorRadiusCm) && Dist > 1.0)
		{
			Local *= (static_cast<double>(CombatFloorRadiusCm) / Dist);
		}
		if (Local.X < static_cast<double>(SafeAlcoveMinFightX))
		{
			Local.X = static_cast<double>(SafeAlcoveMinFightX);
		}
		return FVector(ArenaCenter.X + Local.X, ArenaCenter.Y + Local.Y, ArenaCenter.Z);
	}

	/**
	 * Dynamic East-ish tank axis relative to BullPos so Vanguard always has standing room inside
	 * the 2150 cm combat floor even if the Bull moves toward the east rim.
	 */
	FVector ComputeTankAxis2D(const FVector& BullPos, const FVector& ArenaCenter)
	{
		const FVector Local = BullPos - ArenaCenter;
		if (Local.X > 1550.0)
		{
			return FVector(0.5, Local.Y >= 0.0 ? -0.866 : 0.866, 0.0).GetSafeNormal2D();
		}
		return FVector(1.0, 0.0, 0.0);
	}

	void ResetAndPlacePawn(ACalyxCharacter* Char, const FTransform& At, float ViewPitchDeg)
	{
		if (!IsValid(Char))
		{
			return;
		}
		Char->SetSprinting(false);
		Char->SetAiming(false);
		Char->StopJumping();
		if (Char->Combat)
		{
			Char->Combat->ServerResetCombat();
		}
		if (Char->Support)
		{
			Char->Support->ResetState();
		}
		if (Char->Hunt)
		{
			Char->Hunt->ServerCancelRescue(TEXT("rolecheck_stage"));
		}
		if (UCharacterMovementComponent* Move = Char->GetCharacterMovement())
		{
			Move->StopMovementImmediately();
			Move->DefaultLandMovementMode = MOVE_Walking;
			Move->SetMovementMode(MOVE_Walking);
		}
		Char->SetActorLocationAndRotation(
			At.GetLocation(),
			At.Rotator(),
			false,
			nullptr,
			ETeleportType::TeleportPhysics);
		if (UCharacterMovementComponent* Move = Char->GetCharacterMovement())
		{
			Move->StopMovementImmediately();
		}
		if (AController* PC = Char->GetController())
		{
			FRotator View = At.Rotator();
			View.Pitch = ViewPitchDeg;
			View.Roll = 0.f;
			PC->SetControlRotation(View);
			PC->ClientSetRotation(View);
		}
		Char->ForceNetUpdate();
	}

	// =========================================================================
	// Genuine Controller Input Helpers (InputKey -> PostProcessInput pipeline)
	// =========================================================================

	FViewport* GetViewportPtr()
	{
		return (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->Viewport : nullptr;
	}

	void InjectKey(ACalyxController* Controller, const FKey& Key, bool bDown)
	{
		const FInputKeyEventArgs Args(
			GetViewportPtr(),
			UInputDeviceLibrary::GetDefaultInputDevice(),
			Key,
			bDown ? IE_Pressed : IE_Released,
			bDown ? 1.f : 0.f,
			false,
			FPlatformTime::Cycles64());
		Controller->InputKey(Args);
	}

	void InjectMouse(ACalyxController* Controller, float DeltaX, float DeltaY, float Dt)
	{
		FViewport* VP = GetViewportPtr();
		const FInputDeviceId Dev = UInputDeviceLibrary::GetDefaultInputDevice();
		const uint64 Cycles = FPlatformTime::Cycles64();
		if (FMath::Abs(DeltaX) > KINDA_SMALL_NUMBER)
		{
			Controller->InputKey(FInputKeyEventArgs(VP, Dev, EKeys::MouseX, DeltaX, Dt, 1, Cycles));
		}
		if (FMath::Abs(DeltaY) > KINDA_SMALL_NUMBER)
		{
			Controller->InputKey(FInputKeyEventArgs(VP, Dev, EKeys::MouseY, DeltaY, Dt, 1, Cycles));
		}
	}

	struct FInputTracker
	{
		TMap<FKey, bool> HeldKeys;
		TArray<FKey> PendingRelease;

		void Hold(ACalyxController* PC, const FKey& Key, bool bDown)
		{
			bool& bWasDown = HeldKeys.FindOrAdd(Key, false);
			if (bWasDown == bDown)
			{
				return;
			}
			bWasDown = bDown;
			InjectKey(PC, Key, bDown);
		}

		void Tap(ACalyxController* PC, const FKey& Key)
		{
			Hold(PC, Key, true);
			PendingRelease.AddUnique(Key);
		}

		void ReleasePending(ACalyxController* PC)
		{
			for (const FKey& Key : PendingRelease)
			{
				Hold(PC, Key, false);
			}
			PendingRelease.Reset();
		}

		void ReleaseAll(ACalyxController* PC)
		{
			TArray<FKey> ToRelease;
			for (const TPair<FKey, bool>& Pair : HeldKeys)
			{
				if (Pair.Value)
				{
					ToRelease.Add(Pair.Key);
				}
			}
			for (const FKey& Key : ToRelease)
			{
				Hold(PC, Key, false);
			}
			PendingRelease.Reset();
		}
	};

	/** Drives camera purely via MouseX/MouseY matching CalyxStrikes.cpp sight line. */
	void AimAtPoint(
		ACalyxController* Controller,
		const ACalyxCharacter* Me,
		const FVector& TargetWorld,
		float Dt,
		bool bUseOverShoulderRay,
		float& OutAbsYawErr,
		float& OutAbsPitchErr)
	{
		const FRotator View = Controller->GetControlRotation();
		FVector RayOrigin = Me->GetActorLocation() + FVector(0.f, 0.f, 52.f);
		if (bUseOverShoulderRay)
		{
			const FRotationMatrix ViewM(View);
			RayOrigin = Me->GetActorLocation() + FVector(0.f, 0.f, 55.f)
				+ ViewM.GetUnitAxis(EAxis::Y) * 48.f
				+ ViewM.GetUnitAxis(EAxis::Z) * 22.f;
		}

		FRotator Want = (TargetWorld - RayOrigin).Rotation();
		Want.Pitch = FMath::Clamp(FRotator::NormalizeAxis(Want.Pitch), -52.f, 38.f);

		const float DYaw = FRotator::NormalizeAxis(Want.Yaw - View.Yaw);
		const float DPitch = FRotator::NormalizeAxis(Want.Pitch - View.Pitch);
		OutAbsYawErr = FMath::Abs(DYaw);
		OutAbsPitchErr = FMath::Abs(DPitch);

		float SensX = 0.07f;
		float SensY = 0.07f;
		if (Controller->PlayerInput)
		{
			const float SX = Controller->PlayerInput->GetMouseSensitivityX();
			const float SY = Controller->PlayerInput->GetMouseSensitivityY();
			if (SX > 0.001f) SensX = SX;
			if (SY > 0.001f) SensY = SY;
		}

		const float AimScale = Me->bAiming ? 0.6f : 1.f;
		const float Gain = FMath::Clamp(Dt * 13.f, 0.18f, 0.52f);
		constexpr float MaxStepDeg = 32.f;
		const float StepYaw = FMath::Clamp(DYaw * Gain, -MaxStepDeg, MaxStepDeg);
		const float StepPitch = FMath::Clamp(DPitch * Gain, -MaxStepDeg, MaxStepDeg);

		const float RawX = StepYaw / (SensX * 2.5f * AimScale);
		const float RawY = StepPitch / (SensY * 2.5f * AimScale);
		InjectMouse(Controller, RawX, RawY, Dt);
	}

	void SteerWithWASD(ACalyxController* Controller, FInputTracker& Input, const FVector& DesiredMoveDir2D)
	{
		if (DesiredMoveDir2D.SizeSquared2D() < 0.04f)
		{
			Input.Hold(Controller, EKeys::W, false);
			Input.Hold(Controller, EKeys::S, false);
			Input.Hold(Controller, EKeys::A, false);
			Input.Hold(Controller, EKeys::D, false);
			return;
		}
		const FVector Dir = DesiredMoveDir2D.GetSafeNormal2D();
		const FRotator Flat(0.f, Controller->GetControlRotation().Yaw, 0.f);
		const FVector FlatFwd = Flat.RotateVector(FVector::ForwardVector);
		const FVector FlatRight = Flat.RotateVector(FVector::RightVector);

		const float F = FVector::DotProduct(Dir, FlatFwd);
		const float R = FVector::DotProduct(Dir, FlatRight);
		Input.Hold(Controller, EKeys::W, F > 0.25f);
		Input.Hold(Controller, EKeys::S, F < -0.25f);
		Input.Hold(Controller, EKeys::D, R > 0.25f);
		Input.Hold(Controller, EKeys::A, R < -0.25f);
	}

	// =========================================================================
	// Authoritative Server Coordinator & Part 8 Invariant Monitor
	// =========================================================================

	struct FServerRoleTrack
	{
		TWeakObjectPtr<ACalyxCharacter> Char;
		bool bCampStaged = false;
		bool bArmoryVerified = false;
		bool bMasteryDone = false;
		double NextMasteryCallAt = 0.0;

		int32 PrevHp = UHuntPlayerComponent::MaxHp;
		bool bPrevBurning = false;
		uint8 PrevCleanseSerial = 0;
		ECalAction PrevAction = ECalAction::None;
		ECalyxWeapon PrevWeapon = ECalyxWeapon::Spear;
		int32 WeaponSwapCount = 0;
		int32 MaxChargeSeen = 0;
		bool bClaimed = false;
	};

	struct FServerRunner
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<ABellowBull> Bull;
		int32 NumRoles = MaxRoleCount;
		bool bInitialized = false;
		bool bFightStaged = false;
		bool bFinished = false;
		bool bServerPassed = false;
		double StartWall = 0.0;
		double FinishedWall = 0.0;
		double FightStartedAt = -1.0;
		double KillWall = -1.0;
		double NextAggroSampleAt = 0.0;
		double NextAggroLogAt = 0.0;

		FServerRoleTrack Roles[MaxRoleCount];

		// Real combat & role observations
		uint32 LastBullHitSerial = 0;
		uint8 LastConeSerial = 0;
		uint8 LastMenderPurgeSerial = 0;
		uint8 LastMenderBeaconSerial = 0;
		bool bPendingMarkDamageCheck = false;
		int32 BullHpBeforeMark = 0;

		// Tank / threat / cone turn-away
		int32 EngagedSamples = 0;
		int32 VanguardAggroSamples = 0;
		float VanguardMaxThreatRatio = 0.f;
		float MenderMaxThreatRatio = 0.f;
		bool bSawVanguardGuard = false;
		bool bSawVanguardGuardChargeGain = false;
		bool bSawVanguardTaunt = false;
		bool bSawVanguardLunge = false;
		bool bSawVanguardSlam = false;
		bool bSawVanguardDome = false;
		int32 ConeCastsObserved = 0;
		int32 ConeTurnedAwayCount = 0;

		// Bruiser / Maul (all 4 skills)
		bool bSawMaulOverdrive = false;
		bool bSawMaulCleaveAction = false;
		bool bSawMaulWhirlwindAction = false;
		bool bSawMaulLeapAction = false;
		bool bSawMaulSwingOrSmash = false;
		bool bSawBullExposed = false;

		// Ranger / Bow (genuine Q swap Spear -> Bow + weakpoint/marked hits)
		bool bSawRangerSwappedToBow = false;
		int32 RangerBowHitsOnBull = 0;
		int32 RangerMarkedWeakHitsOnBull = 0;

		// Mender / Support & Mark
		bool bSawMarkCast = false;
		bool bMarkDealtZeroDamage = true;
		bool bSawMarkAllAllies = false;
		bool bSawCircleDeployed = false;
		bool bSawHealBeamConnected = false;
		bool bSawPurgeCast = false;
		bool bSawBeaconCast = false;
		bool bSawBeaconShieldOnAlly = false;
		bool bSawBurn = false;
		bool bSawBurnCleansed = false;
		FString BurnSource = TEXT("none");
		FString InjurySource = TEXT("none");
		int32 ObservedAllyHpRestored = 0;
		bool bSawMenderHealingThreat = false;

		// Pulse Caster (Role 5 when NumRoles >= 5: all 4 skills + elemental reactions)
		bool bSawPulseBlazeAction = false;
		bool bSawPulseTetherAction = false;
		bool bSawPulseNovaAction = false;
		bool bSawPulseBeamAction = false;
		bool bSawPulseBasicOrLob = false;
		bool bSawBullBrittle = false;
		bool bSawBullShocked = false;
		int32 PulseServerHitsOnBull = 0;
		int32 PulseBlazeServerHits = 0;
		int32 PulseTetherServerHits = 0;
		int32 PulseNovaServerHits = 0;
		int32 PulseBeamServerHits = 0;
		int32 CasterContributionAtKill = 0;

		// Kill & claim outcomes
		bool bSawKill = false;
		uint8 KillBrokenMask = 0;
		int32 MenderContributionAtKill = -1;
		bool bMenderEarnedSalvageAtKill = false;

		void Reset(UWorld* InWorld, int32 InNumRoles)
		{
			*this = FServerRunner();
			World = InWorld;
			NumRoles = FMath::Clamp(InNumRoles, 4, MaxRoleCount);
			bInitialized = true;
			StartWall = FPlatformTime::Seconds();
		}

		ACalyxCharacter* GetRoleChar(int32 Role) const
		{
			if (Role < 1 || Role > NumRoles) return nullptr;
			ACalyxCharacter* C = Roles[Role - 1].Char.Get();
			return (IsValid(C) && !C->IsActorBeingDestroyed()) ? C : nullptr;
		}

		void FailServer(const FString& Reason)
		{
			if (bFinished) return;
			bFinished = true;
			bServerPassed = false;
			FinishedWall = FPlatformTime::Seconds();
			UE_LOG(LogCalyx, Error, TEXT("ROLECHECK SERVER FAIL %s"), *Reason);
			FCalyxTelemetry::Event(World.Get(), TEXT("role_server_result"), FString::Printf(
				TEXT("\"pass\":0,\"roles\":%d,\"reason\":\"%s\""), NumRoles, *EscapeJson(Reason)));
		}

		void BindPlayers(UWorld* InWorld)
		{
			for (TActorIterator<ACalyxCharacter> It(InWorld); It; ++It)
			{
				ACalyxCharacter* C = *It;
				if (!IsValid(C) || C->IsActorBeingDestroyed() || !C->Profile || !C->Profile->Playing())
				{
					continue;
				}
				const int32 Slot = C->Profile->LocalSlot();
				if (Slot >= 1 && Slot <= NumRoles)
				{
					Roles[Slot - 1].Char = C;
				}
			}
		}

		bool VerifyArmoryState(int32 Role, const ACalyxCharacter& C, FString& OutErr) const
		{
			const FRoleSpec& Spec = SpecForRole(Role);
			const FCalOutfit& Worn = C.Profile->Worn();
			const FCalProgress& Prog = C.Profile->Progress();
			if (!Worn.bActive || Worn.Primary != Spec.Primary || Worn.Secondary != Spec.Secondary)
			{
				OutErr = FString::Printf(TEXT("role=%d outfit pair=%d/%d want=%d/%d"),
					Role, static_cast<int32>(Worn.Primary), static_cast<int32>(Worn.Secondary),
					static_cast<int32>(Spec.Primary), static_cast<int32>(Spec.Secondary));
				return false;
			}
			if (C.Weapon != Spec.Primary)
			{
				OutErr = FString::Printf(TEXT("role=%d active weapon=%d want=%d"),
					Role, static_cast<int32>(C.Weapon), static_cast<int32>(Spec.Primary));
				return false;
			}
			if (Prog.Items.Num() != Spec.ExpectedItemsAfterArmory)
			{
				OutErr = FString::Printf(TEXT("role=%d itemCount=%d want=%d"),
					Role, Prog.Items.Num(), Spec.ExpectedItemsAfterArmory);
				return false;
			}
			// Verify no lost or duplicated starter ArcSpear when replaced by Maul/Mender/Pulse.
			if (Spec.bNeedsArmoryCall)
			{
				int32 BagSpearCount = 0;
				int32 EquippedNewCount = 0;
				const ECalItem NewKind = CalyxGear::WeaponKind(Spec.Primary);
				for (const FCalItemRow& Row : Prog.Items)
				{
					if (Row.Kind == ECalItem::ArcSpear && Row.Equipped == ECalSlot::None)
					{
						++BagSpearCount;
					}
					if (Row.Kind == NewKind && Row.Equipped == ECalSlot::Primary)
					{
						++EquippedNewCount;
					}
				}
				if (BagSpearCount != 1 || EquippedNewCount != 1)
				{
					OutErr = FString::Printf(TEXT("role=%d bagSpears=%d equippedNew=%d"),
						Role, BagSpearCount, EquippedNewCount);
					return false;
				}
			}
			return true;
		}

		void TickSetupPhase(UWorld* InWorld, double NowWall)
		{
			if ((NowWall - StartWall) > ArmorySetupTimeoutSec)
			{
				FString Status;
				for (int32 R = 1; R <= NumRoles; ++R)
				{
					const ACalyxCharacter* C = GetRoleChar(R);
					const FServerRoleTrack& T = Roles[R - 1];
					Status += FString::Printf(TEXT("[R%d:char=%d camp=%d arm=%d mas=%d busy=%d w=%d] "),
						R, C ? 1 : 0, T.bCampStaged ? 1 : 0, T.bArmoryVerified ? 1 : 0, T.bMasteryDone ? 1 : 0,
						(C && C->Profile && C->Profile->Busy()) ? 1 : 0, C ? static_cast<int32>(C->Weapon) : -1);
				}
				FailServer(FString::Printf(TEXT("armory_mastery_setup_timeout %s"), *Status));
				return;
			}

			int32 ReadyRoles = 0;
			const FVector Loom = WeaverLoomPosition();

			for (int32 Role = 1; Role <= NumRoles; ++Role)
			{
				ACalyxCharacter* C = GetRoleChar(Role);
				if (!C || !C->Profile || !C->Profile->Playing())
				{
					continue;
				}
				FServerRoleTrack& Track = Roles[Role - 1];
				const FRoleSpec& Spec = SpecForRole(Role);

				// 1. Controlled camp setup at WeaverLoomPosition() so real AtCamp() passes for ServerSetWeaponSlot.
				if (!Track.bCampStaged)
				{
					float HalfHeight = 88.f;
					if (const UCapsuleComponent* Cap = C->GetCapsuleComponent())
					{
						HalfHeight = FMath::Max(20.f, Cap->GetScaledCapsuleHalfHeight());
					}
					const FVector2D Off = CampOffsets[Role - 1];
					const FVector CampPos(Loom.X + Off.X, Loom.Y + Off.Y, Loom.Z + HalfHeight + 2.0);
					ResetAndPlacePawn(C, FTransform(FRotator(0.f, -90.f, 0.f), CampPos), -4.f);
					Track.bCampStaged = true;
					FCalyxTelemetry::Event(InWorld, TEXT("role_camp_staged"), FString::Printf(
						TEXT("\"role\":%d,\"slot\":%d,\"atCamp\":%d"), Role, Role, C->Profile->AtCamp() ? 1 : 0));
					UE_LOG(LogCalyx, Display, TEXT("ROLECHECK SERVER MILESTONE camp_staged role=%d slot=%d atCamp=%d"),
						Role, Role, C->Profile->AtCamp() ? 1 : 0);
				}

				if (C->Profile->Busy())
				{
					continue;
				}

				// 2. Wait for real client ServerSetWeaponSlot armory commit on Roles 2, 4, 5 (Roles 1 & 3 keep starter Spear/Bow).
				if (!Track.bArmoryVerified)
				{
					if (C->Profile->Worn().Primary == Spec.Primary && C->Profile->Worn().Secondary == Spec.Secondary)
					{
						FString Err;
						if (!VerifyArmoryState(Role, *C, Err))
						{
							FailServer(FString::Printf(TEXT("armory_invariant_failed %s"), *Err));
							return;
						}
						Track.bArmoryVerified = true;
						FCalyxTelemetry::Event(InWorld, TEXT("role_armory_ok"), FString::Printf(
							TEXT("\"role\":%d,\"slot\":%d,\"primary\":%d,\"secondary\":%d,\"active\":%d,\"items\":%d,\"rev\":%d"),
							Role, Role, static_cast<int32>(Spec.Primary), static_cast<int32>(Spec.Secondary),
							static_cast<int32>(C->Weapon), C->Profile->Progress().Items.Num(), C->Profile->Progress().Revision));
						UE_LOG(LogCalyx, Display, TEXT("ROLECHECK SERVER MILESTONE armory_ok role=%d pair=%s/%s items=%d rev=%d"),
							Role, CalyxRoster::Label(Spec.Primary), CalyxRoster::Label(Spec.Secondary),
							C->Profile->Progress().Items.Num(), C->Profile->Progress().Revision);
					}
					continue;
				}

				// 3. Unlock Mastery Lv 2 via editor-only ServerSetMasteryForTest so all 4 skills are legally unlocked.
				if (!Track.bMasteryDone)
				{
					const int32 TargetXp = CalyxGear::MasteryXP(2);
					const ECalyxWeapon CombatWep = Spec.CombatWeapon;
					const int32 HaveXp = CalyxGear::WeaponXP(C->Profile->Progress(), CombatWep);
					if (HaveXp < TargetXp)
					{
						if (NowWall >= Track.NextMasteryCallAt)
						{
							Track.NextMasteryCallAt = NowWall + 1.0;
							if (!C->Profile->ServerSetMasteryForTest(CombatWep, TargetXp))
							{
								FailServer(FString::Printf(TEXT("ServerSetMasteryForTest_rejected role=%d weapon=%d"),
									Role, static_cast<int32>(CombatWep)));
								return;
							}
						}
						continue;
					}

					if (!C->Profile->AllowsSkill(CombatWep, 3))
					{
						FailServer(FString::Printf(TEXT("mastery_did_not_unlock_slot3 role=%d weapon=%d"),
							Role, static_cast<int32>(CombatWep)));
						return;
					}
					Track.bMasteryDone = true;
					UE_LOG(LogCalyx, Display, TEXT("ROLECHECK SERVER MILESTONE mastery_unlocked role=%d weapon=%s xp=%d"),
						Role, CalyxRoster::Label(CombatWep), CalyxGear::WeaponXP(C->Profile->Progress(), CombatWep));
				}

				++ReadyRoles;
			}

			// 4. All configured Seekers ready -> stage around Redrock Foundry Boss Home and release GoTime!
			if (ReadyRoles == NumRoles)
			{
				ABellowBull* ActiveBull = Bull.Get();
				if (!IsValid(ActiveBull) || ActiveBull->IsActorBeingDestroyed())
				{
					SpawnTestBoss(InWorld);
					ActiveBull = FindBull(InWorld);
					Bull = ActiveBull;
				}
				if (!IsValid(ActiveBull) || ActiveBull->IsDead())
				{
					return;
				}
				ACalyxGameState* GS = InWorld->GetGameState<ACalyxGameState>();
				if (!GS)
				{
					return;
				}

				const FVector ArenaCenter = ActiveBull->ArenaCenterLocation();
				for (int32 Role = 1; Role <= NumRoles; ++Role)
				{
					ACalyxCharacter* C = GetRoleChar(Role);
					const FTransform StageAt = FoundryStageTransform(Role, ArenaCenter);
					ResetAndPlacePawn(C, StageAt, -6.f);
					Roles[Role - 1].PrevHp = C->Hunt ? C->Hunt->Hp : UHuntPlayerComponent::MaxHp;
					Roles[Role - 1].bPrevBurning = false;
					Roles[Role - 1].PrevCleanseSerial = C->Support ? C->Support->CleanseCueSerial() : 0;
					Roles[Role - 1].PrevAction = ECalAction::None;
					Roles[Role - 1].PrevWeapon = C->Weapon;

					const FVector P = C->GetActorLocation();
					FCalyxTelemetry::Event(InWorld, TEXT("role_foundry_staged"), FString::Printf(
						TEXT("\"role\":%d,\"slot\":%d,\"weapon\":%d,\"p\":[%.1f,%.1f,%.1f],\"yaw\":%.1f"),
						Role, Role, static_cast<int32>(C->Weapon), P.X, P.Y, P.Z, C->GetActorRotation().Yaw));
				}

				GS->GoTime = static_cast<double>(InWorld->GetTimeSeconds()) + 1.5;
				GS->ForceNetUpdate();
				bFightStaged = true;
				FightStartedAt = NowWall + 1.5;
				UE_LOG(LogCalyx, Display, TEXT("ROLECHECK SERVER MILESTONE foundry_staged players=%d goTime=%.2f"), NumRoles, GS->GoTime);
			}
		}

		void EvaluateAndFinalizeServer(UWorld* InWorld, ABellowBull* ActiveBull)
		{
			if (bFinished) return;

			TArray<FString> Failures;
			for (int32 Role = 1; Role <= NumRoles; ++Role)
			{
				if (!Roles[Role - 1].bArmoryVerified) Failures.Add(FString::Printf(TEXT("armory_r%d"), Role));
				if (!Roles[Role - 1].bMasteryDone) Failures.Add(FString::Printf(TEXT("mastery_r%d"), Role));
			}

			// 1. Tank aggro & cone turn-away
			const float TankAggroFrac = (EngagedSamples > 0)
				? static_cast<float>(VanguardAggroSamples) / static_cast<float>(EngagedSamples)
				: 0.f;
			if (!bSawVanguardGuard) Failures.Add(TEXT("tank_guard_not_observed"));
			if (!bSawVanguardTaunt) Failures.Add(TEXT("tank_taunt_not_observed"));
			if (EngagedSamples < 10 || TankAggroFrac < 0.55f)
			{
				Failures.Add(FString::Printf(TEXT("tank_aggro_low(%.2f,%d/%d)"), TankAggroFrac, VanguardAggroSamples, EngagedSamples));
			}
			if (ConeCastsObserved < 1 || ConeTurnedAwayCount < 1)
			{
				Failures.Add(FString::Printf(TEXT("cone_turn_away(%d/%d)"), ConeTurnedAwayCount, ConeCastsObserved));
			}

			// 2. Bruiser Maul (all 4 skills)
			if (!bSawMaulOverdrive) Failures.Add(TEXT("maul_overdrive_not_observed"));
			if (!bSawMaulCleaveAction) Failures.Add(TEXT("maul_cleave_not_observed"));
			if (!bSawMaulWhirlwindAction) Failures.Add(TEXT("maul_whirlwind_not_observed"));
			if (!bSawMaulLeapAction) Failures.Add(TEXT("maul_leap_not_observed"));
			if (!bSawBullExposed) Failures.Add(TEXT("bull_exposed_not_observed"));

			// 3. Ranger Bow (genuine Q swap Spear -> Bow)
			if (!bSawRangerSwappedToBow || Roles[RoleRanger - 1].WeaponSwapCount < 1)
			{
				Failures.Add(FString::Printf(TEXT("ranger_q_swap(bow=%d,swaps=%d)"),
					bSawRangerSwappedToBow ? 1 : 0, Roles[RoleRanger - 1].WeaponSwapCount));
			}

			// 4. Mender Circle, Burn cleanse, HealBeam, Beacon, Mark, and modest healing threat
			if (!bSawMarkCast || !bMarkDealtZeroDamage || !bSawMarkAllAllies)
			{
				Failures.Add(FString::Printf(TEXT("mender_mark(cast=%d,zeroDmg=%d,allAllies=%d)"),
					bSawMarkCast ? 1 : 0, bMarkDealtZeroDamage ? 1 : 0, bSawMarkAllAllies ? 1 : 0));
			}
			if (!bSawCircleDeployed) Failures.Add(TEXT("mender_circle_not_observed"));
			if (!bSawBurn || !bSawBurnCleansed)
			{
				Failures.Add(FString::Printf(TEXT("mender_burn_cleanse(burn=%d,cleansed=%d,src=%s)"),
					bSawBurn ? 1 : 0, bSawBurnCleansed ? 1 : 0, *BurnSource));
			}
			if (!bSawHealBeamConnected) Failures.Add(TEXT("mender_healbeam_not_observed"));
			if (!bSawBeaconCast || !bSawBeaconShieldOnAlly)
			{
				Failures.Add(FString::Printf(TEXT("mender_beacon(cast=%d,shield=%d)"),
					bSawBeaconCast ? 1 : 0, bSawBeaconShieldOnAlly ? 1 : 0));
			}
			if (ObservedAllyHpRestored <= 0) Failures.Add(TEXT("mender_real_hp_restore_zero"));
			if (!bSawMenderHealingThreat || MenderMaxThreatRatio <= 0.f || MenderMaxThreatRatio >= 0.90f)
			{
				Failures.Add(FString::Printf(TEXT("mender_healing_threat(seen=%d,ratio=%.3f)"),
					bSawMenderHealingThreat ? 1 : 0, MenderMaxThreatRatio));
			}
			if (MenderContributionAtKill != 0)
			{
				Failures.Add(FString::Printf(TEXT("mender_fake_or_unexpected_damage(%d)"), MenderContributionAtKill));
			}

			// 5. Pulse Caster (Role 5 when NumRoles >= 5: all 4 skills Blaze, Tether, Nova, Beam)
			if (NumRoles >= RoleCaster)
			{
				if (!bSawPulseBlazeAction) Failures.Add(TEXT("pulse_blaze_not_observed"));
				if (!bSawPulseTetherAction) Failures.Add(TEXT("pulse_tether_not_observed"));
				if (!bSawPulseNovaAction) Failures.Add(TEXT("pulse_nova_not_observed"));
				if (!bSawPulseBeamAction) Failures.Add(TEXT("pulse_beam_not_observed"));
				if (CasterContributionAtKill <= 0)
				{
					Failures.Add(FString::Printf(TEXT("pulse_caster_zero_contribution(%d)"), CasterContributionAtKill));
				}
			}

			// 6. Boss defeat & personal claims
			if (!bSawKill) Failures.Add(TEXT("bull_not_defeated"));
			int32 ClaimedRoles = 0;
			for (int32 Role = 1; Role <= NumRoles; ++Role)
			{
				if (Roles[Role - 1].bClaimed)
				{
					++ClaimedRoles;
				}
				else
				{
					Failures.Add(FString::Printf(TEXT("role%d_unclaimed"), Role));
				}
			}

			const FString SummaryJson = FString::Printf(
				TEXT("\"pass\":%d,\"roles\":%d,\"engagedSamples\":%d,\"tankAggroSamples\":%d,\"tankAggroFrac\":%.3f,\"tankMaxThreat\":%.3f,\"menderMaxThreat\":%.3f,\"coneCasts\":%d,\"coneTurnedAway\":%d,\"guard\":%d,\"guardChargeGain\":%d,\"taunt\":%d,\"lunge\":%d,\"slam\":%d,\"dome\":%d,\"maulOverdrive\":%d,\"maulCleave\":%d,\"maulWhirlwind\":%d,\"maulLeap\":%d,\"maulBasic\":%d,\"exposed\":%d,\"rangerSwaps\":%d,\"rangerBowHits\":%d,\"rangerMarkedWeakHits\":%d,\"markCast\":%d,\"markZeroDmg\":%d,\"markAllAllies\":%d,\"circle\":%d,\"healBeam\":%d,\"purge\":%d,\"beacon\":%d,\"beaconShield\":%d,\"burn\":%d,\"burnCleansed\":%d,\"burnSource\":\"%s\",\"injurySource\":\"%s\",\"allyHpRestored\":%d,\"menderThreatSeen\":%d,\"menderContribAtKill\":%d,\"menderEarnedSalvage\":%d,\"pulseBlaze\":%d,\"pulseTether\":%d,\"pulseNova\":%d,\"pulseBeam\":%d,\"pulseBasic\":%d,\"pulseServerHits\":%d,\"pulseBlazeServerHits\":%d,\"pulseTetherServerHits\":%d,\"pulseNovaServerHits\":%d,\"pulseBeamServerHits\":%d,\"casterContribAtKill\":%d,\"bullBrittle\":%d,\"bullShocked\":%d,\"kill\":%d,\"brokenMask\":%u,\"claimedRoles\":%d"),
				Failures.IsEmpty() ? 1 : 0,
				NumRoles,
				EngagedSamples,
				VanguardAggroSamples,
				TankAggroFrac,
				VanguardMaxThreatRatio,
				MenderMaxThreatRatio,
				ConeCastsObserved,
				ConeTurnedAwayCount,
				bSawVanguardGuard ? 1 : 0,
				bSawVanguardGuardChargeGain ? 1 : 0,
				bSawVanguardTaunt ? 1 : 0,
				bSawVanguardLunge ? 1 : 0,
				bSawVanguardSlam ? 1 : 0,
				bSawVanguardDome ? 1 : 0,
				bSawMaulOverdrive ? 1 : 0,
				bSawMaulCleaveAction ? 1 : 0,
				bSawMaulWhirlwindAction ? 1 : 0,
				bSawMaulLeapAction ? 1 : 0,
				bSawMaulSwingOrSmash ? 1 : 0,
				bSawBullExposed ? 1 : 0,
				Roles[RoleRanger - 1].WeaponSwapCount,
				RangerBowHitsOnBull,
				RangerMarkedWeakHitsOnBull,
				bSawMarkCast ? 1 : 0,
				bMarkDealtZeroDamage ? 1 : 0,
				bSawMarkAllAllies ? 1 : 0,
				bSawCircleDeployed ? 1 : 0,
				bSawHealBeamConnected ? 1 : 0,
				bSawPurgeCast ? 1 : 0,
				bSawBeaconCast ? 1 : 0,
				bSawBeaconShieldOnAlly ? 1 : 0,
				bSawBurn ? 1 : 0,
				bSawBurnCleansed ? 1 : 0,
				*EscapeJson(BurnSource),
				*EscapeJson(InjurySource),
				ObservedAllyHpRestored,
				bSawMenderHealingThreat ? 1 : 0,
				MenderContributionAtKill,
				bMenderEarnedSalvageAtKill ? 1 : 0,
				bSawPulseBlazeAction ? 1 : 0,
				bSawPulseTetherAction ? 1 : 0,
				bSawPulseNovaAction ? 1 : 0,
				bSawPulseBeamAction ? 1 : 0,
				bSawPulseBasicOrLob ? 1 : 0,
				PulseServerHitsOnBull,
				PulseBlazeServerHits,
				PulseTetherServerHits,
				PulseNovaServerHits,
				PulseBeamServerHits,
				CasterContributionAtKill,
				bSawBullBrittle ? 1 : 0,
				bSawBullShocked ? 1 : 0,
				bSawKill ? 1 : 0,
				static_cast<uint32>(KillBrokenMask),
				ClaimedRoles);

			FCalyxTelemetry::Event(InWorld, TEXT("role_server_summary"), SummaryJson);
			UE_LOG(LogCalyx, Display, TEXT("ROLECHECK SERVER SUMMARY {%s}"), *SummaryJson);

			bFinished = true;
			bServerPassed = Failures.IsEmpty();
			FinishedWall = FPlatformTime::Seconds();

			if (bServerPassed)
			{
				UE_LOG(LogCalyx, Display, TEXT("ROLECHECK SERVER PASS roles=%d"), NumRoles);
			}
			else
			{
				UE_LOG(LogCalyx, Error, TEXT("ROLECHECK SERVER FAIL %s"), *FString::Join(Failures, TEXT("; ")));
			}
		}

		void Tick(UWorld* InWorld)
		{
			if (!InWorld || InWorld->GetNetMode() == NM_Client)
			{
				return;
			}
			const double NowWall = FPlatformTime::Seconds();

			if (bFinished)
			{
				int32 LivePlayers = 0;
				for (FConstPlayerControllerIterator It = InWorld->GetPlayerControllerIterator(); It; ++It)
				{
					if (It->IsValid()) ++LivePlayers;
				}
				if (LivePlayers == 0 || (NowWall - FinishedWall) >= 6.0)
				{
					FCalyxTelemetry::Close();
					FPlatformMisc::RequestExit(false);
				}
				return;
			}

			if ((NowWall - StartWall) > ServerMaxDurationSec)
			{
				FailServer(TEXT("server_global_timeout"));
				return;
			}

			BindPlayers(InWorld);

			if (!bFightStaged)
			{
				TickSetupPhase(InWorld, NowWall);
				return;
			}

			ABellowBull* ActiveBull = Bull.Get();
			if (!IsValid(ActiveBull))
			{
				ActiveBull = FindBull(InWorld);
				Bull = ActiveBull;
			}
			if (!IsValid(ActiveBull))
			{
				FailServer(TEXT("bellow_bull_missing"));
				return;
			}

			const float FightElapsed = static_cast<float>(FMath::Max(0.0, NowWall - FightStartedAt));
			if (!bSawKill && FightElapsed > FightTimeoutSec)
			{
				EvaluateAndFinalizeServer(InWorld, ActiveBull);
				return;
			}

			ACalyxCharacter* Vanguard = GetRoleChar(RoleVanguard);
			ACalyxCharacter* Bruiser  = GetRoleChar(RoleBruiser);
			ACalyxCharacter* Ranger   = GetRoleChar(RoleRanger);
			ACalyxCharacter* Mender   = GetRoleChar(RoleMender);
			ACalyxCharacter* Caster   = (NumRoles >= RoleCaster) ? GetRoleChar(RoleCaster) : nullptr;

			// 1. Observe per-role actions, weapons, support states, Burn & HP restores.
			for (int32 Role = 1; Role <= NumRoles; ++Role)
			{
				ACalyxCharacter* C = GetRoleChar(Role);
				if (!C) continue;
				FServerRoleTrack& T = Roles[Role - 1];

				if (C->Weapon != T.PrevWeapon)
				{
					++T.WeaponSwapCount;
					T.PrevWeapon = C->Weapon;
					FCalyxTelemetry::Event(InWorld, TEXT("role_weapon_swap"), FString::Printf(
						TEXT("\"role\":%d,\"weapon\":%d,\"swaps\":%d"), Role, static_cast<int32>(C->Weapon), T.WeaponSwapCount));
				}

				if (Role == RoleRanger && C->Weapon == ECalyxWeapon::Bow)
				{
					bSawRangerSwappedToBow = true;
				}

				if (C->Combat)
				{
					const ECalAction Act = C->Combat->Action();
					if (Act != T.PrevAction && Act != ECalAction::None)
					{
						T.PrevAction = Act;
						FCalyxTelemetry::Event(InWorld, TEXT("role_server_action"), FString::Printf(
							TEXT("\"role\":%d,\"weapon\":%d,\"action\":%d"),
							Role, static_cast<int32>(C->Weapon), static_cast<int32>(Act)));

						if (Role == RoleVanguard)
						{
							if (Act == ECalAction::Taunt) bSawVanguardTaunt = true;
							else if (Act == ECalAction::Lunge) bSawVanguardLunge = true;
							else if (Act == ECalAction::Slam) bSawVanguardSlam = true;
							else if (Act == ECalAction::Dome) bSawVanguardDome = true;
						}
						else if (Role == RoleBruiser)
						{
							if (Act == ECalAction::Cleave) bSawMaulCleaveAction = true;
							else if (Act == ECalAction::Whirlwind) bSawMaulWhirlwindAction = true;
							else if (Act == ECalAction::Leap) bSawMaulLeapAction = true;
							else if (Act == ECalAction::MaulSwing || Act == ECalAction::MaulSmash) bSawMaulSwingOrSmash = true;
						}
						else if (Role == RoleMender)
						{
							if (Act == ECalAction::Mark)
							{
								bSawMarkCast = true;
								bPendingMarkDamageCheck = true;
								BullHpBeforeMark = ActiveBull->Hp();
							}
						}
						else if (Role == RoleCaster)
						{
							if (Act == ECalAction::Blaze) bSawPulseBlazeAction = true;
							else if (Act == ECalAction::Tether) bSawPulseTetherAction = true;
							else if (Act == ECalAction::Nova) bSawPulseNovaAction = true;
							else if (Act == ECalAction::Beam) bSawPulseBeamAction = true;
							else if (Act == ECalAction::PulseBolt || Act == ECalAction::PulseLob) bSawPulseBasicOrLob = true;
						}
					}
					else if (Act == ECalAction::None)
					{
						T.PrevAction = ECalAction::None;
					}

					if (Role == RoleVanguard)
					{
						if (C->Combat->IsGuarding())
						{
							bSawVanguardGuard = true;
						}
						const int32 CurCharge = C->Combat->Charge();
						if (CurCharge > T.MaxChargeSeen)
						{
							if (C->Combat->IsGuarding() && T.MaxChargeSeen > 0)
							{
								bSawVanguardGuardChargeGain = true;
							}
							T.MaxChargeSeen = CurCharge;
						}
					}
					if (Role == RoleBruiser && C->Combat->IsOverdriveActive())
					{
						bSawMaulOverdrive = true;
					}
				}

				if (C->Support)
				{
					const bool bNowBurning = C->Support->Burning();
					const uint8 CleanseSer = C->Support->CleanseCueSerial();
					if (bNowBurning && !T.bPrevBurning)
					{
						bSawBurn = true;
						if (BurnSource == TEXT("none"))
						{
							BurnSource = TEXT("natural_bull_sweep");
						}
						FCalyxTelemetry::Event(InWorld, TEXT("role_burn_state"), FString::Printf(
							TEXT("\"role\":%d,\"burning\":1,\"source\":\"%s\""), Role, *EscapeJson(BurnSource)));
					}
					if (T.bPrevBurning && !bNowBurning && CleanseSer != T.PrevCleanseSerial)
					{
						bSawBurnCleansed = true;
						FCalyxTelemetry::Event(InWorld, TEXT("role_burn_state"), FString::Printf(
							TEXT("\"role\":%d,\"burning\":0,\"cleansed\":1,\"cleanseSerial\":%u"),
							Role, static_cast<uint32>(CleanseSer)));
					}
					T.bPrevBurning = bNowBurning;
					T.PrevCleanseSerial = CleanseSer;

					if (Role != RoleMender && C->Support->Shield() > 0)
					{
						bSawBeaconShieldOnAlly = true;
					}
				}

				if (C->Hunt)
				{
					const int32 CurHp = C->Hunt->Hp;
					if (Role != RoleMender && CurHp > T.PrevHp && T.PrevHp > 0 && !C->Hunt->IsInvulnerable())
					{
						if (!ActiveBull->IsDead() && ActiveBull->IsEngaged())
						{
							ObservedAllyHpRestored += (CurHp - T.PrevHp);
						}
					}
					if (CurHp < T.PrevHp && InjurySource == TEXT("none") && !ActiveBull->IsDead())
					{
						InjurySource = TEXT("natural_bull_damage");
					}
					T.PrevHp = CurHp;
				}
			}

			// 2. Observe Mender support cues directly.
			if (Mender && Mender->Support)
			{
				if (Mender->Support->HasActiveCircle()) bSawCircleDeployed = true;
				if (Mender->Support->HasActiveBeam() && Mender->Support->IsBeamConnected()) bSawHealBeamConnected = true;
				if (Mender->Support->PurgeCueSerial() != LastMenderPurgeSerial)
				{
					LastMenderPurgeSerial = Mender->Support->PurgeCueSerial();
					bSawPurgeCast = true;
				}
				if (Mender->Support->BeaconCueSerial() != LastMenderBeaconSerial)
				{
					LastMenderBeaconSerial = Mender->Support->BeaconCueSerial();
					bSawBeaconCast = true;
				}
			}

			// 3. Observe Bull hits, exposed/elemental states, Hunter's Mark, Cone turn-away, and Threat/Aggro.
			if (ActiveBull->IsExposed()) bSawBullExposed = true;
			if (ActiveBull->IsBrittle()) bSawBullBrittle = true;
			if (ActiveBull->IsShocked()) bSawBullShocked = true;

			if (ActiveBull->LastHitSerial() != LastBullHitSerial)
			{
				LastBullHitSerial = ActiveBull->LastHitSerial();
				const FBellowBullHitRep& Hit = ActiveBull->LastHitInfo();
				FCalyxTelemetry::Event(InWorld, TEXT("role_server_hit"), FString::Printf(
					TEXT("\"serial\":%u,\"action\":%d,\"dmg\":%d,\"part\":%d,\"weak\":%d,\"exposed\":%d,\"hp\":%d"),
					Hit.Serial, static_cast<int32>(Hit.Action), Hit.Damage, static_cast<int32>(Hit.PartIndex),
					Hit.IsWeak() ? 1 : 0, Hit.WasExposed() ? 1 : 0, ActiveBull->Hp()));

				if (Hit.Action == ECalAction::Mark && Hit.Damage > 0)
				{
					bMarkDealtZeroDamage = false;
				}
				if (IsBowAction(Hit.Action))
				{
					++RangerBowHitsOnBull;
					if (Hit.IsWeak() && Ranger && ActiveBull->MarkedFor(Ranger))
					{
						++RangerMarkedWeakHitsOnBull;
					}
				}
				else if (IsPulseAction(Hit.Action))
				{
					++PulseServerHitsOnBull;
					if (Hit.Action == ECalAction::Blaze) { ++PulseBlazeServerHits; bSawPulseBlazeAction = true; }
					else if (Hit.Action == ECalAction::Tether) { ++PulseTetherServerHits; bSawPulseTetherAction = true; }
					else if (Hit.Action == ECalAction::Nova) { ++PulseNovaServerHits; bSawPulseNovaAction = true; }
					else if (Hit.Action == ECalAction::Beam) { ++PulseBeamServerHits; bSawPulseBeamAction = true; }
				}
				else if (Hit.Action == ECalAction::Cleave)
				{
					bSawMaulCleaveAction = true;
				}
				else if (Hit.Action == ECalAction::Whirlwind)
				{
					bSawMaulWhirlwindAction = true;
				}
				else if (Hit.Action == ECalAction::Leap)
				{
					bSawMaulLeapAction = true;
				}
			}

			if (bPendingMarkDamageCheck)
			{
				bPendingMarkDamageCheck = false;
				if (ActiveBull->LastHitInfo().Action == ECalAction::Mark && ActiveBull->Hp() < BullHpBeforeMark)
				{
					bMarkDealtZeroDamage = false;
				}
			}

			if (!ActiveBull->IsDead() && !bSawMarkAllAllies)
			{
				bool bAllMarked = true;
				for (int32 R = 1; R <= NumRoles; ++R)
				{
					const ACalyxCharacter* Ally = GetRoleChar(R);
					if (!Ally || !ActiveBull->MarkedFor(Ally))
					{
						bAllMarked = false;
						break;
					}
				}
				if (bAllMarked)
				{
					bSawMarkAllAllies = true;
					FCalyxTelemetry::Event(InWorld, TEXT("role_mark"), FString::Printf(TEXT("\"allAllies\":1,\"roles\":%d"), NumRoles));
					UE_LOG(LogCalyx, Display, TEXT("ROLECHECK SERVER MILESTONE hunters_mark_verified_all_allies roles=%d"), NumRoles);
				}
			}

			// Cone telegraph turn-away verification (geometrically measured against locked CastGeometry).
			if (ActiveBull->ActiveTelegraph() == EBellowBullTelegraph::Cone)
			{
				const FBellowBullCastRep& Cast = ActiveBull->CastGeometry();
				if (Cast.Serial != LastConeSerial)
				{
					LastConeSerial = Cast.Serial;
					++ConeCastsObserved;
					const FVector Origin = ActiveBull->CastOrigin();
					const FVector Dir = ActiveBull->CastDir().GetSafeNormal2D();

					float DotTank = -1.f;
					if (Vanguard)
					{
						DotTank = static_cast<float>(FVector::DotProduct(Dir, (Vanguard->GetActorLocation() - Origin).GetSafeNormal2D()));
					}
					float MaxNonTankDot = -1.f;
					for (int32 R = 2; R <= NumRoles; ++R)
					{
						if (const ACalyxCharacter* Ally = GetRoleChar(R))
						{
							const float D = static_cast<float>(FVector::DotProduct(Dir, (Ally->GetActorLocation() - Origin).GetSafeNormal2D()));
							MaxNonTankDot = FMath::Max(MaxNonTankDot, D);
						}
					}
					const bool bTankHasAggro = Vanguard && ActiveBull->HasAggroOn(Vanguard);
					// Sweep arc is +/-55 deg (cos(55 deg) = 0.574). Require cone aimed toward Vanguard (>0.65)
					// and strictly away from all non-tank allies (<0.45).
					const bool bTurnedAway = bTankHasAggro && (DotTank > 0.65f) && (MaxNonTankDot < 0.45f);
					if (bTurnedAway)
					{
						++ConeTurnedAwayCount;
					}
					FCalyxTelemetry::Event(InWorld, TEXT("role_cone"), FString::Printf(
						TEXT("\"serial\":%u,\"dotTank\":%.3f,\"maxNonTankDot\":%.3f,\"tankAggro\":%d,\"turnedAway\":%d"),
						static_cast<uint32>(Cast.Serial), DotTank, MaxNonTankDot, bTankHasAggro ? 1 : 0, bTurnedAway ? 1 : 0));
					UE_LOG(LogCalyx, Display, TEXT("ROLECHECK SERVER CONE serial=%u dotTank=%.2f maxNonTankDot=%.2f tankAggro=%d turnedAway=%d"),
						static_cast<uint32>(Cast.Serial), DotTank, MaxNonTankDot, bTankHasAggro ? 1 : 0, bTurnedAway ? 1 : 0);
				}
			}

			// Periodic ~10 Hz threat & aggro sampling while Bull is engaged.
			if (!ActiveBull->IsDead() && ActiveBull->IsEngaged() && NowWall >= NextAggroSampleAt)
			{
				NextAggroSampleAt = NowWall + 0.10;
				++EngagedSamples;
				const bool bTankAggro = Vanguard && ActiveBull->HasAggroOn(Vanguard);
				if (bTankAggro)
				{
					++VanguardAggroSamples;
				}
				const float TankRatio = Vanguard ? ActiveBull->ThreatRatio(Vanguard) : 0.f;
				const float BruiserRatio = Bruiser ? ActiveBull->ThreatRatio(Bruiser) : 0.f;
				const float RangerRatio = Ranger ? ActiveBull->ThreatRatio(Ranger) : 0.f;
				const float MenderRatio = Mender ? ActiveBull->ThreatRatio(Mender) : 0.f;
				const float CasterRatio = Caster ? ActiveBull->ThreatRatio(Caster) : 0.f;
				VanguardMaxThreatRatio = FMath::Max(VanguardMaxThreatRatio, TankRatio);
				MenderMaxThreatRatio = FMath::Max(MenderMaxThreatRatio, MenderRatio);
				if (MenderRatio > 0.f && Mender && ActiveBull->ContributionOf(ResolveStableGuestId(Mender)) == 0)
				{
					bSawMenderHealingThreat = true;
				}

				if (NowWall >= NextAggroLogAt)
				{
					NextAggroLogAt = NowWall + 0.50;
					FCalyxTelemetry::Event(InWorld, TEXT("role_aggro"), FString::Printf(
						TEXT("\"hp\":%d,\"maxHp\":%d,\"phase\":\"%s\",\"tankAggro\":%d,\"r1\":%.3f,\"r2\":%.3f,\"r3\":%.3f,\"r4\":%.3f,\"r5\":%.3f"),
						ActiveBull->Hp(), ActiveBull->MaxHp(), ActiveBull->CurrentPhaseName(),
						bTankAggro ? 1 : 0, TankRatio, BruiserRatio, RangerRatio, MenderRatio, CasterRatio));
				}
			}

			// 4. Boss defeat & post-kill personal salvage claim verification.
			if (ActiveBull->IsDead())
			{
				if (!bSawKill)
				{
					bSawKill = true;
					KillWall = NowWall;
					KillBrokenMask = ActiveBull->BrokenMask();
					if (Mender)
					{
						MenderContributionAtKill = ActiveBull->ContributionOf(ResolveStableGuestId(Mender));
						bMenderEarnedSalvageAtKill = ActiveBull->EarnedSalvage(Mender);
					}
					if (Caster)
					{
						CasterContributionAtKill = ActiveBull->ContributionOf(ResolveStableGuestId(Caster));
					}
					UE_LOG(LogCalyx, Display, TEXT("ROLECHECK SERVER MILESTONE bull_defeated broken=%u participants=%d menderContrib=%d menderEarnedSalvage=%d casterContrib=%d"),
						static_cast<uint32>(KillBrokenMask), ActiveBull->ParticipantCount(),
						MenderContributionAtKill, bMenderEarnedSalvageAtKill ? 1 : 0, CasterContributionAtKill);
				}

				int32 ClaimedCount = 0;
				for (int32 Role = 1; Role <= NumRoles; ++Role)
				{
					ACalyxCharacter* C = GetRoleChar(Role);
					if (C && C->Profile && !C->Profile->Busy() && C->Profile->Progress().Salvage > 0
						&& C->Hunt && C->Hunt->Salvage > 0)
					{
						Roles[Role - 1].bClaimed = true;
					}
					if (Roles[Role - 1].bClaimed)
					{
						++ClaimedCount;
					}
				}

				if (ClaimedCount == NumRoles || (NowWall - KillWall) >= PostKillClaimMaxWaitSec)
				{
					EvaluateAndFinalizeServer(InWorld, ActiveBull);
				}
			}
		}
	};

	FServerRunner& ServerRunner()
	{
		static FServerRunner Runner;
		return Runner;
	}

	// =========================================================================
	// Client Role Pilot (Real InputKey + AimAtPoint -> ACalyxController::PostProcessInput)
	// =========================================================================

	struct FClientRoleRunner
	{
		int32 Role = 0;
		int32 NumRoles = MaxRoleCount;
		bool bGrouped = false;
		TWeakObjectPtr<UWorld> World;
		double StartedWall = 0.0;
		double ChooseSeenWall = -1.0;
		double NextOpenWall = 0.0;
		double NextCreateWall = 0.0;
		double NextEnterWall = 0.0;
		double NextArmoryWall = 0.0;
		bool bLoggedReady = false;
		bool bLoggedArmory = false;
		bool bFinished = false;
		bool bPassed = false;

		FInputTracker Input;
		uint32 LastObservedImpactSerial = 0;

		// Role-specific combat trackers
		float NextSwapRetryAt = -10.f;
		float LastActionAt = -10.f;
		bool bHoldingDraw = false;
		float DrawStartedAt = -10.f;
		bool bHoldingMaulSmash = false;
		float MaulSmashStartedAt = -10.f;
		bool bHoldingPulseLob = false;
		float PulseLobStartedAt = -10.f;
		bool bHoldingHealBeam = false;
		float HealBeamStartedAt = -10.f;
		// A ground spell resolves after its wind-up. Keep the mouse aimed at
		// the ally's feet until release instead of whipping it to Beam or Mark.
		float CircleAimUntil = -10.f;
		FVector CircleAim = FVector::ZeroVector;
		bool bReleaseRmbForRearm = false;

		// Real observed server-authored ClientStrike impact tallies
		int32 TotalBullHits = 0;
		int32 MaulCleaveHits = 0;
		int32 MaulWhirlwindHits = 0;
		int32 MaulLeapHits = 0;
		int32 MaulBasicHits = 0;
		int32 BowHits = 0;
		int32 BowWeakHits = 0;
		int32 BowMarkedWeakHits = 0;
		int32 BowSkillHits = 0;
		int32 PulseBlazeHits = 0;
		int32 PulseTetherHits = 0;
		int32 PulseNovaHits = 0;
		int32 PulseBeamHits = 0;
		int32 PulseBasicHits = 0;
		int32 SpearTauntHits = 0;
		int32 SpearLungeHits = 0;
		int32 SpearSlamHits = 0;
		int32 SpearThrustHits = 0;

		// Replicated peer/self milestone sightings (purely observational)
		bool bSawOverdrive = false;
		bool bSawGuard = false;
		bool bSawMarkedOnBull = false;
		bool bSawCircle = false;
		bool bSawBeam = false;
		bool bSawPurge = false;
		bool bSawBeacon = false;
		bool bSawBurn = false;
		bool bSawCleanse = false;
		bool bSawDome = false;

		// Post-kill claim state
		int32 InitialSalvage = 0;
		bool bCapturedInitialSalvage = false;
		float DeathObservedAt = -1.f;
		float NextClaimTapAt = -10.f;
		int32 ClaimAttempts = 0;
		bool bClaimed = false;

		void Reset(int32 InRole, int32 InNumRoles, UWorld* InWorld, bool bInGrouped)
		{
			*this = FClientRoleRunner();
			Role = InRole;
			NumRoles = FMath::Clamp(InNumRoles, 4, MaxRoleCount);
			World = InWorld;
			bGrouped = bInGrouped;
			StartedWall = FPlatformTime::Seconds();
		}

		void RecordHitReceipts(UWorld* InWorld, ACalyxCharacter* Me, const ABellowBull* Bull)
		{
			for (const FCalyxImpact& Impact : Me->RecentImpacts())
			{
				if (Impact.Serial <= LastObservedImpactSerial)
				{
					continue;
				}
				LastObservedImpactSerial = Impact.Serial;
				if (Impact.Target.Get() != Bull || Impact.Amount <= 0)
				{
					continue;
				}

				++TotalBullHits;
				const bool bMarked = Bull && Bull->MarkedFor(Me);
				if (bMarked) bSawMarkedOnBull = true;

				switch (Impact.Action)
				{
				case ECalAction::Cleave:    ++MaulCleaveHits;    break;
				case ECalAction::Whirlwind: ++MaulWhirlwindHits; break;
				case ECalAction::Leap:      ++MaulLeapHits;      break;
				case ECalAction::MaulSwing:
				case ECalAction::MaulSmash: ++MaulBasicHits;     break;
				case ECalAction::Blaze:     ++PulseBlazeHits;    break;
				case ECalAction::Tether:    ++PulseTetherHits;   break;
				case ECalAction::Nova:      ++PulseNovaHits;     break;
				case ECalAction::Beam:      ++PulseBeamHits;     break;
				case ECalAction::PulseBolt:
				case ECalAction::PulseLob:  ++PulseBasicHits;    break;
				case ECalAction::Taunt:     ++SpearTauntHits;    break;
				case ECalAction::Lunge:     ++SpearLungeHits;    break;
				case ECalAction::Slam:      ++SpearSlamHits;     break;
				case ECalAction::Thrust1:
				case ECalAction::Thrust2:
				case ECalAction::Thrust3:   ++SpearThrustHits;   break;
				default: break;
				}

				if (IsBowAction(Impact.Action))
				{
					++BowHits;
					if (Impact.Action != ECalAction::Arrow) ++BowSkillHits;
					if (Impact.bWeak)
					{
						++BowWeakHits;
						if (bMarked) ++BowMarkedWeakHits;
					}
				}

				FCalyxTelemetry::Event(InWorld, TEXT("role_hit"), FString::Printf(
					TEXT("\"role\":%d,\"weapon\":%d,\"action\":%d,\"dmg\":%d,\"weak\":%d,\"marked\":%d"),
					Role, static_cast<int32>(Me->Weapon), static_cast<int32>(Impact.Action),
					Impact.Amount, Impact.bWeak ? 1 : 0, bMarked ? 1 : 0));
			}
		}

		void ObserveReplicatedSupportAndMark(UWorld* InWorld, const ACalyxCharacter* Me, const ABellowBull* Bull)
		{
			if (Bull && Bull->MarkedFor(Me))
			{
				bSawMarkedOnBull = true;
			}
			for (TActorIterator<ACalyxCharacter> It(InWorld); It; ++It)
			{
				const ACalyxCharacter* P = *It;
				if (!IsValid(P) || P->IsActorBeingDestroyed() || !P->Support)
				{
					continue;
				}
				if (P->Support->HasActiveCircle()) bSawCircle = true;
				if (P->Support->HasActiveBeam() && P->Support->IsBeamConnected()) bSawBeam = true;
				if (P->Support->PurgeCueSerial() != 0) bSawPurge = true;
				if (P->Support->BeaconCueSerial() != 0 || P->Support->Shield() > 0) bSawBeacon = true;

				const bool bNowBurn = P->Support->Burning();
				if (bNowBurn) bSawBurn = true;
				// Natural expiry is not a cleanse.
				if (P->Support->CleanseCueSerial() != 0) bSawCleanse = true;
			}
		}

		ACalyxCharacter* FindBurningAlly(UWorld* InWorld, const ACalyxCharacter* Me) const
		{
			for (TActorIterator<ACalyxCharacter> It(InWorld); It; ++It)
			{
				ACalyxCharacter* P = *It;
				if (!IsValid(P) || P == Me || !P->Hunt || P->Hunt->IsDefeated() || !P->Support)
				{
					continue;
				}
				if (P->Support->Burning())
				{
					return P;
				}
			}
			return nullptr;
		}

		ACalyxCharacter* FindDownedAlly(UWorld* InWorld, const ACalyxCharacter* Me) const
		{
			for (TActorIterator<ACalyxCharacter> It(InWorld); It; ++It)
			{
				ACalyxCharacter* P = *It;
				if (!IsValid(P) || P == Me || !P->Hunt)
				{
					continue;
				}
				if (P->Hunt->IsDowned())
				{
					return P;
				}
			}
			return nullptr;
		}

		ACalyxCharacter* FindMostInjuredStandingAlly(UWorld* InWorld, const ACalyxCharacter* Me) const
		{
			ACalyxCharacter* Best = nullptr;
			int32 LowestHp = UHuntPlayerComponent::MaxHp;
			for (TActorIterator<ACalyxCharacter> It(InWorld); It; ++It)
			{
				ACalyxCharacter* P = *It;
				if (!IsValid(P) || P == Me || !P->Hunt || P->Hunt->IsDefeated())
				{
					continue;
				}
				if (P->Hunt->Hp < LowestHp)
				{
					LowestHp = P->Hunt->Hp;
					Best = P;
				}
			}
			return Best;
		}

		ACalyxCharacter* FindPeerByPrimaryWeapon(UWorld* InWorld, const ACalyxCharacter* Me, ECalyxWeapon Primary) const
		{
			for (TActorIterator<ACalyxCharacter> It(InWorld); It; ++It)
			{
				ACalyxCharacter* P = *It;
				if (!IsValid(P) || P == Me || !P->Profile || !P->Profile->Worn().bActive)
				{
					continue;
				}
				if (P->Profile->Worn().Primary == Primary)
				{
					return P;
				}
			}
			return nullptr;
		}

		bool TickOnboardingAndArmory(ACalyxController& PC, ACalyxCharacter* Me, double NowWall)
		{
			UCalyxProfileComponent& Profile = *Me->Profile;
			const FRoleSpec& Spec = SpecForRole(Role);

			if (!Profile.Enabled())
			{
				if ((NowWall - StartedWall) > 12.0)
				{
					FinishClient(PC, false, TEXT("profile_mode_disabled"));
				}
				return false;
			}
			const ECalProfileStep Step = Profile.Step();
			if (Step == ECalProfileStep::Failed)
			{
				FinishClient(PC, false, FString::Printf(TEXT("profile_step_failed:%s"), *Profile.Notice()));
				return false;
			}
			if ((NowWall - StartedWall) > OnboardingTimeoutSec && Step != ECalProfileStep::Playing)
			{
				FinishClient(PC, false, FString::Printf(TEXT("onboarding_timeout_step_%s"), StepName(Step)));
				return false;
			}
			if (Profile.Busy() || Step == ECalProfileStep::Loading)
			{
				return false;
			}

			if (Step == ECalProfileStep::Choose)
			{
				if (ChooseSeenWall < 0.0) ChooseSeenWall = NowWall;
				if ((NowWall - ChooseSeenWall) >= SeatSettleSec && NowWall >= NextOpenWall)
				{
					Profile.ServerOpen(Role);
					NextOpenWall = NowWall + RpcRetryIntervalSec;
				}
				return false;
			}
			if (Step == ECalProfileStep::Create)
			{
				if (NowWall >= NextCreateWall)
				{
					Profile.ServerCreate(Spec.Name, MakeLookForRole(Role));
					NextCreateWall = NowWall + RpcRetryIntervalSec;
				}
				return false;
			}
			if (Step == ECalProfileStep::Ready)
			{
				if (NowWall >= NextEnterWall)
				{
					Profile.ServerEnter();
					NextEnterWall = NowWall + RpcRetryIntervalSec;
				}
				return false;
			}
			if (Step != ECalProfileStep::Playing)
			{
				return false;
			}

			if (!bLoggedReady)
			{
				bLoggedReady = true;
				FCalyxTelemetry::Event(World.Get(), TEXT("role_ready"), FString::Printf(
					TEXT("\"role\":%d,\"slot\":%d,\"name\":\"%s\",\"rev\":%d,\"items\":%d"),
					Role, Profile.LocalSlot(), *EscapeJson(Profile.Progress().Name),
					Profile.Progress().Revision, Profile.Progress().Items.Num()));
				UE_LOG(LogCalyx, Display, TEXT("ROLECHECK READY role=%d slot=%d name='%s'"),
					Role, Profile.LocalSlot(), *Profile.Progress().Name);
			}

			// Execute real camp armory RPC once server places this Seeker at Sunreach Loom.
			if (Spec.bNeedsArmoryCall && Profile.Worn().Primary != Spec.Primary)
			{
				if (Profile.AtCamp() && NowWall >= NextArmoryWall)
				{
					Profile.ServerSetWeaponSlot(Spec.Primary, false);
					NextArmoryWall = NowWall + RpcRetryIntervalSec;
				}
				return false;
			}

			if (!bLoggedArmory && Profile.Worn().Primary == Spec.Primary && Profile.Worn().Secondary == Spec.Secondary)
			{
				bLoggedArmory = true;
				UE_LOG(LogCalyx, Display, TEXT("ROLECHECK ARMORY role=%d pair=%s/%s active=%s items=%d"),
					Role, CalyxRoster::Label(Profile.Worn().Primary), CalyxRoster::Label(Profile.Worn().Secondary),
					CalyxRoster::Label(Me->Weapon), Profile.Progress().Items.Num());
			}
			return true;
		}

		bool WaitForSupport(const ABellowBull* Bull, float Time) const
		{
			return Time < HoldDpsCapSec && Bull->HpRatio() < 0.34f
				&& !(bSawCircle && bSawCleanse && bSawBeacon && bSawMarkedOnBull);
		}

		void TickVanguardCombat(ACalyxController& PC, ACalyxCharacter* Me, ABellowBull* Bull, float Time, float SafeDt)
		{
			const FVector ArenaCenter = Bull->ArenaCenterLocation();
			const FVector BullPos = Bull->GetActorLocation();
			const FVector MyPos = Me->GetActorLocation();
			const FVector TankAxis = ComputeTankAxis2D(BullPos, ArenaCenter);

			// Face the cone away from the group. Once it locks, block inside the
			// live half of the arc. Standing on its centre line can miss entirely
			// after a valve tears off, leaving the Mender with no burn to cleanse.
			const bool bSweep = Bull->ActiveTelegraph() == EBellowBullTelegraph::Cone;
			FVector Goal = ClampToCombatFloor(BullPos + TankAxis * 285.f, ArenaCenter);
			if (bSweep)
			{
				const double MidArc = 0.5 * (Bull->SweepFromDeg() + Bull->SweepToDeg());
				const FVector IntoJet = Bull->CastDir().GetSafeNormal2D().RotateAngleAxis(MidArc, FVector::UpVector);
				Goal = ClampToCombatFloor(Bull->CastOrigin() + IntoJet * 330.0, ArenaCenter);
			}
			const FVector ToGoal = Goal - MyPos;
			const float GoalDist = static_cast<float>(ToGoal.Size2D());
			const float BullDist = static_cast<float>(FVector::Dist2D(MyPos, BullPos));

			float YawErr = 0.f, PitchErr = 0.f;
			AimAtPoint(&PC, Me, Bull->TargetCenter(), SafeDt, false, YawErr, PitchErr);

			if (GoalDist > (bSweep ? 40.f : 75.f))
			{
				SteerWithWASD(&PC, Input, ToGoal);
				Input.Hold(&PC, EKeys::LeftShift, GoalDist > 420.f);
			}
			else
			{
				SteerWithWASD(&PC, Input, FVector::ZeroVector);
				Input.Hold(&PC, EKeys::LeftShift, false);
			}

			if (Me->Combat && Me->Combat->IsGuarding()) bSawGuard = true;
			if (Me->Combat && Me->Combat->DomeTimeLeft() > 0.f) bSawDome = true;

			// Hold Kinetic Guard (RMB) whenever Bull is winding up or executing an attack so Vanguard blocks
			// with Kinetic Shield, builds charge + guard threat, and lets Vapor Sweep apply reduced Burn damage.
			const EBellowBullPhase BP = Bull->Phase();
			const bool bBullAttacking = (BP == EBellowBullPhase::Charge || BP == EBellowBullPhase::Vent
				|| BP == EBellowBullPhase::Brace || BP == EBellowBullPhase::Rush
				|| BP == EBellowBullPhase::Heave || BP == EBellowBullPhase::Smash);

			if (bBullAttacking && BullDist <= 1150.f)
			{
				if (Me->bAiming && Me->Combat && !Me->Combat->IsGuarding() && !bReleaseRmbForRearm)
				{
					bReleaseRmbForRearm = true;
					Input.Hold(&PC, EKeys::RightMouseButton, false);
					return;
				}
				bReleaseRmbForRearm = false;
				Input.Hold(&PC, EKeys::RightMouseButton, true);
				return;
			}
			bReleaseRmbForRearm = false;
			Input.Hold(&PC, EKeys::RightMouseButton, false);

			if (!Me->Combat || YawErr > 28.f || (Time - LastActionAt) < 0.42f)
			{
				return;
			}

			// Keep guarding but stop attacking at low health until the support
			// sequence is observable. No server-side damage or timing overrides.
			if (WaitForSupport(Bull, Time)) return;
			if (BullDist <= 600.f && Me->Combat->CooldownLeft(ECalAction::Taunt) <= 0.05f)
			{
				Input.Tap(&PC, EKeys::Two);
				LastActionAt = Time;
			}
			else if (BullDist <= 520.f && Me->Combat->CooldownLeft(ECalAction::Lunge) <= 0.05f)
			{
				Input.Tap(&PC, EKeys::One);
				LastActionAt = Time;
			}
			else if (BullDist <= 450.f && Me->Combat->CooldownLeft(ECalAction::Slam) <= 0.05f
				&& (Me->Combat->Charge() >= 30 || Time >= 8.0f))
			{
				Input.Tap(&PC, EKeys::Three);
				LastActionAt = Time;
			}
			else if (!bSawDome && Time >= 15.0f && bSawCleanse && BullDist <= 500.f
				&& Me->Combat->CooldownLeft(ECalAction::Dome) <= 0.05f)
			{
				Input.Tap(&PC, EKeys::Four);
				LastActionAt = Time;
			}
			else if (BullDist <= 400.f)
			{
				Input.Tap(&PC, EKeys::LeftMouseButton);
				LastActionAt = Time;
			}
		}

		void TickBruiserCombat(ACalyxController& PC, ACalyxCharacter* Me, ABellowBull* Bull, float Time, float SafeDt)
		{
			const FVector ArenaCenter = Bull->ArenaCenterLocation();
			const FVector BullPos = Bull->GetActorLocation();
			const FVector MyPos = Me->GetActorLocation();
			const FVector TankAxis = ComputeTankAxis2D(BullPos, ArenaCenter);
			const FVector Perp(-TankAxis.Y, TankAxis.X, 0.0);

			if (Me->Combat && Me->Combat->IsOverdriveActive()) bSawOverdrive = true;

			const bool bNeedLeapStandoff = (MaulLeapHits == 0 && Me->Combat && Me->Combat->CooldownLeft(ECalAction::Leap) <= 0.05f
				&& bSawOverdrive && MaulCleaveHits > 0 && MaulWhirlwindHits >= 2);
			const float DesiredStand = bNeedLeapStandoff ? 390.f : 275.f;
			const FVector Goal = ClampToCombatFloor(BullPos - TankAxis * DesiredStand + Perp * -90.f, ArenaCenter);
			const FVector ToGoal = Goal - MyPos;
			const float GoalDist = static_cast<float>(ToGoal.Size2D());
			const float BullDist = static_cast<float>(FVector::Dist2D(MyPos, BullPos));

			float YawErr = 0.f, PitchErr = 0.f;
			AimAtPoint(&PC, Me, Bull->TargetCenter(), SafeDt, false, YawErr, PitchErr);

			if (GoalDist > 75.f)
			{
				SteerWithWASD(&PC, Input, ToGoal);
				Input.Hold(&PC, EKeys::LeftShift, GoalDist > 420.f && !(Me->Combat && Me->Combat->IsChanneling()));
			}
			else
			{
				SteerWithWASD(&PC, Input, FVector::ZeroVector);
				Input.Hold(&PC, EKeys::LeftShift, false);
			}

			if (Time < 2.2f || !Me->Combat)
			{
				Input.Hold(&PC, EKeys::RightMouseButton, false);
				return;
			}

			if (bHoldingMaulSmash)
			{
				if ((Time - MaulSmashStartedAt) >= 0.85f || !Me->Combat->IsSecondaryCharging())
				{
					Input.Hold(&PC, EKeys::RightMouseButton, false);
					bHoldingMaulSmash = false;
					LastActionAt = Time;
				}
				return;
			}

			if (Me->Combat->IsChanneling())
			{
				return;
			}

			const bool bAllFourMaulDone = bSawOverdrive && MaulCleaveHits > 0 && MaulWhirlwindHits >= 2 && MaulLeapHits > 0;
			if (bAllFourMaulDone && WaitForSupport(Bull, Time))
			{
				return;
			}

			if (YawErr > 26.f || (Time - LastActionAt) < 0.35f)
			{
				return;
			}

			// Crisp deterministic execution of ALL 4 Shock-Maul skills + MaulSmash + MaulSwing:
			if (!bSawOverdrive && Me->Combat->CooldownLeft(ECalAction::Overdrive) <= 0.05f && BullDist <= 650.f)
			{
				Input.Tap(&PC, EKeys::Four);
				LastActionAt = Time;
			}
			else if (MaulCleaveHits == 0 && BullDist <= 460.f && Me->Combat->CooldownLeft(ECalAction::Cleave) <= 0.05f)
			{
				Input.Tap(&PC, EKeys::One);
				LastActionAt = Time;
			}
			else if (MaulWhirlwindHits < 2 && BullDist <= 430.f && Me->Combat->CooldownLeft(ECalAction::Whirlwind) <= 0.05f)
			{
				Input.Tap(&PC, EKeys::Two);
				LastActionAt = Time;
			}
			else if (MaulLeapHits == 0 && BullDist <= 620.f && Me->Combat->CooldownLeft(ECalAction::Leap) <= 0.05f)
			{
				Input.Tap(&PC, EKeys::Three);
				LastActionAt = Time;
			}
			else if (MaulBasicHits == 0 && BullDist <= 420.f && !Me->bAiming)
			{
				Input.Hold(&PC, EKeys::RightMouseButton, true);
				bHoldingMaulSmash = true;
				MaulSmashStartedAt = Time;
			}
			else
			{
				if (Me->Combat->CooldownLeft(ECalAction::Overdrive) <= 0.05f && !Me->Combat->IsOverdriveActive())
				{
					Input.Tap(&PC, EKeys::Four);
					LastActionAt = Time;
				}
				else if (BullDist <= 460.f && Me->Combat->CooldownLeft(ECalAction::Cleave) <= 0.05f)
				{
					Input.Tap(&PC, EKeys::One);
					LastActionAt = Time;
				}
				else if (BullDist <= 430.f && Me->Combat->CooldownLeft(ECalAction::Whirlwind) <= 0.05f)
				{
					Input.Tap(&PC, EKeys::Two);
					LastActionAt = Time;
				}
				else if (BullDist <= 620.f && Me->Combat->CooldownLeft(ECalAction::Leap) <= 0.05f)
				{
					Input.Tap(&PC, EKeys::Three);
					LastActionAt = Time;
				}
				else if (BullDist <= 420.f)
				{
					Input.Tap(&PC, EKeys::LeftMouseButton);
					LastActionAt = Time;
				}
			}
		}

		void TickRangerCombat(ACalyxController& PC, ACalyxCharacter* Me, ABellowBull* Bull, float Time, float SafeDt)
		{
			const FVector ArenaCenter = Bull->ArenaCenterLocation();
			const FVector BullPos = Bull->GetActorLocation();
			const FVector MyPos = Me->GetActorLocation();
			const FVector TankAxis = ComputeTankAxis2D(BullPos, ArenaCenter);
			const FVector Perp(-TankAxis.Y, TankAxis.X, 0.0);

			// Stand on West-NW ranged flank, opposite Vanguard's East tank position.
			const FVector Goal = ClampToCombatFloor(BullPos - TankAxis * 1140.f + Perp * 320.f, ArenaCenter);
			const FVector ToGoal = Goal - MyPos;
			const float GoalDist = static_cast<float>(ToGoal.Size2D());

			// Pick nearest unobstructed Bull weakpoint for Bow (near-side intact Valve -> other Valve -> Throat).
			FVector AimTarget = Bull->TargetCenter();
			{
				const bool bLeftIntact = !Bull->IsLeftValveBroken();
				const bool bRightIntact = !Bull->IsRightValveBroken();
				if (bLeftIntact && bRightIntact)
				{
					const FVector LeftPos = Bull->PartCenter(BellowBullRules::LeftValvePart);
					const FVector RightPos = Bull->PartCenter(BellowBullRules::RightValvePart);
					AimTarget = (FVector::DistSquared(MyPos, RightPos) <= FVector::DistSquared(MyPos, LeftPos))
						? RightPos
						: LeftPos;
				}
				else if (bLeftIntact)
				{
					AimTarget = Bull->PartCenter(BellowBullRules::LeftValvePart);
				}
				else if (bRightIntact)
				{
					AimTarget = Bull->PartCenter(BellowBullRules::RightValvePart);
				}
				else
				{
					AimTarget = Bull->PartCenter(BellowBullRules::ThroatPart);
				}
			}

			float YawErr = 0.f, PitchErr = 0.f;
			AimAtPoint(&PC, Me, AimTarget, SafeDt, true, YawErr, PitchErr);

			if (GoalDist > 130.f)
			{
				SteerWithWASD(&PC, Input, ToGoal);
				Input.Hold(&PC, EKeys::LeftShift, GoalDist > 420.f && !Me->bAiming);
			}
			else
			{
				SteerWithWASD(&PC, Input, FVector::ZeroVector);
				Input.Hold(&PC, EKeys::LeftShift, false);
			}

			if (!Me->Combat)
			{
				return;
			}

			// Genuine Q swap from starter Arc-Spear to Hunter Bow before opening fire.
			if (Me->Weapon != ECalyxWeapon::Bow)
			{
				if (bHoldingDraw)
				{
					Input.Hold(&PC, EKeys::LeftMouseButton, false);
					bHoldingDraw = false;
				}
				Input.Hold(&PC, EKeys::RightMouseButton, false);
				if (!Me->Combat->IsSwapping() && Time >= NextSwapRetryAt)
				{
					Input.Tap(&PC, EKeys::Q);
					NextSwapRetryAt = Time + 0.85f;
				}
				return;
			}

			if (Time < 2.2f)
			{
				return;
			}

			// Genuine co-op DPS restraint if Ranger verified Bow + Marked weak hit and Bull is low while Mender/team finish.
			const bool bRangerDone = BowHits >= 2 && (BowMarkedWeakHits >= 1 || Time >= 18.0f);
			if (bRangerDone && WaitForSupport(Bull, Time))
			{
				if (bHoldingDraw)
				{
					Input.Hold(&PC, EKeys::LeftMouseButton, false);
					bHoldingDraw = false;
				}
				Input.Hold(&PC, EKeys::RightMouseButton, false);
				return;
			}

			// Hunter Bow combat: hold RMB zoom aim for weakpoint crit bonus, weave skills & drawn shots.
			Input.Hold(&PC, EKeys::RightMouseButton, true);
			if (bHoldingDraw)
			{
				if ((Time - DrawStartedAt) >= 0.72f)
				{
					Input.Hold(&PC, EKeys::LeftMouseButton, false);
					bHoldingDraw = false;
					LastActionAt = Time;
				}
				return;
			}

			if (YawErr > 10.f || PitchErr > 10.f || (Time - LastActionAt) < 0.40f)
			{
				return;
			}

			// While Bull is Marked, prioritize crisp Zoom-Aimed drawn weakpoint arrows first!
			if (Bull->MarkedFor(Me) && BowMarkedWeakHits == 0)
			{
				Input.Hold(&PC, EKeys::LeftMouseButton, true);
				bHoldingDraw = true;
				DrawStartedAt = Time;
				return;
			}

			if (Me->Combat->CooldownLeft(ECalAction::Tear) <= 0.05f)
			{
				Input.Tap(&PC, EKeys::Three);
				LastActionAt = Time;
			}
			else if (Me->Combat->CooldownLeft(ECalAction::Fire) <= 0.05f)
			{
				Input.Tap(&PC, EKeys::One);
				LastActionAt = Time;
			}
			else if (Me->Combat->CooldownLeft(ECalAction::Frost) <= 0.05f)
			{
				Input.Tap(&PC, EKeys::Two);
				LastActionAt = Time;
			}
			else if (Me->Combat->CooldownLeft(ECalAction::Volley) <= 0.05f)
			{
				Input.Tap(&PC, EKeys::Four);
				LastActionAt = Time;
			}
			else
			{
				Input.Hold(&PC, EKeys::LeftMouseButton, true);
				bHoldingDraw = true;
				DrawStartedAt = Time;
			}
		}

		void TickMenderCombat(ACalyxController& PC, ACalyxCharacter* Me, ABellowBull* Bull, float Time, float SafeDt)
		{
			UWorld* W = World.Get();
			const FVector ArenaCenter = Bull->ArenaCenterLocation();
			const FVector BullPos = Bull->GetActorLocation();
			const FVector MyPos = Me->GetActorLocation();
			const FVector TankAxis = ComputeTankAxis2D(BullPos, ArenaCenter);
			const FVector Perp(-TankAxis.Y, TankAxis.X, 0.0);

			ACalyxCharacter* BurningAlly = FindBurningAlly(W, Me);
			ACalyxCharacter* DownedAlly  = FindDownedAlly(W, Me);
			ACalyxCharacter* InjuredAlly = FindMostInjuredStandingAlly(W, Me);
			ACalyxCharacter* Vanguard    = FindPeerByPrimaryWeapon(W, Me, ECalyxWeapon::Spear);
			ACalyxCharacter* Bruiser     = FindPeerByPrimaryWeapon(W, Me, ECalyxWeapon::Maul);

			if (DownedAlly && Me->Combat)
			{
				if (bHoldingHealBeam)
				{
					Input.Hold(&PC, EKeys::RightMouseButton, false);
					bHoldingHealBeam = false;
				}
				const FVector DownPos = DownedAlly->GetActorLocation();
				const float DistDown = static_cast<float>(FVector::Dist2D(MyPos, DownPos));
				float YawErr = 0.f, PitchErr = 0.f;
				AimAtPoint(&PC, Me, DownPos + FVector(0.f, 0.f, 24.f), SafeDt, false, YawErr, PitchErr);

				if (Me->Combat->CooldownLeft(ECalAction::Beacon) <= 0.05f && YawErr < 14.f && (Time - LastActionAt) >= 0.4f)
				{
					Input.Tap(&PC, EKeys::Four);
					LastActionAt = Time;
				}
				if (DistDown > 190.f)
				{
					SteerWithWASD(&PC, Input, DownPos - MyPos);
					Input.Hold(&PC, EKeys::LeftShift, true);
				}
				else
				{
					SteerWithWASD(&PC, Input, FVector::ZeroVector);
					Input.Hold(&PC, EKeys::LeftShift, false);
					if (Me->Hunt && !Me->Hunt->IsRescuing() && (Time - LastActionAt) >= 0.6f)
					{
						Input.Tap(&PC, EKeys::F);
						LastActionAt = Time;
					}
				}
				return;
			}

			if (Time < CircleAimUntil)
			{
				SteerWithWASD(&PC, Input, FVector::ZeroVector);
				Input.Hold(&PC, EKeys::LeftShift, false);
				float YawErr = 0.f, PitchErr = 0.f;
				AimAtPoint(&PC, Me, CircleAim, SafeDt, false, YawErr, PitchErr);
				return;
			}

			// West-SW support flank, stepping to safe 90-deg South flank (BullPos + Perp*-340) when a Burning
			// ally is out of Purge range (650 cm), staying strictly outside Bull's +/-55 deg East cone.
			FVector Goal = ClampToCombatFloor(BullPos - TankAxis * 620.f + Perp * -260.f, ArenaCenter);
			if (BurningAlly)
			{
				const float DistToBurn = static_cast<float>(FVector::Dist2D(MyPos, BurningAlly->GetActorLocation()));
				if (DistToBurn > 520.f)
				{
					const FVector AllyPos = BurningAlly->GetActorLocation();
					const bool bAllyOnEast = FVector::DotProduct((AllyPos - BullPos).GetSafeNormal2D(), TankAxis) > 0.35f;
					Goal = bAllyOnEast
						? ClampToCombatFloor(BullPos + Perp * -340.f, ArenaCenter)
						: ClampToCombatFloor(AllyPos - TankAxis * 220.f, ArenaCenter);
				}
			}
			else if (InjuredAlly && FVector::Dist2D(MyPos, InjuredAlly->GetActorLocation()) > 1050.f)
			{
				Goal = ClampToCombatFloor(BullPos - TankAxis * 480.f + Perp * -240.f, ArenaCenter);
			}

			if (!Me->Combat)
			{
				return;
			}

			enum class EMenderIntent : uint8 { Idle, Purge, Mark, Circle, Beacon, HealBeam };
			EMenderIntent Intent = EMenderIntent::Idle;
			FVector AimAt = Bull->TargetCenter();
			bool bUseShoulderRay = true;

			if (BurningAlly && Me->Combat->CooldownLeft(ECalAction::Purge) <= 0.05f
				&& FVector::Dist2D(MyPos, BurningAlly->GetActorLocation()) <= 600.f)
			{
				Intent = EMenderIntent::Purge;
				AimAt = BurningAlly->GetActorLocation() + FVector(0.f, 0.f, 42.f);
				bUseShoulderRay = false;
			}
			else if (Time >= 1.8f && !Bull->MarkedFor(Me) && Me->Combat->CooldownLeft(ECalAction::Mark) <= 0.05f)
			{
				Intent = EMenderIntent::Mark;
				AimAt = Bull->TargetCenter();
				bUseShoulderRay = true;
			}
			else if (InjuredAlly && !bSawCircle && Me->Combat->CooldownLeft(ECalAction::Circle) <= 0.05f
				&& FVector::Dist2D(MyPos, InjuredAlly->GetActorLocation()) <= 1300.f)
			{
				Intent = EMenderIntent::Circle;
				AimAt = InjuredAlly->GetActorLocation() - FVector(0.f, 0.f, 78.f);
				bUseShoulderRay = false;
			}
			// A shield cast during Charge can absorb all damage and prevent Burn.
			// Shield the group after the actual cleanse, while the tank holds aggro.
			else if (!bSawBeacon && bSawCircle && bSawCleanse
				&& Me->Combat->CooldownLeft(ECalAction::Beacon) <= 0.05f
				&& (Vanguard || Bruiser))
			{
				ACalyxCharacter* ShieldTarget = Vanguard ? Vanguard : Bruiser;
				Intent = EMenderIntent::Beacon;
				AimAt = ShieldTarget->GetActorLocation() + FVector(0.f, 0.f, 42.f);
				bUseShoulderRay = false;
			}
			else if (InjuredAlly && !bSawBeam && FVector::Dist2D(MyPos, InjuredAlly->GetActorLocation()) <= 1650.f)
			{
				Intent = EMenderIntent::HealBeam;
				AimAt = InjuredAlly->GetActorLocation() + FVector(0.f, 0.f, 42.f);
				bUseShoulderRay = false;
			}
			else if (InjuredAlly && Me->Combat->CooldownLeft(ECalAction::Circle) <= 0.05f
				&& FVector::Dist2D(MyPos, InjuredAlly->GetActorLocation()) <= 1300.f)
			{
				Intent = EMenderIntent::Circle;
				AimAt = InjuredAlly->GetActorLocation() - FVector(0.f, 0.f, 78.f);
				bUseShoulderRay = false;
			}
			else if (InjuredAlly && FVector::Dist2D(MyPos, InjuredAlly->GetActorLocation()) <= 1650.f)
			{
				Intent = EMenderIntent::HealBeam;
				AimAt = InjuredAlly->GetActorLocation() + FVector(0.f, 0.f, 42.f);
				bUseShoulderRay = false;
			}

			if (Intent == EMenderIntent::Circle && InjuredAlly)
			{
				// Stop to place the reticle at ground level. The horizontal range is
				// very sensitive to small pitch errors when the beam is almost flat.
				AimAt.Z = InjuredAlly->GetActorLocation().Z - InjuredAlly->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
				Goal = MyPos;
			}
			const FVector ToGoal = Goal - MyPos;
			const float GoalDist = static_cast<float>(ToGoal.Size2D());
			if (GoalDist > 90.f)
			{
				SteerWithWASD(&PC, Input, ToGoal);
				Input.Hold(&PC, EKeys::LeftShift, GoalDist > 350.f && !bHoldingHealBeam);
			}
			else
			{
				SteerWithWASD(&PC, Input, FVector::ZeroVector);
				Input.Hold(&PC, EKeys::LeftShift, false);
			}

			float YawErr = 0.f, PitchErr = 0.f;
			AimAtPoint(&PC, Me, AimAt, SafeDt, bUseShoulderRay, YawErr, PitchErr);

			if (bHoldingHealBeam)
			{
				if (Intent != EMenderIntent::HealBeam || (Time - HealBeamStartedAt) >= 1.35f)
				{
					Input.Hold(&PC, EKeys::RightMouseButton, false);
					bHoldingHealBeam = false;
					LastActionAt = Time;
				}
				return;
			}

			if (Intent == EMenderIntent::HealBeam)
			{
				if (YawErr <= 14.f && PitchErr <= 14.f)
				{
					if (Me->bAiming)
					{
						Input.Hold(&PC, EKeys::RightMouseButton, false);
						return;
					}
					Input.Hold(&PC, EKeys::RightMouseButton, true);
					bHoldingHealBeam = true;
					HealBeamStartedAt = Time;
				}
				return;
			}

			Input.Hold(&PC, EKeys::RightMouseButton, false);
			if ((Time - LastActionAt) < 0.45f)
			{
				return;
			}

			if (Intent == EMenderIntent::Purge)
			{
				Input.Tap(&PC, EKeys::Two);
				LastActionAt = Time;
			}
			else if (Intent == EMenderIntent::Mark && YawErr <= 8.f && PitchErr <= 8.f)
			{
				Input.Tap(&PC, EKeys::Three);
				LastActionAt = Time;
			}
			else if (Intent == EMenderIntent::Circle && YawErr <= 3.f && PitchErr <= 2.f)
			{
				CircleAim = AimAt;
				CircleAimUntil = Time + CalyxWeapons::Get(ECalAction::Circle).WindupSec + 0.24f;
				Input.Tap(&PC, EKeys::One);
				LastActionAt = Time;
			}
			else if (Intent == EMenderIntent::Beacon && YawErr <= 12.f && PitchErr <= 12.f)
			{
				Input.Tap(&PC, EKeys::Four);
				LastActionAt = Time;
			}
		}

		void TickCasterCombat(ACalyxController& PC, ACalyxCharacter* Me, ABellowBull* Bull, float Time, float SafeDt)
		{
			const FVector ArenaCenter = Bull->ArenaCenterLocation();
			const FVector BullPos = Bull->GetActorLocation();
			const FVector MyPos = Me->GetActorLocation();
			const FVector TankAxis = ComputeTankAxis2D(BullPos, ArenaCenter);
			const FVector Perp(-TankAxis.Y, TankAxis.X, 0.0);

			// Stand on West-SW caster flank (~1070 cm from Bull, well inside Blaze/Tether/Nova 2000 cm
			// and Overload Beam 2200 cm range, strictly opposite Vanguard's East tank cone).
			const FVector Goal = ClampToCombatFloor(BullPos - TankAxis * 1020.f + Perp * -340.f, ArenaCenter);
			const FVector ToGoal = Goal - MyPos;
			const float GoalDist = static_cast<float>(ToGoal.Size2D());

			float YawErr = 0.f, PitchErr = 0.f;
			AimAtPoint(&PC, Me, Bull->TargetCenter(), SafeDt, true, YawErr, PitchErr);

			// Keep rock-steady footing while channeling Overload Beam so every pulse pierces the Bull!
			const bool bChannelingBeam = Me->Combat && Me->Combat->IsChanneling();
			if (GoalDist > 130.f && !bChannelingBeam)
			{
				SteerWithWASD(&PC, Input, ToGoal);
				Input.Hold(&PC, EKeys::LeftShift, GoalDist > 420.f && !bHoldingPulseLob);
			}
			else
			{
				SteerWithWASD(&PC, Input, FVector::ZeroVector);
				Input.Hold(&PC, EKeys::LeftShift, false);
			}

			if (Time < 2.2f || !Me->Combat)
			{
				Input.Hold(&PC, EKeys::RightMouseButton, false);
				return;
			}

			// Complete charged PulseLob release cleanly.
			if (bHoldingPulseLob)
			{
				if ((Time - PulseLobStartedAt) >= 0.80f || !Me->Combat->IsSecondaryCharging())
				{
					Input.Hold(&PC, EKeys::RightMouseButton, false);
					bHoldingPulseLob = false;
					LastActionAt = Time;
				}
				return;
			}

			if (bChannelingBeam)
			{
				return;
			}

			// Genuine co-op DPS restraint if Caster finished all 4 Pulse skills and Bull is low while Mender wraps up.
			const bool bAllFourPulseDone = PulseBlazeHits >= 2 && PulseTetherHits >= 1 && PulseNovaHits >= 1 && PulseBeamHits >= 2;
			if (bAllFourPulseDone && WaitForSupport(Bull, Time))
			{
				return;
			}

			if (YawErr > 9.f || PitchErr > 9.f || (Time - LastActionAt) < 0.42f)
			{
				return;
			}

			// Deterministic execution of ALL 4 Pulse Staff skills + PulseLob + PulseBolt:
			// 1 Blaze Bomb (impact + pool ticks) -> 2 Shock Tether -> 3 Cryo Nova -> 4 Overload Beam (multi-tick) -> PulseLob -> PulseBolt.
			if (PulseBlazeHits < 2 && Me->Combat->CooldownLeft(ECalAction::Blaze) <= 0.05f)
			{
				Input.Tap(&PC, EKeys::One);
				LastActionAt = Time;
			}
			else if (PulseTetherHits < 1 && Me->Combat->CooldownLeft(ECalAction::Tether) <= 0.05f)
			{
				Input.Tap(&PC, EKeys::Two);
				LastActionAt = Time;
			}
			else if (PulseNovaHits < 1 && Me->Combat->CooldownLeft(ECalAction::Nova) <= 0.05f)
			{
				Input.Tap(&PC, EKeys::Three);
				LastActionAt = Time;
			}
			else if (PulseBeamHits < 2 && Me->Combat->CooldownLeft(ECalAction::Beam) <= 0.05f)
			{
				Input.Tap(&PC, EKeys::Four);
				LastActionAt = Time;
			}
			else if (PulseBasicHits == 0 && !Me->bAiming)
			{
				Input.Hold(&PC, EKeys::RightMouseButton, true);
				bHoldingPulseLob = true;
				PulseLobStartedAt = Time;
			}
			else
			{
				if (Me->Combat->CooldownLeft(ECalAction::Blaze) <= 0.05f)
				{
					Input.Tap(&PC, EKeys::One);
					LastActionAt = Time;
				}
				else if (Me->Combat->CooldownLeft(ECalAction::Nova) <= 0.05f)
				{
					Input.Tap(&PC, EKeys::Three);
					LastActionAt = Time;
				}
				else if (Me->Combat->CooldownLeft(ECalAction::Tether) <= 0.05f)
				{
					Input.Tap(&PC, EKeys::Two);
					LastActionAt = Time;
				}
				else if (Me->Combat->CooldownLeft(ECalAction::Beam) <= 0.05f)
				{
					Input.Tap(&PC, EKeys::Four);
					LastActionAt = Time;
				}
				else
				{
					Input.Tap(&PC, EKeys::LeftMouseButton);
					LastActionAt = Time;
				}
			}
		}

		void EmitProgressAndFinish(ACalyxController& PC, ACalyxCharacter* Me, const ABellowBull* Bull)
		{
			UWorld* W = World.Get();
			const UCalyxProfileComponent& Profile = *Me->Profile;
			const FCalProgress& P = Profile.Progress();

			// Wire-level COND_OwnerOnly privacy + public weapon-pair replication audit across remote peers.
			int32 RemotePawns = 0;
			int32 RemoteOutfitsActive = 0;
			int32 RemotePrivateLeaks = 0;
			TSet<uint8> SeenPrimaryWeapons;
			SeenPrimaryWeapons.Add(static_cast<uint8>(Profile.Worn().Primary));

			for (TActorIterator<ACalyxCharacter> It(W); It; ++It)
			{
				const ACalyxCharacter* Other = *It;
				if (!IsValid(Other) || Other == Me || Other->IsActorBeingDestroyed())
				{
					continue;
				}
				++RemotePawns;
				const UCalyxProfileComponent* OP = Other->Profile.Get();
				if (!OP) continue;
				if (OP->Worn().bActive)
				{
					++RemoteOutfitsActive;
					SeenPrimaryWeapons.Add(static_cast<uint8>(OP->Worn().Primary));
				}
				const FCalProgress& OProg = OP->Progress();
				if (OP->LocalSlot() != 0 || OProg.Revision != 0 || !OProg.Name.IsEmpty()
					|| OProg.Items.Num() != 0 || OProg.XP != 0
					|| OProg.SpearXP != 0 || OProg.BowXP != 0 || OProg.MaulXP != 0
					|| OProg.PulseXP != 0 || OProg.MenderXP != 0
					|| OProg.Shards != 0 || OProg.Salvage != 0)
				{
					++RemotePrivateLeaks;
				}
			}
			// Roles 1 & 3 share Spear/Bow primary; Roles 2, 4, 5 have Maul, Mender, Pulse -> 4 distinct primaries in 5p, 3 in 4p.
			const int32 DistinctPrimaries = SeenPrimaryWeapons.Num();
			const int32 ExpectedDistinctPrimaries = (NumRoles >= RoleCaster) ? 4 : 3;

			FCalyxTelemetry::Event(W, TEXT("role_progress"), FString::Printf(
				TEXT("\"role\":%d,\"slot\":%d,\"name\":\"%s\",\"rev\":%d,\"xp\":%d,\"spearXp\":%d,\"bowXp\":%d,\"maulXp\":%d,\"pulseXp\":%d,\"menderXp\":%d,\"shards\":%d,\"salvage\":%d,\"items\":%d,\"bag\":%d,\"primary\":%d,\"secondary\":%d,\"active\":%d,\"remotePawns\":%d,\"remoteOutfits\":%d,\"distinctPrimaries\":%d,\"privateLeaks\":%d,\"totalHits\":%d,\"maulCleave\":%d,\"maulWhirlwind\":%d,\"maulLeap\":%d,\"maulBasic\":%d,\"bowHits\":%d,\"bowWeak\":%d,\"bowMarkedWeak\":%d,\"bowSkills\":%d,\"pulseBlaze\":%d,\"pulseTether\":%d,\"pulseNova\":%d,\"pulseBeam\":%d,\"pulseBasic\":%d,\"tauntHits\":%d,\"lungeHits\":%d,\"slamHits\":%d,\"overdrive\":%d,\"guard\":%d,\"marked\":%d,\"circle\":%d,\"beam\":%d,\"burn\":%d,\"cleanse\":%d,\"beacon\":%d,\"claimed\":%d"),
				Role, Profile.LocalSlot(), *EscapeJson(P.Name), P.Revision, P.XP,
				P.SpearXP, P.BowXP, P.MaulXP, P.PulseXP, P.MenderXP,
				P.Shards, P.Salvage, P.Items.Num(), CalyxGear::BagCount(P),
				static_cast<int32>(Profile.Worn().Primary), static_cast<int32>(Profile.Worn().Secondary),
				static_cast<int32>(Me->Weapon),
				RemotePawns, RemoteOutfitsActive, DistinctPrimaries, RemotePrivateLeaks,
				TotalBullHits, MaulCleaveHits, MaulWhirlwindHits, MaulLeapHits, MaulBasicHits,
				BowHits, BowWeakHits, BowMarkedWeakHits, BowSkillHits,
				PulseBlazeHits, PulseTetherHits, PulseNovaHits, PulseBeamHits, PulseBasicHits,
				SpearTauntHits, SpearLungeHits, SpearSlamHits,
				bSawOverdrive ? 1 : 0, bSawGuard ? 1 : 0, bSawMarkedOnBull ? 1 : 0,
				bSawCircle ? 1 : 0, bSawBeam ? 1 : 0, bSawBurn ? 1 : 0,
				bSawCleanse ? 1 : 0, bSawBeacon ? 1 : 0, bClaimed ? 1 : 0));

			TArray<FString> ClientErrors;
			if (!bClaimed) ClientErrors.Add(TEXT("not_claimed"));
			if (RemotePrivateLeaks != 0) ClientErrors.Add(FString::Printf(TEXT("private_leaks=%d"), RemotePrivateLeaks));
			if (RemoteOutfitsActive < NumRoles - 1) ClientErrors.Add(FString::Printf(TEXT("remote_outfits=%d"), RemoteOutfitsActive));
			if (DistinctPrimaries < ExpectedDistinctPrimaries)
			{
				ClientErrors.Add(FString::Printf(TEXT("distinct_primaries=%d<%d"), DistinctPrimaries, ExpectedDistinctPrimaries));
			}
			if (!bSawMarkedOnBull) ClientErrors.Add(TEXT("mark_not_replicated"));
			if (!bSawCircle) ClientErrors.Add(TEXT("circle_not_replicated"));

			if (Role == RoleVanguard)
			{
				if (!bSawGuard) ClientErrors.Add(TEXT("vanguard_guard_missing"));
				if (SpearTauntHits + SpearLungeHits + SpearThrustHits + SpearSlamHits <= 0) ClientErrors.Add(TEXT("vanguard_no_hits"));
			}
			else if (Role == RoleBruiser)
			{
				if (!bSawOverdrive) ClientErrors.Add(TEXT("maul_overdrive_missing"));
				if (MaulCleaveHits < 1) ClientErrors.Add(TEXT("maul_cleave_hit_missing"));
				if (MaulWhirlwindHits < 2) ClientErrors.Add(FString::Printf(TEXT("maul_whirlwind_hits=%d"), MaulWhirlwindHits));
				if (MaulLeapHits < 1) ClientErrors.Add(TEXT("maul_leap_hit_missing"));
			}
			else if (Role == RoleRanger)
			{
				if (BowHits < 1) ClientErrors.Add(TEXT("bow_hits_missing"));
				if (BowMarkedWeakHits < 1) ClientErrors.Add(TEXT("bow_marked_weak_hit_missing"));
			}
			else if (Role == RoleMender)
			{
				if (TotalBullHits != 0) ClientErrors.Add(FString::Printf(TEXT("mender_dealt_damage_hits=%d"), TotalBullHits));
				if (!bSawCleanse) ClientErrors.Add(TEXT("mender_cleanse_missing"));
				if (!bSawBeam) ClientErrors.Add(TEXT("mender_beam_missing"));
				if (!bSawBeacon) ClientErrors.Add(TEXT("mender_beacon_missing"));
			}
			else if (Role == RoleCaster)
			{
				if (PulseBlazeHits < 2) ClientErrors.Add(FString::Printf(TEXT("pulse_blaze_hits=%d"), PulseBlazeHits));
				if (PulseTetherHits < 1) ClientErrors.Add(TEXT("pulse_tether_hit_missing"));
				if (PulseNovaHits < 1) ClientErrors.Add(TEXT("pulse_nova_hit_missing"));
				if (PulseBeamHits < 2) ClientErrors.Add(FString::Printf(TEXT("pulse_beam_hits=%d"), PulseBeamHits));
			}

			if (ClientErrors.IsEmpty())
			{
				FinishClient(PC, true, TEXT("ok"));
			}
			else
			{
				FinishClient(PC, false, FString::Join(ClientErrors, TEXT("; ")));
			}
		}

		void FinishClient(ACalyxController& PC, bool bOk, const FString& Detail);

		void Tick(ACalyxController& PC, float Dt)
		{
			if (bFinished)
			{
				Input.ReleaseAll(&PC);
				return;
			}
			UWorld* W = PC.GetWorld();
			if (!W)
			{
				return;
			}
			if (FAssetCompilingManager::Get().GetNumRemainingAssets() > 0)
			{
				return;
			}

			const double NowWall = FPlatformTime::Seconds();
			if ((NowWall - StartedWall) > (ArmorySetupTimeoutSec + FightTimeoutSec))
			{
				FinishClient(PC, false, TEXT("client_global_timeout"));
				return;
			}

			Input.ReleasePending(&PC);

			ACalyxCharacter* Me = Cast<ACalyxCharacter>(PC.GetPawn());
			if (!IsValid(Me) || !Me->Profile)
			{
				return;
			}

			if (!TickOnboardingAndArmory(PC, Me, NowWall))
			{
				Input.ReleaseAll(&PC);
				return;
			}

			const ACalyxGameState* GS = W->GetGameState<ACalyxGameState>();
			if (!GS || GS->GoTime <= 0.0 || !Me->Hunt || !Me->Hunt->IsInFoundry())
			{
				Input.ReleaseAll(&PC);
				return;
			}

			const float Time = static_cast<float>(GS->GetServerWorldTimeSeconds() - GS->GoTime);
			if (Time < 0.f)
			{
				Input.ReleaseAll(&PC);
				return;
			}

			if (!bCapturedInitialSalvage)
			{
				InitialSalvage = Me->Hunt->Salvage;
				bCapturedInitialSalvage = true;
			}

			ABellowBull* Bull = FindBull(W);
			if (!Bull)
			{
				Input.ReleaseAll(&PC);
				return;
			}

			RecordHitReceipts(W, Me, Bull);
			ObserveReplicatedSupportAndMark(W, Me, Bull);

			const float SafeDt = FMath::Clamp(Dt > 0.f ? Dt : W->GetDeltaSeconds(), 0.001f, 0.1f);

			if (Bull->IsDead())
			{
				if (DeathObservedAt < 0.f)
				{
					DeathObservedAt = Time;
					NextClaimTapAt = Time + 0.35f + static_cast<float>(Role) * 0.06f;
				}
				Input.Hold(&PC, EKeys::LeftMouseButton, false);
				Input.Hold(&PC, EKeys::RightMouseButton, false);
				bHoldingDraw = false;
				bHoldingMaulSmash = false;
				bHoldingPulseLob = false;
				bHoldingHealBeam = false;

				const bool bProfileSaved = !Me->Profile->Busy()
					&& Me->Profile->Playing()
					&& Me->Profile->Progress().Salvage > InitialSalvage
					&& Me->Profile->Progress().XP > 0
					&& Me->Profile->Progress().Shards > 0
					&& Me->Hunt->Salvage > InitialSalvage;

				if (bProfileSaved)
				{
					bClaimed = true;
					Input.ReleaseAll(&PC);
					EmitProgressAndFinish(PC, Me, Bull);
					return;
				}
				if ((Time - DeathObservedAt) >= static_cast<float>(PostKillClaimMaxWaitSec - 1.5))
				{
					Input.ReleaseAll(&PC);
					EmitProgressAndFinish(PC, Me, Bull);
					return;
				}

				// Approach staggered near-side spot around dead Bull via real WASD and tap F to claim.
				const FVector BullPos = Bull->GetActorLocation();
				const FVector ArenaCenter = Bull->ArenaCenterLocation();
				const float AngleStep = 360.f / static_cast<float>(FMath::Max(1, NumRoles));
				const float AngleRad = FMath::DegreesToRadians(static_cast<float>(Role - 1) * AngleStep + 25.f);
				const FVector ClaimGoal = ClampToCombatFloor(
					BullPos + FVector(FMath::Cos(AngleRad), FMath::Sin(AngleRad), 0.f) * 290.f, ArenaCenter);
				const FVector ToGoal = ClaimGoal - Me->GetActorLocation();
				const float DistToBull = static_cast<float>(FVector::Dist2D(Me->GetActorLocation(), BullPos));

				float YawErr = 0.f, PitchErr = 0.f;
				AimAtPoint(&PC, Me, BullPos + FVector(0.f, 0.f, 60.f), SafeDt, false, YawErr, PitchErr);
				if (ToGoal.Size2D() > 75.f)
				{
					SteerWithWASD(&PC, Input, ToGoal);
					Input.Hold(&PC, EKeys::LeftShift, ToGoal.Size2D() > 320.f);
				}
				else
				{
					SteerWithWASD(&PC, Input, FVector::ZeroVector);
					Input.Hold(&PC, EKeys::LeftShift, false);
				}
				if (DistToBull <= (ABellowBull::LootClaimRadius - 60.f) && Time >= NextClaimTapAt)
				{
					Input.Tap(&PC, EKeys::F);
					++ClaimAttempts;
					NextClaimTapAt = Time + 0.75f;
				}
				return;
			}

			if (Me->Hunt->IsDefeated() || Me->Hunt->IsRescuing())
			{
				Input.ReleaseAll(&PC);
				return;
			}

			switch (Role)
			{
			case RoleVanguard: TickVanguardCombat(PC, Me, Bull, Time, SafeDt); break;
			case RoleBruiser:  TickBruiserCombat(PC, Me, Bull, Time, SafeDt);  break;
			case RoleRanger:   TickRangerCombat(PC, Me, Bull, Time, SafeDt);   break;
			case RoleMender:   TickMenderCombat(PC, Me, Bull, Time, SafeDt);   break;
			case RoleCaster:   TickCasterCombat(PC, Me, Bull, Time, SafeDt);   break;
			default: break;
			}
		}
	};

	struct FClientGroupCoordinator
	{
		TMap<int32, FClientRoleRunner> Runners;
		TSet<int32> FinishedRoles;
		int32 NumRoles = MaxRoleCount;
		bool bAnyFailed = false;
		bool bExitRequested = false;

		FClientRoleRunner& GetOrCreate(int32 Role, int32 InNumRoles, UWorld* World, bool bGrouped)
		{
			NumRoles = FMath::Clamp(InNumRoles, 4, MaxRoleCount);
			FClientRoleRunner* Existing = Runners.Find(Role);
			if (!Existing || Existing->World.Get() != World)
			{
				FClientRoleRunner& Created = Runners.FindOrAdd(Role);
				Created.Reset(Role, NumRoles, World, bGrouped);
				return Created;
			}
			return *Existing;
		}
	};

	FClientGroupCoordinator& ClientCoordinator()
	{
		static FClientGroupCoordinator Coord;
		return Coord;
	}

	void FClientRoleRunner::FinishClient(ACalyxController& PC, bool bOk, const FString& Detail)
	{
		if (bFinished) return;
		bFinished = true;
		bPassed = bOk;
		Input.ReleaseAll(&PC);

		if (bOk)
		{
			UE_LOG(LogCalyx, Display, TEXT("ROLECHECK PASS role=%d"), Role);
		}
		else
		{
			UE_LOG(LogCalyx, Error, TEXT("ROLECHECK FAIL role=%d %s"), Role, *Detail);
		}

		FClientGroupCoordinator& Coord = ClientCoordinator();
		if (!bGrouped)
		{
			Coord.bExitRequested = true;
			FCalyxTelemetry::Close();
			FPlatformMisc::RequestExit(false);
			return;
		}

		// A setup failure makes the fixture impossible. Once the Bull has fallen,
		// let each client finish its own claim even if a different role missed a
		// combat cue. Otherwise an exit can look like a failed database write.
		Coord.bAnyFailed |= !bOk;
		Coord.FinishedRoles.Add(Role);
		const bool bAbortSetup = !bOk && DeathObservedAt < 0.f;
		if (!Coord.bExitRequested && (bAbortSetup || Coord.FinishedRoles.Num() == Coord.NumRoles))
		{
			Coord.bExitRequested = true;
			if (Coord.bAnyFailed)
			{
				UE_LOG(LogCalyx, Error, TEXT("ROLECHECK GROUP FAIL finished=%d roles=%d"), Coord.FinishedRoles.Num(), Coord.NumRoles);
			}
			else
			{
				UE_LOG(LogCalyx, Display, TEXT("ROLECHECK GROUP PASS roles=%d"), Coord.NumRoles);
			}
			FCalyxTelemetry::Close();
			FPlatformMisc::RequestExit(false);
		}
	}
} // namespace

// =========================================================================
// Public Entry Points (Editor-only)
// =========================================================================

bool IsServerEnabled()
{
	return IsRunningDedicatedServer() && FParse::Param(FCommandLine::Get(), TEXT("CalyxRoleCheck")) && UsesIsolatedTestProfiles();
}

bool IsClientEnabled()
{
	return (ParseClientRole() > 0 || IsGroupedClientMode()) && UsesIsolatedTestProfiles();
}

int32 ActiveRoleCount()
{
	return ParseConfiguredRoleCount();
}

void SpawnTestBoss(UWorld* World)
{
	if (!World || World->GetNetMode() == NM_Client)
	{
		return;
	}
	if (ABellowBull* Existing = FindBull(World))
	{
		ServerRunner().Bull = Existing;
		return;
	}
	const FVector Home = BellowBullRules::DefaultArenaCenter() + BellowBullRules::HomeOffset();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ABellowBull* Spawned = World->SpawnActor<ABellowBull>(
		Home,
		FRotator(0.f, BellowBullRules::HomeYawDeg, 0.f),
		Params);
	ServerRunner().Bull = Spawned;
	UE_LOG(LogCalyx, Display, TEXT("ROLECHECK SERVER spawned Alpha Bellow-Bull at %s"), *Home.ToCompactString());
}

void TickServer(UWorld* World, float /*Dt*/)
{
	if (!IsServerEnabled() || !World || World->GetNetMode() == NM_Client)
	{
		return;
	}
	const int32 NumRoles = ParseConfiguredRoleCount();
	FServerRunner& Runner = ServerRunner();
	if (!Runner.bInitialized || Runner.World.Get() != World || Runner.NumRoles != NumRoles)
	{
		Runner.Reset(World, NumRoles);
	}
	Runner.Tick(World);
}

void TickClient(ACalyxController& PC, float Dt)
{
	if (!IsClientEnabled() || !PC.IsLocalController())
	{
		return;
	}
	const bool bGrouped = IsGroupedClientMode();
	const int32 NumRoles = ParseConfiguredRoleCount();
	UWorld* World = PC.GetWorld();
	if (!World)
	{
		return;
	}
	if (bGrouped)
	{
		TickHuntClientGroup(&PC, Dt);
		if (ClientCoordinator().bExitRequested)
		{
			return;
		}
		const int32 Role = GetHuntGuestClientIndex(World) + 1; // 0 (main) -> Role 1, 1..4 -> Roles 2..5
		if (Role < 1 || Role > NumRoles)
		{
			return;
		}
		ClientCoordinator().GetOrCreate(Role, NumRoles, World, true).Tick(PC, Dt);
		return;
	}

	const int32 Role = ParseClientRole();
	if (Role < 1 || Role > NumRoles)
	{
		return;
	}
	ClientCoordinator().GetOrCreate(Role, NumRoles, World, false).Tick(PC, Dt);
}

} // namespace CalyxRoleCheck

#endif // WITH_EDITOR
