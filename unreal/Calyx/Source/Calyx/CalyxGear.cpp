#include "CalyxGear.h"
#include "BellowBullRules.h"

#include "CalyxCommission.h"
#include "CalyxMachineData.h"

#include "Math/NumericLimits.h"
#include "Misc/Crc.h"
#include "Misc/Guid.h"

namespace CalyxGearInternal
{
	constexpr int32 MaxSalveStack = CalyxGear::MaxSalves;
	constexpr int32 StarterSalves = 3;
	constexpr int32 MinNameLen = 3;
	constexpr int32 MaxNameLen = 20;
	constexpr int32 SkillSlotCount = 4;
	constexpr uint8 EligiblePartMask = 0x03u;

	constexpr FCalItemInfo ItemTable[] =
	{
		// None
		{ TEXT("None"),               ECalSlot::None,      ECalWeight::None,   ECalRarity::Common, 1, 0,  0,  0, 0 },
		// Weapons (starter weapons each have 1 coil socket; Slot is catalogue default only)
		{ TEXT("Arc-Spear"),          ECalSlot::Primary,   ECalWeight::None,   ECalRarity::Common, 1, 1,  4, 18, 0 },
		{ TEXT("Hunter Bow"),         ECalSlot::Secondary, ECalWeight::None,   ECalRarity::Common, 1, 1,  0, 20, 0 },
		// Head: Design 1 = Reed Crown, Design 2 = Forge Visor
		{ TEXT("Reed Crown"),         ECalSlot::Head,      ECalWeight::Light,  ECalRarity::Common, 1, 0,  6,  3, 1 },
		{ TEXT("Forge Visor"),        ECalSlot::Head,      ECalWeight::Heavy,  ECalRarity::Rare,   1, 0, 14,  4, 2 },
		// Chest: Design 1 = Weaver Coat (1 socket), Design 2 = Foundry Cuirass (2 sockets, Lv 2)
		{ TEXT("Weaver Coat"),        ECalSlot::Chest,     ECalWeight::Light,  ECalRarity::Common, 1, 1, 12,  4, 1 },
		{ TEXT("Foundry Cuirass"),    ECalSlot::Chest,     ECalWeight::Heavy,  ECalRarity::Rare,   2, 2, 26,  6, 2 },
		// Gloves: Design 1 = Copper Guards, Design 2 = Bull Gauntlets (wearable on first boss kill)
		{ TEXT("Copper Guards"),      ECalSlot::Gloves,    ECalWeight::Medium, ECalRarity::Common, 1, 0,  7,  3, 1 },
		{ TEXT("Bull Gauntlets"),     ECalSlot::Gloves,    ECalWeight::Heavy,  ECalRarity::Rare,   1, 0, 15,  6, 2 },
		// Legs: Design 1 = Reed Gaiters, Design 2 = Furnace Greaves
		{ TEXT("Reed Gaiters"),       ECalSlot::Legs,      ECalWeight::Light,  ECalRarity::Common, 1, 0,  9,  2, 1 },
		{ TEXT("Furnace Greaves"),    ECalSlot::Legs,      ECalWeight::Heavy,  ECalRarity::Rare,   1, 0, 18,  4, 2 },
		// Back: Design 1 = Reed Charm, Design 2 = Scrap-Hound Mantle
		{ TEXT("Reed Charm"),         ECalSlot::Back,      ECalWeight::Light,  ECalRarity::Common, 1, 0,  4,  4, 1 },
		{ TEXT("Scrap-Hound Mantle"), ECalSlot::Back,      ECalWeight::Medium, ECalRarity::Rare,   1, 0, 10,  5, 2 },
		// Mod Coils (Focus & Tear Lv 1 for immediate first-boss socketing; Frost Lv 2; Mending Lv 3 Epic)
		{ TEXT("Focus Coil"),         ECalSlot::None,      ECalWeight::None,   ECalRarity::Rare,   1, 0,  0,  3, 0 },
		{ TEXT("Frost Coil"),         ECalSlot::None,      ECalWeight::None,   ECalRarity::Rare,   2, 0,  0,  2, 0 },
		{ TEXT("Tear Coil"),          ECalSlot::None,      ECalWeight::None,   ECalRarity::Rare,   1, 0,  0,  2, 0 },
		{ TEXT("Mending Coil"),       ECalSlot::None,      ECalWeight::None,   ECalRarity::Epic,   3, 0,  0,  2, 0 },
		// Consumable
		{ TEXT("Healing Salve"),      ECalSlot::None,      ECalWeight::None,   ECalRarity::Common, 1, 0,  0,  0, 0 },
		// Armory weapons (appended to preserve stable disk IDs; 1 coil socket each)
		{ TEXT("Shock-Maul"),         ECalSlot::Primary,   ECalWeight::None,   ECalRarity::Common, 1, 1,  2, 20, 0 },
		{ TEXT("Pulse Staff"),        ECalSlot::Secondary, ECalWeight::None,   ECalRarity::Common, 1, 1,  0, 19, 0 },
		{ TEXT("Mender's Staff"),     ECalSlot::Secondary, ECalWeight::None,   ECalRarity::Common, 1, 1,  0, 18, 0 },
		// Gathered material
		{ TEXT("Sunleaf"),            ECalSlot::None,      ECalWeight::None,   ECalRarity::Common, 1, 0,  0,  0, 0 },
	};

	static_assert(UE_ARRAY_COUNT(ItemTable) == static_cast<int32>(ECalItem::Count), "ItemTable must match ECalItem::Count");
	static_assert(static_cast<int32>(ECalItem::ArcSpear) == 1, "ECalItem order changed");
	static_assert(static_cast<int32>(ECalItem::BullGauntlets) == 8, "ECalItem order changed");
	static_assert(static_cast<int32>(ECalItem::HoundMantle) == 12, "ECalItem order changed");
	static_assert(static_cast<int32>(ECalItem::FocusCoil) == 13, "ECalItem order changed");
	static_assert(static_cast<int32>(ECalItem::HealingSalve) == 17, "ECalItem order changed");
	static_assert(static_cast<int32>(ECalItem::ShockMaul) == 18, "ECalItem order changed");
	static_assert(static_cast<int32>(ECalItem::PulseStaff) == 19, "ECalItem order changed");
	static_assert(static_cast<int32>(ECalItem::MenderStaff) == 20, "ECalItem order changed");
	static_assert(static_cast<int32>(ECalItem::Sunleaf) == 21, "ECalItem order changed");
	static_assert(static_cast<int32>(ECalSlot::Primary) == 1, "ECalSlot::Primary numeric value changed");
	static_assert(static_cast<int32>(ECalSlot::Secondary) == 2, "ECalSlot::Secondary numeric value changed");
	static_assert(CalyxRoster::WeaponCount == 5, "Update CalyxGear weapon helpers when WeaponCount changes");

	// What each level from 2 to 20 takes, added up. docs/11-levels-and-experience.md gives the steps, and a test compares them.
	// A save keeps the total, so a change here also needs an upgrade step in CalyxProfileStore.cpp.
	constexpr int32 LevelXpTable[CalyxGear::MaxLevel] =
	{
		0, 550, 1650, 3425, 6050,
		9650, 14375, 20375, 27350, 35850,
		45525, 56975, 69775, 84000, 100375,
		118350, 138725, 161625, 187225, 216500,
	};

	// Salvaging, Foraging, Forging and Brewing. Character levels used this table too, until save version 7.
	constexpr int32 SkillXpTable[CalyxGear::MaxLevel] =
	{
		0, 350, 875, 1625, 2650,
		4000, 5725, 7875, 10500, 13650,
		17375, 21725, 26750, 32500, 39025,
		46375, 54600, 63750, 73875, 85025,
	};

	// Weapon Mastery Lv 1..20; Mastery 2 (120 XP) unlocks slot 3 on first visit (2 valley hunts or 1 Bull).
	constexpr int32 MasteryXpTable[CalyxGear::MaxLevel] =
	{
		0, 120, 325, 645, 1110,
		1750, 2595, 3675, 5020, 6660,
		8625, 10945, 13650, 16770, 20335,
		24375, 28920, 34000, 39645, 45885,
	};

	// Zero-based skill slots: 0..2 unlocked immediately; slot 3 unlocks at Mastery 2.
	constexpr int32 SkillRequiredMastery[SkillSlotCount] = { 1, 1, 1, 2 };

	bool IsValidItemKind(ECalItem Kind)
	{
		const int32 Index = static_cast<int32>(Kind);
		return Index > 0 && Index < static_cast<int32>(ECalItem::Count);
	}

	bool IsValidSlotValue(ECalSlot Slot)
	{
		const int32 Value = static_cast<int32>(Slot);
		return Value >= static_cast<int32>(ECalSlot::None) && Value <= static_cast<int32>(ECalSlot::Back);
	}

	bool IsWeaponSlot(ECalSlot Slot)
	{
		return Slot == ECalSlot::Primary || Slot == ECalSlot::Secondary;
	}

	bool TryWeaponFromItem(ECalItem Kind, ECalyxWeapon& OutWeapon)
	{
		switch (Kind)
		{
		case ECalItem::ArcSpear:
			OutWeapon = ECalyxWeapon::Spear;
			return true;
		case ECalItem::HunterBow:
			OutWeapon = ECalyxWeapon::Bow;
			return true;
		case ECalItem::ShockMaul:
			OutWeapon = ECalyxWeapon::Maul;
			return true;
		case ECalItem::PulseStaff:
			OutWeapon = ECalyxWeapon::Pulse;
			return true;
		case ECalItem::MenderStaff:
			OutWeapon = ECalyxWeapon::Mender;
			return true;
		default:
			return false;
		}
	}

	int32* WeaponXPPtr(FCalProgress& State, ECalyxWeapon Weapon)
	{
		switch (Weapon)
		{
		case ECalyxWeapon::Spear:  return &State.SpearXP;
		case ECalyxWeapon::Bow:    return &State.BowXP;
		case ECalyxWeapon::Maul:   return &State.MaulXP;
		case ECalyxWeapon::Pulse:  return &State.PulseXP;
		case ECalyxWeapon::Mender: return &State.MenderXP;
		default:                   return nullptr;
		}
	}

	bool IsSpaceCode(uint32 Code)
	{
		return Code == 0x0020u
			|| Code == 0x00A0u
			|| Code == 0x1680u
			|| (Code >= 0x2000u && Code <= 0x200Au)
			|| Code == 0x202Fu
			|| Code == 0x205Fu
			|| Code == 0x3000u;
	}

	bool IsDisallowedControl(uint32 Code)
	{
		if (Code <= 0x001Fu || (Code >= 0x007Fu && Code <= 0x009Fu))
		{
			return true;
		}
		if (Code == 0x061Cu || (Code >= 0x200Bu && Code <= 0x200Fu)
			|| (Code >= 0x2028u && Code <= 0x202Eu)
			|| (Code >= 0x2060u && Code <= 0x206Fu)
			|| Code == 0xFEFFu)
		{
			return true;
		}
		// Reject UTF-16 surrogates (emoji / non-BMP / unpaired).
		return Code >= 0xD800u && Code <= 0xDFFFu;
	}

	// Locale-independent BMP letter classifier supporting ASCII and regional European/global names.
	bool IsCleanLetter(uint32 Code)
	{
		if ((Code >= 0x0041u && Code <= 0x005Au) || (Code >= 0x0061u && Code <= 0x007Au))
		{
			return true; // ASCII A-Z, a-z
		}
		if ((Code >= 0x00C0u && Code <= 0x00D6u) || (Code >= 0x00D8u && Code <= 0x00F6u) || (Code >= 0x00F8u && Code <= 0x00FFu))
		{
			return true; // Latin-1 Supplement letters
		}
		if (Code >= 0x0100u && Code <= 0x024Fu)
		{
			return true; // Latin Extended-A & B (Polish, Czech, Baltic, Turkish, etc.)
		}
		if (Code >= 0x1E00u && Code <= 0x1EFFu)
		{
			return true; // Latin Extended Additional (Vietnamese, Welsh, etc.)
		}
		if (Code == 0x0386u || (Code >= 0x0388u && Code <= 0x038Au) || Code == 0x038Cu
			|| (Code >= 0x038Eu && Code <= 0x03A1u) || (Code >= 0x03A3u && Code <= 0x03CEu)
			|| (Code >= 0x03D0u && Code <= 0x03FFu))
		{
			return true; // Greek
		}
		if ((Code >= 0x0400u && Code <= 0x0481u) || (Code >= 0x048Au && Code <= 0x04FFu))
		{
			return true; // Cyrillic
		}
		if ((Code >= 0x0531u && Code <= 0x0556u) || (Code >= 0x0561u && Code <= 0x0587u))
		{
			return true; // Armenian
		}
		if ((Code >= 0x05D0u && Code <= 0x05EAu) || (Code >= 0x0621u && Code <= 0x064Au)
			|| (Code >= 0x0904u && Code <= 0x0939u) || (Code >= 0x10D0u && Code <= 0x10FAu))
		{
			return true; // Hebrew, Arabic, Devanagari, Georgian
		}
		if ((Code >= 0x3041u && Code <= 0x3096u) || (Code >= 0x30A1u && Code <= 0x30FAu)
			|| (Code >= 0x4E00u && Code <= 0x9FFFu) || (Code >= 0xAC00u && Code <= 0xD7A3u))
		{
			return true; // Hiragana, Katakana, CJK, Hangul
		}
		return false;
	}

	// Deterministic, locale-independent case folding for normalized uniqueness keys.
	TCHAR FoldLower(TCHAR Ch)
	{
		const uint32 Code = static_cast<uint32>(Ch);
		if (Code >= 0x0041u && Code <= 0x005Au)
		{
			return static_cast<TCHAR>(Code + 0x20u);
		}
		if ((Code >= 0x00C0u && Code <= 0x00D6u) || (Code >= 0x00D8u && Code <= 0x00DEu))
		{
			return static_cast<TCHAR>(Code + 0x20u);
		}
		if (Code >= 0x0100u && Code <= 0x012Eu)
		{
			return static_cast<TCHAR>((Code & 1u) == 0u ? Code + 1u : Code);
		}
		if (Code == 0x0130u)
		{
			return TEXT('i');
		}
		if (Code >= 0x0132u && Code <= 0x0136u)
		{
			return static_cast<TCHAR>((Code & 1u) == 0u ? Code + 1u : Code);
		}
		if (Code >= 0x0139u && Code <= 0x0147u)
		{
			return static_cast<TCHAR>((Code & 1u) == 1u ? Code + 1u : Code);
		}
		if (Code >= 0x014Au && Code <= 0x0176u)
		{
			return static_cast<TCHAR>((Code & 1u) == 0u ? Code + 1u : Code);
		}
		if (Code == 0x0178u)
		{
			return static_cast<TCHAR>(0x00FFu);
		}
		if (Code >= 0x0179u && Code <= 0x017Du)
		{
			return static_cast<TCHAR>((Code & 1u) == 1u ? Code + 1u : Code);
		}
		if (Code == 0x1E9Eu)
		{
			return static_cast<TCHAR>(0x00DFu);
		}
		if ((Code >= 0x1E00u && Code <= 0x1E95u) || (Code >= 0x1EA0u && Code <= 0x1EFFu))
		{
			return static_cast<TCHAR>((Code & 1u) == 0u ? Code + 1u : Code);
		}
		if ((Code >= 0x0391u && Code <= 0x03A1u) || (Code >= 0x03A3u && Code <= 0x03ABu))
		{
			return static_cast<TCHAR>(Code + 0x20u);
		}
		if (Code >= 0x0400u && Code <= 0x040Fu)
		{
			return static_cast<TCHAR>(Code + 0x50u);
		}
		if (Code >= 0x0410u && Code <= 0x042Fu)
		{
			return static_cast<TCHAR>(Code + 0x20u);
		}
		return Ch;
	}

	int32 AddClamped(int32 Current, int32 Delta, int32 Cap)
	{
		const int64 EffectiveCap = FMath::Max<int64>(Cap, Current);
		const int64 Sum = static_cast<int64>(Current) + static_cast<int64>(Delta);
		return static_cast<int32>(FMath::Clamp<int64>(Sum, 0, EffectiveCap));
	}

	FGuid MakeUniqueGuid(const FCalProgress& State)
	{
		for (;;)
		{
			const FGuid Candidate = FGuid::NewGuid();
			if (Candidate.IsValid() && CalyxGear::Find(State, Candidate) == nullptr)
			{
				return Candidate;
			}
		}
	}

	bool HasCoilAnywhere(const FCalProgress& State, ECalItem CoilKind)
	{
		for (const FCalItemRow& Row : State.Items)
		{
			if (Row.Kind == CoilKind)
			{
				return true;
			}
			for (const ECalItem Socketed : Row.Coils)
			{
				if (Socketed == CoilKind)
				{
					return true;
				}
			}
		}
		return false;
	}

	int32 TotalSalves(const FCalProgress& State)
	{
		int32 Total = 0;
		for (const FCalItemRow& Row : State.Items)
		{
			if (Row.Kind == ECalItem::HealingSalve)
			{
				Total += Row.Quantity;
			}
		}
		return Total;
	}

	bool AddUniqueItem(FCalProgress& State, ECalItem Kind, FString& Error)
	{
		if (CalyxGear::BagCount(State) >= CalyxGear::BagSize)
		{
			Error = CalyxGear::LootNeedsSpace;
			return false;
		}
		FCalItemRow Row;
		Row.Id = MakeUniqueGuid(State);
		Row.Kind = Kind;
		Row.Equipped = ECalSlot::None;
		Row.Quantity = 1;
		State.Items.Add(MoveTemp(Row));
		return true;
	}

	// Waits for a level at which the piece can be worn.
	bool NeedsSignature(const FCalProgress& State, ECalItem Kind)
	{
		return (State.Signatures & CalyxGear::SignatureBit(Kind)) == 0u
			&& CalyxGear::Info(Kind).Level <= CalyxGear::Level(State.XP);
	}

	bool AddSignature(FCalProgress& State, ECalItem Kind, FString& Error)
	{
		if (!AddUniqueItem(State, Kind, Error))
		{
			return false;
		}
		State.Signatures |= CalyxGear::SignatureBit(Kind);
		return true;
	}

	bool ReplenishSalveOrShards(FCalProgress& State, int32 FallbackShards, FString& Error)
	{
		if (TotalSalves(State) >= MaxSalveStack)
		{
			State.Shards = AddClamped(State.Shards, FallbackShards, MAX_int32);
			return true;
		}
		for (FCalItemRow& Row : State.Items)
		{
			if (Row.Kind == ECalItem::HealingSalve && Row.Equipped == ECalSlot::None && Row.Quantity < MaxSalveStack)
			{
				++Row.Quantity;
				return true;
			}
		}
		if (CalyxGear::BagCount(State) >= CalyxGear::BagSize)
		{
			Error = CalyxGear::LootNeedsSpace;
			return false;
		}
		FCalItemRow Row;
		Row.Id = MakeUniqueGuid(State);
		Row.Kind = ECalItem::HealingSalve;
		Row.Equipped = ECalSlot::None;
		Row.Quantity = 1;
		State.Items.Add(MoveTemp(Row));
		return true;
	}

	// Plain pieces carry no roll at all, so that two equal pieces always compare equal.
	bool IsRollValid(const FCalItemRow& Row)
	{
		if (Row.ItemLevel == 0)
		{
			return Row.Quality == ECalRarity::Common && Row.Affixes.Num() == 0 && Row.Pending.Num() == 0;
		}
		if (!CalyxGear::IsGear(Row.Kind) || Row.ItemLevel > CalyxGear::MaxItemLevel || Row.Quality >= ECalRarity::Count)
		{
			return false;
		}
		for (const TArray<FCalAffix>* Set : { &Row.Affixes, &Row.Pending })
		{
			if (Set->Num() > CalyxGear::MaxAffixes)
			{
				return false;
			}
			uint32 Seen = 0;
			for (const FCalAffix& Affix : *Set)
			{
				const uint32 Bit = 1u << static_cast<uint32>(Affix.Stat);
				if (Affix.Stat == ECalAffix::None || Affix.Stat >= ECalAffix::Count || (Seen & Bit) != 0u
					|| Affix.Value < 1 || Affix.Value > 1000)
				{
					return false;
				}
				Seen |= Bit;
			}
		}
		return true;
	}

	void ApplyAffixStats(const FCalItemRow& Row, FCalGearStats& Out)
	{
		for (const FCalAffix& Affix : Row.Affixes)
		{
			const float Part = static_cast<float>(Affix.Value) * 0.001f;
			switch (Affix.Stat)
			{
			case ECalAffix::Might:   Out.Power += Affix.Value; break;
			case ECalAffix::Guard:   Out.Armor += Affix.Value; break;
			case ECalAffix::Focus:   Out.WeakScale += Part; break;
			case ECalAffix::Tearing: Out.TearScale += Part; break;
			case ECalAffix::Frost:   Out.FrostScale += Part; break;
			case ECalAffix::Mending: Out.HealingScale += Part; break;
			case ECalAffix::Vigor:   Out.RegenScale += Part; break;
			case ECalAffix::Haste:   Out.CooldownScale -= Part; break;
			default: break;
			}
		}
	}

	void ApplyCoilStats(ECalItem Coil, FCalGearStats& Out)
	{
		Out.Power += CalyxGear::Info(Coil).Power;
		switch (Coil)
		{
		case ECalItem::FocusCoil:
			Out.WeakScale += 0.15f;
			break;
		case ECalItem::FrostCoil:
			Out.FrostScale += 0.20f;
			break;
		case ECalItem::TearCoil:
			Out.TearScale += 0.12f;
			break;
		case ECalItem::MendingCoil:
			Out.HealingScale += 0.10f;
			Out.RegenScale += 0.05f;
			break;
		default:
			break;
		}
	}

	// What each machine is made of decides what can be made from it. Order: Hound, Sower, Fanear, Bellow-Bull.
	ECalItem RollDropKind(int32 Machine, ECalyxWeapon Held, FRandomStream& Dice)
	{
		static constexpr ECalItem Pools[4][6] =
		{
			{ ECalItem::HoundMantle, ECalItem::HoundMantle, ECalItem::CopperGuards, ECalItem::BullGauntlets, ECalItem::ReedGaiters, ECalItem::WeaverCoat },
			{ ECalItem::FurnaceGreaves, ECalItem::ReedGaiters, ECalItem::FoundryCuirass, ECalItem::WeaverCoat, ECalItem::ReedCharm, ECalItem::CopperGuards },
			{ ECalItem::ForgeVisor, ECalItem::ReedCrown, ECalItem::ReedCharm, ECalItem::WeaverCoat, ECalItem::ReedCrown, ECalItem::ReedGaiters },
			{ ECalItem::BullGauntlets, ECalItem::FoundryCuirass, ECalItem::FurnaceGreaves, ECalItem::ForgeVisor, ECalItem::HoundMantle, ECalItem::BullGauntlets },
		};
		if (Dice.FRand() < 0.28f)
		{
			// Usually the kind of weapon that earned it.
			return CalyxGear::WeaponKind(Dice.FRand() < 0.6f ? Held
				: static_cast<ECalyxWeapon>(Dice.RandRange(0, CalyxRoster::WeaponCount - 1)));
		}
		return Pools[FMath::Clamp(Machine, 0, 3)][Dice.RandRange(0, 5)];
	}

	ECalRarity RollDropQuality(bool bBoss, int32 BrokenParts, FRandomStream& Dice)
	{
		// Ordinary machines: 2% epic, 10% rare, 30% uncommon. A boss never drops common gear.
		const float Epic = (bBoss ? 0.10f : 0.02f) + 0.01f * BrokenParts;
		const float Rare = Epic + (bBoss ? 0.35f : 0.10f) + 0.05f * BrokenParts;
		const float Uncommon = Rare + (bBoss ? 1.f : 0.30f) + 0.05f * BrokenParts;
		const float Luck = Dice.FRand();
		return Luck < Epic ? ECalRarity::Epic : Luck < Rare ? ECalRarity::Rare : Luck < Uncommon ? ECalRarity::Uncommon : ECalRarity::Common;
	}

	void ApplyWeightStats(ECalWeight Weight, FCalGearStats& Out)
	{
		switch (Weight)
		{
		case ECalWeight::Heavy:
			Out.ThreatScale += 0.08f;
			Out.RegenScale -= 0.04f;
			break;
		case ECalWeight::Medium:
			Out.WeakScale += 0.03f;
			Out.RegenScale += 0.03f;
			break;
		case ECalWeight::Light:
			Out.FrostScale += 0.04f;
			Out.HealingScale += 0.04f;
			Out.CooldownScale -= 0.03f;
			break;
		default:
			break;
		}
	}
}

namespace CalyxGear
{
	const FCalItemInfo& Info(ECalItem Kind)
	{
		const int32 Index = static_cast<int32>(Kind);
		if (Index <= 0 || Index >= static_cast<int32>(ECalItem::Count))
		{
			return CalyxGearInternal::ItemTable[0];
		}
		return CalyxGearInternal::ItemTable[Index];
	}

	bool IsCoil(ECalItem Kind)
	{
		return Kind == ECalItem::FocusCoil
			|| Kind == ECalItem::FrostCoil
			|| Kind == ECalItem::TearCoil
			|| Kind == ECalItem::MendingCoil;
	}

	bool IsWeapon(ECalItem Kind)
	{
		ECalyxWeapon Unused = ECalyxWeapon::Spear;
		return CalyxGearInternal::TryWeaponFromItem(Kind, Unused);
	}

	int32 StackLimit(ECalItem Kind)
	{
		switch (Kind)
		{
		case ECalItem::HealingSalve: return MaxSalves;
		case ECalItem::Sunleaf:      return MaxSunleaf;
		default:                     return 1;
		}
	}

	ECalItem WeaponKind(ECalyxWeapon Weapon)
	{
		switch (Weapon)
		{
		case ECalyxWeapon::Spear:  return ECalItem::ArcSpear;
		case ECalyxWeapon::Bow:    return ECalItem::HunterBow;
		case ECalyxWeapon::Maul:   return ECalItem::ShockMaul;
		case ECalyxWeapon::Pulse:  return ECalItem::PulseStaff;
		case ECalyxWeapon::Mender: return ECalItem::MenderStaff;
		default:                   return ECalItem::None;
		}
	}

	bool IsLookValid(const FCalLook& Look)
	{
		return Look.Build <= 2
			&& Look.Face <= 4
			&& Look.Tone <= 6
			&& Look.Style <= 4
			&& Look.Hair <= 8
			&& Look.Iris <= 5
			&& Look.Freckles <= 2
			&& Look.Mark <= 4
			&& Look.Pigment <= 3
			&& Look.Dye <= 7;
	}

	bool CheckName(const FString& Raw, FString& Clean, FString& Key, FString& Error)
	{
		using namespace CalyxGearInternal;

		const FString Input = Raw;
		Clean.Reset();
		Key.Reset();
		Error.Reset();

		// Reject disallowed control or invisible formatting characters anywhere in input.
		for (int32 i = 0; i < Input.Len(); ++i)
		{
			if (IsDisallowedControl(static_cast<uint32>(Input[i])))
			{
				Error = TEXT("Name may only use letters, spaces, apostrophes, or hyphens.");
				return false;
			}
		}

		// Trim leading and trailing space separators.
		int32 Start = 0;
		int32 End = Input.Len();
		while (Start < End && IsSpaceCode(static_cast<uint32>(Input[Start])))
		{
			++Start;
		}
		while (End > Start && IsSpaceCode(static_cast<uint32>(Input[End - 1])))
		{
			--End;
		}

		if (Start >= End)
		{
			Error = TEXT("Name must be 3 to 20 characters.");
			return false;
		}

		FString OutClean;
		FString OutKey;
		OutClean.Reserve(End - Start);
		OutKey.Reserve(End - Start);

		bool bPrevWasSeparator = false;
		bool bPrevWasSpace = false;
		int32 LetterCount = 0;

		for (int32 i = Start; i < End; ++i)
		{
			const uint32 Code = static_cast<uint32>(Input[i]);
			if (IsSpaceCode(Code))
			{
				if (bPrevWasSpace)
				{
					continue; // Collapse multiple internal spaces into one.
				}
				if (bPrevWasSeparator)
				{
					Error = TEXT("Use apostrophes or hyphens only between letters.");
					return false;
				}
				OutClean.AppendChar(TEXT(' '));
				OutKey.AppendChar(TEXT(' '));
				bPrevWasSpace = true;
				bPrevWasSeparator = true;
				continue;
			}

			if (Code == 0x0027u || Code == 0x2019u || Code == 0x002Du)
			{
				const TCHAR Normalized = (Code == 0x002Du) ? TEXT('-') : TEXT('\'');
				if (OutClean.IsEmpty() || bPrevWasSeparator)
				{
					Error = TEXT("Use apostrophes or hyphens only between letters.");
					return false;
				}
				OutClean.AppendChar(Normalized);
				OutKey.AppendChar(Normalized);
				bPrevWasSpace = false;
				bPrevWasSeparator = true;
				continue;
			}

			if (!IsCleanLetter(Code))
			{
				Error = TEXT("Name may only use letters, spaces, apostrophes, or hyphens.");
				return false;
			}

			const TCHAR Letter = Input[i];
			OutClean.AppendChar(Letter);
			OutKey.AppendChar(FoldLower(Letter));
			bPrevWasSpace = false;
			bPrevWasSeparator = false;
			++LetterCount;
		}

		if (bPrevWasSeparator)
		{
			Error = TEXT("Use apostrophes or hyphens only between letters.");
			return false;
		}

		if (OutClean.Len() < MinNameLen || OutClean.Len() > MaxNameLen || LetterCount < 2)
		{
			Error = TEXT("Name must be 3 to 20 characters.");
			return false;
		}

		Clean = MoveTemp(OutClean);
		Key = MoveTemp(OutKey);
		return true;
	}

	int32 Level(int32 XP)
	{
		if (XP <= 0)
		{
			return 1;
		}
		for (int32 L = MaxLevel; L >= 1; --L)
		{
			if (XP >= CalyxGearInternal::LevelXpTable[L - 1])
			{
				return L;
			}
		}
		return 1;
	}

	int32 LevelXP(int32 InLevel)
	{
		if (InLevel <= 1)
		{
			return 0;
		}
		const int32 Clamped = FMath::Min(InLevel, MaxLevel);
		return CalyxGearInternal::LevelXpTable[Clamped - 1];
	}

	int32 SkillLevel(int32 SkillXP)
	{
		for (int32 L = MaxLevel; L > 1; --L)
		{
			if (SkillXP >= CalyxGearInternal::SkillXpTable[L - 1])
			{
				return L;
			}
		}
		return 1;
	}

	int32 SkillLevelXP(int32 InLevel)
	{
		return CalyxGearInternal::SkillXpTable[FMath::Clamp(InLevel, 1, MaxLevel) - 1];
	}

	int32 Mastery(int32 InWeaponXP)
	{
		if (InWeaponXP <= 0)
		{
			return 1;
		}
		for (int32 M = MaxLevel; M >= 1; --M)
		{
			if (InWeaponXP >= CalyxGearInternal::MasteryXpTable[M - 1])
			{
				return M;
			}
		}
		return 1;
	}

	int32 MasteryXP(int32 InLevel)
	{
		if (InLevel <= 1)
		{
			return 0;
		}
		const int32 Clamped = FMath::Min(InLevel, MaxLevel);
		return CalyxGearInternal::MasteryXpTable[Clamped - 1];
	}

	int32 WeaponXP(const FCalProgress& State, ECalyxWeapon Weapon)
	{
		switch (Weapon)
		{
		case ECalyxWeapon::Spear:  return State.SpearXP;
		case ECalyxWeapon::Bow:    return State.BowXP;
		case ECalyxWeapon::Maul:   return State.MaulXP;
		case ECalyxWeapon::Pulse:  return State.PulseXP;
		case ECalyxWeapon::Mender: return State.MenderXP;
		default:                   return 0;
		}
	}

	bool SkillUnlocked(int32 InWeaponXP, int32 Slot)
	{
		if (Slot < 0 || Slot >= CalyxGearInternal::SkillSlotCount)
		{
			return false;
		}
		return Mastery(InWeaponXP) >= CalyxGearInternal::SkillRequiredMastery[Slot];
	}

	int32 BagCount(const FCalProgress& State)
	{
		int32 Count = 0;
		for (const FCalItemRow& Row : State.Items)
		{
			if (Row.Equipped == ECalSlot::None)
			{
				++Count;
			}
		}
		return Count;
	}

	int32 ItemCount(const FCalProgress& State, ECalItem Kind)
	{
		int32 Total = 0;
		for (const FCalItemRow& Row : State.Items)
		{
			if (Row.Kind == Kind)
			{
				Total += Row.Quantity;
			}
		}
		return Total;
	}

	bool Owns(const FCalProgress& State, ECalItem Kind)
	{
		return CalyxGearInternal::HasCoilAnywhere(State, Kind);
	}

	int32 AddSkillXP(int32 Current, int32 Gain)
	{
		return CalyxGearInternal::AddClamped(Current, FMath::Max(0, Gain), SkillLevelXP(MaxLevel));
	}

	const FCalItemRow* Find(const FCalProgress& State, const FGuid& Id)
	{
		if (!Id.IsValid())
		{
			return nullptr;
		}
		for (const FCalItemRow& Row : State.Items)
		{
			if (Row.Id == Id)
			{
				return &Row;
			}
		}
		return nullptr;
	}

	const FCalItemRow* Worn(const FCalProgress& State, ECalSlot Slot)
	{
		if (Slot == ECalSlot::None || !CalyxGearInternal::IsValidSlotValue(Slot))
		{
			return nullptr;
		}
		for (const FCalItemRow& Row : State.Items)
		{
			if (Row.Equipped == Slot)
			{
				return &Row;
			}
		}
		return nullptr;
	}

	ECalyxWeapon WeaponAt(const FCalProgress& State, bool bSecondary)
	{
		const FCalItemRow* Row = Worn(State, bSecondary ? ECalSlot::Secondary : ECalSlot::Primary);
		ECalyxWeapon Weapon = bSecondary ? ECalyxWeapon::Bow : ECalyxWeapon::Spear;
		if (Row && CalyxGearInternal::TryWeaponFromItem(Row->Kind, Weapon))
		{
			return Weapon;
		}
		return bSecondary ? ECalyxWeapon::Bow : ECalyxWeapon::Spear;
	}

	bool Wields(const FCalProgress& State, ECalItem Kind)
	{
		const FCalItemRow* Primary = Worn(State, ECalSlot::Primary);
		const FCalItemRow* Secondary = Worn(State, ECalSlot::Secondary);
		return IsWeapon(Kind) && ((Primary && Primary->Kind == Kind) || (Secondary && Secondary->Kind == Kind));
	}

	bool IsValid(const FCalProgress& State)
	{
		using namespace CalyxGearInternal;

		if (State.Revision < 1
			|| State.XP < 0
			|| State.SpearXP < 0
			|| State.BowXP < 0
			|| State.MaulXP < 0
			|| State.PulseXP < 0
			|| State.MenderXP < 0
			|| State.Shards < 0
			|| State.Salvage < 0
			|| State.SalvagingXP < 0
			|| State.ForagingXP < 0
			|| State.ForgingXP < 0
			|| State.BrewingXP < 0
			|| (State.Signatures & ~AllSignatures) != 0u
			|| State.Bought.Num() > ShelfSize
			|| !CalyxCommission::AreValid(State.Parts)
			|| !IsLookValid(State.Look))
		{
			return false;
		}

		FString Clean, Key, Error;
		if (!CheckName(State.Name, Clean, Key, Error) || Clean != State.Name)
		{
			return false;
		}

		const int32 PlayerLevel = Level(State.XP);
		TSet<FGuid> SeenIds;
		SeenIds.Reserve(State.Items.Num());
		uint32 EquippedMask = 0;
		int32 BagUsed = 0;
		int32 Leaves = 0;
		ECalItem PrimaryKind = ECalItem::None;
		ECalItem SecondaryKind = ECalItem::None;

		for (const FCalItemRow& Row : State.Items)
		{
			if (!Row.Id.IsValid() || SeenIds.Contains(Row.Id))
			{
				return false;
			}
			SeenIds.Add(Row.Id);

			if (!IsValidItemKind(Row.Kind) || !IsValidSlotValue(Row.Equipped))
			{
				return false;
			}

			const FCalItemInfo& Meta = Info(Row.Kind);
			if (!IsRollValid(Row))
			{
				return false;
			}
			if (Row.Quantity < 1 || Row.Quantity > StackLimit(Row.Kind))
			{
				return false;
			}
			if (Row.Kind == ECalItem::Sunleaf)
			{
				// Each row is at most 30 here, and the early exit keeps the running total small.
				Leaves += Row.Quantity;
				if (Leaves > MaxSunleaf)
				{
					return false;
				}
			}

			if (Row.Equipped == ECalSlot::None)
			{
				++BagUsed;
			}
			else
			{
				if (IsWeapon(Row.Kind))
				{
					if (!IsWeaponSlot(Row.Equipped) || PlayerLevel < RequiredLevel(Row))
					{
						return false;
					}
					if (Row.Equipped == ECalSlot::Primary)
					{
						PrimaryKind = Row.Kind;
					}
					else
					{
						SecondaryKind = Row.Kind;
					}
				}
				else
				{
					if (Meta.Slot == ECalSlot::None || IsWeaponSlot(Meta.Slot) || Row.Equipped != Meta.Slot || PlayerLevel < RequiredLevel(Row))
					{
						return false;
					}
				}
				const uint32 Bit = 1u << static_cast<uint32>(Row.Equipped);
				if ((EquippedMask & Bit) != 0u)
				{
					return false;
				}
				EquippedMask |= Bit;
			}

			if (Row.Coils.Num() > Meta.Sockets)
			{
				return false;
			}
			for (const ECalItem CoilKind : Row.Coils)
			{
				if (!IsCoil(CoilKind) || PlayerLevel < Info(CoilKind).Level)
				{
					return false;
				}
			}
		}

		// Both entries in the equipped weapon pair must resolve to two distinct real inventory weapons.
		constexpr uint32 Pair = (1u << static_cast<uint32>(ECalSlot::Primary))
			| (1u << static_cast<uint32>(ECalSlot::Secondary));
		return BagUsed <= BagSize
			&& (EquippedMask & Pair) == Pair
			&& PrimaryKind != ECalItem::None
			&& SecondaryKind != ECalItem::None
			&& PrimaryKind != SecondaryKind;
	}

	FCalGearStats Stats(const FCalProgress& State, ECalyxWeapon Weapon)
	{
		using namespace CalyxGearInternal;

		FCalGearStats Out;
		const int32 PlayerLevel = Level(State.XP);
		const int32 ActiveMastery = Mastery(WeaponXP(State, Weapon));

		// Baseline character level and active weapon mastery progression.
		Out.Armor += (PlayerLevel - 1) * 2;
		Out.Power += (PlayerLevel - 1) * 3 + (ActiveMastery - 1) * 2;
		Out.CooldownScale -= static_cast<float>(ActiveMastery - 1) * 0.005f;

		// Active weapon (stowed or bagged weapons do not add stats or coils).
		const ECalItem WantedKind = WeaponKind(Weapon);
		const FCalItemRow* ActiveWeapon = nullptr;
		if (WantedKind != ECalItem::None)
		{
			const FCalItemRow* PrimaryRow = Worn(State, ECalSlot::Primary);
			const FCalItemRow* SecondaryRow = Worn(State, ECalSlot::Secondary);
			if (PrimaryRow && PrimaryRow->Kind == WantedKind)
			{
				ActiveWeapon = PrimaryRow;
			}
			else if (SecondaryRow && SecondaryRow->Kind == WantedKind)
			{
				ActiveWeapon = SecondaryRow;
			}
		}
		if (ActiveWeapon)
		{
			Out.Armor += Armor(*ActiveWeapon);
			Out.Power += Power(*ActiveWeapon);
			ApplyAffixStats(*ActiveWeapon, Out);
			for (const ECalItem Coil : ActiveWeapon->Coils)
			{
				ApplyCoilStats(Coil, Out);
			}
		}

		// Worn armor slots (Head, Chest, Gloves, Legs, Back) and Chest coils.
		static constexpr ECalSlot ArmorSlots[5] =
		{
			ECalSlot::Head, ECalSlot::Chest, ECalSlot::Gloves, ECalSlot::Legs, ECalSlot::Back
		};
		for (const ECalSlot Slot : ArmorSlots)
		{
			if (const FCalItemRow* Piece = Worn(State, Slot))
			{
				Out.Armor += Armor(*Piece);
				Out.Power += Power(*Piece);
				ApplyWeightStats(Info(Piece->Kind).Weight, Out);
				ApplyAffixStats(*Piece, Out);
				for (const ECalItem Coil : Piece->Coils)
				{
					ApplyCoilStats(Coil, Out);
				}
			}
		}

		Out.HitScale = FMath::Clamp(0.85f + static_cast<float>(FMath::Max(0, Out.Power)) * 0.0075f, 0.5f, 3.0f);
		Out.DamageTaken = FMath::Clamp(100.0f / (100.0f + static_cast<float>(FMath::Max(0, Out.Armor))), 0.35f, 1.0f);
		Out.WeakScale = FMath::Clamp(Out.WeakScale, 0.5f, 3.0f);
		Out.TearScale = FMath::Clamp(Out.TearScale, 0.5f, 3.0f);
		Out.FrostScale = FMath::Clamp(Out.FrostScale, 0.5f, 3.0f);
		Out.HealingScale = FMath::Clamp(Out.HealingScale, 0.5f, 3.0f);
		Out.RegenScale = FMath::Clamp(Out.RegenScale, 0.5f, 2.0f);
		Out.CooldownScale = FMath::Clamp(Out.CooldownScale, 0.60f, 1.5f);
		Out.ThreatScale = FMath::Clamp(Out.ThreatScale, 0.5f, 3.0f);
		return Out;
	}

	FCalGearStats Stats(const FCalProgress& State, bool bBow)
	{
		return Stats(State, bBow ? ECalyxWeapon::Bow : ECalyxWeapon::Spear);
	}

	FCalOutfit Outfit(const FCalProgress& State)
	{
		FCalOutfit Out;
		Out.bActive = true;
		Out.Look = State.Look;

		auto DesignFor = [&State](ECalSlot Slot) -> uint8
		{
			const FCalItemRow* Row = Worn(State, Slot);
			return Row ? Info(Row->Kind).Design : 0;
		};

		Out.Head = State.Look.bHideHelmet ? 0 : DesignFor(ECalSlot::Head);
		Out.Chest = DesignFor(ECalSlot::Chest);
		Out.Gloves = DesignFor(ECalSlot::Gloves);
		Out.Legs = DesignFor(ECalSlot::Legs);
		Out.Back = DesignFor(ECalSlot::Back);
		Out.Primary = WeaponAt(State, false);
		Out.Secondary = WeaponAt(State, true);
		for (const FCalItemRow& Row : State.Items) if (Row.Equipped != ECalSlot::None) Out.SetQuality(Row.Equipped, Quality(Row));
		return Out;
	}

	FCalProgress Starter(const FString& CleanName, const FCalLook& Look)
	{
		using namespace CalyxGearInternal;

		FCalProgress State;
		FString Clean, Key, Error;
		State.Name = CheckName(CleanName, Clean, Key, Error) ? Clean : CleanName;
		State.Look = Look;
		State.Revision = 1;

		auto Push = [&State](ECalItem Kind, ECalSlot Equipped, int32 Quantity)
		{
			FCalItemRow Row;
			Row.Id = MakeUniqueGuid(State);
			Row.Kind = Kind;
			Row.Equipped = Equipped;
			Row.Quantity = Quantity;
			State.Items.Add(MoveTemp(Row));
		};

		// Automatically equipped weapons and modest cloth kit.
		Push(ECalItem::ArcSpear, ECalSlot::Primary, 1);
		Push(ECalItem::HunterBow, ECalSlot::Secondary, 1);
		Push(ECalItem::WeaverCoat, ECalSlot::Chest, 1);
		Push(ECalItem::ReedGaiters, ECalSlot::Legs, 1);

		// Immediately wearable workshop pieces in bag so first-time users can alter silhouette right away.
		Push(ECalItem::ReedCrown, ECalSlot::None, 1);
		Push(ECalItem::CopperGuards, ECalSlot::None, 1);
		Push(ECalItem::ReedCharm, ECalSlot::None, 1);
		Push(ECalItem::HealingSalve, ECalSlot::None, StarterSalves);

		return State;
	}

	bool Equip(FCalProgress& State, const FGuid& Id, bool bWear, FString& Error)
	{
		using namespace CalyxGearInternal;

		Error.Reset();
		if (!IsValid(State))
		{
			Error = TEXT("Character inventory state is invalid.");
			return false;
		}
		if (!Id.IsValid())
		{
			Error = TEXT("Item not found.");
			return false;
		}

		FCalProgress Next = State;
		int32 TargetIndex = INDEX_NONE;
		for (int32 i = 0; i < Next.Items.Num(); ++i)
		{
			if (Next.Items[i].Id == Id)
			{
				TargetIndex = i;
				break;
			}
		}
		if (TargetIndex == INDEX_NONE)
		{
			Error = TEXT("You do not own that item.");
			return false;
		}

		FCalItemRow& Target = Next.Items[TargetIndex];
		const FCalItemInfo& Meta = Info(Target.Kind);
		if (Meta.Slot == ECalSlot::None)
		{
			Error = FString::Printf(TEXT("%s cannot be equipped."), Meta.Name);
			return false;
		}

		if (bWear)
		{
			if (Target.Equipped != ECalSlot::None)
			{
				Error = FString::Printf(TEXT("%s is already equipped."), Meta.Name);
				return false;
			}
			// A better spear can replace a spear anywhere. Changing to another weapon type still happens at the armory.
			ECalSlot WearSlot = Meta.Slot;
			if (IsWeapon(Target.Kind))
			{
				if (!Wields(Next, Target.Kind))
				{
					Error = TEXT("Change weapon types at the Sunreach armory.");
					return false;
				}
				const FCalItemRow* Primary = Worn(Next, ECalSlot::Primary);
				WearSlot = Primary && Primary->Kind == Target.Kind ? ECalSlot::Primary : ECalSlot::Secondary;
			}

			const int32 PlayerLevel = Level(Next.XP);
			if (PlayerLevel < RequiredLevel(Target))
			{
				Error = FString::Printf(TEXT("%s requires level %d."), Meta.Name, RequiredLevel(Target));
				return false;
			}
			for (const ECalItem Coil : Target.Coils)
			{
				const FCalItemInfo& CoilMeta = Info(Coil);
				if (PlayerLevel < CoilMeta.Level)
				{
					Error = FString::Printf(TEXT("%s requires level %d."), CoilMeta.Name, CoilMeta.Level);
					return false;
				}
			}

			// Swapping with a currently worn item keeps net bag count unchanged (works even at full bag).
			for (int32 i = 0; i < Next.Items.Num(); ++i)
			{
				if (i != TargetIndex && Next.Items[i].Equipped == WearSlot)
				{
					Next.Items[i].Equipped = ECalSlot::None;
					break;
				}
			}
			Next.Items[TargetIndex].Equipped = WearSlot;
		}
		else
		{
			if (IsWeaponSlot(Target.Equipped))
			{
				Error = TEXT("Keep both weapons equipped. Press Q to switch between them.");
				return false;
			}
			if (Target.Equipped == ECalSlot::None)
			{
				Error = FString::Printf(TEXT("%s is not equipped."), Meta.Name);
				return false;
			}
			if (BagCount(Next) >= BagSize)
			{
				Error = TEXT("Inventory is full. Make space before unequipping.");
				return false;
			}
			Next.Items[TargetIndex].Equipped = ECalSlot::None;
		}

		if (!IsValid(Next))
		{
			Error = TEXT("Equipment change produced an invalid state.");
			return false;
		}

		State = MoveTemp(Next);
		return true;
	}

	bool SetWeapon(FCalProgress& State, ECalyxWeapon Weapon, bool bSecondary, FString& Error)
	{
		using namespace CalyxGearInternal;

		Error.Reset();
		if (!IsValid(State))
		{
			Error = TEXT("Character inventory state is invalid.");
			return false;
		}
		const ECalItem WantedKind = WeaponKind(Weapon);
		if (!CalyxRoster::Valid(Weapon) || WantedKind == ECalItem::None)
		{
			Error = TEXT("Unknown weapon choice.");
			return false;
		}

		const ECalSlot TargetSlot = bSecondary ? ECalSlot::Secondary : ECalSlot::Primary;
		const ECalSlot OtherSlot = bSecondary ? ECalSlot::Primary : ECalSlot::Secondary;

		FCalProgress Next = State;
		int32 TargetSlotIdx = INDEX_NONE;
		int32 OtherSlotIdx = INDEX_NONE;
		int32 OwnedBagIdx = INDEX_NONE;

		for (int32 i = 0; i < Next.Items.Num(); ++i)
		{
			const FCalItemRow& Row = Next.Items[i];
			if (Row.Equipped == TargetSlot)
			{
				TargetSlotIdx = i;
			}
			else if (Row.Equipped == OtherSlot)
			{
				OtherSlotIdx = i;
			}
			else if (Row.Equipped == ECalSlot::None && Row.Kind == WantedKind && RequiredLevel(Row) <= Level(Next.XP)
				&& (OwnedBagIdx == INDEX_NONE || WeaponPower(Row) > WeaponPower(Next.Items[OwnedBagIdx])
					|| (WeaponPower(Row) == WeaponPower(Next.Items[OwnedBagIdx]) && Row.Coils.Num() > Next.Items[OwnedBagIdx].Coils.Num())))
			{
				OwnedBagIdx = i; // The strongest one this Seeker can use, coils and bonuses included.
			}
		}

		if (TargetSlotIdx == INDEX_NONE || OtherSlotIdx == INDEX_NONE)
		{
			Error = TEXT("Character weapon slots are invalid.");
			return false;
		}

		const FCalItemInfo& WantedMeta = Info(WantedKind);
		if (Next.Items[TargetSlotIdx].Kind == WantedKind)
		{
			Error = FString::Printf(TEXT("%s is already in that weapon slot."), WantedMeta.Name);
			return false;
		}

		if (Next.Items[OtherSlotIdx].Kind == WantedKind)
		{
			// Swap primary and secondary slots in place; keeps both UUIDs, coils, and net bag count unchanged.
			Next.Items[TargetSlotIdx].Equipped = OtherSlot;
			Next.Items[OtherSlotIdx].Equipped = TargetSlot;
		}
		else
		{
			const int32 PlayerLevel = Level(Next.XP);
			if (PlayerLevel < WantedMeta.Level)
			{
				Error = FString::Printf(TEXT("%s requires level %d."), WantedMeta.Name, WantedMeta.Level);
				return false;
			}

			if (OwnedBagIdx != INDEX_NONE)
			{
				// Reuse the Seeker's own weapon from the bag; displaced weapon enters bag (net 0 bag change).
				for (const ECalItem Coil : Next.Items[OwnedBagIdx].Coils)
				{
					const FCalItemInfo& CoilMeta = Info(Coil);
					if (PlayerLevel < CoilMeta.Level)
					{
						Error = FString::Printf(TEXT("%s requires level %d."), CoilMeta.Name, CoilMeta.Level);
						return false;
					}
				}
				Next.Items[TargetSlotIdx].Equipped = ECalSlot::None;
				Next.Items[OwnedBagIdx].Equipped = TargetSlot;
			}
			else
			{
				// First selection of this weapon: displaced item moves to bag, so require one free bag space.
				if (BagCount(Next) >= BagSize)
				{
					Error = TEXT("Inventory is full. Make space before changing weapons.");
					return false;
				}
				Next.Items[TargetSlotIdx].Equipped = ECalSlot::None;

				FCalItemRow Issued;
				Issued.Id = MakeUniqueGuid(Next);
				Issued.Kind = WantedKind;
				Issued.Equipped = TargetSlot;
				Issued.Quantity = 1;
				Next.Items.Add(MoveTemp(Issued));
			}
		}

		if (!IsValid(Next))
		{
			Error = TEXT("Weapon change produced an invalid state.");
			return false;
		}

		State = MoveTemp(Next);
		return true;
	}

	bool Socket(FCalProgress& State, const FGuid& Host, const FGuid& Coil, FString& Error)
	{
		Error.Reset();
		if (!IsValid(State))
		{
			Error = TEXT("Character inventory state is invalid.");
			return false;
		}
		if (!Host.IsValid() || !Coil.IsValid())
		{
			Error = TEXT("Item or coil not found.");
			return false;
		}
		if (Host == Coil)
		{
			Error = TEXT("Cannot socket an item into itself.");
			return false;
		}

		FCalProgress Next = State;
		int32 HostIndex = INDEX_NONE;
		int32 CoilIndex = INDEX_NONE;
		for (int32 i = 0; i < Next.Items.Num(); ++i)
		{
			if (Next.Items[i].Id == Host)
			{
				HostIndex = i;
			}
			else if (Next.Items[i].Id == Coil)
			{
				CoilIndex = i;
			}
		}

		if (HostIndex == INDEX_NONE)
		{
			Error = TEXT("Target gear item not found.");
			return false;
		}
		if (CoilIndex == INDEX_NONE)
		{
			Error = TEXT("Coil not found in inventory.");
			return false;
		}

		const FCalItemRow& CoilRow = Next.Items[CoilIndex];
		if (!IsCoil(CoilRow.Kind))
		{
			Error = TEXT("Selected item is not a mod coil.");
			return false;
		}
		if (CoilRow.Equipped != ECalSlot::None)
		{
			Error = TEXT("Coil must be in your bag to socket.");
			return false;
		}

		const FCalItemRow& HostRow = Next.Items[HostIndex];
		const FCalItemInfo& HostMeta = Info(HostRow.Kind);
		const bool bAllowedHostSlot = IsWeapon(HostRow.Kind) || HostMeta.Slot == ECalSlot::Chest;
		if (!bAllowedHostSlot || HostMeta.Sockets <= 0)
		{
			Error = FString::Printf(TEXT("%s has no coil sockets."), HostMeta.Name);
			return false;
		}
		if (HostRow.Coils.Num() >= HostMeta.Sockets)
		{
			Error = FString::Printf(TEXT("%s has no empty coil sockets left."), HostMeta.Name);
			return false;
		}

		const FCalItemInfo& CoilMeta = Info(CoilRow.Kind);
		if (Level(Next.XP) < CoilMeta.Level)
		{
			Error = FString::Printf(TEXT("%s requires level %d."), CoilMeta.Name, CoilMeta.Level);
			return false;
		}

		const ECalItem CoilKind = CoilRow.Kind;
		Next.Items[HostIndex].Coils.Add(CoilKind);
		Next.Items.RemoveAt(CoilIndex);

		if (!IsValid(Next))
		{
			Error = TEXT("Socketing produced an invalid state.");
			return false;
		}

		State = MoveTemp(Next);
		return true;
	}

	bool Unsocket(FCalProgress& State, const FGuid& Host, int32 SocketIndex, FString& Error)
	{
		Error.Reset();
		if (!IsValid(State))
		{
			Error = TEXT("Character inventory state is invalid.");
			return false;
		}
		const int32 Index = State.Items.IndexOfByPredicate([&Host](const FCalItemRow& Row) { return Row.Id == Host; });
		if (Index == INDEX_NONE || !State.Items[Index].Coils.IsValidIndex(SocketIndex))
		{
			Error = TEXT("There is no coil in that socket.");
			return false;
		}
		if (BagCount(State) >= BagSize)
		{
			Error = TEXT("Make room in your bag before removing a coil.");
			return false;
		}
		FCalProgress Next = State;
		const ECalItem Kind = Next.Items[Index].Coils[SocketIndex];
		Next.Items[Index].Coils.RemoveAt(SocketIndex);
		if (!CalyxGearInternal::AddUniqueItem(Next, Kind, Error)) return false;
		if (!IsValid(Next))
		{
			Error = TEXT("Could not return the coil to your bag.");
			return false;
		}
		State = MoveTemp(Next);
		return true;
	}

	bool UseSalve(FCalProgress& State, FString& Error)
	{
		Error.Reset();
		if (!IsValid(State))
		{
			Error = TEXT("Character inventory state is invalid.");
			return false;
		}

		FCalProgress Next = State;
		int32 BestIndex = INDEX_NONE;
		for (int32 i = 0; i < Next.Items.Num(); ++i)
		{
			const FCalItemRow& Row = Next.Items[i];
			if (Row.Kind == ECalItem::HealingSalve && Row.Equipped == ECalSlot::None && Row.Quantity > 0)
			{
				if (BestIndex == INDEX_NONE || Row.Quantity < Next.Items[BestIndex].Quantity)
				{
					BestIndex = i;
				}
			}
		}

		if (BestIndex == INDEX_NONE)
		{
			Error = TEXT("No healing salves left.");
			return false;
		}

		if (Next.Items[BestIndex].Quantity > 1)
		{
			--Next.Items[BestIndex].Quantity;
		}
		else
		{
			Next.Items.RemoveAt(BestIndex);
		}

		if (!IsValid(Next))
		{
			Error = TEXT("Consumable update produced an invalid state.");
			return false;
		}

		State = MoveTemp(Next);
		return true;
	}

	bool AddItem(FCalProgress& State, ECalItem Kind, int32 Quantity, FString& Error)
	{
		using namespace CalyxGearInternal;

		Error.Reset();
		const int32 Limit = StackLimit(Kind);
		if (!IsValidItemKind(Kind) || Quantity < 1 || Quantity > Limit)
		{
			Error = TEXT("Unknown item.");
			return false;
		}
		if (Limit > 1 && ItemCount(State, Kind) > Limit - Quantity)
		{
			Error = FString::Printf(TEXT("You can only carry %d %s."), Limit, Info(Kind).Name);
			return false;
		}

		// Work out the whole placement first so that a refusal changes nothing.
		int32 Room = 0;
		if (Limit > 1)
		{
			for (const FCalItemRow& Row : State.Items)
			{
				if (Row.Kind == Kind && Row.Equipped == ECalSlot::None)
				{
					Room += FMath::Max(0, Limit - Row.Quantity);
				}
			}
		}
		if (Room < Quantity && BagCount(State) >= BagSize)
		{
			Error = TEXT("Your bag is full. Make space first.");
			return false;
		}

		int32 Left = Quantity;
		for (FCalItemRow& Row : State.Items)
		{
			if (Left <= 0 || Limit <= 1)
			{
				break;
			}
			if (Row.Kind == Kind && Row.Equipped == ECalSlot::None && Row.Quantity < Limit)
			{
				const int32 Added = FMath::Min(Left, Limit - Row.Quantity);
				Row.Quantity += Added;
				Left -= Added;
			}
		}
		if (Left > 0)
		{
			FCalItemRow Row;
			Row.Id = MakeUniqueGuid(State);
			Row.Kind = Kind;
			Row.Equipped = ECalSlot::None;
			Row.Quantity = Left;
			State.Items.Add(MoveTemp(Row));
		}
		return true;
	}

	bool Award(FCalProgress& State, const FString& Kind, uint8 Parts, ECalyxWeapon Weapon, FString& Error)
	{
		return Award(State, Kind, Parts, Weapon, 0, Error);
	}

	int32 LootSeed(const FString& WreckKey, const FString& Name)
	{
		return FMath::Max(1, static_cast<int32>(HashCombineFast(FCrc::StrCrc32(*WreckKey), FCrc::StrCrc32(*Name)) & static_cast<uint32>(MAX_int32)));
	}

	// Seed 0 rolls nothing: fixed amounts and plain signature pieces, for fixtures and arithmetic that must repeat exactly.
	bool Award(FCalProgress& State, const FString& Kind, uint8 Parts, ECalyxWeapon Weapon, int32 Seed, FString& Error, int32 MachineLevel)
	{
		using namespace CalyxGearInternal;

		Error.Reset();
		if (!IsValid(State))
		{
			Error = TEXT("Character profile state is invalid.");
			return false;
		}
		if (!CalyxRoster::Valid(Weapon))
		{
			Error = TEXT("Unknown weapon type.");
			return false;
		}

		enum class EHuntKind : uint8 { None, Hound, Sower, Fanear, BellowBull };
		EHuntKind Hunt = EHuntKind::None;
		if (Kind.Equals(TEXT("hound"), ESearchCase::CaseSensitive))
		{
			Hunt = EHuntKind::Hound;
		}
		else if (Kind.Equals(TEXT("sower"), ESearchCase::CaseSensitive))
		{
			Hunt = EHuntKind::Sower;
		}
		else if (Kind.Equals(TEXT("fanear"), ESearchCase::CaseSensitive))
		{
			Hunt = EHuntKind::Fanear;
		}
		else if (Kind.Equals(TEXT("bellow_bull"), ESearchCase::CaseSensitive))
		{
			Hunt = EHuntKind::BellowBull;
		}
		else
		{
			Error = TEXT("Unknown encounter reward kind.");
			return false;
		}

		const uint8 MaskedParts = static_cast<uint8>(Parts & EligiblePartMask);
		const int32 BrokenParts = static_cast<int32>((MaskedParts & 0x01u) ? 1 : 0)
			+ static_cast<int32>((MaskedParts & 0x02u) ? 1 : 0);
		const int32 SalvageGain = 1 + BrokenParts;

		int32 WeaponXpGain = 0;
		int32 ShardGain = 0;

		switch (Hunt)
		{
		case EHuntKind::Sower:
			WeaponXpGain = 50 + BrokenParts * 10;
			ShardGain = 15 + BrokenParts * 5;
			break;
		case EHuntKind::Fanear:
			WeaponXpGain = 65 + BrokenParts * 10;
			ShardGain = 20 + BrokenParts * 5;
			break;
		case EHuntKind::Hound:
			WeaponXpGain = 85 + BrokenParts * 15;
			ShardGain = 28 + BrokenParts * 6;
			break;
		case EHuntKind::BellowBull:
			WeaponXpGain = 180 + BrokenParts * 20;
			ShardGain = 65 + BrokenParts * 10;
			break;
		default:
			return false;
		}

		FRandomStream Dice(Seed);
		const bool bDice = Seed != 0;
		if (bDice)
		{
			ShardGain += Dice.RandRange(0, FMath::Max(1, ShardGain / 3));
		}
		FCalProgress Next = State;
		const int32 RowsBefore = Next.Items.Num();
		int32* XpField = WeaponXPPtr(Next, Weapon);
		if (!XpField)
		{
			Error = TEXT("Unknown weapon type.");
			return false;
		}
		*XpField = AddClamped(*XpField, WeaponXpGain, MasteryXP(MaxLevel));
		Next.Salvage = AddClamped(Next.Salvage, SalvageGain, MAX_int32);
		Next.Shards = AddClamped(Next.Shards, ShardGain, MAX_int32);
		CalyxCommission::AddParts(Next, Kind, MaskedParts);
		if (Hunt != EHuntKind::BellowBull)
		{
			Next.SalvagingXP = AddSkillXP(Next.SalvagingXP, WreckSkillXP);
		}

		const int32 NewLevel = Level(Next.XP);

		switch (Hunt)
		{
		case EHuntKind::Hound:
			if (NeedsSignature(Next, ECalItem::HoundMantle))
			{
				if (!AddSignature(Next, ECalItem::HoundMantle, Error))
				{
					return false;
				}
			}
			else
			{
				Next.Shards = AddClamped(Next.Shards, 15, MAX_int32);
				if (!ReplenishSalveOrShards(Next, 10, Error))
				{
					return false;
				}
			}
			break;

		case EHuntKind::Fanear:
			if (NeedsSignature(Next, ECalItem::ForgeVisor))
			{
				if (!AddSignature(Next, ECalItem::ForgeVisor, Error))
				{
					return false;
				}
			}
			else if (!HasCoilAnywhere(Next, ECalItem::TearCoil))
			{
				if (!AddUniqueItem(Next, ECalItem::TearCoil, Error))
				{
					return false;
				}
			}
			else
			{
				Next.Shards = AddClamped(Next.Shards, 15, MAX_int32);
				if (!ReplenishSalveOrShards(Next, 10, Error))
				{
					return false;
				}
			}
			break;

		case EHuntKind::Sower:
			if (NeedsSignature(Next, ECalItem::FurnaceGreaves))
			{
				if (!AddSignature(Next, ECalItem::FurnaceGreaves, Error))
				{
					return false;
				}
			}
			else if (NeedsSignature(Next, ECalItem::FoundryCuirass))
			{
				if (!AddSignature(Next, ECalItem::FoundryCuirass, Error))
				{
					return false;
				}
			}
			else if (NewLevel >= Info(ECalItem::FrostCoil).Level && !HasCoilAnywhere(Next, ECalItem::FrostCoil))
			{
				if (!AddUniqueItem(Next, ECalItem::FrostCoil, Error))
				{
					return false;
				}
			}
			else
			{
				Next.Shards = AddClamped(Next.Shards, 12, MAX_int32);
				if (!ReplenishSalveOrShards(Next, 10, Error))
				{
					return false;
				}
			}
			break;

		case EHuntKind::BellowBull:
			// Armor reward: Bull Gauntlets on first kill (Lv 1, wearable immediately), then Foundry Cuirass.
			if (NeedsSignature(Next, ECalItem::BullGauntlets))
			{
				if (!AddSignature(Next, ECalItem::BullGauntlets, Error))
				{
					return false;
				}
			}
			else if (NeedsSignature(Next, ECalItem::FoundryCuirass))
			{
				if (!AddSignature(Next, ECalItem::FoundryCuirass, Error))
				{
					return false;
				}
			}
			else
			{
				Next.Shards = AddClamped(Next.Shards, 35, MAX_int32);
			}

			// Usable coil reward: Focus Coil (Lv 1) guaranteed on first kill; no duplicate coil junk.
			if (!HasCoilAnywhere(Next, ECalItem::FocusCoil))
			{
				if (!AddUniqueItem(Next, ECalItem::FocusCoil, Error))
				{
					return false;
				}
			}
			else if (!HasCoilAnywhere(Next, ECalItem::TearCoil))
			{
				if (!AddUniqueItem(Next, ECalItem::TearCoil, Error))
				{
					return false;
				}
			}
			else if (NewLevel >= Info(ECalItem::FrostCoil).Level && !HasCoilAnywhere(Next, ECalItem::FrostCoil))
			{
				if (!AddUniqueItem(Next, ECalItem::FrostCoil, Error))
				{
					return false;
				}
			}
			else if (NewLevel >= Info(ECalItem::MendingCoil).Level && !HasCoilAnywhere(Next, ECalItem::MendingCoil))
			{
				if (!AddUniqueItem(Next, ECalItem::MendingCoil, Error))
				{
					return false;
				}
			}
			else
			{
				Next.Shards = AddClamped(Next.Shards, 25, MAX_int32);
				if (!ReplenishSalveOrShards(Next, 10, Error))
				{
					return false;
				}
			}
			break;

		default:
			return false;
		}

		if (bDice)
		{
			const bool bBoss = Hunt == EHuntKind::BellowBull;
			if (MachineLevel <= 0)
			{
				MachineLevel = bBoss ? BellowBullRules::BossLevel
					: CalyxMachines::Get(Hunt == EHuntKind::Hound ? ECalMachine::Hound : Hunt == EHuntKind::Sower ? ECalMachine::Sower : ECalMachine::Fanear).Level;
			}
			// An item level asks for a character two levels lower, so a piece from far above its owner waits in the bag.
			const int32 DropLevel = FMath::Min(MachineLevel, MaxItemLevel);

			// A signature piece keeps its catalogue quality and gets a real roll.
			bool bFoundRare = false;
			for (int32 i = RowsBefore; i < Next.Items.Num(); ++i)
			{
				FCalItemRow& Row = Next.Items[i];
				if (IsGear(Row.Kind))
				{
					const FGuid Id = Row.Id;
					Row = Roll(Row.Kind, DropLevel, Info(Row.Kind).Rarity, Dice);
					Row.Id = Id;
					bFoundRare |= Row.Quality >= ECalRarity::Rare;
				}
			}

			// Random gear comes on top. Broken parts raise both the chance and the quality.
			const float Chance = (Hunt == EHuntKind::Sower ? 0.45f : Hunt == EHuntKind::Fanear ? 0.50f : 0.55f) + 0.15f * BrokenParts;
			const int32 Drops = bBoss ? 2 : (Dice.FRand() < Chance ? 1 : 0);
			for (int32 i = 0; i < Drops; ++i)
			{
				if (BagCount(Next) >= BagSize)
				{
					Error = LootNeedsSpace;
					return false;
				}
				// One throw per statement: the order of function arguments is up to the compiler.
				ECalItem Found = ECalItem::None;
				do
				{
					Found = RollDropKind(static_cast<int32>(Hunt) - 1, Weapon, Dice);
				} while (Info(Found).Level > FMath::Min(NewLevel, DropLevel));
				ECalRarity FoundQuality = RollDropQuality(bBoss, BrokenParts, Dice);
				if (bBoss && i == Drops - 1 && !bFoundRare && FoundQuality < ECalRarity::Rare)
				{
					FoundQuality = ECalRarity::Rare; // The Bull always leaves something rare.
				}
				bFoundRare |= FoundQuality >= ECalRarity::Rare;
				FCalItemRow Row = Roll(Found, DropLevel, FoundQuality, Dice);
				Row.Id = MakeUniqueGuid(Next);
				Next.Items.Add(MoveTemp(Row));
			}
		}

		if (!IsValid(Next))
		{
			Error = TEXT("Reward update produced an invalid state.");
			return false;
		}

		State = MoveTemp(Next);
		return true;
	}

	bool Award(FCalProgress& State, const FString& Kind, uint8 Parts, bool bBow, FString& Error)
	{
		return Award(State, Kind, Parts, bBow ? ECalyxWeapon::Bow : ECalyxWeapon::Spear, Error);
	}
}
