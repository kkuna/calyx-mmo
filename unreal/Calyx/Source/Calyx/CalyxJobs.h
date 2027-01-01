#pragma once

#include "CalyxProfileTypes.h"
#include "CalyxJournalTypes.h"

struct FCalJobGoal
{
	ECalJobEvent Event = ECalJobEvent::Kill;
	FName Target;
	int32 Need = 1;
	FString Label;
	ECalJobSite Hint = ECalJobSite::None; // Where to point the player. None when the target has no fixed site.
	FString Found; // What the player learns on the spot. Empty for most goals.
};

struct FCalJobDef
{
	int32 Id = 0;
	FString Title;
	FString Offer;
	FString ReturnLine;
	ECalJobSite Giver = ECalJobSite::None;
	bool bRepeatable = false;
	int32 RequiresId = 0; // Must have been turned in at least once. 0 for none.
	int32 MinLevel = 1;     // Who may take it
	int32 Level = 1;        // What it is meant for. Far above that, it pays less experience.
	int32 RewardXP = 0;     // In full. CalyxExperience::Job says what one Seeker gets.
	int32 RewardShards = 0;
	// One rolled piece of at least this quality. Common means no gear at all.
	ECalRarity RewardGear = ECalRarity::Common;
	TArray<FCalJobGoal> Goals;
};

/**
 * The job catalogue and every change a journal can go through. No world, actors or I/O apart from the first catalogue read.
 * Valid() needs no catalogue and is safe on the database thread. Everything else except Run() is for the game thread.
 */
namespace CalyxJobs
{
	inline constexpr int32 MaxRows = 64;
	inline constexpr int32 MaxGoals = 8;
	inline constexpr int32 MaxCount = 9999;
	inline constexpr uint32 FordRelay = 1u;

	/** Config/Jobs.json, read on first use. Empty, with one error in the log, if the file is missing or wrong. */
	const TArray<FCalJobDef>& All();
	const FCalJobDef* Find(int32 Id);

	/** Null for a job that was never accepted. Its SeenRun is then 0. */
	const FCalJobRun* Run(const FCalJournal& Journal, int32 Id);

	/** Can be accepted right now. True again for a repeatable job after turn-in, whose row still says Completed. */
	bool Available(const FCalProgress& Player, int32 Id);

	/** Structure only. Rows for jobs this build does not know are kept, so a save survives catalogue changes. */
	bool Valid(const FCalJournal& Journal, FString& Error);

	/**
	 * Checks and applies one request. False leaves Player untouched and gives a short line for the player in Error.
	 * The caller checks distance and sight, and owns Travel. Turning in adds the shards and gear. Experience goes with the save, as a CalyxExperience::Job gain.
	 * Use needs no job and ignores Id and SeenRun. Using a relay again succeeds and changes nothing.
	 * Looking again at a clue that was already found fails, with the same clue in Error, so a second press does not hide it.
	 */
	bool Act(FCalProgress& Player, ECalJobVerb Verb, ECalJobSite Site, int32 Id, int32 SeenRun, FString& Error);

	/** Credits a real server event to every active job that wants it. True only if something changed and needs saving. */
	bool Advance(FCalProgress& Player, ECalJobEvent Event, FName Target, int32 Count = 1);

	/** What was learned between two states of one journal: the Found line of a goal that was finished. Empty if there is none. */
	FString Clue(const FCalJournal& Before, const FCalJournal& After);
}
