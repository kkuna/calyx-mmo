#pragma once
#include "CoreMinimal.h"

class ACalyxClearing;

/**
 * Sunreach, the first place people live and where a Seeker starts. One lane runs from the west gate past the Lodge, the bunkhouse,
 * the well, the weaver's stair and the forge to the cart yard. Its plan is SunreachTown.h. The forge stands to the right of the stair,
 * the stash under its own awning to the left and a small cookfire in front. The loom keeps its place, its range and its preview camera.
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
 * A safe arrival, as an actor transform for the 38 x 92 capsule. Seat 0 stands in the lane just inside the
 * west gate, with the Lodge on the left, the bunkhouse on the right and the valley through the east gate. Seats beyond the last one wrap round.
 */
FTransform SunreachCampSpawn(int32 Seat = 0);
