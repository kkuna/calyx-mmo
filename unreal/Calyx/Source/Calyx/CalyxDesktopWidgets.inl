#pragma once

/**
 * Private UI styling, typography, formatting, and sync-key helpers for CalyxDesktop.cpp.
 * Included only by CalyxDesktop.cpp; zero world globals.
 */
namespace CalyxDesktopUI
{
	// Renders above CalyxSocialPanel (20) and CalyxProfilePanel (25), including when opened from the Start Screen.
	constexpr int32 OverlayZOrder = 40;

	constexpr float CardWidth = 748.0f;
	constexpr float CardDefaultMaxHeight = 580.0f;
	constexpr float CardMinMaxHeight = 310.0f;
	constexpr float ModalWidth = 436.0f;
	constexpr float ResumeCardWidth = 428.0f;
	constexpr float DisplayConfirmSeconds = 15.0f;

	constexpr float SensitivityMin = 0.20f;
	constexpr float SensitivityMax = 3.00f;
	constexpr float SensitivityStep = 0.05f;

	constexpr float UiScaleMin = 0.75f;
	constexpr float UiScaleMax = 1.50f;
	constexpr float UiScaleStep = 0.05f;

	constexpr float VolumeMin = 0.00f;
	constexpr float VolumeMax = 1.00f;
	constexpr float VolumeStep = 0.05f;

	constexpr int32 TabCount = 5;
	constexpr int32 GameRowCount = 7;
	constexpr int32 GameplayRowCount = 8;
	constexpr int32 DisplayRowCount = 5;
	constexpr int32 AudioRowCount = 3;
	constexpr int32 KeybindActionCount = int32(ECalBind::Count);
	constexpr int32 KeybindsRowCount = KeybindActionCount + 1; // 20 binds + Reset Keybinds row

	enum class EDesktopTab : uint8
	{
		Game = 0,
		Gameplay = 1,
		Display = 2,
		Audio = 3,
		Keybinds = 4,
	};

	enum class EFeedbackTone : uint8
	{
		None = 0,
		Info = 1,
		Warn = 2,
		Error = 3,
	};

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

	static const TCHAR* SafeText(const TCHAR* Raw)
	{
		return Raw ? Raw : TEXT("");
	}

	static float SnapStep(float Value, float MinVal, float MaxVal, float Step)
	{
		const float Snapped = FMath::RoundToFloat(Value / Step) * Step;
		return FMath::Clamp(Snapped, MinVal, MaxVal);
	}

	static bool ScreensEqual(const FCalScreen& A, const FCalScreen& B)
	{
		return A.Mode == B.Mode
			&& A.Quality == B.Quality
			&& A.Resolution == B.Resolution;
	}

	static const TCHAR* TabName(EDesktopTab Tab)
	{
		switch (Tab)
		{
		case EDesktopTab::Game:     return TEXT("GAME");
		case EDesktopTab::Gameplay: return TEXT("GAMEPLAY");
		case EDesktopTab::Display:  return TEXT("DISPLAY");
		case EDesktopTab::Audio:    return TEXT("AUDIO");
		case EDesktopTab::Keybinds: return TEXT("KEYBINDS");
		default:                    return TEXT("MENU");
		}
	}

	static const TCHAR* ScreenModeName(int32 Mode)
	{
		switch (Mode)
		{
		case 1:  return TEXT("Borderless Fullscreen");
		case 2:  return TEXT("Exclusive Fullscreen");
		default: return TEXT("Windowed");
		}
	}

	static const TCHAR* ScreenModeShort(int32 Mode)
	{
		switch (Mode)
		{
		case 1:  return TEXT("Borderless");
		case 2:  return TEXT("Exclusive");
		default: return TEXT("Windowed");
		}
	}

	static const TCHAR* QualityName(int32 Quality)
	{
		switch (FMath::Clamp(Quality, 0, 3))
		{
		case 0:  return TEXT("Low");
		case 1:  return TEXT("Medium");
		case 2:  return TEXT("High");
		case 3:  return TEXT("Epic");
		default: return TEXT("High");
		}
	}

	static FString FormatResolution(const FIntPoint& Res)
	{
		return FString::Printf(TEXT("%d \u00D7 %d"), FMath::Max(1, Res.X), FMath::Max(1, Res.Y));
	}

	static FString FormatScreenSummary(const FCalScreen& Screen)
	{
		return FString::Printf(
			TEXT("%s  \u00B7  %s  \u00B7  %s"),
			ScreenModeShort(Screen.Mode),
			*FormatResolution(Screen.Resolution),
			QualityName(Screen.Quality));
	}

	static FString FormatPercent(float Value, bool bShowMutedAtZero = false)
	{
		const int32 Pct = FMath::RoundToInt(FMath::Clamp(Value, 0.0f, 3.0f) * 100.0f);
		if (bShowMutedAtZero && Pct <= 0)
		{
			return TEXT("MUTED");
		}
		return FString::Printf(TEXT("%d%%"), Pct);
	}

	static FString FormatSensitivity(float Value)
	{
		return FString::Printf(TEXT("%.2f\u00D7"), FMath::Clamp(Value, SensitivityMin, SensitivityMax));
	}

	static int32 RowCountForTab(EDesktopTab Tab)
	{
		switch (Tab)
		{
		case EDesktopTab::Game:     return GameRowCount;
		case EDesktopTab::Gameplay: return GameplayRowCount;
		case EDesktopTab::Display:  return DisplayRowCount;
		case EDesktopTab::Audio:    return AudioRowCount;
		case EDesktopTab::Keybinds: return KeybindsRowCount;
		default:                    return GameRowCount;
		}
	}

	// Grounded Calyx palette aligned with CalyxProfilePanel, CalyxSocialPanel, and HuntHUD.
	struct FPalette
	{
		FLinearColor Ivory        = SRGB(245, 240, 229, 1.00f);
		FLinearColor IvorySoft    = SRGB(228, 221, 207, 0.94f);
		FLinearColor IvoryMuted   = SRGB(202, 195, 181, 0.76f);
		FLinearColor Shadow       = SRGB(4, 9, 10, 0.88f);

		FLinearColor WorldVeil    = SRGB(6, 12, 13, 0.38f);
		FLinearColor ModalVeil    = SRGB(5, 10, 11, 0.58f);
		FLinearColor PineDeep     = SRGB(9, 17, 18, 0.95f);
		FLinearColor PineScrim    = SRGB(10, 19, 20, 0.88f);
		FLinearColor PineWell     = SRGB(7, 14, 15, 0.96f);
		FLinearColor PineCard     = SRGB(13, 24, 25, 0.88f);
		FLinearColor PineHover    = SRGB(20, 36, 37, 0.96f);
		FLinearColor PinePressed  = SRGB(11, 21, 22, 0.98f);

		FLinearColor Hairline     = SRGB(236, 228, 212, 0.22f);
		FLinearColor HairlineHi   = SRGB(236, 228, 212, 0.44f);

		// Burnished Brass (accent, focus, pending confirmation, capture)
		FLinearColor Brass        = SRGB(222, 168, 86, 1.00f);
		FLinearColor BrassSoft    = SRGB(222, 168, 86, 0.45f);
		FLinearColor BrassBright  = SRGB(248, 220, 148, 1.00f);
		FLinearColor DraftFill    = SRGB(38, 30, 16, 0.94f);

		// Verdigris Teal (saved, enabled, primary resume)
		FLinearColor TealDeep     = SRGB(20, 62, 58, 0.92f);
		FLinearColor Teal         = SRGB(68, 172, 160, 1.00f);
		FLinearColor TealSoft     = SRGB(68, 172, 160, 0.42f);
		FLinearColor TealBright   = SRGB(148, 234, 222, 1.00f);
		FLinearColor SavedFill    = SRGB(12, 32, 31, 0.92f);

		// Terracotta Ember (exit, revert, error)
		FLinearColor Ember        = SRGB(220, 96, 70, 1.00f);
		FLinearColor EmberSoft    = SRGB(220, 96, 70, 0.48f);
		FLinearColor EmberBright  = SRGB(248, 158, 128, 1.00f);
		FLinearColor EmberFill    = SRGB(44, 18, 16, 0.94f);
	};

	struct FDesktopStyle
	{
		FPalette Colors;

		FSlateNoResource NoBrush;
		FSlateColorBrush WorldVeilBrush;
		FSlateColorBrush ModalVeilBrush;
		FSlateRoundedBoxBrush PanelBrush;
		FSlateRoundedBoxBrush ModalBrush;
		FSlateRoundedBoxBrush ResumeCardBrush;
		FSlateRoundedBoxBrush WellBrush;
		FSlateRoundedBoxBrush CardBrush;
		FSlateRoundedBoxBrush RowFocusBrush;
		FSlateRoundedBoxBrush RowCaptureBrush;
		FSlateRoundedBoxBrush NoticeInfoBrush;
		FSlateRoundedBoxBrush NoticeWarnBrush;
		FSlateRoundedBoxBrush NoticeErrorBrush;
		FSlateRoundedBoxBrush BadgeLiveBrush;
		FSlateRoundedBoxBrush BadgeSimBrush;

		FSlateColorBrush BrassRuleBrush;
		FSlateColorBrush TealRuleBrush;
		FSlateColorBrush EmberRuleBrush;
		FSlateColorBrush HairlineRuleBrush;
		FSlateColorBrush BarTrackBrush;
		FSlateColorBrush BarFillBrassBrush;

		FButtonStyle SubtleButtonStyle;
		FButtonStyle BrassButtonStyle;
		FButtonStyle TealButtonStyle;
		FButtonStyle EmberButtonStyle;
		FButtonStyle TabActiveButtonStyle;
		FButtonStyle TabIdleButtonStyle;
		FButtonStyle StepButtonStyle;
		FButtonStyle KeyBadgeStyle;
		FButtonStyle KeyBadgeCaptureStyle;
		FButtonStyle MenuActionRowStyle;
		FButtonStyle MenuActionPrimaryStyle;
		FButtonStyle MenuActionDangerStyle;

		FSliderStyle SliderStyle;
		FScrollBoxStyle ScrollBoxStyle;
		FScrollBarStyle ScrollBarStyle;

		FSlateFontInfo FontHero;
		FSlateFontInfo FontTitle;
		FSlateFontInfo FontSection;
		FSlateFontInfo FontBody;
		FSlateFontInfo FontBodyBold;
		FSlateFontInfo FontSmall;
		FSlateFontInfo FontSmallBold;
		FSlateFontInfo FontLabel;
		FSlateFontInfo FontMicro;

		FDesktopStyle()
			: WorldVeilBrush(Colors.WorldVeil)
			, ModalVeilBrush(Colors.ModalVeil)
			, PanelBrush(Colors.PineDeep, 3.0f, Colors.Hairline, 1.0f)
			, ModalBrush(Colors.PineDeep, 3.0f, Colors.Brass, 1.25f)
			, ResumeCardBrush(Colors.PineDeep, 3.0f, Colors.Teal, 1.25f)
			, WellBrush(Colors.PineWell, 2.5f, Colors.Hairline, 1.0f)
			, CardBrush(Colors.PineCard, 2.5f, WithAlpha(Colors.Hairline, 0.72f), 1.0f)
			, RowFocusBrush(SRGB(20, 36, 37, 0.92f), 2.5f, Colors.Brass, 1.15f)
			, RowCaptureBrush(Colors.DraftFill, 2.5f, Colors.BrassBright, 1.35f)
			, NoticeInfoBrush(SRGB(13, 32, 33, 0.94f), 2.5f, Colors.TealSoft, 1.0f)
			, NoticeWarnBrush(Colors.DraftFill, 2.5f, Colors.BrassSoft, 1.0f)
			, NoticeErrorBrush(Colors.EmberFill, 2.5f, Colors.EmberSoft, 1.0f)
			, BadgeLiveBrush(SRGB(14, 48, 44, 0.92f), 2.0f, Colors.TealSoft, 1.0f)
			, BadgeSimBrush(SRGB(52, 38, 16, 0.94f), 2.0f, Colors.Brass, 1.0f)
			, BrassRuleBrush(Colors.Brass)
			, TealRuleBrush(Colors.Teal)
			, EmberRuleBrush(Colors.Ember)
			, HairlineRuleBrush(Colors.Hairline)
			, BarTrackBrush(SRGB(6, 12, 13, 0.95f))
			, BarFillBrassBrush(Colors.Brass)
			, FontHero(FCoreStyle::GetDefaultFontStyle("Bold", 13.0f))
			, FontTitle(FCoreStyle::GetDefaultFontStyle("Bold", 10.5f))
			, FontSection(FCoreStyle::GetDefaultFontStyle("Bold", 8.4f))
			, FontBody(FCoreStyle::GetDefaultFontStyle("Regular", 9.4f))
			, FontBodyBold(FCoreStyle::GetDefaultFontStyle("Bold", 9.4f))
			, FontSmall(FCoreStyle::GetDefaultFontStyle("Regular", 8.5f))
			, FontSmallBold(FCoreStyle::GetDefaultFontStyle("Bold", 8.5f))
			, FontLabel(FCoreStyle::GetDefaultFontStyle("Bold", 7.9f))
			, FontMicro(FCoreStyle::GetDefaultFontStyle("Regular", 7.5f))
		{
			auto MakeBtn = [this](
				const FLinearColor& Fill,
				const FLinearColor& HoverFill,
				const FLinearColor& Outline,
				const FLinearColor& HoverOutline,
				const FMargin& Pad,
				float Radius = 2.5f,
				float OutlineW = 1.0f)
			{
				FButtonStyle S;
				S.SetNormal(FSlateRoundedBoxBrush(Fill, Radius, Outline, OutlineW));
				S.SetHovered(FSlateRoundedBoxBrush(HoverFill, Radius, HoverOutline, OutlineW));
				S.SetPressed(FSlateRoundedBoxBrush(Colors.PinePressed, Radius, HoverOutline, OutlineW));
				S.SetDisabled(FSlateRoundedBoxBrush(WithAlpha(Colors.PineWell, 0.50f), Radius, WithAlpha(Colors.Hairline, 0.28f), 1.0f));
				S.SetNormalPadding(Pad);
				S.SetPressedPadding(FMargin(Pad.Left, Pad.Top + 0.5f, Pad.Right, FMath::Max(0.0f, Pad.Bottom - 0.5f)));
				return S;
			};

			const FMargin StdPad(9.0f, 4.5f);
			const FMargin CompactPad(6.5f, 3.0f);
			const FMargin RowPad(11.0f, 7.0f);

			SubtleButtonStyle      = MakeBtn(Colors.PineWell, Colors.PineHover, Colors.Hairline, Colors.HairlineHi, StdPad);
			BrassButtonStyle       = MakeBtn(SRGB(40, 32, 18, 0.94f), SRGB(56, 44, 24, 0.98f), Colors.BrassSoft, Colors.Brass, StdPad);
			TealButtonStyle        = MakeBtn(SRGB(16, 56, 52, 0.94f), SRGB(22, 76, 70, 0.98f), Colors.TealSoft, Colors.Teal, StdPad);
			EmberButtonStyle       = MakeBtn(SRGB(48, 20, 18, 0.92f), SRGB(68, 28, 24, 0.98f), Colors.EmberSoft, Colors.Ember, StdPad);
			TabActiveButtonStyle   = MakeBtn(SRGB(18, 52, 49, 0.96f), SRGB(22, 64, 60, 0.98f), Colors.Teal, Colors.TealBright, FMargin(10.0f, 5.0f), 2.5f, 1.15f);
			TabIdleButtonStyle     = MakeBtn(Colors.PineWell, Colors.PineHover, Colors.Hairline, Colors.HairlineHi, FMargin(10.0f, 5.0f));
			StepButtonStyle        = MakeBtn(Colors.PineWell, Colors.PineHover, Colors.Hairline, Colors.Brass, CompactPad, 2.0f);
			KeyBadgeStyle          = MakeBtn(Colors.PineWell, Colors.PineHover, Colors.HairlineHi, Colors.Brass, FMargin(10.0f, 4.0f), 2.5f);
			KeyBadgeCaptureStyle   = MakeBtn(Colors.DraftFill, SRGB(52, 40, 20, 0.98f), Colors.BrassBright, Colors.BrassBright, FMargin(10.0f, 4.0f), 2.5f, 1.35f);

			MenuActionRowStyle     = MakeBtn(Colors.PineCard, Colors.PineHover, WithAlpha(Colors.Hairline, 0.72f), Colors.BrassSoft, RowPad);
			MenuActionPrimaryStyle = MakeBtn(Colors.SavedFill, SRGB(18, 58, 54, 0.98f), Colors.TealSoft, Colors.TealBright, RowPad, 2.5f, 1.15f);
			MenuActionDangerStyle  = MakeBtn(SRGB(36, 17, 16, 0.92f), SRGB(56, 24, 21, 0.98f), Colors.EmberSoft, Colors.Ember, RowPad);

			SliderStyle = FSliderStyle::GetDefault();
			SliderStyle
				.SetNormalBarImage(FSlateRoundedBoxBrush(SRGB(26, 44, 45, 0.96f), 2.0f, Colors.Hairline, 1.0f, FVector2f(8.0f, 5.0f)))
				.SetHoveredBarImage(FSlateRoundedBoxBrush(SRGB(32, 58, 56, 0.98f), 2.0f, Colors.TealSoft, 1.0f, FVector2f(8.0f, 5.0f)))
				.SetDisabledBarImage(FSlateRoundedBoxBrush(WithAlpha(Colors.PineWell, 0.55f), 2.0f, FVector2f(8.0f, 5.0f)))
				.SetNormalThumbImage(FSlateRoundedBoxBrush(Colors.Brass, 2.5f, Colors.IvorySoft, 1.0f, FVector2f(10.0f, 16.0f)))
				.SetHoveredThumbImage(FSlateRoundedBoxBrush(Colors.BrassBright, 2.5f, Colors.Ivory, 1.2f, FVector2f(11.0f, 17.0f)))
				.SetDisabledThumbImage(FSlateRoundedBoxBrush(Colors.IvoryMuted, 2.5f, FVector2f(10.0f, 16.0f)))
				.SetBarThickness(5.0f);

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
				.SetNormalThumbImage(FSlateRoundedBoxBrush(WithAlpha(Colors.Brass, 0.45f), 2.0f))
				.SetHoveredThumbImage(FSlateRoundedBoxBrush(WithAlpha(Colors.Brass, 0.75f), 2.0f))
				.SetDraggedThumbImage(FSlateRoundedBoxBrush(Colors.Brass, 2.0f));
		}
	};

	struct FDesktopSyncKey
	{
		bool bValid = false;
		bool bMenuOpen = false;
		bool bResumeOverlayVisible = false;
		bool bDisplayConfirmPending = false;
		bool bExitConfirmOpen = false;
		bool bDefaultsConfirmOpen = false;
		bool bCapturingKey = false;
		bool bOtherPanelBehind = false;
		bool bSimulatedScreen = false;

		EDesktopTab ActiveTab = EDesktopTab::Game;
		int32 FocusedRow = 0;
		int32 ConfirmButtonFocus = 0; // 0 = Cancel, 1 = Confirm
		ECalBind CaptureAction = ECalBind::Forward;

		FString FeedbackText;
		EFeedbackTone FeedbackTone = EFeedbackTone::None;

		// Quantized preferences snapshot (avoids floating-point drift churn)
		int32 SensitivityPct = 100;
		bool bInvertY = false;
		bool bReduceShake = false;
		bool bNumbers = true;
		bool bNameplates = true;
		bool bCompass = true;
		bool bLog = false;
		int32 ScalePct = 100;
		int32 MasterPct = 100;
		int32 EffectsPct = 100;
		int32 AmbiencePct = 100;
		FKey Keys[KeybindActionCount];

		// Screen snapshot
		int32 CurMode = 0;
		int32 CurQuality = 2;
		FIntPoint CurRes = FIntPoint(1280, 720);
		int32 DraftMode = 0;
		int32 DraftQuality = 2;
		FIntPoint DraftRes = FIntPoint(1280, 720);
		int32 PendingMode = 0;
		int32 PendingQuality = 2;
		FIntPoint PendingRes = FIntPoint(1280, 720);
		int32 ResolutionIndex = 0;
		int32 ResolutionCount = 0;
		int32 DisplayConfirmWholeSeconds = 0;
		int32 CardMaxHeightPx = 580;

		bool operator==(const FDesktopSyncKey& Other) const
		{
			if (bValid != Other.bValid
				|| bMenuOpen != Other.bMenuOpen
				|| bResumeOverlayVisible != Other.bResumeOverlayVisible
				|| bDisplayConfirmPending != Other.bDisplayConfirmPending
				|| bExitConfirmOpen != Other.bExitConfirmOpen
				|| bDefaultsConfirmOpen != Other.bDefaultsConfirmOpen
				|| bCapturingKey != Other.bCapturingKey
				|| bOtherPanelBehind != Other.bOtherPanelBehind
				|| bSimulatedScreen != Other.bSimulatedScreen
				|| ActiveTab != Other.ActiveTab
				|| FocusedRow != Other.FocusedRow
				|| ConfirmButtonFocus != Other.ConfirmButtonFocus
				|| CaptureAction != Other.CaptureAction
				|| FeedbackTone != Other.FeedbackTone
				|| FeedbackText != Other.FeedbackText
				|| SensitivityPct != Other.SensitivityPct
				|| bInvertY != Other.bInvertY
				|| bReduceShake != Other.bReduceShake
				|| bNumbers != Other.bNumbers
				|| bNameplates != Other.bNameplates
				|| bCompass != Other.bCompass
				|| bLog != Other.bLog
				|| ScalePct != Other.ScalePct
				|| MasterPct != Other.MasterPct
				|| EffectsPct != Other.EffectsPct
				|| AmbiencePct != Other.AmbiencePct
				|| CurMode != Other.CurMode
				|| CurQuality != Other.CurQuality
				|| CurRes != Other.CurRes
				|| DraftMode != Other.DraftMode
				|| DraftQuality != Other.DraftQuality
				|| DraftRes != Other.DraftRes
				|| PendingMode != Other.PendingMode
				|| PendingQuality != Other.PendingQuality
				|| PendingRes != Other.PendingRes
				|| ResolutionIndex != Other.ResolutionIndex
				|| ResolutionCount != Other.ResolutionCount
				|| DisplayConfirmWholeSeconds != Other.DisplayConfirmWholeSeconds
				|| CardMaxHeightPx != Other.CardMaxHeightPx)
			{
				return false;
			}
			for (int32 i = 0; i < KeybindActionCount; ++i)
			{
				if (Keys[i] != Other.Keys[i])
				{
					return false;
				}
			}
			return true;
		}

		bool operator!=(const FDesktopSyncKey& Other) const { return !(*this == Other); }
	};
}
