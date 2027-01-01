#pragma once

#include "CalyxProfileTypes.h"

struct FCalRecipe
{
	int32 Id = 0;
	ECalItem Product = ECalItem::None;
	int32 Shards = 0, Salvage = 0, Sunleaf = 0, SkillXP = 0;
	const TCHAR* Note = TEXT(""); // short benefit for display
	const TCHAR* Title = TEXT(""); // empty when it is simply called after its product
	int32 Count = 1;              // how many one press makes. More than one only for things that stack
	int32 Project = 0;            // the town project that unlocks it (CalyxTown.h), or 0
};

/**
 * Workshop recipes and personal gathering. No world, actors or I/O.
 * The caller checks place, cooldown and combat, and advances the revision on commit, as with CalyxGear.
 * A refusal leaves Player untouched and puts a short line for the player in Error.
 */
namespace CalyxCraft
{
	inline constexpr int32 LeafPerPlant = 2;
	inline constexpr int32 GatherXP = 50;

	/** In display order. Ids are stable. */
	const TArray<FCalRecipe>& Recipes();
	const FCalRecipe* Find(int32 RecipeId);

	/** Salves are brewed and count toward BrewingXP. Everything else is forged and counts toward ForgingXP. */
	bool IsBrew(const FCalRecipe& Recipe);
	const TCHAR* Name(const FCalRecipe& Recipe);

	int32 LeafCount(const FCalProgress& Player);
	/** Takes Sunleaf from the bag, part-used stacks first. False if there is not enough. */
	bool SpendLeaf(FCalProgress& Player, int32 Amount);

	/** True once the town has built what this recipe needs. */
	bool Unlocked(const FCalRecipe& Recipe, const FCalTown& Town);

	/**
	 * Unlocking, price, ownership, level, caps and bag space. Cheap enough for the HUD and changes nothing.
	 * Without a Town, a recipe that needs a town project is refused.
	 */
	bool CanMake(const FCalProgress& Player, int32 RecipeId, FString& Error, const FCalTown& Town = FCalTown());

	/** Spends the price, adds what it makes and its skill XP. */
	bool Make(FCalProgress& Player, int32 RecipeId, FString& Error, const FCalTown& Town = FCalTown());

	/** Up to two Sunleaf with ForagingXP, or one Salvage with SalvagingXP. */
	bool Gather(FCalProgress& Player, bool bLeaf, FString& Error);
}
