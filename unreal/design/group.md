# Many test clients in one process

`HuntClientGroup` lets one process hold up to 20 separate client worlds, so a 20-player check fits on one PC. The checks in `hunt.py` use it with `--worlds-per-process`. Results and limits are in [platform and hosting](../../docs/07-platform-and-hosting.md#evidence-so-far).

**Files:**
- `Calyx/Source/Calyx/HuntClientGroup.h`
- `Calyx/Source/Calyx/HuntClientGroup.cpp`

## 1. Why

On a 32 GB host, launching 20 separate headless `UnrealEditor-Cmd -game -nullrhi` processes consumes ~1.5 GB each (~30 GB), leaving almost no headroom for the server and OS.

Running up to 19 additional **truly independent client worlds** (`UGameInstance` + `FWorldContext` + `UWorld` + `UIpNetDriver` + loopback UDP socket) inside a single `-game -nullrhi` (or rendered `-game`) process is **supported by UE 5.9 APIs** without modifying engine code, global settings, or gameplay/input paths.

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

### 3.2 Where it is called
1. **Top of `ACalyxController::PreProcessInput(const float Dt, const bool bPaused)`:**
   ```cpp
   TickHuntClientGroup(this, Dt);
   ```
   - Guest controllers hit `IsHuntGuestWorld(GetWorld())` and return immediately; only the main client initializes and advances the group.
2. **World-specific telemetry, screenshots and shutdown:**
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

## 4. Limits

- Every guest world still registers the clearing's collision and holds its own scene and actors. If one process with 20 worlds runs slowly, use 2 to 4 processes with 5 to 10 worlds each.
- The server and client logs should contain no `Unable to resolve default guid from client` warnings.

## 5. Not split screen

Split-screen players share one world, one network driver and one socket. They do not test 20 separate connections, so do not use them in place of this.
