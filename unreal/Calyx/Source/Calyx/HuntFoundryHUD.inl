// Part 5 Redrock Foundry & Party HUD helpers included inside namespace CalyxHuntHUD (HuntHUD.cpp).
// Reuses FPalette, Colors(), SRGB(), WithAlpha(), FTriBatch, FTextDrawer, DrawKeycap,
// MeasureKeycapWidth, ProjectSafe, HorizontalBearing2D, IsWorldPointOnScreen,
// DrawElementalStatusChips, IsTargetOccluded, FDamagePop, FBullTrack, DrawDamagePopups,
// and TeammateDisplayName.

	// ------------------------------------------------------------------ Foundry & Party helpers

	/** Clips a display string with an ellipsis so long guest names never overflow compact tiles. */
	static FString FitTextToWidth(const FTextDrawer& Text, const FString& Input,
		float PtSize, EWeight Weight, float Tracking, float MaxWidth)
	{
		if (Input.IsEmpty() || MaxWidth <= 8.f)
		{
			return FString();
		}
		if (static_cast<float>(Text.Measure(Input, PtSize, Weight, Tracking).X) <= MaxWidth)
		{
			return Input;
		}
		const FString Ellipsis(TEXT("\u2026"));
		const float EllipsisW = static_cast<float>(Text.Measure(Ellipsis, PtSize, Weight, Tracking).X);
		const float TargetW = FMath::Max(4.f, MaxWidth - EllipsisW);

		int32 Lo = 0;
		int32 Hi = Input.Len();
		while (Lo < Hi)
		{
			const int32 Mid = (Lo + Hi + 1) / 2;
			const FStringView Slice = FStringView(Input).Left(Mid);
			if (static_cast<float>(Text.Measure(Slice, PtSize, Weight, Tracking).X) <= TargetW)
			{
				Lo = Mid;
			}
			else
			{
				Hi = Mid - 1;
			}
		}
		if (Lo <= 0)
		{
			return Ellipsis;
		}
		return Input.Left(Lo).TrimEnd() + Ellipsis;
	}

	/** Compact geometric glyph matching each standardized Part 5 ground telegraph shape. */
	static void DrawTelegraphShapeGlyph(FTriBatch& B, EBellowBullTelegraph Shape,
		const FVector2D& C, float R, const FLinearColor& Col)
	{
		const float Thick = FMath::Max(1.05f, R * 0.22f);
		switch (Shape)
		{
		case EBellowBullTelegraph::Cone:
		{
			const FVector2D Apex = C + FVector2D(0.0, R * 0.72f);
			const FVector2D Left = C + FVector2D(-R * 0.84f, -R * 0.56f);
			const FVector2D Right = C + FVector2D( R * 0.84f, -R * 0.56f);
			B.AddStroke(Apex, Left, Thick, Col);
			B.AddStroke(Apex, Right, Thick, Col);
			B.AddArc(Apex, R * 1.48f, -124.f, -56.f, 8, Thick, Col);
			B.AddDiamond(Apex, R * 0.24f, Col);
			break;
		}
		case EBellowBullTelegraph::Line:
		{
			const float HW = R * 0.54f;
			const float HH = R * 0.82f;
			B.AddStroke(C + FVector2D(-HW, -HH), C + FVector2D(-HW, HH), Thick, Col);
			B.AddStroke(C + FVector2D( HW, -HH), C + FVector2D( HW, HH), Thick, Col);
			B.AddStroke(C + FVector2D(-HW * 0.65f, 0.0), C + FVector2D(0.0, -HH * 0.55f), Thick, Col);
			B.AddStroke(C + FVector2D( HW * 0.65f, 0.0), C + FVector2D(0.0, -HH * 0.55f), Thick, Col);
			break;
		}
		case EBellowBullTelegraph::Circle:
		{
			B.AddArc(C, R * 0.82f, 0.f, 360.f, 16, Thick, Col);
			B.AddDiamond(C, R * 0.30f, Col);
			break;
		}
		case EBellowBullTelegraph::GoldRing:
		{
			B.AddArc(C, R * 0.88f, 0.f, 360.f, 16, Thick, Col);
			B.AddArc(C, R * 0.44f, 0.f, 360.f, 12, Thick * 0.90f, Col);
			B.AddDiamond(C, R * 0.18f, Col);
			break;
		}
		default:
			B.AddDiamond(C, R * 0.38f, Col);
			break;
		}
	}

	/** Clean revive cross glyph used on downed-ally markers and rescue progress bars. */
	static void DrawReviveCrossGlyph(FTriBatch& B, const FVector2D& C, float R, const FLinearColor& Col)
	{
		const float Thick = FMath::Max(1.4f, R * 0.36f);
		B.AddStroke(C + FVector2D(-R, 0.0), C + FVector2D(R, 0.0), Thick, Col);
		B.AddStroke(C + FVector2D(0.0, -R), C + FVector2D(0.0, R), Thick, Col);
	}

	/** Minimal Foundry doorway / threshold glyph for [F] Enter and [F] Return prompts. */
	static void DrawPortalGateGlyph(FTriBatch& B, const FVector2D& C, float R,
		const FLinearColor& Frame, const FLinearColor& Core)
	{
		const float Thick = FMath::Max(1.2f, R * 0.18f);
		const FVector2D Arch[6] = {
			C + FVector2D(-R * 0.68f,  R * 0.84f),
			C + FVector2D(-R * 0.68f, -R * 0.34f),
			C + FVector2D(-R * 0.28f, -R * 0.82f),
			C + FVector2D( R * 0.28f, -R * 0.82f),
			C + FVector2D( R * 0.68f, -R * 0.34f),
			C + FVector2D( R * 0.68f,  R * 0.84f)
		};
		B.AddPolyline(Arch, 6, false, Thick, Frame);
		B.AddStroke(C + FVector2D(-R * 0.86f, R * 0.84f), C + FVector2D(R * 0.86f, R * 0.84f), Thick, WithAlpha(Frame, 0.78f));
		B.AddDiamond(C + FVector2D(0.0, R * 0.06f), R * 0.30f, Core);
	}

	/**
	 * Counts standing, present players currently inside the active Gold Pressure Ring
	 * (mirrors ABellowBull::DeliverPressureCollapseDamage geometry & filters).
	 */
	static int32 CountGoldRingSoakers(const UWorld* World, const ABellowBull* Bull,
		const ACalyxCharacter* Me, bool& OutMeInside)
	{
		OutMeInside = false;
		if (!World || !Bull || Bull->ActiveTelegraph() != EBellowBullTelegraph::GoldRing)
		{
			return 0;
		}
		const FVector RingCenter = Bull->CastOrigin();
		const float RingRadius = Bull->CastRadius() > 0.f ? Bull->CastRadius() : BellowBullRules::PressureRadiusCm;
		const FVector ArenaCenter = Bull->ArenaCenterLocation();

		int32 Count = 0;
		for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
		{
			const ACalyxCharacter* Player = *It;
			if (!IsValid(Player) || Player->IsActorBeingDestroyed() || Player->IsHidden())
			{
				continue;
			}
			const FVector Loc = Player->GetActorLocation();
			if (!BellowBullRules::IsInFoundryYard(Loc, ArenaCenter) || BellowBullRules::IsInArrivalAlcove(Loc, ArenaCenter))
			{
				continue;
			}
			if (const ACalyxPlayerState* PS = Player->GetPlayerState<ACalyxPlayerState>())
			{
				if (PS->IsAway() || PS->IsInactive())
				{
					continue;
				}
			}
			if (const UHuntPlayerComponent* H = Player->Hunt.Get(); H && H->IsDefeated())
			{
				continue;
			}
			if (BellowBullRules::IsPointInCircle(Loc, RingCenter, RingRadius))
			{
				++Count;
				if (Player == Me)
				{
					OutMeInside = true;
				}
			}
		}
		return Count;
	}

	// ------------------------------------------------------------------ Party Health Frames (all areas, up to 20 members)

	/**
	 * Compact top-left party health frames shown in all areas whenever the player belongs to
	 * a private invited party or manual open-tag party.
	 * Adapts smoothly from 1-column (1..5 members) to 2-column compact grid (6..20 members),
	 * staying strictly clear of the top-center Boss Bar and bottom-left Chat/Vitals at
	 * 1152x720, 1280x720, and 1920x1080.
	 * Returns bottom Y coordinate used.
	 */
	static float DrawPartyHealthFrames(FTriBatch& B, const FTextDrawer& Text,
		const UWorld* World, const ACalyxCharacter* Me,
		float PadX, float TopY, float ViewW, float ViewH, float S, float Now,
		bool bInFoundry, bool bHasBossBar)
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

		// Single lightweight scan of live characters to resolve member pawns reliably across replication frames.
		TArray<const ACalyxCharacter*, TInlineAllocator<20>> LiveChars;
		for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
		{
			const ACalyxCharacter* Char = *It;
			if (IsValid(Char) && !Char->IsActorBeingDestroyed())
			{
				LiveChars.Add(Char);
			}
		}

		auto ResolveMemberPawn = [&](const ACalyxPlayerState* MemberPS, const FString& GuestId) -> const ACalyxCharacter*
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
		};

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
			float DownSecLeft = 0.f;
			float DownProg01 = 0.f;
			float Revive01 = 0.f;
			float ReviveSecLeft = 0.f;
		};

		TArray<FPartyMemberRow, TInlineAllocator<20>> Rows;
		TSet<FString> SeenGuestIds;

		const TArray<ACalyxPlayerState*> MemberStates = SelfPS->GetPartyMemberStates();
		const FString& SelfGuestId = SelfPS->GetGuestId();

		for (ACalyxPlayerState* PS : MemberStates)
		{
			if (!IsValid(PS) || Rows.Num() >= CalyxParty::MaxPartySize)
			{
				continue;
			}
			const FString& GId = PS->GetGuestId();
			if (!GId.IsEmpty())
			{
				if (SeenGuestIds.Contains(GId))
				{
					continue;
				}
				SeenGuestIds.Add(GId);
			}

			FPartyMemberRow& R = Rows.AddDefaulted_GetRef();
			R.GuestId = GId;
			R.bIsSelf = (PS == SelfPS) || (!SelfGuestId.IsEmpty() && GId == SelfGuestId);
			R.bAway = PS->IsAway() || PS->IsInactive();

			const ACalyxCharacter* Pawn = R.bIsSelf ? Me : ResolveMemberPawn(PS, GId);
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
				R.bInFoundry = H ? H->IsInFoundry() : BellowBullRules::IsInFoundryYard(Pawn->GetActorLocation());
				R.Hp = H ? FMath::Clamp(H->Hp, 0, UHuntPlayerComponent::MaxHp) : UHuntPlayerComponent::MaxHp;
				R.bDowned = H && H->IsDowned();
				R.bDefeated = H && H->IsDefeated();
				R.bBeingRevived = H && H->IsBeingRevived();
				R.bRescuing = H && H->IsRescuing();
				R.bProtected = H && H->IsInvulnerable();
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

		// Preserve visibility for invited members temporarily in reconnect hold whose PlayerState is not yet in PlayerArray.
		if (SelfPS->IsInInvitedParty() && Rows.Num() < CalyxParty::MaxPartySize)
		{
			const TArray<FString> AuthIds = SelfPS->GetPartyMemberGuestIds();
			for (const FString& GId : AuthIds)
			{
				if (GId.IsEmpty() || SeenGuestIds.Contains(GId) || Rows.Num() >= CalyxParty::MaxPartySize)
				{
					continue;
				}
				SeenGuestIds.Add(GId);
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

		const FPalette& P = Colors();
		const int32 Count = Rows.Num();
		const int32 Cols = (Count <= 5) ? 1 : 2;
		const int32 NumRows = (Count + Cols - 1) / Cols;

		// Keep clear of the top-center Boss Bar even at 1152x720.
		const float BossBarHalfW = bHasBossBar ? (FMath::Min(460.f * S, ViewW * 0.44f) * 0.5f) : 0.f;
		const float MaxPanelW = bHasBossBar
			? FMath::Max(168.f * S, (ViewW * 0.5f - BossBarHalfW) - PadX - 16.f * S)
			: FMath::Min(334.f * S, ViewW * 0.34f);

		const float Pad = 6.f * S;
		const float ColGap = (Cols > 1) ? (4.f * S) : 0.f;
		const float DesiredTileW = (Cols == 1) ? (194.f * S) : (148.f * S);
		const float TileW = FMath::Min(DesiredTileW, (MaxPanelW - Pad * 2.f - ColGap) / static_cast<float>(Cols));
		const float PanelW = Pad * 2.f + TileW * static_cast<float>(Cols) + ColGap;

		const float HeaderH = 18.f * S;
		const float BaseRowGap = (Count > 10) ? (2.5f * S) : (3.0f * S);
		const float BaseTileH = (Count <= 5) ? (25.5f * S) : ((Count <= 10) ? (23.0f * S) : (20.5f * S));

		// Clamp vertical footprint so 20-member raid frames never touch lower-left chat/vitals.
		const float SafeBottomY = FMath::Max(TopY + 120.f * S, ViewH - 250.f * S);
		const float MaxGridH = FMath::Max(44.f * S, SafeBottomY - TopY - Pad * 2.f - HeaderH - 4.f * S);
		const float RawGridH = NumRows * BaseTileH + FMath::Max(0, NumRows - 1) * BaseRowGap;
		const float VScale = (RawGridH > MaxGridH) ? FMath::Clamp(MaxGridH / RawGridH, 0.78f, 1.f) : 1.f;
		const float TileH = BaseTileH * VScale;
		const float RowGap = BaseRowGap * VScale;
		const float GridH = NumRows * TileH + FMath::Max(0, NumRows - 1) * RowGap;
		const float PanelH = Pad + HeaderH + 4.f * S + GridH + Pad;

		int32 DownedCount = 0;
		int32 AwayCount = 0;
		for (const FPartyMemberRow& R : Rows)
		{
			if (R.bDowned) ++DownedCount;
			if (R.bAway) ++AwayCount;
		}

		// Outer chamfered slate-pine container
		const FLinearColor HeaderAccent = (DownedCount > 0)
			? P.EmberBright
			: (SelfPS->IsInInvitedParty() ? P.TealBright : P.Amber);
		B.AddChamferPanel(PadX, TopY, PanelW, PanelH, 3.f * S, 8.f * S, 8.f * S, 3.f * S,
			WithAlpha(P.ScrimDark, 0.88f), WithAlpha(P.ScrimSoft, 0.82f),
			WithAlpha(DownedCount > 0 ? P.Ember : P.Hairline, DownedCount > 0 ? 0.68f : 0.78f),
			FMath::Max(1.f, 1.0f * S));
		B.AddRect(PadX, TopY + 4.f * S, 2.2f * S, PanelH - 8.f * S, WithAlpha(HeaderAccent, 0.88f));
		B.AddDiamond(FVector2D(PadX + Pad + 4.f * S, TopY + Pad + HeaderH * 0.45f), 2.5f * S, HeaderAccent);
		B.AddRect(PadX + Pad, TopY + Pad + HeaderH, PanelW - Pad * 2.f, FMath::Max(1.f, 0.9f * S), WithAlpha(P.Hairline, 0.65f));

		const float GridTopY = TopY + Pad + HeaderH + 4.f * S;
		const float Pulse = 0.55f + 0.45f * FMath::Sin(Now * 6.5f);

		// Pass 1: Batched geometry for all member tiles
		for (int32 Idx = 0; Idx < Count; ++Idx)
		{
			const FPartyMemberRow& R = Rows[Idx];
			const int32 Col = (Cols == 1) ? 0 : (Idx / NumRows);
			const int32 Row = (Cols == 1) ? Idx : (Idx % NumRows);
			const float TX = PadX + Pad + Col * (TileW + ColGap);
			const float TY = GridTopY + Row * (TileH + RowGap);

			const bool bLowHp = (!R.bAway && !R.bDefeated && R.Hp <= 30);
			FLinearColor FillL = WithAlpha(P.Well, R.bAway ? 0.64f : 0.84f);
			FLinearColor FillR = WithAlpha(P.ScrimDark, R.bAway ? 0.60f : 0.82f);
			FLinearColor Border = WithAlpha(P.Hairline, R.bAway ? 0.40f : 0.65f);
			FLinearColor StripCol = R.bIsSelf ? P.AmberBright : P.AllyCrest;

			if (R.bBeingRevived)
			{
				FillL = WithAlpha(P.TealTint, 0.82f);
				Border = WithAlpha(P.TealBright, 0.72f + 0.24f * Pulse);
				StripCol = P.TealBright;
			}
			else if (R.bDowned)
			{
				FillL = SRGB(46, 17, 14, 0.88f);
				Border = WithAlpha(P.EmberBright, 0.68f + 0.28f * Pulse);
				StripCol = P.EmberBright;
			}
			else if (R.bDefeated)
			{
				FillL = SRGB(36, 15, 13, 0.82f);
				Border = WithAlpha(P.Ember, 0.62f);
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
			else if (R.bIsSelf)
			{
				Border = WithAlpha(P.Amber, 0.52f);
			}

			B.AddChamferPanel(TX, TY, TileW, TileH, 2.5f * S, 2.5f * S, 2.5f * S, 2.5f * S,
				FillL, FillR, Border, FMath::Max(1.f, 0.95f * S));
			B.AddRect(TX, TY + 2.f * S, 2.0f * S, TileH - 4.f * S, WithAlpha(StripCol, R.bAway ? 0.55f : 0.95f));

			// Bottom bar: HP (standing), Revive fill (being revived), or Bleedout drain (downed)
			const float BarX = TX + 5.f * S;
			const float BarW = TileW - 9.f * S;
			const float BarH = FMath::Max(2.2f, (Count > 10 ? 2.6f : 3.4f) * S);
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
			}
			else if (!R.bAway && !R.bDefeated)
			{
				const float HpFrac = FMath::Clamp(static_cast<float>(R.Hp) / static_cast<float>(UHuntPlayerComponent::MaxHp), 0.f, 1.f);
				if (HpFrac > 0.005f)
				{
					const FLinearColor BarL = bLowHp ? P.EmberDeep : (R.bProtected ? P.Teal : P.TealDeep);
					const FLinearColor BarR = bLowHp ? P.EmberBright : (R.bProtected ? P.TealBright : P.Teal);
					B.AddRectGradH(BarX, BarY, BarW * HpFrac, BarH, BarL, BarR);
				}
			}
		}

		B.Flush(Text.Canvas);

		// Pass 2: Header & member typography
		const float HeaderMidY = TopY + Pad + HeaderH * 0.45f;
		const float HeaderPt = FMath::Max(7.8f, 8.6f * S);
		FString PartyTitle = SelfPS->GetPartyLabel();
		if (PartyTitle.IsEmpty())
		{
			PartyTitle = SelfPS->IsInInvitedParty() ? TEXT("PRIVATE PARTY") : TEXT("PARTY");
		}
		else
		{
			PartyTitle = PartyTitle.ToUpper();
		}

		FString CountLabel = FString::Printf(TEXT("%d"), Count);
		if (DownedCount > 0)
		{
			CountLabel = FString::Printf(TEXT("%d DOWN \u00B7 %d"), DownedCount, Count);
		}
		else if (AwayCount > 0 && Count > 1)
		{
			CountLabel = FString::Printf(TEXT("%d/%d"), Count - AwayCount, Count);
		}

		const float RightHeaderW = static_cast<float>(Text.Measure(CountLabel, HeaderPt, EWeight::Bold, 0.4f * S).X);
		const float MaxTitleW = FMath::Max(42.f * S, PanelW - Pad * 2.f - 14.f * S - RightHeaderW - 8.f * S);
		const FString FittedTitle = FitTextToWidth(Text, PartyTitle, HeaderPt, EWeight::Bold, 0.65f * S, MaxTitleW);
		Text.Draw(FittedTitle, PadX + Pad + 11.f * S, HeaderMidY, HeaderPt, P.Ivory, EWeight::Bold, 0.f, 0.5f, 0.65f * S, 0.78f);
		Text.Draw(CountLabel, PadX + PanelW - Pad, HeaderMidY, HeaderPt,
			DownedCount > 0 ? P.EmberBright : P.TealBright, EWeight::Bold, 1.f, 0.5f, 0.4f * S, 0.78f);

		const float NamePt = (Count > 10) ? FMath::Max(7.4f, 8.2f * S) : FMath::Max(7.8f, 8.8f * S);
		const float TagPt = (Count > 10) ? FMath::Max(7.0f, 7.6f * S) : FMath::Max(7.4f, 8.2f * S);

		for (int32 Idx = 0; Idx < Count; ++Idx)
		{
			const FPartyMemberRow& R = Rows[Idx];
			const int32 Col = (Cols == 1) ? 0 : (Idx / NumRows);
			const int32 Row = (Cols == 1) ? Idx : (Idx % NumRows);
			const float TX = PadX + Pad + Col * (TileW + ColGap);
			const float TY = GridTopY + Row * (TileH + RowGap);
			const float LabelY = TY + (TileH - 5.5f * S) * 0.48f;

			FString RightTag;
			FLinearColor RightCol = P.IvorySoft;
			if (R.bAway)
			{
				RightTag = TEXT("AWAY");
				RightCol = P.IvoryMuted;
			}
			else if (R.bBeingRevived)
			{
				RightTag = FString::Printf(TEXT("REV %.1fs"), R.ReviveSecLeft);
				RightCol = P.TealBright;
			}
			else if (R.bDowned)
			{
				RightTag = FString::Printf(TEXT("DOWN %.0fs"), FMath::CeilToFloat(R.DownSecLeft));
				RightCol = P.EmberBright;
			}
			else if (R.bDefeated)
			{
				RightTag = TEXT("FALLEN");
				RightCol = P.Ember;
			}
			else if (R.bRescuing)
			{
				RightTag = TEXT("REVIVING");
				RightCol = P.TealBright;
			}
			else if (R.bHasPawn && R.bInFoundry != bInFoundry)
			{
				RightTag = R.bInFoundry ? TEXT("YARD") : TEXT("REACH");
				RightCol = P.Amber;
			}
			else
			{
				RightTag = FString::Printf(TEXT("%d"), R.Hp);
				RightCol = (R.Hp <= 30) ? P.EmberBright : P.IvorySoft;
			}

			const float TagW = static_cast<float>(Text.Measure(RightTag, TagPt, EWeight::Bold, 0.25f * S).X);
			const float MaxNameW = FMath::Max(28.f * S, TileW - 12.f * S - TagW - 6.f * S);
			const FString FittedName = FitTextToWidth(Text, R.DisplayName, NamePt,
				R.bIsSelf ? EWeight::Bold : EWeight::Regular, 0.15f * S, MaxNameW);

			const FLinearColor NameCol = R.bAway ? P.IvoryMuted
				: (R.bDowned ? P.EmberBright : (R.bIsSelf ? P.AmberBright : P.Ivory));
			Text.Draw(FittedName, TX + 5.5f * S, LabelY, NamePt, NameCol,
				R.bIsSelf ? EWeight::Bold : EWeight::Regular, 0.f, 0.5f, 0.15f * S, 0.78f);
			Text.Draw(RightTag, TX + TileW - 4.5f * S, LabelY, TagPt, RightCol,
				EWeight::Bold, 1.f, 0.5f, 0.25f * S, 0.78f);
		}

		return TopY + PanelH;
	}



	// ------------------------------------------------------------------ Shared Compact Boss Bar (Redrock Foundry)

	/**
	 * Top-center compact boss bar for the Part 5 Alpha Bellow-Bull:
	 * - Shared HP bar with trailing damage ghost, level, name, and group scale count.
	 * - Integrated Left / Right Valve integrity gauges + live Safe-Side cue.
	 * - Server-clock-anchored attack cast / phase bar (Cone, Line, Circle, Gold Stack Ring, Stagger).
	 * - Calm aftermath / respawn countdown when defeated.
	 * - Reuses DrawElementalStatusChips for Shock, Brittle, Exposed, and Burn.
	 */
	static void DrawFoundryBossBar(FTriBatch& B, const FTextDrawer& Text,
		const ABellowBull* Bull, const FBullTrack& Track,
		float ViewW, float TopY, float S, float Now,
		int32 GoldSoakers, bool bMeInGoldRing, const FVector& ViewForward,
		bool bSalvageWaiting = false, bool bCanSalvageNow = false)
	{
		if (!Bull)
		{
			return;
		}

		const FPalette& P = Colors();
		const double ServerNow = Bull->SyncedServerTime();
		const bool bDead = Bull->IsDead();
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

		// Integrated Valve Gauges + Safe-Side Cue row
		const float ValveY = BarY + BarH + 6.f * S;
		const float SafePillW = FMath::Clamp(InnerW * 0.34f, 118.f * S, 166.f * S);
		const float ValveGap = 8.f * S;
		const float ValveBlockW = (InnerW - SafePillW - ValveGap * 2.f) * 0.5f;
		const float ValveBarH = 3.2f * S;
		const float ValveBarY = ValveY + ValveRowH - ValveBarH - 1.f * S;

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
			B.AddRect(InnerX, ValveBarY, ValveBlockW, ValveBarH, WithAlpha(P.TealDeep, 0.55f));
		}

		// Right Valve bar
		const float RightValveX = InnerX + InnerW - ValveBlockW;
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
			B.AddRect(RightValveX, ValveBarY, ValveBlockW, ValveBarH, WithAlpha(P.TealDeep, 0.55f));
		}

		// Center Safe-Side pill
		const bool bSweepNow = (Phase == EBellowBullPhase::Charge || Phase == EBellowBullPhase::Vent);
		FString SafeLabel;
		FLinearColor SafeCol = P.IvoryMuted;
		FLinearColor SafeFill = WithAlpha(P.Well, 0.85f);
		if (bDead)
		{
			SafeLabel = TEXT("VENT SILENCED");
			SafeCol = P.IvoryMuted;
		}
		else if (Safe == EBellowBullSafeSide::Both)
		{
			SafeLabel = TEXT("SWEEP OFF \u00B7 RAMS");
			SafeCol = P.TealBright;
			SafeFill = WithAlpha(P.TealTint, 0.82f);
		}
		else if (Safe == EBellowBullSafeSide::Left)
		{
			SafeLabel = TEXT("LEFT VENT OFF");
			SafeCol = P.TealBright;
			SafeFill = WithAlpha(P.TealTint, bSweepNow ? 0.96f : 0.78f);
		}
		else if (Safe == EBellowBullSafeSide::Right)
		{
			SafeLabel = TEXT("RIGHT VENT OFF");
			SafeCol = P.TealBright;
			SafeFill = WithAlpha(P.TealTint, bSweepNow ? 0.96f : 0.78f);
		}
		else
		{
			SafeLabel = bSweepNow ? TEXT("FULL SWEEP") : TEXT("VALVES INTACT");
			SafeCol = bSweepNow ? P.EmberBright : P.IvoryMuted;
			SafeFill = bSweepNow ? SRGB(52, 18, 15, 0.92f) : WithAlpha(P.Well, 0.80f);
		}

		const float SafeX = CenterX - SafePillW * 0.5f;
		B.AddChamferPanel(SafeX, ValveY, SafePillW, ValveRowH, 3.f * S, 3.f * S, 3.f * S, 3.f * S,
			SafeFill, WithAlpha(P.ScrimDark, 0.88f),
			WithAlpha(Safe != EBellowBullSafeSide::None || bSweepNow ? SafeCol : P.Hairline, bSweepNow ? 0.92f : 0.65f),
			FMath::Max(1.f, 0.95f * S));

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
			CastCue = bSalvageWaiting
				? (bCanSalvageNow ? FString::Printf(TEXT("[%s] SALVAGE WRECK"), *CalyxPrefs::Get(Bull->GetWorld()).KeyLabel(ECalBind::Interact)) : TEXT("APPROACH WRECK"))
				: bHeld ? TEXT("SOMEBODY'S BAG IS FULL") : TEXT("NEXT BULL");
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
				// "Left valve" belongs to the animal. An instruction to move belongs
				// to the player, who usually faces it from the opposite direction.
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
			else // Circle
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

		// Header typography (right HP measured first so name never collides even at 20P & 1152x720)
		const float HeaderMidY = TopY + 8.f * S + HeaderH * 0.48f;
		const float LvPt = FMath::Max(7.8f, 8.6f * S);
		const float NamePt = FMath::Max(9.2f, 10.8f * S);
		const float HpPt = FMath::Max(7.8f, 8.9f * S);

		const FString HpReadout = bDead
			? FString(TEXT("DEFEATED"))
			: FString::Printf(TEXT("%d/%d (%d%%)"), CurHp, MaxHp, FMath::RoundToInt(Bull->HpRatio() * 100.f));
		const FVector2D HpSz = Text.Draw(HpReadout, InnerX + InnerW, HeaderMidY, HpPt,
			bDead ? P.AmberBright : P.IvorySoft, EWeight::Bold, 1.f, 0.5f, 0.2f * S, 0.82f);

		const FString LvStr = FString::Printf(TEXT("LV %d"), Bull->Level());
		const FVector2D LvSz = Text.Draw(LvStr, InnerX, HeaderMidY, LvPt, P.Amber, EWeight::Bold, 0.f, 0.5f, 0.4f * S, 0.82f);

		const FString ScaleStr = (Bull->ScaledPlayers() > 1)
			? FString::Printf(TEXT(" \u00B7 %dP"), Bull->ScaledPlayers())
			: FString();
		const float ScaleW = ScaleStr.IsEmpty() ? 0.f : static_cast<float>(Text.Measure(ScaleStr, LvPt, EWeight::Bold, 0.3f * S).X);
		const float NameStartX = InnerX + static_cast<float>(LvSz.X) + 6.5f * S;
		const float MaxNameW = FMath::Max(48.f * S, (InnerX + InnerW - static_cast<float>(HpSz.X) - 10.f * S - ScaleW) - NameStartX);

		const FString BossNameUpper = FitTextToWidth(Text, FString(Bull->DisplayName()).ToUpper(),
			NamePt, EWeight::Bold, 0.85f * S, MaxNameW);
		const FVector2D NameSz = Text.Draw(BossNameUpper, NameStartX, HeaderMidY,
			NamePt, P.Ivory, EWeight::Bold, 0.f, 0.5f, 0.85f * S, 0.85f);

		if (!ScaleStr.IsEmpty())
		{
			Text.Draw(ScaleStr, NameStartX + static_cast<float>(NameSz.X) + 3.f * S,
				HeaderMidY, LvPt, P.IvoryMuted, EWeight::Bold, 0.f, 0.5f, 0.3f * S, 0.78f);
		}

		// Valve labels & safe-side cue text
		const float ValveTextY = ValveY + 6.2f * S;
		const float ValvePt = FMath::Max(7.0f, 7.6f * S);
		Text.Draw(bLeftBroken ? TEXT("L VALVE BROKEN") : TEXT("LEFT VALVE"), InnerX, ValveTextY, ValvePt,
			bLeftBroken ? P.TealBright : P.IvorySoft, EWeight::Bold, 0.f, 0.5f, 0.4f * S, 0.78f);
		if (!bLeftBroken && !bDead)
		{
			const FString LPct = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Bull->PartHpRatio(BellowBullRules::LeftValvePart) * 100.f));
			Text.Draw(LPct, InnerX + ValveBlockW, ValveTextY, ValvePt, P.AmberBright, EWeight::Bold, 1.f, 0.5f, 0.2f * S, 0.78f);
		}

		Text.Draw(bRightBroken ? TEXT("R VALVE BROKEN") : TEXT("RIGHT VALVE"), RightValveX + ValveBlockW, ValveTextY, ValvePt,
			bRightBroken ? P.TealBright : P.IvorySoft, EWeight::Bold, 1.f, 0.5f, 0.4f * S, 0.78f);
		if (!bRightBroken && !bDead)
		{
			const FString RPct = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Bull->PartHpRatio(BellowBullRules::RightValvePart) * 100.f));
			Text.Draw(RPct, RightValveX, ValveTextY, ValvePt, P.AmberBright, EWeight::Bold, 0.f, 0.5f, 0.2f * S, 0.78f);
		}

		const float SafePt = FMath::Max(7.2f, 8.0f * S);
		const FString FittedSafe = FitTextToWidth(Text, SafeLabel, SafePt, EWeight::Bold, 0.5f * S, SafePillW - 8.f * S);
		Text.Draw(FittedSafe, CenterX, ValveY + ValveRowH * 0.5f, SafePt, SafeCol, EWeight::Bold, 0.5f, 0.5f, 0.5f * S, 0.80f);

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

		// Elemental status & buildup chips tucked below boss bar
		if (!bDead)
		{
			const FCalElements& Elem = Bull->Status();
			const bool bAnyElem = bExposed || bShocked || bBrittle || Bull->IsBurning()
				|| Elem.ShockBuildup01(ServerNow) > 0.04f
				|| Elem.FrostBuildup01(ServerNow) > 0.04f
				|| Elem.FireBuildup01(ServerNow) > 0.04f;
			if (bAnyElem)
			{
				// DrawElementalStatusChips anchors upward from BottomY, so reserve one chip height below BelowY
				DrawElementalStatusChips(B, Text, Elem, ServerNow, bExposed, Bull->RemainingExposedSec(),
					CenterX, BelowY + 17.5f * S, CardW, S, 0.96f, Now);
			}
		}
	}

	// ------------------------------------------------------------------ World-Space Gold Stack Ring Readout

	/**
	 * Restrained world-space or offscreen edge readout for the Gold Stack/Soak Ring
	 * so players immediately see required count, current soakers, and remaining seconds.
	 */
	static void DrawFoundryGoldRingIndicator(FTriBatch& B, const FTextDrawer& Text, const ACalyxHUD* Hud,
		const ABellowBull* Bull, const FVector& CamLoc, const FVector& CamFwd, const FVector& PlayerLoc,
		float ViewW, float ViewH, float PadX, float PadY, float S, float Now,
		int32 Soakers, bool bMeInside)
	{
		if (!Bull || Bull->ActiveTelegraph() != EBellowBullTelegraph::GoldRing)
		{
			return;
		}

		const FPalette& P = Colors();
		const int32 Req = FMath::Max(1, Bull->CastRequiredSoakers());
		const bool bContained = (Soakers >= Req);
		const float RemSec = Bull->CastTimeRemainingSec();
		const FVector RingCenter = Bull->CastOrigin();
		const FVector WorldAnchor = RingCenter + FVector(0.f, 0.f, 128.f);

		const FLinearColor Accent = bContained ? P.TealBright : P.AmberBright;
		const FLinearColor FillCol = bContained ? WithAlpha(P.TealTint, 0.92f) : SRGB(56, 39, 16, 0.94f);
		const float Pulse = bContained ? 0.92f : (0.72f + 0.28f * FMath::Sin(Now * 9.0f));

		FVector2D ScreenPos = FVector2D::ZeroVector;
		const bool bOnScreen = IsWorldPointOnScreen(Hud, CamLoc, CamFwd, WorldAnchor, ViewW, ViewH, 40.f * S, ScreenPos);

		if (bOnScreen)
		{
			const FString Label = bContained
				? FString::Printf(TEXT("STACKED %d/%d  %.1fs"), Soakers, Req, RemSec)
				: (bMeInside
					? FString::Printf(TEXT("STACK %d/%d  %.1fs"), Soakers, Req, RemSec)
					: FString::Printf(TEXT("SOAK %d/%d  %.1fs"), Soakers, Req, RemSec));

			const float Pt = FMath::Max(8.6f, 9.6f * S);
			const FVector2D Sz = Text.Measure(Label, Pt, EWeight::Bold, 0.5f * S);
			const float PillW = static_cast<float>(Sz.X) + 30.f * S;
			const float PillH = 22.f * S;
			const float PX = FMath::Clamp(static_cast<float>(ScreenPos.X), PillW * 0.5f + 16.f * S, ViewW - PillW * 0.5f - 16.f * S);
			const float PY = FMath::Clamp(static_cast<float>(ScreenPos.Y), 118.f * S, ViewH - 120.f * S);

			B.AddChamferPanel(PX - PillW * 0.5f, PY - PillH * 0.5f, PillW, PillH, 5.f * S, 5.f * S, 5.f * S, 5.f * S,
				FillCol, WithAlpha(P.ScrimDark, 0.90f), WithAlpha(Accent, Pulse), FMath::Max(1.1f, 1.25f * S));
			DrawTelegraphShapeGlyph(B, EBellowBullTelegraph::GoldRing,
				FVector2D(PX - PillW * 0.5f + 11.f * S, PY), 5.6f * S, Accent);
			B.Flush(Text.Canvas);

			Text.Draw(Label, PX + 6.5f * S, PY, Pt, bContained ? P.TealBright : P.Ivory,
				EWeight::Bold, 0.5f, 0.5f, 0.5f * S, 0.85f);
			return;
		}

		// Offscreen gold bearing indicator so teammates looking away spot the soak ring immediately
		const FVector2D Center(ViewW * 0.5, ViewH * 0.5);
		const FVector2D Dir = HorizontalBearing2D(PlayerLoc, RingCenter, CamFwd);
		const float HalfW = FMath::Max(80.f, ViewW * 0.5f - PadX - 68.f * S);
		const float HalfH = FMath::Max(60.f, ViewH * 0.5f - PadY - 88.f * S);
		const float ScaleX = FMath::Abs(Dir.X) > 0.001 ? HalfW / FMath::Abs(static_cast<float>(Dir.X)) : BIG_NUMBER;
		const float ScaleY = FMath::Abs(Dir.Y) > 0.001 ? HalfH / FMath::Abs(static_cast<float>(Dir.Y)) : BIG_NUMBER;
		const FVector2D Anchor = Center + Dir * FMath::Min(ScaleX, ScaleY);

		const int32 Meters = FMath::Max(1, FMath::RoundToInt(static_cast<float>(FVector::Dist2D(PlayerLoc, RingCenter)) / 100.f));
		const FString Label = FString::Printf(TEXT("SOAK %d/%d \u00B7 %dm"), Soakers, Req, Meters);
		const float Pt = FMath::Max(8.2f, 9.0f * S);
		const FVector2D Sz = Text.Measure(Label, Pt, EWeight::Bold, 0.4f * S);
		const float PillW = static_cast<float>(Sz.X) + 16.f * S;
		const float PillH = 20.f * S;
		const float PillX = FMath::Clamp(static_cast<float>(Anchor.X) - PillW * 0.5f, PadX + 16.f * S, ViewW - PadX - 16.f * S - PillW);
		const float PillY = FMath::Clamp(static_cast<float>(Anchor.Y) - PillH * 0.5f, PadY + 104.f * S, ViewH - PadY - 120.f * S - PillH);
		const FVector2D PillC(PillX + PillW * 0.5f, PillY + PillH * 0.5f);

		const float RimX = PillW * 0.5f + 6.5f * S;
		const float RimY = PillH * 0.5f + 6.5f * S;
		const float DartDist = FMath::Min(
			FMath::Abs(Dir.X) > 0.01 ? RimX / FMath::Abs(static_cast<float>(Dir.X)) : BIG_NUMBER,
			FMath::Abs(Dir.Y) > 0.01 ? RimY / FMath::Abs(static_cast<float>(Dir.Y)) : BIG_NUMBER);

		B.AddChamferPanel(PillX, PillY, PillW, PillH, 4.f * S, 4.f * S, 4.f * S, 4.f * S,
			FillCol, WithAlpha(P.ScrimDark, 0.90f), WithAlpha(Accent, Pulse), FMath::Max(1.1f, 1.2f * S));
		B.AddBearingDart(PillC + Dir * DartDist, Dir, 5.6f * S, Accent, P.Shadow);
		B.Flush(Text.Canvas);

		Text.Draw(Label, PillC.X, PillC.Y, Pt, P.Ivory, EWeight::Bold, 0.5f, 0.5f, 0.4f * S, 0.82f);
	}

	// ------------------------------------------------------------------ World-Space Bull Weakpoints, Reticle Scan & Hit Pops

	/**
	 * Subtle world-space valve/throat weakpoint markers + boss valve-break & recent hit popups.
	 * Main HP & cast timing live in the top-center shared boss bar (zero duplicate overhead HP bar).
	 */
	static void DrawFoundryBullWorldOverlay(FTriBatch& B, const FTextDrawer& Text, const ACalyxHUD* Hud,
		UWorld* World, const APlayerController* PC, const ACalyxCharacter* Me,
		const ABellowBull* Bull, FBullTrack& Track,
		const FVector& CamLoc, const FVector& CamFwd, const FVector& PlayerLoc,
		float ViewW, float ViewH, float S, float Now,
		bool bUnderReticle, int32 ReticlePartIdx, bool bCombatAiming,
		bool bShowSalvageTag = false)
	{
		if (!Bull)
		{
			return;
		}
		const FPalette& P = Colors();
		const FVector BodyW = Bull->TargetCenter();
		const float Dist = static_cast<float>(FVector::Dist(PlayerLoc, BodyW));
		const bool bOccluded = IsTargetOccluded(World, PC, Me, Bull, CamLoc, BodyW + FVector(0.f, 0.f, 70.f), BodyW);

		// Subtle world-space diamonds on exposed valves & copper throat when engaged, aimed, or close
		if (!Bull->IsDead() && !bOccluded && (Bull->IsEngaged() || bUnderReticle || bCombatAiming || Dist < 1800.f))
		{
			const float BaseAlpha = (1.f - FMath::SmoothStep(2800.f, 4400.f, Dist))
				* ((bUnderReticle || bCombatAiming) ? 0.96f : 0.72f);

			if (BaseAlpha > 0.04f)
			{
				for (int32 PartIdx = 0; PartIdx < BellowBullRules::PartCount; ++PartIdx)
				{
					if (!Bull->IsPartExposed(PartIdx))
					{
						continue;
					}
					const bool bHovered = bUnderReticle && (ReticlePartIdx == PartIdx);
					// Show unbreakable throat subtly when aiming/hovering; always show intact valves while engaged
					if (PartIdx == BellowBullRules::ThroatPart && !bHovered && !bCombatAiming)
					{
						continue;
					}

					const FVector PartW = Bull->PartCenter(PartIdx);
					const FProjPoint Pr = ProjectSafe(Hud, CamLoc, CamFwd, PartW, ViewW, ViewH, 24.f * S);
					if (!Pr.bValid || Pr.Dist > 4200.f)
					{
						continue;
					}

					const float DistScale = FMath::Clamp(1150.f / FMath::Max(Pr.Dist, 380.f), 0.74f, 1.18f);
					const float R = (bHovered ? 8.0f : (PartIdx == BellowBullRules::ThroatPart ? 6.4f : 7.0f)) * S * DistScale;
					const FLinearColor Col = bHovered ? P.AmberBright : WithAlpha(P.Amber, 0.88f);

					B.AddBackedDiamondOutline(Pr.Pos, R, FMath::Max(1.1f, (bHovered ? 1.45f : 1.2f) * S),
						WithAlpha(Col, BaseAlpha), SRGB(4, 9, 10, 0.78f * BaseAlpha));
					B.AddDiamond(Pr.Pos, (bHovered ? 2.1f : 1.7f) * S, WithAlpha(bHovered ? P.Ivory : Col, BaseAlpha));

					if (PartIdx == BellowBullRules::LeftValvePart || PartIdx == BellowBullRules::RightValvePart)
					{
						const float Ratio = Bull->PartHpRatio(PartIdx);
						if (Ratio < 0.99f && Ratio > 0.f)
						{
							B.AddArc(Pr.Pos, R + 3.2f * S, -90.f, -90.f + 360.f * Ratio, 16,
								FMath::Max(1.2f, 1.45f * S), WithAlpha(P.AmberBright, BaseAlpha * 0.94f));
						}
					}
				}
			}
		}

		// Personal salvage waypoint over fallen bull wreck until within [F] claim range
		if (Bull->IsDead() && bShowSalvageTag && !bOccluded)
		{
			const FProjPoint LootPr = ProjectSafe(Hud, CamLoc, CamFwd, Bull->GetActorLocation() + FVector(0.f, 0.f, 95.f), ViewW, ViewH, 28.f * S);
			if (LootPr.bValid)
			{
				const float Pulse = 0.72f + 0.28f * FMath::Sin(Now * 3.4f);
				const FString Tag = FString::Printf(TEXT("[%s] SALVAGE"), *CalyxPrefs::Get(World).KeyLabel(ECalBind::Interact));
				const float TagPt = FMath::Max(8.6f, 9.4f * S);
				const FVector2D TagSz = Text.Measure(Tag, TagPt, EWeight::Bold, 0.9f * S);
				const float PillW = static_cast<float>(TagSz.X) + 14.f * S;
				const float PillH = 19.f * S;
				const float TagY = static_cast<float>(LootPr.Pos.Y) - 18.f * S;

				B.AddBackedDiamondOutline(LootPr.Pos, 6.4f * S, FMath::Max(1.1f, 1.3f * S), WithAlpha(P.AmberBright, 0.94f * Pulse), P.Shadow);
				B.AddDiamond(LootPr.Pos, 2.2f * S, WithAlpha(P.Ivory, 0.98f));
				B.AddChamferPanel(static_cast<float>(LootPr.Pos.X) - PillW * 0.5f, TagY - PillH * 0.5f, PillW, PillH,
					4.f * S, 4.f * S, 4.f * S, 4.f * S,
					P.ScrimDark, P.ScrimDark, WithAlpha(P.AmberBright, 0.65f * Pulse), FMath::Max(1.f, 1.05f * S));
				B.Flush(Text.Canvas);
				Text.Draw(Tag, static_cast<float>(LootPr.Pos.X), TagY,
					TagPt, P.AmberBright, EWeight::Bold, 0.5f, 0.5f, 0.9f * S, 0.85f);
			}
		}

		// Valve-break banners and deduplicated recent boss hit numbers
		if (!bOccluded)
		{
			DrawDamagePopups(B, Text, Hud, CamLoc, CamFwd, ViewW, ViewH, S, Now, Track.EventPops);
		}
	}

	/** Compact reticle part scan readout tucked down-right of crosshair when aiming at Alpha Bellow-Bull parts. */
	static void DrawBullReticlePartScan(FTriBatch& B, const FTextDrawer& Text,
		const ABellowBull* Bull, int32 PartIndex,
		float CenterX, float CenterY, float ViewW, float ViewH, float S, bool bAiming)
	{
		if (!Bull || Bull->IsDead())
		{
			return;
		}

		const bool bValidExposedPart = (PartIndex >= 0 && PartIndex < BellowBullRules::PartCount) && Bull->IsPartExposed(PartIndex);
		if (!bValidExposedPart && !bAiming)
		{
			return;
		}

		const FPalette& P = Colors();
		FString TopLabel;
		FString RightTag;
		FString SubLabel;
		FLinearColor Accent = P.AmberBright;
		bool bHasBar = false;
		float BarFrac = 0.f;

		if (bValidExposedPart)
		{
			if (PartIndex == BellowBullRules::LeftValvePart)
			{
				TopLabel = TEXT("LEFT VALVE");
				RightTag = FString::Printf(TEXT("%d/%d"), Bull->PartHp(PartIndex), Bull->PartMaxHp(PartIndex));
				SubLabel = TEXT("BREAK TO OPEN LEFT SAFE SIDE");
				bHasBar = true;
				BarFrac = Bull->PartHpRatio(PartIndex);
			}
			else if (PartIndex == BellowBullRules::RightValvePart)
			{
				TopLabel = TEXT("RIGHT VALVE");
				RightTag = FString::Printf(TEXT("%d/%d"), Bull->PartHp(PartIndex), Bull->PartMaxHp(PartIndex));
				SubLabel = TEXT("BREAK TO OPEN RIGHT SAFE SIDE");
				bHasBar = true;
				BarFrac = Bull->PartHpRatio(PartIndex);
			}
			else
			{
				TopLabel = TEXT("COPPER THROAT");
				RightTag = TEXT("2.0\u00D7");
				SubLabel = TEXT("WEAKPOINT");
			}
		}
		else
		{
			if (!Bull->AreBothValvesBroken())
			{
				TopLabel = TEXT("ARMORED FLANK");
				SubLabel = TEXT("Aim for Pressure Valves or Throat");
				Accent = P.IvorySoft;
			}
			else
			{
				TopLabel = TEXT("VALVES BROKEN");
				SubLabel = TEXT("Weak: Copper Throat 2.0\u00D7");
				Accent = P.Amber;
			}
		}

		const float TopPt = FMath::Max(8.0f, 8.8f * S);
		const float TagPt = FMath::Max(7.8f, 8.4f * S);
		const float SubPt = FMath::Max(7.4f, 7.9f * S);
		const FVector2D TopSz = Text.Measure(TopLabel, TopPt, EWeight::Bold, 0.7f * S);
		const FVector2D TagSz = Text.Measure(RightTag, TagPt, EWeight::Bold, 0.35f * S);
		const FVector2D SubSz = Text.Measure(SubLabel, SubPt, EWeight::Regular, 0.25f * S);

		const float Row1W = static_cast<float>(TopSz.X) + (RightTag.IsEmpty() ? 0.f : (10.f * S + static_cast<float>(TagSz.X)));
		const float InnerW = FMath::Max(Row1W, static_cast<float>(SubSz.X));
		const float PadX = 8.5f * S;
		const float CardW = FMath::Clamp(InnerW + PadX * 2.f + 6.f * S, 114.f * S, 224.f * S);
		const float CardH = (bHasBar ? 38.f : 31.f) * S;

		const float X = FMath::Clamp(CenterX + 34.f * S, 16.f * S, ViewW - CardW - 16.f * S);
		const float Y = FMath::Clamp(CenterY + 24.f * S, 16.f * S, ViewH - CardH - 96.f * S);

		B.AddChamferPanel(X, Y, CardW, CardH, 3.f * S, 6.f * S, 6.f * S, 3.f * S,
			WithAlpha(P.ScrimDark, 0.88f), WithAlpha(P.ScrimSoft, 0.82f),
			WithAlpha(Accent, 0.72f), FMath::Max(1.f, 1.0f * S));
		B.AddRect(X, Y + 4.f * S, 2.2f * S, CardH - 8.f * S, Accent);

		const float TX = X + PadX + 2.f * S;
		const float BarW = CardW - PadX * 2.f - 2.f * S;
		if (bHasBar)
		{
			const float BY = Y + 19.5f * S;
			const float BH = 3.6f * S;
			B.AddRect(TX, BY, BarW, BH, WithAlpha(P.Well, 0.94f));
			if (BarFrac > 0.005f)
			{
				B.AddRectGradH(TX, BY, BarW * BarFrac, BH, P.Copper, P.AmberBright);
			}
		}

		B.Flush(Text.Canvas);

		const float Row1Y = Y + 10.5f * S;
		Text.Draw(TopLabel, TX, Row1Y, TopPt, bValidExposedPart ? Accent : P.Ivory, EWeight::Bold, 0.f, 0.5f, 0.7f * S, 0.82f);
		if (!RightTag.IsEmpty())
		{
			Text.Draw(RightTag, X + CardW - PadX, Row1Y, TagPt, P.Ivory, EWeight::Bold, 1.f, 0.5f, 0.35f * S, 0.82f);
		}
		Text.Draw(SubLabel, TX, Y + (bHasBar ? 30.f : 22.5f) * S, SubPt,
			WithAlpha(P.IvorySoft, 0.92f), EWeight::Regular, 0.f, 0.5f, 0.25f * S, 0.78f);
	}

	// ------------------------------------------------------------------ Downed Ally World Markers & Local Rescue Panel

	/**
	 * Always-visible Foundry downed-ally markers (shown even if [H] nameplates are off)
	 * displaying bleedout countdown or active revive ring onscreen, and edge bearing offscreen.
	 */
	static void DrawFoundryDownedAllies(FTriBatch& B, const FTextDrawer& Text, const ACalyxHUD* Hud,
		const UWorld* World, const ACalyxCharacter* Me, const ACalyxCharacter* RevivePromptTarget,
		const FVector& CamLoc, const FVector& CamFwd, const FVector& PlayerLoc,
		float ViewW, float ViewH, float PadX, float PadY, float S, float Now)
	{
		if (!World || !Me)
		{
			return;
		}

		const FPalette& P = Colors();
		const float Pulse = 0.65f + 0.35f * FMath::Sin(Now * 6.5f);
		TArray<FHudScreenRect, TInlineAllocator<12>> Placed;

		for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
		{
			const ACalyxCharacter* Ally = *It;
			if (!IsValid(Ally) || Ally == Me || Ally->IsActorBeingDestroyed() || Ally->IsHidden())
			{
				continue;
			}
			const UHuntPlayerComponent* AllyHunt = Ally->Hunt.Get();
			if (!AllyHunt || !AllyHunt->IsDowned() || !AllyHunt->IsInFoundry())
			{
				continue;
			}

			const FVector AllyLoc = Ally->GetActorLocation();
			const FVector MarkerWorld = AllyLoc + FVector(0.f, 0.f, 96.f);
			const bool bBeingRevived = AllyHunt->IsBeingRevived();
			const bool bPromptTarget = (Ally == RevivePromptTarget);
			const float DownLeft = AllyHunt->DownSecondsLeft();
			const float DownRemFrac = FMath::Clamp(1.f - AllyHunt->DownProgress01(), 0.f, 1.f);
			const float RevFrac = bBeingRevived ? FMath::Clamp(AllyHunt->Revive01(), 0.f, 1.f) : 0.f;
			const float RevLeft = bBeingRevived ? AllyHunt->ReviveSecondsLeft() : 0.f;

			const FString Name = TeammateDisplayName(Ally);
			const FLinearColor Accent = bBeingRevived ? P.TealBright : P.EmberBright;

			FVector2D ScreenPos = FVector2D::ZeroVector;
			const bool bOnScreen = IsWorldPointOnScreen(Hud, CamLoc, CamFwd, MarkerWorld, ViewW, ViewH, 28.f * S, ScreenPos);

			if (bOnScreen)
			{
				const float RingR = (bPromptTarget ? 12.5f : 10.5f) * S;
				float PX = FMath::Clamp(static_cast<float>(ScreenPos.X), 70.f * S, ViewW - 70.f * S);
				float PY = FMath::Clamp(static_cast<float>(ScreenPos.Y), 104.f * S, ViewH - 118.f * S);

				const FString StatusStr = bBeingRevived
					? FString::Printf(TEXT("%s \u00B7 REV %.1fs"), *Name, RevLeft)
					: (bPromptTarget
						? FString::Printf(TEXT("[%s] %s \u00B7 %.0fs"), *CalyxPrefs::Get(World).KeyLabel(ECalBind::Interact), *Name, FMath::CeilToFloat(DownLeft))
						: FString::Printf(TEXT("%s \u00B7 %.0fs"), *Name, FMath::CeilToFloat(DownLeft)));

				const float Pt = FMath::Max(8.0f, 8.9f * S);
				const FVector2D Sz = Text.Measure(StatusStr, Pt, EWeight::Bold, 0.35f * S);
				const float PillW = static_cast<float>(Sz.X) + 14.f * S;
				const float PillH = 17.5f * S;

				auto MakeRect = [&](float InY) -> FHudScreenRect
				{
					return {
						PX - PillW * 0.5f - 3.f * S,
						InY - RingR - PillH - 8.f * S,
						PX + PillW * 0.5f + 3.f * S,
						InY + RingR + 4.f * S
					};
				};

				for (int32 Try = 0; Try < 3; ++Try)
				{
					const FHudScreenRect Cand = MakeRect(PY);
					bool bOverlap = false;
					for (const FHudScreenRect& Ex : Placed)
					{
						if (Cand.Overlaps(Ex))
						{
							bOverlap = true;
							PY = Ex.MinY - RingR - 6.f * S;
							break;
						}
					}
					if (!bOverlap) break;
				}
				Placed.Add(MakeRect(PY));

				const FVector2D RingC(PX, PY);
				B.AddDiamond(RingC, RingR * 0.88f, WithAlpha(P.ScrimDark, 0.88f));
				B.AddArc(RingC, RingR, 0.f, 360.f, 20, FMath::Max(1.8f, 2.2f * S), WithAlpha(P.Well, 0.90f));
				const float ArcFrac = bBeingRevived ? RevFrac : DownRemFrac;
				if (ArcFrac > 0.01f)
				{
					B.AddArc(RingC, RingR, -90.f, -90.f + 360.f * ArcFrac, 20,
						FMath::Max(2.0f, 2.5f * S), WithAlpha(Accent, bBeingRevived ? 0.98f : Pulse));
				}
				DrawReviveCrossGlyph(B, RingC, RingR * 0.44f, Accent);

				const float PillY = PY - RingR - PillH * 0.5f - 5.f * S;
				B.AddChamferPanel(PX - PillW * 0.5f, PillY - PillH * 0.5f, PillW, PillH, 3.5f * S, 3.5f * S, 3.5f * S, 3.5f * S,
					WithAlpha(bBeingRevived ? P.TealTint : SRGB(46, 17, 14, 0.90f), 0.94f),
					WithAlpha(P.ScrimDark, 0.90f),
					WithAlpha(Accent, bPromptTarget ? 0.95f : 0.78f), FMath::Max(1.f, 1.05f * S));
				B.Flush(Text.Canvas);

				Text.Draw(StatusStr, PX, PillY, Pt, bPromptTarget ? P.Ivory : Accent, EWeight::Bold, 0.5f, 0.5f, 0.35f * S, 0.82f);
			}
			else
			{
				// Edge-clamped directional indicator for offscreen downed ally
				const FVector2D Center(ViewW * 0.5, ViewH * 0.5);
				const FVector2D Dir = HorizontalBearing2D(PlayerLoc, AllyLoc, CamFwd);
				const float HalfW = FMath::Max(80.f, ViewW * 0.5f - PadX - 66.f * S);
				const float HalfH = FMath::Max(60.f, ViewH * 0.5f - PadY - 88.f * S);
				const float ScaleX = FMath::Abs(Dir.X) > 0.001 ? HalfW / FMath::Abs(static_cast<float>(Dir.X)) : BIG_NUMBER;
				const float ScaleY = FMath::Abs(Dir.Y) > 0.001 ? HalfH / FMath::Abs(static_cast<float>(Dir.Y)) : BIG_NUMBER;
				const FVector2D Anchor = Center + Dir * FMath::Min(ScaleX, ScaleY);

				const int32 Meters = FMath::Max(1, FMath::RoundToInt(static_cast<float>(FVector::Dist2D(PlayerLoc, AllyLoc)) / 100.f));
				const FString Tag = bBeingRevived
					? FString::Printf(TEXT("REV \u00B7 %dm"), Meters)
					: FString::Printf(TEXT("DOWN %.0fs \u00B7 %dm"), FMath::CeilToFloat(DownLeft), Meters);
				const float Pt = FMath::Max(7.8f, 8.5f * S);
				const FVector2D Sz = Text.Measure(Tag, Pt, EWeight::Bold, 0.35f * S);
				const float PillW = static_cast<float>(Sz.X) + 14.f * S;
				const float PillH = 19.f * S;
				const float PillX = FMath::Clamp(static_cast<float>(Anchor.X) - PillW * 0.5f, PadX + 14.f * S, ViewW - PadX - 14.f * S - PillW);
				const float PillY = FMath::Clamp(static_cast<float>(Anchor.Y) - PillH * 0.5f, PadY + 104.f * S, ViewH - PadY - 120.f * S - PillH);
				const FVector2D PillC(PillX + PillW * 0.5f, PillY + PillH * 0.5f);

				const float RimX = PillW * 0.5f + 6.5f * S;
				const float RimY = PillH * 0.5f + 6.5f * S;
				const float DartDist = FMath::Min(
					FMath::Abs(Dir.X) > 0.01 ? RimX / FMath::Abs(static_cast<float>(Dir.X)) : BIG_NUMBER,
					FMath::Abs(Dir.Y) > 0.01 ? RimY / FMath::Abs(static_cast<float>(Dir.Y)) : BIG_NUMBER);

				B.AddChamferPanel(PillX, PillY, PillW, PillH, 4.f * S, 4.f * S, 4.f * S, 4.f * S,
					WithAlpha(bBeingRevived ? P.TealTint : SRGB(46, 17, 14, 0.90f), 0.92f),
					WithAlpha(P.ScrimDark, 0.88f), WithAlpha(Accent, Pulse), FMath::Max(1.f, 1.1f * S));
				B.AddBearingDart(PillC + Dir * DartDist, Dir, 5.2f * S, Accent, P.Shadow);
				B.Flush(Text.Canvas);

				Text.Draw(Tag, PillC.X, PillC.Y, Pt, P.Ivory, EWeight::Bold, 0.5f, 0.5f, 0.35f * S, 0.80f);
			}
		}
	}

	/**
	 * Centered lower-third progress bar when the local player is either:
	 * - Downed in the Foundry (showing bleedout countdown, wipe-accelerated return, or active ally revive), OR
	 * - Actively channeling a 3s revive on a downed ally (showing progress + [F] cancel cue).
	 */
	static void DrawLocalRescuePanel(FTriBatch& B, const FTextDrawer& Text,
		const UHuntPlayerComponent* HuntComp, float CenterX, float CenterY, float ViewW, float S, float Now)
	{
		if (!HuntComp)
		{
			return;
		}
		const bool bDowned = HuntComp->IsDowned();
		const bool bRescuing = !bDowned && HuntComp->IsRescuing();
		if (!bDowned && !bRescuing)
		{
			return;
		}

		const FPalette& P = Colors();
		const bool bBeingRevived = bDowned && HuntComp->IsBeingRevived();
		const float Pulse = 0.70f + 0.30f * FMath::Sin(Now * 5.5f);

		FString Title;
		FString RightTime;
		FString SubHint;
		float BarFrac = 0.f;
		FLinearColor Accent = P.TealBright;
		FLinearColor FillL = P.TealDeep;
		FLinearColor FillR = P.TealBright;
		FLinearColor PanelBg = WithAlpha(P.TealTint, 0.92f);
		bool bShowCancelKeycap = false;

		if (bRescuing)
		{
			const FString TargetName = TeammateDisplayName(HuntComp->GetRescueTarget());
			Title = FString::Printf(TEXT("REVIVING %s"), TargetName.IsEmpty() ? TEXT("ALLY") : *TargetName.ToUpper());
			RightTime = FString::Printf(TEXT("%.1fs"), HuntComp->ReviveSecondsLeft());
			SubHint = TEXT("Cancel revive \u00B7 Dodge to break away");
			BarFrac = FMath::Clamp(HuntComp->Revive01(), 0.f, 1.f);
			bShowCancelKeycap = true;
		}
		else if (bBeingRevived)
		{
			const FString RescuerName = TeammateDisplayName(HuntComp->GetRescuer());
			Title = FString::Printf(TEXT("BEING REVIVED BY %s"), RescuerName.IsEmpty() ? TEXT("ALLY") : *RescuerName.ToUpper());
			RightTime = FString::Printf(TEXT("%.1fs"), HuntComp->ReviveSecondsLeft());
			SubHint = FString::Printf(TEXT("Hold steady \u00B7 Down timer %.0fs"), FMath::CeilToFloat(HuntComp->DownSecondsLeft()));
			BarFrac = FMath::Clamp(HuntComp->Revive01(), 0.f, 1.f);
		}
		else
		{
			const float DownLeft = HuntComp->DownSecondsLeft();
			const bool bWipeAccel = HuntComp->DownDurationSeconds() > 0.f
				&& HuntComp->DownDurationSeconds() <= CalyxRescue::WipeDownedDurationSec + 0.5f;
			Title = bWipeAccel ? TEXT("NO STANDING ALLIES \u00B7 RETURNING") : TEXT("DOWNED");
			RightTime = FString::Printf(TEXT("%.1fs"), DownLeft);
			SubHint = bWipeAccel
				? TEXT("Safe respawn at Foundry arrival alcove")
				: TEXT("A nearby ally can revive you \u00B7 Safe respawn at 0s");
			BarFrac = FMath::Clamp(1.f - HuntComp->DownProgress01(), 0.f, 1.f);
			Accent = P.EmberBright;
			FillL = P.EmberDeep;
			FillR = P.EmberBright;
			PanelBg = SRGB(46, 17, 14, 0.92f);
		}

		const float TitlePt = FMath::Max(8.6f, 9.6f * S);
		const float SubPt = FMath::Max(7.6f, 8.3f * S);
		const FString RescueKey = CalyxPrefs::Get(HuntComp->GetWorld()).KeyLabel(ECalBind::Interact);
		const float KeyW = bShowCancelKeycap ? (MeasureKeycapWidth(Text, RescueKey, S * 0.84f) + 7.f * S) : 0.f;
		const float TitleRowW = 18.f * S
			+ static_cast<float>(Text.Measure(Title, TitlePt, EWeight::Bold, 0.65f * S).X)
			+ 16.f * S
			+ static_cast<float>(Text.Measure(RightTime, TitlePt, EWeight::Bold, 0.3f * S).X);
		const float SubRowW = KeyW + static_cast<float>(Text.Measure(SubHint, SubPt, EWeight::Regular, 0.15f * S).X);

		const float Pad = 11.f * S;
		const float CardW = FMath::Clamp(FMath::Max3(316.f * S, TitleRowW + Pad * 2.f, SubRowW + Pad * 2.f), 268.f * S, ViewW * 0.58f);
		const float CardH = 54.f * S;
		const float X = CenterX - CardW * 0.5f;
		const float Y = CenterY - CardH * 0.5f;
		const float InnerW = CardW - Pad * 2.f;

		B.AddChamferPanel(X, Y, CardW, CardH, 6.f * S, 6.f * S, 6.f * S, 6.f * S,
			PanelBg, WithAlpha(P.ScrimDark, 0.94f),
			WithAlpha(Accent, 0.85f * Pulse), FMath::Max(1.1f, 1.2f * S));
		DrawReviveCrossGlyph(B, FVector2D(X + Pad + 6.f * S, Y + 14.f * S), 5.2f * S, Accent);

		const float BarY = Y + 25.f * S;
		const float BarH = 5.6f * S;
		B.AddRect(X + Pad, BarY, InnerW, BarH, WithAlpha(P.Well, 0.95f));
		if (BarFrac > 0.004f)
		{
			B.AddRectGradH(X + Pad, BarY, InnerW * BarFrac, BarH, FillL, FillR);
		}

		B.Flush(Text.Canvas);

		const FVector2D TimeSz = Text.Draw(RightTime, X + CardW - Pad, Y + 14.f * S, TitlePt, Accent, EWeight::Bold, 1.f, 0.5f, 0.3f * S, 0.84f);
		const float MaxTitleW = FMath::Max(60.f * S, InnerW - 20.f * S - static_cast<float>(TimeSz.X) - 6.f * S);
		Text.Draw(FitTextToWidth(Text, Title, TitlePt, EWeight::Bold, 0.65f * S, MaxTitleW),
			X + Pad + 16.f * S, Y + 14.f * S, TitlePt, P.Ivory, EWeight::Bold, 0.f, 0.5f, 0.65f * S, 0.84f);

		const float SubY = Y + 42.f * S;
		if (bShowCancelKeycap)
		{
			const FString FittedSub = FitTextToWidth(Text, SubHint, SubPt, EWeight::Regular, 0.15f * S, FMath::Max(60.f * S, InnerW - KeyW));
			const FVector2D SubSz = Text.Measure(FittedSub, SubPt, EWeight::Regular, 0.15f * S);
			const float RowW = KeyW + static_cast<float>(SubSz.X);
			const float StartX = CenterX - RowW * 0.5f;
			const float DrawnKW = DrawKeycap(B, Text, RescueKey, StartX, SubY, S * 0.84f, WithAlpha(P.TealBright, 0.85f), P.Ivory);
			Text.Draw(FittedSub, StartX + DrawnKW + 7.f * S, SubY, SubPt, P.IvorySoft, EWeight::Regular, 0.f, 0.5f, 0.15f * S, 0.78f);
		}
		else
		{
			const FString FittedSub = FitTextToWidth(Text, SubHint, SubPt, EWeight::Regular, 0.15f * S, InnerW);
			Text.Draw(FittedSub, CenterX, SubY, SubPt, P.IvorySoft, EWeight::Regular, 0.5f, 0.5f, 0.15f * S, 0.78f);
		}
	}

	/**
	 * Restrained contextual [F] prompt with optional short subtitle & portal/revive glyph
	 * for Enter Foundry, Return to Emerald Reach, and Revive Downed Ally.
	 */
	static void DrawFoundryContextPrompt(FTriBatch& B, const FTextDrawer& Text,
		FStringView KeyLabel, FStringView ActionLabel, FStringView SubLabel,
		float CenterX, float CenterY, float S, float Now,
		const FLinearColor& Accent, bool bPortalGlyph, bool bReviveGlyph)
	{
		const FPalette& P = Colors();
		const bool bHasSub = !SubLabel.IsEmpty();
		const float ActPt = FMath::Max(9.6f, 13.4f * S);
		const float SubPt = FMath::Max(8.f, 10.f * S);
		const float KeyPt = FMath::Max(9.4f, 12.f * S);
		const float ActW = float(Text.Measure(ActionLabel, ActPt, EWeight::Bold, .25f * S).X);
		const float SubW = bHasSub ? float(Text.Measure(SubLabel, SubPt).X) : 0.f;
		const float KeyW = FMath::Max(29.f * S, 14.f * S + float(Text.Measure(KeyLabel, KeyPt, EWeight::Bold).X));
		const float Glyph = (bPortalGlyph || bReviveGlyph) ? 22.f * S : 0.f;
		const float Width = KeyW + 13.f * S + Glyph + FMath::Max(ActW, SubW);
		const float Height = (bHasSub ? 49.f : 35.f) * S;
		const float X = CenterX - Width * .5f, TextX = X + KeyW + 13.f * S + Glyph;
		const float Radius = 14.5f * S;
		DrawFieldWash(B, X - 9.f * S, CenterY - Height * .5f, Width + 18.f * S, Height, 57.f * S, .79f);
		const FVector2D Key(X + KeyW * .5f, CenterY);
		const float Span = FMath::Max(0.f, KeyW * .5f - Radius);
		const FVector2D A = Key - FVector2D(Span, 0.), D = Key + FVector2D(Span, 0.);
		const FVector2D Up(0., Radius);
		for (int32 I = 0; I < 12; ++I)
		{
			const double Ang = UE_DOUBLE_PI * I / 12., NextAng = UE_DOUBLE_PI * (I+1) / 12.;
			const FVector2D V(FMath::Sin(Ang) * Radius, FMath::Cos(Ang) * Radius);
			const FVector2D U(FMath::Sin(NextAng) * Radius, FMath::Cos(NextAng) * Radius);
			B.AddTri(A, A - V, A - U, P.Ivory);
			B.AddTri(D, D + V, D + U, P.Ivory);
		}
		if (Span > 0.f) B.AddQuad(A - Up, D - Up, D + Up, A + Up, P.Ivory);
		B.AddArc(D, Radius + 3.5f * S, -51.f, 51.f, 10, FMath::Max(1.f, S * 1.35f),
			WithAlpha(Accent, .82f + .18f * FMath::Sin(Now * 3.f)));
		const FVector2D Mark(TextX - 14.f * S, CenterY);
		if (bPortalGlyph) DrawPortalGateGlyph(B, Mark, 7.f * S, P.IvorySoft, Accent);
		else if (bReviveGlyph) DrawReviveCrossGlyph(B, Mark, 6.f * S, Accent);
		B.Flush(Text.Canvas);

		Text.Draw(KeyLabel, float(Key.X), CenterY, KeyPt, SRGB(36, 22, 15, 1.f), EWeight::Bold, .5f, .5f, 0.f, 0.f);
		Text.Draw(ActionLabel, TextX, CenterY - (bHasSub ? 8.5f * S : 0.f), ActPt, P.Ivory, EWeight::Bold, 0.f, .5f, .25f * S, .93f);
		if (bHasSub) Text.Draw(SubLabel, TextX, CenterY + 11.f * S, SubPt, Accent, EWeight::Regular, 0.f, .5f, 0.f, .86f);
	}