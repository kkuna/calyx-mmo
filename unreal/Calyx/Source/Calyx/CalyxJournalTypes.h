#pragma once

#include "CoreMinimal.h"
#include "CalyxJournalTypes.generated.h"

// Saved on disk and sent over the network. Append new entries and keep existing values.
UENUM()
enum class ECalJobState : uint8 { Available = 0, Active, Ready, Completed };

UENUM()
enum class ECalJobSite : uint8 { None = 0, Mechanic, Lodge, Cart, Relay, Camp, LostCart, WestDepot, TownBoard };

UENUM()
enum class ECalJobVerb : uint8 { Accept = 0, TurnIn, Pin, Unpin, Abandon, Use, Travel };

UENUM()
enum class ECalJobEvent : uint8 { Kill = 0, BreakPart, Collect, Interact, ReachZone, ActivateRelay, ClearVault };

/** One job this Seeker has accepted at least once. */
USTRUCT()
struct FCalJobRun
{
	GENERATED_BODY()
	UPROPERTY() int32 Id = 0;          // Catalogue ID. Permanent, never reused.
	UPROPERTY() int32 Run = 0;         // Goes up by one on every acceptance and never down.
	UPROPERTY() int32 Completions = 0; // Times turned in.
	UPROPERTY() ECalJobState State = ECalJobState::Available; // Available here means abandoned.
	UPROPERTY() TArray<int32> Counts;  // Progress in the order of the job's goals. Empty once abandoned.
	bool operator==(const FCalJobRun&) const = default;
};

/** Private to its owner. An empty journal is valid, and is what every character saved before jobs existed starts with. */
USTRUCT()
struct FCalJournal
{
	GENERATED_BODY()
	UPROPERTY() TArray<FCalJobRun> Jobs; // Kept in ascending Id order by CalyxJobs::Act.
	UPROPERTY() int32 Pinned = 0;        // ID of an Active or Ready job, or 0.
	UPROPERTY() uint32 Discovered = 0;   // Relay bits. The ford is 1u. Bits are only ever added.
	bool operator==(const FCalJournal&) const = default;
};
