// Sunleaf and salvage along the Sunreach road: where they are, who can reach them, and what they look like.
// Shapes are made here once, in the way of SunreachProps.cpp, and wear materials the Reach, the workshop and the relay already have.
#include "SunreachGather.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxProfileComponent.h"
#include "CalyxWorld.h"
#include "ReachTraversal.h"
#include "WestReach.h"
#include "SunreachCamp.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/HitResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "StaticMeshAttributes.h"
#include "TimerManager.h"

namespace SunreachField // named, since a unity build shares short names between files
{
// ---------------------------------------------------------------- places

/** Yaw is where the plate of a heap or the heads of a plant face. The sun stands at 238. */
using FPlace = WestReach::FFind;
/** The id is the row plus one. Append only. Clear of the solids, the cart's road and its walker, and the other places that use F. */
const FPlace LocalSpots[] = {
	{ true, 690, -2060, 232, 1.00 },   //  1 beside the arrival ground, east of the broken gate
	{ false, 815, -2465, 156, 1.00 },  //  2 between the cookfire and the forge yard
	{ true, -80, -2260, 250, 1.08 },   //  3 on the way to the stash and the Lodge board
	{ false, 1420, -620, 151, 0.95 },  //  4 inside the low wall, east of the hunting ground
	{ true, 1230, -1180, 226, 1.05 },  //  5 short of the red pennant
	{ false, 1700, -1450, 140, 1.05 }, //  6 near the meadow beacon, in from the cart's road
	{ true, 2480, 420, 244, 1.10 },    //  7 at the head of the ford
	{ false, 2600, -500, 115, 1.00 },  //  8 on the near bank at the creek bend
	{ true, 1250, 1050, 236, 1.00 },   //  9 the south meadow
	{ false, -1350, 350, -41, 0.95 },  // 10 beside the trailhead
};

const TArray<FPlace> Places = []
{
	TArray<FPlace> All;
	All.Append(LocalSpots, UE_ARRAY_COUNT(LocalSpots));
	All.Append(WestReach::Finds, UE_ARRAY_COUNT(WestReach::Finds));
	return All;
}();

constexpr double Reach = 165;     // across the ground
constexpr double Late = 45;       // what the server allows for somebody who moved while the key press travelled
constexpr double Step = 130;      // higher or lower than this is another level
constexpr double Eyes = 60;       // above the middle of a Seeker
constexpr double Middle = 60;     // where to look for a spot, above its ground
constexpr double Shoulder = 28;   // leaning this far to either side sees past a pole
constexpr double ForgeReach = 300, ForgeStep = 110; // the yard from the stair's foot to the hearth. The terrace beside it stands 150 higher

double FeetOf(const ACalyxCharacter& Player)
{
	return Player.GetActorLocation().Z - Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
}

bool IsClose(const ACalyxCharacter& Player, const FVector& Place, const double Far, const double Level)
{
	return FVector::DistSquared2D(Player.GetActorLocation(), Place) <= FMath::Square(Far) && FMath::Abs(FeetOf(Player) - Place.Z) <= Level;
}

/** Only the world's own solids get in the way. One clear line out of three is enough. */
bool InSight(const ACalyxCharacter& Player, const FVector& Place)
{
	const UWorld* World = Player.GetWorld();
	if (!World) return false;
	const FVector From = Player.GetActorLocation() + FVector(0, 0, Eyes), To = Place + FVector(0, 0, Middle);
	const FVector Along = (To - From).GetSafeNormal2D(), Side(-Along.Y * Shoulder, Along.X * Shoulder, 0);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SunreachGatherSight), false);
	Params.AddIgnoredActor(&Player);
	for (const double Lean : { 0., 1., -1. })
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByObjectType(Hit, From + Side * Lean, To, FCollisionObjectQueryParams(ECC_WorldStatic), Params)) return true;
	}
	return false;
}

// ---------------------------------------------------------------- what they are made of

enum EStuff : int32 { Plant, Frame, Bronze, Casing, StuffCount };
const TCHAR* const Materials[] = {
	TEXT("/Game/Hunt/Reach/Materials/M_ReachPlant.M_ReachPlant"),          // vertex alpha is how far it sways
	TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopFrame.M_WorkshopFrame"),
	TEXT("/Game/Hunt/Relay/Materials/M_RelayBronze.M_RelayBronze"),        // these two weather by themselves. U is how damp, V which patch of wear
	TEXT("/Game/Hunt/Relay/Materials/M_RelayCasing.M_RelayCasing"),
};
static_assert(UE_ARRAY_COUNT(Materials) == StuffCount);

/** One row of the workshop's texture sheet, as in SunreachCamp.cpp. U runs along the grain and repeats every Span cm. The others need no rows. */
struct FBand { EStuff Stuff; double Lo, Hi, Span; };
const FBand Rope = { Frame, .411, .464, 34 }, Copper = { Frame, .661, .729, 110 }, Iron = { Frame, .739, .777, 80 },
	Green = { Plant, 0, 1, 100 }, Brass = { Bronze, 0, 1, 100 }, Shell = { Casing, 0, 1, 100 };

using FTint = FLinearColor;
const FTint White(.98f, .98f, .98f), Dull(.70f, .68f, .66f);
// Sunleaf. Nothing else in the meadow is this broad and this gold
const FTint Gold(.92f, .55f, .035f), Amber(.70f, .24f, .015f), Seed(.24f, .075f, .012f), Lime(.34f, .36f, .05f), Leaf(.105f, .19f, .035f), Deep(.035f, .070f, .016f), Cut(.56f, .60f, .27f);
// Salvage. Only the piece worth taking is bright
const FTint Bright(.66f, .33f, .095f), Shade(.26f, .125f, .045f), Pale(.50f, .43f, .31f), Earth(.105f, .075f, .042f);

struct FPoint
{
	FVector P = FVector::ZeroVector;
	FVector Out = FVector::UpVector;  // roughly away from the surface. Decides which way it faces
	FVector2D UV = FVector2D::ZeroVector;
	FTint C = White;
	FVector N = FVector::ZeroVector;  // zero: worked out from the neighbours
};

/** How far the wind moves a plant at this height. One rule for stalks and heads, so the two halves of a stalk stay joined. */
float Wind(const double Z) { return float(.55 * FMath::Pow(FMath::Clamp(Z / 130., 0., 1.2), 1.4)); }

class FCraft
{
public:
	struct FVertex { FVector3f P, N, T; float Side; FVector2f UV; FTint C; };
	struct FSection { TArray<FVertex> V; TArray<int32> I; };
	FSection Sections[StuffCount];
	FTransform Into = FTransform::Identity; // where the next shapes go
	double Damp = .25, Dice = .37;

	double Next() { Dice = FMath::Frac(Dice + .618034); return Dice; }

	/** A sheet of NU by NV cells. bLoop joins the last column to the first. */
	void Grid(const EStuff Stuff, const int32 NU, const int32 NV, const bool bLoop, TFunctionRef<FPoint(int32, int32)> Make)
	{
		const int32 Wide = NU + 1, Num = Wide * (NV + 1);
		TArray<FPoint> Q;
		TArray<FVector> Sum;
		Q.Reserve(Num);
		Sum.Init(FVector::ZeroVector, Num);
		for (int32 J = 0; J <= NV; ++J)
			for (int32 I = 0; I <= NU; ++I)
			{
				FPoint Made = Make(I, J);
				if (Stuff == Plant) Made.C.A = Wind(Into.TransformPosition(Made.P).Z);
				Made.P = Into.TransformPosition(Made.P);
				Made.Out = Into.TransformVectorNoScale(Made.Out);
				if (!Made.N.IsZero()) Made.N = Into.TransformVectorNoScale(Made.N);
				Q.Add(Made);
			}
		double Facing = 0;
		for (int32 J = 0; J < NV; ++J)
			for (int32 I = 0; I < NU; ++I)
			{
				const int32 A = J * Wide + I, B = A + 1, D = A + Wide, C = D + 1;
				const FVector Face = FVector::CrossProduct(Q[C].P - Q[A].P, Q[D].P - Q[B].P);
				Facing += Face | (Q[A].Out + Q[B].Out + Q[C].Out + Q[D].Out);
				for (const int32 K : { A, B, C, D }) Sum[K] += Face;
			}
		if (bLoop)
			for (int32 J = 0; J <= NV; ++J)
			{
				const FVector Both = Sum[J * Wide] + Sum[J * Wide + NU];
				Sum[J * Wide] = Sum[J * Wide + NU] = Both;
			}
		const double Flip = Facing < 0 ? -1 : 1;
		const bool bWeathers = Stuff == Bronze || Stuff == Casing;
		const FVector2f Age{float(Damp), float(Next())};

		FSection& S = Sections[Stuff];
		const int32 First = S.V.Num();
		for (int32 J = 0; J <= NV; ++J)
			for (int32 I = 0; I <= NU; ++I)
			{
				const int32 K = J * Wide + I;
				const FPoint& Here = Q[K];
				const FVector N = (Here.N.IsZero() ? Sum[K] * Flip : Here.N).GetSafeNormal(UE_SMALL_NUMBER, Here.Out.GetSafeNormal());
				const FPoint &L = Q[K - (I > 0 ? 1 : 0)], &R = Q[K + (I < NU ? 1 : 0)], &U = Q[K - (J > 0 ? Wide : 0)], &D = Q[K + (J < NV ? Wide : 0)];
				const FVector Pi = R.P - L.P, Pj = D.P - U.P;
				const FVector2D Ui = R.UV - L.UV, Uj = D.UV - U.UV;
				const double Det = Ui.X * Uj.Y - Ui.Y * Uj.X;
				FVector T = FVector::ZeroVector, B = FVector::ZeroVector;
				if (FMath::Abs(Det) > 1e-9)
				{
					T = (Pi * Uj.Y - Pj * Ui.Y) / Det;
					B = (Pj * Ui.X - Pi * Uj.X) / Det;
				}
				T = (T - N * (N | T)).GetSafeNormal();
				if (T.IsZero()) { FVector Unused; N.FindBestAxisVectors(T, Unused); }
				S.V.Add({ FVector3f(Here.P), FVector3f(N), FVector3f(T), (FVector::CrossProduct(N, T) | B) < 0 ? -1.f : 1.f, bWeathers ? Age : FVector2f(Here.UV), Here.C });
			}
		const auto Triangle = [&](const int32 A, const int32 B, const int32 C)
		{
			if (FVector::CrossProduct(Q[B].P - Q[A].P, Q[C].P - Q[A].P).SizeSquared() < 1e-6) return; // points and tips
			S.I.Append({ First + A, First + (Flip > 0 ? C : B), First + (Flip > 0 ? B : C) }); // Unreal's front faces wind the other way round
		};
		for (int32 J = 0; J < NV; ++J)
			for (int32 I = 0; I < NU; ++I)
			{
				const int32 A = J * Wide + I, B = A + 1, D = A + Wide, C = D + 1;
				Triangle(A, B, C);
				Triangle(A, C, D);
			}
	}

	/** A round bar along a path. The last radius holds for the rest of the way. End is the colour of its caps. */
	void Tube(const FBand& Band, const TArray<FVector>& Path, const TArray<double>& Radii, const int32 Sides, const FTint& Tint, const FTint& End)
	{
		const int32 Last = Path.Num() - 1;
		TArray<FVector> Along, Side;
		TArray<double> Length;
		double Run = 0;
		for (int32 K = 0; K <= Last; ++K)
		{
			const FVector D = (Path[FMath::Min(K + 1, Last)] - Path[FMath::Max(K - 1, 0)]).GetSafeNormal();
			FVector X = K ? Side[K - 1] : FMath::Abs(D.Z) < .9 ? FVector::UpVector : FVector::ForwardVector;
			X = (X - D * (D | X)).GetSafeNormal();
			if (K) Run += (Path[K] - Path[K - 1]).Size();
			Along.Add(D); Side.Add(X); Length.Add(Run);
		}
		const auto Radius = [&Radii](const int32 K) { return Radii[FMath::Min(K, Radii.Num() - 1)]; };
		const auto Spoke = [&](const int32 I, const int32 K)
		{
			const double A = UE_TWO_PI * (I % Sides) / Sides;
			return Side[K] * FMath::Cos(A) + FVector::CrossProduct(Along[K], Side[K]) * FMath::Sin(A);
		};
		const double U0 = Next(), Room = Band.Hi - Band.Lo, Take = FMath::Min(UE_TWO_PI * Radius(0) / Band.Span, Room), V0 = Band.Lo + (Room - Take) * Next();
		Grid(Band.Stuff, Sides, Last, true, [&](const int32 I, const int32 K)
		{
			FPoint Made;
			Made.N = Made.Out = Spoke(I, K);
			Made.P = Path[K] + Made.N * Radius(K);
			Made.UV = FVector2D(U0 + Length[K] / Band.Span, V0 + Take * I / Sides);
			Made.C = Tint;
			return Made;
		});
		for (const int32 K : { 0, Last })
		{
			if (Radius(K) < .5) continue;
			const FVector Out = Along[K] * (K ? 1. : -1.);
			const double Fit = FMath::Min(1. / Band.Span, Room * .48 / Radius(K));
			Grid(Band.Stuff, Sides, 1, true, [&](const int32 I, const int32 J)
			{
				const double A = UE_TWO_PI * (I % Sides) / Sides, R = J * Radius(K);
				FPoint Made;
				Made.N = Made.Out = Out;
				Made.P = Path[K] + Spoke(I, K) * R;
				Made.UV = FVector2D(U0 + FMath::Cos(A) * R * Fit, (Band.Lo + Band.Hi) * .5 + FMath::Sin(A) * R * Fit);
				Made.C = End;
				return Made;
			});
		}
	}
	void Tube(const FBand& Band, const TArray<FVector>& Path, const TArray<double>& Radii, const int32 Sides, const FTint& Tint) { Tube(Band, Path, Radii, Sides, Tint, Tint); }

	/** One pointed leaf, folded along its middle. It rises by Lift and falls by Droop on the way out. */
	void Blade(const FVector& Root, const FVector& Along, const FVector& Up, const double Long, const double Half, const double Lift, const double Droop, const FTint& From, const FTint& To)
	{
		constexpr int32 Rows = 5;
		const FVector Across = FVector::CrossProduct(Up, Along).GetSafeNormal();
		Grid(Plant, 2, Rows, false, [&](const int32 I, const int32 J)
		{
			const double T = double(J) / Rows, S = I - 1, W = J == Rows ? 0. : Half * FMath::Sin(UE_PI * FMath::Pow(.07 + .93 * T, .85));
			FPoint Made;
			Made.P = Root + Along * (Long * T) + Up * (Lift * T - Droop * T * T + FMath::Abs(S) * W * .30) + Across * (S * W);
			Made.Out = Up;
			Made.N = Up + Across * (S * -.28);
			Made.C = FMath::Lerp(From, To, float(T));
			if (I == 1) Made.C = Made.C * .78f; // the vein
			return Made;
		});
	}
};

// ---------------------------------------------------------------- Sunleaf: three stalks, each carrying a broad gold sunburst well above the grass

struct FStalk { double X, Y, LeanX, LeanY, High, Face, Burst; };
const FStalk Stalks[] = {
	{ -3, 2, 7, -5, 130, -12, 23 },
	{ 6, -9, 15, -23, 103, -48, 20 },
	{ 4, 10, 17, 22, 84, 40, 18 },
};
constexpr double CutAt = .33; // how far up a stalk is cut

FVector OnStalk(const FStalk& S, const double T) { return FVector(S.X + S.LeanX * T * T, S.Y + S.LeanY * T * T, S.High * T - 3 * (1 - T)); }
double Thick(const double T) { return 1.9 - .9 * T; }

void Stalk(FCraft& M, const FStalk& S, const double From, const double To, const int32 Rows, const FTint& End)
{
	TArray<FVector> Path;
	TArray<double> Radii;
	for (int32 K = 0; K <= Rows; ++K)
	{
		const double T = FMath::Lerp(From, To, double(K) / Rows);
		Path.Add(OnStalk(S, T));
		Radii.Add(Thick(T));
	}
	M.Tube(Green, Path, Radii, 6, From > 0 ? Lime : Leaf, End);
}

/** What stays: a rosette of broad leaves and three cut stalks. */
void MakeRosette(FCraft& M)
{
	for (const FStalk& S : Stalks) Stalk(M, S, 0, CutAt, 3, Cut);
	for (int32 I = 0; I < 11; ++I)
	{
		const double A = I * 2.39996 + .3, Long = 31 + 9 * M.Next(), Lift = I % 3 == 0 ? 27 : 15;
		const FVector Way(FMath::Cos(A), FMath::Sin(A), 0);
		M.Blade(Way * 3 + FVector(2, 0, 1), Way, FVector::UpVector, Long, 6.4, Lift, Lift * .85, Deep, I % 2 ? Leaf : Lime);
	}
}

/** What is picked. */
void MakeBursts(FCraft& M)
{
	for (const FStalk& S : Stalks)
	{
		Stalk(M, S, CutAt, 1, 5, Lime);
		for (int32 I = 0; I < 6; ++I) // leaves climbing the stalk, turning gold
		{
			const double A = I * 2.39996 + S.Face, T = .44 + .075 * I;
			const FVector Way(FMath::Cos(A), FMath::Sin(A), 0);
			M.Blade(OnStalk(S, T), Way, FVector::UpVector, 17 - I, 3.5, 10, 7, Leaf, I < 2 ? Lime : Gold);
		}
		const FVector Head = OnStalk(S, 1), Face = FRotator(46, S.Face, 0).Vector();
		FVector U, V;
		Face.FindBestAxisVectors(U, V);
		const auto Ray = [&](const double A) { return U * FMath::Cos(A) + V * FMath::Sin(A); };
		for (int32 I = 0; I < 11; ++I)
		{
			const FVector Way = Ray(UE_TWO_PI * I / 11);
			M.Blade(Head + Way * 1.5, Way, Face, S.Burst * (I % 2 ? 1. : .88), S.Burst * .245, 4, 6, Amber, Gold);
		}
		for (int32 I = 0; I < 7; ++I)
		{
			const FVector Way = Ray(UE_TWO_PI * I / 7 + .2);
			M.Blade(Head + Way + Face * .8, Way, Face, S.Burst * .56, S.Burst * .155, 8, 2, Amber, Gold);
		}
		M.Tube(Green, { Head - Face * 1.5, Head + Face * 2, Head + Face * 4 }, { 2.4, 3.9, 2.2 }, 8, Seed);
	}
}

// ---------------------------------------------------------------- salvage: a half-buried wreck, and the one bright plate that is worth carrying home

/** Trodden earth that the metal stands in. Its rim goes under the ground. */
void MakeMound(FCraft& M)
{
	M.Damp = .55;
	M.Grid(Casing, 20, 4, true, [](const int32 I, const int32 J)
	{
		const double A = UE_TWO_PI * (I % 20) / 20, T = J / 4., R = 68 * T * (1 + .10 * FMath::Sin(3 * A + .8) + .05 * FMath::Sin(7 * A));
		FPoint Made;
		Made.P = FVector(R * FMath::Cos(A), R * FMath::Sin(A), 15 * (1 - T * T) - 11 * T * T * T + 2 * T * (1 - T) * 4 * FMath::Sin(5 * A));
		Made.C = Earth;
		return Made;
	});
	M.Damp = .25;
}

/** Goes straight up and then curls over towards +X. */
void MakeRib(FCraft& M, const FVector& Foot, const double High, const double Over, const double Radius)
{
	TArray<FVector> Path;
	TArray<double> Radii;
	for (int32 K = 0; K <= 9; ++K)
	{
		const double A = FMath::DegreesToRadians(108. * K / 9);
		Path.Add(Foot + FVector(Over * (1 - FMath::Cos(A)), 0, High * FMath::Sin(A)));
		Radii.Add(FMath::Lerp(Radius, Radius * .42, K / 9.));
	}
	M.Tube(Shell, Path, Radii, 8, Pale, Shade);
	M.Tube(Iron, { Path[2], Path[3] }, { Radius * 1.25, Radius * 1.18 }, 8, Dull); // the joint
}

/** The bracket a plate hangs from. Bare once the plate is gone. */
void MakeBracket(FCraft& M)
{
	for (const double S : { -1., 1. })
	{
		M.Tube(Iron, { FVector(-34, S * 15, -6), FVector(-22, S * 16, 34), FVector(-3, S * 17, 52) }, { 2.4, 2.1, 1.9 }, 6, Dull);
		M.Tube(Copper, { FVector(-4, S * 17, 52), FVector(1, S * 17, 52) }, { 3.4, 2.8 }, 8, White);
	}
	M.Tube(Iron, { FVector(-22, -19, 34), FVector(-22, 19, 34) }, { 1.8 }, 6, Dull);
}

/** A curved scute standing on its lower edge, leaning back, its outside towards +X. */
void MakePlate(FCraft& M)
{
	const auto On = [](const double U, const double V, const double Off)
	{
		const double Half = 33 * (1 - .10 * V - .46 * V * V * V * V), Arch = 1 - U * U;
		return FVector(13 * Arch + 3.2 * FMath::Exp(-FMath::Square(U / .17)) + Off - 20 * V, U * Half, 88 * V + 9 * Arch * V - 5);
	};
	M.Damp = .05;
	for (const double Skin : { 1., -1. })
		M.Grid(Bronze, 14, 7, false, [&](const int32 I, const int32 J)
		{
			const double U = I / 7. - 1, V = J / 7.;
			FPoint Made;
			Made.P = On(U, V, Skin * .9);
			Made.Out = FVector(Skin, 0, 0);
			Made.C = Skin > 0 ? FMath::Lerp(Shade, Bright, float(FMath::Clamp(.35 + V * 1.3, 0., 1.))) : Shade; // earth clings to its foot
			return Made;
		});
	TArray<FVector> Rim;
	for (int32 K = 0; K <= 7; ++K) Rim.Add(On(-1, K / 7., 0));
	for (int32 K = 1; K <= 14; ++K) Rim.Add(On(K / 7. - 1, 1, 0));
	for (int32 K = 6; K >= 0; --K) Rim.Add(On(1, K / 7., 0));
	M.Tube(Brass, Rim, { 2.3 }, 6, Bright);
	for (const double U : { -.72, .72 })
		for (const double V : { .22, .76 })
		{
			const FVector At = On(U, V, .6), Out = FVector(1, U * .7, .2).GetSafeNormal();
			M.Tube(Copper, { At, At + Out * 1.4, At + Out * 2.4 }, { 3.4, 3.1, 1.3 }, 8, White);
		}
	M.Damp = .25;
}

/** Each kind of heap stands its plate a little differently. The bracket uses the same frame. */
FTransform PlateAt(const bool bWheel)
{
	return bWheel ? FTransform(FRotator(0, 18, -9), FVector(36, 24, 6)) : FTransform(FRotator(0, -6, 5), FVector(34, -4, 6));
}

/** A ribcage: three long ribs curling over the plate. */
void MakeRibs(FCraft& M)
{
	MakeMound(M);
	MakeRib(M, FVector(-24, -40, -10), 152, 42, 6.2);
	MakeRib(M, FVector(-28, -4, -10), 134, 40, 5.8);
	MakeRib(M, FVector(-24, 32, -10), 104, 36, 5.2);
	M.Tube(Iron, { FVector(-22, -56, 47), FVector(-26, -4, 42), FVector(-21, 50, 33) }, { 3.1, 3.3, 2.7 }, 7, Dull); // the spine that holds them
	M.Tube(Copper, { FVector(8, 46, 11), FVector(11, 48, 12), FVector(33, 60, 12), FVector(36, 62, 11) }, { 7, 9.5, 9.5, 7 }, 12, Dull); // a tank on its side
	M.Tube(Rope, { FVector(-20, 44, 36), FVector(-4, 52, 15), FVector(16, 40, 13), FVector(30, 42, 10), FVector(48, 34, 2) }, { 1.7 }, 6, Dull);
	M.Into = PlateAt(false);
	MakeBracket(M);
	M.Into = FTransform::Identity;
}

/** A toothed wheel on edge, sunk to its hub, with a snapped mast behind it. */
void MakeWheel(FCraft& M)
{
	MakeMound(M);
	const FVector Hub(-14, -14, 40), Axle = FVector(1, .24, .16).GetSafeNormal();
	FVector U, V;
	Axle.FindBestAxisVectors(U, V);
	const auto Ray = [&](const double A) { return U * FMath::Cos(A) + V * FMath::Sin(A); };
	TArray<FVector> Round;
	for (int32 K = 0; K <= 28; ++K) Round.Add(Hub + Ray(UE_TWO_PI * K / 28) * 46);
	M.Tube(Iron, Round, { 5.4 }, 8, White);
	for (int32 K = 0; K < 14; ++K)
	{
		const FVector Way = Ray(UE_TWO_PI * (K + .5) / 14);
		M.Tube(Iron, { Hub + Way * 48, Hub + Way * 59 }, { 6.2, 4.4 }, 4, Dull);
	}
	for (int32 K = 0; K < 5; ++K)
	{
		const FVector Way = Ray(UE_TWO_PI * K / 5 + .3);
		M.Tube(Shell, { Hub + Way * 6, Hub + Way * 43 }, { 3.9, 2.8 }, 6, Pale);
	}
	M.Tube(Copper, { Hub - Axle * 9, Hub - Axle * 6, Hub + Axle * 6, Hub + Axle * 9 }, { 7, 10.5, 10.5, 7 }, 12, Dull);
	M.Tube(Shell, { FVector(-34, 26, -12), FVector(-41, 38, 62), FVector(-50, 54, 142) }, { 6, 5.2, 4.2 }, 8, Pale, Shade);
	M.Tube(Iron, { FVector(-42, 40, 74), FVector(-30, 62, 92), FVector(-12, 72, 92) }, { 2.8, 2.4, 1.8 }, 6, Dull);
	M.Tube(Rope, { FVector(-14, 71, 91), FVector(-10, 66, 58), FVector(0, 56, 22), FVector(18, 62, 8), FVector(40, 58, -1) }, { 1.6 }, 6, Dull);
	M.Into = PlateAt(true);
	MakeBracket(M);
	M.Into = FTransform::Identity;
}

UStaticMesh* Assemble(UObject* Owner, const TCHAR* Name, const FCraft& Craft)
{
	FMeshDescription Shape;
	FStaticMeshAttributes Attributes(Shape);
	Attributes.Register();
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals(), Tangents = Attributes.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> Sides = Attributes.GetVertexInstanceBinormalSigns();
	TVertexInstanceAttributesRef<FVector4f> Colours = Attributes.GetVertexInstanceColors();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
	TPolygonGroupAttributesRef<FName> Slots = Attributes.GetPolygonGroupMaterialSlotNames();

	TArray<FStaticMaterial> Skins;
	for (int32 S = 0; S < StuffCount; ++S)
	{
		const FCraft::FSection& Section = Craft.Sections[S];
		if (Section.I.IsEmpty()) continue;
		UMaterialInterface* Skin = LoadObject<UMaterialInterface>(nullptr, Materials[S], nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Skin) continue;
		const FName Slot(*FString::Printf(TEXT("Field%d"), S));
		const FPolygonGroupID Group = Shape.CreatePolygonGroup();
		Slots[Group] = Slot;
		Skins.Add(FStaticMaterial(Skin, Slot));
		TArray<FVertexInstanceID> Corners;
		Corners.Reserve(Section.V.Num());
		for (const FCraft::FVertex& Vertex : Section.V)
		{
			const FVertexID Point = Shape.CreateVertex();
			Positions[Point] = Vertex.P;
			const FVertexInstanceID Corner = Shape.CreateVertexInstance(Point);
			Normals[Corner] = Vertex.N;
			Tangents[Corner] = Vertex.T;
			Sides[Corner] = Vertex.Side;
			Colours[Corner] = FVector4f(Vertex.C.R, Vertex.C.G, Vertex.C.B, Vertex.C.A);
			UVs.Set(Corner, 0, Vertex.UV);
			Corners.Add(Corner);
		}
		for (int32 K = 0; K + 2 < Section.I.Num(); K += 3)
		{
			const FVertexInstanceID Triangle[3] = { Corners[Section.I[K]], Corners[Section.I[K + 1]], Corners[Section.I[K + 2]] };
			Shape.CreateTriangle(Group, MakeArrayView(Triangle));
		}
	}
	if (Skins.IsEmpty()) return nullptr;
	UStaticMesh* Mesh = NewObject<UStaticMesh>(Owner, Name, RF_Transient);
	Mesh->bSupportRayTracing = false;
	Mesh->SetStaticMaterials(Skins);
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bFastBuild = true; // the only kind a packaged game has
	Params.bCommitMeshDescription = false;
	Params.bMarkPackageDirty = false;
	TArray<const FMeshDescription*> Levels;
	Levels.Add(&Shape);
	return Mesh->BuildFromMeshDescriptions(Levels, Params) ? Mesh : nullptr;
}

/** The part of one spot that comes and goes. */
struct FCrop { int32 Id = 0; TWeakObjectPtr<UStaticMeshComponent> Part; };

/** Everybody sees their own harvest, so this asks whoever is at this screen. */
void ShowCrops(const UWorld* World, const TArray<FCrop>& Crops)
{
	const APlayerController* Viewer = World ? World->GetFirstPlayerController() : nullptr;
	const ACalyxCharacter* Seeker = Viewer && Viewer->IsLocalController() ? Cast<ACalyxCharacter>(Viewer->GetPawn()) : nullptr;
	const UCalyxProfileComponent* Profile = Seeker ? Seeker->Profile.Get() : nullptr;
	for (const FCrop& Crop : Crops)
	{
		UStaticMeshComponent* Part = Crop.Part.Get();
		if (!Part) continue;
		const bool bThere = !Profile || Profile->GatherSecondsLeft(Crop.Id) <= 0;
		if (Part->GetVisibleFlag() != bThere) Part->SetVisibility(bThere);
	}
}
}

const TArray<FCalGatherSpot>& SunreachGather::Spots()
{
	static const TArray<FCalGatherSpot> All = []
	{
		TArray<FCalGatherSpot> Out;
		for (const SunreachField::FPlace& Place : SunreachField::Places)
		{
			FCalGatherSpot& Spot = Out.AddDefaulted_GetRef();
			Spot.Id = Out.Num();
			Spot.bLeaf = Place.bLeaf;
			Spot.Feet = WestReach::Feet(FVector2D(Place.X, Place.Y));
		}
		return Out;
	}();
	return All;
}

const FCalGatherSpot* SunreachGather::Find(const int32 Id)
{
	const TArray<FCalGatherSpot>& All = Spots();
	return Id > 0 && Id <= All.Num() ? &All[Id - 1] : nullptr;
}

const FCalGatherSpot* SunreachGather::Nearby(const ACalyxCharacter& Player)
{
	const FCalGatherSpot* Best = nullptr;
	double Least = UE_BIG_NUMBER;
	for (const FCalGatherSpot& Spot : Spots())
	{
		if (!SunreachField::IsClose(Player, Spot.Feet, SunreachField::Reach, SunreachField::Step)) continue;
		const double Away = FVector::DistSquared2D(Player.GetActorLocation(), Spot.Feet);
		if (Away < Least && SunreachField::InSight(Player, Spot.Feet)) { Best = &Spot; Least = Away; }
	}
	return Best;
}

bool SunreachGather::CanUse(const ACalyxCharacter& Player, const int32 Id)
{
	const FCalGatherSpot* Spot = Find(Id);
	return Spot && SunreachField::IsClose(Player, Spot->Feet, SunreachField::Reach + SunreachField::Late, SunreachField::Step) && SunreachField::InSight(Player, Spot->Feet);
}

bool SunreachGather::AtForge(const ACalyxCharacter& Player)
{
	return SunreachField::IsClose(Player, SunreachForgePosition(), SunreachField::ForgeReach, SunreachField::ForgeStep);
}

bool SunreachGather::Covers(const FVector2D& Ground)
{
	for (const SunreachField::FPlace& Place : SunreachField::Places)
		if (FMath::Square(Ground.X - Place.X) + FMath::Square(Ground.Y - Place.Y) < FMath::Square(Place.bLeaf ? 36. : 76.)) return true;
	return false;
}

void SunreachGather::Build(ACalyxClearing* Clearing)
{
	using namespace SunreachField;
	USceneComponent* Root = Clearing ? Clearing->GetRootComponent() : nullptr;
	UWorld* World = Clearing ? Clearing->GetWorld() : nullptr;
	if (!Root || !World || Clearing->IsNetMode(NM_DedicatedServer) || !FApp::CanEverRender() || FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))) return;
	const double Began = FPlatformTime::Seconds();

	// What stays and what is taken, for Sunleaf, the ribs and the wheel
	enum EKind : int32 { Sunleaf, Ribs, Wheel, KindCount };
	UStaticMesh* Stays[KindCount] = {};
	UStaticMesh* Taken[KindCount] = {};
	int32 Triangles = 0;
	const auto Make = [&](const TCHAR* Name, TFunctionRef<void(FCraft&)> Shape)
	{
		FCraft Craft;
		Shape(Craft);
		for (const FCraft::FSection& Section : Craft.Sections) Triangles += Section.I.Num() / 3;
		return Assemble(Clearing, Name, Craft);
	};
	Stays[Sunleaf] = Make(TEXT("FieldRosette"), [](FCraft& M) { MakeRosette(M); });
	Taken[Sunleaf] = Make(TEXT("FieldBursts"), [](FCraft& M) { MakeBursts(M); });
	Stays[Ribs] = Make(TEXT("FieldRibs"), [](FCraft& M) { MakeRibs(M); });
	Taken[Ribs] = Make(TEXT("FieldRibsPlate"), [](FCraft& M) { M.Into = PlateAt(false); MakePlate(M); });
	Stays[Wheel] = Make(TEXT("FieldWheel"), [](FCraft& M) { MakeWheel(M); });
	Taken[Wheel] = Make(TEXT("FieldWheelPlate"), [](FCraft& M) { M.Into = PlateAt(true); MakePlate(M); });

	int32 Missing = 0, Heaps = 0;
	const auto Add = [&](UStaticMesh* Mesh, const FTransform& Where, const bool bLeaf) -> UStaticMeshComponent*
	{
		if (!Mesh) { ++Missing; return nullptr; }
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Clearing);
		Part->SetMobility(EComponentMobility::Static);
		Part->SetStaticMesh(Mesh);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCanEverAffectNavigation(false);
		Part->SetCastShadow(!bLeaf); // like the meadow, whose swaying would keep redrawing its shadows
		Part->SetAffectDistanceFieldLighting(false);
		Part->SetCullDistance(bLeaf ? 7500.f : 9500.f);
		if (bLeaf) Part->SetWorldPositionOffsetDisableDistance(3000);
		Part->SetupAttachment(Root);
		Part->SetRelativeTransform(Where);
		Part->RegisterComponent();
		return Part;
	};
	TArray<FCrop> Crops;
	for (const FCalGatherSpot& Spot : Spots())
	{
		const FPlace& Place = Places[Spot.Id - 1];
		const EKind Kind = Spot.bLeaf ? Sunleaf : Heaps++ % 2 ? Wheel : Ribs;
		const FTransform Where(FRotator(0, Place.Yaw, 0), Spot.Feet, FVector(Place.Size));
		Add(Stays[Kind], Where, Spot.bLeaf);
		if (UStaticMeshComponent* Part = Add(Taken[Kind], Where, Spot.bLeaf)) Crops.Add({ Spot.Id, Part });
	}

	// A glance four times a second is enough to see a plate go, and a component is only touched when its state changes.
	FTimerHandle Glance;
	World->GetTimerManager().SetTimer(Glance, FTimerDelegate::CreateWeakLambda(Clearing, [Clearing, Crops]() { ShowCrops(Clearing->GetWorld(), Crops); }), .25f, true);

	UE_LOG(LogCalyx, Display, TEXT("Sunreach field: %d spots, %d triangles in 6 shapes made in %.0f ms"), Spots().Num(), Triangles, (FPlatformTime::Seconds() - Began) * 1000);
	if (Missing) UE_LOG(LogCalyx, Warning, TEXT("Sunreach field: %d parts missing. Run reach_import.py, workshop_import.py and relay_import.py in the editor."), Missing);
}
