#pragma once

#include "CalyxGear.h"

/** Something cut from a machine by breaking a part of it in the fight. Carried as a number, never in the bag. */
struct FCalForgePart
{
	int32 Id = 0;                 // Saved. Never reuse one.
	const TCHAR* Name = TEXT("");
	const TCHAR* Plural = TEXT("");
	const TCHAR* Machine = TEXT(""); // the reward kind that gives it, as CalyxGear::Award knows it
	uint8 Mask = 0;               // one for each of these parts that was broken
	const TCHAR* Source = TEXT(""); // where it comes from, for display
};

/** Work Nell takes on for a kind of part: one piece of the player's choosing. */
struct FCalCommission
{
	int32 Id = 0;                 // In receipts. Never reuse one.
	const TCHAR* Title = TEXT("");
	int32 Part = 0;
	int32 Count = 0;
	int32 Salvage = 0;
	int32 ShardScale = 0;         // times 20 + 10 for each item level, which is Nell's price for an ordinary shelf piece
	float EpicOdds = 0.f;         // otherwise it is Rare
	int32 SkillXP = 0;
	const TCHAR* Note = TEXT(""); // Nell, on the forge page
};

/**
 * Machine parts and the pieces made from them. To add another machine's part, add a row to Parts() and one to Orders().
 * No world, actors or I/O. The caller checks place and combat and advances the revision on commit, as with CalyxGear.
 * A refusal leaves Player untouched and puts a short line for the player in Error.
 */
namespace CalyxCommission
{
	inline constexpr int32 BullValve = 1;
	inline constexpr int32 MaxParts = 9999; // of one kind

	const TArray<FCalForgePart>& Parts();
	const FCalForgePart* FindPart(int32 PartId);
	const TArray<FCalCommission>& Orders();
	const FCalCommission* Find(int32 OrderId);
	/** Every piece Nell can be asked for, in the order it is shown. */
	const TArray<ECalItem>& Kinds();

	int32 Count(const FCalProgress& Player, int32 PartId);
	/** What one claim of this machine adds. Called inside CalyxGear::Award, so it shares the claim's receipt and transaction. */
	void AddParts(FCalProgress& Player, const FString& Machine, uint8 Broken);
	/** Known parts only, each once, in order of Id, none of them zero. */
	bool AreValid(const TArray<FCalPartCount>& Carried);

	/** Two above the player, like the best of Nell's shelf: always wearable. */
	int32 ItemLevel(const FCalProgress& Player);
	/** The piece as it would be at this quality, before its bonus stats are rolled. For the preview. */
	FCalItemRow Preview(const FCalProgress& Player, ECalItem Kind, ECalRarity Quality);
	CalyxGear::FPrice Price(const FCalProgress& Player, const FCalCommission& Order);
	bool CanMake(const FCalProgress& Player, int32 OrderId, ECalItem Kind, FString& Error);
	/** Takes the parts, salvage and shards, and adds the piece. OutId is the new piece. */
	bool Make(FCalProgress& Player, int32 OrderId, ECalItem Kind, int32 Seed, FGuid& OutId, FString& Error);
}
