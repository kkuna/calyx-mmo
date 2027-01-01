#include "CalyxCharacter.h"
#include "Calyx.h"
#include "CalyxCombatComponent.h"
#include "CalyxBattleFx.h"
#include "CalyxTrainingDummy.h"
#include "ScrapHound.h"
#include "ReachMachine.h"
#include "BellowBull.h"
#include "ReachMachineRig.h"
#include "TrainingVisualComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"

namespace
{
// A folded fan leaves holes between its moving plates. Reject empty proxy corners
// on both camera and weapon traces, so the player can hit what is visible behind it.
bool TraceSolid(const UWorld& World, FHitResult& Hit, const FVector& From, const FVector& To, FCollisionQueryParams Params)
{
	while (World.LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params))
	{
		const AReachMachine* Animal = Cast<AReachMachine>(Hit.GetActor());
		const UReachMachineRig* Rig = Animal ? Animal->FindComponentByClass<UReachMachineRig>() : nullptr;
		if (!Rig || !Rig->SkipEmpty(Hit, Params)) return true;
	}
	return false;
}

// Every delayed strike belongs to one life of one machine. A reset must cancel an
// arrow still in flight or a lingering flame, even when the actor itself is reused.
struct FContact
{
	TWeakObjectPtr<AActor> Actor;
	uint32 Epoch = 0;
	FVector At = FVector::ZeroVector;
	FVector Normal = FVector::UpVector;
	bool bWeak = false;
	int32 Part = INDEX_NONE;

	explicit FContact(const FHitResult& Hit)
		: Actor(Hit.GetActor()), At(Hit.ImpactPoint), Normal(Hit.ImpactNormal)
	{
		if (const ACalyxTrainingDummy* Post = Cast<ACalyxTrainingDummy>(Actor.Get()))
		{
			Epoch = Post->Epoch();
			bWeak = Post->IsWeakHit(Hit);
		}
		else if (const AScrapHound* Hound = Cast<AScrapHound>(Actor.Get()))
		{
			Epoch = Hound->Epoch();
			if (Hound->IsJawHit(Hit) && !Hound->IsJawBroken()) Part = 0;
			else if (Hound->IsCellHit(Hit)) Part = 1;
			bWeak = Part != INDEX_NONE;
		}
		else if (const AReachMachine* Animal = Cast<AReachMachine>(Actor.Get()))
		{
			Epoch = Animal->Epoch();
			Part = Animal->HitPart(Hit);
			bWeak = Part != INDEX_NONE;
		}
		else if (const ABellowBull* Boss = Cast<ABellowBull>(Actor.Get()))
		{
			Epoch = Boss->Epoch();
			Part = Boss->HitPart(Hit);
			bWeak = Part != INDEX_NONE;
		}
		else Actor.Reset();
	}

	// The delayed Tear blast keeps the struck part if it is still attached.
	// Burn ticks always deal body damage and cannot ignite additional components.
	int32 Land(ACalyxCharacter& Hunter, ECalAction Skill, int32 Damage, float Critical, bool bEmpowered,
		bool bSecondary = false, uint32 BurnId = 0) const
	{
		AActor* Target = Actor.Get();
		if (!Target || Damage <= 0) return 0;
		// A Tear shot exposes on its delayed blast. Fire ticks only deal damage.
		const bool bAppliesEffect = Skill == ECalAction::Tear ? bSecondary : !bSecondary;
		const ECalAction Effect = bAppliesEffect ? Skill : ECalAction::None;
		int32 Applied = 0;
		bool bWeakHit = bWeak && !bSecondary;
		FVector Where = At;
		uint32* Fire = nullptr;
		if (ACalyxTrainingDummy* Dummy = Cast<ACalyxTrainingDummy>(Target))
		{
			if (Epoch != Dummy->Epoch() || Dummy->IsDown()) return 0;
			Fire = &Dummy->BurnSerial;
			if (BurnId && BurnId != *Fire) return 0;
			const int32 Raw = bWeakHit ? FMath::RoundToInt(Damage * Critical) : Damage;
			Applied = Dummy->ServerHit(&Hunter, Raw, bWeakHit, Effect, bEmpowered);
		}
		else if (AScrapHound* Hound = Cast<AScrapHound>(Target))
		{
			if (Epoch != Hound->Epoch() || Hound->IsDead()) return 0;
			Fire = &Hound->BurnSerial;
			if (BurnId && BurnId != *Fire) return 0;
			bWeakHit = bWeakHit && (Part == 1 || !Hound->IsJawBroken());
			Applied = Hound->ServerHit(&Hunter, Damage, bWeakHit && Part == 0, Effect, Critical, bEmpowered, bWeakHit && Part == 1);
			Where = Hound->LastHitLocation;
		}
		else
		{
			// Small machines and the Bull share part, epoch and burn semantics.
			auto HitMachine = [&](auto* Animal)
			{
				if (Epoch != Animal->Epoch() || Animal->IsDead()) return;
				Fire = &Animal->BurnSerial;
				if (BurnId && BurnId != *Fire) return;
				// Preserve the original weakpoint on both stages of a Tear shot.
				// A detached part must never redirect the sonic burst to its twin.
				const bool bPart = bWeak && (bSecondary ? Skill == ECalAction::Tear : Animal->IsPartExposed(Part));
				Applied = Animal->ServerHit(&Hunter, Damage, bPart ? Part : INDEX_NONE, Effect, Critical, bEmpowered);
				Where = Animal->LastHitLocation();
				bWeakHit = !bSecondary && Animal->WasLastHitWeak();
			};
			if (AReachMachine* Animal = Cast<AReachMachine>(Target)) HitMachine(Animal);
			else if (ABellowBull* Boss = Cast<ABellowBull>(Target)) HitMachine(Boss);
		}
		if (Applied <= 0) return 0;
		Hunter.ClientStrike(Target, Where, Normal, Applied, bWeakHit, Skill, bSecondary);
		if (bSecondary) return Applied;

		const FCalMove& Move = CalyxWeapons::Get(Skill);
		auto Delay = [this, &Hunter, Skill](float DelaySec, int32 Amount, uint32 Id)
		{
			FTimerHandle Timer;
			Hunter.GetWorldTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(&Hunter,
				[Hit = *this, By = &Hunter, Skill, Amount, Id]()
				{
					Hit.Land(*By, Skill, Amount, 1.f, false, true, Id);
				}), DelaySec, false);
		};
		if (Skill == ECalAction::Fire && Fire)
		{
			const uint32 Id = ++*Fire;
			for (int32 Tick = 1; Tick <= Move.BurnTicks; ++Tick)
				Delay(Tick * Move.BurnIntervalSec, Move.BurnDamage, Id);
		}
		if (Skill == ECalAction::Tear) Delay(Move.BlastDelaySec, Move.BlastDamage, 0);
		return Applied;
	}
};

void Launch(ACalyxCharacter& Hunter, const FCalMove& Move, const FRotator& Aim, const FVector& Chest,
	const FVector& Sight, const FRotator& Spread, int32 Damage, float Speed, float Critical)
{
	if (Speed <= 0.f) return;
	UWorld* World = Hunter.GetWorld();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxShot), false, &Hunter);
	// Trace down the camera centreline from shoulder height. A second trace from the
	// archer prevents a shot threading through a wall that only the camera can see over.
	const FVector Forward = (Aim + Spread).Vector();
	constexpr float Limit = 6000.f;
	FHitResult Focus;
	FVector Mark = Sight + Forward * Limit;
	if (TraceSolid(*World, Focus, Sight, Mark, Params))
		Mark = Focus.ImpactPoint;
	FVector Direction = (Mark - Chest).GetSafeNormal();
	if (Direction.IsNearlyZero()) Direction = Forward;
	FVector End = Chest + Direction * Limit;
	FHitResult Hit;
	if (TraceSolid(*World, Hit, Chest, End, Params)) End = Hit.ImpactPoint;
	const float Distance = FVector::Distance(Chest, End);
	const FVector Start = Chest + Direction * FMath::Min(52.f, Distance * 0.3f);
	const float Flight = FMath::Max(0.025f, Distance / Speed);
	Hunter.MulticastArrow(Start, End, Flight, Move.Action);
	const FContact Contact(Hit);
	if (!Contact.Actor.IsValid()) return;
	FTimerHandle Arrival;
	Hunter.GetWorldTimerManager().SetTimer(Arrival, FTimerDelegate::CreateWeakLambda(&Hunter,
		[Contact, By = &Hunter, Skill = Move.Action, Damage, Critical]()
		{
			Contact.Land(*By, Skill, Damage, Critical, false);
		}), Flight, false);
}
}

void ACalyxCharacter::ServerResolveMove(ECalAction Action, float DrawAlpha, bool bEmpowered)
{
	if (!HasAuthority() || !CanAct() || !GetController() || Action == ECalAction::None || !CalyxWeapons::IsValid(Action)) return;
	const FCalMove& Move = CalyxWeapons::Get(Action);
	if (Action == ECalAction::Dome) return; // Protection and lifetime are owned by the combat component.
	const FRotator Aim = GetControlRotation();
	const FVector Origin = GetActorLocation();
	const FVector Chest = Origin + FVector(0, 0, 42);
	if (Move.bBow)
	{
		const FRotationMatrix Basis(Aim);
		const FVector Sight = Origin + FVector(0, 0, 55) + Basis.GetUnitAxis(EAxis::Y) * 48.f + Basis.GetUnitAxis(EAxis::Z) * 22.f;
		const float Crit = Combat->IsZoomAiming() ? CalyxWeapons::Draw().ZoomWeakMultiplier : CalyxWeapons::Draw().WeakMultiplier;
		if (Action == ECalAction::Volley)
		{
			for (const FCalVolleyShot& Shot : CalyxWeapons::VolleyShots())
				Launch(*this, Move, Aim, Chest, Sight, FRotator(Shot.PitchOffsetDeg, Shot.YawOffsetDeg, 0), Move.Damage, Shot.SpeedCmPerSec, Crit);
		}
		else
		{
			const bool bNormal = Action == ECalAction::Arrow;
			Launch(*this, Move, Aim, Chest, Sight, FRotator::ZeroRotator,
				bNormal ? CalyxWeapons::EvalDrawDamage(DrawAlpha) : Move.Damage,
				bNormal ? CalyxWeapons::EvalDrawSpeedCmPerSec(DrawAlpha) : Move.SpeedCmPerSec, Crit);
		}
		return;
	}

	const bool bPulse = Action == ECalAction::Taunt;
	const FVector Forward = Aim.Vector().GetSafeNormal2D();
	const double Cone = FMath::Cos(FMath::DegreesToRadians(Move.HalfAngleDeg));
	const int32 Power = Move.Damage + (bEmpowered ? Move.EmpoweredBonusDamage : 0);
	bool bLanded = false;
	auto Strike = [&](AActor* Machine, const FVector& Body, float Radius)
	{
		const FVector Offset = Body - Chest;
		const float Distance = Offset.Size2D();
		if (FMath::Abs(Offset.Z) > 165.f || Distance > (bPulse ? Move.RadiusCm : Move.ReachCm + Radius)) return;
		if (!bPulse && Distance > Radius && (Offset.GetSafeNormal2D() | Forward) < Cone) return;
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxSpear), false, this);
		if (!TraceSolid(*GetWorld(), Hit, Chest, Body, Params) || Hit.GetActor() != Machine) return;
		FContact Contact(Hit);
		if (bPulse) Contact.bWeak = false;
		if (Contact.Land(*this, Action, Power, 0.f, bEmpowered) > 0) bLanded = true;
	};
	for (TActorIterator<ACalyxTrainingDummy> It(GetWorld()); It; ++It)
		if (!It->IsDown()) Strike(*It, It->GetActorLocation() + TrainingAutomaton::BodyCentre, TrainingAutomaton::BodyRadius);
	for (TActorIterator<AScrapHound> It(GetWorld()); It; ++It)
		if (!It->IsDead()) Strike(*It, It->GetActorLocation() + FVector(0, 0, 95), 85.f);
	for (TActorIterator<AReachMachine> It(GetWorld()); It; ++It)
		if (!It->IsDead()) Strike(*It, It->TargetCenter(), It->BodyRadiusCm());
	for (TActorIterator<ABellowBull> It(GetWorld()); It; ++It)
		if (!It->IsDead()) Strike(*It, It->TargetCenter(), It->BodyRadiusCm());
	if (bLanded && !bPulse && !bEmpowered) Combat->GainCharge(Move.ChargeGain);
	// An empowered slam only spends kinetic charge on contact.
	if (!bLanded && bEmpowered) Combat->GainCharge(Move.EmpoweredChargeCost);
}

void ACalyxCharacter::ClientStrike_Implementation(AActor* Target, FVector_NetQuantize At, FVector_NetQuantizeNormal Normal,
	int32 Amount, bool bWeak, ECalAction Action, bool bSecondary)
{
	if (!Target || Amount <= 0) return;
	if (!bSecondary) BattleFx->Impact(Action, At, Normal, bWeak);
	if (HitReceipts.Num() >= 32) HitReceipts.RemoveAt(0, 1, EAllowShrinking::No);
	HitReceipts.Add(FCalyxImpact{++HitSerial, Target, At, Amount, bWeak, Action, float(GetWorld()->GetTimeSeconds())});
}
