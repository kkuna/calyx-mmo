#include "CalyxSocial.h"

#include "Calyx.h"
#include "CalyxParty.h"
#include "CalyxCharacter.h"
#include "CalyxProfileComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Misc/Guid.h"
#include "Net/UnrealNetwork.h"

#include <atomic>

namespace
{
	std::atomic<int32> GNextChatMessageId{ 0 };
	std::atomic<int32> GNextSocialNoticeId{ 0 };

	int32 AllocateSequenceId(std::atomic<int32>& Counter)
	{
		for (;;)
		{
			int32 Current = Counter.load(std::memory_order_relaxed);
			const int32 Next = (Current >= MAX_int32 || Current < 0) ? 1 : Current + 1;
			if (Counter.compare_exchange_weak(Current, Next, std::memory_order_relaxed))
			{
				return Next;
			}
		}
	}

	bool IsUnicodeSpaceSeparator(TCHAR Ch)
	{
		const uint32 Code = static_cast<uint32>(Ch);
		return Code == 0x0020
			|| Code == 0x00A0
			|| Code == 0x1680
			|| (Code >= 0x2000 && Code <= 0x200A)
			|| Code == 0x202F
			|| Code == 0x205F
			|| Code == 0x3000;
	}

	bool IsDisallowedCodeUnit(uint32 Code)
	{
		// C0 controls (0x0000..0x001F), DEL (0x007F), C1 controls (0x0080..0x009F)
		if (Code <= 0x001F || (Code >= 0x007F && Code <= 0x009F))
		{
			return true;
		}
		// Unicode Line Separator (Zl) and Paragraph Separator (Zp)
		if (Code == 0x2028 || Code == 0x2029)
		{
			return true;
		}
		// Unicode Bidi_Control code points
		if (Code == 0x061C
			|| Code == 0x200E || Code == 0x200F
			|| (Code >= 0x202A && Code <= 0x202E)
			|| (Code >= 0x2066 && Code <= 0x2069))
		{
			return true;
		}
		return false;
	}

	bool IsAsciiAlpha(TCHAR Ch)
	{
		return (Ch >= TEXT('a') && Ch <= TEXT('z')) || (Ch >= TEXT('A') && Ch <= TEXT('Z'));
	}

	FStringView TrimSpaceSeparators(FStringView View)
	{
		int32 Start = 0;
		int32 End = View.Len();
		while (Start < End && IsUnicodeSpaceSeparator(View[Start]))
		{
			++Start;
		}
		while (End > Start && IsUnicodeSpaceSeparator(View[End - 1]))
		{
			--End;
		}
		return View.Mid(Start, End - Start);
	}

	bool SanitizeSingleLine(FStringView Raw, int32 MaxLength, FString& OutSanitized)
	{
		OutSanitized.Reset();
		if (Raw.IsEmpty() || MaxLength <= 0 || CalyxSocial::HasDisallowedText(Raw))
		{
			return false;
		}

		const FStringView Trimmed = TrimSpaceSeparators(Raw);
		if (Trimmed.IsEmpty())
		{
			return false;
		}

		FString Collapsed;
		Collapsed.Reserve(FMath::Min(Trimmed.Len(), MaxLength));
		bool bPrevSpace = false;
		for (int32 i = 0; i < Trimmed.Len(); ++i)
		{
			const TCHAR Ch = Trimmed[i];
			if (IsUnicodeSpaceSeparator(Ch))
			{
				if (!bPrevSpace)
				{
					Collapsed.AppendChar(TEXT(' '));
					bPrevSpace = true;
				}
			}
			else
			{
				Collapsed.AppendChar(Ch);
				bPrevSpace = false;
			}

			if (Collapsed.Len() > MaxLength)
			{
				return false;
			}
		}

		if (Collapsed.IsEmpty() || Collapsed.Len() > MaxLength)
		{
			return false;
		}

		OutSanitized = MoveTemp(Collapsed);
		return true;
	}
}

// ---------------------------------------------------------------- rate limiter

bool FCalyxSlidingWindowRateLimiter::TryConsume(double NowSeconds, int32 MaxEvents, double WindowSeconds)
{
	if (MaxEvents <= 0)
	{
		return false;
	}
	if (WindowSeconds <= 0.0)
	{
		return true;
	}

	// Guard against clock resets (e.g. world reload) so future timestamps never wedge the limiter.
	if (Timestamps.Num() > 0 && NowSeconds < Timestamps.Last())
	{
		Timestamps.Reset();
	}

	const double Cutoff = NowSeconds - WindowSeconds;
	int32 FirstKept = 0;
	while (FirstKept < Timestamps.Num() && Timestamps[FirstKept] <= Cutoff)
	{
		++FirstKept;
	}
	if (FirstKept > 0)
	{
		Timestamps.RemoveAt(0, FirstKept, EAllowShrinking::No);
	}

	if (Timestamps.Num() >= MaxEvents)
	{
		return false;
	}

	Timestamps.Add(NowSeconds);
	return true;
}

void FCalyxSlidingWindowRateLimiter::Reset()
{
	Timestamps.Reset();
}

// ---------------------------------------------------------------- local client store

void FCalyxClientChatStore::PushMessage(const FCalyxChatMessage& Message)
{
	if (Message.MessageId > 0)
	{
		for (int32 i = Messages.Num() - 1; i >= 0; --i)
		{
			if (Messages[i].MessageId == Message.MessageId)
			{
				return;
			}
		}
	}

	Messages.Add(Message);
	if (Messages.Num() > CalyxSocial::MaxChatHistory)
	{
		Messages.RemoveAt(0, Messages.Num() - CalyxSocial::MaxChatHistory, EAllowShrinking::No);
	}
}

void FCalyxClientChatStore::PushNotice(const FCalyxSocialNotice& Notice)
{
	Notices.Add(Notice);
	if (Notices.Num() > CalyxSocial::MaxNoticeHistory)
	{
		Notices.RemoveAt(0, Notices.Num() - CalyxSocial::MaxNoticeHistory, EAllowShrinking::No);
	}
}

TArray<FCalyxChatMessage> FCalyxClientChatStore::GetVisibleMessages(const FString& SelfGuestId) const
{
	if (MutedGuestIds.IsEmpty())
	{
		return Messages;
	}

	TArray<FCalyxChatMessage> Visible;
	Visible.Reserve(Messages.Num());
	for (const FCalyxChatMessage& Msg : Messages)
	{
		if (!IsMuted(Msg.SenderGuestId, SelfGuestId))
		{
			Visible.Add(Msg);
		}
	}
	return Visible;
}

bool FCalyxClientChatStore::ToggleMuted(const FString& TargetGuestId, const FString& SelfGuestId)
{
	if (TargetGuestId.IsEmpty() || (!SelfGuestId.IsEmpty() && TargetGuestId == SelfGuestId))
	{
		return false;
	}

	if (MutedGuestIds.Contains(TargetGuestId))
	{
		MutedGuestIds.Remove(TargetGuestId);
		return false;
	}

	MutedGuestIds.Add(TargetGuestId);
	return true;
}

bool FCalyxClientChatStore::IsMuted(const FString& TargetGuestId, const FString& SelfGuestId) const
{
	if (TargetGuestId.IsEmpty() || (!SelfGuestId.IsEmpty() && TargetGuestId == SelfGuestId))
	{
		return false;
	}
	return MutedGuestIds.Contains(TargetGuestId);
}

void FCalyxClientChatStore::RestoreClientState(const TSet<FString>& InMutedIds, const TArray<FCalyxChatMessage>& InHistory, const FString& SelfGuestId)
{
	MutedGuestIds.Reset();
	for (const FString& Id : InMutedIds)
	{
		if (!Id.IsEmpty() && (SelfGuestId.IsEmpty() || Id != SelfGuestId))
		{
			MutedGuestIds.Add(Id);
		}
	}

	Messages.Reset();
	const int32 StartIdx = FMath::Max(0, InHistory.Num() - CalyxSocial::MaxChatHistory);
	Messages.Reserve(InHistory.Num() - StartIdx);
	for (int32 i = StartIdx; i < InHistory.Num(); ++i)
	{
		Messages.Add(InHistory[i]);
	}
}

// ---------------------------------------------------------------- pure social helpers

namespace CalyxSocial
{
	bool HasDisallowedText(FStringView Text)
	{
		const int32 Len = Text.Len();
		for (int32 i = 0; i < Len; ++i)
		{
			const uint32 Code = static_cast<uint32>(Text[i]);
			if (IsDisallowedCodeUnit(Code))
			{
				return true;
			}
			// Reject lone UTF-16 surrogates while permitting valid surrogate pairs.
			if (Code >= 0xD800 && Code <= 0xDBFF)
			{
				if (i + 1 >= Len)
				{
					return true;
				}
				const uint32 Low = static_cast<uint32>(Text[i + 1]);
				if (Low < 0xDC00 || Low > 0xDFFF)
				{
					return true;
				}
				++i;
			}
			else if (Code >= 0xDC00 && Code <= 0xDFFF)
			{
				return true;
			}
		}
		return false;
	}

	FString SanitizeGuestName(FStringView Raw)
	{
		FString Out;
		SanitizeSingleLine(Raw, MaxGuestNameLength, Out);
		return Out;
	}

	bool ValidateExactInviteTargetName(FStringView Raw, FString& OutTrimmedName)
	{
		OutTrimmedName.Reset();
		if (Raw.IsEmpty() || HasDisallowedText(Raw))
		{
			return false;
		}
		const FStringView Trimmed = TrimSpaceSeparators(Raw);
		if (Trimmed.IsEmpty() || Trimmed.Len() > MaxGuestNameLength)
		{
			return false;
		}
		// Preserve exact internal spaces (including single spaces in names like "Sunreach Ridge" or "Tala 2")
		// without collapsing mismatched double spaces into an unintended name.
		OutTrimmedName = FString(Trimmed);
		return true;
	}

	bool ValidateOptionalPartyLabel(FStringView Raw, FString& OutSanitized)
	{
		OutSanitized.Reset();
		if (Raw.IsEmpty())
		{
			return true;
		}
		if (HasDisallowedText(Raw))
		{
			return false;
		}
		if (TrimSpaceSeparators(Raw).IsEmpty())
		{
			return true;
		}
		return SanitizeSingleLine(Raw, MaxPartyLabelLength, OutSanitized);
	}

	FString SanitizeChatText(FStringView Raw)
	{
		FString Out;
		SanitizeSingleLine(Raw, MaxChatTextLength, Out);
		return Out;
	}

	FString NormalizePartyKey(FStringView PartyLabel)
	{
		FString Clean;
		if (!SanitizeSingleLine(PartyLabel, MaxPartyLabelLength, Clean))
		{
			return FString();
		}
		return Clean.ToLower();
	}

	FString AllocateUniqueGuestName(FStringView BaseName, const TArray<FString>& ExistingNames)
	{
		FString CleanBase = SanitizeGuestName(BaseName);
		if (CleanBase.IsEmpty())
		{
			CleanBase = DefaultGuestBaseName;
		}

		TSet<FString> Taken;
		Taken.Reserve(ExistingNames.Num());
		for (const FString& Name : ExistingNames)
		{
			if (!Name.IsEmpty())
			{
				Taken.Add(Name.ToLower());
			}
		}

		if (!Taken.Contains(CleanBase.ToLower()))
		{
			return CleanBase;
		}

		for (int32 Number = 2; Number < 10000; ++Number)
		{
			const FString Suffix = FString::Printf(TEXT(" %d"), Number);
			const int32 MaxStemLen = FMath::Max(1, MaxGuestNameLength - Suffix.Len());
			int32 StemLen = FMath::Min(CleanBase.Len(), MaxStemLen);

			// Never split a UTF-16 surrogate pair at the truncation boundary.
			if (StemLen > 1 && StemLen < CleanBase.Len())
			{
				const uint32 LastCode = static_cast<uint32>(CleanBase[StemLen - 1]);
				if (LastCode >= 0xD800 && LastCode <= 0xDBFF)
				{
					--StemLen;
				}
			}

			FString Stem = CleanBase.Left(StemLen);
			while (!Stem.IsEmpty() && IsUnicodeSpaceSeparator(Stem[Stem.Len() - 1]))
			{
				Stem.LeftChopInline(1, EAllowShrinking::No);
			}
			if (Stem.IsEmpty())
			{
				Stem = TEXT("S");
			}

			const FString Candidate = Stem + Suffix;
			if (!Taken.Contains(Candidate.ToLower()))
			{
				return Candidate;
			}
		}

		return FString::Printf(TEXT("Seeker %s"), *FGuid::NewGuid().ToString(EGuidFormats::DigitsLower).Left(8));
	}

	FString GenerateOpaqueGuestId()
	{
		return FString::Printf(TEXT("g_%s"), *FGuid::NewGuid().ToString(EGuidFormats::DigitsLower).Left(16));
	}

	bool IsValidGuestId(FStringView GuestId)
	{
		if (GuestId.IsEmpty() || GuestId.Len() > 64 || HasDisallowedText(GuestId))
		{
			return false;
		}
		for (int32 i = 0; i < GuestId.Len(); ++i)
		{
			if (IsUnicodeSpaceSeparator(GuestId[i]))
			{
				return false;
			}
		}
		return true;
	}

	FCalyxParsedChatCommand ParseChatCommand(FStringView RawInput, ECalyxChatChannel DefaultChannel, FStringView CurrentPartyLabel)
	{
		FCalyxParsedChatCommand Result;
		Result.Channel = DefaultChannel;

		if (HasDisallowedText(RawInput))
		{
			Result.Kind = ECalyxChatParseKind::Error;
			Result.NoticeKind = ECalyxSocialNoticeKind::ValidationError;
			Result.Text = TEXT("Use single-line plain text without control characters.");
			return Result;
		}

		const FStringView Trimmed = TrimSpaceSeparators(RawInput);
		if (Trimmed.IsEmpty())
		{
			Result.Kind = ECalyxChatParseKind::Empty;
			return Result;
		}

		const bool bHasParty = !NormalizePartyKey(CurrentPartyLabel).IsEmpty();

		if (Trimmed[0] == TEXT('/'))
		{
			int32 CmdEnd = 1;
			while (CmdEnd < Trimmed.Len() && IsAsciiAlpha(Trimmed[CmdEnd]))
			{
				++CmdEnd;
			}

			const bool bValidBoundary = (CmdEnd > 1) && (CmdEnd == Trimmed.Len() || IsUnicodeSpaceSeparator(Trimmed[CmdEnd]));
			if (!bValidBoundary)
			{
				Result.Kind = ECalyxChatParseKind::Error;
				Result.NoticeKind = ECalyxSocialNoticeKind::ValidationError;
				Result.Text = TEXT("Use /say, /party, /invite, /accept, /decline, or /leave.");
				return Result;
			}

			const FStringView Command = Trimmed.Mid(1, CmdEnd - 1);
			const FStringView Remainder = TrimSpaceSeparators(Trimmed.Mid(CmdEnd));

			if (Command.Equals(TEXTVIEW("say"), ESearchCase::IgnoreCase))
			{
				Result.Channel = ECalyxChatChannel::Say;
				if (Remainder.IsEmpty())
				{
					Result.Kind = ECalyxChatParseKind::SwitchChannel;
					return Result;
				}
				const FString Clean = SanitizeChatText(Remainder);
				if (Clean.IsEmpty())
				{
					Result.Kind = ECalyxChatParseKind::Error;
					Result.NoticeKind = ECalyxSocialNoticeKind::ValidationError;
					Result.Text = FString::Printf(TEXT("Messages are limited to %d characters."), MaxChatTextLength);
					return Result;
				}
				Result.Kind = ECalyxChatParseKind::Send;
				Result.Text = Clean;
				return Result;
			}

			if (Command.Equals(TEXTVIEW("party"), ESearchCase::IgnoreCase))
			{
				if (!bHasParty)
				{
					Result.Kind = ECalyxChatParseKind::Error;
					Result.NoticeKind = ECalyxSocialNoticeKind::PartyRequired;
					Result.Text = TEXT("Not in a party. Join a party to use /party chat.");
					return Result;
				}
				Result.Channel = ECalyxChatChannel::Party;
				if (Remainder.IsEmpty())
				{
					Result.Kind = ECalyxChatParseKind::SwitchChannel;
					return Result;
				}
				const FString Clean = SanitizeChatText(Remainder);
				if (Clean.IsEmpty())
				{
					Result.Kind = ECalyxChatParseKind::Error;
					Result.NoticeKind = ECalyxSocialNoticeKind::ValidationError;
					Result.Text = FString::Printf(TEXT("Messages are limited to %d characters."), MaxChatTextLength);
					return Result;
				}
				Result.Kind = ECalyxChatParseKind::Send;
				Result.Text = Clean;
				return Result;
			}

			if (Command.Equals(TEXTVIEW("invite"), ESearchCase::IgnoreCase))
			{
				if (Remainder.IsEmpty())
				{
					Result.Kind = ECalyxChatParseKind::Error;
					Result.NoticeKind = ECalyxSocialNoticeKind::ValidationError;
					Result.Text = TEXT("Usage: /invite <player name>");
					return Result;
				}
				FString TargetName;
				if (!ValidateExactInviteTargetName(Remainder, TargetName))
				{
					Result.Kind = ECalyxChatParseKind::Error;
					Result.NoticeKind = ECalyxSocialNoticeKind::ValidationError;
					Result.Text = FString::Printf(TEXT("Player name must be 1-%d single-line characters."), MaxGuestNameLength);
					return Result;
				}
				Result.Kind = ECalyxChatParseKind::Invite;
				Result.Text = MoveTemp(TargetName);
				return Result;
			}

			if (Command.Equals(TEXTVIEW("accept"), ESearchCase::IgnoreCase))
			{
				if (!Remainder.IsEmpty())
				{
					Result.Kind = ECalyxChatParseKind::Error;
					Result.NoticeKind = ECalyxSocialNoticeKind::ValidationError;
					Result.Text = TEXT("Usage: /accept");
					return Result;
				}
				Result.Kind = ECalyxChatParseKind::AcceptInvite;
				return Result;
			}

			if (Command.Equals(TEXTVIEW("decline"), ESearchCase::IgnoreCase))
			{
				if (!Remainder.IsEmpty())
				{
					Result.Kind = ECalyxChatParseKind::Error;
					Result.NoticeKind = ECalyxSocialNoticeKind::ValidationError;
					Result.Text = TEXT("Usage: /decline");
					return Result;
				}
				Result.Kind = ECalyxChatParseKind::DeclineInvite;
				return Result;
			}

			if (Command.Equals(TEXTVIEW("leave"), ESearchCase::IgnoreCase))
			{
				if (!Remainder.IsEmpty())
				{
					Result.Kind = ECalyxChatParseKind::Error;
					Result.NoticeKind = ECalyxSocialNoticeKind::ValidationError;
					Result.Text = TEXT("Usage: /leave");
					return Result;
				}
				Result.Kind = ECalyxChatParseKind::LeaveParty;
				return Result;
			}

			Result.Kind = ECalyxChatParseKind::Error;
			Result.NoticeKind = ECalyxSocialNoticeKind::ValidationError;
			Result.Text = TEXT("Unknown command. Use /say, /party, /invite, /accept, /decline, or /leave.");
			return Result;
		}

		if (DefaultChannel == ECalyxChatChannel::Party && !bHasParty)
		{
			Result.Kind = ECalyxChatParseKind::Error;
			Result.NoticeKind = ECalyxSocialNoticeKind::PartyRequired;
			Result.Text = TEXT("Not in a party. Switch to /say or join a party.");
			return Result;
		}

		const FString Clean = SanitizeChatText(Trimmed);
		if (Clean.IsEmpty())
		{
			Result.Kind = ECalyxChatParseKind::Error;
			Result.NoticeKind = ECalyxSocialNoticeKind::ValidationError;
			Result.Text = FString::Printf(TEXT("Messages are limited to %d characters."), MaxChatTextLength);
			return Result;
		}

		Result.Kind = ECalyxChatParseKind::Send;
		Result.Channel = DefaultChannel;
		Result.Text = Clean;
		return Result;
	}

	bool ShouldDeliverChatMessage(ECalyxChatChannel Channel, FStringView SenderPartyKey, FStringView RecipientPartyKey, bool bRecipientAway, bool bRecipientInactive)
	{
		return ShouldDeliverChatMessage(
			Channel,
			/*bSenderInInvitedParty=*/false,
			/*SenderInvitedPartyId=*/0,
			SenderPartyKey,
			/*bRecipientInInvitedParty=*/false,
			/*RecipientInvitedPartyId=*/0,
			RecipientPartyKey,
			bRecipientAway,
			bRecipientInactive);
	}

	bool ShouldDeliverChatMessage(
		ECalyxChatChannel Channel,
		bool bSenderInInvitedParty,
		uint32 SenderInvitedPartyId,
		FStringView SenderOpenPartyKey,
		bool bRecipientInInvitedParty,
		uint32 RecipientInvitedPartyId,
		FStringView RecipientOpenPartyKey,
		bool bRecipientAway,
		bool bRecipientInactive)
	{
		if (bRecipientAway || bRecipientInactive)
		{
			return false;
		}
		if (Channel == ECalyxChatChannel::Say)
		{
			return true;
		}
		if (Channel == ECalyxChatChannel::Party)
		{
			// Invited party channels are strictly isolated from manual open tags and from other invited parties.
			if (bSenderInInvitedParty || bRecipientInInvitedParty)
			{
				return bSenderInInvitedParty
					&& bRecipientInInvitedParty
					&& SenderInvitedPartyId != 0
					&& SenderInvitedPartyId == RecipientInvitedPartyId;
			}
			return !SenderOpenPartyKey.IsEmpty()
				&& !RecipientOpenPartyKey.IsEmpty()
				&& SenderOpenPartyKey.Equals(RecipientOpenPartyKey, ESearchCase::IgnoreCase);
		}
		return false;
	}

	void SortRosterEntries(TArray<FCalyxRosterEntry>& InOutEntries)
	{
		InOutEntries.Sort([](const FCalyxRosterEntry& A, const FCalyxRosterEntry& B)
		{
			if (A.bIsSelf != B.bIsSelf)
			{
				return A.bIsSelf;
			}
			if (A.bAway != B.bAway)
			{
				return !A.bAway;
			}
			const int32 NameCmp = A.DisplayName.Compare(B.DisplayName, ESearchCase::IgnoreCase);
			if (NameCmp != 0)
			{
				return NameCmp < 0;
			}
			return A.GuestId.Compare(B.GuestId, ESearchCase::CaseSensitive) < 0;
		});
	}
}

// ---------------------------------------------------------------- ACalyxPlayerState

ACalyxPlayerState::ACalyxPlayerState()
{
	PrimaryActorTick.bCanEverTick = false;
	bUseCustomPlayerNames = true;
	SetShouldUpdateReplicatedPing(false);
}

void ACalyxPlayerState::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (HasAuthority())
	{
		if (const UWorld* World = GetWorld(); World && World->IsGameWorld())
		{
			ServerEnsureDefaultGuestIdentity();
		}
	}
}

void ACalyxPlayerState::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		ServerEnsureDefaultGuestIdentity();
	}
}

void ACalyxPlayerState::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HasAuthority() && !GuestId.IsEmpty())
	{
		const UWorld* World = GetWorld();
		const bool bWorldTearingDown = !World
			|| World->bIsTearingDown
			|| EndPlayReason == EEndPlayReason::EndPlayInEditor
			|| EndPlayReason == EEndPlayReason::Quit
			|| EndPlayReason == EEndPlayReason::LevelTransition;

		// Preserve server party/invite state when this PlayerState was superseded by a restored/copied one
		// (e.g. 12s reconnect in AdmitGuest or SeamlessTravel CopyProperties).
		if (!bWorldTearingDown && !HasOtherLivePlayerStateWithGuestId(GuestId))
		{
			if (UCalyxPartySubsystem* PartySys = World->GetSubsystem<UCalyxPartySubsystem>())
			{
				PartySys->ServerHandleGuestDeparted(GuestId, GuestDisplayName);
			}
		}
	}

	Super::EndPlay(EndPlayReason);
}

void ACalyxPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACalyxPlayerState, GuestId);
	DOREPLIFETIME(ACalyxPlayerState, GuestDisplayName);
	DOREPLIFETIME(ACalyxPlayerState, PartyLabel);
	DOREPLIFETIME(ACalyxPlayerState, bAway);
	DOREPLIFETIME(ACalyxPlayerState, bInInvitedParty);

	// Private party membership and pending invite metadata replicate strictly to the owning player.
	DOREPLIFETIME_CONDITION(ACalyxPlayerState, PartyMemberGuestIds, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ACalyxPlayerState, PendingInviteSenderGuestId, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ACalyxPlayerState, PendingInviteSenderDisplayName, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ACalyxPlayerState, PendingInviteExpiresAtServerTime, COND_OwnerOnly);
}

FString ACalyxPlayerState::GetPlayerNameCustom() const
{
	return GuestDisplayName.IsEmpty() ? Super::GetPlayerNameCustom() : GuestDisplayName;
}

void ACalyxPlayerState::OnReactivated()
{
	Super::OnReactivated();
	if (HasAuthority())
	{
		ServerSetAway(false);
	}
}

void ACalyxPlayerState::CopyProperties(APlayerState* PlayerState)
{
	Super::CopyProperties(PlayerState);
	if (ACalyxPlayerState* Dest = Cast<ACalyxPlayerState>(PlayerState))
	{
		Dest->GuestId = GuestId;
		Dest->GuestDisplayName = GuestDisplayName;
		Dest->PartyLabel = PartyLabel;
		Dest->bAway = bAway;
		Dest->bInInvitedParty = bInInvitedParty;
		Dest->ServerInvitedPartyId = ServerInvitedPartyId;
		Dest->PartyMemberGuestIds = PartyMemberGuestIds;
		Dest->PendingInviteSenderGuestId = PendingInviteSenderGuestId;
		Dest->PendingInviteSenderDisplayName = PendingInviteSenderDisplayName;
		Dest->PendingInviteExpiresAtServerTime = PendingInviteExpiresAtServerTime;
		Dest->ChatRateLimiter = ChatRateLimiter;
		Dest->ProfileRateLimiter = ProfileRateLimiter;
		Dest->PartyActionRateLimiter = PartyActionRateLimiter;
		if (!GuestDisplayName.IsEmpty())
		{
			Dest->SetPlayerNameInternal(GuestDisplayName);
		}
	}
}

void ACalyxPlayerState::OverrideWith(APlayerState* PlayerState)
{
	Super::OverrideWith(PlayerState);
	if (const ACalyxPlayerState* Old = Cast<ACalyxPlayerState>(PlayerState))
	{
		GuestId = Old->GuestId;
		GuestDisplayName = Old->GuestDisplayName;
		PartyLabel = Old->PartyLabel;
		bAway = Old->bAway;
		bInInvitedParty = Old->bInInvitedParty;
		ServerInvitedPartyId = Old->ServerInvitedPartyId;
		PartyMemberGuestIds = Old->PartyMemberGuestIds;
		PendingInviteSenderGuestId = Old->PendingInviteSenderGuestId;
		PendingInviteSenderDisplayName = Old->PendingInviteSenderDisplayName;
		PendingInviteExpiresAtServerTime = Old->PendingInviteExpiresAtServerTime;
		ChatRateLimiter = Old->ChatRateLimiter;
		ProfileRateLimiter = Old->ProfileRateLimiter;
		PartyActionRateLimiter = Old->PartyActionRateLimiter;
		if (!GuestDisplayName.IsEmpty())
		{
			SetPlayerNameInternal(GuestDisplayName);
		}
		ForceNetUpdate();
	}
}

void ACalyxPlayerState::OnRep_SocialState()
{
	if (!GuestDisplayName.IsEmpty())
	{
		SetPlayerNameInternal(GuestDisplayName);
	}
}

bool ACalyxPlayerState::IsInParty() const
{
	return bInInvitedParty || !CalyxSocial::NormalizePartyKey(PartyLabel).IsEmpty();
}

bool ACalyxPlayerState::IsInSameParty(const ACalyxPlayerState* Other) const
{
	if (!IsValid(Other))
	{
		return false;
	}
	if (Other == this || (!GuestId.IsEmpty() && GuestId == Other->GuestId))
	{
		return IsInParty();
	}

	if (bInInvitedParty || Other->bInInvitedParty)
	{
		if (!bInInvitedParty || !Other->bInInvitedParty || GuestId.IsEmpty() || Other->GuestId.IsEmpty())
		{
			return false;
		}

		if (HasAuthority())
		{
			if (const UWorld* World = GetWorld())
			{
				if (const UCalyxPartySubsystem* PartySys = World->GetSubsystem<UCalyxPartySubsystem>())
				{
					return PartySys->AreInSameInvitedParty(GuestId, Other->GuestId);
				}
			}
			return ServerInvitedPartyId != 0 && ServerInvitedPartyId == Other->ServerInvitedPartyId;
		}

		if (PartyMemberGuestIds.Num() > 0)
		{
			return PartyMemberGuestIds.Contains(Other->GuestId);
		}
		if (Other->PartyMemberGuestIds.Num() > 0)
		{
			return Other->PartyMemberGuestIds.Contains(GuestId);
		}
		return false;
	}

	const FString SelfKey = CalyxSocial::NormalizePartyKey(PartyLabel);
	const FString OtherKey = CalyxSocial::NormalizePartyKey(Other->PartyLabel);
	return !SelfKey.IsEmpty() && SelfKey == OtherKey;
}

bool ACalyxPlayerState::IsInSamePartyWithGuest(const FString& OtherGuestId) const
{
	if (OtherGuestId.IsEmpty())
	{
		return false;
	}
	if (!GuestId.IsEmpty() && GuestId == OtherGuestId)
	{
		return IsInParty();
	}

	if (bInInvitedParty)
	{
		if (HasAuthority())
		{
			if (const UWorld* World = GetWorld())
			{
				if (const UCalyxPartySubsystem* PartySys = World->GetSubsystem<UCalyxPartySubsystem>())
				{
					return PartySys->AreInSameInvitedParty(GuestId, OtherGuestId);
				}
			}
		}
		return PartyMemberGuestIds.Contains(OtherGuestId);
	}

	const FString SelfKey = CalyxSocial::NormalizePartyKey(PartyLabel);
	if (SelfKey.IsEmpty())
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState)
	{
		return false;
	}

	for (const TObjectPtr<APlayerState>& RawState : GameState->PlayerArray)
	{
		const ACalyxPlayerState* Other = Cast<ACalyxPlayerState>(RawState.Get());
		if (IsValid(Other) && !Other->IsActorBeingDestroyed() && Other->GuestId == OtherGuestId)
		{
			if (!Other->bInInvitedParty && CalyxSocial::NormalizePartyKey(Other->PartyLabel) == SelfKey)
			{
				return true;
			}
		}
	}
	return false;
}

TArray<FString> ACalyxPlayerState::GetPartyMemberGuestIds() const
{
	if (!IsInParty())
	{
		return {};
	}

	if (bInInvitedParty)
	{
		if (HasAuthority())
		{
			if (const UWorld* World = GetWorld())
			{
				if (const UCalyxPartySubsystem* PartySys = World->GetSubsystem<UCalyxPartySubsystem>())
				{
					return PartySys->GetPartyMembersForGuest(GuestId);
				}
			}
		}
		return PartyMemberGuestIds;
	}

	TArray<FString> Members;
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState)
	{
		if (!GuestId.IsEmpty())
		{
			Members.Add(GuestId);
		}
		return Members;
	}

	TSet<FString> Seen;
	for (const TObjectPtr<APlayerState>& RawState : GameState->PlayerArray)
	{
		const ACalyxPlayerState* PS = Cast<ACalyxPlayerState>(RawState.Get());
		if (!IsValid(PS) || PS->IsActorBeingDestroyed() || PS->GuestId.IsEmpty())
		{
			continue;
		}
		if (IsInSameParty(PS) && !Seen.Contains(PS->GuestId))
		{
			Seen.Add(PS->GuestId);
			Members.Add(PS->GuestId);
		}
	}
	return Members;
}

TArray<ACalyxPlayerState*> ACalyxPlayerState::GetPartyMemberStates() const
{
	TArray<ACalyxPlayerState*> Members;
	if (!IsInParty())
	{
		return Members;
	}

	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState)
	{
		return Members;
	}

	TMap<FString, int32> IndexByGuestId;
	for (const TObjectPtr<APlayerState>& RawState : GameState->PlayerArray)
	{
		ACalyxPlayerState* PS = Cast<ACalyxPlayerState>(RawState.Get());
		if (!IsValid(PS) || PS->IsActorBeingDestroyed() || PS->GuestId.IsEmpty() || !IsInSameParty(PS))
		{
			continue;
		}

		const bool bNewAway = PS->bAway || PS->IsInactive();
		if (const int32* ExistingIdx = IndexByGuestId.Find(PS->GuestId))
		{
			const ACalyxPlayerState* Existing = Members[*ExistingIdx];
			const bool bExistingAway = Existing->bAway || Existing->IsInactive();
			if ((bExistingAway && !bNewAway) || PS == this)
			{
				Members[*ExistingIdx] = PS;
			}
			continue;
		}

		IndexByGuestId.Add(PS->GuestId, Members.Add(PS));
	}

	Members.Sort([this](const ACalyxPlayerState& A, const ACalyxPlayerState& B)
	{
		const bool bAIsSelf = (&A == this) || (!GuestId.IsEmpty() && A.GuestId == GuestId);
		const bool bBIsSelf = (&B == this) || (!GuestId.IsEmpty() && B.GuestId == GuestId);
		if (bAIsSelf != bBIsSelf)
		{
			return bAIsSelf;
		}
		const bool bAAway = A.bAway || A.IsInactive();
		const bool bBAway = B.bAway || B.IsInactive();
		if (bAAway != bBAway)
		{
			return !bAAway;
		}
		const int32 NameCmp = A.GuestDisplayName.Compare(B.GuestDisplayName, ESearchCase::IgnoreCase);
		if (NameCmp != 0)
		{
			return NameCmp < 0;
		}
		return A.GuestId.Compare(B.GuestId, ESearchCase::CaseSensitive) < 0;
	});

	return Members;
}

bool ACalyxPlayerState::HasPendingPartyInvite() const
{
	if (PendingInviteSenderGuestId.IsEmpty())
	{
		return false;
	}
	if (PendingInviteExpiresAtServerTime > 0.0 && GetServerSocialClockSeconds() >= PendingInviteExpiresAtServerTime)
	{
		return false;
	}
	return true;
}

FString ACalyxPlayerState::GetPendingInviteSenderGuestId() const
{
	return HasPendingPartyInvite() ? PendingInviteSenderGuestId : FString();
}

FString ACalyxPlayerState::GetPendingInviteSenderDisplayName() const
{
	return HasPendingPartyInvite() ? PendingInviteSenderDisplayName : FString();
}

double ACalyxPlayerState::GetPendingInviteRemainingSeconds() const
{
	if (!HasPendingPartyInvite() || PendingInviteExpiresAtServerTime <= 0.0)
	{
		return 0.0;
	}
	return FMath::Max(0.0, PendingInviteExpiresAtServerTime - GetServerSocialClockSeconds());
}

void ACalyxPlayerState::ServerEnsureDefaultGuestIdentity()
{
	if (!HasAuthority())
	{
		return;
	}

	bool bChanged = false;

	if (GuestId.IsEmpty())
	{
		const UWorld* World = GetWorld();
		const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;

		FString CandidateId;
		for (int32 Attempt = 0; Attempt < 8; ++Attempt)
		{
			CandidateId = CalyxSocial::GenerateOpaqueGuestId();
			bool bDuplicate = false;
			if (GameState)
			{
				for (const TObjectPtr<APlayerState>& RawState : GameState->PlayerArray)
				{
					const ACalyxPlayerState* Other = Cast<ACalyxPlayerState>(RawState.Get());
					if (Other && Other != this && Other->GuestId == CandidateId)
					{
						bDuplicate = true;
						break;
					}
				}
			}
			if (!bDuplicate)
			{
				break;
			}
		}

		GuestId = MoveTemp(CandidateId);
		bChanged = true;
	}

	if (GuestDisplayName.IsEmpty())
	{
		TArray<FString> OtherNames;
		GatherOtherGuestNames(GuestId, OtherNames);
		GuestDisplayName = CalyxSocial::AllocateUniqueGuestName(CalyxSocial::DefaultGuestBaseName, OtherNames);
		SetPlayerNameInternal(GuestDisplayName);
		bChanged = true;
	}

	if (bChanged)
	{
		ForceNetUpdate();
	}
}

void ACalyxPlayerState::GatherOtherGuestNames(const FString& ExcludeGuestId, TArray<FString>& OutNames) const
{
	OutNames.Reset();
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState)
	{
		return;
	}

	OutNames.Reserve(GameState->PlayerArray.Num());
	for (const TObjectPtr<APlayerState>& RawState : GameState->PlayerArray)
	{
		const ACalyxPlayerState* Other = Cast<ACalyxPlayerState>(RawState.Get());
		if (!IsValid(Other) || Other == this)
		{
			continue;
		}
		if (!ExcludeGuestId.IsEmpty() && Other->GuestId == ExcludeGuestId)
		{
			continue;
		}
		if (!Other->GuestDisplayName.IsEmpty())
		{
			OutNames.Add(Other->GuestDisplayName);
		}
	}
}

bool ACalyxPlayerState::HasOtherLivePlayerStateWithGuestId(const FString& InGuestId) const
{
	if (InGuestId.IsEmpty())
	{
		return false;
	}
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState)
	{
		return false;
	}
	for (const TObjectPtr<APlayerState>& RawState : GameState->PlayerArray)
	{
		const ACalyxPlayerState* Other = Cast<ACalyxPlayerState>(RawState.Get());
		if (IsValid(Other) && Other != this && !Other->IsActorBeingDestroyed() && Other->GuestId == InGuestId)
		{
			return true;
		}
	}
	return false;
}

bool ACalyxPlayerState::CanReceiveClientRpc() const
{
	const APlayerController* PC = GetPlayerController();
	return IsValid(PC) && (PC->IsLocalController() || PC->GetNetConnection() != nullptr);
}

double ACalyxPlayerState::GetSocialClockSeconds() const
{
	if (const UWorld* World = GetWorld())
	{
		return World->GetTimeSeconds();
	}
	return FPlatformTime::Seconds();
}

double ACalyxPlayerState::GetServerSocialClockSeconds() const
{
	if (const UWorld* World = GetWorld())
	{
		if (const AGameStateBase* GS = World->GetGameState())
		{
			return GS->GetServerWorldTimeSeconds();
		}
		return World->GetTimeSeconds();
	}
	return FPlatformTime::Seconds();
}

void ACalyxPlayerState::PushLocalNotice(ECalyxSocialNoticeKind Kind, const FString& Message)
{
	const FString Clean = CalyxSocial::SanitizeChatText(Message);
	if (Clean.IsEmpty())
	{
		return;
	}

	FCalyxSocialNotice Notice;
	Notice.NoticeId = AllocateSequenceId(GNextSocialNoticeId);
	Notice.Kind = Kind;
	Notice.Message = Clean;
	Notice.ServerTimeSeconds = GetSocialClockSeconds();
	ClientChatStore.PushNotice(Notice);
}

bool ACalyxPlayerState::TryConsumePartyActionRateLimit()
{
	const double Now = GetSocialClockSeconds();
	if (!PartyActionRateLimiter.TryConsume(Now, CalyxParty::PartyActionRateMaxRequests, CalyxParty::PartyActionRateWindowSeconds))
	{
		ServerSendNotice(ECalyxSocialNoticeKind::RateLimited, TEXT("You are using party commands too quickly. Please wait a moment."));
		return false;
	}
	return true;
}

void ACalyxPlayerState::ServerApplyPartyState(
	bool bNewInInvitedParty,
	uint32 NewServerInvitedPartyId,
	const FString& NewInvitedPartyLabel,
	const TArray<FString>& NewPartyMemberGuestIds,
	const FString& NewPendingSenderGuestId,
	const FString& NewPendingSenderDisplayName,
	double NewPendingExpiresAtServerTime)
{
	if (!HasAuthority())
	{
		return;
	}

	bool bChanged = false;

	if (bNewInInvitedParty)
	{
		const FString EffectiveLabel = NewInvitedPartyLabel.IsEmpty()
			? FString(CalyxParty::DefaultInvitedPartyLabel)
			: NewInvitedPartyLabel;

		if (!bInInvitedParty)
		{
			bInInvitedParty = true;
			bChanged = true;
		}
		ServerInvitedPartyId = NewServerInvitedPartyId;
		if (!PartyLabel.Equals(EffectiveLabel, ESearchCase::CaseSensitive))
		{
			PartyLabel = EffectiveLabel;
			bChanged = true;
		}
		if (PartyMemberGuestIds != NewPartyMemberGuestIds)
		{
			PartyMemberGuestIds = NewPartyMemberGuestIds;
			bChanged = true;
		}
	}
	else
	{
		// Only clear PartyLabel when transitioning OUT of an invited party; preserve manual open tags otherwise.
		if (bInInvitedParty)
		{
			bInInvitedParty = false;
			if (!PartyLabel.IsEmpty())
			{
				PartyLabel.Reset();
			}
			bChanged = true;
		}
		ServerInvitedPartyId = 0;
		if (!PartyMemberGuestIds.IsEmpty())
		{
			PartyMemberGuestIds.Reset();
			bChanged = true;
		}
	}

	if (!PendingInviteSenderGuestId.Equals(NewPendingSenderGuestId, ESearchCase::CaseSensitive))
	{
		PendingInviteSenderGuestId = NewPendingSenderGuestId;
		bChanged = true;
	}
	if (!PendingInviteSenderDisplayName.Equals(NewPendingSenderDisplayName, ESearchCase::CaseSensitive))
	{
		PendingInviteSenderDisplayName = NewPendingSenderDisplayName;
		bChanged = true;
	}
	if (!FMath::IsNearlyEqual(PendingInviteExpiresAtServerTime, NewPendingExpiresAtServerTime, 1e-4))
	{
		PendingInviteExpiresAtServerTime = NewPendingExpiresAtServerTime;
		bChanged = true;
	}

	if (bChanged)
	{
		ForceNetUpdate();
	}
}

bool ACalyxPlayerState::HasSavedName() const
{
	const ACalyxCharacter* Player = Cast<ACalyxCharacter>(GetPawn());
	return Player && Player->Profile && Player->Profile->Enabled();
}

void ACalyxPlayerState::ServerSetProfileName(const FString& Name)
{
	if (!HasAuthority()) return;
	ServerEnsureDefaultGuestIdentity();
	TArray<FString> Used;
	GatherOtherGuestNames(GuestId, Used);
	const FString Base = CalyxSocial::SanitizeGuestName(Name);
	const FString Resolved = CalyxSocial::AllocateUniqueGuestName(
		Base.IsEmpty() ? FString(CalyxSocial::DefaultGuestBaseName) : Base, Used);
	if (Resolved.Equals(GuestDisplayName, ESearchCase::CaseSensitive)) return;
	GuestDisplayName = Resolved;
	SetPlayerNameInternal(GuestDisplayName);
	if (UCalyxPartySubsystem* Groups = GetWorld()->GetSubsystem<UCalyxPartySubsystem>())
		Groups->ServerHandleGuestRenamed(*this);
	ForceNetUpdate();
}

void ACalyxPlayerState::ServerRequestGuestProfile_Implementation(const FString& RequestedDisplayName, const FString& RequestedPartyLabel)
{
	if (!HasAuthority() || bAway || IsInactive())
	{
		return;
	}

	ServerEnsureDefaultGuestIdentity();

	FString DesiredBaseName;
	const bool bHasNameRequest = !RequestedDisplayName.IsEmpty() && !HasSavedName();
	if (bHasNameRequest)
	{
		DesiredBaseName = CalyxSocial::SanitizeGuestName(RequestedDisplayName);
		if (DesiredBaseName.IsEmpty())
		{
			ServerSendNotice(ECalyxSocialNoticeKind::ValidationError, TEXT("Guest name must be 1-20 single-line characters."));
			return;
		}
	}

	FString SanitizedParty;
	if (!CalyxSocial::ValidateOptionalPartyLabel(RequestedPartyLabel, SanitizedParty))
	{
		ServerSendNotice(ECalyxSocialNoticeKind::ValidationError, TEXT("Party label must be 1-20 single-line characters."));
		return;
	}

	FString ResolvedName = GuestDisplayName;
	if (bHasNameRequest)
	{
		TArray<FString> OtherNames;
		GatherOtherGuestNames(GuestId, OtherNames);
		ResolvedName = CalyxSocial::AllocateUniqueGuestName(DesiredBaseName, OtherNames);
	}

	const bool bNameChanged = !ResolvedName.Equals(GuestDisplayName, ESearchCase::CaseSensitive);
	const bool bPartyChanged = !SanitizedParty.Equals(PartyLabel, ESearchCase::CaseSensitive);

	// Idempotent no-op when resolved identity and party are already active.
	if (!bNameChanged && !bPartyChanged)
	{
		return;
	}

	const double Now = GetSocialClockSeconds();
	if (!ProfileRateLimiter.TryConsume(Now, CalyxSocial::ProfileRateMaxRequests, CalyxSocial::ProfileRateWindowSeconds))
	{
		ServerSendNotice(ECalyxSocialNoticeKind::RateLimited, TEXT("You are updating your guest profile too quickly. Please wait a moment."));
		return;
	}

	if (bNameChanged)
	{
		GuestDisplayName = MoveTemp(ResolvedName);
		SetPlayerNameInternal(GuestDisplayName);
	}

	UCalyxPartySubsystem* PartySys = GetWorld() ? GetWorld()->GetSubsystem<UCalyxPartySubsystem>() : nullptr;

	if (bPartyChanged)
	{
		// Changing or clearing PartyLabel while in an invited party leaves the invited party cleanly first.
		// Typing an invited party's label while not in it always sets a separate manual open tag (never bypasses).
		if (bInInvitedParty)
		{
			if (PartySys)
			{
				PartySys->ServerLeaveParty(*this, /*bSendNotInPartyNotice=*/false);
			}
			else
			{
				bInInvitedParty = false;
				ServerInvitedPartyId = 0;
				PartyMemberGuestIds.Reset();
			}
		}

		PartyLabel = MoveTemp(SanitizedParty);
	}

	if (bNameChanged && PartySys)
	{
		PartySys->ServerHandleGuestRenamed(*this);
	}

	ForceNetUpdate();
}

void ACalyxPlayerState::ServerInvitePlayerByName_Implementation(const FString& ExactDisplayName)
{
	if (!HasAuthority() || bAway || IsInactive())
	{
		return;
	}

	ServerEnsureDefaultGuestIdentity();
	if (!TryConsumePartyActionRateLimit())
	{
		return;
	}

	if (UCalyxPartySubsystem* PartySys = GetWorld() ? GetWorld()->GetSubsystem<UCalyxPartySubsystem>() : nullptr)
	{
		PartySys->ServerInviteByName(*this, ExactDisplayName);
	}
	else
	{
		ServerSendNotice(ECalyxSocialNoticeKind::ValidationError, TEXT("Party invitations are unavailable right now."));
	}
}

void ACalyxPlayerState::ServerInvitePlayerByGuestId_Implementation(const FString& TargetGuestId)
{
	if (!HasAuthority() || bAway || IsInactive())
	{
		return;
	}

	ServerEnsureDefaultGuestIdentity();
	if (!TryConsumePartyActionRateLimit())
	{
		return;
	}

	if (UCalyxPartySubsystem* PartySys = GetWorld() ? GetWorld()->GetSubsystem<UCalyxPartySubsystem>() : nullptr)
	{
		PartySys->ServerInviteByGuestId(*this, TargetGuestId);
	}
	else
	{
		ServerSendNotice(ECalyxSocialNoticeKind::ValidationError, TEXT("Party invitations are unavailable right now."));
	}
}

void ACalyxPlayerState::ServerAcceptPartyInvite_Implementation()
{
	if (!HasAuthority() || bAway || IsInactive())
	{
		return;
	}

	ServerEnsureDefaultGuestIdentity();
	if (!TryConsumePartyActionRateLimit())
	{
		return;
	}

	if (UCalyxPartySubsystem* PartySys = GetWorld() ? GetWorld()->GetSubsystem<UCalyxPartySubsystem>() : nullptr)
	{
		PartySys->ServerAcceptInvite(*this);
	}
	else
	{
		ServerSendNotice(ECalyxSocialNoticeKind::ValidationError, TEXT("You have no pending party invite."));
	}
}

void ACalyxPlayerState::ServerDeclinePartyInvite_Implementation()
{
	if (!HasAuthority() || bAway || IsInactive())
	{
		return;
	}

	ServerEnsureDefaultGuestIdentity();
	if (!TryConsumePartyActionRateLimit())
	{
		return;
	}

	if (UCalyxPartySubsystem* PartySys = GetWorld() ? GetWorld()->GetSubsystem<UCalyxPartySubsystem>() : nullptr)
	{
		PartySys->ServerDeclineInvite(*this);
	}
	else
	{
		ServerSendNotice(ECalyxSocialNoticeKind::ValidationError, TEXT("You have no pending party invite."));
	}
}

void ACalyxPlayerState::ServerLeaveParty_Implementation()
{
	if (!HasAuthority() || bAway || IsInactive())
	{
		return;
	}

	ServerEnsureDefaultGuestIdentity();
	if (!TryConsumePartyActionRateLimit())
	{
		return;
	}

	if (bInInvitedParty)
	{
		if (UCalyxPartySubsystem* PartySys = GetWorld() ? GetWorld()->GetSubsystem<UCalyxPartySubsystem>() : nullptr)
		{
			PartySys->ServerLeaveParty(*this, /*bSendNotInPartyNotice=*/true);
			return;
		}
		bInInvitedParty = false;
		ServerInvitedPartyId = 0;
		PartyMemberGuestIds.Reset();
		PartyLabel.Reset();
		ForceNetUpdate();
		ServerSendNotice(ECalyxSocialNoticeKind::Info, TEXT("You left the party."));
		return;
	}

	if (!CalyxSocial::NormalizePartyKey(PartyLabel).IsEmpty())
	{
		PartyLabel.Reset();
		ForceNetUpdate();
		ServerSendNotice(ECalyxSocialNoticeKind::Info, TEXT("You left the party."));
		return;
	}

	ServerSendNotice(ECalyxSocialNoticeKind::PartyRequired, TEXT("You are not in a party."));
}

void ACalyxPlayerState::ServerSendChatMessage_Implementation(ECalyxChatChannel Channel, const FString& RawText)
{
	if (!HasAuthority() || bAway || IsInactive())
	{
		return;
	}

	ServerEnsureDefaultGuestIdentity();

	if (Channel != ECalyxChatChannel::Say && Channel != ECalyxChatChannel::Party)
	{
		ServerSendNotice(ECalyxSocialNoticeKind::ValidationError, TEXT("Unknown chat channel."));
		return;
	}

	const FString CleanText = CalyxSocial::SanitizeChatText(RawText);
	if (CleanText.IsEmpty())
	{
		ServerSendNotice(ECalyxSocialNoticeKind::ValidationError, TEXT("Message is empty or contains invalid characters."));
		return;
	}

	const UWorld* World = GetWorld();
	const UCalyxPartySubsystem* PartySys = World ? World->GetSubsystem<UCalyxPartySubsystem>() : nullptr;
	const uint32 SenderInvitedPartyId = bInInvitedParty
		? (PartySys ? PartySys->GetInvitedPartyIdForGuest(GuestId) : ServerInvitedPartyId)
		: 0;
	const FString SenderOpenPartyKey = bInInvitedParty ? FString() : CalyxSocial::NormalizePartyKey(PartyLabel);

	if (Channel == ECalyxChatChannel::Party)
	{
		const bool bHasValidParty = bInInvitedParty ? (SenderInvitedPartyId != 0) : !SenderOpenPartyKey.IsEmpty();
		if (!bHasValidParty)
		{
			ServerSendNotice(ECalyxSocialNoticeKind::PartyRequired, TEXT("Join a party to use /party chat."));
			return;
		}
	}

	const double Now = GetSocialClockSeconds();
	if (!ChatRateLimiter.TryConsume(Now, CalyxSocial::ChatRateMaxMessages, CalyxSocial::ChatRateWindowSeconds))
	{
		ServerSendNotice(ECalyxSocialNoticeKind::RateLimited, TEXT("You are sending messages too quickly. Please wait a moment."));
		return;
	}

	FCalyxChatMessage Message;
	Message.MessageId = AllocateSequenceId(GNextChatMessageId);
	Message.SenderGuestId = GuestId;
	Message.SenderDisplayName = GuestDisplayName;
	Message.Channel = Channel;
	Message.Text = CleanText;
	Message.ServerTimeSeconds = Now;

	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState)
	{
		if (CanReceiveClientRpc())
		{
			ClientReceiveChatMessage(Message);
		}
		return;
	}

	// Route strictly to eligible participants via each recipient's owning Client RPC (zero global leakage).
	for (const TObjectPtr<APlayerState>& RawState : GameState->PlayerArray)
	{
		ACalyxPlayerState* Target = Cast<ACalyxPlayerState>(RawState.Get());
		if (!IsValid(Target) || !Target->CanReceiveClientRpc())
		{
			continue;
		}

		const uint32 RecipientInvitedPartyId = Target->bInInvitedParty
			? (PartySys ? PartySys->GetInvitedPartyIdForGuest(Target->GuestId) : Target->ServerInvitedPartyId)
			: 0;
		const FString RecipientOpenPartyKey = Target->bInInvitedParty ? FString() : CalyxSocial::NormalizePartyKey(Target->PartyLabel);

		if (CalyxSocial::ShouldDeliverChatMessage(
			Channel,
			bInInvitedParty,
			SenderInvitedPartyId,
			SenderOpenPartyKey,
			Target->bInInvitedParty,
			RecipientInvitedPartyId,
			RecipientOpenPartyKey,
			Target->bAway,
			Target->IsInactive()))
		{
			Target->ClientReceiveChatMessage(Message);
		}
	}
}

void ACalyxPlayerState::ClientReceiveChatMessage_Implementation(const FCalyxChatMessage& Message)
{
	if (IsNetMode(NM_DedicatedServer))
	{
		return;
	}

	if (Message.SenderGuestId.IsEmpty() || Message.Text.IsEmpty())
	{
		return;
	}

	ClientChatStore.PushMessage(Message);
}

void ACalyxPlayerState::ClientReceiveNotice_Implementation(const FCalyxSocialNotice& Notice)
{
	if (IsNetMode(NM_DedicatedServer))
	{
		return;
	}

	if (Notice.Message.IsEmpty())
	{
		return;
	}

	ClientChatStore.PushNotice(Notice);
}

void ACalyxPlayerState::ServerSetAway(bool bInAway)
{
	if (!HasAuthority() || bAway == bInAway)
	{
		return;
	}

	bAway = bInAway;
	ForceNetUpdate();
}

void ACalyxPlayerState::ServerSendNotice(ECalyxSocialNoticeKind Kind, const FString& Message)
{
	if (!HasAuthority() || !CanReceiveClientRpc())
	{
		return;
	}

	const FString Clean = CalyxSocial::SanitizeChatText(Message);
	if (Clean.IsEmpty())
	{
		return;
	}

	FCalyxSocialNotice Notice;
	Notice.NoticeId = AllocateSequenceId(GNextSocialNoticeId);
	Notice.Kind = Kind;
	Notice.Message = Clean;
	Notice.ServerTimeSeconds = GetSocialClockSeconds();
	ClientReceiveNotice(Notice);
}

FCalyxGuestSnapshot ACalyxPlayerState::ExportGuestSnapshot() const
{
	FCalyxGuestSnapshot Snapshot;
	Snapshot.GuestId = GuestId;
	Snapshot.DisplayName = GuestDisplayName;
	Snapshot.PartyLabel = PartyLabel;
	Snapshot.bAway = bAway;
	Snapshot.bInInvitedParty = bInInvitedParty;
	if (bInInvitedParty && HasAuthority())
	{
		if (const UWorld* World = GetWorld())
		{
			if (const UCalyxPartySubsystem* PartySys = World->GetSubsystem<UCalyxPartySubsystem>())
			{
				Snapshot.InvitedPartyId = PartySys->GetInvitedPartyIdForGuest(GuestId);
			}
			else
			{
				Snapshot.InvitedPartyId = ServerInvitedPartyId;
			}
		}
		else
		{
			Snapshot.InvitedPartyId = ServerInvitedPartyId;
		}
	}
	return Snapshot;
}

bool ACalyxPlayerState::ServerRestoreGuestSnapshot(const FCalyxGuestSnapshot& Snapshot, bool bMarkOnline)
{
	if (!HasAuthority() || !Snapshot.IsValid() || !CalyxSocial::IsValidGuestId(Snapshot.GuestId))
	{
		return false;
	}

	const FString BaseName = CalyxSocial::SanitizeGuestName(Snapshot.DisplayName);
	TArray<FString> OtherNames;
	GatherOtherGuestNames(Snapshot.GuestId, OtherNames);

	GuestId = Snapshot.GuestId;
	GuestDisplayName = CalyxSocial::AllocateUniqueGuestName(BaseName.IsEmpty() ? FStringView(CalyxSocial::DefaultGuestBaseName) : FStringView(BaseName), OtherNames);
	bAway = bMarkOnline ? false : Snapshot.bAway;
	SetPlayerNameInternal(GuestDisplayName);

	if (UCalyxPartySubsystem* PartySys = GetWorld() ? GetWorld()->GetSubsystem<UCalyxPartySubsystem>() : nullptr)
	{
		FCalyxGuestSnapshot Resolved;
		TArray<FString> ResolvedMembers;
		FCalyxPendingInviteView ResolvedInvite;
		PartySys->ServerSyncGuestAfterSnapshotRestore(*this, Snapshot, Resolved, ResolvedMembers, ResolvedInvite);

		bInInvitedParty = Resolved.bInInvitedParty;
		ServerInvitedPartyId = Resolved.bInInvitedParty ? Resolved.InvitedPartyId : 0;
		PartyLabel = Resolved.PartyLabel;
		PartyMemberGuestIds = MoveTemp(ResolvedMembers);
		PendingInviteSenderGuestId = ResolvedInvite.SenderGuestId;
		PendingInviteSenderDisplayName = ResolvedInvite.SenderDisplayName;
		PendingInviteExpiresAtServerTime = ResolvedInvite.ExpiresAtServerTime;
	}
	else
	{
		FString SanitizedParty;
		if (!CalyxSocial::ValidateOptionalPartyLabel(Snapshot.PartyLabel, SanitizedParty))
		{
			SanitizedParty.Reset();
		}

		bInInvitedParty = Snapshot.bInInvitedParty;
		ServerInvitedPartyId = Snapshot.bInInvitedParty ? Snapshot.InvitedPartyId : 0;
		if (bInInvitedParty && SanitizedParty.IsEmpty())
		{
			SanitizedParty = CalyxParty::DefaultInvitedPartyLabel;
		}
		PartyLabel = MoveTemp(SanitizedParty);
		PartyMemberGuestIds.Reset();
		PendingInviteSenderGuestId.Reset();
		PendingInviteSenderDisplayName.Reset();
		PendingInviteExpiresAtServerTime = 0.0;
	}

	ForceNetUpdate();
	return true;
}

bool ACalyxPlayerState::SubmitChatInput(const FString& RawInput, ECalyxChatChannel DefaultChannel, ECalyxChatChannel& OutActiveChannel)
{
	OutActiveChannel = DefaultChannel;

	const FString EffectivePartyLabel = (bInInvitedParty && PartyLabel.IsEmpty())
		? FString(CalyxParty::DefaultInvitedPartyLabel)
		: PartyLabel;
	const FCalyxParsedChatCommand Parsed = CalyxSocial::ParseChatCommand(RawInput, DefaultChannel, EffectivePartyLabel);
	switch (Parsed.Kind)
	{
	case ECalyxChatParseKind::Empty:
		return false;

	case ECalyxChatParseKind::SwitchChannel:
		OutActiveChannel = Parsed.Channel;
		return true;

	case ECalyxChatParseKind::Error:
		PushLocalNotice(Parsed.NoticeKind, Parsed.Text);
		return false;

	case ECalyxChatParseKind::Send:
		OutActiveChannel = Parsed.Channel;
		ServerSendChatMessage(Parsed.Channel, Parsed.Text);
		return true;

	case ECalyxChatParseKind::Invite:
		ServerInvitePlayerByName(Parsed.Text);
		return true;

	case ECalyxChatParseKind::AcceptInvite:
		ServerAcceptPartyInvite();
		return true;

	case ECalyxChatParseKind::DeclineInvite:
		ServerDeclinePartyInvite();
		return true;

	case ECalyxChatParseKind::LeaveParty:
		if (OutActiveChannel == ECalyxChatChannel::Party)
		{
			OutActiveChannel = ECalyxChatChannel::Say;
		}
		ServerLeaveParty();
		return true;
	}

	return false;
}

TArray<FCalyxRosterEntry> ACalyxPlayerState::GetRoster() const
{
	TArray<FCalyxRosterEntry> Entries;
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState)
	{
		return Entries;
	}

	TMap<FString, int32> IndexByGuestId;
	Entries.Reserve(GameState->PlayerArray.Num());

	for (const TObjectPtr<APlayerState>& RawState : GameState->PlayerArray)
	{
		const ACalyxPlayerState* PS = Cast<ACalyxPlayerState>(RawState.Get());
		if (!IsValid(PS) || PS->GuestId.IsEmpty())
		{
			continue;
		}

		FCalyxRosterEntry Entry;
		Entry.GuestId = PS->GuestId;
		Entry.DisplayName = PS->GuestDisplayName.IsEmpty() ? PS->GetPlayerName() : PS->GuestDisplayName;
		Entry.PartyLabel = PS->PartyLabel;
		Entry.bAway = PS->bAway || PS->IsInactive();
		Entry.bIsSelf = (PS == this) || (!GuestId.IsEmpty() && PS->GuestId == GuestId);
		Entry.bIsMuted = !Entry.bIsSelf && ClientChatStore.IsMuted(Entry.GuestId, GuestId);
		Entry.bSameParty = IsInSameParty(PS);
		Entry.bInInvitedParty = PS->bInInvitedParty;

		// Deduplicate by GuestId if an old away PlayerState briefly overlaps a rejoining one.
		if (const int32* ExistingIdx = IndexByGuestId.Find(Entry.GuestId))
		{
			const FCalyxRosterEntry& Existing = Entries[*ExistingIdx];
			if ((Existing.bAway && !Entry.bAway) || (PS == this))
			{
				Entries[*ExistingIdx] = MoveTemp(Entry);
			}
			continue;
		}

		IndexByGuestId.Add(Entry.GuestId, Entries.Add(MoveTemp(Entry)));
	}

	CalyxSocial::SortRosterEntries(Entries);
	return Entries;
}

TArray<FCalyxChatMessage> ACalyxPlayerState::GetVisibleChatHistory() const
{
	return ClientChatStore.GetVisibleMessages(GuestId);
}

bool ACalyxPlayerState::ToggleGuestMuted(const FString& TargetGuestId)
{
	return ClientChatStore.ToggleMuted(TargetGuestId, GuestId);
}

bool ACalyxPlayerState::IsGuestMuted(const FString& TargetGuestId) const
{
	return ClientChatStore.IsMuted(TargetGuestId, GuestId);
}

void ACalyxPlayerState::RestoreLocalSocialState(const TSet<FString>& InMutedGuestIds, const TArray<FCalyxChatMessage>& InChatHistory)
{
	ClientChatStore.RestoreClientState(InMutedGuestIds, InChatHistory, GuestId);
}
