#include "CalyxTown.h"

#include "CalyxCraft.h"
#include "CalyxGear.h"

namespace CalyxTown
{
	const TArray<FCalTownProject>& Projects()
	{
		// See "Town projects" in docs/02-gameplay-systems.md for how the bill was set.
		static const TArray<FCalTownProject> All =
		{
			{ Lanterns, TEXT("Lanterns over the lane"),
				TEXT("Six posts, six small lamps, and a lane that goes dark at the edges. Nell wants a line of lanterns strung from the west gate to the cart yard, so the evening shift can work by it."),
				TEXT("The lane is lit from the west gate to the cart yard. Nell keeps a kettle on the forge for whoever is still out."),
				TEXT("Kettle of Salve at Nell's forge: three salves in one brew"),
				{ 4500, 150, 60 } },
		};
		return All;
	}

	const FCalTownProject* Find(int32 Id)
	{
		return Projects().FindByPredicate([Id](const FCalTownProject& It) { return It.Id == Id; });
	}

	const FCalTownWorks* Works(const FCalTown& Town, int32 Id)
	{
		return Town.Works.FindByPredicate([Id](const FCalTownWorks& It) { return It.Project == Id; });
	}

	bool IsDone(const FCalTown& Town, int32 Id)
	{
		const FCalTownWorks* Now = Works(Town, Id);
		return Now && Now->bDone;
	}

	FCalTownSum Left(const FCalTown& Town, int32 Id)
	{
		FCalTownSum Out;
		const FCalTownProject* Project = Find(Id);
		const FCalTownWorks* Now = Works(Town, Id);
		if (!Project || (Now && Now->bDone)) return Out;
		for (int32 I = 0; I < CalTownSupplies; ++I)
		{
			const ECalTownSupply Supply = ECalTownSupply(I);
			Out.Of(Supply) = FMath::Max(0, Project->Bill.Of(Supply) - (Now ? Now->Given.Of(Supply) : 0));
		}
		return Out;
	}

	float Done01(const FCalTown& Town, int32 Id)
	{
		const FCalTownProject* Project = Find(Id);
		if (!Project) return 0.f;
		if (IsDone(Town, Id)) return 1.f;
		const FCalTownSum Missing = Left(Town, Id);
		float Sum = 0.f;
		int32 Kinds = 0;
		for (int32 I = 0; I < CalTownSupplies; ++I)
		{
			const int32 Need = Project->Bill.Of(ECalTownSupply(I));
			if (Need <= 0) continue;
			++Kinds;
			Sum += 1.f - float(Missing.Of(ECalTownSupply(I))) / float(Need);
		}
		return Kinds ? Sum / float(Kinds) : 0.f;
	}

	int32 Carried(const FCalProgress& Player, ECalTownSupply Supply)
	{
		switch (Supply)
		{
		case ECalTownSupply::Shards:  return Player.Shards;
		case ECalTownSupply::Salvage: return Player.Salvage;
		case ECalTownSupply::Sunleaf: return CalyxCraft::LeafCount(Player);
		default: return 0;
		}
	}

	int32 Offer(const FCalProgress& Player, const FCalTown& Town, int32 Id, ECalTownSupply Supply, int32 Want)
	{
		if (uint8(Supply) >= CalTownSupplies) return 0;
		return FMath::Max(0, FMath::Min3(Want, Carried(Player, Supply), Left(Town, Id).Of(Supply)));
	}

	bool Take(FCalProgress& Player, ECalTownSupply Supply, int32 Amount, FString& Error)
	{
		Error.Reset();
		if (uint8(Supply) >= CalTownSupplies || Amount <= 0)
		{
			Error = TEXT("There is nothing to give.");
			return false;
		}
		const int32 Have = Carried(Player, Supply);
		if (Have < Amount)
		{
			Error = FString::Printf(TEXT("You only have %d %s."), Have, SupplyName(Supply));
			return false;
		}
		if (Supply == ECalTownSupply::Shards) Player.Shards -= Amount;
		else if (Supply == ECalTownSupply::Salvage) Player.Salvage -= Amount;
		else return CalyxCraft::SpendLeaf(Player, Amount);
		return true;
	}

	const TCHAR* SupplyName(ECalTownSupply Supply)
	{
		return Supply == ECalTownSupply::Shards ? TEXT("shards") : Supply == ECalTownSupply::Salvage ? TEXT("salvage") : TEXT("Sunleaf");
	}
}
