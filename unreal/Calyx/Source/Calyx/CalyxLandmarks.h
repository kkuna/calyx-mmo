#pragma once
#include "CoreMinimal.h"

class AActor;
struct FReachSolid;

/** The Reach's built landmarks: the Broken Overpass with the old road under it, and the Aqueduct Gate. What stands where comes from scripts/landmarks_build.py. See design/landmarks.md. */
namespace Landmarks
{
/** X along the overpass or the gate, Y to the right of it, Z up from the ground at its spot. */
FTransform Frame(bool bGate);
/** What is solid, for ReachSolids(). The same list in the same order on every machine. */
void AppendSolids(TArray<FReachSolid>& Out);
/** What is seen. Only where there is a view to draw. */
void Build(AActor* Owner);
}
