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
	FCalGearStats Stats(const FCalProgress& State, ECalyxWeapon Weapon);
	FCalGearStats Stats(const FCalProgress& State, bool bBow);
	FCalOutfit Outfit(const FCalProgress& State);
	FCalProgress Starter(const FString& CleanName, const FCalLook& Look); // revision 1
	// All mutations have value semantics. On failure the state is unchanged. Caller advances revision on commit.
	bool Equip(FCalProgress& State, const FGuid& Id, bool bWear, FString& Error);
	bool SetWeapon(FCalProgress& State, ECalyxWeapon Weapon, bool bSecondary, FString& Error);
	bool Socket(FCalProgress& State, const FGuid& Host, const FGuid& Coil, FString& Error);
	// Socket indices are zero-based. Removing a coil returns one item to the bag.
	bool Unsocket(FCalProgress& State, const FGuid& Host, int32 SocketIndex, FString& Error);
	bool UseSalve(FCalProgress& State, FString& Error);
	// Tops up existing stacks, then opens at most one new row. Refuses anything that does not fit whole.
	bool AddItem(FCalProgress& State, ECalItem Kind, int32 Quantity, FString& Error);
	bool Award(FCalProgress& State, const FString& Kind, uint8 Parts, ECalyxWeapon Weapon, FString& Error);
	bool Award(FCalProgress& State, const FString& Kind, uint8 Parts, bool bBow, FString& Error);
}
