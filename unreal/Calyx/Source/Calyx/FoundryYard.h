#pragma once
#include "Math/Vector.h"

class AActor;

/**
 * The Redrock bellows yard, where the Bellow-Bull is fought. See design/foundry.md.
 * Call once on every machine, from BeginPlay and before any dedicated server or nullrhi return. The floor and everything solid are built
 * everywhere, in the same order and under the same names. The scenery is only built where there is a view to draw.
 * Nothing ticks, replicates, lights or changes the sky.
 *
 * Center is the middle of the court at floor level, in world centimetres. The yard is not turned or scaled: +X runs from the gate to the furnace.
 */
void BuildFoundryYard(AActor& Clearing, const FVector& Center);

/** Places in the yard, measured from Center, at floor level. */
namespace FoundryYard
{
/** Flat at Z 0 and free of anything solid. */
constexpr float CourtRadius = 2900.f;
/** The dial in front of the gate, which marks the way back. Walkable, 2.1 m across its middle to its rim. */
inline FVector ReturnDial() { return FVector(-2700, 0, 0); }
}
