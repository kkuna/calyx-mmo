# HuntClientGroup: Multi-World Loopback Clients in One UE 5.9 Process

> **Trial notes.** These describe the first engine comparison. Current limits and results are in the [hosting plan](../../docs/07-platform-and-hosting.md).

**Scope:** Isolated desktop-only UE 5.9 trial (`game/unreal/Calyx/`).
**Files:**
- `Calyx/Source/Calyx/HuntClientGroup.h`
- `Calyx/Source/Calyx/HuntClientGroup.cpp`
- `design/group.md` (this document)

## 1. Motivation & Feasibility Verdict

On a 32 GB host, launching 20 separate headless `UnrealEditor-Cmd -game -nullrhi` processes consumes ~1.5 GB each (~30 GB), leaving almost no headroom for the server and OS.

**Verdict (verified directly against local UE 5.9 Installed Engine source):** Running up to 19 additional **truly independent client worlds** (`UGameInstance` + `FWorldContext` + `UWorld` + `UIpNetDriver` + loopback UDP socket) inside a single `-game -nullrhi` (or rendered `-game`) process is **supported by UE 5.9 APIs** without modifying engine code, global settings, or gameplay/input paths.

Each guest client:
- Has its own `UGameInstance`, `FWorldContext(EWorldType::Game)`, `UWorld`, physics scene, `UIpNetDriver`, and ephemeral loopback UDP socket (`127.0.0.1:<ephemeral>`).
- Connects over `127.0.0.1:<Port>` to the same external local game server as the main client.
- Executes the exact same gameplay and input pipeline (`ACalyxController::PreProcessInput` -> `RunHuntPilot` -> `Controller->InputKey` -> `UEnhancedPlayerInput::ProcessInputStack` -> `ACalyxController::PostProcessInput` -> `ACalyxCharacter` movement/combat/RPCs).
- Creates **no OS window, no `SViewport`, no `FSceneViewport`, and no extra listening/service ports**.

---

## 2. UE 5.9 Architecture & Verified Engine Source Paths

### 2.1 Independent `UGameInstance` + `FWorldContext` Creation
- `UGameInstance::InitializeStandalone(DummyWorldName)` (`Engine/Source/Runtime/Engine/Private/GameInstance.cpp:191-202`) creates a new `FWorldContext(EWorldType::Game)` inside `GEngine->WorldList`, creates a transient dummy `UWorld`, attaches `OwningGameInstance`, and calls `Init()`.
- **Isolated map loading (`PIEInstance != INDEX_NONE`):** When a guest receives `NMT_Welcome` for `/Game/Calyx/Clearing`, `UEngine::LoadMap` (`Engine/Source/Runtime/Engine/Private/UnrealEngine.cpp:15900-15916`) explicitly supports multiple `EWorldType::Game` worlds loading the same map in one process:
  > If `WorldContext.WorldType == EWorldType::Game && NewWorld->bIsWorldInitialized && WorldContext.PIEInstance != -1`, `LoadMap` calls `CreatePIEWorldByLoadingFromPackage` (`UnrealEngine.cpp:1317-1369`) to load an independent copy into `/Game/Calyx/UEDPIE_<k>_Clearing`.
- Assigning each guest a unique positive `PIEInstance` (`1..19`) prevents package collisions with the main client's `/Game/Calyx/Clearing` (`PIEInstance == -1`).

### 2.2 Headless `UGameViewportClient` & Normal Input Path (`-nullrhi`)
- In UE 5.9, `ULocalPlayer::GetWorld()` and `ULocalPlayer::GetGameInstance()` (`LocalPlayer.cpp:1813-1820`) delegate to `ViewportClient`, `UGameInstance::CreateLocalPlayer` (`GameInstance.cpp:871-878`) asserts `ensure(IsDedicatedServerInstance())` if `GetGameViewportClient() == nullptr`, and `UEnhancedInputLocalPlayerSubsystem` (`EnhancedInputSubsystems.cpp:78`) queries `LP->GetPlayerController(GetWorld())`.
- Each guest allocates its own headless `UGameViewportClient`:
  - Calls `GuestViewport->Init(*GuestCtx, GuestGI, /*bCreateNewAudioDevice=*/false)` and assigns `GuestCtx->GameViewport = GuestViewport`.
  - **Never** assigns `GEngine->GameViewport`, **never** calls `CreateGameWindow()` / `CreateGameViewport()`, and **never** registers with Slate or `UEngine::ActiveViewports`. Thus `GuestViewport->Viewport == nullptr` and `GetGameViewportWidget()` is null.
  - Under `-game -nullrhi`, `FSlateApplication::Create()` still runs during boot (`LaunchEngineLoop.cpp:3120-3135`), so `UGameViewportClient::Init` works safely.
  - `ACalyxController::BeginPlay()` calls `SetInputMode(FInputModeGameOnly())`, which cleanly no-ops when `GetGameViewportWidget()` is invalid (`PlayerController.cpp:6452-6465`).
- Instead of `SetupInitialLocalPlayer` (which would register 19 duplicate `UConsole` output devices on `GLog`), `HuntClientGroup` calls `GuestGI->CreateInitialPlayer(Error)` directly.
  - Because each guest has its own `UGameInstance`, its sole `ULocalPlayer` receives `PrimaryPlatformUser`, matching `UInputDeviceLibrary::GetDefaultInputDevice()` passed by `RunHuntPilot` to `Controller->InputKey(...)` (satisfying `UInputSettings::bFilterInputByPlatformUser` in `PlayerController.cpp:2421`).
  - OS keyboard/mouse events only target `GEngine->GameViewport` (main client), never guest viewports.

### 2.3 Connection, Tick Driving, and Static Package Path Remapping
- **Connection (`127.0.0.1:<Port>`):**
  - Port is resolved from the main client world's active `UNetDriver->ServerConnection` (`GetAddrPort()` / `URL.Port`), falling back to `LastRemoteURL.Port` / `LastURL.Port`, `-HuntPort=<port>`, and finally `17857`.
  - If the main client's connected host is non-empty and not loopback (`127.0.0.1`, `::1`, `localhost`), `HuntClientGroup` refuses to launch any guest clients.
  - Every guest dials `FURL(nullptr, "127.0.0.1:<Port>", TRAVEL_Absolute)` via `GEngine->Browse(*GuestCtx, ConnectURL, Error)` -> creates `UPendingNetGame` + `UIpNetDriver` (`NAME_PendingNetDriver`) -> binds an ephemeral loopback UDP socket (respecting `-multihome=127.0.0.1`) -> performs full `NMT_Hello` / `NMT_Challenge` / `NMT_Login` / `NMT_Welcome` / `LoadMap` / `NMT_Join` handshake.
- **Native Engine Ticking:**
  - `UGameEngine::Tick` (`GameEngine.cpp:1884-2050`) natively iterates every `FWorldContext` in `GEngine->WorldList`, setting `GWorld = Context.World()`, calling `TickWorldTravel(Context, DeltaSeconds)` (pumping `PendingNetGame` and running `LoadMap` + `MovePendingLevel` + `SendJoin`), calling `Context.World()->Tick(LEVELTICK_All, DeltaSeconds)` (pumping `UNetDriver` dispatch/flush and `APlayerController::PlayerTick` -> `TickPlayerInput` -> `PreProcessInput` -> `RunHuntPilot` -> `PostProcessInput`), restoring `GWorld`, and running end-of-frame updates — while only ticking/redrawing `GEngine->GameViewport` (main client).
- **WorldList Mutation Safety:**
  - `TickHuntClientGroup` is invoked from `ACalyxController::PreProcessInput` (which runs *inside* `UGameEngine::Tick`'s `WorldList` loop). Therefore `TickHuntClientGroup` never mutates `GEngine->WorldList` directly; all guest `CreateNewWorldContext` / `Browse` / `DestroyWorldContext` calls execute in `FCoreDelegates::OnBeginFrame` (`LaunchEngineLoop.cpp:5836`, strictly before `GEngine->Tick()`).
- **Outgoing NetGUID Package Remapping (`RenamedStartupActors`):**
  - On **incoming** replication (`bReading == true`), `UGameEngine::NetworkRemapPath` (`GameEngine.cpp:1468-1515`) remaps `/Game/Calyx/Clearing` -> `/Game/Calyx/UEDPIE_<k>_Clearing` automatically.
  - On **outgoing** writes (`bReading == false`), `UGameEngine::NetworkRemapPath` returns `false` (`GameEngine.cpp:1430`), and a dedicated server with `WorldList.Num() == 1` does not strip PIE prefixes on read (`GameEngine.cpp:1474`).
  - To prevent `Unable to resolve default guid from client` warnings when a guest references static level collision (such as `ACalyxClearing.Ground` in `ServerMovePacked`) before server export, `HandlePostLoadMap` registers `NetDriver->RenamedStartupActors.Add("/Game/Calyx/UEDPIE_<k>_Clearing", "/Game/Calyx/Clearing")`, which `UPackageMapClient::InternalWriteObject` (`PackageMapClient.cpp:983-990`) applies before serializing the package path.

---

## 3. CLI Contract, Integration API, and Safety Limits

### 3.1 CLI Flags (Opt-In Only)
- Requires **`-HuntTest`** and **`-HuntExtraClients=N`** (`1..19`). Without both, `HuntClientGroup` latches disabled on the first check and does nothing.
- Optional fallback port: **`-HuntPort=17857`** (used only if the main client's active `UNetDriver` has no valid remote port; actual port from the main world's driver takes precedence so guests always join the same server).
- Always pass `-multihome=127.0.0.1` on the client process as in existing `local_runtime.py`.

### 3.2 Parent Integration Hooks
1. **Top of `ACalyxController::PreProcessInput(const float Dt, const bool bPaused)`:**
   ```cpp
   TickHuntClientGroup(this, Dt);
   ```
   - Guest controllers hit `IsHuntGuestWorld(GetWorld())` and return immediately; only the main client initializes and advances the group.
2. **World-specific telemetry, screenshots, and shutdown (owned by parent):**
   - Use `IsHuntGuestWorld(World)` (and optional `GetHuntGuestClientIndex(World)` returning `1..19` for guests, `0` for main) to:
     - Route each world's `FCalyxTelemetry::Event(World, ...)` to its own `.jsonl` file (e.g., `client1.jsonl` for main, `client2..20.jsonl` for guest indices `1..19`, or tag/filter as needed).
     - Gate `FScreenshotRequest::RequestScreenshot(...)` so only `!IsHuntGuestWorld(GetWorld())` requests screenshots.
     - Gate `FCalyxTelemetry::Close()` and `FPlatformMisc::RequestExit(false)` so only the main client (`!IsHuntGuestWorld(GetWorld())`) terminates the process (ideally after confirming guests have also reached `done` or the hunt duration elapsed).

### 3.3 Teardown & Explicit Safety Limits
- **Normal process exit:** When `FPlatformMisc::RequestExit(false)` runs, `HandleWorldBeginTearDown` unbinds `OnBeginFrame` / `PostLoadMapWithWorld` without mutating `WorldList`, allowing `UGameEngine::PreExit()` (`GameEngine.cpp:1357-1399`) to cleanly tear down every world, net driver, and `UGameInstance` in `WorldList`. `FCoreDelegates::OnPreExit` clears static tracking state.
- **Mid-session disconnect / explicit `ShutdownHuntClientGroup()`:** Defers teardown to the next `OnBeginFrame` (outside `WorldList` iteration), running `CancelPending` -> `BeginTearingDown` -> `ShutdownWorldNetDriver` -> flush streaming -> `EndPlay(Quit)` -> `GameInstance->Shutdown()` -> `CleanupWorld` -> `WorldDestroyed` -> `RemoveFromRoot` -> `DestroyWorldContext` -> `Viewport->DetachViewportClient()` in reverse slot order.
- **Safety limits:**
  - `MaxExtraClients = 19`, `MaxTotalWorldContexts = 20`.
  - Loopback-only enforcement on both main connection host and hardcoded `127.0.0.1:<Port>` guest URLs.
  - Staggered launch (`0.20 s` interval, max `2` concurrent `PendingNetGame` handshakes/loads) to prevent `LoadMap` -> `TrimMemory` GC stampedes.
  - Per-guest connect timeout (`25 s`), bounded retry (`1` retry before `GoTime`).
  - Free-RAM floor (`1024 MiB` via `FPlatformMemory::GetStats().AvailablePhysical`): halts spawning additional guests before host memory exhaustion.

---

## 4. Runtime Verification Checklist & Known Trade-Offs

Because this implementation was audited against UE 5.9 source without building or launching binaries, the parent integration step should verify:
1. **Build:** Compile `CalyxEditor` with `HuntClientGroup.{h,cpp}` and verify zero warnings/errors.
2. **Socket isolation:** Run with `-HuntTest -HuntPlayers=4 -HuntExtraClients=3` first, then scale to `-HuntPlayers=20 -HuntExtraClients=19`. Confirm `sockets.txt` / `endpoints.json` shows 1 server UDP socket on `127.0.0.1:17857` and `N` independent ephemeral client UDP sockets on `127.0.0.1:<ephemeral>`, with zero non-loopback sockets and zero extra listening ports.
3. **Replication & movement:** Confirm server and client logs contain no `Unable to resolve default guid from client` warnings and `check-hunt.mjs` passes all agreement checks (`logs_complete`, `spawn_and_spread`, `hound_health_agreement`, `jaw_break_agreement`, `hound_death_agreement`, `weapon_swap_agreement`, `mantle_claim_and_toggle_agreement`, `sockets_loopback`).
4. **CPU / memory scaling:** Note that `ACalyxClearing::BeginPlay()` still registers foliage/rock HISM components on `NM_Client` even under `-nullrhi` (assets are shared and no GPU resources are created, but each world still holds its own scene/physics/actor state). If a single process running 20 worlds becomes CPU-bound (low tick rate / frame hitches), the **recommended scaling configuration** is **2–4 processes × 5–10 clients each** (e.g., 1 rendered main client + 3 headless processes each with `-HuntExtraClients=5..6`, using ~4–6 GB total RAM instead of ~30 GB while preserving 20 truly independent client worlds and 20 independent loopback UDP connections).

---

## 5. Plan B Note (Not Used Here — Clearly Labeled)

If a future UE runtime edge case ever blocked independent `FWorldContext`s inside one process:
- **Do NOT present UE splitscreen (`CreateLocalPlayer` + `ULocalPlayer::SendSplitJoin`) as independent client connections.** Splitscreen players share a single `UWorld`, a single `UIpNetDriver`, and a single UDP socket (`UChildConnection` multiplexed over one `UNetConnection`). That does not exercise 20 independent loopback sockets, 20 independent `UWorld` replication graphs, or independent packet loss/latency per client.
- If a single-process split-connection fallback were ever explicitly requested as a separate non-independent stress mode, it would be labeled `split-connection (shared socket/world)` rather than independent clients. For true independent loopback connections on a 32 GB host, **multi-world grouping (`HuntClientGroup`) across 1–4 processes** is the right architecture.
