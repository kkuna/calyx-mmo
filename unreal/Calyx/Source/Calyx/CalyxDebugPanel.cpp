#include "CalyxDebugPanel.h"
#include "BellowBull.h"
#include "CalyxCharacter.h"
#include "CalyxDebugComponent.h"
#include "CalyxDesktopWidgets.inl"
#include "CalyxMachineLevels.h"
#include "CalyxPreferences.h"
#include "CalyxWorld.h"
#include "Engine/GameViewportClient.h"
#include "Engine/UserInterfaceSettings.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "HAL/PlatformApplicationMisc.h"
#include "ReachMachine.h"
#include "ScrapHound.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
constexpr int32 OverlayZOrder = 32; // over chat (20) and the gear sheet (25), under the pause menu (40)
constexpr float PanelWidth = 620.f;
constexpr double LabelRangeCm = 15000.0;

FLinearColor Shade() { return CalyxInk::Colors().Shadow; }

TSharedRef<STextBlock> Words(const FString& Text, const FSlateFontInfo& Font, const FLinearColor& Color)
{
	return SNew(STextBlock).Text(FText::FromString(Text)).Font(Font).ColorAndOpacity(Color).ShadowColorAndOpacity(Shade()).ShadowOffset(FVector2D(0, 1));
}

/** Level, health and state above each machine. Everything it shows is replicated already, so it asks the server for nothing. */
class SDebugLabels final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SDebugLabels) { _Visibility = EVisibility::HitTestInvisible; }
	SLATE_END_ARGS()
	void Construct(const FArguments&) { SetCanTick(false); }

	struct FLabel
	{
		FVector2D Pixel;
		FString Name, State;
		float Health = 0.f;
		float Nearness = 1.f;
	};
	void Show(TArray<FLabel>&& Now)
	{
		if (Now.IsEmpty() && Labels.IsEmpty()) return;
		Labels = MoveTemp(Now);
		Labels.Sort([](const FLabel& A, const FLabel& B) { return A.Pixel.Y > B.Pixel.Y; });
		Invalidate(EInvalidateWidgetReason::Paint);
	}
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override
	{
		const CalyxInk::FPalette& P = CalyxInk::Colors();
		const CalyxInk::FPen Pen(Out, Geometry, Style, true);
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		const FSlateFontInfo Big = CalyxTypeface::Body(14, true), Small = CalyxTypeface::Body(13);
		TArray<FSlateRect, TInlineAllocator<24>> Taken;
		for (const FLabel& It : Labels)
		{
			const FVector2f At = FVector2f(It.Pixel / FMath::Max(.1f, Geometry.Scale)) - FVector2f(0.f, 44.f); // clear of the plate the game itself puts there
			const FVector2f A(Measure->Measure(It.Name, Big)), B(Measure->Measure(It.State, Small));
			const float Wide = FMath::Max(A.X, B.X) + 42.f, High = A.Y + B.Y + 14.f;
			FVector2f Corner(FMath::RoundToFloat(At.X - Wide * .5f), FMath::RoundToFloat(At.Y - High));
			// Two machines in a line: the one further up the screen moves above the other. Lowest first, so one pass upwards is enough.
			for (bool bMoved = true; bMoved;)
			{
				bMoved = false;
				for (const FSlateRect& Other : Taken)
				{
					if (!FSlateRect::DoRectanglesIntersect(Other, FSlateRect(Corner.X, Corner.Y, Corner.X + Wide, Corner.Y + High))) continue;
					Corner.Y = Other.Top - High - 3.f;
					bMoved = true;
				}
			}
			Taken.Emplace(Corner.X, Corner.Y, Corner.X + Wide, Corner.Y + High);
			Pen.Mist(Layer, Corner, FVector2f(Wide, High), { { 0.f, CalyxInk::WithAlpha(P.Smoke, 0.f) }, { .2f, CalyxInk::WithAlpha(P.Smoke, .72f) }, { .8f, CalyxInk::WithAlpha(P.Smoke, .72f) }, { 1.f, CalyxInk::WithAlpha(P.Smoke, 0.f) } }, 5.f);
			const auto Write = [&](const FString& Text, const FSlateFontInfo& Font, const FVector2f& Size, float Y, const FLinearColor& Color)
			{
				FSlateDrawElement::MakeText(Out, Layer + 1, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(FVector2f(FMath::RoundToFloat(At.X - Size.X * .5f), Corner.Y + Y))), Text, Font, ESlateDrawEffect::None, CalyxInk::WithAlpha(Color, It.Nearness));
			};
			Write(It.Name, Big, A, 3.f, P.Ivory);
			Write(It.State, Small, B, 3.f + A.Y, It.Health > .5f ? P.Verdigris : It.Health > 0.f ? P.GoldBright : P.EmberBright);
			const float Bar = Wide - 30.f, Y = High - 4.f;
			Pen.Line(Layer + 1, { Corner + FVector2f(15.f, Y), Corner + FVector2f(15.f + Bar, Y) }, { CalyxInk::WithAlpha(P.Ivory, .25f), CalyxInk::WithAlpha(P.Ivory, .25f) }, 2.f);
			if (It.Health > 0.f) Pen.Line(Layer + 2, { Corner + FVector2f(15.f, Y), Corner + FVector2f(15.f + Bar * It.Health, Y) }, { P.Gold, P.GoldBright }, 2.f);
		}
		return Layer + 3;
	}

private:
	TArray<FLabel> Labels;
};
}

class SCalyxDebugOverlay final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCalyxDebugOverlay) { _Visibility = EVisibility::SelfHitTestInvisible; }
		SLATE_ARGUMENT(FCalyxDebugPanel*, Owner)
	SLATE_END_ARGS()

	virtual ~SCalyxDebugOverlay() override { ChildSlot.DetachWidget(); } // before the styles it points at

	void Construct(const FArguments& InArgs)
	{
		using namespace CalyxInk;
		Owner = InArgs._Owner;
		SliderLook = MakeSliderStyle();
		ScrollLook = MakeScrollBoxStyle();
		BarLook = MakeScrollBarStyle();
		const FPalette& P = Colors();

		const TSharedRef<SHorizontalBox> TabStrip = SNew(SHorizontalBox);
		for (int32 I = 0; I < int32(ECalDebugTab::Count); ++I)
		{
			TSharedPtr<SInkButton>& Button = Tabs.AddDefaulted_GetRef();
			TabStrip->AddSlot().AutoWidth().Padding(0, 0, 4, 0)
			[
				SAssignNew(Button, SInkButton).bRule(false).Padding(FMargin(11, 6))
				.OnClicked_Lambda([this, I]() { if (Owner) Owner->SetTab(ECalDebugTab(I)); return FReply::Handled(); })
				[ Words(FCalyxDebugRegistry::TabName(ECalDebugTab(I)), CalyxTypeface::Body(15, true), P.Ivory) ]
			];
		}

		ChildSlot
		[
			SNew(SDPIScaler).DPIScale_Lambda([this]() { return Scale; })
			[
				SNew(SOverlay)
				+ SOverlay::Slot()[ SAssignNew(Labels, SDebugLabels) ]

				// What is switched on, while the menu is shut.
				+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(0, 14, 22, 0)
				[
					SAssignNew(MarkBox, SInkSurface).Kind(EInkSurface::Passive).Padding(FMargin(10, 3, 14, 3)).Visibility(EVisibility::Collapsed)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words(TEXT("DEBUG"), CalyxTypeface::Body(13, true), P.GoldBright) ]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10, 0, 0, 0)[ SAssignNew(MarkLine, STextBlock).Font(CalyxTypeface::Body(13)).ColorAndOpacity(P.IvorySoft).ShadowColorAndOpacity(Shade()).ShadowOffset(FVector2D(0, 1)) ]
					]
				]

				+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Fill).Padding(0, 18, 0, 18)
				[
					SAssignNew(PanelBox, SBox).WidthOverride(PanelWidth).Visibility(EVisibility::Collapsed)
					[
						// Twice the smoke of other panels: the weapon bar and its news lie right behind this one.
						SNew(SInkSurface).Kind(EInkSurface::SlabRight)
						[
						SNew(SInkSurface).Kind(EInkSurface::SlabRight).Padding(FMargin(14, 6, 26, 6)).Visibility(EVisibility::Visible)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[ Words(TEXT("Debug"), CalyxTypeface::Title(27), P.Ivory) ]
								+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Bottom).Padding(14, 0, 8, 4)
								[
									SAssignNew(OpenMark, STextBlock).Font(CalyxTypeface::Body(13)).ColorAndOpacity(P.GoldBright).ShadowColorAndOpacity(Shade()).ShadowOffset(FVector2D(0, 1))
									.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
								]
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
								[
									SNew(SInkButton).bRule(false).Padding(FMargin(8, 4)).OnClicked_Lambda([this]() { bCloseAsked = true; return FReply::Handled(); })
									[ Words(TEXT("F9  Close"), CalyxTypeface::Body(13), P.IvorySoft) ]
								]
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(-8, 6, 0, 6)[ TabStrip ]
							+ SVerticalBox::Slot().FillHeight(1)
							[
								SAssignNew(List, SScrollBox).Style(&ScrollLook).ScrollBarStyle(&BarLook).ScrollBarThickness(FVector2D(4, 4)).ConsumeMouseWheel(EConsumeMouseWheel::Always).AnimateWheelScrolling(true)
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)[ SNew(SInkMark).Mark(EInkMark::Hair).Size(FVector2D(PanelWidth - 40, 8)).Color(WithAlpha(P.Ivory, .5f)) ]
							// Two lines each, whatever they say, so that nothing above jumps.
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
							[
								SNew(SBox).HeightOverride(48)
								[ SAssignNew(Help, STextBlock).Font(CalyxTypeface::Body(14)).ColorAndOpacity(P.IvorySoft).ShadowColorAndOpacity(Shade()).ShadowOffset(FVector2D(0, 1)).AutoWrapText(true) ]
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 4)
							[
								SNew(SBox).HeightOverride(42)
								[
									SAssignNew(Notice, SInkSurface).Kind(EInkSurface::None).Padding(FMargin(12, 2, 8, 2))
									[
										SNew(SBox).VAlign(VAlign_Center)
										[ SAssignNew(NoticeLine, STextBlock).Font(CalyxTypeface::Body(14, true)).ColorAndOpacity(P.Ivory).ShadowColorAndOpacity(Shade()).ShadowOffset(FVector2D(0, 1)).AutoWrapText(true) ]
									]
								]
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1.35f)[ Readout(TEXT("Frames a second"), Frames) ]
								+ SHorizontalBox::Slot().FillWidth(1)[ Readout(TEXT("Ping"), Ping) ]
								+ SHorizontalBox::Slot().FillWidth(.8f)[ Readout(TEXT("Players"), Players) ]
								+ SHorizontalBox::Slot().FillWidth(1.15f)[ Readout(TEXT("Server updates"), Server) ]
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1)[ Readout(TEXT("Position in centimetres"), Position) ]
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
								[
									SNew(SInkButton).Padding(FMargin(14, 5)).OnClicked_Lambda([this]() { if (Owner) Owner->CopyPosition(); return FReply::Handled(); })
									[ Words(TEXT("C  Copy"), CalyxTypeface::Body(14, true), P.Ivory) ]
								]
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
							[ Words(TEXT("Q E tab   \u2191\u2193 row   \u2190\u2192 change, Shift for big steps   Enter do it"), CalyxTypeface::Body(13), P.IvoryMuted) ]
						]
						]
					]
				]
			]
		];
	}

	void Forget() { Owner = nullptr; }
	bool TakeCloseAsked() { const bool b = bCloseAsked; bCloseAsked = false; return b; }

	void Fit(const ACalyxController& Player, const UGameViewportClient& Client)
	{
		FVector2D Size = FVector2D::ZeroVector;
		Client.GetViewportSize(Size);
		if (Size.X <= 1 || Size.Y <= 1) return;
		// The same curve as the pause menu, never so large that the panel takes more than half a narrow window.
		const float Base = FMath::Clamp(FMath::Min(FMath::Lerp(float(Size.Y) / 1080.f, 1.f, .28f), FMath::Lerp(float(Size.X) / 1920.f, 1.f, .28f)), .74f, 1.45f);
		const float Wanted = Base * FMath::Clamp(CalyxPrefs::Get(Player.GetWorld()).Scale, .75f, 1.5f);
		const float Final = FMath::Min3(Wanted, float(Size.X) * .55f / PanelWidth, float(Size.Y) / 620.f);
		Scale = Final / FMath::Max(.1f, GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(int32(Size.X), int32(Size.Y))));
	}

	/** Once for each tab the player opens. Everything after that only changes text and light. */
	void Build()
	{
		using namespace CalyxInk;
		const FPalette& P = Colors();
		Lines.Reset();
		List->ClearChildren();
		FString Section;
		for (const FCalDebugAction* Row : Owner->RowsOf(Owner->Tab()))
		{
			if (Section != Row->Section)
			{
				List->AddSlot().Padding(0, Section.IsEmpty() ? 4 : 14, 12, 3)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[ Words(Row->Section, CalyxTypeface::Title(17), P.Gold) ]
					+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(10, 3, 0, 0)[ SNew(SInkMark).Mark(EInkMark::RuleLeft).Size(FVector2D(160, 10)).Color(WithAlpha(P.Gold, .5f)) ]
				];
				Section = Row->Section;
			}
			const int32 At = Lines.Num();
			FLine& Line = Lines.AddDefaulted_GetRef();
			Line.Row = Row;
			const bool bOff = !Row->Disabled.IsEmpty();

			const TSharedRef<SHorizontalBox> Control = SNew(SHorizontalBox);
			const auto AddNudge = [&](EInkMark Mark, int32 Way)
			{
				Control->AddSlot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SInkButton).bRule(false).Padding(FMargin(8, 8))
					.OnClicked_Lambda([this, Row, At, Way]() { if (Owner) { Point(At); Owner->Nudge(*Row, Way * (FSlateApplication::Get().GetModifierKeys().IsShiftDown() ? 10 : 1)); } return FReply::Handled(); })
					[ SNew(SInkMark).Mark(Mark).Size(FVector2D(10, 14)).Color(P.Gold) ]
				];
			};
			const auto AddValue = [&](float Width)
			{
				Control->AddSlot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(Width).HAlign(HAlign_Center)
					[ SAssignNew(Line.Value, STextBlock).Font(CalyxTypeface::Body(16, true)).ColorAndOpacity(P.Ivory).ShadowColorAndOpacity(Shade()).ShadowOffset(FVector2D(0, 1)) ]
				];
			};
			const auto AddButton = [&](const FString& Says, float Width)
			{
				Control->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(6, 0, 0, 0)
				[
					SNew(SBox).WidthOverride(Width)
					[
						SAssignNew(Line.Button, SInkButton).Padding(FMargin(8, 6))
						.OnClicked_Lambda([this, Row, At]() { if (Owner) { Point(At); Owner->Press(*Row); } return FReply::Handled(); })
						[ SAssignNew(Line.Says, STextBlock).Text(FText::FromString(Says)).Font(CalyxTypeface::Body(15, true)).ColorAndOpacity(P.Ivory).ShadowColorAndOpacity(Shade()).ShadowOffset(FVector2D(0, 1)) ]
					]
				];
			};
			if (bOff)
			{
				Control->AddSlot().AutoWidth().VAlign(VAlign_Center)[ Words(TEXT("Not yet"), CalyxTypeface::Body(14), P.IvoryMuted) ];
			}
			else switch (Row->Kind)
			{
			case ECalDebugKind::Button: AddButton(Row->Verb, 92); break;
			case ECalDebugKind::Toggle: AddButton(TEXT("Off"), 92); break;
			case ECalDebugKind::Number:
				Control->AddSlot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(Row->Verb.IsEmpty() ? 176.f : 122.f).HeightOverride(24)
					[
						SAssignNew(Line.Slider, SInkSlider).Style(&SliderLook).MinValue(Row->Min).MaxValue(Row->Max).StepSize(Row->Step).IsFocusable(false)
						.OnValueChanged_Lambda([this, Row, At](float To) { if (Owner && !bSyncing) { Point(At); Owner->SetDraft(*Row, CalyxDesktopUI::SnapStep(To, Row->Min, Row->Max, Row->Step)); } })
					]
				];
				AddNudge(EInkMark::ChevronLeft, -1);
				AddValue(64);
				AddNudge(EInkMark::ChevronRight, 1);
				if (!Row->Verb.IsEmpty()) AddButton(Row->Verb, 64);
				break;
			case ECalDebugKind::Choice:
				AddNudge(EInkMark::ChevronLeft, -1);
				AddValue(Row->Verb.IsEmpty() ? 190 : 150);
				AddNudge(EInkMark::ChevronRight, 1);
				if (!Row->Verb.IsEmpty()) AddButton(Row->Verb, 64);
				break;
			}

			List->AddSlot().Padding(0, 0, 12, 0)
			[
				SAssignNew(Line.Box, SInkSurface).Kind(EInkSurface::Row).Padding(FMargin(20, 0, 4, 0))
				[
					SNew(SBox).MinDesiredHeight(38)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[ Words(Row->Label, CalyxTypeface::Body(16), bOff ? P.IvoryMuted : P.Ivory) ]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Control ]
					]
				]
			];
			Line.Box->SetVisibility(EVisibility::Visible);
		}
		Built = Owner->Tab();
		bBuilt = true;
		List->ScrollToStart();
	}

	void Reveal(int32 At)
	{
		if (!Lines.IsValidIndex(At)) return;
		if (At == 0) List->ScrollToStart();
		else List->ScrollDescendantIntoView(Lines[At].Box, true, EDescendantScrollDestination::IntoView, 30.f);
	}

	/** Once a frame, from the game's own input step. */
	void Sync(ACalyxController& Player, float Dt)
	{
		using namespace CalyxInk;
		const FPalette& P = Colors();
		const FString Mark = Owner->Debug.MarkText();
		const bool bOpen = Owner->bOpen;
		Put(MarkLine, Mark);
		MarkBox->SetVisibility(!bOpen && !Mark.IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
		PanelBox->SetVisibility(bOpen ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
		SyncLabels(Player);
		Frame += Dt;
		if (++FrameCount >= 10 && Frame >= .4f)
		{
			FrameMs = Frame / FrameCount * 1000.f;
			Frame = 0.f;
			FrameCount = 0;
		}
		if (!bOpen) return;
		if (!bBuilt || Built != Owner->Tab()) Build();

		// The rows themselves say what is on. Up here there is room for three names.
		TArray<FString> On;
		Mark.ParseIntoArray(On, TEXT("  \u00b7  "));
		Put(OpenMark, On.Num() > 3 ? FString::Printf(TEXT("%d things are switched on"), On.Num()) : Mark);
		for (int32 I = 0; I < Tabs.Num(); ++I) Tabs[I]->SetSelected(I == int32(Owner->Tab()));
		int32& Focus = Owner->Focus[int32(Owner->Tab())];

		// The row under a mouse that moved becomes the one the keys work on.
		const FVector2D Mouse = FSlateApplication::Get().GetCursorPos();
		const bool bMoved = !Mouse.Equals(LastMouse, 1.);
		LastMouse = Mouse;
		for (int32 I = 0; I < Lines.Num(); ++I) if (bMoved && Lines[I].Box->IsHovered()) Focus = I;

		bSyncing = true;
		for (int32 I = 0; I < Lines.Num(); ++I)
		{
			FLine& Line = Lines[I];
			Line.Box->SetKind(I == Focus ? EInkSurface::RowFocus : EInkSurface::Row);
			if (!Line.Row->Disabled.IsEmpty() || Line.Row->Kind == ECalDebugKind::Button) continue;
			const float Now = Owner->ShownValue(*Line.Row);
			if (Line.Row->Kind == ECalDebugKind::Toggle)
			{
				const bool bOn = Now != 0.f;
				Put(Line.Says, bOn ? TEXT("On") : TEXT("Off"));
				Line.Says->SetColorAndOpacity(bOn ? P.Verdigris : P.IvorySoft);
				Line.Button->SetAccent(bOn ? P.Verdigris : P.Gold);
				Line.Button->SetSelected(bOn);
			}
			else Put(Line.Value, Line.Row->Text(Now));
			if (Line.Slider && !Line.Slider->HasMouseCapture()) Line.Slider->SetValue(Now);
		}
		bSyncing = false;

		const FCalDebugAction* Row = Lines.IsValidIndex(Focus) ? Lines[Focus].Row : nullptr;
		Put(Help, !Row ? FString() : !Row->Disabled.IsEmpty() ? Row->Disabled : Row->Note);
		const bool bFresh = FPlatformTime::Seconds() - Owner->MessageAt < 8.;
		Put(NoticeLine, bFresh ? Owner->Message : FString());
		Notice->SetKind(!bFresh || Owner->Message.IsEmpty() ? EInkSurface::None : Owner->bMessageOk ? EInkSurface::NoticeInfo : EInkSurface::NoticeError);

		const APawn* Pawn = Player.GetPawn();
		const AGameStateBase* Game = Player.GetWorld()->GetGameState();
		const FVector At = Pawn ? Pawn->GetActorLocation() : FVector::ZeroVector;
		Put(Frames, FrameMs > 0.f ? FString::Printf(TEXT("%.0f   %.1f ms"), 1000.f / FrameMs, FrameMs) : FString(TEXT("...")));
		Put(Ping, Player.HasAuthority() ? FString(TEXT("Same game")) : Player.PlayerState ? FString::Printf(TEXT("%.0f ms"), Player.PlayerState->GetPingInMilliseconds()) : FString(TEXT("...")));
		Put(Players, Game ? FString::FromInt(Game->PlayerArray.Num()) : FString(TEXT("...")));
		Put(Server, Owner->Debug.ServerRate() > 0.f ? FString::Printf(TEXT("%.0f a second"), Owner->Debug.ServerRate()) : FString(TEXT("...")));
		Put(Position, FString::Printf(TEXT("%.0f,  %.0f,  %.0f"), At.X, At.Y, At.Z));
	}

private:
	struct FLine
	{
		const FCalDebugAction* Row = nullptr;
		TSharedPtr<CalyxInk::SInkSurface> Box;
		TSharedPtr<CalyxInk::SInkButton> Button;
		TSharedPtr<CalyxInk::SInkSlider> Slider;
		TSharedPtr<STextBlock> Value, Says;
	};

	static void Put(const TSharedPtr<STextBlock>& Where, const FString& Text)
	{
		if (Where && Where->GetText().ToString() != Text) Where->SetText(FText::FromString(Text));
	}

	static TSharedRef<SWidget> Readout(const TCHAR* Name, TSharedPtr<STextBlock>& Out)
	{
		const CalyxInk::FPalette& P = CalyxInk::Colors();
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[ Words(Name, CalyxTypeface::Body(12), P.IvoryMuted) ]
			+ SVerticalBox::Slot().AutoHeight()[ SAssignNew(Out, STextBlock).Font(CalyxTypeface::Body(16, true)).ColorAndOpacity(P.Ivory).ShadowColorAndOpacity(Shade()).ShadowOffset(FVector2D(0, 1)) ];
	}

	void Point(int32 At) { Owner->Focus[int32(Owner->Tab())] = At; }

	void SyncLabels(const ACalyxController& Player)
	{
		TArray<SDebugLabels::FLabel> Now;
		if (Owner->Debug.IsOn(TEXT("machines.labels")) && Player.PlayerCameraManager)
		{
			const FVector Eye = Player.PlayerCameraManager->GetCameraLocation();
			const auto Add = [&](const FVector& Head, const TCHAR* Name, int32 Level, ECalTier Tier, int32 Hp, int32 MaxHp, const TCHAR* State)
			{
				const double Away = FVector::Dist(Eye, Head);
				SDebugLabels::FLabel Label;
				if (Away > LabelRangeCm || !Player.ProjectWorldLocationToScreen(Head, Label.Pixel, true)) return;
				const FString Rank = CalyxMachines::Tier(Tier).Name;
				Label.Name = FString::Printf(TEXT("%s%s%s, level %d"), *Rank, Rank.IsEmpty() ? TEXT("") : TEXT(" "), Name, Level);
				Label.State = FString::Printf(TEXT("%d / %d   %s"), Hp, MaxHp, State);
				Label.Health = MaxHp > 0 ? FMath::Clamp(float(Hp) / MaxHp, 0.f, 1.f) : 0.f;
				Label.Nearness = FMath::GetMappedRangeValueClamped(FVector2D(LabelRangeCm * .6, LabelRangeCm), FVector2D(1, .35), Away);
				Now.Add(MoveTemp(Label));
			};
			const UWorld* World = Player.GetWorld();
			for (TActorIterator<AScrapHound> It(World); It; ++It) Add(It->TargetCenter() + FVector(0, 0, 110), It->DisplayName(), It->Level(), It->Tier(), It->GetHp(), It->GetMaxHp(), AScrapHound::PhaseName(It->GetPhase()));
			for (TActorIterator<AReachMachine> It(World); It; ++It) Add(It->TargetCenter() + FVector(0, 0, 130), It->DisplayName(), It->Level(), It->Tier(), It->Hp(), It->MaxHp(), It->CurrentPhaseName());
			for (TActorIterator<ABellowBull> It(World); It; ++It) Add(It->GetActorLocation() + FVector(0, 0, 440), TEXT("Bellow-Bull"), It->Level(), ECalTier::Ordinary, It->Hp(), It->MaxHp(), It->CurrentPhaseName());
		}
		Labels->Show(MoveTemp(Now));
	}

	FCalyxDebugPanel* Owner = nullptr;
	FSliderStyle SliderLook;
	FScrollBoxStyle ScrollLook;
	FScrollBarStyle BarLook;
	TArray<TSharedPtr<CalyxInk::SInkButton>> Tabs;
	TArray<FLine> Lines;
	TSharedPtr<SDebugLabels> Labels;
	TSharedPtr<CalyxInk::SInkSurface> MarkBox, Notice;
	TSharedPtr<SBox> PanelBox;
	TSharedPtr<SScrollBox> List;
	TSharedPtr<STextBlock> MarkLine, OpenMark, Help, NoticeLine, Frames, Ping, Players, Server, Position;
	FVector2D LastMouse = FVector2D::ZeroVector;
	ECalDebugTab Built = ECalDebugTab::Character;
	float Scale = 1.f, Frame = 0.f, FrameMs = 0.f;
	int32 FrameCount = 0;
	bool bBuilt = false, bSyncing = false, bCloseAsked = false;
};

// ---------------------------------------------------------------- the panel itself

FCalyxDebugPanel::FCalyxDebugPanel(UCalyxDebugComponent& InDebug) : Debug(InDebug) {}

FCalyxDebugPanel::~FCalyxDebugPanel()
{
	if (!Overlay) return;
	Overlay->Forget();
	if (UGameViewportClient* Client = Viewport.Get()) Client->RemoveViewportWidgetContent(Overlay.ToSharedRef());
}

TArray<const FCalDebugAction*> FCalyxDebugPanel::RowsOf(ECalDebugTab Which) const
{
	TArray<const FCalDebugAction*> Found;
	for (const FCalDebugAction& Row : FCalyxDebugRegistry::Get().Rows()) if (Row.Tab == Which) Found.Add(&Row);
	return Found;
}

FName FCalyxDebugPanel::Selected() const
{
	const TArray<const FCalDebugAction*> Rows = RowsOf(Shown);
	const int32 At = Focus[int32(Shown)];
	return Rows.IsValidIndex(At) ? Rows[At]->Id : NAME_None;
}

float FCalyxDebugPanel::ShownValue(const FCalDebugAction& Row) const
{
	const FDraft* Draft = Drafts.Find(Row.Id);
	return Draft ? Draft->Value : Debug.Value(Row.Id);
}

void FCalyxDebugPanel::Attach(ACalyxController& Player)
{
	UGameViewportClient* Client = Player.GetWorld() ? Player.GetWorld()->GetGameViewport() : nullptr;
	if (!Overlay && Client && Client->GetGameViewportWidget().IsValid() && FSlateApplication::IsInitialized())
	{
		Overlay = SNew(SCalyxDebugOverlay).Owner(this);
		Client->AddViewportWidgetContent(Overlay.ToSharedRef(), OverlayZOrder);
		Viewport = Client;
	}
	if (Overlay && Client) Overlay->Fit(Player, *Client);
}

void FCalyxDebugPanel::SetOpen(ACalyxController& Player, bool bNow)
{
	if (bOpen == bNow) return;
	bOpen = bNow;
	Repeating = EKeys::Invalid;
	if (bOpen)
	{
		Message.Reset();
		bCursorWasFree = Player.IsCursorFree();
		if (bCursorWasFree) Player.FlushPressedKeys();
		else Player.SetCursorFree(true);
	}
	else
	{
		SendDrafts(true);
		if (Player.IsCursorFree() != bCursorWasFree) Player.SetCursorFree(bCursorWasFree);
		else Player.FlushPressedKeys();
		if (FSlateApplication::IsInitialized()) FSlateApplication::Get().SetAllUserFocusToGameViewport(EFocusCause::SetDirectly);
	}
	Debug.ServerWatch(bOpen);
}

void FCalyxDebugPanel::SetTab(ECalDebugTab Now) { SendDrafts(true); Shown = Now; }

void FCalyxDebugPanel::MoveFocus(int32 By)
{
	const int32 Count = RowsOf(Shown).Num();
	if (Count == 0) return;
	int32& At = Focus[int32(Shown)];
	At = (At + By + Count) % Count;
	if (Overlay) Overlay->Reveal(At);
}

void FCalyxDebugPanel::Say(bool bOk, const FString& Text)
{
	bMessageOk = bOk;
	Message = Text;
	MessageAt = FPlatformTime::Seconds();
}

void FCalyxDebugPanel::SetDraft(const FCalDebugAction& Row, float Value)
{
	if (!Row.Disabled.IsEmpty()) return;
	FDraft& Draft = Drafts.FindOrAdd(Row.Id);
	Draft.Value = FMath::Clamp(Value, Row.Min, Row.Max);
	// A slider moves through many values. Only the one it rests on for a moment is sent.
	Draft.SendAt = Row.Verb.IsEmpty() ? FPlatformTime::Seconds() + (Row.Kind == ECalDebugKind::Toggle ? 0. : .15) : 0.;
	Draft.ForgetAt = 0.;
	if (Row.Kind == ECalDebugKind::Toggle) SendDrafts(true);
}

void FCalyxDebugPanel::Nudge(const FCalDebugAction& Row, int32 Steps)
{
	const float Now = ShownValue(Row);
	switch (Row.Kind)
	{
	case ECalDebugKind::Number: SetDraft(Row, CalyxDesktopUI::SnapStep(Now + Steps * Row.Step, Row.Min, Row.Max, Row.Step)); break;
	case ECalDebugKind::Choice: if (const int32 Count = Row.Choices.Num()) SetDraft(Row, float((FMath::RoundToInt(Now) + FMath::Sign(Steps) + Count) % Count)); break;
	case ECalDebugKind::Toggle: if ((Steps > 0) != (Now != 0.f)) SetDraft(Row, Steps > 0 ? 1.f : 0.f); break;
	default: break;
	}
}

void FCalyxDebugPanel::Press(const FCalDebugAction& Row)
{
	if (!Row.Disabled.IsEmpty()) return Say(false, TEXT("This one does not work yet."));
	if (Row.Kind == ECalDebugKind::Toggle) return SetDraft(Row, ShownValue(Row) != 0.f ? 0.f : 1.f);
	SendDrafts(true); // a button may read what was dialled in just now
	if (Row.Kind == ECalDebugKind::Button) Debug.Send(Row.Id, 0.f);
	else if (!Row.Verb.IsEmpty()) Debug.Send(Row.Id, ShownValue(Row));
}

void FCalyxDebugPanel::SendDrafts(bool bAll)
{
	const double Now = FPlatformTime::Seconds();
	for (auto It = Drafts.CreateIterator(); It; ++It)
	{
		FDraft& Draft = It->Value;
		if (Draft.SendAt > 0. && (bAll || Now >= Draft.SendAt))
		{
			Draft.SendAt = 0.;
			Draft.ForgetAt = Now + 1.5;
			Debug.Send(It->Key, Draft.Value);
		}
		else if (Draft.ForgetAt > 0. && (Now >= Draft.ForgetAt || Debug.Value(It->Key) == Draft.Value)) It.RemoveCurrent();
	}
}

void FCalyxDebugPanel::Answered(FName Id, bool bOk, const FString& Text)
{
	Say(bOk, Text);
	const FCalDebugAction* Row = FCalyxDebugRegistry::Get().Find(Id);
	// "Level 12, Set" has happened: show the Seeker's own level again. An amount to add stays as it was dialled.
	if (bOk && Row && Row->Read && !Row->Verb.IsEmpty())
		if (FDraft* Draft = Drafts.Find(Id)) Draft->ForgetAt = FPlatformTime::Seconds() + 1.5;
	if (!bOk && Row && Row->Verb.IsEmpty()) Drafts.Remove(Id);
}

void FCalyxDebugPanel::CopyPosition()
{
	const ACalyxController* Player = Debug.Player();
	const APawn* Pawn = Player ? Player->GetPawn() : nullptr;
	if (!Pawn) return;
	const FVector At = Pawn->GetActorLocation();
	const FString Text = FString::Printf(TEXT("X=%.0f Y=%.0f Z=%.0f Yaw=%.0f"), At.X, At.Y, At.Z, Player->GetControlRotation().Yaw);
	FPlatformApplicationMisc::ClipboardCopy(*Text);
	Say(true, TEXT("Copied ") + Text);
}

bool FCalyxDebugPanel::HandleInput(ACalyxController& Player, float Dt, bool bOtherPanel)
{
	// Somebody who may not use the menu still sees the mark when the machines around them have been frozen.
	Attach(Player);
	if (!Debug.IsAllowed())
	{
		if (Overlay) Overlay->Sync(Player, Dt);
		return false;
	}
	const auto Hit = [&Player](const FKey& Key) { return Player.WasInputKeyJustPressed(Key); };
	const bool bCloseAsked = Overlay && Overlay->TakeCloseAsked();
	if (Hit(EKeys::F9) || (bOpen && (Hit(EKeys::Escape) || bCloseAsked)))
	{
		if (bOpen || (!bOtherPanel && Overlay))
		{
			SetOpen(Player, !bOpen);
			if (Overlay) Overlay->Sync(Player, Dt);
			return true;
		}
	}
	if (bOpen)
	{
		const TArray<const FCalDebugAction*> Rows = RowsOf(Shown);
		const int32 At = Focus[int32(Shown)];
		const int32 Tabs = int32(ECalDebugTab::Count);
		const bool bShift = Player.IsInputKeyDown(EKeys::LeftShift) || Player.IsInputKeyDown(EKeys::RightShift);
		if (Hit(EKeys::E) || (Hit(EKeys::Tab) && !bShift)) SetTab(ECalDebugTab((int32(Shown) + 1) % Tabs));
		else if (Hit(EKeys::Q) || Hit(EKeys::Tab)) SetTab(ECalDebugTab((int32(Shown) + Tabs - 1) % Tabs));
		else if (Hit(EKeys::C)) CopyPosition();
		else if (Rows.IsValidIndex(At) && (Hit(EKeys::Enter) || Hit(EKeys::SpaceBar))) Press(*Rows[At]);
		else
		{
			const double Now = FPlatformTime::Seconds();
			for (const FKey& Key : { EKeys::Up, EKeys::Down, EKeys::Left, EKeys::Right })
			{
				const bool bFirst = Hit(Key);
				if (!bFirst && !(Repeating == Key && Player.IsInputKeyDown(Key) && Now >= RepeatAt)) continue;
				Repeating = Key;
				RepeatAt = Now + (bFirst ? .35 : .05);
				if (Key == EKeys::Up || Key == EKeys::Down) MoveFocus(Key == EKeys::Up ? -1 : 1);
				else if (Rows.IsValidIndex(At) && Rows[At]->Disabled.IsEmpty()) Nudge(*Rows[At], (Key == EKeys::Left ? -1 : 1) * (bShift ? 10 : 1));
				break;
			}
		}
		SendDrafts(false);
	}
	if (Overlay) Overlay->Sync(Player, Dt);
	return bOpen;
}
