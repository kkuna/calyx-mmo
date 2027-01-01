#include "CalyxCharacter.h"
#include "Calyx.h"
#include "CalyxCombatComponent.h"
#include "CalyxCombatStats.h"
#include "CalyxDebugRegistry.h"
#include "CalyxBattleFx.h"
#include "CalyxTrainingDummy.h"
#include "ScrapHound.h"
#include "ReachMachine.h"
#include "BellowBull.h"
#include "BellowBullRules.h"
#include "CalyxMachineData.h"
#include "ReachMachineRig.h"
#include "TrainingVisualComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "CalyxRescue.h"
#include "CalyxRoleMoveRules.h"
#include "CalyxSocial.h"
#include "CalyxSupportComponent.h"
#include "CollisionShape.h"
#include "UObject/ObjectKey.h"
#if WITH_EDITOR
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#endif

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
	// Damage is already scaled once by the caller; HitScale applies only when scheduling delayed secondary hits.
	int32 Land(ACalyxCharacter& Hunter, ECalAction Skill, int32 Damage, float Critical, bool bEmpowered,
		bool bSecondary = false, uint32 BurnId = 0, float HitScale = 1.f, float WeakScale = 1.f) const
	{
		AActor* Target = Actor.Get();
		if (!Target || Damage <= 0 || !CalyxCombatStats::AllowsPlay(&Hunter)) return 0;
		Damage = FMath::RoundToInt(Damage * CalyxDebug::DamageScale(&Hunter)); // 1 unless the debug menu says otherwise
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
			float EffectiveCrit = Critical;
			if (bWeakHit && EffectiveCrit <= 0.f && !FMath::IsNearlyEqual(WeakScale, 1.f, 1e-6f))
			{
				const FCalMachinePart* HitPartDef = Part >= 0 ? CalyxMachines::FindPartByBit(ECalMachine::Hound, static_cast<uint8>(Part)) : nullptr;
				EffectiveCrit = CalyxCombatStats::ScaleWeakCrit(HitPartDef ? HitPartDef->CritMultiplier : 1.75f, WeakScale);
			}
			Applied = Hound->ServerHit(&Hunter, Damage, bWeakHit && Part == 0, Effect, EffectiveCrit, bEmpowered, bWeakHit && Part == 1, Skill);
			Where = Hound->LastHitLocation;
		}
		else
		{
			// Small machines and the Bull share part, epoch and burn semantics.
			auto HitMachine = [&](auto* Animal, float DefaultCrit)
			{
				if (Epoch != Animal->Epoch() || Animal->IsDead()) return;
				Fire = &Animal->BurnSerial;
				if (BurnId && BurnId != *Fire) return;
				// Preserve the original weakpoint on both stages of a Tear shot.
				// A detached part must never redirect the sonic burst to its twin.
				const bool bPart = bWeak && (bSecondary ? Skill == ECalAction::Tear : Animal->IsPartExposed(Part));
				float EffectiveCrit = Critical;
				if (bPart && !bSecondary && EffectiveCrit <= 0.f && !FMath::IsNearlyEqual(WeakScale, 1.f, 1e-6f))
					EffectiveCrit = CalyxCombatStats::ScaleWeakCrit(DefaultCrit, WeakScale);
				Applied = Animal->ServerHit(&Hunter, Damage, bPart ? Part : INDEX_NONE, Effect, EffectiveCrit, bEmpowered, Skill);
				Where = Animal->LastHitLocation();
				bWeakHit = !bSecondary && Animal->WasLastHitWeak();
			};
			if (AReachMachine* Animal = Cast<AReachMachine>(Target))
			{
				const FCalMachinePart* HitPartDef = Part >= 0 ? CalyxMachines::FindPartByBit(Animal->Kind(), static_cast<uint8>(Part)) : nullptr;
				HitMachine(Animal, HitPartDef ? HitPartDef->CritMultiplier : 1.75f);
			}
			else if (ABellowBull* Boss = Cast<ABellowBull>(Target))
			{
				HitMachine(Boss, Part == BellowBullRules::ThroatPart ? BellowBullRules::ThroatCritMultiplier : BellowBullRules::ValveCritMultiplier);
			}
		}
		if (Applied <= 0) return 0;
		Hunter.ClientStrike(Target, Where, Normal, Applied, bWeakHit, Skill, bSecondary);
		if (bSecondary) return Applied;

		const FCalMove& Move = CalyxWeapons::Get(Skill);
		auto Delay = [this, &Hunter, Skill](float DelaySec, int32 Amount, uint32 Id)
		{
			FTimerHandle Timer;
			Hunter.GetWorldTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(&Hunter,
				[Hit = *this, By = &Hunter, Skill, Amount, Id, CastEpoch = Hunter.CombatEpoch]()
				{
					if (CastEpoch != By->CombatEpoch) return;
					Hit.Land(*By, Skill, Amount, 1.f, false, true, Id, 1.f, 1.f);
				}), DelaySec, false);
		};
		if (Skill == ECalAction::Fire && Fire)
		{
			const uint32 Id = ++*Fire;
			const int32 BurnTickDamage = CalyxCombatStats::ScaleDirectDamage(Move.BurnDamage, HitScale);
			for (int32 Tick = 1; Tick <= Move.BurnTicks; ++Tick)
				Delay(Tick * Move.BurnIntervalSec, BurnTickDamage, Id);
		}
		if (Skill == ECalAction::Tear)
			Delay(Move.BlastDelaySec, CalyxCombatStats::ScaleDirectDamage(Move.BlastDamage, HitScale), 0);
		return Applied;
	}
};

void Launch(ACalyxCharacter& Hunter, const FCalMove& Move, const FRotator& Aim, const FVector& Chest,
	const FVector& Sight, const FRotator& Spread, int32 Damage, float Speed, float Critical, float HitScale, bool bFullDraw)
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
#if WITH_EDITOR
	if (Move.Action == ECalAction::Fire && FParse::Param(FCommandLine::Get(), TEXT("CalyxMachineCheck")))
	{
		UE_LOG(LogCalyx, Display, TEXT("MACHINECHECK SERVER shot pitch=%.4f yaw=%.4f hit=%s"),
			Aim.Pitch, Aim.Yaw, *GetNameSafe(Hit.GetComponent()));
	}
#endif
	const float Distance = FVector::Distance(Chest, End);
	const FVector Start = Chest + Direction * FMath::Min(52.f, Distance * 0.3f);
	const float Flight = FMath::Max(0.025f, Distance / Speed);
	Hunter.MulticastArrow(Start, End, Flight, Move.Action);
	FContact Contact(Hit);
	if (!Contact.Actor.IsValid()) return;
	if (!bFullDraw)
	{
		// A rushed arrow has no bite: wherever it lands, it lands on the body.
		Contact.bWeak = false;
		Contact.Part = INDEX_NONE;
	}
	FTimerHandle Arrival;
	Hunter.GetWorldTimerManager().SetTimer(Arrival, FTimerDelegate::CreateWeakLambda(&Hunter,
		[Contact, By = &Hunter, Skill = Move.Action, Damage, Critical, HitScale, CastEpoch = Hunter.CombatEpoch]()
		{
			if (CastEpoch != By->CombatEpoch) return;
			Contact.Land(*By, Skill, Damage, Critical, false, false, 0, HitScale, 1.f);
		}), Flight, false);
}
}

#include "CalyxRoleMoves.inl"

void ACalyxCharacter::ServerResolveMove(ECalAction Action, float DrawAlpha, bool bEmpowered, const FRotator* BowView)
{
	if (!HasAuthority() || !CanAct() || !GetController() || Action == ECalAction::None || !CalyxWeapons::IsValid(Action)) return;
	if (Action >= ECalAction::MaulSwing)
	{
		if (CalyxRoleMoveRules::IsSupportAction(Action))
		{
			if (Support) Support->Resolve(Action, DrawAlpha);
		}
		else
		{
			CalyxRoleMoves::Resolve(*this, Action, DrawAlpha, bEmpowered);
		}
		return;
	}
	const FCalMove& Move = CalyxWeapons::Get(Action);
	if (Action == ECalAction::Dome) return; // Protection and lifetime are owned by the combat component.
	const FCalGearStats GearStats = CalyxCombatStats::StatsFor(this, CalyxWeapons::WeaponFor(Action));
	// A release view belongs only to a bow shot resolving in this input event.
	// Buffered attacks and channels still sample the current view when they actually fire.
	const FRotator Aim = Move.bBow && BowView ? *BowView : GetControlRotation();
	const FVector Origin = GetActorLocation();
	const FVector Chest = Origin + FVector(0, 0, 42);
	if (Move.bBow)
	{
		const FRotationMatrix Basis(Aim);
		const FVector Sight = Origin + FVector(0, 0, 55) + Basis.GetUnitAxis(EAxis::Y) * 48.f + Basis.GetUnitAxis(EAxis::Z) * 22.f;
		const float BaseCrit = Combat->IsZoomAiming() ? CalyxWeapons::Draw().ZoomWeakMultiplier : CalyxWeapons::Draw().WeakMultiplier;
		// On a bow shot, empowered means drawn standing still from start to finish.
		const float Crit = CalyxCombatStats::ScaleWeakCrit(BaseCrit, GearStats.WeakScale) * (bEmpowered ? CalyxPacing::Get().SteadyWeakScale : 1.f);
		const bool bFullDraw = DrawAlpha + 1e-3f >= CalyxPacing::Get().FullDrawAt;
		if (Action == ECalAction::Volley)
		{
			const int32 ShotDamage = CalyxCombatStats::ScaleDirectDamage(Move.Damage, GearStats.HitScale);
			for (const FCalVolleyShot& Shot : CalyxWeapons::VolleyShots())
				Launch(*this, Move, Aim, Chest, Sight, FRotator(Shot.PitchOffsetDeg, Shot.YawOffsetDeg, 0), ShotDamage, Shot.SpeedCmPerSec, Crit, GearStats.HitScale, bFullDraw);
		}
		else
		{
			const bool bNormal = Action == ECalAction::Arrow;
			const int32 RawDamage = bNormal ? CalyxWeapons::EvalDrawDamage(DrawAlpha) : Move.Damage;
			const int32 ShotDamage = CalyxCombatStats::ScaleDirectDamage(RawDamage, GearStats.HitScale);
			Launch(*this, Move, Aim, Chest, Sight, FRotator::ZeroRotator,
				ShotDamage,
				bNormal ? CalyxWeapons::EvalDrawSpeedCmPerSec(DrawAlpha) : Move.SpeedCmPerSec, Crit, GearStats.HitScale, bFullDraw);
		}
		return;
	}

	const bool bPulse = Action == ECalAction::Taunt;
	const FVector Forward = Aim.Vector().GetSafeNormal2D();
	const double Cone = FMath::Cos(FMath::DegreesToRadians(Move.HalfAngleDeg));
	const int32 Power = CalyxCombatStats::ScaleDirectDamage(Move.Damage + (bEmpowered ? Move.EmpoweredBonusDamage : 0), GearStats.HitScale);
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
		if (Contact.Land(*this, Action, Power, 0.f, bEmpowered, false, 0, 1.f, GearStats.WeakScale) > 0) bLanded = true;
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
