#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
class ACalyxController;
class ACalyxCharacter;

/**
 * Walks every road of the valley with the player's own capsule, speed and input, and times it. scripts/check_valley.py starts it.
 * -CalyxValleyWalk walks. -CalyxValleyShots=<folder> stands at a list of places and photographs what a player sees.
 * Alone in its world, without machines: this is about the ground, and a Hound on the road would spoil the clock.
 */
namespace CalyxValleyCheck
{
bool IsEnabled();
void Step(ACalyxController& PC, ACalyxCharacter& Player, float Dt);
}
#endif
