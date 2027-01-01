#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/NetSerialization.h"
#include "TimerManager.h"
#include "CalyxWeaponKind.h"
#include "CalyxWeaponData.h"
#include "CalyxSupportComponent.generated.h"

class AActor;
class ACalyxCharacter;

/** Negative player ailments cleansed by Mender's Purge Pulse. */
UENUM()
enum class ECalSupportAilment : uint8
{
	None = 0,
	Burn = 1,
	Shock = 2,
	Corrupt = 3,
};

/** Pure classifier enum decoupling enemy-to-ailment rules from UWorld actors for unit tests. */
enum class ECalSupportEnemyKind : uint8
{
	Other = 0,
	TrainingDummy = 1,
	Hound = 2,
	Fanear = 3,
	Sower = 4,
	BellowBull = 5,
};

/** Owner-only cosmetic receipt for floating heal/cleanse/shield numbers (mirrors FCalyxImpact). */
struct FCalyxSupportReceipt
{
	static constexpr uint8 FlagIncoming = 1u << 0;
	static constexpr uint8 FlagCleansed = 1u << 1;
	static constexpr uint8 FlagShielded = 1u << 2;
	static constexpr uint8 FlagBeacon   = 1u << 3;
	static constexpr uint8 FlagAbsorbed = 1u << 4;

	uint32 Serial = 0;
	ECalAction Action = ECalAction::None;
	FVector At = FVector::ZeroVector;
	int32 Amount = 0;
	uint8 Flags = 0;
	float When = 0.f;

	bool IsIncoming() const { return (Flags & FlagIncoming) != 0; }
	bool DidCleanse() const { return (Flags & FlagCleansed) != 0; }
	bool DidShield()  const { return (Flags & FlagShielded) != 0; }
	bool DidBeacon()  const { return (Flags & FlagBeacon) != 0; }
	bool DidAbsorb()  const { return (Flags & FlagAbsorbed) != 0; }
};

/**
 * Replicated player ailment, timed shield, and Revive Beacon state driven by synced server timestamps.
 * Mutated only on apply, absorb, cleanse, or reset (zero per-tick replication traffic).
 * Contains only primitive gameplay state — no private player/profile/party identifiers.
 */
USTRUCT()
struct FCalSupportStatusRep
{
	GENERATED_BODY()

	UPROPERTY()
	double BurnEndTime = -1000.0;

	UPROPERTY()
	double ShockEndTime = -1000.0;

	UPROPERTY()
	double CorruptEndTime = -1000.0;

	UPROPERTY()
	uint8 ShieldAmount = 0;

	UPROPERTY()
	uint8 ShieldMaxAmount = 0;

	UPROPERTY()
	double ShieldEndTime = -1000.0;

	UPROPERTY()
	double BeaconEndTime = -1000.0;

	UPROPERTY()
	uint8 CleanseSerial = 0;

	UPROPERTY()
	double LastCleanseTime = -1000.0;

	UPROPERTY()
	uint8 ShieldAbsorbSerial = 0;

	UPROPERTY()
	double LastShieldAbsorbTime = -1000.0;

	bool operator==(const FCalSupportStatusRep& Other) const
	{
		return BurnEndTime == Other.BurnEndTime
			&& ShockEndTime == Other.ShockEndTime
			&& CorruptEndTime == Other.CorruptEndTime
			&& ShieldAmount == Other.ShieldAmount
			&& ShieldMaxAmount == Other.ShieldMaxAmount
			&& ShieldEndTime == Other.ShieldEndTime
			&& BeaconEndTime == Other.BeaconEndTime
			&& CleanseSerial == Other.CleanseSerial
			&& LastCleanseTime == Other.LastCleanseTime
			&& ShieldAbsorbSerial == Other.ShieldAbsorbSerial
			&& LastShieldAbsorbTime == Other.LastShieldAbsorbTime;
	}

	bool operator!=(const FCalSupportStatusRep& Other) const { return !(*this == Other); }
};

/** Replicated stationary Verdant Circle ground zone anchored in world space (zero per-tick traffic). */
USTRUCT()
struct FCalSupportCircleRep
{
	GENERATED_BODY()

	UPROPERTY()
	uint8 Serial = 0;

	UPROPERTY()
	FVector_NetQuantize Center = FVector::ZeroVector;

	UPROPERTY()
	float RadiusCm = 0.0f;

	UPROPERTY()
	double StartTime = -1000.0;

	UPROPERTY()
	double EndTime = -1000.0;

	bool operator==(const FCalSupportCircleRep& Other) const
	{
		return Serial == Other.Serial
			&& Center == Other.Center
			&& RadiusCm == Other.RadiusCm
			&& StartTime == Other.StartTime
			&& EndTime == Other.EndTime;
	}

	bool operator!=(const FCalSupportCircleRep& Other) const { return !(*this == Other); }
};

/** Replicated Mender aimed Heal Beam presentation state (primitive endpoint, no actor pointers). */
USTRUCT()
struct FCalSupportBeamRep
{
	GENERATED_BODY()

	UPROPERTY()
	uint8 Serial = 0;

	UPROPERTY()
	FVector_NetQuantize TargetPoint = FVector::ZeroVector;

	UPROPERTY()
	double EndTime = -1000.0;

	UPROPERTY()
	bool bConnected = false;

	bool operator==(const FCalSupportBeamRep& Other) const
	{
		return Serial == Other.Serial
			&& TargetPoint == Other.TargetPoint
			&& EndTime == Other.EndTime
			&& bConnected == Other.bConnected;
	}

	bool operator!=(const FCalSupportBeamRep& Other) const { return !(*this == Other); }
};

/** Replicated one-shot Purge Pulse and Revive Beacon cast cues (late-join staleness guarded by timestamp). */
USTRUCT()
struct FCalSupportCueRep
{
	GENERATED_BODY()

	UPROPERTY()
	uint8 PurgeSerial = 0;

	UPROPERTY()
	FVector_NetQuantize PurgeOrigin = FVector::ZeroVector;

	UPROPERTY()
	float PurgeRadiusCm = 0.0f;

	UPROPERTY()
	double PurgeTime = -1000.0;

	UPROPERTY()
	uint8 BeaconSerial = 0;

	UPROPERTY()
	FVector_NetQuantize BeaconTargetPoint = FVector::ZeroVector;

	UPROPERTY()
	double BeaconTime = -1000.0;

	bool operator==(const FCalSupportCueRep& Other) const
	{
		return PurgeSerial == Other.PurgeSerial
			&& PurgeOrigin == Other.PurgeOrigin
			&& PurgeRadiusCm == Other.PurgeRadiusCm
			&& PurgeTime == Other.PurgeTime
			&& BeaconSerial == Other.BeaconSerial
			&& BeaconTargetPoint == Other.BeaconTargetPoint
			&& BeaconTime == Other.BeaconTime;
	}

	bool operator!=(const FCalSupportCueRep& Other) const { return !(*this == Other); }
};

/** Server-only non-replicated cadence markers for active ailment ticks. */
struct FCalyxSupportAilmentTickTimers
{
	double NextBurnTickAt = -1000.0;
	double NextShockTickAt = -1000.0;
	double NextCorruptTickAt = -1000.0;

	void Reset()
	{
		NextBurnTickAt = -1000.0;
		NextShockTickAt = -1000.0;
		NextCorruptTickAt = -1000.0;
	}
};

/** Pure target eligibility snapshot shared by server validation and headless automation tests. */
struct FCalyxSupportTargetCheck
{
	bool bSameActor = false;
	bool bCasterCanAct = false;
	bool bTargetEnteredWorld = false;
	bool bTargetConnected = false;
	bool bTargetAway = false;
	bool bAllied = false;
	bool bSameFoundrySide = false;
	bool bTargetAlive = false;
	bool bTargetDowned = false;
	bool bInRange = false;
	bool bHasLineOfSight = false;
};

/**
 * Pure, UWorld-independent support healing, ailment, shield, Beacon, and target selection rules.
 * Executed identically by UCalyxSupportComponent on the server and by CalyxSupportTests.cpp.
 */
namespace CalyxSupportRules
{
	inline constexpr double InactiveTime = -1000.0;
	inline constexpr double TimeEpsilon = 1e-4;

	// ---- Ailment tuning (meaningful, strictly bounded, non-lethal 1 HP floor) ----
	inline constexpr float BurnDurationSec = 4.0f;
	inline constexpr float BurnTickIntervalSec = 1.0f;
	inline constexpr int32 BurnTickDamage = 3; // 4 ticks = 12 HP max

	inline constexpr float ShockDurationSec = 3.5f;
	inline constexpr float ShockTickIntervalSec = 1.0f;
	inline constexpr int32 ShockTickDamage = 2; // 3 ticks = 6 HP max
	inline constexpr float ShockShieldGainMultiplier = 0.75f; // -25% new shield capacity while shocked
	inline constexpr float ShockStaminaRegenMultiplier = 0.80f; // optional opt-in HUD/regen multiplier

	inline constexpr float CorruptDurationSec = 6.0f;
	inline constexpr float CorruptTickIntervalSec = 1.5f;
	inline constexpr int32 CorruptTickDamage = 2; // 4 ticks = 8 HP max
	inline constexpr float CorruptHealReceivedMultiplier = 0.65f; // -35% healing received until cleansed

	inline constexpr float AilmentTimerIntervalSec = 0.5f;
	inline constexpr int32 AilmentMinRemainingHp = 1; // Never surprise-kills/downs a player who escaped

	inline constexpr uint8 AilmentBitBurn    = 1u << 0;
	inline constexpr uint8 AilmentBitShock   = 1u << 1;
	inline constexpr uint8 AilmentBitCorrupt = 1u << 2;

	// Healing, timing and area tuning live in CalyxWeapons::Mender().
	inline constexpr float HealBeamMaxVerticalDeltaCm = 450.0f;
	inline constexpr float HealBeamDisplayDurationSec = 0.45f;
	inline constexpr float CircleMaxVerticalDeltaCm = 240.0f;
	inline constexpr float PurgeMaxVerticalDeltaCm = 280.0f;
	inline constexpr float BeaconHalfAngleDeg = 28.0f;
	inline constexpr float BeaconMaxVerticalDeltaCm = 550.0f;
	inline constexpr float BeaconMinRescueDurationSec = 1.0f;
	inline constexpr int32 BeaconBaseShield = 55;
	inline constexpr int32 BeaconMinShield = 30;
	inline constexpr int32 BeaconMaxShield = 80;

	inline constexpr float CosmeticCueFreshnessSec = 0.40f;

	float SanitizeHealingScale(float Scale);
	ECalSupportAilment ClassifyIncomingAilment(ECalSupportEnemyKind EnemyKind, int32 AttackIndex);
	float DefaultAilmentDuration(ECalSupportAilment Ailment);

	bool IsBurning(const FCalSupportStatusRep& Status, double Now);
	bool IsShocked(const FCalSupportStatusRep& Status, double Now);
	bool IsCorrupted(const FCalSupportStatusRep& Status, double Now);
	bool HasAnyAilment(const FCalSupportStatusRep& Status, double Now);
	float AilmentRemaining(double EndTime, double Now);

	float HealingReceivedMultiplier(const FCalSupportStatusRep& Status, double Now);
	float ShieldGainMultiplier(const FCalSupportStatusRep& Status, double Now);
	float StaminaRegenMultiplier(const FCalSupportStatusRep& Status, double Now);

	int32 ActiveShield(const FCalSupportStatusRep& Status, double Now);
	int32 ActiveShieldMax(const FCalSupportStatusRep& Status, double Now);
	float ShieldRemaining(const FCalSupportStatusRep& Status, double Now);
	float BeaconRemaining(const FCalSupportStatusRep& Status, double Now);

	/**
	 * Computes rescue channel duration on a downed ally.
	 * Returns exact NormalSeconds when Beacon is inactive or expired.
	 */
	float RescueDuration(float NormalSeconds, const FCalSupportStatusRep& Status, double Now);
	int32 RevivedHp(int32 MaxHp, bool bBeaconActive);

	int32 ComputeHealAmount(int32 BaseHeal, float CasterHealingScale, float TargetHealReceivedMult);
	int32 ComputeEffectiveRestore(int32 CurrentHp, int32 MaxHp, int32 RequestedHeal);
	bool ShouldRecordHealingThreat(int32 Restored, bool bIsSelf);
	int32 ComputeShieldAmount(int32 BaseShield, float CasterHealingScale, float TargetShieldGainMult);

	bool ApplyAilment(
		FCalSupportStatusRep& Status,
		FCalyxSupportAilmentTickTimers& Timers,
		ECalSupportAilment Ailment,
		double Now,
		float DurationOverrideSec = -1.0f);

	/** Clears Burn, Shock, and Corrupt; returns bitmask of ailments actually active at Now. */
	uint8 CleanseAllAilments(
		FCalSupportStatusRep& Status,
		FCalyxSupportAilmentTickTimers& Timers,
		double Now);

	bool ApplyShield(FCalSupportStatusRep& Status, int32 NewShieldAmount, float DurationSec, double Now);
	bool ApplyBeacon(FCalSupportStatusRep& Status, float DurationSec, double Now);

	/**
	 * Consumes timed shield against mitigated incoming damage.
	 * Always satisfies 0 <= ReturnValue <= FMath::Max(0, IncomingDamage).
	 */
	int32 AbsorbDamage(FCalSupportStatusRep& Status, int32 IncomingDamage, double Now, int32& OutAbsorbed);

	/**
	 * Advances bounded ailment DoT ticks at synced time Now.
	 * Returns HP damage to subtract from CurrentHp (never drops below AilmentMinRemainingHp = 1).
	 * Any damage absorbed by active shield is reported in OutShieldAbsorbed.
	 */
	int32 StepAilmentTicks(
		FCalSupportStatusRep& Status,
		FCalyxSupportAilmentTickTimers& Timers,
		double Now,
		bool bProtectedOrSafe,
		int32 CurrentHp,
		int32& OutShieldAbsorbed);

	bool CanReceiveStandingAid(const FCalyxSupportTargetCheck& Check, bool bAllowSelf);
	bool CanReceiveBeacon(const FCalyxSupportTargetCheck& Check);

	float ScoreHealBeamCandidate(bool bInjured, float HpRatio, float AngleCos, float DistCm);
	float ScoreBeaconCandidate(bool bDowned, bool bRescuing, float HpRatio, float AngleCos, float DistCm);

	bool IsCueFresh(double CueTime, double Now);

	bool ResetStatusAndTimers(FCalSupportStatusRep& Status, FCalyxSupportAilmentTickTimers& Timers);
	bool ResetCircle(FCalSupportCircleRep& Circle);
	bool ResetBeam(FCalSupportBeamRep& Beam);
}

/**
 * Server-authoritative Mender support component attached to ACalyxCharacter via CreateDefaultSubobject.
 *
 * Responsibilities:
 * - Resolves server-validated HealBeam, Verdant Circle, Purge Pulse, and Revive Beacon moves.
 * - Tracks replicated player ailments (Burn, Shock, Corrupt), timed Beacon Shield absorption, and Beacon rescue speedups.
 * - Operates directly on UHuntPlayerComponent::Hp (no parallel vitality pool) and reports real allied heals to CalyxThreat.
 * - Zero per-frame TickComponent and zero per-frame net replication; runs lightweight server timers only while ailments or a Circle are active.
 */
UCLASS()
class UCalyxSupportComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCalyxSupportComponent();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---- Required authority integration hooks (wired by root in CalyxStrikes / HuntPlayerComponent / Profile) ----

	/** Resolves Mender support actions (HealBeam, Circle, Purge, Beacon) on server authority. */
	void Resolve(ECalAction Action, float DrawAlpha);

	/** Consumes timed Beacon shield after Combat->Mitigate(Damage). Returns remaining HP damage in [0..Damage]. */
	int32 Absorb(int32 Damage);

	/** Evaluates enemy attack ailments after real HP damage (AppliedDamage > 0) lands on a living Seeker. */
	void Damaged(AActor* InstigatorActor, int32 AttackIndex, int32 AppliedDamage);

	/** Returns rescue channel duration on a DOWNED ally (1.5s while Beacon active, exact NormalSeconds otherwise). */
	float RescueDuration(float NormalSeconds) const;

	/** Clears ailments, shield, beacon, circle, beam, and timers on death/downed, respawn, revive completion, or profile signout. */
	void ResetState();

	/** Optional authority helper for future encounters or tests to apply a bounded ailment directly. */
	void ServerApplyAilment(ECalSupportAilment Ailment, float DurationOverrideSec = -1.0f);

	// ---- Required read-only HUD status getters (safe on server, owner, remote clients, and late joiners) ----

	bool Burning() const;
	bool Shocked() const;
	bool Corrupted() const;
	int32 Shield() const;
	float BeaconRemaining() const;

	// ---- Extended read-only HUD & gameplay queries ----

	bool HasAnyAilment() const;
	float BurnRemaining() const;
	float ShockRemaining() const;
	float CorruptRemaining() const;
	float HealingReceivedMultiplier() const;
	float ShieldGainMultiplier() const;
	float StaminaRegenMultiplier() const;

	int32 ShieldMax() const;
	float Shield01() const;
	float ShieldRemaining() const;
	bool HasBeacon() const;
	float Beacon01() const;

	// ---- Presentation state getters for BattleFx, HuntSound, and HUD ----

	bool HasActiveCircle() const;
	FVector CircleCenter() const { return FVector(Circle.Center); }
	float CircleRadiusCm() const { return Circle.RadiusCm; }
	float CircleRemaining() const;
	float CircleProgress01() const;
	uint8 CircleSerial() const { return Circle.Serial; }

	bool HasActiveBeam() const;
	FVector BeamStart() const;
	FVector BeamEnd() const { return FVector(Beam.TargetPoint); }
	bool IsBeamConnected() const { return HasActiveBeam() && Beam.bConnected; }
	float BeamRemaining() const;
	uint8 BeamSerial() const { return Beam.Serial; }

	uint8 PurgeCueSerial() const { return CastCue.PurgeSerial; }
	FVector PurgeCueOrigin() const { return FVector(CastCue.PurgeOrigin); }
	float PurgeCueRadiusCm() const { return CastCue.PurgeRadiusCm; }
	float PurgeCueAge() const;

	uint8 BeaconCueSerial() const { return CastCue.BeaconSerial; }
	FVector BeaconCueTarget() const { return FVector(CastCue.BeaconTargetPoint); }
	float BeaconCueAge() const;

	uint8 CleanseCueSerial() const { return Status.CleanseSerial; }
	float CleanseCueAge() const;

	uint8 ShieldAbsorbCueSerial() const { return Status.ShieldAbsorbSerial; }
	float ShieldAbsorbCueAge() const;

	/** Bounded owner-only recent cosmetic receipts (heal/cleanse/shield/beacon/absorb) for HUD floating feedback. */
	const TArray<FCalyxSupportReceipt>& RecentReceipts() const { return Receipts; }

	double GetClockTime() const;

private:
	// ---- Authority action resolvers ----
	void ResolveHealBeam(ACalyxCharacter& Caster, float HealingScale, double Now);
	void ResolveCircle(ACalyxCharacter& Caster, float HealingScale, double Now);
	void ResolvePurge(ACalyxCharacter& Caster, float HealingScale, double Now);
	void ResolveBeacon(ACalyxCharacter& Caster, float HealingScale, double Now);

	// ---- Authority helpers ----
	void ServerTickAilments();
	void ServerTickCircle();
	void EnsureAilmentTimerRunning();
	void StopAilmentTimer();
	void StopCircleTimer();

	int32 ApplyHeal(ACalyxCharacter& Caster, ACalyxCharacter& Patient, int32 BaseHeal, float CasterHealingScale, ECalAction Action, bool bCleansedBeforeHeal, double Now);
	bool GrantBeaconToDowned(ACalyxCharacter& Caster, ACalyxCharacter& DownedAlly, float DurationSec, double Now);
	bool GrantShieldToStanding(ACalyxCharacter& Caster, ACalyxCharacter& Ally, float CasterHealingScale, float DurationSec, double Now);
	ACalyxCharacter* FindNearestStandingAllyNear(const ACalyxCharacter& Caster, const FVector& Anchor, float MaxRangeCm, bool bInFoundry) const;
	ACalyxCharacter* FindNearestDownedAllyNear(const ACalyxCharacter& Caster, const FVector& Anchor, float MaxRangeCm, bool bInFoundry) const;

	FCalyxSupportTargetCheck BuildTargetCheck(
		const ACalyxCharacter& Caster,
		const ACalyxCharacter& Candidate,
		const FVector& ReferenceOrigin,
		float MaxRangeCm,
		float MaxVerticalDeltaCm,
		bool bCheckLOS) const;

	bool HasSupportLineOfSight(const FVector& From, const FVector& To, const AActor* IgnoreA, const AActor* IgnoreB) const;
	FVector ResolveCirclePlacement(const ACalyxCharacter& Caster, float CastRangeCm) const;
	bool HasOwnerAuthority() const;
	void NotifyOwnerNetUpdate() const;
	static FString PlayerTag(const ACalyxCharacter* Player);

	// ---- Cosmetic client receipt & RepNotify cues ----
	UFUNCTION(Client, Unreliable)
	void ClientSupportFeedback(ECalAction Action, FVector_NetQuantize At, int32 Amount, uint8 Flags);

	void PushLocalReceipt(ECalAction Action, const FVector& At, int32 Amount, uint8 Flags);

	UFUNCTION()
	void OnRep_Status();

	UFUNCTION()
	void OnRep_Circle();

	UFUNCTION()
	void OnRep_Beam();

	UFUNCTION()
	void OnRep_CastCue();

	// ---- Replicated primitive state (event-driven; zero per-tick net traffic) ----
	UPROPERTY(ReplicatedUsing = OnRep_Status)
	FCalSupportStatusRep Status;

	UPROPERTY(ReplicatedUsing = OnRep_Circle)
	FCalSupportCircleRep Circle;

	UPROPERTY(ReplicatedUsing = OnRep_Beam)
	FCalSupportBeamRep Beam;

	UPROPERTY(ReplicatedUsing = OnRep_CastCue)
	FCalSupportCueRep CastCue;

	// ---- Server-only timers & transient cadence state (never replicated) ----
	FTimerHandle AilmentTimer;
	FTimerHandle CircleTimer;
	FCalyxSupportAilmentTickTimers AilmentTimers;
	float CircleTickHealingScale = 1.0f;
	int32 CircleTicksRemaining = 0;
	bool bCircleInFoundry = false;

	// ---- Client-only cosmetic receipt buffer & RepNotify trackers ----
	TArray<FCalyxSupportReceipt> Receipts;
	uint32 ReceiptSerial = 0;
	uint8 LastSeenCleanseSerial = 0;
	uint8 LastSeenAbsorbSerial = 0;
	uint8 LastSeenCircleSerial = 0;
	uint8 LastSeenBeamSerial = 0;
	uint8 LastSeenPurgeSerial = 0;
	uint8 LastSeenBeaconSerial = 0;
};
