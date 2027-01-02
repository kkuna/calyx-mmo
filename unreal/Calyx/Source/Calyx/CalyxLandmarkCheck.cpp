#include "CalyxLandmarkCheck.h"

#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxLandmarks.h"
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
#include "ScrapHound.h"
#include "UnrealClient.h"

namespace CalyxLandmarkCheck
{
namespace
{
enum ESite : int32 { World, Overpass, Gate };
/** A route in cm in the landmark's frame. The first point's Z is the height to start from, over the ground at the landmark's spot. */
struct FRoute { const TCHAR* Name; ESite Site; FVector Start; TArray<FVector2D> Way; float EndsAt; bool bDrops; }; // EndsAt: the height to end at, 0 for the ground
const TArray<FRoute>& Routes()
{
	static const TArray<FRoute> All = {
		{ TEXT("up the fallen span and along the deck"), Overpass, { 4900, 0, 0 }, { { 3600, 0 }, { 2900, 0 }, { 1205, 0 }, { 0, 0 }, { -3700, 0 } }, 1020, false },
		{ TEXT("up its left side and back down its right"), Overpass, { 4900, -380, 0 }, { { 1000, -380 }, { 1000, 380 }, { 4900, 380 } }, 0, false },
		{ TEXT("round the deck along its rails"), Overpass, { 900, 440, 1020 }, { { -3650, 440 }, { -3650, -440 }, { 900, -440 } }, 1020, false },
		{ TEXT("down the hanging end and over the heap"), Overpass, { -3300, 120, 1020 }, { { -4700, 120 }, { -5900, 900 } }, 0, true },
		{ TEXT("the High road under the deck"), Overpass, { 100, 2600, 0 }, { { 0, 0 }, { -100, -2600 } }, 0, false },
		{ TEXT("the far side of the first pier"), Overpass, { -1900, 2300, 0 }, { { -1700, 0 }, { -1900, -2300 } }, 0, false },
		{ TEXT("the whole dressed stretch of the High road"), Overpass, { 830, 5500, 0 }, { { 480, 4025 }, { 258, 2846 }, { 100, 1657 }, { 0, 0 }, { 22, -1541 }, { 122, -3138 }, { 448, -5516 } }, 0, false },
		{ TEXT("through the gate"), Gate, { -3200, 0, 0 }, { { 0, 0 }, { 2600, 0 } }, 0, false },
		{ TEXT("through the gate along its north pier"), Gate, { -2600, -960, 0 }, { { 900, -930 }, { 1500, -300 } }, 0, false },
		{ TEXT("through the gate along its south pier"), Gate, { -2600, 930, 0 }, { { 900, 850 }, { 1100, 300 }, { 1700, 200 } }, 0, false },
	};
	return All;
}
/** Where the player stands and looks, in the same frame, or on the map. A Z under 100 means the ground. */
struct FView { const TCHAR* Name; ESite Site; FVector At, To; };
const FView Views[] = {
	{ TEXT("overpass-road"), Overpass, { 500, 3600, 0 }, { 0, 0, 700 } }, { TEXT("overpass-high-119m"), World, { -12610, -893, 0 }, { -22500, -7500, 2300 } }, { TEXT("overpass-high-100m"), World, { -14501, -1541, 0 }, { -22500, -7500, 2300 } },
	{ TEXT("overpass-meadow-136m"), World, { -22932, 6055, 0 }, { -23000, -7000, 2300 } }, { TEXT("overpass-meadow-95m"), World, { -24153, 2842, 0 }, { -23000, -7000, 2300 } },
	{ TEXT("overpass-north-98m"), World, { -27011, -16209, 0 }, { -22500, -7500, 2300 } }, { TEXT("overpass-floor"), Overpass, { -2300, 1700, 0 }, { -3100, -900, 400 } }, { TEXT("overpass-foot"), Overpass, { 5300, 700, 0 }, { 2500, 0, 450 } },
	{ TEXT("overpass-ramp"), Overpass, { 2300, 0, 560 }, { -400, 0, 1100 } }, { TEXT("overpass-deck-west"), Overpass, { -400, 60, 1020 }, { -3600, -40, 1100 } }, { TEXT("overpass-deck-east"), Overpass, { -1500, -60, 1020 }, { 3600, 60, 800 } },
	{ TEXT("overpass-vantage"), Overpass, { -3000, -400, 1020 }, { -3200, -1500, 0 } }, { TEXT("overpass-hang"), Overpass, { -5900, 1000, 0 }, { -3900, -200, 600 } }, { TEXT("overpass-under"), Overpass, { -300, -3000, 0 }, { 200, 0, 600 } },
	{ TEXT("oldroad-south"), Overpass, { 430, 4700, 0 }, { 60, 1000, -100 } }, { TEXT("oldroad-sedan"), Overpass, { 90, 3560, 0 }, { -90, 2900, -400 } }, { TEXT("oldroad-under"), Overpass, { -60, 560, 0 }, { 160, -1900, 330 } },
	{ TEXT("oldroad-wagon"), Overpass, { 290, -330, 0 }, { 500, -1300, 90 } }, { TEXT("oldroad-north"), Overpass, { 290, -4850, 0 }, { 30, -2000, 480 } }, { TEXT("oldroad-sign"), Overpass, { 420, 3050, 0 }, { 560, 2200, -240 } }, { TEXT("oldroad-deck"), Overpass, { -200, 430, 1020 }, { 120, 2700, -400 } },
	{ TEXT("gate-hill-262m"), World, { 4878, -8111, 0 }, { 29500, 2300, 2700 } }, { TEXT("gate-road-200m"), World, { 10534, -5375, 0 }, { 29500, 2300, 2700 } },
	{ TEXT("gate-road-160m"), World, { 14067, -3529, 0 }, { 29500, 2300, 2700 } }, { TEXT("gate-redrock-97m"), World, { 38159, 5489, 0 }, { 29500, 2300, 2700 } }, { TEXT("gate-120m"), Gate, { -12000, -400, 0 }, { 600, 0, 900 } },
	{ TEXT("gate-road"), Gate, { -2900, 250, 0 }, { 600, 0, 850 } }, { TEXT("gate-through-east"), Gate, { -500, 0, 0 }, { 4000, 0, 500 } }, { TEXT("gate-through-west"), Gate, { 2300, 0, 0 }, { -2000, 0, 600 } },
	{ TEXT("gate-redrock"), Gate, { 3900, 150, 0 }, { 400, 0, 900 } }, { TEXT("gate-pier"), Gate, { -900, 400, 0 }, { 700, 1400, 700 } }, { TEXT("gate-camp"), Gate, { -2100, -350, 0 }, { -1350, -760, 180 } }, { TEXT("gate-wreck"), Gate, { 900, 200, 0 }, { 1420, 560, 60 } },
};

FTransform Frame(const ESite Site) { return Site == World ? FTransform::Identity : Landmarks::Frame(Site == Gate); }

struct FState
{
	TWeakObjectPtr<UWorld> Level;
	FString Shots, Only;
	int32 Item = -1, Point = 0, Bad = 0, Good = 0;
	float Settled = 0, Wait = 0, Stuck = 0, Air = 0, Airborne = 0;
	double Best = 1e10, Clock = 0, Distance = 0, Began = 0;
	FVector Last = FVector::ZeroVector;
	bool bEnded = false, bShot = false, bStarted = false;
};
FState& State() { static FState S; return S; }

void Finish(FState& S, const bool bPass, const FString& Why)
{
	S.bEnded = true;
	UE_LOG(LogCalyx, Display, TEXT("LANDMARK %s %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), *Why);
	FPlatformMisc::RequestExit(false);
}

bool Put(ACalyxCharacter& Player, const ESite Site, const FVector& At)
{
	FVector P = Frame(Site).TransformPosition(At), Ground;
	if (At.Z < 100) P.Z = Valley::Ground(FVector2D(P));
	if (!ReachNavigation::SampleAuthoritativeGround(*Player.GetWorld(), P, 150, 150, &Player, Ground)) return false;
	return Player.TeleportTo(Ground + FVector(0, 0, Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 4), Player.GetActorRotation(), false, false);
}

void Photograph(FState& S, ACalyxController& PC, ACalyxCharacter& Player, const float Dt)
{
	if (S.Wait > 0) { S.Wait -= Dt; return; }
	if (S.Item >= 0 && !S.bShot && S.bStarted)
	{
		FScreenshotRequest::RequestScreenshot(S.Shots / (FString(Views[S.Item].Name) + TEXT(".png")), false, false);
		S.bShot = true; ++S.Good;
		S.Wait = 0.3f;
		return;
	}
	S.bShot = false; S.bStarted = true;
	do ++S.Item; while (S.Item < UE_ARRAY_COUNT(Views) && !S.Only.IsEmpty() && !FString(Views[S.Item].Name).Contains(S.Only));
	if (S.Item >= UE_ARRAY_COUNT(Views)) return Finish(S, S.Bad == 0 && S.Good > 0, FString::Printf(TEXT("%d views, %d without room to stand"), S.Good, S.Bad));
	const FView& V = Views[S.Item];
	if (!Put(Player, V.Site, V.At)) { ++S.Bad; UE_LOG(LogCalyx, Error, TEXT("LANDMARK no room at %s"), V.Name); }
	const FVector Look = Frame(V.Site).TransformPosition(V.To) - Player.GetActorLocation() - FVector(0, 0, 90);
	PC.SetControlRotation(Look.Rotation());
	S.Wait = 3.f; // the exposure and the temporal history have to settle
}

void Walk(FState& S, ACalyxController& PC, ACalyxCharacter& Player, const float Dt)
{
	const TArray<FRoute>& All = Routes();
	if (!S.bStarted)
	{
		if (++S.Item >= All.Num()) return Finish(S, S.Bad == 0, FString::Printf(TEXT("%d routes walked, %d with a fault"), S.Good, S.Bad));
		S.bStarted = true;
		S.Point = 0; S.Best = 1e10; S.Stuck = S.Air = S.Airborne = 0; S.Clock = S.Distance = 0;
		if (!Put(Player, All[S.Item].Site, All[S.Item].Start)) { ++S.Bad; S.bStarted = false; UE_LOG(LogCalyx, Error, TEXT("LANDMARK no room at the start: %s"), All[S.Item].Name); }
		S.Wait = 0.5f;
		return;
	}
	const FVector At = Player.GetActorLocation();
	if (S.Wait > 0) { S.Wait -= Dt; S.Last = At; return; }
	const FRoute& R = All[S.Item];
	const FTransform Place = Frame(R.Site);
	S.Clock += Dt; S.Distance += FVector::Dist2D(At, S.Last); S.Last = At;
	if (Player.GetCharacterMovement()->IsFalling()) { S.Air += Dt; S.Airborne = FMath::Max(S.Airborne, S.Air); } else S.Air = 0;
	const FVector Here = Place.InverseTransformPosition(At);
	if (S.Point < R.Way.Num() && FVector2D::Distance(FVector2D(Here), R.Way[S.Point]) < 60) { ++S.Point; S.Best = 1e10; S.Stuck = 0; }
	const double Feet = Here.Z - Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	if (S.Point >= R.Way.Num())
	{
		if (S.Air > 0) return; // let it land
		const double Ground = Valley::Ground(FVector2D(At)) - Place.GetLocation().Z, Off = Feet - (R.EndsAt > 0 ? R.EndsAt : Ground);
		const bool bGood = FMath::Abs(Off) < 30 && (R.bDrops || S.Airborne < 0.35f);
		++(bGood ? S.Good : S.Bad);
		UE_LOG(LogCalyx, Display, TEXT("LANDMARK route=\"%s\" %s %.0fm in %.1fs, %.2f m/s, longest in the air %.2fs, ends %.0f cm from where it should"), R.Name, bGood ? TEXT("good") : TEXT("BAD"), S.Distance / 100, S.Clock, S.Distance / 100 / S.Clock, S.Airborne, Off);
		S.bStarted = false;
		return;
	}
	const FVector2D Delta = FVector2D(Place.TransformPosition(FVector(R.Way[S.Point], 0))) - FVector2D(At);
	const double Left = Delta.Size();
	if (Left < S.Best - 4) { S.Best = Left; S.Stuck = 0; } else S.Stuck += Dt;
	if (S.Stuck > 1.3f)
	{
		++S.Bad; S.bStarted = false;
		UE_LOG(LogCalyx, Error, TEXT("LANDMARK blocked: %s, at %s in its frame, on the way to point %d, standing on %s"), R.Name, *Here.ToCompactString(), S.Point, *GetNameSafe(Player.GetMovementBaseObject()));
		return;
	}
	PC.SetControlRotation(FRotator(-10, FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X)), 0));
	Player.AddMovementInput(FVector(Delta / Left, 0), 1.f);
}
}

bool IsEnabled()
{
	FString Folder;
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("CalyxLandmarkWalk")) || FParse::Value(FCommandLine::Get(), TEXT("CalyxLandmarkShots="), Folder);
	return bEnabled;
}

void Step(ACalyxController& PC, ACalyxCharacter& Player, const float Dt)
{
	FState& S = State();
	UWorld* Level = Player.GetWorld();
	if (S.bEnded) return;
	if (S.Level.Get() != Level)
	{
		S = FState();
		S.Level = Level;
		FParse::Value(FCommandLine::Get(), TEXT("CalyxLandmarkShots="), S.Shots);
		FParse::Value(FCommandLine::Get(), TEXT("CalyxLandmarkOnly="), S.Only);
	}
	if (FAssetCompilingManager::Get().GetNumRemainingAssets() > 0) return;
	S.Settled += Dt;
	if (S.Settled < 2.f) return;
	for (TActorIterator<AReachMachine> It(Level); It; ++It) It->Destroy();
	for (TActorIterator<AScrapHound> It(Level); It; ++It) It->Destroy();
	if (S.Shots.IsEmpty()) Walk(S, PC, Player, Dt); else Photograph(S, PC, Player, Dt);
}
}
#endif
