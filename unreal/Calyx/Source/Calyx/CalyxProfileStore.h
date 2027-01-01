#pragma once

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
	void Commit(int32 Slot, FGuid Session, const FCalProgress& State, const FString& Action, const FString& GrantKey, FCalSaveDone Done);
	void Checkpoint(int32 Slot, FGuid Session, const FCalCheckpoint& Value, FCalSaveDone Done = {});
	void Close(int32 Slot, FGuid Session, FCalSaveDone Done = {});
	void Flush();

private:
	struct FImpl;
	TUniquePtr<FImpl> Impl;
};
