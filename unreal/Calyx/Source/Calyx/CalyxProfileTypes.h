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
	// Two bits for each ECalSlot: how good the piece there is, so friends see it too. CalyxGearLooks turns it into a mesh.
	UPROPERTY() uint16 Qualities = 0;
	ECalRarity QualityOf(ECalSlot Slot) const { return Slot == ECalSlot::None ? ECalRarity::Common : ECalRarity(Qualities >> (uint8(Slot) - 1) * 2 & 3); }
	void SetQuality(ECalSlot Slot, ECalRarity Quality)
	{
		if (Slot == ECalSlot::None || Quality >= ECalRarity::Count) return;
		const int32 At = (uint8(Slot) - 1) * 2;
		Qualities = uint16((Qualities & ~(3 << At)) | uint8(Quality) << At);
	}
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
	// A paid retune that waits for its owner to keep these or the ones above. Empty the rest of the time.
	UPROPERTY() TArray<FCalAffix> Pending;
	bool operator==(const FCalItemRow&) const = default;
};

// How many of one machine part a Seeker carries. What each part is stands in CalyxCommission.h.
USTRUCT()
struct FCalPartCount
{
	GENERATED_BODY()
	UPROPERTY() int32 Part = 0;
	UPROPERTY() int32 Count = 0;
	bool operator==(const FCalPartCount&) const = default;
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
	UPROPERTY() TArray<FCalPartCount> Parts; // In order of Part, and none of them zero. They take no bag space.
	UPROPERTY() FCalJournal Journal; // Private. Travels only inside this owner-only struct.
	bool operator==(const FCalProgress&) const = default;
};

// What its owner is told about experience that has just been saved. Words and numbers only.
USTRUCT()
struct FCalGainNote
{
	GENERATED_BODY()
	UPROPERTY() int32 Amount = 0;
	UPROPERTY() int32 Level = 0;   // Of the machine, when it was so far below that it paid less. Otherwise 0.
	UPROPERTY() uint8 Percent = 0; // This Seeker's share of a party kill. 0 when nothing was shared.
	UPROPERTY() FString What;      // "Found the Dish". Empty for most.
};

// Saved separately so that a periodic checkpoint can never replace newer gear, currency, XP or journal data.
// Order is saved nowhere, but the panel and the server send it to each other: append only.
UENUM()
enum class ECalTownSupply : uint8 { Shards, Salvage, Sunleaf, Count };
inline constexpr int32 CalTownSupplies = int32(ECalTownSupply::Count);

// An amount of everything Sunreach can be given: a bill, what has been paid, or one gift.
USTRUCT()
struct FCalTownSum
{
	GENERATED_BODY()
	UPROPERTY() int32 Shards = 0;
	UPROPERTY() int32 Salvage = 0;
	UPROPERTY() int32 Sunleaf = 0;
	FCalTownSum() = default;
	FCalTownSum(int32 InShards, int32 InSalvage, int32 InSunleaf) : Shards(InShards), Salvage(InSalvage), Sunleaf(InSunleaf) {}
	int32& Of(ECalTownSupply Supply) { return Supply == ECalTownSupply::Shards ? Shards : Supply == ECalTownSupply::Salvage ? Salvage : Sunleaf; }
	int32 Of(ECalTownSupply Supply) const { return const_cast<FCalTownSum*>(this)->Of(Supply); }
	bool IsZero() const { return Shards == 0 && Salvage == 0 && Sunleaf == 0; }
	bool operator==(const FCalTownSum&) const = default;
};

// Everybody in the world can read who gave what. Names only: never a slot, an account or a session.
USTRUCT()
struct FCalTownGiver
{
	GENERATED_BODY()
	UPROPERTY() FString Name;
	UPROPERTY() FCalTownSum Given;
	bool operator==(const FCalTownGiver&) const = default;
};

USTRUCT()
struct FCalTownWorks
{
	GENERATED_BODY()
	UPROPERTY() int32 Project = 0;
	UPROPERTY() FCalTownSum Given;
	UPROPERTY() bool bDone = false;
	UPROPERTY() TArray<FCalTownGiver> Givers; // whoever gave first comes first
	bool operator==(const FCalTownWorks&) const = default;
};

// What the whole settlement has built together.
USTRUCT()
struct FCalTown
{
	GENERATED_BODY()
	UPROPERTY() bool bKnown = false; // false until the save has been read
	UPROPERTY() TArray<FCalTownWorks> Works;
	bool operator==(const FCalTown&) const = default;
};

// One payment, as it goes to the store beside the progress that paid it.
struct FCalTownGift
{
	int32 Project = 0;
	FCalTownSum Sum;
};

struct FCalCheckpoint
{
	FVector At = FVector(-950, 0, 95);
	int32 Hp = 100;
	float Stamina = 100.f;
	bool bSecondary = false; // Active weapon slot on disk, independent of weapon type.
	int64 Sequence = 0;
};
