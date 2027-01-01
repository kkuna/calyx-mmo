// The pieces of the character sheet: where the paper doll stands, item tiles, item cards and the words on them.
// Included by CalyxProfilePanel.cpp after its small Slate builders.

namespace CalyxProfileUI
{
	// One index runs over everything that can hold an item: the seven worn slots first, then the pack.
	constexpr ECalSlot EquipOrder[] = { ECalSlot::Primary, ECalSlot::Secondary, ECalSlot::Head, ECalSlot::Chest, ECalSlot::Gloves, ECalSlot::Legs, ECalSlot::Back };
	constexpr int32 EquipTiles = UE_ARRAY_COUNT(EquipOrder);
	constexpr int32 SheetTiles = EquipTiles + CalyxGear::BagSize;
	constexpr int32 MaxSocketPips = 3;
	static_assert(EquipTiles == FirstPackTile, "The pack starts right after the worn slots.");

	static const FCalItemRow* TileRow(const FCalProgress& Saved, int32 Index)
	{
		if (Index < 0 || Index >= SheetTiles) return nullptr;
		if (Index < EquipTiles) return CalyxGear::Worn(Saved, EquipOrder[Index]);
		int32 Cell = EquipTiles;
		for (const FCalItemRow& Row : Saved.Items)
		{
			if (Row.Equipped == ECalSlot::None && Row.Kind != ECalItem::None && Cell++ == Index) return &Row;
		}
		return nullptr;
	}

	// What she wears now in the place this piece would take. Another weapon type has no such place outside the armory.
	static const FCalItemRow* WornRival(const FCalProgress& Saved, const FCalItemRow& Row)
	{
		if (Row.Equipped != ECalSlot::None || !CalyxGear::IsGear(Row.Kind)) return nullptr;
		if (!CalyxGear::IsWeapon(Row.Kind)) return CalyxGear::Worn(Saved, CalyxGear::Info(Row.Kind).Slot);
		for (const ECalSlot Slot : { ECalSlot::Primary, ECalSlot::Secondary })
		{
			if (const FCalItemRow* Held = CalyxGear::Worn(Saved, Slot); Held && Held->Kind == Row.Kind) return Held;
		}
		return nullptr;
	}

	static bool IsWearable(const FCalProgress& Saved, const FCalItemRow& Row)
	{
		return Row.Equipped == ECalSlot::None && CalyxGear::IsGear(Row.Kind) && (!CalyxGear::IsWeapon(Row.Kind) || WornRival(Saved, Row));
	}

	static FLinearColor CoilColor(ECalItem Coil)
	{
		switch (Coil)
		{
		case ECalItem::FocusCoil:   return SRGB(255, 205, 92);
		case ECalItem::FrostCoil:   return SRGB(140, 214, 255);
		case ECalItem::TearCoil:    return SRGB(255, 118, 150);
		case ECalItem::MendingCoil: return SRGB(142, 232, 150);
		default:                    return SRGB(217, 207, 189);
		}
	}

	// ---------------- Words

	struct FTipLine
	{
		FString Left, Right;
		FLinearColor LeftColor = FLinearColor::White, RightColor = FLinearColor::White;
	};
	using FTipLines = TArray<FTipLine, TInlineAllocator<16>>;

	static FString Percent(float Scale)
	{
		const float Value = FMath::RoundToFloat(Scale * 1000.0f) * 0.1f;
		return FMath::IsNearlyEqual(Value, FMath::RoundToFloat(Value), 0.04f)
			? FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Value)) : FString::Printf(TEXT("%.1f%%"), Value);
	}

	// Every stat as the sheet lists it. Lower is better for damage taken and cooldown. More threat is neither.
	struct FStatView { const TCHAR* Label; float FCalGearStats::* Scale; int32 Good; };
	constexpr FStatView ScaleStats[] =
	{
		{ TEXT("Weapon damage"),    &FCalGearStats::HitScale,       1 },
		{ TEXT("Weakpoint damage"), &FCalGearStats::WeakScale,      1 },
		{ TEXT("Part tear"),        &FCalGearStats::TearScale,      1 },
		{ TEXT("Frost buildup"),    &FCalGearStats::FrostScale,     1 },
		{ TEXT("Damage taken"),     &FCalGearStats::DamageTaken,   -1 },
		{ TEXT("Healing"),          &FCalGearStats::HealingScale,   1 },
		{ TEXT("Stamina regen"),    &FCalGearStats::RegenScale,     1 },
		{ TEXT("Skill cooldown"),   &FCalGearStats::CooldownScale, -1 },
		{ TEXT("Threat"),           &FCalGearStats::ThreatScale,    0 },
	};

	static FString Signed(const FString& Size, bool bMore) { return (bMore ? TEXT("+") : TEXT("\u2212")) + Size; }
	static FLinearColor Verdict(const FPalette& P, int32 Good) { return Good > 0 ? P.Better : Good < 0 ? P.Worse : P.IvorySoft; }

	static void CompareStats(const FPalette& P, const FCalGearStats& Now, const FCalGearStats& Then, FTipLines& Out)
	{
		auto Whole = [&](const TCHAR* Label, int32 Difference)
		{
			if (Difference != 0) Out.Add({ Label, Signed(FString::FromInt(FMath::Abs(Difference)), Difference > 0), P.IvorySoft, Verdict(P, Difference) });
		};
		Whole(TEXT("Armor"), Then.Armor - Now.Armor);
		Whole(TEXT("Power"), Then.Power - Now.Power);
		for (const FStatView& Stat : ScaleStats)
		{
			const float Difference = Then.*Stat.Scale - Now.*Stat.Scale;
			if (FMath::Abs(Difference) < 0.0005f) continue;
			Out.Add({ Stat.Label, Signed(Percent(FMath::Abs(Difference)), Difference > 0.0f), P.IvorySoft, Verdict(P, Difference > 0.0f ? Stat.Good : -Stat.Good) });
		}
		if (Out.IsEmpty()) Out.Add({ TEXT("No stat change"), FString(), P.IvoryMuted });
	}

	static FString QualityLine(const FCalItemRow& Row)
	{
		if (CalyxGear::IsGear(Row.Kind)) return FString::Printf(TEXT("%s  \u00B7  Item level %d"), CalyxGear::QualityName(CalyxGear::Quality(Row)), CalyxGear::ItemLevel(Row));
		if (CalyxGear::IsCoil(Row.Kind)) return FString::Printf(TEXT("%s coil"), CalyxGear::QualityName(CalyxGear::Quality(Row)));
		return Row.Kind == ECalItem::HealingSalve ? TEXT("Consumable") : TEXT("Crafting material");
	}

	static FString PlaceLine(const FCalItemRow& Row)
	{
		const FCalItemInfo& Info = CalyxGear::Info(Row.Kind);
		ECalyxWeapon Weapon = ECalyxWeapon::Spear;
		if (TryWeaponFromItem(Row.Kind, Weapon)) return Row.Equipped == ECalSlot::None ? TEXT("Weapon") : FString::Printf(TEXT("Weapon, %s"), *FString(SlotLabel(Row.Equipped)).ToLower());
		return Info.Slot == ECalSlot::None ? FString() : FString(SlotLabel(Info.Slot));
	}

	static FString BuildLine(const FCalItemRow& Row)
	{
		ECalyxWeapon Weapon = ECalyxWeapon::Spear;
		return TryWeaponFromItem(Row.Kind, Weapon) ? SafeText(CalyxWeapons::WeaponInfo(Weapon).Role) : WeightName(CalyxGear::Info(Row.Kind).Weight);
	}

	static FString CoilEffect(ECalItem Coil)
	{
		switch (Coil)
		{
		case ECalItem::FocusCoil:   return TEXT("+15% weakpoint damage");
		case ECalItem::FrostCoil:   return TEXT("+20% frost buildup");
		case ECalItem::TearCoil:    return TEXT("+12% part tear");
		case ECalItem::MendingCoil: return TEXT("+10% healing, +5% stamina");
		default:                    return FString();
		}
	}

	// The body of an item card, top to bottom. Title, quality and place stand above it in every card.
	static void DescribeItem(const FPalette& P, const FCalProgress& Saved, const FCalGearStats& Stats, const FCalItemRow& Row, FTipLines& Out)
	{
		const FCalItemInfo& Info = CalyxGear::Info(Row.Kind);
		if (CalyxGear::IsGear(Row.Kind))
		{
			if (const int32 Armor = CalyxGear::Armor(Row); Armor > 0) Out.Add({ FString::Printf(TEXT("%d Armor"), Armor), FString(), P.Ivory });
			if (const int32 Power = CalyxGear::Power(Row); Power > 0) Out.Add({ FString::Printf(TEXT("%d Power"), Power), FString(), P.Ivory });
			for (const FCalAffix& Affix : Row.Affixes) Out.Add({ CalyxGear::AffixText(Affix), FString(), P.Better });
			for (int32 Socket = 0; Socket < Info.Sockets; ++Socket)
			{
				if (Row.Coils.IsValidIndex(Socket)) Out.Add({ SafeText(CalyxGear::Info(Row.Coils[Socket]).Name), CoilEffect(Row.Coils[Socket]), CoilColor(Row.Coils[Socket]), P.IvorySoft });
				else Out.Add({ TEXT("Empty coil socket"), FString(), P.IvoryMuted });
			}
		}
		else if (CalyxGear::IsCoil(Row.Kind))
		{
			Out.Add({ CoilEffect(Row.Kind), FString(), P.Better });
			if (Info.Power > 0) Out.Add({ FString::Printf(TEXT("+%d power"), Info.Power), FString(), P.Better });
			Out.Add({ TEXT("Fits a weapon or chest socket"), FString(), P.IvoryMuted });
		}
		else if (Row.Kind == ECalItem::HealingSalve)
		{
			Out.Add({ FString::Printf(TEXT("Restores up to %d HP"), CalyxGear::SalveAmount(Stats)), FString(), P.Better });
		}
		else
		{
			Out.Add({ TEXT("Nell brews it into Healing Salves"), FString(), P.IvorySoft });
		}
		if (const int32 Needs = CalyxGear::IsGear(Row.Kind) ? CalyxGear::RequiredLevel(Row) : Info.Level; Needs > 1)
		{
			Out.Add({ FString::Printf(TEXT("Requires level %d"), Needs), FString(), CalyxGear::Level(Saved.XP) >= Needs ? P.IvoryMuted : P.Worse });
		}
		if (Row.Quantity > 1) Out.Add({ FString::Printf(TEXT("%d carried"), Row.Quantity), FString(), P.IvoryMuted });
	}

	// ---------------- Where the paper doll stands

	/** Columns either side of her, weapons under her boots and the stats at the left edge. The camera frames her from the same numbers. */
	struct FDollLayout
	{
		static constexpr float Tile = 86.0f, Weapon = 92.0f, Between = 20.0f, StatsLeft = 40.0f, StatsWidth = 256.0f;
		float Scale = 1.0f;
		float Stage = 1.0f;   // the free width left of the drawer, in panel units
		float Center = 0.0f;  // everything from here down is in the doll's own units
		float Gap = 0.0f;     // from her middle to the near edge of a column
		float Room = 0.0f;    // from her middle to the edge of the stage
		float FeetAt = 0.0f;
		float Height = 1.0f;

		FDollLayout(const FVector2f& View, float DrawerWidth)
		{
			Stage = FMath::Max(300.0f, View.X - DrawerWidth - 24.0f);
			Scale = FMath::Clamp(FMath::Min(Stage / 1060.0f, View.Y / 900.0f), 0.5f, 1.0f);
			Height = View.Y / Scale;
			const float Left = StatsLeft + StatsWidth + 14.0f, Right = Stage / Scale - 10.0f;
			Center = (Left + Right) * 0.5f;
			Gap = FMath::Min((Right - Left) * 0.5f - Tile, 262.0f);
			Room = Right - Center;
			FeetAt = Spot(ECalSlot::Primary).Y - 12.0f;
		}

		float Size(ECalSlot Slot) const { return Slot == ECalSlot::Primary || Slot == ECalSlot::Secondary ? Weapon : Tile; }

		FVector2f Spot(ECalSlot Slot) const
		{
			constexpr float CameraBar = 74.0f;
			const float Floor = Height - CameraBar / Scale - 6.0f - Weapon;
			if (Slot == ECalSlot::Primary) return FVector2f(Center - Weapon - 7.0f, Floor);
			if (Slot == ECalSlot::Secondary) return FVector2f(Center + 7.0f, Floor);
			const bool bRight = Slot == ECalSlot::Gloves || Slot == ECalSlot::Legs;
			const int32 Count = bRight ? 2 : 3, Row = Slot == ECalSlot::Head || Slot == ECalSlot::Gloves ? 0 : Slot == ECalSlot::Chest ? 2 : 1;
			const float Middle = Floor * 0.5f + 8.0f, Top = Middle - (Count * Tile + (Count - 1) * Between) * 0.5f;
			return FVector2f(bRight ? Center + Gap : Center - Gap - Tile, Top + Row * (Tile + Between));
		}
	};

	// ---------------- One square that holds an item

	class SCalyxItemTile : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SCalyxItemTile) {}
			SLATE_ARGUMENT(FOwner* const*, OwnerSlot)
			SLATE_ARGUMENT(const FProfileStyle*, Look)
			SLATE_ARGUMENT(int32, Index)       // INDEX_NONE for a picture that only shows an item
		SLATE_END_ARGS()

		struct FFace
		{
			const FCalItemRow* Row = nullptr;
			const TCHAR* Empty = nullptr;  // what an empty slot is for
			EArt Outline = EArt::Head;
			int32 Needs = 0;               // the level she still has to reach
			bool bBetter = false;
			bool bChosen = false;
			bool bTrying = false;          // part of a change that is not saved
			bool bFaded = false;
		};

		void Construct(const FArguments& InArgs)
		{
			OwnerSlot = InArgs._OwnerSlot;
			Look = InArgs._Look;
			Index = InArgs._Index;
			const FProfileStyle& Style = *Look;
			auto Layer = [](TSharedPtr<SImage>& Out, const FSlateBrush* Brush) { return SAssignNew(Out, SImage).Image(Brush).Visibility(EVisibility::HitTestInvisible); };
			TSharedRef<SHorizontalBox> PipRow = SNew(SHorizontalBox).Visibility(EVisibility::HitTestInvisible);
			for (TSharedPtr<SImage>& Pip : Pips)
			{
				PipRow->AddSlot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 1.0f, 0.0f))[ SNew(SBox).WidthOverride(12.0f).HeightOverride(12.0f)[ Layer(Pip, Style.Icon(EArt::PipEmpty)) ] ];
			}
			ChildSlot
			[
				SNew(SOverlay)
				+ SOverlay::Slot()[ SNew(SImage).Image(&Style.TileBase) ]
				+ SOverlay::Slot().Padding(1.0f)[ Layer(Halo, Style.Icon(EArt::TileHalo)) ]
				+ SOverlay::Slot().Padding(5.0f)[ Layer(Icon, nullptr) ]
				+ SOverlay::Slot().Padding(1.0f)[ Layer(Glow, Style.Icon(EArt::TileGlow)) ]
				+ SOverlay::Slot().Padding(1.0f)[ Layer(Shine, &Style.TileShine) ]
				+ SOverlay::Slot()[ Layer(Frame, &Style.TileEmptyFrame) ]
				+ SOverlay::Slot().Padding(-3.0f)[ Layer(Ring, &Style.TileRing) ]
				+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(FMargin(2.0f, 0.0f, 2.0f, 5.0f))
				[ SAssignNew(Label, STextBlock).Font(Style.FontTileLabel).ColorAndOpacity(Style.Colors.IvoryMuted).Visibility(EVisibility::HitTestInvisible) ]
				+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(FMargin(0.0f, 0.0f, 6.0f, 2.0f))
				[ SAssignNew(Corner, STextBlock).Font(Style.FontTile).Visibility(EVisibility::HitTestInvisible) ]
				+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(FMargin(6.0f, 0.0f, 0.0f, 6.0f))[ PipRow ]
				+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(5.0f, 5.0f, 0.0f, 0.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ SNew(SBox).WidthOverride(19.0f).HeightOverride(19.0f)[ Layer(Mark, Style.Icon(EArt::Better)) ] ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(2.0f, 0.0f))
					[ SAssignNew(MarkText, STextBlock).Font(Style.FontTile).ColorAndOpacity(Style.Colors.Worse).Visibility(EVisibility::HitTestInvisible) ]
				]
			];
			Shine->SetVisibility(EVisibility::Collapsed);
			Show(FFace());
			if (Index == INDEX_NONE) SetVisibility(EVisibility::HitTestInvisible);
		}

		void Show(const FFace& Face)
		{
			const FProfileStyle& Style = *Look;
			const FPalette& P = Style.Colors;
			auto On = [](const TSharedPtr<SImage>& Image, bool bOn) { Image->SetVisibility(bOn ? EVisibility::HitTestInvisible : EVisibility::Collapsed); };
			const FCalItemRow* Row = Face.Row;
			const bool bGear = Row && CalyxGear::IsGear(Row->Kind);
			const float Fade = Face.bFaded ? 0.35f : 1.0f;

			On(Ring, Face.bChosen || Face.bTrying);
			Ring->SetImage(Face.bTrying ? &Style.TileTryRing : &Style.TileRing);
			On(Halo, Row != nullptr);
			On(Glow, Row != nullptr);
			On(Icon, Row || Face.Empty);
			On(Mark, Row && (Face.Needs > 0 || Face.bBetter));
			MarkText->SetText(Row && Face.Needs > 0 ? FText::AsNumber(Face.Needs) : FText::GetEmpty());
			for (int32 i = 0; i < MaxSocketPips; ++i)
			{
				const bool bFilled = Row && Row->Coils.IsValidIndex(i);
				On(Pips[i], bGear && i < CalyxGear::Info(Row->Kind).Sockets);
				Pips[i]->SetImage(Style.Icon(bFilled ? EArt::Pip : EArt::PipEmpty));
				Pips[i]->SetColorAndOpacity(bFilled ? CoilColor(Row->Coils[i]) : P.IvorySoft);
			}
			if (!Row)
			{
				Frame->SetImage(&Style.TileEmptyFrame);
				Icon->SetImage(Style.Icon(Face.Outline));
				Icon->SetColorAndOpacity(WithAlpha(P.IvoryMuted, 0.26f));
				Label->SetText(Face.Empty ? FText::FromString(Face.Empty) : FText::GetEmpty());
				Label->SetColorAndOpacity(P.IvoryMuted);
				Corner->SetText(FText::GetEmpty());
				return;
			}

			const ECalRarity Quality = CalyxGear::Quality(*Row);
			const FLinearColor Tint = CalyxGear::QualityColor(Quality);
			// Plain pieces keep a quiet frame, so the eye goes to the good ones.
			const float Strength = Quality == ECalRarity::Common ? 0.16f : Quality == ECalRarity::Uncommon ? 0.5f : Quality == ECalRarity::Rare ? 0.7f : 0.85f;
			Frame->SetImage(&Style.TileFrame[int32(Quality)]);
			Halo->SetColorAndOpacity(WithAlpha(Tint, Strength * 0.42f));
			Glow->SetColorAndOpacity(WithAlpha(Tint, Strength * Fade));
			Icon->SetImage(Style.Item(Row->Kind));
			Icon->SetColorAndOpacity(Face.Needs > 0 ? FLinearColor(0.62f, 0.22f, 0.18f, 0.8f * Fade) : FLinearColor(1.0f, 1.0f, 1.0f, Fade));
			Mark->SetImage(Style.Icon(Face.Needs > 0 ? EArt::Locked : EArt::Better));
			Mark->SetColorAndOpacity(Face.Needs > 0 ? P.Worse : P.Better);
			Label->SetText(FText::GetEmpty());
			Corner->SetText(bGear ? FText::AsNumber(CalyxGear::ItemLevel(*Row)) : Row->Quantity > 1 ? FText::AsNumber(Row->Quantity) : FText::GetEmpty());
			Corner->SetColorAndOpacity(bGear ? WithAlpha(Tint, Face.bFaded ? 0.5f : 1.0f) : P.Ivory);
		}

		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event) override
		{
			if (FOwner* Owner = Presenter())
			{
				if (Event.GetEffectingButton() == EKeys::LeftMouseButton) Owner->OnTileClicked(Index);
				else if (Event.GetEffectingButton() == EKeys::RightMouseButton) Owner->OnTileUsed(Index);
			}
			return FReply::Handled();
		}

		virtual FReply OnMouseButtonDoubleClick(const FGeometry&, const FPointerEvent& Event) override
		{
			if (FOwner* Owner = Presenter(); Owner && Event.GetEffectingButton() == EKeys::LeftMouseButton) Owner->OnTileUsed(Index);
			return FReply::Handled();
		}

		virtual void OnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event) override
		{
			SCompoundWidget::OnMouseEnter(Geometry, Event);
			Shine->SetVisibility(EVisibility::HitTestInvisible);
			if (FOwner* Owner = Presenter()) Owner->HoverTile = Index;
		}

		virtual void OnMouseLeave(const FPointerEvent& Event) override
		{
			SCompoundWidget::OnMouseLeave(Event);
			Shine->SetVisibility(EVisibility::Collapsed);
			if (FOwner* Owner = Presenter(); Owner && Owner->HoverTile == Index) Owner->HoverTile = INDEX_NONE;
		}

	private:
		FOwner* Presenter() const { return OwnerSlot ? *OwnerSlot : nullptr; }

		FOwner* const* OwnerSlot = nullptr;
		const FProfileStyle* Look = nullptr;
		int32 Index = INDEX_NONE;
		TSharedPtr<SImage> Halo, Icon, Glow, Shine, Frame, Ring, Mark;
		TSharedPtr<SImage> Pips[MaxSocketPips];
		TSharedPtr<STextBlock> Label, Corner, MarkText;
	};

	// ---------------- Lists and cards

	/** A fixed set of rows, words on the left and a figure on the right. */
	struct FLineList
	{
		TSharedRef<SWidget> Build(const FProfileStyle& Style, int32 Count, const FSlateFontInfo& Font)
		{
			TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
			Rows.SetNum(Count);
			for (FRow& Row : Rows)
			{
				Box->AddSlot().AutoHeight()
				[
					SAssignNew(Row.Box, SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f)[ Words(Row.Left, Font, Style.Colors.Ivory) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))[ Words(Row.Right, Font, Style.Colors.Ivory) ]
				];
			}
			return Box;
		}

		void Set(TConstArrayView<FTipLine> Lines)
		{
			for (int32 i = 0; i < Rows.Num(); ++i)
			{
				Rows[i].Box->SetVisibility(Lines.IsValidIndex(i) ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
				if (!Lines.IsValidIndex(i)) continue;
				Say(Rows[i].Left, Lines[i].Left, Lines[i].LeftColor);
				Say(Rows[i].Right, Lines[i].Right, Lines[i].RightColor);
			}
		}

	private:
		struct FRow { TSharedPtr<SHorizontalBox> Box; TSharedPtr<STextBlock> Left, Right; };
		TArray<FRow> Rows;
	};

	/** Shards and salvage, each with its picture. */
	struct FPriceTag
	{
		TSharedPtr<SHorizontalBox> Box;

		TSharedRef<SWidget> Build(const FProfileStyle& Style, float IconSize, const FSlateFontInfo& Font)
		{
			return SAssignNew(Box, SHorizontalBox).Visibility(EVisibility::HitTestInvisible)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Picture(&Style.Shards, IconSize, IconSize) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(4.0f, 0.0f, 10.0f, 0.0f))[ Words(Shards, Font, Style.Colors.Ivory) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Picture(&Style.Salvage, IconSize, IconSize) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))[ Words(Salvage, Font, Style.Colors.Ivory) ];
		}

		void Set(const CalyxGear::FPrice& Price, const FLinearColor& ShardColor, const FLinearColor& SalvageColor)
		{
			Say(Shards, FString::FromInt(Price.Shards), ShardColor);
			Say(Salvage, FString::FromInt(Price.Salvage), SalvageColor);
		}

	private:
		TSharedPtr<STextBlock> Shards, Salvage;
	};

	/** One floating item card. Reads like the ones every player already knows. */
	struct FItemCard
	{
		static constexpr float Width = 296.0f;
		TSharedPtr<SBorder> Root;

		TSharedRef<SWidget> Build(const FProfileStyle& Style)
		{
			const FPalette& P = Style.Colors;
			return SAssignNew(Root, SBorder).BorderImage(&Style.TipFrame[0]).Padding(FMargin(15.0f, 11.0f, 15.0f, 12.0f)).Visibility(EVisibility::HitTestInvisible)
			[
				SNew(SBox).WidthOverride(Width - 30.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[ Words(Head, Style.FontMicro, P.IvoryMuted) ]
					+ SVerticalBox::Slot().AutoHeight()[ SAssignNew(Title, STextBlock).Font(Style.FontName).WrapTextAt(Width - 30.0f) ]
					+ SVerticalBox::Slot().AutoHeight()[ Words(Quality, Style.FontSmallBold, P.Gold) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 1.0f, 0.0f, 4.0f))
					[
						SAssignNew(PlaceRow, SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f)[ Words(Place, Style.FontSmall, P.IvorySoft) ]
						+ SHorizontalBox::Slot().AutoWidth()[ Words(Weight, Style.FontSmall, P.IvorySoft) ]
					]
					+ SVerticalBox::Slot().AutoHeight()[ Body.Build(Style, 11, Style.FontSmall) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 7.0f, 0.0f, 0.0f))
					[
						SAssignNew(ScrapRow, SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 10.0f, 0.0f))[ Words(TEXT("Scraps for"), Style.FontSmall, P.IvoryMuted) ]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Scrap.Build(Style, 17.0f, Style.FontSmallBold) ]
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SAssignNew(CompareBox, SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 8.0f, 0.0f, 6.0f))[ Hairline(Style, WithAlpha(P.GoldSoft, 0.7f)) ]
						+ SVerticalBox::Slot().AutoHeight()[ Words(CompareHead, Style.FontSmallBold, P.Gold) ]
						+ SVerticalBox::Slot().AutoHeight()[ Compare.Build(Style, 11, Style.FontSmallBold) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 7.0f, 0.0f, 0.0f))[ Words(Hint, Style.FontMicro, P.IvoryMuted) ]
				]
			];
		}

		void Show(const FProfileStyle& Style, const TCHAR* Heading, const FCalProgress& Saved, const FCalGearStats& Stats, const FCalItemRow& Row, TConstArrayView<FTipLine> Changes, const TCHAR* ChangeHead, const FString& Help)
		{
			auto On = [](const TSharedPtr<SWidget>& Widget, bool bOn) { Widget->SetVisibility(bOn ? EVisibility::HitTestInvisible : EVisibility::Collapsed); };
			const FPalette& P = Style.Colors;
			const ECalRarity Rank = CalyxGear::Quality(Row);
			const FLinearColor Tint = CalyxGear::QualityColor(Rank);
			Root->SetBorderImage(&Style.TipFrame[int32(Rank)]);
			On(Head, Heading != nullptr);
			if (Heading) Head->SetText(FText::FromString(Heading));
			Say(Title, CalyxGear::Title(Row), Tint);
			Say(Quality, QualityLine(Row), P.Gold);
			const FString Where = PlaceLine(Row);
			On(PlaceRow, !Where.IsEmpty());
			Place->SetText(FText::FromString(Where));
			Weight->SetText(FText::FromString(BuildLine(Row)));
			FTipLines Lines;
			DescribeItem(P, Saved, Stats, Row, Lines);
			Body.Set(Lines);
			const CalyxGear::FPrice Value = CalyxGear::ScrapValue(Row);
			On(ScrapRow, Value.Shards > 0 || Value.Salvage > 0);
			Scrap.Set(Value, P.IvorySoft, P.IvorySoft);
			On(CompareBox, Changes.Num() > 0);
			CompareHead->SetText(FText::FromString(ChangeHead));
			Compare.Set(Changes);
			On(Hint, !Help.IsEmpty());
			Hint->SetText(FText::FromString(Help));
		}

	private:
		TSharedPtr<STextBlock> Head, Title, Quality, Place, Weight, CompareHead, Hint;
		TSharedPtr<SHorizontalBox> PlaceRow, ScrapRow;
		TSharedPtr<SVerticalBox> CompareBox;
		FLineList Body, Compare;
		FPriceTag Scrap;
	};
}
