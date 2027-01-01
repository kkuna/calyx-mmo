#include "BullCheck.h"

#if WITH_EDITOR

#include "BellowBull.h"
#include "BellowBullRules.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxGuestSession.h"
#include "CalyxRescue.h"
#include "CalyxSocial.h"
#include "CalyxSupportComponent.h"
#include "CalyxWeaponData.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
#include "AssetCompilingManager.h"
#include "CollisionQueryParams.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"

namespace BullCheck
{
namespace
{
	// Safety timeouts (generous enough for 50 ms lag + optional 1280x720 offscreen render).
	constexpr double StartupWaitLimitSec = 85.0;
	constexpr double SoloActiveLimitSec = 330.0;
	constexpr double GroupActiveLimitSec = 420.0;
	constexpr double WipeActiveLimitSec = 95.0;
	constexpr double ServerMaxDurationSec = 480.0;

	// Safe combat floor clamp (inside 2350 cm pursuit disk and outside the safe arrival alcove).
	constexpr float CombatFloorRadiusCm = 2150.f;
	constexpr float SafeAlcoveMinFightX = -1620.f;

	int32 ParseClientRole()
	{
		int32 Role = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("CalyxBullCheckRole="), Role) && Role >= 1 && Role <= 3)
		{
			return Role;
		}
		return 0;
	}

	EScenario ParseScenario()
	{
		FString Name;
		if (FParse::Value(FCommandLine::Get(), TEXT("CalyxBullScenario="), Name))
		{
			if (Name.Equals(TEXT("group"), ESearchCase::IgnoreCase)) return EScenario::Group;
			if (Name.Equals(TEXT("wipe"), ESearchCase::IgnoreCase))  return EScenario::Wipe;
			if (Name.Equals(TEXT("solo"), ESearchCase::IgnoreCase))  return EScenario::Solo;
		}
		return EScenario::Solo;
	}

	const TCHAR* ScenarioName(EScenario S)
	{
		switch (S)
		{
		case EScenario::Solo:  return TEXT("solo");
		case EScenario::Group: return TEXT("group");
		case EScenario::Wipe:  return TEXT("wipe");
		default:               return TEXT("none");
		}
	}

	ABellowBull* FindBull(UWorld* World)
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

	/** Keeps movement destinations inside the flat foundry combat floor and outside the arrival alcove. */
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

	/** Exact match for CalyxStrikes.cpp over-shoulder sight line: Origin + (0,0,55) + Right*48 + Up*22. */
	FRotator SolveOverShoulderAim(const FVector& Origin, const FVector& TargetPoint)
	{
		FRotator Aim = (TargetPoint - (Origin + FVector(0.f, 0.f, 77.f))).Rotation();
		Aim.Roll = 0.f;
		for (int32 Iter = 0; Iter < 5; ++Iter)
		{
			const FRotationMatrix Basis(Aim);
			const FVector Sight = Origin + FVector(0.f, 0.f, 55.f)
				+ Basis.GetUnitAxis(EAxis::Y) * 48.f
				+ Basis.GetUnitAxis(EAxis::Z) * 22.f;
			FRotator Next = (TargetPoint - Sight).Rotation();
			Next.Roll = 0.f;
			Next.Pitch = FMath::Clamp(Next.Pitch, -55.f, 45.f);
			Aim = Next;
		}
		return Aim;
	}

	/** Mirrors CalyxStrikes.cpp two-trace bow sight/chest query to check whether our aim resolves a specific part. */
	bool ProbeBowShotPart(
		const UWorld& World,
		const ACalyxCharacter& Self,
		const ABellowBull& Bull,
		const FRotator& Aim,
		int32& OutPartIndex)
	{
		OutPartIndex = INDEX_NONE;
		const FVector Origin = Self.GetActorLocation();
		const FVector Chest = Origin + FVector(0.f, 0.f, 42.f);
		const FRotationMatrix Basis(Aim);
		const FVector Sight = Origin + FVector(0.f, 0.f, 55.f)
			+ Basis.GetUnitAxis(EAxis::Y) * 48.f
			+ Basis.GetUnitAxis(EAxis::Z) * 22.f;
		const FVector Forward = Aim.Vector();
		constexpr float Limit = 6000.f;

		FCollisionQueryParams Params(SCENE_QUERY_STAT(BullCheckShotProbe), false, &Self);
		FHitResult Focus;
		FVector Mark = Sight + Forward * Limit;
		if (World.LineTraceSingleByChannel(Focus, Sight, Mark, ECC_Visibility, Params))
		{
			Mark = Focus.ImpactPoint;
		}

		FVector Dir = (Mark - Chest).GetSafeNormal();
		if (Dir.IsNearlyZero())
		{
			Dir = Forward;
		}

		FHitResult Hit;
		if (!World.LineTraceSingleByChannel(Hit, Chest, Chest + Dir * Limit, ECC_Visibility, Params))
		{
			return false;
		}
		if (Hit.GetActor() != &Bull)
		{
			return false;
		}
		OutPartIndex = Bull.HitPart(Hit);
		return true;
	}

	/** Signed local yaw (deg, + right / - left) of Point relative to CastOrigin and CastDir2D. */
	float LocalBearingDeg(const FVector& Point, const FVector& CastOrigin, const FVector& CastDir2D)
	{
		FVector Fwd = CastDir2D;
		Fwd.Z = 0.0;
		if (!Fwd.Normalize())
		{
			return 0.f;
		}
		const FVector Right(-Fwd.Y, Fwd.X, 0.0);
		FVector Delta = Point - CastOrigin;
		Delta.Z = 0.0;
		if (Delta.SizeSquared2D() < 1.0)
		{
			return 0.f;
		}
		return static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(
			FVector::DotProduct(Right, Delta),
			FVector::DotProduct(Fwd, Delta))));
	}

	FString ResolveStableId(const ACalyxCharacter* Player)
	{
		if (!IsValid(Player))
		{
			return FString();
		}
		const FString& Id = Player->HuntGuestId();
		return !Id.IsEmpty() ? Id : FString::Printf(TEXT("seat:%u"), static_cast<uint32>(Player->Seat));
	}

	// =========================================================================
	// Authoritative Server Monitor (validates real combat, scaling, soak, revive, wipe)
	// =========================================================================

	struct FServerMonitor
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<ABellowBull> Bull;
		EScenario Scenario = EScenario::Solo;
		bool bSpawned = false;
		bool bFinished = false;
		double StartWallTime = 0.0;

		uint32 InitialEpoch = 0;
		uint32 LastHitSerial = 0;
		uint8 LastCastSerial = 0;
		EBellowBullPhase PrevPhase = EBellowBullPhase::Idle;

		// Solo & shared milestones
		bool bSawPeacefulAlcove = false;
		bool bSawEngaged = false;
		bool bSawSweepBeforeBreak = false;
		bool bSawValveBreak = false;
		bool bSawSafeFlankVentZeroDmg = false;
		bool bTrackingSafeFlankVent = false;
		TMap<FString, int32> SafeFlankStartHp;
		TSet<FString> PaidGuests;
		bool bSawKill = false;
		bool bSawDownedProgress = false;

		// Group scaling, soak & revive milestones
		int32 MaxScaledPlayersObserved = 0;
		int32 PrevMaxHp = 0;
		int32 PrevHp = 0;
		int32 PrevScaledPlayers = 0;
		bool bSawMidFightScaleUp = false;
		bool bScalingPreservedDamage = true;
		bool bSawGoldSoakContained = false;
		FVector LastPressureOrigin = FVector::ZeroVector;
		float LastPressureRadius = 0.f;
		int32 LastPressureRequiredSoakers = 1;
		bool bSawPlayerDowned = false;
		bool bSawReviveChannel = false;
		bool bSawReviveCompleted = false;
		TMap<FString, bool> PrevDownedByGuest;
		TMap<FString, int32> PrevHpByGuest;

		// Wipe recovery milestones
		bool bSawPreWipeDamage = false;
		bool bSawWipeDowned = false;
		bool bSawWipeAlcoveRespawn = false;
		bool bSawBossWipeReset = false;

		void Reset(UWorld* InWorld, EScenario InScenario)
		{
			*this = FServerMonitor();
			World = InWorld;
			Scenario = InScenario;
			StartWallTime = FPlatformTime::Seconds();
		}

		void Fail(const FString& Detail)
		{
			if (bFinished)
			{
				return;
			}
			bFinished = true;
			UE_LOG(LogCalyx, Error, TEXT("BULLCHECK SERVER FAIL scenario=%s %s"), ScenarioName(Scenario), *Detail);
			FCalyxTelemetry::Close();
		}

		void Pass(const FString& Detail)
		{
			if (bFinished)
			{
				return;
			}
			bFinished = true;
			UE_LOG(LogCalyx, Display, TEXT("BULLCHECK SERVER PASS scenario=%s %s"), ScenarioName(Scenario), *Detail);
			FCalyxTelemetry::Close();
		}
	};

	FServerMonitor& ServerState()
	{
		static FServerMonitor State;
		return State;
	}

	void LogServerHitBreadcrumb(const ABellowBull& Bull, uint32& InOutLastSerial)
	{
		const FBellowBullHitRep& Hit = Bull.LastHitInfo();
		if (Hit.Serial == 0 || Hit.Serial == InOutLastSerial)
		{
			return;
		}
		InOutLastSerial = Hit.Serial;
		const FCalMove& Move = CalyxWeapons::Get(Hit.Action);
		UE_LOG(LogCalyx, Display,
			TEXT("BULLCHECK SERVER hit action=%s dmg=%d part=%d weak=%d broke=%d hp=%d/%d mask=0x%02x scaled=%d phase=%s"),
			Move.Name, Hit.Damage, static_cast<int32>(Hit.PartIndex),
			Hit.IsWeak() ? 1 : 0, Hit.DidBreakPart() ? 1 : 0,
			Bull.Hp(), Bull.MaxHp(), static_cast<uint32>(Bull.BrokenMask()),
			Bull.ScaledPlayers(), Bull.CurrentPhaseName());
	}

	// =========================================================================
	// Client Real-Input AI Runner (Roles 1..3 across Solo, Group, and Wipe)
	// =========================================================================

	struct FClientRunner
	{
		enum class EStage : int32
		{
			WaitReady = 0,
			VerifyPeacefulAlcove = 1,

			// Solo flow
			Solo_PullAndWaitSweep = 10,
			Solo_BreakLeftValve = 11,
			Solo_SafeFlankVent = 12,
			Solo_FinishKill = 13,
			Solo_VerifyDeathDown = 14,

			// Group flow (Role 1 = Vanguard Tank, Role 2 = Archer/Downed volunteer, Role 3 = Late-Joiner/Rescuer)
			Group_Combat = 20,
			Group_VerifyKill = 21,

			// Wipe flow
			Wipe_PullAndDamage = 30,
			Wipe_SeekDeath = 31,
			Wipe_WaitAlcoveAndReset = 32,

			Done = -1,
		};

		TWeakObjectPtr<ACalyxController> OwnerPC;
		int32 Role = 0;
		EScenario Scenario = EScenario::Solo;
		EStage Stage = EStage::WaitReady;

		double ProcessStarted = 0.0;
		double ActiveStarted = 0.0;
		double StageEntered = 0.0;
		double ActionTime = 0.0;
		double AimSteadySince = 0.0;
		double LastInteractAt = -100.0;
		double LastDodgeAt = -100.0;
		double LastShotAt = -100.0;
		double BowDrawStartedAt = -100.0;

		bool bRenderMode = false;
		bool bAssetsReady = false;
		double AssetsSettledAt = 0.0;
		bool bPendingExit = false;
		FString ShotDir;

		bool bProfileRequested = false;
		bool bBowDrawing = false;
		int32 SubStep = 0;
		uint32 LastImpactSerial = 0;
		int32 HitsLanded = 0;
		uint32 InitialEpoch = 0;

		// Solo verification tracking
		bool bDodgedSweep = false;
		bool bEnteredSweepWithDodge = false;
		int32 PreSweepHp = 100;
		uint8 DodgedSweepCastSerial = 0;
		bool bVerifiedSafeFlank = false;
		int32 SafeFlankStartHp = 100;
		uint8 SafeFlankCastSerial = 0;

		// Group verification tracking (purely from replicated world state, zero party tags!)
		bool bLoggedLateJoinMilestone = false;
		bool bLateJoinVerified = false;
		uint8 LateJoinMask = 0;
		int32 LateJoinHp = 0;
		int32 LateJoinMaxHp = 0;
		bool bObservedGoldSoak = false;
		bool bObservedDowned = false;
		bool bObservedRevived = false;
		bool bRole2WasDowned = false;
		bool bRole3StartedRevive = false;
		int32 PeakScaledPlayers = 1;
		TSet<FString> TrackedDownedGuests;

		// Wipe verification tracking
		bool bWipeWasDowned = false;
		bool bWipeRespawnedAlcove = false;

		TSet<FString> CapturedShots;

		void Init(ACalyxController& PC, int32 InRole, EScenario InScenario)
		{
			*this = FClientRunner();
			OwnerPC = &PC;
			Role = InRole;
			Scenario = InScenario;
			ProcessStarted = FPlatformTime::Seconds();
			StageEntered = ProcessStarted;
			bRenderMode = FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"));
			if (bRenderMode && Role == 1)
			{
				FParse::Value(FCommandLine::Get(), TEXT("CalyxBullShots="), ShotDir);
			}
		}

		void Finish(bool bPassed, const FString& Detail)
		{
			if (Stage == EStage::Done || bPendingExit)
			{
				return;
			}
			UE_LOG(LogCalyx, Display, TEXT("BULLCHECK %s scenario=%s role=%d stage=%d %s"),
				bPassed ? TEXT("PASS") : TEXT("FAIL"), ScenarioName(Scenario), Role, static_cast<int32>(Stage), *Detail);
			if (bRenderMode && FScreenshotRequest::IsScreenshotRequested())
			{
				bPendingExit = true;
				return;
			}
			Stage = EStage::Done;
			FPlatformMisc::RequestExit(false);
		}

		void EnterStage(EStage NextStage, double Now)
		{
			Stage = NextStage;
			StageEntered = Now;
			ActionTime = 0.0;
			AimSteadySince = 0.0;
			SubStep = 0;
		}

		void CaptureShot(const TCHAR* Name)
		{
			if (!bRenderMode || Role != 1 || ShotDir.IsEmpty() || !Name)
			{
				return;
			}
			const FString Key(Name);
			if (CapturedShots.Contains(Key) || FScreenshotRequest::IsScreenshotRequested())
			{
				return;
			}
			CapturedShots.Add(Key);
			FScreenshotRequest::RequestScreenshot(ShotDir / (Key + TEXT(".png")), true, false);
		}

		void AimAt(ACalyxController& PC, const ACalyxCharacter& Self, const FVector& TargetPoint) const
		{
			PC.SetControlRotation(SolveOverShoulderAim(Self.GetActorLocation(), TargetPoint));
		}

		bool MoveToward(ACalyxCharacter& Self, const FVector& Dest, float ToleranceCm, bool bSprint = false) const
		{
			const FVector At = Self.GetActorLocation();
			const FVector Delta(Dest.X - At.X, Dest.Y - At.Y, 0.f);
			const float Dist = Delta.Size();
			if (Dist <= ToleranceCm)
			{
				Self.SetSprinting(false);
				return true;
			}
			const FVector Dir = Delta / Dist;
			Self.SetSprinting(bSprint && Dist > 240.f && Self.Combat && Self.Combat->CanSprint());
			Self.AddMovementInput(Dir, Dist > 90.f ? 1.f : 240.f / 550.f);
			return false;
		}

		double LastClaimAttempt = -5.0;

		bool CollectedSalvage(ACalyxCharacter& Self, const ABellowBull& Wreck, double Now)
		{
			if (!Wreck.IsDead())
			{
				Finish(false, TEXT("wreck reset before salvage was received"));
				return false;
			}
			const uint8 Mask = Wreck.SalvagePartMask();
			const int32 Expected = 1 + (Mask & 1) + ((Mask >> 1) & 1);
			if (Self.Hunt->Salvage > 0)
			{
				if (Self.Hunt->Salvage != Expected)
				{
					Finish(false, TEXT("wrong number of valve rewards"));
					return false;
				}
				return !Self.Hunt->HasUnclaimedSalvage(&Wreck);
			}
			if (Now - StageEntered > 17.0)
			{
				Finish(false, TEXT("personal salvage was never collected"));
				return false;
			}
			if (MoveToward(Self, Wreck.GetActorLocation(), 360.f, true)
				&& Self.Hunt->CanSalvage(&Wreck) && Now - LastClaimAttempt > 1.0)
			{
				LastClaimAttempt = Now;
				Self.Hunt->ServerInteract();
			}
			return false;
		}

		void ReleaseBowIfDrawing(ACalyxCharacter& Self)
		{
			if (bBowDrawing)
			{
				Self.Combat->PrimaryReleased();
				bBowDrawing = false;
			}
			Self.Combat->Guard(false);
		}

		/** Real Bow combat routine (prioritizes Tearblast -> Frost -> Fire -> Volley -> Full-Draw Zoomed Arrow). */
		void FireBowAt(
			ACalyxController& PC,
			ACalyxCharacter& Self,
			const ABellowBull& Bull,
			const FVector& AimPoint,
			double Now,
			bool bPreferTear,
			bool bAllowFireAndVolley)
		{
			AimAt(PC, Self, AimPoint);
			if (Self.Weapon != ECalyxWeapon::Bow)
			{
				ReleaseBowIfDrawing(Self);
				if (!Self.Combat->IsSwapping())
				{
					Self.SwapWeapon();
				}
				return;
			}

			if (bBowDrawing)
			{
				if (Self.Combat->Draw01() >= 0.95f || (Now - BowDrawStartedAt) >= 1.6)
				{
					Self.Combat->PrimaryReleased();
					Self.Combat->Guard(false);
					bBowDrawing = false;
					LastShotAt = Now;
				}
				return;
			}

			if (Self.Combat->Action() != ECalAction::None || Self.Combat->IsSwapping() || Self.IsDodging())
			{
				return;
			}

			// Brief settle before launching aimed shots.
			if (Now - LastShotAt < 0.16)
			{
				return;
			}

			if (bPreferTear && Self.Combat->CooldownLeft(ECalAction::Tear) <= 0.f)
			{
				Self.Combat->Guard(false);
				Self.Combat->SkillPressed(2); // Tearblast Shot
				LastShotAt = Now;
				return;
			}
			if (Self.Combat->CooldownLeft(ECalAction::Frost) <= 0.f)
			{
				Self.Combat->Guard(false);
				Self.Combat->SkillPressed(1); // Frost Arrow (Brittle/Exposed)
				LastShotAt = Now;
				return;
			}
			if (bAllowFireAndVolley && Self.Combat->CooldownLeft(ECalAction::Fire) <= 0.f)
			{
				Self.Combat->Guard(false);
				Self.Combat->SkillPressed(0); // Fire Arrow
				LastShotAt = Now;
				return;
			}
			if (bAllowFireAndVolley && Self.Combat->CooldownLeft(ECalAction::Volley) <= 0.f)
			{
				Self.Combat->Guard(false);
				Self.Combat->SkillPressed(3); // Volley Rain
				LastShotAt = Now;
				return;
			}

			// Full-draw zoomed weakpoint arrow.
			Self.Combat->Guard(true);
			Self.Combat->PrimaryPressed();
			bBowDrawing = true;
			BowDrawStartedAt = Now;
		}

		/** Real Spear & Shield Vanguard routine (Taunt + Shock Lunge + Arc Slam + 3-hit combo + Kinetic Block). */
		void FightSpearTank(
			ACalyxController& PC,
			ACalyxCharacter& Self,
			const ABellowBull& Bull,
			double Now,
			bool bHoldDps,
			bool bAllowDome)
		{
			AimAt(PC, Self, Bull.TargetCenter());
			if (Self.Weapon != ECalyxWeapon::Spear)
			{
				if (!Self.Combat->IsSwapping())
				{
					Self.SwapWeapon();
				}
				return;
			}

			const float Dist = FVector::Dist2D(Self.GetActorLocation(), Bull.GetActorLocation());
			const EBellowBullPhase Ph = Bull.Phase();

			// Kinetic Block if caught near Smash impact or Rush contact.
			const bool bImminentMeleeHit =
				(Ph == EBellowBullPhase::Smash && Bull.Smash01() < 0.30f
					&& BellowBullRules::IsPointInCircle(Self.GetActorLocation(), Bull.CastOrigin(), Bull.CastRadius() + 40.f))
				|| (Ph == EBellowBullPhase::Rush
					&& FVector::Dist2D(Self.GetActorLocation(), Bull.GetActorLocation()) <= 340.f);
			if (bImminentMeleeHit)
			{
				Self.Combat->Guard(true);
				return;
			}
			Self.Combat->Guard(false);

			if (Self.Combat->Action() != ECalAction::None || Self.Combat->IsSwapping() || Self.IsDodging())
			{
				return;
			}

			// Always maintain Pulse Taunt aggro when in range (650 cm radius).
			if (Dist <= 610.f && Self.Combat->CooldownLeft(ECalAction::Taunt) <= 0.f)
			{
				Self.Combat->SkillPressed(1); // Pulse Taunt
				LastShotAt = Now;
				return;
			}

			if (bHoldDps)
			{
				return;
			}

			if (bAllowDome && Ph == EBellowBullPhase::Pressure && Self.Combat->CooldownLeft(ECalAction::Dome) <= 0.f)
			{
				Self.Combat->SkillPressed(3); // Aegis Dome during Gold Soak
				LastShotAt = Now;
				return;
			}
			if (Dist <= 460.f && Self.Combat->CooldownLeft(ECalAction::Lunge) <= 0.f)
			{
				Self.Combat->SkillPressed(0); // Shock Lunge
				LastShotAt = Now;
				return;
			}
			if (Dist <= 490.f && Self.Combat->CooldownLeft(ECalAction::Slam) <= 0.f)
			{
				Self.Combat->SkillPressed(2); // Arc Slam (Exposed!)
				LastShotAt = Now;
				return;
			}
			if (Dist <= 385.f && (Now - LastShotAt) >= 0.14)
			{
				Self.Combat->PrimaryPressed();
				Self.Combat->PrimaryReleased();
				LastShotAt = Now;
			}
		}

		/** Universal defensive navigation against Rush line, Smash circle, and active Vent jet. Returns true if evading. */
		bool HandleHazardMovement(
			ACalyxCharacter& Self,
			const ABellowBull& Bull,
			const FVector& ArenaCenter,
			double Now,
			bool bWantSweepDodgeTest,
			bool bSoakGoldRing)
		{
			const EBellowBullPhase Ph = Bull.Phase();
			const FVector MyLoc = Self.GetActorLocation();

			// Gold Pressure Ring: move INSIDE ring to soak!
			if (Ph == EBellowBullPhase::Pressure && bSoakGoldRing)
			{
				const FVector RingCenter = Bull.CastOrigin();
				const float DistToRing = FVector::Dist2D(MyLoc, RingCenter);
				if (DistToRing > 250.f)
				{
					ReleaseBowIfDrawing(Self);
					MoveToward(Self, RingCenter, 220.f, true);
					return true;
				}
				Self.SetSprinting(false);
				// Inside ring! Keep blocking/shielding on spear or stay steady on bow.
				return false;
			}

			// Red Circle (Heave / Smash): step or dodge outside 480 cm radius.
			if (Ph == EBellowBullPhase::Heave || (Ph == EBellowBullPhase::Smash && Bull.Smash01() < 0.30f))
			{
				const FVector Center = Bull.CastOrigin();
				const float SafeR = Bull.CastRadius() + 120.f;
				const float Dist = FVector::Dist2D(MyLoc, Center);
				if (Dist < SafeR)
				{
					ReleaseBowIfDrawing(Self);
					FVector Away = (MyLoc - Center).GetSafeNormal2D();
					if (Away.IsNearlyZero()) Away = FVector(-1.f, 0.f, 0.f);
					const FVector Dest = ClampToCombatFloor(Center + Away * (SafeR + 120.f), ArenaCenter);
					if (Bull.CastTimeRemainingSec() <= 0.32f && Self.Combat->CanDodge() && (Now - LastDodgeAt) > 1.1)
					{
						Self.Dodge((Dest - MyLoc).GetSafeNormal2D());
						LastDodgeAt = Now;
					}
					else
					{
						MoveToward(Self, Dest, 40.f, true);
					}
					return true;
				}
			}

			// Red Line (Brace / Rush): sidestep perpendicular outside 180 cm corridor.
			if (Ph == EBellowBullPhase::Brace || Ph == EBellowBullPhase::Rush)
			{
				const FVector Origin = Bull.CastOrigin();
				const FVector Dir = Bull.CastDir();
				const FVector Right(-Dir.Y, Dir.X, 0.0);
				const FVector Delta = MyLoc - Origin;
				const double Along = FVector::DotProduct(Dir, Delta);
				const double Lat = FVector::DotProduct(Right, Delta);
				const float SafeLat = Bull.CastRadius() + 160.f;
				if (Along >= -160.0 && Along <= static_cast<double>(Bull.CastLength()) + 200.0
					&& FMath::Abs(Lat) < static_cast<double>(SafeLat))
				{
					ReleaseBowIfDrawing(Self);
					const double Sign = (Lat >= 0.0) ? 1.0 : -1.0;
					const FVector SideDir = Right * Sign;
					const FVector Dest = ClampToCombatFloor(MyLoc + SideDir * 360.f, ArenaCenter);
					if ((Ph == EBellowBullPhase::Rush || Bull.CastTimeRemainingSec() <= 0.35f)
						&& Self.Combat->CanDodge() && (Now - LastDodgeAt) > 1.1)
					{
						Self.Dodge(SideDir);
						LastDodgeAt = Now;
					}
					else
					{
						MoveToward(Self, Dest, 40.f, true);
					}
					return true;
				}
			}

			// Red Cone (Charge / Vent): dodge active sweep or step out of active jet.
			if (Ph == EBellowBullPhase::Vent && Bull.IsVentJetActive())
			{
				const FVector Origin = Bull.CastOrigin();
				const FVector Dir = Bull.CastDir();
				const float Dist = FVector::Dist2D(MyLoc, Origin);
				if (Dist <= Bull.CastLength() + 60.f)
				{
					const float MyYaw = LocalBearingDeg(MyLoc, Origin, Dir);
					const float JetYaw = Bull.CurrentSweepYawDeg();
					const bool bOnSafeSide =
						(Bull.SafeSide() == EBellowBullSafeSide::Left && MyYaw < -8.f)
						|| (Bull.SafeSide() == EBellowBullSafeSide::Right && MyYaw > 8.f);

					if (!bOnSafeSide && FMath::Abs(MyYaw - JetYaw) <= 20.f)
					{
						ReleaseBowIfDrawing(Self);
						// Dodge across the sweeping jet (opposite its sweep direction) for crisp i-frame evade!
						const FVector Right(-Dir.Y, Dir.X, 0.0);
						const FVector CrossDir = (-Right * 0.85f - Dir * 0.52f).GetSafeNormal2D();
						if (Self.Combat->CanDodge() && (Now - LastDodgeAt) > 1.05)
						{
							Self.Dodge(CrossDir);
							LastDodgeAt = Now;
							if (bWantSweepDodgeTest)
							{
								bEnteredSweepWithDodge = true;
								DodgedSweepCastSerial = Bull.CastGeometry().Serial;
							}
							return true;
						}
						MoveToward(Self, ClampToCombatFloor(MyLoc + CrossDir * 300.f, ArenaCenter), 40.f, true);
						return true;
					}
				}
			}

			return false;
		}

		/** Intentionally moves into live boss telegraphs without dodging or blocking (for real downed/wipe verification). */
		void WalkIntoBossHazard(ACalyxController& PC, ACalyxCharacter& Self, const ABellowBull& Bull, const FVector& ArenaCenter)
		{
			ReleaseBowIfDrawing(Self);
			Self.Combat->Guard(false);
			AimAt(PC, Self, Bull.TargetCenter());

			const EBellowBullPhase Ph = Bull.Phase();
			const FVector BullLoc = Bull.GetActorLocation();
			FVector Dest = BullLoc + Bull.GetActorForwardVector().GetSafeNormal2D() * 210.f;

			if (Ph == EBellowBullPhase::Heave || Ph == EBellowBullPhase::Smash)
			{
				Dest = Bull.CastOrigin();
			}
			else if (Ph == EBellowBullPhase::Brace || Ph == EBellowBullPhase::Rush)
			{
				const FVector Dir = Bull.CastDir();
				const float Along = FMath::Clamp(
					static_cast<float>(FVector::DotProduct(Dir, Self.GetActorLocation() - Bull.CastOrigin())),
					220.f, FMath::Max(220.f, Bull.CastLength() - 120.f));
				Dest = Bull.CastOrigin() + Dir * Along;
			}
			else if (Ph == EBellowBullPhase::Vent && Bull.IsVentJetActive())
			{
				const float JetRad = FMath::DegreesToRadians(Bull.CurrentSweepYawDeg());
				const FVector Fwd = Bull.CastDir();
				const FVector Right(-Fwd.Y, Fwd.X, 0.0);
				const FVector JetDir = (Fwd * FMath::Cos(JetRad) + Right * FMath::Sin(JetRad)).GetSafeNormal2D();
				Dest = Bull.CastOrigin() + JetDir * 440.f;
			}
			else if (Ph == EBellowBullPhase::Charge)
			{
				const float StartRad = FMath::DegreesToRadians(Bull.SweepFromDeg() + 18.f);
				const FVector Fwd = Bull.CastDir();
				const FVector Right(-Fwd.Y, Fwd.X, 0.0);
				const FVector JetDir = (Fwd * FMath::Cos(StartRad) + Right * FMath::Sin(StartRad)).GetSafeNormal2D();
				Dest = Bull.CastOrigin() + JetDir * 460.f;
			}
			else if (Ph == EBellowBullPhase::Pressure)
			{
				// In solo wipe, step outside ring for heavier unsoaked hit (46 dmg); in group, soak inside ring (25-29 dmg).
				if (Scenario == EScenario::Wipe)
				{
					FVector Away = (Self.GetActorLocation() - Bull.CastOrigin()).GetSafeNormal2D();
					if (Away.IsNearlyZero()) Away = FVector(1.f, 0.f, 0.f);
					Dest = Bull.CastOrigin() + Away * (Bull.CastRadius() + 180.f);
				}
				else
				{
					Dest = Bull.CastOrigin();
				}
			}

			MoveToward(Self, ClampToCombatFloor(Dest, ArenaCenter), 45.f, true);
		}

		void DrainImpacts(const ACalyxCharacter& Self, const ABellowBull& Bull)
		{
			for (const FCalyxImpact& Imp : Self.RecentImpacts())
			{
				if (Imp.Serial <= LastImpactSerial)
				{
					continue;
				}
				LastImpactSerial = Imp.Serial;
				if (Imp.Amount > 0 && Imp.Target.Get() == &Bull)
				{
					++HitsLanded;
				}
			}
		}

		void Step(ACalyxController& PC, float /*Dt*/)
		{
			if (Stage == EStage::Done)
			{
				return;
			}
			if (bPendingExit)
			{
				if (!FScreenshotRequest::IsScreenshotRequested())
				{
					Stage = EStage::Done;
					FPlatformMisc::RequestExit(false);
				}
				return;
			}

			const double Now = FPlatformTime::Seconds();
			const double ActiveLimit = (Scenario == EScenario::Group)
				? GroupActiveLimitSec
				: (Scenario == EScenario::Wipe ? WipeActiveLimitSec : SoloActiveLimitSec);

			if (ActiveStarted <= 0.0)
			{
				if (Now - ProcessStarted > StartupWaitLimitSec)
				{
					return Finish(false, FString::Printf(TEXT("timed out waiting %.0fs for startup"), StartupWaitLimitSec));
				}
			}
			else if (Now - ActiveStarted > ActiveLimit)
			{
				return Finish(false, FString::Printf(TEXT("timed out after %.1fs in stage=%d"), Now - ActiveStarted, static_cast<int32>(Stage)));
			}

			// Solo capture fits on a machine that cannot run a renderer alongside a development server.
			if (PC.GetNetMode() == NM_Client)
			{
				const UCalyxGuestSession* Session = PC.GetGameInstance<UCalyxGuestSession>();
				if (!Session || !Session->Handle().IsValid()) return;
			}
			else if (PC.GetNetMode() != NM_Standalone || Scenario != EScenario::Solo || !IsServerEnabled())
			{
				return;
			}

			UWorld* World = PC.GetWorld();
			ACalyxPlayerState* State = PC.GetPlayerState<ACalyxPlayerState>();
			ACalyxCharacter* Self = Cast<ACalyxCharacter>(PC.GetPawn());
			if (!World || !State || !Self || State->GetGuestId().IsEmpty() || !Self->IsLocallyControlled()
				|| !Self->Combat || !Self->Hunt)
			{
				return;
			}

			if (!bAssetsReady)
			{
				if (bRenderMode && FAssetCompilingManager::Get().GetNumRemainingAssets() > 0)
				{
					return;
				}
				if (AssetsSettledAt <= 0.0)
				{
					AssetsSettledAt = Now;
				}
				if (bRenderMode && Now - AssetsSettledAt < 1.2)
				{
					return;
				}
				bAssetsReady = true;
			}

			ABellowBull* Bull = FindBull(World);
			if (!Bull)
			{
				return;
			}

			DrainImpacts(*Self, *Bull);
			const FVector ArenaCenter = Bull->ArenaCenterLocation();
			const double StageElapsed = Now - StageEntered;
			PeakScaledPlayers = FMath::Max(PeakScaledPlayers, Bull->ScaledPlayers());

			// =================================================================
			// STAGE 0: WaitReady (open fight — no party label set!)
			// =================================================================
			if (Stage == EStage::WaitReady)
			{
				// Role 3 in Group scenario late-joins after valve break: verify replicated state immediately!
				if (Scenario == EScenario::Group && Role == 3 && !bLateJoinVerified)
				{
					if (Bull->IsDead() || !Bull->IsLeftValveBroken() || Bull->Hp() >= Bull->MaxHp())
					{
						return Finish(false, FString::Printf(
							TEXT("Role 3 late join missed broken live boss (dead=%d mask=0x%02x hp=%d/%d)"),
							Bull->IsDead() ? 1 : 0, static_cast<uint32>(Bull->BrokenMask()), Bull->Hp(), Bull->MaxHp()));
					}
					bLateJoinVerified = true;
					LateJoinMask = Bull->BrokenMask();
					LateJoinHp = Bull->Hp();
					LateJoinMaxHp = Bull->MaxHp();
					UE_LOG(LogCalyx, Display, TEXT("BULLCHECK INFO role=3 late_join_verified mask=0x%02x hp=%d/%d scaled=%d phase=%s"),
						static_cast<uint32>(LateJoinMask), LateJoinHp, LateJoinMaxHp, Bull->ScaledPlayers(), Bull->CurrentPhaseName());
				}

				if (!bProfileRequested)
				{
					bProfileRequested = true;
					const TCHAR* Name = (Role == 1) ? TEXT("Vanguard") : (Role == 2 ? TEXT("Archer") : TEXT("Mender"));
					// Explicitly empty party label — encounter is open to all in yard without team membership!
					State->ServerRequestGuestProfile(Name, TEXT(""));
				}

				// Role 1 in Group uses Spear & Shield; everyone else uses Bow.
				const ECalyxWeapon WantedWeapon = (Scenario == EScenario::Group && Role == 1)
					? ECalyxWeapon::Spear
					: ECalyxWeapon::Bow;
				if (Self->Weapon != WantedWeapon)
				{
					if (!Self->Combat->IsSwapping())
					{
						Self->SwapWeapon();
					}
					return;
				}
				if (Self->Combat->IsSwapping())
				{
					return;
				}

				// Verify we spawned inside the safe arrival alcove in the foundry yard.
				if (!BellowBullRules::IsInArrivalAlcove(Self->GetActorLocation(), ArenaCenter))
				{
					return Finish(false, FString::Printf(
						TEXT("did not spawn in foundry safe arrival alcove (loc=%.0f,%.0f,%.0f)"),
						Self->GetActorLocation().X, Self->GetActorLocation().Y, Self->GetActorLocation().Z));
				}

				ActiveStarted = Now;
				InitialEpoch = Bull->Epoch();

				if (Scenario == EScenario::Group && Role == 3)
				{
					EnterStage(EStage::Group_Combat, Now);
				}
				else
				{
					EnterStage(EStage::VerifyPeacefulAlcove, Now);
				}
				return;
			}

			// =================================================================
			// STAGE 1: Verify boss stays peaceful while players stand in arrival alcove
			// =================================================================
			if (Stage == EStage::VerifyPeacefulAlcove)
			{
				AimAt(PC, *Self, Bull->TargetCenter());
				if (Bull->IsEngaged())
				{
					return Finish(false, FString::Printf(TEXT("boss aggroed while standing peacefully in arrival alcove (phase=%s)"),
						Bull->CurrentPhaseName()));
				}
				if (StageElapsed < 1.0)
				{
					return;
				}
				if (Scenario == EScenario::Solo)
				{
					if (Bull->ScaledPlayers() != 1 || Bull->MaxHp() != BellowBullRules::SoloHp)
					{
						return Finish(false, FString::Printf(TEXT("solo scaling mismatch: scaled=%d maxHp=%d expected=%d"),
							Bull->ScaledPlayers(), Bull->MaxHp(), BellowBullRules::SoloHp));
					}
					EnterStage(EStage::Solo_PullAndWaitSweep, Now);
				}
				else if (Scenario == EScenario::Group)
				{
					// Wait briefly until both Role 1 and Role 2 are present in the yard before pulling.
					int32 YardPeers = 0;
					for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
					{
						if (IsValid(*It) && BellowBullRules::IsInFoundryYard(It->GetActorLocation(), ArenaCenter))
						{
							++YardPeers;
						}
					}
					if (YardPeers < 2 && StageElapsed < 20.0)
					{
						return;
					}
					EnterStage(EStage::Group_Combat, Now);
				}
				else
				{
					EnterStage(EStage::Wipe_PullAndDamage, Now);
				}
				return;
			}

			// =================================================================
			// SCENARIO 1: SOLO CLEAR (Sweep Dodge -> Valve Break -> Safe Flank -> Kill)
			// =================================================================
			if (Scenario == EScenario::Solo)
			{
				if (Self->Hunt->IsDefeated() || Self->Hunt->IsDowned())
				{
					return Finish(false, FString::Printf(TEXT("solo hunter was defeated in stage=%d (bossHp=%d/%d)"),
						static_cast<int32>(Stage), Bull->Hp(), Bull->MaxHp()));
				}

				if (Stage == EStage::Solo_PullAndWaitSweep)
				{
					const FVector BullLoc = Bull->GetActorLocation();
					const FVector BullFwd = Bull->GetActorForwardVector().GetSafeNormal2D();
					const FVector MidFront = ClampToCombatFloor(BullLoc + BullFwd * 620.f, ArenaCenter);

					if (Bull->Phase() == EBellowBullPhase::Charge)
					{
						PreSweepHp = Self->Hunt->Hp;
						// Wait for the ground tell to expand before capturing its shape.
						if (Bull->Charge01() >= 0.45f) CaptureShot(TEXT("solo_sweep_telegraph"));
					}

					if (bEnteredSweepWithDodge && Bull->Phase() != EBellowBullPhase::Vent)
					{
						if (Self->Hunt->Hp < PreSweepHp)
						{
							// Took damage during the dodged sweep; retry next sweep cleanly.
							bEnteredSweepWithDodge = false;
						}
						else
						{
							bDodgedSweep = true;
							UE_LOG(LogCalyx, Display, TEXT("BULLCHECK INFO role=1 solo_sweep_dodged hp=%d"), Self->Hunt->Hp);
							EnterStage(EStage::Solo_BreakLeftValve, Now);
							return;
						}
					}

					if (HandleHazardMovement(*Self, *Bull, ArenaCenter, Now, true, true))
					{
						return;
					}

					if (Bull->IsIdle())
					{
						if (MoveToward(*Self, MidFront, 90.f, true))
						{
							FireBowAt(PC, *Self, *Bull, Bull->TargetCenter(), Now, false, false);
						}
						else
						{
							AimAt(PC, *Self, Bull->TargetCenter());
						}
						return;
					}

					// Stay in sweet spot (~620 cm ahead) so bull chooses Vapor Sweep promptly.
					if (Bull->Phase() == EBellowBullPhase::Pursue || Bull->Phase() == EBellowBullPhase::Recover)
					{
						MoveToward(*Self, MidFront, 110.f, false);
					}
					AimAt(PC, *Self, Bull->TargetCenter());
					return;
				}

				if (Stage == EStage::Solo_BreakLeftValve)
				{
					if (Bull->IsLeftValveBroken())
					{
						ReleaseBowIfDrawing(*Self);
						CaptureShot(TEXT("solo_valve_broken"));
						UE_LOG(LogCalyx, Display, TEXT("BULLCHECK INFO role=1 left_valve_broken hp=%d/%d safeSide=%d"),
							Bull->Hp(), Bull->MaxHp(), static_cast<int32>(Bull->SafeSide()));
						EnterStage(EStage::Solo_SafeFlankVent, Now);
						return;
					}
					if (Bull->IsDead())
					{
						return Finish(false, TEXT("boss died before Left Valve broke"));
					}

					if (HandleHazardMovement(*Self, *Bull, ArenaCenter, Now, false, true))
					{
						return;
					}

					// Position on the left (-Y) 3/4 flank for clear line of sight to Left Valve (Part 0).
					const FVector BullLoc = Bull->GetActorLocation();
					const FVector Fwd = Bull->GetActorForwardVector().GetSafeNormal2D();
					const FVector Right(-Fwd.Y, Fwd.X, 0.0);
					const FVector LeftFlankSpot = ClampToCombatFloor(BullLoc + (Fwd * 0.45f - Right * 0.89f) * 580.f, ArenaCenter);

					if (FVector::Dist2D(Self->GetActorLocation(), LeftFlankSpot) > 190.f)
					{
						ReleaseBowIfDrawing(*Self);
						MoveToward(*Self, LeftFlankSpot, 140.f, false);
						AimAt(PC, *Self, Bull->PartCenter(BellowBullRules::LeftValvePart));
						return;
					}

					const FVector ValvePos = Bull->PartCenter(BellowBullRules::LeftValvePart);
					AimAt(PC, *Self, ValvePos);
					int32 ProbePart = INDEX_NONE;
					ProbeBowShotPart(*World, *Self, *Bull, PC.GetControlRotation(), ProbePart);
					// Prefer Tearblast (tears facing valve reliably even if occluded) and zoomed shots when valve is sighted.
					const bool bCanTear = Self->Combat->CooldownLeft(ECalAction::Tear) <= 0.f;
					if (bCanTear || ProbePart == BellowBullRules::LeftValvePart || StageElapsed > 8.0)
					{
						FireBowAt(PC, *Self, *Bull, ValvePos, Now, true, false);
					}
					else
					{
						MoveToward(*Self, ClampToCombatFloor(BullLoc - Right * 560.f, ArenaCenter), 80.f, false);
					}
					return;
				}

				if (Stage == EStage::Solo_SafeFlankVent)
				{
					if (Bull->IsDead())
					{
						return Finish(false, TEXT("boss died before safe-flank Vent was verified"));
					}

					const EBellowBullPhase Ph = Bull->Phase();
					if (Ph == EBellowBullPhase::Charge || Ph == EBellowBullPhase::Vent)
					{
						const FVector Origin = Bull->CastOrigin();
						const FVector Dir = Bull->CastDir();
						const FVector Right(-Dir.Y, Dir.X, 0.0);
						// Stand squarely inside the broken left (-Y) half of the cone (-28 deg, 560 cm < 1100 cm)!
						const float SafeRad = FMath::DegreesToRadians(-28.f);
						const FVector SafeDir = (Dir * FMath::Cos(SafeRad) + Right * FMath::Sin(SafeRad)).GetSafeNormal2D();
						const FVector SafeSpot = ClampToCombatFloor(Origin + SafeDir * 560.f, ArenaCenter);

						if (Ph == EBellowBullPhase::Charge)
						{
							MoveToward(*Self, SafeSpot, 55.f, true);
							AimAt(PC, *Self, Bull->PartCenter(BellowBullRules::ThroatPart));
							SafeFlankStartHp = Self->Hunt->Hp;
							SafeFlankCastSerial = Bull->CastGeometry().Serial;
							SubStep = 1;
							return;
						}

						// During Vent: hold the safe left flank and shoot the throat/chest!
						MoveToward(*Self, SafeSpot, 65.f, false);
						if (Bull->Vent01() >= 0.30f)
						{
							CaptureShot(TEXT("solo_safe_flank"));
						}
						if (SubStep == 1 && Bull->Vent01() >= 0.70f)
						{
							if (Self->Hunt->Hp < SafeFlankStartHp)
							{
								return Finish(false, FString::Printf(
									TEXT("took damage on broken left safe flank during Vent (hp %d -> %d)"),
									SafeFlankStartHp, Self->Hunt->Hp));
							}
							bVerifiedSafeFlank = true;
							UE_LOG(LogCalyx, Display, TEXT("BULLCHECK INFO role=1 safe_flank_verified hp=%d arc=[%.0f,%.0f]"),
								Self->Hunt->Hp, Bull->CastArcFromDeg(), Bull->CastArcToDeg());
							EnterStage(EStage::Solo_FinishKill, Now);
							return;
						}
						FireBowAt(PC, *Self, *Bull, Bull->PartCenter(BellowBullRules::ThroatPart), Now, false, false);
						return;
					}

					if (HandleHazardMovement(*Self, *Bull, ArenaCenter, Now, false, true))
					{
						return;
					}

					// Bait a Sweep from ~620 cm in front while avoiding killing the boss prematurely.
					const FVector BaitSpot = ClampToCombatFloor(
						Bull->GetActorLocation() + Bull->GetActorForwardVector().GetSafeNormal2D() * 620.f, ArenaCenter);
					MoveToward(*Self, BaitSpot, 110.f, false);
					AimAt(PC, *Self, Bull->TargetCenter());
					return;
				}

				if (Stage == EStage::Solo_FinishKill)
				{
					if (Bull->IsDead())
					{
						ReleaseBowIfDrawing(*Self);
						EnterStage(EStage::Solo_VerifyDeathDown, Now);
						return;
					}

					if (HandleHazardMovement(*Self, *Bull, ArenaCenter, Now, false, true))
					{
						return;
					}

					const FVector BullLoc = Bull->GetActorLocation();
					const float Dist = FVector::Dist2D(Self->GetActorLocation(), BullLoc);
					if (Dist < 420.f || Dist > 880.f)
					{
						FVector Away = (Self->GetActorLocation() - BullLoc).GetSafeNormal2D();
						if (Away.IsNearlyZero()) Away = FVector(-1.f, 0.f, 0.f);
						MoveToward(*Self, ClampToCombatFloor(BullLoc + Away * 620.f, ArenaCenter), 90.f, false);
					}

					// Target Throat weakpoint (2.0x crit) or intact Right Valve for clean solo finish.
					const FVector AimPt = Bull->IsPartExposed(BellowBullRules::ThroatPart)
						? Bull->PartCenter(BellowBullRules::ThroatPart)
						: Bull->TargetCenter();
					FireBowAt(PC, *Self, *Bull, AimPt, Now, false, true);
					return;
				}

				if (Stage == EStage::Solo_VerifyDeathDown)
				{
					AimAt(PC, *Self, Bull->TargetCenter());
					if (Bull->Down01() >= 0.85f || StageElapsed >= 3.0)
					{
						CaptureShot(TEXT("solo_kill"));
						if (Bull->Down01() < 0.70f)
						{
							return Finish(false, FString::Printf(TEXT("Down01 did not progress on death (%.2f)"), Bull->Down01()));
						}
						if (!CollectedSalvage(*Self, *Bull, Now)) return;
						return Finish(true, FString::Printf(
							TEXT("solo_clear dodged_sweep=%d valve_broken=0x%02x safe_flank=%d hits=%d hp=%d"),
							bDodgedSweep ? 1 : 0, static_cast<uint32>(Bull->BrokenMask()),
							bVerifiedSafeFlank ? 1 : 0, HitsLanded, Self->Hunt->Hp));
					}
					return;
				}
			}

			// =================================================================
			// SCENARIO 2: COORDINATED 3-PLAYER GROUP (No Party Tags Required)
			// =================================================================
			if (Scenario == EScenario::Group)
			{
				// Gather yard allies & observe shared replicated milestones.
				ACalyxCharacter* DownedAlly = nullptr;
				int32 StandingAlliesInYard = 0;
				int32 LivingInRing = 0;
				const bool bInPressure = (Bull->Phase() == EBellowBullPhase::Pressure);

				for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
				{
					ACalyxCharacter* Peer = *It;
					if (!IsValid(Peer) || !Peer->Hunt || !BellowBullRules::IsInFoundryYard(Peer->GetActorLocation(), ArenaCenter))
					{
						continue;
					}
					const FString PeerId = ResolveStableId(Peer);
					if (Peer->Hunt->IsDowned())
					{
						bObservedDowned = true;
						if (!PeerId.IsEmpty())
						{
							TrackedDownedGuests.Add(PeerId);
						}
						if (Peer != Self)
						{
							DownedAlly = Peer;
						}
					}
					else if (!Peer->Hunt->IsDefeated())
					{
						++StandingAlliesInYard;
						if (bInPressure && BellowBullRules::IsPointInCircle(Peer->GetActorLocation(), Bull->CastOrigin(), Bull->CastRadius()))
						{
							++LivingInRing;
						}
						if (!bObservedRevived && !PeerId.IsEmpty() && TrackedDownedGuests.Contains(PeerId)
							&& Peer->Hunt->Hp > 0 && !BellowBullRules::IsInArrivalAlcove(Peer->GetActorLocation(), ArenaCenter))
						{
							bObservedRevived = true;
						}
					}
				}

				if (bInPressure && LivingInRing >= Bull->CastRequiredSoakers() && Bull->Pressure01() >= 0.65f)
				{
					bObservedGoldSoak = true;
					CaptureShot(TEXT("group_gold_soak"));
				}

				if (Stage == EStage::Group_Combat)
				{
					if (Bull->IsDead())
					{
						ReleaseBowIfDrawing(*Self);
						EnterStage(EStage::Group_VerifyKill, Now);
						return;
					}

					// Role 1 emits the late-join milestone as soon as Left Valve breaks while boss is live and damaged.
					if (Role == 1 && !bLoggedLateJoinMilestone && Bull->IsLeftValveBroken() && Bull->Hp() < Bull->MaxHp())
					{
						bLoggedLateJoinMilestone = true;
						UE_LOG(LogCalyx, Display,
							TEXT("BULLCHECK MILESTONE role=1 ready_for_late_join broken=0x%02x hp=%d/%d scaled=%d"),
							static_cast<uint32>(Bull->BrokenMask()), Bull->Hp(), Bull->MaxHp(), Bull->ScaledPlayers());
					}

					const bool bThreePlayersJoined = (Bull->ScaledPlayers() >= 3 || StandingAlliesInYard >= 3);
					const bool bNeedDownedRevive = bThreePlayersJoined && !bObservedRevived;
					const bool bAllMilestonesDone = bThreePlayersJoined && bObservedGoldSoak && bObservedRevived && Bull->IsLeftValveBroken();
					const bool bThrottleDps = !bAllMilestonesDone && Bull->HpRatio() < 0.45f;

					// ---- If SELF is downed, stay calm and wait for Role 3's F-revive ----
					if (Self->Hunt->IsDowned())
					{
						bRole2WasDowned = true;
						ReleaseBowIfDrawing(*Self);
						Self->Combat->Guard(false);
						AimAt(PC, *Self, Bull->TargetCenter());
						return;
					}
					if (Role == 2 && bRole2WasDowned && !Self->Hunt->IsDowned() && Self->Hunt->Hp > 0)
					{
						if (BellowBullRules::IsInArrivalAlcove(Self->GetActorLocation(), ArenaCenter))
						{
							return Finish(false, TEXT("Role 2 expired to safe alcove instead of being revived by ally F"));
						}
						bObservedRevived = true;
					}

					// ---- ROLE 3 RESCUE PRIORITY: Revive downed ally via real F (ServerInteract) ----
					if (Role == 3 && DownedAlly != nullptr)
					{
						ReleaseBowIfDrawing(*Self);
						Self->SetSprinting(false);
						Self->SetAiming(false);

						// While actively channeling rescue, freeze all inputs so we never cancel!
						if (Self->Hunt->IsRescuing())
						{
							bRole3StartedRevive = true;
							return;
						}

						const FVector AllyLoc = DownedAlly->GetActorLocation();
						FVector AwayFromBoss = (AllyLoc - Bull->GetActorLocation()).GetSafeNormal2D();
						if (AwayFromBoss.IsNearlyZero()) AwayFromBoss = FVector(-1.f, 0.f, 0.f);
						const FVector ReviveSpot = ClampToCombatFloor(AllyLoc + AwayFromBoss * 115.f, ArenaCenter);

						if (FVector::Dist2D(Self->GetActorLocation(), AllyLoc) > 165.f)
						{
							MoveToward(*Self, ReviveSpot, 55.f, true);
							return;
						}

						// Stop completely, clear combat state, verify CanInteractRevive, press F once (throttled).
						if (Self->GetVelocity().Size2D() > 25.f || Self->Combat->Action() != ECalAction::None || Self->IsDodging())
						{
							Self->Combat->CancelInput();
							return;
						}
						if (!DownedAlly->Hunt->IsBeingRevived() && (Now - LastInteractAt) >= 0.70)
						{
							Self->Hunt->ServerInteract();
							LastInteractAt = Now;
						}
						return;
					}

					// ---- ROLE 2: Volunteer to take real boss hits once 3 players are live until downed ----
					if (Role == 2 && bNeedDownedRevive && !bRole2WasDowned && Bull->IsLeftValveBroken())
					{
						// Still participate in Gold Soak if it happens right now!
						if (bInPressure)
						{
							HandleHazardMovement(*Self, *Bull, ArenaCenter, Now, false, true);
						}
						else
						{
							WalkIntoBossHazard(PC, *Self, *Bull, ArenaCenter);
						}
						return;
					}

					// ---- ROLE 1 (Vanguard Tank): hold aggro, pull boss away when ally is downed ----
					if (Role == 1)
					{
						if (DownedAlly != nullptr)
						{
							CaptureShot(TEXT("group_revive"));
							// Keep boss at least 650 cm away from the downed ally so Role 3 has clear revive LOS & safety!
							FVector PullAway = (Bull->GetActorLocation() - DownedAlly->GetActorLocation()).GetSafeNormal2D();
							if (PullAway.IsNearlyZero()) PullAway = FVector(1.f, 0.f, 0.f);
							const FVector KiteSpot = ClampToCombatFloor(DownedAlly->GetActorLocation() + PullAway * 820.f, ArenaCenter);
							if (!HandleHazardMovement(*Self, *Bull, ArenaCenter, Now, false, true))
							{
								MoveToward(*Self, KiteSpot, 110.f, true);
							}
							FightSpearTank(PC, *Self, *Bull, Now, true, false);
							return;
						}

						if (HandleHazardMovement(*Self, *Bull, ArenaCenter, Now, false, true))
						{
							return;
						}

						// Stay in melee range on the east/front side to face the boss away from ranged allies.
						const FVector TankSpot = ClampToCombatFloor(
							Bull->GetActorLocation() + FVector(320.f, 0.f, 0.f), ArenaCenter);
						if (FVector::Dist2D(Self->GetActorLocation(), Bull->GetActorLocation()) > 360.f)
						{
							MoveToward(*Self, TankSpot, 90.f, true);
						}
						FightSpearTank(PC, *Self, *Bull, Now, bThrottleDps, bAllMilestonesDone);
						return;
					}

					// ---- ROLE 2 (before valve break or after revive) & ROLE 3 (normal DPS + Gold Soak) ----
					if (HandleHazardMovement(*Self, *Bull, ArenaCenter, Now, false, true))
					{
						return;
					}

					const FVector BullLoc = Bull->GetActorLocation();
					const FVector Fwd = Bull->GetActorForwardVector().GetSafeNormal2D();
					const FVector Right(-Fwd.Y, Fwd.X, 0.0);
					const float SideSign = (Role == 2) ? -1.f : 1.f;
					const FVector RangedSpot = ClampToCombatFloor(BullLoc + (Fwd * 0.30f + Right * (SideSign * 0.95f)) * 620.f, ArenaCenter);
					if (FVector::Dist2D(Self->GetActorLocation(), RangedSpot) > 200.f)
					{
						ReleaseBowIfDrawing(*Self);
						MoveToward(*Self, RangedSpot, 120.f, false);
						AimAt(PC, *Self, Bull->TargetCenter());
						return;
					}

					if (bThrottleDps)
					{
						ReleaseBowIfDrawing(*Self);
						AimAt(PC, *Self, Bull->TargetCenter());
						return;
					}

					const FVector AimPt = !Bull->IsLeftValveBroken()
						? Bull->PartCenter(BellowBullRules::LeftValvePart)
						: (Bull->IsPartExposed(BellowBullRules::ThroatPart)
							? Bull->PartCenter(BellowBullRules::ThroatPart)
							: Bull->TargetCenter());
					FireBowAt(PC, *Self, *Bull, AimPt, Now, !Bull->IsLeftValveBroken(), bAllMilestonesDone);
					return;
				}

				if (Stage == EStage::Group_VerifyKill)
				{
					AimAt(PC, *Self, Bull->TargetCenter());
					if (StageElapsed < 1.2)
					{
						return;
					}
					if (PeakScaledPlayers < 3)
					{
						return Finish(false, FString::Printf(TEXT("group never scaled to 3 players (peak=%d)"), PeakScaledPlayers));
					}
					if (!Bull->IsLeftValveBroken())
					{
						return Finish(false, TEXT("group killed boss without breaking valve"));
					}
					if (!bObservedGoldSoak)
					{
						return Finish(false, TEXT("group did not observe Gold Pressure Ring soak"));
					}
					if (!bObservedRevived)
					{
						return Finish(false, TEXT("group did not observe real F-revive completion"));
					}
					CaptureShot(TEXT("group_kill"));
					if (!CollectedSalvage(*Self, *Bull, Now)) return;
					return Finish(true, FString::Printf(
						TEXT("group_clear role=%d scaled=%d mask=0x%02x soak=%d revive=%d hits=%d"),
						Role, PeakScaledPlayers, static_cast<uint32>(Bull->BrokenMask()),
						bObservedGoldSoak ? 1 : 0, bObservedRevived ? 1 : 0, HitsLanded));
				}
			}

			// =================================================================
			// SCENARIO 3: DEATH + WIPE RECOVERY & BOSS RESET
			// =================================================================
			if (Scenario == EScenario::Wipe)
			{
				if (Stage == EStage::Wipe_PullAndDamage)
				{
					if (Bull->Hp() <= Bull->MaxHp() - 120)
					{
						ReleaseBowIfDrawing(*Self);
						UE_LOG(LogCalyx, Display, TEXT("BULLCHECK INFO role=1 wipe_pre_damage hp=%d/%d epoch=%u"),
							Bull->Hp(), Bull->MaxHp(), Bull->Epoch());
						EnterStage(EStage::Wipe_SeekDeath, Now);
						return;
					}

					const FVector PullSpot = ClampToCombatFloor(Bull->GetActorLocation() + FVector(-650.f, 0.f, 0.f), ArenaCenter);
					if (FVector::Dist2D(Self->GetActorLocation(), Bull->GetActorLocation()) > 900.f)
					{
						MoveToward(*Self, PullSpot, 110.f, true);
						AimAt(PC, *Self, Bull->TargetCenter());
						return;
					}
					FireBowAt(PC, *Self, *Bull, Bull->PartCenter(BellowBullRules::LeftValvePart), Now, true, false);
					return;
				}

				if (Stage == EStage::Wipe_SeekDeath)
				{
					if (Self->Hunt->IsDowned() || Self->Hunt->IsDefeated())
					{
						bWipeWasDowned = true;
						ReleaseBowIfDrawing(*Self);
						UE_LOG(LogCalyx, Display, TEXT("BULLCHECK INFO role=1 wipe_downed leftSec=%.2f bossHp=%d/%d"),
							Self->Hunt->DownSecondsLeft(), Bull->Hp(), Bull->MaxHp());
						EnterStage(EStage::Wipe_WaitAlcoveAndReset, Now);
						return;
					}
					WalkIntoBossHazard(PC, *Self, *Bull, ArenaCenter);
					return;
				}

				if (Stage == EStage::Wipe_WaitAlcoveAndReset)
				{
					ReleaseBowIfDrawing(*Self);
					AimAt(PC, *Self, Bull->TargetCenter());

					if (!bWipeRespawnedAlcove && !Self->Hunt->IsDowned() && !Self->Hunt->IsDefeated()
						&& Self->Hunt->Hp == UHuntPlayerComponent::MaxHp
						&& BellowBullRules::IsInArrivalAlcove(Self->GetActorLocation(), ArenaCenter))
					{
						bWipeRespawnedAlcove = true;
						UE_LOG(LogCalyx, Display, TEXT("BULLCHECK INFO role=1 wipe_respawned_alcove hp=%d invuln=%d"),
							Self->Hunt->Hp, Self->Hunt->IsInvulnerable() ? 1 : 0);
					}

					const bool bBossReset = (Bull->Epoch() > InitialEpoch)
						&& Bull->IsIdle()
						&& (Bull->Hp() == Bull->MaxHp())
						&& (Bull->BrokenMask() == 0)
						&& (FVector::Dist2D(Bull->GetActorLocation(), Bull->BossHomeLocation()) <= 60.f);

					if (bWipeRespawnedAlcove && bBossReset)
					{
						if (ActionTime <= 0.0)
						{
							ActionTime = Now;
						}
						// Hold peacefully in the alcove for 1.5s post-reset to verify boss stays Idle!
						if (Now - ActionTime >= 1.5)
						{
							if (Bull->IsEngaged())
							{
								return Finish(false, TEXT("boss re-aggroed player in safe alcove after wipe reset"));
							}
							CaptureShot(TEXT("wipe_recovered"));
							return Finish(true, FString::Printf(
								TEXT("wipe_recovery_ok epoch=%u->%u hp=%d/%d broken=0x%02x"),
								InitialEpoch, Bull->Epoch(), Bull->Hp(), Bull->MaxHp(),
								static_cast<uint32>(Bull->BrokenMask())));
						}
					}
					return;
				}
			}
		}
	};

	FClientRunner& ClientState()
	{
		static FClientRunner Runner;
		return Runner;
	}
} // namespace

// ============================================================================
// Public Entry Points
// ============================================================================

bool IsServerEnabled()
{
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("CalyxBullCheck"));
	return bEnabled;
}

bool IsClientEnabled()
{
	static const bool bEnabled = ParseClientRole() > 0;
	return bEnabled;
}

EScenario ActiveScenario()
{
	if (!IsServerEnabled() && !IsClientEnabled())
	{
		return EScenario::None;
	}
	static const EScenario Cached = ParseScenario();
	return Cached;
}

FTransform SafeAlcoveSpawnTransform(uint8 Seat)
{
	const FVector Base = BellowBullRules::DefaultArenaCenter() + BellowBullRules::ArrivalOffset();
	// Spread seats gently across Y inside the arrival alcove (all strictly inside radius 450 cm).
	const int32 Slot = (Seat % 2 == 1) ? ((static_cast<int32>(Seat) + 1) / 2) : (-static_cast<int32>(Seat) / 2);
	const double YOffset = FMath::Clamp(static_cast<double>(Slot) * 110.0, -320.0, 320.0);
	const FVector SpawnLoc(Base.X, Base.Y + YOffset, Base.Z + 95.0);
	return FTransform(FRotator(0.f, 0.f, 0.f), SpawnLoc); // Facing east (+X) into foundry yard
}

void SpawnTestBoss(UWorld* World)
{
	if (!IsServerEnabled() || !World || World->GetNetMode() == NM_Client)
	{
		return;
	}

	FServerMonitor& S = ServerState();
	const EScenario Scen = ActiveScenario();
	if (S.World.Get() != World)
	{
		S.Reset(World, Scen);
	}
	if (S.bSpawned && S.Bull.IsValid())
	{
		return;
	}

	ABellowBull* Bull = FindBull(World);
	if (!Bull)
	{
		const FVector Home = BellowBullRules::DefaultArenaCenter() + BellowBullRules::HomeOffset();
		const FTransform Xform(FRotator(0.f, BellowBullRules::HomeYawDeg, 0.f), Home);
		Bull = World->SpawnActorDeferred<ABellowBull>(
			ABellowBull::StaticClass(),
			Xform,
			nullptr,
			nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Bull)
		{
			Bull->ConfigureArena(BellowBullRules::DefaultArenaCenter());
			Bull->FinishSpawning(Xform);
		}
	}

	S.Bull = Bull;
	S.bSpawned = (Bull != nullptr);
	if (S.bSpawned)
	{
		S.InitialEpoch = Bull->Epoch();
		S.PrevMaxHp = Bull->MaxHp();
		S.PrevHp = Bull->Hp();
		S.PrevScaledPlayers = Bull->ScaledPlayers();
		UE_LOG(LogCalyx, Display, TEXT("BULLCHECK SERVER spawned scenario=%s loc=(%.0f,%.0f,%.0f) yaw=%.0f hp=%d/%d"),
			ScenarioName(Scen),
			Bull->GetActorLocation().X, Bull->GetActorLocation().Y, Bull->GetActorLocation().Z,
			Bull->GetActorRotation().Yaw, Bull->Hp(), Bull->MaxHp());
	}
}

void TickServer(UWorld* World, float /*Dt*/)
{
	if (!IsServerEnabled() || !World || World->GetNetMode() == NM_Client)
	{
		return;
	}

	FServerMonitor& S = ServerState();
	if (S.World.Get() != World)
	{
		S.Reset(World, ActiveScenario());
	}
	if (!S.bSpawned)
	{
		SpawnTestBoss(World);
	}
	if (S.bFinished || !S.Bull.IsValid())
	{
		return;
	}

	const double NowWall = FPlatformTime::Seconds();
	if (NowWall - S.StartWallTime > ServerMaxDurationSec)
	{
		return S.Fail(TEXT("server verification timed out"));
	}

	const ABellowBull* Bull = S.Bull.Get();
	LogServerHitBreadcrumb(*Bull, S.LastHitSerial);

	// Collect all characters currently in the foundry yard.
	const FVector ArenaCenter = Bull->ArenaCenterLocation();
	TArray<ACalyxCharacter*, TInlineAllocator<8>> YardPlayers;
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		ACalyxCharacter* Char = *It;
		if (IsValid(Char) && !Char->IsActorBeingDestroyed() && Char->Hunt
			&& BellowBullRules::IsInFoundryYard(Char->GetActorLocation(), ArenaCenter))
		{
			YardPlayers.Add(Char);
		}
	}

	// ---- Pursuit cap invariant (boss never leaves 2350 cm pursuit radius) ----
	const double BossDistFromCenter = FVector::Dist2D(Bull->GetActorLocation(), ArenaCenter);
	if (BossDistFromCenter > static_cast<double>(BellowBullRules::PursuitRadiusCm) + 15.0)
	{
		return S.Fail(FString::Printf(TEXT("boss exceeded pursuit cap: dist=%.1f > %.1f"),
			BossDistFromCenter, BellowBullRules::PursuitRadiusCm));
	}

	// ---- Peaceful arrival alcove check ----
	if (!S.bSawPeacefulAlcove && !YardPlayers.IsEmpty())
	{
		bool bAllInAlcove = true;
		for (const ACalyxCharacter* P : YardPlayers)
		{
			if (!BellowBullRules::IsInArrivalAlcove(P->GetActorLocation(), ArenaCenter))
			{
				bAllInAlcove = false;
				break;
			}
		}
		if (bAllInAlcove)
		{
			if (Bull->IsEngaged())
			{
				return S.Fail(TEXT("boss aggroed while all players stood in arrival alcove"));
			}
			S.bSawPeacefulAlcove = true;
		}
	}

	if (Bull->IsEngaged())
	{
		S.bSawEngaged = true;
	}

	// ---- Dynamic scaling check: mid-fight join grows MaxHp WITHOUT undoing damage ----
	const int32 CurScaled = Bull->ScaledPlayers();
	const int32 CurMaxHp = Bull->MaxHp();
	const int32 CurHp = Bull->Hp();
	S.MaxScaledPlayersObserved = FMath::Max(S.MaxScaledPlayersObserved, CurScaled);

	if (Bull->Epoch() == S.InitialEpoch && CurScaled > S.PrevScaledPlayers && S.PrevMaxHp > 0 && S.PrevHp < S.PrevMaxHp)
	{
		const int32 PrevDmg = S.PrevMaxHp - S.PrevHp;
		const int32 NewDmg = CurMaxHp - CurHp;
		S.bSawMidFightScaleUp = true;
		if (NewDmg < PrevDmg)
		{
			S.bScalingPreservedDamage = false;
			return S.Fail(FString::Printf(TEXT("mid-fight scale up undid damage (prevDmg=%d newDmg=%d players=%d->%d)"),
				PrevDmg, NewDmg, S.PrevScaledPlayers, CurScaled));
		}
		UE_LOG(LogCalyx, Display, TEXT("BULLCHECK SERVER mid_fight_scale players=%d->%d hp=%d/%d->%d/%d dmgPreserved=%d>=%d"),
			S.PrevScaledPlayers, CurScaled, S.PrevHp, S.PrevMaxHp, CurHp, CurMaxHp, NewDmg, PrevDmg);
	}
	S.PrevScaledPlayers = CurScaled;
	S.PrevMaxHp = CurMaxHp;
	S.PrevHp = CurHp;

	// ---- Sweep, valve break, and broken safe-flank zero-damage invariant ----
	const EBellowBullPhase CurPhase = Bull->Phase();
	if (CurPhase == EBellowBullPhase::Vent && !Bull->IsDegraded())
	{
		S.bSawSweepBeforeBreak = true;
	}
	if (!S.bSawValveBreak && (Bull->BrokenMask() & BellowBullRules::BothValvesMask) != 0)
	{
		S.bSawValveBreak = true;
		UE_LOG(LogCalyx, Display, TEXT("BULLCHECK SERVER valve_broken mask=0x%02x hp=%d/%d phase=%s"),
			static_cast<uint32>(Bull->BrokenMask()), CurHp, CurMaxHp, Bull->CurrentPhaseName());
	}

	// Track players standing on the broken safe flank during Vent -> verify zero damage taken!
	if (CurPhase == EBellowBullPhase::Vent && (Bull->SafeSide() == EBellowBullSafeSide::Left || Bull->SafeSide() == EBellowBullSafeSide::Right))
	{
		if (!S.bTrackingSafeFlankVent)
		{
			S.bTrackingSafeFlankVent = true;
			S.SafeFlankStartHp.Reset();
		}
		for (const ACalyxCharacter* P : YardPlayers)
		{
			if (P->Hunt->IsDefeated()) continue;
			const float Dist = FVector::Dist2D(P->GetActorLocation(), Bull->CastOrigin());
			const float Yaw = LocalBearingDeg(P->GetActorLocation(), Bull->CastOrigin(), Bull->CastDir());
			const bool bOnBrokenSide = Dist <= Bull->CastLength()
				&& ((Bull->SafeSide() == EBellowBullSafeSide::Left && Yaw < -5.f)
					|| (Bull->SafeSide() == EBellowBullSafeSide::Right && Yaw > 5.f));
			const FString Id = ResolveStableId(P);
			if (bOnBrokenSide)
			{
				// An ailment from an earlier hit goes on costing health here. Only a fresh blow would be the jet.
				const bool bAilmentOnly = P->Support && (P->Support->Burning() || P->Support->Shocked() || P->Support->Corrupted()) && P->Hunt->LastHitTime + 0.1f < P->GetWorld()->GetTimeSeconds();
				if (int32* Start = bAilmentOnly ? S.SafeFlankStartHp.Find(Id) : nullptr) *Start = P->Hunt->Hp;
				const int32* StartHp = S.SafeFlankStartHp.Find(Id);
				if (!StartHp)
				{
					S.SafeFlankStartHp.Add(Id, P->Hunt->Hp);
				}
				else if (P->Hunt->Hp < *StartHp)
				{
					return S.Fail(FString::Printf(TEXT("player %s took sweep damage on broken safe flank (yaw=%.1f hp %d->%d)"),
						*P->SeatName(), Yaw, *StartHp, P->Hunt->Hp));
				}
				else if (Bull->Vent01() >= 0.65f)
				{
					S.bSawSafeFlankVentZeroDmg = true;
				}
			}
		}
	}
	else if (S.bTrackingSafeFlankVent)
	{
		S.bTrackingSafeFlankVent = false;
	}

	// ---- Gold Pressure Ring soak verification (cache ring before EnterPhase(Recover) clears Cast) ----
	if (CurPhase == EBellowBullPhase::Pressure)
	{
		S.LastPressureOrigin = Bull->CastOrigin();
		S.LastPressureRadius = Bull->CastRadius() > 0.f ? Bull->CastRadius() : BellowBullRules::PressureRadiusCm;
		S.LastPressureRequiredSoakers = FMath::Max(1, Bull->CastRequiredSoakers());
	}
	if (S.PrevPhase == EBellowBullPhase::Pressure && CurPhase == EBellowBullPhase::Recover && S.LastPressureRadius > 0.f)
	{
		int32 Soakers = 0;
		for (const ACalyxCharacter* P : YardPlayers)
		{
			if (!P->Hunt->IsDefeated()
				&& BellowBullRules::IsPointInCircle(P->GetActorLocation(), S.LastPressureOrigin, S.LastPressureRadius))
			{
				++Soakers;
			}
		}
		if (Soakers >= S.LastPressureRequiredSoakers)
		{
			S.bSawGoldSoakContained = true;
			UE_LOG(LogCalyx, Display, TEXT("BULLCHECK SERVER gold_soak_contained soakers=%d required=%d"),
				Soakers, S.LastPressureRequiredSoakers);
		}
	}

	// ---- Downed, Revive & Wipe Respawn monitoring ----
	for (const ACalyxCharacter* P : YardPlayers)
	{
		const FString Id = ResolveStableId(P);
		const bool bNowDowned = P->Hunt->IsDowned();
		const bool bPrevDowned = S.PrevDownedByGuest.FindRef(Id);

		if (bNowDowned)
		{
			S.bSawPlayerDowned = true;
			S.bSawWipeDowned = true;
			if (P->Hunt->IsBeingRevived())
			{
				S.bSawReviveChannel = true;
			}
		}
		else if (bPrevDowned && !P->Hunt->IsDefeated() && P->Hunt->Hp > 0)
		{
			if (BellowBullRules::IsInArrivalAlcove(P->GetActorLocation(), ArenaCenter))
			{
				S.bSawWipeAlcoveRespawn = true;
				UE_LOG(LogCalyx, Display, TEXT("BULLCHECK SERVER wipe_alcove_respawn who=%s hp=%d"),
					*P->SeatName(), P->Hunt->Hp);
			}
			else if (S.bSawReviveChannel)
			{
				S.bSawReviveCompleted = true;
				UE_LOG(LogCalyx, Display, TEXT("BULLCHECK SERVER revive_verified who=%s hp=%d"),
					*P->SeatName(), P->Hunt->Hp);
			}
		}

		S.PrevDownedByGuest.Add(Id, bNowDowned);
		S.PrevHpByGuest.Add(Id, P->Hunt->Hp);
	}

	// ---- Death & Down01 / Wipe Reset monitoring ----
	if (Bull->Epoch() == S.InitialEpoch && CurHp < CurMaxHp)
	{
		S.bSawPreWipeDamage = true;
	}
	if (Bull->IsDead())
	{
		S.bSawKill = true;
		for (const ACalyxCharacter* Guest : YardPlayers)
		{
			if (Guest->Hunt->Salvage > 0) S.PaidGuests.Add(Guest->HuntGuestId());
		}
		if (Bull->Down01() >= 0.70f)
		{
			S.bSawDownedProgress = true;
		}
	}
	if (S.Scenario == EScenario::Wipe
		&& S.bSawPreWipeDamage
		&& S.bSawWipeDowned
		&& S.bSawWipeAlcoveRespawn
		&& Bull->Epoch() > S.InitialEpoch
		&& Bull->IsIdle()
		&& CurHp == CurMaxHp
		&& Bull->BrokenMask() == 0
		&& FVector::Dist2D(Bull->GetActorLocation(), Bull->BossHomeLocation()) <= 60.f)
	{
		S.bSawBossWipeReset = true;
	}

	S.PrevPhase = CurPhase;

	// ---- Emit authoritative server pass when all scenario invariants are proven ----
	if (S.Scenario == EScenario::Solo)
	{
		if (S.bSawPeacefulAlcove && S.bSawSweepBeforeBreak && S.bSawValveBreak
			&& S.bSawSafeFlankVentZeroDmg && S.bSawKill && S.bSawDownedProgress && S.PaidGuests.Num() == 1)
		{
			S.Pass(FString::Printf(TEXT("solo_clear scaled=%d contributors=%d mask=0x%02x"),
				S.MaxScaledPlayersObserved, Bull->ParticipantCount(), static_cast<uint32>(Bull->BrokenMask())));
		}
	}
	else if (S.Scenario == EScenario::Group)
	{
		if (S.bSawPeacefulAlcove && S.bSawValveBreak && S.bSawMidFightScaleUp && S.bScalingPreservedDamage
			&& S.MaxScaledPlayersObserved >= 3 && S.bSawGoldSoakContained && S.bSawPlayerDowned
			&& S.bSawReviveChannel && S.bSawReviveCompleted && S.bSawKill && Bull->ParticipantCount() >= 3 && S.PaidGuests.Num() == 3)
		{
			S.Pass(FString::Printf(TEXT("group_clear scaled=%d contributors=%d soak=1 revive=1 mask=0x%02x"),
				S.MaxScaledPlayersObserved, Bull->ParticipantCount(), static_cast<uint32>(Bull->BrokenMask())));
		}
	}
	else if (S.Scenario == EScenario::Wipe)
	{
		if (S.bSawPeacefulAlcove && S.bSawPreWipeDamage && S.bSawWipeDowned
			&& S.bSawWipeAlcoveRespawn && S.bSawBossWipeReset)
		{
			S.Pass(FString::Printf(TEXT("wipe_reset epoch=%u->%u hp=%d/%d"),
				S.InitialEpoch, Bull->Epoch(), CurHp, CurMaxHp));
		}
	}
}

void TickClient(ACalyxController& PC, float Dt)
{
	if (!IsClientEnabled() || !PC.IsLocalController())
	{
		return;
	}

	FClientRunner& Runner = ClientState();
	if (Runner.OwnerPC.Get() != &PC)
	{
		Runner.Init(PC, ParseClientRole(), ActiveScenario());
	}
	Runner.Step(PC, Dt);
}
} // namespace BullCheck

#endif // WITH_EDITOR
