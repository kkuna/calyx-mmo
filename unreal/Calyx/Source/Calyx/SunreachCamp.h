#pragma once
#include "CoreMinimal.h"

class ACalyxClearing;

/**
 * Sunreach Camp, the first place people live: a forge to the right of the weaver's stair, a stash under its own awning to
 * the left and a small cookfire in front. The loom keeps its place, its range and its preview camera.
 * Call once from ACalyxClearing::BeginPlay on every machine, after BuildWeaverWorkshop and BEFORE
 * ReachNavigation::NotifyLateSolidsAndBuild. The solid parts are built everywhere under the same names, the rest only
 * where there is a view to draw. Nothing ticks or replicates.
 */
void BuildSunreachCamp(ACalyxClearing* Clearing);

/** Where to stand, at floor level, like WeaverLoomPosition. Add the capsule's 92 cm half height for an actor location. */
FVector SunreachStashPosition();
FVector SunreachForgePosition();

/** How many people can arrive at once without touching each other or anything solid. */
constexpr int32 SunreachArrivals = 20;
/**
 * A safe arrival, as an actor transform for the 38 x 92 capsule. Seat 0 stands in line with the broken gate, with the
 * loom ahead, the forge to the right and the stash to the left. Seats beyond the last one wrap round.
 */
FTransform SunreachCampSpawn(int32 Seat = 0);
