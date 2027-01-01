#include "HuntClientGroup.h"

#include "Calyx.h"
#include "CalyxWorld.h"

#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/PendingNetGame.h"
#include "Engine/World.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace
{
// Explicit safety limits
constexpr int32 MaxExtraClients = 19;               // 1 main + up to 19 guests = 20 total (matches MaxPlayers=20)
constexpr int32 MaxTotalWorldContexts = 20;         // Hard cap on FWorldContexts in one process
constexpr int32 DefaultHuntPort = 17857;            // Fallback loopback port when driver/CLI omit one
constexpr float SpawnStaggerSeconds = 0.20f;        // Pace guest connects to avoid LoadMap/TrimMemory GC stampedes
constexpr int32 MaxConcurrentPendingLoads = 2;      // Bound simultaneous PendingNetGame handshakes / map loads
constexpr double ConnectTimeoutSeconds = 25.0;      // Timeout for a guest to reach loaded client state
constexpr int32 MaxConnectRetries = 1;              // Bounded retry count per guest before GoTime
constexpr uint64 MinAvailablePhysicalMiB = 1024;    // Stop adding guests if free host RAM drops below 1 GiB

enum class EGuestState : uint8
{
	Connecting,
	LoadedWaitingController,
	Active,
	Failed
};

struct FGuestClientSlot
{
	int32 GuestIndex = 0;       // 1..MaxExtraClients
	int32 PIEInstanceId = INDEX_NONE;
	FName ContextHandle = NAME_None;
	TWeakObjectPtr<UGameInstance> GameInstance;
	TWeakObjectPtr<UGameViewportClient> ViewportClient;
	TWeakObjectPtr<UWorld> World;
	EGuestState State = EGuestState::Connecting;
	double CreatedAtWall = 0.0;
	int32 RetryCount = 0;
	bool bLoggedActive = false;
	bool bAppliedPackageRemap = false;
};

struct FHuntClientGroupState
{
	bool bEvaluatedCli = false;
	bool bDisabled = false;
	bool bInitialized = false;
	bool bShuttingDown = false;
	bool bPendingTeardownAll = false;
	bool bInGroupMutation = false;
	bool bProfileGroupMode = false;

	int32 DesiredExtraClients = 0;
	int32 NextGuestIndexToSpawn = 1;
	int32 TargetPort = DefaultHuntPort;

	TWeakObjectPtr<UWorld> MainWorld;
	FName MainContextHandle = NAME_None;
	double LastSpawnWall = -1000.0;
	double LastMainTickWall = 0.0;
	bool bMainConnected = false;

	TArray<FGuestClientSlot> Guests;

	FDelegateHandle BeginFrameHandle;
	FDelegateHandle PostLoadMapHandle;
	FDelegateHandle WorldBeginTearDownHandle;
	FDelegateHandle CorePreExitHandle;
};

FHuntClientGroupState& GetGroupState()
{
	static FHuntClientGroupState State;
	return State;
}

struct FScopedRestoreGWorld
{
	UWorld* SavedWorld = GWorld;
	~FScopedRestoreGWorld()
	{
		GWorld = SavedWorld;
	}
};

bool IsLoopbackHostString(const FString& InHost)
{
	FString Host = InHost;
	Host.TrimStartAndEndInline();
	if (Host.IsEmpty())
	{
		return false;
	}
	if (Host.StartsWith(TEXT("[")) && Host.EndsWith(TEXT("]")) && Host.Len() >= 2)
	{
		Host = Host.Mid(1, Host.Len() - 2);
	}
	// Strip ":port" for IPv4/hostname inputs; leave IPv6 literals containing "::" intact.
	int32 ColonIdx = INDEX_NONE;
	if (!Host.Contains(TEXT("::")) && Host.FindLastChar(TEXT(':'), ColonIdx))
	{
		Host = Host.Left(ColonIdx);
	}
	return Host.Equals(TEXT("127.0.0.1"), ESearchCase::IgnoreCase)
		|| Host.Equals(TEXT("::1"), ESearchCase::IgnoreCase)
		|| Host.Equals(TEXT("localhost"), ESearchCase::IgnoreCase);
}

bool IsValidPort(int32 Port)
{
	return Port > 0 && Port <= 65535;
}

/**
 * Resolves the loopback port from the main client's active NetDriver first,
 * falling back to URL metadata, `-HuntPort=<port>`, and DefaultHuntPort (17857).
 * Returns false if the main client is connected to a non-loopback host.
 */
bool ResolveLoopbackTargetPort(const UWorld* MainWorld, const FWorldContext& MainCtx, int32& OutPort)
{
	OutPort = 0;

	if (const UNetDriver* NetDriver = MainWorld ? MainWorld->GetNetDriver() : nullptr)
	{
		if (UNetConnection* ServerConn = NetDriver->ServerConnection.Get())
		{
			const FString RemoteAddrStr = ServerConn->LowLevelGetRemoteAddress(false);
			if (!RemoteAddrStr.IsEmpty() && !IsLoopbackHostString(RemoteAddrStr))
			{
				UE_LOG(LogCalyx, Error, TEXT("HuntClientGroup: refusing to launch guest clients; main connection remote address '%s' is not loopback."), *RemoteAddrStr);
				return false;
			}
			if (!ServerConn->URL.Host.IsEmpty() && !IsLoopbackHostString(ServerConn->URL.Host))
			{
				UE_LOG(LogCalyx, Error, TEXT("HuntClientGroup: refusing to launch guest clients; main connection URL host '%s' is not loopback."), *ServerConn->URL.Host);
				return false;
			}

			const int32 DriverPort = ServerConn->GetAddrPort();
			if (IsValidPort(DriverPort))
			{
				OutPort = DriverPort;
			}
			else if (IsValidPort(ServerConn->URL.Port))
			{
				OutPort = ServerConn->URL.Port;
			}
		}
	}

	if (!MainCtx.LastRemoteURL.Host.IsEmpty() && !IsLoopbackHostString(MainCtx.LastRemoteURL.Host))
	{
		UE_LOG(LogCalyx, Error, TEXT("HuntClientGroup: refusing to launch guest clients; main LastRemoteURL host '%s' is not loopback."), *MainCtx.LastRemoteURL.Host);
		return false;
	}
	if (!IsValidPort(OutPort) && IsValidPort(MainCtx.LastRemoteURL.Port))
	{
		OutPort = MainCtx.LastRemoteURL.Port;
	}
	if (!IsValidPort(OutPort) && IsValidPort(MainCtx.LastURL.Port))
	{
		OutPort = MainCtx.LastURL.Port;
	}

	int32 CliPort = 0;
	const bool bHasCliPort = FParse::Value(FCommandLine::Get(), TEXT("HuntPort="), CliPort) && IsValidPort(CliPort);
	if (!IsValidPort(OutPort))
	{
		OutPort = bHasCliPort ? CliPort : DefaultHuntPort;
	}
	else if (bHasCliPort && CliPort != OutPort)
	{
		UE_LOG(LogCalyx, Warning, TEXT("HuntClientGroup: -HuntPort=%d differs from main NetDriver port %d; using main NetDriver port %d."), CliPort, OutPort, OutPort);
	}

	return IsValidPort(OutPort);
}

int32 AllocateUniquePIEInstanceId(int32 PreferredId)
{
	int32 Candidate = FMath::Max(PreferredId, 1);
	if (!GEngine)
	{
		return Candidate;
	}

	const TIndirectArray<FWorldContext>& Contexts = GEngine->GetWorldContexts();
	for (int32 Attempt = 0; Attempt < 64; ++Attempt)
	{
		bool bInUse = false;
		for (const FWorldContext& Ctx : Contexts)
		{
			if (Ctx.PIEInstance == Candidate)
			{
				bInUse = true;
				break;
			}
		}
		if (!bInUse)
		{
			return Candidate;
		}
		++Candidate;
	}
	return Candidate;
}

/**
 * Registers the guest world's PIE-prefixed package name in UNetDriver::RenamedStartupActors
 * so outgoing client->server default-NetGUID writes (e.g. MovementBase on static map
 * collision in UPackageMapClient::InternalWriteObject) strip the UEDPIE_<k>_ prefix.
 * Incoming server->client paths are already remapped by UGameEngine::NetworkRemapPath.
 */
void ApplyGuestPackageWriteRemap(FGuestClientSlot& Slot, UWorld* GuestWorld)
{
	if (!GuestWorld)
	{
		return;
	}
	UNetDriver* NetDriver = GuestWorld->GetNetDriver();
	if (!NetDriver)
	{
		return;
	}

	if (const UPackage* WorldPackage = GuestWorld->GetOutermost())
	{
		const FString PrefixedPkgName = WorldPackage->GetName();
		const FString StrippedPkgName = UWorld::RemovePIEPrefix(PrefixedPkgName);
		if (!StrippedPkgName.IsEmpty() && !StrippedPkgName.Equals(PrefixedPkgName, ESearchCase::CaseSensitive))
		{
			NetDriver->RenamedStartupActors.Add(FName(*PrefixedPkgName), FName(*StrippedPkgName));
		}
	}

	const FString WorldName = GuestWorld->GetName();
	const FString StrippedWorldName = UWorld::RemovePIEPrefix(WorldName);
	if (!StrippedWorldName.IsEmpty() && !StrippedWorldName.Equals(WorldName, ESearchCase::CaseSensitive))
	{
		NetDriver->RenamedStartupActors.Add(FName(*WorldName), FName(*StrippedWorldName));
	}

	Slot.bAppliedPackageRemap = true;
}

void UnbindGroupDelegates(FHuntClientGroupState& State)
{
	if (State.BeginFrameHandle.IsValid())
	{
		FCoreDelegates::OnBeginFrame.Remove(State.BeginFrameHandle);
		State.BeginFrameHandle.Reset();
	}
	if (State.PostLoadMapHandle.IsValid())
	{
		FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(State.PostLoadMapHandle);
		State.PostLoadMapHandle.Reset();
	}
	if (State.WorldBeginTearDownHandle.IsValid())
	{
		FWorldDelegates::OnWorldBeginTearDown.Remove(State.WorldBeginTearDownHandle);
		State.WorldBeginTearDownHandle.Reset();
	}
	if (State.CorePreExitHandle.IsValid())
	{
		FCoreDelegates::OnPreExit.Remove(State.CorePreExitHandle);
		State.CorePreExitHandle.Reset();
	}
}

/**
 * Tears down a single guest world context cleanly.
 * MUST ONLY be called outside UGameEngine::Tick / UGameEngine::PreExit WorldList iteration
 * (e.g. from FCoreDelegates::OnBeginFrame).
 */
void TeardownGuestSlot(FGuestClientSlot& Slot)
{
	if (!GEngine || Slot.ContextHandle.IsNone())
	{
		return;
	}

	FScopedRestoreGWorld RestoreGWorld;
	FWorldContext* Ctx = GEngine->GetWorldContextFromHandle(Slot.ContextHandle);
	if (!Ctx)
	{
		Slot.ContextHandle = NAME_None;
		Slot.World.Reset();
		Slot.GameInstance.Reset();
		Slot.ViewportClient.Reset();
		return;
	}

	UWorld* GuestWorld = Ctx->World();
	if (GuestWorld && Ctx->PendingNetGame) GEngine->CancelPending(GuestWorld);
	UGameInstance* GuestGI = Ctx->OwningGameInstance;
	UGameViewportClient* GuestViewport = Ctx->GameViewport;

	if (GuestWorld)
	{
		GuestWorld->BeginTearingDown();
		GEngine->ShutdownWorldNetDriver(GuestWorld);

		GuestWorld->bIsLevelStreamingFrozen = false;
		GuestWorld->SetShouldForceUnloadStreamingLevels(true);
		GuestWorld->FlushLevelStreaming(EFlushLevelStreamingType::Visibility);

		GuestWorld->EndPlay(EEndPlayReason::Quit);

		if (GuestGI)
		{
			GuestGI->Shutdown();
		}

		GuestWorld->CleanupWorld();
		GEngine->WorldDestroyed(GuestWorld);
		GuestWorld->RemoveFromRoot();

		// Destroys WorldContext, nulls ExternalReferences (including GuestViewport->World),
		// and removes it from GEngine->WorldList.
		GEngine->DestroyWorldContext(GuestWorld);
	}
	else if (GuestGI)
	{
		GuestGI->Shutdown();
	}

	if (GuestViewport)
	{
		GuestViewport->DetachViewportClient();
	}

	UE_LOG(LogCalyx, Display, TEXT("HuntClientGroup: tore down guest %d (PIEInstance=%d)."), Slot.GuestIndex, Slot.PIEInstanceId);

	Slot.ContextHandle = NAME_None;
	Slot.World.Reset();
	Slot.GameInstance.Reset();
	Slot.ViewportClient.Reset();
}

void TeardownAllGuests(FHuntClientGroupState& State)
{
	if (State.bInGroupMutation)
	{
		State.bPendingTeardownAll = true;
		return;
	}

	TGuardValue<bool> MutationGuard(State.bInGroupMutation, true);
	State.bPendingTeardownAll = false;

	for (int32 Idx = State.Guests.Num() - 1; Idx >= 0; --Idx)
	{
		TeardownGuestSlot(State.Guests[Idx]);
	}
	State.Guests.Reset();
}

bool HasEnoughMemoryForAnotherGuest()
{
	const FPlatformMemoryStats Stats = FPlatformMemory::GetStats();
	const uint64 AvailableMiB = Stats.AvailablePhysical / (1024ULL * 1024ULL);
	if (AvailableMiB < MinAvailablePhysicalMiB)
	{
		UE_LOG(LogCalyx, Warning, TEXT("HuntClientGroup: stopping guest spawn because available physical memory is %llu MiB (< %llu MiB safety floor)."), AvailableMiB, MinAvailablePhysicalMiB);
		return false;
	}
	return true;
}

bool InitiateGuestBrowse(FWorldContext& GuestCtx, int32 TargetPort, int32 GuestIndex, FString& OutError)
{
	// Strictly hardcoded IPv4 loopback; never accept or dial non-loopback hosts.
	const FString LoopbackUrlText = FString::Printf(TEXT("127.0.0.1:%d"), TargetPort);
	const FURL ConnectURL(nullptr, *LoopbackUrlText, TRAVEL_Absolute);
	if (!ConnectURL.Valid || !ConnectURL.Host.Equals(TEXT("127.0.0.1")) || ConnectURL.Port != TargetPort || ConnectURL.IsLocalInternal() || !ConnectURL.IsInternal())
	{
		OutError = FString::Printf(TEXT("invalid loopback URL '%s'"), *LoopbackUrlText);
		return false;
	}

	const EBrowseReturnVal::Type BrowseResult = GEngine->Browse(GuestCtx, ConnectURL, OutError);
	if (BrowseResult != EBrowseReturnVal::Pending)
	{
		UE_LOG(LogCalyx, Warning, TEXT("HuntClientGroup: guest %d Browse('%s') returned %d (%s)."), GuestIndex, *LoopbackUrlText, static_cast<int32>(BrowseResult), *OutError);
		return false;
	}
	return true;
}

/**
 * Creates one independent guest UGameInstance + FWorldContext + headless
 * UGameViewportClient + ULocalPlayer and initiates a loopback Browse to
 * 127.0.0.1:<TargetPort>. Must be called from OnBeginFrame (outside WorldList tick).
 */
bool SpawnAndConnectGuest(FHuntClientGroupState& State, int32 GuestIndex)
{
	if (!GEngine || State.bShuttingDown || IsEngineExitRequested())
	{
		return false;
	}
	if (GEngine->GetWorldContexts().Num() >= MaxTotalWorldContexts)
	{
		UE_LOG(LogCalyx, Warning, TEXT("HuntClientGroup: reached MaxTotalWorldContexts (%d); not spawning guest %d."), MaxTotalWorldContexts, GuestIndex);
		return false;
	}
	if (!HasEnoughMemoryForAnotherGuest())
	{
		return false;
	}

	TGuardValue<bool> MutationGuard(State.bInGroupMutation, true);
	FScopedRestoreGWorld RestoreGWorld;

	UClass* GameInstanceClass = UGameInstance::StaticClass();
	if (const UWorld* MainW = State.MainWorld.Get())
	{
		if (const UGameInstance* MainGI = MainW->GetGameInstance())
		{
			GameInstanceClass = MainGI->GetClass();
		}
	}

	UGameInstance* GuestGI = NewObject<UGameInstance>(GEngine, GameInstanceClass);
	if (!GuestGI)
	{
		UE_LOG(LogCalyx, Error, TEXT("HuntClientGroup: failed to allocate UGameInstance for guest %d."), GuestIndex);
		return false;
	}

	const FName DummyWorldName(*FString::Printf(TEXT("HuntGuest_%d"), GuestIndex));
	GuestGI->InitializeStandalone(DummyWorldName);

	FWorldContext* GuestCtx = GuestGI->GetWorldContext();
	if (!GuestCtx || !GuestCtx->World())
	{
		UE_LOG(LogCalyx, Error, TEXT("HuntClientGroup: InitializeStandalone produced null WorldContext/World for guest %d."), GuestIndex);
		GuestGI->Shutdown();
		return false;
	}

	// Unique positive PIEInstance triggers UEngine::LoadMap's supported multi-world
	// EWorldType::Game path (CreatePIEWorldByLoadingFromPackage) so each guest loads
	// an isolated /Game/.../UEDPIE_<k>_Clearing package without colliding with main.
	const int32 PIEInstanceId = AllocateUniquePIEInstanceId(GuestIndex);
	GuestCtx->PIEInstance = PIEInstanceId;
	GuestCtx->bIsPrimaryPIEInstance = false;

	// Attach a headless UGameViewportClient (no SWindow, no SViewport, no FSceneViewport,
	// never registered with Slate or GEngine->GameViewport). This keeps ULocalPlayer::GetWorld(),
	// ULocalPlayer::GetGameInstance(), UEnhancedInputLocalPlayerSubsystem, and
	// UGameInstance::CreateLocalPlayer working cleanly with zero on-screen rendering.
	UClass* ViewportClass = GEngine->GameViewportClientClass ? GEngine->GameViewportClientClass.Get() : UGameViewportClient::StaticClass();
	UGameViewportClient* GuestViewport = NewObject<UGameViewportClient>(GEngine, ViewportClass);
	if (!GuestViewport)
	{
		UE_LOG(LogCalyx, Error, TEXT("HuntClientGroup: failed to allocate headless UGameViewportClient for guest %d."), GuestIndex);
		FGuestClientSlot TempSlot;
		TempSlot.GuestIndex = GuestIndex;
		TempSlot.PIEInstanceId = PIEInstanceId;
		TempSlot.ContextHandle = GuestCtx->ContextHandle;
		TeardownGuestSlot(TempSlot);
		return false;
	}

	GuestViewport->Init(*GuestCtx, GuestGI, /*bCreateNewAudioDevice=*/false);
	GuestCtx->GameViewport = GuestViewport;

	// Create the guest's single local player directly (avoids SetupInitialLocalPlayer's
	// extra UConsole registration on GLog). Because each guest has its own UGameInstance,
	// its ULocalPlayer receives PrimaryPlatformUser, matching UInputDeviceLibrary::GetDefaultInputDevice()
	// used by RunHuntPilot's normal Controller->InputKey path.
	FString PlayerError;
	ULocalPlayer* GuestLocalPlayer = GuestGI->CreateInitialPlayer(PlayerError);
	if (!GuestLocalPlayer)
	{
		UE_LOG(LogCalyx, Error, TEXT("HuntClientGroup: CreateInitialPlayer failed for guest %d: %s"), GuestIndex, *PlayerError);
		FGuestClientSlot TempSlot;
		TempSlot.GuestIndex = GuestIndex;
		TempSlot.PIEInstanceId = PIEInstanceId;
		TempSlot.ContextHandle = GuestCtx->ContextHandle;
		TeardownGuestSlot(TempSlot);
		return false;
	}

	// Register slot BEFORE Browse so IsHuntGuestWorld() is accurate for every callback.
	FGuestClientSlot& Slot = State.Guests.AddDefaulted_GetRef();
	Slot.GuestIndex = GuestIndex;
	Slot.PIEInstanceId = PIEInstanceId;
	Slot.ContextHandle = GuestCtx->ContextHandle;
	Slot.GameInstance = GuestGI;
	Slot.ViewportClient = GuestViewport;
	Slot.World = GuestCtx->World();
	Slot.State = EGuestState::Connecting;
	Slot.CreatedAtWall = FPlatformTime::Seconds();

	FString BrowseError;
	if (!InitiateGuestBrowse(*GuestCtx, State.TargetPort, GuestIndex, BrowseError))
	{
		TeardownGuestSlot(Slot);
		State.Guests.Pop();
		return false;
	}

	UE_LOG(LogCalyx, Display, TEXT("HuntClientGroup: launched guest %d/%d (Context=%s, PIEInstance=%d) connecting to 127.0.0.1:%d."),
		GuestIndex, State.DesiredExtraClients, *Slot.ContextHandle.ToString(), PIEInstanceId, State.TargetPort);
	return true;
}

void HandlePostLoadMap(UWorld* LoadedWorld)
{
	if (!LoadedWorld)
	{
		return;
	}

	FHuntClientGroupState& State = GetGroupState();
	if (State.Guests.IsEmpty())
	{
		return;
	}

	const UGameInstance* LoadedGI = LoadedWorld->GetGameInstance();
	const FWorldContext* LoadedCtx = GEngine ? GEngine->GetWorldContextFromWorld(LoadedWorld) : nullptr;

	for (FGuestClientSlot& Slot : State.Guests)
	{
		const bool bMatchesGI = (LoadedGI && Slot.GameInstance.Get() == LoadedGI);
		const bool bMatchesHandle = (LoadedCtx && !Slot.ContextHandle.IsNone() && LoadedCtx->ContextHandle == Slot.ContextHandle);
		if (bMatchesGI || bMatchesHandle)
		{
			Slot.World = LoadedWorld;
			if (LoadedWorld->GetNetMode() == NM_Client)
			{
				Slot.State = EGuestState::LoadedWaitingController;
				ApplyGuestPackageWriteRemap(Slot, LoadedWorld);
			}
			UE_LOG(LogCalyx, Display, TEXT("HuntClientGroup: guest %d loaded map '%s' (NetMode=%d, Pkg='%s')."),
				Slot.GuestIndex,
				*LoadedWorld->GetMapName(),
				static_cast<int32>(LoadedWorld->GetNetMode()),
				LoadedWorld->GetOutermost() ? *LoadedWorld->GetOutermost()->GetName() : TEXT("null"));
			return;
		}
	}
}

void HandleWorldBeginTearDown(UWorld* World)
{
	FHuntClientGroupState& State = GetGroupState();
	if (!State.bInitialized || !World)
	{
		return;
	}

	if (World == State.MainWorld.Get())
	{
		State.bShuttingDown = true;

		if (IsEngineExitRequested())
		{
			// UGameEngine::PreExit() is already iterating WorldList to shut down every
			// world and GameInstance; do not mutate WorldList here.
			if (State.BeginFrameHandle.IsValid())
			{
				FCoreDelegates::OnBeginFrame.Remove(State.BeginFrameHandle);
				State.BeginFrameHandle.Reset();
			}
			if (State.PostLoadMapHandle.IsValid())
			{
				FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(State.PostLoadMapHandle);
				State.PostLoadMapHandle.Reset();
			}
		}
		else
		{
			// Main world is transitioning or disconnecting while engine stays alive:
			// defer guest teardown to the next OnBeginFrame (outside WorldList iteration).
			State.bPendingTeardownAll = true;
		}
	}
}

void HandleCorePreExit()
{
	FHuntClientGroupState& State = GetGroupState();
	State.bShuttingDown = true;
	UnbindGroupDelegates(State);
	State.Guests.Reset();
	State.MainWorld.Reset();
	State.MainContextHandle = NAME_None;
}

bool IsMainGoTimeActive(const FHuntClientGroupState& State)
{
	if (const UWorld* MainW = State.MainWorld.Get())
	{
		if (const ACalyxGameState* GS = MainW->GetGameState<ACalyxGameState>())
		{
			return GS->GoTime > 0.0;
		}
	}
	return false;
}

void PumpGroupOnBeginFrame()
{
	FHuntClientGroupState& State = GetGroupState();
	if (!State.bInitialized || State.bInGroupMutation)
	{
		return;
	}

	if (IsEngineExitRequested())
	{
		State.bShuttingDown = true;
		return;
	}

	if (State.bPendingTeardownAll)
	{
		TeardownAllGuests(State);
		if (State.bShuttingDown)
		{
			UnbindGroupDelegates(State);
		}
		return;
	}

	if (State.bShuttingDown || !GEngine)
	{
		return;
	}

	const UWorld* MainW = State.MainWorld.Get();
	if (!MainW || MainW->bIsTearingDown)
	{
		State.bShuttingDown = true;
		TeardownAllGuests(State);
		UnbindGroupDelegates(State);
		return;
	}

	const double Now = FPlatformTime::Seconds();
	const bool bGoTimeStarted = IsMainGoTimeActive(State);

	// 1. Monitor existing guests (package remap, active controller detection, bounded retry)
	int32 ConcurrentPending = 0;
	for (FGuestClientSlot& Slot : State.Guests)
	{
		FWorldContext* Ctx = GEngine->GetWorldContextFromHandle(Slot.ContextHandle);
		if (!Ctx)
		{
			Slot.State = EGuestState::Failed;
			continue;
		}

		UWorld* GuestWorld = Ctx->World();
		Slot.World = GuestWorld;

		if (Ctx->PendingNetGame != nullptr)
		{
			++ConcurrentPending;
			if ((Now - Slot.CreatedAtWall) > ConnectTimeoutSeconds)
			{
				UE_LOG(LogCalyx, Warning, TEXT("HuntClientGroup: guest %d timed out in PendingNetGame after %.1fs."), Slot.GuestIndex, Now - Slot.CreatedAtWall);
				if (GuestWorld) GEngine->CancelPending(GuestWorld);
				Slot.State = EGuestState::Failed;
			}
			continue;
		}

		if (GuestWorld && GuestWorld->GetNetMode() == NM_Client)
		{
			if (!Slot.bAppliedPackageRemap)
			{
				ApplyGuestPackageWriteRemap(Slot, GuestWorld);
			}

			if (const UGameInstance* GI = Slot.GameInstance.Get())
			{
				if (const ULocalPlayer* LP = GI->GetFirstGamePlayer())
				{
					if (const ACalyxController* PC = Cast<ACalyxController>(LP->PlayerController.Get()))
					{
						if (PC->IsLocalController())
						{
							Slot.State = EGuestState::Active;
							if (!Slot.bLoggedActive)
							{
								Slot.bLoggedActive = true;
								UE_LOG(LogCalyx, Display, TEXT("HuntClientGroup: guest %d active (controller=%s, elapsed=%.2fs)."),
									Slot.GuestIndex, *PC->GetName(), Now - Slot.CreatedAtWall);
							}
							continue;
						}
					}
				}
			}

			// Loaded map as NM_Client, still waiting for replicated ACalyxController
			if (Slot.State == EGuestState::Connecting)
			{
				Slot.State = EGuestState::LoadedWaitingController;
			}
			if ((Now - Slot.CreatedAtWall) > ConnectTimeoutSeconds)
			{
				UE_LOG(LogCalyx, Warning, TEXT("HuntClientGroup: guest %d timed out waiting for replicated ACalyxController."), Slot.GuestIndex);
				Slot.State = EGuestState::Failed;
			}
			continue;
		}

		// Neither PendingNetGame nor NM_Client: connection attempt failed or disconnected.
		if (Slot.State == EGuestState::Connecting && !bGoTimeStarted && Slot.RetryCount < MaxConnectRetries && State.bMainConnected)
		{
			++Slot.RetryCount;
			Slot.CreatedAtWall = Now;
			Slot.bAppliedPackageRemap = false;
			FString RetryError;
			UE_LOG(LogCalyx, Warning, TEXT("HuntClientGroup: guest %d did not connect; retrying (%d/%d) to 127.0.0.1:%d."),
				Slot.GuestIndex, Slot.RetryCount, MaxConnectRetries, State.TargetPort);
			if (InitiateGuestBrowse(*Ctx, State.TargetPort, Slot.GuestIndex, RetryError))
			{
				++ConcurrentPending;
			}
			else
			{
				Slot.State = EGuestState::Failed;
			}
		}
		else if (Slot.State != EGuestState::Failed)
		{
			UE_LOG(LogCalyx, Warning, TEXT("HuntClientGroup: guest %d left NM_Client state; marking failed (no further retries)."), Slot.GuestIndex);
			Slot.State = EGuestState::Failed;
		}
	}

	// 2. Staggered spawn of remaining guest worlds
	if (State.NextGuestIndexToSpawn <= State.DesiredExtraClients
		&& State.bMainConnected
		&& ConcurrentPending < MaxConcurrentPendingLoads
		&& (Now - State.LastSpawnWall) >= SpawnStaggerSeconds)
	{
		State.LastSpawnWall = Now;
		const int32 GuestIndex = State.NextGuestIndexToSpawn++;
		if (!SpawnAndConnectGuest(State, GuestIndex))
		{
			// Stop spawning further guests if memory floor or hard world cap was hit.
			if (GEngine->GetWorldContexts().Num() >= MaxTotalWorldContexts || !HasEnoughMemoryForAnotherGuest())
			{
				State.NextGuestIndexToSpawn = State.DesiredExtraClients + 1;
			}
		}
	}
}
} // namespace

void TickHuntClientGroup(ACalyxController* LocalController, float /*Dt*/)
{
	if (!LocalController || !LocalController->IsLocalController())
	{
		return;
	}

	UWorld* World = LocalController->GetWorld();
	if (!World)
	{
		return;
	}

	// Fast path: guest controllers must never initialize or advance the group.
	if (IsHuntGuestWorld(World))
	{
		return;
	}

	FHuntClientGroupState& State = GetGroupState();
	if (State.bDisabled || State.bShuttingDown || IsEngineExitRequested())
	{
		return;
	}

	// Evaluate opt-in CLI flags once.
	if (!State.bEvaluatedCli)
	{
		State.bEvaluatedCli = true;

		if (IsRunningDedicatedServer() || IsRunningCommandlet() || GIsEditor)
		{
			State.bDisabled = true;
			return;
		}

		const TCHAR* CmdLine = FCommandLine::Get();
		if (FParse::Param(CmdLine, TEXT("HuntTest")))
		{
			int32 RequestedExtra = 0;
			if (!FParse::Value(CmdLine, TEXT("HuntExtraClients="), RequestedExtra) || RequestedExtra <= 0)
			{
				State.bDisabled = true;
				return;
			}

			if (RequestedExtra > MaxExtraClients)
			{
				UE_LOG(LogCalyx, Warning, TEXT("HuntClientGroup: clamping -HuntExtraClients=%d to safety limit %d."), RequestedExtra, MaxExtraClients);
				RequestedExtra = MaxExtraClients;
			}

			State.DesiredExtraClients = RequestedExtra;
		}
#if WITH_EDITOR
		else if (FParse::Param(CmdLine, TEXT("CalyxProfileGroup"))
			&& FParse::Param(CmdLine, TEXT("nullrhi"))
			&& FParse::Param(CmdLine, TEXT("CalyxProfiles"))
			&& FParse::Param(CmdLine, TEXT("CalyxLocalGuests")))
		{
			// Grouped profile check starts with main (Role 1) + 1 initial guest (Role 2).
			// Role 3 (guest 2) is spawned late via RequestHuntClientGroupExtra(2) only after
			// the in-world late-observer milestone is reached.
			State.bProfileGroupMode = true;
			State.DesiredExtraClients = 1;
		}
		else if (FParse::Param(CmdLine, TEXT("CalyxPartyObserver"))
			&& FParse::Param(CmdLine, TEXT("nullrhi"))
			&& FParse::Param(CmdLine, TEXT("CalyxLocalGuests")))
		{
			State.DesiredExtraClients = 1;
		}
		else if (FParse::Param(CmdLine, TEXT("CalyxRoleGroup"))
			&& FParse::Param(CmdLine, TEXT("nullrhi"))
			&& FParse::Param(CmdLine, TEXT("CalyxProfiles"))
			&& FParse::Param(CmdLine, TEXT("CalyxLocalGuests")))
		{
			int32 Extra = 4;
			FParse::Value(CmdLine, TEXT("CalyxRoleExtra="), Extra);
			State.DesiredExtraClients = FMath::Clamp(Extra, 1, MaxExtraClients);
		}
#endif
		else
		{
			State.bDisabled = true;
			return;
		}
	}

	if (!GEngine || World->WorldType != EWorldType::Game || World->GetNetMode() != NM_Client)
	{
		return;
	}

	const FWorldContext* WorldCtx = GEngine->GetWorldContextFromWorld(World);
	if (!WorldCtx)
	{
		return;
	}

	if (!State.bInitialized)
	{
		// Only the primary standalone game client world (PIEInstance == INDEX_NONE and matching
		// GEngine->GameViewport when present) may initialize the group.
		if (WorldCtx->PIEInstance != INDEX_NONE)
		{
			return;
		}
		if (GEngine->GameViewport != nullptr && WorldCtx->GameViewport != GEngine->GameViewport)
		{
			return;
		}

		int32 ResolvedPort = 0;
		if (!ResolveLoopbackTargetPort(World, *WorldCtx, ResolvedPort))
		{
			State.bDisabled = true;
			return;
		}

		State.MainWorld = World;
		State.MainContextHandle = WorldCtx->ContextHandle;
		State.TargetPort = ResolvedPort;
		State.bInitialized = true;

		State.BeginFrameHandle = FCoreDelegates::OnBeginFrame.AddStatic(&PumpGroupOnBeginFrame);
		State.PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddStatic(&HandlePostLoadMap);
		State.WorldBeginTearDownHandle = FWorldDelegates::OnWorldBeginTearDown.AddStatic(&HandleWorldBeginTearDown);
		State.CorePreExitHandle = FCoreDelegates::OnPreExit.AddStatic(&HandleCorePreExit);

		UE_LOG(LogCalyx, Display, TEXT("HuntClientGroup: initialized on main world '%s' (Context=%s, profileGroup=%d); scheduling %d extra loopback client(s) to 127.0.0.1:%d."),
			*World->GetMapName(), *State.MainContextHandle.ToString(), State.bProfileGroupMode ? 1 : 0, State.DesiredExtraClients, State.TargetPort);
	}

	// Ensure only the locked-in main world advances the group heartbeat.
	if (World != State.MainWorld.Get() || WorldCtx->ContextHandle != State.MainContextHandle)
	{
		return;
	}

	State.LastMainTickWall = FPlatformTime::Seconds();
	const UNetDriver* MainDriver = World->GetNetDriver();
	const UNetConnection* MainServerConn = MainDriver ? MainDriver->ServerConnection.Get() : nullptr;
	State.bMainConnected = (MainServerConn != nullptr && MainServerConn->GetConnectionState() == USOCK_Open);
}

#if WITH_EDITOR
bool RequestHuntClientGroupExtra(int32 DesiredExtraCount)
{
	FHuntClientGroupState& State = GetGroupState();
	if (!State.bInitialized || !State.bProfileGroupMode || State.bDisabled || State.bShuttingDown || IsEngineExitRequested())
	{
		return false;
	}
	const int32 Clamped = FMath::Clamp(DesiredExtraCount, 1, MaxExtraClients);
	if (Clamped > State.DesiredExtraClients)
	{
		UE_LOG(LogCalyx, Display, TEXT("HuntClientGroup: raising profile group desired guests from %d to %d (late join requested)."),
			State.DesiredExtraClients, Clamped);
		State.DesiredExtraClients = Clamped;
	}
	return true;
}
#endif

bool IsHuntGuestWorld(const UWorld* World)
{
	return GetHuntGuestClientIndex(World) > 0;
}

int32 GetHuntGuestClientIndex(const UWorld* World)
{
	if (!World)
	{
		return 0;
	}

	const FHuntClientGroupState& State = GetGroupState();
	if (State.Guests.IsEmpty())
	{
		return 0;
	}

	const UGameInstance* WorldGI = World->GetGameInstance();
	for (const FGuestClientSlot& Slot : State.Guests)
	{
		if (Slot.World.Get() == World)
		{
			return Slot.GuestIndex;
		}
		if (WorldGI && Slot.GameInstance.Get() == WorldGI)
		{
			return Slot.GuestIndex;
		}
	}

	if (GEngine)
	{
		if (const FWorldContext* Ctx = GEngine->GetWorldContextFromWorld(World))
		{
			for (const FGuestClientSlot& Slot : State.Guests)
			{
				if (!Slot.ContextHandle.IsNone() && Ctx->ContextHandle == Slot.ContextHandle)
				{
					return Slot.GuestIndex;
				}
			}
		}
	}

	return 0;
}

void ShutdownHuntClientGroup()
{
	FHuntClientGroupState& State = GetGroupState();
	if (!State.bInitialized)
	{
		return;
	}

	State.bShuttingDown = true;
	State.bPendingTeardownAll = true;
}
