#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "GameFramework/Actor.h"
#include "CalyxElements.h"
#include "CalyxHuntCredit.h"
#include "CalyxMachineData.h"
#include "CalyxMachineGroup.h"
#include "CalyxThreat.h"
#include "CalyxWeaponData.h"
#include "ReachNavigation.h"
#include "ReachMachine.generated.h"

class ACalyxCharacter;
class UReachMachineRig;
class USceneComponent;
struct FHitResult;

/** Replicated high-level simulation phase for Emerald Reach machines (Fanear & Sower). */
UENUM()
enum class EReachMachinePhase : uint8
{
	Patrol = 0,
	Alert = 1,
	Chase = 2,
	Windup = 3,
	PrimaryAttack = 4,
	SecondaryWindup = 5,
	SecondaryAttack = 6,
	Cooldown = 7,
	Stagger = 8,
	Retreat = 9,
	Dead = 10,
};

/**
 * Compact replicated record of the latest accepted hit.
 * Replicated as a normal UPROPERTY (zero reliable multicast RPC storms under 20-player fire).
 */
USTRUCT()
struct FReachMachineHitRep
{
	GENERATED_BODY()

	static constexpr uint8 FlagWeak = 1u << 0;
	static constexpr uint8 FlagPartBroken = 1u << 1;
	static constexpr uint8 FlagExposed = 1u << 2;
	static constexpr uint8 FlagEmpowered = 1u << 3;
	static constexpr uint8 FlagFuelBlast = 1u << 4;

	UPROPERTY()
	uint32 Serial = 0;

	UPROPERTY()
	int32 Damage = 0;

	/** Resolved hit part bit (0..2), or INDEX_NONE (-1) for body/non-weakpoint hits. */
	UPROPERTY()
	int8 PartIndex = INDEX_NONE;

	UPROPERTY()
	ECalAction Action = ECalAction::None;

	UPROPERTY()
	uint8 Flags = 0;

	UPROPERTY()
	double ServerTime = -100.0;

	UPROPERTY()
	FVector_NetQuantize HitLocation = FVector::ZeroVector;

	UPROPERTY()
	FVector_NetQuantizeNormal HitDir = FVector::ForwardVector;

	bool IsWeak() const { return (Flags & FlagWeak) != 0; }
	bool DidBreakPart() const { return (Flags & FlagPartBroken) != 0; }
	bool WasExposed() const { return (Flags & FlagExposed) != 0; }
	bool WasEmpowered() const { return (Flags & FlagEmpowered) != 0; }
	bool WasFuelBlast() const { return (Flags & FlagFuelBlast) != 0; }
};

/**
 * Server-authoritative Emerald Reach valley machine encounter for Fanear and Sower.
 *
 * Ownership contract:
 * - Spawned via SpawnActorDeferred; caller invokes Configure(ECalMachine::Fanear | ECalMachine::Sower)
 *   before FinishSpawning / BeginPlay.
 * - Uses shared CalyxMachines data tables, FCalElements elemental reactions, FCalyxHuntCredit loot credit,
 *   and authority-only FReachPath sloped NavMesh locomotion.
 * - Visuals, colliders, HitPart(), TargetCenter(), and UpdateRig(float) are implemented externally
 *   in ReachMachineRig.cpp using the owned transient Rig handle and this actor's replicated state getters.
 *
 * Part bit layout (BrokenMask bit = 1u << PartIndex, body = INDEX_NONE):
 * - Bit 0 (0x01): Fanear Left Fan / Sower Shoulder Plow
 * - Bit 1 (0x02): Fanear Right Fan / Sower Fuel Cartridge (set on rupture)
 * - Bit 2 (0x04): Fanear Sensor Eye (unbreakable weakpoint)
 */
UCLASS()
class AReachMachine : public AActor, public ICalyxPlacedMachine
{
	GENERATED_BODY()

public:
	AReachMachine();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float Dt) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual FVector GetVelocity() const override { return CurrentVelocity; }
	virtual void PostNetReceiveLocationAndRotation() override;
	virtual void PostNetReceiveVelocity(const FVector& NewVelocity) override;

	/** Called at SpawnActorDeferred before BeginPlay to select Fanear or Sower species. */
	void Configure(ECalMachine InKind) { FCalMachineSetup Setup; Setup.Kind = InKind; Configure(Setup); }
	void Configure(const FCalMachineSetup& Setup);

	/** The machine row at this one's level and tier. */
	const FCalMachine& Rules() const { return Tuning; }
	ECalTier Tier() const { return MachineTier; }

	virtual bool IsDown() const override { return IsDead(); }
	virtual bool IsFighting() const override { return IsEngaged(); }
	virtual bool IsSettled() const override;
	virtual bool IsAsleep() const override { return bAsleep; }
	virtual void SetAsleep(bool bSleep) override;
	virtual void TickAsleep() override;
	/** Server only, for checks. */
	bool IsStampeding() const { return bStampeding; }

	/**
	 * Authoritative damage and status entry point.
	 * Returns actual applied HP damage (0 if rejected/dead/non-positive).
	 * Handles non-Skill body hits, revalidation of attached/exposed parts, tear vs plow/fans,
	 * scaling without losing accumulated damage, Exposed/Brittle cap, Shock stun, and fuel fuse ignition.
	 */
	int32 ServerHit(
		ACalyxCharacter* By,
		int32 Damage,
		int32 PartIndex = INDEX_NONE,
		ECalAction Action = ECalAction::None,
		float Critical = 0.f,
		bool bEmpowered = false,
		ECalAction SourceAction = ECalAction::None);

	/** Authority-only Hunter's Mark: applies a synced 8s weakpoint mark for caster and eligible allies. */
	bool ServerMark(ACalyxCharacter* Caster);
	bool MarkedFor(const ACalyxCharacter* Seeker) const;
	float MarkRemainingSec(const ACalyxCharacter* Seeker) const;
	double TetherRemaining() const { return IsDead() || RootedUntil <= 0.0 ? 0.0 : FMath::Max(0.0, RootedUntil - GetSyncedTimeSeconds()); }

	/** Replicated threat and aggro cues for HUD (server + client + late-join safe). */
	bool HasAggroOn(const ACalyxCharacter* Player) const;
	float ThreatRatio(const ACalyxCharacter* Player) const;

	/** Authority healing-threat and support-credit hooks invoked by CalyxThreat::RecordHealing. */
	bool HasRecentCombatContribution(const FString& GuestId, double Now) const;
	bool ServerRecordHealingThreat(ACalyxCharacter& Healer, ACalyxCharacter& Patient, int32 Restored, float ThreatGain, double Now);

	/** Server-side loot participation check & one-time claim per participant within 420 cm. */
	bool EarnedSalvage(const ACalyxCharacter* Player) const;
	bool CanClaimLoot(const ACalyxCharacter* Player) const;
	bool ServerTryClaimLoot(ACalyxCharacter* Player);

	/** Authority-only immediate life reset back to home patrol with fresh Epoch(). */
	void ServerResetEncounter();

	// ---- Externally implemented rig/collider contract (ReachMachineRig.cpp) ----

	/** Maps a visibility hit to part bit index (0/1/2), or INDEX_NONE (-1) for body. */
	int32 HitPart(const FHitResult& Hit) const;

	/** World-space aim/body center used for line-of-sight, melee checks, and HUD anchoring. */
	FVector TargetCenter() const;
	FVector PartCenter(int32 PartIndex) const;

	// ---- Replicated elemental state & burn serial ----

	/** Replicated elemental buildup, active statuses, and one-shot fuel fuse state. */
	UPROPERTY(Replicated)
	FCalElements Elements;

	/** Monotonic serial so the latest Fire Arrow owns subsequent burn ticks for this life. */
	uint32 BurnSerial = 0;

	// ---- Core identity, health, and part getters ----

	ECalMachine Kind() const { return MachineKind; }
	int32 Hp() const { return CurrentHp; }
	int32 MaxHp() const { return CurrentMaxHp; }
	float HpRatio() const { return CurrentMaxHp > 0 ? FMath::Clamp(static_cast<float>(CurrentHp) / static_cast<float>(CurrentMaxHp), 0.f, 1.f) : 0.f; }
	uint8 BrokenMask() const { return RepBrokenMask; }
	uint32 Epoch() const { return EncounterEpoch; }
	bool IsDead() const { return CurrentPhase == EReachMachinePhase::Dead || CurrentHp <= 0; }
	const FCalElements& Status() const { return Elements; }

	const TCHAR* DisplayName() const { return Tuning.Name; }
	int32 Level() const { return Tuning.Level; }
	float BodyRadiusCm() const;
	float LootClaimRadiusCm() const { return Tuning.LootClaimRadiusCm; }

	int32 PartHp(int32 InPartIndex) const;
	int32 PartMaxHp(int32 InPartIndex) const;
	bool IsPartBroken(int32 InPartIndex) const;
	bool IsPartExposed(int32 InPartIndex) const;
	bool IsDegraded() const;

	// ---- Phase, progress, and presentation getters (safe on server, clients, late joins, HUD, tests) ----

	EReachMachinePhase Phase() const { return CurrentPhase; }
	EReachMachinePhase GetPhase() const { return CurrentPhase; }
	static const TCHAR* PhaseName(EReachMachinePhase InPhase);
	const TCHAR* CurrentPhaseName() const { return PhaseName(CurrentPhase); }
	const TCHAR* CurrentAttackName() const;

	float PhaseElapsedSec() const;
	float PhaseDurationSec() const { return PhaseDuration; }
	float PhaseProgress01() const;

	/** Normalized [0..1] windup progress for whichever windup phase is active (0 otherwise). */
	float Windup01() const;
	float PrimaryWindup01() const;
	float PrimaryAttack01() const;
	float SecondaryWindup01() const;
	float SecondaryAttack01() const;
	/** Normalized [0..1] active attack progress (PrimaryAttack or SecondaryAttack; 0 otherwise). */
	float Attack01() const;
	/** Rig-aligned windup/focus channel (Fanear: 0..0.70 over Windup then 0.70..1.0 snap over Pulse; Sower: Paw 0..1). */
	float RigWindup01() const;
	/** Rig-aligned lunge/charge channel (Fanear: Close Lunge 0..1; Sower: Plow Charge 0..1). */
	float RigAttack01() const;

	/** Alertness [0..1] for rig posture (0 grazing/surveying/dead, 0.65-1.0 wary/combat). */
	float Alert01() const;
	/** Transient hit-flinch [0..1] decaying smoothly after a recent hit (0 on stale/late-join hits). */
	float Hurt01() const;
	/** Smoothed yaw turn rate in deg/s (+ right, - left) on both server and client. */
	float TurnRateDegPerSec() const { return SmoothedTurnRateDegPerSec; }
	double SyncedServerTime() const { return GetSyncedTimeSeconds(); }

	bool IsAlert() const { return CurrentPhase == EReachMachinePhase::Alert; }
	bool IsEngaged() const;
	bool IsWindingUp() const { return CurrentPhase == EReachMachinePhase::Windup || CurrentPhase == EReachMachinePhase::SecondaryWindup; }
	bool IsAttacking() const { return CurrentPhase == EReachMachinePhase::PrimaryAttack || CurrentPhase == EReachMachinePhase::SecondaryAttack; }
	bool IsStaggered() const { return CurrentPhase == EReachMachinePhase::Stagger; }
	bool IsRetreating() const { return CurrentPhase == EReachMachinePhase::Retreat; }

	bool IsExposed() const;
	float RemainingExposedSec() const;
	bool IsBrittle() const { return !IsDead() && Elements.IsBrittle(GetSyncedTimeSeconds()); }
	bool IsShocked() const { return !IsDead() && Elements.IsShocked(GetSyncedTimeSeconds()); }
	bool IsBurning() const { return !IsDead() && Elements.IsBurning(GetSyncedTimeSeconds()); }
	bool IsFuelFuseLit() const { return !IsDead() && Elements.IsFuelFuseLit(GetSyncedTimeSeconds()); }
	bool IsFuelConsumed() const { return Elements.IsFuelConsumed(); }
	float RemainingResetSec() const;

	// ---- Latest hit & fuel rupture feedback (event-driven replicated UPROPERTYs) ----

	const FReachMachineHitRep& LastHitInfo() const { return LastHit; }
	uint32 LastHitSerial() const { return LastHit.Serial; }
	int32 LastHitDamage() const { return LastHit.Damage; }
	int32 LastHitPart() const { return static_cast<int32>(LastHit.PartIndex); }
	bool WasLastHitWeak() const { return LastHit.IsWeak(); }
	FVector LastHitLocation() const { return FVector(LastHit.HitLocation); }
	FVector LastHitDir() const { return FVector(LastHit.HitDir); }
	float LastHitAge() const;

	uint32 FuelBurstSerial() const { return FuelBurstCount; }
	float FuelBurstAge() const;

	int32 ParticipantCount() const { return Participants.Num(); }
	int32 ScaledPlayers() const { return ScaledPlayerCount; }

	static constexpr float LootClaimRadius = 420.f;
	static constexpr float FanearBodyRadiusCm = 90.f;
	static constexpr float SowerBodyRadiusCm = 100.f;

private:
	/** Externally implemented in ReachMachineRig.cpp; called after BeginPlay init and after Tick movement on server & client. */
	void UpdateRig(float Dt);

	// ---- Replication callbacks ----
	UFUNCTION()
	void OnRep_Kind();

	UFUNCTION()
	void OnRep_Breed() { ApplyBreed(); }

	UFUNCTION()
	void OnRep_Hp(int32 OldHp);

	UFUNCTION()
	void OnRep_BrokenMask(uint8 OldBrokenMask);

	UFUNCTION()
	void OnRep_Phase(EReachMachinePhase OldPhase);

	// ---- Authority AI & state transitions ----
	void ServerTickAI(float Dt);
	void EnterPhase(EReachMachinePhase NewPhase, float DurationSeconds, bool bFromReset = false);
	void ApplyBreed();
	bool TryReturn();
	void AnswerAlarm();
	void InitializePoolsFromTable(int32 PlayerCount);
	void RefreshEncounterScaling(bool bAllowResetPools);
	void RefreshCachedPlayers(double Now);
	int32 CountActiveEncounterPlayers() const;

	// ---- Target perception & calm-player safety ----
	bool IsEligiblePlayer(const ACalyxCharacter* Candidate, float MaxDistFromHome, bool bAllowFitting) const;
	bool IsPlayerNoisyOrHostile(const ACalyxCharacter* Candidate, float Dist2D) const;
	ACalyxCharacter* FindProximityThreat(bool bRequireNoisy, float RadiusOverride = -1.f) const;
	ACalyxCharacter* SelectCombatTarget() const;
	bool HasClearAttackLOS(const ACalyxCharacter* Target) const;

	// ---- Movement & navigation helpers ----
	void TurnToward(const FVector& TargetLocation, float TurnRateDegPerSec, float Dt);
	void TurnTowardDir(const FVector& DesiredDir2D, float TurnRateDegPerSec, float Dt);
	bool StepPathToward(const FVector& Goal, float SpeedCmPerSec, float Dt, float StopDistanceCm);
	bool StepLockedLine(const FVector& Dir2D, float SpeedCmPerSec, float Dt, float StopNearTargetCm);
	bool PickNextPatrolGoal(FVector& OutGoal) const;
	bool PickRetreatGoal(const FVector& ThreatLoc, FVector& OutGoal) const;

	// ---- Herd & attack helpers ----
	void NotifySowerHerdScatter(const FVector& DisturbanceLoc);
	void ServerAlertFromHerd(const FVector& DisturbanceLoc);
	void PerformPrimaryAttackHit();
	void PerformSecondaryAttackHit();
	void DeliverConeDamage(
		const FCalMachineAttack& Attack,
		int32 AttackIndex,
		const FVector& AttackDir2D,
		bool bAllowCloseFrontFallback,
		bool bSingleHitPerPlayer);

	// ---- Part break, tear & fuel detonation ----
	int32 ResolveTearPartIndex(const ACalyxCharacter* By, int32 ExplicitPartIndex) const;
	void HandleFuelExplosion(double Now);
	int32 ApplyFuelBlastDamage(ACalyxCharacter* Igniter, const FString& IgniterGuestId, int32 BlastDamage, const FVector& Origin, bool bIsSelf);

	// ---- Shared utilities ----
	void SyncThreatCue(const ACalyxCharacter* ResolvedAggroTarget = nullptr);
	double GetSyncedTimeSeconds() const;
	void RecordHitFeedback(
		int32 AppliedDamage,
		int32 ResolvedPartIndex,
		ECalAction Action,
		uint8 Flags,
		const FVector& HitLoc,
		const FVector& HitDir,
		double Now);
	void UpdateKinematicsFeedback(float Dt);
	static FString ResolveGuestId(const ACalyxCharacter* Player);
	static FString PlayerTag(const ACalyxCharacter* Player);

	// ---- Components & external rig handle ----
	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TObjectPtr<class UReachMachineRig> Rig;

	// ---- Compact replicated state (event-driven; zero per-tick net traffic) ----
	UPROPERTY(ReplicatedUsing = OnRep_Kind)
	ECalMachine MachineKind = ECalMachine::Fanear;

	UPROPERTY(ReplicatedUsing = OnRep_Breed)
	int32 MachineLevel = 0; // 0 until somebody configures it: the species' own

	UPROPERTY(ReplicatedUsing = OnRep_Breed)
	ECalTier MachineTier = ECalTier::Ordinary;

	FCalMachine Tuning = CalyxMachines::Get(ECalMachine::Fanear);

	UPROPERTY(ReplicatedUsing = OnRep_Hp)
	int32 CurrentHp = 200;

	UPROPERTY(Replicated)
	int32 CurrentMaxHp = 200;

	UPROPERTY(Replicated)
	int32 PartHp0 = 55;

	UPROPERTY(Replicated)
	int32 PartHp1 = 55;

	UPROPERTY(Replicated)
	int32 PartMaxHp0 = 55;

	UPROPERTY(Replicated)
	int32 PartMaxHp1 = 55;

	UPROPERTY(ReplicatedUsing = OnRep_BrokenMask)
	uint8 RepBrokenMask = 0;

	UPROPERTY(ReplicatedUsing = OnRep_Phase)
	EReachMachinePhase CurrentPhase = EReachMachinePhase::Patrol;

	UPROPERTY(Replicated)
	uint8 PhaseSerial = 0;

	UPROPERTY(Replicated)
	double PhaseStartServerTime = 0.0;

	UPROPERTY(Replicated)
	float PhaseDuration = 0.f;

	UPROPERTY(Replicated)
	uint32 EncounterEpoch = 1;

	UPROPERTY(Replicated)
	int32 ScaledPlayerCount = 1;

	UPROPERTY(Replicated)
	double ExposedUntil = 0.0;

	UPROPERTY(Replicated)
	FReachMachineHitRep LastHit;

	UPROPERTY(Replicated)
	uint32 FuelBurstCount = 0;

	UPROPERTY(Replicated)
	double FuelBurstTime = -100.0;

	UPROPERTY(Replicated)
	FCalyxThreatCueRep ThreatCue;

	UPROPERTY(Replicated)
	TArray<FCalyxMarkRep> ActiveMarks;

	// ---- Server-only encounter & AI state ----
	FReachPath NavPath;
	FVector HomeLocation = FVector::ZeroVector;
	float HomeYaw = 0.f;
	uint32 WanderSalt = 1;
	uint32 WanderStep = 0;
	bool bHasPatrolGoal = false;
	FVector PatrolGoal = FVector::ZeroVector;
	float PatrolPauseRemaining = 0.f;

	bool bHasRetreatGoal = false;
	FVector RetreatGoal = FVector::ZeroVector;
	FVector LastDisturbanceLocation = FVector::ZeroVector;
	float RetreatRepathCooldown = 0.f;
	float RetreatElapsed = 0.f;

	TSharedPtr<FCalyxMachineGroup> Group;
	TArray<FVector2D> PatrolPoints;
	float TerritoryRadius = 0.f;
	float ReturnDelay = 0.f;
	float HealthShare = 1.f;
	uint32 SeenAlarm = 0;
	uint32 StampedeEpoch = 0; // The life in which this lead animal already set the herd off
	bool bStampeding = false;
	bool bCalm = false;
	bool bPlaced = false;
	bool bAsleep = false;

	bool bProvoked = false;
	bool bDidPhaseHit = false;
	bool bPendingPrimaryFollowup = false;
	FVector AttackLockedDir = FVector::ForwardVector;

	float PerceptionCooldown = 0.f;
	float ScalingCheckCooldown = 0.f;
	float DisengageElapsed = 0.f;
	double TauntedUntil = 0.0;
	UPROPERTY(Replicated) double RootedUntil = 0.0;

	FString TauntedGuestId;
	FString CurrentTargetGuestId;
	TWeakObjectPtr<ACalyxCharacter> CurrentTarget;
	TWeakObjectPtr<ACalyxCharacter> FuelIgniter;
	FString FuelIgniterGuestId;

	FCalyxThreatTable ThreatTable;
	FCalyxHuntCredit Participants;
	TArray<TWeakObjectPtr<ACalyxCharacter>> MarkCasters;
	TArray<TWeakObjectPtr<ACalyxCharacter>> CachedPlayers;
	TArray<TWeakObjectPtr<ACalyxCharacter>> AttackHitPlayers;

	// ---- Movement smoothing & kinematics ----
	FVector CurrentVelocity = FVector::ZeroVector;
	FVector NetTargetLocation = FVector::ZeroVector;
	FRotator NetTargetRotation = FRotator::ZeroRotator;
	bool bHasNetTarget = false;

	FVector PrevTickLocation = FVector::ZeroVector;
	float PrevTickYaw = 0.f;
	float SmoothedTurnRateDegPerSec = 0.f;
};
