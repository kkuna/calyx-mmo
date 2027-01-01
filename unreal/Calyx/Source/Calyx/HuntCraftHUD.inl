// The Workshop tab, the prompt at plants and scrap piles, and the hint at Nell's forge.
// Included inside namespace CalyxHuntHUD (HuntHUD.cpp) after HuntJobsHUD.inl. What B and F do lives in CalyxJobPanel.cpp.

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
				B.AddConvexPoly(Leaf, 4, WithAlpha(P.Teal, Alpha * 0.9f));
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
			DrawSalveVialGlyph(B, C, R, WithAlpha(P.Ivory, Alpha), WithAlpha(P.Teal, Alpha), WithAlpha(P.Amber, Alpha), true);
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

	// ------------------------------------------------------------------ the Workshop tab

	/** One short line under a recipe's name: what it can do for the player right now, or what it still needs. */
	static FString RecipeStatus(const FCalProgress& Player, const FCalRecipe& Recipe, const FCalRecipeState& Is, FLinearColor& OutInk)
	{
		const FPalette& P = Colors();
		OutInk = P.IvoryMuted;
		if (Is.IsDone()) return TEXT("Owned");
		OutInk = P.TealBright;
		if (Is.bCanMake) return TEXT("Ready to make");
		OutInk = P.AmberBright;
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

	static void DrawRecipeRows(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const FCalProgress& Player, float X, float Y, float W, float S)
	{
		const FPalette& P = Colors();
		const float RowH = 50.f * S;
		for (const int32 Id : Panel.Rows())
		{
			const FCalRecipe* Recipe = CalyxCraft::Find(Id);
			const FCalRecipeState* Is = Panel.StateOf(Id);
			if (!Recipe || !Is) continue;
			const bool bChosen = Id == Panel.RecipeId(), bOver = Panel.IsHovered(ECalJobAct::Select, Id);
			FLinearColor Ink;
			const FString Status = RecipeStatus(Player, *Recipe, *Is, Ink);
			B.AddChamferPanel(X, Y, W, RowH, 2.f * S, 6.f * S, 6.f * S, 2.f * S,
				bChosen ? P.AmberTint : bOver ? P.TealTint : P.ScrimVeil, bChosen ? P.ScrimSoft : P.ScrimVeil,
				bChosen ? WithAlpha(P.AmberBright, 0.7f) : P.Hairline, FMath::Max(1.f, S));
			DrawProductGlyph(B, Recipe->Product, FVector2D(X + 25.f * S, Y + RowH * 0.5f), 13.f * S, Is->IsDone() ? 0.55f : 1.f);
			if (Is->bCanMake) B.AddDiamond(FVector2D(X + W - 14.f * S, Y + RowH * 0.5f), 4.f * S, P.TealBright);
			B.Flush(Text.Canvas);
			const float TextW = W - 76.f * S;
			Text.Draw(FitTextToWidth(Text, CalyxGear::Info(Recipe->Product).Name, 11.6f * S, EWeight::Bold, 0.f, TextW), X + 50.f * S, Y + 17.f * S, 11.6f * S,
				Is->IsDone() ? P.IvorySoft : P.Ivory, EWeight::Bold, 0.f, 0.5f);
			Text.Draw(FitTextToWidth(Text, Status, 9.6f * S, EWeight::Regular, 0.f, TextW), X + 50.f * S, Y + 34.f * S, 9.6f * S, Ink, EWeight::Regular, 0.f, 0.5f);
			Panel.AddHit(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + RowH)), ECalJobAct::Select, Id);
			Y += RowH + 6.f * S;
		}
	}

	static void DrawCraftSkills(FTriBatch& B, const FTextDrawer& Text, const FCalProgress& Player, int32 Used, float X, float Y, float W, float S)
	{
		const FPalette& P = Colors();
		Text.Draw(TEXT("Your skills"), X, Y, 11.f * S, P.Amber, EWeight::Bold);
		Y += 26.f * S;
		for (int32 Skill = 0; Skill < CraftSkillCount; ++Skill, Y += 41.f * S)
		{
			const int32 XP = CraftSkillXP(Player, Skill), Level = CalyxGear::Level(XP);
			int32 Into = 0, Span = 0;
			const float Filled = ComputeCurveProgress01(XP, Level, CalyxGear::MaxLevel, &CalyxGear::LevelXP, Into, Span);
			const bool bUsed = Skill == Used;
			B.AddRect(X, Y + 21.f * S, W, 4.f * S, P.Well);
			B.AddRect(X, Y + 21.f * S, W * Filled, 4.f * S, bUsed ? P.AmberBright : P.Teal);
			B.Flush(Text.Canvas);
			const float NameW = float(Text.Draw(CraftSkillName(Skill), X, Y + 9.f * S, 10.8f * S, P.Ivory, EWeight::Bold, 0.f, 0.5f).X);
			Text.Draw(FString::Printf(TEXT("Level %d"), Level), X + NameW + 9.f * S, Y + 9.f * S, 9.8f * S, bUsed ? P.AmberBright : P.TealBright, EWeight::Regular, 0.f, 0.5f);
			Text.Draw(Span > 0 ? FString::Printf(TEXT("%d / %d XP"), Into, Span) : FString(TEXT("Mastered")), X + W, Y + 9.f * S, 9.4f * S, P.IvoryMuted, EWeight::Regular, 1.f, 0.5f);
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
		const FPalette& P = Colors();
		const FCalProgress& Player = Me.Profile->Progress();
		const FCalRecipe* Recipe = CalyxCraft::Find(Panel.RecipeId());
		const FCalRecipeState* Is = Panel.StateOf(Panel.RecipeId());
		const float ListW = 270.f * S;
		DrawRecipeRows(B, Text, Panel, Player, X, Y, ListW, S);
		// Same order as CraftSkillName.
		DrawCraftSkills(B, Text, Player, Recipe ? (CalyxCraft::IsBrew(*Recipe) ? 2 : 3) : INDEX_NONE, X, Y + 240.f * S, ListW, S);
		B.AddRect(X + ListW + 14.f * S, Y, 1.f, H, P.Hairline);
		B.Flush(Text.Canvas);
		if (!Recipe || !Is) return;

		const float BX = X + ListW + 32.f * S, BW = X + W - BX, Right = BX + BW;
		const FCalItemInfo& Info = CalyxGear::Info(Recipe->Product);
		const TCHAR* Skill = CraftSkillName(CalyxCraft::IsBrew(*Recipe) ? 2 : 3);
		const float MadeAge = float(Panel.MadeAge(PC, Recipe->Id));
		const bool bMade = MadeAge < 6.f;
		const bool bHere = !Me.Hunt->IsInFoundry();
		const FVector From = Me.GetActorLocation(), CamFwd = PC.GetControlRotation().Vector();

		// What it is.
		const float Box = 64.f * S, Glow = FMath::Clamp(1.f - MadeAge / 1.2f, 0.f, 1.f);
		if (Glow > 0.f)
		{
			const float Out = (4.f + 10.f * (1.f - Glow)) * S;
			B.AddChamferPanel(BX - Out, Y - Out, Box + Out * 2.f, Box + Out * 2.f, 8.f * S, 8.f * S, 8.f * S, 8.f * S,
				WithAlpha(P.Teal, 0.3f * Glow), WithAlpha(P.Teal, 0.3f * Glow), WithAlpha(P.TealBright, Glow), FMath::Max(1.f, 1.6f * S));
		}
		B.AddChamferPanel(BX, Y, Box, Box, 6.f * S, 6.f * S, 6.f * S, 6.f * S, P.Well, P.ScrimDark,
			WithAlpha(bMade ? P.TealBright : RarityPrimaryColor(Info.Rarity), 0.75f), FMath::Max(1.f, 1.3f * S));
		DrawProductGlyph(B, Recipe->Product, FVector2D(BX + Box * 0.5f, Y + Box * 0.5f), 21.f * S);
		B.Flush(Text.Canvas);
		const float TX = BX + Box + 16.f * S;
		Text.Draw(Info.Name, TX, Y + 11.f * S, 17.f * S, P.Ivory, EWeight::Bold, 0.f, 0.5f, 0.2f * S);
		if (Is->Owned > 0)
			Text.Draw(Is->bStacks ? FString::Printf(TEXT("You have %d of %d"), Is->Owned, CalyxGear::StackLimit(Recipe->Product)) : FString(TEXT("Owned")),
				Right, Y + 11.f * S, 10.4f * S, P.TealBright, EWeight::Bold, 1.f, 0.5f);
		Text.Draw(FitTextToWidth(Text, Recipe->Note, 11.8f * S, EWeight::Regular, 0.f, Right - TX), TX, Y + 34.f * S, 11.8f * S, P.IvorySoft, EWeight::Regular, 0.f, 0.5f);
		Text.Draw(FString::Printf(TEXT("+%d %s XP"), Recipe->SkillXP, Skill), TX, Y + 54.f * S, 9.8f * S, P.Amber, EWeight::Bold, 0.f, 0.5f);

		// What it takes, and where to get whatever is missing.
		float RowY = Y + 84.f * S;
		Text.Draw(TEXT("You need"), BX, RowY, 11.f * S, P.Amber, EWeight::Bold);
		RowY += 23.f * S;
		auto Row = [&](const FString& Name, const FString& Where, const FString& Count, bool bMet, const ESupply* Glyph, const FVector* Place)
		{
			const float RowH = 50.f * S, MidY = RowY + RowH * 0.5f;
			const FLinearColor Ink = bMet ? P.TealBright : P.AmberBright;
			B.AddChamferPanel(BX, RowY, BW, RowH, 4.f * S, 4.f * S, 4.f * S, 4.f * S, P.Well, P.ScrimVeil, bMet ? P.Hairline : WithAlpha(P.Amber, 0.6f), FMath::Max(1.f, S));
			B.AddRect(BX, RowY + 6.f * S, FMath::Max(1.5f, 2.4f * S), RowH - 12.f * S, Ink);
			const FVector2D GlyphC(BX + 29.f * S, MidY);
			if (Glyph) DrawSupplyGlyph(B, *Glyph, GlyphC, 13.f * S);
			else B.AddDiamondOutline(GlyphC, 10.f * S, FMath::Max(1.f, 1.5f * S), P.AmberBright);
			if (Place) B.AddBearingDart(FVector2D(Right - 100.f * S, MidY), HorizontalBearing2D(From, *Place, CamFwd), 6.f * S, P.AmberBright, P.Shadow);
			B.Flush(Text.Canvas);
			const float Edge = Right - (Place ? 164.f : 110.f) * S;
			Text.Draw(Name, BX + 54.f * S, RowY + 17.f * S, 12.f * S, P.Ivory, EWeight::Bold, 0.f, 0.5f);
			Text.Draw(FitTextToWidth(Text, Where, 9.8f * S, EWeight::Regular, 0.f, Edge - BX - 54.f * S), BX + 54.f * S, RowY + 34.f * S, 9.8f * S, P.IvoryMuted, EWeight::Regular, 0.f, 0.5f);
			if (Place) Text.Draw(JobMetres(From, *Place), Right - 112.f * S, MidY, 10.4f * S, P.Ivory, EWeight::Bold, 1.f, 0.5f);
			Text.Draw(Count, Right - 14.f * S, MidY, 14.f * S, Ink, EWeight::Bold, 1.f, 0.5f);
			RowY += RowH + 6.f * S;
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

		// What happened, or what to do next, right above the button.
		const bool bForge = Me.Profile->AtForge();
		const float ButtonH = 34.f * S, ButtonY = Y + H - ButtonH, SayY = ButtonY - 20.f * S;
		FString Say;
		FLinearColor SayInk = P.IvorySoft;
		if (bMade)
		{
			Say = FString::Printf(TEXT("Made %s, +%d %s XP.  "), Info.Name, Recipe->SkillXP, Skill) + AfterCraft(*Recipe, State.Keys);
			SayInk = P.TealBright;
		}
		else if (!Reply.IsEmpty()) { Say = Reply; SayInk = P.AmberBright; }
		else if (Is->IsDone()) Say = TEXT("You already have this. One is all you need.");
		else if (Is->bCanMake) Say = bForge ? TEXT("You have everything. Nell's forge is ready.") : TEXT("You have everything. Take it to Nell's forge.");
		else
		{
			bool bMissing = Level < Info.Level;
			for (const FSupplyNeed& Need : SupplyNeeds(Player, *Recipe)) bMissing |= !Need.IsMet();
			const bool bFull = Is->bStacks && Is->Owned >= CalyxGear::StackLimit(Recipe->Product);
			Say = bMissing && !bFull ? FString(TEXT("Get what is missing, then make it at Nell's forge.")) : Is->Why;
		}
		Text.Draw(FitTextToWidth(Text, Say, 10.8f * S, EWeight::Regular, 0.f, BW), BX, SayY, 10.8f * S, SayInk, EWeight::Regular, 0.f, 0.5f);

		if (!Panel.Buttons().Num()) return;
		const float ButtonW = 226.f * S, MidY = ButtonY + ButtonH * 0.5f;
		DrawJobButton(B, Text, Panel, 0, BX, ButtonY, ButtonW, ButtonH, S);
		float NoteX = BX + ButtonW + 14.f * S;
		if (Panel.Buttons()[0].bEnabled) DrawKeycap(B, Text, State.Keys.Get(ECalBind::Interact), NoteX, MidY, S, P.AmberBright, P.Ivory);
		else if (!bForge && !Is->IsDone())
		{
			FString Way = TEXT("Nell's forge is back in the Reach");
			if (bHere)
			{
				const FVector Forge = CalyxJobWorld::At(ECalJobSite::Mechanic, Me.GetWorld());
				B.AddBearingDart(FVector2D(NoteX + 6.f * S, MidY), HorizontalBearing2D(From, Forge, CamFwd), 6.f * S, P.AmberBright, P.Shadow);
				B.Flush(Text.Canvas);
				NoteX += 20.f * S;
				Way = TEXT("Nell's forge  \u00B7  ") + JobMetres(From, Forge);
			}
			Text.Draw(Way, NoteX, MidY, 10.8f * S, P.Ivory, EWeight::Bold, 0.f, 0.5f);
		}
	}
