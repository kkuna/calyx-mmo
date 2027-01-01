#include "CalyxSocial.h"

#include "Calyx.h"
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
				Result.Text = TEXT("Use /say or /party to choose a chat channel.");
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

			Result.Kind = ECalyxChatParseKind::Error;
			Result.NoticeKind = ECalyxSocialNoticeKind::ValidationError;
			Result.Text = TEXT("Unknown command. Use /say or /party.");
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
			return !SenderPartyKey.IsEmpty()
				&& !RecipientPartyKey.IsEmpty()
				&& SenderPartyKey.Equals(RecipientPartyKey, ESearchCase::IgnoreCase);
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

void ACalyxPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACalyxPlayerState, GuestId);
	DOREPLIFETIME(ACalyxPlayerState, GuestDisplayName);
	DOREPLIFETIME(ACalyxPlayerState, PartyLabel);
	DOREPLIFETIME(ACalyxPlayerState, bAway);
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
		Dest->ChatRateLimiter = ChatRateLimiter;
		Dest->ProfileRateLimiter = ProfileRateLimiter;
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
		ChatRateLimiter = Old->ChatRateLimiter;
		ProfileRateLimiter = Old->ProfileRateLimiter;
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

void ACalyxPlayerState::ServerRequestGuestProfile_Implementation(const FString& RequestedDisplayName, const FString& RequestedPartyLabel)
{
	if (!HasAuthority() || bAway || IsInactive())
	{
		return;
	}

	ServerEnsureDefaultGuestIdentity();

	FString DesiredBaseName;
	const bool bHasNameRequest = !RequestedDisplayName.IsEmpty();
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

	// Idempotent no-op when resolved identity and party are already active.
	if (ResolvedName.Equals(GuestDisplayName, ESearchCase::CaseSensitive)
		&& SanitizedParty.Equals(PartyLabel, ESearchCase::CaseSensitive))
	{
		return;
	}

	const double Now = GetSocialClockSeconds();
	if (!ProfileRateLimiter.TryConsume(Now, CalyxSocial::ProfileRateMaxRequests, CalyxSocial::ProfileRateWindowSeconds))
	{
		ServerSendNotice(ECalyxSocialNoticeKind::RateLimited, TEXT("You are updating your guest profile too quickly. Please wait a moment."));
		return;
	}

	GuestDisplayName = MoveTemp(ResolvedName);
	PartyLabel = MoveTemp(SanitizedParty);
	SetPlayerNameInternal(GuestDisplayName);
	ForceNetUpdate();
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

	const FString SenderPartyKey = CalyxSocial::NormalizePartyKey(PartyLabel);
	if (Channel == ECalyxChatChannel::Party && SenderPartyKey.IsEmpty())
	{
		ServerSendNotice(ECalyxSocialNoticeKind::PartyRequired, TEXT("Join a party to use /party chat."));
		return;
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

	const UWorld* World = GetWorld();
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

		const FString RecipientPartyKey = CalyxSocial::NormalizePartyKey(Target->PartyLabel);
		if (CalyxSocial::ShouldDeliverChatMessage(Channel, SenderPartyKey, RecipientPartyKey, Target->bAway, Target->IsInactive()))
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
	return Snapshot;
}

bool ACalyxPlayerState::ServerRestoreGuestSnapshot(const FCalyxGuestSnapshot& Snapshot, bool bMarkOnline)
{
	if (!HasAuthority() || !Snapshot.IsValid() || !CalyxSocial::IsValidGuestId(Snapshot.GuestId))
	{
		return false;
	}

	FString SanitizedParty;
	if (!CalyxSocial::ValidateOptionalPartyLabel(Snapshot.PartyLabel, SanitizedParty))
	{
		SanitizedParty.Reset();
	}

	const FString BaseName = CalyxSocial::SanitizeGuestName(Snapshot.DisplayName);
	TArray<FString> OtherNames;
	GatherOtherGuestNames(Snapshot.GuestId, OtherNames);

	GuestId = Snapshot.GuestId;
	GuestDisplayName = CalyxSocial::AllocateUniqueGuestName(BaseName.IsEmpty() ? FStringView(CalyxSocial::DefaultGuestBaseName) : FStringView(BaseName), OtherNames);
	PartyLabel = MoveTemp(SanitizedParty);
	bAway = bMarkOnline ? false : Snapshot.bAway;
	SetPlayerNameInternal(GuestDisplayName);
	ForceNetUpdate();
	return true;
}

bool ACalyxPlayerState::SubmitChatInput(const FString& RawInput, ECalyxChatChannel DefaultChannel, ECalyxChatChannel& OutActiveChannel)
{
	OutActiveChannel = DefaultChannel;

	const FCalyxParsedChatCommand Parsed = CalyxSocial::ParseChatCommand(RawInput, DefaultChannel, PartyLabel);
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

	const FString SelfPartyKey = CalyxSocial::NormalizePartyKey(PartyLabel);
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
		const FString EntryPartyKey = CalyxSocial::NormalizePartyKey(Entry.PartyLabel);
		Entry.bSameParty = !SelfPartyKey.IsEmpty() && SelfPartyKey == EntryPartyKey;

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
