#pragma once

class AActor;

/**
 * Soft local light for the weaver's terrace, which stands in the shade of the left hillside.
 * Call once from ACalyxClearing::BeginPlay, after the dedicated server and nullrhi return. Nothing here ticks.
 * See design/reach-lighting.md.
 */
void BuildReachLighting(AActor* Owner);
