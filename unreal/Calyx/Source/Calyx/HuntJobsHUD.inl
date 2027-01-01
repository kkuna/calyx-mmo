// Jobs on the HUD: the tracker, the marks over people and boards, the F prompt, and the offer, journal and map panel.
// Included inside namespace CalyxHuntHUD (HuntHUD.cpp) after HuntWayfinding.inl. What F, J, M and B do lives in CalyxJobPanel.cpp.
// The Workshop tab is drawn by HuntCraftHUD.inl inside the same frame and tabs.

	static const ECalJobSite JobGivers[] = { ECalJobSite::Mechanic, ECalJobSite::Lodge };

	static TArray<FString, TInlineAllocator<8>> WrapJobText(const FTextDrawer& Text, const FString& Input, float Pt, EWeight Weight, float MaxW)
	{
		TArray<FString, TInlineAllocator<8>> Lines;
		TArray<FString> Words;
		Input.ParseIntoArrayWS(Words);
		FString Line;
		for (const FString& Word : Words)
		{
			const FString Longer = Line.IsEmpty() ? Word : Line + TEXT(" ") + Word;
			if (!Line.IsEmpty() && Text.Measure(Longer, Pt, Weight).X > MaxW)
			{
				Lines.Add(Line);
				Line = Word;
			}
			else Line = Longer;
		}
		if (!Line.IsEmpty()) Lines.Add(Line);
		return Lines;
	}

	static FString JobMetres(const FVector& From, const FVector& To)
	{
		return FString::Printf(TEXT("%d m"), FMath::Max(1, FMath::RoundToInt(float(FVector::Dist2D(From, To)) / 100.f)));
	}

	static FString JobReward(const FCalJobDef& Job)
	{
		FString Out;
		if (Job.RewardXP > 0) Out = FString::Printf(TEXT("%d XP"), Job.RewardXP);
		if (Job.RewardShards > 0) Out += FString::Printf(TEXT("%s%d shards"), Out.IsEmpty() ? TEXT("") : TEXT("  \u00B7  "), Job.RewardShards);
		return Out;
	}

	static const TCHAR* JobGiverLine(ECalJobSite Giver)
	{
		return Giver == ECalJobSite::Lodge ? TEXT("Read the board by the camp stash") : TEXT("Talk to Nell at the forge");
	}

	/** Who the journal says a job is from. */
	static const TCHAR* JobGiverName(ECalJobSite Giver)
	{
		return Giver == ECalJobSite::Mechanic ? TEXT("Nell, forge mechanic") : CalyxJobUI::SiteName(Giver);
	}

	static void DrawJobMark(FTriBatch& B, const FTextDrawer& Text, TCHAR Mark, const FVector2D& C, float R, float Alpha)
	{
		const FPalette& P = Colors();
		const FLinearColor Ink = Mark == TEXT('?') ? P.TealBright : P.AmberBright;
		B.AddDiamond(C, R * 1.18f, WithAlpha(P.Shadow, Alpha * 0.9f));
		B.AddDiamondOutline(C, R, FMath::Max(1.2f, R * 0.12f), WithAlpha(Ink, Alpha));
		B.Flush(Text.Canvas);
		const TCHAR Glyph[2] = { Mark, TEXT('\0') };
		Text.Draw(FStringView(Glyph, 1), float(C.X), float(C.Y), R * 1.02f, WithAlpha(Ink, Alpha), EWeight::Bold, 0.5f, 0.5f, 0.f, 0.9f);
	}

	// ------------------------------------------------------------------ in the world

	/** True when the next step is a person or board whose own mark is already on screen, so a second marker would only cover it. */
	static bool JobMarkerShows(const ACalyxCharacter& Me, const FCalJobLead& Lead, const ACalyxHUD* Hud,
		const FVector& CamLoc, const FVector& CamFwd, float W, float H, float S)
	{
		if (Lead.Shelf == ECalJobShelf::Active || !CalyxJobUI::MarkFor(Me.Profile->Progress(), Lead.Site)) return false;
		FVector2D At;
		return IsWorldPointOnScreen(Hud, CamLoc, CamFwd, Lead.Place, W, H, 40.f * S, At);
	}

	static void DrawJobMarkers(FTriBatch& B, const FTextDrawer& Text, const ACalyxHUD* Hud, const ACalyxCharacter& Me, const FCalJobLead& Lead,
		const FVector& CamLoc, const FVector& CamFwd, const FVector& PlayerLoc, float W, float H, float S, float Now)
	{
		const FPalette& P = Colors();
		for (const ECalJobSite Site : JobGivers)
		{
			const TCHAR Mark = CalyxJobUI::MarkFor(Me.Profile->Progress(), Site);
			if (!Mark) continue;
			const FVector Place = CalyxJobUI::Above(Site, Hud->GetWorld());
			const float Away = float(FVector::Dist2D(PlayerLoc, Place));
			FVector2D At;
			if (Away > 9000.f || !IsWorldPointOnScreen(Hud, CamLoc, CamFwd, Place, W, H, 12.f * S, At)) continue;
			const bool bNext = Lead.Site == Site && Lead.Shelf != ECalJobShelf::Active;
			const float Near01 = 1.f - FMath::SmoothStep(600.f, 4500.f, Away);
			const float Beat = bNext ? 1.f + 0.06f * FMath::Sin(Now * 3.f) : 1.f;
			const float R = FMath::Lerp(11.f, 17.f, Near01) * S * Beat;
			const float Alpha = bNext ? 1.f : FMath::Lerp(0.6f, 0.95f, Near01);
			DrawJobMark(B, Text, Mark, At, R, Alpha);
			if (bNext && Away > 500.f)
				Text.Draw(JobMetres(PlayerLoc, Place), float(At.X), float(At.Y) + R + 4.f * S, 9.4f * S, P.Ivory, EWeight::Bold, 0.5f, 0.f, 0.3f * S, 0.9f);
			else if (Away < 1400.f)
				Text.Draw(CalyxJobUI::SiteName(Site), float(At.X), float(At.Y) - R - 4.f * S, 9.6f * S, WithAlpha(P.Ivory, Alpha), EWeight::Bold, 0.5f, 1.f, 0.3f * S, 0.9f);
		}
	}

	/** True when F would use a job site, with the prompt that says so. */
	static bool DrawJobPrompt(FTriBatch& B, const FTextDrawer& Text, const ACalyxCharacter& Me, FStringView Key, float CenterX, float CenterY, float S, float Now)
	{
		const ECalJobSite Site = CalyxJobUI::Context(Me);
		if (Site == ECalJobSite::None) return false;
		const FPalette& P = Colors();
		const TCHAR* Act = TEXT("");
		const TCHAR* Sub = TEXT("");
		FLinearColor Accent = P.AmberBright;
		if (Site == ECalJobSite::Mechanic || Site == ECalJobSite::Lodge)
		{
			const TCHAR Mark = CalyxJobUI::MarkFor(Me.Profile->Progress(), Site);
			Act = Site == ECalJobSite::Mechanic ? TEXT("Talk to Nell") : TEXT("Read the Lodge board");
			Sub = Mark == TEXT('?') ? TEXT("Hand in your job") : Mark == TEXT('!') ? TEXT("Job available") : TEXT("No new jobs");
			if (Mark == TEXT('?')) Accent = P.TealBright;
		}
		else if (Site == ECalJobSite::Cart)
		{
			Act = TEXT("Check the load");
			Sub = TEXT("Salvage cart");
		}
		else
		{
			const bool bWorks = Me.Profile->RelayRestored();
			Act = bWorks ? TEXT("Tune in to the relay") : TEXT("Tune the relay");
			Sub = TEXT("Unlocks travel to the ford");
			if (CalyxJobUI::KnowsRelay(Me.Profile->Progress().Journal)) Sub = TEXT("Ford relay");
		}
		DrawFoundryContextPrompt(B, Text, Key, Act, Sub, CenterX, CenterY, S, Now, Accent, false, false);
		return true;
	}

	/** The one tracked job, top left: each thing left to do with its own direction and distance. Returns its lower edge. */
	static float DrawJobTracker(FTriBatch& B, const FTextDrawer& Text, const ACalyxHUD* Hud, const ACalyxCharacter& Me, const FHudState& State,
		const FCalJobLead& Lead, const FVector& CamLoc, const FVector& CamFwd, const FVector& PlayerLoc,
		float PadX, float PadY, float W, float H, float S, float Now, bool bInFoundry)
	{
		struct FLine { FString Say, Far; FVector Place = FVector::ZeroVector; bool bPlace = false, bDone = false; };
		const FPalette& P = Colors();
		const FCalJobDef& Job = *Lead.Job;
		const FCalJournal& Journal = Me.Profile->Progress().Journal;
		TArray<FLine, TInlineAllocator<8>> Lines;
		if (Lead.Shelf == ECalJobShelf::Active)
		{
			for (int32 I = 0; I < Job.Goals.Num(); ++I)
			{
				const FCalJobGoal& Goal = Job.Goals[I];
				const int32 Have = CalyxJobUI::Count(Journal, Job, I);
				FLine& Line = Lines.AddDefaulted_GetRef();
				Line.bDone = Have >= Goal.Need;
				Line.Say = Goal.Need > 1 ? FString::Printf(TEXT("%s  %d/%d"), *Goal.Label, Have, Goal.Need) : Goal.Label;
				Line.bPlace = !Line.bDone && CalyxJobUI::PlaceOf(Me, Goal, Line.Place);
			}
		}
		else
		{
			FLine& Line = Lines.AddDefaulted_GetRef();
			Line.Say = Lead.Shelf == ECalJobShelf::Ready
				? (Job.Giver == ECalJobSite::Lodge ? TEXT("Hand in at the Lodge board") : TEXT("Return to Nell"))
				: JobGiverLine(Job.Giver);
			Line.Place = Lead.Place;
			Line.bPlace = Lead.bHasPlace;
		}
		const bool bWaitingForBull = Job.Goals.IsValidIndex(Lead.Goal) && Job.Goals[Lead.Goal].Target == FName(TEXT("bull"));
		if (bInFoundry && !Lead.bHasPlace && !bWaitingForBull)
		{
			FLine& Line = Lines.AddDefaulted_GetRef();
			Line.Say = TEXT("Return to the Reach");
			Line.Place = CalyxPassage::FoundryReturnAnchor();
			Line.bPlace = true;
		}

		const TCHAR* Tag = Lead.Shelf == ECalJobShelf::Ready ? TEXT("JOB DONE") : Lead.Shelf == ECalJobShelf::Active ? TEXT("JOB") : TEXT("NEW JOB");
		const FLinearColor Accent = Lead.Shelf == ECalJobShelf::Ready ? P.TealBright : P.AmberBright;
		const float TitlePt = 12.6f * S, Pt = 10.6f * S, TagPt = 8.4f * S, RowH = 19.f * S, Left = 26.f * S;
		const float MaxText = W * 0.34f;
		const float TagW = float(Text.Measure(Tag, TagPt, EWeight::Bold, 0.8f * S).X);
		float Wide = float(Text.Measure(Job.Title, TitlePt, EWeight::Bold, 0.3f * S).X) + TagW + 14.f * S;
		for (FLine& Line : Lines)
		{
			Line.Say = FitTextToWidth(Text, Line.Say, Pt, EWeight::Regular, 0.1f * S, MaxText);
			if (Line.bPlace) Line.Far = JobMetres(PlayerLoc, Line.Place);
			const float FarW = Line.bPlace ? float(Text.Measure(Line.Far, Pt, EWeight::Bold).X) + 30.f * S : 0.f;
			Wide = FMath::Max(Wide, float(Text.Measure(Line.Say, Pt, EWeight::Regular, 0.1f * S).X) + FarW);
		}
		const float CardW = Left + Wide + 16.f * S, CardH = 32.f * S + RowH * Lines.Num() + 5.f * S;
		B.AddChamferPanel(PadX, PadY, CardW, CardH, 3.f * S, 9.f * S, 9.f * S, 3.f * S,
			WithAlpha(P.ScrimDark, 0.96f), WithAlpha(P.ScrimSoft, 0.96f), P.Hairline, FMath::Max(1.f, 1.05f * S));
		B.AddRect(PadX, PadY + 5.f * S, 2.4f * S, CardH - 10.f * S, Accent);
		for (int32 I = 0; I < Lines.Num(); ++I)
		{
			const FVector2D Bullet(PadX + 14.f * S, PadY + 32.f * S + RowH * (I + 0.5f));
			if (Lines[I].bDone)
			{
				B.AddStroke(Bullet + FVector2D(-4, 0) * S, Bullet + FVector2D(-1, 3.2) * S, 1.7f * S, P.TealBright);
				B.AddStroke(Bullet + FVector2D(-1, 3.2) * S, Bullet + FVector2D(4.4, -3.6) * S, 1.7f * S, P.TealBright);
			}
			else B.AddDiamondOutline(Bullet, 3.8f * S, FMath::Max(1.f, 1.2f * S), Accent);
			if (Lines[I].bPlace)
			{
				FVector2D Ignored;
				const bool bSeen = IsWorldPointOnScreen(Hud, CamLoc, CamFwd, Lines[I].Place, W, H, 36.f * S, Ignored);
				B.AddBearingDart(FVector2D(PadX + CardW - 16.f * S, Bullet.Y), HorizontalBearing2D(PlayerLoc, Lines[I].Place, CamFwd), 5.2f * S,
					bSeen ? P.IvorySoft : P.AmberBright, P.Shadow);
			}
		}
		B.Flush(Text.Canvas);
		Text.Draw(Job.Title, PadX + Left, PadY + 17.f * S, TitlePt, P.Ivory, EWeight::Bold, 0.f, 0.5f, 0.3f * S, 0.82f);
		Text.Draw(Tag, PadX + CardW - 12.f * S, PadY + 17.f * S, TagPt, Accent, EWeight::Bold, 1.f, 0.5f, 0.8f * S, 0.8f);
		for (int32 I = 0; I < Lines.Num(); ++I)
		{
			const float Y = PadY + 32.f * S + RowH * (I + 0.5f);
			Text.Draw(Lines[I].Say, PadX + Left, Y, Pt, Lines[I].bDone ? P.IvoryMuted : P.IvorySoft, EWeight::Regular, 0.f, 0.5f, 0.1f * S, 0.82f);
			Text.Draw(Lines[I].Far, PadX + CardW - 27.f * S, Y, Pt, P.Ivory, EWeight::Bold, 1.f, 0.5f, 0.f, 0.82f);
		}
		return PadY + CardH;
	}

	// ------------------------------------------------------------------ panel pieces

	static void DrawJobButton(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, int32 Index, float X, float Y, float W, float H, float S, const TCHAR* Note = nullptr)
	{
		const FPalette& P = Colors();
		const FCalJobButton& Button = Panel.Buttons()[Index];
		const bool bHot = Button.bEnabled && Panel.FocusedButton() == Index;
		const bool bDanger = Button.Act == ECalJobAct::Abandon || Button.Act == ECalJobAct::AskAbandon;
		const FLinearColor Edge = bDanger ? P.EmberBright : P.AmberBright;
		const float Alpha = Button.bEnabled ? 1.f : 0.5f;
		B.AddChamferPanel(X, Y, W, H, 5.f * S, 5.f * S, 5.f * S, 5.f * S,
			bHot ? (bDanger ? SRGB(64, 28, 22, 0.96f) : SRGB(64, 46, 22, 0.96f)) : P.Well, bHot ? P.ScrimDark : P.Well,
			WithAlpha(bHot ? Edge : P.HairlineHi, Alpha), FMath::Max(1.f, (bHot ? 1.6f : 1.f) * S));
		B.Flush(Text.Canvas);
		if (Note)
		{
			Text.Draw(Button.Label, X + 14.f * S, Y + H * 0.34f, 11.6f * S, WithAlpha(P.Ivory, Alpha), EWeight::Bold, 0.f, 0.5f);
			Text.Draw(Note, X + 14.f * S, Y + H * 0.7f, 9.4f * S, WithAlpha(Button.bEnabled ? P.AmberBright : P.IvorySoft, FMath::Max(Alpha, 0.8f)), EWeight::Regular, 0.f, 0.5f);
		}
		else Text.Draw(Button.Label, X + W * 0.5f, Y + H * 0.5f, 11.2f * S, WithAlpha(bDanger ? P.EmberBright : P.Ivory, Alpha), EWeight::Bold, 0.5f, 0.5f);
		Panel.AddHit(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), Button.Act, Button.Id);
	}

	static void DrawJobButtonRow(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, float X, float Y, float S)
	{
		for (int32 I = 0; I < Panel.Buttons().Num(); ++I)
		{
			const float W = FMath::Max(92.f * S, float(Text.Measure(Panel.Buttons()[I].Label, 11.2f * S, EWeight::Bold).X) + 30.f * S);
			DrawJobButton(B, Text, Panel, I, X, Y, W, 32.f * S, S);
			X += W + 10.f * S;
		}
	}

	/**
	 * One job in full. Talking to a person puts their words first, and everything else starts with the title.
	 * Returns its lower edge. Without bDraw it only measures, so the panel can fit itself around the job.
	 */
	static float DrawJobDetails(FTriBatch& B, const FTextDrawer& Text, const ACalyxCharacter& Me, const FCalJobDef& Job,
		bool bGiver, bool bTitle, bool bAsking, float X, float Y, float W, float S, bool bDraw)
	{
		const FPalette& P = Colors();
		const FCalProgress& Player = Me.Profile->Progress();
		const ECalJobShelf Shelf = CalyxJobUI::Shelf(Player, Job);
		const FCalJobRun* Run = CalyxJobs::Run(Player.Journal, Job.Id);
		const bool bSpoken = bGiver && Job.Giver == ECalJobSite::Mechanic;

		auto Heading = [&]()
		{
			if (bTitle)
			{
				const float Pt = (bGiver ? 15.f : 17.f) * S;
				for (const FString& Line : WrapJobText(Text, Job.Title, Pt, EWeight::Bold, W))
				{
					if (bDraw) Text.Draw(Line, X, Y, Pt, P.Ivory, EWeight::Bold, 0.f, 0.f, 0.2f * S);
					Y += (bGiver ? 25.f : 28.f) * S;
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
				if (bDraw) Text.Draw(FString::Join(Facts, TEXT("  \u00B7  ")), X, Y, 9.8f * S, P.Amber, EWeight::Bold, 0.f, 0.f, 0.2f * S);
				Y += 23.f * S;
			}
			else Y += 4.f * S;
		};
		auto Words = [&]()
		{
			const float Inset = bSpoken ? 12.f * S : 0.f, From = Y;
			for (const FString& Line : WrapJobText(Text, Shelf == ECalJobShelf::Ready ? Job.ReturnLine : Job.Offer, 11.4f * S, EWeight::Regular, W - Inset))
			{
				if (bDraw) Text.Draw(Line, X + Inset, Y, 11.4f * S, bSpoken ? P.Ivory : P.IvorySoft);
				Y += 19.f * S;
			}
			if (bDraw && bSpoken)
			{
				B.AddRect(X, From + 2.f * S, FMath::Max(1.f, 2.f * S), Y - From - 4.f * S, WithAlpha(P.Amber, 0.8f));
				B.Flush(Text.Canvas);
			}
		};
		if (bSpoken)
		{
			Words();
			Y += 14.f * S;
			Heading();
		}
		else
		{
			Heading();
			Words();
			Y += 10.f * S;
		}

		for (int32 I = 0; I < Job.Goals.Num(); ++I)
		{
			const int32 Have = Shelf == ECalJobShelf::Done ? Job.Goals[I].Need : Shelf == ECalJobShelf::Offered ? 0 : CalyxJobUI::Count(Player.Journal, Job, I);
			const bool bDone = Have >= Job.Goals[I].Need;
			if (bDraw)
			{
				const FVector2D Bullet(X + 6.f * S, Y + 9.f * S);
				if (bDone) B.AddDiamond(Bullet, 4.4f * S, P.TealBright);
				else B.AddDiamondOutline(Bullet, 4.4f * S, FMath::Max(1.f, 1.2f * S), P.AmberBright);
				B.Flush(Text.Canvas);
			}
			const FString Say = Job.Goals[I].Need > 1 ? FString::Printf(TEXT("%s  %d/%d"), *Job.Goals[I].Label, Have, Job.Goals[I].Need) : Job.Goals[I].Label;
			for (const FString& Line : WrapJobText(Text, Say, 11.4f * S, EWeight::Regular, W - 20.f * S))
			{
				if (bDraw) Text.Draw(Line, X + 19.f * S, Y + 9.f * S, 11.4f * S, bDone ? P.IvoryMuted : P.Ivory, EWeight::Regular, 0.f, 0.5f);
				Y += 18.f * S;
			}
			Y += 4.f * S;
		}
		Y += 8.f * S;
		const FString Reward = JobReward(Job);
		if (!Reward.IsEmpty() && Shelf != ECalJobShelf::Done)
		{
			if (bDraw)
			{
				const float LabelW = float(Text.Draw(TEXT("Reward"), X, Y + 9.f * S, 10.4f * S, P.IvoryMuted, EWeight::Regular, 0.f, 0.5f).X);
				Text.Draw(Reward, X + LabelW + 10.f * S, Y + 9.f * S, (bGiver ? 12.2f : 11.f) * S, P.AmberBright, EWeight::Bold, 0.f, 0.5f);
			}
			Y += 24.f * S;
		}
		if (bAsking)
		{
			if (bDraw) Text.Draw(TEXT("Abandon this job? You will lose its progress."), X, Y, 11.4f * S, P.EmberBright, EWeight::Bold);
			Y += 22.f * S;
		}
		return Y;
	}

	static void DrawJobRows(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxCharacter& Me, float X, float Y, float W, float H, float S)
	{
		const FPalette& P = Colors();
		const FCalProgress& Player = Me.Profile->Progress();
		const TArray<int32>& Rows = Panel.Rows();
		const float RowH = 42.f * S;
		const int32 Fit = FMath::Max(1, FMath::FloorToInt(H / RowH));
		const int32 First = FMath::Clamp(Rows.IndexOfByKey(Panel.ChosenId()) - Fit / 2, 0, FMath::Max(0, Rows.Num() - Fit));
		for (int32 I = First; I < FMath::Min(Rows.Num(), First + Fit); ++I, Y += RowH)
		{
			const FCalJobDef* Job = CalyxJobs::Find(Rows[I]);
			if (!Job) continue;
			const ECalJobShelf Shelf = CalyxJobUI::Shelf(Player, *Job);
			const bool bChosen = Job->Id == Panel.ChosenId();
			const bool bOver = Panel.IsHovered(ECalJobAct::Select, Job->Id);
			const bool bPinned = Player.Journal.Pinned == Job->Id;
			const TCHAR* Word = Shelf == ECalJobShelf::Ready ? TEXT("Ready to hand in") : Shelf == ECalJobShelf::Active ? TEXT("In progress")
				: Shelf == ECalJobShelf::Offered ? TEXT("Available") : TEXT("Done");
			const FLinearColor Ink = Shelf == ECalJobShelf::Ready ? P.TealBright : Shelf == ECalJobShelf::Done ? P.IvoryMuted : P.AmberBright;
			B.AddChamferPanel(X, Y, W, RowH - 5.f * S, 2.f * S, 6.f * S, 6.f * S, 2.f * S,
				bChosen ? P.AmberTint : bOver ? P.TealTint : P.ScrimVeil, bChosen ? P.ScrimSoft : P.ScrimVeil,
				bChosen ? WithAlpha(P.AmberBright, 0.7f) : P.Hairline, FMath::Max(1.f, S));
			if (bPinned) B.AddDiamond(FVector2D(X + W - 13.f * S, Y + 12.f * S), 4.f * S, P.AmberBright);
			B.Flush(Text.Canvas);
			Text.Draw(FitTextToWidth(Text, Job->Title, 11.2f * S, EWeight::Bold, 0.f, W - 36.f * S), X + 11.f * S, Y + 12.f * S, 11.2f * S,
				Shelf == ECalJobShelf::Done ? P.IvorySoft : P.Ivory, EWeight::Bold, 0.f, 0.5f);
			Text.Draw(bPinned ? FString(Word) + TEXT("  \u00B7  Tracked") : FString(Word), X + 11.f * S, Y + 27.f * S, 9.4f * S, Ink, EWeight::Regular, 0.f, 0.5f);
			Panel.AddHit(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + RowH - 5.f * S)), ECalJobAct::Select, Job->Id);
		}
	}

	// ------------------------------------------------------------------ map

	/** The valley's own ground and the cart's own road, sampled once. Neither ever changes. */
	struct FJobMapGround
	{
		static constexpr int32 N = 73;    // corners of the fog, 150 cm apart
		static constexpr int32 Res = 512; // pixels of the painted ground
		static constexpr float Half = 5400.f;
		static constexpr float Edge = ReachTraversal::Rim + 90.f; // where the compass ring is drawn
		TArray<FVector2D> Road;
		TArray<float> Familiar;        // near the camp or the road, so known from the start
		UTexture2D* Painted = nullptr; // rooted. There is one, and it lasts as long as the game

		static FVector2D At(int32 I, int32 J) { return FVector2D((2.f * I / (N - 1) - 1.f) * Half, (2.f * J / (N - 1) - 1.f) * Half); }

		FJobMapGround()
		{
			constexpr int32 Steps = 320;
			for (int32 K = 0; K < Steps; ++K)
			{
				const FVector2D Bend(SampleRoadCart(RoadCartRoute::Period() * K / Steps).Cart.GetLocation());
				if (!Road.Num() || FVector2D::Distance(Road.Last(), Bend) > 30.0) Road.Add(Bend); // it stands still at both ends
			}
			const FVector2D Camp((SunreachForgePosition() + SunreachStashPosition()) * 0.5);
			for (int32 J = 0; J < N; ++J)
				for (int32 I = 0; I < N; ++I)
				{
					const FVector2D Corner = At(I, J);
					double Near = FVector2D::Distance(Corner, Camp) - 1100.0;
					for (const FVector2D& Bend : Road) Near = FMath::Min(Near, FVector2D::Distance(Corner, Bend));
					Familiar.Add(1.f - FMath::SmoothStep(650.f, 1250.f, float(Near)));
				}
			Paint();
		}

		/** Paints the valley from the ground people walk on: light from the north-west, a contour every metre and the creek at its own water level. */
		void Paint()
		{
			constexpr int32 Wide = Res + 2; // one more on every side, for the slopes
			constexpr float Cell = 2.f * Half / Res;
			auto Place = [](int32 Index) { return (float(Index) - 0.5f) * Cell - Half; };
			TArray<float> Height;
			Height.SetNumUninitialized(Wide * Wide);
			Height[0] = ReachTraversal::SurfaceZ(FVector2D(Place(0), Place(0))); // once here first, so its tables exist before other threads ask
			ParallelFor(Wide, [&Height, &Place](int32 J)
			{
				for (int32 I = 0; I < Wide; ++I) Height[J * Wide + I] = ReachTraversal::SurfaceZ(FVector2D(Place(I), Place(J)));
			});

			const FLinearColor Meadow = SRGB(84, 103, 76), Upland = SRGB(160, 139, 98), Rock = SRGB(120, 110, 90), Line = SRGB(28, 36, 30);
			const FLinearColor Shallow = SRGB(58, 134, 138), Deep = SRGB(26, 82, 94), Foam = SRGB(184, 212, 196), Beyond = SRGB(11, 26, 28);
			const FVector3f Sun = FVector3f(-0.5f, -0.62f, 0.66f).GetSafeNormal();
			TArray<FLinearColor> Wash;
			Wash.SetNumUninitialized(Res * Res);
			ParallelFor(Res, [&](int32 J)
			{
				for (int32 I = 0; I < Res; ++I)
				{
					const int32 K = (J + 1) * Wide + I + 1;
					const FVector2D Spot(Place(I + 1), Place(J + 1));
					const float Z = Height[K];
					const float RiseX = (Height[K + 1] - Height[K - 1]) / (2.f * Cell), RiseY = (Height[K + Wide] - Height[K - Wide]) / (2.f * Cell);
					const float Steep = FMath::Sqrt(RiseX * RiseX + RiseY * RiseY);
					const float PerPixel = FMath::Max(Steep * Cell, 0.02f); // how much the ground rises over one pixel, which keeps lines one width

					const FVector3f Up = FVector3f(-RiseX * 1.9f, -RiseY * 1.9f, 1.f).GetSafeNormal();
					const float Light = FMath::Clamp(FVector3f::DotProduct(Up, Sun) / Sun.Z, 0.38f, 1.5f);
					const float Mottle = 1.f + 0.18f * FMath::PerlinNoise2D(Spot / 900.0) + 0.08f * FMath::PerlinNoise2D(Spot / 210.0);
					FLinearColor Ink = FMath::Lerp(Meadow, Upland, FMath::SmoothStep(20.f, 620.f, Z));
					Ink = FMath::Lerp(Ink, Rock, 0.7f * FMath::SmoothStep(0.35f, 0.8f, Steep)) * (Light * Mottle);

					if (Steep > 0.03f && Z > -60.f) // contours at 50, 150, 250..., so none falls on the level meadow at 0
					{
						const float Level = (Z - 50.f) / 100.f;
						const int32 Nearest = FMath::RoundToInt(Level);
						const bool bFifth = Nearest % 5 == 0;
						const float Off = FMath::Abs(Level - float(Nearest)) * 100.f / PerPixel;
						Ink = FMath::Lerp(Ink, Line, FMath::Clamp((bFifth ? 1.5f : 1.1f) - Off, 0.f, 1.f) * (bFifth ? 0.5f : 0.3f));
					}
					if (Z < -40.f) // the water lies at -95, as in EmeraldReach.cpp
					{
						const float Inside = (-95.f - Z) / PerPixel;
						FLinearColor Creek = FMath::Lerp(Shallow, Deep, FMath::SmoothStep(0.f, 80.f, -95.f - Z));
						for (const float Ripple : { -122.f, -152.f }) Creek = FMath::Lerp(Creek, Foam, 0.22f * FMath::Clamp(1.1f - FMath::Abs(Z - Ripple) / PerPixel, 0.f, 1.f));
						Ink = FMath::Lerp(Ink, Creek, FMath::Clamp(Inside + 0.5f, 0.f, 1.f));
						Ink = FMath::Lerp(Ink, Foam, 0.6f * FMath::Clamp(1.5f - FMath::Abs(Inside), 0.f, 1.f));
					}
					Wash[J * Res + I] = FMath::Lerp(Ink, Beyond, 0.78f * FMath::SmoothStep(Edge - 15.f, Edge + 260.f, float(Spot.Size())));
				}
			});

			// Sparse tufts where the ground is level, dry and off the road. They say meadow and nothing more.
			const FLinearColor Blade = SRGB(170, 176, 122);
			const FVector2D Blades[] = { FVector2D(-2.6, -3.0), FVector2D(0.0, -4.8), FVector2D(2.6, -3.0) };
			TArray<FVector2D> Tufts;
			FRandomStream Random(4105);
			for (int32 Try = 0; Try < 900; ++Try)
			{
				const float SpotX = Random.FRandRange(-Half, Half), SpotY = Random.FRandRange(-Half, Half);
				const FVector2D Spot(SpotX, SpotY);
				if (Spot.Size() > ReachTraversal::Rim - 200.0) continue;
				const FVector2D Root((Spot.X + Half) / Cell - 0.5, (Spot.Y + Half) / Cell - 0.5);
				const int32 K = (FMath::RoundToInt32(Root.Y) + 1) * Wide + FMath::RoundToInt32(Root.X) + 1;
				if (Height[K] < -20.f || Height[K] > 60.f || FMath::Abs(Height[K + 1] - Height[K]) + FMath::Abs(Height[K + Wide] - Height[K]) > Cell * 0.15f) continue;
				auto Within = [&Spot](const TArray<FVector2D>& Others, double Gap)
				{
					return Others.ContainsByPredicate([&Spot, Gap](const FVector2D& Other) { return FVector2D::DistSquared(Spot, Other) < Gap * Gap; });
				};
				if (Within(Tufts, 330.0) || Within(Road, 190.0)) continue;
				Tufts.Add(Spot);
				for (const FVector2D& Tip : Blades)
					for (int32 Dab = 0; Dab < 8; ++Dab)
					{
						const FVector2D Pen = Root + Tip * (Dab / 7.0);
						const int32 Left = FMath::FloorToInt32(Pen.X), Top = FMath::FloorToInt32(Pen.Y);
						for (int32 Part = 0; Part < 4; ++Part)
						{
							const int32 I = Left + (Part & 1), J = Top + (Part >> 1);
							if (I < 0 || J < 0 || I >= Res || J >= Res) continue;
							const double Share = (1.0 - FMath::Abs(Pen.X - I)) * (1.0 - FMath::Abs(Pen.Y - J));
							Wash[J * Res + I] = FMath::Lerp(Wash[J * Res + I], Blade, 0.28f * float(Share));
						}
					}
			}

			TArray<FColor> Pixels;
			Pixels.SetNumUninitialized(Res * Res);
			for (int32 K = 0; K < Pixels.Num(); ++K)
			{
				Pixels[K] = Wash[K].ToFColor(true);
				Pixels[K].A = 255;
			}
			Painted = UTexture2D::CreateTransient(Res, Res, PF_B8G8R8A8, NAME_None,
				TConstArrayView64<uint8>(reinterpret_cast<const uint8*>(Pixels.GetData()), int64(Pixels.Num()) * int64(sizeof(FColor))));
			if (!Painted) return;
			Painted->AddToRoot();
			Painted->SRGB = true;
			Painted->Filter = TF_Bilinear;
			Painted->AddressX = Painted->AddressY = TA_Clamp;
			Painted->NeverStream = true;
			Painted->UpdateResource();
		}
	};

	/** What lies over the painted ground and stays put: this Seeker's fog, the cart's road, the compass ring and the scale. Rebuilt only when one of these changes. */
	struct FJobMapCover
	{
		FVector2D Corner = FVector2D(-1, -1), Seeker = FVector2D::ZeroVector;
		float Side = 0.f, Scale = 0.f;
		bool bKnowsRelay = false, bHere = false;
		TOptional<FCanvasTriangleItem> Item;

		void Draw(UCanvas* Canvas, const FJobMapGround& Ground, const FVector2D& InCorner, float InSide, float InScale, const FVector2D& InSeeker, const FVector2D& Relay, bool bInKnowsRelay, bool bInHere)
		{
			if (!Item.IsSet() || Corner != InCorner || Side != InSide || Scale != InScale || bKnowsRelay != bInKnowsRelay || bHere != bInHere
				|| (bInHere && FVector2D::DistSquared(Seeker, InSeeker) > 20.0 * 20.0))
			{
				Corner = InCorner; Side = InSide; Scale = InScale; Seeker = InSeeker; bKnowsRelay = bInKnowsRelay; bHere = bInHere;
				Build(Ground, Relay);
			}
			Canvas->DrawItem(Item.GetValue());
		}

		void Build(const FJobMapGround& Ground, const FVector2D& Relay)
		{
			constexpr int32 N = FJobMapGround::N;
			const FPalette& P = Colors();
			const FVector2D Mid = Corner + FVector2D(Side * 0.5, Side * 0.5);
			const double Zoom = Side * 0.5 / FJobMapGround::Half;
			FTriBatch B(4096);

			TArray<float> Hidden;
			Hidden.SetNumUninitialized(N * N);
			for (int32 J = 0; J < N; ++J)
				for (int32 I = 0; I < N; ++I)
				{
					const FVector2D Spot = FJobMapGround::At(I, J);
					float Known = Ground.Familiar[J * N + I];
					if (bKnowsRelay) Known = FMath::Max(Known, 1.f - FMath::SmoothStep(1500.f, 2300.f, float(FVector2D::Distance(Spot, Relay))));
					if (bHere) Known = FMath::Max(Known, 1.f - FMath::SmoothStep(500.f, 950.f, float(FVector2D::Distance(Spot, Seeker))));
					Hidden[J * N + I] = 1.f - Known;
				}
			auto Fog = [&Hidden](int32 K) { return SRGB(9, 23, 26, 0.78f * Hidden[K]); };
			auto IsFull = [&Hidden](int32 K) { return FMath::Min(FMath::Min(Hidden[K], Hidden[K + 1]), FMath::Min(Hidden[K + N], Hidden[K + N + 1])) > 0.999f; };
			for (int32 J = 0; J + 1 < N; ++J)
				for (int32 I = 0; I + 1 < N;)
				{
					// Unbroken fog goes down in one strip, and clear ground needs nothing.
					int32 End = I + 1;
					if (IsFull(J * N + I)) while (End + 1 < N && IsFull(J * N + End)) ++End;
					const int32 From = J * N + I, To = J * N + End;
					B.AddQuad(Mid + FJobMapGround::At(I, J) * Zoom, Mid + FJobMapGround::At(End, J) * Zoom, Mid + FJobMapGround::At(End, J + 1) * Zoom, Mid + FJobMapGround::At(I, J + 1) * Zoom,
						Fog(From), Fog(To), Fog(To + N), Fog(From + N));
					I = End;
				}

			for (const bool bTop : { false, true })
				for (int32 K = 0; K < Ground.Road.Num(); ++K)
					B.AddStroke(Mid + Ground.Road[K] * Zoom, Mid + Ground.Road[(K + 1) % Ground.Road.Num()] * Zoom,
						(bTop ? 2.f : 4.4f) * Scale, bTop ? SRGB(224, 196, 142, 0.94f) : SRGB(24, 26, 18, 0.34f));

			// The ring stands at the edge of the walkable valley. North is the amber point.
			const float Ring = float(FJobMapGround::Edge * Zoom);
			B.AddArc(Mid, Ring, 0.f, 360.f, 96, FMath::Max(1.f, 1.2f * Scale), WithAlpha(P.Amber, 0.66f));
			B.AddArc(Mid, Ring + 3.6f * Scale, 0.f, 360.f, 96, 1.f, WithAlpha(P.Hairline, 0.7f));
			for (int32 K = 1; K < 24; ++K)
			{
				const float Turn = FMath::DegreesToRadians(K * 15.f);
				const FVector2D Out(FMath::Sin(Turn), -FMath::Cos(Turn));
				const float Long = K % 6 == 0 ? 5.f : K % 3 == 0 ? 3.6f : 2.2f;
				B.AddStroke(Mid + Out * Ring, Mid + Out * (Ring + Long * Scale), FMath::Max(1.f, 1.1f * Scale), K % 6 == 0 ? P.IvoryMuted : P.HairlineHi);
			}
			const FVector2D North = Mid + FVector2D(0.0, -Ring);
			B.AddTri(North + FVector2D(0.0, -3.0 * Scale), North + FVector2D(4.4 * Scale, 5.0 * Scale), North + FVector2D(-4.4 * Scale, 5.0 * Scale), P.AmberBright);

			// Ten metres, in the corner the ring leaves free.
			const FVector2D Foot = Corner + FVector2D(12.0 * Scale, Side - 12.0 * Scale);
			const double Long10 = 1000.0 * Zoom;
			const float Thin = FMath::Max(1.f, 1.3f * Scale);
			B.AddStroke(Foot, Foot + FVector2D(Long10, 0.0), Thin, P.IvorySoft);
			for (int32 K = 0; K < 3; ++K)
				B.AddStroke(Foot + FVector2D(Long10 * 0.5 * K, 0.0), Foot + FVector2D(Long10 * 0.5 * K, (K == 1 ? -2.6 : -4.4) * Scale), Thin, P.IvorySoft);

			// A quiet frame with brass corners.
			for (int32 K = 0; K < 4; ++K)
			{
				const FVector2D Along(K == 0 ? 1 : K == 2 ? -1 : 0, K == 1 ? 1 : K == 3 ? -1 : 0), Down(-Along.Y, Along.X);
				const FVector2D Tip = Mid - (Along + Down) * (Side * 0.5);
				B.AddStroke(Tip, Tip + Along * Side, 1.f, P.Hairline);
				B.AddStroke(Tip, Tip + Along * (13.0 * Scale), FMath::Max(1.f, 1.6f * Scale), P.Amber);
				B.AddStroke(Tip, Tip + Down * (13.0 * Scale), FMath::Max(1.f, 1.6f * Scale), P.Amber);
			}
			Item.Emplace(B.Tris, GWhiteTexture);
			// Fog uses per-vertex alpha. Opaque triangles would cover the relief and leave a stepped edge.
			Item->BlendMode = SE_BLEND_Translucent;
		}
	};

	enum class EJobMapIcon : uint8 { Camp, Relay, Gate, Giver, Cart, Target };

	struct FJobMapIcon
	{
		EJobMapIcon Kind = EJobMapIcon::Target;
		ECalJobSite Site = ECalJobSite::None;
		FString Say;
		FLinearColor Ink = FLinearColor::White;
		FVector2D True = FVector2D::ZeroVector; // where it is
		FVector2D At = FVector2D::ZeroVector;   // where it is drawn, moved only as far as it takes to clear the others
		FVector2D Lean = FVector2D::ZeroVector; // the way it would rather move
		float R = 0.f;
		TCHAR Mark = 0;
		bool bGoal = false, bMoves = false;
	};

	static void DrawJobMap(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxCharacter& Me, float X, float Y, float Side, float S, float Now)
	{
		static const FJobMapGround Ground;
		static FJobMapCover Cover;
		const FPalette& P = Colors();
		const UWorld* World = Me.GetWorld();
		const FCalProgress& Player = Me.Profile->Progress();
		const bool bKnowsRelay = CalyxJobUI::KnowsRelay(Player.Journal);
		const bool bHere = !Me.Hunt->IsInFoundry();
		const FVector2D MyXY(Me.GetActorLocation()), RelayXY(CalyxJobWorld::At(ECalJobSite::Relay, World));
		// North is up, as on the compass: -Y is north and +X is east.
		const FVector2D Mid(X + Side * 0.5f, Y + Side * 0.5f);
		const double Zoom = Side * 0.5 / FJobMapGround::Half;
		const double Ring = FJobMapGround::Edge * Zoom;
		auto Spot = [&](const FVector2D& XY) { return Mid + XY * Zoom; };

		B.AddRect(X, Y, Side, Side, P.Well);
		B.Flush(Text.Canvas);
		if (const FTexture* Paper = Ground.Painted ? Ground.Painted->GetResource() : nullptr)
		{
			FCanvasTileItem Tile(FVector2D(X, Y), Paper, FVector2D(Side, Side), FVector2D(0, 0), FVector2D(1, 1), FLinearColor::White);
			Tile.BlendMode = SE_BLEND_Translucent;
			Text.Canvas->DrawItem(Tile);
		}
		Cover.Draw(Text.Canvas, Ground, FVector2D(X, Y), Side, S, MyXY, RelayXY, bKnowsRelay, bHere);

		// ---- what to show, the most important first. The next step belongs to the place it happens at, so nothing is marked twice.
		const FCalJobDef* Shown = CalyxJobs::Find(Panel.ChosenId());
		const FCalJobLead Lead = Shown ? CalyxJobUI::LeadFor(Me, *Shown) : CalyxJobUI::Lead(Me);
		const bool bLead = Lead.Job && Lead.bHasPlace && bHere;
		bool bPlaced = false;
		TArray<FJobMapIcon, TInlineAllocator<8>> Icons;
		auto AddIcon = [&](EJobMapIcon Kind, ECalJobSite Site, const FString& Say, const FLinearColor& Ink, const FVector2D& XY, const FVector& LeadPlace, const FVector2D& Lean, float R)
		{
			FJobMapIcon& Icon = Icons.AddDefaulted_GetRef();
			Icon.Kind = Kind;
			Icon.Site = Site;
			Icon.bGoal = bLead && !bPlaced && FVector::DistSquared2D(Lead.Place, LeadPlace) < 25.0;
			bPlaced |= Icon.bGoal;
			Icon.Say = Say;
			Icon.Ink = Icon.bGoal ? P.AmberBright : Ink;
			Icon.True = Icon.At = Spot(XY);
			Icon.Lean = Lean;
			Icon.R = R * S;
			return Icons.Num() - 1;
		};
		AddIcon(EJobMapIcon::Camp, ECalJobSite::Camp, TEXT("Sunreach Camp"), P.Ivory, FVector2D((SunreachForgePosition() + SunreachStashPosition()) * 0.5),
			CalyxJobUI::Above(ECalJobSite::Camp, World), FVector2D(-0.3, -1), 10.f);
		AddIcon(EJobMapIcon::Relay, ECalJobSite::Relay, bKnowsRelay ? TEXT("Ford relay") : TEXT("Silent relay"), bKnowsRelay ? P.TealBright : P.IvorySoft, RelayXY,
			CalyxJobUI::Above(ECalJobSite::Relay, World), FVector2D(-0.4, 1), 10.f);
		const FVector Gate = CalyxPassage::ReachOutboundMarkerLocation();
		AddIcon(EJobMapIcon::Gate, ECalJobSite::None, TEXT("Foundry passage"), P.IvorySoft, FVector2D(Gate), Gate, FVector2D(1, -0.3), 8.5f);
		for (const ECalJobSite Giver : JobGivers)
			if (const TCHAR Mark = CalyxJobUI::MarkFor(Player, Giver))
			{
				const int32 Index = AddIcon(EJobMapIcon::Giver, Giver, CalyxJobUI::SiteName(Giver), P.IvorySoft, FVector2D(CalyxJobWorld::At(Giver, World)),
					CalyxJobUI::Above(Giver, World), Giver == ECalJobSite::Lodge ? FVector2D(-1, 0.3) : FVector2D(0.5, 1), 8.5f);
				Icons[Index].Mark = Mark;
			}
		const FTransform Cart = SampleRoadCart(World->GetGameState() ? World->GetGameState()->GetServerWorldTimeSeconds() : 0.0).Cart;
		const int32 CartIndex = AddIcon(EJobMapIcon::Cart, ECalJobSite::Cart, TEXT("Cart"), P.Amber, FVector2D(Cart.GetLocation()),
			CalyxJobUI::Above(ECalJobSite::Cart, World), FVector2D::ZeroVector, 6.f);
		Icons[CartIndex].bMoves = true;
		if (bLead && !bPlaced)
		{
			const int32 Index = AddIcon(EJobMapIcon::Target, ECalJobSite::None, Lead.Job->Title, P.AmberBright, FVector2D(Lead.Place), Lead.Place, FVector2D::ZeroVector, 6.f);
			Icons[Index].bMoves = true;
			Icons[Index].At = Icons[Index].True = Mid + (Icons[Index].True - Mid).GetClampedToMaxSize(Ring - 12.0 * S);
		}
		Icons.StableSort([](const FJobMapIcon& Left, const FJobMapIcon& Right) { return Left.bGoal && !Right.bGoal; });

		// ---- room for each. The player and moving things keep their exact place. The rest step clear of them, of each other and of the road.
		struct FRoom { FVector2D At; double R; };
		TArray<FRoom, TInlineAllocator<8>> Rooms;
		if (bHere) Rooms.Add({ Spot(MyXY), 8.0 * S });
		for (FJobMapIcon& Icon : Icons)
		{
			if (Icon.bMoves) continue;
			const double Need = Icon.R + (Icon.bGoal ? 6.0 : 0.0) * S;
			auto IsFree = [&](const FVector2D& Try)
			{
				if (FVector2D::Distance(Try, Mid) > Ring - Icon.R - 2.0 * S) return false;
				for (const FRoom& Room : Rooms) if (FVector2D::Distance(Try, Room.At) < Need + Room.R + 3.0 * S) return false;
				for (int32 K = 0; K < Ground.Road.Num(); K += 3) if (FVector2D::Distance(Try, Spot(Ground.Road[K])) < Icon.R + 5.0 * S) return false;
				return true;
			};
			const double Toward = FMath::Atan2(Icon.Lean.Y, Icon.Lean.X);
			bool bFound = IsFree(Icon.True);
			for (int32 Out = 1; Out <= 9 && !bFound; ++Out)
				for (int32 K = 0; K < 12 && !bFound; ++K)
				{
					const double Turn = Toward + ((K + 1) / 2) * (K % 2 ? 1.0 : -1.0) * UE_DOUBLE_PI / 6.0;
					const FVector2D Try = Icon.True + FVector2D(FMath::Cos(Turn), FMath::Sin(Turn)) * (Out * 5.0 * S);
					if (!IsFree(Try)) continue;
					Icon.At = Try;
					bFound = true;
				}
			Rooms.Add({ Icon.At, Need });
		}

		// ---- a pin and a thread back to the true place of anything that had to move
		for (const FJobMapIcon& Icon : Icons)
			if (FVector2D::Distance(Icon.At, Icon.True) > 2.5 * S)
			{
				B.AddBackedStroke(Icon.True, Icon.At, FMath::Max(1.f, 1.1f * S), P.IvorySoft, P.Shadow);
				B.AddDiamond(Icon.True, 3.4f * S, P.Shadow);
				B.AddDiamond(Icon.True, 2.2f * S, P.Ivory);
			}

		for (const FJobMapIcon& Icon : Icons)
		{
			const FVector2D& C = Icon.At;
			if (Icon.Kind == EJobMapIcon::Camp || Icon.Kind == EJobMapIcon::Relay || Icon.Kind == EJobMapIcon::Gate)
			{
				bool bFocus = false, bOver = false;
				if (Icon.Kind != EJobMapIcon::Gate) // the two places to travel to can be chosen here too
				{
					const int32 Id = int32(Icon.Site);
					const FVector2D Grip(13.f * S, 13.f * S);
					Panel.AddHit(FBox2D(C - Grip, C + Grip), ECalJobAct::Select, Id);
					const int32 Index = Panel.Buttons().IndexOfByPredicate([Id](const FCalJobButton& It) { return It.Id == Id; });
					bFocus = Index != INDEX_NONE && Index == Panel.FocusedButton();
					bOver = Panel.IsHovered(ECalJobAct::Select, Id);
				}
				const FLinearColor Rim = bFocus || bOver ? P.AmberBright : Icon.Kind == EJobMapIcon::Camp ? P.Amber : Icon.Kind == EJobMapIcon::Relay && bKnowsRelay ? P.Teal : P.IvoryMuted;
				const FLinearColor Face = bFocus ? SRGB(66, 48, 24) : SRGB(14, 34, 35);
				AddDisc(B, C, Icon.R + 1.6f * S, 28, P.Shadow, P.Shadow);
				AddDisc(B, C, Icon.R, 28, Face, Face);
				B.AddArc(C, Icon.R, 0.f, 360.f, 32, (bFocus ? 2.f : 1.3f) * S, Rim);
				if (Icon.Kind == EJobMapIcon::Camp) DrawCampMapGlyph(B, C, 5.6f * S, P.Ivory, P.AmberBright, FLinearColor::Transparent);
				else if (Icon.Kind == EJobMapIcon::Gate) DrawPortalGateGlyph(B, C, 4.9f * S, P.IvorySoft, P.Amber);
				else if (bKnowsRelay) B.AddDiamond(C, 4.8f * S, P.TealBright);
				else B.AddDiamondOutline(C, 4.8f * S, 1.3f * S, P.IvorySoft);
			}
			else if (Icon.Kind == EJobMapIcon::Cart)
			{
				const FVector2D Drive = FVector2D(Cart.GetUnitAxis(EAxis::X)).GetSafeNormal();
				B.AddBackedStroke(C, C + Drive * (9.5 * S), 1.8f * S, P.Amber, P.Shadow);
				B.AddRect(float(C.X) - 4.8f * S, float(C.Y) - 4.8f * S, 9.6f * S, 9.6f * S, P.Shadow);
				B.AddRect(float(C.X) - 3.3f * S, float(C.Y) - 3.3f * S, 6.6f * S, 6.6f * S, P.Amber);
			}
			else if (Icon.Kind == EJobMapIcon::Target)
			{
				B.AddDiamond(C, 6.f * S, P.Shadow);
				B.AddDiamond(C, 4.f * S, P.AmberBright);
			}
			if (Icon.bGoal) // a ring with four points, which nothing else on the map has
			{
				const float Around = Icon.R + (5.f + 0.8f * FMath::Sin(Now * 3.f)) * S;
				B.AddArc(C, Around, 0.f, 360.f, 36, 4.f * S, WithAlpha(P.Shadow, 0.6f));
				B.AddArc(C, Around, 0.f, 360.f, 36, 2.f * S, P.AmberBright);
				for (const FVector2D& Out : { FVector2D(1, 0), FVector2D(0, 1), FVector2D(-1, 0), FVector2D(0, -1) })
					B.AddStroke(C + Out * Around, C + Out * (Around + 4.f * S), 2.f * S, P.AmberBright);
			}
		}
		B.Flush(Text.Canvas);
		for (const FJobMapIcon& Icon : Icons)
			if (Icon.Mark) DrawJobMark(B, Text, Icon.Mark, Icon.At, Icon.R, 1.f);

		const ACalyxPlayerState* Self = Me.GetPlayerState<ACalyxPlayerState>();
		const AGameStateBase* Game = World->GetGameState();
		if (Self && Self->IsInParty() && Game)
			for (const TObjectPtr<APlayerState>& Each : Game->PlayerArray)
			{
				const ACalyxPlayerState* Friend = Cast<ACalyxPlayerState>(Each.Get());
				const APawn* Body = Friend && Friend != Self && Self->IsInSameParty(Friend) ? Friend->GetPawn() : nullptr;
				if (!Body || Body->GetActorLocation().Size2D() > FJobMapGround::Half) continue;
				const FVector2D FriendAt = Spot(FVector2D(Body->GetActorLocation()));
				B.AddDiamond(FriendAt, 5.4f * S, P.Shadow);
				B.AddDiamond(FriendAt, 3.8f * S, P.AllyCrest);
			}
		if (bHere) B.AddBearingDart(Spot(MyXY), FVector2D(Me.GetActorForwardVector()).GetSafeNormal(), 9.f * S, P.Ivory, P.Shadow);

		// ---- names, where they cover no symbol, no other name and not the compass. The next step is named first, then places, then the cart.
		TArray<FBox2D, TInlineAllocator<24>> Taken;
		for (const FJobMapIcon& Icon : Icons)
		{
			const double Reach = Icon.R + (Icon.bGoal ? 9.0 * S : 1.0);
			const FVector2D Grip(Reach, Reach);
			Taken.Add(FBox2D(Icon.At - Grip, Icon.At + Grip));
		}
		if (bHere) Taken.Add(FBox2D(Spot(MyXY) - FVector2D(8.0 * S, 8.0 * S), Spot(MyXY) + FVector2D(8.0 * S, 8.0 * S)));
		Taken.Add(FBox2D(Mid + FVector2D(-9.0 * S, -Side * 0.5), Mid + FVector2D(9.0 * S, 6.0 * S - Ring)));

		struct FTag { const FJobMapIcon* Icon; FVector2D At; };
		TArray<FTag, TInlineAllocator<8>> Tags;
		const float Pt = FMath::Max(9.2f * S, 8.f);
		for (const FJobMapIcon& Icon : Icons)
		{
			const FVector2D Size = Text.Measure(Icon.Say, Pt, EWeight::Bold);
			const double Gap = Icon.R + (Icon.bGoal ? 13.0 : Icon.Kind == EJobMapIcon::Cart ? 10.0 : 5.0) * S;
			const FVector2D Tries[] = {
				FVector2D(Gap, -Size.Y * 0.5), FVector2D(-Gap - Size.X, -Size.Y * 0.5), FVector2D(-Size.X * 0.5, -Gap - Size.Y), FVector2D(-Size.X * 0.5, Gap),
				FVector2D(-Icon.R, -Gap - Size.Y), FVector2D(Icon.R - Size.X, -Gap - Size.Y), FVector2D(-Icon.R, Gap), FVector2D(Icon.R - Size.X, Gap),
				FVector2D(-Size.X * 0.5, -Gap - Size.Y - 7.0 * S), FVector2D(-Size.X * 0.5, Gap + 7.0 * S) };
			for (const FVector2D& Try : Tries)
			{
				const FVector2D From = Icon.At + Try;
				const FBox2D Box(From - FVector2D(3.0 * S, 0.0), From + Size + FVector2D(3.0 * S, 0.0));
				if (Box.Min.X < X + 3.f * S || Box.Min.Y < Y + 3.f * S || Box.Max.X > X + Side - 3.f * S || Box.Max.Y > Y + Side - 3.f * S) continue;
				if (Taken.ContainsByPredicate([&Box](const FBox2D& Other) { return Other.Intersect(Box); })) continue;
				Taken.Add(Box);
				Tags.Add({ &Icon, From });
				B.AddRect(float(Box.Min.X), float(Box.Min.Y), float(Box.Max.X - Box.Min.X), float(Box.Max.Y - Box.Min.Y), SRGB(9, 17, 18, 0.6f));
				break;
			}
		}
		B.Flush(Text.Canvas);
		for (const FTag& Tag : Tags) Text.Draw(Tag.Icon->Say, float(Tag.At.X), float(Tag.At.Y), Pt, Tag.Icon->Ink, EWeight::Bold, 0.f, 0.f, 0.f, 0.9f);

		const float Rose = float(Ring) + 11.f * S;
		Text.Draw(TEXT("N"), float(Mid.X), float(Mid.Y) - Rose, 9.f * S, P.AmberBright, EWeight::Bold, 0.5f, 0.5f);
		Text.Draw(TEXT("E"), float(Mid.X) + Rose, float(Mid.Y), 7.f * S, P.IvoryMuted, EWeight::Bold, 0.5f, 0.5f);
		Text.Draw(TEXT("S"), float(Mid.X), float(Mid.Y) + Rose, 7.f * S, P.IvoryMuted, EWeight::Bold, 0.5f, 0.5f);
		Text.Draw(TEXT("W"), float(Mid.X) - Rose, float(Mid.Y), 7.f * S, P.IvoryMuted, EWeight::Bold, 0.5f, 0.5f);
		Text.Draw(TEXT("10 m"), X + 12.f * S, Y + Side - 18.f * S, 8.f * S, P.IvorySoft, EWeight::Regular, 0.f, 1.f);
	}

	// ------------------------------------------------------------------ the panel

	static void DrawWorkshop(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxController& PC, const ACalyxCharacter& Me,
		const FHudState& State, const FString& Reply, float X, float Y, float W, float H, float S);

	static void DrawJobPanel(FTriBatch& B, const FTextDrawer& Text, const ACalyxController& PC, const ACalyxCharacter& Me, const FHudState& State,
		float ViewW, float ViewH, float UserScale, float Now)
	{
		FCalyxJobPanel& Panel = *PC.Jobs;
		const FPalette& P = Colors();
		const ECalJobView View = Panel.Current();
		const bool bGiver = View == ECalJobView::Giver, bMap = View == ECalJobView::Map, bCraft = View == ECalJobView::Workshop;
		const float S = FMath::Clamp(FMath::Min(ViewW / 1600.f, ViewH / 900.f) * 1.12f, 0.86f, 2.2f);
		float Scale = FMath::Min(S * UserScale, FMath::Min(ViewW / 980.f, ViewH / 560.f));
		Panel.Rebuild(Me);
		Panel.BeginHits();
		const FString Reply = Panel.Reply(PC);
		const FCalJobDef* Job = CalyxJobs::Find(Panel.ChosenId());

		// The map has a fixed size. The journal keeps the map's width and top edge, so the tabs stay put, and is only as tall as it needs to be.
		// An offer is a narrow panel on the right, clear of the player and whoever they are talking to.
		float W = 940.f * Scale, H = 520.f * Scale, RowsH = 0.f;
		float X = (ViewW - W) * 0.5f, Y = (ViewH - H) * 0.5f;
		TArray<FString, TInlineAllocator<8>> ReplyLines;
		const bool bRows = bGiver && Panel.Rows().Num() > 1;
		if (bGiver)
		{
			Scale = FMath::Min(Scale, ViewW * 0.4f / 400.f);
			const float Room = ViewH - 32.f;
			for (int32 Pass = 0; Pass < 4; ++Pass)
			{
				W = 400.f * Scale;
				RowsH = bRows ? 42.f * Scale * FMath::Min(3, Panel.Rows().Num()) + 8.f * Scale : 0.f;
				const float Inner = W - 44.f * Scale;
				ReplyLines = WrapJobText(Text, Reply, 10.6f * Scale, EWeight::Regular, Inner);
				const float JobH = Job ? DrawJobDetails(B, Text, Me, *Job, true, !bRows, false, 0.f, 0.f, Inner, Scale, false) : 24.f * Scale;
				H = (60.f + 17.f * FMath::Max(1, ReplyLines.Num()) + 56.f) * Scale + RowsH + JobH;
				if (H <= Room || Pass == 3) break;
				Scale *= 0.99f * Room / H; // an unusually long job
			}
			// On a very wide screen it stays near the middle, where the conversation is.
			X = (ViewW + FMath::Min(ViewW, ViewH * 16.f / 9.f)) * 0.5f - W - 24.f * Scale;
			Y = FMath::Max(16.f, FMath::Min(ViewH * 0.22f, ViewH - 16.f - H));
		}
		else if (!bMap && !bCraft)
		{
			const float Inner = W - (44.f + 302.f) * Scale;
			ReplyLines = WrapJobText(Text, Reply, 10.6f * Scale, EWeight::Regular, Inner);
			// Room for the abandon question is always there, so asking it moves nothing.
			const float JobH = Job ? DrawJobDetails(B, Text, Me, *Job, false, true, true, 0.f, 0.f, Inner, Scale, false) : 24.f * Scale;
			H = FMath::Min(H, FMath::Max(5.f * 42.f * Scale, JobH) + (60.f + 17.f * FMath::Max(1, ReplyLines.Num()) + 56.f) * Scale);
		}
		const float Pad = 22.f * Scale;
		if (bGiver)
		{
			const FLinearColor Shade = SRGB(4, 8, 9, 0.34f);
			const float Fade = 150.f * Scale;
			B.AddRect(0, 0, ViewW, ViewH, SRGB(4, 8, 9, 0.08f));
			B.AddRectGradH(X - Fade, 0, Fade, ViewH, WithAlpha(Shade, 0.f), Shade);
			B.AddRect(X, 0, ViewW - X, ViewH, Shade);
		}
		else B.AddRect(0, 0, ViewW, ViewH, SRGB(4, 8, 9, 0.38f));
		B.AddChamferPanel(X, Y, W, H, 6.f * Scale, 14.f * Scale, 14.f * Scale, 6.f * Scale,
			SRGB(9, 17, 18, 0.97f), SRGB(12, 23, 24, 0.95f), P.HairlineHi, FMath::Max(1.f, 1.2f * Scale));
		B.AddRect(X + 12.f * Scale, Y, 44.f * Scale, FMath::Max(2.f, 2.4f * Scale), P.AmberBright);
		B.AddRect(X + Pad, Y + 46.f * Scale, W - Pad * 2.f, 1.f, P.Hairline);
		B.Flush(Text.Canvas);

		// Header: the giver's name, or the tabs with their keys. Close is always top right.
		const float HeadY = Y + 25.f * Scale;
		if (bGiver)
		{
			const bool bNell = Panel.Giver() == ECalJobSite::Mechanic;
			const float NameW = float(Text.Draw(bNell ? TEXT("Nell") : CalyxJobUI::SiteName(Panel.Giver()), X + Pad, HeadY, 14.f * Scale,
				P.AmberBright, EWeight::Bold, 0.f, 0.5f, 0.4f * Scale).X);
			if (bNell) Text.Draw(TEXT("Forge mechanic"), X + Pad + NameW + 9.f * Scale, HeadY + Scale, 10.4f * Scale, P.IvoryMuted, EWeight::Regular, 0.f, 0.5f);
		}
		else
		{
			float TabX = X + Pad;
			auto Tab = [&](const TCHAR* Label, ECalBind Bind, ECalJobAct Act, bool bOn)
			{
				const float From = TabX;
				TabX += DrawKeycap(B, Text, State.Keys.Get(Bind), TabX, HeadY, Scale, bOn ? P.AmberBright : P.HairlineHi, P.Ivory) + 8.f * Scale;
				const bool bOver = Panel.IsHovered(Act, 0);
				TabX += float(Text.Draw(Label, TabX, HeadY, 13.f * Scale, bOn ? P.Ivory : bOver ? P.AmberBright : P.IvoryMuted, EWeight::Bold, 0.f, 0.5f, 0.3f * Scale).X);
				if (bOn) B.AddRect(From, Y + 44.f * Scale, TabX - From, 2.4f * Scale, P.AmberBright);
				else Panel.AddHit(FBox2D(FVector2D(From, Y + 8.f * Scale), FVector2D(TabX, Y + 44.f * Scale)), Act, 0);
				TabX += 26.f * Scale;
			};
			Tab(TEXT("Jobs"), ECalBind::Journal, ECalJobAct::Journal, !bMap && !bCraft);
			Tab(TEXT("Map"), ECalBind::Map, ECalJobAct::Map, bMap);
			Tab(TEXT("Workshop"), ECalBind::Workshop, ECalJobAct::Workshop, bCraft);
			B.Flush(Text.Canvas);
		}
		const float CloseW = float(Text.Measure(TEXT("Close"), 10.4f * Scale).X);
		const float EscW = MeasureKeycapWidth(Text, TEXT("Esc"), Scale);
		const float CloseX = X + W - Pad - CloseW - EscW - 7.f * Scale;
		DrawKeycap(B, Text, TEXT("Esc"), CloseX, HeadY, Scale, P.HairlineHi, P.Ivory);
		Text.Draw(TEXT("Close"), X + W - Pad, HeadY, 10.4f * Scale, Panel.IsHovered(ECalJobAct::Close, 0) ? P.AmberBright : P.IvorySoft, EWeight::Regular, 1.f, 0.5f);
		Panel.AddHit(FBox2D(FVector2D(CloseX, Y + 8.f * Scale), FVector2D(X + W - Pad, Y + 42.f * Scale)), ECalJobAct::Close, 0);

		const float Top = Y + 60.f * Scale, Foot = Y + H - 50.f * Scale;
		if (bCraft)
		{
			DrawWorkshop(B, Text, Panel, PC, Me, State, Reply, X + Pad, Top, W - Pad * 2.f, H - 78.f * Scale, Scale);
			return;
		}
		if (bMap)
		{
			const float Side = H - 76.f * Scale, SideX = X + Pad + Side + 24.f * Scale, SideW = X + W - Pad - SideX;
			DrawJobMap(B, Text, Panel, Me, X + Pad, Top, Side, Scale, Now);
			const bool bHere = !Me.Hunt->IsInFoundry();
			const bool bKnowsRelay = CalyxJobUI::KnowsRelay(Me.Profile->Progress().Journal);
			Text.Draw(TEXT("Travel to"), SideX, Top, 11.f * Scale, P.Amber, EWeight::Bold);
			float RowY = Top + 24.f * Scale;
			for (int32 I = 0; I < Panel.Buttons().Num(); ++I, RowY += 58.f * Scale)
			{
				const FCalJobButton& Button = Panel.Buttons()[I];
				const bool bLocked = Button.Id == int32(ECalJobSite::Relay) && !bKnowsRelay;
				DrawJobButton(B, Text, Panel, I, SideX, RowY, SideW, 50.f * Scale, Scale,
					bLocked ? TEXT("Visit the relay at the ford to unlock") : !bHere ? TEXT("Return to the Reach first") : Button.bEnabled ? TEXT("Travel now") : TEXT("You are here"));
			}
			for (const FString& Line : WrapJobText(Text, Reply.IsEmpty() ? FString(TEXT("You can travel when no machine is after you.")) : Reply, 10.4f * Scale, EWeight::Regular, SideW))
			{
				Text.Draw(Line, SideX, RowY + 4.f * Scale, 10.4f * Scale, Reply.IsEmpty() ? P.IvoryMuted : P.AmberBright);
				RowY += 17.f * Scale;
			}
			const FCalJobLead Lead = Job ? CalyxJobUI::LeadFor(Me, *Job) : CalyxJobUI::Lead(Me);
			if (Lead.Job)
			{
				RowY += 24.f * Scale;
				Text.Draw(TEXT("Job"), SideX, RowY, 11.f * Scale, P.Amber, EWeight::Bold);
				Text.Draw(FitTextToWidth(Text, Lead.Job->Title, 12.f * Scale, EWeight::Bold, 0.f, SideW), SideX, RowY + 20.f * Scale, 12.f * Scale, P.Ivory, EWeight::Bold);
				FString Step = Lead.Job->Goals.IsValidIndex(Lead.Goal) ? Lead.Job->Goals[Lead.Goal].Label : FString(JobGiverLine(Lead.Job->Giver));
				if (Lead.bHasPlace && bHere) Step += TEXT("  \u00B7  ") + JobMetres(Me.GetActorLocation(), Lead.Place);
				float StepY = RowY + 41.f * Scale;
				for (const FString& Line : WrapJobText(Text, Step, 10.8f * Scale, EWeight::Regular, SideW))
				{
					Text.Draw(Line, SideX, StepY, 10.8f * Scale, P.IvorySoft);
					StepY += 18.f * Scale;
				}
			}
			return;
		}

		float BodyX = X + Pad, BodyY = Top;
		if (bGiver)
		{
			if (RowsH > 0.f) DrawJobRows(B, Text, Panel, Me, BodyX, Top, W - Pad * 2.f, RowsH, Scale);
			BodyY += RowsH;
		}
		else
		{
			const float ListW = 270.f * Scale;
			DrawJobRows(B, Text, Panel, Me, BodyX, Top, ListW, H - 82.f * Scale, Scale);
			B.AddRect(BodyX + ListW + 14.f * Scale, Top, 1.f, H - 82.f * Scale, P.Hairline);
			B.Flush(Text.Canvas);
			BodyX += ListW + 32.f * Scale;
		}
		const float BodyW = X + W - Pad - BodyX;
		if (Job) DrawJobDetails(B, Text, Me, *Job, bGiver, !bRows, Panel.IsAsking(), BodyX, BodyY, BodyW, Scale, true);
		else Text.Draw(bGiver ? TEXT("No work right now.") : TEXT("No jobs yet."), BodyX, BodyY, 12.f * Scale, P.IvorySoft);
		for (int32 I = 0; I < ReplyLines.Num(); ++I)
			Text.Draw(ReplyLines[I], BodyX, Foot - (3.f + 17.f * (ReplyLines.Num() - I)) * Scale, 10.6f * Scale, P.AmberBright);
		DrawJobButtonRow(B, Text, Panel, BodyX, Foot, Scale);
	}
