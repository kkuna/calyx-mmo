#pragma once
#include "Math/MathFwd.h"

class ACalyxClearing;

/**
 * The Hunter's Lodge bounty board, on the outer side of Sunreach Camp's stash: oiled planks under a salvaged roof, notices
 * tacked over each other, and the hunter's crest on a stretched cloth that the sun shines through.
 * Call once from ACalyxClearing::BeginPlay on every machine, after BuildSunreachCamp and BEFORE
 * ReachNavigation::NotifyLateSolidsAndBuild. The solid parts are built everywhere under the same names, the rest only
 * where there is a view to draw. Nothing ticks or replicates, and nothing here knows about quests.
 */
void BuildLodgeBoard(ACalyxClearing* Clearing);

/** Where a Seeker stands to read the board, at floor level. Add the capsule's 92 cm half height for an actor location. */
FVector LodgeBoardStand();

/** Just above the crest: the place for a floating marker. */
FVector LodgeBoardSign();

/** Clear vegetation at the reading ledge and underneath the notices. */
bool LodgeBoardCovers(const FVector2D& Ground);
