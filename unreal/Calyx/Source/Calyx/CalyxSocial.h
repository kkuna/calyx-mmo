#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "CalyxSocial.generated.h"

UENUM()
enum class ECalyxChatChannel : uint8
{
	Say = 0,
	Party = 1,
};

UENUM()
enum class ECalyxSocialNoticeKind : uint8
{
	Info = 0,
	ValidationError = 1,
	RateLimited = 2,
	PartyRequired = 3,
};

enum class ECalyxChatParseKind : uint8
{
	Empty = 0,
	SwitchChannel = 1,
	Send = 2,
	Error = 3,
	Invite = 4,
	AcceptInvite = 5,
	DeclineInvite = 6,
	LeaveParty = 7,
};

struct FCalyxParsedChatCommand
{
	ECalyxChatParseKind Kind = ECalyxChatParseKind::Empty;
	ECalyxChatChannel Channel = ECalyxChatChannel::Say;
	ECalyxSocialNoticeKind NoticeKind = ECalyxSocialNoticeKind::Info;
	FString Text;
};

USTRUCT()
struct FCalyxChatMessage
{
	GENERATED_BODY()

	UPROPERTY()
	int32 MessageId = 0;

	UPROPERTY()
	FString SenderGuestId;

	UPROPERTY()
	FString SenderDisplayName;

	UPROPERTY()
	ECalyxChatChannel Channel = ECalyxChatChannel::Say;

	UPROPERTY()
	FString Text;

	UPROPERTY()
	double ServerTimeSeconds = 0.0;
};

USTRUCT()
struct FCalyxSocialNotice
{
	GENERATED_BODY()

	UPROPERTY()
	int32 NoticeId = 0;

	UPROPERTY()
	ECalyxSocialNoticeKind Kind = ECalyxSocialNoticeKind::Info;

	UPROPERTY()
	FString Message;

	UPROPERTY()
	double ServerTimeSeconds = 0.0;
};

struct FCalyxRosterEntry
{
	FString GuestId;
	FString DisplayName;
	FString PartyLabel;
	bool bAway = false;
	bool bIsSelf = false;
	bool bIsMuted = false;
	bool bSameParty = false;
	bool bInInvitedParty = false;
};

struct FCalyxGuestSnapshot
{
	FString GuestId;
	FString DisplayName;
	FString PartyLabel;
	bool bAway = false;
	bool bInInvitedParty = false;
	uint32 InvitedPartyId = 0;

	bool IsValid() const { return !GuestId.IsEmpty(); }
};

/** Bounded sliding-window rate limiter using caller-provided monotonic seconds. */
struct FCalyxSlidingWindowRateLimiter
{
	bool TryConsume(double NowSeconds, int32 MaxEvents, double WindowSeconds);
	void Reset();

private:
	TArray<double> Timestamps;
};

/** Local in-memory chat history (max 60), private notices, and per-guest-ID mute set. */
struct FCalyxClientChatStore
{
	void PushMessage(const FCalyxChatMessage& Message);
	void PushNotice(const FCalyxSocialNotice& Notice);

	TArray<FCalyxChatMessage> GetVisibleMessages(const FString& SelfGuestId) const;
	const TArray<FCalyxSocialNotice>& GetNotices() const { return Notices; }

	bool ToggleMuted(const FString& TargetGuestId, const FString& SelfGuestId);
	bool IsMuted(const FString& TargetGuestId, const FString& SelfGuestId) const;
	const TSet<FString>& GetMutedGuestIds() const { return MutedGuestIds; }

	void RestoreClientState(const TSet<FString>& InMutedIds, const TArray<FCalyxChatMessage>& InHistory, const FString& SelfGuestId);

private:
	TArray<FCalyxChatMessage> Messages;
	TArray<FCalyxSocialNotice> Notices;
	TSet<FString> MutedGuestIds;
};

namespace CalyxSocial
{
	inline constexpr int32 MaxGuestNameLength = 20;
	inline constexpr int32 MaxPartyLabelLength = 20;
	inline constexpr int32 MaxChatTextLength = 200;
	inline constexpr int32 MaxChatHistory = 60;
	inline constexpr int32 MaxNoticeHistory = 20;
	inline constexpr double ChatRateWindowSeconds = 4.0;
	inline constexpr int32 ChatRateMaxMessages = 5;
	inline constexpr double ProfileRateWindowSeconds = 4.0;
	inline constexpr int32 ProfileRateMaxRequests = 5;
	inline constexpr const TCHAR* DefaultGuestBaseName = TEXT("Seeker");

	bool HasDisallowedText(FStringView Text);
	FString SanitizeGuestName(FStringView Raw);
	bool ValidateExactInviteTargetName(FStringView Raw, FString& OutTrimmedName);
	bool ValidateOptionalPartyLabel(FStringView Raw, FString& OutSanitized);
	FString SanitizeChatText(FStringView Raw);
	FString NormalizePartyKey(FStringView PartyLabel);
	FString AllocateUniqueGuestName(FStringView BaseName, const TArray<FString>& ExistingNames);
	FString GenerateOpaqueGuestId();
	bool IsValidGuestId(FStringView GuestId);

	FCalyxParsedChatCommand ParseChatCommand(FStringView RawInput, ECalyxChatChannel DefaultChannel, FStringView CurrentPartyLabel);
	bool ShouldDeliverChatMessage(ECalyxChatChannel Channel, FStringView SenderPartyKey, FStringView RecipientPartyKey, bool bRecipientAway, bool bRecipientInactive);
	bool ShouldDeliverChatMessage(
		ECalyxChatChannel Channel,
		bool bSenderInInvitedParty,
		uint32 SenderInvitedPartyId,
		FStringView SenderOpenPartyKey,
		bool bRecipientInInvitedParty,
		uint32 RecipientInvitedPartyId,
		FStringView RecipientOpenPartyKey,
		bool bRecipientAway,
		bool bRecipientInactive);
	void SortRosterEntries(TArray<FCalyxRosterEntry>& InOutEntries);
}

/**
 * Server-owned guest identity, party membership (invited private parties and manual open tags),
 * away status, and private-routed chat state.
 * Separate from ACalyxCharacter::Seat / SeatName(). No per-frame tick or per-frame networking.
 */
UCLASS()
class ACalyxPlayerState : public APlayerState
{
	GENERATED_BODY()

public:
	ACalyxPlayerState();

	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual FString GetPlayerNameCustom() const override;
	virtual void OnReactivated() override;

	const FString& GetGuestId() const { return GuestId; }
	const FString& GetGuestDisplayName() const { return GuestDisplayName; }
	const FString& GetPartyLabel() const { return PartyLabel; }
	bool IsAway() const { return bAway; }

	/** True when in a server-authoritative invited party (distinct from manual open tags). */
	bool IsInInvitedParty() const { return bInInvitedParty; }

	/** True when in either an invited party or a non-empty manual open-tag party. */
	bool IsInParty() const;

	/**
	 * Authoritative same-party check for UI, HUD, and server logic.
	 * Invited parties match only members of the exact same authoritative party; manual open tags match
	 * only other non-invited players with the same case-insensitive party label.
	 */
	bool IsInSameParty(const ACalyxPlayerState* Other) const;
	bool IsInSamePartyWithGuest(const FString& OtherGuestId) const;

	/** Current party member GuestIds (authoritative list for invited parties, or matching open-tag peers). */
	TArray<FString> GetPartyMemberGuestIds() const;

	/** Live ACalyxPlayerState pointers for everyone in the same party (self first, deduplicated by GuestId). */
	TArray<ACalyxPlayerState*> GetPartyMemberStates() const;

	/** Owner-only pending party invite state for HUD/roster UI (never exposes internal invite/party IDs). */
	bool HasPendingPartyInvite() const;
	FString GetPendingInviteSenderGuestId() const;
	FString GetPendingInviteSenderDisplayName() const;
	double GetPendingInviteRemainingSeconds() const;
	double GetPendingInviteExpiresAtServerTime() const { return PendingInviteExpiresAtServerTime; }

	/**
	 * Idempotent client->server profile request.
	 * Empty RequestedDisplayName preserves the current/default display name; non-empty invalid names fail with a notice.
	 * Empty RequestedPartyLabel clears party membership (and leaves any invited party); non-empty invalid labels fail with a notice.
	 */
	UFUNCTION(Server, Reliable)
	void ServerRequestGuestProfile(const FString& RequestedDisplayName, const FString& RequestedPartyLabel);

	/** Server-validated private party actions (also invoked from SubmitChatInput for /invite, /accept, /decline, /leave). */
	UFUNCTION(Server, Reliable)
	void ServerInvitePlayerByName(const FString& ExactDisplayName);

	UFUNCTION(Server, Reliable)
	void ServerInvitePlayerByGuestId(const FString& TargetGuestId);

	UFUNCTION(Server, Reliable)
	void ServerAcceptPartyInvite();

	UFUNCTION(Server, Reliable)
	void ServerDeclinePartyInvite();

	UFUNCTION(Server, Reliable)
	void ServerLeaveParty();

	/**
	 * Server-validated chat submission (/say world, /party authoritative members or matching open-tag participants only).
	 * Enforces 200-char single-line limit and 5 messages per 4s sliding window.
	 */
	UFUNCTION(Server, Reliable)
	void ServerSendChatMessage(ECalyxChatChannel Channel, const FString& RawText);

	/** Owning-client-only delivery for /say and /party messages (never multicast). */
	UFUNCTION(Client, Reliable)
	void ClientReceiveChatMessage(const FCalyxChatMessage& Message);

	/** Owning-client-only delivery for private validation, rate-limit, party, and session notices. */
	UFUNCTION(Client, Reliable)
	void ClientReceiveNotice(const FCalyxSocialNotice& Notice);

	/** Server-only away flag toggle (idempotent). */
	void ServerSetAway(bool bInAway);

	// A saved Seeker's name is assigned by the world after the profile transaction.
	void ServerSetProfileName(const FString& Name);
	bool HasSavedName() const;

	/** Server-only private notice delivery to the owning player. */
	void ServerSendNotice(ECalyxSocialNoticeKind Kind, const FString& Message);

	/** Server-only synchronization of authoritative invited-party and pending-invite fields. */
	void ServerApplyPartyState(
		bool bNewInInvitedParty,
		uint32 NewServerInvitedPartyId,
		const FString& NewInvitedPartyLabel,
		const TArray<FString>& NewPartyMemberGuestIds,
		const FString& NewPendingSenderGuestId,
		const FString& NewPendingSenderDisplayName,
		double NewPendingExpiresAtServerTime);

	/** Server-only helper to verify this player state currently has a live client RPC route. */
	bool CanReceiveClientRpc() const;

	/** Reconnect / state transfer snapshot helpers. */
	FCalyxGuestSnapshot ExportGuestSnapshot() const;
	bool ServerRestoreGuestSnapshot(const FCalyxGuestSnapshot& Snapshot, bool bMarkOnline = true);

	/** Local client slash-command parser and sender (/say, /party, /invite, /accept, /decline, /leave, or active channel). */
	bool SubmitChatInput(const FString& RawInput, ECalyxChatChannel DefaultChannel, ECalyxChatChannel& OutActiveChannel);

	/** Local client roster, bounded 60-line mute-filtered history, notices, and per-guest-ID mute. */
	TArray<FCalyxRosterEntry> GetRoster() const;
	TArray<FCalyxChatMessage> GetVisibleChatHistory() const;
	const TArray<FCalyxSocialNotice>& GetNotices() const { return ClientChatStore.GetNotices(); }
	bool ToggleGuestMuted(const FString& TargetGuestId);
	bool IsGuestMuted(const FString& TargetGuestId) const;
	const TSet<FString>& GetMutedGuestIds() const { return ClientChatStore.GetMutedGuestIds(); }
	void RestoreLocalSocialState(const TSet<FString>& InMutedGuestIds, const TArray<FCalyxChatMessage>& InChatHistory);

protected:
	virtual void CopyProperties(APlayerState* PlayerState) override;
	virtual void OverrideWith(APlayerState* PlayerState) override;

private:
	UFUNCTION()
	void OnRep_SocialState();

	void ServerEnsureDefaultGuestIdentity();
	void GatherOtherGuestNames(const FString& ExcludeGuestId, TArray<FString>& OutNames) const;
	bool HasOtherLivePlayerStateWithGuestId(const FString& InGuestId) const;
	double GetSocialClockSeconds() const;
	double GetServerSocialClockSeconds() const;
	void PushLocalNotice(ECalyxSocialNoticeKind Kind, const FString& Message);
	bool TryConsumePartyActionRateLimit();

	UPROPERTY(ReplicatedUsing = OnRep_SocialState)
	FString GuestId;

	UPROPERTY(ReplicatedUsing = OnRep_SocialState)
	FString GuestDisplayName;

	UPROPERTY(ReplicatedUsing = OnRep_SocialState)
	FString PartyLabel;

	UPROPERTY(ReplicatedUsing = OnRep_SocialState)
	bool bAway = false;

	UPROPERTY(ReplicatedUsing = OnRep_SocialState)
	bool bInInvitedParty = false;

	// Owner-only authoritative party membership list (GuestIds only; never exposes internal party/invite IDs).
	UPROPERTY(ReplicatedUsing = OnRep_SocialState)
	TArray<FString> PartyMemberGuestIds;

	// Owner-only pending party invite metadata for UI (never replicated to other players).
	UPROPERTY(ReplicatedUsing = OnRep_SocialState)
	FString PendingInviteSenderGuestId;

	UPROPERTY(ReplicatedUsing = OnRep_SocialState)
	FString PendingInviteSenderDisplayName;

	UPROPERTY(ReplicatedUsing = OnRep_SocialState)
	double PendingInviteExpiresAtServerTime = 0.0;

	// Server-only authoritative party ID cache (never replicated).
	uint32 ServerInvitedPartyId = 0;

	// Server-only sliding-window rate limiters (not replicated).
	FCalyxSlidingWindowRateLimiter ChatRateLimiter;
	FCalyxSlidingWindowRateLimiter ProfileRateLimiter;
	FCalyxSlidingWindowRateLimiter PartyActionRateLimiter;

	// Local-client-only in-memory chat history, private notices, and mutes (not replicated).
	FCalyxClientChatStore ClientChatStore;
};
