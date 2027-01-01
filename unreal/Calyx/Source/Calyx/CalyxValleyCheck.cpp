#include "CalyxValleyCheck.h"

#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxValley.h"
#include "CalyxWorld.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ReachMachine.h"
#include "ReachNavigation.h"
#include "ReachTraversal.h"
#include "ScrapHound.h"
#include "UnrealClient.h"

namespace CalyxValleyCheck
{
namespace
{
struct FLeg { const TCHAR* Road; const TCHAR* Arrives; }; // a road name after '-' is walked backwards
struct FTrip { const TCHAR* Name; bool bFromTown; TArray<FLeg> Legs; };
/** Together these are every road on the map. A trip from town starts in the square, so its clock is the one in docs/09. */
const TArray<FTrip>& Trips()
{
	static const TArray<FTrip> All = {
		{ TEXT("east"), true, { { TEXT("East road"), TEXT("Sunk Street") }, { TEXT("Foundry road"), TEXT("Foundry") }, { TEXT("Vault cut"), TEXT("Forge-Vault Alpha") }, { TEXT("-Raider loop"), TEXT("Sunk Street again") } } },
		{ TEXT("north"), true, { { TEXT("Freight road"), TEXT("West Depot") }, { TEXT("High road"), TEXT("Snowshed Camp") }, { TEXT("Ice road"), TEXT("Cradle Bunker 09") }, { TEXT("Storm crossing"), TEXT("Relay 4") }, { TEXT("Crater floor"), TEXT("Transmitter") } } },
		{ TEXT("titan"), false, { { TEXT("Titan walk"), TEXT("Cradle Bunker 09") } } },
		{ TEXT("meadow"), true, { { TEXT("Meadow path"), TEXT("Broken Overpass") } } },
		{ TEXT("ridge"), true, { { TEXT("Ridge path"), TEXT("West Depot") } } },
		{ TEXT("lake"), true, { { TEXT("Lake path"), TEXT("East road") } } },
		{ TEXT("dish"), true, { { TEXT("Dish steps"), TEXT("The Dish") } } },
		{ TEXT("hill"), true, { { TEXT("Surveyor's hill"), TEXT("East road") } } },
		{ TEXT("ash"), false, { { TEXT("Ash stair"), TEXT("Foundry") } } }, // only with -CalyxAshStair, which leaves its gates out
	};
	return All;
}
const FVector2D Town(-300, -2300); // Sunreach's mark on the map

struct FView { const TCHAR* Name; FVector2D At, Toward; float Pitch; }; // metres east and north
const FView Views[] = {
	{ TEXT("sunreach-north"), { 30, 30 }, { 100, 500 }, 5 }, { TEXT("gate-home"), { 290, -22 }, { 0, 20 }, -2 }, { TEXT("frost-home"), { 60, 420 }, { 20, 20 }, -5 },
	{ TEXT("hill-east"), { 130, 120 }, { 620, -60 }, 0 }, { TEXT("hill-north"), { 130, 120 }, { 140, 760 }, 3 },
	{ TEXT("seam-south"), { -58, -38 }, { -66, -80 }, -8 }, { TEXT("seam-west"), { -128, 5 }, { -200, 50 }, -6 }, { TEXT("gate"), { 262, -14 }, { 345, -35 }, 3 },
	{ TEXT("sunk-street"), { 400, -72 }, { 520, -205 }, 1 }, { TEXT("foundry-west"), { 575, -140 }, { 0, 0 }, 4 }, { TEXT("overpass"), { -195, 48 }, { -225, 75 }, 3 },
	{ TEXT("high-road"), { -262, 225 }, { -185, 345 }, 2 }, { TEXT("snowshed-south"), { -125, 395 }, { -10, 0 }, -8 }, { TEXT("titan"), { 30, 622 }, { 170, 760 }, 10 },
	{ TEXT("storm"), { 372, 563 }, { 600, 575 }, 3 }, { TEXT("crater"), { 610, 574 }, { 775, 552 }, 4 }, { TEXT("lake"), { 30, -118 }, { 100, -210 }, -3 },
	{ TEXT("transmitter-home"), { 735, 560 }, { 0, 20 }, 4 },
};

struct FState
{
	TWeakObjectPtr<UWorld> World;
	FString Shots;
	int32 Trip = -1, Leg = 0, Point = 0, Blocks = 0, Falls = 0, Walked = 0;
	TArray<FVector2D> Way;
	TArray<FVector> Town; // the streets from the square to where the road begins
	double Clock = 0, Distance = 0, LegClock = 0, LegDistance = 0;
	float Settled = 0, Wait = 0, Stuck = 0, Falling = 0;
	double Best = 1e10;
	FVector Last = FVector::ZeroVector;
	bool bEnded = false, bShot = false;
	int32 Streets = 0;
	double Began = 0;
};
FState& State() { static FState S; return S; }

bool Put(ACalyxCharacter& Player, const FVector2D& At)
{
	const float Half = Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	// Close to the spot, wherever a capsule has room.
	for (int32 I = 0; I < 40; ++I)
	{
		const double A = I * 2.4, R = 45 * FMath::Sqrt((double)I);
		const FVector2D P = At + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R;
		FVector Ground;
		const FVector Near(P, ReachTraversal::SurfaceZ(P));
		if (!ReachNavigation::SampleAuthoritativeGround(*Player.GetWorld(), Near, 250, 250, &Player, Ground)) continue;
		if (Player.TeleportTo(Ground + FVector(0, 0, Half + 4), Player.GetActorRotation(), false, false)) return true;
	}
	return false;
}

const Valley::FRoad* Road(FString Name)
{
	Name.RemoveFromStart(TEXT("-"));
	return Valley::Roads().FindByPredicate([&Name](const Valley::FRoad& R) { return R.Name == Name; });
}

void StartLeg(FState& S, const bool bJoin)
{
	const FLeg& L = Trips()[S.Trip].Legs[S.Leg];
	S.Way = Road(L.Road)->Points;
	if (L.Road[0] == TEXT('-')) Algo::Reverse(S.Way);
	S.Point = bJoin ? 0 : 1;
	S.Town.Reset();
	S.LegClock = S.LegDistance = 0;
	S.Streets = 0;
	S.Best = 1e10;
	S.Stuck = 0;
}

void Finish(FState& S, const bool bPass, const FString& Why)
{
	S.bEnded = true;
	UE_LOG(LogCalyx, Display, TEXT("VALLEY %s %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), *Why);
	FPlatformMisc::RequestExit(false);
}

void Photograph(FState& S, ACalyxController& PC, ACalyxCharacter& Player, const float Dt)
{
	if (S.Wait > 0) { S.Wait -= Dt; return; }
	if (S.bShot) { S.bShot = false; ++S.Trip; }
	else if (S.Trip < 0) S.Trip = 0;
	else
	{
		FScreenshotRequest::RequestScreenshot(S.Shots / (FString(Views[S.Trip].Name) + TEXT(".png")), false, false);
		S.bShot = true;
		S.Wait = 0.3f;
		return;
	}
	if (S.Trip >= UE_ARRAY_COUNT(Views)) return Finish(S, S.Blocks == 0, FString::Printf(TEXT("%d views, %d without room to stand"), (int32)UE_ARRAY_COUNT(Views), S.Blocks));
	const FView& V = Views[S.Trip];
	const FVector2D At(V.At.X * 100, -V.At.Y * 100), To(V.Toward.X * 100, -V.Toward.Y * 100);
	if (!Put(Player, At)) { ++S.Blocks; UE_LOG(LogCalyx, Error, TEXT("VALLEY no room at %s"), V.Name); }
	PC.SetControlRotation(FRotator(V.Pitch, FMath::RadiansToDegrees(FMath::Atan2(To.Y - At.Y, To.X - At.X)), 0));
	S.Wait = 3.f; // the exposure and the temporal history have to settle
}
}

bool IsEnabled()
{
	FString Folder;
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("CalyxValleyWalk")) || FParse::Value(FCommandLine::Get(), TEXT("CalyxValleyShots="), Folder);
	return bEnabled;
}

void Step(ACalyxController& PC, ACalyxCharacter& Player, const float Dt)
{
	FState& S = State();
	UWorld* World = Player.GetWorld();
	if (S.bEnded) return;
	if (S.World.Get() != World)
	{
		S = FState();
		S.World = World;
		FParse::Value(FCommandLine::Get(), TEXT("CalyxValleyShots="), S.Shots);
	}
	if (FAssetCompilingManager::Get().GetNumRemainingAssets() > 0) return;
	S.Settled += Dt;
	if (S.Settled < 2.f) return;
	// Navigation is built on real time, and this may be running many times faster.
	if (S.Began == 0) S.Began = FPlatformTime::Seconds();
	if (FPlatformTime::Seconds() - S.Began < 60 && !ReachNavigation::IsReady(World)) return;
	if (Valley::Roads().IsEmpty()) return Finish(S, false, TEXT("there is no valley"));
	for (TActorIterator<AReachMachine> It(World); It; ++It) It->Destroy();
	for (TActorIterator<AScrapHound> It(World); It; ++It) It->Destroy();
	if (!S.Shots.IsEmpty()) return Photograph(S, PC, Player, Dt);

	static const bool bAsh = FParse::Param(FCommandLine::Get(), TEXT("CalyxAshStair"));
	const FVector At = Player.GetActorLocation();
	if (S.Trip < 0 || S.Leg >= Trips()[S.Trip].Legs.Num())
	{
		++S.Trip;
		if (S.Trip < Trips().Num() && !bAsh && FCString::Strcmp(Trips()[S.Trip].Name, TEXT("ash")) == 0) ++S.Trip;
		if (S.Trip >= Trips().Num())
			return Finish(S, S.Blocks == 0 && S.Falls == 0, FString::Printf(TEXT("%d roads walked, %d blocked, %d falls"), S.Walked, S.Blocks, S.Falls));
		for (const FLeg& L : Trips()[S.Trip].Legs)
			if (!Road(L.Road)) return Finish(S, false, FString::Printf(TEXT("no road called %s"), L.Road));
		S.Leg = 0;
		S.Clock = S.Distance = 0;
		StartLeg(S, Trips()[S.Trip].bFromTown);
		if (!Put(Player, Trips()[S.Trip].bFromTown ? Town : S.Way[0])) return Finish(S, false, FString::Printf(TEXT("no room at the start of %s"), Trips()[S.Trip].Name));
		if (Trips()[S.Trip].bFromTown)
		{
			// Start as a player would, by the streets and out of a gate, and pick the road up 8 m along.
			while (S.Point + 1 < S.Way.Num() && FVector2D::Distance(S.Way[S.Point], S.Way[0]) < 800) ++S.Point;
			const FVector2D P = S.Way[S.Point];
			if (!ReachNavigation::IsReady(World) || !ReachNavigation::FindGroundPath(*World, Player.GetActorLocation(), FVector(P, ReachTraversal::SurfaceZ(P)), S.Town))
				return Finish(S, false, FString::Printf(TEXT("no way out of town to %s"), Trips()[S.Trip].Legs[0].Road));
			TArray<FVector2D> All;
			for (const FVector& V : S.Town) All.Add(FVector2D(V));
			for (int32 I = S.Point + 1; I < S.Way.Num(); ++I) All.Add(S.Way[I]);
			S.Streets = S.Town.Num();
			S.Way = MoveTemp(All);
			S.Point = 1;
		}
		S.Last = Player.GetActorLocation();
		S.Wait = 0.4f;
		return;
	}
	if (S.Wait > 0) { S.Wait -= Dt; S.Last = At; return; }

	const FLeg& Leg = Trips()[S.Trip].Legs[S.Leg];
	const double Moved = FVector::Dist2D(At, S.Last);
	S.Last = At;
	S.Clock += Dt; S.LegClock += Dt;
	S.Distance += Moved; S.LegDistance += Moved;
	if (Player.GetCharacterMovement()->IsFalling()) S.Falling += Dt; else S.Falling = 0;
	if (S.Falling > 0.7f && S.Falling - Dt <= 0.7f)
	{
		++S.Falls;
		UE_LOG(LogCalyx, Error, TEXT("VALLEY fell on %s at %s"), Leg.Road, *At.ToCompactString());
	}

	const FVector2D Here(At.X, At.Y);
	while (S.Point < S.Way.Num() && FVector2D::Distance(Here, S.Way[S.Point]) < (S.Point + 1 >= S.Way.Num() ? 60. : S.Point < S.Streets ? 35. : 130.)) { ++S.Point; S.Best = 1e10; S.Stuck = 0; }
	if (S.Point >= S.Way.Num())
	{
		++S.Walked;
		UE_LOG(LogCalyx, Display, TEXT("VALLEY arrived trip=%s road=\"%s\" at=\"%s\" leg=%.0fm/%.0fs total=%.0fm/%.0fs z=%.0f"), Trips()[S.Trip].Name, Leg.Road, Leg.Arrives,
			S.LegDistance / 100, S.LegClock, S.Distance / 100, S.Clock, At.Z / 100);
		if (++S.Leg < Trips()[S.Trip].Legs.Num()) StartLeg(S, true);
		return;
	}
	const FVector2D Delta = S.Way[S.Point] - Here;
	const double Left = Delta.Size();
	if (Left < S.Best - 4) { S.Best = Left; S.Stuck = 0; } else S.Stuck += Dt;
	if (S.Stuck > 1.3f)
	{
		++S.Blocks;
		UE_LOG(LogCalyx, Error, TEXT("VALLEY blocked on %s at %s, %.0f cm from point %d of %d, standing on %s"), Leg.Road, *At.ToCompactString(), Left, S.Point, S.Way.Num(), *GetNameSafe(Player.GetMovementBaseObject()));
		// Carry on past it, so one run finds every fault.
		S.Point = FMath::Min(S.Point + 2, S.Way.Num() - 1);
		S.Stuck = 0; S.Best = 1e10;
		if (S.Blocks > 25 || !Put(Player, S.Way[S.Point])) return Finish(S, false, TEXT("too many obstacles"));
		S.Last = Player.GetActorLocation();
		return;
	}
	PC.SetControlRotation(FRotator(-10, FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X)), 0));
	Player.AddMovementInput(FVector(Delta / Left, 0), 1.f);
}
}
#endif
