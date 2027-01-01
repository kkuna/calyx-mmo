#pragma once

#include "CalyxExperience.h"
#include "CalyxProfileTypes.h"

// Value objects only. The single world writer invokes completion callbacks on the game thread.
struct FCalSaveResult
{
	bool bOk = false;
	bool bExists = false;
	bool bDuplicate = false;
	FString Error;
	FCalProgress State;
	FCalCheckpoint Checkpoint;
	// Everything this world has ever repaired, for everyone. Set by a successful Open, Create or Commit,
	// including a replayed grant. Combine it with OR, since results can arrive for a player who has left.
	uint32 WorldRelays = 0;
	// What the town has built and who paid. Set by Open, and by every "town_give" that got as far as the board, refused or not.
	TOptional<FCalTown> Town;
	// The commit's gains that were paid now, with what was really added. bGainsDone: all of them are on disk, now or from before.
	TArray<FCalGain> Paid;
	bool bGainsDone = false;
};

using FCalSaveDone = TFunction<void(FCalSaveResult)>;

class FCalyxProfileStore
{
public:
	explicit FCalyxProfileStore(const FString& FileName);
	~FCalyxProfileStore();
	FCalyxProfileStore(const FCalyxProfileStore&) = delete;
	FCalyxProfileStore& operator=(const FCalyxProfileStore&) = delete;

	// The world owner assigns a new session Guid to a local slot. Never replicate or log that Guid.
	void Open(int32 Slot, FGuid Session, FCalSaveDone Done);
	void Create(int32 Slot, FGuid Session, const FCalProgress& Initial, FCalSaveDone Done);
	// State.Revision holds the expected previous revision. Persist the entire candidate as revision + 1.
	// GrantKey is required for personal drops, job turn-ins, "gather" and "craft" (and names starting "gather_" or
	// "craft_"), empty for other actions. Replay returns current state + bDuplicate.
	// Journal history only moves forward: runs and completions never drop, one run pays out once, and
	// discoveries accumulate. Profession XP never drops either. A candidate that breaks this fails and returns
	// the current state.
	// Source names where the change came from when Action and GrantKey do not say, such as the machine behind an award.
	// It only goes into the audit log.
	// Gains are the only way to earn experience: State.XP is ignored, except from a debug action (starting "debug_").
	// Each gain with a Key gets its own receipt and pays once per character, ever. One that was paid before is left out quietly,
	// and the rest of the commit goes through. A replayed GrantKey pays none of them and leaves bGainsDone false.
	// If nothing at all is left to save, nothing is written, and the result is bOk + bDuplicate + bGainsDone.
	// Gift belongs to the action "town_give" and to no other. State must be exactly that much poorer. The payment, the town's tally
	// and the giver's line on the board are saved together or not at all. A gift for more than the board still needs is refused
	// whole, so two people paying the last part at once can never overpay, and the loser keeps what they offered.
	void Commit(int32 Slot, FGuid Session, const FCalProgress& State, const FString& Action, const FString& GrantKey, FCalSaveDone Done,
		const FString& Source = FString(), const FCalTownGift& Gift = FCalTownGift(), const TArray<FCalGain>& Gains = {});
	void Checkpoint(int32 Slot, FGuid Session, const FCalCheckpoint& Value, FCalSaveDone Done = {});
	void Close(int32 Slot, FGuid Session, FCalSaveDone Done = {});
	void Flush();

private:
	struct FImpl;
	TUniquePtr<FImpl> Impl;
};
