#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
class ACalyxController;
class ACalyxCharacter;

/**
 * The slide and the vault, with the player's own capsule, input and calls. scripts/check_traversal.py starts it: -CalyxTraversalCheck goes through
 * every rule alone. -CalyxTraversalPeer=owner, friend or server plays the same moves with somebody looking on over a slow connection.
 */
namespace CalyxTraversalCheck
{
bool IsEnabled();
void Step(ACalyxController& PC, ACalyxCharacter& Player, float Dt);
}
#endif
