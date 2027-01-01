#include "CalyxProfilePanel.h"

#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxGear.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileTypes.h"
#include "CalyxWeaponData.h"
#include "CalyxWorld.h"
#include "HuntClientGroup.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Camera/CameraTypes.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/HitResult.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SViewport.h"
#include "Widgets/Text/STextBlock.h"

namespace CalyxProfileUI
{
	constexpr int32 OverlayZOrder = 25;
	constexpr int32 SlotCount = 20;
	constexpr int32 SlotCols = 5;
	constexpr int32 BagCols = 6;
	constexpr int32 MaxSocketActions = 6;
	constexpr int32 LookRowCount = 12; // 0=Preset, 1=Build, 2=Face, 3=Tone, 4=Style, 5=Hair, 6=Iris, 7=Freckles, 8=Mark, 9=Pigment, 10=Dye, 11=HideHelmet
	constexpr float DrawerWidth = 540.0f;
	constexpr float XpBarWidth = 486.0f;

	enum class ESheetTab : uint8
	{
		Gear = 0,
		Appearance = 1,
	};

	enum class EDraftKind : uint8
	{
		None = 0,
		EquipItem = 1,
		UnequipSlot = 2,
		Style = 3,
	};

	enum class ECamPreset : uint8
	{
		Full = 0,
		Torso = 1,
		Face = 2,
	};

	static FLinearColor SRGB(uint8 R, uint8 G, uint8 B, float A = 1.0f)
	{
		FLinearColor Color = FLinearColor::FromSRGBColor(FColor(R, G, B, 255));
		Color.A = A;
		return Color;
	}

	static FLinearColor FromHex(uint32 Hex, float A = 1.0f)
	{
		return SRGB(uint8((Hex >> 16) & 0xFF), uint8((Hex >> 8) & 0xFF), uint8(Hex & 0xFF), A);
	}

	static FLinearColor WithAlpha(const FLinearColor& Color, float AlphaScale)
	{
		return FLinearColor(Color.R, Color.G, Color.B, Color.A * AlphaScale);
	}

	static const TCHAR* SafeText(const TCHAR* Raw)
	{
		return Raw ? Raw : TEXT("");
	}

	// Grounded Calyx palette matching CalyxSocialPanel & HuntHUD.
	struct FPalette
	{
		FLinearColor Ivory        = SRGB(245, 240, 229, 1.00f);
		FLinearColor IvorySoft    = SRGB(228, 221, 207, 0.94f);
		FLinearColor IvoryMuted   = SRGB(202, 195, 181, 0.76f);
		FLinearColor Shadow       = SRGB(4, 9, 10, 0.88f);

		FLinearColor PineDeep     = SRGB(9, 17, 18, 0.94f);
		FLinearColor PineScrim    = SRGB(10, 19, 20, 0.84f);
		FLinearColor PineWell     = SRGB(7, 14, 15, 0.96f);
		FLinearColor PineCard     = SRGB(13, 24, 25, 0.88f);
		FLinearColor PineHover    = SRGB(20, 36, 37, 0.96f);
		FLinearColor PinePressed  = SRGB(11, 21, 22, 0.98f);

		FLinearColor Hairline     = SRGB(236, 228, 212, 0.22f);
		FLinearColor HairlineHi   = SRGB(236, 228, 212, 0.44f);

		// Draft / Preview / Burnished Brass
		FLinearColor Brass        = SRGB(222, 168, 86, 1.00f);
		FLinearColor BrassSoft    = SRGB(222, 168, 86, 0.45f);
		FLinearColor BrassBright  = SRGB(248, 220, 148, 1.00f);
		FLinearColor DraftFill    = SRGB(38, 30, 16, 0.94f);

		// Saved / Equipped / Verdigris Teal
		FLinearColor TealDeep     = SRGB(20, 62, 58, 0.92f);
		FLinearColor Teal         = SRGB(68, 172, 160, 1.00f);
		FLinearColor TealSoft     = SRGB(68, 172, 160, 0.42f);
		FLinearColor TealBright   = SRGB(148, 234, 222, 1.00f);
		FLinearColor SavedFill    = SRGB(12, 32, 31, 0.92f);

		// Error / Unmet / Terracotta Ember
		FLinearColor Ember        = SRGB(220, 96, 70, 1.00f);
		FLinearColor EmberSoft    = SRGB(220, 96, 70, 0.48f);
		FLinearColor EmberBright  = SRGB(248, 158, 128, 1.00f);
		FLinearColor EmberFill    = SRGB(44, 18, 16, 0.94f);

		// Rarity tints
		FLinearColor RarityCommon = SRGB(210, 204, 190, 0.90f);
		FLinearColor RarityRare   = SRGB(98, 196, 224, 1.00f);
		FLinearColor RarityEpic   = SRGB(214, 146, 238, 1.00f);
	};

	// Tables aligned with SeekerKin.cpp & SeekerAppearanceComponent.cpp.
	struct FSwatchOption
	{
		const TCHAR* Name;
		uint32 Hex;
	};

	static const TCHAR* const BuildNames[] = { TEXT("Lean"), TEXT("Balanced"), TEXT("Broad") };
	static const TCHAR* const FaceNames[] = { TEXT("Broad"), TEXT("Long"), TEXT("Square"), TEXT("Almond"), TEXT("Heart") };
	static const FSwatchOption ToneOptions[] =
	{
		{ TEXT("Fair"),   0xC48F73 },
		{ TEXT("Warm"),   0xC38C6C },
		{ TEXT("Sand"),   0xB27C5B },
		{ TEXT("Ochre"),  0xA9714F },
		{ TEXT("Bronze"), 0x8C5A3B },
		{ TEXT("Umber"),  0x6B4330 },
		{ TEXT("Deep"),   0x4E3024 },
	};
	static const TCHAR* const StyleNames[] = { TEXT("Knot"), TEXT("Crop"), TEXT("Puff"), TEXT("Coil"), TEXT("Plait") };
	static const FSwatchOption HairOptions[] =
	{
		{ TEXT("Black"),    0x1D1817 },
		{ TEXT("Umber"),    0x45332A },
		{ TEXT("Chestnut"), 0x5C3B2B },
		{ TEXT("Auburn"),   0x77432B },
		{ TEXT("Copper"),   0x9C5B31 },
		{ TEXT("Honey"),    0x9C7042 },
		{ TEXT("Flax"),     0xB89A68 },
		{ TEXT("Ash"),      0x85705A },
		{ TEXT("Silver"),   0xA3A09A },
	};
	static const FSwatchOption IrisOptions[] =
	{
		{ TEXT("Dark"),  0x3D2518 },
		{ TEXT("Hazel"), 0x6F4A28 },
		{ TEXT("Amber"), 0xB87328 },
		{ TEXT("Green"), 0x4E7D44 },
		{ TEXT("Blue"),  0x4A7E99 },
		{ TEXT("Grey"),  0x7A878C },
	};
	static const TCHAR* const FreckleNames[] = { TEXT("None"), TEXT("Light"), TEXT("Full") };
	static const TCHAR* const MarkNames[] = { TEXT("Bare"), TEXT("Tears"), TEXT("Chin"), TEXT("Cheek"), TEXT("Scar") };
	static const FSwatchOption PigmentOptions[] =
	{
		{ TEXT("Bone"),   0xD2C3A2 },
		{ TEXT("Ochre"),  0xB0743A },
		{ TEXT("Petrol"), 0x3F5F66 },
		{ TEXT("Rust"),   0x8A3F2C },
	};
	static const FSwatchOption DyeOptions[] =
	{
		{ TEXT("Oxblood"),  0x702E26 },
		{ TEXT("Indigo"),   0x263B66 },
		{ TEXT("Moss"),     0x4C5730 },
		{ TEXT("Undyed"),   0x978A70 },
		{ TEXT("Ochre"),    0x8E6328 },
		{ TEXT("Plum"),     0x523558 },
		{ TEXT("Petrol"),   0x205659 },
		{ TEXT("Charcoal"), 0x323135 },
	};

	struct FKinPreset
	{
		const TCHAR* Name;
		uint8 Build, Face, Tone, Style, Hair, Iris, Freckles, Mark, Pigment, Dye;
	};

	// Curated presets derived directly from SeekerKinTable::People (19 kin) + default Seeker.
	static const FKinPreset KinPresets[] =
	{
		{ TEXT("Sunreach"),   1, 3, 2, 4, 3, 1, 1, 3, 0, 0 },
		{ TEXT("Indigo"),     2, 0, 5, 2, 0, 0, 0, 2, 0, 1 },
		{ TEXT("Reedwalker"), 0, 1, 0, 4, 4, 3, 2, 0, 3, 2 },
		{ TEXT("Creekstone"), 1, 3, 3, 3, 0, 0, 0, 2, 2, 3 },
		{ TEXT("Foundry"),    2, 2, 6, 1, 8, 0, 0, 3, 0, 4 },
		{ TEXT("Briar"),      0, 4, 4, 0, 3, 2, 1, 1, 1, 5 },
		{ TEXT("Ashveil"),    2, 0, 1, 1, 6, 4, 1, 4, 0, 6 },
		{ TEXT("Silverloom"), 0, 1, 3, 0, 8, 3, 0, 1, 3, 7 },
		{ TEXT("Ember"),      1, 3, 5, 2, 1, 2, 0, 3, 1, 0 },
		{ TEXT("Vanguard"),   2, 2, 2, 1, 2, 1, 0, 0, 0, 1 },
		{ TEXT("Tallow"),     0, 4, 6, 3, 0, 1, 0, 1, 0, 2 },
		{ TEXT("Quarry"),     1, 1, 4, 1, 0, 0, 0, 2, 0, 3 },
		{ TEXT("Saffron"),    0, 0, 0, 4, 3, 4, 2, 3, 2, 4 },
		{ TEXT("Thistle"),    1, 3, 1, 0, 7, 1, 1, 1, 3, 5 },
		{ TEXT("Silt"),       2, 2, 5, 4, 0, 2, 0, 2, 1, 6 },
		{ TEXT("Flint"),      1, 4, 2, 3, 1, 1, 0, 4, 0, 7 },
		{ TEXT("Cinder"),     2, 1, 6, 2, 1, 0, 0, 1, 1, 0 },
		{ TEXT("Warden"),     2, 0, 3, 1, 2, 0, 0, 0, 0, 1 },
		{ TEXT("Mire"),       0, 4, 0, 3, 6, 5, 2, 3, 3, 2 },
		{ TEXT("Relay"),      1, 2, 4, 0, 8, 5, 0, 4, 0, 3 },
	};
	constexpr int32 QuickPresetCount = 6;

	static FCalLook LookFromPreset(int32 Index, bool bKeepHideHelmet = false, bool bPrevHideHelmet = false)
	{
		const FKinPreset& Preset = KinPresets[FMath::Clamp(Index, 0, int32(UE_ARRAY_COUNT(KinPresets)) - 1)];
		FCalLook Look;
		Look.Build = Preset.Build;
		Look.Face = Preset.Face;
		Look.Tone = Preset.Tone;
		Look.Style = Preset.Style;
		Look.Hair = Preset.Hair;
		Look.Iris = Preset.Iris;
		Look.Freckles = Preset.Freckles;
		Look.Mark = Preset.Mark;
		Look.Pigment = Preset.Pigment;
		Look.Dye = Preset.Dye;
		Look.bHideHelmet = bKeepHideHelmet ? bPrevHideHelmet : false;
		return Look;
	}

	static uint8 WrapOption(uint8 Value, int32 Delta, int32 Count)
	{
		const int32 Next = (int32(Value) + Delta) % Count;
		return uint8(Next < 0 ? Next + Count : Next);
	}

	static const TCHAR* SlotLabel(ECalSlot Slot)
	{
		switch (Slot)
		{
		case ECalSlot::Spear:  return TEXT("SPEAR");
		case ECalSlot::Bow:    return TEXT("BOW");
		case ECalSlot::Head:   return TEXT("HEAD");
		case ECalSlot::Chest:  return TEXT("CHEST");
		case ECalSlot::Gloves: return TEXT("GLOVES");
		case ECalSlot::Legs:   return TEXT("LEGS");
		case ECalSlot::Back:   return TEXT("BACK");
		default:               return TEXT("ITEM");
		}
	}

	static const TCHAR* SlotTagShort(ECalItem Kind, ECalSlot Slot)
	{
		if (CalyxGear::IsCoil(Kind)) return TEXT("COIL");
		if (Kind == ECalItem::HealingSalve) return TEXT("USE");
		switch (Slot)
		{
		case ECalSlot::Spear:  return TEXT("SPR");
		case ECalSlot::Bow:    return TEXT("BOW");
		case ECalSlot::Head:   return TEXT("HEAD");
		case ECalSlot::Chest:  return TEXT("CHST");
		case ECalSlot::Gloves: return TEXT("GLOV");
		case ECalSlot::Legs:   return TEXT("LEGS");
		case ECalSlot::Back:   return TEXT("BACK");
		default:               return TEXT("ITEM");
		}
	}

	static const TCHAR* WeightName(ECalWeight Weight)
	{
		switch (Weight)
		{
		case ECalWeight::Light:  return TEXT("Light");
		case ECalWeight::Medium: return TEXT("Medium");
		case ECalWeight::Heavy:  return TEXT("Heavy");
		default:                 return TEXT("");
		}
	}

	static const TCHAR* WeightLetter(ECalWeight Weight)
	{
		switch (Weight)
		{
		case ECalWeight::Light:  return TEXT("L");
		case ECalWeight::Medium: return TEXT("M");
		case ECalWeight::Heavy:  return TEXT("H");
		default:                 return TEXT("");
		}
	}

	static const TCHAR* RarityName(ECalRarity Rarity)
	{
		switch (Rarity)
		{
		case ECalRarity::Rare: return TEXT("Rare");
		case ECalRarity::Epic: return TEXT("Epic");
		default:               return TEXT("Common");
		}
	}

	static FLinearColor RarityColor(const FPalette& P, ECalRarity Rarity)
	{
		switch (Rarity)
		{
		case ECalRarity::Rare: return P.RarityRare;
		case ECalRarity::Epic: return P.RarityEpic;
		default:               return P.RarityCommon;
		}
	}

	static FString ShortItemLabel(ECalItem Kind)
	{
		switch (Kind)
		{
		case ECalItem::ArcSpear:       return TEXT("Arc-Spear");
		case ECalItem::HunterBow:      return TEXT("Hunter Bow");
		case ECalItem::ReedCrown:      return TEXT("Reed Crown");
		case ECalItem::ForgeVisor:     return TEXT("Forge Visor");
		case ECalItem::WeaverCoat:     return TEXT("Weaver Coat");
		case ECalItem::FoundryCuirass: return TEXT("Cuirass");
		case ECalItem::CopperGuards:   return TEXT("Copper Grd");
		case ECalItem::BullGauntlets:  return TEXT("Bull Gaunt");
		case ECalItem::ReedGaiters:    return TEXT("Gaiters");
		case ECalItem::FurnaceGreaves: return TEXT("Greaves");
		case ECalItem::ReedCharm:      return TEXT("Reed Charm");
		case ECalItem::HoundMantle:    return TEXT("Hound Mntl");
		case ECalItem::FocusCoil:      return TEXT("Focus Coil");
		case ECalItem::FrostCoil:      return TEXT("Frost Coil");
		case ECalItem::TearCoil:       return TEXT("Tear Coil");
		case ECalItem::MendingCoil:    return TEXT("Mend Coil");
		case ECalItem::HealingSalve:   return TEXT("Salve");
		default:                       return FString(SafeText(CalyxGear::Info(Kind).Name));
		}
	}

	static FString SocketPipsText(int32 Filled, int32 Total)
	{
		FString Out;
		for (int32 i = 0; i < Total; ++i)
		{
			Out += (i < Filled) ? TEXT("\u25CF") : TEXT("\u25CB");
		}
		return Out;
	}

	static FString FormatIntDelta(const TCHAR* Label, int32 Base, int32 Draft)
	{
		const int32 Diff = Draft - Base;
		if (Diff == 0) return FString();
		return FString::Printf(TEXT("%s %d \u2192 %d (%+d)"), Label, Base, Draft, Diff);
	}

	static FString FormatPctDelta(const TCHAR* Label, float Base, float Draft)
	{
		const int32 BasePct = FMath::RoundToInt(Base * 100.0f);
		const int32 DraftPct = FMath::RoundToInt(Draft * 100.0f);
		const int32 Diff = DraftPct - BasePct;
		if (Diff == 0) return FString();
		return FString::Printf(TEXT("%s %d%% \u2192 %d%% (%+d%%)"), Label, BasePct, DraftPct, Diff);
	}

	static FString BuildStatComparisonSummary(const FCalGearStats& Saved, const FCalGearStats& Draft)
	{
		TArray<FString> Parts;
		auto Add = [&Parts](FString S) { if (!S.IsEmpty()) Parts.Add(MoveTemp(S)); };
		Add(FormatIntDelta(TEXT("Armor"), Saved.Armor, Draft.Armor));
		Add(FormatIntDelta(TEXT("Power"), Saved.Power, Draft.Power));
		Add(FormatPctDelta(TEXT("Hit"), Saved.HitScale, Draft.HitScale));
		Add(FormatPctDelta(TEXT("Weak"), Saved.WeakScale, Draft.WeakScale));
		Add(FormatPctDelta(TEXT("Tear"), Saved.TearScale, Draft.TearScale));
		Add(FormatPctDelta(TEXT("Frost"), Saved.FrostScale, Draft.FrostScale));
		Add(FormatPctDelta(TEXT("Taken"), Saved.DamageTaken, Draft.DamageTaken));
		Add(FormatPctDelta(TEXT("Heal"), Saved.HealingScale, Draft.HealingScale));
		Add(FormatPctDelta(TEXT("Regen"), Saved.RegenScale, Draft.RegenScale));
		Add(FormatPctDelta(TEXT("CD"), Saved.CooldownScale, Draft.CooldownScale));
		Add(FormatPctDelta(TEXT("Threat"), Saved.ThreatScale, Draft.ThreatScale));
		return Parts.Num() > 0 ? FString::Join(Parts, TEXT("  \u00B7  ")) : TEXT("No stat change");
	}

	static FString BuildDerivedStatsLine(const FCalGearStats& S)
	{
		TArray<FString> Parts;
		Parts.Add(FString::Printf(TEXT("ARMOR %d"), S.Armor));
		Parts.Add(FString::Printf(TEXT("POWER %d"), S.Power));
		Parts.Add(FString::Printf(TEXT("TAKEN %d%%"), FMath::RoundToInt(S.DamageTaken * 100.0f)));
		Parts.Add(FString::Printf(TEXT("WEAK %d%%"), FMath::RoundToInt(S.WeakScale * 100.0f)));
		Parts.Add(FString::Printf(TEXT("TEAR %d%%"), FMath::RoundToInt(S.TearScale * 100.0f)));
		Parts.Add(FString::Printf(TEXT("CD %d%%"), FMath::RoundToInt(S.CooldownScale * 100.0f)));
		if (FMath::Abs(S.HitScale - 1.0f) > 0.005f) Parts.Add(FString::Printf(TEXT("HIT %d%%"), FMath::RoundToInt(S.HitScale * 100.0f)));
		if (FMath::Abs(S.FrostScale - 1.0f) > 0.005f) Parts.Add(FString::Printf(TEXT("FROST %d%%"), FMath::RoundToInt(S.FrostScale * 100.0f)));
		if (FMath::Abs(S.HealingScale - 1.0f) > 0.005f) Parts.Add(FString::Printf(TEXT("HEAL %d%%"), FMath::RoundToInt(S.HealingScale * 100.0f)));
		if (FMath::Abs(S.RegenScale - 1.0f) > 0.005f) Parts.Add(FString::Printf(TEXT("REGEN %d%%"), FMath::RoundToInt(S.RegenScale * 100.0f)));
		if (FMath::Abs(S.ThreatScale - 1.0f) > 0.005f) Parts.Add(FString::Printf(TEXT("THREAT %d%%"), FMath::RoundToInt(S.ThreatScale * 100.0f)));
		return FString::Join(Parts, TEXT("  \u00B7  "));
	}

	static FString BuildWeaponSkillsLine(const UCalyxProfileComponent& Profile, bool bBow, int32 WeaponXP)
	{
		TArray<FString> Skills;
		Skills.Reserve(4);
		for (int32 Slot = 0; Slot < 4; ++Slot)
		{
			const ECalAction Act = CalyxWeapons::Skill(bBow, Slot);
			const TCHAR* Name = SafeText(CalyxWeapons::Get(Act).Name);
			const bool bUnlocked = Profile.AllowsSkill(bBow, Slot) || CalyxGear::SkillUnlocked(WeaponXP, Slot);
			Skills.Add(FString::Printf(TEXT("[%d] %s %s"), Slot + 1, bUnlocked ? TEXT("\u25CF") : TEXT("\u25CB"), Name));
		}
		return FString::Join(Skills, TEXT("  \u00B7  "));
	}

	static FCalOutfit ApplySlotDesignOverride(const FCalOutfit& Base, ECalSlot Slot, uint8 Design)
	{
		FCalOutfit Out = Base;
		Out.bActive = true;
		switch (Slot)
		{
		case ECalSlot::Head:   Out.Head = Design; break;
		case ECalSlot::Chest:  Out.Chest = Design; break;
		case ECalSlot::Gloves: Out.Gloves = Design; break;
		case ECalSlot::Legs:   Out.Legs = Design; break;
		case ECalSlot::Back:   Out.Back = Design; break;
		default: break;
		}
		return Out;
	}

	struct FUiSyncKey
	{
		bool bValid = false;
		ECalProfileStep Step = ECalProfileStep::Guest;
		int32 LocalSlot = 0;
		int32 Revision = -1;
		int32 ItemCount = 0;
		int32 XP = 0;
		int32 SpearXP = 0;
		int32 BowXP = 0;
		int32 Shards = 0;
		int32 Salvage = 0;
		FCalLook SavedLook;
		FCalOutfit WornOutfit;
		FString SavedName;
		FString ServerNotice;
		FString LocalNotice;
		bool bLocalNoticeError = false;
		bool bBusy = false;
		bool bAtCamp = false;
		bool bUsingBow = false;
		bool bSheetOpen = false;
		ESheetTab ActiveTab = ESheetTab::Gear;
		bool bPreviewActive = false;
		EDraftKind DraftKind = EDraftKind::None;
		FGuid SelectedItemId;
		ECalSlot SelectedEquipSlot = ECalSlot::None;
		FGuid DraftItemId;
		ECalSlot DraftSlot = ECalSlot::None;
		int32 KeyboardGridIndex = 0;
		int32 SelectedChooseSlot = 1;
		FString CreateDraftName;
		FCalLook CreateDraftLook;
		int32 CreatePresetIndex = 0;
		int32 CreateFocusedRow = 0;
		FCalLook DraftStyle;
		int32 StylePresetIndex = 0;
		int32 StyleFocusedRow = 0;
		bool bSignOutConfirm = false;
		ECamPreset CamPreset = ECamPreset::Full;

		bool operator==(const FUiSyncKey&) const = default;
	};

	struct FProfileStyle
	{
		FPalette Colors;

		FSlateNoResource NoBrush;
		FSlateRoundedBoxBrush DrawerBrush;
		FSlateRoundedBoxBrush PillSavedBrush;
		FSlateRoundedBoxBrush PillDraftBrush;
		FSlateRoundedBoxBrush CameraBarBrush;
		FSlateRoundedBoxBrush WellBrush;
		FSlateRoundedBoxBrush CardBrush;
		FSlateRoundedBoxBrush CardSavedBrush;
		FSlateRoundedBoxBrush CardDraftBrush;
		FSlateRoundedBoxBrush RowFocusBrush;
		FSlateRoundedBoxBrush NoticeInfoBrush;
		FSlateRoundedBoxBrush NoticeDraftBrush;
		FSlateRoundedBoxBrush NoticeErrorBrush;
		FSlateRoundedBoxBrush BadgeLocalBrush;
		FSlateRoundedBoxBrush BadgeDraftBrush;
		FSlateRoundedBoxBrush BadgeSavedBrush;
		FSlateRoundedBoxBrush SwatchFrameBrush;
		FSlateRoundedBoxBrush SwatchActiveFrameBrush;

		FSlateColorBrush BrassRuleBrush;
		FSlateColorBrush TealRuleBrush;
		FSlateColorBrush EmberRuleBrush;
		FSlateColorBrush HairlineRuleBrush;
		FSlateColorBrush BarTrackBrush;
		FSlateColorBrush BarFillTealBrush;
		FSlateColorBrush WhiteBrush;

		FButtonStyle SubtleButtonStyle;
		FButtonStyle BrassButtonStyle;
		FButtonStyle TealButtonStyle;
		FButtonStyle EmberButtonStyle;
		FButtonStyle TabActiveButtonStyle;
		FButtonStyle TabIdleButtonStyle;
		FButtonStyle SlotButtonStyle;
		FButtonStyle SlotSelectedButtonStyle;
		FButtonStyle CellButtonStyle;
		FButtonStyle CellSelectedButtonStyle;
		FButtonStyle CellDraftButtonStyle;
		FButtonStyle CellSavedButtonStyle;
		FButtonStyle StepButtonStyle;
		FButtonStyle SwatchButtonStyle;

		FEditableTextBoxStyle InputStyle;
		FScrollBoxStyle ScrollBoxStyle;
		FScrollBarStyle ScrollBarStyle;

		FSlateFontInfo FontHero;
		FSlateFontInfo FontTitle;
		FSlateFontInfo FontSection;
		FSlateFontInfo FontBody;
		FSlateFontInfo FontBodyBold;
		FSlateFontInfo FontSmall;
		FSlateFontInfo FontSmallBold;
		FSlateFontInfo FontLabel;
		FSlateFontInfo FontMicro;

		FProfileStyle()
			: DrawerBrush(Colors.PineDeep, 3.0f, Colors.Hairline, 1.0f)
			, PillSavedBrush(Colors.PineScrim, 3.0f, Colors.TealSoft, 1.0f)
			, PillDraftBrush(Colors.DraftFill, 3.0f, Colors.Brass, 1.25f)
			, CameraBarBrush(Colors.PineScrim, 3.0f, Colors.Hairline, 1.0f)
			, WellBrush(Colors.PineWell, 2.5f, Colors.Hairline, 1.0f)
			, CardBrush(Colors.PineCard, 2.5f, WithAlpha(Colors.Hairline, 0.75f), 1.0f)
			, CardSavedBrush(Colors.SavedFill, 2.5f, Colors.TealSoft, 1.0f)
			, CardDraftBrush(Colors.DraftFill, 2.5f, Colors.Brass, 1.2f)
			, RowFocusBrush(SRGB(20, 36, 37, 0.86f), 2.0f, Colors.BrassSoft, 1.0f)
			, NoticeInfoBrush(SRGB(13, 32, 33, 0.94f), 2.5f, Colors.TealSoft, 1.0f)
			, NoticeDraftBrush(Colors.DraftFill, 2.5f, Colors.BrassSoft, 1.0f)
			, NoticeErrorBrush(Colors.EmberFill, 2.5f, Colors.EmberSoft, 1.0f)
			, BadgeLocalBrush(SRGB(16, 46, 44, 0.90f), 2.0f, Colors.TealSoft, 1.0f)
			, BadgeDraftBrush(SRGB(52, 38, 16, 0.94f), 2.0f, Colors.Brass, 1.0f)
			, BadgeSavedBrush(SRGB(14, 48, 44, 0.92f), 2.0f, Colors.TealSoft, 1.0f)
			, SwatchFrameBrush(FLinearColor::Transparent, 2.0f, Colors.HairlineHi, 1.0f)
			, SwatchActiveFrameBrush(FLinearColor::Transparent, 2.0f, Colors.BrassBright, 1.5f)
			, BrassRuleBrush(Colors.Brass)
			, TealRuleBrush(Colors.Teal)
			, EmberRuleBrush(Colors.Ember)
			, HairlineRuleBrush(Colors.Hairline)
			, BarTrackBrush(SRGB(6, 12, 13, 0.95f))
			, BarFillTealBrush(Colors.Teal)
			, WhiteBrush(FLinearColor::White)
			, FontHero(FCoreStyle::GetDefaultFontStyle("Bold", 13))
			, FontTitle(FCoreStyle::GetDefaultFontStyle("Bold", 10.5f))
			, FontSection(FCoreStyle::GetDefaultFontStyle("Bold", 8.5f))
			, FontBody(FCoreStyle::GetDefaultFontStyle("Regular", 9.2f))
			, FontBodyBold(FCoreStyle::GetDefaultFontStyle("Bold", 9.2f))
			, FontSmall(FCoreStyle::GetDefaultFontStyle("Regular", 8.4f))
			, FontSmallBold(FCoreStyle::GetDefaultFontStyle("Bold", 8.4f))
			, FontLabel(FCoreStyle::GetDefaultFontStyle("Bold", 7.8f))
			, FontMicro(FCoreStyle::GetDefaultFontStyle("Regular", 7.4f))
		{
			auto MakeBtn = [this](
				const FLinearColor& Fill,
				const FLinearColor& HoverFill,
				const FLinearColor& Outline,
				const FLinearColor& HoverOutline,
				const FMargin& Pad,
				float Radius = 2.5f,
				float OutlineW = 1.0f)
			{
				FButtonStyle S;
				S.SetNormal(FSlateRoundedBoxBrush(Fill, Radius, Outline, OutlineW));
				S.SetHovered(FSlateRoundedBoxBrush(HoverFill, Radius, HoverOutline, OutlineW));
				S.SetPressed(FSlateRoundedBoxBrush(Colors.PinePressed, Radius, HoverOutline, OutlineW));
				S.SetDisabled(FSlateRoundedBoxBrush(WithAlpha(Colors.PineWell, 0.50f), Radius, WithAlpha(Colors.Hairline, 0.30f), 1.0f));
				S.SetNormalPadding(Pad);
				S.SetPressedPadding(FMargin(Pad.Left, Pad.Top + 0.5f, Pad.Right, FMath::Max(0.0f, Pad.Bottom - 0.5f)));
				return S;
			};

			const FMargin StdPad(8.0f, 4.0f);
			const FMargin CompactPad(6.0f, 2.5f);

			SubtleButtonStyle       = MakeBtn(Colors.PineWell, Colors.PineHover, Colors.Hairline, Colors.HairlineHi, StdPad);
			BrassButtonStyle        = MakeBtn(SRGB(40, 32, 18, 0.94f), SRGB(56, 44, 24, 0.98f), Colors.BrassSoft, Colors.Brass, StdPad);
			TealButtonStyle         = MakeBtn(SRGB(16, 56, 52, 0.94f), SRGB(22, 76, 70, 0.98f), Colors.TealSoft, Colors.Teal, StdPad);
			EmberButtonStyle        = MakeBtn(SRGB(48, 20, 18, 0.92f), SRGB(68, 28, 24, 0.98f), Colors.EmberSoft, Colors.Ember, StdPad);
			TabActiveButtonStyle    = MakeBtn(SRGB(18, 52, 49, 0.96f), SRGB(22, 64, 60, 0.98f), Colors.Teal, Colors.TealBright, FMargin(10.0f, 4.0f), 2.5f, 1.15f);
			TabIdleButtonStyle      = MakeBtn(Colors.PineWell, Colors.PineHover, Colors.Hairline, Colors.HairlineHi, FMargin(10.0f, 4.0f));
			SlotButtonStyle         = MakeBtn(Colors.PineCard, Colors.PineHover, WithAlpha(Colors.Hairline, 0.65f), Colors.BrassSoft, FMargin(6.0f, 8.0f));
			SlotSelectedButtonStyle = MakeBtn(Colors.SavedFill, SRGB(18, 50, 48, 0.96f), Colors.Teal, Colors.TealBright, FMargin(6.0f, 8.0f), 2.5f, 1.35f);
			CellButtonStyle         = MakeBtn(Colors.PineWell, Colors.PineHover, WithAlpha(Colors.Hairline, 0.50f), Colors.HairlineHi, FMargin(4.0f, 3.0f), 2.0f);
			CellSelectedButtonStyle = MakeBtn(SRGB(18, 36, 37, 0.96f), SRGB(24, 46, 47, 0.98f), Colors.IvorySoft, Colors.Ivory, FMargin(4.0f, 3.0f), 2.0f, 1.35f);
			CellDraftButtonStyle    = MakeBtn(Colors.DraftFill, SRGB(52, 40, 20, 0.98f), Colors.Brass, Colors.BrassBright, FMargin(4.0f, 3.0f), 2.0f, 1.35f);
			CellSavedButtonStyle    = MakeBtn(Colors.SavedFill, SRGB(18, 46, 44, 0.96f), Colors.TealSoft, Colors.Teal, FMargin(4.0f, 3.0f), 2.0f, 1.15f);
			StepButtonStyle         = MakeBtn(Colors.PineWell, Colors.PineHover, Colors.Hairline, Colors.Brass, CompactPad, 2.0f);
			SwatchButtonStyle       = MakeBtn(FLinearColor::Transparent, WithAlpha(Colors.Ivory, 0.14f), FLinearColor::Transparent, Colors.Ivory, FMargin(1.0f), 2.0f);

			FTextBlockStyle InputTextStyle = FTextBlockStyle::GetDefault();
			InputTextStyle
				.SetFont(FontBodyBold)
				.SetColorAndOpacity(Colors.Ivory)
				.SetSelectedBackgroundColor(Colors.TealDeep);

			InputStyle = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
			InputStyle
				.SetBackgroundImageNormal(FSlateRoundedBoxBrush(Colors.PineWell, 2.5f, Colors.HairlineHi, 1.0f))
				.SetBackgroundImageHovered(FSlateRoundedBoxBrush(Colors.PineWell, 2.5f, Colors.BrassSoft, 1.0f))
				.SetBackgroundImageFocused(FSlateRoundedBoxBrush(Colors.PineWell, 2.5f, Colors.Teal, 1.35f))
				.SetBackgroundImageReadOnly(FSlateRoundedBoxBrush(Colors.PineDeep, 2.5f, Colors.Hairline, 1.0f))
				.SetBackgroundColor(FLinearColor::White)
				.SetForegroundColor(Colors.Ivory)
				.SetFocusedForegroundColor(Colors.Ivory)
				.SetReadOnlyForegroundColor(Colors.IvoryMuted)
				.SetPadding(FMargin(9.0f, 5.0f))
				.SetTextStyle(InputTextStyle);

			ScrollBoxStyle = FScrollBoxStyle::GetDefault();
			ScrollBoxStyle
				.SetTopShadowBrush(NoBrush)
				.SetBottomShadowBrush(NoBrush)
				.SetLeftShadowBrush(NoBrush)
				.SetRightShadowBrush(NoBrush);

			ScrollBarStyle = FScrollBarStyle::GetDefault();
			ScrollBarStyle
				.SetHorizontalBackgroundImage(NoBrush)
				.SetVerticalBackgroundImage(FSlateRoundedBoxBrush(SRGB(7, 14, 15, 0.55f), 2.0f))
				.SetVerticalTopSlotImage(NoBrush)
				.SetVerticalBottomSlotImage(NoBrush)
				.SetHorizontalTopSlotImage(NoBrush)
				.SetHorizontalBottomSlotImage(NoBrush)
				.SetNormalThumbImage(FSlateRoundedBoxBrush(WithAlpha(Colors.Brass, 0.45f), 2.0f))
				.SetHoveredThumbImage(FSlateRoundedBoxBrush(WithAlpha(Colors.Brass, 0.75f), 2.0f))
				.SetDraggedThumbImage(FSlateRoundedBoxBrush(Colors.Brass, 2.0f));
		}
	};
}

class SCalyxProfileOverlay;

// ------------------------------------------------------------------ Private Presenter Implementation

struct FCalyxProfilePanel::FImpl
{
	TWeakObjectPtr<ACalyxController> OwnerController;
	TWeakObjectPtr<UGameViewportClient> AttachedViewport;
	TSharedPtr<SCalyxProfileOverlay> OverlayWidget;

	bool bInitialized = false;
	bool bSheetOpen = false;
	bool bCursorOwned = false;
	bool bCursorWasFreeBeforeOpen = false;
	bool bSignOutConfirm = false;
	double SignOutConfirmUntil = 0.0;
	uint64 LastConsumedFrame = 0;

	// Choose state
	int32 SelectedChooseSlot = 1;
	int32 LastClickedSlot = 0;
	double LastSlotClickTime = -10.0;

	// Create form state (preserved across server errors such as name taken)
	int32 CreateFormSlot = 0;
	FString CreateDraftName;
	FCalLook CreateDraftLook;
	int32 CreatePresetIndex = 0;
	int32 CreateFocusedRow = 0;

	// Playing Gear & Bag state
	CalyxProfileUI::ESheetTab ActiveTab = CalyxProfileUI::ESheetTab::Gear;
	FGuid SelectedItemId;
	ECalSlot SelectedEquipSlot = ECalSlot::None;
	int32 KeyboardGridIndex = 0; // 0..6 = equipped slots, 7..30 = 24 bag slots

	// Playing Draft Preview state
	CalyxProfileUI::EDraftKind DraftKind = CalyxProfileUI::EDraftKind::None;
	FGuid DraftItemId;
	ECalSlot DraftSlot = ECalSlot::None;
	FCalLook DraftStyle;
	int32 StylePresetIndex = 0;
	int32 StyleFocusedRow = 0;
	bool bPreviewActive = false;

	// Pending commit tracking for automatic EndPreview on confirm/failure
	bool bWasBusy = false;
	ECalProfileStep LastStep = ECalProfileStep::Guest;

	// Local notice for client-side feedback
	FString LocalNotice;
	bool bLocalNoticeError = false;

	// Preview camera state (never moves the pawn)
	float OrbitYaw = 18.0f;
	float OrbitPitch = 4.0f;
	float ZoomTarget = 0.0f; // 0 = Full, 0.5 = Torso, 1.0 = Face
	float ZoomCurrent = 0.0f;
	CalyxProfileUI::ECamPreset CamPreset = CalyxProfileUI::ECamPreset::Full;

	// Helpers
	bool ShouldEnableForController(const ACalyxController& PC) const;
	bool TryAttachOverlay(ACalyxController& PC);
	ACalyxCharacter* ResolveCharacter(const ACalyxController& PC) const;
	UCalyxProfileComponent* ResolveProfile(const ACalyxController& PC) const;
	bool IsExternalSlateFocusBlocking() const;
	int32 ResolveSlateUserIndex(const ACalyxController& PC) const;
	float ComputePanelScale(const ACalyxController& PC) const;

	void AcquireCursor(ACalyxController& PC);
	void ReleaseCursor(ACalyxController& PC, bool bForceLockGame = false);
	void ReturnFocusToGameViewport(ACalyxController& PC);
	void MarkInputConsumedThisFrame();

	bool IsPreGamePhase(ECalProfileStep Step) const;
	bool WantsPreviewCamera(const UCalyxProfileComponent* Profile) const;
	bool IsOpenInternal() const;

	void OpenSheet(ACalyxController& PC, CalyxProfileUI::ESheetTab Tab, bool bFocusBag);
	void CloseSheet(ACalyxController& PC, bool bRestoreCursor);
	void ClearDraftAndEndPreview(UCalyxProfileComponent* Profile);
	void ApplyCreatePreview(UCalyxProfileComponent* Profile);
	void ApplyStyleDraftPreview(UCalyxProfileComponent* Profile);
	void SelectGearItem(UCalyxProfileComponent* Profile, const FGuid& ItemId, bool bAutoPreviewArmor);
	void SelectEquippedSlot(UCalyxProfileComponent* Profile, ECalSlot Slot);

	// UI callbacks
	void OnStageDrag(float DeltaX, float DeltaY);
	void OnStageWheel(float WheelDelta);
	void OnStageClicked();
	void OnSetCameraPreset(CalyxProfileUI::ECamPreset Preset);
	void OnNudgeOrbit(float DeltaDeg);
	void OnNudgeZoom(float DeltaZoom);
	void OnQuickToggleHelmet();

	void OnChooseSlotClicked(int32 SlotNum);
	void OnChooseOpenClicked();
	void OnCreateNameChanged(const FString& NewText);
	void OnCreateSubmit();
	void OnCreateBackToSlots();
	void OnReadyEnter();
	void OnReadyChangeSlot();
	void OnFailedRetry();
	void OnFailedSignOut();

	void OnLookOptionStep(bool bCreator, int32 RowIndex, int32 Delta);
	void OnLookOptionDirect(bool bCreator, int32 RowIndex, uint8 Value);
	void OnLookPresetPick(bool bCreator, int32 PresetIndex);
	void OnLookPresetCycle(bool bCreator);

	void OnSwitchTab(CalyxProfileUI::ESheetTab NewTab);
	void OnCloseSheetClicked();
	void OnSignOutClicked();
	void OnSignOutCancelClicked();
	void OnEquipSlotClicked(ECalSlot Slot);
	void OnBagSlotClicked(int32 BagIndex);
	void OnConfirmEquipClicked();
	void OnPreviewUnequipClicked();
	void OnConfirmUnequipClicked();
	void OnCancelPreviewClicked();
	void OnSocketActionClicked(FGuid HostId, FGuid CoilId);
	void OnUseSalveClicked();
	void OnSaveStyleClicked();
	void OnRevertStyleClicked();

	void HandlePhaseTransitions(ACalyxController& PC, UCalyxProfileComponent& Profile);
	bool HandleInput(ACalyxController& PC, float Dt, bool bOtherPanelOpen);
	bool PreviewCamera(FMinimalViewInfo& Camera) const;
	void SyncOverlay(ACalyxController& PC, UCalyxProfileComponent& Profile);
	void Shutdown();
};

// ------------------------------------------------------------------ Transparent 3D Stage Drag/Zoom Capture

class SCalyxProfileStageCapture : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCalyxProfileStageCapture) {}
		SLATE_ARGUMENT(FCalyxProfilePanel::FImpl* const*, OwnerSlot)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		OwnerSlot = InArgs._OwnerSlot;
		ChildSlot[ SNullWidget::NullWidget ];
	}

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		FCalyxProfilePanel::FImpl* Impl = OwnerSlot ? *OwnerSlot : nullptr;
		if (!Impl) return FReply::Unhandled();
		const FKey Btn = MouseEvent.GetEffectingButton();
		if (Btn == EKeys::LeftMouseButton || Btn == EKeys::RightMouseButton)
		{
			bDragging = true;
			Impl->OnStageClicked();
			return FReply::Handled().CaptureMouse(SharedThis(this));
		}
		return FReply::Unhandled();
	}

	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		FCalyxProfilePanel::FImpl* Impl = OwnerSlot ? *OwnerSlot : nullptr;
		if (!Impl || !bDragging || !HasMouseCapture()) return FReply::Unhandled();
		const FVector2D Delta = MouseEvent.GetCursorDelta();
		if (!Delta.IsNearlyZero())
		{
			Impl->OnStageDrag(float(Delta.X), float(Delta.Y));
		}
		return FReply::Handled();
	}

	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		if (bDragging)
		{
			bDragging = false;
			return FReply::Handled().ReleaseMouseCapture();
		}
		return FReply::Unhandled();
	}

	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		FCalyxProfilePanel::FImpl* Impl = OwnerSlot ? *OwnerSlot : nullptr;
		if (!Impl) return FReply::Unhandled();
		Impl->OnStageWheel(MouseEvent.GetWheelDelta());
		return FReply::Handled();
	}

	virtual void OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override
	{
		bDragging = false;
	}

private:
	FCalyxProfilePanel::FImpl* const* OwnerSlot = nullptr;
	bool bDragging = false;
};

// ------------------------------------------------------------------ Reusable Look Editor Section

struct FCalyxProfileLookWidgets
{
	struct FTraitRow
	{
		TSharedPtr<SBorder> RowBorder;
		TSharedPtr<STextBlock> ValueText;
		TSharedPtr<STextBlock> CountText;
		TSharedPtr<SBorder> ActiveSwatch;
		TSharedPtr<SButton> PrevBtn;
		TSharedPtr<SButton> NextBtn;
		TArray<TSharedPtr<SButton>> SwatchButtons;
		TArray<TSharedPtr<SBorder>> SwatchBorders;
	};

	TSharedPtr<SBorder> PresetRowBorder;
	TArray<TSharedPtr<SButton>> QuickPresetButtons;
	TSharedPtr<SButton> CyclePresetButton;
	TSharedPtr<STextBlock> PresetNameText;
	TArray<FTraitRow> Rows; // 11 rows: indices 1..11 (Build..HideHelmet)
	TSharedPtr<SButton> HideHelmetBtn;
	TSharedPtr<STextBlock> HideHelmetText;

	TSharedRef<SWidget> Build(
		const CalyxProfileUI::FProfileStyle& Style,
		FCalyxProfilePanel::FImpl* const* OwnerSlot,
		bool bCreator)
	{
		const CalyxProfileUI::FPalette& P = Style.Colors;
		TSharedRef<SVerticalBox> Root = SNew(SVerticalBox);

		TSharedRef<SHorizontalBox> PresetStrip = SNew(SHorizontalBox);
		QuickPresetButtons.Empty();
		for (int32 i = 0; i < CalyxProfileUI::QuickPresetCount; ++i)
		{
			TSharedPtr<SButton> Btn;
			PresetStrip->AddSlot()
				.FillWidth(1.0f)
				.Padding(FMargin(i == 0 ? 0.0f : 3.0f, 0.0f, 0.0f, 0.0f))
				[
					SAssignNew(Btn, SButton)
					.ButtonStyle(&Style.SubtleButtonStyle)
					.IsFocusable(false)
					.OnClicked_Lambda([OwnerSlot, bCreator, i]()
					{
						if (OwnerSlot && *OwnerSlot) (*OwnerSlot)->OnLookPresetPick(bCreator, i);
						return FReply::Handled();
					})
					[
						SNew(SBox)
						.HAlign(HAlign_Center)
						.Clipping(EWidgetClipping::ClipToBounds)
						[
							SNew(STextBlock)
							.Text(FText::FromString(CalyxProfileUI::KinPresets[i].Name))
							.Font(Style.FontMicro)
							.ColorAndOpacity(P.IvorySoft)
						]
					]
				];
			QuickPresetButtons.Add(Btn);
		}

		Root->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))
			[
				SAssignNew(PresetRowBorder, SBorder)
				.BorderImage(&Style.CardBrush)
				.Padding(FMargin(7.0f, 5.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("KIN PRESETS")))
							.Font(Style.FontLabel)
							.ColorAndOpacity(P.Brass)
						]
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						.Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
						[
							SAssignNew(PresetNameText, STextBlock)
							.Text(FText::FromString(TEXT("Sunreach (1/20)")))
							.Font(Style.FontMicro)
							.ColorAndOpacity(P.IvoryMuted)
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SAssignNew(CyclePresetButton, SButton)
							.ButtonStyle(&Style.BrassButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([OwnerSlot, bCreator]()
							{
								if (OwnerSlot && *OwnerSlot) (*OwnerSlot)->OnLookPresetCycle(bCreator);
								return FReply::Handled();
							})
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("NEXT KIN \u25B6")))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.BrassBright)
							]
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						PresetStrip
					]
				]
			];

		auto AddTraitRow = [&](int32 RowIndex, const TCHAR* Label, const CalyxProfileUI::FSwatchOption* Swatches, int32 SwatchCount)
		{
			FTraitRow Row;

			TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBox)
					.WidthOverride(74.0f)
					[
						SNew(STextBlock)
						.Text(FText::FromString(Label))
						.Font(Style.FontLabel)
						.ColorAndOpacity(P.IvoryMuted)
					]
				];

			if (Swatches && SwatchCount > 0)
			{
				Line->AddSlot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
					[
						SNew(SBox)
						.WidthOverride(14.0f)
						.HeightOverride(12.0f)
						[
							SNew(SBorder)
							.BorderImage(&Style.SwatchFrameBrush)
							.Padding(1.0f)
							[
								SAssignNew(Row.ActiveSwatch, SBorder)
								.BorderImage(&Style.WhiteBrush)
								.BorderBackgroundColor(CalyxProfileUI::FromHex(Swatches[0].Hex))
								.Padding(0.0f)
							]
						]
					];
			}

			Line->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBox)
					.WidthOverride(Swatches ? 76.0f : 112.0f)
					.Clipping(EWidgetClipping::ClipToBounds)
					[
						SAssignNew(Row.ValueText, STextBlock)
						.Font(Style.FontSmallBold)
						.ColorAndOpacity(P.Ivory)
					]
				];

			if (Swatches && SwatchCount > 0)
			{
				TSharedRef<SHorizontalBox> SwatchStrip = SNew(SHorizontalBox);
				for (int32 s = 0; s < SwatchCount; ++s)
				{
					TSharedPtr<SButton> SBtn;
					TSharedPtr<SBorder> SBorderW;
					const FLinearColor SwatchCol = CalyxProfileUI::FromHex(Swatches[s].Hex);
					SwatchStrip->AddSlot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(1.5f, 0.0f))
						[
							SAssignNew(SBtn, SButton)
							.ButtonStyle(&Style.SwatchButtonStyle)
							.IsFocusable(false)
							.ToolTipText(FText::FromString(Swatches[s].Name))
							.OnClicked_Lambda([OwnerSlot, bCreator, RowIndex, s]()
							{
								if (OwnerSlot && *OwnerSlot) (*OwnerSlot)->OnLookOptionDirect(bCreator, RowIndex, uint8(s));
								return FReply::Handled();
							})
							[
								SAssignNew(SBorderW, SBorder)
								.BorderImage(&Style.SwatchFrameBrush)
								.Padding(1.0f)
								[
									SNew(SBox)
									.WidthOverride(12.0f)
									.HeightOverride(11.0f)
									[
										SNew(SBorder)
										.BorderImage(&Style.WhiteBrush)
										.BorderBackgroundColor(SwatchCol)
										.Padding(0.0f)
									]
								]
							]
						];
					Row.SwatchButtons.Add(SBtn);
					Row.SwatchBorders.Add(SBorderW);
				}
				Line->AddSlot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					.HAlign(HAlign_Right)
					.Padding(FMargin(4.0f, 0.0f, 6.0f, 0.0f))
					[
						SwatchStrip
					];
			}
			else
			{
				Line->AddSlot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SAssignNew(Row.CountText, STextBlock)
						.Font(Style.FontMicro)
						.ColorAndOpacity(P.IvoryMuted)
					];
			}

			Line->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 3.0f, 0.0f))
				[
					SAssignNew(Row.PrevBtn, SButton)
					.ButtonStyle(&Style.StepButtonStyle)
					.IsFocusable(false)
					.OnClicked_Lambda([OwnerSlot, bCreator, RowIndex]()
					{
						if (OwnerSlot && *OwnerSlot) (*OwnerSlot)->OnLookOptionStep(bCreator, RowIndex, -1);
						return FReply::Handled();
					})
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("\u25C0")))
						.Font(Style.FontMicro)
						.ColorAndOpacity(P.IvorySoft)
					]
				];

			Line->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SAssignNew(Row.NextBtn, SButton)
					.ButtonStyle(&Style.StepButtonStyle)
					.IsFocusable(false)
					.OnClicked_Lambda([OwnerSlot, bCreator, RowIndex]()
					{
						if (OwnerSlot && *OwnerSlot) (*OwnerSlot)->OnLookOptionStep(bCreator, RowIndex, +1);
						return FReply::Handled();
					})
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("\u25B6")))
						.Font(Style.FontMicro)
						.ColorAndOpacity(P.IvorySoft)
					]
				];

			Root->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 1.5f))
				[
					SAssignNew(Row.RowBorder, SBorder)
					.BorderImage(&Style.CardBrush)
					.Padding(FMargin(7.0f, 3.5f))
					[
						Line
					]
				];

			Rows.Add(MoveTemp(Row));
		};

		Rows.Empty();
		AddTraitRow(1,  TEXT("BUILD"),     nullptr, 0);
		AddTraitRow(2,  TEXT("FACE"),      nullptr, 0);
		AddTraitRow(3,  TEXT("SKIN TONE"), CalyxProfileUI::ToneOptions, UE_ARRAY_COUNT(CalyxProfileUI::ToneOptions));
		AddTraitRow(4,  TEXT("HAIR"),      nullptr, 0);
		AddTraitRow(5,  TEXT("HAIR DYE"),  CalyxProfileUI::HairOptions, UE_ARRAY_COUNT(CalyxProfileUI::HairOptions));
		AddTraitRow(6,  TEXT("EYES"),      CalyxProfileUI::IrisOptions, UE_ARRAY_COUNT(CalyxProfileUI::IrisOptions));
		AddTraitRow(7,  TEXT("FRECKLES"),  nullptr, 0);
		AddTraitRow(8,  TEXT("MARKING"),   nullptr, 0);
		AddTraitRow(9,  TEXT("PIGMENT"),   CalyxProfileUI::PigmentOptions, UE_ARRAY_COUNT(CalyxProfileUI::PigmentOptions));
		AddTraitRow(10, TEXT("CLOTH DYE"), CalyxProfileUI::DyeOptions, UE_ARRAY_COUNT(CalyxProfileUI::DyeOptions));

		// Row 11: Hide Helmet (works everywhere)
		FTraitRow HelmetRow;
		Root->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
			[
				SAssignNew(HelmetRow.RowBorder, SBorder)
				.BorderImage(&Style.CardBrush)
				.Padding(FMargin(7.0f, 4.5f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("HEADGEAR VISIBILITY")))
						.Font(Style.FontLabel)
						.ColorAndOpacity(P.IvorySoft)
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					.Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("Stats always kept \u00B7 Works anywhere [H]")))
						.Font(Style.FontMicro)
						.ColorAndOpacity(P.IvoryMuted)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SAssignNew(HideHelmetBtn, SButton)
						.ButtonStyle(&Style.SubtleButtonStyle)
						.IsFocusable(false)
						.OnClicked_Lambda([OwnerSlot, bCreator]()
						{
							if (OwnerSlot && *OwnerSlot) (*OwnerSlot)->OnLookOptionStep(bCreator, 11, 1);
							return FReply::Handled();
						})
						[
							SAssignNew(HideHelmetText, STextBlock)
							.Text(FText::FromString(TEXT("HELMET SHOWN")))
							.Font(Style.FontLabel)
							.ColorAndOpacity(P.TealBright)
						]
					]
				]
			];
		Rows.Add(MoveTemp(HelmetRow));
		return Root;
	}

	void Sync(
		const CalyxProfileUI::FProfileStyle& Style,
		const FCalLook& Look,
		int32 PresetIndex,
		int32 FocusedRow,
		bool bAllowBodyTraits,
		bool bBusy)
	{
		const CalyxProfileUI::FPalette& P = Style.Colors;
		const bool bCanEditTraits = bAllowBodyTraits && !bBusy;

		if (PresetRowBorder.IsValid())
		{
			PresetRowBorder->SetBorderImage(FocusedRow == 0 ? &Style.RowFocusBrush : &Style.CardBrush);
			PresetRowBorder->SetRenderOpacity(bAllowBodyTraits ? 1.0f : 0.55f);
		}
		if (PresetNameText.IsValid())
		{
			const int32 Clamped = FMath::Clamp(PresetIndex, 0, int32(UE_ARRAY_COUNT(CalyxProfileUI::KinPresets)) - 1);
			PresetNameText->SetText(FText::FromString(FString::Printf(
				TEXT("%s (%d/%d)"),
				CalyxProfileUI::KinPresets[Clamped].Name,
				Clamped + 1,
				int32(UE_ARRAY_COUNT(CalyxProfileUI::KinPresets)))));
		}
		for (int32 i = 0; i < QuickPresetButtons.Num(); ++i)
		{
			if (QuickPresetButtons[i].IsValid())
			{
				QuickPresetButtons[i]->SetEnabled(bCanEditTraits);
				QuickPresetButtons[i]->SetButtonStyle(i == PresetIndex ? &Style.BrassButtonStyle : &Style.SubtleButtonStyle);
			}
		}
		if (CyclePresetButton.IsValid()) CyclePresetButton->SetEnabled(bCanEditTraits);

		auto SyncRow = [&](int32 Idx, const TCHAR* Name, int32 Cur, int32 MaxCount, const CalyxProfileUI::FSwatchOption* Swatches)
		{
			if (!Rows.IsValidIndex(Idx)) return;
			FTraitRow& R = Rows[Idx];
			const int32 RowId = Idx + 1;
			if (R.RowBorder.IsValid())
			{
				R.RowBorder->SetBorderImage(FocusedRow == RowId ? &Style.RowFocusBrush : &Style.CardBrush);
				R.RowBorder->SetRenderOpacity(bAllowBodyTraits ? 1.0f : 0.55f);
			}
			if (R.ValueText.IsValid()) R.ValueText->SetText(FText::FromString(Name));
			if (R.CountText.IsValid()) R.CountText->SetText(FText::FromString(FString::Printf(TEXT("%d / %d"), Cur + 1, MaxCount)));
			if (R.ActiveSwatch.IsValid() && Swatches)
			{
				R.ActiveSwatch->SetBorderBackgroundColor(CalyxProfileUI::FromHex(Swatches[FMath::Clamp(Cur, 0, MaxCount - 1)].Hex));
			}
			if (R.PrevBtn.IsValid()) R.PrevBtn->SetEnabled(bCanEditTraits);
			if (R.NextBtn.IsValid()) R.NextBtn->SetEnabled(bCanEditTraits);
			for (int32 s = 0; s < R.SwatchButtons.Num(); ++s)
			{
				if (R.SwatchButtons[s].IsValid()) R.SwatchButtons[s]->SetEnabled(bCanEditTraits);
				if (R.SwatchBorders[s].IsValid())
				{
					R.SwatchBorders[s]->SetBorderImage(s == Cur ? &Style.SwatchActiveFrameBrush : &Style.SwatchFrameBrush);
				}
			}
		};

		SyncRow(0, CalyxProfileUI::BuildNames[FMath::Clamp<int32>(Look.Build, 0, 2)], Look.Build, 3, nullptr);
		SyncRow(1, CalyxProfileUI::FaceNames[FMath::Clamp<int32>(Look.Face, 0, 4)], Look.Face, 5, nullptr);
		SyncRow(2, CalyxProfileUI::ToneOptions[FMath::Clamp<int32>(Look.Tone, 0, 6)].Name, Look.Tone, 7, CalyxProfileUI::ToneOptions);
		SyncRow(3, CalyxProfileUI::StyleNames[FMath::Clamp<int32>(Look.Style, 0, 4)], Look.Style, 5, nullptr);
		SyncRow(4, CalyxProfileUI::HairOptions[FMath::Clamp<int32>(Look.Hair, 0, 8)].Name, Look.Hair, 9, CalyxProfileUI::HairOptions);
		SyncRow(5, CalyxProfileUI::IrisOptions[FMath::Clamp<int32>(Look.Iris, 0, 5)].Name, Look.Iris, 6, CalyxProfileUI::IrisOptions);
		SyncRow(6, CalyxProfileUI::FreckleNames[FMath::Clamp<int32>(Look.Freckles, 0, 2)], Look.Freckles, 3, nullptr);
		SyncRow(7, CalyxProfileUI::MarkNames[FMath::Clamp<int32>(Look.Mark, 0, 4)], Look.Mark, 5, nullptr);
		SyncRow(8, CalyxProfileUI::PigmentOptions[FMath::Clamp<int32>(Look.Pigment, 0, 3)].Name, Look.Pigment, 4, CalyxProfileUI::PigmentOptions);
		SyncRow(9, CalyxProfileUI::DyeOptions[FMath::Clamp<int32>(Look.Dye, 0, 7)].Name, Look.Dye, 8, CalyxProfileUI::DyeOptions);

		if (Rows.IsValidIndex(10) && Rows[10].RowBorder.IsValid())
		{
			Rows[10].RowBorder->SetBorderImage(FocusedRow == 11 ? &Style.RowFocusBrush : &Style.CardBrush);
			Rows[10].RowBorder->SetRenderOpacity(1.0f);
		}
		if (HideHelmetBtn.IsValid())
		{
			HideHelmetBtn->SetEnabled(!bBusy);
			HideHelmetBtn->SetButtonStyle(Look.bHideHelmet ? &Style.BrassButtonStyle : &Style.TealButtonStyle);
		}
		if (HideHelmetText.IsValid())
		{
			HideHelmetText->SetText(FText::FromString(Look.bHideHelmet ? TEXT("HELMET HIDDEN") : TEXT("HELMET SHOWN")));
			HideHelmetText->SetColorAndOpacity(Look.bHideHelmet ? P.BrassBright : P.TealBright);
		}
	}
};

// ------------------------------------------------------------------ Pure Slate Profile Overlay

class SCalyxProfileOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCalyxProfileOverlay) {}
		SLATE_ARGUMENT(FCalyxProfilePanel::FImpl*, Owner)
	SLATE_END_ARGS()

	virtual ~SCalyxProfileOverlay() override
	{
		CancelDeferredFocus();
		Owner = nullptr;
		ChildSlot.DetachWidget();
	}

	void DetachOwner()
	{
		CancelDeferredFocus();
		Owner = nullptr;
	}

	void Construct(const FArguments& InArgs)
	{
		Owner = InArgs._Owner;
		const CalyxProfileUI::FPalette& P = Style.Colors;

		// Build 5x4 Choose Slot Grid
		TSharedRef<SUniformGridPanel> SlotGrid = SNew(SUniformGridPanel).SlotPadding(FMargin(2.5f));
		ChooseSlotButtons.Empty();
		ChooseSlotLabels.Empty();
		for (int32 i = 0; i < CalyxProfileUI::SlotCount; ++i)
		{
			const int32 SlotNum = i + 1;
			TSharedPtr<SButton> Btn;
			TSharedPtr<STextBlock> Txt;
			SlotGrid->AddSlot(i % CalyxProfileUI::SlotCols, i / CalyxProfileUI::SlotCols)
			[
				SAssignNew(Btn, SButton)
				.ButtonStyle(&Style.SlotButtonStyle)
				.IsFocusable(false)
				.OnClicked_Lambda([this, SlotNum]()
				{
					if (Owner) Owner->OnChooseSlotClicked(SlotNum);
					return FReply::Handled();
				})
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("SLOT")))
						.Font(Style.FontMicro)
						.ColorAndOpacity(P.IvoryMuted)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					[
						SAssignNew(Txt, STextBlock)
						.Text(FText::FromString(FString::Printf(TEXT("%d"), SlotNum)))
						.Font(Style.FontTitle)
						.ColorAndOpacity(P.Ivory)
					]
				]
			];
			ChooseSlotButtons.Add(Btn);
			ChooseSlotLabels.Add(Txt);
		}

		// Build Ready 5-armor readout
		TSharedRef<SVerticalBox> ReadyArmorBox = SNew(SVerticalBox);
		ReadyArmorTexts.Empty();
		static const ECalSlot ArmorSlots[5] = { ECalSlot::Head, ECalSlot::Chest, ECalSlot::Gloves, ECalSlot::Legs, ECalSlot::Back };
		for (int32 i = 0; i < 5; ++i)
		{
			TSharedPtr<STextBlock> Val;
			ReadyArmorBox->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 1.5f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(SBox)
						.WidthOverride(68.0f)
						[
							SNew(STextBlock)
							.Text(FText::FromString(CalyxProfileUI::SlotLabel(ArmorSlots[i])))
							.Font(Style.FontLabel)
							.ColorAndOpacity(P.IvoryMuted)
						]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					[
						SAssignNew(Val, STextBlock)
						.Font(Style.FontSmallBold)
						.ColorAndOpacity(P.IvorySoft)
					]
				];
			ReadyArmorTexts.Add(Val);
		}

		// Build Playing Equipment Paperdoll (2 Weapons + 5 Armor)
		auto BuildEquipCard = [&](ECalSlot Slot, float MinHeight) -> TSharedRef<SWidget>
		{
			FEquipSlotWidget W;
			W.Slot = Slot;
			TSharedRef<SWidget> Card = SAssignNew(W.Button, SButton)
				.ButtonStyle(&Style.CellSavedButtonStyle)
				.IsFocusable(false)
				.OnClicked_Lambda([this, Slot]()
				{
					if (Owner) Owner->OnEquipSlotClicked(Slot);
					return FReply::Handled();
				})
				[
					SNew(SBox)
					.MinDesiredHeight(MinHeight)
					.Clipping(EWidgetClipping::ClipToBounds)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							[
								SAssignNew(W.SlotText, STextBlock)
								.Text(FText::FromString(CalyxProfileUI::SlotLabel(Slot)))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvoryMuted)
							]
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.HAlign(HAlign_Right)
							[
								SAssignNew(W.TagText, STextBlock)
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.TealBright)
							]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
						[
							SAssignNew(W.NameText, STextBlock)
							.Font(Style.FontSmallBold)
							.ColorAndOpacity(P.Ivory)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.0f, 1.0f, 0.0f, 0.0f))
						[
							SAssignNew(W.SubText, STextBlock)
							.Font(Style.FontMicro)
							.ColorAndOpacity(P.IvoryMuted)
						]
					]
				];
			EquipSlots.Add(MoveTemp(W));
			return Card;
		};

		EquipSlots.Empty();
		TSharedRef<SHorizontalBox> WeaponsRow = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 3.0f, 0.0f))[ BuildEquipCard(ECalSlot::Spear, 44.0f) ]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(3.0f, 0.0f, 0.0f, 0.0f))[ BuildEquipCard(ECalSlot::Bow, 44.0f) ];

		TSharedRef<SHorizontalBox> ArmorRow = SNew(SHorizontalBox);
		for (int32 i = 0; i < 5; ++i)
		{
			ArmorRow->AddSlot()
				.FillWidth(1.0f)
				.Padding(FMargin(i == 0 ? 0.0f : 3.0f, 0.0f, 0.0f, 0.0f))
				[
					BuildEquipCard(ArmorSlots[i], 50.0f)
				];
		}

		// Build 24-Slot Inventory Grid (6 cols x 4 rows)
		TSharedRef<SUniformGridPanel> BagGrid = SNew(SUniformGridPanel).SlotPadding(FMargin(2.0f));
		BagCells.Empty();
		for (int32 i = 0; i < CalyxGear::BagSize; ++i)
		{
			FBagCellWidget Cell;
			BagGrid->AddSlot(i % CalyxProfileUI::BagCols, i / CalyxProfileUI::BagCols)
			[
				SAssignNew(Cell.Button, SButton)
				.ButtonStyle(&Style.CellButtonStyle)
				.IsFocusable(false)
				.OnClicked_Lambda([this, i]()
				{
					if (Owner) Owner->OnBagSlotClicked(i);
					return FReply::Handled();
				})
				[
					SNew(SBox)
					.HeightOverride(44.0f)
					.Clipping(EWidgetClipping::ClipToBounds)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							[
								SAssignNew(Cell.TopLeftText, STextBlock)
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvoryMuted)
							]
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.HAlign(HAlign_Right)
							[
								SAssignNew(Cell.TopRightText, STextBlock)
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.BrassBright)
							]
						]
						+ SVerticalBox::Slot()
						.FillHeight(1.0f)
						.VAlign(VAlign_Center)
						[
							SAssignNew(Cell.NameText, STextBlock)
							.Font(Style.FontLabel)
							.ColorAndOpacity(P.Ivory)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SAssignNew(Cell.BottomText, STextBlock)
							.Font(Style.FontMicro)
							.ColorAndOpacity(P.IvoryMuted)
						]
					]
				]
			];
			BagCells.Add(MoveTemp(Cell));
		}

		// Build pooled Socket Action buttons inside Inspector
		TSharedRef<SVerticalBox> SocketActionsBox = SNew(SVerticalBox);
		SocketActionBtns.Empty();
		SocketActionTexts.Empty();
		SocketActionPairs.SetNum(CalyxProfileUI::MaxSocketActions);
		for (int32 i = 0; i < CalyxProfileUI::MaxSocketActions; ++i)
		{
			TSharedPtr<SButton> Btn;
			TSharedPtr<STextBlock> Txt;
			SocketActionsBox->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
				[
					SAssignNew(Btn, SButton)
					.ButtonStyle(&Style.TealButtonStyle)
					.IsFocusable(false)
					.Visibility(EVisibility::Collapsed)
					.OnClicked_Lambda([this, i]()
					{
						if (Owner && SocketActionPairs.IsValidIndex(i))
						{
							Owner->OnSocketActionClicked(SocketActionPairs[i].Key, SocketActionPairs[i].Value);
						}
						return FReply::Handled();
					})
					[
						SAssignNew(Txt, STextBlock)
						.Font(Style.FontLabel)
						.ColorAndOpacity(P.Ivory)
					]
				];
			SocketActionBtns.Add(Btn);
			SocketActionTexts.Add(Txt);
		}

		// Root Tree
		ChildSlot
		[
			SNew(SDPIScaler)
			.DPIScale_Lambda([this]() { return CurrentScale; })
			[
				SNew(SOverlay)

				// Layer 0: Full-viewport transparent drag/wheel capture for rotating & zooming the real 3D Seeker
				+ SOverlay::Slot()
				.HAlign(HAlign_Fill)
				.VAlign(VAlign_Fill)
				[
					SAssignNew(StageCapture, SCalyxProfileStageCapture)
					.OwnerSlot(&Owner)
					.Visibility(EVisibility::Collapsed)
				]

				// Layer 1A: Top-Left Stage Identity + Draft/Saved Status Pill
				+ SOverlay::Slot()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Top)
				.Padding(FMargin(24.0f, 20.0f, 0.0f, 0.0f))
				[
					SAssignNew(StageStatusPill, SBorder)
					.BorderImage(&Style.PillSavedBrush)
					.Padding(FMargin(11.0f, 6.0f))
					.Visibility(EVisibility::Collapsed)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 7.0f, 0.0f))
						[
							SAssignNew(StageStatusGlyph, STextBlock)
							.Text(FText::FromString(TEXT("\u25C6")))
							.Font(Style.FontSmallBold)
							.ColorAndOpacity(P.TealBright)
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SAssignNew(StageStatusTitle, STextBlock)
							.Font(Style.FontBodyBold)
							.ColorAndOpacity(P.Ivory)
							.ShadowOffset(FVector2D(1.0f, 1.0f))
							.ShadowColorAndOpacity(P.Shadow)
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(9.0f, 0.0f, 0.0f, 0.0f))
						[
							SAssignNew(StageStatusBadgeBorder, SBorder)
							.BorderImage(&Style.BadgeSavedBrush)
							.Padding(FMargin(6.0f, 2.0f))
							[
								SAssignNew(StageStatusBadgeText, STextBlock)
								.Font(Style.FontLabel)
								.ColorAndOpacity(P.TealBright)
							]
						]
					]
				]

				// Layer 1B: Bottom-Left Unobtrusive 3D Preview Camera Bar
				+ SOverlay::Slot()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Bottom)
				.Padding(FMargin(24.0f, 0.0f, 0.0f, 20.0f))
				[
					SAssignNew(CameraBarBorder, SBorder)
					.BorderImage(&Style.CameraBarBrush)
					.Padding(FMargin(8.0f, 5.0f))
					.Visibility(EVisibility::Collapsed)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 3.0f, 0.0f))
						[
							SAssignNew(CamFullBtn, SButton)
							.ButtonStyle(&Style.TealButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnSetCameraPreset(CalyxProfileUI::ECamPreset::Full); return FReply::Handled(); })
							[ SNew(STextBlock).Text(FText::FromString(TEXT("FULL"))).Font(Style.FontLabel).ColorAndOpacity(P.Ivory) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 3.0f, 0.0f))
						[
							SAssignNew(CamTorsoBtn, SButton)
							.ButtonStyle(&Style.SubtleButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnSetCameraPreset(CalyxProfileUI::ECamPreset::Torso); return FReply::Handled(); })
							[ SNew(STextBlock).Text(FText::FromString(TEXT("TORSO"))).Font(Style.FontLabel).ColorAndOpacity(P.IvorySoft) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
						[
							SAssignNew(CamFaceBtn, SButton)
							.ButtonStyle(&Style.SubtleButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnSetCameraPreset(CalyxProfileUI::ECamPreset::Face); return FReply::Handled(); })
							[ SNew(STextBlock).Text(FText::FromString(TEXT("FACE"))).Font(Style.FontLabel).ColorAndOpacity(P.IvorySoft) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 3.0f, 0.0f))
						[
							SNew(SButton)
							.ButtonStyle(&Style.StepButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnNudgeOrbit(-30.0f); return FReply::Handled(); })
							[ SNew(STextBlock).Text(FText::FromString(TEXT("\u25C0 TURN"))).Font(Style.FontMicro).ColorAndOpacity(P.IvorySoft) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
						[
							SNew(SButton)
							.ButtonStyle(&Style.StepButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnNudgeOrbit(+30.0f); return FReply::Handled(); })
							[ SNew(STextBlock).Text(FText::FromString(TEXT("TURN \u25B6"))).Font(Style.FontMicro).ColorAndOpacity(P.IvorySoft) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 3.0f, 0.0f))
						[
							SNew(SButton)
							.ButtonStyle(&Style.StepButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnNudgeZoom(-0.25f); return FReply::Handled(); })
							[ SNew(STextBlock).Text(FText::FromString(TEXT("\u2212"))).Font(Style.FontLabel).ColorAndOpacity(P.IvorySoft) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
						[
							SNew(SButton)
							.ButtonStyle(&Style.StepButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnNudgeZoom(+0.25f); return FReply::Handled(); })
							[ SNew(STextBlock).Text(FText::FromString(TEXT("+"))).Font(Style.FontLabel).ColorAndOpacity(P.IvorySoft) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
						[
							SAssignNew(CamHelmetBtn, SButton)
							.ButtonStyle(&Style.SubtleButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnQuickToggleHelmet(); return FReply::Handled(); })
							[
								SAssignNew(CamHelmetText, STextBlock)
								.Text(FText::FromString(TEXT("HELMET: SHOWN")))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvorySoft)
							]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("Drag / A\u00B7D turn \u00B7 Wheel / V zoom")))
							.Font(Style.FontMicro)
							.ColorAndOpacity(P.IvoryMuted)
						]
					]
				]

				// Layer 1C: Right-Side Drawer (leaves ~68-72% of viewport open on the left for the real 3D Seeker)
				+ SOverlay::Slot()
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Fill)
				.Padding(FMargin(0.0f, 20.0f, 24.0f, 20.0f))
				[
					SAssignNew(DrawerRootBox, SBox)
					.WidthOverride(CalyxProfileUI::DrawerWidth)
					[
						SNew(SBorder)
						.BorderImage(&Style.DrawerBrush)
						.Padding(0.0f)
						[
							SNew(SVerticalBox)

							// Top accent rule (switches teal/brass/ember for saved/draft/error)
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(SBox)
								.HeightOverride(2.5f)
								[
									SAssignNew(TopRuleBorder, SBorder)
									.BorderImage(&Style.BrassRuleBrush)
									.Padding(0.0f)
								]
							]

							// Shared Drawer Header
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(12.0f, 8.0f, 10.0f, 7.0f))
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(FMargin(0.0f, 0.0f, 7.0f, 0.0f))
								[
									SNew(STextBlock)
									.Text(FText::FromString(TEXT("\u25C6")))
									.Font(Style.FontSmallBold)
									.ColorAndOpacity(P.Brass)
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SAssignNew(HeaderTitleText, STextBlock)
									.Text(FText::FromString(TEXT("LOCAL PROFILES")))
									.Font(Style.FontTitle)
									.ColorAndOpacity(P.Ivory)
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
								[
									SAssignNew(HeaderBadgeBorder, SBorder)
									.BorderImage(&Style.BadgeLocalBrush)
									.Padding(FMargin(6.0f, 2.0f))
									[
										SAssignNew(HeaderBadgeText, STextBlock)
										.Text(FText::FromString(TEXT("ON THIS PC")))
										.Font(Style.FontLabel)
										.ColorAndOpacity(P.TealBright)
									]
								]
								+ SHorizontalBox::Slot().FillWidth(1.0f)[ SNew(SSpacer) ]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SAssignNew(HeaderCloseBtn, SButton)
									.ButtonStyle(&Style.SubtleButtonStyle)
									.IsFocusable(false)
									.Visibility(EVisibility::Collapsed)
									.OnClicked_Lambda([this]() { if (Owner) Owner->OnCloseSheetClicked(); return FReply::Handled(); })
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("CLOSE [ESC]")))
										.Font(Style.FontLabel)
										.ColorAndOpacity(P.IvoryMuted)
									]
								]
							]

							// Playing Tab Bar (Gear & Bag vs Appearance, Tab key switches)
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SAssignNew(PlayingTabBarBox, SBox)
								.Padding(FMargin(12.0f, 0.0f, 12.0f, 7.0f))
								.Visibility(EVisibility::Collapsed)
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
									[
										SAssignNew(TabGearBtn, SButton)
										.ButtonStyle(&Style.TabActiveButtonStyle)
										.IsFocusable(false)
										.OnClicked_Lambda([this]() { if (Owner) Owner->OnSwitchTab(CalyxProfileUI::ESheetTab::Gear); return FReply::Handled(); })
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("GEAR & BAG")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.Ivory)
										]
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
									[
										SAssignNew(TabStyleBtn, SButton)
										.ButtonStyle(&Style.TabIdleButtonStyle)
										.IsFocusable(false)
										.OnClicked_Lambda([this]() { if (Owner) Owner->OnSwitchTab(CalyxProfileUI::ESheetTab::Appearance); return FReply::Handled(); })
										[
											SAssignNew(TabStyleText, STextBlock)
											.Text(FText::FromString(TEXT("APPEARANCE")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.IvorySoft)
										]
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("[TAB]")))
										.Font(Style.FontMicro)
										.ColorAndOpacity(P.IvoryMuted)
									]
									+ SHorizontalBox::Slot().FillWidth(1.0f)[ SNew(SSpacer) ]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SAssignNew(CampBadgeBorder, SBorder)
										.BorderImage(&Style.BadgeSavedBrush)
										.Padding(FMargin(6.0f, 2.0f))
										[
											SAssignNew(CampBadgeText, STextBlock)
											.Font(Style.FontMicro)
											.ColorAndOpacity(P.TealBright)
										]
									]
								]
							]

							// Divider
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(SBox).HeightOverride(1.0f)
								[ SNew(SBorder).BorderImage(&Style.HairlineRuleBrush).Padding(0.0f) ]
							]

							// Shared Notice Banner (server errors, validation, busy status)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(12.0f, 6.0f, 12.0f, 0.0f))
							[
								SAssignNew(NoticeBorder, SBorder)
								.BorderImage(&Style.NoticeInfoBrush)
								.Padding(FMargin(9.0f, 5.5f))
								.Visibility(EVisibility::Collapsed)
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Top)
									.Padding(FMargin(0.0f, 1.0f, 6.0f, 0.0f))
									[
										SAssignNew(NoticeGlyph, STextBlock)
										.Text(FText::FromString(TEXT("\u25C6")))
										.Font(Style.FontSmallBold)
										.ColorAndOpacity(P.TealBright)
									]
									+ SHorizontalBox::Slot()
									.FillWidth(1.0f)
									.VAlign(VAlign_Center)
									[
										SAssignNew(NoticeText, STextBlock)
										.Font(Style.FontSmall)
										.ColorAndOpacity(P.Ivory)
										.AutoWrapText(true)
									]
								]
							]

							// Scrollable Main Body (fits without scrolling at 720p & 1080p, scrolls gracefully if needed)
							+ SVerticalBox::Slot()
							.FillHeight(1.0f)
							.Padding(FMargin(12.0f, 8.0f, 8.0f, 6.0f))
							[
								SAssignNew(BodyScrollBox, SScrollBox)
								.Style(&Style.ScrollBoxStyle)
								.ScrollBarStyle(&Style.ScrollBarStyle)
								.ScrollBarThickness(FVector2f(4.0f, 4.0f))
								.ScrollBarPadding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
								.ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)

								// ---------------- CHOOSE (1-20 local slots)
								+ SScrollBox::Slot()
								[
									SAssignNew(ChoosePanel, SVerticalBox)
									.Visibility(EVisibility::Collapsed)
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
									[
										SNew(SBorder)
										.BorderImage(&Style.CardBrush)
										.Padding(FMargin(10.0f, 8.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("PRIVATE LOCAL SAVE SLOTS \u00B7 ON THIS PC")))
												.Font(Style.FontSection)
												.ColorAndOpacity(P.BrassBright)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("Pick a local slot (1\u201320) to resume an existing Seeker or create a new one. Saved privately on this computer.")))
												.Font(Style.FontSmall)
												.ColorAndOpacity(P.IvorySoft)
												.AutoWrapText(true)
											]
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
									[
										SlotGrid
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										[
											SAssignNew(ChooseOpenBtn, SButton)
											.ButtonStyle(&Style.TealButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnChooseOpenClicked(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(0.0f, 4.0f))
												[
													SAssignNew(ChooseOpenText, STextBlock)
													.Text(FText::FromString(TEXT("OPEN SLOT 1  [ENTER]")))
													.Font(Style.FontTitle)
													.ColorAndOpacity(P.Ivory)
												]
											]
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(2.0f, 7.0f, 0.0f, 0.0f))
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("Arrows / WASD choose slot \u00B7 Enter or double-click opens slot")))
										.Font(Style.FontMicro)
										.ColorAndOpacity(P.IvoryMuted)
									]
								]

								// ---------------- LOADING
								+ SScrollBox::Slot()
								[
									SAssignNew(LoadingPanel, SVerticalBox)
									.Visibility(EVisibility::Collapsed)
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 18.0f, 0.0f, 0.0f))
									[
										SNew(SBorder)
										.BorderImage(&Style.CardSavedBrush)
										.Padding(FMargin(14.0f, 14.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SAssignNew(LoadingTitleText, STextBlock)
												.Text(FText::FromString(TEXT("OPENING LOCAL PROFILE...")))
												.Font(Style.FontTitle)
												.ColorAndOpacity(P.TealBright)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 5.0f, 0.0f, 0.0f))
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("Synchronizing character state on this PC.")))
												.Font(Style.FontSmall)
												.ColorAndOpacity(P.IvorySoft)
											]
										]
									]
								]

								// ---------------- FAILED
								+ SScrollBox::Slot()
								[
									SAssignNew(FailedPanel, SVerticalBox)
									.Visibility(EVisibility::Collapsed)
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 10.0f, 0.0f, 10.0f))
									[
										SNew(SBorder)
										.BorderImage(&Style.NoticeErrorBrush)
										.Padding(FMargin(12.0f, 10.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("PROFILE UNAVAILABLE")))
												.Font(Style.FontTitle)
												.ColorAndOpacity(P.EmberBright)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 5.0f, 0.0f, 0.0f))
											[
												SAssignNew(FailedMessageText, STextBlock)
												.Font(Style.FontBody)
												.ColorAndOpacity(P.Ivory)
												.AutoWrapText(true)
											]
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
										[
											SAssignNew(FailedRetryBtn, SButton)
											.ButtonStyle(&Style.TealButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnFailedRetry(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(0.0f, 3.0f))
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("RETRY  [ENTER]")))
													.Font(Style.FontTitle)
													.ColorAndOpacity(P.Ivory)
												]
											]
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										[
											SAssignNew(FailedSignOutBtn, SButton)
											.ButtonStyle(&Style.SubtleButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnFailedSignOut(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(8.0f, 3.0f))
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("CHANGE SLOT  [ESC]")))
													.Font(Style.FontLabel)
													.ColorAndOpacity(P.IvorySoft)
												]
											]
										]
									]
								]

								// ---------------- CREATE SEEKER
								+ SScrollBox::Slot()
								[
									SAssignNew(CreatePanel, SVerticalBox)
									.Visibility(EVisibility::Collapsed)
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
									[
										SNew(SBorder)
										.BorderImage(&Style.WellBrush)
										.Padding(FMargin(9.0f, 7.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SNew(SHorizontalBox)
												+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("SEEKER NAME")))
													.Font(Style.FontLabel)
													.ColorAndOpacity(P.BrassBright)
												]
												+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Center)
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("3\u201320 letters \u00B7 [N] to edit")))
													.Font(Style.FontMicro)
													.ColorAndOpacity(P.IvoryMuted)
												]
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 3.0f))
											[
												SAssignNew(CreateNameInput, SEditableTextBox)
												.Style(&Style.InputStyle)
												.HintText(FText::FromString(TEXT("Enter unique Seeker name...")))
												.ClearKeyboardFocusOnCommit(false)
												.RevertTextOnEscape(false)
												.MaximumLength(28)
												.OnTextChanged(this, &SCalyxProfileOverlay::HandleCreateNameChanged)
												.OnTextCommitted(this, &SCalyxProfileOverlay::HandleCreateNameCommitted)
											]
											+ SVerticalBox::Slot().AutoHeight()
											[
												SAssignNew(CreateNameHintText, STextBlock)
												.Font(Style.FontMicro)
												.ColorAndOpacity(P.IvoryMuted)
											]
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										CreateLookEditor.Build(Style, &Owner, /*bCreator=*/true)
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 6.0f, 0.0f, 6.0f))
									[
										SNew(SBorder)
										.BorderImage(&Style.WellBrush)
										.Padding(FMargin(8.0f, 5.0f))
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("Starter kit: Arc-Spear, Hunter Bow, woven trail kit & Healing Salves. Form stays intact if a name is taken.")))
											.Font(Style.FontMicro)
											.ColorAndOpacity(P.IvoryMuted)
											.AutoWrapText(true)
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
										[
											SAssignNew(CreateSubmitBtn, SButton)
											.ButtonStyle(&Style.TealButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnCreateSubmit(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(0.0f, 4.0f))
												[
													SAssignNew(CreateSubmitText, STextBlock)
													.Text(FText::FromString(TEXT("CREATE SEEKER  [ENTER]")))
													.Font(Style.FontTitle)
													.ColorAndOpacity(P.Ivory)
												]
											]
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										[
											SAssignNew(CreateBackBtn, SButton)
											.ButtonStyle(&Style.SubtleButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnCreateBackToSlots(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(8.0f, 4.0f))
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("SLOTS [ESC]")))
													.Font(Style.FontLabel)
													.ColorAndOpacity(P.IvorySoft)
												]
											]
										]
									]
								]

								// ---------------- READY
								+ SScrollBox::Slot()
								[
									SAssignNew(ReadyPanel, SVerticalBox)
									.Visibility(EVisibility::Collapsed)
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
									[
										SNew(SBorder)
										.BorderImage(&Style.CardSavedBrush)
										.Padding(FMargin(11.0f, 9.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SNew(SHorizontalBox)
												+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
												[
													SAssignNew(ReadyNameText, STextBlock)
													.Font(Style.FontHero)
													.ColorAndOpacity(P.Ivory)
												]
												+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
												[
													SAssignNew(ReadyLevelText, STextBlock)
													.Font(Style.FontTitle)
													.ColorAndOpacity(P.BrassBright)
												]
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 5.0f, 0.0f, 3.0f))
											[
												SNew(SBox)
												.WidthOverride(CalyxProfileUI::XpBarWidth)
												.HeightOverride(5.0f)
												[
													SNew(SBorder)
													.BorderImage(&Style.BarTrackBrush)
													.Padding(0.0f)
													[
														SNew(SBox).HAlign(HAlign_Left)
														[
															SAssignNew(ReadyXpFillBox, SBox)
															.WidthOverride(0.0f)
															[ SNew(SBorder).BorderImage(&Style.BarFillTealBrush).Padding(0.0f) ]
														]
													]
												]
											]
											+ SVerticalBox::Slot().AutoHeight()
											[
												SAssignNew(ReadyXpDetailText, STextBlock)
												.Font(Style.FontMicro)
												.ColorAndOpacity(P.IvoryMuted)
											]
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
									[
										SNew(SBorder)
										.BorderImage(&Style.CardBrush)
										.Padding(FMargin(10.0f, 8.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("SAVED OUTFIT & KIT")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.Brass)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 5.0f))
											[
												SAssignNew(ReadyWeaponsText, STextBlock)
												.Font(Style.FontSmallBold)
												.ColorAndOpacity(P.TealBright)
											]
											+ SVerticalBox::Slot().AutoHeight()
											[
												ReadyArmorBox
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))
											[
												SAssignNew(ReadyStatsText, STextBlock)
												.Font(Style.FontMicro)
												.ColorAndOpacity(P.IvoryMuted)
												.AutoWrapText(true)
											]
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
										[
											SAssignNew(ReadyEnterBtn, SButton)
											.ButtonStyle(&Style.TealButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnReadyEnter(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(0.0f, 5.0f))
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("ENTER WORLD  [ENTER]")))
													.Font(Style.FontTitle)
													.ColorAndOpacity(P.Ivory)
												]
											]
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										[
											SAssignNew(ReadyChangeSlotBtn, SButton)
											.ButtonStyle(&Style.SubtleButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnReadyChangeSlot(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(8.0f, 5.0f))
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("CHANGE SLOT [ESC]")))
													.Font(Style.FontLabel)
													.ColorAndOpacity(P.IvorySoft)
												]
											]
										]
									]
								]

								// ---------------- PLAYING: GEAR & INVENTORY
								+ SScrollBox::Slot()
								[
									SAssignNew(PlayingGearPanel, SVerticalBox)
									.Visibility(EVisibility::Collapsed)

									// Identity + XP + Currencies + Weapon Mastery Strip
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
									[
										SNew(SBorder)
										.BorderImage(&Style.CardBrush)
										.Padding(FMargin(9.0f, 6.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SNew(SHorizontalBox)
												+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
												[
													SAssignNew(GearNameText, STextBlock)
													.Font(Style.FontTitle)
													.ColorAndOpacity(P.Ivory)
												]
												+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(7.0f, 0.0f, 0.0f, 0.0f))
												[
													SAssignNew(GearLevelText, STextBlock)
													.Font(Style.FontSmallBold)
													.ColorAndOpacity(P.BrassBright)
												]
												+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Center)
												[
													SAssignNew(GearCurrencyText, STextBlock)
													.Font(Style.FontLabel)
													.ColorAndOpacity(P.Brass)
												]
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 3.0f))
											[
												SNew(SBox)
												.WidthOverride(CalyxProfileUI::XpBarWidth)
												.HeightOverride(4.0f)
												[
													SNew(SBorder)
													.BorderImage(&Style.BarTrackBrush)
													.Padding(0.0f)
													[
														SNew(SBox).HAlign(HAlign_Left)
														[
															SAssignNew(GearXpFillBox, SBox)
															.WidthOverride(0.0f)
															[ SNew(SBorder).BorderImage(&Style.BarFillTealBrush).Padding(0.0f) ]
														]
													]
												]
											]
											+ SVerticalBox::Slot().AutoHeight()
											[
												SAssignNew(GearMasteryText, STextBlock)
												.Font(Style.FontMicro)
												.ColorAndOpacity(P.IvorySoft)
											]
										]
									]

									// Equipped Weapons & Armor
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 3.0f))
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot().AutoWidth()
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("EQUIPPED  \u00B7  2 WEAPONS & 5 ARMOR")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.IvoryMuted)
										]
										+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right)
										[
											SAssignNew(GearEquipStateHint, STextBlock)
											.Font(Style.FontMicro)
											.ColorAndOpacity(P.TealBright)
										]
									]
									+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))[ WeaponsRow ]
									+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 7.0f))[ ArmorRow ]

									// 24-Slot Inventory Bag
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 3.0f))
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot().AutoWidth()
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("INVENTORY BAG")))
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.IvoryMuted)
										]
										+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right)
										[
											SAssignNew(GearBagCountText, STextBlock)
											.Font(Style.FontMicro)
											.ColorAndOpacity(P.IvorySoft)
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 7.0f))
									[
										BagGrid
									]

									// Item Inspector + Comparative Stats + Draft/Saved Actions
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
									[
										SAssignNew(InspectorBorder, SBorder)
										.BorderImage(&Style.CardBrush)
										.Padding(FMargin(9.0f, 7.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SNew(SHorizontalBox)
												+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
												[
													SAssignNew(InspNameText, STextBlock)
													.Text(FText::FromString(TEXT("Select an equipped piece or bag item")))
													.Font(Style.FontBodyBold)
													.ColorAndOpacity(P.Ivory)
												]
												+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
												[
													SAssignNew(InspStateBadgeBorder, SBorder)
													.BorderImage(&Style.BadgeSavedBrush)
													.Padding(FMargin(6.0f, 1.5f))
													.Visibility(EVisibility::Collapsed)
													[
														SAssignNew(InspStateBadgeText, STextBlock)
														.Font(Style.FontMicro)
														.ColorAndOpacity(P.TealBright)
													]
												]
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
											[
												SAssignNew(InspMetaText, STextBlock)
												.Font(Style.FontMicro)
												.ColorAndOpacity(P.IvoryMuted)
												.AutoWrapText(true)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
											[
												SAssignNew(InspSocketsText, STextBlock)
												.Font(Style.FontMicro)
												.ColorAndOpacity(P.TealBright)
												.AutoWrapText(true)
												.Visibility(EVisibility::Collapsed)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
											[
												SAssignNew(InspSkillsText, STextBlock)
												.Font(Style.FontMicro)
												.ColorAndOpacity(P.IvorySoft)
												.AutoWrapText(true)
												.Visibility(EVisibility::Collapsed)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
											[
												SAssignNew(InspCompareText, STextBlock)
												.Font(Style.FontSmallBold)
												.ColorAndOpacity(P.BrassBright)
												.AutoWrapText(true)
												.Visibility(EVisibility::Collapsed)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
											[
												SAssignNew(InspReqErrorText, STextBlock)
												.Font(Style.FontSmall)
												.ColorAndOpacity(P.EmberBright)
												.AutoWrapText(true)
												.Visibility(EVisibility::Collapsed)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))
											[
												SNew(SHorizontalBox)
												+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 5.0f, 0.0f))
												[
													SAssignNew(InspPrimaryBtn, SButton)
													.ButtonStyle(&Style.TealButtonStyle)
													.IsFocusable(false)
													.Visibility(EVisibility::Collapsed)
													.OnClicked_Lambda([this]()
													{
														if (!Owner) return FReply::Handled();
														if (PrimaryBtnAction == 1) Owner->OnConfirmEquipClicked();
														else if (PrimaryBtnAction == 2) Owner->OnConfirmUnequipClicked();
														else if (PrimaryBtnAction == 3) Owner->OnUseSalveClicked();
														return FReply::Handled();
													})
													[
														SAssignNew(InspPrimaryText, STextBlock)
														.Font(Style.FontLabel)
														.ColorAndOpacity(P.Ivory)
													]
												]
												+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 5.0f, 0.0f))
												[
													SAssignNew(InspSecondaryBtn, SButton)
													.ButtonStyle(&Style.BrassButtonStyle)
													.IsFocusable(false)
													.Visibility(EVisibility::Collapsed)
													.OnClicked_Lambda([this]()
													{
														if (!Owner) return FReply::Handled();
														if (SecondaryBtnAction == 1) Owner->OnCancelPreviewClicked();
														else if (SecondaryBtnAction == 2) Owner->OnPreviewUnequipClicked();
														return FReply::Handled();
													})
													[
														SAssignNew(InspSecondaryText, STextBlock)
														.Font(Style.FontLabel)
														.ColorAndOpacity(P.BrassBright)
													]
												]
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
											[
												SocketActionsBox
											]
										]
									]

									// Always-visible Derived Combat Stats Strip
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SNew(SBorder)
										.BorderImage(&Style.WellBrush)
										.Padding(FMargin(8.0f, 5.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SAssignNew(GearStatsTitle, STextBlock)
												.Text(FText::FromString(TEXT("ACTIVE STATS (SAVED)")))
												.Font(Style.FontMicro)
												.ColorAndOpacity(P.IvoryMuted)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
											[
												SAssignNew(GearStatsText, STextBlock)
												.Font(Style.FontMicro)
												.ColorAndOpacity(P.IvorySoft)
												.AutoWrapText(true)
											]
										]
									]
								]

								// ---------------- PLAYING: APPEARANCE & CAMP STYLING
								+ SScrollBox::Slot()
								[
									SAssignNew(PlayingStylePanel, SVerticalBox)
									.Visibility(EVisibility::Collapsed)
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
									[
										SAssignNew(StyleCampNoticeBorder, SBorder)
										.BorderImage(&Style.NoticeInfoBrush)
										.Padding(FMargin(9.0f, 6.0f))
										[
											SAssignNew(StyleCampNoticeText, STextBlock)
											.Font(Style.FontSmall)
											.ColorAndOpacity(P.IvorySoft)
											.AutoWrapText(true)
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										PlayingLookEditor.Build(Style, &Owner, /*bCreator=*/false)
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 8.0f, 0.0f, 0.0f))
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
										[
											SAssignNew(StyleSaveBtn, SButton)
											.ButtonStyle(&Style.TealButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnSaveStyleClicked(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(0.0f, 4.0f))
												[
													SAssignNew(StyleSaveText, STextBlock)
													.Text(FText::FromString(TEXT("SAVE APPEARANCE  [ENTER]")))
													.Font(Style.FontTitle)
													.ColorAndOpacity(P.Ivory)
												]
											]
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										[
											SAssignNew(StyleRevertBtn, SButton)
											.ButtonStyle(&Style.BrassButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnRevertStyleClicked(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(8.0f, 4.0f))
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("REVERT [R]")))
													.Font(Style.FontLabel)
													.ColorAndOpacity(P.BrassBright)
												]
											]
										]
									]
								]
							]

							// Divider above Footer
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(SBox).HeightOverride(1.0f)
								[ SNew(SBorder).BorderImage(&Style.HairlineRuleBrush).Padding(0.0f) ]
							]

							// Shared Footer (keyboard legend + deliberate 2-step Sign Out in Playing)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(12.0f, 6.0f, 10.0f, 7.0f))
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.FillWidth(1.0f)
								.VAlign(VAlign_Center)
								[
									SAssignNew(FooterHintText, STextBlock)
									.Font(Style.FontMicro)
									.ColorAndOpacity(P.IvoryMuted)
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f))
								[
									SAssignNew(SignOutCancelBtn, SButton)
									.ButtonStyle(&Style.SubtleButtonStyle)
									.IsFocusable(false)
									.Visibility(EVisibility::Collapsed)
									.OnClicked_Lambda([this]() { if (Owner) Owner->OnSignOutCancelClicked(); return FReply::Handled(); })
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("KEEP PLAYING")))
										.Font(Style.FontMicro)
										.ColorAndOpacity(P.IvorySoft)
									]
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
								[
									SAssignNew(SignOutBtn, SButton)
									.ButtonStyle(&Style.SubtleButtonStyle)
									.IsFocusable(false)
									.Visibility(EVisibility::Collapsed)
									.OnClicked_Lambda([this]() { if (Owner) Owner->OnSignOutClicked(); return FReply::Handled(); })
									[
										SAssignNew(SignOutBtnText, STextBlock)
										.Text(FText::FromString(TEXT("SIGN OUT")))
										.Font(Style.FontLabel)
										.ColorAndOpacity(P.IvoryMuted)
									]
								]
							]
						]
					]
				]
			]
		];

		SetVisibility(EVisibility::Collapsed);
	}

	virtual bool SupportsKeyboardFocus() const override { return true; }

	virtual FReply OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override
	{
		if (!Owner) return SCompoundWidget::OnPreviewKeyDown(MyGeometry, InKeyEvent);
		const FKey Key = InKeyEvent.GetKey();

		// While typing in Create Name box, only intercept Escape/Tab to blur back to traits.
		if (IsCreateNameFocused())
		{
			if ((Key == EKeys::Escape || Key == EKeys::Tab) && !InKeyEvent.IsRepeat())
			{
				BlurNameBox();
				Owner->MarkInputConsumedThisFrame();
				return FReply::Handled();
			}
			return SCompoundWidget::OnPreviewKeyDown(MyGeometry, InKeyEvent);
		}

		// Tab inside open Playing sheet switches between Gear & Bag and Appearance.
		if (Key == EKeys::Tab && !InKeyEvent.IsRepeat() && Owner->bSheetOpen)
		{
			const CalyxProfileUI::ESheetTab Next = (Owner->ActiveTab == CalyxProfileUI::ESheetTab::Gear)
				? CalyxProfileUI::ESheetTab::Appearance
				: CalyxProfileUI::ESheetTab::Gear;
			Owner->OnSwitchTab(Next);
			Owner->MarkInputConsumedThisFrame();
			return FReply::Handled();
		}

		if (Key == EKeys::Escape && !InKeyEvent.IsRepeat() && Owner->bSheetOpen)
		{
			if (Owner->bSignOutConfirm) Owner->OnSignOutCancelClicked();
			else Owner->OnCloseSheetClicked();
			Owner->MarkInputConsumedThisFrame();
			return FReply::Handled();
		}

		return SCompoundWidget::OnPreviewKeyDown(MyGeometry, InKeyEvent);
	}

	void SetScale(float NewScale) { CurrentScale = NewScale; }

	bool IsCreateNameFocused() const
	{
		return CreateNameInput.IsValid() && CreateNameInput->HasKeyboardFocus();
	}

	bool HasAnyPanelFocus() const
	{
		if (!FSlateApplication::IsInitialized()) return false;
		return FSlateApplication::Get().HasFocusedDescendants(AsShared()) || HasKeyboardFocus();
	}

	void BlurNameBox()
	{
		if (FSlateApplication::IsInitialized() && IsCreateNameFocused())
		{
			FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
		}
	}

	void SyncCreateNameText(const FString& Value)
	{
		if (CreateNameInput.IsValid() && CreateNameInput->GetText().ToString() != Value)
		{
			bSuppressNameEvent = true;
			CreateNameInput->SetText(FText::FromString(Value));
			bSuppressNameEvent = false;
		}
	}

	void RequestDeferredFocusName(int32 UserIndex)
	{
		PendingFocusUserIndex = UserIndex;
		PendingFocusAttempts = 0;
		if (!DeferredFocusTimer.IsValid())
		{
			DeferredFocusTimer = RegisterActiveTimer(
				0.0f,
				FWidgetActiveTimerDelegate::CreateSP(this, &SCalyxProfileOverlay::HandleDeferredFocusTimer));
		}
	}

	void CancelDeferredFocus()
	{
		PendingFocusAttempts = 0;
		if (DeferredFocusTimer.IsValid())
		{
			UnRegisterActiveTimer(DeferredFocusTimer.ToSharedRef());
			DeferredFocusTimer.Reset();
		}
	}

	void UpdateAll(
		const FCalyxProfilePanel::FImpl& State,
		const UCalyxProfileComponent& Profile,
		bool bUsingBow)
	{
		const ECalProfileStep Step = Profile.Step();
		const bool bVisible = Profile.Enabled() && (!Profile.Playing() || State.bSheetOpen);
		if (!bVisible)
		{
			if (LastSyncKey.bValid)
			{
				LastSyncKey.bValid = false;
				SetVisibility(EVisibility::Collapsed);
			}
			return;
		}

		// Dirty-check snapshot so idle frames while orbiting the 3D Seeker allocate nothing.
		const FCalProgress& Saved = Profile.Progress();
		CalyxProfileUI::FUiSyncKey Key;
		Key.bValid = true;
		Key.Step = Step;
		Key.LocalSlot = Profile.LocalSlot();
		Key.Revision = Saved.Revision;
		Key.ItemCount = Saved.Items.Num();
		Key.XP = Saved.XP;
		Key.SpearXP = Saved.SpearXP;
		Key.BowXP = Saved.BowXP;
		Key.Shards = Saved.Shards;
		Key.Salvage = Saved.Salvage;
		Key.SavedLook = Saved.Look;
		Key.WornOutfit = Profile.Worn();
		Key.SavedName = Saved.Name;
		Key.ServerNotice = Profile.Notice();
		Key.LocalNotice = State.LocalNotice;
		Key.bLocalNoticeError = State.bLocalNoticeError;
		Key.bBusy = Profile.Busy();
		Key.bAtCamp = Profile.AtCamp();
		Key.bUsingBow = bUsingBow;
		Key.bSheetOpen = State.bSheetOpen;
		Key.ActiveTab = State.ActiveTab;
		Key.bPreviewActive = State.bPreviewActive;
		Key.DraftKind = State.DraftKind;
		Key.SelectedItemId = State.SelectedItemId;
		Key.SelectedEquipSlot = State.SelectedEquipSlot;
		Key.DraftItemId = State.DraftItemId;
		Key.DraftSlot = State.DraftSlot;
		Key.KeyboardGridIndex = State.KeyboardGridIndex;
		Key.SelectedChooseSlot = State.SelectedChooseSlot;
		Key.CreateDraftName = State.CreateDraftName;
		Key.CreateDraftLook = State.CreateDraftLook;
		Key.CreatePresetIndex = State.CreatePresetIndex;
		Key.CreateFocusedRow = State.CreateFocusedRow;
		Key.DraftStyle = State.DraftStyle;
		Key.StylePresetIndex = State.StylePresetIndex;
		Key.StyleFocusedRow = State.StyleFocusedRow;
		Key.bSignOutConfirm = State.bSignOutConfirm;
		Key.CamPreset = State.CamPreset;

		if (Key == LastSyncKey)
		{
			return;
		}
		LastSyncKey = MoveTemp(Key);

		const CalyxProfileUI::FPalette& P = Style.Colors;
		SetVisibility(EVisibility::SelfHitTestInvisible);

		const bool bShowStage = State.WantsPreviewCamera(&Profile);
		if (StageCapture.IsValid()) StageCapture->SetVisibility(bShowStage ? EVisibility::Visible : EVisibility::Collapsed);
		if (CameraBarBorder.IsValid()) CameraBarBorder->SetVisibility(bShowStage ? EVisibility::Visible : EVisibility::Collapsed);
		if (StageStatusPill.IsValid()) StageStatusPill->SetVisibility(bShowStage ? EVisibility::Visible : EVisibility::Collapsed);

		// Camera bar active preset + helmet label
		if (bShowStage)
		{
			CamFullBtn->SetButtonStyle(State.CamPreset == CalyxProfileUI::ECamPreset::Full ? &Style.TealButtonStyle : &Style.SubtleButtonStyle);
			CamTorsoBtn->SetButtonStyle(State.CamPreset == CalyxProfileUI::ECamPreset::Torso ? &Style.TealButtonStyle : &Style.SubtleButtonStyle);
			CamFaceBtn->SetButtonStyle(State.CamPreset == CalyxProfileUI::ECamPreset::Face ? &Style.TealButtonStyle : &Style.SubtleButtonStyle);

			const bool bHelmetHidden = (Step == ECalProfileStep::Create)
				? State.CreateDraftLook.bHideHelmet
				: (State.DraftKind == CalyxProfileUI::EDraftKind::Style ? State.DraftStyle.bHideHelmet : Saved.Look.bHideHelmet);
			CamHelmetBtn->SetButtonStyle(bHelmetHidden ? &Style.BrassButtonStyle : &Style.SubtleButtonStyle);
			CamHelmetText->SetText(FText::FromString(bHelmetHidden ? TEXT("HELMET: HIDDEN") : TEXT("HELMET: SHOWN")));
			CamHelmetText->SetColorAndOpacity(bHelmetHidden ? P.BrassBright : P.IvorySoft);
		}

		const bool bBusy = Profile.Busy();
		const bool bDraftActive = (Step == ECalProfileStep::Create) || (Step == ECalProfileStep::Playing && State.bPreviewActive);

		// Stage status pill
		if (bShowStage)
		{
			if (Step == ECalProfileStep::Create)
			{
				StageStatusPill->SetBorderImage(&Style.PillDraftBrush);
				StageStatusGlyph->SetColorAndOpacity(P.BrassBright);
				const FString ShownName = State.CreateDraftName.IsEmpty() ? TEXT("Unnamed Seeker") : State.CreateDraftName;
				StageStatusTitle->SetText(FText::FromString(ShownName));
				StageStatusBadgeBorder->SetBorderImage(&Style.BadgeDraftBrush);
				StageStatusBadgeText->SetText(FText::FromString(TEXT("NEW DRAFT \u00B7 UNSAVED")));
				StageStatusBadgeText->SetColorAndOpacity(P.BrassBright);
			}
			else if (Step == ECalProfileStep::Ready)
			{
				StageStatusPill->SetBorderImage(&Style.PillSavedBrush);
				StageStatusGlyph->SetColorAndOpacity(P.TealBright);
				StageStatusTitle->SetText(FText::FromString(Saved.Name));
				StageStatusBadgeBorder->SetBorderImage(&Style.BadgeSavedBrush);
				StageStatusBadgeText->SetText(FText::FromString(FString::Printf(TEXT("LV %d \u00B7 SAVED"), CalyxGear::Level(Saved.XP))));
				StageStatusBadgeText->SetColorAndOpacity(P.TealBright);
			}
			else if (bDraftActive)
			{
				StageStatusPill->SetBorderImage(&Style.PillDraftBrush);
				StageStatusGlyph->SetColorAndOpacity(P.BrassBright);
				StageStatusTitle->SetText(FText::FromString(Saved.Name));
				StageStatusBadgeBorder->SetBorderImage(&Style.BadgeDraftBrush);
				StageStatusBadgeText->SetText(FText::FromString(TEXT("DRAFT PREVIEW \u00B7 UNSAVED  [R] REVERT")));
				StageStatusBadgeText->SetColorAndOpacity(P.BrassBright);
			}
			else
			{
				StageStatusPill->SetBorderImage(&Style.PillSavedBrush);
				StageStatusGlyph->SetColorAndOpacity(P.TealBright);
				StageStatusTitle->SetText(FText::FromString(Saved.Name));
				StageStatusBadgeBorder->SetBorderImage(&Style.BadgeSavedBrush);
				StageStatusBadgeText->SetText(FText::FromString(bBusy ? TEXT("SAVING...") : TEXT("SAVED OUTFIT")));
				StageStatusBadgeText->SetColorAndOpacity(bBusy ? P.BrassBright : P.TealBright);
			}
		}

		// Top rule & Header
		const bool bHasError = (Step == ECalProfileStep::Failed)
			|| !Profile.Notice().IsEmpty()
			|| (!State.LocalNotice.IsEmpty() && State.bLocalNoticeError);
		TopRuleBorder->SetBorderImage(bHasError
			? static_cast<const FSlateBrush*>(&Style.EmberRuleBrush)
			: (bDraftActive ? static_cast<const FSlateBrush*>(&Style.BrassRuleBrush) : static_cast<const FSlateBrush*>(&Style.TealRuleBrush)));

		const FString SlotBadge = Profile.LocalSlot() > 0
			? FString::Printf(TEXT("ON THIS PC \u00B7 SLOT %d"), Profile.LocalSlot())
			: TEXT("ON THIS PC");
		HeaderBadgeText->SetText(FText::FromString(SlotBadge));

		switch (Step)
		{
		case ECalProfileStep::Choose:  HeaderTitleText->SetText(FText::FromString(TEXT("LOCAL PROFILES"))); break;
		case ECalProfileStep::Loading: HeaderTitleText->SetText(FText::FromString(TEXT("LOADING PROFILE"))); break;
		case ECalProfileStep::Create:  HeaderTitleText->SetText(FText::FromString(TEXT("CREATE SEEKER"))); break;
		case ECalProfileStep::Ready:   HeaderTitleText->SetText(FText::FromString(TEXT("SEEKER READY"))); break;
		case ECalProfileStep::Failed:  HeaderTitleText->SetText(FText::FromString(TEXT("PROFILE ERROR"))); break;
		case ECalProfileStep::Playing: HeaderTitleText->SetText(FText::FromString(TEXT("CHARACTER & BAG"))); break;
		default: break;
		}

		HeaderCloseBtn->SetVisibility(Step == ECalProfileStep::Playing ? EVisibility::Visible : EVisibility::Collapsed);
		PlayingTabBarBox->SetVisibility(Step == ECalProfileStep::Playing ? EVisibility::Visible : EVisibility::Collapsed);

		// Shared Notice Banner
		FString BannerMsg;
		bool bBannerError = false;
		if (!Profile.Notice().IsEmpty() && Step != ECalProfileStep::Failed)
		{
			BannerMsg = Profile.Notice();
			bBannerError = true;
		}
		else if (!State.LocalNotice.IsEmpty())
		{
			BannerMsg = State.LocalNotice;
			bBannerError = State.bLocalNoticeError;
		}
		else if (bBusy && Step != ECalProfileStep::Loading)
		{
			BannerMsg = TEXT("Saving changes on this PC...");
			bBannerError = false;
		}

		if (BannerMsg.IsEmpty())
		{
			NoticeBorder->SetVisibility(EVisibility::Collapsed);
		}
		else
		{
			NoticeBorder->SetVisibility(EVisibility::Visible);
			NoticeBorder->SetBorderImage(bBannerError ? &Style.NoticeErrorBrush : &Style.NoticeInfoBrush);
			NoticeGlyph->SetColorAndOpacity(bBannerError ? P.EmberBright : P.TealBright);
			NoticeText->SetText(FText::FromString(BannerMsg));
		}

		// Phase panels visibility
		ChoosePanel->SetVisibility(Step == ECalProfileStep::Choose ? EVisibility::Visible : EVisibility::Collapsed);
		LoadingPanel->SetVisibility(Step == ECalProfileStep::Loading ? EVisibility::Visible : EVisibility::Collapsed);
		FailedPanel->SetVisibility(Step == ECalProfileStep::Failed ? EVisibility::Visible : EVisibility::Collapsed);
		CreatePanel->SetVisibility(Step == ECalProfileStep::Create ? EVisibility::Visible : EVisibility::Collapsed);
		ReadyPanel->SetVisibility(Step == ECalProfileStep::Ready ? EVisibility::Visible : EVisibility::Collapsed);
		PlayingGearPanel->SetVisibility(Step == ECalProfileStep::Playing && State.ActiveTab == CalyxProfileUI::ESheetTab::Gear ? EVisibility::Visible : EVisibility::Collapsed);
		PlayingStylePanel->SetVisibility(Step == ECalProfileStep::Playing && State.ActiveTab == CalyxProfileUI::ESheetTab::Appearance ? EVisibility::Visible : EVisibility::Collapsed);

		// Phase-specific sync
		if (Step == ECalProfileStep::Choose)
		{
			SyncChoose(State, bBusy);
		}
		else if (Step == ECalProfileStep::Loading)
		{
			LoadingTitleText->SetText(FText::FromString(Profile.LocalSlot() > 0
				? FString::Printf(TEXT("OPENING SLOT %d..."), Profile.LocalSlot())
				: TEXT("OPENING LOCAL PROFILE...")));
		}
		else if (Step == ECalProfileStep::Failed)
		{
			const FString Err = Profile.Notice().IsEmpty()
				? TEXT("Could not open or commit this local profile. Retry or pick another slot.")
				: Profile.Notice();
			FailedMessageText->SetText(FText::FromString(Err));
			FailedRetryBtn->SetEnabled(!bBusy);
			FailedSignOutBtn->SetEnabled(!bBusy);
		}
		else if (Step == ECalProfileStep::Create)
		{
			SyncCreate(State, bBusy);
		}
		else if (Step == ECalProfileStep::Ready)
		{
			SyncReady(Saved, bUsingBow, bBusy);
		}
		else if (Step == ECalProfileStep::Playing)
		{
			SyncPlayingHeader(State, Profile);
			if (State.ActiveTab == CalyxProfileUI::ESheetTab::Gear)
			{
				SyncPlayingGear(State, Profile, Saved, bUsingBow, bBusy);
			}
			else
			{
				SyncPlayingStyle(State, Profile, Saved, bBusy);
			}
		}

		SyncFooter(State, Step, bBusy);
	}

private:
	struct FEquipSlotWidget
	{
		ECalSlot Slot = ECalSlot::None;
		TSharedPtr<SButton> Button;
		TSharedPtr<STextBlock> SlotText;
		TSharedPtr<STextBlock> TagText;
		TSharedPtr<STextBlock> NameText;
		TSharedPtr<STextBlock> SubText;
	};

	struct FBagCellWidget
	{
		TSharedPtr<SButton> Button;
		TSharedPtr<STextBlock> TopLeftText;
		TSharedPtr<STextBlock> TopRightText;
		TSharedPtr<STextBlock> NameText;
		TSharedPtr<STextBlock> BottomText;
	};

	void SyncChoose(const FCalyxProfilePanel::FImpl& State, bool bBusy)
	{
		const CalyxProfileUI::FPalette& P = Style.Colors;
		for (int32 i = 0; i < ChooseSlotButtons.Num(); ++i)
		{
			const bool bSel = (i + 1 == State.SelectedChooseSlot);
			ChooseSlotButtons[i]->SetEnabled(!bBusy);
			ChooseSlotButtons[i]->SetButtonStyle(bSel ? &Style.SlotSelectedButtonStyle : &Style.SlotButtonStyle);
			ChooseSlotLabels[i]->SetColorAndOpacity(bSel ? P.TealBright : P.Ivory);
		}
		ChooseOpenBtn->SetEnabled(!bBusy);
		ChooseOpenText->SetText(FText::FromString(FString::Printf(TEXT("OPEN SLOT %d  [ENTER]"), State.SelectedChooseSlot)));
	}

	void SyncCreate(const FCalyxProfilePanel::FImpl& State, bool bBusy)
	{
		const CalyxProfileUI::FPalette& P = Style.Colors;
		SyncCreateNameText(State.CreateDraftName);

		FString Clean, Key, Err;
		const bool bNameOk = CalyxGear::CheckName(State.CreateDraftName, Clean, Key, Err);
		if (State.CreateDraftName.IsEmpty())
		{
			CreateNameHintText->SetText(FText::FromString(TEXT("Letters, spaces, apostrophe or hyphen (3\u201320 characters).")));
			CreateNameHintText->SetColorAndOpacity(P.IvoryMuted);
		}
		else if (bNameOk)
		{
			CreateNameHintText->SetText(FText::FromString(FString::Printf(TEXT("\u2713 Valid name: %s"), *Clean)));
			CreateNameHintText->SetColorAndOpacity(P.TealBright);
		}
		else
		{
			CreateNameHintText->SetText(FText::FromString(Err.IsEmpty() ? TEXT("Name must be 3\u201320 letters.") : Err));
			CreateNameHintText->SetColorAndOpacity(P.EmberBright);
		}

		CreateLookEditor.Sync(Style, State.CreateDraftLook, State.CreatePresetIndex, State.CreateFocusedRow, /*bAllowBodyTraits=*/true, bBusy);
		CreateSubmitBtn->SetEnabled(!bBusy && bNameOk);
		CreateSubmitText->SetText(FText::FromString(bBusy ? TEXT("CREATING...") : TEXT("CREATE SEEKER  [ENTER]")));
		CreateBackBtn->SetEnabled(!bBusy);
	}

	void SyncReady(const FCalProgress& Saved, bool bUsingBow, bool bBusy)
	{
		const int32 Lv = CalyxGear::Level(Saved.XP);
		const int32 CurXp = CalyxGear::LevelXP(Lv);
		const int32 NextXp = (Lv < CalyxGear::MaxLevel) ? CalyxGear::LevelXP(Lv + 1) : CurXp;
		const float XpFrac = (Lv >= CalyxGear::MaxLevel || NextXp <= CurXp)
			? 1.0f
			: FMath::Clamp(float(Saved.XP - CurXp) / float(NextXp - CurXp), 0.0f, 1.0f);
		if (ReadyXpFillBox.IsValid()) ReadyXpFillBox->SetWidthOverride(CalyxProfileUI::XpBarWidth * XpFrac);

		ReadyNameText->SetText(FText::FromString(Saved.Name));
		ReadyLevelText->SetText(FText::FromString(FString::Printf(TEXT("LV %d"), Lv)));
		ReadyXpDetailText->SetText(FText::FromString(Lv >= CalyxGear::MaxLevel
			? FString::Printf(TEXT("MAX LEVEL  \u00B7  %d Shards  \u00B7  %d Salvage  \u00B7  Bag %d/%d"), Saved.Shards, Saved.Salvage, CalyxGear::BagCount(Saved), CalyxGear::BagSize)
			: FString::Printf(TEXT("XP %d / %d  \u00B7  %d Shards  \u00B7  %d Salvage  \u00B7  Bag %d/%d"), Saved.XP, NextXp, Saved.Shards, Saved.Salvage, CalyxGear::BagCount(Saved), CalyxGear::BagSize)));

		ReadyWeaponsText->SetText(FText::FromString(FString::Printf(
			TEXT("Arc-Spear M.%d  \u00B7  Hunter Bow M.%d%s"),
			CalyxGear::Mastery(Saved.SpearXP),
			CalyxGear::Mastery(Saved.BowXP),
			Saved.Look.bHideHelmet ? TEXT("  \u00B7  Helmet Hidden") : TEXT(""))));

		static const ECalSlot ArmorSlots[5] = { ECalSlot::Head, ECalSlot::Chest, ECalSlot::Gloves, ECalSlot::Legs, ECalSlot::Back };
		for (int32 i = 0; i < 5; ++i)
		{
			const FCalItemRow* Row = CalyxGear::Worn(Saved, ArmorSlots[i]);
			if (Row)
			{
				const FCalItemInfo& Info = CalyxGear::Info(Row->Kind);
				FString Line = FString::Printf(TEXT("%s  (%s, +%d Arm)"), CalyxProfileUI::SafeText(Info.Name), CalyxProfileUI::WeightName(Info.Weight), Info.Armor);
				if (Info.Sockets > 0)
				{
					Line += FString::Printf(TEXT("  %s"), *CalyxProfileUI::SocketPipsText(Row->Coils.Num(), Info.Sockets));
				}
				ReadyArmorTexts[i]->SetText(FText::FromString(Line));
				ReadyArmorTexts[i]->SetColorAndOpacity(CalyxProfileUI::RarityColor(Style.Colors, Info.Rarity));
			}
			else
			{
				ReadyArmorTexts[i]->SetText(FText::FromString(TEXT("Base Layer")));
				ReadyArmorTexts[i]->SetColorAndOpacity(Style.Colors.IvoryMuted);
			}
		}

		const FCalGearStats Stats = CalyxGear::Stats(Saved, bUsingBow);
		ReadyStatsText->SetText(FText::FromString(CalyxProfileUI::BuildDerivedStatsLine(Stats)));

		ReadyEnterBtn->SetEnabled(!bBusy);
		ReadyChangeSlotBtn->SetEnabled(!bBusy);
	}

	void SyncPlayingHeader(const FCalyxProfilePanel::FImpl& State, const UCalyxProfileComponent& Profile)
	{
		const CalyxProfileUI::FPalette& P = Style.Colors;
		const bool bGearTab = State.ActiveTab == CalyxProfileUI::ESheetTab::Gear;
		TabGearBtn->SetButtonStyle(bGearTab ? &Style.TabActiveButtonStyle : &Style.TabIdleButtonStyle);
		TabStyleBtn->SetButtonStyle(!bGearTab ? &Style.TabActiveButtonStyle : &Style.TabIdleButtonStyle);
		TabStyleText->SetText(FText::FromString(Profile.AtCamp() ? TEXT("APPEARANCE \u25C6") : TEXT("APPEARANCE")));
		TabStyleText->SetColorAndOpacity(!bGearTab ? P.Ivory : (Profile.AtCamp() ? P.BrassBright : P.IvorySoft));

		const bool bAtCamp = Profile.AtCamp();
		CampBadgeBorder->SetBorderImage(bAtCamp ? &Style.BadgeSavedBrush : &Style.WellBrush);
		CampBadgeText->SetText(FText::FromString(bAtCamp ? TEXT("SUNREACH CAMP") : TEXT("IN FIELD")));
		CampBadgeText->SetColorAndOpacity(bAtCamp ? P.TealBright : P.IvoryMuted);
	}

	void SyncPlayingGear(
		const FCalyxProfilePanel::FImpl& State,
		const UCalyxProfileComponent& Profile,
		const FCalProgress& Saved,
		bool bUsingBow,
		bool bBusy)
	{
		const CalyxProfileUI::FPalette& P = Style.Colors;
		const int32 Lv = CalyxGear::Level(Saved.XP);
		const int32 CurXp = CalyxGear::LevelXP(Lv);
		const int32 NextXp = (Lv < CalyxGear::MaxLevel) ? CalyxGear::LevelXP(Lv + 1) : CurXp;
		const float XpFrac = (Lv >= CalyxGear::MaxLevel || NextXp <= CurXp)
			? 1.0f
			: FMath::Clamp(float(Saved.XP - CurXp) / float(NextXp - CurXp), 0.0f, 1.0f);
		if (GearXpFillBox.IsValid()) GearXpFillBox->SetWidthOverride(CalyxProfileUI::XpBarWidth * XpFrac);

		GearNameText->SetText(FText::FromString(Saved.Name));
		GearLevelText->SetText(FText::FromString(Lv >= CalyxGear::MaxLevel
			? FString::Printf(TEXT("LV %d MAX"), Lv)
			: FString::Printf(TEXT("LV %d  (%d/%d XP)"), Lv, Saved.XP, NextXp)));
		GearCurrencyText->SetText(FText::FromString(FString::Printf(TEXT("%d SHARDS  \u00B7  %d SALVAGE"), Saved.Shards, Saved.Salvage)));

		auto SkillPips = [&Profile](bool bBow, int32 WeaponXP)
		{
			FString S;
			for (int32 i = 0; i < 4; ++i)
			{
				const bool bUnlocked = Profile.AllowsSkill(bBow, i) || CalyxGear::SkillUnlocked(WeaponXP, i);
				S += bUnlocked ? TEXT("\u25CF") : TEXT("\u25CB");
			}
			return S;
		};
		GearMasteryText->SetText(FText::FromString(FString::Printf(
			TEXT("SPEAR M.%d %s   \u00B7   BOW M.%d %s   \u00B7   [5] SALVE"),
			CalyxGear::Mastery(Saved.SpearXP), *SkillPips(false, Saved.SpearXP),
			CalyxGear::Mastery(Saved.BowXP), *SkillPips(true, Saved.BowXP))));

		const bool bHasEquipDraft = (State.DraftKind == CalyxProfileUI::EDraftKind::EquipItem || State.DraftKind == CalyxProfileUI::EDraftKind::UnequipSlot) && State.bPreviewActive;
		GearEquipStateHint->SetText(FText::FromString(bHasEquipDraft ? TEXT("AMBER = DRAFT PREVIEW (UNSAVED)") : TEXT("TEAL = SAVED EQUIPPED")));
		GearEquipStateHint->SetColorAndOpacity(bHasEquipDraft ? P.BrassBright : P.TealBright);

		ECalSlot DraftAffectedSlot = ECalSlot::None;
		if (bHasEquipDraft)
		{
			if (State.DraftKind == CalyxProfileUI::EDraftKind::UnequipSlot)
			{
				DraftAffectedSlot = State.DraftSlot;
			}
			else if (const FCalItemRow* DraftRow = CalyxGear::Find(Saved, State.DraftItemId))
			{
				DraftAffectedSlot = CalyxGear::Info(DraftRow->Kind).Slot;
			}
		}

		// Sync 7 equipped slots
		for (int32 i = 0; i < EquipSlots.Num(); ++i)
		{
			FEquipSlotWidget& W = EquipSlots[i];
			const FCalItemRow* WornRow = CalyxGear::Worn(Saved, W.Slot);
			const bool bIsSelected = (State.SelectedEquipSlot == W.Slot) || (WornRow && State.SelectedItemId == WornRow->Id);
			const bool bIsDraftSlot = (DraftAffectedSlot == W.Slot);
			const bool bIsWeapon = (W.Slot == ECalSlot::Spear || W.Slot == ECalSlot::Bow);
			const bool bIsActiveWeapon = (W.Slot == ECalSlot::Spear && !bUsingBow) || (W.Slot == ECalSlot::Bow && bUsingBow);

			if (bIsDraftSlot) W.Button->SetButtonStyle(&Style.CellDraftButtonStyle);
			else if (bIsSelected) W.Button->SetButtonStyle(&Style.CellSelectedButtonStyle);
			else if (WornRow) W.Button->SetButtonStyle(&Style.CellSavedButtonStyle);
			else W.Button->SetButtonStyle(&Style.CellButtonStyle);

			if (WornRow)
			{
				const FCalItemInfo& Info = CalyxGear::Info(WornRow->Kind);
				W.NameText->SetText(FText::FromString(CalyxProfileUI::ShortItemLabel(WornRow->Kind)));
				W.NameText->SetColorAndOpacity(CalyxProfileUI::RarityColor(P, Info.Rarity));
				if (bIsDraftSlot)
				{
					W.TagText->SetText(FText::FromString(TEXT("DRAFT")));
					W.TagText->SetColorAndOpacity(P.BrassBright);
				}
				else if (bIsWeapon)
				{
					W.TagText->SetText(FText::FromString(bIsActiveWeapon ? TEXT("ACTIVE") : TEXT("STOWED")));
					W.TagText->SetColorAndOpacity(bIsActiveWeapon ? P.TealBright : P.IvoryMuted);
				}
				else
				{
					W.TagText->SetText(FText::FromString(CalyxProfileUI::WeightLetter(Info.Weight)));
					W.TagText->SetColorAndOpacity(P.TealBright);
				}

				if (bIsWeapon)
				{
					W.SubText->SetText(FText::FromString(FString::Printf(TEXT("Pwr %d  %s"), Info.Power, *CalyxProfileUI::SocketPipsText(WornRow->Coils.Num(), Info.Sockets))));
				}
				else if (Info.Sockets > 0)
				{
					W.SubText->SetText(FText::FromString(FString::Printf(TEXT("Arm %d %s"), Info.Armor, *CalyxProfileUI::SocketPipsText(WornRow->Coils.Num(), Info.Sockets))));
				}
				else
				{
					W.SubText->SetText(FText::FromString(FString::Printf(TEXT("Arm %d"), Info.Armor)));
				}
			}
			else
			{
				W.NameText->SetText(FText::FromString(TEXT("Base")));
				W.NameText->SetColorAndOpacity(P.IvoryMuted);
				W.TagText->SetText(FText::FromString(bIsDraftSlot ? TEXT("DRAFT") : TEXT("")));
				W.TagText->SetColorAndOpacity(P.BrassBright);
				W.SubText->SetText(FText::FromString(TEXT("Empty")));
			}
		}

		// Collect bag items in deterministic order
		TArray<const FCalItemRow*> BagRows;
		BagRows.Reserve(CalyxGear::BagSize);
		for (const FCalItemRow& Row : Saved.Items)
		{
			if (Row.Equipped == ECalSlot::None && Row.Kind != ECalItem::None)
			{
				BagRows.Add(&Row);
			}
		}

		GearBagCountText->SetText(FText::FromString(FString::Printf(TEXT("%d / %d SLOTS"), BagRows.Num(), CalyxGear::BagSize)));

		for (int32 i = 0; i < BagCells.Num(); ++i)
		{
			FBagCellWidget& Cell = BagCells[i];
			if (i < BagRows.Num())
			{
				const FCalItemRow& Row = *BagRows[i];
				const FCalItemInfo& Info = CalyxGear::Info(Row.Kind);
				const bool bIsSelected = (State.SelectedItemId == Row.Id);
				const bool bIsDraftItem = (State.DraftKind == CalyxProfileUI::EDraftKind::EquipItem && State.bPreviewActive && State.DraftItemId == Row.Id);
				const bool bMeetsLevel = Lv >= Info.Level;

				if (bIsDraftItem) Cell.Button->SetButtonStyle(&Style.CellDraftButtonStyle);
				else if (bIsSelected) Cell.Button->SetButtonStyle(&Style.CellSelectedButtonStyle);
				else Cell.Button->SetButtonStyle(&Style.CellButtonStyle);

				Cell.TopLeftText->SetText(FText::FromString(CalyxProfileUI::SlotTagShort(Row.Kind, Info.Slot)));
				Cell.TopLeftText->SetColorAndOpacity(bIsDraftItem ? P.BrassBright : P.IvoryMuted);

				if (Row.Quantity > 1)
				{
					Cell.TopRightText->SetText(FText::FromString(FString::Printf(TEXT("\u00D7%d"), Row.Quantity)));
					Cell.TopRightText->SetColorAndOpacity(P.BrassBright);
				}
				else if (Info.Sockets > 0)
				{
					Cell.TopRightText->SetText(FText::FromString(CalyxProfileUI::SocketPipsText(Row.Coils.Num(), Info.Sockets)));
					Cell.TopRightText->SetColorAndOpacity(P.TealBright);
				}
				else if (Info.Weight != ECalWeight::None)
				{
					Cell.TopRightText->SetText(FText::FromString(CalyxProfileUI::WeightLetter(Info.Weight)));
					Cell.TopRightText->SetColorAndOpacity(P.IvorySoft);
				}
				else
				{
					Cell.TopRightText->SetText(FText::GetEmpty());
				}

				Cell.NameText->SetText(FText::FromString(CalyxProfileUI::ShortItemLabel(Row.Kind)));
				Cell.NameText->SetColorAndOpacity(bMeetsLevel ? CalyxProfileUI::RarityColor(P, Info.Rarity) : P.EmberBright);

				if (bIsDraftItem)
				{
					Cell.BottomText->SetText(FText::FromString(TEXT("DRAFT")));
					Cell.BottomText->SetColorAndOpacity(P.BrassBright);
				}
				else if (!bMeetsLevel)
				{
					Cell.BottomText->SetText(FText::FromString(FString::Printf(TEXT("Req Lv%d"), Info.Level)));
					Cell.BottomText->SetColorAndOpacity(P.EmberBright);
				}
				else if (Info.Armor > 0)
				{
					Cell.BottomText->SetText(FText::FromString(FString::Printf(TEXT("+%d Arm"), Info.Armor)));
					Cell.BottomText->SetColorAndOpacity(P.IvoryMuted);
				}
				else if (Info.Power > 0)
				{
					Cell.BottomText->SetText(FText::FromString(FString::Printf(TEXT("+%d Pwr"), Info.Power)));
					Cell.BottomText->SetColorAndOpacity(P.IvoryMuted);
				}
				else if (Row.Kind == ECalItem::HealingSalve)
				{
					Cell.BottomText->SetText(FText::FromString(FString::Printf(TEXT("+%d HP"), CalyxGear::SalveHeal)));
					Cell.BottomText->SetColorAndOpacity(P.TealBright);
				}
				else if (CalyxGear::IsCoil(Row.Kind))
				{
					Cell.BottomText->SetText(FText::FromString(TEXT("Socket")));
					Cell.BottomText->SetColorAndOpacity(P.TealBright);
				}
				else
				{
					Cell.BottomText->SetText(FText::GetEmpty());
				}
			}
			else
			{
				const bool bKbdEmpty = (State.KeyboardGridIndex == 7 + i);
				Cell.Button->SetButtonStyle(bKbdEmpty ? &Style.CellSelectedButtonStyle : &Style.CellButtonStyle);
				Cell.TopLeftText->SetText(FText::GetEmpty());
				Cell.TopRightText->SetText(FText::GetEmpty());
				Cell.NameText->SetText(FText::FromString(TEXT("\u00B7")));
				Cell.NameText->SetColorAndOpacity(CalyxProfileUI::WithAlpha(P.IvoryMuted, 0.32f));
				Cell.BottomText->SetText(FText::GetEmpty());
			}
		}

		SyncInspector(State, Profile, Saved, bUsingBow, bBusy, Lv);
	}

	void SyncInspector(
		const FCalyxProfilePanel::FImpl& State,
		const UCalyxProfileComponent& Profile,
		const FCalProgress& Saved,
		bool bUsingBow,
		bool bBusy,
		int32 PlayerLevel)
	{
		const CalyxProfileUI::FPalette& P = Style.Colors;
		const FCalGearStats SavedStats = CalyxGear::Stats(Saved, bUsingBow);

		PrimaryBtnAction = 0;
		SecondaryBtnAction = 0;
		InspPrimaryBtn->SetVisibility(EVisibility::Collapsed);
		InspSecondaryBtn->SetVisibility(EVisibility::Collapsed);
		InspSocketsText->SetVisibility(EVisibility::Collapsed);
		InspSkillsText->SetVisibility(EVisibility::Collapsed);
		InspCompareText->SetVisibility(EVisibility::Collapsed);
		InspReqErrorText->SetVisibility(EVisibility::Collapsed);
		for (int32 i = 0; i < SocketActionBtns.Num(); ++i)
		{
			SocketActionBtns[i]->SetVisibility(EVisibility::Collapsed);
		}

		const FCalItemRow* SelRow = State.SelectedItemId.IsValid() ? CalyxGear::Find(Saved, State.SelectedItemId) : nullptr;
		if (!SelRow && State.SelectedEquipSlot != ECalSlot::None)
		{
			SelRow = CalyxGear::Worn(Saved, State.SelectedEquipSlot);
		}

		if (!SelRow)
		{
			InspectorBorder->SetBorderImage(&Style.CardBrush);
			InspNameText->SetText(FText::FromString(State.SelectedEquipSlot != ECalSlot::None
				? FString::Printf(TEXT("%s \u2014 Base Layer"), CalyxProfileUI::SlotLabel(State.SelectedEquipSlot))
				: TEXT("Select an equipped piece or bag item to inspect and try on")));
			InspNameText->SetColorAndOpacity(P.IvorySoft);
			InspStateBadgeBorder->SetVisibility(EVisibility::Collapsed);
			InspMetaText->SetText(FText::FromString(TEXT("Click any bag armor to preview its 3D fit and stat changes before confirming.")));
			GearStatsTitle->SetText(FText::FromString(TEXT("ACTIVE STATS (SAVED)")));
			GearStatsTitle->SetColorAndOpacity(P.TealBright);
			GearStatsText->SetText(FText::FromString(CalyxProfileUI::BuildDerivedStatsLine(SavedStats)));
			return;
		}

		const FCalItemInfo& Info = CalyxGear::Info(SelRow->Kind);
		const bool bEquipped = (SelRow->Equipped != ECalSlot::None);
		const bool bIsCoil = CalyxGear::IsCoil(SelRow->Kind);
		const bool bIsSalve = (SelRow->Kind == ECalItem::HealingSalve);
		const bool bIsPreviewingThis = State.bPreviewActive
			&& ((State.DraftKind == CalyxProfileUI::EDraftKind::EquipItem && State.DraftItemId == SelRow->Id)
				|| (State.DraftKind == CalyxProfileUI::EDraftKind::UnequipSlot && bEquipped && State.DraftSlot == SelRow->Equipped));

		InspectorBorder->SetBorderImage(bIsPreviewingThis ? &Style.CardDraftBrush : (bEquipped ? &Style.CardSavedBrush : &Style.CardBrush));
		InspNameText->SetText(FText::FromString(CalyxProfileUI::SafeText(Info.Name)));
		InspNameText->SetColorAndOpacity(CalyxProfileUI::RarityColor(P, Info.Rarity));

		InspStateBadgeBorder->SetVisibility(EVisibility::Visible);
		if (bIsPreviewingThis)
		{
			InspStateBadgeBorder->SetBorderImage(&Style.BadgeDraftBrush);
			InspStateBadgeText->SetText(FText::FromString(bEquipped ? TEXT("DRAFT: REMOVING") : TEXT("DRAFT: TRYING ON")));
			InspStateBadgeText->SetColorAndOpacity(P.BrassBright);
		}
		else if (bEquipped)
		{
			InspStateBadgeBorder->SetBorderImage(&Style.BadgeSavedBrush);
			InspStateBadgeText->SetText(FText::FromString(TEXT("SAVED \u00B7 EQUIPPED")));
			InspStateBadgeText->SetColorAndOpacity(P.TealBright);
		}
		else
		{
			InspStateBadgeBorder->SetBorderImage(&Style.WellBrush);
			InspStateBadgeText->SetText(FText::FromString(TEXT("IN BAG")));
			InspStateBadgeText->SetColorAndOpacity(P.IvoryMuted);
		}

		// Meta line
		TArray<FString> Meta;
		Meta.Add(CalyxProfileUI::RarityName(Info.Rarity));
		if (Info.Slot != ECalSlot::None) Meta.Add(CalyxProfileUI::SlotLabel(Info.Slot));
		if (Info.Weight != ECalWeight::None) Meta.Add(FString::Printf(TEXT("%s Armor"), CalyxProfileUI::WeightName(Info.Weight)));
		Meta.Add(FString::Printf(TEXT("Req Lv %d%s"), Info.Level, PlayerLevel >= Info.Level ? TEXT("") : TEXT(" (Unmet)")));
		if (Info.Armor > 0) Meta.Add(FString::Printf(TEXT("Armor %d"), Info.Armor));
		if (Info.Power > 0) Meta.Add(FString::Printf(TEXT("Power %d"), Info.Power));
		if (SelRow->Quantity > 1) Meta.Add(FString::Printf(TEXT("Stack %d"), SelRow->Quantity));
		InspMetaText->SetText(FText::FromString(FString::Join(Meta, TEXT("  \u00B7  "))));

		// Socket readout
		if (Info.Sockets > 0)
		{
			TArray<FString> CoilNames;
			for (ECalItem C : SelRow->Coils) CoilNames.Add(CalyxProfileUI::SafeText(CalyxGear::Info(C).Name));
			const int32 OpenSockets = FMath::Max(0, Info.Sockets - SelRow->Coils.Num());
			FString Line = FString::Printf(TEXT("Sockets %s (%d/%d)"),
				*CalyxProfileUI::SocketPipsText(SelRow->Coils.Num(), Info.Sockets),
				SelRow->Coils.Num(), Info.Sockets);
			if (CoilNames.Num() > 0) Line += FString::Printf(TEXT("  \u00B7  %s"), *FString::Join(CoilNames, TEXT(", ")));
			if (OpenSockets > 0) Line += FString::Printf(TEXT("  \u00B7  %d open"), OpenSockets);
			InspSocketsText->SetVisibility(EVisibility::Visible);
			InspSocketsText->SetText(FText::FromString(Line));
		}

		// Weapon skill unlocks for Spear / Bow
		if (Info.Slot == ECalSlot::Spear || Info.Slot == ECalSlot::Bow)
		{
			const bool bItemBow = (Info.Slot == ECalSlot::Bow);
			const int32 WeaponXP = bItemBow ? Saved.BowXP : Saved.SpearXP;
			InspSkillsText->SetVisibility(EVisibility::Visible);
			InspSkillsText->SetText(FText::FromString(FString::Printf(
				TEXT("Mastery Lv %d  \u00B7  %s"),
				CalyxGear::Mastery(WeaponXP),
				*CalyxProfileUI::BuildWeaponSkillsLine(Profile, bItemBow, WeaponXP))));
		}

		// Comparative stat simulation + actions
		FCalGearStats ActiveShownStats = SavedStats;
		bool bShowingDraftStats = false;

		if (bIsSalve)
		{
			InspCompareText->SetVisibility(EVisibility::Visible);
			InspCompareText->SetText(FText::FromString(FString::Printf(TEXT("Restores %d HP immediately when wounded (Quick Key [5])."), CalyxGear::SalveHeal)));
			InspCompareText->SetColorAndOpacity(P.TealBright);

			FCalProgress TestSalve = Saved;
			FString SalveErr;
			const bool bSalveOk = CalyxGear::UseSalve(TestSalve, SalveErr);
			PrimaryBtnAction = 3;
			InspPrimaryBtn->SetVisibility(EVisibility::Visible);
			InspPrimaryBtn->SetEnabled(!bBusy && bSalveOk);
			InspPrimaryBtn->SetButtonStyle(&Style.TealButtonStyle);
			InspPrimaryText->SetText(FText::FromString(TEXT("USE SALVE  [5]")));
			if (!bSalveOk && !SalveErr.IsEmpty())
			{
				InspReqErrorText->SetVisibility(EVisibility::Visible);
				InspReqErrorText->SetText(FText::FromString(SalveErr));
			}
		}
		else if (bIsCoil)
		{
			int32 ActionIdx = 0;
			for (const FCalItemRow& Host : Saved.Items)
			{
				if (ActionIdx >= SocketActionBtns.Num()) break;
				const FCalItemInfo& HInfo = CalyxGear::Info(Host.Kind);
				if (HInfo.Sockets <= 0) continue;

				FCalProgress Test = Saved;
				FString Err;
				const bool bCanSock = CalyxGear::Socket(Test, Host.Id, SelRow->Id, Err);
				const FString Delta = bCanSock
					? CalyxProfileUI::BuildStatComparisonSummary(SavedStats, CalyxGear::Stats(Test, bUsingBow))
					: Err;

				SocketActionPairs[ActionIdx] = TPair<FGuid, FGuid>(Host.Id, SelRow->Id);
				SocketActionBtns[ActionIdx]->SetVisibility(EVisibility::Visible);
				SocketActionBtns[ActionIdx]->SetEnabled(!bBusy && bCanSock);
				SocketActionBtns[ActionIdx]->SetButtonStyle(bCanSock ? &Style.TealButtonStyle : &Style.SubtleButtonStyle);
				SocketActionTexts[ActionIdx]->SetText(FText::FromString(FString::Printf(
					TEXT("SOCKET INTO %s%s  \u2014  %s"),
					CalyxProfileUI::SafeText(HInfo.Name),
					Host.Equipped != ECalSlot::None ? TEXT(" [WORN]") : TEXT(" [BAG]"),
					*Delta)));
				SocketActionTexts[ActionIdx]->SetColorAndOpacity(bCanSock ? P.Ivory : P.IvoryMuted);
				++ActionIdx;
			}
			if (ActionIdx == 0)
			{
				InspReqErrorText->SetVisibility(EVisibility::Visible);
				InspReqErrorText->SetText(FText::FromString(TEXT("No socketable weapons or chest armor available.")));
			}
		}
		else if (!bEquipped && Info.Slot != ECalSlot::None)
		{
			FCalProgress Candidate = Saved;
			FString EquipErr;
			const bool bCanEquip = CalyxGear::Equip(Candidate, SelRow->Id, true, EquipErr);

			if (bCanEquip)
			{
				ActiveShownStats = CalyxGear::Stats(Candidate, bUsingBow);
				bShowingDraftStats = true;
				InspCompareText->SetVisibility(EVisibility::Visible);
				InspCompareText->SetText(FText::FromString(FString::Printf(TEXT("IF EQUIPPED:  %s"), *CalyxProfileUI::BuildStatComparisonSummary(SavedStats, ActiveShownStats))));
				InspCompareText->SetColorAndOpacity(P.BrassBright);
			}
			else if (!EquipErr.IsEmpty())
			{
				InspReqErrorText->SetVisibility(EVisibility::Visible);
				InspReqErrorText->SetText(FText::FromString(FString::Printf(TEXT("Cannot equip: %s"), *EquipErr)));
			}

			PrimaryBtnAction = 1;
			InspPrimaryBtn->SetVisibility(EVisibility::Visible);
			InspPrimaryBtn->SetEnabled(!bBusy && bCanEquip);
			InspPrimaryBtn->SetButtonStyle(bCanEquip ? &Style.TealButtonStyle : &Style.SubtleButtonStyle);
			InspPrimaryText->SetText(FText::FromString(bIsPreviewingThis ? TEXT("CONFIRM EQUIP  [ENTER]") : TEXT("EQUIP  [ENTER]")));

			if (bIsPreviewingThis)
			{
				SecondaryBtnAction = 1;
				InspSecondaryBtn->SetVisibility(EVisibility::Visible);
				InspSecondaryBtn->SetEnabled(!bBusy);
				InspSecondaryText->SetText(FText::FromString(TEXT("CANCEL PREVIEW  [R]")));
			}
		}
		else if (bEquipped)
		{
			FCalProgress Candidate = Saved;
			FString UnequipErr;
			const bool bCanUnequip = CalyxGear::Equip(Candidate, SelRow->Id, false, UnequipErr);

			if (bCanUnequip)
			{
				const FCalGearStats IfRemoved = CalyxGear::Stats(Candidate, bUsingBow);
				if (bIsPreviewingThis)
				{
					ActiveShownStats = IfRemoved;
					bShowingDraftStats = true;
				}
				InspCompareText->SetVisibility(EVisibility::Visible);
				InspCompareText->SetText(FText::FromString(FString::Printf(TEXT("IF REMOVED:  %s"), *CalyxProfileUI::BuildStatComparisonSummary(SavedStats, IfRemoved))));
				InspCompareText->SetColorAndOpacity(bIsPreviewingThis ? P.BrassBright : P.IvorySoft);

				PrimaryBtnAction = 2;
				InspPrimaryBtn->SetVisibility(EVisibility::Visible);
				InspPrimaryBtn->SetEnabled(!bBusy);
				InspPrimaryBtn->SetButtonStyle(&Style.EmberButtonStyle);
				InspPrimaryText->SetText(FText::FromString(bIsPreviewingThis ? TEXT("CONFIRM REMOVE  [ENTER]") : TEXT("UNEQUIP")));

				SecondaryBtnAction = bIsPreviewingThis ? 1 : 2;
				InspSecondaryBtn->SetVisibility(EVisibility::Visible);
				InspSecondaryBtn->SetEnabled(!bBusy);
				InspSecondaryText->SetText(FText::FromString(bIsPreviewingThis ? TEXT("CANCEL PREVIEW  [R]") : TEXT("PREVIEW REMOVE")));
			}
			else if (!UnequipErr.IsEmpty())
			{
				InspCompareText->SetVisibility(EVisibility::Visible);
				InspCompareText->SetText(FText::FromString(UnequipErr));
				InspCompareText->SetColorAndOpacity(P.IvoryMuted);
			}
		}

		// Any host item (equipped or in bag) with open sockets lists available bag coils directly.
		if (!bIsCoil && Info.Sockets > SelRow->Coils.Num())
		{
			int32 ActionIdx = 0;
			for (const FCalItemRow& BagItem : Saved.Items)
			{
				if (ActionIdx >= SocketActionBtns.Num()) break;
				if (BagItem.Equipped != ECalSlot::None || !CalyxGear::IsCoil(BagItem.Kind)) continue;
				FCalProgress Test = Saved;
				FString Err;
				const bool bCanSock = CalyxGear::Socket(Test, SelRow->Id, BagItem.Id, Err);
				const FString Delta = bCanSock
					? CalyxProfileUI::BuildStatComparisonSummary(SavedStats, CalyxGear::Stats(Test, bUsingBow))
					: Err;
				SocketActionPairs[ActionIdx] = TPair<FGuid, FGuid>(SelRow->Id, BagItem.Id);
				SocketActionBtns[ActionIdx]->SetVisibility(EVisibility::Visible);
				SocketActionBtns[ActionIdx]->SetEnabled(!bBusy && bCanSock);
				SocketActionBtns[ActionIdx]->SetButtonStyle(bCanSock ? &Style.TealButtonStyle : &Style.SubtleButtonStyle);
				SocketActionTexts[ActionIdx]->SetText(FText::FromString(FString::Printf(
					TEXT("SOCKET %s  \u2014  %s"), CalyxProfileUI::SafeText(CalyxGear::Info(BagItem.Kind).Name), *Delta)));
				SocketActionTexts[ActionIdx]->SetColorAndOpacity(bCanSock ? P.Ivory : P.IvoryMuted);
				++ActionIdx;
			}
		}

		GearStatsTitle->SetText(FText::FromString(bShowingDraftStats
			? TEXT("PROJECTED STATS (DRAFT PREVIEW \u2014 UNSAVED)")
			: TEXT("ACTIVE STATS (SAVED)")));
		GearStatsTitle->SetColorAndOpacity(bShowingDraftStats ? P.BrassBright : P.TealBright);
		GearStatsText->SetText(FText::FromString(CalyxProfileUI::BuildDerivedStatsLine(ActiveShownStats)));
	}

	void SyncPlayingStyle(
		const FCalyxProfilePanel::FImpl& State,
		const UCalyxProfileComponent& Profile,
		const FCalProgress& Saved,
		bool bBusy)
	{
		const CalyxProfileUI::FPalette& P = Style.Colors;
		const bool bAtCamp = Profile.AtCamp();
		const FCalLook& ShownLook = (State.DraftKind == CalyxProfileUI::EDraftKind::Style) ? State.DraftStyle : Saved.Look;
		const bool bHasStyleChanges = (State.DraftKind == CalyxProfileUI::EDraftKind::Style) && !(State.DraftStyle == Saved.Look);

		if (bAtCamp)
		{
			StyleCampNoticeBorder->SetBorderImage(bHasStyleChanges ? &Style.NoticeDraftBrush : &Style.NoticeInfoBrush);
			StyleCampNoticeText->SetText(FText::FromString(bHasStyleChanges
				? TEXT("Sunreach Camp loom active \u2014 previewing unsaved draft appearance. Save to commit or Revert to cancel.")
				: TEXT("Sunreach Camp loom active \u2014 restyle build, face, hair, markings or cloth dye freely without resetting gear.")));
			StyleCampNoticeText->SetColorAndOpacity(bHasStyleChanges ? P.BrassBright : P.IvorySoft);
		}
		else
		{
			StyleCampNoticeBorder->SetBorderImage(&Style.WellBrush);
			StyleCampNoticeText->SetText(FText::FromString(TEXT("Visit the Sunreach Camp loom to change build, face, hair, markings or cloth dye. Hide Helmet works anywhere.")));
			StyleCampNoticeText->SetColorAndOpacity(P.IvoryMuted);
		}

		PlayingLookEditor.Sync(Style, ShownLook, State.StylePresetIndex, State.StyleFocusedRow, bAtCamp, bBusy);

		StyleSaveBtn->SetVisibility(bAtCamp ? EVisibility::Visible : EVisibility::Collapsed);
		StyleSaveBtn->SetEnabled(!bBusy && bAtCamp && bHasStyleChanges);
		StyleSaveText->SetText(FText::FromString(bBusy ? TEXT("SAVING...") : (bHasStyleChanges ? TEXT("SAVE APPEARANCE  [ENTER]") : TEXT("SAVED"))));

		StyleRevertBtn->SetVisibility(bAtCamp && bHasStyleChanges ? EVisibility::Visible : EVisibility::Collapsed);
		StyleRevertBtn->SetEnabled(!bBusy);
	}

	void SyncFooter(const FCalyxProfilePanel::FImpl& State, ECalProfileStep Step, bool bBusy)
	{
		const CalyxProfileUI::FPalette& P = Style.Colors;
		switch (Step)
		{
		case ECalProfileStep::Choose:
			FooterHintText->SetText(FText::FromString(TEXT("On this PC \u00B7 Slots 1\u201320 \u00B7 Enter to open")));
			break;
		case ECalProfileStep::Create:
			FooterHintText->SetText(FText::FromString(TEXT("\u2191\u2193 trait \u00B7 \u2190\u2192 change \u00B7 N name \u00B7 A/D turn \u00B7 Enter create")));
			break;
		case ECalProfileStep::Ready:
			FooterHintText->SetText(FText::FromString(TEXT("A/D or drag to inspect \u00B7 Enter world \u00B7 Esc change slot")));
			break;
		case ECalProfileStep::Failed:
			FooterHintText->SetText(FText::FromString(TEXT("Enter retry \u00B7 Esc change slot")));
			break;
		case ECalProfileStep::Playing:
			FooterHintText->SetText(FText::FromString(State.ActiveTab == CalyxProfileUI::ESheetTab::Gear
				? TEXT("Tab appearance \u00B7 Arrows/Click inspect \u00B7 Enter confirm \u00B7 R revert \u00B7 Esc close")
				: TEXT("Tab gear & bag \u00B7 \u2191\u2193\u2190\u2192 style \u00B7 H helmet \u00B7 Esc close")));
			break;
		default:
			FooterHintText->SetText(FText::GetEmpty());
			break;
		}

		const bool bShowSignOut = (Step == ECalProfileStep::Playing);
		SignOutBtn->SetVisibility(bShowSignOut ? EVisibility::Visible : EVisibility::Collapsed);
		SignOutCancelBtn->SetVisibility(bShowSignOut && State.bSignOutConfirm ? EVisibility::Visible : EVisibility::Collapsed);
		if (bShowSignOut)
		{
			SignOutBtn->SetEnabled(!bBusy);
			SignOutBtn->SetButtonStyle(State.bSignOutConfirm ? &Style.EmberButtonStyle : &Style.SubtleButtonStyle);
			SignOutBtnText->SetText(FText::FromString(State.bSignOutConfirm ? TEXT("CONFIRM SIGN OUT") : TEXT("SIGN OUT")));
			SignOutBtnText->SetColorAndOpacity(State.bSignOutConfirm ? P.EmberBright : P.IvoryMuted);
		}
	}

	void HandleCreateNameChanged(const FText& NewText)
	{
		if (bSuppressNameEvent || !Owner) return;
		Owner->OnCreateNameChanged(NewText.ToString());
	}

	void HandleCreateNameCommitted(const FText& NewText, ETextCommit::Type CommitType)
	{
		if (!Owner) return;
		if (CommitType == ETextCommit::OnEnter)
		{
			Owner->OnCreateNameChanged(NewText.ToString());
			Owner->MarkInputConsumedThisFrame();
			FString Clean, Key, Err;
			if (CalyxGear::CheckName(NewText.ToString(), Clean, Key, Err))
			{
				BlurNameBox();
				Owner->OnCreateSubmit();
			}
		}
	}

	EActiveTimerReturnType HandleDeferredFocusTimer(double, float)
	{
		++PendingFocusAttempts;
		if (CreateNameInput.IsValid() && CreatePanel.IsValid() && CreatePanel->GetVisibility() == EVisibility::Visible)
		{
			if (FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().SetUserFocus(PendingFocusUserIndex, CreateNameInput.ToSharedRef(), EFocusCause::SetDirectly);
			}
			DeferredFocusTimer.Reset();
			return EActiveTimerReturnType::Stop;
		}
		if (PendingFocusAttempts >= 4)
		{
			DeferredFocusTimer.Reset();
			return EActiveTimerReturnType::Stop;
		}
		return EActiveTimerReturnType::Continue;
	}

	// Style MUST remain before widget refs so ChildSlot.DetachWidget() destroys widgets while brushes are valid.
	CalyxProfileUI::FProfileStyle Style;
	FCalyxProfilePanel::FImpl* Owner = nullptr;
	CalyxProfileUI::FUiSyncKey LastSyncKey;
	float CurrentScale = 1.0f;
	bool bSuppressNameEvent = false;
	int32 PrimaryBtnAction = 0;   // 1=ConfirmEquip, 2=ConfirmUnequip, 3=UseSalve
	int32 SecondaryBtnAction = 0; // 1=CancelPreview, 2=PreviewUnequip

	TSharedPtr<SCalyxProfileStageCapture> StageCapture;
	TSharedPtr<SBorder> StageStatusPill;
	TSharedPtr<STextBlock> StageStatusGlyph;
	TSharedPtr<STextBlock> StageStatusTitle;
	TSharedPtr<SBorder> StageStatusBadgeBorder;
	TSharedPtr<STextBlock> StageStatusBadgeText;

	TSharedPtr<SBorder> CameraBarBorder;
	TSharedPtr<SButton> CamFullBtn;
	TSharedPtr<SButton> CamTorsoBtn;
	TSharedPtr<SButton> CamFaceBtn;
	TSharedPtr<SButton> CamHelmetBtn;
	TSharedPtr<STextBlock> CamHelmetText;

	TSharedPtr<SBox> DrawerRootBox;
	TSharedPtr<SBorder> TopRuleBorder;
	TSharedPtr<STextBlock> HeaderTitleText;
	TSharedPtr<SBorder> HeaderBadgeBorder;
	TSharedPtr<STextBlock> HeaderBadgeText;
	TSharedPtr<SButton> HeaderCloseBtn;

	TSharedPtr<SBox> PlayingTabBarBox;
	TSharedPtr<SButton> TabGearBtn;
	TSharedPtr<SButton> TabStyleBtn;
	TSharedPtr<STextBlock> TabStyleText;
	TSharedPtr<SBorder> CampBadgeBorder;
	TSharedPtr<STextBlock> CampBadgeText;

	TSharedPtr<SBorder> NoticeBorder;
	TSharedPtr<STextBlock> NoticeGlyph;
	TSharedPtr<STextBlock> NoticeText;
	TSharedPtr<SScrollBox> BodyScrollBox;

	// Choose
	TSharedPtr<SVerticalBox> ChoosePanel;
	TArray<TSharedPtr<SButton>> ChooseSlotButtons;
	TArray<TSharedPtr<STextBlock>> ChooseSlotLabels;
	TSharedPtr<SButton> ChooseOpenBtn;
	TSharedPtr<STextBlock> ChooseOpenText;

	// Loading & Failed
	TSharedPtr<SVerticalBox> LoadingPanel;
	TSharedPtr<STextBlock> LoadingTitleText;
	TSharedPtr<SVerticalBox> FailedPanel;
	TSharedPtr<STextBlock> FailedMessageText;
	TSharedPtr<SButton> FailedRetryBtn;
	TSharedPtr<SButton> FailedSignOutBtn;

	// Create
	TSharedPtr<SVerticalBox> CreatePanel;
	TSharedPtr<SEditableTextBox> CreateNameInput;
	TSharedPtr<STextBlock> CreateNameHintText;
	FCalyxProfileLookWidgets CreateLookEditor;
	TSharedPtr<SButton> CreateSubmitBtn;
	TSharedPtr<STextBlock> CreateSubmitText;
	TSharedPtr<SButton> CreateBackBtn;

	// Ready
	TSharedPtr<SVerticalBox> ReadyPanel;
	TSharedPtr<STextBlock> ReadyNameText;
	TSharedPtr<STextBlock> ReadyLevelText;
	TSharedPtr<SBox> ReadyXpFillBox;
	TSharedPtr<STextBlock> ReadyXpDetailText;
	TSharedPtr<STextBlock> ReadyWeaponsText;
	TArray<TSharedPtr<STextBlock>> ReadyArmorTexts;
	TSharedPtr<STextBlock> ReadyStatsText;
	TSharedPtr<SButton> ReadyEnterBtn;
	TSharedPtr<SButton> ReadyChangeSlotBtn;

	// Playing Gear & Bag
	TSharedPtr<SVerticalBox> PlayingGearPanel;
	TSharedPtr<STextBlock> GearNameText;
	TSharedPtr<STextBlock> GearLevelText;
	TSharedPtr<STextBlock> GearCurrencyText;
	TSharedPtr<SBox> GearXpFillBox;
	TSharedPtr<STextBlock> GearMasteryText;
	TSharedPtr<STextBlock> GearEquipStateHint;
	TArray<FEquipSlotWidget> EquipSlots;
	TSharedPtr<STextBlock> GearBagCountText;
	TArray<FBagCellWidget> BagCells;

	TSharedPtr<SBorder> InspectorBorder;
	TSharedPtr<STextBlock> InspNameText;
	TSharedPtr<SBorder> InspStateBadgeBorder;
	TSharedPtr<STextBlock> InspStateBadgeText;
	TSharedPtr<STextBlock> InspMetaText;
	TSharedPtr<STextBlock> InspSocketsText;
	TSharedPtr<STextBlock> InspSkillsText;
	TSharedPtr<STextBlock> InspCompareText;
	TSharedPtr<STextBlock> InspReqErrorText;
	TSharedPtr<SButton> InspPrimaryBtn;
	TSharedPtr<STextBlock> InspPrimaryText;
	TSharedPtr<SButton> InspSecondaryBtn;
	TSharedPtr<STextBlock> InspSecondaryText;
	TArray<TSharedPtr<SButton>> SocketActionBtns;
	TArray<TSharedPtr<STextBlock>> SocketActionTexts;
	TArray<TPair<FGuid, FGuid>> SocketActionPairs;
	TSharedPtr<STextBlock> GearStatsTitle;
	TSharedPtr<STextBlock> GearStatsText;

	// Playing Style
	TSharedPtr<SVerticalBox> PlayingStylePanel;
	TSharedPtr<SBorder> StyleCampNoticeBorder;
	TSharedPtr<STextBlock> StyleCampNoticeText;
	FCalyxProfileLookWidgets PlayingLookEditor;
	TSharedPtr<SButton> StyleSaveBtn;
	TSharedPtr<STextBlock> StyleSaveText;
	TSharedPtr<SButton> StyleRevertBtn;

	// Footer
	TSharedPtr<STextBlock> FooterHintText;
	TSharedPtr<SButton> SignOutBtn;
	TSharedPtr<STextBlock> SignOutBtnText;
	TSharedPtr<SButton> SignOutCancelBtn;

	int32 PendingFocusUserIndex = 0;
	int32 PendingFocusAttempts = 0;
	TSharedPtr<FActiveTimerHandle> DeferredFocusTimer;
};

// ------------------------------------------------------------------ FImpl Methods

bool FCalyxProfilePanel::FImpl::ShouldEnableForController(const ACalyxController& PC) const
{
	if (!PC.IsLocalController()) return false;
	const UWorld* World = PC.GetWorld();
	if (!World || !World->IsGameWorld()) return false;
	if (IsRunningDedicatedServer()
		|| IsRunningCommandlet()
		|| GIsAutomationTesting
		|| World->GetNetMode() == NM_DedicatedServer
		|| !FApp::CanEverRender()
		|| !FSlateApplication::IsInitialized())
	{
		return false;
	}
	const TCHAR* CmdLine = FCommandLine::Get();
	if (FParse::Param(CmdLine, TEXT("nullrhi"))
		|| FParse::Param(CmdLine, TEXT("HuntTest"))
		|| FParse::Param(CmdLine, TEXT("CalyxPilot"))
		|| IsHuntGuestWorld(World))
	{
		return false;
	}
	return World->GetGameViewport() != nullptr && PC.GetLocalPlayer() != nullptr;
}

bool FCalyxProfilePanel::FImpl::TryAttachOverlay(ACalyxController& PC)
{
	if (OverlayWidget.IsValid()) return true;
	UWorld* World = PC.GetWorld();
	UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	if (!Viewport || !Viewport->GetGameViewportWidget().IsValid()) return false;

	OverlayWidget = SNew(SCalyxProfileOverlay).Owner(this);
	OverlayWidget->SetScale(ComputePanelScale(PC));
	Viewport->AddViewportWidgetContent(OverlayWidget.ToSharedRef(), CalyxProfileUI::OverlayZOrder);
	AttachedViewport = Viewport;
	return true;
}

ACalyxCharacter* FCalyxProfilePanel::FImpl::ResolveCharacter(const ACalyxController& PC) const
{
	return Cast<ACalyxCharacter>(PC.GetPawn());
}

UCalyxProfileComponent* FCalyxProfilePanel::FImpl::ResolveProfile(const ACalyxController& PC) const
{
	ACalyxCharacter* C = ResolveCharacter(PC);
	UCalyxProfileComponent* Profile = nullptr;
	if (C) Profile = C->Profile;
	return Profile;
}

bool FCalyxProfilePanel::FImpl::IsExternalSlateFocusBlocking() const
{
	if (!FSlateApplication::IsInitialized()) return false;
	FSlateApplication& SlateApp = FSlateApplication::Get();
	if (SlateApp.GetActiveModalWindow().IsValid()) return true;
	const TSharedPtr<SWidget> Focused = SlateApp.GetKeyboardFocusedWidget();
	if (!Focused.IsValid()) return false;
	if (OverlayWidget.IsValid() && (Focused == OverlayWidget || SlateApp.HasFocusedDescendants(OverlayWidget.ToSharedRef()))) return false;
	if (const UGameViewportClient* Viewport = AttachedViewport.Get())
	{
		const TSharedPtr<SViewport> ViewportWidget = Viewport->GetGameViewportWidget();
		if (ViewportWidget.IsValid() && Focused == ViewportWidget) return false;
	}
	const FName Type = Focused->GetType();
	return Type != FName(TEXT("SViewport")) && Type != FName(TEXT("SWindow"));
}

int32 FCalyxProfilePanel::FImpl::ResolveSlateUserIndex(const ACalyxController& PC) const
{
	if (!FSlateApplication::IsInitialized()) return 0;
	if (const ULocalPlayer* LP = PC.GetLocalPlayer())
	{
		return FSlateApplication::Get().GetUserIndexForController(LP->GetControllerId());
	}
	return 0;
}

float FCalyxProfilePanel::FImpl::ComputePanelScale(const ACalyxController& PC) const
{
	const UWorld* World = PC.GetWorld();
	const UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	if (!Viewport) return 1.0f;
	FVector2D Size = FVector2D::ZeroVector;
	Viewport->GetViewportSize(Size);
	if (Size.X <= 1.0 || Size.Y <= 1.0) return 1.0f;
	const float ScaleH = FMath::Lerp(float(Size.Y) / 1080.0f, 1.0f, 0.28f);
	const float ScaleW = FMath::Lerp(float(Size.X) / 1920.0f, 1.0f, 0.28f);
	return FMath::Clamp(FMath::Min(ScaleH, ScaleW), 0.66f, 1.45f);
}

void FCalyxProfilePanel::FImpl::AcquireCursor(ACalyxController& PC)
{
	if (!bCursorOwned)
	{
		bCursorWasFreeBeforeOpen = PC.IsCursorFree();
		bCursorOwned = true;
	}
	if (!PC.IsCursorFree())
	{
		PC.SetCursorFree(true);
	}
	else
	{
		PC.FlushPressedKeys();
	}
	if (ACalyxCharacter* C = ResolveCharacter(PC))
	{
		C->SetSprinting(false);
		C->SetAiming(false);
		C->StopJumping();
		if (C->Combat) C->Combat->CancelInput();
	}
}

void FCalyxProfilePanel::FImpl::ReleaseCursor(ACalyxController& PC, bool bForceLockGame)
{
	if (!bCursorOwned) return;
	bCursorOwned = false;
	const bool bTargetFree = bForceLockGame ? false : bCursorWasFreeBeforeOpen;
	if (PC.IsCursorFree() != bTargetFree)
	{
		PC.SetCursorFree(bTargetFree);
	}
	else
	{
		PC.FlushPressedKeys();
	}
	if (!bTargetFree)
	{
		ReturnFocusToGameViewport(PC);
	}
}

void FCalyxProfilePanel::FImpl::ReturnFocusToGameViewport(ACalyxController& PC)
{
	if (!FSlateApplication::IsInitialized()) return;
	FSlateApplication& SlateApp = FSlateApplication::Get();
	const int32 UserIdx = ResolveSlateUserIndex(PC);
	if (UserIdx >= 0) SlateApp.SetUserFocusToGameViewport(uint32(UserIdx), EFocusCause::SetDirectly);
	else SlateApp.SetAllUserFocusToGameViewport(EFocusCause::SetDirectly);
}

void FCalyxProfilePanel::FImpl::MarkInputConsumedThisFrame()
{
	LastConsumedFrame = GFrameCounter;
}

bool FCalyxProfilePanel::FImpl::IsPreGamePhase(ECalProfileStep Step) const
{
	return Step == ECalProfileStep::Choose
		|| Step == ECalProfileStep::Loading
		|| Step == ECalProfileStep::Create
		|| Step == ECalProfileStep::Ready
		|| Step == ECalProfileStep::Failed;
}

bool FCalyxProfilePanel::FImpl::WantsPreviewCamera(const UCalyxProfileComponent* Profile) const
{
	if (!bInitialized || !Profile || !Profile->Enabled()) return false;
	const ECalProfileStep Step = Profile->Step();
	return Step == ECalProfileStep::Create
		|| Step == ECalProfileStep::Ready
		|| (Step == ECalProfileStep::Playing && bSheetOpen);
}

bool FCalyxProfilePanel::FImpl::IsOpenInternal() const
{
	if (!bInitialized) return false;
	const ACalyxController* PC = OwnerController.Get();
	if (!PC) return false;
	const UCalyxProfileComponent* Profile = ResolveProfile(*PC);
	if (!Profile || !Profile->Enabled()) return false;
	return !Profile->Playing() || bSheetOpen;
}

void FCalyxProfilePanel::FImpl::ClearDraftAndEndPreview(UCalyxProfileComponent* Profile)
{
	if (bPreviewActive && Profile)
	{
		Profile->EndPreview();
	}
	bPreviewActive = false;
	DraftKind = CalyxProfileUI::EDraftKind::None;
	DraftItemId.Invalidate();
	DraftSlot = ECalSlot::None;
}

void FCalyxProfilePanel::FImpl::ApplyCreatePreview(UCalyxProfileComponent* Profile)
{
	if (!Profile) return;
	const FCalProgress PreviewStarter = CalyxGear::Starter(TEXT("Seeker"), CreateDraftLook);
	FCalOutfit Outfit = CalyxGear::Outfit(PreviewStarter);
	Outfit.bActive = true;
	Outfit.Look = CreateDraftLook;
	Profile->Preview(Outfit);
	bPreviewActive = true;
}

void FCalyxProfilePanel::FImpl::ApplyStyleDraftPreview(UCalyxProfileComponent* Profile)
{
	if (!Profile) return;
	FCalOutfit Outfit = CalyxGear::Outfit(Profile->Progress());
	Outfit.bActive = true;
	Outfit.Look = DraftStyle;
	Profile->Preview(Outfit);
	bPreviewActive = true;
}

void FCalyxProfilePanel::FImpl::OpenSheet(ACalyxController& PC, CalyxProfileUI::ESheetTab Tab, bool bFocusBag)
{
	UCalyxProfileComponent* Profile = ResolveProfile(PC);
	if (!Profile || !Profile->Playing()) return;

	bSheetOpen = true;
	ActiveTab = Tab;
	bSignOutConfirm = false;
	LocalNotice.Reset();
	ClearDraftAndEndPreview(Profile);

	DraftStyle = Profile->Progress().Look;
	StyleFocusedRow = 0;
	SelectedItemId.Invalidate();
	SelectedEquipSlot = ECalSlot::None;
	KeyboardGridIndex = bFocusBag ? 7 : 0;

	if (bFocusBag)
	{
		for (const FCalItemRow& Row : Profile->Progress().Items)
		{
			if (Row.Equipped == ECalSlot::None && Row.Kind != ECalItem::None)
			{
				SelectedItemId = Row.Id;
				break;
			}
		}
	}

	OrbitYaw = 18.0f;
	OrbitPitch = 4.0f;
	OnSetCameraPreset(CalyxProfileUI::ECamPreset::Full);
	ZoomCurrent = ZoomTarget;

	AcquireCursor(PC);
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::CloseSheet(ACalyxController& PC, bool bRestoreCursor)
{
	if (!bSheetOpen) return;
	bSheetOpen = false;
	bSignOutConfirm = false;
	LocalNotice.Reset();

	ClearDraftAndEndPreview(ResolveProfile(PC));
	if (OverlayWidget.IsValid())
	{
		OverlayWidget->CancelDeferredFocus();
		if (FSlateApplication::IsInitialized() && OverlayWidget->HasAnyPanelFocus())
		{
			FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
		}
	}
	if (bRestoreCursor) ReleaseCursor(PC, /*bForceLockGame=*/false);
	else bCursorOwned = false;
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::SelectGearItem(UCalyxProfileComponent* Profile, const FGuid& ItemId, bool bAutoPreviewArmor)
{
	if (!Profile) return;
	LocalNotice.Reset();
	const FCalProgress& Saved = Profile->Progress();
	const FCalItemRow* Row = CalyxGear::Find(Saved, ItemId);
	if (!Row)
	{
		ClearDraftAndEndPreview(Profile);
		SelectedItemId.Invalidate();
		SelectedEquipSlot = ECalSlot::None;
		return;
	}

	SelectedItemId = Row->Id;
	SelectedEquipSlot = Row->Equipped;

	const FCalItemInfo& Info = CalyxGear::Info(Row->Kind);
	const bool bIsArmor = Info.Slot == ECalSlot::Head || Info.Slot == ECalSlot::Chest
		|| Info.Slot == ECalSlot::Gloves || Info.Slot == ECalSlot::Legs || Info.Slot == ECalSlot::Back;

	if (bAutoPreviewArmor && Row->Equipped == ECalSlot::None && bIsArmor)
	{
		FCalProgress Candidate = Saved;
		FString Err;
		FCalOutfit DraftOutfit;
		if (CalyxGear::Equip(Candidate, Row->Id, true, Err))
		{
			DraftOutfit = CalyxGear::Outfit(Candidate);
		}
		else
		{
			// Still let player inspect visual fit even if level requirement is unmet; Confirm stays disabled.
			DraftOutfit = CalyxProfileUI::ApplySlotDesignOverride(CalyxGear::Outfit(Saved), Info.Slot, Info.Design);
		}
		DraftOutfit.bActive = true;
		Profile->Preview(DraftOutfit);
		bPreviewActive = true;
		DraftKind = CalyxProfileUI::EDraftKind::EquipItem;
		DraftItemId = Row->Id;
		DraftSlot = Info.Slot;

		if (Info.Slot == ECalSlot::Head && CamPreset == CalyxProfileUI::ECamPreset::Full)
		{
			OnSetCameraPreset(CalyxProfileUI::ECamPreset::Face);
		}
		else if (Info.Slot == ECalSlot::Back && FMath::Abs(OrbitYaw) < 60.0f)
		{
			OrbitYaw = 165.0f;
		}
	}
	else
	{
		ClearDraftAndEndPreview(Profile);
	}
}

void FCalyxProfilePanel::FImpl::SelectEquippedSlot(UCalyxProfileComponent* Profile, ECalSlot Slot)
{
	if (!Profile) return;
	LocalNotice.Reset();
	ClearDraftAndEndPreview(Profile);
	SelectedEquipSlot = Slot;
	if (const FCalItemRow* Row = CalyxGear::Worn(Profile->Progress(), Slot))
	{
		SelectedItemId = Row->Id;
	}
	else
	{
		SelectedItemId.Invalidate();
	}
}

// ---------------- UI Callbacks

void FCalyxProfilePanel::FImpl::OnStageDrag(float DeltaX, float DeltaY)
{
	OrbitYaw = FRotator::NormalizeAxis(OrbitYaw - DeltaX * 0.42f);
	OrbitPitch = FMath::Clamp(OrbitPitch + DeltaY * 0.22f, -16.0f, 24.0f);
}

void FCalyxProfilePanel::FImpl::OnStageWheel(float WheelDelta)
{
	OnNudgeZoom(WheelDelta * 0.14f);
}

void FCalyxProfilePanel::FImpl::OnStageClicked()
{
	if (OverlayWidget.IsValid()) OverlayWidget->BlurNameBox();
}

void FCalyxProfilePanel::FImpl::OnSetCameraPreset(CalyxProfileUI::ECamPreset Preset)
{
	CamPreset = Preset;
	ZoomTarget = (Preset == CalyxProfileUI::ECamPreset::Face) ? 1.0f : (Preset == CalyxProfileUI::ECamPreset::Torso ? 0.5f : 0.0f);
}

void FCalyxProfilePanel::FImpl::OnNudgeOrbit(float DeltaDeg)
{
	OrbitYaw = FRotator::NormalizeAxis(OrbitYaw + DeltaDeg);
}

void FCalyxProfilePanel::FImpl::OnNudgeZoom(float DeltaZoom)
{
	ZoomTarget = FMath::Clamp(ZoomTarget + DeltaZoom, 0.0f, 1.0f);
	if (ZoomTarget < 0.25f) CamPreset = CalyxProfileUI::ECamPreset::Full;
	else if (ZoomTarget < 0.75f) CamPreset = CalyxProfileUI::ECamPreset::Torso;
	else CamPreset = CalyxProfileUI::ECamPreset::Face;
}

void FCalyxProfilePanel::FImpl::OnQuickToggleHelmet()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy()) return;

	if (Profile->Step() == ECalProfileStep::Create)
	{
		CreateDraftLook.bHideHelmet = !CreateDraftLook.bHideHelmet;
		ApplyCreatePreview(Profile);
	}
	else if (Profile->Playing())
	{
		if (ActiveTab == CalyxProfileUI::ESheetTab::Appearance && DraftKind == CalyxProfileUI::EDraftKind::Style && Profile->AtCamp())
		{
			DraftStyle.bHideHelmet = !DraftStyle.bHideHelmet;
			ApplyStyleDraftPreview(Profile);
		}
		else
		{
			FCalLook Next = Profile->Progress().Look;
			Next.bHideHelmet = !Next.bHideHelmet;
			Profile->ServerStyle(Next);
		}
	}
}

void FCalyxProfilePanel::FImpl::OnChooseSlotClicked(int32 SlotNum)
{
	const int32 Clamped = FMath::Clamp(SlotNum, 1, CalyxProfileUI::SlotCount);
	const double Now = FPlatformTime::Seconds();
	const bool bDoubleClick = (LastClickedSlot == Clamped && (Now - LastSlotClickTime) <= 0.45);
	SelectedChooseSlot = Clamped;
	LastClickedSlot = Clamped;
	LastSlotClickTime = Now;
	LocalNotice.Reset();
	if (bDoubleClick) OnChooseOpenClicked();
}

void FCalyxProfilePanel::FImpl::OnChooseOpenClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || Profile->Step() != ECalProfileStep::Choose) return;
	LocalNotice.Reset();
	Profile->ServerOpen(FMath::Clamp(SelectedChooseSlot, 1, CalyxProfileUI::SlotCount));
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnCreateNameChanged(const FString& NewText)
{
	CreateDraftName = NewText;
	LocalNotice.Reset();
}

void FCalyxProfilePanel::FImpl::OnCreateSubmit()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || Profile->Step() != ECalProfileStep::Create) return;

	FString Clean, Key, Err;
	if (!CalyxGear::CheckName(CreateDraftName, Clean, Key, Err))
	{
		LocalNotice = Err.IsEmpty() ? TEXT("Choose a valid name (3\u201320 letters).") : Err;
		bLocalNoticeError = true;
		if (OverlayWidget.IsValid()) OverlayWidget->RequestDeferredFocusName(ResolveSlateUserIndex(*PC));
		return;
	}
	LocalNotice.Reset();
	Profile->ServerCreate(Clean, CreateDraftLook);
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnCreateBackToSlots()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy()) return;
	ClearDraftAndEndPreview(Profile);
	CreateFormSlot = 0;
	LocalNotice.Reset();
	Profile->ServerSignOut();
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnReadyEnter()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || Profile->Step() != ECalProfileStep::Ready) return;
	LocalNotice.Reset();
	Profile->ServerEnter();
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnReadyChangeSlot()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy()) return;
	ClearDraftAndEndPreview(Profile);
	LocalNotice.Reset();
	Profile->ServerSignOut();
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnFailedRetry()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy()) return;
	ClearDraftAndEndPreview(Profile);
	LocalNotice.Reset();
	if (Profile->LocalSlot() >= 1 && Profile->LocalSlot() <= CalyxProfileUI::SlotCount)
	{
		Profile->ServerOpen(Profile->LocalSlot());
	}
	else
	{
		Profile->ServerSignOut();
	}
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnFailedSignOut()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy()) return;
	ClearDraftAndEndPreview(Profile);
	CreateFormSlot = 0;
	LocalNotice.Reset();
	Profile->ServerSignOut();
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnLookOptionStep(bool bCreator, int32 RowIndex, int32 Delta)
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy()) return;

	if (!bCreator && RowIndex == 11)
	{
		OnQuickToggleHelmet();
		return;
	}
	if (!bCreator && !Profile->AtCamp()) return;

	FCalLook& Target = bCreator ? CreateDraftLook : DraftStyle;
	if (bCreator) CreateFocusedRow = RowIndex;
	else StyleFocusedRow = RowIndex;

	if (!bCreator && DraftKind != CalyxProfileUI::EDraftKind::Style)
	{
		DraftStyle = Profile->Progress().Look;
		DraftKind = CalyxProfileUI::EDraftKind::Style;
	}

	switch (RowIndex)
	{
	case 0:
		OnLookPresetCycle(bCreator);
		return;
	case 1:  Target.Build    = CalyxProfileUI::WrapOption(Target.Build, Delta, 3); break;
	case 2:  Target.Face     = CalyxProfileUI::WrapOption(Target.Face, Delta, 5); break;
	case 3:  Target.Tone     = CalyxProfileUI::WrapOption(Target.Tone, Delta, 7); break;
	case 4:  Target.Style    = CalyxProfileUI::WrapOption(Target.Style, Delta, 5); break;
	case 5:  Target.Hair     = CalyxProfileUI::WrapOption(Target.Hair, Delta, 9); break;
	case 6:  Target.Iris     = CalyxProfileUI::WrapOption(Target.Iris, Delta, 6); break;
	case 7:  Target.Freckles = CalyxProfileUI::WrapOption(Target.Freckles, Delta, 3); break;
	case 8:  Target.Mark     = CalyxProfileUI::WrapOption(Target.Mark, Delta, 5); break;
	case 9:  Target.Pigment  = CalyxProfileUI::WrapOption(Target.Pigment, Delta, 4); break;
	case 10: Target.Dye      = CalyxProfileUI::WrapOption(Target.Dye, Delta, 8); break;
	case 11: Target.bHideHelmet = !Target.bHideHelmet; break;
	default: return;
	}

	if (bCreator) ApplyCreatePreview(Profile);
	else ApplyStyleDraftPreview(Profile);
}

void FCalyxProfilePanel::FImpl::OnLookOptionDirect(bool bCreator, int32 RowIndex, uint8 Value)
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy()) return;
	if (!bCreator && !Profile->AtCamp()) return;

	FCalLook& Target = bCreator ? CreateDraftLook : DraftStyle;
	if (bCreator) CreateFocusedRow = RowIndex;
	else StyleFocusedRow = RowIndex;

	if (!bCreator && DraftKind != CalyxProfileUI::EDraftKind::Style)
	{
		DraftStyle = Profile->Progress().Look;
		DraftKind = CalyxProfileUI::EDraftKind::Style;
	}

	switch (RowIndex)
	{
	case 3:  Target.Tone    = FMath::Clamp<uint8>(Value, 0, 6); break;
	case 5:  Target.Hair    = FMath::Clamp<uint8>(Value, 0, 8); break;
	case 6:  Target.Iris    = FMath::Clamp<uint8>(Value, 0, 5); break;
	case 9:  Target.Pigment = FMath::Clamp<uint8>(Value, 0, 3); break;
	case 10: Target.Dye     = FMath::Clamp<uint8>(Value, 0, 7); break;
	default: return;
	}

	if (bCreator) ApplyCreatePreview(Profile);
	else ApplyStyleDraftPreview(Profile);
}

void FCalyxProfilePanel::FImpl::OnLookPresetPick(bool bCreator, int32 PresetIndex)
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy()) return;
	if (!bCreator && !Profile->AtCamp()) return;

	const int32 Clamped = FMath::Clamp(PresetIndex, 0, int32(UE_ARRAY_COUNT(CalyxProfileUI::KinPresets)) - 1);
	if (bCreator)
	{
		CreatePresetIndex = Clamped;
		CreateFocusedRow = 0;
		CreateDraftLook = CalyxProfileUI::LookFromPreset(Clamped, true, CreateDraftLook.bHideHelmet);
		ApplyCreatePreview(Profile);
	}
	else
	{
		StylePresetIndex = Clamped;
		StyleFocusedRow = 0;
		DraftKind = CalyxProfileUI::EDraftKind::Style;
		DraftStyle = CalyxProfileUI::LookFromPreset(Clamped, true, DraftStyle.bHideHelmet);
		ApplyStyleDraftPreview(Profile);
	}
}

void FCalyxProfilePanel::FImpl::OnLookPresetCycle(bool bCreator)
{
	const int32 Count = int32(UE_ARRAY_COUNT(CalyxProfileUI::KinPresets));
	const int32 Next = ((bCreator ? CreatePresetIndex : StylePresetIndex) + 1) % Count;
	OnLookPresetPick(bCreator, Next);
}

void FCalyxProfilePanel::FImpl::OnSwitchTab(CalyxProfileUI::ESheetTab NewTab)
{
	if (ActiveTab == NewTab) return;
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	ClearDraftAndEndPreview(Profile);
	ActiveTab = NewTab;
	bSignOutConfirm = false;
	LocalNotice.Reset();
	if (Profile && NewTab == CalyxProfileUI::ESheetTab::Appearance)
	{
		DraftStyle = Profile->Progress().Look;
	}
}

void FCalyxProfilePanel::FImpl::OnCloseSheetClicked()
{
	if (ACalyxController* PC = OwnerController.Get())
	{
		CloseSheet(*PC, /*bRestoreCursor=*/true);
	}
}

void FCalyxProfilePanel::FImpl::OnSignOutClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy()) return;

	const double Now = FPlatformTime::Seconds();
	if (!bSignOutConfirm || Now > SignOutConfirmUntil)
	{
		bSignOutConfirm = true;
		SignOutConfirmUntil = Now + 5.0;
		return;
	}
	bSignOutConfirm = false;
	bSheetOpen = false;
	ClearDraftAndEndPreview(Profile);
	CreateFormSlot = 0;
	LocalNotice.Reset();
	Profile->ServerSignOut();
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnSignOutCancelClicked()
{
	bSignOutConfirm = false;
}

void FCalyxProfilePanel::FImpl::OnEquipSlotClicked(ECalSlot Slot)
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile) return;

	static const ECalSlot Order[7] = { ECalSlot::Spear, ECalSlot::Bow, ECalSlot::Head, ECalSlot::Chest, ECalSlot::Gloves, ECalSlot::Legs, ECalSlot::Back };
	for (int32 i = 0; i < 7; ++i)
	{
		if (Order[i] == Slot) { KeyboardGridIndex = i; break; }
	}
	SelectEquippedSlot(Profile, Slot);
}

void FCalyxProfilePanel::FImpl::OnBagSlotClicked(int32 BagIndex)
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile) return;

	KeyboardGridIndex = 7 + FMath::Clamp(BagIndex, 0, CalyxGear::BagSize - 1);
	int32 Current = 0;
	for (const FCalItemRow& Row : Profile->Progress().Items)
	{
		if (Row.Equipped == ECalSlot::None && Row.Kind != ECalItem::None)
		{
			if (Current == BagIndex)
			{
				SelectGearItem(Profile, Row.Id, /*bAutoPreviewArmor=*/true);
				return;
			}
			++Current;
		}
	}
	ClearDraftAndEndPreview(Profile);
	SelectedItemId.Invalidate();
	SelectedEquipSlot = ECalSlot::None;
}

void FCalyxProfilePanel::FImpl::OnConfirmEquipClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || !SelectedItemId.IsValid()) return;

	FCalProgress Test = Profile->Progress();
	FString Err;
	if (!CalyxGear::Equip(Test, SelectedItemId, true, Err))
	{
		LocalNotice = Err.IsEmpty() ? TEXT("Cannot equip this item.") : Err;
		bLocalNoticeError = true;
		ClearDraftAndEndPreview(Profile);
		return;
	}
	LocalNotice.Reset();
	Profile->ServerEquip(SelectedItemId, true);
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnPreviewUnequipClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || !SelectedItemId.IsValid()) return;

	FCalProgress Candidate = Profile->Progress();
	FString Err;
	if (!CalyxGear::Equip(Candidate, SelectedItemId, false, Err))
	{
		LocalNotice = Err;
		bLocalNoticeError = true;
		return;
	}
	const FCalItemRow* Row = CalyxGear::Find(Profile->Progress(), SelectedItemId);
	if (!Row) return;

	FCalOutfit DraftOutfit = CalyxGear::Outfit(Candidate);
	DraftOutfit.bActive = true;
	Profile->Preview(DraftOutfit);
	bPreviewActive = true;
	DraftKind = CalyxProfileUI::EDraftKind::UnequipSlot;
	DraftItemId = SelectedItemId;
	DraftSlot = Row->Equipped;
}

void FCalyxProfilePanel::FImpl::OnConfirmUnequipClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || !SelectedItemId.IsValid()) return;

	FCalProgress Test = Profile->Progress();
	FString Err;
	if (!CalyxGear::Equip(Test, SelectedItemId, false, Err))
	{
		LocalNotice = Err.IsEmpty() ? TEXT("Cannot unequip this item.") : Err;
		bLocalNoticeError = true;
		ClearDraftAndEndPreview(Profile);
		return;
	}
	LocalNotice.Reset();
	Profile->ServerEquip(SelectedItemId, false);
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnCancelPreviewClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	ClearDraftAndEndPreview(Profile);
	LocalNotice.Reset();
}

void FCalyxProfilePanel::FImpl::OnSocketActionClicked(FGuid HostId, FGuid CoilId)
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || !HostId.IsValid() || !CoilId.IsValid()) return;

	FCalProgress Test = Profile->Progress();
	FString Err;
	if (!CalyxGear::Socket(Test, HostId, CoilId, Err))
	{
		LocalNotice = Err.IsEmpty() ? TEXT("Cannot socket coil.") : Err;
		bLocalNoticeError = true;
		ClearDraftAndEndPreview(Profile);
		return;
	}
	ClearDraftAndEndPreview(Profile);
	LocalNotice.Reset();
	Profile->ServerSocket(HostId, CoilId);
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnUseSalveClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || !Profile->Playing()) return;
	LocalNotice.Reset();
	Profile->ServerUseSalve();
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnSaveStyleClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || !Profile->Playing() || !Profile->AtCamp()) return;
	if (!CalyxGear::IsLookValid(DraftStyle))
	{
		LocalNotice = TEXT("Selected appearance is invalid.");
		bLocalNoticeError = true;
		ClearDraftAndEndPreview(Profile);
		return;
	}
	LocalNotice.Reset();
	Profile->ServerStyle(DraftStyle);
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnRevertStyleClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	ClearDraftAndEndPreview(Profile);
	if (Profile) DraftStyle = Profile->Progress().Look;
	LocalNotice.Reset();
}

// ---------------- Frame Loop, Phase Transitions, Input & Camera

void FCalyxProfilePanel::FImpl::HandlePhaseTransitions(ACalyxController& PC, UCalyxProfileComponent& Profile)
{
	const ECalProfileStep Step = Profile.Step();
	const bool bNowBusy = Profile.Busy();

	// When an in-game commit completes (succeeded or failed), always EndPreview so local & remote stay truthful.
	if (Step == ECalProfileStep::Playing && bWasBusy && !bNowBusy)
	{
		if (bPreviewActive)
		{
			ClearDraftAndEndPreview(&Profile);
		}
		DraftStyle = Profile.Progress().Look;
	}
	bWasBusy = bNowBusy;

	if (bSignOutConfirm && FPlatformTime::Seconds() > SignOutConfirmUntil)
	{
		bSignOutConfirm = false;
	}

	if (Step == LastStep)
	{
		if (Step == ECalProfileStep::Create && Profile.LocalSlot() > 0 && CreateFormSlot != Profile.LocalSlot())
		{
			CreateFormSlot = Profile.LocalSlot();
			CreateDraftName.Reset();
			CreatePresetIndex = 0;
			CreateDraftLook = CalyxProfileUI::LookFromPreset(0);
			CreateFocusedRow = 0;
			ApplyCreatePreview(&Profile);
		}
		return;
	}

	const ECalProfileStep PrevStep = LastStep;
	LastStep = Step;
	bSignOutConfirm = false;
	LocalNotice.Reset();

	if (Step == ECalProfileStep::Guest)
	{
		bSheetOpen = false;
		ClearDraftAndEndPreview(&Profile);
		ReleaseCursor(PC, /*bForceLockGame=*/false);
		return;
	}

	if (Step == ECalProfileStep::Choose)
	{
		bSheetOpen = false;
		ClearDraftAndEndPreview(&Profile);
		CreateFormSlot = 0;
		if (Profile.LocalSlot() >= 1 && Profile.LocalSlot() <= CalyxProfileUI::SlotCount)
		{
			SelectedChooseSlot = Profile.LocalSlot();
		}
		AcquireCursor(PC);
		return;
	}

	if (Step == ECalProfileStep::Loading)
	{
		AcquireCursor(PC);
		return;
	}

	if (Step == ECalProfileStep::Failed)
	{
		bSheetOpen = false;
		ClearDraftAndEndPreview(&Profile);
		AcquireCursor(PC);
		return;
	}

	if (Step == ECalProfileStep::Create)
	{
		bSheetOpen = false;
		AcquireCursor(PC);
		const int32 SlotNum = Profile.LocalSlot();
		// Preserve form on error (e.g. Create -> Loading -> Create on the same slot when name is taken).
		if (CreateFormSlot != SlotNum || SlotNum <= 0)
		{
			CreateFormSlot = SlotNum;
			CreateDraftName.Reset();
			CreatePresetIndex = 0;
			CreateDraftLook = CalyxProfileUI::LookFromPreset(0);
			CreateFocusedRow = 0;
			OrbitYaw = 18.0f;
			OrbitPitch = 4.0f;
			OnSetCameraPreset(CalyxProfileUI::ECamPreset::Full);
			ZoomCurrent = ZoomTarget;
		}
		ApplyCreatePreview(&Profile);
		if (OverlayWidget.IsValid())
		{
			OverlayWidget->RequestDeferredFocusName(ResolveSlateUserIndex(PC));
		}
		return;
	}

	if (Step == ECalProfileStep::Ready)
	{
		bSheetOpen = false;
		ClearDraftAndEndPreview(&Profile);
		CreateFormSlot = 0;
		OrbitYaw = 18.0f;
		OrbitPitch = 4.0f;
		OnSetCameraPreset(CalyxProfileUI::ECamPreset::Full);
		ZoomCurrent = ZoomTarget;
		AcquireCursor(PC);
		return;
	}

	if (Step == ECalProfileStep::Playing)
	{
		bSheetOpen = false;
		ClearDraftAndEndPreview(&Profile);
		CreateFormSlot = 0;
		DraftStyle = Profile.Progress().Look;
		if (PrevStep != ECalProfileStep::Guest)
		{
			ReleaseCursor(PC, /*bForceLockGame=*/true);
		}
	}
}

bool FCalyxProfilePanel::FImpl::HandleInput(ACalyxController& PC, float Dt, bool bOtherPanelOpen)
{
	if (!bInitialized) return false;
	OwnerController = &PC;
	if (!TryAttachOverlay(PC)) return false;

	OverlayWidget->SetScale(ComputePanelScale(PC));
	UCalyxProfileComponent* Profile = ResolveProfile(PC);
	if (!Profile || !Profile->Enabled())
	{
		if (LastStep != ECalProfileStep::Guest)
		{
			LastStep = ECalProfileStep::Guest;
			bSheetOpen = false;
			bPreviewActive = false;
			ReleaseCursor(PC, false);
		}
		OverlayWidget->SetVisibility(EVisibility::Collapsed);
		return false;
	}

	HandlePhaseTransitions(PC, *Profile);
	ZoomCurrent = FMath::FInterpTo(ZoomCurrent, ZoomTarget, FMath::Clamp(Dt, 0.0f, 0.1f), 12.0f);

	const ECalProfileStep Step = Profile->Step();
	const bool bAltDown = PC.IsInputKeyDown(EKeys::LeftAlt) || PC.IsInputKeyDown(EKeys::RightAlt);
	const bool bCtrlDown = PC.IsInputKeyDown(EKeys::LeftControl) || PC.IsInputKeyDown(EKeys::RightControl);
	const bool bBusy = Profile->Busy();
	const bool bTypingName = OverlayWidget->IsCreateNameFocused();

	// Yield cleanly if another panel opens during gameplay.
	if (Step == ECalProfileStep::Playing && bOtherPanelOpen)
	{
		if (bSheetOpen) CloseSheet(PC, /*bRestoreCursor=*/false);
		SyncOverlay(PC, *Profile);
		return false;
	}

	// Suppress controller pass-through on frames where Slate already handled a key or click.
	if (LastConsumedFrame == GFrameCounter)
	{
		PC.FlushPressedKeys();
		SyncOverlay(PC, *Profile);
		return IsOpenInternal();
	}

	// ---- Pre-game modal phases (Choose, Loading, Create, Ready, Failed)
	if (IsPreGamePhase(Step))
	{
		if (!bBusy && Step == ECalProfileStep::Choose)
		{
			if (PC.WasInputKeyJustPressed(EKeys::Left) || PC.WasInputKeyJustPressed(EKeys::A))
			{
				SelectedChooseSlot = SelectedChooseSlot > 1 ? SelectedChooseSlot - 1 : CalyxProfileUI::SlotCount;
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Right) || PC.WasInputKeyJustPressed(EKeys::D))
			{
				SelectedChooseSlot = SelectedChooseSlot < CalyxProfileUI::SlotCount ? SelectedChooseSlot + 1 : 1;
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Up) || PC.WasInputKeyJustPressed(EKeys::W))
			{
				SelectedChooseSlot = (SelectedChooseSlot > CalyxProfileUI::SlotCols)
					? SelectedChooseSlot - CalyxProfileUI::SlotCols
					: SelectedChooseSlot + (CalyxProfileUI::SlotCount - CalyxProfileUI::SlotCols);
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Down) || PC.WasInputKeyJustPressed(EKeys::S))
			{
				SelectedChooseSlot = (SelectedChooseSlot <= CalyxProfileUI::SlotCount - CalyxProfileUI::SlotCols)
					? SelectedChooseSlot + CalyxProfileUI::SlotCols
					: SelectedChooseSlot - (CalyxProfileUI::SlotCount - CalyxProfileUI::SlotCols);
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Enter) || PC.WasInputKeyJustPressed(EKeys::SpaceBar))
			{
				OnChooseOpenClicked();
			}
		}
		else if (Step == ECalProfileStep::Create && !bTypingName)
		{
			const int32 TurnDir = int32(PC.IsInputKeyDown(EKeys::D)) - int32(PC.IsInputKeyDown(EKeys::A));
			if (TurnDir != 0) OrbitYaw = FRotator::NormalizeAxis(OrbitYaw + float(TurnDir) * 110.0f * Dt);

			if (PC.WasInputKeyJustPressed(EKeys::V))
			{
				OnSetCameraPreset(static_cast<CalyxProfileUI::ECamPreset>((int32(CamPreset) + 1) % 3));
			}
			else if (PC.WasInputKeyJustPressed(EKeys::N))
			{
				OverlayWidget->RequestDeferredFocusName(ResolveSlateUserIndex(PC));
			}
			else if (!bBusy && PC.WasInputKeyJustPressed(EKeys::H))
			{
				OnQuickToggleHelmet();
			}
			else if (!bBusy && PC.WasInputKeyJustPressed(EKeys::Up))
			{
				CreateFocusedRow = (CreateFocusedRow + CalyxProfileUI::LookRowCount - 1) % CalyxProfileUI::LookRowCount;
			}
			else if (!bBusy && PC.WasInputKeyJustPressed(EKeys::Down))
			{
				CreateFocusedRow = (CreateFocusedRow + 1) % CalyxProfileUI::LookRowCount;
			}
			else if (!bBusy && PC.WasInputKeyJustPressed(EKeys::Left))
			{
				OnLookOptionStep(true, CreateFocusedRow, -1);
			}
			else if (!bBusy && PC.WasInputKeyJustPressed(EKeys::Right))
			{
				OnLookOptionStep(true, CreateFocusedRow, +1);
			}
			else if (!bBusy && PC.WasInputKeyJustPressed(EKeys::Enter))
			{
				OnCreateSubmit();
			}
			else if (!bBusy && PC.WasInputKeyJustPressed(EKeys::Escape))
			{
				OnCreateBackToSlots();
			}
		}
		else if (Step == ECalProfileStep::Ready)
		{
			const int32 TurnDir = int32(PC.IsInputKeyDown(EKeys::D)) - int32(PC.IsInputKeyDown(EKeys::A));
			if (TurnDir != 0) OrbitYaw = FRotator::NormalizeAxis(OrbitYaw + float(TurnDir) * 110.0f * Dt);
			if (PC.WasInputKeyJustPressed(EKeys::V))
			{
				OnSetCameraPreset(static_cast<CalyxProfileUI::ECamPreset>((int32(CamPreset) + 1) % 3));
			}
			else if (!bBusy && (PC.WasInputKeyJustPressed(EKeys::Enter) || PC.WasInputKeyJustPressed(EKeys::SpaceBar)))
			{
				OnReadyEnter();
			}
			else if (!bBusy && PC.WasInputKeyJustPressed(EKeys::Escape))
			{
				OnReadyChangeSlot();
			}
		}
		else if (Step == ECalProfileStep::Failed && !bBusy)
		{
			if (PC.WasInputKeyJustPressed(EKeys::Enter) || PC.WasInputKeyJustPressed(EKeys::SpaceBar))
			{
				OnFailedRetry();
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Escape))
			{
				OnFailedSignOut();
			}
		}

		SyncOverlay(PC, *Profile);
		return true;
	}

	// ---- Playing phase (sheet open)
	if (bSheetOpen)
	{
		if (PC.WasInputKeyJustPressed(EKeys::Escape))
		{
			if (bSignOutConfirm) bSignOutConfirm = false;
			else CloseSheet(PC, /*bRestoreCursor=*/true);
			PC.FlushPressedKeys();
			SyncOverlay(PC, *Profile);
			return true;
		}

		if (!bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::Tab))
		{
			OnSwitchTab(ActiveTab == CalyxProfileUI::ESheetTab::Gear
				? CalyxProfileUI::ESheetTab::Appearance
				: CalyxProfileUI::ESheetTab::Gear);
		}
		else if (!bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::C))
		{
			CloseSheet(PC, /*bRestoreCursor=*/true);
			PC.FlushPressedKeys();
			SyncOverlay(PC, *Profile);
			return true;
		}
		else if (!bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::I))
		{
			if (ActiveTab == CalyxProfileUI::ESheetTab::Appearance)
			{
				OnSwitchTab(CalyxProfileUI::ESheetTab::Gear);
			}
			else
			{
				CloseSheet(PC, /*bRestoreCursor=*/true);
				PC.FlushPressedKeys();
				SyncOverlay(PC, *Profile);
				return true;
			}
		}
		else if (!bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::Five))
		{
			OnUseSalveClicked();
		}
		else if (!bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::H))
		{
			OnQuickToggleHelmet();
		}
		else if (PC.WasInputKeyJustPressed(EKeys::V))
		{
			OnSetCameraPreset(static_cast<CalyxProfileUI::ECamPreset>((int32(CamPreset) + 1) % 3));
		}
		else if (PC.WasInputKeyJustPressed(EKeys::R))
		{
			if (ActiveTab == CalyxProfileUI::ESheetTab::Appearance) OnRevertStyleClicked();
			else OnCancelPreviewClicked();
		}

		const int32 TurnDir = int32(PC.IsInputKeyDown(EKeys::D)) - int32(PC.IsInputKeyDown(EKeys::A));
		if (TurnDir != 0) OrbitYaw = FRotator::NormalizeAxis(OrbitYaw + float(TurnDir) * 110.0f * Dt);

		if (ActiveTab == CalyxProfileUI::ESheetTab::Gear)
		{
			constexpr int32 TotalSlots = 7 + CalyxGear::BagSize;
			bool bMoved = false;
			if (PC.WasInputKeyJustPressed(EKeys::Left))
			{
				KeyboardGridIndex = (KeyboardGridIndex > 0) ? KeyboardGridIndex - 1 : TotalSlots - 1;
				bMoved = true;
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Right))
			{
				KeyboardGridIndex = (KeyboardGridIndex + 1) % TotalSlots;
				bMoved = true;
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Up))
			{
				if (KeyboardGridIndex >= 7 + CalyxProfileUI::BagCols) KeyboardGridIndex -= CalyxProfileUI::BagCols;
				else if (KeyboardGridIndex >= 7) KeyboardGridIndex = FMath::Clamp(2 + (KeyboardGridIndex - 7), 2, 6);
				else if (KeyboardGridIndex >= 2) KeyboardGridIndex = (KeyboardGridIndex < 4) ? 0 : 1;
				bMoved = true;
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Down))
			{
				if (KeyboardGridIndex < 2) KeyboardGridIndex = (KeyboardGridIndex == 0) ? 2 : 5;
				else if (KeyboardGridIndex < 7) KeyboardGridIndex = 7 + (KeyboardGridIndex - 2);
				else if (KeyboardGridIndex + CalyxProfileUI::BagCols < TotalSlots) KeyboardGridIndex += CalyxProfileUI::BagCols;
				bMoved = true;
			}

			if (bMoved)
			{
				static const ECalSlot Order[7] = { ECalSlot::Spear, ECalSlot::Bow, ECalSlot::Head, ECalSlot::Chest, ECalSlot::Gloves, ECalSlot::Legs, ECalSlot::Back };
				if (KeyboardGridIndex < 7) SelectEquippedSlot(Profile, Order[KeyboardGridIndex]);
				else OnBagSlotClicked(KeyboardGridIndex - 7);
			}

			if (!bBusy && (PC.WasInputKeyJustPressed(EKeys::Enter) || PC.WasInputKeyJustPressed(EKeys::SpaceBar)))
			{
				if (const FCalItemRow* Sel = SelectedItemId.IsValid() ? CalyxGear::Find(Profile->Progress(), SelectedItemId) : nullptr)
				{
					if (Sel->Kind == ECalItem::HealingSalve)
					{
						OnUseSalveClicked();
					}
					else if (CalyxGear::IsCoil(Sel->Kind))
					{
						for (const FCalItemRow& Host : Profile->Progress().Items)
						{
							FCalProgress Test = Profile->Progress();
							FString Err;
							if (CalyxGear::Socket(Test, Host.Id, Sel->Id, Err))
							{
								OnSocketActionClicked(Host.Id, Sel->Id);
								break;
							}
						}
					}
					else if (Sel->Equipped == ECalSlot::None)
					{
						OnConfirmEquipClicked();
					}
					else if (DraftKind == CalyxProfileUI::EDraftKind::UnequipSlot && bPreviewActive && DraftItemId == Sel->Id)
					{
						OnConfirmUnequipClicked();
					}
					else
					{
						OnPreviewUnequipClicked();
					}
				}
			}
		}
		else // Appearance tab
		{
			if (!bBusy && PC.WasInputKeyJustPressed(EKeys::Up))
			{
				StyleFocusedRow = (StyleFocusedRow + CalyxProfileUI::LookRowCount - 1) % CalyxProfileUI::LookRowCount;
			}
			else if (!bBusy && PC.WasInputKeyJustPressed(EKeys::Down))
			{
				StyleFocusedRow = (StyleFocusedRow + 1) % CalyxProfileUI::LookRowCount;
			}
			else if (!bBusy && PC.WasInputKeyJustPressed(EKeys::Left))
			{
				OnLookOptionStep(false, StyleFocusedRow, -1);
			}
			else if (!bBusy && PC.WasInputKeyJustPressed(EKeys::Right))
			{
				OnLookOptionStep(false, StyleFocusedRow, +1);
			}
			else if (!bBusy && PC.WasInputKeyJustPressed(EKeys::Enter))
			{
				if (StyleFocusedRow == 11) OnQuickToggleHelmet();
				else OnSaveStyleClicked();
			}
		}

		SyncOverlay(PC, *Profile);
		return true;
	}

	// ---- Playing phase (sheet closed): open with C or I
	if (!bAltDown && !bCtrlDown && !IsExternalSlateFocusBlocking())
	{
		if (PC.WasInputKeyJustPressed(EKeys::C))
		{
			OpenSheet(PC, CalyxProfileUI::ESheetTab::Gear, /*bFocusBag=*/false);
			SyncOverlay(PC, *Profile);
			return true;
		}
		if (PC.WasInputKeyJustPressed(EKeys::I))
		{
			OpenSheet(PC, CalyxProfileUI::ESheetTab::Gear, /*bFocusBag=*/true);
			SyncOverlay(PC, *Profile);
			return true;
		}
	}

	SyncOverlay(PC, *Profile);
	return false;
}

bool FCalyxProfilePanel::FImpl::PreviewCamera(FMinimalViewInfo& Camera) const
{
	const ACalyxController* PC = OwnerController.Get();
	if (!PC) return false;
	const UCalyxProfileComponent* Profile = ResolveProfile(*PC);
	if (!WantsPreviewCamera(Profile)) return false;

	const ACalyxCharacter* C = ResolveCharacter(*PC);
	if (!C || !C->GetCapsuleComponent()) return false;

	const FVector Feet = C->GetActorLocation() - FVector(0.0, 0.0, C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());

	const float Z = FMath::Clamp(ZoomCurrent, 0.0f, 1.0f);
	double FocusZ = 95.0;
	double Distance = 285.0;
	float FovDeg = 46.0f;
	double CamLift = 14.0;
	if (Z <= 0.5f)
	{
		const float T = Z * 2.0f;
		FocusZ   = FMath::Lerp(95.0, 122.0, T);
		Distance = FMath::Lerp(285.0, 178.0, T);
		FovDeg   = FMath::Lerp(46.0f, 44.0f, T);
		CamLift  = FMath::Lerp(14.0, 8.0, T);
	}
	else
	{
		const float T = (Z - 0.5f) * 2.0f;
		FocusZ   = FMath::Lerp(122.0, 156.0, T);
		Distance = FMath::Lerp(178.0, 98.0, T);
		FovDeg   = FMath::Lerp(44.0f, 40.0f, T);
		CamLift  = FMath::Lerp(8.0, 2.0, T);
	}

	// Orbit around the stationary pawn without touching its transform or mesh rotation.
	const double WorldOrbitYaw = FRotator::NormalizeAxis(C->GetActorRotation().Yaw + OrbitYaw);
	const FVector DirFromChar = FRotator(OrbitPitch, WorldOrbitYaw, 0.0).Vector();
	const FVector CharFocus = Feet + FVector(0.0, 0.0, FocusZ);
	const FVector LookDir2D = (-DirFromChar).GetSafeNormal2D();
	// UE left-handed Z-up: Up x Forward = Right. Truck right so the Seeker sits cleanly left of the right drawer.
	const FVector CamRight = FVector::CrossProduct(FVector::UpVector, LookDir2D).GetSafeNormal();

	const double TanHalf = FMath::Tan(FMath::DegreesToRadians(FovDeg * 0.5f));
	const double RightShift = Distance * TanHalf * 0.34;
	const FVector DesiredLoc = CharFocus + DirFromChar * Distance + FVector(0.0, 0.0, CamLift) + CamRight * RightShift;

	FVector SafeLoc = DesiredLoc;
	double SafeShift = RightShift;
	if (const UWorld* World = C->GetWorld())
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxProfilePreviewCam), false, C);
		FHitResult Hit;
		if (World->SweepSingleByChannel(Hit, CharFocus, DesiredLoc, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(14.0f), Params))
		{
			const double HitDist = FMath::Max(65.0, (Hit.Location - CharFocus).Size() - 6.0);
			const double Ratio = FMath::Clamp(HitDist / FMath::Max(1.0, (DesiredLoc - CharFocus).Size()), 0.25, 1.0);
			SafeLoc = CharFocus + (DesiredLoc - CharFocus) * Ratio;
			SafeShift = RightShift * Ratio;
		}
	}

	const FVector AimTarget = CharFocus + CamRight * SafeShift;
	Camera.Location = SafeLoc;
	Camera.Rotation = (AimTarget - SafeLoc).Rotation();
	Camera.FOV = FovDeg;
	Camera.bConstrainAspectRatio = false;
	return true;
}

void FCalyxProfilePanel::FImpl::SyncOverlay(ACalyxController& PC, UCalyxProfileComponent& Profile)
{
	if (!OverlayWidget.IsValid()) return;
	const ACalyxCharacter* C = ResolveCharacter(PC);
	const bool bUsingBow = C && C->Weapon == ECalyxWeapon::Bow;
	OverlayWidget->UpdateAll(*this, Profile, bUsingBow);
}

void FCalyxProfilePanel::FImpl::Shutdown()
{
	if (ACalyxController* PC = OwnerController.Get())
	{
		ClearDraftAndEndPreview(ResolveProfile(*PC));
		ReleaseCursor(*PC, /*bForceLockGame=*/false);
	}
	if (OverlayWidget.IsValid())
	{
		OverlayWidget->DetachOwner();
		if (FSlateApplication::IsInitialized() && OverlayWidget->HasAnyPanelFocus())
		{
			FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
		}
		if (UGameViewportClient* Viewport = AttachedViewport.Get())
		{
			Viewport->RemoveViewportWidgetContent(OverlayWidget.ToSharedRef());
		}
		OverlayWidget.Reset();
	}
	AttachedViewport.Reset();
	OwnerController.Reset();
	bInitialized = false;
	bSheetOpen = false;
	bCursorOwned = false;
	bPreviewActive = false;
}

// ------------------------------------------------------------------ FCalyxProfilePanel Public API

FCalyxProfilePanel::FCalyxProfilePanel()
	: Impl(MakeUnique<FImpl>())
{
}

FCalyxProfilePanel::~FCalyxProfilePanel()
{
	Shutdown();
}

void FCalyxProfilePanel::Initialize(ACalyxController& PC)
{
	if (!Impl || Impl->bInitialized) return;
	if (!Impl->ShouldEnableForController(PC)) return;
	Impl->OwnerController = &PC;
	Impl->bInitialized = true;
	Impl->TryAttachOverlay(PC);
}

void FCalyxProfilePanel::Shutdown()
{
	if (Impl) Impl->Shutdown();
}

bool FCalyxProfilePanel::IsOpen() const
{
	return Impl && Impl->IsOpenInternal();
}

bool FCalyxProfilePanel::HandleInput(ACalyxController& PC, float Dt, bool bOtherPanelOpen)
{
	return Impl ? Impl->HandleInput(PC, Dt, bOtherPanelOpen) : false;
}

bool FCalyxProfilePanel::PreviewCamera(FMinimalViewInfo& Camera) const
{
	return Impl ? Impl->PreviewCamera(Camera) : false;
}
