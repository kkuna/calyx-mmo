#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/NetSerialization.h"
#include "CalyxWeaponKind.h"
#include "CalyxCharacter.h"
#include "CalyxWeaponData.h"
#include "CalyxPacing.h"
#include "CalyxCombatComponent.generated.h"

/**
 * Stamina, locomotion-adjacent combat constants, and Part 8 role timing defaults.
 */
namespace CalyxCombatConstants
{
	inline constexpr float MaxStamina = 100.0f;
	inline constexpr float RollStaminaCost = 25.0f;
	inline constexpr float SprintStaminaDrainPerSec = 18.0f;
	inline constexpr float StaminaRegenDelaySec = 0.75f;
	inline constexpr float StaminaRegenRatePerSec = 28.0f;
	inline constexpr float ExhaustedRecoveryThreshold = 25.0f;
	/** Minimum horizontal speed^2 (cm/s)^2 while sprinting to count as actively sprinting (10 cm/s). */
	inline constexpr float MinSprintMoveSpeedSq2D = 100.0f;
	/** Small late-arrival grace (seconds) when deciding whether a newly replicated action should trigger CombatPose. */
	inline constexpr double RemotePoseArrivalGraceSec = 0.15;

	/** Grounded Shock Lunge forward burst (cm/s, cm, s) matching packages/shared/src/movement.ts (~1.85 m open-ground slide). */
	inline constexpr float LungeSpeedCmPerSec = 1000.0f;
	inline constexpr float LungeMaxDistanceCm = 180.0f; // + ~4 cm smooth clamp deceleration -> ~184 cm (~1.85 m)
	inline constexpr float LungeMinDistanceCm = 15.0f;
	inline constexpr float LungeFinishClampSpeedCmPerSec = 180.0f;
	inline constexpr float LungeDummyStandoffCm = 115.0f;
	inline constexpr float LungeHoundStandoffCm = 155.0f;
	inline constexpr float LungeMaxVerticalDeltaCm = 165.0f;
	inline constexpr uint16 LungeRootMotionPriority = 350; // Below HunterSidestep dodge priority (400)

	/** Grounded Breaker Leap fallback burst (actual tuning read from CalyxWeapons::Maul().Leap). */
	inline constexpr float LeapSpeedCmPerSec = 1400.0f;
	inline constexpr float LeapMaxDistanceCm = 750.0f;

	/** Secondary press-hold-release charge fallback defaults (actual tuning read from CalyxWeapons::Maul()/Pulse().Charge). */
	inline constexpr float MaulSmashFullChargeSec = 1.0f;
	inline constexpr float PulseLobFullChargeSec = 1.0f;
	inline constexpr float SecondaryMinChargeAlpha = 0.15f;

	/** Bounded cancellable channel fallbacks and HealBeam maximum bounded hold duration. */
	inline constexpr float DefaultWhirlwindDurationSec = 1.40f;
	inline constexpr float DefaultBeamDurationSec = 2.10f;
	inline constexpr float DefaultHealBeamDurationSec = 3.00f;
	inline constexpr float DefaultWhirlwindTickIntervalSec = 0.25f;
	inline constexpr float DefaultBeamTickIntervalSec = 0.20f;
	inline constexpr float MinChannelTickIntervalSec = 0.08f;
	inline constexpr int32 MaxChannelTicksPerCast = 16;

	/** Shock-Maul Overdrive fallback defaults (actual tuning read from CalyxWeapons::Maul().Overdrive). */
	inline constexpr float OverdriveDefaultDurationSec = 6.0f;
	inline constexpr float OverdriveAttackSpeedScale = 1.35f;

	/** A repeated attack that starts this late because of the frame rate is timed from when it was due, so the pace holds at any frame rate. */
	inline constexpr double RepeatCatchUpSec = 0.05;
	/** Coming to a stop this soon after the draw began still counts as standing still for all of it. */
	inline constexpr double SteadySettleSec = 0.15;
	/** Slower than this (cm/s) with no movement key down is standing still. */
	inline constexpr float StillSpeedCmPerSec = 40.0f;
	/** How long an owning client waits for the server to confirm the attack it just asked for, before it may sprint again. */
	inline constexpr double LocalAttackGuessSec = 0.3;
}

/** Replicated active combat move (or bounded channel) with synced GameState server timestamp. */
USTRUCT()
struct FCalyxCombatActionRep
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Serial = 0;

	UPROPERTY()
	ECalAction Action = ECalAction::None;

	UPROPERTY()
	double StartTime = -1000.0;

	UPROPERTY()
	float Duration = 0.0f;

	UPROPERTY()
	bool bEmpowered = false;

	bool operator==(const FCalyxCombatActionRep& Other) const
	{
		return Serial == Other.Serial
			&& Action == Other.Action
			&& StartTime == Other.StartTime
			&& Duration == Other.Duration
			&& bEmpowered == Other.bEmpowered;
	}

	bool operator!=(const FCalyxCombatActionRep& Other) const { return !(*this == Other); }
};

/** Replicated weapon swap window with synced GameState server timestamp. */
USTRUCT()
struct FCalyxCombatSwapRep
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Serial = 0;

	UPROPERTY()
	double StartTime = -1000.0;

	UPROPERTY()
	ECalyxWeapon TargetWeapon = ECalyxWeapon::Spear;

	bool operator==(const FCalyxCombatSwapRep& Other) const
	{
		return Serial == Other.Serial
			&& StartTime == Other.StartTime
			&& TargetWeapon == Other.TargetWeapon;
	}

	bool operator!=(const FCalyxCombatSwapRep& Other) const { return !(*this == Other); }
};

/** Replicated held stances (bow draw, spear guard, aim, secondary charge) with synced start timestamps. */
USTRUCT()
struct FCalyxCombatStanceRep
{
	GENERATED_BODY()

	UPROPERTY()
	bool bDrawing = false;

	UPROPERTY()
	double DrawStartTime = -1000.0;

	/** How long this draw takes from nothing to full. Shorter while standing still. */
	UPROPERTY()
	float DrawDuration = 0.0f;

	/** Has stood still since the draw began. */
	UPROPERTY()
	bool bSteady = false;

	UPROPERTY()
	bool bGuarding = false;

	UPROPERTY()
	double GuardStartTime = -1000.0;

	UPROPERTY()
	bool bAiming = false;

	UPROPERTY()
	bool bCharging = false;

	UPROPERTY()
	double ChargeStartTime = -1000.0;

	UPROPERTY()
	float ChargeDuration = 0.0f;

	bool operator==(const FCalyxCombatStanceRep& Other) const
	{
		return bDrawing == Other.bDrawing
			&& DrawStartTime == Other.DrawStartTime
			&& DrawDuration == Other.DrawDuration
			&& bSteady == Other.bSteady
			&& bGuarding == Other.bGuarding
			&& GuardStartTime == Other.GuardStartTime
			&& bAiming == Other.bAiming
			&& bCharging == Other.bCharging
			&& ChargeStartTime == Other.ChargeStartTime
			&& ChargeDuration == Other.ChargeDuration;
	}

	bool operator!=(const FCalyxCombatStanceRep& Other) const { return !(*this == Other); }
};

/** Replicated stationary Aegis Dome deployment anchored in world space. */
USTRUCT()
struct FCalyxCombatDomeRep
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Serial = 0;

	UPROPERTY()
	FVector_NetQuantize Center = FVector::ZeroVector;

	UPROPERTY()
	double EndTime = -1000.0;

	bool operator==(const FCalyxCombatDomeRep& Other) const
	{
		return Serial == Other.Serial
			&& Center == Other.Center
			&& EndTime == Other.EndTime;
	}

	bool operator!=(const FCalyxCombatDomeRep& Other) const { return !(*this == Other); }
};

/** Replicated authoritative Shock Lunge / Breaker Leap root-motion burst (COND_OwnerOnly). */
USTRUCT()
struct FCalyxCombatLungeRep
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Serial = 0;

	UPROPERTY()
	double StartTime = -1000.0;

	UPROPERTY()
	FVector_NetQuantizeNormal Direction = FVector::ForwardVector;

	UPROPERTY()
	float Speed = 0.0f;

	UPROPERTY()
	float Duration = 0.0f;

	bool operator==(const FCalyxCombatLungeRep& Other) const
	{
		return Serial == Other.Serial
			&& StartTime == Other.StartTime
			&& Direction == Other.Direction
			&& Speed == Other.Speed
			&& Duration == Other.Duration;
	}

	bool operator!=(const FCalyxCombatLungeRep& Other) const { return !(*this == Other); }
};

/** Lightweight standoff cylinder describing a living machine directly ahead of a Lunge or Leap. */
struct FCalyxLungeBlocker
{
	FVector Location = FVector::ZeroVector;
	float StandoffRadiusCm = CalyxCombatConstants::LungeDummyStandoffCm;
};

/**
 * Replicated piecewise-linear stamina anchor (COND_OwnerOnly).
 * Updated only on regime transitions (dodge spend, sprint start/stop, exhaustion, reset)
 * so both authority and owning client evaluate continuous stamina with zero per-tick traffic.
 */
USTRUCT()
struct FCalyxCombatStaminaRep
{
	GENERATED_BODY()

	UPROPERTY()
	float Value = CalyxCombatConstants::MaxStamina;

	UPROPERTY()
	double Timestamp = 0.0;

	UPROPERTY()
	float RegenDelay = 0.0f;

	UPROPERTY()
	bool bDraining = false;

	UPROPERTY()
	bool bExhausted = false;

	bool operator==(const FCalyxCombatStaminaRep& Other) const
	{
		return Value == Other.Value
			&& Timestamp == Other.Timestamp
			&& RegenDelay == Other.RegenDelay
			&& bDraining == Other.bDraining
			&& bExhausted == Other.bExhausted;
	}

	bool operator!=(const FCalyxCombatStaminaRep& Other) const { return !(*this == Other); }
};

/**
 * Replicated enum-indexed action cooldown expiration timestamps (COND_OwnerOnly, zero per-tick traffic).
 * Indexed by static_cast<int32>(ECalAction) across all 5 weapons so weapon swaps never bypass cooldowns.
 */
USTRUCT()
struct FCalyxSkillCooldownsRep
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<double> EndTimes;

	/** The cooldown all four skills share: started by any skill and by a weapon swap. */
	UPROPERTY()
	double SharedEndTime = -1000.0;

	double GetEndTime(ECalAction Action) const;
	void SetEndTime(ECalAction Action, double EndTime);
	void Reset();

	bool operator==(const FCalyxSkillCooldownsRep& Other) const
	{
		return EndTimes == Other.EndTimes && SharedEndTime == Other.SharedEndTime;
	}

	bool operator!=(const FCalyxSkillCooldownsRep& Other) const { return !(*this == Other); }

private:
	void EnsureSize();
};

/** Deterministic timing schedule for a bounded cancellable channel (Whirlwind, Beam, HealBeam). */
struct FCalyxChannelSchedule
{
	float DurationSec = 0.0f;
	float FirstTickSec = 0.0f;
	float TickIntervalSec = 0.0f;
	float ActiveEndSec = 0.0f;
	int32 MaxTicks = 0;
};

/** Kind of command held in the input buffer (FCalPacing::KeptPressSec). */
enum class ECalyxBufferedKind : uint8
{
	None = 0,
	Primary = 1,
	Guard = 2,
	Swap = 3,
	Skill = 4,
};

struct FCalyxBufferedInput
{
	ECalyxBufferedKind Kind = ECalyxBufferedKind::None;
	int32 SkillSlot = -1;
	double ExpireTime = -1000.0;
	bool bQuickRelease = false;

	bool IsSet() const { return Kind != ECalyxBufferedKind::None; }
	void Clear()
	{
		Kind = ECalyxBufferedKind::None;
		SkillSlot = -1;
		ExpireTime = -1000.0;
		bQuickRelease = false;
	}
};

/** Read-only snapshot of character context supplied to the pure combat state machine. */
struct FCalyxCombatContext
{
	double Now = 0.0;
	ECalyxWeapon Weapon = ECalyxWeapon::Spear;
	ECalyxWeapon PrimaryWeapon = ECalyxWeapon::Spear;
	ECalyxWeapon SecondaryWeapon = ECalyxWeapon::Bow;
	bool bCanAct = true;
	bool bDodging = false;
	bool bSprintingMoving = false;
	bool bGrounded = true;
	/** Feet on the ground and no wish to move: what a steady draw asks for. */
	bool bStill = false;
	FVector OwnerLocation = FVector::ZeroVector;
	FVector AimDirection2D = FVector::ForwardVector;
	float RegenScale = 1.0f;
	float CooldownScale = 1.0f;
	uint8 SkillMasks[CalyxRoster::WeaponCount] = { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F };

	ECalyxWeapon StowedWeapon() const
	{
		const ECalyxWeapon P = CalyxRoster::Valid(PrimaryWeapon) ? PrimaryWeapon : ECalyxWeapon::Spear;
		const ECalyxWeapon S = (CalyxRoster::Valid(SecondaryWeapon) && SecondaryWeapon != P)
			? SecondaryWeapon
			: (P == ECalyxWeapon::Spear ? ECalyxWeapon::Bow : ECalyxWeapon::Spear);
		const ECalyxWeapon Held = CalyxRoster::Valid(Weapon) ? Weapon : P;
		return CalyxRoster::Alternate(Held, P, S);
	}

	void SetSkillMask(ECalyxWeapon InWeapon, uint8 Mask)
	{
		if (CalyxRoster::Valid(InWeapon))
		{
			SkillMasks[static_cast<int32>(InWeapon)] = Mask;
		}
	}

	uint8 GetSkillMask(ECalyxWeapon InWeapon) const
	{
		return CalyxRoster::Valid(InWeapon) ? SkillMasks[static_cast<int32>(InWeapon)] : 0u;
	}

	bool IsSkillAllowed(ECalyxWeapon InWeapon, int32 Slot) const
	{
		if (!CalyxRoster::Valid(InWeapon) || Slot < 0 || Slot >= CalyxWeapons::SkillSlotCount)
		{
			return false;
		}
		return (SkillMasks[static_cast<int32>(InWeapon)] & static_cast<uint8>(1u << Slot)) != 0;
	}

	bool IsSkillAllowed(bool bBow, int32 Slot) const
	{
		return IsSkillAllowed(bBow ? ECalyxWeapon::Bow : ECalyxWeapon::Spear, Slot);
	}
};

struct FCalyxResolveMoveEvent
{
	ECalAction Action = ECalAction::None;
	float DrawAlpha = 0.0f;
	bool bEmpowered = false;
};

/** Events emitted by a single state-machine step for UCalyxCombatComponent to dispatch on ACalyxCharacter. */
struct FCalyxCombatStepEvents
{
	bool bCommitSwap = false;
	ECalyxWeapon NewWeapon = ECalyxWeapon::Spear;
	ECalAction PoseAction = ECalAction::None;
	TArray<FCalyxResolveMoveEvent, TInlineAllocator<4>> ResolvedMoves;
	bool bStartLunge = false;
	FVector LungeDirection = FVector::ForwardVector;
	float LungeMaxDistanceCm = CalyxCombatConstants::LungeMaxDistanceCm;
	float LungeSpeedCmPerSec = CalyxCombatConstants::LungeSpeedCmPerSec;
	bool bCancelLungeMotion = false;
	bool bStopSprint = false;
	bool bStateChanged = false;
};

/**
 * Pure presentation and timing queries shared identically by authority, owning client,
 * simulated proxies, and headless automation tests.
 */
namespace CalyxCombatQuery
{
	ECalAction ActiveAction(const FCalyxCombatActionRep& ActionState, double Now);
	float ActionAge(const FCalyxCombatActionRep& ActionState, double Now);
	float ActionDuration(const FCalyxCombatActionRep& ActionState, double Now);
	float ActionProgress01(const FCalyxCombatActionRep& ActionState, double Now);

	bool IsSwapping(const FCalyxCombatSwapRep& SwapState, double Now);
	float SwapAge(const FCalyxCombatSwapRep& SwapState, double Now);
	float SwapTimeLeft(const FCalyxCombatSwapRep& SwapState, double Now);
	float SwapProgress01(const FCalyxCombatSwapRep& SwapState, double Now);

	bool IsDrawing(const FCalyxCombatStanceRep& StanceState, const FCalyxCombatActionRep& ActionState, const FCalyxCombatSwapRep& SwapState, ECalyxWeapon Weapon, double Now);
	float Draw01(const FCalyxCombatStanceRep& StanceState, const FCalyxCombatActionRep& ActionState, const FCalyxCombatSwapRep& SwapState, ECalyxWeapon Weapon, double Now);

	bool IsGuarding(const FCalyxCombatStanceRep& StanceState, const FCalyxCombatActionRep& ActionState, const FCalyxCombatSwapRep& SwapState, ECalyxWeapon Weapon, double Now);
	float GuardRaise01(const FCalyxCombatStanceRep& StanceState, const FCalyxCombatActionRep& ActionState, const FCalyxCombatSwapRep& SwapState, ECalyxWeapon Weapon, double Now);

	/** A skill arrow whose string is still coming back: the wind-up of Fire, Frost, Tear and Volley. */
	bool IsSkillDrawing(const FCalyxCombatActionRep& ActionState, double Now);
	/** 0..1 through a skill arrow's draw. */
	float SkillDraw01(const FCalyxCombatActionRep& ActionState, double Now);

	/** A weapon's own attacks: thrusts, swings, bolts, arrows, and a released smash or lob. Not skills, not the heal beam. */
	bool IsBasicAction(ECalAction Action);
	/** Whether a hit, before armor and block, breaks a draw, a charge or a beam. Raised is what the machine's level and the level gap multiplied it by: a tap stays a tap. */
	bool IsHeavyHit(int32 Damage, float Raised = 1.0f);
	/** A dodge may end what is going on: any basic, any channel, a skill arrow still being drawn, or a skill past its hit. */
	bool CanDodgeOut(const FCalyxCombatActionRep& ActionState, bool bImpactResolved, double Now);
	/** What the feet may do right now. Step is never returned: only the owner knows which way it is heading. */
	ECalMoveClass MoveClass(const FCalyxCombatStanceRep& StanceState, const FCalyxCombatActionRep& ActionState, const FCalyxCombatSwapRep& SwapState, ECalyxWeapon Weapon, double Now);
	/** Seconds from an action's start to its hit, at the pace it is being played. */
	float WindupSec(const FCalyxCombatActionRep& ActionState);

	bool IsSecondaryChargeWeapon(ECalyxWeapon Weapon);
	bool IsSecondaryCharging(const FCalyxCombatStanceRep& StanceState, const FCalyxCombatActionRep& ActionState, const FCalyxCombatSwapRep& SwapState, ECalyxWeapon Weapon, double Now);
	float SecondaryCharge01(const FCalyxCombatStanceRep& StanceState, const FCalyxCombatActionRep& ActionState, const FCalyxCombatSwapRep& SwapState, ECalyxWeapon Weapon, double Now);
	float SecondaryChargeMinTap(ECalyxWeapon Weapon);
	float SecondaryChargeDurationSec(ECalyxWeapon Weapon, double OverdriveEndTime, double Now);

	bool IsChannelAction(ECalAction Action);
	bool IsHeldChannelAction(ECalAction Action);
	bool IsChanneling(const FCalyxCombatActionRep& ActionState, double Now);
	FCalyxChannelSchedule ComputeChannelSchedule(ECalAction Action, float SpeedScale = 1.0f);

	float OverdriveTimeLeft(double OverdriveEndTime, ECalyxWeapon Weapon, double Now);
	bool IsOverdriveActive(double OverdriveEndTime, ECalyxWeapon Weapon, double Now);
	float AttackSpeedScale(double OverdriveEndTime, ECalyxWeapon Weapon, double Now);

	bool IsAiming(const FCalyxCombatStanceRep& StanceState, const FCalyxCombatSwapRep& SwapState, double Now);
	bool IsZoomAiming(const FCalyxCombatStanceRep& StanceState, const FCalyxCombatSwapRep& SwapState, ECalyxWeapon Weapon, double Now);

	float ScaledCooldownSec(ECalAction Action, float CooldownScale = 1.0f);
	float CooldownLeft(const FCalyxSkillCooldownsRep& Cooldowns, ECalAction Action, double Now, float CooldownScale = 1.0f);
	/** What is left of the cooldown the four skills share. */
	float SharedCooldownLeft(const FCalyxSkillCooldownsRep& Cooldowns, double Now);
	/** Until a skill can be used: its own cooldown or the shared one, whichever is longer. */
	float SkillWaitLeft(const FCalyxSkillCooldownsRep& Cooldowns, ECalAction Action, double Now, float CooldownScale = 1.0f);
	float ShieldTimeLeft(double ShieldEndTime, double Now);

	float DomeTimeLeft(const FCalyxCombatDomeRep& DomeState, double Now);
	bool IsPointInsideDome(const FVector& Point, const FCalyxCombatDomeRep& DomeState, double Now);

	float EvalStamina(const FCalyxCombatStaminaRep& StaminaState, double Now, float RegenScale = 1.0f);
	bool EvalExhausted(const FCalyxCombatStaminaRep& StaminaState, double Now, float RegenScale = 1.0f);
	float EvalStamina01(const FCalyxCombatStaminaRep& StaminaState, double Now, float RegenScale = 1.0f);

	bool CanRecoveryCancel(const FCalyxCombatActionRep& ActionState, bool bImpactResolved, double Now);

	/** Clamps open-ground lunge/leap distance against nearby living machine standoff cylinders along Direction2D. */
	float ComputeLungeDistanceCm(
		const FVector& Origin,
		const FVector& Direction2D,
		float MaxDistanceCm,
		TConstArrayView<FCalyxLungeBlocker> Blockers);

	/** Converts clamped lunge distance (cm) to root-motion duration (s); returns 0 when below LungeMinDistanceCm. */
	float ComputeLungeDurationSec(float DistanceCm);
	float ComputeLungeDurationSec(float DistanceCm, float MaxDistanceCm, float SpeedCmPerSec);
}

/**
 * Pure server-authoritative combat state machine for all 5 weapon roles (31 actions)
 * and stamina/dodge rules. Independent of UWorld so automation tests verify exact runtime seams.
 */
struct FCalyxCombatSim
{
	FCalyxCombatActionRep ActionState;
	FCalyxCombatSwapRep SwapState;
	FCalyxCombatStanceRep StanceState;
	FCalyxCombatDomeRep DomeState;
	FCalyxCombatStaminaRep StaminaState;
	FCalyxSkillCooldownsRep Cooldowns;
	double ShieldEndTime = -1000.0;
	double OverdriveEndTime = -1000.0;
	uint8 ChargeValue = 0;
	uint8 ComboStepIndex = 0;

	// Server-only runtime fields (not replicated)
	bool bImpactResolved = false;
	bool bPrimaryHeld = false;
	bool bSecondaryHeld = false;
	bool bSecondaryLockoutUntilRelease = false;
	/** Right button pressed while the hands were busy, and still held: its turn comes before the next repeat. */
	bool bSecondaryWaiting = false;
	/** The string was let go before the arrow could leave. It leaves at FCalPacing::SnapDrawAt. */
	bool bLoosePending = false;
	/** No basic attack before this, whatever cut the last one short. */
	double NextPrimaryTime = -1000.0;
	double ComboExpireTime = -1000.0;
	float LastRegenScale = 1.0f;
	float PendingDrawAlpha = 0.0f;
	float ActionWindupSec = 0.0f;
	float ActionChainSec = 0.0f;
	int32 ChannelTicksEmitted = 0;
	float ChannelFirstTickSec = 0.0f;
	float ChannelTickIntervalSec = 0.0f;
	float ChannelActiveEndSec = 0.0f;
	int32 ChannelMaxTicks = 0;
	FCalyxBufferedInput Buffered;

	void Reset(double Now);

	void PrimaryPressed(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void PrimaryReleased(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void SkillPressed(int32 Slot, const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void Guard(bool bHeld, const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void RequestSwap(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void CancelInput(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);

	void Tick(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void OnDodge(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	/** Lowers the bow without loosing. True if there was a draw to drop. */
	bool LowerBow(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	/** A heavy hit: drops a draw, a charge or a beam. True if there was one. */
	bool BreakHold(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	int32 Mitigate(int32 Damage, double Now, ECalyxWeapon Weapon, bool bInsideAnyActiveDome, bool& bOutStateChanged, float DamageTakenScale = 1.0f);
	bool GainCharge(int32 Amount);

	bool CanSprint(double Now, ECalyxWeapon Weapon, float RegenScale = 1.0f) const;
	bool CanDodge(const FCalyxCombatContext& Ctx) const;
	bool CanCancelRecovery(double Now) const;

private:
	void SyncRegenScale(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void AdvanceTimersAndImpact(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void AdvanceChannelTicks(const FCalyxCombatContext& Ctx, double Elapsed, FCalyxCombatStepEvents& OutEvents);
	void ResolvePendingImpact(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void TryConsumeBuffer(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void ResumeHeldSecondary(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void RepeatHeldPrimary(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void UpdateSteadyDraw(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void StartSharedCooldown(double Now);
	double PacedStart(double Now) const;
	void UpdateStaminaState(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void SnapshotStaminaAt(double Now, bool bNewDraining, float NewRegenDelay, float RegenScale);
	void ClearChannelRuntime();
	void ClearActiveAction(FCalyxCombatStepEvents& OutEvents);
	void ClearSecondaryCharge(FCalyxCombatStepEvents& OutEvents);

	bool CanStartPrimary(double Now, ECalyxWeapon Weapon) const;
	bool CanStartSwap(double Now) const;
	bool CanStartSkill(double Now) const;

	void EnterIdle(ECalyxWeapon Weapon, bool bKeepBowAim, FCalyxCombatStepEvents& OutEvents);
	void EnterGuard(double Now, FCalyxCombatStepEvents& OutEvents);
	void StartSecondaryCharge(const FCalyxCombatContext& Ctx, bool bQuickRelease, FCalyxCombatStepEvents& OutEvents);
	void ReleaseSecondaryCharge(const FCalyxCombatContext& Ctx, float ChargeAlpha, FCalyxCombatStepEvents& OutEvents);
	void StartChannelAction(ECalAction ChannelAction, const FCalyxCombatContext& Ctx, bool bSetAiming, FCalyxCombatStepEvents& OutEvents);
	void StartPrimary(const FCalyxCombatContext& Ctx, bool bQuickRelease, FCalyxCombatStepEvents& OutEvents);
	void LooseBowArrow(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void StartSwap(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void StartSkill(int32 Slot, const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
};

/**
 * Native server-authoritative replicated combat component attached to ACalyxCharacter.
 *
 * Integration contract on ACalyxCharacter:
 *  - Component property: UPROPERTY(VisibleAnywhere) TObjectPtr<UCalyxCombatComponent> Combat;
 *  - Callbacks invoked by UCalyxCombatComponent:
 *      void ServerResolveMove(ECalAction Action, float DrawAlpha, bool bEmpowered, const FRotator* BowView = nullptr);  // authority, on active frames / channel ticks / launch
 *      void CommitSwap(ECalyxWeapon NewWeapon);                                      // authority, at start of approved swap
 *      void CombatPose(ECalAction Action);                                           // server + each client, once at attack/channel start or release
 *  - Incoming damage mitigation hook (on authority in UHuntPlayerComponent):
 *      int32 Mitigated = Combat->Mitigate(Damage);
 */
UCLASS()
class UCalyxCombatComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCalyxCombatComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---- Player intent API (local client sends Server RPC; authority executes directly) ----

	void PrimaryPressed();
	void PrimaryReleased();
	/** Slot in 0..3 matching weapon skills 1-4. */
	void SkillPressed(int32 Slot);
	/**
	 * Secondary RMB intent per active weapon:
	 *  - Spear: hold Kinetic Guard
	 *  - Bow: hold Zoom Aim
	 *  - Maul: press-hold-release charge for MaulSmash (auto-releases at full charge)
	 *  - Pulse: press-hold-release charge for PulseLob (auto-releases at full charge)
	 *  - Mender: hold bounded HealBeam channel (cancels on release)
	 */
	void Guard(bool bHeld);
	void RequestSwap();
	/** Clears held primary/secondary inputs, draw/guard/charge stances, active channels, and buffered commands. */
	void CancelInput();

	// ---- Movement & authority integration API ----

	bool CanSprint() const;
	bool CanDodge() const;
	/** Called on authority after ACalyxCharacter verifies dodge eligibility; spends stamina and cancels recovery/channels/charges. */
	void OnDodge();
	/** Authority: a jump lowers a drawn bow. */
	void OnJump();
	/** No attack, charge or cast is in the way of a jump. A drawn bow is not: the jump lowers it. */
	bool CanJump() const;
	/** What the feet may do now, as far as this machine knows. */
	ECalMoveClass MoveClass() const;
	/** A living machine stands so close ahead that the step into a swing must be skipped. */
	bool IsStepBlocked(const FVector& Direction2D) const;
	/**
	 * Called on authority by UHuntPlayerComponent when incoming damage arrives (after i-frame evasion check).
	 * Applies own shield (Pulse Taunt), any ally/self stationary Aegis Dome, and Spear Kinetic Guard + charge gain.
	 */
	int32 Mitigate(int32 Damage, const AActor* From = nullptr);
	/** Grants Kinetic Charge [0..100] on authority (e.g. when ServerResolveMove confirms a spear hit). */
	void GainCharge(int32 Amount);
	/** Resets combat state, cooldowns, shields, Overdrive, dome, charge, and stamina on authority (e.g. respawn / reset trail). */
	void ServerResetCombat(float InitialStamina = CalyxCombatConstants::MaxStamina);

	// ---- Presentation & gameplay queries (safe on server, owning client, and remote proxies) ----

	ECalAction Action() const;
	float ActionAge() const;
	float ActionDuration() const;
	float ActionProgress01() const;
	bool IsActionEmpowered() const;

	/** 0..1 of the string's way back, for an arrow or a skill arrow. */
	float Draw01() const;
	/** Holding an arrow on the string. Not a skill arrow, which looses by itself. */
	bool IsDrawing() const;
	bool IsSkillDrawing() const;
	/** Has stood still for this draw so far. */
	bool IsSteadyDraw() const;

	bool IsGuarding() const;
	float GuardRaise01() const;

	bool IsSecondaryCharging() const;
	float SecondaryCharge01() const;

	bool IsChanneling() const;

	bool IsOverdriveActive() const;
	float OverdriveTimeLeft() const;
	float AttackSpeedScale() const;

	/** True while holding Bow zoom aim, Spear Kinetic Guard, secondary charge, or HealBeam channel. */
	bool IsAiming() const;
	/** True specifically when Bow is equipped and RMB zoom aim is active (for ZoomWeakMultiplier). */
	bool IsZoomAiming() const;

	int32 Charge() const;
	float Charge01() const;

	float Stamina01() const;
	bool IsExhausted() const;

	/** Until a skill can be used again: its own cooldown or the shared one, whichever is longer. */
	float CooldownLeft(ECalAction InAction) const;
	/** Its own cooldown alone. */
	float OwnCooldownLeft(ECalAction InAction) const;
	/** The second all four skills share. */
	float SharedCooldownLeft() const;
	float CooldownLeftForSlot(int32 Slot) const;
	float CooldownFractionForSlot(int32 Slot) const;
	bool IsSkillUnlocked(ECalAction InAction) const;
	bool IsSkillUnlockedForSlot(int32 Slot) const;

	float DomeTimeLeft() const;
	FVector DomeCenter() const;
	float DomeRadiusCm() const;
	bool IsPointInsideOwnDome(const FVector& WorldPoint) const;
	bool IsInsideAnyDome() const;

	float ShieldTimeLeft() const;
	bool IsProtectedByShieldOrDome() const;

	bool IsSwapping() const;
	float SwapAge() const;
	float SwapTimeLeft() const;
	float SwapProgress01() const;

	int32 ComboIndex() const;
	bool CanCancelRecovery() const;
	ECalyxWeapon CurrentWeapon() const;
	ECalyxWeapon PrimaryWeapon() const;
	ECalyxWeapon SecondaryWeapon() const;
	ECalyxWeapon StowedWeapon() const;
	double GetClockTime() const;

private:
	friend struct FCalyxDebugAccess; // the debug menu refills stamina and cooldowns
	friend struct FCalyxPacingAccess; // CalyxPacing::ServerOverride hands the rules to every owner

	// ---- Server intent RPCs (intent only; no damage, target, position, or client timing) ----

	UFUNCTION(Server, Reliable)
	void ServerPrimaryPressed();

	UFUNCTION(Server, Reliable)
	void ServerPrimaryReleased(uint32 View);

	UFUNCTION(Server, Reliable)
	void ServerSkillPressed(int32 Slot, uint32 View);

	UFUNCTION(Server, Reliable)
	void ServerGuard(bool bHeld);

	UFUNCTION(Server, Reliable)
	void ServerRequestSwap();

	UFUNCTION(Server, Reliable)
	void ServerCancelInput();

	UFUNCTION()
	void OnRep_ActionState();

	UFUNCTION()
	void OnRep_LungeState();

	UFUNCTION()
	void OnRep_Pacing();

	bool HasOwnerAuthority() const;
	bool IsOwnerLocallyControlled() const;
	float CurrentRegenScale() const;
	float CurrentCooldownScale(ECalyxWeapon Weapon) const;
	float CurrentDamageTakenScale() const;
	FCalyxCombatContext BuildContext() const;
	void PushReplicatedFromSim();
	void GuessLocalAttack();
	void FlushStepEvents(const FCalyxCombatStepEvents& Events, const FRotator* BowView = nullptr);
	float ResolveServerLungeDuration(const ACalyxCharacter& OwnerChar, const FVector& Direction2D, float MaxDistanceCm, float SpeedCmPerSec) const;
	void ApplyLungeRootMotion(ACalyxCharacter& OwnerChar, const FVector& Direction2D, float SpeedCmPerSec, float DurationSec, float InitialTimeSec) const;
	void RemoveLungeRootMotion(ACalyxCharacter& OwnerChar) const;

	// ---- Replicated combat state (event-driven; zero per-tick mutations) ----

	UPROPERTY(ReplicatedUsing = OnRep_ActionState)
	FCalyxCombatActionRep ActionState;

	UPROPERTY(Replicated)
	FCalyxCombatSwapRep SwapState;

	UPROPERTY(Replicated)
	FCalyxCombatStanceRep StanceState;

	UPROPERTY(Replicated)
	FCalyxCombatDomeRep DomeState;

	UPROPERTY(ReplicatedUsing = OnRep_LungeState)
	FCalyxCombatLungeRep LungeState;

	UPROPERTY(Replicated)
	double ShieldEndTime = -1000.0;

	UPROPERTY(Replicated)
	double OverdriveEndTime = -1000.0;

	UPROPERTY(Replicated)
	uint8 ChargeValue = 0;

	UPROPERTY(Replicated)
	uint8 RepComboIndex = 0;

	UPROPERTY(Replicated)
	FCalyxSkillCooldownsRep Cooldowns;

	UPROPERTY(Replicated)
	FCalyxCombatStaminaRep StaminaState;

	/** The server's pacing rules. Sent once, and again only when CalyxPacing::ServerOverride changes them. */
	UPROPERTY(ReplicatedUsing = OnRep_Pacing)
	FCalPacing Pacing;

	// ---- Authoritative simulation core & client tracking ----

	FCalyxCombatSim Sim;
	int32 LastPoseSerial = 0;
	int32 LastLungeSerial = 0;
	bool bLocalGuardSent = false;
	bool bLocalPrimarySent = false;
	/** Owning client: an attack was just asked for, so stop sprinting without waiting for the server. */
	double LocalAttackUntil = -1000.0;
};
