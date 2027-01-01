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

// Item quality, also saved on disk (schema 4 and later). Shown as white, green, blue and purple.
UENUM()
enum class ECalRarity : uint8 { Common, Uncommon, Rare, Epic, Count };

// Bonus stats a drop can roll. Saved on disk: append only.
UENUM()
enum class ECalAffix : uint8 { None, Might, Guard, Focus, Tearing, Frost, Mending, Vigor, Haste, Count };

// Might and Guard are whole points of power and armor. Every other value is in tenths of a percent.
USTRUCT()
struct FCalAffix
{
	GENERATED_BODY()
	UPROPERTY() ECalAffix Stat = ECalAffix::None;
	UPROPERTY() int32 Value = 0;
	bool operator==(const FCalAffix&) const = default;
};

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
	// A rolled drop has ItemLevel 1 or more. 0 is a plain catalogue piece, whose quality and stats come from CalyxGear::Info.
	// Read these through the row helpers in CalyxGear.h rather than directly.
	UPROPERTY() uint8 ItemLevel = 0;
	UPROPERTY() ECalRarity Quality = ECalRarity::Common;
	UPROPERTY() TArray<FCalAffix> Affixes;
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
	// One bit per ECalItem signature piece this Seeker has ever been given. Saved as grant receipts, and never cleared.
	UPROPERTY() uint32 Signatures = 0;
	// What they have already bought from Nell's current shelf, kept or not. Rebuilt from the purchase receipts.
	UPROPERTY() TArray<FGuid> Bought;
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
