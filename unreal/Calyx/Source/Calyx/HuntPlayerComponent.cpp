#include "HuntPlayerComponent.h"
#include "CalyxMachineLevels.h"
#include "CalyxSupportComponent.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxDebugRegistry.h"
#include "CalyxFitting.h"
#include "CalyxJournalTypes.h"
#include "CalyxProfileComponent.h"
#include "SunreachCamp.h"
#include "CalyxSocial.h"
#include "CalyxTrainingDummy.h"
#include "Calyx.h"
#include "CalyxWorld.h"
#include "ReachTraversal.h"
#include "ScrapHound.h"
#include "ReachMachine.h"
#include "BellowBull.h"
#include "CalyxHuntLedger.h"
#include "SeekerAppearanceComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Net/UnrealNetwork.h"

static_assert(CalyxPassage::ReachRimCm == ReachTraversal::Rim, "Passage rim must match ReachTraversal::Rim");

UHuntPlayerComponent::UHuntPlayerComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UHuntPlayerComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UHuntPlayerComponent, Hp);
	DOREPLIFETIME_CONDITION(UHuntPlayerComponent, Salvage, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UHuntPlayerComponent, Rights, COND_OwnerOnly);
	DOREPLIFETIME(UHuntPlayerComponent, bHasMantle);
	DOREPLIFETIME(UHuntPlayerComponent, bEquipped);
	DOREPLIFETIME(UHuntPlayerComponent, bInvulnerable);
	DOREPLIFETIME(UHuntPlayerComponent, Rescue);
	DOREPLIFETIME_CONDITION(UHuntPlayerComponent, Passage, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UHuntPlayerComponent, GapRule, COND_OwnerOnly);
}

void UHuntPlayerComponent::BeginPlay()
{
	Super::BeginPlay();
	if (HasOwnerAuthority()) GapRule = CalyxMachines::GapRule();

	if (const AActor* Owner = GetOwner())
	{
		if (HasOwnerAuthority() && !bCapturedSpawn)
		{
			SafeSpawnLocation = Owner->GetActorLocation();
			SafeSpawnRotation = Owner->GetActorRotation();
			bCapturedSpawn = true;
		}
	}

	if (!IsNetMode(NM_DedicatedServer) && bEquipped)
	{
		ApplyMantleVisual();
	}
}

void UHuntPlayerComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UWorld* World = GetWorld();
	if (World)
	{
		World->GetTimerManager().ClearTimer(RespawnTimer);
		World->GetTimerManager().ClearTimer(RecoveryTimer);
		World->GetTimerManager().ClearTimer(InvulnTimer);
		World->GetTimerManager().ClearTimer(RescueTimer);
	}

	if (HasOwnerAuthority())
	{
		const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
		const bool bWasStandingInFoundry = OwnerChar && !IsDefeated() && CalyxRescue::IsInFoundry(OwnerChar->GetActorLocation());
		if (Rescue.RescueTarget || Rescue.Rescuer)
		{
			ServerCancelRescue(TEXT("destroy"));
		}
		Rescue = FCalRescueState();
		if (bWasStandingInFoundry && World && !World->bIsTearingDown)
		{
			ServerNotifyFoundryWipeCheck(OwnerChar);
		}
	}

	Super::EndPlay(EndPlayReason);
}

bool UHuntPlayerComponent::HasOwnerAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner != nullptr && Owner->HasAuthority();
}

double UHuntPlayerComponent::GetClockTime() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0;
	}
	if (const AGameStateBase* GS = World->GetGameState())
	{
		return GS->GetServerWorldTimeSeconds();
	}
	return World->GetTimeSeconds();
}

FString UHuntPlayerComponent::PlayerTag(const ACalyxCharacter* Player)
{
	if (!Player)
	{
		return TEXT("unknown");
	}
	return Player->Seat <= 1 ? Player->SeatName() : FString::Printf(TEXT("P%d"), Player->Seat + 1);
}

void UHuntPlayerComponent::ApplyMantleVisual()
{
	if (IsNetMode(NM_DedicatedServer))
	{
		return;
	}
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}
	if (USeekerAppearanceComponent* Appearance = Owner->FindComponentByClass<USeekerAppearanceComponent>())
	{
		Appearance->SetMantleEquipped(bEquipped);
		bHasAppliedVisual = true;
		bLastAppliedEquipped = bEquipped;
	}
}

void UHuntPlayerComponent::OnRep_Hp(int32 /*OldHp*/)
{
	// Replicated HP updates drive parent HUD directly; damage direction/value arrive via MulticastDamaged.
}

void UHuntPlayerComponent::OnRep_Mantle()
{
	const bool bChanged = !bHasAppliedVisual || (bLastAppliedEquipped != bEquipped);
	ApplyMantleVisual();

	if (bChanged && !HasOwnerAuthority())
	{
		const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
		FCalyxTelemetry::Event(GetWorld(), TEXT("saw_equip"), FString::Printf(
			TEXT("\"who\":\"%s\",\"item\":\"scrap_hound_mantle\",\"has\":%d,\"equipped\":%d"),
			*PlayerTag(OwnerChar), bHasMantle ? 1 : 0, bEquipped ? 1 : 0));
	}
}

void UHuntPlayerComponent::OnRep_Rescue()
{
	// Replicated Rescue timestamps drive client HUD and pose directly with zero per-tick traffic.
}

void UHuntPlayerComponent::MulticastDamaged_Implementation(int32 AppliedDamage, FVector_NetQuantizeNormal DirToSource)
{
	LastDamage = AppliedDamage;
	LastDamageDir = DirToSource;
	LastHitTime = GetWorld() ? GetWorld()->GetTimeSeconds() : -100.f;
}

// ---------------------------------------------------------------- Foundry rescue queries

bool UHuntPlayerComponent::IsBeingRevived() const
{
	return GetRescuer() != nullptr && Rescue.ReviveEndTime > Rescue.ReviveStartTime;
}

bool UHuntPlayerComponent::IsRescuing() const
{
	return GetRescueTarget() != nullptr && Rescue.ReviveEndTime > Rescue.ReviveStartTime;
}

float UHuntPlayerComponent::DownSecondsLeft() const
{
	return CalyxRescue::DownSecondsLeft(IsDowned(), Rescue.DownEndTime, GetClockTime());
}

float UHuntPlayerComponent::DownDurationSeconds() const
{
	return CalyxRescue::DownDurationSeconds(IsDowned(), Rescue.DownStartTime, Rescue.DownEndTime);
}

float UHuntPlayerComponent::DownProgress01() const
{
	return CalyxRescue::DownProgress01(IsDowned(), Rescue.DownStartTime, Rescue.DownEndTime, GetClockTime());
}

float UHuntPlayerComponent::Revive01() const
{
	const bool bActive = IsBeingRevived() || IsRescuing();
	return CalyxRescue::ReviveProgress01(bActive, Rescue.ReviveStartTime, Rescue.ReviveEndTime, GetClockTime());
}

float UHuntPlayerComponent::ReviveSecondsLeft() const
{
	const bool bActive = IsBeingRevived() || IsRescuing();
	return CalyxRescue::ReviveSecondsLeft(bActive, Rescue.ReviveEndTime, GetClockTime());
}

ACalyxCharacter* UHuntPlayerComponent::GetRescuer() const
{
	if (!IsDowned())
	{
		return nullptr;
	}
	ACalyxCharacter* RescuerChar = Rescue.Rescuer.Get();
	return IsValid(RescuerChar) ? RescuerChar : nullptr;
}

ACalyxCharacter* UHuntPlayerComponent::GetRescueTarget() const
{
	if (IsDefeated())
	{
		return nullptr;
	}
	ACalyxCharacter* TargetChar = Rescue.RescueTarget.Get();
	return IsValid(TargetChar) ? TargetChar : nullptr;
}

double UHuntPlayerComponent::ReviveStartTime() const
{
	return (IsBeingRevived() || IsRescuing()) ? Rescue.ReviveStartTime : CalyxRescue::InactiveTime;
}

double UHuntPlayerComponent::ReviveEndTime() const
{
	return (IsBeingRevived() || IsRescuing()) ? Rescue.ReviveEndTime : CalyxRescue::InactiveTime;
}

bool UHuntPlayerComponent::IsInFoundry() const
{
	const AActor* Owner = GetOwner();
	return Owner != nullptr && CalyxRescue::IsInFoundry(Owner->GetActorLocation());
}

bool UHuntPlayerComponent::CanInteractRevive() const
{
	return FindRevivePromptTarget() != nullptr;
}

ACalyxCharacter* UHuntPlayerComponent::FindRevivePromptTarget() const
{
	return FindNearestEligibleReviveTarget(HasOwnerAuthority());
}

// ---------------------------------------------------------------- Emerald Reach <-> Foundry passage queries

FCalPassageCheck UHuntPlayerComponent::BuildPassageCheck(bool bRequireServerController) const
{
	FCalPassageCheck Check;
	const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	if (!IsValid(OwnerChar))
	{
		return Check;
	}

	float CapsuleHalfHeight = CalyxRescue::DefaultCapsuleHalfHeightCm;
	if (const UCapsuleComponent* Capsule = OwnerChar->GetCapsuleComponent())
	{
		CapsuleHalfHeight = FMath::Max(20.f, Capsule->GetScaledCapsuleHalfHeight());
	}

	const ACalyxPlayerState* PS = OwnerChar->GetPlayerState<ACalyxPlayerState>();
	const UCharacterMovementComponent* Move = OwnerChar->GetCharacterMovement();

	Check.Location = OwnerChar->GetActorLocation();
	Check.FeetZ = Check.Location.Z - static_cast<double>(CapsuleHalfHeight);
	Check.Now = GetClockTime();
	Check.LastPassageTime = Passage.LastPassageTime;
	Check.FoundryEngagedUntil = Passage.FoundryEngagedUntil;
	Check.bAlive = !IsDefeated();
	Check.bDowned = IsDowned();
	Check.bRescuing = IsRescuing();
	Check.bConnected = !bRequireServerController || OwnerChar->GetController() != nullptr;
	Check.bAway = PS != nullptr && PS->IsAway();
	Check.bGrounded = Move != nullptr && Move->IsMovingOnGround();
	Check.bDodging = OwnerChar->IsDodging();
	Check.bInCombat = IsPlayerInCombat(OwnerChar);
	Check.bFittingActive = OwnerChar->Fitting != nullptr
		&& (OwnerChar->Fitting->IsPreviewing() || OwnerChar->Fitting->IsPending());
	return Check;
}

bool UHuntPlayerComponent::CanEnterFoundry() const
{
	return CalyxPassage::ValidateEnterFoundry(BuildPassageCheck(HasOwnerAuthority())) == ECalPassageBlockReason::None;
}

bool UHuntPlayerComponent::CanLeaveFoundry() const
{
	return CalyxPassage::ValidateLeaveFoundry(BuildPassageCheck(HasOwnerAuthority())) == ECalPassageBlockReason::None;
}

void UHuntPlayerComponent::ServerMarkFoundryEngaged(float DurationSec)
{
	if (!HasOwnerAuthority() || DurationSec <= 0.f || !IsInFoundry())
	{
		return;
	}
	const double Until = GetClockTime() + static_cast<double>(DurationSec);
	if (Until > Passage.FoundryEngagedUntil + 0.05)
	{
		Passage.FoundryEngagedUntil = Until;
		if (AActor* Owner = GetOwner())
		{
			Owner->ForceNetUpdate();
		}
	}
}

// ---------------------------------------------------------------- salvage & ledger

FCalHuntLedger& ACalyxGameMode::Ledger()
{
	if (!HuntLedger) HuntLedger = MakeShared<FCalHuntLedger>();
	return *HuntLedger;
}

void UHuntPlayerComponent::SetRight(AActor* Wreck, uint32 Life, bool bEarned)
{
	const int32 Removed = Rights.RemoveAllSwap([Wreck](const FCalWreckRight& Right)
	{
		return !IsValid(Right.Wreck.Get()) || Right.Wreck == Wreck;
	}, EAllowShrinking::No);
	if (bEarned)
	{
		FCalWreckRight& Right = Rights.AddDefaulted_GetRef();
		Right.Wreck = Wreck;
		Right.Life = Life;
	}
	if (Removed || bEarned) GetOwner()->ForceNetUpdate();
}

void UHuntPlayerComponent::NotifyWreck(AActor& Wreck, uint32 Life, const FCalyxHuntCredit& Credit)
{
	if (!Wreck.HasAuthority()) return;
	for (TActorIterator<ACalyxCharacter> It(Wreck.GetWorld()); It; ++It)
		if (It->Hunt) It->Hunt->SetRight(&Wreck, Life, Credit.CanClaim(It->HuntGuestId()));
}

void UHuntPlayerComponent::ServerRefreshRights()
{
	ACalyxCharacter* Player = Cast<ACalyxCharacter>(GetOwner());
	if (!HasOwnerAuthority() || !Player) return;
	Rights.Reset();
	for (TActorIterator<AScrapHound> It(GetWorld()); It; ++It)
		if (It->EarnedSalvage(Player)) SetRight(*It, It->Epoch(), true);
	for (TActorIterator<AReachMachine> It(GetWorld()); It; ++It)
		if (It->EarnedSalvage(Player)) SetRight(*It, It->Epoch(), true);
	for (TActorIterator<ABellowBull> It(GetWorld()); It; ++It)
		if (It->EarnedSalvage(Player)) SetRight(*It, It->Epoch(), true);
	Player->ForceNetUpdate();
}

bool UHuntPlayerComponent::HasSalvageRight(const AActor* Wreck, uint32 Life) const
{
	return IsValid(Wreck) && Rights.ContainsByPredicate([Wreck, Life](const FCalWreckRight& Right)
	{
		return Right.Wreck == Wreck && Right.Life == Life;
	});
}

bool UHuntPlayerComponent::InClaimRange(const AActor* Wreck, uint32 Life, float Radius) const
{
	if (IsDefeated() || !GetOwner()) return false;
	const FVector Delta = GetOwner()->GetActorLocation() - Wreck->GetActorLocation();
	return FMath::Abs(Delta.Z) <= 240.f && Delta.SizeSquared2D() <= Radius * Radius
		&& HasSalvageRight(Wreck, Life);
}

bool UHuntPlayerComponent::CanSalvage(const AScrapHound* Wreck) const
{
	return IsValid(Wreck) && Wreck->IsDead() && InClaimRange(Wreck, Wreck->Epoch(), AScrapHound::LootClaimRadius);
}

bool UHuntPlayerComponent::CanSalvage(const AReachMachine* Wreck) const
{
	return IsValid(Wreck) && Wreck->IsDead() && InClaimRange(Wreck, Wreck->Epoch(), Wreck->LootClaimRadiusCm());
}

bool UHuntPlayerComponent::HasUnclaimedSalvage(const AScrapHound* Wreck) const
{
	return IsValid(Wreck) && Wreck->IsDead() && HasSalvageRight(Wreck, Wreck->Epoch());
}

bool UHuntPlayerComponent::HasUnclaimedSalvage(const AReachMachine* Wreck) const
{
	return IsValid(Wreck) && Wreck->IsDead() && HasSalvageRight(Wreck, Wreck->Epoch());
}

bool UHuntPlayerComponent::HasUnclaimedSalvage(const ABellowBull* Wreck) const
{
	return IsValid(Wreck) && Wreck->IsDead() && IsInFoundry() && HasSalvageRight(Wreck, Wreck->Epoch());
}

bool UHuntPlayerComponent::CanSalvage(const ABellowBull* Wreck) const
{
	if (!HasUnclaimedSalvage(Wreck) || !InClaimRange(Wreck, Wreck->Epoch(), Wreck->LootClaimRadiusCm()))
	{
		return false;
	}
	const ACalyxCharacter* Player = Cast<ACalyxCharacter>(GetOwner());
	return Player != nullptr && Wreck->HasClaimLineOfSight(Player);
}

void UHuntPlayerComponent::OnRep_GapRule()
{
	const APawn* Seeker = Cast<APawn>(GetOwner());
	if (!HasOwnerAuthority() && Seeker && Seeker->IsLocallyControlled()) CalyxMachines::SetLocalGap(GapRule);
}

void UHuntPlayerComponent::OnRep_Salvage(int32 Previous)
{
	if (Salvage <= Previous) return;
	LastSalvageGain = Salvage - Previous;
	LastSalvageTime = GetWorld()->GetTimeSeconds();
}

bool UHuntPlayerComponent::ServerGrant(AActor& Wreck, FCalyxHuntCredit& Credit, FCalHuntDrop Drop)
{
	ACalyxCharacter* Player = Cast<ACalyxCharacter>(GetOwner());
	ACalyxGameMode* Mode = GetWorld()->GetAuthGameMode<ACalyxGameMode>();
	if (!Player || !Mode || !HasOwnerAuthority() || !Player->CanAct() || !Player->GetController()) return false;
	const FString Id = Player->HuntGuestId();
	if (!Credit.CanClaim(Id)) return false;
	if (Player->Profile->Enabled())
	{
		static uint64 NextAwardSeq = 0;
		const uint64 AwardId = ++NextAwardSeq;
		const FString AcceptedWho = PlayerTag(Player);
		const double AcceptedWall = FPlatformTime::Seconds();

		const auto Hold = Credit.DeferredHold(Id, Player->Weapon, GetWorld()->GetTimeSeconds() + FCalyxHuntCredit::FullBagHoldSec);

		// No UObject, reference into an actor, or mutable character state crosses the worker boundary.
		auto Publish = [Owner = TWeakObjectPtr<ACalyxCharacter>(Player), WreckRef = TWeakObjectPtr<AActor>(&Wreck),
			Take = Credit.DeferredClaim(Id), Hold, Id, Drop, AwardId, AcceptedWho, AcceptedWall](bool bCommitted)
		{
			const double CallbackWall = FPlatformTime::Seconds();
			ACalyxCharacter* Seeker = Owner.Get();
			if (!bCommitted)
			{
				if (Seeker)
				{
					if (Seeker->HuntGuestId() == Id && Seeker->Profile->AwardNeedsSpace()) Hold();
					FCalyxTelemetry::Event(Seeker->GetWorld(), TEXT("award_committed"), FString::Printf(
						TEXT("\"who\":\"%s\",\"kind\":\"%s\",\"parts\":%u,\"broken\":%u,\"epoch\":%u,\"awardId\":%llu,\"seq\":2,\"committed\":0,\"sameLife\":0,\"acceptWall\":%.6f,\"callbackWall\":%.6f,\"acceptToCallbackMs\":%.3f"),
						*AcceptedWho, *Drop.Kind, uint32(Drop.Parts), uint32(Drop.Broken), Drop.Epoch,
						static_cast<unsigned long long>(AwardId), AcceptedWall, CallbackWall,
						(CallbackWall - AcceptedWall) * 1000.0));
				}
				return;
			}
			const bool bSameLife = Take();
			if (!Seeker || Seeker->HuntGuestId() != Id) return;
			if (bSameLife && WreckRef.IsValid()) Seeker->Hunt->SetRight(WreckRef.Get(), 0, false);
			FCalyxTelemetry::Event(Seeker->GetWorld(), TEXT("award_committed"), FString::Printf(
				TEXT("\"who\":\"%s\",\"kind\":\"%s\",\"parts\":%u,\"broken\":%u,\"epoch\":%u,\"awardId\":%llu,\"seq\":2,\"committed\":1,\"sameLife\":%d,\"acceptWall\":%.6f,\"callbackWall\":%.6f,\"acceptToCallbackMs\":%.3f"),
				*PlayerTag(Seeker), *Drop.Kind, uint32(Drop.Parts), uint32(Drop.Broken), Drop.Epoch,
				static_cast<unsigned long long>(AwardId), bSameLife ? 1 : 0, AcceptedWall, CallbackWall,
				(CallbackWall - AcceptedWall) * 1000.0));
			Seeker->Hunt->PublishSalvage(Seeker, Drop, Seeker->Profile->Progress().Salvage);
		};
		const bool bAccepted = Player->Profile->ServerAward(Credit.LifeKey(), Drop.Kind, Drop.Parts, MoveTemp(Publish), Credit.EarnedWith(Id), Drop.Level);
		if (bAccepted)
		{
			FCalyxTelemetry::Event(GetWorld(), TEXT("award_accepted"), FString::Printf(
				TEXT("\"who\":\"%s\",\"kind\":\"%s\",\"parts\":%u,\"broken\":%u,\"epoch\":%u,\"awardId\":%llu,\"seq\":1,\"acceptWall\":%.6f"),
				*AcceptedWho, *Drop.Kind, uint32(Drop.Parts), uint32(Drop.Broken), Drop.Epoch,
				static_cast<unsigned long long>(AwardId), AcceptedWall));
		}
		else if (Player->Profile->AwardNeedsSpace())
		{
			Hold();
		}
		return bAccepted;
	}

	int32 Total = 0;
	if (!Mode->Ledger().Grant(Id, Credit.LifeKey(), Drop.Kind, Drop.Parts, Drop.bMantle, Total)) return false;
	verify(Credit.Claim(Id));
	SetRight(&Wreck, 0, false);
	PublishSalvage(Player, Drop, Total);
	return true;
}

void UHuntPlayerComponent::PublishSalvage(ACalyxCharacter* Player, const FCalHuntDrop& Drop, int32 Total)
{
	const int32 Previous = Salvage;
	Salvage = Total;
	if (!IsNetMode(NM_DedicatedServer)) OnRep_Salvage(Previous);
	const FString Who = PlayerTag(Player);
	const bool bProfileMode = Player->Profile && Player->Profile->Enabled();
	if (bProfileMode)
	{
		FCalyxTelemetry::Event(GetWorld(), TEXT("salvage"), FString::Printf(
			TEXT("\"who\":\"%s\",\"kind\":\"%s\",\"parts\":%u,\"gain\":%d,\"total\":%d,\"stage\":\"post_commit\",\"seq\":3"),
			*Who, *Drop.Kind, uint32(Drop.Parts), Salvage - Previous, Salvage));
	}
	else
	{
		FCalyxTelemetry::Event(GetWorld(), TEXT("salvage"), FString::Printf(
			TEXT("\"who\":\"%s\",\"kind\":\"%s\",\"parts\":%u,\"gain\":%d,\"total\":%d"),
			*Who, *Drop.Kind, uint32(Drop.Parts), Salvage - Previous, Salvage));
	}
	if (Drop.bMantle && !bProfileMode)
	{
		const bool bFirst = !bHasMantle;
		const bool bApply = bFirst || !bEquipped;
		bHasMantle = bEquipped = true;
		FCalyxTelemetry::Event(GetWorld(), TEXT("claim"), FString::Printf(
			TEXT("\"who\":\"%s\",\"item\":\"scrap_hound_mantle\",\"first\":%d"), *Who, bFirst ? 1 : 0));
		if (bApply)
		{
			ApplyMantleVisual();
			FCalyxTelemetry::Event(GetWorld(), TEXT("equip"), FString::Printf(
				TEXT("\"who\":\"%s\",\"item\":\"scrap_hound_mantle\",\"equipped\":1,\"auto\":1"), *Who));
		}
	}
	else if (bProfileMode)
	{
		FCalyxTelemetry::Event(GetWorld(), TEXT("claim"), FString::Printf(
			TEXT("\"kind\":\"%s\",\"who\":\"%s\",\"broken\":%u,\"epoch\":%u,\"stage\":\"post_commit\",\"seq\":4"),
			*Drop.Kind, *Who, uint32(Drop.Broken), Drop.Epoch));
	}
	else
	{
		FCalyxTelemetry::Event(GetWorld(), TEXT("claim"), FString::Printf(
			TEXT("\"kind\":\"%s\",\"who\":\"%s\",\"broken\":%u,\"epoch\":%u"),
			*Drop.Kind, *Who, uint32(Drop.Broken), Drop.Epoch));
	}
	Player->ForceNetUpdate();
}

// ---------------------------------------------------------------- interact (rescue -> passage -> salvage -> mantle)

void UHuntPlayerComponent::ServerInteract_Implementation()
{
	ACalyxCharacter* Player = Cast<ACalyxCharacter>(GetOwner());
	UWorld* World = GetWorld();
	if (!Player || !World || !HasOwnerAuthority() || !Player->CanAct() || !IsPlayerPresent(Player, true)) return;

	// Priority 1: Pressing F again while channeling cancels the active rescue.
	if (Rescue.RescueTarget != nullptr)
	{
		const bool bWasActive = IsRescuing();
		ServerCancelRescue(TEXT("cancel"));
		if (bWasActive)
		{
			return;
		}
	}

	// Priority 2: Inside Foundry, revive the nearest eligible downed friend within 2.4 m and LOS.
	if (CalyxRescue::IsInFoundry(Player->GetActorLocation()))
	{
		if (ACalyxCharacter* DownedAlly = FindNearestEligibleReviveTarget(true))
		{
			if (ServerTryStartRevive(DownedAlly))
			{
				return;
			}
		}
	}

	// Priority 3: Public same-server passage between Emerald Reach relay terrace and Redrock Foundry alcove.
	if (CanEnterFoundry())
	{
		if (ServerRidePassage(true))
		{
			return;
		}
	}
	else if (CanLeaveFoundry())
	{
		if (ServerRidePassage(false))
		{
			return;
		}
	}

	// Priority 4: One press grants only the nearest eligible wreck. If its transaction fails, leave it claimable.
	AActor* Nearest = nullptr;
	double Best = TNumericLimits<double>::Max();
	auto Offer = [&](auto* Wreck)
	{
		if (!Wreck->CanClaimLoot(Player)) return;
		const double Dist = FVector::DistSquared2D(Player->GetActorLocation(), Wreck->GetActorLocation());
		if (Dist < Best) { Nearest = Wreck; Best = Dist; }
	};
	for (TActorIterator<AScrapHound> It(World); It; ++It) Offer(*It);
	for (TActorIterator<AReachMachine> It(World); It; ++It) Offer(*It);
	for (TActorIterator<ABellowBull> It(World); It; ++It) Offer(*It);
	if (AScrapHound* Hound = Cast<AScrapHound>(Nearest)) { Hound->ServerTryClaimLoot(Player); return; }
	if (AReachMachine* Animal = Cast<AReachMachine>(Nearest)) { Animal->ServerTryClaimLoot(Player); return; }
	if (ABellowBull* Bull = Cast<ABellowBull>(Nearest)) { Bull->ServerTryClaimLoot(Player); return; }

	// Saved equipment changes only through the inventory.
	if (Player->Profile->Enabled()) return;
	// Priority 5: Toggle owned mantle (suppressed briefly right after a passage ride to avoid double-F flicker).
	if (CalyxPassage::IsInPostPassageMantleGrace(Passage.LastPassageTime, GetClockTime()))
	{
		return;
	}
	ACalyxGameMode* Mode = World->GetAuthGameMode<ACalyxGameMode>();
	if (bHasMantle && Mode && Mode->Ledger().SetMantleEquipped(Player->HuntGuestId(), !bEquipped))
	{
		bEquipped = !bEquipped;
		ApplyMantleVisual();
		FCalyxTelemetry::Event(World, TEXT("equip"), FString::Printf(
			TEXT("\"who\":\"%s\",\"item\":\"scrap_hound_mantle\",\"equipped\":%d,\"auto\":0"),
			*PlayerTag(Player), bEquipped ? 1 : 0));
		Player->ForceNetUpdate();
	}
}

// ---------------------------------------------------------------- Foundry downed & revive authority

bool UHuntPlayerComponent::IsPlayerPresent(const ACalyxCharacter* Player, bool bRequireServerController)
{
	if (!IsValid(Player))
	{
		return false;
	}
	if (!Player->HasEnteredWorld() || (bRequireServerController && !Player->GetController()))
	{
		return false;
	}
	if (const ACalyxPlayerState* PS = Player->GetPlayerState<ACalyxPlayerState>())
	{
		if (PS->IsAway())
		{
			return false;
		}
	}
	return true;
}

bool UHuntPlayerComponent::IsPlayerInCombat(const ACalyxCharacter* Player)
{
	if (!IsValid(Player))
	{
		return true;
	}
	if (Player->bAiming)
	{
		return true;
	}
	if (const UCalyxCombatComponent* Combat = Player->Combat)
	{
		if (Combat->Action() != ECalAction::None
			|| Combat->IsSwapping()
			|| Combat->IsDrawing()
			|| Combat->IsGuarding()
			|| Combat->IsAiming())
		{
			return true;
		}
	}
	return false;
}

bool UHuntPlayerComponent::HasReviveLineOfSight(const ACalyxCharacter* RescuerChar, const ACalyxCharacter* TargetChar) const
{
	const UWorld* World = GetWorld();
	if (!World || !IsValid(RescuerChar) || !IsValid(TargetChar))
	{
		return false;
	}

	const FVector From = RescuerChar->GetActorLocation() + FVector(0.f, 0.f, 20.f);
	const FVector To = TargetChar->GetActorLocation();

	FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxRescueLOS), false);
	Params.AddIgnoredActor(RescuerChar);
	Params.AddIgnoredActor(TargetChar);

	FHitResult Hit;
	return !World->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params);
}

FCalRescuerEligibility UHuntPlayerComponent::BuildReviveEligibility(
	const ACalyxCharacter* RescuerChar,
	const ACalyxCharacter* TargetChar,
	bool bRequireServerController) const
{
	FCalRescuerEligibility Check;
	if (!IsValid(RescuerChar) || !IsValid(TargetChar))
	{
		return Check;
	}

	const UHuntPlayerComponent* RescuerHunt = RescuerChar->Hunt;
	const UHuntPlayerComponent* TargetHunt = TargetChar->Hunt;
	const ACalyxPlayerState* RescuerPS = RescuerChar->GetPlayerState<ACalyxPlayerState>();
	const ACalyxPlayerState* TargetPS = TargetChar->GetPlayerState<ACalyxPlayerState>();

	Check.bSameActor = (RescuerChar == TargetChar);
	Check.bRescuerInFoundry = CalyxRescue::IsInFoundry(RescuerChar->GetActorLocation());
	Check.bTargetInFoundry = CalyxRescue::IsInFoundry(TargetChar->GetActorLocation());
	Check.bRescuerAlive = RescuerHunt != nullptr && !RescuerHunt->IsDefeated();
	Check.bRescuerConnected = !bRequireServerController || RescuerChar->GetController() != nullptr;
	Check.bRescuerAway = RescuerPS != nullptr && RescuerPS->IsAway();
	Check.bRescuerAlreadyRescuing = RescuerHunt != nullptr && RescuerHunt->IsRescuing();
	Check.bRescuerDodging = RescuerChar->IsDodging();
	Check.bRescuerInCombat = IsPlayerInCombat(RescuerChar);

	Check.bTargetDowned = TargetHunt != nullptr && TargetHunt->IsDowned();
	Check.bTargetConnected = !bRequireServerController || TargetChar->GetController() != nullptr;
	Check.bTargetAway = TargetPS != nullptr && TargetPS->IsAway();
	Check.bTargetAlreadyBeingRevived = TargetHunt != nullptr && TargetHunt->GetRescuer() != nullptr;

	Check.bInRange = CalyxRescue::IsInReviveRange(RescuerChar->GetActorLocation(), TargetChar->GetActorLocation());
	Check.bHasLineOfSight = Check.bInRange && HasReviveLineOfSight(RescuerChar, TargetChar);
	return Check;
}

ACalyxCharacter* UHuntPlayerComponent::FindNearestEligibleReviveTarget(bool bRequireServerController) const
{
	const ACalyxCharacter* RescuerChar = Cast<ACalyxCharacter>(GetOwner());
	const UWorld* World = GetWorld();
	if (!World || !IsValid(RescuerChar) || IsDefeated() || IsRescuing())
	{
		return nullptr;
	}
	if (!CalyxRescue::IsInFoundry(RescuerChar->GetActorLocation()))
	{
		return nullptr;
	}

	ACalyxCharacter* BestTarget = nullptr;
	double BestDistSq = TNumericLimits<double>::Max();

	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		ACalyxCharacter* Candidate = *It;
		if (!IsValid(Candidate) || Candidate == RescuerChar || !Candidate->Hunt || !Candidate->Hunt->IsDowned())
		{
			continue;
		}
		const FCalRescuerEligibility Check = BuildReviveEligibility(RescuerChar, Candidate, bRequireServerController);
		if (CalyxRescue::ValidateStartRevive(Check) != ECalRescueBlockReason::None)
		{
			continue;
		}
		const double DistSq = FVector::DistSquared2D(RescuerChar->GetActorLocation(), Candidate->GetActorLocation());
		const bool bBetter = DistSq + 1.0 < BestDistSq
			|| (FMath::Abs(DistSq - BestDistSq) <= 1.0 && BestTarget && Candidate->Seat < BestTarget->Seat);
		if (bBetter)
		{
			BestTarget = Candidate;
			BestDistSq = DistSq;
		}
	}

	return BestTarget;
}

bool UHuntPlayerComponent::HasViableFoundryAlly(const ACalyxCharacter* ExcludingActor) const
{
	const UWorld* World = GetWorld();
	const AActor* Owner = GetOwner();
	if (!World || !Owner)
	{
		return false;
	}

	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		const ACalyxCharacter* Other = *It;
		if (!IsValid(Other) || Other == ExcludingActor)
		{
			continue;
		}
		const ACalyxPlayerState* PS = Other->GetPlayerState<ACalyxPlayerState>();
		const bool bAlive = Other->Hunt != nullptr && !Other->Hunt->IsDefeated();
		const bool bConnected = Other->GetController() != nullptr;
		const bool bAway = PS != nullptr && PS->IsAway();
		if (CalyxRescue::IsViableFoundryAlly(
			Other == Owner,
			CalyxRescue::IsInFoundry(Other->GetActorLocation()),
			bAlive,
			bConnected,
			bAway))
		{
			return true;
		}
	}
	return false;
}

void UHuntPlayerComponent::ServerApplyWipeAccelerationIfNeeded(double Now, bool bHasViableAlly)
{
	if (!HasOwnerAuthority() || !IsDowned())
	{
		return;
	}
	double NewEnd = Rescue.DownEndTime;
	if (CalyxRescue::ComputeAcceleratedDownEnd(true, Rescue.DownEndTime, Now, bHasViableAlly, NewEnd))
	{
		Rescue.DownEndTime = NewEnd;
		if (ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner()))
		{
			FCalyxTelemetry::Event(GetWorld(), TEXT("player_wipe_accel"), FString::Printf(
				TEXT("\"who\":\"%s\",\"leftSec\":%.2f"),
				*PlayerTag(OwnerChar), FMath::Max(0.0, Rescue.DownEndTime - Now)));
			OwnerChar->ForceNetUpdate();
		}
	}
}

void UHuntPlayerComponent::ServerNotifyFoundryWipeCheck(const ACalyxCharacter* ExcludingActor) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	bool bAnyStandingViableInFoundry = false;
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		const ACalyxCharacter* Player = *It;
		if (!IsValid(Player) || Player == ExcludingActor)
		{
			continue;
		}
		const ACalyxPlayerState* PS = Player->GetPlayerState<ACalyxPlayerState>();
		const bool bAlive = Player->Hunt != nullptr && !Player->Hunt->IsDefeated();
		const bool bConnected = Player->GetController() != nullptr;
		const bool bAway = PS != nullptr && PS->IsAway();
		if (CalyxRescue::IsViableFoundryAlly(false, CalyxRescue::IsInFoundry(Player->GetActorLocation()), bAlive, bConnected, bAway))
		{
			bAnyStandingViableInFoundry = true;
			break;
		}
	}

	if (bAnyStandingViableInFoundry)
	{
		return;
	}

	const double Now = GetClockTime();
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		ACalyxCharacter* Player = *It;
		if (!IsValid(Player) || Player == ExcludingActor || !Player->Hunt || !Player->Hunt->IsDowned())
		{
			continue;
		}
		if (CalyxRescue::IsInFoundry(Player->GetActorLocation()))
		{
			Player->Hunt->ServerApplyWipeAccelerationIfNeeded(Now, false);
		}
	}
}

void UHuntPlayerComponent::ServerEnterDowned()
{
	ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	UWorld* World = GetWorld();
	if (!OwnerChar || !HasOwnerAuthority() || !World)
	{
		return;
	}

	const double Now = GetClockTime();
	FTimerManager& Timers = World->GetTimerManager();
	Timers.ClearTimer(RespawnTimer);
	Timers.ClearTimer(RecoveryTimer);
	Timers.ClearTimer(InvulnTimer);

	bInvulnerable = true;
	OwnerChar->SetSprinting(false);
	OwnerChar->SetAiming(false);
	if (OwnerChar->Combat)
	{
		OwnerChar->Combat->CancelInput();
	}
	if (UCharacterMovementComponent* Move = OwnerChar->GetCharacterMovement())
	{
		Move->StopMovementImmediately();
	}

	Rescue = FCalRescueState();
	Rescue.bDowned = true;
	Rescue.DownStartTime = Now;
	Rescue.DownEndTime = Now + static_cast<double>(CalyxRescue::DownedDurationSec);

	// Check immediate solo/group wipe acceleration across all downed Foundry players.
	ServerNotifyFoundryWipeCheck();

	const float ActualWindowSec = FMath::Max(0.0f, static_cast<float>(Rescue.DownEndTime - Now));
	const bool bWipeAccelerated = ActualWindowSec + 0.1f < CalyxRescue::DownedDurationSec;
	FCalyxTelemetry::Event(World, TEXT("player_downed"), FString::Printf(
		TEXT("\"who\":\"%s\",\"downSec\":%.2f,\"wipe\":%d"),
		*PlayerTag(OwnerChar), ActualWindowSec, bWipeAccelerated ? 1 : 0));

	Timers.SetTimer(
		RescueTimer,
		this,
		&UHuntPlayerComponent::ServerTickRescue,
		CalyxRescue::ReviveTickIntervalSec,
		true);

	OwnerChar->ForceNetUpdate();
}

bool UHuntPlayerComponent::ServerTryStartRevive(ACalyxCharacter* Target)
{
	ACalyxCharacter* RescuerChar = Cast<ACalyxCharacter>(GetOwner());
	UWorld* World = GetWorld();
	if (!RescuerChar || !Target || !Target->Hunt || !HasOwnerAuthority() || !World)
	{
		return false;
	}

	const FCalRescuerEligibility Check = BuildReviveEligibility(RescuerChar, Target, true);
	if (CalyxRescue::ValidateStartRevive(Check) != ECalRescueBlockReason::None)
	{
		return false;
	}

	const double Now = GetClockTime();
	const float Duration = Target->Support
		? Target->Support->RescueDuration(CalyxRescue::ReviveChannelDurationSec)
		: CalyxRescue::ReviveChannelDurationSec;
	const double End = Now + static_cast<double>(Duration);

	// The controller keeps the camera free while channeling the revive.
	RescuerChar->SetSprinting(false);
	RescuerChar->SetAiming(false);
	if (RescuerChar->Combat)
	{
		RescuerChar->Combat->CancelInput();
	}
	if (UCharacterMovementComponent* Move = RescuerChar->GetCharacterMovement())
	{
		Move->StopMovementImmediately();
	}

	Rescue.RescueTarget = Target;
	Rescue.ReviveStartTime = Now;
	Rescue.ReviveEndTime = End;

	UHuntPlayerComponent* TargetHunt = Target->Hunt;
	TargetHunt->Rescue.Rescuer = RescuerChar;
	TargetHunt->Rescue.ReviveStartTime = Now;
	TargetHunt->Rescue.ReviveEndTime = End;
	TargetHunt->RescuerStartDodgeSerial = RescuerChar->DodgeSerial;
	TargetHunt->RescuerStartAttackSerial = RescuerChar->LastAttack.Serial;
	TargetHunt->RescuerStartWeapon = static_cast<uint8>(RescuerChar->Weapon);

	FCalyxTelemetry::Event(World, TEXT("revive_start"), FString::Printf(
		TEXT("\"who\":\"%s\",\"rescuer\":\"%s\",\"sec\":%.2f"),
		*PlayerTag(Target), *PlayerTag(RescuerChar), Duration));

	RescuerChar->ForceNetUpdate();
	Target->ForceNetUpdate();
	return true;
}

void UHuntPlayerComponent::ServerCancelRescue(const TCHAR* Reason)
{
	if (!HasOwnerAuthority())
	{
		return;
	}

	ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	const TCHAR* SafeReason = Reason ? Reason : TEXT("cancel");

	auto ClearReviveChannel = [](UHuntPlayerComponent& Comp, bool bClearRescuerSide)
	{
		if (bClearRescuerSide)
		{
			Comp.Rescue.RescueTarget = nullptr;
		}
		else
		{
			Comp.Rescue.Rescuer = nullptr;
			Comp.RescuerStartDodgeSerial = 0;
			Comp.RescuerStartAttackSerial = 0;
			Comp.RescuerStartWeapon = 0;
		}
		Comp.Rescue.ReviveStartTime = CalyxRescue::InactiveTime;
		Comp.Rescue.ReviveEndTime = CalyxRescue::InactiveTime;
	};

	// Case A: This component is the standing rescuer.
	if (Rescue.RescueTarget != nullptr)
	{
		ACalyxCharacter* TargetChar = Rescue.RescueTarget.Get();
		ClearReviveChannel(*this, true);

		if (IsValid(TargetChar) && TargetChar->Hunt && TargetChar->Hunt->Rescue.Rescuer.Get() == OwnerChar)
		{
			ClearReviveChannel(*TargetChar->Hunt, false);
			TargetChar->ForceNetUpdate();
		}

		FCalyxTelemetry::Event(GetWorld(), TEXT("revive_cancel"), FString::Printf(
			TEXT("\"who\":\"%s\",\"rescuer\":\"%s\",\"reason\":\"%s\""),
			*PlayerTag(IsValid(TargetChar) ? TargetChar : nullptr),
			*PlayerTag(OwnerChar),
			SafeReason));

		if (OwnerChar)
		{
			OwnerChar->ForceNetUpdate();
		}
		return;
	}

	// Case B: This component is the downed player.
	if (Rescue.Rescuer != nullptr)
	{
		ACalyxCharacter* RescuerChar = Rescue.Rescuer.Get();
		ClearReviveChannel(*this, false);

		if (IsValid(RescuerChar) && RescuerChar->Hunt && RescuerChar->Hunt->Rescue.RescueTarget.Get() == OwnerChar)
		{
			ClearReviveChannel(*RescuerChar->Hunt, true);
			RescuerChar->ForceNetUpdate();
		}

		FCalyxTelemetry::Event(GetWorld(), TEXT("revive_cancel"), FString::Printf(
			TEXT("\"who\":\"%s\",\"rescuer\":\"%s\",\"reason\":\"%s\""),
			*PlayerTag(OwnerChar),
			*PlayerTag(IsValid(RescuerChar) ? RescuerChar : nullptr),
			SafeReason));

		if (OwnerChar)
		{
			OwnerChar->ForceNetUpdate();
		}
	}
}

void UHuntPlayerComponent::ServerCompleteRevive()
{
	ACalyxCharacter* DownedChar = Cast<ACalyxCharacter>(GetOwner());
	UWorld* World = GetWorld();
	if (!DownedChar || !HasOwnerAuthority() || !World)
	{
		return;
	}

	ACalyxCharacter* RescuerChar = Rescue.Rescuer.Get();
	if (IsValid(RescuerChar) && RescuerChar->Hunt && RescuerChar->Hunt->Rescue.RescueTarget.Get() == DownedChar)
	{
		RescuerChar->Hunt->Rescue.RescueTarget = nullptr;
		RescuerChar->Hunt->Rescue.ReviveStartTime = CalyxRescue::InactiveTime;
		RescuerChar->Hunt->Rescue.ReviveEndTime = CalyxRescue::InactiveTime;
		RescuerChar->ForceNetUpdate();
	}

	FTimerManager& Timers = World->GetTimerManager();
	Timers.ClearTimer(RescueTimer);
	Timers.ClearTimer(RespawnTimer);
	Timers.ClearTimer(RecoveryTimer);
	Timers.ClearTimer(InvulnTimer);

	Rescue = FCalRescueState();
	RescuerStartDodgeSerial = 0;
	RescuerStartAttackSerial = 0;
	RescuerStartWeapon = 0;
	bTrainingRecovery = false;

	// Only a Beacon still active at completion augments a successful manual rescue.
	Hp = CalyxSupportRules::RevivedHp(MaxHp, DownedChar->Support && DownedChar->Support->HasBeacon());
	if (DownedChar->Support) DownedChar->Support->ResetState();
	bInvulnerable = true;

	if (DownedChar->Combat)
	{
		DownedChar->Combat->CancelInput();
	}
	if (UCharacterMovementComponent* Move = DownedChar->GetCharacterMovement())
	{
		Move->StopMovementImmediately();
	}

	Timers.SetTimer(
		InvulnTimer,
		this,
		&UHuntPlayerComponent::ClearInvulnerability,
		CalyxRescue::RevivedInvulnSec,
		false);

	const FCalFighter& Rules = CalyxWeapons::Fighter();
	if (Hp > 0 && Hp < MaxHp)
	{
		Timers.SetTimer(
			RecoveryTimer,
			this,
			&UHuntPlayerComponent::RecoverVitality,
			CalyxWeapons::Timing().TickSec,
			true,
			Rules.RegenDelaySec);
	}

	if (IsValid(RescuerChar))
	{
		for (TActorIterator<ABellowBull> It(World); It; ++It) It->CreditRescue(*RescuerChar, *DownedChar);
	}

	FCalyxTelemetry::Event(World, TEXT("revive_complete"), FString::Printf(
		TEXT("\"who\":\"%s\",\"rescuer\":\"%s\",\"hp\":%d,\"invulnSec\":%.2f"),
		*PlayerTag(DownedChar),
		*PlayerTag(IsValid(RescuerChar) ? RescuerChar : nullptr),
		Hp,
		CalyxRescue::RevivedInvulnSec));

	DownedChar->ForceNetUpdate();
}

void UHuntPlayerComponent::ServerTickRescue()
{
	ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	UWorld* World = GetWorld();
	if (!OwnerChar || !HasOwnerAuthority() || !World || !IsDowned())
	{
		if (World)
		{
			World->GetTimerManager().ClearTimer(RescueTimer);
		}
		if (Rescue.Rescuer != nullptr)
		{
			ServerCancelRescue(TEXT("inactive"));
		}
		return;
	}

	const double Now = GetClockTime();
	const bool bOwnerInFoundry = CalyxRescue::IsInFoundry(OwnerChar->GetActorLocation());
	const bool bHasRescuer = Rescue.Rescuer != nullptr;

	ECalRescueBlockReason MaintainReason = ECalRescueBlockReason::None;
	if (bHasRescuer)
	{
		ACalyxCharacter* RescuerChar = Rescue.Rescuer.Get();
		if (!IsValid(RescuerChar) || !RescuerChar->Hunt || RescuerChar->Hunt->Rescue.RescueTarget.Get() != OwnerChar)
		{
			MaintainReason = ECalRescueBlockReason::RescuerDisconnectedOrAway;
		}
		else
		{
			FCalRescuerEligibility Check = BuildReviveEligibility(RescuerChar, OwnerChar, true);
			if (RescuerChar->DodgeSerial != RescuerStartDodgeSerial)
			{
				Check.bRescuerDodging = true;
			}
			if (RescuerChar->LastAttack.Serial != RescuerStartAttackSerial
				|| static_cast<uint8>(RescuerChar->Weapon) != RescuerStartWeapon)
			{
				Check.bRescuerInCombat = true;
			}
			MaintainReason = CalyxRescue::ValidateContinueRevive(Check);
		}
	}

	FCalRescueTiming Timing;
	Timing.bDowned = Rescue.bDowned;
	Timing.DownStartTime = Rescue.DownStartTime;
	Timing.DownEndTime = Rescue.DownEndTime;
	Timing.bReviveActive = bHasRescuer && Rescue.ReviveEndTime > Rescue.ReviveStartTime;
	Timing.ReviveStartTime = Rescue.ReviveStartTime;
	Timing.ReviveEndTime = Rescue.ReviveEndTime;

	const bool bHasViableAlly = HasViableFoundryAlly();
	double NewDownEnd = Rescue.DownEndTime;
	bool bDownEndChanged = false;
	const ECalDownedStepOutcome Outcome = CalyxRescue::EvaluateDownedStep(
		Timing,
		Now,
		bOwnerInFoundry,
		bHasRescuer,
		MaintainReason,
		bHasViableAlly,
		NewDownEnd,
		bDownEndChanged);

	if (bDownEndChanged)
	{
		Rescue.DownEndTime = NewDownEnd;
		FCalyxTelemetry::Event(World, TEXT("player_wipe_accel"), FString::Printf(
			TEXT("\"who\":\"%s\",\"leftSec\":%.2f"),
			*PlayerTag(OwnerChar), FMath::Max(0.0, Rescue.DownEndTime - Now)));
		OwnerChar->ForceNetUpdate();
	}

	switch (Outcome)
	{
	case ECalDownedStepOutcome::CompleteRevive:
		ServerCompleteRevive();
		break;

	case ECalDownedStepOutcome::CancelReviveOnly:
		ServerCancelRescue(CalyxRescue::BlockReasonName(MaintainReason));
		break;

	case ECalDownedStepOutcome::ExpireSafeRespawn:
		if (bHasRescuer)
		{
			ServerCancelRescue(TEXT("expired"));
		}
		World->GetTimerManager().ClearTimer(RescueTimer);
		Rescue = FCalRescueState();
		ServerRespawn();
		break;

	case ECalDownedStepOutcome::LeftFoundryFallbackRespawn:
		if (bHasRescuer)
		{
			ServerCancelRescue(TEXT("outside_foundry"));
		}
		World->GetTimerManager().ClearTimer(RescueTimer);
		Rescue = FCalRescueState();
		ServerRespawn();
		break;

	case ECalDownedStepOutcome::StayDowned:
	case ECalDownedStepOutcome::None:
	default:
		break;
	}
}

// ---------------------------------------------------------------- damage & respawn

void UHuntPlayerComponent::ServerApplyDamage(int32 Damage, const FVector& SourceLocation, AActor* InstigatorActor, int32 AttackIndex)
{
	ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	UWorld* World = GetWorld();
	if (!OwnerChar || !OwnerChar->HasAuthority() || !World || Damage <= 0 || IsDefeated() || bInvulnerable || OwnerChar->IsEvadingDamage() || !OwnerChar->CanAct()
		|| CalyxDebug::TakesNoDamage(OwnerChar))
	{
		return;
	}

	// A machine above this Seeker's own level hits harder. Nothing else that can hurt them has one.
	Damage = CalyxMachines::ScaleByGap(Damage, CalyxMachines::GapBetween(InstigatorActor, OwnerChar).MachineDamage);
	Damage = OwnerChar->Combat->Mitigate(Damage, InstigatorActor);
	if (Damage > 0 && OwnerChar->Support) Damage = OwnerChar->Support->Absorb(Damage);
	if (Damage <= 0) return;

	// Taking any HP damage immediately interrupts an active rescue channel.
	if (Rescue.RescueTarget != nullptr)
	{
		ServerCancelRescue(TEXT("damaged"));
	}

	// Taking damage inside Foundry marks the player engaged so they must retreat and disengage before leaving.
	if (CalyxRescue::IsInFoundry(OwnerChar->GetActorLocation()))
	{
		Passage.FoundryEngagedUntil = FMath::Max(
			Passage.FoundryEngagedUntil,
			GetClockTime() + static_cast<double>(CalyxPassage::FoundryCombatQuietSec));
	}

	const bool bTraining = IsValid(InstigatorActor) && InstigatorActor->IsA<ACalyxTrainingDummy>();
	Damage = FMath::Min(Damage, bTraining ? Hp - 1 : Hp);
	Hp -= Damage;
	if (OwnerChar->Support)
	{
		if (Hp <= 0) OwnerChar->Support->ResetState();
		else if (Damage > 0 && !bTraining) OwnerChar->Support->Damaged(InstigatorActor, AttackIndex, Damage);
	}
	FTimerManager& Timers = World->GetTimerManager();
	Timers.ClearTimer(RecoveryTimer);
	bTrainingRecovery = bTraining && Hp <= 1;
	if (Hp > 0)
	{
		const FCalFighter& Rules = CalyxWeapons::Fighter();
		if (bTrainingRecovery)
		{
			// Losing a practice round never sends you back to the trailhead.
			bInvulnerable = true;
			OwnerChar->Combat->CancelInput();
			Timers.SetTimer(InvulnTimer, this, &UHuntPlayerComponent::ClearInvulnerability,
				Rules.NonlethalRecoverySec + 2.f * CalyxWeapons::Timing().TickSec);
		}
		Timers.SetTimer(RecoveryTimer, this, &UHuntPlayerComponent::RecoverVitality,
			CalyxWeapons::Timing().TickSec, true, bTrainingRecovery ? Rules.NonlethalRecoverySec : Rules.RegenDelaySec);
	}

	FVector DirToSource = SourceLocation - OwnerChar->GetActorLocation();
	DirToSource.Z = 0.f;
	if (!DirToSource.Normalize())
	{
		DirToSource = OwnerChar->GetActorForwardVector().GetSafeNormal2D();
	}

	MulticastDamaged(Damage, DirToSource);

	const FString Who = PlayerTag(OwnerChar);
	FCalyxTelemetry::Event(World, TEXT("hit"), FString::Printf(
		TEXT("\"target\":\"player\",\"who\":\"%s\",\"dmg\":%d,\"hp\":%d,\"maxHp\":%d,\"swipe\":%d"),
		*Who, Damage, Hp, MaxHp, AttackIndex));

	if (Hp == 0)
	{
		if (CalyxRescue::IsInFoundry(OwnerChar->GetActorLocation()))
		{
			ServerEnterDowned();
			return;
		}

		bInvulnerable = true;
		OwnerChar->Combat->CancelInput();
		if (UCharacterMovementComponent* Move = OwnerChar->GetCharacterMovement())
		{
			Move->StopMovementImmediately();
		}

		FCalyxTelemetry::Event(World, TEXT("player_defeat"), FString::Printf(
			TEXT("\"who\":\"%s\",\"respawnSec\":%.2f"),
			*Who, RespawnDelaySeconds));

		World->GetTimerManager().ClearTimer(InvulnTimer);
		World->GetTimerManager().SetTimer(
			RespawnTimer,
			this,
			&UHuntPlayerComponent::ServerRespawn,
			RespawnDelaySeconds,
			false);
	}

	OwnerChar->ForceNetUpdate();
}

FVector UHuntPlayerComponent::ChooseFoundrySafeSpawnLocation(FRotator& OutRotation) const
{
	const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	const UWorld* World = GetWorld();

	float CapsuleRadius = CalyxRescue::DefaultCapsuleRadiusCm;
	float CapsuleHalfHeight = CalyxRescue::DefaultCapsuleHalfHeightCm;
	uint8 Seat = 0;
	if (OwnerChar)
	{
		Seat = OwnerChar->Seat;
		if (const UCapsuleComponent* Capsule = OwnerChar->GetCapsuleComponent())
		{
			CapsuleRadius = FMath::Max(10.f, Capsule->GetScaledCapsuleRadius());
			CapsuleHalfHeight = FMath::Max(20.f, Capsule->GetScaledCapsuleHalfHeight());
		}
	}

	TArray<FVector2D, TInlineAllocator<20>> OccupiedPawns;
	if (World)
	{
		for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
		{
			const ACalyxCharacter* Other = *It;
			if (!IsValid(Other) || Other == OwnerChar)
			{
				continue;
			}
			const FVector Loc = Other->GetActorLocation();
			if (CalyxRescue::IsInFoundry(Loc))
			{
				OccupiedPawns.Add(FVector2D(Loc.X, Loc.Y));
			}
		}
	}

	auto ResolveFloorZ = [World, OwnerChar](const FVector2D& XY) -> double
	{
		if (!World)
		{
			return static_cast<double>(CalyxRescue::FoundryFloorZ);
		}
		FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CalyxFoundrySpawnFloor), false);
		if (OwnerChar)
		{
			TraceParams.AddIgnoredActor(OwnerChar);
		}
		FHitResult Hit;
		const FVector Start(XY.X, XY.Y, static_cast<double>(CalyxRescue::FoundryFloorZ) + 180.0);
		const FVector End(XY.X, XY.Y, static_cast<double>(CalyxRescue::FoundryFloorZ) - 120.0);
		if (World->LineTraceSingleByObjectType(Hit, Start, End, FCollisionObjectQueryParams(ECC_WorldStatic), TraceParams))
		{
			const double HitZ = Hit.ImpactPoint.Z;
			if (HitZ >= static_cast<double>(CalyxRescue::FoundryFloorZ) - 40.0
				&& HitZ <= static_cast<double>(CalyxRescue::FoundryFloorZ) + 120.0)
			{
				return HitZ;
			}
		}
		return static_cast<double>(CalyxRescue::FoundryFloorZ);
	};

	auto IsWorldClear = [World, OwnerChar, CapsuleRadius, CapsuleHalfHeight, &ResolveFloorZ](const FVector2D& XY) -> bool
	{
		if (!World)
		{
			return true;
		}
		const double FloorZ = ResolveFloorZ(XY);
		const FVector TestLoc(XY.X, XY.Y, FloorZ + static_cast<double>(CapsuleHalfHeight + CalyxRescue::SpawnFloorClearanceCm));
		FCollisionQueryParams OverlapParams(SCENE_QUERY_STAT(CalyxFoundrySpawnOverlap), false);
		if (OwnerChar)
		{
			OverlapParams.AddIgnoredActor(OwnerChar);
		}
		const FCollisionShape Shape = FCollisionShape::MakeCapsule(
			CapsuleRadius + 4.f,
			FMath::Max(16.f, CapsuleHalfHeight - 4.f));
		return !World->OverlapBlockingTestByChannel(TestLoc, FQuat::Identity, ECC_Pawn, Shape, OverlapParams);
	};

	const FVector2D ChosenXY = CalyxRescue::SelectFoundrySafeSpawn2D(Seat, CapsuleRadius, OccupiedPawns, IsWorldClear);
	const double FloorZ = ResolveFloorZ(ChosenXY);
	const FVector ChosenLoc(ChosenXY.X, ChosenXY.Y, FloorZ + static_cast<double>(CapsuleHalfHeight + CalyxRescue::SpawnFloorClearanceCm));
	OutRotation = CalyxRescue::FacingFoundryCenter(ChosenLoc);
	return ChosenLoc;
}

FVector UHuntPlayerComponent::ChooseReachReturnLocation(FRotator& OutRotation) const
{
	const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	const UWorld* World = GetWorld();

	float CapsuleRadius = CalyxRescue::DefaultCapsuleRadiusCm;
	float CapsuleHalfHeight = CalyxRescue::DefaultCapsuleHalfHeightCm;
	uint8 Seat = 0;
	if (OwnerChar)
	{
		Seat = OwnerChar->Seat;
		if (const UCapsuleComponent* Capsule = OwnerChar->GetCapsuleComponent())
		{
			CapsuleRadius = FMath::Max(10.f, Capsule->GetScaledCapsuleRadius());
			CapsuleHalfHeight = FMath::Max(20.f, Capsule->GetScaledCapsuleHalfHeight());
		}
	}

	TArray<FVector2D, TInlineAllocator<20>> OccupiedPawns;
	if (World)
	{
		for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
		{
			const ACalyxCharacter* Other = *It;
			if (!IsValid(Other) || Other == OwnerChar)
			{
				continue;
			}
			const FVector Loc = Other->GetActorLocation();
			if (!CalyxRescue::IsInFoundry(Loc))
			{
				OccupiedPawns.Add(FVector2D(Loc.X, Loc.Y));
			}
		}
	}

	auto ResolveWalkableSurfaceZ = [World, OwnerChar](const FVector2D& XY, double& OutSurfaceZ) -> bool
	{
		const double FallbackZ = CalyxPassage::ExpectedReachReturnSurfaceZ(XY, static_cast<double>(ReachTraversal::SurfaceZ(XY)));
		if (!World)
		{
			OutSurfaceZ = FallbackZ;
			return true;
		}
		FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CalyxReachReturnFloor), false);
		if (OwnerChar)
		{
			TraceParams.AddIgnoredActor(OwnerChar);
		}
		FHitResult Hit;
		const FVector Start(XY.X, XY.Y, 420.0);
		const FVector End(XY.X, XY.Y, -220.0);
		if (World->LineTraceSingleByObjectType(Hit, Start, End, FCollisionObjectQueryParams(ECC_WorldStatic), TraceParams))
		{
			if (Hit.ImpactNormal.Z >= 0.7f && Hit.ImpactPoint.Z >= -120.0 && Hit.ImpactPoint.Z <= 320.0)
			{
				OutSurfaceZ = Hit.ImpactPoint.Z;
				return true;
			}
			return false;
		}
		OutSurfaceZ = FallbackZ;
		return true;
	};

	auto IsWorldClear = [World, OwnerChar, CapsuleRadius, CapsuleHalfHeight, &ResolveWalkableSurfaceZ](const FVector2D& XY) -> bool
	{
		if (!CalyxPassage::IsInsideReachPlayableRim(XY, CapsuleRadius))
		{
			return false;
		}
		double SurfaceZ = 0.0;
		if (!ResolveWalkableSurfaceZ(XY, SurfaceZ))
		{
			return false;
		}
		if (!World)
		{
			return true;
		}
		const FVector TestLoc(XY.X, XY.Y, SurfaceZ + static_cast<double>(CapsuleHalfHeight + CalyxRescue::SpawnFloorClearanceCm));
		FCollisionQueryParams OverlapParams(SCENE_QUERY_STAT(CalyxReachReturnOverlap), false);
		if (OwnerChar)
		{
			OverlapParams.AddIgnoredActor(OwnerChar);
		}
		const FCollisionShape Shape = FCollisionShape::MakeCapsule(
			CapsuleRadius + 4.f,
			FMath::Max(16.f, CapsuleHalfHeight - 4.f));
		return !World->OverlapBlockingTestByChannel(TestLoc, FQuat::Identity, ECC_Pawn, Shape, OverlapParams);
	};

	const FVector2D ChosenXY = CalyxPassage::SelectReachReturnSpawn2D(Seat, CapsuleRadius, OccupiedPawns, IsWorldClear);
	double SurfaceZ = CalyxPassage::ExpectedReachReturnSurfaceZ(ChosenXY, static_cast<double>(ReachTraversal::SurfaceZ(ChosenXY)));
	ResolveWalkableSurfaceZ(ChosenXY, SurfaceZ);
	const FVector ChosenLoc(ChosenXY.X, ChosenXY.Y, SurfaceZ + static_cast<double>(CapsuleHalfHeight + CalyxRescue::SpawnFloorClearanceCm));
	OutRotation = CalyxPassage::FacingReachClearing(ChosenLoc);
	return ChosenLoc;
}

bool UHuntPlayerComponent::ServerRidePassage(bool bToFoundry)
{
	ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	UWorld* World = GetWorld();
	if (!OwnerChar || !HasOwnerAuthority() || !World)
	{
		return false;
	}

	AController* PC = OwnerChar->GetController();
	if (!PC)
	{
		return false;
	}

	const bool bAllowed = bToFoundry ? CanEnterFoundry() : CanLeaveFoundry();
	if (!bAllowed)
	{
		return false;
	}

	FRotator DestRot = FRotator::ZeroRotator;
	const FVector DestLoc = bToFoundry
		? ChooseFoundrySafeSpawnLocation(DestRot)
		: ChooseReachReturnLocation(DestRot);

	// The Foundry is never a valid login destination. Preserve the last safe approach.
	if (bToFoundry && OwnerChar->Profile) OwnerChar->Profile->ServerCheckpoint();

	// Pause movement, aim, sprint, jump, and combat input cleanly before authoritative relocation.
	OwnerChar->SetSprinting(false);
	OwnerChar->SetAiming(false);
	OwnerChar->StopJumping();
	if (OwnerChar->Combat)
	{
		OwnerChar->Combat->CancelInput();
	}
	if (UCharacterMovementComponent* Move = OwnerChar->GetCharacterMovement())
	{
		Move->StopMovementImmediately();
	}

	if (!OwnerChar->TeleportTo(DestLoc, DestRot, false, true))
	{
		return false;
	}

	const double Now = GetClockTime();
	Passage.LastPassageTime = Now;
	if (!bToFoundry)
	{
		Passage.FoundryEngagedUntil = CalyxRescue::InactiveTime;
	}

	const FRotator ViewRot(CalyxPassage::ArrivalViewPitchDeg, DestRot.Yaw, 0.f);
	PC->SetControlRotation(ViewRot);
	PC->ClientSetRotation(ViewRot);

	if (UCharacterMovementComponent* Move = OwnerChar->GetCharacterMovement())
	{
		Move->StopMovementImmediately();
	}

	ClientPassageArrived(bToFoundry, ViewRot);

	// If the last standing ally left Foundry, immediately re-evaluate wipe acceleration for any downed allies left behind.
	if (!bToFoundry)
	{
		ServerNotifyFoundryWipeCheck(OwnerChar);
	}

	FCalyxTelemetry::Event(World, TEXT("passage"), FString::Printf(
		TEXT("\"who\":\"%s\",\"to\":\"%s\",\"p\":[%.1f,%.1f,%.1f],\"yaw\":%.1f"),
		*PlayerTag(OwnerChar),
		bToFoundry ? TEXT("foundry") : TEXT("reach"),
		DestLoc.X, DestLoc.Y, DestLoc.Z,
		DestRot.Yaw));

	if (OwnerChar->Profile && OwnerChar->Profile->Playing())
		OwnerChar->Profile->ServerJobEvent(ECalJobEvent::ReachZone, bToFoundry ? TEXT("foundry") : TEXT("reach"));
	OwnerChar->ForceNetUpdate();
	return true;
}

void UHuntPlayerComponent::ClientPassageArrived_Implementation(bool /*bToFoundry*/, FRotator ViewRotation)
{
	if (IsNetMode(NM_DedicatedServer))
	{
		return;
	}
	ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	if (!IsValid(OwnerChar))
	{
		return;
	}

	if (OwnerChar->Fitting)
	{
		OwnerChar->Fitting->Close(false);
	}
	OwnerChar->SetSprinting(false);
	OwnerChar->SetAiming(false);
	OwnerChar->StopJumping();
	if (OwnerChar->Combat)
	{
		OwnerChar->Combat->CancelInput();
	}
	if (UCharacterMovementComponent* Move = OwnerChar->GetCharacterMovement())
	{
		Move->StopMovementImmediately();
	}
	if (APlayerController* PC = Cast<APlayerController>(OwnerChar->GetController()))
	{
		PC->SetControlRotation(ViewRotation);
		if (PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->SetGameCameraCutThisFrame();
		}
	}
}

FVector UHuntPlayerComponent::ChooseSafeRespawnLocation(FRotator& OutRotation) const
{
	FVector ChosenLoc = SafeSpawnLocation;
	OutRotation = SafeSpawnRotation;

	const UWorld* World = GetWorld();
	if (!World)
	{
		return ChosenLoc;
	}

	// A saved Seeker defeated in the Reach can regroup under the workshop stair.
	if (const ACalyxCharacter* Player = Cast<ACalyxCharacter>(GetOwner());
		Player && Player->Profile && Player->Profile->Playing())
	{
		const FTransform Camp = SunreachCampSpawn(Player->Seat);
		ChosenLoc = Camp.GetLocation();
		OutRotation = Camp.Rotator();
	}

	// Ensure the player never respawns right inside a living Scrap-Hound's strike zone.
	for (TActorIterator<AScrapHound> It(World); It; ++It)
	{
		const AScrapHound* Hound = *It;
		if (!IsValid(Hound) || Hound->IsDead())
		{
			continue;
		}

		const FVector HoundLoc = Hound->GetActorLocation();
		if (FVector::Dist2D(ChosenLoc, HoundLoc) < 550.f)
		{
			FVector Away = (FVector::ZeroVector - HoundLoc);
			Away.Z = 0.f;
			if (!Away.Normalize())
			{
				Away = FVector(-1.f, 0.f, 0.f);
			}
			ChosenLoc = HoundLoc + Away * 1100.f;
			ChosenLoc.Z = 0.f;
			const float MaxClearingR = 1750.f;
			if (ChosenLoc.Size2D() > MaxClearingR)
			{
				ChosenLoc = ChosenLoc.GetSafeNormal2D() * MaxClearingR;
			}
			ChosenLoc.Z = SafeSpawnLocation.Z;
			OutRotation = (HoundLoc - ChosenLoc).GetSafeNormal2D().Rotation();
			OutRotation.Pitch = 0.f;
			OutRotation.Roll = 0.f;
		}
	}

	return ChosenLoc;
}

void UHuntPlayerComponent::RecoverVitality()
{
	if (!HasOwnerAuthority()) return;
	if (Hp > 0)
	{
		const int32 Rate = CalyxWeapons::Fighter().RegenPerTick;
		Hp = bTrainingRecovery ? MaxHp : FMath::Min(MaxHp, Hp + Rate);
		bTrainingRecovery = false;
	}
	if (Hp <= 0 || Hp >= MaxHp) GetWorld()->GetTimerManager().ClearTimer(RecoveryTimer);
}

void UHuntPlayerComponent::ServerRespawn()
{
	ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	UWorld* World = GetWorld();
	if (!OwnerChar || !OwnerChar->HasAuthority() || !World)
	{
		return;
	}

	if (Rescue.RescueTarget != nullptr || Rescue.Rescuer != nullptr)
	{
		ServerCancelRescue(TEXT("respawn"));
	}
	World->GetTimerManager().ClearTimer(RescueTimer);
	World->GetTimerManager().ClearTimer(RespawnTimer);
	World->GetTimerManager().ClearTimer(RecoveryTimer);
	Rescue = FCalRescueState();

	// Never teleport an Emerald Reach player into Foundry; only Foundry players recover at the Foundry alcove.
	const bool bInFoundry = CalyxRescue::IsInFoundry(OwnerChar->GetActorLocation());
	FRotator RespawnRot = SafeSpawnRotation;
	const FVector RespawnLoc = bInFoundry
		? ChooseFoundrySafeSpawnLocation(RespawnRot)
		: ChooseSafeRespawnLocation(RespawnRot);

	bTrainingRecovery = false;
	if (bInFoundry)
	{
		Passage.FoundryEngagedUntil = CalyxRescue::InactiveTime;
	}
	OwnerChar->Combat->ServerResetCombat();
	if (OwnerChar->Support) OwnerChar->Support->ResetState();
	Hp = MaxHp;
	bInvulnerable = true;

	if (UCharacterMovementComponent* Move = OwnerChar->GetCharacterMovement())
	{
		Move->StopMovementImmediately();
	}

	OwnerChar->TeleportTo(RespawnLoc, RespawnRot, false, true);
	if (AController* PC = OwnerChar->GetController())
	{
		PC->SetControlRotation(RespawnRot);
		PC->ClientSetRotation(RespawnRot);
	}

	World->GetTimerManager().SetTimer(
		InvulnTimer,
		this,
		&UHuntPlayerComponent::ClearInvulnerability,
		RespawnInvulnSeconds,
		false);

	FCalyxTelemetry::Event(World, TEXT("player_respawn"), FString::Printf(
		TEXT("\"who\":\"%s\",\"hp\":%d,\"invulnSec\":%.2f,\"p\":[%.1f,%.1f]"),
		*PlayerTag(OwnerChar), Hp, RespawnInvulnSeconds, RespawnLoc.X, RespawnLoc.Y));

	OwnerChar->ForceNetUpdate();
}

void UHuntPlayerComponent::ClearInvulnerability()
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	bInvulnerable = false;
	if (AActor* Owner = GetOwner())
	{
		Owner->ForceNetUpdate();
	}
}
