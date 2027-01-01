#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "TimerManager.h"
#include "CalyxWeaponKind.h"
#include "CalyxGear.h"
#include "CalyxProfileComponent.generated.h"

class ACalyxCharacter;
class AController;
class APawn;
struct FCalSaveResult;
class FCalyxProfileStore;
class UCalyxProfileWorldSubsystem;

UENUM()
enum class ECalProfileStep : uint8 { Guest, Choose, Loading, Create, Ready, Playing, Failed };

// Lives on the persistent pawn, so reconnecting the controller cannot replace the profile.
// The owner alone receives the inventory. Others see only the committed outfit (including the public weapon pair).
UCLASS()
class UCalyxProfileComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UCalyxProfileComponent();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Props) const override;

	ECalProfileStep Step() const { return Phase; }
	bool Enabled() const { return Phase != ECalProfileStep::Guest; }
	bool Playing() const { return Phase == ECalProfileStep::Playing; }
	bool AllowsPlay() const { return !Enabled() || Playing(); }
	bool Busy() const { return bPending || Phase == ECalProfileStep::Loading; }
	bool HasPendingWeaponChange() const { return bPendingWeaponChange; }
	int32 LocalSlot() const { return Slot; }
	const FCalProgress& Progress() const { return State; }
	const FCalOutfit& Worn() const { return Outfit; }
	// Local wardrobe presentation only. Combat, HUD and saves always read Worn().
	const FCalOutfit* PreviewForDisplay() const { return bPreview ? &PreviewOutfit : nullptr; }
	const FString& Notice() const { return Feedback; }
	bool AtCamp() const;
	FCalGearStats Stats(ECalyxWeapon Weapon) const;
	FCalGearStats Stats(bool bBow) const;
	bool AllowsSkill(ECalyxWeapon Weapon, int32 SkillIndex) const;
	bool AllowsSkill(bool bBow, int32 SkillIndex) const;
	void Preview(const FCalOutfit& Draft);
	void EndPreview();
	bool ServerAward(const FString& Key, const FString& Kind, uint8 Parts, TFunction<void(bool)> Finished,
		TOptional<ECalyxWeapon> EarnedWith = {});
	void ServerCheckpoint();
	void ServerClose();
#if WITH_EDITOR
	// Server-only, editor-only isolated test helper (never an RPC, never compiled in non-editor/shipping builds).
	// Requires -CalyxProfileTest=<id> so real player saves can never be modified.
	bool ServerSetMasteryForTest(ECalyxWeapon Weapon, int32 WeaponXP, TFunction<void(bool)> Finished = {});
#endif

	UFUNCTION(Server, Reliable) void ServerOpen(int32 Number);
	UFUNCTION(Server, Reliable) void ServerCreate(const FString& Name, FCalLook Look);
	UFUNCTION(Server, Reliable) void ServerEnter();
	UFUNCTION(Server, Reliable) void ServerStyle(FCalLook Look);
	UFUNCTION(Server, Reliable) void ServerEquip(FGuid Item, bool bWear);
	UFUNCTION(Server, Reliable) void ServerSetWeaponSlot(ECalyxWeapon Weapon, bool bSecondary);
	UFUNCTION(Server, Reliable) void ServerSocket(FGuid Host, FGuid Coil);
	UFUNCTION(Server, Reliable) void ServerUnsocket(FGuid Host, int32 SocketIndex);
	UFUNCTION(Server, Reliable) void ServerUseSalve();
	UFUNCTION(Server, Reliable) void ServerSignOut();

private:
	friend class UCalyxProfileWorldSubsystem;

	UPROPERTY(Replicated) ECalProfileStep Phase = ECalProfileStep::Guest;
	UPROPERTY(Replicated) int32 Slot = 0;
	UPROPERTY(Replicated) FCalProgress State;
	UPROPERTY(ReplicatedUsing=OnRep_Outfit) FCalOutfit Outfit;
	UPROPERTY(Replicated) FString Feedback;
	UPROPERTY(Replicated) bool bPending = false;
	UFUNCTION() void OnRep_Outfit();
	UFUNCTION() void HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
	bool bPreview = false;
	FCalOutfit PreviewOutfit;

	bool HasOwnerAuthority() const;
	ACalyxCharacter* GetOwnerCharacter() const;
	UCalyxProfileWorldSubsystem* GetProfileSubsystem() const;
	bool ValidateServerRpc(FString& OutError) const;
	bool IsCallbackCurrent(uint64 Token, int32 RequestSlot, const FGuid& RequestSession) const;
	bool IsInCombat() const;
	bool IsSafeReachLocation(const FVector& Location, float CapsuleRadius) const;
	bool ResolveSafeGround(const FVector2D& XY, float CapsuleRadius, float CapsuleHalfHeight, FVector& OutLocation) const;
	FCalCheckpoint MakeDefaultSafeCheckpoint() const;
	FCalCheckpoint SanitizeLoadedCheckpoint(const FCalCheckpoint& Loaded) const;
	FCalCheckpoint BuildCheckpointForSave();
	void GatherSafeRestoreCandidates(TArray<FVector2D>& OutCandidates, float CapsuleRadius) const;
	FRotator FacingForSafeRestore(const FVector& Location) const;
	bool ChooseSafeRestoreLocation(FVector& OutLocation, FRotator& OutRotation) const;
	bool TryTeleportToSafeRestoreLocation(FVector& OutLocation, FRotator& OutRotation);
	void ApplyAppearance(const FCalOutfit& InOutfit);
	void ApplyConfirmedOutfit();
	void ApplyCommittedState(const FCalProgress& Committed);
	void SyncActiveWeaponAfterCommit(ECalyxWeapon OldPrimary, ECalyxWeapon OldSecondary);
	void CommitCandidate(const FCalProgress& Candidate, const FString& Action, const FString& GrantKey, TFunction<void(bool)> OnResolved = {});
	void BeginOpenSlot(int32 Number);
	void BeginConfirmedSessionClose(uint64 Token, int32 RequestSlot, const FGuid& RequestSession, TFunction<void(bool, const FString&)> OnClosed);
	void FinishSignOutToChoose();
	bool BeginPlayingWorld();
	void LockPawnForLobby(bool bSnapToSafeReach);
	void UnlockPawnForPlay();
	void StartCheckpointTimer();
	void StopCheckpointTimer();
	void OnCheckpointTimer();
	void MaybeResetEmptyFoundryBoss(const ACalyxCharacter* LeavingPlayer) const;
	void ForceOwnerNetUpdate() const;
	void CloseActiveSession(bool bSaveFinalCheckpoint);
	void ServerCloseForWorldShutdown();

	// Server-only non-replicated session & safety state. Never replicate or log Session.
	FGuid Session;
	uint64 OpGeneration = 0;
	int64 CheckpointSequence = 0;
	FCalCheckpoint LastSafeCheckpoint;
	FCalCheckpoint PendingSignOutCheckpoint;
	FVector DefaultSafeSpawn = FVector(-950.0, 0.0, 95.0);
	FRotator DefaultSafeRot = FRotator::ZeroRotator;
	bool bCapturedDefaultSpawn = false;
	bool bHoldingLobbyInvuln = false;
	bool bHasAppliedProfileOutfit = false;
	bool bPendingWeaponChange = false;
	bool bSigningOut = false;
	bool bSignOutCheckpointConfirmed = false;
	FTimerHandle CheckpointTimer;
};

/**
 * Per-world authority owner for local SQLite profile storage and host-local slot locks (1..20).
 * Lazily opens FCalyxProfileStore only when local profile mode is explicitly enabled, retries failed
 * detached disconnect closes without requiring pawn lifetime, and flushes/destroys the store
 * synchronously on world end-play / deinitialization so stopped worlds cannot clobber newer progress.
 */
UCLASS()
class UCalyxProfileWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void OnWorldEndPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	bool IsProfileModeEnabled() const;
	bool IsShuttingDown() const { return bShuttingDown; }
	bool EnsureConfigured(FString& OutError);
	FCalyxProfileStore* GetStore(FString& OutError);

	void RegisterComponent(UCalyxProfileComponent* Comp);
	void UnregisterComponent(UCalyxProfileComponent* Comp);

	bool IsSlotAvailable(int32 InSlot, const UCalyxProfileComponent* Requester, FString& OutError);
	bool TryAcquireSlot(int32 InSlot, UCalyxProfileComponent* Requester, FGuid& OutSession, FString& OutError);
	void ReleaseSlot(int32 InSlot, const UCalyxProfileComponent* OwnerComp);
	bool OwnsSlot(int32 InSlot, const UCalyxProfileComponent* OwnerComp) const;

	static bool IsWorldProfileModeAllowed(const UWorld* World);
	static bool ResolveDatabasePath(FString& OutPath, FString& OutError);

private:
	friend class UCalyxProfileComponent;
	void EnsureDetachedCloseQueue();
	void QueueDetachedClose(int32 InSlot, const FGuid& InSession, const UCalyxProfileComponent* OwnerComp, bool bSaveCheckpoint, const FCalCheckpoint& FinalCheckpoint);
	void SchedulePendingCloseRetry(int32 InSlot, uint64 Token, float DelaySec);
	void CancelPendingCloseRetry(int32 InSlot);
	void ShutdownStoreAndCloseAll();
	void PruneStaleSlots();

	TSharedPtr<FCalyxProfileStore> Store;
	TMap<int32, TWeakObjectPtr<UCalyxProfileComponent>> SlotLocks;
	TMap<int32, FGuid> ActiveSlotSessions;
	TSet<TWeakObjectPtr<UCalyxProfileComponent>> RegisteredComponents;
	TMap<int32, FTimerHandle> PendingCloseTimers;
	TSharedPtr<struct FCalDetachedCloseQueue> DetachedCloseQueue;
	FString DatabasePath;
	FString DbConfigError;
	bool bConfigEvaluated = false;
	bool bValidDbConfig = false;
	bool bShuttingDown = false;
};
