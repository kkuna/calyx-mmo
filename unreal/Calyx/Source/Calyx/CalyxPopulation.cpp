#include "CalyxPopulation.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxMachineLevels.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "ReachMachine.h"
#include "ScrapHound.h"
#include "WestReach.h"

FString CalyxPlacements::Problem(const FCalPlacement& Row)
{
	if (!Row.Id || !*Row.Id) return TEXT("has no id");
	if (!CalyxMachines::IsValid(Row.Kind)) return TEXT("names no machine");
	if (Row.Level < 1 || Row.Level > CalyxMachines::Growth().MaxLevel) return TEXT("has a level outside the table");
	if (int32(Row.Tier) >= CalyxMachines::TierCount) return TEXT("names no tier");
	if (Row.Count < 1 || Row.Count > FCalPlacement::MaxCount) return TEXT("has nobody in it, or too many");
	if (!FMath::IsFinite(Row.X) || !FMath::IsFinite(Row.Y) || !FMath::IsFinite(Row.YawDeg)) return TEXT("stands nowhere");
	if (!(Row.RadiusCm >= 400.f)) return TEXT("has no territory");
	if ((Row.Count > 1) != (Row.SpacingCm >= 250.f)) return TEXT("has the wrong spacing for its size");
	if (!(Row.ReturnSec >= 0.f)) return TEXT("has a return time below zero");
	if (Row.SearchRings < 0 || (Row.bExact && (Row.Count > 1 || Row.SearchRings > 0))) return TEXT("cannot be both exact and searching");
	if (Row.PatrolCount < 0 || Row.PatrolCount == 1 || Row.PatrolCount > FCalPlacement::MaxPatrol) return TEXT("has a path that is no path");
	for (int32 I = 0; I < Row.PatrolCount; ++I)
		if (FVector2D::Distance({ Row.Patrol[I].X, Row.Patrol[I].Y }, { Row.X, Row.Y }) > Row.RadiusCm) return TEXT("walks out of its own territory");
	return {};
}

int32 CalyxPlacements::Validate(TConstArrayView<FCalPlacement> Rows, TArray<FString>* OutProblems)
{
	TArray<FString> Found;
	TSet<FString> Names;
	if (Rows.IsEmpty()) Found.Add(TEXT("The placement table is empty"));
	for (const FCalPlacement& Row : Rows)
	{
		if (const FString What = Problem(Row); !What.IsEmpty()) Found.Add(FString::Printf(TEXT("Placement \"%s\" %s"), Row.Id ? Row.Id : TEXT(""), *What));
		bool bTwice = false;
		Names.Add(Row.Id, &bTwice);
		if (bTwice) Found.Add(FString::Printf(TEXT("Placement \"%s\" is used twice"), Row.Id));
	}
	if (OutProblems) *OutProblems = Found;
	else for (const FString& Line : Found) UE_LOG(LogCalyx, Error, TEXT("%s"), *Line);
	return Found.Num();
}

namespace
{
// Leave the training court, loom path and starting ring open. A tree or authored rock
// can move as the landscape changes, so require a body-width free patch at ground level.
// Each ring of eight tries stands 175 cm further out.
bool FindOpenGround(const UWorld& World, const FVector2D& Site, float Radius, int32 Rings, FVector& OutAt)
{
	for (int32 I = 0; I <= Rings * 8; ++I)
	{
		const double Angle = (I - 1) * UE_PI * 0.25;
		const double R = I == 0 ? 0.0 : 175.0 * (1 + (I - 1) / 8);
		const FVector At = WestReach::Feet(Site + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * R);
		if (World.OverlapBlockingTestByChannel(At + FVector(0, 0, Radius + 32.f), FQuat::Identity,
			ECC_Pawn, FCollisionShape::MakeSphere(Radius))) continue;
		OutAt = At;
		return true;
	}
	return false;
}

template <class T>
AActor* Place(UWorld& World, const FTransform& At, const FCalMachineSetup& Setup, ICalyxPlacedMachine*& OutMachine)
{
	T* Machine = World.SpawnActorDeferred<T>(T::StaticClass(), At, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Machine) return nullptr;
	Machine->Configure(Setup);
	if (Setup.Group) Setup.Group->Add(*Machine, *Machine);
	Machine->FinishSpawning(At);
	OutMachine = Machine;
	UE_LOG(LogCalyx, Display, TEXT("Wildlife: %s at %s"), Machine->DisplayName(), *Machine->GetActorLocation().ToString());
	return Machine;
}
}

void FCalyxPopulation::Spawn(UWorld& World, bool bLoneExact)
{
	const TConstArrayView<FCalPlacement> Rows = CalyxPlacements::All();
	CalyxPlacements::Validate(Rows);
	for (const FCalPlacement& Row : Rows)
	{
		if (!CalyxPlacements::Problem(Row).IsEmpty() || (Row.bExact && !bLoneExact)) continue;
		FCalMachineSetup Setup;
		Setup.Kind = Row.Kind;
		Setup.Level = Row.Level;
		Setup.Tier = Row.Tier;
		Setup.RadiusCm = Row.RadiusCm;
		Setup.ReturnSec = Row.ReturnSec;
		Setup.Temper = Row.Temper;
		Setup.bPlaced = true;
		Setup.HealthShare = CalyxMachines::PackShare(Row.Kind, Row.Count);
		if (Row.Count > 1)
		{
			Setup.Group = MakeShared<FCalyxMachineGroup>();
			Setup.Group->Id = Row.Id;
			Setup.Group->Kind = Row.Kind;
		}
		const FVector2D Centre(Row.X, Row.Y);
		const float Body = (Row.Kind == ECalMachine::Fanear ? 108.f : 120.f) * CalyxMachines::Tier(Row.Tier).Size;
		for (int32 I = 0; I < Row.Count; ++I)
		{
			const FVector2D Site = CalyxGroups::Spot(Centre, Row.YawDeg, Row.SpacingCm, Row.Count, I);
			Setup.Patrol.Reset();
			for (int32 P = 0; P < Row.PatrolCount; ++P) Setup.Patrol.Add(FVector2D(Row.Patrol[P].X, Row.Patrol[P].Y) + Site - Centre);

			FVector At(Site, 0.0);
			if (!Row.bExact && !FindOpenGround(World, Site, Body, Row.SearchRings, At))
			{
				UE_LOG(LogCalyx, Error, TEXT("Placement \"%s\": no open ground for machine %d near %s"), Row.Id, I, *Site.ToString());
				continue;
			}
			const FTransform Stand(FRotator(0, Row.YawDeg, 0), At);
			FEntry Entry;
			Entry.Actor = Row.Kind == ECalMachine::Hound ? Place<AScrapHound>(World, Stand, Setup, Entry.Machine) : Place<AReachMachine>(World, Stand, Setup, Entry.Machine);
			Entry.Place = &Row;
			Entry.NearAt = World.GetTimeSeconds();
			if (Entry.Actor.IsValid()) Live.Add(Entry);
			else UE_LOG(LogCalyx, Error, TEXT("Placement \"%s\": machine %d did not spawn"), Row.Id, I);
		}
	}
	UE_LOG(LogCalyx, Display, TEXT("Population: %d machines in %d places"), Live.Num(), Rows.Num());
}

void FCalyxPopulation::Tick(const UWorld& World)
{
	const double Now = World.GetTimeSeconds();
	if (Now < NextLook || Live.IsEmpty()) return;
	NextLook = Now + 0.25;

	TArray<FVector2D, TInlineAllocator<24>> Seekers;
	if (const AGameStateBase* State = World.GetGameState())
		for (const APlayerState* Player : State->PlayerArray)
			if (const APawn* Pawn = Player ? Player->GetPawn() : nullptr) Seekers.Add(FVector2D(Pawn->GetActorLocation()));

	for (FEntry& It : Live)
	{
		const AActor* Actor = It.Actor.Get();
		if (!Actor) continue;
		const FVector2D At(Actor->GetActorLocation());
		const bool bNear = Seekers.ContainsByPredicate([&At](const FVector2D& Who) { return FVector2D::DistSquared(Who, At) < FMath::Square(CalyxPlacements::WakeWithinCm); });
		if (bNear)
		{
			It.NearAt = Now;
			It.Machine->SetAsleep(false);
		}
		else if (It.Machine->IsAsleep()) It.Machine->TickAsleep();
		else if (Now - It.NearAt >= CalyxPlacements::SleepAfterSec && It.Machine->IsSettled()) It.Machine->SetAsleep(true);
	}
}

const FCalyxPopulation::FEntry* FCalyxPopulation::Find(const TCHAR* Id, int32 Member) const
{
	for (const FEntry& It : Live)
		if (FCString::Strcmp(It.Place->Id, Id) == 0 && Member-- == 0) return &It;
	return nullptr;
}
