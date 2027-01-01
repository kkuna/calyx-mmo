#pragma once
#include "CoreMinimal.h"

class ACalyxClearing;

/**
 * Two people of Sunreach: a mechanic truing a copper collar on the forge's anvil, and a guard who walks beside the salvage cart.
 * They are only pictures. Call once from ACalyxClearing::BeginPlay on every machine. It does nothing on a server or without a renderer,
 * and what it makes is never replicated, never solid and never an ACalyxCharacter. See design/road-cart.md.
 */
void BuildSunreachPeople(ACalyxClearing* Clearing);

/** The ground under the mechanic's feet, in world cm. Worked out from the camp's own layout, so a server can use it to check distances. */
FVector SunreachMechanicStand();
