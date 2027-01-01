// Tools and patrol gear. The builder is a small copy of the one in SunreachCamp.cpp, which keeps its own to itself. See people.md.
#include "SunreachProps.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace SunreachKit
{
enum EStuff : int32 { Frame, Cloth, Sway, Ember, StuffCount };
const TCHAR* const Materials[StuffCount] = {
	TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopFrame.M_WorkshopFrame"),
	TEXT("/Game/Hunt/Workshop/Materials/M_WorkshopCloth.M_WorkshopCloth"),
	TEXT("/Game/Hunt/Relay/Materials/M_RelayCloth.M_RelayCloth"), // vertex alpha is how far it sways
	TEXT("/Game/Hunt/Relay/Materials/M_RelayGlow.M_RelayGlow"),
};

/** One row of a texture sheet, as in SunreachCamp.cpp. U runs along the grain and repeats every Span cm. */
struct FBand { EStuff Stuff; float Lo, Hi, Span; };
const FBand Warm = { Frame, .226f, .343f, 130.f }, Rope = { Frame, .411f, .464f, 34.f }, Copper = { Frame, .661f, .729f, 110.f }, Iron = { Frame, .739f, .777f, 80.f },
	Leather = { Frame, .863f, .902f, 110.f }, Clay = { Frame, .909f, .934f, 60.f }, Ochre = { Cloth, .150f, .225f, 250.f }, Teal = { Cloth, .385f, .428f, 250.f }, Glow = { Ember, 0.f, 1.f, 100.f };

using FTint = FLinearColor;
const FTint White(.98f, .98f, .98f), Worn(.74f, .72f, .70f), Dark(.46f, .43f, .41f), Rust(.66f, .17f, .10f), Cream(.98f, .97f, .92f), Relay(.16f, .52f, .48f);

struct FSpot
{
	FVector P = FVector::ZeroVector;
	FVector Out = FVector::UpVector;  // roughly away from the surface. Decides which way it faces
	FVector2D UV = FVector2D::ZeroVector;
	FTint C = White;
	FVector N = FVector::ZeroVector;  // zero: worked out from the neighbours
};

class FKit
{
public:
	struct FVertex { FVector3f P, N, T; float Side; FVector2f UV; FTint C; };
	struct FSection { TArray<FVertex> V; TArray<int32> I; };
	FSection Sections[StuffCount];
	FTransform Into;
	float Seed = .37f;

	explicit FKit(const FTransform& In = FTransform::Identity) : Into(In) {}
	float Next() { Seed = FMath::Frac(Seed + .618f); return Seed; } // where on its strip a piece begins

	/** A sheet of NU by NV cells. bLoop joins the last column to the first. */
	void Grid(const EStuff Stuff, const int32 NU, const int32 NV, const bool bLoop, TFunctionRef<FSpot(int32, int32)> Make)
	{
		const int32 Wide = NU + 1, Num = Wide * (NV + 1);
		TArray<FSpot> Q;
		TArray<FVector> Sum;
		Q.Reserve(Num);
		Sum.Init(FVector::ZeroVector, Num);
		for (int32 J = 0; J <= NV; ++J)
			for (int32 I = 0; I <= NU; ++I)
			{
				FSpot P = Make(I, J);
				P.P = Into.TransformPosition(P.P);
				P.Out = Into.TransformVectorNoScale(P.Out);
				if (!P.N.IsZero()) P.N = Into.TransformVectorNoScale(P.N);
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
			for (int32 J = 0; J <= NV; ++J) Sum[J * Wide] = Sum[J * Wide + NU] = Sum[J * Wide] + Sum[J * Wide + NU];
		const double Flip = Facing < 0 ? -1 : 1;

		FSection& S = Sections[Stuff];
		const int32 First = S.V.Num();
		for (int32 J = 0; J <= NV; ++J)
			for (int32 I = 0; I <= NU; ++I)
			{
				const int32 K = J * Wide + I;
				const FSpot& P = Q[K];
				const FVector N = (P.N.IsZero() ? Sum[K] * Flip : P.N).GetSafeNormal(UE_SMALL_NUMBER, P.Out.GetSafeNormal());
				const FSpot &L = Q[K - (I > 0 ? 1 : 0)], &R = Q[K + (I < NU ? 1 : 0)], &U = Q[K - (J > 0 ? Wide : 0)], &D = Q[K + (J < NV ? Wide : 0)];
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
				S.V.Add({ FVector3f(P.P), FVector3f(N), FVector3f(T), (FVector::CrossProduct(N, T) | B) < 0 ? -1.f : 1.f, FVector2f(P.UV), P.C });
			}
		const auto Triangle = [&](const int32 A, const int32 B, const int32 C)
		{
			if (FVector::CrossProduct(Q[B].P - Q[A].P, Q[C].P - Q[A].P).SizeSquared() < 1e-8) return; // fans and points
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

	/** A strip that follows Line from row to row. At puts a point of it, and a direction, on the piece at step I. Corners sharper than about 50 degrees stay sharp. */
	void Sweep(const FBand& B, const TArray<FVector2D>& Line, const int32 Steps, const bool bLoop, const double Round, const FTint& Tint, TFunctionRef<FVector(int32, const FVector2D&, bool)> At)
	{
		const double U0 = Next(), Turns = bLoop ? FMath::Max(1, FMath::RoundToInt32(Round / B.Span)) : Round / B.Span; // a closed piece has to meet itself
		const auto Normal = [&Line](const int32 K) { const FVector2D D = Line[K + 1] - Line[K]; return FVector2D(D.Y, -D.X).GetSafeNormal(); };
		double Run = 0;
		for (int32 K = 0; K + 1 < Line.Num(); ++K)
		{
			const double Long = (Line[K + 1] - Line[K]).Size();
			if (Long < .01) continue;
			const FVector2D Mine = Normal(K);
			FVector2D Ends[2] = { Mine, Mine };
			if (K > 0) { const FVector2D Other = Normal(K - 1); if ((Mine | Other) > .6) Ends[0] = (Mine + Other).GetSafeNormal(); }
			if (K + 2 < Line.Num()) { const FVector2D Other = Normal(K + 1); if ((Mine | Other) > .6) Ends[1] = (Mine + Other).GetSafeNormal(); }
			const double Room = B.Hi - B.Lo, Take = FMath::Min(Long / B.Span, Room), From = B.Lo + (Room - Take) * FMath::Frac(Run * .31);
			Run += Long;
			Grid(B.Stuff, Steps, 1, bLoop, [&](const int32 I, const int32 J)
			{
				const int32 Step = bLoop ? I % Steps : I;
				FSpot Q;
				Q.P = At(Step, Line[K + J], false);
				Q.N = Q.Out = At(Step, Ends[J], true);
				Q.UV = FVector2D(U0 + Turns * I / Steps, From + Take * (1 - J));
				Q.C = Tint;
				return Q;
			});
		}
	}

	/** Turned round Axis from Foot. Line is radius and height, from the foot up, and then down the inside if there is one. */
	void Lathe(const FBand& B, const TArray<FVector2D>& Line, const int32 Sides, const FTint& Tint, const FVector& Foot, const FVector& Axis)
	{
		double Widest = 0;
		for (const FVector2D& L : Line) Widest = FMath::Max(Widest, L.X);
		const FVector Up = Axis.GetSafeNormal();
		FVector X, Y;
		Up.FindBestAxisVectors(X, Y);
		Sweep(B, Line, Sides, true, UE_TWO_PI * Widest, Tint, [&](const int32 I, const FVector2D& L, const bool bWay)
		{
			const double A = UE_TWO_PI * I / Sides;
			return (bWay ? FVector::ZeroVector : Foot) + (X * FMath::Cos(A) + Y * FMath::Sin(A)) * L.X + Up * L.Y;
		});
	}

	/** A strap round the body: a rounded box of Half about Centre, from Low to High, Thick outwards. */
	void Hoop(const FBand& B, const FVector2D& Centre, const FVector2D& Half, const double Low, const double High, const double Thick, const FTint& Tint)
	{
		constexpr int32 Steps = 32;
		Sweep(B, { { 0, Low }, { Thick * .7, Low }, { Thick, Low + Thick * .4 }, { Thick, High - Thick * .4 }, { Thick * .7, High }, { 0, High } }, Steps, true, UE_PI * (Half.X + Half.Y), Tint, [&](const int32 I, const FVector2D& L, const bool bWay)
		{
			const double A = UE_TWO_PI * I / Steps, C = FMath::Cos(A), S = FMath::Sin(A), R = FMath::Pow(FMath::Pow(FMath::Abs(C), 2.6) + FMath::Pow(FMath::Abs(S), 2.6), -1 / 2.6);
			const FVector Out = FVector(C * Half.Y, S * Half.X, 0).GetSafeNormal();
			if (bWay) return Out * L.X + FVector(0, 0, L.Y);
			return FVector(Centre.X + C * R * Half.X, Centre.Y + S * R * Half.Y, L.Y) + Out * L.X;
		});
	}

	/** A stiff hide curved about a line from CentreTop to CentreLow. Angles are degrees from straight ahead, positive to the left. Its inner edge goes from FromTop to FromLow. */
	void Leaf(const FBand& B, const FVector2D& CentreTop, const FVector2D& CentreLow, const double FromTop, const double FromLow, const double To, const double Top, const double Low, const double RadiusTop, const double RadiusLow, const double Thick, const FTint& Tint)
	{
		constexpr int32 Wide = 12, Long = 5;
		const auto Way = [&](const double U, const double V) { const double A = FMath::DegreesToRadians(FMath::Lerp(FMath::Lerp(FromTop, FromLow, V), To, U)); return FVector(FMath::Sin(A), FMath::Cos(A), 0); };
		const auto On = [&](const double U, const double V, const double Off)
		{
			const double Cut = 5 * FMath::Pow(FMath::Abs(2 * U - 1), 3) * V; // the lower corners are rounded off
			return FVector(FMath::Lerp(CentreTop, CentreLow, V), FMath::Lerp(Top, Low, V) + Cut) + Way(U, V) * (FMath::Lerp(RadiusTop, RadiusLow, V) + Off);
		};
		const double U0 = Next();
		for (const double Skin : { 1., 0. })
			Grid(B.Stuff, Wide, Long, false, [&](const int32 I, const int32 J)
			{
				const double U = double(I) / Wide, V = double(J) / Long;
				FSpot Q;
				Q.P = On(U, V, Skin * Thick);
				Q.Out = Way(U, V) * (Skin * 2 - 1);
				Q.UV = FVector2D(U0 + V * (Top - Low) / B.Span, B.Lo + (B.Hi - B.Lo) * (.06 + .88 * U)); // the hide runs downwards
				const float Used = float(1 - .30 * V * (1 - FMath::Abs(2 * U - 1)) - .45 * (1 - Skin)); // dark with use in the middle
				Q.C = FTint(Tint.R * Used, Tint.G * Used, Tint.B * Used);
				return Q;
			});
		// A rolled hem closes the edge.
		TArray<FVector> Hem;
		for (int32 K = 0; K <= Long; ++K) Hem.Add(On(0, double(K) / Long, Thick / 2));
		for (int32 K = 1; K <= Wide; ++K) Hem.Add(On(double(K) / Wide, 1, Thick / 2));
		for (int32 K = Long - 1; K >= 0; --K) Hem.Add(On(1, double(K) / Long, Thick / 2));
		for (int32 K = Wide - 1; K >= 0; --K) Hem.Add(On(double(K) / Wide, 0, Thick / 2));
		Tube(B, Hem, { Thick * .75 }, 5, FTint(Tint.R * .7f, Tint.G * .7f, Tint.B * .7f));
	}

	/** A round bar along a path. The grain runs along it. The last radius holds for the rest of the way. */
	void Tube(const FBand& B, const TArray<FVector>& Path, const TArray<double>& Radii, const int32 Sides, const FTint& Tint)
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
		const double U0 = Next(), Room = B.Hi - B.Lo, Take = FMath::Min(UE_TWO_PI * Radius(0) / B.Span, Room), V0 = B.Lo + (Room - Take) * Next();
		const auto Spoke = [&](const int32 I, const int32 K)
		{
			const double A = UE_TWO_PI * (I % Sides) / Sides;
			return Side[K] * FMath::Cos(A) + FVector::CrossProduct(Along[K], Side[K]) * FMath::Sin(A);
		};
		Grid(B.Stuff, Sides, Last, true, [&](const int32 I, const int32 K)
		{
			FSpot Q;
			Q.N = Q.Out = Spoke(I, K);
			Q.P = Path[K] + Q.N * Radius(K);
			Q.UV = FVector2D(U0 + Length[K] / B.Span, V0 + Take * I / Sides);
			Q.C = Tint;
			return Q;
		});
		for (const int32 K : { 0, Last })
		{
			if (Radius(K) < .5) continue;
			const FVector Out = Along[K] * (K ? 1. : -1.);
			const double Fit = FMath::Min(1. / B.Span, Room * .48 / Radius(K));
			Grid(B.Stuff, Sides, 1, true, [&](const int32 I, const int32 J)
			{
				const double A = UE_TWO_PI * (I % Sides) / Sides, R = J * Radius(K);
				FSpot Q;
				Q.N = Q.Out = Out;
				Q.P = Path[K] + Spoke(I, K) * R;
				Q.UV = FVector2D(U0 + FMath::Cos(A) * R * Fit, (B.Lo + B.Hi) * .5 + FMath::Sin(A) * R * Fit);
				Q.C = Tint;
				return Q;
			});
		}
	}

	/** A block with its upper and lower edges taken off. X points along Along, Z stays as upright as that allows. */
	void Block(const FBand& B, const FVector& Centre, const FVector& Half, const FTint& Tint, const double Edge, const FVector& Along)
	{
		const FQuat Turn = FRotationMatrix::MakeFromXZ(Along, FMath::Abs(Along.GetSafeNormal().Z) > .9 ? FVector::ForwardVector : FVector::UpVector).ToQuat();
		const double E = FMath::Min(Edge, Half.GetMin() * .45);
		// Eight sides with the corners cut, drawn in at both ends.
		const FVector2D Ring[8] = { { Half.X, Half.Y - E }, { Half.X - E, Half.Y }, { E - Half.X, Half.Y }, { -Half.X, Half.Y - E }, { -Half.X, E - Half.Y }, { E - Half.X, -Half.Y }, { Half.X - E, -Half.Y }, { Half.X, E - Half.Y } };
		const double U0 = Next(), Fit = FMath::Min(1. / B.Span, (B.Hi - B.Lo) * .48 / FMath::Max(Half.Y, Half.Z));
		const FVector2D Rows[4] = { { E, -Half.Z }, { 0, E - Half.Z }, { 0, Half.Z - E }, { E, Half.Z } };
		const auto On = [&](const int32 I, const int32 Row)
		{
			const FVector2D P = Ring[I % 8], In(FMath::Sign(P.X) * Rows[Row].X, FMath::Sign(P.Y) * Rows[Row].X);
			return FVector(P - In, Rows[Row].Y);
		};
		const auto Face = [&](const FVector& P, const FVector& Out, const bool bFlat)
		{
			FSpot Q;
			Q.P = Centre + Turn.RotateVector(P);
			Q.N = Q.Out = Turn.RotateVector(Out).GetSafeNormal();
			Q.UV = FVector2D(U0 + (P.X + (bFlat ? 0 : P.Y)) * Fit, (B.Lo + B.Hi) * .5 + (bFlat ? P.Y : P.Z) * Fit);
			Q.C = Tint;
			return Q;
		};
		for (int32 K = 0; K < 8; ++K)
			for (int32 Row = 0; Row < 3; ++Row)
			{
				const FVector2D D = Ring[(K + 1) % 8] - Ring[K];
				const FVector Out = FVector(D.Y, -D.X, 0).GetSafeNormal() * ((D.Y * Ring[K].X - D.X * Ring[K].Y) < 0 ? -1. : 1.) + FVector(0, 0, Row - 1.);
				Grid(B.Stuff, 1, 1, false, [&](const int32 I, const int32 J) { return Face(On(K + I, Row + J), Out, false); });
			}
		for (const int32 Row : { 0, 3 })
			Grid(B.Stuff, 8, 1, true, [&](const int32 I, const int32 J) { return Face(J ? On(I, Row) : FVector(0, 0, Rows[Row].Y), FVector(0, 0, Row ? 1 : -1), true); });
	}

	/** A streamer with two tails. Its hem is on a pole along X, it flies towards -Z. Only this moves by itself. */
	void Pennant(const double From, const double To, const double Long, const FTint& Tint, const FTint& Hem)
	{
		for (const double Half : { -1., 1. })
			Grid(Sway, 3, 8, false, [&](const int32 I, const int32 J)
			{
				const double V = J / 8., Tail = FMath::Max(V - .55, 0.) / .45, Mid = (From + To) / 2, Wide = (To - From) / 2;
				const double Inner = Tail * .55, Outer = 1 - .25 * V - .12 * Tail, A = FMath::Lerp(Inner, FMath::Max(Outer, Inner + .04), I / 3.);
				FSpot Q;
				Q.P = FVector(Mid + Half * Wide * A - 5 * V * V, 1.6 * FMath::Sin(V * 5) * V, -1.2 - Long * V);
				Q.N = Q.Out = FVector(0, 1, 0);
				Q.UV = FVector2D(.704 + .02 * A * Half, .72 + .10 * V);
				Q.C = J >= 7 || J == 0 ? Hem : Tint;
				Q.C.A = float(.24 * V);
				return Q;
			});
	}
};

UStaticMesh* Assemble(UObject* Owner, const TCHAR* Name, const FKit& Kit)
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
		const FKit::FSection& Section = Kit.Sections[S];
		if (Section.I.IsEmpty()) continue;
		UMaterialInterface* Skin = LoadObject<UMaterialInterface>(nullptr, Materials[S], nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Skin) continue;
		const FName Slot(*FString::Printf(TEXT("People%d"), S));
		const FPolygonGroupID Group = Shape.CreatePolygonGroup();
		Slots[Group] = Slot;
		Skins.Add(FStaticMaterial(Skin, Slot));
		TArray<FVertexInstanceID> Corners;
		Corners.Reserve(Section.V.Num());
		for (const FKit::FVertex& V : Section.V)
		{
			const FVertexID Point = Shape.CreateVertex();
			Positions[Point] = V.P;
			const FVertexInstanceID Corner = Shape.CreateVertexInstance(Point);
			Normals[Corner] = V.N;
			Tangents[Corner] = V.T;
			Sides[Corner] = V.Side;
			Colours[Corner] = FVector4f(V.C.R, V.C.G, V.C.B, V.C.A);
			UVs.Set(Corner, 0, V.UV);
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

// check/people_check.py reads the shapes below: one call on one line, plain numbers, S is 1 on the left and -1 on the right.
// >>> shapes
void MakeHammer(FKit& M)
{
	M.Tube(Warm, { { -11.5, 0, 0 }, { -9, 0, 0 }, { 4, 0, 0 }, { 15, 0, 0 }, { 28.4, 0, 0 } }, { 1.15, 1.5, 1.3, 1.05, 1.25 }, 9, White);
	M.Tube(Leather, { { -7.5, 0, 0 }, { 6, 0, 0 } }, { 1.65, 1.5 }, 9, Worn);
	M.Block(Iron, FVector(27, 0, -0.3), FVector(2.3, 2.2, 2.9), White, 0.5, FVector(1, 0, 0));
	M.Lathe(Iron, { { 0.05, -4.6 }, { 2.2, -4.6 }, { 2.75, -4.1 }, { 2.75, -3.0 }, { 2.0, -2.4 } }, 12, White, FVector(27, 0, 0), FVector(0, 0, 1));
	M.Block(Iron, FVector(27, 0, 3.9), FVector(2.2, 1.2, 1.5), White, 0.5, FVector(1, 0, 0));
	M.Block(Iron, FVector(27, 0, 5.7), FVector(2.1, 0.6, 0.8), White, 0.25, FVector(1, 0, 0));
	M.Lathe(Copper, { { 1.2, 0 }, { 1.65, 0.2 }, { 1.65, 1.9 }, { 1.2, 2.1 } }, 10, White, FVector(20.6, 0, 0), FVector(1, 0, 0));
}
void MakeTongs(FKit& M)
{
	M.Tube(Iron, { { -15, 1.5, 0 }, { -6, 1.1, 0 }, { 6, 1.0, 0 }, { 17, 1.6, 0.3 }, { 23, 0, 0.5 }, { 27, -2.6, 0.2 }, { 31, -3.1, 0 }, { 34.5, -2.7, 0 } }, { 0.6, 0.65, 0.65, 0.7, 0.85, 0.8, 0.75, 0.55 }, 6, White);
	M.Tube(Iron, { { -15, -1.5, 0 }, { -6, -1.1, 0 }, { 6, -1.0, 0 }, { 17, -1.6, -0.3 }, { 23, 0, -0.5 }, { 27, 2.6, -0.2 }, { 31, 3.1, 0 }, { 34.5, 2.7, 0 } }, { 0.6, 0.65, 0.65, 0.7, 0.85, 0.8, 0.75, 0.55 }, 6, White);
	M.Lathe(Copper, { { 0.05, -1.7 }, { 1.3, -1.5 }, { 1.3, 1.5 }, { 0.05, 1.7 } }, 9, White, FVector(23, 0, 0), FVector(0, 0, 1));
	M.Tube(Leather, { { -12, 1.4, 0 }, { -5, 1.1, 0 } }, { 0.95 }, 7, Worn);
	M.Tube(Leather, { { -12, -1.4, 0 }, { -5, -1.1, 0 } }, { 0.95 }, 7, Worn);
}
void MakeCollar(FKit& M)
{
	M.Lathe(Copper, { { 6.2, -2.2 }, { 7.2, -2.2 }, { 7.4, -2.0 }, { 7.4, 2.0 }, { 7.2, 2.2 }, { 6.2, 2.2 }, { 6.2, -2.2 } }, 28, White, FVector(0, 0, 0), FVector(0, 0, 1));
	M.Lathe(Iron, { { 0.9, 0 }, { 0.6, 0.25 }, { 0.05, 0.3 } }, 8, White, FVector(7.35, 0, 0), FVector(1, 0, 0));
	M.Lathe(Iron, { { 0.9, 0 }, { 0.6, 0.25 }, { 0.05, 0.3 } }, 8, White, FVector(-3.675, 6.365, 0), FVector(-0.5, 0.866, 0));
	M.Lathe(Iron, { { 0.9, 0 }, { 0.6, 0.25 }, { 0.05, 0.3 } }, 8, White, FVector(-3.675, -6.365, 0), FVector(-0.5, -0.866, 0));
}
void MakeToolBelt(FKit& M)
{
	M.Hoop(Leather, FVector2D(0, 2), FVector2D(23, 16.6), 97, 102, 0.9, Worn);
	M.Block(Copper, FVector(0, 19.7, 99.5), FVector(3.4, 0.6, 3.1), White, 0.4, FVector(1, 0, 0));
	M.Block(Iron, FVector(0, 20.3, 99.5), FVector(1.9, 0.4, 1.7), Dark, 0.25, FVector(1, 0, 0));
	M.Block(Leather, FVector(-15, -15.5, 93), FVector(5.6, 3.0, 6.4), Worn, 1.3, FVector(1, 0.22, 0));
	M.Block(Leather, FVector(-15.5, -17.4, 96.2), FVector(6.0, 1.6, 3.6), Dark, 0.7, FVector(1, 0.22, 0));
	M.Lathe(Copper, { { 0.9, 0 }, { 0.6, 0.5 }, { 0.05, 0.6 } }, 8, White, FVector(-16, -18.9, 94.6), FVector(0.2, -1, 0));
	M.Tube(Ochre, { { -6, -18.5, 99 }, { 7, -18.9, 99 }, { 20, -17, 99 } }, { 3.3 }, 11, Worn);
	M.Tube(Leather, { { 0, -18.7, 99 }, { 1.6, -18.75, 99 } }, { 3.65 }, 11, Dark);
	M.Tube(Leather, { { 13, -18.0, 99 }, { 14.6, -17.8, 99 } }, { 3.65 }, 11, Dark);
	M.Tube(Iron, { { 18.5, -19.5, 94 }, { 18.3, -19.3, 82 } }, { 0.75, 0.65 }, 6, White);
	M.Lathe(Iron, { { 1.4, -0.7 }, { 2.4, -0.7 }, { 2.4, 0.7 }, { 1.4, 0.7 }, { 1.4, -0.7 } }, 10, White, FVector(18.3, -19.2, 80), FVector(0.3, 1, 0));
}
void MakeApronLeaf(FKit& M, const double S)
{
	M.Leaf(Leather, FVector2D(S * 7.5, 2.5), FVector2D(S * 11, 2.6), S * -27, S * -46, S * 78, 98, 44, 16.6, 11.8, 0.6, Worn);
	M.Hoop(Leather, FVector2D(S * 11.55, 4.5), FVector2D(7.8, 9.6), 60.8, 63.2, 0.6, Dark);
	M.Lathe(Copper, { { 0.05, 0.9 }, { 1.0, 0.8 }, { 1.2, 0 } }, 9, White, FVector(S * 19.7, 14.2, 90), FVector(S * 0.7, 0.7, 0));
	M.Lathe(Copper, { { 0.05, 0.9 }, { 1.0, 0.8 }, { 1.2, 0 } }, 9, White, FVector(S * 19.7, 12.5, 62), FVector(S * 0.7, 0.7, 0));
}
void MakeStaff(FKit& M)
{
	M.Tube(Warm, { { -112, 0, 0 }, { -60, 0.5, 0.3 }, { -10, 0, 0 }, { 35, -0.4, 0.3 }, { 87, 0, 0 } }, { 1.75, 1.7, 1.55, 1.5, 1.45 }, 9, White);
	M.Lathe(Iron, { { 0.05, -118 }, { 0.9, -117.4 }, { 1.7, -114 }, { 2.2, -109 }, { 2.2, -105 }, { 1.7, -104.4 } }, 10, White, FVector(0, 0, 0), FVector(1, 0, 0));
	M.Tube(Leather, { { -13, 0, 0 }, { 13, -0.2, 0.1 } }, { 1.8 }, 9, Worn);
	M.Lathe(Rope, { { 1.6, 13 }, { 2.2, 13.4 }, { 2.2, 15.4 }, { 1.6, 15.8 } }, 9, White, FVector(0, 0, 0), FVector(1, 0, 0));
	M.Lathe(Copper, { { 1.5, 83 }, { 2.3, 83.5 }, { 2.3, 87 }, { 1.3, 89 }, { 0.05, 89 } }, 10, White, FVector(0, 0, 0), FVector(1, 0, 0));
	M.Tube(Copper, { { 107.1, 5.3, 0 }, { 102.4, 9.5, 0 }, { 96.2, 10.3, 0 }, { 90.6, 7.4, 0 }, { 87.7, 1.8, 0 }, { 88.5, -4.4, 0 }, { 92.8, -9.1, 0 }, { 98.9, -10.5, 0 }, { 104.0, -8.6, 0 } }, { 0.6, 1.15, 1.3, 1.35, 1.4, 1.35, 1.3, 1.15, 0.6 }, 8, White);
	M.Tube(Iron, { { 88, 0, 0 }, { 96, 0, 0 } }, { 0.5 }, 6, White);
	M.Lathe(Glow, { { 0.05, 95.4 }, { 1.4, 96.2 }, { 2.0, 98 }, { 1.4, 99.8 }, { 0.05, 100.6 } }, 10, Relay, FVector(0, 0, 0), FVector(1, 0, 0));
	M.Pennant(65, 81, 40, Rust, Cream);
	M.Lathe(Rope, { { 1.5, 80.4 }, { 2.0, 80.7 }, { 2.0, 82.0 }, { 1.5, 82.3 } }, 9, White, FVector(0, 0, 0), FVector(1, 0, 0));
	M.Lathe(Rope, { { 1.5, 63.9 }, { 2.0, 64.2 }, { 2.0, 65.5 }, { 1.5, 65.8 } }, 9, White, FVector(0, 0, 0), FVector(1, 0, 0));
}
void MakeSignalHorn(FKit& M)
{
	M.Tube(Clay, { { -3, -19.5, 98 }, { 3, -21.5, 93 }, { 9, -22, 91 }, { 15, -21, 93.5 }, { 18.5, -19.5, 98.5 } }, { 0.9, 1.5, 2.3, 3.2, 4.4 }, 12, Cream);
	M.Tube(Copper, { { 17.9, -19.8, 97.6 }, { 18.7, -19.4, 98.8 } }, { 4.5, 4.8 }, 12, White);
	M.Tube(Copper, { { -3.6, -19.3, 98.6 }, { -2, -19.9, 97.1 } }, { 1.3, 1.25 }, 9, White);
	M.Tube(Leather, { { 0.5, -20.6, 95.1 }, { 1, -19.6, 99 }, { 1.5, -17.5, 103 } }, { 0.55 }, 5, Dark);
	M.Tube(Leather, { { 14.5, -21, 93.6 }, { 14.5, -19.4, 99 }, { 14, -17, 103 } }, { 0.55 }, 5, Dark);
}
void MakeBedroll(FKit& M)
{
	M.Tube(Teal, { { -18.5, -19, 119 }, { -7, -19.4, 119 }, { 7, -19.4, 119 }, { 18.5, -19, 119 } }, { 6.3, 6.7, 6.7, 6.3 }, 14, Worn);
	M.Tube(Ochre, { { -19, -19, 119 }, { 19, -19, 119 } }, { 3.6 }, 12, Worn);
	M.Tube(Leather, { { -12.8, -19.3, 119 }, { -10.4, -19.3, 119 } }, { 7.0 }, 14, Dark);
	M.Tube(Leather, { { 10.4, -19.3, 119 }, { 12.8, -19.3, 119 } }, { 7.0 }, 14, Dark);
}
// <<< shapes
}

namespace SunreachProps
{
using namespace SunreachKit;
UStaticMesh* Hammer(UObject* Owner) { FKit M; MakeHammer(M); return Assemble(Owner, TEXT("PeopleHammer"), M); }
UStaticMesh* Tongs(UObject* Owner) { FKit M; MakeTongs(M); return Assemble(Owner, TEXT("PeopleTongs"), M); }
UStaticMesh* Collar(UObject* Owner) { FKit M; MakeCollar(M); return Assemble(Owner, TEXT("PeopleCollar"), M); }
UStaticMesh* ToolBelt(UObject* Owner, const FTransform& Into) { FKit M(Into); MakeToolBelt(M); return Assemble(Owner, TEXT("PeopleBelt"), M); }
UStaticMesh* ApronLeaf(UObject* Owner, const bool bLeft, const FTransform& Into) { FKit M(Into); MakeApronLeaf(M, bLeft ? 1 : -1); return Assemble(Owner, bLeft ? TEXT("PeopleApronL") : TEXT("PeopleApronR"), M); }
UStaticMesh* Staff(UObject* Owner) { FKit M; MakeStaff(M); return Assemble(Owner, TEXT("PeopleStaff"), M); }
UStaticMesh* SignalHorn(UObject* Owner, const FTransform& Into) { FKit M(Into); MakeSignalHorn(M); return Assemble(Owner, TEXT("PeopleHorn"), M); }
UStaticMesh* Bedroll(UObject* Owner, const FTransform& Into) { FKit M(Into); MakeBedroll(M); return Assemble(Owner, TEXT("PeopleBedroll"), M); }
}
