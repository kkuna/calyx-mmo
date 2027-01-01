#pragma once
#include "CoreMinimal.h"

class ACalyxCharacter;
class ACalyxClearing;

/** One thing a Seeker can gather from: a stand of Sunleaf, or a small heap of salvage. */
struct FCalGatherSpot
{
	int32 Id = 0;
	bool bLeaf = false;
	FVector Feet = FVector::ZeroVector; // on the ground under its middle
};

/**
 * Where Sunleaf and salvage are gathered along the Sunreach road, and what they look like. Places need nothing that is drawn,
 * so a server and a client give the same answers. Whether somebody may gather (alive, rested, out of a fight) is for the profile. Game thread.
 */
namespace SunreachGather
{
/** Ids start at 1 and are saved in cooldowns: append new spots, never reorder. */
const TArray<FCalGatherSpot>& Spots();
const FCalGatherSpot* Find(int32 Id);

/** The closest spot within reach and in plain sight, or null. Spots that are growing back count too. For prompts. */
const FCalGatherSpot* Nearby(const ACalyxCharacter& Player);

/** The same test for one spot, reaching a little further, so a prompt that was on screen still works when the server hears of it. */
bool CanUse(const ACalyxCharacter& Player, int32 Id);

/** On the ground by Nell's forge, close enough to craft. */
bool AtForge(const ACalyxCharacter& Player);

/** True under a spot, so the meadow can leave it bare. Optional: see handoff.md. */
bool Covers(const FVector2D& Ground);

/** Draws the spots. Call once from ACalyxClearing::BeginPlay. Does nothing where nobody is looking. No collision, no navigation, no component ticks. */
void Build(ACalyxClearing* Clearing);
}
