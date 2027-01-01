#include "BellowBull.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxCombatStats.h"
#include "CalyxJobWorld.h"
#include "CalyxMachineData.h"
#include "CalyxMachineLevels.h"
#include "CalyxSocial.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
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
	constexpr float PerceptionIntervalSec = 0.20f;
	constexpr float ScalingIntervalSec = 0.50f;
	constexpr float LargeNetJumpCm = 450.f;
	constexpr float AttackFacingCosThreshold = 0.8829476f; // cos(28 deg)

	constexpr int32 AttackIdxSweep = 1;
	constexpr int32 AttackIdxRush = 2;
	constexpr int32 AttackIdxSmash = 3;
	constexpr int32 AttackIdxPressure = 4;
}

// ============================================================================
// Construction & Lifecycle
// ============================================================================

ABellowBull::ABellowBull()
{
	PrimaryActorTick.bCanEverTick = true;

	bReplicates = true;
	// The yard is a separate playable space in this world. Let the net driver
	// retire the boss and its effects on clients still out in the valley.
	SetNetCullDistanceSquared(FMath::Square(12000.f));
	SetReplicateMovement(true);
	SetNetUpdateFrequency(20.f);
	SetMinNetUpdateFrequency(4.f);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);

	InitializePools(1);
}

void ABellowBull::ConfigureArena(const FVector& InArenaCenter)
{
	ArenaCenter = InArenaCenter;
	HomeLocation = ArenaCenter + BellowBullRules::HomeOffset();
	HomeYaw = BellowBullRules::HomeYawDeg;
}

void ABellowBull::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ABellowBull, CurrentHp);
	DOREPLIFETIME(ABellowBull, CurrentMaxHp);
	DOREPLIFETIME(ABellowBull, LeftValveHp);
	DOREPLIFETIME(ABellowBull, LeftValveMaxHp);
	DOREPLIFETIME(ABellowBull, RightValveHp);
	DOREPLIFETIME(ABellowBull, RightValveMaxHp);
	DOREPLIFETIME(ABellowBull, RepBrokenMask);
	DOREPLIFETIME(ABellowBull, CurrentPhase);
	DOREPLIFETIME(ABellowBull, PhaseSerial);
	DOREPLIFETIME(ABellowBull, PhaseStartServerTime);
	DOREPLIFETIME(ABellowBull, PhaseDuration);
	DOREPLIFETIME(ABellowBull, EncounterEpoch);
	DOREPLIFETIME(ABellowBull, ScaledPlayerCount);
	DOREPLIFETIME(ABellowBull, ExposedUntil);
	DOREPLIFETIME(ABellowBull, Elements);
	DOREPLIFETIME(ABellowBull, Cast);
	DOREPLIFETIME(ABellowBull, LastHit);
	DOREPLIFETIME(ABellowBull, ThreatCue);
	DOREPLIFETIME(ABellowBull, ActiveMarks);
	DOREPLIFETIME(ABellowBull, RootedUntil);
	DOREPLIFETIME(ABellowBull, WreckHeldUntil);
}

void ABellowBull::BeginPlay()
{
	Super::BeginPlay();

	HomeLocation = ArenaCenter + BellowBullRules::HomeOffset();
	HomeYaw = BellowBullRules::HomeYawDeg;

	if (HasAuthority())
	{
		SetActorLocationAndRotation(HomeLocation, FRotator(0.f, HomeYaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);

		CalyxThreat::RegisterBull(*this);

		CachedPlayers.Reserve(BellowBullRules::MaxPlayers);
		CastHitGuests.Reserve(BellowBullRules::MaxPlayers);
		VentHitStateByGuest.Reserve(BellowBullRules::MaxPlayers);

		RefreshCachedPlayers();
		RefreshEncounterScaling(true);

		CurrentPhase = EBellowBullPhase::Idle;
		PhaseStartServerTime = GetSyncedTimeSeconds();
		PhaseDuration = 0.f;
		ClearCastGeometry();
		ThreatCue.Reset();
		CalyxThreat::ClearMarks(ActiveMarks, MarkCasters);
	}

	PrevTickLocation = GetActorLocation();
	PrevTickYaw = GetActorRotation().Yaw;
	NetTargetLocation = PrevTickLocation;
	NetTargetRotation = GetActorRotation();

	// Initialize external pose/collider/visual rig on both server and client.
	UpdateRig(0.f);

	if (HasAuthority())
	{
		UE_LOG(LogCalyx, Display, TEXT("BellowBull ready at (%.0f,%.0f,%.0f) yaw=%.0f hp=%d/%d players=%d"),
			HomeLocation.X, HomeLocation.Y, HomeLocation.Z, HomeYaw, CurrentHp, CurrentMaxHp, ScaledPlayerCount);

		FCalyxTelemetry::Event(GetWorld(), TEXT("phase"), FString::Printf(
			TEXT("\"kind\":\"bellow_bull\",\"from\":\"None\",\"to\":\"%s\",\"hp\":%d,\"maxHp\":%d,\"broken\":%u,\"players\":%d,\"epoch\":%u"),
			PhaseName(CurrentPhase), CurrentHp, CurrentMaxHp,
			static_cast<uint32>(RepBrokenMask), ScaledPlayerCount, EncounterEpoch));

		ForceNetUpdate();
	}
}

void ABellowBull::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HasAuthority())
	{
		CalyxThreat::UnregisterBull(*this);
	}
	CachedPlayers.Reset();
	Ledger.Reset();
	Participants.Reset();
	CastHitGuests.Reset();
	VentHitStateByGuest.Reset();
	CurrentTargetGuestId.Reset();
	TauntedGuestId.Reset();
	ThreatCue.Reset();
	CalyxThreat::ClearMarks(ActiveMarks, MarkCasters);
	Super::EndPlay(EndPlayReason);
}

void ABellowBull::PostNetReceiveLocationAndRotation()
{
	if (HasAuthority())
	{
		Super::PostNetReceiveLocationAndRotation();
		return;
	}

	const FRepMovement& LocalRepMovement = GetReplicatedMovement();
	const FVector NewLocation = FRepMovement::RebaseOntoLocalOrigin(LocalRepMovement.Location, this);
	const FRotator NewRotation = LocalRepMovement.Rotation;

	const bool bLargeJump = !bHasNetTarget
		|| FVector::DistSquared(GetActorLocation(), NewLocation) > FMath::Square(LargeNetJumpCm);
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

void ABellowBull::PostNetReceiveVelocity(const FVector& NewVelocity)
{
	CurrentVelocity = NewVelocity;
	Super::PostNetReceiveVelocity(NewVelocity);
}

// ============================================================================
// Public Getters, Timing & Safe-Side API
// ============================================================================

const TCHAR* ABellowBull::PhaseName(EBellowBullPhase InPhase)
{
	switch (InPhase)
	{
	case EBellowBullPhase::Idle:     return TEXT("Idle");
	case EBellowBullPhase::Pursue:   return TEXT("Pursue");
	case EBellowBullPhase::Charge:   return TEXT("Charge");
	case EBellowBullPhase::Vent:     return TEXT("Vent");
	case EBellowBullPhase::Brace:    return TEXT("Brace");
	case EBellowBullPhase::Rush:     return TEXT("Rush");
	case EBellowBullPhase::Heave:    return TEXT("Heave");
	case EBellowBullPhase::Smash:    return TEXT("Smash");
	case EBellowBullPhase::Pressure: return TEXT("Pressure");
	case EBellowBullPhase::Recover:  return TEXT("Recover");
	case EBellowBullPhase::Stagger:  return TEXT("Stagger");
	case EBellowBullPhase::Dead:     return TEXT("Dead");
	default:                         return TEXT("Unknown");
	}
}

const TCHAR* ABellowBull::CurrentAttackName() const
{
	switch (CurrentPhase)
	{
	case EBellowBullPhase::Charge:
	case EBellowBullPhase::Vent:
		return IsColdVapor() ? TEXT("Cryo Vapor Sweep") : TEXT("Vapor Sweep");
	case EBellowBullPhase::Brace:
	case EBellowBullPhase::Rush:
		return TEXT("Bellow Ram");
	case EBellowBullPhase::Heave:
	case EBellowBullPhase::Smash:
		return TEXT("Foundry Smash");
	case EBellowBullPhase::Pressure:
		return TEXT("Pressure Collapse");
	default:
		return TEXT("");
	}
}

int32 ABellowBull::PartHp(int32 Part) const
{
	if (Part == BellowBullRules::LeftValvePart) return LeftValveHp;
	if (Part == BellowBullRules::RightValvePart) return RightValveHp;
	return 0;
}

int32 ABellowBull::PartMaxHp(int32 Part) const
{
	if (Part == BellowBullRules::LeftValvePart) return LeftValveMaxHp;
	if (Part == BellowBullRules::RightValvePart) return RightValveMaxHp;
	return 0;
}

float ABellowBull::PartHpRatio(int32 Part) const
{
	const int32 MaxVal = PartMaxHp(Part);
	if (MaxVal <= 0)
	{
		return 0.f;
	}
	return FMath::Clamp(static_cast<float>(PartHp(Part)) / static_cast<float>(MaxVal), 0.f, 1.f);
}

bool ABellowBull::IsPartBroken(int32 Part) const
{
	if (Part == BellowBullRules::LeftValvePart) return IsLeftValveBroken();
	if (Part == BellowBullRules::RightValvePart) return IsRightValveBroken();
	return false;
}

bool ABellowBull::IsPartExposed(int32 Part) const
{
	if (IsDead())
	{
		return false;
	}
	if (Part == BellowBullRules::LeftValvePart) return !IsLeftValveBroken();
	if (Part == BellowBullRules::RightValvePart) return !IsRightValveBroken();
	if (Part == BellowBullRules::ThroatPart) return true;
	return false;
}

double ABellowBull::GetSyncedTimeSeconds() const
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

float ABellowBull::PhaseElapsedSec() const
{
	return FMath::Max(0.f, static_cast<float>(GetSyncedTimeSeconds() - PhaseStartServerTime));
}

float ABellowBull::PhaseTimeRemainingSec() const
{
	if (PhaseDuration <= KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	return FMath::Max(0.f, PhaseDuration - PhaseElapsedSec());
}

float ABellowBull::PhaseProgress01() const
{
	if (PhaseDuration <= KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	return FMath::Clamp(PhaseElapsedSec() / PhaseDuration, 0.f, 1.f);
}

float ABellowBull::Charge01() const
{
	return CurrentPhase == EBellowBullPhase::Charge ? PhaseProgress01() : 0.f;
}

float ABellowBull::Vent01() const
{
	return CurrentPhase == EBellowBullPhase::Vent ? PhaseProgress01() : 0.f;
}

float ABellowBull::Brace01() const
{
	return CurrentPhase == EBellowBullPhase::Brace ? PhaseProgress01() : 0.f;
}

float ABellowBull::Rush01() const
{
	return CurrentPhase == EBellowBullPhase::Rush ? PhaseProgress01() : 0.f;
}

float ABellowBull::Heave01() const
{
	return CurrentPhase == EBellowBullPhase::Heave ? PhaseProgress01() : 0.f;
}

float ABellowBull::Smash01() const
{
	return CurrentPhase == EBellowBullPhase::Smash ? PhaseProgress01() : 0.f;
}

float ABellowBull::Pressure01() const
{
	return CurrentPhase == EBellowBullPhase::Pressure ? PhaseProgress01() : 0.f;
}

float ABellowBull::Stagger01() const
{
	return CurrentPhase == EBellowBullPhase::Stagger ? 1.f : 0.f;
}

float ABellowBull::Down01() const
{
	if (CurrentPhase != EBellowBullPhase::Dead)
	{
		return 0.f;
	}
	return FMath::Clamp(PhaseElapsedSec() / BellowBullRules::DownDurationSec, 0.f, 1.f);
}

float ABellowBull::Alert01() const
{
	return (CurrentPhase == EBellowBullPhase::Idle || CurrentPhase == EBellowBullPhase::Dead) ? 0.f : 1.f;
}

float ABellowBull::Hurt01() const
{
	if (IsDead())
	{
		return 0.f;
	}
	const float Age = LastHitAge();
	if (Age < 0.f || Age >= BellowBullRules::HurtFlinchSec)
	{
		return 0.f;
	}
	return FMath::Clamp(1.f - Age / BellowBullRules::HurtFlinchSec, 0.f, 1.f);
}

bool ABellowBull::IsWindingUp() const
{
	return CurrentPhase == EBellowBullPhase::Charge
		|| CurrentPhase == EBellowBullPhase::Brace
		|| CurrentPhase == EBellowBullPhase::Heave
		|| CurrentPhase == EBellowBullPhase::Pressure;
}

bool ABellowBull::IsAttacking() const
{
	return CurrentPhase == EBellowBullPhase::Vent
		|| CurrentPhase == EBellowBullPhase::Rush
		|| CurrentPhase == EBellowBullPhase::Smash
		|| CurrentPhase == EBellowBullPhase::Pressure;
}

float ABellowBull::RemainingResetSec() const
{
	if (!IsDead()) return 0.f;
	return FMath::Max(PhaseTimeRemainingSec(), static_cast<float>(WreckHeldUntil - GetSyncedTimeSeconds()));
}

bool ABellowBull::IsWreckHeld() const
{
	return IsDead() && WreckHeldUntil > GetSyncedTimeSeconds();
}

EBellowBullTelegraph ABellowBull::ActiveTelegraph() const
{
	if (IsDead() || Cast.Shape == EBellowBullTelegraph::None)
	{
		return EBellowBullTelegraph::None;
	}
	switch (CurrentPhase)
	{
	case EBellowBullPhase::Charge:
	case EBellowBullPhase::Vent:
		return Cast.Shape == EBellowBullTelegraph::Cone ? EBellowBullTelegraph::Cone : EBellowBullTelegraph::None;
	case EBellowBullPhase::Brace:
	case EBellowBullPhase::Rush:
		return Cast.Shape == EBellowBullTelegraph::Line ? EBellowBullTelegraph::Line : EBellowBullTelegraph::None;
	case EBellowBullPhase::Heave:
		return Cast.Shape == EBellowBullTelegraph::Circle ? EBellowBullTelegraph::Circle : EBellowBullTelegraph::None;
	case EBellowBullPhase::Smash:
		return (Cast.Shape == EBellowBullTelegraph::Circle && PhaseProgress01() <= 0.35f)
			? EBellowBullTelegraph::Circle
			: EBellowBullTelegraph::None;
	case EBellowBullPhase::Pressure:
		return Cast.Shape == EBellowBullTelegraph::GoldRing ? EBellowBullTelegraph::GoldRing : EBellowBullTelegraph::None;
	default:
		return EBellowBullTelegraph::None;
	}
}

float ABellowBull::CastTimeRemainingSec() const
{
	if (!HasActiveTelegraph())
	{
		return 0.f;
	}
	return FMath::Max(0.f, static_cast<float>(Cast.ImpactServerTime - GetSyncedTimeSeconds()));
}

float ABellowBull::CastProgress01() const
{
	if (!HasActiveTelegraph())
	{
		return 0.f;
	}
	if (CurrentPhase == EBellowBullPhase::Heave || CurrentPhase == EBellowBullPhase::Smash)
	{
		constexpr float TotalWindup = BellowBullRules::HeaveDurationSec
			+ BellowBullRules::SmashDurationSec * BellowBullRules::SmashImpactFraction;
		const float Rem = CastTimeRemainingSec();
		return FMath::Clamp(1.f - Rem / TotalWindup, 0.f, 1.f);
	}
	return PhaseProgress01();
}

EBellowBullSafeSide ABellowBull::SafeSide() const
{
	const bool bLeft = IsLeftValveBroken();
	const bool bRight = IsRightValveBroken();
	if (bLeft && bRight) return EBellowBullSafeSide::Both;
	if (bLeft) return EBellowBullSafeSide::Left;
	if (bRight) return EBellowBullSafeSide::Right;
	return EBellowBullSafeSide::None;
}

bool ABellowBull::IsVentJetActive() const
{
	return CurrentPhase == EBellowBullPhase::Vent
		&& BellowBullRules::IsVentJetActive(Vent01(), RepBrokenMask);
}

float ABellowBull::CurrentSweepYawDeg() const
{
	if (CurrentPhase == EBellowBullPhase::Vent)
	{
		return BellowBullRules::ComputeSweepYawDeg(Vent01(), RepBrokenMask);
	}
	if (CurrentPhase == EBellowBullPhase::Charge)
	{
		return BellowBullRules::ComputeSweepYawDeg(0.f, RepBrokenMask);
	}
	return 0.f;
}

void ABellowBull::CurrentSweepDamageArcDeg(float& OutMinDeg, float& OutMaxDeg) const
{
	if (CurrentPhase != EBellowBullPhase::Vent)
	{
		OutMinDeg = 0.f;
		OutMaxDeg = 0.f;
		return;
	}
	const float V = Vent01();
	BellowBullRules::ComputeClampedSweepWindowDeg(V, V, RepBrokenMask, OutMinDeg, OutMaxDeg);
}

float ABellowBull::RemainingExposedSec() const
{
	return IsExposed() ? FMath::Max(0.f, static_cast<float>(ExposedUntil - GetSyncedTimeSeconds())) : 0.f;
}

float ABellowBull::LastHitAge() const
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

FString ABellowBull::ResolveGuestId(const ACalyxCharacter* Player)
{
	return CalyxThreat::ResolveGuestId(Player);
}

FString ABellowBull::PlayerTag(const ACalyxCharacter* Player)
{
	if (!IsValid(Player))
	{
		return TEXT("unknown");
	}
	return Player->Seat <= 1 ? Player->SeatName() : FString::Printf(TEXT("P%d"), Player->Seat + 1);
}

// ============================================================================
// Hunter's Mark & Replicated Threat Cues
// ============================================================================

bool ABellowBull::ServerMark(ACalyxCharacter* Caster)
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
	if (!BellowBullRules::IsInFoundryYard(Caster->GetActorLocation(), ArenaCenter)
		|| BellowBullRules::IsInArrivalAlcove(Caster->GetActorLocation(), ArenaCenter))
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
		TEXT("\"kind\":\"bellow_bull\",\"by\":\"%s\",\"dur\":%.1f,\"epoch\":%u"),
		*PlayerTag(Caster), CalyxWeapons::Mender().Mark.DurationSec, EncounterEpoch));
	ForceNetUpdate();
	return true;
}

bool ABellowBull::MarkedFor(const ACalyxCharacter* Seeker) const
{
	if (IsDead())
	{
		return false;
	}
	return CalyxThreat::IsMarkedFor(ActiveMarks, MarkCasters, HasAuthority(), Seeker, EncounterEpoch, GetSyncedTimeSeconds());
}

float ABellowBull::MarkRemainingSec(const ACalyxCharacter* Seeker) const
{
	if (IsDead())
	{
		return 0.f;
	}
	return CalyxThreat::GetMarkRemainingSec(ActiveMarks, MarkCasters, HasAuthority(), Seeker, EncounterEpoch, GetSyncedTimeSeconds());
}

bool ABellowBull::HasAggroOn(const ACalyxCharacter* Player) const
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

float ABellowBull::ThreatRatio(const ACalyxCharacter* Player) const
{
	if (IsDead() || !IsEngaged() || !IsValid(Player) || Player->IsActorBeingDestroyed()
		|| Player->IsHidden() || !CalyxCombatStats::AllowsPlay(Player))
	{
		return 0.f;
	}
	if (HasAuthority())
	{
		const float Ratio = Ledger.GetThreatRatio(ResolveGuestId(Player));
		return (Ratio <= 0.f && HasAggroOn(Player)) ? 1.f : Ratio;
	}
	return ThreatCue.GetSeatRatio(Player->Seat);
}

bool ABellowBull::HasRecentCombatContribution(const FString& GuestId, double Now) const
{
	return !IsDead() && IsEngaged()
		&& Ledger.HasRecentDamageContribution(GuestId, Now, CalyxThreat::RecentContributionWindowSec);
}

bool ABellowBull::ServerRecordHealingThreat(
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
	if (!BellowBullRules::IsInFoundryYard(Healer.GetActorLocation(), ArenaCenter)
		|| BellowBullRules::IsInArrivalAlcove(Healer.GetActorLocation(), ArenaCenter)
		|| !BellowBullRules::IsInFoundryYard(Patient.GetActorLocation(), ArenaCenter))
	{
		return false;
	}

	const FString HealerId = ResolveGuestId(&Healer);
	const FString PatientId = ResolveGuestId(&Patient);
	bool bNewlyEarnedCredit = false;
	if (!Ledger.RecordHealing(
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
	if (Healer.Hunt)
	{
		Healer.Hunt->ServerMarkFoundryEngaged();
	}
	DisengageElapsed = 0.f;

	if (bNewlyEarnedCredit)
	{
		const FString StableId = Healer.HuntGuestId();
		if (!StableId.IsEmpty())
		{
			Participants.Participate(StableId, ECalyxWeapon::Mender);
		}
		FCalyxTelemetry::Event(GetWorld(), TEXT("support"), FString::Printf(
			TEXT("\"kind\":\"bellow_bull\",\"cause\":\"heal\",\"who\":\"%s\",\"ally\":\"%s\",\"epoch\":%u"),
			*PlayerTag(&Healer), *PlayerTag(&Patient), EncounterEpoch));
	}

	SyncThreatCue();
	return true;
}

void ABellowBull::SyncThreatCue(const ACalyxCharacter* ResolvedAggroTarget)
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
	if (IsValid(ResolvedAggroTarget) && !ResolvedAggroTarget->IsActorBeingDestroyed() && ResolvedAggroTarget->Seat < BellowBullRules::MaxPlayers)
	{
		AggroSeat = ResolvedAggroTarget->Seat;
	}

	TArray<uint16, TInlineAllocator<20>> PackedRatios;
	uint32 SeenSeatBits = 0u;
	for (const TWeakObjectPtr<ACalyxCharacter>& WeakChar : CachedPlayers)
	{
		const ACalyxCharacter* Char = WeakChar.Get();
		if (!IsValid(Char) || Char->IsActorBeingDestroyed() || Char->IsHidden() || Char->Seat >= BellowBullRules::MaxPlayers)
		{
			continue;
		}
		if (!BellowBullRules::IsInFoundryYard(Char->GetActorLocation(), ArenaCenter))
		{
			continue;
		}
		if (const ACalyxPlayerState* PS = Char->GetPlayerState<ACalyxPlayerState>(); PS && (PS->IsAway() || PS->IsInactive()))
		{
			continue;
		}
		if (const UHuntPlayerComponent* HuntComp = Char->Hunt.Get(); !HuntComp || HuntComp->IsDefeated())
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

		const float Ratio = Ledger.GetThreatRatio(GId);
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
// Scaling, Player Filtering & Yard Snapshot
// ============================================================================

void ABellowBull::InitializePools(int32 PlayerCount)
{
	ScaledPlayerCount = FMath::Clamp(PlayerCount, 1, BellowBullRules::MaxPlayers);
	CurrentMaxHp = BellowBullRules::ScaleMaxHp(ScaledPlayerCount);
	CurrentHp = CurrentMaxHp;
	LeftValveMaxHp = BellowBullRules::ScaleValveHp(CurrentMaxHp);
	RightValveMaxHp = LeftValveMaxHp;
	LeftValveHp = LeftValveMaxHp;
	RightValveHp = RightValveMaxHp;
}

void ABellowBull::RefreshCachedPlayers()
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
				if (ACalyxCharacter* Char = ::Cast<ACalyxCharacter>(RawPS->GetPawn()); IsValid(Char) && !Char->IsActorBeingDestroyed())
				{
					CachedPlayers.AddUnique(Char);
				}
			}
		}
		return;
	}

	// Fallback for standalone unit/test worlds without PlayerArray population (throttled).
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		ACalyxCharacter* Char = *It;
		if (IsValid(Char) && !Char->IsActorBeingDestroyed())
		{
			CachedPlayers.AddUnique(Char);
		}
	}
}

bool ABellowBull::IsActiveYardPlayer(const ACalyxCharacter* Player, bool bAllowInvulnerable) const
{
	if (!IsValid(Player) || Player->IsActorBeingDestroyed() || Player->IsHidden())
	{
		return false;
	}
	if (!BellowBullRules::IsInFoundryYard(Player->GetActorLocation(), ArenaCenter)
		|| BellowBullRules::IsInArrivalAlcove(Player->GetActorLocation(), ArenaCenter))
	{
		return false;
	}
	if (!Player->GetController() || !CalyxCombatStats::AllowsPlay(Player))
	{
		return false;
	}
	if (const ACalyxPlayerState* PS = Player->GetPlayerState<ACalyxPlayerState>())
	{
		if (PS->IsAway() || PS->IsInactive())
		{
			return false;
		}
	}
	const UHuntPlayerComponent* HuntComp = Player->Hunt.Get();
	if (!HuntComp || HuntComp->IsDefeated())
	{
		return false;
	}
	if (!bAllowInvulnerable && HuntComp->IsInvulnerable())
	{
		return false;
	}
	return true;
}

void ABellowBull::GatherYardSnapshot(FYardSnapshot& OutSnapshot) const
{
	OutSnapshot.ActiveFighters.Reset();
	OutSnapshot.ActiveInYard = 0;
	OutSnapshot.CombatEligibleOutsideAlcove = 0;
	OutSnapshot.DefeatedInYard = 0;
	OutSnapshot.AwayOrHeldInYard = 0;

	for (const TWeakObjectPtr<ACalyxCharacter>& WeakPlayer : CachedPlayers)
	{
		ACalyxCharacter* Player = WeakPlayer.Get();
		if (!IsValid(Player) || Player->IsActorBeingDestroyed() || Player->IsHidden())
		{
			continue;
		}
		if (!BellowBullRules::IsInFoundryYard(Player->GetActorLocation(), ArenaCenter))
		{
			continue;
		}

		const ACalyxPlayerState* PS = Player->GetPlayerState<ACalyxPlayerState>();
		const bool bAwayOrHeld = !Player->GetController() || !CalyxCombatStats::AllowsPlay(Player) || (PS && (PS->IsAway() || PS->IsInactive()));
		if (bAwayOrHeld)
		{
			++OutSnapshot.AwayOrHeldInYard;
			continue;
		}

		const UHuntPlayerComponent* HuntComp = Player->Hunt.Get();
		if (!HuntComp || HuntComp->IsDefeated())
		{
			++OutSnapshot.DefeatedInYard;
			continue;
		}

		++OutSnapshot.ActiveInYard;
		OutSnapshot.ActiveFighters.Add(Player);
		if (!BellowBullRules::IsInArrivalAlcove(Player->GetActorLocation(), ArenaCenter))
		{
			++OutSnapshot.CombatEligibleOutsideAlcove;
		}
	}

	OutSnapshot.ActiveFighters.Sort([](const ACalyxCharacter& A, const ACalyxCharacter& B)
	{
		if (A.Seat != B.Seat)
		{
			return A.Seat < B.Seat;
		}
		return A.GetFName().FastLess(B.GetFName());
	});
}

void ABellowBull::RefreshEncounterScaling(bool bAllowResetPools)
{
	if (!HasAuthority())
	{
		return;
	}

	FYardSnapshot Snapshot;
	GatherYardSnapshot(Snapshot);

	// Count only players inside the foundry yard (never Emerald Reach players outside the yard).
	const int32 YardCount = FMath::Clamp(Snapshot.ActiveInYard, 1, BellowBullRules::MaxPlayers);
	const int32 TargetCount = bAllowResetPools
		? YardCount
		: FMath::Clamp(FMath::Max(ScaledPlayerCount, YardCount), 1, BellowBullRules::MaxPlayers);

	const int32 NewMaxHp = BellowBullRules::ScaleMaxHp(TargetCount);
	const int32 NewValveMax = BellowBullRules::ScaleValveHp(NewMaxHp);

	if (bAllowResetPools)
	{
		const bool bChanged = (ScaledPlayerCount != TargetCount)
			|| (CurrentMaxHp != NewMaxHp) || (CurrentHp != NewMaxHp)
			|| (LeftValveMaxHp != NewValveMax) || (LeftValveHp != NewValveMax)
			|| (RightValveMaxHp != NewValveMax) || (RightValveHp != NewValveMax);

		ScaledPlayerCount = TargetCount;
		CurrentMaxHp = NewMaxHp;
		CurrentHp = NewMaxHp;
		LeftValveMaxHp = NewValveMax;
		LeftValveHp = NewValveMax;
		RightValveMaxHp = NewValveMax;
		RightValveHp = NewValveMax;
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

	// Scale up mid-fight when new yard players join without undoing accumulated damage.
	const int32 OldMaxHp = CurrentMaxHp;
	const int32 OldLeftMax = LeftValveMaxHp;
	const int32 OldRightMax = RightValveMaxHp;

	ScaledPlayerCount = TargetCount;
	CurrentMaxHp = NewMaxHp;
	CurrentHp = BellowBullRules::ScalePoolPreservingDamage(CurrentHp, OldMaxHp, NewMaxHp);

	LeftValveMaxHp = NewValveMax;
	if (!IsLeftValveBroken() && LeftValveHp > 0)
	{
		LeftValveHp = BellowBullRules::ScalePoolPreservingDamage(LeftValveHp, OldLeftMax, NewValveMax);
	}

	RightValveMaxHp = NewValveMax;
	if (!IsRightValveBroken() && RightValveHp > 0)
	{
		RightValveHp = BellowBullRules::ScalePoolPreservingDamage(RightValveHp, OldRightMax, NewValveMax);
	}

	UE_LOG(LogCalyx, Display, TEXT("BellowBull scaled players=%d hp=%d/%d valves=%d/%d,%d/%d"),
		ScaledPlayerCount, CurrentHp, CurrentMaxHp, LeftValveHp, LeftValveMaxHp, RightValveHp, RightValveMaxHp);
	ForceNetUpdate();
}

// ============================================================================
// Damage, Valve Breaking, Threat & Elemental Reactions
// ============================================================================

int32 ABellowBull::ResolveTearPartIndex(const ACalyxCharacter* By, int32 ExplicitPartIndex) const
{
	if (ExplicitPartIndex == BellowBullRules::LeftValvePart)
	{
		return IsLeftValveBroken() ? INDEX_NONE : BellowBullRules::LeftValvePart;
	}
	if (ExplicitPartIndex == BellowBullRules::RightValvePart)
	{
		return IsRightValveBroken() ? INDEX_NONE : BellowBullRules::RightValvePart;
	}

	const bool bCanLeft = !IsLeftValveBroken();
	const bool bCanRight = !IsRightValveBroken();
	if (bCanLeft && !bCanRight) return BellowBullRules::LeftValvePart;
	if (!bCanLeft && bCanRight) return BellowBullRules::RightValvePart;
	if (!bCanLeft && !bCanRight) return INDEX_NONE;

	if (IsValid(By))
	{
		const FVector ToBy = (By->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		const double RightDot = FVector::DotProduct(GetActorRightVector().GetSafeNormal2D(), ToBy);
		if (FMath::Abs(RightDot) > 0.05)
		{
			return RightDot > 0.0 ? BellowBullRules::RightValvePart : BellowBullRules::LeftValvePart;
		}
	}
	return (RightValveHp < LeftValveHp) ? BellowBullRules::RightValvePart : BellowBullRules::LeftValvePart;
}

void ABellowBull::RecordHitFeedback(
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

int32 ABellowBull::ServerHit(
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
	if (By != nullptr)
	{
		if (!IsValid(By) || By->IsActorBeingDestroyed() || By->IsHidden() || !CalyxCombatStats::AllowsPlay(By))
		{
			return 0;
		}
		// Players waiting on the landing are safe from casts and cannot attack out.
		if (!BellowBullRules::IsInFoundryYard(By->GetActorLocation(), ArenaCenter)
			|| BellowBullRules::IsInArrivalAlcove(By->GetActorLocation(), ArenaCenter))
		{
			return 0;
		}
		if (const ACalyxPlayerState* PS = By->GetPlayerState<ACalyxPlayerState>(); PS && (PS->IsAway() || PS->IsInactive()))
		{
			return 0;
		}
		if (By->Hunt && By->Hunt->IsDefeated())
		{
			return 0;
		}
	}

	const double Now = GetSyncedTimeSeconds();
	const ECalAction SafeAction = CalyxWeapons::IsValid(Action) ? Action : ECalAction::None;
	const FCalMove& Move = CalyxWeapons::Get(SafeAction);
	const ECalyxWeapon ActionWeapon = CalyxCombatStats::CreditWeapon(
		IsValid(By) ? By->Weapon : ECalyxWeapon::Spear, SafeAction, SourceAction);
	const FCalGearStats AttackerStats = CalyxCombatStats::StatsFor(By, ActionWeapon);

	// Validate struck weakpoint/part index (0 = Left Valve, 1 = Right Valve, 2 = Throat).
	bool bValidWeakHit = false;
	bool bBreakableValveHit = false;
	int32 ResolvedPartIndex = INDEX_NONE;
	float DefaultPartCrit = 1.0f;

	if (SafeAction != ECalAction::Taunt)
	{
		if (PartIndex == BellowBullRules::LeftValvePart && !IsLeftValveBroken())
		{
			bValidWeakHit = true;
			bBreakableValveHit = true;
			ResolvedPartIndex = BellowBullRules::LeftValvePart;
			DefaultPartCrit = BellowBullRules::ValveCritMultiplier;
		}
		else if (PartIndex == BellowBullRules::RightValvePart && !IsRightValveBroken())
		{
			bValidWeakHit = true;
			bBreakableValveHit = true;
			ResolvedPartIndex = BellowBullRules::RightValvePart;
			DefaultPartCrit = BellowBullRules::ValveCritMultiplier;
		}
		else if (PartIndex == BellowBullRules::ThroatPart)
		{
			bValidWeakHit = true;
			ResolvedPartIndex = BellowBullRules::ThroatPart;
			DefaultPartCrit = BellowBullRules::ThroatCritMultiplier;
		}
	}

	if (IsValid(By))
	{
		CachedPlayers.AddUnique(TWeakObjectPtr<ACalyxCharacter>(By));
		if (By->Hunt && SafeAction != ECalAction::None) By->Hunt->ServerMarkFoundryEngaged();
	}

	// Ensure newly arrived yard players scale the boss HP before applying damage.
	RefreshEncounterScaling(false);

	const float EffectiveCrit = bValidWeakHit
		? (Critical > 0.f ? Critical : DefaultPartCrit)
		: 1.0f;
	const int32 DirectDamage = bValidWeakHit
		? FMath::Max(1, FMath::RoundToInt(static_cast<float>(Damage) * EffectiveCrit))
		: Damage;

	// Their own level against the Bull's, and nobody else's. Equal or above changes nothing.
	const FCalLevelGap& Gap = CalyxMachines::GapFor(Level(), CalyxMachines::SeekerLevel(By));

	// Capped Exposed / Brittle vulnerability multiplier (matches ReachMachine: never double-dips).
	const float ExposedMult = IsExposed() ? CalyxWeapons::Target().ExposedMultiplier : 1.0f;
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
	if (!IsValid(By) || !BellowBullRules::IsInArrivalAlcove(By->GetActorLocation(), ArenaCenter))
	{
		DisengageElapsed = 0.f;
	}

	const FString GuestId = ResolveGuestId(By);
	if (!GuestId.IsEmpty())
	{
		if (SafeAction == ECalAction::Taunt)
		{
			const float BaseTauntThreat = CalyxThreat::ComputeHitThreat(AppliedDamage, SafeAction, bEmpowered, AttackerStats.ThreatScale)
				+ CalyxCombatStats::ScaleThreat(BellowBullRules::TauntThreatBonus, AttackerStats.ThreatScale);
			Ledger.RecordTaunt(GuestId, AppliedDamage, BaseTauntThreat, Now,
				CalyxThreat::TauntLeadMultiplier, CalyxThreat::TauntLeadFlat);
		}
		else
		{
			const float ThreatGain = CalyxThreat::ComputeHitThreat(AppliedDamage, SafeAction, bEmpowered, AttackerStats.ThreatScale);
			Ledger.RecordHit(GuestId, AppliedDamage, ThreatGain, Now);
		}
	}
	if (IsValid(By))
	{
		Participants.Participate(By->HuntGuestId(), ActionWeapon);
	}

	// Valve part damage & break detection (direct valve hit, Tearblast sonic tear, or Breaker Leap).
	bool bJustBrokeValve = false;
	int32 BrokenPartIdx = INDEX_NONE;
	const TCHAR* BrokenPartName = TEXT("");

	int32 TearTargetIndex = INDEX_NONE;
	int32 PartDamage = 0;
	if (!Gap.bBreaksParts)
	{
		// Too far below the Bull to loosen anything on it.
	}
	else if (SafeAction == ECalAction::Tear || SafeAction == ECalAction::Leap)
	{
		TearTargetIndex = ResolveTearPartIndex(By, PartIndex);
		if (TearTargetIndex != INDEX_NONE)
		{
			const float BasePartMult = (SafeAction == ECalAction::Tear)
				? BellowBullRules::TearPartDamageMultiplier
				: CalyxWeapons::Maul().Leap.PartTearMultiplier;
			PartDamage = CalyxCombatStats::ScalePartDamage(AppliedDamage, BasePartMult, AttackerStats.TearScale);
		}
	}
	else if (bBreakableValveHit)
	{
		TearTargetIndex = ResolvedPartIndex;
		PartDamage = CalyxCombatStats::ScalePartDamage(AppliedDamage, 1.0f, AttackerStats.TearScale);
	}

	if (TearTargetIndex == BellowBullRules::LeftValvePart && !IsLeftValveBroken() && LeftValveMaxHp > 0)
	{
		LeftValveHp = FMath::Max(0, LeftValveHp - PartDamage);
		if (LeftValveHp == 0)
		{
			RepBrokenMask |= BellowBullRules::LeftValveBit;
			bJustBrokeValve = true;
			BrokenPartIdx = BellowBullRules::LeftValvePart;
			BrokenPartName = TEXT("Left Valve");
		}
	}
	else if (TearTargetIndex == BellowBullRules::RightValvePart && !IsRightValveBroken() && RightValveMaxHp > 0)
	{
		RightValveHp = FMath::Max(0, RightValveHp - PartDamage);
		if (RightValveHp == 0)
		{
			RepBrokenMask |= BellowBullRules::RightValveBit;
			bJustBrokeValve = true;
			BrokenPartIdx = BellowBullRules::RightValvePart;
			BrokenPartName = TEXT("Right Valve");
		}
	}

	const FVector HitLoc = bValidWeakHit ? PartCenter(ResolvedPartIndex) : TargetCenter();
	const FVector HitDir = IsValid(By)
		? (HitLoc - By->GetActorLocation()).GetSafeNormal()
		: -GetActorForwardVector();

	uint8 HitFlags = 0;
	if (bValidWeakHit) HitFlags |= FBellowBullHitRep::FlagWeak;
	if (bJustBrokeValve) HitFlags |= FBellowBullHitRep::FlagPartBroken;
	if (VulnMult > 1.0f) HitFlags |= FBellowBullHitRep::FlagExposed;
	if (bEmpowered) HitFlags |= FBellowBullHitRep::FlagEmpowered;
	RecordHitFeedback(AppliedDamage, ResolvedPartIndex, SafeAction, HitFlags, HitLoc, HitDir, Now);

	const FString ByTag = PlayerTag(By);
	FCalyxTelemetry::Event(GetWorld(), TEXT("hit"), FString::Printf(
		TEXT("\"target\":\"bellow_bull\",\"by\":\"%s\",\"action\":\"%s\",\"dmg\":%d,\"raw\":%d,\"part\":%d,\"weak\":%d,\"hp\":%d,\"maxHp\":%d,\"broken\":%u,\"epoch\":%u,\"gap\":%d"),
		*ByTag, Move.Name, AppliedDamage, Damage, ResolvedPartIndex,
		bValidWeakHit ? 1 : 0, CurrentHp, CurrentMaxHp, static_cast<uint32>(RepBrokenMask), EncounterEpoch, Gap.Gap));

	if (bJustBrokeValve)
	{
		UE_LOG(LogCalyx, Display, TEXT("BellowBull valve broken: part=%d (%s) by=%s mask=0x%02x hp=%d/%d"),
			BrokenPartIdx, BrokenPartName, *ByTag, static_cast<uint32>(RepBrokenMask), CurrentHp, CurrentMaxHp);

		FCalyxTelemetry::Event(GetWorld(), TEXT("break"), FString::Printf(
			TEXT("\"kind\":\"bellow_bull\",\"part\":\"%s\",\"bit\":%d,\"by\":\"%s\",\"broken\":%u,\"hp\":%d,\"maxHp\":%d,\"epoch\":%u"),
			BrokenPartName, BrokenPartIdx, *ByTag,
			static_cast<uint32>(RepBrokenMask), CurrentHp, CurrentMaxHp, EncounterEpoch));
	}

	if (CurrentHp == 0)
	{
		UE_LOG(LogCalyx, Display, TEXT("BellowBull defeated by=%s contributors=%d mask=0x%02x resetSec=%.1f"),
			*ByTag, Ledger.ParticipantCount(), static_cast<uint32>(RepBrokenMask), BellowBullRules::ResetDelaySec);

		FCalyxTelemetry::Event(GetWorld(), TEXT("kill"), FString::Printf(
			TEXT("\"kind\":\"bellow_bull\",\"by\":\"%s\",\"participants\":%d,\"broken\":%u,\"resetSec\":%.1f,\"epoch\":%u"),
			*ByTag, Ledger.ParticipantCount(), static_cast<uint32>(RepBrokenMask),
			BellowBullRules::ResetDelaySec, EncounterEpoch));

		EnterPhase(EBellowBullPhase::Dead, BellowBullRules::ResetDelaySec);
		return AppliedDamage;
	}

	// Elemental buildup and reactions (Frost/Nova Brittle, Shock/Tether/Beam/Overdrive-Maul Stun, Fire/Blaze burn buildup).
	const bool bOverdriveMaul = (ActionWeapon == ECalyxWeapon::Maul)
		&& (SafeAction != ECalAction::Overdrive)
		&& (bEmpowered || (IsValid(By) && By->Combat && By->Combat->IsOverdriveActive()));
	FCalElementResult ElemRes;
	if (SafeAction != ECalAction::None)
	{
		ElemRes = Elements.Apply(SafeAction, Now, false, false, bEmpowered || bOverdriveMaul, AttackerStats.FrostScale, Gap.Status);
		if (ElemRes.bFrostTriggered)
		{
			UE_LOG(LogCalyx, Display, TEXT("BellowBull status=Brittle dur=%.1fs"), CalyxMachines::Status().FrostDurationSec);
		}
		if (ElemRes.bShockTriggered)
		{
			UE_LOG(LogCalyx, Display, TEXT("BellowBull status=ShockStun dur=%.1fs"), ElemRes.StunDurationSec);
		}
	}

	// Move effects (Taunt, Exposed / Cleave armor shred, Frost windup chill).
	if (SafeAction == ECalAction::Taunt && !GuestId.IsEmpty())
	{
		TauntedGuestId = GuestId;
		TauntedUntil = Now + static_cast<double>(FMath::Max(Move.ShieldSec, CalyxThreat::TauntFixateSec));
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
		const double OldStart = PhaseStartServerTime;
		const double NewStart = FMath::Min(Now, PhaseStartServerTime + static_cast<double>(Move.ChillDelaySec));
		const double Shift = NewStart - OldStart;
		PhaseStartServerTime = NewStart;
		if (Cast.Shape != EBellowBullTelegraph::None && Shift > 0.0)
		{
			Cast.ImpactServerTime += Shift;
		}
	}

	// Valve break triggers full 3.2s stagger; Shock status triggers 3.5s stun respecting stun-DR cooldown;
	// Shock Tether disrupts charging Brace/Rush (boss resists part of duration) or briefly roots pursuit.
	float StaggerSec = 0.f;
	if (bJustBrokeValve)
	{
		StaggerSec = FMath::Max(StaggerSec, BellowBullRules::StaggerBreakDurationSec);
	}
	if (ElemRes.bShockTriggered && Now >= ShockStunImmuneUntil)
	{
		StaggerSec = FMath::Max(StaggerSec, ElemRes.StunDurationSec);
		ShockStunImmuneUntil = Now + static_cast<double>(ElemRes.StunDurationSec + BellowBullRules::ShockStunCooldownSec);
		TetherImmuneUntil = FMath::Max(TetherImmuneUntil, Now + static_cast<double>(ElemRes.StunDurationSec + CalyxThreat::TetherBossResistCooldownSec));
	}
	if (SafeAction == ECalAction::Tether && Now >= TetherImmuneUntil)
	{
		const bool bChargingRam = (CurrentPhase == EBellowBullPhase::Brace || CurrentPhase == EBellowBullPhase::Rush);
		if (bChargingRam)
		{
			RootedUntil = FMath::Max(RootedUntil, Now + static_cast<double>(CalyxThreat::TetherBossRootSec));
			StaggerSec = FMath::Max(StaggerSec, CalyxThreat::TetherBossRootSec);
			TetherImmuneUntil = Now + static_cast<double>(CalyxThreat::TetherBossRootSec + CalyxThreat::TetherBossResistCooldownSec);
			UE_LOG(LogCalyx, Display, TEXT("BellowBull tethered during charge: resisted stun %.1fs"), CalyxThreat::TetherBossRootSec);
		}
		else if (CurrentPhase == EBellowBullPhase::Pursue)
		{
			RootedUntil = FMath::Max(RootedUntil, Now + static_cast<double>(CalyxThreat::TetherBossPursuitRootSec));
			TetherImmuneUntil = Now + static_cast<double>(CalyxThreat::TetherBossPursuitRootSec + CalyxThreat::TetherBossResistCooldownSec);
		}
	}

	if (StaggerSec > 0.f)
	{
		EnterPhase(EBellowBullPhase::Stagger, StaggerSec);
		SyncThreatCue(IsValid(By) && CurrentTargetGuestId == GuestId ? By : nullptr);
		return AppliedDamage;
	}

	// Pull from peaceful Idle on first hit.
	if (CurrentPhase == EBellowBullPhase::Idle)
	{
		if (!GuestId.IsEmpty())
		{
			CurrentTargetGuestId = GuestId;
		}
		SweepReadyAt = Now + 1.0;
		RushReadyAt = Now + 1.5;
		SmashReadyAt = Now + 0.8;
		PressureReadyAt = Now + static_cast<double>(BellowBullRules::PressureInitialDelaySec);
		EnterPhase(EBellowBullPhase::Pursue, 0.f);
		SyncThreatCue(IsValid(By) && CurrentTargetGuestId == GuestId ? By : nullptr);
		return AppliedDamage;
	}

	SyncThreatCue(IsValid(By) && CurrentTargetGuestId == GuestId ? By : nullptr);
	ForceNetUpdate();
	return AppliedDamage;
}

// ============================================================================
// Reset & Phase Transitions
// ============================================================================

void ABellowBull::ClearCastGeometry()
{
	Cast.Shape = EBellowBullTelegraph::None;
	Cast.Length = 0.f;
	Cast.Radius = 0.f;
	Cast.ArcFromDeg = 0.f;
	Cast.ArcToDeg = 0.f;
	Cast.JetHalfWidthDeg = 0.f;
	Cast.RequiredSoakers = 1;
	Cast.ImpactServerTime = 0.0;
}

void ABellowBull::ServerResetEncounter()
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
	TauntedGuestId.Reset();
	CurrentTargetGuestId.Reset();
	Ledger.Reset();
	Participants.Reset();
	CastHitGuests.Reset();
	VentHitStateByGuest.Reset();
	ClearCastGeometry();
	ThreatCue.Reset();
	CalyxThreat::ClearMarks(ActiveMarks, MarkCasters);

	SweepReadyAt = 0.0;
	RushReadyAt = 0.0;
	SmashReadyAt = 0.0;
	PressureReadyAt = 0.0;
	ShockStunImmuneUntil = 0.0;
	TetherImmuneUntil = 0.0;
	RootedUntil = 0.0;
	WreckHeldUntil = 0.0;
	LastAttackChoice = BellowBullRules::EAttackChoice::None;
	bDidPhaseImpact = false;
	PrevVent01 = 0.f;
	RushTravelledCm = 0.f;
	DisengageElapsed = 0.f;
	bWipeGraceActive = false;
	CurrentVelocity = FVector::ZeroVector;

	SetActorLocationAndRotation(HomeLocation, FRotator(0.f, HomeYaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	PrevTickLocation = HomeLocation;
	PrevTickYaw = HomeYaw;
	SmoothedTurnRateDegPerSec = 0.f;

	RefreshCachedPlayers();
	RefreshEncounterScaling(true);

	UE_LOG(LogCalyx, Display, TEXT("BellowBull reset epoch=%u hp=%d/%d players=%d"),
		EncounterEpoch, CurrentHp, CurrentMaxHp, ScaledPlayerCount);

	EnterPhase(EBellowBullPhase::Idle, 0.f, true);
}

void ABellowBull::OnRep_Hp(int32 /*OldHp*/)
{
}

void ABellowBull::OnRep_BrokenMask(uint8 /*OldBrokenMask*/)
{
}

void ABellowBull::OnRep_Phase(EBellowBullPhase OldPhase)
{
	if (CurrentPhase == EBellowBullPhase::Idle && OldPhase != EBellowBullPhase::Idle)
	{
		CurrentVelocity = FVector::ZeroVector;
		SmoothedTurnRateDegPerSec = 0.f;
		PrevTickLocation = GetActorLocation();
		PrevTickYaw = GetActorRotation().Yaw;
	}

	FCalyxTelemetry::Event(GetWorld(), TEXT("saw_phase"), FString::Printf(
		TEXT("\"kind\":\"bellow_bull\",\"from\":\"%s\",\"to\":\"%s\",\"hp\":%d,\"broken\":%u,\"epoch\":%u"),
		PhaseName(OldPhase), PhaseName(CurrentPhase),
		CurrentHp, static_cast<uint32>(RepBrokenMask), EncounterEpoch));
}

void ABellowBull::EnterPhase(EBellowBullPhase NewPhase, float DurationSeconds, bool bFromReset)
{
	const EBellowBullPhase OldPhase = CurrentPhase;
	CurrentPhase = NewPhase;
	if (HasAuthority() && (NewPhase == EBellowBullPhase::Dead || OldPhase == EBellowBullPhase::Dead))
	{
		UHuntPlayerComponent::NotifyWreck(*this, EncounterEpoch, Participants);
	}
	++PhaseSerial;
	PhaseStartServerTime = GetSyncedTimeSeconds();
	PhaseDuration = FMath::Max(0.f, DurationSeconds);
	bDidPhaseImpact = false;
	PrevVent01 = 0.f;
	RushTravelledCm = 0.f;
	CastHitGuests.Reset();
	VentHitStateByGuest.Reset();

	if (NewPhase == EBellowBullPhase::Dead)
	{
		RootedUntil = 0.0;
		ThreatCue.Reset();
		CalyxThreat::ClearMarks(ActiveMarks, MarkCasters);
	}
	else if (NewPhase == EBellowBullPhase::Idle)
	{
		RootedUntil = 0.0;
		ThreatCue.Reset();
	}

	if (NewPhase == EBellowBullPhase::Idle
		|| NewPhase == EBellowBullPhase::Pursue
		|| NewPhase == EBellowBullPhase::Recover
		|| NewPhase == EBellowBullPhase::Stagger
		|| NewPhase == EBellowBullPhase::Dead)
	{
		ClearCastGeometry();
	}

	if (NewPhase != EBellowBullPhase::Pursue && NewPhase != EBellowBullPhase::Rush)
	{
		CurrentVelocity = FVector::ZeroVector;
	}

	if (bFromReset || OldPhase != NewPhase)
	{
		UE_LOG(LogCalyx, Display, TEXT("BellowBull phase %s -> %s (dur=%.2fs hp=%d/%d mask=0x%02x)"),
			PhaseName(OldPhase), PhaseName(NewPhase), PhaseDuration,
			CurrentHp, CurrentMaxHp, static_cast<uint32>(RepBrokenMask));
	}

	FCalyxTelemetry::Event(GetWorld(), TEXT("phase"), FString::Printf(
		TEXT("\"kind\":\"bellow_bull\",\"from\":\"%s\",\"to\":\"%s\",\"hp\":%d,\"maxHp\":%d,\"broken\":%u,\"players\":%d,\"reset\":%d,\"epoch\":%u"),
		PhaseName(OldPhase), PhaseName(NewPhase),
		CurrentHp, CurrentMaxHp, static_cast<uint32>(RepBrokenMask),
		ScaledPlayerCount, bFromReset ? 1 : 0, EncounterEpoch));

	// A break must remove its query shapes before the next player's arrow lands.
	if (HasActorBegunPlay()) UpdateRig(0.f);
	if (NewPhase == EBellowBullPhase::Dead && OldPhase != EBellowBullPhase::Dead)
		CalyxJobWorld::Credit(*this, Participants, ECalJobEvent::Kill, TEXT("bull"));
	ForceNetUpdate();
}

// ============================================================================
// Loot Credit
// ============================================================================

void ABellowBull::CreditRescue(const ACalyxCharacter& Helper, const ACalyxCharacter& Ally)
{
	if (!HasAuthority() || IsIdle() || !Helper.GetController() || !Ally.GetController()) return;
	if (!BellowBullRules::IsInFoundryYard(Helper.GetActorLocation(), ArenaCenter)
		|| !BellowBullRules::IsInFoundryYard(Ally.GetActorLocation(), ArenaCenter)) return;
	if (!Ledger.RecordRescue(Helper.HuntGuestId(), Ally.HuntGuestId())) return;
	Participants.Participate(Helper.HuntGuestId(), Helper.Weapon);
	// A rescue can finish while the Bull falls. The old award is no longer available after reset.
	if (IsDead()) UHuntPlayerComponent::NotifyWreck(*this, EncounterEpoch, Participants);
	FCalyxTelemetry::Event(GetWorld(), TEXT("support"), FString::Printf(
		TEXT("\"kind\":\"bellow_bull\",\"who\":\"%s\",\"ally\":\"%s\",\"epoch\":%u"),
		*PlayerTag(&Helper), *PlayerTag(&Ally), EncounterEpoch));
}

bool ABellowBull::EarnedSalvage(const ACalyxCharacter* Player) const
{
	return HasAuthority()
		&& IsDead()
		&& IsValid(Player)
		&& !Player->IsActorBeingDestroyed()
		&& !Player->IsHidden()
		&& Participants.CanClaim(Player->HuntGuestId());
}

bool ABellowBull::HasClaimLineOfSight(const ACalyxCharacter* Player) const
{
	const UWorld* World = GetWorld();
	if (!World || !IsValid(Player))
	{
		return false;
	}
	const FVector From = Player->GetActorLocation() + FVector(0.f, 0.f, 40.f);
	const FVector To = GetActorLocation() + FVector(0.f, 0.f, 60.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxBullClaimLOS), false);
	Params.AddIgnoredActor(Player);
	Params.AddIgnoredActor(this);
	FHitResult Hit;
	return !World->LineTraceSingleByObjectType(Hit, From, To, FCollisionObjectQueryParams(ECC_WorldStatic), Params);
}

bool ABellowBull::CanClaimLoot(const ACalyxCharacter* Player) const
{
	if (!EarnedSalvage(Player))
	{
		return false;
	}
	if (!Player->CanAct() || !Player->GetController())
	{
		return false;
	}
	if (const ACalyxPlayerState* PS = Player->GetPlayerState<ACalyxPlayerState>(); PS && (PS->IsAway() || PS->IsInactive()))
	{
		return false;
	}
	const FVector PlayerLoc = Player->GetActorLocation();
	const FVector MyLoc = GetActorLocation();
	if (!BellowBullRules::IsInFoundryYard(PlayerLoc, ArenaCenter))
	{
		return false;
	}
	if (FMath::Abs(PlayerLoc.Z - MyLoc.Z) > MaxLootClaimDeltaZCm)
	{
		return false;
	}
	if (FVector::Dist2D(PlayerLoc, MyLoc) > LootClaimRadiusCm())
	{
		return false;
	}
	return HasClaimLineOfSight(Player);
}

bool ABellowBull::ServerTryClaimLoot(ACalyxCharacter* Player)
{
	if (!HasAuthority() || !CanClaimLoot(Player))
	{
		return false;
	}
	const uint8 SalvagedParts = SalvagePartMask();
	return Player->Hunt && Player->Hunt->ServerGrant(*this, Participants,
		{TEXT("bellow_bull"), SalvagedParts, SalvagedParts, EncounterEpoch, false, Level()});
}

// ============================================================================
// Target Selection & Locked Cast Setup
// ============================================================================

ACalyxCharacter* ABellowBull::FindProximityAggroTarget(const FYardSnapshot& Snapshot) const
{
	const FVector MyLoc = GetActorLocation();
	ACalyxCharacter* Closest = nullptr;
	double BestDistSq = FMath::Square(static_cast<double>(BellowBullRules::AutoAggroRadiusCm));

	for (ACalyxCharacter* Candidate : Snapshot.ActiveFighters)
	{
		if (!IsActiveYardPlayer(Candidate, false))
		{
			continue;
		}
		const FVector Loc = Candidate->GetActorLocation();
		if (BellowBullRules::IsInArrivalAlcove(Loc, ArenaCenter))
		{
			continue;
		}
		const double DistSq = FVector::DistSquared2D(MyLoc, Loc);
		if (DistSq <= BestDistSq)
		{
			BestDistSq = DistSq;
			Closest = Candidate;
		}
	}
	return Closest;
}

ACalyxCharacter* ABellowBull::SelectCombatTarget(const FYardSnapshot& Snapshot) const
{
	TArray<BellowBullRules::FTargetCandidate, TInlineAllocator<20>> Candidates;
	TArray<ACalyxCharacter*, TInlineAllocator<20>> CandidateActors;

	for (ACalyxCharacter* Candidate : Snapshot.ActiveFighters)
	{
		if (!IsActiveYardPlayer(Candidate, false))
		{
			continue;
		}
		const FVector Loc = Candidate->GetActorLocation();
		const FString GuestId = ResolveGuestId(Candidate);
		const bool bInAlcove = BellowBullRules::IsInArrivalAlcove(Loc, ArenaCenter);
		if (bInAlcove && !Ledger.HasThreat(GuestId))
		{
			continue;
		}
		if (bInAlcove)
		{
			// Do not chase or attack players standing inside the safe arrival alcove.
			continue;
		}
		Candidates.Add(BellowBullRules::FTargetCandidate{ GuestId, Loc });
		CandidateActors.Add(Candidate);
	}

	const int32 BestIdx = Ledger.SelectTargetIndex(
		Candidates,
		GetActorLocation(),
		TauntedGuestId,
		TauntedUntil,
		CurrentTargetGuestId,
		GetSyncedTimeSeconds());

	return CandidateActors.IsValidIndex(BestIdx) ? CandidateActors[BestIdx] : nullptr;
}

ACalyxCharacter* ABellowBull::SelectPressureTarget(const FYardSnapshot& Snapshot) const
{
	TArray<ACalyxCharacter*, TInlineAllocator<20>> Eligible;
	for (ACalyxCharacter* Candidate : Snapshot.ActiveFighters)
	{
		if (!IsActiveYardPlayer(Candidate, false))
		{
			continue;
		}
		if (BellowBullRules::IsInArrivalAlcove(Candidate->GetActorLocation(), ArenaCenter))
		{
			continue;
		}
		Eligible.Add(Candidate);
	}

	if (Eligible.IsEmpty())
	{
		return nullptr;
	}
	if (Eligible.Num() == 1)
	{
		return Eligible[0];
	}

	// In groups, prefer a party member who is not the current tank target so the group reacts together.
	ACalyxCharacter* Fallback = Eligible[0];
	const int32 SeedIdx = static_cast<int32>((PhaseSerial + EncounterEpoch) % static_cast<uint32>(Eligible.Num()));
	for (int32 Offset = 0; Offset < Eligible.Num(); ++Offset)
	{
		ACalyxCharacter* Candidate = Eligible[(SeedIdx + Offset) % Eligible.Num()];
		if (ResolveGuestId(Candidate) != CurrentTargetGuestId)
		{
			return Candidate;
		}
	}
	return Fallback;
}

void ABellowBull::StartSweepCast(const FVector& FacingDir2D)
{
	const FVector Dir = FacingDir2D.IsNearlyZero() ? GetActorForwardVector().GetSafeNormal2D() : FacingDir2D.GetSafeNormal2D();
	SetActorRotation(FRotator(0.f, Dir.Rotation().Yaw, 0.f));

	const BellowBullRules::FSweepArc Arc = BellowBullRules::ComputeSweepArc(RepBrokenMask);
	const FVector Origin(GetActorLocation().X, GetActorLocation().Y, ArenaCenter.Z);
	const double Now = GetSyncedTimeSeconds();

	++Cast.Serial;
	Cast.Shape = EBellowBullTelegraph::Cone;
	Cast.Origin = Origin;
	Cast.Dir = Dir;
	Cast.Length = BellowBullRules::SweepLengthCm;
	Cast.Radius = 0.f;
	Cast.ArcFromDeg = Arc.FromDeg;
	Cast.ArcToDeg = Arc.ToDeg;
	Cast.JetHalfWidthDeg = BellowBullRules::SweepHalfWidthDeg;
	Cast.Target = Origin + Dir * BellowBullRules::SweepLengthCm;
	Cast.RequiredSoakers = 1;
	Cast.ImpactServerTime = Now + static_cast<double>(BellowBullRules::ChargeDurationSec);

	LastAttackChoice = BellowBullRules::EAttackChoice::Sweep;
	const float Cooldown = (IsLeftValveBroken() || IsRightValveBroken())
		? BellowBullRules::SweepCooldownOneValveSec
		: BellowBullRules::SweepCooldownIntactSec;
	SweepReadyAt = Now + static_cast<double>(BellowBullRules::ChargeDurationSec + BellowBullRules::VentDurationSec + Cooldown);

	EnterPhase(EBellowBullPhase::Charge, BellowBullRules::ChargeDurationSec);
}

void ABellowBull::StartRushCast(const FVector& FacingDir2D, float RushLengthCm)
{
	const FVector Dir = FacingDir2D.IsNearlyZero() ? GetActorForwardVector().GetSafeNormal2D() : FacingDir2D.GetSafeNormal2D();
	SetActorRotation(FRotator(0.f, Dir.Rotation().Yaw, 0.f));

	const FVector Origin(GetActorLocation().X, GetActorLocation().Y, ArenaCenter.Z);
	const float ClampedLen = FMath::Clamp(RushLengthCm, BellowBullRules::RushMinLengthCm, BellowBullRules::RushMaxLengthCm);
	const float RushDur = BellowBullRules::ComputeRushDurationSec(ClampedLen);
	const double Now = GetSyncedTimeSeconds();

	++Cast.Serial;
	Cast.Shape = EBellowBullTelegraph::Line;
	Cast.Origin = Origin;
	Cast.Dir = Dir;
	Cast.Length = ClampedLen;
	Cast.Radius = BellowBullRules::RushHalfWidthCm;
	Cast.ArcFromDeg = 0.f;
	Cast.ArcToDeg = 0.f;
	Cast.JetHalfWidthDeg = 0.f;
	Cast.Target = Origin + Dir * ClampedLen;
	Cast.RequiredSoakers = 1;
	Cast.ImpactServerTime = Now + static_cast<double>(BellowBullRules::BraceDurationSec);

	LastAttackChoice = BellowBullRules::EAttackChoice::Rush;
	const float Cooldown = AreBothValvesBroken()
		? BellowBullRules::RushCooldownEnragedSec
		: BellowBullRules::RushCooldownNormalSec;
	RushReadyAt = Now + static_cast<double>(BellowBullRules::BraceDurationSec + RushDur + Cooldown);

	EnterPhase(EBellowBullPhase::Brace, BellowBullRules::BraceDurationSec);
}

void ABellowBull::StartSmashCast(const FVector& FacingDir2D)
{
	const FVector Dir = FacingDir2D.IsNearlyZero() ? GetActorForwardVector().GetSafeNormal2D() : FacingDir2D.GetSafeNormal2D();
	SetActorRotation(FRotator(0.f, Dir.Rotation().Yaw, 0.f));

	const FVector BullPos(GetActorLocation().X, GetActorLocation().Y, ArenaCenter.Z);
	const FVector Center = BellowBullRules::ClampToPursuitRadius(
		BullPos + Dir * BellowBullRules::SmashForwardOffsetCm, ArenaCenter);
	const double Now = GetSyncedTimeSeconds();

	++Cast.Serial;
	Cast.Shape = EBellowBullTelegraph::Circle;
	Cast.Origin = Center;
	Cast.Dir = Dir;
	Cast.Length = 0.f;
	Cast.Radius = BellowBullRules::SmashRadiusCm;
	Cast.ArcFromDeg = 0.f;
	Cast.ArcToDeg = 0.f;
	Cast.JetHalfWidthDeg = 0.f;
	Cast.Target = Center;
	Cast.RequiredSoakers = 1;
	Cast.ImpactServerTime = Now + static_cast<double>(
		BellowBullRules::HeaveDurationSec + BellowBullRules::SmashDurationSec * BellowBullRules::SmashImpactFraction);

	LastAttackChoice = BellowBullRules::EAttackChoice::Smash;
	const float Cooldown = AreBothValvesBroken()
		? BellowBullRules::SmashCooldownEnragedSec
		: BellowBullRules::SmashCooldownNormalSec;
	SmashReadyAt = Now + static_cast<double>(BellowBullRules::HeaveDurationSec + BellowBullRules::SmashDurationSec + Cooldown);

	EnterPhase(EBellowBullPhase::Heave, BellowBullRules::HeaveDurationSec);
}

void ABellowBull::StartPressureCast(const ACalyxCharacter* AnchorPlayer, int32 ActiveYardCount)
{
	const FVector AnchorLoc = IsValid(AnchorPlayer)
		? BellowBullRules::ClampToPursuitRadius(AnchorPlayer->GetActorLocation(), ArenaCenter)
		: BellowBullRules::ClampToPursuitRadius(GetActorLocation(), ArenaCenter);
	FVector Dir = (AnchorLoc - GetActorLocation()).GetSafeNormal2D();
	if (Dir.IsNearlyZero())
	{
		Dir = GetActorForwardVector().GetSafeNormal2D();
	}
	SetActorRotation(FRotator(0.f, Dir.Rotation().Yaw, 0.f));

	const int32 Required = BellowBullRules::ComputeRequiredSoakers(ActiveYardCount);
	const double Now = GetSyncedTimeSeconds();

	++Cast.Serial;
	Cast.Shape = EBellowBullTelegraph::GoldRing;
	Cast.Origin = AnchorLoc;
	Cast.Dir = Dir;
	Cast.Length = 0.f;
	Cast.Radius = BellowBullRules::PressureRadiusCm;
	Cast.ArcFromDeg = 0.f;
	Cast.ArcToDeg = 0.f;
	Cast.JetHalfWidthDeg = 0.f;
	Cast.Target = AnchorLoc;
	Cast.RequiredSoakers = static_cast<uint8>(FMath::Clamp(Required, 1, 20));
	Cast.ImpactServerTime = Now + static_cast<double>(BellowBullRules::PressureDurationSec);

	LastAttackChoice = BellowBullRules::EAttackChoice::Pressure;
	PressureReadyAt = Now + static_cast<double>(BellowBullRules::PressureDurationSec + BellowBullRules::PressureCooldownSec);

	EnterPhase(EBellowBullPhase::Pressure, BellowBullRules::PressureDurationSec);
}

// ============================================================================
// Authoritative Attack Damage Delivery (Routes Through Hunt->ServerApplyDamage)
// ============================================================================

void ABellowBull::DeliverAttackDamage(ACalyxCharacter* Player, int32 AttackDamage, const FVector& SourceOrigin, int32 AttackIndex)
{
	if (!IsValid(Player) || !Player->Hunt || AttackDamage <= 0)
	{
		return;
	}
	const bool bGuarding = Player->Combat && Player->Combat->IsGuarding();
	Player->Hunt->ServerApplyDamage(AttackDamage, SourceOrigin, this, AttackIndex);
	if (bGuarding && IsEngaged() && !Player->Hunt->IsDefeated())
	{
		const FCalGearStats GuardStats = CalyxCombatStats::StatsFor(Player, ECalyxWeapon::Spear);
		const float GuardThreat = CalyxThreat::ComputeGuardBlockThreat(AttackDamage, GuardStats.ThreatScale);
		Ledger.RecordGuardBlock(ResolveGuestId(Player), GuardThreat, GetSyncedTimeSeconds());
		SyncThreatCue();
	}
}

void ABellowBull::DeliverVentTickDamage(float InPrevVent01, float InCurrVent01, double Now)
{
	if (!HasAuthority() || AreBothValvesBroken())
	{
		return;
	}

	FYardSnapshot Snapshot;
	GatherYardSnapshot(Snapshot);
	const FVector Origin = CastOrigin();
	const FVector Dir = CastDir();
	const int32 TickDamage = BellowBullRules::ScaleAttackDamage(BellowBullRules::BaseSweepTickDamage, ScaledPlayerCount);

	for (ACalyxCharacter* Player : Snapshot.ActiveFighters)
	{
		if (!IsActiveYardPlayer(Player, false))
		{
			continue;
		}
		if (!BellowBullRules::IsPointInClampedSweep(Player->GetActorLocation(), Origin, Dir, InPrevVent01, InCurrVent01, RepBrokenMask))
		{
			continue;
		}

		const FString GuestId = ResolveGuestId(Player);
		TPair<double, int32>& State = VentHitStateByGuest.FindOrAdd(GuestId, TPair<double, int32>(-1000.0, 0));
		if (State.Value >= BellowBullRules::VentMaxHitsPerCast
			|| (Now - State.Key) < static_cast<double>(BellowBullRules::VentHitIntervalSec))
		{
			continue;
		}

		State.Key = Now;
		++State.Value;

		if (Player->IsEvadingDamage())
		{
			FCalyxTelemetry::Event(GetWorld(), TEXT("evade"), FString::Printf(
				TEXT("\"kind\":\"bellow_bull\",\"who\":\"%s\",\"attack\":\"Vapor Sweep\",\"epoch\":%u"),
				*PlayerTag(Player), EncounterEpoch));
			continue;
		}

		DeliverAttackDamage(Player, TickDamage, Origin, AttackIdxSweep);
	}
}

void ABellowBull::DeliverRushSweepDamage(float PrevTravelCm, float CurrTravelCm)
{
	if (!HasAuthority())
	{
		return;
	}

	FYardSnapshot Snapshot;
	GatherYardSnapshot(Snapshot);
	const FVector Origin = CastOrigin();
	const FVector Dir = CastDir();
	const FVector SourceAt = GetActorLocation();
	const int32 RushDamage = BellowBullRules::ScaleAttackDamage(BellowBullRules::BaseRushDamage, ScaledPlayerCount);

	for (ACalyxCharacter* Player : Snapshot.ActiveFighters)
	{
		if (!IsActiveYardPlayer(Player, false))
		{
			continue;
		}
		const FString GuestId = ResolveGuestId(Player);
		if (CastHitGuests.Contains(GuestId))
		{
			continue;
		}
		if (!BellowBullRules::IsPointInRushSweep(Player->GetActorLocation(), Origin, Dir, PrevTravelCm, CurrTravelCm, Cast.Radius))
		{
			continue;
		}

		CastHitGuests.Add(GuestId);
		if (Player->IsEvadingDamage())
		{
			FCalyxTelemetry::Event(GetWorld(), TEXT("evade"), FString::Printf(
				TEXT("\"kind\":\"bellow_bull\",\"who\":\"%s\",\"attack\":\"Bellow Ram\",\"epoch\":%u"),
				*PlayerTag(Player), EncounterEpoch));
			continue;
		}

		DeliverAttackDamage(Player, RushDamage, SourceAt, AttackIdxRush);
	}
}

void ABellowBull::DeliverSmashDamage()
{
	if (!HasAuthority())
	{
		return;
	}

	FYardSnapshot Snapshot;
	GatherYardSnapshot(Snapshot);
	const FVector Center = CastOrigin();
	const int32 SmashDamage = BellowBullRules::ScaleAttackDamage(BellowBullRules::BaseSmashDamage, ScaledPlayerCount);

	for (ACalyxCharacter* Player : Snapshot.ActiveFighters)
	{
		if (!IsActiveYardPlayer(Player, false))
		{
			continue;
		}
		if (!BellowBullRules::IsPointInCircle(Player->GetActorLocation(), Center, Cast.Radius))
		{
			continue;
		}
		if (Player->IsEvadingDamage())
		{
			FCalyxTelemetry::Event(GetWorld(), TEXT("evade"), FString::Printf(
				TEXT("\"kind\":\"bellow_bull\",\"who\":\"%s\",\"attack\":\"Foundry Smash\",\"epoch\":%u"),
				*PlayerTag(Player), EncounterEpoch));
			continue;
		}

		DeliverAttackDamage(Player, SmashDamage, Center, AttackIdxSmash);
	}
}

void ABellowBull::DeliverPressureCollapseDamage()
{
	if (!HasAuthority())
	{
		return;
	}

	FYardSnapshot Snapshot;
	GatherYardSnapshot(Snapshot);
	const FVector Center = CastOrigin();
	const float Radius = Cast.Radius > 0.f ? Cast.Radius : BellowBullRules::PressureRadiusCm;

	TArray<ACalyxCharacter*, TInlineAllocator<20>> Soakers;
	for (ACalyxCharacter* Player : Snapshot.ActiveFighters)
	{
		if (!IsActiveYardPlayer(Player, true))
		{
			continue;
		}
		if (BellowBullRules::IsPointInCircle(Player->GetActorLocation(), Center, Radius))
		{
			Soakers.Add(Player);
		}
	}

	const BellowBullRules::FPressureOutcome Outcome = BellowBullRules::EvaluatePressureCollapse(
		Soakers.Num(), CastRequiredSoakers(), ScaledPlayerCount);

	FCalyxTelemetry::Event(GetWorld(), TEXT("pressure_collapse"), FString::Printf(
		TEXT("\"kind\":\"bellow_bull\",\"soakers\":%d,\"required\":%d,\"contained\":%d,\"unsoaked\":%d,\"dmg\":%d,\"epoch\":%u"),
		Soakers.Num(), CastRequiredSoakers(), Outcome.bContained ? 1 : 0,
		Outcome.bUnsoakedYardBurst ? 1 : 0,
		Outcome.bUnsoakedYardBurst ? Outcome.UnsoakedDamage : Outcome.SoakerDamage, EncounterEpoch));

	if (Outcome.bUnsoakedYardBurst)
	{
		for (ACalyxCharacter* Player : Snapshot.ActiveFighters)
		{
			if (!IsActiveYardPlayer(Player, false))
			{
				continue;
			}
			if (BellowBullRules::IsInArrivalAlcove(Player->GetActorLocation(), ArenaCenter))
			{
				continue;
			}
			if (Player->IsEvadingDamage())
			{
				FCalyxTelemetry::Event(GetWorld(), TEXT("evade"), FString::Printf(
					TEXT("\"kind\":\"bellow_bull\",\"who\":\"%s\",\"attack\":\"Pressure Collapse\",\"epoch\":%u"),
					*PlayerTag(Player), EncounterEpoch));
				continue;
			}
			DeliverAttackDamage(Player, Outcome.UnsoakedDamage, Center, AttackIdxPressure);
		}
		return;
	}

	for (ACalyxCharacter* Player : Soakers)
	{
		if (!IsActiveYardPlayer(Player, false))
		{
			continue;
		}
		if (Player->IsEvadingDamage())
		{
			FCalyxTelemetry::Event(GetWorld(), TEXT("evade"), FString::Printf(
				TEXT("\"kind\":\"bellow_bull\",\"who\":\"%s\",\"attack\":\"Pressure Collapse\",\"epoch\":%u"),
				*PlayerTag(Player), EncounterEpoch));
			continue;
		}
		DeliverAttackDamage(Player, Outcome.SoakerDamage, Center, AttackIdxPressure);
	}
}

// ============================================================================
// Flat Foundry Yard Locomotion
// ============================================================================

void ABellowBull::TurnToward(const FVector& TargetLoc, float TurnRateDegPerSec, float Dt)
{
	FVector ToTarget = TargetLoc - GetActorLocation();
	ToTarget.Z = 0.0;
	if (ToTarget.SizeSquared() < 1.0)
	{
		return;
	}
	TurnTowardYaw(static_cast<float>(ToTarget.Rotation().Yaw), TurnRateDegPerSec, Dt);
}

void ABellowBull::TurnTowardYaw(float DesiredYawDeg, float TurnRateDegPerSec, float Dt)
{
	if (TurnRateDegPerSec <= 0.f || Dt <= 0.f)
	{
		return;
	}
	const float CurrentYaw = GetActorRotation().Yaw;
	const float DeltaYaw = FRotator::NormalizeAxis(DesiredYawDeg - CurrentYaw);
	const float MaxStep = TurnRateDegPerSec * Dt;
	const float NextYaw = CurrentYaw + FMath::Clamp(DeltaYaw, -MaxStep, MaxStep);
	SetActorRotation(FRotator(0.f, NextYaw, 0.f));
}

bool ABellowBull::StepToward2D(const FVector& Goal, float SpeedCmPerSec, float Dt, float StopDistanceCm)
{
	if (Dt <= KINDA_SMALL_NUMBER || SpeedCmPerSec <= 0.f)
	{
		CurrentVelocity = FVector::ZeroVector;
		return false;
	}

	const FVector OldLoc = GetActorLocation();
	const FVector ClampedGoal = BellowBullRules::ClampToPursuitRadius(Goal, ArenaCenter);
	FVector Delta = ClampedGoal - OldLoc;
	Delta.Z = 0.0;
	const double Dist = Delta.Size2D();
	if (Dist <= static_cast<double>(StopDistanceCm) + 1.0)
	{
		CurrentVelocity = FVector::ZeroVector;
		return false;
	}

	const float SafeDt = FMath::Min(Dt, 0.1f);
	const double Step = FMath::Min(Dist - static_cast<double>(StopDistanceCm), static_cast<double>(SpeedCmPerSec * SafeDt));
	if (Step <= 0.5)
	{
		CurrentVelocity = FVector::ZeroVector;
		return false;
	}

	const FVector Candidate = OldLoc + (Delta / Dist) * Step;
	const FVector NextLoc = BellowBullRules::ClampToPursuitRadius(Candidate, ArenaCenter);
	SetActorLocation(NextLoc, false);
	CurrentVelocity = (NextLoc - OldLoc) / SafeDt;
	return true;
}

// ============================================================================
// Authoritative AI State Machine
// ============================================================================

void ABellowBull::ServerTickAI(float Dt)
{
	const double Now = GetSyncedTimeSeconds();
	const float Elapsed = static_cast<float>(Now - PhaseStartServerTime);

	if (CurrentPhase == EBellowBullPhase::Dead)
	{
		CurrentVelocity = FVector::ZeroVector;
		const double WorldNow = GetWorld()->GetTimeSeconds(), Held = Participants.HeldUntil(WorldNow);
		const double HeldUntil = Held > 0.0 ? Now + (Held - WorldNow) : 0.0;
		// The two clocks may drift by a frame. Only a real change is worth sending.
		if (FMath::Abs(HeldUntil - WreckHeldUntil) > 0.25) WreckHeldUntil = HeldUntil;
		if (Elapsed >= BellowBullRules::ResetDelaySec && Held <= 0.0)
		{
			ServerResetEncounter();
		}
		return;
	}

	PerceptionCooldown -= Dt;
	if (PerceptionCooldown <= 0.f)
	{
		PerceptionCooldown = PerceptionIntervalSec;
		RefreshCachedPlayers();
		Ledger.PruneExpiredThreat(Now, static_cast<double>(BellowBullRules::ThreatHoldGraceSec));
		if (IsEngaged())
		{
			SyncThreatCue();
		}
	}

	FYardSnapshot Snapshot;
	GatherYardSnapshot(Snapshot);

	// Refresh active timestamps for present yard fighters so their threat stays warm.
	for (const ACalyxCharacter* Player : Snapshot.ActiveFighters)
	{
		Ledger.MarkActive(ResolveGuestId(Player), Now);
	}

	// Periodic scaling refresh (pristine Idle freely matches yard count; in combat scales up only).
	ScalingCheckCooldown -= Dt;
	if (ScalingCheckCooldown <= 0.f)
	{
		ScalingCheckCooldown = ScalingIntervalSec;
		const bool bPristineIdle = (CurrentPhase == EBellowBullPhase::Idle)
			&& (CurrentHp == CurrentMaxHp)
			&& (RepBrokenMask == 0)
			&& (Ledger.ParticipantCount() == 0);
		if (bPristineIdle)
		{
			RefreshEncounterScaling(true);
		}
		else if (IsEngaged())
		{
			RefreshEncounterScaling(false);
		}
	}

	// Wipe & away/alcove disengage supervision while engaged.
	if (CurrentPhase != EBellowBullPhase::Idle)
	{
		const bool bAnyoneFighting = Snapshot.CombatEligibleOutsideAlcove > 0;
		if (!bAnyoneFighting)
		{
			const bool bWipe = (Snapshot.ActiveInYard == 0 && Snapshot.DefeatedInYard > 0);
			bWipeGraceActive = bWipe;
			const float GraceSec = bWipe ? BellowBullRules::WipeResetGraceSec : BellowBullRules::AwayResetGraceSec;
			DisengageElapsed += Dt;
			if (DisengageElapsed >= GraceSec)
			{
				UE_LOG(LogCalyx, Display, TEXT("BellowBull %s reset after %.1fs (active=%d defeated=%d away=%d)"),
					bWipe ? TEXT("wipe") : TEXT("disengage"), DisengageElapsed,
					Snapshot.ActiveInYard, Snapshot.DefeatedInYard, Snapshot.AwayOrHeldInYard);
				ServerResetEncounter();
				return;
			}
		}
		else
		{
			DisengageElapsed = 0.f;
			bWipeGraceActive = false;
		}
	}

	switch (CurrentPhase)
	{
	case EBellowBullPhase::Idle:
	{
		CurrentVelocity = FVector::ZeroVector;
		if (FVector::DistSquared2D(GetActorLocation(), HomeLocation) > 100.0)
		{
			StepToward2D(HomeLocation, BellowBullRules::ReturnSpeedCmPerSec, Dt, 20.f);
		}
		else
		{
			TurnTowardYaw(HomeYaw, BellowBullRules::RecoverTurnDegPerSec, Dt);
		}

		// Peaceful until a player walks close outside the safe arrival alcove (or hits us).
		if (ACalyxCharacter* Intruder = FindProximityAggroTarget(Snapshot))
		{
			CurrentTargetGuestId = ResolveGuestId(Intruder);
			SweepReadyAt = Now + 1.0;
			RushReadyAt = Now + 1.5;
			SmashReadyAt = Now + 0.8;
			PressureReadyAt = Now + static_cast<double>(BellowBullRules::PressureInitialDelaySec);
			EnterPhase(EBellowBullPhase::Pursue, 0.f);
			SyncThreatCue(Intruder);
		}
		break;
	}

	case EBellowBullPhase::Pursue:
	{
		ACalyxCharacter* Target = SelectCombatTarget(Snapshot);
		if (!Target)
		{
			CurrentTargetGuestId.Reset();
			SyncThreatCue(nullptr);
			// Walk back toward HomeLocation while waiting on wipe/away grace.
			if (FVector::Dist2D(GetActorLocation(), HomeLocation) > 40.f)
			{
				StepToward2D(HomeLocation, BellowBullRules::ReturnSpeedCmPerSec, Dt, 30.f);
				TurnToward(HomeLocation, BellowBullRules::PursueTurnDegPerSec, Dt);
			}
			else
			{
				CurrentVelocity = FVector::ZeroVector;
				TurnTowardYaw(HomeYaw, BellowBullRules::RecoverTurnDegPerSec, Dt);
			}
			return;
		}

		const FString NewTargetId = ResolveGuestId(Target);
		if (NewTargetId != CurrentTargetGuestId)
		{
			CurrentTargetGuestId = NewTargetId;
			SyncThreatCue(Target);
		}

		const FVector MyLoc = GetActorLocation();
		const FVector TargetLoc = Target->GetActorLocation();
		FVector ToTarget = TargetLoc - MyLoc;
		ToTarget.Z = 0.0;
		const float Dist = static_cast<float>(ToTarget.Size2D());
		const FVector DirToTarget = Dist > 1.f ? (ToTarget / Dist) : GetActorForwardVector().GetSafeNormal2D();
		const float FacingDot = static_cast<float>(FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), DirToTarget));
		const bool bFacing = (FacingDot >= AttackFacingCosThreshold);

		BellowBullRules::FAttackSelectInput Sel;
		Sel.BrokenMask = RepBrokenMask;
		Sel.TargetDistCm = Dist;
		Sel.RushAvailableLengthCm = BellowBullRules::ComputeRushLengthCm(MyLoc, DirToTarget, ArenaCenter);
		Sel.bFacingTarget = bFacing;
		Sel.bHasPressureTarget = (Snapshot.CombatEligibleOutsideAlcove > 0);
		Sel.Now = Now;
		Sel.SweepReadyAt = SweepReadyAt;
		Sel.RushReadyAt = RushReadyAt;
		Sel.SmashReadyAt = SmashReadyAt;
		Sel.PressureReadyAt = PressureReadyAt;
		Sel.LastChoice = LastAttackChoice;

		const BellowBullRules::EAttackChoice Choice = BellowBullRules::SelectNextAttack(Sel);
		if (Choice == BellowBullRules::EAttackChoice::Sweep)
		{
			StartSweepCast(DirToTarget);
			return;
		}
		if (Choice == BellowBullRules::EAttackChoice::Rush && Now >= RootedUntil)
		{
			StartRushCast(DirToTarget, Sel.RushAvailableLengthCm);
			return;
		}
		if (Choice == BellowBullRules::EAttackChoice::Smash)
		{
			StartSmashCast(DirToTarget);
			return;
		}
		if (Choice == BellowBullRules::EAttackChoice::Pressure)
		{
			ACalyxCharacter* Anchor = SelectPressureTarget(Snapshot);
			StartPressureCast(Anchor ? Anchor : Target, Snapshot.ActiveInYard);
			return;
		}

		// Close distance within capped pursuit radius (2350 cm) and align facing (unless Shock-tethered in place).
		if (Now < RootedUntil)
		{
			CurrentVelocity = FVector::ZeroVector;
		}
		else
		{
			const float DesiredStandoff = AreBothValvesBroken() ? 320.f : BellowBullRules::MinStandoffCm;
			StepToward2D(TargetLoc, BellowBullRules::PursueSpeedCmPerSec, Dt, DesiredStandoff);
		}
		TurnToward(TargetLoc, BellowBullRules::PursueTurnDegPerSec, Dt);
		break;
	}

	case EBellowBullPhase::Charge:
	{
		CurrentVelocity = FVector::ZeroVector;
		if (AreBothValvesBroken())
		{
			EnterPhase(EBellowBullPhase::Recover, BellowBullRules::RecoverEnragedSec);
			return;
		}
		if (Elapsed >= PhaseDuration)
		{
			Cast.ImpactServerTime = Now + static_cast<double>(BellowBullRules::VentDurationSec);
			EnterPhase(EBellowBullPhase::Vent, BellowBullRules::VentDurationSec);
		}
		break;
	}

	case EBellowBullPhase::Vent:
	{
		CurrentVelocity = FVector::ZeroVector;
		if (AreBothValvesBroken())
		{
			EnterPhase(EBellowBullPhase::Recover, BellowBullRules::RecoverEnragedSec);
			return;
		}
		const float CurrVent01 = PhaseProgress01();
		if (BellowBullRules::IsVentJetActive(CurrVent01, RepBrokenMask))
		{
			DeliverVentTickDamage(PrevVent01, CurrVent01, Now);
		}
		else if (PrevVent01 < BellowBullRules::VentActiveEnd01 && CurrVent01 >= BellowBullRules::VentActiveEnd01)
		{
			DeliverVentTickDamage(PrevVent01, BellowBullRules::VentActiveEnd01 - 0.001f, Now);
		}
		PrevVent01 = CurrVent01;

		if (Elapsed >= PhaseDuration)
		{
			EnterPhase(EBellowBullPhase::Recover, BellowBullRules::RecoverNormalSec);
		}
		break;
	}

	case EBellowBullPhase::Brace:
	{
		CurrentVelocity = FVector::ZeroVector;
		if (Elapsed >= PhaseDuration)
		{
			const float RushDur = BellowBullRules::ComputeRushDurationSec(Cast.Length);
			Cast.ImpactServerTime = Now + static_cast<double>(RushDur);
			EnterPhase(EBellowBullPhase::Rush, RushDur);
		}
		break;
	}

	case EBellowBullPhase::Rush:
	{
		const float SafeDt = FMath::Min(Dt, 0.1f);
		const float PrevDist = RushTravelledCm;
		const float StepDist = FMath::Min(BellowBullRules::RushSpeedCmPerSec * SafeDt, FMath::Max(0.f, Cast.Length - RushTravelledCm));
		const FVector OldLoc = GetActorLocation();
		const FVector Dir = CastDir();

		if (StepDist > 0.5f)
		{
			const FVector Candidate = OldLoc + Dir * StepDist;
			const FVector Clamped = BellowBullRules::ClampToPursuitRadius(Candidate, ArenaCenter);
			const float ActualStep = static_cast<float>(FVector::Dist2D(OldLoc, Clamped));
			SetActorLocation(Clamped, false);
			RushTravelledCm += ActualStep;
			CurrentVelocity = SafeDt > KINDA_SMALL_NUMBER ? (Clamped - OldLoc) / SafeDt : FVector::ZeroVector;
		}
		else
		{
			CurrentVelocity = FVector::ZeroVector;
		}

		DeliverRushSweepDamage(PrevDist, RushTravelledCm);

		if (Elapsed >= PhaseDuration || RushTravelledCm >= Cast.Length - 2.f)
		{
			const float Rec = AreBothValvesBroken() ? BellowBullRules::RecoverEnragedSec : BellowBullRules::RecoverNormalSec;
			EnterPhase(EBellowBullPhase::Recover, Rec);
		}
		break;
	}

	case EBellowBullPhase::Heave:
	{
		CurrentVelocity = FVector::ZeroVector;
		if (Elapsed >= PhaseDuration)
		{
			EnterPhase(EBellowBullPhase::Smash, BellowBullRules::SmashDurationSec);
		}
		break;
	}

	case EBellowBullPhase::Smash:
	{
		CurrentVelocity = FVector::ZeroVector;
		if (!bDidPhaseImpact && PhaseProgress01() >= BellowBullRules::SmashImpactFraction)
		{
			bDidPhaseImpact = true;
			DeliverSmashDamage();
		}
		if (Elapsed >= PhaseDuration)
		{
			const float Rec = AreBothValvesBroken() ? BellowBullRules::RecoverEnragedSec : BellowBullRules::RecoverNormalSec;
			EnterPhase(EBellowBullPhase::Recover, Rec);
		}
		break;
	}

	case EBellowBullPhase::Pressure:
	{
		CurrentVelocity = FVector::ZeroVector;
		if (!bDidPhaseImpact && Elapsed >= PhaseDuration)
		{
			bDidPhaseImpact = true;
			DeliverPressureCollapseDamage();
			EnterPhase(EBellowBullPhase::Recover, BellowBullRules::RecoverPressureSec);
		}
		break;
	}

	case EBellowBullPhase::Recover:
	{
		CurrentVelocity = FVector::ZeroVector;
		if (ACalyxCharacter* Target = SelectCombatTarget(Snapshot))
		{
			const FString NewTargetId = ResolveGuestId(Target);
			if (NewTargetId != CurrentTargetGuestId)
			{
				CurrentTargetGuestId = NewTargetId;
				SyncThreatCue(Target);
			}
			TurnToward(Target->GetActorLocation(), BellowBullRules::RecoverTurnDegPerSec, Dt);
		}
		if (Elapsed >= PhaseDuration)
		{
			EnterPhase(EBellowBullPhase::Pursue, 0.f);
		}
		break;
	}

	case EBellowBullPhase::Stagger:
	{
		CurrentVelocity = FVector::ZeroVector;
		if (Elapsed >= PhaseDuration)
		{
			EnterPhase(EBellowBullPhase::Pursue, 0.f);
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

void ABellowBull::UpdateKinematicsFeedback(float Dt)
{
	const FVector NowLoc = GetActorLocation();
	const float NowYaw = GetActorRotation().Yaw;

	if (Dt > KINDA_SMALL_NUMBER)
	{
		if (!HasAuthority())
		{
			const FVector Delta = NowLoc - PrevTickLocation;
			if (Delta.SizeSquared() < FMath::Square(LargeNetJumpCm))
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

void ABellowBull::Tick(float Dt)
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

	// Always drive external rig & collider updates AFTER movement on both server and client.
	UpdateRig(Dt);
}
