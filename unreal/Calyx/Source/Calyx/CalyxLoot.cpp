// Rolled gear: quality, item level and bonus stats, plus everything shards buy. No world, actors or I/O.
#include "CalyxGear.h"

#include "Hash/Blake3.h"

namespace CalyxLootInternal
{
	constexpr int32 QualityCount = static_cast<int32>(ECalRarity::Count);
	constexpr float QualityScale[QualityCount] = { 1.f, 1.12f, 1.26f, 1.45f };
	constexpr float LevelGain = 0.07f;
	constexpr int32 TemperSkillXP = 40;
	constexpr int32 RetuneSkillXP = 25;

	// Typical value at item level L is Base + PerLevel * L, give or take a fifth. Units are those of FCalAffix.
	struct FAffixInfo { const TCHAR* Prefix; float Base; float PerLevel; };
	constexpr FAffixInfo AffixTable[] =
	{
		{ TEXT(""),          0.f,  0.f },
		{ TEXT("Fierce"),    1.f,  0.35f }, // Might
		{ TEXT("Stalwart"),  2.f,  0.6f },  // Guard
		{ TEXT("Keen"),      20.f, 4.f },   // Focus
		{ TEXT("Rending"),   20.f, 4.f },   // Tearing
		{ TEXT("Rimed"),     30.f, 5.f },   // Frost
		{ TEXT("Kindly"),    30.f, 5.f },   // Mending
		{ TEXT("Tireless"),  20.f, 3.f },   // Vigor
		{ TEXT("Quickened"), 10.f, 1.5f },  // Haste
	};
	static_assert(UE_ARRAY_COUNT(AffixTable) == static_cast<int32>(ECalAffix::Count), "AffixTable must match ECalAffix");

	int32 QualityIndex(ECalRarity Quality)
	{
		return FMath::Clamp(static_cast<int32>(Quality), 0, QualityCount - 1);
	}

	// Catalogue numbers already include the piece's own quality, so a rolled piece is scaled relative to that.
	int32 Scaled(const FCalItemRow& Row, int32 Base)
	{
		if (Row.ItemLevel == 0 || Base <= 0)
		{
			return Base;
		}
		const float Quality = QualityScale[QualityIndex(Row.Quality)]
			/ QualityScale[QualityIndex(CalyxGear::Info(Row.Kind).Rarity)];
		return FMath::Max(1, FMath::RoundToInt(float(Base) * Quality * (1.f + LevelGain * float(Row.ItemLevel - 1))));
	}

	// Keep is an index into the bonus stats the piece has now. That one stays as it is, in its place.
	void RollAffixes(FCalItemRow& Row, FRandomStream& Dice, int32 Keep = INDEX_NONE)
	{
		const TArray<FCalAffix> Old = MoveTemp(Row.Affixes);
		Row.Affixes.Reset();
		const int32 Wanted = QualityIndex(Row.Quality); // Common 0, Uncommon 1, Rare 2, Epic 3
		TArray<ECalAffix, TInlineAllocator<8>> Pool;
		for (int32 i = 1; i < static_cast<int32>(ECalAffix::Count); ++i)
		{
			if (Keep == INDEX_NONE || Old[Keep].Stat != static_cast<ECalAffix>(i)) Pool.Add(static_cast<ECalAffix>(i));
		}
		for (int32 i = 0; i < Wanted; ++i)
		{
			if (i == Keep)
			{
				Row.Affixes.Add(Old[Keep]);
				continue;
			}
			const int32 Pick = Dice.RandRange(0, Pool.Num() - 1);
			const FAffixInfo& Info = AffixTable[static_cast<int32>(Pool[Pick])];
			FCalAffix Affix;
			Affix.Stat = Pool[Pick];
			Affix.Value = FMath::Max(1, FMath::RoundToInt((Info.Base + Info.PerLevel * float(Row.ItemLevel)) * Dice.FRandRange(0.8f, 1.2f)));
			Row.Affixes.Add(Affix);
			Pool.RemoveAt(Pick);
		}
	}

	int32 FindOwned(const FCalProgress& State, const FGuid& Id, FString& Error)
	{
		Error.Reset();
		if (!CalyxGear::IsValid(State))
		{
			Error = TEXT("Character inventory state is invalid.");
			return INDEX_NONE;
		}
		const int32 Index = Id.IsValid()
			? State.Items.IndexOfByPredicate([&Id](const FCalItemRow& Row) { return Row.Id == Id; }) : INDEX_NONE;
		if (Index == INDEX_NONE)
		{
			Error = TEXT("You do not own that item.");
		}
		else if (!CalyxGear::IsGear(State.Items[Index].Kind))
		{
			Error = FString::Printf(TEXT("%s isn't a piece of gear."), CalyxGear::Info(State.Items[Index].Kind).Name);
			return INDEX_NONE;
		}
		return Index;
	}

	// A retune that is paid for comes first. Otherwise its choice could be lost, sold or rolled over.
	bool Waits(const FCalItemRow& Row, FString& Error)
	{
		if (Row.Pending.Num() == 0) return false;
		Error = TEXT("Keep the old or the new bonus stats first.");
		return true;
	}

	// From item level L to L + 1.
	CalyxGear::FPrice TemperLevelPrice(int32 L, ECalRarity Quality)
	{
		static constexpr float Scale[QualityCount] = { 1.f, 1.5f, 2.2f, 3.5f };
		return { FMath::RoundToInt(float(6 + 4 * L) * Scale[QualityIndex(Quality)]), 1 + L / 5 };
	}

	bool Pay(FCalProgress& State, const CalyxGear::FPrice& Price, FString& Error)
	{
		if (State.Shards < Price.Shards)
		{
			Error = FString::Printf(TEXT("Needs %d shards. You have %d."), Price.Shards, State.Shards);
			return false;
		}
		if (State.Salvage < Price.Salvage)
		{
			Error = FString::Printf(TEXT("Needs %d salvage. You have %d."), Price.Salvage, State.Salvage);
			return false;
		}
		State.Shards -= Price.Shards;
		State.Salvage -= Price.Salvage;
		return true;
	}

	uint64 StrongHash(const FString& Text)
	{
		const FTCHARToUTF8 Utf8(*Text);
		const FBlake3Hash Hash = FBlake3::HashBuffer(Utf8.Get(), static_cast<uint64>(Utf8.Length()));
		uint64 Out = 0;
		FMemory::Memcpy(&Out, Hash.GetBytes(), sizeof(Out));
		return Out;
	}

	bool Commit(FCalProgress& State, FCalProgress&& Next, FString& Error)
	{
		if (!CalyxGear::IsValid(Next))
		{
			Error = TEXT("That change produced an invalid state.");
			return false;
		}
		State = MoveTemp(Next);
		return true;
	}
}

namespace CalyxGear
{
	using namespace CalyxLootInternal;

	bool IsGear(ECalItem Kind)
	{
		return Info(Kind).Slot != ECalSlot::None;
	}

	ECalRarity Quality(const FCalItemRow& Row)
	{
		return Row.ItemLevel > 0 ? Row.Quality : Info(Row.Kind).Rarity;
	}

	int32 ItemLevel(const FCalItemRow& Row)
	{
		return FMath::Max<int32>(1, Row.ItemLevel);
	}

	int32 Armor(const FCalItemRow& Row) { return Scaled(Row, Info(Row.Kind).Armor); }
	int32 Power(const FCalItemRow& Row) { return Scaled(Row, Info(Row.Kind).Power); }

	int32 WeaponPower(const FCalItemRow& Row)
	{
		int32 Total = Power(Row);
		for (const FCalAffix& Affix : Row.Affixes)
		{
			Total += Affix.Stat == ECalAffix::Might ? Affix.Value : 0;
		}
		for (const ECalItem Coil : Row.Coils)
		{
			Total += Info(Coil).Power;
		}
		return Total;
	}

	int32 RequiredLevel(const FCalItemRow& Row)
	{
		const int32 Base = Info(Row.Kind).Level;
		return Row.ItemLevel == 0 ? Base : FMath::Max(Base, FMath::Clamp<int32>(Row.ItemLevel - 2, 1, MaxLevel));
	}

	FString Title(const FCalItemRow& Row)
	{
		const TCHAR* Name = Info(Row.Kind).Name;
		return Row.Affixes.Num() > 0
			? FString::Printf(TEXT("%s %s"), AffixTable[FMath::Clamp(static_cast<int32>(Row.Affixes[0].Stat), 0, static_cast<int32>(ECalAffix::Count) - 1)].Prefix, Name)
			: FString(Name);
	}

	const TCHAR* QualityName(ECalRarity Quality)
	{
		static const TCHAR* Names[QualityCount] = { TEXT("Common"), TEXT("Uncommon"), TEXT("Rare"), TEXT("Epic") };
		return Names[QualityIndex(Quality)];
	}

	FLinearColor QualityColor(ECalRarity Quality)
	{
		static const FLinearColor Colors[QualityCount] =
		{
			FLinearColor::FromSRGBColor(FColor(226, 220, 208)),
			FLinearColor::FromSRGBColor(FColor(98, 204, 84)),
			FLinearColor::FromSRGBColor(FColor(74, 152, 240)),
			FLinearColor::FromSRGBColor(FColor(184, 104, 240)),
		};
		return Colors[QualityIndex(Quality)];
	}

	FString AffixText(const FCalAffix& Affix)
	{
		const float Percent = float(Affix.Value) * 0.1f;
		switch (Affix.Stat)
		{
		case ECalAffix::Might:   return FString::Printf(TEXT("+%d power"), Affix.Value);
		case ECalAffix::Guard:   return FString::Printf(TEXT("+%d armor"), Affix.Value);
		case ECalAffix::Focus:   return FString::Printf(TEXT("+%.1f%% weakpoint damage"), Percent);
		case ECalAffix::Tearing: return FString::Printf(TEXT("+%.1f%% part damage"), Percent);
		case ECalAffix::Frost:   return FString::Printf(TEXT("+%.1f%% frost buildup"), Percent);
		case ECalAffix::Mending: return FString::Printf(TEXT("+%.1f%% healing"), Percent);
		case ECalAffix::Vigor:   return FString::Printf(TEXT("+%.1f%% stamina recovery"), Percent);
		case ECalAffix::Haste:   return FString::Printf(TEXT("-%.1f%% cooldowns"), Percent);
		default:                 return FString();
		}
	}

	FCalItemRow Roll(ECalItem Kind, int32 InItemLevel, ECalRarity InQuality, FRandomStream& Dice)
	{
		FCalItemRow Row;
		Row.Kind = Kind;
		if (IsGear(Kind))
		{
			Row.ItemLevel = static_cast<uint8>(FMath::Clamp(InItemLevel, 1, MaxItemLevel));
			Row.Quality = static_cast<ECalRarity>(QualityIndex(InQuality));
			RollAffixes(Row, Dice);
		}
		return Row;
	}

	FCalItemRow RollReward(const FCalProgress& State, ECalRarity InQuality, FRandomStream& Dice)
	{
		static constexpr ECalItem Choices[5][2] =
		{
			{ ECalItem::ReedCrown, ECalItem::ForgeVisor }, { ECalItem::WeaverCoat, ECalItem::FoundryCuirass },
			{ ECalItem::CopperGuards, ECalItem::BullGauntlets }, { ECalItem::ReedGaiters, ECalItem::FurnaceGreaves },
			{ ECalItem::ReedCharm, ECalItem::HoundMantle },
		};
		// The best piece owned for each place counts, worn or not. Undressing before the hand-in must change nothing.
		int32 Best[5] = {};
		for (const FCalItemRow& Row : State.Items)
		{
			const int32 At = static_cast<int32>(Info(Row.Kind).Slot) - static_cast<int32>(ECalSlot::Head);
			if (At >= 0 && At < 5) Best[At] = FMath::Max(Best[At], ItemLevel(Row) * 4 + QualityIndex(Quality(Row)));
		}
		const int32 First = Dice.RandRange(0, 4);
		int32 Weakest = First;
		for (int32 i = 1; i < 5; ++i)
		{
			const int32 At = (First + i) % 5;
			if (Best[At] < Best[Weakest]) Weakest = At;
		}
		ECalItem Kind = Choices[Weakest][Dice.RandRange(0, 1)];
		if (Info(Kind).Level > Level(State.XP))
		{
			Kind = Choices[Weakest][0]; // The light piece of each pair can be worn from the start.
		}
		return Roll(Kind, Level(State.XP) + 1, InQuality, Dice);
	}

	int32 AverageItemLevel(const FCalProgress& State)
	{
		int32 Total = 0;
		for (const FCalItemRow& Row : State.Items)
		{
			Total += Row.Equipped != ECalSlot::None ? ItemLevel(Row) : 0;
		}
		return FMath::RoundToInt(float(Total) / 7.f);
	}

	FPrice ScrapValue(const FCalItemRow& Row)
	{
		// The armory hands out plain weapons for free, so plain common pieces must be worth nothing.
		if (!IsGear(Row.Kind) || (Row.ItemLevel == 0 && Quality(Row) == ECalRarity::Common))
		{
			return {};
		}
		static constexpr int32 Shards[QualityCount] = { 1, 2, 4, 9 };
		static constexpr int32 Salvage[QualityCount] = { 0, 1, 1, 2 };
		const int32 Q = QualityIndex(Quality(Row));
		return { (2 + ItemLevel(Row)) * Shards[Q], Salvage[Q] };
	}

	FPrice TemperPrice(const FCalItemRow& Row)
	{
		return TemperStep(Row).Price;
	}

	FTemperStep TemperStep(const FCalItemRow& Row)
	{
		FTemperStep Out;
		Out.Armor = Out.ArmorThen = Armor(Row);
		Out.Power = Out.PowerThen = Power(Row);
		if (!IsGear(Row.Kind))
		{
			return Out;
		}
		FCalItemRow Next = Row;
		Next.Quality = Quality(Row);
		FPrice Sum;
		for (int32 At = ItemLevel(Row) + 1; At <= MaxItemLevel; ++At)
		{
			const FPrice One = TemperLevelPrice(At - 1, Next.Quality);
			Sum.Shards += One.Shards;
			Sum.Salvage += One.Salvage;
			Next.ItemLevel = static_cast<uint8>(At);
			if (Armor(Next) > Out.Armor || Power(Next) > Out.Power)
			{
				Out.Level = At;
				Out.ArmorThen = Armor(Next);
				Out.PowerThen = Power(Next);
				Out.Price = Sum;
				break;
			}
		}
		return Out;
	}

	FString TemperText(const FTemperStep& Step)
	{
		if (!Step.Grows()) return TEXT("Tempering can't improve it any further");
		FString Out;
		if (Step.ArmorThen > Step.Armor) Out = FString::Printf(TEXT("Armor %d to %d"), Step.Armor, Step.ArmorThen);
		if (Step.PowerThen > Step.Power) Out += FString::Printf(TEXT("%s %d to %d"), Out.IsEmpty() ? TEXT("Power") : TEXT(", power"), Step.Power, Step.PowerThen);
		return Out;
	}

	FPrice RetunePrice(const FCalItemRow& Row, bool bHold)
	{
		const int32 Q = QualityIndex(Quality(Row));
		static constexpr int32 Scale[QualityCount] = { 0, 1, 2, 4 };
		const int32 Times = bHold ? 2 : 1;
		return { (10 + 5 * ItemLevel(Row)) * Scale[Q] * Times, Q * Times };
	}

	bool Scrap(FCalProgress& State, const FGuid& Id, FString& Error)
	{
		const int32 Index = FindOwned(State, Id, Error);
		if (Index == INDEX_NONE)
		{
			return false;
		}
		const FCalItemRow& Row = State.Items[Index];
		if (Waits(Row, Error))
		{
			return false;
		}
		if (Row.Equipped != ECalSlot::None)
		{
			Error = TEXT("Take it off before scrapping it.");
			return false;
		}
		if (Row.Coils.Num() > 0)
		{
			Error = TEXT("Remove its coils before scrapping it.");
			return false;
		}
		const FPrice Value = ScrapValue(Row);
		FCalProgress Next = State;
		Next.Items.RemoveAt(Index);
		Next.Shards = static_cast<int32>(FMath::Min<int64>(MAX_int32, int64(Next.Shards) + Value.Shards));
		Next.Salvage = static_cast<int32>(FMath::Min<int64>(MAX_int32, int64(Next.Salvage) + Value.Salvage));
		return Commit(State, MoveTemp(Next), Error);
	}

	bool Temper(FCalProgress& State, const FGuid& Id, FString& Error)
	{
		const int32 Index = FindOwned(State, Id, Error);
		if (Index == INDEX_NONE)
		{
			return false;
		}
		FCalProgress Next = State;
		FCalItemRow& Row = Next.Items[Index];
		if (Waits(Row, Error))
		{
			return false;
		}
		const FTemperStep Step = TemperStep(Row);
		if (!Step.Grows())
		{
			Error = TemperText(Step) + TEXT(".");
			return false;
		}
		const int32 Passed = Step.Level - ItemLevel(Row);
		Row.Quality = Quality(Row);
		Row.ItemLevel = static_cast<uint8>(Step.Level);
		if (RequiredLevel(Row) > Level(Next.XP))
		{
			Error = FString::Printf(TEXT("Reach level %d to temper this further."), RequiredLevel(Row));
			return false;
		}
		if (!Pay(Next, Step.Price, Error))
		{
			return false;
		}
		Next.ForgingXP = AddSkillXP(Next.ForgingXP, TemperSkillXP * Passed);
		return Commit(State, MoveTemp(Next), Error);
	}

	bool Retune(FCalProgress& State, const FGuid& Id, int32 Seed, FString& Error, ECalAffix Hold)
	{
		const int32 Index = FindOwned(State, Id, Error);
		if (Index == INDEX_NONE)
		{
			return false;
		}
		FCalProgress Next = State;
		FCalItemRow& Row = Next.Items[Index];
		if (Waits(Row, Error))
		{
			return false;
		}
		if (Quality(Row) == ECalRarity::Common)
		{
			Error = TEXT("Common pieces have no bonus stats to retune.");
			return false;
		}
		const bool bHold = Hold != ECalAffix::None;
		const int32 Keep = bHold ? Row.Affixes.IndexOfByPredicate([Hold](const FCalAffix& It) { return It.Stat == Hold; }) : INDEX_NONE;
		if (bHold && (Keep == INDEX_NONE || QualityIndex(Quality(Row)) < 2))
		{
			Error = TEXT("That bonus stat can't be held.");
			return false;
		}
		if (!Pay(Next, RetunePrice(Row, bHold), Error))
		{
			return false;
		}
		Row.Quality = Quality(Row);
		Row.ItemLevel = static_cast<uint8>(ItemLevel(Row));
		FRandomStream Dice(Seed);
		FCalItemRow Rolled = Row;
		RollAffixes(Rolled, Dice, Keep);
		Row.Pending = MoveTemp(Rolled.Affixes);
		Next.ForgingXP = AddSkillXP(Next.ForgingXP, RetuneSkillXP);
		return Commit(State, MoveTemp(Next), Error);
	}

	bool Choose(FCalProgress& State, const FGuid& Id, bool bNew, FString& Error)
	{
		const int32 Index = FindOwned(State, Id, Error);
		if (Index == INDEX_NONE)
		{
			return false;
		}
		FCalProgress Next = State;
		FCalItemRow& Row = Next.Items[Index];
		if (Row.Pending.Num() == 0)
		{
			Error = TEXT("There is nothing to choose on that piece.");
			return false;
		}
		if (bNew)
		{
			Row.Affixes = Row.Pending;
		}
		Row.Pending.Reset();
		return Commit(State, MoveTemp(Next), Error);
	}

	TArray<FShelfItem> Shelf(const FCalProgress& State)
	{
		static constexpr ECalItem Armors[] =
		{
			ECalItem::ReedCrown, ECalItem::ForgeVisor, ECalItem::WeaverCoat, ECalItem::FoundryCuirass, ECalItem::CopperGuards,
			ECalItem::BullGauntlets, ECalItem::ReedGaiters, ECalItem::FurnaceGreaves, ECalItem::ReedCharm, ECalItem::HoundMantle,
		};
		static constexpr int32 PriceScale[QualityCount] = { 1, 2, 4, 9 };
		const int32 PlayerLevel = Level(State.XP);
		// Level and restock step side by side, so no two visits can ever share a number.
		const uint32 Step = static_cast<uint32>(FMath::Min(State.SalvagingXP / RestockXP, 0xffff));
		const uint32 Visit = (static_cast<uint32>(PlayerLevel) << 16) | Step;
		const uint64 Who = StrongHash(State.Name);
		FRandomStream Dice(static_cast<int32>(StrongHash(FString::Printf(TEXT("%s:%u"), *State.Name, Visit))));

		TArray<FShelfItem> Out;
		Out.Reserve(ShelfSize);
		TSet<ECalItem> Used;
		for (int32 i = 0; i < ShelfSize; ++i)
		{
			// The last place always holds one of the two weapons this Seeker carries.
			ECalItem Kind = ECalItem::None;
			if (i == ShelfSize - 1)
			{
				Kind = WeaponKind(WeaponAt(State, ((static_cast<uint32>(PlayerLevel) + Step) & 1u) != 0u));
			}
			else
			{
				do
				{
					Kind = Armors[Dice.RandRange(0, UE_ARRAY_COUNT(Armors) - 1)];
				} while (Used.Contains(Kind) || Info(Kind).Level > PlayerLevel);
			}
			Used.Add(Kind);

			const float Luck = Dice.FRand();
			const ECalRarity Found = Luck < 0.07f ? ECalRarity::Epic : (Luck < 0.40f ? ECalRarity::Rare : ECalRarity::Uncommon);
			FShelfItem& Item = Out.AddDefaulted_GetRef();
			Item.Row = Roll(Kind, PlayerLevel + Dice.RandRange(1, 2), Found, Dice);
			Item.Row.Id = FGuid(static_cast<uint32>(Who >> 32), static_cast<uint32>(Who), Visit, static_cast<uint32>(i + 1));
			Item.Price.Shards = (20 + 10 * ItemLevel(Item.Row)) * PriceScale[QualityIndex(Found)];
			Item.bSold = State.Bought.Contains(Item.Row.Id) || Find(State, Item.Row.Id) != nullptr;
		}
		return Out;
	}

	bool Buy(FCalProgress& State, int32 ShelfIndex, const FGuid& Expected, FString& Error)
	{
		Error.Reset();
		if (!IsValid(State))
		{
			Error = TEXT("Character inventory state is invalid.");
			return false;
		}
		const TArray<FShelfItem> Stock = Shelf(State);
		if (!Stock.IsValidIndex(ShelfIndex) || Stock[ShelfIndex].Row.Id != Expected)
		{
			Error = TEXT("Nell's stock has changed.");
			return false;
		}
		const FShelfItem& Item = Stock[ShelfIndex];
		if (Item.bSold)
		{
			Error = TEXT("You already bought that one.");
			return false;
		}
		if (BagCount(State) >= BagSize)
		{
			Error = TEXT("Your bag is full. Make space first.");
			return false;
		}
		FCalProgress Next = State;
		if (!Pay(Next, Item.Price, Error))
		{
			return false;
		}
		Next.Items.Add(Item.Row);
		Next.Bought.RemoveAll([&Stock](const FGuid& Id)
		{
			return !Stock.ContainsByPredicate([&Id](const FShelfItem& Other) { return Other.Row.Id == Id; });
		});
		Next.Bought.AddUnique(Item.Row.Id);
		return Commit(State, MoveTemp(Next), Error);
	}
}
