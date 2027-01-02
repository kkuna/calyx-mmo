// The Seeker's moves beyond walking, jumping and the dodge. The owner's machine and the server make the same move from the same
// input, so nothing waits for the network. Everything here may run again for a move that is a round trip old: keep the clock,
// sounds and effects out of it. See design/traversal-moves.md.
#include "CalyxTraversalMoves.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxValley.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "HuntPlayerComponent.h"

// ---------------------------------------------------------------- rules

float CalyxSlide::SpeedAfter(const float Speed, const float Climb, const float Dt)
{
	const float Gain = -Friction - Gravity * FMath::Sin(FMath::DegreesToRadians(Climb));
	return FMath::Clamp(Speed + Gain * Dt, 0.f, TopSpeed);
}

FVector CalyxSlide::HeadingAfter(const FVector& Heading, const FVector& Wish, const float Dt)
{
	if (Wish.IsNearlyZero() || Heading.IsNearlyZero()) return Heading;
	const double From = FMath::Atan2(Heading.Y, Heading.X);
	const double Off = FMath::RadiansToDegrees(FMath::FindDeltaAngleRadians(From, FMath::Atan2(Wish.Y, Wish.X)));
	if (FMath::Abs(Off) > 135) return Heading;
	const double To = From + FMath::DegreesToRadians(FMath::Clamp(Off, -double(Steering * Dt), double(Steering * Dt)));
	return FVector(FMath::Cos(To), FMath::Sin(To), 0);
}

float CalyxVault::Seconds(const float Distance, const float Speed)
{
	return FMath::Clamp(Distance / FMath::Max(Speed, 1.f), Shortest, Longest);
}

FVector FCalyxVault::FeetAt(const float Age) const
{
	const double Whole = FVector::Dist2D(From, To), T = Seconds > 0 ? FMath::Clamp(Age / Seconds, 0.f, 1.f) : 1.f;
	const double Along = Whole * T;
	// Up like a hop until the obstacle begins, level over it, and down the same way.
	double Z = Top + 6;
	if (Along < Near) Z = FMath::Lerp(From.Z, Z, FMath::Sin(UE_HALF_PI * Along / FMath::Max(double(Near), 1.)));
	else if (Along > Far) Z = FMath::Lerp(Z, To.Z, 1 - FMath::Cos(UE_HALF_PI * (Along - Far) / FMath::Max(Whole - Far, 1.)));
	const FVector At = From + Way() * Along;
	return FVector(At.X, At.Y, Z);
}

// ---------------------------------------------------------------- the slide

float UCalyxMovement::ClimbAlong(const FVector& Direction, const float Behind, const float Ahead) const
{
	// Two heights rather than the floor's own normal: one facet of the ground says little, and a stair is flat on every step.
	const FVector Foot = GetActorFeetLocation(), Way = Direction.GetSafeNormal2D();
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(CalyxClimb), false, CharacterOwner);
	auto Height = [&](const float Out, double& Z)
	{
		const FVector At = Foot + Way * Out;
		FHitResult Hit;
		if (!GetWorld()->LineTraceSingleByObjectType(Hit, At + FVector(0, 0, 70), At - FVector(0, 0, 130), FCollisionObjectQueryParams(ECC_WorldStatic), Query)
			|| Hit.bStartPenetrating) return false;
		Z = Hit.ImpactPoint.Z;
		return true;
	};
	double Low = 0, High = 0;
	if (Height(-Behind, Low) && Height(Ahead, High)) return float(FMath::RadiansToDegrees(FMath::Atan2(High - Low, double(Behind + Ahead))));
	if (!CurrentFloor.IsWalkableFloor()) return 0.f;
	const FVector N = CurrentFloor.HitResult.ImpactNormal;
	return float(FMath::RadiansToDegrees(FMath::Atan2(-(N | Way), N.Z)));
}

bool UCalyxMovement::CanStartSlide() const
{
	const ACalyxCharacter* Me = Cast<ACalyxCharacter>(CharacterOwner);
	if (!Me || MovementMode != MOVE_Walking || IsCrouching() || SinceSlide < CalyxSlide::Pause) return false;
	// Word of the sprint and of the hands comes outside the moves. So the owner decides on those and the server allows for the delay,
	// but only somebody who sprints moves this fast, and that both know from the moves alone.
	const bool bOwner = Me->IsLocallyControlled();
	if (Velocity.Size2D() < CalyxSlide::StartSpeed - (bOwner ? 0.f : 10.f)) return false;
	if (!Me->CanAct()) return false;
	if (!Me->bClientUpdating) // a move made again was judged the first time, and things have changed since
	{
		if (Me->IsDodging() || Me->Hunt->IsRescuing()) return false;
		if (!Me->bSprinting && (bOwner || GetWorld()->GetTimeSeconds() - SprintedAt > 0.4)) return false;
		if (bOwner && !Me->IsPracticePilot() && !Me->Combat->CanSprint()) return false;
	}
	return ClimbAlong(Velocity, 0, 100) <= CalyxSlide::SteepestClimb;
}

bool UCalyxMovement::CanKeepSlide() const
{
	const ACalyxCharacter* Me = Cast<ACalyxCharacter>(CharacterOwner);
	return Me && bWishSlide && !bSlideBlocked && Me->CanAct() && (!Me->IsDodging() || Me->bClientUpdating) && Velocity.Size2D() >= CalyxSlide::EndSpeed
		&& ClimbAlong(Velocity, 45, 45) <= CalyxSlide::SteepestClimb;
}

void UCalyxMovement::PressSlide()
{
	if (IsSliding() || (bCorrected && bWishSlide)) { bWishSlide = false; return; }
	if (CanStartSlide()) { bWishSlide = true; bWishTried = false; KeptSlideUntil = -1000; }
	else KeptSlideUntil = GetWorld()->GetTimeSeconds() + CalyxSlide::KeptPress;
}

void UCalyxMovement::DropSlide()
{
	bWishSlide = false;
	KeptSlideUntil = -1000;
}

bool UCalyxMovement::RiseFromSlide()
{
	StandUp();
	if (IsCrouching()) return false;
	bWishSlide = bWantsToCrouch = false;
	SetMovementMode(MOVE_Walking);
	return true;
}

/** To full height with the feet where they are, in the air as well. Does nothing under a low ceiling. */
void UCalyxMovement::StandUp()
{
	const bool bBase = bCrouchMaintainsBaseLocation;
	bCrouchMaintainsBaseLocation = true;
	UnCrouch(false);
	bCrouchMaintainsBaseLocation = bBase;
}

void UCalyxMovement::SlideVelocity(const float DeltaTime)
{
	const FVector Heading = CalyxSlide::HeadingAfter(Velocity.GetSafeNormal2D(), Acceleration.GetSafeNormal2D(), DeltaTime);
	const float Speed = CalyxSlide::SpeedAfter(Velocity.Size2D(), ClimbAlong(Heading, 45, 45), DeltaTime);
	Velocity = Heading * Speed;
}

bool UCalyxMovement::CanStepUp(const FHitResult& Hit) const
{
	if (IsSliding() && Hit.IsValidBlockingHit() && Hit.ImpactPoint.Z > GetActorFeetLocation().Z + CalyxSlide::Step) return false;
	return Super::CanStepUp(Hit);
}

void UCalyxMovement::HandleImpact(const FHitResult& Hit, const float TimeSlice, const FVector& MoveDelta)
{
	// Brushing along something is fine. Running into it is not.
	if (IsSliding() && (Hit.ImpactNormal.GetSafeNormal2D() | MoveDelta.GetSafeNormal2D()) < -0.5) bSlideBlocked = true;
	Super::HandleImpact(Hit, TimeSlice, MoveDelta);
}

// ---------------------------------------------------------------- the vault

/** The ground, the landmarks, the stones. Not machines, players or the walls that nobody sees. Names are given in ReachTraversal.cpp. */
static bool IsSolidWorld(const FHitResult& Hit)
{
	const UPrimitiveComponent* C = Hit.GetComponent();
	if (!C) return false;
	const FString Name = C->GetName();
	return Name.StartsWith(TEXT("ReachSolid")) || Name.StartsWith(TEXT("ReachGround")) || Name.StartsWith(TEXT("Valley_"));
}

bool UCalyxMovement::FindVault(FCalyxVault& Out) const
{
	const UWorld* World = GetWorld();
	const float Speed = Velocity.Size2D();
	if (!World || !CharacterOwner || MovementMode != MOVE_Walking || IsCrouching() || Speed < CalyxVault::StartSpeed) return false;
	const FVector Foot = GetActorFeetLocation(), Way = Velocity.GetSafeNormal2D();
	const float Body = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(CalyxVault), false, CharacterOwner);
	const FCollisionObjectQueryParams Solid(ECC_WorldStatic);
	const auto Look = [&](FHitResult& Hit, const FVector& At, const double High, const double Low)
	{
		return World->LineTraceSingleByObjectType(Hit, FVector(At.X, At.Y, High), FVector(At.X, At.Y, Low), Solid, Query);
	};

	// What is in front, between the height of a knee and a chest.
	const float Reach = Body + FMath::Max(CalyxVault::Near, Speed * CalyxVault::Early);
	const FVector Middle = Foot + FVector(0, 0, 80);
	FHitResult Front;
	if (!World->SweepSingleByObjectType(Front, Middle, Middle + Way * Reach, FQuat::Identity, Solid, FCollisionShape::MakeCapsule(12, 44), Query)) return false;
	if (Front.bStartPenetrating || !IsSolidWorld(Front) || Front.ImpactNormal.Z > 0.7) return false;
	if ((Front.Normal.GetSafeNormal2D() | Way) > -CalyxVault::Facing) return false;

	// How high and how deep it is, along the way she runs.
	const double Near = FMath::Max((Front.ImpactPoint - Foot) | Way, 1.);
	double Top = -UE_BIG_NUMBER, Far = 0;
	constexpr double Pace = 8;
	for (double In = 4; ; In += Pace)
	{
		FHitResult Hit;
		const bool bHit = Look(Hit, Foot + Way * (Near + In), Foot.Z + CalyxVault::Highest + 60, Foot.Z - CalyxVault::Level - 10);
		if (bHit && (Hit.bStartPenetrating || !IsSolidWorld(Hit))) return false;
		if (!bHit || Hit.ImpactPoint.Z < Foot.Z + CalyxVault::Lowest - 10) { Far = Near + In; break; }
		Top = FMath::Max(Top, Hit.ImpactPoint.Z);
		if (Top > Foot.Z + CalyxVault::Highest || In > CalyxVault::Deepest) return false;
	}
	if (Top < Foot.Z + CalyxVault::Lowest) return false;

	// Ground to land on, about as high as here.
	const auto Ground = [&](FHitResult& Land, const double Along)
	{
		return Look(Land, Foot + Way * Along, Top + 20, Foot.Z - CalyxVault::Level - 10) && !Land.bStartPenetrating && IsSolidWorld(Land) && IsWalkable(Land)
			&& FMath::Abs(Land.ImpactPoint.Z - Foot.Z) <= CalyxVault::Level && (!Valley::Map().Z || Valley::Contains(FVector2D(Land.ImpactPoint)));
	};
	double Whole = Far + Body + 12;
	FHitResult Land;
	if (!Ground(Land, Whole)) return false;

	// Room to pass over it, and to stand behind it. This asks about machines and the walls round the valley as well.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxVaultRoom), false, CharacterOwner);
	FCollisionResponseParams Response;
	InitCollisionParams(Params, Response);
	const ECollisionChannel Channel = UpdatedComponent->GetCollisionObjectType();
	const float Tall = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Over(Foot.X, Foot.Y, Top + 10 + 60), Down = Land.ImpactPoint;
	FHitResult Blocked;
	if (World->SweepSingleByChannel(Blocked, Over, FVector(Down.X, Down.Y, Over.Z), FQuat::Identity, Channel, FCollisionShape::MakeCapsule(Body - 4, 60), Params, Response)) return false;
	// On a slope a capsule touches uphill of its middle, so it stands a little higher than the ground right under it.
	const auto Stand = [Body](const FHitResult& At) { return At.ImpactPoint + FVector(0, 0, Body * (1 / FMath::Max(At.ImpactNormal.Z, 0.5) - 1) + 2.4); };
	const auto Room = [&](const FVector& Feet)
	{
		return !World->OverlapBlockingTestByChannel(Feet + FVector(0, 0, Tall + 1), FQuat::Identity, Channel, FCollisionShape::MakeCapsule(Body - 1, Tall - 1), Params, Response);
	};
	FVector To = Stand(Land);
	if (!Room(To)) return false;

	// At a run the shortest vault would be over before the time is, and slow her down. She flies on as far as her speed asks, where that is free.
	const double Full = Speed * CalyxVault::Shortest;
	FHitResult Further;
	if (Full > Whole && Ground(Further, Full))
	{
		const FVector On = Stand(Further), Up(0, 0, 30 + Tall - 15);
		if (Room(On) && !World->SweepSingleByChannel(Blocked, To + Up, On + Up, FQuat::Identity, Channel, FCollisionShape::MakeCapsule(Body - 1, Tall - 15), Params, Response))
		{
			To = On;
			Whole = Full;
		}
	}

	Out = FCalyxVault();
	Out.From = Foot;
	Out.To = To;
	Out.Top = Top;
	Out.Near = Near;
	Out.Far = Far;
	Out.Speed = Speed;
	Out.Seconds = CalyxVault::Seconds(Whole, Speed);
	return true;
}

bool UCalyxMovement::StartVault()
{
	ACalyxCharacter* Me = Cast<ACalyxCharacter>(CharacterOwner);
	if (!Me || !Me->CanAct() || Me->IsDodging() || Me->Hunt->IsRescuing()) return false;
	// Busy hands jump, as they always did. A move made again was already judged the first time.
	if (!Me->bClientUpdating && !Me->IsPracticePilot() && (Me->Combat->MoveClass() != ECalMoveClass::Free || !Me->Combat->CanJump())) return false;
	FCalyxVault Found;
	if (!FindVault(Found)) return false;
	Vault = Found;
	VaultAge = 0;
	if (Me->HasAuthority()) Me->SeenVault = Found;
	SetMovementMode(MOVE_Custom, uint8(ECalyxMove::Vault));
	return true;
}

void UCalyxMovement::PhysVault(const float DeltaTime, const int32 Iterations)
{
	if (DeltaTime < MIN_TICK_TIME) return;
	const ACalyxCharacter* Me = Cast<ACalyxCharacter>(CharacterOwner);
	if (!Me || !Me->CanAct() || Vault.Seconds <= 0) { SetMovementMode(MOVE_Falling); StartNewPhysics(DeltaTime, Iterations); return; }
	// The way was looked at before she left the ground, so nothing is swept here. Her place depends on the time moved and on nothing else.
	const float Used = FMath::Min(DeltaTime, FMath::Max(Vault.Seconds - VaultAge, 0.f));
	VaultAge += Used;
	const FVector Was = UpdatedComponent->GetComponentLocation();
	const FVector Now = Vault.FeetAt(VaultAge) + FVector(0, 0, CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	FHitResult Hit;
	MoveUpdatedComponent(Now - Was, UpdatedComponent->GetComponentQuat(), false, &Hit);
	if (Used > UE_SMALL_NUMBER) Velocity = (Now - Was) / Used;
	if (VaultAge < Vault.Seconds - UE_KINDA_SMALL_NUMBER) return;
	Velocity = Vault.Way() * Vault.Speed;
	SetMovementMode(MOVE_Walking);
	StartNewPhysics(DeltaTime - Used, Iterations);
}

/** A passage, a rescue or a reset takes her somewhere else. The engine keeps a custom mode across that. */
void UCalyxMovement::OnTeleported()
{
	if (IsVaulting()) { Vault = FCalyxVault(); SetMovementMode(MOVE_Falling); }
	Super::OnTeleported();
}

// ---------------------------------------------------------------- the engine's side

void UCalyxMovement::PhysCustom(const float DeltaTime, const int32 Iterations)
{
	if (IsVaulting())
	{
		// A friend on this screen only carries on until the next word from the server.
		if (CharacterOwner->GetLocalRole() != ROLE_SimulatedProxy) PhysVault(DeltaTime, Iterations);
		else { FHitResult Hit; MoveUpdatedComponent(Velocity * DeltaTime, UpdatedComponent->GetComponentQuat(), false, &Hit); }
		return;
	}
	if (!IsSliding()) { Super::PhysCustom(DeltaTime, Iterations); return; }
	if (CharacterOwner->GetLocalRole() == ROLE_SimulatedProxy)
	{
		// A friend on this screen. Only carry on until the next word from the server.
		MoveAlongFloor(Velocity, DeltaTime);
		return;
	}
	PhysWalking(DeltaTime, Iterations); // the floor, steps, walls and edges are the engine's. Only the speed is not
	if (IsSliding() && !CanKeepSlide()) SetMovementMode(MOVE_Walking);
}

void UCalyxMovement::OnMovementModeChanged(const EMovementMode PreviousMovementMode, const uint8 PreviousCustomMode)
{
	Super::OnMovementModeChanged(PreviousMovementMode, PreviousCustomMode);
	if (!HasValidData()) return;
	if (Special() != ECalyxMove::None && !(bCorrected && Special() == ShownMove)) SpecialBegan = GetWorld()->GetTimeSeconds();
	if (IsSliding())
	{
		// The engine gives a base and a floor to walking alone.
		bSlideBlocked = false;
		bCrouchMaintainsBaseLocation = true;
		FindFloor(UpdatedComponent->GetComponentLocation(), CurrentFloor, false);
		SetBaseFromFloor(CurrentFloor);
	}
	else if (PreviousMovementMode == MOVE_Custom && ECalyxMove(PreviousCustomMode) == ECalyxMove::Slide)
	{
		SinceSlide = 0;
		bWantsToCrouch = false;
		if (!bCorrected) bWishSlide = false; // a correction only goes back to before the slide, and is about to make it again
	}
}

void UCalyxMovement::UpdateCharacterStateBeforeMovement(const float DeltaSeconds)
{
	if (CharacterOwner->GetLocalRole() == ROLE_SimulatedProxy) { Super::UpdateCharacterStateBeforeMovement(DeltaSeconds); return; }
	if (IsSliding()) { if (!CanKeepSlide()) SetMovementMode(MOVE_Walking); }
	else
	{
		SinceSlide += DeltaSeconds;
		if (bWishSlide && CanStartSlide()) SetMovementMode(MOVE_Custom, uint8(ECalyxMove::Slide));
		else bWishSlide = false;
	}
	if (!CharacterOwner->bClientUpdating) bWishTried = true;
	bWantsToCrouch = IsSliding();
	if (!bWantsToCrouch && IsCrouching()) StandUp();
	Super::UpdateCharacterStateBeforeMovement(DeltaSeconds);
}

void UCalyxMovement::UpdateCharacterStateAfterMovement(const float DeltaSeconds)
{
	if (CharacterOwner->GetLocalRole() != ROLE_SimulatedProxy && !IsSliding() && IsCrouching()) StandUp();
	Super::UpdateCharacterStateAfterMovement(DeltaSeconds);
}

FCalyxMoveEnd UCalyxMovement::MoveEnd() const
{
	FCalyxMoveEnd Out;
	Out.Special = Special();
	Out.SinceSlide = SinceSlide;
	Out.bLow = IsCrouching();
	if (IsVaulting()) { Out.Vault = Vault; Out.VaultAge = VaultAge; }
	return Out;
}

bool UCalyxMovement::ClientUpdatePositionAfterServerUpdate()
{
	// Making the old moves again sets the wish to what it was in each. Put back the one that counts now.
	const bool bWish = bWishSlide, bTried = bWishTried;
	const float Pace = MaxWalkSpeed;
	if (bCorrected) { SinceSlide = Restore.SinceSlide; Vault = Restore.Vault; VaultAge = Restore.VaultAge; }
	const bool bResult = Super::ClientUpdatePositionAfterServerUpdate();
	MaxWalkSpeed = Pace;
	bWishSlide = bWish && (IsSliding() || !bTried);
	if (bCorrected) LargestShift = FMath::Max(LargestShift, float(FVector::Dist(Shown, UpdatedComponent->GetComponentLocation())));
	bCorrected = false;
	return bResult;
}
