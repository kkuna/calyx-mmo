#include "CalyxCombatComponent.h"
#include "CalyxCombatStats.h"
#include "CalyxBowView.h"
#include "CalyxMachineLevels.h"
#include "CalyxRoleRules.h"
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
	if (Action == ECalAction::None || !CalyxWeapons::IsValid(Action))
	{
		return false;
	}
	const FCalMove& Move = CalyxWeapons::Get(Action);
	return Move.Action != ECalAction::None
		&& Move.SkillSlot >= 0
		&& Move.SkillSlot < CalyxWeapons::SkillSlotCount;
}

bool HasCooldown(ECalAction Action)
{
	if (Action == ECalAction::None || !CalyxWeapons::IsValid(Action))
	{
		return false;
	}
	return CalyxWeapons::Get(Action).CooldownSec > 0.0f;
}

bool IsMaulOffensiveAction(ECalAction Action)
{
	switch (Action)
	{
	case ECalAction::MaulSwing:
	case ECalAction::MaulSmash:
	case ECalAction::Cleave:
	case ECalAction::Whirlwind:
	case ECalAction::Leap:
		return true;
	default:
		return false;
	}
}

bool IsSkillArrow(ECalAction Action)
{
	return CalyxWeapons::IsValid(Action) && CalyxWeapons::IsBow(Action) && IsSkillAction(Action);
}

/** How much faster than the weapon file an attack is played: Overdrive speeds the maul up, the pacing rules slow everything down. */
float PlaySpeed(ECalAction Action, double OverdriveEndTime, ECalyxWeapon Weapon, double Now)
{
	const float Overdrive = IsMaulOffensiveAction(Action) ? CalyxCombatQuery::AttackSpeedScale(OverdriveEndTime, Weapon, Now) : 1.0f;
	return Action == ECalAction::HealBeam ? 1.0f : Overdrive / CalyxPacing::Get().AttackTimeScale;
}

bool IsMovementBurstAction(ECalAction Action)
{
	return Action == ECalAction::Lunge || Action == ECalAction::Leap;
}

float DefaultChannelDurationSec(ECalAction Action)
{
	switch (Action)
	{
	case ECalAction::Whirlwind: return CalyxCombatConstants::DefaultWhirlwindDurationSec;
	case ECalAction::Beam:      return CalyxCombatConstants::DefaultBeamDurationSec;
	case ECalAction::HealBeam:  return CalyxCombatConstants::DefaultHealBeamDurationSec;
	default:                    return 0.0f;
	}
}

float DefaultChannelTickIntervalSec(ECalAction Action)
{
	switch (Action)
	{
	case ECalAction::Whirlwind: return CalyxCombatConstants::DefaultWhirlwindTickIntervalSec;
	case ECalAction::Beam:      return CalyxCombatConstants::DefaultBeamTickIntervalSec;
	case ECalAction::HealBeam:  return CalyxWeapons::Mender().HealBeam.TickIntervalSec;
	default:                    return CalyxCombatConstants::DefaultBeamTickIntervalSec;
	}
}

float BaseMoveDurationSec(const FCalMove& Move)
{
	if (Move.DurationSec > 0.0f)
	{
		return Move.DurationSec;
	}
	const float Sum = Move.WindupSec + Move.ActiveSec + Move.RecoverySec;
	return Sum > 0.0f ? Sum : 0.25f;
}

void SanitizeWeaponPair(ECalyxWeapon InPrimary, ECalyxWeapon InSecondary, ECalyxWeapon& OutPrimary, ECalyxWeapon& OutSecondary)
{
	OutPrimary = CalyxRoster::Valid(InPrimary) ? InPrimary : ECalyxWeapon::Spear;
	if (CalyxRoster::Valid(InSecondary) && InSecondary != OutPrimary)
	{
		OutSecondary = InSecondary;
	}
	else
	{
		OutSecondary = (OutPrimary == ECalyxWeapon::Spear) ? ECalyxWeapon::Bow : ECalyxWeapon::Spear;
	}
}
}

// ---------------------------------------------------------------- FCalyxSkillCooldownsRep

void FCalyxSkillCooldownsRep::EnsureSize()
{
	if (EndTimes.Num() < CalyxWeapons::ActionCount)
	{
		const int32 OldNum = EndTimes.Num();
		EndTimes.SetNum(CalyxWeapons::ActionCount);
		for (int32 Idx = OldNum; Idx < EndTimes.Num(); ++Idx)
		{
			EndTimes[Idx] = GInactiveTimestamp;
		}
	}
}

double FCalyxSkillCooldownsRep::GetEndTime(ECalAction Action) const
{
	if (Action == ECalAction::None || !CalyxWeapons::IsValid(Action))
	{
		return GInactiveTimestamp;
	}
	const int32 Idx = static_cast<int32>(Action);
	if (Idx < 0 || Idx >= EndTimes.Num())
	{
		return GInactiveTimestamp;
	}
	return EndTimes[Idx];
}

void FCalyxSkillCooldownsRep::SetEndTime(ECalAction Action, double EndTime)
{
	if (Action == ECalAction::None || !CalyxWeapons::IsValid(Action))
	{
		return;
	}
	const int32 Idx = static_cast<int32>(Action);
	if (Idx < 0 || Idx >= CalyxWeapons::ActionCount)
	{
		return;
	}
	EnsureSize();
	EndTimes[Idx] = EndTime;
}

void FCalyxSkillCooldownsRep::Reset()
{
	EnsureSize();
	for (double& Time : EndTimes)
	{
		Time = GInactiveTimestamp;
	}
	SharedEndTime = GInactiveTimestamp;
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
	const float FullDraw = StanceState.DrawDuration > 0.0f ? StanceState.DrawDuration : CalyxPacing::Scaled(CalyxPacing::Get().FullDrawSec);
	if (FullDraw <= 0.0f)
	{
		return 1.0f;
	}
	return FMath::Clamp(static_cast<float>((Now - StanceState.DrawStartTime) / static_cast<double>(FullDraw)), 0.0f, 1.0f);
}

float WindupSec(const FCalyxCombatActionRep& ActionState)
{
	if (!CalyxWeapons::IsValid(ActionState.Action))
	{
		return 0.0f;
	}
	const FCalMove& Move = CalyxWeapons::Get(ActionState.Action);
	const float BaseDur = BaseMoveDurationSec(Move);
	return ActionState.Duration > 0.0f && BaseDur > 0.0f ? Move.WindupSec * ActionState.Duration / BaseDur : Move.WindupSec;
}

bool IsSkillDrawing(const FCalyxCombatActionRep& ActionState, double Now)
{
	const ECalAction Act = ActiveAction(ActionState, Now);
	return IsSkillArrow(Act) && Now - ActionState.StartTime + GTimeEpsilon < static_cast<double>(WindupSec(ActionState));
}

float SkillDraw01(const FCalyxCombatActionRep& ActionState, double Now)
{
	const float Windup = WindupSec(ActionState);
	return Windup > 0.0f && IsSkillDrawing(ActionState, Now)
		? FMath::Clamp(static_cast<float>(Now - ActionState.StartTime) / Windup, 0.0f, 1.0f)
		: 0.0f;
}

bool IsBasicAction(ECalAction Action)
{
	return Action != ECalAction::None
		&& CalyxWeapons::IsValid(Action)
		&& !IsSkillAction(Action)
		&& !IsChannelAction(Action);
}

bool IsHeavyHit(int32 Damage, float Raised)
{
	// Half a point for the rounding on the way here.
	return Damage + (Raised > 1.0f ? 0.5f : 0.0f) >= CalyxPacing::Get().HeavyHitShare * CalyxWeapons::Fighter().MaxHp * FMath::Max(Raised, 0.01f);
}

bool CanDodgeOut(const FCalyxCombatActionRep& ActionState, bool bImpactResolved, double Now)
{
	const ECalAction Act = ActiveAction(ActionState, Now);
	return Act == ECalAction::None
		|| IsBasicAction(Act)
		|| IsSkillDrawing(ActionState, Now)
		|| CanRecoveryCancel(ActionState, bImpactResolved, Now);
}

ECalMoveClass MoveClass(
	const FCalyxCombatStanceRep& StanceState,
	const FCalyxCombatActionRep& ActionState,
	const FCalyxCombatSwapRep& SwapState,
	ECalyxWeapon Weapon,
	double Now)
{
	const ECalAction Act = ActiveAction(ActionState, Now);
	if (Act == ECalAction::None)
	{
		if (IsDrawing(StanceState, ActionState, SwapState, Weapon, Now))
		{
			return ECalMoveClass::Drawn;
		}
		return IsSecondaryCharging(StanceState, ActionState, SwapState, Weapon, Now) ? ECalMoveClass::Charging : ECalMoveClass::Free;
	}
	switch (Act)
	{
	case ECalAction::HealBeam: return ECalMoveClass::HealBeam;
	case ECalAction::Beam: return ECalMoveClass::Charging;
	case ECalAction::Whirlwind: return ECalMoveClass::Spin;
	default: break;
	}
	switch (CalyxWeapons::WeaponFor(Act))
	{
	// The string is what slows an archer. Once it is loosed the feet are free, though not to sprint.
	case ECalyxWeapon::Bow: return IsSkillDrawing(ActionState, Now) ? ECalMoveClass::Drawn : ECalMoveClass::Free;
	case ECalyxWeapon::Pulse:
	case ECalyxWeapon::Mender: return ECalMoveClass::Cast;
	default: return ECalMoveClass::Melee;
	}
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

bool IsSecondaryChargeWeapon(ECalyxWeapon Weapon)
{
	return Weapon == ECalyxWeapon::Maul || Weapon == ECalyxWeapon::Pulse;
}

bool IsSecondaryCharging(
	const FCalyxCombatStanceRep& StanceState,
	const FCalyxCombatActionRep& ActionState,
	const FCalyxCombatSwapRep& SwapState,
	ECalyxWeapon Weapon,
	double Now)
{
	return StanceState.bCharging
		&& IsSecondaryChargeWeapon(Weapon)
		&& !IsSwapping(SwapState, Now)
		&& ActiveAction(ActionState, Now) == ECalAction::None;
}

float SecondaryChargeMinTap(ECalyxWeapon Weapon)
{
	if (Weapon == ECalyxWeapon::Maul)
	{
		const float MinTap = CalyxWeapons::Maul().Charge.MinTapCharge;
		return (MinTap > 0.0f && MinTap < 1.0f) ? MinTap : CalyxCombatConstants::SecondaryMinChargeAlpha;
	}
	if (Weapon == ECalyxWeapon::Pulse)
	{
		const float MinTap = CalyxWeapons::Pulse().Charge.MinTapCharge;
		return (MinTap > 0.0f && MinTap < 1.0f) ? MinTap : CalyxCombatConstants::SecondaryMinChargeAlpha;
	}
	return CalyxCombatConstants::SecondaryMinChargeAlpha;
}

float SecondaryChargeDurationSec(ECalyxWeapon Weapon, double OverdriveEndTime, double Now)
{
	if (Weapon == ECalyxWeapon::Maul)
	{
		const float Base = (CalyxWeapons::Maul().Charge.FullChargeSec > 0.0f)
			? CalyxWeapons::Maul().Charge.FullChargeSec
			: CalyxCombatConstants::MaulSmashFullChargeSec;
		const float Speed = AttackSpeedScale(OverdriveEndTime, Weapon, Now);
		return CalyxPacing::Scaled(Base) / Speed;
	}
	if (Weapon == ECalyxWeapon::Pulse)
	{
		return CalyxPacing::Scaled((CalyxWeapons::Pulse().Charge.FullChargeSec > 0.0f)
			? CalyxWeapons::Pulse().Charge.FullChargeSec
			: CalyxCombatConstants::PulseLobFullChargeSec);
	}
	return 0.0f;
}

float SecondaryCharge01(
	const FCalyxCombatStanceRep& StanceState,
	const FCalyxCombatActionRep& ActionState,
	const FCalyxCombatSwapRep& SwapState,
	ECalyxWeapon Weapon,
	double Now)
{
	if (!IsSecondaryCharging(StanceState, ActionState, SwapState, Weapon, Now))
	{
		return 0.0f;
	}
	const float Dur = (StanceState.ChargeDuration > 0.0f)
		? StanceState.ChargeDuration
		: SecondaryChargeDurationSec(Weapon, GInactiveTimestamp, Now);
	if (Dur <= 0.0f)
	{
		return 1.0f;
	}
	return FMath::Clamp(static_cast<float>((Now - StanceState.ChargeStartTime) / static_cast<double>(Dur)), 0.0f, 1.0f);
}

bool IsChannelAction(ECalAction Action)
{
	return Action == ECalAction::Whirlwind
		|| Action == ECalAction::Beam
		|| Action == ECalAction::HealBeam;
}

bool IsHeldChannelAction(ECalAction Action)
{
	return Action == ECalAction::HealBeam;
}

bool IsChanneling(const FCalyxCombatActionRep& ActionState, double Now)
{
	return IsChannelAction(ActiveAction(ActionState, Now));
}

FCalyxChannelSchedule ComputeChannelSchedule(ECalAction Action, float SpeedScale)
{
	FCalyxChannelSchedule Out;
	if (!IsChannelAction(Action))
	{
		return Out;
	}

	const FCalMove& Move = CalyxWeapons::Get(Action);
	const float SafeSpeed = (FMath::IsFinite(SpeedScale) && SpeedScale > 0.0f)
		? FMath::Clamp(SpeedScale, 0.25f, 4.0f)
		: 1.0f;

	float BaseDuration = 0.0f;
	float BaseInterval = DefaultChannelTickIntervalSec(Action);
	int32 CapTicks = CalyxCombatConstants::MaxChannelTicksPerCast;

	if (Action == ECalAction::Whirlwind)
	{
		const FCalMaulWhirlwind& Ww = CalyxWeapons::Maul().Whirlwind;
		BaseDuration = (Move.DurationSec > 0.0f) ? Move.DurationSec : DefaultChannelDurationSec(Action);
		if (Ww.TickIntervalSec >= CalyxCombatConstants::MinChannelTickIntervalSec)
		{
			BaseInterval = Ww.TickIntervalSec;
		}
		if (Ww.TickCount > 0)
		{
			CapTicks = FMath::Clamp(Ww.TickCount, 1, CalyxCombatConstants::MaxChannelTicksPerCast);
		}
	}
	else if (Action == ECalAction::Beam)
	{
		const FCalPulseBeam& Bm = CalyxWeapons::Pulse().Beam;
		BaseDuration = (Move.DurationSec > 0.0f) ? Move.DurationSec : DefaultChannelDurationSec(Action);
		if (Bm.TickIntervalSec >= CalyxCombatConstants::MinChannelTickIntervalSec)
		{
			BaseInterval = Bm.TickIntervalSec;
		}
		if (Bm.TickCount > 0)
		{
			CapTicks = FMath::Clamp(Bm.TickCount, 1, CalyxCombatConstants::MaxChannelTicksPerCast);
		}
	}
	else // ECalAction::HealBeam (held bounded channel)
	{
		const FCalMenderHealBeam& Hb = CalyxWeapons::Mender().HealBeam;
		BaseDuration = FMath::Max(CalyxCombatConstants::DefaultHealBeamDurationSec, FMath::Max(Move.DurationSec, Move.FieldDurationSec));
		if (Hb.TickIntervalSec >= CalyxCombatConstants::MinChannelTickIntervalSec)
		{
			BaseInterval = Hb.TickIntervalSec;
		}
	}

	const float BaseWindup = FMath::Clamp(Move.WindupSec, 0.0f, BaseDuration);
	float BaseActiveEnd = BaseDuration;
	if (Action == ECalAction::HealBeam)
	{
		const float Tail = FMath::Clamp(Move.RecoverySec, 0.0f, FMath::Max(0.0f, BaseDuration - BaseWindup));
		BaseActiveEnd = BaseDuration - Tail;
	}
	else if (Move.ActiveSec >= CalyxCombatConstants::MinChannelTickIntervalSec * 1.5f
		&& (BaseWindup + Move.ActiveSec) <= BaseDuration + 1e-4f)
	{
		BaseActiveEnd = BaseWindup + Move.ActiveSec;
	}

	const float EffDuration = BaseDuration / SafeSpeed;
	const float EffWindup = BaseWindup / SafeSpeed;
	const float EffActiveEnd = FMath::Min(EffDuration, BaseActiveEnd / SafeSpeed);
	const float EffInterval = FMath::Max(CalyxCombatConstants::MinChannelTickIntervalSec / SafeSpeed, BaseInterval / SafeSpeed);

	const float ActiveSpan = FMath::Max(0.0f, EffActiveEnd - EffWindup);
	const int32 RawTicks = 1 + FMath::FloorToInt((ActiveSpan + static_cast<float>(GTimeEpsilon)) / EffInterval);

	Out.DurationSec = EffDuration;
	Out.FirstTickSec = EffWindup;
	Out.TickIntervalSec = EffInterval;
	Out.ActiveEndSec = EffActiveEnd;
	Out.MaxTicks = FMath::Clamp(RawTicks, 1, CapTicks);
	return Out;
}

float OverdriveTimeLeft(double OverdriveEndTime, ECalyxWeapon Weapon, double Now)
{
	if (Weapon != ECalyxWeapon::Maul)
	{
		return 0.0f;
	}
	const double Remaining = OverdriveEndTime - Now;
	return Remaining <= GTimeEpsilon ? 0.0f : static_cast<float>(Remaining);
}

bool IsOverdriveActive(double OverdriveEndTime, ECalyxWeapon Weapon, double Now)
{
	return OverdriveTimeLeft(OverdriveEndTime, Weapon, Now) > 0.0f;
}

float AttackSpeedScale(double OverdriveEndTime, ECalyxWeapon Weapon, double Now)
{
	if (!IsOverdriveActive(OverdriveEndTime, Weapon, Now))
	{
		return 1.0f;
	}
	const float Mult = CalyxWeapons::Maul().Overdrive.AttackSpeedMultiplier;
	return (FMath::IsFinite(Mult) && Mult > 1.0f) ? Mult : CalyxCombatConstants::OverdriveAttackSpeedScale;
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
	if (Action == ECalAction::None || !CalyxWeapons::IsValid(Action))
	{
		return 0.0f;
	}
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
	if (!HasCooldown(Action))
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

float SharedCooldownLeft(const FCalyxSkillCooldownsRep& Cooldowns, double Now)
{
	const double Remaining = Cooldowns.SharedEndTime - Now;
	return Remaining <= GTimeEpsilon ? 0.0f : static_cast<float>(Remaining);
}

float SkillWaitLeft(const FCalyxSkillCooldownsRep& Cooldowns, ECalAction Action, double Now, float CooldownScale)
{
	const float Own = CooldownLeft(Cooldowns, Action, Now, CooldownScale);
	return IsSkillAction(Action) ? FMath::Max(Own, SharedCooldownLeft(Cooldowns, Now)) : Own;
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
	if (Act == ECalAction::None)
	{
		return false;
	}
	// Bounded channels (Whirlwind, Beam, HealBeam) are always cancellable by dodge/swap.
	if (IsChannelAction(Act))
	{
		return true;
	}
	if (!bImpactResolved)
	{
		return false;
	}
	const FCalMove& Move = CalyxWeapons::Get(Act);
	double RecStart = static_cast<double>(Move.RecoveryStartSec);
	const float BaseDur = BaseMoveDurationSec(Move);
	if (BaseDur > 0.0f && ActionState.Duration > 0.0f)
	{
		RecStart *= static_cast<double>(ActionState.Duration) / static_cast<double>(BaseDur);
	}
	const double Elapsed = Now - ActionState.StartTime;
	return Elapsed + GTimeEpsilon >= RecStart;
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

float ComputeLungeDurationSec(float DistanceCm, float MaxDistanceCm, float SpeedCmPerSec)
{
	if (DistanceCm < CalyxCombatConstants::LungeMinDistanceCm || SpeedCmPerSec <= 0.0f || MaxDistanceCm <= 0.0f)
	{
		return 0.0f;
	}
	const float MaxDur = MaxDistanceCm / SpeedCmPerSec;
	return FMath::Clamp(DistanceCm / SpeedCmPerSec, 0.0f, MaxDur);
}

float ComputeLungeDurationSec(float DistanceCm)
{
	return ComputeLungeDurationSec(DistanceCm, CalyxCombatConstants::LungeMaxDistanceCm, CalyxCombatConstants::LungeSpeedCmPerSec);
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
	OverdriveEndTime = GInactiveTimestamp;
	ChargeValue = 0;
	ComboStepIndex = 0;

	bImpactResolved = false;
	bPrimaryHeld = false;
	bSecondaryHeld = false;
	bSecondaryLockoutUntilRelease = false;
	bSecondaryWaiting = false;
	bLoosePending = false;
	NextPrimaryTime = GInactiveTimestamp;
	ComboExpireTime = GInactiveTimestamp;
	LastRegenScale = 1.0f;
	PendingDrawAlpha = 0.0f;
	ActionWindupSec = 0.0f;
	ActionChainSec = 0.0f;
	ClearChannelRuntime();
	Buffered.Clear();
}

void FCalyxCombatSim::ClearChannelRuntime()
{
	ChannelTicksEmitted = 0;
	ChannelFirstTickSec = 0.0f;
	ChannelTickIntervalSec = 0.0f;
	ChannelActiveEndSec = 0.0f;
	ChannelMaxTicks = 0;
}

void FCalyxCombatSim::ClearActiveAction(FCalyxCombatStepEvents& OutEvents)
{
	if (ActionState.Action != ECalAction::None || ActionState.Duration > 0.0f)
	{
		if (IsMovementBurstAction(ActionState.Action))
		{
			OutEvents.bCancelLungeMotion = true;
		}
		// An attack given up before it hit costs nothing. One cut short after its hit still takes its full time.
		if (!bImpactResolved && CalyxCombatQuery::IsBasicAction(ActionState.Action))
		{
			NextPrimaryTime = GInactiveTimestamp;
		}
		ActionState.Action = ECalAction::None;
		ActionState.Duration = 0.0f;
		ActionState.bEmpowered = false;
		OutEvents.bStateChanged = true;
	}
	bImpactResolved = false;
	PendingDrawAlpha = 0.0f;
	ActionWindupSec = 0.0f;
	ActionChainSec = 0.0f;
	ClearChannelRuntime();
}

void FCalyxCombatSim::ClearSecondaryCharge(FCalyxCombatStepEvents& OutEvents)
{
	if (StanceState.bCharging || StanceState.ChargeDuration > 0.0f)
	{
		StanceState.bCharging = false;
		StanceState.ChargeDuration = 0.0f;
		StanceState.bAiming = false;
		OutEvents.bStateChanged = true;
	}
}

void FCalyxCombatSim::PrimaryPressed(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	AdvanceTimersAndImpact(Ctx, OutEvents);
	if (!Ctx.bCanAct)
	{
		return;
	}

	bPrimaryHeld = true;
	if (Ctx.Weapon == ECalyxWeapon::Bow && !bLoosePending && CalyxCombatQuery::IsDrawing(StanceState, ActionState, SwapState, Ctx.Weapon, Ctx.Now))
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
		Buffered.ExpireTime = Ctx.Now + static_cast<double>(CalyxPacing::Get().KeptPressSec);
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

	if (Buffered.Kind == ECalyxBufferedKind::Primary)
	{
		Buffered.bQuickRelease = true;
	}
	else if (!Ctx.bDodging && CalyxCombatQuery::IsDrawing(StanceState, ActionState, SwapState, Ctx.Weapon, Ctx.Now))
	{
		LooseBowArrow(Ctx, OutEvents);
	}
}

void FCalyxCombatSim::SkillPressed(int32 Slot, const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	AdvanceTimersAndImpact(Ctx, OutEvents);
	if (!Ctx.bCanAct || Slot < 0 || Slot >= CalyxWeapons::SkillSlotCount)
	{
		return;
	}

	if (!Ctx.IsSkillAllowed(Ctx.Weapon, Slot))
	{
		return;
	}
	const ECalAction SkillAction = CalyxWeapons::Skill(Ctx.Weapon, Slot);
	if (SkillAction == ECalAction::None)
	{
		return;
	}

	const float CdLeft = CalyxCombatQuery::SkillWaitLeft(Cooldowns, SkillAction, Ctx.Now, Ctx.CooldownScale);
	float BufferWindow = CalyxPacing::Get().KeptPressSec;
	// Pressed during a thrust or a swing, a skill waits for the hit and then cuts the recovery, however early the press.
	if (CalyxCombatQuery::IsBasicAction(CalyxCombatQuery::ActiveAction(ActionState, Ctx.Now)))
	{
		const FCalMove& Basic = CalyxWeapons::Get(ActionState.Action);
		const float ToRecovery = static_cast<float>(ActionState.StartTime - Ctx.Now) + Basic.RecoveryStartSec * ActionState.Duration / BaseMoveDurationSec(Basic);
		BufferWindow = FMath::Max(BufferWindow, ToRecovery + static_cast<float>(CalyxCombatConstants::RepeatCatchUpSec));
	}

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
		bSecondaryLockoutUntilRelease = false;
		bSecondaryWaiting = false;

		if (CalyxCombatQuery::IsSecondaryCharging(StanceState, ActionState, SwapState, Ctx.Weapon, Ctx.Now))
		{
			if (Ctx.bCanAct && !Ctx.bDodging)
			{
				const float RawAlpha = CalyxCombatQuery::SecondaryCharge01(StanceState, ActionState, SwapState, Ctx.Weapon, Ctx.Now);
				const float MinTap = CalyxCombatQuery::SecondaryChargeMinTap(Ctx.Weapon);
				const float ChargeAlpha = FMath::Clamp(FMath::Max(MinTap, RawAlpha), 0.0f, 1.0f);
				ReleaseSecondaryCharge(Ctx, ChargeAlpha, OutEvents);
			}
			else
			{
				ClearSecondaryCharge(OutEvents);
			}
			return;
		}

		if (CalyxCombatQuery::IsHeldChannelAction(ActionState.Action))
		{
			ClearActiveAction(OutEvents);
			if (StanceState.bAiming)
			{
				StanceState.bAiming = false;
				OutEvents.bStateChanged = true;
			}
			return;
		}

		if (Buffered.Kind == ECalyxBufferedKind::Guard)
		{
			if (CalyxCombatQuery::IsSecondaryChargeWeapon(Ctx.Weapon))
			{
				Buffered.bQuickRelease = true;
			}
			else
			{
				Buffered.Clear();
			}
		}
		if (StanceState.bGuarding || StanceState.bAiming || StanceState.bCharging)
		{
			StanceState.bGuarding = false;
			StanceState.bAiming = false;
			StanceState.bCharging = false;
			StanceState.ChargeDuration = 0.0f;
			OutEvents.bStateChanged = true;
		}
		return;
	}

	if (!Ctx.bCanAct)
	{
		return;
	}

	bSecondaryHeld = true;
	bSecondaryLockoutUntilRelease = false;

	const bool bSwapping = CalyxCombatQuery::IsSwapping(SwapState, Ctx.Now);
	const ECalAction CurAction = CalyxCombatQuery::ActiveAction(ActionState, Ctx.Now);
	const bool bActiveMove = (CurAction != ECalAction::None);
	const float BufferWindow = CalyxPacing::Get().KeptPressSec;
	bSecondaryWaiting = bSwapping || bActiveMove || Ctx.bDodging;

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
			Buffered.ExpireTime = Ctx.Now + static_cast<double>(BufferWindow);
			Buffered.bQuickRelease = false;
		}
		return;
	}

	if (Ctx.Weapon == ECalyxWeapon::Spear)
	{
		// Blocking always works: it drops a thrust at once, and a skill from the moment it has hit.
		if (!bSwapping && !Ctx.bDodging && (!bActiveMove || CalyxCombatQuery::IsBasicAction(CurAction) || CanCancelRecovery(Ctx.Now)))
		{
			Buffered.Clear();
			bSecondaryWaiting = false;
			ClearActiveAction(OutEvents);
			if (!StanceState.bGuarding)
			{
				EnterGuard(Ctx.Now, OutEvents);
			}
		}
		else
		{
			Buffered.Kind = ECalyxBufferedKind::Guard;
			Buffered.SkillSlot = -1;
			Buffered.ExpireTime = Ctx.Now + static_cast<double>(BufferWindow);
			Buffered.bQuickRelease = false;
		}
		return;
	}

	if (CalyxCombatQuery::IsSecondaryChargeWeapon(Ctx.Weapon))
	{
		if (CalyxCombatQuery::IsSecondaryCharging(StanceState, ActionState, SwapState, Ctx.Weapon, Ctx.Now))
		{
			return;
		}
		const ECalAction SecondaryAct = CalyxWeapons::Secondary(Ctx.Weapon);
		const float CdLeft = CalyxCombatQuery::CooldownLeft(Cooldowns, SecondaryAct, Ctx.Now, Ctx.CooldownScale);
		if (!bSwapping && !bActiveMove && !Ctx.bDodging && CdLeft <= 0.0f)
		{
			Buffered.Clear();
			StartSecondaryCharge(Ctx, false, OutEvents);
		}
		else if (CdLeft <= BufferWindow + static_cast<float>(GTimeEpsilon))
		{
			Buffered.Kind = ECalyxBufferedKind::Guard;
			Buffered.SkillSlot = -1;
			Buffered.ExpireTime = Ctx.Now + static_cast<double>(BufferWindow);
			Buffered.bQuickRelease = false;
		}
		return;
	}

	if (Ctx.Weapon == ECalyxWeapon::Mender)
	{
		if (CurAction == ECalAction::HealBeam)
		{
			return;
		}
		const float CdLeft = CalyxCombatQuery::CooldownLeft(Cooldowns, ECalAction::HealBeam, Ctx.Now, Ctx.CooldownScale);
		if (!bSwapping && !bActiveMove && !Ctx.bDodging && CdLeft <= 0.0f)
		{
			Buffered.Clear();
			StartChannelAction(ECalAction::HealBeam, Ctx, true, OutEvents);
		}
		else if (CdLeft <= BufferWindow + static_cast<float>(GTimeEpsilon))
		{
			Buffered.Kind = ECalyxBufferedKind::Guard;
			Buffered.SkillSlot = -1;
			Buffered.ExpireTime = Ctx.Now + static_cast<double>(BufferWindow);
			Buffered.bQuickRelease = false;
		}
	}
}

void FCalyxCombatSim::RequestSwap(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	AdvanceTimersAndImpact(Ctx, OutEvents);
	if (!Ctx.bCanAct)
	{
		return;
	}

	// Swap timer can advance during a dodge roll and can cancel active channels/charges; non-channel attacks buffer.
	if (CanStartSwap(Ctx.Now))
	{
		Buffered.Clear();
		StartSwap(Ctx, OutEvents);
	}
	else
	{
		// Held until the attack in hand is over, however early the press: a swap is never lost to a long swing.
		const double Busy = CalyxCombatQuery::ActiveAction(ActionState, Ctx.Now) != ECalAction::None
			? ActionState.StartTime + static_cast<double>(ActionState.Duration) + CalyxCombatConstants::RepeatCatchUpSec
			: Ctx.Now;
		Buffered.Kind = ECalyxBufferedKind::Swap;
		Buffered.SkillSlot = -1;
		Buffered.ExpireTime = FMath::Max(Busy, Ctx.Now + static_cast<double>(CalyxPacing::Get().KeptPressSec));
		Buffered.bQuickRelease = false;
	}
}

void FCalyxCombatSim::CancelInput(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	AdvanceTimersAndImpact(Ctx, OutEvents);
	bPrimaryHeld = false;
	bSecondaryHeld = false;
	bSecondaryLockoutUntilRelease = false;
	bSecondaryWaiting = false;
	bLoosePending = false;
	Buffered.Clear();

	if (CalyxCombatQuery::IsChannelAction(ActionState.Action))
	{
		ClearActiveAction(OutEvents);
	}

	if (StanceState.bDrawing || StanceState.bGuarding || StanceState.bAiming || StanceState.bCharging)
	{
		StanceState.bDrawing = false;
		StanceState.bGuarding = false;
		StanceState.bAiming = false;
		StanceState.bCharging = false;
		StanceState.ChargeDuration = 0.0f;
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
			// Ensure dodge roll suppresses stances/charges and cancels channels or move recovery.
			if (StanceState.bDrawing || StanceState.bGuarding || StanceState.bAiming || StanceState.bCharging)
			{
				StanceState.bDrawing = false;
				StanceState.bGuarding = false;
				StanceState.bAiming = false;
				StanceState.bCharging = false;
				StanceState.ChargeDuration = 0.0f;
				OutEvents.bStateChanged = true;
			}
			bLoosePending = false;
			if (ActionState.Action != ECalAction::None && CanCancelRecovery(Ctx.Now))
			{
				EnterIdle(Ctx.Weapon, false, OutEvents);
			}
		}
		else
		{
			UpdateSteadyDraw(Ctx, OutEvents);
			TryConsumeBuffer(Ctx, OutEvents);
			// Re-evaluate weapon in case TryConsumeBuffer committed a swap on this tick.
			FCalyxCombatContext PostCtx = Ctx;
			if (OutEvents.bCommitSwap)
			{
				PostCtx.Weapon = OutEvents.NewWeapon;
			}
			ResumeHeldSecondary(PostCtx, OutEvents);
			RepeatHeldPrimary(PostCtx, OutEvents);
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

	// Cancel draw, guard, aim, secondary charge, active channels, and recovery-phase actions; never cancel swap or active windup.
	if (StanceState.bCharging && bSecondaryHeld)
	{
		bSecondaryLockoutUntilRelease = true;
	}
	if (CalyxCombatQuery::IsHeldChannelAction(ActionState.Action) && bSecondaryHeld)
	{
		bSecondaryLockoutUntilRelease = true;
	}
	if (StanceState.bDrawing || StanceState.bGuarding || StanceState.bAiming || StanceState.bCharging)
	{
		StanceState.bDrawing = false;
		StanceState.bGuarding = false;
		StanceState.bAiming = false;
		StanceState.bCharging = false;
		StanceState.ChargeDuration = 0.0f;
	}
	LowerBow(Ctx, OutEvents);
	if (ActionState.Action != ECalAction::None && CalyxCombatQuery::CanDodgeOut(ActionState, bImpactResolved, Ctx.Now))
	{
		EnterIdle(Ctx.Weapon, false, OutEvents);
	}
}

bool FCalyxCombatSim::LowerBow(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	bLoosePending = false;
	bool bLowered = StanceState.bDrawing;
	StanceState.bDrawing = false;
	StanceState.bSteady = false;
	if (CalyxCombatQuery::IsSkillDrawing(ActionState, Ctx.Now))
	{
		// No arrow left the string, so the skill is not spent. The shared second still is.
		Cooldowns.SetEndTime(ActionState.Action, GInactiveTimestamp);
		ClearActiveAction(OutEvents);
		bLowered = true;
	}
	OutEvents.bStateChanged |= bLowered;
	return bLowered;
}

bool FCalyxCombatSim::BreakHold(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	AdvanceTimersAndImpact(Ctx, OutEvents);
	bool bBroken = LowerBow(Ctx, OutEvents);
	const ECalAction Act = CalyxCombatQuery::ActiveAction(ActionState, Ctx.Now);
	const bool bBeam = Act == ECalAction::Beam || Act == ECalAction::HealBeam;
	if (StanceState.bCharging || bBeam)
	{
		if (bSecondaryHeld)
		{
			bSecondaryLockoutUntilRelease = true;
		}
		ClearSecondaryCharge(OutEvents);
		if (bBeam)
		{
			ClearActiveAction(OutEvents);
			StanceState.bAiming = false;
		}
		bBroken = true;
	}
	return bBroken;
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
		&& !CalyxCombatQuery::IsZoomAiming(StanceState, SwapState, Weapon, Now)
		&& !CalyxCombatQuery::IsSecondaryCharging(StanceState, ActionState, SwapState, Weapon, Now)
		&& CalyxCombatQuery::ActiveAction(ActionState, Now) == ECalAction::None;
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
	// Everything gives way to a dodge except a skill that has begun and not yet hit.
	return CalyxCombatQuery::CanDodgeOut(ActionState, bImpactResolved, Ctx.Now);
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
		bSecondaryLockoutUntilRelease = false;
		bSecondaryWaiting = false;
		bLoosePending = false;
		Buffered.Clear();
		ClearActiveAction(OutEvents);
		if (StanceState.bDrawing || StanceState.bGuarding || StanceState.bAiming || StanceState.bCharging)
		{
			StanceState.bDrawing = false;
			StanceState.bGuarding = false;
			StanceState.bAiming = false;
			StanceState.bCharging = false;
			StanceState.ChargeDuration = 0.0f;
			OutEvents.bStateChanged = true;
		}
		if (ComboStepIndex != 0)
		{
			ComboStepIndex = 0;
			ComboExpireTime = GInactiveTimestamp;
			OutEvents.bStateChanged = true;
		}
		if (OverdriveEndTime > GInactiveTimestamp)
		{
			OverdriveEndTime = GInactiveTimestamp;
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

	// Enforce weapon-ownership invariants if equipped weapon changed externally (e.g. camp armory swap).
	if (StanceState.bDrawing && Ctx.Weapon != ECalyxWeapon::Bow)
	{
		StanceState.bDrawing = false;
		bLoosePending = false;
		OutEvents.bStateChanged = true;
	}
	if (StanceState.bGuarding && Ctx.Weapon != ECalyxWeapon::Spear)
	{
		StanceState.bGuarding = false;
		StanceState.bAiming = false;
		OutEvents.bStateChanged = true;
	}
	if (StanceState.bCharging && !CalyxCombatQuery::IsSecondaryChargeWeapon(Ctx.Weapon))
	{
		ClearSecondaryCharge(OutEvents);
	}
	if (ComboStepIndex != 0 && Ctx.Weapon != ECalyxWeapon::Spear)
	{
		ComboStepIndex = 0;
		ComboExpireTime = GInactiveTimestamp;
		OutEvents.bStateChanged = true;
	}
	if (OverdriveEndTime > GInactiveTimestamp && Ctx.Weapon != ECalyxWeapon::Maul)
	{
		OverdriveEndTime = GInactiveTimestamp;
		OutEvents.bStateChanged = true;
	}
	if (ActionState.Action != ECalAction::None && CalyxWeapons::WeaponFor(ActionState.Action) != Ctx.Weapon)
	{
		const bool bWasHeldChannel = CalyxCombatQuery::IsHeldChannelAction(ActionState.Action);
		ClearActiveAction(OutEvents);
		if (bWasHeldChannel && StanceState.bAiming)
		{
			StanceState.bAiming = false;
			OutEvents.bStateChanged = true;
		}
	}

	// Expire combo chain window.
	if (ComboStepIndex != 0 && Ctx.Now + GTimeEpsilon >= ComboExpireTime)
	{
		ComboStepIndex = 0;
		ComboExpireTime = GInactiveTimestamp;
		OutEvents.bStateChanged = true;
	}

	// Auto-release secondary press-hold-release charge when full charge is reached.
	if (CalyxCombatQuery::IsSecondaryCharging(StanceState, ActionState, SwapState, Ctx.Weapon, Ctx.Now) && !Ctx.bDodging)
	{
		const double Elapsed = Ctx.Now - StanceState.ChargeStartTime;
		const double FullDur = static_cast<double>(StanceState.ChargeDuration > 0.0f
			? StanceState.ChargeDuration
			: CalyxCombatQuery::SecondaryChargeDurationSec(Ctx.Weapon, OverdriveEndTime, Ctx.Now));
		if (FullDur <= 0.0 || Elapsed + GTimeEpsilon >= FullDur)
		{
			if (bSecondaryHeld)
			{
				bSecondaryLockoutUntilRelease = true;
			}
			ReleaseSecondaryCharge(Ctx, 1.0f, OutEvents);
		}
	}

	// A string let go too early looses by itself as soon as the arrow can leave.
	if (bLoosePending && !Ctx.bDodging && CalyxCombatQuery::IsDrawing(StanceState, ActionState, SwapState, Ctx.Weapon, Ctx.Now))
	{
		LooseBowArrow(Ctx, OutEvents);
	}

	// Advance active move or bounded channel; resolve hits before expiry so hitches never skip impacts.
	if (ActionState.Action != ECalAction::None && ActionState.Duration > 0.0f)
	{
		const double Elapsed = Ctx.Now - ActionState.StartTime;
		if (CalyxCombatQuery::IsChannelAction(ActionState.Action))
		{
			AdvanceChannelTicks(Ctx, Elapsed, OutEvents);

			if (Elapsed + GTimeEpsilon >= static_cast<double>(ActionState.Duration))
			{
				const bool bWasHeldChannel = CalyxCombatQuery::IsHeldChannelAction(ActionState.Action);
				ClearActiveAction(OutEvents);
				if (bWasHeldChannel)
				{
					if (StanceState.bAiming)
					{
						StanceState.bAiming = false;
						OutEvents.bStateChanged = true;
					}
					if (bSecondaryHeld)
					{
						bSecondaryLockoutUntilRelease = true;
					}
				}
			}
		}
		else
		{
			if (!bImpactResolved && ActionWindupSec > 0.0f && Elapsed + GTimeEpsilon >= static_cast<double>(ActionWindupSec))
			{
				ResolvePendingImpact(Ctx, OutEvents);
			}

			if (Elapsed + GTimeEpsilon >= static_cast<double>(ActionState.Duration))
			{
				const ECalAction Finished = ActionState.Action;
				ClearActiveAction(OutEvents);
				if (Finished == ECalAction::Thrust3)
				{
					ComboStepIndex = 0;
					ComboExpireTime = GInactiveTimestamp;
				}
			}
		}
	}

	// Expire a stale kept press.
	if (Buffered.IsSet() && Ctx.Now > Buffered.ExpireTime + GTimeEpsilon)
	{
		Buffered.Clear();
	}
}

void FCalyxCombatSim::AdvanceChannelTicks(const FCalyxCombatContext& Ctx, double Elapsed, FCalyxCombatStepEvents& OutEvents)
{
	if (ChannelMaxTicks <= 0 || ChannelTickIntervalSec <= 0.0f)
	{
		return;
	}

	const ECalAction Act = ActionState.Action;
	const double ClampedElapsed = FMath::Min(Elapsed, static_cast<double>(ActionState.Duration));

	while (ChannelTicksEmitted < ChannelMaxTicks)
	{
		const double NextTickOffset = static_cast<double>(ChannelFirstTickSec)
			+ static_cast<double>(ChannelTicksEmitted) * static_cast<double>(ChannelTickIntervalSec);
		if (NextTickOffset > static_cast<double>(ChannelActiveEndSec) + GTimeEpsilon)
		{
			break;
		}
		if (ClampedElapsed + GTimeEpsilon < NextTickOffset)
		{
			break;
		}

		const double TickTime = ActionState.StartTime + NextTickOffset;
		const float TickProgress = (ChannelMaxTicks > 1)
			? FMath::Clamp(static_cast<float>(ChannelTicksEmitted) / static_cast<float>(ChannelMaxTicks - 1), 0.0f, 1.0f)
			: 1.0f;
		const bool bTickEmpowered = (Act == ECalAction::Whirlwind)
			&& CalyxCombatQuery::IsOverdriveActive(OverdriveEndTime, Ctx.Weapon, TickTime);

		if (Act == ECalAction::Whirlwind && ActionState.bEmpowered != bTickEmpowered)
		{
			ActionState.bEmpowered = bTickEmpowered;
			OutEvents.bStateChanged = true;
		}

		OutEvents.ResolvedMoves.Add(FCalyxResolveMoveEvent{ Act, TickProgress, bTickEmpowered });
		ChannelTicksEmitted += 1;
		bImpactResolved = true;
	}
}

void FCalyxCombatSim::ResolvePendingImpact(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	bImpactResolved = true;
	const ECalAction Act = ActionState.Action;
	const FCalMove& Move = CalyxWeapons::Get(Act);
	const float DrawAlpha = PendingDrawAlpha;
	PendingDrawAlpha = 0.0f;
	// On an arrow this says it was drawn standing still.
	bool bEmpowered = IsSkillArrow(Act) && StanceState.bSteady;
	if (IsSkillArrow(Act) && StanceState.bSteady)
	{
		StanceState.bSteady = false;
		OutEvents.bStateChanged = true;
	}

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
	else if (Act == ECalAction::Overdrive)
	{
		const float TableDur = CalyxWeapons::Maul().Overdrive.DurationSec;
		const float BuffDuration = (TableDur > 0.0f)
			? TableDur
			: ((Move.FieldDurationSec > 0.0f) ? Move.FieldDurationSec : CalyxCombatConstants::OverdriveDefaultDurationSec);
		OverdriveEndTime = FMath::Max(OverdriveEndTime, Ctx.Now + static_cast<double>(BuffDuration));
		bEmpowered = true;
		ActionState.bEmpowered = true;
		OutEvents.bStateChanged = true;
	}
	else if (IsMaulOffensiveAction(Act))
	{
		bEmpowered = CalyxCombatQuery::IsOverdriveActive(OverdriveEndTime, Ctx.Weapon, Ctx.Now);
		if (ActionState.bEmpowered != bEmpowered)
		{
			ActionState.bEmpowered = bEmpowered;
			OutEvents.bStateChanged = true;
		}
	}

	OutEvents.ResolvedMoves.Add(FCalyxResolveMoveEvent{ Act, DrawAlpha, bEmpowered });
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
		if (!Ctx.IsSkillAllowed(Ctx.Weapon, Slot))
		{
			Buffered.Clear();
			break;
		}
		const ECalAction SkillAction = CalyxWeapons::Skill(Ctx.Weapon, Slot);
		if (SkillAction != ECalAction::None
			&& CanStartSkill(Ctx.Now)
			&& CalyxCombatQuery::SkillWaitLeft(Cooldowns, SkillAction, Ctx.Now, Ctx.CooldownScale) <= 0.0f)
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

		if (CalyxCombatQuery::IsSecondaryChargeWeapon(Ctx.Weapon))
		{
			const ECalAction SecondaryAct = CalyxWeapons::Secondary(Ctx.Weapon);
			const float CdLeft = CalyxCombatQuery::CooldownLeft(Cooldowns, SecondaryAct, Ctx.Now, Ctx.CooldownScale);
			if (!bSecondaryHeld && !Buffered.bQuickRelease)
			{
				Buffered.Clear();
			}
			else if (!bSwapping && !bActiveMove && CdLeft <= 0.0f)
			{
				const bool bQuick = Buffered.bQuickRelease;
				Buffered.Clear();
				StartSecondaryCharge(Ctx, bQuick, OutEvents);
			}
			break;
		}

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
		else if (Ctx.Weapon == ECalyxWeapon::Mender && !bSwapping && !bActiveMove
			&& CalyxCombatQuery::CooldownLeft(Cooldowns, ECalAction::HealBeam, Ctx.Now, Ctx.CooldownScale) <= 0.0f)
		{
			Buffered.Clear();
			StartChannelAction(ECalAction::HealBeam, Ctx, true, OutEvents);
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
	if (!bSecondaryHeld || bSecondaryLockoutUntilRelease)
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

	const bool bIdle = CalyxCombatQuery::ActiveAction(ActionState, Ctx.Now) == ECalAction::None;

	// Spear: raise guard whenever idle, and out of a skill's recovery if the press came during the skill.
	if (Ctx.Weapon == ECalyxWeapon::Spear)
	{
		if (!StanceState.bGuarding && (bIdle || (bSecondaryWaiting && CanCancelRecovery(Ctx.Now))))
		{
			bSecondaryWaiting = false;
			ClearActiveAction(OutEvents);
			EnterGuard(Ctx.Now, OutEvents);
		}
		return;
	}

	// Maul, Pulse and Mender need a press of their own: a hold left over from before a swap or a full charge starts nothing.
	if (!bSecondaryWaiting || !bIdle || Buffered.IsSet())
	{
		return;
	}
	bSecondaryWaiting = false;
	if (CalyxCombatQuery::IsSecondaryChargeWeapon(Ctx.Weapon) && !StanceState.bCharging)
	{
		StartSecondaryCharge(Ctx, false, OutEvents);
	}
	else if (Ctx.Weapon == ECalyxWeapon::Mender)
	{
		StartChannelAction(ECalAction::HealBeam, Ctx, true, OutEvents);
	}
}

/** Holding the attack button keeps attacking at the weapon's pace. */
void FCalyxCombatSim::RepeatHeldPrimary(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	if (!bPrimaryHeld || Buffered.IsSet() || StanceState.bGuarding || !CanStartPrimary(Ctx.Now, Ctx.Weapon))
	{
		return;
	}
	// A jump lowered the bow. It comes back up once there is ground to stand on.
	if (Ctx.Weapon == ECalyxWeapon::Bow && !Ctx.bGrounded)
	{
		return;
	}
	StartPrimary(Ctx, false, OutEvents);
}

/** A draw made standing still is faster. Taking a step gives that up, without the string ever moving forward again. */
void FCalyxCombatSim::UpdateSteadyDraw(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	const bool bArrow = CalyxCombatQuery::IsDrawing(StanceState, ActionState, SwapState, Ctx.Weapon, Ctx.Now);
	const bool bSkill = !bArrow && CalyxCombatQuery::IsSkillDrawing(ActionState, Ctx.Now);
	if (!bArrow && !bSkill)
	{
		return;
	}
	const FCalPacing& Rules = CalyxPacing::Get();
	if (StanceState.bSteady)
	{
		if (Ctx.bStill)
		{
			return;
		}
		StanceState.bSteady = false;
		if (bArrow)
		{
			const double Draw = CalyxCombatQuery::Draw01(StanceState, ActionState, SwapState, Ctx.Weapon, Ctx.Now);
			StanceState.DrawDuration = CalyxPacing::Scaled(Rules.FullDrawSec);
			StanceState.DrawStartTime = Ctx.Now - Draw * static_cast<double>(StanceState.DrawDuration);
		}
		OutEvents.bStateChanged = true;
		return;
	}
	const double Began = bArrow ? StanceState.DrawStartTime : ActionState.StartTime;
	if (!Ctx.bStill || Ctx.Now - Began > CalyxCombatConstants::SteadySettleSec)
	{
		return;
	}
	StanceState.bSteady = true;
	if (bArrow)
	{
		StanceState.DrawDuration = CalyxPacing::Scaled(Rules.FullDrawSec * Rules.SteadyDrawTimeScale);
	}
	else
	{
		// A skill arrow is one action from draw to recovery, so its head start comes off the front.
		ActionState.StartTime -= static_cast<double>(CalyxCombatQuery::WindupSec(ActionState) * (1.0f - Rules.SteadyDrawTimeScale));
	}
	OutEvents.bStateChanged = true;
}

void FCalyxCombatSim::StartSharedCooldown(double Now)
{
	Cooldowns.SharedEndTime = FMath::Max(Cooldowns.SharedEndTime, Now + static_cast<double>(CalyxPacing::Get().SharedCooldownSec));
}

/** When an attack that was waiting its turn really began. Frames come late; the weapon's pace should not. */
double FCalyxCombatSim::PacedStart(double Now) const
{
	return NextPrimaryTime < Now && Now - NextPrimaryTime < CalyxCombatConstants::RepeatCatchUpSec ? NextPrimaryTime : Now;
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
	if (CalyxCombatQuery::IsSecondaryCharging(StanceState, ActionState, SwapState, Weapon, Now))
	{
		return false;
	}
	// However the last attack was cut short, the next one waits for the weapon.
	if (Now + GTimeEpsilon < NextPrimaryTime)
	{
		return false;
	}
	const ECalAction Act = CalyxCombatQuery::ActiveAction(ActionState, Now);
	if (Act == ECalAction::None)
	{
		return !(Weapon == ECalyxWeapon::Bow && StanceState.bDrawing);
	}
	if (Weapon == ECalyxWeapon::Spear && (Act == ECalAction::Thrust1 || Act == ECalAction::Thrust2))
	{
		const double Elapsed = Now - ActionState.StartTime;
		return ActionChainSec > 0.0f && Elapsed + GTimeEpsilon >= static_cast<double>(ActionChainSec);
	}
	if (Weapon != ECalyxWeapon::Spear && Weapon != ECalyxWeapon::Bow && Act == CalyxWeapons::Primary(Weapon))
	{
		const double Elapsed = Now - ActionState.StartTime;
		return ActionChainSec > 0.0f
			&& ActionChainSec < ActionState.Duration - 1e-4f
			&& Elapsed + GTimeEpsilon >= static_cast<double>(ActionChainSec);
	}
	return false;
}

bool FCalyxCombatSim::CanStartSwap(double Now) const
{
	if (CalyxCombatQuery::IsSwapping(SwapState, Now))
	{
		return false;
	}
	const ECalAction Act = CalyxCombatQuery::ActiveAction(ActionState, Now);
	return Act == ECalAction::None || CalyxCombatQuery::IsChannelAction(Act);
}

bool FCalyxCombatSim::CanStartSkill(double Now) const
{
	if (CalyxCombatQuery::IsSwapping(SwapState, Now))
	{
		return false;
	}
	const ECalAction Act = CalyxCombatQuery::ActiveAction(ActionState, Now);
	return Act == ECalAction::None
		|| CalyxCombatQuery::IsHeldChannelAction(Act)
		|| (CalyxCombatQuery::IsBasicAction(Act) && CanCancelRecovery(Now));
}

void FCalyxCombatSim::EnterIdle(ECalyxWeapon Weapon, bool bKeepBowAim, FCalyxCombatStepEvents& OutEvents)
{
	ClearActiveAction(OutEvents);

	StanceState.bDrawing = false;
	StanceState.bGuarding = false;
	StanceState.bCharging = false;
	StanceState.ChargeDuration = 0.0f;
	StanceState.bAiming = (Weapon == ECalyxWeapon::Bow && bKeepBowAim && bSecondaryHeld);
	OutEvents.bStateChanged = true;
}

void FCalyxCombatSim::EnterGuard(double Now, FCalyxCombatStepEvents& OutEvents)
{
	StanceState.bDrawing = false;
	StanceState.bGuarding = true;
	StanceState.GuardStartTime = Now;
	StanceState.bCharging = false;
	StanceState.ChargeDuration = 0.0f;
	StanceState.bAiming = true;
	OutEvents.bStateChanged = true;
}

void FCalyxCombatSim::StartSecondaryCharge(const FCalyxCombatContext& Ctx, bool bQuickRelease, FCalyxCombatStepEvents& OutEvents)
{
	const float ChargeDur = CalyxCombatQuery::SecondaryChargeDurationSec(Ctx.Weapon, OverdriveEndTime, Ctx.Now);

	bSecondaryWaiting = false;
	StanceState.bDrawing = false;
	StanceState.bGuarding = false;
	StanceState.bCharging = true;
	StanceState.ChargeStartTime = Ctx.Now;
	StanceState.ChargeDuration = ChargeDur;
	StanceState.bAiming = true;
	OutEvents.bStateChanged = true;

	if (bQuickRelease)
	{
		ReleaseSecondaryCharge(Ctx, CalyxCombatQuery::SecondaryChargeMinTap(Ctx.Weapon), OutEvents);
	}
}

void FCalyxCombatSim::ReleaseSecondaryCharge(const FCalyxCombatContext& Ctx, float ChargeAlpha, FCalyxCombatStepEvents& OutEvents)
{
	const ECalAction SecondaryAct = CalyxWeapons::Secondary(Ctx.Weapon);
	StanceState.bDrawing = false;
	StanceState.bGuarding = false;
	StanceState.bCharging = false;
	StanceState.ChargeDuration = 0.0f;
	StanceState.bAiming = false;

	if (SecondaryAct == ECalAction::None || !CalyxWeapons::IsValid(SecondaryAct))
	{
		OutEvents.bStateChanged = true;
		return;
	}

	const FCalMove& Move = CalyxWeapons::Get(SecondaryAct);
	if (Move.CooldownSec > 0.0f)
	{
		const float EffectiveCd = CalyxCombatQuery::ScaledCooldownSec(SecondaryAct, Ctx.CooldownScale);
		Cooldowns.SetEndTime(SecondaryAct, Ctx.Now + static_cast<double>(EffectiveCd));
	}

	const float MinTap = CalyxCombatQuery::SecondaryChargeMinTap(Ctx.Weapon);
	const float ClampedAlpha = FMath::Clamp(ChargeAlpha, MinTap, 1.0f);
	const float SpeedScale = PlaySpeed(SecondaryAct, OverdriveEndTime, Ctx.Weapon, Ctx.Now);
	const float BaseDur = BaseMoveDurationSec(Move);
	const float EffDur = BaseDur / SpeedScale;
	const float EffWindup = Move.WindupSec / SpeedScale;

	ClearChannelRuntime();
	ActionState.Serial += 1;
	ActionState.Action = SecondaryAct;
	ActionState.StartTime = Ctx.Now;
	ActionState.Duration = EffDur;
	NextPrimaryTime = Ctx.Now + static_cast<double>(EffDur);
	ActionState.bEmpowered = IsMaulOffensiveAction(SecondaryAct)
		&& CalyxCombatQuery::IsOverdriveActive(OverdriveEndTime, Ctx.Weapon, Ctx.Now);

	ActionWindupSec = EffWindup;
	ActionChainSec = 0.0f;
	PendingDrawAlpha = ClampedAlpha;

	OutEvents.PoseAction = SecondaryAct;
	OutEvents.bStateChanged = true;

	if (ActionWindupSec <= 0.0f)
	{
		ResolvePendingImpact(Ctx, OutEvents);
	}
	else
	{
		bImpactResolved = false;
	}
}

void FCalyxCombatSim::StartChannelAction(ECalAction ChannelAction, const FCalyxCombatContext& Ctx, bool bSetAiming, FCalyxCombatStepEvents& OutEvents)
{
	const FCalMove& Move = CalyxWeapons::Get(ChannelAction);
	if (Move.CooldownSec > 0.0f)
	{
		const float EffectiveCd = CalyxCombatQuery::ScaledCooldownSec(ChannelAction, Ctx.CooldownScale);
		Cooldowns.SetEndTime(ChannelAction, Ctx.Now + static_cast<double>(EffectiveCd));
	}

	if (IsSkillAction(ChannelAction))
	{
		StartSharedCooldown(Ctx.Now);
	}
	bSecondaryWaiting = false;

	const float SpeedScale = PlaySpeed(ChannelAction, OverdriveEndTime, Ctx.Weapon, Ctx.Now);
	const FCalyxChannelSchedule Sched = CalyxCombatQuery::ComputeChannelSchedule(ChannelAction, SpeedScale);

	StanceState.bDrawing = false;
	StanceState.bGuarding = false;
	StanceState.bCharging = false;
	StanceState.ChargeDuration = 0.0f;
	StanceState.bAiming = bSetAiming;

	ComboStepIndex = 0;
	ComboExpireTime = GInactiveTimestamp;

	ActionState.Serial += 1;
	ActionState.Action = ChannelAction;
	ActionState.StartTime = Ctx.Now;
	ActionState.Duration = Sched.DurationSec;
	ActionState.bEmpowered = (ChannelAction == ECalAction::Whirlwind)
		&& CalyxCombatQuery::IsOverdriveActive(OverdriveEndTime, Ctx.Weapon, Ctx.Now);

	bImpactResolved = false;
	PendingDrawAlpha = 0.0f;
	ActionWindupSec = 0.0f;
	ActionChainSec = 0.0f;

	ChannelTicksEmitted = 0;
	ChannelFirstTickSec = Sched.FirstTickSec;
	ChannelTickIntervalSec = Sched.TickIntervalSec;
	ChannelActiveEndSec = Sched.ActiveEndSec;
	ChannelMaxTicks = Sched.MaxTicks;

	OutEvents.PoseAction = ChannelAction;
	OutEvents.bStateChanged = true;

	// Emit tick 0 immediately if the channel has zero windup (e.g. HealBeam).
	if (ChannelFirstTickSec <= 0.0f)
	{
		AdvanceChannelTicks(Ctx, 0.0, OutEvents);
	}
}

void FCalyxCombatSim::StartPrimary(const FCalyxCombatContext& Ctx, bool bQuickRelease, FCalyxCombatStepEvents& OutEvents)
{
	if (Ctx.Weapon == ECalyxWeapon::Spear)
	{
		const int32 Idx = static_cast<int32>(ComboStepIndex) % CalyxWeapons::ComboCount;
		const ECalAction StepAction = CalyxWeapons::ComboStep(Idx);
		const FCalMove& Move = CalyxWeapons::Get(StepAction);
		const float Speed = PlaySpeed(StepAction, OverdriveEndTime, Ctx.Weapon, Ctx.Now);
		const double Start = PacedStart(Ctx.Now);

		StanceState.bDrawing = false;
		StanceState.bGuarding = false;
		StanceState.bCharging = false;
		StanceState.ChargeDuration = 0.0f;
		StanceState.bAiming = false;

		ClearChannelRuntime();
		ActionState.Serial += 1;
		ActionState.Action = StepAction;
		ActionState.StartTime = Start;
		ActionState.Duration = Move.DurationSec / Speed;
		ActionState.bEmpowered = false;
		bImpactResolved = false;
		PendingDrawAlpha = 0.0f;
		ActionWindupSec = Move.WindupSec / Speed;
		ActionChainSec = Move.ChainSec / Speed;
		NextPrimaryTime = Start + static_cast<double>(ActionChainSec > 0.0f ? FMath::Min(ActionChainSec, ActionState.Duration) : ActionState.Duration);

		ComboStepIndex = static_cast<uint8>((Idx + 1) % CalyxWeapons::ComboCount);
		ComboExpireTime = Start + static_cast<double>(ActionState.Duration) + static_cast<double>(CalyxWeapons::Spear().ComboResetSec);

		OutEvents.PoseAction = StepAction;
		OutEvents.bStateChanged = true;
		return;
	}

	if (Ctx.Weapon == ECalyxWeapon::Bow)
	{
		const FCalPacing& Rules = CalyxPacing::Get();
		StanceState.bDrawing = true;
		StanceState.DrawStartTime = PacedStart(Ctx.Now);
		StanceState.bSteady = Ctx.bStill;
		StanceState.DrawDuration = CalyxPacing::Scaled(Rules.FullDrawSec * (Ctx.bStill ? Rules.SteadyDrawTimeScale : 1.0f));
		bLoosePending = false;
		StanceState.bGuarding = false;
		StanceState.bCharging = false;
		StanceState.ChargeDuration = 0.0f;
		StanceState.bAiming = bSecondaryHeld;
		OutEvents.bStateChanged = true;

		if (bQuickRelease)
		{
			LooseBowArrow(Ctx, OutEvents);
		}
		return;
	}

	// Shock-Maul (MaulSwing), Pulse-Staff (PulseBolt), Mender's Staff (MenderBolt)
	const ECalAction PrimaryAct = CalyxWeapons::Primary(Ctx.Weapon);
	if (PrimaryAct == ECalAction::None || !CalyxWeapons::IsValid(PrimaryAct))
	{
		return;
	}
	const FCalMove& Move = CalyxWeapons::Get(PrimaryAct);
	const float SpeedScale = PlaySpeed(PrimaryAct, OverdriveEndTime, Ctx.Weapon, Ctx.Now);
	const double Start = PacedStart(Ctx.Now);
	const float BaseDur = BaseMoveDurationSec(Move);
	const float EffDur = BaseDur / SpeedScale;
	const float EffWindup = Move.WindupSec / SpeedScale;
	const float EffChain = (Move.ChainSec > 0.0f) ? (Move.ChainSec / SpeedScale) : 0.0f;

	StanceState.bDrawing = false;
	StanceState.bGuarding = false;
	StanceState.bCharging = false;
	StanceState.ChargeDuration = 0.0f;
	StanceState.bAiming = false;

	ClearChannelRuntime();
	ActionState.Serial += 1;
	ActionState.Action = PrimaryAct;
	ActionState.StartTime = Start;
	ActionState.Duration = EffDur;
	NextPrimaryTime = Start + static_cast<double>(EffChain > 0.0f ? FMath::Min(EffChain, EffDur) : EffDur);
	ActionState.bEmpowered = IsMaulOffensiveAction(PrimaryAct)
		&& CalyxCombatQuery::IsOverdriveActive(OverdriveEndTime, Ctx.Weapon, Ctx.Now);
	PendingDrawAlpha = 0.0f;
	ActionWindupSec = EffWindup;
	ActionChainSec = EffChain;

	OutEvents.PoseAction = PrimaryAct;
	OutEvents.bStateChanged = true;

	if (ActionWindupSec <= 0.0f)
	{
		ResolvePendingImpact(Ctx, OutEvents);
	}
	else
	{
		bImpactResolved = false;
	}
}

void FCalyxCombatSim::LooseBowArrow(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	const float RawDraw = CalyxCombatQuery::Draw01(StanceState, ActionState, SwapState, ECalyxWeapon::Bow, Ctx.Now);
	const FCalPacing& Rules = CalyxPacing::Get();
	if (RawDraw + 1e-4f < Rules.SnapDrawAt)
	{
		// Too soon for the arrow to leave. It goes by itself the moment it can.
		bLoosePending = true;
		return;
	}
	const float DrawAlpha = FMath::Clamp(FMath::Max(Rules.SnapDrawAt, RawDraw), 0.0f, 1.0f);
	const FCalMove& Move = CalyxWeapons::Get(ECalAction::Arrow);
	const bool bSteady = StanceState.bSteady && DrawAlpha + 1e-4f >= Rules.FullDrawAt;

	bLoosePending = false;
	StanceState.bSteady = false;
	StanceState.bDrawing = false;
	StanceState.bGuarding = false;
	StanceState.bCharging = false;
	StanceState.ChargeDuration = 0.0f;
	StanceState.bAiming = bSecondaryHeld;

	ClearChannelRuntime();
	ActionState.Serial += 1;
	ActionState.Action = ECalAction::Arrow;
	ActionState.StartTime = Ctx.Now;
	ActionState.Duration = CalyxPacing::Scaled(Move.DurationSec);
	ActionState.bEmpowered = bSteady;
	NextPrimaryTime = Ctx.Now + static_cast<double>(ActionState.Duration);
	bImpactResolved = true;
	PendingDrawAlpha = 0.0f;
	ActionWindupSec = 0.0f;
	ActionChainSec = 0.0f;

	OutEvents.PoseAction = ECalAction::Arrow;
	OutEvents.ResolvedMoves.Add(FCalyxResolveMoveEvent{ ECalAction::Arrow, DrawAlpha, bSteady });
	OutEvents.bStateChanged = true;
}

void FCalyxCombatSim::StartSwap(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	const ECalyxWeapon NewWeapon = Ctx.StowedWeapon();
	if (!CalyxRoster::Valid(NewWeapon) || NewWeapon == Ctx.Weapon)
	{
		return;
	}

	StartSharedCooldown(Ctx.Now);
	bLoosePending = false;
	bSecondaryWaiting = false;
	StanceState.bSteady = false;

	// Cancel any active channel cleanly with zero leaked ticks.
	if (CalyxCombatQuery::IsChannelAction(ActionState.Action))
	{
		ClearActiveAction(OutEvents);
	}

	// Prevent leftover RMB hold from triggering MaulSmash/PulseLob charge or HealBeam channel on the swapped weapon.
	if (bSecondaryHeld && NewWeapon != ECalyxWeapon::Spear && NewWeapon != ECalyxWeapon::Bow)
	{
		bSecondaryLockoutUntilRelease = true;
	}

	StanceState.bDrawing = false;
	StanceState.bGuarding = false;
	StanceState.bCharging = false;
	StanceState.ChargeDuration = 0.0f;
	StanceState.bAiming = false;

	ComboStepIndex = 0;
	ComboExpireTime = GInactiveTimestamp;

	// Stowing Shock-Maul ends Overdrive immediately so other roles cannot inherit Maul speed/shock.
	if (OverdriveEndTime > GInactiveTimestamp && NewWeapon != ECalyxWeapon::Maul)
	{
		OverdriveEndTime = GInactiveTimestamp;
	}

	SwapState.Serial += 1;
	SwapState.StartTime = Ctx.Now;
	SwapState.TargetWeapon = NewWeapon;

	OutEvents.bCommitSwap = true;
	OutEvents.NewWeapon = NewWeapon;
	OutEvents.bStateChanged = true;
}

void FCalyxCombatSim::StartSkill(int32 Slot, const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents)
{
	if (!Ctx.IsSkillAllowed(Ctx.Weapon, Slot))
	{
		return;
	}
	const ECalAction SkillAction = CalyxWeapons::Skill(Ctx.Weapon, Slot);
	if (SkillAction == ECalAction::None || !CalyxWeapons::IsValid(SkillAction))
	{
		return;
	}

	// Interrupt held secondary charge or HealBeam cleanly without leaking charge release or extra ticks.
	if ((StanceState.bCharging || CalyxCombatQuery::IsHeldChannelAction(ActionState.Action)) && bSecondaryHeld)
	{
		bSecondaryLockoutUntilRelease = true;
	}
	if (CalyxCombatQuery::IsHeldChannelAction(ActionState.Action))
	{
		ClearActiveAction(OutEvents);
	}

	if (CalyxCombatQuery::IsChannelAction(SkillAction))
	{
		StartChannelAction(SkillAction, Ctx, false, OutEvents);
		return;
	}

	const FCalMove& Move = CalyxWeapons::Get(SkillAction);
	if (Move.CooldownSec > 0.0f)
	{
		const float EffectiveCd = CalyxCombatQuery::ScaledCooldownSec(SkillAction, Ctx.CooldownScale);
		Cooldowns.SetEndTime(SkillAction, Ctx.Now + static_cast<double>(EffectiveCd));
	}
	StartSharedCooldown(Ctx.Now);
	ComboStepIndex = 0;
	ComboExpireTime = GInactiveTimestamp;

	StanceState.bDrawing = false;
	StanceState.bGuarding = false;
	StanceState.bCharging = false;
	StanceState.ChargeDuration = 0.0f;
	StanceState.bAiming = (Ctx.Weapon == ECalyxWeapon::Bow) && bSecondaryHeld;

	const float SpeedScale = PlaySpeed(SkillAction, OverdriveEndTime, Ctx.Weapon, Ctx.Now);
	const float BaseDur = BaseMoveDurationSec(Move);
	const float EffDur = BaseDur / SpeedScale;
	const float EffWindup = Move.WindupSec / SpeedScale;

	bLoosePending = false;
	StanceState.bSteady = false;
	ClearChannelRuntime();
	ActionState.Serial += 1;
	ActionState.Action = SkillAction;
	ActionState.StartTime = Ctx.Now;
	ActionState.Duration = EffDur;
	ActionState.bEmpowered = (SkillAction == ECalAction::Slam
		&& Move.EmpoweredChargeCost > 0
		&& static_cast<int32>(ChargeValue) >= Move.EmpoweredChargeCost)
		|| (SkillAction == ECalAction::Overdrive)
		|| (IsMaulOffensiveAction(SkillAction) && CalyxCombatQuery::IsOverdriveActive(OverdriveEndTime, Ctx.Weapon, Ctx.Now));

	PendingDrawAlpha = IsSkillArrow(SkillAction) ? 1.0f : 0.0f;
	ActionWindupSec = EffWindup;
	ActionChainSec = 0.0f;

	OutEvents.PoseAction = SkillAction;
	OutEvents.bStateChanged = true;

	if (IsMovementBurstAction(SkillAction) && Ctx.bGrounded && !Ctx.bDodging)
	{
		const FVector Dir2D = Ctx.AimDirection2D.GetSafeNormal2D();
		if (!Dir2D.IsNearlyZero() && !Dir2D.ContainsNaN())
		{
			OutEvents.bStartLunge = true;
			OutEvents.LungeDirection = Dir2D;
			if (SkillAction == ECalAction::Leap)
			{
				const FCalMaulLeap& LeapData = CalyxWeapons::Maul().Leap;
				OutEvents.LungeMaxDistanceCm = (LeapData.MaxDistanceCm > 0.0f)
					? LeapData.MaxDistanceCm
					: CalyxCombatConstants::LeapMaxDistanceCm;
				OutEvents.LungeSpeedCmPerSec = (LeapData.SpeedCmPerSec > 0.0f)
					? LeapData.SpeedCmPerSec
					: CalyxCombatConstants::LeapSpeedCmPerSec;
				// Keep the landing frame and travel in sync through Overdrive.
				OutEvents.LungeSpeedCmPerSec *= SpeedScale;
			}
			else
			{
				OutEvents.LungeMaxDistanceCm = CalyxCombatConstants::LungeMaxDistanceCm;
				OutEvents.LungeSpeedCmPerSec = CalyxCombatConstants::LungeSpeedCmPerSec;
			}
		}
	}

	if (ActionWindupSec <= 0.0f)
	{
		ResolvePendingImpact(Ctx, OutEvents);
	}
	else
	{
		bImpactResolved = false;
		UpdateSteadyDraw(Ctx, OutEvents);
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
	DOREPLIFETIME(UCalyxCombatComponent, OverdriveEndTime);
	DOREPLIFETIME(UCalyxCombatComponent, ChargeValue);
	DOREPLIFETIME_CONDITION(UCalyxCombatComponent, RepComboIndex, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxCombatComponent, Cooldowns, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxCombatComponent, StaminaState, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxCombatComponent, Pacing, COND_OwnerOnly);
}

void UCalyxCombatComponent::BeginPlay()
{
	Super::BeginPlay();

	const double Now = GetClockTime();
	if (HasOwnerAuthority())
	{
		Pacing = CalyxPacing::Get();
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
		GuessLocalAttack();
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
		ServerPrimaryReleased(CalyxBowView::Pack(CastChecked<ACalyxCharacter>(GetOwner())->GetControlRotation()));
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
		if (CooldownLeftForSlot(Slot) <= 0.0f)
		{
			GuessLocalAttack();
		}
		ServerSkillPressed(Slot, CalyxBowView::Pack(CastChecked<ACalyxCharacter>(GetOwner())->GetControlRotation()));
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
	if (Now < LocalAttackUntil)
	{
		return false;
	}
	const ECalyxWeapon Weapon = CurrentWeapon();
	const float RegenScale = CurrentRegenScale();
	return !CalyxCombatQuery::EvalExhausted(StaminaState, Now, RegenScale)
		&& CalyxCombatQuery::EvalStamina(StaminaState, Now, RegenScale) > 0.0f
		&& !CalyxCombatQuery::IsGuarding(StanceState, ActionState, SwapState, Weapon, Now)
		&& !CalyxCombatQuery::IsDrawing(StanceState, ActionState, SwapState, Weapon, Now)
		&& !CalyxCombatQuery::IsZoomAiming(StanceState, SwapState, Weapon, Now)
		&& !CalyxCombatQuery::IsSecondaryCharging(StanceState, ActionState, SwapState, Weapon, Now)
		&& CalyxCombatQuery::ActiveAction(ActionState, Now) == ECalAction::None;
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
	return CalyxCombatQuery::CanDodgeOut(ActionState, HasOwnerAuthority() ? Sim.bImpactResolved : true, Now);
}

/** The server stops a sprint when the attack reaches it. Stopping here first keeps the two from disagreeing about the last few steps. */
void UCalyxCombatComponent::GuessLocalAttack()
{
	LocalAttackUntil = GetClockTime() + CalyxCombatConstants::LocalAttackGuessSec;
	if (ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner()))
	{
		if (OwnerChar->bSprinting)
		{
			OwnerChar->SetSprinting(false);
		}
	}
}

ECalMoveClass UCalyxCombatComponent::MoveClass() const
{
	return CalyxCombatQuery::MoveClass(StanceState, ActionState, SwapState, CurrentWeapon(), GetClockTime());
}

bool UCalyxCombatComponent::CanJump() const
{
	switch (MoveClass())
	{
	case ECalMoveClass::Free:
		// Free feet also cover the moment after an arrow is loosed, which is still an attack.
		return CalyxCombatQuery::ActiveAction(ActionState, GetClockTime()) == ECalAction::None;
	case ECalMoveClass::Drawn:
	case ECalMoveClass::HealBeam:
		return true;
	default:
		return false;
	}
}

void UCalyxCombatComponent::OnJump()
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	FCalyxCombatStepEvents Events;
	Sim.LowerBow(BuildContext(), Events);
	FlushStepEvents(Events);
}

bool UCalyxCombatComponent::IsStepBlocked(const FVector& Direction2D) const
{
	const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	const float Step = CalyxPacing::Get().MeleeStepCm;
	return !OwnerChar || ResolveServerLungeDuration(*OwnerChar, Direction2D, Step, 1.0f) < Step - 1.0f;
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

/** How many times over a machine's level and the gap to this Seeker have raised its damage. */
static float DamageRaisedBy(const AActor* From, const AActor* Seeker)
{
	ECalMachine Kind;
	if (const AScrapHound* Hound = Cast<AScrapHound>(From)) Kind = Hound->Kind();
	else if (const AReachMachine* Animal = Cast<AReachMachine>(From)) Kind = Animal->Kind();
	else return CalyxMachines::GapBetween(From, Cast<ACalyxCharacter>(Seeker)).MachineDamage; // the Bellow-Bull's numbers are for its one level
	return CalyxMachines::GrowthScale(CalyxMachines::Growth().DamagePerLevel, CalyxMachines::Get(Kind).Level, CalyxMachines::LevelOf(From))
		* CalyxMachines::GapBetween(From, Cast<ACalyxCharacter>(Seeker)).MachineDamage;
}

int32 UCalyxCombatComponent::Mitigate(int32 Damage, const AActor* From)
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
	// Weight is judged before armor and block, so better gear does not turn a charge into a tap. What a shield or a dome stopped breaks nothing.
	if (Mitigated > 0 && CalyxCombatQuery::IsHeavyHit(Damage, DamageRaisedBy(From, GetOwner())))
	{
		FCalyxCombatStepEvents Events;
		Sim.BreakHold(BuildContext(), Events);
		FlushStepEvents(Events);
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
		++OwnerChar->CombatEpoch;
		OwnerChar->FireField.EndTime = -1000.0;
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
	const double Now = GetClockTime();
	return CalyxCombatQuery::IsSkillDrawing(ActionState, Now)
		? CalyxCombatQuery::SkillDraw01(ActionState, Now)
		: CalyxCombatQuery::Draw01(StanceState, ActionState, SwapState, CurrentWeapon(), Now);
}

bool UCalyxCombatComponent::IsSkillDrawing() const
{
	return CalyxCombatQuery::IsSkillDrawing(ActionState, GetClockTime());
}

bool UCalyxCombatComponent::IsSteadyDraw() const
{
	return StanceState.bSteady && (IsDrawing() || IsSkillDrawing());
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

bool UCalyxCombatComponent::IsSecondaryCharging() const
{
	return CalyxCombatQuery::IsSecondaryCharging(StanceState, ActionState, SwapState, CurrentWeapon(), GetClockTime());
}

float UCalyxCombatComponent::SecondaryCharge01() const
{
	return CalyxCombatQuery::SecondaryCharge01(StanceState, ActionState, SwapState, CurrentWeapon(), GetClockTime());
}

bool UCalyxCombatComponent::IsChanneling() const
{
	return CalyxCombatQuery::IsChanneling(ActionState, GetClockTime());
}

bool UCalyxCombatComponent::IsOverdriveActive() const
{
	return CalyxCombatQuery::IsOverdriveActive(OverdriveEndTime, CurrentWeapon(), GetClockTime());
}

float UCalyxCombatComponent::OverdriveTimeLeft() const
{
	return CalyxCombatQuery::OverdriveTimeLeft(OverdriveEndTime, CurrentWeapon(), GetClockTime());
}

float UCalyxCombatComponent::AttackSpeedScale() const
{
	return CalyxCombatQuery::AttackSpeedScale(OverdriveEndTime, CurrentWeapon(), GetClockTime());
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
	const ECalyxWeapon ActionWeapon = CalyxWeapons::WeaponFor(InAction);
	return CalyxCombatQuery::SkillWaitLeft(Cooldowns, InAction, GetClockTime(), CurrentCooldownScale(ActionWeapon));
}

float UCalyxCombatComponent::OwnCooldownLeft(ECalAction InAction) const
{
	return CalyxCombatQuery::CooldownLeft(Cooldowns, InAction, GetClockTime(), CurrentCooldownScale(CalyxWeapons::WeaponFor(InAction)));
}

float UCalyxCombatComponent::SharedCooldownLeft() const
{
	return CalyxCombatQuery::SharedCooldownLeft(Cooldowns, GetClockTime());
}

float UCalyxCombatComponent::CooldownLeftForSlot(int32 Slot) const
{
	if (Slot < 0 || Slot >= CalyxWeapons::SkillSlotCount)
	{
		return 0.0f;
	}
	return CooldownLeft(CalyxWeapons::Skill(CurrentWeapon(), Slot));
}

float UCalyxCombatComponent::CooldownFractionForSlot(int32 Slot) const
{
	if (Slot < 0 || Slot >= CalyxWeapons::SkillSlotCount)
	{
		return 0.0f;
	}
	const ECalyxWeapon Weapon = CurrentWeapon();
	const ECalAction SkillAction = CalyxWeapons::Skill(Weapon, Slot);
	const float MaxCd = CalyxCombatQuery::ScaledCooldownSec(SkillAction, CurrentCooldownScale(Weapon));
	if (MaxCd <= 0.0f)
	{
		return 0.0f;
	}
	return FMath::Clamp(OwnCooldownLeft(SkillAction) / MaxCd, 0.0f, 1.0f);
}

bool UCalyxCombatComponent::IsSkillUnlocked(ECalAction InAction) const
{
	if (!IsSkillAction(InAction))
	{
		return true;
	}
	const FCalMove& Move = CalyxWeapons::Get(InAction);
	return CalyxCombatStats::AllowsSkill(Cast<ACalyxCharacter>(GetOwner()), CalyxWeapons::WeaponFor(InAction), Move.SkillSlot);
}

bool UCalyxCombatComponent::IsSkillUnlockedForSlot(int32 Slot) const
{
	return CalyxCombatStats::AllowsSkill(Cast<ACalyxCharacter>(GetOwner()), CurrentWeapon(), Slot);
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
			if (OtherCombat->IsPointInsideOwnDome(MyLoc) && CalyxAid::Allied(Cast<ACalyxCharacter>(Owner), OtherChar))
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
	// On clients, RecoveryStartSec is strictly greater than WindupSec for every non-channel move,
	// and channels are always recovery-cancellable.
	return CalyxCombatQuery::CanRecoveryCancel(ActionState, true, Now);
}

ECalyxWeapon UCalyxCombatComponent::CurrentWeapon() const
{
	if (const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner()))
	{
		if (CalyxRoster::Valid(OwnerChar->Weapon))
		{
			return OwnerChar->Weapon;
		}
	}
	return ECalyxWeapon::Spear;
}

ECalyxWeapon UCalyxCombatComponent::PrimaryWeapon() const
{
	ECalyxWeapon Primary = ECalyxWeapon::Spear;
	ECalyxWeapon Secondary = ECalyxWeapon::Bow;
	if (const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner()))
	{
		if (OwnerChar->Profile && OwnerChar->Profile->Worn().bActive)
		{
			SanitizeWeaponPair(OwnerChar->Profile->Worn().Primary, OwnerChar->Profile->Worn().Secondary, Primary, Secondary);
		}
	}
	return Primary;
}

ECalyxWeapon UCalyxCombatComponent::SecondaryWeapon() const
{
	ECalyxWeapon Primary = ECalyxWeapon::Spear;
	ECalyxWeapon Secondary = ECalyxWeapon::Bow;
	if (const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner()))
	{
		if (OwnerChar->Profile && OwnerChar->Profile->Worn().bActive)
		{
			SanitizeWeaponPair(OwnerChar->Profile->Worn().Primary, OwnerChar->Profile->Worn().Secondary, Primary, Secondary);
		}
	}
	return Secondary;
}

ECalyxWeapon UCalyxCombatComponent::StowedWeapon() const
{
	return CalyxRoster::Alternate(CurrentWeapon(), PrimaryWeapon(), SecondaryWeapon());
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

void UCalyxCombatComponent::ServerPrimaryReleased_Implementation(uint32 View)
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	FCalyxCombatStepEvents Events;
	Sim.PrimaryReleased(BuildContext(), Events);
	const FRotator BowView = CalyxBowView::Unpack(View);
	FlushStepEvents(Events, &BowView);
}

void UCalyxCombatComponent::ServerSkillPressed_Implementation(int32 Slot, uint32 View)
{
	if (!HasOwnerAuthority() || Slot < 0 || Slot >= CalyxWeapons::SkillSlotCount)
	{
		return;
	}
	FCalyxCombatStepEvents Events;
	Sim.SkillPressed(Slot, BuildContext(), Events);
	const FRotator BowView = CalyxBowView::Unpack(View);
	FlushStepEvents(Events, &BowView);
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

void UCalyxCombatComponent::OnRep_Pacing()
{
	if (!HasOwnerAuthority() && IsOwnerLocallyControlled())
	{
		CalyxPacing::SetLocal(Pacing);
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
	return CalyxCombatStats::StatsFor(OwnerChar, CurrentWeapon()).RegenScale;
}

float UCalyxCombatComponent::CurrentCooldownScale(ECalyxWeapon Weapon) const
{
	const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	const ECalyxWeapon SafeWeapon = CalyxRoster::Valid(Weapon) ? Weapon : CurrentWeapon();
	return CalyxCombatStats::StatsFor(OwnerChar, SafeWeapon).CooldownScale;
}

float UCalyxCombatComponent::CurrentDamageTakenScale() const
{
	const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	return CalyxCombatStats::StatsFor(OwnerChar, CurrentWeapon()).DamageTaken;
}

FCalyxCombatContext UCalyxCombatComponent::BuildContext() const
{
	FCalyxCombatContext Ctx;
	Ctx.Now = GetClockTime();
	if (const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner()))
	{
		Ctx.Weapon = CurrentWeapon();
		Ctx.PrimaryWeapon = PrimaryWeapon();
		Ctx.SecondaryWeapon = SecondaryWeapon();
		Ctx.bCanAct = OwnerChar->CanAct() && CalyxCombatStats::AllowsPlay(OwnerChar);
		Ctx.bDodging = OwnerChar->IsDodging() || OwnerChar->Move()->IsVaulting(); // busy hands, for both
		Ctx.OwnerLocation = OwnerChar->GetActorLocation();

		const FCalGearStats GearStats = CalyxCombatStats::StatsFor(OwnerChar, Ctx.Weapon);
		Ctx.RegenScale = GearStats.RegenScale;
		Ctx.CooldownScale = GearStats.CooldownScale;
		for (int32 WeaponIdx = 0; WeaponIdx < CalyxRoster::WeaponCount; ++WeaponIdx)
		{
			const ECalyxWeapon Kind = static_cast<ECalyxWeapon>(WeaponIdx);
			Ctx.SetSkillMask(Kind, CalyxCombatStats::SkillMaskFor(OwnerChar, Kind));
		}

		const bool bMoving = OwnerChar->GetVelocity().SizeSquared2D() >= CalyxCombatConstants::MinSprintMoveSpeedSq2D;
		const UCharacterMovementComponent* MoveComp = OwnerChar->GetCharacterMovement();
		const bool bHasAccel = MoveComp && MoveComp->GetCurrentAcceleration().SizeSquared2D() > 1.0f;
		Ctx.bSprintingMoving = OwnerChar->bSprinting && (bMoving || bHasAccel) && !OwnerChar->Move()->IsSliding(); // a slide costs no stamina
		Ctx.bGrounded = MoveComp != nullptr && MoveComp->IsMovingOnGround();
		Ctx.bStill = Ctx.bGrounded && !bHasAccel
			&& OwnerChar->GetVelocity().SizeSquared2D() < FMath::Square(CalyxCombatConstants::StillSpeedCmPerSec);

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
	OverdriveEndTime = Sim.OverdriveEndTime;
	ChargeValue = Sim.ChargeValue;
	RepComboIndex = Sim.ComboStepIndex;
	Cooldowns = Sim.Cooldowns;
	StaminaState = Sim.StaminaState;
}

void UCalyxCombatComponent::FlushStepEvents(const FCalyxCombatStepEvents& Events, const FRotator* BowView)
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
			const float LungeDuration = ResolveServerLungeDuration(*OwnerChar, Events.LungeDirection, Events.LungeMaxDistanceCm, Events.LungeSpeedCmPerSec);
			if (LungeDuration > 0.0f)
			{
				ApplyLungeRootMotion(*OwnerChar, Events.LungeDirection, Events.LungeSpeedCmPerSec, LungeDuration, 0.0f);
				LungeState.Serial += 1;
				LungeState.StartTime = Sim.ActionState.StartTime;
				LungeState.Direction = Events.LungeDirection;
				LungeState.Speed = Events.LungeSpeedCmPerSec;
				LungeState.Duration = LungeDuration;
				LastLungeSerial = LungeState.Serial;
				bAppliedLunge = true;
			}
		}
		for (const FCalyxResolveMoveEvent& MoveEv : Events.ResolvedMoves)
		{
			OwnerChar->ServerResolveMove(MoveEv.Action, MoveEv.DrawAlpha, MoveEv.bEmpowered, BowView);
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

float UCalyxCombatComponent::ResolveServerLungeDuration(
	const ACalyxCharacter& OwnerChar,
	const FVector& Direction2D,
	float MaxDistanceCm,
	float SpeedCmPerSec) const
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
		MaxDistanceCm,
		Blockers);
	return CalyxCombatQuery::ComputeLungeDurationSec(AllowedDist, MaxDistanceCm, SpeedCmPerSec);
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
