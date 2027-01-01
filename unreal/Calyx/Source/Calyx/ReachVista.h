#pragma once
#include "CoreMinimal.h"

class AActor;

/**
 * The ranges, woods and mist beyond the Emerald Reach, outcrops on its bare slopes, and weathering on the aqueduct.
 * Scenery only: no collision, replication or ticking. Call once, on machines that draw. See design/vista.md.
 */
void BuildReachVista(AActor* Owner);

/** True when the vista has its own version of this reach mesh (SM_ReachMountains, SM_ReachFall) and the old one should not be drawn. False until vista_import.py has run. */
bool ReachVistaReplaces(const TCHAR* ReachMesh);
