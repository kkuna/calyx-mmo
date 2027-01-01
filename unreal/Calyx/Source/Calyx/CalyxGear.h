#pragma once

#include "CalyxProfileTypes.h"
#include "CalyxWeaponKind.h"

struct FCalItemInfo
{
	const TCHAR* Name = TEXT("");
	ECalSlot Slot = ECalSlot::None;
	ECalWeight Weight = ECalWeight::None;
	ECalRarity Rarity = ECalRarity::Common;
	int32 Level = 1;
	int32 Sockets = 0;
	int32 Armor = 0;
	int32 Power = 0;
	uint8 Design = 0;
};

struct FCalGearStats
{
	int32 Armor = 0;
	int32 Power = 0;
	float HitScale = 1.f;
	float WeakScale = 1.f;
	float TearScale = 1.f;
	float FrostScale = 1.f;
	float DamageTaken = 1.f;
	float HealingScale = 1.f;
	float RegenScale = 1.f;
	float CooldownScale = 1.f;
	float ThreatScale = 1.f;
};

namespace CalyxGear
{
	inline constexpr int32 BagSize = 24;
	inline constexpr int32 MaxLevel = 20;
	inline constexpr int32 SalveHeal = 45;
	inline constexpr int32 MaxSalves = 10;   // Per row, and the most that loot or brewing will fill.
	inline constexpr int32 MaxSunleaf = 30;  // Across the whole bag.
	inline constexpr int32 WreckSkillXP = 25; // Salvaging XP inside Award for a hound, sower or fanear.
	inline int32 SalveAmount(const FCalGearStats& Gear)
	{
		return FMath::Max(1, FMath::RoundToInt(float(SalveHeal) * FMath::Max(0.1f, Gear.HealingScale)));
	}
	const FCalItemInfo& Info(ECalItem Kind);
	bool IsCoil(ECalItem Kind);
	bool IsWeapon(ECalItem Kind);
	int32 StackLimit(ECalItem Kind); // 1 for everything that does not stack
	ECalItem WeaponKind(ECalyxWeapon Weapon);
	bool IsLookValid(const FCalLook& Look);
	bool IsValid(const FCalProgress& State);
	bool CheckName(const FString& Raw, FString& Clean, FString& Key, FString& Error);
	int32 Level(int32 XP);
	int32 LevelXP(int32 InLevel);
	int32 SkillLevel(int32 SkillXP);      // Salvaging, Foraging, Forging and Brewing. Their own table, unlike character levels.
	int32 SkillLevelXP(int32 InLevel);
	int32 Mastery(int32 InWeaponXP);
	int32 MasteryXP(int32 InLevel);
	int32 WeaponXP(const FCalProgress& State, ECalyxWeapon Weapon);
	bool SkillUnlocked(int32 InWeaponXP, int32 Slot); // zero-based
	int32 BagCount(const FCalProgress& State);
	int32 ItemCount(const FCalProgress& State, ECalItem Kind); // Total quantity across rows. Ignores socketed coils.
	bool Owns(const FCalProgress& State, ECalItem Kind); // In the bag, worn or socketed.
	int32 AddSkillXP(int32 Current, int32 Gain); // Stops at level 20 and never lowers a saved value.
	const FCalItemRow* Find(const FCalProgress& State, const FGuid& Id);
	const FCalItemRow* Worn(const FCalProgress& State, ECalSlot Slot);
	ECalyxWeapon WeaponAt(const FCalProgress& State, bool bSecondary);

	// ---- One item as its owner sees it: catalogue values for a plain piece, rolled values for a drop ----
	inline constexpr int32 MaxItemLevel = 30;
	inline constexpr int32 MaxAffixes = 3;
	bool IsGear(ECalItem Kind);              // Anything worn or wielded. Coils, salves and leaves are not.
	ECalRarity Quality(const FCalItemRow& Row);
	int32 ItemLevel(const FCalItemRow& Row); // at least 1
	int32 Armor(const FCalItemRow& Row);     // Base armor, before affixes.
	int32 Power(const FCalItemRow& Row);     // Base power, before affixes.
	int32 RequiredLevel(const FCalItemRow& Row);
	int32 WeaponPower(const FCalItemRow& Row); // Base power, Might and coils. What decides which of two weapons is stronger.
	FString Title(const FCalItemRow& Row);   // "Keen Reed Crown"
	const TCHAR* QualityName(ECalRarity Quality);
	FLinearColor QualityColor(ECalRarity Quality); // Linear. The one quality palette for every screen.
	FString AffixText(const FCalAffix& Affix);     // "+4.5% weakpoint damage"
	FCalItemRow Roll(ECalItem Kind, int32 InItemLevel, ECalRarity InQuality, FRandomStream& Dice); // no Id yet
	// Armor for the slot where the best piece this Seeker owns is weakest, worn or bagged, one level above them. For quest rewards.
	FCalItemRow RollReward(const FCalProgress& State, ECalRarity InQuality, FRandomStream& Dice);
	int32 AverageItemLevel(const FCalProgress& State); // Over all seven slots. An empty slot counts as 0.

	// ---- What shards and salvage are for ----
	struct FPrice { int32 Shards = 0; int32 Salvage = 0; };
	FPrice ScrapValue(const FCalItemRow& Row);   // What breaking it down returns.
	FPrice TemperPrice(const FCalItemRow& Row);  // The next press of Temper, for every level it passes. Nothing when it would gain nothing.
	FPrice RetunePrice(const FCalItemRow& Row, bool bHold = false); // Roll new bonus stats, same quality and level. Holding one costs double.
	// What one temper does, shown before anybody pays. Stats are whole numbers, so some levels would add nothing to a small piece.
	// One press goes straight to the next level that raises armor or power, and costs what the levels on the way cost together.
	struct FTemperStep
	{
		int32 Level = 0; // The item level it reaches. 0 when no level up to the top would improve it.
		int32 Armor = 0, ArmorThen = 0, Power = 0, PowerThen = 0;
		FPrice Price;
		bool Grows() const { return Level > 0; }
	};
	FTemperStep TemperStep(const FCalItemRow& Row);
	FString TemperText(const FTemperStep& Step); // "Armor 24 to 25", or that nothing is left to gain
	bool Scrap(FCalProgress& State, const FGuid& Id, FString& Error);   // Bagged gear only. Coils come out first.
	bool Temper(FCalProgress& State, const FGuid& Id, FString& Error);
	// Paid for at once. The new stats wait in Pending until Choose keeps them or the old ones. Until then the piece cannot be
	// tempered, retuned again or scrapped. Hold is a stat of the piece that the roll leaves alone. It needs at least two.
	bool Retune(FCalProgress& State, const FGuid& Id, int32 Seed, FString& Error, ECalAffix Hold = ECalAffix::None);
	bool Choose(FCalProgress& State, const FGuid& Id, bool bNew, FString& Error);
	// Nell's shelf. Worked out from the Seeker alone, so the owner and the server always agree on what is for sale.
	// It changes on a new level and after every 1,000 Salvaging XP, about forty wrecks or twenty scrap piles.
	inline constexpr int32 ShelfSize = 4;
	inline constexpr int32 RestockXP = 1000;
	struct FShelfItem { FCalItemRow Row; FPrice Price; bool bSold = false; };
	TArray<FShelfItem> Shelf(const FCalProgress& State);
	bool Buy(FCalProgress& State, int32 ShelfIndex, const FGuid& Expected, FString& Error);

	FCalGearStats Stats(const FCalProgress& State, ECalyxWeapon Weapon);
	FCalGearStats Stats(const FCalProgress& State, bool bBow);
	FCalOutfit Outfit(const FCalProgress& State);
	FCalProgress Starter(const FString& CleanName, const FCalLook& Look); // revision 1
	// All mutations have value semantics. On failure the state is unchanged. Caller advances revision on commit.
	bool Equip(FCalProgress& State, const FGuid& Id, bool bWear, FString& Error);
	bool Wields(const FCalProgress& State, ECalItem Kind); // In either hand. Another of the same kind can replace it anywhere.
	bool SetWeapon(FCalProgress& State, ECalyxWeapon Weapon, bool bSecondary, FString& Error);
	bool Socket(FCalProgress& State, const FGuid& Host, const FGuid& Coil, FString& Error);
	// Socket indices are zero-based. Removing a coil returns one item to the bag.
	bool Unsocket(FCalProgress& State, const FGuid& Host, int32 SocketIndex, FString& Error);
	bool UseSalve(FCalProgress& State, FString& Error);
	// Tops up existing stacks, then opens at most one new row. Refuses anything that does not fit whole.
	bool AddItem(FCalProgress& State, ECalItem Kind, int32 Quantity, FString& Error);
	bool Award(FCalProgress& State, const FString& Kind, uint8 Parts, ECalyxWeapon Weapon, FString& Error);
	bool Award(FCalProgress& State, const FString& Kind, uint8 Parts, bool bBow, FString& Error);
	// Each machine's signature piece is given once per Seeker, whatever happens to it later.
	inline constexpr uint32 SignatureBit(ECalItem Kind) { return 1u << static_cast<uint32>(Kind); }
	inline constexpr uint32 AllSignatures = SignatureBit(ECalItem::HoundMantle) | SignatureBit(ECalItem::ForgeVisor)
		| SignatureBit(ECalItem::FurnaceGreaves) | SignatureBit(ECalItem::FoundryCuirass) | SignatureBit(ECalItem::BullGauntlets);
	inline constexpr const TCHAR* LootNeedsSpace = TEXT("Your bag is full. Scrap something first."); // Award's full-bag refusal.
	int32 LootSeed(const FString& WreckKey, const FString& Name); // Never 0. One wreck always rolls the same for one Seeker.
	// What waits at a wreck: weapon mastery, salvage, shards and gear. Experience was paid at the kill. CalyxExperience.h
	// As above, with the dice. The first kills still hand out each machine's signature piece. After that, gear is random.
	// Gear comes at exactly the machine's level, whoever claims it. 0 is the level its species has when nobody says otherwise.
	bool Award(FCalProgress& State, const FString& Kind, uint8 Parts, ECalyxWeapon Weapon, int32 Seed, FString& Error, int32 MachineLevel = 0);
}
