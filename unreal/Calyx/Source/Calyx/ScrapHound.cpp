#include "ScrapHound.h"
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
#include "ScrapHoundVisualComponent.h"
#include "WestReach.h"
#include "CollisionQueryParams.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"

namespace ScrapHoundTune
{
	// Per-actor cadence & combat tolerances complementing CalyxMachines::Get(ECalMachine::Hound).
	constexpr float PerceptionIntervalSec = 0.22f;
	constexpr float ScalingIntervalSec = 0.50f;

	constexpr float Swipe1LungeEndSec = 0.20f;
	// The second bite, counted back from the moment it lands. Until the snap it holds its jaws cocked open, which is the tell.
	constexpr float Swipe2SnapSec = 0.17f;
	constexpr float Swipe2TrackBeforeHitSec = 0.20f;
	constexpr float Swipe2LungeBeforeHitSec = 0.10f;
	constexpr float Swipe2LungeSec = 0.16f;
	constexpr float Swipe2Cocked01 = 0.58f; // Of the clip: skull swung aside, jaws widest
	constexpr float LungeStandoffCm = 105.f;
	constexpr float CloseFrontFallbackCm = 120.f;

	constexpr float MaxVerticalAttackDeltaUpCm = 210.f;
	constexpr float MaxVerticalAttackDeltaDownCm = 120.f;
	constexpr float MaxLootClaimDeltaZCm = 240.f;

	constexpr float TearPartDamageMultiplier = 2.0f;
	constexpr float TauntThreatBonus = 120.f;
	constexpr float PatrolArrivalRadiusCm = 45.f;
	constexpr float PatrolBlockedSkipSec = 1.2f;

	// Scavenge waypoints relative to HomeLocation; kept east/north/south so spawn positions stay outside DetectRadius.
	const FVector PatrolOffsets[4] = {
		FVector(0.f, 0.f, 0.f),
		FVector(150.f, 185.f, 0.f),
		FVector(-45.f, 205.f, 0.f),
		FVector(140.f, -190.f, 0.f)
	};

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
}

// ============================================================================
// Construction & Lifecycle
// ============================================================================

AScrapHound::AScrapHound()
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

	// Torso hitbox centered at local (0, 0, 95): spans X [-84, +84], Y [-44, +44], Z [39, 151].
	// Leaves the jaw spring at X=+112 and rear shock cell at X=-92 protruding unobstructed for traces.
	TorsoCollider = CreateDefaultSubobject<UBoxComponent>(TEXT("TorsoCollider"));
	TorsoCollider->SetCanEverAffectNavigation(false);
	TorsoCollider->SetGenerateOverlapEvents(false);
	TorsoCollider->CanCharacterStepUpOn = ECB_No;
	TorsoCollider->SetHiddenInGame(true);
	TorsoCollider->SetupAttachment(Root);
	TorsoCollider->SetRelativeLocation(TorsoLocalOffset());
	TorsoCollider->InitBoxExtent(FVector(84.f, 44.f, 56.f));
	TorsoCollider->SetMobility(EComponentMobility::Movable);
	TorsoCollider->ComponentTags.Add(TEXT("Torso"));

	// Jaw spring weakpoint (Part 0) at local (112, 0, 90): forgiving 34 cm sphere protruding ahead of torso.
	JawCollider = CreateDefaultSubobject<USphereComponent>(TEXT("JawCollider"));
	JawCollider->SetCanEverAffectNavigation(false);
	JawCollider->SetGenerateOverlapEvents(false);
	JawCollider->CanCharacterStepUpOn = ECB_No;
	JawCollider->SetHiddenInGame(true);
	JawCollider->SetupAttachment(Root);
	JawCollider->SetRelativeLocation(JawLocalOffset());
	JawCollider->InitSphereRadius(JawRadiusCm);
	JawCollider->SetMobility(EComponentMobility::Movable);
	JawCollider->ComponentTags.Add(TEXT("JawSpring"));

	// Rear shock cell weakpoint proxy (Part 1) at local (-92, 0, 91), radius 24 cm
	// (covers actual art mount (-90, 0, 93) radius 20 with motion tolerance until rigged).
	// Identical on authority and clients for ECC_Visibility hit matching; visual art attaches separately.
	CellCollider = CreateDefaultSubobject<USphereComponent>(TEXT("CellCollider"));
	CellCollider->SetCanEverAffectNavigation(false);
	CellCollider->SetGenerateOverlapEvents(false);
	CellCollider->CanCharacterStepUpOn = ECB_No;
	CellCollider->SetHiddenInGame(true);
	CellCollider->SetupAttachment(Root);
	CellCollider->SetRelativeLocation(CellLocalOffset());
	CellCollider->InitSphereRadius(CellRadiusCm);
	CellCollider->SetMobility(EComponentMobility::Movable);
	CellCollider->ComponentTags.Add(TEXT("ShockCell"));

	// Visual component supplied by visual module; attached to ground pivot root at (0,0,0).
	Visual = CreateDefaultSubobject<UScrapHoundVisualComponent>(TEXT("Visual"));
	Visual->SetupAttachment(Root);
	Visual->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);

	InitializePoolsFromTable(1);
	UpdateCollisionForPhase();
}

void AScrapHound::Configure(const FCalMachineSetup& Setup)
{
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
	InitializePoolsFromTable(1);
}

void AScrapHound::ApplyBreed()
{
	Tuning = CalyxMachines::Resolve(ECalMachine::Hound, MachineLevel, MachineTier, TerritoryRadius, ReturnDelay, HealthShare);
	SetActorScale3D(FVector(Tuning.Size));
}

bool AScrapHound::IsSettled() const
{
	return Phase == EScrapHoundPhase::Dead
		|| (Phase == EScrapHoundPhase::Patrol && Hp == MaxHp && JawHp == MaxJawHp && Participants.Num() == 0);
}

void AScrapHound::SetAsleep(bool bSleep)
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

bool AScrapHound::TryReturn()
{
	// A fallen machine stays down while the rest of its pack is still in the fight.
	if (Phase != EScrapHoundPhase::Dead || GetSyncedTimeSeconds() - PhaseStartServerTime < Tuning.ResetDelaySec
		|| Participants.IsHeld(GetWorld()->GetTimeSeconds()) || (Group && Group->AnyFighting())) return false;
	ServerResetEncounter();
	return true;
}

void AScrapHound::TickAsleep()
{
	if (bAsleep) TryReturn();
}

void AScrapHound::AnswerAlarm()
{
	if (!Group || Group->Alarm.Serial == SeenAlarm) return;
	SeenAlarm = Group->Alarm.Serial;
	ACalyxCharacter* Target = Group->Alarm.Target.Get();
	if (Phase != EScrapHoundPhase::Patrol || !IsValidTarget(Target, Tuning.LeashRadiusCm, true)) return;
	CurrentTarget = Target;
	CurrentTargetGuestId = ResolveGuestId(Target);
	DisengageElapsed = 0.f;
	EnterPhase(EScrapHoundPhase::Chase, 0.f);
	SyncThreatCue(Target);
}

bool AScrapHound::StepCircle(const ACalyxCharacter& Target, float Dt)
{
	const bool bWas = bCircling;
	bCircling = false;
	if (!Group || CircleElapsed >= CalyxGroups::CircleMaxSec || Group->RoleOf(*this, Tuning.GroupHolders) != ECalGroupRole::Circle) return false;
	FVector Goal;
	const FVector At = Target.GetActorLocation();
	if (CalyxGroups::CirclePoint(At, Group->Centre(At, Tuning.GroupHolders), GetActorLocation(), CalyxGroups::CircleRadiusCm, Goal))
	{
		CircleElapsed = CalyxGroups::CircleMaxSec; // Behind now. It strikes before it goes round again.
		return false;
	}
	FVector Off = Goal - HomeLocation;
	Off.Z = 0.f;
	if (Off.Size() > Tuning.ArenaRadiusCm) return false;
	CircleElapsed += Dt;
	if (!StepPathToward(Goal, Tuning.ChaseSpeedCmPerSec, Dt, 40.f))
	{
		if (NavPath.IsBlocked()) return false;
		TurnToward(At, Tuning.ChaseTurnDegPerSec, Dt);
	}
	else TurnTowardDir(NavPath.GetLastMoveDirection(), Tuning.ChaseTurnDegPerSec, Dt);
	bCircling = true;
	if (!bWas) UE_LOG(LogCalyx, Display, TEXT("Group[%s] member %d circles behind"), Group->Id, Group->IndexOf(*this));
	return true;
}

void AScrapHound::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AScrapHound, MachineLevel);
	DOREPLIFETIME(AScrapHound, MachineTier);
	DOREPLIFETIME(AScrapHound, Hp);
	DOREPLIFETIME(AScrapHound, MaxHp);
	DOREPLIFETIME(AScrapHound, JawHp);
	DOREPLIFETIME(AScrapHound, MaxJawHp);
	DOREPLIFETIME(AScrapHound, Phase);
	DOREPLIFETIME(AScrapHound, PhaseSerial);
	DOREPLIFETIME(AScrapHound, PhaseStartServerTime);
	DOREPLIFETIME(AScrapHound, PhaseDuration);
	DOREPLIFETIME(AScrapHound, EncounterEpoch);
	DOREPLIFETIME(AScrapHound, ScaledPlayerCount);
	DOREPLIFETIME(AScrapHound, ExposedUntil);
	DOREPLIFETIME(AScrapHound, Elements);
	DOREPLIFETIME(AScrapHound, ThreatCue);
	DOREPLIFETIME(AScrapHound, ActiveMarks);
	DOREPLIFETIME(AScrapHound, RootedUntil);
}

void AScrapHound::BeginPlay()
{
	Super::BeginPlay();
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
		TryGroundHome();
		ReachNavigation::DisableNavigationOnActor(*this);
		CalyxThreat::RegisterHound(*this);

		CachedPlayers.Reserve(20);
		AttackHitPlayers.Reserve(20);
		PerceptionCooldown = 0.f;
		ScalingCheckCooldown = ScrapHoundTune::ScalingIntervalSec;

		RefreshCachedPlayers(GetSyncedTimeSeconds());
		RefreshEncounterScaling(true);

		PhaseStartServerTime = GetSyncedTimeSeconds();
		PhaseDuration = 0.f;
		ThreatCue.Reset();
		CalyxThreat::ClearMarks(ActiveMarks, MarkCasters);
		UpdateCollisionForPhase();

		FCalyxTelemetry::Event(GetWorld(), TEXT("phase"), FString::Printf(
			TEXT("\"from\":\"None\",\"to\":\"%s\",\"hp\":%d,\"maxHp\":%d,\"jawHp\":%d,\"maxJawHp\":%d,\"broken\":0,\"players\":%d"),
			PhaseName(Phase), Hp, MaxHp, JawHp, MaxJawHp, ScaledPlayerCount));
		ForceNetUpdate();
	}
	else
	{
		UpdateCollisionForPhase();
		VisualDeath01 = IsDead() ? 1.f : 0.f;
		VisualStun01 = Phase == EScrapHoundPhase::Stagger ? 1.f : 0.f;
	}

	PrevVisualLocation = GetActorLocation();
	NetTargetLocation = PrevVisualLocation;
	NetTargetRotation = GetActorRotation();
}

void AScrapHound::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HasAuthority())
	{
		CalyxThreat::UnregisterHound(*this);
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

void AScrapHound::PostNetReceiveLocationAndRotation()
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
		PrevVisualLocation = NewLocation;
	}
}

void AScrapHound::PostNetReceiveVelocity(const FVector& NewVelocity)
{
	CurrentVelocity = NewVelocity;
	Super::PostNetReceiveVelocity(NewVelocity);
}

// ============================================================================
// Public Getters, Hit Proxies & Timing Queries
// ============================================================================

const TCHAR* AScrapHound::PhaseName(EScrapHoundPhase InPhase)
{
	switch (InPhase)
	{
	case EScrapHoundPhase::Patrol:   return TEXT("Patrol");
	case EScrapHoundPhase::Chase:    return TEXT("Chase");
	case EScrapHoundPhase::Windup:   return TEXT("Windup");
	case EScrapHoundPhase::Swipe1:   return TEXT("Swipe1");
	case EScrapHoundPhase::Swipe2:   return TEXT("Swipe2");
	case EScrapHoundPhase::Cooldown: return TEXT("Cooldown");
	case EScrapHoundPhase::Stagger:  return TEXT("Stagger");
	case EScrapHoundPhase::Dead:     return TEXT("Dead");
	default:                         return TEXT("Unknown");
	}
}

FString AScrapHound::ResolveGuestId(const ACalyxCharacter* Player)
{
	return CalyxThreat::ResolveGuestId(Player);
}

FString AScrapHound::PlayerTag(const ACalyxCharacter* Player)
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

bool AScrapHound::ServerMark(ACalyxCharacter* Caster)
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
		TEXT("\"kind\":\"hound\",\"by\":\"%s\",\"dur\":%.1f,\"epoch\":%u"),
		*PlayerTag(Caster), CalyxWeapons::Mender().Mark.DurationSec, EncounterEpoch));
	ForceNetUpdate();
	return true;
}

bool AScrapHound::MarkedFor(const ACalyxCharacter* Seeker) const
{
	if (IsDead())
	{
		return false;
	}
	return CalyxThreat::IsMarkedFor(ActiveMarks, MarkCasters, HasAuthority(), Seeker, EncounterEpoch, GetSyncedTimeSeconds());
}

float AScrapHound::MarkRemainingSec(const ACalyxCharacter* Seeker) const
{
	if (IsDead())
	{
		return 0.f;
	}
	return CalyxThreat::GetMarkRemainingSec(ActiveMarks, MarkCasters, HasAuthority(), Seeker, EncounterEpoch, GetSyncedTimeSeconds());
}

bool AScrapHound::HasAggroOn(const ACalyxCharacter* Player) const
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

float AScrapHound::ThreatRatio(const ACalyxCharacter* Player) const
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

bool AScrapHound::HasRecentCombatContribution(const FString& GuestId, double Now) const
{
	return !IsDead() && IsEngaged()
		&& ThreatTable.HasRecentDamageContribution(GuestId, Now, CalyxThreat::RecentContributionWindowSec);
}

bool AScrapHound::ServerRecordHealingThreat(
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
			TEXT("\"kind\":\"hound\",\"cause\":\"heal\",\"who\":\"%s\",\"ally\":\"%s\",\"epoch\":%u"),
			*PlayerTag(&Healer), *PlayerTag(&Patient), EncounterEpoch));
	}

	SyncThreatCue();
	return true;
}

void AScrapHound::SyncThreatCue(const ACalyxCharacter* ResolvedAggroTarget)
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

double AScrapHound::GetSyncedTimeSeconds() const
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

float AScrapHound::Windup01() const
{
	if (Phase != EScrapHoundPhase::Windup || PhaseDuration <= KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	const float Elapsed = static_cast<float>(GetSyncedTimeSeconds() - PhaseStartServerTime);
	return FMath::Clamp(Elapsed / PhaseDuration, 0.f, 1.f);
}

float AScrapHound::Swipe01() const
{
	if ((Phase != EScrapHoundPhase::Swipe1 && Phase != EScrapHoundPhase::Swipe2) || PhaseDuration <= KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	const FCalMachine& Rules = Tuning;
	const float Elapsed = static_cast<float>(GetSyncedTimeSeconds() - PhaseStartServerTime);
	// The rig uses one continuous double-bite clip. Map each hit to the jaw's
	// contact frame so the second server phase does not replay the first bite.
	const bool bSecond = Phase == EScrapHoundPhase::Swipe2;
	const bool bSingle = !bSecond && IsJawBroken();
	const float Start = bSecond ? .5f : 0.f;
	const float Contact = bSecond ? .72f : (bSingle ? .45f : .24f);
	const float End = bSecond || bSingle ? 1.f : .5f;
	const float Hit = bSecond ? Rules.Secondary.HitTimeSec : Rules.Primary.HitTimeSec;
	const float T = FMath::Clamp(Elapsed, 0.f, PhaseDuration);
	if (const float Snap = Hit - ScrapHoundTune::Swipe2SnapSec; bSecond && Snap > KINDA_SMALL_NUMBER && T < Hit)
	{
		constexpr float Cocked = ScrapHoundTune::Swipe2Cocked01;
		return T < Snap ? FMath::Lerp(Start, Cocked, T / Snap) : FMath::Lerp(Cocked, Contact, (T - Snap) / ScrapHoundTune::Swipe2SnapSec);
	}
	return T < Hit ? FMath::Lerp(Start, Contact, T / FMath::Max(Hit, KINDA_SMALL_NUMBER))
		: FMath::Lerp(Contact, End, (T - Hit) / FMath::Max(PhaseDuration - Hit, KINDA_SMALL_NUMBER));
}

bool AScrapHound::IsJawHit(const FHitResult& Hit) const
{
	const UPrimitiveComponent* HitComp = Hit.GetComponent();
	return HitComp != nullptr && HitComp == JawCollider;
}

bool AScrapHound::IsCellHit(const FHitResult& Hit) const
{
	if (IsDead())
	{
		return false;
	}
	const UPrimitiveComponent* HitComp = Hit.GetComponent();
	return HitComp != nullptr && HitComp == CellCollider;
}

int32 AScrapHound::HitPart(const FHitResult& Hit) const
{
	if (IsDead())
	{
		return INDEX_NONE;
	}
	if (IsJawHit(Hit) && !IsJawBroken())
	{
		return 0;
	}
	if (IsCellHit(Hit))
	{
		return 1;
	}
	return INDEX_NONE;
}

FVector AScrapHound::TargetCenter() const
{
	if (TorsoCollider)
	{
		return TorsoCollider->GetComponentLocation();
	}
	return GetActorTransform().TransformPositionNoScale(TorsoLocalOffset());
}

FVector AScrapHound::JawCenter() const
{
	if (JawCollider)
	{
		return JawCollider->GetComponentLocation();
	}
	return GetActorTransform().TransformPositionNoScale(JawLocalOffset());
}

FVector AScrapHound::CellCenter() const
{
	if (CellCollider)
	{
		return CellCollider->GetComponentLocation();
	}
	return GetActorTransform().TransformPositionNoScale(CellLocalOffset());
}

FVector AScrapHound::PartCenter(int32 InPartIndex) const
{
	if (InPartIndex == 0)
	{
		return JawCenter();
	}
	if (InPartIndex == 1)
	{
		return CellCenter();
	}
	return TargetCenter();
}

int32 AScrapHound::PartHp(int32 InPartIndex) const
{
	return InPartIndex == 0 ? JawHp : 0;
}

int32 AScrapHound::PartMaxHp(int32 InPartIndex) const
{
	return InPartIndex == 0 ? MaxJawHp : 0;
}

bool AScrapHound::IsPartBroken(int32 InPartIndex) const
{
	if (InPartIndex < 0 || InPartIndex >= FCalMachine::MaxParts)
	{
		return false;
	}
	return (BrokenMask() & static_cast<uint8>(1u << InPartIndex)) != 0;
}

bool AScrapHound::IsPartExposed(int32 InPartIndex) const
{
	if (InPartIndex < 0 || InPartIndex >= FCalMachine::MaxParts)
	{
		return false;
	}
	const FCalMachinePart* Part = CalyxMachines::FindPartByBit(ECalMachine::Hound, static_cast<uint8>(InPartIndex));
	if (!Part || IsPartBroken(InPartIndex))
	{
		return false;
	}
	return CalyxMachines::IsPartExposed(*Part, BrokenMask());
}

bool AScrapHound::IsDegraded() const
{
	const FCalMachine& Rules = Tuning;
	return (BrokenMask() & Rules.DegradedBrokenMask) != 0;
}

float AScrapHound::RemainingExposedSec() const
{
	if (!IsExposed())
	{
		return 0.f;
	}
	return FMath::Max(0.f, static_cast<float>(ExposedUntil - GetSyncedTimeSeconds()));
}

float AScrapHound::RemainingResetSec() const
{
	if (!IsDead() || PhaseDuration <= KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	const float Elapsed = FMath::Max(0.f, static_cast<float>(GetSyncedTimeSeconds() - PhaseStartServerTime));
	return FMath::Max(0.f, PhaseDuration - Elapsed);
}

void AScrapHound::UpdateCollisionForPhase()
{
	const bool bAlive = !IsDead();

	if (TorsoCollider)
	{
		if (bAlive)
		{
			TorsoCollider->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			TorsoCollider->SetCollisionObjectType(ECC_Pawn);
			TorsoCollider->SetCollisionResponseToAllChannels(ECR_Ignore);
			TorsoCollider->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
			TorsoCollider->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
			TorsoCollider->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
			TorsoCollider->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
		}
		else
		{
			// Dead corpse never blocks players walking up to loot or eats stray traces.
			TorsoCollider->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}

	if (JawCollider)
	{
		if (bAlive)
		{
			JawCollider->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			JawCollider->SetCollisionObjectType(ECC_WorldDynamic);
			JawCollider->SetCollisionResponseToAllChannels(ECR_Ignore);
			JawCollider->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		}
		else
		{
			JawCollider->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}

	if (CellCollider)
	{
		if (bAlive)
		{
			CellCollider->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			CellCollider->SetCollisionObjectType(ECC_WorldDynamic);
			CellCollider->SetCollisionResponseToAllChannels(ECR_Ignore);
			CellCollider->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		}
		else
		{
			CellCollider->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}
}

// ============================================================================
// Encounter Scaling & Pool Management
// ============================================================================

void AScrapHound::InitializePoolsFromTable(int32 PlayerCount)
{
	const FCalMachine& Rules = Tuning;
	ScaledPlayerCount = FMath::Clamp(PlayerCount, 1, Rules.Scaling.MaxPlayers);
	MaxHp = CalyxMachines::ScaleMaxHp(Tuning, ScaledPlayerCount);
	Hp = MaxHp;

	const FCalMachinePart* JawPart = CalyxMachines::FindPartByBit(ECalMachine::Hound, 0u);
	MaxJawHp = (JawPart && JawPart->bBreakable) ? CalyxMachines::ScalePartHp(*JawPart, MaxHp) : 0;
	JawHp = MaxJawHp;
}

void AScrapHound::RefreshCachedPlayers(double /*Now*/)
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

int32 AScrapHound::CountActiveEncounterPlayers() const
{
	const FCalMachine& Rules = Tuning;
	const double MaxCheckSq = FMath::Square(static_cast<double>(Rules.Scaling.CheckRadiusCm));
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
		if (FVector::DistSquared2D(Player->GetActorLocation(), HomeLocation) <= MaxCheckSq)
		{
			++Nearby;
		}
	}

	const int32 Engaged = FMath::Max(Participants.Num(), ThreatTable.ActiveThreatCount());
	return FMath::Clamp(FMath::Max(Nearby, Engaged), 1, Rules.Scaling.MaxPlayers);
}

void AScrapHound::RefreshEncounterScaling(bool bAllowResetPools)
{
	if (!HasAuthority())
	{
		return;
	}

	const int32 ActiveCount = CountActiveEncounterPlayers();
	const int32 TargetCount = bAllowResetPools ? ActiveCount : FMath::Max(ScaledPlayerCount, ActiveCount);
	const int32 NewMaxHp = CalyxMachines::ScaleMaxHp(Tuning, TargetCount);
	const FCalMachinePart* JawPart = CalyxMachines::FindPartByBit(ECalMachine::Hound, 0u);
	const int32 NewMaxJawHp = (JawPart && JawPart->bBreakable) ? CalyxMachines::ScalePartHp(*JawPart, NewMaxHp) : 0;

	if (bAllowResetPools)
	{
		const bool bChanged = (ScaledPlayerCount != TargetCount)
			|| (MaxHp != NewMaxHp) || (Hp != NewMaxHp)
			|| (MaxJawHp != NewMaxJawHp) || (JawHp != NewMaxJawHp);
		ScaledPlayerCount = TargetCount;
		MaxHp = NewMaxHp;
		Hp = NewMaxHp;
		MaxJawHp = NewMaxJawHp;
		JawHp = NewMaxJawHp;
		if (bChanged)
		{
			ForceNetUpdate();
		}
		return;
	}

	if (NewMaxHp <= MaxHp)
	{
		return;
	}

	// Preserve accumulated damage on both body and intact jaw spring when additional players join mid-fight.
	const int32 OldMaxHp = MaxHp;
	const int32 OldMaxJawHp = MaxJawHp;
	ScaledPlayerCount = TargetCount;
	MaxHp = NewMaxHp;
	Hp = ScrapHoundTune::ScalePoolPreservingDamage(Hp, OldMaxHp, NewMaxHp);
	MaxJawHp = NewMaxJawHp;
	if (JawHp > 0 && OldMaxJawHp > 0)
	{
		JawHp = ScrapHoundTune::ScalePoolPreservingDamage(JawHp, OldMaxJawHp, NewMaxJawHp);
	}
	ForceNetUpdate();
}

void AScrapHound::TryGroundHome()
{
	if (!HasAuthority() || bHomeGrounded)
	{
		return;
	}
	if (const UWorld* World = GetWorld())
	{
		FVector GroundedHome = HomeLocation;
		if (ReachNavigation::SampleAuthoritativeGround(*World, HomeLocation, 75.f, 180.f, this, GroundedHome))
		{
			HomeLocation = GroundedHome;
			bHomeGrounded = true;
			if (Phase == EScrapHoundPhase::Patrol && Participants.Num() == 0)
			{
				SetActorLocation(HomeLocation, false);
				PrevVisualLocation = HomeLocation;
			}
		}
	}
}

// ============================================================================
// Damage, Weakpoints, Elemental Statuses & Shock Cell
// ============================================================================

int32 AScrapHound::ServerHit(
	ACalyxCharacter* By,
	int32 Damage,
	bool bJaw,
	ECalAction Action,
	float Critical,
	bool bEmpowered,
	bool bCell,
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

	const bool bAttackerAway = IsValid(By)
		&& ([By]()
		{
			const ACalyxPlayerState* PS = By->GetPlayerState<ACalyxPlayerState>();
			return PS != nullptr && PS->IsAway();
		}());

	if (IsValid(By) && !bAttackerAway)
	{
		CachedPlayers.AddUnique(TWeakObjectPtr<ACalyxCharacter>(By));
		Participants.Participate(By->HuntGuestId(), ActionWeapon);
	}

	RefreshEncounterScaling(false);

	// Their own level against this machine's, and nobody else's. Equal or above changes nothing.
	const FCalLevelGap& Gap = CalyxMachines::GapFor(Level(), CalyxMachines::SeekerLevel(By));
	if (Group && Phase == EScrapHoundPhase::Patrol && IsValid(By) && !bAttackerAway)
	{
		SeenAlarm = Group->Raise(By, By->GetActorLocation());
	}

	const bool bJawWasIntact = (JawHp > 0);
	const bool bJawWeak = bJaw && bJawWasIntact && SafeAction != ECalAction::Taunt;
	const bool bCellWeak = bCell && !bJaw && SafeAction != ECalAction::Taunt;
	const bool bWeakHit = bJawWeak || bCellWeak;

	const FCalMachinePart* HitPartDef = bJawWeak
		? CalyxMachines::FindPartByBit(ECalMachine::Hound, 0u)
		: (bCellWeak ? CalyxMachines::FindPartByBit(ECalMachine::Hound, 1u) : nullptr);
	const float DefaultCrit = HitPartDef ? HitPartDef->CritMultiplier : 1.75f;
	const float EffectiveCrit = bWeakHit ? (Critical > 0.f ? Critical : DefaultCrit) : 1.0f;
	const int32 DirectDamage = bWeakHit
		? FMath::Max(1, FMath::RoundToInt(static_cast<float>(Damage) * EffectiveCrit))
		: Damage;

	// Cap Exposed and Brittle vulnerability so they never stack above 1.5x (consistent with ReachMachine),
	// then apply Hunter's Mark (+20% final damage on marked weak hits) before HP cap.
	const float ExposedMult = IsExposed() ? CalyxWeapons::Target().ExposedMultiplier : 1.0f;
	const float BrittleMult = Elements.DamageMultiplier(Now);
	const float VulnCap = FMath::Max(CalyxWeapons::Target().ExposedMultiplier, CalyxMachines::Status().FrostDamageMultiplier);
	const float VulnMult = FMath::Min(VulnCap, FMath::Max(ExposedMult, BrittleMult));
	const int32 PostVulnDamage = VulnMult > 1.0f
		? FMath::Max(1, FMath::RoundToInt(static_cast<float>(DirectDamage) * VulnMult))
		: DirectDamage;
	const int32 FinalDamage = CalyxMachines::ScaleByGap(CalyxThreat::ApplyMarkedWeakDamage(PostVulnDamage, bWeakHit, MarkedFor(By)), Gap.PlayerDamage);
	const int32 AppliedDamage = FMath::Min(Hp, FinalDamage);
	if (AppliedDamage <= 0)
	{
		return 0;
	}

	const FString GuestId = (IsValid(By) && !bAttackerAway) ? ResolveGuestId(By) : FString();
	if (!GuestId.IsEmpty())
	{
		if (SafeAction == ECalAction::Taunt)
		{
			const float BaseTauntThreat = CalyxThreat::ComputeHitThreat(AppliedDamage, SafeAction, bEmpowered, AttackerStats.ThreatScale)
				+ CalyxCombatStats::ScaleThreat(ScrapHoundTune::TauntThreatBonus, AttackerStats.ThreatScale);
			ThreatTable.RecordTaunt(GuestId, AppliedDamage, BaseTauntThreat, Now,
				CalyxThreat::TauntLeadMultiplier, CalyxThreat::TauntLeadFlat);
		}
		else
		{
			const float ThreatGain = CalyxThreat::ComputeHitThreat(AppliedDamage, SafeAction, bEmpowered, AttackerStats.ThreatScale);
			ThreatTable.RecordHit(GuestId, AppliedDamage, ThreatGain, Now);
		}
		DisengageElapsed = 0.f;
	}

	Hp = FMath::Max(0, Hp - AppliedDamage);

	// Apply part damage to intact jaw spring (direct weakpoint hit, Tearblast sonic blast, or Breaker Leap).
	bool bJustBrokeJaw = false;
	if (bJawWasIntact && Gap.bBreaksParts)
	{
		int32 JawDamage = 0;
		if (SafeAction == ECalAction::Tear)
		{
			JawDamage = CalyxCombatStats::ScalePartDamage(AppliedDamage, ScrapHoundTune::TearPartDamageMultiplier, AttackerStats.TearScale);
		}
		else if (SafeAction == ECalAction::Leap)
		{
			JawDamage = CalyxCombatStats::ScalePartDamage(AppliedDamage, CalyxWeapons::Maul().Leap.PartTearMultiplier, AttackerStats.TearScale);
		}
		else if (bJawWeak)
		{
			JawDamage = CalyxCombatStats::ScalePartDamage(AppliedDamage, 1.0f, AttackerStats.TearScale);
		}

		if (JawDamage > 0)
		{
			JawHp = FMath::Max(0, JawHp - JawDamage);
			bJustBrokeJaw = (JawHp == 0);
		}
	}

	const FVector HitLoc = bJaw ? JawCenter() : (bCell ? CellCenter() : TargetCenter());
	const FVector HitDir = IsValid(By)
		? (HitLoc - By->GetActorLocation()).GetSafeNormal()
		: -GetActorForwardVector();

	MulticastHitFeedback(AppliedDamage, bWeakHit, HitDir, HitLoc);

	const FString ByTag = PlayerTag(By);
	FCalyxTelemetry::Event(GetWorld(), TEXT("hit"), FString::Printf(
		TEXT("\"target\":\"hound\",\"by\":\"%s\",\"dmg\":%d,\"raw\":%d,\"weak\":%d,\"hp\":%d,\"maxHp\":%d,\"jawHp\":%d,\"maxJawHp\":%d,\"broken\":%d,\"cell\":%d,\"gap\":%d"),
		*ByTag, AppliedDamage, Damage, bWeakHit ? 1 : 0, Hp, MaxHp, JawHp, MaxJawHp, IsJawBroken() ? 1 : 0, bCellWeak ? 1 : 0, Gap.Gap));

	if (bJustBrokeJaw)
	{
		FCalyxTelemetry::Event(GetWorld(), TEXT("break"), FString::Printf(
			TEXT("\"part\":\"jaw_spring\",\"by\":\"%s\",\"hp\":%d,\"maxHp\":%d,\"staggerSec\":%.2f"),
			*ByTag, Hp, MaxHp, Hp > 0 ? Rules.BreakStaggerSec : 0.f));
	}

	if (Hp == 0)
	{
		FCalyxTelemetry::Event(GetWorld(), TEXT("kill"), FString::Printf(
			TEXT("\"by\":\"%s\",\"participants\":%d,\"broken\":%d,\"resetSec\":%.1f"),
			*ByTag, Participants.Num(), IsJawBroken() ? 1 : 0, Rules.ResetDelaySec));
		EnterPhase(EScrapHoundPhase::Dead, Rules.ResetDelaySec);
		return AppliedDamage;
	}

	// Authoritative elemental buildup & reactions (Frost/Nova -> Brittle, Shock/Tether/Beam/Overdrive-Maul / Shock Cell -> Stun, Fire/Blaze -> Burning).
	const bool bOverdriveMaul = (ActionWeapon == ECalyxWeapon::Maul)
		&& (SafeAction != ECalAction::Overdrive)
		&& (bEmpowered || (IsValid(By) && By->Combat && By->Combat->IsOverdriveActive()));
	FCalElementResult ElemRes;
	if (SafeAction != ECalAction::None)
	{
		ElemRes = Elements.Apply(SafeAction, Now, bCellWeak, /*bFuel=*/false, bEmpowered || bOverdriveMaul, AttackerStats.FrostScale, Gap.Status);
		if (ElemRes.bFrostTriggered)
		{
			UE_LOG(LogCalyx, Display, TEXT("ScrapHound status=Brittle dur=%.1fs"), CalyxMachines::Status().FrostDurationSec);
		}
		if (ElemRes.bShockTriggered)
		{
			UE_LOG(LogCalyx, Display, TEXT("ScrapHound status=ShockStun dur=%.1fs instant=%d"),
				ElemRes.StunDurationSec, ElemRes.bShockCellInstant ? 1 : 0);
		}
	}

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
	if (Move.ChillDelaySec > 0.f && Phase == EScrapHoundPhase::Windup)
	{
		// Extend the warning by delaying its progress without rewinding past the first visible frame.
		PhaseStartServerTime = FMath::Min(Now, PhaseStartServerTime + static_cast<double>(Move.ChillDelaySec));
	}

	// Shock Tether disrupts pouncing/winding Scrap-Hounds via Shock disruption, or roots chase movement.
	float TetherDisruptSec = 0.f;
	if (SafeAction == ECalAction::Tether)
	{
		const bool bChargingPounce = (Phase == EScrapHoundPhase::Windup
			|| Phase == EScrapHoundPhase::Swipe1
			|| Phase == EScrapHoundPhase::Swipe2);
		const float HoldSeconds = CalyxWeapons::Pulse().Tether.RootSec;
		RootedUntil = FMath::Max(RootedUntil, Now + static_cast<double>(HoldSeconds));
		if (bChargingPounce) TetherDisruptSec = HoldSeconds;
	}

	float StaggerSec = 0.f;
	if (bJustBrokeJaw)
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
		EnterPhase(EScrapHoundPhase::Stagger, StaggerSec);
		SyncThreatCue(IsValid(By) && CurrentTargetGuestId == GuestId ? By : nullptr);
		return AppliedDamage;
	}

	// Detect on first hit when patrolling/scavenging (never chase an Away attacker).
	if (Phase == EScrapHoundPhase::Patrol)
	{
		if (IsValid(By) && !bAttackerAway)
		{
			CurrentTarget = By;
			CurrentTargetGuestId = GuestId;
		}
		EnterPhase(EScrapHoundPhase::Chase, 0.f);
		SyncThreatCue(IsValid(By) && CurrentTargetGuestId == GuestId ? By : nullptr);
		return AppliedDamage;
	}

	SyncThreatCue(IsValid(By) && CurrentTargetGuestId == GuestId ? By : nullptr);
	ForceNetUpdate();
	return AppliedDamage;
}

void AScrapHound::MulticastHitFeedback_Implementation(int32 AppliedDamage, bool bWeakSpot, FVector_NetQuantizeNormal HitDir, FVector_NetQuantize HitLocation)
{
	LastDamage = AppliedDamage;
	bLastWeak = bWeakSpot;
	LastHitTime = GetWorld() ? GetWorld()->GetTimeSeconds() : -100.f;
	LastHitDir = HitDir;
	LastHitLocation = HitLocation;

	if (!IsNetMode(NM_DedicatedServer) && Visual)
	{
		Visual->PlayHit(bWeakSpot);
	}
}

// ============================================================================
// Replication Callbacks & Phase Transitions
// ============================================================================

void AScrapHound::OnRep_Hp(int32 OldHp)
{
	if (Hp <= 0 || OldHp <= 0)
	{
		UpdateCollisionForPhase();
	}
}

void AScrapHound::OnRep_JawHp(int32 /*OldJawHp*/)
{
	// Jaw broken visual state is driven automatically in Tick via IsJawBroken() passed to Visual->UpdatePose.
}

void AScrapHound::OnRep_Phase(EScrapHoundPhase OldPhase)
{
	UpdateCollisionForPhase();

	if (OldPhase == EScrapHoundPhase::Dead && Phase == EScrapHoundPhase::Patrol)
	{
		VisualDeath01 = 0.f;
		VisualStun01 = 0.f;
		VisualSpeed = 0.f;
		PrevVisualLocation = GetActorLocation();
	}

	FCalyxTelemetry::Event(GetWorld(), TEXT("saw_phase"), FString::Printf(
		TEXT("\"from\":\"%s\",\"to\":\"%s\",\"hp\":%d,\"jawHp\":%d,\"broken\":%d"),
		PhaseName(OldPhase), PhaseName(Phase), Hp, JawHp, IsJawBroken() ? 1 : 0));
}

void AScrapHound::EnterPhase(EScrapHoundPhase NewPhase, float DurationSeconds, bool bFromReset)
{
	const EScrapHoundPhase OldPhase = Phase;
	Phase = NewPhase;
	if (HasAuthority() && (NewPhase == EScrapHoundPhase::Dead || OldPhase == EScrapHoundPhase::Dead))
		UHuntPlayerComponent::NotifyWreck(*this, EncounterEpoch, Participants);
	++PhaseSerial;
	PhaseStartServerTime = GetSyncedTimeSeconds();
	PhaseDuration = FMath::Max(0.f, DurationSeconds);
	bDidPhaseHit = false;
	bCircling = false;
	AttackHitPlayers.Reset();

	if (NewPhase == EScrapHoundPhase::Dead)
	{
		RootedUntil = 0.0;
		ThreatCue.Reset();
		CalyxThreat::ClearMarks(ActiveMarks, MarkCasters);
	}
	else if (NewPhase == EScrapHoundPhase::Patrol)
	{
		CircleElapsed = 0.f;
		RootedUntil = 0.0;
		CurrentTargetGuestId.Reset();
		ThreatCue.Reset();
	}

	if (NewPhase == EScrapHoundPhase::Dead
		|| NewPhase == EScrapHoundPhase::Stagger
		|| NewPhase == EScrapHoundPhase::Windup
		|| NewPhase == EScrapHoundPhase::Cooldown)
	{
		CurrentVelocity = FVector::ZeroVector;
		NavPath.Reset();
	}
	else if (NewPhase == EScrapHoundPhase::Swipe1 || NewPhase == EScrapHoundPhase::Swipe2)
	{
		NavPath.Reset();
		AttackLockedDir = GetActorForwardVector().GetSafeNormal2D();
		if (AttackLockedDir.IsNearlyZero())
		{
			AttackLockedDir = FVector::ForwardVector;
		}
	}
	else if (NewPhase == EScrapHoundPhase::Patrol)
	{
		bHasPatrolWaypoint = false;
		PatrolBlockedElapsed = 0.f;
		NavPath.Reset();
	}

	if (OldPhase == EScrapHoundPhase::Dead && NewPhase == EScrapHoundPhase::Patrol)
	{
		VisualDeath01 = 0.f;
		VisualStun01 = 0.f;
		VisualSpeed = 0.f;
		PrevVisualLocation = GetActorLocation();
	}

	UpdateCollisionForPhase();

	FCalyxTelemetry::Event(GetWorld(), TEXT("phase"), FString::Printf(
		TEXT("\"from\":\"%s\",\"to\":\"%s\",\"hp\":%d,\"maxHp\":%d,\"jawHp\":%d,\"maxJawHp\":%d,\"broken\":%d,\"players\":%d,\"reset\":%d"),
		PhaseName(OldPhase), PhaseName(NewPhase), Hp, MaxHp, JawHp, MaxJawHp, IsJawBroken() ? 1 : 0, ScaledPlayerCount, bFromReset ? 1 : 0));

	if (NewPhase == EScrapHoundPhase::Dead && OldPhase != EScrapHoundPhase::Dead)
		CalyxJobWorld::Credit(*this, Participants, ECalJobEvent::Kill, TEXT("hound"));
	ForceNetUpdate();
}

void AScrapHound::ServerResetEncounter()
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

	Elements.Reset();
	ExposedUntil = 0.0;
	TauntedUntil = 0.0;
	RootedUntil = 0.0;
	TauntedGuestId.Reset();
	CurrentTargetGuestId.Reset();
	Participants.Reset();
	ThreatTable.Reset();
	CurrentTarget.Reset();
	AttackHitPlayers.Reset();
	ThreatCue.Reset();
	CalyxThreat::ClearMarks(ActiveMarks, MarkCasters);

	PatrolIndex = 0;
	bHasPatrolWaypoint = false;
	PatrolPauseRemaining = 0.f;
	PatrolBlockedElapsed = 0.f;
	DisengageElapsed = 0.f;
	NavPath.Reset();
	CurrentVelocity = FVector::ZeroVector;

	TryGroundHome();
	SetActorLocationAndRotation(HomeLocation, FRotator(0.f, HomeYaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	AttackLockedDir = GetActorForwardVector().GetSafeNormal2D();
	if (AttackLockedDir.IsNearlyZero())
	{
		AttackLockedDir = FVector::ForwardVector;
	}
	PrevVisualLocation = HomeLocation;

	RefreshCachedPlayers(GetSyncedTimeSeconds());
	RefreshEncounterScaling(true);
	EnterPhase(EScrapHoundPhase::Patrol, 0.f, true);
}

// ============================================================================
// Loot Credit
// ============================================================================

bool AScrapHound::EarnedSalvage(const ACalyxCharacter* Player) const
{
	return HasAuthority() && IsDead() && IsValid(Player) && Participants.CanClaim(Player->HuntGuestId());
}

bool AScrapHound::CanClaimLoot(const ACalyxCharacter* Player) const
{
	if (!EarnedSalvage(Player))
	{
		return false;
	}
	const FVector PlayerLoc = Player->GetActorLocation();
	const FVector MyLoc = GetActorLocation();
	if (FMath::Abs(PlayerLoc.Z - MyLoc.Z) > ScrapHoundTune::MaxLootClaimDeltaZCm)
	{
		return false;
	}
	if (FVector::Dist2D(PlayerLoc, MyLoc) > LootClaimRadiusCm())
	{
		return false;
	}
	return true;
}

bool AScrapHound::ServerTryClaimLoot(ACalyxCharacter* Player)
{
	if (!HasAuthority() || !CanClaimLoot(Player))
	{
		return false;
	}
	// Some tiers always give up their named part, torn off or not.
	const uint8 Broken = IsJawBroken() || CalyxMachines::Tier(MachineTier).bDropsNamedPart ? 1 : 0;
	return Player->Hunt && Player->Hunt->ServerGrant(*this, Participants,
		{TEXT("hound"), Broken, Broken, Epoch(), true, Level()});
}

// ============================================================================
// Target Perception & Line of Sight
// ============================================================================

bool AScrapHound::IsValidTarget(const ACalyxCharacter* Candidate, float MaxDistFromHome, bool bAllowFitting) const
{
	if (!IsValid(Candidate) || Candidate->IsActorBeingDestroyed() || !Candidate->GetController() || !CalyxCombatStats::AllowsPlay(Candidate))
	{
		return false;
	}
	// Never target or attack a disconnected/away guest hold.
	if (const ACalyxPlayerState* PS = Candidate->GetPlayerState<ACalyxPlayerState>(); PS && PS->IsAway())
	{
		return false;
	}
	const UHuntPlayerComponent* HuntComp = Candidate->Hunt ? Candidate->Hunt.Get() : Candidate->FindComponentByClass<UHuntPlayerComponent>();
	if (HuntComp && (HuntComp->IsDefeated() || HuntComp->IsInvulnerable()))
	{
		return false;
	}
	// Protect players previewing outfits at the workshop unless they already engaged this hound.
	if (!bAllowFitting && Candidate->Fitting && Candidate->Fitting->IsPreviewing() && !ThreatTable.HasThreat(ResolveGuestId(Candidate)))
	{
		return false;
	}
	return FVector::DistSquared2D(Candidate->GetActorLocation(), HomeLocation) <= FMath::Square(MaxDistFromHome);
}

bool AScrapHound::HasClearAttackLOS(const ACalyxCharacter* Target) const
{
	const UWorld* World = GetWorld();
	if (!World || !IsValid(Target))
	{
		return false;
	}

	const FVector Origin = TargetCenter();
	const FVector TargetChest = Target->GetActorLocation() + FVector(0.f, 0.f, 36.f);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(ScrapHoundLOS), false, this);
	Params.AddIgnoredActor(Target);

	FHitResult Hit;
	return !World->LineTraceSingleByChannel(Hit, Origin, TargetChest, ECC_Visibility, Params);
}

ACalyxCharacter* AScrapHound::SelectTarget(bool bProximityOnly) const
{
	const FCalMachine& Rules = Tuning;
	const FVector MyLoc = GetActorLocation();
	const double Now = GetSyncedTimeSeconds();

	if (bProximityOnly)
	{
		ACalyxCharacter* BestTarget = nullptr;
		float BestScore = -FLT_MAX;
		for (const TWeakObjectPtr<ACalyxCharacter>& WeakCandidate : CachedPlayers)
		{
			ACalyxCharacter* Candidate = WeakCandidate.Get();
			if (!IsValidTarget(Candidate, Rules.LeashRadiusCm, false))
			{
				continue;
			}
			const float DistToHound = FVector::Dist2D(MyLoc, Candidate->GetActorLocation());
			if (DistToHound <= Rules.DetectRadiusCm && HasClearAttackLOS(Candidate))
			{
				const float Score = -DistToHound;
				if (Score > BestScore)
				{
					BestScore = Score;
					BestTarget = Candidate;
				}
			}
		}
		return BestTarget;
	}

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
		if (!IsValidTarget(Candidate, Rules.LeashRadiusCm, bHasThreat || bIsTaunter))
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
		15.f,
		0.03f);

	return CandidateActors.IsValidIndex(BestIdx) ? CandidateActors[BestIdx] : nullptr;
}

// ============================================================================
// Ground-Seated Sloped Locomotion & Locked-Line Pounces
// ============================================================================

void AScrapHound::TurnToward(const FVector& TargetLocation, float TurnRateDegPerSec, float Dt)
{
	FVector ToTarget = TargetLocation - GetActorLocation();
	ToTarget.Z = 0.f;
	if (ToTarget.SizeSquared() < 1.f)
	{
		return;
	}
	TurnTowardDir(ToTarget, TurnRateDegPerSec, Dt);
}

void AScrapHound::TurnTowardDir(const FVector& DesiredDir2D, float TurnRateDegPerSec, float Dt)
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

bool AScrapHound::StepPathToward(const FVector& Goal, float SpeedCmPerSec, float Dt, float StopDistanceCm)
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

bool AScrapHound::StepLockedLine(const FVector& Dir2D, float SpeedCmPerSec, float Dt, float StopNearTargetCm)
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
	if (FVector::Dist2D(Candidate, HomeLocation) > Rules.ArenaRadiusCm)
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

bool AScrapHound::ResolvePatrolWaypoint(FVector& OutWaypoint) const
{
	const UWorld* World = GetWorld();
	if (!World || !ReachNavigation::IsReady(World))
	{
		return false;
	}

	const FCalMachine& Rules = Tuning;
	const FVector RawWaypoint = PatrolPoints.IsEmpty()
		? HomeLocation + ScrapHoundTune::PatrolOffsets[PatrolIndex % UE_ARRAY_COUNT(ScrapHoundTune::PatrolOffsets)]
		: WestReach::Feet(PatrolPoints[PatrolIndex % PatrolPoints.Num()]);
	FVector Projected = FVector::ZeroVector;
	if (!ReachNavigation::ProjectToGround(*World, RawWaypoint, Projected, this, 180.f))
	{
		return false;
	}
	if (FVector::Dist2D(Projected, HomeLocation) > Rules.ArenaRadiusCm)
	{
		return false;
	}

	OutWaypoint = Projected;
	return true;
}

// ============================================================================
// Attack Hit Resolution (Single-Hit Per Phase, LOS, Away & Dodge Safe)
// ============================================================================

void AScrapHound::PerformSwipeHit(int32 SwipeIndex)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World)
	{
		return;
	}

	const FCalMachine& Rules = Tuning;
	const bool bBroken = IsJawBroken();
	float Reach = Rules.Primary.ReachCm;
	float HalfAngleDeg = Rules.Primary.HalfAngleDeg;
	int32 Damage = Rules.Primary.Damage;
	const TCHAR* AttackName = Rules.Primary.Name;

	if (SwipeIndex == 1 && bBroken)
	{
		Reach = Rules.Primary.BrokenReachCm;
		HalfAngleDeg = Rules.Primary.BrokenHalfAngleDeg;
		Damage = Rules.Primary.BrokenDamage;
	}
	else if (SwipeIndex == 2)
	{
		if (!CalyxMachines::IsAttackAvailable(Rules.Secondary, BrokenMask()))
		{
			return;
		}
		Reach = Rules.Secondary.ReachCm;
		HalfAngleDeg = Rules.Secondary.HalfAngleDeg;
		Damage = Rules.Secondary.Damage;
		AttackName = Rules.Secondary.Name;
	}

	const float MinCos = FMath::Cos(FMath::DegreesToRadians(HalfAngleDeg));
	const FVector MyLoc = GetActorLocation();
	const FVector Forward = AttackLockedDir.IsNearlyZero() ? GetActorForwardVector().GetSafeNormal2D() : AttackLockedDir.GetSafeNormal2D();
	const FVector AttackOrigin = MyLoc + Forward * 95.f * Rules.Size;

	// Deterministic player ordering with zero heap allocations.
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
		if (AttackHitPlayers.Contains(TWeakObjectPtr<ACalyxCharacter>(Player)))
		{
			continue;
		}
		// Never hit an Away / disconnected-hold guest or unengaged workshop fitter.
		if (const ACalyxPlayerState* PS = Player->GetPlayerState<ACalyxPlayerState>(); PS && PS->IsAway())
		{
			continue;
		}
		if (Player->Fitting && Player->Fitting->IsPreviewing() && !ThreatTable.HasThreat(ResolveGuestId(Player)))
		{
			continue;
		}

		UHuntPlayerComponent* HuntComp = Player->Hunt ? Player->Hunt.Get() : Player->FindComponentByClass<UHuntPlayerComponent>();
		if (!HuntComp || HuntComp->IsDefeated() || HuntComp->IsInvulnerable())
		{
			continue;
		}

		const FVector PlayerLoc = Player->GetActorLocation();
		const float DeltaZ = static_cast<float>(PlayerLoc.Z - MyLoc.Z);
		if (DeltaZ > ScrapHoundTune::MaxVerticalAttackDeltaUpCm || -DeltaZ > ScrapHoundTune::MaxVerticalAttackDeltaDownCm)
		{
			continue;
		}

		FVector ToPlayer = PlayerLoc - MyLoc;
		ToPlayer.Z = 0.f;
		const float Dist = static_cast<float>(ToPlayer.Size());
		if (Dist > Reach)
		{
			continue;
		}

		const float CosAngle = Dist > 1.f ? static_cast<float>(FVector::DotProduct(Forward, ToPlayer / Dist)) : 1.f;
		const bool bCloseFront = (Dist < ScrapHoundTune::CloseFrontFallbackCm * Rules.Size && CosAngle >= 0.f);
		if (CosAngle < MinCos && !bCloseFront)
		{
			continue;
		}

		// Solid walls, boulders, and terrain crests block bites cleanly.
		if (!HasClearAttackLOS(Player))
		{
			continue;
		}

		AttackHitPlayers.Add(TWeakObjectPtr<ACalyxCharacter>(Player));

		if (Player->IsEvadingDamage())
		{
			FCalyxTelemetry::Event(World, TEXT("evade"), FString::Printf(
				TEXT("\"kind\":\"hound\",\"who\":\"%s\",\"attack\":\"%s\",\"epoch\":%u"),
				*PlayerTag(Player), AttackName, EncounterEpoch));
			continue;
		}

		const bool bGuarding = Player->Combat && Player->Combat->IsGuarding();
		HuntComp->ServerApplyDamage(Damage, AttackOrigin, this, SwipeIndex);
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

void AScrapHound::ServerTickAI(float Dt)
{
	const double Now = GetSyncedTimeSeconds();
	const float Elapsed = static_cast<float>(Now - PhaseStartServerTime);
	const FCalMachine& Rules = Tuning;

	if (Phase == EScrapHoundPhase::Dead)
	{
		CurrentVelocity = FVector::ZeroVector;
		TryReturn();
		return;
	}

	if (!bHomeGrounded)
	{
		TryGroundHome();
	}

	// Throttled player cache refresh (zero per-frame global actor scans).
	PerceptionCooldown -= Dt;
	if (PerceptionCooldown <= 0.f)
	{
		PerceptionCooldown = ScrapHoundTune::PerceptionIntervalSec;
		RefreshCachedPlayers(Now);
		ThreatTable.PruneExpiredThreat(Now, static_cast<double>(CalyxThreat::ThreatHoldGraceSec));
		if (IsEngaged())
		{
			for (const TWeakObjectPtr<ACalyxCharacter>& WeakPlayer : CachedPlayers)
			{
				const ACalyxCharacter* Player = WeakPlayer.Get();
				if (IsValidTarget(Player, Rules.LeashRadiusCm, true))
				{
					ThreatTable.MarkActive(ResolveGuestId(Player), Now);
				}
			}
			SyncThreatCue();
		}
	}

	// Periodic scaling check (pre-pull adjusts freely; in-combat scales up only).
	ScalingCheckCooldown -= Dt;
	if (ScalingCheckCooldown <= 0.f)
	{
		ScalingCheckCooldown = ScrapHoundTune::ScalingIntervalSec;
		if (Phase == EScrapHoundPhase::Patrol && Hp == MaxHp && JawHp == MaxJawHp && Participants.Num() == 0)
		{
			RefreshEncounterScaling(true);
		}
		else if (Phase == EScrapHoundPhase::Chase)
		{
			RefreshEncounterScaling(false);
		}
	}

	AnswerAlarm();

	switch (Phase)
	{
	case EScrapHoundPhase::Patrol:
	{
		// Soft-heal & full status reset if left unengaged out of combat after a disengage.
		const bool bNeedsQuietReset = (Participants.Num() > 0)
			|| (Hp < MaxHp)
			|| (JawHp < MaxJawHp)
			|| Elements.IsBrittle(Now)
			|| Elements.IsShocked(Now)
			|| Elements.IsBurning(Now)
			|| Elements.FrostBuildup01(Now) > 0.f
			|| Elements.ShockBuildup01(Now) > 0.f
			|| Elements.FireBuildup01(Now) > 0.f;
		if (bNeedsQuietReset)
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
				Elements.Reset();
				ExposedUntil = 0.0;
				TauntedUntil = 0.0;
				RootedUntil = 0.0;
				TauntedGuestId.Reset();
				CurrentTargetGuestId.Reset();
				Participants.Reset();
				ThreatTable.Reset();
				ThreatCue.Reset();
				CalyxThreat::ClearMarks(ActiveMarks, MarkCasters);
				RefreshEncounterScaling(true);
				DisengageElapsed = 0.f;
				ForceNetUpdate();
			}
		}

		if (ACalyxCharacter* Spotted = bCalm ? nullptr : SelectTarget(true))
		{
			if (Group) SeenAlarm = Group->Raise(Spotted, Spotted->GetActorLocation());
			CurrentTarget = Spotted;
			CurrentTargetGuestId = ResolveGuestId(Spotted);
			DisengageElapsed = 0.f;
			EnterPhase(EScrapHoundPhase::Chase, 0.f);
			SyncThreatCue(Spotted);
			return;
		}

		if (PatrolPauseRemaining > 0.f)
		{
			PatrolPauseRemaining -= Dt;
			CurrentVelocity = FVector::ZeroVector;
			return;
		}

		// Hold grounded cleanly while Recast navmesh is warming up (never walk through walls).
		if (!ReachNavigation::IsReady(GetWorld()))
		{
			CurrentVelocity = FVector::ZeroVector;
			return;
		}

		if (!bHasPatrolWaypoint)
		{
			if (!ResolvePatrolWaypoint(ActivePatrolWaypoint))
			{
				++PatrolIndex;
				PatrolPauseRemaining = 0.6f;
				CurrentVelocity = FVector::ZeroVector;
				return;
			}
			bHasPatrolWaypoint = true;
			PatrolBlockedElapsed = 0.f;
		}

		if (FVector::Dist2D(GetActorLocation(), ActivePatrolWaypoint) <= ScrapHoundTune::PatrolArrivalRadiusCm)
		{
			++PatrolIndex;
			bHasPatrolWaypoint = false;
			PatrolBlockedElapsed = 0.f;
			NavPath.Reset();
			PatrolPauseRemaining = Rules.PatrolPauseSec;
			CurrentVelocity = FVector::ZeroVector;
			return;
		}

		const bool bMoved = StepPathToward(ActivePatrolWaypoint, Rules.PatrolSpeedCmPerSec, Dt, 35.f);
		if (bMoved)
		{
			PatrolBlockedElapsed = 0.f;
			TurnTowardDir(NavPath.GetLastMoveDirection(), Rules.PatrolTurnDegPerSec, Dt);
		}
		else if (NavPath.IsBlocked())
		{
			PatrolBlockedElapsed += Dt;
			if (PatrolBlockedElapsed >= ScrapHoundTune::PatrolBlockedSkipSec)
			{
				++PatrolIndex;
				bHasPatrolWaypoint = false;
				PatrolBlockedElapsed = 0.f;
				NavPath.Reset();
				PatrolPauseRemaining = 0.6f;
			}
		}
		break;
	}

	case EScrapHoundPhase::Chase:
	{
		ACalyxCharacter* Target = SelectTarget(false);
		CurrentTarget = Target;
		if (!Target)
		{
			CurrentTargetGuestId.Reset();
			SyncThreatCue(nullptr);
			DisengageElapsed += Dt;
			if (DisengageElapsed >= Rules.DisengageSec)
			{
				DisengageElapsed = 0.f;
				EnterPhase(EScrapHoundPhase::Patrol, 0.f);
				return;
			}

			// Drift back toward home via NavMesh while waiting for returning players.
			if (Now >= RootedUntil && FVector::Dist2D(GetActorLocation(), HomeLocation) > 70.f)
			{
				if (ReachNavigation::IsReady(GetWorld())
					&& StepPathToward(HomeLocation, Rules.PatrolSpeedCmPerSec, Dt, 55.f))
				{
					TurnTowardDir(NavPath.GetLastMoveDirection(), Rules.PatrolTurnDegPerSec, Dt);
				}
				else
				{
					CurrentVelocity = FVector::ZeroVector;
					TurnToward(HomeLocation, Rules.PatrolTurnDegPerSec, Dt);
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

		FVector ToTarget = TargetLoc - MyLoc;
		ToTarget.Z = 0.f;
		const float Dist = static_cast<float>(ToTarget.Size());
		const float EngageRange = IsJawBroken() ? Rules.Primary.BrokenEngageRangeCm : Rules.Primary.EngageRangeCm;
		const float EngageCos = FMath::Cos(FMath::DegreesToRadians(Rules.Primary.EngageHalfAngleDeg));
		const float FacingDot = Dist > 1.f
			? static_cast<float>(FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), ToTarget / Dist))
			: 1.f;
		const float DeltaZ = static_cast<float>(TargetLoc.Z - MyLoc.Z);
		const bool bVerticalOk = (DeltaZ <= ScrapHoundTune::MaxVerticalAttackDeltaUpCm && -DeltaZ <= ScrapHoundTune::MaxVerticalAttackDeltaDownCm);
		const bool bHasLOS = HasClearAttackLOS(Target);

		if (Now >= RootedUntil && StepCircle(*Target, Dt))
		{
			return;
		}

		if (Dist <= EngageRange && FacingDot >= EngageCos && bHasLOS && bVerticalOk && Now >= RootedUntil)
		{
			if (Group && !Group->TryWindup(Now, Rules.GroupWindupGapSec))
			{
				CurrentVelocity = FVector::ZeroVector;
				TurnToward(TargetLoc, Rules.ChaseTurnDegPerSec, Dt);
				return;
			}
			EnterPhase(EScrapHoundPhase::Windup, Rules.Primary.WindupSec);
			return;
		}

		// Clamp chase goal inside ArenaRadiusCm so the hound stays grounded in its territory.
		FVector ChaseGoal = TargetLoc;
		FVector GoalOffset = ChaseGoal - HomeLocation;
		GoalOffset.Z = 0.f;
		if (GoalOffset.Size() > Rules.ArenaRadiusCm)
		{
			ChaseGoal = HomeLocation + GoalOffset.GetSafeNormal() * Rules.ArenaRadiusCm;
			ChaseGoal.Z = TargetLoc.Z;
		}

		if (Now < RootedUntil)
		{
			CurrentVelocity = FVector::ZeroVector;
			TurnToward(TargetLoc, Rules.ChaseTurnDegPerSec, Dt);
		}
		else if (Dist > Rules.MinStandoffCm || !bHasLOS)
		{
			const float StopDist = bHasLOS ? Rules.MinStandoffCm : 80.f;
			if (ReachNavigation::IsReady(GetWorld()))
			{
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
				// Nav warming up: face target cleanly without cutting through walls.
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

	case EScrapHoundPhase::Windup:
	{
		CurrentVelocity = FVector::ZeroVector;
		if (Elapsed < PhaseDuration * Rules.Primary.WindupTrackFraction)
		{
			if (ACalyxCharacter* Target = CurrentTarget.Get(); IsValidTarget(Target, Rules.LeashRadiusCm, true))
			{
				TurnToward(Target->GetActorLocation(), Rules.WindupTurnDegPerSec, Dt);
			}
		}

		if (Elapsed >= PhaseDuration && (!Group || Group->TryRelease(Now, Rules.GroupWindupGapSec)))
		{
			CircleElapsed = 0.f;
			EnterPhase(EScrapHoundPhase::Swipe1, Rules.Primary.DurationSec);
		}
		break;
	}

	case EScrapHoundPhase::Swipe1:
	{
		// Brief locked-line forward pounce during the opening of the strike; stops cleanly at walls, cliffs, or target standoff.
		if (Elapsed < ScrapHoundTune::Swipe1LungeEndSec && Now >= RootedUntil)
		{
			const float LungeSpeed = IsJawBroken() ? Rules.Primary.BrokenLungeSpeedCmPerSec : Rules.Primary.LungeSpeedCmPerSec;
			StepLockedLine(AttackLockedDir, LungeSpeed, Dt, ScrapHoundTune::LungeStandoffCm * Rules.Size);
		}
		else
		{
			CurrentVelocity = FVector::ZeroVector;
		}

		if (!bDidPhaseHit && Elapsed >= Rules.Primary.HitTimeSec)
		{
			bDidPhaseHit = true;
			PerformSwipeHit(1);
		}

		if (Elapsed >= PhaseDuration)
		{
			if (CalyxMachines::IsAttackAvailable(Rules.Secondary, BrokenMask()))
			{
				EnterPhase(EScrapHoundPhase::Swipe2, Rules.Secondary.DurationSec);
			}
			else
			{
				// Jaw spring broken: second swipe is disabled for the rest of the encounter.
				EnterPhase(EScrapHoundPhase::Cooldown, Rules.CooldownDegradedSec);
			}
		}
		break;
	}

	case EScrapHoundPhase::Swipe2:
	{
		if (!CalyxMachines::IsAttackAvailable(Rules.Secondary, BrokenMask()))
		{
			EnterPhase(EScrapHoundPhase::Cooldown, Rules.CooldownDegradedSec);
			return;
		}

		// Brief turn window before committing to the second locked-line pounce.
		if (Elapsed < Rules.Secondary.HitTimeSec - ScrapHoundTune::Swipe2TrackBeforeHitSec)
		{
			if (ACalyxCharacter* Target = CurrentTarget.Get(); IsValidTarget(Target, Rules.LeashRadiusCm, true))
			{
				TurnToward(Target->GetActorLocation(), Rules.FollowupTurnDegPerSec, Dt);
				AttackLockedDir = GetActorForwardVector().GetSafeNormal2D();
				if (AttackLockedDir.IsNearlyZero())
				{
					AttackLockedDir = FVector::ForwardVector;
				}
			}
		}

		const float LungeAt = Rules.Secondary.HitTimeSec - ScrapHoundTune::Swipe2LungeBeforeHitSec;
		if (Elapsed >= LungeAt && Elapsed < LungeAt + ScrapHoundTune::Swipe2LungeSec && Now >= RootedUntil)
		{
			StepLockedLine(AttackLockedDir, Rules.Secondary.LungeSpeedCmPerSec, Dt, ScrapHoundTune::LungeStandoffCm * Rules.Size);
		}
		else
		{
			CurrentVelocity = FVector::ZeroVector;
		}

		if (!bDidPhaseHit && Elapsed >= Rules.Secondary.HitTimeSec)
		{
			bDidPhaseHit = true;
			PerformSwipeHit(2);
		}

		if (Elapsed >= PhaseDuration)
		{
			EnterPhase(EScrapHoundPhase::Cooldown, Rules.CooldownPrimarySec);
		}
		break;
	}

	case EScrapHoundPhase::Cooldown:
	{
		CurrentVelocity = FVector::ZeroVector;
		if (ACalyxCharacter* Target = CurrentTarget.Get(); IsValidTarget(Target, Rules.LeashRadiusCm, true))
		{
			TurnToward(Target->GetActorLocation(), Rules.CooldownTurnDegPerSec, Dt);
		}

		if (Elapsed >= PhaseDuration)
		{
			EnterPhase(EScrapHoundPhase::Chase, 0.f);
		}
		break;
	}

	case EScrapHoundPhase::Stagger:
	{
		CurrentVelocity = FVector::ZeroVector;
		if (Elapsed >= PhaseDuration)
		{
			EnterPhase(EScrapHoundPhase::Chase, 0.f);
		}
		break;
	}

	default:
		break;
	}
}

// ============================================================================
// Tick & Client Visual Pose Smoothing
// ============================================================================

void AScrapHound::Tick(float Dt)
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

	const FVector NowLoc = GetActorLocation();
	float RawSpeed = CurrentVelocity.Size2D();
	if (!HasAuthority() && Dt > KINDA_SMALL_NUMBER)
	{
		const float DistMoved = FVector::Dist2D(NowLoc, PrevVisualLocation);
		if (DistMoved < 450.f)
		{
			const float MeasuredSpeed = FMath::Clamp(DistMoved / Dt, 0.f, 700.f);
			RawSpeed = FMath::Max(RawSpeed, MeasuredSpeed);
		}
	}
	PrevVisualLocation = NowLoc;

	VisualSpeed = FMath::FInterpTo(VisualSpeed, IsDead() ? 0.f : RawSpeed, Dt, 12.f);
	VisualStun01 = FMath::FInterpTo(VisualStun01, Phase == EScrapHoundPhase::Stagger ? 1.f : 0.f, Dt, Phase == EScrapHoundPhase::Stagger ? 12.f : 8.f);
	if (!IsDead())
	{
		PoseTargets.Update(Dt, GetActorRotation().Yaw, VisualSpeed, Windup01(), Swipe01(), VisualStun01, IsJawBroken());
		if (!IsJawBroken()) JawCollider->SetRelativeLocation(PoseTargets.Jaw);
		CellCollider->SetRelativeLocation(PoseTargets.CellProxy());
	}
	if (IsNetMode(NM_DedicatedServer)) return;

	VisualDeath01 = FMath::FInterpTo(VisualDeath01, IsDead() ? 1.f : 0.f, Dt, IsDead() ? 3.5f : 10.f);

	if (Visual)
	{
		Visual->UpdatePose(Dt, VisualSpeed, Windup01(), Swipe01(), VisualStun01, VisualDeath01, IsJawBroken());
	}
}
