// Jobs on the HUD: the tracker, the marks over people and boards, the F prompt, and the offer, journal and map panel.
// Included inside namespace CalyxHuntHUD (HuntHUD.cpp) after HuntWayfinding.inl. What F, J and M do lives in CalyxJobPanel.cpp.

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
		return Giver == ECalJobSite::Lodge ? TEXT("Read the board by the camp stash") : TEXT("Talk to the mechanic at the forge");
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
			Act = Site == ECalJobSite::Mechanic ? TEXT("Talk to the mechanic") : TEXT("Read the Lodge board");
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
				? (Job.Giver == ECalJobSite::Lodge ? TEXT("Hand in at the Lodge board") : TEXT("Return to the mechanic"))
				: JobGiverLine(Job.Giver);
			Line.Place = Lead.Place;
			Line.bPlace = Lead.bHasPlace;
		}
		if (bInFoundry && !Lead.bHasPlace)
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

	static void DrawJobDetails(FTriBatch& B, const FTextDrawer& Text, const ACalyxCharacter& Me, const FCalJobDef& Job, bool bAsking, float X, float Y, float W, float S)
	{
		const FPalette& P = Colors();
		const FCalProgress& Player = Me.Profile->Progress();
		const ECalJobShelf Shelf = CalyxJobUI::Shelf(Player, Job);
		const FCalJobRun* Run = CalyxJobs::Run(Player.Journal, Job.Id);
		Text.Draw(Job.Title, X, Y, 17.f * S, P.Ivory, EWeight::Bold, 0.f, 0.f, 0.2f * S);
		Y += 28.f * S;
		FString From = CalyxJobUI::SiteName(Job.Giver);
		if (Job.bRepeatable) From += TEXT("  \u00B7  Repeatable");
		if (Run && Run->Completions > 0) From += FString::Printf(TEXT("  \u00B7  Done %d\u00D7"), Run->Completions);
		Text.Draw(From, X, Y, 9.8f * S, P.Amber, EWeight::Bold, 0.f, 0.f, 0.2f * S);
		Y += 24.f * S;
		for (const FString& Line : WrapJobText(Text, Shelf == ECalJobShelf::Ready ? Job.ReturnLine : Job.Offer, 11.4f * S, EWeight::Regular, W))
		{
			Text.Draw(Line, X, Y, 11.4f * S, P.IvorySoft);
			Y += 19.f * S;
		}
		Y += 10.f * S;
		for (int32 I = 0; I < Job.Goals.Num(); ++I)
		{
			const int32 Have = Shelf == ECalJobShelf::Done ? Job.Goals[I].Need : Shelf == ECalJobShelf::Offered ? 0 : CalyxJobUI::Count(Player.Journal, Job, I);
			const bool bDone = Have >= Job.Goals[I].Need;
			const FVector2D Bullet(X + 6.f * S, Y + 9.f * S);
			if (bDone) B.AddDiamond(Bullet, 4.4f * S, P.TealBright);
			else B.AddDiamondOutline(Bullet, 4.4f * S, FMath::Max(1.f, 1.2f * S), P.AmberBright);
			B.Flush(Text.Canvas);
			const FString Say = Job.Goals[I].Need > 1 ? FString::Printf(TEXT("%s  %d/%d"), *Job.Goals[I].Label, Have, Job.Goals[I].Need) : Job.Goals[I].Label;
			Text.Draw(FitTextToWidth(Text, Say, 11.4f * S, EWeight::Regular, 0.f, W - 20.f * S), X + 19.f * S, Y + 9.f * S, 11.4f * S,
				bDone ? P.IvoryMuted : P.Ivory, EWeight::Regular, 0.f, 0.5f);
			Y += 22.f * S;
		}
		Y += 8.f * S;
		const FString Reward = JobReward(Job);
		if (!Reward.IsEmpty() && Shelf != ECalJobShelf::Done)
		{
			const float LabelW = float(Text.Draw(TEXT("Reward"), X, Y, 10.4f * S, P.IvoryMuted).X);
			Text.Draw(Reward, X + LabelW + 10.f * S, Y, 10.8f * S, P.AmberBright, EWeight::Bold);
			Y += 24.f * S;
		}
		if (bAsking) Text.Draw(TEXT("Abandon this job? You will lose its progress."), X, Y, 11.4f * S, P.EmberBright, EWeight::Bold);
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
		static constexpr int32 N = 61;
		static constexpr float Half = 5200.f;
		TArray<FVector2D> Road;
		TArray<FLinearColor> Tint; // alpha is the edge of the valley
		TArray<float> Familiar;    // near the camp or the road, so known from the start

		static FVector2D At(int32 I, int32 J) { return FVector2D((2.f * I / (N - 1) - 1.f) * Half, (2.f * J / (N - 1) - 1.f) * Half); }

		FJobMapGround()
		{
			constexpr int32 Steps = 120;
			for (int32 K = 0; K < Steps; ++K) Road.Add(FVector2D(SampleRoadCart(RoadCartRoute::Period() * K / Steps).Cart.GetLocation()));
			const FVector2D Camp((SunreachForgePosition() + SunreachStashPosition()) * 0.5);
			for (int32 J = 0; J < N; ++J)
				for (int32 I = 0; I < N; ++I)
				{
					const FVector2D XY = At(I, J);
					const float Z = ReachTraversal::SurfaceZ(XY);
					const float Slope = ReachTraversal::SurfaceZ(XY + FVector2D(90, 90)) - ReachTraversal::SurfaceZ(XY - FVector2D(90, 90));
					FLinearColor Ink = FMath::Lerp(SRGB(38, 62, 46), SRGB(122, 116, 82), FMath::Clamp((Z + 80.f) / 420.f, 0.f, 1.f));
					Ink *= FMath::Clamp(1.f + Slope / 260.f, 0.6f, 1.45f);
					if (Z < -95.f) Ink = SRGB(30, 92, 100); // the creek's water level
					Ink.A = 1.f - FMath::SmoothStep(ReachTraversal::Rim - 150.f, ReachTraversal::Rim + 250.f, float(XY.Size()));
					Tint.Add(Ink);
					double Near = FVector2D::Distance(XY, Camp) - 1100.0;
					for (const FVector2D& Bend : Road) Near = FMath::Min(Near, FVector2D::Distance(XY, Bend));
					Familiar.Add(1.f - FMath::SmoothStep(650.f, 1250.f, float(Near)));
				}
		}
	};

	static void DrawJobMap(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxCharacter& Me, float X, float Y, float Side, float S, float Now)
	{
		static const FJobMapGround Ground;
		constexpr int32 N = FJobMapGround::N;
		const FPalette& P = Colors();
		const UWorld* World = Me.GetWorld();
		const FCalProgress& Player = Me.Profile->Progress();
		const bool bKnowsRelay = CalyxJobUI::KnowsRelay(Player.Journal);
		const bool bHere = !Me.Hunt->IsInFoundry();
		const FVector MyPlace = Me.GetActorLocation();
		const FVector2D MyXY(MyPlace), RelayXY(CalyxJobWorld::At(ECalJobSite::Relay, World));
		// North is up, as on the compass: -Y is north and +X is east.
		const FVector2D Mid(X + Side * 0.5f, Y + Side * 0.5f);
		const double Zoom = Side * 0.5 / FJobMapGround::Half;
		auto Spot = [&](const FVector2D& XY) { return Mid + XY * Zoom; };

		B.AddRect(X, Y, Side, Side, P.Well);
		TArray<FLinearColor> Ink;
		Ink.SetNumUninitialized(N * N);
		for (int32 J = 0; J < N; ++J)
			for (int32 I = 0; I < N; ++I)
			{
				const int32 K = J * N + I;
				const FVector2D XY = FJobMapGround::At(I, J);
				float Known = Ground.Familiar[K];
				if (bKnowsRelay) Known = FMath::Max(Known, 1.f - FMath::SmoothStep(1500.f, 2300.f, float(FVector2D::Distance(XY, RelayXY))));
				if (bHere) Known = FMath::Max(Known, 1.f - FMath::SmoothStep(500.f, 950.f, float(FVector2D::Distance(XY, MyXY))));
				const FLinearColor& Full = Ground.Tint[K];
				const float Grey = Full.GetLuminance();
				Ink[K] = FMath::Lerp(FLinearColor(Grey * 0.32f, Grey * 0.36f, Grey * 0.38f), Full, Known);
				Ink[K].A = Full.A * FMath::Lerp(0.55f, 1.f, Known);
			}
		for (int32 J = 0; J + 1 < N; ++J)
			for (int32 I = 0; I + 1 < N; ++I)
			{
				const int32 K = J * N + I;
				B.AddQuad(Spot(FJobMapGround::At(I, J)), Spot(FJobMapGround::At(I + 1, J)), Spot(FJobMapGround::At(I + 1, J + 1)), Spot(FJobMapGround::At(I, J + 1)),
					Ink[K], Ink[K + 1], Ink[K + N + 1], Ink[K + N]);
			}
		for (int32 K = 0; K < Ground.Road.Num(); ++K)
			B.AddStroke(Spot(Ground.Road[K]), Spot(Ground.Road[(K + 1) % Ground.Road.Num()]), 2.4f * S, SRGB(206, 178, 128, 0.72f));

		// Names are written last and only where they fit. Important ones come first.
		struct FName2D { FString Say; FVector2D At; FLinearColor Ink; };
		TArray<FName2D, TInlineAllocator<12>> Names;
		auto Name = [&](const FString& Say, const FVector2D& At, const FLinearColor& Color) { Names.Add({ Say, At, Color }); };
		auto Node = [&](ECalJobSite Site, const FVector2D& At)
		{
			const FVector2D Grip(13.f * S, 13.f * S);
			Panel.AddHit(FBox2D(At - Grip, At + Grip), ECalJobAct::Select, int32(Site));
			const int32 Index = Panel.Buttons().IndexOfByPredicate([Site](const FCalJobButton& It) { return It.Id == int32(Site); });
			if (Index != INDEX_NONE && Index == Panel.FocusedButton()) B.AddArc(At, 11.f * S, 0.f, 360.f, 28, 1.6f * S, P.AmberBright);
		};

		const FCalJobDef* Shown = CalyxJobs::Find(Panel.ChosenId());
		const FCalJobLead Lead = Shown ? CalyxJobUI::LeadFor(Me, *Shown) : CalyxJobUI::Lead(Me);
		if (Lead.bHasPlace && bHere)
		{
			const FVector2D At = Spot(FVector2D(Lead.Place));
			B.AddArc(At, (12.f + 2.f * FMath::Sin(Now * 3.f)) * S, 0.f, 360.f, 28, 2.2f * S, P.AmberBright);
			Name(Lead.Job->Title, At, P.AmberBright);
		}

		const FVector2D CampAt = Spot(FVector2D((SunreachForgePosition() + SunreachStashPosition()) * 0.5));
		Node(ECalJobSite::Camp, CampAt);
		DrawCampMapGlyph(B, CampAt, 7.f * S, P.Ivory, P.AmberBright, P.Shadow);
		Name(TEXT("Sunreach Camp"), CampAt, P.Ivory);

		const FVector2D RelayAt = Spot(RelayXY);
		Node(ECalJobSite::Relay, RelayAt);
		B.AddDiamond(RelayAt, 7.f * S, P.Shadow);
		if (bKnowsRelay) B.AddDiamond(RelayAt, 5.2f * S, P.TealBright);
		else B.AddDiamondOutline(RelayAt, 5.2f * S, 1.3f * S, P.IvorySoft);
		Name(bKnowsRelay ? TEXT("Ford relay") : TEXT("Silent relay"), RelayAt, bKnowsRelay ? P.TealBright : P.IvorySoft);

		const FVector2D GateAt = Spot(FVector2D(CalyxPassage::ReachOutboundMarkerLocation()));
		DrawPortalGateGlyph(B, GateAt, 6.f * S, P.IvorySoft, P.Amber);
		Name(TEXT("Foundry passage"), GateAt, P.IvorySoft);

		const FTransform Cart = SampleRoadCart(World->GetGameState() ? World->GetGameState()->GetServerWorldTimeSeconds() : 0.0).Cart;
		const FVector2D CartAt = Spot(FVector2D(Cart.GetLocation()));
		B.AddRect(float(CartAt.X) - 4.6f * S, float(CartAt.Y) - 4.6f * S, 9.2f * S, 9.2f * S, P.Shadow);
		B.AddRect(float(CartAt.X) - 3.2f * S, float(CartAt.Y) - 3.2f * S, 6.4f * S, 6.4f * S, P.Amber);
		const FVector2D Drive = FVector2D(Cart.GetUnitAxis(EAxis::X)).GetSafeNormal();
		B.AddStroke(CartAt + Drive * (5.0 * S), CartAt + Drive * (10.0 * S), 1.8f * S, P.Amber);
		Name(TEXT("Cart"), CartAt, P.Amber);

		const ACalyxPlayerState* Self = Me.GetPlayerState<ACalyxPlayerState>();
		const AGameStateBase* Game = World->GetGameState();
		if (Self && Self->IsInParty() && Game)
			for (const TObjectPtr<APlayerState>& Each : Game->PlayerArray)
			{
				const ACalyxPlayerState* Friend = Cast<ACalyxPlayerState>(Each.Get());
				const APawn* Body = Friend && Friend != Self && Self->IsInSameParty(Friend) ? Friend->GetPawn() : nullptr;
				if (!Body || Body->GetActorLocation().Size2D() > FJobMapGround::Half) continue;
				B.AddDiamond(Spot(FVector2D(Body->GetActorLocation())), 5.f * S, P.Shadow);
				B.AddDiamond(Spot(FVector2D(Body->GetActorLocation())), 3.6f * S, P.AllyCrest);
			}
		if (bHere) B.AddBearingDart(Spot(MyXY), FVector2D(Me.GetActorForwardVector()).GetSafeNormal(), 9.f * S, P.Ivory, P.Shadow);
		B.Flush(Text.Canvas);

		for (const ECalJobSite Site : JobGivers)
			if (const TCHAR Mark = CalyxJobUI::MarkFor(Player, Site))
				DrawJobMark(B, Text, Mark, Spot(FVector2D(CalyxJobWorld::At(Site, World))), 8.f * S, 1.f);

		TArray<FBox2D, TInlineAllocator<12>> Taken;
		const float Pt = 9.8f * S;
		for (const FName2D& Each : Names)
		{
			const FVector2D Size = Text.Measure(Each.Say, Pt, EWeight::Bold);
			const FVector2D Tries[] = { FVector2D(-Size.X * 0.5, 13.0 * S), FVector2D(-Size.X * 0.5, -13.0 * S - Size.Y), FVector2D(15.0 * S, -Size.Y * 0.5), FVector2D(-15.0 * S - Size.X, -Size.Y * 0.5) };
			for (const FVector2D& Try : Tries)
			{
				const FBox2D Box(Each.At + Try, Each.At + Try + Size);
				if (Box.Min.X < X || Box.Min.Y < Y || Box.Max.X > X + Side || Box.Max.Y > Y + Side) continue;
				if (Taken.ContainsByPredicate([&Box](const FBox2D& Other) { return Other.Intersect(Box); })) continue;
				Taken.Add(Box);
				Text.Draw(Each.Say, float(Box.Min.X), float(Box.Min.Y), Pt, Each.Ink, EWeight::Bold, 0.f, 0.f, 0.f, 1.f);
				break;
			}
		}
		Text.Draw(TEXT("N"), float(Mid.X), Y + 8.f * S, 10.f * S, P.AmberBright, EWeight::Bold, 0.5f, 0.f);
	}

	// ------------------------------------------------------------------ the panel

	static void DrawJobPanel(FTriBatch& B, const FTextDrawer& Text, const ACalyxController& PC, const ACalyxCharacter& Me, const FHudState& State,
		float ViewW, float ViewH, float UserScale, float Now)
	{
		FCalyxJobPanel& Panel = *PC.Jobs;
		const FPalette& P = Colors();
		const ECalJobView View = Panel.Current();
		const bool bGiver = View == ECalJobView::Giver, bMap = View == ECalJobView::Map;
		const float S = FMath::Clamp(FMath::Min(ViewW / 1600.f, ViewH / 900.f) * 1.12f, 0.86f, 2.2f);
		const float Scale = FMath::Min(S * UserScale, FMath::Min(ViewW / 980.f, ViewH / 560.f));
		Panel.Rebuild(Me);
		Panel.BeginHits();

		const float W = (bGiver ? 560.f : 940.f) * Scale;
		const float RowsH = bGiver && Panel.Rows().Num() > 1 ? 42.f * Scale * FMath::Min(3, Panel.Rows().Num()) + 8.f * Scale : 0.f;
		const float H = bGiver ? FMath::Min(352.f * Scale + RowsH, ViewH - 16.f) : 520.f * Scale;
		const float X = (ViewW - W) * 0.5f, Y = (ViewH - H) * 0.5f, Pad = 22.f * Scale;
		B.AddRect(0, 0, ViewW, ViewH, SRGB(4, 8, 9, 0.38f));
		B.AddChamferPanel(X, Y, W, H, 6.f * Scale, 14.f * Scale, 14.f * Scale, 6.f * Scale,
			SRGB(9, 17, 18, 0.97f), SRGB(12, 23, 24, 0.95f), P.HairlineHi, FMath::Max(1.f, 1.2f * Scale));
		B.AddRect(X + 12.f * Scale, Y, 44.f * Scale, FMath::Max(2.f, 2.4f * Scale), P.AmberBright);
		B.AddRect(X + Pad, Y + 46.f * Scale, W - Pad * 2.f, 1.f, P.Hairline);
		B.Flush(Text.Canvas);

		// Header: the giver's name, or the two tabs with their keys. Close is always top right.
		const float HeadY = Y + 25.f * Scale;
		if (bGiver) Text.Draw(CalyxJobUI::SiteName(Panel.Giver()), X + Pad, HeadY, 13.f * Scale, P.AmberBright, EWeight::Bold, 0.f, 0.5f, 0.4f * Scale);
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
			Tab(TEXT("Jobs"), ECalBind::Journal, ECalJobAct::Journal, !bMap);
			Tab(TEXT("Map"), ECalBind::Map, ECalJobAct::Map, bMap);
			B.Flush(Text.Canvas);
		}
		const float CloseW = float(Text.Measure(TEXT("Close"), 10.4f * Scale).X);
		const float EscW = MeasureKeycapWidth(Text, TEXT("Esc"), Scale);
		const float CloseX = X + W - Pad - CloseW - EscW - 7.f * Scale;
		DrawKeycap(B, Text, TEXT("Esc"), CloseX, HeadY, Scale, P.HairlineHi, P.Ivory);
		Text.Draw(TEXT("Close"), X + W - Pad, HeadY, 10.4f * Scale, Panel.IsHovered(ECalJobAct::Close, 0) ? P.AmberBright : P.IvorySoft, EWeight::Regular, 1.f, 0.5f);
		Panel.AddHit(FBox2D(FVector2D(CloseX, Y + 8.f * Scale), FVector2D(X + W - Pad, Y + 42.f * Scale)), ECalJobAct::Close, 0);

		const float Top = Y + 60.f * Scale, Foot = Y + H - 50.f * Scale;
		const FString Reply = Panel.Reply(PC);
		const FCalJobDef* Job = CalyxJobs::Find(Panel.ChosenId());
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
			if (RowsH > 0.f) DrawJobRows(B, Text, Panel, Me, BodyX, Top, W - Pad * 2.f, RowsH - 8.f * Scale, Scale);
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
		if (Job) DrawJobDetails(B, Text, Me, *Job, Panel.IsAsking(), BodyX, BodyY, BodyW, Scale);
		else Text.Draw(bGiver ? TEXT("No work right now.") : TEXT("No jobs yet."), BodyX, BodyY, 12.f * Scale, P.IvorySoft);
		if (!Reply.IsEmpty()) Text.Draw(FitTextToWidth(Text, Reply, 10.6f * Scale, EWeight::Regular, 0.f, BodyW), BodyX, Foot - 20.f * Scale, 10.6f * Scale, P.AmberBright);
		DrawJobButtonRow(B, Text, Panel, BodyX, Foot, Scale);
	}
