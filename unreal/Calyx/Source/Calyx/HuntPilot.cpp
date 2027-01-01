#include "HuntPilot.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxWeaponData.h"
#include "Calyx.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
#include "ReachTraversal.h"
#include "ScrapHound.h"

#include "Algo/Reverse.h"
#include "Animation/AnimInstance.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "GameFramework/PlayerInput.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "RenderCore.h"

namespace
{
constexpr float SampleIntervalSec = 0.10f;
constexpr float MinEdgeSampleGapSec = 0.02f;

// Bounded ClaimDrop detour planner constants (only evaluated for blocked pilots during ClaimDrop).
constexpr float DetourCellSizeCm = 95.f;
constexpr float DetourGridMarginCm = 850.f;
constexpr int32 DetourMaxGridDim = 36;
constexpr int32 DetourMaxExpansions = 450;
constexpr float DetourPathCheckIntervalSec = 0.25f;
constexpr float DetourReplanCooldownSec = 0.90f;
constexpr float DetourSlideDurationSec = 0.55f;
constexpr float DetourStallWindowSec = 0.45f;
constexpr float DetourStallMinMoveCm = 30.f;
constexpr float DetourNoProgressTimeoutSec = 0.75f;

const FVector HoundJawLocalOffset(112.f, 0.f, 90.f);
const FVector HoundTorsoLocalOffset(0.f, 0.f, 95.f);

enum class EHuntPhase : uint8
{
	Init,
	SwapToBow,
	BowJaw,
	SwapToSpear,
	SpearFinish,
	BowFinish,
	ClaimDrop,
	HoldClaimed,
	ToggleOff,
	HoldUnequipped,
	ToggleOn,
	HoldReequipped,
	Done
};

const TCHAR* PhaseName(EHuntPhase Phase)
{
	switch (Phase)
	{
	case EHuntPhase::Init: return TEXT("init");
	case EHuntPhase::SwapToBow: return TEXT("swap_bow");
	case EHuntPhase::BowJaw: return TEXT("bow_jaw");
	case EHuntPhase::SwapToSpear: return TEXT("swap_spear");
	case EHuntPhase::SpearFinish: return TEXT("spear_finish");
	case EHuntPhase::BowFinish: return TEXT("bow_finish");
	case EHuntPhase::ClaimDrop: return TEXT("claim");
	case EHuntPhase::HoldClaimed: return TEXT("hold_claimed");
	case EHuntPhase::ToggleOff: return TEXT("toggle_off");
	case EHuntPhase::HoldUnequipped: return TEXT("hold_unequipped");
	case EHuntPhase::ToggleOn: return TEXT("toggle_on");
	case EHuntPhase::HoldReequipped: return TEXT("hold_reequipped");
	case EHuntPhase::Done: return TEXT("done");
	default: return TEXT("unknown");
	}
}

struct FHuntPilotState
{
	EHuntPhase Phase = EHuntPhase::Init;
	float PhaseEnteredAt = 0.f;
	float LastElapsed = -1000.f;

	// Input bookkeeping (normal controller input injection only)
	TMap<FKey, bool> HeldKeys;
	TArray<FKey> PendingRelease;

	// Deterministic slot & role assignment
	bool bSlotInitialized = false;
	float BaseSlotAngleDeg = 0.f;
	float FlankNudgeDeg = 0.f;
	int32 TotalPlayers = 1;
	bool bSpearFinisher = true;
	int32 FinisherIndex = 0;
	int32 FinisherCount = 1;

	// Action pacing & retries
	float NextSwapRetryAt = 0.f;
	float LastShotAt = -10.f;
	float DrawStartedAt = -10.f; // below zero while the string is at rest
	float AimStartedAt = -10.f;
	bool bWasAiming = false;
	int32 BowShotsWithoutJawDelta = 0;
	int32 LastJawHpSeen = -1;
	int32 SpearSwingsWithoutHpDelta = 0;
	int32 LastHoundHpSeen = -1;
	int32 LastSelfHpSeen = -1;
	float LastDodgeAt = -10.f;
	float StrafeEscapeUntil = -10.f;
	float StrafeEscapeSign = 1.f;

	// Contribution tracking (from replicated client strike receipts)
	bool bLandedHit = false;
	uint32 LastObservedImpactSerial = 0;

	// Post-death claim & mantle toggle retries
	float DeathObservedAt = -1.f;
	float NextInteractRetryAt = 0.f;
	int32 ClaimAttempts = 0;
	int32 ToggleOffAttempts = 0;
	int32 ToggleOnAttempts = 0;
	bool bLoggedDone = false;

	// ClaimDrop bounded wall-detour state (active only during ClaimDrop)
	bool bClaimGoalResolved = false;
	FVector ClaimGoalPos = FVector::ZeroVector;
	FVector ClaimGoalHoundPos = FVector::ZeroVector;
	float ClaimGoalRadius = -1.f;
	TArray<FVector> DetourWaypoints;
	int32 DetourIndex = 0;
	bool bDetourActive = false;
	bool bDetourSlideFallback = false;
	FVector DetourSlideDir = FVector::ZeroVector;
	float DetourSlideUntil = -10.f;
	float DetourSlideSign = 1.f;
	float NextPathCheckAt = -10.f;
	float NextReplanAt = -10.f;
	int32 DetourPlanCount = 0;
	int32 DetourReplanCount = 0;

	// Progress / wall-stall monitor for ClaimDrop
	FVector ProgressAnchorPos = FVector::ZeroVector;
	float ProgressAnchorTime = -10.f;
	float BestDistToTarget = FLT_MAX;
	float LastProgressTime = -10.f;

	// ~10 Hz telemetry + edge-triggered state snapshots
	float NextSampleAt = 0.f;
	float LastSampleAt = -10.f;
	int32 SampledHoundHp = INDEX_NONE;
	int32 SampledJawHp = INDEX_NONE;
	int32 SampledHoundDead = INDEX_NONE;
	int32 SampledWeapon = INDEX_NONE;
	int32 SampledMantle = INDEX_NONE;
	int32 SampledEquipped = INDEX_NONE;
	FString SampledHoundPhase;
};

TMap<TWeakObjectPtr<ACalyxController>, FHuntPilotState> GStates;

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

AScrapHound* FindScrapHound(const UWorld* World)
{
	if (!World) return nullptr;
	// The one at the hunting ground. With -CalyxPopulation there are others, and everybody has to hunt the same one.
	AScrapHound* Found = nullptr;
	double Nearest = FMath::Square(6000.0);
	for (TActorIterator<AScrapHound> It(World); It; ++It)
	{
		const double Away = IsValid(*It) ? FVector::DistSquared2D(It->GetActorLocation(), FVector(300, 0, 0)) : Nearest;
		if (Away >= Nearest) continue;
		Nearest = Away;
		Found = *It;
	}
	return Found;
}

int32 CountPlayersInWorld(const UWorld* World)
{
	int32 Count = 0;
	if (World)
	{
		for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
		{
			if (IsValid(*It)) ++Count;
		}
	}
	int32 CliPlayers = 0;
	FParse::Value(FCommandLine::Get(), TEXT("HuntPlayers="), CliPlayers);
	return FMath::Clamp(FMath::Max(Count, CliPlayers), 1, 20);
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

void HoldKey(ACalyxController* Controller, FHuntPilotState& State, const FKey& Key, bool bDown)
{
	bool& bWasDown = State.HeldKeys.FindOrAdd(Key, false);
	if (bWasDown == bDown) return;
	bWasDown = bDown;
	InjectKey(Controller, Key, bDown);
}

void TapKey(ACalyxController* Controller, FHuntPilotState& State, const FKey& Key)
{
	HoldKey(Controller, State, Key, true);
	State.PendingRelease.AddUnique(Key);
}

/** This hunter's own place around the machine for the spear. Everybody arrives from the west, so two hunters go north and south and never cross. */
FVector MeleeSlotAround(const FHuntPilotState& State, const FVector& HoundPos, float Radius)
{
	const float First = State.FinisherCount == 2 ? 90.f : 15.f;
	const float Deg = State.FinisherCount > 1 ? State.FinisherIndex * (360.f / State.FinisherCount) + First : State.BaseSlotAngleDeg;
	const float Rad = FMath::DegreesToRadians(Deg);
	return HoundPos + FVector(FMath::Cos(Rad), FMath::Sin(Rad), 0.f) * Radius;
}

/** One fully drawn arrow, as a person looses it: hold until the string is back and the aim is true. True on the frame it is let go. */
bool DrawBow(ACalyxController* Controller, FHuntPilotState& State, const ACalyxCharacter* Me, bool bReady, bool bOnTarget, float Elapsed)
{
	if (State.DrawStartedAt < 0.f)
	{
		if (!bReady || !bOnTarget) return false;
		HoldKey(Controller, State, EKeys::LeftMouseButton, true);
		State.DrawStartedAt = Elapsed;
		return false;
	}
	const float Held = Elapsed - State.DrawStartedAt;
	const bool bFull = Me->Combat && Me->Combat->Draw01() >= 0.95f && bOnTarget;
	const bool bLowered = Held > 0.5f && Me->Combat && !Me->Combat->IsDrawing(); // by a dodge or a heavy hit
	if (!bFull && !bLowered && Held < 2.5f) return false;
	HoldKey(Controller, State, EKeys::LeftMouseButton, false);
	State.DrawStartedAt = -10.f;
	return !bLowered;
}

void ReleasePendingTaps(ACalyxController* Controller, FHuntPilotState& State)
{
	for (const FKey& Key : State.PendingRelease)
	{
		HoldKey(Controller, State, Key, false);
	}
	State.PendingRelease.Reset();
}

void ReleaseAllKeys(ACalyxController* Controller, FHuntPilotState& State)
{
	TArray<FKey> KeysToRelease;
	for (const TPair<FKey, bool>& Pair : State.HeldKeys)
	{
		if (Pair.Value) KeysToRelease.Add(Pair.Key);
	}
	for (const FKey& Key : KeysToRelease)
	{
		HoldKey(Controller, State, Key, false);
	}
	State.PendingRelease.Reset();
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

void AimAtPoint(ACalyxController* Controller, const ACalyxCharacter* Me, const FVector& TargetWorld, bool bSpear, float Dt, float& OutAbsYawErr, float& OutAbsPitchErr)
{
	const FRotator View = Controller->GetControlRotation();
	const FRotationMatrix ViewM(View);
	// Match ACalyxCharacter::ServerResolveAttack ray origins (chest for spear sweep, shoulder crosshair ray for bow).
	const FVector RayOrigin = bSpear
		? (Me->GetActorLocation() + FVector(0.f, 0.f, 48.f))
		: (Me->GetActorLocation() + FVector(0.f, 0.f, 55.f) + ViewM.GetUnitAxis(EAxis::Y) * 48.f + ViewM.GetUnitAxis(EAxis::Z) * 22.f);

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
	const float Gain = FMath::Clamp(Dt * 10.f, 0.12f, 0.45f);
	const float MaxStepDeg = 28.f;
	const float StepYaw = FMath::Clamp(DYaw * Gain, -MaxStepDeg, MaxStepDeg);
	const float StepPitch = FMath::Clamp(DPitch * Gain, -MaxStepDeg, MaxStepDeg);

	const float RawX = StepYaw / (SensX * 2.5f * AimScale);
	const float RawY = StepPitch / (SensY * 2.5f * AimScale);
	InjectMouse(Controller, RawX, RawY, Dt);
}

void SteerWithWASD(ACalyxController* Controller, FHuntPilotState& State, const FVector& DesiredMoveDir2D)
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

FVector ComputeSeparationVector(const UWorld* World, const ACalyxCharacter* Me, float MinSepCm)
{
	FVector Push = FVector::ZeroVector;
	if (!World || !Me) return Push;
	const FVector MyPos = Me->GetActorLocation();
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		const ACalyxCharacter* Other = *It;
		if (!IsValid(Other) || Other == Me) continue;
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

// ---------------------------------------------------------------- ClaimDrop geometry-only detour helpers

struct FDetourProbeSpec
{
	float DirectSweepRadius = 37.f;
	float SmoothSweepRadius = 41.f;
	float CellProbeRadius = 44.f;
	float HalfHeight = 52.f;
	float CenterAboveGround = 105.f;
	float GroundZOffset = 0.f;
};

struct FDetourPlanResult
{
	bool bFound = false;
	int32 Expansions = 0;
	int32 Probes = 0;
	TArray<FVector> Waypoints;
};

FCollisionObjectQueryParams MakeGeometryObjectParams()
{
	// Filter static/dynamic world geometry only so 20 overlapping ECC_Pawn characters never look like walls.
	FCollisionObjectQueryParams ObjParams;
	ObjParams.AddObjectTypesToQuery(ECC_WorldStatic);
	ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
	return ObjParams;
}

FCollisionQueryParams MakeGeometryQueryParams(const ACalyxCharacter* Me, const AScrapHound* Hound)
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(HuntPilotDetour), false);
	if (Me) Params.AddIgnoredActor(Me);
	if (Hound) Params.AddIgnoredActor(Hound);
	return Params;
}

FDetourProbeSpec MakeProbeSpec(const ACalyxCharacter* Me)
{
	FDetourProbeSpec Spec;
	float CapsuleRadius = 38.f;
	float CapsuleHalfHeight = 92.f;
	float MaxStepHeight = 45.f;
	if (Me)
	{
		if (const UCapsuleComponent* Cap = Me->GetCapsuleComponent())
		{
			CapsuleRadius = Cap->GetScaledCapsuleRadius();
			CapsuleHalfHeight = Cap->GetScaledCapsuleHalfHeight();
		}
		if (const UCharacterMovementComponent* Move = Me->GetCharacterMovement())
		{
			MaxStepHeight = Move->MaxStepHeight;
			if (Move->IsMovingOnGround())
			{
				const FVector P = Me->GetActorLocation();
				const float FootZ = P.Z - CapsuleHalfHeight;
				const float ExpectedZ = ReachTraversal::SurfaceZ(FVector2D(P.X, P.Y));
				const float DeltaZ = FootZ - ExpectedZ;
				Spec.GroundZOffset = (FMath::Abs(DeltaZ) > 25.f) ? DeltaZ : 0.f;
			}
		}
	}
	Spec.DirectSweepRadius = FMath::Max(26.f, CapsuleRadius - 1.f);
	Spec.SmoothSweepRadius = CapsuleRadius + 3.f;
	Spec.CellProbeRadius = CapsuleRadius + 6.f;
	const float StepClearance = MaxStepHeight + 8.f;
	Spec.HalfHeight = FMath::Max(Spec.CellProbeRadius + 4.f, 52.f);
	Spec.CenterAboveGround = StepClearance + Spec.HalfHeight;
	return Spec;
}

FVector ProbePointAt(const FVector2D& XY, const FDetourProbeSpec& Spec)
{
	const float GroundZ = ReachTraversal::SurfaceZ(XY) + Spec.GroundZOffset;
	return FVector(XY.X, XY.Y, GroundZ + Spec.CenterAboveGround);
}

bool IsPointFreeOfGeometry(
	const UWorld* World,
	const FVector2D& XY,
	float Radius,
	const FDetourProbeSpec& Spec,
	const FCollisionObjectQueryParams& ObjParams,
	const FCollisionQueryParams& QueryParams)
{
	const FVector Center = ProbePointAt(XY, Spec);
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, Spec.HalfHeight);
	return !World->OverlapAnyTestByObjectType(Center, FQuat::Identity, ObjParams, Shape, QueryParams);
}

bool IsSegmentClearOfGeometry(
	const UWorld* World,
	const FVector2D& FromXY,
	const FVector2D& ToXY,
	float Radius,
	const FDetourProbeSpec& Spec,
	const FCollisionObjectQueryParams& ObjParams,
	const FCollisionQueryParams& QueryParams,
	FHitResult* OutHit = nullptr)
{
	if (FVector2D::DistSquared(FromXY, ToXY) < 4.f)
	{
		return true;
	}
	const FVector Start = ProbePointAt(FromXY, Spec);
	const FVector End = ProbePointAt(ToXY, Spec);
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, Spec.HalfHeight);
	FHitResult LocalHit;
	FHitResult& HitRef = OutHit ? *OutHit : LocalHit;
	return !World->SweepSingleByObjectType(HitRef, Start, End, FQuat::Identity, ObjParams, Shape, QueryParams);
}

void ResetClaimDetour(FHuntPilotState& State, int32 Seat, float Elapsed)
{
	State.bClaimGoalResolved = false;
	State.ClaimGoalPos = FVector::ZeroVector;
	State.ClaimGoalHoundPos = FVector::ZeroVector;
	State.ClaimGoalRadius = -1.f;
	State.DetourWaypoints.Reset();
	State.DetourIndex = 0;
	State.bDetourActive = false;
	State.bDetourSlideFallback = false;
	State.DetourSlideDir = FVector::ZeroVector;
	State.DetourSlideUntil = -10.f;
	State.DetourSlideSign = (Seat % 2 == 0) ? 1.f : -1.f;
	State.NextPathCheckAt = Elapsed;
	State.NextReplanAt = Elapsed;
	State.DetourPlanCount = 0;
	State.DetourReplanCount = 0;
	State.ProgressAnchorPos = FVector::ZeroVector;
	State.ProgressAnchorTime = -10.f;
	State.BestDistToTarget = FLT_MAX;
	State.LastProgressTime = Elapsed;
}

void ResetClaimProgress(FHuntPilotState& State, const FVector& MyPos, float DistToTarget, float Elapsed)
{
	State.ProgressAnchorPos = MyPos;
	State.ProgressAnchorTime = Elapsed;
	State.BestDistToTarget = DistToTarget;
	State.LastProgressTime = Elapsed;
}

FVector ResolveValidClaimGoal(
	const UWorld* World,
	const FVector& HoundPos,
	float DefaultAngleDeg,
	float ClaimRadius,
	const FDetourProbeSpec& Spec,
	const FCollisionObjectQueryParams& ObjParams,
	const FCollisionQueryParams& QueryParams,
	bool& bOutShifted)
{
	bOutShifted = false;
	const FVector2D HoundXY(HoundPos.X, HoundPos.Y);
	const float LegalMaxR = FMath::Max(115.f, AScrapHound::LootClaimRadius - 60.f);
	const float SafeR = FMath::Min(ClaimRadius, LegalMaxR);

	auto MakeCandidate = [&](float AngleDeg, float Radius) -> FVector
	{
		const float Rad = FMath::DegreesToRadians(AngleDeg);
		const FVector2D XY(HoundXY.X + FMath::Cos(Rad) * Radius, HoundXY.Y + FMath::Sin(Rad) * Radius);
		return FVector(XY.X, XY.Y, ReachTraversal::SurfaceZ(XY) + Spec.GroundZOffset);
	};

	auto IsCandidateValid = [&](const FVector& Pt) -> bool
	{
		const FVector2D XY(Pt.X, Pt.Y);
		return IsPointFreeOfGeometry(World, XY, Spec.CellProbeRadius, Spec, ObjParams, QueryParams)
			&& IsSegmentClearOfGeometry(World, HoundXY, XY, Spec.DirectSweepRadius, Spec, ObjParams, QueryParams);
	};

	const FVector DefaultGoal = MakeCandidate(DefaultAngleDeg, SafeR);
	if (IsCandidateValid(DefaultGoal))
	{
		return DefaultGoal;
	}

	bOutShifted = true;
	static const float AngleOffsets[] = { 45.f, -45.f, 90.f, -90.f, 135.f, -135.f, 180.f };
	for (float Offset : AngleOffsets)
	{
		const FVector Cand = MakeCandidate(DefaultAngleDeg + Offset, SafeR);
		if (IsCandidateValid(Cand)) return Cand;
	}

	const float TightR = FMath::Min(120.f, SafeR);
	if (TightR + 10.f < SafeR)
	{
		static const float TightOffsets[] = { 0.f, 45.f, -45.f, 90.f, -90.f, 135.f, -135.f, 180.f };
		for (float Offset : TightOffsets)
		{
			const FVector Cand = MakeCandidate(DefaultAngleDeg + Offset, TightR);
			if (IsCandidateValid(Cand)) return Cand;
		}
	}

	return FVector(HoundXY.X, HoundXY.Y, ReachTraversal::SurfaceZ(HoundXY) + Spec.GroundZOffset);
}

FDetourPlanResult PlanClaimDetour(
	const UWorld* World,
	const FVector& StartPos,
	const FVector& GoalPos,
	const FVector& HoundPos,
	const FDetourProbeSpec& Spec,
	const FCollisionObjectQueryParams& ObjParams,
	const FCollisionQueryParams& QueryParams)
{
	FDetourPlanResult Result;
	const FVector2D StartXY(StartPos.X, StartPos.Y);
	const FVector2D GoalXY(GoalPos.X, GoalPos.Y);
	const FVector2D HoundXY(HoundPos.X, HoundPos.Y);

	const double MinX = FMath::Min(StartXY.X, GoalXY.X) - DetourGridMarginCm;
	const double MaxX = FMath::Max(StartXY.X, GoalXY.X) + DetourGridMarginCm;
	const double MinY = FMath::Min(StartXY.Y, GoalXY.Y) - DetourGridMarginCm;
	const double MaxY = FMath::Max(StartXY.Y, GoalXY.Y) + DetourGridMarginCm;

	float CellSize = DetourCellSizeCm;
	const double MaxSpan = FMath::Max(MaxX - MinX, MaxY - MinY);
	if (MaxSpan > double(DetourMaxGridDim - 2) * double(CellSize))
	{
		CellSize = FMath::Clamp(float(MaxSpan / double(DetourMaxGridDim - 2)), DetourCellSizeCm, 145.f);
	}

	// Anchor grid so StartXY sits on the exact center of (StartX, StartY).
	const int32 StartX = FMath::Clamp<int32>(FMath::RoundToInt((StartXY.X - MinX) / CellSize), 1, DetourMaxGridDim - 2);
	const int32 StartY = FMath::Clamp<int32>(FMath::RoundToInt((StartXY.Y - MinY) / CellSize), 1, DetourMaxGridDim - 2);
	const double OriginX = StartXY.X - double(StartX) * double(CellSize);
	const double OriginY = StartXY.Y - double(StartY) * double(CellSize);

	const int32 GridW = FMath::Clamp<int32>(FMath::CeilToInt((MaxX - OriginX) / CellSize) + 1, StartX + 2, DetourMaxGridDim);
	const int32 GridH = FMath::Clamp<int32>(FMath::CeilToInt((MaxY - OriginY) / CellSize) + 1, StartY + 2, DetourMaxGridDim);
	int32 GoalX = FMath::Clamp<int32>(FMath::RoundToInt((GoalXY.X - OriginX) / CellSize), 0, GridW - 1);
	int32 GoalY = FMath::Clamp<int32>(FMath::RoundToInt((GoalXY.Y - OriginY) / CellSize), 0, GridH - 1);

	const int32 NumCells = GridW * GridH;
	auto CellIdx = [GridW](int32 X, int32 Y) -> int32 { return Y * GridW + X; };
	auto CellXY = [OriginX, OriginY, CellSize](int32 X, int32 Y) -> FVector2D
	{
		return FVector2D(OriginX + double(X) * double(CellSize), OriginY + double(Y) * double(CellSize));
	};

	// Lazy cell state: 0 = unprobed, 1 = free, -1 = blocked.
	TArray<int8> CellState;
	CellState.Init(0, NumCells);
	const double MaxWalkableRSq = FMath::Square(double(ReachTraversal::Rim - 80.f));

	auto IsCellFree = [&](int32 X, int32 Y) -> bool
	{
		if (X < 0 || Y < 0 || X >= GridW || Y >= GridH) return false;
		if (X == StartX && Y == StartY) return true;
		const int32 Idx = CellIdx(X, Y);
		int8& St = CellState[Idx];
		if (St == 0)
		{
			const FVector2D XY = CellXY(X, Y);
			if (XY.SizeSquared() > MaxWalkableRSq)
			{
				St = -1;
			}
			else
			{
				++Result.Probes;
				St = IsPointFreeOfGeometry(World, XY, Spec.CellProbeRadius, Spec, ObjParams, QueryParams) ? 1 : -1;
			}
		}
		return St > 0;
	};

	// If snapped GoalCell clips an obstacle, nudge to the nearest free neighbor inside legal claim radius.
	if (!IsCellFree(GoalX, GoalY))
	{
		int32 BestGX = GoalX, BestGY = GoalY;
		double BestDistSq = MAX_dbl;
		const double LegalClaimSq = FMath::Square(double(AScrapHound::LootClaimRadius - 50.f));
		for (int32 Dy = -1; Dy <= 1; ++Dy)
		{
			for (int32 Dx = -1; Dx <= 1; ++Dx)
			{
				if (Dx == 0 && Dy == 0) continue;
				const int32 CX = GoalX + Dx, CY = GoalY + Dy;
				if (!IsCellFree(CX, CY)) continue;
				const FVector2D CPos = CellXY(CX, CY);
				if (FVector2D::DistSquared(CPos, HoundXY) > LegalClaimSq) continue;
				const double DSq = FVector2D::DistSquared(CPos, GoalXY);
				if (DSq < BestDistSq)
				{
					BestDistSq = DSq;
					BestGX = CX;
					BestGY = CY;
				}
			}
		}
		GoalX = BestGX;
		GoalY = BestGY;
		if (!IsCellFree(GoalX, GoalY))
		{
			return Result;
		}
	}

	struct FAStarNode
	{
		float F = 0.f;
		float G = 0.f;
		int32 Idx = 0;
		bool operator<(const FAStarNode& Other) const
		{
			if (FMath::Abs(F - Other.F) > 1e-4f) return F < Other.F;
			if (FMath::Abs(G - Other.G) > 1e-4f) return G > Other.G;
			return Idx < Other.Idx;
		}
	};

	TArray<float> GScore;
	GScore.Init(FLT_MAX, NumCells);
	TArray<int32> Parent;
	Parent.Init(INDEX_NONE, NumCells);
	TArray<uint8> Closed;
	Closed.Init(0, NumCells);
	TArray<FAStarNode> Open;
	Open.Reserve(128);

	const int32 StartIdx = CellIdx(StartX, StartY);
	const int32 GoalIdx = CellIdx(GoalX, GoalY);
	GScore[StartIdx] = 0.f;
	Open.HeapPush(FAStarNode{ FMath::Sqrt(float(FMath::Square(GoalX - StartX) + FMath::Square(GoalY - StartY))), 0.f, StartIdx });

	static const int32 DX[8] = { 1, -1, 0, 0, 1, -1, 1, -1 };
	static const int32 DY[8] = { 0, 0, 1, -1, 1, 1, -1, -1 };
	static const float StepCost[8] = { 1.f, 1.f, 1.f, 1.f, 1.41421356f, 1.41421356f, 1.41421356f, 1.41421356f };

	int32 FoundIdx = INDEX_NONE;
	while (Open.Num() > 0 && Result.Expansions < DetourMaxExpansions)
	{
		FAStarNode Cur;
		Open.HeapPop(Cur, EAllowShrinking::No);
		if (Closed[Cur.Idx]) continue;
		Closed[Cur.Idx] = 1;
		++Result.Expansions;

		if (Cur.Idx == GoalIdx)
		{
			FoundIdx = Cur.Idx;
			break;
		}

		const int32 CX = Cur.Idx % GridW;
		const int32 CY = Cur.Idx / GridW;

		for (int32 Dir = 0; Dir < 8; ++Dir)
		{
			const int32 NX = CX + DX[Dir];
			const int32 NY = CY + DY[Dir];
			if (!IsCellFree(NX, NY)) continue;
			// Prevent diagonal corner cutting through walls or boulder edges.
			if (DX[Dir] != 0 && DY[Dir] != 0)
			{
				if (!IsCellFree(CX + DX[Dir], CY) || !IsCellFree(CX, CY + DY[Dir])) continue;
			}

			const int32 NIdx = CellIdx(NX, NY);
			if (Closed[NIdx]) continue;
			const float NG = Cur.G + StepCost[Dir];
			if (NG + 1e-4f < GScore[NIdx])
			{
				GScore[NIdx] = NG;
				Parent[NIdx] = Cur.Idx;
				const float H = FMath::Sqrt(float(FMath::Square(GoalX - NX) + FMath::Square(GoalY - NY)));
				Open.HeapPush(FAStarNode{ NG + H, NG, NIdx });
			}
		}

		// If Start was wedged tight against a corner so all 1-step neighbors failed the padded probe,
		// seed reachable 2-step free cells verified with a tighter step-off sweep.
		if (Cur.Idx == StartIdx && Open.Num() == 0)
		{
			const float EscapeSweepR = FMath::Max(24.f, Spec.DirectSweepRadius - 3.f);
			for (int32 Oy = -2; Oy <= 2; ++Oy)
			{
				for (int32 Ox = -2; Ox <= 2; ++Ox)
				{
					if (Ox == 0 && Oy == 0) continue;
					const int32 NX = StartX + Ox, NY = StartY + Oy;
					if (!IsCellFree(NX, NY)) continue;
					const FVector2D NXY = CellXY(NX, NY);
					if (!IsSegmentClearOfGeometry(World, StartXY, NXY, EscapeSweepR, Spec, ObjParams, QueryParams)) continue;
					const int32 NIdx = CellIdx(NX, NY);
					const float NG = FMath::Sqrt(float(Ox * Ox + Oy * Oy));
					if (NG < GScore[NIdx])
					{
						GScore[NIdx] = NG;
						Parent[NIdx] = StartIdx;
						const float H = FMath::Sqrt(float(FMath::Square(GoalX - NX) + FMath::Square(GoalY - NY)));
						Open.HeapPush(FAStarNode{ NG + H, NG, NIdx });
					}
				}
			}
		}
	}

	if (FoundIdx == INDEX_NONE)
	{
		return Result;
	}

	TArray<FVector2D> RawPts;
	RawPts.Reserve(32);
	for (int32 Walk = FoundIdx; Walk != INDEX_NONE && Walk != StartIdx; Walk = Parent[Walk])
	{
		RawPts.Add(CellXY(Walk % GridW, Walk / GridW));
	}
	Algo::Reverse(RawPts);
	if (RawPts.Num() == 0)
	{
		RawPts.Add(GoalXY);
	}
	else if (IsSegmentClearOfGeometry(World, RawPts.Last(), GoalXY, Spec.SmoothSweepRadius, Spec, ObjParams, QueryParams))
	{
		RawPts.Last() = GoalXY;
	}

	// Greedy line-of-sight string-pulling to turn grid steps into clean 2..4 waypoint detours.
	Result.Waypoints.Reserve(RawPts.Num());
	FVector2D Anchor = StartXY;
	int32 Cursor = 0;
	while (Cursor < RawPts.Num())
	{
		int32 Best = Cursor;
		const float SweepR = (Cursor == 0 && Anchor == StartXY) ? Spec.DirectSweepRadius : Spec.SmoothSweepRadius;
		for (int32 J = RawPts.Num() - 1; J > Cursor; --J)
		{
			if (IsSegmentClearOfGeometry(World, Anchor, RawPts[J], SweepR, Spec, ObjParams, QueryParams))
			{
				Best = J;
				break;
			}
		}
		const FVector2D& Pt = RawPts[Best];
		Result.Waypoints.Add(FVector(Pt.X, Pt.Y, ReachTraversal::SurfaceZ(Pt) + Spec.GroundZOffset));
		Anchor = Pt;
		Cursor = Best + 1;
	}

	Result.bFound = Result.Waypoints.Num() > 0;
	return Result;
}

FVector FindLocalSlideDirection(
	const UWorld* World,
	const FVector& StartPos,
	const FVector& GoalPos,
	float PreferredSign,
	const FDetourProbeSpec& Spec,
	const FCollisionObjectQueryParams& ObjParams,
	const FCollisionQueryParams& QueryParams)
{
	const FVector2D StartXY(StartPos.X, StartPos.Y);
	FVector2D ToGoal(GoalPos.X - StartPos.X, GoalPos.Y - StartPos.Y);
	if (!ToGoal.Normalize())
	{
		return FVector::ForwardVector;
	}

	constexpr float ProbeDistCm = 220.f;
	const float BaseAngleRad = FMath::Atan2(float(ToGoal.Y), float(ToGoal.X));
	const float S = PreferredSign >= 0.f ? 1.f : -1.f;
	const float AnglesDeg[] = { 35.f * S, -35.f * S, 70.f * S, -70.f * S, 105.f * S, -105.f * S, 140.f * S, -140.f * S, 180.f };

	FVector BestDir = FVector(-ToGoal.Y * S, ToGoal.X * S, 0.f);
	float BestScore = -1.f;
	for (float OffDeg : AnglesDeg)
	{
		const float A = BaseAngleRad + FMath::DegreesToRadians(OffDeg);
		const FVector2D Dir2D(FMath::Cos(A), FMath::Sin(A));
		const FVector2D EndXY = StartXY + Dir2D * ProbeDistCm;
		FHitResult Hit;
		const bool bClear = IsSegmentClearOfGeometry(World, StartXY, EndXY, Spec.DirectSweepRadius, Spec, ObjParams, QueryParams, &Hit);
		const float Frac = bClear ? 1.f : (Hit.bStartPenetrating ? 0.f : Hit.Time);
		// Favor clear paths first, breaking ties toward directions closer to Goal.
		const float Score = Frac * 2.f + (1.f - FMath::Abs(OffDeg) / 180.f) * 0.35f;
		if (Score > BestScore)
		{
			BestScore = Score;
			BestDir = FVector(Dir2D.X, Dir2D.Y, 0.f);
			if (bClear && FMath::Abs(OffDeg) <= 75.f) break;
		}
	}
	return BestDir.GetSafeNormal2D();
}

void EmitAction(const UWorld* World, const ACalyxCharacter* Me, EHuntPhase Phase, const TCHAR* Action, const TCHAR* Detail)
{
	if (!FCalyxTelemetry::On() || !World || !Me) return;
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

void EmitHuntSnapshot(const UWorld* World, float Elapsed, bool bIsServer, const ACalyxCharacter* Me, const FHuntPilotState* PilotState)
{
	if (!World || !FCalyxTelemetry::On()) return;

	const AScrapHound* Hound = FindScrapHound(World);
	FString Out;
	Out.Reserve(2560);

	const float FrameMs = World->GetDeltaSeconds() * 1000.f;
	if (bIsServer)
	{
		Out += FString::Printf(
			TEXT("\"role\":\"server\",\"me\":\"server\",\"elapsed\":%.3f,\"ms\":%.2f"),
			Elapsed,
			FrameMs);
	}
	else
	{
		const FString MeName = Me ? EscapeJson(Me->SeatName()) : FString(TEXT("?"));
		const UCalyxMovement* MoveComp = Me ? Cast<UCalyxMovement>(Me->GetCharacterMovement()) : nullptr;
		const int32 Corrections = MoveComp ? MoveComp->Corrections : 0;
		const float LargestCorr = MoveComp ? MoveComp->LargestCorrection : 0.f;
		const float CpuMs = FPlatformTime::ToMilliseconds(FMath::Max(GGameThreadTime, GRenderThreadTime));
		const float GpuMs = GDynamicRHI ? FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()) : 0.f;
		Out += FString::Printf(
			TEXT("\"role\":\"client\",\"me\":\"%s\",\"elapsed\":%.3f,\"phase\":\"%s\",\"ms\":%.2f,\"cpu\":%.2f,\"gpu\":%.2f,\"corr\":%d,\"corrMax\":%.1f"),
			*MeName,
			Elapsed,
			PilotState ? PhaseName(PilotState->Phase) : TEXT("none"),
			FrameMs,
			CpuMs,
			GpuMs,
			Corrections,
			LargestCorr);
	}

	// Hound snapshot
	if (Hound)
	{
		const FVector HP = Hound->GetActorLocation();
		const float HYaw = Hound->GetActorRotation().Yaw;
		Out += FString::Printf(
			TEXT(",\"hound\":{\"p\":[%.1f,%.1f,%.1f],\"yaw\":%.1f,\"hp\":%d,\"maxHp\":%d,\"jawHp\":%d,\"maxJawHp\":%d,\"dead\":%d,\"phase\":\"%s\",\"windup\":%.3f}"),
			HP.X, HP.Y, HP.Z,
			HYaw,
			Hound->Hp,
			Hound->MaxHp,
			Hound->JawHp,
			Hound->MaxJawHp,
			Hound->IsDead() ? 1 : 0,
			AScrapHound::PhaseName(Hound->GetPhase()),
			Hound->Windup01());
	}
	else
	{
		Out += TEXT(",\"hound\":null");
	}

	// Players snapshot (sorted by Seat for deterministic JSON output)
	TArray<const ACalyxCharacter*> Players;
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		if (IsValid(*It)) Players.Add(*It);
	}
	Players.Sort([](const ACalyxCharacter& A, const ACalyxCharacter& B) { return A.Seat < B.Seat; });

	Out += FString::Printf(TEXT(",\"nPlayers\":%d,\"players\":{"), Players.Num());
	for (int32 I = 0; I < Players.Num(); ++I)
	{
		const ACalyxCharacter* C = Players[I];
		const UHuntPlayerComponent* Comp = C->FindComponentByClass<UHuntPlayerComponent>();
		const FVector P = C->GetActorLocation();
		if (I > 0) Out += TEXT(",");
		Out += FString::Printf(
			TEXT("\"%s\":{\"seat\":%d,\"p\":[%.1f,%.1f],\"yaw\":%.1f,\"hp\":%d,\"wp\":%d,\"aim\":%d,\"atk\":%d,\"strike\":%.3f,\"mantle\":%d,\"eq\":%d}"),
			*EscapeJson(C->SeatName()),
			(int32)C->Seat,
			P.X, P.Y,
			C->GetActorRotation().Yaw,
			Comp ? Comp->Hp : -1,
			(int32)C->Weapon,
			C->bAiming ? 1 : 0,
			(int32)C->LastAttack.Serial,
			C->PoseReport.StrikeEvaluated,
			(Comp && Comp->bHasMantle) ? 1 : 0,
			(Comp && Comp->bEquipped) ? 1 : 0);
	}
	Out += TEXT("}");

	FCalyxTelemetry::Event(World, TEXT("hunt"), Out);
}

void MaybeSampleClient(const UWorld* World, float Elapsed, const ACalyxCharacter* Me, const UHuntPlayerComponent* Comp, const AScrapHound* Hound, FHuntPilotState& State)
{
	if (!FCalyxTelemetry::On() || Elapsed < 0.f) return;

	const int32 CurHoundHp = Hound ? Hound->Hp : INDEX_NONE;
	const int32 CurJawHp = Hound ? Hound->JawHp : INDEX_NONE;
	const int32 CurDead = Hound ? (Hound->IsDead() ? 1 : 0) : INDEX_NONE;
	const int32 CurWp = Me ? (int32)Me->Weapon : INDEX_NONE;
	const int32 CurMantle = (Comp && Comp->bHasMantle) ? 1 : 0;
	const int32 CurEq = (Comp && Comp->bEquipped) ? 1 : 0;
	const FString CurPhase = Hound ? AScrapHound::PhaseName(Hound->GetPhase()) : TEXT("none");

	const bool bStateChanged =
		CurHoundHp != State.SampledHoundHp ||
		CurJawHp != State.SampledJawHp ||
		CurDead != State.SampledHoundDead ||
		CurWp != State.SampledWeapon ||
		CurMantle != State.SampledMantle ||
		CurEq != State.SampledEquipped ||
		CurPhase != State.SampledHoundPhase;

	const bool bPeriodicDue = Elapsed >= State.NextSampleAt;
	const bool bEdgeDue = bStateChanged && (Elapsed - State.LastSampleAt >= MinEdgeSampleGapSec);
	if (!bPeriodicDue && !bEdgeDue) return;

	EmitHuntSnapshot(World, Elapsed, false, Me, &State);
	State.LastSampleAt = Elapsed;
	if (bPeriodicDue)
	{
		State.NextSampleAt = FMath::Max(State.NextSampleAt + SampleIntervalSec, Elapsed + SampleIntervalSec * 0.5f);
	}
	State.SampledHoundHp = CurHoundHp;
	State.SampledJawHp = CurJawHp;
	State.SampledHoundDead = CurDead;
	State.SampledWeapon = CurWp;
	State.SampledMantle = CurMantle;
	State.SampledEquipped = CurEq;
	State.SampledHoundPhase = CurPhase;
}

void EnterPhase(const UWorld* World, const ACalyxCharacter* Me, FHuntPilotState& State, EHuntPhase Next, float Elapsed)
{
	if (State.Phase == Next) return;
	State.Phase = Next;
	State.PhaseEnteredAt = Elapsed;
	EmitAction(World, Me, Next, TEXT("phase"), PhaseName(Next));
}

void InitializeSeatAssignment(const UWorld* World, const ACalyxCharacter* Me, const AScrapHound* Hound, FHuntPilotState& State)
{
	State.TotalPlayers = CountPlayersInWorld(World);
	const int32 Seat = FMath::Clamp((int32)Me->Seat, 0, 19);

	if (Hound)
	{
		FVector Delta = Me->GetActorLocation() - Hound->GetActorLocation();
		Delta.Z = 0.f;
		State.BaseSlotAngleDeg = Delta.SizeSquared() > 100.f
			? FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X))
			: (Seat * (360.f / FMath::Max(State.TotalPlayers, 1)));
	}
	else
	{
		State.BaseSlotAngleDeg = Seat * (360.f / FMath::Max(State.TotalPlayers, 1));
	}

	// Two hunters arrive 18 degrees apart. They fan out, so backing away from a charge does not press them together.
	if (State.TotalPlayers == 2) State.BaseSlotAngleDeg += Seat == 0 ? -14.f : 14.f;

	// Up to 6 symmetrically distributed seats close in for the spear finish;
	// for 1..6 players every seat participates in the spear finish.
	const int32 MaxFinishers = 6;
	if (State.TotalPlayers <= MaxFinishers)
	{
		State.bSpearFinisher = true;
		State.FinisherIndex = Seat;
		State.FinisherCount = State.TotalPlayers;
	}
	else
	{
		const int32 Bucket = (Seat * MaxFinishers) / State.TotalPlayers;
		const int32 PrevBucket = Seat > 0 ? ((Seat - 1) * MaxFinishers) / State.TotalPlayers : -1;
		State.bSpearFinisher = (Seat == 0) || (Bucket != PrevBucket);
		State.FinisherIndex = Bucket;
		State.FinisherCount = MaxFinishers;
	}

	State.bSlotInitialized = true;
}

void PruneStaleStates()
{
	if (GStates.Num() <= 24) return;
	for (auto It = GStates.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
}
} // namespace

void SampleHuntServer(UWorld* World, float Elapsed)
{
	if (!World || !FCalyxTelemetry::On()) return;
	EmitHuntSnapshot(World, Elapsed, true, nullptr, nullptr);
}

void RunHuntPilot(ACalyxController* Controller, float Elapsed, float Dt)
{
	if (!Controller || !Controller->IsLocalController()) return;
	UWorld* World = Controller->GetWorld();
	if (!World) return;

	PruneStaleStates();
	FHuntPilotState& State = GStates.FindOrAdd(Controller);
	if (Elapsed < State.LastElapsed - 1.0f)
	{
		State = FHuntPilotState();
	}
	State.LastElapsed = Elapsed;

	// Complete any single-frame taps started on the previous PreProcessInput.
	ReleasePendingTaps(Controller, State);

	if (Elapsed < 0.f)
	{
		ReleaseAllKeys(Controller, State);
		return;
	}

	const float SafeDt = FMath::Clamp(Dt > 0.f ? Dt : World->GetDeltaSeconds(), 0.001f, 0.1f);
	ACalyxCharacter* Me = Cast<ACalyxCharacter>(Controller->GetPawn());
	if (!Me) return;

	UHuntPlayerComponent* Comp = Me->FindComponentByClass<UHuntPlayerComponent>();
	AScrapHound* Hound = FindScrapHound(World);

	// Always keep total player count up to date as late-replicated proxies appear.
	if (!State.bSlotInitialized && Hound)
	{
		InitializeSeatAssignment(World, Me, Hound, State);
	}
	else if (State.bSlotInitialized)
	{
		const int32 Observed = CountPlayersInWorld(World);
		if (Observed > State.TotalPlayers)
		{
			InitializeSeatAssignment(World, Me, Hound, State);
		}
	}

	// Telemetry sample (~10 Hz baseline + immediate edge capture)
	MaybeSampleClient(World, Elapsed, Me, Comp, Hound, State);

	if (!Hound)
	{
		ReleaseAllKeys(Controller, State);
		return;
	}

	// Defensive check if player is downed
	if (Comp && Comp->Hp <= 0)
	{
		ReleaseAllKeys(Controller, State);
		return;
	}

	// Track confirmed hits against the hound from replicated client strike receipts
	for (const FCalyxImpact& Impact : Me->RecentImpacts())
	{
		if (Impact.Serial > State.LastObservedImpactSerial)
		{
			State.LastObservedImpactSerial = Impact.Serial;
			if (Impact.Target.Get() == Hound && Impact.Amount > 0)
			{
				State.bLandedHit = true;
			}
		}
	}

	// Track damage taken for defensive dodge reactions
	const bool bTookHit = (Comp && State.LastSelfHpSeen > 0 && Comp->Hp < State.LastSelfHpSeen);
	if (Comp) State.LastSelfHpSeen = Comp->Hp;

	const int32 Seat = (int32)Me->Seat;
	const FVector MyPos = Me->GetActorLocation();
	const FVector HoundPos = Hound->GetActorLocation();
	const FVector HoundVel = Hound->GetVelocity();
	const FVector JawWorld = Hound->GetActorTransform().TransformPosition(HoundJawLocalOffset);
	const FVector TorsoWorld = Hound->GetActorTransform().TransformPosition(HoundTorsoLocalOffset);
	const float Dist2D = FVector::Dist2D(MyPos, HoundPos);
	const bool bHoundDead = Hound->IsDead() || Hound->Hp <= 0;
	const bool bJawBroken = (Hound->MaxJawHp > 0 && Hound->JawHp <= 0);
	const float ArrowSpeed = FMath::Max(1000.f, CalyxWeapons::EvalDrawSpeedCmPerSec(1.f));

	// Track bow/spear effectiveness for graceful retry adjustments
	if (State.LastJawHpSeen >= 0 && Hound->JawHp < State.LastJawHpSeen)
	{
		State.BowShotsWithoutJawDelta = 0;
	}
	State.LastJawHpSeen = Hound->JawHp;

	if (State.LastHoundHpSeen >= 0 && Hound->Hp < State.LastHoundHpSeen)
	{
		State.SpearSwingsWithoutHpDelta = 0;
	}
	State.LastHoundHpSeen = Hound->Hp;

	// Track RMB aim settle time
	if (Me->bAiming && !State.bWasAiming) State.AimStartedAt = Elapsed;
	State.bWasAiming = Me->bAiming;

	// Global transition to post-death drop claim as soon as hound dies
	if (bHoundDead && State.Phase < EHuntPhase::ClaimDrop)
	{
		State.DeathObservedAt = Elapsed;
		HoldKey(Controller, State, EKeys::RightMouseButton, false);
		HoldKey(Controller, State, EKeys::LeftShift, false);
		ResetClaimDetour(State, Seat, Elapsed);
		EnterPhase(World, Me, State, EHuntPhase::ClaimDrop, Elapsed);
	}

	if (State.DrawStartedAt >= 0.f && State.Phase != EHuntPhase::BowJaw && State.Phase != EHuntPhase::BowFinish)
	{
		HoldKey(Controller, State, EKeys::LeftMouseButton, false);
		State.DrawStartedAt = -10.f;
	}

	// Default held key intents for this frame
	bool bWantAim = false;
	bool bWantSprint = false;
	FVector WishMoveDir = FVector::ZeroVector;
	FVector AimTarget = TorsoWorld;
	bool bAimSpearMode = false;

	switch (State.Phase)
	{
	case EHuntPhase::Init:
	{
		// Brief staggered settle so initial Spear state is captured cleanly at 10 Hz.
		AimTarget = JawWorld;
		const float StartDelay = 0.35f + (Seat % 5) * 0.08f;
		if (Elapsed >= StartDelay)
		{
			EnterPhase(World, Me, State, EHuntPhase::SwapToBow, Elapsed);
			State.NextSwapRetryAt = Elapsed;
		}
		break;
	}

	case EHuntPhase::SwapToBow:
	{
		AimTarget = JawWorld;
		if (Me->Weapon == ECalyxWeapon::Bow)
		{
			EnterPhase(World, Me, State, EHuntPhase::BowJaw, Elapsed);
			break;
		}
		if (Elapsed >= State.NextSwapRetryAt)
		{
			TapKey(Controller, State, EKeys::Q);
			EmitAction(World, Me, State.Phase, TEXT("tap_Q"), TEXT("to_bow"));
			State.NextSwapRetryAt = Elapsed + 0.75f;
		}
		break;
	}

	case EHuntPhase::BowJaw:
	{
		// Ensure we stay on Bow
		if (Me->Weapon != ECalyxWeapon::Bow)
		{
			if (Elapsed >= State.NextSwapRetryAt)
			{
				TapKey(Controller, State, EKeys::Q);
				State.NextSwapRetryAt = Elapsed + 0.75f;
			}
			AimTarget = JawWorld;
			break;
		}

		// Transition once jaw breaks, hound drops below a quarter of its HP, or bow window elapses.
		// Opening arrows at the torso take a third of it, so half would put the bow away one arrow short of the break.
		const bool bLowHp = Hound->MaxHp > 0 && Hound->Hp <= (Hound->MaxHp / 4);
		const bool bBowTimeout = (Elapsed - State.PhaseEnteredAt) > 18.f;
		if (bJawBroken || bLowHp || bBowTimeout)
		{
			if (State.bSpearFinisher)
			{
				EnterPhase(World, Me, State, EHuntPhase::SwapToSpear, Elapsed);
				State.NextSwapRetryAt = Elapsed + 0.15f;
			}
			else
			{
				EnterPhase(World, Me, State, EHuntPhase::BowFinish, Elapsed);
			}
			break;
		}

		// Staggered archer ring around the front/flanks of the hound so the jaw is visible
		// and up to 20 archers do not overlap or block each other's arrows.
		const float RingRadius = 780.f + (Seat % 4) * 110.f; // 7.8m .. 11.1m
		const FVector HoundFwd = Hound->GetActorForwardVector().GetSafeNormal2D();
		const FVector ToMe = (MyPos - HoundPos).GetSafeNormal2D();
		const float FrontDot = FVector::DotProduct(ToMe, HoundFwd);

		float DesiredAngleDeg = State.BaseSlotAngleDeg + State.FlankNudgeDeg;
		if (FrontDot < 0.05f)
		{
			// Behind the hound: orbit deterministically to left/right front flank for jaw line-of-sight.
			const float SideSign = (Seat % 2 == 0) ? 1.f : -1.f;
			const float FlankSpread = 22.f + ((Seat / 2) % 5) * 14.f; // 22..78 deg off hound nose
			DesiredAngleDeg = Hound->GetActorRotation().Yaw + SideSign * FlankSpread + State.FlankNudgeDeg;
		}

		const float Rad = FMath::DegreesToRadians(DesiredAngleDeg);
		const FVector SlotPos = HoundPos + FVector(FMath::Cos(Rad), FMath::Sin(Rad), 0.f) * RingRadius;
		FVector ToSlot = SlotPos - MyPos;
		ToSlot.Z = 0.f;
		const float SlotErr = ToSlot.Size();

		if (SlotErr > 110.f)
		{
			WishMoveDir = ToSlot / SlotErr;
		}
		WishMoveDir += ComputeSeparationVector(World, Me, 165.f) * 1.15f;

		// Dodge away if hound lunges close or we just took a hit
		const bool bCanDodge = !Me->Combat || Me->Combat->CanDodge();
		if (bCanDodge && (bTookHit || Dist2D < 290.f) && (Elapsed - State.LastDodgeAt) > 2.4f)
		{
			State.LastDodgeAt = Elapsed;
			State.StrafeEscapeUntil = Elapsed + 0.55f;
			State.StrafeEscapeSign = (Seat % 2 == 0) ? 1.f : -1.f;
			TapKey(Controller, State, EKeys::SpaceBar);
			EmitAction(World, Me, State.Phase, TEXT("tap_Space"), TEXT("dodge"));
		}

		if (Elapsed < State.StrafeEscapeUntil)
		{
			const FVector Away = (MyPos - HoundPos).GetSafeNormal2D();
			const FVector Tangent(-Away.Y * State.StrafeEscapeSign, Away.X * State.StrafeEscapeSign, 0.f);
			WishMoveDir = (Away * 0.7f + Tangent * 0.7f).GetSafeNormal2D();
		}

		// Do not let rear-flank sprinting suppress a seat's opening hit contribution before jaw break.
		const bool bNeedFirstHit = !State.bLandedHit;
		bWantSprint = (SlotErr > 360.f && Dist2D > 420.f && (!bNeedFirstHit || Dist2D > 1350.f));
		bWantAim = !bWantSprint && Dist2D < 1850.f;

		// Lead the target using the speed of a fully drawn arrow
		const float FlightSec = FMath::Clamp(Dist2D / ArrowSpeed, 0.f, 0.35f);
		const float VerticalRetryOffset = (State.BowShotsWithoutJawDelta >= 3) ? ((State.BowShotsWithoutJawDelta % 2 == 0) ? 6.f : -6.f) : 0.f;
		const bool bFirstShotFromRear = bNeedFirstHit && FrontDot < -0.15f;
		AimTarget = (bFirstShotFromRear ? TorsoWorld : JawWorld) + HoundVel * FlightSec + FVector(0.f, 0.f, VerticalRetryOffset);

		float YawErr = 999.f, PitchErr = 999.f;
		AimAtPoint(Controller, Me, AimTarget, false, SafeDt, YawErr, PitchErr);

		const bool bCombatReady = !Me->IsDodging()
			&& (!Me->Combat || (!Me->Combat->IsSwapping() && Me->Combat->Action() == ECalAction::None && !Me->Combat->IsDrawing()));
		const bool bAimSettled = Me->bAiming && (Elapsed - State.AimStartedAt >= 0.18f);
		if (DrawBow(Controller, State, Me, bWantAim && bAimSettled && bCombatReady, YawErr < 5.5f && PitchErr < 5.5f, Elapsed))
		{
			State.LastShotAt = Elapsed;
			++State.BowShotsWithoutJawDelta;
			EmitAction(World, Me, State.Phase, TEXT("bow_shot"), bFirstShotFromRear ? TEXT("torso") : TEXT("jaw"));

			// Graceful retry: if 4 consecutive bow shots didn't chip JawHp, shift flank angle slightly
			if (State.BowShotsWithoutJawDelta >= 4 && State.BowShotsWithoutJawDelta % 4 == 0)
			{
				const float Sign = (Seat % 2 == 0) ? 1.f : -1.f;
				State.FlankNudgeDeg = FMath::Clamp(State.FlankNudgeDeg + Sign * 22.f, -66.f, 66.f);
				EmitAction(World, Me, State.Phase, TEXT("retry_angle"), TEXT("jaw_nudge"));
			}
		}

		HoldKey(Controller, State, EKeys::RightMouseButton, bWantAim);
		HoldKey(Controller, State, EKeys::LeftShift, bWantSprint);
		SteerWithWASD(Controller, State, WishMoveDir);
		return;
	}

	case EHuntPhase::SwapToSpear:
	{
		AimTarget = TorsoWorld;
		bAimSpearMode = true;
		if (Me->Weapon == ECalyxWeapon::Spear)
		{
			EnterPhase(World, Me, State, EHuntPhase::SpearFinish, Elapsed);
			break;
		}
		if (Elapsed >= State.NextSwapRetryAt)
		{
			TapKey(Controller, State, EKeys::Q);
			EmitAction(World, Me, State.Phase, TEXT("tap_Q"), TEXT("to_spear"));
			State.NextSwapRetryAt = Elapsed + 0.75f;
		}
		// Keep closing while swapping so we don't stall
		FVector ToHound = HoundPos - MyPos;
		ToHound.Z = 0.f;
		if (ToHound.Size() > 220.f)
		{
			WishMoveDir = State.FinisherCount == 2 ? (MeleeSlotAround(State, HoundPos, 165.f) - MyPos).GetSafeNormal2D() : ToHound.GetSafeNormal2D();
		}
		break;
	}

	case EHuntPhase::SpearFinish:
	{
		bAimSpearMode = true;
		if (Me->Weapon != ECalyxWeapon::Spear)
		{
			if (Elapsed >= State.NextSwapRetryAt)
			{
				TapKey(Controller, State, EKeys::Q);
				State.NextSwapRetryAt = Elapsed + 0.75f;
			}
		}

		// Symmetrically spaced melee slots around the hound (60 deg apart for 6 finishers)
		const float DesiredMeleeRadius = (State.SpearSwingsWithoutHpDelta >= 3) ? 135.f : 165.f;
		const FVector MeleeSlot = MeleeSlotAround(State, HoundPos, DesiredMeleeRadius);

		FVector ToSlot = MeleeSlot - MyPos;
		ToSlot.Z = 0.f;
		const float SlotErr = ToSlot.Size();
		if (SlotErr > 45.f)
		{
			WishMoveDir = ToSlot / SlotErr;
		}
		WishMoveDir += ComputeSeparationVector(World, Me, 125.f) * 0.9f;

		// Defensive dodge if we take a melee hit
		const bool bCanDodge = !Me->Combat || Me->Combat->CanDodge();
		if (bCanDodge && bTookHit && (Elapsed - State.LastDodgeAt) > 2.6f)
		{
			State.LastDodgeAt = Elapsed;
			State.StrafeEscapeUntil = Elapsed + 0.35f;
			State.StrafeEscapeSign = (Seat % 2 == 0) ? 1.f : -1.f;
			TapKey(Controller, State, EKeys::SpaceBar);
			EmitAction(World, Me, State.Phase, TEXT("tap_Space"), TEXT("melee_dodge"));
		}

		if (Elapsed < State.StrafeEscapeUntil)
		{
			const FVector Away = (MyPos - HoundPos).GetSafeNormal2D();
			const FVector Tangent(-Away.Y * State.StrafeEscapeSign, Away.X * State.StrafeEscapeSign, 0.f);
			WishMoveDir = Tangent;
		}

		bWantSprint = SlotErr > 280.f;
		AimTarget = TorsoWorld;

		float YawErr = 999.f, PitchErr = 999.f;
		AimAtPoint(Controller, Me, AimTarget, true, SafeDt, YawErr, PitchErr);

		const bool bCombatReady = !Me->IsDodging()
			&& (!Me->Combat || (!Me->Combat->IsSwapping() && Me->Combat->Action() == ECalAction::None));
		// Spear combo reaches 270..320 cm + 85 cm hound radius; allow comfortable 250 cm center-to-center
		if (Me->Weapon == ECalyxWeapon::Spear && bCombatReady && Dist2D <= 250.f && YawErr < 16.f && (Elapsed - State.LastShotAt) >= 0.72f)
		{
			TapKey(Controller, State, EKeys::LeftMouseButton);
			State.LastShotAt = Elapsed;
			++State.SpearSwingsWithoutHpDelta;
			EmitAction(World, Me, State.Phase, TEXT("spear_attack"), TEXT("torso"));
		}

		HoldKey(Controller, State, EKeys::RightMouseButton, false);
		HoldKey(Controller, State, EKeys::LeftShift, bWantSprint);
		SteerWithWASD(Controller, State, WishMoveDir);
		return;
	}

	case EHuntPhase::BowFinish:
	{
		// Ranged support seats in 7..20 player runs keep firing arrows from staggered outer ring
		// so they never crowd the 6 melee finishers.
		if (Me->Weapon != ECalyxWeapon::Bow && Elapsed >= State.NextSwapRetryAt)
		{
			TapKey(Controller, State, EKeys::Q);
			State.NextSwapRetryAt = Elapsed + 0.75f;
		}

		const float RingRadius = 840.f + (Seat % 4) * 110.f;
		const float Rad = FMath::DegreesToRadians(State.BaseSlotAngleDeg);
		const FVector SlotPos = HoundPos + FVector(FMath::Cos(Rad), FMath::Sin(Rad), 0.f) * RingRadius;
		FVector ToSlot = SlotPos - MyPos;
		ToSlot.Z = 0.f;
		const float SlotErr = ToSlot.Size();
		if (SlotErr > 110.f) WishMoveDir = ToSlot / SlotErr;
		WishMoveDir += ComputeSeparationVector(World, Me, 165.f) * 1.1f;

		const bool bNeedFirstHit = !State.bLandedHit;
		bWantSprint = SlotErr > 380.f && (!bNeedFirstHit || Dist2D > 1350.f);
		bWantAim = !bWantSprint && Dist2D < 1900.f;

		const float FlightSec = FMath::Clamp(Dist2D / ArrowSpeed, 0.f, 0.35f);
		AimTarget = (bJawBroken ? TorsoWorld : JawWorld) + HoundVel * FlightSec;

		float YawErr = 999.f, PitchErr = 999.f;
		AimAtPoint(Controller, Me, AimTarget, false, SafeDt, YawErr, PitchErr);

		const bool bCombatReady = !Me->IsDodging()
			&& (!Me->Combat || (!Me->Combat->IsSwapping() && Me->Combat->Action() == ECalAction::None && !Me->Combat->IsDrawing()));
		const bool bAimSettled = Me->bAiming && (Elapsed - State.AimStartedAt >= 0.18f);
		if (DrawBow(Controller, State, Me, Me->Weapon == ECalyxWeapon::Bow && bWantAim && bAimSettled && bCombatReady, YawErr < 6.5f && PitchErr < 6.5f, Elapsed))
		{
			State.LastShotAt = Elapsed;
			EmitAction(World, Me, State.Phase, TEXT("bow_shot"), bJawBroken ? TEXT("torso") : TEXT("jaw"));
		}

		HoldKey(Controller, State, EKeys::RightMouseButton, bWantAim);
		HoldKey(Controller, State, EKeys::LeftShift, bWantSprint);
		SteerWithWASD(Controller, State, WishMoveDir);
		return;
	}

	case EHuntPhase::ClaimDrop:
	{
		if (Comp && Comp->bHasMantle)
		{
			EnterPhase(World, Me, State, EHuntPhase::HoldClaimed, Elapsed);
			break;
		}

		// Graceful timeout if another player claimed a single-claimer drop
		if (State.DeathObservedAt >= 0.f && (Elapsed - State.DeathObservedAt) > 10.f)
		{
			const FString Detail = FString::Printf(
				TEXT("unclaimed_d%.0f_p%.0f_%.0f_hit%d_det%d_rep%d"),
				Dist2D,
				MyPos.X,
				MyPos.Y,
				State.bLandedHit ? 1 : 0,
				State.DetourPlanCount,
				State.DetourReplanCount);
			EmitAction(World, Me, State.Phase, TEXT("claim_timeout"), *Detail);
			EnterPhase(World, Me, State, EHuntPhase::Done, Elapsed);
			break;
		}

		// Staggered claim rings around the dead hound so up to 20 players do not jam one point.
		const int32 RingIdx = Seat / 8;
		const float ClaimAngleDeg = (Seat % 8) * 45.f + RingIdx * 22.5f;
		const float BaseClaimR = 155.f + RingIdx * 42.f;
		const float Tighten = FMath::Min(State.ClaimAttempts * 15.f, 55.f);
		const float ClaimRadius = FMath::Max(115.f, BaseClaimR - Tighten);

		const FDetourProbeSpec ProbeSpec = MakeProbeSpec(Me);
		const FCollisionObjectQueryParams ObjParams = MakeGeometryObjectParams();
		const FCollisionQueryParams QueryParams = MakeGeometryQueryParams(Me, Hound);

		// Keep existing staggered claim slots when clear; only shift inside legal claim range if embedded in scenery.
		const bool bRefreshGoal = !State.bClaimGoalResolved
			|| FVector::DistSquared2D(HoundPos, State.ClaimGoalHoundPos) > 100.f
			|| FMath::Abs(ClaimRadius - State.ClaimGoalRadius) > 5.f;
		if (bRefreshGoal)
		{
			bool bShifted = false;
			State.ClaimGoalPos = ResolveValidClaimGoal(World, HoundPos, ClaimAngleDeg, ClaimRadius, ProbeSpec, ObjParams, QueryParams, bShifted);
			State.ClaimGoalHoundPos = HoundPos;
			State.ClaimGoalRadius = ClaimRadius;
			State.bClaimGoalResolved = true;
			if (bShifted)
			{
				const FString Detail = FString::Printf(
					TEXT("slot_shift_g%.0f_%.0f_r%.0f"),
					State.ClaimGoalPos.X,
					State.ClaimGoalPos.Y,
					FVector::Dist2D(State.ClaimGoalPos, HoundPos));
				EmitAction(World, Me, State.Phase, TEXT("detour_goal"), *Detail);
			}
		}

		const FVector ClaimSlot = State.ClaimGoalPos;
		FVector ToGoal = ClaimSlot - MyPos;
		ToGoal.Z = 0.f;
		const float GoalErr = ToGoal.Size();

		// Monitor movement progress so blocked pilots stop pressing into scenery promptly.
		const FVector ActiveTarget = (State.bDetourActive && State.DetourIndex < State.DetourWaypoints.Num())
			? State.DetourWaypoints[State.DetourIndex]
			: ClaimSlot;
		const float DistToActive = FVector::Dist2D(MyPos, ActiveTarget);
		if (State.ProgressAnchorTime < 0.f)
		{
			ResetClaimProgress(State, MyPos, DistToActive, Elapsed);
		}
		if (DistToActive < State.BestDistToTarget - 20.f)
		{
			State.BestDistToTarget = DistToActive;
			State.LastProgressTime = Elapsed;
		}

		bool bStalled = false;
		float MovedInWindow = -1.f;
		if (GoalErr > 75.f)
		{
			if (Elapsed - State.ProgressAnchorTime >= DetourStallWindowSec)
			{
				MovedInWindow = FVector::Dist2D(MyPos, State.ProgressAnchorPos);
				if (MovedInWindow < DetourStallMinMoveCm)
				{
					bStalled = true;
				}
				State.ProgressAnchorPos = MyPos;
				State.ProgressAnchorTime = Elapsed;
			}
			if (Elapsed - State.LastProgressTime >= DetourNoProgressTimeoutSec)
			{
				bStalled = true;
			}
		}

		auto TriggerDetourPlan = [&](const TCHAR* Reason)
		{
			const FDetourPlanResult Plan = PlanClaimDetour(World, MyPos, ClaimSlot, HoundPos, ProbeSpec, ObjParams, QueryParams);
			++State.DetourPlanCount;
			if (Plan.bFound)
			{
				State.DetourWaypoints = Plan.Waypoints;
				State.DetourIndex = 0;
				State.bDetourActive = true;
				State.bDetourSlideFallback = false;
				State.NextReplanAt = Elapsed + DetourReplanCooldownSec;
				ResetClaimProgress(State, MyPos, FVector::Dist2D(MyPos, State.DetourWaypoints[0]), Elapsed);
				const FString Detail = FString::Printf(
					TEXT("%s_ok_wps%d_exp%d_pr%d_d%.0f_p%.0f_%.0f"),
					Reason,
					Plan.Waypoints.Num(),
					Plan.Expansions,
					Plan.Probes,
					Dist2D,
					MyPos.X,
					MyPos.Y);
				EmitAction(World, Me, State.Phase, TEXT("detour_plan"), *Detail);
			}
			else
			{
				State.bDetourActive = false;
				State.DetourWaypoints.Reset();
				State.DetourIndex = 0;
				State.DetourSlideDir = FindLocalSlideDirection(World, MyPos, ClaimSlot, State.DetourSlideSign, ProbeSpec, ObjParams, QueryParams);
				State.bDetourSlideFallback = true;
				State.DetourSlideUntil = Elapsed + DetourSlideDurationSec;
				State.NextReplanAt = Elapsed + DetourSlideDurationSec;
				ResetClaimProgress(State, MyPos, GoalErr, Elapsed);
				const FString Detail = FString::Printf(
					TEXT("%s_slide_exp%d_pr%d_d%.0f_p%.0f_%.0f"),
					Reason,
					Plan.Expansions,
					Plan.Probes,
					Dist2D,
					MyPos.X,
					MyPos.Y);
				EmitAction(World, Me, State.Phase, TEXT("detour_plan"), *Detail);
			}
		};

		// Expire finished local wall-slide immediately so the next check/replan happens without delay.
		if (State.bDetourSlideFallback && Elapsed >= State.DetourSlideUntil)
		{
			State.bDetourSlideFallback = false;
			State.NextPathCheckAt = Elapsed;
		}

		// Low-rate direct viability sweep (every 0.25s): zero grid search for unobstructed pilots.
		if (GoalErr > 65.f && Elapsed >= State.NextPathCheckAt)
		{
			State.NextPathCheckAt = Elapsed + DetourPathCheckIntervalSec;
			const bool bDirectClear = IsSegmentClearOfGeometry(
				World,
				FVector2D(MyPos.X, MyPos.Y),
				FVector2D(ClaimSlot.X, ClaimSlot.Y),
				ProbeSpec.DirectSweepRadius,
				ProbeSpec,
				ObjParams,
				QueryParams);

			if (bDirectClear && !bStalled)
			{
				if (State.bDetourActive || State.bDetourSlideFallback)
				{
					State.bDetourActive = false;
					State.bDetourSlideFallback = false;
					State.DetourWaypoints.Reset();
					State.DetourIndex = 0;
					ResetClaimProgress(State, MyPos, GoalErr, Elapsed);
					const FString Detail = FString::Printf(TEXT("direct_clear_d%.0f"), Dist2D);
					EmitAction(World, Me, State.Phase, TEXT("detour_clear"), *Detail);
				}
			}
			else if (!bDirectClear && !State.bDetourActive && !State.bDetourSlideFallback && Elapsed >= State.NextReplanAt)
			{
				TriggerDetourPlan(TEXT("blocked"));
			}
		}

		// Replan immediately if a pilot stops making progress against scenery.
		if (bStalled && Elapsed >= State.NextReplanAt)
		{
			++State.DetourReplanCount;
			State.DetourSlideSign = -State.DetourSlideSign;
			const FString StallDetail = FString::Printf(
				TEXT("stall_m%.0f_d%.0f_p%.0f_%.0f"),
				MovedInWindow >= 0.f ? MovedInWindow : 0.f,
				Dist2D,
				MyPos.X,
				MyPos.Y);
			EmitAction(World, Me, State.Phase, TEXT("detour_replan"), *StallDetail);
			TriggerDetourPlan(TEXT("stall"));
		}

		// Advance reached detour waypoints.
		while (State.bDetourActive && State.DetourIndex < State.DetourWaypoints.Num())
		{
			const float ReachRadius = (State.DetourIndex + 1 < State.DetourWaypoints.Num()) ? 75.f : 45.f;
			if (FVector::Dist2D(MyPos, State.DetourWaypoints[State.DetourIndex]) <= ReachRadius)
			{
				++State.DetourIndex;
				if (State.DetourIndex < State.DetourWaypoints.Num())
				{
					ResetClaimProgress(State, MyPos, FVector::Dist2D(MyPos, State.DetourWaypoints[State.DetourIndex]), Elapsed);
				}
			}
			else
			{
				break;
			}
		}
		if (State.bDetourActive && State.DetourIndex >= State.DetourWaypoints.Num())
		{
			State.bDetourActive = false;
			State.DetourWaypoints.Reset();
			State.DetourIndex = 0;
			ResetClaimProgress(State, MyPos, GoalErr, Elapsed);
			const FString Detail = FString::Printf(TEXT("waypoints_done_d%.0f"), Dist2D);
			EmitAction(World, Me, State.Phase, TEXT("detour_clear"), *Detail);
		}

		// Drive normal WASD + mouse view steering along active detour or direct claim slot.
		if (State.bDetourSlideFallback && Elapsed < State.DetourSlideUntil)
		{
			WishMoveDir = State.DetourSlideDir;
			bWantSprint = true;
			AimTarget = MyPos + State.DetourSlideDir * 300.f + FVector(0.f, 0.f, 85.f);
		}
		else if (State.bDetourActive && State.DetourIndex < State.DetourWaypoints.Num())
		{
			State.bDetourSlideFallback = false;
			const FVector Waypoint = State.DetourWaypoints[State.DetourIndex];
			FVector ToWp = Waypoint - MyPos;
			ToWp.Z = 0.f;
			const float WpErr = ToWp.Size();
			if (WpErr > 20.f)
			{
				WishMoveDir = ToWp / WpErr;
			}
			// Keep separation gentle and non-opposing while rounding scenery so overlapping pawns do not push each other back into walls.
			FVector Sep = ComputeSeparationVector(World, Me, 90.f) * 0.20f;
			const float BackDot = FVector::DotProduct(Sep, WishMoveDir);
			if (BackDot < 0.f)
			{
				Sep -= WishMoveDir * BackDot;
			}
			WishMoveDir += Sep;
			bWantSprint = (Dist2D > 260.f || WpErr > 160.f);
			AimTarget = (State.DetourIndex + 1 < State.DetourWaypoints.Num())
				? (Waypoint + FVector(0.f, 0.f, 85.f))
				: TorsoWorld;
		}
		else
		{
			State.bDetourSlideFallback = false;
			if (GoalErr > 40.f)
			{
				WishMoveDir = ToGoal / GoalErr;
			}
			WishMoveDir += ComputeSeparationVector(World, Me, 105.f) * 0.85f;
			bWantSprint = GoalErr > 260.f;
			AimTarget = TorsoWorld;
		}

		const float SinceDeath = (State.DeathObservedAt >= 0.f) ? (Elapsed - State.DeathObservedAt) : 0.f;
		const bool bCloseEnough = (Dist2D <= ClaimRadius + 95.f) || (SinceDeath > 3.0f && Dist2D <= 360.f);
		if (SinceDeath >= 0.45f && bCloseEnough && Elapsed >= State.NextInteractRetryAt)
		{
			TapKey(Controller, State, EKeys::F);
			++State.ClaimAttempts;
			EmitAction(World, Me, State.Phase, TEXT("tap_F"), TEXT("claim"));
			State.NextInteractRetryAt = Elapsed + 0.65f + (Seat % 4) * 0.04f;
		}
		break;
	}

	case EHuntPhase::HoldClaimed:
	{
		// Immediately step back to an outer ring so teammates still claiming have room.
		const int32 RingIdx = Seat / 8;
		const float BackAngleDeg = (Seat % 8) * 45.f + RingIdx * 22.5f;
		const float Rad = FMath::DegreesToRadians(BackAngleDeg);
		const FVector StandOff = HoundPos + FVector(FMath::Cos(Rad), FMath::Sin(Rad), 0.f) * 420.f;
		FVector ToStandOff = StandOff - MyPos;
		ToStandOff.Z = 0.f;
		if (ToStandOff.Size() > 55.f) WishMoveDir = ToStandOff.GetSafeNormal2D();
		AimTarget = TorsoWorld;

		// Ensure equipped=true is observed before toggling off; if claim left it unequipped, tap F first.
		if (Comp && !Comp->bEquipped && (Elapsed - State.PhaseEnteredAt) > 0.35f && Elapsed >= State.NextInteractRetryAt)
		{
			TapKey(Controller, State, EKeys::F);
			EmitAction(World, Me, State.Phase, TEXT("tap_F"), TEXT("equip_initial"));
			State.NextInteractRetryAt = Elapsed + 0.75f;
		}
		else if (Comp && Comp->bEquipped && (Elapsed - State.PhaseEnteredAt) >= 0.90f)
		{
			EnterPhase(World, Me, State, EHuntPhase::ToggleOff, Elapsed);
			State.NextInteractRetryAt = Elapsed;
		}
		break;
	}

	case EHuntPhase::ToggleOff:
	{
		AimTarget = TorsoWorld;
		if (Comp && !Comp->bEquipped)
		{
			EnterPhase(World, Me, State, EHuntPhase::HoldUnequipped, Elapsed);
			break;
		}
		if (State.ToggleOffAttempts >= 6)
		{
			EmitAction(World, Me, State.Phase, TEXT("toggle_off_timeout"), TEXT("failed"));
			EnterPhase(World, Me, State, EHuntPhase::Done, Elapsed);
			break;
		}
		if (Elapsed >= State.NextInteractRetryAt)
		{
			TapKey(Controller, State, EKeys::F);
			++State.ToggleOffAttempts;
			EmitAction(World, Me, State.Phase, TEXT("tap_F"), TEXT("toggle_off"));
			State.NextInteractRetryAt = Elapsed + 0.75f;
		}
		break;
	}

	case EHuntPhase::HoldUnequipped:
	{
		AimTarget = TorsoWorld;
		if ((Elapsed - State.PhaseEnteredAt) >= 0.90f)
		{
			EnterPhase(World, Me, State, EHuntPhase::ToggleOn, Elapsed);
			State.NextInteractRetryAt = Elapsed;
		}
		break;
	}

	case EHuntPhase::ToggleOn:
	{
		AimTarget = TorsoWorld;
		if (Comp && Comp->bEquipped)
		{
			EnterPhase(World, Me, State, EHuntPhase::HoldReequipped, Elapsed);
			break;
		}
		if (State.ToggleOnAttempts >= 6)
		{
			EmitAction(World, Me, State.Phase, TEXT("toggle_on_timeout"), TEXT("failed"));
			EnterPhase(World, Me, State, EHuntPhase::Done, Elapsed);
			break;
		}
		if (Elapsed >= State.NextInteractRetryAt)
		{
			TapKey(Controller, State, EKeys::F);
			++State.ToggleOnAttempts;
			EmitAction(World, Me, State.Phase, TEXT("tap_F"), TEXT("toggle_on"));
			State.NextInteractRetryAt = Elapsed + 0.75f;
		}
		break;
	}

	case EHuntPhase::HoldReequipped:
	{
		AimTarget = TorsoWorld;
		if ((Elapsed - State.PhaseEnteredAt) >= 1.0f)
		{
			EnterPhase(World, Me, State, EHuntPhase::Done, Elapsed);
		}
		break;
	}

	case EHuntPhase::Done:
	{
		ReleaseAllKeys(Controller, State);
		if (!State.bLoggedDone)
		{
			State.bLoggedDone = true;
			EmitAction(World, Me, State.Phase, TEXT("complete"), TEXT("ok"));
		}
		return;
	}
	}

	float DummyYaw = 0.f, DummyPitch = 0.f;
	AimAtPoint(Controller, Me, AimTarget, bAimSpearMode, SafeDt, DummyYaw, DummyPitch);
	HoldKey(Controller, State, EKeys::RightMouseButton, bWantAim);
	HoldKey(Controller, State, EKeys::LeftShift, bWantSprint);
	SteerWithWASD(Controller, State, WishMoveDir);
}
