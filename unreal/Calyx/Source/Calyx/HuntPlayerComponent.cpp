#include "HuntPlayerComponent.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxTrainingDummy.h"
#include "Calyx.h"
#include "CalyxWorld.h"
#include "ScrapHound.h"
#include "ReachMachine.h"
#include "CalyxHuntLedger.h"
#include "SeekerAppearanceComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "Net/UnrealNetwork.h"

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
}

void UHuntPlayerComponent::BeginPlay()
{
	Super::BeginPlay();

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
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RespawnTimer);
		World->GetTimerManager().ClearTimer(RecoveryTimer);
		World->GetTimerManager().ClearTimer(InvulnTimer);
	}
	Super::EndPlay(EndPlayReason);
}

bool UHuntPlayerComponent::HasOwnerAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner != nullptr && Owner->HasAuthority();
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

void UHuntPlayerComponent::MulticastDamaged_Implementation(int32 AppliedDamage, FVector_NetQuantizeNormal DirToSource)
{
	LastDamage = AppliedDamage;
	LastDamageDir = DirToSource;
	LastHitTime = GetWorld() ? GetWorld()->GetTimeSeconds() : -100.f;
}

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
	Player->ForceNetUpdate();
}

bool UHuntPlayerComponent::InClaimRange(const AActor* Wreck, uint32 Life, float Radius) const
{
	if (IsDefeated() || !GetOwner()) return false;
	const FVector Delta = GetOwner()->GetActorLocation() - Wreck->GetActorLocation();
	return FMath::Abs(Delta.Z) <= 240.f && Delta.SizeSquared2D() <= Radius * Radius
		&& Rights.ContainsByPredicate([Wreck, Life](const FCalWreckRight& Right)
		{
			return Right.Wreck == Wreck && Right.Life == Life;
		});
}

bool UHuntPlayerComponent::CanSalvage(const AScrapHound* Wreck) const
{
	return IsValid(Wreck) && Wreck->IsDead() && InClaimRange(Wreck, Wreck->Epoch(), AScrapHound::LootClaimRadius);
}

bool UHuntPlayerComponent::CanSalvage(const AReachMachine* Wreck) const
{
	return IsValid(Wreck) && Wreck->IsDead() && InClaimRange(Wreck, Wreck->Epoch(), Wreck->LootClaimRadiusCm());
}

void UHuntPlayerComponent::OnRep_Salvage(int32 Previous)
{
	if (Salvage <= Previous) return;
	LastSalvageGain = Salvage - Previous;
	LastSalvageTime = GetWorld()->GetTimeSeconds();
}

bool UHuntPlayerComponent::ServerGrant(AActor& Wreck, FCalyxHuntCredit& Credit, const FString& Kind, uint8 Parts, bool bMantle)
{
	ACalyxCharacter* Player = Cast<ACalyxCharacter>(GetOwner());
	ACalyxGameMode* Mode = GetWorld()->GetAuthGameMode<ACalyxGameMode>();
	if (!Player || !Mode || !HasOwnerAuthority() || !Player->CanAct() || !Player->GetController()) return false;
	const FString& Id = Player->HuntGuestId();
	if (!Credit.CanClaim(Id)) return false;
	int32 Total = 0;
	// Single writer on the game thread. The transient encounter state follows the committed reward.
	if (!Mode->Ledger().Grant(Id, Credit.LifeKey(), Kind, Parts, bMantle, Total)) return false;
	const bool bRecorded = Credit.Claim(Id);
	check(bRecorded);
	SetRight(&Wreck, 0, false);
	const int32 Previous = Salvage;
	Salvage = Total;
	if (!IsNetMode(NM_DedicatedServer)) OnRep_Salvage(Previous);
	const FString Who = PlayerTag(Player);
	FCalyxTelemetry::Event(GetWorld(), TEXT("salvage"), FString::Printf(
		TEXT("\"who\":\"%s\",\"kind\":\"%s\",\"parts\":%u,\"gain\":%d,\"total\":%d"),
		*Who, *Kind, uint32(Parts), Salvage - Previous, Salvage));
	if (bMantle)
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
	Player->ForceNetUpdate();
	return true;
}

void UHuntPlayerComponent::ServerInteract_Implementation()
{
	ACalyxCharacter* Player = Cast<ACalyxCharacter>(GetOwner());
	UWorld* World = GetWorld();
	if (!Player || !World || !HasOwnerAuthority() || !Player->CanAct() || !Player->GetController()) return;

	// One press grants only the nearest eligible wreck. If its transaction fails, leave it claimable.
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
	if (AScrapHound* Hound = Cast<AScrapHound>(Nearest)) { Hound->ServerTryClaimLoot(Player); return; }
	if (AReachMachine* Animal = Cast<AReachMachine>(Nearest)) { Animal->ServerTryClaimLoot(Player); return; }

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

void UHuntPlayerComponent::ServerApplyDamage(int32 Damage, const FVector& SourceLocation, AActor* InstigatorActor, int32 AttackIndex)
{
	ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	UWorld* World = GetWorld();
	if (!OwnerChar || !OwnerChar->HasAuthority() || !World || Damage <= 0 || IsDefeated() || bInvulnerable || OwnerChar->IsEvadingDamage())
	{
		return;
	}

	Damage = OwnerChar->Combat->Mitigate(Damage);
	if (Damage <= 0) return;

	const bool bTraining = IsValid(InstigatorActor) && InstigatorActor->IsA<ACalyxTrainingDummy>();
	Damage = FMath::Min(Damage, bTraining ? Hp - 1 : Hp);
	Hp -= Damage;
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

FVector UHuntPlayerComponent::ChooseSafeRespawnLocation(FRotator& OutRotation) const
{
	FVector ChosenLoc = SafeSpawnLocation;
	OutRotation = SafeSpawnRotation;

	const UWorld* World = GetWorld();
	if (!World)
	{
		return ChosenLoc;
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

	FRotator RespawnRot = SafeSpawnRotation;
	const FVector RespawnLoc = ChooseSafeRespawnLocation(RespawnRot);

	World->GetTimerManager().ClearTimer(RecoveryTimer);
	bTrainingRecovery = false;
	OwnerChar->Combat->ServerResetCombat();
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
