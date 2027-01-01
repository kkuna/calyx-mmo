#pragma once

/**
 * Private UI styling, typography, and view-model helpers for CalyxSocialPanel.cpp.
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

	static FLinearColor SRGB(uint8 R, uint8 G, uint8 B, float A = 1.0f)
	{
		FLinearColor Color = FLinearColor::FromSRGBColor(FColor(R, G, B, 255));
		Color.A = A;
		return Color;
	}

	static FLinearColor WithAlpha(const FLinearColor& Color, float AlphaScale)
	{
		return FLinearColor(Color.R, Color.G, Color.B, Color.A * AlphaScale);
	}

	struct FPalette
	{
		FLinearColor Ivory        = SRGB(245, 240, 229, 1.00f);
		FLinearColor IvorySoft    = SRGB(228, 221, 207, 0.94f);
		FLinearColor IvoryMuted   = SRGB(202, 195, 181, 0.74f);
		FLinearColor Shadow       = SRGB(4, 9, 10, 0.86f);

		FLinearColor PineDeep     = SRGB(9, 17, 18, 0.92f);
		FLinearColor PineScrim    = SRGB(10, 19, 20, 0.78f);
		FLinearColor PineWell     = SRGB(7, 14, 15, 0.96f);
		FLinearColor PineRow      = SRGB(13, 24, 25, 0.74f);
		FLinearColor PineHover    = SRGB(20, 36, 37, 0.94f);
		FLinearColor PinePressed  = SRGB(12, 23, 24, 0.98f);

		FLinearColor Hairline     = SRGB(236, 228, 212, 0.22f);
		FLinearColor HairlineHi   = SRGB(236, 228, 212, 0.42f);

		FLinearColor Brass        = SRGB(222, 168, 86, 1.00f);
		FLinearColor BrassSoft    = SRGB(222, 168, 86, 0.42f);
		FLinearColor BrassBright  = SRGB(248, 220, 148, 1.00f);
		FLinearColor Copper       = SRGB(168, 98, 46, 1.00f);

		FLinearColor TealDeep     = SRGB(34, 114, 106, 0.88f);
		FLinearColor Teal         = SRGB(68, 172, 160, 1.00f);
		FLinearColor TealSoft     = SRGB(68, 172, 160, 0.38f);
		FLinearColor TealBright   = SRGB(148, 234, 222, 1.00f);

		FLinearColor EmberDeep    = SRGB(152, 52, 38, 0.88f);
		FLinearColor Ember        = SRGB(220, 96, 70, 1.00f);
		FLinearColor EmberBright  = SRGB(248, 158, 128, 1.00f);
	};

	struct FSocialStyle
	{
		FPalette Colors;

		FSlateNoResource NoBrush;
		FSlateRoundedBoxBrush PanelBrush;
		FSlateRoundedBoxBrush InviteCardBrush;
		FSlateRoundedBoxBrush PartySummaryPrivateBrush;
		FSlateRoundedBoxBrush PartySummaryOpenBrush;
		FSlateRoundedBoxBrush WellBrush;
		FSlateRoundedBoxBrush PassiveLineBrush;
		FSlateRoundedBoxBrush RosterRowBrush;
		FSlateRoundedBoxBrush RosterSelfRowBrush;
		FSlateRoundedBoxBrush RosterPartyRowBrush;
		FSlateRoundedBoxBrush BadgePartyPrivateBrush;
		FSlateRoundedBoxBrush BadgePartyOpenBrush;
		FSlateRoundedBoxBrush BadgePartyOtherBrush;
		FSlateRoundedBoxBrush BadgeAwayBrush;
		FSlateRoundedBoxBrush NoticeInfoBrush;
		FSlateRoundedBoxBrush NoticeWarnBrush;
		FSlateRoundedBoxBrush NoticeErrorBrush;

		FSlateColorBrush BrassRuleBrush;
		FSlateColorBrush TealRuleBrush;
		FSlateColorBrush HairlineRuleBrush;
		FSlateColorBrush TransparentBrush;

		FButtonStyle SubtleButtonStyle;
		FButtonStyle BrassButtonStyle;
		FButtonStyle TealButtonStyle;
		FButtonStyle EmberButtonStyle;
		FButtonStyle CompactSubtleButtonStyle;
		FButtonStyle CompactTealButtonStyle;
		FButtonStyle CompactEmberButtonStyle;

		FEditableTextBoxStyle InputStyle;
		FScrollBoxStyle ScrollBoxStyle;
		FScrollBarStyle ScrollBarStyle;

		FSlateFontInfo FontTitle;
		FSlateFontInfo FontLabel;
		FSlateFontInfo FontMicro;
		FSlateFontInfo FontBody;
		FSlateFontInfo FontBodyBold;
		FSlateFontInfo FontSmall;
		FSlateFontInfo FontSmallBold;

		FSocialStyle()
			: PanelBrush(Colors.PineDeep, 3.0f, Colors.Hairline, 1.0f)
			, InviteCardBrush(SRGB(11, 27, 28, 0.95f), 3.0f, Colors.Teal, 1.15f)
			, PartySummaryPrivateBrush(SRGB(12, 30, 30, 0.90f), 2.5f, Colors.TealSoft, 1.0f)
			, PartySummaryOpenBrush(SRGB(24, 24, 17, 0.88f), 2.5f, Colors.BrassSoft, 1.0f)
			, WellBrush(Colors.PineWell, 2.5f, Colors.Hairline, 1.0f)
			, PassiveLineBrush(Colors.PineScrim, 2.5f, WithAlpha(Colors.Hairline, 0.55f), 1.0f)
			, RosterRowBrush(Colors.PineRow, 2.0f, WithAlpha(Colors.Hairline, 0.45f), 1.0f)
			, RosterSelfRowBrush(SRGB(16, 29, 30, 0.86f), 2.0f, Colors.BrassSoft, 1.0f)
			, RosterPartyRowBrush(SRGB(13, 30, 30, 0.84f), 2.0f, Colors.TealSoft, 1.0f)
			, BadgePartyPrivateBrush(SRGB(18, 60, 56, 0.88f), 2.0f, Colors.TealSoft, 1.0f)
			, BadgePartyOpenBrush(SRGB(40, 34, 20, 0.86f), 2.0f, Colors.BrassSoft, 1.0f)
			, BadgePartyOtherBrush(SRGB(22, 31, 31, 0.82f), 2.0f, WithAlpha(Colors.Hairline, 0.65f), 1.0f)
			, BadgeAwayBrush(SRGB(44, 36, 24, 0.82f), 2.0f, WithAlpha(Colors.BrassSoft, 0.80f), 1.0f)
			, NoticeInfoBrush(SRGB(13, 32, 33, 0.92f), 2.5f, Colors.TealSoft, 1.0f)
			, NoticeWarnBrush(SRGB(36, 28, 16, 0.92f), 2.5f, Colors.BrassSoft, 1.0f)
			, NoticeErrorBrush(SRGB(42, 18, 16, 0.92f), 2.5f, WithAlpha(Colors.Ember, 0.55f), 1.0f)
			, BrassRuleBrush(Colors.Brass)
			, TealRuleBrush(Colors.Teal)
			, HairlineRuleBrush(Colors.Hairline)
			, TransparentBrush(FLinearColor::Transparent)
			, FontTitle(FCoreStyle::GetDefaultFontStyle("Bold", 10))
			, FontLabel(FCoreStyle::GetDefaultFontStyle("Bold", 8))
			, FontMicro(FCoreStyle::GetDefaultFontStyle("Regular", 7.8f))
			, FontBody(FCoreStyle::GetDefaultFontStyle("Regular", 9.5f))
			, FontBodyBold(FCoreStyle::GetDefaultFontStyle("Bold", 9.5f))
			, FontSmall(FCoreStyle::GetDefaultFontStyle("Regular", 8.5f))
			, FontSmallBold(FCoreStyle::GetDefaultFontStyle("Bold", 8.5f))
		{
			auto MakeButtonStyle = [this](
				const FLinearColor& Fill,
				const FLinearColor& HoverFill,
				const FLinearColor& Outline,
				const FLinearColor& HoverOutline,
				const FMargin& Pad)
			{
				FButtonStyle Style;
				Style.SetNormal(FSlateRoundedBoxBrush(Fill, 2.5f, Outline, 1.0f));
				Style.SetHovered(FSlateRoundedBoxBrush(HoverFill, 2.5f, HoverOutline, 1.0f));
				Style.SetPressed(FSlateRoundedBoxBrush(Colors.PinePressed, 2.5f, HoverOutline, 1.0f));
				Style.SetDisabled(FSlateRoundedBoxBrush(WithAlpha(Colors.PineWell, 0.52f), 2.5f, WithAlpha(Colors.Hairline, 0.35f), 1.0f));
				Style.SetNormalPadding(Pad);
				Style.SetPressedPadding(FMargin(Pad.Left, Pad.Top + 0.5f, Pad.Right, FMath::Max(0.0f, Pad.Bottom - 0.5f)));
				return Style;
			};

			const FMargin StdPad(7.0f, 3.0f);
			const FMargin RowPad(5.5f, 2.5f);

			SubtleButtonStyle        = MakeButtonStyle(Colors.PineWell, Colors.PineHover, Colors.Hairline, Colors.HairlineHi, StdPad);
			BrassButtonStyle         = MakeButtonStyle(SRGB(34, 29, 18, 0.90f), SRGB(48, 39, 23, 0.95f), Colors.BrassSoft, Colors.Brass, StdPad);
			TealButtonStyle          = MakeButtonStyle(SRGB(16, 52, 49, 0.92f), SRGB(22, 72, 68, 0.98f), Colors.TealSoft, Colors.Teal, StdPad);
			EmberButtonStyle         = MakeButtonStyle(SRGB(44, 20, 18, 0.90f), SRGB(62, 26, 22, 0.96f), WithAlpha(Colors.Ember, 0.55f), Colors.Ember, StdPad);

			CompactSubtleButtonStyle = MakeButtonStyle(Colors.PineWell, Colors.PineHover, Colors.Hairline, Colors.HairlineHi, RowPad);
			CompactTealButtonStyle   = MakeButtonStyle(SRGB(16, 48, 46, 0.90f), SRGB(22, 68, 64, 0.96f), Colors.TealSoft, Colors.Teal, RowPad);
			CompactEmberButtonStyle  = MakeButtonStyle(SRGB(44, 20, 18, 0.90f), SRGB(62, 26, 22, 0.96f), WithAlpha(Colors.Ember, 0.55f), Colors.Ember, RowPad);

			FTextBlockStyle InputTextStyle = FTextBlockStyle::GetDefault();
			InputTextStyle
				.SetFont(FontBody)
				.SetColorAndOpacity(Colors.Ivory)
				.SetSelectedBackgroundColor(Colors.TealDeep);

			InputStyle = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
			InputStyle
				.SetBackgroundImageNormal(FSlateRoundedBoxBrush(Colors.PineWell, 2.5f, Colors.Hairline, 1.0f))
				.SetBackgroundImageHovered(FSlateRoundedBoxBrush(Colors.PineWell, 2.5f, Colors.BrassSoft, 1.0f))
				.SetBackgroundImageFocused(FSlateRoundedBoxBrush(Colors.PineWell, 2.5f, Colors.Teal, 1.25f))
				.SetBackgroundImageReadOnly(FSlateRoundedBoxBrush(Colors.PineDeep, 2.5f, Colors.Hairline, 1.0f))
				.SetBackgroundColor(FLinearColor::White)
				.SetForegroundColor(Colors.Ivory)
				.SetFocusedForegroundColor(Colors.Ivory)
				.SetReadOnlyForegroundColor(Colors.IvoryMuted)
				.SetPadding(FMargin(8.0f, 4.0f))
				.SetTextStyle(InputTextStyle);

			ScrollBoxStyle = FScrollBoxStyle::GetDefault();
			ScrollBoxStyle
				.SetTopShadowBrush(NoBrush)
				.SetBottomShadowBrush(NoBrush)
				.SetLeftShadowBrush(NoBrush)
				.SetRightShadowBrush(NoBrush);

			ScrollBarStyle = FScrollBarStyle::GetDefault();
			ScrollBarStyle
				.SetHorizontalBackgroundImage(NoBrush)
				.SetVerticalBackgroundImage(FSlateRoundedBoxBrush(SRGB(7, 14, 15, 0.55f), 2.0f))
				.SetVerticalTopSlotImage(NoBrush)
				.SetVerticalBottomSlotImage(NoBrush)
				.SetHorizontalTopSlotImage(NoBrush)
				.SetHorizontalBottomSlotImage(NoBrush)
				.SetNormalThumbImage(FSlateRoundedBoxBrush(WithAlpha(Colors.Brass, 0.42f), 2.0f))
				.SetHoveredThumbImage(FSlateRoundedBoxBrush(WithAlpha(Colors.Brass, 0.72f), 2.0f))
				.SetDraggedThumbImage(FSlateRoundedBoxBrush(Colors.Brass, 2.0f));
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
