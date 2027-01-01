#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/NetSerialization.h"
#include "TimerManager.h"
#include "HuntPlayerComponent.generated.h"

class AActor;
class ACalyxCharacter;
class AReachMachine;
class AScrapHound;
class FCalyxHuntCredit;

// The owner receives just its own unclaimed wrecks. The machine's full participant
// list stays on the server, including for guests who briefly lose their connection.
USTRUCT()
struct FCalWreckRight
{
	GENERATED_BODY()
	UPROPERTY() TObjectPtr<AActor> Wreck = nullptr;
	UPROPERTY() uint32 Life = 0;
};

/**
 * Per-player hunt state attached to ACalyxCharacter via CreateDefaultSubobject.
 * Tracks authoritative player HP, defeat/respawn with temporary invulnerability,
 * and per-player Scrap-Hound mantle ownership + cosmetic equip state.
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
	 * Claim the nearest eligible wreck, or toggle an already owned mantle.
	 */
	UFUNCTION(Server, Reliable)
	void ServerInteract();

	/** Issued on death, revoked on claim or reset. The server always rechecks the actual machine. */
	static void NotifyWreck(AActor& Wreck, uint32 Life, const FCalyxHuntCredit& Credit);
	void ServerRefreshRights();
	bool ServerGrant(AActor& Wreck, FCalyxHuntCredit& Credit, const FString& Kind, uint8 Parts, bool bMantle);
	bool CanSalvage(const AScrapHound* Wreck) const;
	bool CanSalvage(const AReachMachine* Wreck) const;
	UPROPERTY(ReplicatedUsing = OnRep_Salvage) int32 Salvage = 0;
	int32 LastSalvageGain = 0;
	float LastSalvageTime = -100.f;

	/** Authoritative incoming damage entry point. */
	void ServerApplyDamage(int32 Damage, const FVector& SourceLocation, AActor* InstigatorActor = nullptr, int32 AttackIndex = 0);

	/** Authoritative safe reset/respawn restoring full HP and granting temporary invulnerability. */
	void ServerRespawn();

	bool IsDefeated() const { return Hp <= 0; }
	bool IsInvulnerable() const { return bInvulnerable; }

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

	// ---- UI hit feedback (populated via reliable multicast; zero per-tick traffic) ----
	int32 LastDamage = 0;
	float LastHitTime = -100.f;
	/** World-space 2D unit direction from the player toward the damage source for directional HUD cues. */
	FVector LastDamageDir = FVector::ForwardVector;

private:
	UPROPERTY(Replicated) TArray<FCalWreckRight> Rights;
	void SetRight(AActor* Wreck, uint32 Life, bool bEarned);
	bool InClaimRange(const AActor* Wreck, uint32 Life, float Radius) const;
	UFUNCTION() void OnRep_Salvage(int32 Previous);

	UFUNCTION()
	void OnRep_Hp(int32 OldHp);

	UFUNCTION()
	void OnRep_Mantle();

	UFUNCTION(NetMulticast, Reliable)
	void MulticastDamaged(int32 AppliedDamage, FVector_NetQuantizeNormal DirToSource);

	void ApplyMantleVisual();
	void ClearInvulnerability();
	void RecoverVitality();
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
};
