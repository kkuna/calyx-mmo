#include "CalyxPopulationCheck.h"

#if WITH_EDITOR
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxMachineLevels.h"
#include "CalyxPopulation.h"
#include "CalyxWorld.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformMisc.h"
#include "HuntPlayerComponent.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ReachMachine.h"
#include "ReachNavigation.h"
#include "ReachTraversal.h"
#include "ScrapHound.h"
#include "UnrealClient.h"

namespace CalyxPopulationCheck
{
void TickCost(UWorld* World)
{
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("CalyxServerCost"));
	if (!bEnabled || !World) return;
	static TArray<float> Work;
	static double Next = 0, Began = 0;
	const double Now = FPlatformTime::Seconds();
	if (Began == 0) { Began = Now; Next = Now + 10; }
	Work.Add(float(FMath::Max(0.0, FApp::GetDeltaTime() - FApp::GetIdleTime()) * 1000.0));
	if (Now < Next || Work.IsEmpty()) return;
	Next = Now + 10;
	Work.Sort();
	double Sum = 0;
	for (const float V : Work) Sum += V;
	int32 Machines = 0, Awake = 0, Players = 0;
	auto Count = [&](const AActor& It) { ++Machines; Awake += It.IsActorTickEnabled(); };
	for (TActorIterator<AScrapHound> It(World); It; ++It) Count(**It);
	for (TActorIterator<AReachMachine> It(World); It; ++It) Count(**It);
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It) ++Players;
	UE_LOG(LogCalyx, Display, TEXT("SERVERCOST at=%.0f ticks=%d rate=%.1f mean=%.3f p50=%.3f p99=%.3f max=%.3f machines=%d awake=%d players=%d usedMB=%.0f"),
		Now - Began, Work.Num(), Work.Num() / 10.0, Sum / Work.Num(), Work[Work.Num() / 2], Work[FMath::Min(Work.Num() - 1, Work.Num() * 99 / 100)], Work.Last(),
		Machines, Awake, Players, FPlatformMemory::GetStats().UsedVirtual / 1048576.0);
	Work.Reset();
}

namespace
{
/** The few things this check asks of either machine class. */
struct FView
{
	AScrapHound* Hound = nullptr;
	AReachMachine* Animal = nullptr;

	explicit FView(AActor* Actor) : Hound(Cast<AScrapHound>(Actor)), Animal(Cast<AReachMachine>(Actor)) {}
	bool IsValid() const { return Hound || Animal; }
	AActor* Actor() const { return Hound ? static_cast<AActor*>(Hound) : Animal; }
	const FCalMachine& Rules() const { return Hound ? Hound->Rules() : Animal->Rules(); }
	ECalTier Tier() const { return Hound ? Hound->Tier() : Animal->Tier(); }
	int32 Hp() const { return Hound ? Hound->Hp : Animal->Hp(); }
	int32 MaxHp() const { return Hound ? Hound->MaxHp : Animal->MaxHp(); }
	bool IsDead() const { return Hound ? Hound->IsDead() : Animal->IsDead(); }
	bool IsQuiet() const { return Hound ? Hound->GetPhase() == EScrapHoundPhase::Patrol : Animal->GetPhase() == EReachMachinePhase::Patrol; }
	float Windup() const { return Hound ? Hound->Windup01() : Animal->Windup01(); }
	int32 Hit(ACalyxCharacter* By, int32 Damage) const { return Hound ? Hound->ServerHit(By, Damage, false) : Animal->ServerHit(By, Damage); }
	void Reset() const { if (Hound) Hound->ServerResetEncounter(); else Animal->ServerResetEncounter(); }
	FString State() const
	{
		const FVector At = Actor()->GetActorLocation();
		return FString::Printf(TEXT("kind=%s level=%d tier=%d hp=%d/%d dead=%d x=%.0f y=%.0f"), Rules().Name, Rules().Level, int32(Tier()), Hp(), MaxHp(), IsDead() ? 1 : 0, At.X, At.Y);
	}
};

template <class T>
void ForMachines(UWorld& World, T&& Do)
{
	for (TActorIterator<AScrapHound> It(&World); It; ++It) Do(FView(*It));
	for (TActorIterator<AReachMachine> It(&World); It; ++It) Do(FView(*It));
}

bool Put(ACalyxCharacter& Player, const FVector2D& At)
{
	const float Half = Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	for (int32 I = 0; I < 40; ++I)
	{
		const double A = I * 2.4, R = 45 * FMath::Sqrt((double)I);
		const FVector2D P = At + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R;
		FVector Ground;
		if (!ReachNavigation::SampleAuthoritativeGround(*Player.GetWorld(), FVector(P, ReachTraversal::SurfaceZ(P)), 250, 250, &Player, Ground)) continue;
		if (Player.TeleportTo(Ground + FVector(0, 0, Half + 4), Player.GetActorRotation(), false, false)) return true;
	}
	return false;
}

/** One fight of the numbers stage. Two levels of each species. */
float HealthShare(ECalMachine Kind, const TCHAR* Id)
{
	const FCalPlacement* Place = CalyxPlacements::All().FindByPredicate([Id](const FCalPlacement& It) { return FCString::Strcmp(It.Id, Id) == 0; });
	return CalyxMachines::PackShare(Kind, Place ? Place->Count : 1);
}
struct FDuel { const TCHAR* Id; int32 Member; };
const FDuel Duels[] = { { TEXT("hunting-ground"), 0 }, { TEXT("gate-guard-pack"), 1 }, { TEXT("clearing-fanear"), 0 },
	{ TEXT("gate-guard-fanears"), 1 }, { TEXT("meadow-sower-east"), 0 }, { TEXT("south-meadow-herd"), 1 } };

enum class EStage : uint8 { Join, Duel, Pack, Part, Stampede, Alpha, Gate, Late, Rest, Return, Done };

struct FServer
{
	EStage Stage = EStage::Join;
	double Since = 0, LastWindup = -100, LastMove = 0, KilledAt = 0;
	int32 Step = 0, Index = 0, LastHp = 100;
	float Farthest = 0, Tightest = 100;
	uint32 Seen = 0, Seen2 = 0;
	TMap<const AActor*, double> SleptNear;
	TMap<const AActor*, FVector> Bed;
	TMap<const AActor*, float> Windups;
};
FServer S;

void Go(EStage Next, double Now)
{
	S.Stage = Next;
	S.Since = Now;
	S.Step = 0;
	S.Seen = S.Seen2 = 0;
	S.Farthest = 0;
	S.Tightest = 100;
	S.Windups.Reset();
	S.LastWindup = -100;
	UE_LOG(LogCalyx, Display, TEXT("POPCHECK STAGE %d"), int32(Next));
}

void Stop(bool bPass, const FString& Why)
{
	if (S.Stage == EStage::Done) return;
	S.Stage = EStage::Done;
	if (bPass)
	{
		UE_LOG(LogCalyx, Display, TEXT("POPCHECK SERVER PASS %s"), *Why);
	}
	else
	{
		UE_LOG(LogCalyx, Error, TEXT("POPCHECK SERVER FAIL %s"), *Why);
	}
}

/** Rest every machine within reach, so that one stage never leaks into the next. */
void Calm(UWorld& World)
{
	ForMachines(World, [](const FView& M) { if (!M.IsDead() && !M.IsQuiet()) M.Reset(); });
}
}

bool IsServerEnabled()
{
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("CalyxPopulationCheck"));
	return bEnabled;
}

int32 ClientRole()
{
	static const int32 Role = [] { int32 R = 0; FParse::Value(FCommandLine::Get(), TEXT("CalyxPopulationRole="), R); return R; }();
	return Role;
}

void TickServer(UWorld* World)
{
	if (!IsServerEnabled() || !World || S.Stage == EStage::Done) return;
	const ACalyxGameMode* Mode = World->GetAuthGameMode<ACalyxGameMode>();
	const FCalyxPopulation* Wild = Mode ? Mode->Wildlife() : nullptr;
	if (!Wild) return;
	static const bool bShots = FParse::Param(FCommandLine::Get(), TEXT("CalyxPopulationShots"));
	const double Now = World->GetTimeSeconds(), In = Now - S.Since;

	ACalyxCharacter* One = nullptr, *Two = nullptr;
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It) (It->Seat == 0 ? One : Two) = *It;

	// Always true, whatever the stage: a sleeping machine never moves, and never sleeps in front of anybody.
	for (const FCalyxPopulation::FEntry& It : Wild->Entries())
	{
		const AActor* Actor = It.Actor.Get();
		if (!Actor) return Stop(false, TEXT("a placed machine is gone"));
		if (!It.Machine->IsAsleep()) { S.Bed.Remove(Actor); S.SleptNear.Remove(Actor); continue; }
		const FVector At = Actor->GetActorLocation();
		const FVector& Bed = S.Bed.FindOrAdd(Actor, At);
		const bool bWoke = !FView(const_cast<AActor*>(Actor)).IsDead() && FVector::Dist(Bed, At) > 1;
		if (bWoke && FVector::Dist2D(At, FVector(It.Place->X, It.Place->Y, 0)) > It.Place->RadiusCm) return Stop(false, FString::Printf(TEXT("%s moved in its sleep"), It.Place->Id));
		bool bNear = false;
		for (const ACalyxCharacter* Who : { One, Two }) bNear |= Who && FVector::Dist2D(Who->GetActorLocation(), At) < CalyxPlacements::SeenWithinCm;
		if (!bNear) S.SleptNear.Remove(Actor);
		else if (Now - S.SleptNear.FindOrAdd(Actor, Now) > 0.5) return Stop(false, FString::Printf(TEXT("%s sleeps in front of a Seeker"), It.Place->Id));
	}

	if (!One)
	{
		if (Now > 120) Stop(false, TEXT("nobody came"));
		return;
	}
	if (In > 45) return Stop(false, FString::Printf(TEXT("stage %d step %d took too long"), int32(S.Stage), S.Step));

	// Nobody may fall down in the middle of a stage, and a big blow from four levels up would fell a Seeker. So both stand with
	// three times the health. Bites are read off first.
	constexpr int32 Sturdy = 3 * UHuntPlayerComponent::MaxHp;
	// A bleeding wound takes a point or two a second, which is no bite.
	const int32 Lost = S.LastHp - One->Hunt->Hp, Bite = Lost > 4 ? Lost : 0;
	S.LastHp = One->Hunt->Hp = Sturdy;
	if (Two) Two->Hunt->Hp = Sturdy;
	One->Combat->CancelInput();

	auto Member = [Wild](const TCHAR* Id, int32 Number = 0) { const FCalyxPopulation::FEntry* It = Wild->Find(Id, Number); return FView(It ? It->Actor.Get() : nullptr); };
	auto Beside = [](const FView& M, float Distance, float Turn = 0)
	{
		const FVector At = M.Actor()->GetActorLocation() + FRotator(0, M.Actor()->GetActorRotation().Yaw + Turn, 0).Vector() * Distance;
		return FVector2D(At);
	};

	switch (S.Stage)
	{
	case EStage::Join:
	{
		if (In < 1) return;
		int32 Asleep = 0, Far = 0;
		for (const FCalyxPopulation::FEntry& It : Wild->Entries())
		{
			Asleep += It.Machine->IsAsleep();
			Far += FVector::Dist2D(It.Actor->GetActorLocation(), One->GetActorLocation()) > CalyxPlacements::WakeWithinCm + 500;
		}
		if (Asleep < Far) return;
		UE_LOG(LogCalyx, Display, TEXT("POPCHECK asleep=%d of %d, %d too far to see"), Asleep, Wild->Entries().Num(), Far);
		// One falls now and has to come back while nobody is near. Its own time is 25 seconds.
		const FView Fallen = Member(TEXT("west-road-hound"));
		Put(*One, Beside(Fallen, 300));
		for (int32 I = 0; I < 200 && !Fallen.IsDead(); ++I) Fallen.Hit(One, 100);
		if (!Fallen.IsDead()) return Stop(false, TEXT("the west road hound will not fall"));
		S.KilledAt = Now;
		return Go(EStage::Duel, Now);
	}
	case EStage::Duel:
	{
		if (S.Index >= UE_ARRAY_COUNT(Duels)) { Calm(*World); return Go(EStage::Pack, Now); }
		const FDuel& Duel = Duels[S.Index];
		const FView M = Member(Duel.Id, Duel.Member);
		if (!M.IsValid()) return Stop(false, FString::Printf(TEXT("%s is missing"), Duel.Id));
		const FCalMachine Want = CalyxMachines::Resolve(M.Rules().Kind, M.Rules().Level, M.Tier(), 0.f, 0.f, HealthShare(M.Rules().Kind, Duel.Id));
		const FCalLevelGap& Gap = CalyxMachines::GapBetween(M.Actor(), One);
		if (S.Step == 0)
		{
			Calm(*World);
			if (!Put(*One, Beside(M, M.Rules().Kind == ECalMachine::Sower ? 420 : 300))) return Stop(false, FString::Printf(TEXT("no room beside %s"), Duel.Id));
			S.Since = Now;
			S.Step = 1;
		}
		else if (S.Step == 1 && In > 0.4)
		{
			const int32 Health = CalyxMachines::ScaleMaxHp(Want, 1), Blow = 40, Expect = CalyxMachines::ScaleByGap(Blow, Gap.PlayerDamage);
			const int32 Before = M.Hp(), Jaw = M.Hound ? M.Hound->JawHp : M.Animal->PartHp(0), Landed = M.Hit(One, Blow);
			if (M.MaxHp() != Health || Landed != Expect || Before - M.Hp() != Expect)
				return Stop(false, FString::Printf(TEXT("%s level %d: health %d of %d, a blow of %d landed %d of %d"), Want.Name, Want.Level, M.MaxHp(), Health, Blow, Landed, Expect));
			if (!Gap.bBreaksParts)
			{
				if (M.Hound) M.Hound->ServerHit(One, 300, true); else M.Animal->ServerHit(One, 300, 0);
				if ((M.Hound ? M.Hound->JawHp : M.Animal->PartHp(0)) != Jaw) return Stop(false, FString::Printf(TEXT("%s lost a part to a Seeker four levels below"), Want.Name));
			}
			UE_LOG(LogCalyx, Display, TEXT("POPCHECK NUMBERS %s level=%d seeker=%d gap=%d health=%d blow=%d landed=%d"), Want.Name, Want.Level, CalyxMachines::SeekerLevel(One), Gap.Gap, Health, Blow, Landed);
			S.Since = Now;
			S.Step = 2;
		}
		else if (S.Step == 2 && Bite > 0)
		{
			TArray<int32, TInlineAllocator<8>> Allowed;
			for (const FCalMachineAttack* Attack : { &Want.Primary, &Want.Secondary })
				for (const int32 Base : { Attack->Damage, Attack->BrokenDamage, CalyxMachines::ScaleByGap(Attack->Damage, Want.StampedeDamage) })
					if (Base > 0) Allowed.Add(One->Combat->Mitigate(CalyxMachines::ScaleByGap(Base, Gap.MachineDamage)));
			if (!Allowed.Contains(Bite)) return Stop(false, FString::Printf(TEXT("%s level %d took %d from a level %d Seeker"), Want.Name, Want.Level, Bite, CalyxMachines::SeekerLevel(One)));
			UE_LOG(LogCalyx, Display, TEXT("POPCHECK BITE %s level=%d gap=%d base=%d took=%d"), Want.Name, Want.Level, Gap.Gap, Want.Primary.Damage, Bite);
			S.Step = 0;
			++S.Index;
		}
		else if (S.Step == 2 && In > 20) return Stop(false, FString::Printf(TEXT("%s level %d never landed a blow"), Want.Name, Want.Level));
		return;
	}
	case EStage::Pack:
	{
		FView Pack[] = { Member(TEXT("overpass-pack"), 0), Member(TEXT("overpass-pack"), 1), Member(TEXT("overpass-pack"), 2) };
		if (S.Step == 0)
		{
			Put(*One, Beside(Pack[0], 560));
			S.Step = 1;
			return;
		}
		FVector Holders = FVector::ZeroVector;
		for (int32 I = 0; I < 3; ++I)
		{
			if (!Pack[I].Hound) return Stop(false, TEXT("the overpass pack is not three hounds"));
			if (!Pack[I].IsQuiet()) S.Seen |= 1u << I;
			if (Pack[I].Hound->IsCircling()) S.Seen2 |= 1u << I;
			else if (I < 2) Holders += Pack[I].Actor()->GetActorLocation() * 0.5;
			float& Last = S.Windups.FindOrAdd(Pack[I].Actor(), 0.f);
			const float Is = Pack[I].Windup();
			if (Is > 0 && Last <= 0) { S.Tightest = FMath::Min(S.Tightest, float(Now - S.LastWindup)); S.LastWindup = Now; }
			Last = Is;
		}
		const FVector Me = One->GetActorLocation();
		if (S.Seen2 & 0b100)
			S.Farthest = FMath::Max(S.Farthest, FMath::RadiansToDegrees(FMath::Acos(float((Holders - Me).GetSafeNormal2D() | (Pack[2].Actor()->GetActorLocation() - Me).GetSafeNormal2D()))));
		if (In < 9) return;
		if (S.Seen != 0b111 || S.Seen2 != 0b100 || S.Farthest < 110 || S.Tightest < Pack[0].Rules().GroupWindupGapSec - 0.05f)
			return Stop(false, FString::Printf(TEXT("pack: awake %u, circling %u, %.0f degrees round, wind-ups %.2f s apart"), S.Seen, S.Seen2, S.Farthest, S.Tightest));
		UE_LOG(LogCalyx, Display, TEXT("POPCHECK PACK all three woke, the third went %.0f degrees round, wind-ups at least %.2f s apart"), S.Farthest, S.Tightest);
		Calm(*World);
		return Go(EStage::Part, Now);
	}
	case EStage::Part:
	case EStage::Stampede:
	{
		const bool bRun = S.Stage == EStage::Stampede;
		static TArray<FVector> Began;
		static FVector Side;
		TArray<FView, TInlineAllocator<8>> Herd;
		for (int32 I = 0; I < 5; ++I)
		{
			Herd.Add(Member(TEXT("sower-fields-herd"), I));
			if (!Herd[I].Animal) return Stop(false, TEXT("the herd is not five Sowers"));
		}
		const FVector Me = One->GetActorLocation();
		if (S.Step == 0)
		{
			Put(*One, bRun ? Beside(Herd[0], 1000, 45) : Beside(Herd[1], 300));
			S.Step = 1;
			S.Since = Now;
			return;
		}
		if (S.Step == 1)
		{
			if (bRun && In < (bShots ? 2.5 : 0.4)) return;
			if (bRun) Herd[0].Hit(One, 30);
			Began.Reset();
			for (const FView& M : Herd) Began.Add(M.Actor()->GetActorLocation());
			Side = FVector::CrossProduct(FVector::UpVector, (Began[0] - Me).GetSafeNormal2D());
			S.Step = 2;
			S.Since = Now;
			return;
		}
		for (int32 I = 0; I < 5; ++I)
		{
			const FVector Moved = Herd[I].Actor()->GetActorLocation() - Began[I];
			if (!bRun && Moved.Size2D() > 250) ((Moved | Side) > 0 ? S.Seen : S.Seen2) |= 1u << I;
			if (bRun && Herd[I].Animal->IsStampeding()) S.Seen |= 1u << I;
			if (bRun && Herd[I].Animal->IsAttacking()) S.Seen2 |= 1u << I;
		}
		if (!bRun)
		{
			if (FMath::CountBits(S.Seen | S.Seen2) < 5 || !S.Seen || !S.Seen2)
			{
				if (In > 14) Stop(false, FString::Printf(TEXT("the herd did not part: %u one way, %u the other, nearest %.0f cm, sprinting %d, %s"), S.Seen, S.Seen2,
					FVector::Dist2D(Herd[1].Actor()->GetActorLocation(), Me), One->bSprinting ? 1 : 0, Herd[1].Animal->CurrentPhaseName()));
				return;
			}
			UE_LOG(LogCalyx, Display, TEXT("POPCHECK HERD parted, %d one way and %d the other, after %.1f s"), FMath::CountBits(S.Seen), FMath::CountBits(S.Seen2), In);
			Calm(*World);
			return Go(EStage::Stampede, Now);
		}
		if (FMath::CountBits(S.Seen) < 5 || FMath::CountBits(S.Seen2) < 4)
		{
			if (In > 16) Stop(false, FString::Printf(TEXT("the stampede: %u ran, %u charged"), S.Seen, S.Seen2));
			return;
		}
		UE_LOG(LogCalyx, Display, TEXT("POPCHECK STAMPEDE all five ran and %d charged within %.1f s"), FMath::CountBits(S.Seen2), In);
		Calm(*World);
		return Go(bShots ? EStage::Alpha : EStage::Gate, Now);
	}
	case EStage::Alpha:
		if (S.Step++ == 0) Put(*One, Beside(Member(TEXT("west-depot-alpha")), 780));
		if (In > 6) { Calm(*World); Go(EStage::Gate, Now); }
		return;
	case EStage::Gate:
	{
		const FView Guard = Member(TEXT("gate-guard-pack"), 0);
		if (S.Step++ == 0) Put(*One, FVector2D(Guard.Rules().Kind == ECalMachine::Hound ? Guard.Actor()->GetActorLocation() : FVector::ZeroVector) + FVector2D(-1500, 0));
		for (int32 I = 0; I < 3; ++I)
			if (!Member(TEXT("gate-guard-pack"), I).IsQuiet()) return Stop(false, TEXT("the guard woke before the warning could be read"));
		if (In < (bShots ? 7 : 3)) return;
		UE_LOG(LogCalyx, Display, TEXT("POPCHECK GATE a level %d Seeker stands %.0f cm from a level %d guard that has not woken"), CalyxMachines::SeekerLevel(One),
			FVector::Dist2D(One->GetActorLocation(), Guard.Actor()->GetActorLocation()), Guard.Rules().Level);
		return Go(EStage::Late, Now);
	}
	case EStage::Late:
		// The second Seeker joins a fight that is already under way: a hurt machine, a fallen one and a sleeping one.
		if (S.Step == 0)
		{
			UE_LOG(LogCalyx, Display, TEXT("POPCHECK READY for the late one"));
			S.Step = 1;
		}
		if (!Two) return;
		if (S.Step == 1)
		{
			const FView Hurt = Member(TEXT("meadow-sower-west")), Down = Member(TEXT("meadow-sower-east"));
			Put(*One, FVector2D(Two->GetActorLocation()) + FVector2D(0, 300));
			Hurt.Hit(One, 30);
			for (int32 I = 0; I < 200 && !Down.IsDead(); ++I) Down.Hit(One, 100);
			S.Step = 2;
			S.Since = Now;
			return;
		}
		if (In < 4) return;
		if (S.Step == 2)
		{
			ForMachines(*World, [Two](const FView& M)
			{
				if (FVector::Dist2D(M.Actor()->GetActorLocation(), Two->GetActorLocation()) < CalyxPlacements::SeenWithinCm - 500)
					UE_LOG(LogCalyx, Display, TEXT("POPCHECK SERVERSTATE %s"), *M.State());
			});
			S.Step = 3;
			return;
		}
		if (In < 6) return;
		// Both leave for the east, out of sight of the west road.
		Put(*One, FVector2D(19300, -4200));
		Put(*Two, FVector2D(19300, -4500));
		return Go(EStage::Rest, Now);
	case EStage::Rest:
	{
		const FCalyxPopulation::FEntry* Fallen = Wild->Find(TEXT("west-road-hound"));
		const FView M(Fallen->Actor.Get());
		if (!Fallen->Machine->IsAsleep() || Now - S.KilledAt < Fallen->Place->ReturnSec + 1) return;
		if (M.IsDead() || M.Hp() != M.MaxHp()) return Stop(false, TEXT("a machine did not come back while it slept"));
		for (const FCalyxPopulation::FEntry& It : Wild->Entries())
			if (!It.Machine->IsAsleep() && FMath::Min(FVector::Dist2D(It.Actor->GetActorLocation(), One->GetActorLocation()), FVector::Dist2D(It.Actor->GetActorLocation(), Two->GetActorLocation())) > CalyxPlacements::WakeWithinCm)
				return; // still settling
		UE_LOG(LogCalyx, Display, TEXT("POPCHECK RETURN the west road hound came back asleep, %.0f s after it fell"), Now - S.KilledAt);
		S.LastMove = FVector::Dist2D(M.Actor()->GetActorLocation(), FVector(Fallen->Place->X, Fallen->Place->Y, 0));
		if (S.LastMove > Fallen->Place->RadiusCm) return Stop(false, TEXT("it came back somewhere else"));
		Put(*Two, FVector2D(Fallen->Place->X + 12000, Fallen->Place->Y));
		return Go(EStage::Return, Now);
	}
	case EStage::Return:
	{
		const FCalyxPopulation::FEntry* Fallen = Wild->Find(TEXT("west-road-hound"));
		if (In < 3) return;
		if (Fallen->Machine->IsAsleep() || Fallen->Machine->IsFighting()) return Stop(false, TEXT("it did not wake in peace"));
		UE_LOG(LogCalyx, Display, TEXT("POPCHECK WAKE awake and calm with a Seeker 120 m away"));
		return Stop(true, TEXT("numbers, pack, herd, gate, late joiner, sleep and return"));
	}
	default: return;
	}
}

void TickClient(ACalyxController& PC)
{
	ACalyxCharacter* Me = Cast<ACalyxCharacter>(PC.GetPawn());
	UWorld* World = PC.GetWorld();
	if (!Me || !World) return;
	static FString Folder;
	static const bool bShots = FParse::Value(FCommandLine::Get(), TEXT("CalyxPopulationView="), Folder);
	static TSet<FString> Taken;
	static TMap<TWeakObjectPtr<AActor>, double> Strays, Met;
	static TMap<TWeakObjectPtr<AActor>, FVector> Last;
	static double NextState = 0, Framed = 0;
	static FString Framing;
	const double Now = World->GetTimeSeconds();
	const FVector At = Me->GetActorLocation();

	double Grazing = 1e9;
	int32 Seen = 0, Pack = 0, Herd = 0, Gate = 0, Alpha = 0;
	FVector Middle[4] = {};
	ForMachines(*World, [&](const FView& M)
	{
		++Seen;
		AActor* Actor = M.Actor();
		const FVector Is = Actor->GetActorLocation();
		const double Away = FVector::Dist2D(Is, At);
		// The server stops sending a machine 150 m away and takes it back a few seconds later.
		if (Away < CalyxPlacements::WakeWithinCm) Strays.Remove(Actor);
		else if (Now - Strays.FindOrAdd(Actor, Now) > 12) { UE_LOG(LogCalyx, Display, TEXT("POPCHECK CLIENT FAIL still sees a machine %.0f m away"), Away / 100); Strays[Actor] = Now + 1e6; }
		const FVector Was = Last.FindOrAdd(Actor, Is);
		if (Now - Met.FindOrAdd(Actor, Now) > 1 && FVector::Dist2D(Was, Is) > 300) UE_LOG(LogCalyx, Display, TEXT("POPCHECK CLIENT JUMP %.0f cm %s"), FVector::Dist2D(Was, Is), *M.State());
		Last[Actor] = Is;
		const int32 Level = M.Rules().Level;
		if (M.Hound && M.Tier() == ECalTier::Alpha && Away < 1600) { ++Alpha; Middle[3] += Is; }
		if (M.Hound && Level == 5 && Away < 1500) { ++Pack; Middle[0] += Is / 3; }
		if (M.Animal && Level == 2 && Away < 2600) { ++Herd; Middle[1] += Is / 5; Grazing = FMath::Min(Grazing, Away); }
		if (M.Hound && Level == 7 && Away < 2600) { ++Gate; Middle[2] += Is / 3; }
	});
	if (Now >= NextState)
	{
		NextState = Now + 1;
		UE_LOG(LogCalyx, Display, TEXT("POPCHECK CLIENT sees=%d role=%d seeker=%d"), Seen, ClientRole(), CalyxMachines::SeekerLevel(Me));
		if (ClientRole() == 2) ForMachines(*World, [](const FView& M) { UE_LOG(LogCalyx, Display, TEXT("POPCHECK CLIENTSTATE %s"), *M.State()); });
	}

	const int32 Which = Alpha ? 3 : Pack == 3 ? 0 : Gate == 3 ? 2 : Herd == 5 ? 1 : -1;
	static const TCHAR* Names[] = { TEXT("pack"), TEXT("herd"), TEXT("gate"), TEXT("alpha") };
	const FString Name = Which < 0 ? FString() : Names[Which];
	if (Which >= 0) PC.SetControlRotation(FRotator(-7, (Middle[Which] - At).Rotation().Yaw, 0));
	// Sowers let a quiet passer-by alone. Running right beside them is noise.
	const bool bRun = Which == 1 && Grazing < 420;
	Me->SetSprinting(bRun);
	if (bRun) Me->AddMovementInput((Middle[1] - At).GetSafeNormal2D());
	if (Name != Framing) { Framing = Name; Framed = Now; }
	if (!bShots || Which < 0) return;
	// Two of each: once the picture has settled, and once more when things have moved on.
	for (const double After : { 1.6, 3.4, 5.2 })
	{
		const FString Shot = FString::Printf(TEXT("%s-%.0f"), *Name, After);
		if (Now - Framed < After || Taken.Contains(Shot) || FScreenshotRequest::IsScreenshotRequested()) continue;
		Taken.Add(Shot);
		FScreenshotRequest::RequestScreenshot(Folder / (Shot + TEXT(".png")), true, false);
	}
}

void NotePlate(const AActor* Machine, int32 Gap)
{
	if (ClientRole() == 0) return;
	static TMap<TWeakObjectPtr<const AActor>, int32> Said;
	if (const int32* Before = Said.Find(Machine); Before && *Before == Gap) return;
	Said.Add(Machine, Gap);
	static const TCHAR* Colors[] = { TEXT("plain"), TEXT("yellow"), TEXT("orange"), TEXT("red"), TEXT("red with a skull") };
	UE_LOG(LogCalyx, Display, TEXT("POPCHECK PLATE role=%d level=%d gap=%d colour=%s"), ClientRole(), CalyxMachines::LevelOf(Machine), Gap, Colors[FMath::Clamp(Gap, 0, 4)]);
}
}
#endif
