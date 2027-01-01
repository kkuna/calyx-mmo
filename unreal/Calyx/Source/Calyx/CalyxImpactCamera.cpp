#include "CalyxImpactCamera.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxPreferences.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
#include "Camera/CameraTypes.h"
#include "Engine/World.h"

namespace
{
constexpr float FreshSec = 0.25f;     // a hitch or a return from another view must not replay old hits
constexpr float HeavyDamage = 15.f;   // of 100 health
constexpr float FullDamage = 40.f;    // the Bull's smash
constexpr float GuardStrength = 0.55f;
constexpr float HitLean = 0.5f;       // wounds lean fully, own hits half as much
}

float CalyxImpactCamera::HitStrength(ECalAction Action, bool bWeak)
{
	float Strength = 0.f;
	switch (Action)
	{
	case ECalAction::Slam: Strength = 0.9f; break;
	case ECalAction::Lunge: Strength = 0.7f; break;
	case ECalAction::Thrust3: Strength = 0.6f; break;
	case ECalAction::Tear: Strength = 0.45f; break;
	default: break;
	}
	return bWeak ? FMath::Clamp(Strength + 0.1f, 0.5f, 1.f) : Strength;
}

float CalyxImpactCamera::WoundStrength(int32 Damage, bool bDefeated)
{
	if (Damage <= 0) return 0.f;
	if (bDefeated) return 1.f;
	if (Damage < HeavyDamage) return 0.f;
	return FMath::Lerp(0.55f, 1.f, FMath::Clamp((Damage - HeavyDamage) / (FullDamage - HeavyDamage), 0.f, 1.f));
}

void CalyxImpactCamera::Apply(const FCalImpactMotion& Motion, const FVector& Pivot, FMinimalViewInfo& View)
{
	if (Motion.IsStill()) return;
	// The spring arm has already cleared the space ahead. Push less when a wall holds the camera close to the hunter.
	const double Room = FVector::Dist(View.Location, Pivot) * 0.02;
	View.Location += View.Rotation.Vector() * FMath::Min(double(Motion.Push * MaxPushCm), Room);
	View.Rotation.Roll += Motion.Roll * MaxRollDeg;
}

void FCalyxImpactCamera::ReadHits(const ACalyxCharacter& Me, float Now, bool bQuiet, const FVector& ViewRight)
{
	const TArray<FCalyxImpact>& Hits = Me.RecentImpacts();
	const uint32 Newest = Hits.Num() ? Hits.Last().Serial : 0;
	const float WoundTime = Me.Hunt->LastHitTime;
	const bool bWounded = bSeeded && WoundTime != SeenWound && Now - WoundTime <= FreshSec;

	// A slam can strike a whole pack on one frame. Only its strongest contact counts.
	float Best = 0.f, Side = 0.f;
	if (bSeeded && !bQuiet)
	{
		for (int32 I = Hits.Num() - 1; I >= 0 && Hits[I].Serial > SeenHit; --I)
		{
			const FCalyxImpact& Hit = Hits[I];
			if (Now - Hit.When > FreshSec) break;
			const FVector Reach = Hit.At - Me.GetActorLocation();
			const float Near = 1.f - FMath::SmoothStep(600.f, 2400.f, float(Reach.Size()));
			const float Strength = CalyxImpactCamera::HitStrength(Hit.Action, Hit.bWeak) * Near;
			if (Strength <= Best) continue;
			Best = Strength;
			Side = float(Reach.GetSafeNormal2D() | ViewRight) * HitLean;
		}
	}
	SeenHit = Newest;
	SeenWound = WoundTime;
	bSeeded = true;
	if (bQuiet) return;

	if (Best > 0.f) Motion.Kick(Best, Side);
	if (!bWounded) return;
	// Lean away from the blow. A shield that was fully raised in time gives one firm nudge instead.
	const float Away = -float(Me.Hunt->LastDamageDir | ViewRight);
	const float Wound = CalyxImpactCamera::WoundStrength(Me.Hunt->LastDamage, Me.Hunt->IsDefeated());
	if (Wound > 0.f) Motion.Kick(Wound, Away);
	else if (Me.Combat->GuardRaise01() >= 1.f) Motion.Kick(GuardStrength, Away * HitLean);
}

void FCalyxImpactCamera::Present(const ACalyxCharacter& Me, float Dt, bool bStaged, FMinimalViewInfo& View)
{
	const UWorld* World = Me.GetWorld();
	if (!World || !Me.Hunt || !Me.Combat) return;
	const ACalyxController* PC = Cast<ACalyxController>(Me.GetController());
	const bool bMenu = !PC || PC->bShowMouseCursor || PC->IsProfileOpen() || PC->IsSocialOpen() || CalyxPrefs::Suspended(World);
	// bAiming also means a raised shield, so only the bow counts as precision aim.
	const bool bPrecise = Me.Weapon == ECalyxWeapon::Bow && (Me.bAiming || Me.Combat->IsDrawing());
	const bool bQuiet = bStaged || bMenu || bPrecise || CalyxPrefs::Get(World).bReduceShake;

	// Hits are still marked as seen while quiet, so nothing plays late.
	ReadHits(Me, float(World->GetTimeSeconds()), bQuiet, FRotationMatrix(View.Rotation).GetUnitAxis(EAxis::Y));
	if (bStaged)
	{
		Motion.Reset();
		return;
	}
	Motion.Step(Dt, bQuiet);
	CalyxImpactCamera::Apply(Motion, Me.GetActorLocation() + FVector(0, 0, 55), View);
}
