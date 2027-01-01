#include "CalyxFightCheck.h"

#include "GameFramework/PlayerState.h"

ACalyxFightBot::ACalyxFightBot()
{
}

void ACalyxFightBot::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (HasAuthority() && !PlayerState) InitPlayerState();
}

#if WITH_EDITOR
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxMachineGroup.h"
#include "CalyxMachineLevels.h"
#include "CalyxPacing.h"
#include "CalyxPlacementData.h"
#include "CalyxWeaponData.h"
#include "CalyxWorld.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "HAL/PlatformMisc.h"
#include "HuntPlayerComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ReachMachine.h"
#include "ReachNavigation.h"
#include "ScrapHound.h"
#include "WestReach.h"

namespace CalyxFightCheck
{
namespace
{
// Open ground that machines already live on, far enough apart that no fight hears another. All of it lies in the
// navigation's first region, which is there even while the valley's own is waiting to be baked again.
const TCHAR* const Sites[] = { TEXT("hunting-ground"), TEXT("meadow-sower-west"), TEXT("west-road-hound"), TEXT("lost-cart-sower") };
constexpr int32 MaxSeats = 20;
constexpr double TooLongSec = 420;

/** One line of the plan: "hound:1:alpha:1:4:maul:fight:7" is four Seekers with mauls against a level 1 Alpha, throw of the dice 7. */
struct FPlan
{
	FString Name;
	ECalMachine Kind = ECalMachine::Hound;
	int32 Level = 1, Count = 1, Players = 1, Seed = 1;
	ECalTier Tier = ECalTier::Ordinary;
	ECalyxWeapon Weapon = ECalyxWeapon::Maul;
	/** Stands still after one blow and never dodges, to count what it takes to go down. */
	bool bStill = false;
	bool bSkills = true;
};

/** What a fight needs to know of either machine class. */
struct FFoe
{
	TWeakObjectPtr<AScrapHound> Hound;
	TWeakObjectPtr<AReachMachine> Animal;
	float Windup = 0.f;
	double FellAt = 0, BrokeAt = 0;
	float BrokeWithHealth = 0.f;

	AActor* Actor() const { return Hound.IsValid() ? static_cast<AActor*>(Hound.Get()) : Animal.Get(); }
	const FCalMachine& Rules() const { return Hound.IsValid() ? Hound->Rules() : Animal->Rules(); }
	int32 Hp() const { return Hound.IsValid() ? Hound->GetHp() : Animal->Hp(); }
	int32 MaxHp() const { return Hound.IsValid() ? Hound->GetMaxHp() : Animal->MaxHp(); }
	bool IsDead() const { return Hound.IsValid() ? Hound->IsDead() : !Animal.IsValid() || Animal->IsDead(); }
	uint8 Broken() const { return Hound.IsValid() ? Hound->BrokenMask() : Animal->BrokenMask(); }
	bool IsExposed() const { return Hound.IsValid() ? Hound->IsExposed() : Animal->IsExposed(); }
	bool IsBrittle() const { return Hound.IsValid() ? Hound->IsBrittle() : Animal->IsBrittle(); }
	bool IsWinding() const { return Hound.IsValid() ? Hound->GetPhase() == EScrapHoundPhase::Windup : Animal->IsWindingUp(); }
	bool IsStriking() const
	{
		return Hound.IsValid() ? Hound->GetPhase() == EScrapHoundPhase::Swipe1 || Hound->GetPhase() == EScrapHoundPhase::Swipe2 : Animal->IsAttacking();
	}
	float Windup01() const { return Hound.IsValid() ? Hound->Windup01() : Animal->Windup01(); }
	const FCalMachineAttack& Attack() const
	{
		const bool bSecond = Animal.IsValid() && Animal->GetPhase() == EReachMachinePhase::SecondaryWindup;
		return bSecond ? Rules().Secondary : Rules().Primary;
	}
	/** Seconds until the blow that is being wound up lands. */
	float Left() const { return (1.f - Windup01()) * Attack().WindupSec + Attack().HitTimeSec; }
	bool IsAfter(const ACalyxCharacter* Who) const { return Hound.IsValid() ? Hound->HasAggroOn(Who) : Animal->HasAggroOn(Who); }
	/** A part that is still worth aiming at, or the body. */
	FVector Weak() const
	{
		for (const FCalMachinePart& Part : CalyxMachines::Parts(Rules().Kind))
		{
			if ((Broken() & (1u << Part.Bit)) != 0 || !CalyxMachines::IsPartExposed(Part, Broken())) continue;
			return Hound.IsValid() ? Hound->PartCenter(Part.Bit) : Animal->PartCenter(Part.Bit);
		}
		return Middle();
	}
	FVector Middle() const { return Hound.IsValid() ? Hound->TargetCenter() : Animal->TargetCenter(); }
};

struct FBot
{
	TWeakObjectPtr<ACalyxCharacter> Body;
	TWeakObjectPtr<ACalyxFightBot> Mind;
	int32 Prey = INDEX_NONE;
	int32 LastHp = 100, Side = 1;
	double SkillAt = 0, DodgeAt = 0, MovedAt = 0, RoundUntil = 0, LeaveUntil = 0, PressAt = 0, DrawnAt = 0;
	bool bAimWeak = true, bPressed = false;
	TMap<int32, bool> Answers; // To each machine's wind-up, settled when it begins
};

struct FFight
{
	FPlan Plan;
	FVector2D Site = FVector2D::ZeroVector;
	int32 Lane = 0;
	TArray<FFoe> Foes;
	TArray<FBot> Bots;
	FRandomStream Dice;
	double Began = 0, FirstBlow = 0, Open = 0, Brittle = 0, Watched = 0;
	int32 Taken = 0, Blows = 0, Biggest = 0, Falls = 0;
	FString Bites;
};

TArray<FPlan> Waiting;
TArray<TUniquePtr<FFight>> Running;
uint32 Seats = 0;
bool bPlanned = false, bOver = false;
int32 Done = 0;

bool Read(const FString& Line, FPlan& Out)
{
	TArray<FString> Part;
	Line.ParseIntoArray(Part, TEXT(":"));
	if (Part.Num() != 8) return false;
	Out.Name = Line;
	Out.Kind = Part[0] == TEXT("sower") ? ECalMachine::Sower : Part[0] == TEXT("fanear") ? ECalMachine::Fanear : ECalMachine::Hound;
	Out.Level = FCString::Atoi(*Part[1]);
	Out.Tier = Part[2] == TEXT("alpha") ? ECalTier::Alpha : ECalTier::Ordinary;
	Out.Count = FMath::Clamp(FCString::Atoi(*Part[3]), 1, FCalPlacement::MaxCount);
	Out.Players = FMath::Clamp(FCString::Atoi(*Part[4]), 1, MaxSeats);
	Out.Weapon = Part[5] == TEXT("bow") ? ECalyxWeapon::Bow : Part[5] == TEXT("pulse") ? ECalyxWeapon::Pulse : Part[5] == TEXT("spear") ? ECalyxWeapon::Spear
		: Part[5] == TEXT("mender") ? ECalyxWeapon::Mender : ECalyxWeapon::Maul;
	Out.bStill = Part[6] == TEXT("still");
	Out.bSkills = Part[6] != TEXT("plain");
	Out.Seed = FCString::Atoi(*Part[7]);
	return true;
}

template <class T>
T* Put(UWorld& World, const FCalMachineSetup& Setup, const FTransform& At)
{
	T* Machine = World.SpawnActorDeferred<T>(T::StaticClass(), At, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	Machine->Configure(Setup);
	if (Setup.Group) Setup.Group->Add(*Machine, *Machine);
	Machine->FinishSpawning(At);
	return Machine;
}

bool Begin(UWorld& World, const FPlan& Plan, int32 Lane)
{
	const FCalPlacement* Place = CalyxPlacements::All().FindByPredicate([Lane](const FCalPlacement& It) { return FCString::Strcmp(It.Id, Sites[Lane]) == 0; });
	if (!Place) return false;
	TUniquePtr<FFight> Fight = MakeUnique<FFight>();
	Fight->Plan = Plan;
	Fight->Lane = Lane;
	Fight->Site = FVector2D(Place->X, Place->Y);
	Fight->Dice.Initialize(Plan.Seed * 7919 + 13);
	Fight->Began = World.GetTimeSeconds();

	FCalMachineSetup Setup;
	Setup.Kind = Plan.Kind;
	Setup.Level = Plan.Level;
	Setup.Tier = Plan.Tier;
	Setup.HealthShare = CalyxMachines::PackShare(Plan.Kind, Plan.Count);
	if (Plan.Count > 1)
	{
		Setup.Group = MakeShared<FCalyxMachineGroup>();
		Setup.Group->Id = Sites[Lane];
		Setup.Group->Kind = Plan.Kind;
	}
	for (int32 I = 0; I < Plan.Count; ++I)
	{
		const FVector2D Spot = CalyxGroups::Spot(Fight->Site, 180.f, Plan.Count > 1 ? 400.f : 0.f, Plan.Count, I);
		const FTransform At(FRotator(0, 180, 0), WestReach::Feet(Spot));
		FFoe& Foe = Fight->Foes.AddDefaulted_GetRef();
		if (Plan.Kind == ECalMachine::Hound) Foe.Hound = Put<AScrapHound>(World, Setup, At);
		else Foe.Animal = Put<AReachMachine>(World, Setup, At);
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	for (int32 I = 0; I < Plan.Players; ++I)
	{
		int32 Seat = 0;
		while (Seats & (1u << Seat)) ++Seat;
		const float Turn = (I - (Plan.Players - 1) * 0.5f) * 22.f;
		const FVector2D From = Fight->Site - FVector2D(FRotator(0, Turn, 0).Vector()) * 900.0;
		ACalyxCharacter* Body = World.SpawnActor<ACalyxCharacter>(ACalyxCharacter::StaticClass(), FTransform(FRotator(0, Turn, 0), WestReach::Feet(From) + FVector(0, 0, 96)), Params);
		ACalyxFightBot* Mind = World.SpawnActor<ACalyxFightBot>();
		if (!Body || !Mind) return false;
		Seats |= 1u << Seat;
		Body->Seat = uint8(Seat);
		Body->Weapon = Plan.Weapon;
		Mind->Possess(Body);
		FBot& Bot = Fight->Bots.AddDefaulted_GetRef();
		Bot.Body = Body;
		Bot.Mind = Mind;
		Bot.Side = (Plan.Seed + I) % 2 ? 1 : -1;
		Bot.SkillAt = Fight->Began + 2;
		Bot.MovedAt = Fight->Began + 1;
	}
	Running.Add(MoveTemp(Fight));
	return true;
}

/** The control rotation whose shot goes through Point. CalyxStrikes looks over the right shoulder. */
FRotator AimOver(const FVector& From, const FVector& Point)
{
	FRotator Aim = (Point - (From + FVector(0, 0, 77))).Rotation();
	for (int32 I = 0; I < 5; ++I)
	{
		const FRotationMatrix Basis(Aim);
		Aim = (Point - (From + FVector(0, 0, 55) + Basis.GetUnitAxis(EAxis::Y) * 48.f + Basis.GetUnitAxis(EAxis::Z) * 22.f)).Rotation();
		Aim.Roll = 0;
	}
	return Aim;
}

bool HurtsSomebody(ECalAction Action)
{
	const FCalMove& Move = CalyxWeapons::Get(Action);
	return Action == ECalAction::Overdrive || Move.Damage > 0 || Move.BurnDamage > 0 || Move.BlastDamage > 0 || Move.ExposedSec > 0;
}

/**
 * A reasonable player, not a perfect one. They answer three wind-ups in four, half a second into the warning at the soonest.
 * They use a skill up to a second after it comes back, put three blows in five on a part, and take a breath after a dodge.
 */
void Think(FFight& Fight, FBot& Bot, double Now)
{
	ACalyxCharacter* Body = Bot.Body.Get();
	AController* Mind = Bot.Mind.Get();
	if (!Body || !Mind || !Body->CanAct()) return;
	UCalyxCombatComponent& Combat = *Body->Combat;
	const FVector Me = Body->GetActorLocation();
	const bool bBow = Fight.Plan.Weapon == ECalyxWeapon::Bow;

	if (!Fight.Foes.IsValidIndex(Bot.Prey) || Fight.Foes[Bot.Prey].IsDead())
	{
		Bot.Prey = INDEX_NONE;
		double Best = MAX_dbl;
		for (int32 I = 0; I < Fight.Foes.Num(); ++I)
		{
			if (Fight.Foes[I].IsDead()) continue;
			const double Away = FVector::DistSquared2D(Fight.Foes[I].Actor()->GetActorLocation(), Me);
			if (Away < Best) { Best = Away; Bot.Prey = I; }
		}
		if (Bot.Prey == INDEX_NONE) return;
	}
	FFoe& Foe = Fight.Foes[Bot.Prey];
	const FVector Centre = Foe.Actor()->GetActorLocation();
	const FVector To = (Centre - Me).GetSafeNormal2D();
	const FVector Aside = FVector(-To.Y, To.X, 0) * Bot.Side;
	const double Away = FVector::Dist2D(Centre, Me);

	// What is coming.
	bool bDanger = false;
	if (!Fight.Plan.bStill)
	{
		for (int32 I = 0; I < Fight.Foes.Num(); ++I)
		{
			const FFoe& It = Fight.Foes[I];
			if (It.IsDead()) continue;
			const double Gap = FVector::Dist2D(It.Actor()->GetActorLocation(), Me);
			if (It.IsWinding() && Gap < It.Attack().ReachCm + 260.f && It.IsAfter(Body))
			{
				bool* Answer = Bot.Answers.Find(I);
				if (!Answer) Answer = &Bot.Answers.Add(I, Fight.Dice.FRand() < 0.75f);
				if (*Answer && It.Left() < 0.24f && Now > Bot.DodgeAt + 1.1) bDanger = true;
			}
			else if (!It.IsWinding()) Bot.Answers.Remove(I);
			// Whoever saw the first blow coming also steps away from the second.
			if (It.IsStriking() && Now < Bot.DodgeAt + 1.0 && Gap < 420) Bot.LeaveUntil = FMath::Max(Bot.LeaveUntil, Now + 0.15);
		}
	}
	if (bDanger)
	{
		if (Combat.IsDrawing()) Combat.PrimaryReleased();
		Body->Dodge((Aside - To * 0.35f).GetSafeNormal2D());
		if (Body->IsDodging())
		{
			Bot.DodgeAt = Now;
			Bot.PressAt = Now + Fight.Dice.FRandRange(0.5f, 0.8f);
			Bot.bPressed = false;
			Combat.PrimaryReleased();
			return;
		}
	}

	// Where to stand.
	const FCalMove& Basic = CalyxWeapons::Get(CalyxWeapons::Primary(Fight.Plan.Weapon));
	const double Body2 = Foe.Rules().Size * 95.0;
	const double Reach = bBow ? 850.0 : Basic.ReachCm > 900.f ? 650.0 : FMath::Max(150.0, double(Basic.ReachCm) * 0.72) + Body2 * 0.6;
	const bool bPulled = Fight.FirstBlow > 0;
	if (!(Fight.Plan.bStill && bPulled))
	{
		if (Now < Bot.LeaveUntil) Body->AddMovementInput((-To + Aside * 0.6f).GetSafeNormal2D(), 1.f);
		else if (Away > Reach)
		{
			// Something is in the way: go round it.
			if (Body->GetVelocity().Size2D() > 120.0 || Combat.Action() != ECalAction::None) Bot.MovedAt = Now;
			if (Now > Bot.MovedAt + 0.5) { Bot.RoundUntil = Now + 1.2; Bot.MovedAt = Now + 1.2; Bot.Side = -Bot.Side; }
			Body->AddMovementInput(Now < Bot.RoundUntil ? (Aside - To * 0.2f).GetSafeNormal2D() : To, 1.f);
		}
		else if (Away < Reach * (bBow ? 0.55 : 0.6)) Body->AddMovementInput(-To, 1.f);
		else if (bBow && !Combat.IsDrawing()) Body->AddMovementInput(Aside, 0.6f);
		Body->SetSprinting(Away > Reach + 450.0);
	}

	const FVector Point = Bot.bAimWeak ? Foe.Weak() : Foe.Middle();
	Mind->SetControlRotation(bBow ? AimOver(Me, Point) : (Point - Me - FVector(0, 0, 42)).Rotation());
	if (Fight.Plan.bStill && bPulled) { if (Bot.bPressed) { Combat.PrimaryReleased(); Bot.bPressed = false; } return; }
	if (Now < Bot.PressAt) return;

	const bool bIdle = Combat.Action() == ECalAction::None;
	if (Fight.Plan.bSkills && !Fight.Plan.bStill && bPulled && Now >= Bot.SkillAt && !Combat.IsDrawing() && Away < Reach + 60.0)
	{
		for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
		{
			const ECalAction Skill = CalyxWeapons::Skill(Fight.Plan.Weapon, Slot);
			if (!HurtsSomebody(Skill) || Combat.CooldownLeftForSlot(Slot) > 0.f) continue;
			Combat.SkillPressed(Slot);
			Bot.SkillAt = Now + Fight.Dice.FRandRange(1.1f, 2.1f);
			break;
		}
	}
	if (bBow)
	{
		if (Combat.IsDrawing())
		{
			if (Combat.Draw01() < 1.f) { Bot.DrawnAt = Now + Fight.Dice.FRandRange(0.03f, 0.2f); return; }
			if (Now < Bot.DrawnAt) return;
			Combat.PrimaryReleased();
			Bot.bAimWeak = Fight.Dice.FRand() < 0.6f;
			Bot.PressAt = Now + 0.05;
		}
		else if (bIdle && Away < 2600.0) { Combat.PrimaryPressed(); Bot.PressAt = Now + 0.1; }
		return;
	}
	if (Away < Reach + 70.0)
	{
		if (bIdle) { Combat.PrimaryPressed(); Bot.bAimWeak = Fight.Dice.FRand() < 0.6f; Bot.bPressed = true; Bot.PressAt = Now + 0.1; }
	}
	else if (Bot.bPressed) { Combat.PrimaryReleased(); Bot.bPressed = false; }
}

void Tell(const FFight& Fight, double Now, const TCHAR* How)
{
	const double Last = Fight.FirstBlow > 0 ? Now - Fight.FirstBlow : 0;
	FString Each;
	int32 Health = 0;
	for (const FFoe& Foe : Fight.Foes)
	{
		Health += Foe.Actor() ? Foe.MaxHp() : 0;
		Each += FString::Printf(TEXT("%s%.1f/%.1f/%.2f"), Each.IsEmpty() ? TEXT("") : TEXT(","), Foe.FellAt > 0 ? Foe.FellAt - Fight.FirstBlow : -1.0,
			Foe.BrokeAt > 0 ? Foe.BrokeAt - Fight.FirstBlow : -1.0, Foe.BrokeWithHealth);
	}
	UE_LOG(LogCalyx, Display, TEXT("FIGHTCHECK FIGHT plan=%s how=%s secs=%.1f health=%d exposed=%.3f brittle=%.3f taken=%d blows=%d biggest=%d falls=%d each=%s bites=%s"), *Fight.Plan.Name, How, Last, Health,
		Fight.Watched > 0 ? Fight.Open / Fight.Watched : 0.0, Fight.Watched > 0 ? Fight.Brittle / Fight.Watched : 0.0, Fight.Taken, Fight.Blows, Fight.Biggest, Fight.Falls, *Each,
		Fight.Bites.IsEmpty() ? TEXT("-") : *Fight.Bites);
}

void Clear(FFight& Fight)
{
	for (FBot& Bot : Fight.Bots)
	{
		if (Bot.Body.IsValid()) { Seats &= ~(1u << Bot.Body->Seat); Bot.Body->Destroy(); }
		if (Bot.Mind.IsValid()) Bot.Mind->Destroy();
	}
	for (FFoe& Foe : Fight.Foes) if (AActor* It = Foe.Actor()) It->Destroy();
}

/** True once it is over. */
bool Watch(FFight& Fight, double Now, float Dt)
{
	bool bAlive = false, bOpen = false, bBrittle = false;
	for (FFoe& Foe : Fight.Foes)
	{
		if (!Foe.Actor()) { Tell(Fight, Now, TEXT("lost")); return true; }
		if (Fight.FirstBlow == 0 && Foe.Hp() < Foe.MaxHp()) Fight.FirstBlow = Now;
		if (Foe.BrokeAt == 0 && Foe.Broken() != 0) { Foe.BrokeAt = Now; Foe.BrokeWithHealth = float(Foe.Hp()) / Foe.MaxHp(); }
		if (Foe.IsDead()) { if (Foe.FellAt == 0) Foe.FellAt = Now; }
		else bAlive = true;
	}
	if (Fight.FirstBlow > 0 && bAlive)
	{
		for (const FBot& Bot : Fight.Bots)
		{
			if (!Fight.Foes.IsValidIndex(Bot.Prey) || Fight.Foes[Bot.Prey].IsDead()) continue;
			bOpen |= Fight.Foes[Bot.Prey].IsExposed();
			bBrittle |= Fight.Foes[Bot.Prey].IsBrittle();
		}
		Fight.Watched += Dt;
		Fight.Open += bOpen ? Dt : 0;
		Fight.Brittle += bBrittle ? Dt : 0;
	}
	for (FBot& Bot : Fight.Bots)
	{
		ACalyxCharacter* Body = Bot.Body.Get();
		if (!Body) continue;
		const int32 Hp = Body->Hunt->Hp;
		if (const int32 Lost = Bot.LastHp - Hp; Lost > 4)
		{
			Fight.Taken += Lost;
			++Fight.Blows;
			Fight.Biggest = FMath::Max(Fight.Biggest, Lost);
			if (Fight.Plan.bStill) Fight.Bites += FString::Printf(TEXT("%s%d@%.1f"), Fight.Bites.IsEmpty() ? TEXT("") : TEXT("+"), Lost, Now - Fight.FirstBlow);
		}
		if (Fight.Plan.bStill && Hp <= 0) { Tell(Fight, Now, TEXT("down")); return true; }
		// Nobody leaves a measured fight. A Seeker who would soon fall is filled up again, and it is counted.
		if (!Fight.Plan.bStill && Hp < 46) { Body->Hunt->Hp = UHuntPlayerComponent::MaxHp; ++Fight.Falls; }
		Bot.LastHp = Body->Hunt->Hp;
	}
	if (!bAlive) { Tell(Fight, Now, TEXT("won")); return true; }
	if (Now - Fight.Began > (Fight.Plan.bStill ? 120 : TooLongSec)) { Tell(Fight, Now, TEXT("slow")); return true; }
	return false;
}
}

bool IsServerEnabled()
{
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("CalyxFightCheck"));
	return bEnabled;
}

void TickServer(UWorld* World, float Dt)
{
	if (!IsServerEnabled() || !World || bOver || !ReachNavigation::IsReady(World)) return;
	if (!bPlanned)
	{
		bPlanned = true;
		FString Text;
		FParse::Value(FCommandLine::Get(), TEXT("CalyxFights="), Text, false);
		TArray<FString> Lines;
		Text.ParseIntoArray(Lines, TEXT(","));
		for (const FString& Line : Lines)
		{
			FPlan Plan;
			if (Read(Line, Plan)) Waiting.Add(Plan);
			else UE_LOG(LogCalyx, Error, TEXT("FIGHTCHECK cannot read \"%s\""), *Line);
		}
	}
	const double Now = World->GetTimeSeconds();
	for (int32 I = Running.Num() - 1; I >= 0; --I)
	{
		FFight& Fight = *Running[I];
		if (Watch(Fight, Now, Dt))
		{
			++Done;
			Clear(Fight);
			Running.RemoveAt(I);
			continue;
		}
		for (FBot& Bot : Fight.Bots) Think(Fight, Bot, Now);
	}
	for (int32 Lane = 0; Lane < UE_ARRAY_COUNT(Sites); ++Lane)
	{
		if (Running.ContainsByPredicate([Lane](const TUniquePtr<FFight>& It) { return It->Lane == Lane; })) continue;
		const int32 Free = MaxSeats - FMath::CountBits(Seats);
		const int32 Next = Waiting.IndexOfByPredicate([Free](const FPlan& It) { return It.Players <= Free; });
		if (Next == INDEX_NONE) break;
		const FPlan Plan = Waiting[Next];
		Waiting.RemoveAt(Next);
		if (!Begin(*World, Plan, Lane)) UE_LOG(LogCalyx, Error, TEXT("FIGHTCHECK could not begin %s"), *Plan.Name);
	}
	if (Running.IsEmpty() && Waiting.IsEmpty())
	{
		bOver = true;
		UE_LOG(LogCalyx, Display, TEXT("FIGHTCHECK DONE fights=%d world=%.0f"), Done, Now);
		FPlatformMisc::RequestExit(false);
	}
}
}
#endif
