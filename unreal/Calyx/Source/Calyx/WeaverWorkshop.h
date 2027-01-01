#pragma once
#include "Math/MathFwd.h"

class ACalyxClearing;

/**
 * The salvage weaver's workshop on its stone terrace, left of the hunting ground.
 * Call once from ACalyxClearing::BeginPlay on every machine, BEFORE the dedicated server and nullrhi return:
 * the solid parts are built everywhere under the same names, the meshes only where there is a view to draw.
 */
void BuildWeaverWorkshop(ACalyxClearing* Clearing);

/**
 * Where a hunter stands to use the loom, in world centimetres at floor level (add the capsule's 92 cm half height
 * for an actor location). Level and clear of everything solid by 17 cm around the capsule. The loom is towards -Y.
 */
FVector WeaverLoomPosition();
