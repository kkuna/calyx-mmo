// The bearing ribbon, top centre: a split pine needle either side of a receiver ring, turning with the camera.
// Included inside namespace CalyxHuntHUD (HuntHUD.cpp) after HuntWayfinding.inl and HuntJobsHUD.inl.
// North is -Y and east is +X, as on the map and the minimap. Everything fits between TopY and TopY + 56 * S.

	/** Most urgent first. This is also the order in which marks claim room on the ribbon. */
	enum class EBearingMark : uint8 { Threat, GoldRing, Downed, Goal, Boss, OtherGoal, Waypoint, Ally, Fallen, Gate, Camp, Relay, West };

	struct FBearingMark
	{
		EBearingMark Kind = EBearingMark::Goal;
		float Rel = 0.f; // degrees right of the camera. Beyond 180 is the far-side copy of something directly behind.
		float Alpha = 1.f;
		FLinearColor Ink = FLinearColor::White;
		EWestPlace Place = EWestPlace::Lookout;
		bool bBeacon = false; // a downed ally under a Revive Beacon
	};

	static FHudScreenRect BearingRibbonRect(float ViewW, float TopY, float S)
	{
		const float Half = FMath::Min(ViewW * 0.18f, 300.f * S);
		return { ViewW * 0.5f - Half, TopY, ViewW * 0.5f + Half, TopY + 56.f * S };
	}

	/** A line with feathered sides. Canvas triangles have no anti-aliasing, so hard thin lines would shimmer as the camera turns. */
	static void AddBearingThread(FTriBatch& B, TConstArrayView<FVector2D> Line, float FromW, float ToW, const FLinearColor& From, const FLinearColor& To)
	{
		FVector2D LastSide = FVector2D::ZeroVector;
		FLinearColor LastInk = From;
		for (int32 I = 0; I < Line.Num(); ++I)
		{
			const float T = float(I) / FMath::Max(1, Line.Num() - 1);
			const float Wide = FMath::Lerp(FromW, ToW, T);
			const FVector2D Along = (Line[FMath::Min(I + 1, Line.Num() - 1)] - Line[FMath::Max(I - 1, 0)]).GetSafeNormal();
			const FVector2D Side = FVector2D(-Along.Y, Along.X) * FMath::Max(Wide, 1.f);
			const FLinearColor Ink = WithAlpha(FMath::Lerp(From, To, T * T), FMath::Min(Wide, 1.f));
			if (I > 0)
				for (const double Hand : { -1.0, 1.0 })
					B.AddQuad(Line[I - 1], Line[I], Line[I] + Side * Hand, Line[I - 1] + LastSide * Hand, LastInk, Ink, WithAlpha(Ink, 0.f), WithAlpha(LastInk, 0.f));
			LastSide = Side;
			LastInk = Ink;
		}
	}

	static void DrawBearingGlyph(FTriBatch& B, const FBearingMark& Mark, const FVector2D& C, float Alpha, float S, float Now)
	{
		const FPalette& P = Colors();
		const float Beat = 0.5f + 0.5f * FMath::Sin(Now * 5.f);
		const float Thin = FMath::Max(1.1f, 1.3f * S);
		const FLinearColor Ink = WithAlpha(Mark.Ink, Alpha), Pale = WithAlpha(P.Ivory, Alpha), Gold = WithAlpha(P.AmberBright, Alpha), Back = WithAlpha(P.Shadow, Alpha);
		AddDisc(B, C, 10.5f * S, 16, WithAlpha(P.Shadow, Alpha * 0.72f), WithAlpha(P.Shadow, 0.f));
		switch (Mark.Kind)
		{
		case EBearingMark::Threat:
			for (const double Hand : { -1.0, 1.0 })
			{
				const FVector2D Needle[] = { C + FVector2D(Hand * 4.4, -5.4) * S, C + FVector2D(Hand * 0.9, 5.0) * S };
				AddBearingThread(B, Needle, (2.4f + 0.7f * Beat) * S, 1.1f * S, Ink, Ink);
			}
			break;
		case EBearingMark::GoldRing:
			B.AddArc(C, (4.8f + 0.5f * Beat) * S, 0.f, 360.f, 20, Thin * 1.25f, Ink);
			B.AddDiamond(C, 1.9f * S, Pale);
			break;
		case EBearingMark::Downed:
			DrawReviveCrossGlyph(B, C, (3.7f + 0.5f * Beat) * S, Ink);
			if (Mark.bBeacon) B.AddArc(C, 6.2f * S, 0.f, 360.f, 20, Thin, Ink);
			break;
		case EBearingMark::Goal:
			B.AddDiamond(C, 5.6f * S, Back);
			B.AddDiamond(C, 4.4f * S, Ink);
			B.AddDiamond(C, 1.7f * S, Pale);
			break;
		case EBearingMark::Boss:
			B.AddBackedDiamondOutline(C, 4.8f * S, Thin, Ink, Back);
			B.AddDiamond(C, 2.2f * S, Gold);
			break;
		case EBearingMark::OtherGoal: B.AddBackedDiamondOutline(C, 3.9f * S, Thin, Ink, Back); break;
		case EBearingMark::Waypoint: AddWaypointPin(B, C + FVector2D(0.0, 6.0 * S), 13.5f * S, Ink, Back); break;
		case EBearingMark::Ally:
			B.AddDiamond(C, 4.2f * S, Back);
			B.AddDiamond(C, 3.1f * S, Ink);
			break;
		case EBearingMark::Fallen: DrawFallenXGlyph(B, C, 3.4f * S, Ink); break;
		case EBearingMark::Gate: DrawPortalGateGlyph(B, C, 5.f * S, Ink, Gold); break;
		case EBearingMark::Camp: DrawCampMapGlyph(B, C, 4.6f * S, Ink, Gold, WithAlpha(Back, 0.5f)); break;
		case EBearingMark::Relay:
			B.AddArc(C, 4.1f * S, 0.f, 360.f, 18, Thin, Ink);
			B.AddDiamond(C, 1.6f * S, Pale);
			break;
		case EBearingMark::West: DrawWestPlaceGlyph(B, Mark.Place, C, 4.8f * S, Ink, Gold); break;
		}
	}

	/**
	 * Draws the ribbon and returns its lower edge. Marks sit above the line and letters below it. There are no names or distances.
	 * Goals, the player's own pin, allies and threats outside the ribbon's arc wait at the nearer end with a dart. Landmarks only show inside it.
	 * ThreatLoc is an attack winding up out of view, or null.
	 */
	static float DrawBearingRibbon(FTriBatch& B, const FTextDrawer& Text, const ACalyxCharacter* Me,
		TConstArrayView<const ACalyxCharacter*> LiveChars, const FMinimapContext& Ctx,
		float ViewW, float TopY, float S, float Now, const FVector* ThreatLoc = nullptr, bool bThreatGold = false)
	{
		constexpr float HalfArc = 80.f; // degrees from the middle to either end
		constexpr int32 MostAllies = 6; // the rest become dots on the line
		const FPalette& P = Colors();
		const FHudScreenRect Area = BearingRibbonRect(ViewW, TopY, S);
		const float MarkS = FMath::Max(1.2f * S, 0.92f); // marks stop shrinking before the line does
		const float MidX = ViewW * 0.5f, Half = (Area.MaxX - Area.MinX) * 0.5f, Limit = Half - 11.f * MarkS;

		FVector2D Ahead(Ctx.CamFwd.X, Ctx.CamFwd.Y);
		if (!Ahead.Normalize()) Ahead = FVector2D(1.0, 0.0);
		const float Heading = float(FMath::RadiansToDegrees(FMath::Atan2(Ahead.Y, Ahead.X))) + 90.f;

		auto EndFade = [Half](float X) { return 1.f - FMath::SmoothStep(0.66f, 1.f, FMath::Abs(X) / Half); };
		/** A point on the ribbon, Down from its top. It bows slightly, like a horizon. */
		auto Spot = [=](float X, float Down) { return FVector2D(MidX + X, TopY + (Down + 3.5f * FMath::Square(X / Half)) * S); };
		constexpr float MarkRow = 11.f, Rail = 26.f, LetterRow = 43.f;

		// ---- a soft shade with no edges, so the line reads against both sky and cave
		constexpr int32 Steps = 28;
		auto Shade = [&P, Half](float X) { return WithAlpha(P.Shadow, 0.36f * FMath::Square(1.f - FMath::Square(X / Half))); };
		for (int32 I = 0; I < Steps; ++I)
		{
			const float X0 = Half * (2.f * I / Steps - 1.f), X1 = Half * (2.f * (I + 1) / Steps - 1.f);
			const FLinearColor Shade0 = Shade(X0), Shade1 = Shade(X1);
			for (const float Edge : { -2.f, 54.f })
				B.AddQuad(Spot(X0, Rail), Spot(X1, Rail), Spot(X1, Edge), Spot(X0, Edge), Shade0, Shade1, WithAlpha(Shade1, 0.f), WithAlpha(Shade0, 0.f));
		}

		// ---- the split needle: a long ivory strand and a shorter gold one leaving it
		for (const float Hand : { -1.f, 1.f })
		{
			FVector2D Long[14], Short[14];
			for (int32 I = 0; I < 14; ++I)
			{
				const float T = I / 13.f;
				Long[I] = Spot(Hand * FMath::Lerp(6.5f * S, Half, T), Rail);
				Short[I] = Spot(Hand * FMath::Lerp(6.5f * S, Half * 0.56f, T), Rail + 6.f * T);
			}
			AddBearingThread(B, Long, 4.5f * S, 2.5f * S, WithAlpha(P.Shadow, 0.8f), WithAlpha(P.Shadow, 0.f));
			AddBearingThread(B, Short, 1.7f * S, 0.5f * S, P.Amber, WithAlpha(P.Amber, 0.f));
			AddBearingThread(B, Long, 1.7f * S, 0.7f * S, P.Ivory, WithAlpha(P.Ivory, 0.f));
		}

		// ---- a tick each 22.5 degrees. The four cardinal ones split in two.
		float LetterX[4];
		for (int32 I = 0; I < 16; ++I)
		{
			const float X = FMath::FindDeltaAngleDegrees(Heading, I * 22.5f) / HalfArc * Half;
			if (I % 4 == 0) LetterX[I / 4] = X;
			if (FMath::Abs(X) >= Half) continue;
			const float Tall = I % 4 == 0 ? 7.f : I % 2 == 0 ? 5.5f : 3.2f;
			const FLinearColor Ink = WithAlpha(I == 0 ? P.AmberBright : P.Ivory, EndFade(X) * FMath::SmoothStep(7.f * S, 15.f * S, FMath::Abs(X)) * (I % 2 ? 0.6f : 0.9f));
			for (const float Lean : { -1.6f, 1.6f })
			{
				const bool bSplit = I % 4 == 0;
				if (!bSplit && Lean > 0.f) break;
				const FVector2D Needle[] = { Spot(X, Rail), Spot(X, Rail - Tall) + FVector2D(bSplit ? Lean * S : 0.f, 0.0) };
				AddBearingThread(B, Needle, 1.4f * S, 0.9f * S, Ink, Ink);
			}
		}

		// ---- the receiver ring, open to whatever lies ahead
		{
			FVector2D Ring[19];
			for (int32 I = 1; I < 18; ++I)
			{
				const float Turn = FMath::DegreesToRadians(-52.f + 284.f * (I - 1) / 16.f);
				Ring[I] = Spot(0.f, Rail) + FVector2D(FMath::Cos(Turn), FMath::Sin(Turn)) * (4.8 * S);
			}
			Ring[0] = Ring[1] + FVector2D(0.7, -3.0) * S;
			Ring[18] = Ring[17] + FVector2D(-0.7, -3.0) * S;
			AddBearingThread(B, Ring, 3.6f * S, 3.6f * S, WithAlpha(P.Shadow, 0.7f), WithAlpha(P.Shadow, 0.7f));
			AddBearingThread(B, Ring, 1.6f * S, 1.6f * S, P.AmberBright, P.AmberBright);
			B.AddDiamond(Spot(0.f, Rail), 1.6f * S, P.Ivory);
		}

		// ---- what there is to point at
		TArray<FBearingMark, TInlineAllocator<48>> Marks;
		auto Add = [&](EBearingMark Kind, const FVector& At, const FLinearColor& Ink, float Gone, float Full) -> FBearingMark*
		{
			const FVector2D Away(At.X - Ctx.PlayerLoc.X, At.Y - Ctx.PlayerLoc.Y);
			FBearingMark Mark;
			Mark.Kind = Kind;
			Mark.Ink = Ink;
			Mark.Alpha = FMath::SmoothStep(Gone, Full, float(Away.Size())); // a bearing means little once you are there
			Mark.Rel = FMath::FindDeltaAngleDegrees(Heading, float(FMath::RadiansToDegrees(FMath::Atan2(Away.Y, Away.X))) + 90.f);
			if (Mark.Alpha < 0.02f || (Kind >= EBearingMark::Gate && FMath::Abs(Mark.Rel) >= HalfArc)) return nullptr;
			return &Marks[Marks.Add(Mark)];
		};

		if (ThreatLoc) Add(EBearingMark::Threat, *ThreatLoc, bThreatGold ? P.AmberBright : P.EmberBright, 0.f, 1.f);
		if (Ctx.bHasObjective)
		{
			const EBearingMark Kind = Ctx.bObjectiveGoldRing ? EBearingMark::GoldRing : Ctx.bObjectiveBoss ? EBearingMark::Boss : EBearingMark::Goal;
			Add(Kind, Ctx.ObjectiveLoc, Kind == EBearingMark::Boss ? P.EmberBright : P.AmberBright, 180.f, 420.f);
		}
		for (const FVector& Goal : Ctx.OtherGoals) Add(EBearingMark::OtherGoal, Goal, P.AmberBright, 180.f, 420.f);
		const ACalyxController* Guest = Me ? Me->GetController<ACalyxController>() : nullptr;
		if (Guest && Guest->Jobs && !Ctx.bInFoundry && Guest->Jobs->Waypoint().IsSet()) // after every goal, so it is the pin that steps aside
			Add(EBearingMark::Waypoint, FVector(Guest->Jobs->Waypoint().GetValue(), 0.0), P.TealBright, 180.f, 420.f);

		const ACalyxPlayerState* Self = Me ? Me->GetPlayerState<ACalyxPlayerState>() : nullptr;
		for (const ACalyxCharacter* Friend : LiveChars)
		{
			if (!IsValid(Friend) || Friend == Me || Friend->IsHidden()) continue;
			const FVector At = Friend->GetActorLocation();
			if (FVector::DistSquared2D(At, Ctx.PlayerLoc) > FMath::Square(35000.0)) continue; // in the other zone
			const ACalyxPlayerState* Theirs = Friend->GetPlayerState<ACalyxPlayerState>();
			if (Theirs && (Theirs->IsAway() || Theirs->IsInactive())) continue;
			const UHuntPlayerComponent* Hunt = Friend->Hunt.Get();
			const bool bDowned = Hunt && Hunt->IsDowned();
			const bool bParty = Self && Self->IsInParty() && (Self->IsInSameParty(Theirs) || Self->IsInSamePartyWithGuest(Friend->HuntGuestId()));
			if (!bParty && !(bDowned && Hunt->IsInFoundry())) continue; // anyone down in the Foundry can be helped up
			if (bDowned)
			{
				const UCalyxSupportComponent* Support = Friend->Support.Get();
				const bool bBeacon = Support && Support->BeaconRemaining() > 0.05f;
				if (FBearingMark* Mark = Add(EBearingMark::Downed, At, bBeacon || Hunt->IsBeingRevived() ? P.TealBright : P.EmberBright, 90.f, 220.f)) Mark->bBeacon = bBeacon;
			}
			else if (Hunt && Hunt->IsDefeated()) Add(EBearingMark::Fallen, At, P.Ember, 120.f, 320.f);
			else Add(EBearingMark::Ally, At, Hunt && Hunt->Hp <= 30 ? P.EmberBright : P.AllyCrest, 120.f, 320.f);
		}

		if (Ctx.bInFoundry) Add(EBearingMark::Gate, Ctx.RelayLoc, P.IvorySoft, 250.f, 700.f);
		else
		{
			Add(EBearingMark::Camp, Ctx.CampLoc, P.IvorySoft, 350.f, 900.f);
			Add(EBearingMark::Relay, Ctx.RelayLoc, Ctx.bHasTrail && Ctx.TrailAwakened >= 3 ? P.TealBright : P.Amber, 350.f, 900.f);
			const FVector2D Here(Ctx.PlayerLoc);
			const FWestPlace* Nearest = nullptr;
			if (Here.X < -2600.0)
				for (const FWestPlace& Place : WestPlaces())
					if (!Nearest || FVector2D::DistSquared(Here, Place.At) < FVector2D::DistSquared(Here, Nearest->At)) Nearest = &Place;
			for (const FWestPlace& Place : WestPlaces())
				if (&Place == Nearest || FVector2D::Distance(Here, Place.At) < 4200.0)
					if (FBearingMark* Mark = Add(EBearingMark::West, FVector(Place.At, 0.0), P.IvorySoft, 350.f, 900.f)) Mark->Place = Place.Kind;
		}

		// Directly behind is as far one way as the other, so a mark there fades across from end to end instead of jumping.
		for (int32 I = 0, Count = Marks.Num(); I < Count; ++I)
		{
			const float Behind = FMath::SmoothStep(166.f, 180.f, FMath::Abs(Marks[I].Rel));
			if (Behind <= 0.01f) continue;
			FBearingMark Copy = Marks[I];
			Copy.Rel -= Copy.Rel > 0.f ? 360.f : -360.f;
			Copy.Alpha *= 0.65f * Behind;
			Marks[I].Alpha *= 1.f - 0.35f * Behind;
			Marks.Add(Copy);
		}
		Marks.StableSort([](const FBearingMark& Left, const FBearingMark& Right) { return Left.Kind < Right.Kind; });

		// ---- room for each. One that would cover another steps aside, always to the side it really lies on.
		struct FPlaced { float X = 0.f, True = 0.f; };
		TArray<FPlaced, TInlineAllocator<48>> Placed;
		const float Gap = 13.f * MarkS;
		int32 Allies = 0;
		for (const FBearingMark& Mark : Marks)
		{
			const bool bLandmark = Mark.Kind >= EBearingMark::Gate;
			const bool bAlly = Mark.Kind == EBearingMark::Ally || Mark.Kind == EBearingMark::Fallen;
			const float True = Mark.Rel / HalfArc * Half;
			const bool bOutside = FMath::Abs(True) > Limit;
			const float End = True < 0.f ? -1.f : 1.f;
			float X = FMath::Clamp(True, -Limit, Limit), Step = 0.f;
			bool bRoom = false;
			for (int32 Hop = 0, Most = bLandmark ? 0 : bAlly ? 1 : 4; Hop <= Most && !(bAlly && Allies >= MostAllies); ++Hop)
			{
				const FPlaced* Blocker = Placed.FindByPredicate([X, Gap](const FPlaced& Other) { return FMath::Abs(Other.X - X) < Gap - 0.01f; });
				bRoom = !Blocker;
				if (bRoom) break;
				if (Step == 0.f) Step = bOutside ? -End : True >= Blocker->True ? 1.f : -1.f;
				if (FMath::Abs(Blocker->X + Step * Gap) > Limit + 0.01f) Step = -Step;
				X = Blocker->X + Step * Gap;
			}
			const float Alpha = Mark.Alpha * (bLandmark ? 0.86f * EndFade(True) : bAlly && bOutside ? 0.75f : 1.f);
			if (!bRoom)
			{
				if (!bLandmark && !bOutside) B.AddDiamond(Spot(True, Rail), 2.3f * S, WithAlpha(Mark.Ink, Alpha));
				continue;
			}
			Placed.Add({ X, True });
			if (bAlly) ++Allies;

			const FVector2D C = Spot(X, MarkRow);
			if (!bOutside && !bLandmark && (!bAlly || FMath::Abs(X - True) > S)) // a thread down to the true bearing
			{
				const FVector2D Drop[] = { C + FVector2D(0.0, 6.0 * MarkS), Spot(True, Rail) };
				AddBearingThread(B, Drop, 0.8f * S, 1.5f * S, WithAlpha(Mark.Ink, Alpha * 0.35f), WithAlpha(Mark.Ink, Alpha));
			}
			DrawBearingGlyph(B, Mark, C, Alpha, MarkS, Now);
			if (bOutside && FMath::Abs(X) > Limit - 1.f) B.AddBearingDart(C + FVector2D(End * 8.2f * MarkS, 0.0), FVector2D(End, 0.0), 2.8f * MarkS, WithAlpha(Mark.Ink, Alpha), WithAlpha(P.Shadow, Alpha));
		}
		B.Flush(Text.Canvas);

		static const TCHAR* const Letters[] = { TEXT("N"), TEXT("E"), TEXT("S"), TEXT("W") };
		for (int32 I = 0; I < 4; ++I)
		{
			if (FMath::Abs(LetterX[I]) >= Half) continue;
			const FVector2D At = Spot(LetterX[I], LetterRow);
			Text.Draw(Letters[I], float(At.X), float(At.Y), FMath::Max(8.2f, 10.2f * S), WithAlpha(I == 0 ? P.AmberBright : P.Ivory, EndFade(LetterX[I])),
				EWeight::Bold, 0.5f, 0.5f, 0.f, 0.9f);
		}
		return Area.MaxY;
	}
