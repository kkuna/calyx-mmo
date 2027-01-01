#pragma once

#include "CalyxExperience.h"
#include "CalyxProfileTypes.h"

class UCalyxCombatComponent;
class UCalyxProfileComponent;
struct FRandomStream;

/** What the debug menu may do to a saved Seeker. No world, actors or I/O. A change that returns false leaves the Seeker untouched. */
namespace CalyxDebugChanges
{
	/** The names these changes have in the audit log and the shard report. */
	inline constexpr const TCHAR* Action = TEXT("debug_menu");
	inline constexpr const TCHAR* TownReset = TEXT("debug_town_reset"); // The store empties the town's tally for this one
	FString Source(FName Row); // "debug_menu.level". The store takes 32 characters

	/** Exactly the start of that level. Going down takes off whatever the Seeker is now too low for. Nothing is thrown away. */
	bool SetLevel(FCalProgress& State, int32 Level, FString& Error, FString& Done);
	/** Experience is not a change to the state. Only the store may add it. */
	FCalGain Experience(FName Row, int32 Amount, int32 Level);
	bool AddShards(FCalProgress& State, int32 Count, FString& Error, FString& Done);
	bool AddSalvage(FCalProgress& State, int32 Count, FString& Error, FString& Done);
	bool AddSunleaf(FCalProgress& State, int32 Count, FString& Error, FString& Done);
	/** One piece with the same dice a wreck uses. */
	bool GiveGear(FCalProgress& State, ECalItem Kind, int32 ItemLevel, ECalRarity Quality, FRandomStream& Dice, FString& Error, FString& Done);
	/** A plain one of every weapon they do not own yet. */
	bool GiveWeapons(FCalProgress& State, FString& Error, FString& Done);
	/** The first unfinished goal of the pinned job, or of the first one under way. */
	bool FinishStep(FCalProgress& State, FString& Error, FString& Done);
	/** Every goal of that job back to nothing. */
	bool ResetJob(FCalProgress& State, FString& Error, FString& Done);
	/** The job the two above work on. Null without one. */
	const FCalJobRun* CurrentJob(const FCalProgress& State);
	/** Everything in the pack that can be worn or wielded and that the menu can give. */
	const TArray<ECalItem>& Gear();
}

/** The only door from the debug menu into the two components that keep their state to themselves. Server only. */
struct FCalyxDebugAccess
{
	using FWork = TFunction<bool(FCalProgress& State, FString& Error, FString& Done)>;
	using FAnswer = TFunction<void(bool bOk, const FString& Text)>;

	/** One change, saved the way every other one is: one immediate transaction, one receipt, one row in the audit log. */
	static void Change(UCalyxProfileComponent& Profile, FName Row, FWork Work, FAnswer Done);
	/** Experience, paid through UCalyxProfileComponent::ServerGain like any other. */
	static void Gain(UCalyxProfileComponent& Profile, FName Row, int32 Amount, FAnswer Done);
	static void ResetTown(UCalyxProfileComponent& Profile, FName Row, FAnswer Done);
	static void Refill(UCalyxCombatComponent& Combat, bool bStamina, bool bCooldowns);

private:
	static void Commit(UCalyxProfileComponent& Profile, const TCHAR* Action, FName Row, FWork Work, FAnswer Done);
};
