#include "CalyxWorld.h"
#include "CalyxFitting.h"
#include "CalyxCombatComponent.h"
#include "CalyxBowView.h"
#include "CalyxTrainingDummy.h"
#include "CalyxRouteCheck.h"
#include "CalyxValleyCheck.h"
#include "CalyxStrideCheck.h"
#include "CalyxSocial.h"
#include "CalyxGuestSession.h"
#include "CalyxSocialPanel.h"
#include "CalyxProfilePanel.h"
#include "CalyxJobPanel.h"
#include "CalyxActionMap.h"
#include "CalyxDesktop.h"
#include "CalyxDesktopCheck.h"
#include "CalyxLoopPlayCheck.h"
#include "CalyxProfileComponent.h"
#include "ReachTraversal.h"
#include "ReachNavigation.h"
#include "RelayLandmark.h"
#include "CalyxCharacter.h"
#include "CalyxPilot.h"
#include "HuntPilot.h"
#include "HuntBullPilot.h"
#include "HuntClientGroup.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "ScrapHound.h"
#include "SunreachCamp.h"
#include "ReachMachine.h"
#include "ReachMachineCheck.h"
#include "WestReach.h"
#include "CalyxPartyCheck.h"
#include "CalyxProfileCheck.h"
#include "CalyxArmoryCheck.h"
#include "CalyxRoleCheck.h"
#include "CalyxHuntSaveCheck.h"
#include "CalyxBullSaveCheck.h"
#include "CalyxWardrobeCheck.h"
#include "BellowBull.h"
#include "BullCheck.h"
#include "HuntPlayerComponent.h"
#include "AssetCompilingManager.h"
#include "UnrealClient.h"
#include "Calyx.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Net/UnrealNetwork.h"
#include "Serialization/Archive.h"
#include "TimerManager.h"

// ---------------------------------------------------------------- telemetry

static TUniquePtr<FArchive>& LogFile()
{
	static TUniquePtr<FArchive> File;
	static bool bTried = false;
	if (!bTried)
	{
		bTried = true;
		FString Path;
		if (FParse::Value(FCommandLine::Get(), TEXT("CalyxLog="), Path)) File.Reset(IFileManager::Get().CreateFileWriter(*Path, FILEWRITE_AllowRead));
	}
	return File;
}
bool FCalyxTelemetry::On() { return LogFile().IsValid(); }
static TMap<int32, TUniquePtr<FArchive>>& GuestLogs()
{
	static TMap<int32, TUniquePtr<FArchive>> Logs;
	return Logs;
}
void FCalyxTelemetry::Close()
{
	GuestLogs().Reset();
	LogFile().Reset();
}

static void WriteEvent(const UWorld* World, const FString& Text)
{
	FArchive* Out = LogFile().Get();
	const int32 Guest = GetHuntGuestClientIndex(World);
	if (Guest > 0)
	{
		// Each independent network world has its own timeline, even when clients share a process.
		auto& Stream = GuestLogs().FindOrAdd(Guest);
		if (!Stream)
		{
			FString Parent;
			int32 First = 2;
			FParse::Value(FCommandLine::Get(), TEXT("HuntFirstExtra="), First);
			if (!FParse::Value(FCommandLine::Get(), TEXT("CalyxLog="), Parent)) return;
			const FString File = FPaths::GetPath(Parent) / FString::Printf(TEXT("client%d.jsonl"), First + Guest - 1);
			Stream.Reset(IFileManager::Get().CreateFileWriter(*File, FILEWRITE_AllowRead));
		}
		Out = Stream.Get();
	}
	if (!Out) return;
	FTCHARToUTF8 U(*(Text + TEXT("\n")));
	Out->Serialize((void*)U.Get(), U.Length());
}
void FCalyxTelemetry::Event(const UWorld* World, const TCHAR* Kind, const FString& Fields)
{
	if (!On() || !World) return;
	const ACalyxGameState* G = World->GetGameState<ACalyxGameState>();
	const double T = G && G->GoTime > 0 ? G->GetServerWorldTimeSeconds() - G->GoTime : -1;
	// "wall" is the machine's performance counter, so all three processes share one clock.
	WriteEvent(World, FString::Printf(TEXT("{\"ev\":\"%s\",\"t\":%.3f,\"wall\":%.4f,%s}"), Kind, T, FPlatformTime::Seconds(), *Fields));
}

static UStaticMesh* CalyxMesh(const TCHAR* Name) { return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Calyx/Meshes/%s.%s"), Name, Name)); }

// ---------------------------------------------------------------- practice post

ACalyxPost::ACalyxPost()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(30.f);
	Solid = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Solid"));
	Solid->InitCapsuleSize(26.f, 100.f);
	Solid->SetCollisionProfileName(TEXT("BlockAll"));
	Solid->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Solid);
	Hinge = CreateDefaultSubobject<USceneComponent>(TEXT("Hinge"));
	Hinge->SetupAttachment(Solid);
	Hinge->SetRelativeLocation(FVector(0, 0, -100));
	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(Hinge);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void ACalyxPost::BeginPlay()
{
	Super::BeginPlay();
	// The old map contains a placed training target. Keep it only for the baseline replay.
	if (!FParse::Param(FCommandLine::Get(), TEXT("CalyxPilot")))
	{
		SetActorEnableCollision(false);
		SetActorHiddenInGame(true);
		SetActorTickEnabled(false);
		if (HasAuthority()) Destroy();
		return;
	}
	if (!IsNetMode(NM_DedicatedServer)) Body->SetStaticMesh(CalyxMesh(TEXT("SM_PracticePost")));
}

void ACalyxPost::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACalyxPost, Hp);
	DOREPLIFETIME(ACalyxPost, HitDir);
}

void ACalyxPost::ServerHit(int32 Damage, const FVector& Dir, ACalyxCharacter* By)
{
	if (!HasAuthority() || Hp <= 0) return;
	const int32 Old = Hp;
	HitDir = Dir;
	Hp = FMath::Max(0, Hp - Damage);
	FCalyxTelemetry::Event(GetWorld(), TEXT("hp"), FString::Printf(TEXT("\"hp\":%d,\"by\":\"%s\""), Hp, *By->SeatName()));
	React(Old);
	ForceNetUpdate();
	if (Hp == 0)
		GetWorldTimerManager().SetTimer(ResetTimer, FTimerDelegate::CreateWeakLambda(this, [this]
		{
			Hp = 100;
			FCalyxTelemetry::Event(GetWorld(), TEXT("hp"), TEXT("\"hp\":100,\"by\":\"reset\""));
			ForceNetUpdate();
		}), 3.f, false);
}

void ACalyxPost::OnRep_Hp(int32 Old)
{
	FCalyxTelemetry::Event(GetWorld(), TEXT("hp"), FString::Printf(TEXT("\"hp\":%d"), Hp));
	React(Old);
}

void ACalyxPost::React(int32 Old)
{
	if (Hp >= Old) return;
	LastHit = GetWorld()->GetTimeSeconds();
	LastDamage = Old - Hp;
}

void ACalyxPost::Tick(float Dt)
{
	Super::Tick(Dt);
	if (IsNetMode(NM_DedicatedServer)) return;
	ShownHp = FMath::FInterpTo(ShownHp, Hp, Dt, 9.f);
	Fall = FMath::FInterpTo(Fall, Hp <= 0 ? 1.f : 0.f, Dt, Hp <= 0 ? 5.f : 3.f);
	const float T = GetWorld()->GetTimeSeconds() - LastHit;
	const float Wobble = T < 1.2f ? 9.f * FMath::Exp(-T * 4.5f) * FMath::Sin(T * 26.f + 0.6f) : 0.f;
	const FVector Axis = (FVector::UpVector ^ FVector(HitDir.X, HitDir.Y, 0).GetSafeNormal());
	Hinge->SetWorldRotation(FQuat(Axis, FMath::DegreesToRadians(Wobble + Fall * 78.f)) * GetActorQuat());
}

// ---------------------------------------------------------------- arrow

ACalyxArrow::ACalyxArrow()
{
	PrimaryActorTick.bCanEverTick = true;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetRootComponent(Mesh);
}

void ACalyxArrow::Fly(const FVector& A, const FVector& B, float Seconds)
{
	const FVector Dir = (B - A).GetSafeNormal();
	From = A;
	To = B - Dir * 58.f; // origin is the nock, so leave the head buried
	Flight = FMath::Max(Seconds, 0.02f);
	Mesh->SetStaticMesh(CalyxMesh(TEXT("SM_Arrow")));
	SetActorLocation(From);
	SetLifeSpan(Seconds + 7.f);
}

void ACalyxArrow::Tick(float Dt) { Super::Tick(Dt); if (Time >= Flight) return; Time += Dt; SetActorLocation(FMath::Lerp(From, To, FMath::Min(Time / Flight, 1.f))); }

// ---------------------------------------------------------------- clearing

ACalyxClearing::ACalyxClearing()
{
	Base = CreateDefaultSubobject<USceneComponent>(TEXT("Base"));
	Base->SetMobility(EComponentMobility::Static);
	SetRootComponent(Base);
	CreateDefaultSubobject<UReachTraversalComponent>(TEXT("Traversal"));
}

// ---------------------------------------------------------------- session

void ACalyxGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const { Super::GetLifetimeReplicatedProps(OutLifetimeProps); DOREPLIFETIME(ACalyxGameState, GoTime); }

ACalyxGameMode::ACalyxGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = ACalyxCharacter::StaticClass();
	PlayerControllerClass = ACalyxController::StaticClass();
	PlayerStateClass = ACalyxPlayerState::StaticClass();
	GameStateClass = ACalyxGameState::StaticClass();
	HUDClass = ACalyxHUD::StaticClass();
}

namespace
{
float HuntDuration()
{
	float Seconds = 42.f;
	FParse::Value(FCommandLine::Get(), TEXT("HuntSeconds="), Seconds);
	return FMath::Clamp(Seconds, 8.f, 1200.f);
}
}

namespace
{
// Leave the training court, loom path and starting ring open. A tree or authored rock
// can move as the landscape changes, so require a body-width free patch at ground level.
// Each ring of eight tries stands 175 cm further out.
bool FindOpenGround(const UWorld& World, const FVector2D& Site, float Radius, int32 Rings, FVector& OutAt)
{
	for (int32 I = 0; I <= Rings * 8; ++I)
	{
		const double Angle = (I - 1) * UE_PI * 0.25;
		const double R = I == 0 ? 0.0 : 175.0 * (1 + (I - 1) / 8);
		const FVector At = WestReach::Feet(Site + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * R);
		if (World.OverlapBlockingTestByChannel(At + FVector(0, 0, Radius + 32.f), FQuat::Identity,
			ECC_Pawn, FCollisionShape::MakeSphere(Radius))) continue;
		OutAt = At;
		return true;
	}
	return false;
}

void PlaceMachine(UWorld& World, ECalMachine Kind, FVector2D Site, float Yaw)
{
	const float Radius = Kind == ECalMachine::Fanear ? 108.f : 120.f;
	FVector At;
	if (FindOpenGround(World, Site, Radius, 3, At))
	{
		const FTransform Transform(FRotator(0, Yaw, 0), At);
		if (AReachMachine* Animal = World.SpawnActorDeferred<AReachMachine>(AReachMachine::StaticClass(), Transform,
			nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
		{
			Animal->Configure(Kind);
			Animal->FinishSpawning(Transform);
			UE_LOG(LogCalyx, Display, TEXT("Wildlife: %s at %s"), Animal->DisplayName(), *Animal->GetActorLocation().ToString());
			return;
		}
	}
	UE_LOG(LogCalyx, Error, TEXT("No open ground for machine %d near %s"), int32(Kind), *Site.ToString());
}

/**
 * The old road west has one Hound on it and a Sower on the slope above the lost cart.
 * The ridge and meadow paths both pass well outside what either can notice, so nobody has to fight to reach the depot.
 */
void PlaceWestWildlife(UWorld& World)
{
	// Its leash is 1550 from here and the depot is 1970 away. One ring keeps the shift board out of its reach.
	const FVector2D Scavenge(-8750, -50);
	FVector At;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const AScrapHound* Hound = FindOpenGround(World, Scavenge, 120.f, 1, At)
		? World.SpawnActor<AScrapHound>(At, FRotator(0, 150, 0), Params) : nullptr;
	if (Hound)
	{
		UE_LOG(LogCalyx, Display, TEXT("Wildlife: %s at %s"), Hound->DisplayName(), *Hound->GetActorLocation().ToString());
	}
	else
	{
		UE_LOG(LogCalyx, Error, TEXT("No open ground for the west road Scrap-Hound near %s"), *Scavenge.ToString());
	}

	// West of the oaks. It wanders up to 680, which stays clear of the cart, the meadow path and the gathering spots.
	PlaceMachine(World, ECalMachine::Sower, FVector2D(-6100, 3400), -25.f);
}
}

void ACalyxGameMode::StartPlay()
{
#if WITH_EDITOR
	// Only the loopback editor server participates in the local launcher's shutdown handshake.
	// Restrict the marker to our own Saved directory, independent of the command line's path.
	FString Address, RunId;
	FGuid RunGuid;
	if (GetNetMode() == NM_DedicatedServer
		&& FParse::Value(FCommandLine::Get(), TEXT("multihome="), Address) && Address == TEXT("127.0.0.1")
		&& FParse::Value(FCommandLine::Get(), TEXT("CalyxLocalStop="), RunId)
		&& FGuid::ParseExact(RunId, EGuidFormats::Digits, RunGuid) && RunGuid.IsValid())
	{
		LocalStopRequest = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("LocalPlay"),
			RunGuid.ToString(EGuidFormats::Digits) + TEXT(".stop"));
	}
#endif
	bHuntTest = FParse::Param(FCommandLine::Get(), TEXT("HuntTest"));
	bPostTest = FParse::Param(FCommandLine::Get(), TEXT("CalyxPilot"));
	bAutomated = bHuntTest || bPostTest;
	RequiredPlayers = bPostTest ? 2 : 1;
	FParse::Value(FCommandLine::Get(), TEXT("HuntPlayers="), RequiredPlayers);
	RequiredPlayers = FMath::Clamp(RequiredPlayers, 1, 20);
	Super::StartPlay();
	if (BullCheck::IsServerEnabled()) BullCheck::SpawnTestBoss(GetWorld());
	else if (ReachMachineCheck::IsServerEnabled()) ReachMachineCheck::SpawnTestMachines(GetWorld());
	else if (HuntBullPilot::IsEnabled()) HuntBullPilot::SpawnBoss(GetWorld());
	else if (CalyxRoleCheck::IsServerEnabled()) CalyxRoleCheck::SpawnTestBoss(GetWorld());
	else if (!bAutomated && !CalyxArmoryCheck::IsServerEnabled())
	{
		SpawnMachine();
		const FVector Home = BellowBullRules::DefaultArenaCenter() + BellowBullRules::HomeOffset();
		GetWorld()->SpawnActor<ABellowBull>(Home, FRotator(0.f, BellowBullRules::HomeYawDeg, 0.f));
		// Across the path to the right of the starting party. The automaton faces the trailhead.
		const FVector2D Court(-1110, 930);
		const FVector Base(Court.X, Court.Y, ReachTraversal::SurfaceZ(Court));
		const FRotator Face = (FVector(-950, 0, Base.Z) - Base).Rotation();
		GetWorld()->SpawnActor<ACalyxTrainingDummy>(Base, Face);
		PlaceMachine(*GetWorld(), ECalMachine::Fanear, FVector2D(280, 2770), -80.f);
		PlaceMachine(*GetWorld(), ECalMachine::Sower, FVector2D(-4150, -1150), 20.f);
		PlaceMachine(*GetWorld(), ECalMachine::Sower, FVector2D(-2750, -820), -10.f);
		PlaceWestWildlife(*GetWorld());
	}
}

void ACalyxGameMode::SpawnMachine()
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	GetWorld()->SpawnActor<AScrapHound>(FVector(300, 0, 0), FRotator(0, 180, 0), Params);
}

void ACalyxGameMode::RestartPlayer(AController* C)
{
	if (!IsValid(C) || C->GetPawn()) return;
	if (const ACalyxController* PC = Cast<ACalyxController>(C); PC && PC->bAwaitingGuest) return;
	// Reuse empty seats on disconnect. A joining friend must never rename another player.
	uint32 Occupied = 0;
	for (TActorIterator<ACalyxCharacter> It(GetWorld()); It; ++It)
		if (It->Seat < 20) Occupied |= 1u << It->Seat;
	int32 Seat = 0;
	while (Seat < 20 && (Occupied & (1u << Seat))) ++Seat;
	if (Seat >= 20) return;
	// A hunt without saved Seekers, and every check that walks a fixed route, begins at the trailhead in front of the Hound.
	// Every player starts with a clear line of sight. Alternate sides for the first pair.
	const int32 Slot = Seat % 2 ? (Seat + 1) / 2 : -Seat / 2;
	const FRotator Bearing(0, Slot * 18.f, 0);
	const FVector Pos = FVector(300, 0, 95) - Bearing.Vector() * 1250.f;
	FTransform At(FRotator(0, Bearing.Yaw, 0), Pos);
	// The world with saved Seekers begins in Sunreach. The armory check measures its walk from the trailhead.
	bool bTown = FParse::Param(FCommandLine::Get(), TEXT("CalyxProfiles")) && !bAutomated;
#if WITH_EDITOR
	bTown &= !CalyxArmoryCheck::IsServerEnabled();
#endif
	if (bTown) At = SunreachCampSpawn(Seat);
	if (FParse::Param(FCommandLine::Get(), TEXT("CalyxPilot")))
		At = Seat == 1 ? FTransform(FRotator(0, -130, 0), FVector(-470, 400, 95))
			: FTransform(FRotator(0, 8, 0), FVector(-900, -150, 95));
	if (BullCheck::IsServerEnabled()) At = BullCheck::SafeAlcoveSpawnTransform(static_cast<uint8>(Seat));
	else if (HuntBullPilot::IsEnabled() && !CalyxBullSaveCheck::IsEnabled()) At = HuntBullPilot::FoundryRingSpawnTransform(static_cast<uint8>(Seat));
	RestartPlayerAtTransform(C, At);
	if (ACalyxCharacter* P = Cast<ACalyxCharacter>(C->GetPawn()))
	{
		P->Seat = uint8(Seat);
		FRotator View = At.Rotator();
		if (!FParse::Param(FCommandLine::Get(), TEXT("CalyxPilot"))) View.Pitch = -6.f;
		C->SetControlRotation(View);
		C->ClientSetRotation(View);
		FCalyxTelemetry::Event(GetWorld(), TEXT("joined"), FString::Printf(TEXT("\"who\":\"%s\""), *P->SeatName()));
	}
}

void ACalyxGameMode::Tick(float Dt)
{
	Super::Tick(Dt);
	if (Holds.Num()) ExpireGuests();
#if WITH_EDITOR
	if (!LocalStopRequest.IsEmpty() && FPlatformTime::Seconds() >= NextStopCheck)
	{
		NextStopCheck = FPlatformTime::Seconds() + 0.25;
		if (IFileManager::Get().FileExists(*LocalStopRequest))
		{
			UE_LOG(LogCalyx, Display, TEXT("Local launcher requested orderly world shutdown"));
			LocalStopRequest.Reset();
			FPlatformMisc::RequestExit(false);
			return;
		}
	}
	ReachNavigation::TickDiagnostic(GetWorld(), Dt);
	ReachMachineCheck::TickServer(GetWorld(), Dt);
	BullCheck::TickServer(GetWorld(), Dt);
	CalyxProfileCheck::TickServer(GetWorld(), Dt);
	CalyxArmoryCheck::TickServer(GetWorld(), Dt);
	CalyxRoleCheck::TickServer(GetWorld(), Dt);
#endif
	if (!bAutomated) return;
	ACalyxGameState* G = GetGameState<ACalyxGameState>();
	if (!G) return;
	const float Now = GetWorld()->GetTimeSeconds();
	const bool bBullHunt = HuntBullPilot::IsEnabled();
	if (G->GoTime == 0 && Ready >= RequiredPlayers)
	{
#if WITH_EDITOR
		if (CalyxBullSaveCheck::IsEnabled())
		{
			if (!CalyxBullSaveCheck::AreAllProfilesPlaying(GetWorld(), RequiredPlayers)) return;
			CalyxBullSaveCheck::StagePlayingSeekersInFoundry(GetWorld());
		}
#endif
		if (bHuntTest && !bBullHunt) SpawnMachine();
		if (bBullHunt) HuntBullPilot::EmitServerNetConfig(GetWorld());
		G->GoTime = Now + 1.5;
		G->ForceNetUpdate();
		QuitAt = G->GoTime + (bPostTest ? 30.0 : HuntDuration() + 4.0);
	}
	if (G->GoTime == 0) return;
	const float T = float(Now - G->GoTime);
	if (Now > QuitAt || (T > 4 && GetNumPlayers() == 0))
	{
		if (bBullHunt)
		{
			HuntBullPilot::EmitServerTally(GetWorld(), true);
			HuntBullPilot::EmitServerNetStats(GetWorld(), true);
		}
		FCalyxTelemetry::Close();
		FPlatformMisc::RequestExit(false);
		return;
	}
	if (T < 0) return;
	// User input and rendering run in other processes. Measure actual server cadence
	// every tick during a test, independently of the 10 Hz encounter snapshots.
	if (bHuntTest)
	{
		const double WorkMs = FMath::Max(0.0, FApp::GetDeltaTime() - FApp::GetIdleTime()) * 1000.0;
		FCalyxTelemetry::Event(GetWorld(), TEXT("server_tick"), FString::Printf(TEXT("\"dt\":%.6f,\"workMs\":%.3f"), Dt, WorkMs));
	}
	if (Now < NextSample) return;
	NextSample = Now + (bHuntTest ? .095f : 1.f / 31.f);
	if (bHuntTest)
	{
		if (bBullHunt) HuntBullPilot::SampleServer(GetWorld(), T);
		else SampleHuntServer(GetWorld(), T);
		return;
	}
	for (TActorIterator<ACalyxCharacter> It(GetWorld()); It; ++It)
	{
		const FVector P = It->GetActorLocation(), V = It->GetVelocity();
		FCalyxTelemetry::Event(GetWorld(), TEXT("s"), FString::Printf(TEXT("\"who\":\"%s\",\"p\":[%.1f,%.1f],\"v\":[%.0f,%.0f],\"yaw\":%.1f"), *It->SeatName(), P.X, P.Y, V.X, V.Y, It->GetActorRotation().Yaw));
	}
}

void ACalyxController::ServerReady_Implementation()
{
	if (bCounted || !GetPawn()) return;
	if (ACalyxGameMode* M = GetWorld()->GetAuthGameMode<ACalyxGameMode>())
	{
		bCounted = true;
		++M->Ready;
	}
}

void ACalyxController::BeginPlay()
{
	Super::BeginPlay();
	if (!IsLocalController()) return;
	SetInputMode(FInputModeGameOnly());
	PlayerCameraManager->ViewPitchMin = CalyxBowView::MinPitch;
	PlayerCameraManager->ViewPitchMax = CalyxBowView::MaxPitch;
	bHuntTest = FParse::Param(FCommandLine::Get(), TEXT("HuntTest"));
	FParse::Value(FCommandLine::Get(), TEXT("HuntShots="), CaptureDir);
	if (!bHuntTest && !FParse::Param(FCommandLine::Get(), TEXT("CalyxPilot")))
	{
		SocialPanel = MakeShared<FCalyxSocialPanel>();
		SocialPanel->Initialize(*this);
		if (!FParse::Param(FCommandLine::Get(), TEXT("nullrhi")))
		{
			Desktop = MakeShared<FCalyxDesktop>();
			Desktop->Initialize(*this);
			ActionMap = MakeShared<FCalyxActionMap>();
			ActionMap->Initialize(*this, &Desktop->Prefs);
			ProfilePanel = MakeShared<FCalyxProfilePanel>();
			ProfilePanel->Initialize(*this);
			Jobs = MakeShared<FCalyxJobPanel>();
		}
	}
#if WITH_EDITOR
	const bool bHeadlessRoute = FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))
		&& FParse::Param(FCommandLine::Get(), TEXT("CalyxWalkRoute"));
	FString RouteDirectory;
	if (bHeadlessRoute) RouteCheck = MakeShared<FCalyxRouteCheck>(FString(), FParse::Param(FCommandLine::Get(), TEXT("CalyxRouteFoundry")),
			FParse::Param(FCommandLine::Get(), TEXT("CalyxRouteCamp")));
	else if (FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"))
		&& FParse::Value(FCommandLine::Get(), TEXT("CalyxRouteShots="), RouteDirectory) && !RouteDirectory.IsEmpty())
		RouteCheck = MakeShared<FCalyxRouteCheck>(RouteDirectory, FParse::Param(FCommandLine::Get(), TEXT("CalyxRouteFoundry")),
			FParse::Param(FCommandLine::Get(), TEXT("CalyxRouteCamp")));
	FString StrideDirectory;
	if (FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"))
		&& FParse::Value(FCommandLine::Get(), TEXT("CalyxStrideCheck="), StrideDirectory) && !StrideDirectory.IsEmpty())
	{
		StrideCheck = MakeShared<FCalyxStrideCheck>();
		StrideCheck->Directory = StrideDirectory;
	}
#endif
	if (FParse::Param(FCommandLine::Get(), TEXT("CalyxPilot")))
	{
		UCalyxPilot* P = NewObject<UCalyxPilot>(this);
		P->RegisterComponent();
	}
}

void ACalyxController::PreProcessInput(const float Dt, const bool bPaused)
{
	Super::PreProcessInput(Dt, bPaused);
	if (!IsLocalController() || bPaused) return;
	if (ActionMap) ActionMap->BeginFrame(*this, Desktop ? &Desktop->Prefs : nullptr);
	if (CalyxLoopPlayCheck::IsEnabled())
	{
		CalyxLoopPlayCheck::Tick(*this, Dt);
		return;
	}
	if (CalyxDesktopCheck::IsEnabled())
	{
		CalyxDesktopCheck::Tick(*this, Dt);
		return;
	}
	if (CalyxWardrobeCheck::IsEnabled())
	{
		CalyxWardrobeCheck::Tick(*this, Dt);
		return;
	}
	if (CalyxHuntSaveCheck::IsClientEnabled())
	{
		CalyxHuntSaveCheck::TickClient(*this, Dt);
		return;
	}
	if (CalyxArmoryCheck::IsClientEnabled())
	{
		CalyxArmoryCheck::TickClient(*this, Dt);
		return;
	}
	if (CalyxRoleCheck::IsClientEnabled())
	{
		CalyxRoleCheck::TickClient(*this, Dt);
		return;
	}
	if (CalyxProfileCheck::IsClientEnabled())
	{
		CalyxProfileCheck::TickClient(*this, Dt);
		return;
	}
	if (BullCheck::IsClientEnabled())
	{
		BullCheck::TickClient(*this, Dt);
		return;
	}
	if (CalyxPartyCheck::IsClientEnabled())
	{
		CalyxPartyCheck::TickClient(*this, Dt);
		return;
	}
	if (ReachMachineCheck::IsClientEnabled())
	{
		ReachMachineCheck::TickClient(*this, Dt);
		return;
	}
	if (!bHuntTest)
	{
		// Only the offscreen check exits after capture. Normal play has no timer.
		if (bAwaitingOpeningFrame)
		{
			if (!FScreenshotRequest::IsScreenshotRequested()) FPlatformMisc::RequestExit(false);
			return;
		}
		if (CaptureDir.IsEmpty() || !GetPawn()) return;
#if WITH_EDITOR
		if (FAssetCompilingManager::Get().GetNumRemainingAssets() > 0) return;
#endif
		const bool bOpeningOnly = FParse::Param(FCommandLine::Get(), TEXT("CalyxOpeningOnly"))
			&& FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"));
		int32 OpeningPlayers = 1;
		if (bOpeningOnly)
		{
			FParse::Value(FCommandLine::Get(), TEXT("HuntPlayers="), OpeningPlayers);
			OpeningPlayers = FMath::Clamp(OpeningPlayers, 1, 20);
		}
		const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr;
		const bool bPeersPresent = OpeningPlayers <= 1
			|| (GetNetMode() == NM_Client && GS && GS->PlayerArray.Num() >= OpeningPlayers);
		Settled += Dt;
		if (Settled >= 2.5f && (bPeersPresent || Settled >= 15.f))
		{
			if (bOpeningOnly && FParse::Param(FCommandLine::Get(), TEXT("CalyxProfiles")))
			{
				const auto* Seeker = Cast<ACalyxCharacter>(GetPawn());
				const bool bReady = Seeker && Seeker->Profile && Seeker->Profile->Step() == ECalProfileStep::Choose
					&& IsProfileOpen() && IsCursorFree();
				if (!bReady)
				{
					// Never count a startup error or loading frame as a passing check.
					if (Settled >= 15.f) FPlatformMisc::RequestExitWithStatus(false, 4);
					return;
				}
			}
			FScreenshotRequest::RequestScreenshot(CaptureDir / TEXT("opening.png"), true, false);
			bAwaitingOpeningFrame = bOpeningOnly;
			CaptureDir.Reset();
		}
		return;
	}
	TickHuntClientGroup(this, Dt);
	const ACalyxGameState* G = GetWorld()->GetGameState<ACalyxGameState>();
	ACalyxCharacter* C = Cast<ACalyxCharacter>(GetPawn());
	if (!G || !C) return;
	if (G->GoTime == 0)
	{
#if WITH_EDITOR
		if (FAssetCompilingManager::Get().GetNumRemainingAssets() > 0) return;
		if (CalyxBullSaveCheck::IsEnabled())
		{
			if (!bReadySent && CalyxBullSaveCheck::TickClientPreGo(*this, Dt))
			{
				bReadySent = true;
				ServerReady();
			}
			return;
		}
#endif
		Settled += Dt;
		if (!bReadySent && Settled > 2.5f)
		{
			bReadySent = true;
			ServerReady();
		}
		return;
	}
	const float Time = float(G->GetServerWorldTimeSeconds() - G->GoTime);
	if (Time < 0) return;
	const bool bBullHunt = HuntBullPilot::IsEnabled();
	if (Time > HuntDuration() || (bBullHunt && HuntBullPilot::ShouldMainClientExit(this, Time)))
	{
		if (IsHuntGuestWorld(GetWorld())) return;
		FCalyxTelemetry::Close();
		FPlatformMisc::RequestExit(false);
		return;
	}
	if (bBullHunt) HuntBullPilot::RunClient(this, Time, Dt);
	else RunHuntPilot(this, Time, Dt);
	if (FCalyxTelemetry::On())
		FCalyxTelemetry::Event(GetWorld(), TEXT("frame"), FString::Printf(TEXT("\"dt\":%.5f,\"corrections\":%d,\"error\":%.2f"), Dt, C->Move()->Corrections, C->Move()->LargestCorrection));
	if (!CaptureDir.IsEmpty() && Time >= CaptureAt && !IsHuntGuestWorld(GetWorld()))
	{
		const FString Path = CaptureDir / FString::Printf(TEXT("%s_%06d.png"), *C->SeatName(), FMath::RoundToInt(Time * 1000.f));
		FScreenshotRequest::RequestScreenshot(Path, true, false);
		CaptureAt = Time + (Time < 6.f ? .65f : 1.2f);
	}
}

bool ACalyxController::IsSocialOpen() const
{
	return SocialPanel && SocialPanel->IsOpen();
}

bool ACalyxController::IsDesktopOpen() const
{
	return Desktop && (Desktop->IsOpen() || Desktop->IsSuspended());
}

void ACalyxController::FlushPressedKeys()
{
	Super::FlushPressedKeys();
	if (ActionMap) ActionMap->ClearState();
}

bool ACalyxController::ActionDown(ECalBind Action) const
{
	return CalyxActions::Down(*this, ActionMap.Get(), Desktop ? &Desktop->Prefs : nullptr, Action);
}

bool ACalyxController::ActionPressed(ECalBind Action) const
{
	return CalyxActions::Pressed(*this, ActionMap.Get(), Desktop ? &Desktop->Prefs : nullptr, Action);
}

bool ACalyxController::ActionReleased(ECalBind Action) const
{
	return CalyxActions::Released(*this, ActionMap.Get(), Desktop ? &Desktop->Prefs : nullptr, Action);
}

namespace CalyxPrefs
{
	static const FCalyxDesktop* LocalDesktop(const UWorld* World)
	{
		if (!World || World->GetNetMode() == NM_DedicatedServer) return nullptr;
		const ACalyxController* PC = Cast<ACalyxController>(World->GetFirstPlayerController());
		return PC && PC->IsLocalController() ? PC->Desktop.Get() : nullptr;
	}

	const FCalPreferences& Get(const UWorld* World)
	{
		if (const FCalyxDesktop* Desktop = LocalDesktop(World)) return Desktop->Prefs;
		static const FCalPreferences Defaults;
		return Defaults;
	}

	bool Suspended(const UWorld* World)
	{
		const FCalyxDesktop* Desktop = LocalDesktop(World);
		return Desktop && Desktop->IsSuspended();
	}
}

bool ACalyxController::IsProfileOpen() const
{
	return ProfilePanel && ProfilePanel->IsOpen();
}

bool ACalyxController::IsJobsOpen() const
{
	return Jobs && Jobs->IsOpen();
}

bool ACalyxController::PreviewProfile(FMinimalViewInfo& Camera) const
{
	return IsProfileOpen() && ProfilePanel->PreviewCamera(Camera);
}

void ACalyxController::SetCursorFree(bool bFree)
{
	if (bFree == bCursorFree) return;
	bCursorFree = bFree;
	bShowMouseCursor = bFree;
	if (bFree)
	{
		if (ACalyxCharacter* C = Cast<ACalyxCharacter>(GetPawn()))
		{
			C->SetSprinting(false);
			C->SetAiming(false);
			C->StopJumping();
			C->Combat->CancelInput();
		}
		SetInputMode(FInputModeGameAndUI().SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock).SetHideCursorDuringCapture(false));
	}
	else SetInputMode(FInputModeGameOnly());
	FlushPressedKeys();
}

void ACalyxController::PostProcessInput(const float Dt, const bool bPaused)
{
	Super::PostProcessInput(Dt, bPaused);
	ACalyxCharacter* C = Cast<ACalyxCharacter>(GetPawn());
	if (bPaused || !IsLocalController()) return;
#if WITH_EDITOR
	// A scripted client supplied its input in PreProcessInput. A physical mouse
	// button release from an empty viewport would undo its bow zoom here.
	if (CalyxHuntSaveCheck::IsClientEnabled() || CalyxProfileCheck::IsClientEnabled() || CalyxArmoryCheck::IsClientEnabled()
		|| BullCheck::IsClientEnabled() || ReachMachineCheck::IsClientEnabled() || CalyxPartyCheck::IsClientEnabled()) return;
	if (C && StrideCheck)
	{
		StrideCheck->Step(*this, *C, Dt);
		return;
	}
	if (C && RouteCheck)
	{
		RouteCheck->Step(*this, *C, Dt);
		return;
	}
	if (C && CalyxValleyCheck::IsEnabled())
	{
		CalyxValleyCheck::Step(*this, *C, Dt);
		return;
	}
#endif
	const bool bProfiles = C && C->Profile && C->Profile->Enabled();
	if (Jobs) Jobs->Sync(*this);
	const bool bOtherPanel = IsSocialOpen() || IsProfileOpen() || IsJobsOpen() || (!bProfiles && C && C->Fitting->IsPreviewing());
	if (Desktop && Desktop->HandleInput(*this, Dt, bOtherPanel)) return;
	if (UCalyxGuestSession* Session = GetGameInstance<UCalyxGuestSession>())
	{
		if (Session->CanRetry() && WasInputKeyJustPressed(EKeys::F5)) { Session->Retry(); return; }
		if (Session->IsWaiting() || Session->CanRetry())
		{
			if (WasInputKeyJustPressed(EKeys::Escape)) FPlatformMisc::RequestExit(false);
			return;
		}
	}
	if (IsJobsOpen())
	{
		// Chat and the character sheet keep their overlays tidy but stay shut until this closes.
		if (ProfilePanel) ProfilePanel->HandleInput(*this, Dt, true);
		if (SocialPanel) SocialPanel->HandleInput(*this, Dt, true);
		Jobs->HandleInput(*this);
		return;
	}
	// Only one local panel may own text input, cursor state and the preview camera.
	if (bProfiles && ProfilePanel && ProfilePanel->HandleInput(*this, Dt, IsSocialOpen() || IsDesktopOpen())) return;
	if (bProfiles && !C->Profile->Playing()) return;
	if (SocialPanel && SocialPanel->HandleInput(*this, Dt, !C || C->Fitting->IsPreviewing() || IsProfileOpen() || IsDesktopOpen())) return;
	if (!bHuntTest && !bProfiles && C && C->Fitting->HandleInput(*this, Dt)) return;
	if (bProfiles && Jobs && Jobs->TryOpen(*this)) return;
	if (!bHuntTest && !Desktop && WasInputKeyJustPressed(EKeys::Escape)) { FPlatformMisc::RequestExit(false); return; }
	if (WasInputKeyJustPressed(EKeys::Tab)) { SetCursorFree(!bCursorFree); return; }
	if (bCursorFree)
	{
		if (WasInputKeyJustPressed(EKeys::LeftMouseButton)) SetCursorFree(false);
		return;
	}
	if (!C) return;
	if (ActionPressed(ECalBind::Names)) bShowNames = !bShowNames;
	if (WasInputKeyJustPressed(EKeys::Home)) { ServerResetTrail(); return; }
	float X = 0, Y = 0;
	GetInputMouseDelta(X, Y);
	const FCalPreferences& Settings = CalyxPrefs::Get(GetWorld());
	const float Sensitivity = (C->bAiming ? 0.6f : 1.f) * Settings.Sensitivity;
	C->Look(X * Sensitivity, (Settings.bInvertY ? Y : -Y) * Sensitivity);
	if (!C->CanAct()) { C->SetSprinting(false); C->SetAiming(false); return; }
	const FRotator Flat(0, GetControlRotation().Yaw, 0);
	const float F = (ActionDown(ECalBind::Forward) ? 1 : 0) - (ActionDown(ECalBind::Back) ? 1 : 0);
	const float R = (ActionDown(ECalBind::Right) ? 1 : 0) - (ActionDown(ECalBind::Left) ? 1 : 0);
	const FVector Move = Flat.RotateVector(FVector(F, R, 0)).GetSafeNormal();
	// A rescue channels in place. Keep camera control and an explicit way to
	// abandon it, including a dodge out of a warning. The server validates both.
	if (C->Hunt->IsRescuing())
	{
		if (ActionPressed(ECalBind::Interact)) C->Hunt->ServerInteract();
		else if (ActionPressed(ECalBind::Dodge)) C->Dodge(Move);
		return;
	}
	// Scale analog movement intent so Unreal predicts the same walk on the client and server.
	const bool bWalk = ActionDown(ECalBind::Walk);
	if (!Move.IsNearlyZero()) C->AddMovementInput(Move, bWalk ? 185.f / 550.f : 1.f);
	const bool bSecondary = ActionDown(ECalBind::Aim);
	if (!C->IsPracticePilot() && bSecondary != C->bAiming) C->Combat->Guard(bSecondary);
	C->SetAiming(bSecondary);
	C->SetSprinting(!bWalk && ActionDown(ECalBind::Sprint));
	if (ActionPressed(ECalBind::Dodge)) C->Dodge(Move);
	if (ActionPressed(ECalBind::Swap)) C->SwapWeapon();
	if (bProfiles && ActionPressed(ECalBind::Salve)) C->Profile->ServerUseSalve();
	if (ActionPressed(ECalBind::Primary)) C->Attack();
	if (!C->IsPracticePilot())
	{
		if (ActionReleased(ECalBind::Primary)) C->Combat->PrimaryReleased();
		constexpr ECalBind Skills[] = { ECalBind::First, ECalBind::Second, ECalBind::Third, ECalBind::Fourth };
		for (int32 Slot = 0; Slot < UE_ARRAY_COUNT(Skills); ++Slot)
			if (ActionPressed(Skills[Slot])) C->Combat->SkillPressed(Slot);
	}
	// A job site takes F only when no rescue, passage or wreck wants it.
	if (ActionPressed(ECalBind::Interact) && !(bProfiles && Jobs && Jobs->Interact(*this))) C->Hunt->ServerInteract();
	if (IsJobsOpen()) return;
	if (ActionPressed(ECalBind::Jump) && !C->IsDodging()) C->Jump();
	if (ActionReleased(ECalBind::Jump)) C->StopJumping();
}
