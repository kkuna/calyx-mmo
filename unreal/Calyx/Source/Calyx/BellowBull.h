#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "GameFramework/Actor.h"
#include "CalyxElements.h"
#include "CalyxHuntCredit.h"
#include "CalyxThreat.h"
#include "CalyxWeaponData.h"
#include "BellowBullRules.h"
#include "BellowBull.generated.h"

class ACalyxCharacter;
class UBullRig;
class USceneComponent;
struct FHitResult;

/** Replicated high-level combat & pose phase for the Part 5 Alpha Bellow-Bull. */
UENUM()
enum class EBellowBullPhase : uint8
{
	Idle = 0,
	Pursue = 1,
	Charge = 2,
	Vent = 3,
	Brace = 4,
	Rush = 5,
	Heave = 6,
	Smash = 7,
	Pressure = 8,
	Recover = 9,
	Stagger = 10,
	Dead = 11,
};

/** Standardized ground telegraph shapes driven by replicated cast timestamps. */
UENUM()
enum class EBellowBullTelegraph : uint8
{
	None = 0,
	Cone = 1,     // Red Cone: Charge -> Vent vapor sweep (clamped by intact valves)
	Line = 2,     // Red Line: Brace -> Rush locked charge corridor
	Circle = 3,   // Red Circle: Heave -> Smash ground slam
	GoldRing = 4, // Gold Stack/Soak Ring: shared pressure collapse
};

/** Which flank of the vapor sweep is currently safe due to broken pressure valves. */
UENUM()
enum class EBellowBullSafeSide : uint8
{
	None = 0,  // Both valves intact: full -55..+55 sweep
	Left = 1,  // Left valve (0, -Y) broken: left side safe, sweep 0..+55
	Right = 2, // Right valve (1, +Y) broken: right side safe, sweep -55..0
	Both = 3,  // Both valves broken: vapor sweep shut off, ram emphasized
};

/**
 * Compact replicated record of the latest accepted hit.
 * Matches FReachMachineHitRep conventions (zero per-hit reliable multicast RPC storms).
 */
USTRUCT()
struct FBellowBullHitRep
{
	GENERATED_BODY()

	static constexpr uint8 FlagWeak = 1u << 0;
	static constexpr uint8 FlagPartBroken = 1u << 1;
	static constexpr uint8 FlagExposed = 1u << 2;
	static constexpr uint8 FlagEmpowered = 1u << 3;

	UPROPERTY()
	uint32 Serial = 0;

	UPROPERTY()
	int32 Damage = 0;

	/** Resolved hit part index (0 = Left Valve, 1 = Right Valve, 2 = Throat), or INDEX_NONE (-1) for body. */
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
};

/**
 * Locked cast geometry replicated once on telegraph start (zero per-frame RPCs, no player actor references).
 * Consumed directly by visual ground telegraphs, rig, and boss HUD bar.
 */
USTRUCT()
struct FBellowBullCastRep
{
	GENERATED_BODY()

	UPROPERTY()
	uint8 Serial = 0;

	UPROPERTY()
	EBellowBullTelegraph Shape = EBellowBullTelegraph::None;

	/** Locked ground-plane origin of the cone, line, circle, or gold soak ring. */
	UPROPERTY()
	FVector_NetQuantize Origin = FVector::ZeroVector;

	/** Locked horizontal unit forward vector for cone/line/circle orientation. */
	UPROPERTY()
	FVector_NetQuantizeNormal Dir = FVector::ForwardVector;

	/** Length in cm (1100 for Cone, clamped <= 1440 for Line, 0 for Circle/GoldRing). */
	UPROPERTY()
	float Length = 0.f;

	/** Radius or half-width in cm (180 half-width for Line, 480 for Circle, 460 for GoldRing). */
	UPROPERTY()
	float Radius = 0.f;

	/** Cone arc start in local degrees (-55 or 0). */
	UPROPERTY()
	float ArcFromDeg = 0.f;

	/** Cone arc end in local degrees (0 or +55). */
	UPROPERTY()
	float ArcToDeg = 0.f;

	/** Instantaneous vapor jet half-width in degrees (9). */
	UPROPERTY()
	float JetHalfWidthDeg = 0.f;

	/** Locked target/end world point (Rush endpoint, Smash center, GoldRing center, Cone aim end). */
	UPROPERTY()
	FVector_NetQuantize Target = FVector::ZeroVector;

	/** Minimum nearby players needed inside GoldRing to fully mitigate pressure collapse. */
	UPROPERTY()
	uint8 RequiredSoakers = 1;

	/** Synced server timestamp of primary impact / vent start / pressure collapse. */
	UPROPERTY()
	double ImpactServerTime = 0.0;
};

/**
 * Server-authoritative Part 5 Alpha Bellow-Bull mini-boss encounter.
 *
 * Ownership contract:
 * - Default movable USceneComponent root at the bull's feet (ground pivot Z=0, +X forward, +Y right).
 * - Runs in a flat circular foundry yard centered at (180000, 0, 0), radius 2900 cm, pursuit capped
 *   within 2350 cm, fixed boss home (+500, 0) yaw 180, arrival alcove near (-2240, 0).
 * - Visuals, colliders, pose rig, HitPart(), PartCenter(), TargetCenter(), and UpdateRig(float)
 *   are supplied externally using the owned transient Rig handle and this actor's public state API.
 *
 * Part index layout (BrokenMask bit = 1u << PartIndex, body = INDEX_NONE):
 * - 0 (bit 0x01): Left Pressure Valve (-Y) — breakable; opens left safe side (sweep 0..+55)
 * - 1 (bit 0x02): Right Pressure Valve (+Y) — breakable; opens right safe side (sweep -55..0)
 * - 2: Copper Throat — unbreakable weakpoint (2.0x crit)
 */
UCLASS()
class ABellowBull : public AActor
{
	GENERATED_BODY()

public:
	ABellowBull();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float Dt) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual FVector GetVelocity() const override { return CurrentVelocity; }
	virtual void PostNetReceiveLocationAndRotation() override;
	virtual void PostNetReceiveVelocity(const FVector& NewVelocity) override;

	/** Optional authority setup before BeginPlay to relocate the circular foundry yard center. */
	void ConfigureArena(const FVector& InArenaCenter);

	/**
	 * Authoritative damage, valve-break, threat, and elemental entry point (matches AReachMachine::ServerHit).
	 * Returns actual applied HP damage (0 if rejected/dead/non-positive).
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

	/** Authority-only full encounter reset back to fixed home (+500, 0) yaw 180 with fresh Epoch() and BurnSerial. */
	void ServerResetEncounter();

	/** Server-side loot participation check, LOS validation, & one-time claim per contributor. */
	void CreditRescue(const ACalyxCharacter& Helper, const ACalyxCharacter& Ally);
	bool EarnedSalvage(const ACalyxCharacter* Player) const;
	bool HasClaimLineOfSight(const ACalyxCharacter* Player) const;
	bool CanClaimLoot(const ACalyxCharacter* Player) const;
	bool ServerTryClaimLoot(ACalyxCharacter* Player);

	// ---- Externally implemented rig/collider contract (declared only) ----

	/** Maps a visibility hit to part index (0 = Left Valve, 1 = Right Valve, 2 = Throat), or INDEX_NONE (-1) for body. */
	int32 HitPart(const FHitResult& Hit) const;

	/** World-space center for part index (0/1/2), or TargetCenter() for out-of-range. */
	FVector PartCenter(int32 Part) const;

	/** World-space aim/body center used for line-of-sight, melee checks, and HUD anchoring. */
	FVector TargetCenter() const;

	// ---- Replicated elemental state & burn ownership ----

	UPROPERTY(Replicated)
	FCalElements Elements;

	/** Monotonic serial so the latest Fire Arrow owns subsequent burn ticks for this life. */
	uint32 BurnSerial = 0;

	// ---- Identity, health, parts, and scaling ----

	const TCHAR* DisplayName() const { return TEXT("Alpha Bellow-Bull"); }
	int32 Level() const { return BellowBullRules::BossLevel; }
	float BodyRadiusCm() const { return BellowBullRules::BodyRadiusCm; }
	float LootClaimRadiusCm() const { return LootClaimRadius; }
	uint8 SalvagePartMask() const { return RepBrokenMask & BellowBullRules::BothValvesMask; }

	static constexpr float LootClaimRadius = 520.f;
	static constexpr float MaxLootClaimDeltaZCm = 240.f;

	int32 Hp() const { return CurrentHp; }
	int32 MaxHp() const { return CurrentMaxHp; }
	float HpRatio() const { return CurrentMaxHp > 0 ? FMath::Clamp(static_cast<float>(CurrentHp) / static_cast<float>(CurrentMaxHp), 0.f, 1.f) : 0.f; }
	uint8 BrokenMask() const { return RepBrokenMask; }
	uint32 Epoch() const { return EncounterEpoch; }
	bool IsDead() const { return CurrentPhase == EBellowBullPhase::Dead || CurrentHp <= 0; }
	const FCalElements& Status() const { return Elements; }

	int32 PartHp(int32 Part) const;
	int32 PartMaxHp(int32 Part) const;
	float PartHpRatio(int32 Part) const;
	bool IsPartBroken(int32 Part) const;
	bool IsPartExposed(int32 Part) const;
	bool IsLeftValveBroken() const { return (RepBrokenMask & BellowBullRules::LeftValveBit) != 0; }
	bool IsRightValveBroken() const { return (RepBrokenMask & BellowBullRules::RightValveBit) != 0; }
	bool AreBothValvesBroken() const { return (RepBrokenMask & BellowBullRules::BothValvesMask) == BellowBullRules::BothValvesMask; }
	bool IsDegraded() const { return (RepBrokenMask & BellowBullRules::BothValvesMask) != 0; }

	int32 ScaledPlayers() const { return ScaledPlayerCount; }
	int32 ParticipantCount() const { return Ledger.ParticipantCount(); }
	int32 ContributionOf(const FString& GuestId) const { return Ledger.GetContribution(GuestId); }
	const TMap<FString, int32>& ContributionLedger() const { return Ledger.ContributionByGuest; }

	// ---- Phase, labels, timings, and pose channels (server + client + late-join safe) ----

	EBellowBullPhase Phase() const { return CurrentPhase; }
	EBellowBullPhase GetPhase() const { return CurrentPhase; }
	static const TCHAR* PhaseName(EBellowBullPhase InPhase);
	const TCHAR* CurrentPhaseName() const { return PhaseName(CurrentPhase); }
	const TCHAR* CurrentAttackName() const;

	double SyncedServerTime() const { return GetSyncedTimeSeconds(); }
	double PhaseStartTime() const { return PhaseStartServerTime; }
	float PhaseElapsedSec() const;
	float PhaseDurationSec() const { return PhaseDuration; }
	float PhaseTimeRemainingSec() const;
	float PhaseProgress01() const;

	/** Normalized [0..1] channels directly matching BullPose.h FInput. */
	float Charge01() const;
	float Vent01() const;
	float Brace01() const;
	float Rush01() const;
	float Heave01() const;
	float Smash01() const;
	float Pressure01() const;
	float Stagger01() const;
	float Down01() const;
	float Alert01() const;
	float Hurt01() const;
	float TurnRateDegPerSec() const { return SmoothedTurnRateDegPerSec; }
	bool IsColdVapor() const { return IsBrittle(); }

	bool IsIdle() const { return CurrentPhase == EBellowBullPhase::Idle; }
	bool IsEngaged() const { return !IsDead() && CurrentPhase != EBellowBullPhase::Idle; }
	bool IsWindingUp() const;
	bool IsAttacking() const;
	bool IsStaggered() const { return CurrentPhase == EBellowBullPhase::Stagger; }
	/** Until the next Bull: the normal wait, or longer while the wreck is held. */
	float RemainingResetSec() const;
	/** A Seeker with a full bag still has a claim on this wreck, so it stays longer than usual. */
	bool IsWreckHeld() const;

	// ---- Locked cast geometry, telegraphs, and safe-side API (for Visuals & HUD) ----

	const FBellowBullCastRep& CastGeometry() const { return Cast; }
	EBellowBullTelegraph ActiveTelegraph() const;
	bool HasActiveTelegraph() const { return ActiveTelegraph() != EBellowBullTelegraph::None; }

	FVector CastOrigin() const { return FVector(Cast.Origin); }
	FVector CastDir() const { return FVector(Cast.Dir); }
	FVector CastTarget() const { return FVector(Cast.Target); }
	float CastLength() const { return Cast.Length; }
	float CastRadius() const { return Cast.Radius; }
	float CastArcFromDeg() const { return Cast.ArcFromDeg; }
	float CastArcToDeg() const { return Cast.ArcToDeg; }
	float CastJetHalfWidthDeg() const { return Cast.JetHalfWidthDeg; }
	int32 CastRequiredSoakers() const { return static_cast<int32>(Cast.RequiredSoakers); }
	double CastImpactServerTime() const { return Cast.ImpactServerTime; }
	float CastTimeRemainingSec() const;
	float CastProgress01() const;

	EBellowBullSafeSide SafeSide() const;
	bool IsSweepAvailable() const { return !AreBothValvesBroken(); }
	float SweepFromDeg() const { return BellowBullRules::ComputeSweepArc(RepBrokenMask).FromDeg; }
	float SweepToDeg() const { return BellowBullRules::ComputeSweepArc(RepBrokenMask).ToDeg; }
	bool IsVentJetActive() const;
	float CurrentSweepYawDeg() const;
	void CurrentSweepDamageArcDeg(float& OutMinDeg, float& OutMaxDeg) const;

	FVector ArenaCenterLocation() const { return ArenaCenter; }
	FVector BossHomeLocation() const { return HomeLocation; }
	float ArenaRadius() const { return BellowBullRules::ArenaRadiusCm; }
	float PursuitRadius() const { return BellowBullRules::PursuitRadiusCm; }

	// ---- Status & latest hit getters (parity with AReachMachine) ----

	bool IsExposed() const { return !IsDead() && ExposedUntil > GetSyncedTimeSeconds(); }
	float RemainingExposedSec() const;
	bool IsBrittle() const { return !IsDead() && Elements.IsBrittle(GetSyncedTimeSeconds()); }
	bool IsShocked() const { return !IsDead() && Elements.IsShocked(GetSyncedTimeSeconds()); }
	bool IsBurning() const { return !IsDead() && Elements.IsBurning(GetSyncedTimeSeconds()); }

	const FBellowBullHitRep& LastHitInfo() const { return LastHit; }
	uint32 LastHitSerial() const { return LastHit.Serial; }
	int32 LastHitDamage() const { return LastHit.Damage; }
	int32 LastHitPart() const { return static_cast<int32>(LastHit.PartIndex); }
	bool WasLastHitWeak() const { return LastHit.IsWeak(); }
	bool DidLastHitBreakPart() const { return LastHit.DidBreakPart(); }
	FVector LastHitLocation() const { return FVector(LastHit.HitLocation); }
	FVector LastHitDir() const { return FVector(LastHit.HitDir); }
	float LastHitAge() const;

private:
	/** Externally implemented rig/collider sync; called at BeginPlay and after each Tick on server & client. */
	void UpdateRig(float Dt);

	// ---- Replication callbacks ----
	UFUNCTION()
	void OnRep_Hp(int32 OldHp);

	UFUNCTION()
	void OnRep_BrokenMask(uint8 OldBrokenMask);

	UFUNCTION()
	void OnRep_Phase(EBellowBullPhase OldPhase);

	// ---- Authority encounter simulation ----
	void ServerTickAI(float Dt);
	void EnterPhase(EBellowBullPhase NewPhase, float DurationSeconds, bool bFromReset = false);
	void InitializePools(int32 PlayerCount);
	void RefreshEncounterScaling(bool bAllowResetPools);
	void RefreshCachedPlayers();

	struct FYardSnapshot
	{
		TArray<ACalyxCharacter*, TInlineAllocator<20>> ActiveFighters;
		int32 ActiveInYard = 0;
		int32 CombatEligibleOutsideAlcove = 0;
		int32 DefeatedInYard = 0;
		int32 AwayOrHeldInYard = 0;
	};
	void GatherYardSnapshot(FYardSnapshot& OutSnapshot) const;
	bool IsActiveYardPlayer(const ACalyxCharacter* Player, bool bAllowInvulnerable = false) const;
	ACalyxCharacter* FindProximityAggroTarget(const FYardSnapshot& Snapshot) const;
	ACalyxCharacter* SelectCombatTarget(const FYardSnapshot& Snapshot) const;
	ACalyxCharacter* SelectPressureTarget(const FYardSnapshot& Snapshot) const;

	// ---- Cast locking & damage delivery ----
	void StartSweepCast(const FVector& FacingDir2D);
	void StartRushCast(const FVector& FacingDir2D, float RushLengthCm);
	void StartSmashCast(const FVector& FacingDir2D);
	void StartPressureCast(const ACalyxCharacter* AnchorPlayer, int32 ActiveYardCount);
	void ClearCastGeometry();

	void DeliverAttackDamage(ACalyxCharacter* Player, int32 AttackDamage, const FVector& SourceOrigin, int32 AttackIndex);
	void DeliverVentTickDamage(float PrevVent01, float CurrVent01, double Now);
	void DeliverRushSweepDamage(float PrevTravelCm, float CurrTravelCm);
	void DeliverSmashDamage();
	void DeliverPressureCollapseDamage();

	// ---- Flat foundry yard locomotion ----
	void TurnToward(const FVector& TargetLoc, float TurnRateDegPerSec, float Dt);
	void TurnTowardYaw(float DesiredYawDeg, float TurnRateDegPerSec, float Dt);
	bool StepToward2D(const FVector& Goal, float SpeedCmPerSec, float Dt, float StopDistanceCm);
	int32 ResolveTearPartIndex(const ACalyxCharacter* By, int32 ExplicitPartIndex) const;

	// ---- Utilities ----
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
	TObjectPtr<class UBullRig> Rig;

	// ---- Compact replicated state (no player actor refs; zero per-tick net mutations) ----
	UPROPERTY(ReplicatedUsing = OnRep_Hp)
	int32 CurrentHp = 6000;

	UPROPERTY(Replicated)
	int32 CurrentMaxHp = 6000;

	UPROPERTY(Replicated)
	int32 LeftValveHp = 1320;

	UPROPERTY(Replicated)
	int32 LeftValveMaxHp = 1320;

	UPROPERTY(Replicated)
	int32 RightValveHp = 1320;

	UPROPERTY(Replicated)
	int32 RightValveMaxHp = 1320;

	UPROPERTY(ReplicatedUsing = OnRep_BrokenMask)
	uint8 RepBrokenMask = 0;

	UPROPERTY(ReplicatedUsing = OnRep_Phase)
	EBellowBullPhase CurrentPhase = EBellowBullPhase::Idle;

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
	FBellowBullCastRep Cast;

	UPROPERTY(Replicated)
	FBellowBullHitRep LastHit;

	UPROPERTY(Replicated)
	FCalyxThreatCueRep ThreatCue;

	UPROPERTY(Replicated)
	TArray<FCalyxMarkRep> ActiveMarks;

	// ---- Server-only encounter & AI state ----
	FVector ArenaCenter = FVector(BellowBullRules::ArenaCenterX, 0.0, 0.0);
	FVector HomeLocation = FVector(BellowBullRules::ArenaCenterX + BellowBullRules::HomeOffsetX, 0.0, 0.0);
	float HomeYaw = BellowBullRules::HomeYawDeg;

	BellowBullRules::FBullThreatLedger Ledger;
	FCalyxHuntCredit Participants;
	FString CurrentTargetGuestId;
	FString TauntedGuestId;
	double TauntedUntil = 0.0;
	TArray<TWeakObjectPtr<ACalyxCharacter>> MarkCasters;

	double SweepReadyAt = 0.0;
	double RushReadyAt = 0.0;
	double SmashReadyAt = 0.0;
	double PressureReadyAt = 0.0;
	double ShockStunImmuneUntil = 0.0;
	double TetherImmuneUntil = 0.0;
	UPROPERTY(Replicated) double RootedUntil = 0.0;
	UPROPERTY(Replicated) double WreckHeldUntil = 0.0; // Server clock. 0 while nobody needs more time to claim.
	BellowBullRules::EAttackChoice LastAttackChoice = BellowBullRules::EAttackChoice::None;

	bool bDidPhaseImpact = false;
	float PrevVent01 = 0.f;
	float RushTravelledCm = 0.f;
	float PerceptionCooldown = 0.f;
	float ScalingCheckCooldown = 0.f;
	float DisengageElapsed = 0.f;
	bool bWipeGraceActive = false;

	TArray<TWeakObjectPtr<ACalyxCharacter>> CachedPlayers;
	TSet<FString> CastHitGuests;
	TMap<FString, TPair<double, int32>> VentHitStateByGuest; // GuestId -> (LastHitTime, HitCount)

	// ---- Movement smoothing & kinematics ----
	FVector CurrentVelocity = FVector::ZeroVector;
	FVector NetTargetLocation = FVector::ZeroVector;
	FRotator NetTargetRotation = FRotator::ZeroRotator;
	bool bHasNetTarget = false;

	FVector PrevTickLocation = FVector::ZeroVector;
	float PrevTickYaw = BellowBullRules::HomeYawDeg;
	float SmoothedTurnRateDegPerSec = 0.f;
};
