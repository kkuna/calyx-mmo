#pragma once

#include "CoreMinimal.h"
#include "CalyxWeaponData.h"
#include "Engine/NetSerialization.h"
#include "GameFramework/Actor.h"
#include "UObject/ObjectKey.h"
#include "CalyxTrainingDummy.generated.h"

class ACalyxCharacter;
class UBoxComponent;
class UCapsuleComponent;
class USceneComponent;
class USphereComponent;
class UTrainingVisualComponent;
struct FHitResult;

/** Replicated high-level state of the shared Training Automaton. */
UENUM()
enum class ETrainingDummyState : uint8
{
	/** Disengaged and standing at rest; regenerates HP after QuietHealDelaySec. */
	Idle = 0,
	/** Engaged in combat, waiting on pulse cooldown or stagger recovery before the next windup. */
	Engaged = 1,
	/** Engaged and telegraphing its radial shockwave pulse over WindupSeconds (1.15s). */
	WindingUp = 2,
	/** Defeated (0 HP); ignores further damage until RespawnSec (4.0s) elapses and Epoch increments. */
	Down = 3,
};

/**
 * Compact replicated feedback for the latest accepted hit on the Training Automaton.
 * Replicated as a normal UPROPERTY (zero reliable multicast RPC spam under 20-player fire).
 */
USTRUCT()
struct FTrainingHitFeedback
{
	GENERATED_BODY()

	static constexpr uint8 FlagWeak      = 1 << 0;
	static constexpr uint8 FlagExposed   = 1 << 1;
	static constexpr uint8 FlagEmpowered = 1 << 2;
	static constexpr uint8 FlagDowned    = 1 << 3;

	/** Monotonic hit sequence ID (0 = no hit yet). Increments on every accepted hit. */
	UPROPERTY()
	uint32 HitId = 0;

	/** Actual post-exposed damage applied by this hit (not clamped to remaining HP). */
	UPROPERTY()
	int32 Damage = 0;

	/** Authoritative server world time when the hit landed (AGameStateBase::GetServerWorldTimeSeconds). */
	UPROPERTY()
	double ServerTime = -100.0;

	/** Action that dealt the hit (ECalAction::None for DoT ticks / generic callbacks). */
	UPROPERTY()
	ECalAction Action = ECalAction::None;

	/** Packed bitfield of FlagWeak / FlagExposed / FlagEmpowered / FlagDowned. */
	UPROPERTY()
	uint8 Flags = 0;

	/** Quantized world-space travel direction of the blow (attacker -> dummy) for local recoil. */
	UPROPERTY()
	FVector_NetQuantizeNormal HitDir = FVector::ForwardVector;

	/** Quantized world-space hit location for local floating damage numbers and VFX. */
	UPROPERTY()
	FVector_NetQuantize HitLocation = FVector::ZeroVector;

	bool IsWeak() const { return (Flags & FlagWeak) != 0; }
	bool IsExposed() const { return (Flags & FlagExposed) != 0; }
	bool IsEmpowered() const { return (Flags & FlagEmpowered) != 0; }
	bool WasDowned() const { return (Flags & FlagDowned) != 0; }
};

/** Presentation snapshot matching UTrainingVisualComponent::Present(Charge01, PulseAge, Down01, HitAge, bExposed). */
struct FTrainingPresentState
{
	float Charge01 = 0.f;
	float PulseAge = -1.f;
	float Down01 = 0.f;
	float HitAge = -1.f;
	bool bExposed = false;
};

/** Outcome flags returned by a single authoritative clock step of FTrainingDummyCore. */
struct FTrainingStepResult
{
	bool bPulseFired = false;
	bool bRespawned = false;
	bool bStateChanged = false;
	bool bHealed = false;
};

/**
 * Pure, deterministic clock-based simulation core for the Training Automaton.
 * Shared directly by ACalyxTrainingDummy (authority) and native automation tests so rules
 * stay 100% single-source-of-truth without requiring a live PIE world to verify.
 */
struct FTrainingDummyCore
{
	// Authoritative geometry & timing constants matching packages/shared/src/combat/training.ts
	// and TrainingVisualComponent.h (cm, seconds). Verified by static_assert in CalyxTrainingDummy.cpp.
	static constexpr float PulseRadiusCm = 370.f;
	static constexpr float PulseHeightCm = 240.f;
	static constexpr float PulseOriginHeightCm = 136.f;
	static constexpr float WindupSec = 1.15f;
	static constexpr float WakeSec = 1.1f;
	static constexpr double UnsetServerTime = -100.0;

	int32 Hp = 500;
	int32 MaxHp = 500;
	uint32 Epoch = 1;
	ETrainingDummyState State = ETrainingDummyState::Idle;

	double WindupStartTime = UnsetServerTime;
	double WindupEndTime = UnsetServerTime;
	double DownEndTime = UnsetServerTime;
	double ExposedEndTime = UnsetServerTime;
	double EngageEndTime = UnsetServerTime;
	double NextPulseReadyTime = UnsetServerTime;
	double QuietHealStartTime = UnsetServerTime;
	float QuietHealAccum = 0.f;

	uint32 LastPulseSerial = 0;
	double LastPulseTime = UnsetServerTime;

	FTrainingHitFeedback LastHit;

	/** Initializes MaxHp/Hp from CalyxWeapons::Target() and sets clean Idle state at Epoch 1. */
	void InitializeFromWeaponData();

	/** Immediately resets to full HP, Idle state, clears statuses/timers, and increments Epoch. */
	void Reset();

	/**
	 * Applies an authoritative hit at server clock `Now`.
	 * Caller applies per-shot crit, falloff, and empowered bonus damage before calling.
	 * Applies ExposedMultiplier if currently exposed, updates HP/Down/Engage/Windup,
	 * then applies Action status effects (ExposedSec, StaggerDelaySec, ChillDelaySec, Taunt provoke).
	 * Returns actual post-exposed damage applied, or 0 if rejected (downed or RawDamage <= 0).
	 */
	int32 ApplyHit(
		double Now,
		int32 RawDamage,
		bool bWeak,
		ECalAction Action,
		bool bEmpowered,
		const FVector& WorldHitDir,
		const FVector& WorldHitLocation);

	/** Advances clock-driven state (respawn, windup -> pulse, disengage, quiet idle heal). */
	FTrainingStepResult Step(double Now, float Dt);

	// ---- Stateless clock-evaluation helpers shared by server, clients, HUD, and tests ----
	static bool IsDownState(ETrainingDummyState InState, int32 InHp);
	static bool IsWindingUpState(ETrainingDummyState InState, int32 InHp);
	static bool IsEngagedState(ETrainingDummyState InState, int32 InHp);
	static bool IsExposedAt(ETrainingDummyState InState, int32 InHp, double InExposedEndTime, double Now);
	static float ComputeRemainingExposedSec(ETrainingDummyState InState, int32 InHp, double InExposedEndTime, double Now);
	static float ComputeRemainingWindupSec(ETrainingDummyState InState, int32 InHp, double InWindupEndTime, double Now);
	static float ComputeCharge01(ETrainingDummyState InState, int32 InHp, double InWindupEndTime, double Now);
	static float ComputeRemainingRespawnSec(ETrainingDummyState InState, int32 InHp, double InDownEndTime, double Now);
	static float ComputeDown01(ETrainingDummyState InState, int32 InHp, double InDownEndTime, double Now);
	static float ComputeEventAge(uint32 Serial, double EventServerTime, double Now);
	static bool IsQuietHealingAt(ETrainingDummyState InState, int32 InHp, int32 InMaxHp, double InQuietHealStartTime, double Now);

	/** Deterministic cylinder check (horizontal <= 370 cm, |PlayerFeetZ - DummyGroundZ| <= 240 cm). */
	static bool IsPointInPulseCylinder(const FVector& DummyGroundLoc, const FVector& PlayerFeetLoc);

	/** Pure eligibility predicate for whether a hunter takes radial pulse damage. */
	static bool CanHunterReceivePulse(
		bool bValid,
		bool bAway,
		bool bCanAct,
		bool bInvulnerable,
		bool bEvading,
		bool bClearLos,
		const FVector& DummyGroundLoc,
		const FVector& PlayerFeetLoc);

private:
	void StartWindup(double Now);
	void ApplyStagger(double Now, float DelaySec);
	void ApplyChill(double Now, float DelaySec);
};

DECLARE_MULTICAST_DELEGATE_FiveParams(
	FOnTrainingDummyPresent,
	float /* Charge01 */,
	float /* PulseAge */,
	float /* Down01 */,
	float /* HitAge */,
	bool  /* bExposed */);

/**
 * Shared server-authoritative Training Automaton (ground pivot at Z=0, +X forward).
 *
 * Implements the browser Training Automaton rules from simulation.ts / training.ts / CalyxWeaponData:
 * - Body pad + straw boss colliders and crown weakpoint sphere collider on ECC_Visibility for server sweeps/arrows.
 * - Waist-height post capsule blocking ECC_Pawn only (keeps shots and camera unobstructed).
 * - Clock-based replicated state (zero per-frame net chatter, zero reliable multicast RPCs).
 * - Deterministic telegraphed radial pulse (370 cm radius, 240 cm height, 1.15 s windup, 25 dmg) on eligible hunters,
 *   respecting CanAct(), IsEvadingDamage(), server invulnerability, away status, and clear ECC_Visibility LOS.
 * - Nonlethal training damage routed to ACalyxCharacter::Hunt->ServerApplyDamage(Damage, SourceLocation, this, 0).
 * - Exposed multiplier, Slam/Tear stagger, Frost chill, Taunt provoke, quiet disengage heal, and 4.0 s respawn with Epoch().
 * - Drives UTrainingVisualComponent::Present / AimHit on rendered clients (never on dedicated servers).
 */
UCLASS()
class ACalyxTrainingDummy : public AActor
{
	GENERATED_BODY()

public:
	ACalyxTrainingDummy();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float Dt) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---- Critical combat integration API ----

	/** Returns true iff Hit struck the crown weakpoint collider (ECC_Visibility). */
	bool IsWeakHit(const FHitResult& Hit) const;

	/** Returns true while defeated (0 HP) and awaiting respawn recovery. */
	bool IsDown() const { return FTrainingDummyCore::IsDownState(State, Hp); }

	/**
	 * Authoritative damage entry point (authority-only).
	 *
	 * Contract:
	 * - Caller computes RawDamage including per-shot weakpoint crit, distance falloff, and empowered bonus damage.
	 * - Returns 0 on rejection (!HasAuthority(), IsDown(), IsActorBeingDestroyed(), RawDamage <= 0).
	 * - Applies CalyxWeapons::Target().ExposedMultiplier (1.3x) to RawDamage if currently exposed, then reduces HP.
	 * - If still alive after damage, applies Action status effects from CalyxWeapons::Get(Action):
	 *   - ECalAction::None: damage only (for burn ticks and pre-blast Tear arrow impact if blast applies status).
	 *   - ECalAction::Taunt: provokes radial pulse windup immediately if not already winding up.
	 *   - ECalAction::Slam: applies Exposed (5.0s) and Stagger (2.2s pulse delay / windup cancel).
	 *   - ECalAction::Frost: applies Exposed (6.0s) and Chill (+0.25s windup delay, capped at 1.15s).
	 *   - ECalAction::Tear: applies Exposed (4.0s) and Stagger (1.8s pulse delay / windup cancel).
	 * - bEmpowered is stored in hit feedback for HUD/visual recoil intensity and telemetry (does not re-add bonus damage).
	 * - Returns actual post-exposed damage applied.
	 */
	int32 ServerHit(ACalyxCharacter* By, int32 RawDamage, bool bWeak, ECalAction Action, bool bEmpowered);

	/**
	 * Encounter revision counter (starts at 1; increments on every respawn or ServerReset()).
	 * Capture before scheduling delayed burn or Tearblast callbacks and abort if Epoch() changed.
	 */
	uint32 Epoch() const { return EncounterEpoch; }
	uint32 BurnSerial = 0;

	/** Authority-only immediate reset to full HP, Idle state, incremented Epoch(), and cleared statuses. */
	void ServerReset();

	// ---- HUD & status accessors (safe on server and all replicated clients) ----

	/** Current authoritative/replicated HP [0..MaxHp]. */
	int32 GetHp() const { return Hp; }

	/** Maximum HP (CalyxWeapons::Target().MaxHp, 500). */
	int32 GetMaxHp() const { return MaxHp; }

	/** Normalized health fraction [0..1]. */
	float GetHpRatio() const { return MaxHp > 0 ? FMath::Clamp(static_cast<float>(Hp) / static_cast<float>(MaxHp), 0.f, 1.f) : 0.f; }

	/** Current replicated state machine phase (Idle / Engaged / WindingUp / Down). */
	ETrainingDummyState GetState() const { return State; }

	/** Human-readable state name for HUD/telemetry. */
	static const TCHAR* StateName(ETrainingDummyState InState);

	/** Compact latest hit feedback struct (replicated without reliable RPCs). */
	const FTrainingHitFeedback& GetLastHit() const { return LastHit; }

	/** Monotonic hit ID of the latest accepted hit (0 if never hit). */
	uint32 GetLastHitId() const { return LastHit.HitId; }

	/** Actual post-exposed damage of the latest accepted hit. */
	int32 GetLastHitDamage() const { return LastHit.Damage; }

	/** Local world time (UWorld::GetTimeSeconds) corresponding to the latest hit (-100 if never hit). */
	float GetLastHitTime() const { return LastHitLocalTime; }

	/** Authoritative server time of the latest hit (-100 if never hit). */
	double GetLastHitServerTime() const { return LastHit.ServerTime; }

	/** True if the latest accepted hit struck the crown weakpoint. */
	bool WasLastHitWeak() const { return LastHit.IsWeak(); }

	/** True if the latest accepted hit was amplified by Exposed status. */
	bool WasLastHitExposed() const { return LastHit.IsExposed(); }

	/** True if the latest accepted hit was empowered (e.g. charge-powered Arc Slam). */
	bool WasLastHitEmpowered() const { return LastHit.IsEmpowered(); }

	/** Action that dealt the latest accepted hit. */
	ECalAction GetLastHitAction() const { return LastHit.Action; }

	/** World-space location of the latest accepted hit (for floating damage numbers). */
	FVector GetLastHitLocation() const { return FVector(LastHit.HitLocation); }

	/** World-space travel direction of the latest accepted hit. */
	FVector GetLastHitDir() const { return FVector(LastHit.HitDir); }

	/** Seconds elapsed since the latest hit, or negative (< 0) if no hit has occurred. */
	float HitAge() const;

	/** Horizontal radius (cm) of the radial hazard pulse (370 cm). */
	float GetPulseRadiusCm() const { return FTrainingDummyCore::PulseRadiusCm; }

	/** Max vertical height delta (cm) of the radial hazard pulse (240 cm). */
	float GetPulseHeightCm() const { return FTrainingDummyCore::PulseHeightCm; }

	/** Raw damage dealt by the radial hazard pulse (CalyxWeapons::Target().PulseDamage, 25). */
	int32 GetPulseDamage() const { return CalyxWeapons::Target().PulseDamage; }

	/** True while actively telegraphing a radial pulse. */
	bool IsWindingUp() const { return FTrainingDummyCore::IsWindingUpState(State, Hp); }

	/** True while engaged in combat (Engaged or WindingUp). */
	bool IsEngaged() const { return FTrainingDummyCore::IsEngagedState(State, Hp); }

	/** Normalized windup progress [0..1]; 0 outside WindingUp. */
	float Charge01() const;

	/** Alias of Charge01() matching AScrapHound::Windup01(). */
	float Windup01() const { return Charge01(); }

	/** Remaining seconds until radial pulse fires; 0 outside WindingUp. */
	float RemainingWindupSec() const;

	/** Seconds elapsed since the last radial pulse fired, or negative (< 0) if none yet. */
	float PulseAge() const;

	/** Monotonic counter of radial pulses fired (0 before first pulse). */
	uint32 GetLastPulseSerial() const { return LastPulseSerial; }

	/** True while Exposed (+30% damage taken; crown open). */
	bool IsExposed() const;

	/** Remaining seconds of Exposed status; 0 if not exposed. */
	float RemainingExposedSec() const;

	/** Remaining seconds until respawn recovery completes; 0 when alive. */
	float RemainingRespawnSec() const;

	/** Down/wake factor for visuals: 0 alive, 1 downed, ramping 1 -> 0 over final WakeSeconds (1.1s). */
	float Down01() const;

	/** True while idle, wounded, and passively regenerating HP after QuietHealDelaySec. */
	bool IsQuietHealing() const;

	/** World-space center of the straw chest target (local 0, 0, 116). */
	FVector GetBodyWorldLocation() const;

	/** World-space center of the crown weakpoint sphere (local 0, 0, 193). */
	FVector GetCrownWorldLocation() const;

	/** Computes the complete presentation tuple for UTrainingVisualComponent::Present or external HUD/VFX. */
	FTrainingPresentState GetPresentState() const;

	/** Optional client presentation event broadcast on rendered ticks if listeners bind to it. */
	FOnTrainingDummyPresent OnPresent;

	/** Direct read-only access to the default visual subobject (present on rendered clients). */
	UTrainingVisualComponent* GetVisualComponent() const { return Visual; }

	// ---- Server-side shared participation credit ----

	/** Number of distinct hunters credited in the current engagement/life (authority-only). */
	int32 GetParticipantCount() const { return Participants.Num(); }

	/** True if Player contributed an accepted hit in the current engagement/life (authority-only). */
	bool HasParticipant(const ACalyxCharacter* Player) const;

	// ---- Read-only collider accessors (for diagnostics & automation tests) ----
	const UCapsuleComponent* GetPostCollider() const { return PostCollider; }
	const UBoxComponent* GetBodyPadCollider() const { return BodyPadCollider; }
	const UBoxComponent* GetBodyBossCollider() const { return BodyBossCollider; }
	const USphereComponent* GetCrownCollider() const { return CrownCollider; }

private:
	// ---- Replication callbacks ----
	UFUNCTION()
	void OnRep_Hp(int32 OldHp);

	UFUNCTION()
	void OnRep_Epoch();

	UFUNCTION()
	void OnRep_State(ETrainingDummyState OldState);

	UFUNCTION()
	void OnRep_LastHit();

	UFUNCTION()
	void OnRep_LastPulse();

	// ---- Internal helpers ----
	void SyncReplicatedFromCore();
	void UpdateCollisionForState();
	void ReleasePulse(double Now);
	void NotifyLocalHitFeedback();
	void NotifyLocalPulseFeedback();
	double GetSyncedTimeSeconds() const;
	static FString PlayerTag(const ACalyxCharacter* Player);

	// ---- Components ----
	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	/** Waist-height upright post blocking walking players (ECC_Pawn) while keeping shots/camera clear. */
	UPROPERTY()
	TObjectPtr<UCapsuleComponent> PostCollider;

	/** Backing vertical torso pad (ECC_Visibility query collider). */
	UPROPERTY()
	TObjectPtr<UBoxComponent> BodyPadCollider;

	/** Front straw boss target (ECC_Visibility query collider). */
	UPROPERTY()
	TObjectPtr<UBoxComponent> BodyBossCollider;

	/** Crown weakpoint sphere (ECC_Visibility query collider). */
	UPROPERTY()
	TObjectPtr<USphereComponent> CrownCollider;

	/** Cosmetic procedural automaton rig & ground telegraph (client-only presentation). */
	UPROPERTY()
	TObjectPtr<UTrainingVisualComponent> Visual;

	// ---- Replicated clock-based state (changes only on discrete events; zero per-tick net traffic) ----
	UPROPERTY(ReplicatedUsing = OnRep_Hp)
	int32 Hp = 500;

	UPROPERTY(Replicated)
	int32 MaxHp = 500;

	UPROPERTY(ReplicatedUsing = OnRep_Epoch)
	uint32 EncounterEpoch = 1;

	UPROPERTY(ReplicatedUsing = OnRep_State)
	ETrainingDummyState State = ETrainingDummyState::Idle;

	UPROPERTY(Replicated)
	double WindupStartServerTime = FTrainingDummyCore::UnsetServerTime;

	UPROPERTY(Replicated)
	double WindupEndServerTime = FTrainingDummyCore::UnsetServerTime;

	UPROPERTY(Replicated)
	double DownEndServerTime = FTrainingDummyCore::UnsetServerTime;

	UPROPERTY(Replicated)
	double ExposedEndServerTime = FTrainingDummyCore::UnsetServerTime;

	UPROPERTY(Replicated)
	double QuietHealStartServerTime = FTrainingDummyCore::UnsetServerTime;

	UPROPERTY(ReplicatedUsing = OnRep_LastPulse)
	uint32 LastPulseSerial = 0;

	UPROPERTY(Replicated)
	double LastPulseServerTime = FTrainingDummyCore::UnsetServerTime;

	UPROPERTY(ReplicatedUsing = OnRep_LastHit)
	FTrainingHitFeedback LastHit;

	// ---- Authority-only simulation state ----
	FTrainingDummyCore Core;
	TSet<FObjectKey> Participants;

	// ---- Local presentation / HUD tracking (never replicated) ----
	uint32 LastObservedHitId = 0;
	float LastHitLocalTime = -100.f;
	uint32 LastObservedPulseSerial = 0;
	float LastPulseLocalTime = -100.f;
};
