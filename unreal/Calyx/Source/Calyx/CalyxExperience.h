#pragma once

#include "CalyxProfileTypes.h"

struct FCalJobDef;
enum class ECalMachine : uint8;
enum class ECalTier : uint8;

/**
 * One payment of experience. FCalyxProfileStore::Commit is the only thing that adds it to a Seeker, in the transaction that
 * also writes its receipt and its line in the audit log.
 */
struct FCalGain
{
	FString Source;        // One plain word for the log: "kill.hound", "job.5", "landmark.dish"
	FString Key;           // Pays once per Seeker, ever. Empty when the commit's own GrantKey already sees to that.
	int32 Amount = 0;
	int32 Again = 0;       // Paid instead of Amount once Key has been used. The commit then needs a GrantKey of its own.
	int32 Level = 0;       // Of the machine, job, item or region that paid. For the log.
	int32 Percent = 100;   // The party share that is already taken off Amount
	bool bGrey = false;    // Too far below to pay in full
	FString What;          // Said on the floating line: "Found the Dish"
};

/**
 * Every rule about what pays how much. docs/11-levels-and-experience.md. Pure, apart from the landmark and job tables it reads.
 * To pay a Seeker: UCalyxProfileComponent::ServerGain. To put one at a level: SetLevel here.
 * The level table itself is in CalyxGear.cpp.
 */
namespace CalyxExperience
{
	inline constexpr double PartyRangeCm = 6000.0;
	inline constexpr int32 BullKills = 8;        // A boss pays a set number of kills at its own level, whatever was broken on it.
	inline constexpr int32 ReachLevel = 3;       // The middle of Emerald Reach, 1 to 6, until regions are data.
	inline constexpr int32 MaxGain = 100000;     // Far above anything here. A larger one is a mistake, and the store refuses it.

	/** 40 + 10 x level: an ordinary machine fought by somebody of its own level. */
	int32 KillWorth(int32 Level);
	/** From the gap, the machine's level minus the highest level sharing it. */
	float GapScale(int32 Gap);
	/** What each of this many party members near the kill gets. */
	float PartyShare(int32 Near);

	struct FKill
	{
		FString Machine;       // "hound"
		FString Life;          // FCalyxHuntCredit::LifeKey. Names this one death.
		int32 Level = 1;
		float Weight = 1.f;    // FCalMachine::XpWeight
		float Tier = 1.f;      // FCalTier::Xp
		int32 Parts = 0;       // Broken on it
		int32 BossKills = 0;   // A set amount in kills, instead of the three above. 0 for anything that is not a boss.
	};
	/** An ordinary death: its species' share of a kill, its tier's and its broken parts. Every kill outside the boss's goes through here. */
	FKill Machine(ECalMachine Kind, ECalTier Tier, int32 Level, uint8 Broken);
	/** Before the gap and the party. */
	float Worth(const FKill& Kill);

	struct FHunter
	{
		int32 Level = 1;
		int32 Party = INDEX_NONE; // The same number for everybody in one party. INDEX_NONE alone.
		double DistanceCm = 0.0;
		bool bStruck = false;
	};
	/**
	 * What each hunter is paid, in the order they came. Amount 0 is nothing.
	 * A party is paid if any of it struck the machine. Whoever struck it counts as near, however far they have gone since.
	 */
	TArray<FCalGain> Share(const FKill& Kill, TConstArrayView<FHunter> Hunters);

	FCalGain Job(const FCalJobDef& Def, int32 SeekerLevel);
	/** The first of each recipe pays two kills. Never more than once, whatever was made before. */
	FCalGain Recipe(int32 RecipeId);
	/** A temper, a retune or a commission, by the item's level. */
	FCalGain Smith(const TCHAR* Action, int32 ItemLevel);
	FCalGain Gather(bool bLeaf);
	FCalGain Relay();

	struct FLandmark
	{
		const TCHAR* Id;       // In receipts, so it never changes
		const TCHAR* Name;     // After "Found "
		FVector2D Place;       // Unreal cm
		double RadiusCm;
	};
	TConstArrayView<FLandmark> Landmarks();
	FCalGain Landmark(const FLandmark& Found);

	/** Adds up to the last level and never takes away. Returns what was really added. */
	int32 Add(FCalProgress& State, int32 Amount);
	/** Exactly the start of that level. What is worn is not looked at. */
	void SetLevel(FCalProgress& State, int32 Level);
	/** The same level and the same share of the way to the next, on today's table. Save versions up to 6 used the first one. */
	int32 FromFirstTable(int32 XP);
}
