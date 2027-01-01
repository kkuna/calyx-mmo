#include "HuntBullPilot.h"

#if WITH_EDITOR

#include "BellowBull.h"
#include "BellowBullRules.h"
#include "Calyx.h"
#include "CalyxBullSaveCheck.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxProfileComponent.h"
#include "CalyxWeaponData.h"
#include "CalyxWorld.h"
#include "HuntClientGroup.h"
#include "HuntPlayerComponent.h"

#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/HitResult.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "GameFramework/PlayerInput.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace HuntBullPilot
{
namespace
{
	constexpr float SampleIntervalSec = 0.10f;
	constexpr float MinEdgeSampleGapSec = 0.02f;
	constexpr float NetStatsIntervalSec = 1.0f;
	constexpr float PostClaimSettleSec = 1.8f;
	constexpr float PostClaimMultiProcSettleSec = 3.2f;
	constexpr float PostKillClaimMaxWaitSec = 19.0f; // strictly < BellowBullRules::ResetDelaySec (25.0s)

	// Foundry combat floor clamps: strictly inside 2900 cm yard and outside arrival alcove (localX <= -1820).
	constexpr double SpawnRingRadiusCm = 1650.0;
	constexpr float CombatFloorRadiusCm = 2200.f;
	constexpr float ClaimFloorRadiusCm = 2550.f;
	constexpr float SafeAlcoveMinFightX = -1600.f;

	enum class EBullPilotPhase : uint8
	{
		Init,
		SwapToBow,
		Engage,
		ClaimSalvage,
		ClaimedHold,
	};

	const TCHAR* PhaseName(EBullPilotPhase Phase)
	{
		switch (Phase)
		{
		case EBullPilotPhase::Init:         return TEXT("init");
		case EBullPilotPhase::SwapToBow:    return TEXT("swap_bow");
		case EBullPilotPhase::Engage:       return TEXT("engage");
		case EBullPilotPhase::ClaimSalvage: return TEXT("claim_salvage");
		case EBullPilotPhase::ClaimedHold:  return TEXT("claimed_hold");
		default:                            return TEXT("unknown");
		}
	}

	const TCHAR* TelegraphName(EBellowBullTelegraph Shape)
	{
		switch (Shape)
		{
		case EBellowBullTelegraph::Cone:     return TEXT("Cone");
		case EBellowBullTelegraph::Line:     return TEXT("Line");
		case EBellowBullTelegraph::Circle:   return TEXT("Circle");
		case EBellowBullTelegraph::GoldRing: return TEXT("GoldRing");
		default:                             return TEXT("None");
		}
	}

	struct FClientPilotState
	{
		EBullPilotPhase Phase = EBullPilotPhase::Init;
		float PhaseEnteredAt = 0.f;
		float LastElapsed = -1000.f;

		// Normal controller input tracking (keys only; zero direct RPC or rotation cheats)
		TMap<FKey, bool> HeldKeys;
		TArray<FKey> PendingRelease;

		// Deterministic ring placement
		bool bSlotInit = false;
		float BaseAngleDeg = 180.f;
		float RingRadiusCm = 1280.f;

		// Combat pacing & hit confirmation
		bool bLoggedNetConfig = false;
		bool bHoldingDraw = false;
		float DrawStartedAt = -10.f;
		float NextSwapRetryAt = 0.f;
		float LastActionAt = -10.f;
		float AimStartedAt = -10.f;
		bool bWasAiming = false;
		float LastDodgeAt = -10.f;
		bool bLandedHit = false;
		uint32 LastObservedImpactSerial = 0;
		int32 ShotsWithoutHit = 0;
		float DeathObservedAt = -1.f;

		// Post-kill salvage approach, F retries, and owner-replicated receipt tracking
		int32 InitialSalvage = 0;
		bool bCapturedInitialSalvage = false;
		bool bClaimed = false;
		float ClaimObservedAt = -1.f;
		float SalvageGainFirstAt = -1.f;
		int32 ClaimAttempts = 0;
		float NextClaimTapAt = -10.f;
		bool bClaimGoalValid = false;
		FVector ClaimGoalPos = FVector::ZeroVector;
		FVector ClaimGoalBullPos = FVector::ZeroVector;
		float ClaimRetryAngleDeg = 0.f;
		FVector ClaimStallAnchor = FVector::ZeroVector;
		float ClaimStallAnchorAt = -10.f;
		float ClaimSlideUntil = -10.f;
		float ClaimSlideSign = 1.f;
		FVector ClaimSlideDir = FVector::ZeroVector;

		// ~10 Hz + edge-triggered snapshot state
		float NextSampleAt = 0.f;
		float LastSampleAt = -10.f;
		int32 SampledHp = INDEX_NONE;
		int32 SampledBroken = INDEX_NONE;
		int32 SampledScaled = INDEX_NONE;
		int32 SampledDead = INDEX_NONE;
		int32 SampledWeapon = INDEX_NONE;
		int32 SampledSalvage = INDEX_NONE;
		int32 SampledHasRight = INDEX_NONE;
		FString SampledPhase;
	};

	struct FServerSamplerState
	{
		TWeakObjectPtr<UWorld> World;
		float NextNetStatsAt = 0.f;
		bool bEmittedKillTally = false;
		bool bEmittedClaimTally = false;
		bool bEmittedNetConfig = false;
	};

	TMap<TWeakObjectPtr<ACalyxController>, FClientPilotState> GClientStates;
	FServerSamplerState GServerState;

	FString EscapeJson(const FString& In)
	{
		FString Out;
		Out.Reserve(In.Len());
		for (TCHAR Ch : In)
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
		return Out.IsEmpty() ? FString(TEXT("none")) : Out;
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
		const FString& Id = Player->HuntGuestId();
		return !Id.IsEmpty() ? Id : FString::Printf(TEXT("seat:%u"), static_cast<uint32>(Player->Seat));
	}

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

	void HoldKey(ACalyxController* Controller, FClientPilotState& State, const FKey& Key, bool bDown)
	{
		bool& bWasDown = State.HeldKeys.FindOrAdd(Key, false);
		if (bWasDown == bDown)
		{
			return;
		}
		bWasDown = bDown;
		InjectKey(Controller, Key, bDown);
	}

	void TapKey(ACalyxController* Controller, FClientPilotState& State, const FKey& Key)
	{
		HoldKey(Controller, State, Key, true);
		State.PendingRelease.AddUnique(Key);
	}

	void ReleasePendingTaps(ACalyxController* Controller, FClientPilotState& State)
	{
		for (const FKey& Key : State.PendingRelease)
		{
			HoldKey(Controller, State, Key, false);
		}
		State.PendingRelease.Reset();
	}

	void ReleaseAllKeys(ACalyxController* Controller, FClientPilotState& State)
	{
		TArray<FKey> KeysToRelease;
		for (const TPair<FKey, bool>& Pair : State.HeldKeys)
		{
			if (Pair.Value)
			{
				KeysToRelease.Add(Pair.Key);
			}
		}
		for (const FKey& Key : KeysToRelease)
		{
			HoldKey(Controller, State, Key, false);
		}
		State.PendingRelease.Reset();
		State.bHoldingDraw = false;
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

	/** Matches CalyxStrikes.cpp over-shoulder bow sight ray and drives camera purely via MouseX/MouseY. */
	void AimAtPoint(
		ACalyxController* Controller,
		const ACalyxCharacter* Me,
		const FVector& TargetWorld,
		float Dt,
		float& OutAbsYawErr,
		float& OutAbsPitchErr)
	{
		const FRotator View = Controller->GetControlRotation();
		const FRotationMatrix ViewM(View);
		const FVector RayOrigin = Me->GetActorLocation() + FVector(0.f, 0.f, 55.f)
			+ ViewM.GetUnitAxis(EAxis::Y) * 48.f
			+ ViewM.GetUnitAxis(EAxis::Z) * 22.f;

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
		const float Gain = FMath::Clamp(Dt * 12.f, 0.16f, 0.50f);
		constexpr float MaxStepDeg = 32.f;
		const float StepYaw = FMath::Clamp(DYaw * Gain, -MaxStepDeg, MaxStepDeg);
		const float StepPitch = FMath::Clamp(DPitch * Gain, -MaxStepDeg, MaxStepDeg);

		const float RawX = StepYaw / (SensX * 2.5f * AimScale);
		const float RawY = StepPitch / (SensY * 2.5f * AimScale);
		InjectMouse(Controller, RawX, RawY, Dt);
	}

	void SteerWithWASD(ACalyxController* Controller, FClientPilotState& State, const FVector& DesiredMoveDir2D)
	{
		if (DesiredMoveDir2D.SizeSquared2D() < 0.04f)
		{
			HoldKey(Controller, State, EKeys::W, false);
			HoldKey(Controller, State, EKeys::S, false);
			HoldKey(Controller, State, EKeys::A, false);
			HoldKey(Controller, State, EKeys::D, false);
			return;
		}

		const FVector Dir = DesiredMoveDir2D.GetSafeNormal2D();
		const FRotator Flat(0.f, Controller->GetControlRotation().Yaw, 0.f);
		const FVector FlatFwd = Flat.RotateVector(FVector::ForwardVector);
		const FVector FlatRight = Flat.RotateVector(FVector::RightVector);

		const float F = FVector::DotProduct(Dir, FlatFwd);
		const float R = FVector::DotProduct(Dir, FlatRight);
		HoldKey(Controller, State, EKeys::W, F > 0.25f);
		HoldKey(Controller, State, EKeys::S, F < -0.25f);
		HoldKey(Controller, State, EKeys::D, R > 0.25f);
		HoldKey(Controller, State, EKeys::A, R < -0.25f);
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
	 * Validates that a post-kill salvage claim spot is inside the flat Foundry yard,
	 * outside the safe arrival alcove (so F never triggers passage), within legal claim
	 * radius, free of static walls/boulders, and has unobstructed ECC_WorldStatic LOS
	 * matching ABellowBull::HasClaimLineOfSight.
	 */
	bool IsClaimPointClearAndVisible(
		const UWorld* World,
		const ACalyxCharacter* Me,
		const ABellowBull* Bull,
		const FVector& CandidatePos,
		const FVector& ArenaCenter)
	{
		if (!World || !IsValid(Me) || !IsValid(Bull))
		{
			return false;
		}
		if (FVector::Dist2D(CandidatePos, ArenaCenter) > ClaimFloorRadiusCm)
		{
			return false;
		}
		if (BellowBullRules::IsInArrivalAlcove(CandidatePos, ArenaCenter)
			|| (CandidatePos.X - ArenaCenter.X) <= SafeAlcoveMinFightX)
		{
			return false;
		}
		const FVector BullPos = Bull->GetActorLocation();
		const float DistToBull = FVector::Dist2D(CandidatePos, BullPos);
		if (DistToBull < 180.f || DistToBull > (ABellowBull::LootClaimRadius - 60.f))
		{
			return false;
		}

		FCollisionQueryParams Params(SCENE_QUERY_STAT(HuntBullClaimSpot), false);
		Params.AddIgnoredActor(Me);
		Params.AddIgnoredActor(Bull);
		const FCollisionObjectQueryParams StaticObj(ECC_WorldStatic);

		// Ensure player capsule can stand cleanly at CandidatePos without wedging into rim rock.
		const FVector CapsuleCenter = CandidatePos + FVector(0.f, 0.f, 105.f);
		if (World->OverlapAnyTestByObjectType(
			CapsuleCenter,
			FQuat::Identity,
			StaticObj,
			FCollisionShape::MakeCapsule(44.f, 52.f),
			Params))
		{
			return false;
		}

		// Match ABellowBull::HasClaimLineOfSight: +40 cm player height to +60 cm bull height against ECC_WorldStatic.
		const FVector From = CandidatePos + FVector(0.f, 0.f, 40.f);
		const FVector To = BullPos + FVector(0.f, 0.f, 60.f);
		FHitResult Hit;
		return !World->LineTraceSingleByObjectType(Hit, From, To, StaticObj, Params);
	}

	/**
	 * Resolves a reachable, visible, near-side salvage claim point around the dead Alpha Bellow-Bull
	 * staggered across three rings inside the 520 cm claim radius so up to 20 players spread cleanly.
	 */
	FVector ResolveBullClaimGoal(
		const UWorld* World,
		const ACalyxCharacter* Me,
		const ABellowBull* Bull,
		int32 Seat,
		float RetryAngleOffsetDeg,
		float TightenCm)
	{
		const FVector ArenaCenter = Bull->ArenaCenterLocation();
		const FVector BullPos = Bull->GetActorLocation();
		const FVector MyPos = Me->GetActorLocation();

		const int32 RingIdx = FMath::Clamp(Seat / 8, 0, 2);
		const float BaseR = 235.f + static_cast<float>(RingIdx) * 85.f; // 235, 320, 405 cm (< 520 cm)
		const float DesiredR = FMath::Clamp(BaseR - TightenCm, 190.f, ABellowBull::LootClaimRadius - 80.f);

		FVector Approach = MyPos - BullPos;
		Approach.Z = 0.0;
		const float ApproachYaw = Approach.IsNearlyZero()
			? (180.f + static_cast<float>(Seat) * 18.f)
			: Approach.Rotation().Yaw;

		FVector BullLocal = BullPos - ArenaCenter;
		BullLocal.Z = 0.0;
		const float BullR = static_cast<float>(BullLocal.Size2D());

		float AnchorYaw = ApproachYaw;
		if (BullR > 1550.f)
		{
			// Corpse is near the outer rim: bias to the open inward-facing near side so nobody
			// walks behind the corpse toward perimeter rocks or out-of-LOS wall edges.
			const float InwardYaw = (-BullLocal).Rotation().Yaw;
			const float RelYaw = FMath::Clamp(FRotator::NormalizeAxis(ApproachYaw - InwardYaw), -90.f, 90.f);
			const float SeatSpread = static_cast<float>((Seat % 5) - 2) * 14.f;
			AnchorYaw = InwardYaw + FMath::Clamp(RelYaw + SeatSpread, -105.f, 105.f);
		}
		else
		{
			AnchorYaw = ApproachYaw + static_cast<float>((Seat % 5) - 2) * 12.f;
		}
		AnchorYaw += RetryAngleOffsetDeg;

		auto MakePoint = [&](float YawDeg, float RadiusCm) -> FVector
		{
			const float Rad = FMath::DegreesToRadians(YawDeg);
			return FVector(
				BullPos.X + FMath::Cos(Rad) * RadiusCm,
				BullPos.Y + FMath::Sin(Rad) * RadiusCm,
				ArenaCenter.Z);
		};

		static const float AngleOffsets[] = {
			0.f, 24.f, -24.f, 48.f, -48.f, 75.f, -75.f, 105.f, -105.f, 140.f, -140.f, 180.f
		};
		const float CandidateRadii[] = { DesiredR, 260.f, 205.f };

		for (float R : CandidateRadii)
		{
			for (float Offset : AngleOffsets)
			{
				const FVector Cand = MakePoint(AnchorYaw + Offset, R);
				if (IsClaimPointClearAndVisible(World, Me, Bull, Cand, ArenaCenter))
				{
					return Cand;
				}
			}
		}

		// Final inward fallback strictly inside claim radius and combat floor.
		FVector InwardDir = (ArenaCenter - BullPos).GetSafeNormal2D();
		if (InwardDir.IsNearlyZero())
		{
			InwardDir = FVector(-1.f, 0.f, 0.f);
		}
		return ClampToCombatFloor(BullPos + InwardDir * 225.f, ArenaCenter);
	}

	FVector ComputeSeparationVector(const UWorld* World, const ACalyxCharacter* Me, float MinSepCm)
	{
		FVector Push = FVector::ZeroVector;
		if (!World || !Me)
		{
			return Push;
		}
		const FVector MyPos = Me->GetActorLocation();
		for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
		{
			const ACalyxCharacter* Other = *It;
			if (!IsValid(Other) || Other == Me)
			{
				continue;
			}
			FVector Away = MyPos - Other->GetActorLocation();
			Away.Z = 0.f;
			const float Dist = Away.Size();
			if (Dist > 1.f && Dist < MinSepCm)
			{
				Push += (Away / Dist) * ((MinSepCm - Dist) / MinSepCm);
			}
			else if (Dist <= 1.f)
			{
				const float A = FMath::DegreesToRadians(Me->Seat * 137.5f);
				Push += FVector(FMath::Cos(A), FMath::Sin(A), 0.f);
			}
		}
		return Push;
	}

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

	void EmitAction(const UWorld* World, const ACalyxCharacter* Me, EBullPilotPhase Phase, const TCHAR* Action, const TCHAR* Detail)
	{
		if (!FCalyxTelemetry::On() || !World || !Me)
		{
			return;
		}
		FCalyxTelemetry::Event(
			World,
			TEXT("hunt_action"),
			FString::Printf(
				TEXT("\"me\":\"%s\",\"phase\":\"%s\",\"action\":\"%s\",\"detail\":\"%s\""),
				*EscapeJson(Me->SeatName()),
				PhaseName(Phase),
				Action,
				Detail));
	}

	void EnterPhase(const UWorld* World, const ACalyxCharacter* Me, FClientPilotState& State, EBullPilotPhase Next, float Elapsed)
	{
		if (State.Phase == Next)
		{
			return;
		}
		State.Phase = Next;
		State.PhaseEnteredAt = Elapsed;
		EmitAction(World, Me, Next, TEXT("phase"), PhaseName(Next));
	}

	void EmitClientNetConfig(const UWorld* World, const ACalyxCharacter* Me)
	{
		if (!World || !Me || !FCalyxTelemetry::On())
		{
			return;
		}
		const UNetDriver* NetDriver = World->GetNetDriver();
		const UNetConnection* ServerConn = NetDriver ? NetDriver->ServerConnection.Get() : nullptr;
		const bool bConnected = (ServerConn != nullptr && ServerConn->GetConnectionState() == USOCK_Open);
		int32 PktLag = 0;
		int32 PktLoss = 0;
#if DO_ENABLE_NET_TEST
		if (NetDriver)
		{
			PktLag = NetDriver->PacketSimulationSettings.PktLag;
			PktLoss = NetDriver->PacketSimulationSettings.PktLoss;
		}
#endif
		FCalyxTelemetry::Event(
			World,
			TEXT("net_config"),
			FString::Printf(
				TEXT("\"role\":\"client\",\"me\":\"%s\",\"pktLag\":%d,\"pktLoss\":%d,\"connected\":%d"),
				*EscapeJson(Me->SeatName()),
				PktLag,
				PktLoss,
				bConnected ? 1 : 0));
	}

	void EmitSnapshot(
		const UWorld* World,
		float Elapsed,
		bool bIsServer,
		const ACalyxCharacter* Me,
		const FClientPilotState* PilotState)
	{
		if (!World || !FCalyxTelemetry::On())
		{
			return;
		}

		const ABellowBull* Bull = FindBull(World);
		FString Out;
		Out.Reserve(3072);

		const float FrameMs = World->GetDeltaSeconds() * 1000.f;
		if (bIsServer)
		{
			const double WorkMs = FMath::Max(0.0, FApp::GetDeltaTime() - FApp::GetIdleTime()) * 1000.0;
			Out += FString::Printf(
				TEXT("\"role\":\"server\",\"me\":\"server\",\"elapsed\":%.3f,\"ms\":%.2f,\"workMs\":%.3f"),
				Elapsed,
				FrameMs,
				WorkMs);
		}
		else
		{
			const FString MeName = Me ? EscapeJson(Me->SeatName()) : FString(TEXT("?"));
			const UCalyxMovement* MoveComp = Me ? Cast<UCalyxMovement>(Me->GetCharacterMovement()) : nullptr;
			const UHuntPlayerComponent* MeComp = Me ? Me->Hunt.Get() : nullptr;
			const int32 Corrections = MoveComp ? MoveComp->Corrections : 0;
			const float LargestCorr = MoveComp ? MoveComp->LargestCorrection : 0.f;
			const int32 MySalvage = MeComp ? MeComp->Salvage : 0;
			const int32 MyRight = (MeComp && Bull && MeComp->HasUnclaimedSalvage(Bull)) ? 1 : 0;
			Out += FString::Printf(
				TEXT("\"role\":\"client\",\"me\":\"%s\",\"elapsed\":%.3f,\"phase\":\"%s\",\"ms\":%.2f,\"corr\":%d,\"corrMax\":%.1f,\"mySalvage\":%d,\"myRight\":%d"),
				*MeName,
				Elapsed,
				PilotState ? PhaseName(PilotState->Phase) : TEXT("none"),
				FrameMs,
				Corrections,
				LargestCorr,
				MySalvage,
				MyRight);
		}

		if (Bull)
		{
			const FVector BP = Bull->GetActorLocation();
			Out += FString::Printf(
				TEXT(",\"bull\":{\"p\":[%.1f,%.1f,%.1f],\"yaw\":%.1f,\"hp\":%d,\"maxHp\":%d,\"lvHp\":%d,\"lvMaxHp\":%d,\"rvHp\":%d,\"rvMaxHp\":%d,\"broken\":%u,\"scaled\":%d,\"participants\":%d,\"dead\":%d,\"phase\":\"%s\",\"cast\":\"%s\",\"down01\":%.3f,\"epoch\":%u}"),
				BP.X, BP.Y, BP.Z,
				Bull->GetActorRotation().Yaw,
				Bull->Hp(),
				Bull->MaxHp(),
				Bull->PartHp(BellowBullRules::LeftValvePart),
				Bull->PartMaxHp(BellowBullRules::LeftValvePart),
				Bull->PartHp(BellowBullRules::RightValvePart),
				Bull->PartMaxHp(BellowBullRules::RightValvePart),
				static_cast<uint32>(Bull->BrokenMask()),
				Bull->ScaledPlayers(),
				Bull->ParticipantCount(),
				Bull->IsDead() ? 1 : 0,
				Bull->CurrentPhaseName(),
				TelegraphName(Bull->ActiveTelegraph()),
				Bull->Down01(),
				Bull->Epoch());
		}
		else
		{
			Out += TEXT(",\"bull\":null");
		}

		TArray<const ACalyxCharacter*> Players;
		for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed())
			{
				Players.Add(*It);
			}
		}
		Players.Sort([](const ACalyxCharacter& A, const ACalyxCharacter& B) { return A.Seat < B.Seat; });

		Out += FString::Printf(TEXT(",\"nPlayers\":%d,\"players\":{"), Players.Num());
		for (int32 I = 0; I < Players.Num(); ++I)
		{
			const ACalyxCharacter* C = Players[I];
			const UHuntPlayerComponent* Comp = C->Hunt.Get();
			const FVector P = C->GetActorLocation();
			const int32 Contrib = (bIsServer && Bull) ? Bull->ContributionOf(ResolveStableGuestId(C)) : -1;
			if (I > 0)
			{
				Out += TEXT(",");
			}
			if (bIsServer)
			{
				const int32 SalvageVal = Comp ? Comp->Salvage : 0;
				const int32 HasRightVal = (Comp && Bull && Comp->HasUnclaimedSalvage(Bull)) ? 1 : 0;
				Out += FString::Printf(
					TEXT("\"%s\":{\"seat\":%d,\"p\":[%.1f,%.1f],\"yaw\":%.1f,\"hp\":%d,\"wp\":%d,\"aim\":%d,\"atk\":%d,\"down\":%d,\"contrib\":%d,\"salvage\":%d,\"hasRight\":%d}"),
					*EscapeJson(C->SeatName()),
					static_cast<int32>(C->Seat),
					P.X, P.Y,
					C->GetActorRotation().Yaw,
					Comp ? Comp->Hp : -1,
					static_cast<int32>(C->Weapon),
					C->bAiming ? 1 : 0,
					static_cast<int32>(C->LastAttack.Serial),
					(Comp && Comp->IsDowned()) ? 1 : 0,
					Contrib,
					SalvageVal,
					HasRightVal);
			}
			else
			{
				Out += FString::Printf(
					TEXT("\"%s\":{\"seat\":%d,\"p\":[%.1f,%.1f],\"yaw\":%.1f,\"hp\":%d,\"wp\":%d,\"aim\":%d,\"atk\":%d,\"down\":%d,\"contrib\":%d}"),
					*EscapeJson(C->SeatName()),
					static_cast<int32>(C->Seat),
					P.X, P.Y,
					C->GetActorRotation().Yaw,
					Comp ? Comp->Hp : -1,
					static_cast<int32>(C->Weapon),
					C->bAiming ? 1 : 0,
					static_cast<int32>(C->LastAttack.Serial),
					(Comp && Comp->IsDowned()) ? 1 : 0,
					Contrib);
			}
		}
		Out += TEXT("}");

		FCalyxTelemetry::Event(World, TEXT("hunt"), Out);
	}

	void MaybeSampleClient(
		const UWorld* World,
		float Elapsed,
		const ACalyxCharacter* Me,
		const ABellowBull* Bull,
		FClientPilotState& State)
	{
		if (!FCalyxTelemetry::On() || Elapsed < 0.f)
		{
			return;
		}

		const int32 CurHp = Bull ? Bull->Hp() : INDEX_NONE;
		const int32 CurBroken = Bull ? static_cast<int32>(Bull->BrokenMask()) : INDEX_NONE;
		const int32 CurScaled = Bull ? Bull->ScaledPlayers() : INDEX_NONE;
		const int32 CurDead = Bull ? (Bull->IsDead() ? 1 : 0) : INDEX_NONE;
		const int32 CurWp = Me ? static_cast<int32>(Me->Weapon) : INDEX_NONE;
		const UHuntPlayerComponent* MeComp = Me ? Me->Hunt.Get() : nullptr;
		const int32 CurSalvage = MeComp ? MeComp->Salvage : INDEX_NONE;
		const int32 CurHasRight = (MeComp && Bull && MeComp->HasUnclaimedSalvage(Bull)) ? 1 : 0;
		const FString CurPhase = Bull ? Bull->CurrentPhaseName() : TEXT("none");

		const bool bChanged =
			CurHp != State.SampledHp
			|| CurBroken != State.SampledBroken
			|| CurScaled != State.SampledScaled
			|| CurDead != State.SampledDead
			|| CurWp != State.SampledWeapon
			|| CurSalvage != State.SampledSalvage
			|| CurHasRight != State.SampledHasRight
			|| CurPhase != State.SampledPhase;

		const bool bPeriodicDue = Elapsed >= State.NextSampleAt;
		const bool bEdgeDue = bChanged && (Elapsed - State.LastSampleAt >= MinEdgeSampleGapSec);
		if (!bPeriodicDue && !bEdgeDue)
		{
			return;
		}

		EmitSnapshot(World, Elapsed, false, Me, &State);
		State.LastSampleAt = Elapsed;
		if (bPeriodicDue)
		{
			State.NextSampleAt = FMath::Max(State.NextSampleAt + SampleIntervalSec, Elapsed + SampleIntervalSec * 0.5f);
		}
		State.SampledHp = CurHp;
		State.SampledBroken = CurBroken;
		State.SampledScaled = CurScaled;
		State.SampledDead = CurDead;
		State.SampledWeapon = CurWp;
		State.SampledSalvage = CurSalvage;
		State.SampledHasRight = CurHasRight;
		State.SampledPhase = CurPhase;
	}

	void PruneStaleStates()
	{
		if (GClientStates.Num() <= 24)
		{
			return;
		}
		for (auto It = GClientStates.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}
	}

	FVector SelectAimTarget(const ACalyxCharacter* Me, const ABellowBull* Bull, const FClientPilotState& State)
	{
		const FVector BullVel = Bull->GetVelocity();
		// Server traces bow shots at RPC arrival (~60 ms one-way lag), so lead gently and cap lead
		// inside the boss silhouette so shots stay accurate even during 900 cm/s Rush bursts.
		FVector Lead = BullVel * 0.055f;
		Lead.Z = 0.f;
		const float LeadSize = Lead.Size2D();
		if (LeadSize > 75.f)
		{
			Lead *= (75.f / LeadSize);
		}

		// Guarantee first tag and quick recovery after misses by aiming squarely at center mass.
		if (!State.bLandedHit || State.ShotsWithoutHit >= 2)
		{
			return Bull->TargetCenter() + Lead;
		}

		const int32 Seat = static_cast<int32>(Me->Seat);
		const int32 Role = Seat % 3;
		if (Role == 0 && !Bull->IsLeftValveBroken())
		{
			return Bull->PartCenter(BellowBullRules::LeftValvePart) + Lead;
		}
		if (Role == 1 && !Bull->IsRightValveBroken())
		{
			return Bull->PartCenter(BellowBullRules::RightValvePart) + Lead;
		}
		return Bull->TargetCenter() + Lead;
	}
} // namespace

bool IsEnabled()
{
	static const bool bEnabled =
		FParse::Param(FCommandLine::Get(), TEXT("HuntTest"))
		&& FParse::Param(FCommandLine::Get(), TEXT("HuntBull"));
	return bEnabled;
}

FTransform FoundryRingSpawnTransform(uint8 Seat)
{
	const FVector Center = BellowBullRules::DefaultArenaCenter();
	const FVector BossHome = Center + BellowBullRules::HomeOffset();
	const int32 Slot = (Seat % 2 == 1) ? ((static_cast<int32>(Seat) + 1) / 2) : (-static_cast<int32>(Seat) / 2);
	const double AngleDeg = 180.0 + static_cast<double>(Slot) * 18.0;
	const double AngleRad = FMath::DegreesToRadians(AngleDeg);
	const FVector SpawnPos(
		Center.X + FMath::Cos(AngleRad) * SpawnRingRadiusCm,
		Center.Y + FMath::Sin(AngleRad) * SpawnRingRadiusCm,
		Center.Z + 95.0);
	const FRotator Facing = (BossHome - SpawnPos).GetSafeNormal2D().Rotation();
	return FTransform(FRotator(0.f, Facing.Yaw, 0.f), SpawnPos);
}

void SpawnBoss(UWorld* World)
{
	if (!IsEnabled() || !World || World->GetNetMode() == NM_Client)
	{
		return;
	}
	if (FindBull(World))
	{
		return;
	}

	const FVector Home = BellowBullRules::DefaultArenaCenter() + BellowBullRules::HomeOffset();
	const FTransform Xform(FRotator(0.f, BellowBullRules::HomeYawDeg, 0.f), Home);
	if (ABellowBull* Boss = World->SpawnActorDeferred<ABellowBull>(
		ABellowBull::StaticClass(),
		Xform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
	{
		Boss->ConfigureArena(BellowBullRules::DefaultArenaCenter());
		Boss->FinishSpawning(Xform);
		UE_LOG(LogCalyx, Display, TEXT("HuntBullPilot: spawned Alpha Bellow-Bull at %s hp=%d/%d scaled=%d"),
			*Boss->GetActorLocation().ToCompactString(), Boss->Hp(), Boss->MaxHp(), Boss->ScaledPlayers());
	}
}

void EmitServerNetConfig(UWorld* World)
{
	if (!World || !FCalyxTelemetry::On() || World->GetNetMode() == NM_Client)
	{
		return;
	}
	const UNetDriver* NetDriver = World->GetNetDriver();
	const ABellowBull* Bull = FindBull(World);
	const int32 MaxTickRate = NetDriver ? NetDriver->GetNetServerMaxTickRate() : 0;
	const int32 Conns = NetDriver ? NetDriver->ClientConnections.Num() : 0;
	int32 PktLag = 0;
	int32 PktLoss = 0;
#if DO_ENABLE_NET_TEST
	if (NetDriver)
	{
		PktLag = NetDriver->PacketSimulationSettings.PktLag;
		PktLoss = NetDriver->PacketSimulationSettings.PktLoss;
	}
#endif
	const float BullNetHz = Bull ? Bull->GetNetUpdateFrequency() : 0.f;
	const float CharNetHz = GetDefault<ACalyxCharacter>()->GetNetUpdateFrequency();

	FCalyxTelemetry::Event(
		World,
		TEXT("net_config"),
		FString::Printf(
			TEXT("\"role\":\"server\",\"target\":\"bellow_bull\",\"netServerMaxTickRate\":%d,\"pktLag\":%d,\"pktLoss\":%d,\"connections\":%d,\"bullNetUpdateHz\":%.1f,\"charNetUpdateHz\":%.1f"),
			MaxTickRate,
			PktLag,
			PktLoss,
			Conns,
			BullNetHz,
			CharNetHz));
	GServerState.World = World;
	GServerState.bEmittedNetConfig = true;
}

void EmitServerNetStats(UWorld* World, bool bFinal)
{
	if (!World || !FCalyxTelemetry::On() || World->GetNetMode() == NM_Client)
	{
		return;
	}
	const UNetDriver* NetDriver = World->GetNetDriver();
	if (!NetDriver)
	{
		return;
	}
	FCalyxTelemetry::Event(
		World,
		TEXT("net_stats"),
		FString::Printf(
			TEXT("\"role\":\"server\",\"final\":%d,\"conns\":%d,\"inBps\":%u,\"outBps\":%u,\"inBytes\":%u,\"outBytes\":%u,\"inPkts\":%u,\"outPkts\":%u,\"inLost\":%u,\"outLost\":%u"),
			bFinal ? 1 : 0,
			NetDriver->ClientConnections.Num(),
			NetDriver->InBytesPerSecond,
			NetDriver->OutBytesPerSecond,
			NetDriver->InTotalBytes,
			NetDriver->OutTotalBytes,
			NetDriver->InTotalPackets,
			NetDriver->OutTotalPackets,
			NetDriver->InTotalPacketsLost,
			NetDriver->OutTotalPacketsLost));
}

void EmitServerTally(UWorld* World, bool bFinal)
{
	if (!World || !FCalyxTelemetry::On() || World->GetNetMode() == NM_Client)
	{
		return;
	}
	const ABellowBull* Bull = FindBull(World);
	if (!Bull)
	{
		return;
	}

	TArray<const ACalyxCharacter*> Players;
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed())
		{
			Players.Add(*It);
		}
	}
	Players.Sort([](const ACalyxCharacter& A, const ACalyxCharacter& B) { return A.Seat < B.Seat; });
	if (bFinal && GServerState.bEmittedKillTally && Players.IsEmpty())
	{
		return;
	}

	int64 TotalContrib = 0;
	int64 TotalSalvage = 0;
	int32 ClaimedCount = 0;
	FString MapJson;
	FString SalvageJson;
	MapJson.Reserve(512);
	SalvageJson.Reserve(512);
	for (int32 I = 0; I < Players.Num(); ++I)
	{
		const ACalyxCharacter* C = Players[I];
		const int32 Contrib = Bull->ContributionOf(ResolveStableGuestId(C));
		const int32 SalvageVal = C->Hunt ? C->Hunt->Salvage : 0;
		TotalContrib += Contrib;
		TotalSalvage += SalvageVal;
		if (SalvageVal > 0)
		{
			++ClaimedCount;
		}
		if (I > 0)
		{
			MapJson += TEXT(",");
			SalvageJson += TEXT(",");
		}
		const FString SeatEsc = EscapeJson(C->SeatName());
		MapJson += FString::Printf(TEXT("\"%s\":%d"), *SeatEsc, Contrib);
		SalvageJson += FString::Printf(TEXT("\"%s\":%d"), *SeatEsc, SalvageVal);
	}

	FCalyxTelemetry::Event(
		World,
		TEXT("bull_tally"),
		FString::Printf(
			TEXT("\"final\":%d,\"epoch\":%u,\"scaled\":%d,\"maxHp\":%d,\"hp\":%d,\"dead\":%d,\"broken\":%u,\"participants\":%d,\"totalContrib\":%lld,\"claimed\":%d,\"totalSalvage\":%lld,\"players\":{%s},\"salvage\":{%s}"),
			bFinal ? 1 : 0,
			Bull->Epoch(),
			Bull->ScaledPlayers(),
			Bull->MaxHp(),
			Bull->Hp(),
			Bull->IsDead() ? 1 : 0,
			static_cast<uint32>(Bull->BrokenMask()),
			Bull->ParticipantCount(),
			TotalContrib,
			ClaimedCount,
			TotalSalvage,
			*MapJson,
			*SalvageJson));
}

void SampleServer(UWorld* World, float Elapsed)
{
	if (!World || !FCalyxTelemetry::On())
	{
		return;
	}

	if (GServerState.World.Get() != World)
	{
		GServerState = FServerSamplerState();
		GServerState.World = World;
	}
	if (!GServerState.bEmittedNetConfig)
	{
		EmitServerNetConfig(World);
	}

	EmitSnapshot(World, Elapsed, true, nullptr, nullptr);

	if (Elapsed >= GServerState.NextNetStatsAt)
	{
		EmitServerNetStats(World, false);
		GServerState.NextNetStatsAt = Elapsed + NetStatsIntervalSec;
	}

	if (!GServerState.bEmittedKillTally)
	{
		if (const ABellowBull* Bull = FindBull(World); Bull && Bull->IsDead())
		{
			GServerState.bEmittedKillTally = true;
			EmitServerTally(World, false);
			EmitServerNetStats(World, false);
		}
	}

	if (!GServerState.bEmittedClaimTally)
	{
		if (const ABellowBull* Bull = FindBull(World); Bull && Bull->IsDead())
		{
			int32 ActivePlayers = 0;
			int32 ClaimedPlayers = 0;
			for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
			{
				if (IsValid(*It) && !It->IsActorBeingDestroyed())
				{
					++ActivePlayers;
					if (It->Hunt && It->Hunt->Salvage > 0)
					{
						++ClaimedPlayers;
					}
				}
			}
			const int32 TargetClaims = FMath::Max(Bull->ParticipantCount(), ActivePlayers);
			if (TargetClaims > 0 && ClaimedPlayers >= TargetClaims)
			{
				GServerState.bEmittedClaimTally = true;
				EmitServerTally(World, false);
				EmitServerNetStats(World, false);
			}
		}
	}
}

bool ShouldMainClientExit(const ACalyxController* Controller, float Elapsed)
{
	if (!Controller || !Controller->IsLocalController())
	{
		return false;
	}
	const UWorld* World = Controller->GetWorld();
	if (!World || IsHuntGuestWorld(World))
	{
		return false;
	}
	const FClientPilotState* MainState = GClientStates.Find(const_cast<ACalyxController*>(Controller));
	if (!MainState || MainState->DeathObservedAt < 0.f)
	{
		return false;
	}

	// Hard post-kill safety cap strictly below BellowBullRules::ResetDelaySec (25s) so the
	// wreck does not despawn/reset before exiting; overall trial is also capped by HuntDuration().
	const float SinceDeath = Elapsed - MainState->DeathObservedAt;
	if (SinceDeath >= PostKillClaimMaxWaitSec)
	{
		return true;
	}

	int32 ExtraClients = 0;
	FParse::Value(FCommandLine::Get(), TEXT("HuntExtraClients="), ExtraClients);
	const int32 ExpectedLocalClients = 1 + FMath::Clamp(ExtraClients, 0, 19);

	int32 TotalPlayers = 1;
	FParse::Value(FCommandLine::Get(), TEXT("HuntPlayers="), TotalPlayers);
	TotalPlayers = FMath::Clamp(TotalPlayers, ExpectedLocalClients, 20);

	int32 ValidLocalCount = 0;
	int32 ClaimedLocalCount = 0;
	float LatestClaimAt = -1.f;
	for (const TPair<TWeakObjectPtr<ACalyxController>, FClientPilotState>& Pair : GClientStates)
	{
		if (!Pair.Key.IsValid())
		{
			continue;
		}
		++ValidLocalCount;
		if (Pair.Value.bClaimed)
		{
			++ClaimedLocalCount;
			LatestClaimAt = FMath::Max(LatestClaimAt, Pair.Value.ClaimObservedAt);
		}
	}

	if (ValidLocalCount >= ExpectedLocalClients
		&& ClaimedLocalCount >= ValidLocalCount
		&& LatestClaimAt >= 0.f)
	{
		const float SettleSec = (ExpectedLocalClients < TotalPlayers)
			? PostClaimMultiProcSettleSec
			: PostClaimSettleSec;
		if ((Elapsed - LatestClaimAt) >= SettleSec)
		{
			return true;
		}
	}
	return false;
}

void RunClient(ACalyxController* Controller, float Elapsed, float Dt)
{
	if (!Controller || !Controller->IsLocalController())
	{
		return;
	}
	UWorld* World = Controller->GetWorld();
	if (!World)
	{
		return;
	}

	PruneStaleStates();
	FClientPilotState& State = GClientStates.FindOrAdd(Controller);
	if (Elapsed < State.LastElapsed - 1.0f)
	{
		State = FClientPilotState();
	}
	State.LastElapsed = Elapsed;

	// Finish single-frame key taps from the prior tick.
	ReleasePendingTaps(Controller, State);

	if (Elapsed < 0.f)
	{
		ReleaseAllKeys(Controller, State);
		return;
	}

	const float SafeDt = FMath::Clamp(Dt > 0.f ? Dt : World->GetDeltaSeconds(), 0.001f, 0.1f);
	ACalyxCharacter* Me = Cast<ACalyxCharacter>(Controller->GetPawn());
	if (!Me)
	{
		return;
	}

	if (!State.bLoggedNetConfig)
	{
		State.bLoggedNetConfig = true;
		EmitClientNetConfig(World, Me);
	}

	const int32 Seat = FMath::Clamp(static_cast<int32>(Me->Seat), 0, 19);
	if (!State.bCapturedInitialSalvage)
	{
		State.InitialSalvage = Me->Hunt ? Me->Hunt->Salvage : 0;
		State.bCapturedInitialSalvage = true;
	}
	if (!State.bSlotInit)
	{
		const int32 Slot = (Seat % 2 == 1) ? ((Seat + 1) / 2) : (-Seat / 2);
		State.BaseAngleDeg = 180.f + static_cast<float>(Slot) * 18.f;
		State.RingRadiusCm = 1180.f + static_cast<float>(Seat % 4) * 135.f; // 11.8m .. 15.85m
		State.ClaimSlideSign = (Seat % 2 == 0) ? 1.f : -1.f;
		State.bSlotInit = true;
	}

	ABellowBull* Bull = FindBull(World);
	MaybeSampleClient(World, Elapsed, Me, Bull, State);

	if (!Bull)
	{
		ReleaseAllKeys(Controller, State);
		return;
	}

	// Track authoritative hit receipts returned to this client via ClientStrike.
	for (const FCalyxImpact& Impact : Me->RecentImpacts())
	{
		if (Impact.Serial > State.LastObservedImpactSerial)
		{
			State.LastObservedImpactSerial = Impact.Serial;
			if (Impact.Target.Get() == Bull && Impact.Amount > 0)
			{
				State.bLandedHit = true;
				State.ShotsWithoutHit = 0;
			}
		}
	}

	// Track aim settle time.
	if (Me->bAiming && !State.bWasAiming)
	{
		State.AimStartedAt = Elapsed;
	}
	State.bWasAiming = Me->bAiming;

	// Post-kill phase: walk/spread via real WASD+Shift to reachable visible near-side loot spots,
	// tap real F to claim salvage (retrying with slight alternate approach if needed), and wait for
	// owner-replicated Salvage + cleared wreck right before stepping out of the way.
	if (Bull->IsDead())
	{
		if (State.DeathObservedAt < 0.f)
		{
			State.DeathObservedAt = Elapsed;
			State.ClaimStallAnchor = Me->GetActorLocation();
			State.ClaimStallAnchorAt = Elapsed;
			State.NextClaimTapAt = Elapsed + 0.35f + static_cast<float>(Seat % 5) * 0.04f;
		}

		// Always release combat attack/aim inputs once boss is dead.
		if (State.bHoldingDraw)
		{
			HoldKey(Controller, State, EKeys::LeftMouseButton, false);
			State.bHoldingDraw = false;
		}
		HoldKey(Controller, State, EKeys::RightMouseButton, false);

		const FVector ArenaCenter = Bull->ArenaCenterLocation();
		const FVector MyPos = Me->GetActorLocation();
		const FVector BullPos = Bull->GetActorLocation();
		const FVector CorpseAim = BullPos + FVector(0.f, 0.f, 60.f);
		const float DistToBull = FVector::Dist2D(MyPos, BullPos);
		const UHuntPlayerComponent* Comp = Me->Hunt.Get();

		const bool bHasGain = Comp && (Comp->Salvage > State.InitialSalvage);
		const bool bStillHasRight = Comp && Comp->HasUnclaimedSalvage(Bull);
		const bool bProfileEnabled = Me->Profile && Me->Profile->Enabled();
		const bool bProfileAwardReady = !bProfileEnabled
			|| (!Me->Profile->Busy()
				&& Me->Profile->Playing()
				&& Me->Profile->Progress().Revision >= 2
				&& Me->Profile->Progress().Salvage > State.InitialSalvage
				&& Me->Profile->Progress().XP > 0
				&& Me->Profile->Progress().BowXP > 0
				&& Me->Profile->Progress().Shards > 0);
		if (bHasGain && State.SalvageGainFirstAt < 0.f)
		{
			State.SalvageGainFirstAt = Elapsed;
		}
		const bool bClaimConfirmed = bHasGain
			&& bProfileAwardReady
			&& (!bStillHasRight || (Elapsed - State.SalvageGainFirstAt) >= 0.40f);

		if (bClaimConfirmed)
		{
			if (!State.bClaimed)
			{
				State.bClaimed = true;
				State.ClaimObservedAt = Elapsed;
				EmitAction(
					World,
					Me,
					EBullPilotPhase::ClaimedHold,
					TEXT("claim_ok"),
					*FString::Printf(TEXT("salvage=%d_attempts=%d"), Comp ? Comp->Salvage : 0, State.ClaimAttempts));
				if (CalyxBullSaveCheck::IsEnabled())
				{
					CalyxBullSaveCheck::EmitClientProfileProgress(World, Me, TEXT("post_claim"));
				}
			}
			EnterPhase(World, Me, State, EBullPilotPhase::ClaimedHold, Elapsed);

			// Step back gently to an outer standoff ring for ~1.1s so latecomers have room, then hold still.
			const float HoldElapsed = Elapsed - State.PhaseEnteredAt;
			if (HoldElapsed < 1.15f && DistToBull < 560.f)
			{
				FVector OutDir = (MyPos - BullPos).GetSafeNormal2D();
				if (OutDir.IsNearlyZero())
				{
					const float A = FMath::DegreesToRadians(State.BaseAngleDeg);
					OutDir = FVector(FMath::Cos(A), FMath::Sin(A), 0.f);
				}
				const FVector StandOff = ClampToCombatFloor(BullPos + OutDir * 580.f, ArenaCenter);
				FVector ToStandOff = StandOff - MyPos;
				ToStandOff.Z = 0.f;
				FVector MoveDir = (ToStandOff.Size() > 55.f) ? ToStandOff.GetSafeNormal2D() : FVector::ZeroVector;
				MoveDir += ComputeSeparationVector(World, Me, 120.f) * 0.55f;

				float DummyYaw = 0.f, DummyPitch = 0.f;
				AimAtPoint(Controller, Me, CorpseAim, SafeDt, DummyYaw, DummyPitch);
				HoldKey(Controller, State, EKeys::LeftShift, false);
				SteerWithWASD(Controller, State, MoveDir);
			}
			else
			{
				ReleaseAllKeys(Controller, State);
			}
			return;
		}

		EnterPhase(World, Me, State, EBullPilotPhase::ClaimSalvage, Elapsed);

		// Wait calmly if downed or actively channeling a teammate revive (do not tap F to cancel rescue).
		if (Comp && (Comp->IsDefeated() || Comp->IsRescuing()))
		{
			ReleaseAllKeys(Controller, State);
			return;
		}

		if (!State.bClaimGoalValid || FVector::DistSquared2D(BullPos, State.ClaimGoalBullPos) > 400.f)
		{
			const float TightenCm = FMath::Min(static_cast<float>(State.ClaimAttempts) * 24.f, 72.f);
			State.ClaimGoalPos = ResolveBullClaimGoal(World, Me, Bull, Seat, State.ClaimRetryAngleDeg, TightenCm);
			State.ClaimGoalBullPos = BullPos;
			State.bClaimGoalValid = true;
		}

		FVector ToGoal = State.ClaimGoalPos - MyPos;
		ToGoal.Z = 0.f;
		const float GoalErr = ToGoal.Size();

		// Lightweight rim-stall monitor: if blocked while approaching, slide inward/perpendicular briefly.
		if (GoalErr > 90.f && (Elapsed - State.ClaimStallAnchorAt) >= 0.55f)
		{
			const float MovedCm = FVector::Dist2D(MyPos, State.ClaimStallAnchor);
			if (MovedCm < 25.f && Elapsed >= State.ClaimSlideUntil)
			{
				const FVector ToCenter = (ArenaCenter - MyPos).GetSafeNormal2D();
				const FVector Toward = ToGoal / GoalErr;
				const FVector Perp(-Toward.Y * State.ClaimSlideSign, Toward.X * State.ClaimSlideSign, 0.f);
				State.ClaimSlideDir = (Perp * 0.75f + ToCenter * 0.55f).GetSafeNormal2D();
				State.ClaimSlideUntil = Elapsed + 0.45f;
				State.ClaimSlideSign = -State.ClaimSlideSign;
				State.ClaimRetryAngleDeg = FMath::Clamp(State.ClaimRetryAngleDeg + State.ClaimSlideSign * 26.f, -120.f, 120.f);
				State.bClaimGoalValid = false;
				EmitAction(World, Me, State.Phase, TEXT("claim_detour"), TEXT("stall_slide"));
			}
			State.ClaimStallAnchor = MyPos;
			State.ClaimStallAnchorAt = Elapsed;
		}

		FVector WishMoveDir = FVector::ZeroVector;
		bool bWantSprint = false;
		if (Elapsed < State.ClaimSlideUntil)
		{
			WishMoveDir = State.ClaimSlideDir;
			bWantSprint = true;
		}
		else
		{
			if (GoalErr > 55.f)
			{
				WishMoveDir = ToGoal / GoalErr;
			}
			const float SepWeight = (DistToBull <= 360.f) ? 0.35f : 0.70f;
			WishMoveDir += ComputeSeparationVector(World, Me, 105.f) * SepWeight;
			bWantSprint = (GoalErr > 220.f) && (DistToBull > 420.f);
		}

		float DummyYaw = 0.f, DummyPitch = 0.f;
		AimAtPoint(Controller, Me, CorpseAim, SafeDt, DummyYaw, DummyPitch);

		// Tap real F once inside legal claim radius + LOS (or once client CanSalvage prompt is active).
		const float SinceDeath = Elapsed - State.DeathObservedAt;
		const bool bProfileBusy = Me->Profile && Me->Profile->Enabled() && Me->Profile->Busy();
		const bool bInClaimRangeAndLOS = (Comp && Comp->CanSalvage(Bull))
			|| (DistToBull <= (ABellowBull::LootClaimRadius - 35.f)
				&& FMath::Abs(MyPos.Z - BullPos.Z) <= (ABellowBull::MaxLootClaimDeltaZCm - 20.f)
				&& Bull->HasClaimLineOfSight(Me));
		if (SinceDeath >= 0.35f
			&& bInClaimRangeAndLOS
			&& !bProfileBusy
			&& Me->CanAct()
			&& !Me->IsDodging()
			&& Elapsed >= State.NextClaimTapAt)
		{
			TapKey(Controller, State, EKeys::F);
			++State.ClaimAttempts;
			EmitAction(World, Me, State.Phase, TEXT("tap_F"), TEXT("claim"));
			State.NextClaimTapAt = Elapsed + 0.65f + static_cast<float>(Seat % 4) * 0.04f;

			// If prior F tap(s) did not complete (e.g. packet loss or marginal edge), shift to a fresh visible spot.
			if (State.ClaimAttempts >= 2)
			{
				const float Sign = (State.ClaimAttempts % 2 == 1) ? 1.f : -1.f;
				const int32 Step = FMath::Min(3, State.ClaimAttempts / 2);
				State.ClaimRetryAngleDeg = FMath::Clamp(Sign * 28.f * static_cast<float>(Step), -110.f, 110.f);
				State.bClaimGoalValid = false;
				EmitAction(
					World,
					Me,
					State.Phase,
					TEXT("retry_claim_spot"),
					*FString::Printf(TEXT("attempt_%d_d%.0f"), State.ClaimAttempts, DistToBull));
			}
		}

		HoldKey(Controller, State, EKeys::LeftShift, bWantSprint);
		SteerWithWASD(Controller, State, WishMoveDir);
		return;
	}

	// If downed, wait calmly while teammates finish or revive (zero cheats).
	if (Me->Hunt && Me->Hunt->IsDefeated())
	{
		ReleaseAllKeys(Controller, State);
		return;
	}

	const FVector ArenaCenter = Bull->ArenaCenterLocation();
	const FVector MyPos = Me->GetActorLocation();
	const FVector BullPos = Bull->GetActorLocation();
	const float DistToBull = FVector::Dist2D(MyPos, BullPos);

	// Phase 1: brief staggered start so initial Spear state is sampled cleanly.
	if (State.Phase == EBullPilotPhase::Init)
	{
		float DummyYaw = 0.f, DummyPitch = 0.f;
		AimAtPoint(Controller, Me, Bull->TargetCenter(), SafeDt, DummyYaw, DummyPitch);
		const float StartDelay = 0.20f + static_cast<float>(Seat % 5) * 0.06f;
		if (Elapsed >= StartDelay)
		{
			EnterPhase(World, Me, State, EBullPilotPhase::SwapToBow, Elapsed);
			State.NextSwapRetryAt = Elapsed;
		}
		return;
	}

	// Phase 2: swap to Hunter Bow via real Q key press.
	if (State.Phase == EBullPilotPhase::SwapToBow)
	{
		float DummyYaw = 0.f, DummyPitch = 0.f;
		AimAtPoint(Controller, Me, Bull->TargetCenter(), SafeDt, DummyYaw, DummyPitch);
		if (Me->Weapon == ECalyxWeapon::Bow)
		{
			EnterPhase(World, Me, State, EBullPilotPhase::Engage, Elapsed);
		}
		else if (Elapsed >= State.NextSwapRetryAt)
		{
			TapKey(Controller, State, EKeys::Q);
			EmitAction(World, Me, State.Phase, TEXT("tap_Q"), TEXT("to_bow"));
			State.NextSwapRetryAt = Elapsed + 0.70f;
		}
		return;
	}

	// Ensure we stay on Bow during Engage.
	if (Me->Weapon != ECalyxWeapon::Bow)
	{
		if (State.bHoldingDraw)
		{
			HoldKey(Controller, State, EKeys::LeftMouseButton, false);
			State.bHoldingDraw = false;
		}
		if (Elapsed >= State.NextSwapRetryAt)
		{
			TapKey(Controller, State, EKeys::Q);
			State.NextSwapRetryAt = Elapsed + 0.70f;
		}
	}

	// ---- Real movement & telegraph evasion ----
	bool bEvading = false;
	bool bWantSprint = false;
	FVector WishMoveDir = FVector::ZeroVector;
	const EBellowBullPhase BossPhase = Bull->Phase();
	const bool bCanDodge = !Me->Combat || Me->Combat->CanDodge();

	auto CancelDraw = [&]()
	{
		if (State.bHoldingDraw)
		{
			HoldKey(Controller, State, EKeys::LeftMouseButton, false);
			State.bHoldingDraw = false;
		}
	};

	// Never linger in the safe arrival alcove (ServerHit rejects attacks from the alcove).
	if (BellowBullRules::IsInArrivalAlcove(MyPos, ArenaCenter))
	{
		CancelDraw();
		WishMoveDir = FVector(1.f, 0.f, 0.f);
		bWantSprint = true;
		bEvading = true;
	}
	// Red Line (Brace / Rush): sidestep perpendicular out of the 180 cm corridor.
	else if (BossPhase == EBellowBullPhase::Brace || BossPhase == EBellowBullPhase::Rush)
	{
		const FVector Origin = Bull->CastOrigin();
		const FVector Dir = Bull->CastDir();
		const FVector Right(-Dir.Y, Dir.X, 0.0);
		const FVector Delta = MyPos - Origin;
		const double Along = FVector::DotProduct(Dir, Delta);
		const double Lat = FVector::DotProduct(Right, Delta);
		const float SafeLat = Bull->CastRadius() + 170.f;
		if (Along >= -180.0 && Along <= static_cast<double>(Bull->CastLength()) + 220.0
			&& FMath::Abs(Lat) < static_cast<double>(SafeLat))
		{
			CancelDraw();
			const double Sign = (Lat >= 0.0) ? 1.0 : -1.0;
			WishMoveDir = (Right * Sign).GetSafeNormal2D();
			bWantSprint = true;
			bEvading = true;
			if (bCanDodge && (BossPhase == EBellowBullPhase::Rush || Bull->CastTimeRemainingSec() <= 0.35f)
				&& (Elapsed - State.LastDodgeAt) > 1.25f)
			{
				TapKey(Controller, State, EKeys::SpaceBar);
				State.LastDodgeAt = Elapsed;
				EmitAction(World, Me, State.Phase, TEXT("tap_Space"), TEXT("rush_evade"));
			}
		}
	}
	// Red Circle (Heave / Smash): step or dodge outside 480 cm smash radius.
	else if (BossPhase == EBellowBullPhase::Heave || (BossPhase == EBellowBullPhase::Smash && Bull->Smash01() < 0.32f))
	{
		const FVector Center = Bull->CastOrigin();
		const float SafeR = Bull->CastRadius() + 130.f;
		if (FVector::Dist2D(MyPos, Center) < SafeR)
		{
			CancelDraw();
			FVector Away = (MyPos - Center).GetSafeNormal2D();
			if (Away.IsNearlyZero())
			{
				Away = FVector(1.f, 0.f, 0.f);
			}
			WishMoveDir = Away;
			bWantSprint = true;
			bEvading = true;
			if (bCanDodge && Bull->CastTimeRemainingSec() <= 0.32f && (Elapsed - State.LastDodgeAt) > 1.25f)
			{
				TapKey(Controller, State, EKeys::SpaceBar);
				State.LastDodgeAt = Elapsed;
				EmitAction(World, Me, State.Phase, TEXT("tap_Space"), TEXT("smash_evade"));
			}
		}
	}
	// Red Cone (Vent): evade active sweep jet if within cone length and not on safe flank.
	else if (BossPhase == EBellowBullPhase::Vent && Bull->IsVentJetActive())
	{
		const FVector Origin = Bull->CastOrigin();
		const FVector Dir = Bull->CastDir();
		if (FVector::Dist2D(MyPos, Origin) <= Bull->CastLength() + 70.f)
		{
			const float MyYaw = LocalBearingDeg(MyPos, Origin, Dir);
			const float JetYaw = Bull->CurrentSweepYawDeg();
			const bool bOnSafeSide =
				(Bull->SafeSide() == EBellowBullSafeSide::Left && MyYaw < -8.f)
				|| (Bull->SafeSide() == EBellowBullSafeSide::Right && MyYaw > 8.f);
			if (!bOnSafeSide && FMath::Abs(MyYaw - JetYaw) <= 22.f)
			{
				CancelDraw();
				const FVector Right(-Dir.Y, Dir.X, 0.0);
				WishMoveDir = (-Right * 0.8f - Dir * 0.6f).GetSafeNormal2D();
				bWantSprint = true;
				bEvading = true;
				if (bCanDodge && (Elapsed - State.LastDodgeAt) > 1.25f)
				{
					TapKey(Controller, State, EKeys::SpaceBar);
					State.LastDodgeAt = Elapsed;
					EmitAction(World, Me, State.Phase, TEXT("tap_Space"), TEXT("vent_evade"));
				}
			}
		}
	}

	// Standard distributed orbit / Gold Pressure Ring soak positioning.
	if (!bEvading)
	{
		FVector DesiredSlot;
		if (BossPhase == EBellowBullPhase::Pressure && FVector::Dist2D(MyPos, Bull->CastOrigin()) <= 950.f)
		{
			// Nearby seats step into the Gold Pressure Ring to contain collapse while still firing.
			const float SpreadAngle = FMath::DegreesToRadians(State.BaseAngleDeg);
			DesiredSlot = ClampToCombatFloor(
				Bull->CastOrigin() + FVector(FMath::Cos(SpreadAngle), FMath::Sin(SpreadAngle), 0.f) * 190.f,
				ArenaCenter);
		}
		else
		{
			const float AngleRad = FMath::DegreesToRadians(State.BaseAngleDeg);
			const FVector RawSlot = BullPos + FVector(FMath::Cos(AngleRad), FMath::Sin(AngleRad), 0.f) * State.RingRadiusCm;
			DesiredSlot = ClampToCombatFloor(RawSlot, ArenaCenter);
		}

		FVector ToSlot = DesiredSlot - MyPos;
		ToSlot.Z = 0.f;
		const float SlotErr = ToSlot.Size();
		if (SlotErr > 120.f)
		{
			WishMoveDir = ToSlot / SlotErr;
		}
		WishMoveDir += ComputeSeparationVector(World, Me, 180.f) * 1.15f;

		// Keep clear of the boss body if it rushes close.
		if (DistToBull < 420.f)
		{
			const FVector Away = (MyPos - BullPos).GetSafeNormal2D();
			WishMoveDir = (WishMoveDir + Away * 1.6f).GetSafeNormal2D();
		}

		// Don't sprint while securing our opening tag; sprint only for large reposition moves.
		bWantSprint = State.bLandedHit && SlotErr > 480.f && !State.bHoldingDraw;
	}

	// ---- Real camera aiming & bow ability/draw loop ----
	const FVector AimTarget = SelectAimTarget(Me, Bull, State);
	float YawErr = 999.f, PitchErr = 999.f;
	AimAtPoint(Controller, Me, AimTarget, SafeDt, YawErr, PitchErr);

	const bool bWantAim = !bEvading && !bWantSprint && Me->Weapon == ECalyxWeapon::Bow && DistToBull < 5200.f;
	HoldKey(Controller, State, EKeys::RightMouseButton, bWantAim);

	if (bWantAim && Me->Weapon == ECalyxWeapon::Bow)
	{
		if (State.bHoldingDraw)
		{
			const float DrawElapsed = Elapsed - State.DrawStartedAt;
			const bool bDrawReady = (DrawElapsed >= 0.25f && Me->Combat && Me->Combat->Draw01() >= 0.72f)
				|| (DrawElapsed >= 0.72f);
			if (bDrawReady)
			{
				HoldKey(Controller, State, EKeys::LeftMouseButton, false);
				State.bHoldingDraw = false;
				State.LastActionAt = Elapsed;
				++State.ShotsWithoutHit;
				EmitAction(World, Me, State.Phase, TEXT("bow_shot"), State.bLandedHit ? TEXT("part_or_body") : TEXT("tag"));
			}
		}
		else
		{
			const bool bCombatReady = !Me->IsDodging()
				&& (!Me->Combat || (!Me->Combat->IsSwapping() && Me->Combat->Action() == ECalAction::None && !Me->Combat->IsDrawing()));
			const bool bAimSettled = Me->bAiming && (Elapsed - State.AimStartedAt >= 0.14f);
			const bool bAligned = YawErr < 6.5f && PitchErr < 6.5f;

			if (bCombatReady && bAimSettled && bAligned && (Elapsed - State.LastActionAt) >= 0.36f)
			{
				// Rotate real Bow skills (2=Frost Exposed, 3=Tearblast Valve, 4=Volley, 1=Fire) via 1-4 keys.
				const ECalAction PreferredSkills[4] = {
					ECalAction::Frost,
					ECalAction::Tear,
					ECalAction::Volley,
					ECalAction::Fire,
				};
				const FKey SkillKeys[4] = {
					EKeys::Two,
					EKeys::Three,
					EKeys::Four,
					EKeys::One,
				};
				const int32 SkillSlots[4] = { 1, 2, 3, 0 }; // 0=Fire, 1=Frost, 2=Tear, 3=Volley

				// Offset starting slot by seat so the 20 players stagger Frost/Tear/Volley/Fire smoothly,
				// skipping skills locked behind higher weapon mastery (e.g. Volley on fresh Lv 1 profiles).
				bool bCastSkill = false;
				if (Me->Combat)
				{
					const int32 StartIdx = Seat % 4;
					for (int32 K = 0; K < 4; ++K)
					{
						const int32 Idx = (StartIdx + K) % 4;
						if (Me->Profile && !Me->Profile->AllowsSkill(true, SkillSlots[Idx]))
						{
							continue;
						}
						if (Me->Combat->CooldownLeft(PreferredSkills[Idx]) <= 0.f)
						{
							TapKey(Controller, State, SkillKeys[Idx]);
							State.LastActionAt = Elapsed;
							++State.ShotsWithoutHit;
							EmitAction(World, Me, State.Phase, TEXT("bow_skill"), CalyxWeapons::Get(PreferredSkills[Idx]).Name);
							bCastSkill = true;
							break;
						}
					}
				}

				// Otherwise draw and loose a full-draw zoomed arrow via real LMB hold -> release.
				if (!bCastSkill)
				{
					HoldKey(Controller, State, EKeys::LeftMouseButton, true);
					State.bHoldingDraw = true;
					State.DrawStartedAt = Elapsed;
				}
			}
		}
	}
	else if (State.bHoldingDraw)
	{
		HoldKey(Controller, State, EKeys::LeftMouseButton, false);
		State.bHoldingDraw = false;
	}

	HoldKey(Controller, State, EKeys::LeftShift, bWantSprint);
	SteerWithWASD(Controller, State, WishMoveDir);
}
} // namespace HuntBullPilot

#endif // WITH_EDITOR
