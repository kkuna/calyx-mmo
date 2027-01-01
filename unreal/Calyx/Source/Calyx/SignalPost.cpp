// The Reach's tuning station beside the ford. Every shape is made here and wears materials the relay and the workshop already ship.
// The blocks between >>> and <<< use nothing but maths, so signal/check compiles, measures and draws them without Unreal. See signal.md.
#include "SignalPost.h"
#include "Calyx.h"
#include "CalyxWorld.h"
#include "ReachNavigation.h"
#include "ReachTraversal.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "StaticMeshAttributes.h"

namespace ReachSignal
{
// >>> layout
// Centimetres, in the station's own frame: X faces whoever works it, Y is to their left and up towards the relay, Z is up from
// the landing they stand on. The ford's slabs are Reach::Scene's, whose tops are at -68.
const FVector Site(2983, 502, -69);
constexpr double SiteYaw = 274, FordTurn = 14;      // the landing keeps square to the ford, and the station looks back down the path
const FVector2D Stand(102, 10);
constexpr double MarkerHeight = 300;

enum class EShape : uint8 { Box, Round };
/** Round pieces use HalfX as their radius and have domed ends. Turn is from the station's facing. */
struct FSolid { EShape Shape; double X, Y, Base, Top, HalfX, HalfY, Turn; bool bStep; };
const FSolid Solids[] = {
	{ EShape::Box, 98, 24, -122, 0, 52, 96, FordTurn, true },      // the landing, which meets the ford's edge
	{ EShape::Box, 2, 0, -122, 12, 51, 92, FordTurn, true },       // the footing
	{ EShape::Box, 0, 0, 12, 238, 17, 85, 0, false },              // pedestal and ring
	{ EShape::Round, 32, -64, -4, 112, 17, 17, 0, false },         // the desk with the dial
};
// <<< layout

// >>> craft
enum EStuff : int32 { Casing, Bronze, Stone, Frame, Ember, StuffCount };

/** One row of the workshop's texture sheet. U runs along the grain and repeats every Span cm. The same rows as SunreachCamp.cpp. The relay's own materials need no rows. */
struct FBand { EStuff Stuff; float Lo, Hi, Span; };
const FBand Shell = { Casing, 0.f, 1.f, 100.f }, Metal = { Bronze, 0.f, 1.f, 100.f }, Masonry = { Stone, 0.f, 1.f, 100.f }, Glow = { Ember, 0.f, 1.f, 100.f },
	Grey = { Frame, .005f, .212f, 130.f }, Warm = { Frame, .226f, .343f, 130.f }, Cord = { Frame, .411f, .464f, 34.f }, Copper = { Frame, .661f, .729f, 110.f },
	Iron = { Frame, .739f, .777f, 80.f }, Enamel = { Frame, .786f, .855f, 210.f }, Leather = { Frame, .863f, .902f, 110.f };

using FTint = FLinearColor;
const FTint White(.98f, .98f, .98f), Dull(.72f, .70f, .68f);
// The ring's own colours, read from its mesh
const FTint Pale(.587f, .508f, .367f), Dark(.064f, .059f, .051f), Brass(.335f, .164f, .061f), Sand(.46f, .36f, .21f);
const FTint Amber(.667f, .190f, .0146f), Lens(.95f, .42f, .07f); // a woken beacon's light, so awake means the same thing everywhere
inline FTint Dim(const FTint& C, const float K) { return FTint(FMath::Min(C.R * K, 1.f), FMath::Min(C.G * K, 1.f), FMath::Min(C.B * K, 1.f), C.A); }
inline double Ease(double T) { T = FMath::Clamp(T, 0.0, 1.0); return T * T * (3 - 2 * T); }

struct FPoint
{
	FVector P = FVector(0, 0, 0);
	FVector Out = FVector(0, 0, 1);     // roughly away from the surface. Decides which way it faces
	FVector2D UV = FVector2D(0, 0);
	FTint C = White;
	FVector N = FVector(0, 0, 0);       // zero: worked out from the neighbours
};

/** Collects one part as triangles, a list per material. The camp's own way of building, as in RoadCart.cpp, with the relay's weathered materials added. */
class FCraft
{
public:
	struct FVertex { FVector3f P, N, T; float Side; FVector2f UV; FTint C; };
	struct FSection { TArray<FVertex> V; TArray<int32> I; };
	FSection Sections[StuffCount];
	FRandomStream Dice;
	FTransform At;                      // where the next shapes go
	double Foot = -1e9;                 // things darken a little where they meet this height
	float Damp = .3f, Patch = 0;          // the relay's materials: how wet and mossy, and which patch of wear. They need no other UV

	explicit FCraft(const int32 Seed) : Dice(Seed) {}
	float Roll(const float A, const float B) { return float(Dice.FRandRange(A, B)); }
	void Put(const FVector& Where, const FQuat& Turn = FQuat::Identity) { At = FTransform(Turn, Where); }

	/** A sheet of NU by NV cells. bLoop joins the last column to the first. */
	template <class FMake> void Grid(const EStuff Stuff, const int32 NU, const int32 NV, const bool bLoop, FMake&& Make)
	{
		const int32 Wide = NU + 1, Num = Wide * (NV + 1);
		TArray<FPoint> Q;
		TArray<FVector> Sum;
		Q.Reserve(Num);
		Sum.Init(FVector(0, 0, 0), Num);
		for (int32 J = 0; J <= NV; ++J)
			for (int32 I = 0; I <= NU; ++I)
			{
				FPoint P = Make(I, J);
				P.P = At.TransformPosition(P.P);
				P.Out = At.TransformVectorNoScale(P.Out);
				if (!P.N.IsZero()) P.N = At.TransformVectorNoScale(P.N);
				Q.Add(P);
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
			for (int32 J = 0; J <= NV; ++J) { const FVector Both = Sum[J * Wide] + Sum[J * Wide + NU]; Sum[J * Wide] = Both; Sum[J * Wide + NU] = Both; }
		const double Flip = Facing < 0 ? -1 : 1;

		FSection& S = Sections[Stuff];
		const int32 First = S.V.Num();
		for (int32 J = 0; J <= NV; ++J)
			for (int32 I = 0; I <= NU; ++I)
			{
				const int32 K = J * Wide + I;
				const FPoint& P = Q[K];
				const FVector N = (P.N.IsZero() ? Sum[K] * Flip : P.N).GetSafeNormal(UE_SMALL_NUMBER, P.Out.GetSafeNormal());
				// The normal maps need to know which way U and V run across the surface.
				const FPoint &L = Q[K - (I > 0)], &R = Q[K + (I < NU)], &U = Q[K - (J > 0 ? Wide : 0)], &D = Q[K + (J < NV ? Wide : 0)];
				const FVector Pi = R.P - L.P, Pj = D.P - U.P;
				const FVector2D Ui = R.UV - L.UV, Uj = D.UV - U.UV;
				const double Det = Ui.X * Uj.Y - Ui.Y * Uj.X;
				FVector T = FVector(0, 0, 0), B = FVector(0, 0, 0);
				if (FMath::Abs(Det) > 1e-9)
				{
					T = (Pi * Uj.Y - Pj * Ui.Y) / Det;
					B = (Pj * Ui.X - Pi * Uj.X) / Det;
				}
				T = (T - N * (N | T)).GetSafeNormal();
				if (T.IsZero()) { FVector Unused; N.FindBestAxisVectors(T, Unused); }
				FTint C = P.C;
				if (Stuff != Ember)
				{
					// What faces the ground sees little sky. Moving parts get no other soft shade than the screen's.
					C = Dim(C, float(FMath::Lerp(.60, 1., Smooth(-.9, .15, N.Z)) * FMath::Lerp(.62, 1., Smooth(0, 16, P.P.Z - Foot))));
				}
				S.V.Add({ FVector3f(P.P), FVector3f(N), FVector3f(T), (FVector::CrossProduct(N, T) | B) < 0 ? -1.f : 1.f, FVector2f(Stuff == Casing || Stuff == Bronze || Stuff == Stone ? FVector2D(Damp, Patch) : P.UV), C });
			}
		const auto Triangle = [&](const int32 A, const int32 B, const int32 C)
		{
			if (FVector::CrossProduct(Q[B].P - Q[A].P, Q[C].P - Q[A].P).SizeSquared() < 1e-6) return; // fans and points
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

	/** A block with its edges taken off. */
	void Block(const FBand& B, const FVector& Centre, const FVector& Half, const FTint& Tint, const float Edge = .6f, const FQuat& Turn = FQuat::Identity)
	{
		Patch = Roll(0, 1);
		const double Bevel = FMath::Min((double)Edge, Half.GetMin() * .45);
		const FVector In = Half - FVector(Bevel, Bevel, Bevel);
		const int32 Long = Half.X >= Half.Y && Half.X >= Half.Z ? 0 : Half.Y >= Half.Z ? 1 : 2;
		const float U0 = Roll(0, 1), V0 = Roll(0, 1);
		const FTint Worn = Dim(Tint, 1.25f);
		const auto Corner = [&](const FVector& P, const FVector& Out, const int32 Axis, const FTint& C)
		{
			const int32 One = (Axis + 1) % 3, Two = (Axis + 2) % 3;
			const int32 Along = Long != Axis ? Long : Half[One] >= Half[Two] ? One : Two, Across = 3 - Axis - Along;
			const double Room = B.Hi - B.Lo, Take = FMath::Min(2 * Half[Across] / B.Span, Room);
			FPoint Q;
			Q.P = Centre + Turn.RotateVector(P);
			Q.Out = Turn.RotateVector(Out);
			Q.UV = FVector2D(U0 + P[Along] / B.Span, B.Lo + (Room - Take) * V0 + Take * (.5 + .5 * P[Across] / Half[Across]));
			Q.C = C;
			return Q;
		};
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const int32 One = (Axis + 1) % 3, Two = (Axis + 2) % 3;
			for (const double Sign : { -1., 1. })
			{
				FVector Out(0, 0, 0);
				Out[Axis] = Sign;
				Grid(B.Stuff, 1, 1, false, [&](const int32 I, const int32 J)
				{
					FVector P(0, 0, 0);
					P[Axis] = Sign * Half[Axis]; P[One] = (I * 2 - 1) * In[One]; P[Two] = (J * 2 - 1) * In[Two];
					return Corner(P, Out, Axis, Tint);
				});
				if (Edge <= 0) continue;
				for (const double Other : { -1., 1. }) // the four edges that run along Axis
				{
					FVector Lean(0, 0, 0);
					Lean[One] = Sign; Lean[Two] = Other;
					Grid(B.Stuff, 1, 1, false, [&](const int32 I, const int32 J)
					{
						FVector P(0, 0, 0);
						P[Axis] = (I * 2 - 1) * In[Axis]; P[One] = Sign * (J ? In : Half)[One]; P[Two] = Other * (J ? Half : In)[Two];
						return Corner(P, Lean, One, Worn);
					});
				}
			}
		}
	}

	/** Turned round local Z. Line is radius and height, from the foot up and then down the inside if there is one. Sharp corners stay sharp. */
	void Lathe(const FBand& B, const TArray<FVector2D>& Line, const int32 Sides, const FTint& Tint, const FTransform& Own = FTransform::Identity)
	{
		Patch = Roll(0, 1);
		double Widest = 0;
		for (const FVector2D& L : Line) Widest = FMath::Max(Widest, L.X);
		const double Turns = FMath::Max(1, FMath::RoundToInt32(2 * UE_DOUBLE_PI * Widest / B.Span)), U0 = Roll(0, 1);
		const auto Normal = [&Line](const int32 K) { const FVector2D D = Line[K + 1] - Line[K]; return FVector2D(D.Y, -D.X).GetSafeNormal(); };
		for (int32 K = 0; K + 1 < Line.Num(); ++K)
		{
			const double Long = (Line[K + 1] - Line[K]).Size();
			if (Long < .01) continue;
			const FVector2D Mine = Normal(K);
			FVector2D Ends[2] = { Mine, Mine };
			if (K > 0) { const FVector2D Other = Normal(K - 1); if ((Mine | Other) > .6) Ends[0] = (Mine + Other).GetSafeNormal(); }
			if (K + 2 < Line.Num()) { const FVector2D Other = Normal(K + 1); if ((Mine | Other) > .6) Ends[1] = (Mine + Other).GetSafeNormal(); }
			const double Take = FMath::Min(Long / B.Span, double(B.Hi - B.Lo));
			Grid(B.Stuff, Sides, 1, true, [&](const int32 I, const int32 J)
			{
				const double A = 2 * UE_DOUBLE_PI * (I % Sides) / Sides;
				const FVector Round(FMath::Cos(A), FMath::Sin(A), 0);
				FPoint Q;
				Q.P = Own.TransformPosition(Round * Line[K + J].X + FVector(0, 0, Line[K + J].Y));
				Q.N = Q.Out = Own.TransformVectorNoScale(Round * Ends[J].X + FVector(0, 0, Ends[J].Y));
				Q.UV = FVector2D(U0 + Turns * I / Sides, B.Hi - Take * J);
				Q.C = Tint;
				return Q;
			});
		}
	}

	/** A round bar along a path. The grain runs along it. */
	void Tube(const FBand& B, const TArray<FVector>& Path, const TArray<double>& Radii, const int32 Sides, const FTint& Tint, const bool bCaps = true)
	{
		Patch = Roll(0, 1);
		const int32 Last = Path.Num() - 1;
		TArray<FVector> Along, Side;
		TArray<double> Length;
		double Run = 0;
		for (int32 K = 0; K <= Last; ++K)
		{
			const FVector D = (Path[FMath::Min(K + 1, Last)] - Path[FMath::Max(K - 1, 0)]).GetSafeNormal();
			FVector X = K ? Side[K - 1] : FMath::Abs(D.Z) < .9 ? FVector(0, 0, 1) : FVector(1, 0, 0);
			X = (X - D * (D | X)).GetSafeNormal();
			if (K) Run += (Path[K] - Path[K - 1]).Size();
			Along.Add(D); Side.Add(X); Length.Add(Run);
		}
		const auto Radius = [&Radii](const int32 K) { return Radii[FMath::Min(K, Radii.Num() - 1)]; };
		const double U0 = Roll(0, 1), Room = B.Hi - B.Lo, Take = FMath::Min(2 * UE_DOUBLE_PI * Radius(0) / B.Span, Room), V0 = B.Lo + (Room - Take) * Roll(0, 1);
		const auto Spoke = [&](const int32 I, const int32 K)
		{
			const double A = 2 * UE_DOUBLE_PI * (I % Sides) / Sides;
			return Side[K] * FMath::Cos(A) + FVector::CrossProduct(Along[K], Side[K]) * FMath::Sin(A);
		};
		Grid(B.Stuff, Sides, Last, true, [&](const int32 I, const int32 K)
		{
			FPoint Q;
			Q.N = Q.Out = Spoke(I, K);
			Q.P = Path[K] + Q.N * Radius(K);
			Q.UV = FVector2D(U0 + Length[K] / B.Span, V0 + Take * I / Sides);
			Q.C = Tint;
			return Q;
		});
		if (!bCaps) return;
		for (const int32 K : { 0, Last })
		{
			if (Radius(K) < .8) continue;
			const FVector Out = Along[K] * (K ? 1. : -1.);
			const double Fit = FMath::Min(1. / B.Span, Room * .48 / Radius(K));
			Grid(B.Stuff, Sides, 1, true, [&](const int32 I, const int32 J)
			{
				const double A = 2 * UE_DOUBLE_PI * (I % Sides) / Sides, R = J * Radius(K);
				FPoint Q;
				Q.N = Q.Out = Out;
				Q.P = Path[K] + Spoke(I, K) * R;
				Q.UV = FVector2D(U0 + FMath::Cos(A) * R * Fit, (B.Lo + B.Hi) * .5 + FMath::Sin(A) * R * Fit);
				Q.C = Dim(Tint, 1.1f);
				return Q;
			});
		}
	}
	void Pole(const FBand& B, const FVector& A, const FVector& Z, const double R0, const double R1, const int32 Sides, const FTint& Tint) { Tube(B, { A, Z }, { R0, R1 }, Sides, Tint); }

	/** Cord or wire wound round something. */
	void Coil(const FVector& Centre, const FVector& Axis, const double Radius, const int32 Turns, const double Thick = .9, const FBand& B = Cord, const FTint& Tint = White, const int32 Steps = 10)
	{
		FVector X, Y;
		const FVector D = Axis.GetSafeNormal();
		D.FindBestAxisVectors(X, Y);
		TArray<FVector> Path;
		for (int32 K = 0; K <= Turns * Steps; ++K)
		{
			const double A = 2 * UE_DOUBLE_PI * K / Steps;
			Path.Add(Centre + (X * FMath::Cos(A) + Y * FMath::Sin(A)) * Radius + D * Thick * 1.9 * (K / (double)Steps - Turns * .5));
		}
		Tube(B, Path, { Thick }, 5, Tint, false);
	}

	/** A curved bar of four-sided section, its long edges taken off. Angles are degrees round X: 0 is the bottom, 90 towards +Y. */
	void Arc(const FBand& B, const double A0, const double A1, const double R0, const double R1, const double X0, const double X1, const double Bevel, const FTint& Tint, const double Step = 5)
	{
		Patch = Roll(0, 1);
		const FVector2D Ring[8] = { { X1, R0 + Bevel }, { X1, R1 - Bevel }, { X1 - Bevel, R1 }, { X0 + Bevel, R1 }, { X0, R1 - Bevel }, { X0, R0 + Bevel }, { X0 + Bevel, R0 }, { X1 - Bevel, R0 } }; // X and radius
		const int32 Steps = FMath::Max(1, FMath::RoundToInt32((A1 - A0) / Step));
		const float U0 = Roll(0, 1);
		const double Room = B.Hi - B.Lo;
		const auto Spoke = [](const double Degrees) { const double A = Degrees * UE_DOUBLE_PI / 180; return FVector(0, FMath::Sin(A), -FMath::Cos(A)); };
		for (int32 K = 0; K < 8; ++K)
		{
			const FVector2D P = Ring[K], Z = Ring[(K + 1) % 8], D = Z - P, Out = FVector2D(D.Y, -D.X).GetSafeNormal();
			if (D.Size() < .01) continue;
			const double Take = FMath::Min(D.Size() / B.Span, Room), Mid = (B.Lo + B.Hi) * .5;
			Grid(B.Stuff, Steps, 1, false, [&](const int32 I, const int32 J)
			{
				const double A = A0 + (A1 - A0) * I / Steps;
				const FVector2D At_ = J ? Z : P;
				FPoint Q;
				Q.P = Spoke(A) * At_.Y + FVector(At_.X, 0, 0);
				Q.N = Q.Out = Spoke(A) * Out.Y + FVector(Out.X, 0, 0);
				Q.UV = FVector2D(U0 + A * UE_DOUBLE_PI / 180 * R1 / B.Span, Mid + Take * (J - .5));
				Q.C = Dim(Tint, K & 1 ? 1.2f : 1.f);
				return Q;
			});
		}
		for (const bool bEnd : { false, true })
		{
			const FVector Along = Spoke(bEnd ? A1 : A0), Way = FVector(0, -Along.Z, Along.Y) * (bEnd ? 1. : -1.);
			Grid(B.Stuff, 8, 1, true, [&](const int32 I, const int32 J)
			{
				const FVector2D Mid((X0 + X1) / 2, (R0 + R1) / 2), P = J ? Ring[I % 8] : Mid;
				FPoint Q;
				Q.P = Along * P.Y + FVector(P.X, 0, 0);
				Q.N = Q.Out = Way;
				Q.UV = FVector2D(U0 + (P.X - Mid.X) / B.Span, (B.Lo + B.Hi) * .5 + FMath::Clamp((P.Y - Mid.Y) / B.Span, -Room / 2, Room / 2));
				Q.C = Dim(Tint, .8f);
				return Q;
			});
		}
	}

	int32 Triangles() const { int32 N = 0; for (const FSection& S : Sections) N += S.I.Num() / 3; return N; }

private:
	static double Smooth(const double A, const double B, const double X) { return Ease((X - A) / (B - A)); }
};

/** Turns a lathe's upright axis to point at whoever works the station. */
const FQuat Endwise(FVector(0, 1, 0), UE_DOUBLE_HALF_PI);
inline FQuat About(const FVector& Axis, const double Degrees) { return FQuat(Axis, Degrees * UE_DOUBLE_PI / 180); }
inline FVector Spoke(const double Degrees, const double R, const double X) { const double A = Degrees * UE_DOUBLE_PI / 180; return FVector(X, R * FMath::Sin(A), -R * FMath::Cos(A)); }

// The ring. Its break is where the great ring's is, just past the crown, so one can be read from the other. check/ring.py measures that.
const FVector Hub(0, 0, 150);
constexpr double Break = 201, Gap = 17, Inner = 65, Outer = 83, Deep = 13;
constexpr int32 Plates = 10, Missing = 1, Petals = 6;
constexpr double Parked = 7, Drop = 26;             // where the carriage has slid down to, and how far back it sits once it is home
// The desk: where its dial is and how it leans, and the crank on its front
const FVector Dial(33, -64, 105), Crank(50.5, -64, 74);
constexpr double Lean = 52;                         // degrees from upright towards whoever reads it

enum EMover : int32 { Carriage, Wheel, Hand, Petal0, Petal1, Petal2, Petal3, Petal4, Petal5, MoverCount };
enum ELight : int32 { Eye, Arc0, Arc1, Arc2, Plug, LightCount };

/** Across the break: how far each side of it a length of the ring lies, in thirds of what is left. */
constexpr double Third = (180 - Gap) / 3;

inline void MakeBody(FCraft& M)
{
	// ---- the landing and the footing: blocks the ford's own builders left over, on courses that go down to the creek's bed
	const FQuat Square = About(FVector(0, 0, 1), FordTurn);
	const auto Laid = [&](const FSolid& S, const double U, const double V, const double HalfU, const double HalfV, const double Top, const double Tall, const float Shade, const float Wet)
	{
		M.Damp = Wet;
		M.Block(Masonry, FVector(S.X, S.Y, Top - Tall / 2) + Square.RotateVector(FVector(U, V, 0)), FVector(HalfU, HalfV, Tall / 2), Dim(Sand, Shade), 2.4f, Square * About(FVector(0, 0, 1), M.Roll(-.5f, .5f)));
	};
	const FSolid &Landing = Solids[0], &Footing = Solids[1];
	Laid(Landing, 0, -64, 51, 30.5, 0, 25, 1.02f, .30f);
	Laid(Landing, 0, 0, 52, 31.5, -.6, 25, .90f, .36f);
	Laid(Landing, 0, 64, 51, 30.5, .3, 25, 1.08f, .26f);
	Laid(Landing, 1, -46, 49, 47, -25.5, 42, .74f, .80f);
	Laid(Landing, -1, 48, 49, 45, -25.5, 42, .68f, .85f);
	Laid(Landing, 0, 0, 52, 95, -67, 50, .55f, .95f);
	Laid(Footing, 0, -47, 50, 44, 12, 34, .95f, .34f);
	Laid(Footing, 0, 46, 51, 45, 11.6, 34, 1.04f, .28f);
	Laid(Footing, 0, 0, 50, 90, -22.5, 46, .70f, .82f);
	Laid(Footing, 0, 0, 52, 93, -68.5, 50, .55f, .95f);

	// ---- the pedestal: one cast of the relay's shell, chipped at the foot, in two bronze hoops
	M.Foot = 12;
	M.Damp = .46f;
	M.Lathe(Shell, { { 45, 11 }, { 45, 17 }, { 42, 20 }, { 35, 23 }, { 30, 32 }, { 27, 45 }, { 27, 55 }, { 31, 60 }, { .05, 60 } }, 12, Pale);
	M.Damp = .3f;
	M.Lathe(Metal, { { 30.5, 33 }, { 32.5, 33.5 }, { 31.6, 38 }, { 29.3, 38 } }, 24, Brass);
	M.Lathe(Metal, { { 27.2, 51 }, { 30.5, 51.5 }, { 32.4, 57 }, { 30, 59 } }, 24, Dim(Brass, .9f));
	for (int32 K = 0; K < 6; ++K)
	{
		const FQuat Round = About(FVector(0, 0, 1), 60 * K + 30);
		M.Block(Metal, Round.RotateVector(FVector(39, 0, 20)), FVector(6.5, 3.2, 4.5), Dim(Brass, .8f), .8f, Round * About(FVector(0, 1, 0), 28));
	}
	M.Foot = -1e9;

	// ---- the ring
	M.Put(Hub);
	M.Damp = .2f;
	M.Arc(Metal, Break + Gap, Break + 360 - Gap, Inner + 2, Outer - 2, -Deep + 2, Deep - 1.6, 1, Dim(Brass, .62f), 6); // the bones, seen between the plates
	const double Each = (360 - 2 * Gap) / Plates;
	for (int32 K = 0; K < Plates; ++K)
	{
		if (K == Missing) continue;
		const double A = Break + Gap + Each * K;
		const float Shade = K == 2 || K == 7 ? .62f : K == 5 ? .8f : 1.f; // some have lost their glaze
		M.Damp = float(.24 + .22 * (.5 + .5 * FMath::Cos((A + Each / 2) * UE_DOUBLE_PI / 180))); // the lower it hangs, the wetter
		M.Arc(Shell, A + (K ? .8 : 0), A + Each - (K + 1 < Plates ? .8 : 0), Inner, Outer, -Deep, Deep, 2, Dim(Pale, Shade), 5.5);
	}
	M.Damp = .25f;
	for (int32 K = 0; K <= Plates; ++K) // a collar over each seam, and heavy ones at the break
	{
		const double A = Break + Gap + Each * K, Wide = K == 0 || K == Plates ? 2.6 : 1.3;
		const double At_ = A + (K == 0 ? Wide : K == Plates ? -Wide : 0);
		M.Arc(Metal, At_ - Wide, At_ + Wide, Inner - 1, Outer + 1, -Deep - 1, Deep - 2.2, .7, Brass, 3);
	}
	for (const double R : { Inner + 2.6, Outer - 2.6 }) M.Arc(Metal, Break + Gap, Break + 360 - Gap, R - 1.1, R + 1.1, Deep - 1, Deep + 2.5, .4, Dim(Brass, 1.2f), 4); // rails
	M.Arc(Metal, Break + Gap, Break + 360 - Gap, 70.3, 77.7, Deep - 1, Deep + .5, .2, Dim(Dark, 1.3f), 4); // the channel the light lies in
	for (const double Side : { -1., 1. }) // the rails turn in at the break, which is how the carriage finds its way home
		for (const double R : { Inner + 2.6, Outer - 2.6 })
			M.Tube(Metal, { Spoke(Break + Side * (Gap + .5), R, Deep + 1.2), Spoke(Break + Side * (Gap - .8), R, Deep + .4), Spoke(Break + Side * (Gap - 1.4), R, Deep - 3), Spoke(Break + Side * (Gap - 1.4), R, -Deep + 4) }, { 1. }, 6, Dim(Brass, 1.1f));
	// what somebody has already tried: a beaten sheet over the lost plate, strapped down, and cord over the worst crack
	const double Lost = Break + Gap + Each * (Missing + .5);
	M.Arc(Copper, Lost - Each * .43, Lost + Each * .36, Outer - 3, Outer + .6, -Deep - .6, Deep - 2, .3, Dim(White, .85f), 4);
	for (const double A : { Lost - 9., Lost + 8. }) M.Arc(Leather, A - 1.6, A + 1.6, Inner + .6, Outer + 1.6, -Deep - 1.4, Deep - 1.8, .4, White, 2);
	M.Arc(Cord, 136, 143, Inner - 1.6, Outer + 1.6, -Deep - 1.6, Deep - 1.7, 1.4, White, 2);

	// ---- the cradle, and the one insulator that is still whole
	M.Arc(Metal, -30, 30, Outer + .5, Outer + 6.5, -Deep + 2, Deep - 3, 1, Brass, 5);
	for (const double A : { -24., 24. })
		for (const double X : { -Deep - 1.6, Deep - 3.4 }) M.Arc(Metal, A - 3.5, A + 3.5, Outer - 7, Outer + 6, X, X + 2.4, .5, Dim(Brass, 1.1f), 4);
	M.Put(FVector(0, 0, 0));
	M.Block(Metal, FVector(0, 0, 61.5), FVector(10, 24, 2.5), Dim(Brass, .8f), .8f);
	M.Put(Hub, About(FVector(1, 0, 0), 158 - 180)); // on the shoulder, clear of the break
	M.Lathe(Metal, { { 6.5, 83 }, { 5, 86 }, { 2.2, 88 }, { 2, 94 }, { .05, 94 } }, 10, Brass);
	M.Damp = .1f;
	M.Lathe(Shell, { { 2, 93 }, { 5.6, 94 }, { 6, 96 }, { 3, 98 }, { 2.8, 100 }, { 4.8, 101 }, { 5, 103 }, { 2.4, 105 }, { .05, 106 } }, 12, Pale);
	M.Tube(Metal, { FVector(0, 0, 105), FVector(0, 1, 116), FVector(0, 4, 126) }, { .9, .7, .3 }, 6, Brass);
	M.Put(FVector(0, 0, 0));

	// ---- the hub, carried on a mast behind so the petals have the ring to themselves
	M.Damp = .3f;
	M.Tube(Metal, { FVector(-22, 0, 56), FVector(-27, 0, 84), FVector(-27, 0, 122), FVector(-24, 0, 141), FVector(-15, 0, 150), FVector(0, 0, 150) }, { 5, 4.4, 4, 4, 4.4, 5 }, 10, Dim(Brass, .85f));
	M.Block(Metal, FVector(-24, 0, 62), FVector(7, 9, 4), Dim(Brass, .8f), .8f);
	const FTransform Facing(Endwise, Hub);
	M.Lathe(Metal, { { 12, -9 }, { 14.5, -8 }, { 14.5, 6 }, { 12.5, 9 }, { 11.5, 13 }, { 9.8, 13.6 }, { 9.2, 11 }, { .05, 11 } }, 18, Brass, Facing);
	for (int32 K = 0; K < Petals; ++K) M.Lathe(Metal, { { 3, 13 }, { 3.2, 16.5 }, { 1.6, 17.5 }, { 1.6, 19 } }, 8, Dim(Brass, 1.1f), FTransform(About(FVector(1, 0, 0), 60 * K + 30 + 180), Hub));

	// ---- two green poles, wedged in long after the makers had gone. They lean from the footing to the ring's shoulders, behind
	for (const double Side : { -1., 1. })
	{
		const FVector Low(-39, Side * 54, 9), High(-17, Side * 62, 189);
		M.Pole(Side < 0 ? Warm : Grey, Low, High, 4.3, 3.4, 8, Dull);
		M.Coil(FMath::Lerp(Low, High, .93), High - Low, 4.2, 5, .8);
		M.Tube(Cord, { FMath::Lerp(Low, High, .95) + FVector(1, -Side * 4, 0), FVector(-Deep - 2, Side * 59, 195), FVector(-2, Side * 56.5, 197) }, { .8 }, 5, White, false);
	}
	M.Pole(Grey, FVector(-36, -62, 50), FVector(-36, 62, 58), 2.6, 2.2, 7, Dull);
	for (const double Side : { -1., 1. }) M.Coil(FVector(-35.5, Side * 55.3, 54 + Side * 3.6), FVector(.1, Side * .05, 1), 5, 4, .8);

	// ---- the desk
	M.Put(FVector(Dial.X, Dial.Y, 0));
	M.Foot = 12;
	M.Damp = .42f;
	M.Lathe(Shell, { { 17, -2 }, { 17, 4 }, { 13, 8 }, { 10.5, 22 }, { 10, 64 }, { 12, 80 }, { 12, 86 }, { .05, 90 } }, 10, Dim(Pale, .92f));
	M.Foot = -1e9;
	M.Damp = .25f;
	for (const double Z : { 20., 60. }) M.Lathe(Metal, { { 10.5, Z }, { 12, Z + .6 }, { 12, Z + 4 }, { 10.3, Z + 4.6 } }, 20, Brass);
	// the crank's bearing, and the shaft housing that carries its turn to the ring
	M.Lathe(Metal, { { 5.4, 7 }, { 5.4, 13 }, { 3.6, 14 }, { .05, 14 } }, 12, Dim(Brass, .9f), FTransform(Endwise, FVector(0, 0, Crank.Z)));
	M.Put(FVector(0, 0, 0));
	M.Tube(Metal, { FVector(30, -54, 74), FVector(22, -46, 73), FVector(8, -36, 68), FVector(4, -26, 62) }, { 2.9 }, 9, Dim(Brass, .9f));
	for (const FVector& P : { FVector(23, -47, 73.1), FVector(9, -37, 68.4) }) M.Coil(P, FVector(14, 10, -4), 3.4, 2, 1., Copper);
	// the dial: a bronze dish with a pale face
	const FQuat Tilted = About(FVector(0, 1, 0), Lean);
	const FTransform Face(Tilted, Dial);
	M.Lathe(Metal, { { 5, -18 }, { 9, -12 }, { 18, -5 }, { 20, -2 }, { 20, 2.4 }, { 18, 3.2 }, { 16.6, 1.6 }, { 16.6, .2 } }, 24, Brass, Face);
	M.Lathe(Enamel, { { 16.8, .2 }, { .05, .5 } }, 24, White, Face);
	for (int32 K = 0; K < 13; ++K) // the scale. Its far end is where a true signal sits, and lights
	{
		const FQuat Round = Tilted * About(FVector(0, 0, 1), -120 + 20 * K);
		const double Long = K % 3 ? 1.4 : 2.6;
		if (K < 9) M.Block(Iron, Dial + Round.RotateVector(FVector(14.6 - Long, 0, .75)), FVector(Long, .45, .35), Dim(White, .55f), 0, Round);
	}

	// ---- the lead that joins it to the great ring, down off the footing and away under the creek
	M.Tube(Metal, { FVector(-26, 14, 22), FVector(-34, 34, 15.4), FVector(-26, 70, 14.4), FVector(-20, 96, 11), FVector(-17, 108, -8), FVector(-16, 122, -40), FVector(-12, 150, -84) }, { 2.4 }, 8, Dim(Dark, 1.5f));
	for (const FVector& P : { FVector(-33, 44, 15.2), FVector(-22, 82, 13.4) }) M.Coil(P, FVector(3, 12, -.6), 2.9, 3, .8, Copper);
}

/** The lost length of the ring, mended with what could be found, on four rollers. Made as it stands at the bottom of the ring, ahead of it by Drop. */
inline void MakeCarriage(FCraft& M)
{
	constexpr double X0 = Drop - 7, X1 = Drop + Deep;
	M.Arc(Iron, -12, 12, Inner + 5.2, Outer - 5.2, X0, X1 - 14, .6, Dim(White, .7f), 4);         // the frame the rollers hang from
	M.Arc(Enamel, -13.6, 13.6, Inner + .4, Outer - .4, X1 - 15, X1, 1.8, White, 3.5);
	for (const double Side : { -1., 1. }) M.Arc(Copper, FMath::Min(Side * 9.8, Side * 14.4), FMath::Max(Side * 9.8, Side * 14.4), Inner - .2, Outer + .2, X1 - 15.6, X1 + .6, .8, Dim(White, .9f), 3);
	M.Arc(Cord, 5, 8.4, Inner - .6, Outer + .6, X1 - 16, X1 + .7, 1, White, 2);
	M.Arc(Iron, -9.7, 9.7, 70.6, 77.4, X1 - .5, X1 + .5, .2, Dim(White, .5f), 4);
	for (const double A : { -9.5, 9.5 })
	{
		const FQuat Out = About(FVector(1, 0, 0), A + 180); // the roller's axle lies along the spoke
		for (const double R : { Inner + 2.6, Outer - 2.6 }) M.Lathe(Iron, { { .05, -2 }, { 3.3, -2 }, { 3.5, -1.2 }, { 3.5, 1.2 }, { 3.3, 2 }, { .05, 2 } }, 12, Dim(White, 1.f), FTransform(Out, Spoke(A, R, Deep + 2.6 + 3.5)));
		M.Tube(Iron, { Spoke(A, Inner, Deep + 6.1), Spoke(A, Outer, Deep + 6.1) }, { 1.1 }, 7, Dim(White, .8f));
	}
	M.Tube(Iron, { Spoke(-6, 68.3, X1 - 1), Spoke(-6, 68.3, X1 + 5), Spoke(-4.4, 68.3, X1 + 7), Spoke(1.4, 68.3, X1 + 7), Spoke(3, 68.3, X1 + 5), Spoke(3, 68.3, X1 - 1) }, { 1. }, 7, White); // something to pull it out by
}

inline void MakeWheel(FCraft& M)
{
	TArray<FVector> Rim;
	for (int32 K = 0; K <= 24; ++K) { const double A = 2 * UE_DOUBLE_PI * (K % 24) / 24; Rim.Add(FVector(0, FMath::Cos(A), FMath::Sin(A)) * 13); }
	M.Tube(Iron, Rim, { 1.3 }, 7, White, false);
	for (int32 K = 0; K < 3; ++K) M.Tube(Iron, { FVector(0, 0, 0), About(FVector(1, 0, 0), 120 * K).RotateVector(FVector(0, 0, 13)) }, { 1.5, 1. }, 7, Dim(White, .9f), false);
	M.Lathe(Copper, { { 3.6, -4 }, { 3.6, 2 }, { 2, 3.2 }, { .05, 3.2 } }, 12, White, FTransform(Endwise));
	M.Lathe(Warm, { { 1.5, 0 }, { 2.1, 2 }, { 1.8, 7 }, { 2.3, 10 }, { 1.2, 12 }, { .05, 12 } }, 10, White, FTransform(Endwise, FVector(0, 0, 13)));
}

/** Made flat, pointing along X from the dial's middle. */
inline void MakeHand(FCraft& M)
{
	M.Lathe(Copper, { { 2.2, .4 }, { 2.2, 2 }, { 1.2, 2.8 }, { .05, 2.8 } }, 10, White);
	M.Tube(Iron, { FVector(-4.5, 0, 1.5), FVector(0, 0, 1.5), FVector(13, 0, 1.4) }, { 1., .8, .25 }, 6, Dim(White, .45f));
}

/** A cupped leaf of glazed plate along Z, with a spine to turn on. Six of them fill the ring like a flower. */
inline void MakePetal(FCraft& M)
{
	constexpr int32 Steps = 9, Round = 10;
	M.Grid(Enamel.Stuff, Round, Steps, true, [&](const int32 I, const int32 J)
	{
		const double T = J / (double)Steps, A = 2 * UE_DOUBLE_PI * (I % Round) / Round;
		const double Half = J == 0 || J == Steps ? .3 : 12.6 * FMath::Sin(UE_DOUBLE_PI * FMath::Pow(float(.06 + .90 * T), 1.25f)) + 1.2;
		const double Y = Half * FMath::Cos(A);
		FPoint Q;
		Q.P = FVector(.9 * FMath::Sin(A) + 2.2 * (Y * Y) / 160 - 2.5 * FMath::Sin(T * UE_DOUBLE_PI) * .4, Y, 19 + 42 * T);
		Q.Out = FVector(FMath::Sin(A), .2 * FMath::Cos(A), 0);
		Q.UV = FVector2D(.2 * T, FMath::Lerp(Enamel.Lo, Enamel.Hi, .5f + .45f * float(FMath::Cos(A))));
		Q.C = Dim(White, float(FMath::Lerp(.72, 1., Ease(T * 1.6))));
		return Q;
	});
	M.Tube(Copper, { FVector(0, 0, 14), FVector(.6, 0, 26), FVector(.4, 0, 46), FVector(.9, 0, 59) }, { 1.9, 1.7, 1.2, .5 }, 7, White);
}

inline void MakeMover(FCraft& M, const int32 Which)
{
	if (Which == Carriage) MakeCarriage(M);
	else if (Which == Wheel) MakeWheel(M);
	else if (Which == Hand) MakeHand(M);
	else MakePetal(M);
}

/** Only light, in the station's frame, apart from the plug's, which rides on the carriage. */
inline void MakeLight(FCraft& M, const int32 Which)
{
	if (Which == Plug) { M.Arc(Glow, -9, 9, 72.5, 75.5, Drop + Deep + .2, Drop + Deep + 1.1, .2, Amber, 3); return; }
	if (Which == Eye)
	{
		M.Lathe(Glow, { { 9.3, 11.5 }, { 8.2, 14.6 }, { 5, 17 }, { .05, 18 } }, 18, Lens, FTransform(Endwise, Hub));
		const FQuat Tilted = About(FVector(0, 1, 0), Lean);
		for (int32 K = 9; K < 13; ++K) { const FQuat Round = Tilted * About(FVector(0, 0, 1), -120 + 20 * K); M.Block(Glow, Dial + Round.RotateVector(FVector(13, 0, .55)), FVector(1.8, .8, .2), Amber, 0, Round); }
		return;
	}
	M.Put(Hub);
	const int32 K = Which - Arc0;
	for (const double Side : { -1., 1. })
	{
		const double From = Break + Side * (Gap + Third * K), To = Break + Side * (Gap + Third * (K + 1));
		M.Arc(Glow, FMath::Min(From, To), FMath::Max(From, To), 72.5, 75.5, Deep + .2, Deep + 1.1, .2, Amber, 4);
	}
}
// <<< craft

// >>> motion
/** How everything stands at one moment of the repair. At 0 it is broken, from Whole on it is mended and still. */
constexpr double Whole = 5.2;
struct FStance
{
	double Along = Parked, In = 0;  // the carriage: degrees round the ring, and how far it has dropped home
	double Turned = 0;              // the crank, degrees
	double Reading = 0;             // the hand, degrees along the scale
	double Petal[Petals] = {};      // degrees each has turned on its spine. 0 lies flat in the ring
	double Light[LightCount] = {};  // what the glow material is given. 0 is dead glass
	double Lamp = 0;                // 0 to 1, and a little over as it catches
};
constexpr double Limp[Petals] = { 74, -38, 97, 21, -66, 118 }; // as the weather left them
constexpr double Set = -24;         // and as the tuner wants them, all alike
constexpr double Rest[LightCount] = { 2.6, 1.9, 1.9, 1.9, 1.9 };
constexpr double Dead = .03;         // unlit glass keeps this much, or it would look like a hole

inline double Part(const double T, const double From, const double To) { return FMath::Clamp((T - From) / (To - From), 0.0, 1.0); }
/** From 0 to 1 with a little swing past the end, standing quite still at both. */
inline double Settle(const double T) { return Ease(T * 1.5) + .11 * FMath::Sin(FMath::Clamp(T * 1.5 - .72, 0.0, .78) / .78 * UE_DOUBLE_PI) * (1 - T); }

inline FStance StanceAt(const double Seconds)
{
	const double T = FMath::Clamp(Seconds, 0.0, Whole);
	FStance S;
	const double Roll = Ease(Part(T, .25, 2.45));
	S.Along = Parked + (Break - Parked) * Roll;
	const double Fall = Part(T, 2.5, 2.7);
	S.In = Drop * (Fall * Fall - .07 * FMath::Sin(Part(T, 2.7, 2.9) * UE_DOUBLE_PI)); // it drops in and knocks once
	S.Turned = -60 * Ease(Part(T, 0, .3)) - 1380 * Roll;                       // slack first. Four turns and it is there, its handle up again
	S.Reading = 46 * Ease(Part(T, .4, 2.3)) + 164 * Settle(Part(T, 2.85, 3.95));
	for (int32 K = 0; K < Petals; ++K) S.Petal[K] = Limp[K] + (Set - Limp[K]) * Settle(Part(T, 2.9 + .11 * K, 4.1 + .11 * K));
	const auto Catch = [T](const double At, const double Hold) { return Hold * (Ease(Part(T, At, At + .22)) + 1.5 * Ease(Part(T, At, At + .2)) * FMath::Square(1 - Part(T, At + .2, At + 1.3))); };
	S.Light[Plug] = Catch(2.7, Rest[Plug]);
	for (int32 K = 0; K < 3; ++K) S.Light[Arc0 + K] = Catch(2.8 + .2 * K, Rest[Arc0 + K]);
	S.Light[Eye] = Catch(3.6, Rest[Eye]);
	S.Lamp = S.Light[Eye] / Rest[Eye];
	return S;
}

/** Where a moving part stands, in the station's frame. */
inline FTransform PlaceOf(const int32 Which, const FStance& S)
{
	if (Which == Carriage) return FTransform(About(FVector(1, 0, 0), S.Along), Hub - FVector(S.In, 0, 0));
	if (Which == Wheel) return FTransform(About(FVector(1, 0, 0), S.Turned), Crank);
	if (Which == Hand) return FTransform(About(FVector(0, 1, 0), Lean) * About(FVector(0, 0, 1), -120 + S.Reading), Dial);
	const int32 K = Which - Petal0;
	return FTransform(About(FVector(1, 0, 0), 60 * K + 30) * About(FVector(0, 0, 1), S.Petal[K]), Hub);
}
// <<< motion

// ---------------------------------------------------------------- into the world

const TCHAR* const Materials[] = { // in the order of EStuff
	TEXT("/Game/Hunt/Relay/Materials/M_RelayCasing.M_RelayCasing"), TEXT("/Game/Hunt/Relay/Materials/M_RelayBronze.M_RelayBronze"),
	TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopStone.M_WorkshopStone"), TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopFrame.M_WorkshopFrame"),
	TEXT("/Game/Hunt/Relay/Materials/M_RelayGlow.M_RelayGlow"),
};
static_assert(UE_ARRAY_COUNT(Materials) == StuffCount);
constexpr float Far = 14000, Small = 4500;      // how far off it, and its little things, are drawn
constexpr double Watching = 7000;               // nobody further off than this needs to see it mend

FTransform SiteAt() { return FTransform(FRotator(0, SiteYaw, 0), Site); }

void BuildSolids(ACalyxClearing* Clearing, USceneComponent* Root)
{
	const bool bAffectNav = ReachNavigation::IsAuthorityNavWorld(Clearing->GetWorld());
	const FTransform Here = SiteAt();
	int32 Count = 0;
	for (const FSolid& S : Solids)
	{
		const FName Name(*FString::Printf(TEXT("SignalSolid%d"), Count++));
		UShapeComponent* C = nullptr;
		if (S.Shape == EShape::Box)
		{
			UBoxComponent* Box = NewObject<UBoxComponent>(Clearing, Name);
			Box->InitBoxExtent(FVector(S.HalfX, S.HalfY, (S.Top - S.Base) * .5));
			C = Box;
		}
		else
		{
			UCapsuleComponent* Post = NewObject<UCapsuleComponent>(Clearing, Name);
			Post->InitCapsuleSize(float(S.HalfX), float((S.Top - S.Base) * .5));
			C = Post;
		}
		C->SetNetAddressable();
		C->SetMobility(EComponentMobility::Static);
		C->SetCollisionProfileName(TEXT("BlockAll"));
		C->CanCharacterStepUpOn = S.bStep ? ECB_Yes : ECB_No;
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(bAffectNav);
		C->SetupAttachment(Root);
		C->SetRelativeLocationAndRotation(Here.TransformPosition(FVector(S.X, S.Y, (S.Base + S.Top) * .5)), FRotator(0, SiteYaw + S.Turn, 0));
		C->RegisterComponent();
	}
	UE_LOG(LogCalyx, Display, TEXT("Reach Signal: %d solids, stand at %s"), Count, *ReachSignalStand().ToCompactString());
}

UStaticMesh* Assemble(UObject* Owner, const FCraft& Craft, UMaterialInterface* const (&Skins)[StuffCount])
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

	TArray<FStaticMaterial> Skin;
	TArray<FVertexInstanceID> Corners;
	for (int32 S = 0; S < StuffCount; ++S)
	{
		const FCraft::FSection& Section = Craft.Sections[S];
		if (!Skins[S] || Section.I.IsEmpty()) continue;
		const FName Slot(*FString::Printf(TEXT("Signal%d"), S));
		const FPolygonGroupID Group = Shape.CreatePolygonGroup();
		Slots[Group] = Slot;
		Skin.Add(FStaticMaterial(Skins[S], Slot));
		Corners.Reset(Section.V.Num());
		for (const FCraft::FVertex& V : Section.V)
		{
			const FVertexID Point = Shape.CreateVertex();
			Positions[Point] = V.P;
			const FVertexInstanceID Corner = Shape.CreateVertexInstance(Point);
			Normals[Corner] = V.N;
			Tangents[Corner] = V.T;
			Sides[Corner] = V.Side;
			Colours[Corner] = FVector4f(V.C.R, V.C.G, V.C.B, V.C.A); // linear. The mesh stores sRGB bytes, which is what these materials read
			UVs.Set(Corner, 0, V.UV);
			Corners.Add(Corner);
		}
		for (int32 K = 0; K + 2 < Section.I.Num(); K += 3)
		{
			const FVertexInstanceID Triangle[3] = { Corners[Section.I[K]], Corners[Section.I[K + 1]], Corners[Section.I[K + 2]] };
			Shape.CreateTriangle(Group, MakeArrayView(Triangle));
		}
	}
	if (Skin.IsEmpty()) return nullptr;
	UStaticMesh* Mesh = NewObject<UStaticMesh>(Owner, NAME_None, RF_Transient);
	Mesh->bSupportRayTracing = false;
	Mesh->SetStaticMaterials(Skin);
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bFastBuild = true; // the only kind a packaged game has
	Params.bCommitMeshDescription = false;
	Params.bMarkPackageDirty = false;
	TArray<const FMeshDescription*> Levels;
	Levels.Add(&Shape);
	return Mesh->BuildFromMeshDescriptions(Levels, Params) ? Mesh : nullptr;
}
} // namespace ReachSignal

FVector ReachSignalStand() { return ReachSignal::SiteAt().TransformPosition(FVector(ReachSignal::Stand.X, ReachSignal::Stand.Y, 0)); }
FVector ReachSignalMarker() { return ReachSignal::Site + FVector(0, 0, ReachSignal::MarkerHeight); }

void BuildReachSignal(ACalyxClearing* Clearing)
{
	USceneComponent* Root = Clearing ? Clearing->GetRootComponent() : nullptr;
	if (!Root || !Clearing->GetWorld() || Clearing->FindComponentByClass<UReachSignalComponent>()) return;
	ReachSignal::BuildSolids(Clearing, Root);
	if (Clearing->IsNetMode(NM_DedicatedServer) || FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))) return;
	UReachSignalComponent* Signal = NewObject<UReachSignalComponent>(Clearing, TEXT("ReachSignal"));
	Signal->SetupAttachment(Root);
	Signal->SetRelativeTransform(ReachSignal::SiteAt());
	Signal->RegisterComponent();
	Signal->Build();
}

void SetReachSignalRestored(ACalyxClearing* Clearing, const bool bRestored, const bool bPlayFirstRepair)
{
	if (UReachSignalComponent* Signal = Clearing ? Clearing->FindComponentByClass<UReachSignalComponent>() : nullptr) Signal->SetRestored(bRestored, bPlayFirstRepair);
}

UReachSignalComponent::UReachSignalComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetMobility(EComponentMobility::Movable);
	SetCanEverAffectNavigation(false);
	SetIsReplicatedByDefault(false);
}

UStaticMeshComponent* UReachSignalComponent::Add(UStaticMesh* Mesh, const bool bMoves, const bool bShadow, const float Cull)
{
	if (!Mesh) return nullptr;
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(GetOwner(), NAME_None, RF_Transient);
	C->SetMobility(bMoves ? EComponentMobility::Movable : EComponentMobility::Static);
	C->SetStaticMesh(Mesh);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->SetCanEverAffectNavigation(false);
	C->SetCastShadow(bShadow);
	if (!bShadow) C->SetAffectDistanceFieldLighting(false);
	C->SetCullDistance(Cull);
	// What stands still may not hang from what moves
	C->SetupAttachment(bMoves ? static_cast<USceneComponent*>(this) : GetOwner()->GetRootComponent());
	if (!bMoves) C->SetRelativeTransform(ReachSignal::SiteAt());
	C->RegisterComponent();
	return C;
}

void UReachSignalComponent::Build()
{
	using namespace ReachSignal;
	if (Body || !GetOwner()) return;
	const double Began = FPlatformTime::Seconds();
	UMaterialInterface* Skins[StuffCount] = {};
	int32 Lacking = 0, Triangles = 0;
	for (int32 S = 0; S < StuffCount; ++S)
	{
		Skins[S] = LoadObject<UMaterialInterface>(nullptr, Materials[S], nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Skins[S]) ++Lacking;
	}
	{
		FCraft Craft(7300);
		MakeBody(Craft);
		Triangles += Craft.Triangles();
		Body = Add(Assemble(this, Craft, Skins), false, true, Far);
	}
	Movers.Init(nullptr, MoverCount);
	UStaticMesh* Leaf = nullptr; // the six petals share one mesh
	for (int32 K = 0; K < MoverCount; ++K)
	{
		UStaticMesh* Mesh = K > Petal0 ? Leaf : nullptr;
		if (K <= Petal0)
		{
			FCraft Craft(7310 + K);
			MakeMover(Craft, K);
			Triangles += Craft.Triangles();
			Mesh = Assemble(this, Craft, Skins);
			if (K == Petal0) Leaf = Mesh;
		}
		const bool bLittle = K == Wheel || K == Hand;
		Movers[K] = Add(Mesh, true, !bLittle, bLittle ? Small : Far);
	}
	Lights.Init(nullptr, LightCount);
	for (int32 K = 0; K < LightCount && Skins[Ember]; ++K)
	{
		UMaterialInterface* Mine[StuffCount] = {};
		Lights[K] = UMaterialInstanceDynamic::Create(Skins[Ember], this);
		Mine[Ember] = Lights[K];
		FCraft Craft(7320 + K);
		MakeLight(Craft, K);
		Triangles += Craft.Triangles();
		UStaticMeshComponent* C = Add(Assemble(this, Craft, Mine), K == Plug, false, Far);
		if (C && K == Plug && Movers[Carriage]) C->AttachToComponent(Movers[Carriage], FAttachmentTransformRules::KeepRelativeTransform); // it rides along
	}

	// The eye's warmth on the petals and on whoever stands there. One small light, off until the station is mended, and it casts nothing
	Lamp = NewObject<UPointLightComponent>(GetOwner(), NAME_None, RF_Transient);
	Lamp->SetMobility(EComponentMobility::Movable);
	Lamp->SetupAttachment(this);
	Lamp->SetRelativeLocation(Hub + FVector(44, 0, 0));
	Lamp->SetUseInverseSquaredFalloff(false); // on the sun's scale, like the camp's
	Lamp->SetLightFalloffExponent(2.f);
	Lamp->SetIntensity(0.f);
	Lamp->SetLightColor(FLinearColor(1.f, .62f, .28f));
	Lamp->SetAttenuationRadius(260.f);
	Lamp->SetSourceRadius(12.f);
	Lamp->SetSpecularScale(.35f);
	Lamp->SetVolumetricScatteringIntensity(0.f);
	Lamp->SetCastShadows(false);
	Lamp->SetAffectGlobalIllumination(false);
	Lamp->SetMaxDrawDistance(3200.f);
	Lamp->SetMaxDistanceFadeRange(900.f);
	Lamp->SetVisibility(false);
	Lamp->RegisterComponent();

	Finish();
	UE_LOG(LogCalyx, Display, TEXT("Reach Signal: %d triangles made in %.0f ms"), Triangles, (FPlatformTime::Seconds() - Began) * 1000);
	if (Lacking) UE_LOG(LogCalyx, Warning, TEXT("Reach Signal: %d borrowed materials missing. Run relay_import.py and workshop_import.py in the editor."), Lacking);
}

bool UReachSignalComponent::IsWatched() const
{
	if (!Body || !GetOwner() || GetOwner()->IsHidden() || !Body->WasRecentlyRendered(.4f)) return false;
	const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	return Viewer && Viewer->PlayerCameraManager && FVector::DistSquared(Viewer->PlayerCameraManager->GetCameraLocation(), ReachSignal::Site) < FMath::Square(ReachSignal::Watching);
}

void UReachSignalComponent::SetRestored(const bool bRestored, const bool bPlay)
{
	if (bRestored == bWhole) return; // already so, or already on its way there
	bWhole = bRestored;
	if (bWhole && bPlay && IsWatched())
	{
		Clock = 0;
		SetComponentTickEnabled(true);
	}
	else Finish();
}

void UReachSignalComponent::Finish()
{
	SetComponentTickEnabled(false);
	Pose(bWhole ? ReachSignal::Whole : 0);
}

void UReachSignalComponent::Pose(const double Seconds)
{
	using namespace ReachSignal;
	const FStance S = StanceAt(Seconds);
	for (int32 K = 0; K < Movers.Num(); ++K) if (Movers[K]) Movers[K]->SetRelativeTransform(PlaceOf(K, S));
	for (int32 K = 0; K < Lights.Num(); ++K) if (Lights[K]) Lights[K]->SetScalarParameterValue(TEXT("Glow"), float(FMath::Max(S.Light[K], Dead)));
	if (!Lamp) return;
	Lamp->SetIntensity(float(1.4 * S.Lamp));
	Lamp->SetVisibility(S.Lamp > 0);
}

void UReachSignalComponent::TickComponent(const float Dt, const ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	Clock += Dt;
	if (Clock >= ReachSignal::Whole || !IsWatched()) Finish(); // turned away or gone: it is simply mended when they look again
	else Pose(Clock);
}
