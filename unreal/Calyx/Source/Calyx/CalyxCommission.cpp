#include "CalyxCommission.h"

namespace CalyxCommission
{
	const TArray<FCalForgePart>& Parts()
	{
		static const TArray<FCalForgePart> All =
		{
			// Id, name, plural, machine, parts that count, where from
			{ BullValve, TEXT("Bull valve"), TEXT("Bull valves"), TEXT("bellow_bull"), 0x03, TEXT("Break the valves on a Bellow-Bull before it falls. Each one counts") },
		};
		return All;
	}

	const FCalForgePart* FindPart(int32 PartId)
	{
		return Parts().FindByPredicate([PartId](const FCalForgePart& Part) { return Part.Id == PartId; });
	}

	const TArray<FCalCommission>& Orders()
	{
		static const TArray<FCalCommission> All =
		{
			// Id, title, part, how many, salvage, shard scale, Epic odds, skill XP, what Nell says. docs/02 says how the price was worked out.
			{ 1, TEXT("Valve commission"), BullValve, 30, 40, 6, 0.25f, 150,
				TEXT("Bring me Bull valves and name the piece. I'll build it around them.") },
		};
		return All;
	}

	const FCalCommission* Find(int32 OrderId)
	{
		return Orders().FindByPredicate([OrderId](const FCalCommission& Order) { return Order.Id == OrderId; });
	}

	const TArray<ECalItem>& Kinds()
	{
		static const TArray<ECalItem> All =
		{
			ECalItem::ArcSpear, ECalItem::HunterBow, ECalItem::ShockMaul, ECalItem::PulseStaff, ECalItem::MenderStaff,
			ECalItem::ReedCrown, ECalItem::WeaverCoat, ECalItem::CopperGuards, ECalItem::ReedGaiters, ECalItem::ReedCharm,
			ECalItem::ForgeVisor, ECalItem::FoundryCuirass, ECalItem::BullGauntlets, ECalItem::FurnaceGreaves, ECalItem::HoundMantle,
		};
		return All;
	}

	int32 Count(const FCalProgress& Player, int32 PartId)
	{
		const FCalPartCount* Has = Player.Parts.FindByPredicate([PartId](const FCalPartCount& It) { return It.Part == PartId; });
		return Has ? Has->Count : 0;
	}

	namespace
	{
		// Keeps the list in order and without empty rows, so two equal states always compare equal.
		void SetCount(FCalProgress& Player, int32 PartId, int32 Now)
		{
			Player.Parts.RemoveAll([PartId](const FCalPartCount& It) { return It.Part == PartId; });
			if (Now <= 0) return;
			FCalPartCount Row;
			Row.Part = PartId;
			Row.Count = FMath::Min(Now, MaxParts);
			int32 At = 0;
			while (At < Player.Parts.Num() && Player.Parts[At].Part < PartId) ++At;
			Player.Parts.Insert(Row, At);
		}
	}

	void AddParts(FCalProgress& Player, const FString& Machine, uint8 Broken)
	{
		for (const FCalForgePart& Part : Parts())
		{
			const int32 Gain = Machine.Equals(Part.Machine, ESearchCase::CaseSensitive) ? FMath::CountBits64(uint64(Broken & Part.Mask)) : 0;
			if (Gain > 0) SetCount(Player, Part.Id, Count(Player, Part.Id) + Gain);
		}
	}

	bool AreValid(const TArray<FCalPartCount>& Carried)
	{
		int32 Last = 0;
		for (const FCalPartCount& It : Carried)
		{
			if (It.Part <= Last || It.Count < 1 || It.Count > MaxParts || !FindPart(It.Part)) return false;
			Last = It.Part;
		}
		return true;
	}

	int32 ItemLevel(const FCalProgress& Player)
	{
		return FMath::Min(CalyxGear::Level(Player.XP) + 2, CalyxGear::MaxItemLevel);
	}

	FCalItemRow Preview(const FCalProgress& Player, ECalItem Kind, ECalRarity Quality)
	{
		FCalItemRow Row;
		Row.Kind = Kind;
		Row.ItemLevel = static_cast<uint8>(ItemLevel(Player));
		Row.Quality = Quality;
		return Row;
	}

	CalyxGear::FPrice Price(const FCalProgress& Player, const FCalCommission& Order)
	{
		return { Order.ShardScale * (20 + 10 * ItemLevel(Player)), Order.Salvage };
	}

	bool CanMake(const FCalProgress& Player, int32 OrderId, ECalItem Kind, FString& Error)
	{
		Error.Reset();
		const FCalCommission* Order = Find(OrderId);
		const FCalForgePart* Part = Order ? FindPart(Order->Part) : nullptr;
		if (!Part || !Kinds().Contains(Kind))
		{
			Error = TEXT("Nell doesn't make that.");
			return false;
		}
		const FCalItemInfo& Info = CalyxGear::Info(Kind);
		if (CalyxGear::Level(Player.XP) < Info.Level)
		{
			Error = FString::Printf(TEXT("%s requires level %d."), Info.Name, Info.Level);
			return false;
		}
		const int32 Have = Count(Player, Part->Id);
		if (Have < Order->Count)
		{
			Error = FString::Printf(TEXT("Needs %d %s. You have %d."), Order->Count, Part->Plural, Have);
			return false;
		}
		const CalyxGear::FPrice Cost = Price(Player, *Order);
		if (Player.Salvage < Cost.Salvage)
		{
			Error = FString::Printf(TEXT("Needs %d salvage. You have %d."), Cost.Salvage, Player.Salvage);
			return false;
		}
		if (Player.Shards < Cost.Shards)
		{
			Error = FString::Printf(TEXT("Needs %d shards. You have %d."), Cost.Shards, Player.Shards);
			return false;
		}
		if (CalyxGear::BagCount(Player) >= CalyxGear::BagSize)
		{
			Error = TEXT("Your bag is full. Make space first.");
			return false;
		}
		return true;
	}

	bool Make(FCalProgress& Player, int32 OrderId, ECalItem Kind, int32 Seed, FGuid& OutId, FString& Error)
	{
		OutId.Invalidate();
		if (!CalyxGear::IsValid(Player))
		{
			Error = TEXT("Character inventory state is invalid.");
			return false;
		}
		if (!CanMake(Player, OrderId, Kind, Error)) return false;
		const FCalCommission& Order = *Find(OrderId);
		const CalyxGear::FPrice Cost = Price(Player, Order);
		FCalProgress Next = Player;
		SetCount(Next, Order.Part, Count(Next, Order.Part) - Order.Count);
		Next.Salvage -= Cost.Salvage;
		Next.Shards -= Cost.Shards;
		Next.ForgingXP = CalyxGear::AddSkillXP(Next.ForgingXP, Order.SkillXP);
		FRandomStream Dice(Seed);
		const ECalRarity Quality = Dice.FRand() < Order.EpicOdds ? ECalRarity::Epic : ECalRarity::Rare;
		FCalItemRow Row = CalyxGear::Roll(Kind, ItemLevel(Next), Quality, Dice);
		Row.Id = FGuid::NewGuid();
		Next.Items.Add(Row);
		if (!CalyxGear::IsValid(Next))
		{
			Error = TEXT("Nell can't make that right now.");
			return false;
		}
		OutId = Row.Id;
		Player = MoveTemp(Next);
		return true;
	}
}
