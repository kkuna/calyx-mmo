#pragma once

#include "CalyxProfileTypes.h"

/** One thing Sunreach can build together. */
struct FCalTownProject
{
	int32 Id = 0;
	const TCHAR* Title = TEXT("");
	const TCHAR* Story = TEXT("");   // on the board until it is paid for
	const TCHAR* Finished = TEXT(""); // on the board afterwards
	const TCHAR* Unlocks = TEXT("");
	FCalTownSum Bill;
};

/**
 * What the settlement is building, what it costs and who has paid. No world, actors or I/O.
 * The profile store keeps the one true tally. It checks every gift against this bill again, inside the same transaction that takes the payment.
 */
namespace CalyxTown
{
	inline constexpr int32 Lanterns = 1; // Saved on disk. Never reuse a number.

	const TArray<FCalTownProject>& Projects();
	const FCalTownProject* Find(int32 Id);

	/** What has been given so far, or null before the first gift. */
	const FCalTownWorks* Works(const FCalTown& Town, int32 Id);
	bool IsDone(const FCalTown& Town, int32 Id);
	/** What is still to pay. Nothing once it is finished, even if the bill is raised later. */
	FCalTownSum Left(const FCalTown& Town, int32 Id);
	/** How far along, 0 to 1. Each material counts for the same share of the bill. */
	float Done01(const FCalTown& Town, int32 Id);

	int32 Carried(const FCalProgress& Player, ECalTownSupply Supply);
	/** What a press for Want really gives: no more than the player carries and no more than is still needed. */
	int32 Offer(const FCalProgress& Player, const FCalTown& Town, int32 Id, ECalTownSupply Supply, int32 Want);
	/** Takes Amount from the player. Refuses without touching Player, and says why. */
	bool Take(FCalProgress& Player, ECalTownSupply Supply, int32 Amount, FString& Error);
	const TCHAR* SupplyName(ECalTownSupply Supply); // "shards"
}
