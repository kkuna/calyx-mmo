#include "CalyxProfilePanel.h"

#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxGear.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileTypes.h"
#include "CalyxWeaponData.h"
#include "CalyxWeaponKind.h"
#include "CalyxWorld.h"
#include "HuntClientGroup.h"

#include "CalyxDesktop.h"
#include "Engine/UserInterfaceSettings.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Camera/CameraTypes.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/HitResult.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformMisc.h"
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
	constexpr int32 MaxSocketActions = 8;
	constexpr int32 LookRowCount = 12; // 0=Preset, 1=Build, 2=Face, 3=Tone, 4=Style, 5=Hair, 6=Iris, 7=Freckles, 8=Mark, 9=Pigment, 10=Dye, 11=HideHelmet
	constexpr float DefaultDrawerWidth = 668.0f;

	enum class ESheetTab : uint8
	{
		Gear = 0,
		Armory = 1,
		Appearance = 2,
	};

	enum class EDraftKind : uint8
	{
		None = 0,
		EquipItem = 1,
		UnequipSlot = 2,
		Style = 3,
		ArmoryWeapon = 4,
	};

	enum class ESocketActionMode : uint8
	{
		None = 0,
		PickChoice = 1,
		ConfirmSocket = 2,
		ConfirmUnsocket = 3,
	};

	struct FSocketChoice
	{
		bool bUnsocket = false;
		bool bLegal = false;
		FGuid HostId;
		FGuid CoilId;
		int32 SocketIndex = INDEX_NONE;
		ECalItem CoilKind = ECalItem::None;
		FString Label;
		FString ConfirmTitle;
		FString ConfirmDetail;
		FString DeltaOrError;
		FCalGearStats ProjectedStats;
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

	// Grounded Calyx palette with warm burnished brass accents and clear surface hierarchy.
	struct FPalette
	{
		FLinearColor Ivory        = SRGB(247, 242, 232, 1.00f);
		FLinearColor IvorySoft    = SRGB(230, 223, 210, 0.96f);
		FLinearColor IvoryMuted   = SRGB(198, 191, 177, 0.84f);
		FLinearColor Shadow       = SRGB(4, 9, 10, 0.90f);

		FLinearColor PineDeep     = SRGB(10, 18, 19, 0.95f);
		FLinearColor PineScrim    = SRGB(11, 20, 21, 0.88f);
		FLinearColor PineWell     = SRGB(7, 13, 14, 0.97f);
		FLinearColor PineCard     = SRGB(15, 27, 28, 0.92f);
		FLinearColor PineHover    = SRGB(22, 40, 41, 0.97f);
		FLinearColor PinePressed  = SRGB(11, 21, 22, 0.99f);

		FLinearColor Hairline     = SRGB(232, 216, 184, 0.24f);
		FLinearColor HairlineHi   = SRGB(238, 222, 190, 0.48f);

		// Warm Burnished Brass / Draft Preview
		FLinearColor Brass        = SRGB(228, 176, 92, 1.00f);
		FLinearColor BrassSoft    = SRGB(228, 176, 92, 0.50f);
		FLinearColor BrassBright  = SRGB(250, 224, 154, 1.00f);
		FLinearColor DraftFill    = SRGB(42, 32, 16, 0.95f);

		// Verdigris Teal / Committed Saved State
		FLinearColor TealDeep     = SRGB(20, 64, 60, 0.94f);
		FLinearColor Teal         = SRGB(68, 176, 164, 1.00f);
		FLinearColor TealSoft     = SRGB(68, 176, 164, 0.46f);
		FLinearColor TealBright   = SRGB(152, 236, 224, 1.00f);
		FLinearColor SavedFill    = SRGB(13, 35, 34, 0.94f);

		// Terracotta Ember / Error & Destructive
		FLinearColor Ember        = SRGB(224, 98, 72, 1.00f);
		FLinearColor EmberSoft    = SRGB(224, 98, 72, 0.52f);
		FLinearColor EmberBright  = SRGB(250, 162, 132, 1.00f);
		FLinearColor EmberFill    = SRGB(48, 20, 17, 0.95f);

		// Rarity tints
		FLinearColor RarityCommon = SRGB(228, 222, 208, 0.96f);
		FLinearColor RarityRare   = SRGB(106, 204, 232, 1.00f);
		FLinearColor RarityEpic   = SRGB(220, 154, 242, 1.00f);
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
		case ECalSlot::Primary:   return TEXT("SLOT 1");
		case ECalSlot::Secondary: return TEXT("SLOT 2");
		case ECalSlot::Head:      return TEXT("HEAD");
		case ECalSlot::Chest:     return TEXT("CHEST");
		case ECalSlot::Gloves:    return TEXT("GLOVES");
		case ECalSlot::Legs:      return TEXT("LEGS");
		case ECalSlot::Back:      return TEXT("BACK");
		default:                  return TEXT("ITEM");
		}
	}

	static const TCHAR* SlotCategoryTag(ECalItem Kind, ECalSlot Slot)
	{
		if (CalyxGear::IsCoil(Kind)) return TEXT("COIL");
		if (Kind == ECalItem::HealingSalve) return TEXT("SALVE");
		if (Kind == ECalItem::Sunleaf) return TEXT("HERB");
		if (CalyxGear::IsWeapon(Kind)) return TEXT("WEAPON");
		return SlotLabel(Slot);
	}

	static ECalyxWeapon ResolveActiveWeapon(const ACalyxCharacter* C, const FCalProgress& Saved)
	{
		const ECalyxWeapon Primary = CalyxGear::WeaponAt(Saved, false);
		const ECalyxWeapon Secondary = CalyxGear::WeaponAt(Saved, true);
		if (C && CalyxRoster::Valid(C->Weapon) && (C->Weapon == Primary || C->Weapon == Secondary))
		{
			return C->Weapon;
		}
		return Primary;
	}

	static bool TryWeaponFromItem(ECalItem Kind, ECalyxWeapon& OutWeapon)
	{
		for (int32 i = 0; i < CalyxRoster::WeaponCount; ++i)
		{
			const ECalyxWeapon W = static_cast<ECalyxWeapon>(i);
			if (CalyxGear::WeaponKind(W) == Kind)
			{
				OutWeapon = W;
				return true;
			}
		}
		return false;
	}

	static const FCalItemRow* FindOwnedWeapon(const FCalProgress& Saved, ECalyxWeapon Weapon)
	{
		const ECalItem Kind = CalyxGear::WeaponKind(Weapon);
		if (Kind == ECalItem::None) return nullptr;
		for (const FCalItemRow& Row : Saved.Items)
		{
			if (Row.Kind == Kind) return &Row;
		}
		return nullptr;
	}

	static const TCHAR* WeaponControlsSummary(ECalyxWeapon Weapon)
	{
		switch (Weapon)
		{
		case ECalyxWeapon::Spear:
			return TEXT("LMB: 3-Hit Thrust Combo  \u00B7  RMB: Hold Kinetic Shield Guard (blocks & builds charge)");
		case ECalyxWeapon::Bow:
			return TEXT("LMB: Draw & Loose Arrow  \u00B7  RMB: Hold Aim Zoom (2.0\u00D7 weakpoint crit)");
		case ECalyxWeapon::Maul:
			return TEXT("LMB: Wide Maul Swing  \u00B7  RMB: Hold Charged Maul Smash (heavy stagger)");
		case ECalyxWeapon::Pulse:
			return TEXT("LMB: Pulse Bolt  \u00B7  RMB: Hold Charged Pulse Lob (scaling AoE blast)");
		case ECalyxWeapon::Mender:
			return TEXT("LMB: Mender Bolt  \u00B7  RMB: Hold Targeted Heal Beam (restores ally HP)");
		default:
			return TEXT("");
		}
	}

	static const TCHAR* SkillShortSummary(ECalAction Action)
	{
		switch (Action)
		{
		case ECalAction::Lunge:     return TEXT("Gap closer & high threat");
		case ECalAction::Taunt:     return TEXT("AoE taunt + brief shield");
		case ECalAction::Slam:      return TEXT("Cone stagger & weakpoint expose");
		case ECalAction::Dome:      return TEXT("Ally damage-reduction field");
		case ECalAction::Fire:      return TEXT("Ignites canisters + Burn DoT");
		case ECalAction::Frost:     return TEXT("Builds Frost / Brittle");
		case ECalAction::Tear:      return TEXT("Delayed sonic part-strip blast");
		case ECalAction::Volley:    return TEXT("3-arrow spread volley");
		case ECalAction::Cleave:    return TEXT("Wide cleave + armor shred");
		case ECalAction::Whirlwind: return TEXT("Spinning multi-hit AoE");
		case ECalAction::Leap:      return TEXT("Leap slam, bonus part tear");
		case ECalAction::Overdrive: return TEXT("Attack speed + shock buildup");
		case ECalAction::Blaze:     return TEXT("Impact + burning fire pool");
		case ECalAction::Tether:    return TEXT("Roots & slows charging foes");
		case ECalAction::Nova:      return TEXT("Ranged Frost burst + expose");
		case ECalAction::Beam:      return TEXT("Channeled piercing shock beam");
		case ECalAction::Circle:    return TEXT("Deployable AoE healing zone");
		case ECalAction::Purge:     return TEXT("Cleanse ailments + burst heal");
		case ECalAction::Mark:      return TEXT("+20% party weakpoint damage");
		case ECalAction::Beacon:    return TEXT("Ally shield + 2\u00D7 rescue speed");
		default:                    return TEXT("");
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

	static FString FullItemName(ECalItem Kind)
	{
		return FString(SafeText(CalyxGear::Info(Kind).Name));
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
		Add(FormatPctDelta(TEXT("Damage"), Saved.HitScale, Draft.HitScale));
		Add(FormatPctDelta(TEXT("Weakpoint"), Saved.WeakScale, Draft.WeakScale));
		Add(FormatPctDelta(TEXT("Part Tear"), Saved.TearScale, Draft.TearScale));
		Add(FormatPctDelta(TEXT("Frost"), Saved.FrostScale, Draft.FrostScale));
		Add(FormatPctDelta(TEXT("Taken"), Saved.DamageTaken, Draft.DamageTaken));
		Add(FormatPctDelta(TEXT("Healing"), Saved.HealingScale, Draft.HealingScale));
		Add(FormatPctDelta(TEXT("Stamina"), Saved.RegenScale, Draft.RegenScale));
		Add(FormatPctDelta(TEXT("Cooldown"), Saved.CooldownScale, Draft.CooldownScale));
		Add(FormatPctDelta(TEXT("Threat"), Saved.ThreatScale, Draft.ThreatScale));
		return Parts.Num() > 0 ? FString::Join(Parts, TEXT("  \u00B7  ")) : TEXT("No stat change");
	}

	static FString BuildPrimaryStatsLine(const FCalGearStats& S)
	{
		return FString::Printf(
			TEXT("Armor %d   \u00B7   Power %d   \u00B7   Taken %d%%   \u00B7   Weak %d%%   \u00B7   Tear %d%%   \u00B7   CD %d%%"),
			S.Armor,
			S.Power,
			FMath::RoundToInt(S.DamageTaken * 100.0f),
			FMath::RoundToInt(S.WeakScale * 100.0f),
			FMath::RoundToInt(S.TearScale * 100.0f),
			FMath::RoundToInt(S.CooldownScale * 100.0f));
	}

	static FString BuildSecondaryStatsLine(const FCalGearStats& S)
	{
		TArray<FString> Parts;
		if (FMath::Abs(S.HitScale - 1.0f) > 0.005f) Parts.Add(FString::Printf(TEXT("Damage %d%%"), FMath::RoundToInt(S.HitScale * 100.0f)));
		if (FMath::Abs(S.FrostScale - 1.0f) > 0.005f) Parts.Add(FString::Printf(TEXT("Frost %d%%"), FMath::RoundToInt(S.FrostScale * 100.0f)));
		if (FMath::Abs(S.HealingScale - 1.0f) > 0.005f) Parts.Add(FString::Printf(TEXT("Healing %d%%"), FMath::RoundToInt(S.HealingScale * 100.0f)));
		if (FMath::Abs(S.RegenScale - 1.0f) > 0.005f) Parts.Add(FString::Printf(TEXT("Stamina %d%%"), FMath::RoundToInt(S.RegenScale * 100.0f)));
		if (FMath::Abs(S.ThreatScale - 1.0f) > 0.005f) Parts.Add(FString::Printf(TEXT("Threat %d%%"), FMath::RoundToInt(S.ThreatScale * 100.0f)));
		return FString::Join(Parts, TEXT("   \u00B7   "));
	}

	static FString BuildWeaponSkillsLine(const UCalyxProfileComponent& Profile, ECalyxWeapon Weapon, int32 WeaponXP)
	{
		TArray<FString> Skills;
		Skills.Reserve(CalyxWeapons::SkillSlotCount);
		for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
		{
			const ECalAction Act = CalyxWeapons::Skill(Weapon, Slot);
			const TCHAR* Name = SafeText(CalyxWeapons::Get(Act).Name);
			const bool bUnlocked = Profile.AllowsSkill(Weapon, Slot) || CalyxGear::SkillUnlocked(WeaponXP, Slot);
			Skills.Add(FString::Printf(TEXT("[%d] %s %s"), Slot + 1, bUnlocked ? TEXT("\u25CF") : TEXT("\u25CB"), Name));
		}
		return FString::Join(Skills, TEXT("   \u00B7   "));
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

	static void BuildSocketChoices(
		const FCalProgress& Saved,
		const FCalItemRow& SelRow,
		ECalyxWeapon ActiveWeapon,
		TArray<FSocketChoice>& OutChoices)
	{
		OutChoices.Reset();
		const FCalGearStats SavedStats = CalyxGear::Stats(Saved, ActiveWeapon);
		const FCalItemInfo& SelInfo = CalyxGear::Info(SelRow.Kind);

		if (CalyxGear::IsCoil(SelRow.Kind))
		{
			const TCHAR* CoilName = SafeText(SelInfo.Name);
			for (const FCalItemRow& Host : Saved.Items)
			{
				if (OutChoices.Num() >= MaxSocketActions) break;
				const FCalItemInfo& HInfo = CalyxGear::Info(Host.Kind);
				if (HInfo.Sockets <= 0) continue;

				FCalProgress Test = Saved;
				FString Err;
				const bool bCanSock = CalyxGear::Socket(Test, Host.Id, SelRow.Id, Err);
				const FCalGearStats Proj = bCanSock ? CalyxGear::Stats(Test, ActiveWeapon) : SavedStats;
				const FString Delta = bCanSock ? BuildStatComparisonSummary(SavedStats, Proj) : (Err.IsEmpty() ? TEXT("Unavailable") : Err);
				const TCHAR* Where = (Host.Equipped != ECalSlot::None) ? TEXT("Equipped") : TEXT("Pack");

				FSocketChoice C;
				C.bUnsocket = false;
				C.bLegal = bCanSock;
				C.HostId = Host.Id;
				C.CoilId = SelRow.Id;
				C.CoilKind = SelRow.Kind;
				C.ProjectedStats = Proj;
				C.DeltaOrError = Delta;
				C.Label = FString::Printf(TEXT("Socket into %s (%s)  \u2014  %s"), SafeText(HInfo.Name), Where, *Delta);
				C.ConfirmTitle = TEXT("CONFIRM SOCKET COIL");
				C.ConfirmDetail = FString::Printf(TEXT("%s  \u2192  %s (%s)"), CoilName, SafeText(HInfo.Name), Where);
				OutChoices.Add(MoveTemp(C));
			}
			return;
		}

		if (SelInfo.Sockets <= 0) return;

		const TCHAR* HostName = SafeText(SelInfo.Name);
		const TCHAR* HostWhere = (SelRow.Equipped != ECalSlot::None) ? TEXT("Equipped") : TEXT("Pack");

		// 1. Existing socketed coils -> Unsocket back into Pack (0-based SocketIndex)
		for (int32 SockIdx = 0; SockIdx < SelRow.Coils.Num(); ++SockIdx)
		{
			if (OutChoices.Num() >= MaxSocketActions) break;
			const ECalItem SocketedKind = SelRow.Coils[SockIdx];
			const TCHAR* CoilName = SafeText(CalyxGear::Info(SocketedKind).Name);

			FCalProgress Test = Saved;
			FString Err;
			const bool bCanUnsock = CalyxGear::Unsocket(Test, SelRow.Id, SockIdx, Err);
			const FCalGearStats Proj = bCanUnsock ? CalyxGear::Stats(Test, ActiveWeapon) : SavedStats;
			const FString Delta = bCanUnsock ? BuildStatComparisonSummary(SavedStats, Proj) : (Err.IsEmpty() ? TEXT("Cannot remove") : Err);

			FSocketChoice C;
			C.bUnsocket = true;
			C.bLegal = bCanUnsock;
			C.HostId = SelRow.Id;
			C.SocketIndex = SockIdx;
			C.CoilKind = SocketedKind;
			C.ProjectedStats = Proj;
			C.DeltaOrError = Delta;
			C.Label = FString::Printf(TEXT("Remove Socket %d: %s  \u2014  %s"), SockIdx + 1, CoilName, *Delta);
			C.ConfirmTitle = TEXT("CONFIRM REMOVE COIL");
			C.ConfirmDetail = FString::Printf(TEXT("Return %s (Socket %d) from %s (%s) to Pack"), CoilName, SockIdx + 1, HostName, HostWhere);
			OutChoices.Add(MoveTemp(C));
		}

		// 2. Open sockets -> Socket a coil from Pack
		if (SelRow.Coils.Num() < SelInfo.Sockets)
		{
			for (const FCalItemRow& BagItem : Saved.Items)
			{
				if (OutChoices.Num() >= MaxSocketActions) break;
				if (BagItem.Equipped != ECalSlot::None || !CalyxGear::IsCoil(BagItem.Kind)) continue;
				const TCHAR* CoilName = SafeText(CalyxGear::Info(BagItem.Kind).Name);

				FCalProgress Test = Saved;
				FString Err;
				const bool bCanSock = CalyxGear::Socket(Test, SelRow.Id, BagItem.Id, Err);
				const FCalGearStats Proj = bCanSock ? CalyxGear::Stats(Test, ActiveWeapon) : SavedStats;
				const FString Delta = bCanSock ? BuildStatComparisonSummary(SavedStats, Proj) : (Err.IsEmpty() ? TEXT("Unavailable") : Err);

				FSocketChoice C;
				C.bUnsocket = false;
				C.bLegal = bCanSock;
				C.HostId = SelRow.Id;
				C.CoilId = BagItem.Id;
				C.CoilKind = BagItem.Kind;
				C.ProjectedStats = Proj;
				C.DeltaOrError = Delta;
				C.Label = FString::Printf(TEXT("Socket %s  \u2014  %s"), CoilName, *Delta);
				C.ConfirmTitle = TEXT("CONFIRM SOCKET COIL");
				C.ConfirmDetail = FString::Printf(TEXT("%s  \u2192  %s (%s)"), CoilName, HostName, HostWhere);
				OutChoices.Add(MoveTemp(C));
			}
		}
	}

	struct FUiSyncKey
	{
		bool bValid = false;
		ECalProfileStep Step = ECalProfileStep::Guest;
		int32 LocalSlot = 0;
		int32 Revision = -1;
		int32 ItemCount = 0;
		int32 TotalSocketedCoils = 0;
		int32 XP = 0;
		int32 SpearXP = 0;
		int32 BowXP = 0;
		int32 MaulXP = 0;
		int32 PulseXP = 0;
		int32 MenderXP = 0;
		int32 Shards = 0;
		int32 Salvage = 0;
		FCalLook SavedLook;
		FCalOutfit WornOutfit;
		FString SavedName;
		FString ServerNotice;
		FString LocalNotice;
		bool bLocalNoticeError = false;
		bool bBusy = false;
		bool bPendingWeaponChange = false;
		bool bAtCamp = false;
		ECalyxWeapon ActiveWeapon = ECalyxWeapon::Spear;
		bool bArmoryTargetSecondary = false;
		ECalyxWeapon ArmoryFocusedWeapon = ECalyxWeapon::Spear;
		FKey SalveKey;
		bool bSheetOpen = false;
		ESheetTab ActiveTab = ESheetTab::Gear;
		bool bPreviewActive = false;
		EDraftKind DraftKind = EDraftKind::None;
		FGuid SelectedItemId;
		ECalSlot SelectedEquipSlot = ECalSlot::None;
		FGuid DraftItemId;
		ECalSlot DraftSlot = ECalSlot::None;
		ESocketActionMode SocketMode = ESocketActionMode::None;
		int32 SocketChoiceIndex = 0;
		FGuid PendingSocketHostId;
		FGuid PendingSocketCoilId;
		int32 PendingUnsocketIndex = INDEX_NONE;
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
		bool bExitConfirm = false;
		ECamPreset CamPreset = ECamPreset::Full;
		int32 DrawerWidthPx = 668;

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
		FButtonStyle KinButtonStyle, KinSelectedButtonStyle;

		FEditableTextBoxStyle InputStyle;
		FScrollBoxStyle ScrollBoxStyle;
		FScrollBarStyle ScrollBarStyle;

		// Generous, legible desktop RPG type scale (never sub-10pt).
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
			: DrawerBrush(Colors.PineDeep, 4.0f, Colors.Hairline, 1.0f)
			, PillSavedBrush(Colors.PineScrim, 4.0f, Colors.TealSoft, 1.15f)
			, PillDraftBrush(Colors.DraftFill, 4.0f, Colors.Brass, 1.35f)
			, CameraBarBrush(Colors.PineScrim, 4.0f, Colors.Hairline, 1.0f)
			, WellBrush(Colors.PineWell, 3.0f, Colors.Hairline, 1.0f)
			, CardBrush(Colors.PineCard, 3.0f, WithAlpha(Colors.Hairline, 0.80f), 1.0f)
			, CardSavedBrush(Colors.SavedFill, 3.0f, Colors.TealSoft, 1.15f)
			, CardDraftBrush(Colors.DraftFill, 3.0f, Colors.Brass, 1.35f)
			, RowFocusBrush(SRGB(22, 40, 41, 0.92f), 3.0f, Colors.Brass, 1.2f)
			, NoticeInfoBrush(SRGB(14, 34, 35, 0.95f), 3.0f, Colors.TealSoft, 1.0f)
			, NoticeDraftBrush(Colors.DraftFill, 3.0f, Colors.BrassSoft, 1.15f)
			, NoticeErrorBrush(Colors.EmberFill, 3.0f, Colors.EmberSoft, 1.15f)
			, BadgeLocalBrush(SRGB(16, 48, 46, 0.94f), 2.5f, Colors.TealSoft, 1.0f)
			, BadgeDraftBrush(SRGB(56, 40, 16, 0.96f), 2.5f, Colors.Brass, 1.15f)
			, BadgeSavedBrush(SRGB(14, 50, 46, 0.94f), 2.5f, Colors.TealSoft, 1.0f)
			, SwatchFrameBrush(FLinearColor::Transparent, 2.0f, Colors.HairlineHi, 1.0f)
			, SwatchActiveFrameBrush(FLinearColor::Transparent, 2.0f, Colors.BrassBright, 1.8f)
			, BrassRuleBrush(Colors.Brass)
			, TealRuleBrush(Colors.Teal)
			, EmberRuleBrush(Colors.Ember)
			, HairlineRuleBrush(Colors.Hairline)
			, BarTrackBrush(SRGB(6, 12, 13, 0.96f))
			, BarFillTealBrush(Colors.Teal)
			, WhiteBrush(FLinearColor::White)
			, FontHero(FCoreStyle::GetDefaultFontStyle("Bold", 19.0f))
			, FontTitle(FCoreStyle::GetDefaultFontStyle("Bold", 14.5f))
			, FontSection(FCoreStyle::GetDefaultFontStyle("Bold", 11.5f))
			, FontBody(FCoreStyle::GetDefaultFontStyle("Regular", 12.2f))
			, FontBodyBold(FCoreStyle::GetDefaultFontStyle("Bold", 12.5f))
			, FontSmall(FCoreStyle::GetDefaultFontStyle("Regular", 11.0f))
			, FontSmallBold(FCoreStyle::GetDefaultFontStyle("Bold", 11.2f))
			, FontLabel(FCoreStyle::GetDefaultFontStyle("Bold", 10.5f))
			, FontMicro(FCoreStyle::GetDefaultFontStyle("Regular", 10.0f))
		{
			auto MakeBtn = [this](
				const FLinearColor& Fill,
				const FLinearColor& HoverFill,
				const FLinearColor& Outline,
				const FLinearColor& HoverOutline,
				const FMargin& Pad,
				float Radius = 3.0f,
				float OutlineW = 1.0f)
			{
				FButtonStyle S;
				S.SetNormal(FSlateRoundedBoxBrush(Fill, Radius, Outline, OutlineW));
				S.SetHovered(FSlateRoundedBoxBrush(HoverFill, Radius, HoverOutline, OutlineW));
				S.SetPressed(FSlateRoundedBoxBrush(Colors.PinePressed, Radius, HoverOutline, OutlineW));
				S.SetDisabled(FSlateRoundedBoxBrush(WithAlpha(Colors.PineWell, 0.52f), Radius, WithAlpha(Colors.Hairline, 0.30f), 1.0f));
				S.SetNormalPadding(Pad);
				S.SetPressedPadding(FMargin(Pad.Left, Pad.Top + 0.5f, Pad.Right, FMath::Max(0.0f, Pad.Bottom - 0.5f)));
				return S;
			};

			const FMargin StdPad(11.0f, 6.0f);
			const FMargin CompactPad(8.0f, 4.0f);

			SubtleButtonStyle       = MakeBtn(Colors.PineWell, Colors.PineHover, Colors.Hairline, Colors.HairlineHi, StdPad);
			BrassButtonStyle        = MakeBtn(SRGB(44, 34, 18, 0.95f), SRGB(62, 48, 25, 0.98f), Colors.BrassSoft, Colors.Brass, StdPad);
			// Compact padding keeps the longest kin names legible in a side-by-side desktop session.
			KinButtonStyle = SubtleButtonStyle;
			KinSelectedButtonStyle = BrassButtonStyle;
			for (FButtonStyle* Button : { &KinButtonStyle, &KinSelectedButtonStyle })
			{
				Button->SetNormalPadding(FMargin(3.f, 5.f));
				Button->SetPressedPadding(FMargin(3.f, 6.f, 3.f, 4.f));
			}
			TealButtonStyle         = MakeBtn(SRGB(16, 60, 56, 0.96f), SRGB(22, 82, 76, 0.99f), Colors.TealSoft, Colors.TealBright, StdPad, 3.0f, 1.15f);
			EmberButtonStyle        = MakeBtn(SRGB(52, 22, 19, 0.94f), SRGB(74, 30, 25, 0.98f), Colors.EmberSoft, Colors.Ember, StdPad);
			TabActiveButtonStyle    = MakeBtn(SRGB(18, 56, 52, 0.97f), SRGB(22, 70, 65, 0.99f), Colors.Teal, Colors.TealBright, FMargin(9.0f, 5.0f), 3.0f, 1.25f);
			TabIdleButtonStyle      = MakeBtn(Colors.PineWell, Colors.PineHover, Colors.Hairline, Colors.HairlineHi, FMargin(9.0f, 5.0f));
			SlotButtonStyle         = MakeBtn(Colors.PineCard, Colors.PineHover, WithAlpha(Colors.Hairline, 0.75f), Colors.Brass, FMargin(8.0f, 10.0f));
			SlotSelectedButtonStyle = MakeBtn(Colors.SavedFill, SRGB(18, 54, 51, 0.98f), Colors.Teal, Colors.TealBright, FMargin(8.0f, 10.0f), 3.0f, 1.5f);
			CellButtonStyle         = MakeBtn(Colors.PineWell, Colors.PineHover, WithAlpha(Colors.Hairline, 0.55f), Colors.BrassSoft, FMargin(5.0f, 3.5f), 2.5f);
			CellSelectedButtonStyle = MakeBtn(SRGB(20, 38, 39, 0.97f), SRGB(26, 50, 51, 0.99f), Colors.IvorySoft, Colors.Ivory, FMargin(5.0f, 3.5f), 2.5f, 1.45f);
			CellDraftButtonStyle    = MakeBtn(Colors.DraftFill, SRGB(56, 42, 20, 0.98f), Colors.Brass, Colors.BrassBright, FMargin(5.0f, 3.5f), 2.5f, 1.5f);
			CellSavedButtonStyle    = MakeBtn(Colors.SavedFill, SRGB(18, 48, 46, 0.97f), Colors.TealSoft, Colors.Teal, FMargin(5.0f, 3.5f), 2.5f, 1.2f);
			StepButtonStyle         = MakeBtn(Colors.PineWell, Colors.PineHover, Colors.Hairline, Colors.Brass, CompactPad, 2.5f);
			SwatchButtonStyle       = MakeBtn(FLinearColor::Transparent, WithAlpha(Colors.Ivory, 0.16f), FLinearColor::Transparent, Colors.Ivory, FMargin(1.5f), 2.0f);

			FTextBlockStyle InputTextStyle = FTextBlockStyle::GetDefault();
			InputTextStyle
				.SetFont(FontBodyBold)
				.SetColorAndOpacity(Colors.Ivory)
				.SetSelectedBackgroundColor(Colors.TealDeep);

			InputStyle = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
			InputStyle
				.SetBackgroundImageNormal(FSlateRoundedBoxBrush(Colors.PineWell, 3.0f, Colors.HairlineHi, 1.0f))
				.SetBackgroundImageHovered(FSlateRoundedBoxBrush(Colors.PineWell, 3.0f, Colors.BrassSoft, 1.15f))
				.SetBackgroundImageFocused(FSlateRoundedBoxBrush(Colors.PineWell, 3.0f, Colors.Teal, 1.5f))
				.SetBackgroundImageReadOnly(FSlateRoundedBoxBrush(Colors.PineDeep, 3.0f, Colors.Hairline, 1.0f))
				.SetBackgroundColor(FLinearColor::White)
				.SetForegroundColor(Colors.Ivory)
				.SetFocusedForegroundColor(Colors.Ivory)
				.SetReadOnlyForegroundColor(Colors.IvoryMuted)
				.SetPadding(FMargin(11.0f, 7.0f))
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
				.SetVerticalBackgroundImage(FSlateRoundedBoxBrush(SRGB(7, 14, 15, 0.55f), 2.5f))
				.SetVerticalTopSlotImage(NoBrush)
				.SetVerticalBottomSlotImage(NoBrush)
				.SetHorizontalTopSlotImage(NoBrush)
				.SetHorizontalBottomSlotImage(NoBrush)
				.SetNormalThumbImage(FSlateRoundedBoxBrush(WithAlpha(Colors.Brass, 0.50f), 2.5f))
				.SetHoveredThumbImage(FSlateRoundedBoxBrush(WithAlpha(Colors.Brass, 0.80f), 2.5f))
				.SetDraggedThumbImage(FSlateRoundedBoxBrush(Colors.Brass, 2.5f));
		}
	};
}

class SCalyxProfileOverlay;

// ------------------------------------------------------------------ Private Presenter Implementation

namespace CalyxProfileUI
{
	// What each preset must hold, in centimetres above her feet and out from her middle. The reed crown's tips stand at 198.
	// The room over her head never depends on what she wears, so trying on a crown does not move the camera.
	struct FPreviewShot
	{
		double Low, High, Reach, Toes; // Toes: how far boots stand ahead of her middle, where the shot ends at the ground
		double Bar;                    // 1 keeps the camera bar's strip free below Low
		double Settle;                 // where spare height goes: 0 all below her, 0.5 evenly
		double Fov;
		double Level;                  // degrees taken off the orbit's pitch, which rests at 4. All of it puts the lens at her own eye height
	};
	// Her eyes stand at 159 and bare hair ends below 182. Creation never shows a hat, so there the closer shots fit the head itself.
	constexpr FPreviewShot PreviewShots[2][3] =
	{
		{
			{  -3.0, 201.0, 50.0, 30.0, 1.0, 0.5, 46.0, 0.0 }, // Full: boots to crown
			{  84.0, 201.0, 46.0,  0.0, 0.0, 0.0, 44.0, 2.0 }, // Torso: upper hips to crown
			{ 120.0, 201.0, 34.0,  0.0, 0.0, 0.0, 40.0, 4.0 }, // Face: chest to crown, her eyes a little below the middle
		},
		{
			{  -3.0, 201.0, 50.0, 30.0, 1.0, 0.5, 46.0, 0.0 },
			{  84.0, 186.0, 46.0,  0.0, 0.0, 0.0, 44.0, 2.0 }, // her eyes nearly a third of the way down
			{ 130.0, 184.0, 30.0,  0.0, 0.0, 0.0, 40.0, 4.0 }, // her eyes in the middle
		},
	};
	constexpr double PreviewWidestFov = 78.0;
	constexpr float PreviewBall = 14.0f; // the camera's own room

	/** One shot of her on this screen, and every place a camera could take it from. */
	struct FPreviewFrame
	{
		FPreviewShot Shot;
		FVector2D Screen;
		FVector Feet;
		double Left, Right, Top, Bottom; // the part of the screen she may fill, from -1 to 1 each way
		double Pitch, Sin, Cos;          // the camera's downward pitch in degrees
		double LensAspect;

		double Lens(double Widen) const { return FMath::Lerp(Shot.Fov, PreviewWidestFov, Widen); }
		FVector Middle() const { return Feet + FVector(0.0, 0.0, (Shot.Low + Shot.High) * 0.5); }
		FVector Place(double Yaw, double Fov) const;
		bool IsClear(const UWorld& World, const AActor& Her, double Yaw, double Fov) const;
	};

	/** Scenery only. A friend who walks past must not push the camera about. */
	static FCollisionResponseParams PreviewScenery()
	{
		FCollisionResponseParams Scenery;
		Scenery.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
		return Scenery;
	}
}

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
	bool bExitConfirm = false;
	double ExitConfirmUntil = 0.0;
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

	// Playing Camp Armory state
	bool bArmoryTargetSecondary = false;
	ECalyxWeapon ArmoryFocusedWeapon = ECalyxWeapon::Spear;
	ECalyxWeapon LastClickedArmoryWeapon = ECalyxWeapon::Spear;
	double LastArmoryClickTime = -10.0;

	// Playing Draft Preview state
	CalyxProfileUI::EDraftKind DraftKind = CalyxProfileUI::EDraftKind::None;
	FGuid DraftItemId;
	ECalSlot DraftSlot = ECalSlot::None;
	FCalLook DraftStyle;
	int32 StylePresetIndex = 0;
	int32 StyleFocusedRow = 0;
	bool bPreviewActive = false;

	// Explicit Coil Socket / Unsocket selection & confirmation state (mouse + keyboard)
	CalyxProfileUI::ESocketActionMode SocketMode = CalyxProfileUI::ESocketActionMode::None;
	int32 SocketChoiceIndex = 0;
	FGuid PendingSocketHostId;
	FGuid PendingSocketCoilId;
	int32 PendingUnsocketIndex = INDEX_NONE;

	// Transaction completion tracking (covers sync standalone + async server commits cleanly)
	bool bWasBusy = false;
	bool bActionSubmitted = false;
	int32 LastObservedRevision = -1;
	ECalProfileStep LastStep = ECalProfileStep::Guest;

	// Local notice for client-side feedback
	FString LocalNotice;
	bool bLocalNoticeError = false;

	// Preview camera state. OrbitYaw is always the angle between her front and the camera, to her right when positive.
	// From her left front all five weapons stand clear of her face. Both staffs cross it from the other side.
	static constexpr float HeroYaw = -22.0f;
	float OrbitYaw = HeroYaw;
	float OrbitPitch = 4.0f;
	float ZoomTarget = 0.0f; // 0 = Full, 0.5 = Torso, 1.0 = Face
	float ZoomCurrent = 0.0f;
	CalyxProfileUI::ECamPreset CamPreset = CalyxProfileUI::ECamPreset::Full;

	// Where the camera stands round her. StagePreview settles it once a frame, before the camera is asked for.
	TWeakObjectPtr<USkeletalMeshComponent> StageMesh; // the body on show. Only its local drawing ever turns
	FRotator StageMeshRest = FRotator::ZeroRotator;
	FVector StageFeet = FVector::ZeroVector;
	double StageTurn = 0.0;  // degrees the drawn body stands away from its capsule
	double StageYaw = 0.0;   // world direction from her to the camera
	double StageWiden = 0.0; // 0 the preset's own lens, 1 the widest
	double StageRetry = 0.0;
	bool bStageClear = false;
	mutable double LensAspect = 16.0 / 9.0;
	TWeakObjectPtr<USpotLightComponent> PortraitLight; // only while a new Seeker is made, and only on this machine

	// Responsive layout metrics
	float CurrentDrawerWidth = CalyxProfileUI::DefaultDrawerWidth;
	float CurrentViewportScale = 1.0f;
	float CurrentDrawerMaxHeight = 960.0f;

	// Helpers
	bool ShouldEnableForController(const ACalyxController& PC) const;
	bool TryAttachOverlay(ACalyxController& PC);
	ACalyxCharacter* ResolveCharacter(const ACalyxController& PC) const;
	UCalyxProfileComponent* ResolveProfile(const ACalyxController& PC) const;
	bool IsExternalSlateFocusBlocking() const;
	int32 ResolveSlateUserIndex(const ACalyxController& PC) const;
	float GetUserUiScale(const ACalyxController& PC) const;
	void UpdateResponsiveMetrics(const ACalyxController& PC);

	void AcquireCursor(ACalyxController& PC);
	void ReleaseCursor(ACalyxController& PC, bool bForceLockGame = false);
	void ReturnFocusToGameViewport(ACalyxController& PC);
	void MarkInputConsumedThisFrame();

	bool IsPreGamePhase(ECalProfileStep Step) const;
	bool WantsPreviewCamera(const UCalyxProfileComponent* Profile) const;
	bool IsOpenInternal() const;

	void OpenSheet(ACalyxController& PC, CalyxProfileUI::ESheetTab Tab, bool bFocusBag);
	void CloseSheet(ACalyxController& PC, bool bRestoreCursor);
	void ResetSocketFlow();
	void ClearDraftAndEndPreview(UCalyxProfileComponent* Profile);
	void FinishSubmittedActionIfReady(UCalyxProfileComponent* Profile);
	void ApplyCreatePreview(UCalyxProfileComponent* Profile);
	void ApplyStyleDraftPreview(UCalyxProfileComponent* Profile);
	void ApplyArmoryDraftPreview(UCalyxProfileComponent* Profile);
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
	void OnChooseSettingsClicked();
	void OnChooseExitClicked();
	void OnChooseExitCancelClicked();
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
	void OnCycleTab(int32 Delta);
	void OnOpenArmoryForSlot(bool bSecondary, ECalyxWeapon FocusWeapon);
	void OnArmorySlotClicked(bool bSecondary);
	void OnArmoryWeaponClicked(ECalyxWeapon Weapon);
	void OnArmoryCommitClicked();
	void OnArmoryRevertClicked();
	void OnCloseSheetClicked();
	void OnSignOutClicked();
	void OnSignOutCancelClicked();
	void OnEquipSlotClicked(ECalSlot Slot);
	void OnBagSlotClicked(int32 BagIndex);
	void OnConfirmEquipClicked();
	void OnPreviewUnequipClicked();
	void OnConfirmUnequipClicked();
	void OnCancelPreviewClicked();
	void OnBeginSocketPicker();
	void OnSocketChoiceClicked(int32 ChoiceIndex);
	void OnConfirmSocketFlowClicked();
	void OnCancelSocketFlowClicked();
	void OnUseSalveClicked();
	void OnSaveStyleClicked();
	void OnRevertStyleClicked();

	void HandlePhaseTransitions(ACalyxController& PC, UCalyxProfileComponent& Profile);
	bool HandleInput(ACalyxController& PC, float Dt, bool bOtherPanelOpen);
	bool PreviewCamera(FMinimalViewInfo& Camera) const;
	CalyxProfileUI::FPreviewFrame FramePreview(const ACalyxCharacter& C) const;
	void StagePreview(const ACalyxController& PC);
	void EndStage();
	void LightPortrait(ACalyxCharacter& C, const CalyxProfileUI::FPreviewFrame& Frame);
	void EndPortraitLight();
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
				.FillWidth(float(FCString::Strlen(CalyxProfileUI::KinPresets[i].Name) + 2))
				.Padding(FMargin(i == 0 ? 0.0f : 4.0f, 0.0f, 0.0f, 0.0f))
				[
					SAssignNew(Btn, SButton)
					.ButtonStyle(&Style.KinButtonStyle)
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
							.Font(Style.FontLabel)
							.ColorAndOpacity(P.IvorySoft)
						]
					]
				];
			QuickPresetButtons.Add(Btn);
		}

		Root->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
			[
				SAssignNew(PresetRowBorder, SBorder)
				.BorderImage(&Style.CardBrush)
				.Padding(FMargin(10.0f, 8.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("KIN PRESETS")))
							.Font(Style.FontSection)
							.ColorAndOpacity(P.Brass)
						]
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						.Padding(FMargin(10.0f, 0.0f, 0.0f, 0.0f))
						[
							SAssignNew(PresetNameText, STextBlock)
							.Text(FText::FromString(TEXT("Sunreach (1/20)")))
							.Font(Style.FontSmall)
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
								.Font(Style.FontLabel)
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
					.WidthOverride(94.0f)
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
					.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
					[
						SNew(SBox)
						.WidthOverride(18.0f)
						.HeightOverride(16.0f)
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
					.WidthOverride(Swatches ? 92.0f : 124.0f)
					.Clipping(EWidgetClipping::ClipToBounds)
					[
						SAssignNew(Row.ValueText, STextBlock)
						.Font(Style.FontBodyBold)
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
						.Padding(FMargin(2.0f, 0.0f))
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
								.Padding(1.5f)
								[
									SNew(SBox)
									.WidthOverride(16.0f)
									.HeightOverride(14.0f)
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
					.Padding(FMargin(6.0f, 0.0f, 8.0f, 0.0f))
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
						.Font(Style.FontSmall)
						.ColorAndOpacity(P.IvoryMuted)
					];
			}

			Line->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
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
						.Font(Style.FontLabel)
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
						.Font(Style.FontLabel)
						.ColorAndOpacity(P.IvorySoft)
					]
				];

			Root->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 2.0f))
				[
					SAssignNew(Row.RowBorder, SBorder)
					.BorderImage(&Style.CardBrush)
					.Padding(FMargin(10.0f, bCreator ? 3.0f : 5.0f))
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
			.Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
			[
				SAssignNew(HelmetRow.RowBorder, SBorder)
				.BorderImage(&Style.CardBrush)
				.Padding(FMargin(10.0f, 6.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("HELMET")))
						.Font(Style.FontLabel)
						.ColorAndOpacity(P.IvorySoft)
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					.Padding(FMargin(10.0f, 0.0f, 0.0f, 0.0f))
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("Stats preserved  \u00B7  Toggle anywhere [H]")))
						.Font(Style.FontSmall)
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
							.Text(FText::FromString(TEXT("SHOWN")))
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
				QuickPresetButtons[i]->SetButtonStyle(i == PresetIndex ? &Style.KinSelectedButtonStyle : &Style.KinButtonStyle);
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
			HideHelmetText->SetText(FText::FromString(Look.bHideHelmet ? TEXT("HIDDEN") : TEXT("SHOWN")));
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
		TSharedRef<SUniformGridPanel> SlotGrid = SNew(SUniformGridPanel).SlotPadding(FMargin(4.0f));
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
					SNew(SBox)
					.MinDesiredHeight(52.0f)
					.VAlign(VAlign_Center)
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
						.Padding(FMargin(0.0f, 1.0f, 0.0f, 0.0f))
						[
							SAssignNew(Txt, STextBlock)
							.Text(FText::FromString(FString::Printf(TEXT("%d"), SlotNum)))
							.Font(Style.FontTitle)
							.ColorAndOpacity(P.Ivory)
						]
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
				.Padding(FMargin(0.0f, 3.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(SBox)
						.WidthOverride(82.0f)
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
						.Font(Style.FontBodyBold)
						.ColorAndOpacity(P.IvorySoft)
						.AutoWrapText(true)
					]
				];
			ReadyArmorTexts.Add(Val);
		}

		// Build Playing Equipment Paperdoll (2 Weapons + 5 Armor — full names, no truncation)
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
						.FillHeight(1.0f)
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 3.0f, 0.0f, 2.0f))
						[
							SAssignNew(W.NameText, STextBlock)
							.Font(Style.FontSmallBold)
							.ColorAndOpacity(P.Ivory)
							.AutoWrapText(true)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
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
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))[ BuildEquipCard(ECalSlot::Primary, 46.0f) ]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))[ BuildEquipCard(ECalSlot::Secondary, 46.0f) ];

		TSharedRef<SHorizontalBox> ArmorRow = SNew(SHorizontalBox);
		for (int32 i = 0; i < 5; ++i)
		{
			ArmorRow->AddSlot()
				.FillWidth(1.0f)
				.Padding(FMargin(i == 0 ? 0.0f : 4.0f, 0.0f, 0.0f, 0.0f))
				[
					BuildEquipCard(ArmorSlots[i], 54.0f)
				];
		}

		// Build 24-Slot Pack Grid (6 cols x 4 rows — compact cells, full wrapped item names)
		TSharedRef<SUniformGridPanel> BagGrid = SNew(SUniformGridPanel).SlotPadding(FMargin(2.5f));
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
					.MinDesiredHeight(42.0f)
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
						.Padding(FMargin(0.0f, 2.0f))
						[
							SAssignNew(Cell.NameText, STextBlock)
							.Font(Style.FontLabel)
							.ColorAndOpacity(P.Ivory)
							.AutoWrapText(true)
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

		// Build pooled Socket / Unsocket Action buttons inside Inspector (always route through explicit confirmation)
		TSharedRef<SVerticalBox> SocketActionsBox = SNew(SVerticalBox);
		SocketActionBtns.Empty();
		SocketActionTexts.Empty();
		for (int32 i = 0; i < CalyxProfileUI::MaxSocketActions; ++i)
		{
			TSharedPtr<SButton> Btn;
			TSharedPtr<STextBlock> Txt;
			SocketActionsBox->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
				[
					SAssignNew(Btn, SButton)
					.ButtonStyle(&Style.TealButtonStyle)
					.IsFocusable(false)
					.Visibility(EVisibility::Collapsed)
					.OnClicked_Lambda([this, i]()
					{
						if (Owner) Owner->OnSocketChoiceClicked(i);
						return FReply::Handled();
					})
					[
						SAssignNew(Txt, STextBlock)
						.Font(Style.FontSmallBold)
						.ColorAndOpacity(P.Ivory)
						.AutoWrapText(true)
					]
				];
			SocketActionBtns.Add(Btn);
			SocketActionTexts.Add(Txt);
		}

		// Build Camp Armory Slot 1 / Slot 2 Target Cards
		auto BuildArmorySlotCard = [&](bool bSecondary) -> TSharedRef<SWidget>
		{
			FArmorySlotCard& Card = ArmorySlotCards[bSecondary ? 1 : 0];
			return SAssignNew(Card.Button, SButton)
				.ButtonStyle(&Style.CellSavedButtonStyle)
				.IsFocusable(false)
				.OnClicked_Lambda([this, bSecondary]()
				{
					if (Owner) Owner->OnArmorySlotClicked(bSecondary);
					return FReply::Handled();
				})
				[
					SNew(SBox)
					.MinDesiredHeight(46.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth()
							[
								SAssignNew(Card.SlotText, STextBlock)
								.Text(FText::FromString(bSecondary ? TEXT("SLOT 2  [2]") : TEXT("SLOT 1  [1]")))
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvoryMuted)
							]
							+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right)
							[
								SAssignNew(Card.StateText, STextBlock)
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.TealBright)
							]
						]
						+ SVerticalBox::Slot().FillHeight(1.0f).VAlign(VAlign_Center).Padding(FMargin(0.0f, 2.0f))
						[
							SAssignNew(Card.NameText, STextBlock)
							.Font(Style.FontBodyBold)
							.ColorAndOpacity(P.Ivory)
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SAssignNew(Card.SubText, STextBlock)
							.Font(Style.FontMicro)
							.ColorAndOpacity(P.IvoryMuted)
						]
					]
				];
		};

		TSharedRef<SHorizontalBox> ArmorySlotsRow = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))[ BuildArmorySlotCard(false) ]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))[ BuildArmorySlotCard(true) ];

		// Build 5-Weapon Camp Armory Roster List
		TSharedRef<SVerticalBox> ArmoryRosterBox = SNew(SVerticalBox);
		ArmoryWeaponRows.Empty();
		ArmoryWeaponRows.Reserve(CalyxRoster::WeaponCount);
		for (int32 i = 0; i < CalyxRoster::WeaponCount; ++i)
		{
			const ECalyxWeapon W = static_cast<ECalyxWeapon>(i);
			FArmoryWeaponRow Row;
			Row.Weapon = W;
			ArmoryRosterBox->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.0f, i == 0 ? 0.0f : 3.0f, 0.0f, 0.0f))
				[
					SAssignNew(Row.Button, SButton)
					.ButtonStyle(&Style.CellButtonStyle)
					.IsFocusable(false)
					.OnClicked_Lambda([this, W]()
					{
						if (Owner) Owner->OnArmoryWeaponClicked(W);
						return FReply::Handled();
					})
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[
								SAssignNew(Row.NameText, STextBlock)
								.Font(Style.FontSmallBold)
								.ColorAndOpacity(P.Ivory)
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
							[
								SAssignNew(Row.RoleText, STextBlock)
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvoryMuted)
							]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(6.0f, 0.0f, 10.0f, 0.0f))
						[
							SAssignNew(Row.MasteryText, STextBlock)
							.Font(Style.FontMicro)
							.ColorAndOpacity(P.IvorySoft)
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							SAssignNew(Row.StatusBadgeBorder, SBorder)
							.BorderImage(&Style.WellBrush)
							.Padding(FMargin(6.0f, 2.0f))
							[
								SAssignNew(Row.StatusBadgeText, STextBlock)
								.Font(Style.FontMicro)
								.ColorAndOpacity(P.IvoryMuted)
							]
						]
					]
				];
			ArmoryWeaponRows.Add(MoveTemp(Row));
		}

		// Build 2x2 Compact Skill Descriptions Grid for Selected Armory Weapon
		TSharedRef<SUniformGridPanel> ArmorySkillGrid = SNew(SUniformGridPanel).SlotPadding(FMargin(3.0f, 2.0f));
		for (int32 s = 0; s < CalyxWeapons::SkillSlotCount; ++s)
		{
			ArmorySkillGrid->AddSlot(s % 2, s / 2)
			[
				SNew(SBorder)
				.BorderImage(&Style.WellBrush)
				.Padding(FMargin(7.0f, 4.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SAssignNew(ArmorySkillNameTexts[s], STextBlock)
						.Font(Style.FontLabel)
						.ColorAndOpacity(P.Ivory)
						.AutoWrapText(true)
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 1.0f, 0.0f, 0.0f))
					[
						SAssignNew(ArmorySkillDescTexts[s], STextBlock)
						.Font(Style.FontMicro)
						.ColorAndOpacity(P.IvoryMuted)
						.AutoWrapText(true)
					]
				]
			];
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
				.Padding(FMargin(28.0f, 22.0f, 0.0f, 0.0f))
				[
					SAssignNew(StageStatusPill, SBorder)
					.BorderImage(&Style.PillSavedBrush)
					.Padding(FMargin(14.0f, 8.0f))
					.Visibility(EVisibility::Collapsed)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
						[
							SAssignNew(StageStatusGlyph, STextBlock)
							.Text(FText::FromString(TEXT("\u25C6")))
							.Font(Style.FontBodyBold)
							.ColorAndOpacity(P.TealBright)
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SAssignNew(StageStatusTitle, STextBlock)
							.Font(Style.FontTitle)
							.ColorAndOpacity(P.Ivory)
							.ShadowOffset(FVector2D(1.0f, 1.0f))
							.ShadowColorAndOpacity(P.Shadow)
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(12.0f, 0.0f, 0.0f, 0.0f))
						[
							SAssignNew(StageStatusBadgeBorder, SBorder)
							.BorderImage(&Style.BadgeSavedBrush)
							.Padding(FMargin(8.0f, 3.0f))
							[
								SAssignNew(StageStatusBadgeText, STextBlock)
								.Font(Style.FontLabel)
								.ColorAndOpacity(P.TealBright)
							]
						]
					]
				]

				// Layer 1B: Bottom-Left Legible 3D Preview Camera Bar
				+ SOverlay::Slot()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Bottom)
				.Padding(FMargin(28.0f, 0.0f, 0.0f, 22.0f))
				[
					SAssignNew(CameraBarBorder, SBorder)
					.BorderImage(&Style.CameraBarBrush)
					.Padding(FMargin(10.0f, 6.0f))
					.Visibility(EVisibility::Collapsed)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
						[
							SAssignNew(CamFullBtn, SButton)
							.ButtonStyle(&Style.TealButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnSetCameraPreset(CalyxProfileUI::ECamPreset::Full); return FReply::Handled(); })
							[ SNew(STextBlock).Text(FText::FromString(TEXT("FULL"))).Font(Style.FontLabel).ColorAndOpacity(P.Ivory) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
						[
							SAssignNew(CamTorsoBtn, SButton)
							.ButtonStyle(&Style.SubtleButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnSetCameraPreset(CalyxProfileUI::ECamPreset::Torso); return FReply::Handled(); })
							[ SNew(STextBlock).Text(FText::FromString(TEXT("TORSO"))).Font(Style.FontLabel).ColorAndOpacity(P.IvorySoft) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 10.0f, 0.0f))
						[
							SAssignNew(CamFaceBtn, SButton)
							.ButtonStyle(&Style.SubtleButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnSetCameraPreset(CalyxProfileUI::ECamPreset::Face); return FReply::Handled(); })
							[ SNew(STextBlock).Text(FText::FromString(TEXT("FACE"))).Font(Style.FontLabel).ColorAndOpacity(P.IvorySoft) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
						[
							SNew(SButton)
							.ButtonStyle(&Style.StepButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnNudgeOrbit(-30.0f); return FReply::Handled(); })
							[ SNew(STextBlock).Text(FText::FromString(TEXT("\u25C0"))).Font(Style.FontLabel).ColorAndOpacity(P.IvorySoft) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 10.0f, 0.0f))
						[
							SNew(SButton)
							.ButtonStyle(&Style.StepButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnNudgeOrbit(+30.0f); return FReply::Handled(); })
							[ SNew(STextBlock).Text(FText::FromString(TEXT("\u25B6"))).Font(Style.FontLabel).ColorAndOpacity(P.IvorySoft) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
						[
							SNew(SButton)
							.ButtonStyle(&Style.StepButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnNudgeZoom(-0.25f); return FReply::Handled(); })
							[ SNew(STextBlock).Text(FText::FromString(TEXT("\u2212"))).Font(Style.FontSmallBold).ColorAndOpacity(P.IvorySoft) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 10.0f, 0.0f))
						[
							SNew(SButton)
							.ButtonStyle(&Style.StepButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnNudgeZoom(+0.25f); return FReply::Handled(); })
							[ SNew(STextBlock).Text(FText::FromString(TEXT("+"))).Font(Style.FontSmallBold).ColorAndOpacity(P.IvorySoft) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 10.0f, 0.0f))
						[
							SAssignNew(CamHelmetBtn, SButton)
							.ButtonStyle(&Style.SubtleButtonStyle)
							.IsFocusable(false)
							.OnClicked_Lambda([this]() { if (Owner) Owner->OnQuickToggleHelmet(); return FReply::Handled(); })
							[
								SAssignNew(CamHelmetText, STextBlock)
								.Text(FText::FromString(TEXT("HELMET: SHOWN")))
								.Font(Style.FontLabel)
								.ColorAndOpacity(P.IvorySoft)
							]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("Drag / A\u00B7D turn  \u00B7  Wheel / V zoom")))
							.Font(Style.FontMicro)
							.ColorAndOpacity(P.IvoryMuted)
						]
					]
				]

				// Layer 1C: Right-Side Drawer (~34-40% width, centered vertically with zero dead void, scrolls cleanly on 540p/high scale)
				+ SOverlay::Slot()
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 18.0f, 24.0f, 18.0f))
				[
					SAssignNew(DrawerRootBox, SBox)
					.WidthOverride(CalyxProfileUI::DefaultDrawerWidth)
					.MaxDesiredHeight(960.0f)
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
								.HeightOverride(3.0f)
								[
									SAssignNew(TopRuleBorder, SBorder)
									.BorderImage(&Style.BrassRuleBrush)
									.Padding(0.0f)
								]
							]

							// Shared Drawer Header
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(14.0f, 9.0f, 14.0f, 7.0f))
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(FMargin(0.0f, 0.0f, 9.0f, 0.0f))
								[
									SNew(STextBlock)
									.Text(FText::FromString(TEXT("\u25C6")))
									.Font(Style.FontBodyBold)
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
								.Padding(FMargin(10.0f, 0.0f, 0.0f, 0.0f))
								[
									SAssignNew(HeaderBadgeBorder, SBorder)
									.BorderImage(&Style.BadgeLocalBrush)
									.Padding(FMargin(8.0f, 3.0f))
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
										.ColorAndOpacity(P.IvorySoft)
									]
								]
							]

							// Playing Tab Bar (Gear & Pack, Armory, Appearance; Tab cycles)
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SAssignNew(PlayingTabBarBox, SBox)
								.Padding(FMargin(14.0f, 0.0f, 14.0f, 7.0f))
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
											.Text(FText::FromString(TEXT("GEAR & PACK")))
											.Font(Style.FontSection)
											.ColorAndOpacity(P.Ivory)
										]
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
									[
										SAssignNew(TabArmoryBtn, SButton)
										.ButtonStyle(&Style.TabIdleButtonStyle)
										.IsFocusable(false)
										.OnClicked_Lambda([this]() { if (Owner) Owner->OnSwitchTab(CalyxProfileUI::ESheetTab::Armory); return FReply::Handled(); })
										[
											SAssignNew(TabArmoryText, STextBlock)
											.Text(FText::FromString(TEXT("ARMORY")))
											.Font(Style.FontSection)
											.ColorAndOpacity(P.IvorySoft)
										]
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									[
										SAssignNew(TabStyleBtn, SButton)
										.ButtonStyle(&Style.TabIdleButtonStyle)
										.IsFocusable(false)
										.OnClicked_Lambda([this]() { if (Owner) Owner->OnSwitchTab(CalyxProfileUI::ESheetTab::Appearance); return FReply::Handled(); })
										[
											SAssignNew(TabStyleText, STextBlock)
											.Text(FText::FromString(TEXT("APPEARANCE")))
											.Font(Style.FontSection)
											.ColorAndOpacity(P.IvorySoft)
										]
									]
									+ SHorizontalBox::Slot().FillWidth(1.0f)[ SNew(SSpacer) ]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SAssignNew(CampBadgeBorder, SBorder)
										.BorderImage(&Style.BadgeSavedBrush)
										.Padding(FMargin(7.0f, 3.0f))
										[
											SAssignNew(CampBadgeText, STextBlock)
											.Font(Style.FontLabel)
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
							.Padding(FMargin(16.0f, 8.0f, 16.0f, 0.0f))
							[
								SAssignNew(NoticeBorder, SBorder)
								.BorderImage(&Style.NoticeInfoBrush)
								.Padding(FMargin(11.0f, 7.0f))
								.Visibility(EVisibility::Collapsed)
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Top)
									.Padding(FMargin(0.0f, 1.0f, 8.0f, 0.0f))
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
										.Font(Style.FontBody)
										.ColorAndOpacity(P.Ivory)
										.AutoWrapText(true)
									]
								]
							]

							// Scrollable Main Body
							+ SVerticalBox::Slot()
							.FillHeight(1.0f)
							.Padding(FMargin(14.0f, 8.0f, 10.0f, 8.0f))
							[
								SAssignNew(BodyScrollBox, SScrollBox)
								.Style(&Style.ScrollBoxStyle)
								.ScrollBarStyle(&Style.ScrollBarStyle)
								.ScrollBarThickness(FVector2f(5.0f, 5.0f))
								.ScrollBarPadding(FMargin(5.0f, 0.0f, 0.0f, 0.0f))
								.ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)

								// ---------------- CHOOSE (1-20 local slots + Settings + Exit)
								+ SScrollBox::Slot()
								[
									SAssignNew(ChoosePanel, SVerticalBox)
									.Visibility(EVisibility::Collapsed)
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("Select a local save slot (1\u201320) stored privately on this PC to continue or create a Seeker.")))
										.Font(Style.FontBody)
										.ColorAndOpacity(P.IvorySoft)
										.AutoWrapText(true)
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 14.0f))
									[
										SlotGrid
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
									[
										SAssignNew(ChooseOpenBtn, SButton)
										.ButtonStyle(&Style.TealButtonStyle)
										.IsFocusable(false)
										.OnClicked_Lambda([this]() { if (Owner) Owner->OnChooseOpenClicked(); return FReply::Handled(); })
										[
											SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(0.0f, 6.0f))
											[
												SAssignNew(ChooseOpenText, STextBlock)
												.Text(FText::FromString(TEXT("OPEN SLOT 1  [ENTER]")))
												.Font(Style.FontTitle)
												.ColorAndOpacity(P.Ivory)
											]
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.Padding(FMargin(0.0f, 0.0f, 5.0f, 0.0f))
										[
											SAssignNew(ChooseSettingsBtn, SButton)
											.ButtonStyle(&Style.BrassButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnChooseSettingsClicked(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(0.0f, 4.0f))
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("SETTINGS  [F10]")))
													.Font(Style.FontSection)
													.ColorAndOpacity(P.BrassBright)
												]
											]
										]
										+ SHorizontalBox::Slot()
										.AutoWidth()
										.Padding(FMargin(0.0f, 0.0f, 5.0f, 0.0f))
										[
											SAssignNew(ChooseExitCancelBtn, SButton)
											.ButtonStyle(&Style.SubtleButtonStyle)
											.IsFocusable(false)
											.Visibility(EVisibility::Collapsed)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnChooseExitCancelClicked(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(6.0f, 4.0f))
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("CANCEL")))
													.Font(Style.FontSection)
													.ColorAndOpacity(P.IvorySoft)
												]
											]
										]
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.Padding(FMargin(5.0f, 0.0f, 0.0f, 0.0f))
										[
											SAssignNew(ChooseExitBtn, SButton)
											.ButtonStyle(&Style.EmberButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnChooseExitClicked(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(0.0f, 4.0f))
												[
													SAssignNew(ChooseExitText, STextBlock)
													.Text(FText::FromString(TEXT("EXIT GAME")))
													.Font(Style.FontSection)
													.ColorAndOpacity(P.EmberBright)
												]
											]
										]
									]
								]

								// ---------------- LOADING
								+ SScrollBox::Slot()
								[
									SAssignNew(LoadingPanel, SVerticalBox)
									.Visibility(EVisibility::Collapsed)
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 12.0f, 0.0f, 12.0f))
									[
										SNew(SBorder)
										.BorderImage(&Style.CardSavedBrush)
										.Padding(FMargin(16.0f, 16.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SAssignNew(LoadingTitleText, STextBlock)
												.Text(FText::FromString(TEXT("OPENING LOCAL PROFILE...")))
												.Font(Style.FontTitle)
												.ColorAndOpacity(P.TealBright)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("Loading saved Seeker on this PC.")))
												.Font(Style.FontBody)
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
									.Padding(FMargin(0.0f, 6.0f, 0.0f, 12.0f))
									[
										SNew(SBorder)
										.BorderImage(&Style.NoticeErrorBrush)
										.Padding(FMargin(14.0f, 12.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("PROFILE UNAVAILABLE")))
												.Font(Style.FontTitle)
												.ColorAndOpacity(P.EmberBright)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))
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
										.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
										[
											SAssignNew(FailedRetryBtn, SButton)
											.ButtonStyle(&Style.TealButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnFailedRetry(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(0.0f, 5.0f))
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
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(10.0f, 5.0f))
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("CHANGE SLOT [ESC]")))
													.Font(Style.FontSection)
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
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
									[
										SNew(SBorder)
										.BorderImage(&Style.WellBrush)
										.Padding(FMargin(11.0f, 6.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SNew(SHorizontalBox)
												+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("SEEKER NAME")))
													.Font(Style.FontSection)
													.ColorAndOpacity(P.BrassBright)
												]
												+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Center)
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("3\u201320 letters  \u00B7  [N] Edit")))
													.Font(Style.FontMicro)
													.ColorAndOpacity(P.IvoryMuted)
												]
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 5.0f, 0.0f, 4.0f))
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
												.Font(Style.FontSmall)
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
									.Padding(FMargin(2.0f, 5.0f, 2.0f, 5.0f))
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("Starts with Arc-Spear, Hunter Bow, woven trail gear & Healing Salves.")))
										.Font(Style.FontSmall)
										.ColorAndOpacity(P.IvoryMuted)
										.AutoWrapText(true)
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
										[
											SAssignNew(CreateSubmitBtn, SButton)
											.ButtonStyle(&Style.TealButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnCreateSubmit(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(0.0f, 6.0f))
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
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(10.0f, 6.0f))
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("SLOTS [ESC]")))
													.Font(Style.FontSection)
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
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
									[
										SNew(SBorder)
										.BorderImage(&Style.CardSavedBrush)
										.Padding(FMargin(14.0f, 12.0f))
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
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 8.0f, 0.0f, 5.0f))
											[
												SAssignNew(ReadyXpTrackBox, SBox)
												.WidthOverride(600.0f)
												.HeightOverride(6.0f)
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
												.Font(Style.FontSmall)
												.ColorAndOpacity(P.IvorySoft)
											]
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 12.0f))
									[
										SNew(SBorder)
										.BorderImage(&Style.CardBrush)
										.Padding(FMargin(14.0f, 11.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SNew(STextBlock)
												.Text(FText::FromString(TEXT("OUTFIT & WEAPONS")))
												.Font(Style.FontSection)
												.ColorAndOpacity(P.Brass)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 6.0f, 0.0f, 8.0f))
											[
												SAssignNew(ReadyWeaponsText, STextBlock)
												.Font(Style.FontBodyBold)
												.ColorAndOpacity(P.TealBright)
											]
											+ SVerticalBox::Slot().AutoHeight()
											[
												ReadyArmorBox
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 8.0f, 0.0f, 0.0f))
											[
												SAssignNew(ReadyStatsText, STextBlock)
												.Font(Style.FontSmall)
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
										.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
										[
											SAssignNew(ReadyEnterBtn, SButton)
											.ButtonStyle(&Style.TealButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnReadyEnter(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(0.0f, 7.0f))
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
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(10.0f, 7.0f))
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("CHANGE SLOT [ESC]")))
													.Font(Style.FontSection)
													.ColorAndOpacity(P.IvorySoft)
												]
											]
										]
									]
								]

								// ---------------- PLAYING: GEAR & PACK
								+ SScrollBox::Slot()
								[
									SAssignNew(PlayingGearPanel, SVerticalBox)
									.Visibility(EVisibility::Collapsed)

									// Identity + XP + Currencies + Weapon Mastery Card
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
									[
										SNew(SBorder)
										.BorderImage(&Style.CardBrush)
										.Padding(FMargin(10.0f, 6.0f))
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
												+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(10.0f, 0.0f, 0.0f, 0.0f))
												[
													SAssignNew(GearLevelText, STextBlock)
													.Font(Style.FontBodyBold)
													.ColorAndOpacity(P.BrassBright)
												]
												+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Center)
												[
													SAssignNew(GearCurrencyText, STextBlock)
													.Font(Style.FontSection)
													.ColorAndOpacity(P.Brass)
												]
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 4.0f))
											[
												SAssignNew(GearXpTrackBox, SBox)
												.WidthOverride(600.0f)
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
												.Font(Style.FontSmall)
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
										+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("EQUIPPED")))
											.Font(Style.FontSection)
											.ColorAndOpacity(P.Brass)
										]
										+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Center)
										[
											SAssignNew(GearEquipStateHint, STextBlock)
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.TealBright)
										]
									]
									+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))[ WeaponsRow ]
									+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))[ ArmorRow ]

									// 24-Slot Pack
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 3.0f))
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("PACK")))
											.Font(Style.FontSection)
											.ColorAndOpacity(P.Brass)
										]
										+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Center)
										[
											SAssignNew(GearBagCountText, STextBlock)
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.IvorySoft)
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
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
										.Padding(FMargin(10.0f, 8.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SNew(SHorizontalBox)
												+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
												[
													SAssignNew(InspNameText, STextBlock)
													.Text(FText::FromString(TEXT("Select an item to inspect")))
													.Font(Style.FontTitle)
													.ColorAndOpacity(P.Ivory)
													.AutoWrapText(true)
												]
												+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
												[
													SAssignNew(InspStateBadgeBorder, SBorder)
													.BorderImage(&Style.BadgeSavedBrush)
													.Padding(FMargin(8.0f, 3.0f))
													.Visibility(EVisibility::Collapsed)
													[
														SAssignNew(InspStateBadgeText, STextBlock)
														.Font(Style.FontLabel)
														.ColorAndOpacity(P.TealBright)
													]
												]
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
											[
												SAssignNew(InspMetaText, STextBlock)
												.Font(Style.FontSmall)
												.ColorAndOpacity(P.IvoryMuted)
												.AutoWrapText(true)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
											[
												SAssignNew(InspSocketsText, STextBlock)
												.Font(Style.FontSmall)
												.ColorAndOpacity(P.TealBright)
												.AutoWrapText(true)
												.Visibility(EVisibility::Collapsed)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
											[
												SAssignNew(InspSkillsText, STextBlock)
												.Font(Style.FontSmall)
												.ColorAndOpacity(P.IvorySoft)
												.AutoWrapText(true)
												.Visibility(EVisibility::Collapsed)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))
											[
												SAssignNew(InspCompareText, STextBlock)
												.Font(Style.FontBodyBold)
												.ColorAndOpacity(P.BrassBright)
												.AutoWrapText(true)
												.Visibility(EVisibility::Collapsed)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
											[
												SAssignNew(InspReqErrorText, STextBlock)
												.Font(Style.FontBody)
												.ColorAndOpacity(P.EmberBright)
												.AutoWrapText(true)
												.Visibility(EVisibility::Collapsed)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 8.0f, 0.0f, 0.0f))
											[
												SNew(SHorizontalBox)
												+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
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
														else if (PrimaryBtnAction == 4) Owner->OnOpenArmoryForSlot(bInspOpenArmorySecondary, InspOpenArmoryWeapon);
														return FReply::Handled();
													})
													[
														SAssignNew(InspPrimaryText, STextBlock)
														.Font(Style.FontSection)
														.ColorAndOpacity(P.Ivory)
													]
												]
												+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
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
														else if (SecondaryBtnAction == 3) Owner->OnOpenArmoryForSlot(bInspOpenArmorySecondary, InspOpenArmoryWeapon);
														return FReply::Handled();
													})
													[
														SAssignNew(InspSecondaryText, STextBlock)
														.Font(Style.FontSection)
														.ColorAndOpacity(P.BrassBright)
													]
												]
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))
											[
												SAssignNew(SocketSectionHeaderText, STextBlock)
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.Brass)
												.Visibility(EVisibility::Collapsed)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
											[
												SocketActionsBox
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 8.0f, 0.0f, 0.0f))
											[
												SAssignNew(SocketConfirmBorder, SBorder)
												.BorderImage(&Style.CardDraftBrush)
												.Padding(FMargin(10.0f, 8.0f))
												.Visibility(EVisibility::Collapsed)
												[
													SNew(SVerticalBox)
													+ SVerticalBox::Slot().AutoHeight()
													[
														SAssignNew(SocketConfirmTitleText, STextBlock)
														.Font(Style.FontSection)
														.ColorAndOpacity(P.BrassBright)
													]
													+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
													[
														SAssignNew(SocketConfirmDetailText, STextBlock)
														.Font(Style.FontBodyBold)
														.ColorAndOpacity(P.Ivory)
														.AutoWrapText(true)
													]
													+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 3.0f, 0.0f, 7.0f))
													[
														SAssignNew(SocketConfirmDeltaText, STextBlock)
														.Font(Style.FontSmall)
														.ColorAndOpacity(P.BrassBright)
														.AutoWrapText(true)
													]
													+ SVerticalBox::Slot().AutoHeight()
													[
														SNew(SHorizontalBox)
														+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
														[
															SAssignNew(SocketConfirmBtn, SButton)
															.ButtonStyle(&Style.TealButtonStyle)
															.IsFocusable(false)
															.OnClicked_Lambda([this]() { if (Owner) Owner->OnConfirmSocketFlowClicked(); return FReply::Handled(); })
															[
																SAssignNew(SocketConfirmBtnText, STextBlock)
																.Text(FText::FromString(TEXT("CONFIRM  [ENTER]")))
																.Font(Style.FontSection)
																.ColorAndOpacity(P.Ivory)
															]
														]
														+ SHorizontalBox::Slot().AutoWidth()
														[
															SAssignNew(SocketCancelBtn, SButton)
															.ButtonStyle(&Style.SubtleButtonStyle)
															.IsFocusable(false)
															.OnClicked_Lambda([this]() { if (Owner) Owner->OnCancelSocketFlowClicked(); return FReply::Handled(); })
															[
																SNew(STextBlock)
																.Text(FText::FromString(TEXT("CANCEL  [ESC]")))
																.Font(Style.FontSection)
																.ColorAndOpacity(P.IvorySoft)
															]
														]
													]
												]
											]
										]
									]

									// Derived Combat Stats Card (clean 2-line hierarchy)
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SNew(SBorder)
										.BorderImage(&Style.WellBrush)
										.Padding(FMargin(10.0f, 6.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SAssignNew(GearStatsTitle, STextBlock)
												.Text(FText::FromString(TEXT("STATS")))
												.Font(Style.FontLabel)
												.ColorAndOpacity(P.Brass)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
											[
												SAssignNew(GearStatsPrimaryText, STextBlock)
												.Font(Style.FontSmallBold)
												.ColorAndOpacity(P.Ivory)
												.AutoWrapText(true)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
											[
												SAssignNew(GearStatsSecondaryText, STextBlock)
												.Font(Style.FontSmall)
												.ColorAndOpacity(P.IvoryMuted)
												.AutoWrapText(true)
												.Visibility(EVisibility::Collapsed)
											]
										]
									]
								]

								// ---------------- PLAYING: CAMP ARMORY (5 WEAPONS, SLOT 1 / SLOT 2)
								+ SScrollBox::Slot()
								[
									SAssignNew(PlayingArmoryPanel, SVerticalBox)
									.Visibility(EVisibility::Collapsed)

									// Camp / Travel Restriction Notice
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
									[
										SAssignNew(ArmoryCampNoticeBorder, SBorder)
										.BorderImage(&Style.NoticeInfoBrush)
										.Padding(FMargin(10.0f, 6.0f))
										[
											SAssignNew(ArmoryCampNoticeText, STextBlock)
											.Font(Style.FontSmall)
											.ColorAndOpacity(P.IvorySoft)
											.AutoWrapText(true)
										]
									]

									// Slot 1 / Slot 2 Loadout Target Selector
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 3.0f))
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
										[
											SAssignNew(ArmoryTargetHeaderText, STextBlock)
											.Text(FText::FromString(TEXT("LOADOUT SLOTS")))
											.Font(Style.FontSection)
											.ColorAndOpacity(P.Brass)
										]
										+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Center)
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("Q swaps Held \u2194 Stowed in world")))
											.Font(Style.FontMicro)
											.ColorAndOpacity(P.IvoryMuted)
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
									[
										ArmorySlotsRow
									]

									// 5-Weapon Roster
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 3.0f))
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
										[
											SNew(STextBlock)
											.Text(FText::FromString(TEXT("ARMORY ROSTER")))
											.Font(Style.FontSection)
											.ColorAndOpacity(P.Brass)
										]
										+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Center)
										[
											SAssignNew(ArmoryBagCountText, STextBlock)
											.Font(Style.FontLabel)
											.ColorAndOpacity(P.IvorySoft)
										]
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
									[
										ArmoryRosterBox
									]

									// Selected Weapon Details, Action Descriptions & Consequences
									+ SVerticalBox::Slot()
									.AutoHeight()
									[
										SAssignNew(ArmoryDetailBorder, SBorder)
										.BorderImage(&Style.CardBrush)
										.Padding(FMargin(10.0f, 8.0f))
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()
											[
												SNew(SHorizontalBox)
												+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
												[
													SAssignNew(ArmoryDetailNameText, STextBlock)
													.Font(Style.FontTitle)
													.ColorAndOpacity(P.Ivory)
												]
												+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
												[
													SAssignNew(ArmoryDetailBadgeBorder, SBorder)
													.BorderImage(&Style.BadgeSavedBrush)
													.Padding(FMargin(7.0f, 2.0f))
													[
														SAssignNew(ArmoryDetailBadgeText, STextBlock)
														.Font(Style.FontLabel)
														.ColorAndOpacity(P.TealBright)
													]
												]
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
											[
												SAssignNew(ArmoryDetailMetaText, STextBlock)
												.Font(Style.FontSmall)
												.ColorAndOpacity(P.IvoryMuted)
												.AutoWrapText(true)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
											[
												SAssignNew(ArmoryDetailMasteryText, STextBlock)
												.Font(Style.FontSmall)
												.ColorAndOpacity(P.TealBright)
												.AutoWrapText(true)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 4.0f))
											[
												SAssignNew(ArmoryDetailControlsText, STextBlock)
												.Font(Style.FontSmallBold)
												.ColorAndOpacity(P.IvorySoft)
												.AutoWrapText(true)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
											[
												ArmorySkillGrid
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
											[
												SNew(SBox).HeightOverride(1.0f)
												[ SNew(SBorder).BorderImage(&Style.HairlineRuleBrush).Padding(0.0f) ]
											]
											+ SVerticalBox::Slot().AutoHeight()
											[
												SNew(SHorizontalBox)
												+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
												[
													SAssignNew(ArmoryActionBadgeBorder, SBorder)
													.BorderImage(&Style.BadgeDraftBrush)
													.Padding(FMargin(7.0f, 2.0f))
													[
														SAssignNew(ArmoryActionBadgeText, STextBlock)
														.Font(Style.FontLabel)
														.ColorAndOpacity(P.BrassBright)
													]
												]
												+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
												[
													SAssignNew(ArmoryConsequenceText, STextBlock)
													.Font(Style.FontSmall)
													.ColorAndOpacity(P.IvorySoft)
													.AutoWrapText(true)
												]
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
											[
												SAssignNew(ArmoryStatDeltaText, STextBlock)
												.Font(Style.FontSmallBold)
												.ColorAndOpacity(P.BrassBright)
												.AutoWrapText(true)
												.Visibility(EVisibility::Collapsed)
											]
											+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 7.0f, 0.0f, 0.0f))
											[
												SNew(SHorizontalBox)
												+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
												[
													SAssignNew(ArmoryCommitBtn, SButton)
													.ButtonStyle(&Style.TealButtonStyle)
													.IsFocusable(false)
													.OnClicked_Lambda([this]() { if (Owner) Owner->OnArmoryCommitClicked(); return FReply::Handled(); })
													[
														SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(0.0f, 4.0f))
														[
															SAssignNew(ArmoryCommitText, STextBlock)
															.Font(Style.FontSection)
															.ColorAndOpacity(P.Ivory)
														]
													]
												]
												+ SHorizontalBox::Slot().AutoWidth()
												[
													SAssignNew(ArmoryRevertBtn, SButton)
													.ButtonStyle(&Style.BrassButtonStyle)
													.IsFocusable(false)
													.Visibility(EVisibility::Collapsed)
													.OnClicked_Lambda([this]() { if (Owner) Owner->OnArmoryRevertClicked(); return FReply::Handled(); })
													[
														SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(8.0f, 4.0f))
														[
															SNew(STextBlock)
															.Text(FText::FromString(TEXT("REVERT [R]")))
															.Font(Style.FontSection)
															.ColorAndOpacity(P.BrassBright)
														]
													]
												]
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
									.Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
									[
										SAssignNew(StyleCampNoticeBorder, SBorder)
										.BorderImage(&Style.NoticeInfoBrush)
										.Padding(FMargin(11.0f, 8.0f))
										[
											SAssignNew(StyleCampNoticeText, STextBlock)
											.Font(Style.FontBody)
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
									.Padding(FMargin(0.0f, 10.0f, 0.0f, 0.0f))
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.FillWidth(1.0f)
										.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
										[
											SAssignNew(StyleSaveBtn, SButton)
											.ButtonStyle(&Style.TealButtonStyle)
											.IsFocusable(false)
											.OnClicked_Lambda([this]() { if (Owner) Owner->OnSaveStyleClicked(); return FReply::Handled(); })
											[
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(0.0f, 6.0f))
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
												SNew(SBox).HAlign(HAlign_Center).Padding(FMargin(10.0f, 6.0f))
												[
													SNew(STextBlock)
													.Text(FText::FromString(TEXT("REVERT [R]")))
													.Font(Style.FontSection)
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

							// Shared Footer (clean keyboard hints + deliberate 2-step Sign Out in Playing)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(14.0f, 7.0f, 14.0f, 8.0f))
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.FillWidth(1.0f)
								.VAlign(VAlign_Center)
								[
									SAssignNew(FooterHintText, STextBlock)
									.Font(Style.FontMicro)
									.ColorAndOpacity(P.IvoryMuted)
									.AutoWrapText(true)
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
								[
									SAssignNew(SignOutCancelBtn, SButton)
									.ButtonStyle(&Style.SubtleButtonStyle)
									.IsFocusable(false)
									.Visibility(EVisibility::Collapsed)
									.OnClicked_Lambda([this]() { if (Owner) Owner->OnSignOutCancelClicked(); return FReply::Handled(); })
									[
										SNew(STextBlock)
										.Text(FText::FromString(TEXT("KEEP PLAYING")))
										.Font(Style.FontLabel)
										.ColorAndOpacity(P.IvorySoft)
									]
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f))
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
										.ColorAndOpacity(P.IvorySoft)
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

		// Tab inside open Playing sheet cycles Gear & Pack, Armory, and Appearance.
		if (Key == EKeys::Tab && !InKeyEvent.IsRepeat() && Owner->bSheetOpen)
		{
			Owner->OnCycleTab(InKeyEvent.IsShiftDown() ? -1 : +1);
			Owner->MarkInputConsumedThisFrame();
			return FReply::Handled();
		}

		if (Key == EKeys::Escape && !InKeyEvent.IsRepeat() && Owner->bSheetOpen)
		{
			if (Owner->SocketMode != CalyxProfileUI::ESocketActionMode::None) Owner->OnCancelSocketFlowClicked();
			else if (Owner->bSignOutConfirm) Owner->OnSignOutCancelClicked();
			else Owner->OnCloseSheetClicked();
			Owner->MarkInputConsumedThisFrame();
			return FReply::Handled();
		}

		return SCompoundWidget::OnPreviewKeyDown(MyGeometry, InKeyEvent);
	}

	void UpdateLayoutMetrics(float NewScale, float NewDrawerWidth, float NewDrawerMaxHeight)
	{
		CurrentScale = NewScale;
		const float ClampedW = FMath::Clamp(NewDrawerWidth, 480.0f, 700.0f);
		const float ClampedH = FMath::Max(320.0f, NewDrawerMaxHeight);
		if (!FMath::IsNearlyEqual(DrawerWidthCached, ClampedW, 1.0f))
		{
			DrawerWidthCached = ClampedW;
			if (DrawerRootBox.IsValid()) DrawerRootBox->SetWidthOverride(ClampedW);
			const float TrackW = FMath::Max(220.0f, ClampedW - 60.0f);
			if (ReadyXpTrackBox.IsValid()) ReadyXpTrackBox->SetWidthOverride(TrackW);
			if (GearXpTrackBox.IsValid()) GearXpTrackBox->SetWidthOverride(TrackW);
			if (ReadyXpFillBox.IsValid()) ReadyXpFillBox->SetWidthOverride(TrackW * ReadyXpFrac);
			if (GearXpFillBox.IsValid()) GearXpFillBox->SetWidthOverride(TrackW * GearXpFrac);
		}
		if (!FMath::IsNearlyEqual(DrawerMaxHeightCached, ClampedH, 1.0f))
		{
			DrawerMaxHeightCached = ClampedH;
			if (DrawerRootBox.IsValid()) DrawerRootBox->SetMaxDesiredHeight(ClampedH);
		}
	}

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

	void ScrollToTop()
	{
		if (BodyScrollBox.IsValid())
		{
			BodyScrollBox->ScrollToStart();
		}
	}

	void ScrollInspectorIntoView(bool bPreferConfirmCard)
	{
		if (!BodyScrollBox.IsValid()) return;
		if (bPreferConfirmCard && SocketConfirmBorder.IsValid())
		{
			BodyScrollBox->ScrollDescendantIntoView(SocketConfirmBorder, true, EDescendantScrollDestination::IntoView);
		}
		else if (InspectorBorder.IsValid())
		{
			BodyScrollBox->ScrollDescendantIntoView(InspectorBorder, true, EDescendantScrollDestination::IntoView);
		}
	}

	void UpdateAll(
		const FCalyxProfilePanel::FImpl& State,
		const UCalyxProfileComponent& Profile,
		ECalyxWeapon ActiveWeapon)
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

		// Dirty-check snapshot so idle frames while orbiting allocate nothing.
		const FCalProgress& Saved = Profile.Progress();
		CalyxProfileUI::FUiSyncKey Key;
		Key.bValid = true;
		Key.Step = Step;
		Key.LocalSlot = Profile.LocalSlot();
		Key.Revision = Saved.Revision;
		Key.ItemCount = Saved.Items.Num();
		int32 SocketedCount = 0;
		for (const FCalItemRow& Item : Saved.Items) SocketedCount += Item.Coils.Num();
		Key.TotalSocketedCoils = SocketedCount;
		Key.XP = Saved.XP;
		Key.SpearXP = Saved.SpearXP;
		Key.BowXP = Saved.BowXP;
		Key.MaulXP = Saved.MaulXP;
		Key.PulseXP = Saved.PulseXP;
		Key.MenderXP = Saved.MenderXP;
		Key.Shards = Saved.Shards;
		Key.Salvage = Saved.Salvage;
		Key.SavedLook = Saved.Look;
		Key.WornOutfit = Profile.Worn();
		Key.SavedName = Saved.Name;
		Key.ServerNotice = Profile.Notice();
		Key.LocalNotice = State.LocalNotice;
		Key.bLocalNoticeError = State.bLocalNoticeError;
		Key.bBusy = Profile.Busy();
		Key.bPendingWeaponChange = Profile.HasPendingWeaponChange();
		Key.bAtCamp = Profile.AtCamp();
		Key.ActiveWeapon = ActiveWeapon;
		Key.bArmoryTargetSecondary = State.bArmoryTargetSecondary;
		Key.ArmoryFocusedWeapon = State.ArmoryFocusedWeapon;
		Key.SalveKey = CalyxPrefs::Get(Profile.GetWorld()).Key(ECalBind::Salve);
		Key.bSheetOpen = State.bSheetOpen;
		Key.ActiveTab = State.ActiveTab;
		Key.bPreviewActive = State.bPreviewActive;
		Key.DraftKind = State.DraftKind;
		Key.SelectedItemId = State.SelectedItemId;
		Key.SelectedEquipSlot = State.SelectedEquipSlot;
		Key.DraftItemId = State.DraftItemId;
		Key.DraftSlot = State.DraftSlot;
		Key.SocketMode = State.SocketMode;
		Key.SocketChoiceIndex = State.SocketChoiceIndex;
		Key.PendingSocketHostId = State.PendingSocketHostId;
		Key.PendingSocketCoilId = State.PendingSocketCoilId;
		Key.PendingUnsocketIndex = State.PendingUnsocketIndex;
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
		Key.bExitConfirm = State.bExitConfirm;
		Key.CamPreset = State.CamPreset;
		Key.DrawerWidthPx = FMath::RoundToInt(DrawerWidthCached);

		const CalyxProfileUI::ESocketActionMode PrevSocketMode = LastSyncKey.bValid
			? LastSyncKey.SocketMode
			: CalyxProfileUI::ESocketActionMode::None;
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
				const FString ShownName = State.CreateDraftName.IsEmpty() ? TEXT("New Seeker") : State.CreateDraftName;
				StageStatusTitle->SetText(FText::FromString(ShownName));
				StageStatusBadgeBorder->SetBorderImage(&Style.BadgeDraftBrush);
				StageStatusBadgeText->SetText(FText::FromString(TEXT("NEW SEEKER")));
				StageStatusBadgeText->SetColorAndOpacity(P.BrassBright);
			}
			else if (Step == ECalProfileStep::Ready)
			{
				StageStatusPill->SetBorderImage(&Style.PillSavedBrush);
				StageStatusGlyph->SetColorAndOpacity(P.TealBright);
				StageStatusTitle->SetText(FText::FromString(Saved.Name));
				StageStatusBadgeBorder->SetBorderImage(&Style.BadgeSavedBrush);
				StageStatusBadgeText->SetText(FText::FromString(FString::Printf(TEXT("LV %d"), CalyxGear::Level(Saved.XP))));
				StageStatusBadgeText->SetColorAndOpacity(P.TealBright);
			}
			else if (bDraftActive)
			{
				StageStatusPill->SetBorderImage(&Style.PillDraftBrush);
				StageStatusGlyph->SetColorAndOpacity(P.BrassBright);
				StageStatusTitle->SetText(FText::FromString(Saved.Name));
				StageStatusBadgeBorder->SetBorderImage(&Style.BadgeDraftBrush);
				StageStatusBadgeText->SetText(FText::FromString(TEXT("PREVIEW  \u00B7  [R] REVERT")));
				StageStatusBadgeText->SetColorAndOpacity(P.BrassBright);
			}
			else
			{
				StageStatusPill->SetBorderImage(&Style.PillSavedBrush);
				StageStatusGlyph->SetColorAndOpacity(P.TealBright);
				StageStatusTitle->SetText(FText::FromString(Saved.Name));
				StageStatusBadgeBorder->SetBorderImage(&Style.BadgeSavedBrush);
				StageStatusBadgeText->SetText(FText::FromString(bBusy ? TEXT("SAVING...") : TEXT("EQUIPPED")));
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
		case ECalProfileStep::Playing:
			if (State.ActiveTab == CalyxProfileUI::ESheetTab::Armory)
			{
				HeaderTitleText->SetText(FText::FromString(Profile.AtCamp() ? TEXT("SUNREACH ARMORY") : TEXT("WEAPON ARMORY")));
			}
			else if (State.ActiveTab == CalyxProfileUI::ESheetTab::Appearance)
			{
				HeaderTitleText->SetText(FText::FromString(Profile.AtCamp() ? TEXT("CAMP STYLING") : TEXT("APPEARANCE")));
			}
			else
			{
				HeaderTitleText->SetText(FText::FromString(TEXT("CHARACTER")));
			}
			break;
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
			BannerMsg = Profile.HasPendingWeaponChange() ? TEXT("Updating camp armory loadout...") : TEXT("Saving changes...");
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
		PlayingArmoryPanel->SetVisibility(Step == ECalProfileStep::Playing && State.ActiveTab == CalyxProfileUI::ESheetTab::Armory ? EVisibility::Visible : EVisibility::Collapsed);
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
				? TEXT("Could not open or save this local profile. Retry or pick another slot.")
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
			SyncReady(Saved, ActiveWeapon, bBusy);
		}
		else if (Step == ECalProfileStep::Playing)
		{
			SyncPlayingHeader(State, Profile);
			if (State.ActiveTab == CalyxProfileUI::ESheetTab::Gear)
			{
				SyncPlayingGear(State, Profile, Saved, ActiveWeapon, bBusy);
				if (State.SocketMode != PrevSocketMode && State.SocketMode != CalyxProfileUI::ESocketActionMode::None)
				{
					ScrollInspectorIntoView(State.SocketMode != CalyxProfileUI::ESocketActionMode::PickChoice);
				}
			}
			else if (State.ActiveTab == CalyxProfileUI::ESheetTab::Armory)
			{
				SyncPlayingArmory(State, Profile, Saved, ActiveWeapon, bBusy);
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

	struct FArmorySlotCard
	{
		TSharedPtr<SButton> Button;
		TSharedPtr<STextBlock> SlotText;
		TSharedPtr<STextBlock> StateText;
		TSharedPtr<STextBlock> NameText;
		TSharedPtr<STextBlock> SubText;
	};

	struct FArmoryWeaponRow
	{
		ECalyxWeapon Weapon = ECalyxWeapon::Spear;
		TSharedPtr<SButton> Button;
		TSharedPtr<STextBlock> NameText;
		TSharedPtr<STextBlock> RoleText;
		TSharedPtr<STextBlock> MasteryText;
		TSharedPtr<SBorder> StatusBadgeBorder;
		TSharedPtr<STextBlock> StatusBadgeText;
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
		ChooseSettingsBtn->SetEnabled(!bBusy);
		ChooseExitCancelBtn->SetVisibility(State.bExitConfirm ? EVisibility::Visible : EVisibility::Collapsed);
		ChooseExitText->SetText(FText::FromString(State.bExitConfirm ? TEXT("CONFIRM EXIT") : TEXT("EXIT GAME")));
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
			CreateNameHintText->SetText(FText::FromString(FString::Printf(TEXT("\u2713 %s"), *Clean)));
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

	void SyncReady(const FCalProgress& Saved, ECalyxWeapon ActiveWeapon, bool bBusy)
	{
		const int32 Lv = CalyxGear::Level(Saved.XP);
		const int32 CurXp = CalyxGear::LevelXP(Lv);
		const int32 NextXp = (Lv < CalyxGear::MaxLevel) ? CalyxGear::LevelXP(Lv + 1) : CurXp;
		ReadyXpFrac = (Lv >= CalyxGear::MaxLevel || NextXp <= CurXp)
			? 1.0f
			: FMath::Clamp(float(Saved.XP - CurXp) / float(NextXp - CurXp), 0.0f, 1.0f);
		const float TrackW = FMath::Max(220.0f, DrawerWidthCached - 60.0f);
		if (ReadyXpTrackBox.IsValid()) ReadyXpTrackBox->SetWidthOverride(TrackW);
		if (ReadyXpFillBox.IsValid()) ReadyXpFillBox->SetWidthOverride(TrackW * ReadyXpFrac);

		ReadyNameText->SetText(FText::FromString(Saved.Name));
		ReadyLevelText->SetText(FText::FromString(FString::Printf(TEXT("LV %d"), Lv)));
		ReadyXpDetailText->SetText(FText::FromString(Lv >= CalyxGear::MaxLevel
			? FString::Printf(TEXT("Max Level   \u00B7   %d Shards   \u00B7   %d Salvage   \u00B7   Pack %d/%d"), Saved.Shards, Saved.Salvage, CalyxGear::BagCount(Saved), CalyxGear::BagSize)
			: FString::Printf(TEXT("%d / %d XP   \u00B7   %d Shards   \u00B7   %d Salvage   \u00B7   Pack %d/%d"), Saved.XP, NextXp, Saved.Shards, Saved.Salvage, CalyxGear::BagCount(Saved), CalyxGear::BagSize)));

		const ECalyxWeapon PrimaryW = CalyxGear::WeaponAt(Saved, false);
		const ECalyxWeapon SecondaryW = CalyxGear::WeaponAt(Saved, true);
		ReadyWeaponsText->SetText(FText::FromString(FString::Printf(
			TEXT("Slot 1: %s M.%d   \u00B7   Slot 2: %s M.%d%s"),
			CalyxRoster::Label(PrimaryW), CalyxGear::Mastery(CalyxGear::WeaponXP(Saved, PrimaryW)),
			CalyxRoster::Label(SecondaryW), CalyxGear::Mastery(CalyxGear::WeaponXP(Saved, SecondaryW)),
			Saved.Look.bHideHelmet ? TEXT("   \u00B7   Helmet Hidden") : TEXT(""))));

		static const ECalSlot ArmorSlots[5] = { ECalSlot::Head, ECalSlot::Chest, ECalSlot::Gloves, ECalSlot::Legs, ECalSlot::Back };
		for (int32 i = 0; i < 5; ++i)
		{
			const FCalItemRow* Row = CalyxGear::Worn(Saved, ArmorSlots[i]);
			if (Row)
			{
				const FCalItemInfo& Info = CalyxGear::Info(Row->Kind);
				FString Line = FString::Printf(TEXT("%s  (%s, +%d Armor)"), CalyxProfileUI::SafeText(Info.Name), CalyxProfileUI::WeightName(Info.Weight), Info.Armor);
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

		const FCalGearStats Stats = CalyxGear::Stats(Saved, ActiveWeapon);
		ReadyStatsText->SetText(FText::FromString(CalyxProfileUI::BuildPrimaryStatsLine(Stats)));

		ReadyEnterBtn->SetEnabled(!bBusy);
		ReadyChangeSlotBtn->SetEnabled(!bBusy);
	}

	void SyncPlayingHeader(const FCalyxProfilePanel::FImpl& State, const UCalyxProfileComponent& Profile)
	{
		const CalyxProfileUI::FPalette& P = Style.Colors;
		const bool bAtCamp = Profile.AtCamp();
		const bool bGearTab = State.ActiveTab == CalyxProfileUI::ESheetTab::Gear;
		const bool bArmoryTab = State.ActiveTab == CalyxProfileUI::ESheetTab::Armory;
		const bool bStyleTab = State.ActiveTab == CalyxProfileUI::ESheetTab::Appearance;

		TabGearBtn->SetButtonStyle(bGearTab ? &Style.TabActiveButtonStyle : &Style.TabIdleButtonStyle);
		TabArmoryBtn->SetButtonStyle(bArmoryTab ? &Style.TabActiveButtonStyle : &Style.TabIdleButtonStyle);
		TabStyleBtn->SetButtonStyle(bStyleTab ? &Style.TabActiveButtonStyle : &Style.TabIdleButtonStyle);

		TabArmoryText->SetText(FText::FromString(bAtCamp ? TEXT("ARMORY \u25C6") : TEXT("ARMORY")));
		TabArmoryText->SetColorAndOpacity(bArmoryTab ? P.Ivory : (bAtCamp ? P.BrassBright : P.IvorySoft));

		TabStyleText->SetText(FText::FromString(bAtCamp ? TEXT("APPEARANCE \u25C6") : TEXT("APPEARANCE")));
		TabStyleText->SetColorAndOpacity(bStyleTab ? P.Ivory : (bAtCamp ? P.BrassBright : P.IvorySoft));

		CampBadgeBorder->SetBorderImage(bAtCamp ? &Style.BadgeSavedBrush : &Style.WellBrush);
		CampBadgeText->SetText(FText::FromString(bAtCamp ? TEXT("SUNREACH CAMP") : TEXT("IN FIELD")));
		CampBadgeText->SetColorAndOpacity(bAtCamp ? P.TealBright : P.IvoryMuted);
	}

	void SyncPlayingGear(
		const FCalyxProfilePanel::FImpl& State,
		const UCalyxProfileComponent& Profile,
		const FCalProgress& Saved,
		ECalyxWeapon ActiveWeapon,
		bool bBusy)
	{
		const CalyxProfileUI::FPalette& P = Style.Colors;
		const int32 Lv = CalyxGear::Level(Saved.XP);
		const int32 CurXp = CalyxGear::LevelXP(Lv);
		const int32 NextXp = (Lv < CalyxGear::MaxLevel) ? CalyxGear::LevelXP(Lv + 1) : CurXp;
		GearXpFrac = (Lv >= CalyxGear::MaxLevel || NextXp <= CurXp)
			? 1.0f
			: FMath::Clamp(float(Saved.XP - CurXp) / float(NextXp - CurXp), 0.0f, 1.0f);
		const float TrackW = FMath::Max(220.0f, DrawerWidthCached - 60.0f);
		if (GearXpTrackBox.IsValid()) GearXpTrackBox->SetWidthOverride(TrackW);
		if (GearXpFillBox.IsValid()) GearXpFillBox->SetWidthOverride(TrackW * GearXpFrac);

		GearNameText->SetText(FText::FromString(Saved.Name));
		GearLevelText->SetText(FText::FromString(Lv >= CalyxGear::MaxLevel
			? FString::Printf(TEXT("LV %d MAX"), Lv)
			: FString::Printf(TEXT("LV %d  (%d / %d XP)"), Lv, Saved.XP, NextXp)));
		GearCurrencyText->SetText(FText::FromString(FString::Printf(TEXT("%d Shards  \u00B7  %d Salvage"), Saved.Shards, Saved.Salvage)));

		const ECalyxWeapon PrimaryW = CalyxGear::WeaponAt(Saved, false);
		const ECalyxWeapon SecondaryW = CalyxGear::WeaponAt(Saved, true);
		const bool bSecondaryHeld = (ActiveWeapon == SecondaryW && PrimaryW != SecondaryW);

		auto SkillPips = [&Profile, &Saved](ECalyxWeapon W)
		{
			const int32 WXP = CalyxGear::WeaponXP(Saved, W);
			FString S;
			for (int32 i = 0; i < CalyxWeapons::SkillSlotCount; ++i)
			{
				const bool bUnlocked = Profile.AllowsSkill(W, i) || CalyxGear::SkillUnlocked(WXP, i);
				S += bUnlocked ? TEXT("\u25CF") : TEXT("\u25CB");
			}
			return S;
		};
		GearMasteryText->SetText(FText::FromString(FString::Printf(
			TEXT("%s%s M.%d %s    \u00B7    %s%s M.%d %s"),
			!bSecondaryHeld ? TEXT("\u25C6 ") : TEXT(""),
			CalyxRoster::Label(PrimaryW), CalyxGear::Mastery(CalyxGear::WeaponXP(Saved, PrimaryW)), *SkillPips(PrimaryW),
			bSecondaryHeld ? TEXT("\u25C6 ") : TEXT(""),
			CalyxRoster::Label(SecondaryW), CalyxGear::Mastery(CalyxGear::WeaponXP(Saved, SecondaryW)), *SkillPips(SecondaryW))));

		const bool bHasEquipDraft = (State.DraftKind == CalyxProfileUI::EDraftKind::EquipItem || State.DraftKind == CalyxProfileUI::EDraftKind::UnequipSlot) && State.bPreviewActive;
		GearEquipStateHint->SetText(FText::FromString(bHasEquipDraft ? TEXT("PREVIEWING DRAFT") : TEXT("SAVED")));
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
				if (DraftRow->Equipped == ECalSlot::None && !CalyxGear::IsWeapon(DraftRow->Kind))
				{
					DraftAffectedSlot = CalyxGear::Info(DraftRow->Kind).Slot;
				}
			}
		}

		// Sync 7 equipped slots (full item names, zero truncation)
		for (int32 i = 0; i < EquipSlots.Num(); ++i)
		{
			FEquipSlotWidget& W = EquipSlots[i];
			const FCalItemRow* WornRow = CalyxGear::Worn(Saved, W.Slot);
			const bool bIsSelected = (State.SelectedEquipSlot == W.Slot) || (WornRow && State.SelectedItemId == WornRow->Id);
			const bool bIsDraftSlot = (DraftAffectedSlot == W.Slot);
			const bool bIsWeaponSlot = (W.Slot == ECalSlot::Primary || W.Slot == ECalSlot::Secondary);
			const bool bIsHeldWeapon = (W.Slot == ECalSlot::Primary && !bSecondaryHeld) || (W.Slot == ECalSlot::Secondary && bSecondaryHeld);

			if (bIsDraftSlot) W.Button->SetButtonStyle(&Style.CellDraftButtonStyle);
			else if (bIsSelected) W.Button->SetButtonStyle(&Style.CellSelectedButtonStyle);
			else if (WornRow) W.Button->SetButtonStyle(&Style.CellSavedButtonStyle);
			else W.Button->SetButtonStyle(&Style.CellButtonStyle);

			if (WornRow)
			{
				const FCalItemInfo& Info = CalyxGear::Info(WornRow->Kind);
				W.NameText->SetText(FText::FromString(CalyxProfileUI::FullItemName(WornRow->Kind)));
				W.NameText->SetColorAndOpacity(CalyxProfileUI::RarityColor(P, Info.Rarity));
				if (bIsDraftSlot)
				{
					W.TagText->SetText(FText::FromString(TEXT("DRAFT")));
					W.TagText->SetColorAndOpacity(P.BrassBright);
				}
				else if (bIsWeaponSlot)
				{
					W.TagText->SetText(FText::FromString(bIsHeldWeapon ? TEXT("HELD") : TEXT("STOWED")));
					W.TagText->SetColorAndOpacity(bIsHeldWeapon ? P.TealBright : P.IvoryMuted);
				}
				else
				{
					W.TagText->SetText(FText::FromString(CalyxProfileUI::WeightLetter(Info.Weight)));
					W.TagText->SetColorAndOpacity(P.TealBright);
				}

				if (bIsWeaponSlot)
				{
					const ECalyxWeapon SlotWeapon = (W.Slot == ECalSlot::Secondary) ? SecondaryW : PrimaryW;
					const FCalWeaponInfo& WInfo = CalyxWeapons::WeaponInfo(SlotWeapon);
					W.SubText->SetText(FText::FromString(FString::Printf(
						TEXT("%s \u00B7 %d PWR \u00B7 M.%d %s"),
						CalyxProfileUI::SafeText(WInfo.Role),
						Info.Power,
						CalyxGear::Mastery(CalyxGear::WeaponXP(Saved, SlotWeapon)),
						*CalyxProfileUI::SocketPipsText(WornRow->Coils.Num(), Info.Sockets))));
				}
				else if (Info.Sockets > 0)
				{
					W.SubText->SetText(FText::FromString(FString::Printf(TEXT("%d ARM %s"), Info.Armor, *CalyxProfileUI::SocketPipsText(WornRow->Coils.Num(), Info.Sockets))));
				}
				else
				{
					W.SubText->SetText(FText::FromString(FString::Printf(TEXT("%d ARM"), Info.Armor)));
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

		// Collect pack items in deterministic order
		TArray<const FCalItemRow*> BagRows;
		BagRows.Reserve(CalyxGear::BagSize);
		for (const FCalItemRow& Row : Saved.Items)
		{
			if (Row.Equipped == ECalSlot::None && Row.Kind != ECalItem::None)
			{
				BagRows.Add(&Row);
			}
		}

		GearBagCountText->SetText(FText::FromString(FString::Printf(TEXT("%d / %d"), BagRows.Num(), CalyxGear::BagSize)));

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

				Cell.TopLeftText->SetText(FText::FromString(CalyxProfileUI::SlotCategoryTag(Row.Kind, Info.Slot)));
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

				Cell.NameText->SetText(FText::FromString(CalyxProfileUI::FullItemName(Row.Kind)));
				Cell.NameText->SetColorAndOpacity(bMeetsLevel ? CalyxProfileUI::RarityColor(P, Info.Rarity) : P.EmberBright);

				if (bIsDraftItem)
				{
					Cell.BottomText->SetText(FText::FromString(TEXT("DRAFT")));
					Cell.BottomText->SetColorAndOpacity(P.BrassBright);
				}
				else if (!bMeetsLevel)
				{
					Cell.BottomText->SetText(FText::FromString(FString::Printf(TEXT("Req Lv %d"), Info.Level)));
					Cell.BottomText->SetColorAndOpacity(P.EmberBright);
				}
				else if (CalyxGear::IsWeapon(Row.Kind))
				{
					ECalyxWeapon BagWeapon = ECalyxWeapon::Spear;
					const int32 WMastery = CalyxProfileUI::TryWeaponFromItem(Row.Kind, BagWeapon)
						? CalyxGear::Mastery(CalyxGear::WeaponXP(Saved, BagWeapon))
						: 1;
					Cell.BottomText->SetText(FText::FromString(FString::Printf(TEXT("%d PWR \u00B7 M.%d"), Info.Power, WMastery)));
					Cell.BottomText->SetColorAndOpacity(P.TealBright);
				}
				else if (Info.Armor > 0)
				{
					Cell.BottomText->SetText(FText::FromString(FString::Printf(TEXT("+%d ARM"), Info.Armor)));
					Cell.BottomText->SetColorAndOpacity(P.IvoryMuted);
				}
				else if (Info.Power > 0)
				{
					Cell.BottomText->SetText(FText::FromString(FString::Printf(TEXT("+%d PWR"), Info.Power)));
					Cell.BottomText->SetColorAndOpacity(P.IvoryMuted);
				}
				else if (Row.Kind == ECalItem::HealingSalve)
				{
					Cell.BottomText->SetText(FText::FromString(FString::Printf(TEXT("+%d HP"), CalyxGear::SalveAmount(Profile.Stats(ActiveWeapon)))));
					Cell.BottomText->SetColorAndOpacity(P.TealBright);
				}
				else if (Row.Kind == ECalItem::Sunleaf)
				{
					Cell.BottomText->SetText(FText::FromString(TEXT("Material")));
					Cell.BottomText->SetColorAndOpacity(P.IvoryMuted);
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
				Cell.NameText->SetColorAndOpacity(CalyxProfileUI::WithAlpha(P.IvoryMuted, 0.28f));
				Cell.BottomText->SetText(FText::GetEmpty());
			}
		}

		SyncInspector(State, Profile, Saved, ActiveWeapon, bBusy, Lv);
	}

	void SyncInspector(
		const FCalyxProfilePanel::FImpl& State,
		const UCalyxProfileComponent& Profile,
		const FCalProgress& Saved,
		ECalyxWeapon ActiveWeapon,
		bool bBusy,
		int32 PlayerLevel)
	{
		const CalyxProfileUI::FPalette& P = Style.Colors;
		const FCalGearStats SavedStats = CalyxGear::Stats(Saved, ActiveWeapon);
		const ECalyxWeapon PrimaryW = CalyxGear::WeaponAt(Saved, false);
		const ECalyxWeapon SecondaryW = CalyxGear::WeaponAt(Saved, true);
		const bool bSecondaryHeld = (ActiveWeapon == SecondaryW && PrimaryW != SecondaryW);

		PrimaryBtnAction = 0;
		SecondaryBtnAction = 0;
		bInspOpenArmorySecondary = bSecondaryHeld;
		InspOpenArmoryWeapon = ActiveWeapon;
		InspPrimaryBtn->SetVisibility(EVisibility::Collapsed);
		InspSecondaryBtn->SetVisibility(EVisibility::Collapsed);
		InspSocketsText->SetVisibility(EVisibility::Collapsed);
		InspSkillsText->SetVisibility(EVisibility::Collapsed);
		InspCompareText->SetVisibility(EVisibility::Collapsed);
		InspReqErrorText->SetVisibility(EVisibility::Collapsed);
		SocketSectionHeaderText->SetVisibility(EVisibility::Collapsed);
		SocketConfirmBorder->SetVisibility(EVisibility::Collapsed);
		for (int32 i = 0; i < SocketActionBtns.Num(); ++i)
		{
			SocketActionBtns[i]->SetVisibility(EVisibility::Collapsed);
		}

		const FCalItemRow* SelRow = State.SelectedItemId.IsValid() ? CalyxGear::Find(Saved, State.SelectedItemId) : nullptr;
		if (!SelRow && State.SelectedEquipSlot != ECalSlot::None)
		{
			SelRow = CalyxGear::Worn(Saved, State.SelectedEquipSlot);
		}

		auto SyncStatsCard = [&](const FCalGearStats& StatsToShow, bool bDraftStats)
		{
			const FString Title = bDraftStats
				? FString::Printf(TEXT("STATS  \u00B7  %s  \u00B7  PREVIEW"), CalyxRoster::Label(ActiveWeapon))
				: FString::Printf(TEXT("STATS  \u00B7  %s"), CalyxRoster::Label(ActiveWeapon));
			GearStatsTitle->SetText(FText::FromString(Title));
			GearStatsTitle->SetColorAndOpacity(bDraftStats ? P.BrassBright : P.Brass);
			GearStatsPrimaryText->SetText(FText::FromString(CalyxProfileUI::BuildPrimaryStatsLine(StatsToShow)));
			GearStatsPrimaryText->SetColorAndOpacity(bDraftStats ? P.BrassBright : P.Ivory);
			const FString Secondary = CalyxProfileUI::BuildSecondaryStatsLine(StatsToShow);
			if (Secondary.IsEmpty())
			{
				GearStatsSecondaryText->SetVisibility(EVisibility::Collapsed);
			}
			else
			{
				GearStatsSecondaryText->SetVisibility(EVisibility::Visible);
				GearStatsSecondaryText->SetText(FText::FromString(Secondary));
				GearStatsSecondaryText->SetColorAndOpacity(bDraftStats ? P.Brass : P.IvoryMuted);
			}
		};

		if (!SelRow)
		{
			InspectorBorder->SetBorderImage(&Style.CardBrush);
			InspNameText->SetText(FText::FromString(State.SelectedEquipSlot != ECalSlot::None
				? FString::Printf(TEXT("%s  \u2014  Base Layer"), CalyxProfileUI::SlotLabel(State.SelectedEquipSlot))
				: TEXT("Select an item to inspect")));
			InspNameText->SetColorAndOpacity(P.IvorySoft);
			InspStateBadgeBorder->SetVisibility(EVisibility::Collapsed);
			InspMetaText->SetText(FText::FromString(TEXT("Select any armor in your pack to preview its fit and stat changes before confirming.")));
			SyncStatsCard(SavedStats, false);
			return;
		}

		const FCalItemInfo& Info = CalyxGear::Info(SelRow->Kind);
		const bool bEquipped = (SelRow->Equipped != ECalSlot::None);
		const bool bIsCoil = CalyxGear::IsCoil(SelRow->Kind);
		const bool bIsSalve = (SelRow->Kind == ECalItem::HealingSalve);
		ECalyxWeapon SelWeapon = ECalyxWeapon::Spear;
		const bool bIsWeaponItem = CalyxProfileUI::TryWeaponFromItem(SelRow->Kind, SelWeapon);

		// Strict draft classification: an EquipItem draft can never masquerade as a Removal draft once equipped.
		const bool bIsPreviewingEquip = State.bPreviewActive
			&& !bEquipped
			&& State.DraftKind == CalyxProfileUI::EDraftKind::EquipItem
			&& State.DraftItemId == SelRow->Id;
		const bool bIsPreviewingRemove = State.bPreviewActive
			&& bEquipped
			&& State.DraftKind == CalyxProfileUI::EDraftKind::UnequipSlot
			&& State.DraftSlot == SelRow->Equipped;
		const bool bIsPreviewingThis = bIsPreviewingEquip || bIsPreviewingRemove;

		InspectorBorder->SetBorderImage(bIsPreviewingThis ? &Style.CardDraftBrush : (bEquipped ? &Style.CardSavedBrush : &Style.CardBrush));
		InspNameText->SetText(FText::FromString(CalyxProfileUI::SafeText(Info.Name)));
		InspNameText->SetColorAndOpacity(CalyxProfileUI::RarityColor(P, Info.Rarity));

		InspStateBadgeBorder->SetVisibility(EVisibility::Visible);
		if (bIsPreviewingEquip)
		{
			InspStateBadgeBorder->SetBorderImage(&Style.BadgeDraftBrush);
			InspStateBadgeText->SetText(FText::FromString(TEXT("PREVIEWING")));
			InspStateBadgeText->SetColorAndOpacity(P.BrassBright);
		}
		else if (bIsPreviewingRemove)
		{
			InspStateBadgeBorder->SetBorderImage(&Style.BadgeDraftBrush);
			InspStateBadgeText->SetText(FText::FromString(TEXT("PREVIEWING REMOVAL")));
			InspStateBadgeText->SetColorAndOpacity(P.BrassBright);
		}
		else if (bEquipped && bIsWeaponItem)
		{
			const bool bInSecondary = (SelRow->Equipped == ECalSlot::Secondary);
			const bool bHeld = (bInSecondary == bSecondaryHeld);
			InspStateBadgeBorder->SetBorderImage(&Style.BadgeSavedBrush);
			InspStateBadgeText->SetText(FText::FromString(FString::Printf(
				TEXT("SLOT %d \u00B7 %s"), bInSecondary ? 2 : 1, bHeld ? TEXT("HELD") : TEXT("STOWED"))));
			InspStateBadgeText->SetColorAndOpacity(bHeld ? P.TealBright : P.IvorySoft);
		}
		else if (bEquipped)
		{
			InspStateBadgeBorder->SetBorderImage(&Style.BadgeSavedBrush);
			InspStateBadgeText->SetText(FText::FromString(TEXT("EQUIPPED")));
			InspStateBadgeText->SetColorAndOpacity(P.TealBright);
		}
		else
		{
			InspStateBadgeBorder->SetBorderImage(&Style.WellBrush);
			InspStateBadgeText->SetText(FText::FromString(TEXT("IN PACK")));
			InspStateBadgeText->SetColorAndOpacity(P.IvoryMuted);
		}

		// Meta line
		TArray<FString> Meta;
		Meta.Add(CalyxProfileUI::RarityName(Info.Rarity));
		if (bIsWeaponItem)
		{
			Meta.Add(CalyxProfileUI::SafeText(CalyxWeapons::WeaponInfo(SelWeapon).Role));
			Meta.Add(bEquipped ? CalyxProfileUI::SlotLabel(SelRow->Equipped) : TEXT("Weapon"));
		}
		else if (Info.Slot != ECalSlot::None)
		{
			Meta.Add(CalyxProfileUI::SlotLabel(Info.Slot));
		}
		if (Info.Weight != ECalWeight::None) Meta.Add(FString::Printf(TEXT("%s Armor"), CalyxProfileUI::WeightName(Info.Weight)));
		if (SelRow->Kind == ECalItem::Sunleaf) Meta.Add(TEXT("Crafting material"));
		else Meta.Add(FString::Printf(TEXT("Level %d%s"), Info.Level, PlayerLevel >= Info.Level ? TEXT("") : TEXT(" (Required)")));
		if (Info.Armor > 0) Meta.Add(FString::Printf(TEXT("Armor %d"), Info.Armor));
		if (Info.Power > 0) Meta.Add(FString::Printf(TEXT("Power %d"), Info.Power));
		if (SelRow->Quantity > 1) Meta.Add(FString::Printf(TEXT("Qty %d"), SelRow->Quantity));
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

		// Weapon skill unlocks for all 5 weapons (equipped or in pack)
		if (bIsWeaponItem)
		{
			const int32 WeaponXP = CalyxGear::WeaponXP(Saved, SelWeapon);
			InspSkillsText->SetVisibility(EVisibility::Visible);
			InspSkillsText->SetText(FText::FromString(FString::Printf(
				TEXT("Mastery %d  \u00B7  %s"),
				CalyxGear::Mastery(WeaponXP),
				*CalyxProfileUI::BuildWeaponSkillsLine(Profile, SelWeapon, WeaponXP))));
		}

		// Comparative stat simulation + actions
		FCalGearStats ActiveShownStats = SavedStats;
		bool bShowingDraftStats = false;

		if (bIsSalve)
		{
			InspCompareText->SetVisibility(EVisibility::Visible);
			const FString SalveKey = CalyxPrefs::Get(Profile.GetWorld()).KeyLabel(ECalBind::Salve);
			InspCompareText->SetText(FText::FromString(FString::Printf(TEXT("Restores up to %d HP."), CalyxGear::SalveAmount(SavedStats))));
			InspCompareText->SetColorAndOpacity(P.TealBright);

			FCalProgress TestSalve = Saved;
			FString SalveErr;
			const bool bSalveOk = CalyxGear::UseSalve(TestSalve, SalveErr);
			PrimaryBtnAction = 3;
			InspPrimaryBtn->SetVisibility(EVisibility::Visible);
			InspPrimaryBtn->SetEnabled(!bBusy && bSalveOk);
			InspPrimaryBtn->SetButtonStyle(&Style.TealButtonStyle);
			InspPrimaryText->SetText(FText::FromString(FString::Printf(TEXT("USE SALVE  [%s]"), *SalveKey)));
			if (!bSalveOk && !SalveErr.IsEmpty())
			{
				InspReqErrorText->SetVisibility(EVisibility::Visible);
				InspReqErrorText->SetText(FText::FromString(SalveErr));
			}
		}
		else if (SelRow->Kind == ECalItem::Sunleaf)
		{
			// A material. Nothing to wear, use or socket, so no buttons.
			const FString ShopKey = CalyxPrefs::Get(Profile.GetWorld()).KeyLabel(ECalBind::Workshop);
			InspCompareText->SetVisibility(EVisibility::Visible);
			InspCompareText->SetText(FText::FromString(FString::Printf(
				TEXT("Brewed into Healing Salves at Nell's forge. Close your pack and press %s for the recipe."), *ShopKey)));
			InspCompareText->SetColorAndOpacity(P.TealBright);
		}
		else if (bIsCoil)
		{
			// Socket destinations and explicit confirmation are rendered via BuildSocketChoices below.
		}
		else if (!bEquipped && bIsWeaponItem)
		{
			InspCompareText->SetVisibility(EVisibility::Visible);
			InspCompareText->SetText(FText::FromString(Profile.AtCamp()
				? TEXT("Stored in Pack (coils kept). Assign to Slot 1 or Slot 2 in the Camp Armory.")
				: TEXT("Stored in Pack (coils kept). Visit Sunreach Camp Armory to equip.")));
			InspCompareText->SetColorAndOpacity(Profile.AtCamp() ? P.TealBright : P.IvoryMuted);

			PrimaryBtnAction = 4;
			bInspOpenArmorySecondary = bSecondaryHeld;
			InspOpenArmoryWeapon = SelWeapon;
			InspPrimaryBtn->SetVisibility(EVisibility::Visible);
			InspPrimaryBtn->SetEnabled(!bBusy);
			InspPrimaryBtn->SetButtonStyle(Profile.AtCamp() ? &Style.BrassButtonStyle : &Style.SubtleButtonStyle);
			InspPrimaryText->SetText(FText::FromString(Profile.AtCamp() ? TEXT("OPEN ARMORY  [ENTER]") : TEXT("VIEW IN ARMORY  [ENTER]")));
		}
		else if (!bEquipped && Info.Slot != ECalSlot::None)
		{
			FCalProgress Candidate = Saved;
			FString EquipErr;
			const bool bCanEquip = CalyxGear::Equip(Candidate, SelRow->Id, true, EquipErr);

			if (bCanEquip)
			{
				ActiveShownStats = CalyxGear::Stats(Candidate, ActiveWeapon);
				bShowingDraftStats = true;
				InspCompareText->SetVisibility(EVisibility::Visible);
				InspCompareText->SetText(FText::FromString(FString::Printf(TEXT("If equipped:  %s"), *CalyxProfileUI::BuildStatComparisonSummary(SavedStats, ActiveShownStats))));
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
			InspPrimaryText->SetText(FText::FromString(bIsPreviewingEquip ? TEXT("CONFIRM EQUIP  [ENTER]") : TEXT("EQUIP  [ENTER]")));

			if (bIsPreviewingEquip)
			{
				SecondaryBtnAction = 1;
				InspSecondaryBtn->SetVisibility(EVisibility::Visible);
				InspSecondaryBtn->SetEnabled(!bBusy);
				InspSecondaryText->SetText(FText::FromString(TEXT("CANCEL PREVIEW  [R]")));
			}
		}
		else if (bEquipped && bIsWeaponItem)
		{
			SecondaryBtnAction = 3;
			bInspOpenArmorySecondary = (SelRow->Equipped == ECalSlot::Secondary);
			InspOpenArmoryWeapon = SelWeapon;
			InspSecondaryBtn->SetVisibility(EVisibility::Visible);
			InspSecondaryBtn->SetEnabled(!bBusy);
			InspSecondaryText->SetText(FText::FromString(Profile.AtCamp()
				? FString::Printf(TEXT("CHANGE SLOT %d IN ARMORY"), bInspOpenArmorySecondary ? 2 : 1)
				: TEXT("INSPECT IN ARMORY")));
		}
		else if (bEquipped)
		{
			FCalProgress Candidate = Saved;
			FString UnequipErr;
			const bool bCanUnequip = CalyxGear::Equip(Candidate, SelRow->Id, false, UnequipErr);

			if (bCanUnequip)
			{
				const FCalGearStats IfRemoved = CalyxGear::Stats(Candidate, ActiveWeapon);
				if (bIsPreviewingRemove)
				{
					ActiveShownStats = IfRemoved;
					bShowingDraftStats = true;
					InspCompareText->SetVisibility(EVisibility::Visible);
					InspCompareText->SetText(FText::FromString(FString::Printf(TEXT("If removed:  %s"), *CalyxProfileUI::BuildStatComparisonSummary(SavedStats, IfRemoved))));
					InspCompareText->SetColorAndOpacity(P.BrassBright);
				}

				PrimaryBtnAction = 2;
				InspPrimaryBtn->SetVisibility(EVisibility::Visible);
				InspPrimaryBtn->SetEnabled(!bBusy);
				InspPrimaryBtn->SetButtonStyle(&Style.EmberButtonStyle);
				InspPrimaryText->SetText(FText::FromString(bIsPreviewingRemove ? TEXT("CONFIRM REMOVE  [ENTER]") : TEXT("UNEQUIP")));

				SecondaryBtnAction = bIsPreviewingRemove ? 1 : 2;
				InspSecondaryBtn->SetVisibility(EVisibility::Visible);
				InspSecondaryBtn->SetEnabled(!bBusy);
				InspSecondaryText->SetText(FText::FromString(bIsPreviewingRemove ? TEXT("CANCEL PREVIEW  [R]") : TEXT("PREVIEW REMOVE")));
			}
		}

		// Explicit Socket / Unsocket choice list + Confirmation card (both mouse and keyboard require explicit confirm)
		TArray<CalyxProfileUI::FSocketChoice> SocketChoices;
		if (bIsCoil || Info.Sockets > 0)
		{
			CalyxProfileUI::BuildSocketChoices(Saved, *SelRow, ActiveWeapon, SocketChoices);
		}

		if (bIsCoil && SocketChoices.Num() == 0)
		{
			InspReqErrorText->SetVisibility(EVisibility::Visible);
			InspReqErrorText->SetText(FText::FromString(TEXT("No socketable weapon or chest armor available.")));
		}
		else if (SocketChoices.Num() > 0)
		{
			const bool bPicking = (State.SocketMode == CalyxProfileUI::ESocketActionMode::PickChoice);
			const bool bConfirming = (State.SocketMode == CalyxProfileUI::ESocketActionMode::ConfirmSocket
				|| State.SocketMode == CalyxProfileUI::ESocketActionMode::ConfirmUnsocket);
			const int32 HighlightIdx = FMath::Clamp(State.SocketChoiceIndex, 0, SocketChoices.Num() - 1);

			SocketSectionHeaderText->SetVisibility(EVisibility::Visible);
			if (bPicking)
			{
				SocketSectionHeaderText->SetText(FText::FromString(bIsCoil
					? TEXT("SELECT DESTINATION  \u00B7  \u2191\u2193 CHOOSE  \u00B7  [ENTER] CONFIRM  \u00B7  [ESC] CANCEL")
					: TEXT("SELECT COIL ACTION  \u00B7  \u2191\u2193 CHOOSE  \u00B7  [ENTER] CONFIRM  \u00B7  [ESC] CANCEL")));
				SocketSectionHeaderText->SetColorAndOpacity(P.BrassBright);
			}
			else if (bConfirming)
			{
				SocketSectionHeaderText->SetText(FText::FromString(TEXT("REVIEW & CONFIRM BELOW")));
				SocketSectionHeaderText->SetColorAndOpacity(P.BrassBright);
			}
			else if (bIsCoil)
			{
				SocketSectionHeaderText->SetText(FText::FromString(TEXT("CHOOSE DESTINATION  \u00B7  CLICK OR [ENTER]")));
				SocketSectionHeaderText->SetColorAndOpacity(P.Brass);
			}
			else
			{
				SocketSectionHeaderText->SetText(FText::FromString(bEquipped && bIsWeaponItem
					? TEXT("COIL SOCKETS  \u00B7  CLICK OR [ENTER / U]")
					: TEXT("COIL SOCKETS  \u00B7  CLICK OR [U]")));
				SocketSectionHeaderText->SetColorAndOpacity(P.Brass);
			}

			for (int32 i = 0; i < SocketChoices.Num() && i < SocketActionBtns.Num(); ++i)
			{
				const CalyxProfileUI::FSocketChoice& Choice = SocketChoices[i];
				const bool bIsFocusedChoice = (bPicking || bConfirming) && (i == HighlightIdx);
				SocketActionBtns[i]->SetVisibility(EVisibility::Visible);
				SocketActionBtns[i]->SetEnabled(!bBusy && Choice.bLegal);

				if (bIsFocusedChoice)
				{
					SocketActionBtns[i]->SetButtonStyle(&Style.BrassButtonStyle);
				}
				else if (!Choice.bLegal)
				{
					SocketActionBtns[i]->SetButtonStyle(&Style.SubtleButtonStyle);
				}
				else if (Choice.bUnsocket)
				{
					SocketActionBtns[i]->SetButtonStyle(&Style.EmberButtonStyle);
				}
				else
				{
					SocketActionBtns[i]->SetButtonStyle(&Style.TealButtonStyle);
				}

				const FString RowText = bIsFocusedChoice
					? FString::Printf(TEXT("\u25B6  %s"), *Choice.Label)
					: Choice.Label;
				SocketActionTexts[i]->SetText(FText::FromString(RowText));
				SocketActionTexts[i]->SetColorAndOpacity(
					bIsFocusedChoice ? P.BrassBright : (Choice.bLegal ? (Choice.bUnsocket ? P.EmberBright : P.Ivory) : P.IvoryMuted));
			}

			// Preview projected stats of focused/confirmed coil choice in the bottom Stats card.
			if ((bPicking || bConfirming) && SocketChoices.IsValidIndex(HighlightIdx) && SocketChoices[HighlightIdx].bLegal)
			{
				ActiveShownStats = SocketChoices[HighlightIdx].ProjectedStats;
				bShowingDraftStats = true;
			}

			// Explicit Confirmation Card (never mutates until user confirms here)
			if (bConfirming)
			{
				const CalyxProfileUI::FSocketChoice* Matched = nullptr;
				for (const CalyxProfileUI::FSocketChoice& Choice : SocketChoices)
				{
					const bool bSame = (State.SocketMode == CalyxProfileUI::ESocketActionMode::ConfirmUnsocket)
						? (Choice.bUnsocket && Choice.HostId == State.PendingSocketHostId && Choice.SocketIndex == State.PendingUnsocketIndex)
						: (!Choice.bUnsocket && Choice.HostId == State.PendingSocketHostId && Choice.CoilId == State.PendingSocketCoilId);
					if (bSame)
					{
						Matched = &Choice;
						break;
					}
				}
				if (Matched)
				{
					SocketConfirmBorder->SetVisibility(EVisibility::Visible);
					SocketConfirmTitleText->SetText(FText::FromString(Matched->ConfirmTitle));
					SocketConfirmDetailText->SetText(FText::FromString(Matched->ConfirmDetail));
					SocketConfirmDeltaText->SetText(FText::FromString(Matched->DeltaOrError));
					SocketConfirmDeltaText->SetColorAndOpacity(Matched->bLegal ? P.BrassBright : P.EmberBright);
					SocketConfirmBtn->SetEnabled(!bBusy && Matched->bLegal);
					SocketConfirmBtn->SetButtonStyle(Matched->bUnsocket ? &Style.EmberButtonStyle : &Style.TealButtonStyle);
					SocketConfirmBtnText->SetText(FText::FromString(Matched->bUnsocket ? TEXT("CONFIRM REMOVE  [ENTER]") : TEXT("CONFIRM SOCKET  [ENTER]")));
					SocketCancelBtn->SetEnabled(!bBusy);
				}
			}
		}

		SyncStatsCard(ActiveShownStats, bShowingDraftStats);
	}

	void SyncPlayingArmory(
		const FCalyxProfilePanel::FImpl& State,
		const UCalyxProfileComponent& Profile,
		const FCalProgress& Saved,
		ECalyxWeapon ActiveWeapon,
		bool bBusy)
	{
		const CalyxProfileUI::FPalette& P = Style.Colors;
		const bool bAtCamp = Profile.AtCamp();
		const ECalyxWeapon PrimaryW = CalyxGear::WeaponAt(Saved, false);
		const ECalyxWeapon SecondaryW = CalyxGear::WeaponAt(Saved, true);
		const bool bSecondaryHeld = (ActiveWeapon == SecondaryW && PrimaryW != SecondaryW);
		const int32 BagUsed = CalyxGear::BagCount(Saved);

		const bool bTargetSecondary = State.bArmoryTargetSecondary;
		const ECalyxWeapon FocusWeapon = CalyxRoster::Valid(State.ArmoryFocusedWeapon) ? State.ArmoryFocusedWeapon : PrimaryW;
		const ECalyxWeapon TargetCurrentW = bTargetSecondary ? SecondaryW : PrimaryW;
		const ECalyxWeapon OtherSlotW = bTargetSecondary ? PrimaryW : SecondaryW;
		const int32 TargetSlotNum = bTargetSecondary ? 2 : 1;
		const int32 OtherSlotNum = bTargetSecondary ? 1 : 2;
		const bool bTargetSlotIsHeld = (bTargetSecondary == bSecondaryHeld);

		const bool bPreviewingArmory = State.bPreviewActive && State.DraftKind == CalyxProfileUI::EDraftKind::ArmoryWeapon;

		// Camp / Travel notice banner
		if (bAtCamp)
		{
			ArmoryCampNoticeBorder->SetBorderImage(bPreviewingArmory ? &Style.NoticeDraftBrush : &Style.NoticeInfoBrush);
			ArmoryCampNoticeText->SetText(FText::FromString(bPreviewingArmory
				? TEXT("Sunreach Armory \u2014 Previewing weapon change. Confirm to save, or Revert [R] to cancel.")
				: TEXT("Sunreach Armory \u2014 Free weapon issue & pairing outside combat. Active slot stays held; displaced weapons keep coils in Pack.")));
			ArmoryCampNoticeText->SetColorAndOpacity(bPreviewingArmory ? P.BrassBright : P.IvorySoft);
		}
		else
		{
			ArmoryCampNoticeBorder->SetBorderImage(&Style.WellBrush);
			ArmoryCampNoticeText->SetText(FText::FromString(TEXT("In Field \u2014 Return to the Sunreach Camp styling station outside combat to issue or change weapons. All 5 kits remain inspectable here.")));
			ArmoryCampNoticeText->SetColorAndOpacity(P.IvoryMuted);
		}

		ArmoryTargetHeaderText->SetText(FText::FromString(FString::Printf(TEXT("LOADOUT SLOTS  \u00B7  EDITING SLOT %d"), TargetSlotNum)));
		ArmoryBagCountText->SetText(FText::FromString(FString::Printf(TEXT("Pack %d / %d"), BagUsed, CalyxGear::BagSize)));

		// Sync Slot 1 & Slot 2 target cards
		for (int32 SlotIdx = 0; SlotIdx < 2; ++SlotIdx)
		{
			const bool bSec = (SlotIdx == 1);
			const ECalyxWeapon SlotW = bSec ? SecondaryW : PrimaryW;
			const bool bSelectedTarget = (bSec == bTargetSecondary);
			const bool bHeld = (bSec == bSecondaryHeld);
			const FCalItemRow* SlotRow = CalyxGear::Worn(Saved, bSec ? ECalSlot::Secondary : ECalSlot::Primary);
			const FCalItemInfo& WItemInfo = CalyxGear::Info(CalyxGear::WeaponKind(SlotW));
			const FCalWeaponInfo& WMeta = CalyxWeapons::WeaponInfo(SlotW);

			FArmorySlotCard& Card = ArmorySlotCards[SlotIdx];
			Card.Button->SetButtonStyle(bSelectedTarget ? &Style.CellDraftButtonStyle : &Style.CellSavedButtonStyle);
			Card.SlotText->SetText(FText::FromString(bSec
				? (bSelectedTarget ? TEXT("\u25B6 SLOT 2  [2]") : TEXT("SLOT 2  [2]"))
				: (bSelectedTarget ? TEXT("\u25B6 SLOT 1  [1]") : TEXT("SLOT 1  [1]"))));
			Card.SlotText->SetColorAndOpacity(bSelectedTarget ? P.BrassBright : P.IvoryMuted);
			Card.StateText->SetText(FText::FromString(bHeld ? TEXT("HELD") : TEXT("STOWED")));
			Card.StateText->SetColorAndOpacity(bHeld ? P.TealBright : P.IvoryMuted);
			Card.NameText->SetText(FText::FromString(CalyxRoster::Label(SlotW)));
			Card.NameText->SetColorAndOpacity(P.Ivory);
			const int32 Coils = SlotRow ? SlotRow->Coils.Num() : 0;
			Card.SubText->SetText(FText::FromString(FString::Printf(
				TEXT("%s \u00B7 %d PWR \u00B7 M.%d %s"),
				CalyxProfileUI::SafeText(WMeta.Role),
				WItemInfo.Power,
				CalyxGear::Mastery(CalyxGear::WeaponXP(Saved, SlotW)),
				*CalyxProfileUI::SocketPipsText(Coils, WItemInfo.Sockets))));
		}

		// Sync 5-weapon roster list
		for (int32 i = 0; i < ArmoryWeaponRows.Num(); ++i)
		{
			FArmoryWeaponRow& Row = ArmoryWeaponRows[i];
			const ECalyxWeapon W = Row.Weapon;
			const bool bFocused = (W == FocusWeapon);
			const bool bInPrimary = (W == PrimaryW);
			const bool bInSecondary = (W == SecondaryW);
			const FCalItemRow* OwnedRow = CalyxProfileUI::FindOwnedWeapon(Saved, W);
			const FCalWeaponInfo& WMeta = CalyxWeapons::WeaponInfo(W);
			const int32 WXP = CalyxGear::WeaponXP(Saved, W);
			const int32 WMastery = CalyxGear::Mastery(WXP);

			if (bFocused)
			{
				Row.Button->SetButtonStyle((bAtCamp && W != TargetCurrentW) ? &Style.CellDraftButtonStyle : &Style.CellSelectedButtonStyle);
			}
			else if (bInPrimary || bInSecondary)
			{
				Row.Button->SetButtonStyle(&Style.CellSavedButtonStyle);
			}
			else
			{
				Row.Button->SetButtonStyle(&Style.CellButtonStyle);
			}

			Row.NameText->SetText(FText::FromString(bFocused
				? FString::Printf(TEXT("\u25B6 %s"), CalyxRoster::Label(W))
				: FString(CalyxRoster::Label(W))));
			Row.NameText->SetColorAndOpacity(bFocused ? P.BrassBright : P.Ivory);
			Row.RoleText->SetText(FText::FromString(CalyxProfileUI::SafeText(WMeta.Role)));

			FString Pips;
			for (int32 s = 0; s < CalyxWeapons::SkillSlotCount; ++s)
			{
				const bool bUnl = Profile.AllowsSkill(W, s) || CalyxGear::SkillUnlocked(WXP, s);
				Pips += bUnl ? TEXT("\u25CF") : TEXT("\u25CB");
			}
			FString MasteryStr = FString::Printf(TEXT("M.%d %s"), WMastery, *Pips);
			if (OwnedRow && OwnedRow->Coils.Num() > 0)
			{
				MasteryStr += FString::Printf(TEXT("  \u00B7  %d coil"), OwnedRow->Coils.Num());
			}
			Row.MasteryText->SetText(FText::FromString(MasteryStr));

			if (bInPrimary)
			{
				const bool bHeld = !bSecondaryHeld;
				Row.StatusBadgeBorder->SetBorderImage(&Style.BadgeSavedBrush);
				Row.StatusBadgeText->SetText(FText::FromString(bHeld ? TEXT("SLOT 1 \u00B7 HELD") : TEXT("SLOT 1 \u00B7 STOWED")));
				Row.StatusBadgeText->SetColorAndOpacity(bHeld ? P.TealBright : P.IvorySoft);
			}
			else if (bInSecondary)
			{
				const bool bHeld = bSecondaryHeld;
				Row.StatusBadgeBorder->SetBorderImage(&Style.BadgeSavedBrush);
				Row.StatusBadgeText->SetText(FText::FromString(bHeld ? TEXT("SLOT 2 \u00B7 HELD") : TEXT("SLOT 2 \u00B7 STOWED")));
				Row.StatusBadgeText->SetColorAndOpacity(bHeld ? P.TealBright : P.IvorySoft);
			}
			else if (OwnedRow)
			{
				Row.StatusBadgeBorder->SetBorderImage(&Style.WellBrush);
				Row.StatusBadgeText->SetText(FText::FromString(TEXT("IN PACK")));
				Row.StatusBadgeText->SetColorAndOpacity(P.IvorySoft);
			}
			else
			{
				Row.StatusBadgeBorder->SetBorderImage(&Style.BadgeDraftBrush);
				Row.StatusBadgeText->SetText(FText::FromString(TEXT("FREE ISSUE")));
				Row.StatusBadgeText->SetColorAndOpacity(P.BrassBright);
			}
		}

		// Sync Selected Weapon Details, Action Descriptions & Consequences
		const FCalWeaponInfo& FocusMeta = CalyxWeapons::WeaponInfo(FocusWeapon);
		const FCalItemInfo& FocusItemInfo = CalyxGear::Info(CalyxGear::WeaponKind(FocusWeapon));
		const FCalItemRow* FocusOwnedRow = CalyxProfileUI::FindOwnedWeapon(Saved, FocusWeapon);
		const FCalItemRow* DisplacedRow = CalyxGear::Worn(Saved, bTargetSecondary ? ECalSlot::Secondary : ECalSlot::Primary);
		const int32 FocusXP = CalyxGear::WeaponXP(Saved, FocusWeapon);
		const int32 FocusMastery = CalyxGear::Mastery(FocusXP);
		const int32 NextMasteryXP = (FocusMastery < CalyxGear::MaxLevel) ? CalyxGear::MasteryXP(FocusMastery + 1) : FocusXP;

		ArmoryDetailBorder->SetBorderImage(bPreviewingArmory ? &Style.CardDraftBrush : ((FocusWeapon == TargetCurrentW) ? &Style.CardSavedBrush : &Style.CardBrush));
		ArmoryDetailNameText->SetText(FText::FromString(CalyxProfileUI::SafeText(FocusMeta.Name)));

		if (FocusWeapon == PrimaryW)
		{
			ArmoryDetailBadgeBorder->SetBorderImage(&Style.BadgeSavedBrush);
			ArmoryDetailBadgeText->SetText(FText::FromString(!bSecondaryHeld ? TEXT("SLOT 1 \u00B7 HELD") : TEXT("SLOT 1 \u00B7 STOWED")));
			ArmoryDetailBadgeText->SetColorAndOpacity(!bSecondaryHeld ? P.TealBright : P.IvorySoft);
		}
		else if (FocusWeapon == SecondaryW)
		{
			ArmoryDetailBadgeBorder->SetBorderImage(&Style.BadgeSavedBrush);
			ArmoryDetailBadgeText->SetText(FText::FromString(bSecondaryHeld ? TEXT("SLOT 2 \u00B7 HELD") : TEXT("SLOT 2 \u00B7 STOWED")));
			ArmoryDetailBadgeText->SetColorAndOpacity(bSecondaryHeld ? P.TealBright : P.IvorySoft);
		}
		else if (FocusOwnedRow)
		{
			ArmoryDetailBadgeBorder->SetBorderImage(&Style.WellBrush);
			ArmoryDetailBadgeText->SetText(FText::FromString(TEXT("OWNED IN PACK")));
			ArmoryDetailBadgeText->SetColorAndOpacity(P.IvorySoft);
		}
		else
		{
			ArmoryDetailBadgeBorder->SetBorderImage(&Style.BadgeDraftBrush);
			ArmoryDetailBadgeText->SetText(FText::FromString(TEXT("NEW \u00B7 FREE ISSUE")));
			ArmoryDetailBadgeText->SetColorAndOpacity(P.BrassBright);
		}

		TArray<FString> MetaParts;
		MetaParts.Add(FString::Printf(TEXT("Role: %s"), CalyxProfileUI::SafeText(FocusMeta.Role)));
		MetaParts.Add(FString::Printf(TEXT("Power %d"), FocusItemInfo.Power));
		if (FocusItemInfo.Armor > 0) MetaParts.Add(FString::Printf(TEXT("Armor %d"), FocusItemInfo.Armor));
		const int32 OwnedCoils = FocusOwnedRow ? FocusOwnedRow->Coils.Num() : 0;
		MetaParts.Add(FString::Printf(TEXT("Sockets %s"), *CalyxProfileUI::SocketPipsText(OwnedCoils, FocusItemInfo.Sockets)));
		ArmoryDetailMetaText->SetText(FText::FromString(FString::Join(MetaParts, TEXT("  \u00B7  "))));

		FString MasteryLine = (FocusMastery >= CalyxGear::MaxLevel)
			? FString::Printf(TEXT("Mastery %d MAX"), FocusMastery)
			: FString::Printf(TEXT("Mastery %d  (%d / %d XP)"), FocusMastery, FocusXP, NextMasteryXP);
		if (FocusOwnedRow && FocusOwnedRow->Coils.Num() > 0)
		{
			TArray<FString> CoilNames;
			for (ECalItem C : FocusOwnedRow->Coils) CoilNames.Add(CalyxProfileUI::SafeText(CalyxGear::Info(C).Name));
			MasteryLine += FString::Printf(TEXT("  \u00B7  Coils: %s"), *FString::Join(CoilNames, TEXT(", ")));
		}
		ArmoryDetailMasteryText->SetText(FText::FromString(MasteryLine));
		ArmoryDetailControlsText->SetText(FText::FromString(CalyxProfileUI::WeaponControlsSummary(FocusWeapon)));

		// 4 Active Abilities in 2x2 grid (names & cooldowns from CalyxWeapons)
		for (int32 s = 0; s < CalyxWeapons::SkillSlotCount; ++s)
		{
			const ECalAction Act = CalyxWeapons::Skill(FocusWeapon, s);
			const FCalMove& Move = CalyxWeapons::Get(Act);
			const bool bUnlocked = Profile.AllowsSkill(FocusWeapon, s) || CalyxGear::SkillUnlocked(FocusXP, s);
			const FString CdStr = (Move.CooldownSec > 0.0f)
				? FString::Printf(TEXT("  %.1fs"), Move.CooldownSec)
				: TEXT("");
			const FString LockStr = bUnlocked ? TEXT("") : TEXT(" (M.2)");
			ArmorySkillNameTexts[s]->SetText(FText::FromString(FString::Printf(
				TEXT("[%d] %s %s%s%s"),
				s + 1,
				bUnlocked ? TEXT("\u25CF") : TEXT("\u25CB"),
				CalyxProfileUI::SafeText(Move.Name),
				*CdStr,
				*LockStr)));
			ArmorySkillNameTexts[s]->SetColorAndOpacity(bUnlocked ? P.Ivory : P.IvoryMuted);
			ArmorySkillDescTexts[s]->SetText(FText::FromString(CalyxProfileUI::SkillShortSummary(Act)));
		}

		// Authoritative consequence simulation via CalyxGear::SetWeapon
		FCalProgress Candidate = Saved;
		FString SetErr;
		const bool bAlreadyInSlot = (FocusWeapon == TargetCurrentW);
		const bool bIsSwap = (!bAlreadyInSlot && FocusWeapon == OtherSlotW);
		const bool bOwnedInPack = (!bAlreadyInSlot && !bIsSwap && FocusOwnedRow != nullptr && FocusOwnedRow->Equipped == ECalSlot::None);
		const bool bLegalChange = !bAlreadyInSlot && CalyxGear::SetWeapon(Candidate, FocusWeapon, bTargetSecondary, SetErr);

		const FCalGearStats SavedStats = CalyxGear::Stats(Saved, ActiveWeapon);
		const FString DisplacedCoilsNote = (DisplacedRow && DisplacedRow->Coils.Num() > 0)
			? FString::Printf(TEXT(" (%d coil kept)"), DisplacedRow->Coils.Num())
			: TEXT("");

		ArmoryStatDeltaText->SetVisibility(EVisibility::Collapsed);

		if (bAlreadyInSlot)
		{
			ArmoryActionBadgeBorder->SetBorderImage(&Style.BadgeSavedBrush);
			ArmoryActionBadgeText->SetText(FText::FromString(TEXT("EQUIPPED")));
			ArmoryActionBadgeText->SetColorAndOpacity(P.TealBright);
			ArmoryConsequenceText->SetText(FText::FromString(FString::Printf(
				TEXT("Already in Slot %d (%s). Select Slot %d to swap slots, or pick another weapon."),
				TargetSlotNum,
				bTargetSlotIsHeld ? TEXT("Held") : TEXT("Stowed"),
				OtherSlotNum)));
			ArmoryConsequenceText->SetColorAndOpacity(P.IvoryMuted);

			ArmoryCommitBtn->SetEnabled(false);
			ArmoryCommitBtn->SetButtonStyle(&Style.SubtleButtonStyle);
			ArmoryCommitText->SetText(FText::FromString(FString::Printf(TEXT("ALREADY IN SLOT %d"), TargetSlotNum)));
			ArmoryCommitText->SetColorAndOpacity(P.IvoryMuted);
		}
		else if (!bLegalChange)
		{
			ArmoryActionBadgeBorder->SetBorderImage(&Style.NoticeErrorBrush);
			ArmoryActionBadgeText->SetText(FText::FromString(TEXT("BLOCKED")));
			ArmoryActionBadgeText->SetColorAndOpacity(P.EmberBright);
			ArmoryConsequenceText->SetText(FText::FromString(SetErr.IsEmpty()
				? TEXT("Cannot equip this weapon right now.")
				: SetErr));
			ArmoryConsequenceText->SetColorAndOpacity(P.EmberBright);

			ArmoryCommitBtn->SetEnabled(false);
			ArmoryCommitBtn->SetButtonStyle(&Style.SubtleButtonStyle);
			ArmoryCommitText->SetText(FText::FromString(TEXT("CANNOT EQUIP")));
			ArmoryCommitText->SetColorAndOpacity(P.IvoryMuted);
		}
		else
		{
			const int32 NextBagUsed = CalyxGear::BagCount(Candidate);
			const ECalyxWeapon ProjectedActive = CalyxGear::WeaponAt(Candidate, bSecondaryHeld);
			const FCalGearStats ProjectedActiveStats = CalyxGear::Stats(Candidate, ProjectedActive);
			const FString HeldNote = bTargetSlotIsHeld
				? FString::Printf(TEXT(" Active Slot %d holds %s."), TargetSlotNum, CalyxRoster::Label(FocusWeapon))
				: FString();

			FString Consequence;
			FString ActionLabel;
			if (bIsSwap)
			{
				ArmoryActionBadgeBorder->SetBorderImage(&Style.BadgeDraftBrush);
				ArmoryActionBadgeText->SetText(FText::FromString(TEXT("SWAP SLOTS")));
				ArmoryActionBadgeText->SetColorAndOpacity(P.BrassBright);
				Consequence = FString::Printf(
					TEXT("Swap Slot 1 (%s) \u2194 Slot 2 (%s). Keeps both items & coils. Pack %d/%d. Active Slot %d stays held \u2192 holds %s."),
					CalyxRoster::Label(PrimaryW),
					CalyxRoster::Label(SecondaryW),
					NextBagUsed, CalyxGear::BagSize,
					bSecondaryHeld ? 2 : 1,
					CalyxRoster::Label(ProjectedActive));
				ActionLabel = TEXT("SWAP SLOTS 1 \u2194 2  [ENTER]");
			}
			else if (bOwnedInPack)
			{
				const FString IncomingCoilsNote = (FocusOwnedRow && FocusOwnedRow->Coils.Num() > 0)
					? FString::Printf(TEXT(" (%d coil)"), FocusOwnedRow->Coils.Num())
					: TEXT("");
				ArmoryActionBadgeBorder->SetBorderImage(&Style.BadgeSavedBrush);
				ArmoryActionBadgeText->SetText(FText::FromString(TEXT("EQUIP FROM PACK")));
				ArmoryActionBadgeText->SetColorAndOpacity(P.TealBright);
				Consequence = FString::Printf(
					TEXT("Equip your %s%s into Slot %d. %s%s returns to Pack (%d/%d).%s"),
					CalyxRoster::Label(FocusWeapon), *IncomingCoilsNote,
					TargetSlotNum,
					CalyxRoster::Label(TargetCurrentW), *DisplacedCoilsNote,
					NextBagUsed, CalyxGear::BagSize,
					*HeldNote);
				ActionLabel = FString::Printf(TEXT("EQUIP TO SLOT %d  [ENTER]"), TargetSlotNum);
			}
			else
			{
				ArmoryActionBadgeBorder->SetBorderImage(&Style.BadgeDraftBrush);
				ArmoryActionBadgeText->SetText(FText::FromString(TEXT("FREE CAMP ISSUE")));
				ArmoryActionBadgeText->SetColorAndOpacity(P.BrassBright);
				Consequence = FString::Printf(
					TEXT("Issue 1 bound %s into Slot %d. %s%s moves to Pack (%d \u2192 %d/%d).%s"),
					CalyxRoster::Label(FocusWeapon),
					TargetSlotNum,
					CalyxRoster::Label(TargetCurrentW), *DisplacedCoilsNote,
					BagUsed, NextBagUsed, CalyxGear::BagSize,
					*HeldNote);
				ActionLabel = FString::Printf(TEXT("ISSUE & EQUIP SLOT %d  [ENTER]"), TargetSlotNum);
			}

			ArmoryConsequenceText->SetText(FText::FromString(Consequence));
			ArmoryConsequenceText->SetColorAndOpacity(P.IvorySoft);

			ArmoryStatDeltaText->SetVisibility(EVisibility::Visible);
			if (ProjectedActive != ActiveWeapon)
			{
				ArmoryStatDeltaText->SetText(FText::FromString(FString::Printf(
					TEXT("Held stats (%s \u2192 %s):  %s"),
					CalyxRoster::Label(ActiveWeapon),
					CalyxRoster::Label(ProjectedActive),
					*CalyxProfileUI::BuildStatComparisonSummary(SavedStats, ProjectedActiveStats))));
			}
			else
			{
				const FCalGearStats FocusWieldStats = CalyxGear::Stats(Candidate, FocusWeapon);
				ArmoryStatDeltaText->SetText(FText::FromString(FString::Printf(
					TEXT("Held %s unchanged  \u00B7  When holding %s:  %s"),
					CalyxRoster::Label(ActiveWeapon),
					CalyxRoster::Label(FocusWeapon),
					*CalyxProfileUI::BuildStatComparisonSummary(SavedStats, FocusWieldStats))));
			}
			ArmoryStatDeltaText->SetColorAndOpacity(P.BrassBright);

			const bool bCanCommitNow = bAtCamp && !bBusy;
			ArmoryCommitBtn->SetEnabled(bCanCommitNow);
			ArmoryCommitBtn->SetButtonStyle(bCanCommitNow ? &Style.TealButtonStyle : &Style.SubtleButtonStyle);
			ArmoryCommitText->SetText(FText::FromString(bBusy
				? TEXT("UPDATING ARMORY...")
				: (bAtCamp ? ActionLabel : TEXT("SUNREACH CAMP ONLY"))));
			ArmoryCommitText->SetColorAndOpacity(bCanCommitNow ? P.Ivory : P.IvoryMuted);
		}

		ArmoryRevertBtn->SetVisibility(bPreviewingArmory ? EVisibility::Visible : EVisibility::Collapsed);
		ArmoryRevertBtn->SetEnabled(!bBusy);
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
				? TEXT("Previewing unsaved look at Sunreach Camp. Save to keep or Revert to cancel.")
				: TEXT("At Sunreach Camp \u2014 restyle build, face, hair, markings, or cloth dye anytime.")));
			StyleCampNoticeText->SetColorAndOpacity(bHasStyleChanges ? P.BrassBright : P.IvorySoft);
		}
		else
		{
			StyleCampNoticeBorder->SetBorderImage(&Style.WellBrush);
			StyleCampNoticeText->SetText(FText::FromString(TEXT("Visit the Sunreach Camp loom to change build, face, hair, markings, or cloth dye. Helmet visibility toggles anywhere.")));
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
			FooterHintText->SetText(FText::FromString(TEXT("Arrows / WASD Select  \u00B7  Enter or Double-Click Open")));
			break;
		case ECalProfileStep::Create:
			FooterHintText->SetText(FText::FromString(TEXT("\u2191\u2193 Trait  \u00B7  \u2190\u2192 Change  \u00B7  N Name  \u00B7  A/D Turn  \u00B7  Enter Create")));
			break;
		case ECalProfileStep::Ready:
			FooterHintText->SetText(FText::FromString(TEXT("A/D or Drag Inspect  \u00B7  Enter World  \u00B7  Esc Slots")));
			break;
		case ECalProfileStep::Failed:
			FooterHintText->SetText(FText::FromString(TEXT("Enter Retry  \u00B7  Esc Change Slot")));
			break;
		case ECalProfileStep::Playing:
			if (State.ActiveTab == CalyxProfileUI::ESheetTab::Gear && State.SocketMode == CalyxProfileUI::ESocketActionMode::PickChoice)
			{
				FooterHintText->SetText(FText::FromString(TEXT("\u2191\u2193 Choose Destination  \u00B7  Enter Review  \u00B7  Esc / R Cancel")));
			}
			else if (State.ActiveTab == CalyxProfileUI::ESheetTab::Gear && State.SocketMode != CalyxProfileUI::ESocketActionMode::None)
			{
				FooterHintText->SetText(FText::FromString(TEXT("Enter Confirm Socket Change  \u00B7  Esc / R Cancel")));
			}
			else if (State.ActiveTab == CalyxProfileUI::ESheetTab::Armory)
			{
				FooterHintText->SetText(FText::FromString(TEXT("Tab Switch  \u00B7  1/2 or \u2190\u2192 Slot  \u00B7  \u2191\u2193 Weapon  \u00B7  Enter Equip  \u00B7  R Revert  \u00B7  Esc Close")));
			}
			else
			{
				FooterHintText->SetText(FText::FromString(State.ActiveTab == CalyxProfileUI::ESheetTab::Gear
					? TEXT("Tab Switch  \u00B7  Arrows Inspect  \u00B7  Enter Action  \u00B7  U Sockets  \u00B7  R Revert  \u00B7  Esc Close")
					: TEXT("Tab Switch  \u00B7  \u2191\u2193\u2190\u2192 Style  \u00B7  H Helmet  \u00B7  Esc Close")));
			}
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
			SignOutBtnText->SetText(FText::FromString(State.bSignOutConfirm ? TEXT("CONFIRM  [F8]") : TEXT("SIGN OUT  [F8]")));
			SignOutBtnText->SetColorAndOpacity(State.bSignOutConfirm ? P.EmberBright : P.IvorySoft);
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
	float DrawerWidthCached = CalyxProfileUI::DefaultDrawerWidth;
	float DrawerMaxHeightCached = 960.0f;
	float ReadyXpFrac = 0.0f;
	float GearXpFrac = 0.0f;
	bool bSuppressNameEvent = false;
	int32 PrimaryBtnAction = 0;   // 1=ConfirmEquip, 2=ConfirmUnequip, 3=UseSalve, 4=OpenArmory
	int32 SecondaryBtnAction = 0; // 1=CancelPreview, 2=PreviewUnequip, 3=OpenArmory
	bool bInspOpenArmorySecondary = false;
	ECalyxWeapon InspOpenArmoryWeapon = ECalyxWeapon::Spear;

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
	TSharedPtr<SButton> TabArmoryBtn;
	TSharedPtr<STextBlock> TabArmoryText;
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
	TSharedPtr<SButton> ChooseSettingsBtn;
	TSharedPtr<SButton> ChooseExitCancelBtn;
	TSharedPtr<SButton> ChooseExitBtn;
	TSharedPtr<STextBlock> ChooseExitText;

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
	TSharedPtr<SBox> ReadyXpTrackBox;
	TSharedPtr<SBox> ReadyXpFillBox;
	TSharedPtr<STextBlock> ReadyXpDetailText;
	TSharedPtr<STextBlock> ReadyWeaponsText;
	TArray<TSharedPtr<STextBlock>> ReadyArmorTexts;
	TSharedPtr<STextBlock> ReadyStatsText;
	TSharedPtr<SButton> ReadyEnterBtn;
	TSharedPtr<SButton> ReadyChangeSlotBtn;

	// Playing Gear & Pack
	TSharedPtr<SVerticalBox> PlayingGearPanel;
	TSharedPtr<STextBlock> GearNameText;
	TSharedPtr<STextBlock> GearLevelText;
	TSharedPtr<STextBlock> GearCurrencyText;
	TSharedPtr<SBox> GearXpTrackBox;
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
	TSharedPtr<STextBlock> SocketSectionHeaderText;
	TArray<TSharedPtr<SButton>> SocketActionBtns;
	TArray<TSharedPtr<STextBlock>> SocketActionTexts;
	TSharedPtr<SBorder> SocketConfirmBorder;
	TSharedPtr<STextBlock> SocketConfirmTitleText;
	TSharedPtr<STextBlock> SocketConfirmDetailText;
	TSharedPtr<STextBlock> SocketConfirmDeltaText;
	TSharedPtr<SButton> SocketConfirmBtn;
	TSharedPtr<STextBlock> SocketConfirmBtnText;
	TSharedPtr<SButton> SocketCancelBtn;
	TSharedPtr<STextBlock> GearStatsTitle;
	TSharedPtr<STextBlock> GearStatsPrimaryText;
	TSharedPtr<STextBlock> GearStatsSecondaryText;

	// Playing Camp Armory
	TSharedPtr<SVerticalBox> PlayingArmoryPanel;
	TSharedPtr<SBorder> ArmoryCampNoticeBorder;
	TSharedPtr<STextBlock> ArmoryCampNoticeText;
	TSharedPtr<STextBlock> ArmoryTargetHeaderText;
	TSharedPtr<STextBlock> ArmoryBagCountText;
	FArmorySlotCard ArmorySlotCards[2];
	TArray<FArmoryWeaponRow> ArmoryWeaponRows;
	TSharedPtr<SBorder> ArmoryDetailBorder;
	TSharedPtr<STextBlock> ArmoryDetailNameText;
	TSharedPtr<SBorder> ArmoryDetailBadgeBorder;
	TSharedPtr<STextBlock> ArmoryDetailBadgeText;
	TSharedPtr<STextBlock> ArmoryDetailMetaText;
	TSharedPtr<STextBlock> ArmoryDetailMasteryText;
	TSharedPtr<STextBlock> ArmoryDetailControlsText;
	TSharedPtr<STextBlock> ArmorySkillNameTexts[CalyxWeapons::SkillSlotCount];
	TSharedPtr<STextBlock> ArmorySkillDescTexts[CalyxWeapons::SkillSlotCount];
	TSharedPtr<SBorder> ArmoryActionBadgeBorder;
	TSharedPtr<STextBlock> ArmoryActionBadgeText;
	TSharedPtr<STextBlock> ArmoryConsequenceText;
	TSharedPtr<STextBlock> ArmoryStatDeltaText;
	TSharedPtr<SButton> ArmoryCommitBtn;
	TSharedPtr<STextBlock> ArmoryCommitText;
	TSharedPtr<SButton> ArmoryRevertBtn;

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
	UpdateResponsiveMetrics(PC);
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

float FCalyxProfilePanel::FImpl::GetUserUiScale(const ACalyxController& PC) const
{
	return FMath::Clamp(CalyxPrefs::Get(PC.GetWorld()).Scale, 0.75f, 1.50f);
}

void FCalyxProfilePanel::FImpl::UpdateResponsiveMetrics(const ACalyxController& PC)
{
	if (!OverlayWidget.IsValid()) return;
	const UWorld* World = PC.GetWorld();
	const UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	if (!Viewport)
	{
		OverlayWidget->UpdateLayoutMetrics(1.0f, CalyxProfileUI::DefaultDrawerWidth, 960.0f);
		return;
	}

	FVector2D Size = FVector2D::ZeroVector;
	Viewport->GetViewportSize(Size);
	if (Size.X <= 1.0 || Size.Y <= 1.0)
	{
		OverlayWidget->UpdateLayoutMetrics(1.0f, CalyxProfileUI::DefaultDrawerWidth, 960.0f);
		return;
	}

	// Clean responsive scaling across 960x540, 1280x720, 1600x900, 1080p, 1440p + custom UI scale preference.
	const float BaseScale = FMath::Clamp(FMath::Min(float(Size.Y) / 1080.0f, float(Size.X) / 1920.0f), 0.54f, 1.38f);
	const float RespScale = FMath::Lerp(BaseScale, 1.0f, 0.16f);
	const float FinalScale = FMath::Clamp(RespScale * GetUserUiScale(PC), 0.54f, 1.80f);

	const float LogicalW = float(Size.X) / FinalScale;
	const float LogicalH = float(Size.Y) / FinalScale;

	// Target right drawer at ~35-39% of viewport width while preserving a generous 3D Seeker stage (>=58% width).
	const float TargetDrawerW = FMath::Clamp(LogicalW * 0.37f, 560.0f, 680.0f);
	CurrentDrawerWidth = FMath::Clamp(FMath::Min(TargetDrawerW, LogicalW * 0.42f), 480.0f, 680.0f);
	CurrentDrawerMaxHeight = FMath::Max(320.0f, LogicalH - 36.0f);

	// Slate already scales viewport content. Apply our chosen physical scale exactly once.
	const float EngineScale = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(int32(Size.X), int32(Size.Y)));
	CurrentViewportScale = FinalScale;
	OverlayWidget->UpdateLayoutMetrics(FinalScale / FMath::Max(EngineScale, 0.1f), CurrentDrawerWidth, CurrentDrawerMaxHeight);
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

void FCalyxProfilePanel::FImpl::ResetSocketFlow()
{
	SocketMode = CalyxProfileUI::ESocketActionMode::None;
	SocketChoiceIndex = 0;
	PendingSocketHostId.Invalidate();
	PendingSocketCoilId.Invalidate();
	PendingUnsocketIndex = INDEX_NONE;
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
	ResetSocketFlow();
}

void FCalyxProfilePanel::FImpl::FinishSubmittedActionIfReady(UCalyxProfileComponent* Profile)
{
	if (!Profile) return;
	if (!Profile->Busy())
	{
		bActionSubmitted = false;
		ClearDraftAndEndPreview(Profile);
		DraftStyle = Profile->Progress().Look;
		LastObservedRevision = Profile->Progress().Revision;
	}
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

void FCalyxProfilePanel::FImpl::ApplyArmoryDraftPreview(UCalyxProfileComponent* Profile)
{
	if (!Profile || !Profile->Playing() || !Profile->AtCamp() || !CalyxRoster::Valid(ArmoryFocusedWeapon))
	{
		if (DraftKind == CalyxProfileUI::EDraftKind::ArmoryWeapon) ClearDraftAndEndPreview(Profile);
		return;
	}
	const FCalProgress& Saved = Profile->Progress();
	if (CalyxGear::WeaponAt(Saved, bArmoryTargetSecondary) == ArmoryFocusedWeapon)
	{
		if (DraftKind == CalyxProfileUI::EDraftKind::ArmoryWeapon) ClearDraftAndEndPreview(Profile);
		return;
	}
	FCalProgress Candidate = Saved;
	FString Err;
	if (!CalyxGear::SetWeapon(Candidate, ArmoryFocusedWeapon, bArmoryTargetSecondary, Err))
	{
		if (DraftKind == CalyxProfileUI::EDraftKind::ArmoryWeapon) ClearDraftAndEndPreview(Profile);
		return;
	}
	FCalOutfit Outfit = CalyxGear::Outfit(Candidate);
	Outfit.bActive = true;
	Profile->Preview(Outfit);
	bPreviewActive = true;
	DraftKind = CalyxProfileUI::EDraftKind::ArmoryWeapon;
}

void FCalyxProfilePanel::FImpl::OpenSheet(ACalyxController& PC, CalyxProfileUI::ESheetTab Tab, bool bFocusBag)
{
	UCalyxProfileComponent* Profile = ResolveProfile(PC);
	if (!Profile || !Profile->Playing()) return;

	bSheetOpen = true;
	ActiveTab = Tab;
	bSignOutConfirm = false;
	bActionSubmitted = false;
	LocalNotice.Reset();
	ClearDraftAndEndPreview(Profile);

	const FCalProgress& Saved = Profile->Progress();
	LastObservedRevision = Saved.Revision;
	DraftStyle = Saved.Look;
	StyleFocusedRow = 0;
	SelectedItemId.Invalidate();
	SelectedEquipSlot = ECalSlot::None;
	KeyboardGridIndex = bFocusBag ? 7 : 0;

	const ACalyxCharacter* C = ResolveCharacter(PC);
	const ECalyxWeapon PrimaryW = CalyxGear::WeaponAt(Saved, false);
	const ECalyxWeapon SecondaryW = CalyxGear::WeaponAt(Saved, true);
	const ECalyxWeapon ActiveW = CalyxProfileUI::ResolveActiveWeapon(C, Saved);
	bArmoryTargetSecondary = (ActiveW == SecondaryW && PrimaryW != SecondaryW);
	ArmoryFocusedWeapon = CalyxGear::WeaponAt(Saved, bArmoryTargetSecondary);

	if (bFocusBag)
	{
		for (const FCalItemRow& Row : Saved.Items)
		{
			if (Row.Equipped == ECalSlot::None && Row.Kind != ECalItem::None)
			{
				SelectedItemId = Row.Id;
				break;
			}
		}
	}

	if (OverlayWidget.IsValid()) OverlayWidget->ScrollToTop();

	OrbitYaw = HeroYaw;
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
	bActionSubmitted = false;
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
	ResetSocketFlow();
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
			// Always show committed look before/after direct Hide Helmet toggle; never leave a stale equip/undress draft.
			ClearDraftAndEndPreview(Profile);
			FCalLook Next = Profile->Progress().Look;
			Next.bHideHelmet = !Next.bHideHelmet;
			bActionSubmitted = true;
			Profile->ServerStyle(Next);
			FinishSubmittedActionIfReady(Profile);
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
	bExitConfirm = false;
	LocalNotice.Reset();
	if (bDoubleClick) OnChooseOpenClicked();
}

void FCalyxProfilePanel::FImpl::OnChooseOpenClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || Profile->Step() != ECalProfileStep::Choose) return;
	bExitConfirm = false;
	LocalNotice.Reset();
	Profile->ServerOpen(FMath::Clamp(SelectedChooseSlot, 1, CalyxProfileUI::SlotCount));
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnChooseSettingsClicked()
{
	ACalyxController* PC = OwnerController.Get();
	if (!PC) return;
	bExitConfirm = false;
	LocalNotice.Reset();
	if (PC->Desktop)
	{
		PC->Desktop->Open();
		MarkInputConsumedThisFrame();
	}
}

void FCalyxProfilePanel::FImpl::OnChooseExitClicked()
{
	const double Now = FPlatformTime::Seconds();
	if (!bExitConfirm || Now > ExitConfirmUntil)
	{
		bExitConfirm = true;
		ExitConfirmUntil = Now + 5.0;
		MarkInputConsumedThisFrame();
		return;
	}
	bExitConfirm = false;
	MarkInputConsumedThisFrame();
	FPlatformMisc::RequestExit(false);
}

void FCalyxProfilePanel::FImpl::OnChooseExitCancelClicked()
{
	bExitConfirm = false;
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
	if (OverlayWidget.IsValid()) OverlayWidget->ScrollToTop();
	if (Profile && NewTab == CalyxProfileUI::ESheetTab::Appearance)
	{
		DraftStyle = Profile->Progress().Look;
	}
	else if (Profile && NewTab == CalyxProfileUI::ESheetTab::Armory)
	{
		ArmoryFocusedWeapon = CalyxGear::WeaponAt(Profile->Progress(), bArmoryTargetSecondary);
	}
}

void FCalyxProfilePanel::FImpl::OnCycleTab(int32 Delta)
{
	constexpr int32 TabCount = 3;
	const int32 Next = (static_cast<int32>(ActiveTab) + Delta + TabCount) % TabCount;
	OnSwitchTab(static_cast<CalyxProfileUI::ESheetTab>(Next));
}

void FCalyxProfilePanel::FImpl::OnOpenArmoryForSlot(bool bSecondary, ECalyxWeapon FocusWeapon)
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || !Profile->Playing()) return;
	ClearDraftAndEndPreview(Profile);
	ActiveTab = CalyxProfileUI::ESheetTab::Armory;
	bSignOutConfirm = false;
	LocalNotice.Reset();
	bArmoryTargetSecondary = bSecondary;
	ArmoryFocusedWeapon = CalyxRoster::Valid(FocusWeapon)
		? FocusWeapon
		: CalyxGear::WeaponAt(Profile->Progress(), bSecondary);
	if (OverlayWidget.IsValid()) OverlayWidget->ScrollToTop();
	ApplyArmoryDraftPreview(Profile);
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnArmorySlotClicked(bool bSecondary)
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	bArmoryTargetSecondary = bSecondary;
	LocalNotice.Reset();
	ApplyArmoryDraftPreview(Profile);
}

void FCalyxProfilePanel::FImpl::OnArmoryWeaponClicked(ECalyxWeapon Weapon)
{
	if (!CalyxRoster::Valid(Weapon)) return;
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	const double Now = FPlatformTime::Seconds();
	const bool bDoubleClick = (LastClickedArmoryWeapon == Weapon && (Now - LastArmoryClickTime) <= 0.45);
	ArmoryFocusedWeapon = Weapon;
	LastClickedArmoryWeapon = Weapon;
	LastArmoryClickTime = Now;
	LocalNotice.Reset();
	ApplyArmoryDraftPreview(Profile);
	if (bDoubleClick && Profile && Profile->AtCamp() && !Profile->Busy()
		&& CalyxGear::WeaponAt(Profile->Progress(), bArmoryTargetSecondary) != Weapon)
	{
		OnArmoryCommitClicked();
	}
}

void FCalyxProfilePanel::FImpl::OnArmoryCommitClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || !Profile->Playing()) return;
	if (!CalyxRoster::Valid(ArmoryFocusedWeapon)) return;

	if (!Profile->AtCamp())
	{
		LocalNotice = TEXT("Visit the Sunreach camp armory to change weapons.");
		bLocalNoticeError = true;
		return;
	}
	if (CalyxGear::WeaponAt(Profile->Progress(), bArmoryTargetSecondary) == ArmoryFocusedWeapon)
	{
		LocalNotice.Reset();
		return;
	}

	FCalProgress Test = Profile->Progress();
	FString Err;
	if (!CalyxGear::SetWeapon(Test, ArmoryFocusedWeapon, bArmoryTargetSecondary, Err))
	{
		LocalNotice = Err.IsEmpty() ? TEXT("Cannot equip that weapon.") : Err;
		bLocalNoticeError = true;
		ClearDraftAndEndPreview(Profile);
		return;
	}

	LocalNotice.Reset();
	bActionSubmitted = true;
	Profile->ServerSetWeaponSlot(ArmoryFocusedWeapon, bArmoryTargetSecondary);
	FinishSubmittedActionIfReady(Profile);
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnArmoryRevertClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	ClearDraftAndEndPreview(Profile);
	if (Profile)
	{
		ArmoryFocusedWeapon = CalyxGear::WeaponAt(Profile->Progress(), bArmoryTargetSecondary);
	}
	LocalNotice.Reset();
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

	static const ECalSlot Order[7] = { ECalSlot::Primary, ECalSlot::Secondary, ECalSlot::Head, ECalSlot::Chest, ECalSlot::Gloves, ECalSlot::Legs, ECalSlot::Back };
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
	bActionSubmitted = true;
	Profile->ServerEquip(SelectedItemId, true);
	FinishSubmittedActionIfReady(Profile);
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
	bActionSubmitted = true;
	Profile->ServerEquip(SelectedItemId, false);
	FinishSubmittedActionIfReady(Profile);
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnCancelPreviewClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	ClearDraftAndEndPreview(Profile);
	LocalNotice.Reset();
}

void FCalyxProfilePanel::FImpl::OnBeginSocketPicker()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || !Profile->Playing()) return;

	const FCalProgress& Saved = Profile->Progress();
	const FCalItemRow* SelRow = SelectedItemId.IsValid() ? CalyxGear::Find(Saved, SelectedItemId) : nullptr;
	if (!SelRow && SelectedEquipSlot != ECalSlot::None)
	{
		SelRow = CalyxGear::Worn(Saved, SelectedEquipSlot);
	}
	if (!SelRow) return;

	const ACalyxCharacter* C = ResolveCharacter(*PC);
	const ECalyxWeapon ActiveWeapon = CalyxProfileUI::ResolveActiveWeapon(C, Saved);
	TArray<CalyxProfileUI::FSocketChoice> Choices;
	CalyxProfileUI::BuildSocketChoices(Saved, *SelRow, ActiveWeapon, Choices);
	if (Choices.Num() == 0)
	{
		LocalNotice = CalyxGear::IsCoil(SelRow->Kind)
			? TEXT("No socketable weapon or chest armor available.")
			: TEXT("No socketed coils or pack coils available for this item.");
		bLocalNoticeError = true;
		return;
	}

	// Default highlight to the first legal destination (fallback to index 0 so user can see why others are blocked).
	int32 FirstLegal = 0;
	for (int32 i = 0; i < Choices.Num(); ++i)
	{
		if (Choices[i].bLegal) { FirstLegal = i; break; }
	}
	LocalNotice.Reset();
	SocketMode = CalyxProfileUI::ESocketActionMode::PickChoice;
	SocketChoiceIndex = FirstLegal;
	PendingSocketHostId.Invalidate();
	PendingSocketCoilId.Invalidate();
	PendingUnsocketIndex = INDEX_NONE;
	if (OverlayWidget.IsValid()) OverlayWidget->ScrollInspectorIntoView(false);
}

void FCalyxProfilePanel::FImpl::OnSocketChoiceClicked(int32 ChoiceIndex)
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || !Profile->Playing()) return;

	const FCalProgress& Saved = Profile->Progress();
	const FCalItemRow* SelRow = SelectedItemId.IsValid() ? CalyxGear::Find(Saved, SelectedItemId) : nullptr;
	if (!SelRow && SelectedEquipSlot != ECalSlot::None)
	{
		SelRow = CalyxGear::Worn(Saved, SelectedEquipSlot);
	}
	if (!SelRow) return;

	const ACalyxCharacter* C = ResolveCharacter(*PC);
	const ECalyxWeapon ActiveWeapon = CalyxProfileUI::ResolveActiveWeapon(C, Saved);
	TArray<CalyxProfileUI::FSocketChoice> Choices;
	CalyxProfileUI::BuildSocketChoices(Saved, *SelRow, ActiveWeapon, Choices);
	if (!Choices.IsValidIndex(ChoiceIndex)) return;

	const CalyxProfileUI::FSocketChoice& Choice = Choices[ChoiceIndex];
	if (!Choice.bLegal)
	{
		LocalNotice = Choice.DeltaOrError;
		bLocalNoticeError = true;
		return;
	}

	// Always arm explicit confirmation (showing exact coil & host item) rather than consuming immediately.
	LocalNotice.Reset();
	SocketChoiceIndex = ChoiceIndex;
	PendingSocketHostId = Choice.HostId;
	PendingSocketCoilId = Choice.CoilId;
	PendingUnsocketIndex = Choice.SocketIndex;
	SocketMode = Choice.bUnsocket
		? CalyxProfileUI::ESocketActionMode::ConfirmUnsocket
		: CalyxProfileUI::ESocketActionMode::ConfirmSocket;
	if (OverlayWidget.IsValid()) OverlayWidget->ScrollInspectorIntoView(true);
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnConfirmSocketFlowClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || !Profile->Playing()) return;

	if (SocketMode == CalyxProfileUI::ESocketActionMode::ConfirmSocket)
	{
		if (!PendingSocketHostId.IsValid() || !PendingSocketCoilId.IsValid())
		{
			ResetSocketFlow();
			return;
		}
		FCalProgress Test = Profile->Progress();
		FString Err;
		if (!CalyxGear::Socket(Test, PendingSocketHostId, PendingSocketCoilId, Err))
		{
			LocalNotice = Err.IsEmpty() ? TEXT("Cannot socket coil.") : Err;
			bLocalNoticeError = true;
			ResetSocketFlow();
			return;
		}
		const FGuid HostId = PendingSocketHostId;
		const FGuid CoilId = PendingSocketCoilId;
		ClearDraftAndEndPreview(Profile);
		LocalNotice.Reset();
		bActionSubmitted = true;
		Profile->ServerSocket(HostId, CoilId);
		FinishSubmittedActionIfReady(Profile);
		MarkInputConsumedThisFrame();
		return;
	}

	if (SocketMode == CalyxProfileUI::ESocketActionMode::ConfirmUnsocket)
	{
		if (!PendingSocketHostId.IsValid() || PendingUnsocketIndex < 0)
		{
			ResetSocketFlow();
			return;
		}
		FCalProgress Test = Profile->Progress();
		FString Err;
		if (!CalyxGear::Unsocket(Test, PendingSocketHostId, PendingUnsocketIndex, Err))
		{
			LocalNotice = Err.IsEmpty() ? TEXT("Cannot remove coil (pack may be full).") : Err;
			bLocalNoticeError = true;
			ResetSocketFlow();
			return;
		}
		const FGuid HostId = PendingSocketHostId;
		const int32 SockIdx = PendingUnsocketIndex;
		ClearDraftAndEndPreview(Profile);
		LocalNotice.Reset();
		bActionSubmitted = true;
		Profile->ServerUnsocket(HostId, SockIdx);
		FinishSubmittedActionIfReady(Profile);
		MarkInputConsumedThisFrame();
	}
}

void FCalyxProfilePanel::FImpl::OnCancelSocketFlowClicked()
{
	ResetSocketFlow();
	LocalNotice.Reset();
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnUseSalveClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || !Profile->Playing()) return;
	LocalNotice.Reset();
	bActionSubmitted = true;
	Profile->ServerUseSalve();
	FinishSubmittedActionIfReady(Profile);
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
	bActionSubmitted = true;
	Profile->ServerStyle(DraftStyle);
	FinishSubmittedActionIfReady(Profile);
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
	const int32 CurRev = Profile.Progress().Revision;

	// Clear any draft & EndPreview whenever a submitted transaction completes (sync or async) OR revision advances.
	const bool bRevisionChanged = (LastObservedRevision >= 0 && CurRev != LastObservedRevision);
	const bool bCommitFinished = (bWasBusy || bActionSubmitted) && !bNowBusy;
	if (Step == ECalProfileStep::Playing && (bCommitFinished || bRevisionChanged))
	{
		bActionSubmitted = false;
		ClearDraftAndEndPreview(&Profile);
		DraftStyle = Profile.Progress().Look;
	}
	if (Step == ECalProfileStep::Playing && bPreviewActive && !Profile.AtCamp()
		&& (DraftKind == CalyxProfileUI::EDraftKind::ArmoryWeapon || DraftKind == CalyxProfileUI::EDraftKind::Style))
	{
		ClearDraftAndEndPreview(&Profile);
	}
	LastObservedRevision = CurRev;
	bWasBusy = bNowBusy;

	const double Now = FPlatformTime::Seconds();
	if (bSignOutConfirm && Now > SignOutConfirmUntil)
	{
		bSignOutConfirm = false;
	}
	if (bExitConfirm && Now > ExitConfirmUntil)
	{
		bExitConfirm = false;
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
	bExitConfirm = false;
	bActionSubmitted = false;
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
			OrbitYaw = HeroYaw;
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
		OrbitYaw = HeroYaw;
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
		LastObservedRevision = Profile.Progress().Revision;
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

	UpdateResponsiveMetrics(PC);
	UCalyxProfileComponent* Profile = ResolveProfile(PC);
	if (!Profile || !Profile->Enabled())
	{
		if (LastStep != ECalProfileStep::Guest)
		{
			LastStep = ECalProfileStep::Guest;
			bSheetOpen = false;
			bPreviewActive = false;
			bActionSubmitted = false;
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

	// Yield cleanly whenever another panel (e.g. Desktop Settings over Choose, or Social in Playing) owns input.
	if (bOtherPanelOpen)
	{
		if (Step == ECalProfileStep::Playing && bSheetOpen) CloseSheet(PC, /*bRestoreCursor=*/false);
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
			if (PC.WasInputKeyJustPressed(EKeys::F10)) { OnChooseSettingsClicked(); return true; }
			if (PC.WasInputKeyJustPressed(EKeys::Escape) && bExitConfirm)
			{
				bExitConfirm = false;
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Left) || PC.WasInputKeyJustPressed(EKeys::A))
			{
				bExitConfirm = false;
				SelectedChooseSlot = SelectedChooseSlot > 1 ? SelectedChooseSlot - 1 : CalyxProfileUI::SlotCount;
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Right) || PC.WasInputKeyJustPressed(EKeys::D))
			{
				bExitConfirm = false;
				SelectedChooseSlot = SelectedChooseSlot < CalyxProfileUI::SlotCount ? SelectedChooseSlot + 1 : 1;
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Up) || PC.WasInputKeyJustPressed(EKeys::W))
			{
				bExitConfirm = false;
				SelectedChooseSlot = (SelectedChooseSlot > CalyxProfileUI::SlotCols)
					? SelectedChooseSlot - CalyxProfileUI::SlotCols
					: SelectedChooseSlot + (CalyxProfileUI::SlotCount - CalyxProfileUI::SlotCols);
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Down) || PC.WasInputKeyJustPressed(EKeys::S))
			{
				bExitConfirm = false;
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
			if (SocketMode != CalyxProfileUI::ESocketActionMode::None) OnCancelSocketFlowClicked();
			else if (bSignOutConfirm) bSignOutConfirm = false;
			else CloseSheet(PC, /*bRestoreCursor=*/true);
			PC.FlushPressedKeys();
			SyncOverlay(PC, *Profile);
			return true;
		}

		if (!bBusy && !bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::F8))
		{
			OnSignOutClicked();
			PC.FlushPressedKeys();
			SyncOverlay(PC, *Profile);
			return true;
		}
		if (!bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::Tab))
		{
			const bool bShiftDown = PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift);
			OnCycleTab(bShiftDown ? -1 : +1);
		}
		else if (!bAltDown && !bCtrlDown && PC.ActionPressed(ECalBind::Character))
		{
			CloseSheet(PC, /*bRestoreCursor=*/true);
			PC.FlushPressedKeys();
			SyncOverlay(PC, *Profile);
			return true;
		}
		else if (!bAltDown && !bCtrlDown && PC.ActionPressed(ECalBind::Inventory))
		{
			if (ActiveTab != CalyxProfileUI::ESheetTab::Gear)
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
		else if (!bAltDown && !bCtrlDown && PC.ActionPressed(ECalBind::Salve))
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
			if (SocketMode != CalyxProfileUI::ESocketActionMode::None) OnCancelSocketFlowClicked();
			else if (ActiveTab == CalyxProfileUI::ESheetTab::Appearance) OnRevertStyleClicked();
			else if (ActiveTab == CalyxProfileUI::ESheetTab::Armory) OnArmoryRevertClicked();
			else OnCancelPreviewClicked();
		}

		const int32 TurnDir = int32(PC.IsInputKeyDown(EKeys::D)) - int32(PC.IsInputKeyDown(EKeys::A));
		if (TurnDir != 0) OrbitYaw = FRotator::NormalizeAxis(OrbitYaw + float(TurnDir) * 110.0f * Dt);

		if (ActiveTab == CalyxProfileUI::ESheetTab::Gear)
		{
			// Explicit Socket / Unsocket picker & confirmation keyboard controls
			if (SocketMode == CalyxProfileUI::ESocketActionMode::ConfirmSocket
				|| SocketMode == CalyxProfileUI::ESocketActionMode::ConfirmUnsocket)
			{
				if (!bBusy && (PC.WasInputKeyJustPressed(EKeys::Enter) || PC.WasInputKeyJustPressed(EKeys::SpaceBar)))
				{
					OnConfirmSocketFlowClicked();
				}
				SyncOverlay(PC, *Profile);
				return true;
			}

			if (SocketMode == CalyxProfileUI::ESocketActionMode::PickChoice)
			{
				const FCalProgress& Saved = Profile->Progress();
				const FCalItemRow* SelRow = SelectedItemId.IsValid() ? CalyxGear::Find(Saved, SelectedItemId) : nullptr;
				if (!SelRow && SelectedEquipSlot != ECalSlot::None) SelRow = CalyxGear::Worn(Saved, SelectedEquipSlot);
				const ACalyxCharacter* CharPtr = ResolveCharacter(PC);
				const ECalyxWeapon ActiveWeapon = CalyxProfileUI::ResolveActiveWeapon(CharPtr, Saved);
				TArray<CalyxProfileUI::FSocketChoice> Choices;
				if (SelRow) CalyxProfileUI::BuildSocketChoices(Saved, *SelRow, ActiveWeapon, Choices);

				if (Choices.Num() == 0)
				{
					ResetSocketFlow();
				}
				else
				{
					if (PC.WasInputKeyJustPressed(EKeys::Up) || PC.WasInputKeyJustPressed(EKeys::Left))
					{
						SocketChoiceIndex = (SocketChoiceIndex + Choices.Num() - 1) % Choices.Num();
					}
					else if (PC.WasInputKeyJustPressed(EKeys::Down) || PC.WasInputKeyJustPressed(EKeys::Right))
					{
						SocketChoiceIndex = (SocketChoiceIndex + 1) % Choices.Num();
					}
					else if (!bBusy && (PC.WasInputKeyJustPressed(EKeys::Enter) || PC.WasInputKeyJustPressed(EKeys::SpaceBar)))
					{
						OnSocketChoiceClicked(FMath::Clamp(SocketChoiceIndex, 0, Choices.Num() - 1));
					}
				}
				SyncOverlay(PC, *Profile);
				return true;
			}

			// Normal Gear & Pack grid keyboard navigation
			if (!bBusy && !bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::U))
			{
				OnBeginSocketPicker();
			}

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
				static const ECalSlot Order[7] = { ECalSlot::Primary, ECalSlot::Secondary, ECalSlot::Head, ECalSlot::Chest, ECalSlot::Gloves, ECalSlot::Legs, ECalSlot::Back };
				if (KeyboardGridIndex < 7) SelectEquippedSlot(Profile, Order[KeyboardGridIndex]);
				else OnBagSlotClicked(KeyboardGridIndex - 7);
			}

			if (!bBusy && (PC.WasInputKeyJustPressed(EKeys::Enter) || PC.WasInputKeyJustPressed(EKeys::SpaceBar)))
			{
				if (const FCalItemRow* Sel = SelectedItemId.IsValid() ? CalyxGear::Find(Profile->Progress(), SelectedItemId) : nullptr)
				{
					ECalyxWeapon SelWeapon = ECalyxWeapon::Spear;
					const bool bIsWeapon = CalyxProfileUI::TryWeaponFromItem(Sel->Kind, SelWeapon);
					if (Sel->Kind == ECalItem::HealingSalve)
					{
						OnUseSalveClicked();
					}
					else if (Sel->Kind == ECalItem::Sunleaf)
					{
						// A material. The inspector says what it is for.
					}
					else if (CalyxGear::IsCoil(Sel->Kind))
					{
						// Never auto-consume a coil: open explicit destination picker & confirm flow.
						OnBeginSocketPicker();
					}
					else if (Sel->Equipped == ECalSlot::None && bIsWeapon)
					{
						// Bagged weapons are equipped via the Sunreach camp armory.
						const FCalProgress& SavedProg = Profile->Progress();
						const ECalyxWeapon PrimaryW = CalyxGear::WeaponAt(SavedProg, false);
						const ECalyxWeapon SecondaryW = CalyxGear::WeaponAt(SavedProg, true);
						const ECalyxWeapon ActiveW = CalyxProfileUI::ResolveActiveWeapon(ResolveCharacter(PC), SavedProg);
						OnOpenArmoryForSlot(ActiveW == SecondaryW && PrimaryW != SecondaryW, SelWeapon);
					}
					else if (Sel->Equipped == ECalSlot::None)
					{
						OnConfirmEquipClicked();
					}
					else if (Sel->Equipped == ECalSlot::Primary || Sel->Equipped == ECalSlot::Secondary)
					{
						// Equipped weapons stay paired; Enter opens explicit coil socket/unsocket picker.
						OnBeginSocketPicker();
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
		else if (ActiveTab == CalyxProfileUI::ESheetTab::Armory)
		{
			if (!bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::One))
			{
				OnArmorySlotClicked(false);
			}
			else if (!bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::Two))
			{
				OnArmorySlotClicked(true);
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Left) || PC.WasInputKeyJustPressed(EKeys::Right))
			{
				OnArmorySlotClicked(!bArmoryTargetSecondary);
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Up))
			{
				const int32 Cur = CalyxRoster::Valid(ArmoryFocusedWeapon) ? static_cast<int32>(ArmoryFocusedWeapon) : 0;
				const ECalyxWeapon Prev = static_cast<ECalyxWeapon>((Cur + CalyxRoster::WeaponCount - 1) % CalyxRoster::WeaponCount);
				ArmoryFocusedWeapon = Prev;
				LocalNotice.Reset();
				ApplyArmoryDraftPreview(Profile);
			}
			else if (PC.WasInputKeyJustPressed(EKeys::Down))
			{
				const int32 Cur = CalyxRoster::Valid(ArmoryFocusedWeapon) ? static_cast<int32>(ArmoryFocusedWeapon) : 0;
				const ECalyxWeapon Next = static_cast<ECalyxWeapon>((Cur + 1) % CalyxRoster::WeaponCount);
				ArmoryFocusedWeapon = Next;
				LocalNotice.Reset();
				ApplyArmoryDraftPreview(Profile);
			}
			else if (!bBusy && (PC.WasInputKeyJustPressed(EKeys::Enter) || PC.WasInputKeyJustPressed(EKeys::SpaceBar)))
			{
				OnArmoryCommitClicked();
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
		if (PC.ActionPressed(ECalBind::Character))
		{
			OpenSheet(PC, CalyxProfileUI::ESheetTab::Gear, /*bFocusBag=*/false);
			SyncOverlay(PC, *Profile);
			return true;
		}
		if (PC.ActionPressed(ECalBind::Inventory))
		{
			OpenSheet(PC, CalyxProfileUI::ESheetTab::Gear, /*bFocusBag=*/true);
			SyncOverlay(PC, *Profile);
			return true;
		}
	}

	SyncOverlay(PC, *Profile);
	return false;
}

// The nearest place that holds the whole shot, seen from Yaw. Sliding the camera without turning it keeps her upright and off centre.
// A point Up above and Ahead beyond her feet, seen from Distance back and Rise up, lies at (Up - Rise) / (Distance + Ahead) on the lens.
// Keeping the top and bottom points inside their edges gives two lines in Distance and Rise. Where they cross is the closest fit. Sideways is the same.
FVector CalyxProfileUI::FPreviewFrame::Place(double Yaw, double Fov) const
{
	const double TanV = FMath::Tan(FMath::DegreesToRadians(Fov * 0.5)) / LensAspect, TanH = TanV * Screen.X / Screen.Y;
	const double L = Left * TanH, R = Right * TanH, U = Top * TanV, D = Bottom * TanV;
	auto Above = [&](double Height, double Out) { return Height * Cos + Out * Sin - U * (Out * Cos - Height * Sin); };
	auto Below = [&](double Height, double Out) { return -(Height * Cos + Out * Sin) - D * (Out * Cos - Height * Sin); };
	constexpr double Brim = 14.0;
	const double Over = FMath::Max(Above(Shot.High, Brim), Above(Shot.High, -Brim));
	const double Under = FMath::Max(Below(Shot.Low, Shot.Toes), Below(Shot.Low, -Shot.Toes));
	const double Nearest = FMath::Min(-Shot.High * Sin, -Shot.Low * Sin); // the end of her that leans toward the lens
	const double Farthest = FMath::Max(-Shot.High * Sin, -Shot.Low * Sin);
	const double ToRight = Shot.Reach - R * (R >= 0.0 ? Nearest : Farthest), ToLeft = Shot.Reach - L * Nearest;
	const double Distance = FMath::Max((Over + Under) / (U + D), (ToRight + ToLeft) / (L + R));
	const double Rise = FMath::Lerp(Over - U * Distance, D * Distance - Under, Shot.Settle);
	const double Aside = (ToRight - R * Distance + L * Distance - ToLeft) * 0.5;

	const FVector Ahead = -FRotator(0.0, Yaw, 0.0).Vector();
	const FVector Look = Ahead * Cos - FVector::UpVector * Sin, Up = Ahead * Sin + FVector::UpVector * Cos;
	return Feet - Look * Distance + Up * Rise + FVector::CrossProduct(FVector::UpVector, Ahead) * Aside; // up cross ahead is right
}

/** True when nothing solid stands between the lens and either side of her, from the lowest thing in the shot to the highest. */
bool CalyxProfileUI::FPreviewFrame::IsClear(const UWorld& World, const AActor& Her, double Yaw, double Fov) const
{
	const FVector Spot = Place(Yaw, Fov);
	const FVector Across = FVector::CrossProduct(FVector::UpVector, -FRotator(0.0, Yaw, 0.0).Vector());
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxProfilePreviewSight), false, &Her);
	const FCollisionResponseParams Scenery = PreviewScenery();
	if (World.SweepTestByChannel(Middle(), Spot, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(PreviewBall), Params, Scenery)) return false;

	// Every point lies inside her own capsule, so a wall she leans on does not count. Boots sit high enough to clear a slope.
	struct FMark { double Up, Out; };
	constexpr FMark Marks[] = { { 0.0, 16.0 }, { 0.35, 34.0 }, { 0.7, 34.0 }, { 1.0, 8.0 } };
	const double Low = FMath::Max(Shot.Low, 0.0) + 14.0, High = Shot.High - 8.0;
	const FCollisionShape Thread = FCollisionShape::MakeSphere(4.0f);
	for (const FMark& Mark : Marks)
	{
		for (const double Side : { -1.0, 1.0 })
		{
			const FVector From = Feet + Across * (Mark.Out * Side) + FVector(0.0, 0.0, FMath::Lerp(Low, High, Mark.Up));
			// Trunks and slim posts let the camera pass, but they still hide her. Hanging cloth stops nothing except the camera.
			for (const ECollisionChannel Channel : { ECC_Visibility, ECC_Camera })
			{
				if (World.SweepTestByChannel(From, Spot, FQuat::Identity, Channel, Thread, Params, Scenery)) return false;
			}
		}
	}
	return true;
}

CalyxProfileUI::FPreviewFrame FCalyxProfilePanel::FImpl::FramePreview(const ACalyxCharacter& C) const
{
	using namespace CalyxProfileUI;
	const double Zoom = FMath::Clamp(double(ZoomCurrent), 0.0, 1.0) * 2.0;
	const int32 First = Zoom < 1.0 ? 0 : 1;
	const bool bBare = C.Profile && C.Profile->Step() == ECalProfileStep::Create;
	const FPreviewShot& A = PreviewShots[bBare ? 1 : 0][First];
	const FPreviewShot& B = PreviewShots[bBare ? 1 : 0][First + 1];
	const double T = Zoom - First;
	FPreviewFrame Out;
	Out.Shot = { FMath::Lerp(A.Low, B.Low, T), FMath::Lerp(A.High, B.High, T), FMath::Lerp(A.Reach, B.Reach, T), FMath::Lerp(A.Toes, B.Toes, T),
		FMath::Lerp(A.Bar, B.Bar, T), FMath::Lerp(A.Settle, B.Settle, T), FMath::Lerp(A.Fov, B.Fov, T), FMath::Lerp(A.Level, B.Level, T) };

	// The drawer's width on this screen: the same physical scale used to lay out the panel.
	Out.Screen = FVector2D(1920.0, 1080.0);
	const UWorld* World = C.GetWorld();
	if (const UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr) Viewport->GetViewportSize(Out.Screen);
	if (Out.Screen.X <= 1.0 || Out.Screen.Y <= 1.0) Out.Screen = FVector2D(1920.0, 1080.0);
	constexpr double DrawerMargin = 24.0;
	const double Covered = FMath::Clamp((CurrentDrawerWidth + DrawerMargin) * CurrentViewportScale / Out.Screen.X, 0.0, 0.6);
	// The camera bar and its margin stand 66 high, and the boots keep a little above that. Small screens give it a larger share.
	constexpr double BarStrip = 74.0;
	const double Under = Out.Shot.Bar * FMath::Clamp(BarStrip * CurrentViewportScale / Out.Screen.Y, 0.07, 0.2);

	Out.Left = 0.95;
	Out.Right = 0.95 - 2.0 * Covered;
	Out.Top = 0.90;
	Out.Bottom = 1.0 - 2.0 * Under;
	Out.Feet = C.GetActorLocation() - FVector(0.0, 0.0, C.GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	Out.Pitch = double(OrbitPitch) - Out.Shot.Level;
	Out.Sin = FMath::Sin(FMath::DegreesToRadians(Out.Pitch));
	Out.Cos = FMath::Cos(FMath::DegreesToRadians(Out.Pitch));
	Out.LensAspect = LensAspect;
	return Out;
}

/**
 * Keeps the camera in the open and the asked angle on her at the same time. The camera goes round her as far as the view stays clear.
 * Where it would meet scenery it stops, and her drawn body turns the rest of the way instead. At the loom, whose bench stands right
 * before her, that puts the camera over the open stair with her front to it. Capsule, server facing and everybody else's view stay as they are.
 */
void FCalyxProfilePanel::FImpl::StagePreview(const ACalyxController& PC)
{
	ACalyxCharacter* C = ResolveCharacter(PC);
	const UWorld* World = C ? C->GetWorld() : nullptr;
	USkeletalMeshComponent* Mesh = World && C->GetCapsuleComponent() && WantsPreviewCamera(ResolveProfile(PC)) ? C->GetMesh() : nullptr;
	if (StageMesh.Get() != Mesh) EndStage();
	if (!Mesh) return;

	const CalyxProfileUI::FPreviewFrame Frame = FramePreview(*C);
	const double Front = C->GetActorRotation().Yaw;
	const bool bOpening = !StageMesh.IsValid();
	if (bOpening)
	{
		StageMesh = Mesh;
		StageMeshRest = Mesh->GetRelativeRotation();
	}
	const double Want = Front + StageTurn + OrbitYaw;
	if (bOpening || FVector::DistSquared(StageFeet, Frame.Feet) > FMath::Square(30.0))
	{
		StageFeet = Frame.Feet;
		StageYaw = Want;
		StageRetry = 0.0;
		bStageClear = false;
	}
	auto Open = [&](double Yaw, double Widen) { return Frame.IsClear(*World, *C, Yaw, Frame.Lens(Widen)); };
	if (bStageClear)
	{
		if (Open(Want, StageWiden)) StageYaw = Want;
		else bStageClear = Open(StageYaw, StageWiden);
	}

	const double Now = FPlatformTime::Seconds();
	if (!bStageClear && Now >= StageRetry)
	{
		StageRetry = Now + 0.5; // the whole round is only walked again this often when she is walled in
		const double Around = StageYaw;
		auto Take = [&](double Yaw, double Widen) { StageYaw = FRotator::NormalizeAxis(Yaw); StageWiden = Widen; bStageClear = true; };
		for (const double Widen : { 0.0, 0.25 })
		{
			if (!bStageClear && Open(Around, Widen)) Take(Around, Widen);
		}
		// Otherwise the way with the most open room on both sides, and the nearest of those. A wider lens holds the same shot from nearer, so it comes last.
		constexpr int32 Ways = 24;
		for (double Widen = 0.0; !bStageClear && Widen <= 1.0; Widen += 0.25)
		{
			bool bOpen[Ways];
			for (int32 I = 0; I < Ways; ++I) bOpen[I] = Open(Around + I * 360.0 / Ways, Widen);
			int32 Best = INDEX_NONE, BestRoom = INDEX_NONE;
			for (int32 Step = 0; Step < Ways; ++Step)
			{
				const int32 I = Step & 1 ? (Step + 1) / 2 : (Ways - Step / 2) % Ways; // 0, 1, -1, 2, -2
				if (!bOpen[I]) continue;
				int32 Room = 0;
				while (Room < 3 && bOpen[(I + Room + 1) % Ways] && bOpen[(I + Ways - Room - 1) % Ways]) ++Room;
				if (Room > BestRoom) { Best = I; BestRoom = Room; }
			}
			if (Best != INDEX_NONE) Take(Around + Best * 360.0 / Ways, Widen);
		}
	}
	if (!bStageClear)
	{
		// Walled in on every side. Keep the asked direction. PreviewCamera stops at the wall.
		StageYaw = Want;
		StageWiden = 1.0;
	}
	StageTurn = FRotator::NormalizeAxis(StageYaw - OrbitYaw - Front);
	Mesh->SetRelativeRotation(StageMeshRest + FRotator(0.0, StageTurn, 0.0));
	LightPortrait(*C, Frame);
}

/**
 * A soft, nearly white light for the close shots of a new Seeker. Her brow shades her eyes wherever the sun is overhead or behind her.
 * Fair skin gives back nine times as much of it as the deepest, under one fixed exposure. So each tone gets what lifts it about as far,
 * and the face keeps its own colour. No material changes. It ends 55 cm behind her face and never reaches the ground,
 * casts no shadow, and stays out of Lumen and the fog. Nobody else's machine ever has it.
 */
void FCalyxProfilePanel::FImpl::LightPortrait(ACalyxCharacter& C, const CalyxProfileUI::FPreviewFrame& Frame)
{
	constexpr double Strengths[] = { 0.35, 0.36, 0.45, 0.55, 0.85, 1.4, 2.2 }; // fairest to deepest, on the sun's scale, which is 7. About 0.6 of it arrives
	const double Strength = Strengths[FMath::Clamp(int32(CreateDraftLook.Tone), 0, int32(UE_ARRAY_COUNT(Strengths)) - 1)];
	constexpr double EyeHeight = 159.0, Away = 95.0, Reach = 150.0, Above = 12.0, Beside = 25.0;
	const bool bCreate = C.Profile && C.Profile->Step() == ECalProfileStep::Create;
	const double Close = bCreate ? FMath::Clamp(double(ZoomCurrent) * 2.0, 0.0, 1.0) : 0.0; // none in Full, all of it from Torso on
	if (Close < 0.01)
	{
		EndPortraitLight();
		return;
	}
	USpotLightComponent* Light = PortraitLight.Get();
	if (!Light)
	{
		Light = NewObject<USpotLightComponent>(&C, NAME_None, RF_Transient);
		Light->ComponentTags.Add(TEXT("Calyx.Portrait"));
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetupAttachment(C.GetRootComponent());
		Light->SetUsingAbsoluteLocation(true);
		Light->SetUsingAbsoluteRotation(true);
		Light->SetUseInverseSquaredFalloff(false); // on the sun's scale, like the workshop's lights
		Light->SetLightFalloffExponent(1.f);
		Light->SetIntensity(0.f);
		Light->SetLightColor(FLinearColor(1.f, 0.95f, 0.89f));
		Light->SetAttenuationRadius(float(Reach));
		Light->SetInnerConeAngle(13.f);
		Light->SetOuterConeAngle(26.f);
		Light->SetSourceRadius(6.f); // small enough to leave a point of light in each eye
		Light->SetSpecularScale(0.8f);
		Light->SetCastShadows(false);
		Light->SetAffectGlobalIllumination(false);
		Light->SetAffectReflection(false);
		Light->SetIndirectLightingIntensity(0.f);
		Light->SetVolumetricScatteringIntensity(0.f);
		Light->RegisterComponent();
		PortraitLight = Light;
	}
	// It keeps to her front and leans towards the camera, so turning her still shows the shape of her face. Beside is the screen's left.
	const double Yaw = StageYaw - OrbitYaw + 45.0 * FMath::Sin(FMath::DegreesToRadians(double(OrbitYaw))) + Beside;
	const FVector Toward = FRotator(Above, Yaw, 0.0).Vector();
	Light->SetWorldLocationAndRotation(Frame.Feet + FVector(0.0, 0.0, EyeHeight) + Toward * Away, (-Toward).Rotation());
	Light->SetIntensity(float(Strength * Close));
}

void FCalyxProfilePanel::FImpl::EndPortraitLight()
{
	if (USpotLightComponent* Light = PortraitLight.Get()) Light->DestroyComponent();
	PortraitLight.Reset();
}

void FCalyxProfilePanel::FImpl::EndStage()
{
	EndPortraitLight();
	if (USkeletalMeshComponent* Mesh = StageMesh.Get()) Mesh->SetRelativeRotation(StageMeshRest);
	StageMesh.Reset();
	StageTurn = StageWiden = 0.0;
	bStageClear = false;
}

bool FCalyxProfilePanel::FImpl::PreviewCamera(FMinimalViewInfo& Camera) const
{
	const ACalyxController* PC = OwnerController.Get();
	if (!PC) return false;
	const UCalyxProfileComponent* Profile = ResolveProfile(*PC);
	if (!WantsPreviewCamera(Profile)) return false;

	const ACalyxCharacter* C = ResolveCharacter(*PC);
	if (!C || !C->GetCapsuleComponent()) return false;

	// FOV is horizontal at the lens's own shape. The engine keeps the vertical angle from that and lets the screen's shape set the width.
	LensAspect = Camera.AspectRatio > 0.1f ? double(Camera.AspectRatio) : 16.0 / 9.0;
	const CalyxProfileUI::FPreviewFrame Frame = FramePreview(*C);
	const bool bStaged = StageMesh.IsValid() && StageMesh.Get() == C->GetMesh();
	const double Yaw = bStaged ? StageYaw : C->GetActorRotation().Yaw + OrbitYaw;
	const double Fov = Frame.Lens(bStaged ? StageWiden : 0.0);
	FVector Spot = Frame.Place(Yaw, Fov);
	const UWorld* World = C->GetWorld();
	if (World && !(bStaged && bStageClear))
	{
		FHitResult Hit;
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxProfilePreviewCam), false, C);
		if (World->SweepSingleByChannel(Hit, Frame.Middle(), Spot, FQuat::Identity, ECC_Camera,
			FCollisionShape::MakeSphere(CalyxProfileUI::PreviewBall), Params, CalyxProfileUI::PreviewScenery())) Spot = Hit.Location;
	}

	Camera.Location = Spot;
	Camera.Rotation = FRotator(-Frame.Pitch, FRotator::NormalizeAxis(Yaw + 180.0), 0.0);
	Camera.FOV = float(Fov);
	Camera.bConstrainAspectRatio = false;
	return true;
}

void FCalyxProfilePanel::FImpl::SyncOverlay(ACalyxController& PC, UCalyxProfileComponent& Profile)
{
	if (!OverlayWidget.IsValid()) return;
	const ACalyxCharacter* C = ResolveCharacter(PC);
	const ECalyxWeapon ActiveWeapon = CalyxProfileUI::ResolveActiveWeapon(C, Profile.Progress());
	OverlayWidget->UpdateAll(*this, Profile, ActiveWeapon);
}

void FCalyxProfilePanel::FImpl::Shutdown()
{
	EndStage();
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
	bActionSubmitted = false;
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
	if (!Impl) return false;
	const bool bUsed = Impl->HandleInput(PC, Dt, bOtherPanelOpen);
	Impl->StagePreview(PC); // after every way out of the input code, so opening and closing both show in this frame
	return bUsed;
}

bool FCalyxProfilePanel::PreviewCamera(FMinimalViewInfo& Camera) const
{
	return Impl ? Impl->PreviewCamera(Camera) : false;
}
