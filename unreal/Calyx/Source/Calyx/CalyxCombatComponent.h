#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/NetSerialization.h"
#include "CalyxCharacter.h"
#include "CalyxWeaponData.h"
#include "CalyxCombatComponent.generated.h"

/**
 * Stamina and locomotion-adjacent combat constants translated from
 * game/packages/shared/src/math/movementMath.ts.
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
}

/** Replicated active combat move with synced GameState server timestamp. */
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

/** Replicated held stances (bow draw, spear guard, aim) with synced start timestamps. */
USTRUCT()
struct FCalyxCombatStanceRep
{
	GENERATED_BODY()

	UPROPERTY()
	bool bDrawing = false;

	UPROPERTY()
	double DrawStartTime = -1000.0;

	UPROPERTY()
	bool bGuarding = false;

	UPROPERTY()
	double GuardStartTime = -1000.0;

	UPROPERTY()
	bool bAiming = false;

	bool operator==(const FCalyxCombatStanceRep& Other) const
	{
		return bDrawing == Other.bDrawing
			&& DrawStartTime == Other.DrawStartTime
			&& bGuarding == Other.bGuarding
			&& GuardStartTime == Other.GuardStartTime
			&& bAiming == Other.bAiming;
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

/** Replicated authoritative Shock Lunge root-motion burst (COND_OwnerOnly). */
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

/** Lightweight standoff cylinder describing a living machine directly ahead of a Shock Lunge. */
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

/** Replicated per-skill cooldown expiration timestamps (COND_OwnerOnly, zero per-tick traffic). */
USTRUCT()
struct FCalyxSkillCooldownsRep
{
	GENERATED_BODY()

	UPROPERTY()
	double LungeEnd = -1000.0;

	UPROPERTY()
	double TauntEnd = -1000.0;

	UPROPERTY()
	double SlamEnd = -1000.0;

	UPROPERTY()
	double DomeEnd = -1000.0;

	UPROPERTY()
	double FireEnd = -1000.0;

	UPROPERTY()
	double FrostEnd = -1000.0;

	UPROPERTY()
	double TearEnd = -1000.0;

	UPROPERTY()
	double VolleyEnd = -1000.0;

	double GetEndTime(ECalAction Action) const;
	void SetEndTime(ECalAction Action, double EndTime);
	void Reset();

	bool operator==(const FCalyxSkillCooldownsRep& Other) const
	{
		return LungeEnd == Other.LungeEnd
			&& TauntEnd == Other.TauntEnd
			&& SlamEnd == Other.SlamEnd
			&& DomeEnd == Other.DomeEnd
			&& FireEnd == Other.FireEnd
			&& FrostEnd == Other.FrostEnd
			&& TearEnd == Other.TearEnd
			&& VolleyEnd == Other.VolleyEnd;
	}

	bool operator!=(const FCalyxSkillCooldownsRep& Other) const { return !(*this == Other); }
};

/** Kind of command held in the 180 ms input buffer. */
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
	bool bCanAct = true;
	bool bDodging = false;
	bool bSprintingMoving = false;
	bool bGrounded = true;
	FVector OwnerLocation = FVector::ZeroVector;
	FVector AimDirection2D = FVector::ForwardVector;
	float RegenScale = 1.0f;
	float CooldownScale = 1.0f;
	uint8 SpearSkillMask = 0x0F;
	uint8 BowSkillMask = 0x0F;

	bool IsSkillAllowed(bool bBow, int32 Slot) const
	{
		if (Slot < 0 || Slot >= CalyxWeapons::SkillSlotCount)
		{
			return false;
		}
		const uint8 Mask = bBow ? BowSkillMask : SpearSkillMask;
		return (Mask & static_cast<uint8>(1u << Slot)) != 0;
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
	TArray<FCalyxResolveMoveEvent, TInlineAllocator<2>> ResolvedMoves;
	bool bStartLunge = false;
	FVector LungeDirection = FVector::ForwardVector;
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

	bool IsAiming(const FCalyxCombatStanceRep& StanceState, const FCalyxCombatSwapRep& SwapState, double Now);
	bool IsZoomAiming(const FCalyxCombatStanceRep& StanceState, const FCalyxCombatSwapRep& SwapState, ECalyxWeapon Weapon, double Now);

	float ScaledCooldownSec(ECalAction Action, float CooldownScale = 1.0f);
	float CooldownLeft(const FCalyxSkillCooldownsRep& Cooldowns, ECalAction Action, double Now, float CooldownScale = 1.0f);
	float ShieldTimeLeft(double ShieldEndTime, double Now);

	float DomeTimeLeft(const FCalyxCombatDomeRep& DomeState, double Now);
	bool IsPointInsideDome(const FVector& Point, const FCalyxCombatDomeRep& DomeState, double Now);

	float EvalStamina(const FCalyxCombatStaminaRep& StaminaState, double Now, float RegenScale = 1.0f);
	bool EvalExhausted(const FCalyxCombatStaminaRep& StaminaState, double Now, float RegenScale = 1.0f);
	float EvalStamina01(const FCalyxCombatStaminaRep& StaminaState, double Now, float RegenScale = 1.0f);

	bool CanRecoveryCancel(const FCalyxCombatActionRep& ActionState, bool bImpactResolved, double Now);

	/** Clamps open-ground lunge distance against nearby living machine standoff cylinders along Direction2D. */
	float ComputeLungeDistanceCm(
		const FVector& Origin,
		const FVector& Direction2D,
		float MaxDistanceCm,
		TConstArrayView<FCalyxLungeBlocker> Blockers);

	/** Converts clamped lunge distance (cm) to root-motion duration (s); returns 0 when below LungeMinDistanceCm. */
	float ComputeLungeDurationSec(float DistanceCm);
}

/**
 * Pure server-authoritative combat state machine translating game/packages/shared/src/combat/simulation.ts
 * and stamina/dodge rules from movement.ts. Independent of UWorld so automation tests verify exact runtime seams.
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
	uint8 ChargeValue = 0;
	uint8 ComboStepIndex = 0;

	// Server-only runtime fields (not replicated)
	bool bImpactResolved = false;
	bool bPrimaryHeld = false;
	bool bSecondaryHeld = false;
	double ComboExpireTime = -1000.0;
	float LastRegenScale = 1.0f;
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
	int32 Mitigate(int32 Damage, double Now, ECalyxWeapon Weapon, bool bInsideAnyActiveDome, bool& bOutStateChanged, float DamageTakenScale = 1.0f);
	bool GainCharge(int32 Amount);

	bool CanSprint(double Now, ECalyxWeapon Weapon, float RegenScale = 1.0f) const;
	bool CanDodge(const FCalyxCombatContext& Ctx) const;
	bool CanCancelRecovery(double Now) const;

private:
	void SyncRegenScale(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void AdvanceTimersAndImpact(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void ResolvePendingImpact(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void TryConsumeBuffer(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void ResumeHeldSecondary(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void UpdateStaminaState(const FCalyxCombatContext& Ctx, FCalyxCombatStepEvents& OutEvents);
	void SnapshotStaminaAt(double Now, bool bNewDraining, float NewRegenDelay, float RegenScale);

	bool CanStartPrimary(double Now, ECalyxWeapon Weapon) const;
	bool CanStartSwap(double Now) const;
	bool CanStartSkill(double Now) const;

	void EnterIdle(ECalyxWeapon Weapon, bool bKeepBowAim, FCalyxCombatStepEvents& OutEvents);
	void EnterGuard(double Now, FCalyxCombatStepEvents& OutEvents);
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
 *      void ServerResolveMove(ECalAction Action, float DrawAlpha, bool bEmpowered);  // authority, once at impact/arrow launch
 *      void CommitSwap(ECalyxWeapon NewWeapon);                                      // authority, at start of approved swap
 *      void CombatPose(ECalAction Action);                                           // server + each client, once at attack start or bow release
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
	/** Spear: hold Kinetic Guard; Bow: hold Zoom Aim. */
	void Guard(bool bHeld);
	void RequestSwap();
	/** Clears held primary/guard/aim inputs, draw/guard stance, and buffered commands (e.g. focus loss / menu). */
	void CancelInput();

	// ---- Movement & authority integration API ----

	bool CanSprint() const;
	bool CanDodge() const;
	/** Called on authority after ACalyxCharacter verifies dodge eligibility; spends stamina and applies recovery cancel. */
	void OnDodge();
	/**
	 * Called on authority by UHuntPlayerComponent when incoming damage arrives (after i-frame evasion check).
	 * Applies own shield (Pulse Taunt), any ally/self stationary Aegis Dome, and Spear Kinetic Guard + charge gain.
	 */
	int32 Mitigate(int32 Damage);
	/** Grants Kinetic Charge [0..100] on authority (e.g. when ServerResolveMove confirms a spear hit). */
	void GainCharge(int32 Amount);
	/** Resets combat state, cooldowns, shields, dome, charge, and stamina on authority (e.g. respawn / reset trail). */
	void ServerResetCombat(float InitialStamina = CalyxCombatConstants::MaxStamina);

	// ---- Presentation & gameplay queries (safe on server, owning client, and remote proxies) ----

	ECalAction Action() const;
	float ActionAge() const;
	float ActionDuration() const;
	float ActionProgress01() const;
	bool IsActionEmpowered() const;

	float Draw01() const;
	bool IsDrawing() const;

	bool IsGuarding() const;
	float GuardRaise01() const;
	/** True when holding Bow zoom aim or Spear Kinetic Guard. */
	bool IsAiming() const;
	/** True specifically when Bow is equipped and RMB zoom aim is active (for ZoomWeakMultiplier). */
	bool IsZoomAiming() const;

	int32 Charge() const;
	float Charge01() const;

	float Stamina01() const;
	bool IsExhausted() const;

	float CooldownLeft(ECalAction InAction) const;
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
	double GetClockTime() const;

private:
	// ---- Server intent RPCs (intent only; no damage, target, position, or client timing) ----

	UFUNCTION(Server, Reliable)
	void ServerPrimaryPressed();

	UFUNCTION(Server, Reliable)
	void ServerPrimaryReleased();

	UFUNCTION(Server, Reliable)
	void ServerSkillPressed(int32 Slot);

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

	bool HasOwnerAuthority() const;
	bool IsOwnerLocallyControlled() const;
	float CurrentRegenScale() const;
	float CurrentCooldownScale(bool bBow) const;
	float CurrentDamageTakenScale() const;
	FCalyxCombatContext BuildContext() const;
	void PushReplicatedFromSim();
	void FlushStepEvents(const FCalyxCombatStepEvents& Events);
	float ResolveServerLungeDuration(const ACalyxCharacter& OwnerChar, const FVector& Direction2D) const;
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
	uint8 ChargeValue = 0;

	UPROPERTY(Replicated)
	uint8 RepComboIndex = 0;

	UPROPERTY(Replicated)
	FCalyxSkillCooldownsRep Cooldowns;

	UPROPERTY(Replicated)
	FCalyxCombatStaminaRep StaminaState;

	// ---- Authoritative simulation core & client tracking ----

	FCalyxCombatSim Sim;
	int32 LastPoseSerial = 0;
	int32 LastLungeSerial = 0;
	bool bLocalGuardSent = false;
	bool bLocalPrimarySent = false;
};
