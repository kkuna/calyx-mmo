#pragma once
#include "CoreMinimal.h"
#include "CalyxJournalTypes.h"

class AActor;
class ACalyxCharacter;
class FCalyxHuntCredit;
class UWorld;

/**
 * Where road jobs are done, and who shares in a hunt. Needs nothing that is drawn, so a server and a client give the same answers.
 * The mechanic, board, cart, relay station and the two places on the old west road are used with F. Camp is only somewhere to travel to. Game thread.
 */
namespace CalyxJobWorld
{
/** The place itself, at ground level: the mechanic's own feet, the reading spot, the middle of the cart, the spot at the relay station, the first camp arrival, the overturned cart, the depot's shift board. Zero for None. */
FVector At(ECalJobSite Site, const UWorld* World);

/** The closest place this Seeker can use right now, or None. For prompts. */
ECalJobSite Nearby(const ACalyxCharacter& Seeker);

/**
 * Whether this Seeker can use that place right now: in the world, standing, in the Reach, close enough and in plain sight.
 * Reaches a little further than Nearby, so a prompt that was on screen still works when the server hears of it. Never true for None or Camp.
 */
bool CanUse(const ACalyxCharacter& Seeker, ECalJobSite Site);

/**
 * Server only. Call once when a machine falls or loses a part, before its credit is reset. Everybody in the same zone who helped hears of it,
 * and so do members of their parties who are near the machine. Nobody hears twice. Whether it moves a job on is for the profile to decide.
 */
void Credit(const AActor& Machine, const FCalyxHuntCredit& Helpers, ECalJobEvent Event, FName Target);
}
