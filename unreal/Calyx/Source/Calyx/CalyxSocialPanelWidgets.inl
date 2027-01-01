#pragma once

// Shares the CalyxInk palette, smoke surfaces and plate-free buttons with the pause menu.
#include "CalyxDesktopWidgets.inl"

/**
 * Private typography and view-model helpers for CalyxSocialPanel.cpp.
 * Included only by CalyxSocialPanel.cpp; zero world globals.
 */
namespace CalyxSocialUI
{
	constexpr int32 OverlayZOrder = 20;
	constexpr double MessagePollIntervalSeconds = 0.10;
	constexpr double RosterPollIntervalSeconds = 0.25;
	constexpr double InvitePollIntervalSeconds = 0.25;
	constexpr double PassiveMessageHoldSeconds = 5.5;
	constexpr double PassiveMessageFadeSeconds = 2.5;
	constexpr double PassiveMessageTotalSeconds = PassiveMessageHoldSeconds + PassiveMessageFadeSeconds;
	constexpr double PassiveNoticeHoldSeconds = 5.0;
	constexpr double PassiveNoticeFadeSeconds = 1.8;
	constexpr double PassiveNoticeTotalSeconds = PassiveNoticeHoldSeconds + PassiveNoticeFadeSeconds;
	constexpr int32 MaxPassiveVisibleMessages = 5;
	constexpr int32 MaxInlineMemberPreviewNames = 4;
	constexpr int32 ChatInputSoftMaxLength = CalyxSocial::MaxChatTextLength + 24;
	constexpr int32 ProfileInputSoftMaxLength = 40;

	constexpr float ChatWidth = 408.0f;
	constexpr float PlayersWidth = 384.0f;
	constexpr float InviteWidth = 348.0f;

	using CalyxInk::WithAlpha;

	struct FSocialStyle
	{
		CalyxInk::FPalette Colors;

		FEditableTextBoxStyle InputStyle;
		FScrollBoxStyle ScrollBoxStyle = CalyxInk::MakeScrollBoxStyle();
		FScrollBarStyle ScrollBarStyle = CalyxInk::MakeScrollBarStyle();

		FSlateFontInfo FontTitle     = CalyxTypeface::Title(20.0f);
		FSlateFontInfo FontSection   = CalyxTypeface::Title(14.0f);
		FSlateFontInfo FontLabel     = CalyxTypeface::Body(10.5f, true);
		FSlateFontInfo FontMicro     = CalyxTypeface::Body(9.5f);
		FSlateFontInfo FontBody      = CalyxTypeface::Body(11.5f);
		FSlateFontInfo FontBodyBold  = CalyxTypeface::Body(11.5f, true);
		FSlateFontInfo FontSmall     = CalyxTypeface::Body(10.5f);

		FSocialStyle()
		{
			FTextBlockStyle InputTextStyle = FTextBlockStyle::GetDefault();
			InputTextStyle
				.SetFont(FontBody)
				.SetColorAndOpacity(Colors.Ivory)
				.SetSelectedBackgroundColor(WithAlpha(Colors.Gold, 0.40f));

			// A writing line, not a field: only a breath of smoke marks where the caret can go.
			InputStyle = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
			InputStyle
				.SetBackgroundImageNormal(FSlateRoundedBoxBrush(WithAlpha(Colors.Smoke, 0.30f), 2.0f))
				.SetBackgroundImageHovered(FSlateRoundedBoxBrush(WithAlpha(Colors.Gold, 0.07f), 2.0f))
				.SetBackgroundImageFocused(FSlateRoundedBoxBrush(WithAlpha(Colors.Gold, 0.11f), 2.0f))
				.SetBackgroundImageReadOnly(FSlateNoResource())
				.SetBackgroundColor(FLinearColor::White)
				.SetForegroundColor(Colors.Ivory)
				.SetFocusedForegroundColor(Colors.Ivory)
				.SetReadOnlyForegroundColor(Colors.IvoryMuted)
				.SetPadding(FMargin(8.0f, 4.0f))
				.SetTextStyle(InputTextStyle);
		}
	};

	enum class EDeferredFocusTarget : uint8
	{
		None = 0,
		ChatInput = 1,
		NameInput = 2,
	};

	struct FPendingInviteSnapshot
	{
		bool bValid = false;
		FString SenderGuestId;
		FString SenderDisplayName;
		int32 RemainingWholeSeconds = 0;

		bool operator==(const FPendingInviteSnapshot& Other) const
		{
			return bValid == Other.bValid
				&& SenderGuestId == Other.SenderGuestId
				&& SenderDisplayName == Other.SenderDisplayName
				&& RemainingWholeSeconds == Other.RemainingWholeSeconds;
		}
		bool operator!=(const FPendingInviteSnapshot& Other) const { return !(*this == Other); }
	};

	struct FPartyMembershipSnapshot
	{
		bool bInParty = false;
		bool bInInvitedParty = false;
		FString PartyLabel;
		int32 MemberCount = 0;
		FString MemberSummary;

		bool operator==(const FPartyMembershipSnapshot& Other) const
		{
			return bInParty == Other.bInParty
				&& bInInvitedParty == Other.bInInvitedParty
				&& PartyLabel == Other.PartyLabel
				&& MemberCount == Other.MemberCount
				&& MemberSummary == Other.MemberSummary;
		}
		bool operator!=(const FPartyMembershipSnapshot& Other) const { return !(*this == Other); }
	};

	static bool AreRosterListsEqual(const TArray<FCalyxRosterEntry>& A, const TArray<FCalyxRosterEntry>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 i = 0; i < A.Num(); ++i)
		{
			if (A[i].GuestId != B[i].GuestId
				|| A[i].DisplayName != B[i].DisplayName
				|| A[i].PartyLabel != B[i].PartyLabel
				|| A[i].bAway != B[i].bAway
				|| A[i].bIsSelf != B[i].bIsSelf
				|| A[i].bIsMuted != B[i].bIsMuted
				|| A[i].bSameParty != B[i].bSameParty
				|| A[i].bInInvitedParty != B[i].bInInvitedParty)
			{
				return false;
			}
		}
		return true;
	}

	static FString ResolveEffectivePartyLabel(const ACalyxPlayerState& PS)
	{
		if (PS.IsInInvitedParty() && PS.GetPartyLabel().IsEmpty())
		{
			return FString(CalyxParty::DefaultInvitedPartyLabel);
		}
		return PS.GetPartyLabel();
	}

	static FPendingInviteSnapshot BuildPendingInviteSnapshot(const ACalyxPlayerState& PS)
	{
		FPendingInviteSnapshot Snap;
		if (!PS.HasPendingPartyInvite())
		{
			return Snap;
		}
		Snap.bValid = true;
		Snap.SenderGuestId = PS.GetPendingInviteSenderGuestId();
		Snap.SenderDisplayName = PS.GetPendingInviteSenderDisplayName();
		if (Snap.SenderDisplayName.IsEmpty())
		{
			Snap.SenderDisplayName = CalyxSocial::DefaultGuestBaseName;
		}
		Snap.RemainingWholeSeconds = FMath::Max(1, FMath::CeilToInt(PS.GetPendingInviteRemainingSeconds()));
		return Snap;
	}

	static FPartyMembershipSnapshot BuildPartyMembershipSnapshot(const ACalyxPlayerState& PS)
	{
		FPartyMembershipSnapshot Snap;
		Snap.bInParty = PS.IsInParty();
		Snap.bInInvitedParty = PS.IsInInvitedParty();
		if (!Snap.bInParty)
		{
			return Snap;
		}

		Snap.PartyLabel = ResolveEffectivePartyLabel(PS);

		const TArray<FString> MemberIds = PS.GetPartyMemberGuestIds();
		const TArray<ACalyxPlayerState*> MemberStates = PS.GetPartyMemberStates();
		Snap.MemberCount = FMath::Max(MemberIds.Num(), MemberStates.Num());
		if (Snap.MemberCount <= 0)
		{
			Snap.MemberCount = 1;
		}

		TArray<FString> PreviewNames;
		PreviewNames.Reserve(FMath::Min(MemberStates.Num(), MaxInlineMemberPreviewNames));
		const FString& SelfId = PS.GetGuestId();

		for (const ACalyxPlayerState* Member : MemberStates)
		{
			if (!IsValid(Member))
			{
				continue;
			}
			if (PreviewNames.Num() >= MaxInlineMemberPreviewNames)
			{
				break;
			}
			const bool bIsSelf = (Member == &PS) || (!SelfId.IsEmpty() && Member->GetGuestId() == SelfId);
			FString Label = bIsSelf
				? TEXT("You")
				: (Member->GetGuestDisplayName().IsEmpty() ? FString(CalyxSocial::DefaultGuestBaseName) : Member->GetGuestDisplayName());
			if (!bIsSelf && (Member->IsAway() || Member->IsInactive()))
			{
				Label += TEXT(" (Away)");
			}
			PreviewNames.Add(MoveTemp(Label));
		}

		const int32 HiddenCount = FMath::Max(0, Snap.MemberCount - PreviewNames.Num());
		if (PreviewNames.Num() > 0)
		{
			Snap.MemberSummary = FString::Join(PreviewNames, TEXT(", "));
			if (HiddenCount > 0)
			{
				Snap.MemberSummary += FString::Printf(TEXT(" +%d more"), HiddenCount);
			}
		}
		else
		{
			Snap.MemberSummary = FString::Printf(TEXT("%d members"), Snap.MemberCount);
		}

		return Snap;
	}

	static FString BuildChatHintText(ECalyxChatChannel Channel, bool bInParty, bool bHasPendingInvite)
	{
		if (bHasPendingInvite)
		{
			return TEXT("Type /accept, /decline, or a message...");
		}
		if (Channel == ECalyxChatChannel::Party)
		{
			return TEXT("Party message \u00B7 /say  /invite <name>  /leave");
		}
		if (bInParty)
		{
			return TEXT("Say message \u00B7 /party  /invite <name>  /leave");
		}
		return TEXT("Message \u00B7 /say  /party  /invite <name>");
	}

	static FString BuildCommandReferenceLine(bool bInParty, bool bHasPendingInvite)
	{
		if (bHasPendingInvite)
		{
			return TEXT("Commands: /accept  /decline  /say  /party  /invite <name>");
		}
		if (bInParty)
		{
			return TEXT("Commands: /say  /party  /invite <name>  /leave");
		}
		return TEXT("Commands: /say  /party  /invite <name>  /accept  /decline");
	}
}
