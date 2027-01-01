#pragma once

#include "CalyxProfileTypes.h"

struct FCalRecipe
{
	int32 Id = 0;
	ECalItem Product = ECalItem::None;
	int32 Shards = 0, Salvage = 0, Sunleaf = 0, SkillXP = 0;
	const TCHAR* Note = TEXT(""); // short benefit for display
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

	int32 LeafCount(const FCalProgress& Player);

	/** Price, ownership, level, caps and bag space. Cheap enough for the HUD and changes nothing. */
	bool CanMake(const FCalProgress& Player, int32 RecipeId, FString& Error);

	/** Spends the price, adds one product and its skill XP. */
	bool Make(FCalProgress& Player, int32 RecipeId, FString& Error);

	/** Up to two Sunleaf with ForagingXP, or one Salvage with SalvagingXP. */
	bool Gather(FCalProgress& Player, bool bLeaf, FString& Error);
}
