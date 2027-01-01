#pragma once
#include "CoreMinimal.h"

class UStaticMesh;

/**
 * What the two people of Sunreach carry. Made here from the camp's own materials, a few hundred triangles each. Rendering clients only.
 * Tools have the fist at their origin with X along the handle towards the thumb. Worn pieces are written where they sit on a standing Seeker,
 * in mesh space (X left, Y forward, Z up), and handed over in the space of the bone that carries them: Into goes from mesh space to that bone.
 * They take on the bone's girth like everything skinned to it. Any of these can return null if the materials are missing.
 */
namespace SunreachProps
{
UStaticMesh* Hammer(UObject* Owner);
UStaticMesh* Tongs(UObject* Owner);
UStaticMesh* Collar(UObject* Owner);  // what is being worked. Its axis is Z
UStaticMesh* ToolBelt(UObject* Owner, const FTransform& Into);
UStaticMesh* ApronLeaf(UObject* Owner, bool bLeft, const FTransform& Into);
UStaticMesh* Staff(UObject* Owner);
UStaticMesh* SignalHorn(UObject* Owner, const FTransform& Into);
UStaticMesh* Bedroll(UObject* Owner, const FTransform& Into);
}
