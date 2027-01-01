#pragma once

#include "CoreMinimal.h"
#include "CalyxSocial.h"
#include "Engine/TimerHandle.h"
#include "Subsystems/WorldSubsystem.h"
#include "CalyxParty.generated.h"

namespace CalyxParty
{
	inline constexpr int32 MaxPartySize = 20;
	inline constexpr double InviteLifetimeSeconds = 30.0;
	inline constexpr double PartyActionRateWindowSeconds = 4.0;
	inline constexpr int32 PartyActionRateMaxRequests = 5;
	inline constexpr const TCHAR* DefaultInvitedPartyLabel = TEXT("Private Party");
}

enum class ECalyxPartyActionStatus : uint8
{
	Ok = 0,
	InvalidInput = 1,
	CannotInviteSelf = 2,
	TargetAlreadyInYourParty = 3,
	TargetAlreadyInAnotherParty = 4,
	AlreadyPendingFromParty = 5,
	TargetHasOtherPendingInvite = 6,
	PartyFull = 7,
	NoPendingInvite = 8,
	InviteExpired = 9,
	TargetAlreadyInParty = 10,
	InviterUnavailable = 11,
	NotInParty = 12,
};

/** Public UI-safe view of a player's incoming invite (contains no internal invite or party IDs). */
struct FCalyxPendingInviteView
{
	FString SenderGuestId;
	FString SenderDisplayName;
	double ExpiresAtServerTime = 0.0;

	bool IsValid() const { return !SenderGuestId.IsEmpty(); }
};

struct FCalyxPartyNoticeEvent
{
	FString RecipientGuestId;
	ECalyxSocialNoticeKind Kind = ECalyxSocialNoticeKind::Info;
	FString Message;
};

struct FCalyxPartyMutationResult
{
	ECalyxPartyActionStatus Status = ECalyxPartyActionStatus::Ok;
	TArray<FCalyxPartyNoticeEvent> Notices;
	TArray<FString> AffectedGuestIds;

	bool Succeeded() const { return Status == ECalyxPartyActionStatus::Ok; }
};

/** Server-only authoritative party record (never replicated publicly). */
struct FCalyxPartyRecord
{
	uint32 PartyId = 0;
	FString DisplayLabel;
	TArray<FString> MemberGuestIds;
};

/** Server-only authoritative invite record keyed by stable GuestId (never replicated publicly). */
struct FCalyxPartyInviteRecord
{
	uint64 InviteId = 0;
	FString InviterGuestId;
	FString InviterDisplayName;
	FString TargetGuestId;
	FString TargetDisplayName;
	uint32 ExpectedPartyId = 0;
	double CreatedAtSeconds = 0.0;
	double ExpiresAtSeconds = 0.0;
};

/**
 * Pure server-side party and invitation state machine keyed strictly by stable GuestId.
 * Deterministic clock input enables direct native automation testing without spinning up a UWorld.
 */
struct FCalyxPartyManager
{
	void Reset();

	FCalyxPartyMutationResult CreateInvite(
		const FString& InviterGuestId,
		const FString& InviterDisplayName,
		const FString& TargetGuestId,
		const FString& TargetDisplayName,
		double NowSeconds);

	FCalyxPartyMutationResult AcceptInvite(
		const FString& TargetGuestId,
		const FString& TargetDisplayName,
		bool bInviterOnline,
		double NowSeconds);

	FCalyxPartyMutationResult DeclineInvite(
		const FString& TargetGuestId,
		const FString& TargetDisplayName,
		double NowSeconds);

	FCalyxPartyMutationResult LeaveParty(
		const FString& GuestId,
		const FString& DisplayName,
		double NowSeconds);

	FCalyxPartyMutationResult HandleGuestDeparted(
		const FString& GuestId,
		const FString& DisplayName,
		double NowSeconds);

	FCalyxPartyMutationResult PruneExpiredInvites(double NowSeconds);

	/** Updates cached display name in active invites when a guest renames; returns affected target GuestIds. */
	bool UpdateGuestDisplayName(const FString& GuestId, const FString& NewDisplayName, TArray<FString>& OutAffectedTargets);

	/**
	 * Reconciles a reconnecting guest snapshot against live server party state.
	 * Preserves active invited membership across 12s reconnect, clears stale invited snapshots if the party
	 * disbanded while away, and preserves manual open-tag snapshots distinct from invited parties.
	 */
	void ResolveGuestSnapshot(
		const FCalyxGuestSnapshot& Snapshot,
		double NowSeconds,
		FCalyxGuestSnapshot& OutResolved,
		TArray<FString>& OutPartyMembers,
		FCalyxPendingInviteView& OutPendingInvite,
		FCalyxPartyMutationResult* OutExpiryResult = nullptr);

	uint32 GetPartyIdForGuest(const FString& GuestId) const;
	bool IsInInvitedParty(const FString& GuestId) const;
	bool AreInSameInvitedParty(const FString& GuestIdA, const FString& GuestIdB) const;
	FString GetPartyLabelForGuest(const FString& GuestId) const;
	TArray<FString> GetPartyMembersForGuest(const FString& GuestId) const;
	FCalyxPendingInviteView GetPendingInviteForGuest(const FString& TargetGuestId, double NowSeconds) const;
	bool GetNextExpirySeconds(double& OutEarliestExpirySeconds) const;

	int32 GetPartyCount() const { return Parties.Num(); }
	int32 GetPendingInviteCount() const { return PendingInviteByTarget.Num(); }

private:
	void AppendPrunedExpired(double NowSeconds, FCalyxPartyMutationResult& InOutResult);
	void CancelOutgoingInvitesForGuest(const FString& InviterGuestId, const FString& InviterDisplayName, bool bNotifyTargets, FCalyxPartyMutationResult& InOutResult);
	void CancelInvitesForParty(uint32 PartyId, const FString& ReasonMessage, FCalyxPartyMutationResult& InOutResult);
	void CancelIncomingInviteForGuest(const FString& TargetGuestId, const FString& TargetDisplayName, bool bNotifyInviter, FCalyxPartyMutationResult& InOutResult);
	void RemoveMemberAndMaybeDisband(const FString& GuestId, const FString& DisplayName, FCalyxPartyMutationResult& InOutResult);
	static void AddUniqueGuest(TArray<FString>& Guests, const FString& GuestId);

	uint32 NextPartyId = 1;
	uint64 NextInviteId = 1;
	TMap<uint32, FCalyxPartyRecord> Parties;
	TMap<FString, uint32> PartyIdByGuestId;
	TMap<FString, FCalyxPartyInviteRecord> PendingInviteByTarget;
};

/**
 * Per-world server-authoritative party & invitation coordinator.
 * Uses a single one-shot world timer only while at least one invite is pending (zero per-frame tick).
 */
UCLASS()
class UCalyxPartySubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	void ServerInviteByName(ACalyxPlayerState& Inviter, const FString& RawExactName);
	void ServerInviteByGuestId(ACalyxPlayerState& Inviter, const FString& TargetGuestId);
	void ServerAcceptInvite(ACalyxPlayerState& Target);
	void ServerDeclineInvite(ACalyxPlayerState& Target);
	void ServerLeaveParty(ACalyxPlayerState& Member, bool bSendNotInPartyNotice);
	void ServerHandleGuestRenamed(ACalyxPlayerState& Guest);
	void ServerHandleGuestDeparted(const FString& GuestId, const FString& DisplayName);
	void ServerSyncGuestAfterSnapshotRestore(
		ACalyxPlayerState& Guest,
		const FCalyxGuestSnapshot& OriginalSnapshot,
		FCalyxGuestSnapshot& OutResolvedSnapshot,
		TArray<FString>& OutPartyMembers,
		FCalyxPendingInviteView& OutPendingInvite);

	uint32 GetInvitedPartyIdForGuest(const FString& GuestId) const { return Manager.GetPartyIdForGuest(GuestId); }
	bool AreInSameInvitedParty(const FString& GuestIdA, const FString& GuestIdB) const { return Manager.AreInSameInvitedParty(GuestIdA, GuestIdB); }
	TArray<FString> GetPartyMembersForGuest(const FString& GuestId) const { return Manager.GetPartyMembersForGuest(GuestId); }

	void PruneExpiredAndNotify();

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void ServerInviteResolvedTarget(ACalyxPlayerState& Inviter, ACalyxPlayerState& Target);
	void ApplyMutationResult(const FCalyxPartyMutationResult& Result);
	void SyncGuestState(const FString& GuestId);
	void SyncPlayerStateFromManager(ACalyxPlayerState& State, double NowSeconds);
	void ScheduleNextExpiryTimer();
	void HandleExpiryTimer();
	double GetServerNowSeconds() const;
	bool IsGuestOnline(const FString& GuestId) const;
	ACalyxPlayerState* FindOnlineGuestByDisplayName(FStringView ExactDisplayName, ACalyxPlayerState*& OutAwayMatch) const;
	ACalyxPlayerState* FindOnlineGuestById(const FString& GuestId, ACalyxPlayerState*& OutAwayMatch) const;
	void FindAllLiveStatesByGuestId(const FString& GuestId, TArray<ACalyxPlayerState*>& OutStates) const;

	FCalyxPartyManager Manager;
	FTimerHandle ExpiryTimerHandle;
};
