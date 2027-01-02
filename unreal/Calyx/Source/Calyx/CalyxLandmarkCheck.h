#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
class ACalyxController;
class ACalyxCharacter;

/**
 * Walks over, under and through the built landmarks with the player's own capsule, speed and input, or photographs them with the player's
 * camera. scripts/check_landmarks.py starts it: -CalyxLandmarkWalk, or -CalyxLandmarkShots=<folder> with -CalyxLandmarkOnly=<part of a name>.
 */
namespace CalyxLandmarkCheck
{
bool IsEnabled();
void Step(ACalyxController& PC, ACalyxCharacter& Player, float Dt);
}
#endif
