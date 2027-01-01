#pragma once

#include "CoreMinimal.h"
#include "CalyxMachineGroup.h"

class UWorld;

/** Every machine that lives in the valley: puts them where the placement table says and lets them sleep. Server only, owned by the game mode. */
class FCalyxPopulation
{
public:
	struct FEntry
	{
		TWeakObjectPtr<AActor> Actor;
		ICalyxPlacedMachine* Machine = nullptr; // Valid while Actor is
		const FCalPlacement* Place = nullptr;
		double NearAt = 0.0; // When somebody was last within reach of waking it
	};

	/** Logs an error for a bad row or a place without open ground. bLoneExact leaves out the hound a check places itself. */
	void Spawn(UWorld& World, bool bLoneExact = true);

	/** Four times a second: wakes machines before anyone is near enough to be sent them, and lets the settled ones sleep. */
	void Tick(const UWorld& World);

	TConstArrayView<FEntry> Entries() const { return Live; }
	/** By the row's id and the member's number, or null. */
	const FEntry* Find(const TCHAR* Id, int32 Member = 0) const;

private:
	TArray<FEntry> Live;
	double NextLook = 0.0;
};
