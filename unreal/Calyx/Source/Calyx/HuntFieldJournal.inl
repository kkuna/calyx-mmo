// The field journal: the smoke the pages lie on, the jobs page, the frame around the map, and the offer beside a giver.
// Included inside namespace CalyxHuntHUD at the end of HuntJobsHUD.inl, after DrawJobMap. HuntCraftHUD.inl draws the Workshop page with the same pieces.
// What the keys and the mouse do lives in CalyxJobPanel.cpp. Everything clickable is reported from here with AddHit.

	struct FJournalInk
	{
		FLinearColor Ivory    = SRGB(246, 236, 216);
		FLinearColor Soft     = SRGB(224, 209, 184);
		FLinearColor Muted    = SRGB(182, 162, 136);
		FLinearColor Gold     = SRGB(232, 178, 82);
		FLinearColor GoldLeaf = SRGB(255, 219, 142);
		FLinearColor Sage     = SRGB(168, 196, 138);
		FLinearColor Ember    = SRGB(240, 142, 108);
		FLinearColor Line     = SRGB(226, 190, 140, 0.30f);
		FLinearColor Umber    = SRGB(21, 13, 10);
		FLinearColor Soot     = SRGB(9, 6, 5);
		FLinearColor Oxblood  = SRGB(126, 36, 22);
		FLinearColor Wash     = SRGB(154, 88, 28);
	};

	static const FJournalInk& JournalInks()
	{
		static const FJournalInk J;
		return J;
	}

	static constexpr float JobRowH = 48.f;
	static constexpr float JobButtonH = 36.f;

	// ------------------------------------------------------------------ smoke, leaf and line

	/** One soft, uneven puff. It is clear at its rim, so puffs can overlap without showing an edge. */
	static void AddJournalSmoke(FTriBatch& B, const FVector2D& C, float RadiusX, float RadiusY, float Seed, const FLinearColor& Ink)
	{
		constexpr int32 Segs = 24, Rings = 4;
		auto At = [&](int32 Seg, float Out)
		{
			const float Turn = float(Seg % Segs) * UE_TWO_PI / Segs;
			const float Reach = Out * (1.f + 0.12f * FMath::Sin(Turn * 3.f + Seed) + 0.07f * FMath::Sin(Turn * 5.f - Seed * 1.7f));
			return C + FVector2D(FMath::Cos(Turn) * RadiusX * Reach, FMath::Sin(Turn) * RadiusY * Reach);
		};
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			const float In = float(Ring) / Rings, Out = float(Ring + 1) / Rings;
			const FLinearColor InInk = WithAlpha(Ink, FMath::Square(1.f - In * In)), OutInk = WithAlpha(Ink, FMath::Square(1.f - Out * Out));
			for (int32 Seg = 0; Seg < Segs; ++Seg)
			{
				if (Ring > 0) B.AddQuad(At(Seg, In), At(Seg + 1, In), At(Seg + 1, Out), At(Seg, Out), InInk, InInk, OutInk, OutInk);
				else B.AddTri(C, At(Seg, Out), At(Seg + 1, Out), InInk, OutInk, OutInk);
			}
		}
	}

	/** The dark the jobs and the Workshop are read on: umber above, an oxblood glow below, and smoke between. */
	static void DrawJournalSmoke(FTriBatch& B, float ViewW, float ViewH)
	{
		const FJournalInk& J = JournalInks();
		const float Mid = ViewH * 0.52f;
		const FLinearColor High = WithAlpha(J.Umber, 0.93f), Low = SRGB(30, 15, 12, 0.89f), Ground = SRGB(48, 17, 13, 0.86f);
		B.AddRectGradV(0, 0, ViewW, Mid, High, Low);
		B.AddRectGradV(0, Mid, ViewW, ViewH - Mid, Low, Ground);
		AddJournalSmoke(B, FVector2D(ViewW * 0.60f, ViewH * 1.06f), ViewW * 0.62f, ViewH * 0.58f, 0.6f, WithAlpha(J.Oxblood, 0.42f));
		AddJournalSmoke(B, FVector2D(ViewW * 0.06f, ViewH * 0.94f), ViewW * 0.38f, ViewH * 0.44f, 2.1f, WithAlpha(J.Oxblood, 0.26f));
		AddJournalSmoke(B, FVector2D(ViewW * 0.94f, ViewH * 0.66f), ViewW * 0.30f, ViewH * 0.46f, 4.4f, SRGB(104, 48, 24, 0.20f));
		AddJournalSmoke(B, FVector2D(ViewW * 0.50f, ViewH * 0.17f), ViewW * 0.44f, ViewH * 0.24f, 3.2f, SRGB(110, 62, 30, 0.14f));
		AddJournalSmoke(B, FVector2D(ViewW * 0.19f, ViewH * 0.42f), ViewW * 0.30f, ViewH * 0.42f, 1.3f, WithAlpha(J.Soot, 0.46f));
		AddJournalSmoke(B, FVector2D(ViewW * 0.78f, ViewH * 0.30f), ViewW * 0.26f, ViewH * 0.30f, 5.3f, WithAlpha(J.Soot, 0.34f));
		// The edges fall away, so the page has no frame.
		const FLinearColor Edge = WithAlpha(J.Soot, 0.62f), Clear = WithAlpha(J.Soot, 0.f);
		B.AddRectGradH(0, 0, ViewW * 0.10f, ViewH, Edge, Clear);
		B.AddRectGradH(ViewW * 0.90f, 0, ViewW * 0.10f, ViewH, Clear, Edge);
		B.AddRectGradV(0, 0, ViewW, ViewH * 0.13f, Edge, Clear);
		B.AddRectGradV(0, ViewH * 0.90f, ViewW, ViewH * 0.10f, Clear, WithAlpha(Edge, 0.8f));
	}

	/** A folded gold leaf: one bright half and one in shade. */
	static void AddJournalLeaf(FTriBatch& B, const FVector2D& C, const FVector2D& Dir, float R, const FLinearColor& Ink)
	{
		const FVector2D Side(-Dir.Y, Dir.X), Tip = C + Dir * R, Tail = C - Dir * R, Wide = C - Dir * (R * 0.18f);
		const FLinearColor Shade(Ink.R * 0.52f, Ink.G * 0.46f, Ink.B * 0.38f, Ink.A);
		B.AddTri(Tail, Wide - Side * (R * 0.46f), Tip, Ink);
		B.AddTri(Tail, Tip, Wide + Side * (R * 0.46f), Shade);
	}

	/** The receiver's needle: a leaf pointing down, with a falling signal either side. */
	static void AddJournalTick(FTriBatch& B, const FVector2D& C, float R, const FLinearColor& Ink)
	{
		const float Thick = FMath::Max(1.f, R * 0.20f);
		AddJournalLeaf(B, C, FVector2D(0, 1), R, Ink);
		for (const double Hand : { -1.0, 1.0 })
		{
			B.AddStroke(C + FVector2D(Hand * 0.95, -0.62) * R, C + FVector2D(Hand * 0.95, 0.12) * R, Thick, WithAlpha(Ink, 0.8f));
			B.AddStroke(C + FVector2D(Hand * 1.60, -0.62) * R, C + FVector2D(Hand * 1.60, -0.22) * R, Thick, WithAlpha(Ink, 0.5f));
		}
	}

	static void AddJournalCheck(FTriBatch& B, const FVector2D& C, float R, const FLinearColor& Ink)
	{
		const float Thick = FMath::Max(1.4f, R * 0.34f);
		B.AddStroke(C + FVector2D(-0.90, 0.05) * R, C + FVector2D(-0.18, 0.76) * R, Thick, Ink);
		B.AddStroke(C + FVector2D(-0.30, 0.76) * R, C + FVector2D(0.96, -0.74) * R, Thick, Ink);
	}

	/** A thin line that runs out to the right. */
	static void AddJournalRule(FTriBatch& B, float X, float Y, float W, float Thick, const FLinearColor& Ink)
	{
		B.AddRectGradH(X, Y, W, FMath::Max(1.f, Thick), Ink, WithAlpha(Ink, 0.f));
	}

	/** A thin line that runs out both ways. */
	static void AddJournalThread(FTriBatch& B, float X, float Y, float W, float Thick, const FLinearColor& Ink)
	{
		const FLinearColor Clear = WithAlpha(Ink, 0.f);
		B.AddRectGradH(X, Y, W * 0.5f, FMath::Max(1.f, Thick), Clear, Ink);
		B.AddRectGradH(X + W * 0.5f, Y, W * 0.5f, FMath::Max(1.f, Thick), Ink, Clear);
	}

	/** A small gold heading with its line. Takes 32 units of height. */
	static void DrawJournalHeading(FTriBatch& B, const FTextDrawer& Text, FStringView Label, float X, float Y, float W, float S)
	{
		const FJournalInk& J = JournalInks();
		Text.Draw(Label, X, Y + 10.f * S, 14.f * S, J.Gold, EWeight::Title, 0.f, 0.5f, 0.5f * S);
		AddJournalRule(B, X, Y + 24.f * S, W, S, WithAlpha(J.Gold, 0.55f));
	}

	/** What lies under one row of a list. The open row has a gold leaf and a warm wash, and no row has a box. */
	static void DrawJournalRow(FTriBatch& B, float X, float Y, float W, float H, float S, bool bChosen, bool bOver)
	{
		const FJournalInk& J = JournalInks();
		const FVector2D Mark(X + 10.f * S, Y + H * 0.5f);
		if (bChosen || bOver) B.AddRectGradH(X, Y, W, H, WithAlpha(J.Wash, bChosen ? 0.50f : 0.24f), WithAlpha(J.Wash, 0.f));
		if (bChosen)
		{
			AddJournalRule(B, X, Y + H - FMath::Max(1.f, 1.4f * S), W, 1.4f * S, J.Gold);
			AddJournalLeaf(B, Mark, FVector2D(1, 0), 10.f * S, J.GoldLeaf);
		}
		else if (bOver) AddJournalLeaf(B, Mark, FVector2D(1, 0), 6.5f * S, WithAlpha(J.Gold, 0.75f));
		else B.AddRect(float(Mark.X) - 0.75f * S, float(Mark.Y) - 4.f * S, FMath::Max(1.f, 1.5f * S), 8.f * S, WithAlpha(J.Gold, 0.38f));
	}

	/** The sign of whoever gives the job: Nell's receiver, or the Lodge's horns and spear. */
	static void DrawJobEmblem(FTriBatch& B, ECalJobSite Giver, const FVector2D& C, float R, bool bDone)
	{
		const FJournalInk& J = JournalInks();
		const FLinearColor Ink = bDone ? J.Sage : J.GoldLeaf, Rim = WithAlpha(bDone ? J.Sage : J.Gold, 0.85f);
		const float Thick = FMath::Max(1.4f, R * 0.07f);
		AddJournalSmoke(B, C, R * 1.5f, R * 1.5f, 0.9f, WithAlpha(J.Wash, bDone ? 0.16f : 0.40f));
		AddDisc(B, C, R, 36, SRGB(52, 28, 18, 0.95f), SRGB(20, 12, 9, 0.95f));
		for (int32 I = 0; I < 4; ++I) B.AddArc(C, R, I * 90.f + 8.f, I * 90.f + 82.f, 12, FMath::Max(1.f, R * 0.045f), Rim);
		for (const FVector2D& Out : { FVector2D(1, 0), FVector2D(0, 1), FVector2D(-1, 0), FVector2D(0, -1) }) AddJournalLeaf(B, C + Out * R, Out, R * 0.13f, Rim);
		if (Giver == ECalJobSite::Lodge)
		{
			B.AddArc(C + FVector2D(0, 0.02 * R), R * 0.52f, 104.f, 226.f, 16, Thick * 1.5f, J.Soft);
			B.AddArc(C + FVector2D(0, 0.02 * R), R * 0.52f, -46.f, 76.f, 16, Thick * 1.5f, J.Soft);
			B.AddStroke(C + FVector2D(0, 0.30 * R), C + FVector2D(0, 0.70 * R), Thick, Ink);
			AddJournalLeaf(B, C + FVector2D(0, -0.14 * R), FVector2D(0, -1), R * 0.50f, Ink);
		}
		else
		{
			const FVector2D Head = C + FVector2D(0, -0.16 * R);
			B.AddStroke(Head, C + FVector2D(0, 0.56 * R), Thick, J.Soft);
			B.AddStroke(C + FVector2D(-0.28, 0.56) * R, C + FVector2D(0.28, 0.56) * R, Thick, J.Soft);
			for (const float Out : { 0.32f, 0.56f })
			{
				B.AddArc(Head, R * Out, -44.f, 44.f, 10, Thick, WithAlpha(Ink, Out < 0.5f ? 1.f : 0.65f));
				B.AddArc(Head, R * Out, 136.f, 224.f, 10, Thick, WithAlpha(Ink, Out < 0.5f ? 1.f : 0.65f));
			}
			B.AddDiamond(Head, R * 0.15f, Ink);
		}
	}

	// ------------------------------------------------------------------ buttons

	static void DrawJobButton(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, int32 Index, float X, float Y, float W, float H, float S, const TCHAR* Note = nullptr)
	{
		const FJournalInk& J = JournalInks();
		const FCalJobButton& Button = Panel.Buttons()[Index];
		const bool bFocus = Panel.FocusedButton() == Index, bHot = Button.bEnabled && bFocus;
		const bool bDanger = Button.Act == ECalJobAct::Abandon || Button.Act == ECalJobAct::AskAbandon;
		const FLinearColor Edge = bDanger ? J.Ember : J.Gold;
		const float Alpha = Button.bEnabled ? 1.f : 0.5f, Rule = FMath::Max(1.f, (bHot ? 2.f : 1.f) * S);
		const FLinearColor Fill = bHot ? (bDanger ? SRGB(128, 42, 26, 0.72f) : WithAlpha(J.Wash, 0.74f)) : SRGB(66, 38, 26, Button.bEnabled ? 0.58f : 0.26f);
		const FLinearColor Under = bHot ? Edge : WithAlpha(Edge, (bFocus ? 0.8f : 0.5f) * Alpha);
		if (Note)
		{
			// Somewhere to go: read from the left, like the rows of a list.
			B.AddRectGradH(X, Y, W, H, Fill, WithAlpha(Fill, 0.12f));
			AddJournalRule(B, X, Y + H - Rule, W, Rule, Under);
			if (bHot) AddJournalLeaf(B, FVector2D(X + 11.f * S, Y + H * 0.34f), FVector2D(1, 0), 7.5f * S, J.GoldLeaf);
			else B.AddRect(X + 10.f * S, Y + H * 0.34f - 4.f * S, FMath::Max(1.f, 1.5f * S), 8.f * S, WithAlpha(J.Gold, 0.45f * Alpha));
			B.Flush(Text.Canvas);
			Text.Draw(Button.Label, X + 24.f * S, Y + H * 0.34f, 12.4f * S, WithAlpha(bHot ? J.GoldLeaf : J.Ivory, Alpha), EWeight::Bold, 0.f, 0.5f);
			Text.Draw(Note, X + 24.f * S, Y + H * 0.71f, 9.8f * S, WithAlpha(Button.bEnabled ? J.Gold : J.Soft, FMath::Max(Alpha, 0.8f)), EWeight::Regular, 0.f, 0.5f);
		}
		else
		{
			const FLinearColor Thin = WithAlpha(Fill, 0.30f);
			B.AddRectGradH(X, Y, W * 0.5f, H, Thin, Fill);
			B.AddRectGradH(X + W * 0.5f, Y, W * 0.5f, H, Fill, Thin);
			AddJournalThread(B, X, Y + H - Rule, W, Rule, Under);
			if (bHot) AddJournalTick(B, FVector2D(X + W * 0.5f, Y + H + 2.f * S), 5.5f * S, bDanger ? J.Ember : J.GoldLeaf);
			B.Flush(Text.Canvas);
			Text.Draw(Button.Label, X + W * 0.5f, Y + H * 0.47f, 12.f * S, WithAlpha(bDanger ? J.Ember : bHot ? J.GoldLeaf : J.Ivory, Alpha), EWeight::Bold, 0.5f, 0.5f);
		}
		Panel.AddHit(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), Button.Act, Button.Id);
	}

	static void DrawJobButtonRow(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, float X, float Y, float S)
	{
		for (int32 I = 0; I < Panel.Buttons().Num(); ++I)
		{
			const float W = FMath::Max(108.f * S, float(Text.Measure(Panel.Buttons()[I].Label, 12.f * S, EWeight::Bold).X) + 38.f * S);
			DrawJobButton(B, Text, Panel, I, X, Y, W, JobButtonH * S, S);
			X += W + 12.f * S;
		}
	}

	// ------------------------------------------------------------------ one job

	/**
	 * One job in full. Talking to a person puts their words first, and everything else starts with the title.
	 * Returns its lower edge. Without bDraw it only measures, so the page can fit itself around the job.
	 */
	static float DrawJobDetails(FTriBatch& B, const FTextDrawer& Text, const ACalyxCharacter& Me, const FCalJobDef& Job,
		bool bGiver, bool bTitle, bool bAsking, float X, float Y, float W, float S, bool bDraw)
	{
		const FJournalInk& J = JournalInks();
		const FCalProgress& Player = Me.Profile->Progress();
		const ECalJobShelf Shelf = CalyxJobUI::Shelf(Player, Job);
		const FCalJobRun* Run = CalyxJobs::Run(Player.Journal, Job.Id);
		const bool bSpoken = bGiver && Job.Giver == ECalJobSite::Mechanic;

		auto Heading = [&]()
		{
			// On the jobs page the giver's sign stands beside the title.
			const float From = Y, TX = bGiver ? X : X + 80.f * S;
			if (bTitle)
			{
				const float Pt = (bGiver ? 21.f : 28.f) * S;
				for (const FString& Line : WrapJobText(Text, Job.Title, Pt, EWeight::Title, X + W - TX))
				{
					if (bDraw) Text.Draw(Line, TX, Y, Pt, J.Ivory, EWeight::Title);
					Y += float(Text.Measure(Line, Pt, EWeight::Title).Y) * 0.96f;
				}
			}
			// The offer already has the giver in its header, so only the journal names them here.
			TArray<FString, TInlineAllocator<4>> Facts;
			if (!bGiver) Facts.Add(JobGiverName(Job.Giver));
			else if (bTitle && Shelf == ECalJobShelf::Active) Facts.Add(TEXT("In progress"));
			if (Job.bRepeatable) Facts.Add(TEXT("Repeatable"));
			if (Run && Run->Completions > 0) Facts.Add(FString::Printf(TEXT("Done %d\u00D7"), Run->Completions));
			if (Facts.Num())
			{
				if (bDraw) Text.Draw(FString::Join(Facts, TEXT("  \u00B7  ")), TX, Y + 1.f * S, 10.8f * S, J.Gold, EWeight::Bold, 0.f, 0.f, 0.2f * S);
				Y += 25.f * S;
			}
			else Y += 6.f * S;
			if (bGiver) return;
			if (bDraw) DrawJobEmblem(B, Job.Giver, FVector2D(X + 31.f * S, From + 33.f * S), 29.f * S, Shelf == ECalJobShelf::Done);
			Y = FMath::Max(Y, From + 68.f * S) + 12.f * S;
		};
		auto Words = [&]()
		{
			const float Inset = bSpoken ? 16.f * S : 0.f, From = Y, Pt = (bGiver ? 12.2f : 12.8f) * S;
			for (const FString& Line : WrapJobText(Text, Shelf == ECalJobShelf::Ready ? Job.ReturnLine : Job.Offer, Pt, EWeight::Regular, FMath::Min(W, 690.f * S) - Inset))
			{
				if (bDraw) Text.Draw(Line, X + Inset, Y, Pt, bSpoken ? J.Ivory : J.Soft);
				Y += 21.f * S;
			}
			if (bDraw && bSpoken)
			{
				const float Half = (Y - From) * 0.5f, Thick = FMath::Max(1.f, 2.f * S);
				B.AddRectGradV(X + 2.f * S, From, Thick, Half, J.Gold, WithAlpha(J.Gold, 0.7f));
				B.AddRectGradV(X + 2.f * S, From + Half, Thick, Half, WithAlpha(J.Gold, 0.7f), WithAlpha(J.Gold, 0.f));
			}
		};
		if (bSpoken)
		{
			Words();
			Y += 16.f * S;
			Heading();
		}
		else
		{
			Heading();
			Words();
			Y += (bGiver ? 12.f : 20.f) * S;
		}

		const FString Reward = Shelf != ECalJobShelf::Done ? JobReward(Job, Player) : FString();
		const bool bColumns = !bGiver && !Reward.IsEmpty() && W >= 500.f * S;
		const float SideW = 160.f * S, GoalW = bColumns ? W - SideW - 36.f * S : W, GoalTop = Y;
		if (!bGiver)
		{
			if (bDraw) DrawJournalHeading(B, Text, TEXT("Objectives"), X, Y, GoalW, S);
			Y += 36.f * S;
		}
		for (int32 I = 0; I < Job.Goals.Num(); ++I)
		{
			const FCalJobGoal& Goal = Job.Goals[I];
			const int32 Have = Shelf == ECalJobShelf::Done ? Goal.Need : Shelf == ECalJobShelf::Offered ? 0 : CalyxJobUI::Count(Player.Journal, Job, I);
			const bool bDone = Have >= Goal.Need;
			if (bDraw)
			{
				const FVector2D Bullet(X + 8.f * S, Y + 10.f * S);
				if (bDone) AddJournalCheck(B, Bullet, 6.f * S, J.Sage);
				else B.AddDiamondOutline(Bullet, 5.f * S, FMath::Max(1.f, 1.5f * S), J.GoldLeaf);
			}
			const FString Say = Goal.Need > 1 ? FString::Printf(TEXT("%s  %d/%d"), *Goal.Label, Have, Goal.Need) : Goal.Label;
			for (const FString& Line : WrapJobText(Text, Say, 12.2f * S, EWeight::Regular, GoalW - 26.f * S))
			{
				if (bDraw) Text.Draw(Line, X + 26.f * S, Y + 10.f * S, 12.2f * S, bDone ? J.Muted : J.Ivory, EWeight::Regular, 0.f, 0.5f);
				Y += 20.f * S;
			}
			// What was learned there. Only once it has been found, so the page never gives a clue away.
			if (!bGiver && bDone && !Goal.Found.IsEmpty())
			{
				Y += 2.f * S;
				const float From = Y;
				for (const FString& Line : WrapJobText(Text, Goal.Found, 11.4f * S, EWeight::Regular, GoalW - 40.f * S))
				{
					if (bDraw) Text.Draw(Line, X + 38.f * S, Y + 9.f * S, 11.4f * S, J.Soft, EWeight::Regular, 0.f, 0.5f);
					Y += 19.f * S;
				}
				if (bDraw) B.AddRect(X + 27.f * S, From + 2.f * S, FMath::Max(1.f, 1.5f * S), Y - From - 4.f * S, WithAlpha(J.Sage, 0.7f));
				Y += 3.f * S;
			}
			Y += 6.f * S;
		}
		if (bColumns)
		{
			const float RX = X + W - SideW;
			float RY = GoalTop + 36.f * S;
			if (bDraw) DrawJournalHeading(B, Text, TEXT("Reward"), RX, GoalTop, SideW, S);
			auto Gain = [&](const FString& Say, bool bShard)
			{
				if (bDraw)
				{
					const FVector2D C(RX + 8.f * S, RY + 10.f * S);
					if (bShard)
					{
						const FVector2D Shard[4] = { C + FVector2D(0, -8) * S, C + FVector2D(4.5, -1) * S, C + FVector2D(0, 8) * S, C + FVector2D(-4.5, -1) * S };
						B.AddConvexPoly(Shard, 4, WithAlpha(J.Soft, 0.30f));
						B.AddPolyline(Shard, 4, true, FMath::Max(1.f, 1.3f * S), J.Soft);
					}
					else AddJournalLeaf(B, C, FVector2D(0, -1), 8.f * S, J.GoldLeaf);
					Text.Draw(Say, RX + 26.f * S, RY + 10.f * S, 13.f * S, J.GoldLeaf, EWeight::Bold, 0.f, 0.5f);
				}
				RY += 25.f * S;
			};
			if (const int32 XP = JobExperience(Job, Player); XP > 0) Gain(FString::Printf(TEXT("%d XP"), XP), false);
			if (Job.RewardShards > 0) Gain(FString::Printf(TEXT("%d shards"), Job.RewardShards), true);
			Y = FMath::Max(Y, RY);
		}
		else if (!Reward.IsEmpty())
		{
			Y += 6.f * S;
			if (bDraw)
			{
				const float LabelW = float(Text.Draw(TEXT("Reward"), X, Y + 9.f * S, 14.f * S, J.Gold, EWeight::Title, 0.f, 0.5f, 0.3f * S).X);
				Text.Draw(Reward, X + LabelW + 12.f * S, Y + 9.f * S, 12.6f * S, J.GoldLeaf, EWeight::Bold, 0.f, 0.5f);
			}
			Y += 24.f * S;
		}
		if (bAsking)
		{
			Y += 6.f * S;
			if (bDraw) Text.Draw(TEXT("Abandon this job? You will lose its progress."), X, Y, 12.f * S, J.Ember, EWeight::Bold);
			Y += 22.f * S;
		}
		return Y;
	}

	static void DrawJobRows(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxCharacter& Me, float X, float Y, float W, float H, float S)
	{
		const FJournalInk& J = JournalInks();
		const FCalProgress& Player = Me.Profile->Progress();
		const TArray<int32>& Rows = Panel.Rows();
		const float RowH = JobRowH * S, Body = RowH - 4.f * S;
		const int32 Fit = FMath::Max(1, FMath::FloorToInt(H / RowH + 0.01f));
		const int32 First = FMath::Clamp(Rows.IndexOfByKey(Panel.ChosenId()) - Fit / 2, 0, FMath::Max(0, Rows.Num() - Fit));
		const int32 End = FMath::Min(Rows.Num(), First + Fit);
		// A small leaf where the list goes on.
		if (First > 0) AddJournalLeaf(B, FVector2D(X + W - 6.f * S, Y + 5.f * S), FVector2D(0, -1), 5.f * S, J.Gold);
		if (End < Rows.Num()) AddJournalLeaf(B, FVector2D(X + W - 6.f * S, Y + RowH * (End - First) - 9.f * S), FVector2D(0, 1), 5.f * S, J.Gold);
		for (int32 I = First; I < End; ++I, Y += RowH)
		{
			const FCalJobDef* Job = CalyxJobs::Find(Rows[I]);
			if (!Job) continue;
			const ECalJobShelf Shelf = CalyxJobUI::Shelf(Player, *Job);
			const bool bChosen = Job->Id == Panel.ChosenId(), bOver = Panel.IsHovered(ECalJobAct::Select, Job->Id);
			const bool bPinned = Player.Journal.Pinned == Job->Id;
			const TCHAR* Word = Shelf == ECalJobShelf::Ready ? TEXT("Ready to hand in") : Shelf == ECalJobShelf::Active ? TEXT("In progress")
				: Shelf == ECalJobShelf::Offered ? TEXT("Available") : TEXT("Done");
			const FLinearColor Ink = Shelf == ECalJobShelf::Ready || Shelf == ECalJobShelf::Done ? J.Sage : Shelf == ECalJobShelf::Active ? J.Gold : J.Muted;
			DrawJournalRow(B, X, Y, W, Body, S, bChosen, bOver);
			const FVector2D Mark(X + W - 22.f * S, Y + Body * 0.5f);
			if (bPinned) AddJournalTick(B, Mark, 5.5f * S, J.GoldLeaf);
			else if (Shelf == ECalJobShelf::Ready || Shelf == ECalJobShelf::Done) AddJournalCheck(B, Mark, 5.5f * S, WithAlpha(J.Sage, Shelf == ECalJobShelf::Done ? 0.7f : 1.f));
			B.Flush(Text.Canvas);
			Text.Draw(FitTextToWidth(Text, Job->Title, 15.f * S, EWeight::Title, 0.f, W - 66.f * S), X + 27.f * S, Y + Body * 0.34f, 15.f * S,
				bChosen ? J.GoldLeaf : Shelf == ECalJobShelf::Done ? J.Muted : J.Ivory, EWeight::Title, 0.f, 0.5f);
			Text.Draw(bPinned ? FString(Word) + TEXT("  \u00B7  Tracked") : FString(Word), X + 27.f * S, Y + Body * 0.74f, 10.f * S, Ink, EWeight::Regular, 0.f, 0.5f);
			Panel.AddHit(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + Body)), ECalJobAct::Select, Job->Id);
		}
	}

	// ------------------------------------------------------------------ the frame

	static void DrawWorkshop(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxController& PC, const ACalyxCharacter& Me,
		const FHudState& State, const FString& Reply, float X, float Y, float W, float H, float S);

	static void DrawTownBoard(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxCharacter& Me, const FString& Reply,
		float ViewW, float ViewH, float Scale);

	/** Esc and its word, with their right edge at Right. */
	static void DrawJournalClose(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, float Right, float CenterY, float S)
	{
		const FJournalInk& J = JournalInks();
		const bool bOver = Panel.IsHovered(ECalJobAct::Close, 0);
		const float X = Right - float(Text.Measure(TEXT("Close"), 11.f * S).X) - MeasureKeycapWidth(Text, TEXT("Esc"), S) - 8.f * S;
		DrawKeycap(B, Text, TEXT("Esc"), X, CenterY, S, bOver ? J.GoldLeaf : WithAlpha(J.Soft, 0.5f), J.Ivory);
		Text.Draw(TEXT("Close"), Right, CenterY, 11.f * S, bOver ? J.GoldLeaf : J.Soft, EWeight::Regular, 1.f, 0.5f);
		Panel.AddHit(FBox2D(FVector2D(X, CenterY - 17.f * S), FVector2D(Right, CenterY + 17.f * S)), ECalJobAct::Close, 0);
	}

	/** The three pages with their keys, in the same place on all of them. */
	static void DrawJournalTabs(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const FHudKeyLabels& Keys, float ViewW, float Y, float S)
	{
		struct FTab { const TCHAR* Label; ECalBind Bind; ECalJobAct Act; ECalJobView View; };
		static const FTab Tabs[] = {
			{ TEXT("Jobs"), ECalBind::Journal, ECalJobAct::Journal, ECalJobView::Journal },
			{ TEXT("Map"), ECalBind::Map, ECalJobAct::Map, ECalJobView::Map },
			{ TEXT("Workshop"), ECalBind::Workshop, ECalJobAct::Workshop, ECalJobView::Workshop } };
		const FJournalInk& J = JournalInks();
		const float Pt = 16.f * S, KeyGap = 8.f * S, Gap = 42.f * S, Track = 0.6f * S, HeadY = Y + 25.f * S, LineY = Y + 46.f * S;
		float Wide = Gap * (UE_ARRAY_COUNT(Tabs) - 1);
		for (const FTab& Tab : Tabs) Wide += MeasureKeycapWidth(Text, Keys.Get(Tab.Bind), S) + KeyGap + float(Text.Measure(Tab.Label, Pt, EWeight::Title, Track).X);
		float X = (ViewW - Wide) * 0.5f;
		const float Thread = FMath::Min(ViewW * 0.94f, Wide + 620.f * S);
		AddJournalThread(B, (ViewW - Thread) * 0.5f, LineY, Thread, S, WithAlpha(J.Gold, 0.55f));
		for (const FTab& Tab : Tabs)
		{
			const bool bOn = Panel.Current() == Tab.View, bOver = !bOn && Panel.IsHovered(Tab.Act, 0);
			const float From = X;
			X += DrawKeycap(B, Text, Keys.Get(Tab.Bind), X, HeadY, S, bOn || bOver ? J.Gold : WithAlpha(J.Soft, 0.4f), bOn ? J.Ivory : J.Soft) + KeyGap;
			X += float(Text.Draw(Tab.Label, X, HeadY, Pt, bOn ? J.GoldLeaf : bOver ? J.Ivory : J.Muted, EWeight::Title, 0.f, 0.5f, Track).X);
			if (bOn)
			{
				AddJournalThread(B, From, LineY - 0.5f * S, X - From, 2.f * S, J.GoldLeaf);
				AddJournalTick(B, FVector2D((From + X) * 0.5f, LineY + 3.f * S), 6.f * S, J.GoldLeaf);
			}
			else Panel.AddHit(FBox2D(FVector2D(From - 8.f * S, Y + 8.f * S), FVector2D(X + 8.f * S, Y + 44.f * S)), Tab.Act, 0);
			X += Gap;
		}
		B.Flush(Text.Canvas);
	}

	/** What the keys do on this page, along its lower edge. Lists only the keys that do something now. */
	static void DrawJournalKeys(FTriBatch& B, const FTextDrawer& Text, const FCalyxJobPanel& Panel, float X, float CenterY, float S)
	{
		const FJournalInk& J = JournalInks();
		const FLinearColor Rim = WithAlpha(J.Soft, 0.4f);
		auto Arrows = [&](const FVector2D& Way)
		{
			for (const double Hand : { -1.0, 1.0 })
			{
				const float KeyW = DrawKeycap(B, Text, FStringView(), X, CenterY, S, Rim, J.Soft);
				B.AddBearingDart(FVector2D(X + KeyW * 0.5f, CenterY), Way * Hand, 4.2f * S, J.Soft, FLinearColor::Transparent);
				X += KeyW + 3.f * S;
			}
			X += 4.f * S;
		};
		auto Say = [&](const TCHAR* Word) { X += float(Text.Draw(Word, X, CenterY, 10.4f * S, J.Muted, EWeight::Regular, 0.f, 0.5f).X) + 24.f * S; };
		auto Key = [&](const TCHAR* Name) { X += DrawKeycap(B, Text, Name, X, CenterY, S, Rim, J.Soft) + 7.f * S; };
		if (Panel.Rows().Num() > 1) { Arrows(FVector2D(0, 1)); Say(Panel.Current() == ECalJobView::Workshop ? TEXT("Choose recipe") : TEXT("Choose job")); }
		if (Panel.Buttons().Num() > 1) { Arrows(FVector2D(1, 0)); Say(TEXT("Choose action")); }
		Key(TEXT("Tab"));
		Say(TEXT("Next page"));
		if (Panel.Buttons().IsValidIndex(Panel.FocusedButton()) && Panel.Buttons()[Panel.FocusedButton()].bEnabled) { Key(TEXT("Enter")); Say(TEXT("Confirm")); }
		B.Flush(Text.Canvas);
	}

	// ------------------------------------------------------------------ the pages

	/** An offer, straight on the world: only the right edge darkens, clear of the player and whoever they are talking to. */
	static void DrawJobOffer(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxCharacter& Me, const FCalJobDef* Job, const FString& Reply,
		float ViewW, float ViewH, float Scale)
	{
		const FJournalInk& J = JournalInks();
		constexpr float HeadH = 82.f, FootH = 72.f, Side = 22.f;
		const bool bRows = Panel.Rows().Num() > 1;
		TArray<FString, TInlineAllocator<8>> ReplyLines;
		float W = 0.f, H = 0.f, RowsH = 0.f;
		Scale = FMath::Min(Scale, ViewW * 0.42f / 424.f);
		const float Room = ViewH - 32.f;
		for (int32 Pass = 0; Pass < 4; ++Pass)
		{
			W = 424.f * Scale;
			RowsH = bRows ? (JobRowH * FMath::Min(3, Panel.Rows().Num()) + 12.f) * Scale : 0.f;
			const float Inner = W - Side * 2.f * Scale;
			ReplyLines = WrapJobText(Text, Reply, 11.f * Scale, EWeight::Regular, Inner);
			const float JobH = Job ? DrawJobDetails(B, Text, Me, *Job, true, !bRows, false, 0.f, 0.f, Inner, Scale, false) : 24.f * Scale;
			H = (HeadH + 18.f * FMath::Max(1, ReplyLines.Num()) + FootH) * Scale + RowsH + JobH;
			if (H <= Room || Pass == 3) break;
			Scale *= 0.99f * Room / H; // an unusually long job
		}
		// On a very wide screen it stays near the middle, where the conversation is.
		const float X = (ViewW + FMath::Min(ViewW, ViewH * 16.f / 9.f)) * 0.5f - W - 14.f * Scale;
		const float Y = FMath::Max(16.f, FMath::Min(ViewH * 0.17f, ViewH - 16.f - H));
		const float BodyX = X + Side * Scale, BodyW = W - Side * 2.f * Scale;

		const float FadeX = X - 190.f * Scale, FadeW = BodyX - FadeX;
		constexpr int32 Steps = 6;
		auto Shade = [&](int32 Step) { return WithAlpha(J.Umber, 0.78f * FMath::SmoothStep(0.f, 1.f, float(Step) / Steps)); };
		for (int32 I = 0; I < Steps; ++I) B.AddRectGradH(FadeX + FadeW * I / Steps, 0, FadeW / Steps, ViewH, Shade(I), Shade(I + 1));
		B.AddRectGradH(BodyX, 0, ViewW - BodyX, ViewH, Shade(Steps), WithAlpha(J.Umber, 0.86f));
		AddJournalSmoke(B, FVector2D(X + W * 0.62f, Y + H * 0.52f), W * 0.72f, H * 0.66f, 2.7f, WithAlpha(J.Soot, 0.34f));
		AddJournalSmoke(B, FVector2D(X + W * 0.85f, ViewH * 1.02f), W * 0.9f, ViewH * 0.34f, 1.1f, WithAlpha(J.Oxblood, 0.32f));
		B.Flush(Text.Canvas);

		const bool bNell = Panel.Giver() == ECalJobSite::Mechanic;
		Text.Draw(CalyxJobUI::SiteName(Panel.Giver()), BodyX, Y + 22.f * Scale, 26.f * Scale, J.GoldLeaf, EWeight::Title, 0.f, 0.5f);
		Text.Draw(bNell ? TEXT("Forge mechanic") : CalyxJobUI::SiteName(ECalJobSite::Camp), BodyX, Y + 48.f * Scale, 11.f * Scale, J.Soft, EWeight::Regular, 0.f, 0.5f);
		AddJournalRule(B, BodyX, Y + 64.f * Scale, BodyW, Scale, J.Gold);
		DrawJournalClose(B, Text, Panel, BodyX + BodyW, Y + 22.f * Scale, Scale);

		const float Top = Y + HeadH * Scale, Foot = Y + H - (FootH - 20.f) * Scale;
		if (RowsH > 0.f) DrawJobRows(B, Text, Panel, Me, BodyX, Top, BodyW, RowsH, Scale);
		if (Job) DrawJobDetails(B, Text, Me, *Job, true, !bRows, false, BodyX, Top + RowsH, BodyW, Scale, true);
		else Text.Draw(TEXT("No work right now."), BodyX, Top, 12.6f * Scale, J.Soft);
		for (int32 I = 0; I < ReplyLines.Num(); ++I)
			Text.Draw(ReplyLines[I], BodyX, Foot - (6.f + 18.f * (ReplyLines.Num() - I)) * Scale, 11.f * Scale, J.GoldLeaf);
		DrawJobButtonRow(B, Text, Panel, BodyX, Foot, Scale);
	}

	/** In the free corner under the land: how to set a pin of your own, or how far it is and how to clear it. */
	static void DrawWaypointHint(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxCharacter& Me, float Right, float Y, float S)
	{
		const FJournalInk& J = JournalInks();
		const FLinearColor Teal = Colors().TealBright;
		const float Pt = 10.6f * S, High = Y + 9.f * S, Low = Y + 28.f * S;
		if (!Panel.Waypoint().IsSet())
		{
			const TCHAR* const Lines[] = { TEXT("Right-click the map"), TEXT("to place your own pin") };
			const float X = Right - FMath::Max(float(Text.Measure(Lines[0], Pt).X), float(Text.Measure(Lines[1], Pt).X));
			// A mouse with its right button lit
			const FVector2D C(X - 18.f * S, Y + 18.5f * S);
			const float R = 6.5f * S, Thick = FMath::Max(1.f, 1.2f * S);
			const FVector2D Up(0.0, 4.0 * S), Out(R, 0.0);
			const FVector2D Lit[] = { C - Up, C - Up + Out, C - Up + FVector2D(0.866, -0.5) * R, C - Up + FVector2D(0.5, -0.866) * R, C - Up - FVector2D(0.0, R) };
			B.AddConvexPoly(Lit, UE_ARRAY_COUNT(Lit), Teal);
			B.AddArc(C - Up, R, 180.f, 360.f, 12, Thick, J.Soft);
			B.AddArc(C + Up, R, 0.f, 180.f, 12, Thick, J.Soft);
			B.AddStroke(C - Up - Out, C + Up - Out, Thick, J.Soft);
			B.AddStroke(C - Up + Out, C + Up + Out, Thick, J.Soft);
			B.AddStroke(C - Up - Out, C - Up + Out, Thick, J.Soft);
			B.Flush(Text.Canvas);
			Text.Draw(Lines[0], X, High, Pt, J.Ivory, EWeight::Regular, 0.f, 0.5f);
			Text.Draw(Lines[1], X, Low, Pt, J.Soft, EWeight::Regular, 0.f, 0.5f);
			return;
		}
		FString Say = TEXT("Your pin");
		if (!Me.Hunt->IsInFoundry()) Say += TEXT("  \u00B7  ") + JobMetres(Me.GetActorLocation(), FVector(Panel.Waypoint().GetValue(), 0.0));
		const bool bOver = Panel.IsHovered(ECalJobAct::ClearWaypoint, 0);
		const float KeyW = MeasureKeycapWidth(Text, TEXT("Del"), S) + 7.f * S;
		const float X = Right - FMath::Max(float(Text.Measure(Say, Pt, EWeight::Bold).X), KeyW + float(Text.Measure(TEXT("Clear pin"), Pt).X));
		AddWaypointPin(B, FVector2D(X - 17.f * S, Y + 31.f * S), 25.f * S, Teal, J.Soot);
		DrawKeycap(B, Text, TEXT("Del"), X, Low, S, bOver ? J.GoldLeaf : WithAlpha(J.Soft, 0.5f), J.Ivory);
		B.Flush(Text.Canvas);
		Text.Draw(Say, X, High, Pt, Teal, EWeight::Bold, 0.f, 0.5f);
		Text.Draw(TEXT("Clear pin"), X + KeyW, Low, Pt, bOver ? J.GoldLeaf : J.Soft, EWeight::Regular, 0.f, 0.5f);
		Panel.AddHit(FBox2D(FVector2D(X - 6.f * S, Low - 11.f * S), FVector2D(Right + 6.f * S, Low + 11.f * S)), ECalJobAct::ClearWaypoint, 0);
	}

	/** The map with the places to travel to and the job it is showing beside it. X, Y, W and H are the whole page. */
	static void DrawJobMapPage(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxCharacter& Me, const FCalJobDef* Job, const FString& Reply,
		float X, float Y, float W, float H, float Scale, float Now)
	{
		const FJournalInk& J = JournalInks();
		const float Pad = 22.f * Scale, SideW = 224.f * Scale, MapGap = 20.f * Scale, Top = Y + 60.f * Scale;
		constexpr float Shape = FJobMapGround::Wide / FJobMapGround::Tall;
		const float RoomW = W - Pad * 2.f - MapGap - SideW, RoomH = H - 74.f * Scale;
		const float MapW = FMath::FloorToFloat(FMath::Min(RoomW, RoomH * Shape));
		const float MapX = FMath::RoundToFloat(X + Pad + (RoomW - MapW) * 0.5f), MapY = FMath::RoundToFloat(Top + (RoomH - MapW / Shape) * 0.5f);
		const float SideX = MapX + MapW + MapGap;
		DrawJobMap(B, Text, Panel, Me, MapX, MapY, MapW, Scale, Now);
		// Below the sheet where the page has room, otherwise in its empty corner. Lined up with the name of the land.
		DrawWaypointHint(B, Text, Panel, Me, MapX + MapW * (1.f - 230.f / FJobMapGround::Wide), FMath::Min(MapY + MapW / Shape + 4.f * Scale, Top + RoomH - 40.f * Scale), Scale);
		const bool bHere = !Me.Hunt->IsInFoundry();
		const bool bKnowsRelay = CalyxJobUI::KnowsRelay(Me.Profile->Progress().Journal);
		DrawJournalHeading(B, Text, TEXT("Travel to"), SideX, Top, SideW, Scale);
		float RowY = Top + 32.f * Scale;
		for (int32 I = 0; I < Panel.Buttons().Num(); ++I, RowY += 58.f * Scale)
		{
			const FCalJobButton& Button = Panel.Buttons()[I];
			const bool bLocked = Button.Id == int32(ECalJobSite::Relay) && !bKnowsRelay;
			DrawJobButton(B, Text, Panel, I, SideX, RowY, SideW, 50.f * Scale, Scale,
				bLocked ? TEXT("Visit the ford relay to unlock") : !bHere ? TEXT("Return to the Reach first") : Button.bEnabled ? TEXT("Travel now") : TEXT("You are here"));
		}
		for (const FString& Line : WrapJobText(Text, Reply.IsEmpty() ? FString(TEXT("You can travel when no machine is after you.")) : Reply, 10.6f * Scale, EWeight::Regular, SideW))
		{
			Text.Draw(Line, SideX, RowY + 4.f * Scale, 10.6f * Scale, Reply.IsEmpty() ? J.Muted : J.GoldLeaf);
			RowY += 18.f * Scale;
		}
		const FCalJobLead Lead = Job ? CalyxJobUI::LeadFor(Me, *Job) : CalyxJobUI::Lead(Me);
		if (!Lead.Job) return;
		RowY += 20.f * Scale;
		DrawJournalHeading(B, Text, TEXT("Job"), SideX, RowY, SideW, Scale);
		Text.Draw(FitTextToWidth(Text, Lead.Job->Title, 15.f * Scale, EWeight::Title, 0.f, SideW), SideX, RowY + 43.f * Scale, 15.f * Scale, J.Ivory, EWeight::Title, 0.f, 0.5f);
		float StepY = RowY + 60.f * Scale;
		const float Floor = Top + RoomH;
		auto Say = [&](const FString& Step, const FVector* Place, bool bNext)
		{
			// Keep metres in a right-aligned column, even if the step wraps.
			const float Pt = 11.2f * Scale;
			float WordsW = SideW - 18.f * Scale;
			if (Place && bHere && StepY + 18.f * Scale <= Floor)
			{
				const FString Range = JobMetres(Me.GetActorLocation(), *Place);
				WordsW -= FMath::Max(48.f * Scale, float(Text.Measure(Range, Pt, EWeight::Bold).X) + 9.f * Scale);
				Text.Draw(Range, SideX + SideW, StepY + 9.f * Scale, Pt, bNext ? J.GoldLeaf : J.Soft, EWeight::Bold, 1.f, 0.5f);
			}
			bool bFirst = true;
			for (const FString& Line : WrapJobText(Text, Step, Pt, EWeight::Regular, WordsW))
			{
				if (StepY + 18.f * Scale > Floor) return;
				if (bFirst) B.AddDiamondOutline(FVector2D(SideX + 5.f * Scale, StepY + 9.f * Scale), 4.f * Scale, FMath::Max(1.f, 1.3f * Scale), bNext ? J.GoldLeaf : WithAlpha(J.Gold, 0.6f));
				bFirst = false;
				Text.Draw(Line, SideX + 18.f * Scale, StepY + 9.f * Scale, Pt, bNext ? J.Ivory : J.Muted, EWeight::Regular, 0.f, 0.5f);
				StepY += 18.f * Scale;
			}
			StepY += 5.f * Scale;
		};
		const bool bStep = Lead.Job->Goals.IsValidIndex(Lead.Goal);
		Say(bStep ? Lead.Job->Goals[Lead.Goal].Label : FString(JobGiverLine(Lead.Job->Giver)), Lead.bHasPlace ? &Lead.Place : nullptr, true);
		if (!bStep || Lead.Shelf != ECalJobShelf::Active) return;
		for (int32 I = 0; I < Lead.Job->Goals.Num(); ++I) // whatever else is left, since most jobs can be done in any order
		{
			const FCalJobGoal& Goal = Lead.Job->Goals[I];
			if (I == Lead.Goal || CalyxJobUI::Count(Me.Profile->Progress().Journal, *Lead.Job, I) >= Goal.Need) continue;
			FVector Place;
			const bool bPlace = CalyxJobUI::PlaceOf(Me, Goal, Place);
			Say(Goal.Label, bPlace ? &Place : nullptr, false);
		}
	}

	static void DrawJobPanel(FTriBatch& B, const FTextDrawer& Text, const ACalyxController& PC, const ACalyxCharacter& Me, const FHudState& State,
		float ViewW, float ViewH, float UserScale, float Now)
	{
		FCalyxJobPanel& Panel = *PC.Jobs;
		const FJournalInk& J = JournalInks();
		const ECalJobView View = Panel.Current();
		const float S = FMath::Clamp(FMath::Min(ViewW / 1600.f, ViewH / 900.f) * 1.12f, 0.86f, 2.2f);
		// A page is never less than 980 by 560 units. Everything below is laid out to fit in that.
		const float Scale = FMath::Min(S * UserScale, FMath::Min(ViewW / 980.f, ViewH / 560.f));
		Panel.Rebuild(Me);
		Panel.BeginHits();
		const FString Reply = Panel.Reply(PC);
		const FCalJobDef* Job = CalyxJobs::Find(Panel.ChosenId());
		if (View == ECalJobView::Giver)
		{
			DrawJobOffer(B, Text, Panel, Me, Job, Reply, ViewW, ViewH, Scale);
			return;
		}

		if (View == ECalJobView::Town)
		{
			DrawTownBoard(B, Text, Panel, Me, Reply, ViewW, ViewH, Scale);
			return;
		}

		const float PageX = 14.f * Scale, PageY = 8.f * Scale, Pad = 22.f * Scale;
		if (View == ECalJobView::Map) B.AddRect(0, 0, ViewW, ViewH, WithAlpha(JobMapPage(), 0.96f));
		else DrawJournalSmoke(B, ViewW, ViewH);
		B.Flush(Text.Canvas);
		DrawJournalTabs(B, Text, Panel, State.Keys, ViewW, PageY, Scale);
		DrawJournalClose(B, Text, Panel, ViewW - PageX - Pad, PageY + 25.f * Scale, Scale);
		if (View == ECalJobView::Map)
		{
			DrawJobMapPage(B, Text, Panel, Me, Job, Reply, PageX, PageY, ViewW - PageX * 2.f, ViewH - PageY * 2.f, Scale, Now);
			return;
		}

		// Tall screens give the page more air above it. The lower edge belongs to the keys.
		const float W = FMath::Min(ViewW - 88.f * Scale, 1160.f * Scale), X = (ViewW - W) * 0.5f;
		const float Top = (80.f + FMath::Clamp((ViewH / Scale - 560.f) * 0.22f, 0.f, 90.f)) * Scale, Floor = ViewH - 48.f * Scale;
		DrawJournalKeys(B, Text, Panel, X, ViewH - 22.f * Scale, Scale);
		if (View == ECalJobView::Workshop)
		{
			DrawWorkshop(B, Text, Panel, PC, Me, State, Reply, X, Top, W, Floor - Top, Scale);
			return;
		}

		const float ListW = 288.f * Scale, BodyX = X + ListW + 44.f * Scale, BodyW = X + W - BodyX, ButtonH = JobButtonH * Scale;
		DrawJobRows(B, Text, Panel, Me, X, Top, ListW, Floor - Top, Scale);
		const TArray<FString, TInlineAllocator<8>> ReplyLines = WrapJobText(Text, Reply, 11.f * Scale, EWeight::Regular, BodyW);
		const float Under = (18.f * FMath::Max(1, ReplyLines.Num()) + 14.f) * Scale, Room = Floor - Top - ButtonH - Under;
		// Room for the abandon question is always there, so asking it moves nothing.
		float JobScale = Scale, JobH = 24.f * Scale;
		for (int32 Pass = 0; Job && Pass < 4; ++Pass)
		{
			JobH = DrawJobDetails(B, Text, Me, *Job, false, true, true, 0.f, 0.f, BodyW, JobScale, false);
			if (JobH <= Room || Pass == 3) break;
			JobScale *= 0.99f * Room / JobH; // an unusually long job
		}
		// The buttons keep their place from one short job to the next.
		const float Foot = Top + FMath::Min(Room, FMath::Max(JobH, 270.f * Scale)) + Under;
		if (Job) DrawJobDetails(B, Text, Me, *Job, false, true, Panel.IsAsking(), BodyX, Top, BodyW, JobScale, true);
		else Text.Draw(TEXT("No jobs yet."), BodyX, Top, 13.f * Scale, J.Soft);
		for (int32 I = 0; I < ReplyLines.Num(); ++I)
			Text.Draw(ReplyLines[I], BodyX, Foot - (6.f + 18.f * (ReplyLines.Num() - I)) * Scale, 11.f * Scale, J.GoldLeaf);
		DrawJobButtonRow(B, Text, Panel, BodyX, Foot, Scale);
	}
