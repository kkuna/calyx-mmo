#pragma once
#include "CoreMinimal.h"

class AActor;
class APlayerController;
class UWorld;

/** What a HUD needs to hint at the next beacon. */
struct FCalyxTrailView
{
	int32 Awakened = 0;                 // 0 to 3. At 3 the trail is done: draw no marker
	FVector Goal = FVector::ZeroVector; // the light of the nearest sleeping beacon, or the ring's centre at 3
	FString GoalName;                   // "Meadow", "Creek bend", "High terrace", or "Free roam" at 3
	float Pulse = 0.f;                  // 1 as a beacon wakes, easing to 0
};

/**
 * The broken relay, its guide beacons and pennants, and the trail that wakes them. No collision or replication.
 * Call once, on machines that draw, after the ground's collision exists. Placement is at the top of RelayLandmark.cpp.
 */
void BuildRelayLandmark(AActor* Owner);

/** False when there is nothing to show: no local player yet, no pawn so far, or a machine that does not draw. Cheap enough for every frame. */
bool GetCalyxTrailView(const APlayerController* PC, FCalyxTrailView& Out);

/** Puts this player's beacons back to sleep. Safe to call at any time. */
void ResetCalyxTrail(const APlayerController* PC);

/** Foot of each beacon, for tests with FRelayTrailRun. Needs no assets or rendering. Uses the same height function as the meadow. */
TArray<FVector> CalyxTrailBeacons(const UWorld* World = nullptr);
