#pragma once

#include "CoreMinimal.h"

class ACalyxController;
class UWorld;

/**
 * Deterministic in-game hunt automation for -HuntTest clients (Seat 0..19).
 * Called by ACalyxController::PreProcessInput once GoTime is replicated, with
 * Elapsed = serverTime - GoTime. Injects normal controller key/mouse input
 * (no teleports, direct damage, physics changes, or cheats) and emits ~10 Hz
 * replication telemetry to FCalyxTelemetry.
 */
void RunHuntPilot(ACalyxController* Controller, float Elapsed, float Dt);

/**
 * Authoritative ~10 Hz server-side hunt telemetry sampler using the same
 * mutual "hunt" JSONL schema as RunHuntPilot. Called by the game mode once
 * GoTime is set while FCalyxTelemetry::On() is true.
 */
void SampleHuntServer(UWorld* World, float Elapsed);
