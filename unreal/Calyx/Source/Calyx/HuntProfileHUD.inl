// Part 6 local-profile desktop HUD helpers included inside namespace CalyxHuntHUD (HuntHUD.cpp).
// Reuses FPalette, Colors(), SRGB(), WithAlpha(), FTriBatch, FTextDrawer, EWeight, DrawKeycap,
// MeasureKeycapWidth, ProjectSafe, IsTargetOccluded, ClipWorldSegmentToNearPlane, FitTextToWidth,
// DrawSkillGlyph, DrawSpearGlyph, DrawBowGlyph, SkillAccentColor, SkillShortName, and SkillShortMeaning.

	// ------------------------------------------------------------------ Profile HUD state (multiplayer / PIE safe)

	struct FProfileGearNotice
	{
		ECalItem Kind = ECalItem::None;
		ECalRarity Rarity = ECalRarity::Common;
		bool bIsCoil = false;
		bool bSkillUnlock = false;
		ECalAction UnlockedAction = ECalAction::None;
		int32 MasteryLevel = 0;
		ECalyxWeapon MasteryWeapon = ECalyxWeapon::Spear;
		bool bForged = false;
		int32 CraftSkill = INDEX_NONE; // a Workshop skill that gained a level
		int32 CraftLevel = 0;
		float SpawnTime = -1000.f;
	};

	// Workshop skills, in the order they are shown.
	static constexpr int32 CraftSkillCount = 4;

	static const TCHAR* CraftSkillName(int32 Skill)
	{
		static const TCHAR* Names[CraftSkillCount] = { TEXT("Foraging"), TEXT("Salvaging"), TEXT("Brewing"), TEXT("Forging") };
		return Names[Skill];
	}

	static int32 CraftSkillXP(const FCalProgress& Progress, int32 Skill)
	{
		return Skill == 0 ? Progress.ForagingXP : Skill == 1 ? Progress.SalvagingXP : Skill == 2 ? Progress.BrewingXP : Progress.ForgingXP;
	}

	struct FProfileHudState
	{
		TWeakObjectPtr<UWorld> World;
		float LastTime = -1.f;

		bool bInit = false;
		int32 LastSlot = 0;
		int32 LastRevision = -1;
		int32 LastXP = 0;
		int32 LastWeaponXP[CalyxRoster::WeaponCount] = {};
		int32 LastShards = 0;
		int32 LastSalvage = 0;
		int32 LastLevel = 1;
		int32 LastWeaponMastery[CalyxRoster::WeaponCount] = { 1, 1, 1, 1, 1 };
		int32 LastSalveCount = 0;
		int32 LastLeaf = 0;
		int32 LastCraftXP[CraftSkillCount] = {};
		int32 RecipesReady = 0; // how many can be made now, for the hint at the forge
		int32 PrevPlayerMaxHp = UHuntPlayerComponent::MaxHp;
		FString LastNotice;
		TSet<FGuid> KnownItemIds;

		float ShownXpFrac = 0.f;
		float ShownMasteryFrac[CalyxRoster::WeaponCount] = {};
		float XpGainTime = -1000.f;
		float MasteryGainTime[CalyxRoster::WeaponCount] = { -1000.f, -1000.f, -1000.f, -1000.f, -1000.f };
		float SalveUseTime = -1000.f;
		float SkillUnlockTime[CalyxRoster::WeaponCount][CalyxWeapons::SkillSlotCount] = {
			{ -1000.f, -1000.f, -1000.f, -1000.f },
			{ -1000.f, -1000.f, -1000.f, -1000.f },
			{ -1000.f, -1000.f, -1000.f, -1000.f },
			{ -1000.f, -1000.f, -1000.f, -1000.f },
			{ -1000.f, -1000.f, -1000.f, -1000.f }
		};

		// Level-up banner
		int32 LevelUpValue = 0;
		float LevelUpTime = -1000.f;

		// Batched progression / reward toast (XP, 5-weapon mastery, shards, salvage, salves)
		float RewardToastTime = -1000.f;
		int32 RewardXP = 0;
		int32 RewardWeaponXP[CalyxRoster::WeaponCount] = {};
		int32 RewardShards = 0;
		int32 RewardSalvage = 0;
		int32 RewardSalves = 0;
		int32 RewardLeaf = 0;
		int32 RewardCraftXP[CraftSkillCount] = {};

		// New salvaged gear / coil / skill-unlock notices (right-side stack, capped cleanly)
		TArray<FProfileGearNotice, TInlineAllocator<6>> Notices;

		// Brief feedback whisper from UCalyxProfileComponent::Notice()
		FString FeedbackText;
		float FeedbackTime = -1000.f;

		void Reset(UWorld* InWorld = nullptr, float Now = -1.f)
		{
			*this = FProfileHudState();
			World = InWorld;
			LastTime = Now;
		}
	};

	static TMap<TWeakObjectPtr<const ACalyxHUD>, FProfileHudState>& ProfileStateRegistry()
	{
		static TMap<TWeakObjectPtr<const ACalyxHUD>, FProfileHudState> Registry;
		return Registry;
	}

	static FProfileHudState& AcquireProfileState(const ACalyxHUD* Hud, UWorld* World, float Now)
	{
		auto& Reg = ProfileStateRegistry();
		for (auto It = Reg.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}

		FProfileHudState& PState = Reg.FindOrAdd(TWeakObjectPtr<const ACalyxHUD>(Hud));
		if (PState.World.Get() != World || PState.LastTime < 0.f || Now < PState.LastTime - 0.1f)
		{
			PState.Reset(World, Now);
		}
		else
		{
			PState.LastTime = Now;
		}
		return PState;
	}

	// ------------------------------------------------------------------ Profile & gear contract helpers

	static FLinearColor RarityPrimaryColor(ECalRarity Rarity)
	{
		const FPalette& P = Colors();
		switch (Rarity)
		{
		case ECalRarity::Epic:   return SRGB(216, 158, 246, 1.00f);
		case ECalRarity::Rare:   return P.Frost;
		default:                 return P.Ivory;
		}
	}

	static FLinearColor RarityRimColor(ECalRarity Rarity)
	{
		const FPalette& P = Colors();
		switch (Rarity)
		{
		case ECalRarity::Epic:   return P.AmberBright;
		case ECalRarity::Rare:   return P.TealBright;
		default:                 return P.IvorySoft;
		}
	}

	static const TCHAR* RarityLabel(ECalRarity Rarity)
	{
		switch (Rarity)
		{
		case ECalRarity::Epic:   return TEXT("Epic");
		case ECalRarity::Rare:   return TEXT("Rare");
		default:                 return TEXT("Common");
		}
	}

	static const TCHAR* GearSlotLabel(ECalSlot Slot)
	{
		switch (Slot)
		{
		case ECalSlot::Primary:   return TEXT("Primary");
		case ECalSlot::Secondary: return TEXT("Secondary");
		case ECalSlot::Head:      return TEXT("Head");
		case ECalSlot::Chest:     return TEXT("Chest");
		case ECalSlot::Gloves:    return TEXT("Gloves");
		case ECalSlot::Legs:      return TEXT("Legs");
		case ECalSlot::Back:      return TEXT("Back");
		default:                  return TEXT("Gear");
		}
	}

	static int32 ResolveProfileSalveAmount(const FCalGearStats& GearStats)
	{
		return FMath::Max(1, FMath::RoundToInt(static_cast<float>(CalyxGear::SalveHeal) * FMath::Max(0.1f, GearStats.HealingScale)));
	}

	static const TCHAR* GearWeightLabel(ECalWeight Weight)
	{
		switch (Weight)
		{
		case ECalWeight::Light:  return TEXT("Light");
		case ECalWeight::Medium: return TEXT("Medium");
		case ECalWeight::Heavy:  return TEXT("Heavy");
		default:                 return TEXT("");
		}
	}

	static int32 CountProfileSalves(const FCalProgress& Progress)
	{
		int32 Total = 0;
		for (const FCalItemRow& Row : Progress.Items)
		{
			if (Row.Kind == ECalItem::HealingSalve && Row.Quantity > 0)
			{
				Total += Row.Quantity;
			}
		}
		return Total;
	}

	static float ComputeCurveProgress01(int32 CurrentXP, int32 CurLevel, int32 MaxLevel,
		int32 (*ThresholdFn)(int32), int32& OutInto, int32& OutSpan)
	{
		if (CurLevel >= MaxLevel)
		{
			OutInto = 0;
			OutSpan = 0;
			return 1.f;
		}
		const int32 FloorXP = ThresholdFn(CurLevel);
		const int32 NextXP = ThresholdFn(CurLevel + 1);
		OutSpan = FMath::Max(1, NextXP - FloorXP);
		OutInto = FMath::Clamp(CurrentXP - FloorXP, 0, OutSpan);
		return FMath::Clamp(static_cast<float>(OutInto) / static_cast<float>(OutSpan), 0.f, 1.f);
	}

	/** Derives the lowest Mastery level unlocking Slot directly from CalyxGear so HUD never drifts from rules. */
	static int32 RequiredMasteryForSlot(int32 Slot)
	{
		for (int32 M = 1; M <= CalyxGear::MaxLevel; ++M)
		{
			if (CalyxGear::SkillUnlocked(CalyxGear::MasteryXP(M), Slot))
			{
				return M;
			}
		}
		return CalyxGear::MaxLevel;
	}

	/** Adapts player MaxHp automatically if HuntPlayerComponent or FCalGearStats exposes scaled MaxHp. */
	template <typename TComp, typename TStats>
	static int32 ResolveProfileMaxHp(const TComp* HuntComp, const TStats& GearStats)
	{
		if (HuntComp)
		{
			if constexpr (requires { HuntComp->GetMaxHp(); })
			{
				return FMath::Max(1, HuntComp->GetMaxHp());
			}
			else if constexpr (requires { HuntComp->CurrentMaxHp(); })
			{
				return FMath::Max(1, HuntComp->CurrentMaxHp());
			}
			else if constexpr (requires { HuntComp->MaxHpValue(); })
			{
				return FMath::Max(1, HuntComp->MaxHpValue());
			}
		}
		if constexpr (requires { GearStats.MaxHp; })
		{
			if (GearStats.MaxHp > 0)
			{
				return GearStats.MaxHp;
			}
		}
		const int32 Base = UHuntPlayerComponent::MaxHp;
		return HuntComp ? FMath::Max(Base, HuntComp->Hp) : Base;
	}

	/** Adapts dodge stamina notch fraction automatically if Combat or FCalGearStats scales MaxStamina. */
	template <typename TCombat, typename TStats>
	static float ResolveProfileRollNotchFrac(const TCombat* Combat, const TStats& GearStats)
	{
		if (Combat)
		{
			if constexpr (requires { Combat->RollStaminaCost01(); })
			{
				return FMath::Clamp(Combat->RollStaminaCost01(), 0.05f, 0.95f);
			}
			else if constexpr (requires { Combat->GetMaxStamina(); })
			{
				const float MaxS = FMath::Max(1.f, Combat->GetMaxStamina());
				return FMath::Clamp(CalyxCombatConstants::RollStaminaCost / MaxS, 0.05f, 0.95f);
			}
		}
		if constexpr (requires { GearStats.MaxStamina; })
		{
			if (GearStats.MaxStamina > 1.f)
			{
				return FMath::Clamp(CalyxCombatConstants::RollStaminaCost / GearStats.MaxStamina, 0.05f, 0.95f);
			}
		}
		return CalyxCombatConstants::RollStaminaCost / CalyxCombatConstants::MaxStamina;
	}

	// ------------------------------------------------------------------ Hand-crafted glyphs (padlock, salve vial, gear crest)

	/** Crisp padlock glyph for mastery-gated locked skills. */
	static void DrawPadlockGlyph(FTriBatch& B, const FVector2D& C, float R,
		const FLinearColor& ShackleCol, const FLinearColor& BodyCol, const FLinearColor& CoreCol)
	{
		const float Thick = FMath::Max(1.25f, R * 0.22f);
		// U-shaped shackle arch
		const FVector2D ArchC = C + FVector2D(0.0, -R * 0.26f);
		const float ArchR = R * 0.44f;
		B.AddArc(ArchC, ArchR, -180.f, 0.f, 10, Thick, ShackleCol);
		B.AddStroke(ArchC + FVector2D(-ArchR, 0.0), C + FVector2D(-ArchR, R * 0.02f), Thick, ShackleCol);
		B.AddStroke(ArchC + FVector2D( ArchR, 0.0), C + FVector2D( ArchR, R * 0.02f), Thick, ShackleCol);

		// Chamfered lock body
		const float BodyW = R * 1.24f;
		const float BodyH = R * 0.92f;
		const float Cut = R * 0.18f;
		B.AddChamferPanel(static_cast<float>(C.X) - BodyW * 0.5f, static_cast<float>(C.Y) - R * 0.06f,
			BodyW, BodyH, Cut, Cut, Cut, Cut,
			BodyCol, WithAlpha(BodyCol, 0.85f), ShackleCol, FMath::Max(1.f, R * 0.12f));

		// Tiny keyhole diamond
		B.AddDiamond(C + FVector2D(0.0, R * 0.36f), R * 0.19f, CoreCol);
	}

	/** Restrained botanical apothecary salve vial glyph for consumable quick-slot [5]. */
	static void DrawSalveVialGlyph(FTriBatch& B, const FVector2D& C, float R,
		const FLinearColor& GlassCol, const FLinearColor& LiquidCol, const FLinearColor& CorkCol, bool bHasStock)
	{
		const float Thick = FMath::Max(1.2f, R * 0.14f);
		// Cork stopper & narrow neck
		B.AddRect(static_cast<float>(C.X) - R * 0.22f, static_cast<float>(C.Y) - R * 0.92f, R * 0.44f, R * 0.24f, CorkCol);
		B.AddStroke(C + FVector2D(-R * 0.34f, -R * 0.64f), C + FVector2D(R * 0.34f, -R * 0.64f), Thick, GlassCol);
		B.AddStroke(C + FVector2D(-R * 0.20f, -R * 0.62f), C + FVector2D(-R * 0.20f, -R * 0.34f), Thick, GlassCol);
		B.AddStroke(C + FVector2D( R * 0.20f, -R * 0.62f), C + FVector2D( R * 0.20f, -R * 0.34f), Thick, GlassCol);

		// Octagonal glass flask silhouette
		const FVector2D Body[6] = {
			C + FVector2D(-R * 0.24f, -R * 0.34f),
			C + FVector2D( R * 0.24f, -R * 0.34f),
			C + FVector2D( R * 0.64f,  R * 0.14f),
			C + FVector2D( R * 0.44f,  R * 0.80f),
			C + FVector2D(-R * 0.44f,  R * 0.80f),
			C + FVector2D(-R * 0.64f,  R * 0.14f)
		};

		if (bHasStock)
		{
			// Inner botanical draught fill in lower two-thirds
			const FVector2D Fill[4] = {
				C + FVector2D(-R * 0.50f,  R * 0.14f),
				C + FVector2D( R * 0.50f,  R * 0.14f),
				C + FVector2D( R * 0.37f,  R * 0.72f),
				C + FVector2D(-R * 0.37f,  R * 0.72f)
			};
			B.AddConvexPoly(Fill, 4, WithAlpha(LiquidCol, 0.88f));
			// Small restorative cross glint inside flask
			const float Cr = R * 0.22f;
			const FVector2D CrossC = C + FVector2D(0.0, R * 0.42f);
			B.AddStroke(CrossC + FVector2D(-Cr, 0.0), CrossC + FVector2D(Cr, 0.0), FMath::Max(1.1f, R * 0.13f), GlassCol);
			B.AddStroke(CrossC + FVector2D(0.0, -Cr), CrossC + FVector2D(0.0, Cr), FMath::Max(1.1f, R * 0.13f), GlassCol);
		}
		else
		{
			B.AddConvexPoly(Body, 6, WithAlpha(GlassCol, 0.12f));
		}

		B.AddPolyline(Body, 6, true, Thick, GlassCol);
	}

	/** Compact armor/coil emblem for new salvaged gear notices. */
	static void DrawLootItemGlyph(FTriBatch& B, ECalItem Kind, const FVector2D& C, float R,
		const FLinearColor& Ink, const FLinearColor& Accent)
	{
		const float Thick = FMath::Max(1.2f, R * 0.15f);
		if (CalyxGear::IsCoil(Kind))
		{
			// Concentric Mod Coil ring + copper core
			B.AddArc(C, R * 0.76f, 0.f, 360.f, 16, Thick, Accent);
			B.AddDiamondOutline(C, R * 0.48f, Thick * 0.85f, WithAlpha(Ink, 0.88f));
			B.AddDiamond(C, R * 0.24f, Accent);
			return;
		}
		if (CalyxGear::IsWeapon(Kind))
		{
			switch (Kind)
			{
			case ECalItem::HunterBow:   DrawWeaponGlyph(B, ECalyxWeapon::Bow, C, R, Ink, Accent); return;
			case ECalItem::ShockMaul:   DrawWeaponGlyph(B, ECalyxWeapon::Maul, C, R, Ink, Accent); return;
			case ECalItem::PulseStaff:  DrawWeaponGlyph(B, ECalyxWeapon::Pulse, C, R, Ink, Accent); return;
			case ECalItem::MenderStaff: DrawWeaponGlyph(B, ECalyxWeapon::Mender, C, R, Ink, Accent); return;
			default:                    DrawWeaponGlyph(B, ECalyxWeapon::Spear, C, R, Ink, Accent); return;
			}
		}
		const FCalItemInfo& Info = CalyxGear::Info(Kind);
		switch (Info.Slot)
		{
		case ECalSlot::Primary:
			DrawWeaponGlyph(B, ECalyxWeapon::Spear, C, R, Ink, Accent);
			break;
		case ECalSlot::Secondary:
			DrawWeaponGlyph(B, ECalyxWeapon::Bow, C, R, Ink, Accent);
			break;
		case ECalSlot::Back:
			DrawMantleGlyph(B, C, R, Ink, Accent);
			break;
		default:
		{
			// Grounded Calyx armor crest shield
			const FVector2D Shield[5] = {
				C + FVector2D(-R * 0.62f, -R * 0.64f),
				C + FVector2D( R * 0.62f, -R * 0.64f),
				C + FVector2D( R * 0.56f,  R * 0.14f),
				C + FVector2D( 0.0,        R * 0.78f),
				C + FVector2D(-R * 0.56f,  R * 0.14f)
			};
			B.AddConvexPoly(Shield, 5, WithAlpha(Accent, 0.24f));
			B.AddPolyline(Shield, 5, true, Thick, Ink);
			B.AddDiamond(C + FVector2D(0.0, -R * 0.06f), R * 0.28f, Accent);
			break;
		}
		}
	}

	// ------------------------------------------------------------------ Profile progression state tracking

	static int32 CountReadyRecipes(const FCalProgress& Progress)
	{
		int32 Ready = 0;
		FString Ignored;
		for (const FCalRecipe& Recipe : CalyxCraft::Recipes()) Ready += CalyxCraft::CanMake(Progress, Recipe.Id, Ignored) ? 1 : 0;
		return Ready;
	}

	/**
	 * Tracks server-committed FCalProgress deltas without phantom startup notifications.
	 * Emits level-up banners, weapon mastery skill-unlock glints, new salvaged gear notices,
	 * and batched progression/reward toasts.
	 */
	static void UpdateProfileHudState(FProfileHudState& PState, const UCalyxProfileComponent* Profile,
		float Now, float Dt, bool bSheetOpen)
	{
		if (!Profile || !Profile->Enabled() || !Profile->Playing())
		{
			UWorld* SavedWorld = PState.World.Get();
			PState.Reset(SavedWorld, Now);
			return;
		}

		const FCalProgress& Prog = Profile->Progress();
		const int32 Slot = Profile->LocalSlot();
		const bool bStateReady = (Prog.Revision > 0) || (Prog.Items.Num() > 0) || !Prog.Name.IsEmpty();
		if (!bStateReady)
		{
			return;
		}

		const int32 CurLevel = CalyxGear::Level(Prog.XP);
		const int32 CurSalves = CountProfileSalves(Prog);
		int32 CurWeaponXP[CalyxRoster::WeaponCount] = {};
		int32 CurWeaponM[CalyxRoster::WeaponCount] = {};
		float TargetMasteryFrac[CalyxRoster::WeaponCount] = {};

		int32 UnusedInto = 0, UnusedSpan = 0;
		const float TargetXpFrac = ComputeCurveProgress01(Prog.XP, CurLevel, CalyxGear::MaxLevel, &CalyxGear::LevelXP, UnusedInto, UnusedSpan);
		for (int32 WIdx = 0; WIdx < CalyxRoster::WeaponCount; ++WIdx)
		{
			const ECalyxWeapon Weapon = static_cast<ECalyxWeapon>(WIdx);
			CurWeaponXP[WIdx] = CalyxGear::WeaponXP(Prog, Weapon);
			CurWeaponM[WIdx] = CalyxGear::Mastery(CurWeaponXP[WIdx]);
			TargetMasteryFrac[WIdx] = ComputeCurveProgress01(CurWeaponXP[WIdx], CurWeaponM[WIdx], CalyxGear::MaxLevel, &CalyxGear::MasteryXP, UnusedInto, UnusedSpan);
		}

		if (!PState.bInit || PState.LastSlot != Slot)
		{
			UWorld* SavedWorld = PState.World.Get();
			PState.Reset(SavedWorld, Now);
			PState.bInit = true;
			PState.LastSlot = Slot;
			PState.LastRevision = Prog.Revision;
			PState.LastXP = Prog.XP;
			PState.LastShards = Prog.Shards;
			PState.LastSalvage = Prog.Salvage;
			PState.LastLevel = CurLevel;
			PState.LastSalveCount = CurSalves;
			PState.LastLeaf = CalyxCraft::LeafCount(Prog);
			for (int32 Skill = 0; Skill < CraftSkillCount; ++Skill) PState.LastCraftXP[Skill] = CraftSkillXP(Prog, Skill);
			PState.RecipesReady = CountReadyRecipes(Prog);
			PState.LastNotice = Profile->Notice();
			PState.ShownXpFrac = TargetXpFrac;
			for (int32 WIdx = 0; WIdx < CalyxRoster::WeaponCount; ++WIdx)
			{
				PState.LastWeaponXP[WIdx] = CurWeaponXP[WIdx];
				PState.LastWeaponMastery[WIdx] = CurWeaponM[WIdx];
				PState.ShownMasteryFrac[WIdx] = TargetMasteryFrac[WIdx];
			}
			for (const FCalItemRow& Row : Prog.Items)
			{
				if (Row.Id.IsValid())
				{
					PState.KnownItemIds.Add(Row.Id);
				}
			}
			return;
		}

		// Smoothly interpolate displayed XP & mastery bars (snap cleanly across a level wrap)
		if (CurLevel > PState.LastLevel)
		{
			PState.ShownXpFrac = 0.f;
		}
		PState.ShownXpFrac = FMath::FInterpTo(PState.ShownXpFrac, TargetXpFrac, Dt, 8.f);
		for (int32 WIdx = 0; WIdx < CalyxRoster::WeaponCount; ++WIdx)
		{
			if (CurWeaponM[WIdx] > PState.LastWeaponMastery[WIdx])
			{
				PState.ShownMasteryFrac[WIdx] = 0.f;
			}
			PState.ShownMasteryFrac[WIdx] = FMath::FInterpTo(PState.ShownMasteryFrac[WIdx], TargetMasteryFrac[WIdx], Dt, 8.f);
		}

		// Gathering and crafting. Spending never counts as a gain.
		const int32 DeltaXP = FMath::Max(0, Prog.XP - PState.LastXP);
		const int32 CurLeaf = CalyxCraft::LeafCount(Prog);
		const int32 DeltaLeaf = FMath::Max(0, CurLeaf - PState.LastLeaf);
		int32 DeltaCraftXP[CraftSkillCount] = {};
		bool bCraftGain = false;
		for (int32 Skill = 0; Skill < CraftSkillCount; ++Skill)
		{
			const int32 NewXP = CraftSkillXP(Prog, Skill);
			DeltaCraftXP[Skill] = FMath::Max(0, NewXP - PState.LastCraftXP[Skill]);
			bCraftGain |= DeltaCraftXP[Skill] > 0;
			if (DeltaCraftXP[Skill] > 0 && CalyxGear::Level(NewXP) > CalyxGear::Level(PState.LastCraftXP[Skill]))
			{
				FProfileGearNotice N;
				N.CraftSkill = Skill;
				N.CraftLevel = CalyxGear::Level(NewXP);
				N.SpawnTime = Now;
				if (PState.Notices.Num() >= 6) PState.Notices.RemoveAt(0);
				PState.Notices.Add(N);
			}
			PState.LastCraftXP[Skill] = NewXP;
		}
		const bool bForgedNow = DeltaCraftXP[3] > 0;
		// The reward strip already says what was gathered or made. A wreck gives XP as well, and its notices still show.
		const bool bStripSaysIt = DeltaXP == 0 && (bCraftGain || DeltaLeaf > 0);

		// Track UCalyxProfileComponent feedback whispers (e.g., salve rejected, bag full)
		const FString& CurNotice = Profile->Notice();
		if (CurNotice != PState.LastNotice)
		{
			PState.LastNotice = CurNotice;
			if (!CurNotice.IsEmpty() && !bSheetOpen && !bStripSaysIt)
			{
				PState.FeedbackText = CurNotice;
				PState.FeedbackTime = Now;
			}
		}

		// Detect salve consumption
		if (CurSalves < PState.LastSalveCount)
		{
			PState.SalveUseTime = Now;
		}

		// Detect character level-up
		if (CurLevel > PState.LastLevel)
		{
			PState.LevelUpValue = CurLevel;
			PState.LevelUpTime = Now;
		}

		// Detect weapon mastery level-ups & newly unlocked skill slots across all 5 weapons
		int32 DeltaWeaponXP[CalyxRoster::WeaponCount] = {};
		bool bAnyWeaponXPDelta = false;
		for (int32 WIdx = 0; WIdx < CalyxRoster::WeaponCount; ++WIdx)
		{
			const ECalyxWeapon Weapon = static_cast<ECalyxWeapon>(WIdx);
			const int32 PrevXP = PState.LastWeaponXP[WIdx];
			const int32 NewXP = CurWeaponXP[WIdx];
			const int32 PrevM = PState.LastWeaponMastery[WIdx];
			const int32 NewM = CurWeaponM[WIdx];

			DeltaWeaponXP[WIdx] = FMath::Max(0, NewXP - PrevXP);
			if (DeltaWeaponXP[WIdx] > 0)
			{
				bAnyWeaponXPDelta = true;
				PState.MasteryGainTime[WIdx] = Now;
			}
			if (NewM > PrevM)
			{
				bool bAnySkillUnlocked = false;
				for (int32 SlotIdx = 0; SlotIdx < CalyxWeapons::SkillSlotCount; ++SlotIdx)
				{
					if (!CalyxGear::SkillUnlocked(PrevXP, SlotIdx) && CalyxGear::SkillUnlocked(NewXP, SlotIdx))
					{
						bAnySkillUnlocked = true;
						PState.SkillUnlockTime[WIdx][SlotIdx] = Now;
						FProfileGearNotice N;
						N.bSkillUnlock = true;
						N.UnlockedAction = CalyxWeapons::Skill(Weapon, SlotIdx);
						N.MasteryLevel = NewM;
						N.MasteryWeapon = Weapon;
						N.SpawnTime = Now;
						if (PState.Notices.Num() >= 6)
						{
							PState.Notices.RemoveAt(0);
						}
						PState.Notices.Add(N);
					}
				}
				if (!bAnySkillUnlocked)
				{
					FProfileGearNotice N;
					N.bSkillUnlock = true;
					N.UnlockedAction = ECalAction::None;
					N.MasteryLevel = NewM;
					N.MasteryWeapon = Weapon;
					N.SpawnTime = Now;
					if (PState.Notices.Num() >= 6)
					{
						PState.Notices.RemoveAt(0);
					}
					PState.Notices.Add(N);
				}
			}
		}

		// Batch XP, 5-weapon mastery XP, shards, salvage, and salve gains into one clean progression toast
		const int32 DeltaShards = FMath::Max(0, Prog.Shards - PState.LastShards);
		const int32 DeltaSalvage = FMath::Max(0, Prog.Salvage - PState.LastSalvage);
		const int32 DeltaSalves = FMath::Max(0, CurSalves - PState.LastSalveCount);

		if (DeltaXP > 0)
		{
			PState.XpGainTime = Now;
		}
		if (DeltaXP > 0 || bAnyWeaponXPDelta || DeltaShards > 0 || DeltaSalvage > 0 || DeltaSalves > 0 || DeltaLeaf > 0 || bCraftGain)
		{
			const bool bFreshBatch = (Now - PState.RewardToastTime) >= 0.f && (Now - PState.RewardToastTime) < 2.2f;
			if (!bFreshBatch)
			{
				PState.RewardXP = 0;
				for (int32 WIdx = 0; WIdx < CalyxRoster::WeaponCount; ++WIdx)
				{
					PState.RewardWeaponXP[WIdx] = 0;
				}
				PState.RewardShards = 0;
				PState.RewardSalvage = 0;
				PState.RewardSalves = 0;
				PState.RewardLeaf = 0;
				for (int32& Gain : PState.RewardCraftXP) Gain = 0;
			}
			PState.RewardXP += DeltaXP;
			for (int32 WIdx = 0; WIdx < CalyxRoster::WeaponCount; ++WIdx)
			{
				PState.RewardWeaponXP[WIdx] += DeltaWeaponXP[WIdx];
			}
			PState.RewardShards += DeltaShards;
			PState.RewardSalvage += DeltaSalvage;
			PState.RewardSalves += DeltaSalves;
			PState.RewardLeaf += DeltaLeaf;
			for (int32 Skill = 0; Skill < CraftSkillCount; ++Skill) PState.RewardCraftXP[Skill] += DeltaCraftXP[Skill];
			PState.RewardToastTime = Now;
		}

		// Detect genuinely new gear / coil items (only when Revision changes; never fires on equip/unequip)
		if (Prog.Revision != PState.LastRevision)
		{
			for (const FCalItemRow& Row : Prog.Items)
			{
				if (!Row.Id.IsValid() || Row.Kind == ECalItem::None || Row.Kind == ECalItem::HealingSalve || Row.Kind == ECalItem::Sunleaf)
				{
					continue;
				}
				if (!PState.KnownItemIds.Contains(Row.Id) && !bSheetOpen)
				{
					const FCalItemInfo& Info = CalyxGear::Info(Row.Kind);
					FProfileGearNotice N;
					N.Kind = Row.Kind;
					N.Rarity = Info.Rarity;
					N.bIsCoil = CalyxGear::IsCoil(Row.Kind);
					N.bForged = bForgedNow;
					N.SpawnTime = Now;
					if (PState.Notices.Num() >= 6)
					{
						PState.Notices.RemoveAt(0);
					}
					PState.Notices.Add(N);
				}
			}

			PState.KnownItemIds.Reset();
			for (const FCalItemRow& Row : Prog.Items)
			{
				if (Row.Id.IsValid())
				{
					PState.KnownItemIds.Add(Row.Id);
				}
			}
			PState.LastRevision = Prog.Revision;
			PState.RecipesReady = CountReadyRecipes(Prog);
		}

		// Prune expired notices
		for (int32 I = PState.Notices.Num() - 1; I >= 0; --I)
		{
			const float Age = Now - PState.Notices[I].SpawnTime;
			if (Age < 0.f || Age > 4.6f)
			{
				PState.Notices.RemoveAt(I);
			}
		}

		PState.LastXP = Prog.XP;
		PState.LastShards = Prog.Shards;
		PState.LastSalvage = Prog.Salvage;
		PState.LastLevel = CurLevel;
		for (int32 WIdx = 0; WIdx < CalyxRoster::WeaponCount; ++WIdx)
		{
			PState.LastWeaponXP[WIdx] = CurWeaponXP[WIdx];
			PState.LastWeaponMastery[WIdx] = CurWeaponM[WIdx];
		}
		PState.LastSalveCount = CurSalves;
		PState.LastLeaf = CurLeaf;
	}

	// ------------------------------------------------------------------ Profile Vitals (Level Crest + Gear-Adapted HP & Stamina + XP Ribbon)

	/**
	 * Bottom-left profile vitals module:
	 * - Deliberate burnished-amber Level Crest integrated cleanly on the left flank.
	 * - Vitality bar adapts to gear-scaled MaxHp & Armor mitigation (never clamps at 100).
	 * - Stamina bar reflects gear RegenScale & dynamic dodge cost notch.
	 * - Slender bottom XP progress hairline with live gain shimmer, kept well clear of lower-left chat.
	 */
	static void DrawProfilePlayerVitals(FTriBatch& B, const FTextDrawer& Text, const FHudState& State,
		const FProfileHudState& PState, const UCalyxProfileComponent* Profile,
		const UCalyxCombatComponent* Combat,
		const FCalGearStats& GearStats,
		float PadX, float BottomAnchorY, float S, float Now,
		int32 Hp, int32 MaxHp, bool bDodging, bool bInvulnerable,
		float Stamina01, bool bExhausted, float StaminaAlpha, bool bGuarding, float ShieldLeft, bool bInDome,
		bool bDowned = false, bool bBeingRevived = false, bool bRescuing = false, float RescueTimeLeft = 0.f,
		const UCalyxSupportComponent* Support = nullptr)
	{
		const FPalette& P = Colors();
		const FCalProgress& Prog = Profile->Progress();
		const int32 SafeMaxHp = FMath::Max(1, MaxHp);
		const int32 Level = CalyxGear::Level(Prog.XP);
		const bool bMaxLevel = (Level >= CalyxGear::MaxLevel);
		const int32 SupportShield = Support ? FMath::Max(0, Support->Shield()) : 0;
		const float SupportShieldRem = Support ? FMath::Max(0.f, Support->ShieldRemaining()) : 0.f;
		const float BeaconRem = Support ? FMath::Max(0.f, Support->BeaconRemaining()) : 0.f;

		int32 XpInto = 0, XpSpan = 1;
		ComputeCurveProgress01(Prog.XP, Level, CalyxGear::MaxLevel, &CalyxGear::LevelXP, XpInto, XpSpan);

		const bool bShowStamina = (StaminaAlpha > 0.03f);
		const bool bProtected = bInvulnerable || bInDome || (ShieldLeft > 0.05f) || (SupportShield > 0);

		// Subtle gear-responsive bar width (grows modestly with high MaxHp or heavy armor while staying compact at 720p)
		const float GearBonusW = FMath::Clamp(
			static_cast<float>(FMath::Max(0, SafeMaxHp - UHuntPlayerComponent::MaxHp)) * 0.28f
			+ static_cast<float>(FMath::Max(0, GearStats.Armor)) * 0.35f,
			0.f, 26.f) * S;
		const float CrestW = 36.f * S;
		const float BarW = 192.f * S + GearBonusW;
		const float BarH = 7.4f * S;
		const float StamH = 3.6f * S;
		const float XpH = 2.6f * S;
		const float PanelW = CrestW + 10.f * S + BarW + 12.f * S;
		const float PanelH = (bShowStamina ? 61.f : 53.f) * S;
		const float X = PadX;
		const float Y = BottomAnchorY - PanelH;

		const float HpFrac = FMath::Clamp(State.PlayerShownHp / static_cast<float>(SafeMaxHp), 0.f, 1.f);
		const float GhostFrac = FMath::Clamp(State.PlayerGhostHp / static_cast<float>(SafeMaxHp), HpFrac, 1.f);
		const bool bLow = (Hp > 0 && Hp * 100 <= SafeMaxHp * 30);
		const bool bDead = (Hp <= 0);
		const float HurtFlash = FMath::Clamp(1.f - (Now - State.PlayerHurtTime) / 0.42f, 0.f, 1.f);
		const float LowPulse = bLow ? (0.5f + 0.5f * FMath::Sin(Now * 5.2f)) : 0.f;
		const float ExhaustPulse = bExhausted ? (0.55f + 0.45f * FMath::Sin(Now * 7.0f)) : 0.f;
		const float XpShimmer = FMath::Clamp(1.f - (Now - PState.XpGainTime) / 1.4f, 0.f, 1.f);
		const float LvlPulse = FMath::Clamp(1.f - (Now - PState.LevelUpTime) / 2.2f, 0.f, 1.f);

		FLinearColor BorderCol = P.Hairline;
		if (HurtFlash > 0.01f)
		{
			BorderCol = FMath::Lerp(BorderCol, P.EmberBright, HurtFlash * 0.85f);
		}
		else if (LvlPulse > 0.04f)
		{
			BorderCol = FMath::Lerp(BorderCol, P.AmberBright, LvlPulse * 0.85f);
		}
		else if (bProtected || bGuarding)
		{
			BorderCol = WithAlpha(P.TealBright, 0.78f);
		}
		else if (State.DodgeAlpha > 0.05f)
		{
			BorderCol = FMath::Lerp(BorderCol, P.TealBright, State.DodgeAlpha * 0.75f);
		}
		else if (bLow)
		{
			BorderCol = FMath::Lerp(P.Ember, P.EmberBright, LowPulse * 0.6f);
		}

		// Main slate-pine chamfered frame
		B.AddChamferPanel(X, Y, PanelW, PanelH, 8.f * S, 3.f * S, 8.f * S, 3.f * S,
			P.ScrimDark, WithAlpha(P.ScrimSoft, 0.86f), BorderCol, FMath::Max(1.f, 1.1f * S));

		// Left integrated Level Crest alcove
		const float CrestX = X + 4.f * S;
		const float CrestY = Y + 4.f * S;
		const float CrestH = PanelH - 8.f * S;
		const FLinearColor CrestBorder = FMath::Lerp(WithAlpha(P.Amber, 0.56f), P.AmberBright, FMath::Max(LvlPulse, XpShimmer * 0.55f));
		B.AddChamferPanel(CrestX, CrestY, CrestW, CrestH, 5.f * S, 2.f * S, 2.f * S, 5.f * S,
			WithAlpha(LvlPulse > 0.1f ? P.AmberTint : P.Well, 0.92f), WithAlpha(P.ScrimDark, 0.90f),
			CrestBorder, FMath::Max(1.f, 1.0f * S));
		B.AddRect(CrestX + 5.f * S, CrestY, CrestW - 10.f * S, FMath::Max(1.4f, 1.6f * S),
			FMath::Lerp(P.Amber, P.AmberBright, FMath::Max(LvlPulse, 0.35f)));

		const float BarX = CrestX + CrestW + 8.f * S;
		const float BarY = Y + 22.5f * S;

		// Top subtle vitality accent notch
		B.AddRect(BarX, Y, 24.f * S, FMath::Max(1.5f, 1.7f * S),
			bLow || bDead ? P.Ember : (bProtected || bGuarding || State.DodgeAlpha > 0.1f ? P.TealBright : P.Teal));

		// HP well, ghost bar, and gradient fill
		B.AddRect(BarX, BarY, BarW, BarH, P.Well);
		if (GhostFrac > HpFrac + 0.002f)
		{
			B.AddRect(BarX + BarW * HpFrac, BarY, BarW * (GhostFrac - HpFrac), BarH, WithAlpha(P.AmberBright, 0.68f));
		}
		if (HpFrac > 0.001f)
		{
			const FLinearColor FillL = bLow ? P.EmberDeep : P.TealDeep;
			const FLinearColor FillR = bLow
				? FMath::Lerp(P.Ember, P.EmberBright, LowPulse)
				: FMath::Lerp(P.Teal, P.TealBright, GearStats.Armor > 0 ? 0.62f : 0.50f);
			B.AddRectGradH(BarX, BarY, BarW * HpFrac, BarH, FillL, FillR);
			B.AddRect(BarX + BarW * HpFrac - FMath::Max(1.4f, 1.6f * S), BarY, FMath::Max(1.4f, 1.6f * S), BarH,
				WithAlpha(P.Ivory, 0.78f));
		}

		// Subtle gear-armor reinforcement hairline along top of HP track when armored
		if (GearStats.Armor > 0 && !bDead)
		{
			const float MitFrac = FMath::Clamp((1.f - GearStats.DamageTaken) * 2.5f, 0.18f, 1.f);
			B.AddRect(BarX, BarY - 1.5f * S, BarW * MitFrac, FMath::Max(1.f, 1.15f * S),
				WithAlpha(P.AmberBright, 0.58f));
		}

		// Timed absorb Shield overlay along upper half of HP track (Mender Revive Beacon shield)
		if (SupportShield > 0 && !bDead)
		{
			const float ShieldFrac = FMath::Clamp(static_cast<float>(SupportShield) / static_cast<float>(SafeMaxHp), 0.08f, 1.f);
			const float ShieldH = FMath::Max(2.2f, BarH * 0.44f);
			B.AddRectGradH(BarX, BarY, BarW * ShieldFrac, ShieldH, WithAlpha(P.Teal, 0.88f), WithAlpha(P.TealBright, 0.96f));
			B.AddRect(BarX + BarW * ShieldFrac - FMath::Max(1.2f, 1.4f * S), BarY, FMath::Max(1.2f, 1.4f * S), ShieldH, WithAlpha(P.Ivory, 0.90f));
		}

		for (int32 Q = 1; Q <= 3; ++Q)
		{
			B.AddRect(BarX + BarW * (Q * 0.25f), BarY, FMath::Max(1.f, 1.0f * S), BarH, WithAlpha(P.Well, 0.55f));
		}
		const FVector2D TrackBox[4] = {
			FVector2D(BarX, BarY), FVector2D(BarX + BarW, BarY),
			FVector2D(BarX + BarW, BarY + BarH), FVector2D(BarX, BarY + BarH)
		};
		B.AddPolyline(TrackBox, 4, true, FMath::Max(1.f, (bProtected ? 1.35f : 1.0f) * S),
			bProtected ? WithAlpha(P.TealBright, 0.85f) : P.Hairline);

		// Gear-adapted Stamina strip (fades softly when idle & full)
		if (bShowStamina)
		{
			const float StamY = BarY + BarH + 5.0f * S;
			const float ClampedStam = FMath::Clamp(Stamina01, 0.f, 1.f);
			const bool bBriskRegen = (GearStats.RegenScale > 1.03f);
			const bool bHeavyRegen = (GearStats.RegenScale < 0.97f);
			B.AddRect(BarX, StamY, BarW, StamH, WithAlpha(P.Well, StaminaAlpha * 0.92f));
			if (ClampedStam > 0.004f)
			{
				const FLinearColor SL = bExhausted ? P.EmberDeep
					: (bHeavyRegen ? SRGB(142, 102, 58) : (bBriskRegen ? SRGB(124, 152, 114) : SRGB(148, 128, 78)));
				const FLinearColor SR = bExhausted ? FMath::Lerp(P.Ember, P.EmberBright, ExhaustPulse)
					: (bHeavyRegen ? P.Amber : (bBriskRegen ? SRGB(216, 238, 198) : SRGB(238, 224, 178)));
				B.AddRectGradH(BarX, StamY, BarW * ClampedStam, StamH, WithAlpha(SL, StaminaAlpha), WithAlpha(SR, StaminaAlpha));
			}
			const float RollNotchFrac = ResolveProfileRollNotchFrac(Combat, GearStats);
			B.AddRect(BarX + BarW * RollNotchFrac, StamY, FMath::Max(1.f, 1.2f * S), StamH, WithAlpha(P.Ivory, StaminaAlpha * 0.55f));
		}

		// Deliberate XP hairline tucked cleanly along bottom of vitals housing
		const float XpBarY = Y + PanelH - 7.5f * S;
		const float XpFill = FMath::Clamp(bMaxLevel ? 1.f : PState.ShownXpFrac, 0.f, 1.f);
		B.AddRect(BarX, XpBarY, BarW, XpH, WithAlpha(P.Well, 0.90f));
		if (XpFill > 0.003f)
		{
			const FLinearColor XpL = bMaxLevel ? P.Amber : FMath::Lerp(P.Copper, P.Amber, XpShimmer * 0.6f);
			const FLinearColor XpR = bMaxLevel ? P.AmberBright : FMath::Lerp(P.Amber, P.AmberBright, 0.45f + 0.55f * XpShimmer);
			B.AddRectGradH(BarX, XpBarY, BarW * XpFill, XpH, WithAlpha(XpL, 0.92f), WithAlpha(XpR, 0.96f));
			if (XpShimmer > 0.05f && !bMaxLevel)
			{
				B.AddRect(BarX + BarW * XpFill - 2.f * S, XpBarY - 0.5f * S, 2.5f * S, XpH + 1.f * S,
					WithAlpha(P.Ivory, XpShimmer * 0.85f));
			}
		}

		B.Flush(Text.Canvas);

		// Level Crest typography
		const float CrestMidX = CrestX + CrestW * 0.5f;
		Text.Draw(TEXT("LV"), CrestMidX, CrestY + 11.5f * S, FMath::Max(7.2f, 7.6f * S),
			WithAlpha(P.Amber, 0.94f), EWeight::Bold, 0.5f, 0.5f, 0.8f * S, 0.72f);
		Text.Draw(FString::FromInt(Level), CrestMidX, CrestY + CrestH * 0.62f, FMath::Max(11.5f, 13.8f * S),
			LvlPulse > 0.08f ? P.AmberBright : P.Ivory, EWeight::Bold, 0.5f, 0.5f, 0.2f * S, 0.82f);

		// Top row: Vitality state + optional compact Armor badge + HP number
		const float TopRowY = Y + 12.f * S;
		FString StatusText;
		FLinearColor StatusCol = P.IvorySoft;
		if (bBeingRevived)
		{
			StatusText = FString::Printf(TEXT("REVIVING %.1fs"), RescueTimeLeft);
			StatusCol = P.TealBright;
		}
		else if (bDowned)
		{
			if (BeaconRem > 0.05f)
			{
				StatusText = FString::Printf(TEXT("BEACON %.1fs"), BeaconRem);
				StatusCol = P.TealBright;
			}
			else
			{
				StatusText = FString::Printf(TEXT("DOWNED %.0fs"), FMath::CeilToFloat(RescueTimeLeft));
				StatusCol = P.EmberBright;
			}
		}
		else if (bDead)
		{
			StatusText = TEXT("FALLEN");
			StatusCol = P.EmberBright;
		}
		else if (bRescuing)
		{
			StatusText = FString::Printf(TEXT("REVIVING %.1fs"), RescueTimeLeft);
			StatusCol = P.TealBright;
		}
		else if (bInvulnerable)
		{
			StatusText = TEXT("SHIELDED");
			StatusCol = P.TealBright;
		}
		else if (bDodging || State.DodgeAlpha > 0.25f)
		{
			StatusText = TEXT("EVADE");
			StatusCol = P.TealBright;
		}
		else if (bGuarding)
		{
			StatusText = TEXT("GUARDING");
			StatusCol = P.TealBright;
		}
		else if (bInDome)
		{
			StatusText = TEXT("AEGIS DOME");
			StatusCol = P.TealBright;
		}
		else if (SupportShield > 0 && SupportShieldRem > 0.05f)
		{
			StatusText = FString::Printf(TEXT("SHIELD %.1fs"), SupportShieldRem);
			StatusCol = P.TealBright;
		}
		else if (ShieldLeft > 0.05f)
		{
			StatusText = FString::Printf(TEXT("SHIELD %.1fs"), ShieldLeft);
			StatusCol = P.TealBright;
		}
		else if (bExhausted)
		{
			StatusText = TEXT("EXHAUSTED");
			StatusCol = FMath::Lerp(P.Ember, P.EmberBright, ExhaustPulse);
		}
		else
		{
			StatusText = TEXT("VITALITY");
		}
		const FVector2D StatusSz = Text.Draw(StatusText, BarX, TopRowY, FMath::Max(8.0f, 9.0f * S),
			StatusCol, EWeight::Bold, 0.f, 0.5f, 0.85f * S, 0.78f);

		// Quiet armor stat cue next to VITALITY when calm & wearing armor
		if (GearStats.Armor > 0 && !bDead && !bDowned && !bBeingRevived && !bRescuing && !bExhausted && ShieldLeft <= 0.05f && SupportShield <= 0)
		{
			const FString ArmTag = FString::Printf(TEXT("\u00B7 %d ARM"), GearStats.Armor);
			Text.Draw(ArmTag, BarX + static_cast<float>(StatusSz.X) + 5.f * S, TopRowY, FMath::Max(7.4f, 8.0f * S),
				WithAlpha(P.Amber, 0.86f), EWeight::Bold, 0.f, 0.5f, 0.35f * S, 0.72f);
		}

		const int32 ClampedHp = FMath::Clamp(Hp, 0, SafeMaxHp);
		const FString HpNum = (SafeMaxHp != UHuntPlayerComponent::MaxHp)
			? FString::Printf(TEXT("%d/%d"), ClampedHp, SafeMaxHp)
			: FString::Printf(TEXT("%d"), ClampedHp);
		const FLinearColor NumCol = bDead ? P.Ember : (bLow ? P.EmberBright : P.Ivory);
		const FVector2D HpSz = Text.Draw(HpNum, BarX + BarW, TopRowY - 0.5f * S, FMath::Max(10.5f, (SafeMaxHp != UHuntPlayerComponent::MaxHp ? 11.2f : 12.6f) * S),
			NumCol, EWeight::Bold, 1.f, 0.5f, 0.35f * S, 0.80f);
		if (SupportShield > 0 && !bDead)
		{
			Text.Draw(FString::Printf(TEXT("+%d"), SupportShield), BarX + BarW - static_cast<float>(HpSz.X) - 5.f * S, TopRowY - 0.5f * S,
				FMath::Max(8.6f, 9.6f * S), P.TealBright, EWeight::Bold, 1.f, 0.5f, 0.25f * S, 0.80f);
		}

		// Quiet XP readout above XP hairline when XP recently ticked or exploring calmly
		const float XpTextAlpha = FMath::Max(XpShimmer, (1.f - State.CombatDockAlpha) * 0.72f);
		if (XpTextAlpha > 0.12f)
		{
			const float XpLabelY = XpBarY - 5.5f * S;
			const FString XpStr = bMaxLevel
				? TEXT("MAX LEVEL")
				: FString::Printf(TEXT("XP %d/%d"), XpInto, XpSpan);
			Text.Draw(XpStr, BarX + BarW, XpLabelY, FMath::Max(7.0f, 7.5f * S),
				WithAlpha(XpShimmer > 0.1f ? P.AmberBright : P.IvoryMuted, XpTextAlpha),
				EWeight::Bold, 1.f, 0.5f, 0.3f * S, 0.72f);
		}

		// Compact player ailment chips tucked directly above the vitals housing (only when afflicted)
		if (Support && Support->HasAnyAilment() && !bDead)
		{
			DrawPlayerAilmentStrip(B, Text, Support, X, Y - 6.f * S, S, Now);
		}
	}

	// ------------------------------------------------------------------ Profile Combat Dock (Mastery-Gated Skills + Salve Slot [5] + Mastery Crest)

	/**
	 * Bottom-right local-profile combat dock:
	 * - 4 weapon skill tiles [1-4] with hand-crafted padlock & mastery gate art for locked skills.
	 * - Dedicated Healing Salve quick-slot [5] with apothecary vial glyph & live stack count.
	 * - Weapon crest ([Q] swap + combo pips) with active weapon Mastery badge & subtle progress hairline.
	 * Returns top Y coordinate of the dock so right-side loot notices stack cleanly above it.
	 */
	static float DrawProfileCombatDock(FTriBatch& B, const FTextDrawer& Text,
		const ACalyxCharacter* Me, const UCalyxCombatComponent* Combat,
		const UCalyxProfileComponent* Profile, const FProfileHudState& PState, const FHudKeyLabels& Keys,
		int32 PlayerHp, int32 PlayerMaxHp,
		float RightAnchorX, float BottomAnchorY, float S, float Now, float ActiveAlpha,
		const UCalyxSupportComponent* Support = nullptr)
	{
		const FPalette& P = Colors();
		const FCalProgress& Prog = Profile->Progress();
		const ECalyxWeapon Weapon = ResolveHeldWeapon(Me, Combat);
		const ECalyxWeapon Stowed = ResolveStowedWeapon(Me, Combat, Profile);
		const bool bSpear = (Weapon == ECalyxWeapon::Spear);
		const bool bBow = (Weapon == ECalyxWeapon::Bow);
		const bool bMaul = (Weapon == ECalyxWeapon::Maul);
		const bool bPulse = (Weapon == ECalyxWeapon::Pulse);
		const bool bMender = (Weapon == ECalyxWeapon::Mender);
		const int32 WIdx = FMath::Clamp(static_cast<int32>(Weapon), 0, CalyxRoster::WeaponCount - 1);

		const int32 WeaponXP = CalyxGear::WeaponXP(Prog, Weapon);
		const int32 WeaponMastery = CalyxGear::Mastery(WeaponXP);
		const bool bMaxMastery = (WeaponMastery >= CalyxGear::MaxLevel);
		const float MasteryGainGlow = FMath::Clamp(1.f - (Now - PState.MasteryGainTime[WIdx]) / 1.4f, 0.f, 1.f);

		const int32 SalveCount = CountProfileSalves(Prog);
		const bool bHurt = (PlayerHp > 0 && PlayerHp < PlayerMaxHp);
		const bool bLowHp = (PlayerHp > 0 && PlayerHp * 100 <= FMath::Max(1, PlayerMaxHp) * 35);
		const float SalvePulse = FMath::Clamp(1.f - (Now - PState.SalveUseTime) / 0.75f, 0.f, 1.f);

		const bool bSwapping = Combat ? Combat->IsSwapping() : (Me->PoseInput.SwapTime >= 0.f && Me->PoseInput.SwapTime < 0.45f);
		const float SwapFrac = Combat ? Combat->SwapProgress01() : (bSwapping ? FMath::Clamp(Me->PoseInput.SwapTime / 0.40f, 0.f, 1.f) : 0.f);
		const float DrawFrac = Combat ? Combat->Draw01() : (bBow ? FMath::Clamp(Me->PoseInput.Draw, 0.f, 1.f) : 0.f);
		const bool bZoomAim = Combat ? Combat->IsZoomAiming() : (bBow && Me->bAiming);
		const bool bGuarding = Combat ? Combat->IsGuarding() : false;
		const bool bSecCharging = Combat ? Combat->IsSecondaryCharging() : false;
		const float SecCharge01 = Combat ? Combat->SecondaryCharge01() : 0.f;
		const bool bOverdrive = Combat ? Combat->IsOverdriveActive() : false;
		const float OverdriveLeft = Combat ? Combat->OverdriveTimeLeft() : 0.f;
		const int32 ChargeVal = Combat ? FMath::Clamp(Combat->Charge(), 0, CalyxWeapons::MaxCharge) : 0;
		const float ChargeFrac = Combat ? Combat->Charge01() : 0.f;
		const int32 EmpowerCost = CalyxWeapons::Get(ECalAction::Slam).EmpoweredChargeCost;
		const bool bEmpowered = bSpear && ChargeVal >= EmpowerCost;
		const ECalAction ActiveAct = Combat ? Combat->Action() : ECalAction::None;
		const bool bChanneling = Combat ? Combat->IsChanneling() : false;
		const float ActProgress01 = Combat ? Combat->ActionProgress01() : 0.f;
		const float ActRemSec = Combat ? FMath::Max(0.f, Combat->ActionDuration() - Combat->ActionAge()) : 0.f;
		const int32 ComboStep = Combat ? Combat->ComboIndex() : 0;
		const float DomeLeft = Combat ? Combat->DomeTimeLeft() : 0.f;
		const float ShieldLeft = Combat ? Combat->ShieldTimeLeft() : 0.f;
		const bool bCircleActive = Support && Support->HasActiveCircle();
		const float CircleLeft = bCircleActive ? Support->CircleRemaining() : 0.f;
		const bool bBeamConnected = Support && Support->IsBeamConnected();

		const float Vis = FMath::Lerp(0.76f, 1.00f, FMath::Max(ActiveAlpha, bLowHp ? 0.85f : 0.f));
		const bool bShowResourceBar =
			(bSpear && ((ActiveAlpha > 0.12f) || (ChargeVal > 0) || bGuarding || (DomeLeft > 0.05f) || (ShieldLeft > 0.05f)))
			|| (bBow && ((ActiveAlpha > 0.12f) || (DrawFrac > 0.02f) || bZoomAim))
			|| (bMaul && (bSecCharging || bOverdrive || (bChanneling && ActiveAct == ECalAction::Whirlwind)))
			|| (bPulse && (bSecCharging || (bChanneling && ActiveAct == ECalAction::Beam)))
			|| (bMender && ((bChanneling && ActiveAct == ECalAction::HealBeam) || bCircleActive));

		const float TileSize = 44.f * S;
		const float TileGap = 4.5f * S;
		const float SkillsW = TileSize * 4.f + TileGap * 3.f;
		const float SalveGap = 6.f * S;
		const float SalveW = 40.f * S;
		const float CrestW = 148.f * S;
		const float DividerGap = 7.f * S;
		const float Pad = 6.f * S;
		const float ResourceH = bShowResourceBar ? (16.f * S) : 0.f;
		const float ResourceGap = bShowResourceBar ? (5.f * S) : 0.f;

		const float PanelW = Pad + SkillsW + SalveGap + SalveW + DividerGap + CrestW + Pad;
		const float PanelH = Pad + ResourceH + ResourceGap + TileSize + Pad;
		const float X = RightAnchorX - PanelW;
		const float Y = BottomAnchorY - PanelH;

		FLinearColor ActiveAccent = P.Amber;
		if (bSpear)
		{
			ActiveAccent = bGuarding ? P.TealBright : (bEmpowered ? P.AmberBright : P.Amber);
		}
		else if (bBow)
		{
			ActiveAccent = DrawFrac >= 0.96f ? P.TealBright : (bZoomAim ? P.AmberBright : P.Amber);
		}
		else if (bMaul)
		{
			ActiveAccent = bOverdrive ? P.TealBright : (bSecCharging && SecCharge01 >= 0.96f ? P.AmberBright : P.Amber);
		}
		else if (bPulse)
		{
			ActiveAccent = (bChanneling && ActiveAct == ECalAction::Beam) ? P.TealBright : (bSecCharging ? P.EmberBright : P.Frost);
		}
		else if (bMender)
		{
			ActiveAccent = (bBeamConnected || bCircleActive || ActiveAct == ECalAction::HealBeam) ? P.TealBright : P.Teal;
		}

		// Unified bottom-right chamfered slate-pine housing
		const bool bAccentBorder = bSwapping || bGuarding || bOverdrive || bSecCharging || bChanneling;
		B.AddChamferPanel(X, Y, PanelW, PanelH, 6.f * S, 8.f * S, 3.f * S, 8.f * S,
			WithAlpha(P.ScrimSoft, Vis * 0.90f), WithAlpha(P.ScrimDark, Vis * 0.94f),
			WithAlpha(bSwapping ? P.AmberBright : (bAccentBorder ? ActiveAccent : P.Hairline), Vis * (bAccentBorder ? 0.78f : 0.85f)),
			FMath::Max(1.f, 1.05f * S));
		B.AddRect(X + PanelW - 34.f * S, Y, 24.f * S, FMath::Max(1.5f, 1.8f * S), WithAlpha(ActiveAccent, Vis));

		const float SkillsX = X + Pad;
		const float RowY = Y + Pad + ResourceH + ResourceGap;

		// Top weapon-specific resource / charge / channel / buff strip
		FString ResLeftLabel;
		FString ResRightLabel;
		FLinearColor ResTextCol = P.IvorySoft;
		if (bShowResourceBar)
		{
			const float ResY = Y + Pad;
			const float ResW = PanelW - Pad * 2.f;
			const float BarH = 4.6f * S;
			const float BarY = ResY + (ResourceH - BarH) * 0.5f;

			if (bSpear)
			{
				const float LabelSlotW = 54.f * S;
				const float NumSlotW = 30.f * S;
				const float BarX = SkillsX + LabelSlotW;
				const float BarW = FMath::Max(48.f * S, ResW - LabelSlotW - NumSlotW);

				B.AddRect(BarX, BarY, BarW, BarH, WithAlpha(P.Well, Vis));
				if (ChargeFrac > 0.004f)
				{
					B.AddRectGradH(BarX, BarY, BarW * ChargeFrac, BarH,
						WithAlpha(bEmpowered ? P.Copper : SRGB(124, 92, 52), Vis),
						WithAlpha(bEmpowered ? P.AmberBright : P.Amber, Vis));
				}
				const float NotchX = BarX + BarW * (static_cast<float>(EmpowerCost) / static_cast<float>(CalyxWeapons::MaxCharge));
				B.AddRect(NotchX, BarY - 1.2f * S, FMath::Max(1.2f, 1.4f * S), BarH + 2.4f * S,
					WithAlpha(bEmpowered ? P.Ivory : P.AmberBright, Vis * 0.90f));
			}
			else if (bBow)
			{
				const float LabelSlotW = 58.f * S;
				const float RightSlotW = 46.f * S;
				const float BarX = SkillsX + LabelSlotW;
				const float BarW = FMath::Max(48.f * S, ResW - LabelSlotW - RightSlotW);
				const float Fill = (DrawFrac > 0.02f) ? DrawFrac : (bZoomAim ? 1.f : 0.f);

				B.AddRect(BarX, BarY, BarW, BarH, WithAlpha(P.Well, Vis));
				if (Fill > 0.004f)
				{
					const bool bFull = DrawFrac >= 0.96f;
					B.AddRectGradH(BarX, BarY, BarW * Fill, BarH,
						WithAlpha(bFull ? P.Teal : P.Copper, Vis),
						WithAlpha(bFull ? P.TealBright : P.AmberBright, Vis));
				}
			}
			else
			{
				float Fill = 0.f;
				FLinearColor FillL = P.Copper;
				FLinearColor FillR = P.AmberBright;

				if (bMaul)
				{
					if (bSecCharging)
					{
						const bool bFull = SecCharge01 >= 0.96f;
						ResLeftLabel = bFull ? TEXT("FULL SMASH") : TEXT("SMASH");
						ResRightLabel = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(SecCharge01 * 100.f));
						ResTextCol = bFull ? P.TealBright : P.AmberBright;
						Fill = SecCharge01;
						FillL = bFull ? P.Teal : P.Copper;
						FillR = bFull ? P.TealBright : P.AmberBright;
					}
					else if (bChanneling && ActiveAct == ECalAction::Whirlwind)
					{
						ResLeftLabel = TEXT("WHIRLWIND");
						ResRightLabel = FString::Printf(TEXT("%.1fs"), ActRemSec);
						ResTextCol = P.AmberBright;
						Fill = FMath::Clamp(1.f - ActProgress01, 0.f, 1.f);
						FillL = P.Copper;
						FillR = P.AmberBright;
					}
					else if (bOverdrive)
					{
						const float MaxOd = FMath::Max(0.1f, CalyxWeapons::Maul().Overdrive.DurationSec);
						ResLeftLabel = TEXT("OVERDRIVE");
						ResRightLabel = FString::Printf(TEXT("%.1fs"), OverdriveLeft);
						ResTextCol = P.TealBright;
						Fill = FMath::Clamp(OverdriveLeft / MaxOd, 0.f, 1.f);
						FillL = P.TealDeep;
						FillR = P.TealBright;
					}
				}
				else if (bPulse)
				{
					if (bSecCharging)
					{
						const bool bFull = SecCharge01 >= 0.96f;
						ResLeftLabel = bFull ? TEXT("FULL LOB") : TEXT("PULSE LOB");
						ResRightLabel = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(SecCharge01 * 100.f));
						ResTextCol = bFull ? P.AmberBright : P.EmberBright;
						Fill = SecCharge01;
						FillL = P.EmberDeep;
						FillR = bFull ? P.AmberBright : P.EmberBright;
					}
					else if (bChanneling && ActiveAct == ECalAction::Beam)
					{
						ResLeftLabel = TEXT("OVERLOAD");
						ResRightLabel = FString::Printf(TEXT("%.1fs"), ActRemSec);
						ResTextCol = P.TealBright;
						Fill = FMath::Clamp(1.f - ActProgress01, 0.f, 1.f);
						FillL = P.TealDeep;
						FillR = P.TealBright;
					}
				}
				else if (bMender)
				{
					if (bChanneling && ActiveAct == ECalAction::HealBeam)
					{
						ResLeftLabel = bBeamConnected ? TEXT("HEALING") : TEXT("HEAL BEAM");
						ResRightLabel = FString::Printf(TEXT("%.1fs"), ActRemSec);
						ResTextCol = P.TealBright;
						Fill = FMath::Clamp(1.f - ActProgress01, 0.f, 1.f);
						FillL = P.TealDeep;
						FillR = P.TealBright;
					}
					else if (bCircleActive)
					{
						const float MaxCir = FMath::Max(0.1f, CalyxWeapons::Mender().Circle.DurationSec);
						ResLeftLabel = TEXT("CIRCLE");
						ResRightLabel = FString::Printf(TEXT("%.1fs"), CircleLeft);
						ResTextCol = P.TealBright;
						Fill = FMath::Clamp(CircleLeft / MaxCir, 0.f, 1.f);
						FillL = P.TealDeep;
						FillR = P.TealBright;
					}
				}

				const float LabelSlotW = 64.f * S;
				const float RightSlotW = 38.f * S;
				const float BarX = SkillsX + LabelSlotW;
				const float BarW = FMath::Max(48.f * S, ResW - LabelSlotW - RightSlotW);
				B.AddRect(BarX, BarY, BarW, BarH, WithAlpha(P.Well, Vis));
				if (Fill > 0.004f)
				{
					B.AddRectGradH(BarX, BarY, BarW * Fill, BarH, WithAlpha(FillL, Vis), WithAlpha(FillR, Vis));
				}
			}
		}

		// 4 Skill Tiles [1-4] with mastery lock art
		struct FProfileSkillTile
		{
			ECalAction Action = ECalAction::None;
			float X = 0.f;
			float CdLeft = 0.f;
			float CdFrac = 0.f;
			bool bUnlocked = true;
			int32 ReqMastery = 1;
			bool bActive = false;
			bool bEmpReady = false;
			float UnlockGlow = 0.f;
		};
		FProfileSkillTile Tiles[CalyxWeapons::SkillSlotCount];

		for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
		{
			FProfileSkillTile& T = Tiles[Slot];
			T.Action = CalyxWeapons::Skill(Weapon, Slot);
			T.X = SkillsX + Slot * (TileSize + TileGap);
			T.bUnlocked = Profile->AllowsSkill(Weapon, Slot);
			T.ReqMastery = T.bUnlocked ? 1 : RequiredMasteryForSlot(Slot);
			T.CdLeft = (T.bUnlocked && Combat) ? Combat->CooldownLeftForSlot(Slot) : 0.f;
			T.CdFrac = (T.bUnlocked && Combat) ? Combat->CooldownFractionForSlot(Slot) : 0.f;
			T.bActive = T.bUnlocked && (
				(ActiveAct != ECalAction::None && ActiveAct == T.Action)
				|| (T.Action == ECalAction::Overdrive && bOverdrive)
				|| (T.Action == ECalAction::Circle && bCircleActive)
				|| (T.Action == ECalAction::Dome && DomeLeft > 0.05f));
			T.bEmpReady = T.bUnlocked && (T.Action == ECalAction::Slam && bEmpowered && T.CdLeft <= 0.05f);
			T.UnlockGlow = FMath::Clamp(1.f - (Now - PState.SkillUnlockTime[WIdx][Slot]) / 2.2f, 0.f, 1.f);

			const bool bOnCd = T.bUnlocked && (T.CdLeft > 0.05f);
			const FLinearColor Accent = SkillAccentColor(T.Action);

			if (!T.bUnlocked)
			{
				// Locked mastery tile: recessed slate well, subtle diagonal ward lines, ghosted skill icon, padlock
				B.AddChamferPanel(T.X, RowY, TileSize, TileSize, 4.f * S, 4.f * S, 4.f * S, 4.f * S,
					WithAlpha(P.Well, 0.78f * Vis), WithAlpha(P.ScrimDark, 0.80f * Vis),
					WithAlpha(P.Hairline, 0.48f * Vis), FMath::Max(1.f, 1.0f * S));

				// Subtle diagonal ward lines inside the recessed tile
				const FLinearColor HatchCol = WithAlpha(P.Hairline, 0.14f * Vis);
				const float HPad = 5.f * S;
				B.AddStroke(FVector2D(T.X + HPad, RowY + TileSize - HPad),
					FVector2D(T.X + TileSize - HPad, RowY + HPad), FMath::Max(1.f, 1.0f * S), HatchCol);
				B.AddStroke(FVector2D(T.X + HPad, RowY + TileSize * 0.56f),
					FVector2D(T.X + TileSize * 0.56f, RowY + HPad), FMath::Max(1.f, 0.9f * S), HatchCol);

				// Faint silhouette of the awaiting skill glyph
				DrawSkillGlyph(B, T.Action, FVector2D(T.X + TileSize * 0.5f, RowY + TileSize * 0.46f),
					TileSize * 0.25f, WithAlpha(P.IvoryMuted, 0.16f * Vis), WithAlpha(Accent, 0.16f * Vis));

				// Crisp padlock emblem
				DrawPadlockGlyph(B, FVector2D(T.X + TileSize * 0.5f, RowY + TileSize * 0.43f),
					TileSize * 0.20f,
					WithAlpha(P.IvorySoft, 0.78f * Vis),
					WithAlpha(P.ScrimDark, 0.94f * Vis),
					WithAlpha(P.Amber, 0.82f * Vis));
				continue;
			}

			const FLinearColor FillL = T.bActive ? P.TealTint
				: (T.UnlockGlow > 0.05f ? FMath::Lerp(P.Well, P.AmberTint, T.UnlockGlow)
					: (T.bEmpReady ? P.AmberTint : WithAlpha(P.Well, bOnCd ? 0.78f : 0.88f)));
			const FLinearColor FillR = WithAlpha(P.ScrimDark, bOnCd ? 0.78f : 0.90f);
			const FLinearColor Border = T.UnlockGlow > 0.05f ? FMath::Lerp(Accent, P.AmberBright, T.UnlockGlow)
				: (T.bActive ? P.TealBright
					: (T.bEmpReady ? P.AmberBright : (bOnCd ? WithAlpha(P.Hairline, 0.55f) : WithAlpha(Accent, 0.52f))));

			B.AddChamferPanel(T.X, RowY, TileSize, TileSize, 4.f * S, 4.f * S, 4.f * S, 4.f * S,
				WithAlpha(FillL, Vis), WithAlpha(FillR, Vis), WithAlpha(Border, Vis),
				FMath::Max(1.f, (T.bActive || T.bEmpReady || T.UnlockGlow > 0.05f ? 1.3f : 1.0f) * S));

			const float IconAlpha = bOnCd ? (0.30f * Vis) : (0.96f * Vis);
			DrawSkillGlyph(B, T.Action, FVector2D(T.X + TileSize * 0.5f, RowY + TileSize * 0.45f),
				TileSize * 0.27f, WithAlpha(P.Ivory, IconAlpha), WithAlpha(Accent, IconAlpha));

			if (T.bEmpReady || T.UnlockGlow > 0.08f)
			{
				const float Pulse = 0.72f + 0.28f * FMath::Sin(Now * 6.5f);
				B.AddDiamond(FVector2D(T.X + TileSize - 6.5f * S, RowY + 6.5f * S), 2.5f * S,
					WithAlpha(P.AmberBright, Pulse * Vis));
			}

			if (bOnCd && T.CdFrac > 0.005f)
			{
				const float CurtainH = (TileSize - 2.f) * FMath::Clamp(T.CdFrac, 0.f, 1.f);
				B.AddRect(T.X + 1.f, RowY + TileSize - 1.f - CurtainH, TileSize - 2.f, CurtainH, SRGB(5, 10, 11, 0.68f * Vis));
			}
		}

		// Consumable Quick-Slot [5]: Healing Salve with count
		const float SalveX = SkillsX + SkillsW + SalveGap;
		const bool bHasSalve = (SalveCount > 0);
		const float LowSalvePulse = (bHasSalve && bLowHp) ? (0.62f + 0.38f * FMath::Sin(Now * 5.8f)) : 1.f;
		const FLinearColor SalveFillL = SalvePulse > 0.05f
			? FMath::Lerp(P.Well, P.TealTint, SalvePulse)
			: (bHasSalve && bHurt ? WithAlpha(P.TealTint, 0.62f) : WithAlpha(P.Well, bHasSalve ? 0.86f : 0.72f));
		const FLinearColor SalveBorder = SalvePulse > 0.05f ? P.TealBright
			: (bHasSalve
				? (bLowHp ? WithAlpha(P.TealBright, 0.90f * LowSalvePulse)
					: (bHurt ? WithAlpha(P.TealBright, 0.72f) : WithAlpha(P.Teal, 0.50f)))
				: WithAlpha(P.Hairline, 0.42f));

		B.AddChamferPanel(SalveX, RowY, SalveW, TileSize, 4.f * S, 4.f * S, 4.f * S, 4.f * S,
			WithAlpha(SalveFillL, Vis), WithAlpha(P.ScrimDark, Vis * (bHasSalve ? 0.90f : 0.78f)),
			WithAlpha(SalveBorder, Vis), FMath::Max(1.f, (bHasSalve && (bLowHp || SalvePulse > 0.05f) ? 1.3f : 1.0f) * S));

		const float VialAlpha = (bHasSalve ? (bHurt ? 0.98f : 0.82f) : 0.32f) * Vis;
		DrawSalveVialGlyph(B, FVector2D(SalveX + SalveW * 0.5f, RowY + TileSize * 0.48f), TileSize * 0.27f,
			WithAlpha(P.Ivory, VialAlpha),
			WithAlpha(bLowHp ? P.TealBright : P.Teal, VialAlpha),
			WithAlpha(P.Amber, VialAlpha),
			bHasSalve);

		// Divider & Weapon + Mastery Crest ([Q] Swap)
		const float DivX = SalveX + SalveW + DividerGap * 0.5f;
		B.AddRect(DivX, RowY + 4.f * S, FMath::Max(1.f, 1.0f * S), TileSize - 8.f * S, WithAlpha(P.Hairline, Vis));

		const float CrestBoxX = SalveX + SalveW + DividerGap;
		const float IconBoxSize = TileSize;
		const float IconBoxX = CrestBoxX + CrestW - IconBoxSize;
		B.AddChamferPanel(IconBoxX, RowY, IconBoxSize, IconBoxSize, 3.f * S, 6.f * S, 3.f * S, 6.f * S,
			WithAlpha(P.Well, Vis), WithAlpha(P.ScrimDark, Vis),
			WithAlpha(MasteryGainGlow > 0.06f ? P.AmberBright : ActiveAccent, (0.50f + 0.35f * MasteryGainGlow) * Vis),
			FMath::Max(1.f, 1.05f * S));
		if (bSwapping)
		{
			B.AddRect(IconBoxX, RowY + IconBoxSize * (1.f - SwapFrac), IconBoxSize, IconBoxSize * SwapFrac, WithAlpha(P.Amber, 0.22f * Vis));
		}

		// Subtle Mastery progress hairline tucked along the bottom inside edge of the weapon icon tile
		const float MBarX = IconBoxX + 4.f * S;
		const float MBarW = IconBoxSize - 8.f * S;
		const float MBarH = 2.4f * S;
		const float MBarY = RowY + IconBoxSize - MBarH - 3.f * S;
		const float MFrac = FMath::Clamp(bMaxMastery ? 1.f : PState.ShownMasteryFrac[WIdx], 0.f, 1.f);
		B.AddRect(MBarX, MBarY, MBarW, MBarH, WithAlpha(P.Well, 0.92f * Vis));
		if (MFrac > 0.005f)
		{
			B.AddRectGradH(MBarX, MBarY, MBarW * MFrac, MBarH,
				WithAlpha(bMaxMastery ? P.Amber : P.TealDeep, Vis),
				WithAlpha(bMaxMastery || MasteryGainGlow > 0.1f ? P.AmberBright : P.TealBright, Vis));
		}

		const FVector2D IconC(IconBoxX + IconBoxSize * 0.5f, RowY + IconBoxSize * 0.46f);
		DrawWeaponGlyph(B, Weapon, IconC, IconBoxSize * 0.33f, WithAlpha(P.Ivory, Vis), WithAlpha(ActiveAccent, Vis));

		const float LabelRightX = IconBoxX - 8.f * S;
		if (bSpear && (ComboStep > 0 || ActiveAct == ECalAction::Thrust1 || ActiveAct == ECalAction::Thrust2 || ActiveAct == ECalAction::Thrust3))
		{
			const int32 LitStep = (ActiveAct == ECalAction::Thrust3) ? 3
				: (ActiveAct == ECalAction::Thrust2) ? 2
				: (ActiveAct == ECalAction::Thrust1) ? 1 : ComboStep;
			for (int32 C = 0; C < 3; ++C)
			{
				const FVector2D PipC(LabelRightX - (2 - C) * 7.5f * S - 2.f * S, RowY + 21.f * S);
				if (C < LitStep)
				{
					B.AddDiamond(PipC, 2.2f * S, WithAlpha(P.AmberBright, Vis));
				}
				else
				{
					B.AddDiamondOutline(PipC, 2.0f * S, FMath::Max(0.9f, 1.0f * S), WithAlpha(P.HairlineHi, Vis * 0.7f));
				}
			}
		}

		B.Flush(Text.Canvas);

		// Resource bar typography
		if (bShowResourceBar)
		{
			const float ResMidY = Y + Pad + ResourceH * 0.5f;
			const float ResRightX = X + PanelW - Pad;
			if (bSpear)
			{
				const TCHAR* ResLabel = (DomeLeft > 0.05f) ? TEXT("DOME")
					: (bGuarding ? TEXT("GUARD") : TEXT("CHARGE"));
				const FLinearColor ResCol = (DomeLeft > 0.05f || bGuarding) ? P.TealBright
					: (bEmpowered ? P.AmberBright : P.IvorySoft);
				Text.Draw(ResLabel, SkillsX, ResMidY, 8.4f * S, WithAlpha(ResCol, Vis), EWeight::Bold, 0.f, 0.5f, 0.85f * S, 0.72f);

				const FString ValText = (DomeLeft > 0.05f)
					? FString::Printf(TEXT("%.1fs"), DomeLeft)
					: FString::Printf(TEXT("%d"), ChargeVal);
				Text.Draw(ValText, ResRightX, ResMidY, 9.2f * S,
					WithAlpha(DomeLeft > 0.05f ? P.TealBright : (bEmpowered ? P.AmberBright : P.IvorySoft), Vis),
					EWeight::Bold, 1.f, 0.5f, 0.25f * S, 0.75f);
			}
			else if (bBow)
			{
				const TCHAR* BowState = (DrawFrac >= 0.96f) ? TEXT("FULL DRAW")
					: (DrawFrac > 0.04f ? TEXT("DRAW") : (bZoomAim ? TEXT("ZOOM 2\u00D7") : TEXT("FOCUS")));
				const FLinearColor BowCol = (DrawFrac >= 0.96f) ? P.TealBright : (bZoomAim ? P.AmberBright : P.IvorySoft);
				Text.Draw(BowState, SkillsX, ResMidY, 8.4f * S, WithAlpha(BowCol, Vis), EWeight::Bold, 0.f, 0.5f, 0.70f * S, 0.72f);

				if (DrawFrac > 0.04f)
				{
					Text.Draw(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(DrawFrac * 100.f)), ResRightX, ResMidY,
						8.8f * S, WithAlpha(BowCol, Vis), EWeight::Bold, 1.f, 0.5f, 0.2f * S, 0.72f);
				}
				else if (bZoomAim)
				{
					Text.Draw(TEXT("WEAK+"), ResRightX, ResMidY, 8.2f * S, WithAlpha(P.AmberBright, Vis), EWeight::Bold, 1.f, 0.5f, 0.5f * S, 0.72f);
				}
			}
			else if (!ResLeftLabel.IsEmpty())
			{
				Text.Draw(ResLeftLabel, SkillsX, ResMidY, 8.4f * S, WithAlpha(ResTextCol, Vis), EWeight::Bold, 0.f, 0.5f, 0.70f * S, 0.72f);
				if (!ResRightLabel.IsEmpty())
				{
					Text.Draw(ResRightLabel, ResRightX, ResMidY, 8.8f * S, WithAlpha(ResTextCol, Vis), EWeight::Bold, 1.f, 0.5f, 0.2f * S, 0.72f);
				}
			}
		}

		// Skill tile numbers, cooldown timers, names, and locked mastery tags
		for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
		{
			const FProfileSkillTile& T = Tiles[Slot];
			const FStringView SlotKey = Keys.Skill(Slot);
			const float KeyPt = (SlotKey.Len() > 2 ? 6.6f : 8.0f) * S;
			if (!T.bUnlocked)
			{
				Text.Draw(SlotKey, T.X + 4.5f * S, RowY + 4.f * S, FMath::Max(6.4f, (SlotKey.Len() > 2 ? 6.6f : 7.8f) * S),
					WithAlpha(P.IvoryMuted, 0.52f * Vis), EWeight::Bold, 0.f, 0.f, 0.f, 0.70f);
				Text.Draw(FString::Printf(TEXT("M%d"), T.ReqMastery), T.X + TileSize * 0.5f, RowY + TileSize - 6.5f * S,
					FMath::Max(7.2f, 7.8f * S), WithAlpha(P.Amber, 0.88f * Vis), EWeight::Bold, 0.5f, 0.5f, 0.3f * S, 0.80f);
				continue;
			}

			const bool bOnCd = (T.CdLeft > 0.05f);
			Text.Draw(SlotKey, T.X + 4.5f * S, RowY + 4.f * S, FMath::Max(6.6f, KeyPt),
				WithAlpha(bOnCd ? P.IvoryMuted : P.Ivory, Vis), EWeight::Bold, 0.f, 0.f, 0.f, 0.80f);

			if (bOnCd)
			{
				const FString CdStr = (T.CdLeft >= 9.95f)
					? FString::Printf(TEXT("%d"), FMath::CeilToInt(T.CdLeft))
					: FString::Printf(TEXT("%.1f"), T.CdLeft);
				Text.Draw(CdStr, T.X + TileSize * 0.5f, RowY + TileSize * 0.52f, 11.4f * S,
					WithAlpha(P.Ivory, Vis), EWeight::Bold, 0.5f, 0.5f, 0.2f * S, 0.90f);
			}
			else if (ActiveAlpha > 0.20f)
			{
				Text.Draw(SkillShortName(T.Action), T.X + TileSize * 0.5f, RowY + TileSize - 6.5f * S, FMath::Max(7.2f, 7.8f * S),
					WithAlpha(T.bEmpReady ? P.AmberBright : P.IvorySoft, Vis * ActiveAlpha), EWeight::Regular, 0.5f, 0.5f, 0.15f * S, 0.78f);
			}
		}

		// Salve Slot keybind & live stack count
		const FStringView SalveKey = Keys.Get(ECalBind::Salve);
		Text.Draw(SalveKey, SalveX + 4.5f * S, RowY + 4.f * S, FMath::Max(6.6f, (SalveKey.Len() > 2 ? 6.6f : 8.0f) * S),
			WithAlpha(bHasSalve ? P.Ivory : P.IvoryMuted, Vis), EWeight::Bold, 0.f, 0.f, 0.f, 0.80f);
		Text.Draw(FString::Printf(TEXT("%d"), SalveCount), SalveX + SalveW - 4.5f * S, RowY + TileSize - 6.5f * S,
			FMath::Max(8.4f, 9.6f * S),
			WithAlpha(bHasSalve ? (bLowHp ? P.TealBright : P.Ivory) : P.IvoryMuted, Vis),
			EWeight::Bold, 1.f, 0.5f, 0.15f * S, 0.88f);

		// Weapon name + Mastery tag + Swap hint (dynamic via Worn())
		const FString MasteryTag = FString::Printf(TEXT("M%d"), WeaponMastery);
		const FVector2D WeaponSz = Text.Draw(WeaponShortUpperName(Weapon), LabelRightX, RowY + 11.5f * S,
			11.4f * S, WithAlpha(P.Ivory, Vis), EWeight::Bold, 1.f, 0.5f, 0.95f * S, 0.82f);
		Text.Draw(MasteryTag, LabelRightX - static_cast<float>(WeaponSz.X) - 5.f * S, RowY + 11.5f * S,
			FMath::Max(7.4f, 8.0f * S),
			WithAlpha(MasteryGainGlow > 0.08f || bMaxMastery ? P.AmberBright : P.TealBright, Vis),
			EWeight::Bold, 1.f, 0.5f, 0.30f * S, 0.78f);

		const TCHAR* AltName = WeaponShortUpperName(Stowed);
		const float AltPt = 8.8f * S;
		const FVector2D AltSz = Text.Measure(AltName, AltPt, EWeight::Regular, 0.45f * S);
		const float AltY = RowY + 32.5f * S;
		Text.Draw(AltName, LabelRightX, AltY, AltPt, WithAlpha(P.IvorySoft, Vis), EWeight::Regular, 1.f, 0.5f, 0.45f * S, 0.78f);
		const FStringView SwapKey = Keys.Get(ECalBind::Swap);
		const float SwapKeyW = MeasureKeycapWidth(Text, SwapKey, S * 0.86f);
		const float SwapKeyX = FMath::Max(DivX + 4.f * S, LabelRightX - static_cast<float>(AltSz.X) - SwapKeyW - 6.f * S);
		DrawKeycap(B, Text, SwapKey, SwapKeyX, AltY, S * 0.86f,
			P.HairlineHi, P.Ivory, Vis * 0.94f);
		return Y;
	}

	// ------------------------------------------------------------------ Personal Subtle Rarity Beams for Eligible Wrecks

	/**
	 * Projects a subtle personal vertical rarity beam & grounded loot sigil above an eligible wreck.
	 * Strictly occluded by walls/terrain (zero markers through walls) and hides floating tag when
	 * the lower-third [F] Salvage prompt is already visible (zero duplicate text).
	 */
	static void DrawProfileWreckSalvageBeam(FTriBatch& B, const FTextDrawer& Text, const ACalyxHUD* Hud,
		UWorld* World, const APlayerController* PC, const ACalyxCharacter* Me,
		const AActor* Wreck, const FVector& BaseWorld, ECalRarity Rarity,
		const FVector& CamLoc, const FVector& CamFwd, const FVector& PlayerLoc,
		float ViewW, float ViewH, float S, float Now,
		bool bInClaimRange, float MaxBeamDistCm = 3600.f, FStringView InteractKey = TEXT("F"))
	{
		if (!Wreck || !World)
		{
			return;
		}
		const float PlayerDist = static_cast<float>(FVector::Dist(PlayerLoc, BaseWorld));
		if (PlayerDist > MaxBeamDistCm)
		{
			return;
		}
		const float DistFade = 1.f - FMath::SmoothStep(MaxBeamDistCm - 900.f, MaxBeamDistCm, PlayerDist);
		if (DistFade <= 0.03f)
		{
			return;
		}

		// Strict line-of-sight occlusion against terrain, ruins, rocks, and walls
		const FVector CheckLow = BaseWorld + FVector(0.f, 0.f, 24.f);
		const FVector CheckMid = BaseWorld + FVector(0.f, 0.f, 82.f);
		if (IsTargetOccluded(World, PC, Me, Wreck, CamLoc, CheckMid, CheckLow))
		{
			return;
		}

		const float BeamHeightCm = (Rarity == ECalRarity::Epic) ? 285.f
			: ((Rarity == ECalRarity::Rare) ? 235.f : 185.f);
		FVector SegA = BaseWorld + FVector(0.f, 0.f, 18.f);
		FVector SegB = SegA + FVector(0.f, 0.f, BeamHeightCm);
		if (!ClipWorldSegmentToNearPlane(CamLoc, CamFwd, SegA, SegB, 34.f))
		{
			return;
		}

		const FVector PA = Hud->Project(SegA, true);
		const FVector PB = Hud->Project(SegB, true);
		if (PA.Z <= 0.f || PB.Z <= 0.f
			|| !FMath::IsFinite(PA.X) || !FMath::IsFinite(PA.Y)
			|| !FMath::IsFinite(PB.X) || !FMath::IsFinite(PB.Y))
		{
			return;
		}

		const float Margin = 44.f * S;
		if ((PA.X < -Margin && PB.X < -Margin) || (PA.X > ViewW + Margin && PB.X > ViewW + Margin)
			|| (PA.Y < -Margin && PB.Y < -Margin) || (PA.Y > ViewH + Margin && PB.Y > ViewH + Margin))
		{
			return;
		}

		const FVector2D BaseScr(PA.X, PA.Y);
		const FVector2D TopScr(PB.X, PB.Y);
		const FVector2D BeamVec = TopScr - BaseScr;
		const float BeamPx = static_cast<float>(BeamVec.Size());
		if (BeamPx < 6.f * S)
		{
			return;
		}

		const FVector2D Axis = BeamVec / BeamPx;
		const FVector2D Perp(-Axis.Y, Axis.X);

		const FPalette& P = Colors();
		const FLinearColor PrimaryCol = RarityPrimaryColor(Rarity);
		const FLinearColor RimCol = RarityRimColor(Rarity);
		const float Pulse = 0.80f + 0.20f * FMath::Sin(Now * 2.8f + static_cast<float>(BaseWorld.X * 0.01f));
		const float DistScale = FMath::Clamp(950.f / FMath::Max(PlayerDist, 320.f), 0.58f, 1.18f);
		const float Alpha = DistFade * Pulse;

		// Soft outer translucent light plume tapering cleanly to zero at the top
		const float OuterBaseHW = (Rarity == ECalRarity::Epic ? 11.5f : (Rarity == ECalRarity::Rare ? 9.5f : 8.0f)) * S * DistScale;
		const float OuterTopHW = OuterBaseHW * 0.24f;
		const FLinearColor OuterBaseCol = WithAlpha(PrimaryCol, 0.20f * Alpha);
		const FLinearColor OuterTopCol = WithAlpha(PrimaryCol, 0.0f);
		B.AddQuad(
			BaseScr - Perp * OuterBaseHW, BaseScr + Perp * OuterBaseHW,
			TopScr + Perp * OuterTopHW,   TopScr - Perp * OuterTopHW,
			OuterBaseCol, OuterBaseCol, OuterTopCol, OuterTopCol);

		// Crisp inner filament core
		const float CoreBaseHW = (Rarity == ECalRarity::Epic ? 2.8f : 2.2f) * S * DistScale;
		const float CoreTopHW = 0.65f * S * DistScale;
		const FLinearColor CoreBaseCol = WithAlpha(FMath::Lerp(PrimaryCol, P.Ivory, 0.45f), 0.66f * Alpha);
		const FLinearColor CoreTopCol = WithAlpha(RimCol, 0.0f);
		B.AddQuad(
			BaseScr - Perp * CoreBaseHW, BaseScr + Perp * CoreBaseHW,
			TopScr + Perp * CoreTopHW,   TopScr - Perp * CoreTopHW,
			CoreBaseCol, CoreBaseCol, CoreTopCol, CoreTopCol);

		// Subtle rising glimmer motes along the beam
		for (int32 M = 0; M < 2; ++M)
		{
			const float T = FMath::Frac(Now * 0.36f + M * 0.5f + static_cast<float>(BaseWorld.Y * 0.0017f));
			const float MoteAlpha = FMath::Sin(T * PI) * 0.62f * Alpha;
			const float Sway = FMath::Sin(Now * 2.2f + M * 3.1f + T * 5.f) * 2.6f * S * DistScale;
			const FVector2D MotePos = BaseScr + BeamVec * (0.12f + T * 0.72f) + Perp * Sway;
			B.AddDiamond(MotePos, (1.8f + 0.5f * (1.f - T)) * S * DistScale, WithAlpha(RimCol, MoteAlpha));
		}

		// Grounded loot diamond at beam origin
		const float SigilR = (Rarity == ECalRarity::Epic ? 6.2f : 5.4f) * S * DistScale;
		B.AddBackedDiamondOutline(BaseScr, SigilR, FMath::Max(1.1f, 1.25f * S),
			WithAlpha(PrimaryCol, 0.90f * Alpha), WithAlpha(P.Shadow, 0.76f * DistFade));
		B.AddDiamond(BaseScr, 2.0f * S * DistScale, WithAlpha(P.Ivory, 0.94f * Alpha));

		// Compact floating [F] SALVAGE tag ONLY when outside claim range (avoids duplicating lower-third prompt)
		if (!bInClaimRange && BaseScr.X >= 56.f * S && BaseScr.X <= ViewW - 56.f * S
			&& BaseScr.Y >= 56.f * S && BaseScr.Y <= ViewH - 84.f * S)
		{
			const FString Tag = FString::Printf(TEXT("[%.*s] SALVAGE"), InteractKey.Len(), InteractKey.GetData());
			const float TagPt = FMath::Max(8.2f, 8.8f * S);
			const FVector2D TagSz = Text.Measure(Tag, TagPt, EWeight::Bold, 0.75f * S);
			const float PillW = static_cast<float>(TagSz.X) + 14.f * S;
			const float PillH = 18.f * S;
			const float TagY = static_cast<float>(BaseScr.Y) - 18.f * S;

			B.AddChamferPanel(static_cast<float>(BaseScr.X) - PillW * 0.5f, TagY - PillH * 0.5f, PillW, PillH,
				4.f * S, 4.f * S, 4.f * S, 4.f * S,
				WithAlpha(P.ScrimDark, 0.88f * DistFade), WithAlpha(P.ScrimSoft, 0.84f * DistFade),
				WithAlpha(PrimaryCol, 0.68f * Alpha), FMath::Max(1.f, 1.0f * S));
			B.Flush(Text.Canvas);
			Text.Draw(Tag, static_cast<float>(BaseScr.X), TagY, TagPt,
				WithAlpha(PrimaryCol, 0.96f * DistFade), EWeight::Bold, 0.5f, 0.5f, 0.75f * S, 0.84f);
		}
	}

	/** Maps each wreck type to the rarity of its signature drop from CalyxGear::Info. */
	static ECalRarity WreckDropRarity(const AScrapHound* /*Hound*/)
	{
		return CalyxGear::Info(ECalItem::HoundMantle).Rarity;
	}

	static ECalRarity WreckDropRarity(const AReachMachine* Machine)
	{
		if (!Machine)
		{
			return ECalRarity::Common;
		}
		if (Machine->Kind() == ECalMachine::Fanear)
		{
			return CalyxGear::Info(ECalItem::ForgeVisor).Rarity;
		}
		return CalyxGear::Info(ECalItem::FoundryCuirass).Rarity;
	}

	static ECalRarity WreckDropRarity(const ABellowBull* /*Bull*/)
	{
		return CalyxGear::Info(ECalItem::BullGauntlets).Rarity;
	}

	// ------------------------------------------------------------------ Progression Toasts, New Salvaged Gear Notices & Level Up Banner

	/**
	 * Restrained top-center Level Up celebration banner triggered when character level increases.
	 * Sits high in the upper sky (or cleanly below the Foundry Boss Bar), never obscuring combat tells.
	 */
	static void DrawProfileLevelUpBanner(FTriBatch& B, const FTextDrawer& Text,
		const FProfileHudState& PState,
		float ViewW, float PadY, float S, float Now, bool bHasBossBar)
	{
		if (PState.LevelUpValue <= 1 || PState.LevelUpTime < 0.f)
		{
			return;
		}
		const float Age = Now - PState.LevelUpTime;
		constexpr float Life = 3.6f;
		if (Age < 0.f || Age > Life)
		{
			return;
		}

		const float InAlpha = FMath::Clamp(Age / 0.24f, 0.f, 1.f);
		const float OutAlpha = 1.f - FMath::SmoothStep(2.75f, Life, Age);
		const float Alpha = InAlpha * OutAlpha;
		if (Alpha <= 0.02f)
		{
			return;
		}

		const FPalette& P = Colors();
		const float CenterX = ViewW * 0.5f;
		const float TopY = bHasBossBar ? (PadY + 124.f * S) : (PadY + 26.f * S);
		const float SettleY = (1.f - FMath::Pow(1.f - InAlpha, 3.f));
		const float CardH = 44.f * S;
		const float CardW = 246.f * S;
		const float X = CenterX - CardW * 0.5f;
		const float Y = TopY + (1.f - SettleY) * (-8.f * S);
		const float MidY = Y + CardH * 0.5f;

		const float Shimmer = FMath::Clamp(1.f - Age / 0.85f, 0.f, 1.f);

		// Tapered slate-pine crest panel with gilded rules
		B.AddChamferPanel(X, Y, CardW, CardH, 8.f * S, 8.f * S, 8.f * S, 8.f * S,
			WithAlpha(P.ScrimDark, Alpha * 0.92f), WithAlpha(P.ScrimSoft, Alpha * 0.88f),
			WithAlpha(FMath::Lerp(P.Amber, P.AmberBright, Shimmer), Alpha * 0.88f), FMath::Max(1.1f, 1.2f * S));

		// Top & bottom thin gilded accent rules
		const float RuleW = CardW * (0.42f + 0.18f * SettleY);
		B.AddRect(CenterX - RuleW * 0.5f, Y, RuleW, FMath::Max(1.5f, 1.8f * S), WithAlpha(P.AmberBright, Alpha));
		B.AddRect(CenterX - RuleW * 0.36f, Y + CardH - 1.5f * S, RuleW * 0.72f, FMath::Max(1.f, 1.2f * S), WithAlpha(P.Amber, Alpha * 0.75f));

		// Flanking diamonds + subtle expanding diamond halo during opening beat
		const float WingX = CardW * 0.5f + 9.f * S;
		B.AddDiamond(FVector2D(CenterX - WingX, MidY), 2.8f * S, WithAlpha(P.AmberBright, Alpha));
		B.AddDiamond(FVector2D(CenterX + WingX, MidY), 2.8f * S, WithAlpha(P.AmberBright, Alpha));
		if (Shimmer > 0.04f)
		{
			B.AddDiamondOutline(FVector2D(CenterX, Y - 2.f * S), (5.f + (1.f - Shimmer) * 14.f) * S,
				FMath::Max(1.1f, 1.3f * S), WithAlpha(P.AmberBright, Shimmer * Alpha * 0.75f));
		}
		B.AddDiamond(FVector2D(CenterX, Y - 2.f * S), 3.4f * S, WithAlpha(P.AmberBright, Alpha));
		B.Flush(Text.Canvas);

		const FString Title = FString::Printf(TEXT("LEVEL %d"), PState.LevelUpValue);
		Text.Draw(Title, CenterX, Y + 16.5f * S, FMath::Max(11.5f, 13.6f * S),
			WithAlpha(P.AmberBright, Alpha), EWeight::Bold, 0.5f, 0.5f, 1.8f * S, 0.88f);
		Text.Draw(TEXT("SEEKER RANK INCREASED"), CenterX, Y + 32.5f * S, FMath::Max(7.4f, 8.2f * S),
			WithAlpha(P.IvorySoft, Alpha * 0.94f), EWeight::Bold, 0.5f, 0.5f, 1.0f * S, 0.78f);
	}

	/**
	 * Restrained batched progression & reward toast above the bottom controls strip:
	 * combines XP, Weapon Mastery XP, Metal Shards, Salvage, and Healing Salve gains into one clean strip.
	 */
	static void DrawProfileRewardToast(FTriBatch& B, const FTextDrawer& Text,
		const FProfileHudState& PState,
		float ViewW, float BottomAnchorY, float S, float Now, bool bWhisperAbove)
	{
		if (PState.RewardToastTime < 0.f)
		{
			return;
		}
		const float Age = Now - PState.RewardToastTime;
		constexpr float Life = 3.4f;
		if (Age < 0.f || Age > Life)
		{
			return;
		}

		struct FSeg { FString Label; FLinearColor Col; };
		TArray<FSeg, TInlineAllocator<6>> Segs;
		const FPalette& P = Colors();

		if (PState.RewardXP > 0)
		{
			Segs.Add({ FString::Printf(TEXT("+%d XP"), PState.RewardXP), P.AmberBright });
		}
		for (int32 WIdx = 0; WIdx < CalyxRoster::WeaponCount; ++WIdx)
		{
			if (PState.RewardWeaponXP[WIdx] > 0)
			{
				const ECalyxWeapon Weapon = static_cast<ECalyxWeapon>(WIdx);
				Segs.Add({ FString::Printf(TEXT("+%d %s"), PState.RewardWeaponXP[WIdx], WeaponShortTitleName(Weapon)), P.TealBright });
			}
		}
		if (PState.RewardShards > 0)
		{
			Segs.Add({ FString::Printf(TEXT("+%d Shards"), PState.RewardShards), P.Amber });
		}
		if (PState.RewardSalvage > 0)
		{
			Segs.Add({ FString::Printf(TEXT("+%d Salvage"), PState.RewardSalvage), P.IvorySoft });
		}
		if (PState.RewardSalves > 0)
		{
			Segs.Add({ FString::Printf(TEXT("+%d Salve"), PState.RewardSalves), P.TealBright });
		}
		if (PState.RewardLeaf > 0)
		{
			Segs.Add({ FString::Printf(TEXT("+%d Sunleaf"), PState.RewardLeaf), P.AmberBright });
		}
		for (int32 Skill = 0; Skill < CraftSkillCount; ++Skill)
		{
			if (PState.RewardCraftXP[Skill] > 0)
			{
				Segs.Add({ FString::Printf(TEXT("+%d %s"), PState.RewardCraftXP[Skill], CraftSkillName(Skill)), P.TealBright });
			}
		}
		if (Segs.Num() == 0)
		{
			return;
		}

		const float Alpha = (Age < 0.16f)
			? FMath::Clamp(Age / 0.16f, 0.f, 1.f)
			: (1.f - FMath::SmoothStep(2.50f, Life, Age));
		if (Alpha <= 0.02f)
		{
			return;
		}

		const float Pt = FMath::Max(8.4f, 9.4f * S);
		const float DotGap = 14.f * S;
		float ContentW = 0.f;
		TArray<float, TInlineAllocator<6>> SegWidths;
		for (int32 I = 0; I < Segs.Num(); ++I)
		{
			const float SW = static_cast<float>(Text.Measure(Segs[I].Label, Pt, EWeight::Bold, 0.25f * S).X);
			SegWidths.Add(SW);
			ContentW += SW;
			if (I + 1 < Segs.Num())
			{
				ContentW += DotGap;
			}
		}

		const float PillW = FMath::Min(ViewW * 0.62f, ContentW + 32.f * S);
		const float PillH = 24.f * S;
		const float X = (ViewW - PillW) * 0.5f;
		const float StackOffset = bWhisperAbove ? 58.f * S : 30.f * S;
		const float Rise = (1.f - FMath::Clamp(Age / 0.18f, 0.f, 1.f)) * 4.f * S;
		const float Y = BottomAnchorY - StackOffset - PillH + Rise;
		const float MidY = Y + PillH * 0.5f;

		B.AddChamferPanel(X, Y, PillW, PillH, 5.f * S, 5.f * S, 5.f * S, 5.f * S,
			WithAlpha(P.ScrimDark, Alpha * 0.90f), WithAlpha(P.ScrimSoft, Alpha * 0.86f),
			WithAlpha(P.Amber, Alpha * 0.72f), FMath::Max(1.f, 1.05f * S));
		B.AddDiamond(FVector2D(X + 10.5f * S, MidY), 2.6f * S, WithAlpha(P.AmberBright, Alpha));

		float CurX = X + 19.f * S;
		for (int32 I = 0; I + 1 < Segs.Num(); ++I)
		{
			CurX += SegWidths[I];
			B.AddDiamond(FVector2D(CurX + DotGap * 0.5f, MidY), 1.4f * S, WithAlpha(P.HairlineHi, Alpha * 0.75f));
			CurX += DotGap;
		}
		B.Flush(Text.Canvas);

		CurX = X + 19.f * S;
		for (int32 I = 0; I < Segs.Num(); ++I)
		{
			Text.Draw(Segs[I].Label, CurX, MidY, Pt, WithAlpha(Segs[I].Col, Alpha),
				EWeight::Bold, 0.f, 0.5f, 0.25f * S, 0.80f);
			CurX += SegWidths[I] + DotGap;
		}
	}

	/**
	 * Restrained right-aligned cards perched cleanly above the Combat Dock for:
	 * - Newly salvaged gear pieces & Mod Coils (with rarity accent, stats & [I] bag cue)
	 * - Weapon Mastery rank-ups & newly unlocked abilities
	 * Caps visible cards to 2 at once so the viewport stays serene at 720p and 1080p.
	 */
	static void DrawProfileGearNotices(FTriBatch& B, const FTextDrawer& Text,
		const FProfileHudState& PState, const FHudKeyLabels& Keys,
		float RightAnchorX, float CombatDockTopY, float S, float Now, float MinTopY = 0.f)
	{
		if (PState.Notices.Num() == 0)
		{
			return;
		}

		const FPalette& P = Colors();
		const float CardW = 236.f * S;
		const float CardH = 48.f * S;
		const float CardGap = 6.f * S;
		const float BaseX = RightAnchorX - CardW;
		float CurBottomY = CombatDockTopY - 10.f * S;

		int32 Drawn = 0;
		for (int32 I = PState.Notices.Num() - 1; I >= 0 && Drawn < 2; --I)
		{
			if (CurBottomY - CardH < MinTopY)
			{
				break;
			}
			const FProfileGearNotice& N = PState.Notices[I];
			const float Age = Now - N.SpawnTime;
			constexpr float Life = 4.6f;
			if (Age < 0.f || Age > Life)
			{
				continue;
			}
			const float InT = FMath::Clamp(Age / 0.20f, 0.f, 1.f);
			const float OutT = 1.f - FMath::SmoothStep(3.65f, Life, Age);
			const float Alpha = InT * OutT;
			if (Alpha <= 0.02f)
			{
				continue;
			}

			const float SlideX = FMath::Pow(1.f - InT, 2.5f) * 14.f * S;
			const float X = BaseX + SlideX;
			const float Y = CurBottomY - CardH;
			CurBottomY = Y - CardGap;
			++Drawn;

			FString Header;
			FString Title;
			FString Sub;
			FLinearColor Accent = P.AmberBright;
			FLinearColor Secondary = P.IvorySoft;

			if (N.CraftSkill != INDEX_NONE)
			{
				const FStringView ShopKey = Keys.Get(ECalBind::Workshop);
				Accent = P.TealBright;
				Secondary = P.AmberBright;
				Header = TEXT("SKILL IMPROVED");
				Title = FString::Printf(TEXT("%s level %d"), CraftSkillName(N.CraftSkill), N.CraftLevel);
				Sub = FString::Printf(TEXT("[%.*s] Workshop"), ShopKey.Len(), ShopKey.GetData());
			}
			else if (N.bSkillUnlock)
			{
				Accent = (N.UnlockedAction != ECalAction::None) ? SkillAccentColor(N.UnlockedAction) : P.TealBright;
				Secondary = P.AmberBright;
				Header = FString::Printf(TEXT("%s MASTERY %d"), WeaponShortUpperName(N.MasteryWeapon), N.MasteryLevel);
				if (N.UnlockedAction != ECalAction::None)
				{
					const FCalMove& Move = CalyxWeapons::Get(N.UnlockedAction);
					const FStringView SlotKey = Keys.Skill(Move.SkillSlot);
					Title = FString::Printf(TEXT("Unlocked %s"), Move.Name);
					Sub = FString::Printf(TEXT("[%.*s] %s"), SlotKey.Len(), SlotKey.GetData(), SkillShortMeaning(N.UnlockedAction));
				}
				else
				{
					Title = TEXT("Mastery rank increased");
					Sub = TEXT("Weapon proficiency sharpened");
				}
			}
			else
			{
				const FCalItemInfo& Info = CalyxGear::Info(N.Kind);
				const FStringView BagKey = Keys.Get(ECalBind::Inventory);
				Accent = RarityPrimaryColor(N.Rarity);
				Secondary = RarityRimColor(N.Rarity);
				Header = N.bForged ? (N.bIsCoil ? TEXT("FORGED MOD COIL") : TEXT("FORGED GEAR"))
					: (N.bIsCoil ? TEXT("SALVAGED MOD COIL") : TEXT("NEW SALVAGED GEAR"));
				Title = Info.Name;

				const TCHAR* WeightStr = GearWeightLabel(Info.Weight);
				if (N.bIsCoil)
				{
					Sub = FString::Printf(TEXT("%s Coil \u00B7 [%.*s] Socket"), RarityLabel(N.Rarity), BagKey.Len(), BagKey.GetData());
				}
				else if (WeightStr[0] != TEXT('\0'))
				{
					Sub = FString::Printf(TEXT("%s %s %s \u00B7 [%.*s] Bag"), RarityLabel(N.Rarity), WeightStr, GearSlotLabel(Info.Slot), BagKey.Len(), BagKey.GetData());
				}
				else
				{
					Sub = FString::Printf(TEXT("%s %s \u00B7 [%.*s] Bag"), RarityLabel(N.Rarity), GearSlotLabel(Info.Slot), BagKey.Len(), BagKey.GetData());
				}
			}

			B.AddChamferPanel(X, Y, CardW, CardH, 5.f * S, 8.f * S, 3.f * S, 8.f * S,
				WithAlpha(P.ScrimDark, Alpha * 0.92f), WithAlpha(P.ScrimSoft, Alpha * 0.88f),
				WithAlpha(Accent, Alpha * 0.78f), FMath::Max(1.f, 1.1f * S));
			B.AddRect(X + CardW - 2.4f * S, Y + 5.f * S, 2.4f * S, CardH - 10.f * S, WithAlpha(Accent, Alpha));

			// Left icon medallion
			const float IconSize = 32.f * S;
			const float IconX = X + 8.f * S;
			const float IconY = Y + (CardH - IconSize) * 0.5f;
			B.AddChamferPanel(IconX, IconY, IconSize, IconSize, 3.f * S, 3.f * S, 3.f * S, 3.f * S,
				WithAlpha(P.Well, Alpha * 0.92f), WithAlpha(P.ScrimDark, Alpha * 0.90f),
				WithAlpha(Accent, Alpha * 0.65f), FMath::Max(1.f, 1.0f * S));

			const FVector2D IconC(IconX + IconSize * 0.5f, IconY + IconSize * 0.5f);
			if (N.CraftSkill != INDEX_NONE)
			{
				B.AddDiamondOutline(IconC, IconSize * 0.32f, FMath::Max(1.f, 1.4f * S), WithAlpha(Accent, Alpha));
				B.AddDiamond(IconC, IconSize * 0.15f, WithAlpha(P.Ivory, Alpha));
			}
			else if (N.bSkillUnlock)
			{
				if (N.UnlockedAction != ECalAction::None)
				{
					DrawSkillGlyph(B, N.UnlockedAction, IconC, IconSize * 0.34f, WithAlpha(P.Ivory, Alpha), WithAlpha(Accent, Alpha));
				}
				else
				{
					DrawWeaponGlyph(B, N.MasteryWeapon, IconC, IconSize * 0.34f, WithAlpha(P.Ivory, Alpha), WithAlpha(Accent, Alpha));
				}
			}
			else
			{
				DrawLootItemGlyph(B, N.Kind, IconC, IconSize * 0.34f, WithAlpha(P.Ivory, Alpha), WithAlpha(Accent, Alpha));
			}

			B.Flush(Text.Canvas);

			const float TextX = IconX + IconSize + 9.f * S;
			const float MaxTextW = CardW - (TextX - X) - 10.f * S;
			Text.Draw(FitTextToWidth(Text, Header, FMath::Max(7.0f, 7.6f * S), EWeight::Bold, 0.75f * S, MaxTextW),
				TextX, Y + 11.f * S, FMath::Max(7.0f, 7.6f * S), WithAlpha(Secondary, Alpha * 0.94f),
				EWeight::Bold, 0.f, 0.5f, 0.75f * S, 0.74f);
			Text.Draw(FitTextToWidth(Text, Title, FMath::Max(9.0f, 10.2f * S), EWeight::Bold, 0.25f * S, MaxTextW),
				TextX, Y + 24.5f * S, FMath::Max(9.0f, 10.2f * S), WithAlpha(P.Ivory, Alpha),
				EWeight::Bold, 0.f, 0.5f, 0.25f * S, 0.82f);
			Text.Draw(FitTextToWidth(Text, Sub, FMath::Max(7.4f, 8.1f * S), EWeight::Regular, 0.15f * S, MaxTextW),
				TextX, Y + 37.5f * S, FMath::Max(7.4f, 8.1f * S), WithAlpha(P.IvorySoft, Alpha * 0.90f),
				EWeight::Regular, 0.f, 0.5f, 0.15f * S, 0.74f);
		}
	}

	/** Brief whisper toast for UCalyxProfileComponent::Notice() (e.g. salve or bag limit feedback). */
	static bool DrawProfileFeedbackWhisper(FTriBatch& B, const FTextDrawer& Text,
		const FProfileHudState& PState,
		float ViewW, float BottomAnchorY, float S, float Now, bool bNamesWhisperVisible)
	{
		if (PState.FeedbackText.IsEmpty() || PState.FeedbackTime < 0.f)
		{
			return false;
		}
		const float Age = Now - PState.FeedbackTime;
		constexpr float Life = 2.6f;
		if (Age < 0.f || Age > Life)
		{
			return false;
		}
		const float Alpha = (Age < 0.14f)
			? FMath::Clamp(Age / 0.14f, 0.f, 1.f)
			: (1.f - FMath::SmoothStep(1.90f, Life, Age));
		if (Alpha <= 0.02f)
		{
			return false;
		}

		const FPalette& P = Colors();
		const float Pt = FMath::Max(8.4f, 9.2f * S);
		const FString Clipped = FitTextToWidth(Text, PState.FeedbackText, Pt, EWeight::Regular, 0.2f * S, ViewW * 0.44f);
		const FVector2D Sz = Text.Measure(Clipped, Pt, EWeight::Regular, 0.2f * S);
		const float PillW = static_cast<float>(Sz.X) + 28.f * S;
		const float PillH = 22.f * S;
		const float X = (ViewW - PillW) * 0.5f;
		const float Y = BottomAnchorY - (bNamesWhisperVisible ? 56.f : 30.f) * S - PillH;

		B.AddChamferPanel(X, Y, PillW, PillH, 5.f * S, 5.f * S, 5.f * S, 5.f * S,
			WithAlpha(P.ScrimDark, Alpha * 0.88f), WithAlpha(P.ScrimSoft, Alpha * 0.84f),
			WithAlpha(P.Amber, Alpha * 0.65f), FMath::Max(1.f, 1.0f * S));
		B.AddDiamond(FVector2D(X + 10.f * S, Y + PillH * 0.5f), 2.4f * S, WithAlpha(P.AmberBright, Alpha));
		B.Flush(Text.Canvas);

		Text.Draw(Clipped, X + 18.f * S, Y + PillH * 0.5f, Pt, WithAlpha(P.IvorySoft, Alpha),
			EWeight::Regular, 0.f, 0.5f, 0.2f * S, 0.75f);
		return true;
	}

	// ------------------------------------------------------------------ Profile Bottom Controls Chip & F1 Reference

	/** Restrained bottom-center profile controls chip teaching [C] Sheet, [I] Bag, and [F1] Controls. */
	static void DrawProfileBottomControlsHint(FTriBatch& B, const FTextDrawer& Text, const FHudKeyLabels& Keys,
		float ViewW, float BottomAnchorY, float S, float FooterAlpha, float InitialHelpAlpha, bool bShowFullHelp)
	{
		if (bShowFullHelp || FooterAlpha <= 0.05f)
		{
			return;
		}

		const FPalette& P = Colors();
		if (InitialHelpAlpha > 0.04f)
		{
			struct FBind { FStringView Key; const TCHAR* Act; };
			const FBind QuickBinds[] = {
				{ Keys.Move,                     TEXT("Move")     },
				{ Keys.Get(ECalBind::Dodge),     TEXT("Dodge")    },
				{ Keys.Get(ECalBind::Salve),     TEXT("Salve")    },
				{ Keys.SheetBag,                 TEXT("Sheet/Bag") },
				{ Keys.Get(ECalBind::Journal),   TEXT("Jobs")     },
				{ Keys.Get(ECalBind::Map),       TEXT("Map")      },
				{ Keys.Get(ECalBind::Workshop),  TEXT("Workshop") },
				{ TEXT("F1"),                    TEXT("Controls") }
			};

			const float AvailableW = FMath::Max(220.f, ViewW - 830.f * S);
			float FS = S;

			auto MeasureRow = [&](float Scale, float* OutKeyW, float* OutActW, float& OutPairGap, float& OutItemGap) -> float
			{
				const float KPt = 9.0f * Scale;
				const float APt = 8.8f * Scale;
				OutPairGap = 4.0f * Scale;
				OutItemGap = 11.5f * Scale;
				float WSum = 0.f;
				for (int32 I = 0; I < UE_ARRAY_COUNT(QuickBinds); ++I)
				{
					OutKeyW[I] = static_cast<float>(Text.Measure(QuickBinds[I].Key, KPt, EWeight::Bold, 0.3f * Scale).X);
					OutActW[I] = static_cast<float>(Text.Measure(QuickBinds[I].Act, APt, EWeight::Regular, 0.1f * Scale).X);
					WSum += OutKeyW[I] + OutPairGap + OutActW[I];
					if (I + 1 < UE_ARRAY_COUNT(QuickBinds))
					{
						WSum += OutItemGap;
					}
				}
				return WSum;
			};

			float KeyWidths[UE_ARRAY_COUNT(QuickBinds)];
			float ActWidths[UE_ARRAY_COUNT(QuickBinds)];
			float PairGap = 0.f, ItemGap = 0.f;
			float TotalW = MeasureRow(FS, KeyWidths, ActWidths, PairGap, ItemGap);
			const float PadHBase = 12.f * FS;
			if (TotalW + PadHBase * 2.f > AvailableW)
			{
				FS = S * FMath::Clamp(AvailableW / (TotalW + PadHBase * 2.f), 0.78f, 1.f);
				TotalW = MeasureRow(FS, KeyWidths, ActWidths, PairGap, ItemGap);
			}

			const float Alpha = FooterAlpha * InitialHelpAlpha;
			const float KeyPt = 9.0f * FS;
			const float ActPt = 8.8f * FS;
			const float PadH = 12.f * FS;
			const float PillW = TotalW + PadH * 2.f;
			const float PillH = 24.f * FS;
			const float PillX = (ViewW - PillW) * 0.5f;
			const float PillY = BottomAnchorY - PillH;
			const float CenterY = PillY + PillH * 0.5f;

			B.AddChamferPanel(PillX, PillY, PillW, PillH, 5.f * FS, 5.f * FS, 5.f * FS, 5.f * FS,
				WithAlpha(P.ScrimDark, Alpha * 0.88f), WithAlpha(P.ScrimSoft, Alpha * 0.88f),
				WithAlpha(P.Hairline, Alpha * 0.85f), FMath::Max(1.f, 1.0f * FS));

			float CurX = PillX + PadH;
			for (int32 I = 0; I < UE_ARRAY_COUNT(QuickBinds) - 1; ++I)
			{
				CurX += KeyWidths[I] + PairGap + ActWidths[I];
				B.AddDiamond(FVector2D(CurX + ItemGap * 0.5f, CenterY), 1.4f * FS, WithAlpha(P.Amber, Alpha * 0.60f));
				CurX += ItemGap;
			}
			B.Flush(Text.Canvas);

			CurX = PillX + PadH;
			for (int32 I = 0; I < UE_ARRAY_COUNT(QuickBinds); ++I)
			{
				const bool bHighlight = (I == UE_ARRAY_COUNT(QuickBinds) - 1 || I == 3);
				Text.Draw(QuickBinds[I].Key, CurX, CenterY, KeyPt,
					WithAlpha(bHighlight ? P.AmberBright : P.Ivory, Alpha), EWeight::Bold, 0.f, 0.5f, 0.3f * FS, 0.78f);
				CurX += KeyWidths[I] + PairGap;
				Text.Draw(QuickBinds[I].Act, CurX, CenterY, ActPt,
					WithAlpha(P.IvorySoft, Alpha * 0.94f), EWeight::Regular, 0.f, 0.5f, 0.1f * FS, 0.75f);
				CurX += ActWidths[I] + ItemGap;
			}
			return;
		}

		// Compact resting strip: [C] Sheet  ·  [I] Bag  ·  [F1] Controls
		const float RestAlpha = FooterAlpha * 0.72f;
		const float Pt = FMath::Max(8.2f, 8.8f * S);
		const float KS = S * 0.84f;
		const FStringView CharKey = Keys.Get(ECalBind::Character);
		const FStringView BagKey = Keys.Get(ECalBind::Inventory);
		const float KeyCW = MeasureKeycapWidth(Text, CharKey, KS);
		const float KeyIW = MeasureKeycapWidth(Text, BagKey, KS);
		const float KeyF1W = MeasureKeycapWidth(Text, TEXT("F1"), KS);
		const float SheetW = static_cast<float>(Text.Measure(TEXT("Sheet"), Pt, EWeight::Regular, 0.18f * S).X);
		const float BagW = static_cast<float>(Text.Measure(TEXT("Bag"), Pt, EWeight::Regular, 0.18f * S).X);
		const float CtrlW = static_cast<float>(Text.Measure(TEXT("Controls"), Pt, EWeight::Regular, 0.18f * S).X);

		const float PairGap = 5.f * S;
		const float GroupGap = 13.f * S;
		const float PadH = 7.f * S;
		const float PillW = PadH * 2.f + KeyCW + PairGap + SheetW + GroupGap + KeyIW + PairGap + BagW + GroupGap + KeyF1W + PairGap + CtrlW;
		const float PillH = 22.f * S;
		const float PillX = (ViewW - PillW) * 0.5f;
		const float PillY = BottomAnchorY - PillH;
		const float CenterY = PillY + PillH * 0.5f;

		B.AddChamferPanel(PillX, PillY, PillW, PillH, 5.f * S, 5.f * S, 5.f * S, 5.f * S,
			WithAlpha(P.ScrimDark, RestAlpha * 0.84f), WithAlpha(P.ScrimSoft, RestAlpha * 0.80f),
			WithAlpha(P.Hairline, RestAlpha * 0.80f), FMath::Max(1.f, 0.95f * S));

		const float Dot1X = PillX + PadH + KeyCW + PairGap + SheetW + GroupGap * 0.5f;
		const float Dot2X = Dot1X + GroupGap * 0.5f + KeyIW + PairGap + BagW + GroupGap * 0.5f;
		B.AddDiamond(FVector2D(Dot1X, CenterY), 1.3f * S, WithAlpha(P.HairlineHi, RestAlpha * 0.7f));
		B.AddDiamond(FVector2D(Dot2X, CenterY), 1.3f * S, WithAlpha(P.HairlineHi, RestAlpha * 0.7f));
		B.Flush(Text.Canvas);

		float CurX = PillX + PadH;
		CurX += DrawKeycap(B, Text, CharKey, CurX, CenterY, KS, WithAlpha(P.HairlineHi, RestAlpha), P.Ivory, RestAlpha) + PairGap;
		Text.Draw(TEXT("Sheet"), CurX, CenterY, Pt, WithAlpha(P.IvorySoft, RestAlpha), EWeight::Regular, 0.f, 0.5f, 0.18f * S, 0.70f);
		CurX += SheetW + GroupGap;

		CurX += DrawKeycap(B, Text, BagKey, CurX, CenterY, KS, WithAlpha(P.HairlineHi, RestAlpha), P.Ivory, RestAlpha) + PairGap;
		Text.Draw(TEXT("Bag"), CurX, CenterY, Pt, WithAlpha(P.IvorySoft, RestAlpha), EWeight::Regular, 0.f, 0.5f, 0.18f * S, 0.70f);
		CurX += BagW + GroupGap;

		CurX += DrawKeycap(B, Text, TEXT("F1"), CurX, CenterY, KS, WithAlpha(P.HairlineHi, RestAlpha), P.Ivory, RestAlpha) + PairGap;
		Text.Draw(TEXT("Controls"), CurX, CenterY, Pt, WithAlpha(P.IvorySoft, RestAlpha), EWeight::Regular, 0.f, 0.5f, 0.18f * S, 0.70f);
	}

	/** Profile-aware F1 Controls & Abilities overlay reflecting rebindable keys and mastery-locked skills. */
	static void DrawProfileFullControlsOverlay(FTriBatch& B, const FTextDrawer& Text,
		const ACalyxCharacter* Me, const UCalyxCombatComponent* Combat,
		const UCalyxProfileComponent* Profile, const FCalGearStats& GearStats, const FHudKeyLabels& Keys,
		float ViewW, float ViewH, float PadX, float PadY, float BottomAnchorY, float S, float Alpha, bool bShowNames)
	{
		if (Alpha <= 0.03f)
		{
			return;
		}

		const ECalyxWeapon Weapon = ResolveHeldWeapon(Me, Combat);
		const ECalyxWeapon Stowed = ResolveStowedWeapon(Me, Combat, Profile);

		struct FRow { FStringView Key; const TCHAR* Action; };
		const FRow MoveRows[] = {
			{ Keys.Move,                    TEXT("Move")   },
			{ TEXT("Mouse"),                TEXT("Look")   },
			{ Keys.Get(ECalBind::Walk),     TEXT("Walk")   },
			{ Keys.Get(ECalBind::Sprint),   TEXT("Sprint") },
			{ Keys.Get(ECalBind::Jump),     TEXT("Jump")   },
			{ Keys.Get(ECalBind::Dodge),    TEXT("Dodge")  }
		};
		const FRow CombatRows[] = {
			{ Keys.Get(ECalBind::Primary),  WeaponPrimaryHelpText(Weapon)   },
			{ Keys.Get(ECalBind::Aim),      WeaponSecondaryHelpText(Weapon) },
			{ Keys.Get(ECalBind::Swap),     TEXT("Swap weapon")             },
			{ Keys.SkillsRange,             TEXT("Weapon skills")           },
			{ Keys.Get(ECalBind::Salve),    TEXT("Healing salve")           },
			{ Keys.Get(ECalBind::Interact), TEXT("Interact / Gather")       }
		};
		const FRow WorldRows[] = {
			{ Keys.Get(ECalBind::Character), TEXT("Sheet / Loom style") },
			{ Keys.Get(ECalBind::Inventory), TEXT("Inventory & gear")   },
			{ TEXT("Enter"),                 TEXT("Chat")               },
			{ TEXT("P"),                     TEXT("Roster")             },
			{ Keys.Get(ECalBind::Names),     bShowNames ? TEXT("Names (On)") : TEXT("Names (Off)") },
			{ Keys.Get(ECalBind::Journal),   TEXT("Job journal")        },
			{ Keys.Get(ECalBind::Map),       TEXT("Map & travel")       },
			{ Keys.Get(ECalBind::Workshop),  TEXT("Workshop recipes")   },
			{ TEXT("Esc"),                   TEXT("Menu / Settings")    }
		};

		const FPalette& P = Colors();
		const float MaxCardW = ViewW - PadX * 2.f;
		const float MaxCardH = ViewH - PadY * 2.f - 28.f * S;

		float FS = S;
		const float BaseCardW = 668.f * S;
		const float BaseCardH = 397.f * S;
		if (BaseCardW > MaxCardW)
		{
			FS = FMath::Min(FS, S * (MaxCardW / BaseCardW));
		}
		if (BaseCardH > MaxCardH)
		{
			FS = FMath::Min(FS, S * (MaxCardH / BaseCardH));
		}
		FS = FMath::Max(FS, 0.56f);

		const float CardW = 668.f * FS;
		const float Pad = 15.f * FS;
		const float HeaderH = 26.f * FS;
		const float ColHeadH = 17.f * FS;
		const float RowH = 21.f * FS;
		const float KeySectionH = ColHeadH + 5.f * FS + RowH * 9.f;
		const float SkillSectionH = 18.f * FS + 5.f * FS + 38.f * FS * 2.f + 6.f * FS;
		const float CardH = Pad + HeaderH + 6.f * FS + KeySectionH + 10.f * FS + SkillSectionH + Pad;

		const float X = (ViewW - CardW) * 0.5f;
		const float Y = FMath::Clamp(ViewH * 0.50f - CardH * 0.5f, PadY, FMath::Max(PadY, BottomAnchorY - CardH - 8.f * FS));

		B.AddChamferPanel(X, Y, CardW, CardH, 6.f * FS, 10.f * FS, 10.f * FS, 6.f * FS,
			WithAlpha(P.ScrimDark, Alpha * 0.96f), WithAlpha(P.ScrimDark, Alpha * 0.95f),
			WithAlpha(P.HairlineHi, Alpha * 0.92f), FMath::Max(1.f, 1.15f * FS));
		B.AddRect(X + 10.f * FS, Y, 36.f * FS, FMath::Max(1.5f, 2.0f * FS), WithAlpha(P.Amber, Alpha));
		B.AddRect(X + Pad, Y + Pad + HeaderH, CardW - Pad * 2.f, FMath::Max(1.f, 1.0f * FS), WithAlpha(P.Hairline, Alpha));

		const float ColGap = 16.f * FS;
		const float ColW = (CardW - Pad * 2.f - ColGap * 2.f) / 3.f;
		const float ColTopY = Y + Pad + HeaderH + 6.f * FS;

		for (int32 C = 1; C <= 2; ++C)
		{
			const float DivX = X + Pad + C * ColW + (C - 0.5f) * ColGap;
			B.AddRect(DivX, ColTopY + 2.f * FS, FMath::Max(1.f, 1.0f * FS), KeySectionH - 4.f * FS, WithAlpha(P.Hairline, Alpha * 0.65f));
		}

		const float SkillDivY = ColTopY + KeySectionH + 4.f * FS;
		B.AddRect(X + Pad, SkillDivY, CardW - Pad * 2.f, FMath::Max(1.f, 1.0f * FS), WithAlpha(P.Hairline, Alpha));

		B.Flush(Text.Canvas);

		const float HeaderMidY = Y + Pad + HeaderH * 0.46f;
		Text.Draw(TEXT("CONTROLS & ABILITIES"), X + Pad, HeaderMidY, 11.0f * FS, WithAlpha(P.Ivory, Alpha), EWeight::Bold, 0.f, 0.5f, 1.2f * FS, 0.80f);
		const int32 Salves = CountProfileSalves(Profile->Progress());
		const int32 SalveAmt = ResolveProfileSalveAmount(GearStats);
		const FStringView SalveKey = Keys.Get(ECalBind::Salve);
		const FString RightInfo = FString::Printf(TEXT("[%.*s] Salve \u00D7%d (+%d HP)  \u00B7  Hold F1"),
			SalveKey.Len(), SalveKey.GetData(), Salves, SalveAmt);
		Text.Draw(RightInfo, X + CardW - Pad, HeaderMidY, 8.8f * FS, WithAlpha(P.AmberBright, Alpha * 0.95f), EWeight::Bold, 1.f, 0.5f, 0.4f * FS, 0.72f);

		auto DrawColumn = [&](int32 ColIdx, const TCHAR* Heading, const FRow* Rows, int32 Count)
		{
			const float CX = X + Pad + ColIdx * (ColW + ColGap);
			Text.Draw(Heading, CX, ColTopY + ColHeadH * 0.5f, 8.5f * FS, WithAlpha(P.Amber, Alpha * 0.95f), EWeight::Bold, 0.f, 0.5f, 1.05f * FS, 0.70f);
			const float StartY = ColTopY + ColHeadH + 5.f * FS;
			for (int32 I = 0; I < Count; ++I)
			{
				const float MidY = StartY + (I + 0.5f) * RowH;
				DrawKeycap(B, Text, Rows[I].Key, CX, MidY, FS * 0.82f, WithAlpha(P.HairlineHi, Alpha), P.Ivory, Alpha);
				Text.Draw(Rows[I].Action, CX + ColW, MidY, 9.0f * FS, WithAlpha(P.IvorySoft, Alpha), EWeight::Regular, 1.f, 0.5f, 0.1f * FS, 0.75f);
			}
		};

		DrawColumn(0, TEXT("MOVEMENT"), MoveRows, UE_ARRAY_COUNT(MoveRows));
		DrawColumn(1, TEXT("COMBAT"), CombatRows, UE_ARRAY_COUNT(CombatRows));
		DrawColumn(2, TEXT("CHARACTER & SOCIAL"), WorldRows, UE_ARRAY_COUNT(WorldRows));

		// Profile-aware skill reference grid with mastery lock indicators (all 5 weapons)
		const bool bSpear = (Weapon == ECalyxWeapon::Spear);
		const int32 ChargeVal = Combat ? Combat->Charge() : 0;
		const int32 EmpowerCost = CalyxWeapons::Get(ECalAction::Slam).EmpoweredChargeCost;
		const bool bEmpowered = bSpear && ChargeVal >= EmpowerCost;
		const int32 WMastery = CalyxGear::Mastery(CalyxGear::WeaponXP(Profile->Progress(), Weapon));

		const float SkillX = X + Pad;
		const float SkillY = SkillDivY + 6.f * FS;
		const float SkillW = CardW - Pad * 2.f;
		const float SubHeaderH = 18.f * FS;
		const float CellGapX = 10.f * FS;
		const float CellGapY = 6.f * FS;
		const float CellW = (SkillW - CellGapX) * 0.5f;
		const float CellH = 38.f * FS;
		const float GridY = SkillY + SubHeaderH + 5.f * FS;

		struct FProfileF1Cell
		{
			ECalAction Action = ECalAction::None;
			float CX = 0.f;
			float CY = 0.f;
			float CdLeft = 0.f;
			bool bUnlocked = true;
			int32 ReqMastery = 1;
			bool bEmp = false;
		};
		FProfileF1Cell Cells[CalyxWeapons::SkillSlotCount];

		for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
		{
			FProfileF1Cell& C = Cells[Slot];
			C.Action = CalyxWeapons::Skill(Weapon, Slot);
			C.CX = SkillX + (Slot % 2) * (CellW + CellGapX);
			C.CY = GridY + (Slot / 2) * (CellH + CellGapY);
			C.bUnlocked = Profile->AllowsSkill(Weapon, Slot);
			C.ReqMastery = C.bUnlocked ? 1 : RequiredMasteryForSlot(Slot);
			C.CdLeft = (C.bUnlocked && Combat) ? Combat->CooldownLeftForSlot(Slot) : 0.f;
			C.bEmp = C.bUnlocked && (C.Action == ECalAction::Slam && bEmpowered && C.CdLeft <= 0.05f);

			const FLinearColor Accent = SkillAccentColor(C.Action);
			const FLinearColor Border = !C.bUnlocked ? WithAlpha(P.Hairline, 0.52f)
				: (C.bEmp ? P.AmberBright : (C.CdLeft > 0.05f ? P.Hairline : WithAlpha(Accent, 0.55f)));
			B.AddChamferPanel(C.CX, C.CY, CellW, CellH, 4.f * FS, 4.f * FS, 4.f * FS, 4.f * FS,
				WithAlpha(C.bEmp ? P.AmberTint : P.Well, Alpha * (C.bUnlocked ? 0.84f : 0.68f)),
				WithAlpha(P.ScrimDark, Alpha * (C.bUnlocked ? 0.84f : 0.72f)),
				WithAlpha(Border, Alpha), FMath::Max(1.f, 1.0f * FS));

			const FVector2D GlyphC(C.CX + 38.f * FS, C.CY + CellH * 0.5f);
			if (C.bUnlocked)
			{
				DrawSkillGlyph(B, C.Action, GlyphC, 11.f * FS,
					WithAlpha(P.Ivory, Alpha * (C.CdLeft > 0.05f ? 0.45f : 0.96f)),
					WithAlpha(Accent, Alpha * (C.CdLeft > 0.05f ? 0.45f : 0.96f)));
			}
			else
			{
				DrawPadlockGlyph(B, GlyphC, 9.5f * FS,
					WithAlpha(P.IvoryMuted, Alpha * 0.82f),
					WithAlpha(P.ScrimDark, Alpha * 0.92f),
					WithAlpha(P.Amber, Alpha * 0.80f));
			}
		}

		B.Flush(Text.Canvas);

		const FCalWeaponInfo& WInfo = CalyxWeapons::WeaponInfo(Weapon);
		const FString KitHeading = FString::Printf(TEXT("%s  \u00B7  %s  \u00B7  Mastery %d"), WInfo.Name, WInfo.Role, WMastery);
		const FStringView SwapKey = Keys.Get(ECalBind::Swap);
		const FString SwapPrompt = FString::Printf(TEXT("Press %.*s for %s"),
			SwapKey.Len(), SwapKey.GetData(), CalyxRoster::Label(Stowed));
		Text.Draw(KitHeading, SkillX, SkillY + SubHeaderH * 0.5f, 9.0f * FS, WithAlpha(P.AmberBright, Alpha), EWeight::Bold, 0.f, 0.5f, 0.75f * FS, 0.72f);
		Text.Draw(SwapPrompt, SkillX + SkillW, SkillY + SubHeaderH * 0.5f, 8.6f * FS, WithAlpha(P.IvoryMuted, Alpha), EWeight::Regular, 1.f, 0.5f, 0.2f * FS, 0.68f);

		for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
		{
			const FProfileF1Cell& C = Cells[Slot];
			const FCalMove& Move = CalyxWeapons::Get(C.Action);
			const float ScaledCd = CalyxCombatQuery::ScaledCooldownSec(C.Action, GearStats.CooldownScale);
			const float DisplayCd = (ScaledCd > 0.05f) ? ScaledCd : Move.CooldownSec;
			const float MidY = C.CY + CellH * 0.5f;

			DrawKeycap(B, Text, Keys.Skill(Slot), C.CX + 6.f * FS, MidY, FS * 0.82f,
				WithAlpha(C.bUnlocked ? SkillAccentColor(C.Action) : P.Hairline, Alpha * 0.80f),
				C.bUnlocked ? P.Ivory : P.IvoryMuted, Alpha);

			const float TextX = C.CX + 56.f * FS;
			Text.Draw(Move.Name, TextX, C.CY + 12.f * FS, 9.4f * FS,
				WithAlpha(C.bUnlocked ? P.Ivory : P.IvoryMuted, Alpha), EWeight::Bold, 0.f, 0.5f, 0.25f * FS, 0.75f);
			Text.Draw(SkillShortMeaning(C.Action), TextX, C.CY + 26.5f * FS, 8.3f * FS,
				WithAlpha(P.IvoryMuted, Alpha * (C.bUnlocked ? 0.96f : 0.72f)), EWeight::Regular, 0.f, 0.5f, 0.1f * FS, 0.70f);

			if (!C.bUnlocked)
			{
				Text.Draw(FString::Printf(TEXT("Mastery %d"), C.ReqMastery), C.CX + CellW - 7.f * FS, C.CY + 12.f * FS,
					8.2f * FS, WithAlpha(P.Amber, Alpha), EWeight::Bold, 1.f, 0.5f, 0.2f * FS, 0.72f);
			}
			else
			{
				const FString AvailStr = (C.CdLeft > 0.05f)
					? FString::Printf(TEXT("%.1fs / %.1fs"), C.CdLeft, DisplayCd)
					: (C.bEmp ? TEXT("Empowered") : FString::Printf(TEXT("Ready \u00B7 %.1fs"), DisplayCd));
				const FLinearColor AvailCol = (C.CdLeft > 0.05f) ? P.IvoryMuted : (C.bEmp ? P.AmberBright : P.TealBright);
				Text.Draw(AvailStr, C.CX + CellW - 7.f * FS, C.CY + 12.f * FS, 8.2f * FS,
					WithAlpha(AvailCol, Alpha), EWeight::Bold, 1.f, 0.5f, 0.2f * FS, 0.72f);
			}
		}
	}
