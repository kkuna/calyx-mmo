#include "CalyxGear.h"

#include "Math/NumericLimits.h"
#include "Misc/Guid.h"

namespace CalyxGearInternal
{
	constexpr int32 MaxSalveStack = 10;
	constexpr int32 StarterSalves = 3;
	constexpr int32 MinNameLen = 3;
	constexpr int32 MaxNameLen = 20;
	constexpr int32 SkillSlotCount = 4;
	constexpr uint8 EligiblePartMask = 0x03u;

	constexpr FCalItemInfo ItemTable[] =
	{
		// None
		{ TEXT("None"),               ECalSlot::None,   ECalWeight::None,   ECalRarity::Common, 1, 0,  0,  0, 0 },
		// Weapons (starter weapons each have 1 coil socket)
		{ TEXT("Arc-Spear"),          ECalSlot::Spear,  ECalWeight::None,   ECalRarity::Common, 1, 1,  4, 18, 0 },
		{ TEXT("Hunter Bow"),         ECalSlot::Bow,    ECalWeight::None,   ECalRarity::Common, 1, 1,  0, 20, 0 },
		// Head: Design 1 = Reed Crown, Design 2 = Forge Visor
		{ TEXT("Reed Crown"),         ECalSlot::Head,   ECalWeight::Light,  ECalRarity::Common, 1, 0,  6,  3, 1 },
		{ TEXT("Forge Visor"),        ECalSlot::Head,   ECalWeight::Heavy,  ECalRarity::Rare,   1, 0, 14,  4, 2 },
		// Chest: Design 1 = Weaver Coat (1 socket), Design 2 = Foundry Cuirass (2 sockets, Lv 2)
		{ TEXT("Weaver Coat"),        ECalSlot::Chest,  ECalWeight::Light,  ECalRarity::Common, 1, 1, 12,  4, 1 },
		{ TEXT("Foundry Cuirass"),    ECalSlot::Chest,  ECalWeight::Heavy,  ECalRarity::Rare,   2, 2, 26,  6, 2 },
		// Gloves: Design 1 = Copper Guards, Design 2 = Bull Gauntlets (wearable on first boss kill)
		{ TEXT("Copper Guards"),      ECalSlot::Gloves, ECalWeight::Medium, ECalRarity::Common, 1, 0,  7,  3, 1 },
		{ TEXT("Bull Gauntlets"),     ECalSlot::Gloves, ECalWeight::Heavy,  ECalRarity::Rare,   1, 0, 15,  6, 2 },
		// Legs: Design 1 = Reed Gaiters, Design 2 = Furnace Greaves
		{ TEXT("Reed Gaiters"),       ECalSlot::Legs,   ECalWeight::Light,  ECalRarity::Common, 1, 0,  9,  2, 1 },
		{ TEXT("Furnace Greaves"),    ECalSlot::Legs,   ECalWeight::Heavy,  ECalRarity::Rare,   1, 0, 18,  4, 2 },
		// Back: Design 1 = Reed Charm, Design 2 = Scrap-Hound Mantle
		{ TEXT("Reed Charm"),         ECalSlot::Back,   ECalWeight::Light,  ECalRarity::Common, 1, 0,  4,  4, 1 },
		{ TEXT("Scrap-Hound Mantle"), ECalSlot::Back,   ECalWeight::Medium, ECalRarity::Rare,   1, 0, 10,  5, 2 },
		// Mod Coils (Focus & Tear Lv 1 for immediate first-boss socketing; Frost Lv 2; Mending Lv 3 Epic)
		{ TEXT("Focus Coil"),         ECalSlot::None,   ECalWeight::None,   ECalRarity::Rare,   1, 0,  0,  3, 0 },
		{ TEXT("Frost Coil"),         ECalSlot::None,   ECalWeight::None,   ECalRarity::Rare,   2, 0,  0,  2, 0 },
		{ TEXT("Tear Coil"),          ECalSlot::None,   ECalWeight::None,   ECalRarity::Rare,   1, 0,  0,  2, 0 },
		{ TEXT("Mending Coil"),       ECalSlot::None,   ECalWeight::None,   ECalRarity::Epic,   3, 0,  0,  2, 0 },
		// Consumable
		{ TEXT("Healing Salve"),      ECalSlot::None,   ECalWeight::None,   ECalRarity::Common, 1, 0,  0,  0, 0 },
	};

	static_assert(UE_ARRAY_COUNT(ItemTable) == static_cast<int32>(ECalItem::Count), "ItemTable must match ECalItem::Count");
	static_assert(static_cast<int32>(ECalItem::ArcSpear) == 1, "ECalItem order changed");
	static_assert(static_cast<int32>(ECalItem::BullGauntlets) == 8, "ECalItem order changed");
	static_assert(static_cast<int32>(ECalItem::HoundMantle) == 12, "ECalItem order changed");
	static_assert(static_cast<int32>(ECalItem::FocusCoil) == 13, "ECalItem order changed");
	static_assert(static_cast<int32>(ECalItem::HealingSalve) == 17, "ECalItem order changed");

	// Compact Lv 1..20 progression (~20 min early levels up to ~90 min late levels, ~15-25h total).
	constexpr int32 LevelXpTable[CalyxGear::MaxLevel] =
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

	// Zero-based skill slots: 0=Lunge/Fire, 1=Taunt/Frost, 2=Slam/Tear, 3=Dome/Volley.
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

	bool HasItem(const FCalProgress& State, ECalItem Kind)
	{
		for (const FCalItemRow& Row : State.Items)
		{
			if (Row.Kind == Kind)
			{
				return true;
			}
		}
		return false;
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
			Error = TEXT("Inventory is full. Make space before claiming loot.");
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
			Error = TEXT("Inventory is full. Make space before claiming loot.");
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

	int32 Mastery(int32 WeaponXP)
	{
		if (WeaponXP <= 0)
		{
			return 1;
		}
		for (int32 M = MaxLevel; M >= 1; --M)
		{
			if (WeaponXP >= CalyxGearInternal::MasteryXpTable[M - 1])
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

	bool SkillUnlocked(int32 WeaponXP, int32 Slot)
	{
		if (Slot < 0 || Slot >= CalyxGearInternal::SkillSlotCount)
		{
			return false;
		}
		return Mastery(WeaponXP) >= CalyxGearInternal::SkillRequiredMastery[Slot];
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

	bool IsValid(const FCalProgress& State)
	{
		using namespace CalyxGearInternal;

		if (State.Revision < 1
			|| State.XP < 0
			|| State.SpearXP < 0
			|| State.BowXP < 0
			|| State.Shards < 0
			|| State.Salvage < 0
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
			if (Row.Kind == ECalItem::HealingSalve)
			{
				if (Row.Quantity < 1 || Row.Quantity > MaxSalveStack)
				{
					return false;
				}
			}
			else if (Row.Quantity != 1)
			{
				return false;
			}

			if (Row.Equipped == ECalSlot::None)
			{
				++BagUsed;
			}
			else
			{
				if (Meta.Slot == ECalSlot::None || Row.Equipped != Meta.Slot || PlayerLevel < Meta.Level)
				{
					return false;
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

		// Both entries in the equipped weapon pair must resolve to real inventory items.
		constexpr uint32 Pair = (1u << static_cast<uint32>(ECalSlot::Spear))
			| (1u << static_cast<uint32>(ECalSlot::Bow));
		return BagUsed <= BagSize && (EquippedMask & Pair) == Pair;
	}

	FCalGearStats Stats(const FCalProgress& State, bool bBow)
	{
		using namespace CalyxGearInternal;

		FCalGearStats Out;
		const int32 PlayerLevel = Level(State.XP);
		const int32 ActiveMastery = Mastery(bBow ? State.BowXP : State.SpearXP);

		// Baseline character level and active weapon mastery progression.
		Out.Armor += (PlayerLevel - 1) * 2;
		Out.Power += (PlayerLevel - 1) * 3 + (ActiveMastery - 1) * 2;
		Out.CooldownScale -= static_cast<float>(ActiveMastery - 1) * 0.005f;

		// Active weapon (stowed weapon does not add stats or coils).
		if (const FCalItemRow* Weapon = Worn(State, bBow ? ECalSlot::Bow : ECalSlot::Spear))
		{
			const FCalItemInfo& Meta = Info(Weapon->Kind);
			Out.Armor += Meta.Armor;
			Out.Power += Meta.Power;
			for (const ECalItem Coil : Weapon->Coils)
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
				const FCalItemInfo& Meta = Info(Piece->Kind);
				Out.Armor += Meta.Armor;
				Out.Power += Meta.Power;
				ApplyWeightStats(Meta.Weight, Out);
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
		Push(ECalItem::ArcSpear, ECalSlot::Spear, 1);
		Push(ECalItem::HunterBow, ECalSlot::Bow, 1);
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
			if (Target.Equipped == Meta.Slot)
			{
				Error = FString::Printf(TEXT("%s is already equipped."), Meta.Name);
				return false;
			}

			const int32 PlayerLevel = Level(Next.XP);
			if (PlayerLevel < Meta.Level)
			{
				Error = FString::Printf(TEXT("%s requires level %d."), Meta.Name, Meta.Level);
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
				if (i != TargetIndex && Next.Items[i].Equipped == Meta.Slot)
				{
					Next.Items[i].Equipped = ECalSlot::None;
					break;
				}
			}
			Next.Items[TargetIndex].Equipped = Meta.Slot;
		}
		else
		{
			if (Target.Equipped == ECalSlot::Spear || Target.Equipped == ECalSlot::Bow)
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
		const bool bAllowedHostSlot = HostMeta.Slot == ECalSlot::Spear
			|| HostMeta.Slot == ECalSlot::Bow
			|| HostMeta.Slot == ECalSlot::Chest;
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

	bool Award(FCalProgress& State, const FString& Kind, uint8 Parts, bool bBow, FString& Error)
	{
		using namespace CalyxGearInternal;

		Error.Reset();
		if (!IsValid(State))
		{
			Error = TEXT("Character profile state is invalid.");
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

		int32 XpGain = 0;
		int32 WeaponXpGain = 0;
		int32 ShardGain = 0;

		switch (Hunt)
		{
		case EHuntKind::Sower:
			XpGain = 60 + BrokenParts * 15;
			WeaponXpGain = 50 + BrokenParts * 10;
			ShardGain = 15 + BrokenParts * 5;
			break;
		case EHuntKind::Fanear:
			XpGain = 80 + BrokenParts * 15;
			WeaponXpGain = 65 + BrokenParts * 10;
			ShardGain = 20 + BrokenParts * 5;
			break;
		case EHuntKind::Hound:
			XpGain = 110 + BrokenParts * 20;
			WeaponXpGain = 85 + BrokenParts * 15;
			ShardGain = 28 + BrokenParts * 6;
			break;
		case EHuntKind::BellowBull:
			XpGain = 260 + BrokenParts * 30;
			WeaponXpGain = 180 + BrokenParts * 20;
			ShardGain = 65 + BrokenParts * 10;
			break;
		default:
			return false;
		}

		FCalProgress Next = State;
		Next.XP = AddClamped(Next.XP, XpGain, LevelXP(MaxLevel));
		if (bBow)
		{
			Next.BowXP = AddClamped(Next.BowXP, WeaponXpGain, MasteryXP(MaxLevel));
		}
		else
		{
			Next.SpearXP = AddClamped(Next.SpearXP, WeaponXpGain, MasteryXP(MaxLevel));
		}
		Next.Salvage = AddClamped(Next.Salvage, SalvageGain, MAX_int32);
		Next.Shards = AddClamped(Next.Shards, ShardGain, MAX_int32);

		const int32 NewLevel = Level(Next.XP);

		switch (Hunt)
		{
		case EHuntKind::Hound:
			if (!HasItem(Next, ECalItem::HoundMantle))
			{
				if (!AddUniqueItem(Next, ECalItem::HoundMantle, Error))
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
			if (!HasItem(Next, ECalItem::ForgeVisor))
			{
				if (!AddUniqueItem(Next, ECalItem::ForgeVisor, Error))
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
			if (!HasItem(Next, ECalItem::FurnaceGreaves))
			{
				if (!AddUniqueItem(Next, ECalItem::FurnaceGreaves, Error))
				{
					return false;
				}
			}
			else if (!HasItem(Next, ECalItem::FoundryCuirass))
			{
				if (!AddUniqueItem(Next, ECalItem::FoundryCuirass, Error))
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
			if (!HasItem(Next, ECalItem::BullGauntlets))
			{
				if (!AddUniqueItem(Next, ECalItem::BullGauntlets, Error))
				{
					return false;
				}
			}
			else if (!HasItem(Next, ECalItem::FoundryCuirass))
			{
				if (!AddUniqueItem(Next, ECalItem::FoundryCuirass, Error))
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

		if (!IsValid(Next))
		{
			Error = TEXT("Reward update produced an invalid state.");
			return false;
		}

		State = MoveTemp(Next);
		return true;
	}
}
