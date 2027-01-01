#include "CalyxBullSaveCheck.h"

#if WITH_EDITOR

#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxGear.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileTypes.h"
#include "CalyxWorld.h"
#include "HuntBullPilot.h"
#include "HuntPlayerComponent.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace CalyxBullSaveCheck
{
namespace
{
	constexpr double SeatSettleSec = 0.45;
	constexpr double RpcRetryIntervalSec = 1.25;
	constexpr double OnboardingTimeoutSec = 50.0;

	// 20 unique clean alphabetic names (3..20 chars, letters + single space; valid per CalyxGear::CheckName).
	constexpr const TCHAR* SeatNames[20] = {
		TEXT("Alden Vale"),
		TEXT("Bram Reed"),
		TEXT("Cora Flint"),
		TEXT("Dax Hollow"),
		TEXT("Elin Crest"),
		TEXT("Fenn Brook"),
		TEXT("Gale Thorn"),
		TEXT("Hana Ridge"),
		TEXT("Ivor Ash"),
		TEXT("Juno Lark"),
		TEXT("Kael Moss"),
		TEXT("Lira Stone"),
		TEXT("Milo Glen"),
		TEXT("Nora Drift"),
		TEXT("Orin Cliff"),
		TEXT("Pia Marsh"),
		TEXT("Quin Heath"),
		TEXT("Rhea Dell"),
		TEXT("Soren Crag"),
		TEXT("Tala Spire"),
	};

	FCalLook MakeLookForSeat(int32 Seat)
	{
		const int32 S = FMath::Clamp(Seat, 0, 19);
		FCalLook Look;
		Look.Build = static_cast<uint8>(S % 3);
		Look.Face = static_cast<uint8>(S % 5);
		Look.Tone = static_cast<uint8>(S % 7);
		Look.Style = static_cast<uint8>(S % 5);
		Look.Hair = static_cast<uint8>(S % 9);
		Look.Iris = static_cast<uint8>(S % 6);
		Look.Freckles = static_cast<uint8>(S % 3);
		Look.Mark = static_cast<uint8>(S % 5);
		Look.Pigment = static_cast<uint8>(S % 4);
		Look.Dye = static_cast<uint8>(S % 8);
		Look.bHideHelmet = false;
		return Look;
	}

	const TCHAR* StepName(ECalProfileStep Step)
	{
		switch (Step)
		{
		case ECalProfileStep::Guest:   return TEXT("Guest");
		case ECalProfileStep::Choose:  return TEXT("Choose");
		case ECalProfileStep::Loading: return TEXT("Loading");
		case ECalProfileStep::Create:  return TEXT("Create");
		case ECalProfileStep::Ready:   return TEXT("Ready");
		case ECalProfileStep::Playing: return TEXT("Playing");
		case ECalProfileStep::Failed:  return TEXT("Failed");
		default:                       return TEXT("Unknown");
		}
	}

	FString EscapeJson(const FString& In)
	{
		FString Out;
		Out.Reserve(In.Len());
		for (TCHAR Ch : In)
		{
			if (Ch == TEXT('"') || Ch == TEXT('\\') || Ch < 32)
			{
				Out.AppendChar(TEXT('_'));
			}
			else
			{
				Out.AppendChar(Ch);
			}
		}
		return Out;
	}

	struct FOnboardState
	{
		double StartedAt = -1.0;
		double ChooseSeenAt = -1.0;
		double NextOpenAt = -1.0;
		double NextCreateAt = -1.0;
		double NextEnterAt = -1.0;
		bool bLoggedReady = false;
		bool bLoggedError = false;
	};

	TMap<TWeakObjectPtr<ACalyxController>, FOnboardState> GOnboardStates;

	void PruneOnboardStates()
	{
		if (GOnboardStates.Num() <= 24)
		{
			return;
		}
		for (auto It = GOnboardStates.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}
	}
} // namespace

bool IsEnabled()
{
	static const bool bEnabled =
		FParse::Param(FCommandLine::Get(), TEXT("HuntTest"))
		&& FParse::Param(FCommandLine::Get(), TEXT("HuntBull"))
		&& FParse::Param(FCommandLine::Get(), TEXT("CalyxBullSaveCheck"));
	return bEnabled;
}

const TCHAR* HeroNameForSeat(int32 Seat)
{
	return SeatNames[FMath::Clamp(Seat, 0, 19)];
}

bool TickClientPreGo(ACalyxController& PC, float /*Dt*/)
{
	if (!IsEnabled() || !PC.IsLocalController())
	{
		return false;
	}
	UWorld* World = PC.GetWorld();
	ACalyxCharacter* Me = Cast<ACalyxCharacter>(PC.GetPawn());
	if (!World || !IsValid(Me) || !IsValid(Me->Profile))
	{
		return false;
	}

	PruneOnboardStates();
	FOnboardState& St = GOnboardStates.FindOrAdd(&PC);
	const double Now = FPlatformTime::Seconds();
	if (St.StartedAt < 0.0)
	{
		St.StartedAt = Now;
	}

	UCalyxProfileComponent& Profile = *Me->Profile;
	const int32 Seat = FMath::Clamp(static_cast<int32>(Me->Seat), 0, 19);
	const int32 TargetSlot = Seat + 1;

	if (!Profile.Enabled())
	{
		if (!St.bLoggedError && (Now - St.StartedAt) > 10.0)
		{
			St.bLoggedError = true;
			UE_LOG(LogCalyx, Error, TEXT("BULLSAVECHECK FAIL seat=%s profile mode is disabled (check -CalyxProfiles -CalyxLocalGuests -CalyxProfileTest=<id>)"),
				*Me->SeatName());
		}
		return false;
	}

	const ECalProfileStep Step = Profile.Step();
	if (Step == ECalProfileStep::Failed)
	{
		if (!St.bLoggedError)
		{
			St.bLoggedError = true;
			UE_LOG(LogCalyx, Error, TEXT("BULLSAVECHECK FAIL seat=%s slot=%d entered Failed notice='%s'"),
				*Me->SeatName(), TargetSlot, *Profile.Notice());
		}
		return false;
	}

	if (!St.bLoggedReady && (Now - St.StartedAt) > OnboardingTimeoutSec)
	{
		if (!St.bLoggedError)
		{
			St.bLoggedError = true;
			UE_LOG(LogCalyx, Error, TEXT("BULLSAVECHECK FAIL seat=%s slot=%d onboarding timeout step=%s busy=%d notice='%s'"),
				*Me->SeatName(), TargetSlot, StepName(Step), Profile.Busy() ? 1 : 0, *Profile.Notice());
		}
		return false;
	}

	if (Step == ECalProfileStep::Playing)
	{
		if (Profile.Busy() || Profile.LocalSlot() != TargetSlot || Profile.Progress().Revision < 1 || !Profile.Worn().bActive)
		{
			return false;
		}
		if (!St.bLoggedReady)
		{
			St.bLoggedReady = true;
			const FCalProgress& P = Profile.Progress();
			FCalyxTelemetry::Event(
				World,
				TEXT("profile_ready"),
				FString::Printf(
					TEXT("\"me\":\"%s\",\"seat\":%d,\"slot\":%d,\"name\":\"%s\",\"rev\":%d,\"xp\":%d,\"bowXp\":%d,\"spearXp\":%d,\"maulXp\":%d,\"pulseXp\":%d,\"menderXp\":%d,\"shards\":%d,\"salvage\":%d,\"items\":%d"),
					*EscapeJson(Me->SeatName()),
					Seat,
					Profile.LocalSlot(),
					*EscapeJson(P.Name),
					P.Revision,
					P.XP,
					P.BowXP,
					P.SpearXP,
					P.MaulXP, P.PulseXP, P.MenderXP,
					P.Shards,
					P.Salvage,
					P.Items.Num()));
			UE_LOG(LogCalyx, Display, TEXT("BULLSAVECHECK READY seat=%s slot=%d name='%s' rev=%d items=%d"),
				*Me->SeatName(), Profile.LocalSlot(), *P.Name, P.Revision, P.Items.Num());
		}
		return true;
	}

	if (Profile.Busy() || Step == ECalProfileStep::Loading)
	{
		return false;
	}

	if (Step == ECalProfileStep::Choose)
	{
		if (St.ChooseSeenAt < 0.0)
		{
			St.ChooseSeenAt = Now;
		}
		// Wait briefly so replicated Seat (0..19) from RestartPlayer is guaranteed settled before opening slot.
		if ((Now - St.ChooseSeenAt) < SeatSettleSec)
		{
			return false;
		}
		if (Now >= St.NextOpenAt)
		{
			Profile.ServerOpen(TargetSlot);
			St.NextOpenAt = Now + RpcRetryIntervalSec;
		}
		return false;
	}

	if (Step == ECalProfileStep::Create)
	{
		if (Now >= St.NextCreateAt)
		{
			Profile.ServerCreate(HeroNameForSeat(Seat), MakeLookForSeat(Seat));
			St.NextCreateAt = Now + RpcRetryIntervalSec;
		}
		return false;
	}

	if (Step == ECalProfileStep::Ready)
	{
		if (Now >= St.NextEnterAt)
		{
			Profile.ServerEnter();
			St.NextEnterAt = Now + RpcRetryIntervalSec;
		}
		return false;
	}

	return false;
}

bool AreAllProfilesPlaying(const UWorld* World, int32 RequiredPlayers)
{
	if (!World || RequiredPlayers <= 0)
	{
		return false;
	}

	int32 TotalChars = 0;
	int32 PlayingChars = 0;
	TSet<int32> SeenSlots;
	SeenSlots.Reserve(RequiredPlayers);

	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		const ACalyxCharacter* Char = *It;
		if (!IsValid(Char) || Char->IsActorBeingDestroyed())
		{
			continue;
		}
		++TotalChars;
		const UCalyxProfileComponent* Profile = Char->Profile.Get();
		if (!Profile || !Profile->Enabled() || !Profile->Playing() || Profile->Busy())
		{
			return false;
		}
		const int32 Slot = Profile->LocalSlot();
		if (Slot < 1 || Slot > 20 || SeenSlots.Contains(Slot) || Profile->Progress().Revision < 1)
		{
			return false;
		}
		SeenSlots.Add(Slot);
		++PlayingChars;
	}

	return TotalChars >= RequiredPlayers && PlayingChars >= RequiredPlayers;
}

void StagePlayingSeekersInFoundry(UWorld* World)
{
	if (!IsEnabled() || !World || World->GetNetMode() == NM_Client)
	{
		return;
	}

	TArray<ACalyxCharacter*> Players;
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed())
		{
			Players.Add(*It);
		}
	}
	Players.Sort([](const ACalyxCharacter& A, const ACalyxCharacter& B) { return A.Seat < B.Seat; });

	for (ACalyxCharacter* Char : Players)
	{
		const FTransform At = HuntBullPilot::FoundryRingSpawnTransform(Char->Seat);

		Char->SetSprinting(false);
		Char->SetAiming(false);
		Char->StopJumping();
		if (Char->Combat)
		{
			Char->Combat->ServerResetCombat();
		}
		if (Char->Hunt)
		{
			Char->Hunt->ServerCancelRescue(TEXT("stage_foundry"));
		}

		if (UCharacterMovementComponent* Move = Char->GetCharacterMovement())
		{
			Move->StopMovementImmediately();
			Move->DefaultLandMovementMode = MOVE_Walking;
			Move->SetMovementMode(MOVE_Walking);
		}

		Char->SetActorLocationAndRotation(
			At.GetLocation(),
			At.Rotator(),
			false,
			nullptr,
			ETeleportType::TeleportPhysics);

		if (UCharacterMovementComponent* Move = Char->GetCharacterMovement())
		{
			Move->StopMovementImmediately();
		}

		if (AController* PC = Char->GetController())
		{
			FRotator View = At.Rotator();
			View.Pitch = -6.f;
			View.Roll = 0.f;
			PC->SetControlRotation(View);
			PC->ClientSetRotation(View);
		}

		Char->ForceNetUpdate();

		const FVector P = Char->GetActorLocation();
		const int32 Slot = Char->Profile ? Char->Profile->LocalSlot() : 0;
		FCalyxTelemetry::Event(
			World,
			TEXT("profile_staged"),
			FString::Printf(
				TEXT("\"who\":\"%s\",\"seat\":%d,\"slot\":%d,\"p\":[%.1f,%.1f,%.1f],\"yaw\":%.1f"),
				*EscapeJson(Char->SeatName()),
				static_cast<int32>(Char->Seat),
				Slot,
				P.X, P.Y, P.Z,
				Char->GetActorRotation().Yaw));
	}

	UE_LOG(LogCalyx, Display, TEXT("BULLSAVECHECK STAGED players=%d in Foundry ring before GoTime"), Players.Num());
}

void EmitClientProfileProgress(const UWorld* World, const ACalyxCharacter* Me, const TCHAR* StageTag)
{
	if (!World || !IsValid(Me) || !IsValid(Me->Profile) || !FCalyxTelemetry::On())
	{
		return;
	}
	const UCalyxProfileComponent& Profile = *Me->Profile;
	if (!Profile.Enabled())
	{
		return;
	}

	const FCalProgress& P = Profile.Progress();
	const int32 CharLevel = CalyxGear::Level(P.XP);
	const int32 BowMastery = CalyxGear::Mastery(P.BowXP);
	const int32 SpearMastery = CalyxGear::Mastery(P.SpearXP);
	const int32 BagCount = CalyxGear::BagCount(P);
	const bool bHasBullGauntlets = P.Items.ContainsByPredicate([](const FCalItemRow& Row)
	{
		return Row.Kind == ECalItem::BullGauntlets && Row.Quantity > 0;
	});
	const bool bHasFocusCoil = P.Items.ContainsByPredicate([](const FCalItemRow& Row)
	{
		return Row.Kind == ECalItem::FocusCoil && Row.Quantity > 0;
	});

	// Wire-level COND_OwnerOnly privacy audit: remote pawns must replicate public Outfit
	// (bActive == true) while exposing zero private FCalProgress / Slot fields.
	int32 RemotePawns = 0;
	int32 RemoteOutfitsSeen = 0;
	int32 RemotePrivateLeak = 0;
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		const ACalyxCharacter* Other = *It;
		if (!IsValid(Other) || Other == Me || Other->IsActorBeingDestroyed())
		{
			continue;
		}
		++RemotePawns;
		const UCalyxProfileComponent* OP = Other->Profile.Get();
		if (!OP)
		{
			continue;
		}
		if (OP->Worn().bActive)
		{
			++RemoteOutfitsSeen;
		}
		const FCalProgress& OProg = OP->Progress();
		if (OP->LocalSlot() != 0
			|| OProg.Revision != 0
			|| !OProg.Name.IsEmpty()
			|| OProg.Items.Num() != 0
			|| OProg.XP != 0
			|| OProg.BowXP != 0
			|| OProg.SpearXP != 0
			|| OProg.MaulXP != 0
			|| OProg.PulseXP != 0
			|| OProg.MenderXP != 0
			|| OProg.Shards != 0
			|| OProg.Salvage != 0)
		{
			++RemotePrivateLeak;
		}
	}

	FCalyxTelemetry::Event(
		World,
		TEXT("profile_progress"),
		FString::Printf(
			TEXT("\"me\":\"%s\",\"seat\":%d,\"stage\":\"%s\",\"step\":\"%s\",\"busy\":%d,\"slot\":%d,\"name\":\"%s\",\"rev\":%d,\"xp\":%d,\"level\":%d,\"bowXp\":%d,\"bowMastery\":%d,\"spearXp\":%d,\"spearMastery\":%d,\"maulXp\":%d,\"maulMastery\":%d,\"pulseXp\":%d,\"pulseMastery\":%d,\"menderXp\":%d,\"menderMastery\":%d,\"shards\":%d,\"salvage\":%d,\"itemCount\":%d,\"bagCount\":%d,\"hasBullGauntlets\":%d,\"hasFocusCoil\":%d,\"activeOutfit\":%d,\"remotePawns\":%d,\"remoteOutfitsSeen\":%d,\"remotePrivateLeak\":%d"),
			*EscapeJson(Me->SeatName()),
			static_cast<int32>(Me->Seat),
			StageTag ? StageTag : TEXT("post_claim"),
			StepName(Profile.Step()),
			Profile.Busy() ? 1 : 0,
			Profile.LocalSlot(),
			*EscapeJson(P.Name),
			P.Revision,
			P.XP,
			CharLevel,
			P.BowXP,
			BowMastery,
			P.SpearXP,
			SpearMastery,
			P.MaulXP, CalyxGear::Mastery(P.MaulXP),
			P.PulseXP, CalyxGear::Mastery(P.PulseXP),
			P.MenderXP, CalyxGear::Mastery(P.MenderXP),
			P.Shards,
			P.Salvage,
			P.Items.Num(),
			BagCount,
			bHasBullGauntlets ? 1 : 0,
			bHasFocusCoil ? 1 : 0,
			Profile.Worn().bActive ? 1 : 0,
			RemotePawns,
			RemoteOutfitsSeen,
			RemotePrivateLeak));
}
} // namespace CalyxBullSaveCheck

#endif // WITH_EDITOR
