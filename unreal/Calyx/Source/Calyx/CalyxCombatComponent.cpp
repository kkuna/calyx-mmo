#include "CalyxCombatComponent.h"
#include "CalyxCombatStats.h"
#include "Calyx.h"
#include "CalyxTrainingDummy.h"
#include "ScrapHound.h"
#include "ReachMachine.h"
#include "BellowBull.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/RootMotionSource.h"
#include "Net/UnrealNetwork.h"

namespace
{
constexpr double GTimeEpsilon = 1e-5;
constexpr double GInactiveTimestamp = -1000.0;

FName GetLungeRootMotionName()
{
	return FName(TEXT("CalyxShockLunge"));
}

bool IsSkillAction(ECalAction Action)
{
	switch (Action)
	{
	case ECalAction::Lunge:
	case ECalAction::Taunt:
	case ECalAction::Slam:
	case ECalAction::Dome:
	case ECalAction::Fire:
	case ECalAction::Frost:
	case ECalAction::Tear:
	case ECalAction::Volley:
		return true;
	default:
		return false;
	}
}
}

// ---------------------------------------------------------------- FCalyxSkillCooldownsRep

double FCalyxSkillCooldownsRep::GetEndTime(ECalAction Action) const
{
	switch (Action)
	{
	case ECalAction::Lunge:  return LungeEnd;
	case ECalAction::Taunt:  return TauntEnd;
	case ECalAction::Slam:   return SlamEnd;
	case ECalAction::Dome:   return DomeEnd;
	case ECalAction::Fire:   return FireEnd;
	case ECalAction::Frost:  return FrostEnd;
	case ECalAction::Tear:   return TearEnd;
	case ECalAction::Volley: return VolleyEnd;
	default:                 return GInactiveTimestamp;
	}
}

void FCalyxSkillCooldownsRep::SetEndTime(ECalAction Action, double EndTime)
{
	switch (Action)
	{
	case ECalAction::Lunge:  LungeEnd = EndTime;  break;
	case ECalAction::Taunt:  TauntEnd = EndTime;  break;
	case ECalAction::Slam:   SlamEnd = EndTime;   break;
	case ECalAction::Dome:   DomeEnd = EndTime;   break;
	case ECalAction::Fire:   FireEnd = EndTime;   break;
	case ECalAction::Frost:  FrostEnd = EndTime;  break;
	case ECalAction::Tear:   TearEnd = EndTime;   break;
	case ECalAction::Volley: VolleyEnd = EndTime; break;
	default: break;
	}
}

void FCalyxSkillCooldownsRep::Reset()
{
	LungeEnd = GInactiveTimestamp;
	TauntEnd = GInactiveTimestamp;
	SlamEnd = GInactiveTimestamp;
	DomeEnd = GInactiveTimestamp;
	FireEnd = GInactiveTimestamp;
	FrostEnd = GInactiveTimestamp;
	TearEnd = GInactiveTimestamp;
	VolleyEnd = GInactiveTimestamp;
}

// ---------------------------------------------------------------- CalyxCombatQuery

namespace CalyxCombatQuery
{
ECalAction ActiveAction(const FCalyxCombatActionRep& ActionState, double Now)
{
	if (ActionState.Action == ECalAction::None || ActionState.Duration <= 0.0f)
	{
		return ECalAction::None;
	}
	if (Now + GTimeEpsilon >= ActionState.StartTime + static_cast<double>(ActionState.Duration))
	{
		return ECalAction::None;
	}
	return ActionState.Action;
}

float ActionAge(const FCalyxCombatActionRep& ActionState, double Now)
{
	if (ActiveAction(ActionState, Now) == ECalAction::None)
	{
		return 0.0f;
	}
	return FMath::Clamp(static_cast<float>(Now - ActionState.StartTime), 0.0f, ActionState.Duration);
}

float ActionDuration(const FCalyxCombatActionRep& ActionState, double Now)
{
	return ActiveAction(ActionState, Now) == ECalAction::None ? 0.0f : ActionState.Duration;
}

float ActionProgress01(const FCalyxCombatActionRep& ActionState, double Now)
{
	const float Dur = ActionDuration(ActionState, Now);
	if (Dur <= 0.0f)
	{
		return 0.0f;
	}
	return FMath::Clamp(ActionAge(ActionState, Now) / Dur, 0.0f, 1.0f);
}

bool IsSwapping(const FCalyxCombatSwapRep& SwapState, double Now)
{
	if (SwapState.Serial <= 0)
	{
		return false;
	}
	const double SwapDur = static_cast<double>(CalyxWeapons::Timing().SwapDurationSec);
	return SwapDur > 0.0 && (Now + GTimeEpsilon < SwapState.StartTime + SwapDur);
}

float SwapAge(const FCalyxCombatSwapRep& SwapState, double Now)
{
	if (!IsSwapping(SwapState, Now))
	{
		return 0.0f;
	}
	const float SwapDur = CalyxWeapons::Timing().SwapDurationSec;
	return FMath::Clamp(static_cast<float>(Now - SwapState.StartTime), 0.0f, SwapDur);
}

float SwapTimeLeft(const FCalyxCombatSwapRep& SwapState, double Now)
{
	if (!IsSwapping(SwapState, Now))
	{
		return 0.0f;
	}
	const float SwapDur = CalyxWeapons::Timing().SwapDurationSec;
	return FMath::Clamp(static_cast<float>((SwapState.StartTime + static_cast<double>(SwapDur)) - Now), 0.0f, SwapDur);
}

float SwapProgress01(const FCalyxCombatSwapRep& SwapState, double Now)
{
	const float SwapDur = CalyxWeapons::Timing().SwapDurationSec;
	if (SwapDur <= 0.0f || !IsSwapping(SwapState, Now))
	{
		return 0.0f;
	}
	return FMath::Clamp(SwapAge(SwapState, Now) / SwapDur, 0.0f, 1.0f);
}

bool IsDrawing(
	const FCalyxCombatStanceRep& StanceState,
	const FCalyxCombatActionRep& ActionState,
	const FCalyxCombatSwapRep& SwapState,
	ECalyxWeapon Weapon,
	double Now)
{
	return StanceState.bDrawing
		&& Weapon == ECalyxWeapon::Bow
		&& !IsSwapping(SwapState, Now)
		&& ActiveAction(ActionState, Now) == ECalAction::None;
}

float Draw01(
	const FCalyxCombatStanceRep& StanceState,
	const FCalyxCombatActionRep& ActionState,
	const FCalyxCombatSwapRep& SwapState,
	ECalyxWeapon Weapon,
	double Now)
{
	if (!IsDrawing(StanceState, ActionState, SwapState, Weapon, Now))
	{
		return 0.0f;
	}
	const float FullDraw = CalyxWeapons::Draw().FullDrawSec;
	if (FullDraw <= 0.0f)
	{
		return 1.0f;
	}
	return FMath::Clamp(static_cast<float>((Now - StanceState.DrawStartTime) / static_cast<double>(FullDraw)), 0.0f, 1.0f);
}

bool IsGuarding(
	const FCalyxCombatStanceRep& StanceState,
	const FCalyxCombatActionRep& ActionState,
	const FCalyxCombatSwapRep& SwapState,
	ECalyxWeapon Weapon,
	double Now)
{
	return StanceState.bGuarding
		&& Weapon == ECalyxWeapon::Spear
		&& !IsSwapping(SwapState, Now)
		&& ActiveAction(ActionState, Now) == ECalAction::None;
}

float GuardRaise01(
	const FCalyxCombatStanceRep& StanceState,
	const FCalyxCombatActionRep& ActionState,
	const FCalyxCombatSwapRep& SwapState,
	ECalyxWeapon Weapon,
	double Now)
{
	if (!IsGuarding(StanceState, ActionState, SwapState, Weapon, Now))
	{
		return 0.0f;
	}
	const float RaiseSec = CalyxWeapons::Spear().Guard.RaiseSec;
	if (RaiseSec <= 0.0f)
	{
		return 1.0f;
	}
	return FMath::Clamp(static_cast<float>((Now - StanceState.GuardStartTime) / static_cast<double>(RaiseSec)), 0.0f, 1.0f);
}

bool IsAiming(const FCalyxCombatStanceRep& StanceState, const FCalyxCombatSwapRep& SwapState, double Now)
{
	return StanceState.bAiming && !IsSwapping(SwapState, Now);
}

bool IsZoomAiming(
	const FCalyxCombatStanceRep& StanceState,
	const FCalyxCombatSwapRep& SwapState,
	ECalyxWeapon Weapon,
	double Now)
{
	return Weapon == ECalyxWeapon::Bow && StanceState.bAiming && !IsSwapping(SwapState, Now);
}

float ScaledCooldownSec(ECalAction Action, float CooldownScale)
{
	const float Base = CalyxWeapons::Get(Action).CooldownSec;
	if (Base <= 0.0f)
	{
		return 0.0f;
	}
	const float SafeScale = CalyxCombatStats::SafeCooldownScale(CooldownScale);
	return FMath::IsNearlyEqual(SafeScale, 1.0f, 1e-6f) ? Base : Base * SafeScale;
}

float CooldownLeft(const FCalyxSkillCooldownsRep& Cooldowns, ECalAction Action, double Now, float CooldownScale)
{
	if (!IsSkillAction(Action))
	{
		return 0.0f;
	}
	const double Remaining = Cooldowns.GetEndTime(Action) - Now;
	if (Remaining <= GTimeEpsilon)
	{
		return 0.0f;
	}
	const float BaseCd = CalyxWeapons::Get(Action).CooldownSec;
	const float MaxCd = FMath::Max(BaseCd, ScaledCooldownSec(Action, CooldownScale));
	return FMath::Clamp(static_cast<float>(Remaining), 0.0f, MaxCd);
}

float ShieldTimeLeft(double ShieldEndTime, double Now)
{
	const double Remaining = ShieldEndTime - Now;
	return Remaining <= GTimeEpsilon ? 0.0f : static_cast<float>(Remaining);
}

float DomeTimeLeft(const FCalyxCombatDomeRep& DomeState, double Now)
{
	if (DomeState.Serial <= 0)
	{
		return 0.0f;
	}
	const double Remaining = DomeState.EndTime - Now;
	return Remaining <= GTimeEpsilon ? 0.0f : static_cast<float>(Remaining);
}

bool IsPointInsideDome(const FVector& Point, const FCalyxCombatDomeRep& DomeState, double Now)
{
	if (DomeTimeLeft(DomeState, Now) <= 0.0f)
	{
		return false;
	}
	const double RadiusCm = static_cast<double>(CalyxWeapons::Get(ECalAction::Dome).RadiusCm);
	const FVector Center(DomeState.Center);
	if (FMath::Abs(Point.Z - Center.Z) > RadiusCm)
	{
		return false;
	}
	return FVector::DistSquared2D(Point, Center) <= FMath::Square(RadiusCm);
}

float EvalStamina(const FCalyxCombatStaminaRep& StaminaState, double Now, float RegenScale)
{
	const double Dt = FMath::Max(0.0, Now - StaminaState.Timestamp);
	if (StaminaState.bDraining)
	{
		const double Drained = static_cast<double>(StaminaState.Value)
			- static_cast<double>(CalyxCombatConstants::SprintStaminaDrainPerSec) * Dt;
		return FMath::Clamp(static_cast<float>(Drained), 0.0f, CalyxCombatConstants::MaxStamina);
	}

	const double RegenDt = Dt - static_cast<double>(FMath::Max(0.0f, StaminaState.RegenDelay));
	if (RegenDt <= 0.0)
	{
		return FMath::Clamp(StaminaState.Value, 0.0f, CalyxCombatConstants::MaxStamina);
	}
	const double RegenRate = static_cast<double>(CalyxCombatConstants::StaminaRegenRatePerSec)
		* static_cast<double>(CalyxCombatStats::SafeRegenScale(RegenScale));
	const double Regened = static_cast<double>(StaminaState.Value) + RegenRate * RegenDt;
	return FMath::Clamp(static_cast<float>(Regened), 0.0f, CalyxCombatConstants::MaxStamina);
}

bool EvalExhausted(const FCalyxCombatStaminaRep& StaminaState, double Now, float RegenScale)
{
	const float Cur = EvalStamina(StaminaState, Now, RegenScale);
	if (StaminaState.bDraining)
	{
		return StaminaState.bExhausted || Cur <= 1e-4f;
	}
	if (!StaminaState.bExhausted)
	{
		return false;
	}
	return Cur + 1e-4f < CalyxCombatConstants::ExhaustedRecoveryThreshold;
}

float EvalStamina01(const FCalyxCombatStaminaRep& StaminaState, double Now, float RegenScale)
{
	if (CalyxCombatConstants::MaxStamina <= 0.0f)
	{
		return 0.0f;
	}
	return FMath::Clamp(EvalStamina(StaminaState, Now, RegenScale) / CalyxCombatConstants::MaxStamina, 0.0f, 1.0f);
}

bool CanRecoveryCancel(const FCalyxCombatActionRep& ActionState, bool bImpactResolved, double Now)
{
	const ECalAction Act = ActiveAction(ActionState, Now);
	if (Act == ECalAction::None || !bImpactResolved)
	{
		return false;
	}
	const FCalMove& Move = CalyxWeapons::Get(Act);
	const double Elapsed = Now - ActionState.StartTime;
	return Elapsed + GTimeEpsilon >= static_cast<double>(Move.RecoveryStartSec);
}

float ComputeLungeDistanceCm(
	const FVector& Origin,
	const FVector& Direction2D,
	float MaxDistanceCm,
	TConstArrayView<FCalyxLungeBlocker> Blockers)
{
	if (MaxDistanceCm <= 0.0f)
	{
		return 0.0f;
	}
	const FVector Dir = Direction2D.GetSafeNormal2D();
	if (Dir.IsNearlyZero() || Dir.ContainsNaN())
	{
		return 0.0f;
	}

	double AllowedDist = static_cast<double>(MaxDistanceCm);
	const FVector2D Dir2D(Dir.X, Dir.Y);

	for (const FCalyxLungeBlocker& Blocker : Blockers)
	{
		if (Blocker.StandoffRadiusCm <= 0.0f)
		{
			continue;
		}
		if (FMath::Abs(Blocker.Location.Z - Origin.Z) > static_cast<double>(CalyxCombatConstants::LungeMaxVerticalDeltaCm))
		{
			continue;
		}

		const FVector2D Delta(Blocker.Location.X - Origin.X, Blocker.Location.Y - Origin.Y);
		const double ForwardProj = FVector2D::DotProduct(Delta, Dir2D);
		if (ForwardProj <= 0.0)
		{
			continue;
		}

		const double Standoff = static_cast<double>(Blocker.StandoffRadiusCm);
		const double StandoffSq = Standoff * Standoff;
		const double LateralSq = FMath::Max(0.0, Delta.SizeSquared() - ForwardProj * ForwardProj);
		if (LateralSq > StandoffSq)
		{
			continue;
		}

		const double CircleBack = FMath::Sqrt(FMath::Max(0.0, StandoffSq - LateralSq));
		const double StopDist = FMath::Max(0.0, ForwardProj - CircleBack);
		AllowedDist = FMath::Min(AllowedDist, StopDist);
	}

	return FMath::Clamp(static_cast<float>(AllowedDist), 0.0f, MaxDistanceCm);
}

float ComputeLungeDurationSec(float DistanceCm)
{
	if (DistanceCm < CalyxCombatConstants::LungeMinDistanceCm || CalyxCombatConstants::LungeSpeedCmPerSec <= 0.0f)
	{
		return 0.0f;
	}
	const float MaxDur = CalyxCombatConstants::LungeMaxDistanceCm / CalyxCombatConstants::LungeSpeedCmPerSec;
	return FMath::Clamp(DistanceCm / CalyxCombatConstants::LungeSpeedCmPerSec, 0.0f, MaxDur);
}
}

// ---------------------------------------------------------------- FCalyxCombatSim

void FCalyxCombatSim::Reset(double Now)
{
	ActionState.Action = ECalAction::None;
	ActionState.StartTime = GInactiveTimestamp;
	ActionState.Duration = 0.0f;
	ActionState.bEmpowered = false;

	SwapState.StartTime = GInactiveTimestamp;

	StanceState = FCalyxCombatStanceRep();

	DomeState.Center = FVector::ZeroVector;
	DomeState.EndTime = GInactiveTimestamp;

	StaminaState.Value = CalyxCombatConstants::MaxStamina;
	StaminaState.Timestamp = Now;
	StaminaState.RegenDelay = 0.0f;
	StaminaState.bDraining = false;
	StaminaState.bExhausted = false;

	Cooldowns.Reset();
	ShieldEndTime = GInactiveTimestamp;
	ChargeValue = 0;
	ComboStepIndex = 0;

	bImpactResolved = false;
	bPrimaryHeld = false;
	bSecondaryHeld = false;
	ComboExpireTime = GInactiveTimestamp;
	LastRegenScale = 1.0f;
	Buffered.Clear();
}

void FCalyxCombatSim::PrimaryPressed(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	AdvanceTimersAndImpact(Ctx, OutEvents);
	if (!Ctx.bCanAct)
	{
		return;
	}

	bPrimaryHeld = true;
	if (Ctx.Weapon == ECalyxWeapon::Bow && CalyxCombatQuery::IsDrawing(StanceState, ActionState, SwapState, Ctx.Weapon, Ctx.Now))
	{
		return;
	}
	if (!Ctx.bDodging && CanStartPrimary(Ctx.Now, Ctx.Weapon))
	{
		Buffered.Clear();
		StartPrimary(Ctx, false, OutEvents);
	}
	else
	{
		Buffered.Kind = ECalyxBufferedKind::Primary;
		Buffered.SkillSlot = -1;
		Buffered.ExpireTime = Ctx.Now + static_cast<double>(CalyxWeapons::Timing().InputBufferSec);
		Buffered.bQuickRelease = false;
	}
}

void FCalyxCombatSim::PrimaryReleased(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	AdvanceTimersAndImpact(Ctx, OutEvents);
	bPrimaryHeld = false;
	if (!Ctx.bCanAct || Ctx.Weapon != ECalyxWeapon::Bow)
	{
		return;
	}

	if (!Ctx.bDodging && CalyxCombatQuery::IsDrawing(StanceState, ActionState, SwapState, Ctx.Weapon, Ctx.Now))
	{
		LooseBowArrow(Ctx, OutEvents);
	}
	else if (Buffered.Kind == ECalyxBufferedKind::Primary)
	{
		Buffered.bQuickRelease = true;
	}
}

void FCalyxCombatSim::SkillPressed(int32 Slot, const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	AdvanceTimersAndImpact(Ctx, OutEvents);
	if (!Ctx.bCanAct || Slot < 0 || Slot >= CalyxWeapons::SkillSlotCount)
	{
		return;
	}

	const bool bBow = (Ctx.Weapon == ECalyxWeapon::Bow);
	if (!Ctx.IsSkillAllowed(bBow, Slot))
	{
		return;
	}
	const ECalAction SkillAction = CalyxWeapons::Skill(bBow, Slot);
	if (SkillAction == ECalAction::None)
	{
		return;
	}

	const float CdLeft = CalyxCombatQuery::CooldownLeft(Cooldowns, SkillAction, Ctx.Now, Ctx.CooldownScale);
	const float BufferWindow = CalyxWeapons::Timing().InputBufferSec;

	if (!Ctx.bDodging && CanStartSkill(Ctx.Now) && CdLeft <= 0.0f)
	{
		Buffered.Clear();
		StartSkill(Slot, Ctx, OutEvents);
	}
	else if (CdLeft <= BufferWindow + static_cast<float>(GTimeEpsilon))
	{
		Buffered.Kind = ECalyxBufferedKind::Skill;
		Buffered.SkillSlot = Slot;
		Buffered.ExpireTime = Ctx.Now + static_cast<double>(BufferWindow);
		Buffered.bQuickRelease = false;
	}
}

void FCalyxCombatSim::Guard(bool bHeld, const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	AdvanceTimersAndImpact(Ctx, OutEvents);
	if (!bHeld)
	{
		bSecondaryHeld = false;
		if (Buffered.Kind == ECalyxBufferedKind::Guard)
		{
			Buffered.Clear();
		}
		if (StanceState.bGuarding || StanceState.bAiming)
		{
			StanceState.bGuarding = false;
			StanceState.bAiming = false;
			OutEvents.bStateChanged = true;
		}
		return;
	}

	if (!Ctx.bCanAct)
	{
		return;
	}

	bSecondaryHeld = true;
	const bool bSwapping = CalyxCombatQuery::IsSwapping(SwapState, Ctx.Now);
	const bool bActiveMove = CalyxCombatQuery::ActiveAction(ActionState, Ctx.Now) != ECalAction::None;

	if (Ctx.Weapon == ECalyxWeapon::Bow)
	{
		if (!bSwapping && !Ctx.bDodging)
		{
			if (!StanceState.bAiming)
			{
				StanceState.bAiming = true;
				OutEvents.bStateChanged = true;
			}
		}
		else
		{
			Buffered.Kind = ECalyxBufferedKind::Guard;
			Buffered.SkillSlot = -1;
			Buffered.ExpireTime = Ctx.Now + static_cast<double>(CalyxWeapons::Timing().InputBufferSec);
			Buffered.bQuickRelease = false;
		}
		return;
	}

	// Spear Kinetic Guard
	if (!bSwapping && !bActiveMove && !Ctx.bDodging)
	{
		Buffered.Clear();
		if (!StanceState.bGuarding)
		{
			EnterGuard(Ctx.Now, OutEvents);
		}
	}
	else
	{
		Buffered.Kind = ECalyxBufferedKind::Guard;
		Buffered.SkillSlot = -1;
		Buffered.ExpireTime = Ctx.Now + static_cast<double>(CalyxWeapons::Timing().InputBufferSec);
		Buffered.bQuickRelease = false;
	}
}

void FCalyxCombatSim::RequestSwap(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	AdvanceTimersAndImpact(Ctx, OutEvents);
	if (!Ctx.bCanAct)
	{
		return;
	}

	// Swap timer can advance during a dodge roll; attacks/skills still wait for landing.
	if (CanStartSwap(Ctx.Now))
	{
		Buffered.Clear();
		StartSwap(Ctx, OutEvents);
	}
	else
	{
		Buffered.Kind = ECalyxBufferedKind::Swap;
		Buffered.SkillSlot = -1;
		Buffered.ExpireTime = Ctx.Now + static_cast<double>(CalyxWeapons::Timing().InputBufferSec);
		Buffered.bQuickRelease = false;
	}
}

void FCalyxCombatSim::CancelInput(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	AdvanceTimersAndImpact(Ctx, OutEvents);
	bPrimaryHeld = false;
	bSecondaryHeld = false;
	Buffered.Clear();

	if (StanceState.bDrawing || StanceState.bGuarding || StanceState.bAiming)
	{
		StanceState.bDrawing = false;
		StanceState.bGuarding = false;
		StanceState.bAiming = false;
		OutEvents.bStateChanged = true;
	}
}

void FCalyxCombatSim::Tick(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	AdvanceTimersAndImpact(Ctx, OutEvents);

	if (Ctx.bCanAct)
	{
		if (Ctx.bDodging)
		{
			// Ensure dodge roll suppresses aim/draw/guard and cancels recovery if active.
			if (StanceState.bDrawing || StanceState.bGuarding || StanceState.bAiming)
			{
				StanceState.bDrawing = false;
				StanceState.bGuarding = false;
				StanceState.bAiming = false;
				OutEvents.bStateChanged = true;
			}
			if (ActionState.Action != ECalAction::None && CanCancelRecovery(Ctx.Now))
			{
				EnterIdle(Ctx.Weapon, false, OutEvents);
			}
		}
		else
		{
			TryConsumeBuffer(Ctx, OutEvents);
			// Re-evaluate weapon in case TryConsumeBuffer committed a swap on this tick.
			FCalyxCombatContext PostCtx = Ctx;
			if (OutEvents.bCommitSwap)
			{
				PostCtx.Weapon = OutEvents.NewWeapon;
			}
			ResumeHeldSecondary(PostCtx, OutEvents);
		}
	}

	UpdateStaminaState(Ctx, OutEvents);
}

void FCalyxCombatSim::OnDodge(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	AdvanceTimersAndImpact(Ctx, OutEvents);

	// Spend roll stamina and start regen delay (stops sprint drain during roll).
	const float CurStamina = CalyxCombatQuery::EvalStamina(StaminaState, Ctx.Now, LastRegenScale);
	const float NextStamina = FMath::Max(0.0f, CurStamina - CalyxCombatConstants::RollStaminaCost);
	const bool bNowExhausted = (NextStamina <= 1e-4f);

	StaminaState.Value = NextStamina;
	StaminaState.Timestamp = Ctx.Now;
	StaminaState.RegenDelay = CalyxCombatConstants::StaminaRegenDelaySec;
	StaminaState.bDraining = false;
	StaminaState.bExhausted = bNowExhausted;
	OutEvents.bStateChanged = true;

	// Cancel draw, guard, aim, and recovery-phase actions; never cancel swap or active windup.
	if (StanceState.bDrawing || StanceState.bGuarding || StanceState.bAiming)
	{
		StanceState.bDrawing = false;
		StanceState.bGuarding = false;
		StanceState.bAiming = false;
	}
	if (ActionState.Action != ECalAction::None && CanCancelRecovery(Ctx.Now))
	{
		EnterIdle(Ctx.Weapon, false, OutEvents);
	}
}

int32 FCalyxCombatSim::Mitigate(int32 Damage, double Now, ECalyxWeapon Weapon, bool bInsideAnyActiveDome, bool& bOutStateChanged, float DamageTakenScale)
{
	bOutStateChanged = false;
	if (Damage <= 0)
	{
		return 0;
	}

	const bool bGuarding = CalyxCombatQuery::IsGuarding(StanceState, ActionState, SwapState, Weapon, Now);
	const bool bOwnShield = CalyxCombatQuery::ShieldTimeLeft(ShieldEndTime, Now) > 0.0f;

	if (bOwnShield || bInsideAnyActiveDome)
	{
		if (bGuarding && GainCharge(CalyxWeapons::Spear().Guard.BlockChargeGain))
		{
			bOutStateChanged = true;
		}
		return 0;
	}

	if (bGuarding && GainCharge(CalyxWeapons::Spear().Guard.BlockChargeGain))
	{
		bOutStateChanged = true;
	}

	return CalyxCombatStats::ApplyDamageTaken(Damage, DamageTakenScale, bGuarding);
}

bool FCalyxCombatSim::GainCharge(int32 Amount)
{
	if (Amount <= 0)
	{
		return false;
	}
	const uint8 Next = static_cast<uint8>(FMath::Clamp(static_cast<int32>(ChargeValue) + Amount, 0, CalyxWeapons::MaxCharge));
	if (Next == ChargeValue)
	{
		return false;
	}
	ChargeValue = Next;
	return true;
}

bool FCalyxCombatSim::CanSprint(double Now, ECalyxWeapon Weapon, float RegenScale) const
{
	return !CalyxCombatQuery::EvalExhausted(StaminaState, Now, RegenScale)
		&& CalyxCombatQuery::EvalStamina(StaminaState, Now, RegenScale) > 0.0f
		&& !CalyxCombatQuery::IsGuarding(StanceState, ActionState, SwapState, Weapon, Now)
		&& !CalyxCombatQuery::IsDrawing(StanceState, ActionState, SwapState, Weapon, Now)
		&& !CalyxCombatQuery::IsZoomAiming(StanceState, SwapState, Weapon, Now);
}

bool FCalyxCombatSim::CanDodge(const FCalyxCombatContext& Ctx) const
{
	if (!Ctx.bCanAct || Ctx.bDodging)
	{
		return false;
	}
	if (CalyxCombatQuery::EvalExhausted(StaminaState, Ctx.Now, Ctx.RegenScale))
	{
		return false;
	}
	if (CalyxCombatQuery::EvalStamina(StaminaState, Ctx.Now, Ctx.RegenScale) + 1e-4f < CalyxCombatConstants::RollStaminaCost)
	{
		return false;
	}
	// Allowed in idle, draw, guard, swap (swap keeps ticking during roll), or move recovery.
	if (CalyxCombatQuery::ActiveAction(ActionState, Ctx.Now) != ECalAction::None)
	{
		return CanCancelRecovery(Ctx.Now);
	}
	return true;
}

bool FCalyxCombatSim::CanCancelRecovery(double Now) const
{
	return CalyxCombatQuery::CanRecoveryCancel(ActionState, bImpactResolved, Now);
}

void FCalyxCombatSim::SyncRegenScale(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	const float NextRegen = CalyxCombatStats::SafeRegenScale(Ctx.RegenScale);
	if (FMath::IsNearlyEqual(NextRegen, LastRegenScale, 1e-4f))
	{
		return;
	}

	if (!StaminaState.bDraining)
	{
		const float Cur = CalyxCombatQuery::EvalStamina(StaminaState, Ctx.Now, LastRegenScale);
		const bool bExh = CalyxCombatQuery::EvalExhausted(StaminaState, Ctx.Now, LastRegenScale);
		if (Cur < CalyxCombatConstants::MaxStamina - 1e-4f || StaminaState.bExhausted)
		{
			const float Elapsed = static_cast<float>(FMath::Max(0.0, Ctx.Now - StaminaState.Timestamp));
			const float RemainingDelay = FMath::Max(0.0f, StaminaState.RegenDelay - Elapsed);
			StaminaState.Value = Cur;
			StaminaState.Timestamp = Ctx.Now;
			StaminaState.RegenDelay = RemainingDelay;
			StaminaState.bDraining = false;
			StaminaState.bExhausted = bExh;
			OutEvents.bStateChanged = true;
		}
	}

	LastRegenScale = NextRegen;
}

void FCalyxCombatSim::AdvanceTimersAndImpact(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	SyncRegenScale(Ctx, OutEvents);

	if (!Ctx.bCanAct)
	{
		bPrimaryHeld = false;
		bSecondaryHeld = false;
		Buffered.Clear();
		if (ActionState.Action != ECalAction::None || ActionState.Duration > 0.0f)
		{
			if (ActionState.Action == ECalAction::Lunge)
			{
				OutEvents.bCancelLungeMotion = true;
			}
			ActionState.Action = ECalAction::None;
			ActionState.Duration = 0.0f;
			ActionState.bEmpowered = false;
			bImpactResolved = false;
			OutEvents.bStateChanged = true;
		}
		if (StanceState.bDrawing || StanceState.bGuarding || StanceState.bAiming)
		{
			StanceState.bDrawing = false;
			StanceState.bGuarding = false;
			StanceState.bAiming = false;
			OutEvents.bStateChanged = true;
		}
		if (ComboStepIndex != 0)
		{
			ComboStepIndex = 0;
			ComboExpireTime = GInactiveTimestamp;
			OutEvents.bStateChanged = true;
		}
		if (StaminaState.bDraining)
		{
			SnapshotStaminaAt(Ctx.Now, false, CalyxCombatConstants::StaminaRegenDelaySec, LastRegenScale);
			OutEvents.bStopSprint = true;
			OutEvents.bStateChanged = true;
		}
		return;
	}

	// Expire combo chain window.
	if (ComboStepIndex != 0 && Ctx.Now + GTimeEpsilon >= ComboExpireTime)
	{
		ComboStepIndex = 0;
		ComboExpireTime = GInactiveTimestamp;
		OutEvents.bStateChanged = true;
	}

	// Resolve delayed melee impact before checking action completion so hitches never skip impact.
	if (ActionState.Action != ECalAction::None && ActionState.Duration > 0.0f)
	{
		const double Elapsed = Ctx.Now - ActionState.StartTime;
		const FCalMove& Move = CalyxWeapons::Get(ActionState.Action);

		if (!bImpactResolved && Move.WindupSec > 0.0f && Elapsed + GTimeEpsilon >= static_cast<double>(Move.WindupSec))
		{
			ResolvePendingImpact(Ctx, OutEvents);
		}

		if (Elapsed + GTimeEpsilon >= static_cast<double>(ActionState.Duration))
		{
			const ECalAction Finished = ActionState.Action;
			ActionState.Action = ECalAction::None;
			ActionState.Duration = 0.0f;
			ActionState.bEmpowered = false;
			bImpactResolved = false;
			if (Finished == ECalAction::Thrust3)
			{
				ComboStepIndex = 0;
				ComboExpireTime = GInactiveTimestamp;
			}
			OutEvents.bStateChanged = true;
		}
	}

	// Expire stale 180 ms input buffer.
	if (Buffered.IsSet() && Ctx.Now > Buffered.ExpireTime + GTimeEpsilon)
	{
		Buffered.Clear();
	}
}

void FCalyxCombatSim::ResolvePendingImpact(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	bImpactResolved = true;
	const ECalAction Act = ActionState.Action;
	const FCalMove& Move = CalyxWeapons::Get(Act);
	bool bEmpowered = false;

	if (Act == ECalAction::Taunt)
	{
		ShieldEndTime = FMath::Max(ShieldEndTime, Ctx.Now + static_cast<double>(Move.ShieldSec));
		GainCharge(Move.ChargeGain);
		OutEvents.bStateChanged = true;
	}
	else if (Act == ECalAction::Slam)
	{
		if (Move.EmpoweredChargeCost > 0 && static_cast<int32>(ChargeValue) >= Move.EmpoweredChargeCost)
		{
			ChargeValue = static_cast<uint8>(static_cast<int32>(ChargeValue) - Move.EmpoweredChargeCost);
			bEmpowered = true;
		}
		ActionState.bEmpowered = bEmpowered;
		OutEvents.bStateChanged = true;
	}
	else if (Act == ECalAction::Dome)
	{
		DomeState.Serial += 1;
		DomeState.Center = Ctx.OwnerLocation;
		DomeState.EndTime = Ctx.Now + static_cast<double>(Move.FieldDurationSec);
		OutEvents.bStateChanged = true;
	}

	OutEvents.ResolvedMoves.Add(FCalyxResolveMoveEvent{ Act, 0.0f, bEmpowered });
}

void FCalyxCombatSim::TryConsumeBuffer(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	if (!Buffered.IsSet())
	{
		return;
	}
	if (Ctx.Now > Buffered.ExpireTime + GTimeEpsilon)
	{
		Buffered.Clear();
		return;
	}

	switch (Buffered.Kind)
	{
	case ECalyxBufferedKind::Primary:
		if (CanStartPrimary(Ctx.Now, Ctx.Weapon))
		{
			const bool bQuick = Buffered.bQuickRelease;
			Buffered.Clear();
			StartPrimary(Ctx, bQuick, OutEvents);
		}
		break;

	case ECalyxBufferedKind::Swap:
		if (CanStartSwap(Ctx.Now))
		{
			Buffered.Clear();
			StartSwap(Ctx, OutEvents);
		}
		break;

	case ECalyxBufferedKind::Skill:
	{
		const int32 Slot = Buffered.SkillSlot;
		const bool bBow = (Ctx.Weapon == ECalyxWeapon::Bow);
		if (!Ctx.IsSkillAllowed(bBow, Slot))
		{
			Buffered.Clear();
			break;
		}
		const ECalAction SkillAction = CalyxWeapons::Skill(bBow, Slot);
		if (SkillAction != ECalAction::None
			&& CanStartSkill(Ctx.Now)
			&& CalyxCombatQuery::CooldownLeft(Cooldowns, SkillAction, Ctx.Now, Ctx.CooldownScale) <= 0.0f)
		{
			Buffered.Clear();
			StartSkill(Slot, Ctx, OutEvents);
		}
		break;
	}

	case ECalyxBufferedKind::Guard:
	{
		const bool bSwapping = CalyxCombatQuery::IsSwapping(SwapState, Ctx.Now);
		const bool bActiveMove = CalyxCombatQuery::ActiveAction(ActionState, Ctx.Now) != ECalAction::None;
		if (!bSecondaryHeld)
		{
			Buffered.Clear();
		}
		else if (Ctx.Weapon == ECalyxWeapon::Bow && !bSwapping)
		{
			Buffered.Clear();
			if (!StanceState.bAiming)
			{
				StanceState.bAiming = true;
				OutEvents.bStateChanged = true;
			}
		}
		else if (Ctx.Weapon == ECalyxWeapon::Spear && !bSwapping && !bActiveMove)
		{
			Buffered.Clear();
			if (!StanceState.bGuarding)
			{
				EnterGuard(Ctx.Now, OutEvents);
			}
		}
		break;
	}

	default:
		Buffered.Clear();
		break;
	}
}

void FCalyxCombatSim::ResumeHeldSecondary(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	if (!bSecondaryHeld)
	{
		return;
	}
	if (CalyxCombatQuery::IsSwapping(SwapState, Ctx.Now))
	{
		return;
	}

	if (Ctx.Weapon == ECalyxWeapon::Bow)
	{
		if (!StanceState.bAiming)
		{
			StanceState.bAiming = true;
			OutEvents.bStateChanged = true;
		}
		return;
	}

	// Spear: raise guard whenever idle.
	if (CalyxCombatQuery::ActiveAction(ActionState, Ctx.Now) == ECalAction::None && !StanceState.bGuarding)
	{
		EnterGuard(Ctx.Now, OutEvents);
	}
}

void FCalyxCombatSim::UpdateStaminaState(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	const float CurStamina = CalyxCombatQuery::EvalStamina(StaminaState, Ctx.Now, LastRegenScale);
	const bool bCurExhausted = CalyxCombatQuery::EvalExhausted(StaminaState, Ctx.Now, LastRegenScale);
	const bool bCanSprintNow = Ctx.bCanAct && !Ctx.bDodging && CanSprint(Ctx.Now, Ctx.Weapon, LastRegenScale);
	const bool bWantDrain = bCanSprintNow && Ctx.bSprintingMoving;

	if (StaminaState.bDraining)
	{
		if (!bWantDrain)
		{
			const bool bHitZero = (CurStamina <= 1e-4f);
			StaminaState.Value = bHitZero ? 0.0f : CurStamina;
			StaminaState.Timestamp = Ctx.Now;
			StaminaState.RegenDelay = CalyxCombatConstants::StaminaRegenDelaySec;
			StaminaState.bDraining = false;
			StaminaState.bExhausted = bHitZero ? true : bCurExhausted;
			if (bHitZero || (Ctx.bSprintingMoving && !Ctx.bDodging))
			{
				OutEvents.bStopSprint = true;
			}
			OutEvents.bStateChanged = true;
		}
	}
	else
	{
		if (bWantDrain)
		{
			StaminaState.Value = CurStamina;
			StaminaState.Timestamp = Ctx.Now;
			StaminaState.RegenDelay = CalyxCombatConstants::StaminaRegenDelaySec;
			StaminaState.bDraining = true;
			StaminaState.bExhausted = false;
			OutEvents.bStateChanged = true;
		}
		else if (Ctx.bSprintingMoving && !Ctx.bDodging && !bCanSprintNow)
		{
			OutEvents.bStopSprint = true;
		}
	}
}

void FCalyxCombatSim::SnapshotStaminaAt(double Now, bool bNewDraining, float NewRegenDelay, float RegenScale)
{
	const float Cur = CalyxCombatQuery::EvalStamina(StaminaState, Now, RegenScale);
	const bool bExh = CalyxCombatQuery::EvalExhausted(StaminaState, Now, RegenScale);
	StaminaState.Value = Cur;
	StaminaState.Timestamp = Now;
	StaminaState.RegenDelay = NewRegenDelay;
	StaminaState.bDraining = bNewDraining;
	StaminaState.bExhausted = bExh;
}

bool FCalyxCombatSim::CanStartPrimary(double Now, ECalyxWeapon Weapon) const
{
	if (CalyxCombatQuery::IsSwapping(SwapState, Now))
	{
		return false;
	}
	const ECalAction Act = CalyxCombatQuery::ActiveAction(ActionState, Now);
	if (Act == ECalAction::None)
	{
		// Cannot start another bow draw while already drawing.
		return !(Weapon == ECalyxWeapon::Bow && StanceState.bDrawing);
	}
	if (Weapon == ECalyxWeapon::Spear && (Act == ECalAction::Thrust1 || Act == ECalAction::Thrust2))
	{
		const FCalMove& Move = CalyxWeapons::Get(Act);
		const double Elapsed = Now - ActionState.StartTime;
		return Elapsed + GTimeEpsilon >= static_cast<double>(Move.ChainSec);
	}
	return false;
}

bool FCalyxCombatSim::CanStartSwap(double Now) const
{
	return !CalyxCombatQuery::IsSwapping(SwapState, Now)
		&& CalyxCombatQuery::ActiveAction(ActionState, Now) == ECalAction::None;
}

bool FCalyxCombatSim::CanStartSkill(double Now) const
{
	return !CalyxCombatQuery::IsSwapping(SwapState, Now)
		&& CalyxCombatQuery::ActiveAction(ActionState, Now) == ECalAction::None;
}

void FCalyxCombatSim::EnterIdle(ECalyxWeapon Weapon, bool bKeepBowAim, FCalyxCombatStepEvents& OutEvents)
{
	ActionState.Action = ECalAction::None;
	ActionState.Duration = 0.0f;
	ActionState.bEmpowered = false;
	bImpactResolved = false;

	StanceState.bDrawing = false;
	StanceState.bGuarding = false;
	StanceState.bAiming = (Weapon == ECalyxWeapon::Bow && bKeepBowAim && bSecondaryHeld);
	OutEvents.bStateChanged = true;
}

void FCalyxCombatSim::EnterGuard(double Now, FCalyxCombatStepEvents& OutEvents)
{
	StanceState.bDrawing = false;
	StanceState.bGuarding = true;
	StanceState.GuardStartTime = Now;
	StanceState.bAiming = true;
	OutEvents.bStateChanged = true;
}

void FCalyxCombatSim::StartPrimary(const FCalyxCombatContext& Ctx, bool bQuickRelease, FCalyxCombatStepEvents& OutEvents)
{
	if (Ctx.Weapon == ECalyxWeapon::Spear)
	{
		const int32 Idx = static_cast<int32>(ComboStepIndex) % CalyxWeapons::ComboCount;
		const ECalAction StepAction = CalyxWeapons::ComboStep(Idx);
		const FCalMove& Move = CalyxWeapons::Get(StepAction);

		StanceState.bDrawing = false;
		StanceState.bGuarding = false;
		StanceState.bAiming = false;

		ActionState.Serial += 1;
		ActionState.Action = StepAction;
		ActionState.StartTime = Ctx.Now;
		ActionState.Duration = Move.DurationSec;
		ActionState.bEmpowered = false;
		bImpactResolved = false;

		ComboStepIndex = static_cast<uint8>((Idx + 1) % CalyxWeapons::ComboCount);
		ComboExpireTime = Ctx.Now + static_cast<double>(Move.DurationSec) + static_cast<double>(CalyxWeapons::Spear().ComboResetSec);

		OutEvents.PoseAction = StepAction;
		OutEvents.bStateChanged = true;
		return;
	}

	// Hunter Bow draw
	StanceState.bDrawing = true;
	StanceState.DrawStartTime = Ctx.Now;
	StanceState.bGuarding = false;
	StanceState.bAiming = bSecondaryHeld;
	OutEvents.bStateChanged = true;

	if (bQuickRelease)
	{
		LooseBowArrow(Ctx, OutEvents);
	}
}

void FCalyxCombatSim::LooseBowArrow(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	const float RawDraw = CalyxCombatQuery::Draw01(StanceState, ActionState, SwapState, ECalyxWeapon::Bow, Ctx.Now);
	const float DrawAlpha = FMath::Clamp(FMath::Max(CalyxWeapons::Draw().MinTapDraw, RawDraw), 0.0f, 1.0f);
	const FCalMove& Move = CalyxWeapons::Get(ECalAction::Arrow);

	StanceState.bDrawing = false;
	StanceState.bGuarding = false;
	StanceState.bAiming = bSecondaryHeld;

	ActionState.Serial += 1;
	ActionState.Action = ECalAction::Arrow;
	ActionState.StartTime = Ctx.Now;
	ActionState.Duration = Move.DurationSec;
	ActionState.bEmpowered = false;
	bImpactResolved = true;

	OutEvents.PoseAction = ECalAction::Arrow;
	OutEvents.ResolvedMoves.Add(FCalyxResolveMoveEvent{ ECalAction::Arrow, DrawAlpha, false });
	OutEvents.bStateChanged = true;
}

void FCalyxCombatSim::StartSwap(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	const ECalyxWeapon NewWeapon = (Ctx.Weapon == ECalyxWeapon::Spear) ? ECalyxWeapon::Bow : ECalyxWeapon::Spear;

	StanceState.bDrawing = false;
	StanceState.bGuarding = false;
	StanceState.bAiming = false;

	ComboStepIndex = 0;
	ComboExpireTime = GInactiveTimestamp;

	SwapState.Serial += 1;
	SwapState.StartTime = Ctx.Now;
	SwapState.TargetWeapon = NewWeapon;

	OutEvents.bCommitSwap = true;
	OutEvents.NewWeapon = NewWeapon;
	OutEvents.bStateChanged = true;
}

void FCalyxCombatSim::StartSkill(int32 Slot, const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	const bool bBow = (Ctx.Weapon == ECalyxWeapon::Bow);
	if (!Ctx.IsSkillAllowed(bBow, Slot))
	{
		return;
	}
	const ECalAction SkillAction = CalyxWeapons::Skill(bBow, Slot);
	if (SkillAction == ECalAction::None)
	{
		return;
	}
	const FCalMove& Move = CalyxWeapons::Get(SkillAction);

	const float EffectiveCd = CalyxCombatQuery::ScaledCooldownSec(SkillAction, Ctx.CooldownScale);
	Cooldowns.SetEndTime(SkillAction, Ctx.Now + static_cast<double>(EffectiveCd));
	ComboStepIndex = 0;
	ComboExpireTime = GInactiveTimestamp;

	StanceState.bDrawing = false;
	StanceState.bGuarding = false;
	StanceState.bAiming = bBow && bSecondaryHeld;

	ActionState.Serial += 1;
	ActionState.Action = SkillAction;
	ActionState.StartTime = Ctx.Now;
	ActionState.Duration = Move.DurationSec;
	ActionState.bEmpowered = (SkillAction == ECalAction::Slam
		&& Move.EmpoweredChargeCost > 0
		&& static_cast<int32>(ChargeValue) >= Move.EmpoweredChargeCost);

	OutEvents.PoseAction = SkillAction;
	OutEvents.bStateChanged = true;

	if (SkillAction == ECalAction::Lunge && Ctx.bGrounded && !Ctx.bDodging)
	{
		const FVector Dir2D = Ctx.AimDirection2D.GetSafeNormal2D();
		if (!Dir2D.IsNearlyZero() && !Dir2D.ContainsNaN())
		{
			OutEvents.bStartLunge = true;
			OutEvents.LungeDirection = Dir2D;
		}
	}

	if (Move.WindupSec <= 0.0f)
	{
		bImpactResolved = true;
		OutEvents.ResolvedMoves.Add(FCalyxResolveMoveEvent{ SkillAction, 0.0f, false });
	}
	else
	{
		bImpactResolved = false;
	}
}

// ---------------------------------------------------------------- UCalyxCombatComponent

UCalyxCombatComponent::UCalyxCombatComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	SetIsReplicatedByDefault(true);
}

void UCalyxCombatComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UCalyxCombatComponent, ActionState);
	DOREPLIFETIME(UCalyxCombatComponent, SwapState);
	DOREPLIFETIME(UCalyxCombatComponent, StanceState);
	DOREPLIFETIME(UCalyxCombatComponent, DomeState);
	DOREPLIFETIME_CONDITION(UCalyxCombatComponent, LungeState, COND_OwnerOnly);
	DOREPLIFETIME(UCalyxCombatComponent, ShieldEndTime);
	DOREPLIFETIME(UCalyxCombatComponent, ChargeValue);
	DOREPLIFETIME_CONDITION(UCalyxCombatComponent, RepComboIndex, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxCombatComponent, Cooldowns, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxCombatComponent, StaminaState, COND_OwnerOnly);
}

void UCalyxCombatComponent::BeginPlay()
{
	Super::BeginPlay();

	const double Now = GetClockTime();
	if (HasOwnerAuthority())
	{
		Sim.Reset(Now);
		PushReplicatedFromSim();
		LastPoseSerial = ActionState.Serial;
		LastLungeSerial = LungeState.Serial;
	}
	else
	{
		// Prevent stale actions from an earlier fight from replaying CombatPose on initial replication.
		if (ActionState.Serial != 0 && ActionState.Serial != LastPoseSerial)
		{
			if (ActionState.Action == ECalAction::None
				|| ActionState.Duration <= 0.0f
				|| Now >= ActionState.StartTime + static_cast<double>(ActionState.Duration) + CalyxCombatConstants::RemotePoseArrivalGraceSec)
			{
				LastPoseSerial = ActionState.Serial;
			}
		}
		if (LungeState.Serial != 0 && LungeState.Serial != LastLungeSerial)
		{
			if (LungeState.Duration <= 0.0f
				|| Now >= LungeState.StartTime + static_cast<double>(LungeState.Duration) + CalyxCombatConstants::RemotePoseArrivalGraceSec)
			{
				LastLungeSerial = LungeState.Serial;
			}
		}
	}
}

void UCalyxCombatComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (HasOwnerAuthority())
	{
		FCalyxCombatStepEvents Events;
		Sim.Tick(BuildContext(), Events);
		FlushStepEvents(Events);
		return;
	}

	// Lightweight local sprint clamp when owning client runs out of stamina (zero RPC when idle/non-sprinting).
	if (IsOwnerLocallyControlled())
	{
		if (ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner()))
		{
			if (OwnerChar->bSprinting && !CanSprint())
			{
				OwnerChar->SetSprinting(false);
			}
		}
	}
}

// ---- Player intent API ----

void UCalyxCombatComponent::PrimaryPressed()
{
	if (HasOwnerAuthority())
	{
		FCalyxCombatStepEvents Events;
		Sim.PrimaryPressed(BuildContext(), Events);
		FlushStepEvents(Events);
		return;
	}
	if (IsOwnerLocallyControlled())
	{
		bLocalPrimarySent = true;
		ServerPrimaryPressed();
	}
}

void UCalyxCombatComponent::PrimaryReleased()
{
	if (HasOwnerAuthority())
	{
		FCalyxCombatStepEvents Events;
		Sim.PrimaryReleased(BuildContext(), Events);
		FlushStepEvents(Events);
		return;
	}
	if (IsOwnerLocallyControlled() && (bLocalPrimarySent || IsDrawing()))
	{
		bLocalPrimarySent = false;
		ServerPrimaryReleased();
	}
}

void UCalyxCombatComponent::SkillPressed(int32 Slot)
{
	if (Slot < 0 || Slot >= CalyxWeapons::SkillSlotCount)
	{
		return;
	}
	if (HasOwnerAuthority())
	{
		FCalyxCombatStepEvents Events;
		Sim.SkillPressed(Slot, BuildContext(), Events);
		FlushStepEvents(Events);
		return;
	}
	if (IsOwnerLocallyControlled())
	{
		ServerSkillPressed(Slot);
	}
}

void UCalyxCombatComponent::Guard(bool bHeld)
{
	if (HasOwnerAuthority())
	{
		FCalyxCombatStepEvents Events;
		Sim.Guard(bHeld, BuildContext(), Events);
		FlushStepEvents(Events);
		return;
	}
	if (IsOwnerLocallyControlled())
	{
		if (bHeld == bLocalGuardSent)
		{
			return;
		}
		bLocalGuardSent = bHeld;
		ServerGuard(bHeld);
	}
}

void UCalyxCombatComponent::RequestSwap()
{
	if (HasOwnerAuthority())
	{
		FCalyxCombatStepEvents Events;
		Sim.RequestSwap(BuildContext(), Events);
		FlushStepEvents(Events);
		return;
	}
	if (IsOwnerLocallyControlled())
	{
		ServerRequestSwap();
	}
}

void UCalyxCombatComponent::CancelInput()
{
	if (HasOwnerAuthority())
	{
		FCalyxCombatStepEvents Events;
		Sim.CancelInput(BuildContext(), Events);
		FlushStepEvents(Events);
		return;
	}
	if (IsOwnerLocallyControlled())
	{
		bLocalPrimarySent = false;
		bLocalGuardSent = false;
		ServerCancelInput();
	}
}

// ---- Movement & authority integration API ----

bool UCalyxCombatComponent::CanSprint() const
{
	const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	if (OwnerChar && (!OwnerChar->CanAct() || !CalyxCombatStats::AllowsPlay(OwnerChar)))
	{
		return false;
	}
	const double Now = GetClockTime();
	const ECalyxWeapon Weapon = CurrentWeapon();
	const float RegenScale = CurrentRegenScale();
	return !CalyxCombatQuery::EvalExhausted(StaminaState, Now, RegenScale)
		&& CalyxCombatQuery::EvalStamina(StaminaState, Now, RegenScale) > 0.0f
		&& !CalyxCombatQuery::IsGuarding(StanceState, ActionState, SwapState, Weapon, Now)
		&& !CalyxCombatQuery::IsDrawing(StanceState, ActionState, SwapState, Weapon, Now)
		&& !CalyxCombatQuery::IsZoomAiming(StanceState, SwapState, Weapon, Now);
}

bool UCalyxCombatComponent::CanDodge() const
{
	const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	if (OwnerChar && (!OwnerChar->CanAct() || !CalyxCombatStats::AllowsPlay(OwnerChar) || OwnerChar->IsDodging()))
	{
		return false;
	}
	const double Now = GetClockTime();
	const float RegenScale = CurrentRegenScale();
	if (CalyxCombatQuery::EvalExhausted(StaminaState, Now, RegenScale))
	{
		return false;
	}
	if (CalyxCombatQuery::EvalStamina(StaminaState, Now, RegenScale) + 1e-4f < CalyxCombatConstants::RollStaminaCost)
	{
		return false;
	}
	if (CalyxCombatQuery::ActiveAction(ActionState, Now) != ECalAction::None)
	{
		return CanCancelRecovery();
	}
	return true;
}

void UCalyxCombatComponent::OnDodge()
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	FCalyxCombatStepEvents Events;
	Sim.OnDodge(BuildContext(), Events);
	FlushStepEvents(Events);
}

int32 UCalyxCombatComponent::Mitigate(int32 Damage)
{
	if (Damage <= 0)
	{
		return 0;
	}
	const double Now = GetClockTime();
	const ECalyxWeapon Weapon = CurrentWeapon();
	const bool bInDome = IsInsideAnyDome();
	const float DamageTakenScale = CurrentDamageTakenScale();

	if (!HasOwnerAuthority())
	{
		// Read-only fallback if queried outside authority (never mutates charge).
		if (ShieldTimeLeft() > 0.0f || bInDome)
		{
			return 0;
		}
		return CalyxCombatStats::ApplyDamageTaken(Damage, DamageTakenScale, IsGuarding());
	}

	bool bChanged = false;
	const int32 Mitigated = Sim.Mitigate(Damage, Now, Weapon, bInDome, bChanged, DamageTakenScale);
	if (bChanged)
	{
		PushReplicatedFromSim();
		if (AActor* Owner = GetOwner())
		{
			Owner->ForceNetUpdate();
		}
	}
	return Mitigated;
}

void UCalyxCombatComponent::GainCharge(int32 Amount)
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	if (Sim.GainCharge(Amount))
	{
		PushReplicatedFromSim();
		if (AActor* Owner = GetOwner())
		{
			Owner->ForceNetUpdate();
		}
	}
}

void UCalyxCombatComponent::ServerResetCombat(float InitialStamina)
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	Sim.Reset(GetClockTime());
	if (FMath::IsFinite(InitialStamina))
	{
		Sim.StaminaState.Value = FMath::Clamp(InitialStamina, 0.f, CalyxCombatConstants::MaxStamina);
		Sim.StaminaState.bExhausted = Sim.StaminaState.Value <= 0.f;
	}
	PushReplicatedFromSim();
	if (ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner()))
	{
		RemoveLungeRootMotion(*OwnerChar);
		OwnerChar->ForceNetUpdate();
	}
}

// ---- Presentation & gameplay queries ----

ECalAction UCalyxCombatComponent::Action() const
{
	return CalyxCombatQuery::ActiveAction(ActionState, GetClockTime());
}

float UCalyxCombatComponent::ActionAge() const
{
	return CalyxCombatQuery::ActionAge(ActionState, GetClockTime());
}

float UCalyxCombatComponent::ActionDuration() const
{
	return CalyxCombatQuery::ActionDuration(ActionState, GetClockTime());
}

float UCalyxCombatComponent::ActionProgress01() const
{
	return CalyxCombatQuery::ActionProgress01(ActionState, GetClockTime());
}

bool UCalyxCombatComponent::IsActionEmpowered() const
{
	return Action() != ECalAction::None && ActionState.bEmpowered;
}

float UCalyxCombatComponent::Draw01() const
{
	return CalyxCombatQuery::Draw01(StanceState, ActionState, SwapState, CurrentWeapon(), GetClockTime());
}

bool UCalyxCombatComponent::IsDrawing() const
{
	return CalyxCombatQuery::IsDrawing(StanceState, ActionState, SwapState, CurrentWeapon(), GetClockTime());
}

bool UCalyxCombatComponent::IsGuarding() const
{
	return CalyxCombatQuery::IsGuarding(StanceState, ActionState, SwapState, CurrentWeapon(), GetClockTime());
}

float UCalyxCombatComponent::GuardRaise01() const
{
	return CalyxCombatQuery::GuardRaise01(StanceState, ActionState, SwapState, CurrentWeapon(), GetClockTime());
}

bool UCalyxCombatComponent::IsAiming() const
{
	return CalyxCombatQuery::IsAiming(StanceState, SwapState, GetClockTime());
}

bool UCalyxCombatComponent::IsZoomAiming() const
{
	return CalyxCombatQuery::IsZoomAiming(StanceState, SwapState, CurrentWeapon(), GetClockTime());
}

int32 UCalyxCombatComponent::Charge() const
{
	return static_cast<int32>(ChargeValue);
}

float UCalyxCombatComponent::Charge01() const
{
	return CalyxWeapons::MaxCharge > 0
		? FMath::Clamp(static_cast<float>(ChargeValue) / static_cast<float>(CalyxWeapons::MaxCharge), 0.0f, 1.0f)
		: 0.0f;
}

float UCalyxCombatComponent::Stamina01() const
{
	return CalyxCombatQuery::EvalStamina01(StaminaState, GetClockTime(), CurrentRegenScale());
}

bool UCalyxCombatComponent::IsExhausted() const
{
	return CalyxCombatQuery::EvalExhausted(StaminaState, GetClockTime(), CurrentRegenScale());
}

float UCalyxCombatComponent::CooldownLeft(ECalAction InAction) const
{
	return CalyxCombatQuery::CooldownLeft(Cooldowns, InAction, GetClockTime(), CurrentCooldownScale(CalyxWeapons::IsBow(InAction)));
}

float UCalyxCombatComponent::CooldownLeftForSlot(int32 Slot) const
{
	if (Slot < 0 || Slot >= CalyxWeapons::SkillSlotCount)
	{
		return 0.0f;
	}
	const bool bBow = (CurrentWeapon() == ECalyxWeapon::Bow);
	return CooldownLeft(CalyxWeapons::Skill(bBow, Slot));
}

float UCalyxCombatComponent::CooldownFractionForSlot(int32 Slot) const
{
	if (Slot < 0 || Slot >= CalyxWeapons::SkillSlotCount)
	{
		return 0.0f;
	}
	const bool bBow = (CurrentWeapon() == ECalyxWeapon::Bow);
	const ECalAction SkillAction = CalyxWeapons::Skill(bBow, Slot);
	const float MaxCd = CalyxCombatQuery::ScaledCooldownSec(SkillAction, CurrentCooldownScale(bBow));
	if (MaxCd <= 0.0f)
	{
		return 0.0f;
	}
	return FMath::Clamp(CooldownLeft(SkillAction) / MaxCd, 0.0f, 1.0f);
}

bool UCalyxCombatComponent::IsSkillUnlocked(ECalAction InAction) const
{
	if (!IsSkillAction(InAction))
	{
		return true;
	}
	const FCalMove& Move = CalyxWeapons::Get(InAction);
	return CalyxCombatStats::AllowsSkill(Cast<ACalyxCharacter>(GetOwner()), Move.bBow, Move.SkillSlot);
}

bool UCalyxCombatComponent::IsSkillUnlockedForSlot(int32 Slot) const
{
	const bool bBow = (CurrentWeapon() == ECalyxWeapon::Bow);
	return CalyxCombatStats::AllowsSkill(Cast<ACalyxCharacter>(GetOwner()), bBow, Slot);
}

float UCalyxCombatComponent::DomeTimeLeft() const
{
	return CalyxCombatQuery::DomeTimeLeft(DomeState, GetClockTime());
}

FVector UCalyxCombatComponent::DomeCenter() const
{
	return FVector(DomeState.Center);
}

float UCalyxCombatComponent::DomeRadiusCm() const
{
	return CalyxWeapons::Get(ECalAction::Dome).RadiusCm;
}

bool UCalyxCombatComponent::IsPointInsideOwnDome(const FVector& WorldPoint) const
{
	return CalyxCombatQuery::IsPointInsideDome(WorldPoint, DomeState, GetClockTime());
}

bool UCalyxCombatComponent::IsInsideAnyDome() const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return false;
	}
	const FVector MyLoc = Owner->GetActorLocation();
	if (IsPointInsideOwnDome(MyLoc))
	{
		return true;
	}
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		const ACalyxCharacter* OtherChar = *It;
		if (!IsValid(OtherChar) || OtherChar == Owner)
		{
			continue;
		}
		if (const UCalyxCombatComponent* OtherCombat = OtherChar->Combat)
		{
			if (OtherCombat->IsPointInsideOwnDome(MyLoc))
			{
				return true;
			}
		}
	}
	return false;
}

float UCalyxCombatComponent::ShieldTimeLeft() const
{
	return CalyxCombatQuery::ShieldTimeLeft(ShieldEndTime, GetClockTime());
}

bool UCalyxCombatComponent::IsProtectedByShieldOrDome() const
{
	return ShieldTimeLeft() > 0.0f || IsInsideAnyDome();
}

bool UCalyxCombatComponent::IsSwapping() const
{
	return CalyxCombatQuery::IsSwapping(SwapState, GetClockTime());
}

float UCalyxCombatComponent::SwapAge() const
{
	return CalyxCombatQuery::SwapAge(SwapState, GetClockTime());
}

float UCalyxCombatComponent::SwapTimeLeft() const
{
	return CalyxCombatQuery::SwapTimeLeft(SwapState, GetClockTime());
}

float UCalyxCombatComponent::SwapProgress01() const
{
	return CalyxCombatQuery::SwapProgress01(SwapState, GetClockTime());
}

int32 UCalyxCombatComponent::ComboIndex() const
{
	return static_cast<int32>(RepComboIndex);
}

bool UCalyxCombatComponent::CanCancelRecovery() const
{
	const double Now = GetClockTime();
	if (HasOwnerAuthority())
	{
		return Sim.CanCancelRecovery(Now);
	}
	// On clients, RecoveryStartSec is strictly greater than WindupSec for every defined move.
	return CalyxCombatQuery::CanRecoveryCancel(ActionState, true, Now);
}

ECalyxWeapon UCalyxCombatComponent::CurrentWeapon() const
{
	if (const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner()))
	{
		return OwnerChar->Weapon;
	}
	return ECalyxWeapon::Spear;
}

double UCalyxCombatComponent::GetClockTime() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0;
	}
	if (const AGameStateBase* GS = World->GetGameState())
	{
		return GS->GetServerWorldTimeSeconds();
	}
	return World->GetTimeSeconds();
}

// ---- Server intent RPCs ----

void UCalyxCombatComponent::ServerPrimaryPressed_Implementation()
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	FCalyxCombatStepEvents Events;
	Sim.PrimaryPressed(BuildContext(), Events);
	FlushStepEvents(Events);
}

void UCalyxCombatComponent::ServerPrimaryReleased_Implementation()
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	FCalyxCombatStepEvents Events;
	Sim.PrimaryReleased(BuildContext(), Events);
	FlushStepEvents(Events);
}

void UCalyxCombatComponent::ServerSkillPressed_Implementation(int32 Slot)
{
	if (!HasOwnerAuthority() || Slot < 0 || Slot >= CalyxWeapons::SkillSlotCount)
	{
		return;
	}
	FCalyxCombatStepEvents Events;
	Sim.SkillPressed(Slot, BuildContext(), Events);
	FlushStepEvents(Events);
}

void UCalyxCombatComponent::ServerGuard_Implementation(bool bHeld)
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	FCalyxCombatStepEvents Events;
	Sim.Guard(bHeld, BuildContext(), Events);
	FlushStepEvents(Events);
}

void UCalyxCombatComponent::ServerRequestSwap_Implementation()
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	FCalyxCombatStepEvents Events;
	Sim.RequestSwap(BuildContext(), Events);
	FlushStepEvents(Events);
}

void UCalyxCombatComponent::ServerCancelInput_Implementation()
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	FCalyxCombatStepEvents Events;
	Sim.CancelInput(BuildContext(), Events);
	FlushStepEvents(Events);
}

// ---- Replication & event dispatch ----

void UCalyxCombatComponent::OnRep_ActionState()
{
	if (HasOwnerAuthority())
	{
		return;
	}
	if (ActionState.Serial == LastPoseSerial)
	{
		return;
	}
	LastPoseSerial = ActionState.Serial;

	if (ActionState.Action == ECalAction::None || ActionState.Duration <= 0.0f)
	{
		return;
	}

	const double Now = GetClockTime();
	if (Now >= ActionState.StartTime + static_cast<double>(ActionState.Duration) + CalyxCombatConstants::RemotePoseArrivalGraceSec)
	{
		return;
	}

	if (ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner()))
	{
		OwnerChar->CombatPose(ActionState.Action);
	}
}

void UCalyxCombatComponent::OnRep_LungeState()
{
	if (HasOwnerAuthority() || !IsOwnerLocallyControlled())
	{
		return;
	}
	if (LungeState.Serial == LastLungeSerial)
	{
		return;
	}
	LastLungeSerial = LungeState.Serial;

	if (LungeState.Duration <= 0.0f || LungeState.Speed <= 0.0f)
	{
		return;
	}

	const FVector Dir2D = FVector(LungeState.Direction).GetSafeNormal2D();
	if (Dir2D.IsNearlyZero() || Dir2D.ContainsNaN())
	{
		return;
	}

	const double Now = GetClockTime();
	const float Elapsed = FMath::Max(0.0f, static_cast<float>(Now - LungeState.StartTime));
	if (Elapsed >= LungeState.Duration - 0.01f)
	{
		return;
	}

	if (ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner()))
	{
		const UCharacterMovementComponent* MoveComp = OwnerChar->GetCharacterMovement();
		if (OwnerChar->CanAct() && !OwnerChar->IsDodging() && MoveComp && MoveComp->IsMovingOnGround())
		{
			ApplyLungeRootMotion(*OwnerChar, Dir2D, LungeState.Speed, LungeState.Duration, Elapsed);
		}
	}
}

bool UCalyxCombatComponent::HasOwnerAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner != nullptr && Owner->HasAuthority();
}

bool UCalyxCombatComponent::IsOwnerLocallyControlled() const
{
	const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	return OwnerChar != nullptr && OwnerChar->IsLocallyControlled();
}

float UCalyxCombatComponent::CurrentRegenScale() const
{
	const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	return CalyxCombatStats::StatsFor(OwnerChar, CurrentWeapon() == ECalyxWeapon::Bow).RegenScale;
}

float UCalyxCombatComponent::CurrentCooldownScale(bool bBow) const
{
	const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	return CalyxCombatStats::StatsFor(OwnerChar, bBow).CooldownScale;
}

float UCalyxCombatComponent::CurrentDamageTakenScale() const
{
	const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	return CalyxCombatStats::StatsFor(OwnerChar, CurrentWeapon() == ECalyxWeapon::Bow).DamageTaken;
}

FCalyxCombatContext UCalyxCombatComponent::BuildContext() const
{
	FCalyxCombatContext Ctx;
	Ctx.Now = GetClockTime();
	if (const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner()))
	{
		Ctx.Weapon = OwnerChar->Weapon;
		Ctx.bCanAct = OwnerChar->CanAct() && CalyxCombatStats::AllowsPlay(OwnerChar);
		Ctx.bDodging = OwnerChar->IsDodging();
		Ctx.OwnerLocation = OwnerChar->GetActorLocation();

		const bool bBow = (Ctx.Weapon == ECalyxWeapon::Bow);
		const FCalGearStats GearStats = CalyxCombatStats::StatsFor(OwnerChar, bBow);
		Ctx.RegenScale = GearStats.RegenScale;
		Ctx.CooldownScale = GearStats.CooldownScale;
		Ctx.SpearSkillMask = CalyxCombatStats::SkillMaskFor(OwnerChar, false);
		Ctx.BowSkillMask = CalyxCombatStats::SkillMaskFor(OwnerChar, true);

		const bool bMoving = OwnerChar->GetVelocity().SizeSquared2D() >= CalyxCombatConstants::MinSprintMoveSpeedSq2D;
		const UCharacterMovementComponent* MoveComp = OwnerChar->GetCharacterMovement();
		const bool bHasAccel = MoveComp && MoveComp->GetCurrentAcceleration().SizeSquared2D() > 1.0f;
		Ctx.bSprintingMoving = OwnerChar->bSprinting && (bMoving || bHasAccel);
		Ctx.bGrounded = MoveComp != nullptr && MoveComp->IsMovingOnGround();

		const FRotator AimRot = OwnerChar->GetController()
			? OwnerChar->GetControlRotation()
			: OwnerChar->GetBaseAimRotation();
		FVector AimFwd = AimRot.Vector().GetSafeNormal2D();
		if (AimFwd.IsNearlyZero())
		{
			AimFwd = OwnerChar->GetActorForwardVector().GetSafeNormal2D();
		}
		Ctx.AimDirection2D = AimFwd.IsNearlyZero() ? FVector::ForwardVector : AimFwd;
	}
	return Ctx;
}

void UCalyxCombatComponent::PushReplicatedFromSim()
{
	ActionState = Sim.ActionState;
	SwapState = Sim.SwapState;
	StanceState = Sim.StanceState;
	DomeState = Sim.DomeState;
	ShieldEndTime = Sim.ShieldEndTime;
	ChargeValue = Sim.ChargeValue;
	RepComboIndex = Sim.ComboStepIndex;
	Cooldowns = Sim.Cooldowns;
	StaminaState = Sim.StaminaState;
}

void UCalyxCombatComponent::FlushStepEvents(const FCalyxCombatStepEvents& Events)
{
	ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());

	if (Events.bStateChanged)
	{
		PushReplicatedFromSim();
		LastPoseSerial = ActionState.Serial;
	}

	if (OwnerChar)
	{
		bool bAppliedLunge = false;
		if (Events.bCancelLungeMotion)
		{
			RemoveLungeRootMotion(*OwnerChar);
		}
		if (Events.bCommitSwap)
		{
			OwnerChar->CommitSwap(Events.NewWeapon);
		}
		if (Events.PoseAction != ECalAction::None)
		{
			OwnerChar->CombatPose(Events.PoseAction);
		}
		if (Events.bStartLunge)
		{
			const float LungeDuration = ResolveServerLungeDuration(*OwnerChar, Events.LungeDirection);
			if (LungeDuration > 0.0f)
			{
				ApplyLungeRootMotion(*OwnerChar, Events.LungeDirection, CalyxCombatConstants::LungeSpeedCmPerSec, LungeDuration, 0.0f);
				LungeState.Serial += 1;
				LungeState.StartTime = Sim.ActionState.StartTime;
				LungeState.Direction = Events.LungeDirection;
				LungeState.Speed = CalyxCombatConstants::LungeSpeedCmPerSec;
				LungeState.Duration = LungeDuration;
				LastLungeSerial = LungeState.Serial;
				bAppliedLunge = true;
			}
		}
		for (const FCalyxResolveMoveEvent& MoveEv : Events.ResolvedMoves)
		{
			OwnerChar->ServerResolveMove(MoveEv.Action, MoveEv.DrawAlpha, MoveEv.bEmpowered);
		}
		if (Events.bStopSprint && OwnerChar->bSprinting)
		{
			OwnerChar->SetSprinting(false);
		}
		if (Events.bStateChanged || Events.bCommitSwap || Events.PoseAction != ECalAction::None || Events.ResolvedMoves.Num() > 0 || bAppliedLunge)
		{
			OwnerChar->ForceNetUpdate();
		}
	}
}

float UCalyxCombatComponent::ResolveServerLungeDuration(const ACalyxCharacter& OwnerChar, const FVector& Direction2D) const
{
	const UCharacterMovementComponent* MoveComp = OwnerChar.GetCharacterMovement();
	if (!MoveComp || !MoveComp->IsMovingOnGround())
	{
		return 0.0f;
	}

	TArray<FCalyxLungeBlocker, TInlineAllocator<8>> Blockers;
	if (const UWorld* World = GetWorld())
	{
		for (TActorIterator<ACalyxTrainingDummy> It(World); It; ++It)
		{
			const ACalyxTrainingDummy* Dummy = *It;
			if (IsValid(Dummy) && !Dummy->IsDown())
			{
				Blockers.Add(FCalyxLungeBlocker{ Dummy->GetActorLocation(), CalyxCombatConstants::LungeDummyStandoffCm });
			}
		}
		for (TActorIterator<AScrapHound> It(World); It; ++It)
		{
			const AScrapHound* Hound = *It;
			if (IsValid(Hound) && !Hound->IsDead())
			{
				Blockers.Add(FCalyxLungeBlocker{ Hound->GetActorLocation(), CalyxCombatConstants::LungeHoundStandoffCm });
			}
		}
		for (TActorIterator<AReachMachine> It(World); It; ++It)
			if (!It->IsDead())
				Blockers.Add(FCalyxLungeBlocker{ It->GetActorLocation(), It->BodyRadiusCm() + 38.f });
		for (TActorIterator<ABellowBull> It(World); It; ++It)
			if (!It->IsDead())
				Blockers.Add(FCalyxLungeBlocker{ It->GetActorLocation(), It->BodyRadiusCm() + 38.f });
	}

	const float AllowedDist = CalyxCombatQuery::ComputeLungeDistanceCm(
		OwnerChar.GetActorLocation(),
		Direction2D,
		CalyxCombatConstants::LungeMaxDistanceCm,
		Blockers);
	return CalyxCombatQuery::ComputeLungeDurationSec(AllowedDist);
}

void UCalyxCombatComponent::ApplyLungeRootMotion(
	ACalyxCharacter& OwnerChar,
	const FVector& Direction2D,
	float SpeedCmPerSec,
	float DurationSec,
	float InitialTimeSec) const
{
	UCharacterMovementComponent* MoveComp = OwnerChar.GetCharacterMovement();
	if (!MoveComp || DurationSec <= 0.0f || SpeedCmPerSec <= 0.0f)
	{
		return;
	}

	const FVector Dir = Direction2D.GetSafeNormal2D();
	if (Dir.IsNearlyZero() || Dir.ContainsNaN())
	{
		return;
	}

	const FName SourceName = GetLungeRootMotionName();
	MoveComp->RemoveRootMotionSource(SourceName);

	TSharedPtr<FRootMotionSource_ConstantForce> Step = MakeShared<FRootMotionSource_ConstantForce>();
	Step->InstanceName = SourceName;
	Step->AccumulateMode = ERootMotionAccumulateMode::Override;
	Step->Priority = CalyxCombatConstants::LungeRootMotionPriority;
	Step->Force = Dir * SpeedCmPerSec;
	Step->Duration = DurationSec;
	Step->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::ClampVelocity;
	Step->FinishVelocityParams.ClampVelocity = CalyxCombatConstants::LungeFinishClampSpeedCmPerSec;
	if (InitialTimeSec > 0.0f)
	{
		Step->SetTime(FMath::Min(InitialTimeSec, DurationSec));
	}
	MoveComp->ApplyRootMotionSource(Step);
}

void UCalyxCombatComponent::RemoveLungeRootMotion(ACalyxCharacter& OwnerChar) const
{
	if (UCharacterMovementComponent* MoveComp = OwnerChar.GetCharacterMovement())
	{
		MoveComp->RemoveRootMotionSource(GetLungeRootMotionName());
	}
}
