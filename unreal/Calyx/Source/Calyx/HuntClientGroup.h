#pragma once

#include "CoreMinimal.h"

class ACalyxController;
class UWorld;

/**
 * Opt-in multi-client loopback test helper for -HuntTest (and editor-only -CalyxProfileGroup).
 *
 * When launched with `-HuntTest -HuntExtraClients=N` (clamped to 0..19) on a
 * loopback `-game` client (including `-nullrhi`), spawns N independent guest
 * UGameInstance / FWorldContext instances inside the same process. Each guest
 * connects over 127.0.0.1 to the same local game server port as the main client
 * (discovered from the main world's active NetDriver, falling back to
 * `-HuntPort=<port>` or 17857), loads its own isolated copy of the map, and
 * ticks through normal UE world, network, and controller input paths
 * (ACalyxController::PreProcessInput -> RunHuntPilot -> PostProcessInput).
 *
 * Call at the top of ACalyxController::PreProcessInput for every local
 * controller. Only the main client world initializes and advances the group;
 * calls from guest controllers return immediately.
 */
void TickHuntClientGroup(ACalyxController* LocalController, float Dt);

#if WITH_EDITOR
/**
 * Editor-only helper for `-CalyxProfileGroup -nullrhi -game` loopback profile checks.
 * Monotonically raises the desired extra guest count (clamped to 1..19) so the caller
 * can start with Role 1 + Role 2 and spawn Role 3 as a true late independent client
 * connection only after an in-world milestone is reached.
 * Returns false if HuntClientGroup is not active in `-CalyxProfileGroup` mode.
 */
bool RequestHuntClientGroupExtra(int32 DesiredExtraCount);
#else
inline bool RequestHuntClientGroupExtra(int32) { return false; }
#endif

/**
 * Returns true if World belongs to a guest client created by HuntClientGroup.
 * Safe to call at any stage of the guest world lifecycle (including BeginPlay
 * before PostLoadMapWithWorld completes) and fast (early-out) when unused.
 *
 * Intended for parent-owned world-specific telemetry routing, screenshot
 * gating, and process shutdown gating (only the main client should request
 * process exit or capture viewport screenshots).
 */
bool IsHuntGuestWorld(const UWorld* World);

/**
 * Optional helper for parent telemetry routing: returns the 1-based guest
 * index (1..19) if World is a HuntClientGroup guest world, or 0 for the main
 * client / any non-guest world.
 */
int32 GetHuntGuestClientIndex(const UWorld* World);

/**
 * Optional explicit teardown request for guest client worlds. Safe to call
 * from inside ACalyxController::PreProcessInput (defers WorldList removal to
 * OnBeginFrame outside UGameEngine::Tick) or during shutdown. Engine exit
 * teardown also cleans up all guest worlds automatically if this is not called.
 */
void ShutdownHuntClientGroup();
