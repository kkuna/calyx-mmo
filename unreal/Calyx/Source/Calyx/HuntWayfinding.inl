// Part 7 desktop wayfinding, circular minimap, upgraded party frames, non-overlapping boss valve row,
// and optional bounded recent combat log. Included inside namespace CalyxHuntHUD (HuntHUD.cpp).
// Reuses FPalette, Colors(), SRGB(), WithAlpha(), FTriBatch, FTextDrawer, EWeight, DrawKeycap,
// MeasureKeycapWidth, FitTextToWidth, DrawBeaconGlyph, DrawLoomGlyph, DrawReviveCrossGlyph,
// DrawPortalGateGlyph, DrawTelegraphShapeGlyph, DrawElementalStatusChips, FHudKeyLabels,
// ECombatLogKind, FCombatLogEntry, FHudState, and FBullTrack.

	// ------------------------------------------------------------------ Zero-alloc geometry & text helpers

	/** Filled circle / radial-shaded disc added directly into the shared frame triangle batch. */
	static void AddDisc(FTriBatch& B, const FVector2D& Center, float Radius, int32 Segs,
		const FLinearColor& InnerCol, const FLinearColor& OuterCol)
	{
		if (Radius <= 0.25f || Segs < 6 || (InnerCol.A <= 0.001f && OuterCol.A <= 0.001f))
		{
			return;
		}
		const float Step = (2.f * PI) / static_cast<float>(Segs);
		FVector2D Prev = Center + FVector2D(Radius, 0.0);
		for (int32 I = 1; I <= Segs; ++I)
		{
			const float Ang = Step * static_cast<float>(I);
			const FVector2D Cur = Center + FVector2D(FMath::Cos(Ang) * Radius, FMath::Sin(Ang) * Radius);
			B.AddTri(Center, Prev, Cur, InnerCol, OuterCol, OuterCol);
			Prev = Cur;
		}
	}

	/** Zero-allocation ellipsis clipper into a caller-owned stack buffer. */
	static FStringView FitViewToBuffer(const FTextDrawer& Text, FStringView Input,
		float PtSize, EWeight Weight, float Tracking, float MaxWidth,
		TCHAR* OutBuf, int32 OutCap)
	{
		if (Input.IsEmpty() || MaxWidth <= 8.f || !OutBuf || OutCap <= 2)
		{
			return FStringView();
		}
		if (static_cast<float>(Text.Measure(Input, PtSize, Weight, Tracking).X) <= MaxWidth)
		{
			return Input;
		}

		const FStringView Ellipsis(TEXT("\u2026"));
		const float EllipsisW = static_cast<float>(Text.Measure(Ellipsis, PtSize, Weight, Tracking).X);
		const float TargetW = FMath::Max(4.f, MaxWidth - EllipsisW);

		int32 Lo = 0;
		int32 Hi = FMath::Min(Input.Len(), OutCap - 2);
		while (Lo < Hi)
		{
			const int32 Mid = (Lo + Hi + 1) / 2;
			if (static_cast<float>(Text.Measure(Input.Left(Mid), PtSize, Weight, Tracking).X) <= TargetW)
			{
				Lo = Mid;
			}
			else
			{
				Hi = Mid - 1;
			}
		}

		while (Lo > 0 && FChar::IsWhitespace(Input[Lo - 1]))
		{
			--Lo;
		}

		int32 Pos = 0;
		for (int32 I = 0; I < Lo && Pos < OutCap - 2; ++I)
		{
			OutBuf[Pos++] = Input[I];
		}
		OutBuf[Pos++] = TEXT('\u2026');
		OutBuf[Pos] = TEXT('\0');
		return FStringView(OutBuf, Pos);
	}

	/** Minimal diagonal X glyph for defeated / fallen party members (color-blind distinct from downed cross). */
	static void DrawFallenXGlyph(FTriBatch& B, const FVector2D& C, float R, const FLinearColor& Col)
	{
		const float D = R * 0.78f;
		const float Thick = FMath::Max(1.25f, R * 0.30f);
		B.AddStroke(C + FVector2D(-D, -D), C + FVector2D(D, D), Thick, Col);
		B.AddStroke(C + FVector2D(-D,  D), C + FVector2D(D, -D), Thick, Col);
	}

	/** Minimal Sunreach camp awning / hearth chevron glyph for the circular minimap. */
	static void DrawCampMapGlyph(FTriBatch& B, const FVector2D& C, float R,
		const FLinearColor& RoofCol, const FLinearColor& HearthCol, const FLinearColor& Back)
	{
		const float Thick = FMath::Max(1.25f, R * 0.28f);
		const FVector2D Apex = C + FVector2D(0.0, -R * 0.86f);
		const FVector2D Left = C + FVector2D(-R * 0.92f, R * 0.56f);
		const FVector2D Right = C + FVector2D( R * 0.92f, R * 0.56f);
		B.AddBackedStroke(Left, Apex, Thick, RoofCol, Back);
		B.AddBackedStroke(Apex, Right, Thick, RoofCol, Back);
		B.AddDiamond(C + FVector2D(0.0, R * 0.26f), R * 0.38f, HearthCol);
	}

	/**
	 * Gathers live ACalyxCharacter pointers once per frame from GameState->PlayerArray (<=20 entries, zero world scan).
	 * Only falls back to a throttled (2 Hz) actor cache refresh if an online PlayerState has a temporarily null Pawn.
	 */
	static void GatherLiveCharacters(UWorld* World, FHudState& State, float Now,
		const ACalyxCharacter* Me, TArray<const ACalyxCharacter*, TInlineAllocator<24>>& OutChars)
	{
		OutChars.Reset();
		auto TryAdd = [&OutChars](const ACalyxCharacter* Char)
		{
			if (!IsValid(Char) || Char->IsActorBeingDestroyed())
			{
				return;
			}
			for (const ACalyxCharacter* Existing : OutChars)
			{
				if (Existing == Char)
				{
					return;
				}
			}
			OutChars.Add(Char);
		};

		TryAdd(Me);

		bool bAnyOnlineMissingPawn = false;
		if (const AGameStateBase* GS = World ? World->GetGameState() : nullptr)
		{
			for (const TObjectPtr<APlayerState>& RawPS : GS->PlayerArray)
			{
				const ACalyxPlayerState* PS = Cast<ACalyxPlayerState>(RawPS.Get());
				if (!IsValid(PS) || PS->IsActorBeingDestroyed())
				{
					continue;
				}
				if (const ACalyxCharacter* Pawn = Cast<ACalyxCharacter>(PS->GetPawn()))
				{
					TryAdd(Pawn);
				}
				else if (!PS->IsAway() && !PS->IsInactive())
				{
					bAnyOnlineMissingPawn = true;
				}
			}
		}

		if (bAnyOnlineMissingPawn && World)
		{
			if (Now - State.LastCharScanTime >= 0.5f)
			{
				State.LastCharScanTime = Now;
				State.CachedChars.Reset();
				for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
				{
					if (IsValid(*It) && !It->IsActorBeingDestroyed())
					{
						State.CachedChars.Add(*It);
					}
				}
			}
			for (int32 I = State.CachedChars.Num() - 1; I >= 0; --I)
			{
				if (const ACalyxCharacter* Char = State.CachedChars[I].Get())
				{
					TryAdd(Char);
				}
				else
				{
					State.CachedChars.RemoveAtSwap(I);
				}
			}
		}
	}

	/** Resolves a party member's character pawn from the pre-gathered LiveChars array without scanning UWorld. */
	static const ACalyxCharacter* ResolvePartyPawnFromLive(const ACalyxPlayerState* MemberPS,
		const FString& GuestId, TConstArrayView<const ACalyxCharacter*> LiveChars)
	{
		if (MemberPS)
		{
			if (const ACalyxCharacter* Direct = Cast<ACalyxCharacter>(MemberPS->GetPawn()))
			{
				if (IsValid(Direct) && !Direct->IsActorBeingDestroyed())
				{
					return Direct;
				}
			}
		}
		for (const ACalyxCharacter* Char : LiveChars)
		{
			if (!IsValid(Char) || Char->IsActorBeingDestroyed())
			{
				continue;
			}
			if (MemberPS && Char->GetPlayerState<ACalyxPlayerState>() == MemberPS)
			{
				return Char;
			}
			if (!GuestId.IsEmpty() && Char->HuntGuestId() == GuestId)
			{
				return Char;
			}
		}
		return nullptr;
	}

	// ------------------------------------------------------------------ The way west, shared by the minimap and the map

	/** The old road from the hunting ground to West Depot, east to west. Its first stretch is the worn trail in EmeraldReach.cpp. */
	static const TArray<FVector2D>& WestRoadLine()
	{
		static const TArray<FVector2D> Line = []
		{
			TArray<FVector2D> Out;
			for (double X = 200.0; X > WestReach::Road[0].X + 120.0; X -= 240.0) Out.Add(FVector2D(X, 90.0 * FMath::Sin(X * 0.0031)));
			for (const FVector2D& Bend : WestReach::Road) Out.Add(Bend);
			return Out;
		}();
		return Line;
	}

	/** The footpaths as dashes, two points each: camp to the road, the ridge path and the meadow path. */
	static const TArray<FVector2D>& WestPathDashes()
	{
		static const TArray<FVector2D> Dashes = []
		{
			constexpr double On = 130.0, Round = 235.0;
			TArray<FVector2D> Out;
			auto Walk = [&Out](TConstArrayView<FVector2D> Line)
			{
				double Done = 0.0; // along the whole line, so dashes keep their rhythm round corners
				for (int32 K = 1; K < Line.Num(); ++K)
				{
					const FVector2D Step = Line[K] - Line[K - 1];
					const double Long = Step.Size();
					for (double At = 0.0; At < Long - 0.5;)
					{
						const double Phase = FMath::Fmod(Done + At, Round);
						const double Next = FMath::Min(Long, At + FMath::Max(1.0, (Phase < On ? On : Round) - Phase));
						if (Phase < On)
						{
							Out.Add(Line[K - 1] + Step * (At / Long));
							Out.Add(Line[K - 1] + Step * (Next / Long));
						}
						At = Next;
					}
					Done += Long;
				}
			};
			const FVector2D FromCamp[] = { FVector2D(215, -2240), FVector2D(330, -1880), FVector2D(330, -1540), FVector2D(270, -760), FVector2D(190, 40) }; // out through the broken gate
			Walk(FromCamp);
			// Both loops leave the trail while it is still in the old valley, across open meadow.
			const FVector2D ToRidge[] = { FVector2D(-1820, 54), FVector2D(-2420, -860), WestReach::RidgePath[0] };
			const FVector2D ToMeadow[] = { FVector2D(-2300, -68), FVector2D(-2690, 290), WestReach::MeadowPath[0] };
			Walk(ToRidge);
			Walk(ToMeadow);
			Walk(WestReach::RidgePath);
			Walk(WestReach::MeadowPath);
			return Out;
		}();
		return Dashes;
	}

	enum class EWestPlace : uint8 { Lookout, Depot, Cart };
	struct FWestPlace
	{
		EWestPlace Kind = EWestPlace::Lookout;
		ECalJobSite Site = ECalJobSite::None;
		FVector2D At = FVector2D::ZeroVector;
		const TCHAR* Name = TEXT("");
		float Near = 0.f; // standing this close counts as being there
	};
	static TConstArrayView<FWestPlace> WestPlaces()
	{
		static const FWestPlace Places[] = {
			{ EWestPlace::Lookout, ECalJobSite::None, WestReach::Lookout, TEXT("Pine Lookout"), 900.f },
			{ EWestPlace::Depot, ECalJobSite::WestDepot, WestReach::Depot, TEXT("West Depot"), 1300.f },
			{ EWestPlace::Cart, ECalJobSite::LostCart, WestReach::LostCart, TEXT("Lost Cart"), 900.f },
		};
		return Places;
	}

	/** A pine, a gabled shed or a cart wheel with its broken shaft. */
	static void DrawWestPlaceGlyph(FTriBatch& B, EWestPlace Kind, const FVector2D& C, float R, const FLinearColor& Ink, const FLinearColor& Accent)
	{
		const float Thick = FMath::Max(1.1f, R * 0.24f);
		if (Kind == EWestPlace::Lookout)
		{
			B.AddStroke(C + FVector2D(0.0, R * 0.5), C + FVector2D(0.0, R), Thick, Accent);
			B.AddTri(C + FVector2D(0.0, -R * 1.05), C + FVector2D(R * 0.58, -R * 0.12), C + FVector2D(-R * 0.58, -R * 0.12), Ink);
			B.AddTri(C + FVector2D(0.0, -R * 0.45), C + FVector2D(R * 0.82, R * 0.6), C + FVector2D(-R * 0.82, R * 0.6), Ink);
		}
		else if (Kind == EWestPlace::Depot)
		{
			const FVector2D Shed[] = { FVector2D(-0.74, 0.8), FVector2D(-0.74, -0.14), FVector2D(0.0, -0.86), FVector2D(0.74, -0.14), FVector2D(0.74, 0.8) };
			for (int32 K = 0; K < 5; ++K) B.AddStroke(C + Shed[K] * R, C + Shed[(K + 1) % 5] * R, Thick, Ink);
			B.AddRect(float(C.X) - R * 0.24f, float(C.Y) + R * 0.12f, R * 0.48f, R * 0.68f, Accent);
		}
		else
		{
			const FVector2D Hub = C + FVector2D(-R * 0.16, R * 0.1);
			B.AddArc(Hub, R * 0.7f, 0.f, 360.f, 16, Thick, Ink);
			for (const FVector2D& Spoke : { FVector2D(0.34, 0.6), FVector2D(0.6, -0.34) }) B.AddStroke(Hub - Spoke * R, Hub + Spoke * R, Thick * 0.7f, Ink);
			B.AddStroke(Hub + FVector2D(R * 0.5, -R * 0.5), C + FVector2D(R, -R * 0.92), Thick, Accent);
		}
	}

	/** The part of a line that lies inside a disc. From and To are measured from its middle. */
	static void AddStrokeInDisc(FTriBatch& B, const FVector2D& C, double R, const FVector2D& From, const FVector2D& To, float Thickness, const FLinearColor& Color)
	{
		const FVector2D Along = To - From;
		const double Long = Along.SizeSquared();
		if (Long < 1.e-6) return;
		const double Closest = -FVector2D::DotProduct(From, Along) / Long;
		const double Room = Closest * Closest - (From.SizeSquared() - R * R) / Long;
		if (Room <= 0.0) return;
		const double Wing = FMath::Sqrt(Room);
		const double In = FMath::Max(0.0, Closest - Wing), Out = FMath::Min(1.0, Closest + Wing);
		if (In < Out) B.AddStroke(C + From + Along * In, C + From + Along * Out, Thickness, Color);
	}

	// ------------------------------------------------------------------ Top-Right Quiet Circular Minimap

	struct FMinimapContext
	{
		FVector PlayerLoc = FVector::ZeroVector;
		FVector PlayerFwd = FVector::ForwardVector;
		FVector CamFwd = FVector::ForwardVector;
		bool bInFoundry = false;
		bool bHasTrail = false;
		int32 TrailAwakened = 0;
		bool bHasObjective = false;
		bool bObjectiveGoldRing = false;
		bool bObjectiveBoss = false;
		bool bObjectiveSalvage = false;
		FVector ObjectiveLoc = FVector::ZeroVector;
		TArray<FVector, TInlineAllocator<2>> OtherGoals; // the rest of the tracked job, when its parts can be done in any order
		FVector CampLoc = FVector::ZeroVector;
		FVector RelayLoc = FVector::ZeroVector;
		FVector ArenaCenter = FVector::ZeroVector;
	};

	/**
	 * Quiet, small top-right circular heading-up minimap:
	 * - Uses real Calyx world coordinates (-Y = North, +X = East toward Relay/Furnace, +Y = South, -X = West).
	 * - Rotating 24-tick compass bezel + N/E/S/W cardinal cues + subtle top heading pip.
	 * - Renders local facing chevron & view cone, party members (standing/downed/reviving),
	 *   Sunreach Camp / Relay Ring (or Foundry Return Gate), and tracked objective marker.
	 * - Zero per-frame heap allocations, zero world-wide scans.
	 * Returns bottom Y coordinate used (including quiet zone/heading caption) and fills OutExclusionRect.
	 */
	static float DrawCircularMinimap(FTriBatch& B, const FTextDrawer& Text,
		const UWorld* World, const ACalyxCharacter* Me,
		TConstArrayView<const ACalyxCharacter*> LiveChars,
		const FMinimapContext& Ctx,
		float RightAnchorX, float TopY, float S, float Now,
		FHudScreenRect& OutExclusionRect)
	{
		const FPalette& P = Colors();

		// Compact circular proportions (~0.65%..1.4% of viewport across 960x540..1440p)
		const float MapR = 49.f * S;
		const float OuterR = 59.f * S;
		const FVector2D C(RightAnchorX - OuterR - 3.f * S, TopY + OuterR + 3.f * S);

		// Horizontal camera basis for heading-up projection (+Right -> +ScreenX, +Fwd -> -ScreenY)
		FVector2D Fwd2D(Ctx.CamFwd.X, Ctx.CamFwd.Y);
		if (!Fwd2D.Normalize())
		{
			Fwd2D = FVector2D(1.0, 0.0);
		}
		const FVector2D Right2D(-Fwd2D.Y, Fwd2D.X);

		const float WorldRangeCm = Ctx.bInFoundry ? 3200.f : 4200.f;
		const float InnerR = MapR - 4.5f * S;

		auto ProjectWorldToMap = [&](const FVector& WorldPos, bool& OutClamped) -> FVector2D
		{
			const FVector2D Delta(WorldPos.X - Ctx.PlayerLoc.X, WorldPos.Y - Ctx.PlayerLoc.Y);
			const double LocalRight = FVector2D::DotProduct(Delta, Right2D);
			const double LocalFwd = FVector2D::DotProduct(Delta, Fwd2D);
			FVector2D Offset(LocalRight * (InnerR / WorldRangeCm), -LocalFwd * (InnerR / WorldRangeCm));
			const double Len = Offset.Size();
			if (Len > InnerR)
			{
				OutClamped = true;
				Offset *= (InnerR / Len);
			}
			else
			{
				OutClamped = false;
			}
			return C + Offset;
		};

		// 1) Subtle radial-shaded slate-pine circular disc & concentric range guide
		AddDisc(B, C, OuterR + 1.5f * S, 36, SRGB(8, 15, 16, 0.56f), SRGB(6, 12, 13, 0.42f));
		AddDisc(B, C, MapR, 36, SRGB(12, 23, 24, 0.74f), SRGB(8, 16, 17, 0.88f));

		// Subtle camera view-cone wedge opening upward toward 12 o'clock
		{
			const float ConeR = MapR * 0.76f;
			const int32 ConeSegs = 6;
			const float HalfConeDeg = 30.f;
			const FLinearColor ConeNear = WithAlpha(P.Ivory, 0.11f);
			const FLinearColor ConeFar = WithAlpha(P.Ivory, 0.0f);
			for (int32 I = 0; I < ConeSegs; ++I)
			{
				const float A0 = FMath::DegreesToRadians(-90.f - HalfConeDeg + (2.f * HalfConeDeg) * (static_cast<float>(I) / ConeSegs));
				const float A1 = FMath::DegreesToRadians(-90.f - HalfConeDeg + (2.f * HalfConeDeg) * (static_cast<float>(I + 1) / ConeSegs));
				B.AddTri(C,
					C + FVector2D(FMath::Cos(A0) * ConeR, FMath::Sin(A0) * ConeR),
					C + FVector2D(FMath::Cos(A1) * ConeR, FMath::Sin(A1) * ConeR),
					ConeNear, ConeFar, ConeFar);
			}
		}

		// Faint mid-range ring (half-radius) & quiet cross hairlines
		B.AddArc(C, MapR * 0.50f, 0.f, 360.f, 28, FMath::Max(0.85f, 0.9f * S), WithAlpha(P.Hairline, 0.45f));
		B.AddStroke(C + FVector2D(-MapR * 0.86f, 0.0), C + FVector2D(MapR * 0.86f, 0.0), FMath::Max(0.8f, 0.85f * S), WithAlpha(P.Hairline, 0.24f));
		B.AddStroke(C + FVector2D(0.0, -MapR * 0.86f), C + FVector2D(0.0, MapR * 0.86f), FMath::Max(0.8f, 0.85f * S), WithAlpha(P.Hairline, 0.24f));

		// The edge of the ground people can walk: a circle round the Foundry yard, or the valley and the western hills in one long oval.
		// Inside it, the road west and the footpaths either side of it.
		{
			const double Zoom = InnerR / WorldRangeCm, ClipR = MapR - 1.5f * S;
			auto Local = [&](const FVector2D& XY)
			{
				const FVector2D Delta = XY - FVector2D(Ctx.PlayerLoc);
				return FVector2D(FVector2D::DotProduct(Delta, Right2D) * Zoom, -FVector2D::DotProduct(Delta, Fwd2D) * Zoom);
			};
			constexpr int32 EdgeSegs = 36; // even, so both ends of the oval get half
			auto EdgeAt = [&Ctx](int32 K)
			{
				// Each half turn is one end. The straight sides are the steps between them.
				const bool bWest = K % (EdgeSegs + 2) > EdgeSegs / 2;
				const float Turn = 2.f * PI * (K % (EdgeSegs + 2) - (bWest ? 1 : 0)) / EdgeSegs - PI * 0.5f;
				const FVector2D Out(FMath::Cos(Turn), FMath::Sin(Turn));
				return Ctx.bInFoundry ? FVector2D(Ctx.ArenaCenter) + Out * BellowBullRules::ArenaRadiusCm : FVector2D(bWest ? -WestReach::Extension : 0.f, 0.f) + Out * WestReach::Radius;
			};
			const FLinearColor EdgeCol = Ctx.bInFoundry ? WithAlpha(P.Amber, 0.34f) : WithAlpha(P.Teal, 0.26f);
			FVector2D Last = Local(EdgeAt(0));
			for (int32 K = 1; K <= EdgeSegs + 2; ++K)
			{
				const FVector2D Next = Local(EdgeAt(K));
				AddStrokeInDisc(B, C, ClipR, Last, Next, FMath::Max(1.f, 1.05f * S), EdgeCol);
				Last = Next;
			}
			if (!Ctx.bInFoundry)
			{
				const TArray<FVector2D>& Dashes = WestPathDashes();
				for (int32 K = 0; K + 1 < Dashes.Num(); K += 2)
					AddStrokeInDisc(B, C, ClipR, Local(Dashes[K]), Local(Dashes[K + 1]), FMath::Max(1.f, 1.1f * S), WithAlpha(P.IvoryMuted, 0.5f));
				const TArray<FVector2D>& Road = WestRoadLine();
				Last = Local(Road[0]);
				for (int32 K = 1; K < Road.Num(); ++K)
				{
					const FVector2D Next = Local(Road[K]);
					AddStrokeInDisc(B, C, ClipR, Last, Next, FMath::Max(1.4f, 1.9f * S), WithAlpha(P.Amber, 0.5f));
					Last = Next;
				}
			}
		}

		// 2) Crisp compass rim + 24 rotating heading ticks (every 15 deg) + fixed 12 o'clock heading caret
		B.AddArc(C, MapR, 0.f, 360.f, 36, FMath::Max(1.1f, 1.25f * S), WithAlpha(P.HairlineHi, 0.80f));
		B.AddArc(C, OuterR + 1.0f * S, 0.f, 360.f, 36, FMath::Max(0.9f, 1.0f * S), WithAlpha(P.Hairline, 0.45f));

		// Fixed top-center heading indicator caret
		{
			const FVector2D Tip = C + FVector2D(0.0, -MapR + 1.5f * S);
			const FVector2D BL = C + FVector2D(-3.2f * S, -MapR - 3.6f * S);
			const FVector2D BR = C + FVector2D( 3.2f * S, -MapR - 3.6f * S);
			B.AddTri(Tip, BL, BR, P.AmberBright);
		}

		// Precomputed cardinal positions for pass 2 text
		struct FCardinalPos
		{
			const TCHAR* Label = TEXT("");
			FVector2D Pos = FVector2D::ZeroVector;
			bool bNorth = false;
		};
		FCardinalPos Cardinals[4];
		static const TCHAR* const CardinalLabels[4] = { TEXT("N"), TEXT("E"), TEXT("S"), TEXT("W") };

		for (int32 TickIdx = 0; TickIdx < 24; ++TickIdx)
		{
			// World clockwise angle from North (-Y): 0=N(0,-1), 90=E(1,0), 180=S(0,1), 270=W(-1,0)
			const float Deg = static_cast<float>(TickIdx) * 15.f;
			const float Rad = FMath::DegreesToRadians(Deg);
			const FVector2D WorldDir(FMath::Sin(Rad), -FMath::Cos(Rad));
			const FVector2D ScreenDir(
				FVector2D::DotProduct(WorldDir, Right2D),
				-FVector2D::DotProduct(WorldDir, Fwd2D));

			const bool bCardinal = (TickIdx % 6) == 0;
			const bool bIntercardinal = (TickIdx % 3) == 0 && !bCardinal;

			if (bCardinal)
			{
				const int32 CardIdx = TickIdx / 6;
				Cardinals[CardIdx].Label = CardinalLabels[CardIdx];
				Cardinals[CardIdx].Pos = C + ScreenDir * (MapR + 5.8f * S);
				Cardinals[CardIdx].bNorth = (CardIdx == 0);
				// Small crisp inward cardinal notch on the circle rim
				B.AddStroke(C + ScreenDir * (MapR - 3.4f * S), C + ScreenDir * (MapR + 0.6f * S),
					FMath::Max(1.2f, 1.35f * S), CardIdx == 0 ? P.AmberBright : WithAlpha(P.IvorySoft, 0.85f));
			}
			else if (bIntercardinal)
			{
				B.AddStroke(C + ScreenDir * (MapR - 2.0f * S), C + ScreenDir * (MapR + 3.2f * S),
					FMath::Max(1.0f, 1.1f * S), WithAlpha(P.IvorySoft, 0.64f));
			}
			else
			{
				B.AddStroke(C + ScreenDir * (MapR + 0.3f * S), C + ScreenDir * (MapR + 2.4f * S),
					FMath::Max(0.85f, 0.9f * S), WithAlpha(P.HairlineHi, 0.48f));
			}
		}

		// 3) Landmarks (Camp & Relay in Reach; Return Gate in Foundry)
		if (Ctx.bInFoundry)
		{
			bool bGateClamped = false;
			const FVector2D GatePos = ProjectWorldToMap(Ctx.RelayLoc, bGateClamped);
			const float Alpha = bGateClamped ? 0.78f : 0.96f;
			DrawPortalGateGlyph(B, GatePos, 4.4f * S, WithAlpha(P.IvorySoft, Alpha), WithAlpha(P.AmberBright, Alpha));
		}
		else
		{
			// Sunreach Camp / Weaver's Terrace
			bool bCampClamped = false;
			const FVector2D CampPos = ProjectWorldToMap(Ctx.CampLoc, bCampClamped);
			const float CampAlpha = bCampClamped ? 0.74f : 0.95f;
			DrawCampMapGlyph(B, CampPos, 4.4f * S, WithAlpha(P.Ivory, CampAlpha), WithAlpha(P.AmberBright, CampAlpha), WithAlpha(P.Shadow, CampAlpha * 0.85f));

			// Broken Relay Ring / Foundry Passage
			bool bRelayClamped = false;
			const FVector2D RelayPos = ProjectWorldToMap(Ctx.RelayLoc, bRelayClamped);
			const float RelayAlpha = bRelayClamped ? 0.76f : 0.96f;
			const FLinearColor RelayCol = (Ctx.bHasTrail && Ctx.TrailAwakened >= 3) ? P.TealBright : P.Amber;
			B.AddDiamond(RelayPos, 5.2f * S, WithAlpha(P.Shadow, RelayAlpha * 0.78f));
			B.AddArc(RelayPos, 3.8f * S, 0.f, 360.f, 14, FMath::Max(1.1f, 1.25f * S), WithAlpha(RelayCol, RelayAlpha));
			B.AddDiamond(RelayPos, 1.6f * S, WithAlpha(P.Ivory, RelayAlpha));

			// Western places show once they are in range. Out on the western road, the nearest one also waits at the rim.
			const FVector2D Here(Ctx.PlayerLoc);
			const FWestPlace* Nearest = nullptr;
			if (Here.X < -2600.0)
				for (const FWestPlace& Place : WestPlaces())
					if (!Nearest || FVector2D::DistSquared(Here, Place.At) < FVector2D::DistSquared(Here, Nearest->At)) Nearest = &Place;
			for (const FWestPlace& Place : WestPlaces())
			{
				bool bPlaceClamped = false;
				const FVector2D PlacePos = ProjectWorldToMap(FVector(Place.At, 0.0), bPlaceClamped);
				if (bPlaceClamped && &Place != Nearest) continue;
				const float PlaceAlpha = bPlaceClamped ? 0.7f : 0.95f;
				AddDisc(B, PlacePos, 6.f * S, 12, WithAlpha(P.Shadow, PlaceAlpha * 0.85f), WithAlpha(P.Shadow, PlaceAlpha * 0.6f));
				DrawWestPlaceGlyph(B, Place.Kind, PlacePos, 4.2f * S, WithAlpha(P.Ivory, PlaceAlpha), WithAlpha(P.AmberBright, PlaceAlpha));
			}
		}

		for (const FVector& Goal : Ctx.OtherGoals)
		{
			bool bGoalClamped = false;
			const FVector2D GoalPos = ProjectWorldToMap(Goal, bGoalClamped);
			B.AddBackedDiamondOutline(GoalPos, 4.2f * S, FMath::Max(1.1f, 1.2f * S), WithAlpha(P.AmberBright, bGoalClamped ? 0.7f : 0.95f), P.Shadow);
		}

		// 4) Tracked Objective Marker (active sleeping beacon, Gold Stack Ring, Alpha Bellow-Bull, or salvage)
		if (Ctx.bHasObjective)
		{
			bool bObjClamped = false;
			const FVector2D ObjPos = ProjectWorldToMap(Ctx.ObjectiveLoc, bObjClamped);
			const float Pulse = 0.75f + 0.25f * FMath::Sin(Now * 5.0f);

			if (Ctx.bObjectiveGoldRing)
			{
				B.AddArc(ObjPos, 5.8f * S, 0.f, 360.f, 16, FMath::Max(1.5f, 1.75f * S), WithAlpha(P.AmberBright, Pulse));
				B.AddDiamond(ObjPos, 2.0f * S, P.Ivory);
			}
			else if (Ctx.bObjectiveBoss)
			{
				B.AddBackedDiamondOutline(ObjPos, 5.2f * S, FMath::Max(1.25f, 1.4f * S), P.EmberBright, P.Shadow);
				B.AddDiamond(ObjPos, 2.5f * S, P.AmberBright);
			}
			else
			{
				const FLinearColor ObjCol = Ctx.bObjectiveSalvage ? P.AmberBright : FMath::Lerp(P.Amber, P.AmberBright, Pulse);
				B.AddDiamond(ObjPos, 5.0f * S, WithAlpha(P.Shadow, 0.85f));
				B.AddDiamond(ObjPos, 3.5f * S, ObjCol);
				B.AddDiamond(ObjPos, 1.5f * S, P.Ivory);
				if (bObjClamped)
				{
					const FVector2D EdgeDir = (ObjPos - C).GetSafeNormal();
					B.AddBearingDart(ObjPos + EdgeDir * (2.6f * S), EdgeDir, 3.4f * S, ObjCol, P.Shadow);
				}
			}
		}

		// 5) Party Member Markers (same party, same zone; zero world scans)
		if (World && Me)
		{
			const ACalyxPlayerState* SelfPS = Me->GetPlayerState<ACalyxPlayerState>();
			const AGameStateBase* GS = World->GetGameState();
			if (SelfPS && SelfPS->IsInParty() && GS)
			{
				const float Pulse = 0.65f + 0.35f * FMath::Sin(Now * 6.5f);
				for (const TObjectPtr<APlayerState>& RawPS : GS->PlayerArray)
				{
					const ACalyxPlayerState* MemberPS = Cast<ACalyxPlayerState>(RawPS.Get());
					if (!IsValid(MemberPS) || MemberPS == SelfPS || MemberPS->IsActorBeingDestroyed()
						|| MemberPS->IsAway() || MemberPS->IsInactive() || !SelfPS->IsInSameParty(MemberPS))
					{
						continue;
					}
					const ACalyxCharacter* Pawn = ResolvePartyPawnFromLive(MemberPS, MemberPS->GetGuestId(), LiveChars);
					if (!Pawn || Pawn == Me || Pawn->IsHidden())
					{
						continue;
					}
					const FVector AllyLoc = Pawn->GetActorLocation();
					// Skip party members in the other zone (Reach vs Foundry are 180,000 cm apart)
					if (FVector::DistSquared2D(AllyLoc, Ctx.PlayerLoc) > FMath::Square(35000.0))
					{
						continue;
					}

					const UHuntPlayerComponent* AllyHunt = Pawn->Hunt.Get();
					const bool bDowned = AllyHunt && AllyHunt->IsDowned();
					const bool bReviving = bDowned && AllyHunt->IsBeingRevived();
					const bool bDefeated = AllyHunt && AllyHunt->IsDefeated();

					bool bAllyClamped = false;
					const FVector2D AllyPos = ProjectWorldToMap(AllyLoc, bAllyClamped);
					const float AllyAlpha = bAllyClamped ? 0.78f : 0.98f;

					if (bDowned || bReviving)
					{
						const FLinearColor CrossCol = bReviving ? P.TealBright : WithAlpha(P.EmberBright, Pulse);
						B.AddDiamond(AllyPos, 4.8f * S, WithAlpha(P.Shadow, 0.88f));
						DrawReviveCrossGlyph(B, AllyPos, 3.6f * S, CrossCol);
					}
					else if (bDefeated)
					{
						DrawFallenXGlyph(B, AllyPos, 3.2f * S, WithAlpha(P.Ember, AllyAlpha));
					}
					else
					{
						const bool bLowHp = AllyHunt && AllyHunt->Hp <= 30;
						const FLinearColor DotCol = bLowHp ? P.EmberBright : P.AllyCrest;
						B.AddDiamond(AllyPos, 4.1f * S, WithAlpha(P.Shadow, AllyAlpha * 0.85f));
						B.AddDiamond(AllyPos, 2.8f * S, WithAlpha(DotCol, AllyAlpha));
					}
				}
			}
		}

		// 6) Local Player Facing Chevron at exact disc center
		{
			FVector2D ActorFwd2D(Ctx.PlayerFwd.X, Ctx.PlayerFwd.Y);
			if (!ActorFwd2D.Normalize())
			{
				ActorFwd2D = Fwd2D;
			}
			const FVector2D PlayerDir(
				FVector2D::DotProduct(ActorFwd2D, Right2D),
				-FVector2D::DotProduct(ActorFwd2D, Fwd2D));
			B.AddBearingDart(C, PlayerDir.IsNearlyZero() ? FVector2D(0.0, -1.0) : PlayerDir, 5.0f * S, P.Ivory, P.Shadow);
		}

		B.Flush(Text.Canvas);

		// 7) Rotating Cardinal Letters (N/E/S/W) around the bezel
		for (int32 I = 0; I < 4; ++I)
		{
			const FCardinalPos& Card = Cardinals[I];
			const float CardPt = Card.bNorth ? FMath::Max(7.2f, 8.2f * S) : FMath::Max(6.8f, 7.3f * S);
			const FLinearColor CardCol = Card.bNorth ? P.AmberBright : WithAlpha(P.IvorySoft, 0.88f);
			Text.Draw(Card.Label, static_cast<float>(Card.Pos.X), static_cast<float>(Card.Pos.Y),
				CardPt, CardCol, EWeight::Bold, 0.5f, 0.5f, 0.1f * S, 0.90f);
		}

		// 8) Compact quiet zone + 8-way cardinal heading whisper below circle (zero debug coordinates)
		static const TCHAR* const Heading8[8] = {
			TEXT("N"), TEXT("NE"), TEXT("E"), TEXT("SE"),
			TEXT("S"), TEXT("SW"), TEXT("W"), TEXT("NW")
		};
		const float HeadingDeg = FRotator::ClampAxis(FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Fwd2D.Y), static_cast<float>(Fwd2D.X))) + 90.f);
		const int32 DirIdx = FMath::FloorToInt((HeadingDeg + 22.5f) / 45.f) & 7;

		const TCHAR* Where = Ctx.bInFoundry ? TEXT("FOUNDRY") : Ctx.PlayerLoc.X < -3600.0 ? TEXT("WESTERN HILLS") : TEXT("THE REACH");
		if (!Ctx.bInFoundry)
		{
			static const TCHAR* const Shouted[] = { TEXT("PINE LOOKOUT"), TEXT("WEST DEPOT"), TEXT("LOST CART") }; // by EWestPlace
			for (const FWestPlace& Place : WestPlaces())
				if (FVector2D::Distance(FVector2D(Ctx.PlayerLoc), Place.At) < Place.Near) Where = Shouted[int32(Place.Kind)];
		}
		TCHAR CaptionBuf[40];
		FCString::Snprintf(CaptionBuf, UE_ARRAY_COUNT(CaptionBuf), TEXT("%s \u00B7 %s"), Where, Heading8[DirIdx]);

		const float CaptionY = static_cast<float>(C.Y) + OuterR + 9.f * S;
		const float CaptionPt = FMath::Max(7.0f, 7.8f * S);
		Text.Draw(FStringView(CaptionBuf), static_cast<float>(C.X), CaptionY, CaptionPt,
			WithAlpha(P.IvorySoft, 0.88f), EWeight::Bold, 0.5f, 0.5f, 0.7f * S, 0.84f);

		const float BottomY = CaptionY + 7.5f * S;
		OutExclusionRect = {
			static_cast<float>(C.X) - OuterR - 8.f * S,
			TopY - 4.f * S,
			RightAnchorX + 4.f * S,
			BottomY + 6.f * S
		};
		return BottomY;
	}

	// ------------------------------------------------------------------ Upgraded Party Frames (Zero Overlap, Health vs Down Distinct)

	/**
	 * Upgraded top-left party frames for 1..20 members across 960x540..1440p & user UI scale:
	 * - Zero world-wide scans and zero TSet/TArray heap allocations (reads GameState->PlayerArray + LiveChars).
	 * - Strictly clamps horizontally against Boss Bar and vertically against Bottom-Left Chat/Vitals.
	 * - Prioritizes Downed & Being-Revived members at top so fallen allies are never clipped even in a 20-player raid.
	 * - Distinguishes Standing / Low HP / Downed / Being Revived / Fallen / Away via both shape glyphs and color/bar semantics.
	 */
	static float DrawDesktopPartyFrames(FTriBatch& B, const FTextDrawer& Text,
		const UWorld* World, const ACalyxCharacter* Me,
		TConstArrayView<const ACalyxCharacter*> LiveChars,
		float PadX, float TopY, float ViewW, float ViewH, float BaseS, float S, float Now,
		bool bInFoundry, bool bHasBossBar, bool bSocialOpen, int32 LocalMaxHp)
	{
		if (!World || !Me)
		{
			return TopY;
		}
		const ACalyxPlayerState* SelfPS = Me->GetPlayerState<ACalyxPlayerState>();
		if (!SelfPS || !SelfPS->IsInParty())
		{
			return TopY;
		}
		const AGameStateBase* GS = World->GetGameState();
		if (!GS)
		{
			return TopY;
		}

		struct FPartyMemberRow
		{
			FString GuestId;
			FString DisplayName;
			bool bIsSelf = false;
			bool bAway = false;
			bool bHasPawn = false;
			bool bInFoundry = false;
			bool bDowned = false;
			bool bDefeated = false;
			bool bBeingRevived = false;
			bool bRescuing = false;
			bool bProtected = false;
			int32 Hp = 100;
			int32 MaxHp = 100;
			int32 ShieldHp = 0;
			bool bBurning = false;
			bool bShocked = false;
			bool bCorrupted = false;
			float BeaconSec = 0.f;
			float DownSecLeft = 0.f;
			float DownProg01 = 0.f;
			float Revive01 = 0.f;
			float ReviveSecLeft = 0.f;
		};

		TArray<FPartyMemberRow, TInlineAllocator<24>> Rows;
		auto FindExistingGuest = [&Rows](const FString& GId) -> int32
		{
			if (GId.IsEmpty())
			{
				return INDEX_NONE;
			}
			for (int32 I = 0; I < Rows.Num(); ++I)
			{
				if (Rows[I].GuestId == GId)
				{
					return I;
				}
			}
			return INDEX_NONE;
		};

		const FString& SelfGuestId = SelfPS->GetGuestId();
		for (const TObjectPtr<APlayerState>& RawPS : GS->PlayerArray)
		{
			const ACalyxPlayerState* PS = Cast<ACalyxPlayerState>(RawPS.Get());
			if (!IsValid(PS) || PS->IsActorBeingDestroyed() || !SelfPS->IsInSameParty(PS))
			{
				continue;
			}
			const FString& GId = PS->GetGuestId();
			const bool bIsSelf = (PS == SelfPS) || (!SelfGuestId.IsEmpty() && GId == SelfGuestId);
			const bool bAway = PS->IsAway() || PS->IsInactive();

			const int32 ExistingIdx = FindExistingGuest(GId);
			if (ExistingIdx != INDEX_NONE)
			{
				// Prefer active/self entry if a reconnecting duplicate PlayerState exists briefly
				if (!bIsSelf && (bAway || !Rows[ExistingIdx].bAway))
				{
					continue;
				}
				Rows.RemoveAt(ExistingIdx);
			}
			if (Rows.Num() >= CalyxParty::MaxPartySize)
			{
				continue;
			}

			FPartyMemberRow& R = Rows.AddDefaulted_GetRef();
			R.GuestId = GId;
			R.bIsSelf = bIsSelf;
			R.bAway = bAway;

			const ACalyxCharacter* Pawn = bIsSelf ? Me : ResolvePartyPawnFromLive(PS, GId, LiveChars);
			R.bHasPawn = (Pawn != nullptr);

			FString Name = PS->GetGuestDisplayName();
			if (Name.IsEmpty() && Pawn)
			{
				Name = Pawn->SeatName();
			}
			if (Name.IsEmpty())
			{
				Name = TEXT("Seeker");
			}
			R.DisplayName = MoveTemp(Name);

			if (Pawn)
			{
				const UHuntPlayerComponent* H = Pawn->Hunt.Get();
				const UCalyxSupportComponent* Sup = Pawn->Support.Get();
				R.bInFoundry = H ? H->IsInFoundry() : BellowBullRules::IsInFoundryYard(Pawn->GetActorLocation());
				const int32 SafeMax = bIsSelf
					? FMath::Max(UHuntPlayerComponent::MaxHp, LocalMaxHp)
					: FMath::Max(UHuntPlayerComponent::MaxHp, H ? H->Hp : UHuntPlayerComponent::MaxHp);
				R.MaxHp = SafeMax;
				R.Hp = H ? FMath::Clamp(H->Hp, 0, SafeMax) : SafeMax;
				R.bDowned = H && H->IsDowned();
				R.bDefeated = H && H->IsDefeated();
				R.bBeingRevived = H && H->IsBeingRevived();
				R.bRescuing = H && H->IsRescuing();
				R.bProtected = H && H->IsInvulnerable();
				if (Sup)
				{
					R.ShieldHp = FMath::Max(0, Sup->Shield());
					R.bBurning = Sup->Burning();
					R.bShocked = Sup->Shocked();
					R.bCorrupted = Sup->Corrupted();
					R.BeaconSec = FMath::Max(0.f, Sup->BeaconRemaining());
				}
				if (R.bDowned)
				{
					R.DownSecLeft = H->DownSecondsLeft();
					R.DownProg01 = H->DownProgress01();
				}
				if (R.bBeingRevived || R.bRescuing)
				{
					R.Revive01 = H->Revive01();
					R.ReviveSecLeft = H->ReviveSecondsLeft();
				}
			}
			else if (!R.bIsSelf)
			{
				R.bAway = true;
			}
		}

		// Preserve visibility for invited members temporarily in reconnect hold
		if (SelfPS->IsInInvitedParty() && Rows.Num() < CalyxParty::MaxPartySize)
		{
			const TArray<FString> AuthIds = SelfPS->GetPartyMemberGuestIds();
			for (const FString& GId : AuthIds)
			{
				if (GId.IsEmpty() || FindExistingGuest(GId) != INDEX_NONE || Rows.Num() >= CalyxParty::MaxPartySize)
				{
					continue;
				}
				FPartyMemberRow& R = Rows.AddDefaulted_GetRef();
				R.GuestId = GId;
				R.DisplayName = TEXT("Member");
				R.bAway = true;
			}
		}

		if (Rows.Num() == 0)
		{
			return TopY;
		}

		// Priority sort: Downed (most urgent timer first) -> Being Revived -> Self -> Low HP -> Standing -> Other Zone -> Away
		auto RowPriority = [bInFoundry](const FPartyMemberRow& R) -> int32
		{
			if (R.bDowned && !R.bBeingRevived) return 0;
			if (R.bBeingRevived) return 1;
			if (R.bIsSelf) return 2;
			if (R.bDefeated) return 3;
			if (!R.bAway && R.Hp * 100 <= FMath::Max(1, R.MaxHp) * 30) return 4;
			if (!R.bAway && R.bHasPawn && R.bInFoundry == bInFoundry) return 5;
			if (!R.bAway) return 6;
			return 7;
		};
		Rows.StableSort([&RowPriority](const FPartyMemberRow& A, const FPartyMemberRow& B)
		{
			const int32 PA = RowPriority(A);
			const int32 PB = RowPriority(B);
			if (PA != PB)
			{
				return PA < PB;
			}
			if (A.bDowned && B.bDowned)
			{
				return A.DownSecLeft < B.DownSecLeft;
			}
			return false;
		});

		const FPalette& P = Colors();
		const int32 TotalCount = Rows.Num();

		int32 DownedCount = 0;
		int32 AwayCount = 0;
		for (const FPartyMemberRow& R : Rows)
		{
			if (R.bDowned) ++DownedCount;
			if (R.bAway) ++AwayCount;
		}

		// Strict horizontal bound: NEVER enter the top-center Boss Bar footprint
		const float BossBarHalfW = bHasBossBar ? (FMath::Min(460.f * S, ViewW * 0.44f) * 0.5f) : 0.f;
		const float AvailW = bHasBossBar
			? FMath::Max(124.f, (ViewW * 0.5f - BossBarHalfW) - PadX - 14.f * S)
			: FMath::Min(330.f * S, ViewW * 0.34f);

		// Strict vertical bound: NEVER collide with bottom-left Chat (open or passive) or Player Vitals
		const float ChatReserve = bSocialOpen ? (345.f * BaseS) : (228.f * BaseS);
		const float VitalsReserve = 128.f * S;
		const float SafeBottomY = ViewH - FMath::Max(ChatReserve, VitalsReserve);
		const float AvailH = SafeBottomY - TopY;

		const float Pad = 5.5f * S;
		const float HeaderH = 17.5f * S;
		const float HeaderPt = FMath::Max(7.6f, 8.5f * S);

		const FLinearColor HeaderAccent = (DownedCount > 0)
			? P.EmberBright
			: (SelfPS->IsInInvitedParty() ? P.TealBright : P.Amber);

		// Extreme tightness fallback (e.g. 960x540 + open chat + hunt prompt): compact 1-line summary chip
		const float MinOneTilePanelH = Pad * 2.f + HeaderH + 4.f * S + 18.f * S;
		if (AvailH < MinOneTilePanelH)
		{
			const float ChipW = FMath::Min(AvailW, 196.f * S);
			const float ChipH = 22.f * S;
			B.AddChamferPanel(PadX, TopY, ChipW, ChipH, 3.f * S, 6.f * S, 6.f * S, 3.f * S,
				WithAlpha(P.ScrimDark, 0.90f), WithAlpha(P.ScrimSoft, 0.84f),
				WithAlpha(DownedCount > 0 ? P.EmberBright : P.Hairline, 0.80f), FMath::Max(1.f, 1.0f * S));
			B.AddDiamond(FVector2D(PadX + 10.f * S, TopY + ChipH * 0.5f), 2.5f * S, HeaderAccent);
			B.Flush(Text.Canvas);

			TCHAR SumBuf[40];
			if (DownedCount > 0)
			{
				FCString::Snprintf(SumBuf, UE_ARRAY_COUNT(SumBuf), TEXT("PARTY \u00B7 %d DOWN / %d"), DownedCount, TotalCount);
			}
			else
			{
				FCString::Snprintf(SumBuf, UE_ARRAY_COUNT(SumBuf), TEXT("PARTY \u00B7 %d MEMBERS"), TotalCount);
			}
			Text.Draw(FStringView(SumBuf), PadX + 18.f * S, TopY + ChipH * 0.5f, HeaderPt,
				DownedCount > 0 ? P.EmberBright : P.Ivory, EWeight::Bold, 0.f, 0.5f, 0.45f * S, 0.78f);
			return TopY + ChipH;
		}

		// Choose 2 columns only when there is enough width so names & status tags never collide
		const bool bCanTwoCol = (TotalCount > 5) && (AvailW >= 232.f * S);
		const int32 Cols = bCanTwoCol ? 2 : 1;
		const float ColGap = (Cols > 1) ? (4.f * S) : 0.f;
		const float DesiredTileW = (Cols == 1) ? (198.f * S) : (148.f * S);
		const float TileW = FMath::Min(DesiredTileW, (AvailW - Pad * 2.f - ColGap) / static_cast<float>(Cols));
		const float PanelW = Pad * 2.f + TileW * static_cast<float>(Cols) + ColGap;

		const float RowGap = (TotalCount > 10) ? (2.5f * S) : (3.0f * S);
		const float TileH = (TotalCount <= 5) ? (25.5f * S) : ((TotalCount <= 10) ? (23.0f * S) : (20.5f * S));

		const int32 NeededRows = (TotalCount + Cols - 1) / Cols;
		const float BaseGridBudget = AvailH - Pad * 2.f - HeaderH - 4.f * S;
		const int32 FitRowsFull = FMath::Max(1, FMath::FloorToInt((BaseGridBudget + RowGap) / (TileH + RowGap)));

		int32 ShownRows = NeededRows;
		int32 HiddenCount = 0;
		float OverflowFooterH = 0.f;
		if (NeededRows > FitRowsFull)
		{
			OverflowFooterH = 15.f * S;
			const float ShrunkBudget = FMath::Max(TileH, BaseGridBudget - OverflowFooterH);
			ShownRows = FMath::Max(1, FMath::FloorToInt((ShrunkBudget + RowGap) / (TileH + RowGap)));
			const int32 MaxShown = ShownRows * Cols;
			HiddenCount = FMath::Max(0, TotalCount - MaxShown);
		}
		const int32 ShownCount = TotalCount - HiddenCount;

		const float GridH = ShownRows * TileH + FMath::Max(0, ShownRows - 1) * RowGap;
		const float PanelH = Pad + HeaderH + 4.f * S + GridH + OverflowFooterH + Pad;

		// Outer chamfered slate-pine container
		B.AddChamferPanel(PadX, TopY, PanelW, PanelH, 3.f * S, 8.f * S, 8.f * S, 3.f * S,
			WithAlpha(P.ScrimDark, 0.88f), WithAlpha(P.ScrimSoft, 0.82f),
			WithAlpha(DownedCount > 0 ? P.Ember : P.Hairline, DownedCount > 0 ? 0.72f : 0.78f),
			FMath::Max(1.f, 1.0f * S));
		B.AddRect(PadX, TopY + 4.f * S, 2.2f * S, PanelH - 8.f * S, WithAlpha(HeaderAccent, 0.90f));
		B.AddDiamond(FVector2D(PadX + Pad + 4.f * S, TopY + Pad + HeaderH * 0.45f), 2.5f * S, HeaderAccent);
		B.AddRect(PadX + Pad, TopY + Pad + HeaderH, PanelW - Pad * 2.f, FMath::Max(1.f, 0.9f * S), WithAlpha(P.Hairline, 0.65f));

		const float GridTopY = TopY + Pad + HeaderH + 4.f * S;
		const float Pulse = 0.55f + 0.45f * FMath::Sin(Now * 6.5f);

		// Pass 1: Batched geometry for visible tiles (with distinct health vs downed/revive/fallen glyphs)
		for (int32 Idx = 0; Idx < ShownCount; ++Idx)
		{
			const FPartyMemberRow& R = Rows[Idx];
			const int32 Col = (Cols == 1) ? 0 : (Idx / ShownRows);
			const int32 Row = (Cols == 1) ? Idx : (Idx % ShownRows);
			const float TX = PadX + Pad + Col * (TileW + ColGap);
			const float TY = GridTopY + Row * (TileH + RowGap);

			const bool bLowHp = (!R.bAway && !R.bDefeated && R.Hp * 100 <= FMath::Max(1, R.MaxHp) * 30);
			FLinearColor FillL = WithAlpha(P.Well, R.bAway ? 0.64f : 0.84f);
			FLinearColor FillR = WithAlpha(P.ScrimDark, R.bAway ? 0.60f : 0.82f);
			FLinearColor Border = WithAlpha(P.Hairline, R.bAway ? 0.40f : 0.65f);
			FLinearColor StripCol = R.bIsSelf ? P.AmberBright : P.AllyCrest;

			if (R.bBeingRevived)
			{
				FillL = WithAlpha(P.TealTint, 0.86f);
				Border = WithAlpha(P.TealBright, 0.74f + 0.24f * Pulse);
				StripCol = P.TealBright;
			}
			else if (R.bDowned)
			{
				const bool bHasBeacon = (R.BeaconSec > 0.05f);
				FillL = bHasBeacon ? WithAlpha(P.TealTint, 0.72f) : SRGB(52, 18, 14, 0.90f);
				Border = bHasBeacon
					? WithAlpha(P.TealBright, 0.76f + 0.22f * Pulse)
					: WithAlpha(P.EmberBright, 0.70f + 0.28f * Pulse);
				StripCol = bHasBeacon ? P.TealBright : P.EmberBright;
			}
			else if (R.bDefeated)
			{
				FillL = SRGB(36, 15, 13, 0.84f);
				Border = WithAlpha(P.Ember, 0.65f);
				StripCol = P.Ember;
			}
			else if (R.bAway)
			{
				StripCol = P.IvoryMuted;
			}
			else if (bLowHp)
			{
				Border = WithAlpha(P.Ember, 0.62f + 0.22f * Pulse);
				StripCol = P.EmberBright;
			}
			else if (R.ShieldHp > 0)
			{
				Border = WithAlpha(P.TealBright, 0.66f);
			}
			else if (R.bIsSelf)
			{
				Border = WithAlpha(P.Amber, 0.55f);
			}

			B.AddChamferPanel(TX, TY, TileW, TileH, 2.5f * S, 2.5f * S, 2.5f * S, 2.5f * S,
				FillL, FillR, Border, FMath::Max(1.f, (R.bDowned || R.bBeingRevived ? 1.2f : 0.95f) * S));
			B.AddRect(TX, TY + 2.f * S, 2.2f * S, TileH - 4.f * S, WithAlpha(StripCol, R.bAway ? 0.55f : 0.96f));

			// Left shape-coded state glyph (unmistakable health vs downed/beacon distinction even without color)
			const float BarH = FMath::Max(2.2f, (TotalCount > 10 ? 2.6f : 3.4f) * S);
			const float LabelY = TY + (TileH - BarH - 2.4f * S) * 0.50f;
			const FVector2D IconC(TX + 8.5f * S, LabelY);
			if (R.bBeingRevived)
			{
				DrawReviveCrossGlyph(B, IconC, 3.1f * S, P.TealBright);
			}
			else if (R.bDowned)
			{
				const bool bHasBeacon = (R.BeaconSec > 0.05f);
				if (bHasBeacon)
				{
					B.AddArc(IconC, 4.3f * S, 0.f, 360.f, 14, FMath::Max(1.0f, 1.15f * S), P.TealBright);
				}
				DrawReviveCrossGlyph(B, IconC, 3.2f * S, bHasBeacon ? P.TealBright : WithAlpha(P.EmberBright, 0.72f + 0.28f * Pulse));
			}
			else if (R.bDefeated)
			{
				DrawFallenXGlyph(B, IconC, 2.9f * S, P.Ember);
			}
			else if (R.bAway)
			{
				B.AddDiamondOutline(IconC, 2.4f * S, FMath::Max(0.95f, 1.0f * S), P.IvoryMuted);
			}
			else if (bLowHp)
			{
				if (R.ShieldHp > 0)
				{
					B.AddDiamondOutline(IconC, 3.6f * S, FMath::Max(0.9f, 1.0f * S), WithAlpha(P.TealBright, 0.90f));
				}
				B.AddDiamond(IconC, 2.7f * S, WithAlpha(P.EmberBright, 0.70f + 0.30f * Pulse));
			}
			else
			{
				if (R.bProtected || R.ShieldHp > 0)
				{
					B.AddDiamondOutline(IconC, 3.4f * S, FMath::Max(0.9f, 1.0f * S), WithAlpha(P.TealBright, 0.85f));
				}
				B.AddDiamond(IconC, 2.3f * S, StripCol);
			}

			// Compact ailment pips (Burn=Ember, Shock=Amber, Corrupt=Violet) tucked next to status glyph
			if (!R.bAway && !R.bDefeated)
			{
				float PipX = TX + 15.2f * S;
				const float PipStep = 5.0f * S;
				if (R.bBurning)
				{
					B.AddDiamond(FVector2D(PipX, LabelY), 2.0f * S, P.EmberBright);
					PipX += PipStep;
				}
				if (R.bShocked)
				{
					B.AddDiamond(FVector2D(PipX, LabelY), 2.0f * S, P.AmberBright);
					PipX += PipStep;
				}
				if (R.bCorrupted)
				{
					B.AddDiamond(FVector2D(PipX, LabelY), 2.0f * S, SRGB(210, 118, 240));
				}
			}

			// Bottom bar: HP + timed absorb Shield overlay (standing), Revive progress, or Bleedout drain
			const float BarX = TX + 5.f * S;
			const float BarW = TileW - 9.f * S;
			const float BarY = TY + TileH - BarH - 2.4f * S;

			B.AddRect(BarX, BarY, BarW, BarH, WithAlpha(P.Well, 0.94f));
			if (R.bBeingRevived)
			{
				const float Frac = FMath::Clamp(R.Revive01, 0.f, 1.f);
				if (Frac > 0.005f)
				{
					B.AddRectGradH(BarX, BarY, BarW * Frac, BarH, P.Teal, P.TealBright);
				}
			}
			else if (R.bDowned)
			{
				const float RemFrac = FMath::Clamp(1.f - R.DownProg01, 0.f, 1.f);
				if (RemFrac > 0.005f)
				{
					B.AddRectGradH(BarX, BarY, BarW * RemFrac, BarH, P.EmberDeep, P.EmberBright);
				}
				// Subtle mid-bar warning tick so bleedout bar looks distinct from standing HP bar
				B.AddRect(BarX + BarW * 0.5f, BarY, FMath::Max(1.f, 1.0f * S), BarH, WithAlpha(P.Well, 0.70f));
			}
			else if (!R.bAway && !R.bDefeated)
			{
				const float HpFrac = FMath::Clamp(static_cast<float>(R.Hp) / static_cast<float>(FMath::Max(1, R.MaxHp)), 0.f, 1.f);
				if (HpFrac > 0.005f)
				{
					const FLinearColor BarL = bLowHp ? P.EmberDeep : (R.bProtected ? P.Teal : P.TealDeep);
					const FLinearColor BarR = bLowHp ? P.EmberBright : (R.bProtected ? P.TealBright : P.Teal);
					B.AddRectGradH(BarX, BarY, BarW * HpFrac, BarH, BarL, BarR);
				}
				if (R.ShieldHp > 0)
				{
					const float ShieldFrac = FMath::Clamp(static_cast<float>(R.ShieldHp) / static_cast<float>(FMath::Max(1, R.MaxHp)), 0.08f, 1.f);
					B.AddRect(BarX, BarY, BarW * ShieldFrac, FMath::Max(1.3f, BarH * 0.45f), WithAlpha(P.TealBright, 0.94f));
				}
			}
		}

		B.Flush(Text.Canvas);

		// Pass 2: Header & member typography
		const float HeaderMidY = TopY + Pad + HeaderH * 0.45f;
		FString PartyTitle = SelfPS->GetPartyLabel();
		if (PartyTitle.IsEmpty())
		{
			PartyTitle = SelfPS->IsInInvitedParty() ? TEXT("PRIVATE PARTY") : TEXT("PARTY");
		}
		else
		{
			PartyTitle = PartyTitle.ToUpper();
		}

		TCHAR CountBuf[32];
		if (DownedCount > 0)
		{
			FCString::Snprintf(CountBuf, UE_ARRAY_COUNT(CountBuf), TEXT("%d DOWN \u00B7 %d"), DownedCount, TotalCount);
		}
		else if (AwayCount > 0 && TotalCount > 1)
		{
			FCString::Snprintf(CountBuf, UE_ARRAY_COUNT(CountBuf), TEXT("%d/%d"), TotalCount - AwayCount, TotalCount);
		}
		else
		{
			FCString::Snprintf(CountBuf, UE_ARRAY_COUNT(CountBuf), TEXT("%d"), TotalCount);
		}

		const FStringView CountView(CountBuf);
		const float RightHeaderW = static_cast<float>(Text.Measure(CountView, HeaderPt, EWeight::Bold, 0.4f * S).X);
		const float MaxTitleW = FMath::Max(38.f * S, PanelW - Pad * 2.f - 14.f * S - RightHeaderW - 8.f * S);
		TCHAR TitleBuf[48];
		const FStringView FittedTitle = FitViewToBuffer(Text, PartyTitle, HeaderPt, EWeight::Bold, 0.65f * S, MaxTitleW, TitleBuf, UE_ARRAY_COUNT(TitleBuf));
		Text.Draw(FittedTitle, PadX + Pad + 11.f * S, HeaderMidY, HeaderPt, P.Ivory, EWeight::Bold, 0.f, 0.5f, 0.65f * S, 0.78f);
		Text.Draw(CountView, PadX + PanelW - Pad, HeaderMidY, HeaderPt,
			DownedCount > 0 ? P.EmberBright : P.TealBright, EWeight::Bold, 1.f, 0.5f, 0.4f * S, 0.78f);

		const float NamePt = (TotalCount > 10) ? FMath::Max(7.2f, 8.1f * S) : FMath::Max(7.6f, 8.7f * S);
		const float TagPt = (TotalCount > 10) ? FMath::Max(6.8f, 7.5f * S) : FMath::Max(7.2f, 8.1f * S);
		const float BarH = FMath::Max(2.2f, (TotalCount > 10 ? 2.6f : 3.4f) * S);

		for (int32 Idx = 0; Idx < ShownCount; ++Idx)
		{
			const FPartyMemberRow& R = Rows[Idx];
			const int32 Col = (Cols == 1) ? 0 : (Idx / ShownRows);
			const int32 Row = (Cols == 1) ? Idx : (Idx % ShownRows);
			const float TX = PadX + Pad + Col * (TileW + ColGap);
			const float TY = GridTopY + Row * (TileH + RowGap);
			const float LabelY = TY + (TileH - BarH - 2.4f * S) * 0.50f;

			TCHAR TagBuf[24];
			FLinearColor RightCol = P.IvorySoft;
			if (R.bAway)
			{
				FCString::Snprintf(TagBuf, UE_ARRAY_COUNT(TagBuf), TEXT("AWAY"));
				RightCol = P.IvoryMuted;
			}
			else if (R.bBeingRevived)
			{
				FCString::Snprintf(TagBuf, UE_ARRAY_COUNT(TagBuf), TEXT("REV %.1fs"), R.ReviveSecLeft);
				RightCol = P.TealBright;
			}
			else if (R.bDowned)
			{
				if (R.BeaconSec > 0.05f)
				{
					FCString::Snprintf(TagBuf, UE_ARRAY_COUNT(TagBuf), TEXT("BCN %.0fs"), FMath::CeilToFloat(R.DownSecLeft));
					RightCol = P.TealBright;
				}
				else
				{
					FCString::Snprintf(TagBuf, UE_ARRAY_COUNT(TagBuf), TEXT("DOWN %.0fs"), FMath::CeilToFloat(R.DownSecLeft));
					RightCol = P.EmberBright;
				}
			}
			else if (R.bDefeated)
			{
				FCString::Snprintf(TagBuf, UE_ARRAY_COUNT(TagBuf), TEXT("FALLEN"));
				RightCol = P.Ember;
			}
			else if (R.bRescuing)
			{
				FCString::Snprintf(TagBuf, UE_ARRAY_COUNT(TagBuf), TEXT("REVIVING"));
				RightCol = P.TealBright;
			}
			else if (R.bHasPawn && R.bInFoundry != bInFoundry)
			{
				FCString::Snprintf(TagBuf, UE_ARRAY_COUNT(TagBuf), TEXT("%s"), R.bInFoundry ? TEXT("YARD") : TEXT("REACH"));
				RightCol = P.Amber;
			}
			else
			{
				FCString::Snprintf(TagBuf, UE_ARRAY_COUNT(TagBuf), TEXT("%d"), R.Hp);
				RightCol = (R.Hp * 100 <= FMath::Max(1, R.MaxHp) * 30) ? P.EmberBright : (R.ShieldHp > 0 ? P.TealBright : P.IvorySoft);
			}

			const int32 AilmentCount = (!R.bAway && !R.bDefeated)
				? (static_cast<int32>(R.bBurning) + static_cast<int32>(R.bShocked) + static_cast<int32>(R.bCorrupted))
				: 0;
			const FStringView TagView(TagBuf);
			const float TagW = static_cast<float>(Text.Measure(TagView, TagPt, EWeight::Bold, 0.25f * S).X);
			const float NameStartX = TX + 14.5f * S + (AilmentCount > 0 ? (AilmentCount * 5.0f + 2.5f) * S : 0.f);
			const float MaxNameW = FMath::Max(20.f * S, (TX + TileW - 4.5f * S - TagW - 5.f * S) - NameStartX);

			TCHAR NameBuf[48];
			const FStringView FittedName = FitViewToBuffer(Text, R.DisplayName, NamePt,
				R.bIsSelf ? EWeight::Bold : EWeight::Regular, 0.15f * S, MaxNameW, NameBuf, UE_ARRAY_COUNT(NameBuf));

			const FLinearColor NameCol = R.bAway ? P.IvoryMuted
				: (R.bDowned ? P.EmberBright : (R.bIsSelf ? P.AmberBright : P.Ivory));
			Text.Draw(FittedName, NameStartX, LabelY, NamePt, NameCol,
				R.bIsSelf ? EWeight::Bold : EWeight::Regular, 0.f, 0.5f, 0.15f * S, 0.78f);
			Text.Draw(TagView, TX + TileW - 4.5f * S, LabelY, TagPt, RightCol,
				EWeight::Bold, 1.f, 0.5f, 0.25f * S, 0.78f);
		}

		if (HiddenCount > 0)
		{
			TCHAR MoreBuf[32];
			FCString::Snprintf(MoreBuf, UE_ARRAY_COUNT(MoreBuf), TEXT("+%d more in party"), HiddenCount);
			Text.Draw(FStringView(MoreBuf), PadX + PanelW * 0.5f, GridTopY + GridH + OverflowFooterH * 0.55f,
				FMath::Max(7.0f, 7.6f * S), P.IvoryMuted, EWeight::Regular, 0.5f, 0.5f, 0.25f * S, 0.72f);
		}

		return TopY + PanelH;
	}

	// ------------------------------------------------------------------ Non-Overlapping Foundry Boss Bar (0/1/2 Broken Valves)

	/**
	 * Top-center compact boss bar for Alpha Bellow-Bull:
	 * - Drops the redundant center status chip that overlapped the right valve 100% readout.
	 * - Renders two spacious side-by-side valve gauges (LEFT VALVE | RIGHT VALVE) legible for 0, 1, or 2 broken valves
	 *   at 960x540, 1280x720, 1600x900, and 1440p without any text overlap.
	 * - Respects player-rebindable Interact key for salvage prompt on defeat.
	 */
	static void DrawDesktopFoundryBossBar(FTriBatch& B, const FTextDrawer& Text,
		const ABellowBull* Bull, const FBullTrack& Track, const FHudKeyLabels& Keys,
		float ViewW, float TopY, float S, float Now,
		int32 GoldSoakers, bool bMeInGoldRing, const FVector& ViewForward,
		bool bSalvageWaiting = false, bool bCanSalvageNow = false,
		const ACalyxCharacter* Me = nullptr)
	{
		if (!Bull)
		{
			return;
		}

		const FPalette& P = Colors();
		const double ServerNow = Bull->SyncedServerTime();
		const bool bDead = Bull->IsDead();
		const bool bHasAggro = !bDead && Me && Bull->HasAggroOn(Me);
		const float Threat01 = (!bDead && Me) ? FMath::Clamp(Bull->ThreatRatio(Me), 0.f, 1.f) : 0.f;
		const bool bMarked = !bDead && Me && Bull->MarkedFor(Me);
		const int32 CurHp = FMath::Max(0, Bull->Hp());
		const int32 MaxHp = FMath::Max(1, Bull->MaxHp());
		const float HpFrac = bDead ? 0.f : FMath::Clamp(Track.ShownHp / static_cast<float>(MaxHp), 0.f, 1.f);
		const float GhostFrac = FMath::Clamp(Track.GhostHp / static_cast<float>(MaxHp), HpFrac, 1.f);

		const EBellowBullPhase Phase = Bull->Phase();
		const EBellowBullTelegraph Telegraph = Bull->ActiveTelegraph();
		const bool bHasTelegraph = (Telegraph != EBellowBullTelegraph::None);
		const bool bStaggered = !bDead && Bull->IsStaggered();
		const bool bBrittle = !bDead && Bull->IsBrittle();
		const bool bShocked = !bDead && Bull->IsShocked();
		const bool bExposed = !bDead && Bull->IsExposed();
		const bool bColdVapor = !bDead && Bull->IsColdVapor();

		const bool bLeftBroken = Bull->IsLeftValveBroken();
		const bool bRightBroken = Bull->IsRightValveBroken();
		const bool bBothBroken = bLeftBroken && bRightBroken;
		const EBellowBullSafeSide Safe = Bull->SafeSide();

		const float CardW = FMath::Min(460.f * S, ViewW * 0.44f);
		const float PadX = 12.f * S;
		const float InnerW = CardW - PadX * 2.f;
		const float LeftX = (ViewW - CardW) * 0.5f;
		const float InnerX = LeftX + PadX;
		const float CenterX = ViewW * 0.5f;

		const float HeaderH = 18.f * S;
		const float BarH = 8.4f * S;
		const float ValveRowH = 17.5f * S;
		const float CardH = 8.f * S + HeaderH + 4.f * S + BarH + 6.f * S + ValveRowH + 7.f * S;

		const bool bGoldContained = (Telegraph == EBellowBullTelegraph::GoldRing)
			&& (GoldSoakers >= FMath::Max(1, Bull->CastRequiredSoakers()));

		FLinearColor CardBorder = P.HairlineHi;
		if (bDead)
		{
			CardBorder = WithAlpha(P.Amber, 0.55f);
		}
		else if (Telegraph == EBellowBullTelegraph::GoldRing)
		{
			CardBorder = bGoldContained ? P.TealBright : P.AmberBright;
		}
		else if (bHasTelegraph)
		{
			CardBorder = P.EmberBright;
		}
		else if (bStaggered || bShocked)
		{
			CardBorder = P.TealBright;
		}
		else if (bBrittle || bExposed)
		{
			CardBorder = P.Frost;
		}

		// Main boss card frame
		B.AddChamferPanel(LeftX, TopY, CardW, CardH, 6.f * S, 6.f * S, 4.f * S, 4.f * S,
			WithAlpha(P.ScrimDark, 0.92f), WithAlpha(P.ScrimSoft, 0.88f),
			WithAlpha(CardBorder, bHasTelegraph ? 0.90f : 0.76f), FMath::Max(1.f, 1.15f * S));
		B.AddRect(CenterX - 38.f * S, TopY, 76.f * S, FMath::Max(1.5f, 1.8f * S),
			bDead ? WithAlpha(P.Amber, 0.65f)
			: (Telegraph == EBellowBullTelegraph::GoldRing ? (bGoldContained ? P.TealBright : P.AmberBright)
				: (bHasTelegraph ? P.EmberBright : P.Amber)));
		// Restrained peripheral threat rails on boss card flanks (Ember on aggro, Amber when >= 65% threat)
		if (bHasAggro)
		{
			B.AddRect(LeftX, TopY + 6.f * S, 2.5f * S, CardH - 12.f * S, P.EmberBright);
			B.AddRect(LeftX + CardW - 2.5f * S, TopY + 6.f * S, 2.5f * S, CardH - 12.f * S, P.EmberBright);
		}
		else if (Threat01 >= 0.65f)
		{
			const float RailH = (CardH - 12.f * S) * Threat01;
			B.AddRect(LeftX, TopY + CardH - 6.f * S - RailH, 2.2f * S, RailH, WithAlpha(P.AmberBright, 0.88f));
		}

		// Main HP bar
		const float BarY = TopY + 8.f * S + HeaderH + 4.f * S;
		B.AddRect(InnerX, BarY, InnerW, BarH, WithAlpha(P.Well, 0.95f));
		if (GhostFrac > HpFrac + 0.002f)
		{
			B.AddRect(InnerX + InnerW * HpFrac, BarY, InnerW * (GhostFrac - HpFrac), BarH, WithAlpha(P.Ivory, 0.72f));
		}
		if (HpFrac > 0.001f)
		{
			FLinearColor FillL = P.Copper;
			FLinearColor FillR = P.AmberBright;
			if (bHasTelegraph && Telegraph != EBellowBullTelegraph::GoldRing)
			{
				FillL = P.EmberDeep;
				FillR = P.EmberBright;
			}
			else if (bBrittle || bExposed)
			{
				FillL = SRGB(52, 146, 198);
				FillR = P.Frost;
			}
			else if (bStaggered || bShocked)
			{
				FillL = P.TealDeep;
				FillR = P.TealBright;
			}
			B.AddRectGradH(InnerX, BarY, InnerW * HpFrac, BarH, FillL, FillR);
			B.AddRect(InnerX + InnerW * HpFrac - FMath::Max(1.4f, 1.6f * S), BarY, FMath::Max(1.4f, 1.6f * S), BarH,
				WithAlpha(P.Ivory, 0.80f));
		}
		for (int32 Q = 1; Q <= 3; ++Q)
		{
			B.AddRect(InnerX + InnerW * (Q * 0.25f), BarY, FMath::Max(1.f, 1.0f * S), BarH, WithAlpha(P.Well, 0.52f));
		}

		// Clean 2-column Valve Gauge row (no redundant middle chip)
		const float ValveY = BarY + BarH + 6.f * S;
		const float ValveCenterGap = 14.f * S;
		const float ValveBlockW = (InnerW - ValveCenterGap) * 0.5f;
		const float ValveBarH = 3.4f * S;
		const float ValveBarY = ValveY + ValveRowH - ValveBarH - 1.f * S;
		const float RightValveX = InnerX + InnerW - ValveBlockW;

		// Left Valve bar
		B.AddRect(InnerX, ValveBarY, ValveBlockW, ValveBarH, WithAlpha(P.Well, 0.94f));
		if (!bLeftBroken && !bDead)
		{
			const float LFrac = Bull->PartHpRatio(BellowBullRules::LeftValvePart);
			if (LFrac > 0.005f)
			{
				B.AddRectGradH(InnerX, ValveBarY, ValveBlockW * LFrac, ValveBarH, P.Copper, P.AmberBright);
			}
		}
		else if (bLeftBroken)
		{
			B.AddRect(InnerX, ValveBarY, ValveBlockW, ValveBarH, WithAlpha(P.TealDeep, 0.62f));
		}

		// Right Valve bar
		B.AddRect(RightValveX, ValveBarY, ValveBlockW, ValveBarH, WithAlpha(P.Well, 0.94f));
		if (!bRightBroken && !bDead)
		{
			const float RFrac = Bull->PartHpRatio(BellowBullRules::RightValvePart);
			if (RFrac > 0.005f)
			{
				const float WFill = ValveBlockW * RFrac;
				B.AddRectGradH(RightValveX + ValveBlockW - WFill, ValveBarY, WFill, ValveBarH, P.AmberBright, P.Copper);
			}
		}
		else if (bRightBroken)
		{
			B.AddRect(RightValveX, ValveBarY, ValveBlockW, ValveBarH, WithAlpha(P.TealDeep, 0.62f));
		}

		// Subtle center divider pip (glows teal when both valves are broken -> sweep silenced)
		B.AddDiamond(FVector2D(CenterX, ValveY + ValveRowH * 0.50f), bBothBroken ? 2.6f * S : 1.8f * S,
			bBothBroken ? P.TealBright : WithAlpha(P.HairlineHi, 0.72f));

		// Secondary attached strip: Server-clock Cast / Stagger / Dead Respawn bar
		const bool bShowCastStrip = bHasTelegraph || bStaggered || bDead;
		const float CastStripGap = 4.f * S;
		const float CastStripY = TopY + CardH + CastStripGap;
		const float CastStripH = 25.f * S;

		FString CastTitle;
		FString CastCue;
		FString CastTimerStr;
		float CastFill01 = 0.f;
		FLinearColor CastAccent = P.EmberBright;
		FLinearColor CastFillL = P.EmberDeep;
		FLinearColor CastFillR = P.EmberBright;
		FLinearColor CastBg = SRGB(42, 15, 13, 0.90f);

		if (bDead)
		{
			const float ResetRem = FMath::Max(0.f, Bull->RemainingResetSec());
			const bool bHeld = Bull->IsWreckHeld();
			CastTitle = bSalvageWaiting ? TEXT("SALVAGE WAITING") : bHeld ? TEXT("WRECK HELD") : TEXT("ENCOUNTER CLEARED");
			if (bSalvageWaiting)
			{
				CastCue = bCanSalvageNow
					? FString::Printf(TEXT("[%.*s] SALVAGE WRECK"), Keys.Get(ECalBind::Interact).Len(), Keys.Get(ECalBind::Interact).GetData())
					: FString(TEXT("APPROACH WRECK"));
			}
			else
			{
				CastCue = bHeld ? TEXT("SOMEBODY'S BAG IS FULL") : TEXT("NEXT BULL");
			}
			CastTimerStr = FString::Printf(TEXT("%.0fs"), FMath::CeilToFloat(ResetRem));
			CastFill01 = FMath::Clamp(1.f - ResetRem / (bHeld ? float(FCalyxHuntCredit::FullBagHoldSec) : FMath::Max(1.f, BellowBullRules::ResetDelaySec)), 0.f, 1.f);
			CastAccent = P.AmberBright;
			CastFillL = P.Copper;
			CastFillR = P.AmberBright;
			CastBg = bSalvageWaiting ? SRGB(56, 39, 16, 0.92f) : WithAlpha(P.ScrimDark, 0.90f);
		}
		else if (bHasTelegraph)
		{
			const TCHAR* AtkRaw = Bull->CurrentAttackName();
			CastTitle = (AtkRaw && AtkRaw[0] != TEXT('\0')) ? FString(AtkRaw).ToUpper() : FString(TEXT("CAST"));

			if (Telegraph == EBellowBullTelegraph::GoldRing)
			{
				const int32 Req = FMath::Max(1, Bull->CastRequiredSoakers());
				const float Rem = Bull->CastTimeRemainingSec();
				CastFill01 = Bull->CastProgress01();
				CastTimerStr = FString::Printf(TEXT("%.1fs"), Rem);
				if (bGoldContained)
				{
					CastCue = FString::Printf(TEXT("CONTAINED %d/%d"), GoldSoakers, Req);
					CastAccent = P.TealBright;
					CastFillL = P.TealDeep;
					CastFillR = P.TealBright;
					CastBg = WithAlpha(P.TealTint, 0.92f);
				}
				else
				{
					CastCue = bMeInGoldRing
						? FString::Printf(TEXT("STACK %d/%d \u00B7 HOLD"), GoldSoakers, Req)
						: FString::Printf(TEXT("JOIN RING %d/%d"), GoldSoakers, Req);
					CastAccent = P.AmberBright;
					CastFillL = P.Copper;
					CastFillR = P.AmberBright;
					CastBg = SRGB(56, 39, 16, 0.94f);
				}
			}
			else if (Telegraph == EBellowBullTelegraph::Cone)
			{
				const bool bVenting = (Phase == EBellowBullPhase::Vent);
				const float Rem = bVenting ? Bull->PhaseTimeRemainingSec() : Bull->CastTimeRemainingSec();
				CastFill01 = bVenting ? Bull->PhaseProgress01() : Bull->CastProgress01();
				CastTimerStr = FString::Printf(TEXT("%.1fs"), Rem);
				if (Safe == EBellowBullSafeSide::Left || Safe == EBellowBullSafeSide::Right)
				{
					const double Facing = Bull->CastDir().GetSafeNormal2D() | ViewForward.GetSafeNormal2D();
					const double ToRight = Safe == EBellowBullSafeSide::Right ? Facing : -Facing;
					if (FMath::Abs(ToRight) < .45) CastCue = TEXT("CLEAR THE ARC");
					else CastCue = ToRight > 0.0 ? TEXT("SAFE RIGHT") : TEXT("SAFE LEFT");
				}
				else
				{
					CastCue = bVenting ? TEXT("SWEEPING") : TEXT("DODGE CONE");
				}
				if (bColdVapor)
				{
					CastAccent = P.Frost;
					CastFillL = SRGB(44, 128, 178);
					CastFillR = P.Frost;
					CastBg = SRGB(14, 34, 46, 0.92f);
				}
			}
			else if (Telegraph == EBellowBullTelegraph::Line)
			{
				const bool bRushing = (Phase == EBellowBullPhase::Rush);
				const float Rem = bRushing ? Bull->PhaseTimeRemainingSec() : Bull->CastTimeRemainingSec();
				CastFill01 = bRushing ? Bull->PhaseProgress01() : Bull->CastProgress01();
				CastTimerStr = FString::Printf(TEXT("%.1fs"), Rem);
				CastCue = bRushing ? TEXT("CHARGING") : TEXT("CLEAR LANE");
			}
			else
			{
				const float Rem = Bull->CastTimeRemainingSec();
				CastFill01 = Bull->CastProgress01();
				CastTimerStr = FString::Printf(TEXT("%.1fs"), Rem);
				CastCue = (Phase == EBellowBullPhase::Smash) ? TEXT("IMPACT") : TEXT("EXIT RING");
			}
		}
		else if (bStaggered)
		{
			const float Rem = Bull->PhaseTimeRemainingSec();
			CastTitle = TEXT("STAGGERED");
			CastCue = TEXT("STRIKE NOW");
			CastTimerStr = FString::Printf(TEXT("%.1fs"), Rem);
			CastFill01 = FMath::Clamp(1.f - Bull->PhaseProgress01(), 0.f, 1.f);
			CastAccent = P.TealBright;
			CastFillL = P.TealDeep;
			CastFillR = P.TealBright;
			CastBg = WithAlpha(P.TealTint, 0.90f);
		}

		if (bShowCastStrip)
		{
			B.AddChamferPanel(LeftX, CastStripY, CardW, CastStripH, 4.f * S, 4.f * S, 5.f * S, 5.f * S,
				CastBg, WithAlpha(P.ScrimDark, 0.92f),
				WithAlpha(CastAccent, 0.88f), FMath::Max(1.f, 1.05f * S));

			if (bHasTelegraph)
			{
				DrawTelegraphShapeGlyph(B, Telegraph, FVector2D(InnerX + 6.5f * S, CastStripY + 10.f * S), 5.6f * S, CastAccent);
			}
			else
			{
				B.AddDiamond(FVector2D(InnerX + 5.f * S, CastStripY + 10.f * S), 3.0f * S, CastAccent);
			}

			const float CastBarY = CastStripY + CastStripH - 5.2f * S;
			const float CastBarH = 3.2f * S;
			B.AddRect(InnerX, CastBarY, InnerW, CastBarH, WithAlpha(P.Well, 0.94f));
			if (CastFill01 > 0.004f)
			{
				B.AddRectGradH(InnerX, CastBarY, InnerW * FMath::Clamp(CastFill01, 0.f, 1.f), CastBarH, CastFillL, CastFillR);
			}
		}

		B.Flush(Text.Canvas);

		// Header typography (right HP measured first so name never collides)
		const float HeaderMidY = TopY + 8.f * S + HeaderH * 0.48f;
		const float LvPt = FMath::Max(7.8f, 8.6f * S);
		const float NamePt = FMath::Max(9.2f, 10.8f * S);
		const float HpPt = FMath::Max(7.8f, 8.9f * S);

		TCHAR HpBuf[40];
		if (bDead)
		{
			FCString::Snprintf(HpBuf, UE_ARRAY_COUNT(HpBuf), TEXT("DEFEATED"));
		}
		else
		{
			FCString::Snprintf(HpBuf, UE_ARRAY_COUNT(HpBuf), TEXT("%d/%d (%d%%)"),
				CurHp, MaxHp, FMath::RoundToInt(Bull->HpRatio() * 100.f));
		}
		const FVector2D HpSz = Text.Draw(FStringView(HpBuf), InnerX + InnerW, HeaderMidY, HpPt,
			bDead ? P.AmberBright : P.IvorySoft, EWeight::Bold, 1.f, 0.5f, 0.2f * S, 0.82f);

		TCHAR LvBuf[16];
		FCString::Snprintf(LvBuf, UE_ARRAY_COUNT(LvBuf), TEXT("LV %d"), Bull->Level());
		const FVector2D LvSz = Text.Draw(FStringView(LvBuf), InnerX, HeaderMidY, LvPt, P.Amber, EWeight::Bold, 0.f, 0.5f, 0.4f * S, 0.82f);

		TCHAR ScaleBuf[20] = {};
		float ScaleW = 0.f;
		if (Bull->ScaledPlayers() > 1)
		{
			FCString::Snprintf(ScaleBuf, UE_ARRAY_COUNT(ScaleBuf), TEXT(" \u00B7 %dP"), Bull->ScaledPlayers());
			ScaleW = static_cast<float>(Text.Measure(FStringView(ScaleBuf), LvPt, EWeight::Bold, 0.3f * S).X);
		}
		const float NameStartX = InnerX + static_cast<float>(LvSz.X) + 6.5f * S;
		const float MaxNameW = FMath::Max(48.f * S, (InnerX + InnerW - static_cast<float>(HpSz.X) - 10.f * S - ScaleW) - NameStartX);

		const FString BossNameUpper = FitTextToWidth(Text, FString(Bull->DisplayName()).ToUpper(),
			NamePt, EWeight::Bold, 0.85f * S, MaxNameW);
		const FVector2D NameSz = Text.Draw(BossNameUpper, NameStartX, HeaderMidY,
			NamePt, P.Ivory, EWeight::Bold, 0.f, 0.5f, 0.85f * S, 0.85f);

		if (ScaleBuf[0] != TEXT('\0'))
		{
			Text.Draw(FStringView(ScaleBuf), NameStartX + static_cast<float>(NameSz.X) + 3.f * S,
				HeaderMidY, LvPt, P.IvoryMuted, EWeight::Bold, 0.f, 0.5f, 0.3f * S, 0.78f);
		}

		// Clean 2-column Valve labels & percentages / VENT OFF states (guaranteed zero overlap)
		const float ValveTextY = ValveY + 6.0f * S;
		const float ValvePt = FMath::Max(7.0f, 7.6f * S);

		TCHAR LStatusBuf[20];
		FLinearColor LStatusCol = P.AmberBright;
		if (bLeftBroken)
		{
			FCString::Snprintf(LStatusBuf, UE_ARRAY_COUNT(LStatusBuf), TEXT("VENT OFF"));
			LStatusCol = P.TealBright;
		}
		else if (bDead)
		{
			FCString::Snprintf(LStatusBuf, UE_ARRAY_COUNT(LStatusBuf), TEXT("SILENCED"));
			LStatusCol = P.IvoryMuted;
		}
		else
		{
			FCString::Snprintf(LStatusBuf, UE_ARRAY_COUNT(LStatusBuf), TEXT("%d%%"),
				FMath::RoundToInt(Bull->PartHpRatio(BellowBullRules::LeftValvePart) * 100.f));
		}
		const FVector2D LStatusSz = Text.Draw(FStringView(LStatusBuf), InnerX + ValveBlockW, ValveTextY, ValvePt,
			LStatusCol, EWeight::Bold, 1.f, 0.5f, 0.25f * S, 0.78f);
		TCHAR LNameBuf[24];
		const FStringView LNameView = FitViewToBuffer(Text, TEXT("LEFT VALVE"), ValvePt, EWeight::Bold, 0.4f * S,
			FMath::Max(24.f * S, ValveBlockW - static_cast<float>(LStatusSz.X) - 6.f * S), LNameBuf, UE_ARRAY_COUNT(LNameBuf));
		Text.Draw(LNameView, InnerX, ValveTextY, ValvePt,
			bLeftBroken ? P.TealBright : (bDead ? P.IvoryMuted : P.IvorySoft), EWeight::Bold, 0.f, 0.5f, 0.4f * S, 0.78f);

		TCHAR RStatusBuf[20];
		FLinearColor RStatusCol = P.AmberBright;
		if (bRightBroken)
		{
			FCString::Snprintf(RStatusBuf, UE_ARRAY_COUNT(RStatusBuf), TEXT("VENT OFF"));
			RStatusCol = P.TealBright;
		}
		else if (bDead)
		{
			FCString::Snprintf(RStatusBuf, UE_ARRAY_COUNT(RStatusBuf), TEXT("SILENCED"));
			RStatusCol = P.IvoryMuted;
		}
		else
		{
			FCString::Snprintf(RStatusBuf, UE_ARRAY_COUNT(RStatusBuf), TEXT("%d%%"),
				FMath::RoundToInt(Bull->PartHpRatio(BellowBullRules::RightValvePart) * 100.f));
		}
		const FVector2D RStatusSz = Text.Draw(FStringView(RStatusBuf), RightValveX, ValveTextY, ValvePt,
			RStatusCol, EWeight::Bold, 0.f, 0.5f, 0.25f * S, 0.78f);
		TCHAR RNameBuf[24];
		const FStringView RNameView = FitViewToBuffer(Text, TEXT("RIGHT VALVE"), ValvePt, EWeight::Bold, 0.4f * S,
			FMath::Max(24.f * S, ValveBlockW - static_cast<float>(RStatusSz.X) - 6.f * S), RNameBuf, UE_ARRAY_COUNT(RNameBuf));
		Text.Draw(RNameView, RightValveX + ValveBlockW, ValveTextY, ValvePt,
			bRightBroken ? P.TealBright : (bDead ? P.IvoryMuted : P.IvorySoft), EWeight::Bold, 1.f, 0.5f, 0.4f * S, 0.78f);

		// Cast / Stagger / Aftermath typography
		float BelowY = TopY + CardH + 4.f * S;
		if (bShowCastStrip)
		{
			const float CastMidY = CastStripY + 10.f * S;
			const float CastPt = FMath::Max(8.0f, 9.0f * S);
			const float CuePt = FMath::Max(7.6f, 8.4f * S);

			const FVector2D TimerSz = Text.Draw(CastTimerStr, InnerX + InnerW, CastMidY, CastPt,
				CastAccent, EWeight::Bold, 1.f, 0.5f, 0.25f * S, 0.84f);
			const FVector2D CastTitleSz = Text.Draw(CastTitle, InnerX + 16.f * S, CastMidY, CastPt,
				P.Ivory, EWeight::Bold, 0.f, 0.5f, 0.65f * S, 0.84f);
			if (!CastCue.IsEmpty())
			{
				const float CueX = InnerX + 21.f * S + static_cast<float>(CastTitleSz.X);
				const float MaxCueW = (InnerX + InnerW - static_cast<float>(TimerSz.X) - 8.f * S) - CueX;
				if (MaxCueW > 24.f * S)
				{
					const FString CueStr = FitTextToWidth(Text, FString::Printf(TEXT("\u00B7 %s"), *CastCue),
						CuePt, EWeight::Bold, 0.45f * S, MaxCueW);
					Text.Draw(CueStr, CueX, CastMidY, CuePt, CastAccent, EWeight::Bold, 0.f, 0.5f, 0.45f * S, 0.82f);
				}
			}
			BelowY = CastStripY + CastStripH + 4.f * S;
		}

		// Elemental, Mark, and Threat status chips tucked below boss bar
		if (!bDead)
		{
			const FCalElements& Elem = Bull->Status();
			const bool bAnyElem = bMarked || bHasAggro || Threat01 >= 0.75f
				|| bExposed || bShocked || bBrittle || Bull->IsBurning()
				|| Elem.ShockBuildup01(ServerNow) > 0.04f
				|| Elem.FrostBuildup01(ServerNow) > 0.04f
				|| Elem.FireBuildup01(ServerNow) > 0.04f;
			if (bAnyElem)
			{
				DrawElementalStatusChips(B, Text, Elem, ServerNow, bExposed, Bull->RemainingExposedSec(),
					CenterX, BelowY + 17.5f * S, CardW, S, 0.96f, Now,
					bMarked, bHasAggro, Threat01);
			}
		}
	}

	// ------------------------------------------------------------------ Optional Recent Combat Log (Bounded Ring Buffer)

	/**
	 * Quiet, optional bottom-right recent combat log toggled by CalyxPrefs::Get(World).bLog.
	 * - Reads strictly confirmed events from FHudState's fixed-capacity 24-entry ring buffer (zero heap allocations).
	 * - Dynamically bounds visible rows between MinTopY (below minimap) and BottomAnchorY (above combat dock).
	 * - Uses distinct geometric glyphs + right-aligned values for rapid peripheral scanning.
	 * Returns top Y coordinate used so Profile gear notices stack cleanly above it.
	 */
	static float DrawRecentCombatLog(FTriBatch& B, const FTextDrawer& Text,
		const FHudState& State,
		float RightAnchorX, float BottomAnchorY, float MinTopY, float ViewW, float S, float Now)
	{
		const float AvailH = BottomAnchorY - MinTopY;
		const float Pad = 6.5f * S;
		const float HeaderH = 15.f * S;
		const float RowH = 14.5f * S;
		if (AvailH < Pad * 2.f + HeaderH + RowH + 4.f * S)
		{
			return BottomAnchorY;
		}

		const FPalette& P = Colors();
		const float PanelW = FMath::Clamp(244.f * S, 176.f, ViewW * 0.27f);
		const float X = RightAnchorX - PanelW;

		const int32 MaxFitRows = FMath::Clamp(
			FMath::FloorToInt((AvailH - Pad * 2.f - HeaderH - 4.f * S) / RowH), 1, 6);

		// Gather newest non-expired entries (retain up to 120s in visible feed) in chronological display order
		constexpr float RetentionSec = 120.f;
		const FCombatLogEntry* Visible[6] = {};
		int32 VisCount = 0;

		for (int32 Back = 0; Back < State.CombatLogCount && VisCount < MaxFitRows; ++Back)
		{
			const int32 Idx = (State.CombatLogHead - 1 - Back + FHudState::CombatLogCapacity) % FHudState::CombatLogCapacity;
			const FCombatLogEntry& E = State.CombatLog[Idx];
			const float Age = Now - E.Time;
			if (Age < 0.f || Age > RetentionSec)
			{
				continue;
			}
			Visible[VisCount++] = &E;
		}

		// Reverse to oldest-top, newest-bottom for natural reading order
		for (int32 I = 0; I < VisCount / 2; ++I)
		{
			Swap(Visible[I], Visible[VisCount - 1 - I]);
		}

		const int32 DisplayRows = FMath::Max(1, VisCount);
		const float PanelH = Pad + HeaderH + 4.f * S + static_cast<float>(DisplayRows) * RowH + Pad;
		const float Y = BottomAnchorY - PanelH;
		const bool bHasRecent = (VisCount > 0) && ((Now - Visible[VisCount - 1]->Time) < 12.f);
		const float PanelAlpha = bHasRecent ? 0.90f : 0.76f;

		// Chamfered slate-pine container mirroring combat dock framing
		B.AddChamferPanel(X, Y, PanelW, PanelH, 6.f * S, 3.f * S, 3.f * S, 6.f * S,
			WithAlpha(P.ScrimSoft, PanelAlpha * 0.88f), WithAlpha(P.ScrimDark, PanelAlpha * 0.94f),
			WithAlpha(P.Hairline, PanelAlpha * 0.82f), FMath::Max(1.f, 0.95f * S));
		B.AddRect(X + PanelW - 2.2f * S, Y + 5.f * S, 2.2f * S, PanelH - 10.f * S,
			WithAlpha(bHasRecent ? P.Amber : P.HairlineHi, PanelAlpha * 0.80f));
		B.AddRect(X + Pad, Y + Pad + HeaderH, PanelW - Pad * 2.f, FMath::Max(1.f, 0.85f * S),
			WithAlpha(P.Hairline, PanelAlpha * 0.62f));

		const float RowsTopY = Y + Pad + HeaderH + 4.f * S;
		for (int32 I = 0; I < VisCount; ++I)
		{
			const FCombatLogEntry& E = *Visible[I];
			const float Age = FMath::Max(0.f, Now - E.Time);
			const float RowAlpha = PanelAlpha * FMath::Lerp(1.0f, 0.62f, FMath::SmoothStep(18.f, RetentionSec, Age));
			const float MidY = RowsTopY + (static_cast<float>(I) + 0.5f) * RowH;
			const FVector2D IconC(X + Pad + 4.5f * S, MidY);

			switch (E.Kind)
			{
			case ECombatLogKind::HitWeak:
				B.AddDiamond(IconC, 2.7f * S, WithAlpha(P.AmberBright, RowAlpha));
				break;
			case ECombatLogKind::HitDot:
				B.AddDiamond(IconC, 2.1f * S, WithAlpha(P.Ember, RowAlpha));
				break;
			case ECombatLogKind::DamageTaken:
				// Left-pointing incoming chevron/bar distinct from outgoing diamond
				B.AddStroke(IconC + FVector2D(2.4f * S, -2.2f * S), IconC + FVector2D(-2.2f * S, 0.0),
					FMath::Max(1.1f, 1.25f * S), WithAlpha(P.EmberBright, RowAlpha));
				B.AddStroke(IconC + FVector2D(-2.2f * S, 0.0), IconC + FVector2D(2.4f * S, 2.2f * S),
					FMath::Max(1.1f, 1.25f * S), WithAlpha(P.EmberBright, RowAlpha));
				break;
			case ECombatLogKind::HealOrRevive:
				DrawReviveCrossGlyph(B, IconC, 2.6f * S, WithAlpha(P.TealBright, RowAlpha));
				break;
			case ECombatLogKind::BreakOrDefeat:
				B.AddDiamondOutline(IconC, 2.7f * S, FMath::Max(1.0f, 1.1f * S), WithAlpha(P.TealBright, RowAlpha));
				break;
			default:
				B.AddDiamond(IconC, 2.0f * S, WithAlpha(P.IvorySoft, RowAlpha * 0.90f));
				break;
			}
		}

		B.Flush(Text.Canvas);

		// Header typography
		const float HeaderMidY = Y + Pad + HeaderH * 0.45f;
		const float HeaderPt = FMath::Max(7.0f, 7.6f * S);
		Text.Draw(TEXT("COMBAT LOG"), X + Pad, HeaderMidY, HeaderPt, WithAlpha(P.IvorySoft, PanelAlpha),
			EWeight::Bold, 0.f, 0.5f, 0.8f * S, 0.72f);

		const float LinePt = FMath::Max(7.4f, 8.2f * S);
		const float ValPt = FMath::Max(7.4f, 8.2f * S);

		if (VisCount == 0)
		{
			Text.Draw(TEXT("Awaiting confirmed combat"), X + Pad + 2.f * S, RowsTopY + RowH * 0.5f,
				LinePt, WithAlpha(P.IvoryMuted, PanelAlpha * 0.85f), EWeight::Regular, 0.f, 0.5f, 0.15f * S, 0.70f);
			return Y;
		}

		for (int32 I = 0; I < VisCount; ++I)
		{
			const FCombatLogEntry& E = *Visible[I];
			const float Age = FMath::Max(0.f, Now - E.Time);
			const float RowAlpha = PanelAlpha * FMath::Lerp(1.0f, 0.62f, FMath::SmoothStep(18.f, RetentionSec, Age));
			const float MidY = RowsTopY + (static_cast<float>(I) + 0.5f) * RowH;

			FLinearColor ValCol = P.Ivory;
			FLinearColor TextCol = P.IvorySoft;
			switch (E.Kind)
			{
			case ECombatLogKind::HitWeak:
				ValCol = P.AmberBright;
				TextCol = P.Ivory;
				break;
			case ECombatLogKind::HitDot:
				ValCol = P.EmberBright;
				TextCol = P.IvorySoft;
				break;
			case ECombatLogKind::DamageTaken:
				ValCol = P.EmberBright;
				TextCol = P.EmberBright;
				break;
			case ECombatLogKind::HealOrRevive:
				ValCol = P.TealBright;
				TextCol = P.TealBright;
				break;
			case ECombatLogKind::BreakOrDefeat:
				ValCol = P.TealBright;
				TextCol = P.Ivory;
				break;
			default:
				break;
			}

			const FStringView ValView(E.Value);
			const float ValW = ValView.IsEmpty() ? 0.f : static_cast<float>(Text.Measure(ValView, ValPt, EWeight::Bold, 0.2f * S).X);
			const float TextStartX = X + Pad + 11.5f * S;
			const float MaxTextW = FMath::Max(44.f * S, (X + PanelW - Pad - ValW - 6.f * S) - TextStartX);

			TCHAR ClipBuf[84];
			const FStringView Clipped = FitViewToBuffer(Text, FStringView(E.Text), LinePt, EWeight::Regular, 0.1f * S, MaxTextW, ClipBuf, UE_ARRAY_COUNT(ClipBuf));
			Text.Draw(Clipped, TextStartX, MidY, LinePt, WithAlpha(TextCol, RowAlpha),
				EWeight::Regular, 0.f, 0.5f, 0.1f * S, 0.78f);
			if (!ValView.IsEmpty())
			{
				Text.Draw(ValView, X + PanelW - Pad, MidY, ValPt, WithAlpha(ValCol, RowAlpha),
					EWeight::Bold, 1.f, 0.5f, 0.2f * S, 0.80f);
			}
		}

		return Y;
	}
