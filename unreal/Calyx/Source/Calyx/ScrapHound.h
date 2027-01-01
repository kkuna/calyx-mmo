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
#include "HoundTargets.h"
#include "ScrapHound.generated.h"

class ACalyxCharacter;
class UBoxComponent;
class USceneComponent;
class UScrapHoundVisualComponent;
class USphereComponent;
struct FHitResult;

UENUM()
enum class EScrapHoundPhase : uint8
{
	Patrol,
	Chase,
	Windup,
	Swipe1,
	Swipe2,
	Cooldown,
	Stagger,
	Dead
};

/**
 * Server-authoritative Scrap-Hound hunt encounter.
 * Ground pivot at Z=0, +X forward.
 * - Torso collider at local (0, 0, 95) cm
 * - Jaw spring weakpoint (Part 0, breakable) at local (112, 0, 90) cm, radius 34 cm
 * - Rear shock cell weakpoint proxy (Part 1, unbreakable shock trigger) at local (-92, 0, 91) cm, radius 24 cm
 *   (covers actual art mount (-90, 0, 93) cm radius 20 cm with motion tolerance until rigged; matching on authority & client)
 * Uses shared CalyxMachines data, FCalElements elemental buildup/reactions, FCalyxHuntCredit
 * reconnect-safe loot credit, and server-authoritative FReachPath / ReachNavigation terrain traversal.
 */
UCLASS()
class AScrapHound : public AActor, public ICalyxPlacedMachine
{
	GENERATED_BODY()

public:
	AScrapHound();

	/** Call between SpawnActorDeferred and FinishSpawning. Without it this is an ordinary Hound of the species' own level. */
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
	bool IsCircling() const { return bCircling; }

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float Dt) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual FVector GetVelocity() const override { return CurrentVelocity; }
	virtual void PostNetReceiveLocationAndRotation() override;
	virtual void PostNetReceiveVelocity(const FVector& NewVelocity) override;

	/**
	 * Authoritative damage and elemental status entry point connected by weapon strike resolution.
	 * Returns actual applied HP damage (0 if dead, non-positive, or rejected).
	 */
	int32 ServerHit(
		ACalyxCharacter* By,
		int32 Damage,
		bool bJaw,
		ECalAction Action = ECalAction::None,
		float Critical = 0.f,
		bool bEmpowered = false,
		bool bCell = false,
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

	/** Authority-only immediate encounter reset back to home patrol with fresh Epoch() and BurnSerial. */
	void ServerResetEncounter();

	/** Server-side loot participation check & one-time claim per participant per kill. */
	bool EarnedSalvage(const ACalyxCharacter* Player) const;
	bool CanClaimLoot(const ACalyxCharacter* Player) const;
	bool ServerTryClaimLoot(ACalyxCharacter* Player);

	// ---- Replicated elemental state & burn ownership (usable by CalyxStrikes & HUD) ----

	/** Replicated elemental buildup and active status timers (Brittle, Shock stun, Burn). */
	UPROPERTY(Replicated)
	FCalElements Elements;

	/** The most recent Fire Arrow owns the next four burn ticks for this life. */
	uint32 BurnSerial = 0;

	// ---- Hit proxy & world-space target queries (authority + client matching) ----

	/** Identifies whether an ECC_Visibility trace/sweep hit the jaw spring weakpoint collider. */
	bool IsJawHit(const FHitResult& Hit) const;

	/** Identifies whether an ECC_Visibility trace/sweep hit the rear shock cell weakpoint proxy. */
	bool IsCellHit(const FHitResult& Hit) const;

	/** Maps a visibility hit to CalyxMachines part bit (0 = Jaw Spring, 1 = Shock Cell, INDEX_NONE = body). */
	int32 HitPart(const FHitResult& Hit) const;

	/** Stable world-space torso aim/LOS center matching actor-space (0, 0, 95) cm. */
	FVector TargetCenter() const;

	/** World-space jaw spring weakpoint center matching actor-space (112, 0, 90) cm. */
	FVector JawCenter() const;

	/** World-space rear shock cell center matching actor-space (-92, 0, 91) cm. */
	FVector CellCenter() const;

	/** World-space center for part bit (0 = Jaw Spring, 1 = Shock Cell, fallback = TargetCenter). */
	FVector PartCenter(int32 InPartIndex) const;

	USphereComponent* GetJawCollider() const { return JawCollider; }
	USphereComponent* GetCellCollider() const { return CellCollider; }
	UScrapHoundVisualComponent* GetVisualComponent() const { return Visual; }

	// ---- Core identity, health, part, status, and phase getters (consistent with ReachMachine) ----

	ECalMachine Kind() const { return ECalMachine::Hound; }
	const TCHAR* DisplayName() const { return Tuning.Name; }
	int32 Level() const { return Tuning.Level; }

	int32 GetHp() const { return Hp; }
	int32 GetMaxHp() const { return MaxHp; }
	float HpRatio() const { return MaxHp > 0 ? FMath::Clamp(static_cast<float>(Hp) / static_cast<float>(MaxHp), 0.f, 1.f) : 0.f; }
	uint8 BrokenMask() const { return IsJawBroken() ? static_cast<uint8>(1u << 0) : 0u; }
	uint32 Epoch() const { return EncounterEpoch; }

	int32 PartHp(int32 InPartIndex) const;
	int32 PartMaxHp(int32 InPartIndex) const;
	bool IsPartBroken(int32 InPartIndex) const;
	bool IsPartExposed(int32 InPartIndex) const;
	bool IsDegraded() const;

	const FCalElements& Status() const { return Elements; }
	bool IsExposed() const { return !IsDead() && ExposedUntil > GetSyncedTimeSeconds(); }
	float RemainingExposedSec() const;
	bool IsBrittle() const { return !IsDead() && Elements.IsBrittle(GetSyncedTimeSeconds()); }
	bool IsShocked() const { return !IsDead() && Elements.IsShocked(GetSyncedTimeSeconds()); }
	bool IsBurning() const { return !IsDead() && Elements.IsBurning(GetSyncedTimeSeconds()); }

	/** Normalized [0..1] progress through the current windup telegraph; 0 outside Windup. */
	float Windup01() const;

	/** True when the hound has been defeated and is awaiting loot claims / encounter reset. */
	bool IsDead() const { return Phase == EScrapHoundPhase::Dead || Hp <= 0; }

	/** True once the jaw spring has been snapped (shortens reach and disables the second swipe). */
	bool IsJawBroken() const { return JawHp <= 0; }

	bool IsEngaged() const { return !IsDead() && Phase != EScrapHoundPhase::Patrol; }
	bool IsStaggered() const { return Phase == EScrapHoundPhase::Stagger; }
	float RemainingResetSec() const;
	double SyncedServerTime() const { return GetSyncedTimeSeconds(); }

	/** Current replicated AI phase. */
	EScrapHoundPhase GetPhase() const { return Phase; }

	/** Human-readable phase name matching telemetry output. */
	static const TCHAR* PhaseName(EScrapHoundPhase InPhase);

	float BodyRadiusCm() const { return HoundBodyRadiusCm * Tuning.Size; }
	float LootClaimRadiusCm() const { return Tuning.LootClaimRadiusCm; }
	int32 ParticipantCount() const { return Participants.Num(); }
	int32 ScaledPlayers() const { return ScaledPlayerCount; }

	/** Maximum distance (cm) from the defeated hound at which a participant may claim loot. */
	static constexpr float LootClaimRadius = 420.f;
	static constexpr float HoundBodyRadiusCm = 68.f;
	static constexpr float JawRadiusCm = 34.f;
	static constexpr float CellRadiusCm = 24.f;
	static FVector TorsoLocalOffset() { return FVector(0.f, 0.f, 95.f); }
	static FVector JawLocalOffset() { return FVector(112.f, 0.f, 90.f); }
	static FVector CellLocalOffset() { return FVector(-92.f, 0.f, 91.f); }

	// ---- Replicated public encounter health (preserved for HUD, sound, pilot, and return check) ----
	UPROPERTY(ReplicatedUsing = OnRep_Hp)
	int32 Hp = 220;

	UPROPERTY(Replicated)
	int32 MaxHp = 220;

	UPROPERTY(ReplicatedUsing = OnRep_JawHp)
	int32 JawHp = 66;

	UPROPERTY(Replicated)
	int32 MaxJawHp = 66;

	// ---- UI hit feedback (populated on server & clients via reliable multicast) ----
	int32 LastDamage = 0;
	bool bLastWeak = false;
	float LastHitTime = -100.f;
	FVector LastHitDir = FVector::ForwardVector;
	FVector LastHitLocation = FVector::ZeroVector;

private:
	// ---- Replication callbacks & RPCs ----
	UFUNCTION()
	void OnRep_Breed() { ApplyBreed(); }

	UFUNCTION()
	void OnRep_Hp(int32 OldHp);

	UFUNCTION()
	void OnRep_JawHp(int32 OldJawHp);

	UFUNCTION()
	void OnRep_Phase(EScrapHoundPhase OldPhase);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastHitFeedback(int32 AppliedDamage, bool bWeakSpot, FVector_NetQuantizeNormal HitDir, FVector_NetQuantize HitLocation);

	// ---- Server AI & scaling ----
	void ServerTickAI(float Dt);
	void EnterPhase(EScrapHoundPhase NewPhase, float DurationSeconds, bool bFromReset = false);
	void ApplyBreed();
	bool TryReturn();
	void AnswerAlarm();
	/** True while it is still on its way round behind the target, with somewhere to go. */
	bool StepCircle(const ACalyxCharacter& Target, float Dt);
	void InitializePoolsFromTable(int32 PlayerCount);
	void RefreshEncounterScaling(bool bAllowResetPools);
	void RefreshCachedPlayers(double Now);
	int32 CountActiveEncounterPlayers() const;
	void TryGroundHome();

	// ---- Target perception & combat ----
	ACalyxCharacter* SelectTarget(bool bProximityOnly) const;
	bool IsValidTarget(const ACalyxCharacter* Candidate, float MaxDistFromHome, bool bAllowFitting = false) const;
	bool HasClearAttackLOS(const ACalyxCharacter* Target) const;
	void PerformSwipeHit(int32 SwipeIndex);

	// ---- Sloped NavMesh & locked-line locomotion ----
	void TurnToward(const FVector& TargetLocation, float TurnRateDegPerSec, float Dt);
	void TurnTowardDir(const FVector& DesiredDir2D, float TurnRateDegPerSec, float Dt);
	bool StepPathToward(const FVector& Goal, float SpeedCmPerSec, float Dt, float StopDistanceCm);
	bool StepLockedLine(const FVector& Dir2D, float SpeedCmPerSec, float Dt, float StopNearTargetCm);
	bool ResolvePatrolWaypoint(FVector& OutWaypoint) const;

	// ---- Shared & client helpers ----
	void SyncThreatCue(const ACalyxCharacter* ResolvedAggroTarget = nullptr);
	void UpdateCollisionForPhase();
	double GetSyncedTimeSeconds() const;
	float Swipe01() const;
	static FString ResolveGuestId(const ACalyxCharacter* Player);
	static FString PlayerTag(const ACalyxCharacter* Player);

	// ---- Components ----
	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY()
	TObjectPtr<UBoxComponent> TorsoCollider;

	UPROPERTY()
	TObjectPtr<USphereComponent> JawCollider;

	UPROPERTY()
	TObjectPtr<USphereComponent> CellCollider;

	UPROPERTY()
	TObjectPtr<UScrapHoundVisualComponent> Visual;

	// ---- Replicated phase & encounter state (changes only on transitions; zero per-tick net traffic) ----
	UPROPERTY(ReplicatedUsing = OnRep_Breed)
	int32 MachineLevel = 0; // 0 until somebody configures it: the species' own

	UPROPERTY(ReplicatedUsing = OnRep_Breed)
	ECalTier MachineTier = ECalTier::Ordinary;

	FCalMachine Tuning = CalyxMachines::Get(ECalMachine::Hound);

	UPROPERTY(ReplicatedUsing = OnRep_Phase)
	EScrapHoundPhase Phase = EScrapHoundPhase::Patrol;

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
	FCalyxThreatCueRep ThreatCue;

	UPROPERTY(Replicated)
	TArray<FCalyxMarkRep> ActiveMarks;

	// ---- Server-only encounter & navigation state ----
	FReachPath NavPath;
	FVector HomeLocation = FVector(300.f, 0.f, 0.f);
	float HomeYaw = 180.f;
	bool bHomeGrounded = false;

	TSharedPtr<FCalyxMachineGroup> Group;
	TArray<FVector2D> PatrolPoints;
	float TerritoryRadius = 0.f;
	float ReturnDelay = 0.f;
	float HealthShare = 1.f;
	uint32 SeenAlarm = 0;
	float CircleElapsed = 0.f;
	bool bCircling = false;
	bool bCalm = false;
	bool bPlaced = false;
	bool bAsleep = false;

	int32 PatrolIndex = 0;
	bool bHasPatrolWaypoint = false;
	FVector ActivePatrolWaypoint = FVector::ZeroVector;
	float PatrolPauseRemaining = 0.f;
	float PatrolBlockedElapsed = 0.f;

	float PerceptionCooldown = 0.f;
	float ScalingCheckCooldown = 0.f;
	float DisengageElapsed = 0.f;
	bool bDidPhaseHit = false;
	FVector AttackLockedDir = FVector::ForwardVector;

	double TauntedUntil = 0.0;
	UPROPERTY(Replicated) double RootedUntil = 0.0;
	FString TauntedGuestId;
	FString CurrentTargetGuestId;
	TWeakObjectPtr<ACalyxCharacter> CurrentTarget;
	FCalyxThreatTable ThreatTable;
	FCalyxHuntCredit Participants;
	TArray<TWeakObjectPtr<ACalyxCharacter>> MarkCasters;
	TArray<TWeakObjectPtr<ACalyxCharacter>> CachedPlayers;
	TArray<TWeakObjectPtr<ACalyxCharacter>> AttackHitPlayers;

	// ---- Movement & client pose smoothing ----
	FVector CurrentVelocity = FVector::ZeroVector;
	FVector NetTargetLocation = FVector::ZeroVector;
	FRotator NetTargetRotation = FRotator::ZeroRotator;
	bool bHasNetTarget = false;

	FVector PrevVisualLocation = FVector::ZeroVector;
	FHoundTargets PoseTargets;
	float VisualSpeed = 0.f;
	float VisualStun01 = 0.f;
	float VisualDeath01 = 0.f;
};
