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

	/** What it would pay this Seeker now. An old job pays less. */
	static int32 JobExperience(const FCalJobDef& Job, const FCalProgress& Player)
	{
		return CalyxExperience::Job(Job, CalyxGear::Level(Player.XP)).Amount;
	}

	static FString JobReward(const FCalJobDef& Job, const FCalProgress& Player)
	{
		FString Out;
		if (const int32 XP = JobExperience(Job, Player); XP > 0) Out = FString::Printf(TEXT("%d XP"), XP);
		if (Job.RewardShards > 0) Out += FString::Printf(TEXT("%s%d shards"), Out.IsEmpty() ? TEXT("") : TEXT("  \u00B7  "), Job.RewardShards);
		if (Job.RewardGear != ECalRarity::Common)
			Out += FString::Printf(TEXT("%s%s gear"), Out.IsEmpty() ? TEXT("") : TEXT("  \u00B7  "), CalyxGear::QualityName(Job.RewardGear));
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
			const bool bNext = Lead.Site == Site && Lead.Shelf != ECalJobShelf::Active;
			if ((Away > 9000.f && !bNext) || !IsWorldPointOnScreen(Hud, CamLoc, CamFwd, Place, W, H, 12.f * S, At)) continue;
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
		else if (Site == ECalJobSite::LostCart)
		{
			Act = TEXT("Check the harness");
			Sub = TEXT("Last spring's freight cart");
		}
		else if (Site == ECalJobSite::TownBoard)
		{
			const FCalTown& Town = Me.Profile->Town();
			const FCalTownProject* Project = CalyxTown::Find(FCalyxJobPanel::TownProject(Town));
			Act = TEXT("Read the town board");
			Sub = Project ? Project->Title : TEXT("");
			if (Project && CalyxTown::IsDone(Town, Project->Id)) Accent = P.TealBright;
		}
		else if (Site == ECalJobSite::WestDepot)
		{
			Act = TEXT("Read the shift board");
			Sub = TEXT("West Depot");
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

		// Only the unfinished steps need to stay in the player's sight. J keeps the
		// completed lines and the evidence the player has already uncovered.
		Lines.RemoveAll([](const FLine& Line) { return Line.bDone; });
		const FLinearColor Accent = Lead.Shelf == ECalJobShelf::Ready ? P.TealBright : P.AmberBright;
		const float Pt = FMath::Max(8.6f, 12.1f * S), TitlePt = FMath::Max(11.8f, 16.7f * S);
		const float RowH = FMath::Max(16.f, 22.f * S);
		const float Indent = 20.f * S, Top = PadY + 28.f * S;
		const float Width = FMath::Min(W * .36f, 470.f * S);
		const FString Head = FitTextToWidth(Text, Job.Title, TitlePt, EWeight::Title, .62f * S, Width);
		float Written = float(Text.Measure(Head, TitlePt, EWeight::Title, .62f * S).X);
		for (FLine& Line : Lines)
		{
			float Extra = 0.f;
			if (Line.bPlace && FVector::Dist2D(PlayerLoc, Line.Place) > 250.)
			{
				Line.Far = JobMetres(PlayerLoc, Line.Place);
				Extra = float(Text.Measure(Line.Far, Pt, EWeight::Bold).X) + 14.f * S;
			}
			Line.Say = FitTextToWidth(Text, Line.Say, Pt, EWeight::Regular, 0.f, Width - Extra - Indent);
			Written = FMath::Max(Written, Indent + Extra + float(Text.Measure(Line.Say, Pt).X));
		}
		const float Bottom = Top + RowH * Lines.Num();
		DrawFieldWash(B, PadX - 10.f * S, PadY - 2.f * S, Written + 14.f * S, Bottom - PadY + 5.f * S, 52.f * S, .51f);
		for (int32 I = 0; I < Lines.Num(); ++I)
		{
			const FLine& Row = Lines[I];
			const FVector2D Spot(PadX + 7.f * S, Top + RowH * (I + .5f));
			const float Radius = 5.f * S;
			if (Row.bPlace)
			{
				FVector2D Pixel;
				const bool bSeen = IsWorldPointOnScreen(Hud, CamLoc, CamFwd, Row.Place, W, H, 36.f * S, Pixel);
				if (!bSeen)
				{
					B.AddBearingDart(Spot, HorizontalBearing2D(PlayerLoc, Row.Place, CamFwd), Radius, Accent, P.Shadow);
					continue;
				}
			}
			B.AddBackedDiamondOutline(Spot, Radius, FMath::Max(1.1f, 1.3f * S), Accent, P.Shadow);
			B.AddDiamond(Spot, Radius * .32f, P.Ivory);
		}
		B.Flush(Text.Canvas);
		Text.Draw(Head, PadX, PadY + 12.f * S, TitlePt, Accent, EWeight::Title, 0.f, .5f, .62f * S, .95f);
		for (int32 I = 0; I < Lines.Num(); ++I)
		{
			const FLine& Row = Lines[I];
			const float Y = Top + RowH * (I + .5f);
			const FVector2D Size = Text.Draw(Row.Say, PadX + Indent, Y, Pt, P.Ivory, EWeight::Regular, 0.f, .5f, 0.f, .94f);
			if (!Row.Far.IsEmpty())
				Text.Draw(Row.Far, PadX + Indent + float(Size.X) + 13.f * S, Y, Pt, Accent, EWeight::Bold, 0.f, .5f, 0.f, .9f);
		}
		return Bottom + 4.f * S;
	}

	// ------------------------------------------------------------------ map

	/** The survey itself: one painted sheet of the whole walkable Reach, and the lines drawn over it. Worked out once. None of it ever changes. */
	struct FJobMapGround
	{
		// >>> chart paint
		// North is up, as on the compass: -Y is north and +X is east. World centimetres.
		static constexpr float West = -14100.f, East = 5700.f, North = -5550.f, South = 5550.f;
		static constexpr float Wide = East - West, Tall = South - North;
		static constexpr int32 ResX = 1320, ResY = 740;   // pixels of the painted sheet, 15 cm each
		static constexpr int32 FogX = 133, FogY = 75;     // corners of the fog, 150 cm apart

		/** The western woods and the stones in the grass, as EmeraldReach.cpp plants them (Groves and Outcrops). Only the picture depends on these. */
		struct FGrove { float X, Y, HalfX, HalfY, Yaw, Pine; };
		static constexpr FGrove Groves[] = {
			{ -5650, 640, 760, 450, 12, 0.88f }, { -5750, -1560, 740, 470, -14, 0.20f }, { -7420, 860, 880, 470, 6, 0.92f }, { -7050, -1780, 660, 450, 20, 0.45f },
			{ -8850, -1120, 680, 450, -24, 0.95f }, { -8420, 3330, 1080, 560, -6, 0.93f }, { -5450, 3120, 1020, 600, 8, 0.50f }, { -10550, 2480, 900, 680, 28, 0.82f },
			{ -12150, 1260, 600, 950, 10, 0.95f }, { -12300, -1750, 600, 880, -16, 0.92f }, { -10750, -2950, 960, 560, 18, 0.42f }, { -6050, -3950, 1040, 470, 4, 0.95f },
			{ -9000, -4020, 800, 420, -8, 0.92f }, { -7050, 4180, 620, 380, -4, 0.95f }, { -4150, 4150, 760, 400, 6, 0.65f }, { -4050, -4150, 720, 380, -4, 0.90f },
			{ -7650, -4420, 460, 260, 0, 0.95f }, { -9950, 3980, 560, 360, 24, 0.90f },
		};
		struct FStone { float X, Y, Size; };
		static constexpr FStone Stones[] = {
			{ -4750, -640, 1.4f }, { -4380, 840, 1.3f }, { -6480, 420, 1.9f }, { -6420, -2050, 1.5f }, { -4300, -3150, 2.0f }, { -8180, -950, 1.6f }, { -8650, 830, 2.1f },
			{ -9180, 2450, 1.7f }, { -6900, 3150, 2.2f }, { -9350, -3050, 1.9f }, { -11250, -1850, 1.6f }, { -11780, 2760, 1.8f }, { -4450, 2350, 1.7f },
		};

		static FVector2D FogAt(int32 I, int32 J) { return FVector2D(West + Wide * I / (FogX - 1), North + Tall * J / (FogY - 1)); }

		/** Near the camp, the cart's road or the way west, and everything beyond the old valley, so known from the start. */
		static float FamiliarAt(const FVector2D& Spot, const FVector2D& Camp, const TArray<FVector2D>& CartRoad, const TArray<FVector2D>& WestRoad)
		{
			double Near = FVector2D::Distance(Spot, Camp) - 1100.0;
			for (const FVector2D& Bend : CartRoad) Near = FMath::Min(Near, FVector2D::Distance(Spot, Bend));
			for (const FVector2D& Bend : WestRoad) Near = FMath::Min(Near, FVector2D::Distance(Spot, Bend) + 220.0);
			Near = FMath::Min(Near, double(SunreachTown::WallGap(Spot))); // all of Sunreach, both gates included
			Near += 420.0 * FMath::PerlinNoise2D(Spot / 760.0); // no ruled edges
			const float Known = 1.f - FMath::SmoothStep(500.f, 1400.f, float(Near));
			// Always clear past the old rim. Inside it the edge wanders, so that no circle shows.
			const float Wander = 1300.f * FMath::Clamp(0.5f + 0.9f * FMath::PerlinNoise2D(Spot / 1350.0), 0.f, 1.f);
			const float Past = FMath::SmoothStep(3500.f, 4750.f, float(Spot.Size()) + Wander) * FMath::SmoothStep(150.f, 1700.f, -float(Spot.X));
			return FMath::Max(Known, Past);
		}

		/** Ink, watercolour and old paper over the ground people really walk on. Returns ResX by ResY pixels. Safe to call once, from the game thread. */
		static TArray<FColor> Paint(const TArray<FVector2D>& CartRoad, const FVector2D& Camp)
		{
			constexpr int32 Row = ResX + 2, Rows = ResY + 2; // one more on every side, for the slopes
			constexpr float Cell = Wide / ResX;
			auto Place = [](int32 I, int32 J) { return FVector2D(West + (float(I) - 0.5f) * Cell, North + (float(J) - 0.5f) * Cell); };
			auto Mix = [](const FLinearColor& A, const FLinearColor& B, float T) { return A + (B - A) * FMath::Clamp(T, 0.f, 1.f); };
			auto Grain = [](const FVector2D& Spot, double Size) { return FMath::PerlinNoise2D(Spot / Size); };

			TArray<float> Height;
			Height.SetNumUninitialized(Row * Rows);
			Height[0] = ReachTraversal::SurfaceZ(Place(0, 0)); // once here first, so its tables exist before other threads ask
			ParallelFor(Rows, [&Height, &Place](int32 J)
			{
				float* const Line = &Height[J * Row];
				for (int32 I = 0; I < Row; ++I) Line[I] = ReachTraversal::SurfaceZ(Place(I, J));
				// West of -6000 the ground mesh has wider and wider cells. Run its flat facets together, or the light would pick out a grid.
				for (int32 Pass = 0; Pass < 2; ++Pass)
				{
					float Was[32]; // the last few heights as they stood before this pass
					for (int32 I = 0; I < Row; ++I)
					{
						const int32 Reach = FMath::Min(15, FMath::FloorToInt(0.5f * (75.f + 0.045f * (-6000.f - float(Place(I, J).X))) / Cell));
						Was[I & 31] = Line[I];
						if (Reach < 3 || I < Reach || I + Reach >= Row) continue;
						float Sum = Line[I];
						for (int32 Out = 1; Out <= Reach; ++Out) Sum += Was[(I - Out) & 31] + Line[I + Out];
						Line[I] = Sum / (2 * Reach + 1);
					}
				}
			});

			const FLinearColor Paper = SRGB(183, 163, 124), PaperDim = SRGB(142, 120, 84), Ink = SRGB(44, 36, 28);
			const FLinearColor Meadow = SRGB(128, 138, 80), Lush = SRGB(88, 114, 72), Gold = SRGB(172, 152, 86), Earth = SRGB(170, 110, 62);
			const FLinearColor Rock = SRGB(134, 122, 100), RockLit = SRGB(206, 190, 154);
			const FLinearColor Pine = SRGB(58, 90, 68), PineInk = SRGB(20, 42, 36), PineLit = SRGB(96, 132, 88), Broadleaf = SRGB(92, 104, 56);
			const FLinearColor Shallow = SRGB(78, 178, 172), Deep = SRGB(18, 106, 120), Foam = SRGB(206, 226, 206);
			const FVector3f Sun = FVector3f(-0.5f, -0.62f, 0.66f).GetSafeNormal();

			/** How far open ground reaches around what people use. 0 on it, 1 well away. */
			auto Away = [&Camp](const FVector2D& Spot)
			{
				float Gap = float(FVector2D::Distance(Spot, Camp)) - 560.f;
				if (Spot.X < -2400.0)
				{
					Gap = FMath::Min(Gap, FMath::Min(float(WestReach::RoadDistance(Spot)) - 90.f, float(WestReach::BywayDistance(Spot)) - 30.f));
					Gap = FMath::Min(Gap, FMath::Min3(float(FVector2D::Distance(Spot, WestReach::Depot)) - 620.f, float(FVector2D::Distance(Spot, WestReach::LostCart)) - 330.f, float(FVector2D::Distance(Spot, WestReach::Lookout)) - 260.f));
				}
				if (Spot.X > -3300.0) // the worn trail through the old valley, until it runs out in the hunting ground
				{
					const float Aside = FMath::Abs(float(Spot.Y) - 90.f * FMath::Sin(float(Spot.X) * 0.0031f)), Past = FMath::Max(0.f, float(Spot.X) - 100.f);
					Gap = FMath::Min(Gap, FMath::Sqrt(Aside * Aside + Past * Past) - 90.f);
				}
				return FMath::SmoothStep(0.f, 240.f, Gap + 130.f * FMath::PerlinNoise2D(Spot / 330.0) + 60.f * FMath::PerlinNoise2D(Spot / 110.0));
			};
			/** How thickly trees stand, 0 to 1. PineShare is how many of them are pines. West of the old valley these are the real groves. */
			auto Woods = [&Grain](const FVector2D& Spot, float Z, float& PineShare)
			{
				PineShare = 0.8f;
				const float Rough = Grain(Spot, 420.0) + 0.5f * Grain(Spot, 150.0);
				const float Old = FMath::SmoothStep(40.f, 420.f, Z) * (0.75f + 0.9f * Grain(Spot, 1500.0)) + 0.3f * Rough - 0.15f;
				const float InWest = Spot.X < 0.0 ? FMath::SmoothStep(4300.f, 4900.f, float(Spot.Size())) : 0.f;
				if (InWest <= 0.f) return FMath::Clamp(Old, 0.f, 1.f) * (1.f - SunreachTown::Inside(Spot)); // no wood stands among the houses
				float Nearest = 9.f;
				for (const FGrove& G : Groves)
				{
					const float X = float(Spot.X) - G.X, Y = float(Spot.Y) - G.Y;
					if (X * X + Y * Y > FMath::Square(1.5f * FMath::Max(G.HalfX, G.HalfY))) continue;
					const float Turn = FMath::DegreesToRadians(G.Yaw), C = FMath::Cos(Turn), S = FMath::Sin(Turn);
					const float Edge = float(FVector2D((X * C + Y * S) / G.HalfX, (Y * C - X * S) / G.HalfY).Size());
					if (Edge < Nearest) { Nearest = Edge; PineShare = G.Pine; }
				}
				const float Grove = 1.f - FMath::SmoothStep(0.82f, 1.16f, Nearest + 0.28f * Rough);
				const float Behind = 0.75f * FMath::SmoothStep(-170.f, 120.f, float(WestReach::DistanceToSpine(Spot)) - WestReach::Radius + 150.f * Rough); // the wood that closes the edge
				return FMath::Clamp(FMath::Lerp(Old, FMath::Max(Grove, Behind), InWest), 0.f, 1.f);
			};
			/** Where the brush ran dry, in cm from the middle line. Never inside the walkable ground. */
			auto Shore = [&Grain](const FVector2D& Spot)
			{
				const float Fray = FMath::Clamp(0.5f + 0.75f * Grain(Spot, 640.0) + 0.35f * Grain(Spot, 170.0) + 0.3f * Grain(FVector2D(Spot.X * 0.16, Spot.Y), 62.0), 0.f, 1.f);
				return WestReach::Radius + 70.f + 300.f * Fray;
			};

			TArray<FLinearColor> Wash;
			Wash.SetNumUninitialized(ResX * ResY);
			ParallelFor(ResY, [&](int32 J)
			{
				for (int32 I = 0; I < ResX; ++I)
				{
					const int32 K = (J + 1) * Row + I + 1;
					const FVector2D Spot = Place(I + 1, J + 1);
					const float Fibre = Grain(FVector2D(Spot.X * 0.3, Spot.Y), 34.0), Blot = Grain(Spot, 1900.0) + 0.5f * Grain(Spot, 610.0);

					// ---- the sheet, torn roughly round the land and darker where hands have held it
					const float Spine = float(WestReach::DistanceToSpine(Spot)), Dry = Shore(Spot);
					const float Torn = Dry + 50.f + 150.f * FMath::Clamp(0.5f + 0.9f * Grain(Spot + FVector2D(900, 400), 430.0) + 0.5f * Grain(Spot, 95.0), 0.f, 1.f);
					if (Spine > Torn + 12.f)
					{
						Wash[J * ResX + I] = FLinearColor(Paper.R, Paper.G, Paper.B, 0.f);
						continue;
					}
					FLinearColor Out = Mix(Paper, PaperDim, 0.35f + 0.5f * Blot) * (1.f + 0.06f * Fibre);
					Out = Mix(Out, SRGB(226, 210, 174), 0.75f * FMath::SmoothStep(Torn - 34.f, Torn - 8.f, Spine)); // the pale core of a torn edge

					const float Brush = 1.f - FMath::SmoothStep(Dry - 55.f, Dry, Spine);
					if (Brush > 0.f)
					{
						// ---- the ground
						const float Z = Height[K];
						const float RiseX = (Height[K + 1] - Height[K - 1]) / (2.f * Cell), RiseY = (Height[K + Row] - Height[K - Row]) / (2.f * Cell);
						const float Steep = FMath::Sqrt(RiseX * RiseX + RiseY * RiseY);
						const float PerPixel = FMath::Max(Steep * Cell, 0.02f); // how much the ground rises over one pixel, which keeps lines one width
						// Light on three scales: the ground itself, the big forms it belongs to, and broken rock where it is steep.
						const int32 L = FMath::Max(I + 1 - 11, 0), R = FMath::Min(I + 1 + 11, Row - 1), T = FMath::Max(J + 1 - 11, 0), D = FMath::Min(J + 1 + 11, Rows - 1);
						const float ZL = Height[(J + 1) * Row + L], ZR = Height[(J + 1) * Row + R], ZT = Height[T * Row + I + 1], ZD = Height[D * Row + I + 1];
						const float FormX = (ZR - ZL) / ((R - L) * Cell), FormY = (ZD - ZT) / ((D - T) * Cell);
						const float Crag = FMath::SmoothStep(0.26f, 0.62f, FMath::Sqrt(FormX * FormX + FormY * FormY));
						auto Broken = [&](double DX, double DY)
						{
							const FVector2D At = Spot + FVector2D(DX, DY);
							return -FMath::Abs(Grain(At, 820.0)) * 330.f - FMath::Abs(Grain(At, 310.0)) * 85.f;
						};
						const FVector3f Up = FVector3f(-(RiseX * 1.4f + FormX * 1.9f), -(RiseY * 1.4f + FormY * 1.9f), 1.f).GetSafeNormal();
						float Face = 0.f; // light on the broken rock alone
						if (Crag > 0.01f)
						{
							const float Base = Broken(0, 0);
							const FVector3f Chip = FVector3f(-(Broken(15, 0) - Base) / 15.f, -(Broken(0, 15) - Base) / 15.f, 1.f).GetSafeNormal();
							Face = Crag * (FVector3f::DotProduct(Chip, Sun) / Sun.Z - 0.92f);
						}
						const float Hollow = FMath::Clamp((Z - 0.25f * (ZL + ZR + ZT + ZD)) / 26.f, -1.f, 1.f); // ridges catch light, hollows hold shade
						const float Light = FMath::Clamp(FMath::Clamp(FVector3f::DotProduct(Up, Sun) / Sun.Z, 0.56f, 1.3f) + 0.13f * Hollow + 0.8f * Face, 0.34f, 1.5f);
						const FVector2D Bent = Spot + FVector2D(Grain(Spot, 900.0), Grain(Spot + FVector2D(5000, 800), 900.0)) * 620.0; // so that no patch is a plain blob
						const float Broad = Grain(Bent, 1500.0), Mid = Grain(Bent, 520.0), Fine = Grain(Spot, 105.0);
						const float Open = Away(Spot);
						const float Westward = FMath::SmoothStep(1500.f, 5200.f, -float(Spot.X));

						FLinearColor Land = Mix(Meadow, Lush, 0.45f + 1.3f * Broad);
						Land = Mix(Land, Gold, 0.9f * FMath::SmoothStep(-0.05f, 0.55f, Mid * 0.6f + Broad) + 0.2f * Westward);
						Land = Mix(Land, Earth, 0.72f * Westward * FMath::SmoothStep(0.04f, 0.5f, Grain(Bent + FVector2D(700, 3100), 2100.0) + 0.35f * Mid)); // iron in the western soil
						float Share;
						const float Wood = Woods(Spot, Z, Share);
						Land = Mix(Land, Mix(Broadleaf, Pine, Share), 0.8f * Wood * (0.3f + 0.7f * Open));
						Land = Mix(Land, Mix(Rock, RockLit, 0.25f + 1.6f * Face), 0.9f * Crag * FMath::Clamp(0.72f + 0.9f * Mid, 0.25f, 1.f));
						Land = Mix(Land, Earth, (0.5f + 0.4f * Mid) * (1.f - Open)); // trodden bare
						Land = Land * (Light * (1.f + 0.16f * Mid + 0.12f * Fine));

						if (Steep > 0.03f && Z > -60.f) // contours at 50, 150, 250..., so none falls on the level meadow at 0
						{
							const float Level = (Z - 50.f) / 100.f;
							const int32 Nearest = FMath::RoundToInt(Level);
							const bool bFifth = Nearest % 5 == 0;
							const float Off = FMath::Abs(Level - float(Nearest)) * 100.f / PerPixel;
							Land = Mix(Land, Ink, FMath::Clamp((bFifth ? 1.6f : 1.15f) - Off, 0.f, 1.f) * (bFifth ? 0.62f : 0.34f));
						}
						if (Z < -40.f && Spot.X > -1000.0) // the water lies at -95, as in EmeraldReach.cpp. There is none in the west
						{
							const float Inside = (-95.f - Z) / PerPixel;
							FLinearColor Creek = Mix(Shallow, Deep, FMath::SmoothStep(8.f, 105.f, -95.f - Z)) * (1.f + 0.3f * Grain(FVector2D(Spot.X, Spot.Y * 0.3), 120.0));
							for (const float Ripple : { -118.f, -150.f }) Creek = Mix(Creek, Foam, 0.3f * FMath::Clamp(1.1f - FMath::Abs(Z - Ripple) / PerPixel, 0.f, 1.f));
							Land = Mix(Land, Creek, FMath::Clamp(Inside + 0.5f, 0.f, 1.f));
							Land = Mix(Land, Ink, 0.55f * FMath::Clamp(1.4f - FMath::Abs(Inside), 0.f, 1.f));
							Land = Mix(Land, Foam, 0.5f * FMath::Clamp(1.2f - FMath::Abs(Inside - 2.6f), 0.f, 1.f));
						}
						Land = Land * (1.f - 0.34f * FMath::SmoothStep(Dry - 210.f, Dry - 50.f, Spine)); // pigment gathers where a wash stops
						Out = Mix(Out, Land, Brush * (0.95f + 0.05f * Fibre));
					}
					Out.A = 1.f - FMath::SmoothStep(Torn - 10.f, Torn + 10.f, Spine);
					Wash[J * ResX + I] = Out;
				}
			});

			// ---- small marks with a pen: pines on the wooded slopes and grass on the level meadow, north to south so nearer ones overlap
			auto Dab = [&Wash, &Mix](double X, double Y, const FLinearColor& Colour, float Alpha)
			{
				const int32 Left = FMath::FloorToInt32(X), Top = FMath::FloorToInt32(Y);
				for (int32 Part = 0; Part < 4; ++Part)
				{
					const int32 I = Left + (Part & 1), J = Top + (Part >> 1);
					if (I < 0 || J < 0 || I >= ResX || J >= ResY) continue;
					FLinearColor& Under = Wash[J * ResX + I];
					const float Keep = Under.A;
					Under = Mix(Under, Colour, Alpha * float((1.0 - FMath::Abs(X - I)) * (1.0 - FMath::Abs(Y - J))));
					Under.A = Keep;
				}
			};
			auto Fir = [&](const FVector2D& Root, float High, float Shade)
			{
				for (int32 Sweep = 0; Sweep < 5; ++Sweep) Dab(Root.X + Sweep * 0.9, Root.Y + Sweep * 0.45, Ink, 0.28f); // its shadow falls south-east
				const float Step = 1.f / FMath::Max(1, FMath::CeilToInt(High));
				for (float Down = 0.f; Down <= 1.f; Down += Step)
				{
					const float Tier = Down * 3.f - FMath::FloorToFloat(FMath::Min(Down * 3.f, 2.99f)); // three skirts, each wider than the last
					const float Half = High * (0.05f + 0.20f * Down + 0.13f * Tier);
					for (float Side = -Half; Side <= Half; Side += 0.8f)
						Dab(Root.X + Side, Root.Y - High * (1.f - Down), Mix(PineInk, PineLit, (Side < -Half * 0.15f ? 0.75f : 0.12f) * Shade), 0.8f);
				}
			};
			auto Blob = [&](const FVector2D& Middle, float Radius, const FLinearColor& Dark, const FLinearColor& Lit) // a round crown or a boulder
			{
				for (int32 Sweep = 0; Sweep < 4; ++Sweep) Dab(Middle.X + Radius * 0.6 + Sweep * 0.8, Middle.Y + Radius * 0.7 + Sweep * 0.3, Ink, 0.3f);
				for (float DY = -Radius; DY <= Radius; DY += 0.8f)
					for (float DX = -Radius; DX <= Radius; DX += 0.8f)
						if (DX * DX + DY * DY <= Radius * Radius) Dab(Middle.X + DX, Middle.Y + DY * 0.86, Mix(Dark, Lit, 0.45f - 0.6f * (DX + DY) / Radius), 0.72f);
			};
			auto OnSheet = [](const FVector2D& Spot) { return FVector2D((Spot.X - West) / Cell - 0.5, (Spot.Y - North) / Cell - 0.5); };
			const FLinearColor OakInk = SRGB(46, 58, 30), OakLit = SRGB(142, 150, 74), GoldInk = SRGB(112, 72, 26), GoldLit = SRGB(212, 164, 74), StoneInk = SRGB(84, 76, 64), StoneLit = SRGB(218, 204, 172);
			for (const FStone& It : Stones)
			{
				const FVector2D Root = OnSheet(FVector2D(It.X, It.Y));
				Blob(Root + FVector2D(4.2, 1.4) * It.Size, 1.5f * It.Size, StoneInk, StoneLit);
				Blob(Root, 3.1f * It.Size, StoneInk, StoneLit);
				Blob(Root + FVector2D(-2.8, 2.6) * It.Size, 1.3f * It.Size, StoneInk, StoneLit);
			}
			FRandomStream Random(4105);
			constexpr float Gap = 190.f;
			for (float PlotY = North; PlotY < South; PlotY += Gap)
				for (float PlotX = West; PlotX < East; PlotX += Gap)
				{
					const float AcrossX = Random.FRand(), AcrossY = Random.FRand(), Chance = Random.FRand(), Size = Random.FRand(), Kind = Random.FRand(); // always five, so one tree never moves another
					const FVector2D Spot(PlotX + Gap * AcrossX, PlotY + Gap * AcrossY), Root = OnSheet(Spot);
					const int32 I = FMath::RoundToInt32(Root.X), J = FMath::RoundToInt32(Root.Y);
					if (I < 1 || J < 1 || I >= ResX - 1 || J >= ResY - 1 || WestReach::DistanceToSpine(Spot) > Shore(Spot) - 90.f) continue;
					const int32 K = (J + 1) * Row + I + 1;
					const float Z = Height[K], Rise = FMath::Abs(Height[K + 1] - Z) + FMath::Abs(Height[K + Row] - Z);
					if (Z < -20.f || Away(Spot) < 0.9f || SunreachTown::Inside(Spot) > 0.f) continue;
					if (CartRoad.ContainsByPredicate([&Spot](const FVector2D& Bend) { return FVector2D::DistSquared(Spot, Bend) < 190.0 * 190.0; })) continue;
					float Share;
					const float Wood = Woods(Spot, Z, Share);
					if (Chance < 0.96f * Wood * Wood && Rise < Cell * 1.3f)
					{
						if (Kind < Share) Fir(Root, 9.f + 5.5f * Size, 0.6f + 0.4f * Size);
						else if (Grain(Spot, 1100.0) > 0.12f) Blob(Root, 3.2f + 1.7f * Size, GoldInk, GoldLit);
						else Blob(Root, 3.2f + 1.7f * Size, OakInk, OakLit);
					}
					else if (Chance > 0.9f && Wood < 0.2f && Rise < Cell * 0.4f)
						for (const double Lean : { -2.6, 0.0, 2.6 })
							for (int32 Up = 0; Up < 6; ++Up) Dab(Root.X + Lean * Up / 5.0, Root.Y - (Lean == 0.0 ? 4.8 : 3.2) * Up / 5.0, PineInk, 0.3f);
				}

			TArray<FColor> Pixels;
			Pixels.SetNumUninitialized(ResX * ResY);
			for (int32 K = 0; K < Pixels.Num(); ++K)
			{
				Pixels[K] = Wash[K].ToFColor(true);
				Pixels[K].A = uint8(FMath::RoundToInt(255.f * FMath::Clamp(Wash[K].A, 0.f, 1.f)));
			}
			return Pixels;
		}
		// <<< chart paint

		TArray<FVector2D> Road;        // the cart's round, a closed loop
		TArray<float> Familiar;        // at the corners of the fog
		UTexture2D* Painted = nullptr; // rooted. There is one, and it lasts as long as the game

		FJobMapGround()
		{
			constexpr int32 Steps = 320;
			for (int32 K = 0; K < Steps; ++K)
			{
				const FVector2D Bend(SampleRoadCart(RoadCartRoute::Period() * K / Steps).Cart.GetLocation());
				if (!Road.Num() || FVector2D::Distance(Road.Last(), Bend) > 30.0) Road.Add(Bend); // it stands still at both ends
			}
			const FVector2D Camp((SunreachForgePosition() + SunreachStashPosition()) * 0.5);
			Familiar.Reserve(FogX * FogY);
			for (int32 J = 0; J < FogY; ++J)
				for (int32 I = 0; I < FogX; ++I) Familiar.Add(FamiliarAt(FogAt(I, J), Camp, Road, WestRoadLine()));

			const TArray<FColor> Pixels = Paint(Road, Camp);
			Painted = UTexture2D::CreateTransient(ResX, ResY, PF_B8G8R8A8, NAME_None,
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

	// Prepare the immutable ground while the slot picker is coming up. Opening
	// a map later should only cost the live markers and this Seeker's fog.
	static const FJobMapGround& MapSurvey()
	{
		static const FJobMapGround Survey;
		return Survey;
	}

	/** The dark the map lies on. */
	static FLinearColor JobMapPage() { return SRGB(23, 17, 16); }

	/** What lies over the painted ground and stays put: this Seeker's fog, the ruins, the roads, the compass and the scale. Rebuilt only when one of these changes. */
	struct FJobMapCover
	{
		FVector2D Corner = FVector2D(-1, -1), Seeker = FVector2D::ZeroVector;
		float Width = 0.f, Scale = 0.f;
		bool bKnowsRelay = false, bHere = false;
		TOptional<FCanvasTriangleItem> Item;

		static FVector2D RoseAt() { return FVector2D(FJobMapGround::West + 1010.f, FJobMapGround::North + 1090.f); }
		static constexpr float RoseR = 620.f;
		static FVector2D ScaleAt() { return FVector2D(FJobMapGround::West + 330.f, FJobMapGround::South - 400.f); }
		static FVector2D ForgeAt() { return FVector2D(592.f, -2880.f); } // the middle of the hearth, as SunreachCamp's Forge site

		void Draw(UCanvas* Canvas, const FJobMapGround& Ground, const FVector2D& InCorner, float InWidth, float InScale, const FVector2D& InSeeker, const FVector2D& Relay, bool bInKnowsRelay, bool bInHere)
		{
			if (!Item.IsSet() || Corner != InCorner || Width != InWidth || Scale != InScale || bKnowsRelay != bInKnowsRelay || bHere != bInHere
				|| (bInHere && FVector2D::DistSquared(Seeker, InSeeker) > 20.0 * 20.0))
			{
				Corner = InCorner; Width = InWidth; Scale = InScale; Seeker = InSeeker; bKnowsRelay = bInKnowsRelay; bHere = bInHere;
				FTriBatch B(8192);
				Build(B, Ground.Familiar, Ground.Road, Relay);
				Item.Emplace(B.Tris, GWhiteTexture);
				// Fog uses per-vertex alpha. Opaque triangles would cover the relief and leave a stepped edge.
				Item->BlendMode = SE_BLEND_Translucent;
			}
			Canvas->DrawItem(Item.GetValue());
		}

		// >>> chart cover
		void Build(FTriBatch& B, const TArray<float>& Familiar, const TArray<FVector2D>& CartRoad, const FVector2D& Relay) const
		{
			constexpr int32 NX = FJobMapGround::FogX, NY = FJobMapGround::FogY;
			const double Zoom = Width / FJobMapGround::Wide;
			auto On = [&](const FVector2D& XY) { return Corner + (XY - FVector2D(FJobMapGround::West, FJobMapGround::North)) * Zoom; };
			auto Pen = [this](float Units) { return FMath::Max(1.f, Units * Scale); };
			const FLinearColor Ink = SRGB(40, 31, 24, 0.92f), Pale = SRGB(232, 212, 168, 0.96f), Amber = SRGB(176, 92, 34);

			// ---- the aqueduct across the south-east, with the bays that fell. EmeraldReach.cpp builds it on the same line
			auto OnSpan = [](double Along, double Back) { return FVector2D(5200.0 + 0.5 * Along + 0.8660254 * Back, -0.8660254 * Along + 0.5 * Back); };
			const double Thick = 120.0;
			for (int32 Bay = 0; Bay < 6; ++Bay)
			{
				const double Mid = -6113.0 + 1100.0 * Bay, From = Mid - 550.0, To = Bay == 5 ? Mid - 180.0 : Mid + 550.0;
				if (OnSpan(From, 0).Y > FJobMapGround::South - 130.0) continue;
				B.AddQuad(On(OnSpan(From, -Thick)), On(OnSpan(To, -Thick)), On(OnSpan(To, Thick)), On(OnSpan(From, Thick)), SRGB(206, 188, 150, 0.95f));
				B.AddStroke(On(OnSpan(From, -Thick)), On(OnSpan(To, -Thick)), Pen(1.1f), Ink);
				B.AddStroke(On(OnSpan(From, Thick)), On(OnSpan(To, Thick)), Pen(1.1f), Ink);
				B.AddStroke(On(OnSpan(From, -Thick * 1.7)), On(OnSpan(From, Thick * 1.7)), Pen(2.2f), Ink); // a pier
			}

			DrawSunreach(B, On, Zoom, Pen, Ink);

			// ---- what this Seeker has not seen sinks back into the dark of the page, so the veil itself has no edge
			TArray<float> Hidden;
			Hidden.SetNumUninitialized(NX * NY);
			for (int32 J = 0; J < NY; ++J)
				for (int32 I = 0; I < NX; ++I)
				{
					const FVector2D Spot = FJobMapGround::FogAt(I, J);
					float Known = Familiar[J * NX + I];
					if (bKnowsRelay) Known = FMath::Max(Known, 1.f - FMath::SmoothStep(1500.f, 2300.f, float(FVector2D::Distance(Spot, Relay))));
					if (bHere) Known = FMath::Max(Known, 1.f - FMath::SmoothStep(500.f, 950.f, float(FVector2D::Distance(Spot, Seeker))));
					Hidden[J * NX + I] = 1.f - Known;
				}
			auto Fog = [&Hidden](int32 K) { return WithAlpha(JobMapPage(), 0.8f * Hidden[K]); };
			auto IsFull = [&Hidden](int32 K) { return FMath::Min(FMath::Min(Hidden[K], Hidden[K + 1]), FMath::Min(Hidden[K + NX], Hidden[K + NX + 1])) > 0.999f; };
			for (int32 J = 0; J + 1 < NY; ++J)
				for (int32 I = 0; I + 1 < NX;)
				{
					// Unbroken fog goes down in one strip, and clear ground needs nothing.
					int32 End = I + 1;
					if (IsFull(J * NX + I)) while (End + 1 < NX && IsFull(J * NX + End)) ++End;
					const int32 From = J * NX + I, To = J * NX + End;
					B.AddQuad(On(FJobMapGround::FogAt(I, J)), On(FJobMapGround::FogAt(End, J)), On(FJobMapGround::FogAt(End, J + 1)), On(FJobMapGround::FogAt(I, J + 1)),
						Fog(From), Fog(To), Fog(To + NX), Fog(From + NX));
					I = End;
				}

			// ---- footpaths in dashes, the cart's round, then the old road west over both
			const TArray<FVector2D>& Dashes = WestPathDashes();
			for (const bool bTop : { false, true })
				for (int32 K = 0; K + 1 < Dashes.Num(); K += 2)
					B.AddStroke(On(Dashes[K]), On(Dashes[K + 1]), Pen(bTop ? 1.7f : 3.6f), bTop ? Pale : SRGB(40, 31, 24, 0.5f));
			for (const bool bTop : { false, true })
				for (int32 K = 0; K < CartRoad.Num(); ++K)
					B.AddStroke(On(CartRoad[K]), On(CartRoad[(K + 1) % CartRoad.Num()]), Pen(bTop ? 1.6f : 3.4f), bTop ? SRGB(244, 208, 132) : SRGB(40, 31, 24, 0.7f));
			const TArray<FVector2D>& Road = WestRoadLine();
			for (const bool bTop : { false, true })
				for (int32 K = 0; K < Road.Num(); ++K)
				{
					const float Broad = Pen(bTop ? 2.9f : 5.2f);
					if (K) B.AddStroke(On(Road[K - 1]), On(Road[K]), Broad, bTop ? Pale : Ink);
					const FVector2D Bend = On(Road[K]); // a round joint, so no corner opens up
					for (int32 Turn = 0; Turn < 8; ++Turn)
					{
						const float From = Turn * PI * 0.25f, To = From + PI * 0.25f;
						B.AddTri(Bend, Bend + FVector2D(FMath::Cos(From), FMath::Sin(From)) * (Broad * 0.5), Bend + FVector2D(FMath::Cos(To), FMath::Sin(To)) * (Broad * 0.5), bTop ? Pale : Ink);
					}
				}

			// ---- what is left of the highway over West Depot: one span on its piers, one fallen, and the gap between them
			{
				// Its measures are the ones WestReachArt.cpp builds from: the yard's 14 degree turn, DeckX, DeckY, DeckWide, DeckLong, PierRows, StumpY and the ramp.
				const double Yard = FMath::DegreesToRadians(14.0);
				const FVector2D Out(FMath::Cos(Yard), FMath::Sin(Yard)), Along(-Out.Y, Out.X); // towards whoever arrives, and the way the deck runs
				auto At = [&](double Ahead, double Side) { return On(WestReach::Depot + Out * Ahead + Along * Side); };
				auto Deck = [&](double From, double To, const FLinearColor& Fill)
				{
					// The ends are snapped, not cut.
					const double Bite = From < To ? 70.0 : -70.0;
					const FVector2D Shape[] = { At(-740, From), At(-640, From + Bite), At(-510, From + Bite * 0.2), At(-380, From + Bite * 1.1), At(-260, From), At(-260, To), At(-370, To - Bite * 0.9), At(-500, To - Bite * 0.1), At(-630, To - Bite), At(-740, To) };
					const FVector2D Middle = At(-500, (From + To) * 0.5);
					for (int32 K = 0; K < 10; ++K) B.AddTri(Middle, Shape[K], Shape[(K + 1) % 10], Fill);
					for (int32 K = 0; K < 10; ++K) B.AddStroke(Shape[K], Shape[(K + 1) % 10], Pen(1.2f), Ink);
				};
				Deck(130, 800, SRGB(214, 200, 168));
				Deck(60, -710, SRGB(164, 146, 116));
				for (const double Side : { -610.0, 300.0, 690.0 }) B.AddStroke(At(-750, Side), At(-250, Side), Pen(1.8f), Ink);
			}

			// ---- a compass rose in the corner the land leaves free. North is the long amber point
			const FPalette& P = Colors();
			const FVector2D Rose = On(RoseAt());
			const double R = RoseR * Zoom;
			B.AddArc(Rose, float(R * 0.66), 0.f, 360.f, 48, Pen(1.f), WithAlpha(P.IvoryMuted, 0.7f));
			B.AddArc(Rose, float(R * 0.58), 0.f, 360.f, 48, 1.f, WithAlpha(P.IvoryMuted, 0.35f));
			for (const bool bMain : { false, true })
				for (int32 K = 0; K < 4; ++K)
				{
					const float Turn = (K * 90.f + (bMain ? 0.f : 45.f)) * PI / 180.f;
					const FVector2D Out(FMath::Sin(Turn), -FMath::Cos(Turn)), Across(-Out.Y, Out.X);
					const double Long = R * (bMain ? 1.0 : 0.56), Waist = R * (bMain ? 0.17 : 0.12);
					const bool bNorth = bMain && K == 0;
					B.AddTri(Rose, Rose + (Out - Across) * Waist, Rose + Out * Long, bNorth ? P.AmberBright : SRGB(214, 200, 168));
					B.AddTri(Rose, Rose + (Out + Across) * Waist, Rose + Out * Long, bNorth ? P.Copper : SRGB(96, 92, 78));
				}

			// ---- twenty metres, in fives
			const FVector2D Foot = On(ScaleAt());
			const double Five = 500.0 * Zoom;
			const float Bar = Pen(3.2f);
			B.AddRect(float(Foot.X) - 1.f, float(Foot.Y) - 1.f, float(Five * 4) + 2.f, Bar + 2.f, P.IvorySoft);
			for (int32 K = 0; K < 4; K += 2) B.AddRect(float(Foot.X + Five * (K + 1)), float(Foot.Y), float(Five), Bar, JobMapPage());
		}
		/** Sunreach from above: its lane, fences, roofs and two gates, measured by the plan in SunreachTown.h. */
		static void DrawSunreach(FTriBatch& B, TFunctionRef<FVector2D(const FVector2D&)> On, double Zoom, TFunctionRef<float(float)> Pen, const FLinearColor& Ink)
		{
			using namespace SunreachTown;
			const FLinearColor Lit = SRGB(222, 204, 164), Shade = SRGB(164, 138, 100), Madder = SRGB(168, 84, 56), Woad = SRGB(62, 112, 122), Shadow = SRGB(30, 22, 14, 0.38f);

			// the trodden lane and the spurs to each door: every edge first, then every fill, so that they join into one
			for (const bool bFill : { false, true })
				for (const FTread& T : Treads)
				{
					const FVector2D From = On(FVector2D(T.AX, T.AY)), To = On(FVector2D(T.BX, T.BY));
					const float Half = FMath::Max(1.f, float(T.Half * 0.75 * Zoom)) + (bFill ? 0.f : Pen(1.f));
					const FLinearColor Fill = bFill ? SRGB(194, 164, 112) : SRGB(104, 80, 50);
					B.AddStroke(From, To, Half * 2.f, Fill);
					AddDisc(B, From, Half, 12, Fill, Fill);
					AddDisc(B, To, Half, 12, Fill, Fill);
				}
			for (const FFence& F : Fences) B.AddStroke(On(FVector2D(F.AX, F.AY)), On(FVector2D(F.BX, F.BY)), Pen(F.bStone ? 2.f : 1.1f), Ink);

			/** A point given in a site's own frame, whose X is the way its front faces. */
			auto At = [&On](const FBuilding& S, double X, double Y) { return On(FVector2D(S.X, S.Y) + FVector2D(X, Y).GetRotated(S.Yaw)); };
			/** A fill with its ink line, and the shadow it throws to the south-east. */
			auto Shape = [&B, &Pen, &Ink, &Shadow](TConstArrayView<FVector2D> Points, const FLinearColor& Fill, bool bShadow)
			{
				TArray<FVector2D, TInlineAllocator<16>> Under;
				for (const FVector2D& Point : Points) Under.Add(Point + FVector2D(Pen(2.2f), Pen(2.6f)));
				if (bShadow) B.AddConvexPoly(Under.GetData(), Under.Num(), Shadow);
				B.AddConvexPoly(Points.GetData(), Points.Num(), Fill);
				for (int32 K = 0; K < Points.Num(); ++K) B.AddStroke(Points[K], Points[(K + 1) % Points.Num()], Pen(1.f), Ink);
			};
			auto Box = [&](const FBuilding& S, double Back, double Front, double Wide, const FLinearColor& Fill, bool bShadow)
			{
				const FVector2D Points[] = { At(S, Back, -Wide), At(S, Front, -Wide), At(S, Front, Wide), At(S, Back, Wide) };
				Shape(Points, Fill, bShadow);
			};
			/** A ridged roof: the back slope in light, the front in shade, and the ridge along the middle. */
			auto Gable = [&](const FBuilding& S, double Deep, double Wide)
			{
				Box(S, -Deep, Deep, Wide, Shade, true);
				Box(S, -Deep, 0, Wide, Lit, false);
				B.AddStroke(At(S, 0, -Wide), At(S, 0, Wide), Pen(1.4f), Ink);
			};
			Box(Buildings[Hall], 180, 262, 345, SRGB(146, 118, 82), true); // the Lodge's porch
			Gable(Buildings[Hall], 200, 370);
			Gable(Buildings[House], 172, 196);

			// the bunkhouse: a round roof of striped cloth
			{
				const FBuilding& S = Buildings[Bunks];
				const FVector2D Middle = At(S, 0, 0);
				FVector2D Rim[12];
				for (int32 K = 0; K < 12; ++K)
				{
					const FVector2D Out = FVector2D(228, 0).GetRotated(30.f * K + 15.f);
					Rim[K] = At(S, Out.X, Out.Y);
				}
				Shape(Rim, Lit, true);
				for (int32 K = 0; K < 12; K += 2) B.AddTri(Middle, Rim[K], Rim[(K + 1) % 12], Madder);
				for (int32 K = 0; K < 12; ++K) B.AddStroke(Rim[K], Rim[(K + 1) % 12], Pen(1.f), Ink);
				B.AddDiamond(Middle, Pen(2.2f), Ink);
			}

			// the stalls: the trader's striped awning, and the dyer's cloth on its racks
			{
				const FBuilding& S = Buildings[Trader];
				Box(S, -110, 120, 188, Lit, true);
				for (const double Stripe : { -125.0, 0.0, 125.0 })
					B.AddStroke(At(S, -100, Stripe), At(S, 110, Stripe), FMath::Max(1.f, float(48 * Zoom)), Woad);
				const FBuilding& D = Buildings[Dyer];
				for (const double Post : { -100.0, 100.0 }) B.AddStroke(At(D, -60, Post), At(D, 45, Post), Pen(1.f), Ink);
				B.AddStroke(At(D, -36, -100), At(D, -36, 100), Pen(2.4f), Woad);
				B.AddStroke(At(D, 34, -100), At(D, 34, 100), Pen(2.4f), Madder);
			}

			// the watchtower: a platform braced corner to corner
			{
				const FBuilding& S = Buildings[Tower];
				Box(S, -145, 145, 145, Shade, true);
				B.AddStroke(At(S, -145, -145), At(S, 145, 145), Pen(1.f), Ink);
				B.AddStroke(At(S, -145, 145), At(S, 145, -145), Pen(1.f), Ink);
				Box(S, -62, 62, 62, Lit, false);
			}

			// the well: a ring of stone round its water
			{
				const FVector2D Middle = At(Buildings[Well], 0, 0);
				const float Out = FMath::Max(float(92 * Zoom), Pen(3.6f));
				const FLinearColor Water = SRGB(28, 112, 124);
				AddDisc(B, Middle, Out + Pen(1.f), 20, Ink, Ink);
				AddDisc(B, Middle, Out, 20, Lit, Lit);
				AddDisc(B, Middle, Out * 0.52f, 14, Water, Water);
			}

			// Nell's forge, at SunreachCamp's Forge site: the stone hearth, its embers, and the anvil before it
			{
				const FBuilding S = { float(ForgeAt().X), float(ForgeAt().Y), 102.f, 0.f, 0.f };
				Box(S, -75, 75, 120, SRGB(98, 88, 76), true);
				AddDisc(B, At(S, 0, 0), FMath::Max(float(42 * Zoom), Pen(2.f)), 12, SRGB(255, 176, 72), SRGB(208, 92, 30));
				B.AddStroke(At(S, 158, 12), At(S, 158, 88), Pen(2.6f), Ink);
			}

			// the two gates: the beam over the lane and a stone foot under each end of it
			for (const EBuilding Which : { WestGate, EastGate })
			{
				const FBuilding& S = Buildings[Which];
				const double Post = Which == WestGate ? 250.0 : 310.0; // as in SunreachCamp's solids
				B.AddStroke(At(S, 0, -Post), At(S, 0, Post), Pen(1.6f), Ink);
				for (const double Side : { -Post, Post })
				{
					const FVector2D Foot[] = { At(S, -68, Side - 55), At(S, 68, Side - 55), At(S, 68, Side + 55), At(S, -68, Side + 55) };
					Shape(Foot, Lit, true);
				}
			}
		}
		// <<< chart cover
	};

	enum class EJobMapIcon : uint8 { Camp, Relay, Gate, Giver, West, Cart, Target };

	struct FJobMapIcon
	{
		EJobMapIcon Kind = EJobMapIcon::Target;
		ECalJobSite Site = ECalJobSite::None;
		EWestPlace Place = EWestPlace::Lookout; // for West
		FString Say;
		FLinearColor Ink = FLinearColor::White;
		FVector2D True = FVector2D::ZeroVector; // where it is
		FVector2D At = FVector2D::ZeroVector;   // where it is drawn, moved only as far as it takes to clear the others
		FVector2D Lean = FVector2D::ZeroVector; // the way it would rather move
		float R = 0.f;
		TCHAR Mark = 0;
		bool bGoal = false, bAlso = false, bMoves = false; // bAlso: the same job wants this place too
	};

	/** The player's own pin: a drop standing on its point. Nothing else on the map or the compass has this shape. */
	static void AddWaypointPin(FTriBatch& B, const FVector2D& Tip, float Height, const FLinearColor& Ink, const FLinearColor& Back)
	{
		const FVector2D Head = Tip - FVector2D(0.0, Height * 0.69);
		auto Drop = [&](double Grow, const FLinearColor& Fill)
		{
			const double R = Height * 0.31 + Grow, Long = Height * 0.69 + Grow * 1.8;
			const double Side = FMath::Acos(R / Long); // where the straight sides leave the round head, from straight down
			FVector2D Shape[17];
			Shape[0] = Head + FVector2D(0.0, Long);
			for (int32 I = 0; I < 16; ++I)
			{
				const double Turn = UE_DOUBLE_PI * 0.5 + FMath::Lerp(Side, UE_DOUBLE_PI * 2.0 - Side, I / 15.0);
				Shape[I + 1] = Head + FVector2D(FMath::Cos(Turn), FMath::Sin(Turn)) * R;
			}
			B.AddConvexPoly(Shape, 17, Fill);
		};
		Drop(FMath::Max(1.0, Height * 0.07), Back);
		Drop(0.0, Ink);
		AddDisc(B, Head, Height * 0.125f, 12, Back, Back);
	}

	static void DrawJobMap(FTriBatch& B, const FTextDrawer& Text, FCalyxJobPanel& Panel, const ACalyxCharacter& Me, float X, float Y, float Width, float S, float Now)
	{
		const FJobMapGround& Ground = MapSurvey();
		static FJobMapCover Cover;
		const FPalette& P = Colors();
		const UWorld* World = Me.GetWorld();
		const FCalProgress& Player = Me.Profile->Progress();
		const bool bKnowsRelay = CalyxJobUI::KnowsRelay(Player.Journal);
		const bool bHere = !Me.Hunt->IsInFoundry();
		const FVector2D MyXY(Me.GetActorLocation()), RelayXY(CalyxJobWorld::At(ECalJobSite::Relay, World));
		const float High = Width * FJobMapGround::Tall / FJobMapGround::Wide;
		const double Zoom = Width / FJobMapGround::Wide;
		const FVector2D Corner(X, Y), Origin(FJobMapGround::West, FJobMapGround::North);
		auto Spot = [&](const FVector2D& XY) { return Corner + (XY - Origin) * Zoom; };
		Panel.ReportMap(Corner, Origin, 1.0 / Zoom);
		/** Keeps something a given distance inside the sheet. */
		auto Inside = [&](const FVector2D& At, double Inset) { return FVector2D(FMath::Clamp(At.X, X + Inset, X + Width - Inset), FMath::Clamp(At.Y, Y + Inset, Y + High - Inset)); };

		B.Flush(Text.Canvas);
		if (const FTexture* Sheet = Ground.Painted ? Ground.Painted->GetResource() : nullptr)
		{
			FCanvasTileItem Tile(Corner, Sheet, FVector2D(Width, High), FVector2D(0, 0), FVector2D(1, 1), FLinearColor::White);
			Tile.BlendMode = SE_BLEND_Translucent;
			Text.Canvas->DrawItem(Tile);
		}
		Cover.Draw(Text.Canvas, Ground, Corner, Width, S, MyXY, RelayXY, bKnowsRelay, bHere);

		// ---- what to show, the most important first. The next step belongs to the place it happens at, so nothing is marked twice.
		const FCalJobDef* Shown = CalyxJobs::Find(Panel.ChosenId());
		const FCalJobLead Lead = Shown ? CalyxJobUI::LeadFor(Me, *Shown) : CalyxJobUI::Lead(Me);
		const bool bLead = Lead.Job && Lead.bHasPlace && bHere;
		TArray<FVector, TInlineAllocator<8>> Others; // the rest of the job, in whatever order the player likes
		if (bLead && Lead.Shelf == ECalJobShelf::Active)
			for (int32 I = 0; I < Lead.Job->Goals.Num(); ++I)
			{
				const FCalJobGoal& Goal = Lead.Job->Goals[I];
				FVector Place;
				if (I != Lead.Goal && CalyxJobUI::Count(Player.Journal, *Lead.Job, I) < Goal.Need && CalyxJobUI::PlaceOf(Me, Goal, Place)) Others.Add(Place);
			}
		bool bPlaced = false;
		TArray<FJobMapIcon, TInlineAllocator<12>> Icons;
		auto AddIcon = [&](EJobMapIcon Kind, ECalJobSite Site, const FString& Say, const FLinearColor& Ink, const FVector2D& XY, const FVector& LeadPlace, const FVector2D& Lean, float R)
		{
			FJobMapIcon& Icon = Icons.AddDefaulted_GetRef();
			Icon.Kind = Kind;
			Icon.Site = Site;
			Icon.bGoal = bLead && !bPlaced && FVector::DistSquared2D(Lead.Place, LeadPlace) < 25.0;
			bPlaced |= Icon.bGoal;
			Icon.bAlso = !Icon.bGoal && Others.ContainsByPredicate([&LeadPlace](const FVector& Other) { return FVector::DistSquared2D(Other, LeadPlace) < 25.0; });
			Icon.Say = Say;
			Icon.Ink = Icon.bGoal || Icon.bAlso ? P.AmberBright : Ink;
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
		for (const FWestPlace& Place : WestPlaces())
		{
			// The lookout asks for nothing, so no job ever points at it.
			const FVector Mark = Place.Site == ECalJobSite::None ? FVector(Place.At, 0.0) : CalyxJobUI::Above(Place.Site, World);
			const int32 Index = AddIcon(EJobMapIcon::West, Place.Site, Place.Name, P.Ivory, Place.At, Mark, FVector2D(0, Place.At.Y < 0.0 ? -1 : 1), 10.f);
			Icons[Index].Place = Place.Kind;
		}
		const FTransform Cart = SampleRoadCart(World->GetGameState() ? World->GetGameState()->GetServerWorldTimeSeconds() : 0.0).Cart;
		const int32 CartIndex = AddIcon(EJobMapIcon::Cart, ECalJobSite::Cart, TEXT("Cart"), P.Amber, FVector2D(Cart.GetLocation()),
			CalyxJobUI::Above(ECalJobSite::Cart, World), FVector2D::ZeroVector, 6.f);
		Icons[CartIndex].bMoves = true;
		if (bLead && !bPlaced)
		{
			const int32 Index = AddIcon(EJobMapIcon::Target, ECalJobSite::None, Lead.Job->Title, P.AmberBright, FVector2D(Lead.Place), Lead.Place, FVector2D::ZeroVector, 6.f);
			Icons[Index].bMoves = true;
			Icons[Index].At = Icons[Index].True = Inside(Icons[Index].True, 14.0 * S);
		}
		Icons.StableSort([](const FJobMapIcon& Left, const FJobMapIcon& Right) { return Left.bGoal && !Right.bGoal; });

		// ---- room for each. The player and moving things keep their exact place. The rest step clear of them and of each other, and off the cart's road.
		struct FRoom { FVector2D At; double R; };
		TArray<FRoom, TInlineAllocator<16>> Rooms;
		if (bHere) Rooms.Add({ Spot(MyXY), 8.0 * S });
		Rooms.Add({ Spot(FJobMapCover::ForgeAt()), 6.0 * S }); // Nell's mark steps aside, so that her forge shows
		for (FJobMapIcon& Icon : Icons)
		{
			if (Icon.bMoves) continue;
			const double Need = Icon.R + (Icon.bGoal ? 6.0 : Icon.bAlso ? 3.0 : 0.0) * S;
			auto IsFree = [&](const FVector2D& Try)
			{
				if (!Inside(Try, Need + 4.0 * S).Equals(Try, 0.01)) return false;
				for (const FRoom& Room : Rooms) if (FVector2D::Distance(Try, Room.At) < Need + Room.R + 3.0 * S) return false;
				if (Icon.Kind != EJobMapIcon::West)
					for (int32 K = 0; K < Ground.Road.Num(); K += 3) if (FVector2D::Distance(Try, Spot(Ground.Road[K])) < Icon.R + 4.0 * S) return false;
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

		// ---- the player's own pin, under the symbols so that it never covers a job
		FBox2D PinBox(ForceInit);
		if (Panel.Waypoint().IsSet())
		{
			const FVector2D Tip = Spot(Panel.Waypoint().GetValue());
			const float PinH = 25.f * S;
			PinBox = FBox2D(Tip - FVector2D(PinH * 0.40, PinH * 1.08), Tip + FVector2D(PinH * 0.40, PinH * 0.14));
			AddWaypointPin(B, Tip, PinH, P.TealBright, P.Shadow);
			Panel.ReportWaypoint(PinBox);
		}

		for (const FJobMapIcon& Icon : Icons)
		{
			const FVector2D& C = Icon.At;
			if (Icon.Kind == EJobMapIcon::Camp || Icon.Kind == EJobMapIcon::Relay || Icon.Kind == EJobMapIcon::Gate || Icon.Kind == EJobMapIcon::West)
			{
				bool bFocus = false, bOver = false;
				if (Icon.Kind == EJobMapIcon::Camp || Icon.Kind == EJobMapIcon::Relay) // the two places to travel to can be chosen here too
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
				else if (Icon.Kind == EJobMapIcon::West) DrawWestPlaceGlyph(B, Icon.Place, C, 5.8f * S, P.Ivory, P.Amber);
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
			if (Icon.bAlso) B.AddArc(C, Icon.R + 3.2f * S, 0.f, 360.f, 36, 1.6f * S, P.AmberBright);
			if (Icon.bGoal) // a ring with four points, which nothing else on the map has
			{
				const float Around = Icon.R + (5.f + 0.8f * FMath::Sin(Now * 3.f)) * S;
				B.AddArc(C, Around, 0.f, 360.f, 36, 4.f * S, WithAlpha(P.Shadow, 0.6f));
				B.AddArc(C, Around, 0.f, 360.f, 36, 2.f * S, P.AmberBright);
				for (const FVector2D& Out : { FVector2D(1, 0), FVector2D(0, 1), FVector2D(-1, 0), FVector2D(0, -1) })
					B.AddBackedStroke(C + Out * Around, C + Out * (Around + 4.f * S), 2.f * S, P.AmberBright, P.Shadow);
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
				if (!Body || !WestReach::Contains(FVector2D(Body->GetActorLocation()), -300.0)) continue; // in the Foundry
				const FVector2D FriendAt = Spot(FVector2D(Body->GetActorLocation()));
				B.AddDiamond(FriendAt, 5.4f * S, P.Shadow);
				B.AddDiamond(FriendAt, 3.8f * S, P.AllyCrest);
			}
		if (bHere) B.AddBearingDart(Inside(Spot(MyXY), 8.0 * S), FVector2D(Me.GetActorForwardVector()).GetSafeNormal(), 9.f * S, P.Ivory, P.Shadow);

		// ---- names, where they cover no symbol, no other name and not the compass. The next step is named first, then places, then the cart.
		TArray<FBox2D, TInlineAllocator<32>> Taken;
		for (const FJobMapIcon& Icon : Icons)
		{
			const double Reach = Icon.R + (Icon.bGoal ? 9.0 * S : Icon.bAlso ? 4.0 * S : 1.0);
			const FVector2D Grip(Reach, Reach);
			Taken.Add(FBox2D(Icon.At - Grip, Icon.At + Grip));
		}
		if (bHere) Taken.Add(FBox2D(Spot(MyXY) - FVector2D(8.0 * S, 8.0 * S), Spot(MyXY) + FVector2D(8.0 * S, 8.0 * S)));
		const FVector2D Rose = Spot(FJobMapCover::RoseAt());
		const double RoseR = FJobMapCover::RoseR * Zoom;
		Taken.Add(FBox2D(Rose - FVector2D(RoseR, RoseR + 14.0 * S), Rose + FVector2D(RoseR, RoseR)));

		if (Panel.Waypoint().IsSet()) Taken.Add(PinBox);

		// A name goes on open ground if it can, and over one of Sunreach's roofs only when there is nowhere else.
		TArray<FBox2D, TInlineAllocator<8>> Roofs;
		for (const SunreachTown::EBuilding Which : { SunreachTown::Hall, SunreachTown::House, SunreachTown::Bunks, SunreachTown::Trader, SunreachTown::Tower })
		{
			const SunreachTown::FBuilding& Roof = SunreachTown::Buildings[Which];
			const double C = FMath::Abs(FMath::Cos(FMath::DegreesToRadians(Roof.Yaw))), Sn = FMath::Abs(FMath::Sin(FMath::DegreesToRadians(Roof.Yaw)));
			const FVector2D Half = FVector2D(C * Roof.HalfX + Sn * Roof.HalfY, Sn * Roof.HalfX + C * Roof.HalfY) * Zoom;
			const FVector2D Middle = Spot(FVector2D(Roof.X, Roof.Y));
			Roofs.Add(FBox2D(Middle - Half * 0.7, Middle + Half * 0.7));
		}

		struct FTag { const FJobMapIcon* Icon; FVector2D At; };
		TArray<FTag, TInlineAllocator<12>> Tags;
		const float Pt = FMath::Max(9.2f * S, 8.f);
		for (const FJobMapIcon& Icon : Icons)
		{
			const FVector2D Size = Text.Measure(Icon.Say, Pt, EWeight::Bold);
			const double Gap = Icon.R + (Icon.bGoal ? 13.0 : Icon.Kind == EJobMapIcon::Cart ? 10.0 : Icon.bAlso ? 8.0 : 5.0) * S;
			const FVector2D Tries[] = {
				FVector2D(Gap, -Size.Y * 0.5), FVector2D(-Gap - Size.X, -Size.Y * 0.5), FVector2D(-Size.X * 0.5, -Gap - Size.Y), FVector2D(-Size.X * 0.5, Gap),
				FVector2D(-Icon.R, -Gap - Size.Y), FVector2D(Icon.R - Size.X, -Gap - Size.Y), FVector2D(-Icon.R, Gap), FVector2D(Icon.R - Size.X, Gap),
				FVector2D(-Size.X * 0.5, -Gap - Size.Y - 7.0 * S), FVector2D(-Size.X * 0.5, Gap + 7.0 * S) };
			// Above or below a western place, so that its name stays off the road and paths that run through it.
			const int32 First = Icon.Kind == EJobMapIcon::West ? 2 : 0;
			for (int32 Try = 0; Try < 2 * UE_ARRAY_COUNT(Tries); ++Try)
			{
				const int32 Turn = Try % UE_ARRAY_COUNT(Tries);
				const bool bOffRoofs = Try < UE_ARRAY_COUNT(Tries);
				const FVector2D From = Icon.At + Tries[(Turn + First) % UE_ARRAY_COUNT(Tries)];
				const FBox2D Box(From - FVector2D(3.0 * S, 0.0), From + Size + FVector2D(3.0 * S, 0.0));
				if (Box.Min.X < X + 6.f * S || Box.Min.Y < Y + 6.f * S || Box.Max.X > X + Width - 6.f * S || Box.Max.Y > Y + High - 6.f * S) continue;
				if (Taken.ContainsByPredicate([&Box](const FBox2D& Other) { return Other.Intersect(Box); })) continue;
				if (bOffRoofs && Roofs.ContainsByPredicate([&Box](const FBox2D& Other) { return Other.Intersect(Box); })) continue;
				Taken.Add(Box);
				Tags.Add({ &Icon, From });
				B.AddRect(float(Box.Min.X), float(Box.Min.Y), float(Box.Max.X - Box.Min.X), float(Box.Max.Y - Box.Min.Y), SRGB(9, 17, 18, 0.72f));
				break;
			}
		}
		// How far the pin is, if the names left room. The corner of the page always says it.
		FString PinSay;
		FVector2D PinSayAt = FVector2D::ZeroVector;
		if (bHere && Panel.Waypoint().IsSet())
		{
			const FString Far = JobMetres(Me.GetActorLocation(), FVector(Panel.Waypoint().GetValue(), 0.0));
			const FVector2D Size = Text.Measure(Far, Pt, EWeight::Bold), Middle = PinBox.GetCenter(), Half = PinBox.GetExtent();
			const double Gap = 5.0 * S;
			for (const FVector2D& Try : { FVector2D(Half.X + Gap, -Size.Y * 0.8), FVector2D(-Half.X - Gap - Size.X, -Size.Y * 0.8), FVector2D(-Size.X * 0.5, Half.Y + 2.0 * S), FVector2D(-Size.X * 0.5, -Half.Y - 2.0 * S - Size.Y) })
			{
				const FVector2D From = Middle + Try;
				const FBox2D Box(From - FVector2D(3.0 * S, 0.0), From + Size + FVector2D(3.0 * S, 0.0));
				if (Box.Min.X < X || Box.Min.Y < Y || Box.Max.X > X + Width || Box.Max.Y > Y + High) continue;
				if (Taken.ContainsByPredicate([&Box](const FBox2D& Other) { return Other.Intersect(Box); })) continue;
				B.AddRect(float(Box.Min.X), float(Box.Min.Y), float(Box.Max.X - Box.Min.X), float(Box.Max.Y - Box.Min.Y), SRGB(9, 17, 18, 0.72f));
				PinSay = Far;
				PinSayAt = From;
				break;
			}
		}
		B.Flush(Text.Canvas);
		if (!PinSay.IsEmpty()) Text.Draw(PinSay, float(PinSayAt.X), float(PinSayAt.Y), Pt, P.TealBright, EWeight::Bold, 0.f, 0.f, 0.f, 0.9f);
		for (const FTag& Tag : Tags) Text.Draw(Tag.Icon->Say, float(Tag.At.X), float(Tag.At.Y), Pt, Tag.Icon->Ink, EWeight::Bold, 0.f, 0.f, 0.f, 0.9f);

		// ---- lettering on the page, outside the land
		Text.Draw(TEXT("N"), float(Rose.X), float(Rose.Y - RoseR) - 1.f * S, 9.f * S, P.AmberBright, EWeight::Bold, 0.5f, 1.f);
		const FVector2D Foot = Spot(FJobMapCover::ScaleAt());
		Text.Draw(TEXT("0"), float(Foot.X), float(Foot.Y) - 1.f * S, 8.f * S, P.IvorySoft, EWeight::Regular, 0.f, 1.f);
		Text.Draw(TEXT("20 m"), float(Foot.X + 2000.0 * Zoom), float(Foot.Y) - 1.f * S, 8.f * S, P.IvorySoft, EWeight::Regular, 1.f, 1.f);
		const FVector2D Title = Spot(FVector2D(FJobMapGround::East - 230.f, FJobMapGround::North + 190.f));
		Text.Draw(TEXT("EMERALD REACH"), float(Title.X), float(Title.Y), 9.6f * S, P.IvorySoft, EWeight::Bold, 1.f, 0.f, 0.8f * S);
	}

#include "HuntFieldJournal.inl"
