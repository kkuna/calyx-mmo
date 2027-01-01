#include "CalyxProfilePanel.h"

#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxGear.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileTypes.h"
#include "CalyxTypeface.h"
#include "CalyxWeaponData.h"
#include "CalyxWeaponKind.h"
#include "CalyxWorld.h"
#include "HuntClientGroup.h"

#include "CalyxDesktop.h"
#include "Engine/UserInterfaceSettings.h"

#include "Brushes/SlateBoxBrush.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateImageBrush.h"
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
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "Misc/App.h"
#include "Misc/Base64.h"
#include "Misc/CommandLine.h"
#include "Misc/Compression.h"
#include "Misc/Parse.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "TextureResource.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCanvas.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SViewport.h"
#include "Widgets/Text/STextBlock.h"

#include "CalyxProfileIcons.inl"
#include "CalyxProfileArt.inl"

namespace CalyxProfileUI
{
	constexpr int32 OverlayZOrder = 25;
	constexpr int32 SlotCount = 20;
	constexpr int32 SlotCols = 10;
	constexpr int32 BagCols = 6;
	constexpr int32 BagRows = CalyxGear::BagSize / BagCols;
	constexpr int32 FirstPackTile = 7; // after the seven worn slots
	constexpr int32 MaxSocketActions = 8;
	constexpr int32 LookRowCount = 12; // 0=Preset, 1=Build, 2=Face, 3=Tone, 4=Style, 5=Hair, 6=Iris, 7=Freckles, 8=Mark, 9=Pigment, 10=Dye, 11=HideHelmet
	constexpr float DefaultDrawerWidth = 668.0f;
	constexpr float DrawerWashSpill = 360.0f; // how far the velvet feathers past the drawer
	constexpr ECalSlot ArmorSlots[] = { ECalSlot::Head, ECalSlot::Chest, ECalSlot::Gloves, ECalSlot::Legs, ECalSlot::Back };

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

	// Work on gear that cannot be undone asks first.
	enum class EGearConfirm : uint8 { None, Scrap, Retune };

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

	// Ivory lettering on charcoal and oxblood. Gold marks what is chosen, verdigris what is settled, ember what needs care.
	struct FPalette
	{
		FLinearColor Ivory        = SRGB(239, 230, 214);
		FLinearColor IvorySoft    = SRGB(217, 207, 189);
		FLinearColor IvoryMuted   = SRGB(178, 166, 150);
		FLinearColor Gold         = SRGB(240, 207, 134);
		FLinearColor GoldSoft     = SRGB(201, 164, 92);
		FLinearColor Verdigris    = SRGB(143, 191, 174);
		FLinearColor Ember        = SRGB(232, 147, 122);
		FLinearColor Better       = SRGB(126, 217, 120); // a stat that improves, and every rolled bonus
		FLinearColor Worse        = SRGB(242, 122, 104);

		FLinearColor Ink          = SRGB(13, 9, 10);
		FLinearColor Oxblood      = SRGB(116, 32, 36);
		FLinearColor OxbloodLit   = SRGB(146, 44, 46);
		FLinearColor OxbloodDeep  = SRGB(84, 22, 26);
		FLinearColor Rust         = SRGB(112, 50, 32);

		FLinearColor Panel        = SRGB(30, 28, 27);
		FLinearColor Bronze       = SRGB(112, 82, 36);
		FLinearColor BronzeLit    = SRGB(146, 108, 50);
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
		case ECalSlot::Primary:   return TEXT("Slot 1");
		case ECalSlot::Secondary: return TEXT("Slot 2");
		case ECalSlot::Head:      return TEXT("Head");
		case ECalSlot::Chest:     return TEXT("Chest");
		case ECalSlot::Gloves:    return TEXT("Gloves");
		case ECalSlot::Legs:      return TEXT("Legs");
		case ECalSlot::Back:      return TEXT("Back");
		default:                  return TEXT("Item");
		}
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
		// The one in hand first, then the strongest she can use: the same pick the armory makes.
		const FCalItemRow* Best = nullptr;
		for (const FCalItemRow& Row : Saved.Items)
		{
			if (Row.Kind != Kind) continue;
			if (Row.Equipped != ECalSlot::None) return &Row;
			if (CalyxGear::RequiredLevel(Row) <= CalyxGear::Level(Saved.XP) && (!Best || CalyxGear::WeaponPower(Row) > CalyxGear::WeaponPower(*Best))) Best = &Row;
		}
		return Best;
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

	static FString Coils(int32 Count)
	{
		return FString::Printf(TEXT("%d %s"), Count, Count == 1 ? TEXT("coil") : TEXT("coils"));
	}

	static FString CoilCount(int32 Filled, int32 Sockets)
	{
		return FString::Printf(TEXT("%d of %s"), Filled, *Coils(Sockets));
	}

	static FString FormatIntDelta(const TCHAR* Label, int32 Base, int32 Draft)
	{
		const int32 Diff = Draft - Base;
		if (Diff == 0) return FString();
		return FString::Printf(TEXT("%s\u00A0%d\u00A0\u2192\u00A0%d\u00A0(%+d)"), Label, Base, Draft, Diff);
	}

	static FString FormatPctDelta(const TCHAR* Label, float Base, float Draft)
	{
		const int32 BasePct = FMath::RoundToInt(Base * 100.0f);
		const int32 DraftPct = FMath::RoundToInt(Draft * 100.0f);
		const int32 Diff = DraftPct - BasePct;
		if (Diff == 0) return FString();
		return FString::Printf(TEXT("%s\u00A0%d%%\u00A0\u2192\u00A0%d%%"), Label, BasePct, DraftPct);
	}

	static FString BuildStatComparisonSummary(const FCalGearStats& Saved, const FCalGearStats& Draft)
	{
		TArray<FString> Parts;
		auto Add = [&Parts](FString S) { if (!S.IsEmpty()) Parts.Add(MoveTemp(S)); };
		Add(FormatIntDelta(TEXT("Armor"), Saved.Armor, Draft.Armor));
		Add(FormatIntDelta(TEXT("Power"), Saved.Power, Draft.Power));
		Add(FormatPctDelta(TEXT("Damage"), Saved.HitScale, Draft.HitScale));
		Add(FormatPctDelta(TEXT("Weakpoint"), Saved.WeakScale, Draft.WeakScale));
		Add(FormatPctDelta(TEXT("Part tear"), Saved.TearScale, Draft.TearScale));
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
			TEXT("Armor %d  \u00B7  Power %d  \u00B7  Taken %d%%  \u00B7  Weakpoint %d%%  \u00B7  Part tear %d%%  \u00B7  Cooldown %d%%"),
			S.Armor,
			S.Power,
			FMath::RoundToInt(S.DamageTaken * 100.0f),
			FMath::RoundToInt(S.WeakScale * 100.0f),
			FMath::RoundToInt(S.TearScale * 100.0f),
			FMath::RoundToInt(S.CooldownScale * 100.0f));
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
			Skills.Add(FString::Printf(TEXT("%d %s%s"), Slot + 1, Name, bUnlocked ? TEXT("") : TEXT(" (locked)")));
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
				const TCHAR* Where = (Host.Equipped != ECalSlot::None) ? TEXT("equipped") : TEXT("in pack");

				FSocketChoice C;
				C.bUnsocket = false;
				C.bLegal = bCanSock;
				C.HostId = Host.Id;
				C.CoilId = SelRow.Id;
				C.CoilKind = SelRow.Kind;
				C.ProjectedStats = Proj;
				C.DeltaOrError = Delta;
				C.Label = FString::Printf(TEXT("Fit into %s (%s)  \u00B7  %s"), *CalyxGear::Title(Host), Where, *Delta);
				C.ConfirmTitle = TEXT("Fit this coil?");
				C.ConfirmDetail = FString::Printf(TEXT("%s  \u2192  %s (%s)"), CoilName, *CalyxGear::Title(Host), Where);
				OutChoices.Add(MoveTemp(C));
			}
			return;
		}

		if (SelInfo.Sockets <= 0) return;

		const FString HostName = CalyxGear::Title(SelRow);
		const TCHAR* HostWhere = (SelRow.Equipped != ECalSlot::None) ? TEXT("equipped") : TEXT("in pack");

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
			C.Label = FString::Printf(TEXT("Remove %s from socket %d  \u00B7  %s"), CoilName, SockIdx + 1, *Delta);
			C.ConfirmTitle = TEXT("Remove this coil?");
			C.ConfirmDetail = FString::Printf(TEXT("%s, socket %d of %s (%s), goes back to your pack."), CoilName, SockIdx + 1, *HostName, HostWhere);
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
				C.Label = FString::Printf(TEXT("Fit %s  \u00B7  %s"), CoilName, *Delta);
				C.ConfirmTitle = TEXT("Fit this coil?");
				C.ConfirmDetail = FString::Printf(TEXT("%s  \u2192  %s (%s)"), CoilName, *HostName, HostWhere);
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
		bool bNoticeGood = false;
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
		int32 HoverTile = INDEX_NONE;
		EGearConfirm Confirm = EGearConfirm::None;
		ECalAffix HeldStat = ECalAffix::None;
		bool bAtForge = false;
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

		bool operator==(const FUiSyncKey&) const = default;
	};

	struct FProfileStyle
	{
		FPalette Colors;
		FProfileArt Art;

		FSlateNoResource NoBrush;
		FSlateBrush Wordmark, Bud, CrestLarge, CrestSmall;
		FSlateBrush VelvetLeft, VelvetRight, SlateRight, ShadeTop, ShadeBottom;
		FSlateBrush Rule;
		FSlateBrush Plate, PlateDraft;
		FSlateBrush FocusStreak, InfoStreak, ErrorStreak;
		FSlateBrush Icons[int32(EArt::Count)];
		FSlateRoundedBoxBrush SwatchFill, SwatchRing;
		FSlateColorBrush BarTrack, BarFill;

		// Item tiles and cards
		FSlateBrush ItemPictures[int32(ECalItem::Count)];
		FSlateBrush Shards, Salvage;
		FSlateBrush TileBase, TileShine, TileEmptyFrame, TileRing, TileTryRing, PackTray, StatPlate;
		FSlateBrush TileFrame[int32(ECalRarity::Count)], TipFrame[int32(ECalRarity::Count)];

		FButtonStyle PrimaryButton, QuietButton, AccentButton, DangerButton;
		FButtonStyle MenuButton, MenuChosenButton;
		FButtonStyle NumeralButton, NumeralChosenButton;
		FButtonStyle TabButton, TabChosenButton;
		FButtonStyle CellButton, CellFilledButton, CellChosenButton, CellDraftButton;
		FButtonStyle StepButton, SwatchButton;
		FButtonStyle SheetButton, SheetPrimaryButton, SheetDangerButton;

		FEditableTextBoxStyle InputStyle;
		FScrollBoxStyle ScrollBoxStyle;
		FScrollBarStyle ScrollBarStyle;

		// Small-cap titles and a plain reading face.
		FSlateFontInfo FontDisplay = CalyxTypeface::Title(30.0f);
		FSlateFontInfo FontHeading = CalyxTypeface::Title(25.0f);
		FSlateFontInfo FontPrimary = CalyxTypeface::Title(21.0f);
		FSlateFontInfo FontName    = CalyxTypeface::Title(18.5f);
		FSlateFontInfo FontSection = CalyxTypeface::Title(15.5f);
		FSlateFontInfo FontNumeral = CalyxTypeface::Title(14.5f);
		FSlateFontInfo FontBody      = CalyxTypeface::Body(13.0f);
		FSlateFontInfo FontBodyBold  = CalyxTypeface::Body(13.0f, true);
		FSlateFontInfo FontSmall     = CalyxTypeface::Body(12.0f);
		FSlateFontInfo FontSmallBold = CalyxTypeface::Body(12.0f, true);
		FSlateFontInfo FontMicro     = CalyxTypeface::Body(11.0f);
		FSlateFontInfo FontTile      = CalyxTypeface::Body(13.0f, true); // outlined, because it stands on a picture
		FSlateFontInfo FontTileLabel = CalyxTypeface::Body(11.0f);
		FSlateFontInfo FontItemLevel = CalyxTypeface::Body(30.0f, true);

		FProfileStyle()
			: SwatchFill(FLinearColor::White, 8.0f, WithAlpha(Colors.Ivory, 0.34f), 1.0f)
			, SwatchRing(FLinearColor::Transparent, 12.0f, Colors.Gold, 2.0f)
			, BarTrack(WithAlpha(Colors.Ivory, 0.16f))
			, BarFill(Colors.Gold)
		{
			Wordmark = Art.Picture(EArt::Wordmark, FVector2f(540.0f, 117.0f), Colors.Ivory);
			Bud = Art.Picture(EArt::Bud, FVector2f(540.0f, 117.0f), Colors.Gold);
			CrestLarge = Art.Picture(EArt::Crest, FVector2f(58.0f, 58.0f), Colors.Gold);
			CrestSmall = Art.Picture(EArt::Crest, FVector2f(44.0f, 44.0f), Colors.Gold);
			VelvetLeft = Art.Picture(EArt::Velvet, FVector2f(256.0f, 256.0f));
			VelvetRight = VelvetLeft;
			VelvetRight.Mirroring = ESlateBrushMirrorType::Horizontal;
			SlateRight = Art.Picture(EArt::Slate, FVector2f(256.0f, 256.0f));
			SlateRight.Mirroring = ESlateBrushMirrorType::Horizontal;
			ShadeTop = Art.Picture(EArt::Shade, FVector2f(4.0f, 64.0f), WithAlpha(Colors.Ink, 0.66f));
			ShadeBottom = Art.Picture(EArt::Shade, FVector2f(4.0f, 64.0f), WithAlpha(Colors.Ink, 0.84f));
			ShadeBottom.Mirroring = ESlateBrushMirrorType::Vertical;
			Rule = Art.Picture(EArt::Rule, FVector2f(256.0f, 1.0f));
			for (int32 i = 0; i < int32(EArt::Count); ++i) Icons[i] = Art.Picture(EArt(i), FVector2f(32.0f, 32.0f));

			// A hair under one half: the sliced centre needs a texel of its own.
			const FMargin Soft(23.0f / 48.0f);
			const FMargin Band(0.0f, 15.0f / 32.0f);
			auto Solid = [&](const FLinearColor& Color, float Alpha) { return Art.Slice(EArt::Plate, Soft, WithAlpha(Color, Alpha)); };
			auto Lit = [&](const FLinearColor& Color, float Alpha) { return Art.Slice(EArt::Lit, Soft, WithAlpha(Color, Alpha)); };
			auto Streak = [&](const FLinearColor& Color, float Alpha) { return Art.Slice(EArt::Streak, Band, WithAlpha(Color, Alpha)); };

			Plate = Solid(Colors.Ink, 0.52f);
			PlateDraft = FSlateRoundedBoxBrush(WithAlpha(Colors.Panel, 0.94f), 6.0f, WithAlpha(Colors.Gold, 0.55f), 1.0f);
			FocusStreak = Streak(Colors.Gold, 1.0f);
			InfoStreak = Streak(Colors.Verdigris, 0.8f);
			ErrorStreak = Streak(Colors.Ember, 1.0f);

			auto MakeButton = [](const FSlateBrush& Normal, const FSlateBrush& Hovered, const FSlateBrush& Disabled, const FMargin& Pad)
			{
				FButtonStyle Button;
				Button.SetNormal(Normal).SetHovered(Hovered).SetPressed(Hovered).SetDisabled(Disabled);
				Button.SetNormalPadding(Pad).SetPressedPadding(FMargin(Pad.Left, Pad.Top + 1.0f, Pad.Right, FMath::Max(0.0f, Pad.Bottom - 1.0f)));
				return Button;
			};
			const FMargin ActionPad(22.0f, 12.0f), QuietPad(14.0f, 8.0f), CellPad(9.0f, 7.0f);
			const FSlateBrush Glow = Solid(Colors.Ivory, 0.13f);

			PrimaryButton = MakeButton(Solid(Colors.Oxblood, 0.94f), Solid(Colors.OxbloodLit, 0.98f), Solid(Colors.Ink, 0.46f), ActionPad);
			PrimaryButton.SetPressed(Solid(Colors.OxbloodDeep, 0.98f));
			DangerButton = MakeButton(Solid(Colors.Rust, 0.82f), Solid(Colors.Rust, 1.0f), Solid(Colors.Ink, 0.46f), ActionPad);
			QuietButton = MakeButton(NoBrush, Glow, NoBrush, QuietPad);
			AccentButton = MakeButton(Lit(Colors.Gold, 0.72f), Lit(Colors.Gold, 1.0f), NoBrush, QuietPad);
			MenuButton = MakeButton(NoBrush, Streak(Colors.Ivory, 0.6f), NoBrush, FMargin(16.0f, 0.0f));
			MenuChosenButton = MakeButton(Streak(Colors.Gold, 0.8f), Streak(Colors.Gold, 1.0f), Streak(Colors.Ivory, 0.3f), FMargin(16.0f, 0.0f));
			NumeralButton = MakeButton(NoBrush, Lit(Colors.Ivory, 0.5f), NoBrush, FMargin(0.0f));
			NumeralChosenButton = MakeButton(Lit(Colors.Gold, 0.9f), Lit(Colors.Gold, 1.0f), Lit(Colors.Ivory, 0.3f), FMargin(0.0f));
			TabButton = MakeButton(NoBrush, Glow, NoBrush, FMargin(14.0f, 8.0f));
			TabChosenButton = MakeButton(Lit(Colors.Gold, 0.9f), Lit(Colors.Gold, 1.0f), NoBrush, FMargin(14.0f, 8.0f));
			CellButton = MakeButton(Solid(Colors.Ink, 0.24f), Solid(Colors.Ivory, 0.1f), Solid(Colors.Ink, 0.2f), CellPad);
			CellFilledButton = MakeButton(Solid(Colors.Ink, 0.58f), Glow, Solid(Colors.Ink, 0.3f), CellPad);
			CellChosenButton = MakeButton(Lit(Colors.Gold, 0.9f), Lit(Colors.Gold, 1.0f), Lit(Colors.Ivory, 0.3f), CellPad);
			CellDraftButton = MakeButton(Lit(Colors.Gold, 1.0f), Lit(Colors.Gold, 1.0f), Solid(Colors.Ink, 0.3f), CellPad);
			StepButton = MakeButton(NoBrush, Solid(Colors.Gold, 0.28f), NoBrush, FMargin(5.0f, 4.0f));
			SwatchButton = MakeButton(NoBrush, Solid(Colors.Ivory, 0.3f), NoBrush, FMargin(0.0f));

			auto Boxed = [](const FLinearColor& Fill, const FLinearColor& Line, float Round, float Weight = 1.0f) { return FSlateRoundedBoxBrush(Fill, Round, Line, Weight); };
			const FMargin SheetPad(14.0f, 8.0f);
			const FSlateBrush Spent = Boxed(WithAlpha(Colors.Panel, 0.5f), WithAlpha(Colors.Ivory, 0.08f), 5.0f);
			SheetButton = MakeButton(Boxed(WithAlpha(Colors.Panel, 0.95f), WithAlpha(Colors.Ivory, 0.24f), 5.0f), Boxed(SRGB(52, 48, 45), WithAlpha(Colors.Gold, 0.8f), 5.0f), Spent, SheetPad);
			SheetPrimaryButton = MakeButton(Boxed(Colors.Bronze, WithAlpha(Colors.Gold, 0.75f), 5.0f), Boxed(Colors.BronzeLit, Colors.Gold, 5.0f), Spent, SheetPad);
			SheetDangerButton = MakeButton(Boxed(Colors.Rust, WithAlpha(Colors.Ember, 0.7f), 5.0f), Boxed(SRGB(140, 64, 42), Colors.Ember, 5.0f), Spent, SheetPad);

			for (int32 i = 1; i < int32(ECalItem::Count); ++i) ItemPictures[i] = Art.Portrait(ECalItem(i), FVector2f(64.0f, 64.0f));
			Shards = Art.ShardPicture(FVector2f(24.0f, 24.0f));
			Salvage = Art.SalvagePicture(FVector2f(24.0f, 24.0f));
			constexpr float Round = 7.0f;
			TileBase = Boxed(SRGB(19, 19, 21, 0.93f), FLinearColor::Transparent, Round, 0.0f);
			TileShine = Boxed(WithAlpha(Colors.Ivory, 0.1f), WithAlpha(Colors.Ivory, 0.5f), Round);
			TileEmptyFrame = Boxed(FLinearColor::Transparent, WithAlpha(Colors.Ivory, 0.17f), Round, 1.5f);
			TileRing = Boxed(FLinearColor::Transparent, Colors.Ivory, Round + 3.0f, 2.0f);
			TileTryRing = Boxed(FLinearColor::Transparent, Colors.Gold, Round + 3.0f, 2.5f);
			PackTray = Boxed(SRGB(9, 9, 10, 0.62f), WithAlpha(Colors.Ivory, 0.09f), 10.0f);
			StatPlate = Solid(SRGB(11, 11, 13), 0.72f);
			for (int32 i = 0; i < int32(ECalRarity::Count); ++i)
			{
				const FLinearColor Tint = CalyxGear::QualityColor(ECalRarity(i));
				TileFrame[i] = Boxed(FLinearColor::Transparent, WithAlpha(Tint, i == 0 ? 0.5f : 1.0f), Round, 2.0f);
				TipFrame[i] = Boxed(SRGB(16, 16, 18, 0.975f), WithAlpha(Tint, i == 0 ? 0.45f : 0.8f), 8.0f, 1.5f);
			}
			FontTile.OutlineSettings = FFontOutlineSettings(2, SRGB(8, 8, 9));
			FontTileLabel.OutlineSettings = FFontOutlineSettings(1, SRGB(8, 8, 9));

			FTextBlockStyle InputText = FTextBlockStyle::GetDefault();
			InputText
				.SetFont(CalyxTypeface::Title(20.0f))
				.SetColorAndOpacity(Colors.Ivory)
				.SetSelectedBackgroundColor(Colors.Oxblood);

			InputStyle = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
			InputStyle
				.SetBackgroundImageNormal(Lit(Colors.GoldSoft, 0.6f))
				.SetBackgroundImageHovered(Lit(Colors.Gold, 0.72f))
				.SetBackgroundImageFocused(Lit(Colors.Gold, 1.0f))
				.SetBackgroundImageReadOnly(Lit(Colors.IvoryMuted, 0.3f))
				.SetBackgroundColor(FLinearColor::White)
				.SetForegroundColor(Colors.Ivory)
				.SetFocusedForegroundColor(Colors.Ivory)
				.SetReadOnlyForegroundColor(Colors.IvoryMuted)
				.SetPadding(FMargin(14.0f, 9.0f))
				.SetTextStyle(InputText);

			ScrollBoxStyle = FScrollBoxStyle::GetDefault();
			ScrollBoxStyle
				.SetTopShadowBrush(NoBrush)
				.SetBottomShadowBrush(NoBrush)
				.SetLeftShadowBrush(NoBrush)
				.SetRightShadowBrush(NoBrush);

			ScrollBarStyle = FScrollBarStyle::GetDefault();
			ScrollBarStyle
				.SetHorizontalBackgroundImage(NoBrush)
				.SetVerticalBackgroundImage(NoBrush)
				.SetVerticalTopSlotImage(NoBrush)
				.SetVerticalBottomSlotImage(NoBrush)
				.SetHorizontalTopSlotImage(NoBrush)
				.SetHorizontalBottomSlotImage(NoBrush)
				.SetNormalThumbImage(FSlateRoundedBoxBrush(WithAlpha(Colors.GoldSoft, 0.5f), 2.0f))
				.SetHoveredThumbImage(FSlateRoundedBoxBrush(WithAlpha(Colors.Gold, 0.8f), 2.0f))
				.SetDraggedThumbImage(FSlateRoundedBoxBrush(Colors.Gold, 2.0f));
		}

		const FSlateBrush* Icon(EArt Which) const { return &Icons[int32(Which)]; }
		const FSlateBrush* Item(ECalItem Which) const { return &ItemPictures[int32(Which)]; }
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
	int32 PackReturn = INDEX_NONE; // the pack cell that Up left, so that Down goes back to it
	int32 HoverTile = INDEX_NONE;  // the same index, under the mouse
	CalyxProfileUI::EGearConfirm Confirm = CalyxProfileUI::EGearConfirm::None;
	ECalAffix HeldStat = ECalAffix::None; // what the retune being asked about leaves alone
	float DollView = 0.0f; // 1 frames her between the slots, 0 uses the whole stage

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
	// Trying on a helmet or a mantle moves the camera to it. It goes back afterwards unless the player has moved it since.
	static constexpr float BackYaw = 165.0f;
	ECalSlot CameraLentTo = ECalSlot::None;
	float YawBeforeLoan = HeroYaw;
	void ReturnCamera();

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
	const FCalItemRow* SelectedRow(const FCalProgress& Saved) const;
	void OpenArmoryFor(UCalyxProfileComponent& Profile, const FCalItemRow& Weapon);
	bool BusyOnSheet() const { return SocketMode != CalyxProfileUI::ESocketActionMode::None || Confirm != CalyxProfileUI::EGearConfirm::None; }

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
	void OnTileClicked(int32 Index);
	void OnTileUsed(int32 Index); // double-click or right-click: wear it, take it off or use it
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
	void OnScrapClicked();
	void OnTemperClicked();
	void OnRetuneClicked();
	void OnRetuneChoiceClicked(bool bNew);
	void OnConfirmWorkClicked();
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

// ------------------------------------------------------------------ Small Slate Builders

namespace CalyxProfileUI
{
	using FOwner = FCalyxProfilePanel::FImpl;

	static TSharedRef<STextBlock> Words(const TCHAR* Value, const FSlateFontInfo& Font, const FLinearColor& Color, bool bWrap = false)
	{
		return SNew(STextBlock).Text(FText::FromString(Value)).Font(Font).ColorAndOpacity(Color).AutoWrapText(bWrap);
	}

	static TSharedRef<STextBlock> Words(TSharedPtr<STextBlock>& Out, const FSlateFontInfo& Font, const FLinearColor& Color, bool bWrap = false)
	{
		return SAssignNew(Out, STextBlock).Font(Font).ColorAndOpacity(Color).AutoWrapText(bWrap);
	}

	static void Say(const TSharedPtr<STextBlock>& Block, const FString& Value, const FLinearColor& Color)
	{
		Block->SetText(FText::FromString(Value));
		Block->SetColorAndOpacity(Color);
	}

	static TSharedRef<SWidget> Picture(const FSlateBrush* Brush, FOptionalSize Width, FOptionalSize Height, const FLinearColor& Tint = FLinearColor::White)
	{
		return SNew(SBox).WidthOverride(Width).HeightOverride(Height).Visibility(EVisibility::HitTestInvisible)
			[ SNew(SImage).Image(Brush).ColorAndOpacity(Tint) ];
	}

	// Every button acts on the presenter and leaves keyboard focus with the game.
	static TSharedRef<SButton> Press(TSharedPtr<SButton>& Out, FOwner* const* Owner, const FButtonStyle& Look, TFunction<void(FOwner&)> Action, const TSharedRef<SWidget>& Content, EVerticalAlignment Align = VAlign_Center)
	{
		return SAssignNew(Out, SButton)
			.ButtonStyle(&Look)
			.IsFocusable(false)
			.VAlign(Align)
			.OnClicked_Lambda([Owner, Action = MoveTemp(Action)]()
			{
				if (Owner && *Owner) Action(**Owner);
				return FReply::Handled();
			})
			[ Content ];
	}

	static TSharedRef<SButton> Press(FOwner* const* Owner, const FButtonStyle& Look, TFunction<void(FOwner&)> Action, const TSharedRef<SWidget>& Content)
	{
		TSharedPtr<SButton> Button;
		return Press(Button, Owner, Look, MoveTemp(Action), Content);
	}

	// An action on the left, its key on the right.
	static TSharedRef<SWidget> WithKey(const TSharedRef<SWidget>& Label, const TCHAR* Key, const FProfileStyle& Style, const FLinearColor& Color)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[ Label ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(14.0f, 0.0f, 0.0f, 0.0f))[ Words(Key, Style.FontSmall, Color) ];
	}

	static TSharedRef<SWidget> Hairline(const FProfileStyle& Style, const FLinearColor& Tint)
	{
		return SNew(SBox).HeightOverride(1.0f).Visibility(EVisibility::HitTestInvisible)
			[ SNew(SImage).Image(&Style.Rule).ColorAndOpacity(Tint) ];
	}

	struct FProgressLine
	{
		SHorizontalBox::FSlot* Done = nullptr;
		SHorizontalBox::FSlot* Left = nullptr;

		TSharedRef<SWidget> Build(const FProfileStyle& Style)
		{
			return SNew(SBox).HeightOverride(3.0f)
			[
				SNew(SBorder).BorderImage(&Style.BarTrack).Padding(0.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().Expose(Done).FillWidth(0.0f)[ SNew(SBorder).BorderImage(&Style.BarFill).Padding(0.0f) ]
					+ SHorizontalBox::Slot().Expose(Left).FillWidth(1.0f)[ SNew(SSpacer) ]
				]
			];
		}

		void Set(float Fraction)
		{
			Done->SetFillWidth(Fraction);
			Left->SetFillWidth(1.0f - Fraction);
		}
	};
}

#include "CalyxProfileSheet.inl"

// ------------------------------------------------------------------ Reusable Look Editor Section

struct FCalyxProfileLookWidgets
{
	struct FTraitRow
	{
		TSharedPtr<SBorder> RowBorder;
		TSharedPtr<STextBlock> LabelText;
		TSharedPtr<STextBlock> ValueText;
		TSharedPtr<STextBlock> CountText;
		TSharedPtr<SButton> PrevBtn;
		TSharedPtr<SButton> NextBtn;
		TArray<TSharedPtr<SButton>> SwatchButtons;
		TArray<TSharedPtr<SBorder>> SwatchRings;
	};

	TSharedPtr<SBorder> PresetRowBorder;
	TArray<TSharedPtr<SButton>> QuickPresetButtons;
	TArray<TSharedPtr<STextBlock>> QuickPresetLabels;
	TSharedPtr<SButton> CyclePresetButton;
	TSharedPtr<STextBlock> PresetLabelText;
	TSharedPtr<STextBlock> PresetNameText;
	TSharedPtr<STextBlock> PresetCountText;
	TArray<FTraitRow> Rows; // 11 rows: indices 1..11 (Build..HideHelmet)
	TSharedPtr<SButton> HideHelmetBtn;
	TSharedPtr<STextBlock> HideHelmetText;

	TSharedRef<SWidget> Build(
		const CalyxProfileUI::FProfileStyle& Style,
		FCalyxProfilePanel::FImpl* const* OwnerSlot,
		bool bCreator)
	{
		using namespace CalyxProfileUI;
		constexpr float LabelWidth = 104.0f, ValueWidth = 100.0f, RowHeight = 38.0f;
		const FMargin RowPad(14.0f, 0.0f, 6.0f, 0.0f);
		const FPalette& P = Style.Colors;
		TSharedRef<SVerticalBox> Root = SNew(SVerticalBox);

		TSharedRef<SHorizontalBox> PresetStrip = SNew(SHorizontalBox);
		QuickPresetButtons.Empty();
		QuickPresetLabels.Empty();
		for (int32 i = 0; i < QuickPresetCount; ++i)
		{
			TSharedPtr<SButton> Btn;
			TSharedPtr<STextBlock> Label;
			PresetStrip->AddSlot()
				.FillWidth(float(FCString::Strlen(KinPresets[i].Name) + 2))
				[
					Press(Btn, OwnerSlot, Style.NumeralButton, [bCreator, i](FOwner& Owner) { Owner.OnLookPresetPick(bCreator, i); },
						SNew(SBox).HeightOverride(34.0f).Padding(FMargin(4.0f, 0.0f))
						[
							SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
							[ Words(Label, Style.FontSmallBold, P.IvorySoft) ]
						])
				];
			Label->SetText(FText::FromString(KinPresets[i].Name));
			QuickPresetButtons.Add(Btn);
			QuickPresetLabels.Add(Label);
		}

		Root->AddSlot().AutoHeight()
			[
				SAssignNew(PresetRowBorder, SBorder)
				.BorderImage(&Style.NoBrush)
				.Padding(RowPad)
				[
					SNew(SBox).HeightOverride(RowHeight).VAlign(VAlign_Center)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[ SNew(SBox).WidthOverride(LabelWidth)[ Words(PresetLabelText, Style.FontSmall, P.IvoryMuted) ] ]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words(PresetNameText, Style.FontBodyBold, P.Ivory) ]
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(FMargin(12.0f, 0.0f))[ Words(PresetCountText, Style.FontSmall, P.IvoryMuted) ]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							Press(CyclePresetButton, OwnerSlot, Style.StepButton, [bCreator](FOwner& Owner) { Owner.OnLookPresetCycle(bCreator); },
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words(TEXT("Next kin"), Style.FontSmallBold, P.Gold) ]
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))[ Picture(Style.Icon(EArt::ChevronRight), 20.0f, 20.0f, P.Gold) ])
						]
					]
				]
			];
		PresetLabelText->SetText(FText::FromString(TEXT("Kin")));
		Root->AddSlot().AutoHeight().Padding(FMargin(4.0f, 0.0f, 0.0f, 6.0f))[ PresetStrip ];

		auto AddTraitRow = [&](int32 RowIndex, const TCHAR* Label, const FSwatchOption* Swatches, int32 SwatchCount)
		{
			FTraitRow Row;
			auto Step = [&](TSharedPtr<SButton>& Out, EArt Chevron, int32 Delta)
			{
				return Press(Out, OwnerSlot, Style.StepButton, [bCreator, RowIndex, Delta](FOwner& Owner) { Owner.OnLookOptionStep(bCreator, RowIndex, Delta); },
					Picture(Style.Icon(Chevron), 20.0f, 20.0f, P.IvorySoft));
			};

			TSharedPtr<SWidget> Choices;
			if (SwatchCount > 0)
			{
				TSharedRef<SHorizontalBox> Strip = SNew(SHorizontalBox);
				for (int32 s = 0; s < SwatchCount; ++s)
				{
					TSharedPtr<SButton> Btn;
					TSharedPtr<SBorder> Ring;
					Strip->AddSlot().AutoWidth()
						[
							Press(Btn, OwnerSlot, Style.SwatchButton, [bCreator, RowIndex, s](FOwner& Owner) { Owner.OnLookOptionDirect(bCreator, RowIndex, uint8(s)); },
								SNew(SBox).WidthOverride(24.0f).HeightOverride(24.0f)
								[
									SAssignNew(Ring, SBorder).BorderImage(&Style.NoBrush).Padding(4.0f)
									[ SNew(SBorder).BorderImage(&Style.SwatchFill).BorderBackgroundColor(FromHex(Swatches[s].Hex)).Padding(0.0f) ]
								])
						];
					Btn->SetToolTipText(FText::FromString(Swatches[s].Name));
					Row.SwatchButtons.Add(Btn);
					Row.SwatchRings.Add(Ring);
				}
				Choices = SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly).HAlign(HAlign_Right)[ Strip ];
			}
			else
			{
				Choices = Words(Row.CountText, Style.FontSmall, P.IvoryMuted);
			}

			Root->AddSlot().AutoHeight()
				[
					SAssignNew(Row.RowBorder, SBorder)
					.BorderImage(&Style.NoBrush)
					.Padding(RowPad)
					[
						SNew(SBox).HeightOverride(RowHeight).VAlign(VAlign_Center)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[ SNew(SBox).WidthOverride(LabelWidth)[ Words(Row.LabelText, Style.FontSmall, P.IvoryMuted) ] ]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[ SNew(SBox).WidthOverride(ValueWidth).Clipping(EWidgetClipping::ClipToBounds)[ Words(Row.ValueText, Style.FontBodyBold, P.Ivory) ] ]
							+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))[ Choices.ToSharedRef() ]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Step(Row.PrevBtn, EArt::ChevronLeft, -1) ]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Step(Row.NextBtn, EArt::ChevronRight, +1) ]
						]
					]
				];
			Row.LabelText->SetText(FText::FromString(Label));
			Rows.Add(MoveTemp(Row));
		};

		Rows.Empty();
		AddTraitRow(1,  TEXT("Build"),     nullptr, 0);
		AddTraitRow(2,  TEXT("Face"),      nullptr, 0);
		AddTraitRow(3,  TEXT("Skin tone"), ToneOptions, UE_ARRAY_COUNT(ToneOptions));
		AddTraitRow(4,  TEXT("Hair"),      nullptr, 0);
		AddTraitRow(5,  TEXT("Hair dye"),  HairOptions, UE_ARRAY_COUNT(HairOptions));
		AddTraitRow(6,  TEXT("Eyes"),      IrisOptions, UE_ARRAY_COUNT(IrisOptions));
		AddTraitRow(7,  TEXT("Freckles"),  nullptr, 0);
		AddTraitRow(8,  TEXT("Marking"),   nullptr, 0);
		AddTraitRow(9,  TEXT("Pigment"),   PigmentOptions, UE_ARRAY_COUNT(PigmentOptions));
		AddTraitRow(10, TEXT("Cloth dye"), DyeOptions, UE_ARRAY_COUNT(DyeOptions));

		// Row 11: helmet visibility works everywhere, not just at camp.
		FTraitRow Helmet;
		Root->AddSlot().AutoHeight()
			[
				SAssignNew(Helmet.RowBorder, SBorder)
				.BorderImage(&Style.NoBrush)
				.Padding(RowPad)
				[
					SNew(SBox).HeightOverride(RowHeight).VAlign(VAlign_Center)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[ SNew(SBox).WidthOverride(LabelWidth)[ Words(Helmet.LabelText, Style.FontSmall, P.IvoryMuted) ] ]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[ SNew(SBox).WidthOverride(ValueWidth)[ Words(Helmet.ValueText, Style.FontBodyBold, P.Ivory) ] ]
						+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
						[
							SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly).HAlign(HAlign_Right)
							[ Words(TEXT("Looks only. H works anywhere"), Style.FontMicro, P.IvoryMuted) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							Press(HideHelmetBtn, OwnerSlot, Style.StepButton, [bCreator](FOwner& Owner) { Owner.OnLookOptionStep(bCreator, 11, 1); },
								SNew(SBox).Padding(FMargin(8.0f, 2.0f))[ Words(HideHelmetText, Style.FontSmallBold, P.Gold) ])
						]
					]
				]
			];
		Helmet.LabelText->SetText(FText::FromString(TEXT("Helmet")));
		Rows.Add(MoveTemp(Helmet));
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
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		const bool bCanEditTraits = bAllowBodyTraits && !bBusy;
		auto Focus = [&](const TSharedPtr<SBorder>& Border, const TSharedPtr<STextBlock>& Label, bool bFocused, bool bAllowed)
		{
			Border->SetBorderImage(bFocused ? &Style.FocusStreak : static_cast<const FSlateBrush*>(&Style.NoBrush));
			Border->SetRenderOpacity(bAllowed ? 1.0f : 0.55f);
			Label->SetColorAndOpacity(bFocused ? P.Gold : P.IvoryMuted);
		};

		const int32 PresetCount = UE_ARRAY_COUNT(KinPresets), Preset = FMath::Clamp(PresetIndex, 0, PresetCount - 1);
		Focus(PresetRowBorder, PresetLabelText, FocusedRow == 0, bAllowBodyTraits);
		PresetNameText->SetText(FText::FromString(KinPresets[Preset].Name));
		PresetCountText->SetText(FText::FromString(FString::Printf(TEXT("%d of %d"), Preset + 1, PresetCount)));
		for (int32 i = 0; i < QuickPresetButtons.Num(); ++i)
		{
			QuickPresetButtons[i]->SetEnabled(bCanEditTraits);
			QuickPresetButtons[i]->SetButtonStyle(i == PresetIndex ? &Style.NumeralChosenButton : &Style.NumeralButton);
			QuickPresetLabels[i]->SetColorAndOpacity(i == PresetIndex ? P.Gold : P.IvorySoft);
		}
		CyclePresetButton->SetEnabled(bCanEditTraits);

		auto SyncRow = [&](int32 Idx, const TCHAR* Name, int32 Cur, int32 MaxCount)
		{
			FTraitRow& R = Rows[Idx];
			Focus(R.RowBorder, R.LabelText, FocusedRow == Idx + 1, bAllowBodyTraits);
			R.ValueText->SetText(FText::FromString(Name));
			if (R.CountText.IsValid()) R.CountText->SetText(FText::FromString(FString::Printf(TEXT("%d of %d"), Cur + 1, MaxCount)));
			R.PrevBtn->SetEnabled(bCanEditTraits);
			R.NextBtn->SetEnabled(bCanEditTraits);
			for (int32 s = 0; s < R.SwatchButtons.Num(); ++s)
			{
				R.SwatchButtons[s]->SetEnabled(bCanEditTraits);
				R.SwatchRings[s]->SetBorderImage(s == Cur ? static_cast<const FSlateBrush*>(&Style.SwatchRing) : static_cast<const FSlateBrush*>(&Style.NoBrush));
			}
		};

		SyncRow(0, BuildNames[FMath::Clamp<int32>(Look.Build, 0, 2)], Look.Build, 3);
		SyncRow(1, FaceNames[FMath::Clamp<int32>(Look.Face, 0, 4)], Look.Face, 5);
		SyncRow(2, ToneOptions[FMath::Clamp<int32>(Look.Tone, 0, 6)].Name, Look.Tone, 7);
		SyncRow(3, StyleNames[FMath::Clamp<int32>(Look.Style, 0, 4)], Look.Style, 5);
		SyncRow(4, HairOptions[FMath::Clamp<int32>(Look.Hair, 0, 8)].Name, Look.Hair, 9);
		SyncRow(5, IrisOptions[FMath::Clamp<int32>(Look.Iris, 0, 5)].Name, Look.Iris, 6);
		SyncRow(6, FreckleNames[FMath::Clamp<int32>(Look.Freckles, 0, 2)], Look.Freckles, 3);
		SyncRow(7, MarkNames[FMath::Clamp<int32>(Look.Mark, 0, 4)], Look.Mark, 5);
		SyncRow(8, PigmentOptions[FMath::Clamp<int32>(Look.Pigment, 0, 3)].Name, Look.Pigment, 4);
		SyncRow(9, DyeOptions[FMath::Clamp<int32>(Look.Dye, 0, 7)].Name, Look.Dye, 8);

		FTraitRow& Helmet = Rows[10];
		Focus(Helmet.RowBorder, Helmet.LabelText, FocusedRow == 11, true);
		Helmet.ValueText->SetText(FText::FromString(Look.bHideHelmet ? TEXT("Hidden") : TEXT("Shown")));
		HideHelmetBtn->SetEnabled(!bBusy);
		HideHelmetText->SetText(FText::FromString(Look.bHideHelmet ? TEXT("Show") : TEXT("Hide")));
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
		using namespace CalyxProfileUI;
		Owner = InArgs._Owner;

		ChildSlot
		[
			SNew(SDPIScaler)
			.DPIScale_Lambda([this]() { return CurrentScale; })
			[
				SAssignNew(Sheet, SOverlay)

				// Washes carry the lettering. They never take the mouse, so the Seeker stays draggable right up to the column.
				+ SOverlay::Slot().HAlign(HAlign_Left)
				[
					SAssignNew(FrontWash, SBox).WidthOverride(1120.0f).Visibility(EVisibility::Collapsed)
					[ SNew(SImage).Image(&Style.VelvetLeft) ]
				]
				+ SOverlay::Slot()
				[
					SAssignNew(StageShade, SVerticalBox).Visibility(EVisibility::Collapsed)
					+ SVerticalBox::Slot().AutoHeight()[ Picture(&Style.ShadeTop, FOptionalSize(), 170.0f) ]
					+ SVerticalBox::Slot().FillHeight(1.0f)[ SNew(SSpacer) ]
					+ SVerticalBox::Slot().AutoHeight()[ Picture(&Style.ShadeBottom, FOptionalSize(), 190.0f) ]
				]
				+ SOverlay::Slot().HAlign(HAlign_Right)
				[
					SAssignNew(DrawerWash, SBox).WidthOverride(DefaultDrawerWidth + DrawerWashSpill).Visibility(EVisibility::Collapsed)
					[ SAssignNew(DrawerWashImage, SImage).Image(&Style.VelvetRight) ]
				]

				// Transparent drag and wheel capture for turning and zooming the real Seeker
				+ SOverlay::Slot()
				[
					SAssignNew(StageCapture, SCalyxProfileStageCapture)
					.OwnerSlot(&Owner)
					.Visibility(EVisibility::Collapsed)
				]

				+ SOverlay::Slot().HAlign(HAlign_Left)[ BuildDoll() ]
				+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(44.0f, 30.0f, 0.0f, 0.0f))[ BuildStageName() ]
				+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(FMargin(30.0f, 0.0f, 0.0f, 16.0f))[ BuildCameraBar() ]
				+ SOverlay::Slot().HAlign(HAlign_Left)[ BuildFrontDoor() ]
				+ SOverlay::Slot().HAlign(HAlign_Right).Padding(FMargin(0.0f, 0.0f, 24.0f, 0.0f))[ BuildDrawer() ]
				+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top)[ BuildTip() ]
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
			if (Owner->BusyOnSheet()) Owner->OnCancelSocketFlowClicked();
			else if (Owner->bSignOutConfirm) Owner->OnSignOutCancelClicked();
			else Owner->OnCloseSheetClicked();
			Owner->MarkInputConsumedThisFrame();
			return FReply::Handled();
		}

		return SCompoundWidget::OnPreviewKeyDown(MyGeometry, InKeyEvent);
	}

	void UpdateLayoutMetrics(float NewScale, float NewDrawerWidth, const FVector2f& NewView)
	{
		CurrentScale = NewScale;
		const float Width = FMath::Clamp(NewDrawerWidth, 480.0f, 700.0f);
		if (FMath::IsNearlyEqual(DrawerWidthCached, Width, 1.0f) && ViewCached.Equals(NewView, 1.0f)) return;
		DrawerWidthCached = Width;
		ViewCached = NewView;
		DrawerRoot->SetWidthOverride(Width);
		DrawerWash->SetWidthOverride(Width + CalyxProfileUI::DrawerWashSpill);
		FrontWash->SetWidthOverride(FMath::Clamp(NewView.X * 0.6f, 860.0f, 1240.0f));
		FrontRoot->SetPadding(FMargin(FMath::Clamp(NewView.X * 0.047f, 40.0f, 120.0f), 40.0f, 0.0f, 40.0f));
		FitSheet();
		CameraHint->SetVisibility(NewView.X - Width > 900.0f ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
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

	// Page keys read on through the inspector's finer detail.
	void PageInspector(int32 Direction)
	{
		const float Step = DetailScrollBox->GetCachedGeometry().GetLocalSize().Y * 0.8f;
		DetailScrollBox->SetScrollOffset(FMath::Clamp(DetailScrollBox->GetScrollOffset() + Direction * Step, 0.0f, DetailScrollBox->GetScrollOffsetOfEnd()));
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
		// The server says what it did and what it refused through one line. Only what it did comes with a new save,
		// and that news leaves by itself.
		const FString& News = Profile.Notice();
		const double Now = FPlatformTime::Seconds();
		if (!News.Equals(SeenNotice, ESearchCase::CaseSensitive) || (Saved.Revision != SeenRevision && !News.IsEmpty()))
		{
			bNoticeGood = Saved.Revision != SeenRevision;
			NoticeSince = Now;
			SeenNotice = News;
		}
		SeenRevision = Saved.Revision;
		if (!bNoticeGood || Now - NoticeSince < 4.0) Key.ServerNotice = News;
		Key.bNoticeGood = bNoticeGood;
		// The sheet's own refusals do not reach the server, so each is timed here to tell which answer is the newer.
		if (!State.LocalNotice.Equals(SeenLocal, ESearchCase::CaseSensitive))
		{
			SeenLocal = State.LocalNotice;
			LocalSince = Now;
		}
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
		Key.HoverTile = State.HoverTile;
		Key.Confirm = State.Confirm;
		Key.HeldStat = State.HeldStat;
		Key.bAtForge = State.bSheetOpen && Profile.AtForge();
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

		if (Key == LastSyncKey)
		{
			return;
		}
		const CalyxProfileUI::FUiSyncKey Prev = MoveTemp(LastSyncKey);
		LastSyncKey = MoveTemp(Key);

		const CalyxProfileUI::FPalette& P = Style.Colors;
		const EVisibility Shown = EVisibility::SelfHitTestInvisible, Gone = EVisibility::Collapsed;
		SetVisibility(Shown);

		const bool bFrontDoor = Step == ECalProfileStep::Choose || Step == ECalProfileStep::Loading || Step == ECalProfileStep::Failed;
		const bool bPlaying = Step == ECalProfileStep::Playing;
		const bool bShowStage = State.WantsPreviewCamera(&Profile);
		const bool bBusy = Profile.Busy();
		const bool bDraftActive = Step == ECalProfileStep::Create || (bPlaying && State.bPreviewActive);

		FrontWash->SetVisibility(bFrontDoor ? EVisibility::HitTestInvisible : Gone);
		FrontRoot->SetVisibility(bFrontDoor ? Shown : Gone);
		DrawerWash->SetVisibility(bFrontDoor ? Gone : EVisibility::HitTestInvisible);
		DrawerWashImage->SetImage(bPlaying ? &Style.SlateRight : &Style.VelvetRight);
		DrawerRoot->SetVisibility(bFrontDoor ? Gone : Shown);
		StageShade->SetVisibility(bShowStage ? EVisibility::HitTestInvisible : Gone);
		StageCapture->SetVisibility(bShowStage ? EVisibility::Visible : Gone);
		StageName->SetVisibility(bShowStage ? EVisibility::HitTestInvisible : Gone);
		CameraBar->SetVisibility(bShowStage ? Shown : Gone);
		if (bShowStage) SyncStage(State, Step, Saved, bBusy, bDraftActive);

		const bool bHasError = (!LastSyncKey.ServerNotice.IsEmpty() && !bNoticeGood) || (!State.LocalNotice.IsEmpty() && State.bLocalNoticeError);
		HeaderRule->SetColorAndOpacity(bHasError ? P.Ember : (bDraftActive ? P.Gold : P.GoldSoft));
		HeaderSlotText->SetText(FText::FromString(Profile.LocalSlot() > 0
			? FString::Printf(TEXT("Slot %d on this PC"), Profile.LocalSlot())
			: FString(TEXT("On this PC"))));
		HeaderTitleText->SetText(FText::FromString(DrawerTitle(State, Step, Profile.AtCamp())));
		HeaderCloseBtn->SetVisibility(bPlaying ? EVisibility::Visible : Gone);
		TabBar->SetVisibility(bPlaying ? Shown : Gone);

		// One notice line: the newer of the server's answer and the sheet's own, then saving status
		FString Message;
		bool bMessageError = false;
		const bool bLocalNewer = !State.LocalNotice.IsEmpty() && LocalSince >= NoticeSince;
		if (!LastSyncKey.ServerNotice.IsEmpty() && !bLocalNewer && Step != ECalProfileStep::Failed)
		{
			Message = LastSyncKey.ServerNotice;
			bMessageError = !bNoticeGood;
		}
		else if (!State.LocalNotice.IsEmpty())
		{
			Message = State.LocalNotice;
			bMessageError = State.bLocalNoticeError;
		}
		else if (bBusy && Step != ECalProfileStep::Loading)
		{
			Message = Profile.HasPendingWeaponChange() ? TEXT("Changing weapons at the armory\u2026") : TEXT("Saving changes\u2026");
		}
		SyncNotice(FrontNotice, bFrontDoor ? Message : FString(), bMessageError);
		// The gear page is full, so there the line lies over the pack instead of pushing it down.
		const bool bGearTab = bPlaying && State.ActiveTab == CalyxProfileUI::ESheetTab::Gear;
		SyncNotice(DrawerNotice, bFrontDoor || bGearTab ? FString() : Message, bMessageError);
		SyncNotice(SheetNotice, bGearTab ? Message : FString(), bMessageError);
		DollRoot->SetVisibility(bGearTab ? Shown : Gone);
		if (!bGearTab) TipBox->SetVisibility(Gone);

		auto Show = [](const TSharedPtr<SWidget>& Panel, bool bShow) { Panel->SetVisibility(bShow ? EVisibility::Visible : EVisibility::Collapsed); };
		const bool bArmoryTab = bPlaying && State.ActiveTab == CalyxProfileUI::ESheetTab::Armory;
		const bool bStyleTab = bPlaying && State.ActiveTab == CalyxProfileUI::ESheetTab::Appearance;
		Show(ChoosePanel, Step == ECalProfileStep::Choose);
		Show(LoadingPanel, Step == ECalProfileStep::Loading);
		Show(FailedPanel, Step == ECalProfileStep::Failed);
		Show(CreatePanel, Step == ECalProfileStep::Create);
		Show(CreateKitNote, Step == ECalProfileStep::Create);
		Show(CreateActions, Step == ECalProfileStep::Create);
		Show(ReadyPanel, Step == ECalProfileStep::Ready);
		Show(ReadyActions, Step == ECalProfileStep::Ready);
		Show(PlayingGearPanel, bGearTab);
		Show(InspectorRoot, bGearTab);
		Show(PlayingArmoryPanel, bArmoryTab);
		Show(ArmoryActions, bArmoryTab);
		Show(PlayingStylePanel, bStyleTab);
		Show(StyleActions, bStyleTab && Profile.AtCamp());

		// Phase-specific sync
		if (Step == ECalProfileStep::Choose)
		{
			SyncChoose(State, bBusy);
		}
		else if (Step == ECalProfileStep::Loading)
		{
			LoadingTitleText->SetText(FText::FromString(Profile.LocalSlot() > 0
				? FString::Printf(TEXT("Opening slot %d\u2026"), Profile.LocalSlot())
				: FString(TEXT("Opening this slot\u2026"))));
		}
		else if (Step == ECalProfileStep::Failed)
		{
			FailedMessageText->SetText(FText::FromString(Profile.Notice().IsEmpty()
				? FString(TEXT("Could not open or save this local profile. Retry or pick another slot."))
				: Profile.Notice()));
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
			SyncTabs(State, Profile);
			if (State.ActiveTab == CalyxProfileUI::ESheetTab::Gear)
			{
				SyncPlayingGear(State, Profile, Saved, ActiveWeapon, bBusy);
				FollowGearSelection(State, Prev);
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
	struct FTabWidget
	{
		TSharedPtr<SButton> Button;
		TSharedPtr<STextBlock> Text;
	};

	struct FStatRow
	{
		TSharedPtr<STextBlock> Label;
		TSharedPtr<STextBlock> Change;
		TSharedPtr<STextBlock> Value;
	};

	struct FArmorySlotCard
	{
		TSharedPtr<SButton> Button;
		TSharedPtr<SImage> Icon;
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
		TSharedPtr<STextBlock> StatusText;
	};

	struct FNotice
	{
		TSharedPtr<SBorder> Border;
		TSharedPtr<STextBlock> Text;
	};

	using FOwner = CalyxProfileUI::FOwner;

	// ---------------- Front door: brand, local slots, loading and failure

	TSharedRef<SWidget> BuildFrontDoor()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;

		// The column keeps its proportions and shrinks as one piece when a short window or a large UI scale leaves less room.
		return SAssignNew(FrontRoot, SBox)
			.Padding(FMargin(88.0f, 40.0f, 0.0f, 40.0f))
			.Visibility(EVisibility::Collapsed)
			[
				SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly).HAlign(HAlign_Left).VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(540.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(FMargin(4.0f, 0.0f, 0.0f, 14.0f))[ Picture(&Style.CrestLarge, 58.0f, 58.0f) ]
						+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
						[
							SNew(SOverlay)
							+ SOverlay::Slot()[ Picture(&Style.Wordmark, 540.0f, 117.0f) ]
							+ SOverlay::Slot()[ Picture(&Style.Bud, 540.0f, 117.0f) ]
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(12.0f, 8.0f, 0.0f, 0.0f))[ Words(TEXT("The world kept moving, with or without us."), Style.FontBody, P.IvorySoft) ]
						+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 72.0f, 20.0f, 0.0f))
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 14.0f))[ BuildNotice(FrontNotice) ]
							+ SVerticalBox::Slot().AutoHeight()[ BuildChoose() ]
							+ SVerticalBox::Slot().AutoHeight()[ BuildLoading() ]
							+ SVerticalBox::Slot().AutoHeight()[ BuildFailed() ]
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(16.0f, 40.0f, 20.0f, 0.0f))[ Words(FrontHintText, Style.FontMicro, P.IvoryMuted) ]
					]
				]
			];
	}

	TSharedRef<SWidget> BuildNotice(FNotice& Notice)
	{
		using namespace CalyxProfileUI;
		return SAssignNew(Notice.Border, SBorder)
			.BorderImage(&Style.InfoStreak)
			.Padding(FMargin(14.0f, 8.0f))
			.Visibility(EVisibility::Collapsed)
			[ Words(Notice.Text, Style.FontBody, Style.Colors.Ivory, true) ];
	}

	// One line of the front-door menu: a title in small caps and the key that does the same.
	TSharedRef<SWidget> BuildMenuLine(TSharedPtr<SButton>& Button, TSharedPtr<STextBlock>& Label, const TCHAR* Value, const TCHAR* Key, bool bChosen, TFunction<void(FOwner&)> Action)
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		const TSharedRef<STextBlock> Title = Words(Label, bChosen ? CalyxTypeface::Title(24.0f) : CalyxTypeface::Title(17.0f), bChosen ? P.Gold : P.Ivory);
		Title->SetText(FText::FromString(Value));
		return Press(Button, &Owner, bChosen ? Style.MenuChosenButton : Style.MenuButton, MoveTemp(Action),
			SNew(SBox).HeightOverride(bChosen ? 54.0f : 42.0f)[ WithKey(Title, Key, Style, bChosen ? P.GoldSoft : P.IvoryMuted) ]);
	}

	TSharedRef<SWidget> BuildChoose()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;

		TSharedRef<SUniformGridPanel> Numerals = SNew(SUniformGridPanel).MinDesiredSlotWidth(52.0f).MinDesiredSlotHeight(50.0f);
		ChooseSlotButtons.Empty();
		ChooseSlotLabels.Empty();
		for (int32 i = 0; i < SlotCount; ++i)
		{
			TSharedPtr<SButton> Button;
			TSharedPtr<STextBlock> Label;
			Numerals->AddSlot(i % SlotCols, i / SlotCols)
			[
				Press(Button, &Owner, Style.NumeralButton, [SlotNumber = i + 1](FOwner& To) { To.OnChooseSlotClicked(SlotNumber); },
					SNew(SBox).HeightOverride(50.0f).HAlign(HAlign_Center).VAlign(VAlign_Center)[ Words(Label, Style.FontNumeral, P.IvoryMuted) ])
			];
			Label->SetText(FText::AsNumber(i + 1));
			ChooseSlotButtons.Add(Button);
			ChooseSlotLabels.Add(Label);
		}

		return SAssignNew(ChoosePanel, SVerticalBox)
			.Visibility(EVisibility::Collapsed)
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(16.0f, 0.0f, 16.0f, 10.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[ Words(TEXT("Choose a local slot"), CalyxTypeface::Title(17.0f), P.Ivory) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words(TEXT("20 on this PC"), Style.FontSmall, P.IvoryMuted) ]
			]
			+ SVerticalBox::Slot().AutoHeight()[ Numerals ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 22.0f, 0.0f, 0.0f))
			[ BuildMenuLine(ChooseOpenBtn, ChooseOpenText, TEXT("Open slot 1"), TEXT("Enter"), true, [](FOwner& To) { To.OnChooseOpenClicked(); }) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(16.0f, 6.0f, 16.0f, 18.0f))
			[ Words(TEXT("Continue a saved Seeker, or begin a new one."), Style.FontSmall, P.IvoryMuted) ]
			+ SVerticalBox::Slot().AutoHeight()
			[ BuildMenuLine(ChooseSettingsBtn, ChooseSettingsText, TEXT("Settings"), TEXT("F10"), false, [](FOwner& To) { To.OnChooseSettingsClicked(); }) ]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f)
				[ BuildMenuLine(ChooseExitBtn, ChooseExitText, TEXT("Exit game"), TEXT(""), false, [](FOwner& To) { To.OnChooseExitClicked(); }) ]
				+ SHorizontalBox::Slot().AutoWidth()
				[ BuildMenuLine(ChooseExitCancelBtn, ChooseExitCancelText, TEXT("Stay"), TEXT("Esc"), false, [](FOwner& To) { To.OnChooseExitCancelClicked(); }) ]
			];
	}

	TSharedRef<SWidget> BuildLoading()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		return SAssignNew(LoadingPanel, SVerticalBox)
			.Visibility(EVisibility::Collapsed)
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(16.0f, 0.0f))[ Words(LoadingTitleText, CalyxTypeface::Title(24.0f), P.Gold) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(16.0f, 8.0f))[ Words(TEXT("Loading the Seeker saved on this PC."), Style.FontBody, P.IvorySoft) ];
	}

	TSharedRef<SWidget> BuildFailed()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		return SAssignNew(FailedPanel, SVerticalBox)
			.Visibility(EVisibility::Collapsed)
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(16.0f, 0.0f))[ Words(TEXT("Seeker unavailable"), CalyxTypeface::Title(24.0f), P.Ember) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(16.0f, 8.0f, 16.0f, 24.0f))[ Words(FailedMessageText, Style.FontBody, P.Ivory, true) ]
			+ SVerticalBox::Slot().AutoHeight()
			[ BuildMenuLine(FailedRetryBtn, FailedRetryText, TEXT("Try again"), TEXT("Enter"), true, [](FOwner& To) { To.OnFailedRetry(); }) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 8.0f, 0.0f, 0.0f))
			[ BuildMenuLine(FailedSignOutBtn, FailedSignOutText, TEXT("Change slot"), TEXT("Esc"), false, [](FOwner& To) { To.OnFailedSignOut(); }) ];
	}

	// ---------------- Stage: who is standing there, and how to look at them

	TSharedRef<SWidget> BuildStageName()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		return SAssignNew(StageName, SVerticalBox)
			.Visibility(EVisibility::Collapsed)
			+ SVerticalBox::Slot().AutoHeight()[ Words(StageNameText, Style.FontDisplay, P.Ivory) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(1.0f, 2.0f, 0.0f, 0.0f))[ Words(StageStatusText, Style.FontBodyBold, P.Gold) ];
	}

	TSharedRef<SWidget> BuildCameraBar()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		auto Shot = [&](TSharedPtr<SButton>& Button, TSharedPtr<STextBlock>& Label, const TCHAR* Value, ECamPreset Preset)
		{
			const TSharedRef<STextBlock> Name = Words(Label, Style.FontSmallBold, P.IvorySoft);
			Name->SetText(FText::FromString(Value));
			return Press(Button, &Owner, Style.TabButton, [Preset](FOwner& To) { To.OnSetCameraPreset(Preset); }, Name);
		};
		auto Turn = [&](EArt Chevron, float Degrees)
		{
			return Press(&Owner, Style.StepButton, [Degrees](FOwner& To) { To.OnNudgeOrbit(Degrees); }, Picture(Style.Icon(Chevron), 22.0f, 22.0f, P.IvorySoft));
		};
		auto Zoom = [&](const TCHAR* Sign, float Amount)
		{
			return Press(&Owner, Style.StepButton, [Amount](FOwner& To) { To.OnNudgeZoom(Amount); },
				SNew(SBox).WidthOverride(22.0f).HAlign(HAlign_Center)[ Words(Sign, Style.FontBodyBold, P.IvorySoft) ]);
		};

		return SAssignNew(CameraBar, SHorizontalBox)
			.Visibility(EVisibility::Collapsed)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Shot(CamFullBtn, CamFullText, TEXT("Full"), ECamPreset::Full) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Shot(CamTorsoBtn, CamTorsoText, TEXT("Torso"), ECamPreset::Torso) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Shot(CamFaceBtn, CamFaceText, TEXT("Face"), ECamPreset::Face) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(12.0f, 0.0f, 0.0f, 0.0f))[ Turn(EArt::ChevronLeft, -30.0f) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Turn(EArt::ChevronRight, +30.0f) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Zoom(TEXT("\u2212"), -0.25f) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Zoom(TEXT("+"), +0.25f) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
			[ Press(CamHelmetBtn, &Owner, Style.TabButton, [](FOwner& To) { To.OnQuickToggleHelmet(); }, Words(CamHelmetText, Style.FontSmallBold, P.IvorySoft)) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(12.0f, 0.0f, 0.0f, 0.0f))
			[ SAssignNew(CameraHint, SBox)[ Words(TEXT("Drag or A / D to turn  \u00B7  Wheel or V to zoom"), Style.FontMicro, P.IvoryMuted) ] ];
	}

	// ---------------- Drawer: creation, the ready Seeker and the character sheet

	TSharedRef<SWidget> BuildDrawer()
	{
		using namespace CalyxProfileUI;
		return SAssignNew(DrawerRoot, SBox)
			.WidthOverride(DefaultDrawerWidth)
			.Visibility(EVisibility::Collapsed)
			[
				// An invisible, hit-testable backing keeps clicks between the controls from turning the Seeker.
				SNew(SBorder).BorderImage(&Style.NoBrush).Padding(FMargin(22.0f, 30.0f, 8.0f, 18.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))[ BuildDrawerHeader() ]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 10.0f, 8.0f, 0.0f))[ BuildTabs() ]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 8.0f, 6.0f))[ BuildNotice(DrawerNotice) ]
					+ SVerticalBox::Slot().FillHeight(1.0f)
					[
						SNew(SOverlay)
						+ SOverlay::Slot()
						[
						SAssignNew(BodyScrollBox, SScrollBox)
						.Style(&Style.ScrollBoxStyle)
						.ScrollBarStyle(&Style.ScrollBarStyle)
						.ScrollBarThickness(FVector2f(4.0f, 4.0f))
						.ScrollBarPadding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
						.ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
						+ SScrollBox::Slot()[ BuildCreate() ]
						+ SScrollBox::Slot()[ BuildReady() ]
						// As wide as the card below it, with or without the scroll bar.
						+ SScrollBox::Slot().Padding(TAttribute<FMargin>::CreateLambda([this]() { return FMargin(0.0f, 0.0f, BodyScrollBox.IsValid() && BodyScrollBox->GetScrollOffsetOfEnd() > 0.5f ? 0.0f : 8.0f, 0.0f); }))[ BuildGear() ]
						+ SScrollBox::Slot()[ BuildArmory() ]
						+ SScrollBox::Slot()[ BuildAppearance() ]
						]
						+ SOverlay::Slot().VAlign(VAlign_Bottom).Padding(FMargin(10.0f, 0.0f, 18.0f, 4.0f))
						[
							SNew(SBorder).BorderImage(&Style.NoBrush).Padding(0.0f).Visibility(EVisibility::HitTestInvisible)
							[ BuildNotice(SheetNotice) ]
						]
					]
					// The chosen item and the main actions sit below the scroll so they are always in reach.
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 8.0f, 8.0f, 0.0f))[ BuildInspector() ]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 8.0f, 8.0f, 0.0f))[ BuildActions() ]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(14.0f, 10.0f, 8.0f, 0.0f))[ BuildFooter() ]
				]
			];
	}

	TSharedRef<SWidget> BuildDrawerHeader()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 14.0f, 0.0f))[ Picture(&Style.CrestSmall, 44.0f, 44.0f) ]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[ Words(HeaderTitleText, Style.FontHeading, P.Ivory) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words(HeaderSlotText, Style.FontSmall, P.IvoryMuted) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
				[ Press(HeaderCloseBtn, &Owner, Style.QuietButton, [](FOwner& To) { To.OnCloseSheetClicked(); }, WithKey(Words(TEXT("Close"), Style.FontSmallBold, P.Ivory), TEXT("Esc"), Style, P.IvoryMuted)) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 10.0f, 0.0f, 0.0f))
			[ SNew(SBox).HeightOverride(1.0f)[ SAssignNew(HeaderRule, SImage).Image(&Style.Rule).ColorAndOpacity(P.GoldSoft) ] ];
	}

	TSharedRef<SWidget> BuildTabs()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		auto Tab = [&](ESheetTab Which, const TCHAR* Value)
		{
			FTabWidget& Made = Tabs[int32(Which)];
			const TSharedRef<STextBlock> Name = Words(Made.Text, Style.FontSection, P.IvorySoft);
			Name->SetText(FText::FromString(Value));
			return Press(Made.Button, &Owner, Style.TabButton, [Which](FOwner& To) { To.OnSwitchTab(Which); }, Name);
		};
		return SAssignNew(TabBar, SBox)
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
			.Visibility(EVisibility::Collapsed)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[ Tab(ESheetTab::Gear, TEXT("Gear & pack")) ]
				+ SHorizontalBox::Slot().AutoWidth()[ Tab(ESheetTab::Armory, TEXT("Armory")) ]
				+ SHorizontalBox::Slot().AutoWidth()[ Tab(ESheetTab::Appearance, TEXT("Appearance")) ]
				+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Center)[ Words(CampText, Style.FontSmallBold, P.Verdigris) ]
			];
	}

	TSharedRef<SWidget> BuildCreate()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		return SAssignNew(CreatePanel, SVerticalBox)
			.Visibility(EVisibility::Collapsed)
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(14.0f, 0.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[ Words(TEXT("Name"), Style.FontSmall, P.IvoryMuted) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words(TEXT("3\u201320 letters  \u00B7  N to edit"), Style.FontMicro, P.IvoryMuted) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 5.0f))
			[
				SAssignNew(CreateNameInput, SEditableTextBox)
				.Style(&Style.InputStyle)
				.HintText(FText::FromString(TEXT("Name your Seeker")))
				.ClearKeyboardFocusOnCommit(false)
				.RevertTextOnEscape(false)
				.MaximumLength(28)
				.OnTextChanged(this, &SCalyxProfileOverlay::HandleCreateNameChanged)
				.OnTextCommitted(this, &SCalyxProfileOverlay::HandleCreateNameCommitted)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(14.0f, 0.0f, 14.0f, 10.0f))[ Words(CreateNameHintText, Style.FontSmall, P.IvoryMuted, true) ]
			+ SVerticalBox::Slot().AutoHeight()[ CreateLookEditor.Build(Style, &Owner, /*bCreator=*/true) ];
	}

	TSharedRef<SWidget> BuildReady()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;

		TSharedRef<SVerticalBox> Armor = SNew(SVerticalBox);
		ReadyArmorTexts.Empty();
		for (const ECalSlot Slot : ArmorSlots)
		{
			TSharedPtr<STextBlock> Value;
			Armor->AddSlot().AutoHeight().Padding(FMargin(0.0f, 5.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Picture(Style.Icon(FProfileArt::ForSlot(Slot)), 30.0f, 30.0f, P.IvorySoft) ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(14.0f, 0.0f, 0.0f, 0.0f))
					[ SNew(SBox).WidthOverride(76.0f)[ Words(SlotLabel(Slot), Style.FontSmall, P.IvoryMuted) ] ]
					+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[ Words(Value, Style.FontBodyBold, P.IvorySoft, true) ]
				];
			ReadyArmorTexts.Add(Value);
		}

		return SAssignNew(ReadyPanel, SVerticalBox)
			.Visibility(EVisibility::Collapsed)
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(14.0f, 4.0f, 14.0f, 0.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Bottom)[ Words(ReadyNameText, Style.FontHeading, P.Ivory) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[ Words(ReadyLevelText, Style.FontName, P.Gold) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(14.0f, 10.0f))[ ReadyProgress.Build(Style) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(14.0f, 0.0f, 14.0f, 28.0f))[ Words(ReadyXpDetailText, Style.FontSmall, P.IvorySoft, true) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(14.0f, 0.0f, 14.0f, 10.0f))[ Words(TEXT("Outfit & weapons"), Style.FontSection, P.Ivory) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(14.0f, 0.0f, 14.0f, 10.0f))[ Words(ReadyWeaponsText, Style.FontBody, P.Verdigris, true) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(14.0f, 0.0f))[ Armor ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(14.0f, 16.0f, 14.0f, 0.0f))[ Words(ReadyStatsText, Style.FontSmall, P.IvoryMuted, true) ];
	}

	TSharedRef<SWidget> BuildSectionHead(const TCHAR* Value, TSharedPtr<STextBlock>& Note, const FLinearColor& NoteColor)
	{
		using namespace CalyxProfileUI;
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[ Words(Value, Style.FontSection, Style.Colors.Ivory) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words(Note, Style.FontSmallBold, NoteColor) ];
	}

	// ---------------- The paper doll: her gear around her, her numbers beside her

	TSharedRef<SWidget> BuildTile(int32 Index)
	{
		return SAssignNew(Tiles[Index], CalyxProfileUI::SCalyxItemTile).OwnerSlot(&Owner).Look(&Style).Index(Index).Tag(FName(TEXT("SheetTile"), Index + 1));
	}

	TSharedRef<SWidget> BuildDoll()
	{
		using namespace CalyxProfileUI;
		TSharedRef<SCanvas> Canvas = SNew(SCanvas).Visibility(EVisibility::SelfHitTestInvisible);
		Canvas->AddSlot()
			.Position(TAttribute<FVector2D>::CreateLambda([this]() { return FVector2D(FDollLayout::StatsLeft, StatsTop / Doll.Scale); }))
			.Size(FVector2D(FDollLayout::StatsWidth, 700.0))
			[ SNew(SBox).VAlign(VAlign_Top).Visibility(EVisibility::HitTestInvisible)[ BuildStats() ] ];
		for (int32 i = 0; i < EquipTiles; ++i)
		{
			const ECalSlot Slot = EquipOrder[i];
			Canvas->AddSlot()
				.Position(TAttribute<FVector2D>::CreateLambda([this, Slot]() { return FVector2D(Doll.Spot(Slot)); }))
				.Size(FVector2D(Doll.Size(Slot)))
				[ BuildTile(i) ];
		}
		return SAssignNew(DollRoot, SBox).Visibility(EVisibility::Collapsed)
			[ SNew(SDPIScaler).Visibility(EVisibility::SelfHitTestInvisible).DPIScale_Lambda([this]() { return Doll.Scale; })[ Canvas ] ];
	}

	TSharedRef<SWidget> BuildStats()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
		StatRows.Empty();
		auto Group = [&](const TCHAR* Name)
		{
			List->AddSlot().AutoHeight().Padding(FMargin(0.0f, 11.0f, 0.0f, 2.0f))[ Words(Name, Style.FontSection, P.Gold) ];
			List->AddSlot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 3.0f))[ Hairline(Style, WithAlpha(P.GoldSoft, 0.6f)) ];
		};
		auto Row = [&](const TCHAR* Name)
		{
			FStatRow& Made = StatRows.AddDefaulted_GetRef();
			List->AddSlot().AutoHeight().Padding(FMargin(0.0f, 1.5f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f)[ Words(Made.Label, Style.FontBody, P.IvorySoft) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(6.0f, 0.0f))[ Words(Made.Change, Style.FontSmallBold, P.Better) ]
				+ SHorizontalBox::Slot().AutoWidth()[ Words(Made.Value, Style.FontBodyBold, P.Ivory) ]
			];
			Made.Label->SetText(FText::FromString(Name));
		};
		// SyncStats fills these rows in the same order.
		Group(TEXT("Defence"));
		for (const TCHAR* Name : { TEXT("Armor"), TEXT("Damage taken") }) Row(Name);
		Group(TEXT("Attack"));
		for (const TCHAR* Name : { TEXT("Power"), TEXT("Weakpoint"), TEXT("Part tear"), TEXT("Frost buildup") }) Row(Name);
		Group(TEXT("Support"));
		for (const TCHAR* Name : { TEXT("Healing"), TEXT("Stamina regen"), TEXT("Skill cooldown") }) Row(Name);
		Group(TEXT("Weapon mastery"));
		for (int32 i = 0; i < 2; ++i) Row(TEXT(""));

		return SNew(SBorder).BorderImage(&Style.StatPlate).Padding(FMargin(20.0f, 14.0f, 20.0f, 18.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[ Words(TEXT("Item level"), Style.FontSection, P.Ivory) ]
					+ SVerticalBox::Slot().AutoHeight()[ Words(StatsHeldText, Style.FontMicro, P.IvoryMuted) ]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words(ItemLevelText, Style.FontItemLevel, P.Gold) ]
			]
			+ SVerticalBox::Slot().AutoHeight()[ List ]
		];
	}

	// What the mouse is over, with the piece she wears now beside it.
	TSharedRef<SWidget> BuildTip()
	{
		return SAssignNew(TipBox, SBox).Visibility(EVisibility::Collapsed)
		[
			SAssignNew(TipCards, SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))[ WornCard.Build(Style) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)[ HoverCard.Build(Style) ]
		];
	}

	TSharedRef<SWidget> BuildPack()
	{
		using namespace CalyxProfileUI;
		TSharedRef<SUniformGridPanel> Grid = SNew(SUniformGridPanel).SlotPadding(FMargin(3.0f));
		PackCells.Empty();
		for (int32 i = 0; i < CalyxGear::BagSize; ++i)
		{
			TSharedPtr<SBox> Cell;
			Grid->AddSlot(i % BagCols, i / BagCols)[ SAssignNew(Cell, SBox)[ BuildTile(EquipTiles + i) ] ];
			PackCells.Add(Cell);
		}
		return SNew(SBorder).BorderImage(&Style.PackTray).HAlign(HAlign_Center).Padding(FMargin(0.0f, PackPad))[ Grid ];
	}

	TSharedRef<SWidget> BuildGear()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		auto Purse = [&](const FSlateBrush* Image, TSharedPtr<STextBlock>& Count, const TCHAR* Name)
		{
			return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Picture(Image, 26.0f, 26.0f) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(6.0f, 0.0f, 5.0f, 0.0f))[ Words(Count, Style.FontBodyBold, P.Ivory) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words(Name, Style.FontSmall, P.IvoryMuted) ];
		};
		return SAssignNew(PlayingGearPanel, SVerticalBox)
			.Visibility(EVisibility::Collapsed)
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(10.0f, 0.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words(GearLevelText, Style.FontBodyBold, P.Ivory) ]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(FMargin(10.0f, 0.0f))[ Words(GearXpText, Style.FontSmall, P.IvoryMuted) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 22.0f, 0.0f))[ Purse(&Style.Shards, GearShardsText, TEXT("Shards")) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Purse(&Style.Salvage, GearSalvageText, TEXT("Salvage")) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(10.0f, 5.0f, 10.0f, 10.0f))[ GearProgress.Build(Style) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(10.0f, 0.0f, 10.0f, 5.0f))[ BuildSectionHead(TEXT("Pack"), GearBagCountText, P.IvorySoft) ]
			+ SVerticalBox::Slot().AutoHeight()[ BuildPack() ];
	}

	// A button of the chosen item's own row: what it does, then its key.
	TSharedRef<SWidget> BuildSheetAction(TSharedPtr<SButton>& Button, TSharedPtr<STextBlock>& Label, const TCHAR* Key, const FButtonStyle& Look, TFunction<void(FOwner&)> Action)
	{
		using namespace CalyxProfileUI;
		return Press(Button, &Owner, Look, MoveTemp(Action),
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words(Label, Style.FontSection, Style.Colors.Ivory) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(9.0f, 2.0f, 0.0f, 0.0f))[ Words(Key, Style.FontSmall, Style.Colors.IvoryMuted) ]);
	}

	// A piece of forge work: what it does, its key and its price.
	TSharedRef<SWidget> BuildForgeAction(TSharedPtr<SButton>& Button, TSharedPtr<STextBlock>& Label, CalyxProfileUI::FPriceTag& Price, const TCHAR* Key, TFunction<void(FOwner&)> Action)
	{
		using namespace CalyxProfileUI;
		return Press(Button, &Owner, Style.SheetButton, MoveTemp(Action),
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words(Label, Style.FontSection, Style.Colors.Gold) ]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(FMargin(9.0f, 2.0f, 9.0f, 0.0f))[ Words(Key, Style.FontSmall, Style.Colors.IvoryMuted) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Price.Build(Style, 20.0f, Style.FontSmallBold) ]);
	}

	// One half of a retune's choice.
	TSharedRef<SWidget> BuildRetuneSide(TSharedPtr<SButton>& Button, TSharedPtr<STextBlock>& Stats, const TCHAR* Head, const TCHAR* Label, const TCHAR* Key, const FButtonStyle& Look, bool bNew)
	{
		using namespace CalyxProfileUI;
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[ Words(Head, Style.FontSmallBold, Style.Colors.Gold) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 3.0f, 0.0f, 9.0f))
			[ Words(Stats, Style.FontSmallBold, CalyxGear::QualityColor(ECalRarity::Uncommon), true) ]
			+ SVerticalBox::Slot().AutoHeight()
			[
				Press(Button, &Owner, Look, [bNew](FOwner& To) { To.OnRetuneChoiceClicked(bNew); },
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words(Label, Style.FontSection, Style.Colors.Ivory) ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(9.0f, 2.0f, 0.0f, 0.0f))[ Words(Key, Style.FontSmall, Style.Colors.IvoryMuted) ])
			];
	}

	// What is chosen, what it would change and what to do about it. Only the finer detail in the middle scrolls.
	TSharedRef<SWidget> BuildInspector()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;

		TSharedRef<SVerticalBox> SocketActions = SNew(SVerticalBox);
		SocketActionBtns.Empty();
		SocketActionTexts.Empty();
		for (int32 i = 0; i < MaxSocketActions; ++i)
		{
			TSharedPtr<SButton> Button;
			TSharedPtr<STextBlock> Label;
			SocketActions->AddSlot().AutoHeight().Padding(FMargin(0.0f, 2.0f))
				[ Press(Button, &Owner, Style.CellFilledButton, [i](FOwner& To) { To.OnSocketChoiceClicked(i); }, Words(Label, Style.FontSmall, P.Ivory, true)) ];
			SocketActionBtns.Add(Button);
			SocketActionTexts.Add(Label);
		}
		const FMargin Apart(0.0f, 0.0f, 7.0f, 0.0f);

		// The bonus stats a retune can hold, side by side inside its question.
		SAssignNew(HoldRow, SHorizontalBox);
		HoldBtns.Empty();
		HoldTexts.Empty();
		for (int32 i = 0; i < 3; ++i)
		{
			TSharedPtr<SButton> Button;
			TSharedPtr<STextBlock> Label;
			HoldRow->AddSlot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, i < 2 ? 4.0f : 0.0f, 0.0f))
				[ Press(Button, &Owner, Style.CellFilledButton, [i](FOwner& To) { To.OnSocketChoiceClicked(i); }, Words(Label, Style.FontSmallBold, P.Ivory, true)) ];
			HoldBtns.Add(Button);
			HoldTexts.Add(Label);
		}

		return SAssignNew(InspectorRoot, SBox)
			.Visibility(EVisibility::Collapsed)
			[
				SAssignNew(InspectorBorder, SBorder)
				.BorderImage(&Style.PackTray)
				.Padding(FMargin(14.0f, 12.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)
						[ SAssignNew(InspIconBox, SBox).WidthOverride(64.0f).HeightOverride(64.0f)[ SAssignNew(InspTile, SCalyxItemTile).OwnerSlot(&Owner).Look(&Style).Index(INDEX_NONE) ] ]
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(FMargin(13.0f, 0.0f, 10.0f, 0.0f))
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()[ Words(InspNameText, Style.FontName, P.Ivory, true) ]
							+ SVerticalBox::Slot().AutoHeight()[ Words(InspQualityText, Style.FontSmallBold, P.Gold) ]
							+ SVerticalBox::Slot().AutoHeight()[ Words(InspMetaText, Style.FontSmall, P.IvoryMuted, true) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(FMargin(0.0f, 3.0f, 2.0f, 0.0f))[ Words(InspStateText, Style.FontSmallBold, P.Verdigris) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))[ Words(InspReqErrorText, Style.FontSmallBold, P.Worse, true) ]
					+ SVerticalBox::Slot().FillHeight(1.0f).Padding(FMargin(0.0f, 8.0f, 0.0f, 0.0f))
					[
						SAssignNew(DetailScrollBox, SScrollBox)
						.Style(&Style.ScrollBoxStyle)
						.ScrollBarStyle(&Style.ScrollBarStyle)
						.ScrollBarThickness(FVector2f(4.0f, 4.0f))
						.ScrollBarPadding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
						.ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
						+ SScrollBox::Slot()
						[
							SAssignNew(InspDetail, SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1.0f)[ InspBody.Build(Style, 11, Style.FontSmall) ]
							+ SHorizontalBox::Slot().FillWidth(0.82f).Padding(FMargin(24.0f, 0.0f, 6.0f, 0.0f))
							[
								SAssignNew(InspChangeBox, SVerticalBox)
								+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 1.0f))[ Words(InspCompareText, Style.FontSmallBold, P.Gold) ]
								+ SVerticalBox::Slot().AutoHeight()[ InspChanges.Build(Style, 11, Style.FontSmallBold) ]
							]
						]
						+ SScrollBox::Slot().Padding(FMargin(0.0f, 6.0f, 0.0f, 2.0f))[ Words(SocketHeadText, Style.FontSmallBold, P.GoldSoft, true) ]
						+ SScrollBox::Slot()[ SocketActions ]
						+ SScrollBox::Slot().Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))[ Words(InspSkillsText, Style.FontSmall, P.IvoryMuted, true) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 8.0f, 0.0f, 0.0f))
					[
						SAssignNew(SocketConfirmBorder, SBorder)
						.BorderImage(&Style.PlateDraft)
						.Padding(FMargin(14.0f, 10.0f))
						.Visibility(EVisibility::Collapsed)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()[ Words(SocketConfirmTitleText, Style.FontSection, P.Gold) ]
							+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))[ Words(SocketConfirmDetailText, Style.FontSmallBold, P.Ivory, true) ]
							+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 3.0f))[ Words(HoldHeadText, Style.FontSmall, P.Gold) ]
							+ SVerticalBox::Slot().AutoHeight()[ HoldRow.ToSharedRef() ]
							+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))[ Words(SocketConfirmDeltaText, Style.FontSmall, P.Gold, true) ]
							+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(FMargin(0.0f, 5.0f, 0.0f, 0.0f))[ ConfirmPrice.Build(Style, 22.0f, Style.FontBodyBold) ]
							+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 9.0f, 0.0f, 0.0f))
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().AutoWidth().Padding(Apart)
								[
									BuildSheetAction(SocketConfirmBtn, SocketConfirmBtnText, TEXT("Enter"), Style.SheetPrimaryButton, [](FOwner& To)
									{
										if (To.Confirm != EGearConfirm::None) To.OnConfirmWorkClicked();
										else To.OnConfirmSocketFlowClicked();
									})
								]
								+ SHorizontalBox::Slot().AutoWidth()
								[ BuildSheetAction(SocketCancelBtn, SocketCancelText, TEXT("Esc"), Style.SheetButton, [](FOwner& To) { To.OnCancelSocketFlowClicked(); }) ]
							]
						]
					]
					// A retune that is paid for: both sets of bonus stats, and a button under each.
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 8.0f, 0.0f, 0.0f))
					[
						SAssignNew(RetuneChoice, SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(Apart)[ BuildRetuneSide(KeepOldBtn, OldStatsText, TEXT("Old bonus stats"), TEXT("Keep old"), TEXT("1"), Style.SheetButton, false) ]
						+ SHorizontalBox::Slot().FillWidth(1.0f)[ BuildRetuneSide(TakeNewBtn, NewStatsText, TEXT("New bonus stats"), TEXT("Take new"), TEXT("2"), Style.SheetButton, true) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 8.0f, 0.0f, 0.0f))
					[
						SAssignNew(ItemActions, SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().Padding(Apart)
						[
							BuildSheetAction(InspPrimaryBtn, InspPrimaryText, TEXT("Enter"), Style.SheetPrimaryButton, [this](FOwner& To)
							{
								if (PrimaryBtnAction == 1) To.OnConfirmEquipClicked();
								else if (PrimaryBtnAction == 2) To.OnConfirmUnequipClicked();
								else if (PrimaryBtnAction == 3) To.OnUseSalveClicked();
								else if (PrimaryBtnAction == 4) To.OnOpenArmoryForSlot(bInspOpenArmorySecondary, InspOpenArmoryWeapon);
							})
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(Apart)
						[
							BuildSheetAction(InspSecondaryBtn, InspSecondaryText, TEXT("R"), Style.SheetButton, [this](FOwner& To)
							{
								if (SecondaryBtnAction == 1) To.OnCancelPreviewClicked();
								else if (SecondaryBtnAction == 2) To.OnPreviewUnequipClicked();
								else if (SecondaryBtnAction == 3) To.OnCancelSocketFlowClicked();
							})
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(Apart)[ BuildSheetAction(InspSocketsBtn, InspSocketsText, TEXT("U"), Style.SheetButton, [](FOwner& To) { To.OnBeginSocketPicker(); }) ]
						+ SHorizontalBox::Slot().AutoWidth()[ BuildSheetAction(InspScrapBtn, InspScrapText, TEXT("X"), Style.SheetButton, [](FOwner& To) { To.OnScrapClicked(); }) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 7.0f, 0.0f, 0.0f))
					[
						SAssignNew(ForgeActions, SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(Apart)[ BuildForgeAction(TemperBtn, TemperText, TemperPrice, TEXT("T"), [](FOwner& To) { To.OnTemperClicked(); }) ]
						+ SHorizontalBox::Slot().FillWidth(1.0f)[ BuildForgeAction(RetuneBtn, RetuneText, RetunePrice, TEXT("G"), [](FOwner& To) { To.OnRetuneClicked(); }) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(2.0f, 6.0f, 0.0f, 0.0f))[ Words(ForgeNoteText, Style.FontMicro, P.IvoryMuted, true) ]
				]
			];
	}

	TSharedRef<SWidget> BuildArmory()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;

		TSharedRef<SHorizontalBox> Loadout = SNew(SHorizontalBox);
		for (int32 i = 0; i < 2; ++i)
		{
			FArmorySlotCard& Card = ArmorySlotCards[i];
			Loadout->AddSlot().FillWidth(1.0f).Padding(FMargin(1.5f, 0.0f))
				[
					Press(Card.Button, &Owner, Style.CellFilledButton, [bSecondary = i == 1](FOwner& To) { To.OnArmorySlotClicked(bSecondary); },
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 10.0f, 0.0f))
						[ SNew(SBox).WidthOverride(42.0f).HeightOverride(42.0f)[ SAssignNew(Card.Icon, SImage) ] ]
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1.0f)[ Words(Card.SlotText, Style.FontMicro, P.IvoryMuted) ]
								+ SHorizontalBox::Slot().AutoWidth()[ Words(Card.StateText, Style.FontMicro, P.Verdigris) ]
							]
							+ SVerticalBox::Slot().AutoHeight()[ Words(Card.NameText, Style.FontSection, P.Ivory) ]
							+ SVerticalBox::Slot().AutoHeight()[ Words(Card.SubText, Style.FontMicro, P.IvoryMuted, true) ]
						])
				];
		}

		TSharedRef<SVerticalBox> Roster = SNew(SVerticalBox);
		ArmoryWeaponRows.Empty();
		ArmoryWeaponRows.Reserve(CalyxRoster::WeaponCount);
		for (int32 i = 0; i < CalyxRoster::WeaponCount; ++i)
		{
			const ECalyxWeapon Weapon = static_cast<ECalyxWeapon>(i);
			FArmoryWeaponRow& Row = ArmoryWeaponRows.AddDefaulted_GetRef();
			Row.Weapon = Weapon;
			Roster->AddSlot().AutoHeight().Padding(FMargin(1.5f, 1.0f))
				[
					Press(Row.Button, &Owner, Style.CellButton, [Weapon](FOwner& To) { To.OnArmoryWeaponClicked(Weapon); },
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(2.0f, 0.0f, 12.0f, 0.0f))
						[ Picture(Style.Item(CalyxGear::WeaponKind(Weapon)), 36.0f, 36.0f) ]
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1.0f)[ Words(Row.NameText, Style.FontSmallBold, P.Ivory) ]
								+ SHorizontalBox::Slot().AutoWidth()[ Words(Row.StatusText, Style.FontMicro, P.IvoryMuted) ]
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1.0f)[ Words(Row.RoleText, Style.FontMicro, P.IvoryMuted) ]
								+ SHorizontalBox::Slot().AutoWidth()[ Words(Row.MasteryText, Style.FontMicro, P.IvorySoft) ]
							]
						])
				];
		}

		TSharedRef<SUniformGridPanel> Skills = SNew(SUniformGridPanel).SlotPadding(FMargin(0.0f, 3.0f, 12.0f, 3.0f));
		for (int32 s = 0; s < CalyxWeapons::SkillSlotCount; ++s)
		{
			Skills->AddSlot(s % 2, s / 2)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[ Words(ArmorySkillNameTexts[s], Style.FontSmallBold, P.Ivory, true) ]
				+ SVerticalBox::Slot().AutoHeight()[ Words(ArmorySkillDescTexts[s], Style.FontMicro, P.IvoryMuted, true) ]
			];
		}

		return SAssignNew(PlayingArmoryPanel, SVerticalBox)
			.Visibility(EVisibility::Collapsed)
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(10.0f, 0.0f, 10.0f, 12.0f))[ Words(ArmoryCampText, Style.FontSmall, P.IvorySoft, true) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(10.0f, 0.0f, 10.0f, 4.0f))[ BuildSectionHead(TEXT("Loadout"), ArmoryTargetText, P.Gold) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))[ Loadout ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(10.0f, 0.0f, 10.0f, 12.0f))[ Words(TEXT("Q swaps the held and stowed weapons in the world."), Style.FontMicro, P.IvoryMuted) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(10.0f, 0.0f, 10.0f, 4.0f))[ BuildSectionHead(TEXT("Weapons"), ArmoryBagCountText, P.IvorySoft) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))[ Roster ]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SAssignNew(ArmoryDetailBorder, SBorder)
				.BorderImage(&Style.Plate)
				.Padding(FMargin(16.0f, 12.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[ Words(ArmoryDetailNameText, Style.FontName, P.Ivory) ]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words(ArmoryDetailStateText, Style.FontSmallBold, P.Verdigris) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))[ Words(ArmoryDetailMetaText, Style.FontSmall, P.IvoryMuted, true) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))[ Words(ArmoryDetailMasteryText, Style.FontSmall, P.Verdigris, true) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 6.0f))[ Words(ArmoryDetailControlsText, Style.FontSmall, P.IvorySoft, true) ]
					+ SVerticalBox::Slot().AutoHeight()[ Skills ]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 8.0f))[ Hairline(Style, WithAlpha(P.GoldSoft, 0.6f)) ]
					+ SVerticalBox::Slot().AutoHeight()[ Words(ArmoryActionTitleText, Style.FontSection, P.Gold) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))[ Words(ArmoryConsequenceText, Style.FontSmall, P.IvorySoft, true) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))[ Words(ArmoryStatDeltaText, Style.FontSmallBold, P.Gold, true) ]
				]
			];
	}

	TSharedRef<SWidget> BuildAppearance()
	{
		using namespace CalyxProfileUI;
		return SAssignNew(PlayingStylePanel, SVerticalBox)
			.Visibility(EVisibility::Collapsed)
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(14.0f, 0.0f, 14.0f, 10.0f))[ Words(StyleCampText, Style.FontBody, Style.Colors.IvorySoft, true) ]
			+ SVerticalBox::Slot().AutoHeight()[ PlayingLookEditor.Build(Style, &Owner, /*bCreator=*/false) ];
	}

	// The one thing to do next, with the way back beside it.
	TSharedRef<SWidget> BuildActionRow(
		TSharedPtr<SHorizontalBox>& Row,
		TSharedPtr<SButton>& MainButton, TSharedPtr<STextBlock>& MainText, TFunction<void(FOwner&)> MainAction,
		TSharedPtr<SButton>& SideButton, const TCHAR* SideLabel, const TCHAR* SideKey, TFunction<void(FOwner&)> SideAction)
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		return SAssignNew(Row, SHorizontalBox)
			.Visibility(EVisibility::Collapsed)
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[ Press(MainButton, &Owner, Style.PrimaryButton, MoveTemp(MainAction), WithKey(Words(MainText, Style.FontPrimary, P.Ivory), TEXT("Enter"), Style, P.GoldSoft)) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
			[ Press(SideButton, &Owner, Style.QuietButton, MoveTemp(SideAction), WithKey(Words(SideLabel, Style.FontSection, P.IvorySoft), SideKey, Style, P.IvoryMuted)) ];
	}

	TSharedRef<SWidget> BuildActions()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		const TSharedRef<SWidget> Rows = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(14.0f, 0.0f, 14.0f, 8.0f))
			[ SAssignNew(CreateKitNote, SBox).Visibility(EVisibility::Collapsed)[ Words(TEXT("Starts with an Arc-Spear, Hunter Bow, woven trail gear and Healing Salves."), Style.FontSmall, P.IvorySoft, true) ] ]
			+ SVerticalBox::Slot().AutoHeight()
			[
				BuildActionRow(CreateActions,
					CreateSubmitBtn, CreateSubmitText, [](FOwner& To) { To.OnCreateSubmit(); },
					CreateBackBtn, TEXT("Slots"), TEXT("Esc"), [](FOwner& To) { To.OnCreateBackToSlots(); })
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				BuildActionRow(ReadyActions,
					ReadyEnterBtn, ReadyEnterText, [](FOwner& To) { To.OnReadyEnter(); },
					ReadyChangeSlotBtn, TEXT("Slots"), TEXT("Esc"), [](FOwner& To) { To.OnReadyChangeSlot(); })
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				BuildActionRow(ArmoryActions,
					ArmoryCommitBtn, ArmoryCommitText, [](FOwner& To) { To.OnArmoryCommitClicked(); },
					ArmoryRevertBtn, TEXT("Revert"), TEXT("R"), [](FOwner& To) { To.OnArmoryRevertClicked(); })
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				BuildActionRow(StyleActions,
					StyleSaveBtn, StyleSaveText, [](FOwner& To) { To.OnSaveStyleClicked(); },
					StyleRevertBtn, TEXT("Revert"), TEXT("R"), [](FOwner& To) { To.OnRevertStyleClicked(); })
			];
		// Playing pages share the sheet's own button, so nothing on them glows red.
		for (const TSharedPtr<SButton>& Button : { ArmoryCommitBtn, StyleSaveBtn }) Button->SetButtonStyle(&Style.SheetPrimaryButton);
		return Rows;
	}

	// Key hints, and a deliberate two-step sign out while playing
	TSharedRef<SWidget> BuildFooter()
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[ Words(FooterHintText, Style.FontMicro, P.IvoryMuted, true) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[ Press(SignOutCancelBtn, &Owner, Style.QuietButton, [](FOwner& To) { To.OnSignOutCancelClicked(); }, Words(TEXT("Keep playing"), Style.FontSmallBold, P.Ivory)) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[ Press(SignOutBtn, &Owner, Style.QuietButton, [](FOwner& To) { To.OnSignOutClicked(); }, Words(SignOutBtnText, Style.FontSmallBold, P.IvoryMuted)) ];
	}

	static const TCHAR* DrawerTitle(const FCalyxProfilePanel::FImpl& State, ECalProfileStep Step, bool bAtCamp)
	{
		if (Step == ECalProfileStep::Create) return TEXT("Create your Seeker");
		if (Step == ECalProfileStep::Ready) return TEXT("Ready to set out");
		switch (State.ActiveTab)
		{
		case CalyxProfileUI::ESheetTab::Armory:     return bAtCamp ? TEXT("Sunreach armory") : TEXT("Armory");
		case CalyxProfileUI::ESheetTab::Appearance: return bAtCamp ? TEXT("Camp styling") : TEXT("Appearance");
		default:                                    return TEXT("Character");
		}
	}

	void SyncNotice(const FNotice& Notice, const FString& Message, bool bError)
	{
		Notice.Border->SetVisibility(Message.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible);
		Notice.Border->SetBorderImage(bError ? &Style.ErrorStreak : &Style.InfoStreak);
		Notice.Text->SetText(FText::FromString(Message));
	}

	void SyncStage(const FCalyxProfilePanel::FImpl& State, ECalProfileStep Step, const FCalProgress& Saved, bool bBusy, bool bDraftActive)
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		if (Step == ECalProfileStep::Create)
		{
			StageNameText->SetText(FText::FromString(State.CreateDraftName.IsEmpty() ? FString(TEXT("Unnamed")) : State.CreateDraftName));
			Say(StageStatusText, TEXT("New Seeker"), P.Gold);
		}
		else
		{
			StageNameText->SetText(FText::FromString(Saved.Name));
			if (bDraftActive) Say(StageStatusText, TEXT("Previewing  \u00B7  R to revert"), P.Gold);
			else if (bBusy) Say(StageStatusText, TEXT("Saving\u2026"), P.Gold);
			else Say(StageStatusText, FString::Printf(TEXT("Level %d"), CalyxGear::Level(Saved.XP)), P.IvorySoft);
		}

		auto Mark = [&](const TSharedPtr<SButton>& Button, const TSharedPtr<STextBlock>& Label, bool bChosen)
		{
			Button->SetButtonStyle(bChosen ? &Style.TabChosenButton : &Style.TabButton);
			Label->SetColorAndOpacity(bChosen ? P.Gold : P.IvorySoft);
		};
		Mark(CamFullBtn, CamFullText, State.CamPreset == ECamPreset::Full);
		Mark(CamTorsoBtn, CamTorsoText, State.CamPreset == ECamPreset::Torso);
		Mark(CamFaceBtn, CamFaceText, State.CamPreset == ECamPreset::Face);

		const bool bHelmetHidden = (Step == ECalProfileStep::Create)
			? State.CreateDraftLook.bHideHelmet
			: (State.DraftKind == EDraftKind::Style ? State.DraftStyle.bHideHelmet : Saved.Look.bHideHelmet);
		CamHelmetText->SetText(FText::FromString(bHelmetHidden ? TEXT("Helmet hidden") : TEXT("Helmet shown")));
		Mark(CamHelmetBtn, CamHelmetText, bHelmetHidden);
	}

	void SyncChoose(const FCalyxProfilePanel::FImpl& State, bool bBusy)
	{
		const CalyxProfileUI::FPalette& P = Style.Colors;
		for (int32 i = 0; i < ChooseSlotButtons.Num(); ++i)
		{
			const bool bChosen = (i + 1 == State.SelectedChooseSlot);
			ChooseSlotButtons[i]->SetEnabled(!bBusy);
			ChooseSlotButtons[i]->SetButtonStyle(bChosen ? &Style.NumeralChosenButton : &Style.NumeralButton);
			ChooseSlotLabels[i]->SetFont(bChosen ? Style.FontPrimary : Style.FontNumeral);
			ChooseSlotLabels[i]->SetColorAndOpacity(bChosen ? P.Gold : P.IvoryMuted);
		}
		ChooseOpenBtn->SetEnabled(!bBusy);
		ChooseOpenText->SetText(FText::FromString(FString::Printf(TEXT("Open slot %d"), State.SelectedChooseSlot)));
		ChooseSettingsBtn->SetEnabled(!bBusy);
		ChooseExitCancelBtn->SetVisibility(State.bExitConfirm ? EVisibility::Visible : EVisibility::Collapsed);
		CalyxProfileUI::Say(ChooseExitText, State.bExitConfirm ? TEXT("Confirm exit") : TEXT("Exit game"), State.bExitConfirm ? P.Gold : P.Ivory);
	}

	void SyncCreate(const FCalyxProfilePanel::FImpl& State, bool bBusy)
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		SyncCreateNameText(State.CreateDraftName);

		FString Clean, Key, Err;
		const bool bNameOk = CalyxGear::CheckName(State.CreateDraftName, Clean, Key, Err);
		if (State.CreateDraftName.IsEmpty()) Say(CreateNameHintText, TEXT("Letters, spaces, an apostrophe or a hyphen."), P.IvoryMuted);
		else if (bNameOk) Say(CreateNameHintText, FString::Printf(TEXT("%s is ready to use."), *Clean), P.Verdigris);
		else Say(CreateNameHintText, Err.IsEmpty() ? FString(TEXT("Name must be 3\u201320 letters.")) : Err, P.Ember);

		CreateLookEditor.Sync(Style, State.CreateDraftLook, State.CreatePresetIndex, State.CreateFocusedRow, /*bAllowBodyTraits=*/true, bBusy);
		CreateSubmitBtn->SetEnabled(!bBusy && bNameOk);
		CreateSubmitText->SetText(FText::FromString(bBusy ? TEXT("Creating\u2026") : TEXT("Create Seeker")));
		CreateBackBtn->SetEnabled(!bBusy);
	}

	static float LevelFraction(int32 XP, int32 Level)
	{
		if (Level >= CalyxGear::MaxLevel) return 1.0f;
		const int32 From = CalyxGear::LevelXP(Level), To = CalyxGear::LevelXP(Level + 1);
		return To <= From ? 1.0f : FMath::Clamp(float(XP - From) / float(To - From), 0.0f, 1.0f);
	}

	static FString LevelDetail(int32 XP, int32 Level)
	{
		return Level >= CalyxGear::MaxLevel
			? FString(TEXT("Max level"))
			: FString::Printf(TEXT("%d / %d XP"), XP, CalyxGear::LevelXP(Level + 1));
	}

	void SyncReady(const FCalProgress& Saved, ECalyxWeapon ActiveWeapon, bool bBusy)
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		const int32 Level = CalyxGear::Level(Saved.XP);
		ReadyProgress.Set(LevelFraction(Saved.XP, Level));
		ReadyNameText->SetText(FText::FromString(Saved.Name));
		ReadyLevelText->SetText(FText::FromString(FString::Printf(TEXT("Level %d"), Level)));
		ReadyXpDetailText->SetText(FText::FromString(FString::Printf(
			TEXT("%s  \u00B7  %d Shards  \u00B7  %d Salvage  \u00B7  Pack %d/%d"),
			*LevelDetail(Saved.XP, Level), Saved.Shards, Saved.Salvage, CalyxGear::BagCount(Saved), CalyxGear::BagSize)));

		const ECalyxWeapon PrimaryW = CalyxGear::WeaponAt(Saved, false);
		const ECalyxWeapon SecondaryW = CalyxGear::WeaponAt(Saved, true);
		ReadyWeaponsText->SetText(FText::FromString(FString::Printf(
			TEXT("%s, mastery %d  \u00B7  %s, mastery %d%s"),
			CalyxRoster::Label(PrimaryW), CalyxGear::Mastery(CalyxGear::WeaponXP(Saved, PrimaryW)),
			CalyxRoster::Label(SecondaryW), CalyxGear::Mastery(CalyxGear::WeaponXP(Saved, SecondaryW)),
			Saved.Look.bHideHelmet ? TEXT("  \u00B7  Helmet hidden") : TEXT(""))));

		for (int32 i = 0; i < ReadyArmorTexts.Num(); ++i)
		{
			const FCalItemRow* Row = CalyxGear::Worn(Saved, ArmorSlots[i]);
			if (!Row)
			{
				Say(ReadyArmorTexts[i], TEXT("Base layer"), P.IvoryMuted);
				continue;
			}
			const FCalItemInfo& Info = CalyxGear::Info(Row->Kind);
			FString Line = FString::Printf(TEXT("%s  \u00B7  %s, %d armor"), *CalyxGear::Title(*Row), WeightName(Info.Weight), CalyxGear::Armor(*Row));
			if (Info.Sockets > 0) Line += FString::Printf(TEXT("  \u00B7  %s"), *CoilCount(Row->Coils.Num(), Info.Sockets));
			Say(ReadyArmorTexts[i], Line, CalyxGear::QualityColor(CalyxGear::Quality(*Row)));
		}

		ReadyStatsText->SetText(FText::FromString(BuildPrimaryStatsLine(CalyxGear::Stats(Saved, ActiveWeapon))));
		ReadyEnterText->SetText(FText::FromString(TEXT("Enter world")));
		ReadyEnterBtn->SetEnabled(!bBusy);
		ReadyChangeSlotBtn->SetEnabled(!bBusy);
	}

	void SyncTabs(const FCalyxProfilePanel::FImpl& State, const UCalyxProfileComponent& Profile)
	{
		const CalyxProfileUI::FPalette& P = Style.Colors;
		for (int32 i = 0; i < int32(UE_ARRAY_COUNT(Tabs)); ++i)
		{
			const bool bChosen = int32(State.ActiveTab) == i;
			Tabs[i].Button->SetButtonStyle(bChosen ? &Style.TabChosenButton : &Style.TabButton);
			Tabs[i].Text->SetColorAndOpacity(bChosen ? P.Gold : P.IvorySoft);
		}
		const bool bAtCamp = Profile.AtCamp();
		CalyxProfileUI::Say(CampText, bAtCamp ? TEXT("At Sunreach camp") : TEXT("In the field"), bAtCamp ? P.Verdigris : P.IvoryMuted);
	}

	void SyncIcon(const TSharedPtr<SImage>& Icon, CalyxProfileUI::EArt Which, const FLinearColor& Tint)
	{
		Icon->SetVisibility(EVisibility::HitTestInvisible);
		Icon->SetImage(Style.Icon(Which));
		Icon->SetColorAndOpacity(Tint);
	}

	static int32 SkillsKnown(const UCalyxProfileComponent& Profile, ECalyxWeapon Weapon, int32 WeaponXP)
	{
		int32 Known = 0;
		for (int32 i = 0; i < CalyxWeapons::SkillSlotCount; ++i)
		{
			if (Profile.AllowsSkill(Weapon, i) || CalyxGear::SkillUnlocked(WeaponXP, i)) ++Known;
		}
		return Known;
	}

	static FString MasteryLine(const UCalyxProfileComponent& Profile, const FCalProgress& Saved, ECalyxWeapon Weapon)
	{
		const int32 WeaponXP = CalyxGear::WeaponXP(Saved, Weapon);
		return FString::Printf(TEXT("Mastery %d, %d of %d skills"), CalyxGear::Mastery(WeaponXP), SkillsKnown(Profile, Weapon, WeaponXP), CalyxWeapons::SkillSlotCount);
	}

	void SyncPlayingGear(
		const FCalyxProfilePanel::FImpl& State,
		const UCalyxProfileComponent& Profile,
		const FCalProgress& Saved,
		ECalyxWeapon ActiveWeapon,
		bool bBusy)
	{
		using namespace CalyxProfileUI;
		const int32 Lv = CalyxGear::Level(Saved.XP);
		GearProgress.Set(LevelFraction(Saved.XP, Lv));
		GearLevelText->SetText(FText::FromString(FString::Printf(TEXT("Level %d"), Lv)));
		GearXpText->SetText(FText::FromString(LevelDetail(Saved.XP, Lv)));
		GearShardsText->SetText(FText::AsNumber(Saved.Shards));
		GearSalvageText->SetText(FText::AsNumber(Saved.Salvage));
		GearBagCountText->SetText(FText::FromString(FString::Printf(TEXT("%d of %d"), CalyxGear::BagCount(Saved), CalyxGear::BagSize)));

		const bool bTryingOn = State.bPreviewActive && State.DraftKind == EDraftKind::EquipItem;
		const bool bTryingWithout = State.bPreviewActive && State.DraftKind == EDraftKind::UnequipSlot;
		const FCalItemRow* DraftRow = bTryingOn ? CalyxGear::Find(Saved, State.DraftItemId) : nullptr;

		for (int32 i = 0; i < EquipTiles; ++i)
		{
			const ECalSlot Slot = EquipOrder[i];
			const FCalItemRow* Row = CalyxGear::Worn(Saved, Slot);
			SCalyxItemTile::FFace Face;
			Face.bChosen = State.SelectedEquipSlot == Slot || (Row && State.SelectedItemId == Row->Id);
			Face.bTrying = (DraftRow || bTryingWithout) && State.DraftSlot == Slot;
			Face.bFaded = Face.bTrying && bTryingWithout;
			Face.Row = Face.bTrying && DraftRow ? DraftRow : Row; // the piece she is trying on shows in its slot
			Face.Empty = SlotLabel(Slot);
			Face.Outline = FProfileArt::ForSlot(Slot);
			Tiles[i]->Show(Face);
		}

		// Pack items keep their saved order.
		int32 Cell = EquipTiles;
		for (const FCalItemRow& Row : Saved.Items)
		{
			if (Row.Equipped != ECalSlot::None || Row.Kind == ECalItem::None || Cell >= SheetTiles) continue;
			const int32 Needs = CalyxGear::IsGear(Row.Kind) ? CalyxGear::RequiredLevel(Row) : CalyxGear::Info(Row.Kind).Level;
			SCalyxItemTile::FFace Face;
			Face.Row = &Row;
			Face.Needs = Needs > Lv ? Needs : 0;
			if (Face.Needs == 0 && IsWearable(Saved, Row))
			{
				const FCalItemRow* Rival = WornRival(Saved, Row);
				Face.bBetter = CalyxGear::ItemLevel(Row) > (Rival ? CalyxGear::ItemLevel(*Rival) : 0);
			}
			Face.bChosen = State.SelectedItemId == Row.Id;
			Face.bTrying = &Row == DraftRow;
			Tiles[Cell++]->Show(Face);
		}
		for (; Cell < SheetTiles; ++Cell)
		{
			SCalyxItemTile::FFace Face;
			Face.bChosen = State.KeyboardGridIndex == Cell;
			Tiles[Cell]->Show(Face);
		}

		SyncInspector(State, Profile, Saved, ActiveWeapon, bBusy, Lv);
		SyncTip(State, Saved, ActiveWeapon);
	}

	// Shares the drawer's height between the pack and the chosen item, and stands the doll in what is left of the stage.
	void FitSheet()
	{
		using namespace CalyxProfileUI;
		Doll = FDollLayout(ViewCached, DrawerWidthCached);
		DollRoot->SetWidthOverride(Doll.Stage);
		constexpr float Chrome = 322.0f; // margins, header, tabs, level line, pack heading and footer
		const float Free = ViewCached.Y - Chrome, Inside = DrawerWidthCached - 46.0f;
		const float Wanted = FMath::Clamp(Free * 0.52f, 210.0f, 400.0f); // room for every stat of a full comparison
		const float Side = FMath::FloorToFloat(FMath::Clamp(FMath::Min(Inside / BagCols, (Free - Wanted - PackPad * 2.0f) / BagRows) - 6.0f, 44.0f, 90.0f));
		for (const TSharedPtr<SBox>& Cell : PackCells)
		{
			Cell->SetWidthOverride(Side);
			Cell->SetHeightOverride(Side);
		}
		InspectorHeight = FMath::Max(200.0f, Free - (Side + 6.0f) * BagRows - PackPad * 2.0f);
		FitInspector(bInspectorGrows);
	}

	// A retune's question and its choice show everything at once. At a large interface size the pack scrolls to make the room.
	void FitInspector(bool bGrows)
	{
		bInspectorGrows = bGrows;
		InspectorRoot->SetHeightOverride(bGrows ? FOptionalSize() : FOptionalSize(InspectorHeight));
		InspectorRoot->SetMinDesiredHeight(bGrows ? FOptionalSize(InspectorHeight) : FOptionalSize());
	}

	// Keeps the chosen cell and the highlighted coil change in view when the selection moves.
	void FollowGearSelection(const FCalyxProfilePanel::FImpl& State, const CalyxProfileUI::FUiSyncKey& Prev)
	{
		const bool bReopened = !Prev.bValid || !Prev.bSheetOpen || Prev.ActiveTab != State.ActiveTab;
		const bool bMoved = bReopened
			|| Prev.KeyboardGridIndex != State.KeyboardGridIndex
			|| Prev.SelectedItemId != State.SelectedItemId
			|| Prev.SelectedEquipSlot != State.SelectedEquipSlot;
		if (bMoved)
		{
			if (State.KeyboardGridIndex >= CalyxProfileUI::EquipTiles && State.KeyboardGridIndex < CalyxProfileUI::SheetTiles)
			{
				BodyScrollBox->ScrollDescendantIntoView(Tiles[State.KeyboardGridIndex], true, EDescendantScrollDestination::IntoView);
			}
			DetailScrollBox->ScrollToStart();
		}
		if (State.SocketMode != CalyxProfileUI::ESocketActionMode::None
			&& (State.SocketMode != Prev.SocketMode || State.SocketChoiceIndex != Prev.SocketChoiceIndex)
			&& SocketActionBtns.IsValidIndex(State.SocketChoiceIndex))
		{
			DetailScrollBox->ScrollDescendantIntoView(SocketActionBtns[State.SocketChoiceIndex], true, EDescendantScrollDestination::IntoView);
		}
	}

	// Her gear with this piece on. Ignores the level it needs, so a better find can still be compared.
	static FCalProgress Wearing(const FCalProgress& Saved, const FCalItemRow& Row)
	{
		const FCalItemRow* Rival = CalyxProfileUI::WornRival(Saved, Row);
		const ECalSlot Slot = Rival ? Rival->Equipped : CalyxGear::Info(Row.Kind).Slot;
		FCalProgress Then = Saved;
		for (FCalItemRow& Each : Then.Items)
		{
			if (Each.Id == Row.Id) Each.Equipped = Slot;
			else if (Each.Equipped == Slot) Each.Equipped = ECalSlot::None;
		}
		return Then;
	}

	// A weapon is judged in her hand, even while it is the stowed one.
	static ECalyxWeapon JudgedWith(const FCalItemRow& Row, ECalyxWeapon ActiveWeapon)
	{
		ECalyxWeapon Weapon = ActiveWeapon;
		CalyxProfileUI::TryWeaponFromItem(Row.Kind, Weapon);
		return Weapon;
	}

	void SyncTip(const FCalyxProfilePanel::FImpl& State, const FCalProgress& Saved, ECalyxWeapon ActiveWeapon)
	{
		using namespace CalyxProfileUI;
		const int32 Index = State.HoverTile;
		const FCalItemRow* Row = State.BusyOnSheet() ? nullptr : TileRow(Saved, Index);
		// The card below the pack already says everything about the chosen item, and she is trying it on behind this one.
		if (!Row || (Index >= EquipTiles && Row->Id == State.SelectedItemId))
		{
			TipBox->SetVisibility(EVisibility::Collapsed);
			return;
		}

		const ECalyxWeapon Judged = JudgedWith(*Row, ActiveWeapon);
		const FCalGearStats Now = CalyxGear::Stats(Saved, Judged);
		const FCalItemRow* Rival = WornRival(Saved, *Row);
		const bool bWearable = IsWearable(Saved, *Row);
		FTipLines Changes;
		if (bWearable) CompareStats(Style.Colors, Now, CalyxGear::Stats(Wearing(Saved, *Row), Judged), Changes);

		FString Help;
		if (bWearable && CalyxGear::Level(Saved.XP) < CalyxGear::RequiredLevel(*Row)) Help = CalyxGear::IsWeapon(Row->Kind) ? FString() : FString(TEXT("Click to try on"));
		else if (bWearable) Help = CalyxGear::IsWeapon(Row->Kind) ? TEXT("Right-click to equip") : TEXT("Click to try on  \u00B7  Right-click to wear");
		else if (CalyxGear::IsWeapon(Row->Kind)) Help = TEXT("Right-click to open the armory");
		else if (Row->Equipped != ECalSlot::None) Help = TEXT("Right-click to take off");
		else if (CalyxGear::IsCoil(Row->Kind)) Help = TEXT("Right-click to fit into a socket");
		else if (Row->Kind == ECalItem::HealingSalve) Help = TEXT("Right-click to use");
		HoverCard.Show(Style, nullptr, Saved, Now, *Row, Changes, Rival ? TEXT("If you wear this instead") : TEXT("If you wear this"), Help);
		WornCard.Root->SetVisibility(Rival ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
		if (Rival) WornCard.Show(Style, TEXT("Worn now"), Saved, Now, *Rival, {}, TEXT(""), FString());

		// Beside the drawer for the pack, so the cells stay in view. On the outer side of a worn slot, so she does.
		TipBox->SetVisibility(EVisibility::HitTestInvisible);
		TipCards->SlatePrepass(CurrentScale);
		const FVector2f Size = TipCards->GetDesiredSize();
		const FGeometry& Here = Tiles[Index]->GetCachedGeometry();
		const FGeometry& All = Sheet->GetCachedGeometry();
		const FVector2f Near = All.AbsoluteToLocal(Here.GetAbsolutePositionAtCoordinates(FVector2f::ZeroVector));
		const FVector2f Far = All.AbsoluteToLocal(Here.GetAbsolutePositionAtCoordinates(FVector2f::UnitVector));
		constexpr float Space = 10.0f;
		float X = Near.X - Space - Size.X;
		if (Index >= EquipTiles) X = ViewCached.X - 24.0f - DrawerWidthCached - Size.X + 12.0f;
		else if (X < Space || Near.X > Doll.Center * Doll.Scale) X = Far.X + Space;
		const float Y = FMath::Clamp(Near.Y, 12.0f, FMath::Max(12.0f, ViewCached.Y - Size.Y - 12.0f));
		TipBox->SetPadding(FMargin(FMath::Max(Space, X), Y, 0.0f, 0.0f));
	}

	void SyncStats(const UCalyxProfileComponent& Profile, const FCalProgress& Saved, const FCalProgress& Then, ECalyxWeapon ActiveWeapon, const FCalGearStats& Now, const FCalGearStats& Next)
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		const int32 Level = CalyxGear::AverageItemLevel(Saved), NextLevel = CalyxGear::AverageItemLevel(Then);
		Say(ItemLevelText, FString::FromInt(NextLevel), NextLevel == Level ? P.Gold : Verdict(P, NextLevel - Level));
		StatsHeldText->SetText(FText::FromString(FString::Printf(TEXT("Holding the %s"), CalyxRoster::Label(ActiveWeapon))));

		int32 At = 0;
		auto Put = [&](const FString& Value, const FString& Change, int32 Good)
		{
			FStatRow& Row = StatRows[At++];
			Say(Row.Value, Value, Change.IsEmpty() ? P.Ivory : Verdict(P, Good));
			Say(Row.Change, Change, Verdict(P, Good));
		};
		auto Whole = [&](int32 From, int32 To)
		{
			Put(FString::FromInt(To), From == To ? FString() : Signed(FString::FromInt(FMath::Abs(To - From)), To > From), To - From);
		};
		auto Scale = [&](float From, float To, int32 Good)
		{
			const float Difference = To - From;
			const bool bSame = FMath::Abs(Difference) < 0.0005f;
			Put(Percent(To), bSame ? FString() : Signed(Percent(FMath::Abs(Difference)), Difference > 0.0f), Difference > 0.0f ? Good : -Good);
		};
		Whole(Now.Armor, Next.Armor);
		Scale(Now.DamageTaken, Next.DamageTaken, -1);
		Whole(Now.Power, Next.Power);
		Scale(Now.WeakScale, Next.WeakScale, 1);
		Scale(Now.TearScale, Next.TearScale, 1);
		Scale(Now.FrostScale, Next.FrostScale, 1);
		Scale(Now.HealingScale, Next.HealingScale, 1);
		Scale(Now.RegenScale, Next.RegenScale, 1);
		Scale(Now.CooldownScale, Next.CooldownScale, -1);
		for (const bool bSecondary : { false, true })
		{
			const ECalyxWeapon Weapon = CalyxGear::WeaponAt(Saved, bSecondary);
			const int32 WeaponXP = CalyxGear::WeaponXP(Saved, Weapon);
			StatRows[At].Label->SetText(FText::FromString(CalyxRoster::Label(Weapon)));
			Put(FString::Printf(TEXT("%d  \u00B7  %d/%d skills"), CalyxGear::Mastery(WeaponXP), SkillsKnown(Profile, Weapon, WeaponXP), CalyxWeapons::SkillSlotCount), FString(), 0);
		}
	}

	void SyncInspector(
		const FCalyxProfilePanel::FImpl& State,
		const UCalyxProfileComponent& Profile,
		const FCalProgress& Saved,
		ECalyxWeapon ActiveWeapon,
		bool bBusy,
		int32 PlayerLevel)
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		const FCalGearStats SavedStats = CalyxGear::Stats(Saved, ActiveWeapon);
		const ECalyxWeapon PrimaryW = CalyxGear::WeaponAt(Saved, false);
		const ECalyxWeapon SecondaryW = CalyxGear::WeaponAt(Saved, true);
		const bool bSecondaryHeld = (ActiveWeapon == SecondaryW && PrimaryW != SecondaryW);

		PrimaryBtnAction = 0;
		SecondaryBtnAction = 0;
		bInspOpenArmorySecondary = bSecondaryHeld;
		InspOpenArmoryWeapon = ActiveWeapon;
		for (const TSharedPtr<SButton>& Button : { InspPrimaryBtn, InspSecondaryBtn, InspSocketsBtn, InspScrapBtn }) Button->SetVisibility(EVisibility::Collapsed);
		for (const TSharedPtr<SButton>& Button : SocketActionBtns) Button->SetVisibility(EVisibility::Collapsed);
		for (const TSharedPtr<STextBlock>& Text : { InspMetaText, InspSkillsText, InspReqErrorText, SocketHeadText, ForgeNoteText }) Text->SetVisibility(EVisibility::Collapsed);
		InspChangeBox->SetVisibility(EVisibility::Collapsed);
		SocketConfirmBorder->SetVisibility(EVisibility::Collapsed);
		ConfirmPrice.Box->SetVisibility(EVisibility::Collapsed);
		RetuneChoice->SetVisibility(EVisibility::Collapsed);
		HoldRow->SetVisibility(EVisibility::Collapsed);
		HoldHeadText->SetVisibility(EVisibility::Collapsed);
		if (bInspectorGrows) FitInspector(false);
		ItemActions->SetVisibility(EVisibility::SelfHitTestInvisible);
		ForgeActions->SetVisibility(EVisibility::Collapsed);
		InspDetail->SetVisibility(EVisibility::HitTestInvisible);
		InspectorBorder->SetBorderImage(&Style.PackTray);

		auto Write = [](const TSharedPtr<STextBlock>& Text, const FString& Value, const FLinearColor& Color)
		{
			Text->SetVisibility(Value.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible);
			Say(Text, Value, Color);
		};
		auto Offer = [&](const TSharedPtr<SButton>& Button, const TSharedPtr<STextBlock>& Label, const TCHAR* Text, bool bAllowed)
		{
			Button->SetVisibility(EVisibility::Visible);
			Button->SetEnabled(bAllowed && !bBusy);
			Say(Label, Text, bAllowed && !bBusy ? P.Ivory : WithAlpha(P.IvoryMuted, 0.7f));
		};

		const FCalItemRow* SelRow = State.SelectedRow(Saved);
		if (!SelRow)
		{
			const ECalSlot Slot = State.SelectedEquipSlot;
			InspIconBox->SetVisibility(Slot != ECalSlot::None ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
			if (Slot != ECalSlot::None)
			{
				SCalyxItemTile::FFace Face;
				Face.Empty = TEXT("");
				Face.Outline = FProfileArt::ForSlot(Slot);
				InspTile->Show(Face);
			}
			Say(InspNameText, Slot != ECalSlot::None ? FString::Printf(TEXT("%s: nothing worn"), SlotLabel(Slot)) : FString(TEXT("Nothing chosen")), P.IvorySoft);
			InspQualityText->SetText(FText::GetEmpty());
			InspStateText->SetText(FText::GetEmpty());
			Write(InspMetaText, TEXT("Choose armor in your pack to try it on and compare its stats before you commit."), P.IvoryMuted);
			InspBody.Set({});
			SyncStats(Profile, Saved, Saved, ActiveWeapon, SavedStats, SavedStats);
			return;
		}

		const FCalItemRow& Item = *SelRow;
		const FCalItemInfo& Info = CalyxGear::Info(Item.Kind);
		const bool bEquipped = Item.Equipped != ECalSlot::None;
		const bool bIsCoil = CalyxGear::IsCoil(Item.Kind);
		const bool bIsGear = CalyxGear::IsGear(Item.Kind);
		ECalyxWeapon SelWeapon = ECalyxWeapon::Spear;
		const bool bIsWeaponItem = TryWeaponFromItem(Item.Kind, SelWeapon);
		const bool bWearable = IsWearable(Saved, Item);

		// Strict draft classification: an EquipItem draft can never masquerade as a Removal draft once equipped.
		const bool bIsPreviewingEquip = State.bPreviewActive && !bEquipped && State.DraftKind == EDraftKind::EquipItem && State.DraftItemId == Item.Id;
		const bool bIsPreviewingRemove = State.bPreviewActive && bEquipped && State.DraftKind == EDraftKind::UnequipSlot && State.DraftSlot == Item.Equipped;

		const int32 Needs = bIsGear ? CalyxGear::RequiredLevel(Item) : Info.Level;
		InspIconBox->SetVisibility(EVisibility::HitTestInvisible);
		{
			SCalyxItemTile::FFace Face;
			Face.Row = &Item;
			Face.Needs = Needs > PlayerLevel ? Needs : 0;
			InspTile->Show(Face);
		}
		Say(InspNameText, CalyxGear::Title(Item), CalyxGear::QualityColor(CalyxGear::Quality(Item)));
		InspQualityText->SetText(FText::FromString(QualityLine(Item)));

		if (bIsPreviewingEquip) Say(InspStateText, TEXT("Trying it on"), P.Gold);
		else if (bIsPreviewingRemove) Say(InspStateText, TEXT("Trying without it"), P.Gold);
		else if (bEquipped && bIsWeaponItem)
		{
			const bool bHeld = (Item.Equipped == ECalSlot::Secondary) == bSecondaryHeld;
			Say(InspStateText, bHeld ? TEXT("In hand") : TEXT("Stowed"), bHeld ? P.Verdigris : P.IvorySoft);
		}
		else Say(InspStateText, bEquipped ? TEXT("Worn") : TEXT("In pack"), bEquipped ? P.Verdigris : P.IvoryMuted);

		FString Meta = PlaceLine(Item);
		if (const FString Build = BuildLine(Item); !Build.IsEmpty()) Meta += TEXT("  \u00B7  ") + Build;
		if (bIsCoil) Meta = TEXT("Fits a weapon or chest socket");
		Write(InspMetaText, Meta, P.IvorySoft);

		FTipLines Body;
		DescribeItem(P, Saved, SavedStats, Item, Body);

		if (bIsWeaponItem)
		{
			const int32 WeaponXP = CalyxGear::WeaponXP(Saved, SelWeapon);
			Write(InspSkillsText, FString::Printf(TEXT("Mastery %d  \u00B7  %s"), CalyxGear::Mastery(WeaponXP), *BuildWeaponSkillsLine(Profile, SelWeapon, WeaponXP)), P.IvoryMuted);
		}

		// What would change, and the stats block beside her while it is on trial.
		TOptional<FCalProgress> Shown;
		FCalGearStats ShownStats = SavedStats;
		if (bWearable || bIsPreviewingRemove)
		{
			FCalProgress Then = Saved;
			if (bWearable) Then = Wearing(Saved, Item);
			else for (FCalItemRow& Each : Then.Items) if (Each.Id == Item.Id) Each.Equipped = ECalSlot::None;
			const ECalyxWeapon Judged = JudgedWith(Item, ActiveWeapon);
			FTipLines Changes;
			CompareStats(P, CalyxGear::Stats(Saved, Judged), CalyxGear::Stats(Then, Judged), Changes);
			InspChangeBox->SetVisibility(EVisibility::HitTestInvisible);
			InspCompareText->SetText(FText::FromString(bIsPreviewingRemove ? TEXT("Without it") : WornRival(Saved, Item) ? TEXT("Against what you wear") : TEXT("If you wear it")));
			InspChanges.Set(Changes);
			if (bIsPreviewingEquip || bIsPreviewingRemove)
			{
				ShownStats = CalyxGear::Stats(Then, ActiveWeapon);
				Shown = MoveTemp(Then);
			}
		}

		// What to do with it
		if (Item.Kind == ECalItem::HealingSalve)
		{
			FCalProgress Test = Saved;
			FString Error;
			const bool bUsable = CalyxGear::UseSalve(Test, Error);
			PrimaryBtnAction = 3;
			Offer(InspPrimaryBtn, InspPrimaryText, TEXT("Use salve"), bUsable);
			if (!bUsable) Write(InspReqErrorText, Error, P.Worse);
			Write(ForgeNoteText, FString::Printf(TEXT("Press %s to use one at any time."), *CalyxPrefs::Get(Profile.GetWorld()).KeyLabel(ECalBind::Salve)), P.IvoryMuted);
		}
		else if (Item.Kind == ECalItem::Sunleaf)
		{
			Write(ForgeNoteText, FString::Printf(TEXT("Close your pack at Nell's forge and press %s for the recipe."), *CalyxPrefs::Get(Profile.GetWorld()).KeyLabel(ECalBind::Workshop)), P.IvoryMuted);
		}
		else if (bWearable)
		{
			FCalProgress Test = Saved;
			FString Error;
			const bool bCanEquip = CalyxGear::Equip(Test, Item.Id, true, Error);
			PrimaryBtnAction = 1;
			Offer(InspPrimaryBtn, InspPrimaryText, bIsPreviewingEquip ? TEXT("Wear it") : TEXT("Equip"), bCanEquip);
			if (!bCanEquip) Write(InspReqErrorText, Error, P.Worse);
			if (bIsPreviewingEquip)
			{
				SecondaryBtnAction = 1;
				Offer(InspSecondaryBtn, InspSecondaryText, TEXT("Put back"), true);
			}
		}
		else if (bIsWeaponItem)
		{
			PrimaryBtnAction = 4;
			InspOpenArmoryWeapon = SelWeapon;
			if (bEquipped) bInspOpenArmorySecondary = Item.Equipped == ECalSlot::Secondary;
			Offer(InspPrimaryBtn, InspPrimaryText, bEquipped ? TEXT("Change weapon") : TEXT("Open armory"), true);
			if (!bEquipped) Write(InspReqErrorText, Profile.AtCamp() ? TEXT("Another weapon type. Take it up at the armory here in camp.") : TEXT("Another weapon type. Take it up at the Sunreach camp armory."), P.Gold);
		}
		else if (bEquipped)
		{
			FCalProgress Test = Saved;
			FString Error;
			const bool bCanRemove = CalyxGear::Equip(Test, Item.Id, false, Error);
			PrimaryBtnAction = 2;
			Offer(InspPrimaryBtn, InspPrimaryText, TEXT("Take off"), bCanRemove);
			if (!bCanRemove) Write(InspReqErrorText, Error, P.Worse);
			SecondaryBtnAction = bIsPreviewingRemove ? 1 : 2;
			if (bIsPreviewingRemove || bCanRemove) Offer(InspSecondaryBtn, InspSecondaryText, bIsPreviewingRemove ? TEXT("Put back") : TEXT("Try without"), true);
		}

		// With nothing to compare, the sockets and the level it asks for stand in that column.
		const int32 Split = CalyxGear::IsGear(Item.Kind) ? int32(CalyxGear::Armor(Item) > 0) + int32(CalyxGear::Power(Item) > 0) + Item.Affixes.Num() : Body.Num();
		if (InspChangeBox->GetVisibility() == EVisibility::Collapsed && Split < Body.Num())
		{
			InspBody.Set(MakeArrayView(Body).Left(Split));
			InspChanges.Set(MakeArrayView(Body).RightChop(Split));
			InspCompareText->SetVisibility(EVisibility::Collapsed);
			InspChangeBox->SetVisibility(EVisibility::HitTestInvisible);
		}
		else
		{
			InspBody.Set(Body);
			InspCompareText->SetVisibility(EVisibility::HitTestInvisible);
		}

		if (bIsGear)
		{
			if (Info.Sockets > 0) Offer(InspSocketsBtn, InspSocketsText, TEXT("Sockets"), true);
			if (!bEquipped && Item.Pending.Num() == 0) Offer(InspScrapBtn, InspScrapText, TEXT("Scrap"), true);
			if (Item.Pending.Num() == 0) SyncForge(Profile, Saved, Item, bWearable, bBusy);
			else if (!State.BusyOnSheet())
			{
				// Only this decision, and what can be done with the piece meanwhile.
				InspDetail->SetVisibility(EVisibility::Collapsed);
				InspSkillsText->SetVisibility(EVisibility::Collapsed);
				RetuneChoice->SetVisibility(EVisibility::SelfHitTestInvisible);
				FitInspector(true);
				OldStatsText->SetText(FText::FromString(BonusLines(Item.Affixes)));
				NewStatsText->SetText(FText::FromString(BonusLines(Item.Pending)));
				KeepOldBtn->SetEnabled(!bBusy);
				TakeNewBtn->SetEnabled(!bBusy);
				Write(ForgeNoteText, TEXT("Choose one before this piece is tempered, retuned or scrapped."), P.IvorySoft);
			}
		}

		// Coil changes, each confirmed before anything is spent
		TArray<FSocketChoice> SocketChoices;
		const bool bSocketFlow = State.SocketMode != ESocketActionMode::None;
		if (bIsCoil || (bSocketFlow && Info.Sockets > 0)) BuildSocketChoices(Saved, Item, ActiveWeapon, SocketChoices);

		if (bIsCoil && SocketChoices.Num() == 0)
		{
			Write(InspReqErrorText, TEXT("No socketable weapon or chest armor available."), P.Worse);
		}
		else if (SocketChoices.Num() > 0)
		{
			const bool bPicking = State.SocketMode == ESocketActionMode::PickChoice;
			const int32 HighlightIdx = FMath::Clamp(State.SocketChoiceIndex, 0, SocketChoices.Num() - 1);
			Write(SocketHeadText, bPicking ? (bIsCoil ? TEXT("Choose where it goes") : TEXT("Choose a coil change")) : (bSocketFlow ? TEXT("Confirm the change below") : TEXT("Fit it into  \u00B7  Click or Enter")), P.Gold);
			if (bSocketFlow)
			{
				InspDetail->SetVisibility(EVisibility::Collapsed);
				InspSkillsText->SetVisibility(EVisibility::Collapsed);
				ForgeActions->SetVisibility(EVisibility::Collapsed);
				ForgeNoteText->SetVisibility(EVisibility::Collapsed);
				// Enter reviews the coil now, so the item's own actions step aside.
				for (const TSharedPtr<SButton>& Button : { InspPrimaryBtn, InspSocketsBtn, InspScrapBtn }) Button->SetVisibility(EVisibility::Collapsed);
				SecondaryBtnAction = 3;
				Offer(InspSecondaryBtn, InspSecondaryText, TEXT("Cancel"), true);
			}
			for (int32 i = 0; i < SocketChoices.Num() && i < SocketActionBtns.Num(); ++i)
			{
				const FSocketChoice& Choice = SocketChoices[i];
				const bool bIsFocusedChoice = bSocketFlow && i == HighlightIdx;
				SocketActionBtns[i]->SetVisibility(EVisibility::Visible);
				SocketActionBtns[i]->SetEnabled(!bBusy && Choice.bLegal);
				SocketActionBtns[i]->SetButtonStyle(bIsFocusedChoice ? &Style.CellChosenButton : &Style.CellFilledButton);
				Say(SocketActionTexts[i], Choice.Label, bIsFocusedChoice ? P.Gold : (Choice.bLegal ? P.Ivory : P.IvoryMuted));
			}
			if (bSocketFlow && SocketChoices[HighlightIdx].bLegal) ShownStats = SocketChoices[HighlightIdx].ProjectedStats;

			if (bSocketFlow && !bPicking)
			{
				const FSocketChoice* Matched = SocketChoices.FindByPredicate([&State](const FSocketChoice& Choice)
				{
					if (Choice.HostId != State.PendingSocketHostId) return false;
					return State.SocketMode == ESocketActionMode::ConfirmUnsocket
						? Choice.bUnsocket && Choice.SocketIndex == State.PendingUnsocketIndex
						: !Choice.bUnsocket && Choice.CoilId == State.PendingSocketCoilId;
				});
				if (Matched)
				{
					AskFirst(Matched->ConfirmTitle, Matched->ConfirmDetail, Matched->DeltaOrError, Matched->bUnsocket ? TEXT("Remove coil") : TEXT("Fit coil"), TEXT("Cancel"),
						Matched->bUnsocket ? Style.SheetDangerButton : Style.SheetPrimaryButton, !bBusy && Matched->bLegal);
				}
			}
		}

		if (State.Confirm != EGearConfirm::None)
		{
			InspDetail->SetVisibility(EVisibility::Collapsed);
			InspSkillsText->SetVisibility(EVisibility::Collapsed);
		}
		if (State.Confirm == EGearConfirm::Scrap)
		{
			const CalyxGear::FPrice Value = CalyxGear::ScrapValue(Item);
			const bool bWorth = Value.Shards > 0 || Value.Salvage > 0;
			AskFirst(FString::Printf(TEXT("Scrap %s?"), *CalyxGear::Title(Item)),
				bWorth ? TEXT("It is gone for good. You get:") : TEXT("It is gone for good, and a plain piece gives nothing back."), FString(),
				TEXT("Scrap it"), TEXT("Keep it"), Style.SheetDangerButton, !bBusy);
			ConfirmPrice.Box->SetVisibility(bWorth ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
			ConfirmPrice.Set(Value, P.Ivory, P.Ivory);
		}
		else if (State.Confirm == EGearConfirm::Retune)
		{
			const bool bHold = State.HeldStat != ECalAffix::None;
			FCalProgress Test = Saved;
			FString Error;
			const bool bWorks = CalyxGear::Retune(Test, Item.Id, 1, Error, State.HeldStat);
			AskFirst(FString::Printf(TEXT("Retune %s?"), *CalyxGear::Title(Item)),
				TEXT("You see both sets and keep one. The price is paid either way."),
				bWorks ? FString() : Error, TEXT("Retune it"), TEXT("Leave it"), Style.SheetPrimaryButton, !bBusy && bWorks);
			const CalyxGear::FPrice Price = CalyxGear::RetunePrice(Item, bHold);
			ConfirmPrice.Box->SetVisibility(EVisibility::HitTestInvisible);
			ConfirmPrice.Set(Price, Price.Shards > Saved.Shards ? P.Worse : P.Ivory, Price.Salvage > Saved.Salvage ? P.Worse : P.Ivory);
			// What it has now. With two or more, one can be held.
			InspDetail->SetVisibility(EVisibility::Collapsed);
			InspSkillsText->SetVisibility(EVisibility::Collapsed);
			FitInspector(true);
			const bool bCanHold = Item.Affixes.Num() > 1;
			HoldRow->SetVisibility(Item.Affixes.Num() > 0 ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
			if (Item.Affixes.Num() > 0) Write(HoldHeadText, !bCanHold ? TEXT("It has now") : bHold ? TEXT("Held, for double the price") : TEXT("Hold one as it is, for double the price?"), P.Gold);
			for (int32 i = 0; i < HoldBtns.Num(); ++i)
			{
				const bool bHas = Item.Affixes.IsValidIndex(i), bHeld = bHas && bHold && Item.Affixes[i].Stat == State.HeldStat;
				HoldBtns[i]->SetVisibility(!bHas ? EVisibility::Collapsed : bCanHold ? EVisibility::Visible : EVisibility::HitTestInvisible);
				if (!bHas) continue;
				HoldBtns[i]->SetEnabled(!bBusy);
				HoldBtns[i]->SetButtonStyle(bHeld ? &Style.CellChosenButton : &Style.CellFilledButton);
				Say(HoldTexts[i], (bCanHold ? FString::Printf(TEXT("%d  "), i + 1) : FString()) + CalyxGear::AffixText(Item.Affixes[i]), bHeld ? P.Gold : P.Ivory);
			}
		}

		SyncStats(Profile, Saved, Shown.IsSet() ? Shown.GetValue() : Saved, ActiveWeapon, SavedStats, ShownStats);
	}

	static FString BonusLines(const TArray<FCalAffix>& Affixes)
	{
		FString Out;
		for (const FCalAffix& Affix : Affixes) Out += (Out.IsEmpty() ? TEXT("") : TEXT("\n")) + CalyxGear::AffixText(Affix);
		return Out.IsEmpty() ? FString(TEXT("None")) : Out;
	}

	// One decision at a time: the item's own actions return once this is settled.
	void AskFirst(const FString& Title, const FString& Detail, const FString& Change, const TCHAR* Yes, const TCHAR* No, const FButtonStyle& Look, bool bAllowed)
	{
		for (const TSharedPtr<SWidget>& Widget : { TSharedPtr<SWidget>(ItemActions), TSharedPtr<SWidget>(ForgeActions), TSharedPtr<SWidget>(ForgeNoteText), TSharedPtr<SWidget>(InspReqErrorText) })
		{
			Widget->SetVisibility(EVisibility::Collapsed);
		}
		InspectorBorder->SetBorderImage(&Style.PlateDraft);
		SocketConfirmBorder->SetBorderImage(&Style.NoBrush);
		SocketConfirmBorder->SetVisibility(EVisibility::SelfHitTestInvisible);
		SocketConfirmTitleText->SetText(FText::FromString(Title));
		SocketConfirmDetailText->SetText(FText::FromString(Detail));
		SocketConfirmDeltaText->SetVisibility(Change.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible);
		SocketConfirmDeltaText->SetText(FText::FromString(Change));
		SocketConfirmBtn->SetButtonStyle(&Look);
		SocketConfirmBtn->SetEnabled(bAllowed);
		SocketConfirmBtnText->SetText(FText::FromString(Yes));
		SocketCancelText->SetText(FText::FromString(No));
	}

	// Nell's work on the chosen piece, with the price of each and why it cannot be had.
	void SyncForge(const UCalyxProfileComponent& Profile, const FCalProgress& Saved, const FCalItemRow& Item, bool bComparing, bool bBusy)
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		if (!Profile.AtForge())
		{
			if (bComparing) return; // the comparison needs the room
			ForgeNoteText->SetVisibility(EVisibility::HitTestInvisible);
			Say(ForgeNoteText, TEXT("Nell's forge can temper it to a higher item level or retune its bonus stats."), P.IvoryMuted);
			return;
		}
		ForgeNoteText->SetVisibility(EVisibility::HitTestInvisible);
		ForgeActions->SetVisibility(EVisibility::SelfHitTestInvisible);
		TArray<FString, TInlineAllocator<2>> Reasons;
		auto Work = [&](const TSharedPtr<SButton>& Button, const TSharedPtr<STextBlock>& Label, FPriceTag& Cost, const TCHAR* Name, const CalyxGear::FPrice& Price, bool bWorks, const FString& Error)
		{
			const int32 Shards = FMath::Max(0, Price.Shards - Saved.Shards), Salvage = FMath::Max(0, Price.Salvage - Saved.Salvage);
			Button->SetEnabled(bWorks && !bBusy);
			Label->SetColorAndOpacity(bWorks && !bBusy ? P.Gold : P.IvoryMuted);
			Cost.Box->SetVisibility(Price.Shards > 0 || Price.Salvage > 0 ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
			Cost.Set(Price, Shards > 0 ? P.Worse : P.Ivory, Salvage > 0 ? P.Worse : P.Ivory);
			if (bWorks) return;
			FString Short;
			if (Shards > 0) Short = FString::Printf(TEXT("%d more shards"), Shards);
			if (Salvage > 0) Short += FString::Printf(TEXT("%s%d more salvage"), Short.IsEmpty() ? TEXT("") : TEXT(" and "), Salvage);
			Reasons.AddUnique(Short.IsEmpty() ? Error : FString::Printf(TEXT("%s needs %s."), Name, *Short));
		};
		FCalProgress Test = Saved;
		FString Error;
		const CalyxGear::FTemperStep Step = CalyxGear::TemperStep(Item);
		bool bWorks = CalyxGear::Temper(Test, Item.Id, Error);
		Work(TemperBtn, TemperText, TemperPrice, TEXT("Tempering"), Step.Price, bWorks, Error);
		TemperText->SetText(FText::FromString(Step.Grows() ? FString::Printf(TEXT("Temper to %d"), Step.Level) : FString(TEXT("Temper"))));
		Test = Saved;
		Error.Reset();
		bWorks = CalyxGear::Retune(Test, Item.Id, 1, Error);
		Work(RetuneBtn, RetuneText, RetunePrice, TEXT("Retuning"), CalyxGear::RetunePrice(Item), bWorks, Error);
		RetuneText->SetText(FText::FromString(TEXT("Retune")));
		// What a temper gives comes first, whether or not it can be paid for. It is bought with one press.
		const FString Gain = Step.Grows() ? FString::Printf(TEXT("Tempering to item level %d: %s."), Step.Level, *CalyxGear::TemperText(Step)) : FString();
		if (Reasons.IsEmpty()) Say(ForgeNoteText, Gain + TEXT("  Retuning rolls new bonus stats, and you choose which to keep."), P.IvorySoft);
		else Say(ForgeNoteText, Gain + TEXT("  ") + FString::Join(Reasons, TEXT("  ")), P.Ember);
	}

	void SyncPlayingArmory(
		const FCalyxProfilePanel::FImpl& State,
		const UCalyxProfileComponent& Profile,
		const FCalProgress& Saved,
		ECalyxWeapon ActiveWeapon,
		bool bBusy)
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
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

		const bool bPreviewingArmory = State.bPreviewActive && State.DraftKind == EDraftKind::ArmoryWeapon;

		Say(ArmoryCampText, bAtCamp
			? (bPreviewingArmory
				? TEXT("Previewing a weapon change. Confirm to keep it, or revert.")
				: TEXT("Any weapon is free to take here, outside combat. Whatever you put down keeps its coils and goes to your pack."))
			: TEXT("Look over all five weapons here. To change them, visit the Sunreach camp armory outside combat."),
			bPreviewingArmory ? P.Gold : P.IvorySoft);

		ArmoryTargetText->SetText(FText::FromString(FString::Printf(TEXT("Editing slot %d"), TargetSlotNum)));
		ArmoryBagCountText->SetText(FText::FromString(FString::Printf(TEXT("Pack %d of %d"), BagUsed, CalyxGear::BagSize)));

		// Where a weapon is right now, in words
		auto SayPlace = [&](const TSharedPtr<STextBlock>& Text, ECalyxWeapon Weapon)
		{
			const bool bSecond = (Weapon == SecondaryW && Weapon != PrimaryW);
			if (Weapon == PrimaryW || bSecond)
			{
				const bool bHeld = (bSecond == bSecondaryHeld);
				Say(Text, FString::Printf(TEXT("Slot %d, %s"), bSecond ? 2 : 1, bHeld ? TEXT("held") : TEXT("stowed")), bHeld ? P.Verdigris : P.IvorySoft);
			}
			else if (FindOwnedWeapon(Saved, Weapon)) Say(Text, TEXT("In pack"), P.IvorySoft);
			else Say(Text, TEXT("Free at camp"), P.Gold);
		};

		for (int32 SlotIdx = 0; SlotIdx < 2; ++SlotIdx)
		{
			const bool bSec = (SlotIdx == 1);
			const ECalyxWeapon SlotW = bSec ? SecondaryW : PrimaryW;
			const bool bSelectedTarget = (bSec == bTargetSecondary);
			const bool bHeld = (bSec == bSecondaryHeld);
			const FCalItemRow* SlotRow = CalyxGear::Worn(Saved, bSec ? ECalSlot::Secondary : ECalSlot::Primary);
			const FCalItemInfo& WItemInfo = CalyxGear::Info(CalyxGear::WeaponKind(SlotW));

			FArmorySlotCard& Card = ArmorySlotCards[SlotIdx];
			Card.Button->SetButtonStyle(bSelectedTarget ? &Style.CellChosenButton : &Style.CellFilledButton);
			Card.Icon->SetImage(Style.Item(CalyxGear::WeaponKind(SlotW)));
			Say(Card.SlotText, FString::Printf(TEXT("Slot %d"), SlotIdx + 1), bSelectedTarget ? P.Gold : P.IvoryMuted);
			Say(Card.StateText, bHeld ? TEXT("Held") : TEXT("Stowed"), bHeld ? P.Verdigris : P.IvoryMuted);
			Say(Card.NameText, SlotRow ? CalyxGear::Title(*SlotRow) : FString(CalyxRoster::Label(SlotW)), SlotRow ? CalyxGear::QualityColor(CalyxGear::Quality(*SlotRow)) : P.Ivory);
			FString Detail = FString::Printf(TEXT("%s  \u00B7  %d power"), SafeText(CalyxWeapons::WeaponInfo(SlotW).Role), SlotRow ? CalyxGear::Power(*SlotRow) : WItemInfo.Power);
			if (WItemInfo.Sockets > 0) Detail += FString::Printf(TEXT("  \u00B7  %s"), *CoilCount(SlotRow ? SlotRow->Coils.Num() : 0, WItemInfo.Sockets));
			Card.SubText->SetText(FText::FromString(Detail));
		}

		for (FArmoryWeaponRow& Row : ArmoryWeaponRows)
		{
			const ECalyxWeapon W = Row.Weapon;
			const bool bFocused = (W == FocusWeapon);
			const FCalItemRow* OwnedRow = FindOwnedWeapon(Saved, W);
			if (bFocused) Row.Button->SetButtonStyle((bAtCamp && W != TargetCurrentW) ? &Style.CellDraftButton : &Style.CellChosenButton);
			else Row.Button->SetButtonStyle((W == PrimaryW || W == SecondaryW) ? &Style.CellFilledButton : &Style.CellButton);

			Say(Row.NameText, CalyxRoster::Label(W), bFocused ? P.Gold : P.Ivory);
			Row.RoleText->SetText(FText::FromString(SafeText(CalyxWeapons::WeaponInfo(W).Role)));
			FString Mastery = MasteryLine(Profile, Saved, W);
			if (OwnedRow && OwnedRow->Coils.Num() > 0) Mastery += FString::Printf(TEXT("  \u00B7  %s"), *Coils(OwnedRow->Coils.Num()));
			Row.MasteryText->SetText(FText::FromString(Mastery));
			SayPlace(Row.StatusText, W);
		}

		// Sync Selected Weapon Details, Action Descriptions & Consequences
		const FCalWeaponInfo& FocusMeta = CalyxWeapons::WeaponInfo(FocusWeapon);
		const FCalItemInfo& FocusItemInfo = CalyxGear::Info(CalyxGear::WeaponKind(FocusWeapon));
		const FCalItemRow* FocusOwnedRow = FindOwnedWeapon(Saved, FocusWeapon);
		const FCalItemRow* DisplacedRow = CalyxGear::Worn(Saved, bTargetSecondary ? ECalSlot::Secondary : ECalSlot::Primary);
		const int32 FocusXP = CalyxGear::WeaponXP(Saved, FocusWeapon);
		const int32 FocusMastery = CalyxGear::Mastery(FocusXP);
		const int32 NextMasteryXP = (FocusMastery < CalyxGear::MaxLevel) ? CalyxGear::MasteryXP(FocusMastery + 1) : FocusXP;

		ArmoryDetailBorder->SetBorderImage(bPreviewingArmory ? &Style.PlateDraft : &Style.Plate);
		Say(ArmoryDetailNameText, FocusOwnedRow ? CalyxGear::Title(*FocusOwnedRow) : FString(SafeText(FocusMeta.Name)), FocusOwnedRow ? CalyxGear::QualityColor(CalyxGear::Quality(*FocusOwnedRow)) : P.Ivory);
		SayPlace(ArmoryDetailStateText, FocusWeapon);

		TArray<FString> MetaParts;
		MetaParts.Add(SafeText(FocusMeta.Role));
		const int32 FocusArmor = FocusOwnedRow ? CalyxGear::Armor(*FocusOwnedRow) : FocusItemInfo.Armor;
		if (FocusOwnedRow) MetaParts.Add(FString::Printf(TEXT("Item level %d"), CalyxGear::ItemLevel(*FocusOwnedRow)));
		MetaParts.Add(FString::Printf(TEXT("Power %d"), FocusOwnedRow ? CalyxGear::Power(*FocusOwnedRow) : FocusItemInfo.Power));
		if (FocusArmor > 0) MetaParts.Add(FString::Printf(TEXT("Armor %d"), FocusArmor));
		if (FocusItemInfo.Sockets > 0) MetaParts.Add(CoilCount(FocusOwnedRow ? FocusOwnedRow->Coils.Num() : 0, FocusItemInfo.Sockets));
		ArmoryDetailMetaText->SetText(FText::FromString(FString::Join(MetaParts, TEXT("  \u00B7  "))));

		FString MasteryText = (FocusMastery >= CalyxGear::MaxLevel)
			? FString::Printf(TEXT("Mastery %d, complete"), FocusMastery)
			: FString::Printf(TEXT("Mastery %d  \u00B7  %d / %d XP"), FocusMastery, FocusXP, NextMasteryXP);
		if (FocusOwnedRow && FocusOwnedRow->Coils.Num() > 0)
		{
			TArray<FString> CoilNames;
			for (ECalItem C : FocusOwnedRow->Coils) CoilNames.Add(SafeText(CalyxGear::Info(C).Name));
			MasteryText += FString::Printf(TEXT("  \u00B7  %s"), *FString::Join(CoilNames, TEXT(", ")));
		}
		ArmoryDetailMasteryText->SetText(FText::FromString(MasteryText));
		ArmoryDetailControlsText->SetText(FText::FromString(WeaponControlsSummary(FocusWeapon)));

		for (int32 s = 0; s < CalyxWeapons::SkillSlotCount; ++s)
		{
			const ECalAction Act = CalyxWeapons::Skill(FocusWeapon, s);
			const FCalMove& Move = CalyxWeapons::Get(Act);
			const bool bUnlocked = Profile.AllowsSkill(FocusWeapon, s) || CalyxGear::SkillUnlocked(FocusXP, s);
			FString Line = FString::Printf(TEXT("%d  %s"), s + 1, SafeText(Move.Name));
			if (Move.CooldownSec > 0.0f) Line += FString::Printf(TEXT("  \u00B7  %.1fs"), Move.CooldownSec);
			if (!bUnlocked) Line += TEXT("  \u00B7  Mastery 2");
			Say(ArmorySkillNameTexts[s], Line, bUnlocked ? P.Ivory : P.IvoryMuted);
			ArmorySkillDescTexts[s]->SetText(FText::FromString(SkillShortSummary(Act)));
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
			? FString::Printf(TEXT(" (%s kept)"), *Coils(DisplacedRow->Coils.Num()))
			: TEXT("");

		ArmoryStatDeltaText->SetVisibility(EVisibility::Collapsed);

		if (bAlreadyInSlot)
		{
			Say(ArmoryActionTitleText, TEXT("Already in this slot"), P.Verdigris);
			ArmoryConsequenceText->SetText(FText::FromString(FString::Printf(
				TEXT("In slot %d, %s. Choose slot %d to swap the two, or pick another weapon."),
				TargetSlotNum,
				bTargetSlotIsHeld ? TEXT("held") : TEXT("stowed"),
				OtherSlotNum)));
			ArmoryConsequenceText->SetColorAndOpacity(P.IvoryMuted);

			ArmoryCommitBtn->SetEnabled(false);
			ArmoryCommitText->SetText(FText::FromString(FString::Printf(TEXT("In slot %d"), TargetSlotNum)));
			ArmoryCommitText->SetColorAndOpacity(P.IvoryMuted);
		}
		else if (!bLegalChange)
		{
			Say(ArmoryActionTitleText, TEXT("Not available"), P.Ember);
			ArmoryConsequenceText->SetText(FText::FromString(SetErr.IsEmpty()
				? TEXT("Cannot equip this weapon right now.")
				: SetErr));
			ArmoryConsequenceText->SetColorAndOpacity(P.Ember);

			ArmoryCommitBtn->SetEnabled(false);
			ArmoryCommitText->SetText(FText::FromString(TEXT("Not available")));
			ArmoryCommitText->SetColorAndOpacity(P.IvoryMuted);
		}
		else
		{
			const int32 NextBagUsed = CalyxGear::BagCount(Candidate);
			const ECalyxWeapon ProjectedActive = CalyxGear::WeaponAt(Candidate, bSecondaryHeld);
			const FCalGearStats ProjectedActiveStats = CalyxGear::Stats(Candidate, ProjectedActive);
			const FString HeldNote = bTargetSlotIsHeld
				? FString::Printf(TEXT(" You will be holding the %s."), CalyxRoster::Label(FocusWeapon))
				: FString();

			FString Consequence;
			FString ActionLabel;
			if (bIsSwap)
			{
				Say(ArmoryActionTitleText, TEXT("Swap slots"), P.Gold);
				Consequence = FString::Printf(
					TEXT("The %s and the %s trade places with their coils. Pack %d/%d. Slot %d stays in hand, so you will be holding the %s."),
					CalyxRoster::Label(PrimaryW),
					CalyxRoster::Label(SecondaryW),
					NextBagUsed, CalyxGear::BagSize,
					bSecondaryHeld ? 2 : 1,
					CalyxRoster::Label(ProjectedActive));
				ActionLabel = TEXT("Swap slots");
			}
			else if (bOwnedInPack)
			{
				const FString IncomingCoilsNote = (FocusOwnedRow && FocusOwnedRow->Coils.Num() > 0)
					? FString::Printf(TEXT(" (%s)"), *Coils(FocusOwnedRow->Coils.Num()))
					: TEXT("");
				Say(ArmoryActionTitleText, TEXT("Equip from pack"), P.Gold);
				Consequence = FString::Printf(
					TEXT("Your %s%s goes to slot %d. The %s%s returns to your pack (%d/%d).%s"),
					CalyxRoster::Label(FocusWeapon), *IncomingCoilsNote,
					TargetSlotNum,
					CalyxRoster::Label(TargetCurrentW), *DisplacedCoilsNote,
					NextBagUsed, CalyxGear::BagSize,
					*HeldNote);
				ActionLabel = FString::Printf(TEXT("Equip to slot %d"), TargetSlotNum);
			}
			else
			{
				Say(ArmoryActionTitleText, TEXT("Take from the armory"), P.Gold);
				Consequence = FString::Printf(
					TEXT("A bound %s goes to slot %d. The %s%s moves to your pack (%d \u2192 %d/%d).%s"),
					CalyxRoster::Label(FocusWeapon),
					TargetSlotNum,
					CalyxRoster::Label(TargetCurrentW), *DisplacedCoilsNote,
					BagUsed, NextBagUsed, CalyxGear::BagSize,
					*HeldNote);
				ActionLabel = FString::Printf(TEXT("Take to slot %d"), TargetSlotNum);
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
					*BuildStatComparisonSummary(SavedStats, ProjectedActiveStats))));
			}
			else
			{
				const FCalGearStats FocusWieldStats = CalyxGear::Stats(Candidate, FocusWeapon);
				ArmoryStatDeltaText->SetText(FText::FromString(FString::Printf(
					TEXT("Held %s unchanged  \u00B7  When holding %s:  %s"),
					CalyxRoster::Label(ActiveWeapon),
					CalyxRoster::Label(FocusWeapon),
					*BuildStatComparisonSummary(SavedStats, FocusWieldStats))));
			}
			ArmoryStatDeltaText->SetColorAndOpacity(P.Gold);

			const bool bCanCommitNow = bAtCamp && !bBusy;
			ArmoryCommitBtn->SetEnabled(bCanCommitNow);
			ArmoryCommitText->SetText(FText::FromString(bBusy
				? TEXT("Changing\u2026")
				: (bAtCamp ? ActionLabel : TEXT("At Sunreach camp only"))));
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

		CalyxProfileUI::Say(StyleCampText, bAtCamp
			? (bHasStyleChanges ? TEXT("This look is not saved yet. Save to keep it, or revert.") : TEXT("Restyle your Seeker here at any time."))
			: TEXT("Visit the loom at Sunreach camp to restyle your Seeker. The helmet can be hidden anywhere."),
			bHasStyleChanges ? P.Gold : P.IvorySoft);

		PlayingLookEditor.Sync(Style, ShownLook, State.StylePresetIndex, State.StyleFocusedRow, bAtCamp, bBusy);

		StyleSaveBtn->SetEnabled(!bBusy && bAtCamp && bHasStyleChanges);
		StyleSaveText->SetText(FText::FromString(bBusy ? TEXT("Saving\u2026") : (bHasStyleChanges ? TEXT("Save appearance") : TEXT("Saved"))));
		StyleRevertBtn->SetVisibility(bHasStyleChanges ? EVisibility::Visible : EVisibility::Collapsed);
		StyleRevertBtn->SetEnabled(!bBusy);
	}

	void SyncFooter(const FCalyxProfilePanel::FImpl& State, ECalProfileStep Step, bool bBusy)
	{
		using namespace CalyxProfileUI;
		const FPalette& P = Style.Colors;
		const TCHAR* FrontHint = TEXT("");
		const TCHAR* Hint = TEXT("");
		switch (Step)
		{
		case ECalProfileStep::Choose:
			FrontHint = TEXT("Arrows or WASD to choose  \u00B7  Enter or double-click to open");
			break;
		case ECalProfileStep::Create:
			Hint = TEXT("\u2191\u2193 Trait  \u00B7  \u2190\u2192 Change  \u00B7  N Name  \u00B7  A / D Turn");
			break;
		case ECalProfileStep::Ready:
			Hint = TEXT("Drag or A / D to turn");
			break;
		case ECalProfileStep::Playing:
			if (State.ActiveTab == ESheetTab::Gear && State.SocketMode == ESocketActionMode::PickChoice) Hint = TEXT("\u2191\u2193 Choose  \u00B7  Enter Review  \u00B7  Esc or R Cancel");
			else if (State.ActiveTab == ESheetTab::Gear && State.SocketMode != ESocketActionMode::None) Hint = TEXT("Enter Confirm the coil change  \u00B7  Esc or R Cancel");
			else if (State.ActiveTab == ESheetTab::Armory) Hint = TEXT("Tab Next page  \u00B7  1 / 2 or \u2190\u2192 Slot  \u00B7  \u2191\u2193 Weapon  \u00B7  R Revert");
			else if (State.ActiveTab == ESheetTab::Gear) Hint = State.Confirm != EGearConfirm::None ? TEXT("Enter Confirm  \u00B7  Esc or R Keep it as it is")
				: TEXT("Tab Next page  \u00B7  Arrows Choose  \u00B7  Enter or right-click Use");
			else Hint = TEXT("Tab Next page  \u00B7  \u2191\u2193\u2190\u2192 Style  \u00B7  H Helmet");
			break;
		default:
			break;
		}
		FrontHintText->SetText(FText::FromString(FrontHint));
		FooterHintText->SetText(FText::FromString(Hint));

		const bool bShowSignOut = (Step == ECalProfileStep::Playing);
		SignOutBtn->SetVisibility(bShowSignOut ? EVisibility::Visible : EVisibility::Collapsed);
		SignOutCancelBtn->SetVisibility(bShowSignOut && State.bSignOutConfirm ? EVisibility::Visible : EVisibility::Collapsed);
		if (bShowSignOut)
		{
			SignOutBtn->SetEnabled(!bBusy);
			Say(SignOutBtnText, State.bSignOutConfirm ? TEXT("Confirm sign out  \u00B7  F8") : TEXT("Sign out  \u00B7  F8"), State.bSignOutConfirm ? P.Ember : P.IvoryMuted);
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
	FVector2f ViewCached = FVector2f::ZeroVector;
	bool bSuppressNameEvent = false;
	int32 PrimaryBtnAction = 0;   // 1=ConfirmEquip, 2=ConfirmUnequip, 3=UseSalve, 4=OpenArmory
	int32 SecondaryBtnAction = 0; // 1=CancelPreview, 2=PreviewUnequip
	bool bInspOpenArmorySecondary = false;
	ECalyxWeapon InspOpenArmoryWeapon = ECalyxWeapon::Spear;

	TSharedPtr<SCalyxProfileStageCapture> StageCapture;
	TSharedPtr<SBox> FrontWash;
	TSharedPtr<SBox> DrawerWash;
	TSharedPtr<SImage> DrawerWashImage;
	TSharedPtr<SOverlay> Sheet;
	TSharedPtr<SVerticalBox> StageShade;
	TSharedPtr<SVerticalBox> StageName;
	TSharedPtr<STextBlock> StageNameText;
	TSharedPtr<STextBlock> StageStatusText;

	TSharedPtr<SHorizontalBox> CameraBar;
	TSharedPtr<SButton> CamFullBtn;
	TSharedPtr<STextBlock> CamFullText;
	TSharedPtr<SButton> CamTorsoBtn;
	TSharedPtr<STextBlock> CamTorsoText;
	TSharedPtr<SButton> CamFaceBtn;
	TSharedPtr<STextBlock> CamFaceText;
	TSharedPtr<SButton> CamHelmetBtn;
	TSharedPtr<STextBlock> CamHelmetText;
	TSharedPtr<SBox> CameraHint;

	// Front door
	TSharedPtr<SBox> FrontRoot;
	FNotice FrontNotice;
	TSharedPtr<STextBlock> FrontHintText;
	TSharedPtr<SVerticalBox> ChoosePanel;
	TArray<TSharedPtr<SButton>> ChooseSlotButtons;
	TArray<TSharedPtr<STextBlock>> ChooseSlotLabels;
	TSharedPtr<SButton> ChooseOpenBtn;
	TSharedPtr<STextBlock> ChooseOpenText;
	TSharedPtr<SButton> ChooseSettingsBtn;
	TSharedPtr<STextBlock> ChooseSettingsText;
	TSharedPtr<SButton> ChooseExitCancelBtn;
	TSharedPtr<STextBlock> ChooseExitCancelText;
	TSharedPtr<SButton> ChooseExitBtn;
	TSharedPtr<STextBlock> ChooseExitText;
	TSharedPtr<SVerticalBox> LoadingPanel;
	TSharedPtr<STextBlock> LoadingTitleText;
	TSharedPtr<SVerticalBox> FailedPanel;
	TSharedPtr<STextBlock> FailedMessageText;
	TSharedPtr<SButton> FailedRetryBtn;
	TSharedPtr<STextBlock> FailedRetryText;
	TSharedPtr<SButton> FailedSignOutBtn;
	TSharedPtr<STextBlock> FailedSignOutText;

	// Drawer
	TSharedPtr<SBox> DrawerRoot;
	TSharedPtr<SImage> HeaderRule;
	TSharedPtr<STextBlock> HeaderTitleText;
	TSharedPtr<STextBlock> HeaderSlotText;
	TSharedPtr<SButton> HeaderCloseBtn;
	TSharedPtr<SBox> TabBar;
	FTabWidget Tabs[3];
	TSharedPtr<STextBlock> CampText;
	FNotice DrawerNotice;
	FNotice SheetNotice;
	FString SeenNotice;
	FString SeenLocal;
	double NoticeSince = 0.0, LocalSince = 0.0;
	int32 SeenRevision = 0;
	bool bNoticeGood = false;
	TSharedPtr<SScrollBox> BodyScrollBox;

	// Create
	TSharedPtr<SVerticalBox> CreatePanel;
	TSharedPtr<SEditableTextBox> CreateNameInput;
	TSharedPtr<STextBlock> CreateNameHintText;
	FCalyxProfileLookWidgets CreateLookEditor;
	TSharedPtr<SBox> CreateKitNote;
	TSharedPtr<SHorizontalBox> CreateActions;
	TSharedPtr<SButton> CreateSubmitBtn;
	TSharedPtr<STextBlock> CreateSubmitText;
	TSharedPtr<SButton> CreateBackBtn;

	// Ready
	TSharedPtr<SVerticalBox> ReadyPanel;
	TSharedPtr<STextBlock> ReadyNameText;
	TSharedPtr<STextBlock> ReadyLevelText;
	CalyxProfileUI::FProgressLine ReadyProgress;
	TSharedPtr<STextBlock> ReadyXpDetailText;
	TSharedPtr<STextBlock> ReadyWeaponsText;
	TArray<TSharedPtr<STextBlock>> ReadyArmorTexts;
	TSharedPtr<STextBlock> ReadyStatsText;
	TSharedPtr<SHorizontalBox> ReadyActions;
	TSharedPtr<SButton> ReadyEnterBtn;
	TSharedPtr<STextBlock> ReadyEnterText;
	TSharedPtr<SButton> ReadyChangeSlotBtn;

	// Playing Gear & Pack
	TSharedPtr<SVerticalBox> PlayingGearPanel;
	TSharedPtr<STextBlock> GearLevelText;
	TSharedPtr<STextBlock> GearXpText;
	TSharedPtr<STextBlock> GearShardsText;
	TSharedPtr<STextBlock> GearSalvageText;
	CalyxProfileUI::FProgressLine GearProgress;
	TSharedPtr<STextBlock> GearBagCountText;
	TSharedPtr<CalyxProfileUI::SCalyxItemTile> Tiles[CalyxProfileUI::SheetTiles]; // worn slots, then the pack
	TArray<TSharedPtr<SBox>> PackCells;
	static constexpr float PackPad = 7.0f;

	CalyxProfileUI::FDollLayout Doll{ FVector2f(1920.0f, 1080.0f), CalyxProfileUI::DefaultDrawerWidth };
	static constexpr float StatsTop = 118.0f; // below her name, in panel units
	TSharedPtr<SBox> DollRoot;
	TSharedPtr<STextBlock> ItemLevelText;
	TSharedPtr<STextBlock> StatsHeldText;
	TArray<FStatRow> StatRows;

	TSharedPtr<SBox> TipBox;
	TSharedPtr<SHorizontalBox> TipCards;
	CalyxProfileUI::FItemCard HoverCard;
	CalyxProfileUI::FItemCard WornCard;

	TSharedPtr<SBox> InspectorRoot;
	float InspectorHeight = 200.0f;
	bool bInspectorGrows = false;
	TSharedPtr<SBorder> InspectorBorder;
	TSharedPtr<SScrollBox> DetailScrollBox;
	TSharedPtr<SBox> InspIconBox;
	TSharedPtr<CalyxProfileUI::SCalyxItemTile> InspTile;
	TSharedPtr<STextBlock> InspNameText;
	TSharedPtr<STextBlock> InspQualityText;
	TSharedPtr<STextBlock> InspStateText;
	TSharedPtr<STextBlock> InspMetaText;
	TSharedPtr<STextBlock> InspReqErrorText;
	TSharedPtr<SHorizontalBox> InspDetail;
	CalyxProfileUI::FLineList InspBody;
	TSharedPtr<SVerticalBox> InspChangeBox;
	TSharedPtr<STextBlock> InspCompareText;
	CalyxProfileUI::FLineList InspChanges;
	TSharedPtr<STextBlock> InspSkillsText;
	TSharedPtr<SHorizontalBox> ItemActions;
	TSharedPtr<SButton> InspPrimaryBtn;
	TSharedPtr<STextBlock> InspPrimaryText;
	TSharedPtr<SButton> InspSecondaryBtn;
	TSharedPtr<STextBlock> InspSecondaryText;
	TSharedPtr<SButton> InspSocketsBtn;
	TSharedPtr<STextBlock> InspSocketsText;
	TSharedPtr<SButton> InspScrapBtn;
	TSharedPtr<STextBlock> InspScrapText;
	TSharedPtr<SHorizontalBox> RetuneChoice, HoldRow;
	TSharedPtr<STextBlock> HoldHeadText;
	TArray<TSharedPtr<SButton>> HoldBtns;
	TArray<TSharedPtr<STextBlock>> HoldTexts;
	TSharedPtr<SButton> KeepOldBtn, TakeNewBtn;
	TSharedPtr<STextBlock> OldStatsText, NewStatsText;
	TSharedPtr<SHorizontalBox> ForgeActions;
	TSharedPtr<SButton> TemperBtn;
	TSharedPtr<STextBlock> TemperText;
	CalyxProfileUI::FPriceTag TemperPrice;
	TSharedPtr<SButton> RetuneBtn;
	TSharedPtr<STextBlock> RetuneText;
	CalyxProfileUI::FPriceTag RetunePrice;
	TSharedPtr<STextBlock> ForgeNoteText;
	TSharedPtr<STextBlock> SocketHeadText;
	TArray<TSharedPtr<SButton>> SocketActionBtns;
	TArray<TSharedPtr<STextBlock>> SocketActionTexts;
	TSharedPtr<SBorder> SocketConfirmBorder;
	TSharedPtr<STextBlock> SocketConfirmTitleText;
	TSharedPtr<STextBlock> SocketConfirmDetailText;
	TSharedPtr<STextBlock> SocketConfirmDeltaText;
	CalyxProfileUI::FPriceTag ConfirmPrice;
	TSharedPtr<SButton> SocketConfirmBtn;
	TSharedPtr<STextBlock> SocketConfirmBtnText;
	TSharedPtr<SButton> SocketCancelBtn;
	TSharedPtr<STextBlock> SocketCancelText;

	// Playing Camp Armory
	TSharedPtr<SVerticalBox> PlayingArmoryPanel;
	TSharedPtr<STextBlock> ArmoryCampText;
	TSharedPtr<STextBlock> ArmoryTargetText;
	TSharedPtr<STextBlock> ArmoryBagCountText;
	FArmorySlotCard ArmorySlotCards[2];
	TArray<FArmoryWeaponRow> ArmoryWeaponRows;
	TSharedPtr<SBorder> ArmoryDetailBorder;
	TSharedPtr<STextBlock> ArmoryDetailNameText;
	TSharedPtr<STextBlock> ArmoryDetailStateText;
	TSharedPtr<STextBlock> ArmoryDetailMetaText;
	TSharedPtr<STextBlock> ArmoryDetailMasteryText;
	TSharedPtr<STextBlock> ArmoryDetailControlsText;
	TSharedPtr<STextBlock> ArmorySkillNameTexts[CalyxWeapons::SkillSlotCount];
	TSharedPtr<STextBlock> ArmorySkillDescTexts[CalyxWeapons::SkillSlotCount];
	TSharedPtr<STextBlock> ArmoryActionTitleText;
	TSharedPtr<STextBlock> ArmoryConsequenceText;
	TSharedPtr<STextBlock> ArmoryStatDeltaText;
	TSharedPtr<SHorizontalBox> ArmoryActions;
	TSharedPtr<SButton> ArmoryCommitBtn;
	TSharedPtr<STextBlock> ArmoryCommitText;
	TSharedPtr<SButton> ArmoryRevertBtn;

	// Playing Style
	TSharedPtr<SVerticalBox> PlayingStylePanel;
	TSharedPtr<STextBlock> StyleCampText;
	FCalyxProfileLookWidgets PlayingLookEditor;
	TSharedPtr<SHorizontalBox> StyleActions;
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
		OverlayWidget->UpdateLayoutMetrics(1.0f, CalyxProfileUI::DefaultDrawerWidth, FVector2f(1920.0f, 1080.0f));
		return;
	}

	FVector2D Size = FVector2D::ZeroVector;
	Viewport->GetViewportSize(Size);
	if (Size.X <= 1.0 || Size.Y <= 1.0)
	{
		OverlayWidget->UpdateLayoutMetrics(1.0f, CalyxProfileUI::DefaultDrawerWidth, FVector2f(1920.0f, 1080.0f));
		return;
	}

	// Clean responsive scaling across 960x540, 1280x720, 1600x900, 1080p, 1440p + custom UI scale preference.
	const float BaseScale = FMath::Clamp(FMath::Min(float(Size.Y) / 1080.0f, float(Size.X) / 1920.0f), 0.54f, 1.38f);
	const float RespScale = FMath::Lerp(BaseScale, 1.0f, 0.16f);
	// The gear page needs about this much height. A larger interface size grows it only as far as it still fits.
	constexpr float NeededHeight = 850.f;
	const float FinalScale = FMath::Clamp(FMath::Min(RespScale * GetUserUiScale(PC), float(Size.Y) / NeededHeight), 0.54f, 1.80f);

	const float LogicalW = float(Size.X) / FinalScale;
	const float LogicalH = float(Size.Y) / FinalScale;

	// Target right drawer at ~35-39% of viewport width while preserving a generous 3D Seeker stage (>=58% width).
	const float TargetDrawerW = FMath::Clamp(LogicalW * 0.37f, 624.0f, 680.0f);
	CurrentDrawerWidth = FMath::Clamp(FMath::Min(TargetDrawerW, LogicalW * 0.42f), 480.0f, 680.0f);

	// Slate already scales viewport content. Apply our chosen physical scale exactly once.
	const float EngineScale = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(int32(Size.X), int32(Size.Y)));
	CurrentViewportScale = FinalScale;
	OverlayWidget->UpdateLayoutMetrics(FinalScale / FMath::Max(EngineScale, 0.1f), CurrentDrawerWidth, FVector2f(LogicalW, LogicalH));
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
	Confirm = CalyxProfileUI::EGearConfirm::None;
	HeldStat = ECalAffix::None;
}

void FCalyxProfilePanel::FImpl::ReturnCamera()
{
	if (CameraLentTo == ECalSlot::Head && CamPreset == CalyxProfileUI::ECamPreset::Face) OnSetCameraPreset(CalyxProfileUI::ECamPreset::Full);
	else if (CameraLentTo == ECalSlot::Back && OrbitYaw == BackYaw) OrbitYaw = YawBeforeLoan;
	CameraLentTo = ECalSlot::None;
}

void FCalyxProfilePanel::FImpl::ClearDraftAndEndPreview(UCalyxProfileComponent* Profile)
{
	ReturnCamera();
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
	PackReturn = HoverTile = INDEX_NONE;
	DollView = Tab == CalyxProfileUI::ESheetTab::Gear ? 1.0f : 0.0f;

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
	else
	{
		SelectEquippedSlot(Profile, ECalSlot::Primary);
	}
	// A retune that still waits for its choice is the first thing to see.
	for (int32 Index = 0; Tab == CalyxProfileUI::ESheetTab::Gear && Index < CalyxProfileUI::SheetTiles; ++Index)
	{
		const FCalItemRow* Row = CalyxProfileUI::TileRow(Saved, Index);
		if (!Row || Row->Pending.Num() == 0) continue;
		KeyboardGridIndex = Index;
		SelectedItemId = Row->Id;
		SelectedEquipSlot = Row->Equipped;
		break;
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
	HoverTile = INDEX_NONE;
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
			DraftOutfit.SetQuality(Info.Slot, CalyxGear::Quality(*Row));
		}
		DraftOutfit.bActive = true;
		Profile->Preview(DraftOutfit);
		bPreviewActive = true;
		DraftKind = CalyxProfileUI::EDraftKind::EquipItem;
		DraftItemId = Row->Id;
		DraftSlot = Info.Slot;

		ReturnCamera();
		if (Info.Slot == ECalSlot::Head && CamPreset == CalyxProfileUI::ECamPreset::Full)
		{
			CameraLentTo = Info.Slot;
			OnSetCameraPreset(CalyxProfileUI::ECamPreset::Face);
		}
		else if (Info.Slot == ECalSlot::Back && FMath::Abs(OrbitYaw) < 60.0f)
		{
			CameraLentTo = Info.Slot;
			YawBeforeLoan = OrbitYaw;
			OrbitYaw = BackYaw;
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

const FCalItemRow* FCalyxProfilePanel::FImpl::SelectedRow(const FCalProgress& Saved) const
{
	const FCalItemRow* Row = SelectedItemId.IsValid() ? CalyxGear::Find(Saved, SelectedItemId) : nullptr;
	return Row || SelectedEquipSlot == ECalSlot::None ? Row : CalyxGear::Worn(Saved, SelectedEquipSlot);
}

void FCalyxProfilePanel::FImpl::OpenArmoryFor(UCalyxProfileComponent& Profile, const FCalItemRow& Weapon)
{
	const ACalyxController* PC = OwnerController.Get();
	ECalyxWeapon Kind = ECalyxWeapon::Spear;
	if (!PC || !CalyxProfileUI::TryWeaponFromItem(Weapon.Kind, Kind)) return;
	const FCalProgress& Saved = Profile.Progress();
	const ECalyxWeapon PrimaryW = CalyxGear::WeaponAt(Saved, false), SecondaryW = CalyxGear::WeaponAt(Saved, true);
	const bool bSecondaryHeld = CalyxProfileUI::ResolveActiveWeapon(ResolveCharacter(*PC), Saved) == SecondaryW && PrimaryW != SecondaryW;
	OnOpenArmoryForSlot(Weapon.Equipped == ECalSlot::None ? bSecondaryHeld : Weapon.Equipped == ECalSlot::Secondary, Kind);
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
	HoverTile = INDEX_NONE;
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

void FCalyxProfilePanel::FImpl::OnTileClicked(int32 Index)
{
	PackReturn = INDEX_NONE;
	bSignOutConfirm = false;
	if (Index < 0) return;
	if (Index < CalyxProfileUI::EquipTiles) OnEquipSlotClicked(CalyxProfileUI::EquipOrder[Index]);
	else OnBagSlotClicked(Index - CalyxProfileUI::EquipTiles);
}

void FCalyxProfilePanel::FImpl::OnTileUsed(int32 Index)
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile) return;
	const FCalItemRow* Row = CalyxProfileUI::TileRow(Profile->Progress(), Index);
	if (!Row || Profile->Busy())
	{
		OnTileClicked(Index);
		return;
	}
	PackReturn = INDEX_NONE;
	KeyboardGridIndex = Index;
	const FCalItemRow Item = *Row; // the calls below may replace the whole inventory
	SelectGearItem(Profile, Item.Id, /*bAutoPreviewArmor=*/false);
	if (Item.Kind == ECalItem::HealingSalve) OnUseSalveClicked();
	else if (CalyxGear::IsCoil(Item.Kind)) OnBeginSocketPicker();
	else if (CalyxProfileUI::IsWearable(Profile->Progress(), Item)) OnConfirmEquipClicked();
	else if (CalyxGear::IsWeapon(Item.Kind)) OpenArmoryFor(*Profile, Item);
	else if (Item.Equipped != ECalSlot::None) OnConfirmUnequipClicked();
}

void FCalyxProfilePanel::FImpl::OnEquipSlotClicked(ECalSlot Slot)
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile) return;

	for (int32 i = 0; i < CalyxProfileUI::EquipTiles; ++i)
	{
		if (CalyxProfileUI::EquipOrder[i] == Slot) { KeyboardGridIndex = i; break; }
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
	const FCalItemRow* SelRow = SelectedRow(Saved);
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
}

void FCalyxProfilePanel::FImpl::OnSocketChoiceClicked(int32 ChoiceIndex)
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	if (!Profile || Profile->Busy() || !Profile->Playing()) return;

	const FCalProgress& Saved = Profile->Progress();
	const FCalItemRow* SelRow = SelectedRow(Saved);
	if (!SelRow) return;

	if (Confirm == CalyxProfileUI::EGearConfirm::Retune)
	{
		// Hold this bonus stat, or let it go again.
		if (SelRow->Affixes.Num() < 2 || !SelRow->Affixes.IsValidIndex(ChoiceIndex)) return;
		const ECalAffix Stat = SelRow->Affixes[ChoiceIndex].Stat;
		HeldStat = HeldStat == Stat ? ECalAffix::None : Stat;
		MarkInputConsumedThisFrame();
		return;
	}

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

// The first press only asks. Scrapping loses the piece for good, and a retune is paid for whatever it rolls.
void FCalyxProfilePanel::FImpl::OnScrapClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	const FCalItemRow* Row = Profile && Profile->Playing() && !Profile->Busy() ? SelectedRow(Profile->Progress()) : nullptr;
	if (!Row || !CalyxGear::IsGear(Row->Kind)) return;
	FCalProgress Test = Profile->Progress();
	FString Err;
	const bool bWorks = CalyxGear::Scrap(Test, Row->Id, Err);
	ResetSocketFlow();
	LocalNotice = bWorks ? FString() : Err;
	bLocalNoticeError = !bWorks;
	if (bWorks) Confirm = CalyxProfileUI::EGearConfirm::Scrap;
}

void FCalyxProfilePanel::FImpl::OnRetuneClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	const FCalItemRow* Row = Profile && Profile->Playing() && !Profile->Busy() && Profile->AtForge() ? SelectedRow(Profile->Progress()) : nullptr;
	if (!Row || !CalyxGear::IsGear(Row->Kind)) return;
	FCalProgress Test = Profile->Progress();
	FString Err;
	const bool bWorks = CalyxGear::Retune(Test, Row->Id, 1, Err);
	ResetSocketFlow();
	LocalNotice = bWorks ? FString() : Err;
	bLocalNoticeError = !bWorks;
	if (bWorks) Confirm = CalyxProfileUI::EGearConfirm::Retune;
}

void FCalyxProfilePanel::FImpl::OnRetuneChoiceClicked(bool bNew)
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	const FCalItemRow* Row = Profile && Profile->Playing() && !Profile->Busy() ? SelectedRow(Profile->Progress()) : nullptr;
	if (!Row || Row->Pending.Num() == 0) return;
	const FGuid Id = Row->Id;
	LocalNotice.Reset();
	bActionSubmitted = true;
	Profile->ServerRetuneChoice(Id, bNew, Profile->Progress().Revision);
	FinishSubmittedActionIfReady(Profile);
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnTemperClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	const FCalItemRow* Row = Profile && Profile->Playing() && !Profile->Busy() && Profile->AtForge() ? SelectedRow(Profile->Progress()) : nullptr;
	if (!Row || !CalyxGear::IsGear(Row->Kind)) return;
	const FGuid Id = Row->Id;
	FCalProgress Test = Profile->Progress();
	FString Err;
	if (!CalyxGear::Temper(Test, Id, Err))
	{
		LocalNotice = Err;
		bLocalNoticeError = true;
		return;
	}
	LocalNotice.Reset();
	bActionSubmitted = true;
	Profile->ServerTemper(Id, Profile->Progress().Revision);
	FinishSubmittedActionIfReady(Profile);
	MarkInputConsumedThisFrame();
}

void FCalyxProfilePanel::FImpl::OnConfirmWorkClicked()
{
	ACalyxController* PC = OwnerController.Get();
	UCalyxProfileComponent* Profile = PC ? ResolveProfile(*PC) : nullptr;
	const FCalItemRow* Row = Profile && Profile->Playing() && !Profile->Busy() ? SelectedRow(Profile->Progress()) : nullptr;
	const CalyxProfileUI::EGearConfirm Work = Confirm;
	if (!Row || Work == CalyxProfileUI::EGearConfirm::None) return;
	const FGuid Id = Row->Id;
	const ECalAffix Hold = HeldStat;
	FCalProgress Test = Profile->Progress();
	FString Err;
	if (Work == CalyxProfileUI::EGearConfirm::Retune && !CalyxGear::Retune(Test, Id, 1, Err, Hold)) return; // the question already says why
	ClearDraftAndEndPreview(Profile); // also settles the question
	LocalNotice.Reset();
	bActionSubmitted = true;
	if (Work == CalyxProfileUI::EGearConfirm::Scrap) Profile->ServerScrap(Id, Profile->Progress().Revision);
	else Profile->ServerRetune(Id, Hold, Profile->Progress().Revision);
	FinishSubmittedActionIfReady(Profile);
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
		if (bSheetOpen && SelectedItemId.IsValid() && !CalyxGear::Find(Profile.Progress(), SelectedItemId))
		{
			const FCalItemRow* Next = CalyxProfileUI::TileRow(Profile.Progress(), KeyboardGridIndex);
			SelectedItemId = Next ? Next->Id : FGuid();
			SelectedEquipSlot = Next ? Next->Equipped : ECalSlot::None;
		}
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
	DollView = FMath::FInterpTo(DollView, bSheetOpen && ActiveTab == CalyxProfileUI::ESheetTab::Gear ? 1.0f : 0.0f, FMath::Clamp(Dt, 0.0f, 0.1f), 12.0f);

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
			if (BusyOnSheet()) OnCancelSocketFlowClicked();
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
			if (BusyOnSheet()) OnCancelSocketFlowClicked();
			else if (ActiveTab == CalyxProfileUI::ESheetTab::Appearance) OnRevertStyleClicked();
			else if (ActiveTab == CalyxProfileUI::ESheetTab::Armory) OnArmoryRevertClicked();
			else OnCancelPreviewClicked();
		}

		const int32 TurnDir = int32(PC.IsInputKeyDown(EKeys::D)) - int32(PC.IsInputKeyDown(EKeys::A));
		if (TurnDir != 0) OrbitYaw = FRotator::NormalizeAxis(OrbitYaw + float(TurnDir) * 110.0f * Dt);

		if (ActiveTab == CalyxProfileUI::ESheetTab::Gear)
		{
			const int32 PageDir = int32(PC.WasInputKeyJustPressed(EKeys::PageDown)) - int32(PC.WasInputKeyJustPressed(EKeys::PageUp));
			if (PageDir != 0 && OverlayWidget.IsValid()) OverlayWidget->PageInspector(PageDir);

			if (Confirm != CalyxProfileUI::EGearConfirm::None)
			{
				if (!bBusy && (PC.WasInputKeyJustPressed(EKeys::Enter) || PC.WasInputKeyJustPressed(EKeys::SpaceBar))) OnConfirmWorkClicked();
				else if (Confirm == CalyxProfileUI::EGearConfirm::Retune)
				{
					const FKey Stats[] = { EKeys::One, EKeys::Two, EKeys::Three };
					for (int32 i = 0; i < UE_ARRAY_COUNT(Stats); ++i) if (PC.WasInputKeyJustPressed(Stats[i])) OnSocketChoiceClicked(i);
				}
				SyncOverlay(PC, *Profile);
				return true;
			}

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
				const FCalItemRow* SelRow = SelectedRow(Saved);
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
			else if (!bBusy && !bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::X)) OnScrapClicked();
			else if (!bBusy && !bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::T)) OnTemperClicked();
			else if (!bBusy && !bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::G)) OnRetuneClicked();
			else if (!bBusy && !bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::One)) OnRetuneChoiceClicked(false);
			else if (!bBusy && !bAltDown && !bCtrlDown && PC.WasInputKeyJustPressed(EKeys::Two)) OnRetuneChoiceClicked(true);

			// The arrows follow the picture: two columns beside her, two weapons below, the pack to the right.
			using namespace CalyxProfileUI;
			enum : int32 { Primary, Secondary, Head, Chest, Gloves, Legs, Back, Pack };
			struct FSteps { int32 Left, Right, Up, Down; };
			static constexpr FSteps Steps[EquipTiles] =
			{
				{ Primary, Secondary, Chest, Primary },                       // Primary
				{ Primary, Pack + 3 * BagCols, Legs, Secondary },             // Secondary
				{ Head, Gloves, Head, Back },                                 // Head
				{ Chest, Legs, Back, Primary },                               // Chest
				{ Head, Pack, Gloves, Legs },                                 // Gloves
				{ Chest, Pack + 2 * BagCols, Gloves, Secondary },             // Legs
				{ Back, Gloves, Head, Chest },                                // Back
			};
			static_assert(Pack == EquipTiles);
			const bool bLeft = PC.WasInputKeyJustPressed(EKeys::Left), bRight = PC.WasInputKeyJustPressed(EKeys::Right);
			const bool bUp = PC.WasInputKeyJustPressed(EKeys::Up), bDown = PC.WasInputKeyJustPressed(EKeys::Down);
			if (bLeft || bRight || bUp || bDown)
			{
				const int32 From = FMath::Clamp(KeyboardGridIndex, 0, SheetTiles - 1);
				int32 To = From, Return = INDEX_NONE;
				if (From < EquipTiles)
				{
					const FSteps& Way = Steps[From];
					To = bLeft ? Way.Left : bRight ? Way.Right : bUp ? Way.Up : PackReturn != INDEX_NONE ? PackReturn : Way.Down;
				}
				else
				{
					const int32 Column = (From - Pack) % BagCols, Row = (From - Pack) / BagCols;
					if (bLeft) To = Column > 0 ? From - 1 : Row < BagRows / 2 ? Gloves : Row + 1 < BagRows ? Legs : Secondary;
					else if (bRight) To = FMath::Min(From + 1, SheetTiles - 1);
					else if (bDown) To = Row + 1 < BagRows ? From + BagCols : From;
					else if (Row > 0) To = From - BagCols;
					else
					{
						To = Gloves; // and straight back down again
						Return = From;
					}
				}
				OnTileClicked(To);
				PackReturn = Return;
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
					else if (bIsWeapon && Sel->Equipped == ECalSlot::None && !IsWearable(Profile->Progress(), *Sel))
					{
						// Another weapon type goes through the Sunreach camp armory.
						OpenArmoryFor(*Profile, FCalItemRow(*Sel));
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
	if (DollView > 0.001f)
	{
		// Between the two columns of her paper doll, boots above the weapons. Close shots may pass behind the slots.
		const FDollLayout Doll(FVector2f(Out.Screen / CurrentViewportScale), CurrentDrawerWidth);
		const double ToLens = 2.0 * CurrentViewportScale * Doll.Scale / Out.Screen.X;
		const double Middle = Doll.Center * ToLens - 1.0;
		const double Half = FMath::Lerp(double(Doll.Gap), double(Doll.Room), FMath::Min(Zoom, 1.0)) * ToLens;
		Out.Left = FMath::Lerp(Out.Left, Half - Middle, double(DollView));
		Out.Right = FMath::Lerp(Out.Right, Half + Middle, double(DollView));
		const double Feet = Out.Shot.Bar * (1.0 - double(Doll.FeetAt / Doll.Height));
		Out.Bottom = FMath::Lerp(Out.Bottom, 1.0 - 2.0 * Feet, double(DollView));
	}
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
