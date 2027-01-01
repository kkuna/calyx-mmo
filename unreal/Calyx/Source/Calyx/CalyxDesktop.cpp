#include "CalyxDesktop.h"

#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxWorld.h"
#include "HuntClientGroup.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Engine/UserInterfaceSettings.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SViewport.h"
#include "Widgets/Text/STextBlock.h"

#include "CalyxDesktopWidgets.inl"

namespace
{
	struct FCalyxKeyCaptureMailbox
	{
		bool bActive = false;
		uint64 StartFrame = 0;
		bool bHasKey = false;
		bool bCancelled = false;
		FKey CapturedKey = EKeys::Invalid;
	};

	/**
	 * Lifetime-safe Slate input preprocessor active only while capturing a new keybind.
	 * Writes into a shared value-only mailbox so Slate never calls back into destroyed UI/controller pointers.
	 */
	class FCalyxDesktopKeyCaptureProcessor final : public IInputProcessor
	{
	public:
		explicit FCalyxDesktopKeyCaptureProcessor(TSharedRef<FCalyxKeyCaptureMailbox> InMailbox)
			: Mailbox(MoveTemp(InMailbox))
		{
		}

		virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override
		{
		}

		virtual const TCHAR* GetDebugName() const override
		{
			return TEXT("CalyxDesktopKeyCapture");
		}

		virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override
		{
			if (!Mailbox->bActive)
			{
				return false;
			}
			if (GFrameCounter == Mailbox->StartFrame || InKeyEvent.IsRepeat())
			{
				return true;
			}

			const FKey Key = InKeyEvent.GetKey();
			if (!Key.IsValid())
			{
				return true;
			}

			// Never block Windows OS window-switching or close shortcuts during capture.
			if (Key == EKeys::LeftCommand || Key == EKeys::RightCommand)
			{
				Mailbox->bCancelled = true;
				Mailbox->bActive = false;
				return false;
			}
			if (InKeyEvent.IsAltDown() && (Key == EKeys::Tab || Key == EKeys::F4))
			{
				Mailbox->bCancelled = true;
				Mailbox->bActive = false;
				return false;
			}

			if (Key == EKeys::Escape)
			{
				Mailbox->bCancelled = true;
				Mailbox->bActive = false;
				return true;
			}

			Mailbox->CapturedKey = Key;
			Mailbox->bHasKey = true;
			Mailbox->bActive = false;
			return true;
		}

		virtual bool HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
		{
			if (!Mailbox->bActive)
			{
				return false;
			}
			if (GFrameCounter == Mailbox->StartFrame)
			{
				return true;
			}

			const FKey Button = MouseEvent.GetEffectingButton();
			if (Button.IsValid())
			{
				Mailbox->CapturedKey = Button;
				Mailbox->bHasKey = true;
				Mailbox->bActive = false;
			}
			return true;
		}

		virtual bool HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
		{
			// Consume only the release of a mouse button we just captured so buttons underneath never click.
			return Mailbox->bHasKey;
		}

		virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication& SlateApp, const FPointerEvent& InWheelEvent, const FPointerEvent* InGestureEvent) override
		{
			if (!Mailbox->bActive)
			{
				return false;
			}
			if (GFrameCounter == Mailbox->StartFrame)
			{
				return true;
			}

			const float Delta = InWheelEvent.GetWheelDelta();
			if (!FMath::IsNearlyZero(Delta))
			{
				Mailbox->CapturedKey = Delta > 0.0f ? EKeys::MouseScrollUp : EKeys::MouseScrollDown;
				Mailbox->bHasKey = true;
				Mailbox->bActive = false;
				return true;
			}
			return false;
		}

	private:
		TSharedRef<FCalyxKeyCaptureMailbox> Mailbox;
	};
}

class SCalyxDesktopOverlay;

// ------------------------------------------------------------------ Private Implementation

struct FCalyxDesktop::FImpl
{
	explicit FImpl(FCalyxDesktop& InOwner)
		: Owner(InOwner)
	{
	}

	FCalyxDesktop& Owner;
	TWeakObjectPtr<ACalyxController> OwnerController;
	TWeakObjectPtr<UGameViewportClient> AttachedViewport;
	TSharedPtr<SCalyxDesktopOverlay> OverlayWidget;

	FDelegateHandle ActivationHandle;
	TSharedPtr<FCalyxKeyCaptureMailbox> CaptureMailbox;
	TSharedPtr<FCalyxDesktopKeyCaptureProcessor> CaptureProcessor;

	bool bInitialized = false;
	bool bMenuOpen = false;
	bool bWindowActive = true;
	bool bAwaitingClickToResume = false;
	bool bLastOtherPanel = false;

	bool bCursorOwned = false;
	bool bCursorWasFreeBeforeOpen = false;
	bool bDisplayConfirmOwnedCursor = false;

	bool bSyncedShowNames = false;
	bool bLastObservedShowNames = true;
	bool bPrefsDirty = false;

	uint64 LastConsumedFrame = 0;
	uint64 ReactivatedFrame = 0;

	// Navigation & confirmation modals
	CalyxDesktopUI::EDesktopTab ActiveTab = CalyxDesktopUI::EDesktopTab::Game;
	int32 FocusedRowByTab[CalyxDesktopUI::TabCount] = { 0, 0, 0, 0, 0 };
	bool bExitConfirmOpen = false;
	bool bDefaultsConfirmOpen = false;
	int32 ConfirmButtonFocus = 0; // 0 = Cancel, 1 = Confirm

	// Keybind capture
	bool bCapturingKey = false;
	ECalBind CaptureAction = ECalBind::Forward;

	// Display settings & 15s revert confirmation
	FCalScreen CurrentScreen;
	FCalScreen DraftScreen;
	FCalScreen PendingScreen;
	TArray<FIntPoint> ResolutionChoices;
	int32 LastFullscreenMode = 1; // Defaults to Borderless Fullscreen
	bool bDisplayConfirmPending = false;
	float DisplayConfirmRemaining = 0.0f;
	double DisplayConfirmDeadline = 0.0;

	// Feedback notice strip
	FString FeedbackText;
	CalyxDesktopUI::EFeedbackTone FeedbackTone = CalyxDesktopUI::EFeedbackTone::None;

	// Cached viewport sizing
	float CachedScale = 1.0f;
	float CachedCardMaxHeight = CalyxDesktopUI::CardDefaultMaxHeight;

	// Helpers
	bool ShouldEnableForController(const ACalyxController& PC) const;
	bool TryAttachOverlay(ACalyxController& PC);
	bool IsExternalSlateFocusBlocking() const;
	int32 ResolveSlateUserIndex(const ACalyxController& PC) const;
	void UpdateViewportScale(const ACalyxController& PC);
	void ClearHeldActions(ACalyxController& PC) const;
	void AcquireCursor(ACalyxController& PC);
	void ReleaseCursor(ACalyxController& PC, bool bForceLockGame = false);
	void ReturnFocusToGameViewport(ACalyxController& PC);
	void MarkInputConsumedThisFrame();

	void SyncShowNames(ACalyxController& PC);
	void SavePrefsWithFeedback(bool bShowSuccessToast = false);
	void SetFeedback(const FString& Text, CalyxDesktopUI::EFeedbackTone Tone);
	void ClearFeedback();

	void RefreshScreenFromEngine(bool bResetDraft);
	void RefreshScreenChoices();
	int32 FindResolutionIndex(const FIntPoint& Res) const;
	bool ApplyScreenCandidate(const FCalScreen& Candidate, bool bOtherPanel);
	void ConfirmPendingDisplay();
	void RevertPendingDisplay(bool bTimedOut);
	void ToggleFullscreen(ACalyxController& PC, bool bOtherPanel, bool bUseDraftBase);

	void StartRebindCapture(ECalBind Action);
	void StopRebindCapture();
	void ProcessRebindMailbox(ACalyxController& PC);

	void OpenInternal(ACalyxController* PC, bool bCalledFromExternalButton);
	void CloseMenu(ACalyxController& PC, bool bOtherPanel, bool bForceLockToGame = false);

	void OnSlateActivationChanged(const bool bActive);
	void ActivationChanged(bool bActive);
	void ResumeFromFocusLoss(ACalyxController* PC, bool bOtherPanel, bool bOpenMenuInstead);

	int32& ActiveFocusedRow() { return FocusedRowByTab[int32(ActiveTab)]; }
	int32 ActiveFocusedRow() const { return FocusedRowByTab[int32(ActiveTab)]; }
	void SetActiveTab(CalyxDesktopUI::EDesktopTab Tab);
	void MoveRowFocus(int32 Delta);
	void AdjustFocusedRow(ACalyxController& PC, int32 Delta);
	void ActivateFocusedRow(ACalyxController& PC, bool bOtherPanel);

	// UI callbacks
	void OnTabClicked(CalyxDesktopUI::EDesktopTab Tab);
	void OnReturnClicked();
	void OnToggleFullscreenClicked(bool bFromDisplayTab);
	void OnRequestExitClicked();
	void OnConfirmExitClicked();
	void OnCancelExitClicked();
	void OnRequestDefaultsClicked();
	void OnConfirmDefaultsClicked();
	void OnCancelDefaultsClicked();
	void OnDismissFeedbackClicked();

	void OnSensitivityChanged(float NewValue, bool bCommitSave);
	void OnUiScaleChanged(float NewValue, bool bCommitSave);
	void OnMasterVolumeChanged(float NewValue, bool bCommitSave);
	void OnEffectsVolumeChanged(float NewValue, bool bCommitSave);
	void OnAmbienceVolumeChanged(float NewValue, bool bCommitSave);
	void OnToggleGameplayBool(int32 RowIndex);

	void OnDisplayModePicked(int32 Mode);
	void OnResolutionStep(int32 Delta);
	void OnQualityPicked(int32 Quality);
	void OnApplyDisplayClicked();
	void OnConfirmDisplayClicked();
	void OnRevertDisplayClicked();

	void OnKeybindRowClicked(ECalBind Action);
	void OnResetKeybindsClicked();

	void OnResumeLeftClicked();
	void OnResumeOpenMenuClicked();

	void SyncOverlayIfAttached();
	bool HandleInput(ACalyxController& PC, float Dt, bool bOtherPanel);
	void Shutdown();
};

// ------------------------------------------------------------------ Non-focus-stealing Click Catchers

class SCalyxDesktopResumeCatcher final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCalyxDesktopResumeCatcher) {}
		SLATE_ARGUMENT(FCalyxDesktop::FImpl* const*, OwnerSlot)
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		OwnerSlot = InArgs._OwnerSlot;
		ChildSlot[ InArgs._Content.Widget ];
	}

	virtual bool SupportsKeyboardFocus() const override
	{
		// Critical: clicking the resume overlay must never steal keyboard focus from Chat or Character Creator.
		return false;
	}

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		FCalyxDesktop::FImpl* Impl = OwnerSlot ? *OwnerSlot : nullptr;
		if (Impl && MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
		{
			Impl->OnResumeLeftClicked();
		}
		return FReply::Handled();
	}

private:
	FCalyxDesktop::FImpl* const* OwnerSlot = nullptr;
};

class SCalyxDesktopBackdropCatcher final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCalyxDesktopBackdropCatcher) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		ChildSlot[ InArgs._Content.Widget ];
	}

	virtual bool SupportsKeyboardFocus() const override
	{
		return false;
	}

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		return FReply::Handled();
	}
};

// ------------------------------------------------------------------ Pure Slate Desktop Overlay

class SCalyxDesktopOverlay final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCalyxDesktopOverlay) {}
		SLATE_ARGUMENT(FCalyxDesktop::FImpl*, Owner)
	SLATE_END_ARGS()

	virtual ~SCalyxDesktopOverlay() override
	{
		Owner = nullptr;
		// Detach children before Style member destructs so brushes stay valid through Slate teardown.
		ChildSlot.DetachWidget();
	}

	void DetachOwner()
	{
		Owner = nullptr;
	}

	void SetScale(float InScale)
	{
		CurrentScale = FMath::Clamp(InScale, 0.1f, 3.0f);
	}

	bool HasAnyPanelFocus() const
	{
		if (!FSlateApplication::IsInitialized())
		{
			return false;
		}
		const TSharedRef<const SWidget> Self = AsShared();
		const TSharedPtr<SWidget> Focused = FSlateApplication::Get().GetKeyboardFocusedWidget();
		return Focused.IsValid() && (Focused == Self || FSlateApplication::Get().HasFocusedDescendants(Self));
	}

	void ScrollFocusedRowIntoView(CalyxDesktopUI::EDesktopTab Tab, int32 RowIndex)
	{
		if (!BodyScrollBox.IsValid())
		{
			return;
		}
		TSharedPtr<SWidget> Target;
		switch (Tab)
		{
		case CalyxDesktopUI::EDesktopTab::Game:
			if (GameRowBorders.IsValidIndex(RowIndex)) Target = GameRowBorders[RowIndex];
			break;
		case CalyxDesktopUI::EDesktopTab::Gameplay:
			if (GameplayRowBorders.IsValidIndex(RowIndex)) Target = GameplayRowBorders[RowIndex];
			break;
		case CalyxDesktopUI::EDesktopTab::Display:
			if (DisplayRowBorders.IsValidIndex(RowIndex)) Target = DisplayRowBorders[RowIndex];
			break;
		case CalyxDesktopUI::EDesktopTab::Audio:
			if (AudioRowBorders.IsValidIndex(RowIndex)) Target = AudioRowBorders[RowIndex];
			break;
		case CalyxDesktopUI::EDesktopTab::Keybinds:
			if (KeybindRowBorders.IsValidIndex(RowIndex)) Target = KeybindRowBorders[RowIndex];
			break;
		default:
			break;
		}
		if (Target.IsValid())
		{
			BodyScrollBox->ScrollDescendantIntoView(Target, true, EDescendantScrollDestination::IntoView, 14.0f);
		}
	}

	void ResetScrollToTop()
	{
		if (BodyScrollBox.IsValid())
		{
			BodyScrollBox->ScrollToStart();
		}
	}

	bool IsResumeOpenMenuHovered() const
	{
		return ResumeOpenMenuBtn.IsValid() && ResumeOpenMenuBtn->GetVisibility() == EVisibility::Visible && ResumeOpenMenuBtn->IsHovered();
	}

	void Construct(const FArguments& InArgs)
	{
		Owner = InArgs._Owner;
		const CalyxDesktopUI::FPalette& P = Style.Colors;

		auto MakeSectionLabel = [&](const TCHAR* Title, float TopPad = 6.0f) -> TSharedRef<SWidget>
		{
			return SNew(SBox)
				.Padding(FMargin(2.0f, TopPad, 2.0f, 3.0f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(Title))
					.Font(Style.FontSection)
					.ColorAndOpacity(P.Brass)
				];
		};

		// ---- Tab Strip (5 pages)
		TSharedRef<SHorizontalBox> TabStrip = SNew(SHorizontalBox);
		TabButtons.Empty();
		TabTexts.Empty();
		for (int32 i = 0; i < CalyxDesktopUI::TabCount; ++i)
		{
			const CalyxDesktopUI::EDesktopTab Tab = static_cast<CalyxDesktopUI::EDesktopTab>(i);
			TSharedPtr<SButton> Btn;
			TSharedPtr<STextBlock> Txt;
			TabStrip->AddSlot()
				.FillWidth(1.0f)
				.Padding(FMargin(i == 0 ? 0.0f : 4.0f, 0.0f, 0.0f, 0.0f))
				[
					SAssignNew(Btn, SButton)
					.ButtonStyle(&Style.TabIdleButtonStyle)
					.IsFocusable(false)
					.OnClicked_Lambda([this, Tab]()
					{
						if (Owner) Owner->OnTabClicked(Tab);
						return FReply::Handled();
					})
					[
						SNew(SBox)
						.HAlign(HAlign_Center)
						[
							SAssignNew(Txt, STextBlock)
							.Text(FText::FromString(FString::Printf(TEXT("%d  %s"), i + 1, CalyxDesktopUI::TabName(Tab))))
							.Font(Style.FontLabel)
							.ColorAndOpacity(P.IvorySoft)
						]
					]
				];
			TabButtons.Add(Btn);
			TabTexts.Add(Txt);
		}

		// ---- Tab 0: GAME (7 rows)
		TSharedRef<SVerticalBox> GameBox = SNew(SVerticalBox);
		GameRowBorders.Empty();
		GameRowButtons.Empty();
		GameRowTitles.Empty();
		GameRowMetaTexts.Empty();

		auto AddGameActionRow = [&](int32 RowIdx, const TCHAR* Title, const TCHAR* Sub, const FButtonStyle* BtnStyle, TFunction<void()> OnClick)
		{
			TSharedPtr<SBorder> Border;
			TSharedPtr<SButton> Btn;
			TSharedPtr<STextBlock> TitleTxt;
			TSharedPtr<STextBlock> MetaTxt;

			GameBox->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, RowIdx == 0 ? 0.0f : 4.0f, 0.0f, 0.0f))
				[
					SAssignNew(Border, SBorder)
					.BorderImage(&Style.NoBrush)
					.Padding(1.5f)
					[
						SAssignNew(Btn, SButton)
						.ButtonStyle(BtnStyle)
						.IsFocusable(false)
						.OnClicked_Lambda([OnClick]()
						{
							OnClick();
							return FReply::Handled();
						})
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.VAlign(VAlign_Center)
							[
								SAssignNew(TitleTxt, STextBlock)
								.Text(FText::FromString(Title))
								.Font(Style.FontBodyBold)
								.ColorAndOpacity(P.Ivory)
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(FMargin(10.0f, 0.0f, 0.0f, 0.0f))
							[
								SAssignNew(MetaTxt, STextBlock)
								.Text(FText::FromString(Sub))
								.Font(Style.FontSmall)
								.ColorAndOpacity(P.IvoryMuted)
							]
						]
					]
				];

			GameRowBorders.Add(Border);
			GameRowButtons.Add(Btn);
			GameRowTitles.Add(TitleTxt);
			GameRowMetaTexts.Add(MetaTxt);
		};

		AddGameActionRow(0, TEXT("RETURN TO GAME"), TEXT("ESC"), &Style.MenuActionPrimaryStyle, [this]() { if (Owner) Owner->OnReturnClicked(); });
		AddGameActionRow(1, TEXT("ENTER FULLSCREEN"), TEXT("Alt+Enter  \u00B7  15s confirm"), &Style.MenuActionRowStyle, [this]() { if (Owner) Owner->OnToggleFullscreenClicked(false); });
		AddGameActionRow(2, TEXT("GAMEPLAY & HUD"), TEXT("Mouse, comfort, scale, HUD toggles"), &Style.MenuActionRowStyle, [this]() { if (Owner) Owner->OnTabClicked(CalyxDesktopUI::EDesktopTab::Gameplay); });
		AddGameActionRow(3, TEXT("DISPLAY & GRAPHICS"), TEXT("Windowed  \u00B7  1280 \u00D7 720  \u00B7  High"), &Style.MenuActionRowStyle, [this]() { if (Owner) Owner->OnTabClicked(CalyxDesktopUI::EDesktopTab::Display); });
		AddGameActionRow(4, TEXT("AUDIO"), TEXT("Master 100%"), &Style.MenuActionRowStyle, [this]() { if (Owner) Owner->OnTabClicked(CalyxDesktopUI::EDesktopTab::Audio); });
		AddGameActionRow(5, TEXT("KEYBINDS"), TEXT("20 actions  \u00B7  click or Enter to remap"), &Style.MenuActionRowStyle, [this]() { if (Owner) Owner->OnTabClicked(CalyxDesktopUI::EDesktopTab::Keybinds); });
		AddGameActionRow(6, TEXT("EXIT GAME"), TEXT("Confirm before leaving"), &Style.MenuActionDangerStyle, [this]() { if (Owner) Owner->OnRequestExitClicked(); });

		GamePanel = GameBox;

		// ---- Helper to build slider & toggle rows
		auto BuildSliderRow = [&](
			TSharedRef<SVerticalBox>& Parent,
			TArray<TSharedPtr<SBorder>>& RowList,
			const TCHAR* Title,
			const TCHAR* Subtitle,
			float MinVal,
			float MaxVal,
			float StepVal,
			TSharedPtr<SSlider>& OutSlider,
			TSharedPtr<STextBlock>& OutValueText,
			TFunction<void(float, bool)> OnChanged,
			TFunction<void(int32)> OnStep)
		{
			TSharedPtr<SBorder> RowBorder;
			Parent->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 2.5f))
				[
					SAssignNew(RowBorder, SBorder)
					.BorderImage(&Style.CardBrush)
					.Padding(FMargin(10.0f, 6.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 10.0f, 0.0f))
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(STextBlock)
								.Text(FText::FromString(Title))
								.Font(Style.FontBodyBold)
								.ColorAndOpacity(P.Ivory)
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(STextBlock)
								.Text(FText::FromString(Subtitle))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvoryMuted)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
						[
							SNew(SButton)
							.ButtonStyle(&Style.StepButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([OnStep]()
							{
								OnStep(-1);
								return FReply::Handled();
							})
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("\u25C0")))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvorySoft)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(SBox)
							.WidthOverride(168.0f)
							[
								SAssignNew(OutSlider, SSlider)
								.Style(&Style.SliderStyle)
								.MinValue(MinVal)
								.MaxValue(MaxVal)
								.StepSize(StepVal)
								.IsFocusable(false)
								.OnValueChanged_Lambda([this, OnChanged](float Val)
								{
									if (!bSuppressSliderEvents)
									{
										OnChanged(Val, false);
									}
								})
								.OnMouseCaptureEnd_Lambda([this, OutSliderPtr = &OutSlider, OnChanged]()
								{
									if (!bSuppressSliderEvents && OutSliderPtr && OutSliderPtr->IsValid())
									{
										OnChanged((*OutSliderPtr)->GetValue(), true);
									}
								})
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(4.0f, 0.0f, 8.0f, 0.0f))
						[
							SNew(SButton)
							.ButtonStyle(&Style.StepButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([OnStep]()
							{
								OnStep(+1);
								return FReply::Handled();
							})
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("\u25B6")))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvorySoft)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(SBox)
							.WidthOverride(56.0f)
							.HAlign(HAlign_Right)
							[
								SAssignNew(OutValueText, STextBlock)
								.Font(Style.FontSmallBold)
								.ColorAndOpacity(P.BrassBright)
							]
						]
					]
				];
			RowList.Add(RowBorder);
		};

		auto BuildToggleRow = [&](
			TSharedRef<SVerticalBox>& Parent,
			TArray<TSharedPtr<SBorder>>& RowList,
			const TCHAR* Title,
			const TCHAR* Subtitle,
			TSharedPtr<STextBlock>* OutSubtitleText,
			TSharedPtr<SButton>& OutBtn,
			TSharedPtr<STextBlock>& OutBtnText,
			int32 GameplayRowIdx)
		{
			TSharedPtr<SBorder> RowBorder;
			TSharedPtr<STextBlock> SubTxt;
			Parent->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 2.5f))
				[
					SAssignNew(RowBorder, SBorder)
					.BorderImage(&Style.CardBrush)
					.Padding(FMargin(10.0f, 6.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 10.0f, 0.0f))
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(STextBlock)
								.Text(FText::FromString(Title))
								.Font(Style.FontBodyBold)
								.ColorAndOpacity(P.Ivory)
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SAssignNew(SubTxt, STextBlock)
								.Text(FText::FromString(Subtitle))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvoryMuted)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SAssignNew(OutBtn, SButton)
							.ButtonStyle(&Style.SubtleButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this, GameplayRowIdx]()
							{
								if (Owner) Owner->OnToggleGameplayBool(GameplayRowIdx);
								return FReply::Handled();
							})
							[
								SNew(SBox)
								.MinDesiredWidth(72.0f)
								.HAlign(HAlign_Center)
								[
									SAssignNew(OutBtnText, STextBlock)
									.Font(Style.FontLabel)
									.ColorAndOpacity(P.Ivory)
								]
							]
						]
					]
				];
			if (OutSubtitleText)
			{
				*OutSubtitleText = SubTxt;
			}
			RowList.Add(RowBorder);
		};

		// ---- Tab 1: GAMEPLAY & HUD (8 rows)
		TSharedRef<SVerticalBox> GameplayBox = SNew(SVerticalBox);
		GameplayRowBorders.Empty();

		GameplayBox->AddSlot().AutoHeight()[ MakeSectionLabel(TEXT("CAMERA & COMFORT"), 0.0f) ];
		BuildSliderRow(
			GameplayBox, GameplayRowBorders,
			TEXT("Mouse Sensitivity"), TEXT("Camera orbit and aim speed (0.20\u00D7 \u2013 3.00\u00D7)"),
			CalyxDesktopUI::SensitivityMin, CalyxDesktopUI::SensitivityMax, CalyxDesktopUI::SensitivityStep,
			SensitivitySlider, SensitivityValueText,
			[this](float Val, bool bCommit) { if (Owner) Owner->OnSensitivityChanged(Val, bCommit); },
			[this](int32 Dir) { if (Owner) Owner->OnSensitivityChanged(Owner->Owner.Prefs.Sensitivity + float(Dir) * CalyxDesktopUI::SensitivityStep, true); });

		BuildToggleRow(GameplayBox, GameplayRowBorders, TEXT("Invert Look Y"), TEXT("Flip vertical mouse camera movement"), nullptr, InvertYBtn, InvertYText, 1);
		BuildToggleRow(GameplayBox, GameplayRowBorders, TEXT("Reduce Camera Shake"), TEXT("Soften impact and boss shockwave trauma"), nullptr, ReduceShakeBtn, ReduceShakeText, 2);

		GameplayBox->AddSlot().AutoHeight()[ MakeSectionLabel(TEXT("HEADS-UP DISPLAY"), 8.0f) ];
		BuildToggleRow(GameplayBox, GameplayRowBorders, TEXT("Floating Damage Numbers"), TEXT("Show server-confirmed hit, crit and block numbers"), nullptr, NumbersBtn, NumbersText, 3);
		BuildToggleRow(GameplayBox, GameplayRowBorders, TEXT("Overhead Nameplates"), TEXT("Show teammate and enemy overhead names (synced with toggle key)"), &NameplatesSubText, NameplatesBtn, NameplatesText, 4);
		BuildToggleRow(GameplayBox, GameplayRowBorders, TEXT("Compass & Waypoints"), TEXT("Show relay trail and horizon direction markers"), nullptr, CompassBtn, CompassText, 5);
		BuildToggleRow(GameplayBox, GameplayRowBorders, TEXT("Combat Log"), TEXT("Show recent combat events in the HUD"), nullptr, CombatLogBtn, CombatLogText, 6);

		BuildSliderRow(
			GameplayBox, GameplayRowBorders,
			TEXT("HUD & Menu Scale"), TEXT("Desktop interface scale (75% \u2013 150%, auto-fits small viewports)"),
			CalyxDesktopUI::UiScaleMin, CalyxDesktopUI::UiScaleMax, CalyxDesktopUI::UiScaleStep,
			UiScaleSlider, UiScaleValueText,
			[this](float Val, bool bCommit) { if (Owner) Owner->OnUiScaleChanged(Val, bCommit); },
			[this](int32 Dir) { if (Owner) Owner->OnUiScaleChanged(Owner->Owner.Prefs.Scale + float(Dir) * CalyxDesktopUI::UiScaleStep, true); });

		GameplayPanel = GameplayBox;

		// ---- Tab 2: DISPLAY & GRAPHICS (5 rows)
		TSharedRef<SVerticalBox> DisplayBox = SNew(SVerticalBox);
		DisplayRowBorders.Empty();

		DisplayBox->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
			[
				SAssignNew(DisplayStatusBorder, SBorder)
				.BorderImage(&Style.WellBrush)
				.Padding(FMargin(10.0f, 7.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SAssignNew(DisplayActiveSummaryText, STextBlock)
						.Font(Style.FontSmallBold)
						.ColorAndOpacity(P.TealBright)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
					[
						SAssignNew(DisplayDraftNoteText, STextBlock)
						.Font(Style.FontMicro)
						.ColorAndOpacity(P.IvoryMuted)
						.AutoWrapText(true)
					]
				]
			];

		// Row 0: Display Mode (Windowed / Borderless / Exclusive)
		{
			TSharedPtr<SBorder> RowBorder;
			TSharedRef<SHorizontalBox> ModeButtonsBox = SNew(SHorizontalBox);
			DisplayModeButtons.Empty();
			static const TCHAR* ModeLabels[3] = { TEXT("WINDOWED"), TEXT("BORDERLESS"), TEXT("EXCLUSIVE") };
			for (int32 m = 0; m < 3; ++m)
			{
				TSharedPtr<SButton> Btn;
				ModeButtonsBox->AddSlot()
					.AutoWidth()
					.Padding(FMargin(m == 0 ? 0.0f : 4.0f, 0.0f, 0.0f, 0.0f))
					[
						SAssignNew(Btn, SButton)
						.ButtonStyle(&Style.SubtleButtonStyle)
						.IsFocusable(false)
						.OnClicked_Lambda([this, m]()
						{
							if (Owner) Owner->OnDisplayModePicked(m);
							return FReply::Handled();
						})
						[
							SNew(STextBlock)
							.Text(FText::FromString(ModeLabels[m]))
							.Font(Style.FontLabel)
							.ColorAndOpacity(P.Ivory)
						]
					];
				DisplayModeButtons.Add(Btn);
			}

			DisplayBox->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 2.5f))
				[
					SAssignNew(RowBorder, SBorder)
					.BorderImage(&Style.CardBrush)
					.Padding(FMargin(10.0f, 6.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("Display Mode")))
								.Font(Style.FontBodyBold)
								.ColorAndOpacity(P.Ivory)
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("Windowed, Borderless Fullscreen, or Exclusive Fullscreen")))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvoryMuted)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							ModeButtonsBox
						]
					]
				];
			DisplayRowBorders.Add(RowBorder);
		}

		// Row 1: Resolution Stepper
		{
			TSharedPtr<SBorder> RowBorder;
			DisplayBox->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 2.5f))
				[
					SAssignNew(RowBorder, SBorder)
					.BorderImage(&Style.CardBrush)
					.Padding(FMargin(10.0f, 6.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("Resolution")))
								.Font(Style.FontBodyBold)
								.ColorAndOpacity(P.Ivory)
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								SAssignNew(ResolutionSubText, STextBlock)
								.Text(FText::FromString(TEXT("Available desktop resolutions for this monitor")))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvoryMuted)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
						[
							SNew(SButton)
							.ButtonStyle(&Style.StepButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]()
							{
								if (Owner) Owner->OnResolutionStep(-1);
								return FReply::Handled();
							})
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("\u25C0")))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvorySoft)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(SBox)
							.MinDesiredWidth(116.0f)
							.HAlign(HAlign_Center)
							[
								SAssignNew(ResolutionValueText, STextBlock)
								.Font(Style.FontSmallBold)
								.ColorAndOpacity(P.Ivory)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f))
						[
							SNew(SButton)
							.ButtonStyle(&Style.StepButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]()
							{
								if (Owner) Owner->OnResolutionStep(+1);
								return FReply::Handled();
							})
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("\u25B6")))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvorySoft)
							]
						]
					]
				];
			DisplayRowBorders.Add(RowBorder);
		}

		// Row 2: Graphics Preset (Low / Medium / High / Epic)
		{
			TSharedPtr<SBorder> RowBorder;
			TSharedRef<SHorizontalBox> QualityButtonsBox = SNew(SHorizontalBox);
			DisplayQualityButtons.Empty();
			static const TCHAR* QualityLabels[4] = { TEXT("LOW"), TEXT("MEDIUM"), TEXT("HIGH"), TEXT("EPIC") };
			for (int32 q = 0; q < 4; ++q)
			{
				TSharedPtr<SButton> Btn;
				QualityButtonsBox->AddSlot()
					.AutoWidth()
					.Padding(FMargin(q == 0 ? 0.0f : 4.0f, 0.0f, 0.0f, 0.0f))
					[
						SAssignNew(Btn, SButton)
						.ButtonStyle(&Style.SubtleButtonStyle)
						.IsFocusable(false)
						.OnClicked_Lambda([this, q]()
						{
							if (Owner) Owner->OnQualityPicked(q);
							return FReply::Handled();
						})
						[
							SNew(STextBlock)
							.Text(FText::FromString(QualityLabels[q]))
							.Font(Style.FontLabel)
							.ColorAndOpacity(P.Ivory)
						]
					];
				DisplayQualityButtons.Add(Btn);
			}

			DisplayBox->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 2.5f))
				[
					SAssignNew(RowBorder, SBorder)
					.BorderImage(&Style.CardBrush)
					.Padding(FMargin(10.0f, 6.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("Graphics Preset")))
								.Font(Style.FontBodyBold)
								.ColorAndOpacity(P.Ivory)
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("Shadows, Lumen GI, foliage density and post-processing")))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvoryMuted)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							QualityButtonsBox
						]
					]
				];
			DisplayRowBorders.Add(RowBorder);
		}

		// Row 3: Apply Display Settings
		{
			TSharedPtr<SBorder> RowBorder;
			DisplayBox->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 6.0f, 0.0f, 2.5f))
				[
					SAssignNew(RowBorder, SBorder)
					.BorderImage(&Style.CardBrush)
					.Padding(FMargin(10.0f, 6.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("Apply Display Settings")))
								.Font(Style.FontBodyBold)
								.ColorAndOpacity(P.Ivory)
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("Applies temporarily with a 15-second automatic revert timer")))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvoryMuted)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SAssignNew(DisplayApplyBtn, SButton)
							.ButtonStyle(&Style.TealButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]()
							{
								if (Owner) Owner->OnApplyDisplayClicked();
								return FReply::Handled();
							})
							[
								SAssignNew(DisplayApplyText, STextBlock)
								.Text(FText::FromString(TEXT("APPLY CHANGES")))
								.Font(Style.FontLabel)
								.ColorAndOpacity(P.Ivory)
							]
						]
					]
				];
			DisplayRowBorders.Add(RowBorder);
		}

		// Row 4: Quick Enter / Exit Fullscreen
		{
			TSharedPtr<SBorder> RowBorder;
			DisplayBox->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 2.5f))
				[
					SAssignNew(RowBorder, SBorder)
					.BorderImage(&Style.CardBrush)
					.Padding(FMargin(10.0f, 6.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SAssignNew(DisplayFullscreenRowTitle, STextBlock)
								.Text(FText::FromString(TEXT("Enter Fullscreen")))
								.Font(Style.FontBodyBold)
								.ColorAndOpacity(P.Ivory)
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("Desktop shortcut: Alt+Enter or F11  \u00B7  Safe 15s revert")))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvoryMuted)
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SAssignNew(DisplayFullscreenBtn, SButton)
							.ButtonStyle(&Style.BrassButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]()
							{
								if (Owner) Owner->OnToggleFullscreenClicked(true);
								return FReply::Handled();
							})
							[
								SAssignNew(DisplayFullscreenBtnText, STextBlock)
								.Text(FText::FromString(TEXT("ENTER FULLSCREEN")))
								.Font(Style.FontLabel)
								.ColorAndOpacity(P.BrassBright)
							]
						]
					]
				];
			DisplayRowBorders.Add(RowBorder);
		}

		DisplayPanel = DisplayBox;

		// ---- Tab 3: AUDIO (3 rows)
		TSharedRef<SVerticalBox> AudioBox = SNew(SVerticalBox);
		AudioRowBorders.Empty();

		AudioBox->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
			[
				SNew(SBorder)
				.BorderImage(&Style.WellBrush)
				.Padding(FMargin(10.0f, 7.0f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("Audio pauses automatically while Calyx is unfocused and resumes when you click back into the window.")))
					.Font(Style.FontSmall)
					.ColorAndOpacity(P.IvorySoft)
					.AutoWrapText(true)
				]
			];

		BuildSliderRow(
			AudioBox, AudioRowBorders,
			TEXT("Master Volume"), TEXT("Overall desktop game loudness"),
			CalyxDesktopUI::VolumeMin, CalyxDesktopUI::VolumeMax, CalyxDesktopUI::VolumeStep,
			MasterSlider, MasterValueText,
			[this](float Val, bool bCommit) { if (Owner) Owner->OnMasterVolumeChanged(Val, bCommit); },
			[this](int32 Dir) { if (Owner) Owner->OnMasterVolumeChanged(Owner->Owner.Prefs.Master + float(Dir) * CalyxDesktopUI::VolumeStep, true); });

		BuildSliderRow(
			AudioBox, AudioRowBorders,
			TEXT("Effects Volume"), TEXT("Footsteps, weapon strikes, machine telegraphs and impacts"),
			CalyxDesktopUI::VolumeMin, CalyxDesktopUI::VolumeMax, CalyxDesktopUI::VolumeStep,
			EffectsSlider, EffectsValueText,
			[this](float Val, bool bCommit) { if (Owner) Owner->OnEffectsVolumeChanged(Val, bCommit); },
			[this](int32 Dir) { if (Owner) Owner->OnEffectsVolumeChanged(Owner->Owner.Prefs.Effects + float(Dir) * CalyxDesktopUI::VolumeStep, true); });

		BuildSliderRow(
			AudioBox, AudioRowBorders,
			TEXT("Ambience Volume"), TEXT("Valley wind, forest bed and Foundry atmosphere"),
			CalyxDesktopUI::VolumeMin, CalyxDesktopUI::VolumeMax, CalyxDesktopUI::VolumeStep,
			AmbienceSlider, AmbienceValueText,
			[this](float Val, bool bCommit) { if (Owner) Owner->OnAmbienceVolumeChanged(Val, bCommit); },
			[this](int32 Dir) { if (Owner) Owner->OnAmbienceVolumeChanged(Owner->Owner.Prefs.Ambience + float(Dir) * CalyxDesktopUI::VolumeStep, true); });

		AudioPanel = AudioBox;

		// ---- Tab 4: KEYBINDS (20 actions + Reset Keybinds row)
		TSharedRef<SVerticalBox> KeybindsBox = SNew(SVerticalBox);
		KeybindRowBorders.Empty();
		KeybindButtons.Empty();
		KeybindKeyTexts.Empty();

		KeybindsBox->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))
			[
				SNew(SBorder)
				.BorderImage(&Style.WellBrush)
				.Padding(FMargin(10.0f, 6.0f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("Click any binding or press Enter to capture a new key or mouse button. Conflicts swap automatically. Press Esc to cancel capture.")))
					.Font(Style.FontMicro)
					.ColorAndOpacity(P.IvorySoft)
					.AutoWrapText(true)
				]
			];

		for (int32 i = 0; i < CalyxDesktopUI::KeybindActionCount; ++i)
		{
			if (i == int32(ECalBind::Forward))
			{
				KeybindsBox->AddSlot().AutoHeight()[ MakeSectionLabel(TEXT("MOVEMENT"), 2.0f) ];
			}
			else if (i == int32(ECalBind::Primary))
			{
				KeybindsBox->AddSlot().AutoHeight()[ MakeSectionLabel(TEXT("COMBAT & SKILLS"), 8.0f) ];
			}
			else if (i == int32(ECalBind::Interact))
			{
				KeybindsBox->AddSlot().AutoHeight()[ MakeSectionLabel(TEXT("WORLD & PANELS"), 8.0f) ];
			}

			const ECalBind Action = static_cast<ECalBind>(i);
			TSharedPtr<SBorder> RowBorder;
			TSharedPtr<SButton> BindBtn;
			TSharedPtr<STextBlock> BindKeyText;

			KeybindsBox->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 1.5f))
				[
					SAssignNew(RowBorder, SBorder)
					.BorderImage(&Style.CardBrush)
					.Padding(FMargin(10.0f, 4.5f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(FText::FromString(CalyxDesktopUI::SafeText(FCalPreferences::Label(Action))))
							.Font(Style.FontBody)
							.ColorAndOpacity(P.Ivory)
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SAssignNew(BindBtn, SButton)
							.ButtonStyle(&Style.KeyBadgeStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this, Action]()
							{
								if (Owner) Owner->OnKeybindRowClicked(Action);
								return FReply::Handled();
							})
							[
								SNew(SBox)
								.MinDesiredWidth(132.0f)
								.HAlign(HAlign_Center)
								[
									SAssignNew(BindKeyText, STextBlock)
									.Font(Style.FontLabel)
									.ColorAndOpacity(P.Ivory)
								]
							]
						]
					]
				];

			KeybindRowBorders.Add(RowBorder);
			KeybindButtons.Add(BindBtn);
			KeybindKeyTexts.Add(BindKeyText);
		}

		// Row 20: Reset Keybinds to Defaults
		{
			TSharedPtr<SBorder> RowBorder;
			KeybindsBox->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 8.0f, 0.0f, 2.0f))
				[
					SAssignNew(RowBorder, SBorder)
					.BorderImage(&Style.CardBrush)
					.Padding(FMargin(10.0f, 6.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("Restore Default Keybinds")))
							.Font(Style.FontBodyBold)
							.ColorAndOpacity(P.IvorySoft)
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(SButton)
							.ButtonStyle(&Style.BrassButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]()
							{
								if (Owner) Owner->OnResetKeybindsClicked();
								return FReply::Handled();
							})
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("RESET KEYBINDS")))
								.Font(Style.FontLabel)
								.ColorAndOpacity(P.BrassBright)
							]
						]
					]
				];
			KeybindRowBorders.Add(RowBorder);
		}

		KeybindsPanel = KeybindsBox;

		// ---- Root Overlay (Menu + Display Confirm Modal + Click-to-Resume Overlay)
		ChildSlot
		[
			SNew(SDPIScaler)
			.DPIScale_Lambda([this]() { return CurrentScale; })
			[
				SNew(SOverlay)

				// ================================================================ Layer 1: Main Desktop Escape Menu
				+ SOverlay::Slot()
				[
					SAssignNew(MenuRootOverlay, SOverlay)
					.Visibility(EVisibility::Collapsed)

					// Subtle veil over the live world
					+ SOverlay::Slot()
					[
						SNew(SCalyxDesktopBackdropCatcher)
						[
							SNew(SBorder)
							.BorderImage(&Style.WorldVeilBrush)
							.Padding(0.0f)
						]
					]

					// Centered menu card
					+ SOverlay::Slot()
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Center)
					.Padding(FMargin(14.0f))
					[
						SAssignNew(CardSizeBox, SBox)
						.WidthOverride(CalyxDesktopUI::CardWidth)
						.MaxDesiredHeight(CalyxDesktopUI::CardDefaultMaxHeight)
						[
							SNew(SBorder)
							.BorderImage(&Style.PanelBrush)
							.Padding(0.0f)
							[
								SNew(SVerticalBox)

								// Top brass rule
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

								// Header bar
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(14.0f, 10.0f, 12.0f, 9.0f))
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(FMargin(0.0f, 0.0f, 7.0f, 0.0f))
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("\u25C6")))
										.Font(Style.FontTitle)
										.ColorAndOpacity(P.Brass)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("CALYX")))
										.Font(Style.FontHero)
										.ColorAndOpacity(P.Ivory)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(FMargin(10.0f, 1.0f, 0.0f, 0.0f))
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("MENU")))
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
									.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
									[
										SAssignNew(WorldStatusBadgeBorder, SBorder)
										.BorderImage(&Style.BadgeLiveBrush)
										.Padding(FMargin(7.0f, 2.5f))
										[
											SAssignNew(WorldStatusBadgeText, STextBlock)
											.Text(FText::FromString(TEXT("WORLD LIVE")))
											.Font(Style.FontMicro)
											.ColorAndOpacity(P.TealBright)
										]
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SNew(SButton)
										.ButtonStyle(&Style.SubtleButtonStyle)
										.IsFocusable(false)
										.OnClicked_Lambda([this]()
										{
											if (Owner) Owner->OnReturnClicked();
											return FReply::Handled();
										})
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("ESC  RETURN")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.IvorySoft)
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

								// Tab strip
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(12.0f, 8.0f, 12.0f, 8.0f))
								[
									TabStrip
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

								// Feedback banner
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(12.0f, 8.0f, 12.0f, 0.0f))
								[
									SAssignNew(FeedbackBorder, SBorder)
									.BorderImage(&Style.NoticeInfoBrush)
									.Padding(FMargin(9.0f, 5.5f))
									.Visibility(EVisibility::Collapsed)
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										.Padding(FMargin(0.0f, 0.0f, 7.0f, 0.0f))
										[
											SAssignNew(FeedbackGlyphText, STextBlock)
											.Text(FText::FromString(TEXT("\u25C6")))
											.Font(Style.FontSmallBold)
											.ColorAndOpacity(P.TealBright)
										]
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.VAlign(VAlign_Center)
										[
											SAssignNew(FeedbackBodyText, STextBlock)
											.Font(Style.FontSmall)
											.ColorAndOpacity(P.Ivory)
											.AutoWrapText(true)
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										.Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
										[
											SNew(SButton)
											.ButtonStyle(&Style.StepButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]()
											{
												if (Owner) Owner->OnDismissFeedbackClicked();
												return FReply::Handled();
											})
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("\u00D7")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.IvoryMuted)
											]
										]
									]
								]

								// Scrollable body
								+ SVerticalBox::Slot()
								.FillHeight(1.0f)
								.Padding(FMargin(12.0f, 8.0f, 8.0f, 8.0f))
								[
									SAssignNew(BodyScrollBox, SScrollBox)
									.Style(&Style.ScrollBoxStyle)
									.ScrollBarStyle(&Style.ScrollBarStyle)
									.ScrollBarThickness(FVector2f(4.0f, 4.0f))
									.ScrollBarPadding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
									.ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
									+ SScrollBox::Slot()[ GamePanel.ToSharedRef() ]
									+ SScrollBox::Slot()[ GameplayPanel.ToSharedRef() ]
									+ SScrollBox::Slot()[ DisplayPanel.ToSharedRef() ]
									+ SScrollBox::Slot()[ AudioPanel.ToSharedRef() ]
									+ SScrollBox::Slot()[ KeybindsPanel.ToSharedRef() ]
								]

								// Keybind Capture Banner
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(12.0f, 0.0f, 12.0f, 8.0f))
								[
									SAssignNew(CaptureBannerBorder, SBorder)
									.BorderImage(&Style.NoticeWarnBrush)
									.Padding(FMargin(10.0f, 7.0f))
									.Visibility(EVisibility::Collapsed)
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.VAlign(VAlign_Center)
										[
											SAssignNew(CaptureBannerText, STextBlock)
											.Font(Style.FontSmallBold)
											.ColorAndOpacity(P.BrassBright)
											.AutoWrapText(true)
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										.Padding(FMargin(10.0f, 0.0f, 0.0f, 0.0f))
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("ESC TO CANCEL")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.IvorySoft)
										]
									]
								]

								// Explicit Exit Game Confirmation Bar
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(12.0f, 0.0f, 12.0f, 8.0f))
								[
									SAssignNew(ExitConfirmBorder, SBorder)
									.BorderImage(&Style.NoticeErrorBrush)
									.Padding(FMargin(10.0f, 7.0f))
									.Visibility(EVisibility::Collapsed)
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.VAlign(VAlign_Center)
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("Exit Calyx now? Your local preferences are saved.")))
											.Font(Style.FontSmallBold)
											.ColorAndOpacity(P.Ivory)
											.AutoWrapText(true)
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										.Padding(FMargin(8.0f, 0.0f, 6.0f, 0.0f))
										[
											SAssignNew(ExitCancelBtn, SButton)
											.ButtonStyle(&Style.SubtleButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]()
											{
												if (Owner) Owner->OnCancelExitClicked();
												return FReply::Handled();
											})
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("CANCEL  [ESC]")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.IvorySoft)
											]
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										[
											SAssignNew(ExitConfirmBtn, SButton)
											.ButtonStyle(&Style.EmberButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]()
											{
												if (Owner) Owner->OnConfirmExitClicked();
												return FReply::Handled();
											})
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("EXIT GAME")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.EmberBright)
											]
										]
									]
								]

								// Defaults Confirmation Bar
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(12.0f, 0.0f, 12.0f, 8.0f))
								[
									SAssignNew(DefaultsConfirmBorder, SBorder)
									.BorderImage(&Style.NoticeWarnBrush)
									.Padding(FMargin(10.0f, 7.0f))
									.Visibility(EVisibility::Collapsed)
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.VAlign(VAlign_Center)
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("Restore all preferences and keybinds to defaults?")))
											.Font(Style.FontSmallBold)
											.ColorAndOpacity(P.Ivory)
											.AutoWrapText(true)
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										.Padding(FMargin(8.0f, 0.0f, 6.0f, 0.0f))
										[
											SAssignNew(DefaultsCancelBtn, SButton)
											.ButtonStyle(&Style.SubtleButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]()
											{
												if (Owner) Owner->OnCancelDefaultsClicked();
												return FReply::Handled();
											})
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("CANCEL  [ESC]")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.IvorySoft)
											]
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										[
											SAssignNew(DefaultsConfirmBtn, SButton)
											.ButtonStyle(&Style.BrassButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]()
											{
												if (Owner) Owner->OnConfirmDefaultsClicked();
												return FReply::Handled();
											})
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("RESTORE DEFAULTS")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.BrassBright)
											]
										]
									]
								]

								// Footer divider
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

								// Footer bar
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(12.0f, 7.0f, 12.0f, 8.0f))
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.FillWidth(1.0f)
									.VAlign(VAlign_Center)
									[
										SAssignNew(FooterHintText, STextBlock)
										.Text(FText::FromString(TEXT("\u2191\u2193 select  \u00B7  \u2190\u2192 adjust  \u00B7  Enter activate  \u00B7  Tab page  \u00B7  Esc return")))
										.Font(Style.FontMicro)
										.ColorAndOpacity(P.IvoryMuted)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(FMargin(8.0f, 0.0f, 6.0f, 0.0f))
									[
										SNew(SButton)
										.ButtonStyle(&Style.SubtleButtonStyle)
										.IsFocusable(false)
										.OnClicked_Lambda([this]()
										{
											if (Owner) Owner->OnRequestDefaultsClicked();
											return FReply::Handled();
										})
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("DEFAULTS")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.IvorySoft)
										]
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SNew(SButton)
										.ButtonStyle(&Style.TealButtonStyle)
										.IsFocusable(false)
										.OnClicked_Lambda([this]()
										{
											if (Owner) Owner->OnReturnClicked();
											return FReply::Handled();
										})
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("RETURN")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.Ivory)
										]
									]
								]
							]
						]
					]
				]

				// ================================================================ Layer 2: 15-Second Display Revert Modal
				+ SOverlay::Slot()
				[
					SAssignNew(DisplayConfirmOverlay, SOverlay)
					.Visibility(EVisibility::Collapsed)

					+ SOverlay::Slot()
					[
						SNew(SCalyxDesktopBackdropCatcher)
						[
							SNew(SBorder)
							.BorderImage(&Style.ModalVeilBrush)
							.Padding(0.0f)
						]
					]

					+ SOverlay::Slot()
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Center)
					.Padding(FMargin(16.0f))
					[
						SNew(SBox)
						.WidthOverride(CalyxDesktopUI::ModalWidth)
						[
							SNew(SBorder)
							.BorderImage(&Style.ModalBrush)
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
										.BorderImage(&Style.BrassRuleBrush)
										.Padding(0.0f)
									]
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(16.0f, 12.0f, 16.0f, 14.0f))
								[
									SNew(SVerticalBox)
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("KEEP DISPLAY CHANGES?")))
										.Font(Style.FontTitle)
										.ColorAndOpacity(P.Ivory)
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))
									[
										SAssignNew(DisplayConfirmSummaryText, STextBlock)
										.Font(Style.FontBodyBold)
										.ColorAndOpacity(P.TealBright)
										.AutoWrapText(true)
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 4.0f, 0.0f, 8.0f))
									[
										SAssignNew(DisplayConfirmCountdownText, STextBlock)
										.Font(Style.FontSmall)
										.ColorAndOpacity(P.BrassBright)
										.AutoWrapText(true)
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 12.0f))
									[
										SNew(SBox)
										.HeightOverride(5.0f)
										[
											SNew(SBorder)
											.BorderImage(&Style.BarTrackBrush)
											.Padding(0.0f)
											.HAlign(HAlign_Left)
											[
												SAssignNew(DisplayConfirmBarFillBox, SBox)
												.WidthOverride(404.0f)
												[
													SNew(SBorder)
													.BorderImage(&Style.BarFillBrassBrush)
													.Padding(0.0f)
												]
											]
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
										[
											SNew(SButton)
											.ButtonStyle(&Style.TealButtonStyle)
											.IsFocusable(false)
											.HAlign(HAlign_Center)
											.OnClicked_Lambda([this]()
											{
												if (Owner) Owner->OnConfirmDisplayClicked();
												return FReply::Handled();
											})
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("KEEP CHANGES  [ENTER]")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.Ivory)
											]
										]
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f))
										[
											SNew(SButton)
											.ButtonStyle(&Style.EmberButtonStyle)
											.IsFocusable(false)
											.HAlign(HAlign_Center)
											.OnClicked_Lambda([this]()
											{
												if (Owner) Owner->OnRevertDisplayClicked();
												return FReply::Handled();
											})
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("REVERT NOW  [ESC]")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.EmberBright)
											]
										]
									]
								]
							]
						]
					]
				]

				// ================================================================ Layer 3: Click-to-Resume Overlay
				+ SOverlay::Slot()
				[
					SAssignNew(ResumeOverlay, SOverlay)
					.Visibility(EVisibility::Collapsed)

					+ SOverlay::Slot()
					[
						SNew(SCalyxDesktopResumeCatcher)
						.OwnerSlot(&Owner)
						[
							SNew(SBorder)
							.BorderImage(&Style.ModalVeilBrush)
							.Padding(0.0f)
							.HAlign(HAlign_Center)
							.VAlign(VAlign_Center)
							[
								SNew(SBox)
								.WidthOverride(CalyxDesktopUI::ResumeCardWidth)
								[
									SNew(SBorder)
									.BorderImage(&Style.ResumeCardBrush)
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
										.Padding(FMargin(18.0f, 14.0f, 18.0f, 16.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot()
											.AutoHeight()
											.HAlign(HAlign_Center)
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("WINDOW RETURNED  \u00B7  AUDIO PAUSED")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.Brass)
											]
											+ SVerticalBox::Slot()
											.AutoHeight()
											.HAlign(HAlign_Center)
											.Padding(FMargin(0.0f, 6.0f, 0.0f, 6.0f))
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("CLICK TO RESUME")))
												.Font(Style.FontHero)
												.ColorAndOpacity(P.Ivory)
											]
											+ SVerticalBox::Slot()
											.AutoHeight()
											.Padding(FMargin(0.0f, 0.0f, 0.0f, 12.0f))
											[
												SAssignNew(ResumeBodyText, STextBlock)
												.Font(Style.FontSmall)
												.ColorAndOpacity(P.IvorySoft)
												.Justification(ETextJustify::Center)
												.AutoWrapText(true)
											]
											+ SVerticalBox::Slot()
											.AutoHeight()
											.HAlign(HAlign_Center)
											[
												SNew(SHorizontalBox)
												+ SHorizontalBox::Slot()
												.AutoWidth()
												.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
												[
													SNew(SButton)
													.ButtonStyle(&Style.TealButtonStyle)
													.ClickMethod(EButtonClickMethod::MouseDown)
													.IsFocusable(false)
													.OnClicked_Lambda([this]()
													{
														if (Owner) Owner->OnResumeLeftClicked();
														return FReply::Handled();
													})
													[
														SNew(STextBlock)
														.Text(FText::FromString(TEXT("CLICK TO RESUME")))
														.Font(Style.FontLabel)
														.ColorAndOpacity(P.Ivory)
													]
												]
												+ SHorizontalBox::Slot()
												.AutoWidth()
												[
													SAssignNew(ResumeOpenMenuBtn, SButton)
													.ButtonStyle(&Style.SubtleButtonStyle)
													.ClickMethod(EButtonClickMethod::MouseDown)
													.IsFocusable(false)
													.OnClicked_Lambda([this]()
													{
														if (Owner) Owner->OnResumeOpenMenuClicked();
														return FReply::Handled();
													})
													[
														SNew(STextBlock)
														.Text(FText::FromString(TEXT("OPEN MENU")))
														.Font(Style.FontLabel)
														.ColorAndOpacity(P.IvorySoft)
													]
												]
											]
										]
									]
								]
							]
						]
					]
				]
			]
		];
	}

	void UpdateAll(const FCalyxDesktop::FImpl& State)
	{
		const bool bShowResume = State.bWindowActive && State.bAwaitingClickToResume;
		const bool bAnyVisible = State.bMenuOpen || State.bDisplayConfirmPending || bShowResume;

		if (!bAnyVisible)
		{
			if (GetVisibility() != EVisibility::Collapsed)
			{
				SetVisibility(EVisibility::Collapsed);
			}
			LastSyncKey.bValid = false;
			return;
		}

		if (GetVisibility() != EVisibility::SelfHitTestInvisible)
		{
			SetVisibility(EVisibility::SelfHitTestInvisible);
		}

		// Smoothly update countdown bar width while 15s display confirm is active.
		if (State.bDisplayConfirmPending && DisplayConfirmBarFillBox.IsValid())
		{
			const float Alpha = FMath::Clamp(State.DisplayConfirmRemaining / CalyxDesktopUI::DisplayConfirmSeconds, 0.0f, 1.0f);
			DisplayConfirmBarFillBox->SetWidthOverride(404.0f * Alpha);
		}

		CalyxDesktopUI::FDesktopSyncKey Key;
		Key.bValid = true;
		Key.bMenuOpen = State.bMenuOpen;
		Key.bResumeOverlayVisible = bShowResume;
		Key.bDisplayConfirmPending = State.bDisplayConfirmPending;
		Key.bExitConfirmOpen = State.bExitConfirmOpen;
		Key.bDefaultsConfirmOpen = State.bDefaultsConfirmOpen;
		Key.bCapturingKey = State.bCapturingKey;
		Key.bOtherPanelBehind = State.bLastOtherPanel;
		Key.bSimulatedScreen = FCalScreen::Simulated();
		Key.ActiveTab = State.ActiveTab;
		Key.FocusedRow = State.ActiveFocusedRow();
		Key.ConfirmButtonFocus = State.ConfirmButtonFocus;
		Key.CaptureAction = State.CaptureAction;
		Key.FeedbackText = State.FeedbackText;
		Key.FeedbackTone = State.FeedbackTone;

		const FCalPreferences& Prefs = State.Owner.Prefs;
		Key.SensitivityPct = FMath::RoundToInt(Prefs.Sensitivity * 100.0f);
		Key.bInvertY = Prefs.bInvertY;
		Key.bReduceShake = Prefs.bReduceShake;
		Key.bNumbers = Prefs.bNumbers;
		Key.bNameplates = Prefs.bNameplates;
		Key.bCompass = Prefs.bCompass;
		Key.bLog = Prefs.bLog;
		Key.ScalePct = FMath::RoundToInt(Prefs.Scale * 100.0f);
		Key.MasterPct = FMath::RoundToInt(Prefs.Master * 100.0f);
		Key.EffectsPct = FMath::RoundToInt(Prefs.Effects * 100.0f);
		Key.AmbiencePct = FMath::RoundToInt(Prefs.Ambience * 100.0f);
		for (int32 i = 0; i < CalyxDesktopUI::KeybindActionCount; ++i)
		{
			Key.Keys[i] = Prefs.Keys[i];
		}

		Key.CurMode = State.CurrentScreen.Mode;
		Key.CurQuality = State.CurrentScreen.Quality;
		Key.CurRes = State.CurrentScreen.Resolution;
		Key.DraftMode = State.DraftScreen.Mode;
		Key.DraftQuality = State.DraftScreen.Quality;
		Key.DraftRes = State.DraftScreen.Resolution;
		Key.PendingMode = State.PendingScreen.Mode;
		Key.PendingQuality = State.PendingScreen.Quality;
		Key.PendingRes = State.PendingScreen.Resolution;
		Key.ResolutionIndex = State.FindResolutionIndex(State.DraftScreen.Resolution);
		Key.ResolutionCount = State.ResolutionChoices.Num();
		Key.DisplayConfirmWholeSeconds = State.bDisplayConfirmPending
			? FMath::Max(1, FMath::CeilToInt(State.DisplayConfirmRemaining))
			: 0;
		Key.CardMaxHeightPx = FMath::RoundToInt(State.CachedCardMaxHeight);

		if (LastSyncKey == Key)
		{
			return;
		}
		LastSyncKey = Key;

		const CalyxDesktopUI::FPalette& P = Style.Colors;

		// Layer visibility
		MenuRootOverlay->SetVisibility(Key.bMenuOpen ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
		DisplayConfirmOverlay->SetVisibility(Key.bDisplayConfirmPending ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
		ResumeOverlay->SetVisibility(Key.bResumeOverlayVisible ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);

		// Resume overlay text
		if (Key.bResumeOverlayVisible)
		{
			const bool bPanelOpen = Key.bMenuOpen || Key.bOtherPanelBehind;
			ResumeBodyText->SetText(FText::FromString(bPanelOpen
				? TEXT("Held actions were cleared while unfocused. Left-click anywhere to resume audio without closing your open panel.")
				: TEXT("Held actions were cleared while unfocused. The world is still live. Left-click anywhere to resume audio and control.")));
			ResumeOpenMenuBtn->SetVisibility(Key.bMenuOpen ? EVisibility::Collapsed : EVisibility::Visible);
		}

		// 15s Display confirmation modal
		if (Key.bDisplayConfirmPending)
		{
			FString Summary = CalyxDesktopUI::FormatScreenSummary(State.PendingScreen);
			if (Key.bSimulatedScreen)
			{
				Summary += TEXT("  (Simulated offscreen)");
			}
			DisplayConfirmSummaryText->SetText(FText::FromString(Summary));
			DisplayConfirmCountdownText->SetText(FText::FromString(FString::Printf(
				TEXT("Reverting to previous display settings in %d second%s..."),
				Key.DisplayConfirmWholeSeconds,
				Key.DisplayConfirmWholeSeconds == 1 ? TEXT("") : TEXT("s"))));
		}

		if (!Key.bMenuOpen)
		{
			return;
		}

		CardSizeBox->SetMaxDesiredHeight(State.CachedCardMaxHeight);

		// Header status pill
		WorldStatusBadgeBorder->SetBorderImage(Key.bSimulatedScreen ? &Style.BadgeSimBrush : &Style.BadgeLiveBrush);
		WorldStatusBadgeText->SetText(FText::FromString(Key.bSimulatedScreen ? TEXT("SIMULATED DISPLAY") : TEXT("WORLD LIVE")));
		WorldStatusBadgeText->SetColorAndOpacity(Key.bSimulatedScreen ? P.BrassBright : P.TealBright);

		// Tabs
		for (int32 i = 0; i < TabButtons.Num(); ++i)
		{
			const bool bActive = (i == int32(Key.ActiveTab));
			TabButtons[i]->SetButtonStyle(bActive ? &Style.TabActiveButtonStyle : &Style.TabIdleButtonStyle);
			TabTexts[i]->SetColorAndOpacity(bActive ? P.TealBright : P.IvorySoft);
		}

		// Active tab panel visibility
		GamePanel->SetVisibility(Key.ActiveTab == CalyxDesktopUI::EDesktopTab::Game ? EVisibility::Visible : EVisibility::Collapsed);
		GameplayPanel->SetVisibility(Key.ActiveTab == CalyxDesktopUI::EDesktopTab::Gameplay ? EVisibility::Visible : EVisibility::Collapsed);
		DisplayPanel->SetVisibility(Key.ActiveTab == CalyxDesktopUI::EDesktopTab::Display ? EVisibility::Visible : EVisibility::Collapsed);
		AudioPanel->SetVisibility(Key.ActiveTab == CalyxDesktopUI::EDesktopTab::Audio ? EVisibility::Visible : EVisibility::Collapsed);
		KeybindsPanel->SetVisibility(Key.ActiveTab == CalyxDesktopUI::EDesktopTab::Keybinds ? EVisibility::Visible : EVisibility::Collapsed);

		// Feedback strip
		const bool bShowFeedback = (Key.FeedbackTone != CalyxDesktopUI::EFeedbackTone::None && !Key.FeedbackText.IsEmpty());
		FeedbackBorder->SetVisibility(bShowFeedback ? EVisibility::Visible : EVisibility::Collapsed);
		if (bShowFeedback)
		{
			switch (Key.FeedbackTone)
			{
			case CalyxDesktopUI::EFeedbackTone::Error:
				FeedbackBorder->SetBorderImage(&Style.NoticeErrorBrush);
				FeedbackGlyphText->SetColorAndOpacity(P.EmberBright);
				FeedbackBodyText->SetColorAndOpacity(P.EmberBright);
				break;
			case CalyxDesktopUI::EFeedbackTone::Warn:
				FeedbackBorder->SetBorderImage(&Style.NoticeWarnBrush);
				FeedbackGlyphText->SetColorAndOpacity(P.BrassBright);
				FeedbackBodyText->SetColorAndOpacity(P.BrassBright);
				break;
			default:
				FeedbackBorder->SetBorderImage(&Style.NoticeInfoBrush);
				FeedbackGlyphText->SetColorAndOpacity(P.TealBright);
				FeedbackBodyText->SetColorAndOpacity(P.Ivory);
				break;
			}
			FeedbackBodyText->SetText(FText::FromString(Key.FeedbackText));
		}

		// Capture / Exit / Defaults banners
		CaptureBannerBorder->SetVisibility(Key.bCapturingKey ? EVisibility::Visible : EVisibility::Collapsed);
		if (Key.bCapturingKey)
		{
			CaptureBannerText->SetText(FText::FromString(FString::Printf(
				TEXT("Press any key or mouse button to bind \"%s\"..."),
				CalyxDesktopUI::SafeText(FCalPreferences::Label(Key.CaptureAction)))));
		}

		ExitConfirmBorder->SetVisibility(Key.bExitConfirmOpen ? EVisibility::Visible : EVisibility::Collapsed);
		if (Key.bExitConfirmOpen)
		{
			ExitCancelBtn->SetButtonStyle(Key.ConfirmButtonFocus == 0 ? &Style.TealButtonStyle : &Style.SubtleButtonStyle);
			ExitConfirmBtn->SetButtonStyle(Key.ConfirmButtonFocus == 1 ? &Style.EmberButtonStyle : &Style.SubtleButtonStyle);
		}

		DefaultsConfirmBorder->SetVisibility(Key.bDefaultsConfirmOpen ? EVisibility::Visible : EVisibility::Collapsed);
		if (Key.bDefaultsConfirmOpen)
		{
			DefaultsCancelBtn->SetButtonStyle(Key.ConfirmButtonFocus == 0 ? &Style.TealButtonStyle : &Style.SubtleButtonStyle);
			DefaultsConfirmBtn->SetButtonStyle(Key.ConfirmButtonFocus == 1 ? &Style.BrassButtonStyle : &Style.SubtleButtonStyle);
		}

		// Sync active tab content
		const bool bWindowed = (State.CurrentScreen.Mode == 0);
		if (Key.ActiveTab == CalyxDesktopUI::EDesktopTab::Game)
		{
			GameRowTitles[1]->SetText(FText::FromString(bWindowed ? TEXT("ENTER FULLSCREEN") : TEXT("EXIT FULLSCREEN")));
			GameRowMetaTexts[1]->SetText(FText::FromString(FString::Printf(
				TEXT("%s  \u00B7  Alt+Enter"),
				CalyxDesktopUI::ScreenModeName(State.CurrentScreen.Mode))));
			GameRowMetaTexts[3]->SetText(FText::FromString(CalyxDesktopUI::FormatScreenSummary(State.CurrentScreen)));
			GameRowMetaTexts[4]->SetText(FText::FromString(FString::Printf(
				TEXT("Master %s  \u00B7  FX %s  \u00B7  Amb %s"),
				*CalyxDesktopUI::FormatPercent(Prefs.Master, true),
				*CalyxDesktopUI::FormatPercent(Prefs.Effects, true),
				*CalyxDesktopUI::FormatPercent(Prefs.Ambience, true))));
			for (int32 i = 0; i < GameRowBorders.Num(); ++i)
			{
				GameRowBorders[i]->SetBorderImage(i == Key.FocusedRow ? static_cast<const FSlateBrush*>(&Style.RowFocusBrush) : &Style.NoBrush);
			}
			FooterHintText->SetText(FText::FromString(TEXT("\u2191\u2193 select  \u00B7  Enter activate  \u00B7  Tab page  \u00B7  Alt+Enter fullscreen  \u00B7  Esc return")));
		}
		else if (Key.ActiveTab == CalyxDesktopUI::EDesktopTab::Gameplay)
		{
			bSuppressSliderEvents = true;
			SensitivitySlider->SetValue(FMath::Clamp(Prefs.Sensitivity, CalyxDesktopUI::SensitivityMin, CalyxDesktopUI::SensitivityMax));
			UiScaleSlider->SetValue(FMath::Clamp(Prefs.Scale, CalyxDesktopUI::UiScaleMin, CalyxDesktopUI::UiScaleMax));
			bSuppressSliderEvents = false;

			SensitivityValueText->SetText(FText::FromString(CalyxDesktopUI::FormatSensitivity(Prefs.Sensitivity)));
			UiScaleValueText->SetText(FText::FromString(CalyxDesktopUI::FormatPercent(Prefs.Scale)));

			auto SyncToggle = [&](TSharedPtr<SButton>& Btn, TSharedPtr<STextBlock>& Txt, bool bOn)
			{
				Btn->SetButtonStyle(bOn ? &Style.TealButtonStyle : &Style.SubtleButtonStyle);
				Txt->SetText(FText::FromString(bOn ? TEXT("ON") : TEXT("OFF")));
				Txt->SetColorAndOpacity(bOn ? P.TealBright : P.IvoryMuted);
			};

			SyncToggle(InvertYBtn, InvertYText, Prefs.bInvertY);
			SyncToggle(ReduceShakeBtn, ReduceShakeText, Prefs.bReduceShake);
			SyncToggle(NumbersBtn, NumbersText, Prefs.bNumbers);
			SyncToggle(NameplatesBtn, NameplatesText, Prefs.bNameplates);
			SyncToggle(CompassBtn, CompassText, Prefs.bCompass);
			SyncToggle(CombatLogBtn, CombatLogText, Prefs.bLog);

			NameplatesSubText->SetText(FText::FromString(FString::Printf(
				TEXT("Show teammate and enemy names (synced with [%s] toggle key)"),
				*Prefs.KeyLabel(ECalBind::Names))));

			for (int32 i = 0; i < GameplayRowBorders.Num(); ++i)
			{
				GameplayRowBorders[i]->SetBorderImage(i == Key.FocusedRow ? &Style.RowFocusBrush : &Style.CardBrush);
			}
			FooterHintText->SetText(FText::FromString(TEXT("\u2191\u2193 setting  \u00B7  \u2190\u2192 or Enter change  \u00B7  Changes save automatically  \u00B7  Esc return")));
		}
		else if (Key.ActiveTab == CalyxDesktopUI::EDesktopTab::Display)
		{
			const bool bHasDraftDiff = !CalyxDesktopUI::ScreensEqual(State.CurrentScreen, State.DraftScreen);
			DisplayStatusBorder->SetBorderImage(bHasDraftDiff ? &Style.NoticeWarnBrush : &Style.WellBrush);
			DisplayActiveSummaryText->SetText(FText::FromString(FString::Printf(
				TEXT("ACTIVE:  %s"), *CalyxDesktopUI::FormatScreenSummary(State.CurrentScreen))));
			DisplayActiveSummaryText->SetColorAndOpacity(bHasDraftDiff ? P.BrassBright : P.TealBright);

			FString Note;
			if (bHasDraftDiff)
			{
				Note = FString::Printf(TEXT("Pending draft: %s  \u2014  click Apply Changes (reverts automatically after 15s unless confirmed)."),
					*CalyxDesktopUI::FormatScreenSummary(State.DraftScreen));
			}
			else if (Key.bSimulatedScreen)
			{
				Note = TEXT("Offscreen check active \u2014 display changes are simulated safely without altering Windows settings.");
			}
			else
			{
				Note = TEXT("Changes apply temporarily with a 15-second confirmation timer so you are never locked out.");
			}
			DisplayDraftNoteText->SetText(FText::FromString(Note));

			for (int32 m = 0; m < DisplayModeButtons.Num(); ++m)
			{
				DisplayModeButtons[m]->SetButtonStyle(m == State.DraftScreen.Mode ? &Style.TealButtonStyle : &Style.SubtleButtonStyle);
			}

			ResolutionValueText->SetText(FText::FromString(CalyxDesktopUI::FormatResolution(State.DraftScreen.Resolution)));
			const int32 ChoiceCount = FMath::Max(1, Key.ResolutionCount);
			const int32 ChoiceIdx = FMath::Clamp(Key.ResolutionIndex, 0, ChoiceCount - 1) + 1;
			ResolutionSubText->SetText(FText::FromString(FString::Printf(
				TEXT("Preset %d of %d%s"),
				ChoiceIdx,
				ChoiceCount,
				State.DraftScreen.Mode == 1 ? TEXT("  \u00B7  Borderless fills active desktop") : TEXT(""))));

			for (int32 q = 0; q < DisplayQualityButtons.Num(); ++q)
			{
				DisplayQualityButtons[q]->SetButtonStyle(q == State.DraftScreen.Quality ? &Style.TealButtonStyle : &Style.SubtleButtonStyle);
			}

			DisplayApplyBtn->SetEnabled(bHasDraftDiff);
			DisplayApplyBtn->SetButtonStyle(bHasDraftDiff ? &Style.TealButtonStyle : &Style.SubtleButtonStyle);
			DisplayApplyText->SetText(FText::FromString(bHasDraftDiff ? TEXT("APPLY CHANGES (15s)") : TEXT("APPLIED")));
			DisplayApplyText->SetColorAndOpacity(bHasDraftDiff ? P.Ivory : P.IvoryMuted);

			DisplayFullscreenRowTitle->SetText(FText::FromString(bWindowed ? TEXT("Enter Fullscreen") : TEXT("Exit Fullscreen")));
			DisplayFullscreenBtnText->SetText(FText::FromString(bWindowed ? TEXT("ENTER FULLSCREEN") : TEXT("EXIT FULLSCREEN")));

			for (int32 i = 0; i < DisplayRowBorders.Num(); ++i)
			{
				DisplayRowBorders[i]->SetBorderImage(i == Key.FocusedRow ? &Style.RowFocusBrush : &Style.CardBrush);
			}
			FooterHintText->SetText(FText::FromString(TEXT("\u2191\u2193 option  \u00B7  \u2190\u2192 cycle  \u00B7  Enter apply / toggle  \u00B7  Alt+Enter fullscreen")));
		}
		else if (Key.ActiveTab == CalyxDesktopUI::EDesktopTab::Audio)
		{
			bSuppressSliderEvents = true;
			MasterSlider->SetValue(FMath::Clamp(Prefs.Master, CalyxDesktopUI::VolumeMin, CalyxDesktopUI::VolumeMax));
			EffectsSlider->SetValue(FMath::Clamp(Prefs.Effects, CalyxDesktopUI::VolumeMin, CalyxDesktopUI::VolumeMax));
			AmbienceSlider->SetValue(FMath::Clamp(Prefs.Ambience, CalyxDesktopUI::VolumeMin, CalyxDesktopUI::VolumeMax));
			bSuppressSliderEvents = false;

			MasterValueText->SetText(FText::FromString(CalyxDesktopUI::FormatPercent(Prefs.Master, true)));
			EffectsValueText->SetText(FText::FromString(CalyxDesktopUI::FormatPercent(Prefs.Effects, true)));
			AmbienceValueText->SetText(FText::FromString(CalyxDesktopUI::FormatPercent(Prefs.Ambience, true)));

			for (int32 i = 0; i < AudioRowBorders.Num(); ++i)
			{
				AudioRowBorders[i]->SetBorderImage(i == Key.FocusedRow ? &Style.RowFocusBrush : &Style.CardBrush);
			}
			FooterHintText->SetText(FText::FromString(TEXT("\u2191\u2193 channel  \u00B7  \u2190\u2192 adjust 5%  \u00B7  Changes save automatically  \u00B7  Esc return")));
		}
		else if (Key.ActiveTab == CalyxDesktopUI::EDesktopTab::Keybinds)
		{
			for (int32 i = 0; i < CalyxDesktopUI::KeybindActionCount; ++i)
			{
				const ECalBind Action = static_cast<ECalBind>(i);
				const bool bIsCapturingThis = Key.bCapturingKey && Key.CaptureAction == Action;
				const bool bIsFocused = (i == Key.FocusedRow);

				KeybindRowBorders[i]->SetBorderImage(bIsCapturingThis
					? &Style.RowCaptureBrush
					: (bIsFocused ? &Style.RowFocusBrush : &Style.CardBrush));
				KeybindButtons[i]->SetButtonStyle(bIsCapturingThis ? &Style.KeyBadgeCaptureStyle : &Style.KeyBadgeStyle);
				KeybindKeyTexts[i]->SetText(FText::FromString(bIsCapturingThis
					? TEXT("PRESS KEY...")
					: Prefs.KeyLabel(Action)));
				KeybindKeyTexts[i]->SetColorAndOpacity(bIsCapturingThis ? P.BrassBright : P.Ivory);
			}
			if (KeybindRowBorders.IsValidIndex(CalyxDesktopUI::KeybindActionCount))
			{
				const bool bResetFocused = (Key.FocusedRow == CalyxDesktopUI::KeybindActionCount);
				KeybindRowBorders[CalyxDesktopUI::KeybindActionCount]->SetBorderImage(bResetFocused ? &Style.RowFocusBrush : &Style.CardBrush);
			}
			FooterHintText->SetText(FText::FromString(Key.bCapturingKey
				? TEXT("Press any key or mouse button to assign  \u00B7  Esc cancels capture")
				: TEXT("\u2191\u2193 action  \u00B7  Enter or click to rebind  \u00B7  Conflicts swap automatically  \u00B7  Esc return")));
		}
	}

private:
	// Style MUST be declared before child widget references so ChildSlot.DetachWidget() runs while brushes are valid.
	CalyxDesktopUI::FDesktopStyle Style;
	FCalyxDesktop::FImpl* Owner = nullptr;
	CalyxDesktopUI::FDesktopSyncKey LastSyncKey;
	float CurrentScale = 1.0f;
	bool bSuppressSliderEvents = false;

	// Layers
	TSharedPtr<SOverlay> MenuRootOverlay;
	TSharedPtr<SOverlay> DisplayConfirmOverlay;
	TSharedPtr<SOverlay> ResumeOverlay;

	// Main card shell
	TSharedPtr<SBox> CardSizeBox;
	TSharedPtr<SBorder> WorldStatusBadgeBorder;
	TSharedPtr<STextBlock> WorldStatusBadgeText;
	TArray<TSharedPtr<SButton>> TabButtons;
	TArray<TSharedPtr<STextBlock>> TabTexts;
	TSharedPtr<SBorder> FeedbackBorder;
	TSharedPtr<STextBlock> FeedbackGlyphText;
	TSharedPtr<STextBlock> FeedbackBodyText;
	TSharedPtr<SScrollBox> BodyScrollBox;
	TSharedPtr<SBorder> CaptureBannerBorder;
	TSharedPtr<STextBlock> CaptureBannerText;
	TSharedPtr<SBorder> ExitConfirmBorder;
	TSharedPtr<SButton> ExitCancelBtn;
	TSharedPtr<SButton> ExitConfirmBtn;
	TSharedPtr<SBorder> DefaultsConfirmBorder;
	TSharedPtr<SButton> DefaultsCancelBtn;
	TSharedPtr<SButton> DefaultsConfirmBtn;
	TSharedPtr<STextBlock> FooterHintText;

	// Tab panels
	TSharedPtr<SVerticalBox> GamePanel;
	TSharedPtr<SVerticalBox> GameplayPanel;
	TSharedPtr<SVerticalBox> DisplayPanel;
	TSharedPtr<SVerticalBox> AudioPanel;
	TSharedPtr<SVerticalBox> KeybindsPanel;

	// Game rows
	TArray<TSharedPtr<SBorder>> GameRowBorders;
	TArray<TSharedPtr<SButton>> GameRowButtons;
	TArray<TSharedPtr<STextBlock>> GameRowTitles;
	TArray<TSharedPtr<STextBlock>> GameRowMetaTexts;

	// Gameplay rows
	TArray<TSharedPtr<SBorder>> GameplayRowBorders;
	TSharedPtr<SSlider> SensitivitySlider;
	TSharedPtr<STextBlock> SensitivityValueText;
	TSharedPtr<SButton> InvertYBtn;
	TSharedPtr<STextBlock> InvertYText;
	TSharedPtr<SButton> ReduceShakeBtn;
	TSharedPtr<STextBlock> ReduceShakeText;
	TSharedPtr<SButton> NumbersBtn;
	TSharedPtr<STextBlock> NumbersText;
	TSharedPtr<STextBlock> NameplatesSubText;
	TSharedPtr<SButton> NameplatesBtn;
	TSharedPtr<STextBlock> NameplatesText;
	TSharedPtr<SButton> CompassBtn;
	TSharedPtr<STextBlock> CompassText;
	TSharedPtr<SButton> CombatLogBtn;
	TSharedPtr<STextBlock> CombatLogText;
	TSharedPtr<SSlider> UiScaleSlider;
	TSharedPtr<STextBlock> UiScaleValueText;

	// Display rows
	TArray<TSharedPtr<SBorder>> DisplayRowBorders;
	TSharedPtr<SBorder> DisplayStatusBorder;
	TSharedPtr<STextBlock> DisplayActiveSummaryText;
	TSharedPtr<STextBlock> DisplayDraftNoteText;
	TArray<TSharedPtr<SButton>> DisplayModeButtons;
	TSharedPtr<STextBlock> ResolutionSubText;
	TSharedPtr<STextBlock> ResolutionValueText;
	TArray<TSharedPtr<SButton>> DisplayQualityButtons;
	TSharedPtr<SButton> DisplayApplyBtn;
	TSharedPtr<STextBlock> DisplayApplyText;
	TSharedPtr<STextBlock> DisplayFullscreenRowTitle;
	TSharedPtr<SButton> DisplayFullscreenBtn;
	TSharedPtr<STextBlock> DisplayFullscreenBtnText;

	// Audio rows
	TArray<TSharedPtr<SBorder>> AudioRowBorders;
	TSharedPtr<SSlider> MasterSlider;
	TSharedPtr<STextBlock> MasterValueText;
	TSharedPtr<SSlider> EffectsSlider;
	TSharedPtr<STextBlock> EffectsValueText;
	TSharedPtr<SSlider> AmbienceSlider;
	TSharedPtr<STextBlock> AmbienceValueText;

	// Keybinds rows
	TArray<TSharedPtr<SBorder>> KeybindRowBorders;
	TArray<TSharedPtr<SButton>> KeybindButtons;
	TArray<TSharedPtr<STextBlock>> KeybindKeyTexts;

	// Display confirm modal
	TSharedPtr<STextBlock> DisplayConfirmSummaryText;
	TSharedPtr<STextBlock> DisplayConfirmCountdownText;
	TSharedPtr<SBox> DisplayConfirmBarFillBox;

	// Click-to-resume overlay
	TSharedPtr<STextBlock> ResumeBodyText;
	TSharedPtr<SButton> ResumeOpenMenuBtn;
};

// ------------------------------------------------------------------ FImpl Methods

bool FCalyxDesktop::FImpl::ShouldEnableForController(const ACalyxController& PC) const
{
	if (!PC.IsLocalController()) return false;
	const UWorld* World = PC.GetWorld();
	if (!World || !World->IsGameWorld()) return false;
	if (IsRunningDedicatedServer()
		|| IsRunningCommandlet()
		|| GIsAutomationTesting
		|| World->GetNetMode() == NM_DedicatedServer
		|| !FApp::CanEverRender()
		|| !FSlateApplication::IsInitialized())
	{
		return false;
	}
	const TCHAR* CmdLine = FCommandLine::Get();
	if (FParse::Param(CmdLine, TEXT("nullrhi"))
		|| FParse::Param(CmdLine, TEXT("HuntTest"))
		|| FParse::Param(CmdLine, TEXT("CalyxPilot"))
		|| IsHuntGuestWorld(World))
	{
		return false;
	}
	return World->GetGameViewport() != nullptr && PC.GetLocalPlayer() != nullptr;
}

bool FCalyxDesktop::FImpl::TryAttachOverlay(ACalyxController& PC)
{
	if (OverlayWidget.IsValid()) return true;
	UWorld* World = PC.GetWorld();
	UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	if (!Viewport || !Viewport->GetGameViewportWidget().IsValid()) return false;

	UpdateViewportScale(PC);
	OverlayWidget = SNew(SCalyxDesktopOverlay).Owner(this);
	OverlayWidget->SetScale(CachedScale);
	Viewport->AddViewportWidgetContent(OverlayWidget.ToSharedRef(), CalyxDesktopUI::OverlayZOrder);
	AttachedViewport = Viewport;
	return true;
}

bool FCalyxDesktop::FImpl::IsExternalSlateFocusBlocking() const
{
	if (!FSlateApplication::IsInitialized()) return false;
	FSlateApplication& SlateApp = FSlateApplication::Get();
	if (SlateApp.GetActiveModalWindow().IsValid()) return true;
	const TSharedPtr<SWidget> Focused = SlateApp.GetKeyboardFocusedWidget();
	if (!Focused.IsValid()) return false;
	if (OverlayWidget.IsValid() && (Focused == OverlayWidget || SlateApp.HasFocusedDescendants(OverlayWidget.ToSharedRef()))) return false;
	if (const UGameViewportClient* Viewport = AttachedViewport.Get())
	{
		const TSharedPtr<SViewport> ViewportWidget = Viewport->GetGameViewportWidget();
		if (ViewportWidget.IsValid() && Focused == ViewportWidget) return false;
	}
	const FName Type = Focused->GetType();
	return Type != FName(TEXT("SViewport")) && Type != FName(TEXT("SWindow"));
}

int32 FCalyxDesktop::FImpl::ResolveSlateUserIndex(const ACalyxController& PC) const
{
	if (!FSlateApplication::IsInitialized()) return 0;
	if (const ULocalPlayer* LP = PC.GetLocalPlayer())
	{
		return FSlateApplication::Get().GetUserIndexForController(LP->GetControllerId());
	}
	return 0;
}

void FCalyxDesktop::FImpl::UpdateViewportScale(const ACalyxController& PC)
{
	const UWorld* World = PC.GetWorld();
	const UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	if (!Viewport)
	{
		CachedScale = 1.0f;
		CachedCardMaxHeight = CalyxDesktopUI::CardDefaultMaxHeight;
		return;
	}
	FVector2D Size = FVector2D::ZeroVector;
	Viewport->GetViewportSize(Size);
	if (Size.X <= 1.0 || Size.Y <= 1.0)
	{
		CachedScale = 1.0f;
		CachedCardMaxHeight = CalyxDesktopUI::CardDefaultMaxHeight;
		return;
	}

	const float ScaleH = FMath::Lerp(float(Size.Y) / 1080.0f, 1.0f, 0.28f);
	const float ScaleW = FMath::Lerp(float(Size.X) / 1920.0f, 1.0f, 0.28f);
	const float BaseScale = FMath::Clamp(FMath::Min(ScaleH, ScaleW), 0.66f, 1.45f);
	const float UserScale = FMath::Clamp(Owner.Prefs.Scale, CalyxDesktopUI::UiScaleMin, CalyxDesktopUI::UiScaleMax);
	float FinalScale = BaseScale * UserScale;

	// Ensure the centered menu card fits comfortably inside 960x540, 1280x720, and above without clipping.
	const float MaxFitScaleW = FMath::Max(0.50f, (float(Size.X) - 24.0f) / (CalyxDesktopUI::CardWidth + 24.0f));
	const float MaxFitScaleH = FMath::Max(0.50f, (float(Size.Y) - 24.0f) / 420.0f);
	FinalScale = FMath::Clamp(FMath::Min(FinalScale, FMath::Min(MaxFitScaleW, MaxFitScaleH)), 0.50f, 1.55f);

	const float EngineScale = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(int32(Size.X), int32(Size.Y)));
	CachedScale = FinalScale / FMath::Max(EngineScale, 0.1f);
	const float AvailLogicalHeight = (float(Size.Y) / FinalScale) - 36.0f;
	CachedCardMaxHeight = FMath::Clamp(AvailLogicalHeight, CalyxDesktopUI::CardMinMaxHeight, 620.0f);
}

void FCalyxDesktop::FImpl::ClearHeldActions(ACalyxController& PC) const
{
	if (ACalyxCharacter* C = Cast<ACalyxCharacter>(PC.GetPawn()))
	{
		C->SetSprinting(false);
		C->SetAiming(false);
		C->StopJumping();
		if (C->Combat)
		{
			C->Combat->CancelInput();
		}
	}
}

void FCalyxDesktop::FImpl::AcquireCursor(ACalyxController& PC)
{
	if (!bCursorOwned)
	{
		bCursorWasFreeBeforeOpen = PC.IsCursorFree();
		bCursorOwned = true;
	}
	if (!PC.IsCursorFree())
	{
		PC.SetCursorFree(true);
	}
	else
	{
		ClearHeldActions(PC);
		PC.FlushPressedKeys();
	}
}

void FCalyxDesktop::FImpl::ReleaseCursor(ACalyxController& PC, bool bForceLockGame)
{
	// An unattended mode rollback may finish during Alt+Tab. The resume click owns recapture.
	if (!bCursorOwned || !bWindowActive || bAwaitingClickToResume) return;
	bCursorOwned = false;
	const bool bTargetFree = bForceLockGame ? false : bCursorWasFreeBeforeOpen;
	if (PC.IsCursorFree() != bTargetFree)
	{
		PC.SetCursorFree(bTargetFree);
	}
	else
	{
		PC.FlushPressedKeys();
	}
	if (!bTargetFree)
	{
		ReturnFocusToGameViewport(PC);
	}
}

void FCalyxDesktop::FImpl::ReturnFocusToGameViewport(ACalyxController& PC)
{
	if (!FSlateApplication::IsInitialized()) return;
	FSlateApplication& SlateApp = FSlateApplication::Get();
	const int32 UserIdx = ResolveSlateUserIndex(PC);
	if (UserIdx >= 0) SlateApp.SetUserFocusToGameViewport(uint32(UserIdx), EFocusCause::SetDirectly);
	else SlateApp.SetAllUserFocusToGameViewport(EFocusCause::SetDirectly);
}

void FCalyxDesktop::FImpl::MarkInputConsumedThisFrame()
{
	LastConsumedFrame = GFrameCounter;
}

void FCalyxDesktop::FImpl::SyncShowNames(ACalyxController& PC)
{
	if (!bSyncedShowNames)
	{
		PC.bShowNames = Owner.Prefs.bNameplates;
		bLastObservedShowNames = PC.bShowNames;
		bSyncedShowNames = true;
		return;
	}
	// If the player toggled overhead names with the in-game hotkey, mirror and persist into Prefs.
	if (PC.bShowNames != bLastObservedShowNames)
	{
		bLastObservedShowNames = PC.bShowNames;
		Owner.Prefs.bNameplates = PC.bShowNames;
		SavePrefsWithFeedback(false);
	}
}

void FCalyxDesktop::FImpl::SavePrefsWithFeedback(bool bShowSuccessToast)
{
	bPrefsDirty = false;
	if (!Owner.Prefs.Save())
	{
		SetFeedback(TEXT("Settings updated for this session, but could not be saved to disk."), CalyxDesktopUI::EFeedbackTone::Error);
	}
	else if (bShowSuccessToast)
	{
		SetFeedback(TEXT("Preferences saved."), CalyxDesktopUI::EFeedbackTone::Info);
	}
}

void FCalyxDesktop::FImpl::SetFeedback(const FString& Text, CalyxDesktopUI::EFeedbackTone Tone)
{
	FeedbackText = Text;
	FeedbackTone = Tone;
}

void FCalyxDesktop::FImpl::ClearFeedback()
{
	FeedbackText.Reset();
	FeedbackTone = CalyxDesktopUI::EFeedbackTone::None;
}

void FCalyxDesktop::FImpl::RefreshScreenFromEngine(bool bResetDraft)
{
	CurrentScreen = FCalScreen::Current();
	if (CurrentScreen.Mode == 1 || CurrentScreen.Mode == 2)
	{
		LastFullscreenMode = CurrentScreen.Mode;
	}
	if (bResetDraft)
	{
		DraftScreen = CurrentScreen;
	}
	RefreshScreenChoices();
}

void FCalyxDesktop::FImpl::RefreshScreenChoices()
{
	ResolutionChoices = FCalScreen::Choices();
	if (ResolutionChoices.Num() == 0)
	{
		ResolutionChoices.Add(FIntPoint(960, 540));
		ResolutionChoices.Add(FIntPoint(1280, 720));
		ResolutionChoices.Add(FIntPoint(1600, 900));
		ResolutionChoices.Add(FIntPoint(1920, 1080));
	}
	auto EnsureChoice = [this](const FIntPoint& Res)
	{
		if (Res.X > 0 && Res.Y > 0 && !ResolutionChoices.Contains(Res))
		{
			ResolutionChoices.Add(Res);
		}
	};
	EnsureChoice(CurrentScreen.Resolution);
	EnsureChoice(DraftScreen.Resolution);

	ResolutionChoices.Sort([](const FIntPoint& A, const FIntPoint& B)
	{
		return A.X != B.X ? (A.X < B.X) : (A.Y < B.Y);
	});
}

int32 FCalyxDesktop::FImpl::FindResolutionIndex(const FIntPoint& Res) const
{
	for (int32 i = 0; i < ResolutionChoices.Num(); ++i)
	{
		if (ResolutionChoices[i] == Res)
		{
			return i;
		}
	}
	return 0;
}

bool FCalyxDesktop::FImpl::ApplyScreenCandidate(const FCalScreen& Candidate, bool bOtherPanel)
{
	StopRebindCapture();
	bExitConfirmOpen = false;
	bDefaultsConfirmOpen = false;

	FString Error;
	if (!Candidate.TryApply(Error))
	{
		SetFeedback(
			Error.IsEmpty() ? TEXT("Unable to apply display settings. Windowed play remains active.") : Error,
			CalyxDesktopUI::EFeedbackTone::Error);
		RefreshScreenFromEngine(/*bResetDraft=*/false);
		SyncOverlayIfAttached();
		return false;
	}

	if (Candidate.Mode == 1 || Candidate.Mode == 2)
	{
		LastFullscreenMode = Candidate.Mode;
	}
	PendingScreen = Candidate;
	DraftScreen = Candidate;
	CurrentScreen = FCalScreen::Current();
	RefreshScreenChoices();

	bDisplayConfirmPending = true;
	DisplayConfirmRemaining = CalyxDesktopUI::DisplayConfirmSeconds;
	DisplayConfirmDeadline = FPlatformTime::Seconds() + DisplayConfirmRemaining;
	bDisplayConfirmOwnedCursor = false;
	ClearFeedback();

	if (ACalyxController* PC = OwnerController.Get())
	{
		if (!bMenuOpen && !bOtherPanel)
		{
			AcquireCursor(*PC);
			bDisplayConfirmOwnedCursor = true;
		}
		else
		{
			PC->FlushPressedKeys();
		}
	}

	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
	return true;
}

void FCalyxDesktop::FImpl::ConfirmPendingDisplay()
{
	if (!bDisplayConfirmPending) return;
	PendingScreen.Confirm();
	bDisplayConfirmPending = false;
	DisplayConfirmRemaining = 0.0f;
	RefreshScreenFromEngine(/*bResetDraft=*/true);
	SetFeedback(TEXT("Display settings saved."), CalyxDesktopUI::EFeedbackTone::Info);

	if (ACalyxController* PC = OwnerController.Get())
	{
		if (bDisplayConfirmOwnedCursor && !bMenuOpen && !bLastOtherPanel)
		{
			ReleaseCursor(*PC, /*bForceLockGame=*/false);
		}
		else
		{
			PC->FlushPressedKeys();
		}
	}
	bDisplayConfirmOwnedCursor = false;
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::RevertPendingDisplay(bool bTimedOut)
{
	if (!bDisplayConfirmPending) return;
	PendingScreen.Revert();
	bDisplayConfirmPending = false;
	DisplayConfirmRemaining = 0.0f;
	RefreshScreenFromEngine(/*bResetDraft=*/true);
	SetFeedback(
		bTimedOut ? TEXT("Display settings reverted after 15 seconds.") : TEXT("Display settings reverted."),
		CalyxDesktopUI::EFeedbackTone::Warn);

	if (ACalyxController* PC = OwnerController.Get())
	{
		if (bDisplayConfirmOwnedCursor && !bMenuOpen && !bLastOtherPanel)
		{
			ReleaseCursor(*PC, /*bForceLockGame=*/false);
		}
		else
		{
			PC->FlushPressedKeys();
		}
	}
	bDisplayConfirmOwnedCursor = false;
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::ToggleFullscreen(ACalyxController& PC, bool bOtherPanel, bool bUseDraftBase)
{
	if (bDisplayConfirmPending) return;
	RefreshScreenFromEngine(/*bResetDraft=*/false);
	FCalScreen Candidate = bUseDraftBase ? DraftScreen : CurrentScreen;
	if (CurrentScreen.Mode == 0)
	{
		Candidate.Mode = (LastFullscreenMode == 2) ? 2 : 1;
	}
	else
	{
		LastFullscreenMode = CurrentScreen.Mode;
		Candidate.Mode = 0;
	}
	ApplyScreenCandidate(Candidate, bOtherPanel);
}

void FCalyxDesktop::FImpl::StartRebindCapture(ECalBind Action)
{
	StopRebindCapture();
	bExitConfirmOpen = false;
	bDefaultsConfirmOpen = false;
	bCapturingKey = true;
	CaptureAction = Action;
	ActiveTab = CalyxDesktopUI::EDesktopTab::Keybinds;
	ActiveFocusedRow() = FMath::Clamp(int32(Action), 0, CalyxDesktopUI::KeybindActionCount - 1);
	ClearFeedback();

	CaptureMailbox = MakeShared<FCalyxKeyCaptureMailbox>();
	CaptureMailbox->bActive = true;
	CaptureMailbox->StartFrame = GFrameCounter;

	if (FSlateApplication::IsInitialized())
	{
		CaptureProcessor = MakeShared<FCalyxDesktopKeyCaptureProcessor>(CaptureMailbox.ToSharedRef());
		FSlateApplication::Get().RegisterInputPreProcessor(CaptureProcessor, 0);
	}
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::StopRebindCapture()
{
	if (CaptureMailbox.IsValid())
	{
		CaptureMailbox->bActive = false;
	}
	if (CaptureProcessor.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(CaptureProcessor);
	}
	CaptureProcessor.Reset();
	CaptureMailbox.Reset();
	bCapturingKey = false;
}

void FCalyxDesktop::FImpl::ProcessRebindMailbox(ACalyxController& PC)
{
	if (!bCapturingKey) return;

	if (CaptureMailbox.IsValid())
	{
		if (CaptureMailbox->bCancelled)
		{
			StopRebindCapture();
			SetFeedback(TEXT("Key rebind cancelled."), CalyxDesktopUI::EFeedbackTone::Warn);
			PC.FlushPressedKeys();
			MarkInputConsumedThisFrame();
			return;
		}
		if (CaptureMailbox->bHasKey)
		{
			const FKey NewKey = CaptureMailbox->CapturedKey;
			const ECalBind Action = CaptureAction;
			StopRebindCapture();

			FString Feedback;
			const bool bOk = Owner.Prefs.Rebind(Action, NewKey, Feedback);
			if (bOk)
			{
				SavePrefsWithFeedback(false);
				if (FeedbackTone != CalyxDesktopUI::EFeedbackTone::Error)
				{
					const FString Msg = Feedback.IsEmpty()
						? FString::Printf(TEXT("Bound %s to %s."), CalyxDesktopUI::SafeText(FCalPreferences::Label(Action)), *Owner.Prefs.KeyLabel(Action))
						: Feedback;
					SetFeedback(Msg, CalyxDesktopUI::EFeedbackTone::Info);
				}
			}
			else
			{
				const FString Msg = Feedback.IsEmpty()
					? TEXT("That key is reserved and cannot be assigned.")
					: Feedback;
				SetFeedback(Msg, CalyxDesktopUI::EFeedbackTone::Error);
			}
			PC.FlushPressedKeys();
			MarkInputConsumedThisFrame();
			return;
		}
	}

	// Fallback cancel path if Escape arrives directly through controller input.
	if (CaptureMailbox.IsValid() && GFrameCounter > CaptureMailbox->StartFrame && PC.WasInputKeyJustPressed(EKeys::Escape))
	{
		StopRebindCapture();
		SetFeedback(TEXT("Key rebind cancelled."), CalyxDesktopUI::EFeedbackTone::Warn);
		PC.FlushPressedKeys();
		MarkInputConsumedThisFrame();
	}
}

void FCalyxDesktop::FImpl::OpenInternal(ACalyxController* PC, bool bCalledFromExternalButton)
{
	bMenuOpen = true;
	bExitConfirmOpen = false;
	bDefaultsConfirmOpen = false;
	ConfirmButtonFocus = 0;
	StopRebindCapture();
	ClearFeedback();
	RefreshScreenFromEngine(/*bResetDraft=*/true);

	if (bCalledFromExternalButton && bWindowActive)
	{
		// Clicking the start-screen Settings button is an explicit left click.
		bAwaitingClickToResume = false;
	}

	if (PC)
	{
		AcquireCursor(*PC);
		TryAttachOverlay(*PC);
		UpdateViewportScale(*PC);
	}
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::CloseMenu(ACalyxController& PC, bool bOtherPanel, bool bForceLockToGame)
{
	if (!bMenuOpen) return;
	StopRebindCapture();
	bMenuOpen = false;
	bExitConfirmOpen = false;
	bDefaultsConfirmOpen = false;
	ClearFeedback();

	if (bPrefsDirty)
	{
		SavePrefsWithFeedback(false);
	}

	if (OverlayWidget.IsValid() && FSlateApplication::IsInitialized() && OverlayWidget->HasAnyPanelFocus())
	{
		FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
	}

	// Never steal cursor or typing focus from an underlying panel (Start Screen, Chat, Character Sheet, Fitting).
	if (bOtherPanel || bDisplayConfirmPending)
	{
		bCursorOwned = false;
		PC.FlushPressedKeys();
	}
	else
	{
		ReleaseCursor(PC, bForceLockToGame);
	}

	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnSlateActivationChanged(const bool bActive)
{
	// Ignore OS background focus noise only during automated offscreen captures; direct ActivationChanged() still works.
	if (!bInitialized || FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen")))
	{
		return;
	}
	ActivationChanged(bActive);
}

void FCalyxDesktop::FImpl::ActivationChanged(bool bActive)
{
	if (bActive == bWindowActive) return;
	if (!bActive)
	{
		bWindowActive = false;
		bAwaitingClickToResume = true;
		StopRebindCapture();

		if (ACalyxController* PC = OwnerController.Get())
		{
			if (!PC->IsCursorFree())
			{
				PC->SetCursorFree(true);
			}
			else
			{
				ClearHeldActions(*PC);
				PC->FlushPressedKeys();
			}
		}
		SyncOverlayIfAttached();
		return;
	}

	const bool bWasInactive = !bWindowActive;
	bWindowActive = true;
	if (bWasInactive)
	{
		ReactivatedFrame = GFrameCounter;
		bAwaitingClickToResume = true;
		if (ACalyxController* PC = OwnerController.Get())
		{
			if (!PC->IsCursorFree())
			{
				PC->SetCursorFree(true);
			}
			else
			{
				ClearHeldActions(*PC);
				PC->FlushPressedKeys();
			}
		}
	}
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::ResumeFromFocusLoss(ACalyxController* PC, bool bOtherPanel, bool bOpenMenuInstead)
{
	if (!bWindowActive || !bAwaitingClickToResume) return;
	if (GFrameCounter <= ReactivatedFrame) return;

	bAwaitingClickToResume = false;
	MarkInputConsumedThisFrame();

	if (bOpenMenuInstead)
	{
		OpenInternal(PC, /*bCalledFromExternalButton=*/false);
		return;
	}

	if (PC)
	{
		PC->FlushPressedKeys();
		// Only recapture mouse-look when returning directly to world play.
		// Never lock the cursor or steal keyboard focus if Menu, Chat, Character Creator or Fitting is open.
		if (!bMenuOpen && !bDisplayConfirmPending && !bOtherPanel && !IsExternalSlateFocusBlocking())
		{
			bCursorOwned = false;
			if (PC->IsCursorFree())
			{
				PC->SetCursorFree(false);
			}
			ReturnFocusToGameViewport(*PC);
		}
	}
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::SetActiveTab(CalyxDesktopUI::EDesktopTab Tab)
{
	if (ActiveTab == Tab) return;
	StopRebindCapture();
	bExitConfirmOpen = false;
	bDefaultsConfirmOpen = false;
	ActiveTab = Tab;
	if (Tab == CalyxDesktopUI::EDesktopTab::Display)
	{
		RefreshScreenFromEngine(/*bResetDraft=*/!bDisplayConfirmPending);
	}
	if (OverlayWidget.IsValid())
	{
		OverlayWidget->ResetScrollToTop();
		OverlayWidget->ScrollFocusedRowIntoView(ActiveTab, ActiveFocusedRow());
	}
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::MoveRowFocus(int32 Delta)
{
	const int32 Count = CalyxDesktopUI::RowCountForTab(ActiveTab);
	if (Count <= 0) return;
	int32& Row = ActiveFocusedRow();
	Row = (Row + Delta) % Count;
	if (Row < 0) Row += Count;
	if (OverlayWidget.IsValid())
	{
		OverlayWidget->ScrollFocusedRowIntoView(ActiveTab, Row);
	}
}

void FCalyxDesktop::FImpl::AdjustFocusedRow(ACalyxController& PC, int32 Delta)
{
	const int32 Row = ActiveFocusedRow();
	switch (ActiveTab)
	{
	case CalyxDesktopUI::EDesktopTab::Game:
		if (Row == 1) ToggleFullscreen(PC, bLastOtherPanel, false);
		break;

	case CalyxDesktopUI::EDesktopTab::Gameplay:
		if (Row == 0)
		{
			OnSensitivityChanged(Owner.Prefs.Sensitivity + float(Delta) * CalyxDesktopUI::SensitivityStep, true);
		}
		else if (Row >= 1 && Row <= 6)
		{
			OnToggleGameplayBool(Row);
		}
		else if (Row == 7)
		{
			OnUiScaleChanged(Owner.Prefs.Scale + float(Delta) * CalyxDesktopUI::UiScaleStep, true);
		}
		break;

	case CalyxDesktopUI::EDesktopTab::Display:
		if (Row == 0)
		{
			const int32 NextMode = (DraftScreen.Mode + Delta + 3) % 3;
			OnDisplayModePicked(NextMode);
		}
		else if (Row == 1)
		{
			OnResolutionStep(Delta);
		}
		else if (Row == 2)
		{
			const int32 NextQuality = (DraftScreen.Quality + Delta + 4) % 4;
			OnQualityPicked(NextQuality);
		}
		break;

	case CalyxDesktopUI::EDesktopTab::Audio:
		if (Row == 0) OnMasterVolumeChanged(Owner.Prefs.Master + float(Delta) * CalyxDesktopUI::VolumeStep, true);
		else if (Row == 1) OnEffectsVolumeChanged(Owner.Prefs.Effects + float(Delta) * CalyxDesktopUI::VolumeStep, true);
		else if (Row == 2) OnAmbienceVolumeChanged(Owner.Prefs.Ambience + float(Delta) * CalyxDesktopUI::VolumeStep, true);
		break;

	case CalyxDesktopUI::EDesktopTab::Keybinds:
	default:
		break;
	}
}

void FCalyxDesktop::FImpl::ActivateFocusedRow(ACalyxController& PC, bool bOtherPanel)
{
	const int32 Row = ActiveFocusedRow();
	switch (ActiveTab)
	{
	case CalyxDesktopUI::EDesktopTab::Game:
		switch (Row)
		{
		case 0: CloseMenu(PC, bOtherPanel, /*bForceLockToGame=*/!bOtherPanel); break;
		case 1: ToggleFullscreen(PC, bOtherPanel, false); break;
		case 2: SetActiveTab(CalyxDesktopUI::EDesktopTab::Gameplay); break;
		case 3: SetActiveTab(CalyxDesktopUI::EDesktopTab::Display); break;
		case 4: SetActiveTab(CalyxDesktopUI::EDesktopTab::Audio); break;
		case 5: SetActiveTab(CalyxDesktopUI::EDesktopTab::Keybinds); break;
		case 6: OnRequestExitClicked(); break;
		default: break;
		}
		break;

	case CalyxDesktopUI::EDesktopTab::Gameplay:
		if (Row >= 1 && Row <= 6) OnToggleGameplayBool(Row);
		break;

	case CalyxDesktopUI::EDesktopTab::Display:
		if (Row == 0) OnDisplayModePicked((DraftScreen.Mode + 1) % 3);
		else if (Row == 1) OnResolutionStep(+1);
		else if (Row == 2) OnQualityPicked((DraftScreen.Quality + 1) % 4);
		else if (Row == 3) OnApplyDisplayClicked();
		else if (Row == 4) ToggleFullscreen(PC, bOtherPanel, true);
		break;

	case CalyxDesktopUI::EDesktopTab::Audio:
		break;

	case CalyxDesktopUI::EDesktopTab::Keybinds:
		if (Row >= 0 && Row < CalyxDesktopUI::KeybindActionCount)
		{
			StartRebindCapture(static_cast<ECalBind>(Row));
		}
		else if (Row == CalyxDesktopUI::KeybindActionCount)
		{
			OnResetKeybindsClicked();
		}
		break;

	default:
		break;
	}
}

// ---------------- UI Callbacks

void FCalyxDesktop::FImpl::OnTabClicked(CalyxDesktopUI::EDesktopTab Tab)
{
	SetActiveTab(Tab);
	MarkInputConsumedThisFrame();
}

void FCalyxDesktop::FImpl::OnReturnClicked()
{
	if (ACalyxController* PC = OwnerController.Get())
	{
		CloseMenu(*PC, bLastOtherPanel, /*bForceLockToGame=*/!bLastOtherPanel);
	}
	else
	{
		bMenuOpen = false;
	}
}

void FCalyxDesktop::FImpl::OnToggleFullscreenClicked(bool bFromDisplayTab)
{
	if (ACalyxController* PC = OwnerController.Get())
	{
		ToggleFullscreen(*PC, bLastOtherPanel, bFromDisplayTab);
	}
}

void FCalyxDesktop::FImpl::OnRequestExitClicked()
{
	StopRebindCapture();
	bDefaultsConfirmOpen = false;
	bExitConfirmOpen = true;
	ConfirmButtonFocus = 0; // Default focus to Cancel to avoid accidental exit
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnConfirmExitClicked()
{
	if (bPrefsDirty)
	{
		Owner.Prefs.Save();
		bPrefsDirty = false;
	}
	FPlatformMisc::RequestExit(false);
}

void FCalyxDesktop::FImpl::OnCancelExitClicked()
{
	bExitConfirmOpen = false;
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnRequestDefaultsClicked()
{
	StopRebindCapture();
	bExitConfirmOpen = false;
	bDefaultsConfirmOpen = true;
	ConfirmButtonFocus = 0; // Default focus to Cancel
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnConfirmDefaultsClicked()
{
	bDefaultsConfirmOpen = false;
	Owner.Prefs = FCalPreferences();
	if (ACalyxController* PC = OwnerController.Get())
	{
		PC->bShowNames = Owner.Prefs.bNameplates;
		bLastObservedShowNames = PC->bShowNames;
		bSyncedShowNames = true;
		UpdateViewportScale(*PC);
		if (OverlayWidget.IsValid())
		{
			OverlayWidget->SetScale(CachedScale);
		}
	}
	SavePrefsWithFeedback(false);
	if (FeedbackTone != CalyxDesktopUI::EFeedbackTone::Error)
	{
		SetFeedback(TEXT("All preferences and keybinds restored to defaults."), CalyxDesktopUI::EFeedbackTone::Info);
	}
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnCancelDefaultsClicked()
{
	bDefaultsConfirmOpen = false;
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnDismissFeedbackClicked()
{
	ClearFeedback();
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnSensitivityChanged(float NewValue, bool bCommitSave)
{
	Owner.Prefs.Sensitivity = CalyxDesktopUI::SnapStep(NewValue, CalyxDesktopUI::SensitivityMin, CalyxDesktopUI::SensitivityMax, CalyxDesktopUI::SensitivityStep);
	bPrefsDirty = true;
	if (bCommitSave)
	{
		SavePrefsWithFeedback(false);
	}
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnUiScaleChanged(float NewValue, bool bCommitSave)
{
	Owner.Prefs.Scale = CalyxDesktopUI::SnapStep(NewValue, CalyxDesktopUI::UiScaleMin, CalyxDesktopUI::UiScaleMax, CalyxDesktopUI::UiScaleStep);
	bPrefsDirty = true;
	if (ACalyxController* PC = OwnerController.Get())
	{
		UpdateViewportScale(*PC);
		if (OverlayWidget.IsValid())
		{
			OverlayWidget->SetScale(CachedScale);
		}
	}
	if (bCommitSave)
	{
		SavePrefsWithFeedback(false);
	}
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnMasterVolumeChanged(float NewValue, bool bCommitSave)
{
	Owner.Prefs.Master = CalyxDesktopUI::SnapStep(NewValue, CalyxDesktopUI::VolumeMin, CalyxDesktopUI::VolumeMax, CalyxDesktopUI::VolumeStep);
	bPrefsDirty = true;
	if (bCommitSave)
	{
		SavePrefsWithFeedback(false);
	}
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnEffectsVolumeChanged(float NewValue, bool bCommitSave)
{
	Owner.Prefs.Effects = CalyxDesktopUI::SnapStep(NewValue, CalyxDesktopUI::VolumeMin, CalyxDesktopUI::VolumeMax, CalyxDesktopUI::VolumeStep);
	bPrefsDirty = true;
	if (bCommitSave)
	{
		SavePrefsWithFeedback(false);
	}
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnAmbienceVolumeChanged(float NewValue, bool bCommitSave)
{
	Owner.Prefs.Ambience = CalyxDesktopUI::SnapStep(NewValue, CalyxDesktopUI::VolumeMin, CalyxDesktopUI::VolumeMax, CalyxDesktopUI::VolumeStep);
	bPrefsDirty = true;
	if (bCommitSave)
	{
		SavePrefsWithFeedback(false);
	}
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnToggleGameplayBool(int32 RowIndex)
{
	switch (RowIndex)
	{
	case 1: Owner.Prefs.bInvertY = !Owner.Prefs.bInvertY; break;
	case 2: Owner.Prefs.bReduceShake = !Owner.Prefs.bReduceShake; break;
	case 3: Owner.Prefs.bNumbers = !Owner.Prefs.bNumbers; break;
	case 4:
		Owner.Prefs.bNameplates = !Owner.Prefs.bNameplates;
		if (ACalyxController* PC = OwnerController.Get())
		{
			PC->bShowNames = Owner.Prefs.bNameplates;
			bLastObservedShowNames = PC->bShowNames;
			bSyncedShowNames = true;
		}
		break;
	case 5: Owner.Prefs.bCompass = !Owner.Prefs.bCompass; break;
	case 6: Owner.Prefs.bLog = !Owner.Prefs.bLog; break;
	default: return;
	}
	SavePrefsWithFeedback(false);
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnDisplayModePicked(int32 Mode)
{
	DraftScreen.Mode = FMath::Clamp(Mode, 0, 2);
	if (DraftScreen.Mode == 1 || DraftScreen.Mode == 2)
	{
		LastFullscreenMode = DraftScreen.Mode;
	}
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnResolutionStep(int32 Delta)
{
	RefreshScreenChoices();
	if (ResolutionChoices.Num() == 0) return;
	const int32 CurIdx = FindResolutionIndex(DraftScreen.Resolution);
	int32 NextIdx = (CurIdx + Delta) % ResolutionChoices.Num();
	if (NextIdx < 0) NextIdx += ResolutionChoices.Num();
	DraftScreen.Resolution = ResolutionChoices[NextIdx];
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnQualityPicked(int32 Quality)
{
	DraftScreen.Quality = FMath::Clamp(Quality, 0, 3);
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnApplyDisplayClicked()
{
	if (bDisplayConfirmPending) return;
	if (CalyxDesktopUI::ScreensEqual(CurrentScreen, DraftScreen)) return;
	ApplyScreenCandidate(DraftScreen, bLastOtherPanel);
}

void FCalyxDesktop::FImpl::OnConfirmDisplayClicked()
{
	ConfirmPendingDisplay();
}

void FCalyxDesktop::FImpl::OnRevertDisplayClicked()
{
	RevertPendingDisplay(/*bTimedOut=*/false);
}

void FCalyxDesktop::FImpl::OnKeybindRowClicked(ECalBind Action)
{
	StartRebindCapture(Action);
}

void FCalyxDesktop::FImpl::OnResetKeybindsClicked()
{
	StopRebindCapture();
	const FCalPreferences Defaults;
	for (int32 i = 0; i < CalyxDesktopUI::KeybindActionCount; ++i)
	{
		Owner.Prefs.Keys[i] = Defaults.Keys[i];
	}
	SavePrefsWithFeedback(false);
	if (FeedbackTone != CalyxDesktopUI::EFeedbackTone::Error)
	{
		SetFeedback(TEXT("Keybinds restored to defaults."), CalyxDesktopUI::EFeedbackTone::Info);
	}
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::OnResumeLeftClicked()
{
	ResumeFromFocusLoss(OwnerController.Get(), bLastOtherPanel, /*bOpenMenuInstead=*/false);
}

void FCalyxDesktop::FImpl::OnResumeOpenMenuClicked()
{
	ResumeFromFocusLoss(OwnerController.Get(), bLastOtherPanel, /*bOpenMenuInstead=*/true);
}

void FCalyxDesktop::FImpl::SyncOverlayIfAttached()
{
	if (OverlayWidget.IsValid())
	{
		OverlayWidget->UpdateAll(*this);
	}
}

// ---------------- Per-frame Input & State Loop

bool FCalyxDesktop::FImpl::HandleInput(ACalyxController& PC, float Dt, bool bOtherPanel)
{
	OwnerController = &PC;
	bLastOtherPanel = bOtherPanel;
	SyncShowNames(PC);

	if (bInitialized)
	{
		TryAttachOverlay(PC);
		UpdateViewportScale(PC);
		if (OverlayWidget.IsValid())
		{
			OverlayWidget->SetScale(CachedScale);
		}
	}

	// Use wall time even when an unfocused window is throttled.
	if (bDisplayConfirmPending)
	{
		DisplayConfirmRemaining = float(DisplayConfirmDeadline - FPlatformTime::Seconds());
		if (DisplayConfirmRemaining <= 0.0f)
		{
			RevertPendingDisplay(/*bTimedOut=*/true);
		}
	}

	// 1. Focus loss and Click-to-Resume always take highest priority (world continues behind, other panels stay intact).
	if (!bWindowActive)
	{
		// ActivationChanged cancels inputs once. Never flood the server with a cancel RPC per frame.
		SyncOverlayIfAttached();
		return true;
	}

	if (bAwaitingClickToResume)
	{
		if (LastConsumedFrame == GFrameCounter)
		{
			PC.FlushPressedKeys();
			SyncOverlayIfAttached();
			return true;
		}
		const bool bOverOpenMenu = OverlayWidget.IsValid() && OverlayWidget->IsResumeOpenMenuHovered();
		if (GFrameCounter > ReactivatedFrame && !bOverOpenMenu && PC.WasInputKeyJustPressed(EKeys::LeftMouseButton))
		{
			ResumeFromFocusLoss(&PC, bOtherPanel, /*bOpenMenuInstead=*/false);
			PC.FlushPressedKeys();
			return true;
		}
		SyncOverlayIfAttached();
		return true;
	}

	// Suppress controller pass-through on frames where a Slate button or resume click was just handled.
	if (LastConsumedFrame == GFrameCounter)
	{
		PC.FlushPressedKeys();
		SyncOverlayIfAttached();
		return bMenuOpen || bDisplayConfirmPending;
	}

	// 2. Active keybind capture consumes all input until a key/mouse press or Esc cancels it.
	if (bCapturingKey)
	{
		ProcessRebindMailbox(PC);
		SyncOverlayIfAttached();
		return true;
	}

	const bool bAltDown = PC.IsInputKeyDown(EKeys::LeftAlt) || PC.IsInputKeyDown(EKeys::RightAlt);
	const bool bCtrlDown = PC.IsInputKeyDown(EKeys::LeftControl) || PC.IsInputKeyDown(EKeys::RightControl);
	const bool bShiftDown = PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift);

	// 3. 15-second Display Revert Confirmation modal (works both from menu and standalone Alt+Enter/F11).
	if (bDisplayConfirmPending)
	{
		if (!bAltDown && !bCtrlDown)
		{
			if (PC.WasInputKeyJustPressed(EKeys::Enter))
			{
				ConfirmPendingDisplay();
				PC.FlushPressedKeys();
				return true;
			}
			if (PC.WasInputKeyJustPressed(EKeys::Escape))
			{
				RevertPendingDisplay(/*bTimedOut=*/false);
				PC.FlushPressedKeys();
				return true;
			}
		}
		SyncOverlayIfAttached();
		return true;
	}

	// 4. Desktop fullscreen shortcuts (Alt+Enter everywhere when not capturing; F11 when not typing/in other panels).
	if (bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::Enter))
	{
		ToggleFullscreen(PC, bOtherPanel, /*bUseDraftBase=*/bMenuOpen && ActiveTab == CalyxDesktopUI::EDesktopTab::Display);
		PC.FlushPressedKeys();
		return true;
	}
	if (!bAltDown && !bCtrlDown && !bOtherPanel && !IsExternalSlateFocusBlocking() && PC.WasInputKeyJustPressed(EKeys::F11))
	{
		ToggleFullscreen(PC, bOtherPanel, /*bUseDraftBase=*/bMenuOpen && ActiveTab == CalyxDesktopUI::EDesktopTab::Display);
		PC.FlushPressedKeys();
		return true;
	}

	// 5. Open Desktop Escape Menu navigation & actions.
	if (bMenuOpen)
	{
		// Keep OS shortcuts (Alt+Tab, Alt+F4, Win) untouched.
		if (bExitConfirmOpen)
		{
			if (!bAltDown && !bCtrlDown)
			{
				if (PC.WasInputKeyJustPressed(EKeys::Escape))
				{
					OnCancelExitClicked();
				}
				else if (PC.WasInputKeyJustPressed(EKeys::Left) || PC.WasInputKeyJustPressed(EKeys::Right))
				{
					ConfirmButtonFocus = 1 - ConfirmButtonFocus;
				}
				else if (PC.WasInputKeyJustPressed(EKeys::Enter))
				{
					if (ConfirmButtonFocus == 1) OnConfirmExitClicked();
					else OnCancelExitClicked();
				}
			}
			SyncOverlayIfAttached();
			return true;
		}

		if (bDefaultsConfirmOpen)
		{
			if (!bAltDown && !bCtrlDown)
			{
				if (PC.WasInputKeyJustPressed(EKeys::Escape))
				{
					OnCancelDefaultsClicked();
				}
				else if (PC.WasInputKeyJustPressed(EKeys::Left) || PC.WasInputKeyJustPressed(EKeys::Right))
				{
					ConfirmButtonFocus = 1 - ConfirmButtonFocus;
				}
				else if (PC.WasInputKeyJustPressed(EKeys::Enter))
				{
					if (ConfirmButtonFocus == 1) OnConfirmDefaultsClicked();
					else OnCancelDefaultsClicked();
				}
			}
			SyncOverlayIfAttached();
			return true;
		}

		if (!bAltDown && !bCtrlDown)
		{
			if (PC.WasInputKeyJustPressed(EKeys::Escape))
			{
				CloseMenu(PC, bOtherPanel, /*bForceLockToGame=*/false);
				PC.FlushPressedKeys();
				return true;
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Tab))
			{
				const int32 Step = bShiftDown ? (CalyxDesktopUI::TabCount - 1) : 1;
				SetActiveTab(static_cast<CalyxDesktopUI::EDesktopTab>((int32(ActiveTab) + Step) % CalyxDesktopUI::TabCount));
			}
			else if (PC.WasInputKeyJustPressed(EKeys::One))   { SetActiveTab(CalyxDesktopUI::EDesktopTab::Game); }
			else if (PC.WasInputKeyJustPressed(EKeys::Two))   { SetActiveTab(CalyxDesktopUI::EDesktopTab::Gameplay); }
			else if (PC.WasInputKeyJustPressed(EKeys::Three)) { SetActiveTab(CalyxDesktopUI::EDesktopTab::Display); }
			else if (PC.WasInputKeyJustPressed(EKeys::Four))  { SetActiveTab(CalyxDesktopUI::EDesktopTab::Audio); }
			else if (PC.WasInputKeyJustPressed(EKeys::Five))  { SetActiveTab(CalyxDesktopUI::EDesktopTab::Keybinds); }
			else if (PC.WasInputKeyJustPressed(EKeys::Up))    { MoveRowFocus(-1); }
			else if (PC.WasInputKeyJustPressed(EKeys::Down))  { MoveRowFocus(+1); }
			else if (PC.WasInputKeyJustPressed(EKeys::Left))  { AdjustFocusedRow(PC, -1); }
			else if (PC.WasInputKeyJustPressed(EKeys::Right)) { AdjustFocusedRow(PC, +1); }
			else if (PC.WasInputKeyJustPressed(EKeys::Enter) || PC.WasInputKeyJustPressed(EKeys::SpaceBar))
			{
				ActivateFocusedRow(PC, bOtherPanel);
			}
		}

		SyncOverlayIfAttached();
		return true;
	}

	// 6. Menu closed: never steal Escape from Chat, Character Creator/Sheet, Styling, Fitting, or text inputs.
	if (!bOtherPanel && !IsExternalSlateFocusBlocking() && !bAltDown && !bCtrlDown)
	{
		if (PC.WasInputKeyJustPressed(EKeys::Escape))
		{
			OpenInternal(&PC, /*bCalledFromExternalButton=*/false);
			PC.FlushPressedKeys();
			return true;
		}
	}

	SyncOverlayIfAttached();
	return false;
}

void FCalyxDesktop::FImpl::Shutdown()
{
	StopRebindCapture();

	if (bDisplayConfirmPending)
	{
		PendingScreen.Revert();
		bDisplayConfirmPending = false;
		DisplayConfirmRemaining = 0.0f;
	}

	if (bPrefsDirty)
	{
		Owner.Prefs.Save();
		bPrefsDirty = false;
	}

	if (ActivationHandle.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().OnApplicationActivationStateChanged().Remove(ActivationHandle);
	}
	ActivationHandle.Reset();

	if (ACalyxController* PC = OwnerController.Get())
	{
		if (bCursorOwned && !bLastOtherPanel)
		{
			ReleaseCursor(*PC, /*bForceLockGame=*/false);
		}
	}

	if (OverlayWidget.IsValid())
	{
		OverlayWidget->DetachOwner();
		if (FSlateApplication::IsInitialized() && OverlayWidget->HasAnyPanelFocus())
		{
			FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
		}
		if (UGameViewportClient* Viewport = AttachedViewport.Get())
		{
			Viewport->RemoveViewportWidgetContent(OverlayWidget.ToSharedRef());
		}
		OverlayWidget.Reset();
	}

	AttachedViewport.Reset();
	OwnerController.Reset();
	bInitialized = false;
	bMenuOpen = false;
	bWindowActive = true;
	bAwaitingClickToResume = false;
	bCursorOwned = false;
	bDisplayConfirmOwnedCursor = false;
	bExitConfirmOpen = false;
	bDefaultsConfirmOpen = false;
}

// ------------------------------------------------------------------ FCalyxDesktop Public API

FCalyxDesktop::FCalyxDesktop()
	: Impl(MakeUnique<FImpl>(*this))
{
}

FCalyxDesktop::~FCalyxDesktop()
{
	Shutdown();
}

void FCalyxDesktop::Initialize(ACalyxController& PC)
{
	if (!Impl) return;
	Impl->OwnerController = &PC;
	Prefs.Load();
	PC.bShowNames = Prefs.bNameplates;
	Impl->bLastObservedShowNames = PC.bShowNames;
	Impl->bSyncedShowNames = true;
	Impl->RefreshScreenFromEngine(/*bResetDraft=*/true);

	if (Impl->bInitialized) return;
	if (!Impl->ShouldEnableForController(PC)) return;

	Impl->bInitialized = true;
	if (FSlateApplication::IsInitialized())
	{
		Impl->ActivationHandle = FSlateApplication::Get().OnApplicationActivationStateChanged().AddRaw(
			Impl.Get(), &FCalyxDesktop::FImpl::OnSlateActivationChanged);
	}
	Impl->TryAttachOverlay(PC);
}

void FCalyxDesktop::Shutdown()
{
	if (Impl) Impl->Shutdown();
}

bool FCalyxDesktop::HandleInput(ACalyxController& PC, float Dt, bool bOtherPanel)
{
	return Impl ? Impl->HandleInput(PC, Dt, bOtherPanel) : false;
}

bool FCalyxDesktop::IsOpen() const
{
	return Impl && (Impl->bMenuOpen || Impl->bDisplayConfirmPending);
}

bool FCalyxDesktop::IsSuspended() const
{
	return Impl && (!Impl->bWindowActive || Impl->bAwaitingClickToResume);
}

void FCalyxDesktop::Open()
{
	if (!Impl) return;
	Impl->OpenInternal(Impl->OwnerController.Get(), /*bCalledFromExternalButton=*/true);
}

void FCalyxDesktop::ActivationChanged(bool bActive)
{
	if (!Impl) return;
	Impl->ActivationChanged(bActive);
}
