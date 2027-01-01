#pragma once
#include "Math/MathFwd.h"

class ACalyxClearing;

/**
 * The Hunter's Lodge bounty board, on the outer side of Sunreach Camp's stash: oiled planks under a salvaged roof, notices
 * tacked over each other, and the hunter's crest on a stretched cloth that the sun shines through.
 * Call once from ACalyxClearing::BeginPlay on every machine, after BuildSunreachCamp and BEFORE
 * ReachNavigation::NotifyLateSolidsAndBuild. The solid parts are built everywhere under the same names, the rest only
 * where there is a view to draw. Nothing ticks or replicates, and nothing here knows about quests.
 * It also builds the town board by the lane and the lanterns that Sunreach can pay for there, dark or lit as the save says.
 */
void BuildLodgeBoard(ACalyxClearing* Clearing);

/** Where a Seeker stands to read the board, at floor level. Add the capsule's 92 cm half height for an actor location. */
FVector LodgeBoardStand();

/** Just above the crest: the place for a floating marker. */
FVector LodgeBoardSign();

/** Where a Seeker stands to read the town board, and the place above it for a floating marker. */
FVector TownBoardStand();
FVector TownBoardSign();

/** Hangs the lanterns over the lane. With bWatched they come on one span after another, for people who saw it dark. Safe to call again. */
void SetLaneLit(ACalyxClearing* Clearing, bool bWatched);

/** Clear vegetation at the reading ledge and underneath the notices, at both boards. */
bool LodgeBoardCovers(const FVector2D& Ground);
