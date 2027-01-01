// Three places worth walking to in the western valley, and the freight road between them: the salvage depot under the fallen highway,
// the cart the lost crew left behind, and the rangers' lookout. WestReach.h says where they are. What is solid is decided here from the
// same numbers that are drawn, so a server needs no assets. Everything is made from materials the workshop, relay and meadow already ship.
#include "WestReachArt.h"
#include "ReachBake.h"
#include "WestReach.h"
#include "Calyx.h"
#include "CalyxWorld.h"
#include "ReachTraversal.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "StaticMeshAttributes.h"

namespace WestReachSites
{
// ---------------------------------------------------------------- layout
// Centimetres. X of a place faces whoever arrives, Y is to their left as they look at it, Z is up from the ground at its middle.
enum class ESite : uint8 { Depot, Cart, Lookout };

const FTransform& SiteAt(const ESite Site)
{
	static const FTransform Places[] = {
		FTransform(FRotator(0, 14, 0), WestReach::Feet(WestReach::Depot)),     // down the freight road
		FTransform(FRotator(0, -97, 0), WestReach::Feet(WestReach::LostCart)), // across the meadow path, so the wreck lies beside it
		FTransform(FRotator(0, 50, 0), WestReach::Feet(WestReach::Lookout)),   // out over the basin
	};
	return Places[int32(Site)];
}
/** How far the ground at a point of a place is above the ground at its middle. */
double Rise(const ESite Site, const double X, const double Y)
{
	const FVector P = SiteAt(Site).TransformPosition(FVector(X, Y, 0));
	return WestReach::Feet(FVector2D(P)).Z - SiteAt(Site).GetLocation().Z;
}

// ---- the depot
constexpr double DeckX = -500, DeckY = 465, DeckWide = 480, DeckLong = 670, DeckTop = 590, DeckThick = 42, Girder = 54;
constexpr double PierX = 62, PierY = 52, PierRows[] = { 300, 690 }, StumpY = -610;
constexpr double RampPitch = 29, RampLong = 880, RampFoot = 60; // the fallen span climbs away from the break, and can be walked up
constexpr double WinchX = -165, WinchY = 400;
constexpr double HaulerX = 95, HaulerY = 205, HaulerTop = 226;
constexpr double AwningX = -105, AwningY[] = { -430, -690 };
constexpr double CotX = -365, CotY = -590, FireX = -95, FireY = -335, BenchX = 0, BenchY = -450, BenchYaw = 10;
constexpr double RosterX = -24, RosterPosts[] = { -42, 42 }; // too close together to walk between, and nothing solid on the line of sight

double RampLowZ() { return Rise(ESite::Depot, DeckX, RampFoot) + 2; }
/** The driving surface of the fallen span, in the depot's frame. */
double RampTop(const double Y) { return RampLowZ() + (RampFoot - Y) * FMath::Tan(FMath::DegreesToRadians(RampPitch)); }
FTransform RampFrame()
{
	const double A = FMath::DegreesToRadians(RampPitch);
	const FVector Along(0, FMath::Cos(A), -FMath::Sin(A));
	return FTransform(FRotationMatrix::MakeFromXY(FVector::ForwardVector, Along).ToQuat(), FVector(DeckX, RampFoot, RampLowZ()) - Along * (RampLong / 2)) * SiteAt(ESite::Depot);
}
FTransform HaulerFrame()
{
	const FTransform At = FTransform(FRotator(0, -18, 0), FVector(-150, 760, 0)) * SiteAt(ESite::Depot);
	return FTransform(At.GetRotation(), WestReach::Feet(FVector2D(At.GetLocation())));
}
/** Pieces of deck lying on the ground. Up is the height of the middle over it. */
struct FShard { double X, Y, Up; FVector Half; FRotator Turn; };
const FShard Shards[] = {
	{ -215, 190, 7, FVector(40, 30, 17), FRotator(9, 28, -7) },
	{ -566, 176, 12, FVector(74, 42, 19), FRotator(-14, 62, 10) },
	{ -672, 92, 20, FVector(58, 47, 20), FRotator(24, 8, -12) },
	{ -232, -118, 3, FVector(26, 20, 11), FRotator(-8, 77, 6) },
};
FTransform ShardAt(const FShard& S) { return FTransform(S.Turn, FVector(S.X, S.Y, Rise(ESite::Depot, S.X, S.Y) + S.Up)) * SiteAt(ESite::Depot); }

// ---- the lost cart
const FVector CartTongue(285, 0, 74);              // the tip of its tongue, in the cart's own frame: X forward, Y to the side it fell on
constexpr double CartBar = 140, CartBuckle = 114;  // where that tip and the buckle hang, over the middle of the place
const FVector2D WheelSpot(-125, -225);
/** Over on its downhill side until the wheels up there just touch, and nose up as far as it takes for the low corner of its tail to sit in the earth. */
const FTransform& CartFrame()
{
	static const FTransform Result = []
	{
		const FTransform& Site = SiteAt(ESite::Cart);
		const double Roll = FMath::DegreesToRadians(40.);
		const auto Pose = [&](const double Degrees)
		{
			const double A = FMath::DegreesToRadians(Degrees);
			const FQuat Q = FRotationMatrix::MakeFromXY(FVector(FMath::Cos(A), 0, FMath::Sin(A)), FVector(0, FMath::Cos(Roll), -FMath::Sin(Roll))).ToQuat();
			return FTransform(Q, FVector(-4, 0, CartBar) - Q.RotateVector(CartTongue)) * Site;
		};
		double Low = 4, High = 40;
		for (int32 K = 0; K < 20; ++K)
		{
			const double Middle = (Low + High) / 2;
			const FVector Tail = Pose(Middle).TransformPosition(FVector(-132, 50, 62));
			(Tail.Z > WestReach::Feet(FVector2D(Tail)).Z - 5 ? Low : High) = Middle;
		}
		return Pose(Low);
	}();
	return Result;
}

// ---- the lookout
const FVector2D Perch[] = { { -375, -150 }, { -185, 150 } }; // two corners of its floor
constexpr double ShadeX[] = { -362, -228 }, ShadeY = 134, StepX = -262, StepHalf = 52, StepDeep = 32, RailHigh = 92;
constexpr double MastX = -205, MastY = -192, MastHigh = 1100, PineSize = 1.2;
const FVector2D PineSpot(-462, 112);
double LookoutTop()
{
	static const double Top = []
	{
		double High = -1e9;
		for (int32 I = 0; I <= 2; ++I) for (int32 J = 0; J <= 2; ++J) High = FMath::Max(High, Rise(ESite::Lookout, FMath::Lerp(Perch[0].X, Perch[1].X, I / 2.), FMath::Lerp(Perch[0].Y, Perch[1].Y, J / 2.)));
		return High + 30;
	}();
	return Top;
}
struct FSteps { int32 Count; double Rise; };
/** As many steps as the slope asks for, none of them higher than 29 cm. */
FSteps LookoutSteps()
{
	const double Top = LookoutTop();
	for (int32 N = 1; ; ++N)
	{
		const double Each = (Top - Rise(ESite::Lookout, StepX, Perch[1].Y + (N + .5) * StepDeep)) / (N + 1);
		if (Each <= 29 || N == 8) return { N, Each };
	}
}

// ---- loose things. The optional props where the pack is installed, stand-ins of the same size where it is not
enum class EThing : uint8 { Crate, Sack, Barrel, Bucket, Lantern, Count };
const TCHAR* const PropNames[] = { TEXT("WoodenCrate"), TEXT("SackTied"), TEXT("Barrle1"), TEXT("Bucket"), TEXT("LanternRound") };
static_assert(UE_ARRAY_COUNT(PropNames) == int32(EThing::Count));
/** Up is over the ground, or over the lookout's floor with bFloor. Tip leans it towards its own X. */
struct FLoose { ESite Site; EThing Thing; double X, Y, Up, Yaw, Tip, Size; bool bFloor; };
const FLoose Loose[] = {
	// under the awning
	{ ESite::Depot, EThing::Crate, -222, -652, -2, 8, 0, 1, false },
	{ ESite::Depot, EThing::Crate, -226, -566, -2, -11, 0, .96, false },
	{ ESite::Depot, EThing::Crate, -224, -612, 68, 31, 0, .78, false },
	{ ESite::Depot, EThing::Sack, -146, -668, -2, 40, 0, .92, false },
	{ ESite::Depot, EThing::Sack, -160, -606, -2, 130, 0, .78, false },
	{ ESite::Depot, EThing::Lantern, -224, -612, 125, 12, 0, .8, false },
	{ ESite::Depot, EThing::Bucket, -158, -372, -1, 70, 0, .8, false },
	// by the winch, the piers and the hauler's lean-to
	{ ESite::Depot, EThing::Barrel, -326, 214, -2, 0, 0, .9, false },
	{ ESite::Depot, EThing::Barrel, -352, 440, -2, 75, 0, .9, false },
	{ ESite::Depot, EThing::Crate, -62, 566, -2, -22, 0, .95, false },
	{ ESite::Depot, EThing::Crate, -64, 566, 67, 4, 0, .62, false },
	{ ESite::Depot, EThing::Sack, -50, 632, -2, 10, 0, .85, false },
	{ ESite::Depot, EThing::Bucket, -92, 322, -1, 200, 0, .8, false },
	// what the cart spilled. It rolled downhill and none of it stopped on the path
	{ ESite::Cart, EThing::Crate, -142, 226, 6, 24, 21, .9, false },
	{ ESite::Cart, EThing::Crate, -298, 196, -3, -14, 0, .95, false },
	{ ESite::Cart, EThing::Sack, -112, 284, -3, 60, 0, .85, false },
	{ ESite::Cart, EThing::Sack, -236, 232, 20, -35, 82, .9, false },
	{ ESite::Cart, EThing::Barrel, 230, 345, 33, 78, 90, .85, false },
	{ ESite::Cart, EThing::Barrel, -352, 318, -3, 0, 0, .85, false },
	{ ESite::Cart, EThing::Bucket, 124, 186, 14, 25, 78, .8, false },
	{ ESite::Cart, EThing::Lantern, -186, -178, 11, 50, 74, .8, false },
	// the lookout's floor, and a store below it
	{ ESite::Lookout, EThing::Crate, -328, -80, 0, 6, 0, .68, true },
	{ ESite::Lookout, EThing::Lantern, -330, -82, 49.6, -20, 0, .8, true },
	{ ESite::Lookout, EThing::Sack, -350, 126, 0, 15, 0, .6, true },
	{ ESite::Lookout, EThing::Bucket, -211, 22, 0, 0, 0, .68, true },
	{ ESite::Lookout, EThing::Barrel, -268, -226, -3, 0, 0, .85, false },
};
/** The middle of its base in the world, ready to scale a prop. */
FTransform LooseAt(const FLoose& L)
{
	const FTransform& Site = SiteAt(L.Site);
	const double Ground = L.bFloor ? LookoutTop() : Rise(L.Site, L.X, L.Y);
	const FQuat Turn = FQuat(FVector::UpVector, FMath::DegreesToRadians(L.Yaw)) * FQuat(FVector::RightVector, FMath::DegreesToRadians(L.Tip));
	return FTransform(Turn, FVector(L.X, L.Y, Ground + L.Up), FVector(L.Size)) * Site;
}

// ---- the road
struct FStep { FVector2D P, Way; double S; };
/** A route with its corners eased, in even steps. */
TArray<FStep> Paced(TConstArrayView<FVector2D> Corners, const double Pace)
{
	TArray<FVector2D> Line;
	Line.Add(Corners[0]);
	for (int32 K = 1; K + 1 < Corners.Num(); ++K)
	{
		const FVector2D Back = Corners[K - 1] - Corners[K], On = Corners[K + 1] - Corners[K];
		const double Cut = FMath::Min3(200., Back.Size() * .45, On.Size() * .45);
		const FVector2D A = Corners[K] + Back.GetSafeNormal() * Cut, B = Corners[K] + On.GetSafeNormal() * Cut;
		for (int32 I = 0; I <= 5; ++I) { const double T = I / 5.; Line.Add(A * FMath::Square(1 - T) + Corners[K] * (2 * T * (1 - T)) + B * FMath::Square(T)); }
	}
	Line.Add(Corners.Last());

	TArray<FStep> Out;
	double Run = 0, Next = 0;
	for (int32 K = 0; K + 1 < Line.Num(); ++K)
	{
		const FVector2D D = Line[K + 1] - Line[K];
		const double Long = D.Size();
		for (; Next <= Run + Long; Next += Pace) Out.Add({ Line[K] + D * ((Next - Run) / Long), D / Long, Next });
		Run += Long;
	}
	return Out;
}
/** The freight road, stopping short of the board in the depot's yard. */
const TArray<FStep>& FreightRoad()
{
	static const TArray<FStep> Steps = []
	{
		TArray<FStep> All = Paced(WestReach::Road, 45);
		All.RemoveAll([](const FStep& S) { return (S.P - WestReach::Depot).Size() < 235; });
		return All;
	}();
	return Steps;
}
/** Poles at the verge. They stand on the ground, upright, facing back along the road. */
const TArray<FTransform>& Wayposts()
{
	static const TArray<FTransform> Posts = []
	{
		TArray<FTransform> Out;
		const TArray<FStep>& Steps = FreightRoad();
		const double Marks[] = { 700, 2350, 3980, 5650 };
		for (int32 K = 0; K < UE_ARRAY_COUNT(Marks); ++K)
		{
			const int32 At = FMath::RoundToInt32(Marks[K] / 45);
			if (!Steps.IsValidIndex(At)) continue;
			const FStep& S = Steps[At];
			const FVector2D P = S.P + FVector2D(-S.Way.Y, S.Way.X) * (K & 1 ? 178 : -178);
			if (WestReach::NearGather(P, 60) || WestReach::BywayDistance(P) < 130) continue;
			Out.Add(FTransform(FRotator(0, FMath::RadiansToDegrees(FMath::Atan2(-S.Way.Y, -S.Way.X)), 0), WestReach::Feet(P)));
		}
		return Out;
	}();
	return Posts;
}

#include "WestReachArtCraft.inl"
#include "WestReachArtSites.inl"

// ---------------------------------------------------------------- what is solid

void AddBox(TArray<FReachSolid>& Out, const FTransform& Frame_, const FVector& Lo, const FVector& Hi, const bool bStep = true, const bool bCamera = true)
{
	FReachSolid& S = Out.AddDefaulted_GetRef();
	S.At = FTransform(Frame_.GetRotation(), Frame_.TransformPosition((Lo + Hi) * .5));
	S.Half = (Hi - Lo) * .5 * Frame_.GetScale3D();
	S.bStep = bStep;
	S.bCamera = bCamera;
}
/** A pole from 30 cm under Foot to Top above it. Its lower end is buried, so only the top is domed. */
void AddPole(TArray<FReachSolid>& Out, const FVector& Foot, const double Radius, const double Top)
{
	FReachSolid& S = Out.AddDefaulted_GetRef();
	S.Shape = EReachShape::Trunk;
	const double Low = -30 - Radius;
	S.At = FTransform(Foot + FVector(0, 0, (Low + Top) * .5));
	S.Half = FVector(Radius, Radius, (Top - Low) * .5);
	S.bStep = S.bCamera = false;
}
FVector Standing(const ESite Site, const double X, const double Y) { return SiteAt(Site).TransformPosition(FVector(X, Y, Rise(Site, X, Y))); }

// ---------------------------------------------------------------- into the world

void Dress(UPrimitiveComponent* C, const bool bShadow)
{
	C->SetMobility(EComponentMobility::Static);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->SetCanEverAffectNavigation(false);
	C->SetCastShadow(bShadow);
	if (!bShadow) C->SetAffectDistanceFieldLighting(false);
}

/** Borrowed meshes, gathered by path and drawn as instances. */
struct FBorrowed { float Cull; int32 Wind; bool bShadow; TArray<FTransform> At; };
using FPlanting = TMap<FString, FBorrowed>;
void Plant(FPlanting& Plants, const TCHAR* Path, const FTransform& At, const float Cull, const int32 Wind, const bool bShadow)
{
	FBorrowed& B = Plants.FindOrAdd(Path);
	B.Cull = Cull; B.Wind = Wind; B.bShadow = bShadow;
	B.At.Add(At);
}
#define WEST_REACH(Name) TEXT("/Game/Hunt/Reach/Meshes/" Name "." Name)
#define WEST_MEADOW(Name) TEXT("/Game/Hunt/Meadow/Meshes/" Name "." Name)

/** Wildflowers, one colour to a drift, round a place. They keep off the paths, the middle and whatever lies there. */
void Wildflowers(FPlanting& Plants, const ESite Site, const int32 Count, const double From, const double To, const int32 Seed, TFunctionRef<bool(double, double)> Taken)
{
	static const TCHAR* const Kinds[][2] = {
		{ WEST_MEADOW("SM_MeadowDaisyA"), WEST_MEADOW("SM_MeadowDaisyB") }, { WEST_MEADOW("SM_MeadowBellA"), WEST_MEADOW("SM_MeadowBellB") },
		{ WEST_MEADOW("SM_MeadowButter"), WEST_MEADOW("SM_MeadowSeedA") }, { WEST_MEADOW("SM_MeadowSeedB"), WEST_MEADOW("SM_MeadowSeedC") },
		{ WEST_MEADOW("SM_MeadowPoppyA"), WEST_MEADOW("SM_MeadowPoppyB") },
	};
	FRandomStream Dice(Seed);
	for (int32 K = 0; K < Count; ++K)
	{
		const double A = Dice.FRandRange(0.f, 360.f), R = FMath::Sqrt(FMath::Lerp(From * From, To * To, double(Dice.FRand())));
		const double Size = Dice.FRandRange(.8f, 1.25f), Tall = Dice.FRandRange(.62f, .98f), Turn = Dice.FRandRange(-70.f, 70.f), Stray = Dice.FRand();
		const double X = R * FMath::Cos(FMath::DegreesToRadians(A)), Y = R * FMath::Sin(FMath::DegreesToRadians(A));
		const FVector P = Standing(Site, X, Y);
		const FVector2D Flat(P);
		if (Taken(X, Y) || WestReach::BywayDistance(Flat) < 82 || WestReach::RoadDistance(Flat) < 130 || WestReach::NearGather(Flat)) continue;
		const double Drift = .5 + .27 * FMath::Sin(X * .0125 + Seed) + .23 * FMath::Sin(Y * .0155 + X * .005 + Seed * 2);
		if (Drift < .58 && Stray < .8) continue; // in patches, with grass between them
		const int32 Kind = FMath::Clamp(int32((Drift + (Stray > .86 ? .35 : 0)) * 5), 0, 4);
		Plant(Plants, Kinds[Kind][K & 1], FTransform(FRotator(0, 238 + Turn, 0), P - FVector(0, 0, 1.5), FVector(Size, Size, Tall)), 5600, 3000, false); // turned to the sun, like the meadow's
	}
}

void PlantDepot(FPlanting& Plants)
{
	const FTransform& Site = SiteAt(ESite::Depot);
	FRandomStream Dice(418);
	const auto Hang = [&](const TCHAR* Path, const FVector& P, const double Yaw, const FVector& Size) { Plant(Plants, Path, FTransform(FRotator(0, Yaw, 0), P, Size) * Site, 0, 2500, false); };
	// The ivy meshes lie in XZ and face -Y, so a yaw of 90 turns them to whoever arrives
	const double Front = DeckX + DeckWide / 2;
	for (const double Y : { 505., 665. }) Hang(WEST_REACH("SM_ReachIvyHang"), FVector(Front + 8, Y, DeckTop + 12), 90, FVector(.72, 1, Dice.FRandRange(.75f, 1.1f)));
	for (const double Y : { 300., 560. }) Hang(WEST_REACH("SM_ReachIvyHang"), FVector(DeckX - DeckWide / 2 - 8, Y, DeckTop + 12), -90, FVector(1, 1, 1.1));
	for (const double Y : { -560., -650. }) Hang(WEST_REACH("SM_ReachIvyHang"), FVector(DeckX - DeckWide / 2 - 8, Y, RampTop(Y)), -90, FVector(.8, 1, .9));
	Hang(WEST_REACH("SM_ReachIvyHang"), FVector(DeckX + 40, RampFoot - RampLong * FMath::Cos(FMath::DegreesToRadians(RampPitch)) - 6, RampTop(-690) + 14), 0, FVector(1, 1, .8)); // over the high end
	for (const double Y : PierRows) Hang(WEST_REACH("SM_ReachIvyWall"), FVector(DeckX + PierX + 4, Y + 8, Rise(ESite::Depot, DeckX, Y) - 10), 90, FVector(.34, .9, Y > 500 ? .68 : .46));
	Hang(WEST_REACH("SM_ReachIvyWall"), FVector(DeckX, PierRows[1] + PierY + 4, Rise(ESite::Depot, DeckX, PierRows[1]) - 10), 180, FVector(.34, .9, .74));
	Hang(WEST_REACH("SM_ReachIvyWall"), FVector(DeckX - 10, StumpY - PierY - 4, Rise(ESite::Depot, DeckX, StumpY) - 10), 0, FVector(.36, .9, .42));

	// A strip of meadow has taken the deck
	for (int32 K = 0; K < 64; ++K)
	{
		const double X = DeckX + Dice.FRandRange(-205.f, 190.f), Y = Dice.FRandRange(235.f, 750.f);
		if (FMath::Abs(Y - 330) < 105 && X > DeckX - 20) continue; // the derrick's crew keep their corner clear
		const TCHAR* const Kinds[] = { WEST_MEADOW("SM_MeadowSeedB"), WEST_MEADOW("SM_MeadowBladeA"), WEST_MEADOW("SM_MeadowBladeB"), WEST_MEADOW("SM_MeadowDaisyA") };
		Plant(Plants, Kinds[K % 4], FTransform(FRotator(0, Dice.FRandRange(0.f, 360.f), 0), FVector(X, Y, DeckTop - 2), FVector(1, 1, Dice.FRandRange(.7f, 1.1f))) * Site, 6400, 3000, false);
	}
	for (const FVector& B : { FVector(-690, 640, .62), FVector(-640, 480, .45), FVector(-330, 720, .5) })
		Plant(Plants, WEST_REACH("SM_ReachBush"), FTransform(FRotator(0, B.Y, 0), FVector(B.X, B.Y, DeckTop - 8), FVector(B.Z)) * Site, 0, 3000, true);
	for (const double Y : { -90., -235., -330., -470., -590. }) // and the cracks at the back of the fallen span
		Plant(Plants, WEST_REACH("SM_ReachFern"), FTransform(FRotator(0, Y, 0), FVector(-688 + 9 * FMath::Sin(Y), Y, RampTop(Y) - 3), FVector(.75)) * Site, 5600, 3000, false);
	// Brush and ferns where nobody walks: behind the piers, and along the foot of the slab
	for (const FVector& B : { FVector(-830, -180, .95), FVector(-845, 330, 1.1), FVector(-800, 560, .8), FVector(-665, -770, .85), FVector(-520, 855, .8) })
		Plant(Plants, WEST_REACH("SM_ReachBush"), FTransform(FRotator(0, B.Y * 3, 0), Standing(ESite::Depot, B.X, B.Y) - FVector(0, 0, 8), FVector(B.Z)), 11000, 3000, false);
	for (const FVector2D& P : { FVector2D(-420, 214), FVector2D(-590, 352), FVector2D(-418, 640), FVector2D(-610, 744), FVector2D(-420, -545), FVector2D(-588, -660), FVector2D(-246, -22), FVector2D(-250, -205), FVector2D(-255, -330), FVector2D(-262, 236), FVector2D(-700, 30), FVector2D(-768, -350) })
		Plant(Plants, WEST_REACH("SM_ReachFern"), FTransform(FRotator(0, P.X * 7, 0), Standing(ESite::Depot, P.X, P.Y) - FVector(0, 0, 2), FVector(.85)), 5600, 3000, false);
	Wildflowers(Plants, ESite::Depot, 130, 330, 1030, 71, [](const double X, const double Y)
	{
		return (X < -240 && X > -760) || (X > -330 && X < 130 && Y > 300) || (X > -280 && X < 90 && Y < -270 && Y > -740) || (X > 0 && FMath::Abs(Y) < 210);
	});
}

/** Paving the road crews never lifted, and stones that were its kerb. */
void PlantRoad(FPlanting& Plants)
{
	const TArray<FStep>& Steps = FreightRoad();
	FRandomStream Dice(2207);
	const auto Lie = [](const FVector2D& P, const double Yaw) // flat on the slope
	{
		const double E = 70;
		const FVector Up = FVector::CrossProduct(WestReach::Feet(P + FVector2D(E, 0)) - WestReach::Feet(P - FVector2D(E, 0)), WestReach::Feet(P + FVector2D(0, E)) - WestReach::Feet(P - FVector2D(0, E))).GetSafeNormal();
		return FRotationMatrix::MakeFromZX(Up, FRotator(0, Yaw, 0).Vector()).ToQuat();
	};
	double Next = 260;
	for (const FStep& S : Steps)
	{
		if (S.S < Next) continue;
		Next = S.S + Dice.FRandRange(330.f, 940.f);
		const FVector2D Side(-S.Way.Y, S.Way.X);
		const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(S.Way.Y, S.Way.X));
		const FVector2D P = S.P + Side * Dice.FRandRange(-38.f, 38.f);
		const double Size = Dice.FRandRange(.5f, .78f);
		Plant(Plants, WEST_REACH("SM_ReachPaver"), FTransform(Lie(P, Yaw), WestReach::Feet(P) + FVector(0, 0, 1.2), FVector(Size, Size, .9)), 9000, 0, false);
		const int32 Kerbs = Dice.RandRange(1, 3);
		const double Edge = Dice.FRand() < .5f ? -1 : 1;
		for (int32 K = 0; K < Kerbs; ++K)
		{
			const FVector2D Q = S.P + S.Way * (K * 74 + Dice.FRandRange(-9.f, 9.f)) + Side * (Edge * Dice.FRandRange(112.f, 126.f));
			if (WestReach::NearGather(Q) || (Q - WestReach::Depot).Size() < 330) continue;
			const FQuat Turn = Lie(Q, Yaw + Dice.FRandRange(-9.f, 9.f)) * FQuat(FVector::ForwardVector, FMath::DegreesToRadians(Dice.FRandRange(-14.f, 14.f)));
			Plant(Plants, WEST_REACH("SM_ReachBlock"), FTransform(Turn, WestReach::Feet(Q) + FVector(0, 0, Dice.FRandRange(-9.f, -3.f)), FVector(Dice.FRandRange(.42f, .6f), .3, .34)), 9000, 0, true);
		}
	}
}

/** Everything that is solid at the three sites. None of it needs a world, so the editor can write it out for import. */
struct FWorks
{
	FCraft Span{ SiteAt(ESite::Depot), 1101 }, Yard{ SiteAt(ESite::Depot), 1102 }, Wreck{ SiteAt(ESite::Cart), 1103 }, Watch{ SiteAt(ESite::Lookout), 1104 }, Verge{ FTransform(WestReach::Feet(FVector2D(-6600, -640))), 1105 };
	FWorks();
};

/** Name is the imported copy of the parts that never move. It is Nanite, which a mesh made here cannot be. */
void Show(ACalyxClearing* Clearing, const TCHAR* Name, const FCraft& Craft, UMaterialInterface* const (&Skins)[StuffCount], const float Cull, const int32 Wind)
{
	const EStuff Still[] = { Frame, Cloth, Stone, Hull }, Moving[] = { Sway, Ember, Earth };
	for (const bool bStill : { true, false })
	{
		UStaticMesh* Mesh = bStill && Name ? LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Hunt/Camp/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
		if (!Mesh) Mesh = Assemble(Clearing, Craft, bStill ? TConstArrayView<EStuff>(Still) : TConstArrayView<EStuff>(Moving), Skins);
		if (!Mesh) continue;
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Clearing);
		C->SetStaticMesh(Mesh);
		Dress(C, bStill); // what never moves keeps its shadows cached. The rest stirs, glows or lies flat, and casts none
		if (!bStill) C->SetWorldPositionOffsetDisableDistance(Wind);
		if (Cull > 0) C->SetCullDistance(Cull);
		C->SetupAttachment(Clearing->GetRootComponent());
		C->SetRelativeLocation(Craft.Origin());
		C->RegisterComponent();
	}
}

// The highway and its derrick can be seen from far down the road. The small work around them only matters close by.
FWorks::FWorks()
{
	MakeHighway(Span);
	MakeDerrick(Span);
	MakeHauler(Span);
	MakeShelter(Yard);
	MakeRoster(Yard);
	MakeCart(Wreck);
	MakeLookout(Watch);
	for (const double Side : { -56., 56. }) WheelLine(Verge, FreightRoad(), Side, Side > 0 ? 2.1 : .4, 260);
	{
		// Two gouges from the path to where the cart came to rest
		const FTransform& Site = SiteAt(ESite::Cart);
		const auto At = [&Site](const double X, const double Y) { return FVector2D(Site.TransformPosition(FVector(X, Y, 0))); };
		const FVector2D Slid[] = { At(38, -520), At(4, -380), At(-96, -250), At(-205, -150), At(-246, -40) };
		for (const double Side : { -48., 48. }) WheelLine(Verge, Paced(Slid, 40), Side, Side > 0 ? 1.2 : 1.45, 110);
	}
	const TArray<FTransform>& Posts = Wayposts();
	for (int32 K = 0; K < Posts.Num(); ++K) MakeWaypost(Verge, Posts[K], K);
}

#if WITH_EDITOR
FAutoConsoleCommand BakeCommand(TEXT("Calyx.BakeWest"), TEXT("Write the depot, cart and lookout to assets/camp/mesh for camp_import.py"), FConsoleCommandDelegate::CreateLambda([]
{
	const FWorks Works;
	const TPair<const TCHAR*, const FCraft*> All[] = { { TEXT("SM_WestSpan"), &Works.Span }, { TEXT("SM_WestYard"), &Works.Yard }, { TEXT("SM_WestWreck"), &Works.Wreck }, { TEXT("SM_WestWatch"), &Works.Watch }, { TEXT("SM_WestVerge"), &Works.Verge } };
	for (const TPair<const TCHAR*, const FCraft*>& One : All) ReachBake::Write<FCraft, EStuff>(TEXT("camp"), One.Key, *One.Value, { { Frame, "frame" }, { Cloth, "cloth" }, { Stone, "stone" }, { Hull, "hull" } });
}));
#endif
}

void WestReachArt::AppendSolids(TArray<FReachSolid>& Out)
{
	using namespace WestReachSites;
	// ---- the depot
	const FTransform& Yard = SiteAt(ESite::Depot);
	const double Under = DeckTop - DeckThick - Girder;
	for (const double Y : PierRows)
	{
		AddBox(Out, Yard, FVector(DeckX - PierX, Y - PierY, Rise(ESite::Depot, DeckX, Y) - 60), FVector(DeckX + PierX, Y + PierY, Under - 60), false);
		AddBox(Out, Yard, FVector(DeckX - 220, Y - PierY - 6, Under - 72), FVector(DeckX + 220, Y + PierY + 6, Under), false);
	}
	AddBox(Out, Yard, FVector(DeckX - DeckWide / 2, DeckY - DeckLong / 2 + 50, Under + 14), FVector(DeckX + DeckWide / 2, DeckY + DeckLong / 2 - 30, DeckTop));
	AddBox(Out, Yard, FVector(DeckX - PierX, StumpY - PierY, Rise(ESite::Depot, DeckX, StumpY) - 60), FVector(DeckX + PierX, StumpY + PierY, RampTop(StumpY) - 110), false);
	const FTransform Ramp = RampFrame();
	AddBox(Out, Ramp, FVector(-DeckWide / 2, -RampLong / 2 + 26, -DeckThick - 26), FVector(DeckWide / 2, RampLong / 2 + 6, 0)); // its surface is smooth, so feet and paths can use it
	AddBox(Out, Ramp, FVector(-DeckWide / 2 + 4, -RampLong / 2 + 90, -4), FVector(-DeckWide / 2 + 40, RampLong / 2 - 130, 80), false);
	AddBox(Out, Ramp, FVector(DeckWide / 2 - 40, -RampLong / 2 + 90, -4), FVector(DeckWide / 2 - 4, -RampLong / 2 + 390, 80), false);
	for (const FShard& S : Shards) AddBox(Out, ShardAt(S), -S.Half, S.Half);
	AddBox(Out, HaulerFrame(), FVector(-HaulerX - 3, -HaulerY - 3, -30), FVector(HaulerX + 3, HaulerY + 3, HaulerTop + 7), false);
	AddBox(Out, HaulerFrame(), FVector(HaulerX, -34, -30), FVector(HaulerX + 58, 58, 16)); // its step
	for (const double Y : { -HaulerY + 4, -42. })
	{
		const FVector P = HaulerFrame().TransformPosition(FVector(HaulerX + 122, Y, 0));
		AddPole(Out, WestReach::Feet(FVector2D(P)), 5, 185);
	}
	const FTransform Winch(Yard.GetRotation(), Standing(ESite::Depot, WinchX, WinchY));
	AddBox(Out, Winch, FVector(-58, -46, -30), FVector(58, 46, 108), false);
	for (const double Y : AwningY) AddPole(Out, Standing(ESite::Depot, AwningX, Y), 6, 230);
	AddBox(Out, FTransform(FQuat(FVector::UpVector, FMath::DegreesToRadians(4.)) * Yard.GetRotation(), Standing(ESite::Depot, CotX, CotY)), FVector(-32, -92, -20), FVector(32, 92, 46));
	AddBox(Out, FTransform(Yard.GetRotation(), Standing(ESite::Depot, FireX, FireY)), FVector(-32, -32, -20), FVector(32, 32, 20), false, false);
	AddBox(Out, FTransform(FQuat(FVector::UpVector, FMath::DegreesToRadians(BenchYaw)) * Yard.GetRotation(), Standing(ESite::Depot, BenchX, BenchY)), FVector(-67, -16, -20), FVector(67, 16, 37), true, false);
	AddBox(Out, FTransform(Yard.GetRotation(), Standing(ESite::Depot, -408, 300)), FVector(-26, -62, -20), FVector(56, 92, 96), false);
	for (const double Y : RosterPosts) AddPole(Out, Standing(ESite::Depot, RosterX, Y), 6, 186);

	// ---- the lost cart
	AddBox(Out, CartFrame(), FVector(-132, -53, 54), FVector(8, 53, 150), false);
	AddBox(Out, CartFrame(), FVector(8, -53, 40), FVector(114, 53, 79), false);

	// ---- the lookout
	const FTransform& Post = SiteAt(ESite::Lookout);
	const double Top = LookoutTop();
	double Low = 1e9;
	for (const double X : { Perch[0].X, Perch[1].X }) for (const double Y : { Perch[0].Y, Perch[1].Y }) Low = FMath::Min(Low, Rise(ESite::Lookout, X, Y));
	AddBox(Out, Post, FVector(Perch[0], Low - 30), FVector(Perch[1], Top));
	const FSteps Steps = LookoutSteps();
	for (int32 K = 1; K <= Steps.Count; ++K)
	{
		const double Y = Perch[1].Y + (K - 1) * StepDeep;
		AddBox(Out, Post, FVector(StepX - StepHalf, Y - 2, FMath::Min(Low, Rise(ESite::Lookout, StepX, Y)) - 40), FVector(StepX + StepHalf, Y + StepDeep, Top - K * Steps.Rise));
	}
	AddBox(Out, Post, FVector(Perch[1].X - 9, Perch[0].Y, Top - 4), FVector(Perch[1].X - 1, Perch[1].Y, Top + RailHigh), false, false);
	AddBox(Out, Post, FVector(Perch[0].X, Perch[0].Y + 1, Top - 4), FVector(Perch[1].X, Perch[0].Y + 9, Top + RailHigh), false, false);
	for (const double X : ShadeX) for (const double Y : { -ShadeY, ShadeY }) AddPole(Out, Post.TransformPosition(FVector(X, Y, Top)), 5, 228);
	AddPole(Out, Standing(ESite::Lookout, MastX, MastY), 16, 700);
	AddPole(Out, Standing(ESite::Lookout, PineSpot.X, PineSpot.Y), 36 * PineSize, 700);

	// ---- loose things big enough to walk into, and the poles along the road
	for (const FLoose& L : Loose)
	{
		const FTransform At = LooseAt(L);
		if (L.Thing == EThing::Crate) AddBox(Out, At, FVector(-36, -36, 0), FVector(36, 36, 73), true, false);
		else if (L.Thing == EThing::Sack) AddBox(Out, At, FVector(-25, -25, 0), FVector(25, 25, 66), false, false);
		else if (L.Thing == EThing::Barrel) AddBox(Out, At, FVector(-34, -34, 0), FVector(34, 34, 99), true, false);
	}
	for (const FTransform& P : Wayposts()) AddPole(Out, P.GetLocation(), 6, 214);
}

void WestReachArt::Build(ACalyxClearing* Clearing)
{
	using namespace WestReachSites;
	USceneComponent* Root = Clearing ? Clearing->GetRootComponent() : nullptr;
	if (!Root || !Clearing->GetWorld() || Clearing->IsNetMode(NM_DedicatedServer) || FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))) return;
	const double Began = FPlatformTime::Seconds();
	int32 Missing = 0;
	UMaterialInterface* Skins[StuffCount] = {};
	for (int32 S = 0; S < StuffCount; ++S)
	{
		Skins[S] = LoadObject<UMaterialInterface>(nullptr, Materials[S], nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Skins[S]) ++Missing;
	}
	if (Skins[Ember])
	{
		UMaterialInstanceDynamic* Fire = UMaterialInstanceDynamic::Create(Skins[Ember], Clearing);
		Fire->SetScalarParameterValue(TEXT("Glow"), 2.2f);
		Skins[Ember] = Fire;
	}

	FWorks Works;
	FCraft &Span = Works.Span, &Yard = Works.Yard, &Wreck = Works.Wreck, &Watch = Works.Watch, &Verge = Works.Verge;
	FCraft Spare(SiteAt(ESite::Depot), 1106); // stands in for props that are not installed
	// The optional props come as instances. Anything missing is made on the spot instead.
	FPlanting Plants;
	UStaticMesh* Props[int32(EThing::Count)];
	TArray<FTransform> Given[int32(EThing::Count)];
	for (int32 K = 0; K < int32(EThing::Count); ++K) Props[K] = WestReachArt::Prop(PropNames[K]);
	for (const FLoose& L : Loose)
	{
		const int32 Kind = int32(L.Thing);
		const FTransform At = LooseAt(L);
		if (Props[Kind]) { Given[Kind].Add(At); continue; }
		Spare.Use(At);
		MakeThing(Spare, L.Thing);
	}
	const auto Instances = [&](UStaticMesh* Mesh, const TArray<FTransform>& At, const float Cull, const int32 Wind, const bool bShadow)
	{
		UHierarchicalInstancedStaticMeshComponent* C = NewObject<UHierarchicalInstancedStaticMeshComponent>(Clearing);
		C->SetStaticMesh(Mesh);
		Dress(C, bShadow);
		if (Cull > 0) C->SetCullDistances(int32(Cull * .7f), int32(Cull));
		if (Wind > 0) C->SetWorldPositionOffsetDisableDistance(Wind);
		C->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Rigid;
		C->SetupAttachment(Root);
		C->RegisterComponent();
		C->AddInstances(At, false);
	};
	const float Seen[] = { 9000, 9000, 9000, 4500, 4500 };
	for (int32 K = 0; K < int32(EThing::Count); ++K) if (Props[K] && Given[K].Num()) Instances(Props[K], Given[K], Seen[K], 0, true);

	Show(Clearing, TEXT("SM_WestSpan"), Span, Skins, 0, 12000);
	Show(Clearing, TEXT("SM_WestYard"), Yard, Skins, 9000, 4000);
	Show(Clearing, TEXT("SM_WestWreck"), Wreck, Skins, 11000, 4000);
	Show(Clearing, TEXT("SM_WestWatch"), Watch, Skins, 0, 12000);
	Show(Clearing, TEXT("SM_WestVerge"), Verge, Skins, 0, 4000);
	Show(Clearing, nullptr, Spare, Skins, 9000, 4000);

	PlantDepot(Plants);
	PlantRoad(Plants);
	Wildflowers(Plants, ESite::Cart, 240, 118, 585, 23, [](const double X, const double Y) { return X < -118 && X > -430 && FMath::Abs(Y) < 92; });
	Wildflowers(Plants, ESite::Lookout, 90, 175, 475, 52, [](const double X, const double Y) { return X < -165 && X > -395 && Y > -215 && Y < 270; });
	Plant(Plants, WEST_REACH("SM_ReachPineA"), FTransform(FRotator(0, 205, 0), Standing(ESite::Lookout, PineSpot.X, PineSpot.Y) - FVector(0, 0, 15), FVector(PineSize)), 0, 4500, true);
	for (const TPair<FString, FBorrowed>& Pair : Plants)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Pair.Key, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh) { ++Missing; continue; }
		Instances(Mesh, Pair.Value.At, Pair.Value.Cull, Pair.Value.Wind, Pair.Value.bShadow);
	}

	// The lantern under the awning, on the sun's scale like the camp's. It never changes and casts nothing
	UPointLightComponent* Light = NewObject<UPointLightComponent>(Clearing, TEXT("WestDepotLight"));
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetupAttachment(Root);
	Light->SetRelativeLocation(SiteAt(ESite::Depot).TransformPosition(FVector(-205, -600, Rise(ESite::Depot, -205, -600) + 158)));
	Light->SetUseInverseSquaredFalloff(false);
	Light->SetLightFalloffExponent(2.2f);
	Light->SetIntensity(1.3f);
	Light->SetLightColor(FLinearColor(1.f, .55f, .24f));
	Light->SetAttenuationRadius(330.f);
	Light->SetSourceRadius(12.f);
	Light->SetSpecularScale(.35f);
	Light->SetVolumetricScatteringIntensity(0.f);
	Light->SetCastShadows(false);
	Light->SetAffectGlobalIllumination(false);
	Light->SetMaxDrawDistance(3800.f);
	Light->SetMaxDistanceFadeRange(900.f);
	Light->RegisterComponent();

	const int32 Triangles = Span.Triangles() + Yard.Triangles() + Wreck.Triangles() + Watch.Triangles() + Verge.Triangles();
	UE_LOG(LogCalyx, Display, TEXT("Western Reach: %d triangles made in %.0f ms, %d kinds of borrowed mesh"), Triangles, (FPlatformTime::Seconds() - Began) * 1000, Plants.Num());
	if (Missing) UE_LOG(LogCalyx, Warning, TEXT("Western Reach: %d borrowed assets missing. Run workshop_import.py, relay_import.py, reach_import.py and meadow_import.py in the editor."), Missing);
}

#undef WEST_REACH
#undef WEST_MEADOW
