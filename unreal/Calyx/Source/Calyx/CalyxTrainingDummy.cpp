#include "CalyxTrainingDummy.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxSocial.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
#include "TrainingVisualComponent.h"
#include "CollisionQueryParams.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"

namespace
{
	// Keep gameplay constants locked to TrainingVisualComponent's browser-derived dimensions.
	static_assert(FTrainingDummyCore::PulseRadiusCm == TrainingAutomaton::TelegraphRadius, "PulseRadiusCm mismatch with TrainingAutomaton::TelegraphRadius");
	static_assert(FTrainingDummyCore::PulseHeightCm == TrainingAutomaton::TelegraphHeight, "PulseHeightCm mismatch with TrainingAutomaton::TelegraphHeight");
	static_assert(FTrainingDummyCore::WindupSec == TrainingAutomaton::WindupSeconds, "WindupSec mismatch with TrainingAutomaton::WindupSeconds");
	static_assert(FTrainingDummyCore::WakeSec == TrainingAutomaton::WakeSeconds, "WakeSec mismatch with TrainingAutomaton::WakeSeconds");

	constexpr float HitReplayAgeLimitSec = 0.5f;
	constexpr float HealTickEpsilonSec = 1e-5f;

	// Backing pad box: PadMin(-30, -38, 64) .. PadMax(28, 38, 166) -> center (-1, 0, 115), extent (29, 38, 51).
	const FVector BodyPadCenter(-1.f, 0.f, 115.f);
	const FVector BodyPadExtent(29.f, 38.f, 51.f);

	// Front straw boss disc: spans X [-4, 34] around BodyCentre(0, 0, 116), kept below Z=160 so Crown (bottom 168.5) stays unobstructed.
	const FVector BodyBossCenter(15.f, 0.f, 116.f);
	const FVector BodyBossExtent(19.f, 48.f, 44.f);
}

// ============================================================================
// FTrainingDummyCore (pure deterministic simulation core)
// ============================================================================

void FTrainingDummyCore::InitializeFromWeaponData()
{
	const FCalTarget& Cfg = CalyxWeapons::Target();
	MaxHp = FMath::Max(1, Cfg.MaxHp);
	Hp = MaxHp;
	Epoch = 1;
	State = ETrainingDummyState::Idle;

	WindupStartTime = UnsetServerTime;
	WindupEndTime = UnsetServerTime;
	DownEndTime = UnsetServerTime;
	ExposedEndTime = UnsetServerTime;
	EngageEndTime = UnsetServerTime;
	NextPulseReadyTime = UnsetServerTime;
	QuietHealStartTime = UnsetServerTime;
	QuietHealAccum = 0.f;

	LastPulseSerial = 0;
	LastPulseTime = UnsetServerTime;
	LastHit = FTrainingHitFeedback();
}

void FTrainingDummyCore::Reset()
{
	const FCalTarget& Cfg = CalyxWeapons::Target();
	MaxHp = FMath::Max(1, Cfg.MaxHp);
	Hp = MaxHp;
	++Epoch;
	if (Epoch == 0)
	{
		Epoch = 1;
	}
	State = ETrainingDummyState::Idle;

	WindupStartTime = UnsetServerTime;
	WindupEndTime = UnsetServerTime;
	DownEndTime = UnsetServerTime;
	ExposedEndTime = UnsetServerTime;
	EngageEndTime = UnsetServerTime;
	NextPulseReadyTime = UnsetServerTime;
	QuietHealStartTime = UnsetServerTime;
	QuietHealAccum = 0.f;
}

void FTrainingDummyCore::StartWindup(double Now)
{
	State = ETrainingDummyState::WindingUp;
	WindupStartTime = Now;
	WindupEndTime = Now + static_cast<double>(WindupSec);
}

void FTrainingDummyCore::ApplyStagger(double Now, float DelaySec)
{
	if (DelaySec <= 0.f || IsDownState(State, Hp))
	{
		return;
	}

	const double TargetReady = Now + static_cast<double>(DelaySec);
	if (State == ETrainingDummyState::WindingUp)
	{
		State = ETrainingDummyState::Engaged;
		WindupStartTime = UnsetServerTime;
		WindupEndTime = UnsetServerTime;
		NextPulseReadyTime = FMath::Max(NextPulseReadyTime, TargetReady);
	}
	else if (State == ETrainingDummyState::Engaged)
	{
		NextPulseReadyTime = FMath::Max(NextPulseReadyTime, TargetReady);
	}
}

void FTrainingDummyCore::ApplyChill(double Now, float DelaySec)
{
	if (DelaySec <= 0.f || State != ETrainingDummyState::WindingUp || IsDownState(State, Hp))
	{
		return;
	}

	const double Remaining = FMath::Max(0.0, WindupEndTime - Now);
	if (Remaining <= 0.0)
	{
		return;
	}

	const double MaxWindup = static_cast<double>(WindupSec);
	const double NewRemaining = FMath::Min(MaxWindup, Remaining + static_cast<double>(DelaySec));
	WindupEndTime = Now + NewRemaining;
	WindupStartTime = WindupEndTime - MaxWindup;
}

int32 FTrainingDummyCore::ApplyHit(
	double Now,
	int32 RawDamage,
	bool bWeak,
	ECalAction Action,
	bool bEmpowered,
	const FVector& WorldHitDir,
	const FVector& WorldHitLocation)
{
	if (IsDownState(State, Hp) || RawDamage <= 0)
	{
		return 0;
	}

	const FCalTarget& Cfg = CalyxWeapons::Target();
	const ECalAction SafeAction = CalyxWeapons::IsValid(Action) ? Action : ECalAction::None;
	const FCalMove& Move = CalyxWeapons::Get(SafeAction);

	const bool bWasExposed = IsExposedAt(State, Hp, ExposedEndTime, Now);
	const int32 AppliedDamage = bWasExposed
		? FMath::Max(1, FMath::RoundToInt(static_cast<float>(RawDamage) * Cfg.ExposedMultiplier))
		: RawDamage;

	Hp = FMath::Max(0, Hp - AppliedDamage);
	const bool bJustDowned = (Hp == 0);

	// Update compact hit feedback (monotonic HitId; zero reliable RPCs).
	++LastHit.HitId;
	if (LastHit.HitId == 0)
	{
		LastHit.HitId = 1;
	}
	LastHit.Damage = AppliedDamage;
	LastHit.ServerTime = Now;
	LastHit.Action = SafeAction;
	LastHit.Flags = 0;
	if (bWeak)        LastHit.Flags |= FTrainingHitFeedback::FlagWeak;
	if (bWasExposed)  LastHit.Flags |= FTrainingHitFeedback::FlagExposed;
	if (bEmpowered)   LastHit.Flags |= FTrainingHitFeedback::FlagEmpowered;
	if (bJustDowned)  LastHit.Flags |= FTrainingHitFeedback::FlagDowned;
	LastHit.HitDir = WorldHitDir.IsNearlyZero() ? -FVector::ForwardVector : WorldHitDir.GetSafeNormal();
	LastHit.HitLocation = WorldHitLocation;

	if (bJustDowned)
	{
		State = ETrainingDummyState::Down;
		DownEndTime = Now + static_cast<double>(Cfg.RespawnSec);
		WindupStartTime = UnsetServerTime;
		WindupEndTime = UnsetServerTime;
		ExposedEndTime = UnsetServerTime;
		EngageEndTime = UnsetServerTime;
		NextPulseReadyTime = UnsetServerTime;
		QuietHealStartTime = UnsetServerTime;
		QuietHealAccum = 0.f;
		return AppliedDamage;
	}

	// Alive after hit: engage, reset disengage & quiet heal timers, and start windup if ready.
	EngageEndTime = Now + static_cast<double>(Cfg.EngageTimeoutSec);
	QuietHealStartTime = Now + static_cast<double>(Cfg.QuietHealDelaySec);
	QuietHealAccum = 0.f;

	if (State != ETrainingDummyState::WindingUp)
	{
		State = ETrainingDummyState::Engaged;
		if (Now >= NextPulseReadyTime)
		{
			StartWindup(Now);
		}
	}

	// Apply move-defined secondary effects matching simulation.ts order (damage first, then status).
	if (Move.ExposedSec > 0.f)
	{
		ExposedEndTime = FMath::Max(ExposedEndTime, Now + static_cast<double>(Move.ExposedSec));
	}
	if (Move.StaggerDelaySec > 0.f)
	{
		ApplyStagger(Now, Move.StaggerDelaySec);
	}
	if (Move.ChillDelaySec > 0.f)
	{
		ApplyChill(Now, Move.ChillDelaySec);
	}
	if (SafeAction == ECalAction::Taunt && State != ETrainingDummyState::WindingUp)
	{
		// Pulse Taunt provokes the radial hazard telegraph immediately even during cooldown/stagger.
		NextPulseReadyTime = UnsetServerTime;
		StartWindup(Now);
	}

	return AppliedDamage;
}

FTrainingStepResult FTrainingDummyCore::Step(double Now, float Dt)
{
	FTrainingStepResult Result;
	const FCalTarget& Cfg = CalyxWeapons::Target();
	const FCalTiming& Timing = CalyxWeapons::Timing();
	const ETrainingDummyState PrevState = State;

	// 1. Downed -> Respawn recovery.
	if (State == ETrainingDummyState::Down || Hp <= 0)
	{
		if (DownEndTime > UnsetServerTime && Now >= DownEndTime)
		{
			Reset();
			Result.bRespawned = true;
			Result.bStateChanged = true;
		}
		return Result;
	}

	// 2. Idle -> Quiet disengage heal after QuietHealDelaySec.
	if (State == ETrainingDummyState::Idle)
	{
		if (Hp < MaxHp && QuietHealStartTime > UnsetServerTime && Now >= QuietHealStartTime && Dt > 0.f)
		{
			const float EffectiveDt = FMath::Min(Dt, static_cast<float>(Now - QuietHealStartTime));
			QuietHealAccum += FMath::Max(0.f, EffectiveDt);
			const float TickSec = FMath::Max(0.001f, Timing.TickSec);
			const int32 HealTicks = FMath::FloorToInt((QuietHealAccum + HealTickEpsilonSec) / TickSec);
			if (HealTicks > 0)
			{
				QuietHealAccum = FMath::Max(0.f, QuietHealAccum - static_cast<float>(HealTicks) * TickSec);
				const int32 OldHp = Hp;
				Hp = FMath::Min(MaxHp, Hp + HealTicks * Cfg.DisengageHealPerTick);
				if (Hp != OldHp)
				{
					Result.bHealed = true;
				}
				if (Hp >= MaxHp)
				{
					QuietHealAccum = 0.f;
				}
			}
		}
		return Result;
	}

	// 3. WindingUp -> Active windup completes and fires its radial pulse before disengage can cancel it.
	if (State == ETrainingDummyState::WindingUp)
	{
		if (Now >= WindupEndTime)
		{
			Result.bPulseFired = true;
			++LastPulseSerial;
			if (LastPulseSerial == 0)
			{
				LastPulseSerial = 1;
			}
			LastPulseTime = Now;
			WindupStartTime = UnsetServerTime;
			WindupEndTime = UnsetServerTime;

			if (Now >= EngageEndTime)
			{
				State = ETrainingDummyState::Idle;
				NextPulseReadyTime = UnsetServerTime;
				QuietHealStartTime = Now + static_cast<double>(Cfg.QuietHealDelaySec);
				QuietHealAccum = 0.f;
			}
			else
			{
				State = ETrainingDummyState::Engaged;
				NextPulseReadyTime = Now + static_cast<double>(Cfg.PulseCooldownSec);
			}
			Result.bStateChanged = (State != PrevState);
		}
		return Result;
	}

	// 4. Engaged -> Disengage on timeout, or start next windup once pulse cooldown expires.
	if (State == ETrainingDummyState::Engaged)
	{
		if (Now >= EngageEndTime)
		{
			State = ETrainingDummyState::Idle;
			NextPulseReadyTime = UnsetServerTime;
			QuietHealStartTime = Now + static_cast<double>(Cfg.QuietHealDelaySec);
			QuietHealAccum = 0.f;
			Result.bStateChanged = true;
			return Result;
		}

		if (Now >= NextPulseReadyTime)
		{
			StartWindup(Now);
			Result.bStateChanged = true;
		}
	}

	return Result;
}

bool FTrainingDummyCore::IsDownState(ETrainingDummyState InState, int32 InHp)
{
	return InState == ETrainingDummyState::Down || InHp <= 0;
}

bool FTrainingDummyCore::IsWindingUpState(ETrainingDummyState InState, int32 InHp)
{
	return InState == ETrainingDummyState::WindingUp && InHp > 0;
}

bool FTrainingDummyCore::IsEngagedState(ETrainingDummyState InState, int32 InHp)
{
	return (InState == ETrainingDummyState::Engaged || InState == ETrainingDummyState::WindingUp) && InHp > 0;
}

bool FTrainingDummyCore::IsExposedAt(ETrainingDummyState InState, int32 InHp, double InExposedEndTime, double Now)
{
	return !IsDownState(InState, InHp) && InExposedEndTime > Now;
}

float FTrainingDummyCore::ComputeRemainingExposedSec(ETrainingDummyState InState, int32 InHp, double InExposedEndTime, double Now)
{
	if (!IsExposedAt(InState, InHp, InExposedEndTime, Now))
	{
		return 0.f;
	}
	return FMath::Max(0.f, static_cast<float>(InExposedEndTime - Now));
}

float FTrainingDummyCore::ComputeRemainingWindupSec(ETrainingDummyState InState, int32 InHp, double InWindupEndTime, double Now)
{
	if (!IsWindingUpState(InState, InHp))
	{
		return 0.f;
	}
	return FMath::Clamp(static_cast<float>(InWindupEndTime - Now), 0.f, WindupSec);
}

float FTrainingDummyCore::ComputeCharge01(ETrainingDummyState InState, int32 InHp, double InWindupEndTime, double Now)
{
	if (!IsWindingUpState(InState, InHp) || WindupSec <= KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	const float Remaining = ComputeRemainingWindupSec(InState, InHp, InWindupEndTime, Now);
	return FMath::Clamp(1.f - Remaining / WindupSec, 0.f, 1.f);
}

float FTrainingDummyCore::ComputeRemainingRespawnSec(ETrainingDummyState InState, int32 InHp, double InDownEndTime, double Now)
{
	if (!IsDownState(InState, InHp) || InDownEndTime <= UnsetServerTime)
	{
		return 0.f;
	}
	return FMath::Max(0.f, static_cast<float>(InDownEndTime - Now));
}

float FTrainingDummyCore::ComputeDown01(ETrainingDummyState InState, int32 InHp, double InDownEndTime, double Now)
{
	if (!IsDownState(InState, InHp))
	{
		return 0.f;
	}
	const float Remaining = ComputeRemainingRespawnSec(InState, InHp, InDownEndTime, Now);
	if (WakeSec <= KINDA_SMALL_NUMBER)
	{
		return Remaining > 0.f ? 1.f : 0.f;
	}
	return FMath::Clamp(Remaining / WakeSec, 0.f, 1.f);
}

float FTrainingDummyCore::ComputeEventAge(uint32 Serial, double EventServerTime, double Now)
{
	if (Serial == 0 || EventServerTime <= UnsetServerTime)
	{
		return -1.f;
	}
	// Clamp slight negative client clock skew to 0 so valid recent events are never treated as "none" (< 0).
	return FMath::Max(0.f, static_cast<float>(Now - EventServerTime));
}

bool FTrainingDummyCore::IsQuietHealingAt(ETrainingDummyState InState, int32 InHp, int32 InMaxHp, double InQuietHealStartTime, double Now)
{
	return InState == ETrainingDummyState::Idle
		&& InHp > 0
		&& InHp < InMaxHp
		&& InQuietHealStartTime > UnsetServerTime
		&& Now >= InQuietHealStartTime;
}

bool FTrainingDummyCore::IsPointInPulseCylinder(const FVector& DummyGroundLoc, const FVector& PlayerFeetLoc)
{
	if (FMath::Abs(PlayerFeetLoc.Z - DummyGroundLoc.Z) > PulseHeightCm)
	{
		return false;
	}
	return FVector::DistSquared2D(DummyGroundLoc, PlayerFeetLoc) <= FMath::Square(PulseRadiusCm);
}

bool FTrainingDummyCore::CanHunterReceivePulse(
	bool bValid,
	bool bAway,
	bool bCanAct,
	bool bInvulnerable,
	bool bEvading,
	bool bClearLos,
	const FVector& DummyGroundLoc,
	const FVector& PlayerFeetLoc)
{
	return bValid
		&& !bAway
		&& bCanAct
		&& !bInvulnerable
		&& !bEvading
		&& bClearLos
		&& IsPointInPulseCylinder(DummyGroundLoc, PlayerFeetLoc);
}

// ============================================================================
// ACalyxTrainingDummy
// ============================================================================

ACalyxTrainingDummy::ACalyxTrainingDummy()
{
	PrimaryActorTick.bCanEverTick = true;

	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicateMovement(false);
	SetNetUpdateFrequency(12.f);
	SetMinNetUpdateFrequency(2.f);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);

	// Waist-height upright post blocking walking players without obstructing shots or camera.
	PostCollider = CreateDefaultSubobject<UCapsuleComponent>(TEXT("PostCollider"));
	PostCollider->SetupAttachment(Root);
	PostCollider->SetRelativeLocation(FVector(0.f, 0.f, TrainingAutomaton::PostTop * 0.5f));
	PostCollider->InitCapsuleSize(TrainingAutomaton::PostRadius, TrainingAutomaton::PostTop * 0.5f);
	PostCollider->SetMobility(EComponentMobility::Movable);
	PostCollider->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	PostCollider->SetCollisionObjectType(ECC_WorldDynamic);
	PostCollider->SetCollisionResponseToAllChannels(ECR_Ignore);
	PostCollider->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	PostCollider->ComponentTags.Add(TEXT("TrainingPost"));

	// Vertical backing torso pad (ECC_Visibility query-only).
	BodyPadCollider = CreateDefaultSubobject<UBoxComponent>(TEXT("BodyPadCollider"));
	BodyPadCollider->SetCanEverAffectNavigation(false);
	BodyPadCollider->SetupAttachment(Root);
	BodyPadCollider->SetRelativeLocation(BodyPadCenter);
	BodyPadCollider->InitBoxExtent(BodyPadExtent);
	BodyPadCollider->SetMobility(EComponentMobility::Movable);
	BodyPadCollider->ComponentTags.Add(TEXT("Body"));

	// Raised front straw boss target (ECC_Visibility query-only; stays below crown bottom at Z=168.5).
	BodyBossCollider = CreateDefaultSubobject<UBoxComponent>(TEXT("BodyBossCollider"));
	BodyBossCollider->SetCanEverAffectNavigation(false);
	BodyBossCollider->SetupAttachment(Root);
	BodyBossCollider->SetRelativeLocation(BodyBossCenter);
	BodyBossCollider->InitBoxExtent(BodyBossExtent);
	BodyBossCollider->SetMobility(EComponentMobility::Movable);
	BodyBossCollider->ComponentTags.Add(TEXT("Body"));

	// Crown weakpoint sphere at (0, 0, 193), radius 24.5 cm (ECC_Visibility query-only).
	CrownCollider = CreateDefaultSubobject<USphereComponent>(TEXT("CrownCollider"));
	CrownCollider->SetCanEverAffectNavigation(false);
	CrownCollider->SetupAttachment(Root);
	CrownCollider->SetRelativeLocation(TrainingAutomaton::CrownCentre);
	CrownCollider->InitSphereRadius(TrainingAutomaton::CrownRadius);
	CrownCollider->SetMobility(EComponentMobility::Movable);
	CrownCollider->ComponentTags.Add(TEXT("CrownWeakpoint"));

	// Cosmetic visual component (UActorComponent; builds lazily on rendered clients only).
	Visual = CreateDefaultSubobject<UTrainingVisualComponent>(TEXT("Visual"));

	Core.InitializeFromWeaponData();
	SyncReplicatedFromCore();
	UpdateCollisionForState();
}

void ACalyxTrainingDummy::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACalyxTrainingDummy, Hp);
	DOREPLIFETIME(ACalyxTrainingDummy, MaxHp);
	DOREPLIFETIME(ACalyxTrainingDummy, EncounterEpoch);
	DOREPLIFETIME(ACalyxTrainingDummy, State);
	DOREPLIFETIME(ACalyxTrainingDummy, WindupStartServerTime);
	DOREPLIFETIME(ACalyxTrainingDummy, WindupEndServerTime);
	DOREPLIFETIME(ACalyxTrainingDummy, DownEndServerTime);
	DOREPLIFETIME(ACalyxTrainingDummy, ExposedEndServerTime);
	DOREPLIFETIME(ACalyxTrainingDummy, QuietHealStartServerTime);
	DOREPLIFETIME(ACalyxTrainingDummy, LastPulseSerial);
	DOREPLIFETIME(ACalyxTrainingDummy, LastPulseServerTime);
	DOREPLIFETIME(ACalyxTrainingDummy, LastHit);
}

void ACalyxTrainingDummy::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority())
	{
		Core.InitializeFromWeaponData();
		Participants.Reset();
		SyncReplicatedFromCore();
		ForceNetUpdate();
	}
	else
	{
		if (LastHit.HitId > 0)
		{
			NotifyLocalHitFeedback();
		}
		if (LastPulseSerial > 0)
		{
			NotifyLocalPulseFeedback();
		}
	}

	UpdateCollisionForState();
}

void ACalyxTrainingDummy::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Participants.Reset();
	if (BodyPadCollider)  BodyPadCollider->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (BodyBossCollider) BodyBossCollider->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CrownCollider)    CrownCollider->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (PostCollider)     PostCollider->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Super::EndPlay(EndPlayReason);
}

const TCHAR* ACalyxTrainingDummy::StateName(ETrainingDummyState InState)
{
	switch (InState)
	{
	case ETrainingDummyState::Idle:      return TEXT("Idle");
	case ETrainingDummyState::Engaged:   return TEXT("Engaged");
	case ETrainingDummyState::WindingUp: return TEXT("WindingUp");
	case ETrainingDummyState::Down:      return TEXT("Down");
	default:                             return TEXT("Unknown");
	}
}

FString ACalyxTrainingDummy::PlayerTag(const ACalyxCharacter* Player)
{
	if (!Player)
	{
		return TEXT("unknown");
	}
	return Player->Seat <= 1 ? Player->SeatName() : FString::Printf(TEXT("P%d"), Player->Seat + 1);
}

double ACalyxTrainingDummy::GetSyncedTimeSeconds() const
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

bool ACalyxTrainingDummy::IsWeakHit(const FHitResult& Hit) const
{
	const UPrimitiveComponent* HitComp = Hit.GetComponent();
	return HitComp != nullptr && HitComp == CrownCollider;
}

void ACalyxTrainingDummy::SyncReplicatedFromCore()
{
	Hp = Core.Hp;
	MaxHp = Core.MaxHp;
	EncounterEpoch = Core.Epoch;
	State = Core.State;
	WindupStartServerTime = Core.WindupStartTime;
	WindupEndServerTime = Core.WindupEndTime;
	DownEndServerTime = Core.DownEndTime;
	ExposedEndServerTime = Core.ExposedEndTime;
	QuietHealStartServerTime = Core.QuietHealStartTime;
	LastPulseSerial = Core.LastPulseSerial;
	LastPulseServerTime = Core.LastPulseTime;
	LastHit = Core.LastHit;
}

void ACalyxTrainingDummy::UpdateCollisionForState()
{
	const bool bCombatActive = !IsDown() && !IsActorBeingDestroyed();
	auto ConfigureCombatCollider = [bCombatActive](UPrimitiveComponent* Comp)
	{
		if (!Comp)
		{
			return;
		}
		if (bCombatActive)
		{
			Comp->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Comp->SetCollisionObjectType(ECC_WorldDynamic);
			Comp->SetCollisionResponseToAllChannels(ECR_Ignore);
			Comp->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		}
		else
		{
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	};

	ConfigureCombatCollider(BodyPadCollider);
	ConfigureCombatCollider(BodyBossCollider);
	ConfigureCombatCollider(CrownCollider);
}

int32 ACalyxTrainingDummy::ServerHit(ACalyxCharacter* By, int32 RawDamage, bool bWeak, ECalAction Action, bool bEmpowered)
{
	if (!HasAuthority() || IsActorBeingDestroyed() || IsDown() || RawDamage <= 0)
	{
		return 0;
	}

	const double Now = GetSyncedTimeSeconds();
	const FVector HitLoc = bWeak ? GetCrownWorldLocation() : GetBodyWorldLocation();
	FVector HitDir = -GetActorForwardVector();
	if (IsValid(By))
	{
		const FVector Delta = HitLoc - By->GetActorLocation();
		const FVector FlatDir = Delta.GetSafeNormal2D();
		if (!FlatDir.IsNearlyZero())
		{
			HitDir = FlatDir;
		}
	}

	const int32 AppliedDamage = Core.ApplyHit(Now, RawDamage, bWeak, Action, bEmpowered, HitDir, HitLoc);
	if (AppliedDamage <= 0)
	{
		return 0;
	}

	if (IsValid(By))
	{
		Participants.Add(FObjectKey(By));
	}

	SyncReplicatedFromCore();
	UpdateCollisionForState();
	NotifyLocalHitFeedback();

	const FString ByTag = PlayerTag(By);
	const FCalMove& Move = CalyxWeapons::Get(LastHit.Action);
	FCalyxTelemetry::Event(GetWorld(), TEXT("hit"), FString::Printf(
		TEXT("\"target\":\"training\",\"by\":\"%s\",\"action\":\"%s\",\"dmg\":%d,\"raw\":%d,\"weak\":%d,\"exposed\":%d,\"empowered\":%d,\"hp\":%d,\"maxHp\":%d,\"epoch\":%u"),
		*ByTag, Move.Name, AppliedDamage, RawDamage, bWeak ? 1 : 0, LastHit.IsExposed() ? 1 : 0, bEmpowered ? 1 : 0, Hp, MaxHp, EncounterEpoch));

	if (IsDown())
	{
		FCalyxTelemetry::Event(GetWorld(), TEXT("down"), FString::Printf(
			TEXT("\"target\":\"training\",\"by\":\"%s\",\"participants\":%d,\"respawnSec\":%.2f,\"epoch\":%u"),
			*ByTag, Participants.Num(), CalyxWeapons::Target().RespawnSec, EncounterEpoch));
		Participants.Reset();
	}

	ForceNetUpdate();
	return AppliedDamage;
}

void ACalyxTrainingDummy::ServerReset()
{
	if (!HasAuthority() || IsActorBeingDestroyed())
	{
		return;
	}

	Core.Reset();
	Participants.Reset();
	SyncReplicatedFromCore();
	UpdateCollisionForState();

	FCalyxTelemetry::Event(GetWorld(), TEXT("reset"), FString::Printf(
		TEXT("\"target\":\"training\",\"hp\":%d,\"maxHp\":%d,\"epoch\":%u"),
		Hp, MaxHp, EncounterEpoch));

	ForceNetUpdate();
}

bool ACalyxTrainingDummy::HasParticipant(const ACalyxCharacter* Player) const
{
	return IsValid(Player) && Participants.Contains(FObjectKey(Player));
}

void ACalyxTrainingDummy::ReleasePulse(double Now)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World || IsActorBeingDestroyed())
	{
		return;
	}

	const FVector DummyLoc = GetActorLocation();
	const FVector PulseOrigin = DummyLoc + FVector(0.f, 0.f, FTrainingDummyCore::PulseOriginHeightCm);
	const int32 PulseDmg = CalyxWeapons::Target().PulseDamage;

	// Gather candidates and sort deterministically (Seat, then FName) for reproducible multi-player ordering.
	TArray<ACalyxCharacter*, TInlineAllocator<20>> Candidates;
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		ACalyxCharacter* Candidate = *It;
		if (IsValid(Candidate) && !Candidate->IsActorBeingDestroyed())
		{
			Candidates.Add(Candidate);
		}
	}
	Candidates.Sort([](const ACalyxCharacter& A, const ACalyxCharacter& B)
	{
		if (A.Seat != B.Seat)
		{
			return A.Seat < B.Seat;
		}
		return A.GetFName().FastLess(B.GetFName());
	});

	int32 HitCount = 0;
	int32 EvadedCount = 0;

	for (ACalyxCharacter* Hunter : Candidates)
	{
		if (!IsValid(Hunter) || Hunter->IsActorBeingDestroyed())
		{
			continue;
		}

		const ACalyxPlayerState* PS = Hunter->GetPlayerState<ACalyxPlayerState>();
		const bool bAway = (PS != nullptr && PS->IsAway());
		const bool bCanAct = Hunter->CanAct();
		const bool bHasHunt = (Hunter->Hunt != nullptr);
		const bool bInvulnerable = !bHasHunt || Hunter->Hunt->IsInvulnerable();

		const FVector HunterLoc = Hunter->GetActorLocation();
		const float FeetZ = HunterLoc.Z - Hunter->GetSimpleCollisionHalfHeight();
		const FVector PlayerFeetLoc(HunterLoc.X, HunterLoc.Y, FeetZ);

		if (bAway || !bCanAct || bInvulnerable || !FTrainingDummyCore::IsPointInPulseCylinder(DummyLoc, PlayerFeetLoc))
		{
			continue;
		}

		// Check unobstructed ECC_Visibility line-of-sight between pulse emitter and hunter chest.
		const FVector PlayerChest(HunterLoc.X, HunterLoc.Y, FeetZ + FTrainingDummyCore::PulseOriginHeightCm);
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CalyxTrainingPulse), false, this);
		QueryParams.AddIgnoredActor(Hunter);
		FHitResult LosHit;
		const bool bClearLos = !World->LineTraceSingleByChannel(LosHit, PulseOrigin, PlayerChest, ECC_Visibility, QueryParams);
		if (!bClearLos)
		{
			continue;
		}

		const bool bEvading = Hunter->IsEvadingDamage();
		if (bEvading)
		{
			++EvadedCount;
			FCalyxTelemetry::Event(World, TEXT("evade"), FString::Printf(
				TEXT("\"target\":\"training\",\"who\":\"%s\",\"epoch\":%u"),
				*PlayerTag(Hunter), EncounterEpoch));
			continue;
		}

		if (FTrainingDummyCore::CanHunterReceivePulse(true, bAway, bCanAct, bInvulnerable, bEvading, bClearLos, DummyLoc, PlayerFeetLoc))
		{
			++HitCount;
			Hunter->Hunt->ServerApplyDamage(PulseDmg, PulseOrigin, this, 0);
		}
	}

	FCalyxTelemetry::Event(World, TEXT("pulse"), FString::Printf(
		TEXT("\"target\":\"training\",\"dmg\":%d,\"hit\":%d,\"evaded\":%d,\"epoch\":%u"),
		PulseDmg, HitCount, EvadedCount, EncounterEpoch));
}

void ACalyxTrainingDummy::NotifyLocalHitFeedback()
{
	if (LastHit.HitId == 0 || LastHit.HitId == LastObservedHitId)
	{
		return;
	}
	LastObservedHitId = LastHit.HitId;

	const UWorld* World = GetWorld();
	const double SyncedNow = GetSyncedTimeSeconds();
	const float ServerAge = FTrainingDummyCore::ComputeEventAge(LastHit.HitId, LastHit.ServerTime, SyncedNow);
	if (World && ServerAge >= 0.f)
	{
		LastHitLocalTime = World->GetTimeSeconds() - ServerAge;
	}

	if (!IsNetMode(NM_DedicatedServer) && Visual && ServerAge >= 0.f && ServerAge < HitReplayAgeLimitSec)
	{
		const float BasePower = FMath::Clamp(static_cast<float>(LastHit.Damage) / 36.f, 0.55f, 2.2f);
		const float Power = BasePower
			* (LastHit.IsEmpowered() ? 1.25f : 1.f)
			* (LastHit.IsWeak() ? 1.15f : 1.f);
		Visual->AimHit(FVector(LastHit.HitDir), LastHit.IsWeak(), Power);
	}
}

void ACalyxTrainingDummy::NotifyLocalPulseFeedback()
{
	if (LastPulseSerial == 0 || LastPulseSerial == LastObservedPulseSerial)
	{
		return;
	}
	LastObservedPulseSerial = LastPulseSerial;

	const UWorld* World = GetWorld();
	const double SyncedNow = GetSyncedTimeSeconds();
	const float ServerAge = FTrainingDummyCore::ComputeEventAge(LastPulseSerial, LastPulseServerTime, SyncedNow);
	if (World && ServerAge >= 0.f)
	{
		LastPulseLocalTime = World->GetTimeSeconds() - ServerAge;
	}
}

void ACalyxTrainingDummy::OnRep_Hp(int32 OldHp)
{
	if (Hp <= 0 || OldHp <= 0)
	{
		UpdateCollisionForState();
	}
}

void ACalyxTrainingDummy::OnRep_Epoch()
{
	UpdateCollisionForState();
}

void ACalyxTrainingDummy::OnRep_State(ETrainingDummyState /*OldState*/)
{
	UpdateCollisionForState();
}

void ACalyxTrainingDummy::OnRep_LastHit()
{
	NotifyLocalHitFeedback();
}

void ACalyxTrainingDummy::OnRep_LastPulse()
{
	NotifyLocalPulseFeedback();
}

void ACalyxTrainingDummy::Tick(float Dt)
{
	Super::Tick(Dt);

	if (IsActorBeingDestroyed())
	{
		return;
	}

	if (HasAuthority())
	{
		const double Now = GetSyncedTimeSeconds();
		const FTrainingStepResult Step = Core.Step(Now, Dt);
		if (Step.bPulseFired || Step.bRespawned || Step.bStateChanged || Step.bHealed)
		{
			SyncReplicatedFromCore();
		}

		if (Step.bRespawned)
		{
			Participants.Reset();
			UpdateCollisionForState();
			FCalyxTelemetry::Event(GetWorld(), TEXT("reset"), FString::Printf(
				TEXT("\"target\":\"training\",\"hp\":%d,\"maxHp\":%d,\"epoch\":%u"),
				Hp, MaxHp, EncounterEpoch));
			ForceNetUpdate();
		}
		else if (Step.bPulseFired)
		{
			NotifyLocalPulseFeedback();
			ReleasePulse(Now);
			if (State == ETrainingDummyState::Idle)
			{
				Participants.Reset();
			}
			ForceNetUpdate();
		}
		else if (Step.bStateChanged)
		{
			if (State == ETrainingDummyState::Idle)
			{
				Participants.Reset();
			}
			ForceNetUpdate();
		}
		// Note: Step.bHealed intentionally skips ForceNetUpdate() so passive disengage heal
		// replicates at normal NetUpdateFrequency with zero per-frame network chatter.
	}

	if (IsNetMode(NM_DedicatedServer))
	{
		return;
	}

	const FTrainingPresentState Present = GetPresentState();
	if (Visual)
	{
		// Pass a small floor (> 0) on the opening frame of windup so the telegraph ring activates immediately.
		const float VisualCharge01 = IsWindingUp() ? FMath::Max(Present.Charge01, 0.001f) : 0.f;
		Visual->Present(VisualCharge01, Present.PulseAge, Present.Down01, Present.HitAge, Present.bExposed);
	}
	if (OnPresent.IsBound())
	{
		OnPresent.Broadcast(Present.Charge01, Present.PulseAge, Present.Down01, Present.HitAge, Present.bExposed);
	}
}

// ---- HUD & presentation getters ----

float ACalyxTrainingDummy::HitAge() const
{
	if (LastHit.HitId == 0)
	{
		return -1.f;
	}
	if (const UWorld* World = GetWorld(); World && LastObservedHitId == LastHit.HitId)
	{
		return FMath::Max(0.f, World->GetTimeSeconds() - LastHitLocalTime);
	}
	return FTrainingDummyCore::ComputeEventAge(LastHit.HitId, LastHit.ServerTime, GetSyncedTimeSeconds());
}

float ACalyxTrainingDummy::Charge01() const
{
	return FTrainingDummyCore::ComputeCharge01(State, Hp, WindupEndServerTime, GetSyncedTimeSeconds());
}

float ACalyxTrainingDummy::RemainingWindupSec() const
{
	return FTrainingDummyCore::ComputeRemainingWindupSec(State, Hp, WindupEndServerTime, GetSyncedTimeSeconds());
}

float ACalyxTrainingDummy::PulseAge() const
{
	if (LastPulseSerial == 0)
	{
		return -1.f;
	}
	if (const UWorld* World = GetWorld(); World && LastObservedPulseSerial == LastPulseSerial)
	{
		return FMath::Max(0.f, World->GetTimeSeconds() - LastPulseLocalTime);
	}
	return FTrainingDummyCore::ComputeEventAge(LastPulseSerial, LastPulseServerTime, GetSyncedTimeSeconds());
}

bool ACalyxTrainingDummy::IsExposed() const
{
	return FTrainingDummyCore::IsExposedAt(State, Hp, ExposedEndServerTime, GetSyncedTimeSeconds());
}

float ACalyxTrainingDummy::RemainingExposedSec() const
{
	return FTrainingDummyCore::ComputeRemainingExposedSec(State, Hp, ExposedEndServerTime, GetSyncedTimeSeconds());
}

float ACalyxTrainingDummy::RemainingRespawnSec() const
{
	return FTrainingDummyCore::ComputeRemainingRespawnSec(State, Hp, DownEndServerTime, GetSyncedTimeSeconds());
}

float ACalyxTrainingDummy::Down01() const
{
	return FTrainingDummyCore::ComputeDown01(State, Hp, DownEndServerTime, GetSyncedTimeSeconds());
}

bool ACalyxTrainingDummy::IsQuietHealing() const
{
	return FTrainingDummyCore::IsQuietHealingAt(State, Hp, MaxHp, QuietHealStartServerTime, GetSyncedTimeSeconds());
}

FVector ACalyxTrainingDummy::GetBodyWorldLocation() const
{
	return GetActorTransform().TransformPosition(TrainingAutomaton::BodyCentre);
}

FVector ACalyxTrainingDummy::GetCrownWorldLocation() const
{
	return GetActorTransform().TransformPosition(TrainingAutomaton::CrownCentre);
}

FTrainingPresentState ACalyxTrainingDummy::GetPresentState() const
{
	const double Now = GetSyncedTimeSeconds();
	FTrainingPresentState Out;
	Out.Charge01 = FTrainingDummyCore::ComputeCharge01(State, Hp, WindupEndServerTime, Now);
	Out.PulseAge = PulseAge();
	Out.Down01 = FTrainingDummyCore::ComputeDown01(State, Hp, DownEndServerTime, Now);
	Out.HitAge = HitAge();
	Out.bExposed = FTrainingDummyCore::IsExposedAt(State, Hp, ExposedEndServerTime, Now);
	return Out;
}
