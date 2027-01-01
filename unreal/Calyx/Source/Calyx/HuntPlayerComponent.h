#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/NetSerialization.h"
#include "TimerManager.h"
#include "CalyxMachineLevels.h"
#include "CalyxPassage.h"
#include "CalyxRescue.h"
#include "HuntPlayerComponent.generated.h"

class AActor;
class ABellowBull;
class ACalyxCharacter;
class AReachMachine;
class AScrapHound;
class FCalyxHuntCredit;

// Server snapshot. A fuel cartridge can be broken without yielding a salvageable part.
struct FCalHuntDrop
{
	FString Kind;
	uint8 Parts = 0;
	uint8 Broken = 0;
	uint32 Epoch = 0;
	bool bMantle = false;
	int32 Level = 0; // The machine's, and so the item level of whatever it drops
};

// The owner receives just its own unclaimed wrecks. The machine's full participant
// list stays on the server, including for guests who briefly lose their connection.
USTRUCT()
struct FCalWreckRight
{
	GENERATED_BODY()
	UPROPERTY() TObjectPtr<AActor> Wreck = nullptr;
	UPROPERTY() uint32 Life = 0;
};

// Replicated Foundry downed/revive state driven by synced server clock timestamps.
// Mutated only on state transitions (zero per-tick replication traffic).
USTRUCT()
struct FCalRescueState
{
	GENERATED_BODY()

	UPROPERTY()
	bool bDowned = false;

	UPROPERTY()
	double DownStartTime = -1000.0;

	UPROPERTY()
	double DownEndTime = -1000.0;

	/** Standing player currently channeling a revive on this downed player. */
	UPROPERTY()
	TObjectPtr<ACalyxCharacter> Rescuer = nullptr;

	/** Downed player this standing player is currently channeling a revive on. */
	UPROPERTY()
	TObjectPtr<ACalyxCharacter> RescueTarget = nullptr;

	/** Synced server timestamps for the active revive channel (mirrored on rescuer and downed). */
	UPROPERTY()
	double ReviveStartTime = -1000.0;

	UPROPERTY()
	double ReviveEndTime = -1000.0;

	bool operator==(const FCalRescueState& Other) const
	{
		return bDowned == Other.bDowned
			&& DownStartTime == Other.DownStartTime
			&& DownEndTime == Other.DownEndTime
			&& Rescuer == Other.Rescuer
			&& RescueTarget == Other.RescueTarget
			&& ReviveStartTime == Other.ReviveStartTime
			&& ReviveEndTime == Other.ReviveEndTime;
	}

	bool operator!=(const FCalRescueState& Other) const { return !(*this == Other); }
};

// Owner-only synced server timestamps for Emerald Reach <-> Redrock Foundry passage gating.
// Mutated only on passage completion or Foundry combat engagement (zero per-tick traffic).
USTRUCT()
struct FCalPassageState
{
	GENERATED_BODY()

	UPROPERTY()
	double LastPassageTime = -1000.0;

	UPROPERTY()
	double FoundryEngagedUntil = -1000.0;

	bool operator==(const FCalPassageState& Other) const
	{
		return LastPassageTime == Other.LastPassageTime
			&& FoundryEngagedUntil == Other.FoundryEngagedUntil;
	}

	bool operator!=(const FCalPassageState& Other) const { return !(*this == Other); }
};

/**
 * Per-player hunt state attached to ACalyxCharacter via CreateDefaultSubobject.
 * Tracks authoritative player HP, defeat/respawn with temporary invulnerability,
 * Foundry downed/revive windows, and per-player Scrap-Hound mantle ownership + cosmetic equip state.
 */
UCLASS()
class UHuntPlayerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHuntPlayerComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/**
	 * Priority order on F press:
	 * 1. Cancel active rescue / begin reviving nearby downed Foundry ally
	 * 2. Ride public passage between Emerald Reach relay terrace and Redrock Foundry safe alcove
	 * 3. Claim nearest eligible wreck salvage
	 * 4. Toggle already owned mantle
	 */
	UFUNCTION(Server, Reliable)
	void ServerInteract();

	/** Issued on death, revoked on claim or reset. The server always rechecks the actual machine. */
	static void NotifyWreck(AActor& Wreck, uint32 Life, const FCalyxHuntCredit& Credit);
	void ServerRefreshRights();
	// True when the world accepted the request. Saved characters receive the result after commit.
	bool ServerGrant(AActor& Wreck, FCalyxHuntCredit& Credit, FCalHuntDrop Drop);
	bool CanSalvage(const AScrapHound* Wreck) const;
	bool CanSalvage(const AReachMachine* Wreck) const;
	bool CanSalvage(const ABellowBull* Wreck) const;
	// The journal and wreck beam need to see personal salvage beyond interaction range.
	bool HasUnclaimedSalvage(const AScrapHound* Wreck) const;
	bool HasUnclaimedSalvage(const AReachMachine* Wreck) const;
	bool HasUnclaimedSalvage(const ABellowBull* Wreck) const;
	UPROPERTY(ReplicatedUsing = OnRep_Salvage) int32 Salvage = 0;
	int32 LastSalvageGain = 0;
	float LastSalvageTime = -100.f;

	/** Authoritative incoming damage entry point. */
	void ServerApplyDamage(int32 Damage, const FVector& SourceLocation, AActor* InstigatorActor = nullptr, int32 AttackIndex = 0);

	/** Authoritative safe reset/respawn restoring full HP and granting temporary invulnerability. */
	void ServerRespawn();

	/** Authoritative cancel for an active rescue channel (safe to call on either rescuer or downed player). */
	void ServerCancelRescue(const TCHAR* Reason = TEXT("cancel"));

	/** True whenever HP <= 0 (both Emerald Reach defeat and Foundry downed, so enemies stop targeting). */
	bool IsDefeated() const { return Hp <= 0; }
	bool IsInvulnerable() const { return bInvulnerable; }

	// ---- Replicated Foundry downed / revive queries (safe on server, owner, and remote clients) ----

	bool IsDowned() const { return Hp <= 0 && Rescue.bDowned; }
	bool IsBeingRevived() const;
	bool IsRescuing() const;

	float DownSecondsLeft() const;
	float DownDurationSeconds() const;
	float DownProgress01() const;

	/** Active revive channel progress in [0..1] for either the downed player or the rescuer; 0 when inactive. */
	float Revive01() const;
	float ReviveSecondsLeft() const;

	ACalyxCharacter* GetRescuer() const;
	ACalyxCharacter* GetRescueTarget() const;

	double DownStartTime() const { return IsDowned() ? Rescue.DownStartTime : CalyxRescue::InactiveTime; }
	double DownEndTime() const { return IsDowned() ? Rescue.DownEndTime : CalyxRescue::InactiveTime; }
	double ReviveStartTime() const;
	double ReviveEndTime() const;

	bool IsInFoundry() const;
	bool CanInteractRevive() const;
	ACalyxCharacter* FindRevivePromptTarget() const;
	double GetClockTime() const;

	// ---- Replicated Emerald Reach <-> Redrock Foundry passage queries (HUD + tests + authority) ----

	/** True when standing on the Emerald Reach relay terrace and eligible to ride to Redrock Foundry. */
	bool CanEnterFoundry() const;
	/** True when retreated to the Foundry safe alcove (-2700, 0), not engaged, and eligible to return. */
	bool CanLeaveFoundry() const;

	/** Optional authority hook for Foundry encounters to extend combat engagement lock before alcove exit. */
	void ServerMarkFoundryEngaged(float DurationSec = CalyxPassage::FoundryCombatQuietSec);

	static bool IsInFoundryLocation(const FVector& Location) { return CalyxRescue::IsInFoundry(Location); }

	static constexpr int32 MaxHp = 100;
	static constexpr float RespawnDelaySeconds = 1.5f;
	static constexpr float RespawnInvulnSeconds = 3.0f;

	// ---- Replicated per-player hunt state ----
	UPROPERTY(ReplicatedUsing = OnRep_Hp)
	int32 Hp = MaxHp;

	UPROPERTY(ReplicatedUsing = OnRep_Mantle)
	bool bHasMantle = false;

	UPROPERTY(ReplicatedUsing = OnRep_Mantle)
	bool bEquipped = false;

	UPROPERTY(Replicated)
	bool bInvulnerable = false;

	UPROPERTY(ReplicatedUsing = OnRep_Rescue)
	FCalRescueState Rescue;

	UPROPERTY(Replicated)
	FCalPassageState Passage;

	/** The server's level-gap rule, for the plate and the word "Glancing". Sent once, and again only when CalyxMachines::ServerOverrideGap changes it. */
	UPROPERTY(ReplicatedUsing = OnRep_GapRule)
	FCalGapRule GapRule;

	// ---- UI hit feedback (populated via reliable multicast; zero per-tick traffic) ----
	int32 LastDamage = 0;
	float LastHitTime = -100.f;
	/** World-space 2D unit direction from the player toward the damage source for directional HUD cues. */
	FVector LastDamageDir = FVector::ForwardVector;

private:
	UPROPERTY(Replicated) TArray<FCalWreckRight> Rights;
	void SetRight(AActor* Wreck, uint32 Life, bool bEarned);
	bool HasSalvageRight(const AActor* Wreck, uint32 Life) const;
	bool InClaimRange(const AActor* Wreck, uint32 Life, float Radius) const;
	UFUNCTION() void OnRep_Salvage(int32 Previous);
	void PublishSalvage(ACalyxCharacter* Player, const FCalHuntDrop& Drop, int32 Total);

	UFUNCTION()
	void OnRep_Hp(int32 OldHp);

	UFUNCTION()
	void OnRep_Mantle();

	UFUNCTION()
	void OnRep_Rescue();

	UFUNCTION()
	void OnRep_GapRule();

	UFUNCTION(NetMulticast, Reliable)
	void MulticastDamaged(int32 AppliedDamage, FVector_NetQuantizeNormal DirToSource);

	UFUNCTION(Client, Reliable)
	void ClientPassageArrived(bool bToFoundry, FRotator ViewRotation);

	void ApplyMantleVisual();
	void ClearInvulnerability();
	void RecoverVitality();

	// ---- Foundry downed / revive authority helpers ----
	void ServerEnterDowned();
	void ServerTickRescue();
	bool ServerTryStartRevive(ACalyxCharacter* Target);
	void ServerCompleteRevive();
	void ServerNotifyFoundryWipeCheck(const ACalyxCharacter* ExcludingActor = nullptr) const;
	void ServerApplyWipeAccelerationIfNeeded(double Now, bool bHasViableAlly);
	bool HasViableFoundryAlly(const ACalyxCharacter* ExcludingActor = nullptr) const;
	ACalyxCharacter* FindNearestEligibleReviveTarget(bool bRequireServerController) const;
	FCalRescuerEligibility BuildReviveEligibility(
		const ACalyxCharacter* RescuerChar,
		const ACalyxCharacter* TargetChar,
		bool bRequireServerController) const;
	bool HasReviveLineOfSight(const ACalyxCharacter* RescuerChar, const ACalyxCharacter* TargetChar) const;
	FVector ChooseFoundrySafeSpawnLocation(FRotator& OutRotation) const;
	FVector ChooseReachReturnLocation(FRotator& OutRotation) const;
	FCalPassageCheck BuildPassageCheck(bool bRequireServerController) const;
	bool ServerRidePassage(bool bToFoundry);
	static bool IsPlayerPresent(const ACalyxCharacter* Player, bool bRequireServerController);
	static bool IsPlayerInCombat(const ACalyxCharacter* Player);

	FTimerHandle RecoveryTimer;
	bool bTrainingRecovery = false;
	bool HasOwnerAuthority() const;
	FVector ChooseSafeRespawnLocation(FRotator& OutRotation) const;
	static FString PlayerTag(const ACalyxCharacter* Player);

	FVector SafeSpawnLocation = FVector(-900.f, -150.f, 95.f);
	FRotator SafeSpawnRotation = FRotator(0.f, 8.f, 0.f);
	bool bCapturedSpawn = false;
	bool bHasAppliedVisual = false;
	bool bLastAppliedEquipped = false;

	FTimerHandle RespawnTimer;
	FTimerHandle InvulnTimer;
	FTimerHandle RescueTimer;

	// Server-only snapshots taken when a rescuer starts channeling on this downed player
	// so fast dodge/attack/swap actions cannot slip between 10 Hz server ticks.
	uint8 RescuerStartDodgeSerial = 0;
	uint8 RescuerStartAttackSerial = 0;
	uint8 RescuerStartWeapon = 0;
};
