#pragma once
#include "CoreMinimal.h"

class AActor;

/**
 * Scanned ground, boulders and cliffs from free Fab listings, for workstations that have imported them with scripts/fab_world_import.py.
 * They take the place of what is drawn and never of what is solid. Without them the Reach looks as it was generated. See design/scanned-ground.md.
 */
namespace ReachLocalArt
{
	/** Call once on machines that draw, after everything else in the Reach has been built on Owner. */
	void Apply(AActor* Owner);
}
