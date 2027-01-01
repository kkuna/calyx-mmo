#pragma once
#include "CoreMinimal.h"
#include "CalyxProfileTypes.h"
#include "UObject/SoftObjectPath.h"

/**
 * What an equipped item looks like: its kind and quality in, a mesh and a material out. The only place that knows.
 * Presentation only. Nothing here reaches stats, reach or hit shapes, and a dedicated server never loads what it names.
 * Names, folders and the steps for the next weapon are in art/README.md, "Looks for gear quality".
 */
namespace CalyxGearLooks
{
	struct FLook
	{
		FSoftObjectPath Mesh;     // static for a weapon, skeletal for a worn piece. Null: the wardrobe's own piece stays
		FSoftObjectPath Material; // laid over the mesh's only slot. Null: the mesh keeps its own
		bool operator==(const FLook&) const = default;
	};

	/** Every weapon has a mesh at every quality. A worn piece has one only from the quality at which it changes shape. */
	FLook Of(ECalItem Kind, ECalRarity Quality);

	/** The catalogue item behind a slot and design of the public outfit. None for the bare base and for designs this build does not know. */
	ECalItem KindOf(ECalSlot Slot, uint8 Design);

	/** The quality of a weapon this outfit carries, Common for one it does not. */
	ECalRarity QualityOf(const FCalOutfit& Outfit, ECalyxWeapon Weapon);

	/** Head, shoulders and cape once they have agreed on who goes first. */
	struct FDress
	{
		FLook Head, Shoulders;  // null: what the wardrobe would show there
		bool bShoulders = false; // any shoulder piece at all. The mantle takes their place
		bool bCape = true;       // the dyed cape. Everything worn on the chest or the shoulders takes its place
	};
	FDress Dress(const FCalOutfit& Outfit);

	/** Every asset the table can name, for the checks. */
	TArray<FSoftObjectPath> All();
	/** Worn pieces only. The wardrobe keeps these loaded, so a friend's helm never costs a frame. */
	TArray<FSoftObjectPath> Armour();
}
