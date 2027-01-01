// The Workshop page, the prompt at plants and scrap piles, and the hint at Nell's forge.
// Included inside namespace CalyxHuntHUD (HuntHUD.cpp) after HuntJobsHUD.inl, which brings in HuntFieldJournal.inl. What B and F do lives in CalyxJobPanel.cpp.

	enum class ESupply : uint8 { Sunleaf, Salvage, Shards };

	struct FSupplyNeed
	{
		ESupply Kind = ESupply::Sunleaf;
		int32 Have = 0, Need = 0;
		bool IsMet() const { return Have >= Need; }
	};

	static void DrawSupplyGlyph(FTriBatch& B, ESupply Kind, const FVector2D& C, float R, float Alpha = 1.f)
	{
		const FPalette& P = Colors();
		const float Line = FMath::Max(1.1f, R * 0.14f);
		const FLinearColor Ink = WithAlpha(P.Ivory, Alpha);
		if (Kind == ESupply::Sunleaf)
		{
			for (const float Side : { -1.f, 1.f })
			{
				const FVector2D Leaf[4] = { C + FVector2D(0, 0.62 * R), C + FVector2D(0.72 * R * Side, 0.34 * R),
					C + FVector2D(0.86 * R * Side, -0.22 * R), C + FVector2D(0.22 * R * Side, 0.06 * R) };
				B.AddConvexPoly(Leaf, 4, WithAlpha(JournalInks().Sage, Alpha * 0.9f));
			}
			B.AddStroke(C + FVector2D(0, 0.95 * R), C + FVector2D(0, -0.2 * R), Line, Ink);
			B.AddDiamond(C + FVector2D(0, -0.46 * R), R * 0.46f, WithAlpha(P.AmberBright, Alpha));
		}
		else if (Kind == ESupply::Salvage)
		{
			const FVector2D Plate[4] = { C + FVector2D(-0.82, -0.36) * R, C + FVector2D(0.26, -0.76) * R, C + FVector2D(0.86, 0.12) * R, C + FVector2D(-0.2, 0.64) * R };
			B.AddConvexPoly(Plate, 4, WithAlpha(P.Copper, Alpha * 0.85f));
			B.AddPolyline(Plate, 4, true, Line, Ink);
			B.AddDiamond(C + FVector2D(-0.36, -0.2) * R, R * 0.13f, Ink);
			B.AddDiamond(C + FVector2D(0.38, 0.06) * R, R * 0.13f, Ink);
		}
		else
		{
			const FVector2D Shard[4] = { C + FVector2D(0, -0.94) * R, C + FVector2D(0.5, -0.12) * R, C + FVector2D(0, 0.9) * R, C + FVector2D(-0.5, -0.12) * R };
			B.AddConvexPoly(Shard, 4, WithAlpha(P.Frost, Alpha * 0.45f));
			B.AddPolyline(Shard, 4, true, Line, Ink);
			B.AddStroke(Shard[0], Shard[2], Line * 0.7f, WithAlpha(P.Ivory, Alpha * 0.6f));
		}
	}

	static void DrawProductGlyph(FTriBatch& B, ECalItem Kind, const FVector2D& C, float R, float Alpha = 1.f)
	{
		const FPalette& P = Colors();
		if (Kind == ECalItem::HealingSalve)
			DrawSalveVialGlyph(B, C, R, WithAlpha(P.Ivory, Alpha), WithAlpha(JournalInks().Sage, Alpha), WithAlpha(P.Amber, Alpha), true);
		else
			DrawLootItemGlyph(B, Kind, C, R, WithAlpha(P.Ivory, Alpha), WithAlpha(RarityPrimaryColor(CalyxGear::Info(Kind).Rarity), Alpha));
	}

	static const TCHAR* SupplyName(ESupply Kind)
	{
		return Kind == ESupply::Sunleaf ? TEXT("Sunleaf") : Kind == ESupply::Salvage ? TEXT("Salvage") : TEXT("Shards");
	}

	static const TCHAR* SupplySource(ESupply Kind)
	{
		return Kind == ESupply::Sunleaf ? TEXT("Bright plants along the path and by the ford")
			: Kind == ESupply::Salvage ? TEXT("Scrap piles, and machines you helped bring down")
			: TEXT("From fallen machines and finished jobs");
	}

	static TArray<FSupplyNeed, TInlineAllocator<3>> SupplyNeeds(const FCalProgress& Player, const FCalRecipe& Recipe)
	{
		TArray<FSupplyNeed, TInlineAllocator<3>> Out;
		if (Recipe.Sunleaf > 0) Out.Add({ ESupply::Sunleaf, CalyxCraft::LeafCount(Player), Recipe.Sunleaf });
		if (Recipe.Salvage > 0) Out.Add({ ESupply::Salvage, Player.Salvage, Recipe.Salvage });
		if (Recipe.Shards > 0) Out.Add({ ESupply::Shards, Player.Shards, Recipe.Shards });
		return Out;
	}

	/** The closest plant or pile this player can still pick. */
	static bool NearestSupply(const ACalyxCharacter& Me, ESupply Kind, FVector& OutPlace)
	{
		if (Kind == ESupply::Shards) return false;
		double Best = TNumericLimits<double>::Max();
		for (const FCalGatherSpot& Spot : SunreachGather::Spots())
		{
			if (Spot.bLeaf != (Kind == ESupply::Sunleaf) || Me.Profile->GatherSecondsLeft(Spot.Id) > 0.f) continue;
			const double Away = FVector::DistSquared2D(Me.GetActorLocation(), Spot.Feet);
			if (Away < Best) { Best = Away; OutPlace = Spot.Feet; }
		}
		return Best < TNumericLimits<double>::Max();
	}

	// ------------------------------------------------------------------ in the world

	/** Draws exactly when F belongs to a plant or a scrap pile. */
	static bool DrawGatherPrompt(FTriBatch& B, const FTextDrawer& Text, const ACalyxCharacter& Me, FStringView Key, float CenterX, float CenterY, float S, float Now)
	{
		const FCalGatherSpot* Spot = CalyxJobUI::GatherSpot(Me);
		if (!Spot) return false;
		const FPalette& P = Colors();
		const FCalProgress& Player = Me.Profile->Progress();
		const float Left = Me.Profile->GatherSecondsLeft(Spot->Id);
		if (Left > 0.f)
		{
			// Nothing to press, so there is no key, only how long it takes.
			const FString Say = FString::Printf(TEXT("%s in %d s"), Spot->bLeaf ? TEXT("Grows back") : TEXT("More scrap"), FMath::CeilToInt32(Left));
			const float Pt = FMath::Max(8.6f, 9.6f * S), H = 26.f * S;
			const float W = float(Text.Measure(Say, Pt).X) + 46.f * S, X = CenterX - W * 0.5f, Y = CenterY - H * 0.5f;
			B.AddChamferPanel(X, Y, W, H, 5.f * S, 5.f * S, 5.f * S, 5.f * S, P.ScrimDark, P.ScrimDark, P.Hairline, FMath::Max(1.f, S));
			DrawSupplyGlyph(B, Spot->bLeaf ? ESupply::Sunleaf : ESupply::Salvage, FVector2D(X + 17.f * S, CenterY), 7.5f * S, 0.55f);
			B.Flush(Text.Canvas);
			Text.Draw(Say, X + 32.f * S, CenterY, Pt, P.IvorySoft, EWeight::Regular, 0.f, 0.5f);
			return true;
		}
		if (!Spot->bLeaf)
		{
			DrawFoundryContextPrompt(B, Text, Key, TEXT("Search the scrap"), FString::Printf(TEXT("Salvage  \u00B7  You have %d"), Player.Salvage),
				CenterX, CenterY, S, Now, P.AmberBright, false, false);
			return true;
		}
		const int32 Leaves = CalyxCraft::LeafCount(Player);
		const bool bFull = Leaves >= CalyxGear::MaxSunleaf;
		DrawFoundryContextPrompt(B, Text, Key, TEXT("Pick Sunleaf"),
			bFull ? FString::Printf(TEXT("You can't carry more than %d"), CalyxGear::MaxSunleaf) : FString::Printf(TEXT("For healing salves  \u00B7  You have %d"), Leaves),
			CenterX, CenterY, S, Now, bFull ? P.IvoryMuted : P.TealBright, false, false);
		return true;
	}

	static void DrawWorkshopHint(FTriBatch& B, const FTextDrawer& Text, FStringView Key, int32 Ready, float CenterX, float CenterY, float S, float Now)
	{
		DrawInteractPrompt(B, Text, Key, Ready > 0 ? FString::Printf(TEXT("Workshop  \u00B7  %d ready to make"), Ready) : FString(TEXT("Workshop")),
			CenterX, CenterY, S * 0.88f, Now, Ready > 0 ? Colors().TealBright : Colors().Amber);
	}

	// ------------------------------------------------------------------ the Workshop page

	/** One short line under a recipe's name: what it can do for the player right now, or what it still needs. */
	static FString RecipeStatus(const FCalProgress& Player, const FCalRecipe& Recipe, const FCalRecipeState& Is, FLinearColor& OutInk)
	{
		const FJournalInk& J = JournalInks();
		OutInk = J.Muted;
		if (Is.IsDone()) return TEXT("Owned");
		OutInk = J.Sage;
		if (Is.bCanMake) return TEXT("Ready to make");
		OutInk = J.Gold;
		const int32 Level = CalyxGear::Info(Recipe.Product).Level;
		if (CalyxGear::Level(Player.XP) < Level) return FString::Printf(TEXT("Reach level %d"), Level);
		if (Is.bStacks && Is.Owned >= CalyxGear::StackLimit(Recipe.Product)) return TEXT("You can't carry more");
		FString Missing;
		for (const FSupplyNeed& Need : SupplyNeeds(Player, Recipe))
			if (!Need.IsMet())
				Missing += FString::Printf(TEXT("%s%d %s"), Missing.IsEmpty() ? TEXT("Need ") : TEXT(", "), Need.Need - Need.Have,
					Need.Kind == ESupply::Sunleaf ? TEXT("Sunleaf") : Need.Kind == ESupply::Salvage ? TEXT("salvage") : TEXT("shards"));
		return Missing.IsEmpty() ? Is.Why : Missing;
	}

	static void DrawRecipeRows(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const FCalProgress& Player, float X, float Y, float W, float RowH, float S)
	{
		const FJournalInk& J = JournalInks();
		const float Body = RowH - 4.f * S;
		for (const int32 Id : Panel.Rows())
		{
			const FCalRecipe* Recipe = CalyxCraft::Find(Id);
			const FCalRecipeState* Is = Panel.StateOf(Id);
			if (!Recipe || !Is) continue;
			const bool bChosen = Id == Panel.RecipeId();
			FLinearColor Ink;
			const FString Status = RecipeStatus(Player, *Recipe, *Is, Ink);
			DrawJournalRow(B, X, Y, W, Body, S, bChosen, Panel.IsHovered(ECalJobAct::Select, Id));
			DrawProductGlyph(B, Recipe->Product, FVector2D(X + 40.f * S, Y + Body * 0.5f), 14.f * S, Is->IsDone() ? 0.6f : 1.f);
			const FVector2D Mark(X + W - 20.f * S, Y + Body * 0.5f);
			if (Is->IsDone()) AddJournalCheck(B, Mark, 5.5f * S, WithAlpha(J.Sage, 0.7f));
			else if (Is->bCanMake) B.AddDiamond(Mark, 4.5f * S, J.Sage);
			B.Flush(Text.Canvas);
			const float TextX = X + 66.f * S, TextW = W - 102.f * S;
			Text.Draw(FitTextToWidth(Text, CalyxGear::Info(Recipe->Product).Name, 15.f * S, EWeight::Title, 0.f, TextW), TextX, Y + Body * 0.34f, 15.f * S,
				bChosen ? J.GoldLeaf : Is->IsDone() ? J.Soft : J.Ivory, EWeight::Title, 0.f, 0.5f);
			Text.Draw(FitTextToWidth(Text, Status, 10.f * S, EWeight::Regular, 0.f, TextW), TextX, Y + Body * 0.74f, 10.f * S, Ink, EWeight::Regular, 0.f, 0.5f);
			Panel.AddHit(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + Body)), ECalJobAct::Select, Id);
			Y += RowH;
		}
	}

	static constexpr float ShelfHeadH = 34.f;

	static void DrawShelfRows(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const FCalProgress& Player, float X, float Y, float W, float RowH, float S)
	{
		const FJournalInk& J = JournalInks();
		DrawJournalHeading(B, Text, TEXT("Nell's shelf"), X, Y, W, S);
		Y += ShelfHeadH * S;
		const float Body = RowH - 4.f * S;
		for (const int32 Id : Panel.Rows())
		{
			const CalyxGear::FShelfItem* Piece = Panel.ShelfAt(Id);
			if (!Piece) continue;
			const bool bChosen = Id == Panel.RecipeId(), bAfford = Player.Shards >= Piece->Price.Shards;
			const FLinearColor Ink = CalyxGear::QualityColor(CalyxGear::Quality(Piece->Row));
			DrawJournalRow(B, X, Y, W, Body, S, bChosen, Panel.IsHovered(ECalJobAct::Select, Id));
			const FVector2D Icon(X + 40.f * S, Y + Body * 0.5f);
			DrawLootItemGlyph(B, Piece->Row.Kind, Icon, 13.f * S, WithAlpha(J.Ivory, Piece->bSold ? 0.4f : 1.f), WithAlpha(Ink, Piece->bSold ? 0.4f : 1.f));
			if (!Piece->bSold) DrawSupplyGlyph(B, ESupply::Shards, FVector2D(X + W - 14.f * S, Y + Body * 0.5f), 7.f * S, bAfford ? 1.f : 0.5f);
			B.Flush(Text.Canvas);
			float Edge = X + W - 26.f * S;
			Edge -= float(Text.Draw(Piece->bSold ? FString(TEXT("Sold")) : FString::FromInt(Piece->Price.Shards), Edge, Y + Body * 0.5f, 12.f * S,
				Piece->bSold ? J.Muted : bAfford ? J.Ivory : J.Gold, EWeight::Bold, 1.f, 0.5f).X) + 10.f * S;
			const float TextX = X + 66.f * S;
			Text.Draw(FitTextToWidth(Text, CalyxGear::Title(Piece->Row), 13.6f * S, EWeight::Title, 0.f, Edge - TextX), TextX, Y + Body * 0.34f, 13.6f * S,
				WithAlpha(Ink, Piece->bSold ? 0.5f : 1.f), EWeight::Title, 0.f, 0.5f);
			Text.Draw(FString::Printf(TEXT("Item level %d"), CalyxGear::ItemLevel(Piece->Row)), TextX, Y + Body * 0.75f, 9.8f * S, J.Muted, EWeight::Regular, 0.f, 0.5f);
			Panel.AddHit(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + Body)), ECalJobAct::Select, Id);
			Y += RowH;
		}
	}

	/** One piece for sale next to what is worn in its place. */
	static void DrawShelfPiece(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxController& PC, const ACalyxCharacter& Me,
		const FHudState& State, const CalyxGear::FShelfItem& Piece, const FString& Reply, float X, float Y, float W, float H, float S)
	{
		const FJournalInk& J = JournalInks();
		const FCalProgress& Player = Me.Profile->Progress();
		const FCalItemRow& Row = Piece.Row;
		const FCalItemInfo& Info = CalyxGear::Info(Row.Kind);
		const FLinearColor Ink = CalyxGear::QualityColor(CalyxGear::Quality(Row));
		const FCalItemRow* Worn = CalyxGear::IsWeapon(Row.Kind)
			? Player.Items.FindByPredicate([&Row](const FCalItemRow& It) { return It.Kind == Row.Kind && It.Equipped != ECalSlot::None; })
			: CalyxGear::Worn(Player, Info.Slot);

		const float Box = 74.f * S, Line = FMath::Max(1.f, 2.f * S);
		B.AddRect(X, Y, Box, Box, SRGB(24, 15, 11, 0.95f));
		AddJournalSmoke(B, FVector2D(X + Box * 0.5f, Y + Box * 0.5f), Box * 0.5f, Box * 0.5f, 2.f, WithAlpha(Ink, 0.28f));
		for (const float Side : { 0.f, 1.f })
		{
			B.AddRect(X, Y + Side * (Box - Line), Box, Line, Ink);
			B.AddRect(X + Side * (Box - Line), Y, Line, Box, Ink);
		}
		DrawLootItemGlyph(B, Row.Kind, FVector2D(X + Box * 0.5f, Y + Box * 0.5f), 24.f * S, J.Ivory, Ink);
		B.Flush(Text.Canvas);
		const float TX = X + Box + 20.f * S;
		Text.Draw(FitTextToWidth(Text, CalyxGear::Title(Row), 28.f * S, EWeight::Title, 0.f, X + W - TX), TX, Y + 18.f * S, 28.f * S, Ink, EWeight::Title, 0.f, 0.5f);
		const TCHAR* Weight = GearWeightLabel(Info.Weight);
		Text.Draw(FString::Printf(TEXT("%s  \u00B7  Item level %d"), CalyxGear::QualityName(CalyxGear::Quality(Row)), CalyxGear::ItemLevel(Row)),
			TX, Y + 46.f * S, 12.6f * S, J.Gold, EWeight::Bold, 0.f, 0.5f);
		Text.Draw(FString::Printf(TEXT("%s%s%s"), Weight, Weight[0] ? TEXT(" ") : TEXT(""), CalyxGear::IsWeapon(Row.Kind) ? TEXT("Weapon") : GearSlotLabel(Info.Slot)),
			TX, Y + 66.f * S, 11.6f * S, J.Soft, EWeight::Regular, 0.f, 0.5f);

		auto Column = [&](const FCalItemRow* It, const FString& Head, float At, float Wide)
		{
			float LineY = Y + 112.f * S;
			DrawJournalHeading(B, Text, Head, At, LineY - 12.f * S, Wide, S);
			LineY += 30.f * S;
			auto Say = [&](const FString& Value, const FLinearColor& Color, EWeight Face)
			{
				Text.Draw(FitTextToWidth(Text, Value, 13.f * S, Face, 0.f, Wide), At, LineY, 13.f * S, Color, Face, 0.f, 0.5f);
				LineY += 23.f * S;
			};
			if (!It) { Say(TEXT("Nothing"), J.Muted, EWeight::Regular); return; }
			if (It != &Row) Say(CalyxGear::Title(*It), CalyxGear::QualityColor(CalyxGear::Quality(*It)), EWeight::Bold);
			if (CalyxGear::Armor(*It) > 0) Say(FString::Printf(TEXT("%d armor"), CalyxGear::Armor(*It)), J.Ivory, EWeight::Bold);
			if (CalyxGear::Power(*It) > 0) Say(FString::Printf(TEXT("%d power"), CalyxGear::Power(*It)), J.Ivory, EWeight::Bold);
			for (const FCalAffix& Affix : It->Affixes) Say(CalyxGear::AffixText(Affix), CalyxGear::QualityColor(ECalRarity::Uncommon), EWeight::Regular);
			if (const int32 Sockets = CalyxGear::Info(It->Kind).Sockets) Say(FString::Printf(TEXT("%d coil socket%s"), Sockets, Sockets == 1 ? TEXT("") : TEXT("s")), J.Soft, EWeight::Regular);
		};
		const float Half = (W - 36.f * S) * 0.5f;
		Column(&Row, TEXT("This piece"), X, Half);
		Column(Worn, TEXT("You are wearing"), X + Half + 36.f * S, Half);

		const bool bForge = Me.Profile->AtForge(), bMade = Panel.MadeAge(PC, Panel.RecipeId()) < 6.0;
		const float ButtonH = JobButtonH * S, ButtonY = FMath::Min(Y + H - ButtonH, Y + 360.f * S);
		const FStringView Bag = State.Keys.Get(ECalBind::Inventory);
		const FCalRecipeState* Is = Panel.StateOf(Panel.RecipeId());
		const FString Say = bMade ? FString::Printf(TEXT("It's yours. Press %.*s to wear it."), Bag.Len(), Bag.GetData())
			: !Reply.IsEmpty() ? Reply
			: Is && !Is->bCanMake ? Is->Why
			: bForge ? FString::Printf(TEXT("You have %d shards."), Player.Shards) : FString(TEXT("Visit Nell's forge to buy this."));
		Text.Draw(FitTextToWidth(Text, Say, 11.4f * S, EWeight::Regular, 0.f, W), X, ButtonY - 42.f * S, 11.4f * S, bMade ? J.Sage : J.Soft, EWeight::Regular, 0.f, 0.5f);
		Text.Draw(TEXT("Nell puts out new work when you level up, and as you bring in salvage."), X, ButtonY - 20.f * S, 10.4f * S, J.Muted, EWeight::Regular, 0.f, 0.5f);
		if (!Panel.Buttons().Num()) return;
		const float ButtonW = FMath::Max(226.f * S, float(Text.Measure(Panel.Buttons()[0].Label, 12.f * S, EWeight::Bold).X) + 46.f * S);
		DrawJobButton(B, Text, Panel, 0, X, ButtonY, ButtonW, ButtonH, S);
		if (Panel.Buttons()[0].bEnabled) DrawKeycap(B, Text, State.Keys.Get(ECalBind::Interact), X + ButtonW + 16.f * S, ButtonY + ButtonH * 0.5f, S, J.Gold, J.Ivory);
	}

	/** Takes 32 units for the heading and 35 for each skill. */
	static void DrawCraftSkills(FTriBatch& B, const FTextDrawer& Text, const FCalProgress& Player, int32 Used, float X, float Y, float W, float S)
	{
		const FJournalInk& J = JournalInks();
		DrawJournalHeading(B, Text, TEXT("Your skills"), X, Y, W, S);
		Y += 32.f * S;
		for (int32 Skill = 0; Skill < CraftSkillCount; ++Skill, Y += 35.f * S)
		{
			const int32 XP = CraftSkillXP(Player, Skill), Level = CalyxGear::Level(XP);
			int32 Into = 0, Span = 0;
			const float Filled = ComputeCurveProgress01(XP, Level, CalyxGear::MaxLevel, &CalyxGear::LevelXP, Into, Span);
			const bool bUsed = Skill == Used;
			const float BarY = Y + 23.f * S, BarH = FMath::Max(2.f, 2.5f * S);
			const FLinearColor Ink = bUsed ? J.GoldLeaf : J.Gold;
			B.AddRect(X, BarY, W, BarH, WithAlpha(J.Soft, 0.14f));
			B.AddRectGradH(X, BarY, W * Filled, BarH, WithAlpha(Ink, 0.45f), WithAlpha(Ink, bUsed ? 1.f : 0.8f));
			const float NameW = float(Text.Draw(CraftSkillName(Skill), X, Y + 11.f * S, 11.6f * S, bUsed ? J.GoldLeaf : J.Ivory, EWeight::Bold, 0.f, 0.5f).X);
			Text.Draw(FString::Printf(TEXT("Level %d"), Level), X + NameW + 10.f * S, Y + 11.f * S, 10.2f * S, J.Soft, EWeight::Regular, 0.f, 0.5f);
			Text.Draw(Span > 0 ? FString::Printf(TEXT("%d / %d XP"), Into, Span) : FString(TEXT("Mastered")), X + W, Y + 11.f * S, 9.8f * S,
				Span > 0 ? J.Muted : J.Sage, EWeight::Regular, 1.f, 0.5f);
		}
	}

	/** What a fresh item is for, so making it leads somewhere. */
	static FString AfterCraft(const FCalRecipe& Recipe, const FHudKeyLabels& Keys)
	{
		const bool bSalve = Recipe.Product == ECalItem::HealingSalve;
		const FStringView Key = Keys.Get(bSalve ? ECalBind::Salve : ECalBind::Inventory);
		return FString::Printf(TEXT("Press %.*s %s"), Key.Len(), Key.GetData(),
			bSalve ? TEXT("to use one when you are hurt.") : CalyxGear::IsCoil(Recipe.Product) ? TEXT("to socket it from your bag.") : TEXT("to wear it from your bag."));
	}

	static void DrawWorkshop(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxController& PC, const ACalyxCharacter& Me,
		const FHudState& State, const FString& Reply, float X, float Y, float W, float H, float S)
	{
		const FJournalInk& J = JournalInks();
		const FCalProgress& Player = Me.Profile->Progress();
		const FCalRecipe* Recipe = CalyxCraft::Find(Panel.RecipeId());
		const FCalRecipeState* Is = Panel.StateOf(Panel.RecipeId());
		// The recipes close up a little if there would be no room for the skills below them.
		const float ListW = 288.f * S, SkillsH = (32.f + 35.f * CraftSkillCount) * S, SkillsGap = 22.f * S;
		const int32 Rows = FMath::Max(1, Panel.Rows().Num());
		const float ShelfTop = 14.f * S, ShelfHead = ShelfTop + ShelfHeadH * S;
		const float RowH = FMath::Clamp((H - SkillsH - SkillsGap - ShelfHead) / Rows, 38.f * S, 54.f * S);
		DrawRecipeRows(B, Text, Panel, Player, X, Y, ListW, RowH, S);
		DrawShelfRows(B, Text, Panel, Player, X, Y + RowH * CalyxCraft::Recipes().Num() + ShelfTop, ListW, RowH, S);
		// Same order as CraftSkillName.
		DrawCraftSkills(B, Text, Player, Recipe ? (CalyxCraft::IsBrew(*Recipe) ? 2 : 3) : INDEX_NONE, X, Y + RowH * Rows + ShelfHead + SkillsGap, ListW, S);
		if (const CalyxGear::FShelfItem* Piece = Panel.ShelfAt(Panel.RecipeId()))
		{
			const float PieceX = X + ListW + 44.f * S;
			DrawShelfPiece(B, Text, Panel, PC, Me, State, *Piece, Reply, PieceX, Y, X + W - PieceX, H, S);
			return;
		}
		if (!Recipe || !Is) return;

		const float BX = X + ListW + 44.f * S, BW = X + W - BX, Right = BX + BW;
		const FCalItemInfo& Info = CalyxGear::Info(Recipe->Product);
		const TCHAR* Skill = CraftSkillName(CalyxCraft::IsBrew(*Recipe) ? 2 : 3);
		const float MadeAge = float(Panel.MadeAge(PC, Recipe->Id));
		const bool bMade = MadeAge < 6.f;
		const bool bHere = !Me.Hunt->IsInFoundry();
		const FVector From = Me.GetActorLocation(), CamFwd = PC.GetControlRotation().Vector();

		// What it is, on a dark seal. A ring runs outwards when one has just been made.
		const float Seal = 38.f * S, Glow = FMath::Clamp(1.f - MadeAge / 1.2f, 0.f, 1.f);
		const FVector2D SealC(BX + 40.f * S, Y + 40.f * S);
		const FLinearColor Rim = WithAlpha(bMade ? J.Sage : J.Gold, 0.85f);
		AddJournalSmoke(B, SealC, Seal * 1.5f, Seal * 1.5f, 3.4f, WithAlpha(bMade ? J.Sage : J.Wash, bMade ? 0.20f + 0.30f * Glow : 0.42f));
		if (Glow > 0.f) B.AddArc(SealC, Seal + (3.f + 14.f * (1.f - Glow)) * S, 0.f, 360.f, 40, FMath::Max(1.f, 2.f * S), WithAlpha(J.Sage, Glow));
		AddDisc(B, SealC, Seal, 40, SRGB(54, 30, 19, 0.95f), SRGB(20, 12, 9, 0.95f));
		for (int32 I = 0; I < 4; ++I) B.AddArc(SealC, Seal, I * 90.f + 8.f, I * 90.f + 82.f, 12, FMath::Max(1.f, 1.6f * S), Rim);
		for (const FVector2D& Out : { FVector2D(1, 0), FVector2D(0, 1), FVector2D(-1, 0), FVector2D(0, -1) }) AddJournalLeaf(B, SealC + Out * Seal, Out, 5.f * S, Rim);
		DrawProductGlyph(B, Recipe->Product, SealC, 21.f * S);
		B.Flush(Text.Canvas);
		const float TX = BX + 98.f * S;
		float NameEdge = Right;
		if (Is->Owned > 0)
			NameEdge -= 18.f * S + float(Text.Draw(Is->bStacks ? FString::Printf(TEXT("You have %d of %d"), Is->Owned, CalyxGear::StackLimit(Recipe->Product)) : FString(TEXT("Owned")),
				Right, Y + 21.f * S, 11.6f * S, Is->bStacks ? J.Soft : J.Sage, EWeight::Bold, 1.f, 0.5f).X);
		Text.Draw(FitTextToWidth(Text, Info.Name, 28.f * S, EWeight::Title, 0.f, NameEdge - TX), TX, Y + 18.f * S, 28.f * S, J.Ivory, EWeight::Title, 0.f, 0.5f);
		Text.Draw(FitTextToWidth(Text, Recipe->Note, 12.6f * S, EWeight::Regular, 0.f, Right - TX), TX, Y + 49.f * S, 12.6f * S, J.Soft, EWeight::Regular, 0.f, 0.5f);
		Text.Draw(FString::Printf(TEXT("+%d %s XP"), Recipe->SkillXP, Skill), TX, Y + 71.f * S, 10.8f * S, J.Gold, EWeight::Bold, 0.f, 0.5f);

		// What it takes, and where to get whatever is missing.
		const float NeedRowH = 51.f * S, NeedTop = Y + 128.f * S;
		float RowY = NeedTop;
		DrawJournalHeading(B, Text, TEXT("You need"), BX, Y + 96.f * S, BW, S);
		auto Row = [&](const FString& Name, const FString& Where, const FString& Count, bool bMet, const ESupply* Glyph, const FVector* Place)
		{
			const float MidY = RowY + NeedRowH * 0.5f;
			const FLinearColor Ink = bMet ? J.Sage : J.GoldLeaf;
			const FVector2D Mark(BX + 8.f * S, MidY), GlyphC(BX + 42.f * S, MidY);
			if (bMet) AddJournalCheck(B, Mark, 6.f * S, J.Sage);
			else B.AddDiamondOutline(Mark, 5.f * S, FMath::Max(1.f, 1.5f * S), J.GoldLeaf);
			if (Glyph) DrawSupplyGlyph(B, *Glyph, GlyphC, 14.f * S);
			else AddJournalLeaf(B, GlyphC, FVector2D(0, -1), 12.f * S, J.GoldLeaf);
			AddJournalRule(B, BX + 68.f * S, RowY + NeedRowH - 1.f, BW - 68.f * S, 1.f, J.Line);
			float Edge = Right - 4.f * S - float(Text.Draw(Count, Right - 4.f * S, MidY, 15.f * S, Ink, EWeight::Bold, 1.f, 0.5f).X) - 22.f * S;
			if (Place)
			{
				B.AddBearingDart(FVector2D(Edge - 6.f * S, MidY), HorizontalBearing2D(From, *Place, CamFwd), 6.5f * S, J.GoldLeaf, WithAlpha(J.Soot, 0.8f));
				Edge -= 20.f * S;
				Edge -= float(Text.Draw(JobMetres(From, *Place), Edge, MidY, 11.2f * S, J.Ivory, EWeight::Bold, 1.f, 0.5f).X) + 16.f * S;
			}
			const float TextX = BX + 68.f * S;
			Text.Draw(Name, TextX, RowY + NeedRowH * 0.33f, 12.8f * S, J.Ivory, EWeight::Bold, 0.f, 0.5f);
			Text.Draw(FitTextToWidth(Text, Where, 10.4f * S, EWeight::Regular, 0.f, Edge - TextX), TextX, RowY + NeedRowH * 0.70f, 10.4f * S, J.Muted, EWeight::Regular, 0.f, 0.5f);
			RowY += NeedRowH;
		};
		for (const FSupplyNeed& Need : SupplyNeeds(Player, *Recipe))
		{
			FVector Place;
			const bool bLook = !Need.IsMet() && !Is->IsDone() && bHere && Need.Kind != ESupply::Shards;
			const bool bPlace = bLook && NearestSupply(Me, Need.Kind, Place);
			const TCHAR* Where = bLook && !bPlace ? TEXT("You have picked every spot clean. Come back in a minute") : SupplySource(Need.Kind);
			Row(SupplyName(Need.Kind), Where, FString::Printf(TEXT("%d / %d"), Need.Have, Need.Need), Need.IsMet(), &Need.Kind, bPlace ? &Place : nullptr);
		}
		const int32 Level = CalyxGear::Level(Player.XP);
		if (Level < Info.Level)
			Row(FString::Printf(TEXT("Character level %d"), Info.Level), TEXT("Bring down machines and finish jobs"), FString::Printf(TEXT("%d / %d"), Level, Info.Level), false, nullptr, nullptr);

		// What happened, or what to do next, right above the button. Both keep their place for one, two or three needs.
		const bool bForge = Me.Profile->AtForge();
		const float ButtonH = JobButtonH * S;
		const float ButtonY = FMath::Min(Y + H - ButtonH, FMath::Max(RowY, NeedTop + NeedRowH * 3.f) + 48.f * S), SayY = ButtonY - 19.f * S;
		FString Say;
		FLinearColor SayInk = J.Soft;
		if (bMade)
		{
			Say = FString::Printf(TEXT("Made %s, +%d %s XP.  "), Info.Name, Recipe->SkillXP, Skill) + AfterCraft(*Recipe, State.Keys);
			SayInk = J.Sage;
		}
		else if (!Reply.IsEmpty()) { Say = Reply; SayInk = J.GoldLeaf; }
		else if (Is->IsDone()) Say = TEXT("You already have this. One is all you need.");
		else if (Is->bCanMake) Say = bForge ? TEXT("You have everything. Nell's forge is ready.") : TEXT("You have everything. Take it to Nell's forge.");
		else
		{
			bool bMissing = Level < Info.Level;
			for (const FSupplyNeed& Need : SupplyNeeds(Player, *Recipe)) bMissing |= !Need.IsMet();
			const bool bFull = Is->bStacks && Is->Owned >= CalyxGear::StackLimit(Recipe->Product);
			Say = bMissing && !bFull ? FString(TEXT("Get what is missing, then make it at Nell's forge.")) : Is->Why;
		}
		Text.Draw(FitTextToWidth(Text, Say, 11.4f * S, EWeight::Regular, 0.f, BW), BX, SayY, 11.4f * S, SayInk, EWeight::Regular, 0.f, 0.5f);

		if (!Panel.Buttons().Num()) return;
		const float ButtonW = FMath::Max(226.f * S, float(Text.Measure(Panel.Buttons()[0].Label, 12.f * S, EWeight::Bold).X) + 46.f * S), MidY = ButtonY + ButtonH * 0.5f;
		DrawJobButton(B, Text, Panel, 0, BX, ButtonY, ButtonW, ButtonH, S);
		float NoteX = BX + ButtonW + 16.f * S;
		if (Panel.Buttons()[0].bEnabled) DrawKeycap(B, Text, State.Keys.Get(ECalBind::Interact), NoteX, MidY, S, J.Gold, J.Ivory);
		else if (!bForge && !Is->IsDone())
		{
			FString Way = TEXT("Nell's forge is back in the Reach");
			if (bHere)
			{
				const FVector Forge = CalyxJobWorld::At(ECalJobSite::Mechanic, Me.GetWorld());
				B.AddBearingDart(FVector2D(NoteX + 6.f * S, MidY), HorizontalBearing2D(From, Forge, CamFwd), 6.5f * S, J.GoldLeaf, WithAlpha(J.Soot, 0.8f));
				B.Flush(Text.Canvas);
				NoteX += 21.f * S;
				Way = TEXT("Nell's forge  \u00B7  ") + JobMetres(From, Forge);
			}
			Text.Draw(Way, NoteX, MidY, 11.4f * S, J.Ivory, EWeight::Bold, 0.f, 0.5f);
		}
	}
