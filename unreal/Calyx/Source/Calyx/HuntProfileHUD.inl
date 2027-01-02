// Part 6 local-profile desktop HUD helpers included inside namespace CalyxHuntHUD (HuntHUD.cpp).
// Reuses FPalette, Colors(), SRGB(), WithAlpha(), FTriBatch, FTextDrawer, EWeight, DrawKeycap,
// MeasureKeycapWidth, ProjectSafe, IsTargetOccluded, ClipWorldSegmentToNearPlane, FitTextToWidth,
// SkillAccentColor, SkillShortName, and SkillShortMeaning. The painted shapes come from HuntSeekerInk.inl.

#include "HuntSeekerInk.inl"

	// ------------------------------------------------------------------ Profile HUD state (multiplayer / PIE safe)

	struct FProfileGearNotice
	{
		ECalItem Kind = ECalItem::None;
		ECalRarity Rarity = ECalRarity::Common;
		FString ItemTitle;
		int32 ItemLevel = 0; // 0 for a plain piece
		bool bIsCoil = false;
		bool bSkillUnlock = false;
		ECalAction UnlockedAction = ECalAction::None;
		int32 MasteryLevel = 0;
		ECalyxWeapon MasteryWeapon = ECalyxWeapon::Spear;
		bool bForged = false;
		int32 CraftSkill = INDEX_NONE; // a Workshop skill that gained a level
		int32 CraftLevel = 0;
		int32 Part = 0;      // a machine part, how many this wreck gave and how many there are now
		int32 PartGain = 0, PartHave = 0;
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
		TArray<FCalPartCount> LastParts;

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
		int32 RewardXP = 0;      // Only says that a payout is on screen. The floating line has the number.
		TArray<UCalyxProfileComponent::FGainShown> Gains;
		int32 RewardWeaponXP[CalyxRoster::WeaponCount] = {};
		int32 RewardShards = 0;
		int32 RewardSalvage = 0;
		int32 RewardSalves = 0;
		int32 RewardLeaf = 0;
		int32 RewardCraftXP[CraftSkillCount] = {};

		// New salvaged gear / coil / skill-unlock notices (right-side stack, capped cleanly)
		TArray<FProfileGearNotice, TInlineAllocator<6>> Notices;

		// Seconds of play with no menu open, for the one-time F1 hint
		float PlayTime = 0.f;
		bool bHelpSeen = false;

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
		return CalyxGear::QualityColor(Rarity);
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
		return CalyxGear::QualityName(Rarity);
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

	/** Padlock for mastery-gated skills. */
	static void DrawPadlockGlyph(FTriBatch& B, const FVector2D& C, float R,
		const FLinearColor& ShackleCol, const FLinearColor& BodyCol, const FLinearColor& CoreCol)
	{
		SeekerInk::FInkPen Pen(B, C, R);
		SeekerInk::PaintPadlock(Pen, ShackleCol, BodyCol, CoreCol);
	}

	/** Healing salve jar, also used by the Workshop. */
	static void DrawSalveVialGlyph(FTriBatch& B, const FVector2D& C, float R,
		const FLinearColor& GlassCol, const FLinearColor& LiquidCol, const FLinearColor& CorkCol, bool bHasStock)
	{
		SeekerInk::FInkPen Pen(B, C, R);
		SeekerInk::PaintSalveJar(Pen, GlassCol, FMath::Lerp(LiquidCol, WithAlpha(SRGB(20, 92, 78), LiquidCol.A), 0.5f), CorkCol, bHasStock);
	}

	/** Compact armor/coil emblem for new salvaged gear notices. */
	static void DrawLootItemGlyph(FTriBatch& B, ECalItem Kind, const FVector2D& C, float R,
		const FLinearColor& Ink, const FLinearColor& Accent)
	{
		const float Thick = FMath::Max(1.2f, R * 0.15f);
		auto PaintWeaponMark = [&](ECalyxWeapon Weapon)
		{
			SeekerInk::FInkPen Pen(B, C, R * 1.16f, SeekerInk::WeaponLean);
			SeekerInk::PaintWeapon(Pen, Weapon, Ink, Accent);
		};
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
			case ECalItem::HunterBow:   PaintWeaponMark(ECalyxWeapon::Bow); return;
			case ECalItem::ShockMaul:   PaintWeaponMark(ECalyxWeapon::Maul); return;
			case ECalItem::PulseStaff:  PaintWeaponMark(ECalyxWeapon::Pulse); return;
			case ECalItem::MenderStaff: PaintWeaponMark(ECalyxWeapon::Mender); return;
			default:                    PaintWeaponMark(ECalyxWeapon::Spear); return;
			}
		}
		const FCalItemInfo& Info = CalyxGear::Info(Kind);
		switch (Info.Slot)
		{
		case ECalSlot::Primary:
			PaintWeaponMark(ECalyxWeapon::Spear);
			break;
		case ECalSlot::Secondary:
			PaintWeaponMark(ECalyxWeapon::Bow);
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

	static int32 CountReadyRecipes(const FCalProgress& Progress, const FCalTown& Town)
	{
		int32 Ready = 0;
		FString Ignored;
		for (const FCalRecipe& Recipe : CalyxCraft::Recipes()) Ready += CalyxCraft::CanMake(Progress, Recipe.Id, Ignored, Town) ? 1 : 0;
		for (const FCalCommission& Order : CalyxCommission::Orders())
			Ready += CalyxCommission::Kinds().ContainsByPredicate([&](ECalItem Kind) { return CalyxCommission::CanMake(Progress, Order.Id, Kind, Ignored); }) ? 1 : 0;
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
			PState.LastParts = Prog.Parts;
			PState.RecipesReady = CountReadyRecipes(Prog, Profile->Town());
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

		if (!bSheetOpen)
		{
			PState.PlayTime += Dt;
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
			if (DeltaCraftXP[Skill] > 0 && CalyxGear::SkillLevel(NewXP) > CalyxGear::SkillLevel(PState.LastCraftXP[Skill]))
			{
				FProfileGearNotice N;
				N.CraftSkill = Skill;
				N.CraftLevel = CalyxGear::SkillLevel(NewXP);
				N.SpawnTime = Now;
				if (PState.Notices.Num() >= 6) PState.Notices.RemoveAt(0);
				PState.Notices.Add(N);
			}
			PState.LastCraftXP[Skill] = NewXP;
		}
		const bool bForgedNow = DeltaCraftXP[3] > 0;
		// The reward strip already says what was gathered or made. A wreck gives mastery as well, and its notices still show.
		bool bWreck = false;
		for (int32 WIdx = 0; WIdx < CalyxRoster::WeaponCount; ++WIdx) bWreck |= CurWeaponXP[WIdx] > PState.LastWeaponXP[WIdx];
		const bool bStripSaysIt = !bWreck && (bCraftGain || DeltaLeaf > 0);
		PState.Gains = Profile->RecentGains();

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
					FProfileGearNotice N;
					N.Kind = Row.Kind;
					N.Rarity = CalyxGear::Quality(Row);
					N.ItemTitle = CalyxGear::Title(Row);
					N.ItemLevel = Row.ItemLevel;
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

			// Last, so it is the card nearest the bottom and never the one that is left out.
			for (const FCalPartCount& Row : Prog.Parts)
			{
				const FCalPartCount* Was = PState.LastParts.FindByPredicate([&Row](const FCalPartCount& It) { return It.Part == Row.Part; });
				const int32 Gain = Row.Count - (Was ? Was->Count : 0);
				if (Gain <= 0) continue;
				FProfileGearNotice N;
				N.Part = Row.Part;
				N.PartGain = Gain;
				N.PartHave = Row.Count;
				N.SpawnTime = Now;
				if (PState.Notices.Num() >= 6) PState.Notices.RemoveAt(0);
				PState.Notices.Add(N);
			}
			PState.LastParts = Prog.Parts;

			PState.KnownItemIds.Reset();
			for (const FCalItemRow& Row : Prog.Items)
			{
				if (Row.Id.IsValid())
				{
					PState.KnownItemIds.Add(Row.Id);
				}
			}
			PState.LastRevision = Prog.Revision;
			PState.RecipesReady = CountReadyRecipes(Prog, Profile->Town());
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

	// ------------------------------------------------------------------ Profile Vitals (upper left: health, stamina, level and XP)

	/** Height the vitals may use below their top line, in HUD units. Ailments sit in the last 17, so nothing below ever moves. */
	static constexpr float ProfileVitalsHeight = 68.f;

	/** Burn, shock and corruption on one line: a mark, the time left and a stroke that runs dry. */
	static void DrawProfileAilments(FTriBatch& B, const FTextDrawer& Text, const UCalyxSupportComponent& Support,
		float X, float CenterY, float S, float Now)
	{
		struct FAilment { bool bOn; const TCHAR* Name; float Left; float Full; FLinearColor Color; };
		const FPalette& P = Colors();
		const FAilment Ailments[3] = {
			{ Support.Burning(),   TEXT("BURN"),    Support.BurnRemaining(),    CalyxSupportRules::BurnDurationSec,    P.EmberBright },
			{ Support.Shocked(),   TEXT("SHOCK"),   Support.ShockRemaining(),   CalyxSupportRules::ShockDurationSec,   P.AmberBright },
			{ Support.Corrupted(), TEXT("CORRUPT"), Support.CorruptRemaining(), CalyxSupportRules::CorruptDurationSec, SRGB(226, 156, 250, 1.f) }
		};
		const float Pt = FMath::Max(8.5f, 8.8f * S);
		const float MarkR = 5.8f * S;
		const float Beat = 0.86f + 0.14f * FMath::Sin(Now * 8.f);
		for (int32 I = 0; I < 3; ++I)
		{
			const FAilment& A = Ailments[I];
			if (!A.bOn)
			{
				continue;
			}
			TCHAR Label[24] = {};
			FCString::Snprintf(Label, UE_ARRAY_COUNT(Label), TEXT("%s %.1fs"), A.Name, A.Left);
			const float LabelW = static_cast<float>(Text.Measure(FStringView(Label), Pt, EWeight::Bold, 0.3f * S).X);
			const float TextX = X + MarkR * 2.f + 4.f * S;
			SeekerInk::Inked(B, FVector2D(X + MarkR, CenterY), MarkR, 0.f, S, Beat, [&](SeekerInk::FInkPen& Pen, bool bUnder)
			{
				const FLinearColor Ink = bUnder ? WithAlpha(SeekerInk::Inks().Umber, 0.5f) : WithAlpha(A.Color, Beat);
				if (I == 0)
				{
					SeekerInk::PaintFlame(Pen, 0.f, 0.16f, 1.f, Ink);
				}
				else if (I == 1)
				{
					Pen.Shape({ { 0.26f, -1.00f }, { -0.54f, 0.16f }, { 0.12f, 0.10f } }, Ink);
					Pen.Shape({ { -0.26f, 1.00f }, { 0.54f, -0.16f }, { -0.12f, -0.10f } }, Ink);
				}
				else
				{
					Pen.Arc(0.f, 0.f, 0.72f, -60.f, 200.f, 0.16f, Ink);
					Pen.Stroke({ { -0.84f, 0.84f, 0.f }, { 0.f, 0.f, 0.16f }, { 0.84f, -0.84f, 0.f } }, Ink);
				}
			});
			const float RunY = CenterY + 5.4f * S;
			const float RunH = FMath::Max(2.f, 2.2f * S);
			const float Left01 = FMath::Clamp(A.Left / FMath::Max(0.1f, A.Full), 0.f, 1.f);
			SeekerInk::Track(B, TextX, RunY, LabelW, RunH, 31 + I, 0.f, 1.f,
				WithAlpha(SeekerInk::Inks().Umber, 0.62f), WithAlpha(SeekerInk::Inks().Umber, 0.5f), 0.6f * S);
			SeekerInk::Track(B, TextX, RunY, LabelW, RunH, 31 + I, 0.f, Left01, A.Color, A.Color);
			B.Flush(Text.Canvas);
			Text.Draw(FStringView(Label), TextX, CenterY - 1.5f * S, Pt, A.Color, EWeight::Bold, 0.f, 0.5f, 0.3f * S, 0.92f);
			X = TextX + LabelW + 11.f * S;
		}
	}

	/**
	 * Upper-left vitals, painted straight onto the view with no panel. TopY is the top line.
	 * - Current and full health over one wide cinnabar stroke, quartered by thin scratches.
	 * - Armor beside the numbers, and at the far end whatever is protecting, hurting or reviving the Seeker.
	 * - A slim turquoise stamina stroke with the dodge cost scratched into it, then level and XP in gold.
	 * Everything fits within ProfileVitalsHeight * S.
	 */
	static void DrawProfilePlayerVitals(FTriBatch& B, const FTextDrawer& Text, const FHudState& State,
		const FProfileHudState& PState, const UCalyxProfileComponent* Profile,
		const UCalyxCombatComponent* Combat,
		const FCalGearStats& GearStats,
		float PadX, float TopY, float S, float Now,
		int32 Hp, int32 MaxHp, bool bDodging, bool bInvulnerable,
		float Stamina01, bool bExhausted, float StaminaAlpha, bool bGuarding, float ShieldLeft, bool bInDome,
		bool bDowned = false, bool bBeingRevived = false, bool bRescuing = false, float RescueTimeLeft = 0.f,
		const UCalyxSupportComponent* Support = nullptr)
	{
		const SeekerInk::FInkPalette& Ink = SeekerInk::Inks();
		const FCalProgress& Prog = Profile->Progress();
		const int32 SafeMaxHp = FMath::Max(1, MaxHp);
		const int32 Level = CalyxGear::Level(Prog.XP);
		const bool bMaxLevel = (Level >= CalyxGear::MaxLevel);
		const int32 SupportShield = Support ? FMath::Max(0, Support->Shield()) : 0;
		const float SupportShieldRem = Support ? FMath::Max(0.f, Support->ShieldRemaining()) : 0.f;
		const float BeaconRem = Support ? FMath::Max(0.f, Support->BeaconRemaining()) : 0.f;

		int32 XpInto = 0, XpSpan = 1;
		ComputeCurveProgress01(Prog.XP, Level, CalyxGear::MaxLevel, &CalyxGear::LevelXP, XpInto, XpSpan);

		const float HpFrac = FMath::Clamp(State.PlayerShownHp / static_cast<float>(SafeMaxHp), 0.f, 1.f);
		const float GhostFrac = FMath::Clamp(State.PlayerGhostHp / static_cast<float>(SafeMaxHp), HpFrac, 1.f);
		const bool bLow = (Hp > 0 && Hp * 100 <= SafeMaxHp * 30);
		const bool bDead = (Hp <= 0);
		const bool bProtected = bInvulnerable || bInDome || (ShieldLeft > 0.05f) || (SupportShield > 0);
		const float HurtFlash = FMath::Clamp(1.f - (Now - State.PlayerHurtTime) / 0.42f, 0.f, 1.f);
		const float LowPulse = bLow ? (0.5f + 0.5f * FMath::Sin(Now * 5.2f)) : 0.f;
		const float ExhaustPulse = bExhausted ? (0.55f + 0.45f * FMath::Sin(Now * 7.0f)) : 0.f;
		const float XpShimmer = FMath::Clamp(1.f - (Now - PState.XpGainTime) / 1.4f, 0.f, 1.f);
		const float LvlPulse = FMath::Clamp(1.f - (Now - PState.LevelUpTime) / 2.2f, 0.f, 1.f);

		// Sturdier gear paints a slightly longer stroke
		const float GearBonusW = FMath::Clamp(
			static_cast<float>(FMath::Max(0, SafeMaxHp - UHuntPlayerComponent::MaxHp)) * 0.28f
			+ static_cast<float>(FMath::Max(0, GearStats.Armor)) * 0.35f,
			0.f, 26.f) * S;
		const float X = PadX;
		const float BarW = 262.f * S + GearBonusW;
		const float NumberY = TopY + 9.f * S;
		const float HealthY = TopY + 19.f * S;
		const float HealthH = 14.5f * S;
		// Level stands at the left of the two slim strokes: stamina above, XP below
		const float LevelPt = FMath::Max(10.f, 12.4f * S);
		const FString LevelText = FString::Printf(TEXT("LV %d"), Level);
		const float SlimX = X + static_cast<float>(Text.Measure(LevelText, LevelPt, EWeight::Bold, 0.3f * S).X) + 9.f * S;
		const float SlimW = X + BarW * 0.95f - SlimX;
		const float LevelY = TopY + 41.5f * S;
		const float StamY = TopY + 35.5f * S;
		const float StamH = FMath::Max(3.f, 4.6f * S);
		const float XpMidY = TopY + 45.5f * S;
		const float XpH = FMath::Max(2.4f, 3.2f * S);
		constexpr int32 HealthSeed = 3, StamSeed = 11, XpSeed = 19;

		SeekerInk::Wash(B, X - 12.f * S, TopY - 3.f * S, BarW * 0.96f, 58.f * S, 0.24f, 0.10f, 0.46f);

		// Health
		SeekerInk::TrackBed(B, X, HealthY, BarW, HealthH, HealthSeed, S, 1.f);
		if (GhostFrac > HpFrac + 0.002f)
		{
			SeekerInk::Track(B, X, HealthY, BarW, HealthH, HealthSeed, HpFrac, GhostFrac, WithAlpha(Ink.GoldBright, 0.78f), WithAlpha(Ink.GoldBright, 0.78f));
		}
		if (HpFrac > 0.001f)
		{
			const float Glow = FMath::Max(HurtFlash * 0.55f, LowPulse * 0.42f);
			const FLinearColor Deep = FMath::Lerp(Ink.CinnabarDeep, Ink.CinnabarLit, Glow);
			const FLinearColor Warm = FMath::Lerp(Ink.Cinnabar, Ink.CinnabarLit, Glow);
			SeekerInk::Track(B, X, HealthY, BarW, HealthH, HealthSeed, 0.f, HpFrac, Deep, Warm, 0.f, 1.1f, 0.24f);
			// The wet edge of the stroke
			if (HpFrac < 0.992f)
			{
				const float EdgeX = X + BarW * HpFrac;
				SeekerInk::FInkPen Edge(B, FVector2D(EdgeX, HealthY + HealthH * 0.5f), HealthH);
				Edge.Stroke({ { 0.05f, -0.44f, 0.f }, { 0.f, 0.f, 0.085f }, { -0.05f, 0.44f, 0.f } }, WithAlpha(Ink.Bone, 0.92f));
			}
		}
		for (int32 Q = 1; Q <= 3; ++Q)
		{
			SeekerInk::FInkPen Scratch(B, FVector2D(X + BarW * (Q * 0.25f), HealthY + HealthH * 0.5f), HealthH);
			Scratch.Stroke({ { 0.08f, -0.44f, 0.f }, { 0.f, 0.f, 0.055f }, { -0.08f, 0.40f, 0.f } }, WithAlpha(Ink.Umber, 0.50f));
		}

		// Absorbing shield laid over the health it will spare
		if (SupportShield > 0 && !bDead)
		{
			const float ShieldFrac = FMath::Clamp(static_cast<float>(SupportShield) / static_cast<float>(SafeMaxHp), 0.08f, 1.f);
			SeekerInk::Track(B, X, HealthY + 0.4f * S, BarW, HealthH * 0.46f, HealthSeed + 2, 0.f, ShieldFrac, Ink.Verdigris, Ink.Turquoise);
		}
		if (!bDead && (bProtected || bGuarding || State.DodgeAlpha > 0.05f))
		{
			const float Cover = (bProtected || bGuarding) ? 1.f : State.DodgeAlpha;
			SeekerInk::Underline(B, X, HealthY + 0.6f * S, BarW * 0.94f, 1.3f * S, WithAlpha(Ink.Turquoise, 0.95f * Cover));
		}

		// Stamina rests as a faint line and comes forward when it is being spent
		{
			const float Seen = FMath::Lerp(0.46f, 1.f, FMath::Clamp(StaminaAlpha, 0.f, 1.f));
			SeekerInk::TrackBed(B, SlimX, StamY, SlimW, StamH, StamSeed, S, Seen * 0.86f);
			const FLinearColor Left = bExhausted ? Ink.CinnabarDeep : Ink.Verdigris;
			const FLinearColor Right = bExhausted ? FMath::Lerp(Ink.Cinnabar, Ink.CinnabarLit, ExhaustPulse) : Ink.Turquoise;
			SeekerInk::Track(B, SlimX, StamY, SlimW, StamH, StamSeed, 0.f, FMath::Clamp(Stamina01, 0.f, 1.f), WithAlpha(Left, Seen), WithAlpha(Right, Seen));
			SeekerInk::FInkPen Notch(B, FVector2D(SlimX + SlimW * ResolveProfileRollNotchFrac(Combat, GearStats), StamY + StamH * 0.5f), StamH);
			Notch.Stroke({ { 0.10f, -0.9f, 0.f }, { 0.f, 0.f, 0.17f }, { -0.10f, 0.9f, 0.f } }, WithAlpha(Ink.Umber, 0.85f * Seen));
		}

		// XP towards the next level, stopping short of its own figures
		const float XpPt = FMath::Max(8.f, 8.8f * S);
		const FString XpStr = bMaxLevel ? FString(TEXT("MAX LEVEL")) : FString::Printf(TEXT("XP %d/%d"), XpInto, XpSpan);
		const float XpX = SlimX;
		const float XpW = FMath::Max(50.f * S, X + BarW - XpX - static_cast<float>(Text.Measure(XpStr, XpPt, EWeight::Bold, 0.2f * S).X) - 8.f * S);
		const float XpFill = FMath::Clamp(bMaxLevel ? 1.f : PState.ShownXpFrac, 0.f, 1.f);
		SeekerInk::TrackBed(B, XpX, XpMidY - XpH * 0.5f, XpW, XpH, XpSeed, S, 0.82f);
		SeekerInk::Track(B, XpX, XpMidY - XpH * 0.5f, XpW, XpH, XpSeed, 0.f, XpFill, Ink.Gold,
			FMath::Lerp(Ink.Gold, Ink.GoldBright, FMath::Max(0.45f, FMath::Max(XpShimmer, LvlPulse))), 0.9f * S * FMath::Max(XpShimmer, LvlPulse));

		// Armor beside the numbers
		const float HpPt = FMath::Max(13.f, 17.f * S);
		const float MaxPt = FMath::Max(9.5f, 11.4f * S);
		const int32 ClampedHp = FMath::Clamp(Hp, 0, SafeMaxHp);
		const FString HpText = FString::Printf(TEXT("%d"), ClampedHp);
		const FString MaxText = FString::Printf(TEXT("/ %d"), SafeMaxHp);
		float InfoX = X + static_cast<float>(Text.Measure(HpText, HpPt, EWeight::Bold, 0.2f * S).X) + 5.f * S;
		const float MaxX = InfoX;
		InfoX += static_cast<float>(Text.Measure(MaxText, MaxPt, EWeight::Bold, 0.2f * S).X) + 11.f * S;
		const float ShieldTextX = InfoX;
		const FString ShieldText = (SupportShield > 0 && !bDead) ? FString::Printf(TEXT("+%d"), SupportShield) : FString();
		if (!ShieldText.IsEmpty())
		{
			InfoX += static_cast<float>(Text.Measure(ShieldText, MaxPt, EWeight::Bold, 0.2f * S).X) + 10.f * S;
		}
		const float ArmorR = 6.6f * S;
		if (GearStats.Armor > 0)
		{
			SeekerInk::Inked(B, FVector2D(InfoX + ArmorR, NumberY + 0.5f * S), ArmorR, 0.f, S, 1.f, [&](SeekerInk::FInkPen& Pen, bool bUnder)
			{
				SeekerInk::PaintShield(Pen, bUnder ? WithAlpha(Ink.Umber, 0.5f) : Ink.Gold);
			});
		}
		B.Flush(Text.Canvas);

		const FLinearColor NumCol = bDead ? Ink.Cinnabar : (bLow ? FMath::Lerp(Ink.CinnabarLit, Ink.Bone, LowPulse * 0.5f) : Ink.Bone);
		Text.Draw(HpText, X, NumberY, HpPt, NumCol, EWeight::Bold, 0.f, 0.5f, 0.2f * S, 0.92f);
		Text.Draw(MaxText, MaxX, NumberY + 1.6f * S, MaxPt, WithAlpha(Ink.BoneSoft, 0.94f), EWeight::Bold, 0.f, 0.5f, 0.2f * S, 0.92f);
		Text.Draw(ShieldText, ShieldTextX, NumberY + 1.6f * S, MaxPt, Ink.Turquoise, EWeight::Bold, 0.f, 0.5f, 0.2f * S, 0.92f);
		if (GearStats.Armor > 0)
		{
			Text.Draw(FString::FromInt(GearStats.Armor), InfoX + ArmorR * 2.f + 4.f * S, NumberY + 1.6f * S, MaxPt, Ink.Gold, EWeight::Bold, 0.f, 0.5f, 0.2f * S, 0.92f);
		}

		FString StatusText;
		FLinearColor StatusCol = Ink.Turquoise;
		if (bBeingRevived)
		{
			StatusText = FString::Printf(TEXT("REVIVING %.1fs"), RescueTimeLeft);
		}
		else if (bDowned)
		{
			if (BeaconRem > 0.05f)
			{
				StatusText = FString::Printf(TEXT("BEACON %.1fs"), BeaconRem);
			}
			else
			{
				StatusText = FString::Printf(TEXT("DOWNED %.0fs"), FMath::CeilToFloat(RescueTimeLeft));
				StatusCol = Ink.CinnabarLit;
			}
		}
		else if (bDead)
		{
			StatusText = TEXT("FALLEN");
			StatusCol = Ink.CinnabarLit;
		}
		else if (bRescuing)
		{
			StatusText = FString::Printf(TEXT("REVIVING %.1fs"), RescueTimeLeft);
		}
		else if (bInvulnerable)
		{
			StatusText = TEXT("SHIELDED");
		}
		else if (bDodging || State.DodgeAlpha > 0.25f)
		{
			StatusText = TEXT("EVADE");
		}
		else if (bGuarding)
		{
			StatusText = TEXT("GUARDING");
		}
		else if (bInDome)
		{
			StatusText = TEXT("AEGIS DOME");
		}
		else if (SupportShield > 0 && SupportShieldRem > 0.05f)
		{
			StatusText = FString::Printf(TEXT("SHIELD %.1fs"), SupportShieldRem);
		}
		else if (ShieldLeft > 0.05f)
		{
			StatusText = FString::Printf(TEXT("SHIELD %.1fs"), ShieldLeft);
		}
		else if (bExhausted)
		{
			StatusText = TEXT("EXHAUSTED");
			StatusCol = FMath::Lerp(Ink.Cinnabar, Ink.CinnabarLit, ExhaustPulse);
		}
		Text.Draw(StatusText, X + BarW, NumberY + 1.6f * S, FMath::Max(8.5f, 9.8f * S), StatusCol, EWeight::Bold, 1.f, 0.5f, 0.7f * S, 0.92f);

		Text.Draw(LevelText, X, LevelY, LevelPt, FMath::Lerp(Ink.Gold, Ink.GoldBright, FMath::Max(0.35f, LvlPulse)), EWeight::Bold, 0.f, 0.5f, 0.3f * S, 0.92f);
		const float XpTextAlpha = FMath::Max(XpShimmer, (1.f - State.CombatDockAlpha) * 0.90f);
		if (XpTextAlpha > 0.12f)
		{
			Text.Draw(XpStr, X + BarW, XpMidY + 1.f * S, XpPt, WithAlpha(FMath::Lerp(Ink.BoneSoft, Ink.GoldBright, XpShimmer), XpTextAlpha),
				EWeight::Bold, 1.f, 0.5f, 0.2f * S, 0.92f);
		}

		if (Support && Support->HasAnyAilment() && !bDead)
		{
			DrawProfileAilments(B, Text, *Support, X, TopY + 60.f * S, S, Now);
		}
	}

	// ------------------------------------------------------------------ Profile loadout (lower right: weapon in hand, skills, salve, stowed weapon)

	/**
	 * Lower-right loadout, painted as silhouettes with no tiles behind them.
	 * - The weapon in hand is the largest mark. Its name, Mastery and the stroke towards the next rank sit under it.
	 * - To its left: four skills, the salve jar with its count, and the stowed weapon over the swap key.
	 * - Idle, the row draws in and drops the names. In a fight it grows, names every skill and shows the charge above.
	 * - A skill on cooldown refills with ink from the bottom while its time counts down. A locked one shows its Mastery.
	 * Returns the top of the space it may use, so right-side notices stack above it.
	 */
	static float DrawProfileCombatDock(FTriBatch& B, const FTextDrawer& Text,
		const ACalyxCharacter* Me, const UCalyxCombatComponent* Combat,
		const UCalyxProfileComponent* Profile, const FProfileHudState& PState, const FHudKeyLabels& Keys,
		int32 PlayerHp, int32 PlayerMaxHp,
		float RightAnchorX, float BottomAnchorY, float S, float Now, float ActiveAlpha,
		const UCalyxSupportComponent* Support = nullptr)
	{
		const SeekerInk::FInkPalette& Ink = SeekerInk::Inks();
		const FCalProgress& Prog = Profile->Progress();
		const ECalyxWeapon Weapon = ResolveHeldWeapon(Me, Combat);
		const ECalyxWeapon Stowed = ResolveStowedWeapon(Me, Combat, Profile);
		const bool bSpear = (Weapon == ECalyxWeapon::Spear);
		const bool bBow = (Weapon == ECalyxWeapon::Bow);
		const bool bMaul = (Weapon == ECalyxWeapon::Maul);
		const bool bPulse = (Weapon == ECalyxWeapon::Pulse);
		const bool bMender = (Weapon == ECalyxWeapon::Mender);
		const int32 WIdx = FMath::Clamp(static_cast<int32>(Weapon), 0, CalyxRoster::WeaponCount - 1);

		const int32 WeaponMastery = CalyxGear::Mastery(CalyxGear::WeaponXP(Prog, Weapon));
		const bool bMaxMastery = (WeaponMastery >= CalyxGear::MaxLevel);
		const float MasteryGainGlow = FMath::Clamp(1.f - (Now - PState.MasteryGainTime[WIdx]) / 1.4f, 0.f, 1.f);

		const int32 SalveCount = CountProfileSalves(Prog);
		const bool bHasSalve = (SalveCount > 0);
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

		// ---- what the charge stroke says, if anything
		const bool bResourceBusy =
			(bSpear && ((ChargeVal > 0) || bGuarding || (DomeLeft > 0.05f) || (ShieldLeft > 0.05f)))
			|| (bBow && ((DrawFrac > 0.02f) || bZoomAim))
			|| (bMaul && (bSecCharging || bOverdrive || (bChanneling && ActiveAct == ECalAction::Whirlwind)))
			|| (bPulse && (bSecCharging || (bChanneling && ActiveAct == ECalAction::Beam)))
			|| (bMender && ((bChanneling && ActiveAct == ECalAction::HealBeam) || bCircleActive));
		const float ResourceAlpha = bResourceBusy ? 1.f
			: ((bSpear || bBow) ? FMath::Clamp((ActiveAlpha - 0.12f) / 0.30f, 0.f, 1.f) : 0.f);

		FString ResLeftLabel;
		FString ResRightLabel;
		FLinearColor ResTextCol = Ink.BoneSoft;
		FLinearColor FillL = Ink.Gold;
		FLinearColor FillR = Ink.GoldBright;
		float Fill = 0.f;
		auto Cool = [&]()
		{
			ResTextCol = Ink.Turquoise;
			FillL = Ink.Verdigris;
			FillR = Ink.Turquoise;
		};
		if (bSpear)
		{
			Fill = ChargeFrac;
			FillR = bEmpowered ? Ink.GoldBright : Ink.Gold;
			ResLeftLabel = TEXT("CHARGE");
			ResRightLabel = FString::Printf(TEXT("%d"), ChargeVal);
			if (bEmpowered)
			{
				ResTextCol = Ink.GoldBright;
			}
			if (DomeLeft > 0.05f)
			{
				ResLeftLabel = TEXT("DOME");
				ResRightLabel = FString::Printf(TEXT("%.1fs"), DomeLeft);
				ResTextCol = Ink.Turquoise;
			}
			else if (bGuarding)
			{
				ResLeftLabel = TEXT("GUARD");
				ResTextCol = Ink.Turquoise;
			}
		}
		else if (bBow)
		{
			const bool bFull = DrawFrac >= 0.96f;
			Fill = (DrawFrac > 0.02f) ? DrawFrac : (bZoomAim ? 1.f : 0.f);
			ResLeftLabel = bFull ? TEXT("FULL DRAW") : (DrawFrac > 0.04f ? TEXT("DRAW") : (bZoomAim ? TEXT("ZOOM 2\u00D7") : TEXT("FOCUS")));
			if (DrawFrac > 0.04f)
			{
				ResRightLabel = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(DrawFrac * 100.f));
			}
			else if (bZoomAim)
			{
				ResRightLabel = TEXT("WEAK+");
			}
			if (bFull)
			{
				Cool();
			}
			else if (bZoomAim)
			{
				ResTextCol = Ink.GoldBright;
			}
		}
		else if (bMaul)
		{
			if (bSecCharging)
			{
				const bool bFull = SecCharge01 >= 0.96f;
				ResLeftLabel = bFull ? TEXT("FULL SMASH") : TEXT("SMASH");
				ResRightLabel = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(SecCharge01 * 100.f));
				ResTextCol = Ink.GoldBright;
				Fill = SecCharge01;
				if (bFull)
				{
					Cool();
				}
			}
			else if (bChanneling && ActiveAct == ECalAction::Whirlwind)
			{
				ResLeftLabel = TEXT("WHIRLWIND");
				ResRightLabel = FString::Printf(TEXT("%.1fs"), ActRemSec);
				ResTextCol = Ink.GoldBright;
				Fill = FMath::Clamp(1.f - ActProgress01, 0.f, 1.f);
			}
			else if (bOverdrive)
			{
				ResLeftLabel = TEXT("OVERDRIVE");
				ResRightLabel = FString::Printf(TEXT("%.1fs"), OverdriveLeft);
				Fill = FMath::Clamp(OverdriveLeft / FMath::Max(0.1f, CalyxWeapons::Maul().Overdrive.DurationSec), 0.f, 1.f);
				Cool();
			}
		}
		else if (bPulse)
		{
			if (bSecCharging)
			{
				const bool bFull = SecCharge01 >= 0.96f;
				ResLeftLabel = bFull ? TEXT("FULL LOB") : TEXT("PULSE LOB");
				ResRightLabel = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(SecCharge01 * 100.f));
				ResTextCol = bFull ? Ink.GoldBright : Ink.CinnabarLit;
				Fill = SecCharge01;
				FillL = Ink.Cinnabar;
				FillR = bFull ? Ink.GoldBright : Ink.CinnabarLit;
			}
			else if (bChanneling && ActiveAct == ECalAction::Beam)
			{
				ResLeftLabel = TEXT("OVERLOAD");
				ResRightLabel = FString::Printf(TEXT("%.1fs"), ActRemSec);
				Fill = FMath::Clamp(1.f - ActProgress01, 0.f, 1.f);
				Cool();
			}
		}
		else if (bMender)
		{
			if (bChanneling && ActiveAct == ECalAction::HealBeam)
			{
				ResLeftLabel = bBeamConnected ? TEXT("HEALING") : TEXT("HEAL BEAM");
				ResRightLabel = FString::Printf(TEXT("%.1fs"), ActRemSec);
				Fill = FMath::Clamp(1.f - ActProgress01, 0.f, 1.f);
				Cool();
			}
			else if (bCircleActive)
			{
				ResLeftLabel = TEXT("CIRCLE");
				ResRightLabel = FString::Printf(TEXT("%.1fs"), CircleLeft);
				Fill = FMath::Clamp(CircleLeft / FMath::Max(0.1f, CalyxWeapons::Mender().Circle.DurationSec), 0.f, 1.f);
				Cool();
			}
		}

		FLinearColor WeaponAccent = Ink.Gold;
		if (bSpear)
		{
			WeaponAccent = bGuarding ? Ink.Turquoise : (bEmpowered ? Ink.GoldBright : Ink.Gold);
		}
		else if (bBow)
		{
			WeaponAccent = DrawFrac >= 0.96f ? Ink.Turquoise : (bZoomAim ? Ink.GoldBright : Ink.Gold);
		}
		else if (bMaul)
		{
			WeaponAccent = bOverdrive ? Ink.Turquoise : (bSecCharging && SecCharge01 >= 0.96f ? Ink.GoldBright : Ink.Gold);
		}
		else if (bPulse)
		{
			WeaponAccent = (bChanneling && ActiveAct == ECalAction::Beam) ? Ink.Turquoise : (bSecCharging ? Ink.CinnabarLit : Colors().Frost);
		}
		else if (bMender)
		{
			WeaponAccent = (bBeamConnected || bCircleActive || ActiveAct == ECalAction::HealBeam) ? Ink.Turquoise : Ink.Verdigris;
		}

		// ---- layout, drawn in when idle and opened out in a fight
		const float Open = FMath::SmoothStep(0.f, 1.f, FMath::Clamp(ActiveAlpha, 0.f, 1.f));
		const float Vis = FMath::Lerp(0.84f, 1.f, FMath::Max(Open, bLowHp ? 1.f : 0.f));
		const float GlyphR = FMath::Lerp(17.f, 22.f, Open) * S;
		const float Pitch = FMath::Lerp(43.f, 55.f, Open) * S;
		const float WeaponR = FMath::Lerp(56.f, 66.f, Open) * S;
		const float TitlePt = FMath::Max(12.f, 15.6f * S);
		const float MasteryPt = FMath::Max(8.5f, 9.8f * S);
		const FString MasteryTag = FString::Printf(TEXT("M%d"), WeaponMastery);
		// Room for the longer of the two weapon names, so the row stays still through a swap
		const float TitleW = static_cast<float>(FMath::Max(Text.Measure(WeaponShortUpperName(Weapon), TitlePt, EWeight::Title, 0.8f * S).X,
			Text.Measure(WeaponShortUpperName(Stowed), TitlePt, EWeight::Title, 0.8f * S).X))
			+ static_cast<float>(Text.Measure(MasteryTag, MasteryPt, EWeight::Bold, 0.2f * S).X) + 8.f * S;
		const float WeaponSpace = FMath::Max(FMath::Lerp(112.f, 130.f, Open) * S, TitleW);
		const float KeyY = BottomAnchorY - 7.f * S;
		const float NameY = BottomAnchorY - 20.5f * S;
		const float GlyphY = BottomAnchorY - FMath::Lerp(17.f, 31.f, Open) * S - GlyphR;
		const float StowX = RightAnchorX - WeaponSpace - Pitch * 0.5f;
		const float SalveX = StowX - Pitch;
		const float FirstSkillX = SalveX - 5.f * S - Pitch * static_cast<float>(CalyxWeapons::SkillSlotCount);
		const FVector2D WeaponC(RightAnchorX - WeaponR * 0.80f, BottomAnchorY - 25.f * S - WeaponR * 0.72f);

		// Shade for bright ground, with no edge to read as a panel
		SeekerInk::Wash(B, FirstSkillX - Pitch, GlyphY - GlyphR * 1.9f, RightAnchorX - FirstSkillX + Pitch + 70.f * S,
			BottomAnchorY + 50.f * S - GlyphY + GlyphR * 1.9f, 0.24f * Vis, 0.30f, 0.08f);

		// ---- skills
		struct FProfileSkillMark
		{
			ECalAction Action = ECalAction::None;
			float X = 0.f;
			float CdLeft = 0.f;
			bool bUnlocked = true;
			int32 ReqMastery = 1;
			bool bActive = false;
			bool bEmpReady = false;
		};
		FProfileSkillMark Marks[CalyxWeapons::SkillSlotCount];
		const float Beat = 0.72f + 0.28f * FMath::Sin(Now * 6.5f);

		for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
		{
			FProfileSkillMark& T = Marks[Slot];
			T.Action = CalyxWeapons::Skill(Weapon, Slot);
			T.X = FirstSkillX + Slot * Pitch;
			T.bUnlocked = Profile->AllowsSkill(Weapon, Slot);
			T.ReqMastery = T.bUnlocked ? 1 : RequiredMasteryForSlot(Slot);
			T.CdLeft = (T.bUnlocked && Combat) ? Combat->CooldownLeftForSlot(Slot) : 0.f;
			T.bActive = T.bUnlocked && (
				(ActiveAct != ECalAction::None && ActiveAct == T.Action)
				|| (T.Action == ECalAction::Overdrive && bOverdrive)
				|| (T.Action == ECalAction::Circle && bCircleActive)
				|| (T.Action == ECalAction::Dome && DomeLeft > 0.05f));
			T.bEmpReady = T.bUnlocked && (T.Action == ECalAction::Slam && bEmpowered && T.CdLeft <= 0.05f);
			const float CdFrac = (T.bUnlocked && Combat) ? FMath::Clamp(Combat->CooldownFractionForSlot(Slot), 0.f, 1.f) : 0.f;
			const float UnlockGlow = T.bUnlocked ? FMath::Clamp(1.f - (Now - PState.SkillUnlockTime[WIdx][Slot]) / 2.2f, 0.f, 1.f) : 0.f;
			const FVector2D C(T.X, GlyphY);
			const FLinearColor Accent = SkillAccentColor(T.Action);

			if (!T.bUnlocked)
			{
				SeekerInk::Skill(B, T.Action, C, GlyphR, S, Ink.BoneSoft, Ink.BoneSoft, 0.26f * Vis);
				SeekerInk::Inked(B, C + FVector2D(0.0, -GlyphR * 0.22f), GlyphR * 0.46f, 0.f, S, Vis, [&](SeekerInk::FInkPen& Pen, bool bUnder)
				{
					const FLinearColor Dark = WithAlpha(Ink.Umber, 0.5f * Vis);
					SeekerInk::PaintPadlock(Pen, bUnder ? Dark : WithAlpha(Ink.Bone, Vis), bUnder ? Dark : WithAlpha(Ink.Bone, Vis), bUnder ? Dark : WithAlpha(Ink.Umber, Vis));
				});
				continue;
			}

			if (T.CdLeft > 0.05f)
			{
				SeekerInk::Skill(B, T.Action, C, GlyphR, S, Ink.BoneSoft, Accent, 0.34f * Vis);
				SeekerInk::Skill(B, T.Action, C, GlyphR, S, Ink.BoneSoft, Accent, 0.66f * Vis,
					static_cast<float>(C.Y) + GlyphR * (2.f * CdFrac - 1.f));
				SeekerInk::Wash(B, T.X - GlyphR, GlyphY - GlyphR * 0.42f, GlyphR * 2.f, GlyphR * 1.44f, 0.46f * Vis, 0.36f, 0.36f);
			}
			else
			{
				const float Warm = FMath::Max(UnlockGlow, T.bEmpReady ? Beat : 0.f);
				SeekerInk::Skill(B, T.Action, C, GlyphR * (1.f + 0.10f * FMath::Max(UnlockGlow, T.bActive ? 1.f : 0.f)), S,
					FMath::Lerp(Ink.Bone, Ink.GoldBright, Warm * 0.8f), Accent, Vis);
			}
			if (T.bActive || T.bEmpReady || UnlockGlow > 0.05f)
			{
				const FLinearColor Line = T.bActive ? Ink.Turquoise : WithAlpha(Ink.GoldBright, T.bEmpReady ? Beat : UnlockGlow);
				SeekerInk::Underline(B, T.X - GlyphR * 1.1f, GlyphY + GlyphR + 3.4f * S, GlyphR * 2.2f, 1.6f * S, WithAlpha(Line, Vis));
			}
		}

		// ---- salve
		{
			const float Urgent = (bHasSalve && bLowHp) ? (0.62f + 0.38f * FMath::Sin(Now * 5.8f)) : 0.f;
			const float JarAlpha = (bHasSalve ? (bHurt ? 1.f : 0.90f) : 0.42f) * Vis;
			const FLinearColor Clay = FMath::Lerp(Ink.Bone, Ink.Turquoise, FMath::Max(SalvePulse, Urgent * 0.6f));
			SeekerInk::Inked(B, FVector2D(SalveX, GlyphY), GlyphR * (1.f + 0.12f * FMath::Max(SalvePulse, Urgent * 0.5f)), 0.f, S, JarAlpha,
				[&](SeekerInk::FInkPen& Pen, bool bUnder)
			{
				const FLinearColor Dark = WithAlpha(Ink.Umber, SeekerInk::ShadowInk * JarAlpha);
				SeekerInk::PaintSalveJar(Pen, bUnder ? Dark : WithAlpha(Clay, JarAlpha), bUnder ? Dark : WithAlpha(SRGB(46, 128, 108), JarAlpha),
					bUnder ? Dark : WithAlpha(Ink.Gold, JarAlpha), bHasSalve);
			});
			if (Urgent > 0.f || SalvePulse > 0.05f)
			{
				SeekerInk::Underline(B, SalveX - GlyphR * 1.1f, GlyphY + GlyphR + 3.4f * S, GlyphR * 2.2f, 1.6f * S,
					WithAlpha(Ink.Turquoise, FMath::Max(Urgent, SalvePulse) * Vis));
			}
		}

		// ---- stowed weapon, and the one in hand. A swap fills the new weapon with ink.
		SeekerInk::Weapon(B, Stowed, FVector2D(StowX, GlyphY), GlyphR * 1.08f, S, Ink.BoneSoft, Ink.Gold, (bSwapping ? 0.5f : 0.80f) * Vis);
		if (bSwapping)
		{
			SeekerInk::Weapon(B, Weapon, WeaponC, WeaponR, S, Ink.BoneSoft, WeaponAccent, 0.34f * Vis);
			SeekerInk::Weapon(B, Weapon, WeaponC, WeaponR, S, Ink.Bone, WeaponAccent, 0.92f * Vis,
				static_cast<float>(WeaponC.Y) + WeaponR * (0.84f - 1.68f * FMath::Clamp(SwapFrac, 0.f, 1.f)));
		}
		else
		{
			SeekerInk::Weapon(B, Weapon, WeaponC, WeaponR, S, Ink.Bone, WeaponAccent, Vis);
		}

		if (bSpear && (ComboStep > 0 || ActiveAct == ECalAction::Thrust1 || ActiveAct == ECalAction::Thrust2 || ActiveAct == ECalAction::Thrust3))
		{
			const int32 LitStep = (ActiveAct == ECalAction::Thrust3) ? 3
				: (ActiveAct == ECalAction::Thrust2) ? 2
				: (ActiveAct == ECalAction::Thrust1) ? 1 : ComboStep;
			for (int32 Step = 0; Step < 3; ++Step)
			{
				SeekerInk::Inked(B, FVector2D(RightAnchorX - (2 - Step) * 9.f * S - 5.f * S, BottomAnchorY - 29.f * S), 4.4f * S, 20.f, S, Vis,
					[&](SeekerInk::FInkPen& Pen, bool bUnder)
				{
					const FLinearColor Dab = Step < LitStep ? Ink.GoldBright : WithAlpha(Ink.BoneSoft, 0.55f);
					Pen.Leaf(0.f, 1.1f, 0.f, -1.1f, 0.62f, bUnder ? WithAlpha(Ink.Umber, 0.5f * Vis) : WithAlpha(Dab, Vis), 0.5f);
				});
			}
		}

		// ---- mastery stroke under the weapon's name
		const float MasteryW = 84.f * S;
		const float MasteryH = FMath::Max(2.4f, 3.f * S);
		const float MasteryX = RightAnchorX - MasteryW;
		const float MasteryY = BottomAnchorY - 1.5f * S;
		const float MasteryFrac = FMath::Clamp(bMaxMastery ? 1.f : PState.ShownMasteryFrac[WIdx], 0.f, 1.f);
		SeekerInk::TrackBed(B, MasteryX, MasteryY, MasteryW, MasteryH, 23, S, 0.8f * Vis);
		SeekerInk::Track(B, MasteryX, MasteryY, MasteryW, MasteryH, 23, 0.f, MasteryFrac, WithAlpha(Ink.Gold, Vis),
			WithAlpha(bMaxMastery || MasteryGainGlow > 0.1f ? Ink.GoldBright : Ink.Gold, Vis), 0.9f * S * MasteryGainGlow);

		// ---- charge stroke over the skills
		const float ResX = FirstSkillX - GlyphR;
		const float ResW = SalveX + GlyphR - ResX;
		const float ResH = 5.6f * S;
		const float ResY = GlyphY - GlyphR - 11.f * S;
		const float ResA = ResourceAlpha * Vis;
		if (ResA > 0.02f)
		{
			SeekerInk::TrackBed(B, ResX, ResY, ResW, ResH, 29, S, ResA);
			SeekerInk::Track(B, ResX, ResY, ResW, ResH, 29, 0.f, Fill, WithAlpha(FillL, ResA), WithAlpha(FillR, ResA), 0.f, 1.1f, 0.14f);
			if (bSpear)
			{
				const float NotchX = ResX + ResW * (static_cast<float>(EmpowerCost) / static_cast<float>(CalyxWeapons::MaxCharge));
				SeekerInk::FInkPen Notch(B, FVector2D(NotchX, ResY + ResH * 0.5f), ResH);
				Notch.Stroke({ { 0.10f, -1.0f, 0.f }, { 0.f, 0.f, 0.20f }, { -0.10f, 1.0f, 0.f } }, WithAlpha(bEmpowered ? Ink.Bone : Ink.GoldBright, ResA));
			}
		}

		B.Flush(Text.Canvas);

		// ------------------------------------------------------------------ words
		constexpr float TextShade = 0.92f;
		if (ResA > 0.02f)
		{
			const float ResTextY = ResY - 6.5f * S;
			const float ResPt = FMath::Max(8.5f, 9.6f * S);
			Text.Draw(ResLeftLabel, ResX, ResTextY, ResPt, WithAlpha(ResTextCol, ResA), EWeight::Bold, 0.f, 0.5f, 0.8f * S, TextShade);
			Text.Draw(ResRightLabel, ResX + ResW, ResTextY, ResPt, WithAlpha(ResTextCol, ResA), EWeight::Bold, 1.f, 0.5f, 0.2f * S, TextShade);
		}

		const float WordW = Pitch - 4.f * S;
		const float KeyPt = FMath::Max(9.f, 10.6f * S);
		const float NamePt = FMath::Max(8.5f, 9.4f * S);
		const float NameAlpha = FMath::Clamp((Open - 0.35f) / 0.5f, 0.f, 1.f) * Vis;
		auto Key = [&](FStringView Words, float X, const FLinearColor& Color)
		{
			Text.Draw(Words, X, KeyY, SeekerInk::FitPt(Text, Words, KeyPt, WordW), WithAlpha(Color, Vis), EWeight::Bold, 0.5f, 0.5f, 0.f, TextShade);
		};
		auto Name = [&](FStringView Words, float X, const FLinearColor& Color)
		{
			Text.Draw(Words, X, NameY, SeekerInk::FitPt(Text, Words, NamePt, WordW, EWeight::Regular), WithAlpha(Color, NameAlpha), EWeight::Regular, 0.5f, 0.5f, 0.f, TextShade);
		};

		for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
		{
			const FProfileSkillMark& T = Marks[Slot];
			const bool bOnCd = (T.CdLeft > 0.05f);
			Key(Keys.Skill(Slot), T.X, (!T.bUnlocked || bOnCd) ? WithAlpha(Ink.BoneSoft, 0.66f) : Ink.Gold);
			Name(SkillShortName(T.Action), T.X, T.bEmpReady ? Ink.GoldBright : (T.bUnlocked ? Ink.Bone : WithAlpha(Ink.BoneSoft, 0.66f)));
			if (!T.bUnlocked)
			{
				Text.Draw(FString::Printf(TEXT("M%d"), T.ReqMastery), T.X, GlyphY + GlyphR * 0.66f, FMath::Max(8.5f, 9.4f * S),
					WithAlpha(Ink.GoldBright, Vis), EWeight::Bold, 0.5f, 0.5f, 0.2f * S, TextShade);
			}
			else if (bOnCd)
			{
				const FString CdStr = (T.CdLeft >= 9.95f)
					? FString::Printf(TEXT("%d"), FMath::CeilToInt(T.CdLeft))
					: FString::Printf(TEXT("%.1f"), T.CdLeft);
				Text.Draw(CdStr, T.X, GlyphY + GlyphR * 0.30f, FMath::Max(10.f, FMath::Lerp(12.f, 14.f, Open) * S), WithAlpha(Ink.Bone, Vis), EWeight::Bold, 0.5f, 0.5f, 0.f, TextShade);
			}
		}

		Key(Keys.Get(ECalBind::Salve), SalveX, bHasSalve ? Ink.Gold : WithAlpha(Ink.BoneSoft, 0.66f));
		Name(TEXT("Salve"), SalveX, bHasSalve ? Ink.Bone : WithAlpha(Ink.BoneSoft, 0.66f));
		Text.Draw(FString::FromInt(SalveCount), SalveX + GlyphR * 1.02f, GlyphY + GlyphR * 0.62f, FMath::Max(10.f, 12.4f * S),
			WithAlpha(bHasSalve ? (bLowHp ? Ink.Turquoise : Ink.Bone) : Ink.BoneSoft, Vis), EWeight::Bold, 0.5f, 0.5f, 0.f, TextShade);

		Key(Keys.Get(ECalBind::Swap), StowX, Ink.Gold);
		Name(WeaponShortTitleName(Stowed), StowX, Ink.Bone);

		const float TitleY = BottomAnchorY - 12.5f * S;
		const FVector2D TitleSz = Text.Draw(WeaponShortUpperName(Weapon), RightAnchorX, TitleY, TitlePt,
			WithAlpha(Ink.Bone, Vis), EWeight::Title, 1.f, 0.5f, 0.8f * S, TextShade);
		Text.Draw(MasteryTag, RightAnchorX - static_cast<float>(TitleSz.X) - 6.f * S, TitleY + 1.f * S,
			MasteryPt, WithAlpha(MasteryGainGlow > 0.08f || bMaxMastery ? Ink.GoldBright : Ink.Gold, Vis),
			EWeight::Bold, 1.f, 0.5f, 0.2f * S, TextShade);

		return BottomAnchorY - FMath::Lerp(112.f, 130.f, Open) * S;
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

			SeekerInk::Wash(B, static_cast<float>(BaseScr.X) - PillW * 0.5f - 12.f * S, TagY - PillH * 0.5f - 6.f * S,
				PillW + 24.f * S, PillH + 12.f * S, 0.62f * DistFade, 0.26f, 0.26f);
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

		// A wash of shade and one gold stroke that is drawn out as the banner settles
		SeekerInk::Wash(B, X - 30.f * S, Y - 10.f * S, CardW + 60.f * S, CardH + 20.f * S, 0.62f * Alpha, 0.34f, 0.34f);
		const float RuleW = CardW * (0.42f + 0.34f * SettleY);
		SeekerInk::Underline(B, CenterX - RuleW * 0.5f, Y + CardH - 1.f * S, RuleW, 1.8f * S, WithAlpha(P.AmberBright, Alpha));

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
		Text.Draw(Title, CenterX, Y + 12.f * S, FMath::Max(14.f, 18.f * S),
			WithAlpha(P.AmberBright, Alpha), EWeight::Title, 0.5f, 0.5f, 1.2f * S, 0.92f);
		Text.Draw(TEXT("SEEKER RANK INCREASED"), CenterX, Y + 34.f * S, FMath::Max(7.4f, 8.2f * S),
			WithAlpha(P.IvorySoft, Alpha * 0.94f), EWeight::Bold, 0.5f, 0.5f, 1.0f * S, 0.78f);
	}

	/**
	 * "+120 experience", drifting up and out above the reward strip. A machine far below says its level in grey, which is why it
	 * paid so little, and a party kill says what share each member got. Never more than three lines.
	 */
	static void DrawExperienceGains(FTriBatch& B, const FTextDrawer& Text, const FProfileHudState& PState,
		float ViewW, float BottomAnchorY, float S, float Now)
	{
		constexpr float Life = 3.2f;
		constexpr int32 MaxLines = 3;
		const FPalette& P = Colors();
		const float Pt = FMath::Max(10.5f, 14.f * S), SmallPt = FMath::Max(9.f, 11.f * S);
		const float RowH = FMath::Max(24.f * S, 1.9f * Pt), Gap = 10.f * S;
		int32 Row = 0;
		for (int32 I = PState.Gains.Num() - 1; I >= 0 && Row < MaxLines; --I)
		{
			const FCalGainNote& Note = PState.Gains[I].Note;
			const float Age = Now - float(PState.Gains[I].Time);
			if (Age < 0.f || Age > Life) continue;
			const float Alpha = Age < 0.16f ? Age / 0.16f : 1.f - FMath::SmoothStep(2.2f, Life, Age);
			const float MidY = BottomAnchorY - 66.f * S - (Row++ + 0.5f) * RowH - 16.f * S * Age / Life;
			if (Alpha <= 0.02f) continue;

			struct FSeg { FString Say; FLinearColor Col; float Size; EWeight Weight; float Width; };
			TArray<FSeg, TInlineAllocator<4>> Segs;
			if (!Note.What.IsEmpty()) Segs.Add({ Note.What, P.IvorySoft, Pt, EWeight::Bold, 0.f });
			Segs.Add({ FString::Printf(TEXT("+%s experience"), *FString::FormatAsNumber(Note.Amount)), P.AmberBright, Pt, EWeight::Bold, 0.f });
			if (Note.Level > 0) Segs.Add({ FString::Printf(TEXT("Level %d"), Note.Level), P.IvoryMuted, SmallPt, EWeight::Regular, 0.f });
			if (Note.Percent > 0) Segs.Add({ FString::Printf(TEXT("%d%% party share"), Note.Percent), P.IvoryMuted, SmallPt, EWeight::Regular, 0.f });
			float Width = Gap * (Segs.Num() - 1);
			for (FSeg& Seg : Segs) Width += Seg.Width = float(Text.Measure(Seg.Say, Seg.Size, Seg.Weight, 0.25f * S).X);
			float X = (ViewW - Width) * 0.5f;
			SeekerInk::Wash(B, X - 32.f * S, MidY - RowH * 0.7f, Width + 64.f * S, RowH * 1.4f, 0.55f * Alpha, 0.18f, 0.18f);
			B.Flush(Text.Canvas);
			for (const FSeg& Seg : Segs)
			{
				Text.Draw(Seg.Say, X, MidY, Seg.Size, WithAlpha(Seg.Col, Seg.Col.A * Alpha), Seg.Weight, 0.f, 0.5f, 0.25f * S, 0.80f);
				X += Seg.Width + Gap;
			}
		}
	}

	/**
	 * Restrained batched progression & reward toast above the bottom controls strip:
	 * combines Weapon Mastery XP, Metal Shards, Salvage, and Healing Salve gains into one clean strip, under the floating experience line.
	 */
	static void DrawProfileRewardToast(FTriBatch& B, const FTextDrawer& Text,
		const FProfileHudState& PState,
		float ViewW, float BottomAnchorY, float S, float Now)
	{
		DrawExperienceGains(B, Text, PState, ViewW, BottomAnchorY, S, Now);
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

		// Keep a large haul inside the free space between the character and the weapon strip.
		const float Pt = FMath::Max(9.6f, 12.f * S);
		const float DotGap = 16.f * S;
		const float RowH = FMath::Max(24.f * S, 2.f * Pt);
		const float MaxW = ViewW * 0.48f;
		struct FRow { int32 First; float Width; };
		TArray<FRow, TInlineAllocator<3>> Rows;
		Rows.Add({0, 0.f});
		TArray<float, TInlineAllocator<6>> Widths;
		for (int32 I = 0; I < Segs.Num(); ++I)
		{
			const float Width = float(Text.Measure(Segs[I].Label, Pt, EWeight::Bold, 0.25f * S).X);
			Widths.Add(Width);
			if (Rows.Last().Width > 0.f && Rows.Last().Width + DotGap + Width > MaxW)
				Rows.Add({I, 0.f});
			Rows.Last().Width += Width + (I == Rows.Last().First ? 0.f : DotGap);
		}

		const float Rise = (1.f - FMath::Clamp(Age / 0.18f, 0.f, 1.f)) * 4.f * S;
		for (int32 R = 0; R < Rows.Num(); ++R)
		{
			const FRow& Row = Rows[R];
			const int32 End = Rows.IsValidIndex(R + 1) ? Rows[R + 1].First : Segs.Num();
			const float X = (ViewW - Row.Width) * 0.5f;
			const float MidY = BottomAnchorY - 30.f * S - (Rows.Num() - R - 0.5f) * RowH + Rise;
			SeekerInk::Wash(B, X - 40.f * S, MidY - RowH * 0.75f, Row.Width + 80.f * S, RowH * 1.5f,
				0.70f * Alpha, 0.18f, 0.18f);
			float CurX = X;
			for (int32 I = Row.First; I + 1 < End; ++I)
			{
				CurX += Widths[I] + DotGap;
				B.AddDiamond(FVector2D(CurX - DotGap * 0.5f, MidY), 1.8f * S, WithAlpha(P.HairlineHi, Alpha));
			}
			B.Flush(Text.Canvas);
			CurX = X;
			for (int32 I = Row.First; I < End; ++I)
			{
				Text.Draw(Segs[I].Label, CurX, MidY, Pt, WithAlpha(Segs[I].Col, Alpha),
					EWeight::Bold, 0.f, 0.5f, 0.25f * S, 0.80f);
				CurX += Widths[I] + DotGap;
			}
		}
	}

	/**
	 * Restrained right-aligned cards perched cleanly above the Combat Dock for:
	 * - Newly salvaged gear pieces & Mod Coils (with rarity accent, stats & [I] bag cue)
	 * - Weapon Mastery rank-ups & newly unlocked abilities
	 * Caps visible cards to 2 at once so the viewport stays serene at 720p and 1080p.
	 */
	/** Something cut from a machine: a valve wheel on its stem. */
	static void DrawPartGlyph(FTriBatch& B, const FVector2D& C, float R, float Alpha = 1.f)
	{
		const FPalette& P = Colors();
		const float Line = FMath::Max(1.2f, R * 0.17f);
		const FLinearColor Metal = WithAlpha(P.Copper, Alpha), Ink = WithAlpha(P.Ivory, Alpha);
		const FVector2D Hub = C + FVector2D(0, -0.18 * R);
		B.AddStroke(Hub, C + FVector2D(0, 0.95 * R), Line * 1.7f, Metal);
		B.AddStroke(C + FVector2D(-0.46 * R, 0.9 * R), C + FVector2D(0.46 * R, 0.9 * R), Line * 1.4f, Metal);
		for (int32 I = 0; I < 3; ++I)
		{
			const double Turn = UE_DOUBLE_PI * (I / 3.0 + 1.0 / 6.0);
			const FVector2D Out(FMath::Cos(Turn) * R * 0.66, FMath::Sin(Turn) * R * 0.66);
			B.AddStroke(Hub - Out, Hub + Out, Line * 0.8f, Ink);
		}
		B.AddArc(Hub, R * 0.68f, 0.f, 360.f, 24, Line * 1.3f, Metal);
		B.AddArc(Hub, R * 0.76f, 0.f, 360.f, 24, FMath::Max(1.f, Line * 0.45f), Ink);
		B.AddDiamond(Hub, R * 0.2f, WithAlpha(P.AmberBright, Alpha));
	}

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

			const FCalForgePart* Part = N.Part ? CalyxCommission::FindPart(N.Part) : nullptr;
			if (Part)
			{
				const FCalCommission* Order = CalyxCommission::Orders().FindByPredicate([&N](const FCalCommission& It) { return It.Part == N.Part; });
				Secondary = P.AmberBright;
				Header = TEXT("PART FOR NELL'S FORGE");
				Title = N.PartGain > 1 ? FString::Printf(TEXT("%d %s"), N.PartGain, Part->Plural) : FString(Part->Name);
				Sub = !Order ? FString::Printf(TEXT("You have %d"), N.PartHave)
					: N.PartHave >= Order->Count ? FString(TEXT("Enough to order a piece"))
					: FString::Printf(TEXT("%d of %d to order a piece"), N.PartHave, Order->Count);
			}
			else if (N.CraftSkill != INDEX_NONE)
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
				const FString Rolled = N.ItemLevel > 0 ? FString::Printf(TEXT(" \u00B7 Item level %d"), N.ItemLevel) : FString();
				Secondary = RarityRimColor(N.Rarity);
				Header = N.bForged ? (N.bIsCoil ? TEXT("FORGED MOD COIL") : TEXT("FORGED GEAR"))
					: (N.bIsCoil ? TEXT("SALVAGED MOD COIL") : TEXT("NEW SALVAGED GEAR"));
				Title = N.ItemTitle;

				const TCHAR* WeightStr = GearWeightLabel(Info.Weight);
				if (N.bIsCoil)
				{
					Sub = FString::Printf(TEXT("%s Coil \u00B7 [%.*s] Socket"), RarityLabel(N.Rarity), BagKey.Len(), BagKey.GetData());
				}
				else if (WeightStr[0] != TEXT('\0'))
				{
					Sub = FString::Printf(TEXT("%s %s %s%s \u00B7 [%.*s] Bag"), RarityLabel(N.Rarity), WeightStr, GearSlotLabel(Info.Slot), *Rolled, BagKey.Len(), BagKey.GetData());
				}
				else
				{
					Sub = FString::Printf(TEXT("%s %s%s \u00B7 [%.*s] Bag"), RarityLabel(N.Rarity), GearSlotLabel(Info.Slot), *Rolled, BagKey.Len(), BagKey.GetData());
				}
			}

			SeekerInk::Wash(B, X - 26.f * S, Y - 7.f * S, CardW + 50.f * S, CardH + 14.f * S, 0.62f * Alpha, 0.20f, 0.14f);
			SeekerInk::Underline(B, X + 8.f * S, Y + CardH - 0.5f * S, CardW * 0.72f, 1.5f * S, WithAlpha(Accent, Alpha));

			const float IconSize = 36.f * S;
			const float IconX = X + 8.f * S;
			const float IconY = Y + (CardH - IconSize) * 0.5f;
			const FVector2D IconC(IconX + IconSize * 0.5f, IconY + IconSize * 0.5f);
			if (Part) DrawPartGlyph(B, IconC, IconSize * 0.42f, Alpha);
			else if (N.CraftSkill != INDEX_NONE)
			{
				B.AddDiamondOutline(IconC, IconSize * 0.32f, FMath::Max(1.f, 1.4f * S), WithAlpha(Accent, Alpha));
				B.AddDiamond(IconC, IconSize * 0.15f, WithAlpha(P.Ivory, Alpha));
			}
			else if (N.bSkillUnlock)
			{
				if (N.UnlockedAction != ECalAction::None)
				{
					SeekerInk::Skill(B, N.UnlockedAction, IconC, IconSize * 0.46f, S, P.Ivory, Accent, Alpha);
				}
				else
				{
					SeekerInk::Weapon(B, N.MasteryWeapon, IconC, IconSize * 0.54f, S, P.Ivory, Accent, Alpha);
				}
			}
			else
			{
				DrawLootItemGlyph(B, N.Kind, IconC, IconSize * 0.44f, WithAlpha(P.Ivory, Alpha), WithAlpha(Accent, Alpha));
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
	// Return the height occupied so the reward strip can sit above both notices.
	static float DrawProfileFeedbackWhisper(FTriBatch& B, const FTextDrawer& Text,
		const FProfileHudState& PState, float ViewW, float BottomAnchorY, float S, float Now)
	{
		const float Age = Now - PState.FeedbackTime;
		const float Life = PState.FeedbackText.Len() > 45 ? 4.2f : 2.6f;
		if (PState.FeedbackText.IsEmpty() || PState.FeedbackTime < 0.f || Age < 0.f || Age > Life)
			return 0.f;
		const float Alpha = FMath::Min(Age / 0.14f, 1.f - FMath::SmoothStep(Life - 0.65f, Life, Age));
		const float Pt = FMath::Max(10.f, 12.8f * S);
		const float MaxW = ViewW * 0.48f;
		const float RowH = FMath::Max(23.f * S, 1.9f * Pt);
		const auto Lines = WrapJobText(Text, PState.FeedbackText, Pt, EWeight::Regular, MaxW);
		float Width = 0.f;
		for (const FString& Line : Lines)
			Width = FMath::Max(Width, float(Text.Measure(Line, Pt, EWeight::Regular).X));
		const float H = Lines.Num() * RowH;
		const float X = (ViewW - Width) * 0.5f;
		const float Y = BottomAnchorY - 30.f * S - H;
		SeekerInk::Wash(B, X - 42.f * S, Y - 9.f * S, Width + 84.f * S, H + 18.f * S, 0.74f * Alpha, 0.16f, 0.18f);
		B.AddDiamond(FVector2D(X - 10.f * S, Y + H * 0.5f), 2.8f * S, WithAlpha(Colors().AmberBright, Alpha));
		B.Flush(Text.Canvas);
		for (int32 I = 0; I < Lines.Num(); ++I)
		{
			Text.Draw(Lines[I], ViewW * 0.5f, Y + RowH * (I + 0.5f), Pt, WithAlpha(Colors().Ivory, Alpha),
				EWeight::Regular, 0.5f, 0.5f, 0.f, 0.85f);
		}
		return H + 8.f * S;
	}

	// ------------------------------------------------------------------ First-minute F1 hint & F1 Reference

	/**
	 * One small line that says where the controls are, then gets out of the way for good. It leaves after
	 * ProfileHintSec of play, or as soon as F1 is held. Hand it PState so that time in menus and character
	 * creation does not use the hint up. Without it the caller's InitialHelpAlpha decides.
	 */
	static constexpr float ProfileHintSec = 9.f;

	static void DrawProfileBottomControlsHint(FTriBatch& B, const FTextDrawer& Text, const FHudKeyLabels& /*Keys*/,
		float ViewW, float BottomAnchorY, float S, float FooterAlpha, float InitialHelpAlpha, bool bShowFullHelp,
		FProfileHudState* PState = nullptr)
	{
		if (PState && bShowFullHelp)
		{
			PState->bHelpSeen = true;
		}
		float Alpha = InitialHelpAlpha;
		if (PState)
		{
			Alpha = PState->bHelpSeen ? 0.f
				: FMath::SmoothStep(0.f, 0.6f, PState->PlayTime) * (1.f - FMath::SmoothStep(ProfileHintSec - 1.5f, ProfileHintSec, PState->PlayTime));
		}
		Alpha *= FooterAlpha;
		if (bShowFullHelp || Alpha <= 0.02f)
		{
			return;
		}

		const SeekerInk::FInkPalette& Ink = SeekerInk::Inks();
		const float Pt = FMath::Max(9.f, 10.6f * S);
		const float Gap = 6.f * S;
		const float KeyW = static_cast<float>(Text.Measure(TEXT("F1"), Pt, EWeight::Bold).X);
		const float WordW = static_cast<float>(Text.Measure(TEXT("Controls"), Pt, EWeight::Regular).X);
		const float X = (ViewW - KeyW - Gap - WordW) * 0.5f;
		const float MidY = BottomAnchorY - 9.f * S;
		SeekerInk::Wash(B, X - 26.f * S, MidY - 15.f * S, KeyW + Gap + WordW + 52.f * S, 30.f * S, 0.42f * Alpha, 0.34f, 0.34f);
		B.Flush(Text.Canvas);
		Text.Draw(TEXT("F1"), X, MidY, Pt, WithAlpha(Ink.GoldBright, Alpha), EWeight::Bold, 0.f, 0.5f, 0.f, 0.92f);
		Text.Draw(TEXT("Controls"), X + KeyW + Gap, MidY, Pt, WithAlpha(Ink.Bone, Alpha), EWeight::Regular, 0.f, 0.5f, 0.f, 0.92f);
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
			{ Keys.Get(ECalBind::Dodge),    TEXT("Dodge")  },
			{ Keys.Get(ECalBind::Slide),    TEXT("Slide (sprinting)") }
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

		SeekerInk::Sheet(B, X, Y, CardW, CardH, 0.90f * Alpha, 16.f * FS);
		SeekerInk::Underline(B, X + Pad, Y + Pad + HeaderH, CardW * 0.62f, 1.5f * FS, WithAlpha(P.Amber, Alpha));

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
			const FVector2D GlyphC(C.CX + 39.f * FS, C.CY + CellH * 0.5f);
			if (C.bUnlocked)
			{
				SeekerInk::Skill(B, C.Action, GlyphC, 13.f * FS, FS, C.bEmp ? P.AmberBright : P.Ivory, Accent, Alpha * (C.CdLeft > 0.05f ? 0.45f : 0.96f));
			}
			else
			{
				DrawPadlockGlyph(B, GlyphC, 9.5f * FS,
					WithAlpha(P.IvoryMuted, Alpha),
					WithAlpha(P.IvoryMuted, Alpha),
					WithAlpha(P.ScrimDark, Alpha));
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
