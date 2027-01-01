#include "CalyxSocialPanel.h"

#include "CalyxParty.h"
#include "CalyxSocial.h"
#include "CalyxWorld.h"
#include "HuntClientGroup.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameStateBase.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SViewport.h"
#include "Widgets/Text/STextBlock.h"

#include "CalyxSocialPanelWidgets.inl"

/**
 * Pure Slate root overlay for Calyx local social & private-party UI.
 * Reuses pooled message/roster row widgets and only mutates changed items (no per-tick widget rebuilds).
 */
class SCalyxSocialOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCalyxSocialOverlay) {}
		SLATE_ARGUMENT(TWeakPtr<FCalyxSocialPanel>, Owner)
	SLATE_END_ARGS()

	virtual ~SCalyxSocialOverlay() override
	{
		CancelDeferredFocus();
		// Detach child tree before Style member is destroyed so Slate brushes stay valid through teardown.
		ChildSlot.DetachWidget();
	}

	void Construct(const FArguments& InArgs)
	{
		Owner = InArgs._Owner;

		const CalyxSocialUI::FPalette& P = Style.Colors;

		ChildSlot
		[
			SNew(SDPIScaler)
			.DPIScale_Lambda([this]() { return CurrentScale; })
			[
				SNew(SOverlay)

				// ---------------------------------------------------------------- Lower-left Chat Panel / Passive Feed
				// Clears HuntHUD bottom-left Vitality + Mantle chip (Padding 28,124; width 392) across 960x540..1440p+.
				+ SOverlay::Slot()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Bottom)
				.Padding(FMargin(28.0f, 0.0f, 0.0f, 124.0f))
				[
					SAssignNew(ChatRootBox, SBox)
					.WidthOverride(392.0f)
					.Visibility(EVisibility::Collapsed)
					[
						SAssignNew(ChatFrameBorder, SBorder)
						.BorderImage(&Style.PanelBrush)
						.Padding(0.0f)
						[
							SNew(SVerticalBox)

							// Fine top brass accent trim (visible when open)
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SAssignNew(ChatTopTrim, SBox)
								.HeightOverride(2.0f)
								[
									SNew(SBorder)
									.BorderImage(&Style.BrassRuleBrush)
									.Padding(0.0f)
								]
							]

							// Chat Header (visible when open)
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SAssignNew(ChatHeaderBox, SBox)
								.Padding(FMargin(10.0f, 6.0f, 8.0f, 5.0f))
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("\u25C6")))
										.Font(Style.FontSmallBold)
										.ColorAndOpacity(P.Brass)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("CHAT")))
										.Font(Style.FontTitle)
										.ColorAndOpacity(P.Ivory)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
									[
										SAssignNew(ChatHeaderContextText, STextBlock)
										.Text(FText::FromString(TEXT("SAY")))
										.Font(Style.FontLabel)
										.ColorAndOpacity(P.IvoryMuted)
									]
									+ SHorizontalBox::Slot()
									.FillWidth(1.0f)
									[
										SNew(SSpacer)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
									[
										SNew(SButton)
										.ButtonStyle(&Style.SubtleButtonStyle)
										.IsFocusable(false)
										.OnClicked(this, &SCalyxSocialOverlay::OnTogglePlayersClicked)
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("P  PLAYERS")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.IvorySoft)
										]
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SNew(SButton)
										.ButtonStyle(&Style.SubtleButtonStyle)
										.IsFocusable(false)
										.OnClicked(this, &SCalyxSocialOverlay::OnDismissClicked)
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("ESC")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.IvoryMuted)
										]
									]
								]
							]

							// Header hairline divider
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SAssignNew(ChatHeaderDivider, SBox)
								.HeightOverride(1.0f)
								[
									SNew(SBorder)
									.BorderImage(&Style.HairlineRuleBrush)
									.Padding(0.0f)
								]
							]

							// Message History / Passive Fade Area (max 60)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(8.0f, 5.0f, 6.0f, 5.0f))
							[
								SAssignNew(ChatScrollContainer, SBox)
								.MaxDesiredHeight(152.0f)
								[
									SAssignNew(ChatScrollBox, SScrollBox)
									.Style(&Style.ScrollBoxStyle)
									.ScrollBarStyle(&Style.ScrollBarStyle)
									.ScrollBarThickness(FVector2f(4.0f, 4.0f))
									.ScrollBarPadding(FMargin(3.0f, 0.0f, 0.0f, 0.0f))
									.ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
								]
							]

							// Empty state hint (shown only when chat is open and history is empty)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(12.0f, 2.0f, 12.0f, 6.0f))
							[
								SAssignNew(ChatEmptyHintText, STextBlock)
								.Text(FText::FromString(TEXT("No messages yet. Type plain text, /say, /party, or /invite <name>.")))
								.Font(Style.FontSmall)
								.ColorAndOpacity(P.IvoryMuted)
								.AutoWrapText(true)
								.Visibility(EVisibility::Collapsed)
							]

							// Private Notice Strip (shared for chat / party / profile errors, rate limits, notices)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(8.0f, 0.0f, 8.0f, 6.0f))
							[
								SAssignNew(NoticeBorder, SBorder)
								.BorderImage(&Style.NoticeInfoBrush)
								.Padding(FMargin(8.0f, 5.0f))
								.Visibility(EVisibility::Collapsed)
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Top)
									.Padding(FMargin(0.0f, 1.0f, 6.0f, 0.0f))
									[
										SAssignNew(NoticeIconText, STextBlock)
										.Text(FText::FromString(TEXT("\u25C6")))
										.Font(Style.FontSmallBold)
										.ColorAndOpacity(P.TealBright)
									]
									+ SHorizontalBox::Slot()
									.FillWidth(1.0f)
									.VAlign(VAlign_Center)
									[
										SAssignNew(NoticeBodyText, STextBlock)
										.Font(Style.FontSmall)
										.ColorAndOpacity(P.Ivory)
										.AutoWrapText(true)
										.ShadowOffset(FVector2D(1.0f, 1.0f))
										.ShadowColorAndOpacity(P.Shadow)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f))
									[
										SAssignNew(NoticeCloseButton, SButton)
										.ButtonStyle(&Style.SubtleButtonStyle)
										.IsFocusable(false)
										.OnClicked(this, &SCalyxSocialOverlay::OnDismissNoticeClicked)
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("\u00D7")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.IvoryMuted)
										]
									]
								]
							]

							// Chat Composer Bar + Discoverable Slash-Command Hint (visible when chat is open)
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SAssignNew(ChatComposerBox, SBox)
								.Padding(FMargin(8.0f, 0.0f, 8.0f, 7.0f))
								[
									SNew(SVerticalBox)
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
										[
											SAssignNew(ChannelButton, SButton)
											.ButtonStyle(&Style.BrassButtonStyle)
											.IsFocusable(false)
											.OnClicked(this, &SCalyxSocialOverlay::OnChannelToggleClicked)
											[
												SNew(SBox)
												.MinDesiredWidth(44.0f)
												.HAlign(HAlign_Center)
												[
													SAssignNew(ChannelButtonText, STextBlock)
													.Text(FText::FromString(TEXT("SAY")))
													.Font(Style.FontLabel)
													.ColorAndOpacity(P.BrassBright)
												]
											]
										]
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.VAlign(VAlign_Center)
										[
											SAssignNew(ChatInputBox, SEditableTextBox)
											.Style(&Style.InputStyle)
											.HintText(FText::FromString(TEXT("Message \u00B7 /say  /party  /invite <name>")))
											.ClearKeyboardFocusOnCommit(false)
											.RevertTextOnEscape(false)
											.MaximumLength(CalyxSocialUI::ChatInputSoftMaxLength)
											.OnTextCommitted(this, &SCalyxSocialOverlay::OnChatTextCommitted)
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										.Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f))
										[
											SNew(SButton)
											.ButtonStyle(&Style.BrassButtonStyle)
											.IsFocusable(false)
											.OnClicked(this, &SCalyxSocialOverlay::OnSendButtonClicked)
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("SEND")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.Ivory)
											]
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(2.0f, 4.0f, 2.0f, 0.0f))
									[
										SAssignNew(ChatCommandHintText, STextBlock)
										.Text(FText::FromString(TEXT("Commands: /say  /party  /invite <name>  /accept  /decline")))
										.Font(Style.FontMicro)
										.ColorAndOpacity(P.IvoryMuted)
									]
								]
							]
						]
					]
				]

				// ---------------------------------------------------------------- Top-right Standalone Pending Invite Banner
				// Shown only when Players panel is CLOSED and the local player has an incoming private party invite.
				// HitTestInvisible during gameplay mouse-look; clickable when cursor is free or chat is open.
				+ SOverlay::Slot()
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Top)
				.Padding(FMargin(0.0f, 22.0f, 28.0f, 0.0f))
				[
					SAssignNew(StandaloneInviteRootBox, SBox)
					.WidthOverride(336.0f)
					.Visibility(EVisibility::Collapsed)
					[
						SNew(SBorder)
						.BorderImage(&Style.InviteCardBrush)
						.Padding(0.0f)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(SBox)
								.HeightOverride(2.0f)
								[
									SNew(SBorder)
									.BorderImage(&Style.TealRuleBrush)
									.Padding(0.0f)
								]
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(10.0f, 7.0f, 10.0f, 8.0f))
							[
								SNew(SVerticalBox)
								+ SVerticalBox::Slot()
								.AutoHeight()
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("\u25C6")))
										.Font(Style.FontSmallBold)
										.ColorAndOpacity(P.TealBright)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("PARTY INVITE")))
										.Font(Style.FontTitle)
										.ColorAndOpacity(P.Ivory)
									]
									+ SHorizontalBox::Slot()
									.FillWidth(1.0f)
									[
										SNew(SSpacer)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SAssignNew(StandaloneInviteTimerText, STextBlock)
										.Text(FText::FromString(TEXT("30s")))
										.Font(Style.FontLabel)
										.ColorAndOpacity(P.BrassBright)
									]
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(0.0f, 4.0f, 0.0f, 6.0f))
								[
									SAssignNew(StandaloneInviteMessageText, STextBlock)
									.Font(Style.FontSmall)
									.ColorAndOpacity(P.IvorySoft)
									.AutoWrapText(true)
									.ShadowOffset(FVector2D(1.0f, 1.0f))
									.ShadowColorAndOpacity(P.Shadow)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
									[
										SNew(SButton)
										.ButtonStyle(&Style.TealButtonStyle)
										.IsFocusable(false)
										.OnClicked(this, &SCalyxSocialOverlay::OnAcceptInviteClicked)
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("ACCEPT")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.Ivory)
										]
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SNew(SButton)
										.ButtonStyle(&Style.SubtleButtonStyle)
										.IsFocusable(false)
										.OnClicked(this, &SCalyxSocialOverlay::OnDeclineInviteClicked)
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("DECLINE")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.IvorySoft)
										]
									]
									+ SHorizontalBox::Slot()
									.FillWidth(1.0f)
									[
										SNew(SSpacer)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SAssignNew(StandaloneInviteHintText, STextBlock)
										.Text(FText::FromString(TEXT("P or /accept")))
										.Font(Style.FontMicro)
										.ColorAndOpacity(P.IvoryMuted)
									]
								]
							]
						]
					]
				]

				// ---------------------------------------------------------------- Top-right Players Panel (P)
				// Mirrors Top-Left Objective margin (28, 22); sized cleanly for 960x540, 1152x720, and 1080p+.
				+ SOverlay::Slot()
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Top)
				.Padding(FMargin(0.0f, 22.0f, 28.0f, 0.0f))
				[
					SAssignNew(PlayersRootBox, SBox)
					.WidthOverride(354.0f)
					.Visibility(EVisibility::Collapsed)
					[
						SAssignNew(PlayersFrameBorder, SBorder)
						.BorderImage(&Style.PanelBrush)
						.Padding(0.0f)
						[
							SNew(SVerticalBox)

							// Fine top brass trim
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(SBox)
								.HeightOverride(2.0f)
								[
									SNew(SBorder)
									.BorderImage(&Style.BrassRuleBrush)
									.Padding(0.0f)
								]
							]

							// Players Header
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(10.0f, 6.0f, 8.0f, 5.0f))
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
								[
									SNew(STextBlock)
									.Text(FText::FromString(TEXT("\u25C6")))
									.Font(Style.FontSmallBold)
									.ColorAndOpacity(P.Brass)
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SNew(STextBlock)
									.Text(FText::FromString(TEXT("PLAYERS")))
									.Font(Style.FontTitle)
									.ColorAndOpacity(P.Ivory)
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
								[
									SAssignNew(RosterCountText, STextBlock)
									.Text(FText::FromString(TEXT("0 ONLINE")))
									.Font(Style.FontLabel)
									.ColorAndOpacity(P.TealBright)
								]
								+ SHorizontalBox::Slot()
								.FillWidth(1.0f)
								[
									SNew(SSpacer)
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
								[
									SNew(SButton)
									.ButtonStyle(&Style.SubtleButtonStyle)
									.IsFocusable(false)
									.OnClicked(this, &SCalyxSocialOverlay::OnToggleChatClicked)
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("CHAT")))
										.Font(Style.FontLabel)
										.ColorAndOpacity(P.IvorySoft)
									]
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SNew(SButton)
									.ButtonStyle(&Style.SubtleButtonStyle)
									.IsFocusable(false)
									.OnClicked(this, &SCalyxSocialOverlay::OnDismissClicked)
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("ESC")))
										.Font(Style.FontLabel)
										.ColorAndOpacity(P.IvoryMuted)
									]
								]
							]

							// Divider
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(SBox)
								.HeightOverride(1.0f)
								[
									SNew(SBorder)
									.BorderImage(&Style.HairlineRuleBrush)
									.Padding(0.0f)
								]
							]

							// Pinned Incoming Party Invite Card inside Players Panel
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(10.0f, 8.0f, 10.0f, 0.0f))
							[
								SAssignNew(PlayersInviteCardBorder, SBorder)
								.BorderImage(&Style.InviteCardBrush)
								.Padding(FMargin(9.0f, 7.0f))
								.Visibility(EVisibility::Collapsed)
								[
									SNew(SVerticalBox)
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										.Padding(FMargin(0.0f, 0.0f, 5.0f, 0.0f))
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("\u25C6")))
											.Font(Style.FontSmallBold)
											.ColorAndOpacity(P.TealBright)
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("PENDING PARTY INVITE")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.TealBright)
										]
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										[
											SNew(SSpacer)
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										[
											SAssignNew(PlayersInviteTimerText, STextBlock)
											.Text(FText::FromString(TEXT("30s")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.BrassBright)
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 3.0f, 0.0f, 6.0f))
									[
										SAssignNew(PlayersInviteMessageText, STextBlock)
										.Font(Style.FontSmall)
										.ColorAndOpacity(P.Ivory)
										.AutoWrapText(true)
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
										[
											SNew(SButton)
											.ButtonStyle(&Style.TealButtonStyle)
											.IsFocusable(false)
											.OnClicked(this, &SCalyxSocialOverlay::OnAcceptInviteClicked)
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("ACCEPT")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.Ivory)
											]
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										[
											SNew(SButton)
											.ButtonStyle(&Style.SubtleButtonStyle)
											.IsFocusable(false)
											.OnClicked(this, &SCalyxSocialOverlay::OnDeclineInviteClicked)
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("DECLINE")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.IvorySoft)
											]
										]
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										[
											SNew(SSpacer)
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("/accept  /decline")))
											.Font(Style.FontMicro)
											.ColorAndOpacity(P.IvoryMuted)
										]
									]
								]
							]

							// Active Party Membership Summary Card (visible whenever in Private Party or Open Tag)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(10.0f, 8.0f, 10.0f, 0.0f))
							[
								SAssignNew(PartySummaryBorder, SBorder)
								.BorderImage(&Style.PartySummaryPrivateBrush)
								.Padding(FMargin(9.0f, 6.0f))
								.Visibility(EVisibility::Collapsed)
								[
									SNew(SVerticalBox)
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										.Padding(FMargin(0.0f, 0.0f, 5.0f, 0.0f))
										[
											SAssignNew(PartySummaryIconText, STextBlock)
											.Text(FText::FromString(TEXT("\u25C6")))
											.Font(Style.FontSmallBold)
											.ColorAndOpacity(P.TealBright)
										]
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.VAlign(VAlign_Center)
										[
											SAssignNew(PartySummaryTitleText, STextBlock)
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.TealBright)
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										.Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f))
										[
											SNew(SButton)
											.ButtonStyle(&Style.CompactEmberButtonStyle)
											.IsFocusable(false)
											.OnClicked(this, &SCalyxSocialOverlay::OnLeavePartyClicked)
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("LEAVE PARTY")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.EmberBright)
											]
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
									[
										SAssignNew(PartySummaryMembersText, STextBlock)
										.Font(Style.FontSmall)
										.ColorAndOpacity(P.IvorySoft)
										.AutoWrapText(true)
									]
								]
							]

							// Editable Identity & Open-Tag Section
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(10.0f, 8.0f, 10.0f, 7.0f))
							[
								SNew(SBorder)
								.BorderImage(&Style.WellBrush)
								.Padding(FMargin(9.0f, 7.0f))
								[
									SNew(SVerticalBox)

									// Display Name Row
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
										[
											SNew(SBox)
											.WidthOverride(56.0f)
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("NAME")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.IvoryMuted)
											]
										]
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.VAlign(VAlign_Center)
										[
											SAssignNew(NameInputBox, SEditableTextBox)
											.Style(&Style.InputStyle)
											.HintText(FText::FromString(TEXT("Display name (1-20 chars)")))
											.ClearKeyboardFocusOnCommit(true)
											.RevertTextOnEscape(false)
											.MaximumLength(CalyxSocialUI::ProfileInputSoftMaxLength)
											.OnTextCommitted(this, &SCalyxSocialOverlay::OnProfileTextCommitted)
										]
									]

									// Manual Open Tag Row (collapsed while in a private invited party so renaming never drops party)
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SAssignNew(OpenTagRowBox, SBox)
										.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
										[
											SNew(SHorizontalBox)
											+ SHorizontalBox::Slot()
											.AutoWidth()
											.VAlign(VAlign_Center)
											.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
											[
												SNew(SBox)
												.WidthOverride(56.0f)
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("OPEN TAG")))
													.Font(Style.FontLabel)
													.ColorAndOpacity(P.IvoryMuted)
												]
											]
											+ SHorizontalBox::Slot()
											.FillWidth(1.0f)
											.VAlign(VAlign_Center)
											[
												SAssignNew(PartyInputBox, SEditableTextBox)
												.Style(&Style.InputStyle)
												.HintText(FText::FromString(TEXT("Optional shared tag (or invite below)")))
												.ClearKeyboardFocusOnCommit(true)
												.RevertTextOnEscape(false)
												.MaximumLength(CalyxSocialUI::ProfileInputSoftMaxLength)
												.OnTextCommitted(this, &SCalyxSocialOverlay::OnProfileTextCommitted)
											]
										]
									]

									// Action Row: Apply + Self Status
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
										[
											SNew(SButton)
											.ButtonStyle(&Style.TealButtonStyle)
											.IsFocusable(false)
											.OnClicked(this, &SCalyxSocialOverlay::OnApplyProfileClicked)
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("APPLY")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.Ivory)
											]
										]
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										[
											SNew(SSpacer)
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										[
											SAssignNew(SelfStatusText, STextBlock)
											.Text(FText::FromString(TEXT("\u25C6 ONLINE")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.TealBright)
										]
									]
								]
							]

							// Players-panel inline Notice Mirror (when Players is open and Chat is closed)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(10.0f, 0.0f, 10.0f, 6.0f))
							[
								SAssignNew(PlayersNoticeBorder, SBorder)
								.BorderImage(&Style.NoticeInfoBrush)
								.Padding(FMargin(8.0f, 5.0f))
								.Visibility(EVisibility::Collapsed)
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Top)
									.Padding(FMargin(0.0f, 1.0f, 6.0f, 0.0f))
									[
										SAssignNew(PlayersNoticeIconText, STextBlock)
										.Text(FText::FromString(TEXT("\u25C6")))
										.Font(Style.FontSmallBold)
										.ColorAndOpacity(P.TealBright)
									]
									+ SHorizontalBox::Slot()
									.FillWidth(1.0f)
									.VAlign(VAlign_Center)
									[
										SAssignNew(PlayersNoticeBodyText, STextBlock)
										.Font(Style.FontSmall)
										.ColorAndOpacity(P.Ivory)
										.AutoWrapText(true)
									]
								]
							]

							// Roster Sub-header
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(10.0f, 0.0f, 10.0f, 4.0f))
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SNew(STextBlock)
									.Text(FText::FromString(TEXT("SESSION ROSTER")))
									.Font(Style.FontLabel)
									.ColorAndOpacity(P.IvoryMuted)
								]
								+ SHorizontalBox::Slot()
								.FillWidth(1.0f)
								[
									SNew(SSpacer)
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SAssignNew(RosterPartyHintText, STextBlock)
									.Text(FText::FromString(TEXT("NO PARTY")))
									.Font(Style.FontLabel)
									.ColorAndOpacity(P.IvoryMuted)
								]
							]

							// Roster Scroll List (compact max height so 960x540 & 1152x720 never clip combat dock)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(10.0f, 0.0f, 8.0f, 6.0f))
							[
								SNew(SBox)
								.MaxDesiredHeight(184.0f)
								[
									SAssignNew(RosterScrollBox, SScrollBox)
									.Style(&Style.ScrollBoxStyle)
									.ScrollBarStyle(&Style.ScrollBarStyle)
									.ScrollBarThickness(FVector2f(4.0f, 4.0f))
									.ScrollBarPadding(FMargin(3.0f, 0.0f, 0.0f, 0.0f))
									.ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
								]
							]

							// Discoverable Slash Command Footer in Players Panel
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(10.0f, 0.0f, 10.0f, 8.0f))
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("Chat: /invite <name>  /accept  /decline  /leave  /party")))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvoryMuted)
							]
						]
					]
				]
			]
		];

		SetVisibility(EVisibility::Collapsed);
	}

	virtual bool SupportsKeyboardFocus() const override { return true; }

	virtual FReply OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override
	{
		const FKey Key = InKeyEvent.GetKey();
		if (Key == EKeys::Escape && !InKeyEvent.IsRepeat())
		{
			if (TSharedPtr<FCalyxSocialPanel> Pinned = Owner.Pin())
			{
				if (Pinned->IsOpen())
				{
					Pinned->HandleDismissFromUi();
					return FReply::Handled();
				}
			}
		}

		// Allow P to close Players panel when not actively typing inside an input box.
		if (Key == EKeys::P && !InKeyEvent.IsRepeat()
			&& !InKeyEvent.IsAltDown() && !InKeyEvent.IsControlDown()
			&& !IsAnyTextBoxFocused())
		{
			if (TSharedPtr<FCalyxSocialPanel> Pinned = Owner.Pin())
			{
				if (Pinned->bPlayersOpen)
				{
					Pinned->HandleTogglePlayersFromUi();
					return FReply::Handled();
				}
			}
		}

		return SCompoundWidget::OnPreviewKeyDown(MyGeometry, InKeyEvent);
	}

	void SetScale(float NewScale)
	{
		CurrentScale = NewScale;
	}

	bool IsAnyTextBoxFocused() const
	{
		return (ChatInputBox.IsValid() && ChatInputBox->HasKeyboardFocus())
			|| (NameInputBox.IsValid() && NameInputBox->HasKeyboardFocus())
			|| (PartyInputBox.IsValid() && PartyInputBox->HasKeyboardFocus());
	}

	bool HasAnyPanelFocus() const
	{
		if (!FSlateApplication::IsInitialized())
		{
			return false;
		}
		return FSlateApplication::Get().HasFocusedDescendants(AsShared()) || HasKeyboardFocus();
	}

	bool IsCursorOverOpenPanel() const
	{
		if (!FSlateApplication::IsInitialized())
		{
			return false;
		}
		const FVector2f CursorPos = FSlateApplication::Get().GetCursorPos();
		if (bChatVisualOpen && ChatRootBox.IsValid() && ChatRootBox->GetTickSpaceGeometry().IsUnderLocation(CursorPos))
		{
			return true;
		}
		if (bPlayersVisualOpen && PlayersRootBox.IsValid() && PlayersRootBox->GetTickSpaceGeometry().IsUnderLocation(CursorPos))
		{
			return true;
		}
		if (bStandaloneInviteInteractive
			&& StandaloneInviteRootBox.IsValid()
			&& StandaloneInviteRootBox->GetTickSpaceGeometry().IsUnderLocation(CursorPos))
		{
			return true;
		}
		return false;
	}

	void RequestDeferredFocus(CalyxSocialUI::EDeferredFocusTarget Target, int32 InSlateUserIndex)
	{
		PendingFocus = Target;
		PendingFocusUserIndex = InSlateUserIndex;
		PendingFocusAttempts = 0;

		if (!DeferredFocusTimer.IsValid() && PendingFocus != CalyxSocialUI::EDeferredFocusTarget::None)
		{
			DeferredFocusTimer = RegisterActiveTimer(
				0.0f,
				FWidgetActiveTimerDelegate::CreateSP(this, &SCalyxSocialOverlay::HandleDeferredFocusTimer));
		}
	}

	void CancelDeferredFocus()
	{
		PendingFocus = CalyxSocialUI::EDeferredFocusTarget::None;
		PendingFocusAttempts = 0;
		if (DeferredFocusTimer.IsValid())
		{
			UnRegisterActiveTimer(DeferredFocusTimer.ToSharedRef());
			DeferredFocusTimer.Reset();
		}
	}

	void ClearChatInput()
	{
		if (ChatInputBox.IsValid())
		{
			ChatInputBox->SetText(FText::GetEmpty());
		}
	}

	void SetNameReadOnly(bool bReadOnly)
	{
		if (NameInputBox) NameInputBox->SetIsReadOnly(bReadOnly);
	}

	void SyncProfileInputs(
		const FString& DisplayName,
		const FString& PartyLabel,
		bool bSelfAway,
		bool bInInvitedParty,
		bool bForceOverwrite)
	{
		bSelfInInvitedParty = bInInvitedParty;

		if (NameInputBox.IsValid() && (bForceOverwrite || !NameInputBox->HasKeyboardFocus()))
		{
			NameInputBox->SetText(FText::FromString(DisplayName));
		}
		if (OpenTagRowBox.IsValid())
		{
			OpenTagRowBox->SetVisibility(bInInvitedParty ? EVisibility::Collapsed : EVisibility::Visible);
		}
		if (!bInInvitedParty && PartyInputBox.IsValid() && (bForceOverwrite || !PartyInputBox->HasKeyboardFocus()))
		{
			PartyInputBox->SetText(FText::FromString(PartyLabel));
		}
		if (SelfStatusText.IsValid())
		{
			SelfStatusText->SetText(FText::FromString(bSelfAway ? TEXT("\u25C7 AWAY") : TEXT("\u25C6 ONLINE")));
			SelfStatusText->SetColorAndOpacity(bSelfAway ? Style.Colors.Brass : Style.Colors.TealBright);
		}
	}

	void SyncPartyMembership(const CalyxSocialUI::FPartyMembershipSnapshot& Membership)
	{
		if (Membership == CachedMembership)
		{
			return;
		}
		CachedMembership = Membership;

		if (PartySummaryBorder.IsValid())
		{
			if (!Membership.bInParty)
			{
				PartySummaryBorder->SetVisibility(EVisibility::Collapsed);
			}
			else
			{
				PartySummaryBorder->SetVisibility(EVisibility::Visible);
				PartySummaryBorder->SetBorderImage(Membership.bInInvitedParty
					? static_cast<const FSlateBrush*>(&Style.PartySummaryPrivateBrush)
					: static_cast<const FSlateBrush*>(&Style.PartySummaryOpenBrush));

				const FLinearColor Accent = Membership.bInInvitedParty ? Style.Colors.TealBright : Style.Colors.BrassBright;
				const FString Title = Membership.bInInvitedParty
					? FString::Printf(TEXT("PRIVATE PARTY \u00B7 %d/%d"), Membership.MemberCount, CalyxParty::MaxPartySize)
					: FString::Printf(TEXT("OPEN TAG \u00B7 %s (%d)"), *Membership.PartyLabel, Membership.MemberCount);

				PartySummaryIconText->SetColorAndOpacity(Accent);
				PartySummaryTitleText->SetText(FText::FromString(Title));
				PartySummaryTitleText->SetColorAndOpacity(Accent);
				PartySummaryMembersText->SetText(FText::FromString(Membership.MemberSummary));
			}
		}

		if (RosterPartyHintText.IsValid())
		{
			if (!Membership.bInParty)
			{
				RosterPartyHintText->SetText(FText::FromString(TEXT("NO PARTY")));
				RosterPartyHintText->SetColorAndOpacity(Style.Colors.IvoryMuted);
			}
			else if (Membership.bInInvitedParty)
			{
				RosterPartyHintText->SetText(FText::FromString(
					FString::Printf(TEXT("PRIVATE \u00B7 %d/%d"), Membership.MemberCount, CalyxParty::MaxPartySize)));
				RosterPartyHintText->SetColorAndOpacity(Style.Colors.TealBright);
			}
			else
			{
				RosterPartyHintText->SetText(FText::FromString(
					FString::Printf(TEXT("OPEN: %s"), *Membership.PartyLabel)));
				RosterPartyHintText->SetColorAndOpacity(Style.Colors.BrassBright);
			}
		}
	}

	void SyncPendingInvite(const CalyxSocialUI::FPendingInviteSnapshot& Invite)
	{
		if (Invite == CachedPendingInvite)
		{
			return;
		}
		CachedPendingInvite = Invite;

		if (!Invite.bValid)
		{
			return;
		}

		const FString TimerLabel = FString::Printf(TEXT("%ds"), Invite.RemainingWholeSeconds);
		const FString BodyLabel = FString::Printf(TEXT("%s invited you to a private party."), *Invite.SenderDisplayName);

		if (StandaloneInviteTimerText.IsValid())
		{
			StandaloneInviteTimerText->SetText(FText::FromString(TimerLabel));
		}
		if (StandaloneInviteMessageText.IsValid())
		{
			StandaloneInviteMessageText->SetText(FText::FromString(BodyLabel));
		}
		if (PlayersInviteTimerText.IsValid())
		{
			PlayersInviteTimerText->SetText(FText::FromString(TimerLabel));
		}
		if (PlayersInviteMessageText.IsValid())
		{
			PlayersInviteMessageText->SetText(FText::FromString(BodyLabel));
		}
	}

	void UpdateChannelAppearance(
		ECalyxChatChannel Channel,
		bool bInParty,
		bool bInInvitedParty,
		const FString& PartyLabel,
		bool bHasPendingInvite)
	{
		if (bHasCachedChannelAppearance
			&& CachedChannel == Channel
			&& bCachedChannelInParty == bInParty
			&& bCachedChannelInInvited == bInInvitedParty
			&& CachedChannelPartyLabel == PartyLabel
			&& bCachedChannelHasInvite == bHasPendingInvite)
		{
			return;
		}
		bHasCachedChannelAppearance = true;
		CachedChannel = Channel;
		bCachedChannelInParty = bInParty;
		bCachedChannelInInvited = bInInvitedParty;
		CachedChannelPartyLabel = PartyLabel;
		bCachedChannelHasInvite = bHasPendingInvite;

		const bool bParty = (Channel == ECalyxChatChannel::Party);
		if (ChannelButton.IsValid())
		{
			ChannelButton->SetButtonStyle(bParty ? &Style.TealButtonStyle : &Style.BrassButtonStyle);
		}
		if (ChannelButtonText.IsValid())
		{
			ChannelButtonText->SetText(FText::FromString(bParty ? TEXT("PARTY") : TEXT("SAY")));
			ChannelButtonText->SetColorAndOpacity(bParty ? Style.Colors.TealBright : Style.Colors.BrassBright);
		}
		if (ChatHeaderContextText.IsValid())
		{
			FString Label;
			if (bParty)
			{
				Label = bInInvitedParty
					? TEXT("PRIVATE PARTY")
					: FString::Printf(TEXT("OPEN PARTY \u00B7 %s"), *PartyLabel);
			}
			else if (bInInvitedParty)
			{
				Label = TEXT("SAY \u00B7 Private Party");
			}
			else if (bInParty && !PartyLabel.IsEmpty())
			{
				Label = FString::Printf(TEXT("SAY \u00B7 Open: %s"), *PartyLabel);
			}
			else
			{
				Label = TEXT("SAY");
			}
			ChatHeaderContextText->SetText(FText::FromString(Label));
			ChatHeaderContextText->SetColorAndOpacity(bParty ? Style.Colors.TealBright : Style.Colors.IvoryMuted);
		}
		if (ChatInputBox.IsValid())
		{
			ChatInputBox->SetHintText(FText::FromString(
				CalyxSocialUI::BuildChatHintText(Channel, bInParty, bHasPendingInvite)));
		}
		if (ChatCommandHintText.IsValid())
		{
			ChatCommandHintText->SetText(FText::FromString(
				CalyxSocialUI::BuildCommandReferenceLine(bInParty, bHasPendingInvite)));
			ChatCommandHintText->SetColorAndOpacity(bHasPendingInvite ? Style.Colors.TealBright : Style.Colors.IvoryMuted);
		}
	}

	void SyncMessages(
		const TArray<FCalyxChatMessage>& VisibleMessages,
		const FString& SelfGuestId,
		double NowSeconds,
		bool bInitialSnapshot,
		bool bChatOpen)
	{
		const int32 MaxCount = FMath::Min(VisibleMessages.Num(), CalyxSocial::MaxChatHistory);
		const int32 StartIndex = VisibleMessages.Num() - MaxCount;

		// Preserve receive timestamps for existing message IDs; stamp newly arriving ones.
		TMap<int32, double> ExistingTimes;
		ExistingTimes.Reserve(ChatRows.Num());
		for (const FChatRow& Row : ChatRows)
		{
			if (Row.MessageId > 0)
			{
				ExistingTimes.Add(Row.MessageId, Row.LocalReceivedTime);
			}
		}

		// Quick signature check to avoid touching row widgets when nothing changed.
		bool bChanged = (MaxCount != ActiveChatRowCount);
		if (!bChanged)
		{
			for (int32 i = 0; i < MaxCount; ++i)
			{
				const FCalyxChatMessage& Msg = VisibleMessages[StartIndex + i];
				const FChatRow& Row = ChatRows[i];
				if (Row.MessageId != Msg.MessageId
					|| Row.Channel != Msg.Channel
					|| Row.SenderName != Msg.SenderDisplayName
					|| Row.Text != Msg.Text)
				{
					bChanged = true;
					break;
				}
			}
		}

		if (!bChanged)
		{
			return;
		}

		bool bHasBrandNewMessage = false;
		EnsureChatRowPoolSize(MaxCount);

		for (int32 i = 0; i < MaxCount; ++i)
		{
			const FCalyxChatMessage& Msg = VisibleMessages[StartIndex + i];
			FChatRow& Row = ChatRows[i];

			double ReceivedAt = NowSeconds;
			if (const double* FoundTime = ExistingTimes.Find(Msg.MessageId))
			{
				ReceivedAt = *FoundTime;
			}
			else if (bInitialSnapshot)
			{
				// Pre-existing history on initial attach should not flash as freshly arrived.
				ReceivedAt = NowSeconds - CalyxSocialUI::PassiveMessageTotalSeconds - 1.0;
			}
			else
			{
				bHasBrandNewMessage = true;
			}

			const bool bIsParty = (Msg.Channel == ECalyxChatChannel::Party);
			const bool bIsSelf = !SelfGuestId.IsEmpty() && Msg.SenderGuestId == SelfGuestId;

			Row.MessageId = Msg.MessageId;
			Row.Channel = Msg.Channel;
			Row.SenderName = Msg.SenderDisplayName;
			Row.Text = Msg.Text;
			Row.LocalReceivedTime = ReceivedAt;

			Row.AccentBorder->SetBorderImage(bIsParty ? &Style.TealRuleBrush : &Style.BrassRuleBrush);
			Row.ChannelText->SetText(FText::FromString(bIsParty ? TEXT("PARTY") : TEXT("SAY")));
			Row.ChannelText->SetColorAndOpacity(bIsParty ? Style.Colors.TealBright : Style.Colors.Brass);

			Row.SenderText->SetText(FText::FromString(Msg.SenderDisplayName + TEXT(":")));
			Row.SenderText->SetColorAndOpacity(
				bIsParty ? Style.Colors.TealBright : (bIsSelf ? Style.Colors.BrassBright : Style.Colors.Ivory));

			Row.BodyText->SetText(FText::FromString(Msg.Text));
			Row.BodyText->SetColorAndOpacity(bIsParty ? Style.Colors.Ivory : Style.Colors.IvorySoft);
		}

		ActiveChatRowCount = MaxCount;
		for (int32 i = ActiveChatRowCount; i < ChatRows.Num(); ++i)
		{
			ChatRows[i].RootBorder->SetVisibility(EVisibility::Collapsed);
		}

		if (ChatScrollBox.IsValid() && (bHasBrandNewMessage || bChatOpen))
		{
			ChatScrollBox->ScrollToEnd();
		}
	}

	void SyncRoster(
		const TArray<FCalyxRosterEntry>& Entries,
		const FString& PendingSenderGuestId,
		bool bSelfPartyFull)
	{
		if (CalyxSocialUI::AreRosterListsEqual(Entries, CachedRoster)
			&& PendingSenderGuestId == CachedRosterPendingSenderId
			&& bSelfPartyFull == bCachedRosterSelfPartyFull)
		{
			return;
		}
		CachedRoster = Entries;
		CachedRosterPendingSenderId = PendingSenderGuestId;
		bCachedRosterSelfPartyFull = bSelfPartyFull;

		int32 AwayCount = 0;
		for (const FCalyxRosterEntry& Entry : Entries)
		{
			if (Entry.bAway)
			{
				++AwayCount;
			}
		}

		if (RosterCountText.IsValid())
		{
			const FString Summary = AwayCount > 0
				? FString::Printf(TEXT("%d ONLINE \u00B7 %d AWAY"), Entries.Num() - AwayCount, AwayCount)
				: FString::Printf(TEXT("%d ONLINE"), Entries.Num());
			RosterCountText->SetText(FText::FromString(Summary));
		}

		EnsureRosterRowPoolSize(Entries.Num());

		for (int32 i = 0; i < Entries.Num(); ++i)
		{
			const FCalyxRosterEntry& Entry = Entries[i];
			FRosterRow& Row = RosterRows[i];
			Row.GuestId = Entry.GuestId;

			const bool bIsPendingInviter = !Entry.bIsSelf && !PendingSenderGuestId.IsEmpty() && Entry.GuestId == PendingSenderGuestId;

			Row.RootBorder->SetVisibility(EVisibility::Visible);
			if (Entry.bIsSelf)
			{
				Row.RootBorder->SetBorderImage(&Style.RosterSelfRowBrush);
			}
			else if (Entry.bSameParty && Entry.bInInvitedParty)
			{
				Row.RootBorder->SetBorderImage(&Style.RosterPartyRowBrush);
			}
			else
			{
				Row.RootBorder->SetBorderImage(&Style.RosterRowBrush);
			}
			Row.RootBorder->SetRenderOpacity(Entry.bAway ? 0.72f : 1.0f);

			Row.StatusIconText->SetText(FText::FromString(Entry.bAway ? TEXT("\u25C7") : TEXT("\u25C6")));
			Row.StatusIconText->SetColorAndOpacity(Entry.bAway ? Style.Colors.Brass : Style.Colors.TealBright);

			Row.NameText->SetText(FText::FromString(Entry.DisplayName));
			Row.NameText->SetColorAndOpacity(
				Entry.bIsSelf
					? Style.Colors.BrassBright
					: (Entry.bAway ? Style.Colors.IvoryMuted : (Entry.bSameParty ? Style.Colors.TealBright : Style.Colors.Ivory)));

			Row.AwayBadgeBorder->SetVisibility(Entry.bAway ? EVisibility::Visible : EVisibility::Collapsed);

			// Accurate membership badge: Private Party (own vs other) vs Open Tag (own vs other) vs Pending Inviter.
			if (bIsPendingInviter)
			{
				Row.PartyBadgeBorder->SetVisibility(EVisibility::Visible);
				Row.PartyBadgeBorder->SetBorderImage(&Style.BadgePartyPrivateBrush);
				Row.PartyBadgeText->SetText(FText::FromString(TEXT("INVITED YOU")));
				Row.PartyBadgeText->SetColorAndOpacity(Style.Colors.TealBright);
			}
			else if (Entry.bInInvitedParty)
			{
				Row.PartyBadgeBorder->SetVisibility(EVisibility::Visible);
				if (Entry.bSameParty)
				{
					Row.PartyBadgeBorder->SetBorderImage(&Style.BadgePartyPrivateBrush);
					Row.PartyBadgeText->SetText(FText::FromString(Entry.bIsSelf ? TEXT("PRIVATE PARTY") : TEXT("YOUR PARTY")));
					Row.PartyBadgeText->SetColorAndOpacity(Style.Colors.TealBright);
				}
				else
				{
					// Do not leak another private party's internal identity or members.
					Row.PartyBadgeBorder->SetBorderImage(&Style.BadgePartyOtherBrush);
					Row.PartyBadgeText->SetText(FText::FromString(TEXT("IN PARTY")));
					Row.PartyBadgeText->SetColorAndOpacity(Style.Colors.IvoryMuted);
				}
			}
			else if (!Entry.PartyLabel.IsEmpty())
			{
				Row.PartyBadgeBorder->SetVisibility(EVisibility::Visible);
				if (Entry.bSameParty)
				{
					Row.PartyBadgeBorder->SetBorderImage(&Style.BadgePartyOpenBrush);
					Row.PartyBadgeText->SetText(FText::FromString(FString::Printf(TEXT("OPEN \u00B7 %s"), *Entry.PartyLabel)));
					Row.PartyBadgeText->SetColorAndOpacity(Style.Colors.BrassBright);
				}
				else
				{
					Row.PartyBadgeBorder->SetBorderImage(&Style.BadgePartyOtherBrush);
					Row.PartyBadgeText->SetText(FText::FromString(FString::Printf(TEXT("TAG \u00B7 %s"), *Entry.PartyLabel)));
					Row.PartyBadgeText->SetColorAndOpacity(Style.Colors.IvoryMuted);
				}
			}
			else
			{
				Row.PartyBadgeBorder->SetVisibility(EVisibility::Collapsed);
			}

			if (Entry.bIsSelf)
			{
				Row.SelfTagText->SetVisibility(EVisibility::Visible);
				Row.InviteButton->SetVisibility(EVisibility::Collapsed);
				Row.MuteButton->SetVisibility(EVisibility::Collapsed);
			}
			else
			{
				Row.SelfTagText->SetVisibility(EVisibility::Collapsed);

				// Action button: Accept if this player invited us; Invite if eligible; hidden if already in our private party.
				if (bIsPendingInviter)
				{
					Row.bInviteButtonAccepts = true;
					Row.InviteButton->SetVisibility(EVisibility::Visible);
					Row.InviteButton->SetEnabled(true);
					Row.InviteButton->SetButtonStyle(&Style.CompactTealButtonStyle);
					Row.InviteButtonText->SetText(FText::FromString(TEXT("ACCEPT")));
					Row.InviteButtonText->SetColorAndOpacity(Style.Colors.Ivory);
					Row.InviteButton->SetToolTipText(FText::FromString(TEXT("Accept private party invite")));
				}
				else if (Entry.bSameParty && Entry.bInInvitedParty)
				{
					Row.bInviteButtonAccepts = false;
					Row.InviteButton->SetVisibility(EVisibility::Collapsed);
				}
				else
				{
					Row.bInviteButtonAccepts = false;
					const bool bCanInvite = !Entry.bAway && !Entry.bInInvitedParty && !bSelfPartyFull;
					Row.InviteButton->SetVisibility(EVisibility::Visible);
					Row.InviteButton->SetEnabled(bCanInvite);
					Row.InviteButton->SetButtonStyle(bCanInvite ? &Style.CompactTealButtonStyle : &Style.CompactSubtleButtonStyle);
					Row.InviteButtonText->SetText(FText::FromString(TEXT("INVITE")));
					Row.InviteButtonText->SetColorAndOpacity(bCanInvite ? Style.Colors.TealBright : Style.Colors.IvoryMuted);

					if (Entry.bAway)
					{
						Row.InviteButton->SetToolTipText(FText::FromString(TEXT("Player is currently away")));
					}
					else if (Entry.bInInvitedParty)
					{
						Row.InviteButton->SetToolTipText(FText::FromString(TEXT("Already in another private party")));
					}
					else if (bSelfPartyFull)
					{
						Row.InviteButton->SetToolTipText(FText::FromString(TEXT("Your party is full (20/20)")));
					}
					else
					{
						Row.InviteButton->SetToolTipText(FText::FromString(TEXT("Invite to private party")));
					}
				}

				Row.MuteButton->SetVisibility(EVisibility::Visible);
				Row.MuteButton->SetButtonStyle(Entry.bIsMuted ? &Style.CompactEmberButtonStyle : &Style.CompactSubtleButtonStyle);
				Row.MuteButtonText->SetText(FText::FromString(Entry.bIsMuted ? TEXT("UNMUTE") : TEXT("MUTE")));
				Row.MuteButtonText->SetColorAndOpacity(Entry.bIsMuted ? Style.Colors.EmberBright : Style.Colors.IvorySoft);
			}
		}

		for (int32 i = Entries.Num(); i < RosterRows.Num(); ++i)
		{
			RosterRows[i].RootBorder->SetVisibility(EVisibility::Collapsed);
		}
	}

	void SetActiveNotice(bool bHasNotice, ECalyxSocialNoticeKind Kind, const FString& Message)
	{
		bNoticePresent = bHasNotice;

		if (!bHasNotice)
		{
			if (NoticeBorder.IsValid())
			{
				NoticeBorder->SetVisibility(EVisibility::Collapsed);
			}
			if (PlayersNoticeBorder.IsValid())
			{
				PlayersNoticeBorder->SetVisibility(EVisibility::Collapsed);
			}
			return;
		}

		const FSlateBrush* Brush = &Style.NoticeInfoBrush;
		FLinearColor IconColor = Style.Colors.TealBright;
		if (Kind == ECalyxSocialNoticeKind::PartyRequired)
		{
			Brush = &Style.NoticeWarnBrush;
			IconColor = Style.Colors.BrassBright;
		}
		else if (Kind == ECalyxSocialNoticeKind::ValidationError || Kind == ECalyxSocialNoticeKind::RateLimited)
		{
			Brush = &Style.NoticeErrorBrush;
			IconColor = Style.Colors.EmberBright;
		}

		if (NoticeBorder.IsValid())
		{
			NoticeBorder->SetBorderImage(Brush);
			NoticeIconText->SetColorAndOpacity(IconColor);
			NoticeBodyText->SetText(FText::FromString(Message));
		}
		if (PlayersNoticeBorder.IsValid())
		{
			PlayersNoticeBorder->SetBorderImage(Brush);
			PlayersNoticeIconText->SetColorAndOpacity(IconColor);
			PlayersNoticeBodyText->SetText(FText::FromString(Message));
		}
	}

	/**
	 * Lightweight per-frame visual state & opacity update (zero widget reconstruction).
	 * Keeps HUD completely clear when closed in solo, softly fades just-received multiplayer messages,
	 * and shows an unobtrusive top-right incoming party invite banner without stealing mouse-look.
	 */
	void UpdateVisualState(
		bool bChatOpen,
		bool bPlayersOpen,
		bool bExternalSuppressed,
		bool bAllowPassiveFeed,
		bool bCursorCurrentlyFree,
		double NowSeconds,
		double LastNoticeArrivalTime)
	{
		bChatVisualOpen = bChatOpen && !bExternalSuppressed;
		bPlayersVisualOpen = bPlayersOpen && !bExternalSuppressed;

		if (bExternalSuppressed)
		{
			bStandaloneInviteInteractive = false;
			SetVisibility(EVisibility::Collapsed);
			return;
		}

		// Compute notice opacity when closed vs open.
		float NoticeOpacity = 0.0f;
		if (bNoticePresent)
		{
			if (bChatVisualOpen || bPlayersVisualOpen)
			{
				NoticeOpacity = 1.0f;
			}
			else if (bAllowPassiveFeed)
			{
				const double Age = NowSeconds - LastNoticeArrivalTime;
				if (Age >= 0.0 && Age < CalyxSocialUI::PassiveNoticeTotalSeconds)
				{
					NoticeOpacity = (Age <= CalyxSocialUI::PassiveNoticeHoldSeconds)
						? 1.0f
						: static_cast<float>(FMath::Clamp(1.0 - (Age - CalyxSocialUI::PassiveNoticeHoldSeconds) / CalyxSocialUI::PassiveNoticeFadeSeconds, 0.0, 1.0));
				}
			}
		}

		// Update message rows for either full open history or passive fading multiplayer lines.
		int32 VisiblePassiveCount = 0;
		const int32 PassiveFirstEligible = FMath::Max(0, ActiveChatRowCount - CalyxSocialUI::MaxPassiveVisibleMessages);
		for (int32 i = 0; i < ActiveChatRowCount; ++i)
		{
			FChatRow& Row = ChatRows[i];
			if (bChatVisualOpen)
			{
				Row.RootBorder->SetVisibility(EVisibility::Visible);
				Row.RootBorder->SetBorderImage(&Style.TransparentBrush);
				Row.RootBorder->SetRenderOpacity(1.0f);
			}
			else if (bAllowPassiveFeed && i >= PassiveFirstEligible)
			{
				const double Age = NowSeconds - Row.LocalReceivedTime;
				if (Age >= 0.0 && Age < CalyxSocialUI::PassiveMessageTotalSeconds)
				{
					const float Alpha = (Age <= CalyxSocialUI::PassiveMessageHoldSeconds)
						? 1.0f
						: static_cast<float>(FMath::Clamp(1.0 - (Age - CalyxSocialUI::PassiveMessageHoldSeconds) / CalyxSocialUI::PassiveMessageFadeSeconds, 0.0, 1.0));
					Row.RootBorder->SetVisibility(EVisibility::HitTestInvisible);
					Row.RootBorder->SetBorderImage(&Style.PassiveLineBrush);
					Row.RootBorder->SetRenderOpacity(Alpha);
					++VisiblePassiveCount;
				}
				else
				{
					Row.RootBorder->SetVisibility(EVisibility::Collapsed);
				}
			}
			else
			{
				Row.RootBorder->SetVisibility(EVisibility::Collapsed);
			}
		}

		const bool bHasPendingInvite = CachedPendingInvite.bValid;
		const bool bShowStandaloneInvite = bHasPendingInvite && !bPlayersVisualOpen;
		bStandaloneInviteInteractive = bShowStandaloneInvite && (bCursorCurrentlyFree || bChatVisualOpen);

		const bool bShowChatNotice = bNoticePresent && NoticeOpacity > 0.01f && (bChatVisualOpen || !bPlayersVisualOpen);
		const bool bShowPlayersNotice = bNoticePresent && bPlayersVisualOpen && !bChatVisualOpen;
		const bool bShowPassiveChatArea = !bChatVisualOpen && (VisiblePassiveCount > 0 || bShowChatNotice);
		const bool bShowChatContainer = bChatVisualOpen || bShowPassiveChatArea;

		// Root overlay: Collapsed when nothing visible; SelfHitTestInvisible whenever any card is interactive; HitTestInvisible otherwise.
		if (!bShowChatContainer && !bPlayersVisualOpen && !bShowStandaloneInvite)
		{
			SetVisibility(EVisibility::Collapsed);
			return;
		}
		const bool bAnyInteractive = bChatVisualOpen || bPlayersVisualOpen || bStandaloneInviteInteractive;
		SetVisibility(bAnyInteractive ? EVisibility::SelfHitTestInvisible : EVisibility::HitTestInvisible);

		// Chat container visibility and chrome
		if (ChatRootBox.IsValid())
		{
			ChatRootBox->SetVisibility(bShowChatContainer
				? (bChatVisualOpen ? EVisibility::Visible : EVisibility::HitTestInvisible)
				: EVisibility::Collapsed);
		}
		if (ChatFrameBorder.IsValid())
		{
			ChatFrameBorder->SetBorderImage(bChatVisualOpen
				? static_cast<const FSlateBrush*>(&Style.PanelBrush)
				: static_cast<const FSlateBrush*>(&Style.NoBrush));
		}
		if (ChatTopTrim.IsValid())
		{
			ChatTopTrim->SetVisibility(bChatVisualOpen ? EVisibility::Visible : EVisibility::Collapsed);
		}
		if (ChatHeaderBox.IsValid())
		{
			ChatHeaderBox->SetVisibility(bChatVisualOpen ? EVisibility::Visible : EVisibility::Collapsed);
		}
		if (ChatHeaderDivider.IsValid())
		{
			ChatHeaderDivider->SetVisibility(bChatVisualOpen ? EVisibility::Visible : EVisibility::Collapsed);
		}
		if (ChatComposerBox.IsValid())
		{
			ChatComposerBox->SetVisibility(bChatVisualOpen ? EVisibility::Visible : EVisibility::Collapsed);
		}
		if (ChatEmptyHintText.IsValid())
		{
			ChatEmptyHintText->SetVisibility((bChatVisualOpen && ActiveChatRowCount == 0) ? EVisibility::Visible : EVisibility::Collapsed);
		}
		if (ChatScrollContainer.IsValid())
		{
			ChatScrollContainer->SetVisibility((bChatVisualOpen && ActiveChatRowCount > 0) || VisiblePassiveCount > 0
				? (bChatVisualOpen ? EVisibility::Visible : EVisibility::HitTestInvisible)
				: EVisibility::Collapsed);
		}
		if (ChatScrollBox.IsValid())
		{
			ChatScrollBox->SetScrollBarVisibility(bChatVisualOpen ? EVisibility::Visible : EVisibility::Collapsed);
		}
		if (NoticeBorder.IsValid())
		{
			NoticeBorder->SetVisibility(bShowChatNotice
				? (bChatVisualOpen ? EVisibility::Visible : EVisibility::HitTestInvisible)
				: EVisibility::Collapsed);
			NoticeBorder->SetRenderOpacity(NoticeOpacity);
		}
		if (NoticeCloseButton.IsValid())
		{
			NoticeCloseButton->SetVisibility(bChatVisualOpen ? EVisibility::Visible : EVisibility::Collapsed);
		}

		// Standalone pending invite banner (top-right when Players is closed)
		if (StandaloneInviteRootBox.IsValid())
		{
			StandaloneInviteRootBox->SetVisibility(bShowStandaloneInvite
				? (bStandaloneInviteInteractive ? EVisibility::Visible : EVisibility::HitTestInvisible)
				: EVisibility::Collapsed);
		}
		if (StandaloneInviteHintText.IsValid())
		{
			StandaloneInviteHintText->SetText(FText::FromString(
				bStandaloneInviteInteractive ? TEXT("/accept  /decline") : TEXT("P to respond  \u00B7  /accept")));
		}

		// Players panel & pinned invite card visibility
		if (PlayersRootBox.IsValid())
		{
			PlayersRootBox->SetVisibility(bPlayersVisualOpen ? EVisibility::Visible : EVisibility::Collapsed);
		}
		if (PlayersInviteCardBorder.IsValid())
		{
			PlayersInviteCardBorder->SetVisibility((bPlayersVisualOpen && bHasPendingInvite) ? EVisibility::Visible : EVisibility::Collapsed);
		}
		if (PlayersNoticeBorder.IsValid())
		{
			PlayersNoticeBorder->SetVisibility(bShowPlayersNotice ? EVisibility::Visible : EVisibility::Collapsed);
		}
	}

	void ScrollChatToBottom()
	{
		if (ChatScrollBox.IsValid())
		{
			ChatScrollBox->ScrollToEnd();
		}
	}

private:
	struct FChatRow
	{
		TSharedPtr<SBorder> RootBorder;
		TSharedPtr<SBorder> AccentBorder;
		TSharedPtr<STextBlock> ChannelText;
		TSharedPtr<STextBlock> SenderText;
		TSharedPtr<STextBlock> BodyText;
		int32 MessageId = 0;
		ECalyxChatChannel Channel = ECalyxChatChannel::Say;
		FString SenderName;
		FString Text;
		double LocalReceivedTime = -1000.0;
	};

	struct FRosterRow
	{
		TSharedPtr<SBorder> RootBorder;
		TSharedPtr<STextBlock> StatusIconText;
		TSharedPtr<STextBlock> NameText;
		TSharedPtr<SBorder> AwayBadgeBorder;
		TSharedPtr<SBorder> PartyBadgeBorder;
		TSharedPtr<STextBlock> PartyBadgeText;
		TSharedPtr<STextBlock> SelfTagText;
		TSharedPtr<SButton> InviteButton;
		TSharedPtr<STextBlock> InviteButtonText;
		TSharedPtr<SButton> MuteButton;
		TSharedPtr<STextBlock> MuteButtonText;
		FString GuestId;
		bool bInviteButtonAccepts = false;
	};

	void EnsureChatRowPoolSize(int32 Needed)
	{
		const CalyxSocialUI::FPalette& P = Style.Colors;
		while (ChatRows.Num() < Needed)
		{
			FChatRow Row;
			SAssignNew(Row.RootBorder, SBorder)
				.BorderImage(&Style.TransparentBrush)
				.Padding(FMargin(4.0f, 3.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(FMargin(0.0f, 2.0f, 6.0f, 2.0f))
					[
						SNew(SBox)
						.WidthOverride(2.0f)
						[
							SAssignNew(Row.AccentBorder, SBorder)
							.BorderImage(&Style.BrassRuleBrush)
							.Padding(0.0f)
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Top)
					.Padding(FMargin(0.0f, 1.0f, 6.0f, 0.0f))
					[
						SAssignNew(Row.ChannelText, STextBlock)
						.Font(Style.FontLabel)
						.ColorAndOpacity(P.Brass)
						.ShadowOffset(FVector2D(1.0f, 1.0f))
						.ShadowColorAndOpacity(P.Shadow)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Top)
					.Padding(FMargin(0.0f, 0.0f, 5.0f, 0.0f))
					[
						SNew(SBox)
						.MaxDesiredWidth(134.0f)
						.Clipping(EWidgetClipping::ClipToBounds)
						[
							SAssignNew(Row.SenderText, STextBlock)
							.Font(Style.FontBodyBold)
							.ColorAndOpacity(P.Ivory)
							.ShadowOffset(FVector2D(1.0f, 1.0f))
							.ShadowColorAndOpacity(P.Shadow)
						]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Top)
					[
						SAssignNew(Row.BodyText, STextBlock)
						.Font(Style.FontBody)
						.ColorAndOpacity(P.IvorySoft)
						.AutoWrapText(true)
						.ShadowOffset(FVector2D(1.0f, 1.0f))
						.ShadowColorAndOpacity(P.Shadow)
					]
				];

			ChatScrollBox->AddSlot()
				.Padding(FMargin(0.0f, 1.5f))
				[
					Row.RootBorder.ToSharedRef()
				];
			ChatRows.Add(MoveTemp(Row));
		}
	}

	void EnsureRosterRowPoolSize(int32 Needed)
	{
		const CalyxSocialUI::FPalette& P = Style.Colors;
		while (RosterRows.Num() < Needed)
		{
			const int32 RowIndex = RosterRows.Num();
			FRosterRow Row;
			SAssignNew(Row.RootBorder, SBorder)
				.BorderImage(&Style.RosterRowBrush)
				.Padding(FMargin(7.0f, 5.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
					[
						SAssignNew(Row.StatusIconText, STextBlock)
						.Text(FText::FromString(TEXT("\u25C6")))
						.Font(Style.FontSmallBold)
						.ColorAndOpacity(P.TealBright)
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.VAlign(VAlign_Center)
							[
								SNew(SBox)
								.Clipping(EWidgetClipping::ClipToBounds)
								[
									SAssignNew(Row.NameText, STextBlock)
									.Font(Style.FontBodyBold)
									.ColorAndOpacity(P.Ivory)
								]
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
							[
								SAssignNew(Row.AwayBadgeBorder, SBorder)
								.BorderImage(&Style.BadgeAwayBrush)
								.Padding(FMargin(4.0f, 1.0f))
								.Visibility(EVisibility::Collapsed)
								[
									SNew(STextBlock)
									.Text(FText::FromString(TEXT("AWAY")))
									.Font(Style.FontLabel)
									.ColorAndOpacity(P.BrassBright)
								]
							]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							[
								SAssignNew(Row.PartyBadgeBorder, SBorder)
								.BorderImage(&Style.BadgePartyOtherBrush)
								.Padding(FMargin(5.0f, 1.0f))
								.Visibility(EVisibility::Collapsed)
								[
									SAssignNew(Row.PartyBadgeText, STextBlock)
									.Font(Style.FontLabel)
									.ColorAndOpacity(P.IvoryMuted)
								]
							]
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SAssignNew(Row.SelfTagText, STextBlock)
							.Text(FText::FromString(TEXT("YOU")))
							.Font(Style.FontLabel)
							.ColorAndOpacity(P.Brass)
							.Visibility(EVisibility::Collapsed)
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
						[
							SAssignNew(Row.InviteButton, SButton)
							.ButtonStyle(&Style.CompactTealButtonStyle)
							.IsFocusable(false)
							.Visibility(EVisibility::Collapsed)
							.OnClicked_Lambda([this, RowIndex]() -> FReply
							{
								if (RosterRows.IsValidIndex(RowIndex))
								{
									if (TSharedPtr<FCalyxSocialPanel> Pinned = Owner.Pin())
									{
										if (RosterRows[RowIndex].bInviteButtonAccepts)
										{
											Pinned->HandleAcceptInviteClicked();
										}
										else
										{
											Pinned->HandleInviteGuestClicked(RosterRows[RowIndex].GuestId);
										}
									}
								}
								return FReply::Handled();
							})
							[
								SAssignNew(Row.InviteButtonText, STextBlock)
								.Text(FText::FromString(TEXT("INVITE")))
								.Font(Style.FontLabel)
								.ColorAndOpacity(P.TealBright)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SAssignNew(Row.MuteButton, SButton)
							.ButtonStyle(&Style.CompactSubtleButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this, RowIndex]() -> FReply
							{
								if (RosterRows.IsValidIndex(RowIndex))
								{
									if (TSharedPtr<FCalyxSocialPanel> Pinned = Owner.Pin())
									{
										Pinned->HandleMuteToggled(RosterRows[RowIndex].GuestId);
									}
								}
								return FReply::Handled();
							})
							[
								SAssignNew(Row.MuteButtonText, STextBlock)
								.Text(FText::FromString(TEXT("MUTE")))
								.Font(Style.FontLabel)
								.ColorAndOpacity(P.IvorySoft)
							]
						]
					]
				];

			RosterScrollBox->AddSlot()
				.Padding(FMargin(0.0f, 2.0f))
				[
					Row.RootBorder.ToSharedRef()
				];
			RosterRows.Add(MoveTemp(Row));
		}
	}

	EActiveTimerReturnType HandleDeferredFocusTimer(double InCurrentTime, float InDeltaTime)
	{
		if (PendingFocus == CalyxSocialUI::EDeferredFocusTarget::None || !FSlateApplication::IsInitialized())
		{
			DeferredFocusTimer.Reset();
			return EActiveTimerReturnType::Stop;
		}

		TSharedPtr<SEditableTextBox> TargetBox = (PendingFocus == CalyxSocialUI::EDeferredFocusTarget::ChatInput)
			? ChatInputBox
			: NameInputBox;

		++PendingFocusAttempts;
		if (TargetBox.IsValid() && TargetBox->GetVisibility().IsVisible())
		{
			FSlateApplication& SlateApp = FSlateApplication::Get();
			if (PendingFocusUserIndex >= 0)
			{
				SlateApp.SetUserFocus(static_cast<uint32>(PendingFocusUserIndex), TargetBox, EFocusCause::SetDirectly);
			}
			else
			{
				SlateApp.SetKeyboardFocus(TargetBox, EFocusCause::SetDirectly);
			}

			if (TargetBox->HasKeyboardFocus())
			{
				PendingFocus = CalyxSocialUI::EDeferredFocusTarget::None;
				DeferredFocusTimer.Reset();
				return EActiveTimerReturnType::Stop;
			}
		}

		if (PendingFocusAttempts >= 4)
		{
			PendingFocus = CalyxSocialUI::EDeferredFocusTarget::None;
			DeferredFocusTimer.Reset();
			return EActiveTimerReturnType::Stop;
		}

		return EActiveTimerReturnType::Continue;
	}

	void OnChatTextCommitted(const FText& CommittedText, ETextCommit::Type CommitType)
	{
		if (CommitType != ETextCommit::OnEnter)
		{
			return;
		}
		if (TSharedPtr<FCalyxSocialPanel> Pinned = Owner.Pin())
		{
			Pinned->HandleChatCommitted(CommittedText.ToString(), true);
		}
	}

	FReply OnSendButtonClicked()
	{
		if (ChatInputBox.IsValid())
		{
			if (TSharedPtr<FCalyxSocialPanel> Pinned = Owner.Pin())
			{
				Pinned->HandleChatCommitted(ChatInputBox->GetText().ToString(), false);
			}
		}
		return FReply::Handled();
	}

	FReply OnChannelToggleClicked()
	{
		if (TSharedPtr<FCalyxSocialPanel> Pinned = Owner.Pin())
		{
			Pinned->HandleChannelToggleClicked();
		}
		return FReply::Handled();
	}

	void OnProfileTextCommitted(const FText& /*CommittedText*/, ETextCommit::Type CommitType)
	{
		if (CommitType != ETextCommit::OnEnter)
		{
			return;
		}
		SubmitProfileFromInputs();
	}

	FReply OnApplyProfileClicked()
	{
		SubmitProfileFromInputs();
		return FReply::Handled();
	}

	void SubmitProfileFromInputs()
	{
		if (TSharedPtr<FCalyxSocialPanel> Pinned = Owner.Pin())
		{
			const FString NameVal = NameInputBox.IsValid() ? NameInputBox->GetText().ToString() : FString();
			const FString OpenTagVal = (!bSelfInInvitedParty && PartyInputBox.IsValid())
				? PartyInputBox->GetText().ToString()
				: FString();
			Pinned->HandleProfileSubmitted(NameVal, OpenTagVal);
		}
	}

	FReply OnAcceptInviteClicked()
	{
		if (TSharedPtr<FCalyxSocialPanel> Pinned = Owner.Pin())
		{
			Pinned->HandleAcceptInviteClicked();
		}
		return FReply::Handled();
	}

	FReply OnDeclineInviteClicked()
	{
		if (TSharedPtr<FCalyxSocialPanel> Pinned = Owner.Pin())
		{
			Pinned->HandleDeclineInviteClicked();
		}
		return FReply::Handled();
	}

	FReply OnLeavePartyClicked()
	{
		if (TSharedPtr<FCalyxSocialPanel> Pinned = Owner.Pin())
		{
			Pinned->HandleLeavePartyClicked();
		}
		return FReply::Handled();
	}

	FReply OnTogglePlayersClicked()
	{
		if (TSharedPtr<FCalyxSocialPanel> Pinned = Owner.Pin())
		{
			Pinned->HandleTogglePlayersFromUi();
		}
		return FReply::Handled();
	}

	FReply OnToggleChatClicked()
	{
		if (TSharedPtr<FCalyxSocialPanel> Pinned = Owner.Pin())
		{
			Pinned->HandleToggleChatFromUi();
		}
		return FReply::Handled();
	}

	FReply OnDismissClicked()
	{
		if (TSharedPtr<FCalyxSocialPanel> Pinned = Owner.Pin())
		{
			Pinned->HandleDismissFromUi();
		}
		return FReply::Handled();
	}

	FReply OnDismissNoticeClicked()
	{
		if (TSharedPtr<FCalyxSocialPanel> Pinned = Owner.Pin())
		{
			Pinned->HandleDismissNoticeFromUi();
		}
		return FReply::Handled();
	}

	TWeakPtr<FCalyxSocialPanel> Owner;
	CalyxSocialUI::FSocialStyle Style;

	// Chat widgets
	TSharedPtr<SBox> ChatRootBox;
	TSharedPtr<SBorder> ChatFrameBorder;
	TSharedPtr<SBox> ChatTopTrim;
	TSharedPtr<SBox> ChatHeaderBox;
	TSharedPtr<SBox> ChatHeaderDivider;
	TSharedPtr<STextBlock> ChatHeaderContextText;
	TSharedPtr<SBox> ChatScrollContainer;
	TSharedPtr<SScrollBox> ChatScrollBox;
	TSharedPtr<STextBlock> ChatEmptyHintText;
	TSharedPtr<SBorder> NoticeBorder;
	TSharedPtr<STextBlock> NoticeIconText;
	TSharedPtr<STextBlock> NoticeBodyText;
	TSharedPtr<SButton> NoticeCloseButton;
	TSharedPtr<SBox> ChatComposerBox;
	TSharedPtr<SButton> ChannelButton;
	TSharedPtr<STextBlock> ChannelButtonText;
	TSharedPtr<SEditableTextBox> ChatInputBox;
	TSharedPtr<STextBlock> ChatCommandHintText;

	// Standalone pending invite banner widgets
	TSharedPtr<SBox> StandaloneInviteRootBox;
	TSharedPtr<STextBlock> StandaloneInviteTimerText;
	TSharedPtr<STextBlock> StandaloneInviteMessageText;
	TSharedPtr<STextBlock> StandaloneInviteHintText;

	// Players panel widgets
	TSharedPtr<SBox> PlayersRootBox;
	TSharedPtr<SBorder> PlayersFrameBorder;
	TSharedPtr<STextBlock> RosterCountText;
	TSharedPtr<STextBlock> RosterPartyHintText;
	TSharedPtr<SBorder> PlayersInviteCardBorder;
	TSharedPtr<STextBlock> PlayersInviteTimerText;
	TSharedPtr<STextBlock> PlayersInviteMessageText;
	TSharedPtr<SBorder> PartySummaryBorder;
	TSharedPtr<STextBlock> PartySummaryIconText;
	TSharedPtr<STextBlock> PartySummaryTitleText;
	TSharedPtr<STextBlock> PartySummaryMembersText;
	TSharedPtr<SEditableTextBox> NameInputBox;
	TSharedPtr<SBox> OpenTagRowBox;
	TSharedPtr<SEditableTextBox> PartyInputBox;
	TSharedPtr<STextBlock> SelfStatusText;
	TSharedPtr<SBorder> PlayersNoticeBorder;
	TSharedPtr<STextBlock> PlayersNoticeIconText;
	TSharedPtr<STextBlock> PlayersNoticeBodyText;
	TSharedPtr<SScrollBox> RosterScrollBox;

	TArray<FChatRow> ChatRows;
	int32 ActiveChatRowCount = 0;

	TArray<FRosterRow> RosterRows;
	TArray<FCalyxRosterEntry> CachedRoster;
	FString CachedRosterPendingSenderId;
	bool bCachedRosterSelfPartyFull = false;

	CalyxSocialUI::FPartyMembershipSnapshot CachedMembership;
	CalyxSocialUI::FPendingInviteSnapshot CachedPendingInvite;

	bool bChatVisualOpen = false;
	bool bPlayersVisualOpen = false;
	bool bStandaloneInviteInteractive = false;
	bool bNoticePresent = false;
	bool bSelfInInvitedParty = false;
	bool bHasCachedChannelAppearance = false;
	ECalyxChatChannel CachedChannel = ECalyxChatChannel::Say;
	bool bCachedChannelInParty = false;
	bool bCachedChannelInInvited = false;
	FString CachedChannelPartyLabel;
	bool bCachedChannelHasInvite = false;
	float CurrentScale = 1.0f;

	CalyxSocialUI::EDeferredFocusTarget PendingFocus = CalyxSocialUI::EDeferredFocusTarget::None;
	int32 PendingFocusUserIndex = 0;
	int32 PendingFocusAttempts = 0;
	TSharedPtr<FActiveTimerHandle> DeferredFocusTimer;
};

// ---------------------------------------------------------------- FCalyxSocialPanel

FCalyxSocialPanel::FCalyxSocialPanel()
	: ActiveChannel(ECalyxChatChannel::Say)
{
}

FCalyxSocialPanel::~FCalyxSocialPanel()
{
	Shutdown();
}

bool FCalyxSocialPanel::ShouldEnableForController(const ACalyxController& Controller) const
{
	if (!Controller.IsLocalController())
	{
		return false;
	}

	const UWorld* World = Controller.GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return false;
	}

	if (IsRunningDedicatedServer()
		|| IsRunningCommandlet()
		|| GIsAutomationTesting
		|| World->GetNetMode() == NM_DedicatedServer
		|| !FApp::CanEverRender()
		|| !FSlateApplication::IsInitialized())
	{
		return false;
	}

	// Skip automated benchmark/pilot runs and HuntClientGroup test NPC guest windows.
	const TCHAR* CmdLine = FCommandLine::Get();
	if (FParse::Param(CmdLine, TEXT("nullrhi"))
		|| FParse::Param(CmdLine, TEXT("HuntTest"))
		|| FParse::Param(CmdLine, TEXT("CalyxPilot"))
		|| IsHuntGuestWorld(World))
	{
		return false;
	}

	return World->GetGameViewport() != nullptr && Controller.GetLocalPlayer() != nullptr;
}

bool FCalyxSocialPanel::TryAttachOverlay(ACalyxController& Controller)
{
	if (OverlayWidget.IsValid())
	{
		return true;
	}

	UWorld* World = Controller.GetWorld();
	UGameViewportClient* ViewportClient = World ? World->GetGameViewport() : nullptr;
	if (!ViewportClient || !ViewportClient->GetGameViewportWidget().IsValid())
	{
		return false;
	}

	OverlayWidget = SNew(SCalyxSocialOverlay).Owner(AsShared());
	OverlayWidget->SetScale(ComputePanelScale(Controller));
	ViewportClient->AddViewportWidgetContent(OverlayWidget.ToSharedRef(), CalyxSocialUI::OverlayZOrder);
	AttachedViewport = ViewportClient;
	return true;
}

void FCalyxSocialPanel::Initialize(ACalyxController& Controller)
{
	if (bInitialized)
	{
		return;
	}

	if (!ShouldEnableForController(Controller))
	{
		return;
	}

	OwnerController = &Controller;
	bInitialized = true;
	TryAttachOverlay(Controller);
}

void FCalyxSocialPanel::Shutdown()
{
	if (OverlayWidget.IsValid())
	{
		OverlayWidget->CancelDeferredFocus();
		if (FSlateApplication::IsInitialized() && OverlayWidget->HasAnyPanelFocus())
		{
			FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
		}
		if (UGameViewportClient* ViewportClient = AttachedViewport.Get())
		{
			ViewportClient->RemoveViewportWidgetContent(OverlayWidget.ToSharedRef());
		}
		OverlayWidget.Reset();
	}

	AttachedViewport.Reset();
	OwnerController.Reset();
	bInitialized = false;
	bChatOpen = false;
	bPlayersOpen = false;
	bExternalSuppressed = false;
	bHasInitialChatSnapshot = false;
	bUserHasInteracted = false;
}

ACalyxPlayerState* FCalyxSocialPanel::ResolvePlayerState(const ACalyxController& Controller) const
{
	return Controller.GetPlayerState<ACalyxPlayerState>();
}

bool FCalyxSocialPanel::IsMultiplayerSession(const ACalyxController& Controller) const
{
	const UWorld* World = Controller.GetWorld();
	if (!World)
	{
		return false;
	}

	if (World->GetNetMode() != NM_Standalone)
	{
		return true;
	}

	if (const AGameStateBase* GameState = World->GetGameState())
	{
		return GameState->PlayerArray.Num() > 1;
	}

	return false;
}

bool FCalyxSocialPanel::IsExternalSlateFocusBlocking() const
{
	if (!FSlateApplication::IsInitialized())
	{
		return false;
	}

	FSlateApplication& SlateApp = FSlateApplication::Get();
	if (SlateApp.GetActiveModalWindow().IsValid())
	{
		return true;
	}

	const TSharedPtr<SWidget> Focused = SlateApp.GetKeyboardFocusedWidget();
	if (!Focused.IsValid())
	{
		return false;
	}

	if (OverlayWidget.IsValid() && (Focused == OverlayWidget || SlateApp.HasFocusedDescendants(OverlayWidget.ToSharedRef())))
	{
		return false;
	}

	if (const UGameViewportClient* ViewportClient = AttachedViewport.Get())
	{
		const TSharedPtr<SViewport> ViewportWidget = ViewportClient->GetGameViewportWidget();
		if (ViewportWidget.IsValid() && Focused == ViewportWidget)
		{
			return false;
		}
	}

	const FName WidgetType = Focused->GetType();
	return WidgetType != FName(TEXT("SViewport")) && WidgetType != FName(TEXT("SWindow"));
}

int32 FCalyxSocialPanel::ResolveSlateUserIndex(const ACalyxController& Controller) const
{
	if (!FSlateApplication::IsInitialized())
	{
		return 0;
	}

	if (const ULocalPlayer* LocalPlayer = Controller.GetLocalPlayer())
	{
		return FSlateApplication::Get().GetUserIndexForController(LocalPlayer->GetControllerId());
	}

	return 0;
}

float FCalyxSocialPanel::ComputePanelScale(const ACalyxController& Controller) const
{
	const UWorld* World = Controller.GetWorld();
	const UGameViewportClient* ViewportClient = World ? World->GetGameViewport() : nullptr;
	if (!ViewportClient)
	{
		return 1.0f;
	}

	FVector2D ViewportSize = FVector2D::ZeroVector;
	ViewportClient->GetViewportSize(ViewportSize);
	if (ViewportSize.Y <= 1.0 || ViewportSize.X <= 1.0)
	{
		return 1.0f;
	}

	// Sub-linear desktop scale across 960x540, 1152x720, 1080p, and 1440p+ (respects both width and height).
	const float ScaleH = FMath::Lerp(static_cast<float>(ViewportSize.Y) / 1080.0f, 1.0f, 0.28f);
	const float ScaleW = FMath::Lerp(static_cast<float>(ViewportSize.X) / 1920.0f, 1.0f, 0.28f);
	return FMath::Clamp(FMath::Min(ScaleH, ScaleW), 0.66f, 1.45f);
}

void FCalyxSocialPanel::ApplyCursorOnOpen(ACalyxController& Controller)
{
	bCursorWasFreeBeforeOpen = Controller.IsCursorFree();
	if (!bCursorWasFreeBeforeOpen)
	{
		Controller.SetCursorFree(true);
	}
	else
	{
		Controller.FlushPressedKeys();
	}
}

void FCalyxSocialPanel::RestoreCursorOnClose(ACalyxController& Controller, bool bForceLockGame)
{
	const bool bTargetFree = bForceLockGame ? false : bCursorWasFreeBeforeOpen;
	if (Controller.IsCursorFree() != bTargetFree)
	{
		Controller.SetCursorFree(bTargetFree);
	}
	else
	{
		Controller.FlushPressedKeys();
	}

	if (!bTargetFree)
	{
		ReturnFocusToGameViewport(Controller);
	}
}

void FCalyxSocialPanel::ReturnFocusToGameViewport(ACalyxController& Controller)
{
	if (!FSlateApplication::IsInitialized())
	{
		return;
	}

	FSlateApplication& SlateApp = FSlateApplication::Get();
	const int32 UserIndex = ResolveSlateUserIndex(Controller);
	if (UserIndex >= 0)
	{
		SlateApp.SetUserFocusToGameViewport(static_cast<uint32>(UserIndex), EFocusCause::SetDirectly);
	}
	else
	{
		SlateApp.SetAllUserFocusToGameViewport(EFocusCause::SetDirectly);
	}
}

void FCalyxSocialPanel::MarkInputConsumedThisFrame()
{
	LastConsumedFrame = GFrameCounter;
}

void FCalyxSocialPanel::OpenChat(ACalyxController& Controller)
{
	const bool bWasOpen = IsOpen();
	bChatOpen = true;

	if (!bWasOpen)
	{
		ApplyCursorOnOpen(Controller);
	}

	const double Now = FPlatformTime::Seconds();
	SyncFromPlayerState(Controller, Now, /*bForceMessages=*/true, /*bForceRoster=*/false);

	if (OverlayWidget.IsValid())
	{
		OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, true, Controller.IsCursorFree(), Now, LastNoticeArrivalTime);
		OverlayWidget->ScrollChatToBottom();
		// Defer focus to the next Slate tick so Enter never commits on the opening frame and WASD stays suppressed.
		OverlayWidget->RequestDeferredFocus(CalyxSocialUI::EDeferredFocusTarget::ChatInput, ResolveSlateUserIndex(Controller));
	}

	MarkInputConsumedThisFrame();
}

void FCalyxSocialPanel::OpenPlayers(ACalyxController& Controller)
{
	const bool bWasOpen = IsOpen();
	bPlayersOpen = true;

	if (!bWasOpen)
	{
		ApplyCursorOnOpen(Controller);
	}

	const double Now = FPlatformTime::Seconds();
	if (const ACalyxPlayerState* PS = ResolvePlayerState(Controller); PS && OverlayWidget.IsValid())
	{
		OverlayWidget->SetNameReadOnly(PS->HasSavedName());
		LastSyncedSelfName = PS->GetGuestDisplayName();
		LastSyncedSelfParty = PS->GetPartyLabel();
		bLastSyncedSelfAway = PS->IsAway();
		bLastSyncedSelfInvitedParty = PS->IsInInvitedParty();
		OverlayWidget->SyncProfileInputs(
			LastSyncedSelfName,
			LastSyncedSelfParty,
			bLastSyncedSelfAway,
			bLastSyncedSelfInvitedParty,
			/*bForceOverwrite=*/true);
	}

	SyncFromPlayerState(Controller, Now, /*bForceMessages=*/false, /*bForceRoster=*/true);

	if (OverlayWidget.IsValid())
	{
		OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, true, Controller.IsCursorFree(), Now, LastNoticeArrivalTime);
	}

	MarkInputConsumedThisFrame();
}

void FCalyxSocialPanel::CloseChat(ACalyxController& Controller, bool bRestoreCursor)
{
	if (!bChatOpen)
	{
		return;
	}

	bChatOpen = false;
	if (OverlayWidget.IsValid())
	{
		OverlayWidget->CancelDeferredFocus();
		if (FSlateApplication::IsInitialized() && OverlayWidget->HasAnyPanelFocus())
		{
			FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
		}
	}

	if (!IsOpen() && bRestoreCursor)
	{
		RestoreCursorOnClose(Controller);
	}

	MarkInputConsumedThisFrame();
}

void FCalyxSocialPanel::ClosePlayers(ACalyxController& Controller, bool bRestoreCursor)
{
	if (!bPlayersOpen)
	{
		return;
	}

	bPlayersOpen = false;
	if (OverlayWidget.IsValid())
	{
		OverlayWidget->CancelDeferredFocus();
		if (FSlateApplication::IsInitialized() && OverlayWidget->HasAnyPanelFocus())
		{
			FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
		}
	}

	if (!IsOpen() && bRestoreCursor)
	{
		RestoreCursorOnClose(Controller);
	}

	MarkInputConsumedThisFrame();
}

void FCalyxSocialPanel::CloseAll(ACalyxController& Controller, bool bRestoreCursor)
{
	const bool bWasOpen = IsOpen();
	bChatOpen = false;
	bPlayersOpen = false;

	if (OverlayWidget.IsValid())
	{
		OverlayWidget->CancelDeferredFocus();
		if (FSlateApplication::IsInitialized() && OverlayWidget->HasAnyPanelFocus())
		{
			FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
		}
	}

	if (bWasOpen && bRestoreCursor)
	{
		RestoreCursorOnClose(Controller);
	}

	if (bWasOpen)
	{
		MarkInputConsumedThisFrame();
	}
}

void FCalyxSocialPanel::Dismiss(bool bRestoreCursor)
{
	if (ACalyxController* Controller = OwnerController.Get())
	{
		CloseAll(*Controller, bRestoreCursor);
		if (OverlayWidget.IsValid())
		{
			const double Now = FPlatformTime::Seconds();
			const bool bAllowPassive = IsMultiplayerSession(*Controller) || bUserHasInteracted;
			OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, bAllowPassive, Controller->IsCursorFree(), Now, LastNoticeArrivalTime);
		}
	}
	else
	{
		bChatOpen = false;
		bPlayersOpen = false;
		if (OverlayWidget.IsValid())
		{
			OverlayWidget->CancelDeferredFocus();
		}
	}
}

bool FCalyxSocialPanel::HandleInput(ACalyxController& Controller, float /*DeltaTime*/, bool bExternalMenuOpen)
{
	if (!bInitialized)
	{
		return false;
	}

	OwnerController = &Controller;
	if (!TryAttachOverlay(Controller))
	{
		return false;
	}

	const double Now = FPlatformTime::Seconds();
	OverlayWidget->SetScale(ComputePanelScale(Controller));

	// Yield cleanly whenever Fitting, a Meta menu, or a modal overlay is active.
	bExternalSuppressed = bExternalMenuOpen;
	if (bExternalMenuOpen)
	{
		if (IsOpen())
		{
			CloseAll(Controller, /*bRestoreCursor=*/false);
		}
		OverlayWidget->UpdateVisualState(false, false, true, false, Controller.IsCursorFree(), Now, LastNoticeArrivalTime);
		return false;
	}

	// If Slate already handled Escape or panel toggle earlier on this frame, suppress gameplay/Escape-quit for this frame.
	if (LastConsumedFrame == GFrameCounter)
	{
		Controller.FlushPressedKeys();
		SyncFromPlayerState(Controller, Now, /*bForceMessages=*/false, /*bForceRoster=*/false);
		const bool bAllowPassive = IsMultiplayerSession(Controller) || bUserHasInteracted;
		OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, false, bAllowPassive, Controller.IsCursorFree(), Now, LastNoticeArrivalTime);
		return true;
	}

	const bool bAltDown = Controller.IsInputKeyDown(EKeys::LeftAlt) || Controller.IsInputKeyDown(EKeys::RightAlt);
	const bool bCtrlDown = Controller.IsInputKeyDown(EKeys::LeftControl) || Controller.IsInputKeyDown(EKeys::RightControl);

	if (IsOpen())
	{
		// Escape always dismisses the social panel without quitting the game.
		if (Controller.WasInputKeyJustPressed(EKeys::Escape))
		{
			CloseAll(Controller, /*bRestoreCursor=*/true);
			Controller.FlushPressedKeys();
			const bool bAllowPassive = IsMultiplayerSession(Controller) || bUserHasInteracted;
			OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, false, bAllowPassive, Controller.IsCursorFree(), Now, LastNoticeArrivalTime);
			return true;
		}

		// P toggles the Players panel when not actively typing inside a text field.
		if (!bAltDown && !bCtrlDown
			&& Controller.WasInputKeyJustPressed(EKeys::P)
			&& !OverlayWidget->IsAnyTextBoxFocused())
		{
			if (bPlayersOpen)
			{
				ClosePlayers(Controller, /*bRestoreCursor=*/!bChatOpen);
			}
			else
			{
				OpenPlayers(Controller);
			}
			Controller.FlushPressedKeys();
			const bool bAllowPassive = IsMultiplayerSession(Controller) || bUserHasInteracted;
			OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, false, bAllowPassive, Controller.IsCursorFree(), Now, LastNoticeArrivalTime);
			return true;
		}

		// Enter opens chat composer if only Players is open and no text box is focused.
		if (!bChatOpen && !bAltDown && !bCtrlDown
			&& Controller.WasInputKeyJustPressed(EKeys::Enter)
			&& !OverlayWidget->IsAnyTextBoxFocused())
		{
			OpenChat(Controller);
			return true;
		}

		// Clicking outside the open social cards returns control cleanly to the game.
		if (Controller.WasInputKeyJustPressed(EKeys::LeftMouseButton) && !OverlayWidget->IsCursorOverOpenPanel())
		{
			bChatOpen = false;
			bPlayersOpen = false;
			OverlayWidget->CancelDeferredFocus();
			if (FSlateApplication::IsInitialized() && OverlayWidget->HasAnyPanelFocus())
			{
				FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
			}
			RestoreCursorOnClose(Controller, /*bForceLockGame=*/true);
			MarkInputConsumedThisFrame();
			const bool bAllowPassive = IsMultiplayerSession(Controller) || bUserHasInteracted;
			OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, false, bAllowPassive, Controller.IsCursorFree(), Now, LastNoticeArrivalTime);
			return true;
		}

		SyncFromPlayerState(Controller, Now, /*bForceMessages=*/false, /*bForceRoster=*/false);
		OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, false, true, Controller.IsCursorFree(), Now, LastNoticeArrivalTime);
		return true;
	}

	// Closed state: keep passive polling lightweight and check open hotkeys (unless an external Slate menu owns focus).
	const bool bBlockedByOtherSlate = IsExternalSlateFocusBlocking();
	if (!bBlockedByOtherSlate && !bAltDown && !bCtrlDown)
	{
		if (Controller.WasInputKeyJustPressed(EKeys::Enter))
		{
			OpenChat(Controller);
			return true;
		}

		if (Controller.WasInputKeyJustPressed(EKeys::P))
		{
			OpenPlayers(Controller);
			return true;
		}
	}

	SyncFromPlayerState(Controller, Now, /*bForceMessages=*/false, /*bForceRoster=*/false);
	const bool bAllowPassive = IsMultiplayerSession(Controller) || bUserHasInteracted;
	OverlayWidget->UpdateVisualState(false, false, false, bAllowPassive, Controller.IsCursorFree(), Now, LastNoticeArrivalTime);

	// If cursor is free via Tab and user clicks Accept/Decline on the standalone invite banner,
	// consume LMB on that card so ACalyxController doesn't immediately re-lock the cursor before the button fires.
	if (Controller.IsCursorFree()
		&& Controller.WasInputKeyJustPressed(EKeys::LeftMouseButton)
		&& OverlayWidget->IsCursorOverOpenPanel())
	{
		return true;
	}

	return false;
}

void FCalyxSocialPanel::SyncFromPlayerState(ACalyxController& Controller, double NowSeconds, bool bForceMessages, bool bForceRoster)
{
	if (!OverlayWidget.IsValid())
	{
		return;
	}

	const ACalyxPlayerState* PS = ResolvePlayerState(Controller);
	if (!PS)
	{
		return;
	}

	const bool bInParty = PS->IsInParty();
	const bool bInInvitedParty = PS->IsInInvitedParty();
	const FString EffectivePartyLabel = CalyxSocialUI::ResolveEffectivePartyLabel(*PS);

	// If party membership ended (left or disbanded), gracefully fall back from Party channel to Say.
	if (ActiveChannel == ECalyxChatChannel::Party && !bInParty)
	{
		ActiveChannel = ECalyxChatChannel::Say;
	}

	// Poll incoming pending party invite at modest cadence (or immediately on actions) so timer stays live.
	const bool bForceInvite = bForceRoster || bForceMessages;
	if (bForceInvite || (NowSeconds - LastInvitePollTime) >= CalyxSocialUI::InvitePollIntervalSeconds)
	{
		LastInvitePollTime = NowSeconds;
		OverlayWidget->SyncPendingInvite(CalyxSocialUI::BuildPendingInviteSnapshot(*PS));
	}

	const bool bHasPendingInvite = PS->HasPendingPartyInvite();

	// Update chat channel indicator and slash-command hints when chat is open.
	if (bChatOpen)
	{
		OverlayWidget->UpdateChannelAppearance(ActiveChannel, bInParty, bInInvitedParty, EffectivePartyLabel, bHasPendingInvite);
	}

	// Zero-allocation check on private notices.
	const TArray<FCalyxSocialNotice>& Notices = PS->GetNotices();
	if (Notices.Num() > 0)
	{
		const FCalyxSocialNotice& Latest = Notices.Last();
		if (Latest.NoticeId != LastObservedNoticeId)
		{
			LastObservedNoticeId = Latest.NoticeId;
			LastNoticeArrivalTime = NowSeconds;
			if (Latest.NoticeId != LastDismissedNoticeId)
			{
				OverlayWidget->SetActiveNotice(true, Latest.Kind, Latest.Message);
			}
		}
	}

	// Poll visible chat history at modest cadence (or immediately on local actions).
	const bool bWantMessages = bForceMessages
		|| bChatOpen
		|| IsMultiplayerSession(Controller)
		|| bUserHasInteracted;

	if (bWantMessages && (bForceMessages || (NowSeconds - LastMessagePollTime) >= CalyxSocialUI::MessagePollIntervalSeconds))
	{
		LastMessagePollTime = NowSeconds;
		const TArray<FCalyxChatMessage> VisibleHistory = PS->GetVisibleChatHistory();
		OverlayWidget->SyncMessages(
			VisibleHistory,
			PS->GetGuestId(),
			NowSeconds,
			!bHasInitialChatSnapshot,
			bChatOpen);
		bHasInitialChatSnapshot = true;
	}

	// Poll roster, party membership summary, and replicated self profile only while the Players panel is open.
	if (bPlayersOpen && (bForceRoster || (NowSeconds - LastRosterPollTime) >= CalyxSocialUI::RosterPollIntervalSeconds))
	{
		LastRosterPollTime = NowSeconds;

		const FString& CurrentName = PS->GetGuestDisplayName();
		const FString& CurrentParty = PS->GetPartyLabel();
		const bool bCurrentAway = PS->IsAway();

		if (CurrentName != LastSyncedSelfName
			|| CurrentParty != LastSyncedSelfParty
			|| bCurrentAway != bLastSyncedSelfAway
			|| bInInvitedParty != bLastSyncedSelfInvitedParty)
		{
			const bool bProfileChanged = (CurrentName != LastSyncedSelfName || CurrentParty != LastSyncedSelfParty || bInInvitedParty != bLastSyncedSelfInvitedParty);
			LastSyncedSelfName = CurrentName;
			LastSyncedSelfParty = CurrentParty;
			bLastSyncedSelfAway = bCurrentAway;
			bLastSyncedSelfInvitedParty = bInInvitedParty;
			OverlayWidget->SyncProfileInputs(CurrentName, CurrentParty, bCurrentAway, bInInvitedParty, /*bForceOverwrite=*/false);
			if (bProfileChanged && LastObservedNoticeId != 0 && LastDismissedNoticeId != LastObservedNoticeId)
			{
				// Only auto-dismiss stale validation errors on successful profile change; keep informational party notices visible.
				if (Notices.Num() > 0 && Notices.Last().Kind == ECalyxSocialNoticeKind::ValidationError)
				{
					LastDismissedNoticeId = LastObservedNoticeId;
					OverlayWidget->SetActiveNotice(false, ECalyxSocialNoticeKind::Info, FString());
				}
			}
		}

		const CalyxSocialUI::FPartyMembershipSnapshot Membership = CalyxSocialUI::BuildPartyMembershipSnapshot(*PS);
		OverlayWidget->SyncPartyMembership(Membership);

		const bool bSelfPartyFull = bInInvitedParty && Membership.MemberCount >= CalyxParty::MaxPartySize;
		OverlayWidget->SyncRoster(PS->GetRoster(), PS->GetPendingInviteSenderGuestId(), bSelfPartyFull);
	}
}

void FCalyxSocialPanel::HandleChatCommitted(const FString& RawText, bool bOnEnter)
{
	ACalyxController* Controller = OwnerController.Get();
	if (!Controller || !OverlayWidget.IsValid())
	{
		return;
	}

	ACalyxPlayerState* PS = ResolvePlayerState(*Controller);
	if (!PS)
	{
		CloseChat(*Controller, /*bRestoreCursor=*/!bPlayersOpen);
		return;
	}

	const FString EffectivePartyLabel = CalyxSocialUI::ResolveEffectivePartyLabel(*PS);
	const FCalyxParsedChatCommand Preview = CalyxSocial::ParseChatCommand(RawText, ActiveChannel, EffectivePartyLabel);
	if (Preview.Kind == ECalyxChatParseKind::Empty)
	{
		OverlayWidget->ClearChatInput();
		if (bOnEnter)
		{
			CloseChat(*Controller, /*bRestoreCursor=*/!bPlayersOpen);
			const double Now = FPlatformTime::Seconds();
			const bool bAllowPassive = IsMultiplayerSession(*Controller) || bUserHasInteracted;
			OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, bAllowPassive, Controller->IsCursorFree(), Now, LastNoticeArrivalTime);
		}
		return;
	}

	ECalyxChatChannel NewChannel = ActiveChannel;
	const bool bSubmitted = PS->SubmitChatInput(RawText, ActiveChannel, NewChannel);
	ActiveChannel = NewChannel;

	const double Now = FPlatformTime::Seconds();
	OverlayWidget->UpdateChannelAppearance(
		ActiveChannel,
		PS->IsInParty(),
		PS->IsInInvitedParty(),
		CalyxSocialUI::ResolveEffectivePartyLabel(*PS),
		PS->HasPendingPartyInvite());

	if (Preview.Kind == ECalyxChatParseKind::SwitchChannel && bSubmitted)
	{
		OverlayWidget->ClearChatInput();
		OverlayWidget->RequestDeferredFocus(CalyxSocialUI::EDeferredFocusTarget::ChatInput, ResolveSlateUserIndex(*Controller));
		SyncFromPlayerState(*Controller, Now, /*bForceMessages=*/false, /*bForceRoster=*/false);
		MarkInputConsumedThisFrame();
		return;
	}

	if (bSubmitted)
	{
		bUserHasInteracted = true;
		OverlayWidget->ClearChatInput();

		const bool bIsPartyCommand = (Preview.Kind == ECalyxChatParseKind::Invite
			|| Preview.Kind == ECalyxChatParseKind::AcceptInvite
			|| Preview.Kind == ECalyxChatParseKind::DeclineInvite
			|| Preview.Kind == ECalyxChatParseKind::LeaveParty);

		SyncFromPlayerState(*Controller, Now, /*bForceMessages=*/!bIsPartyCommand, /*bForceRoster=*/bIsPartyCommand);

		if (bOnEnter && !bPlayersOpen)
		{
			CloseChat(*Controller, /*bRestoreCursor=*/true);
			OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, true, Controller->IsCursorFree(), Now, LastNoticeArrivalTime);
		}
		else
		{
			OverlayWidget->ScrollChatToBottom();
			OverlayWidget->RequestDeferredFocus(CalyxSocialUI::EDeferredFocusTarget::ChatInput, ResolveSlateUserIndex(*Controller));
			MarkInputConsumedThisFrame();
		}
		return;
	}

	// Validation or party-required error: SubmitChatInput pushed a private notice; surface it immediately and keep draft text.
	SyncFromPlayerState(*Controller, Now, /*bForceMessages=*/false, /*bForceRoster=*/false);
	OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, true, Controller->IsCursorFree(), Now, LastNoticeArrivalTime);
	OverlayWidget->RequestDeferredFocus(CalyxSocialUI::EDeferredFocusTarget::ChatInput, ResolveSlateUserIndex(*Controller));
	MarkInputConsumedThisFrame();
}

void FCalyxSocialPanel::HandleChannelToggleClicked()
{
	ACalyxController* Controller = OwnerController.Get();
	if (!Controller || !OverlayWidget.IsValid())
	{
		return;
	}

	ACalyxPlayerState* PS = ResolvePlayerState(*Controller);
	if (!PS)
	{
		return;
	}

	if (ActiveChannel == ECalyxChatChannel::Say)
	{
		// Delegate channel switch through the real parser/API so missing-party produces the canonical private notice.
		ECalyxChatChannel NextChannel = ActiveChannel;
		PS->SubmitChatInput(TEXT("/party"), ActiveChannel, NextChannel);
		ActiveChannel = NextChannel;
	}
	else
	{
		ActiveChannel = ECalyxChatChannel::Say;
	}

	const double Now = FPlatformTime::Seconds();
	OverlayWidget->UpdateChannelAppearance(
		ActiveChannel,
		PS->IsInParty(),
		PS->IsInInvitedParty(),
		CalyxSocialUI::ResolveEffectivePartyLabel(*PS),
		PS->HasPendingPartyInvite());
	SyncFromPlayerState(*Controller, Now, /*bForceMessages=*/false, /*bForceRoster=*/false);
	OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, true, Controller->IsCursorFree(), Now, LastNoticeArrivalTime);
	OverlayWidget->RequestDeferredFocus(CalyxSocialUI::EDeferredFocusTarget::ChatInput, ResolveSlateUserIndex(*Controller));
}

void FCalyxSocialPanel::HandleProfileSubmitted(const FString& RequestedName, const FString& RequestedOpenTag)
{
	ACalyxController* Controller = OwnerController.Get();
	if (!Controller || !OverlayWidget.IsValid())
	{
		return;
	}

	ACalyxPlayerState* PS = ResolvePlayerState(*Controller);
	if (!PS)
	{
		return;
	}

	// Preserve private invited party membership when renaming; only edit open tag when not in an invited party.
	const FString PartyArg = PS->IsInInvitedParty() ? PS->GetPartyLabel() : RequestedOpenTag;

	// Sanitization and uniqueness are enforced authoritatively by ACalyxPlayerState on the server.
	PS->ServerRequestGuestProfile(RequestedName, PartyArg);
	bUserHasInteracted = true;

	const double Now = FPlatformTime::Seconds();
	if (RequestedName.IsEmpty())
	{
		OverlayWidget->SyncProfileInputs(PS->GetGuestDisplayName(), PartyArg, PS->IsAway(), PS->IsInInvitedParty(), /*bForceOverwrite=*/true);
	}
	SyncFromPlayerState(*Controller, Now, /*bForceMessages=*/false, /*bForceRoster=*/true);
	OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, true, Controller->IsCursorFree(), Now, LastNoticeArrivalTime);
	MarkInputConsumedThisFrame();
}

void FCalyxSocialPanel::HandleInviteGuestClicked(const FString& TargetGuestId)
{
	ACalyxController* Controller = OwnerController.Get();
	if (!Controller || TargetGuestId.IsEmpty())
	{
		return;
	}

	ACalyxPlayerState* PS = ResolvePlayerState(*Controller);
	if (!PS)
	{
		return;
	}

	// Always invite via stable GuestId from the roster so concurrent renames cannot misdirect invites.
	PS->ServerInvitePlayerByGuestId(TargetGuestId);
	bUserHasInteracted = true;

	const double Now = FPlatformTime::Seconds();
	SyncFromPlayerState(*Controller, Now, /*bForceMessages=*/false, /*bForceRoster=*/true);
	if (OverlayWidget.IsValid())
	{
		OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, true, Controller->IsCursorFree(), Now, LastNoticeArrivalTime);
	}
	MarkInputConsumedThisFrame();
}

void FCalyxSocialPanel::HandleAcceptInviteClicked()
{
	ACalyxController* Controller = OwnerController.Get();
	if (!Controller)
	{
		return;
	}

	ACalyxPlayerState* PS = ResolvePlayerState(*Controller);
	if (!PS)
	{
		return;
	}

	PS->ServerAcceptPartyInvite();
	bUserHasInteracted = true;

	const double Now = FPlatformTime::Seconds();
	SyncFromPlayerState(*Controller, Now, /*bForceMessages=*/false, /*bForceRoster=*/true);
	if (OverlayWidget.IsValid())
	{
		const bool bAllowPassive = IsMultiplayerSession(*Controller) || bUserHasInteracted;
		OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, bAllowPassive, Controller->IsCursorFree(), Now, LastNoticeArrivalTime);
	}
	MarkInputConsumedThisFrame();
}

void FCalyxSocialPanel::HandleDeclineInviteClicked()
{
	ACalyxController* Controller = OwnerController.Get();
	if (!Controller)
	{
		return;
	}

	ACalyxPlayerState* PS = ResolvePlayerState(*Controller);
	if (!PS)
	{
		return;
	}

	PS->ServerDeclinePartyInvite();
	bUserHasInteracted = true;

	const double Now = FPlatformTime::Seconds();
	SyncFromPlayerState(*Controller, Now, /*bForceMessages=*/false, /*bForceRoster=*/true);
	if (OverlayWidget.IsValid())
	{
		const bool bAllowPassive = IsMultiplayerSession(*Controller) || bUserHasInteracted;
		OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, bAllowPassive, Controller->IsCursorFree(), Now, LastNoticeArrivalTime);
	}
	MarkInputConsumedThisFrame();
}

void FCalyxSocialPanel::HandleLeavePartyClicked()
{
	ACalyxController* Controller = OwnerController.Get();
	if (!Controller || !OverlayWidget.IsValid())
	{
		return;
	}

	ACalyxPlayerState* PS = ResolvePlayerState(*Controller);
	if (!PS)
	{
		return;
	}

	// ServerLeaveParty cleanly leaves either an authoritative private invited party or a manual open-tag party.
	PS->ServerLeaveParty();
	bUserHasInteracted = true;

	if (ActiveChannel == ECalyxChatChannel::Party)
	{
		ActiveChannel = ECalyxChatChannel::Say;
	}

	const double Now = FPlatformTime::Seconds();
	SyncFromPlayerState(*Controller, Now, /*bForceMessages=*/false, /*bForceRoster=*/true);
	OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, true, Controller->IsCursorFree(), Now, LastNoticeArrivalTime);
	MarkInputConsumedThisFrame();
}

void FCalyxSocialPanel::HandleMuteToggled(const FString& TargetGuestId)
{
	ACalyxController* Controller = OwnerController.Get();
	if (!Controller || TargetGuestId.IsEmpty())
	{
		return;
	}

	ACalyxPlayerState* PS = ResolvePlayerState(*Controller);
	if (!PS)
	{
		return;
	}

	PS->ToggleGuestMuted(TargetGuestId);

	const double Now = FPlatformTime::Seconds();
	SyncFromPlayerState(*Controller, Now, /*bForceMessages=*/true, /*bForceRoster=*/true);
	if (OverlayWidget.IsValid())
	{
		OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, true, Controller->IsCursorFree(), Now, LastNoticeArrivalTime);
	}
}

void FCalyxSocialPanel::HandleTogglePlayersFromUi()
{
	ACalyxController* Controller = OwnerController.Get();
	if (!Controller)
	{
		return;
	}

	if (bPlayersOpen)
	{
		ClosePlayers(*Controller, /*bRestoreCursor=*/!bChatOpen);
	}
	else
	{
		OpenPlayers(*Controller);
	}

	if (OverlayWidget.IsValid())
	{
		const double Now = FPlatformTime::Seconds();
		const bool bAllowPassive = IsMultiplayerSession(*Controller) || bUserHasInteracted;
		OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, bAllowPassive, Controller->IsCursorFree(), Now, LastNoticeArrivalTime);
	}
}

void FCalyxSocialPanel::HandleToggleChatFromUi()
{
	ACalyxController* Controller = OwnerController.Get();
	if (!Controller)
	{
		return;
	}

	if (bChatOpen)
	{
		CloseChat(*Controller, /*bRestoreCursor=*/!bPlayersOpen);
	}
	else
	{
		OpenChat(*Controller);
	}

	if (OverlayWidget.IsValid())
	{
		const double Now = FPlatformTime::Seconds();
		const bool bAllowPassive = IsMultiplayerSession(*Controller) || bUserHasInteracted;
		OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, bAllowPassive, Controller->IsCursorFree(), Now, LastNoticeArrivalTime);
	}
}

void FCalyxSocialPanel::HandleDismissFromUi()
{
	ACalyxController* Controller = OwnerController.Get();
	if (!Controller)
	{
		return;
	}

	CloseAll(*Controller, /*bRestoreCursor=*/true);
	Controller->FlushPressedKeys();

	if (OverlayWidget.IsValid())
	{
		const double Now = FPlatformTime::Seconds();
		const bool bAllowPassive = IsMultiplayerSession(*Controller) || bUserHasInteracted;
		OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, bAllowPassive, Controller->IsCursorFree(), Now, LastNoticeArrivalTime);
	}
}

void FCalyxSocialPanel::HandleDismissNoticeFromUi()
{
	LastDismissedNoticeId = LastObservedNoticeId;
	if (OverlayWidget.IsValid())
	{
		OverlayWidget->SetActiveNotice(false, ECalyxSocialNoticeKind::Info, FString());
		if (ACalyxController* Controller = OwnerController.Get())
		{
			const double Now = FPlatformTime::Seconds();
			const bool bAllowPassive = IsMultiplayerSession(*Controller) || bUserHasInteracted;
			OverlayWidget->UpdateVisualState(bChatOpen, bPlayersOpen, bExternalSuppressed, bAllowPassive, Controller->IsCursorFree(), Now, LastNoticeArrivalTime);
		}
	}
}
