#include "CalyxWorld.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "HuntPlayerComponent.h"
#include "CalyxGuestSession.h"
#include "CalyxFitting.h"
#include "CalyxCombatComponent.h"
#include "CalyxSocial.h"
#include "CalyxSocialPanel.h"
#include "CalyxProfilePanel.h"
#include "CalyxDesktop.h"
#include "CalyxActionMap.h"
#include "CalyxProfileComponent.h"
#include "RelayLandmark.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

void ACalyxGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
	ACalyxController* PC = Cast<ACalyxController>(NewPlayer);
	if (bAutomated || !PC || IsNetMode(NM_Standalone) || PC->IsLocalController())
	{
		Super::HandleStartingNewPlayer_Implementation(NewPlayer);
		return;
	}
	// A fresh controller presents a local guest handle on its own connection. Until then it owns no seat.
	PC->bAwaitingGuest = true;
	PC->ClientRequestGuest();
}

void ACalyxController::ClientRequestGuest_Implementation()
{
	const UCalyxGuestSession* Session = GetGameInstance<UCalyxGuestSession>();
	ServerJoinGuest(Session ? Session->Handle() : FGuid());
}

void ACalyxController::ServerJoinGuest_Implementation(FGuid Handle)
{
	if (bAwaitingGuest && !GetPawn())
		if (ACalyxGameMode* Mode = GetWorld()->GetAuthGameMode<ACalyxGameMode>())
			Mode->AdmitGuest(this, Handle);
}

void ACalyxGameMode::AdmitGuest(ACalyxController* PC, FGuid Handle)
{
	ExpireGuests();
	PC->bAwaitingGuest = false;
	ACalyxPlayerState* State = PC->GetPlayerState<ACalyxPlayerState>();
	bool bResumed = false;
	if (FCalyxGuestHold* Held = Holds.Find(Handle); State && Held && Held->State.IsValid() && Held->Pawn.IsValid())
	{
		ACalyxCharacter* Saved = Held->Pawn.Get();
		ACalyxPlayerState* Prior = Held->State.Get();
		if (State->ServerRestoreGuestSnapshot(Prior->ExportGuestSnapshot()))
		{
			// Keeping the same pawn retains its outfit, health and cooldowns. Hunt credit follows the guest ID.
			PC->Possess(Saved);
			Saved->Hunt->ServerRefreshRights();
			PC->SetControlRotation(Held->View);
			PC->ClientSetRotation(Held->View);
			Prior->Destroy();
			Holds.Remove(Handle);
			bResumed = true;
		}
	}
	if (!bResumed) Super::HandleStartingNewPlayer_Implementation(PC);
	if (!PC->GetPawn())
	{
		PC->ClientReturnToMainMenuWithTextReason(FText::FromString(TEXT("All twenty places in the Reach are taken or reserved.")));
		return;
	}
	PC->GuestHandle = FGuid::NewGuid();
	PC->ClientGuestJoined(PC->GuestHandle, bResumed);
	UE_LOG(LogCalyx, Display, TEXT("Guest %s, %d seat(s) held"), bResumed ? TEXT("resumed") : TEXT("joined"), Holds.Num());
}

void ACalyxController::ClientGuestJoined_Implementation(FGuid Handle, bool bResumed)
{
	if (UCalyxGuestSession* Session = GetGameInstance<UCalyxGuestSession>())
		Session->Accepted(Handle, bResumed, GetPlayerState<ACalyxPlayerState>());
}

bool ACalyxGameMode::HoldGuest(ACalyxController* PC)
{
	ACalyxCharacter* Pawn = Cast<ACalyxCharacter>(PC->GetPawn());
	ACalyxPlayerState* State = PC->GetPlayerState<ACalyxPlayerState>();
	if (bAutomated || !PC->GuestHandle.IsValid() || !IsValid(Pawn) || !State || GetWorld()->bIsTearingDown) return false;
	Holds.Add(PC->GuestHandle, FCalyxGuestHold{Pawn, State, PC->GetControlRotation(), FPlatformTime::Seconds() + 12.0});
	Pawn->SetSprinting(false);
	Pawn->SetAiming(false);
	Pawn->StopJumping();
	Pawn->Combat->CancelInput();
	Pawn->GetCharacterMovement()->StopMovementImmediately();
	// A held pawn cannot sample new safe ground after its controller leaves.
	if (Pawn->Profile) Pawn->Profile->ServerCheckpoint();
	PC->UnPossess();
	Pawn->SetPlayerState(State);
	State->SetOwner(nullptr);
	State->ServerSetAway(true);
	Pawn->ForceNetUpdate();
	UE_LOG(LogCalyx, Display, TEXT("Guest away, holding seat %s for 12 seconds"), *Pawn->SeatName());
	return true;
}

void ACalyxGameMode::ExpireGuests()
{
	const double Now = FPlatformTime::Seconds();
	for (auto It = Holds.CreateIterator(); It; ++It)
	{
		FCalyxGuestHold& Held = It.Value();
		if (Now < Held.Until && Held.Pawn.IsValid() && Held.State.IsValid()) continue;
		if (ACalyxCharacter* Pawn = Held.Pawn.Get()) Pawn->Destroy();
		if (ACalyxPlayerState* State = Held.State.Get()) State->Destroy();
		It.RemoveCurrent();
		UE_LOG(LogCalyx, Display, TEXT("Guest reservation expired"));
	}
}

void ACalyxController::PawnLeavingGame()
{
	ACalyxGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ACalyxGameMode>() : nullptr;
	bHoldingGuest = Mode && Mode->HoldGuest(this);
	if (!bHoldingGuest) Super::PawnLeavingGame();
}

void ACalyxController::CleanupPlayerState()
{
	if (bHoldingGuest) SetPlayerState(nullptr);
	else Super::CleanupPlayerState();
}

void ACalyxController::EndPlay(const EEndPlayReason::Type Reason)
{
	if (IsLocalController() && GetNetMode() == NM_Client)
		if (UCalyxGuestSession* Session = GetGameInstance<UCalyxGuestSession>())
			Session->Remember(GetPlayerState<ACalyxPlayerState>());
	if (ProfilePanel)
	{
		ProfilePanel->Shutdown();
		ProfilePanel.Reset();
	}
	if (SocialPanel)
	{
		SocialPanel->Shutdown();
		SocialPanel.Reset();
	}
	if (ActionMap) { ActionMap->Shutdown(); ActionMap.Reset(); }
	if (Desktop) { Desktop->Shutdown(); Desktop.Reset(); }
	Super::EndPlay(Reason);
}

void ACalyxController::ServerResetTrail_Implementation()
{
	ACalyxCharacter* C = Cast<ACalyxCharacter>(GetPawn());
	const double Now = GetWorld()->GetTimeSeconds();
	if (!C || !C->CanAct() || C->IsDodging() || Now < PreviousReset + 5.0) return;
	// Leave Redrock via the return dial. Home must not bypass rescue or disengage rules.
	if (C->Hunt->IsInFoundry()) return;
	const int32 Slot = C->Seat % 2 ? (C->Seat + 1) / 2 : -C->Seat / 2;
	const FRotator Facing(0, Slot * 18.0, 0);
	const FVector At = FVector(300, 0, 95) - Facing.Vector() * 1250;
	if (!C->TeleportTo(At, Facing)) return;
	PreviousReset = Now;
	C->GetCharacterMovement()->StopMovementImmediately();
	C->SetAiming(false);
	C->SetSprinting(false);
	C->Combat->CancelInput();
	C->Fitting->ResetForTrail();
	SetControlRotation(Facing);
	ClientSetRotation(FRotator(-6, Facing.Yaw, 0));
	ClientResetTrail();
}

void ACalyxController::ClientResetTrail_Implementation()
{
	if (ACalyxCharacter* C = Cast<ACalyxCharacter>(GetPawn()))
	{
		C->Fitting->Close(false);
		C->SetAiming(false);
		C->SetSprinting(false);
	}
	ResetCalyxTrail(this);
}
