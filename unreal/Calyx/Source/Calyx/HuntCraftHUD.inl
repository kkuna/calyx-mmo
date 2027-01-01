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
	static FString RecipeStatus(const FCalProgress& Player, const FCalRecipe& Recipe, const FCalRecipeState& Is, bool bUnlocked, FLinearColor& OutInk)
	{
		const FJournalInk& J = JournalInks();
		OutInk = J.Muted;
		if (Is.IsDone()) return TEXT("Owned");
		OutInk = J.Sage;
		if (Is.bCanMake) return TEXT("Ready to make");
		OutInk = J.Gold;
		if (!bUnlocked) return TEXT("Comes with a town project");
		const int32 Level = CalyxGear::Info(Recipe.Product).Level;
		if (CalyxGear::Level(Player.XP) < Level) return FString::Printf(TEXT("Reach level %d"), Level);
		if (Is.bStacks && Is.Owned + Recipe.Count > CalyxGear::StackLimit(Recipe.Product)) return TEXT("You can't carry more");
		FString Missing;
		for (const FSupplyNeed& Need : SupplyNeeds(Player, Recipe))
			if (!Need.IsMet())
				Missing += FString::Printf(TEXT("%s%d %s"), Missing.IsEmpty() ? TEXT("Need ") : TEXT(", "), Need.Need - Need.Have,
					Need.Kind == ESupply::Sunleaf ? TEXT("Sunleaf") : Need.Kind == ESupply::Salvage ? TEXT("salvage") : TEXT("shards"));
		return Missing.IsEmpty() ? Is.Why : Missing;
	}

	/** The two lines of a row in the Workshop's list. They move apart and the name shrinks a little when the list is long and its rows are low. */
	static void DrawWorkshopLines(const FTextDrawer& Text, const FString& Name, const FLinearColor& NameInk, const FString& Line, const FLinearColor& LineInk,
		float X, float Y, float Body, float W, float S)
	{
		const bool bLow = Body < 42.f * S;
		const float NameSize = (bLow ? 13.4f : 15.f) * S;
		Text.Draw(FitTextToWidth(Text, Name, NameSize, EWeight::Title, 0.f, W), X, Y + Body * (bLow ? 0.28f : 0.34f), NameSize, NameInk, EWeight::Title, 0.f, 0.5f);
		Text.Draw(FitTextToWidth(Text, Line, 10.f * S, EWeight::Regular, 0.f, W), X, Y + Body * (bLow ? 0.79f : 0.74f), 10.f * S, LineInk, EWeight::Regular, 0.f, 0.5f);
	}

	static void DrawRecipeRows(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const FCalProgress& Player, const FCalTown& Town, float X, float Y, float W, float RowH, float S)
	{
		const FJournalInk& J = JournalInks();
		const float Body = RowH - 4.f * S;
		for (const int32 Id : Panel.Rows())
		{
			const FCalRecipe* Recipe = CalyxCraft::Find(Id);
			const FCalRecipeState* Is = Panel.StateOf(Id);
			if (!Recipe || !Is) continue;
			const bool bChosen = Id == Panel.RecipeId();
			const bool bUnlocked = CalyxCraft::Unlocked(*Recipe, Town);
			FLinearColor Ink;
			const FString Status = RecipeStatus(Player, *Recipe, *Is, bUnlocked, Ink);
			DrawJournalRow(B, X, Y, W, Body, S, bChosen, Panel.IsHovered(ECalJobAct::Select, Id));
			DrawProductGlyph(B, Recipe->Product, FVector2D(X + 40.f * S, Y + Body * 0.5f), 14.f * S, Is->IsDone() || !bUnlocked ? 0.6f : 1.f);
			const FVector2D Mark(X + W - 20.f * S, Y + Body * 0.5f);
			if (Is->IsDone()) AddJournalCheck(B, Mark, 5.5f * S, WithAlpha(J.Sage, 0.7f));
			else if (Is->bCanMake) B.AddDiamond(Mark, 4.5f * S, J.Sage);
			B.Flush(Text.Canvas);
			const float TextX = X + 66.f * S, TextW = W - 102.f * S;
			DrawWorkshopLines(Text, CalyxCraft::Name(*Recipe), bChosen ? J.GoldLeaf : Is->IsDone() || !bUnlocked ? J.Soft : J.Ivory, Status, Ink, TextX, Y, Body, TextW, S);
			Panel.AddHit(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + Body)), ECalJobAct::Select, Id);
			Y += RowH;
		}
	}

	static void DrawTemperRow(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, float X, float Y, float W, float RowH, float S)
	{
		const FJournalInk& J = JournalInks();
		constexpr int32 Id = FCalyxJobPanel::TemperId;
		const FCalRecipeState* Is = Panel.StateOf(Id);
		if (!Is) return;
		const float Body = RowH - 4.f * S, TextX = X + 66.f * S, TextW = W - 102.f * S;
		const bool bChosen = Id == Panel.RecipeId();
		DrawJournalRow(B, X, Y, W, Body, S, bChosen, Panel.IsHovered(ECalJobAct::Select, Id));
		// An anvil.
		const FVector2D C(X + 40.f * S, Y + Body * 0.5f);
		const float R = 13.f * S;
		const FVector2D Top[4] = { C + FVector2D(-0.95, -0.55) * R, C + FVector2D(0.8, -0.55) * R, C + FVector2D(0.55, -0.05) * R, C + FVector2D(-0.3, -0.05) * R };
		B.AddConvexPoly(Top, 4, J.Soft);
		B.AddRect(float(C.X) - 0.18f * R, float(C.Y) - 0.05f * R, 0.56f * R, 0.45f * R, J.Soft);
		B.AddRect(float(C.X) - 0.48f * R, float(C.Y) + 0.38f * R, 1.16f * R, 0.24f * R, J.Soft);
		if (Is->bCanMake) B.AddDiamond(FVector2D(X + W - 20.f * S, Y + Body * 0.5f), 4.5f * S, J.Sage);
		B.Flush(Text.Canvas);
		DrawWorkshopLines(Text, TEXT("Temper your gear"), bChosen ? J.GoldLeaf : J.Ivory, TEXT("Raise armor and power"), J.Muted, TextX, Y, Body, TextW, S);
		Panel.AddHit(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + Body)), ECalJobAct::Select, Id);
	}

	/** Every worn piece, what one temper would change and what it costs, all to be seen before paying. */
	static void DrawTemper(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxController& PC, const ACalyxCharacter& Me,
		const FHudState& State, const FString& Reply, float X, float Y, float W, float H, float S)
	{
		const FJournalInk& J = JournalInks();
		const FCalProgress& Player = Me.Profile->Progress();
		Text.Draw(TEXT("Temper your gear"), X, Y + 18.f * S, 28.f * S, J.Ivory, EWeight::Title, 0.f, 0.5f);
		Text.Draw(FitTextToWidth(Text, TEXT("Each press goes to the next item level that adds armor or power. Bonus stats stay as they are."), 12.6f * S, EWeight::Regular, 0.f, W),
			X, Y + 46.f * S, 12.6f * S, J.Soft, EWeight::Regular, 0.f, 0.5f);
		DrawJournalHeading(B, Text, TEXT("What you wear"), X, Y + 70.f * S, W, S);
		const float ListTop = Y + 100.f * S, ButtonH = JobButtonH * S;
		const float RowH = FMath::Clamp((H - 100.f * S - ButtonH - 58.f * S) / FMath::Max(1, Panel.WornPieces().Num()), 32.f * S, 44.f * S), Body = RowH - 3.f * S;
		float RowY = ListTop;
		for (int32 Index = 0; Index < Panel.WornPieces().Num(); ++Index, RowY += RowH)
		{
			const FCalItemRow* Row = CalyxGear::Find(Player, Panel.WornPieces()[Index]);
			if (!Row) continue;
			const bool bChosen = Row->Id == Panel.ChosenPiece();
			const float MidY = RowY + Body * 0.5f;
			const FLinearColor Ink = CalyxGear::QualityColor(CalyxGear::Quality(*Row));
			const CalyxGear::FTemperStep Step = CalyxGear::TemperStep(*Row);
			const CalyxGear::FPrice Price = CalyxGear::TemperPrice(*Row);
			DrawJournalRow(B, X, RowY, W, Body, S, bChosen, Panel.IsHovered(ECalJobAct::Piece, Index));
			DrawLootItemGlyph(B, Row->Kind, FVector2D(X + 36.f * S, MidY), 12.f * S, J.Ivory, Ink);
			float Edge = X + W - 6.f * S;
			auto Cost = [&](ESupply Kind, int32 Need, int32 Have)
			{
				DrawSupplyGlyph(B, Kind, FVector2D(Edge - 7.f * S, MidY), 7.f * S, Have >= Need ? 1.f : 0.5f);
				B.Flush(Text.Canvas);
				Text.Draw(FString::FromInt(Need), Edge - 18.f * S, MidY, 12.f * S, Have >= Need ? J.Ivory : J.Gold, EWeight::Bold, 1.f, 0.5f);
				Edge -= (Kind == ESupply::Salvage ? 48.f : 62.f) * S;
			};
			if (Step.Level > 0)
			{
				Cost(ESupply::Salvage, Price.Salvage, Player.Salvage);
				Cost(ESupply::Shards, Price.Shards, Player.Shards);
			}
			B.Flush(Text.Canvas);
			const float TextX = X + 60.f * S, GainX = X + W * 0.46f;
			Text.Draw(FitTextToWidth(Text, CalyxGear::Title(*Row), 13.4f * S, EWeight::Title, 0.f, GainX - TextX - 10.f * S), TextX, RowY + Body * 0.33f, 13.4f * S, Ink, EWeight::Title, 0.f, 0.5f);
			Text.Draw(Step.Level > 0 ? FString::Printf(TEXT("Item level %d to %d"), CalyxGear::ItemLevel(*Row), Step.Level) : FString::Printf(TEXT("Item level %d"), CalyxGear::ItemLevel(*Row)),
				TextX, RowY + Body * 0.74f, 9.8f * S, J.Muted, EWeight::Regular, 0.f, 0.5f);
			Text.Draw(FitTextToWidth(Text, CalyxGear::TemperText(Step), 11.4f * S, EWeight::Bold, 0.f, Edge - GainX), GainX, MidY, 11.4f * S,
				Step.Grows() ? J.Sage : J.Gold, EWeight::Bold, 0.f, 0.5f);
			Panel.AddHit(FBox2D(FVector2D(X, RowY), FVector2D(X + W, RowY + Body)), ECalJobAct::Piece, Index);
		}

		const FCalRecipeState* Is = Panel.StateOf(FCalyxJobPanel::TemperId);
		const FCalItemRow* Chosen = CalyxGear::Find(Player, Panel.ChosenPiece());
		const bool bMade = Panel.MadeAge(PC, FCalyxJobPanel::TemperId) < 6.0, bForge = Me.Profile->AtForge();
		const float ButtonY = FMath::Min(Y + H - ButtonH, RowY + 52.f * S);
		const FString Say = bMade && Chosen ? FString::Printf(TEXT("%s is now item level %d."), *CalyxGear::Title(*Chosen), CalyxGear::ItemLevel(*Chosen))
			: !Reply.IsEmpty() ? Reply
			: Is && !Is->bCanMake ? Is->Why
			: bForge ? FString::Printf(TEXT("You have %d shards and %d salvage."), Player.Shards, Player.Salvage) : FString(TEXT("Visit Nell's forge to temper this."));
		Text.Draw(FitTextToWidth(Text, Say, 11.4f * S, EWeight::Regular, 0.f, W), X, ButtonY - 34.f * S, 11.4f * S, bMade ? J.Sage : J.Soft, EWeight::Regular, 0.f, 0.5f);
		Text.Draw(TEXT("Left and Right choose a piece. Gear in your bag can be tempered from its own page while you stand here."), X, ButtonY - 15.f * S, 10.f * S, J.Muted, EWeight::Regular, 0.f, 0.5f);
		if (!Panel.Buttons().Num()) return;
		const float ButtonW = FMath::Max(226.f * S, float(Text.Measure(Panel.Buttons()[0].Label, 12.f * S, EWeight::Bold).X) + 46.f * S);
		DrawJobButton(B, Text, Panel, 0, X, ButtonY, ButtonW, ButtonH, S);
		if (Panel.Buttons()[0].bEnabled) DrawKeycap(B, Text, State.Keys.Get(ECalBind::Interact), X + ButtonW + 16.f * S, ButtonY + ButtonH * 0.5f, S, J.Gold, J.Ivory);
	}

	/** Work Nell takes on for machine parts. One row for each kind of order. */
	static void DrawOrderRows(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const FCalProgress& Player, float X, float Y, float W, float RowH, float S)
	{
		const FJournalInk& J = JournalInks();
		const float Body = RowH - 4.f * S;
		for (const int32 Id : Panel.Rows())
		{
			const FCalCommission* Order = FCalyxJobPanel::OrderAt(Id);
			const FCalForgePart* Part = Order ? CalyxCommission::FindPart(Order->Part) : nullptr;
			const FCalRecipeState* Is = Panel.StateOf(Id);
			if (!Part || !Is) continue;
			const bool bChosen = Id == Panel.RecipeId();
			const int32 Have = CalyxCommission::Count(Player, Part->Id);
			DrawJournalRow(B, X, Y, W, Body, S, bChosen, Panel.IsHovered(ECalJobAct::Select, Id));
			DrawPartGlyph(B, FVector2D(X + 40.f * S, Y + Body * 0.5f), 12.f * S);
			if (Is->bCanMake) B.AddDiamond(FVector2D(X + W - 20.f * S, Y + Body * 0.5f), 4.5f * S, J.Sage);
			B.Flush(Text.Canvas);
			DrawWorkshopLines(Text, Order->Title, bChosen ? J.GoldLeaf : J.Ivory,
				Is->bCanMake ? FString(TEXT("Ready to make")) : FString::Printf(TEXT("%d of %d %s"), Have, Order->Count, Part->Plural),
				Is->bCanMake || Have >= Order->Count ? J.Sage : J.Gold, X + 66.f * S, Y, Body, W - 102.f * S, S);
			Panel.AddHit(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + Body)), ECalJobAct::Select, Id);
			Y += RowH;
		}
	}

	/** Choose the piece, then see what it will be, what it would replace and what it costs. Shows the real piece once it is made. */
	static void DrawOrder(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxController& PC, const ACalyxCharacter& Me,
		const FHudState& State, const FCalCommission& Order, const FString& Reply, float X, float Y, float W, float H, float S)
	{
		const FJournalInk& J = JournalInks();
		const FCalProgress& Player = Me.Profile->Progress();
		const FCalForgePart* Part = CalyxCommission::FindPart(Order.Part);
		if (!Part) return;
		Text.Draw(Order.Title, X, Y + 18.f * S, 28.f * S, J.Ivory, EWeight::Title, 0.f, 0.5f);
		Text.Draw(FitTextToWidth(Text, Order.Note, 12.6f * S, EWeight::Regular, 0.f, W), X, Y + 46.f * S, 12.6f * S, J.Soft, EWeight::Regular, 0.f, 0.5f);

		DrawJournalHeading(B, Text, TEXT("Choose a piece"), X, Y + 66.f * S, W, S);
		constexpr int32 Columns = 5;
		const float CellW = W / Columns, CellH = 34.f * S, GridY = Y + 97.f * S;
		const int32 Level = CalyxGear::Level(Player.XP);
		for (int32 Index = 0; Index < CalyxCommission::Kinds().Num(); ++Index)
		{
			const ECalItem Kind = CalyxCommission::Kinds()[Index];
			const FCalItemInfo& Info = CalyxGear::Info(Kind);
			const bool bChosen = Kind == Panel.ChosenKind(), bOver = Panel.IsHovered(ECalJobAct::Piece, Index), bLocked = Level < Info.Level;
			const float CX = X + CellW * (Index % Columns), CY = GridY + CellH * (Index / Columns), Body = CellH - 3.f * S, MidY = CY + Body * 0.5f, Wide = CellW - 6.f * S;
			if (bChosen || bOver) B.AddRectGradH(CX, CY, Wide, Body, WithAlpha(J.Wash, bChosen ? 0.55f : 0.26f), WithAlpha(J.Wash, bChosen ? 0.18f : 0.f));
			if (bChosen) AddJournalRule(B, CX, CY + Body - FMath::Max(1.f, 1.4f * S), Wide, 1.4f * S, J.Gold);
			DrawLootItemGlyph(B, Kind, FVector2D(CX + 15.f * S, MidY), 10.f * S, WithAlpha(J.Ivory, bLocked ? 0.4f : 1.f), WithAlpha(bChosen ? J.GoldLeaf : J.Gold, bLocked ? 0.4f : 1.f));
			B.Flush(Text.Canvas);
			const float TextX = CX + 31.f * S, TextW = Wide - 33.f * S;
			Text.Draw(FitTextToWidth(Text, Info.Name, 11.2f * S, EWeight::Bold, 0.f, TextW), TextX, bLocked ? CY + Body * 0.32f : MidY, 11.2f * S,
				bChosen ? J.GoldLeaf : bLocked ? J.Muted : J.Ivory, EWeight::Bold, 0.f, 0.5f);
			if (bLocked) Text.Draw(FString::Printf(TEXT("Level %d"), Info.Level), TextX, CY + Body * 0.76f, 9.2f * S, J.Muted, EWeight::Regular, 0.f, 0.5f);
			Panel.AddHit(FBox2D(FVector2D(CX, CY), FVector2D(CX + Wide, CY + Body)), ECalJobAct::Piece, Index);
		}

		const ECalItem Kind = Panel.ChosenKind();
		const FCalItemInfo& Info = CalyxGear::Info(Kind);
		const FCalItemRow* New = CalyxGear::Find(Player, Panel.Commissioned());
		const FCalItemRow Rare = CalyxCommission::Preview(Player, Kind, ECalRarity::Rare), Epic = CalyxCommission::Preview(Player, Kind, ECalRarity::Epic);
		const FCalItemRow* Worn = CalyxGear::IsWeapon(Kind)
			? Player.Items.FindByPredicate([&](const FCalItemRow& It) { return It.Kind == Kind && It.Equipped != ECalSlot::None; })
			: CalyxGear::Worn(Player, Info.Slot);
		const float Gap = 22.f * S, Wide = (W - Gap * 2.f) / 3.f, Top = GridY + CellH * 3.f + 8.f * S;
		float At = X, LineY = 0.f;
		auto Head = [&](const TCHAR* Title, int32 Column)
		{
			At = X + (Wide + Gap) * Column;
			DrawJournalHeading(B, Text, Title, At, Top, Wide, S);
			LineY = Top + 38.f * S;
		};
		auto Say = [&](const FString& Value, const FLinearColor& Color, EWeight Face)
		{
			Text.Draw(FitTextToWidth(Text, Value, 12.4f * S, Face, 0.f, Wide), At, LineY, 12.4f * S, Color, Face, 0.f, 0.5f);
			LineY += 19.5f * S;
		};
		auto Span = [](int32 Low, int32 High, const TCHAR* What) { return Low == High ? FString::Printf(TEXT("%d %s"), Low, What) : FString::Printf(TEXT("%d or %d %s"), Low, High, What); };
		auto Sockets = [&]() { if (Info.Sockets) Say(FString::Printf(TEXT("%d coil socket%s"), Info.Sockets, Info.Sockets == 1 ? TEXT("") : TEXT("s")), J.Soft, EWeight::Regular); };
		auto Stats = [&](const FCalItemRow& It)
		{
			Say(CalyxGear::Title(It), CalyxGear::QualityColor(CalyxGear::Quality(It)), EWeight::Bold);
			Say(FString::Printf(TEXT("%s, item level %d"), CalyxGear::QualityName(CalyxGear::Quality(It)), CalyxGear::ItemLevel(It)), J.Soft, EWeight::Regular);
			if (CalyxGear::Armor(It) > 0) Say(FString::Printf(TEXT("%d armor"), CalyxGear::Armor(It)), J.Ivory, EWeight::Bold);
			if (CalyxGear::Power(It) > 0) Say(FString::Printf(TEXT("%d power"), CalyxGear::Power(It)), J.Ivory, EWeight::Bold);
			for (const FCalAffix& Affix : It.Affixes) Say(CalyxGear::AffixText(Affix), CalyxGear::QualityColor(ECalRarity::Uncommon), EWeight::Regular);
		};
		if (New)
		{
			Head(TEXT("Nell made this"), 0);
			Stats(*New);
		}
		else
		{
			Head(TEXT("What you will get"), 0);
			Say(Info.Name, CalyxGear::QualityColor(ECalRarity::Rare), EWeight::Bold);
			Say(FString::Printf(TEXT("Item level %d"), CalyxGear::ItemLevel(Rare)), J.Soft, EWeight::Regular);
			if (CalyxGear::Armor(Rare) > 0) Say(Span(CalyxGear::Armor(Rare), CalyxGear::Armor(Epic), TEXT("armor")), J.Ivory, EWeight::Bold);
			if (CalyxGear::Power(Rare) > 0) Say(Span(CalyxGear::Power(Rare), CalyxGear::Power(Epic), TEXT("power")), J.Ivory, EWeight::Bold);
			Say(FString::Printf(TEXT("Rare, 2 bonus stats: %d in 100"), 100 - FMath::RoundToInt(Order.EpicOdds * 100.f)), CalyxGear::QualityColor(ECalRarity::Rare), EWeight::Regular);
			Say(FString::Printf(TEXT("Epic, 3 bonus stats: %d in 100"), FMath::RoundToInt(Order.EpicOdds * 100.f)), CalyxGear::QualityColor(ECalRarity::Epic), EWeight::Regular);
		}
		Sockets();
		Head(TEXT("You are wearing"), 1);
		if (Worn) { Stats(*Worn); Sockets(); }
		else Say(TEXT("Nothing"), J.Muted, EWeight::Regular);

		Head(TEXT("It costs"), 2);
		const CalyxGear::FPrice Price = CalyxCommission::Price(Player, Order);
		const int32 Parts = CalyxCommission::Count(Player, Part->Id);
		auto Cost = [&](int32 Have, int32 Need, const TCHAR* Name, const ESupply* Glyph)
		{
			const FVector2D Mark(At + 10.f * S, LineY + 2.f * S);
			if (Glyph) DrawSupplyGlyph(B, *Glyph, Mark, 9.f * S); else DrawPartGlyph(B, Mark, 9.5f * S);
			B.Flush(Text.Canvas);
			const bool bMet = Have >= Need;
			const float CountW = float(Text.Draw(FString::Printf(TEXT("%d / %d"), Have, Need), At + Wide, Mark.Y, 13.4f * S, bMet ? J.Sage : J.GoldLeaf, EWeight::Bold, 1.f, 0.5f).X);
			Text.Draw(FitTextToWidth(Text, Name, 12.4f * S, EWeight::Bold, 0.f, Wide - CountW - 36.f * S), At + 27.f * S, Mark.Y, 12.4f * S, J.Ivory, EWeight::Bold, 0.f, 0.5f);
			LineY += 27.f * S;
		};
		const ESupply Salvage = ESupply::Salvage, Shards = ESupply::Shards;
		Cost(Parts, Order.Count, Part->Plural, nullptr);
		Cost(Player.Salvage, Price.Salvage, TEXT("Salvage"), &Salvage);
		Cost(Player.Shards, Price.Shards, TEXT("Shards"), &Shards);

		const FCalRecipeState* Is = Panel.StateOf(Panel.RecipeId());
		const bool bForge = Me.Profile->AtForge(), bMade = New && Panel.MadeAge(PC, Panel.RecipeId()) < 10.0;
		const float ButtonH = JobButtonH * S, ButtonY = FMath::Min(Y + H - ButtonH, Top + 38.f * S + 19.5f * 7.f * S + 44.f * S);
		const FStringView Bag = State.Keys.Get(ECalBind::Inventory);
		const FString Line = bMade ? FString::Printf(TEXT("It's yours. Press %.*s to wear it."), Bag.Len(), Bag.GetData())
			: !Reply.IsEmpty() ? Reply
			: Parts < Order.Count ? FString::Printf(TEXT("%s."), Part->Source)
			: Is && !Is->bCanMake ? Is->Why
			: bForge ? FString(TEXT("You have everything. The level, quality and bonus stats are settled when Nell makes it."))
			: FString(TEXT("You have everything. Take it to Nell's forge."));
		Text.Draw(FitTextToWidth(Text, Line, 11.4f * S, EWeight::Regular, 0.f, W), X, ButtonY - 18.f * S, 11.4f * S, bMade ? J.Sage : J.Soft, EWeight::Regular, 0.f, 0.5f);
		if (!Panel.Buttons().Num()) return;
		const float ButtonW = FMath::Max(226.f * S, float(Text.Measure(Panel.Buttons()[0].Label, 12.f * S, EWeight::Bold).X) + 46.f * S);
		DrawJobButton(B, Text, Panel, 0, X, ButtonY, ButtonW, ButtonH, S);
		float NoteX = X + ButtonW + 16.f * S;
		if (Panel.Buttons()[0].bEnabled) NoteX += DrawKeycap(B, Text, State.Keys.Get(ECalBind::Interact), NoteX, ButtonY + ButtonH * 0.5f, S, J.Gold, J.Ivory) + 16.f * S;
		Text.Draw(TEXT("Left and Right choose a piece"), NoteX, ButtonY + ButtonH * 0.5f, 10.4f * S, J.Muted, EWeight::Regular, 0.f, 0.5f);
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
			DrawWorkshopLines(Text, CalyxGear::Title(Piece->Row), WithAlpha(Ink, Piece->bSold ? 0.5f : 1.f),
				FString::Printf(TEXT("Item level %d"), CalyxGear::ItemLevel(Piece->Row)), J.Muted, TextX, Y, Body, Edge - TextX, S);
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
			const int32 XP = CraftSkillXP(Player, Skill), Level = CalyxGear::SkillLevel(XP);
			int32 Into = 0, Span = 0;
			const float Filled = ComputeCurveProgress01(XP, Level, CalyxGear::MaxLevel, &CalyxGear::SkillLevelXP, Into, Span);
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
		// The recipes close up a little if there would be no room for the skills below them. In a very low window the skills stay out.
		const float ListW = 288.f * S, SkillsH = (32.f + 35.f * CraftSkillCount) * S, SkillsGap = 22.f * S;
		const int32 Rows = FMath::Max(1, Panel.Rows().Num());
		const float ShelfTop = 14.f * S, ShelfHead = ShelfTop + ShelfHeadH * S;
		const float Tight = (H - SkillsH - SkillsGap - ShelfHead) / Rows;
		const bool bSkills = Tight >= 33.f * S;
		const float RowH = bSkills ? FMath::Min(Tight, 54.f * S) : FMath::Clamp((H - ShelfHead) / Rows, 33.f * S, 54.f * S);
		const int32 Orders = CalyxCommission::Orders().Num();
		DrawRecipeRows(B, Text, Panel, Player, Me.Profile->Town(), X, Y, ListW, RowH, S);
		DrawTemperRow(B, Text, Panel, X, Y + RowH * CalyxCraft::Recipes().Num(), ListW, RowH, S);
		DrawOrderRows(B, Text, Panel, Player, X, Y + RowH * (CalyxCraft::Recipes().Num() + 1), ListW, RowH, S);
		DrawShelfRows(B, Text, Panel, Player, X, Y + RowH * (CalyxCraft::Recipes().Num() + 1 + Orders) + ShelfTop, ListW, RowH, S);
		const FCalCommission* Order = FCalyxJobPanel::OrderAt(Panel.RecipeId());
		// Same order as CraftSkillName.
		if (bSkills) DrawCraftSkills(B, Text, Player, Recipe ? (CalyxCraft::IsBrew(*Recipe) ? 2 : 3) : Order || Panel.RecipeId() == FCalyxJobPanel::TemperId ? 3 : INDEX_NONE, X, Y + RowH * Rows + ShelfHead + SkillsGap, ListW, S);
		if (const CalyxGear::FShelfItem* Piece = Panel.ShelfAt(Panel.RecipeId()))
		{
			const float PieceX = X + ListW + 44.f * S;
			DrawShelfPiece(B, Text, Panel, PC, Me, State, *Piece, Reply, PieceX, Y, X + W - PieceX, H, S);
			return;
		}
		if (Order)
		{
			const float OrderX = X + ListW + 44.f * S;
			DrawOrder(B, Text, Panel, PC, Me, State, *Order, Reply, OrderX, Y, X + W - OrderX, H, S);
			return;
		}
		if (Panel.RecipeId() == FCalyxJobPanel::TemperId)
		{
			const float GearX = X + ListW + 44.f * S;
			DrawTemper(B, Text, Panel, PC, Me, State, Reply, GearX, Y, X + W - GearX, H, S);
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
		Text.Draw(FitTextToWidth(Text, CalyxCraft::Name(*Recipe), 28.f * S, EWeight::Title, 0.f, NameEdge - TX), TX, Y + 18.f * S, 28.f * S, J.Ivory, EWeight::Title, 0.f, 0.5f);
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
			Say = FString::Printf(TEXT("Made %s, +%d %s XP.  "), CalyxCraft::Name(*Recipe), Recipe->SkillXP, Skill) + AfterCraft(*Recipe, State.Keys);
			SayInk = J.Sage;
		}
		else if (!Reply.IsEmpty()) { Say = Reply; SayInk = J.GoldLeaf; }
		else if (Is->IsDone()) Say = TEXT("You already have this. One is all you need.");
		else if (Is->bCanMake) Say = bForge ? TEXT("You have everything. Nell's forge is ready.") : TEXT("You have everything. Take it to Nell's forge.");
		else
		{
			const bool bUnlocked = CalyxCraft::Unlocked(*Recipe, Me.Profile->Town());
			bool bMissing = Level < Info.Level;
			for (const FSupplyNeed& Need : SupplyNeeds(Player, *Recipe)) bMissing |= !Need.IsMet();
			const bool bFull = Is->bStacks && Is->Owned + Recipe->Count > CalyxGear::StackLimit(Recipe->Product);
			Say = bUnlocked && bMissing && !bFull ? FString(TEXT("Get what is missing, then make it at Nell's forge.")) : Is->Why;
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

	// ------------------------------------------------------------------ the town board

	static ESupply SupplyOf(ECalTownSupply Supply)
	{
		return Supply == ECalTownSupply::Shards ? ESupply::Shards : Supply == ECalTownSupply::Salvage ? ESupply::Salvage : ESupply::Sunleaf;
	}

	/** What Sunreach is building, what it still needs, who has paid so far, and what this player can give. Beside the board, like a job offer. */
	static void DrawTownBoard(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxCharacter& Me, const FString& Reply,
		float ViewW, float ViewH, float Scale)
	{
		const FJournalInk& J = JournalInks();
		const FCalProgress& Player = Me.Profile->Progress();
		const FCalTown& Town = Me.Profile->Town();
		const FCalTownProject* Project = CalyxTown::Find(FCalyxJobPanel::TownProject(Town));
		if (!Project) return;
		const FCalTownWorks* Works = CalyxTown::Works(Town, Project->Id);
		const bool bDone = CalyxTown::IsDone(Town, Project->Id);
		static const TArray<FCalTownGiver> Nobody;
		const TArray<FCalTownGiver>& Givers = Works ? Works->Givers : Nobody;

		const float S = FMath::Min(Scale, FMath::Min(ViewW * 0.44f / 448.f, ViewH / 640.f)), Side = 22.f * S, W = 448.f * S, Inner = W - Side * 2.f;
		const auto Story = WrapJobText(Text, bDone ? Project->Finished : Project->Story, 12.4f * S, EWeight::Regular, Inner);
		const auto Unlocks = WrapJobText(Text, Project->Unlocks, 11.8f * S, EWeight::Bold, Inner);
		const auto Say = WrapJobText(Text, Reply, 11.f * S, EWeight::Regular, Inner);
		const float NeedH = 50.f * S, NameH = 21.f * S, FootH = 58.f * S;
		const float Above = (82.f + 34.f + 12.f + 34.f + 12.f + 34.f + 34.f) * S + 18.f * S * (Story.Num() + Unlocks.Num()) + NeedH * CalTownSupplies + 18.f * S * FMath::Max(1, Say.Num());
		// A few people each get a line with what they gave. A crowd gets two columns of names, which matter more than the numbers.
		// Twenty friends fit. A short window shows the first of them and counts the rest.
		const int32 Space = FMath::Max(1, FMath::FloorToInt((ViewH - 32.f - Above - FootH) / NameH)), Columns = Givers.Num() > FMath::Min(5, Space) ? 2 : 1;
		const int32 Fit = FMath::Min(Space, FMath::DivideAndRoundUp(FMath::Max(1, Givers.Num()), Columns));
		const float H = Above + NameH * Fit + FootH;
		const float X = (ViewW + FMath::Min(ViewW, ViewH * 16.f / 9.f)) * 0.5f - W - 14.f * S;
		const float Top = FMath::Max(16.f, FMath::Min(ViewH * 0.12f, ViewH - 16.f - H)), BX = X + Side, Right = BX + Inner;

		const float FadeX = X - 190.f * S, FadeW = BX - FadeX;
		constexpr int32 Steps = 6;
		auto Shade = [&](int32 Step) { return WithAlpha(J.Umber, 0.82f * FMath::SmoothStep(0.f, 1.f, float(Step) / Steps)); };
		for (int32 I = 0; I < Steps; ++I) B.AddRectGradH(FadeX + FadeW * I / Steps, 0, FadeW / Steps, ViewH, Shade(I), Shade(I + 1));
		B.AddRectGradH(BX, 0, ViewW - BX, ViewH, Shade(Steps), WithAlpha(J.Umber, 0.88f));
		AddJournalSmoke(B, FVector2D(X + W * 0.62f, Top + H * 0.52f), W * 0.72f, H * 0.66f, 2.7f, WithAlpha(J.Soot, 0.34f));
		AddJournalSmoke(B, FVector2D(X + W * 0.85f, ViewH * 1.02f), W * 0.9f, ViewH * 0.34f, 1.1f, WithAlpha(J.Oxblood, 0.32f));
		B.Flush(Text.Canvas);

		float Y = Top;
		Text.Draw(TEXT("Town board"), BX, Y + 22.f * S, 26.f * S, J.GoldLeaf, EWeight::Title, 0.f, 0.5f);
		Text.Draw(TEXT("What Sunreach builds together"), BX, Y + 48.f * S, 11.f * S, J.Soft, EWeight::Regular, 0.f, 0.5f);
		AddJournalRule(B, BX, Y + 64.f * S, Inner, S, J.Gold);
		DrawJournalClose(B, Text, Panel, Right, Y + 22.f * S, S);
		Y += 82.f * S;

		const float Share = CalyxTown::Done01(Town, Project->Id);
		const float ShareW = float(Text.Draw(bDone ? FString(TEXT("Finished")) : FString::Printf(TEXT("%d%%"), FMath::FloorToInt(Share * 100.f)), Right, Y + 12.f * S, 15.f * S,
			bDone ? J.Sage : J.Gold, EWeight::Bold, 1.f, 0.5f).X);
		Text.Draw(FitTextToWidth(Text, Project->Title, 21.f * S, EWeight::Title, 0.f, Inner - ShareW - 14.f * S), BX, Y + 12.f * S, 21.f * S, J.Ivory, EWeight::Title, 0.f, 0.5f);
		Y += 34.f * S;
		for (const FString& Line : Story) { Text.Draw(Line, BX, Y, 12.4f * S, J.Soft); Y += 18.f * S; }
		Y += 12.f * S;

		DrawJournalHeading(B, Text, bDone ? TEXT("What it took") : TEXT("What it needs"), BX, Y, Inner, S);
		Y += 34.f * S;
		for (int32 I = 0; I < CalTownSupplies; ++I, Y += NeedH)
		{
			const ECalTownSupply Supply = ECalTownSupply(I);
			const int32 Row = FCalyxJobPanel::FirstSupplyId + I, Need = Project->Bill.Of(Supply), Given = Works ? Works->Given.Of(Supply) : 0;
			const bool bPaid = bDone || Given >= Need, bChosen = !bDone && Panel.ChosenId() == Row;
			const float Body = NeedH - 5.f * S, MidY = Y + Body * 0.36f, BarX = BX + 58.f * S, BarW = Right - 4.f * S - BarX, BarY = Y + Body - 11.f * S, BarH = FMath::Max(3.f, 4.f * S);
			if (!bDone)
			{
				DrawJournalRow(B, BX, Y, Inner, Body, S, bChosen, Panel.IsHovered(ECalJobAct::Select, Row));
				Panel.AddHit(FBox2D(FVector2D(BX, Y), FVector2D(Right, Y + Body)), ECalJobAct::Select, Row);
			}
			DrawSupplyGlyph(B, SupplyOf(Supply), FVector2D(BX + 38.f * S, Y + Body * 0.5f), 12.f * S);
			B.AddRect(BarX, BarY, BarW, BarH, WithAlpha(J.Soft, 0.16f));
			B.AddRectGradH(BarX, BarY, BarW * (bDone ? 1.f : FMath::Clamp(float(Given) / float(FMath::Max(1, Need)), 0.f, 1.f)), BarH,
				WithAlpha(bPaid ? J.Sage : J.Gold, 0.55f), bPaid ? J.Sage : J.GoldLeaf);
			B.Flush(Text.Canvas);
			const float NameW = float(Text.Draw(SupplyName(SupplyOf(Supply)), BarX, MidY, 13.4f * S, bChosen ? J.GoldLeaf : J.Ivory, EWeight::Bold, 0.f, 0.5f).X);
			if (!bDone) Text.Draw(FString::Printf(TEXT("You have %s"), *FText::AsNumber(CalyxTown::Carried(Player, Supply)).ToString()), BarX + NameW + 12.f * S, MidY, 10.4f * S, J.Muted, EWeight::Regular, 0.f, 0.5f);
			Text.Draw(FString::Printf(TEXT("%s / %s"), *FText::AsNumber(Given).ToString(), *FText::AsNumber(Need).ToString()), Right - 4.f * S, MidY, 13.f * S,
				bPaid ? J.Sage : J.Ivory, EWeight::Bold, 1.f, 0.5f);
		}
		Y += 12.f * S;

		DrawJournalHeading(B, Text, Givers.Num() == 1 ? FString(TEXT("1 person has given")) : Givers.Num() ? FString::Printf(TEXT("%d people have given"), Givers.Num()) : FString(TEXT("Who has given")), BX, Y, Inner, S);
		Y += 34.f * S;
		if (!Givers.Num()) Text.Draw(TEXT("Nobody yet. Be the first name here."), BX, Y + NameH * 0.5f, 11.8f * S, J.Muted, EWeight::Regular, 0.f, 0.5f);
		const int32 Room = Fit * Columns, Shown = Givers.Num() > Room ? Room - 1 : Givers.Num();
		const float ColumnW = (Inner - 20.f * S * (Columns - 1)) / Columns;
		for (int32 I = 0; I < Shown; ++I)
		{
			const FCalTownGiver& Giver = Givers[I];
			const float CX = BX + (I % Columns) * (ColumnW + 20.f * S), CY = Y + NameH * (I / Columns + 0.5f);
			float Edge = CX + ColumnW;
			for (int32 K = CalTownSupplies - 1; K >= 0 && Columns == 1; --K)
			{
				const int32 Gave = Giver.Given.Of(ECalTownSupply(K));
				if (Gave <= 0) continue;
				Edge -= float(Text.Draw(FText::AsNumber(Gave).ToString(), Edge, CY, 10.2f * S, J.Soft, EWeight::Regular, 1.f, 0.5f).X) + 8.f * S;
				DrawSupplyGlyph(B, SupplyOf(ECalTownSupply(K)), FVector2D(Edge, CY), 5.f * S);
				Edge -= 11.f * S;
			}
			B.Flush(Text.Canvas);
			Text.Draw(FitTextToWidth(Text, Giver.Name, 12.f * S, EWeight::Bold, 0.f, Edge - CX), CX, CY, 12.f * S, Giver.Name == Player.Name ? J.GoldLeaf : J.Ivory, EWeight::Bold, 0.f, 0.5f);
		}
		if (Shown < Givers.Num())
			Text.Draw(FString::Printf(TEXT("and %d more"), Givers.Num() - Shown), BX + (Shown % Columns) * (ColumnW + 20.f * S), Y + NameH * (Shown / Columns + 0.5f), 11.4f * S, J.Muted, EWeight::Regular, 0.f, 0.5f);
		Y += NameH * Fit + 10.f * S;

		Text.Draw(bDone ? TEXT("Unlocked for everyone") : TEXT("Finishing it unlocks, for everyone"), BX, Y + 6.f * S, 10.6f * S, J.Gold, EWeight::Regular, 0.f, 0.5f);
		Y += 20.f * S;
		for (const FString& Line : Unlocks) { Text.Draw(Line, BX, Y, 11.8f * S, J.Sage, EWeight::Bold); Y += 18.f * S; }
		for (const FString& Line : Say) { Text.Draw(Line, BX, Y + 4.f * S, 11.f * S, J.GoldLeaf); Y += 18.f * S; }
		if (!Say.Num()) Y += 18.f * S;
		DrawJobButtonRow(B, Text, Panel, BX, Y + 8.f * S, S);
	}
