#include "CalyxDesktop.h"

#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxWorld.h"
#include "HuntClientGroup.h"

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
#include "Styling/SlateTypes.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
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
	float CachedCardLeft = 0.0f;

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
	void OnFrameCapPicked(int32 Index);
	void StepFrameCap(int32 Delta);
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

	using EInkMark = CalyxInk::EInkMark;
	using EInkSurface = CalyxInk::EInkSurface;
	using SInkButton = CalyxInk::SInkButton;
	using SInkMark = CalyxInk::SInkMark;
	using SInkSlider = CalyxInk::SInkSlider;
	using SInkSurface = CalyxInk::SInkSurface;
	using SInkVeil = CalyxInk::SInkVeil;

	struct FToggle
	{
		TSharedPtr<SInkMark> Mark;
		TSharedPtr<STextBlock> Text;
	};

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
		const CalyxInk::FPalette& P = Style.Colors;

		auto MakeText = [](const FString& Text, const FSlateFontInfo& Font, const FLinearColor& Color) -> TSharedRef<STextBlock>
		{
			return SNew(STextBlock)
				.Text(FText::FromString(Text))
				.Font(Font)
				.ColorAndOpacity(Color);
		};

		auto MakeSectionLabel = [&](const TCHAR* Title, float TopPad) -> TSharedRef<SWidget>
		{
			return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(22.0f, TopPad, 14.0f, 4.0f))
				[
					MakeText(Title, Style.FontSection, P.Gold)
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, TopPad, 0.0f, 2.0f))
				[
					SNew(SInkMark)
					.Mark(EInkMark::RuleLeft)
					.Size(FVector2D(10.0, 16.0))
					.Color(CalyxInk::WithAlpha(P.Gold, 0.55f))
				];
		};

		// One setting: words on the left, its control on a shared left edge.
		auto AddSettingRow = [&](
			const TSharedRef<SVerticalBox>& Parent,
			TArray<TSharedPtr<SInkSurface>>& RowList,
			const TSharedRef<STextBlock>& Title,
			const TSharedPtr<STextBlock>& Subtitle,
			const TSharedRef<SWidget>& Control,
			float VerticalPad = 7.0f,
			float TopGap = 0.0f)
		{
			TSharedRef<SVerticalBox> Words = SNew(SVerticalBox);
			Words->AddSlot().AutoHeight()[ Title ];
			if (Subtitle.IsValid())
			{
				Words->AddSlot().AutoHeight().Padding(FMargin(0.0f, 1.0f, 0.0f, 0.0f))[ Subtitle.ToSharedRef() ];
			}

			TSharedPtr<SInkSurface> Row;
			Parent->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, TopGap, 0.0f, 0.0f))
				[
					SAssignNew(Row, SInkSurface)
					.Kind(EInkSurface::Row)
					.Padding(FMargin(22.0f, VerticalPad, 8.0f, VerticalPad + 1.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 18.0f, 0.0f))
						[
							Words
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(SBox)
							.WidthOverride(CalyxDesktopUI::ControlWidth)
							.HAlign(HAlign_Left)
							.VAlign(VAlign_Center)
							[
								Control
							]
						]
					]
				];
			RowList.Add(Row);
		};

		auto MakeStepButton = [&](int32 Dir, TFunction<void(int32)> OnStep) -> TSharedRef<SWidget>
		{
			return SNew(SInkButton)
				.Padding(FMargin(9.0f, 8.0f))
				.bRule(false)
				.OnClicked_Lambda([OnStep, Dir]()
				{
					OnStep(Dir);
					return FReply::Handled();
				})
				[
					SNew(SInkMark)
					.Mark(Dir < 0 ? EInkMark::ChevronLeft : EInkMark::ChevronRight)
					.Size(FVector2D(12.0, 12.0))
					.Color(P.Gold)
				];
		};

		auto MakeTextButton = [&](TSharedPtr<SInkButton>* OutButton, TSharedPtr<STextBlock>* OutText, const TCHAR* Label, const FLinearColor& Accent, const FLinearColor& TextColor, TFunction<void()> OnClick) -> TSharedRef<SWidget>
		{
			TSharedRef<STextBlock> Text = MakeText(Label, Style.FontLabel, TextColor);
			TSharedRef<SInkButton> Button = SNew(SInkButton)
				.Accent(Accent)
				.OnClicked_Lambda([OnClick]()
				{
					OnClick();
					return FReply::Handled();
				})
				[
					Text
				];
			if (OutButton) *OutButton = Button;
			if (OutText) *OutText = Text;
			return Button;
		};

		// ---- Tab strip (5 pages)
		TSharedRef<SHorizontalBox> TabStrip = SNew(SHorizontalBox);
		TabButtons.Empty();
		TabTexts.Empty();
		for (int32 i = 0; i < CalyxDesktopUI::TabCount; ++i)
		{
			const CalyxDesktopUI::EDesktopTab Tab = static_cast<CalyxDesktopUI::EDesktopTab>(i);
			TSharedPtr<SInkButton> Btn;
			TSharedRef<STextBlock> Txt = MakeText(CalyxDesktopUI::TabName(Tab), Style.FontTab, P.IvorySoft);
			TabStrip->AddSlot()
				.AutoWidth()
				.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
				[
					SAssignNew(Btn, SInkButton)
					.Padding(FMargin(16.0f, 7.0f, 18.0f, 9.0f))
					.bRule(false)
					.OnClicked_Lambda([this, Tab]()
					{
						if (Owner) Owner->OnTabClicked(Tab);
						return FReply::Handled();
					})
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 2.0f, 8.0f, 0.0f))
						[
							MakeText(FString::FromInt(i + 1), Style.FontMicro, P.IvoryMuted)
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							Txt
						]
					]
				];
			TabButtons.Add(Btn);
			TabTexts.Add(Txt);
		}

		// ---- Tab 0: GAME (7 rows)
		TSharedRef<SVerticalBox> GameBox = SNew(SVerticalBox);
		GameRowBorders.Empty();
		GameRowTitles.Empty();
		GameRowMetaTexts.Empty();

		auto AddGameActionRow = [&](const TCHAR* Title, const FString& Sub, const FLinearColor& Accent, float TopGap, TFunction<void()> OnClick)
		{
			TSharedPtr<SInkSurface> Row;
			TSharedRef<STextBlock> TitleTxt = MakeText(Title, Style.FontAction, P.Ivory);
			TSharedRef<STextBlock> MetaTxt = MakeText(Sub, Style.FontSmall, P.IvoryMuted);

			GameBox->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, TopGap, 0.0f, 0.0f))
				[
					SAssignNew(Row, SInkSurface)
					.Kind(EInkSurface::None)
					[
						SNew(SInkButton)
						.Accent(Accent)
						.Padding(FMargin(22.0f, 9.0f, 12.0f, 11.0f))
						.HAlign(HAlign_Fill)
						.bWide(true)
						.OnClicked_Lambda([OnClick]()
						{
							OnClick();
							return FReply::Handled();
						})
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(SBox)
								.MinDesiredWidth(300.0f)
								[
									TitleTxt
								]
							]
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.VAlign(VAlign_Center)
							.Padding(FMargin(16.0f, 3.0f, 0.0f, 0.0f))
							[
								MetaTxt
							]
						]
					]
				];

			GameRowBorders.Add(Row);
			GameRowTitles.Add(TitleTxt);
			GameRowMetaTexts.Add(MetaTxt);
		};

		AddGameActionRow(TEXT("Return to Game"), TEXT("Esc"), P.Gold, 0.0f, [this]() { if (Owner) Owner->OnReturnClicked(); });
		AddGameActionRow(TEXT("Enter Fullscreen"), TEXT("Alt+Enter"), P.Gold, 0.0f, [this]() { if (Owner) Owner->OnToggleFullscreenClicked(false); });
		AddGameActionRow(TEXT("Gameplay & HUD"), TEXT("Mouse, comfort, compass and interface scale"), P.Gold, 14.0f, [this]() { if (Owner) Owner->OnTabClicked(CalyxDesktopUI::EDesktopTab::Gameplay); });
		AddGameActionRow(TEXT("Display & Graphics"), FString(), P.Gold, 0.0f, [this]() { if (Owner) Owner->OnTabClicked(CalyxDesktopUI::EDesktopTab::Display); });
		AddGameActionRow(TEXT("Audio"), FString(), P.Gold, 0.0f, [this]() { if (Owner) Owner->OnTabClicked(CalyxDesktopUI::EDesktopTab::Audio); });
		AddGameActionRow(TEXT("Keybinds"), FString::Printf(TEXT("%d actions, all rebindable"), CalyxDesktopUI::KeybindActionCount), P.Gold, 0.0f, [this]() { if (Owner) Owner->OnTabClicked(CalyxDesktopUI::EDesktopTab::Keybinds); });
		AddGameActionRow(TEXT("Exit Game"), TEXT("Asks before leaving"), P.Ember, 14.0f, [this]() { if (Owner) Owner->OnRequestExitClicked(); });

		GamePanel = GameBox;

		// ---- Slider & toggle rows
		auto BuildSliderRow = [&](
			const TSharedRef<SVerticalBox>& Parent,
			TArray<TSharedPtr<SInkSurface>>& RowList,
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
			TSharedRef<SWidget> Control = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					MakeStepButton(-1, OnStep)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBox)
					.WidthOverride(222.0f)
					[
						SAssignNew(OutSlider, SInkSlider)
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
				[
					MakeStepButton(+1, OnStep)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(10.0f, 0.0f, 0.0f, 0.0f))
				[
					SAssignNew(OutValueText, STextBlock)
					.Font(Style.FontBodyBold)
					.ColorAndOpacity(P.Ivory)
				];
			AddSettingRow(Parent, RowList, MakeText(Title, Style.FontBodyBold, P.Ivory), MakeText(Subtitle, Style.FontMicro, P.IvoryMuted), Control);
		};

		auto BuildToggleRow = [&](
			const TSharedRef<SVerticalBox>& Parent,
			TArray<TSharedPtr<SInkSurface>>& RowList,
			const TCHAR* Title,
			const TCHAR* Subtitle,
			TSharedPtr<STextBlock>* OutSubtitleText,
			FToggle& OutToggle,
			int32 GameplayRowIdx)
		{
			TSharedRef<STextBlock> SubTxt = MakeText(Subtitle, Style.FontMicro, P.IvoryMuted);
			TSharedRef<SWidget> Control = SNew(SInkButton)
				.Padding(FMargin(8.0f, 6.0f, 26.0f, 6.0f))
				.HAlign(HAlign_Left)
				.bRule(false)
				.OnClicked_Lambda([this, GameplayRowIdx]()
				{
					if (Owner) Owner->OnToggleGameplayBool(GameplayRowIdx);
					return FReply::Handled();
				})
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(0.0f, 0.0f, 12.0f, 0.0f))
					[
						SAssignNew(OutToggle.Mark, SInkMark)
						.Mark(EInkMark::ReceiverOpen)
						.Size(FVector2D(16.0, 16.0))
						.Color(P.IvoryMuted)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SBox)
						.MinDesiredWidth(34.0f)
						[
							SAssignNew(OutToggle.Text, STextBlock)
							.Font(Style.FontBodyBold)
							.ColorAndOpacity(P.Ivory)
						]
					]
				];
			if (OutSubtitleText)
			{
				*OutSubtitleText = SubTxt;
			}
			AddSettingRow(Parent, RowList, MakeText(Title, Style.FontBodyBold, P.Ivory), SubTxt, Control);
		};

		// ---- Tab 1: GAMEPLAY & HUD (8 rows)
		TSharedRef<SVerticalBox> GameplayBox = SNew(SVerticalBox);
		GameplayRowBorders.Empty();

		GameplayBox->AddSlot().AutoHeight()[ MakeSectionLabel(TEXT("Camera & Comfort"), 0.0f) ];
		BuildSliderRow(
			GameplayBox, GameplayRowBorders,
			TEXT("Mouse Sensitivity"), TEXT("Camera orbit and aim speed"),
			CalyxDesktopUI::SensitivityMin, CalyxDesktopUI::SensitivityMax, CalyxDesktopUI::SensitivityStep,
			SensitivitySlider, SensitivityValueText,
			[this](float Val, bool bCommit) { if (Owner) Owner->OnSensitivityChanged(Val, bCommit); },
			[this](int32 Dir) { if (Owner) Owner->OnSensitivityChanged(Owner->Owner.Prefs.Sensitivity + float(Dir) * CalyxDesktopUI::SensitivityStep, true); });

		BuildToggleRow(GameplayBox, GameplayRowBorders, TEXT("Invert Look Y"), TEXT("Flip vertical mouse camera movement"), nullptr, InvertYToggle, 1);
		BuildToggleRow(GameplayBox, GameplayRowBorders, TEXT("Reduce Camera Shake"), TEXT("Soften impacts and boss shockwaves"), nullptr, ReduceShakeToggle, 2);

		GameplayBox->AddSlot().AutoHeight()[ MakeSectionLabel(TEXT("Heads-Up Display"), 12.0f) ];
		BuildToggleRow(GameplayBox, GameplayRowBorders, TEXT("Floating Damage Numbers"), TEXT("Show hit, critical and block numbers"), nullptr, NumbersToggle, 3);
		BuildToggleRow(GameplayBox, GameplayRowBorders, TEXT("Overhead Nameplates"), TEXT("Show teammate and enemy names"), &NameplatesSubText, NameplatesToggle, 4);
		BuildToggleRow(GameplayBox, GameplayRowBorders, TEXT("Compass"), TEXT("Show your heading and waypoints"), nullptr, CompassToggle, 5);
		BuildToggleRow(GameplayBox, GameplayRowBorders, TEXT("Combat Log"), TEXT("Show recent combat events"), nullptr, CombatLogToggle, 6);

		BuildSliderRow(
			GameplayBox, GameplayRowBorders,
			TEXT("HUD & Menu Scale"), TEXT("Fits itself to small windows"),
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
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
			[
				SAssignNew(DisplayStatusBorder, SInkSurface)
				.Kind(EInkSurface::None)
				.Padding(FMargin(22.0f, 8.0f, 16.0f, 9.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SAssignNew(DisplayActiveSummaryText, STextBlock)
						.Font(Style.FontBodyBold)
						.ColorAndOpacity(P.Ivory)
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

		auto MakeChoiceStrip = [&](TConstArrayView<const TCHAR*> Labels, TArray<TSharedPtr<SInkButton>>& OutButtons, TArray<TSharedPtr<STextBlock>>& OutTexts, TFunction<void(int32)> OnPick) -> TSharedRef<SWidget>
		{
			TSharedRef<SHorizontalBox> Strip = SNew(SHorizontalBox);
			OutButtons.Empty();
			OutTexts.Empty();
			for (int32 i = 0; i < Labels.Num(); ++i)
			{
				TSharedPtr<SInkButton> Btn;
				TSharedPtr<STextBlock> Txt;
				Strip->AddSlot()
					.AutoWidth()
					.Padding(FMargin(i == 0 ? 0.0f : 6.0f, 0.0f, 0.0f, 0.0f))
					[
						MakeTextButton(&Btn, &Txt, Labels[i], P.Gold, P.IvorySoft, [OnPick, i]() { OnPick(i); })
					];
				OutButtons.Add(Btn);
				OutTexts.Add(Txt);
			}
			return Strip;
		};

		// Row 0: Display Mode (Windowed / Borderless / Exclusive)
		{
			static const TCHAR* ModeLabels[3] = { TEXT("Windowed"), TEXT("Borderless"), TEXT("Exclusive") };
			AddSettingRow(DisplayBox, DisplayRowBorders,
				MakeText(TEXT("Display Mode"), Style.FontBodyBold, P.Ivory),
				MakeText(TEXT("A window, borderless or exclusive fullscreen"), Style.FontMicro, P.IvoryMuted),
				MakeChoiceStrip(MakeArrayView(ModeLabels), DisplayModeButtons, DisplayModeTexts, [this](int32 Mode) { if (Owner) Owner->OnDisplayModePicked(Mode); }));
		}

		// Row 1: Resolution stepper
		{
			auto OnStep = [this](int32 Dir) { if (Owner) Owner->OnResolutionStep(Dir); };
			TSharedRef<SWidget> Stepper = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					MakeStepButton(-1, OnStep)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBox)
					.MinDesiredWidth(132.0f)
					.HAlign(HAlign_Center)
					[
						SAssignNew(ResolutionValueText, STextBlock)
						.Font(Style.FontBodyBold)
						.ColorAndOpacity(P.Ivory)
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					MakeStepButton(+1, OnStep)
				];
			ResolutionSubText = MakeText(TEXT("Available desktop resolutions for this monitor"), Style.FontMicro, P.IvoryMuted);
			AddSettingRow(DisplayBox, DisplayRowBorders, MakeText(TEXT("Resolution"), Style.FontBodyBold, P.Ivory), ResolutionSubText, Stepper);
		}

		// Row 2: Graphics Preset (Low / Medium / High / Epic)
		{
			static const TCHAR* QualityLabels[4] = { TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Epic") };
			AddSettingRow(DisplayBox, DisplayRowBorders,
				MakeText(TEXT("Graphics Preset"), Style.FontBodyBold, P.Ivory),
				MakeText(TEXT("Shadows, global light, foliage and post-processing"), Style.FontMicro, P.IvoryMuted),
				MakeChoiceStrip(MakeArrayView(QualityLabels), DisplayQualityButtons, DisplayQualityTexts, [this](int32 Quality) { if (Owner) Owner->OnQualityPicked(Quality); }));
		}

		// Row 3: Frame Limit (Off / 30 / 60 / 120 / three under the display's refresh)
		{
			static const TCHAR* CapLabels[UE_ARRAY_COUNT(CalyxDesktopUI::FrameCaps)] = { TEXT("Off"), TEXT("30"), TEXT("60"), TEXT("120"), TEXT("Display") };
			FrameCapSubText = MakeText(TEXT("Frames a second"), Style.FontMicro, P.IvoryMuted);
			AddSettingRow(DisplayBox, DisplayRowBorders,
				MakeText(TEXT("Frame Limit"), Style.FontBodyBold, P.Ivory),
				FrameCapSubText,
				MakeChoiceStrip(MakeArrayView(CapLabels), FrameCapButtons, FrameCapTexts, [this](int32 Index) { if (Owner) Owner->OnFrameCapPicked(Index); }));
		}

		for (int32 c = 0; c < FrameCapButtons.Num(); ++c) FrameCapButtons[c]->SetTag(FName(TEXT("FrameCap"), c + 1));

		// Row 4: Apply Display Settings
		AddSettingRow(DisplayBox, DisplayRowBorders,
			MakeText(TEXT("Apply Display Settings"), Style.FontBodyBold, P.Ivory),
			MakeText(TEXT("Reverts after 15 seconds unless you keep the change"), Style.FontMicro, P.IvoryMuted),
			MakeTextButton(&DisplayApplyBtn, &DisplayApplyText, TEXT("Apply Changes"), P.Gold, P.GoldBright, [this]() { if (Owner) Owner->OnApplyDisplayClicked(); }),
			7.0f, 12.0f);

		// Row 5: Quick Enter / Exit Fullscreen
		DisplayFullscreenRowTitle = MakeText(TEXT("Enter Fullscreen"), Style.FontBodyBold, P.Ivory);
		AddSettingRow(DisplayBox, DisplayRowBorders,
			DisplayFullscreenRowTitle.ToSharedRef(),
			MakeText(TEXT("Alt+Enter or F11 from anywhere, with the same 15-second revert"), Style.FontMicro, P.IvoryMuted),
			MakeTextButton(nullptr, &DisplayFullscreenBtnText, TEXT("Enter Fullscreen"), P.Gold, P.IvorySoft, [this]() { if (Owner) Owner->OnToggleFullscreenClicked(true); }));

		DisplayPanel = DisplayBox;

		// ---- Tab 3: AUDIO (3 rows)
		TSharedRef<SVerticalBox> AudioBox = SNew(SVerticalBox);
		AudioRowBorders.Empty();

		BuildSliderRow(
			AudioBox, AudioRowBorders,
			TEXT("Master Volume"), TEXT("Everything you hear"),
			CalyxDesktopUI::VolumeMin, CalyxDesktopUI::VolumeMax, CalyxDesktopUI::VolumeStep,
			MasterSlider, MasterValueText,
			[this](float Val, bool bCommit) { if (Owner) Owner->OnMasterVolumeChanged(Val, bCommit); },
			[this](int32 Dir) { if (Owner) Owner->OnMasterVolumeChanged(Owner->Owner.Prefs.Master + float(Dir) * CalyxDesktopUI::VolumeStep, true); });

		BuildSliderRow(
			AudioBox, AudioRowBorders,
			TEXT("Effects Volume"), TEXT("Footsteps, strikes, machine warnings and impacts"),
			CalyxDesktopUI::VolumeMin, CalyxDesktopUI::VolumeMax, CalyxDesktopUI::VolumeStep,
			EffectsSlider, EffectsValueText,
			[this](float Val, bool bCommit) { if (Owner) Owner->OnEffectsVolumeChanged(Val, bCommit); },
			[this](int32 Dir) { if (Owner) Owner->OnEffectsVolumeChanged(Owner->Owner.Prefs.Effects + float(Dir) * CalyxDesktopUI::VolumeStep, true); });

		BuildSliderRow(
			AudioBox, AudioRowBorders,
			TEXT("Ambience Volume"), TEXT("Valley wind, forest and Foundry atmosphere"),
			CalyxDesktopUI::VolumeMin, CalyxDesktopUI::VolumeMax, CalyxDesktopUI::VolumeStep,
			AmbienceSlider, AmbienceValueText,
			[this](float Val, bool bCommit) { if (Owner) Owner->OnAmbienceVolumeChanged(Val, bCommit); },
			[this](int32 Dir) { if (Owner) Owner->OnAmbienceVolumeChanged(Owner->Owner.Prefs.Ambience + float(Dir) * CalyxDesktopUI::VolumeStep, true); });

		AudioBox->AddSlot()
			.AutoHeight()
			.Padding(FMargin(22.0f, 16.0f, 16.0f, 0.0f))
			[
				SNew(STextBlock)
				.Text(FText::FromString(TEXT("Audio pauses while Calyx is unfocused and resumes when you click back into the window.")))
				.Font(Style.FontSmall)
				.ColorAndOpacity(P.IvoryMuted)
				.AutoWrapText(true)
			];

		AudioPanel = AudioBox;

		// ---- Tab 4: KEYBINDS (every action + Reset Keybinds row)
		TSharedRef<SVerticalBox> KeybindsBox = SNew(SVerticalBox);
		KeybindRowBorders.Empty();
		KeybindButtons.Empty();
		KeybindKeyTexts.Empty();

		KeybindsBox->AddSlot()
			.AutoHeight()
			.Padding(FMargin(22.0f, 0.0f, 16.0f, 10.0f))
			[
				SNew(STextBlock)
				.Text(FText::FromString(TEXT("Click a binding or press Enter, then press a key or mouse button. A key already in use swaps places.")))
				.Font(Style.FontSmall)
				.ColorAndOpacity(P.IvoryMuted)
				.AutoWrapText(true)
			];

		for (int32 i = 0; i < CalyxDesktopUI::KeybindActionCount; ++i)
		{
			if (i == int32(ECalBind::Forward))
			{
				KeybindsBox->AddSlot().AutoHeight()[ MakeSectionLabel(TEXT("Movement"), 0.0f) ];
			}
			else if (i == int32(ECalBind::Primary))
			{
				KeybindsBox->AddSlot().AutoHeight()[ MakeSectionLabel(TEXT("Combat & Skills"), 14.0f) ];
			}
			else if (i == int32(ECalBind::Interact))
			{
				KeybindsBox->AddSlot().AutoHeight()[ MakeSectionLabel(TEXT("World & Panels"), 14.0f) ];
			}

			const ECalBind Action = static_cast<ECalBind>(i);
			TSharedPtr<SInkButton> BindBtn;
			TSharedPtr<STextBlock> BindKeyText;
			TSharedRef<SWidget> Control = SAssignNew(BindBtn, SInkButton)
				.Padding(FMargin(8.0f, 4.0f, 14.0f, 5.0f))
				.HAlign(HAlign_Left)
				.OnClicked_Lambda([this, Action]()
				{
					if (Owner) Owner->OnKeybindRowClicked(Action);
					return FReply::Handled();
				})
				[
					SNew(SBox)
					.MinDesiredWidth(148.0f)
					[
						SAssignNew(BindKeyText, STextBlock)
						.Font(Style.FontBodyBold)
						.ColorAndOpacity(P.Ivory)
					]
				];
			AddSettingRow(KeybindsBox, KeybindRowBorders,
				MakeText(CalyxDesktopUI::SafeText(FCalPreferences::Label(Action)), Style.FontBody, P.Ivory),
				nullptr, Control, 3.0f);
			KeybindButtons.Add(BindBtn);
			KeybindKeyTexts.Add(BindKeyText);
		}

		// Last row: Reset Keybinds to Defaults
		AddSettingRow(KeybindsBox, KeybindRowBorders,
			MakeText(TEXT("Restore Default Keybinds"), Style.FontBodyBold, P.Ivory),
			nullptr,
			MakeTextButton(nullptr, nullptr, TEXT("Reset Keybinds"), P.Gold, P.GoldBright, [this]() { if (Owner) Owner->OnResetKeybindsClicked(); }),
			6.0f, 14.0f);

		KeybindsPanel = KeybindsBox;

		// ---- Confirmation strips share one layout
		auto MakeConfirmStrip = [&](TSharedPtr<SInkSurface>& OutStrip, EInkSurface Kind, const TCHAR* Question, const TSharedRef<SWidget>& Cancel, const TSharedRef<SWidget>& Confirm) -> TSharedRef<SWidget>
		{
			return SAssignNew(OutStrip, SInkSurface)
				.Kind(Kind)
				.Padding(FMargin(22.0f, 9.0f, 12.0f, 9.0f))
				.Visibility(EVisibility::Collapsed)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::FromString(Question))
						.Font(Style.FontBodyBold)
						.ColorAndOpacity(P.Ivory)
						.AutoWrapText(true)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(12.0f, 0.0f, 8.0f, 0.0f))
					[
						Cancel
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						Confirm
					]
				];
		};
		const FMargin StripPad(0.0f, 0.0f, 0.0f, 8.0f);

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

					// Umber shade behind the column, lifting to leave the far side of the live world clear
					+ SOverlay::Slot()
					[
						SNew(SCalyxDesktopBackdropCatcher)
						[
							SAssignNew(MenuVeil, SInkVeil)
							.bMenu(true)
						]
					]

					+ SOverlay::Slot()
					.HAlign(HAlign_Left)
					.VAlign(VAlign_Center)
					[
						// Empty space in the column falls through to the backdrop catcher, never to the game.
						SAssignNew(CardPlaceBox, SBox)
						.Visibility(EVisibility::SelfHitTestInvisible)
						[
							SAssignNew(CardSizeBox, SBox)
							.Visibility(EVisibility::SelfHitTestInvisible)
							.WidthOverride(CalyxDesktopUI::CardWidth)
							.HeightOverride(CalyxDesktopUI::CardDefaultMaxHeight)
							[
								SNew(SVerticalBox)

								// Header
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(8.0f, 0.0f, 8.0f, 10.0f))
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(FMargin(0.0f, 0.0f, 14.0f, 0.0f))
									[
										SNew(SInkMark)
										.Mark(EInkMark::Compass)
										.Size(FVector2D(46.0, 46.0))
										.Color(P.Gold)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										MakeText(TEXT("Calyx"), Style.FontHero, P.Ivory)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(FMargin(22.0f, 8.0f, 7.0f, 0.0f))
									[
										SAssignNew(WorldStatusMark, SInkMark)
										.Mark(EInkMark::Receiver)
										.Size(FVector2D(12.0, 12.0))
										.Color(P.Verdigris)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(FMargin(0.0f, 8.0f, 0.0f, 0.0f))
									[
										SAssignNew(WorldStatusBadgeText, STextBlock)
										.Text(FText::FromString(TEXT("World live")))
										.Font(Style.FontSmall)
										.ColorAndOpacity(P.Verdigris)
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
										MakeTextButton(nullptr, nullptr, TEXT("Esc  Return"), P.Gold, P.IvorySoft, [this]() { if (Owner) Owner->OnReturnClicked(); })
									]
								]

								// Tab strip over one long needle rule
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
								[
									TabStrip
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
								[
									SNew(SInkMark)
									.Mark(EInkMark::Hair)
									.Size(FVector2D(10.0, 4.0))
									.Color(CalyxInk::WithAlpha(P.Ivory, 0.34f))
								]

								// Feedback
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(StripPad)
								[
									SAssignNew(FeedbackBorder, SInkSurface)
									.Kind(EInkSurface::NoticeInfo)
									.Padding(FMargin(22.0f, 6.0f, 8.0f, 6.0f))
									.Visibility(EVisibility::Collapsed)
									[
										SNew(SHorizontalBox)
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
											SNew(SInkButton)
											.Padding(FMargin(9.0f, 8.0f))
											.bRule(false)
											.OnClicked_Lambda([this]()
											{
												if (Owner) Owner->OnDismissFeedbackClicked();
												return FReply::Handled();
											})
											[
												SNew(SInkMark)
												.Mark(EInkMark::Cross)
												.Size(FVector2D(9.0, 9.0))
												.Color(P.IvorySoft)
											]
										]
									]
								]

								// Scrollable body
								+ SVerticalBox::Slot()
								.FillHeight(1.0f)
								.Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
								[
									SAssignNew(BodyScrollBox, SScrollBox)
									.Style(&Style.ScrollBoxStyle)
									.ScrollBarStyle(&Style.ScrollBarStyle)
									.ScrollBarThickness(FVector2f(4.0f, 4.0f))
									.ScrollBarPadding(FMargin(6.0f, 0.0f, 0.0f, 0.0f))
									.ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
									+ SScrollBox::Slot()[ GamePanel.ToSharedRef() ]
									+ SScrollBox::Slot()[ GameplayPanel.ToSharedRef() ]
									+ SScrollBox::Slot()[ DisplayPanel.ToSharedRef() ]
									+ SScrollBox::Slot()[ AudioPanel.ToSharedRef() ]
									+ SScrollBox::Slot()[ KeybindsPanel.ToSharedRef() ]
								]

								// Keybind capture prompt
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(StripPad)
								[
									SAssignNew(CaptureBannerBorder, SInkSurface)
									.Kind(EInkSurface::NoticeWarn)
									.Padding(FMargin(22.0f, 10.0f, 16.0f, 10.0f))
									.Visibility(EVisibility::Collapsed)
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.VAlign(VAlign_Center)
										[
											SAssignNew(CaptureBannerText, STextBlock)
											.Font(Style.FontBodyBold)
											.ColorAndOpacity(P.GoldBright)
											.AutoWrapText(true)
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.VAlign(VAlign_Center)
										.Padding(FMargin(12.0f, 0.0f, 0.0f, 0.0f))
										[
											MakeText(TEXT("Esc cancels"), Style.FontSmall, P.IvorySoft)
										]
									]
								]

								// Exit confirmation
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(StripPad)
								[
									MakeConfirmStrip(ExitConfirmBorder, EInkSurface::NoticeError,
										TEXT("Leave Calyx now? Your preferences are saved."),
										MakeTextButton(&ExitCancelBtn, nullptr, TEXT("Esc  Stay"), P.Gold, P.Ivory, [this]() { if (Owner) Owner->OnCancelExitClicked(); }),
										MakeTextButton(&ExitConfirmBtn, nullptr, TEXT("Exit Game"), P.Ember, P.EmberBright, [this]() { if (Owner) Owner->OnConfirmExitClicked(); }))
								]

								// Defaults confirmation
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(StripPad)
								[
									MakeConfirmStrip(DefaultsConfirmBorder, EInkSurface::NoticeWarn,
										TEXT("Restore all preferences and keybinds to defaults?"),
										MakeTextButton(&DefaultsCancelBtn, nullptr, TEXT("Esc  Cancel"), P.Gold, P.Ivory, [this]() { if (Owner) Owner->OnCancelDefaultsClicked(); }),
										MakeTextButton(&DefaultsConfirmBtn, nullptr, TEXT("Restore Defaults"), P.Gold, P.GoldBright, [this]() { if (Owner) Owner->OnConfirmDefaultsClicked(); }))
								]

								// Footer
								+ SVerticalBox::Slot()
								.AutoHeight()
								[
									SNew(SInkMark)
									.Mark(EInkMark::Hair)
									.Size(FVector2D(10.0, 4.0))
									.Color(CalyxInk::WithAlpha(P.Ivory, 0.22f))
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(22.0f, 6.0f, 8.0f, 0.0f))
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.FillWidth(1.0f)
									.VAlign(VAlign_Center)
									[
										SAssignNew(FooterHintText, STextBlock)
										.Font(Style.FontMicro)
										.ColorAndOpacity(P.IvoryMuted)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(FMargin(12.0f, 0.0f, 0.0f, 0.0f))
									[
										MakeTextButton(nullptr, nullptr, TEXT("Restore Defaults"), P.Gold, P.IvorySoft, [this]() { if (Owner) Owner->OnRequestDefaultsClicked(); })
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
							SNew(SInkVeil)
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
							SNew(SInkSurface)
							.Kind(EInkSurface::Band)
							.Padding(FMargin(16.0f, 14.0f))
							[
								SNew(SVerticalBox)
								+ SVerticalBox::Slot()
								.AutoHeight()
								.HAlign(HAlign_Center)
								[
									MakeText(TEXT("Keep These Display Settings?"), Style.FontTitle, P.Ivory)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(0.0f, 4.0f, 0.0f, 8.0f))
								[
									SNew(SInkMark)
									.Mark(EInkMark::Rule)
									.Size(FVector2D(10.0, 14.0))
									.Color(P.Gold)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								[
									SAssignNew(DisplayConfirmSummaryText, STextBlock)
									.Font(Style.FontBodyBold)
									.ColorAndOpacity(P.Ivory)
									.Justification(ETextJustify::Center)
									.AutoWrapText(true)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(0.0f, 4.0f, 0.0f, 10.0f))
								[
									SAssignNew(DisplayConfirmCountdownText, STextBlock)
									.Font(Style.FontSmall)
									.ColorAndOpacity(P.GoldBright)
									.Justification(ETextJustify::Center)
									.AutoWrapText(true)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.HAlign(HAlign_Center)
								.Padding(FMargin(0.0f, 0.0f, 0.0f, 14.0f))
								[
									SNew(SOverlay)
									+ SOverlay::Slot()
									[
										SNew(SInkMark)
										.Mark(EInkMark::Hair)
										.Size(FVector2D(CalyxDesktopUI::CountdownWidth, 8.0))
										.Color(CalyxInk::WithAlpha(P.Ivory, 0.34f))
									]
									+ SOverlay::Slot()
									.HAlign(HAlign_Left)
									[
										SAssignNew(DisplayConfirmBarFillBox, SBox)
										.WidthOverride(CalyxDesktopUI::CountdownWidth)
										[
											SNew(SInkMark)
											.Mark(EInkMark::Meter)
											.Size(FVector2D(1.0, 8.0))
											.Color(P.Gold)
										]
									]
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.HAlign(HAlign_Center)
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.Padding(FMargin(0.0f, 0.0f, 20.0f, 0.0f))
									[
										MakeTextButton(nullptr, nullptr, TEXT("Enter  Keep Changes"), P.Gold, P.GoldBright, [this]() { if (Owner) Owner->OnConfirmDisplayClicked(); })
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									[
										MakeTextButton(nullptr, nullptr, TEXT("Esc  Revert Now"), P.Gold, P.IvorySoft, [this]() { if (Owner) Owner->OnRevertDisplayClicked(); })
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
							SNew(SOverlay)
							+ SOverlay::Slot()
							[
								SNew(SInkVeil)
							]
							+ SOverlay::Slot()
							.HAlign(HAlign_Center)
							.VAlign(VAlign_Center)
							[
								SNew(SBox)
								.WidthOverride(CalyxDesktopUI::ResumeCardWidth)
								[
									SNew(SInkSurface)
									.Kind(EInkSurface::Band)
									.Padding(FMargin(18.0f, 14.0f))
									[
										SNew(SVerticalBox)
										+ SVerticalBox::Slot()
										.AutoHeight()
										.HAlign(HAlign_Center)
										[
											MakeText(TEXT("Audio paused"), Style.FontSmall, P.IvoryMuted)
										]
										+ SVerticalBox::Slot()
										.AutoHeight()
										.HAlign(HAlign_Center)
										.Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
										[
											MakeText(TEXT("Click to Resume"), Style.FontHero, P.Ivory)
										]
										+ SVerticalBox::Slot()
										.AutoHeight()
										.Padding(FMargin(0.0f, 4.0f, 0.0f, 10.0f))
										[
											SNew(SInkMark)
											.Mark(EInkMark::Rule)
											.Size(FVector2D(10.0, 14.0))
											.Color(P.Gold)
										]
										+ SVerticalBox::Slot()
										.AutoHeight()
										.Padding(FMargin(0.0f, 0.0f, 0.0f, 14.0f))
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
											.Padding(FMargin(0.0f, 0.0f, 20.0f, 0.0f))
											[
												SNew(SInkButton)
												.ClickMethod(EButtonClickMethod::MouseDown)
												.OnClicked_Lambda([this]()
												{
													if (Owner) Owner->OnResumeLeftClicked();
													return FReply::Handled();
												})
												[
													MakeText(TEXT("Resume"), Style.FontLabel, P.GoldBright)
												]
											]
											+ SHorizontalBox::Slot()
											.AutoWidth()
											[
												SAssignNew(ResumeOpenMenuBtn, SInkButton)
												.ClickMethod(EButtonClickMethod::MouseDown)
												.OnClicked_Lambda([this]()
												{
													if (Owner) Owner->OnResumeOpenMenuClicked();
													return FReply::Handled();
												})
												[
													MakeText(TEXT("Open Menu"), Style.FontLabel, P.IvorySoft)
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
			DisplayConfirmBarFillBox->SetWidthOverride(CalyxDesktopUI::CountdownWidth * Alpha);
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
		Key.CurCap = State.CurrentScreen.FrameCap;
		Key.DraftCap = State.DraftScreen.FrameCap;
		Key.PendingCap = State.PendingScreen.FrameCap;
		Key.ResolutionIndex = State.FindResolutionIndex(State.DraftScreen.Resolution);
		Key.ResolutionCount = State.ResolutionChoices.Num();
		Key.DisplayConfirmWholeSeconds = State.bDisplayConfirmPending
			? FMath::Max(1, FMath::CeilToInt(State.DisplayConfirmRemaining))
			: 0;
		Key.CardMaxHeightPx = FMath::RoundToInt(State.CachedCardMaxHeight);
		Key.CardLeftPx = FMath::RoundToInt(State.CachedCardLeft);

		if (LastSyncKey == Key)
		{
			return;
		}
		LastSyncKey = Key;

		const CalyxInk::FPalette& P = Style.Colors;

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

		// Fixed height, so the header and footer hold still while pages change length.
		CardSizeBox->SetHeightOverride(State.CachedCardMaxHeight);
		CardPlaceBox->SetPadding(FMargin(State.CachedCardLeft, 0.0f, 0.0f, 0.0f));
		MenuVeil->SetEdge(State.CachedCardLeft + CalyxDesktopUI::CardWidth);

		// Header status
		const FLinearColor StatusColor = Key.bSimulatedScreen ? P.GoldBright : P.Verdigris;
		WorldStatusMark->SetColor(StatusColor);
		WorldStatusBadgeText->SetText(FText::FromString(Key.bSimulatedScreen ? TEXT("Simulated display") : TEXT("World live")));
		WorldStatusBadgeText->SetColorAndOpacity(StatusColor);

		// Tabs
		for (int32 i = 0; i < TabButtons.Num(); ++i)
		{
			const bool bActive = (i == int32(Key.ActiveTab));
			TabButtons[i]->SetSelected(bActive);
			TabTexts[i]->SetColorAndOpacity(bActive ? P.GoldBright : P.IvorySoft);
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
				FeedbackBorder->SetKind(EInkSurface::NoticeError);
				FeedbackBodyText->SetColorAndOpacity(P.EmberBright);
				break;
			case CalyxDesktopUI::EFeedbackTone::Warn:
				FeedbackBorder->SetKind(EInkSurface::NoticeWarn);
				FeedbackBodyText->SetColorAndOpacity(P.GoldBright);
				break;
			default:
				FeedbackBorder->SetKind(EInkSurface::NoticeInfo);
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
			ExitCancelBtn->SetSelected(Key.ConfirmButtonFocus == 0);
			ExitConfirmBtn->SetSelected(Key.ConfirmButtonFocus == 1);
		}

		DefaultsConfirmBorder->SetVisibility(Key.bDefaultsConfirmOpen ? EVisibility::Visible : EVisibility::Collapsed);
		if (Key.bDefaultsConfirmOpen)
		{
			DefaultsCancelBtn->SetSelected(Key.ConfirmButtonFocus == 0);
			DefaultsConfirmBtn->SetSelected(Key.ConfirmButtonFocus == 1);
		}

		// Sync active tab content
		const bool bWindowed = (State.CurrentScreen.Mode == 0);
		if (Key.ActiveTab == CalyxDesktopUI::EDesktopTab::Game)
		{
			GameRowTitles[1]->SetText(FText::FromString(bWindowed ? TEXT("Enter Fullscreen") : TEXT("Exit Fullscreen")));
			GameRowMetaTexts[1]->SetText(FText::FromString(FString::Printf(
				TEXT("%s  \u00B7  Alt+Enter"),
				CalyxDesktopUI::ScreenModeName(State.CurrentScreen.Mode))));
			GameRowMetaTexts[3]->SetText(FText::FromString(CalyxDesktopUI::FormatScreenSummary(State.CurrentScreen)));
			GameRowMetaTexts[4]->SetText(FText::FromString(FString::Printf(
				TEXT("Master %s  \u00B7  Effects %s  \u00B7  Ambience %s"),
				*CalyxDesktopUI::FormatPercent(Prefs.Master, true),
				*CalyxDesktopUI::FormatPercent(Prefs.Effects, true),
				*CalyxDesktopUI::FormatPercent(Prefs.Ambience, true))));
			for (int32 i = 0; i < GameRowBorders.Num(); ++i)
			{
				const bool bFocused = (i == Key.FocusedRow);
				const bool bExitRow = (i == CalyxDesktopUI::GameRowCount - 1);
				GameRowBorders[i]->SetKind(bFocused ? EInkSurface::RowFocus : EInkSurface::None);
				GameRowTitles[i]->SetColorAndOpacity(bFocused ? P.GoldBright : (bExitRow ? P.EmberBright : P.Ivory));
				GameRowMetaTexts[i]->SetColorAndOpacity(bFocused ? P.IvorySoft : P.IvoryMuted);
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

			auto SyncToggle = [&](FToggle& Toggle, bool bOn)
			{
				Toggle.Mark->Set(bOn ? EInkMark::Receiver : EInkMark::ReceiverOpen, bOn ? P.Verdigris : P.IvoryMuted);
				Toggle.Text->SetText(FText::FromString(bOn ? TEXT("On") : TEXT("Off")));
				Toggle.Text->SetColorAndOpacity(bOn ? P.Ivory : P.IvoryMuted);
			};

			SyncToggle(InvertYToggle, Prefs.bInvertY);
			SyncToggle(ReduceShakeToggle, Prefs.bReduceShake);
			SyncToggle(NumbersToggle, Prefs.bNumbers);
			SyncToggle(NameplatesToggle, Prefs.bNameplates);
			SyncToggle(CompassToggle, Prefs.bCompass);
			SyncToggle(CombatLogToggle, Prefs.bLog);

			NameplatesSubText->SetText(FText::FromString(FString::Printf(
				TEXT("Show teammate and enemy names. %s toggles them in play."),
				*Prefs.KeyLabel(ECalBind::Names))));

			for (int32 i = 0; i < GameplayRowBorders.Num(); ++i)
			{
				GameplayRowBorders[i]->SetKind(i == Key.FocusedRow ? EInkSurface::RowFocus : EInkSurface::Row);
			}
			FooterHintText->SetText(FText::FromString(TEXT("\u2191\u2193 setting  \u00B7  \u2190\u2192 or Enter change  \u00B7  Changes save automatically  \u00B7  Esc return")));
		}
		else if (Key.ActiveTab == CalyxDesktopUI::EDesktopTab::Display)
		{
			const bool bHasDraftDiff = !CalyxDesktopUI::ScreensEqual(State.CurrentScreen, State.DraftScreen);
			DisplayStatusBorder->SetKind(bHasDraftDiff ? EInkSurface::NoticeWarn : EInkSurface::None);
			DisplayActiveSummaryText->SetText(FText::FromString(FString::Printf(
				TEXT("Now using  %s"), *CalyxDesktopUI::FormatScreenSummary(State.CurrentScreen))));
			DisplayActiveSummaryText->SetColorAndOpacity(bHasDraftDiff ? P.GoldBright : P.Ivory);

			FString Note;
			if (bHasDraftDiff)
			{
				Note = FString::Printf(TEXT("Not applied yet: %s. Apply Changes to try it for 15 seconds."),
					*CalyxDesktopUI::FormatScreenSummary(State.DraftScreen));
			}
			else if (Key.bSimulatedScreen)
			{
				Note = TEXT("Offscreen check active. Display changes are simulated without altering Windows settings.");
			}
			else
			{
				Note = TEXT("Every change asks you to keep it within 15 seconds, so you can never be locked out.");
			}
			DisplayDraftNoteText->SetText(FText::FromString(Note));

			for (int32 m = 0; m < DisplayModeButtons.Num(); ++m)
			{
				const bool bPicked = (m == State.DraftScreen.Mode);
				DisplayModeButtons[m]->SetSelected(bPicked);
				DisplayModeTexts[m]->SetColorAndOpacity(bPicked ? P.GoldBright : P.IvorySoft);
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
				const bool bPicked = (q == State.DraftScreen.Quality);
				DisplayQualityButtons[q]->SetSelected(bPicked);
				DisplayQualityTexts[q]->SetColorAndOpacity(bPicked ? P.GoldBright : P.IvorySoft);
			}

			const bool bVSync = FCalScreen::VSync();
			const int32 DisplayCap = FCalScreen::DisplayCap();
			for (int32 c = 0; c < FrameCapButtons.Num(); ++c)
			{
				const int32 Cap = CalyxDesktopUI::FrameCaps[c];
				const bool bOffered = !bVSync && (Cap != FCalScreen::FollowDisplay || DisplayCap > 0);
				const bool bPicked = !bVSync && Cap == State.DraftScreen.FrameCap;
				FrameCapButtons[c]->SetEnabled(bOffered);
				FrameCapButtons[c]->SetSelected(bPicked);
				FrameCapTexts[c]->SetColorAndOpacity(bPicked ? P.GoldBright : bOffered ? P.IvorySoft : P.IvoryMuted);
				if (Cap == FCalScreen::FollowDisplay && DisplayCap > 0)
				{
					FrameCapTexts[c]->SetText(FText::FromString(FString::Printf(TEXT("Display \u00B7 %d"), DisplayCap)));
				}
			}
			FrameCapSubText->SetText(FText::FromString(bVSync
				? TEXT("Not used while VSync is on, which already holds your screen's rate")
				: TEXT("Frames a second. Display stays just under your screen's rate")));

			DisplayApplyBtn->SetEnabled(bHasDraftDiff);
			DisplayApplyBtn->SetSelected(bHasDraftDiff);
			DisplayApplyText->SetText(FText::FromString(bHasDraftDiff ? TEXT("Apply Changes") : TEXT("Applied")));
			DisplayApplyText->SetColorAndOpacity(bHasDraftDiff ? P.GoldBright : P.IvoryMuted);

			DisplayFullscreenRowTitle->SetText(FText::FromString(bWindowed ? TEXT("Enter Fullscreen") : TEXT("Exit Fullscreen")));
			DisplayFullscreenBtnText->SetText(FText::FromString(bWindowed ? TEXT("Enter Fullscreen") : TEXT("Exit Fullscreen")));

			for (int32 i = 0; i < DisplayRowBorders.Num(); ++i)
			{
				DisplayRowBorders[i]->SetKind(i == Key.FocusedRow ? EInkSurface::RowFocus : EInkSurface::Row);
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
				AudioRowBorders[i]->SetKind(i == Key.FocusedRow ? EInkSurface::RowFocus : EInkSurface::Row);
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

				KeybindRowBorders[i]->SetKind(bIsCapturingThis
					? EInkSurface::RowCapture
					: (bIsFocused ? EInkSurface::RowFocus : EInkSurface::Row));
				KeybindButtons[i]->SetSelected(bIsCapturingThis);
				KeybindKeyTexts[i]->SetText(FText::FromString(bIsCapturingThis
					? TEXT("Press a key...")
					: Prefs.KeyLabel(Action)));
				KeybindKeyTexts[i]->SetColorAndOpacity(bIsCapturingThis ? P.GoldBright : P.Ivory);
			}
			if (KeybindRowBorders.IsValidIndex(CalyxDesktopUI::KeybindActionCount))
			{
				const bool bResetFocused = (Key.FocusedRow == CalyxDesktopUI::KeybindActionCount);
				KeybindRowBorders[CalyxDesktopUI::KeybindActionCount]->SetKind(bResetFocused ? EInkSurface::RowFocus : EInkSurface::Row);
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

	// Main column
	TSharedPtr<SInkVeil> MenuVeil;
	TSharedPtr<SBox> CardPlaceBox;
	TSharedPtr<SBox> CardSizeBox;
	TSharedPtr<SInkMark> WorldStatusMark;
	TSharedPtr<STextBlock> WorldStatusBadgeText;
	TArray<TSharedPtr<SInkButton>> TabButtons;
	TArray<TSharedPtr<STextBlock>> TabTexts;
	TSharedPtr<SInkSurface> FeedbackBorder;
	TSharedPtr<STextBlock> FeedbackBodyText;
	TSharedPtr<SScrollBox> BodyScrollBox;
	TSharedPtr<SInkSurface> CaptureBannerBorder;
	TSharedPtr<STextBlock> CaptureBannerText;
	TSharedPtr<SInkSurface> ExitConfirmBorder;
	TSharedPtr<SInkButton> ExitCancelBtn;
	TSharedPtr<SInkButton> ExitConfirmBtn;
	TSharedPtr<SInkSurface> DefaultsConfirmBorder;
	TSharedPtr<SInkButton> DefaultsCancelBtn;
	TSharedPtr<SInkButton> DefaultsConfirmBtn;
	TSharedPtr<STextBlock> FooterHintText;

	// Tab panels
	TSharedPtr<SVerticalBox> GamePanel;
	TSharedPtr<SVerticalBox> GameplayPanel;
	TSharedPtr<SVerticalBox> DisplayPanel;
	TSharedPtr<SVerticalBox> AudioPanel;
	TSharedPtr<SVerticalBox> KeybindsPanel;

	// Game rows
	TArray<TSharedPtr<SInkSurface>> GameRowBorders;
	TArray<TSharedPtr<STextBlock>> GameRowTitles;
	TArray<TSharedPtr<STextBlock>> GameRowMetaTexts;

	// Gameplay rows
	TArray<TSharedPtr<SInkSurface>> GameplayRowBorders;
	TSharedPtr<SSlider> SensitivitySlider;
	TSharedPtr<STextBlock> SensitivityValueText;
	FToggle InvertYToggle;
	FToggle ReduceShakeToggle;
	FToggle NumbersToggle;
	FToggle NameplatesToggle;
	FToggle CompassToggle;
	FToggle CombatLogToggle;
	TSharedPtr<STextBlock> NameplatesSubText;
	TSharedPtr<SSlider> UiScaleSlider;
	TSharedPtr<STextBlock> UiScaleValueText;

	// Display rows
	TArray<TSharedPtr<SInkSurface>> DisplayRowBorders;
	TSharedPtr<SInkSurface> DisplayStatusBorder;
	TSharedPtr<STextBlock> DisplayActiveSummaryText;
	TSharedPtr<STextBlock> DisplayDraftNoteText;
	TArray<TSharedPtr<SInkButton>> DisplayModeButtons;
	TArray<TSharedPtr<STextBlock>> DisplayModeTexts;
	TSharedPtr<STextBlock> ResolutionSubText;
	TSharedPtr<STextBlock> ResolutionValueText;
	TArray<TSharedPtr<SInkButton>> DisplayQualityButtons;
	TArray<TSharedPtr<STextBlock>> DisplayQualityTexts;
	TArray<TSharedPtr<SInkButton>> FrameCapButtons;
	TArray<TSharedPtr<STextBlock>> FrameCapTexts;
	TSharedPtr<STextBlock> FrameCapSubText;
	TSharedPtr<SInkButton> DisplayApplyBtn;
	TSharedPtr<STextBlock> DisplayApplyText;
	TSharedPtr<STextBlock> DisplayFullscreenRowTitle;
	TSharedPtr<STextBlock> DisplayFullscreenBtnText;

	// Audio rows
	TArray<TSharedPtr<SInkSurface>> AudioRowBorders;
	TSharedPtr<SSlider> MasterSlider;
	TSharedPtr<STextBlock> MasterValueText;
	TSharedPtr<SSlider> EffectsSlider;
	TSharedPtr<STextBlock> EffectsValueText;
	TSharedPtr<SSlider> AmbienceSlider;
	TSharedPtr<STextBlock> AmbienceValueText;

	// Keybinds rows
	TArray<TSharedPtr<SInkSurface>> KeybindRowBorders;
	TArray<TSharedPtr<SInkButton>> KeybindButtons;
	TArray<TSharedPtr<STextBlock>> KeybindKeyTexts;

	// Display confirm modal
	TSharedPtr<STextBlock> DisplayConfirmSummaryText;
	TSharedPtr<STextBlock> DisplayConfirmCountdownText;
	TSharedPtr<SBox> DisplayConfirmBarFillBox;

	// Click-to-resume overlay
	TSharedPtr<STextBlock> ResumeBodyText;
	TSharedPtr<SInkButton> ResumeOpenMenuBtn;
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
	const float BaseScale = FMath::Clamp(FMath::Min(ScaleH, ScaleW), 0.74f, 1.45f);
	const float UserScale = FMath::Clamp(Owner.Prefs.Scale, CalyxDesktopUI::UiScaleMin, CalyxDesktopUI::UiScaleMax);
	float FinalScale = BaseScale * UserScale;

	// Ensure the menu column fits comfortably inside 960x540, 1280x720, and above without clipping.
	const float MaxFitScaleW = FMath::Max(0.50f, (float(Size.X) - 24.0f) / (CalyxDesktopUI::CardWidth + 24.0f));
	const float MaxFitScaleH = FMath::Max(0.50f, (float(Size.Y) - 24.0f) / 420.0f);
	FinalScale = FMath::Clamp(FMath::Min(FinalScale, FMath::Min(MaxFitScaleW, MaxFitScaleH)), 0.50f, 1.55f);

	const float EngineScale = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(int32(Size.X), int32(Size.Y)));
	CachedScale = FinalScale / FMath::Max(EngineScale, 0.1f);
	const float AvailLogicalHeight = (float(Size.Y) / FinalScale) - 48.0f;
	CachedCardMaxHeight = FMath::Clamp(AvailLogicalHeight, CalyxDesktopUI::CardMinMaxHeight, CalyxDesktopUI::CardDefaultMaxHeight);
	// Sit left of center so the world stays open on the right. Narrow windows give the margin back.
	CachedCardLeft = FMath::Clamp((float(Size.X) / FinalScale - CalyxDesktopUI::CardWidth) * 0.16f, 12.0f, 150.0f);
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
		else if (Row == 3)
		{
			StepFrameCap(Delta);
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
		else if (Row == 3) StepFrameCap(+1);
		else if (Row == 4) OnApplyDisplayClicked();
		else if (Row == 5) ToggleFullscreen(PC, bOtherPanel, true);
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

void FCalyxDesktop::FImpl::OnFrameCapPicked(int32 Index)
{
	if (FCalScreen::VSync() || Index < 0 || Index >= UE_ARRAY_COUNT(CalyxDesktopUI::FrameCaps)) return;
	DraftScreen.FrameCap = CalyxDesktopUI::FrameCaps[Index];
	MarkInputConsumedThisFrame();
	SyncOverlayIfAttached();
}

void FCalyxDesktop::FImpl::StepFrameCap(int32 Delta)
{
	// A screen that does not report its rate has no "Display" choice.
	const int32 Count = UE_ARRAY_COUNT(CalyxDesktopUI::FrameCaps) - (FCalScreen::DisplayCap() > 0 ? 0 : 1);
	int32 At = 0;
	for (int32 i = 0; i < Count; ++i)
	{
		if (CalyxDesktopUI::FrameCaps[i] == DraftScreen.FrameCap) At = i;
	}
	OnFrameCapPicked((At + Delta + Count) % Count);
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
