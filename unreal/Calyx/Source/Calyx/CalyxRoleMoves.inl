// Included in CalyxStrikes.cpp to share authoritative hit detection and contact resolution.

namespace CalyxRoleMoves
{
namespace Detail
{
bool IsValidAttacker(const ACalyxCharacter& Hunter)
{
	if (!Hunter.HasAuthority() || Hunter.IsActorBeingDestroyed() || Hunter.IsHidden())
	{
		return false;
	}
	if (!Hunter.CanAct() || !Hunter.GetController() || !Hunter.GetWorld() || !CalyxCombatStats::AllowsPlay(&Hunter))
	{
		return false;
	}
	if (const ACalyxPlayerState* PS = Hunter.GetPlayerState<ACalyxPlayerState>(); PS && (PS->IsAway() || PS->IsInactive()))
	{
		return false;
	}
	return true;
}

bool IsCombatMachine(const AActor* Actor)
{
	return Actor != nullptr
		&& (Actor->IsA<ACalyxTrainingDummy>()
			|| Actor->IsA<AScrapHound>()
			|| Actor->IsA<AReachMachine>()
			|| Actor->IsA<ABellowBull>());
}

bool IsMachineAlive(const AActor* Actor)
{
	if (!IsValid(Actor) || Actor->IsActorBeingDestroyed())
	{
		return false;
	}
	if (const ACalyxTrainingDummy* Dummy = Cast<ACalyxTrainingDummy>(Actor)) return !Dummy->IsDown();
	if (const AScrapHound* Hound = Cast<AScrapHound>(Actor)) return !Hound->IsDead();
	if (const AReachMachine* Animal = Cast<AReachMachine>(Actor)) return !Animal->IsDead();
	if (const ABellowBull* Boss = Cast<ABellowBull>(Actor)) return !Boss->IsDead();
	return false;
}

uint32 MachineEpoch(const AActor* Actor)
{
	if (const ACalyxTrainingDummy* Dummy = Cast<ACalyxTrainingDummy>(Actor)) return Dummy->Epoch();
	if (const AScrapHound* Hound = Cast<AScrapHound>(Actor)) return Hound->Epoch();
	if (const AReachMachine* Animal = Cast<AReachMachine>(Actor)) return Animal->Epoch();
	if (const ABellowBull* Boss = Cast<ABellowBull>(Actor)) return Boss->Epoch();
	return 0u;
}

FVector MachineCenter(const AActor* Actor)
{
	if (const ACalyxTrainingDummy* Dummy = Cast<ACalyxTrainingDummy>(Actor)) return Dummy->GetActorLocation() + TrainingAutomaton::BodyCentre;
	if (const AScrapHound* Hound = Cast<AScrapHound>(Actor)) return Hound->TargetCenter();
	if (const AReachMachine* Animal = Cast<AReachMachine>(Actor)) return Animal->TargetCenter();
	if (const ABellowBull* Boss = Cast<ABellowBull>(Actor)) return Boss->TargetCenter();
	return Actor ? Actor->GetActorLocation() : FVector::ZeroVector;
}

float MachineRadius(const AActor* Actor)
{
	if (!Actor) return 60.f;
	if (Actor->IsA<ACalyxTrainingDummy>()) return TrainingAutomaton::BodyRadius;
	if (const AScrapHound* Hound = Cast<AScrapHound>(Actor)) return FMath::Max(Hound->BodyRadiusCm(), 85.f);
	if (const AReachMachine* Animal = Cast<AReachMachine>(Actor)) return Animal->BodyRadiusCm();
	if (const ABellowBull* Boss = Cast<ABellowBull>(Actor)) return Boss->BodyRadiusCm();
	return 60.f;
}

bool CanTargetActor(const ACalyxCharacter& Hunter, const FVector& SourceOrigin, const AActor* Target, const FVector& TargetLoc)
{
	if (!IsCombatMachine(Target) || !IsMachineAlive(Target))
	{
		return false;
	}
	const FVector HunterLoc = Hunter.GetActorLocation();
	if (!CalyxRoleMoveRules::AreInSameCombatSpace(HunterLoc, TargetLoc)
		|| !CalyxRoleMoveRules::AreInSameCombatSpace(SourceOrigin, TargetLoc))
	{
		return false;
	}
	if (const ABellowBull* Boss = Cast<ABellowBull>(Target))
	{
		const FVector ArenaCenter = Boss->ArenaCenterLocation();
		if (!CalyxRoleMoveRules::CanEngageFoundryActor(HunterLoc, ArenaCenter)
			|| !CalyxRoleMoveRules::CanEngageFoundryActor(SourceOrigin, ArenaCenter))
		{
			return false;
		}
	}
	return true;
}

FVector ComputeSightOrigin(const ACalyxCharacter& Hunter, const FRotator& Aim)
{
	const FRotationMatrix Basis(Aim);
	return Hunter.GetActorLocation() + FVector(0.f, 0.f, 55.f)
		+ Basis.GetUnitAxis(EAxis::Y) * 48.f
		+ Basis.GetUnitAxis(EAxis::Z) * 22.f;
}

/**
 * Sweeps a sphere on ECC_Visibility while skipping empty folded Fanear fan proxy corners
 * via UReachMachineRig::SkipEmpty, matching TraceSolid semantics for non-zero widths.
 */
bool SweepSolid(
	const UWorld& World,
	FHitResult& OutHit,
	const FVector& From,
	const FVector& To,
	float RadiusCm,
	FCollisionQueryParams Params)
{
	if (RadiusCm <= KINDA_SMALL_NUMBER)
	{
		return TraceSolid(World, OutHit, From, To, Params);
	}
	const FCollisionShape Sphere = FCollisionShape::MakeSphere(RadiusCm);
	const FVector Dir = (To - From).GetSafeNormal();
	for (int32 Attempt = 0; Attempt < 8; ++Attempt)
	{
		if (!World.SweepSingleByChannel(OutHit, From, To, FQuat::Identity, ECC_Visibility, Sphere, Params))
		{
			return false;
		}
		const AReachMachine* Animal = Cast<AReachMachine>(OutHit.GetActor());
		const UReachMachineRig* Rig = Animal ? Animal->FindComponentByClass<UReachMachineRig>() : nullptr;
		if (Rig && Rig->SkipEmpty(OutHit, Params, FMath::Max(3.f, RadiusCm)))
		{
			continue;
		}
		if (OutHit.bStartPenetrating)
		{
			if (OutHit.ImpactPoint.IsNearlyZero())
			{
				OutHit.ImpactPoint = OutHit.Location.IsNearlyZero() ? From : OutHit.Location;
			}
			if (OutHit.ImpactNormal.IsNearlyZero())
			{
				OutHit.ImpactNormal = Dir.IsNearlyZero() ? FVector::UpVector : -Dir;
			}
		}
		return true;
	}
	return false;
}

/**
 * Verifies solid-wall line of sight between From and To (ignoring the caster and optionally
 * previously pierced machines, never ignoring solid walls or terrain).
 */
bool HasClearWallLOS(
	const UWorld& World,
	const FVector& From,
	const FVector& To,
	const AActor* IgnoreAttacker,
	const AActor* ExpectedTarget,
	TConstArrayView<const AActor*> ExtraIgnoredMachines = {},
	FHitResult* OutHit = nullptr)
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxRoleMoveLOS), false, IgnoreAttacker);
	for (const AActor* Ignored : ExtraIgnoredMachines)
	{
		if (Ignored && Ignored != ExpectedTarget)
		{
			Params.AddIgnoredActor(Ignored);
		}
	}
	FHitResult Hit;
	const bool bBlocked = TraceSolid(World, Hit, From, To, Params);
	if (OutHit)
	{
		*OutHit = Hit;
	}
	if (!bBlocked)
	{
		return true;
	}
	return Hit.GetActor() == ExpectedTarget;
}

/**
 * Resolves an aimed ranged ray from shoulder Sight -> Chest using exact TraceSolid first
 * (preserving precise weakpoint hits under the reticle), then falling back to a bounded
 * SweepSolid capped strictly at the solid wall distance if the exact ray missed machines.
 */
void TraceOrSweepAimedTarget(
	const UWorld& World,
	const ACalyxCharacter& Hunter,
	const FVector& Chest,
	const FVector& Sight,
	const FRotator& Aim,
	float MaxRangeCm,
	float SweepRadiusCm,
	FVector& OutDir,
	FVector& OutEnd,
	FHitResult& OutHit)
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxRoleMoveAim), false, &Hunter);
	const FVector Forward = Aim.Vector().GetSafeNormal();
	const FVector SafeForward = Forward.IsNearlyZero() ? Hunter.GetActorForwardVector() : Forward;

	FHitResult Focus;
	FVector Mark = Sight + SafeForward * MaxRangeCm;
	if (TraceSolid(World, Focus, Sight, Mark, Params))
	{
		Mark = Focus.ImpactPoint;
	}
	OutDir = (Mark - Chest).GetSafeNormal();
	if (OutDir.IsNearlyZero())
	{
		OutDir = SafeForward;
	}

	OutEnd = Chest + OutDir * MaxRangeCm;
	OutHit = FHitResult();
	const bool bExactHit = TraceSolid(World, OutHit, Chest, OutEnd, Params);
	if (bExactHit)
	{
		OutEnd = OutHit.ImpactPoint;
		if (IsCombatMachine(OutHit.GetActor()))
		{
			return;
		}
	}

	if (SweepRadiusCm > KINDA_SMALL_NUMBER)
	{
		const float WallCapDist = bExactHit ? FVector::Distance(Chest, OutEnd) : MaxRangeCm;
		if (WallCapDist > 12.f)
		{
			const FVector SweepStart = Chest + OutDir * FMath::Min(12.f, WallCapDist * 0.25f);
			const FVector SweepEnd = Chest + OutDir * WallCapDist;
			FHitResult SweepHit;
			if (SweepSolid(World, SweepHit, SweepStart, SweepEnd, SweepRadiusCm, Params)
				&& IsCombatMachine(SweepHit.GetActor())
				&& HasClearWallLOS(World, Chest, SweepHit.ImpactPoint, &Hunter, SweepHit.GetActor()))
			{
				OutHit = SweepHit;
				OutEnd = SweepHit.ImpactPoint;
			}
		}
	}
}

FVector GroundPointIfAirborne(const UWorld& World, const ACalyxCharacter& Hunter, const FVector& Point, bool bHitSolid)
{
	if (bHitSolid)
	{
		return Point;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxRoleMoveGround), false, &Hunter);
	FHitResult FloorHit;
	const FVector Top = Point + FVector(0.f, 0.f, 60.f);
	const FVector Bottom = Point - FVector(0.f, 0.f, 1600.f);
	if (TraceSolid(World, FloorHit, Top, Bottom, Params))
	{
		return FloorHit.ImpactPoint;
	}
	return Point;
}

FVector ProjectPoolToFloor(const UWorld& World, const ACalyxCharacter& Hunter, const FVector& Point)
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxRoleMovePoolFloor), false, &Hunter);
	const FVector Top = Point + FVector(0.f, 0.f, 30.f);
	const FVector Bottom = Point - FVector(0.f, 0.f, 260.f);
	FHitResult FloorHit;
	for (int32 Step = 0; Step < 8; ++Step)
	{
		if (!TraceSolid(World, FloorHit, Top, Bottom, Params))
		{
			return Point;
		}
		if (IsCombatMachine(FloorHit.GetActor()))
		{
			Params.AddIgnoredActor(FloorHit.GetActor());
			continue;
		}
		return FloorHit.ImpactPoint;
	}
	return Point;
}

FContact MakeBodyContact(AActor* Machine, const FVector& At, const FVector& Normal)
{
	FContact Contact(FHitResult{});
	Contact.Actor = Machine;
	Contact.Epoch = MachineEpoch(Machine);
	Contact.At = At;
	Contact.Normal = Normal.IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal();
	Contact.bWeak = false;
	Contact.Part = INDEX_NONE;
	return Contact;
}
/**
 * Training Automaton expects pre-scaled weakpoint damage in FContact::Land (Damage * Critical),
 * whereas real machines resolve per-part CritMultiplier when Critical <= 0.
 */
float ResolveDirectCrit(const AActor* Target, float WeakScale)
{
	if (Target && Target->IsA<ACalyxTrainingDummy>())
	{
		return CalyxCombatStats::ScaleWeakCrit(CalyxRoleMoveRules::DefaultDummyWeakCrit, WeakScale);
	}
	return 0.f;
}

int32 LandDirectContact(
	ACalyxCharacter& Hunter,
	const FVector& SourceOrigin,
	const FContact& Contact,
	ECalAction Action,
	int32 Damage,
	bool bEmpowered,
	float HitScale,
	float WeakScale)
{
	AActor* Target = Contact.Actor.Get();
	if (!Target || Damage <= 0 || !CanTargetActor(Hunter, SourceOrigin, Target, MachineCenter(Target)))
	{
		return 0;
	}
	const float Crit = ResolveDirectCrit(Target, WeakScale);
	return Contact.Land(Hunter, Action, Damage, Crit, bEmpowered, false, 0u, HitScale, WeakScale);
}

/**
 * Authoritative Blaze ground-pool pulse delivery.
 * Passes ECalAction::Blaze to ServerHit so machines entering the pool build Fire/fuse properly,
 * while passing bSecondary=true to ClientStrike so HUD damage numbers show without replaying
 * the initial bomb detonation burst on every tick.
 */
int32 LandBlazePoolTick(
	ACalyxCharacter& Hunter,
	const FVector& PoolCenter,
	AActor* Target,
	uint32 ExpectedEpoch,
	const FVector& HitAt,
	const FVector& HitNormal,
	int32 Damage)
{
	if (!Target || Damage <= 0 || !IsValidAttacker(Hunter))
	{
		return 0;
	}
	if (!CanTargetActor(Hunter, PoolCenter, Target, MachineCenter(Target)))
	{
		return 0;
	}
	if (MachineEpoch(Target) != ExpectedEpoch)
	{
		return 0;
	}
	Damage = FMath::RoundToInt(Damage * CalyxDebug::DamageScale(&Hunter));

	int32 Applied = 0;
	FVector Where = HitAt;
	if (ACalyxTrainingDummy* Dummy = Cast<ACalyxTrainingDummy>(Target))
	{
		if (Dummy->IsDown()) return 0;
		Applied = Dummy->ServerHit(&Hunter, Damage, false, ECalAction::Blaze, false);
		Where = Dummy->GetBodyWorldLocation();
	}
	else if (AScrapHound* Hound = Cast<AScrapHound>(Target))
	{
		if (Hound->IsDead()) return 0;
		Applied = Hound->ServerHit(&Hunter, Damage, false, ECalAction::Blaze, 0.f, false, false);
		Where = Hound->LastHitLocation;
	}
	else if (AReachMachine* Animal = Cast<AReachMachine>(Target))
	{
		if (Animal->IsDead()) return 0;
		Applied = Animal->ServerHit(&Hunter, Damage, INDEX_NONE, ECalAction::Blaze, 0.f, false);
		Where = Animal->LastHitLocation();
	}
	else if (ABellowBull* Boss = Cast<ABellowBull>(Target))
	{
		if (Boss->IsDead()) return 0;
		Applied = Boss->ServerHit(&Hunter, Damage, INDEX_NONE, ECalAction::Blaze, 0.f, false);
		Where = Boss->LastHitLocation();
	}

	if (Applied > 0)
	{
		const FVector SafeNormal = HitNormal.IsNearlyZero() ? FVector::UpVector : HitNormal.GetSafeNormal();
		Hunter.ClientStrike(Target, Where, SafeNormal, Applied, false, ECalAction::Blaze, true);
	}
	return Applied;
}

template <typename FnType>
void ForEachLivingMachine(UWorld& World, FnType&& Callback)
{
	for (TActorIterator<ACalyxTrainingDummy> It(&World); It; ++It)
	{
		if (!It->IsDown()) Callback(*It, It->GetActorLocation() + TrainingAutomaton::BodyCentre, TrainingAutomaton::BodyRadius);
	}
	for (TActorIterator<AScrapHound> It(&World); It; ++It)
	{
		if (!It->IsDead()) Callback(*It, It->TargetCenter(), FMath::Max(It->BodyRadiusCm(), 85.f));
	}
	for (TActorIterator<AReachMachine> It(&World); It; ++It)
	{
		if (!It->IsDead()) Callback(*It, It->TargetCenter(), It->BodyRadiusCm());
	}
	for (TActorIterator<ABellowBull> It(&World); It; ++It)
	{
		if (!It->IsDead()) Callback(*It, It->TargetCenter(), It->BodyRadiusCm());
	}
}

void SnapshotAllMachineEpochs(UWorld& World, TMap<FObjectKey, uint32>& OutEpochs)
{
	OutEpochs.Reset();
	for (TActorIterator<ACalyxTrainingDummy> It(&World); It; ++It) OutEpochs.Add(FObjectKey(*It), It->Epoch());
	for (TActorIterator<AScrapHound> It(&World); It; ++It) OutEpochs.Add(FObjectKey(*It), It->Epoch());
	for (TActorIterator<AReachMachine> It(&World); It; ++It) OutEpochs.Add(FObjectKey(*It), It->Epoch());
	for (TActorIterator<ABellowBull> It(&World); It; ++It) OutEpochs.Add(FObjectKey(*It), It->Epoch());
}

/**
 * Resolves a swept LOS contact against a specific machine.
 * Prefers SweepSolid (preserving real weakpoint/part colliders) when unobstructed by walls,
 * falling back to center-line TraceSolid if a sweep sphere grazed an adjacent wall corner.
 */
bool FindMachineSweptContact(
	const UWorld& World,
	const ACalyxCharacter& Hunter,
	const FVector& From,
	AActor* Machine,
	const FVector& BodyCenter,
	float SweepRadiusCm,
	FHitResult& OutHit)
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxRoleMoveSweep), false, &Hunter);
	if (SweepRadiusCm > KINDA_SMALL_NUMBER
		&& SweepSolid(World, OutHit, From, BodyCenter, SweepRadiusCm, Params)
		&& OutHit.GetActor() == Machine
		&& HasClearWallLOS(World, From, OutHit.ImpactPoint, &Hunter, Machine))
	{
		return true;
	}
	if (TraceSolid(World, OutHit, From, BodyCenter, Params) && OutHit.GetActor() == Machine)
	{
		return true;
	}
	return false;
}

// ---------------------------------------------------------------- Maul Melee Moves

void ResolveMeleeCone(
	ACalyxCharacter& Hunter,
	ECalAction Action,
	int32 Power,
	bool bEmpowered,
	float HitScale,
	float WeakScale,
	float ReachCm,
	float HalfAngleDeg)
{
	UWorld* World = Hunter.GetWorld();
	if (!World || Power <= 0 || ReachCm <= 0.f)
	{
		return;
	}

	const FRotator Aim = Hunter.GetControlRotation();
	const FVector Origin = Hunter.GetActorLocation();
	const FVector Chest = Origin + FVector(0.f, 0.f, 42.f);
	const FVector Forward2D = Aim.Vector().GetSafeNormal2D();
	const FVector SafeForward2D = Forward2D.IsNearlyZero() ? Hunter.GetActorForwardVector().GetSafeNormal2D() : Forward2D;

	TSet<FObjectKey> StruckActors;

	// 1. Check direct aimed line/sweep first so aiming at a crown, jaw, valve, or fan preserves exact part hit.
	{
		const FVector Sight = ComputeSightOrigin(Hunter, Aim);
		FVector AimDir;
		FVector AimEnd;
		FHitResult AimHit;
		TraceOrSweepAimedTarget(*World, Hunter, Chest, Sight, Aim, ReachCm + 40.f, CalyxRoleMoveRules::MeleeAimSweepRadiusCm, AimDir, AimEnd, AimHit);
		if (AActor* AimTarget = AimHit.GetActor(); IsCombatMachine(AimTarget) && IsMachineAlive(AimTarget))
		{
			const FVector TargetBody = MachineCenter(AimTarget);
			if (CalyxRoleMoveRules::IsWithinHorizontalCone(Chest, SafeForward2D, TargetBody, MachineRadius(AimTarget), ReachCm, HalfAngleDeg)
				&& CanTargetActor(Hunter, Origin, AimTarget, TargetBody))
			{
				const FContact Contact(AimHit);
				if (LandDirectContact(Hunter, Origin, Contact, Action, Power, bEmpowered, HitScale, WeakScale) > 0)
				{
					StruckActors.Add(FObjectKey(AimTarget));
				}
			}
		}
	}

	// 2. Sweep remaining living machines inside the cleave arc with real wall-safe LOS.
	ForEachLivingMachine(*World, [&](AActor* Machine, const FVector& Body, float Radius)
	{
		const FObjectKey Key(Machine);
		if (StruckActors.Contains(Key))
		{
			return;
		}
		if (!CalyxRoleMoveRules::IsWithinHorizontalCone(Chest, SafeForward2D, Body, Radius, ReachCm, HalfAngleDeg))
		{
			return;
		}
		if (!CanTargetActor(Hunter, Origin, Machine, Body))
		{
			return;
		}
		FHitResult Hit;
		if (!FindMachineSweptContact(*World, Hunter, Chest, Machine, Body, CalyxRoleMoveRules::MeleeBodySweepRadiusCm, Hit))
		{
			return;
		}
		const FContact Contact(Hit);
		if (LandDirectContact(Hunter, Origin, Contact, Action, Power, bEmpowered, HitScale, WeakScale) > 0)
		{
			StruckActors.Add(Key);
		}
	});
}

void ResolveSelfRadialAoE(
	ACalyxCharacter& Hunter,
	ECalAction Action,
	int32 Power,
	bool bEmpowered,
	float HitScale,
	float WeakScale,
	float RadiusCm,
	bool bAllowWeakpointParts)
{
	UWorld* World = Hunter.GetWorld();
	if (!World || Power <= 0 || RadiusCm <= 0.f)
	{
		return;
	}

	const FVector Origin = Hunter.GetActorLocation();
	const FVector Chest = Origin + FVector(0.f, 0.f, 48.f);
	TSet<FObjectKey> StruckActors;

	// For Breaker Leap (bAllowWeakpointParts=true), honor an aimed part hit directly in front first.
	if (bAllowWeakpointParts)
	{
		const FRotator Aim = Hunter.GetControlRotation();
		const FVector Sight = ComputeSightOrigin(Hunter, Aim);
		FVector AimDir;
		FVector AimEnd;
		FHitResult AimHit;
		TraceOrSweepAimedTarget(*World, Hunter, Chest, Sight, Aim, RadiusCm + 60.f, CalyxRoleMoveRules::MeleeAimSweepRadiusCm, AimDir, AimEnd, AimHit);
		if (AActor* AimTarget = AimHit.GetActor(); IsCombatMachine(AimTarget) && IsMachineAlive(AimTarget))
		{
			const FVector TargetBody = MachineCenter(AimTarget);
			if (CalyxRoleMoveRules::IsWithinCylinderArea(Origin, TargetBody, MachineRadius(AimTarget), RadiusCm, CalyxRoleMoveRules::MaxAreaDeltaZCm)
				&& CanTargetActor(Hunter, Origin, AimTarget, TargetBody))
			{
				const FContact Contact(AimHit);
				if (LandDirectContact(Hunter, Origin, Contact, Action, Power, bEmpowered, HitScale, WeakScale) > 0)
				{
					StruckActors.Add(FObjectKey(AimTarget));
				}
			}
		}
	}

	ForEachLivingMachine(*World, [&](AActor* Machine, const FVector& Body, float Radius)
	{
		const FObjectKey Key(Machine);
		if (StruckActors.Contains(Key))
		{
			return;
		}
		if (!CalyxRoleMoveRules::IsWithinCylinderArea(Origin, Body, Radius, RadiusCm, CalyxRoleMoveRules::MaxAreaDeltaZCm))
		{
			return;
		}
		if (!CanTargetActor(Hunter, Origin, Machine, Body))
		{
			return;
		}
		FHitResult Hit;
		const float SweepRad = bAllowWeakpointParts ? CalyxRoleMoveRules::MeleeBodySweepRadiusCm : 0.f;
		if (!FindMachineSweptContact(*World, Hunter, Chest, Machine, Body, SweepRad, Hit))
		{
			return;
		}
		FContact Contact(Hit);
		if (!bAllowWeakpointParts)
		{
			Contact.bWeak = false;
			Contact.Part = INDEX_NONE;
		}
		if (LandDirectContact(Hunter, Origin, Contact, Action, Power, bEmpowered, HitScale, WeakScale) > 0)
		{
			StruckActors.Add(Key);
		}
	});
}

// ---------------------------------------------------------------- Ranged Bolts, Area Impacts & Blaze Pool

void ResolveRangedBolt(
	ACalyxCharacter& Hunter,
	ECalAction Action,
	int32 Damage,
	float HitScale,
	float WeakScale,
	float MaxRangeCm,
	float SpeedCmPerSec,
	float SweepRadiusCm)
{
	UWorld* World = Hunter.GetWorld();
	if (!World || Damage <= 0 || SpeedCmPerSec <= 0.f)
	{
		return;
	}

	const FRotator Aim = Hunter.GetControlRotation();
	const FVector Origin = Hunter.GetActorLocation();
	const FVector Chest = Origin + FVector(0.f, 0.f, 42.f);
	const FVector Sight = ComputeSightOrigin(Hunter, Aim);

	FVector Direction;
	FVector End;
	FHitResult Hit;
	TraceOrSweepAimedTarget(*World, Hunter, Chest, Sight, Aim, MaxRangeCm, SweepRadiusCm, Direction, End, Hit);

	const float Distance = FVector::Distance(Chest, End);
	const FVector Start = Chest + Direction * FMath::Min(52.f, Distance * 0.3f);
	const float Flight = CalyxRoleMoveRules::ComputeFlightSeconds(Distance, SpeedCmPerSec);
	Hunter.MulticastArrow(Start, End, Flight, Action);

	const FContact Contact(Hit);
	if (!Contact.Actor.IsValid() || !CanTargetActor(Hunter, Origin, Contact.Actor.Get(), MachineCenter(Contact.Actor.Get())))
	{
		return;
	}

	FTimerHandle Arrival;
	Hunter.GetWorldTimerManager().SetTimer(Arrival, FTimerDelegate::CreateWeakLambda(&Hunter,
		[Contact, By = &Hunter, Action, Damage, HitScale, WeakScale, CastEpoch = Hunter.CombatEpoch]()
		{
			if (CastEpoch != By->CombatEpoch || !IsValidAttacker(*By))
			{
				return;
			}
			LandDirectContact(*By, By->GetActorLocation(), Contact, Action, Damage, false, HitScale, WeakScale);
		}), Flight, false);
}

void DetonateAreaAtPoint(
	ACalyxCharacter& Hunter,
	const FVector& ImpactPoint,
	const FVector& ImpactNormal,
	const FContact& DirectContact,
	ECalAction Action,
	int32 Damage,
	float RadiusCm,
	float MaxCastRangeCm,
	float HitScale,
	float WeakScale)
{
	UWorld* World = Hunter.GetWorld();
	if (!World || Damage <= 0 || RadiusCm <= 0.f || !IsValidAttacker(Hunter))
	{
		return;
	}
	if (!CalyxRoleMoveRules::IsAreaCenterSafeForCaster(Hunter.GetActorLocation(), ImpactPoint, MaxCastRangeCm))
	{
		return;
	}

	const FVector LosOrigin = ImpactPoint + (ImpactNormal.IsNearlyZero() ? FVector::UpVector : ImpactNormal.GetSafeNormal()) * 28.f;
	TSet<FObjectKey> StruckActors;

	// 1. Honor direct hit (preserving weakpoint/fuel canister/valve part) if still valid, same epoch, and near detonation.
	if (AActor* DirectTarget = DirectContact.Actor.Get(); IsCombatMachine(DirectTarget) && IsMachineAlive(DirectTarget))
	{
		const FVector Body = MachineCenter(DirectTarget);
		const float BodyRadius = MachineRadius(DirectTarget);
		if (MachineEpoch(DirectTarget) == DirectContact.Epoch
			&& CalyxRoleMoveRules::IsWithinCylinderArea(ImpactPoint, Body, BodyRadius, RadiusCm + 120.f, CalyxRoleMoveRules::MaxAreaDeltaZCm)
			&& CanTargetActor(Hunter, ImpactPoint, DirectTarget, Body))
		{
			if (LandDirectContact(Hunter, ImpactPoint, DirectContact, Action, Damage, false, HitScale, WeakScale) > 0)
			{
				StruckActors.Add(FObjectKey(DirectTarget));
			}
		}
	}

	// 2. Hit remaining living machines within the blast radius with unobstructed wall LOS.
	ForEachLivingMachine(*World, [&](AActor* Machine, const FVector& Body, float Radius)
	{
		const FObjectKey Key(Machine);
		if (StruckActors.Contains(Key))
		{
			return;
		}
		if (!CalyxRoleMoveRules::IsWithinCylinderArea(ImpactPoint, Body, Radius, RadiusCm, CalyxRoleMoveRules::MaxAreaDeltaZCm))
		{
			return;
		}
		if (!CanTargetActor(Hunter, ImpactPoint, Machine, Body))
		{
			return;
		}
		FHitResult SplashHit;
		if (!HasClearWallLOS(*World, LosOrigin, Body, &Hunter, Machine, {}, &SplashHit))
		{
			return;
		}
		FContact Contact = (SplashHit.GetActor() == Machine)
			? FContact(SplashHit)
			: MakeBodyContact(Machine, Body, (LosOrigin - Body).GetSafeNormal());
		Contact.bWeak = false;
		Contact.Part = INDEX_NONE;
		if (LandDirectContact(Hunter, ImpactPoint, Contact, Action, Damage, false, HitScale, WeakScale) > 0)
		{
			StruckActors.Add(Key);
		}
	});
}

struct FBlazePoolState
{
	FTimerHandle Handle;
	FVector PoolCenter = FVector::ZeroVector;
	FVector PoolNormal = FVector::UpVector;
	CalyxRoleMoveRules::FBlazePoolSpec Spec;
	int32 ScaledTickDamage = 0;
	int32 RemainingTicks = 0;
	TMap<FObjectKey, uint32> EpochByActor;
};

void DeployBlazePool(
	ACalyxCharacter& Hunter,
	const FVector& PoolCenter,
	const FVector& PoolNormal,
	const CalyxRoleMoveRules::FBlazePoolSpec& Spec,
	float HitScale)
{
	UWorld* World = Hunter.GetWorld();
	if (!World || Spec.TickCount <= 0 || Spec.TickDamage <= 0 || !IsValidAttacker(Hunter))
	{
		return;
	}
	if (!CalyxRoleMoveRules::IsAreaCenterSafeForCaster(Hunter.GetActorLocation(), PoolCenter, Spec.MaxCastRangeCm))
	{
		return;
	}

	const TSharedRef<FBlazePoolState> State = MakeShared<FBlazePoolState>();
	State->PoolCenter = ProjectPoolToFloor(*World, Hunter, PoolCenter);
	State->PoolNormal = PoolNormal.IsNearlyZero() ? FVector::UpVector : PoolNormal.GetSafeNormal();
	State->Spec = Spec;
	State->ScaledTickDamage = CalyxCombatStats::ScaleDirectDamage(Spec.TickDamage, HitScale);
	State->RemainingTicks = Spec.TickCount;
	SnapshotAllMachineEpochs(*World, State->EpochByActor);

	if (State->ScaledTickDamage <= 0)
	{
		return;
	}

	uint8 Lit = 0;
	if (Hunter.Combat)
	{
		Lit = Hunter.FireField.Ignite(State->PoolCenter, Spec.RadiusCm, Spec.IntervalSec * Spec.TickCount, Hunter.Combat->GetClockTime());
		Hunter.ForceNetUpdate();
	}
	Hunter.GetWorldTimerManager().SetTimer(State->Handle, FTimerDelegate::CreateWeakLambda(&Hunter,
		[By = &Hunter, State, Lit, CastEpoch = Hunter.CombatEpoch]()
		{
			UWorld* CurWorld = By->GetWorld();
			auto StopPool = [&]()
			{
				if (CurWorld)
				{
					CurWorld->GetTimerManager().ClearTimer(State->Handle);
				}
				if (By->Combat && By->FireField.PutOut(Lit, By->Combat->GetClockTime())) By->ForceNetUpdate();
			};

			if (!CurWorld || CastEpoch != By->CombatEpoch || By->FireField.Serial != Lit || State->RemainingTicks <= 0 || !IsValidAttacker(*By))
			{
				StopPool();
				return;
			}
			// Cancel pool if caster left the combat zone or retreated into the safe Foundry alcove.
			if (!CalyxRoleMoveRules::IsAreaCenterSafeForCaster(
				By->GetActorLocation(),
				State->PoolCenter,
				State->Spec.MaxCastRangeCm + 1600.f))
			{
				StopPool();
				return;
			}

			State->RemainingTicks -= 1;
			const FVector LosOrigin = State->PoolCenter + State->PoolNormal * 28.f;

			ForEachLivingMachine(*CurWorld, [&](AActor* Machine, const FVector& Body, float Radius)
			{
				if (!CalyxRoleMoveRules::IsWithinCylinderArea(
					State->PoolCenter,
					Body,
					Radius,
					State->Spec.RadiusCm,
					CalyxRoleMoveRules::MaxPoolDeltaZCm))
				{
					return;
				}
				if (!CanTargetActor(*By, State->PoolCenter, Machine, Body))
				{
					return;
				}

				const FObjectKey Key(Machine);
				const uint32 CurEpoch = MachineEpoch(Machine);
				const uint32* Seen = State->EpochByActor.Find(Key);
				if (!CalyxRoleMoveRules::IsEpochAllowedForPool(CurEpoch, Seen != nullptr, Seen ? *Seen : 0u))
				{
					return;
				}
				if (!Seen)
				{
					State->EpochByActor.Add(Key, CurEpoch);
				}

				FHitResult LosHit;
				if (!HasClearWallLOS(*CurWorld, LosOrigin, Body, By, Machine, {}, &LosHit))
				{
					return;
				}
				const FVector HitAt = (LosHit.GetActor() == Machine && !LosHit.ImpactPoint.IsNearlyZero()) ? LosHit.ImpactPoint : Body;
				const FVector HitNorm = (LosHit.GetActor() == Machine && !LosHit.ImpactNormal.IsNearlyZero()) ? LosHit.ImpactNormal : State->PoolNormal;
				LandBlazePoolTick(*By, State->PoolCenter, Machine, CurEpoch, HitAt, HitNorm, State->ScaledTickDamage);
			});

			if (State->RemainingTicks <= 0)
			{
				StopPool();
			}
		}), Spec.IntervalSec, true);
}

void ResolveAreaProjectile(
	ACalyxCharacter& Hunter,
	ECalAction Action,
	int32 Damage,
	float RadiusCm,
	float MaxRangeCm,
	float SpeedCmPerSec,
	float SweepRadiusCm,
	float HitScale,
	float WeakScale,
	bool bDeployBlazePool,
	const CalyxRoleMoveRules::FBlazePoolSpec* BlazeSpec = nullptr)
{
	UWorld* World = Hunter.GetWorld();
	if (!World || Damage <= 0 || RadiusCm <= 0.f)
	{
		return;
	}

	const FRotator Aim = Hunter.GetControlRotation();
	const FVector Origin = Hunter.GetActorLocation();
	const FVector Chest = Origin + FVector(0.f, 0.f, 42.f);
	const FVector Sight = ComputeSightOrigin(Hunter, Aim);

	FVector Direction;
	FVector End;
	FHitResult Hit;
	TraceOrSweepAimedTarget(*World, Hunter, Chest, Sight, Aim, MaxRangeCm, SweepRadiusCm, Direction, End, Hit);

	const bool bHitAnything = Hit.bBlockingHit;
	const FContact DirectContact(Hit);
	FVector ImpactPoint = End;
	FVector ImpactNormal = bHitAnything && !Hit.ImpactNormal.IsNearlyZero() ? Hit.ImpactNormal : FVector::UpVector;

	if (AActor* StruckMachine = DirectContact.Actor.Get(); IsCombatMachine(StruckMachine) && Action == ECalAction::Nova)
	{
		// Cryo Nova wraps cleanly around the targeted machine.
		ImpactPoint = MachineCenter(StruckMachine);
	}
	else if (!bHitAnything)
	{
		ImpactPoint = GroundPointIfAirborne(*World, Hunter, End, false);
		ImpactNormal = FVector::UpVector;
	}

	if (!CalyxRoleMoveRules::IsAreaCenterSafeForCaster(Origin, ImpactPoint, MaxRangeCm))
	{
		return;
	}

	const float Distance = FVector::Distance(Chest, ImpactPoint);
	const FVector Start = Chest + Direction * FMath::Min(52.f, Distance * 0.3f);

	if (SpeedCmPerSec <= 1.f)
	{
		// Instant targeted area detonation (e.g. Cryo Nova).
		Hunter.MulticastArrow(Start, ImpactPoint, 0.06f, Action);
		DetonateAreaAtPoint(Hunter, ImpactPoint, ImpactNormal, DirectContact, Action, Damage, RadiusCm, MaxRangeCm, HitScale, WeakScale);
		return;
	}

	const float Flight = CalyxRoleMoveRules::ComputeFlightSeconds(Distance, SpeedCmPerSec);
	Hunter.MulticastArrow(Start, ImpactPoint, Flight, Action);

	const CalyxRoleMoveRules::FBlazePoolSpec PoolSpecCopy = BlazeSpec ? *BlazeSpec : CalyxRoleMoveRules::FBlazePoolSpec{};
	FTimerHandle Arrival;
	Hunter.GetWorldTimerManager().SetTimer(Arrival, FTimerDelegate::CreateWeakLambda(&Hunter,
		[By = &Hunter, ImpactPoint, ImpactNormal, DirectContact, Action, Damage, RadiusCm, MaxRangeCm, HitScale, WeakScale, bDeployBlazePool, PoolSpecCopy, CastEpoch = Hunter.CombatEpoch]()
		{
			if (CastEpoch != By->CombatEpoch || !IsValidAttacker(*By))
			{
				return;
			}
			DetonateAreaAtPoint(*By, ImpactPoint, ImpactNormal, DirectContact, Action, Damage, RadiusCm, MaxRangeCm, HitScale, WeakScale);
			if (bDeployBlazePool)
			{
				DeployBlazePool(*By, ImpactPoint, ImpactNormal, PoolSpecCopy, HitScale);
			}
		}), Flight, false);
}

// ---------------------------------------------------------------- Overload Beam (One Swept Piercing Pulse per Callback)

void ResolveOverloadBeam(
	ACalyxCharacter& Hunter,
	const FCalMove& Move,
	int32 Damage,
	float HitScale,
	float WeakScale)
{
	UWorld* World = Hunter.GetWorld();
	if (!World || Damage <= 0)
	{
		return;
	}

	const CalyxRoleMoveRules::FBeamSpec Spec = CalyxRoleMoveRules::ComputeBeamSpec(Move, CalyxWeapons::Pulse().Beam);
	const FRotator Aim = Hunter.GetControlRotation();
	const FVector Origin = Hunter.GetActorLocation();
	const FVector Chest = Origin + FVector(0.f, 0.f, 42.f);
	const FVector Sight = ComputeSightOrigin(Hunter, Aim);

	// 1. Resolve aim direction from shoulder sightline.
	FCollisionQueryParams AimParams(SCENE_QUERY_STAT(CalyxBeamAim), false, &Hunter);
	const FVector Forward = Aim.Vector().GetSafeNormal();
	const FVector SafeForward = Forward.IsNearlyZero() ? Hunter.GetActorForwardVector() : Forward;
	FHitResult Focus;
	FVector Mark = Sight + SafeForward * Spec.RangeCm;
	if (TraceSolid(*World, Focus, Sight, Mark, AimParams))
	{
		Mark = Focus.ImpactPoint;
	}
	FVector Dir = (Mark - Chest).GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		Dir = SafeForward;
	}

	// 2. Find solid wall/terrain termination point while piercing machines.
	FVector BeamEnd = Chest + Dir * Spec.RangeCm;
	{
		FCollisionQueryParams WallParams(SCENE_QUERY_STAT(CalyxBeamWall), false, &Hunter);
		FHitResult WallHit;
		for (int32 Step = 0; Step < Spec.MaxPiercedTargets + 4; ++Step)
		{
			if (!TraceSolid(*World, WallHit, Chest, BeamEnd, WallParams))
			{
				break;
			}
			AActor* HitActor = WallHit.GetActor();
			if (IsCombatMachine(HitActor))
			{
				WallParams.AddIgnoredActor(HitActor);
				continue;
			}
			BeamEnd = WallHit.ImpactPoint;
			break;
		}
	}

	const float BeamLength = FVector::Distance(Chest, BeamEnd);
	const FVector BeamStart = Chest + Dir * FMath::Min(38.f, BeamLength * 0.25f);
	Hunter.MulticastArrow(BeamStart, BeamEnd, 0.08f, ECalAction::Beam);

	if (BeamLength <= 10.f)
	{
		return;
	}

	// 3. Iteratively sweep beam corridor, hitting each living machine at most once per active callback.
	FCollisionQueryParams SweepParams(SCENE_QUERY_STAT(CalyxBeamSweep), false, &Hunter);
	TArray<const AActor*, TInlineAllocator<16>> PiercedActors;
	TSet<FObjectKey> HitSet;

	for (int32 Step = 0; Step < Spec.MaxPiercedTargets; ++Step)
	{
		FHitResult SweepHit;
		if (!SweepSolid(*World, SweepHit, BeamStart, BeamEnd, Spec.SweepRadiusCm, SweepParams))
		{
			break;
		}
		AActor* HitActor = SweepHit.GetActor();
		if (!HitActor)
		{
			break;
		}
		if (!IsCombatMachine(HitActor))
		{
			// Beam corridor hit a solid wall/pillar; stop piercing past it.
			break;
		}

		SweepParams.AddIgnoredActor(HitActor);
		const FObjectKey Key(HitActor);
		if (HitSet.Contains(Key) || !IsMachineAlive(HitActor))
		{
			continue;
		}
		if (!CanTargetActor(Hunter, Origin, HitActor, MachineCenter(HitActor)))
		{
			continue;
		}
		if (!HasClearWallLOS(*World, Chest, SweepHit.ImpactPoint, &Hunter, HitActor, PiercedActors))
		{
			continue;
		}

		// Refine with exact centerline trace against this machine so weakpoint hits under reticle stay crisp.
		FHitResult BestHit = SweepHit;
		{
			FCollisionQueryParams CenterParams(SCENE_QUERY_STAT(CalyxBeamPart), false, &Hunter);
			for (const AActor* Prior : PiercedActors)
			{
				CenterParams.AddIgnoredActor(Prior);
			}
			FHitResult CenterHit;
			if (TraceSolid(*World, CenterHit, Chest, BeamEnd, CenterParams) && CenterHit.GetActor() == HitActor)
			{
				BestHit = CenterHit;
			}
		}

		HitSet.Add(Key);
		PiercedActors.Add(HitActor);

		const FContact Contact(BestHit);
		LandDirectContact(Hunter, Origin, Contact, ECalAction::Beam, Damage, false, HitScale, WeakScale);
	}
}

// ---------------------------------------------------------------- Mender Hunter's Mark (Zero Free Damage)

void ResolveHuntersMark(ACalyxCharacter& Hunter, const FCalMove& Move)
{
	UWorld* World = Hunter.GetWorld();
	if (!World)
	{
		return;
	}

	const float RawRange = CalyxWeapons::Mender().Mark.RangeCm > 0.f
		? CalyxWeapons::Mender().Mark.RangeCm
		: (Move.ReachCm > 0.f ? Move.ReachCm : CalyxRoleMoveRules::DefaultMarkRangeCm);
	const float MaxRangeCm = FMath::Clamp(RawRange, 400.f, 6000.f);

	const FRotator Aim = Hunter.GetControlRotation();
	const FVector Origin = Hunter.GetActorLocation();
	const FVector Chest = Origin + FVector(0.f, 0.f, 42.f);
	const FVector Sight = ComputeSightOrigin(Hunter, Aim);

	FVector Direction;
	FVector End;
	FHitResult Hit;
	TraceOrSweepAimedTarget(*World, Hunter, Chest, Sight, Aim, MaxRangeCm, CalyxRoleMoveRules::MarkSweepRadiusCm, Direction, End, Hit);

	AActor* Target = Hit.GetActor();
	if (!IsCombatMachine(Target) || !IsMachineAlive(Target))
	{
		return;
	}
	if (!CanTargetActor(Hunter, Origin, Target, MachineCenter(Target)))
	{
		return;
	}

	// Strictly ServerMark only: zero damage, no ClientStrike damage receipt, no fake score.
	bool bMarked = false;
	if (AScrapHound* Hound = Cast<AScrapHound>(Target))
	{
		bMarked = Hound->ServerMark(&Hunter);
	}
	else if (AReachMachine* Animal = Cast<AReachMachine>(Target))
	{
		bMarked = Animal->ServerMark(&Hunter);
	}
	else if (ABellowBull* Boss = Cast<ABellowBull>(Target))
	{
		bMarked = Boss->ServerMark(&Hunter);
	}

	if (bMarked)
	{
		const float Dist = FVector::Distance(Chest, End);
		const FVector Start = Chest + Direction * FMath::Min(52.f, Dist * 0.3f);
		Hunter.MulticastArrow(Start, End, 0.06f, ECalAction::Mark);
	}
}
} // namespace Detail

/**
 * Authoritative world resolution for the 14 Part 8 offensive and mark actions
 * (Shock-Maul, Pulse Staff, and Mender's Staff offensive/mark actions).
 * Invoked by ACalyxCharacter::ServerResolveMove on active frames / channel callbacks.
 */
void Resolve(ACalyxCharacter& Hunter, ECalAction Action, float DrawAlpha, bool bEmpowered)
{
	if (!Detail::IsValidAttacker(Hunter) || !CalyxWeapons::IsValid(Action) || !CalyxRoleMoveRules::IsMoveOwnerAction(Action))
	{
		return;
	}

	if (Action == ECalAction::Overdrive)
	{
		// Timed buff is owned and replicated by UCalyxCombatComponent; no direct world damage.
		return;
	}

	const FCalMove& Move = CalyxWeapons::Get(Action);
	const ECalyxWeapon WeaponKind = CalyxWeapons::WeaponFor(Action);
	const FCalGearStats GearStats = CalyxCombatStats::StatsFor(&Hunter, WeaponKind);
	const float ChargeAlpha = CalyxRoleMoveRules::SanitizeChargeAlpha(DrawAlpha);
	const bool bOverdrive = CalyxRoleMoveRules::IsMaulOffensiveAction(Action)
		&& (bEmpowered || (Hunter.Combat && Hunter.Combat->IsOverdriveActive()));
	const int32 OverdriveBonus = CalyxWeapons::Maul().Overdrive.BonusShockDamage;

	switch (Action)
	{
	// ---- Shock-Maul (Melee Bruiser DPS) ----
	case ECalAction::MaulSwing:
	{
		const int32 Raw = CalyxRoleMoveRules::ApplyOverdriveBonus(Move.Damage, bOverdrive, OverdriveBonus);
		const int32 Power = CalyxCombatStats::ScaleDirectDamage(Raw, GearStats.HitScale);
		const float Reach = Move.ReachCm > 0.f ? Move.ReachCm : 310.f;
		const float HalfAngle = Move.HalfAngleDeg > 0.f ? Move.HalfAngleDeg : 54.4f;
		Detail::ResolveMeleeCone(Hunter, Action, Power, bOverdrive, GearStats.HitScale, GearStats.WeakScale, Reach, HalfAngle);
		break;
	}
	case ECalAction::MaulSmash:
	{
		const int32 ChargedBase = CalyxWeapons::EvalMaulSmashDamage(ChargeAlpha);
		const int32 Raw = CalyxRoleMoveRules::ApplyOverdriveBonus(
			ChargedBase > 0 ? ChargedBase : CalyxRoleMoveRules::EvalChargedDamage(Move.Damage, ChargeAlpha),
			bOverdrive,
			OverdriveBonus);
		const int32 Power = CalyxCombatStats::ScaleDirectDamage(Raw, GearStats.HitScale);
		const float Reach = Move.ReachCm > 0.f ? Move.ReachCm : 340.f;
		const float HalfAngle = Move.HalfAngleDeg > 0.f ? Move.HalfAngleDeg : 48.7f;
		Detail::ResolveMeleeCone(Hunter, Action, Power, bOverdrive, GearStats.HitScale, GearStats.WeakScale, Reach, HalfAngle);
		break;
	}
	case ECalAction::Cleave:
	{
		const int32 Raw = CalyxRoleMoveRules::ApplyOverdriveBonus(Move.Damage, bOverdrive, OverdriveBonus);
		const int32 Power = CalyxCombatStats::ScaleDirectDamage(Raw, GearStats.HitScale);
		const float Reach = Move.ReachCm > 0.f ? Move.ReachCm : 380.f;
		const float HalfAngle = Move.HalfAngleDeg > 0.f ? Move.HalfAngleDeg : 71.6f;
		Detail::ResolveMeleeCone(Hunter, Action, Power, bOverdrive, GearStats.HitScale, GearStats.WeakScale, Reach, HalfAngle);
		break;
	}
	case ECalAction::Whirlwind:
	{
		// One spinning 360-degree pulse per active callback emitted by UCalyxCombatComponent.
		const int32 TickBase = CalyxWeapons::Maul().Whirlwind.TickDamage > 0 ? CalyxWeapons::Maul().Whirlwind.TickDamage : Move.Damage;
		const int32 Raw = CalyxRoleMoveRules::ApplyOverdriveBonus(TickBase, bOverdrive, OverdriveBonus);
		const int32 Power = CalyxCombatStats::ScaleDirectDamage(Raw, GearStats.HitScale);
		const float Radius = Move.RadiusCm > 0.f ? Move.RadiusCm : 420.f;
		Detail::ResolveSelfRadialAoE(Hunter, Action, Power, bOverdrive, GearStats.HitScale, GearStats.WeakScale, Radius, false);
		break;
	}
	case ECalAction::Leap:
	{
		// Landing impact AoE after Breaker Leap root-motion burst; preserves part checks for tear bonus.
		const int32 Raw = CalyxRoleMoveRules::ApplyOverdriveBonus(Move.Damage, bOverdrive, OverdriveBonus);
		const int32 Power = CalyxCombatStats::ScaleDirectDamage(Raw, GearStats.HitScale);
		const float Radius = CalyxWeapons::Maul().Leap.ImpactRadiusCm > 0.f
			? CalyxWeapons::Maul().Leap.ImpactRadiusCm
			: (Move.RadiusCm > 0.f ? Move.RadiusCm : 360.f);
		Detail::ResolveSelfRadialAoE(Hunter, Action, Power, bOverdrive, GearStats.HitScale, GearStats.WeakScale, Radius, true);
		break;
	}

	// ---- Pulse Staff (Control & AoE DPS) ----
	case ECalAction::PulseBolt:
	{
		const int32 Damage = CalyxCombatStats::ScaleDirectDamage(Move.Damage, GearStats.HitScale);
		const float Range = Move.ReachCm > 0.f ? Move.ReachCm : CalyxRoleMoveRules::DefaultRangedBoltRangeCm;
		const float Speed = Move.SpeedCmPerSec > 0.f ? Move.SpeedCmPerSec : 3400.f;
		Detail::ResolveRangedBolt(Hunter, Action, Damage, GearStats.HitScale, GearStats.WeakScale, Range, Speed, CalyxRoleMoveRules::BoltSweepRadiusCm);
		break;
	}
	case ECalAction::PulseLob:
	{
		const int32 BaseDamage = CalyxWeapons::EvalPulseLobDamage(ChargeAlpha);
		const int32 Damage = CalyxCombatStats::ScaleDirectDamage(
			BaseDamage > 0 ? BaseDamage : CalyxRoleMoveRules::EvalChargedDamage(Move.Damage, ChargeAlpha),
			GearStats.HitScale);
		const float Speed = CalyxWeapons::EvalPulseLobSpeedCmPerSec(ChargeAlpha);
		const float Radius = CalyxWeapons::EvalPulseLobRadiusCm(ChargeAlpha);
		const float Range = Move.ReachCm > 0.f ? Move.ReachCm : CalyxRoleMoveRules::DefaultLobRangeCm;
		Detail::ResolveAreaProjectile(
			Hunter,
			Action,
			Damage,
			Radius > 0.f ? Radius : (Move.RadiusCm > 0.f ? Move.RadiusCm : 320.f),
			Range,
			Speed > 0.f ? Speed : (Move.SpeedCmPerSec > 0.f ? Move.SpeedCmPerSec : 2400.f),
			CalyxRoleMoveRules::BoltSweepRadiusCm,
			GearStats.HitScale,
			GearStats.WeakScale,
			false);
		break;
	}
	case ECalAction::Blaze:
	{
		const CalyxRoleMoveRules::FBlazePoolSpec PoolSpec = CalyxRoleMoveRules::ComputeBlazePoolSpec(Move, CalyxWeapons::Pulse().Blaze);
		const int32 InitialDamage = CalyxCombatStats::ScaleDirectDamage(Move.Damage, GearStats.HitScale);
		Detail::ResolveAreaProjectile(
			Hunter,
			Action,
			InitialDamage,
			PoolSpec.RadiusCm,
			PoolSpec.MaxCastRangeCm,
			PoolSpec.SpeedCmPerSec,
			CalyxRoleMoveRules::BoltSweepRadiusCm,
			GearStats.HitScale,
			GearStats.WeakScale,
			true,
			&PoolSpec);
		break;
	}
	case ECalAction::Tether:
	{
		const int32 Damage = CalyxCombatStats::ScaleDirectDamage(Move.Damage, GearStats.HitScale);
		const float Range = Move.ReachCm > 0.f ? Move.ReachCm : CalyxRoleMoveRules::DefaultLobRangeCm;
		const float Speed = Move.SpeedCmPerSec > 0.f ? Move.SpeedCmPerSec : 3400.f;
		const float Radius = Move.RadiusCm > 0.f ? Move.RadiusCm : 350.f;
		Detail::ResolveAreaProjectile(
			Hunter,
			Action,
			Damage,
			Radius,
			Range,
			Speed,
			CalyxRoleMoveRules::TetherSweepRadiusCm,
			GearStats.HitScale,
			GearStats.WeakScale,
			false);
		break;
	}
	case ECalAction::Nova:
	{
		const int32 Damage = CalyxCombatStats::ScaleDirectDamage(Move.Damage, GearStats.HitScale);
		const float Range = Move.ReachCm > 0.f ? Move.ReachCm : CalyxRoleMoveRules::DefaultNovaRangeCm;
		const float Radius = Move.RadiusCm > 0.f ? Move.RadiusCm : 450.f;
		Detail::ResolveAreaProjectile(
			Hunter,
			Action,
			Damage,
			Radius,
			Range,
			Move.SpeedCmPerSec, // 0 in Weapons.json -> instant frost burst at aimed target/point.
			CalyxRoleMoveRules::BoltSweepRadiusCm,
			GearStats.HitScale,
			GearStats.WeakScale,
			false);
		break;
	}
	case ECalAction::Beam:
	{
		// One swept piercing beam pulse per active callback emitted by UCalyxCombatComponent.
		const int32 TickBase = CalyxWeapons::Pulse().Beam.TickDamage > 0 ? CalyxWeapons::Pulse().Beam.TickDamage : Move.Damage;
		const int32 Damage = CalyxCombatStats::ScaleDirectDamage(TickBase, GearStats.HitScale);
		Detail::ResolveOverloadBeam(Hunter, Move, Damage, GearStats.HitScale, GearStats.WeakScale);
		break;
	}

	// ---- Mender's Staff Offensive / Mark Actions ----
	case ECalAction::MenderBolt:
	{
		const int32 Damage = CalyxCombatStats::ScaleDirectDamage(Move.Damage, GearStats.HitScale);
		const float Range = Move.ReachCm > 0.f ? Move.ReachCm : CalyxRoleMoveRules::DefaultMenderRangeCm;
		const float Speed = Move.SpeedCmPerSec > 0.f ? Move.SpeedCmPerSec : 3200.f;
		Detail::ResolveRangedBolt(Hunter, Action, Damage, GearStats.HitScale, GearStats.WeakScale, Range, Speed, CalyxRoleMoveRules::BoltSweepRadiusCm);
		break;
	}
	case ECalAction::Mark:
	{
		Detail::ResolveHuntersMark(Hunter, Move);
		break;
	}

	default:
		break;
	}
}
} // namespace CalyxRoleMoves
