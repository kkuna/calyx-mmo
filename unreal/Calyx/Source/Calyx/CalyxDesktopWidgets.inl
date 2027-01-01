#pragma once

#include "CalyxPreferences.h"
#include "CalyxScreen.h"
#include "CalyxTypeface.h"

#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Rendering/DrawElements.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"

#include <initializer_list>

/**
 * Painted vocabulary shared by the pause/settings overlay and the party panels: feathered umber smoke
 * instead of boxes, and tapered strokes (pine needles, a split receiver, a compass) instead of outlines.
 * Everything is drawn from Slate lines and gradients. No textures or materials.
 */
namespace CalyxInk
{
	inline FLinearColor SRGB(uint8 R, uint8 G, uint8 B, float A = 1.0f)
	{
		FLinearColor Color = FLinearColor::FromSRGBColor(FColor(R, G, B, 255));
		Color.A = A;
		return Color;
	}

	inline FLinearColor WithAlpha(const FLinearColor& Color, float AlphaScale)
	{
		return FLinearColor(Color.R, Color.G, Color.B, Color.A * AlphaScale);
	}

	struct FPalette
	{
		FLinearColor Ivory        = SRGB(246, 239, 224, 1.00f);
		FLinearColor IvorySoft    = SRGB(232, 222, 203, 0.94f);
		FLinearColor IvoryMuted   = SRGB(214, 202, 181, 0.78f);
		FLinearColor Shadow       = SRGB(12, 8, 6, 0.86f);

		FLinearColor Umber        = SRGB(27, 19, 14, 1.00f);
		FLinearColor Smoke        = SRGB(17, 15, 14, 1.00f);

		// Sun gold: focus, selection and anything that can be acted on.
		FLinearColor Gold         = SRGB(226, 172, 84, 1.00f);
		FLinearColor GoldBright   = SRGB(252, 214, 134, 1.00f);

		// Verdigris: positive status only (on, online, saved, in your party).
		FLinearColor Verdigris    = SRGB(146, 200, 180, 1.00f);

		// Ember: exit, errors and mutes.
		FLinearColor Ember        = SRGB(214, 104, 74, 1.00f);
		FLinearColor EmberBright  = SRGB(244, 166, 136, 1.00f);
	};

	inline const FPalette& Colors()
	{
		static const FPalette Palette;
		return Palette;
	}

	struct FStop
	{
		float At;
		FLinearColor Color;
	};

	/** Draws in the local space of one widget. Honors render opacity and the disabled effect. */
	class FPen
	{
	public:
		FPen(FSlateWindowElementList& InElements, const FGeometry& InGeometry, const FWidgetStyle& InStyle, bool bEnabled)
			: Size(FVector2f(InGeometry.GetLocalSize()))
			, Elements(InElements)
			, Geometry(InGeometry)
			, Tint(InStyle.GetColorAndOpacityTint())
			, PixelScale(FMath::Max(0.1f, InGeometry.GetAccumulatedLayoutTransform().GetScale()))
			, Effects(bEnabled ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect)
		{
		}

		const FVector2f Size;

		/** Axis-aligned gradient. Stops are fractions of Extent, left to right or top to bottom. */
		void Ramp(int32 Layer, const FVector2f& Pos, const FVector2f& Extent, std::initializer_list<FStop> Stops, bool bAcross, float Opacity = 1.0f) const
		{
			if (Extent.X <= 0.0f || Extent.Y <= 0.0f || Stops.size() == 0)
			{
				return;
			}
			TArray<FSlateGradientStop> Points;
			Points.Reserve(int32(Stops.size()));
			for (const FStop& Stop : Stops)
			{
				Points.Emplace(FVector2f(Stop.At * Extent.X, Stop.At * Extent.Y), WithAlpha(Stop.Color * Tint, Opacity));
			}
			// Unsnapped edges keep neighbouring feather bands watertight at every DPI scale.
			FSlateDrawElement::MakeGradient(
				Elements,
				Layer,
				Geometry.ToPaintGeometry(Extent, FSlateLayoutTransform(Pos)),
				MoveTemp(Points),
				bAcross ? Orient_Vertical : Orient_Horizontal,
				Effects | ESlateDrawEffect::NoPixelSnapping);
		}

		/** A horizontal ramp whose top and bottom edges dissolve, so it never reads as a box. */
		void Mist(int32 Layer, const FVector2f& Pos, const FVector2f& Extent, std::initializer_list<FStop> Stops, float Feather) const
		{
			const float Edge = FMath::Clamp(Feather, 0.0f, Extent.Y * 0.5f);
			Ramp(Layer, FVector2f(Pos.X, Pos.Y + Edge), FVector2f(Extent.X, Extent.Y - Edge * 2.0f), Stops, true);

			const int32 Bands = FMath::Clamp(FMath::CeilToInt(Edge / 2.0f), 0, 20);
			const float BandHeight = Bands > 0 ? Edge / float(Bands) : 0.0f;
			for (int32 i = 0; i < Bands; ++i)
			{
				const float T = (float(i) + 0.5f) / float(Bands);
				const float Opacity = T * T * (3.0f - 2.0f * T);
				Ramp(Layer, FVector2f(Pos.X, Pos.Y + BandHeight * float(i)), FVector2f(Extent.X, BandHeight), Stops, true, Opacity);
				Ramp(Layer, FVector2f(Pos.X, Pos.Y + Extent.Y - BandHeight * float(i + 1)), FVector2f(Extent.X, BandHeight), Stops, true, Opacity);
			}
		}

		void Line(int32 Layer, TArray<FVector2f> Points, TArray<FLinearColor> PointColors, float Thickness) const
		{
			FSlateDrawElement::MakeLines(
				Elements,
				Layer,
				Geometry.ToPaintGeometry(),
				MoveTemp(Points),
				MoveTemp(PointColors),
				Effects,
				Tint,
				true,
				FMath::Max(0.85f, Thickness * PixelScale));
		}

		/** One needle: full weight at the root, thinning out to nothing at the tip. */
		void Needle(int32 Layer, const FVector2f& Root, const FVector2f& Tip, const FLinearColor& Color, float Thickness = 1.5f) const
		{
			const FVector2f Waist = FMath::Lerp(Root, Tip, 0.55f);
			Line(Layer, { Root, Waist }, { Color, WithAlpha(Color, 0.55f) }, Thickness);
			Line(Layer, { Root, Tip }, { WithAlpha(Color, 0.85f), WithAlpha(Color, 0.0f) }, Thickness * 0.55f);
		}

		/** A long pulled stroke, heaviest at Peak (0..1) and gone at both ends. */
		void Taper(int32 Layer, const FVector2f& A, const FVector2f& B, float Peak, const FLinearColor& Color, float Thickness = 1.0f) const
		{
			const FLinearColor Clear = WithAlpha(Color, 0.0f);
			const FVector2f Heart = FMath::Lerp(A, B, Peak);
			Line(Layer, { Heart, A }, { Color, Clear }, Thickness);
			Line(Layer, { Heart, B }, { Color, Clear }, Thickness);
			Line(Layer, { Heart, FMath::Lerp(Heart, A, 0.34f) }, { Color, Clear }, Thickness * 1.9f);
			Line(Layer, { Heart, FMath::Lerp(Heart, B, 0.34f) }, { Color, Clear }, Thickness * 1.9f);
		}

		/** Pine sprig growing from Root along Dir (-1 left, +1 right). */
		void Sprig(int32 Layer, const FVector2f& Root, float Dir, float Length, const FLinearColor& Color) const
		{
			Needle(Layer, Root, Root + FVector2f(Dir * Length, 0.0f), Color, 1.4f);
			static const float At[4] = { 0.10f, 0.28f, 0.47f, 0.66f };
			for (int32 i = 0; i < 4; ++i)
			{
				const FVector2f Joint = Root + FVector2f(Dir * Length * At[i], 0.0f);
				const float Reach = Length * (0.36f - 0.06f * float(i));
				Needle(Layer, Joint, Joint + FVector2f(Dir * Reach, -Reach * 0.50f), Color, 1.1f);
				Needle(Layer, Joint, Joint + FVector2f(Dir * Reach * 0.9f, Reach * 0.56f), Color, 1.1f);
			}
		}

		/** Receiver plate split down its seam. The firing pin shows when it is live. */
		void Receiver(int32 Layer, const FVector2f& Center, float Radius, const FLinearColor& Color, bool bLive) const
		{
			const float Seam = Radius * 0.26f;
			const float Shoulder = Radius * 0.84f;
			for (const float Side : { -1.0f, 1.0f })
			{
				const FVector2f Elbow = Center + FVector2f(Side * Radius, 0.0f);
				Needle(Layer, Elbow, Center + FVector2f(Side * Seam, -Shoulder), Color, 1.7f);
				Needle(Layer, Elbow, Center + FVector2f(Side * Seam, Shoulder), Color, 1.7f);
			}
			if (bLive)
			{
				Needle(Layer, Center, Center + FVector2f(0.0f, -Radius * 0.72f), Color, 2.6f);
				Needle(Layer, Center, Center + FVector2f(0.0f, Radius * 0.72f), Color, 2.6f);
			}
		}

		void Compass(int32 Layer, const FVector2f& Center, float Radius, const FLinearColor& Needles, const FLinearColor& Ring) const
		{
			// Four open arcs, broken where the needles cross.
			for (int32 Quarter = 0; Quarter < 4; ++Quarter)
			{
				TArray<FVector2f> Arc;
				TArray<FLinearColor> ArcColors;
				for (int32 i = 0; i <= 8; ++i)
				{
					const float T = float(i) / 8.0f;
					const float Angle = (float(Quarter) + FMath::Lerp(0.16f, 0.84f, T)) * UE_HALF_PI;
					Arc.Add(Center + FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * (Radius * 0.70f));
					ArcColors.Add(WithAlpha(Ring, FMath::Sin(T * UE_PI)));
				}
				Line(Layer, MoveTemp(Arc), MoveTemp(ArcColors), 1.1f);
			}
			Needle(Layer, Center, Center + FVector2f(0.0f, -Radius), Needles, 2.6f);
			Needle(Layer, Center, Center + FVector2f(0.0f, Radius * 0.78f), WithAlpha(Needles, 0.70f), 1.6f);
			Needle(Layer, Center, Center + FVector2f(-Radius * 0.62f, 0.0f), WithAlpha(Needles, 0.70f), 1.4f);
			Needle(Layer, Center, Center + FVector2f(Radius * 0.62f, 0.0f), WithAlpha(Needles, 0.70f), 1.4f);
		}

	private:
		FSlateWindowElementList& Elements;
		const FGeometry& Geometry;
		FLinearColor Tint;
		float PixelScale;
		ESlateDrawEffect Effects;
	};

	enum class EInkMark : uint8
	{
		Receiver,      // live
		ReceiverOpen,  // idle
		Compass,
		ChevronLeft,
		ChevronRight,
		Cross,
		Rule,          // centered taper with a receiver at its heart
		RuleLeft,      // taper that starts with a pine sprig and trails off right
		Hair,          // faint full-width taper
		Meter,         // solid pull, used as a remaining-time fill
		Stem,          // vertical needle pair beside a line of text
	};

	class SInkMark final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SInkMark)
			: _Mark(EInkMark::Receiver)
			, _Size(FVector2D(12.0, 12.0))
			, _Color(Colors().Gold)
		{
			_Visibility = EVisibility::HitTestInvisible;
		}
			SLATE_ARGUMENT(EInkMark, Mark)
			SLATE_ARGUMENT(FVector2D, Size)
			SLATE_ARGUMENT(FLinearColor, Color)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Mark = InArgs._Mark;
			Extent = InArgs._Size;
			Color = InArgs._Color;
		}

		void Set(EInkMark InMark, const FLinearColor& InColor)
		{
			if (Mark != InMark || Color != InColor)
			{
				Mark = InMark;
				Color = InColor;
				Invalidate(EInvalidateWidgetReason::Paint);
			}
		}

		void SetColor(const FLinearColor& InColor) { Set(Mark, InColor); }

		virtual FVector2D ComputeDesiredSize(float) const override { return Extent; }

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			const FPen Pen(OutDrawElements, AllottedGeometry, InWidgetStyle, ShouldBeEnabled(bParentEnabled));
			const FVector2f C = Pen.Size * 0.5f;
			const float R = FMath::Min(C.X, C.Y);
			switch (Mark)
			{
			case EInkMark::Receiver:     Pen.Receiver(LayerId, C, R, Color, true); break;
			case EInkMark::ReceiverOpen: Pen.Receiver(LayerId, C, R, Color, false); break;
			case EInkMark::Compass:      Pen.Compass(LayerId, C, R, Color, WithAlpha(Colors().Ivory, 0.60f)); break;
			case EInkMark::ChevronLeft:
			case EInkMark::ChevronRight:
			{
				const float Dir = Mark == EInkMark::ChevronLeft ? -1.0f : 1.0f;
				const FVector2f Nose = C + FVector2f(Dir * R * 0.55f, 0.0f);
				Pen.Needle(LayerId, Nose, C + FVector2f(-Dir * R * 0.55f, -R * 1.05f), Color, 2.0f);
				Pen.Needle(LayerId, Nose, C + FVector2f(-Dir * R * 0.55f, R * 1.05f), Color, 2.0f);
				break;
			}
			case EInkMark::Cross:
				for (const float X : { -1.0f, 1.0f })
				{
					Pen.Needle(LayerId, C, C + FVector2f(X * R, -R), Color, 1.6f);
					Pen.Needle(LayerId, C, C + FVector2f(X * R, R), Color, 1.6f);
				}
				break;
			case EInkMark::Rule:
			{
				const float Gap = 13.0f;
				Pen.Needle(LayerId, FVector2f(C.X - Gap, C.Y), FVector2f(0.0f, C.Y), Color, 1.3f);
				Pen.Needle(LayerId, FVector2f(C.X + Gap, C.Y), FVector2f(Pen.Size.X, C.Y), Color, 1.3f);
				Pen.Receiver(LayerId, C, 6.0f, Color, true);
				break;
			}
			case EInkMark::RuleLeft:
				Pen.Sprig(LayerId, FVector2f(0.0f, C.Y), 1.0f, 46.0f, Color);
				Pen.Needle(LayerId, FVector2f(34.0f, C.Y), FVector2f(Pen.Size.X, C.Y), WithAlpha(Color, 0.60f), 1.1f);
				break;
			case EInkMark::Hair:
				Pen.Taper(LayerId, FVector2f(0.0f, C.Y), FVector2f(Pen.Size.X, C.Y), 0.22f, Color, 0.9f);
				break;
			case EInkMark::Meter:
				Pen.Line(LayerId, { FVector2f(0.0f, C.Y), FVector2f(Pen.Size.X, C.Y) }, { WithAlpha(Color, 0.30f), Color }, 2.6f);
				break;
			case EInkMark::Stem:
				Pen.Needle(LayerId, C, FVector2f(C.X, 0.0f), Color, 2.0f);
				Pen.Needle(LayerId, C, FVector2f(C.X, Pen.Size.Y), Color, 2.0f);
				break;
			}
			return LayerId + 1;
		}

	private:
		EInkMark Mark = EInkMark::Receiver;
		FVector2D Extent = FVector2D::ZeroVector;
		FLinearColor Color = FLinearColor::White;
	};

	enum class EInkSurface : uint8
	{
		None,
		Row,         // a hair line beneath, nothing else
		RowFocus,    // warm light from the left with a needle tuft
		RowCapture,  // the same light, held brighter while waiting for a key
		NoticeInfo,
		NoticeWarn,
		NoticeError,
		Passive,     // smoke behind one line of text over the live world
		SlabLeft,    // panel rooted in the left screen edge
		SlabRight,   // panel rooted in the right screen edge
		Band,        // modal: a drift of smoke across the middle
	};

	/** Content holder that paints one of the surfaces above. Same layout and hit testing as a plain border. */
	class SInkSurface final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SInkSurface) : _Kind(EInkSurface::None), _Padding(FMargin(0.0f)) {}
			SLATE_ARGUMENT(EInkSurface, Kind)
			SLATE_ARGUMENT(FMargin, Padding)
			SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Kind = InArgs._Kind;
			ChildSlot.Padding(InArgs._Padding)[ InArgs._Content.Widget ];
		}

		void SetKind(EInkSurface InKind)
		{
			if (Kind != InKind)
			{
				Kind = InKind;
				Invalidate(EInvalidateWidgetReason::Paint);
			}
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			const FPalette& P = Colors();
			const FPen Pen(OutDrawElements, AllottedGeometry, InWidgetStyle, ShouldBeEnabled(bParentEnabled));
			const FVector2f S = Pen.Size;
			const FVector2f Origin = FVector2f::ZeroVector;

			auto Notice = [&](const FLinearColor& Accent)
			{
				Pen.Mist(LayerId, Origin, S, { { 0.0f, WithAlpha(P.Umber, 0.78f) }, { 0.62f, WithAlpha(P.Umber, 0.60f) }, { 1.0f, WithAlpha(P.Umber, 0.0f) } }, 8.0f);
				Pen.Mist(LayerId, Origin, S, { { 0.0f, WithAlpha(Accent, 0.16f) }, { 0.55f, WithAlpha(Accent, 0.0f) } }, 8.0f);
				const FVector2f Heart(1.5f, S.Y * 0.5f);
				Pen.Needle(LayerId + 1, Heart, FVector2f(1.5f, 2.0f), Accent, 2.4f);
				Pen.Needle(LayerId + 1, Heart, FVector2f(1.5f, S.Y - 2.0f), Accent, 2.4f);
			};

			auto FocusRow = [&](float Light, const FLinearColor& Accent)
			{
				Pen.Mist(LayerId, Origin, S, { { 0.0f, WithAlpha(P.Gold, Light) }, { 0.42f, WithAlpha(P.Gold, Light * 0.42f) }, { 1.0f, WithAlpha(P.Gold, 0.0f) } }, 12.0f);
				Pen.Taper(LayerId + 1, FVector2f(0.0f, S.Y - 1.0f), FVector2f(S.X, S.Y - 1.0f), 0.08f, WithAlpha(Accent, 0.85f), 1.0f);
				const FVector2f Root(2.0f, S.Y * 0.5f);
				Pen.Needle(LayerId + 1, Root, Root + FVector2f(13.0f, 0.0f), Accent, 2.2f);
				Pen.Needle(LayerId + 1, Root, Root + FVector2f(10.0f, -6.0f), Accent, 1.6f);
				Pen.Needle(LayerId + 1, Root, Root + FVector2f(10.0f, 6.5f), Accent, 1.6f);
			};

			switch (Kind)
			{
			case EInkSurface::None:
				break;
			case EInkSurface::Row:
				Pen.Taper(LayerId, FVector2f(0.0f, S.Y - 1.0f), FVector2f(S.X, S.Y - 1.0f), 0.18f, WithAlpha(P.Ivory, 0.13f), 0.8f);
				break;
			case EInkSurface::RowFocus:   FocusRow(0.20f, P.Gold); break;
			case EInkSurface::RowCapture: FocusRow(0.34f, P.GoldBright); break;
			case EInkSurface::NoticeInfo:  Notice(P.Verdigris); break;
			case EInkSurface::NoticeWarn:  Notice(P.Gold); break;
			case EInkSurface::NoticeError: Notice(P.Ember); break;
			case EInkSurface::Passive:
				Pen.Mist(LayerId, FVector2f(-14.0f, -3.0f), S + FVector2f(14.0f, 6.0f), { { 0.0f, WithAlpha(P.Smoke, 0.66f) }, { 0.55f, WithAlpha(P.Smoke, 0.48f) }, { 1.0f, WithAlpha(P.Smoke, 0.0f) } }, 6.0f);
				break;
			case EInkSurface::SlabLeft:
				// Bleeds to the screen edge on one side and dissolves into the world on the other.
				Pen.Mist(LayerId, FVector2f(-28.0f, -18.0f), S + FVector2f(118.0f, 36.0f), { { 0.0f, WithAlpha(P.Umber, 0.88f) }, { 0.56f, WithAlpha(P.Umber, 0.84f) }, { 0.84f, WithAlpha(P.Smoke, 0.74f) }, { 1.0f, WithAlpha(P.Smoke, 0.0f) } }, 26.0f);
				break;
			case EInkSurface::SlabRight:
				Pen.Mist(LayerId, FVector2f(-90.0f, -22.0f), S + FVector2f(118.0f, 48.0f), { { 0.0f, WithAlpha(P.Smoke, 0.0f) }, { 0.17f, WithAlpha(P.Smoke, 0.76f) }, { 0.40f, WithAlpha(P.Umber, 0.84f) }, { 1.0f, WithAlpha(P.Umber, 0.88f) } }, 26.0f);
				break;
			case EInkSurface::Band:
				Pen.Mist(LayerId, FVector2f(-220.0f, -26.0f), S + FVector2f(440.0f, 52.0f), { { 0.0f, WithAlpha(P.Smoke, 0.0f) }, { 0.26f, WithAlpha(P.Umber, 0.86f) }, { 0.74f, WithAlpha(P.Umber, 0.86f) }, { 1.0f, WithAlpha(P.Smoke, 0.0f) } }, 34.0f);
				break;
			}

			return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 2, InWidgetStyle, bParentEnabled);
		}

	private:
		EInkSurface Kind = EInkSurface::None;
	};

	/** Full-screen shade. Menu keeps the far side of the world clear; Hush dims evenly behind a modal. */
	class SInkVeil final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SInkVeil) : _bMenu(false) {}
			SLATE_ARGUMENT(bool, bMenu)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs) { bMenu = InArgs._bMenu; }

		/** Local X where the menu column ends and the shade starts to lift. */
		void SetEdge(float InEdge)
		{
			if (!FMath::IsNearlyEqual(Edge, InEdge, 0.5f))
			{
				Edge = InEdge;
				Invalidate(EInvalidateWidgetReason::Paint);
			}
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			const FPalette& P = Colors();
			const FPen Pen(OutDrawElements, AllottedGeometry, InWidgetStyle, true);
			const FVector2f S = Pen.Size;
			const FVector2f Origin = FVector2f::ZeroVector;
			if (bMenu)
			{
				const float E = FMath::Clamp(Edge / FMath::Max(1.0f, S.X), 0.30f, 0.96f);
				Pen.Ramp(LayerId, Origin, S, {
					{ 0.0f, WithAlpha(P.Umber, 0.88f) },
					{ E * 0.62f, WithAlpha(P.Umber, 0.82f) },
					{ E, WithAlpha(P.Umber, 0.66f) },
					{ FMath::Lerp(E, 1.0f, 0.55f), WithAlpha(P.Smoke, 0.30f) },
					{ 1.0f, WithAlpha(P.Smoke, 0.14f) } }, true);
				Pen.Ramp(LayerId, Origin, FVector2f(S.X, S.Y * 0.22f), { { 0.0f, WithAlpha(P.Smoke, 0.46f) }, { 1.0f, WithAlpha(P.Smoke, 0.0f) } }, false);
				Pen.Ramp(LayerId, FVector2f(0.0f, S.Y * 0.74f), FVector2f(S.X, S.Y * 0.26f), { { 0.0f, WithAlpha(P.Smoke, 0.0f) }, { 1.0f, WithAlpha(P.Smoke, 0.54f) } }, false);
			}
			else
			{
				Pen.Ramp(LayerId, Origin, S, { { 0.0f, WithAlpha(P.Smoke, 0.52f) }, { 0.5f, WithAlpha(P.Umber, 0.36f) }, { 1.0f, WithAlpha(P.Smoke, 0.60f) } }, false);
			}
			return LayerId + 1;
		}

	private:
		float Edge = 1040.0f;
		bool bMenu = false;
	};

	inline const FButtonStyle& BlankButton()
	{
		static const FButtonStyle Blank = []()
		{
			FButtonStyle Style;
			Style.SetNormal(FSlateNoResource());
			Style.SetHovered(FSlateNoResource());
			Style.SetPressed(FSlateNoResource());
			Style.SetDisabled(FSlateNoResource());
			Style.SetNormalPadding(FMargin(0.0f));
			Style.SetPressedPadding(FMargin(0.0f, 1.0f, 0.0f, -1.0f));
			return Style;
		}();
		return Blank;
	}

	/** A real SButton with no plate: lettering, a pulled stroke beneath it, and light on hover or selection. */
	class SInkButton final : public SButton
	{
	public:
		SLATE_BEGIN_ARGS(SInkButton)
			: _Accent(Colors().Gold)
			, _Padding(FMargin(12.0f, 7.0f))
			, _HAlign(HAlign_Center)
			, _ClickMethod(EButtonClickMethod::DownAndUp)
			, _bRule(true)
			, _bWide(false)
		{
		}
			SLATE_ARGUMENT(FLinearColor, Accent)
			SLATE_ARGUMENT(FMargin, Padding)
			SLATE_ARGUMENT(EHorizontalAlignment, HAlign)
			SLATE_ARGUMENT(EButtonClickMethod::Type, ClickMethod)
			/** Show a faint resting stroke so the lettering reads as an action. */
			SLATE_ARGUMENT(bool, bRule)
			/** Full-width rows take their light from the left edge. */
			SLATE_ARGUMENT(bool, bWide)
			SLATE_EVENT(FOnClicked, OnClicked)
			SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Accent = InArgs._Accent;
			bRule = InArgs._bRule;
			bWide = InArgs._bWide;
			SButton::Construct(SButton::FArguments()
				.ButtonStyle(&BlankButton())
				.ContentPadding(InArgs._Padding)
				.HAlign(InArgs._HAlign)
				.VAlign(VAlign_Center)
				.ClickMethod(InArgs._ClickMethod)
				.IsFocusable(false)
				.OnClicked(InArgs._OnClicked)
				[
					InArgs._Content.Widget
				]);
		}

		void SetSelected(bool bInSelected)
		{
			if (bSelected != bInSelected)
			{
				bSelected = bInSelected;
				Invalidate(EInvalidateWidgetReason::Paint);
			}
		}

		void SetAccent(const FLinearColor& InAccent)
		{
			if (Accent != InAccent)
			{
				Accent = InAccent;
				Invalidate(EInvalidateWidgetReason::Paint);
			}
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			const bool bLive = ShouldBeEnabled(bParentEnabled);
			const bool bHot = bLive && IsHovered();
			const FPen Pen(OutDrawElements, AllottedGeometry, InWidgetStyle, bLive);
			const FVector2f S = Pen.Size;
			const FLinearColor Clear = WithAlpha(Accent, 0.0f);
			const float Light = (bSelected ? 0.15f : 0.0f) + (bHot ? (IsPressed() ? 0.20f : 0.12f) : 0.0f);

			if (Light > 0.0f)
			{
				if (bWide)
				{
					Pen.Mist(LayerId, FVector2f::ZeroVector, S, { { 0.0f, WithAlpha(Accent, Light) }, { 0.7f, Clear } }, 12.0f);
				}
				else
				{
					Pen.Mist(LayerId, FVector2f::ZeroVector, S, { { 0.0f, Clear }, { 0.5f, WithAlpha(Accent, Light) }, { 1.0f, Clear } }, 10.0f);
				}
			}
			if (!bWide && bLive)
			{
				const float Y = S.Y - 1.5f;
				if (bSelected || bHot)
				{
					Pen.Taper(LayerId + 1, FVector2f(0.0f, Y), FVector2f(S.X, Y), 0.42f, Accent, bSelected ? 1.3f : 1.0f);
				}
				else if (bRule)
				{
					Pen.Taper(LayerId + 1, FVector2f(S.X * 0.12f, Y), FVector2f(S.X * 0.88f, Y), 0.42f, WithAlpha(Accent, 0.42f), 0.8f);
				}
			}
			return SButton::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 2, InWidgetStyle, bParentEnabled);
		}

	private:
		FLinearColor Accent = FLinearColor::White;
		bool bRule = true;
		bool bWide = false;
		bool bSelected = false;
	};

	/** Stock slider input and value mapping, drawn as a pulled line with a receiver for a handle. */
	class SInkSlider final : public SSlider
	{
	public:
		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			const FPalette& P = Colors();
			const FPen Pen(OutDrawElements, AllottedGeometry, InWidgetStyle, ShouldBeEnabled(bParentEnabled));
			const FVector2f S = Pen.Size;
			const float Inset = HandleWidth; // matches SSlider's indented handle travel
			const float Y = S.Y * 0.5f;
			const float X = FMath::Lerp(Inset, S.X - Inset, FMath::Clamp(GetNormalizedValue(), 0.0f, 1.0f));
			const bool bHot = IsHovered() || HasMouseCapture();

			Pen.Line(LayerId, { FVector2f(Inset, Y), FVector2f(S.X - Inset, Y) }, { WithAlpha(P.Ivory, 0.34f), WithAlpha(P.Ivory, 0.16f) }, 1.0f);
			Pen.Needle(LayerId, FVector2f(S.X - Inset, Y), FVector2f(S.X - Inset, Y - 6.0f), WithAlpha(P.Ivory, 0.40f), 1.0f);
			if (X - Inset > 1.0f)
			{
				Pen.Line(LayerId + 1, { FVector2f(Inset, Y), FVector2f(X, Y) }, { WithAlpha(P.Gold, 0.25f), P.Gold }, 2.4f);
			}
			Pen.Receiver(LayerId + 2, FVector2f(X, Y), bHot ? 9.5f : 8.0f, bHot ? P.GoldBright : P.Gold, true);
			return LayerId + 3;
		}

		static constexpr float HandleWidth = 14.0f;
	};

	inline FSliderStyle MakeSliderStyle()
	{
		// Never drawn. The image sizes define SSlider's handle travel and hit area.
		const FSlateNoResource Handle(FVector2f(SInkSlider::HandleWidth, 22.0f));
		FSliderStyle Style;
		Style
			.SetNormalBarImage(FSlateNoResource())
			.SetHoveredBarImage(FSlateNoResource())
			.SetDisabledBarImage(FSlateNoResource())
			.SetNormalThumbImage(Handle)
			.SetHoveredThumbImage(Handle)
			.SetDisabledThumbImage(Handle)
			.SetBarThickness(2.0f);
		return Style;
	}

	inline FScrollBoxStyle MakeScrollBoxStyle()
	{
		FScrollBoxStyle Style = FScrollBoxStyle::GetDefault();
		Style
			.SetTopShadowBrush(FSlateNoResource())
			.SetBottomShadowBrush(FSlateNoResource())
			.SetLeftShadowBrush(FSlateNoResource())
			.SetRightShadowBrush(FSlateNoResource());
		return Style;
	}

	inline FScrollBarStyle MakeScrollBarStyle()
	{
		const FPalette& P = Colors();
		FScrollBarStyle Style = FScrollBarStyle::GetDefault();
		Style
			.SetHorizontalBackgroundImage(FSlateNoResource())
			.SetVerticalBackgroundImage(FSlateNoResource())
			.SetVerticalTopSlotImage(FSlateNoResource())
			.SetVerticalBottomSlotImage(FSlateNoResource())
			.SetHorizontalTopSlotImage(FSlateNoResource())
			.SetHorizontalBottomSlotImage(FSlateNoResource())
			.SetNormalThumbImage(FSlateRoundedBoxBrush(WithAlpha(P.Gold, 0.42f), 2.0f))
			.SetHoveredThumbImage(FSlateRoundedBoxBrush(WithAlpha(P.Gold, 0.75f), 2.0f))
			.SetDraggedThumbImage(FSlateRoundedBoxBrush(P.GoldBright, 2.0f));
		return Style;
	}
}

/**
 * Private typography, formatting, and sync-key helpers for CalyxDesktop.cpp. Zero world globals.
 * CalyxSocialPanel.cpp includes this file for the CalyxInk widgets above.
 */
namespace CalyxDesktopUI
{
	// Renders above CalyxSocialPanel (20) and CalyxProfilePanel (25), including when opened from the Start Screen.
	constexpr int32 OverlayZOrder = 40;

	constexpr float CardWidth = 900.0f;
	constexpr float CardDefaultMaxHeight = 860.0f;
	constexpr float CardMinMaxHeight = 310.0f;
	constexpr float ModalWidth = 520.0f;
	constexpr float ResumeCardWidth = 520.0f;
	constexpr float ControlWidth = 356.0f;     // shared left edge for every setting control
	constexpr float CountdownWidth = 420.0f;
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
	constexpr int32 DisplayRowCount = 6;
	constexpr int32 AudioRowCount = 3;
	constexpr int32 KeybindActionCount = int32(ECalBind::Count);
	constexpr int32 KeybindsRowCount = KeybindActionCount + 1; // every bind + the Reset Keybinds row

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

	inline const TCHAR* SafeText(const TCHAR* Raw)
	{
		return Raw ? Raw : TEXT("");
	}

	inline float SnapStep(float Value, float MinVal, float MaxVal, float Step)
	{
		const float Snapped = FMath::RoundToFloat(Value / Step) * Step;
		return FMath::Clamp(Snapped, MinVal, MaxVal);
	}

	inline bool ScreensEqual(const FCalScreen& A, const FCalScreen& B)
	{
		return A.Mode == B.Mode
			&& A.Quality == B.Quality
			&& A.Resolution == B.Resolution
			&& A.FrameCap == B.FrameCap;
	}

	inline const TCHAR* TabName(EDesktopTab Tab)
	{
		switch (Tab)
		{
		case EDesktopTab::Game:     return TEXT("Game");
		case EDesktopTab::Gameplay: return TEXT("Gameplay");
		case EDesktopTab::Display:  return TEXT("Display");
		case EDesktopTab::Audio:    return TEXT("Audio");
		case EDesktopTab::Keybinds: return TEXT("Keybinds");
		default:                    return TEXT("Menu");
		}
	}

	inline const TCHAR* ScreenModeName(int32 Mode)
	{
		switch (Mode)
		{
		case 1:  return TEXT("Borderless Fullscreen");
		case 2:  return TEXT("Exclusive Fullscreen");
		default: return TEXT("Windowed");
		}
	}

	inline const TCHAR* ScreenModeShort(int32 Mode)
	{
		switch (Mode)
		{
		case 1:  return TEXT("Borderless");
		case 2:  return TEXT("Exclusive");
		default: return TEXT("Windowed");
		}
	}

	inline const TCHAR* QualityName(int32 Quality)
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

	inline FString FormatResolution(const FIntPoint& Res)
	{
		return FString::Printf(TEXT("%d \u00D7 %d"), FMath::Max(1, Res.X), FMath::Max(1, Res.Y));
	}

	// The frame limit row's choices, in the order shown.
	inline constexpr int32 FrameCaps[] = { 0, 30, 60, 120, FCalScreen::FollowDisplay };

	inline FString FormatScreenSummary(const FCalScreen& Screen)
	{
		FString Summary = FString::Printf(
			TEXT("%s  \u00B7  %s  \u00B7  %s"),
			ScreenModeShort(Screen.Mode),
			*FormatResolution(Screen.Resolution),
			QualityName(Screen.Quality));
		if (!FCalScreen::VSync())
		{
			const int32 Frames = Screen.FrameCap == FCalScreen::FollowDisplay ? FCalScreen::DisplayCap() : Screen.FrameCap;
			Summary += Frames > 0 ? FString::Printf(TEXT("  \u00B7  %d fps"), Frames) : FString(TEXT("  \u00B7  no frame limit"));
		}
		return Summary;
	}

	inline FString FormatPercent(float Value, bool bShowMutedAtZero = false)
	{
		const int32 Pct = FMath::RoundToInt(FMath::Clamp(Value, 0.0f, 3.0f) * 100.0f);
		if (bShowMutedAtZero && Pct <= 0)
		{
			return TEXT("Muted");
		}
		return FString::Printf(TEXT("%d%%"), Pct);
	}

	inline FString FormatSensitivity(float Value)
	{
		return FString::Printf(TEXT("%.2f\u00D7"), FMath::Clamp(Value, SensitivityMin, SensitivityMax));
	}

	inline int32 RowCountForTab(EDesktopTab Tab)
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

	using CalyxInk::WithAlpha;

	struct FDesktopStyle
	{
		CalyxInk::FPalette Colors;

		FSliderStyle SliderStyle = CalyxInk::MakeSliderStyle();
		FScrollBoxStyle ScrollBoxStyle = CalyxInk::MakeScrollBoxStyle();
		FScrollBarStyle ScrollBarStyle = CalyxInk::MakeScrollBarStyle();

		FSlateFontInfo FontHero      = CalyxTypeface::Title(32.0f);
		FSlateFontInfo FontTitle     = CalyxTypeface::Title(24.0f);
		FSlateFontInfo FontAction    = CalyxTypeface::Title(20.0f);
		FSlateFontInfo FontTab       = CalyxTypeface::Title(16.0f);
		FSlateFontInfo FontSection   = CalyxTypeface::Title(14.0f);
		FSlateFontInfo FontBody      = CalyxTypeface::Body(12.5f);
		FSlateFontInfo FontBodyBold  = CalyxTypeface::Body(12.5f, true);
		FSlateFontInfo FontSmall     = CalyxTypeface::Body(11.5f);
		FSlateFontInfo FontSmallBold = CalyxTypeface::Body(11.5f, true);
		FSlateFontInfo FontLabel     = CalyxTypeface::Body(11.5f, true);
		FSlateFontInfo FontMicro     = CalyxTypeface::Body(10.5f);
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
		int32 CurCap = 0, DraftCap = 0, PendingCap = 0;
		int32 ResolutionIndex = 0;
		int32 ResolutionCount = 0;
		int32 DisplayConfirmWholeSeconds = 0;
		int32 CardMaxHeightPx = 860;
		int32 CardLeftPx = 0;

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
				|| CurCap != Other.CurCap || DraftCap != Other.DraftCap || PendingCap != Other.PendingCap
				|| ResolutionIndex != Other.ResolutionIndex
				|| ResolutionCount != Other.ResolutionCount
				|| DisplayConfirmWholeSeconds != Other.DisplayConfirmWholeSeconds
				|| CardMaxHeightPx != Other.CardMaxHeightPx
				|| CardLeftPx != Other.CardLeftPx)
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
