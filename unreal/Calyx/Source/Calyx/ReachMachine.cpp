#include "ReachMachine.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxCombatStats.h"
#include "CalyxFitting.h"
#include "CalyxJobWorld.h"
#include "CalyxMachineLevels.h"
#include "CalyxRescue.h"
#include "CalyxSocial.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
#include "ScrapHound.h"
#include "WestReach.h"
#include "CollisionQueryParams.h"
#include "Components/SceneComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"

namespace
{
	// Authority-side registry of active ReachMachines (avoids per-frame global TActorIterator scans).
	TArray<TWeakObjectPtr<AReachMachine>> GAuthorityMachines;

	// Re-entrancy guard preventing fuel explosions from recursing or chaining in the same stack frame.
	bool GResolvingFuelExplosion = false;

	struct FFuelExplosionGuard
	{
		bool bEntered = false;
		FFuelExplosionGuard()
		{
			if (!GResolvingFuelExplosion)
			{
				GResolvingFuelExplosion = true;
				bEntered = true;
			}
		}
		~FFuelExplosionGuard()
		{
			if (bEntered)
			{
				GResolvingFuelExplosion = false;
			}
		}
	};

	// Tuning constants complementing CalyxMachineData tables (cm, seconds, multipliers).
	namespace MachineTune
	{
		constexpr float PerceptionIntervalSec = 0.22f;
		constexpr float ScalingIntervalSec = 0.50f;
		constexpr float HurtFlinchSec = 0.26f;

		constexpr float FanearAlertDurationSec = 1.15f;
		constexpr float FanearQuietIntrudeCm = 420.f;
		constexpr float FanearFollowupMaxDistCm = 560.f;
		constexpr float FanearLungeStandoffCm = 110.f;

		constexpr float SowerAlertDurationSec = 0.45f;
		constexpr float SowerScatterDurationSec = 3.60f;
		constexpr float SowerScatterSpeedScale = 0.78f;
		constexpr float SowerQuietIntrudeCm = 340.f;
		constexpr float SowerCornerChargeCm = 270.f;
		constexpr float SowerHerdNotifyRadiusCm = 950.f;
		constexpr float SowerHerdCohesionRadiusCm = 1400.f;
		constexpr float SowerHerdSpacingCm = 280.f;
		constexpr float SowerFuelRuptureStaggerSec = 1.20f;

		constexpr float TearPartDamageMultiplier = 2.0f;
		constexpr float TauntThreatBonus = 120.f;
		constexpr float MinNoiseSpeedCmPerSec = 390.f;
		constexpr float MaxVerticalAttackDeltaUpCm = 210.f;
		constexpr float MaxVerticalAttackDeltaDownCm = 125.f;
		constexpr float MaxLootClaimDeltaZCm = 240.f;
	}

	ECalMachine SanitizeReachKind(ECalMachine InKind)
	{
		if (InKind == ECalMachine::Fanear || InKind == ECalMachine::Sower)
		{
			return InKind;
		}
		UE_LOG(LogCalyx, Warning, TEXT("AReachMachine::Configure: unsupported ECalMachine (%u); defaulting to Fanear"), static_cast<uint32>(InKind));
		return ECalMachine::Fanear;
	}

	uint32 HashLocationSalt(const FVector& Loc)
	{
		const uint32 HX = static_cast<uint32>(FMath::FloorToInt(Loc.X * 0.1f)) * 73856093u;
		const uint32 HY = static_cast<uint32>(FMath::FloorToInt(Loc.Y * 0.1f)) * 19349663u;
		const uint32 Combined = HX ^ HY ^ 0x9E3779B9u;
		return Combined != 0u ? Combined : 1u;
	}

	float DeterministicUnit(uint32 Salt, uint32 Step)
	{
		uint32 H = Salt * 374761393u + Step * 668265263u + 1274126177u;
		H = (H ^ (H >> 13)) * 1274126177u;
		H ^= H >> 16;
		return static_cast<float>(H & 0xFFFFFFu) / 16777216.f;
	}

	int32 ScalePoolPreservingDamage(int32 OldHp, int32 OldMax, int32 NewMax)
	{
		if (NewMax <= 0)
		{
			return 0;
		}
		if (OldMax <= 0 || OldHp >= OldMax)
		{
			return NewMax;
		}
		const int32 OldDamage = FMath::Max(0, OldMax - OldHp);
		const int32 ProportionalDamage = FMath::FloorToInt(
			static_cast<double>(OldDamage) * static_cast<double>(NewMax) / static_cast<double>(OldMax));
		const int32 PreservedDamage = FMath::Max(OldDamage, ProportionalDamage);
		return FMath::Clamp(NewMax - PreservedDamage, 1, NewMax);
	}

	void PruneAuthorityRegistry()
	{
		for (int32 Idx = GAuthorityMachines.Num() - 1; Idx >= 0; --Idx)
		{
			if (!GAuthorityMachines[Idx].IsValid())
			{
				GAuthorityMachines.RemoveAtSwap(Idx, 1, EAllowShrinking::No);
			}
		}
	}

	const TCHAR* KindTag(ECalMachine InKind)
	{
		return InKind == ECalMachine::Sower ? TEXT("sower") : TEXT("fanear");
	}
}

// ============================================================================
// Construction & Lifecycle
// ============================================================================

AReachMachine::AReachMachine()
{
	PrimaryActorTick.bCanEverTick = true;

	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicateMovement(true);
	SetNetUpdateFrequency(20.f);
	SetMinNetUpdateFrequency(4.f);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);

	InitializePoolsFromTable(1);
}

void AReachMachine::Configure(const FCalMachineSetup& Setup)
{
	MachineKind = SanitizeReachKind(Setup.Kind);
	MachineLevel = Setup.Level;
	MachineTier = Setup.Tier;
	TerritoryRadius = Setup.RadiusCm;
	ReturnDelay = Setup.ReturnSec;
	HealthShare = Setup.HealthShare;
	PatrolPoints = Setup.Patrol;
	Group = Setup.Group;
	bCalm = Setup.Temper == ECalTemper::Calm;
	bPlaced = Setup.bPlaced;
	ApplyBreed();
	RepBrokenMask = 0;
	Elements.Reset();
	ExposedUntil = 0.0;
	CurrentPhase = EReachMachinePhase::Patrol;
	PhaseDuration = 0.f;
	bProvoked = false;
	ThreatCue.Reset();
	CalyxThreat::ClearMarks(ActiveMarks, MarkCasters);
	InitializePoolsFromTable(1);
}

void AReachMachine::ApplyBreed()
{
	Tuning = CalyxMachines::Resolve(MachineKind, MachineLevel, MachineTier, TerritoryRadius, ReturnDelay, HealthShare);
	SetActorScale3D(FVector(Tuning.Size));
}

bool AReachMachine::IsSettled() const
{
	return CurrentPhase == EReachMachinePhase::Dead
		|| (CurrentPhase == EReachMachinePhase::Patrol && CurrentHp == CurrentMaxHp && RepBrokenMask == 0 && Participants.Num() == 0 && !bProvoked);
}

void AReachMachine::SetAsleep(bool bSleep)
{
	if (!HasAuthority() || bAsleep == bSleep) return;
	bAsleep = bSleep;
	CurrentVelocity = FVector::ZeroVector;
	NavPath.Reset();
	PerceptionCooldown = 0.f; // Looks round on its first tick awake, before it does anything else
	SetActorTickEnabled(!bSleep);
	SetNetUpdateFrequency(bSleep ? 1.f : 20.f);
	SetMinNetUpdateFrequency(bSleep ? 1.f : 4.f);
	if (!bSleep) ForceNetUpdate();
}

bool AReachMachine::TryReturn()
{
	// A fallen machine stays down while the rest of its group is still in the fight.
	if (CurrentPhase != EReachMachinePhase::Dead || GetSyncedTimeSeconds() - PhaseStartServerTime < Tuning.ResetDelaySec
		|| Participants.IsHeld(GetWorld()->GetTimeSeconds()) || (Group && Group->AnyFighting())) return false;
	ServerResetEncounter();
	return true;
}

void AReachMachine::TickAsleep()
{
	if (bAsleep) TryReturn();
}

void AReachMachine::AnswerAlarm()
{
	if (!Group || Group->Alarm.Serial == SeenAlarm) return;
	SeenAlarm = Group->Alarm.Serial;
	const bool bStampede = Group->Alarm.bStampede;
	const bool bCanRun = bStampede && CurrentPhase == EReachMachinePhase::Retreat && !IsDegraded();
	if (CurrentPhase != EReachMachinePhase::Patrol && CurrentPhase != EReachMachinePhase::Alert && !bCanRun) return;
	ACalyxCharacter* Target = Group->Alarm.Target.Get();
	LastDisturbanceLocation = Group->Alarm.Place;
	if (MachineKind == ECalMachine::Sower && !bStampede)
	{
		ServerAlertFromHerd(LastDisturbanceLocation);
		return;
	}
	if (!IsEligiblePlayer(Target, Tuning.LeashRadiusCm, true)) return;
	// A little threat is what makes it stay with a player it has not felt yet. It earns nobody any loot.
	ThreatTable.RecordHit(ResolveGuestId(Target), 0, 1.f, GetSyncedTimeSeconds());
	CurrentTarget = Target;
	CurrentTargetGuestId = ResolveGuestId(Target);
	DisengageElapsed = 0.f;
	bProvoked = true;
	if (bStampede) EnterPhase(EReachMachinePhase::Chase, 0.f);
	else if (CurrentPhase == EReachMachinePhase::Patrol) EnterPhase(EReachMachinePhase::Alert, MachineTune::FanearAlertDurationSec);
	bStampeding = bStampede;
	SyncThreatCue(Target);
}

void AReachMachine::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AReachMachine, MachineKind);
	DOREPLIFETIME(AReachMachine, MachineLevel);
	DOREPLIFETIME(AReachMachine, MachineTier);
	DOREPLIFETIME(AReachMachine, CurrentHp);
	DOREPLIFETIME(AReachMachine, CurrentMaxHp);
	DOREPLIFETIME(AReachMachine, PartHp0);
	DOREPLIFETIME(AReachMachine, PartHp1);
	DOREPLIFETIME(AReachMachine, PartMaxHp0);
	DOREPLIFETIME(AReachMachine, PartMaxHp1);
	DOREPLIFETIME(AReachMachine, RepBrokenMask);
	DOREPLIFETIME(AReachMachine, CurrentPhase);
	DOREPLIFETIME(AReachMachine, PhaseSerial);
	DOREPLIFETIME(AReachMachine, PhaseStartServerTime);
	DOREPLIFETIME(AReachMachine, PhaseDuration);
	DOREPLIFETIME(AReachMachine, EncounterEpoch);
	DOREPLIFETIME(AReachMachine, ScaledPlayerCount);
	DOREPLIFETIME(AReachMachine, ExposedUntil);
	DOREPLIFETIME(AReachMachine, Elements);
	DOREPLIFETIME(AReachMachine, LastHit);
	DOREPLIFETIME(AReachMachine, FuelBurstCount);
	DOREPLIFETIME(AReachMachine, FuelBurstTime);
	DOREPLIFETIME(AReachMachine, ThreatCue);
	DOREPLIFETIME(AReachMachine, ActiveMarks);
	DOREPLIFETIME(AReachMachine, RootedUntil);
}

void AReachMachine::BeginPlay()
{
	Super::BeginPlay();

	MachineKind = SanitizeReachKind(MachineKind);
	ApplyBreed();
	HomeLocation = GetActorLocation();
	HomeYaw = GetActorRotation().Yaw;
	AttackLockedDir = GetActorForwardVector().GetSafeNormal2D();
	if (AttackLockedDir.IsNearlyZero())
	{
		AttackLockedDir = FVector::ForwardVector;
	}

	if (HasAuthority())
	{
		if (bPlaced)
		{
			bAlwaysRelevant = false;
			SetNetCullDistanceSquared(FMath::Square(CalyxPlacements::SeenWithinCm));
		}
		if (const UWorld* World = GetWorld())
		{
			FVector GroundedHome = HomeLocation;
			if (ReachNavigation::SampleAuthoritativeGround(*World, HomeLocation, 75.f, 180.f, this, GroundedHome))
			{
				HomeLocation = GroundedHome;
				SetActorLocation(HomeLocation, false);
			}
		}

		WanderSalt = HashLocationSalt(HomeLocation);
		WanderStep = 0;
		// Stagger periodic scans across valley machines so ticks stay smooth.
		const float PhaseJitter = DeterministicUnit(WanderSalt, 7u);
		PerceptionCooldown = PhaseJitter * MachineTune::PerceptionIntervalSec;
		ScalingCheckCooldown = PhaseJitter * MachineTune::ScalingIntervalSec;
		PatrolPauseRemaining = 0.6f + PhaseJitter * 1.4f;

		PruneAuthorityRegistry();
		GAuthorityMachines.AddUnique(TWeakObjectPtr<AReachMachine>(this));
		CalyxThreat::RegisterReachMachine(*this);

		CachedPlayers.Reserve(20);
		AttackHitPlayers.Reserve(20);
		RefreshCachedPlayers(GetSyncedTimeSeconds());
		RefreshEncounterScaling(true);

		CurrentPhase = EReachMachinePhase::Patrol;
		PhaseStartServerTime = GetSyncedTimeSeconds();
		PhaseDuration = 0.f;
		ThreatCue.Reset();
		CalyxThreat::ClearMarks(ActiveMarks, MarkCasters);
	}

	PrevTickLocation = GetActorLocation();
	PrevTickYaw = GetActorRotation().Yaw;
	NetTargetLocation = PrevTickLocation;
	NetTargetRotation = GetActorRotation();

	// Initialize external rig/colliders after actor state is ready on both server and client.
	UpdateRig(0.f);

	if (HasAuthority())
	{
		// Ensure rig-attached colliders never dirty Recast navmesh tiles.
		ReachNavigation::DisableNavigationOnActor(*this);

		UE_LOG(LogCalyx, Display, TEXT("ReachMachine[%s] ready at (%.0f,%.0f,%.0f) hp=%d/%d players=%d"),
			DisplayName(), HomeLocation.X, HomeLocation.Y, HomeLocation.Z, CurrentHp, CurrentMaxHp, ScaledPlayerCount);

		FCalyxTelemetry::Event(GetWorld(), TEXT("phase"), FString::Printf(
			TEXT("\"kind\":\"%s\",\"from\":\"None\",\"to\":\"%s\",\"hp\":%d,\"maxHp\":%d,\"broken\":%u,\"players\":%d,\"epoch\":%u"),
			KindTag(MachineKind), PhaseName(CurrentPhase), CurrentHp, CurrentMaxHp,
			static_cast<uint32>(RepBrokenMask), ScaledPlayerCount, EncounterEpoch));

		ForceNetUpdate();
	}
}

void AReachMachine::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HasAuthority())
	{
		GAuthorityMachines.RemoveSingleSwap(TWeakObjectPtr<AReachMachine>(this), EAllowShrinking::No);
		CalyxThreat::UnregisterReachMachine(*this);
	}
	NavPath.Reset();
	CachedPlayers.Reset();
	AttackHitPlayers.Reset();
	ThreatTable.Reset();
	Participants.Reset();
	TauntedGuestId.Reset();
	CurrentTargetGuestId.Reset();
	ThreatCue.Reset();
	CalyxThreat::ClearMarks(ActiveMarks, MarkCasters);
	Super::EndPlay(EndPlayReason);
}

void AReachMachine::PostNetReceiveLocationAndRotation()
{
	if (HasAuthority())
	{
		Super::PostNetReceiveLocationAndRotation();
		return;
	}

	const FRepMovement& LocalRepMovement = GetReplicatedMovement();
	const FVector NewLocation = FRepMovement::RebaseOntoLocalOrigin(LocalRepMovement.Location, this);
	const FRotator NewRotation = LocalRepMovement.Rotation;

	const bool bLargeJump = !bHasNetTarget || FVector::DistSquared(GetActorLocation(), NewLocation) > FMath::Square(450.f);
	NetTargetLocation = NewLocation;
	NetTargetRotation = NewRotation;
	bHasNetTarget = true;

	if (bLargeJump && RootComponent && RootComponent->IsRegistered())
	{
		SetActorLocationAndRotation(NewLocation, NewRotation, false, nullptr, ETeleportType::TeleportPhysics);
		PrevTickLocation = NewLocation;
		PrevTickYaw = NewRotation.Yaw;
		CurrentVelocity = FVector::ZeroVector;
		SmoothedTurnRateDegPerSec = 0.f;
	}
}

void AReachMachine::PostNetReceiveVelocity(const FVector& NewVelocity)
{
	CurrentVelocity = NewVelocity;
	Super::PostNetReceiveVelocity(NewVelocity);
}

// ============================================================================
// Public Getters & Timing Queries
// ============================================================================

const TCHAR* AReachMachine::PhaseName(EReachMachinePhase InPhase)
{
	switch (InPhase)
	{
	case EReachMachinePhase::Patrol:          return TEXT("Patrol");
	case EReachMachinePhase::Alert:           return TEXT("Alert");
	case EReachMachinePhase::Chase:           return TEXT("Chase");
	case EReachMachinePhase::Windup:          return TEXT("Windup");
	case EReachMachinePhase::PrimaryAttack:   return TEXT("PrimaryAttack");
	case EReachMachinePhase::SecondaryWindup: return TEXT("SecondaryWindup");
	case EReachMachinePhase::SecondaryAttack: return TEXT("SecondaryAttack");
	case EReachMachinePhase::Cooldown:        return TEXT("Cooldown");
	case EReachMachinePhase::Stagger:         return TEXT("Stagger");
	case EReachMachinePhase::Retreat:         return TEXT("Retreat");
	case EReachMachinePhase::Dead:            return TEXT("Dead");
	default:                                  return TEXT("Unknown");
	}
}

const TCHAR* AReachMachine::CurrentAttackName() const
{
	const FCalMachine& Rules = Tuning;
	if (CurrentPhase == EReachMachinePhase::Windup || CurrentPhase == EReachMachinePhase::PrimaryAttack)
	{
		return Rules.Primary.Name;
	}
	if (CurrentPhase == EReachMachinePhase::SecondaryWindup || CurrentPhase == EReachMachinePhase::SecondaryAttack)
	{
		return Rules.Secondary.Name;
	}
	return TEXT("");
}

float AReachMachine::BodyRadiusCm() const
{
	return (MachineKind == ECalMachine::Sower ? SowerBodyRadiusCm : FanearBodyRadiusCm) * Tuning.Size;
}

int32 AReachMachine::PartHp(int32 InPartIndex) const
{
	if (InPartIndex == 0) return PartHp0;
	if (InPartIndex == 1) return PartHp1;
	return 0;
}

int32 AReachMachine::PartMaxHp(int32 InPartIndex) const
{
	if (InPartIndex == 0) return PartMaxHp0;
	if (InPartIndex == 1) return PartMaxHp1;
	return 0;
}

bool AReachMachine::IsPartBroken(int32 InPartIndex) const
{
	if (InPartIndex < 0 || InPartIndex >= FCalMachine::MaxParts)
	{
		return false;
	}
	return (RepBrokenMask & static_cast<uint8>(1u << InPartIndex)) != 0;
}

bool AReachMachine::IsPartExposed(int32 InPartIndex) const
{
	if (InPartIndex < 0 || InPartIndex >= FCalMachine::MaxParts)
	{
		return false;
	}
	const FCalMachinePart* Part = CalyxMachines::FindPartByBit(MachineKind, static_cast<uint8>(InPartIndex));
	if (!Part)
	{
		return false;
	}
	if (IsPartBroken(InPartIndex))
	{
		return false;
	}
	if (Part->bFuel && Elements.IsFuelConsumed())
	{
		return false;
	}
	return CalyxMachines::IsPartExposed(*Part, RepBrokenMask);
}

bool AReachMachine::IsDegraded() const
{
	const FCalMachine& Rules = Tuning;
	return (RepBrokenMask & Rules.DegradedBrokenMask) != 0;
}

double AReachMachine::GetSyncedTimeSeconds() const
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
	return static_cast<double>(World->GetTimeSeconds());
}

float AReachMachine::PhaseElapsedSec() const
{
	return FMath::Max(0.f, static_cast<float>(GetSyncedTimeSeconds() - PhaseStartServerTime));
}

float AReachMachine::PhaseProgress01() const
{
	if (PhaseDuration <= KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	return FMath::Clamp(PhaseElapsedSec() / PhaseDuration, 0.f, 1.f);
}

float AReachMachine::Windup01() const
{
	return IsWindingUp() ? PhaseProgress01() : 0.f;
}

float AReachMachine::PrimaryWindup01() const
{
	return CurrentPhase == EReachMachinePhase::Windup ? PhaseProgress01() : 0.f;
}

float AReachMachine::PrimaryAttack01() const
{
	return CurrentPhase == EReachMachinePhase::PrimaryAttack ? PhaseProgress01() : 0.f;
}

float AReachMachine::SecondaryWindup01() const
{
	return CurrentPhase == EReachMachinePhase::SecondaryWindup ? PhaseProgress01() : 0.f;
}

float AReachMachine::SecondaryAttack01() const
{
	return CurrentPhase == EReachMachinePhase::SecondaryAttack ? PhaseProgress01() : 0.f;
}

float AReachMachine::Attack01() const
{
	return IsAttacking() ? PhaseProgress01() : 0.f;
}

float AReachMachine::RigWindup01() const
{
	if (MachineKind == ECalMachine::Fanear)
	{
		if (CurrentPhase == EReachMachinePhase::Windup)
		{
			return PrimaryWindup01() * 0.70f;
		}
		if (CurrentPhase == EReachMachinePhase::PrimaryAttack)
		{
			return 0.70f + PrimaryAttack01() * 0.30f;
		}
		return 0.f;
	}
	return PrimaryWindup01();
}

float AReachMachine::RigAttack01() const
{
	return MachineKind == ECalMachine::Fanear ? SecondaryAttack01() : PrimaryAttack01();
}

float AReachMachine::Alert01() const
{
	switch (CurrentPhase)
	{
	case EReachMachinePhase::Patrol:
	case EReachMachinePhase::Dead:
		return 0.f;
	case EReachMachinePhase::Alert:
		return 0.85f;
	default:
		return 1.f;
	}
}

float AReachMachine::Hurt01() const
{
	if (IsDead())
	{
		return 0.f;
	}
	const float Age = LastHitAge();
	if (Age < 0.f || Age >= MachineTune::HurtFlinchSec)
	{
		return 0.f;
	}
	return FMath::Clamp(1.f - Age / MachineTune::HurtFlinchSec, 0.f, 1.f);
}

bool AReachMachine::IsEngaged() const
{
	return !IsDead() && CurrentPhase != EReachMachinePhase::Patrol && CurrentPhase != EReachMachinePhase::Alert;
}

bool AReachMachine::IsExposed() const
{
	return !IsDead() && ExposedUntil > GetSyncedTimeSeconds();
}

float AReachMachine::RemainingExposedSec() const
{
	if (!IsExposed())
	{
		return 0.f;
	}
	return FMath::Max(0.f, static_cast<float>(ExposedUntil - GetSyncedTimeSeconds()));
}

float AReachMachine::RemainingResetSec() const
{
	if (!IsDead() || PhaseDuration <= KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	return FMath::Max(0.f, PhaseDuration - PhaseElapsedSec());
}

float AReachMachine::LastHitAge() const
{
	if (LastHit.Serial == 0 || LastHit.ServerTime <= -50.0)
	{
		return -1.f;
	}
	const double Delta = GetSyncedTimeSeconds() - LastHit.ServerTime;
	if (Delta < -0.25 || Delta > 60.0)
	{
		return -1.f;
	}
	return FMath::Max(0.f, static_cast<float>(Delta));
}

float AReachMachine::FuelBurstAge() const
{
	if (FuelBurstCount == 0 || FuelBurstTime <= -50.0)
	{
		return -1.f;
	}
	const double Delta = GetSyncedTimeSeconds() - FuelBurstTime;
	if (Delta < -0.25 || Delta > 60.0)
	{
		return -1.f;
	}
	return FMath::Max(0.f, static_cast<float>(Delta));
}

FString AReachMachine::ResolveGuestId(const ACalyxCharacter* Player)
{
	return CalyxThreat::ResolveGuestId(Player);
}

FString AReachMachine::PlayerTag(const ACalyxCharacter* Player)
{
	if (!Player)
	{
		return TEXT("unknown");
	}
	return Player->Seat <= 1 ? Player->SeatName() : FString::Printf(TEXT("P%d"), Player->Seat + 1);
}

// ============================================================================
// Hunter's Mark & Replicated Threat Cues
// ============================================================================

bool AReachMachine::ServerMark(ACalyxCharacter* Caster)
{
	if (!HasAuthority() || IsActorBeingDestroyed() || IsDead())
	{
		return false;
	}
	if (!IsValid(Caster) || Caster->IsActorBeingDestroyed() || Caster->IsHidden()
		|| !Caster->GetController() || !CalyxCombatStats::AllowsPlay(Caster))
	{
		return false;
	}
	if (CalyxRescue::IsInFoundry(Caster->GetActorLocation()))
	{
		return false;
	}
	if (const ACalyxPlayerState* PS = Caster->GetPlayerState<ACalyxPlayerState>(); PS && (PS->IsAway() || PS->IsInactive()))
	{
		return false;
	}
	if (Caster->Hunt && Caster->Hunt->IsDefeated())
	{
		return false;
	}

	CachedPlayers.AddUnique(TWeakObjectPtr<ACalyxCharacter>(Caster));
	const double Now = GetSyncedTimeSeconds();
	if (!CalyxThreat::ApplyMark(ActiveMarks, MarkCasters, Caster, EncounterEpoch, Now, CachedPlayers))
	{
		return false;
	}

	FCalyxTelemetry::Event(GetWorld(), TEXT("mark"), FString::Printf(
		TEXT("\"kind\":\"%s\",\"by\":\"%s\",\"dur\":%.1f,\"epoch\":%u"),
		KindTag(MachineKind), *PlayerTag(Caster), CalyxWeapons::Mender().Mark.DurationSec, EncounterEpoch));
	ForceNetUpdate();
	return true;
}

bool AReachMachine::MarkedFor(const ACalyxCharacter* Seeker) const
{
	if (IsDead())
	{
		return false;
	}
	return CalyxThreat::IsMarkedFor(ActiveMarks, MarkCasters, HasAuthority(), Seeker, EncounterEpoch, GetSyncedTimeSeconds());
}

float AReachMachine::MarkRemainingSec(const ACalyxCharacter* Seeker) const
{
	if (IsDead())
	{
		return 0.f;
	}
	return CalyxThreat::GetMarkRemainingSec(ActiveMarks, MarkCasters, HasAuthority(), Seeker, EncounterEpoch, GetSyncedTimeSeconds());
}

bool AReachMachine::HasAggroOn(const ACalyxCharacter* Player) const
{
	if (IsDead() || !IsEngaged() || !IsValid(Player) || Player->IsActorBeingDestroyed()
		|| Player->IsHidden() || !CalyxCombatStats::AllowsPlay(Player))
	{
		return false;
	}
	if (HasAuthority())
	{
		return !CurrentTargetGuestId.IsEmpty() && CurrentTargetGuestId == ResolveGuestId(Player);
	}
	return ThreatCue.HasAggroSeat(Player->Seat);
}

float AReachMachine::ThreatRatio(const ACalyxCharacter* Player) const
{
	if (IsDead() || !IsEngaged() || !IsValid(Player) || Player->IsActorBeingDestroyed()
		|| Player->IsHidden() || !CalyxCombatStats::AllowsPlay(Player))
	{
		return 0.f;
	}
	if (HasAuthority())
	{
		const float Ratio = ThreatTable.GetThreatRatio(ResolveGuestId(Player));
		return (Ratio <= 0.f && HasAggroOn(Player)) ? 1.f : Ratio;
	}
	return ThreatCue.GetSeatRatio(Player->Seat);
}

bool AReachMachine::HasRecentCombatContribution(const FString& GuestId, double Now) const
{
	return !IsDead() && IsEngaged()
		&& ThreatTable.HasRecentDamageContribution(GuestId, Now, CalyxThreat::RecentContributionWindowSec);
}

bool AReachMachine::ServerRecordHealingThreat(
	ACalyxCharacter& Healer,
	ACalyxCharacter& Patient,
	int32 Restored,
	float ThreatGain,
	double Now)
{
	if (!HasAuthority() || IsActorBeingDestroyed() || IsDead() || !IsEngaged() || Restored <= 0)
	{
		return false;
	}
	if (CalyxRescue::IsInFoundry(Healer.GetActorLocation()) || CalyxRescue::IsInFoundry(Patient.GetActorLocation()))
	{
		return false;
	}

	const FString HealerId = ResolveGuestId(&Healer);
	const FString PatientId = ResolveGuestId(&Patient);
	bool bNewlyEarnedCredit = false;
	if (!ThreatTable.RecordHealing(
		HealerId,
		PatientId,
		Restored,
		ThreatGain,
		Now,
		bNewlyEarnedCredit,
		CalyxThreat::RecentContributionWindowSec,
		CalyxThreat::MinHealingCreditHp))
	{
		return false;
	}

	CachedPlayers.AddUnique(TWeakObjectPtr<ACalyxCharacter>(&Healer));
	DisengageElapsed = 0.f;

	if (bNewlyEarnedCredit)
	{
		const FString StableId = Healer.HuntGuestId();
		if (!StableId.IsEmpty())
		{
			Participants.Participate(StableId, ECalyxWeapon::Mender);
		}
		FCalyxTelemetry::Event(GetWorld(), TEXT("support"), FString::Printf(
			TEXT("\"kind\":\"%s\",\"cause\":\"heal\",\"who\":\"%s\",\"ally\":\"%s\",\"epoch\":%u"),
			KindTag(MachineKind), *PlayerTag(&Healer), *PlayerTag(&Patient), EncounterEpoch));
	}

	SyncThreatCue();
	return true;
}

void AReachMachine::SyncThreatCue(const ACalyxCharacter* ResolvedAggroTarget)
{
	if (!HasAuthority())
	{
		return;
	}

	if (IsDead() || !IsEngaged())
	{
		if (CalyxThreat::UpdateThreatCue(ThreatCue, FCalyxThreatCueRep::NoSeat, {}))
		{
			ForceNetUpdate();
		}
		return;
	}

	uint8 AggroSeat = FCalyxThreatCueRep::NoSeat;
	const ACalyxCharacter* ActiveTarget = IsValid(ResolvedAggroTarget) ? ResolvedAggroTarget : CurrentTarget.Get();
	if (IsValid(ActiveTarget) && !ActiveTarget->IsActorBeingDestroyed() && ActiveTarget->Seat < 20)
	{
		AggroSeat = ActiveTarget->Seat;
	}

	TArray<uint16, TInlineAllocator<20>> PackedRatios;
	uint32 SeenSeatBits = 0u;
	for (const TWeakObjectPtr<ACalyxCharacter>& WeakChar : CachedPlayers)
	{
		const ACalyxCharacter* Char = WeakChar.Get();
		if (!IsValid(Char) || Char->IsActorBeingDestroyed() || Char->IsHidden() || Char->Seat >= 20)
		{
			continue;
		}
		if (CalyxRescue::IsInFoundry(Char->GetActorLocation()))
		{
			continue;
		}
		if (const ACalyxPlayerState* PS = Char->GetPlayerState<ACalyxPlayerState>(); PS && (PS->IsAway() || PS->IsInactive()))
		{
			continue;
		}
		if (const UHuntPlayerComponent* HuntComp = Char->Hunt.Get(); HuntComp && HuntComp->IsDefeated())
		{
			continue;
		}

		const FString GId = ResolveGuestId(Char);
		if (AggroSeat == FCalyxThreatCueRep::NoSeat && !CurrentTargetGuestId.IsEmpty() && GId == CurrentTargetGuestId)
		{
			AggroSeat = Char->Seat;
		}

		const uint32 SeatBit = 1u << Char->Seat;
		if ((SeenSeatBits & SeatBit) != 0u)
		{
			continue;
		}

		const float Ratio = ThreatTable.GetThreatRatio(GId);
		const bool bIsAggro = (AggroSeat != FCalyxThreatCueRep::NoSeat && Char->Seat == AggroSeat);
		if (Ratio > 0.f || bIsAggro)
		{
			SeenSeatBits |= SeatBit;
			const uint8 Quantized = CalyxThreat::QuantizeRatio(Ratio > 0.f ? Ratio : 1.f);
			PackedRatios.Add(CalyxThreat::PackSeatRatio(Char->Seat, Quantized));
		}
	}

	PackedRatios.Sort();
	if (CalyxThreat::UpdateThreatCue(ThreatCue, AggroSeat, PackedRatios))
	{
		ForceNetUpdate();
	}
}

// ============================================================================
// Encounter Scaling & Pool Initialization
// ============================================================================

void AReachMachine::InitializePoolsFromTable(int32 PlayerCount)
{
	const FCalMachine& Rules = Tuning;
	ScaledPlayerCount = FMath::Clamp(PlayerCount, 1, Rules.Scaling.MaxPlayers);
	CurrentMaxHp = CalyxMachines::ScaleMaxHp(Tuning, ScaledPlayerCount);
	CurrentHp = CurrentMaxHp;

	const FCalMachinePart* Part0 = CalyxMachines::FindPartByBit(MachineKind, 0u);
	const FCalMachinePart* Part1 = CalyxMachines::FindPartByBit(MachineKind, 1u);
	PartMaxHp0 = (Part0 && Part0->bBreakable) ? CalyxMachines::ScalePartHp(*Part0, CurrentMaxHp) : 0;
	PartMaxHp1 = (Part1 && Part1->bBreakable) ? CalyxMachines::ScalePartHp(*Part1, CurrentMaxHp) : 0;
	PartHp0 = PartMaxHp0;
	PartHp1 = PartMaxHp1;
}

void AReachMachine::RefreshCachedPlayers(double /*Now*/)
{
	CachedPlayers.Reset();
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (const AGameStateBase* GS = World->GetGameState(); GS && !GS->PlayerArray.IsEmpty())
	{
		for (const TObjectPtr<APlayerState>& PS : GS->PlayerArray)
		{
			if (const APlayerState* RawPS = PS.Get())
			{
				if (ACalyxCharacter* Char = Cast<ACalyxCharacter>(RawPS->GetPawn()); IsValid(Char) && !Char->IsActorBeingDestroyed())
				{
					CachedPlayers.Add(Char);
				}
			}
		}
		return;
	}

	// Fallback for standalone unit/test worlds without PlayerArray population (still throttled).
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		ACalyxCharacter* Char = *It;
		if (IsValid(Char) && !Char->IsActorBeingDestroyed())
		{
			CachedPlayers.Add(Char);
		}
	}
}

int32 AReachMachine::CountActiveEncounterPlayers() const
{
	const FCalMachine& Rules = Tuning;
	const double CheckRadiusSq = FMath::Square(static_cast<double>(Rules.Scaling.CheckRadiusCm));
	int32 Nearby = 0;

	for (const TWeakObjectPtr<ACalyxCharacter>& WeakPlayer : CachedPlayers)
	{
		const ACalyxCharacter* Player = WeakPlayer.Get();
		if (!IsValid(Player) || Player->IsActorBeingDestroyed() || !Player->GetController() || !CalyxCombatStats::AllowsPlay(Player))
		{
			continue;
		}
		if (const ACalyxPlayerState* PS = Player->GetPlayerState<ACalyxPlayerState>(); PS && PS->IsAway())
		{
			continue;
		}
		if (Player->Hunt && Player->Hunt->IsDefeated())
		{
			continue;
		}
		const bool bEngagedHere = ThreatTable.HasThreat(ResolveGuestId(Player));
		if (!bEngagedHere && Player->Fitting && Player->Fitting->IsPreviewing())
		{
			continue;
		}
		if (FVector::DistSquared2D(Player->GetActorLocation(), HomeLocation) <= CheckRadiusSq)
		{
			++Nearby;
		}
	}

	const int32 Engaged = FMath::Max(Participants.Num(), ThreatTable.ActiveThreatCount());
	return FMath::Clamp(FMath::Max(Nearby, Engaged), 1, Rules.Scaling.MaxPlayers);
}

void AReachMachine::RefreshEncounterScaling(bool bAllowResetPools)
{
	if (!HasAuthority())
	{
		return;
	}

	const FCalMachine& Rules = Tuning;
	const int32 ActiveCount = CountActiveEncounterPlayers();
	const int32 TargetCount = bAllowResetPools ? ActiveCount : FMath::Max(ScaledPlayerCount, ActiveCount);
	const int32 NewMaxHp = CalyxMachines::ScaleMaxHp(Tuning, TargetCount);

	const FCalMachinePart* Part0 = CalyxMachines::FindPartByBit(MachineKind, 0u);
	const FCalMachinePart* Part1 = CalyxMachines::FindPartByBit(MachineKind, 1u);
	const int32 NewPartMax0 = (Part0 && Part0->bBreakable) ? CalyxMachines::ScalePartHp(*Part0, NewMaxHp) : 0;
	const int32 NewPartMax1 = (Part1 && Part1->bBreakable) ? CalyxMachines::ScalePartHp(*Part1, NewMaxHp) : 0;

	if (bAllowResetPools)
	{
		const bool bChanged = (ScaledPlayerCount != TargetCount)
			|| (CurrentMaxHp != NewMaxHp) || (CurrentHp != NewMaxHp)
			|| (PartMaxHp0 != NewPartMax0) || (PartHp0 != NewPartMax0)
			|| (PartMaxHp1 != NewPartMax1) || (PartHp1 != NewPartMax1);
		ScaledPlayerCount = TargetCount;
		CurrentMaxHp = NewMaxHp;
		CurrentHp = NewMaxHp;
		PartMaxHp0 = NewPartMax0;
		PartHp0 = NewPartMax0;
		PartMaxHp1 = NewPartMax1;
		PartHp1 = NewPartMax1;
		if (bChanged)
		{
			ForceNetUpdate();
		}
		return;
	}

	if (NewMaxHp <= CurrentMaxHp)
	{
		return;
	}

	// Grow pools without losing accumulated damage on body or intact breakable parts.
	const int32 OldMaxHp = CurrentMaxHp;
	ScaledPlayerCount = TargetCount;
	CurrentMaxHp = NewMaxHp;
	CurrentHp = ScalePoolPreservingDamage(CurrentHp, OldMaxHp, NewMaxHp);

	if (PartMaxHp0 > 0)
	{
		const int32 OldP0Max = PartMaxHp0;
		PartMaxHp0 = NewPartMax0;
		if (!IsPartBroken(0) && PartHp0 > 0)
		{
			PartHp0 = ScalePoolPreservingDamage(PartHp0, OldP0Max, NewPartMax0);
		}
	}
	if (PartMaxHp1 > 0)
	{
		const int32 OldP1Max = PartMaxHp1;
		PartMaxHp1 = NewPartMax1;
		if (!IsPartBroken(1) && PartHp1 > 0)
		{
			PartHp1 = ScalePoolPreservingDamage(PartHp1, OldP1Max, NewPartMax1);
		}
	}

	UE_LOG(LogCalyx, Display, TEXT("ReachMachine[%s] scaled players=%d hp=%d/%d"),
		DisplayName(), ScaledPlayerCount, CurrentHp, CurrentMaxHp);
	ForceNetUpdate();
}

// ============================================================================
// Damage, Weakpoints, Tear, Elemental Statuses & Fuel Fuse
// ============================================================================

int32 AReachMachine::ResolveTearPartIndex(const ACalyxCharacter* By, int32 ExplicitPartIndex) const
{
	// If the Tearblast/Leap hit an attached breakable part directly, tear that part.
	if (ExplicitPartIndex == 0 || ExplicitPartIndex == 1)
	{
		const FCalMachinePart* ExplicitPart = CalyxMachines::FindPartByBit(MachineKind, static_cast<uint8>(ExplicitPartIndex));
		if (ExplicitPart && ExplicitPart->bBreakable)
		{
			return IsPartBroken(ExplicitPartIndex) ? INDEX_NONE : ExplicitPartIndex;
		}
	}

	// Otherwise, sonic blast / leap tears the facing/remaining attached breakable part (Plow on Sower; Left/Right Fan on Fanear).
	const FCalMachinePart* P0 = CalyxMachines::FindPartByBit(MachineKind, 0u);
	const FCalMachinePart* P1 = CalyxMachines::FindPartByBit(MachineKind, 1u);
	const bool bCan0 = (P0 && P0->bBreakable && !IsPartBroken(0));
	const bool bCan1 = (P1 && P1->bBreakable && !IsPartBroken(1));

	if (bCan0 && !bCan1)
	{
		return 0;
	}
	if (!bCan0 && bCan1)
	{
		return 1;
	}
	if (!bCan0 && !bCan1)
	{
		return INDEX_NONE;
	}

	// Both fans intact on Fanear: pick the fan on the side facing the attacker.
	if (IsValid(By))
	{
		const FVector ToBy = (By->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		const double RightDot = FVector::DotProduct(GetActorRightVector().GetSafeNormal2D(), ToBy);
		if (FMath::Abs(RightDot) > 0.05)
		{
			return RightDot > 0.0 ? 1 : 0;
		}
	}
	return (PartHp1 < PartHp0) ? 1 : 0;
}

void AReachMachine::RecordHitFeedback(
	int32 AppliedDamage,
	int32 ResolvedPartIndex,
	ECalAction Action,
	uint8 Flags,
	const FVector& HitLoc,
	const FVector& HitDir,
	double Now)
{
	++LastHit.Serial;
	if (LastHit.Serial == 0)
	{
		LastHit.Serial = 1;
	}
	LastHit.Damage = AppliedDamage;
	LastHit.PartIndex = static_cast<int8>(ResolvedPartIndex);
	LastHit.Action = Action;
	LastHit.Flags = Flags;
	LastHit.ServerTime = Now;
	LastHit.HitLocation = HitLoc;
	LastHit.HitDir = HitDir.IsNearlyZero() ? -GetActorForwardVector() : HitDir.GetSafeNormal();
}

int32 AReachMachine::ServerHit(
	ACalyxCharacter* By,
	int32 Damage,
	int32 PartIndex,
	ECalAction Action,
	float Critical,
	bool bEmpowered,
	ECalAction SourceAction)
{
	if (!HasAuthority() || IsActorBeingDestroyed() || IsDead() || Damage <= 0)
	{
		return 0;
	}
	if (By != nullptr && (!IsValid(By) || By->IsActorBeingDestroyed() || By->IsHidden() || !CalyxCombatStats::AllowsPlay(By)))
	{
		return 0;
	}

	const double Now = GetSyncedTimeSeconds();
	const FCalMachine& Rules = Tuning;
	const ECalAction SafeAction = CalyxWeapons::IsValid(Action) ? Action : ECalAction::None;
	const FCalMove& Move = CalyxWeapons::Get(SafeAction);
	const ECalyxWeapon ActionWeapon = CalyxCombatStats::CreditWeapon(
		IsValid(By) ? By->Weapon : ECalyxWeapon::Spear, SafeAction, SourceAction);
	const FCalGearStats AttackerStats = CalyxCombatStats::StatsFor(By, ActionWeapon);

	// Revalidate that PartIndex is a defined, still-attached, currently-exposed part on this species.
	const FCalMachinePart* ValidPart = nullptr;
	bool bValidWeakHit = false;
	bool bExposedFuelHit = false;
	bool bShockCellHit = false;
	int32 ResolvedPartIndex = INDEX_NONE;

	if (PartIndex >= 0 && PartIndex < FCalMachine::MaxParts && SafeAction != ECalAction::Taunt)
	{
		const FCalMachinePart* CandidatePart = CalyxMachines::FindPartByBit(MachineKind, static_cast<uint8>(PartIndex));
		if (CandidatePart
			&& !IsPartBroken(PartIndex)
			&& CalyxMachines::IsPartExposed(*CandidatePart, RepBrokenMask)
			&& (!CandidatePart->bFuel || !Elements.IsFuelConsumed()))
		{
			ValidPart = CandidatePart;
			bValidWeakHit = true;
			bExposedFuelHit = CandidatePart->bFuel;
			bShockCellHit = CandidatePart->bShockCell;
			ResolvedPartIndex = PartIndex;
		}
	}

	// Blaze Bomb / pool AoE ignites an already-exposed Sower fuel cartridge even on body splash hits.
	if (SafeAction == ECalAction::Blaze && MachineKind == ECalMachine::Sower && IsPartExposed(1))
	{
		bExposedFuelHit = true;
	}

	const bool bAttackerAway = IsValid(By)
		&& ([By]()
		{
			const ACalyxPlayerState* PS = By->GetPlayerState<ACalyxPlayerState>();
			return PS != nullptr && PS->IsAway();
		}());

	// Register valid attacker before scaling so mid-fight group growth reflects engaged participants cleanly.
	if (IsValid(By) && !bAttackerAway)
	{
		CachedPlayers.AddUnique(TWeakObjectPtr<ACalyxCharacter>(By));
		Participants.Participate(By->HuntGuestId(), ActionWeapon);
	}

	RefreshEncounterScaling(false);

	// Their own level against this machine's, and nobody else's. Equal or above changes nothing.
	const FCalLevelGap& Gap = CalyxMachines::GapFor(Level(), CalyxMachines::SeekerLevel(By));

	// Weakpoint crit + capped Exposed/Brittle vulnerability multiplier + Hunter's Mark (+20% on marked weak hits).
	const float EffectiveCrit = bValidWeakHit
		? (Critical > 0.f ? Critical : ValidPart->CritMultiplier)
		: 1.0f;
	const int32 DirectDamage = bValidWeakHit
		? FMath::Max(1, FMath::RoundToInt(static_cast<float>(Damage) * EffectiveCrit))
		: Damage;

	const bool bWasExposed = IsExposed();
	const float ExposedMult = bWasExposed ? CalyxWeapons::Target().ExposedMultiplier : 1.0f;
	const float BrittleMult = Elements.DamageMultiplier(Now);
	const float VulnCap = FMath::Max(CalyxWeapons::Target().ExposedMultiplier, CalyxMachines::Status().FrostDamageMultiplier);
	const float VulnMult = FMath::Min(VulnCap, FMath::Max(ExposedMult, BrittleMult));

	const int32 PostVulnDamage = VulnMult > 1.0f
		? FMath::Max(1, FMath::RoundToInt(static_cast<float>(DirectDamage) * VulnMult))
		: DirectDamage;
	const int32 FinalDamage = CalyxMachines::ScaleByGap(CalyxThreat::ApplyMarkedWeakDamage(PostVulnDamage, bValidWeakHit, MarkedFor(By)), Gap.PlayerDamage);
	const int32 AppliedDamage = FMath::Min(CurrentHp, FinalDamage);
	if (AppliedDamage <= 0)
	{
		return 0;
	}

	CurrentHp = FMath::Max(0, CurrentHp - AppliedDamage);
	bProvoked = true;
	DisengageElapsed = 0.f;

	const FString GuestId = (IsValid(By) && !bAttackerAway) ? ResolveGuestId(By) : FString();
	if (!GuestId.IsEmpty())
	{
		if (SafeAction == ECalAction::Taunt)
		{
			const float BaseTauntThreat = CalyxThreat::ComputeHitThreat(AppliedDamage, SafeAction, bEmpowered, AttackerStats.ThreatScale)
				+ CalyxCombatStats::ScaleThreat(MachineTune::TauntThreatBonus, AttackerStats.ThreatScale);
			ThreatTable.RecordTaunt(GuestId, AppliedDamage, BaseTauntThreat, Now,
				CalyxThreat::TauntLeadMultiplier, CalyxThreat::TauntLeadFlat);
		}
		else
		{
			const float ThreatGain = CalyxThreat::ComputeHitThreat(AppliedDamage, SafeAction, bEmpowered, AttackerStats.ThreatScale);
			ThreatTable.RecordHit(GuestId, AppliedDamage, ThreatGain, Now);
		}
	}

	// Apply part damage (direct hit on breakable part, Tearblast sonic tear, or Breaker Leap).
	bool bJustBrokePart = false;
	int32 BrokenPartIdx = INDEX_NONE;
	const TCHAR* BrokenPartName = TEXT("");

	int32 TearTargetIndex = INDEX_NONE;
	int32 PartDamage = 0;
	if (!Gap.bBreaksParts) {}
	else if (SafeAction == ECalAction::Tear || SafeAction == ECalAction::Leap)
	{
		TearTargetIndex = ResolveTearPartIndex(By, PartIndex);
		if (TearTargetIndex != INDEX_NONE)
		{
			const float BasePartMult = (SafeAction == ECalAction::Tear)
				? MachineTune::TearPartDamageMultiplier
				: CalyxWeapons::Maul().Leap.PartTearMultiplier;
			PartDamage = CalyxCombatStats::ScalePartDamage(AppliedDamage, BasePartMult, AttackerStats.TearScale);
		}
	}
	else if (bValidWeakHit && ValidPart && ValidPart->bBreakable)
	{
		TearTargetIndex = ResolvedPartIndex;
		PartDamage = CalyxCombatStats::ScalePartDamage(AppliedDamage, 1.0f, AttackerStats.TearScale);
	}

	if (TearTargetIndex == 0 && !IsPartBroken(0) && PartMaxHp0 > 0)
	{
		PartHp0 = FMath::Max(0, PartHp0 - PartDamage);
		if (PartHp0 == 0)
		{
			RepBrokenMask |= static_cast<uint8>(1u << 0);
			bJustBrokePart = true;
			BrokenPartIdx = 0;
			if (const FCalMachinePart* P0 = CalyxMachines::FindPartByBit(MachineKind, 0u))
			{
				BrokenPartName = P0->Name;
			}
		}
	}
	else if (TearTargetIndex == 1 && !IsPartBroken(1) && PartMaxHp1 > 0)
	{
		PartHp1 = FMath::Max(0, PartHp1 - PartDamage);
		if (PartHp1 == 0)
		{
			RepBrokenMask |= static_cast<uint8>(1u << 1);
			bJustBrokePart = true;
			BrokenPartIdx = 1;
			if (const FCalMachinePart* P1 = CalyxMachines::FindPartByBit(MachineKind, 1u))
			{
				BrokenPartName = P1->Name;
			}
		}
	}

	const FVector HitLoc = bValidWeakHit ? PartCenter(ResolvedPartIndex) : TargetCenter();
	const FVector HitDir = IsValid(By)
		? (HitLoc - By->GetActorLocation()).GetSafeNormal()
		: -GetActorForwardVector();

	uint8 HitFlags = 0;
	if (bValidWeakHit)  HitFlags |= FReachMachineHitRep::FlagWeak;
	if (bJustBrokePart) HitFlags |= FReachMachineHitRep::FlagPartBroken;
	if (VulnMult > 1.0f) HitFlags |= FReachMachineHitRep::FlagExposed;
	if (bEmpowered)     HitFlags |= FReachMachineHitRep::FlagEmpowered;
	RecordHitFeedback(AppliedDamage, ResolvedPartIndex, SafeAction, HitFlags, HitLoc, HitDir, Now);

	const FString ByTag = PlayerTag(By);
	FCalyxTelemetry::Event(GetWorld(), TEXT("hit"), FString::Printf(
		TEXT("\"target\":\"%s\",\"by\":\"%s\",\"action\":\"%s\",\"dmg\":%d,\"raw\":%d,\"part\":%d,\"weak\":%d,\"hp\":%d,\"maxHp\":%d,\"broken\":%u,\"epoch\":%u,\"gap\":%d"),
		KindTag(MachineKind), *ByTag, Move.Name, AppliedDamage, Damage, ResolvedPartIndex,
		bValidWeakHit ? 1 : 0, CurrentHp, CurrentMaxHp, static_cast<uint32>(RepBrokenMask), EncounterEpoch, Gap.Gap));

	if (bJustBrokePart)
	{
		UE_LOG(LogCalyx, Display, TEXT("ReachMachine[%s] part broken: bit=%d (%s) by=%s mask=0x%02x hp=%d/%d"),
			DisplayName(), BrokenPartIdx, BrokenPartName, *ByTag, static_cast<uint32>(RepBrokenMask), CurrentHp, CurrentMaxHp);

		FCalyxTelemetry::Event(GetWorld(), TEXT("break"), FString::Printf(
			TEXT("\"kind\":\"%s\",\"part\":\"%s\",\"bit\":%d,\"by\":\"%s\",\"broken\":%u,\"hp\":%d,\"maxHp\":%d,\"epoch\":%u"),
			KindTag(MachineKind), BrokenPartName, BrokenPartIdx, *ByTag,
			static_cast<uint32>(RepBrokenMask), CurrentHp, CurrentMaxHp, EncounterEpoch));

		// Both of a Fanear's breakable parts are fans.
		if (MachineKind == ECalMachine::Fanear)
			CalyxJobWorld::Credit(*this, Participants, ECalJobEvent::BreakPart, TEXT("fanear_fan"));
	}

	// One alarm for the group. The first blow on a herd's lead animal sends the rest through whoever struck it.
	if (Group && IsValid(By) && !bAttackerAway)
	{
		const bool bLead = MachineKind == ECalMachine::Sower && Group->IndexOf(*this) == 0 && StampedeEpoch != EncounterEpoch;
		if (bLead)
		{
			StampedeEpoch = EncounterEpoch;
			bStampeding = CalyxMachines::IsAttackAvailable(Rules.Primary, RepBrokenMask);
		}
		if (bLead || CurrentPhase == EReachMachinePhase::Patrol || CurrentPhase == EReachMachinePhase::Alert)
		{
			SeenAlarm = Group->Raise(By, By->GetActorLocation(), bLead);
		}
	}

	// Handle lethal hit cleanly before status/AI transitions.
	if (CurrentHp == 0)
	{
		UE_LOG(LogCalyx, Display, TEXT("ReachMachine[%s] defeated by=%s participants=%d mask=0x%02x resetSec=%.1f"),
			DisplayName(), *ByTag, Participants.Num(), static_cast<uint32>(RepBrokenMask), Rules.ResetDelaySec);

		FCalyxTelemetry::Event(GetWorld(), TEXT("kill"), FString::Printf(
			TEXT("\"kind\":\"%s\",\"by\":\"%s\",\"participants\":%d,\"broken\":%u,\"resetSec\":%.1f,\"epoch\":%u"),
			KindTag(MachineKind), *ByTag, Participants.Num(), static_cast<uint32>(RepBrokenMask), Rules.ResetDelaySec, EncounterEpoch));

		EnterPhase(EReachMachinePhase::Dead, Rules.ResetDelaySec);
		return AppliedDamage;
	}

	// Apply elemental buildup/reactions (Frost/Nova Brittle, Shock/Tether/Beam/Overdrive-Maul Stun, Fire/Blaze Fuel Fuse).
	const bool bOverdriveMaul = (ActionWeapon == ECalyxWeapon::Maul)
		&& (SafeAction != ECalAction::Overdrive)
		&& (bEmpowered || (IsValid(By) && By->Combat && By->Combat->IsOverdriveActive()));
	FCalElementResult ElemRes;
	if (SafeAction != ECalAction::None)
	{
		ElemRes = Elements.Apply(SafeAction, Now, bShockCellHit, bExposedFuelHit, bEmpowered || bOverdriveMaul, AttackerStats.FrostScale, Gap.Status);
		if (ElemRes.bFrostTriggered)
		{
			UE_LOG(LogCalyx, Display, TEXT("ReachMachine[%s] status=Brittle dur=%.1fs"), DisplayName(), CalyxMachines::Status().FrostDurationSec);
		}
		if (ElemRes.bShockTriggered)
		{
			UE_LOG(LogCalyx, Display, TEXT("ReachMachine[%s] status=ShockStun dur=%.1fs instant=%d"),
				DisplayName(), ElemRes.StunDurationSec, ElemRes.bShockCellInstant ? 1 : 0);
		}
		if (ElemRes.bFuseLit)
		{
			FuelIgniter = By;
			FuelIgniterGuestId = IsValid(By) ? By->HuntGuestId() : FString();
			UE_LOG(LogCalyx, Display, TEXT("ReachMachine[%s] fuel fuse lit by=%s detonateIn=%.1fs"),
				DisplayName(), *ByTag, CalyxMachines::Status().FuelFuseSec);
			FCalyxTelemetry::Event(GetWorld(), TEXT("fuel_fuse"), FString::Printf(
				TEXT("\"kind\":\"%s\",\"by\":\"%s\",\"fuseSec\":%.2f,\"epoch\":%u"),
				KindTag(MachineKind), *ByTag, CalyxMachines::Status().FuelFuseSec, EncounterEpoch));
		}
	}

	// Apply combat move effects (Taunt, Exposed / Cleave armor shred, Frost chill).
	if (SafeAction == ECalAction::Taunt && IsValid(By) && !GuestId.IsEmpty())
	{
		TauntedGuestId = GuestId;
		TauntedUntil = Now + static_cast<double>(FMath::Max(Move.ShieldSec, CalyxThreat::TauntFixateSec));
		CurrentTarget = By;
		CurrentTargetGuestId = GuestId;
	}
	const float ExposeSec = Move.ExposedSec > 0.f
		? Move.ExposedSec
		: (SafeAction == ECalAction::Cleave ? CalyxThreat::DefaultCleaveExposeSec : 0.f);
	if (ExposeSec > 0.f)
	{
		ExposedUntil = FMath::Max(ExposedUntil, Now + static_cast<double>(ExposeSec));
	}
	if (Move.ChillDelaySec > 0.f && IsWindingUp())
	{
		PhaseStartServerTime = FMath::Min(Now, PhaseStartServerTime + static_cast<double>(Move.ChillDelaySec));
	}

	// Shock Tether disrupts charging Sowers & lunging Fanears via Shock disruption, or roots movement in place.
	float TetherDisruptSec = 0.f;
	if (SafeAction == ECalAction::Tether)
	{
		const bool bChargingSower = (MachineKind == ECalMachine::Sower)
			&& (CurrentPhase == EReachMachinePhase::Windup || CurrentPhase == EReachMachinePhase::PrimaryAttack);
		const bool bLungingFanear = (MachineKind == ECalMachine::Fanear)
			&& (CurrentPhase == EReachMachinePhase::SecondaryWindup || CurrentPhase == EReachMachinePhase::SecondaryAttack);
		const float HoldSeconds = CalyxWeapons::Pulse().Tether.RootSec;
		RootedUntil = FMath::Max(RootedUntil, Now + static_cast<double>(HoldSeconds));
		if (bChargingSower || bLungingFanear) TetherDisruptSec = HoldSeconds;
	}

	// Sower plow break: retreat immediately (unless Shock-stunned / tethered on this same hit).
	if (bJustBrokePart && Rules.bFleeWhenDegraded && IsDegraded())
	{
		if (IsValid(By))
		{
			LastDisturbanceLocation = By->GetActorLocation();
		}
		if (ElemRes.bShockTriggered || TetherDisruptSec > 0.f)
		{
			EnterPhase(EReachMachinePhase::Stagger, FMath::Max(ElemRes.StunDurationSec, TetherDisruptSec));
		}
		else
		{
			bHasRetreatGoal = false;
			RetreatRepathCooldown = 0.f;
			EnterPhase(EReachMachinePhase::Retreat, 0.f);
		}
		SyncThreatCue(IsValid(By) && CurrentTargetGuestId == GuestId ? By : nullptr);
		return AppliedDamage;
	}

	// Shock stun, Tether charge disruption, part-break stagger (Fanear fan tear stops Focused Pulse immediately), or Slam/Tear stagger.
	float StaggerSec = 0.f;
	if (bJustBrokePart)
	{
		StaggerSec = FMath::Max(StaggerSec, Rules.BreakStaggerSec);
	}
	if (ElemRes.bShockTriggered)
	{
		StaggerSec = FMath::Max(StaggerSec, ElemRes.StunDurationSec);
	}
	if (TetherDisruptSec > 0.f)
	{
		StaggerSec = FMath::Max(StaggerSec, TetherDisruptSec);
	}
	if (Move.StaggerDelaySec > 0.f)
	{
		StaggerSec = FMath::Max(StaggerSec, Move.StaggerDelaySec);
	}

	if (StaggerSec > 0.f)
	{
		EnterPhase(EReachMachinePhase::Stagger, StaggerSec);
		SyncThreatCue(IsValid(By) && CurrentTargetGuestId == GuestId ? By : nullptr);
		return AppliedDamage;
	}

	// Engage immediately on first hit from Patrol/Alert (or flee if already degraded Sower).
	if (CurrentPhase == EReachMachinePhase::Patrol || CurrentPhase == EReachMachinePhase::Alert)
	{
		if (IsValid(By) && !bAttackerAway)
		{
			CurrentTarget = By;
			CurrentTargetGuestId = GuestId;
			LastDisturbanceLocation = By->GetActorLocation();
		}
		if (MachineKind == ECalMachine::Sower)
		{
			NotifySowerHerdScatter(LastDisturbanceLocation);
		}
		if (Rules.bFleeWhenDegraded && IsDegraded())
		{
			bHasRetreatGoal = false;
			RetreatRepathCooldown = 0.f;
			EnterPhase(EReachMachinePhase::Retreat, 0.f);
		}
		else
		{
			EnterPhase(EReachMachinePhase::Chase, 0.f);
		}
		SyncThreatCue(IsValid(By) && CurrentTargetGuestId == GuestId ? By : nullptr);
		return AppliedDamage;
	}

	SyncThreatCue(IsValid(By) && CurrentTargetGuestId == GuestId ? By : nullptr);
	ForceNetUpdate();
	return AppliedDamage;
}

void AReachMachine::HandleFuelExplosion(double Now)
{
	if (!HasAuthority() || IsDead())
	{
		return;
	}

	FFuelExplosionGuard Guard;
	if (!Guard.bEntered)
	{
		return;
	}

	// Mark cartridge ruptured/gone in BrokenMask (bit 1 = 0x02) and replicate burst timestamp.
	RepBrokenMask |= static_cast<uint8>(1u << 1);
	++FuelBurstCount;
	if (FuelBurstCount == 0)
	{
		FuelBurstCount = 1;
	}
	FuelBurstTime = Now;

	const FCalStatusTuning& StatusRules = CalyxMachines::Status();
	const int32 BlastDamage = CalyxMachines::ScaleByGap(StatusRules.FuelExplosionDamage, Tuning.FuelDamage);
	const float BlastRadius = StatusRules.FuelExplosionRadiusCm;
	const FVector Origin = TargetCenter();

	ACalyxCharacter* Igniter = FuelIgniter.Get();
	const FString IgniterId = !FuelIgniterGuestId.IsEmpty()
		? FuelIgniterGuestId
		: (IsValid(Igniter) ? Igniter->HuntGuestId() : FString());

	// 1. Damage self without re-entering Fire/Fuel element logic.
	const int32 SelfApplied = ApplyFuelBlastDamage(Igniter, IgniterId, BlastDamage, Origin, true);

	// 2. Splash damage to nearby living ReachMachines in the same world (using authority registry; no recursion).
	int32 NearbyHitCount = 0;
	PruneAuthorityRegistry();
	const UWorld* MyWorld = GetWorld();
	const FVector MyLoc = GetActorLocation();
	const double BlastRadiusSq = FMath::Square(static_cast<double>(BlastRadius));

	for (int32 Idx = 0; Idx < GAuthorityMachines.Num(); ++Idx)
	{
		AReachMachine* Other = GAuthorityMachines[Idx].Get();
		if (!IsValid(Other) || Other == this || Other->GetWorld() != MyWorld || Other->IsDead())
		{
			continue;
		}
		if (FVector::DistSquared(MyLoc, Other->GetActorLocation()) <= BlastRadiusSq)
		{
			if (Other->ApplyFuelBlastDamage(Igniter, IgniterId, BlastDamage, Origin, false) > 0)
			{
				++NearbyHitCount;
			}
		}
	}

	// 3. Also splash nearby living Scrap-Hounds on this discrete one-shot detonation.
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AScrapHound> It(World); It; ++It)
		{
			AScrapHound* Hound = *It;
			if (!IsValid(Hound) || Hound->IsDead())
			{
				continue;
			}
			if (FVector::DistSquared(MyLoc, Hound->GetActorLocation()) <= BlastRadiusSq)
			{
				if (Hound->ServerHit(Igniter, BlastDamage, false, ECalAction::None, 0.f) > 0)
				{
					++NearbyHitCount;
				}
			}
		}
	}

	UE_LOG(LogCalyx, Display, TEXT("ReachMachine[%s] fuel rupture! selfDmg=%d nearbyHit=%d hp=%d/%d mask=0x%02x"),
		DisplayName(), SelfApplied, NearbyHitCount, CurrentHp, CurrentMaxHp, static_cast<uint32>(RepBrokenMask));

	FCalyxTelemetry::Event(GetWorld(), TEXT("fuel_rupture"), FString::Printf(
		TEXT("\"kind\":\"%s\",\"selfDmg\":%d,\"nearby\":%d,\"hp\":%d,\"maxHp\":%d,\"broken\":%u,\"epoch\":%u"),
		KindTag(MachineKind), SelfApplied, NearbyHitCount, CurrentHp, CurrentMaxHp,
		static_cast<uint32>(RepBrokenMask), EncounterEpoch));

	ForceNetUpdate();
}

int32 AReachMachine::ApplyFuelBlastDamage(
	ACalyxCharacter* Igniter,
	const FString& IgniterGuestId,
	int32 BlastDamage,
	const FVector& Origin,
	bool bIsSelf)
{
	if (!HasAuthority() || IsDead() || BlastDamage <= 0)
	{
		return 0;
	}

	const double Now = GetSyncedTimeSeconds();
	const FCalMachine& Rules = Tuning;

	if (!IgniterGuestId.IsEmpty())
	{
		Participants.Participate(IgniterGuestId);
	}
	RefreshEncounterScaling(false);

	const int32 Applied = FMath::Min(CurrentHp, CalyxMachines::ScaleByGap(BlastDamage,
		CalyxMachines::GapFor(Level(), CalyxMachines::SeekerLevel(Igniter)).PlayerDamage));
	if (Applied <= 0)
	{
		return 0;
	}

	CurrentHp = FMath::Max(0, CurrentHp - Applied);
	bProvoked = true;
	DisengageElapsed = 0.f;

	if (IsValid(Igniter))
	{
		const FCalGearStats IgniterStats = CalyxCombatStats::StatsFor(Igniter, Igniter->Weapon);
		const float ThreatGain = CalyxCombatStats::ScaleThreat(static_cast<float>(Applied), IgniterStats.ThreatScale);
		ThreatTable.RecordHit(ResolveGuestId(Igniter), Applied, ThreatGain, Now);
	}
	else if (!IgniterGuestId.IsEmpty())
	{
		ThreatTable.RecordHit(IgniterGuestId, Applied, static_cast<float>(Applied), Now);
	}

	const FVector HitLoc = TargetCenter();
	const FVector HitDir = (HitLoc - Origin).GetSafeNormal();
	RecordHitFeedback(Applied, INDEX_NONE, ECalAction::None, FReachMachineHitRep::FlagFuelBlast, HitLoc, HitDir, Now);

	if (CurrentHp == 0)
	{
		UE_LOG(LogCalyx, Display, TEXT("ReachMachine[%s] defeated by fuel rupture participants=%d mask=0x%02x"),
			DisplayName(), Participants.Num(), static_cast<uint32>(RepBrokenMask));

		FCalyxTelemetry::Event(GetWorld(), TEXT("kill"), FString::Printf(
			TEXT("\"kind\":\"%s\",\"by\":\"%s\",\"cause\":\"fuel\",\"participants\":%d,\"broken\":%u,\"resetSec\":%.1f,\"epoch\":%u"),
			KindTag(MachineKind), *PlayerTag(Igniter), Participants.Num(),
			static_cast<uint32>(RepBrokenMask), Rules.ResetDelaySec, EncounterEpoch));

		EnterPhase(EReachMachinePhase::Dead, Rules.ResetDelaySec);
		return Applied;
	}

	// Self rupture briefly staggers before resuming degraded retreat; splash provokes calm machines.
	if (bIsSelf)
	{
		EnterPhase(EReachMachinePhase::Stagger, MachineTune::SowerFuelRuptureStaggerSec);
	}
	else if (CurrentPhase == EReachMachinePhase::Patrol || CurrentPhase == EReachMachinePhase::Alert)
	{
		if (IsValid(Igniter))
		{
			CurrentTarget = Igniter;
			CurrentTargetGuestId = ResolveGuestId(Igniter);
			LastDisturbanceLocation = Igniter->GetActorLocation();
		}
		EnterPhase((Rules.bFleeWhenDegraded && IsDegraded()) ? EReachMachinePhase::Retreat : EReachMachinePhase::Chase, 0.f);
	}
	else
	{
		ForceNetUpdate();
	}
	SyncThreatCue();
	return Applied;
}

// ============================================================================
// Loot Credit & Reset
// ============================================================================

bool AReachMachine::EarnedSalvage(const ACalyxCharacter* Player) const
{
	return HasAuthority() && IsDead() && IsValid(Player) && Participants.CanClaim(Player->HuntGuestId());
}

bool AReachMachine::CanClaimLoot(const ACalyxCharacter* Player) const
{
	if (!EarnedSalvage(Player))
	{
		return false;
	}
	const FVector PlayerLoc = Player->GetActorLocation();
	const FVector MyLoc = GetActorLocation();
	if (FMath::Abs(PlayerLoc.Z - MyLoc.Z) > MachineTune::MaxLootClaimDeltaZCm)
	{
		return false;
	}
	if (FVector::Dist2D(PlayerLoc, MyLoc) > LootClaimRadiusCm())
	{
		return false;
	}
	return true;
}

bool AReachMachine::ServerTryClaimLoot(ACalyxCharacter* Player)
{
	if (!HasAuthority() || !CanClaimLoot(Player))
	{
		return false;
	}
	// A ruptured fuel cartridge is consumed. Only detached plows and fans count.
	// Some tiers always give up their named part, torn off or not.
	const uint8 Broken = RepBrokenMask | (CalyxMachines::Tier(MachineTier).bDropsNamedPart ? 1u : 0u);
	const uint8 SalvagedParts = Broken & (MachineKind == ECalMachine::Fanear ? 3u : 1u);
	return Player->Hunt && Player->Hunt->ServerGrant(*this, Participants,
		{KindTag(MachineKind), SalvagedParts, Broken, EncounterEpoch, false, Level()});
}

void AReachMachine::ServerResetEncounter()
{
	if (!HasAuthority())
	{
		return;
	}

	++EncounterEpoch;
	if (EncounterEpoch == 0)
	{
		EncounterEpoch = 1;
	}
	++BurnSerial;

	RepBrokenMask = 0;
	Elements.Reset();
	ExposedUntil = 0.0;
	TauntedUntil = 0.0;
	RootedUntil = 0.0;
	TauntedGuestId.Reset();
	CurrentTargetGuestId.Reset();
	CurrentTarget.Reset();
	FuelIgniter.Reset();
	FuelIgniterGuestId.Reset();
	ThreatTable.Reset();
	Participants.Reset();
	AttackHitPlayers.Reset();
	ThreatCue.Reset();
	CalyxThreat::ClearMarks(ActiveMarks, MarkCasters);

	bProvoked = false;
	bStampeding = false;
	bDidPhaseHit = false;
	bPendingPrimaryFollowup = false;
	bHasPatrolGoal = false;
	bHasRetreatGoal = false;
	PatrolPauseRemaining = 1.0f;
	DisengageElapsed = 0.f;
	RetreatElapsed = 0.f;
	NavPath.Reset();
	CurrentVelocity = FVector::ZeroVector;

	SetActorLocationAndRotation(HomeLocation, FRotator(0.f, HomeYaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	AttackLockedDir = GetActorForwardVector().GetSafeNormal2D();
	PrevTickLocation = HomeLocation;
	PrevTickYaw = HomeYaw;
	SmoothedTurnRateDegPerSec = 0.f;

	RefreshCachedPlayers(GetSyncedTimeSeconds());
	RefreshEncounterScaling(true);

	UE_LOG(LogCalyx, Display, TEXT("ReachMachine[%s] reset epoch=%u hp=%d/%d players=%d"),
		DisplayName(), EncounterEpoch, CurrentHp, CurrentMaxHp, ScaledPlayerCount);

	EnterPhase(EReachMachinePhase::Patrol, 0.f, true);
}

// ============================================================================
// Replication Callbacks & Phase Transitions
// ============================================================================

void AReachMachine::OnRep_Kind()
{
	MachineKind = SanitizeReachKind(MachineKind);
	ApplyBreed();
}

void AReachMachine::OnRep_Hp(int32 /*OldHp*/)
{
}

void AReachMachine::OnRep_BrokenMask(uint8 /*OldBrokenMask*/)
{
}

void AReachMachine::OnRep_Phase(EReachMachinePhase OldPhase)
{
	if (OldPhase == EReachMachinePhase::Dead && CurrentPhase == EReachMachinePhase::Patrol)
	{
		CurrentVelocity = FVector::ZeroVector;
		SmoothedTurnRateDegPerSec = 0.f;
		PrevTickLocation = GetActorLocation();
		PrevTickYaw = GetActorRotation().Yaw;
	}

	FCalyxTelemetry::Event(GetWorld(), TEXT("saw_phase"), FString::Printf(
		TEXT("\"kind\":\"%s\",\"from\":\"%s\",\"to\":\"%s\",\"hp\":%d,\"broken\":%u,\"epoch\":%u"),
		KindTag(MachineKind), PhaseName(OldPhase), PhaseName(CurrentPhase),
		CurrentHp, static_cast<uint32>(RepBrokenMask), EncounterEpoch));
}

void AReachMachine::EnterPhase(EReachMachinePhase NewPhase, float DurationSeconds, bool bFromReset)
{
	const EReachMachinePhase OldPhase = CurrentPhase;
	CurrentPhase = NewPhase;
	if (HasAuthority() && (NewPhase == EReachMachinePhase::Dead || OldPhase == EReachMachinePhase::Dead))
		UHuntPlayerComponent::NotifyWreck(*this, EncounterEpoch, Participants);
	++PhaseSerial;
	PhaseStartServerTime = GetSyncedTimeSeconds();
	PhaseDuration = FMath::Max(0.f, DurationSeconds);
	bDidPhaseHit = false;
	AttackHitPlayers.Reset();

	if (NewPhase == EReachMachinePhase::Dead)
	{
		RootedUntil = 0.0;
		ThreatCue.Reset();
		CalyxThreat::ClearMarks(ActiveMarks, MarkCasters);
	}
	else if (NewPhase == EReachMachinePhase::Patrol)
	{
		bStampeding = false;
		RootedUntil = 0.0;
		CurrentTargetGuestId.Reset();
		ThreatCue.Reset();
	}

	if (NewPhase != EReachMachinePhase::PrimaryAttack)
	{
		bPendingPrimaryFollowup = false;
	}

	if (NewPhase == EReachMachinePhase::Dead
		|| NewPhase == EReachMachinePhase::Stagger
		|| NewPhase == EReachMachinePhase::Windup
		|| NewPhase == EReachMachinePhase::SecondaryWindup
		|| NewPhase == EReachMachinePhase::Cooldown
		|| NewPhase == EReachMachinePhase::Alert)
	{
		CurrentVelocity = FVector::ZeroVector;
		NavPath.Reset();
	}
	else if (NewPhase == EReachMachinePhase::PrimaryAttack || NewPhase == EReachMachinePhase::SecondaryAttack)
	{
		NavPath.Reset();
		AttackLockedDir = GetActorForwardVector().GetSafeNormal2D();
		if (AttackLockedDir.IsNearlyZero())
		{
			AttackLockedDir = FVector::ForwardVector;
		}
	}
	else if (NewPhase == EReachMachinePhase::Retreat)
	{
		RetreatElapsed = 0.f;
		RetreatRepathCooldown = 0.f;
		bHasRetreatGoal = false;
	}

	const bool bNotableTransition = bFromReset
		|| (OldPhase != NewPhase
			&& (NewPhase == EReachMachinePhase::Alert
				|| NewPhase == EReachMachinePhase::Windup
				|| NewPhase == EReachMachinePhase::SecondaryWindup
				|| NewPhase == EReachMachinePhase::Stagger
				|| NewPhase == EReachMachinePhase::Retreat
				|| NewPhase == EReachMachinePhase::Dead
				|| OldPhase == EReachMachinePhase::Dead));

	if (bNotableTransition)
	{
		UE_LOG(LogCalyx, Display, TEXT("ReachMachine[%s] phase %s -> %s (dur=%.2fs hp=%d/%d mask=0x%02x)"),
			DisplayName(), PhaseName(OldPhase), PhaseName(NewPhase), PhaseDuration,
			CurrentHp, CurrentMaxHp, static_cast<uint32>(RepBrokenMask));
	}

	FCalyxTelemetry::Event(GetWorld(), TEXT("phase"), FString::Printf(
		TEXT("\"kind\":\"%s\",\"from\":\"%s\",\"to\":\"%s\",\"hp\":%d,\"maxHp\":%d,\"broken\":%u,\"players\":%d,\"reset\":%d,\"epoch\":%u"),
		KindTag(MachineKind), PhaseName(OldPhase), PhaseName(NewPhase),
		CurrentHp, CurrentMaxHp, static_cast<uint32>(RepBrokenMask), ScaledPlayerCount, bFromReset ? 1 : 0, EncounterEpoch));

	// Every way of falling comes through here, a fuel rupture too.
	if (NewPhase == EReachMachinePhase::Dead && OldPhase != EReachMachinePhase::Dead)
		CalyxJobWorld::Credit(*this, Participants, ECalJobEvent::Kill, KindTag(MachineKind));
	ForceNetUpdate();
}

// ============================================================================
// Target Perception & Calm-Player Protection
// ============================================================================

bool AReachMachine::IsEligiblePlayer(const ACalyxCharacter* Candidate, float MaxDistFromHome, bool bAllowFitting) const
{
	if (!IsValid(Candidate) || Candidate->IsActorBeingDestroyed() || !Candidate->GetController() || !CalyxCombatStats::AllowsPlay(Candidate))
	{
		return false;
	}
	// Never aggro an absent / disconnected-hold player.
	if (const ACalyxPlayerState* PS = Candidate->GetPlayerState<ACalyxPlayerState>(); PS && PS->IsAway())
	{
		return false;
	}
	if (const UHuntPlayerComponent* HuntComp = Candidate->Hunt.Get())
	{
		if (HuntComp->IsDefeated() || HuntComp->IsInvulnerable())
		{
			return false;
		}
	}
	// Preserve calm players fitting at the workshop unless they already engaged us.
	if (!bAllowFitting && Candidate->Fitting && Candidate->Fitting->IsPreviewing() && !ThreatTable.HasThreat(ResolveGuestId(Candidate)))
	{
		return false;
	}
	return FVector::DistSquared2D(Candidate->GetActorLocation(), HomeLocation) <= FMath::Square(MaxDistFromHome);
}

bool AReachMachine::IsPlayerNoisyOrHostile(const ACalyxCharacter* Candidate, float Dist2D) const
{
	if (!IsValid(Candidate))
	{
		return false;
	}
	if (ThreatTable.HasThreat(ResolveGuestId(Candidate)))
	{
		return true;
	}
	if (Candidate->bSprinting || Candidate->IsDodging() || Candidate->bAiming)
	{
		return true;
	}
	if (const UCalyxCombatComponent* Combat = Candidate->Combat.Get())
	{
		if (Combat->Action() != ECalAction::None
			|| Combat->IsDrawing()
			|| Combat->IsGuarding()
			|| Combat->IsAiming())
		{
			return true;
		}
	}
	const float CloseIntrude = (MachineKind == ECalMachine::Sower)
		? MachineTune::SowerQuietIntrudeCm
		: MachineTune::FanearQuietIntrudeCm;
	return Dist2D <= CloseIntrude && Candidate->GetVelocity().Size2D() >= MachineTune::MinNoiseSpeedCmPerSec;
}

ACalyxCharacter* AReachMachine::FindProximityThreat(bool bRequireNoisy, float RadiusOverride) const
{
	const FCalMachine& Rules = Tuning;
	const float DetectRadius = RadiusOverride > 0.f ? RadiusOverride : Rules.DetectRadiusCm;
	const FVector MyLoc = GetActorLocation();

	ACalyxCharacter* Best = nullptr;
	float BestDist = DetectRadius;

	for (const TWeakObjectPtr<ACalyxCharacter>& WeakCandidate : CachedPlayers)
	{
		ACalyxCharacter* Candidate = WeakCandidate.Get();
		if (!IsEligiblePlayer(Candidate, Rules.LeashRadiusCm, false))
		{
			continue;
		}
		const float Dist = FVector::Dist2D(MyLoc, Candidate->GetActorLocation());
		if (Dist > BestDist)
		{
			continue;
		}
		if (bRequireNoisy && !IsPlayerNoisyOrHostile(Candidate, Dist))
		{
			continue;
		}
		BestDist = Dist;
		Best = Candidate;
	}
	return Best;
}

ACalyxCharacter* AReachMachine::SelectCombatTarget() const
{
	const FCalMachine& Rules = Tuning;
	const double Now = GetSyncedTimeSeconds();
	const FVector MyLoc = GetActorLocation();

	TArray<FCalyxThreatTable::FCandidate, TInlineAllocator<20>> Candidates;
	TArray<ACalyxCharacter*, TInlineAllocator<20>> CandidateActors;

	for (const TWeakObjectPtr<ACalyxCharacter>& WeakCandidate : CachedPlayers)
	{
		ACalyxCharacter* Candidate = WeakCandidate.Get();
		if (!IsValid(Candidate))
		{
			continue;
		}
		const FString GuestId = ResolveGuestId(Candidate);
		const bool bHasThreat = ThreatTable.HasThreat(GuestId);
		const bool bIsTaunter = (Now < TauntedUntil && !TauntedGuestId.IsEmpty() && GuestId == TauntedGuestId);
		if (!IsEligiblePlayer(Candidate, Rules.LeashRadiusCm, bHasThreat || bIsTaunter))
		{
			continue;
		}

		const float Dist = FVector::Dist2D(MyLoc, Candidate->GetActorLocation());
		// Do not pull uninvolved calm passersby just because another player disengaged.
		if (!bHasThreat && !bIsTaunter && !IsPlayerNoisyOrHostile(Candidate, Dist))
		{
			continue;
		}
		if (!bHasThreat && !bIsTaunter && Dist > Rules.DetectRadiusCm * 1.15f)
		{
			continue;
		}

		Candidates.Add(FCalyxThreatTable::FCandidate{ GuestId, Candidate->GetActorLocation() });
		CandidateActors.Add(Candidate);
	}

	const int32 BestIdx = ThreatTable.SelectTargetIndex(
		Candidates,
		MyLoc,
		TauntedGuestId,
		TauntedUntil,
		CurrentTargetGuestId,
		Now,
		18.f,
		0.03f);

	return CandidateActors.IsValidIndex(BestIdx) ? CandidateActors[BestIdx] : nullptr;
}

bool AReachMachine::HasClearAttackLOS(const ACalyxCharacter* Target) const
{
	const UWorld* World = GetWorld();
	if (!World || !IsValid(Target))
	{
		return false;
	}

	const FVector Origin = TargetCenter();
	const FVector TargetChest = Target->GetActorLocation() + FVector(0.f, 0.f, 36.f);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(ReachMachineLOS), false, this);
	Params.AddIgnoredActor(Target);

	FHitResult Hit;
	return !World->LineTraceSingleByChannel(Hit, Origin, TargetChest, ECC_Visibility, Params);
}

// ============================================================================
// Ground-Seated Sloped Locomotion & Herd Navigation
// ============================================================================

void AReachMachine::TurnToward(const FVector& TargetLocation, float TurnRateDegPerSec, float Dt)
{
	FVector ToTarget = TargetLocation - GetActorLocation();
	ToTarget.Z = 0.f;
	if (ToTarget.SizeSquared() < 1.f)
	{
		return;
	}
	TurnTowardDir(ToTarget, TurnRateDegPerSec, Dt);
}

void AReachMachine::TurnTowardDir(const FVector& DesiredDir2D, float TurnRateDegPerSec, float Dt)
{
	FVector Flat = DesiredDir2D;
	Flat.Z = 0.f;
	if (Flat.SizeSquared() < KINDA_SMALL_NUMBER || TurnRateDegPerSec <= 0.f || Dt <= 0.f)
	{
		return;
	}

	const float CurrentYaw = GetActorRotation().Yaw;
	const float DesiredYaw = Flat.Rotation().Yaw;
	const float DeltaYaw = FRotator::NormalizeAxis(DesiredYaw - CurrentYaw);
	const float MaxStep = TurnRateDegPerSec * Dt;
	const float NextYaw = CurrentYaw + FMath::Clamp(DeltaYaw, -MaxStep, MaxStep);
	SetActorRotation(FRotator(0.f, NextYaw, 0.f));
}

bool AReachMachine::StepPathToward(const FVector& Goal, float SpeedCmPerSec, float Dt, float StopDistanceCm)
{
	if (Dt <= KINDA_SMALL_NUMBER || SpeedCmPerSec <= 0.f)
	{
		CurrentVelocity = FVector::ZeroVector;
		return false;
	}

	const FVector OldLoc = GetActorLocation();
	const bool bMoved = NavPath.Step(*this, Goal, SpeedCmPerSec, Dt, StopDistanceCm, BodyRadiusCm());
	if (bMoved)
	{
		CurrentVelocity = (GetActorLocation() - OldLoc) / Dt;
		return true;
	}

	CurrentVelocity = FVector::ZeroVector;
	return false;
}

bool AReachMachine::StepLockedLine(const FVector& Dir2D, float SpeedCmPerSec, float Dt, float StopNearTargetCm)
{
	const UWorld* World = GetWorld();
	if (!World || Dt <= KINDA_SMALL_NUMBER || SpeedCmPerSec <= 0.f)
	{
		CurrentVelocity = FVector::ZeroVector;
		return false;
	}

	FVector Dir = Dir2D;
	Dir.Z = 0.f;
	if (!Dir.Normalize())
	{
		CurrentVelocity = FVector::ZeroVector;
		return false;
	}

	const FVector OldLoc = GetActorLocation();
	if (StopNearTargetCm > 0.f)
	{
		if (const ACalyxCharacter* Target = CurrentTarget.Get(); IsValid(Target))
		{
			const FVector ToTarget = Target->GetActorLocation() - OldLoc;
			if (ToTarget.Size2D() <= StopNearTargetCm && FVector::DotProduct(Dir, ToTarget.GetSafeNormal2D()) > 0.25)
			{
				CurrentVelocity = FVector::ZeroVector;
				return false;
			}
		}
	}

	const float SafeDt = FMath::Min(Dt, 0.1f);
	const float StepDist = SpeedCmPerSec * SafeDt;
	const FVector Candidate = OldLoc + Dir * StepDist;

	const FCalMachine& Rules = Tuning;
	if (FVector::Dist2D(Candidate, HomeLocation) > Rules.LeashRadiusCm)
	{
		CurrentVelocity = FVector::ZeroVector;
		return false;
	}

	FVector Grounded = Candidate;
	if (!ReachNavigation::SampleAuthoritativeGround(*World, Candidate, 75.f, 180.f, this, Grounded))
	{
		CurrentVelocity = FVector::ZeroVector;
		return false;
	}

	const float MaxDeltaZ = ReachNavigation::ComputeMaxStepDeltaZ(StepDist);
	if (FMath::Abs(Grounded.Z - OldLoc.Z) > MaxDeltaZ)
	{
		CurrentVelocity = FVector::ZeroVector;
		return false;
	}

	const float Radius = BodyRadiusCm();
	const bool bClear = ReachNavigation::IsReady(World)
		? ReachNavigation::HasClearNavSegment(*World, OldLoc, Grounded, Radius, this)
		: ReachNavigation::IsSweepClear(*World, OldLoc, Grounded, Radius, this);
	if (!bClear)
	{
		CurrentVelocity = FVector::ZeroVector;
		return false;
	}

	SetActorLocation(Grounded, false);
	CurrentVelocity = (Grounded - OldLoc) / SafeDt;
	return true;
}

bool AReachMachine::PickNextPatrolGoal(FVector& OutGoal) const
{
	const UWorld* World = GetWorld();
	if (!World || !ReachNavigation::IsReady(World))
	{
		return false;
	}

	if (!PatrolPoints.IsEmpty())
	{
		return ReachNavigation::ProjectToGround(*World, WestReach::Feet(PatrolPoints[WanderStep % PatrolPoints.Num()]), OutGoal, this, 180.f);
	}

	const FCalMachine& Rules = Tuning;
	const float WanderRadius = FMath::Min(Rules.ArenaRadiusCm * 0.55f, MachineKind == ECalMachine::Sower ? 680.f : 720.f);

	// For Sower herds, gently bias graze anchor toward nearby grazing herd mates while keeping spacing.
	FVector SearchOrigin = HomeLocation;
	if (MachineKind == ECalMachine::Sower)
	{
		FVector HerdSum = HomeLocation;
		int32 HerdCount = 1;
		for (const TWeakObjectPtr<AReachMachine>& WeakOther : GAuthorityMachines)
		{
			const AReachMachine* Other = WeakOther.Get();
			if (!IsValid(Other) || Other == this || Other->GetWorld() != World || Other->MachineKind != ECalMachine::Sower || Other->IsDead())
			{
				continue;
			}
			if (Other->CurrentPhase == EReachMachinePhase::Patrol
				&& FVector::Dist2D(HomeLocation, Other->GetActorLocation()) <= MachineTune::SowerHerdCohesionRadiusCm)
			{
				HerdSum += Other->GetActorLocation();
				++HerdCount;
			}
		}
		if (HerdCount > 1)
		{
			SearchOrigin = FMath::Lerp(HomeLocation, HerdSum / static_cast<float>(HerdCount), 0.35f);
		}
	}

	const FVector MyLoc = GetActorLocation();
	for (int32 Attempt = 0; Attempt < 4; ++Attempt)
	{
		FVector Candidate = FVector::ZeroVector;
		if (!ReachNavigation::FindRandomReachablePoint(*World, SearchOrigin, WanderRadius, Candidate, this))
		{
			continue;
		}
		if (FVector::Dist2D(Candidate, HomeLocation) > Rules.ArenaRadiusCm * 0.85f)
		{
			continue;
		}
		if (FVector::Dist2D(Candidate, MyLoc) < 180.f)
		{
			continue;
		}

		// Keep grazing Sowers neatly spaced so herd silhouettes read cleanly.
		bool bTooCloseToMate = false;
		if (MachineKind == ECalMachine::Sower)
		{
			for (const TWeakObjectPtr<AReachMachine>& WeakOther : GAuthorityMachines)
			{
				const AReachMachine* Other = WeakOther.Get();
				if (IsValid(Other) && Other != this && Other->GetWorld() == World && Other->MachineKind == ECalMachine::Sower && !Other->IsDead())
				{
					if (FVector::Dist2D(Candidate, Other->GetActorLocation()) < MachineTune::SowerHerdSpacingCm)
					{
						bTooCloseToMate = true;
						break;
					}
				}
			}
		}
		if (bTooCloseToMate)
		{
			continue;
		}

		OutGoal = Candidate;
		return true;
	}

	return false;
}

bool AReachMachine::PickRetreatGoal(const FVector& ThreatLoc, FVector& OutGoal) const
{
	const UWorld* World = GetWorld();
	if (!World || !ReachNavigation::IsReady(World))
	{
		return false;
	}

	const FCalMachine& Rules = Tuning;
	const FVector MyLoc = GetActorLocation();
	FVector AwayDir = (MyLoc - ThreatLoc).GetSafeNormal2D();
	if (Group && MachineKind == ECalMachine::Sower && !IsDegraded())
	{
		AwayDir = CalyxGroups::PartDirection(ThreatLoc, Group->Centre(MyLoc), MyLoc);
	}
	if (AwayDir.IsNearlyZero())
	{
		AwayDir = -GetActorForwardVector().GetSafeNormal2D();
		if (AwayDir.IsNearlyZero())
		{
			AwayDir = FVector::ForwardVector;
		}
	}

	const float FleeDist = IsDegraded() ? 820.f : 640.f;
	static constexpr float CandidateAnglesDeg[] = { 0.f, 40.f, -40.f, 80.f, -80.f, 120.f, -120.f };
	const float MaxHomeR = Rules.ArenaRadiusCm * 0.92f;

	FVector BestCandidate = FVector::ZeroVector;
	double BestScore = -1e12;

	for (const float AngleDeg : CandidateAnglesDeg)
	{
		const FVector RotDir = AwayDir.RotateAngleAxis(AngleDeg, FVector::UpVector);
		FVector Raw = MyLoc + RotDir * FleeDist;

		// Keep flee candidates inside the meadow arena around HomeLocation.
		FVector FromHome = Raw - HomeLocation;
		FromHome.Z = 0.f;
		if (FromHome.Size() > MaxHomeR)
		{
			Raw = HomeLocation + FromHome.GetSafeNormal() * MaxHomeR;
			Raw.Z = MyLoc.Z;
		}

		FVector Grounded = FVector::ZeroVector;
		if (!ReachNavigation::ProjectToGround(*World, Raw, Grounded, this, 180.f))
		{
			continue;
		}
		if (FVector::Dist2D(Grounded, MyLoc) < 160.f)
		{
			continue;
		}

		const double ThreatDist = FVector::Dist2D(Grounded, ThreatLoc);
		const double Score = ThreatDist - FMath::Abs(static_cast<double>(AngleDeg)) * 1.6;
		if (Score > BestScore)
		{
			BestScore = Score;
			BestCandidate = Grounded;
		}
	}

	if (BestScore > -1e11)
	{
		OutGoal = BestCandidate;
		return true;
	}

	// Fallback: random reachable meadow point furthest from ThreatLoc.
	for (int32 Attempt = 0; Attempt < 3; ++Attempt)
	{
		FVector Candidate = FVector::ZeroVector;
		if (ReachNavigation::FindRandomReachablePoint(*World, HomeLocation, MaxHomeR, Candidate, this))
		{
			const double Score = FVector::Dist2D(Candidate, ThreatLoc);
			if (Score > BestScore)
			{
				BestScore = Score;
				BestCandidate = Candidate;
			}
		}
	}

	if (BestScore > -1e11)
	{
		OutGoal = BestCandidate;
		return true;
	}
	return false;
}

void AReachMachine::NotifySowerHerdScatter(const FVector& DisturbanceLoc)
{
	if (MachineKind != ECalMachine::Sower)
	{
		return;
	}
	if (Group)
	{
		// Everyone in the herd hears, however far apart they graze. A blow has raised its own alarm already.
		if (CurrentPhase == EReachMachinePhase::Alert && !bProvoked) SeenAlarm = Group->Raise(CurrentTarget.Get(), DisturbanceLoc);
		return;
	}

	const UWorld* MyWorld = GetWorld();
	const FVector MyLoc = GetActorLocation();
	const double NotifyRadiusSq = FMath::Square(static_cast<double>(MachineTune::SowerHerdNotifyRadiusCm));
	for (const TWeakObjectPtr<AReachMachine>& WeakOther : GAuthorityMachines)
	{
		AReachMachine* Other = WeakOther.Get();
		if (!IsValid(Other) || Other == this || Other->GetWorld() != MyWorld || Other->MachineKind != ECalMachine::Sower || Other->IsDead())
		{
			continue;
		}
		if (Other->CurrentPhase == EReachMachinePhase::Patrol
			&& FVector::DistSquared2D(MyLoc, Other->GetActorLocation()) <= NotifyRadiusSq)
		{
			Other->ServerAlertFromHerd(DisturbanceLoc);
		}
	}
}

void AReachMachine::ServerAlertFromHerd(const FVector& DisturbanceLoc)
{
	if (!HasAuthority() || IsDead() || MachineKind != ECalMachine::Sower || CurrentPhase != EReachMachinePhase::Patrol)
	{
		return;
	}
	LastDisturbanceLocation = DisturbanceLoc;
	bHasRetreatGoal = false;
	RetreatRepathCooldown = 0.f;
	EnterPhase(EReachMachinePhase::Retreat, 0.f);
}

// ============================================================================
// Attack Hit Resolution (Facing, Obstruction, Multiplayer, Dodge & Shield)
// ============================================================================

void AReachMachine::PerformPrimaryAttackHit()
{
	const FCalMachine& Rules = Tuning;
	if (!CalyxMachines::IsAttackAvailable(Rules.Primary, RepBrokenMask))
	{
		return;
	}
	const bool bIsCharge = (MachineKind == ECalMachine::Sower);
	// Fanear Focused Pulse uses strict directional cone; Sower Plow Charge allows close frontal contact & hits each player once.
	DeliverConeDamage(Rules.Primary, 1, AttackLockedDir, bIsCharge, bIsCharge);
}

void AReachMachine::PerformSecondaryAttackHit()
{
	const FCalMachine& Rules = Tuning;
	if (!CalyxMachines::IsAttackAvailable(Rules.Secondary, RepBrokenMask))
	{
		return;
	}
	DeliverConeDamage(Rules.Secondary, 2, AttackLockedDir, true, true);
}

void AReachMachine::DeliverConeDamage(
	const FCalMachineAttack& Attack,
	int32 AttackIndex,
	const FVector& AttackDir2D,
	bool bAllowCloseFrontFallback,
	bool bSingleHitPerPlayer)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World || Attack.Damage <= 0 || Attack.ReachCm <= 0.f)
	{
		return;
	}

	const int32 Damage = bStampeding ? CalyxMachines::ScaleByGap(Attack.Damage, Tuning.StampedeDamage) : Attack.Damage;
	const FVector MyLoc = GetActorLocation();
	const FVector Origin = TargetCenter();
	const FVector Forward = AttackDir2D.IsNearlyZero() ? GetActorForwardVector().GetSafeNormal2D() : AttackDir2D.GetSafeNormal2D();
	const float MinCos = FMath::Cos(FMath::DegreesToRadians(Attack.HalfAngleDeg));
	const float CloseFallbackCm = BodyRadiusCm() + 30.f;

	// Deterministic player order for reproducible multiplayer combat (no heap allocation).
	TArray<ACalyxCharacter*, TInlineAllocator<20>> Targets;
	for (const TWeakObjectPtr<ACalyxCharacter>& WeakPlayer : CachedPlayers)
	{
		if (ACalyxCharacter* Player = WeakPlayer.Get(); IsValid(Player) && !Player->IsActorBeingDestroyed())
		{
			Targets.Add(Player);
		}
	}
	Targets.Sort([](const ACalyxCharacter& A, const ACalyxCharacter& B)
	{
		if (A.Seat != B.Seat)
		{
			return A.Seat < B.Seat;
		}
		return A.GetFName().FastLess(B.GetFName());
	});

	for (ACalyxCharacter* Player : Targets)
	{
		if (!IsValid(Player) || !Player->GetController() || !CalyxCombatStats::AllowsPlay(Player))
		{
			continue;
		}
		if (bSingleHitPerPlayer && AttackHitPlayers.Contains(TWeakObjectPtr<ACalyxCharacter>(Player)))
		{
			continue;
		}
		if (const ACalyxPlayerState* PS = Player->GetPlayerState<ACalyxPlayerState>(); PS && PS->IsAway())
		{
			continue;
		}
		if (Player->Fitting && Player->Fitting->IsPreviewing() && !ThreatTable.HasThreat(ResolveGuestId(Player)))
		{
			continue;
		}

		UHuntPlayerComponent* HuntComp = Player->Hunt.Get();
		if (!HuntComp || HuntComp->IsDefeated() || HuntComp->IsInvulnerable())
		{
			continue;
		}

		const FVector PlayerLoc = Player->GetActorLocation();
		const float DeltaZ = static_cast<float>(PlayerLoc.Z - MyLoc.Z);
		if (DeltaZ > MachineTune::MaxVerticalAttackDeltaUpCm || -DeltaZ > MachineTune::MaxVerticalAttackDeltaDownCm)
		{
			continue;
		}

		FVector ToPlayer = PlayerLoc - MyLoc;
		ToPlayer.Z = 0.f;
		const float Dist = static_cast<float>(ToPlayer.Size());
		if (Dist > Attack.ReachCm)
		{
			continue;
		}

		const float CosAngle = Dist > 1.f ? static_cast<float>(FVector::DotProduct(Forward, ToPlayer / Dist)) : 1.f;
		const bool bCloseFront = bAllowCloseFrontFallback && (Dist <= CloseFallbackCm && CosAngle >= 0.2f);
		if (CosAngle < MinCos && !bCloseFront)
		{
			continue;
		}

		// Obstruction check: walls, rocks, pillars, and terrain crests block both pulse and lunge/charge hits.
		if (!HasClearAttackLOS(Player))
		{
			continue;
		}

		if (bSingleHitPerPlayer)
		{
			AttackHitPlayers.Add(TWeakObjectPtr<ACalyxCharacter>(Player));
		}

		if (Player->IsEvadingDamage())
		{
			FCalyxTelemetry::Event(World, TEXT("evade"), FString::Printf(
				TEXT("\"kind\":\"%s\",\"who\":\"%s\",\"attack\":\"%s\",\"epoch\":%u"),
				KindTag(MachineKind), *PlayerTag(Player), Attack.Name, EncounterEpoch));
			continue;
		}

		const bool bGuarding = Player->Combat && Player->Combat->IsGuarding();
		// Routes through UHuntPlayerComponent -> UCalyxCombatComponent::Mitigate (handles Kinetic Shield, Taunt Shield, Aegis Dome).
		HuntComp->ServerApplyDamage(Damage, Origin, this, AttackIndex);
		if (bGuarding && IsEngaged() && !HuntComp->IsDefeated())
		{
			const FCalGearStats GuardStats = CalyxCombatStats::StatsFor(Player, ECalyxWeapon::Spear);
			const float GuardThreat = CalyxThreat::ComputeGuardBlockThreat(Damage, GuardStats.ThreatScale);
			ThreatTable.RecordGuardBlock(ResolveGuestId(Player), GuardThreat, GetSyncedTimeSeconds());
			SyncThreatCue();
		}
	}
}

// ============================================================================
// Server AI State Machine
// ============================================================================

void AReachMachine::ServerTickAI(float Dt)
{
	const double Now = GetSyncedTimeSeconds();
	const float Elapsed = static_cast<float>(Now - PhaseStartServerTime);
	const FCalMachine& Rules = Tuning;

	if (CurrentPhase == EReachMachinePhase::Dead)
	{
		CurrentVelocity = FVector::ZeroVector;
		TryReturn();
		return;
	}

	// Throttled player perception refresh (zero per-frame global actor scans).
	PerceptionCooldown -= Dt;
	if (PerceptionCooldown <= 0.f)
	{
		PerceptionCooldown = MachineTune::PerceptionIntervalSec;
		RefreshCachedPlayers(Now);
		ThreatTable.PruneExpiredThreat(Now, static_cast<double>(CalyxThreat::ThreatHoldGraceSec));
		if (IsEngaged())
		{
			for (const TWeakObjectPtr<ACalyxCharacter>& WeakPlayer : CachedPlayers)
			{
				const ACalyxCharacter* Player = WeakPlayer.Get();
				if (IsEligiblePlayer(Player, Rules.LeashRadiusCm, true))
				{
					ThreatTable.MarkActive(ResolveGuestId(Player), Now);
				}
			}
			SyncThreatCue();
		}
	}

	// One-shot fuel fuse detonation check while alive (works across Retreat/Stagger/etc.).
	if (Elements.TryConsumeFuelExplosion(Now))
	{
		HandleFuelExplosion(Now);
		if (IsDead())
		{
			return;
		}
	}

	// Periodic encounter scaling refresh (freely adjusts pre-pull; scales up only in combat).
	ScalingCheckCooldown -= Dt;
	if (ScalingCheckCooldown <= 0.f)
	{
		ScalingCheckCooldown = MachineTune::ScalingIntervalSec;
		const bool bPristineIdle = (CurrentPhase == EReachMachinePhase::Patrol)
			&& (CurrentHp == CurrentMaxHp)
			&& (RepBrokenMask == 0)
			&& (Participants.Num() == 0)
			&& !bProvoked;
		if (bPristineIdle)
		{
			RefreshEncounterScaling(true);
		}
		else if (IsEngaged())
		{
			RefreshEncounterScaling(false);
		}
	}

	AnswerAlarm();

	switch (CurrentPhase)
	{
	case EReachMachinePhase::Patrol:
	{
		// Cleanly heal and reset after disengaging out of combat for PatrolHealGraceSec.
		if (Participants.Num() > 0 || bProvoked || CurrentHp < CurrentMaxHp || RepBrokenMask != 0)
		{
			DisengageElapsed += Dt;
			if (DisengageElapsed >= Rules.PatrolHealGraceSec)
			{
				++EncounterEpoch;
				if (EncounterEpoch == 0)
				{
					EncounterEpoch = 1;
				}
				++BurnSerial;
				RepBrokenMask = 0;
				Elements.Reset();
				ExposedUntil = 0.0;
				TauntedUntil = 0.0;
				RootedUntil = 0.0;
				TauntedGuestId.Reset();
				CurrentTargetGuestId.Reset();
				FuelIgniter.Reset();
				FuelIgniterGuestId.Reset();
				Participants.Reset();
				ThreatTable.Reset();
				ThreatCue.Reset();
				CalyxThreat::ClearMarks(ActiveMarks, MarkCasters);
				bProvoked = false;
				DisengageElapsed = 0.f;
				RefreshEncounterScaling(true);
				UE_LOG(LogCalyx, Display, TEXT("ReachMachine[%s] disengage reset epoch=%u hp=%d/%d"),
					DisplayName(), EncounterEpoch, CurrentHp, CurrentMaxHp);
			}
		}

		// Detect noisy approach (preserves calm players walking to training/workshop/relay).
		if (ACalyxCharacter* Noisy = bCalm ? nullptr : FindProximityThreat(true))
		{
			CurrentTarget = Noisy;
			CurrentTargetGuestId = ResolveGuestId(Noisy);
			LastDisturbanceLocation = Noisy->GetActorLocation();
			DisengageElapsed = 0.f;

			if (MachineKind == ECalMachine::Fanear)
			{
				EnterPhase(EReachMachinePhase::Alert, MachineTune::FanearAlertDurationSec);
			}
			else
			{
				// Sower briefly alerts then scatters with herd away from disturbance.
				EnterPhase(EReachMachinePhase::Alert, MachineTune::SowerAlertDurationSec);
			}
			return;
		}

		if (PatrolPauseRemaining > 0.f)
		{
			PatrolPauseRemaining -= Dt;
			CurrentVelocity = FVector::ZeroVector;
			return;
		}

		if (!bHasPatrolGoal)
		{
			++WanderStep;
			bHasPatrolGoal = PickNextPatrolGoal(PatrolGoal);
			if (!bHasPatrolGoal)
			{
				PatrolPauseRemaining = 0.6f;
				CurrentVelocity = FVector::ZeroVector;
				return;
			}
		}

		const FVector MyLoc = GetActorLocation();
		if (FVector::Dist2D(MyLoc, PatrolGoal) <= 55.f)
		{
			bHasPatrolGoal = false;
			NavPath.Reset();
			const float PauseJitter = 0.75f + 0.5f * DeterministicUnit(WanderSalt, WanderStep + 19u);
			PatrolPauseRemaining = Rules.PatrolPauseSec * PauseJitter;
			CurrentVelocity = FVector::ZeroVector;
			return;
		}

		const bool bMoved = StepPathToward(PatrolGoal, Rules.PatrolSpeedCmPerSec, Dt, 45.f);
		if (bMoved)
		{
			TurnTowardDir(NavPath.GetLastMoveDirection(), Rules.PatrolTurnDegPerSec, Dt);
		}
		else if (NavPath.IsBlocked())
		{
			bHasPatrolGoal = false;
			NavPath.Reset();
			PatrolPauseRemaining = 0.8f;
		}
		break;
	}

	case EReachMachinePhase::Alert:
	{
		CurrentVelocity = FVector::ZeroVector;
		ACalyxCharacter* Target = CurrentTarget.Get();
		if (!IsEligiblePlayer(Target, Rules.LeashRadiusCm, false))
		{
			Target = FindProximityThreat(true, Rules.DetectRadiusCm * 1.15f);
			CurrentTarget = Target;
			CurrentTargetGuestId = ResolveGuestId(Target);
		}

		if (Target)
		{
			LastDisturbanceLocation = Target->GetActorLocation();
			TurnToward(LastDisturbanceLocation, Rules.ChaseTurnDegPerSec, Dt);
		}

		if (Elapsed < PhaseDuration)
		{
			return;
		}

		// Re-check whether the threat is still pressing/noisy; calm passersby are left alone.
		if (!Target)
		{
			CurrentTarget.Reset();
			CurrentTargetGuestId.Reset();
			EnterPhase(EReachMachinePhase::Patrol, 0.f);
			return;
		}

		const float Dist = FVector::Dist2D(GetActorLocation(), Target->GetActorLocation());
		const bool bStillPressing = (Dist <= Rules.DetectRadiusCm * 1.1f) && IsPlayerNoisyOrHostile(Target, Dist);

		if (MachineKind == ECalMachine::Fanear)
		{
			if (!bStillPressing && !bProvoked)
			{
				CurrentTarget.Reset();
				CurrentTargetGuestId.Reset();
				EnterPhase(EReachMachinePhase::Patrol, 0.f);
				return;
			}
			if (Group && !bProvoked) SeenAlarm = Group->Raise(Target, LastDisturbanceLocation);
			EnterPhase(EReachMachinePhase::Chase, 0.f);
			SyncThreatCue(Target);
			return;
		}

		// Sower: scatter away from disturbance (and warn grazing herd mates) unless provoked.
		if (!bStillPressing && !bProvoked)
		{
			CurrentTarget.Reset();
			CurrentTargetGuestId.Reset();
			EnterPhase(EReachMachinePhase::Patrol, 0.f);
			return;
		}
		NotifySowerHerdScatter(LastDisturbanceLocation);
		if (bProvoked && !(Rules.bFleeWhenDegraded && IsDegraded()))
		{
			EnterPhase(EReachMachinePhase::Chase, 0.f);
			SyncThreatCue(Target);
		}
		else
		{
			EnterPhase(EReachMachinePhase::Retreat, 0.f);
		}
		break;
	}

	case EReachMachinePhase::Chase:
	{
		// Degraded Sower never chases; flee immediately.
		if (Rules.bFleeWhenDegraded && IsDegraded())
		{
			EnterPhase(EReachMachinePhase::Retreat, 0.f);
			return;
		}

		ACalyxCharacter* Target = SelectCombatTarget();
		CurrentTarget = Target;
		if (!Target)
		{
			CurrentTargetGuestId.Reset();
			SyncThreatCue(nullptr);
			DisengageElapsed += Dt;
			if (DisengageElapsed >= Rules.DisengageSec)
			{
				DisengageElapsed = 0.f;
				bHasPatrolGoal = false;
				EnterPhase(EReachMachinePhase::Patrol, 0.f);
				return;
			}
			// Drift back toward HomeLocation while waiting for returning players.
			if (Now >= RootedUntil && FVector::Dist2D(GetActorLocation(), HomeLocation) > 100.f)
			{
				if (StepPathToward(HomeLocation, Rules.PatrolSpeedCmPerSec, Dt, 80.f))
				{
					TurnTowardDir(NavPath.GetLastMoveDirection(), Rules.PatrolTurnDegPerSec, Dt);
				}
			}
			else
			{
				CurrentVelocity = FVector::ZeroVector;
			}
			return;
		}

		const FString NewTargetId = ResolveGuestId(Target);
		if (NewTargetId != CurrentTargetGuestId)
		{
			CurrentTargetGuestId = NewTargetId;
			SyncThreatCue(Target);
		}

		DisengageElapsed = 0.f;
		const FVector MyLoc = GetActorLocation();
		const FVector TargetLoc = Target->GetActorLocation();
		LastDisturbanceLocation = TargetLoc;

		FVector ToTarget = TargetLoc - MyLoc;
		ToTarget.Z = 0.f;
		const float Dist = static_cast<float>(ToTarget.Size());
		const float FacingDot = Dist > 1.f
			? static_cast<float>(FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), ToTarget / Dist))
			: 1.f;

		const bool bCanPrimary = CalyxMachines::IsAttackAvailable(Rules.Primary, RepBrokenMask);
		const bool bCanSecondary = CalyxMachines::IsAttackAvailable(Rules.Secondary, RepBrokenMask);

		// Choose active engage attack: Fanear prefers Focused Pulse while both fans intact, Close Lunge when degraded.
		const FCalMachineAttack* ActiveAtk = bCanPrimary ? &Rules.Primary : (bCanSecondary ? &Rules.Secondary : nullptr);
		const bool bUsingPrimary = bCanPrimary;

		if (ActiveAtk)
		{
			const float EngageCos = FMath::Cos(FMath::DegreesToRadians(ActiveAtk->EngageHalfAngleDeg));
			const bool bInRange = (Dist <= ActiveAtk->EngageRangeCm);
			const bool bInFacing = (FacingDot >= EngageCos);
			const bool bRootBlocksCharge = (Now < RootedUntil) && (ActiveAtk->LungeSpeedCmPerSec > 0.f);

			if (bInRange && bInFacing && !bRootBlocksCharge && HasClearAttackLOS(Target))
			{
				if (Group && !Group->TryWindup(Now, Rules.GroupWindupGapSec))
				{
					CurrentVelocity = FVector::ZeroVector;
					TurnToward(TargetLoc, Rules.ChaseTurnDegPerSec, Dt);
					return;
				}
				if (bUsingPrimary)
				{
					EnterPhase(EReachMachinePhase::Windup, ActiveAtk->WindupSec);
				}
				else
				{
					EnterPhase(EReachMachinePhase::SecondaryWindup, ActiveAtk->WindupSec);
				}
				return;
			}

			// Clamp chase goal inside ArenaRadiusCm so machine stays grounded in its valley zone.
			FVector ChaseGoal = TargetLoc;
			FVector GoalOffset = ChaseGoal - HomeLocation;
			GoalOffset.Z = 0.f;
			if (GoalOffset.Size() > Rules.ArenaRadiusCm)
			{
				ChaseGoal = HomeLocation + GoalOffset.GetSafeNormal() * Rules.ArenaRadiusCm;
				ChaseGoal.Z = TargetLoc.Z;
			}

			const float DesiredStop = bUsingPrimary && MachineKind == ECalMachine::Fanear
				? FMath::Max(Rules.MinStandoffCm, ActiveAtk->EngageRangeCm * 0.72f)
				: Rules.MinStandoffCm;

			if (Now < RootedUntil)
			{
				CurrentVelocity = FVector::ZeroVector;
				TurnToward(TargetLoc, Rules.ChaseTurnDegPerSec, Dt);
			}
			else if (Dist > DesiredStop || !HasClearAttackLOS(Target))
			{
				const float StopDist = HasClearAttackLOS(Target) ? DesiredStop : Rules.MinStandoffCm;
				const bool bMoved = StepPathToward(ChaseGoal, Rules.ChaseSpeedCmPerSec, Dt, StopDist);
				if (bMoved && Dist > 220.f)
				{
					TurnTowardDir(NavPath.GetLastMoveDirection(), Rules.ChaseTurnDegPerSec, Dt);
				}
				else
				{
					TurnToward(TargetLoc, Rules.ChaseTurnDegPerSec, Dt);
				}
			}
			else
			{
				CurrentVelocity = FVector::ZeroVector;
				TurnToward(TargetLoc, Rules.ChaseTurnDegPerSec, Dt);
			}
		}
		else
		{
			CurrentVelocity = FVector::ZeroVector;
			TurnToward(TargetLoc, Rules.ChaseTurnDegPerSec, Dt);
		}
		break;
	}

	case EReachMachinePhase::Windup:
	{
		CurrentVelocity = FVector::ZeroVector;

		// Safety: if the primary attack became disabled mid-windup (e.g. Fan or Plow torn off), abort immediately.
		if (!CalyxMachines::IsAttackAvailable(Rules.Primary, RepBrokenMask))
		{
			EnterPhase((Rules.bFleeWhenDegraded && IsDegraded()) ? EReachMachinePhase::Retreat : EReachMachinePhase::Cooldown, Rules.CooldownDegradedSec);
			return;
		}

		if (Elapsed < PhaseDuration * Rules.Primary.WindupTrackFraction)
		{
			if (ACalyxCharacter* Target = CurrentTarget.Get(); IsEligiblePlayer(Target, Rules.LeashRadiusCm, true))
			{
				TurnToward(Target->GetActorLocation(), Rules.WindupTurnDegPerSec, Dt);
			}
		}

		if (Elapsed >= PhaseDuration && (!Group || Group->TryRelease(Now, Rules.GroupWindupGapSec)))
		{
			EnterPhase(EReachMachinePhase::PrimaryAttack, Rules.Primary.DurationSec);
			// Fanear follows an intact Focused Pulse with a short lunge down the same locked line.
			bPendingPrimaryFollowup = (MachineKind == ECalMachine::Fanear)
				&& CalyxMachines::IsAttackAvailable(Rules.Secondary, RepBrokenMask);
		}
		break;
	}

	case EReachMachinePhase::PrimaryAttack:
	{
		if (!CalyxMachines::IsAttackAvailable(Rules.Primary, RepBrokenMask))
		{
			EnterPhase((Rules.bFleeWhenDegraded && IsDegraded()) ? EReachMachinePhase::Retreat : EReachMachinePhase::Cooldown, Rules.CooldownDegradedSec);
			return;
		}

		if (MachineKind == ECalMachine::Fanear)
		{
			// Focused Pulse: stationary directional discharge at HitTimeSec on clear LOS.
			CurrentVelocity = FVector::ZeroVector;
			if (!bDidPhaseHit && Elapsed >= Rules.Primary.HitTimeSec)
			{
				bDidPhaseHit = true;
				PerformPrimaryAttackHit();
			}

			if (Elapsed >= PhaseDuration)
			{
				const ACalyxCharacter* Target = CurrentTarget.Get();
				const bool bTargetNearLine = IsEligiblePlayer(Target, Rules.LeashRadiusCm, true)
					&& FVector::Dist2D(GetActorLocation(), Target->GetActorLocation()) <= MachineTune::FanearFollowupMaxDistCm;
				if (bPendingPrimaryFollowup && bTargetNearLine && Now >= RootedUntil)
				{
					EnterPhase(EReachMachinePhase::SecondaryAttack, Rules.Secondary.DurationSec);
				}
				else
				{
					EnterPhase(EReachMachinePhase::Cooldown, Rules.CooldownPrimarySec);
				}
			}
		}
		else
		{
			// Sower Plow Charge: commit down the locked line over 0.85s (braking over final 15%).
			const float ChargeFrac = PhaseDuration > KINDA_SMALL_NUMBER ? (Elapsed / PhaseDuration) : 1.f;
			const float SpeedScale = ChargeFrac < 0.80f ? 1.0f : FMath::Clamp(1.0f - (ChargeFrac - 0.80f) / 0.20f, 0.f, 1.f);
			const bool bStepped = StepLockedLine(AttackLockedDir, Rules.Primary.LungeSpeedCmPerSec * SpeedScale, Dt, 0.f);

			if (Elapsed >= 0.08f && ChargeFrac <= 0.85f)
			{
				PerformPrimaryAttackHit();
			}

			// Stop early into readable recovery if charge slams into a solid wall.
			if (!bStepped && Elapsed > 0.22f && SpeedScale > 0.2f)
			{
				EnterPhase(EReachMachinePhase::Cooldown, Rules.CooldownPrimarySec);
				return;
			}

			if (Elapsed >= PhaseDuration)
			{
				EnterPhase(EReachMachinePhase::Cooldown, Rules.CooldownPrimarySec);
			}
		}
		break;
	}

	case EReachMachinePhase::SecondaryWindup:
	{
		CurrentVelocity = FVector::ZeroVector;
		if (Elapsed < PhaseDuration * Rules.Secondary.WindupTrackFraction)
		{
			if (ACalyxCharacter* Target = CurrentTarget.Get(); IsEligiblePlayer(Target, Rules.LeashRadiusCm, true))
			{
				TurnToward(Target->GetActorLocation(), Rules.WindupTurnDegPerSec, Dt);
			}
		}
		if (Elapsed >= PhaseDuration)
		{
			EnterPhase(EReachMachinePhase::SecondaryAttack, Rules.Secondary.DurationSec);
		}
		break;
	}

	case EReachMachinePhase::SecondaryAttack:
	{
		// Fanear Close Lunge (0.55s down locked line).
		const float LungeFrac = PhaseDuration > KINDA_SMALL_NUMBER ? (Elapsed / PhaseDuration) : 1.f;
		if (LungeFrac < 0.78f && Now >= RootedUntil)
		{
			StepLockedLine(AttackLockedDir, Rules.Secondary.LungeSpeedCmPerSec, Dt, MachineTune::FanearLungeStandoffCm * Rules.Size);
		}
		else
		{
			CurrentVelocity = FVector::ZeroVector;
		}

		if (!bDidPhaseHit && Elapsed >= Rules.Secondary.HitTimeSec)
		{
			bDidPhaseHit = true;
			PerformSecondaryAttackHit();
		}

		if (Elapsed >= PhaseDuration)
		{
			const float Cd = IsDegraded() ? Rules.CooldownDegradedSec : Rules.CooldownPrimarySec;
			EnterPhase(EReachMachinePhase::Cooldown, Cd);
		}
		break;
	}

	case EReachMachinePhase::Cooldown:
	{
		CurrentVelocity = FVector::ZeroVector;
		if (ACalyxCharacter* Target = CurrentTarget.Get(); IsEligiblePlayer(Target, Rules.LeashRadiusCm, true))
		{
			TurnToward(Target->GetActorLocation(), Rules.CooldownTurnDegPerSec, Dt);
		}

		if (Elapsed >= PhaseDuration)
		{
			// One charge each, then a stampeding herd keeps running.
			if (bStampeding || (Rules.bFleeWhenDegraded && IsDegraded()))
			{
				bStampeding = false;
				EnterPhase(EReachMachinePhase::Retreat, 0.f);
			}
			else
			{
				EnterPhase(EReachMachinePhase::Chase, 0.f);
			}
		}
		break;
	}

	case EReachMachinePhase::Stagger:
	{
		CurrentVelocity = FVector::ZeroVector;
		if (Elapsed >= PhaseDuration)
		{
			if (Rules.bFleeWhenDegraded && IsDegraded())
			{
				EnterPhase(EReachMachinePhase::Retreat, 0.f);
			}
			else
			{
				EnterPhase(EReachMachinePhase::Chase, 0.f);
			}
		}
		break;
	}

	case EReachMachinePhase::Retreat:
	{
		// Sower scatter (unprovoked) or panic retreat (plow removed, exposing fuel cartridge).
		RetreatElapsed += Dt;
		RetreatRepathCooldown -= Dt;

		const bool bDegradedFlee = Rules.bFleeWhenDegraded && IsDegraded();
		ACalyxCharacter* Threat = SelectCombatTarget();
		if (!Threat)
		{
			Threat = FindProximityThreat(true, Rules.DetectRadiusCm * 1.25f);
		}

		if (Threat)
		{
			LastDisturbanceLocation = Threat->GetActorLocation();
			DisengageElapsed = 0.f;

			// Cornered unprovoked Sower with intact plow defends itself if aggressively pressed.
			if (!bDegradedFlee && CalyxMachines::IsAttackAvailable(Rules.Primary, RepBrokenMask))
			{
				const float ThreatDist = FVector::Dist2D(GetActorLocation(), LastDisturbanceLocation);
				if (ThreatDist <= MachineTune::SowerCornerChargeCm
					&& IsPlayerNoisyOrHostile(Threat, ThreatDist)
					&& (NavPath.IsBlocked() || FVector::Dist2D(GetActorLocation(), HomeLocation) >= Rules.ArenaRadiusCm * 0.85f))
				{
					bProvoked = true;
					CurrentTarget = Threat;
					CurrentTargetGuestId = ResolveGuestId(Threat);
					EnterPhase(EReachMachinePhase::Chase, 0.f);
					SyncThreatCue(Threat);
					return;
				}
			}
		}
		else
		{
			DisengageElapsed += Dt;
			const float CalmReturnSec = bDegradedFlee ? Rules.DisengageSec : MachineTune::SowerScatterDurationSec;
			if (DisengageElapsed >= CalmReturnSec || (!bDegradedFlee && RetreatElapsed >= MachineTune::SowerScatterDurationSec))
			{
				DisengageElapsed = 0.f;
				bHasPatrolGoal = false;
				CurrentTarget.Reset();
				CurrentTargetGuestId.Reset();
				EnterPhase(EReachMachinePhase::Patrol, 0.f);
				return;
			}
		}

		if (Now < RootedUntil)
		{
			CurrentVelocity = FVector::ZeroVector;
			break;
		}

		const FVector MyLoc = GetActorLocation();
		const bool bReachedGoal = bHasRetreatGoal && (FVector::Dist2D(MyLoc, RetreatGoal) <= 75.f);
		if (!bHasRetreatGoal || bReachedGoal || NavPath.IsBlocked() || (Threat && RetreatRepathCooldown <= 0.f))
		{
			RetreatRepathCooldown = 0.65f;
			bHasRetreatGoal = PickRetreatGoal(LastDisturbanceLocation, RetreatGoal);
		}

		if (bHasRetreatGoal)
		{
			const float FleeSpeed = Rules.RetreatSpeedCmPerSec > 0.f
				? (bDegradedFlee ? Rules.RetreatSpeedCmPerSec : Rules.RetreatSpeedCmPerSec * MachineTune::SowerScatterSpeedScale)
				: Rules.ChaseSpeedCmPerSec;
			if (StepPathToward(RetreatGoal, FleeSpeed, Dt, 55.f))
			{
				TurnTowardDir(NavPath.GetLastMoveDirection(), Rules.ChaseTurnDegPerSec, Dt);
			}
			else
			{
				CurrentVelocity = FVector::ZeroVector;
			}
		}
		else
		{
			CurrentVelocity = FVector::ZeroVector;
		}
		break;
	}

	default:
		break;
	}
}

// ============================================================================
// Tick & Kinematics Smoothing
// ============================================================================

void AReachMachine::UpdateKinematicsFeedback(float Dt)
{
	const FVector NowLoc = GetActorLocation();
	const float NowYaw = GetActorRotation().Yaw;

	if (Dt > KINDA_SMALL_NUMBER)
	{
		if (!HasAuthority())
		{
			const FVector Delta = NowLoc - PrevTickLocation;
			if (Delta.SizeSquared() < FMath::Square(450.f))
			{
				const FVector MeasuredVel = Delta / Dt;
				CurrentVelocity = FMath::VInterpTo(CurrentVelocity, IsDead() ? FVector::ZeroVector : MeasuredVel, Dt, 14.f);
			}
			else
			{
				CurrentVelocity = FVector::ZeroVector;
			}
		}

		const float DeltaYaw = FRotator::NormalizeAxis(NowYaw - PrevTickYaw);
		const float RawTurnRate = IsDead() ? 0.f : FMath::Clamp(DeltaYaw / Dt, -400.f, 400.f);
		SmoothedTurnRateDegPerSec = FMath::FInterpTo(SmoothedTurnRateDegPerSec, RawTurnRate, Dt, 12.f);
	}

	PrevTickLocation = NowLoc;
	PrevTickYaw = NowYaw;
}

void AReachMachine::Tick(float Dt)
{
	Super::Tick(Dt);

	if (HasAuthority())
	{
		ServerTickAI(Dt);
	}
	else if (bHasNetTarget)
	{
		const FVector SmoothLoc = FMath::VInterpTo(GetActorLocation(), NetTargetLocation, Dt, 14.f);
		const FRotator SmoothRot = FMath::RInterpTo(GetActorRotation(), NetTargetRotation, Dt, 14.f);
		SetActorLocationAndRotation(SmoothLoc, SmoothRot, false, nullptr, ETeleportType::TeleportPhysics);
	}

	UpdateKinematicsFeedback(Dt);

	// Always drive external rig & collider updates AFTER movement on both server and client, including death.
	UpdateRig(Dt);
}
