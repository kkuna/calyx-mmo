#include "GuestSessionCheck.h"

#if WITH_EDITOR
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxGuestSession.h"
#include "CalyxSocial.h"
#include "CalyxWorld.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

void FGuestSessionCheck::Finish(bool bPassed, const TCHAR* Why)
{
	UE_LOG(LogCalyx, Display, TEXT("GUESTCHECK %s guest=%d stage=%d %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"), Role, Stage, Why);
	Stage = -1;
	FPlatformMisc::RequestExit(false);
}

void FGuestSessionCheck::Step(UCalyxGuestSession& Session)
{
	if (Stage < 0) return;
	const double Now = FPlatformTime::Seconds();
	if (Now - Started > 52.0) return Finish(false, TEXT("timed out"));
	ACalyxController* PC = Cast<ACalyxController>(Session.GetFirstLocalPlayerController());
	if (!PC) return;
	if (Role == 1 && Stage == 4 && PC->GetNetMode() == NM_Standalone)
	{
		if (Now - AwayAt > 1.3)
		{
			Stage = 5;
			PC->ClientTravel(UCalyxGuestSession::LocalServer(), TRAVEL_Absolute);
		}
		return;
	}
	if (PC->GetNetMode() != NM_Client || !Session.Handle().IsValid()) return;
	ACalyxPlayerState* State = PC->GetPlayerState<ACalyxPlayerState>();
	ACalyxCharacter* C = Cast<ACalyxCharacter>(PC->GetPawn());
	if (!State || !C || State->GetGuestId().IsEmpty() || !C->IsLocallyControlled()) return;
	if (Stage == 0)
	{
		State->ServerRequestGuestProfile(Role == 3 ? TEXT("Anik") : TEXT("Tala"),
			Role == 1 ? TEXT("Juniper") : Role == 2 ? TEXT("juniper") : TEXT("Lilac"));
		if (Role == 1) C->SwapWeapon();
		Stage = 1;
		return;
	}

	const TArray<FCalyxRosterEntry> Roster = State->GetRoster();
	const TArray<FCalyxChatMessage> Chat = State->GetVisibleChatHistory();
	auto Received = [&Chat](const TCHAR* Text)
	{
		return Chat.ContainsByPredicate([Text](const FCalyxChatMessage& Message) { return Message.Text == Text; });
	};
	auto Send = [State](const TCHAR* Input)
	{
		ECalyxChatChannel Channel = ECalyxChatChannel::Say;
		State->SubmitChatInput(Input, ECalyxChatChannel::Say, Channel);
	};
	if (Role == 3 && Received(TEXT("hidden trail"))) return Finish(false, TEXT("party channel crossed the group boundary"));
	if (Stage == 1)
	{
		TSet<FString> Names;
		int32 PartyCount = 0;
		for (const auto& Member : Roster)
		{
			Names.Add(Member.DisplayName);
			if (Member.PartyLabel.Equals(TEXT("juniper"), ESearchCase::IgnoreCase))
			{
				++PartyCount;
				if (!Member.bIsSelf) OtherId = Member.GuestId;
			}
		}
		if (Roster.Num() != 3 || Names.Num() != 3 || !Names.Contains(TEXT("Tala")) || !Names.Contains(TEXT("Anik")) || PartyCount != 2) return;
		if (Role == 1)
		{
			if (C->Weapon != ECalyxWeapon::Bow) return;
			OriginalId = State->GetGuestId();
			OriginalName = State->GetGuestDisplayName();
			OriginalSpot = C->GetActorLocation();
			Seat = C->Seat;
			Send(TEXT("/party hidden trail"));
			Send(TEXT("/say ford"));
		}
		Stage = 2;
		return;
	}
	if (Stage == 2)
	{
		if (!Received(TEXT("ford"))) return;
		if (Role != 3 && !Received(TEXT("hidden trail"))) return Finish(false, TEXT("party member missed private message"));
		if (Role == 2)
		{
			State->ToggleGuestMuted(OtherId);
			if (State->GetVisibleChatHistory().ContainsByPredicate([](const FCalyxChatMessage& M) { return M.Text == TEXT("ford"); }))
				return Finish(false, TEXT("mute did not hide chat"));
			State->ToggleGuestMuted(OtherId);
			Send(TEXT("/say two ready"));
		}
		if (Role == 3) Send(TEXT("/say three ready"));
		Stage = 3;
		return;
	}
	if (Role != 1)
	{
		for (const auto& Row : Roster)
			if (Row.bAway && (Role == 3 || Row.GuestId == OtherId)) bSawAway = true;
		if (Received(TEXT("back")) && !bSawReturn)
		{
			if (!bSawAway) return Finish(false, TEXT("missing away status"));
			if (Roster.Num() != 3 || Roster.ContainsByPredicate([](const FCalyxRosterEntry& R){return R.bAway;})) return;
			bSawReturn = true;
			Send(Role == 2 ? TEXT("/say two here") : TEXT("/say three here"));
		}
		if (Received(TEXT("done"))) return Finish(true, TEXT("delivery, privacy and away status"));
		return;
	}
	if (Stage == 3 && Received(TEXT("two ready")) && Received(TEXT("three ready")))
	{
		// Actual world travel drops the connection. Only the game instance survives the trip.
		if (!State->ToggleGuestMuted(OtherId)) return Finish(false, TEXT("could not quiet party member"));
		Session.Remember(State);
		Stage = 4;
		AwayAt = Now;
		UGameplayStatics::OpenLevel(PC, FName(TEXT("/Game/Calyx/Clearing")), true);
		return;
	}
	if (Stage == 5 && !State->GetPartyLabel().IsEmpty())
	{
		if (State->GetGuestId() != OriginalId || State->GetGuestDisplayName() != OriginalName || C->Seat != Seat)
			return Finish(false, TEXT("seat or identity changed"));
		if (C->Weapon != ECalyxWeapon::Bow || FVector::Distance(C->GetActorLocation(), OriginalSpot) > 25.0) return;
		if (!Received(TEXT("ford"))) return Finish(false, TEXT("recent chat missing"));
		if (!State->GetMutedGuestIds().Contains(OtherId)) return Finish(false, TEXT("mute list missing"));
		State->ToggleGuestMuted(OtherId);
		Send(TEXT("/say back"));
		Stage = 6;
	}
	else if (Stage == 6 && Received(TEXT("two here")) && Received(TEXT("three here")))
	{
		Send(TEXT("/say done"));
		Stage = 7;
	}
	else if (Stage == 7 && Received(TEXT("done"))) Finish(true, TEXT("seat, name, party, equipment, chat and position retained"));
}
#endif
