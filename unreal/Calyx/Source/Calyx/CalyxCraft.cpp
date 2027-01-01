#include "CalyxCraft.h"

#include "CalyxGear.h"
#include "CalyxTown.h"

namespace CalyxCraftInternal
{
	// Index of the smallest Sunleaf stack, so that spending clears part-used rows first.
	int32 SmallestLeafRow(const TArray<FCalItemRow>& Items)
	{
		int32 Best = INDEX_NONE;
		for (int32 i = 0; i < Items.Num(); ++i)
		{
			if (Items[i].Kind == ECalItem::Sunleaf && (Best == INDEX_NONE || Items[i].Quantity < Items[Best].Quantity))
			{
				Best = i;
			}
		}
		return Best;
	}

	bool SpendLeaf(FCalProgress& State, int32 Amount)
	{
		while (Amount > 0)
		{
			const int32 Index = SmallestLeafRow(State.Items);
			if (Index == INDEX_NONE)
			{
				return false;
			}
			FCalItemRow& Row = State.Items[Index];
			if (Row.Quantity > Amount)
			{
				Row.Quantity -= Amount;
				return true;
			}
			Amount -= Row.Quantity;
			State.Items.RemoveAt(Index);
		}
		return true;
	}

	// True when paying Amount empties at least one stack and so frees a bag space.
	bool FreesRow(const FCalProgress& State, int32 Amount)
	{
		const int32 Index = Amount > 0 ? SmallestLeafRow(State.Items) : INDEX_NONE;
		return Index != INDEX_NONE && State.Items[Index].Quantity <= Amount;
	}

	// Every salve row is below the limit whenever the total is, so any row will do.
	bool HasStack(const FCalProgress& State, ECalItem Kind)
	{
		return State.Items.ContainsByPredicate([Kind](const FCalItemRow& Row)
		{
			return Row.Kind == Kind && Row.Equipped == ECalSlot::None;
		});
	}
}

namespace CalyxCraft
{
	const TArray<FCalRecipe>& Recipes()
	{
		static const TArray<FCalRecipe> All =
		{
			// Id, product, shards, salvage, sunleaf, skill XP, note
			{ 1, ECalItem::HealingSalve,   0,  0, 2, 50,  TEXT("Restores 45 health") },
			{ 2, ECalItem::TearCoil,       20, 2, 0, 75,  TEXT("+12% part tear, +2 power") },
			{ 3, ECalItem::FocusCoil,      35, 3, 0, 90,  TEXT("+15% weakpoint, +3 power") },
			{ 4, ECalItem::FoundryCuirass, 65, 4, 0, 150, TEXT("Heavy chest, 2 coil sockets") },
			// A third less Sunleaf than three single brews, and no more XP for each leaf.
			{ 5, ECalItem::HealingSalve,   0,  1, 4, 100, TEXT("Three salves in one brew, 45 health each"), TEXT("Kettle of Salve"), 3, CalyxTown::Lanterns },
		};
		return All;
	}

	const FCalRecipe* Find(int32 RecipeId)
	{
		return Recipes().FindByPredicate([RecipeId](const FCalRecipe& Recipe) { return Recipe.Id == RecipeId; });
	}

	bool IsBrew(const FCalRecipe& Recipe)
	{
		return Recipe.Product == ECalItem::HealingSalve;
	}

	const TCHAR* Name(const FCalRecipe& Recipe)
	{
		return Recipe.Title[0] ? Recipe.Title : CalyxGear::Info(Recipe.Product).Name;
	}

	int32 LeafCount(const FCalProgress& Player)
	{
		return CalyxGear::ItemCount(Player, ECalItem::Sunleaf);
	}

	bool SpendLeaf(FCalProgress& Player, int32 Amount)
	{
		return Amount >= 0 && LeafCount(Player) >= Amount && CalyxCraftInternal::SpendLeaf(Player, Amount);
	}

	bool Unlocked(const FCalRecipe& Recipe, const FCalTown& Town)
	{
		return Recipe.Project == 0 || CalyxTown::IsDone(Town, Recipe.Project);
	}

	bool CanMake(const FCalProgress& Player, int32 RecipeId, FString& Error, const FCalTown& Town)
	{
		using namespace CalyxCraftInternal;

		Error.Reset();
		const FCalRecipe* Recipe = Find(RecipeId);
		if (!Recipe)
		{
			Error = TEXT("Unknown recipe.");
			return false;
		}

		if (!Unlocked(*Recipe, Town))
		{
			const FCalTownProject* Project = CalyxTown::Find(Recipe->Project);
			Error = FString::Printf(TEXT("Finish \"%s\" at the town board first."), Project ? Project->Title : TEXT(""));
			return false;
		}

		const FCalItemInfo& Item = CalyxGear::Info(Recipe->Product);
		const int32 Limit = CalyxGear::StackLimit(Recipe->Product);
		const bool bStacks = Limit > 1;
		if (bStacks)
		{
			const int32 Have = CalyxGear::ItemCount(Player, Recipe->Product);
			if (Have + Recipe->Count > Limit)
			{
				Error = Have >= Limit || Recipe->Count == 1 ? FString::Printf(TEXT("You can only carry %d %s."), Limit, Item.Name)
					: FString::Printf(TEXT("This makes %d. You have %d of %d."), Recipe->Count, Have, Limit);
				return false;
			}
		}
		else if (CalyxGear::Owns(Player, Recipe->Product))
		{
			Error = FString::Printf(TEXT("You already own a %s."), Item.Name);
			return false;
		}
		if (CalyxGear::Level(Player.XP) < Item.Level)
		{
			Error = FString::Printf(TEXT("%s requires level %d."), Item.Name, Item.Level);
			return false;
		}

		const int32 Leaves = LeafCount(Player);
		if (Leaves < Recipe->Sunleaf)
		{
			Error = FString::Printf(TEXT("Needs %d Sunleaf. You have %d."), Recipe->Sunleaf, Leaves);
			return false;
		}
		if (Player.Salvage < Recipe->Salvage)
		{
			Error = FString::Printf(TEXT("Needs %d salvage. You have %d."), Recipe->Salvage, Player.Salvage);
			return false;
		}
		if (Player.Shards < Recipe->Shards)
		{
			Error = FString::Printf(TEXT("Needs %d shards. You have %d."), Recipe->Shards, Player.Shards);
			return false;
		}

		const bool bFits = CalyxGear::BagCount(Player) < CalyxGear::BagSize
			|| (bStacks && HasStack(Player, Recipe->Product))
			|| FreesRow(Player, Recipe->Sunleaf);
		if (!bFits)
		{
			Error = TEXT("Your bag is full. Make space first.");
			return false;
		}
		return true;
	}

	bool Make(FCalProgress& Player, int32 RecipeId, FString& Error, const FCalTown& Town)
	{
		Error.Reset();
		if (!CalyxGear::IsValid(Player))
		{
			Error = TEXT("Character inventory state is invalid.");
			return false;
		}
		if (!CanMake(Player, RecipeId, Error, Town))
		{
			return false;
		}

		const FCalRecipe& Recipe = *Find(RecipeId);
		FCalProgress Next = Player;
		Next.Shards -= Recipe.Shards;
		Next.Salvage -= Recipe.Salvage;
		if (!CalyxCraftInternal::SpendLeaf(Next, Recipe.Sunleaf))
		{
			Error = TEXT("You need more Sunleaf.");
			return false;
		}
		if (!CalyxGear::AddItem(Next, Recipe.Product, Recipe.Count, Error))
		{
			return false;
		}
		int32& Skill = IsBrew(Recipe) ? Next.BrewingXP : Next.ForgingXP;
		Skill = CalyxGear::AddSkillXP(Skill, Recipe.SkillXP);

		if (!CalyxGear::IsValid(Next))
		{
			Error = TEXT("Crafting produced an invalid state.");
			return false;
		}
		Player = MoveTemp(Next);
		return true;
	}

	bool Gather(FCalProgress& Player, bool bLeaf, FString& Error)
	{
		Error.Reset();
		if (!CalyxGear::IsValid(Player))
		{
			Error = TEXT("Character inventory state is invalid.");
			return false;
		}

		FCalProgress Next = Player;
		if (bLeaf)
		{
			const int32 Room = CalyxGear::MaxSunleaf - LeafCount(Next);
			if (Room <= 0)
			{
				Error = FString::Printf(TEXT("You can only carry %d Sunleaf."), CalyxGear::MaxSunleaf);
				return false;
			}
			if (!CalyxGear::AddItem(Next, ECalItem::Sunleaf, FMath::Min(LeafPerPlant, Room), Error))
			{
				return false;
			}
			Next.ForagingXP = CalyxGear::AddSkillXP(Next.ForagingXP, GatherXP);
		}
		else
		{
			if (Next.Salvage == MAX_int32)
			{
				Error = TEXT("You cannot carry more salvage.");
				return false;
			}
			++Next.Salvage;
			Next.SalvagingXP = CalyxGear::AddSkillXP(Next.SalvagingXP, GatherXP);
		}

		if (!CalyxGear::IsValid(Next))
		{
			Error = TEXT("Gathering produced an invalid state.");
			return false;
		}
		Player = MoveTemp(Next);
		return true;
	}
}
