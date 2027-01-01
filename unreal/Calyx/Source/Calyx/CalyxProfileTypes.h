#pragma once

#include "CoreMinimal.h"
#include "CalyxJournalTypes.h"
#include "CalyxWeaponKind.h"
#include "CalyxProfileTypes.generated.h"

// Stable catalog IDs are saved on disk. Append new entries and keep existing values.
UENUM()
enum class ECalItem : uint8
{
	None = 0, ArcSpear, HunterBow,
	ReedCrown, ForgeVisor, WeaverCoat, FoundryCuirass, CopperGuards, BullGauntlets,
	ReedGaiters, FurnaceGreaves, ReedCharm, HoundMantle,
	FocusCoil, FrostCoil, TearCoil, MendingCoil, HealingSalve,
	ShockMaul, PulseStaff, MenderStaff,
	Sunleaf = 21, // stackable crafting material
	Count
};

UENUM()
enum class ECalSlot : uint8 { None, Primary, Secondary, Head, Chest, Gloves, Legs, Back };
enum class ECalWeight : uint8 { None, Light, Medium, Heavy };
enum class ECalRarity : uint8 { Common, Rare, Epic };

USTRUCT()
struct FCalLook
{
	GENERATED_BODY()
	UPROPERTY() uint8 Build = 1;       // 0..2
	UPROPERTY() uint8 Face = 3;        // 0..4 Broad, Long, Square, Almond, Heart
	UPROPERTY() uint8 Tone = 2;        // 0..6
	UPROPERTY() uint8 Style = 4;       // 0..4 Knot, Crop, Puff, Coil, Plait
	UPROPERTY() uint8 Hair = 3;        // 0..8
	UPROPERTY() uint8 Iris = 1;        // 0..5
	UPROPERTY() uint8 Freckles = 1;    // 0..2
	UPROPERTY() uint8 Mark = 3;        // 0..4
	UPROPERTY() uint8 Pigment = 0;     // 0..3
	UPROPERTY() uint8 Dye = 0;         // 0..7
	UPROPERTY() bool bHideHelmet = false;
	bool operator==(const FCalLook&) const = default;
};

// This is the entire public appearance payload. 0 restores the base layer, 1 and 2 are the two designs.
// Head: Reed Crown / Forge Visor. Chest: Weaver Coat / Foundry Cuirass. Gloves: Copper Guards / Bull Gauntlets.
// Legs: Reed Gaiters / Furnace Greaves. Back: Reed Charm / Scrap-Hound Mantle.
USTRUCT()
struct FCalOutfit
{
	GENERATED_BODY()
	UPROPERTY() bool bActive = false;
	UPROPERTY() FCalLook Look;
	UPROPERTY() uint8 Head = 0;
	UPROPERTY() uint8 Chest = 0;
	UPROPERTY() uint8 Gloves = 0;
	UPROPERTY() uint8 Legs = 0;
	UPROPERTY() uint8 Back = 0;
	UPROPERTY() ECalyxWeapon Primary = ECalyxWeapon::Spear;
	UPROPERTY() ECalyxWeapon Secondary = ECalyxWeapon::Bow;
	bool operator==(const FCalOutfit&) const = default;
};

// Private inventory. A nonempty slot is equipped. All other rows occupy one bag space each.
USTRUCT()
struct FCalItemRow
{
	GENERATED_BODY()
	UPROPERTY() FGuid Id;
	UPROPERTY() ECalItem Kind = ECalItem::None;
	UPROPERTY() ECalSlot Equipped = ECalSlot::None;
	UPROPERTY() int32 Quantity = 1;
	UPROPERTY() TArray<ECalItem> Coils;
	bool operator==(const FCalItemRow&) const = default;
};

USTRUCT()
struct FCalProgress
{
	GENERATED_BODY()
	UPROPERTY() FString Name;
	UPROPERTY() FCalLook Look;
	UPROPERTY() int32 XP = 0;
	UPROPERTY() int32 SpearXP = 0;
	UPROPERTY() int32 BowXP = 0;
	UPROPERTY() int32 MaulXP = 0;
	UPROPERTY() int32 PulseXP = 0;
	UPROPERTY() int32 MenderXP = 0;
	UPROPERTY() int32 Shards = 0;
	UPROPERTY() int32 Salvage = 0;
	// Personal skill progress. The profile store keeps one professions row per track.
	UPROPERTY() int32 SalvagingXP = 0;
	UPROPERTY() int32 ForagingXP = 0;
	UPROPERTY() int32 ForgingXP = 0;
	UPROPERTY() int32 BrewingXP = 0;
	UPROPERTY() int32 Revision = 0;
	UPROPERTY() TArray<FCalItemRow> Items;
	UPROPERTY() FCalJournal Journal; // Private. Travels only inside this owner-only struct.
	bool operator==(const FCalProgress&) const = default;
};

// Saved separately so that a periodic checkpoint can never replace newer gear, currency, XP or journal data.
struct FCalCheckpoint
{
	FVector At = FVector(-950, 0, 95);
	int32 Hp = 100;
	float Stamina = 100.f;
	bool bSecondary = false; // Active weapon slot on disk, independent of weapon type.
	int64 Sequence = 0;
};
