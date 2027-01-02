#include "CalyxGuestSession.h"
#include "GuestSessionCheck.h"
#include "CalyxCombatCheck.h"
#include "CalyxReturnCheck.h"
#include "CalyxKit.h"
#include "CalyxMotion.h"

#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

FString UCalyxGuestSession::LocalServer()
{
	int32 Port = 0;
	if (!FParse::Value(FCommandLine::Get(), TEXT("CalyxPort="), Port) || Port < 1024 || Port > 65535) Port = 17857;
	return FString::Printf(TEXT("127.0.0.1:%d"), Port);
}

void UCalyxGuestSession::Init()
{
	Super::Init();
	UCalyxKit::Preload();
	UCalyxMotionSet::Preload(); // while the first map loads, not when the first Seeker steps into it
	// A standalone solo map, automated hunt, or editor should never open a connection on its own.
	if (GEngine && FParse::Param(FCommandLine::Get(), TEXT("CalyxLocalGuests")) && !IsRunningDedicatedServer())
	{
		float Interval = 0.25f;
#if WITH_EDITOR
		int32 Role = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("CalyxCombatCheck="), Role) && Role >= 1 && Role <= 2)
		{
			CombatCheck = MakeShared<FCalyxCombatCheck>(Role);
			// AddMovementInput is consumed once per frame. Skipping a frame brakes the
			// character every second step at 60 Hz and gives different results at 30 Hz.
			Interval = 0.f;
		}
		if (FParse::Value(FCommandLine::Get(), TEXT("CalyxReturnCheck="), Role) && Role >= 1 && Role <= 2)
		{
			ReturnCheck = MakeShared<FCalyxReturnCheck>(Role);
			Interval = 0.f;
		}
		if (FParse::Value(FCommandLine::Get(), TEXT("CalyxGuestCheck="), Role) && Role >= 1 && Role <= 3)
			GuestCheck = MakeShared<FGuestSessionCheck>(Role);
#endif
		GEngine->OnNetworkFailure().AddUObject(this, &UCalyxGuestSession::OnFailure);
		ConnectionTick = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UCalyxGuestSession::UpdateConnection), Interval);
	}
}

void UCalyxGuestSession::StartGameInstance()
{
#if UE_BUILD_SHIPPING && !UE_SERVER
	// UE Shipping strips command-line map/IP overrides in UGameInstance::StartGameInstance.
	// Only when explicitly opted in via -CalyxLocalGuests, connect straight to the local loopback server.
	if (FParse::Param(FCommandLine::Get(), TEXT("CalyxLocalGuests")) && !IsRunningDedicatedServer())
	{
		if (UEngine* const Engine = GetEngine(); Engine && WorldContext)
		{
			FURL DefaultURL;
			DefaultURL.LoadURLConfig(TEXT("DefaultPlayer"), GGameIni);
			const FURL LoopbackURL(&DefaultURL, *LocalServer(), TRAVEL_Partial);
			FString Error;
			if (LoopbackURL.Valid && Engine->Browse(*WorldContext, LoopbackURL, Error) != EBrowseReturnVal::Failure)
			{
				BroadcastOnStart();
				return;
			}
		}
	}
#endif
	Super::StartGameInstance();
}

void UCalyxGuestSession::Shutdown()
{
	if (GEngine) GEngine->OnNetworkFailure().RemoveAll(this);
	if (ConnectionTick.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(ConnectionTick);
	Super::Shutdown();
}

void UCalyxGuestSession::Remember(const ACalyxPlayerState* State)
{
	if (!State || !Reservation.IsValid() || bRestorePending || State->GetGuestId().IsEmpty()) return;
	SavedGuestId = State->GetGuestId();
	RememberedMutes = State->GetMutedGuestIds();
	Recent = State->GetVisibleChatHistory();
}

void UCalyxGuestSession::Accepted(FGuid NewHandle, bool bResumed, ACalyxPlayerState* State)
{
	bWaiting = bShowRetry = false;
	Reservation = NewHandle;
	// The controller RPC and the replicated player state travel on separate actor channels.
	// Acknowledge the connection now and keep the snapshot until the same profile is available.
	bRestorePending = bResumed && !SavedGuestId.IsEmpty();
	RestoreChat(State);
}

void UCalyxGuestSession::RestoreChat(ACalyxPlayerState* State)
{
	if (bRestorePending)
	{
		if (!State || State->GetGuestId() != SavedGuestId) return;
		Recent.Append(State->GetVisibleChatHistory());
		State->RestoreLocalSocialState(RememberedMutes, Recent);
		bRestorePending = false;
	}
	SavedGuestId.Reset();
	RememberedMutes.Reset();
	Recent.Reset();
}

void UCalyxGuestSession::OnFailure(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type Type, const FString&)
{
	if (World && World->GetGameInstance() != this) return;
	if (Driver && Driver->IsServer()) return;
	if (Type != ENetworkFailure::ConnectionLost && Type != ENetworkFailure::ConnectionTimeout &&
		Type != ENetworkFailure::PendingConnectionFailure && Type != ENetworkFailure::FailureReceived) return;
	if (!Reservation.IsValid())
	{
		bShowRetry = true;
		return;
	}
	if (bWaiting) return;
	if (const APlayerController* PC = GetFirstLocalPlayerController()) Remember(PC->GetPlayerState<ACalyxPlayerState>());
	bWaiting = true;
	NextAttempt = FPlatformTime::Seconds() + 0.75;
	EndOfWindow = FPlatformTime::Seconds() + 12.0;
}

void UCalyxGuestSession::StartAttempt()
{
	APlayerController* PC = GetFirstLocalPlayerController();
	if (!PC || !PC->GetWorld() || PC->GetWorld()->GetNetMode() != NM_Standalone) return;
	if (const FWorldContext* Context = GEngine->GetWorldContextFromWorld(PC->GetWorld()))
		if (Context->PendingNetGame || !Context->TravelURL.IsEmpty()) return;
	// Only the development launcher's loopback server can be retried.
	PC->ClientTravel(LocalServer(), TRAVEL_Absolute);
	NextAttempt = FPlatformTime::Seconds() + 2.0;
}

void UCalyxGuestSession::Retry()
{
	if (!bShowRetry) return;
	bShowRetry = false;
	bWaiting = true;
	NextAttempt = FPlatformTime::Seconds();
	EndOfWindow = NextAttempt + 12.0;
}

bool UCalyxGuestSession::UpdateConnection(float)
{
	if (bRestorePending)
		if (const APlayerController* PC = GetFirstLocalPlayerController(); PC && PC->GetNetMode() == NM_Client)
			RestoreChat(PC->GetPlayerState<ACalyxPlayerState>());
#if WITH_EDITOR
	if (GuestCheck) GuestCheck->Step(*this);
	if (CombatCheck) CombatCheck->Step(*this);
	if (ReturnCheck) ReturnCheck->Step(*this);
#endif
	if (!bWaiting || !GEngine) return true;
	const double Now = FPlatformTime::Seconds();
	if (Now >= EndOfWindow)
	{
		bWaiting = false;
		bShowRetry = true;
		Reservation.Invalidate();
		bRestorePending = false;
		RestoreChat(nullptr);
	}
	else if (Now >= NextAttempt) StartAttempt();
	return true;
}
