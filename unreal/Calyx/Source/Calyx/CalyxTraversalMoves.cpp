// The Seeker's moves beyond walking, jumping and the dodge. The owner's machine and the server make the same move from the same
// input, so nothing waits for the network. Everything here may run again for a move that is a round trip old: keep the clock,
// sounds and effects out of it. See design/traversal-moves.md.
#include "CalyxTraversalMoves.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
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

// ---------------------------------------------------------------- the engine's side

void UCalyxMovement::PhysCustom(const float DeltaTime, const int32 Iterations)
{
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
	return Out;
}

bool UCalyxMovement::ClientUpdatePositionAfterServerUpdate()
{
	// Making the old moves again sets the wish to what it was in each. Put back the one that counts now.
	const bool bWish = bWishSlide, bTried = bWishTried;
	const float Pace = MaxWalkSpeed;
	if (bCorrected) SinceSlide = Restore.SinceSlide;
	const bool bResult = Super::ClientUpdatePositionAfterServerUpdate();
	MaxWalkSpeed = Pace;
	bWishSlide = bWish && (IsSliding() || !bTried);
	if (bCorrected) LargestShift = FMath::Max(LargestShift, float(FVector::Dist(Shown, UpdatedComponent->GetComponentLocation())));
	bCorrected = false;
	return bResult;
}
