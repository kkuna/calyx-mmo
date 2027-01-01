#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "TimerManager.h"
#include "CalyxWeaponKind.h"
#include "CalyxExperience.h"
#include "CalyxGear.h"
#include "CalyxJournalTypes.h"
#include "CalyxProfileTypes.h"
#include "CalyxProfileComponent.generated.h"

class ACalyxCharacter;
class AController;
class APawn;
struct FCalSaveResult;
class FCalyxProfileStore;
class UCalyxProfileWorldSubsystem;

UENUM()
enum class ECalProfileStep : uint8 { Guest, Choose, Loading, Create, Ready, Playing, Failed };

// The ford Relay as everyone sees it. Repaired means it happened since this world started, so people already here may watch it.
UENUM()
enum class ECalRelay : uint8 { Broken, Restored, Repaired };

// One plant or pile this Seeker has picked clean. Other Seekers still find it full.
USTRUCT()
struct FCalGatherRest
{
	GENERATED_BODY()
	UPROPERTY() int32 NodeId = 0;
	UPROPERTY() double ReadyAt = 0.0; // server clock
};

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
	// A background save of job credit holds other writes on the server. The owner's controls never flicker for it.
	bool Busy() const { return bPending || bSavingCredit || Phase == ECalProfileStep::Loading; }
	bool HasPendingWeaponChange() const { return bPendingWeaponChange; }
	int32 LocalSlot() const { return Slot; }
	const FCalProgress& Progress() const { return State; }
	const FCalOutfit& Worn() const { return Outfit; }
	// Local wardrobe presentation only. Combat, HUD and saves always read Worn().
	const FCalOutfit* PreviewForDisplay() const { return bPreview ? &PreviewOutfit : nullptr; }
	const FString& Notice() const { return Feedback; }
	bool AtCamp() const;
	// Standing at Nell's forge, where recipes can be made.
	bool AtForge() const;
	// Seconds until this Seeker can gather there again, 0 when ready. Known to the owner and the server only.
	float GatherSecondsLeft(int32 NodeId) const;
	FCalGearStats Stats(ECalyxWeapon Weapon) const;
	FCalGearStats Stats(bool bBow) const;
	bool AllowsSkill(ECalyxWeapon Weapon, int32 SkillIndex) const;
	bool AllowsSkill(bool bBow, int32 SkillIndex) const;
	void Preview(const FCalOutfit& Draft);
	void EndPreview();
	bool ServerAward(const FString& Key, const FString& Kind, uint8 Parts, TFunction<void(bool)> Finished,
		TOptional<ECalyxWeapon> EarnedWith = {}, int32 MachineLevel = 0);
	// Authority only. The last ServerAward was refused because the loot did not fit. The same press will pay out once it does.
	bool AwardNeedsSpace() const { return bAwardNeedsSpace; }
	// Server-side names for one paid action each, so a second press or a lost answer can neither charge nor pay twice.
	static FString SmithReceipt(const TCHAR* Action, const FGuid& Item, int32 Revision);
	static FString SmithReceipt(const TCHAR* Action, const FString& What, int32 Revision);
	static bool AcceptsPress(int32 SeenRevision, int32 Settled, int32 Current) { return SeenRevision >= Settled && SeenRevision <= Current; }
	// Authority only. Credit for something this Seeker really did, or a party member did nearby. Safe to call during a save.
	void ServerJobEvent(ECalJobEvent Event, FName Target, int32 Count = 1);
	// Authority only. The one way to give a Seeker experience: from a kill, a find, the debug menu or anything to come. It waits
	// its turn behind a running save and is kept until it is on disk. A gain with a Key pays once per Seeker, however often it is
	// asked for. Without one, every call is a new payment. Work that is saved anyway hands its gain to CommitCandidate instead.
	void ServerGain(FCalGain Gain);
	// Owner only, the newest last, with the local time each arrived. For the floating line.
	struct FGainShown { FCalGainNote Note; double Time = 0.0; };
	const TArray<FGainShown>& RecentGains() const { return GainsShown; }
	// The ford Relay works again, for everyone. Each Seeker's own discovery stays private in Progress().Journal.
	bool RelayRestored() const { return Relay != ECalRelay::Broken; }
	// For scenery that is built after the state arrived.
	static bool RelayRestoredIn(const UWorld* World);
	// What Sunreach has built together and who paid, as this player's own pawn knows it.
	const FCalTown& Town() const { return TownState; }
	static bool TownBuiltIn(const UWorld* World, int32 Project);
	// Standing at the town board, where anyone can give.
	bool AtTownBoard() const;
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
	// SeenRun is the run the player was looking at, 0 if never accepted. Travel needs only a Site: Camp or Relay.
	UFUNCTION(Server, Reliable) void ServerJob(ECalJobVerb Verb, ECalJobSite Site, int32 Id, int32 SeenRun);
	// SeenRevision is Progress().Revision when the player pressed. An outdated press is ignored, so a double press acts once.
	UFUNCTION(Server, Reliable) void ServerGather(int32 NodeId, int32 SeenRevision);
	UFUNCTION(Server, Reliable) void ServerCraft(int32 RecipeId, int32 SeenRevision);
	// Scrapping works anywhere out of combat. Tempering, retuning and buying need Nell's forge (AtForge).
	UFUNCTION(Server, Reliable) void ServerScrap(FGuid Item, int32 SeenRevision);
	UFUNCTION(Server, Reliable) void ServerTemper(FGuid Item, int32 SeenRevision);
	UFUNCTION(Server, Reliable) void ServerRetune(FGuid Item, ECalAffix Hold, int32 SeenRevision);
	// Settles a retune that was paid for. Works anywhere out of combat.
	UFUNCTION(Server, Reliable) void ServerRetuneChoice(FGuid Item, bool bNew, int32 SeenRevision);
	UFUNCTION(Server, Reliable) void ServerBuy(int32 ShelfIndex, FGuid Expected, int32 SeenRevision);
	// One piece of the player's choosing from CalyxCommission. The server works out the price, the level and the roll.
	UFUNCTION(Server, Reliable) void ServerCommission(int32 Order, ECalItem Kind, int32 SeenRevision);
	// Gives up to Want at the town board: never more than this Seeker carries, and never more than is still needed.
	UFUNCTION(Server, Reliable) void ServerGive(int32 Project, ECalTownSupply Supply, int32 Want, int32 SeenRevision);

private:
	friend class UCalyxProfileWorldSubsystem;
	friend struct FCalyxDebugAccess; // the debug menu saves through CommitCandidate like everything else

	UPROPERTY(Replicated) ECalProfileStep Phase = ECalProfileStep::Guest;
	UPROPERTY(Replicated) int32 Slot = 0;
	UPROPERTY(Replicated) FCalProgress State;
	UPROPERTY(ReplicatedUsing=OnRep_Outfit) FCalOutfit Outfit;
	UPROPERTY(Replicated) FString Feedback;
	UPROPERTY(Replicated) bool bPending = false;
	UPROPERTY(Replicated) TArray<FCalGatherRest> Gathered;
	UPROPERTY(ReplicatedUsing=OnRep_Relay) ECalRelay Relay = ECalRelay::Broken;
	UPROPERTY(ReplicatedUsing=OnRep_Town) FCalTown TownState;
	UFUNCTION() void OnRep_Town(const FCalTown& Old);
	UFUNCTION() void OnRep_Outfit();
	UFUNCTION() void OnRep_Relay();
	UFUNCTION(Client, Reliable) void ClientTraveled(FRotator View);
	UFUNCTION(Client, Reliable) void ClientGained(const TArray<FCalGainNote>& Notes);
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
	bool TryArrive(const FVector& Spot, const FRotator& Facing, FVector& OutLocation);
	void ApplyAppearance(const FCalOutfit& InOutfit);
	void ApplyConfirmedOutfit();
	void ApplyCommittedState(const FCalProgress& Committed);
	void SyncActiveWeaponAfterCommit(ECalyxWeapon OldPrimary, ECalyxWeapon OldSecondary);
	void CommitCandidate(const FCalProgress& Candidate, const FString& Action, const FString& GrantKey, TFunction<void(bool)> OnResolved = {}, int32 Credits = 0,
		const FString& Source = FString(), const FCalTownGift& Gift = FCalTownGift(), const TArray<FCalGain>& Extra = {});

	void Refuse(const FString& Why);
	bool SawCurrentProgress(int32 SeenRevision) const;
	void ShowGathered();
	void SmithWork(const TCHAR* Action, const FString& What, int32 SeenRevision, bool bNeedsForge,
		TFunctionRef<bool(FCalProgress&, FString& Error, FString& Done)> Work, TOptional<FGuid> PaysFor = {});
	void LookForLandmarks();
	bool HasWaitingCredit() const { return !JobCredit.IsEmpty() || !Gains.IsEmpty(); }
	void FinishFieldWork(const FCalProgress& Before, const FString& Made);
	void Travel(ECalJobSite Site);
	bool IsHunted() const;
	bool AddWaitingCredit(FCalProgress& Progress, int32 First = 0) const;
	void SaveJobCredit(TFunction<void(bool)> OnResolved = {});
	void SaveJobCreditBeforeClose();
	bool HoldForCredit(TUniqueFunction<void()> Action);
	void ContinueAfterSave(bool bSaved);
	void ForgetJobWork();
	void SetRelay(ECalRelay Now);
	void ShowRelay(bool bPlay) const;
	void SetTown(const FCalTown& Now);
	void ShowTown(const FCalTown& Old) const;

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
	// The oldest revision that differs from State only by background job credit. A press made then is still a fair one.
	int32 SettledRevision = 0;
	FCalCheckpoint LastSafeCheckpoint;
	FCalCheckpoint PendingSignOutCheckpoint;
	FVector DefaultSafeSpawn = FVector(-950.0, 0.0, 95.0);
	FRotator DefaultSafeRot = FRotator::ZeroRotator;
	bool bCapturedDefaultSpawn = false;
	bool bHoldingLobbyInvuln = false;
	bool bHasAppliedProfileOutfit = false;
	bool bPendingWeaponChange = false;
	bool bAwardNeedsSpace = false;
	bool bSigningOut = false;
	bool bSignOutCheckpointConfirmed = false;
	FTimerHandle CheckpointTimer;

	// Server-only job credit. It waits here while another save is running, oldest first, and leaves once it is on disk.
	struct FJobCredit
	{
		ECalJobEvent Event = ECalJobEvent::Kill;
		FName Target;
		int32 Count = 1;
	};
	TArray<FJobCredit> JobCredit;
	// Experience waits in the same way. Every save takes along all that is waiting, and the store settles what was already paid.
	TArray<FCalGain> Gains;
	int32 WritingGains = 0;
	TArray<FGainShown> GainsShown;
	// Landmarks this Seeker has stood at since they entered. The save knows which of them they had found before.
	uint32 LandmarksSeen = 0;
	FTimerHandle LandmarkTimer;
	// One player action that arrived during a background credit save. It is checked again from scratch when it runs.
	TUniqueFunction<void()> Held;
	// What the running save will leave on disk if it succeeds, and how many of the waiting credits it already holds.
	TOptional<FCalProgress> Writing;
	int32 WritingCredits = 0;
	bool bSavingCredit = false;
	int32 CreditRetries = 0;
	FTimerHandle CreditRetryTimer;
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

	// Shared Relay bits only ever add up. bJustHappened is false for what was already on disk.
	void PublishWorldRelays(uint32 Relays, bool bJustHappened);
	// The newest tally from the save, sent to everybody here. Anything older than what they already have is dropped.
	void PublishTown(const FCalTown& Now);

	static bool IsWorldProfileModeAllowed(const UWorld* World);
	static bool ResolveDatabasePath(FString& OutPath, FString& OutError);

private:
	friend class UCalyxProfileComponent;
	friend struct FCalyxDebugAccess;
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
	// Slot, then node, then the server time it is ready again. Outlives the pawn, so signing out never refills the field.
	TMap<int32, TMap<int32, double>> Regrowth;
	uint32 WorldRelays = 0;
	ECalRelay FordRelay = ECalRelay::Broken;
	FCalTown Town;
	FString DatabasePath;
	FString DbConfigError;
	bool bConfigEvaluated = false;
	bool bValidDbConfig = false;
	bool bShuttingDown = false;
};
