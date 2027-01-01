// The valley beyond the first region: its ground data, the plain shapes that mark its landmarks, and what is drawn of both.
// Collision is in ReachTraversal.cpp. See design/valley.md.
#include "CalyxValley.h"
#include "Calyx.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

namespace Valley
{
namespace
{
struct FData
{
	TArray<uint8> Bytes;
	FMap Map;
	TArray<FRoad> Roads;
	TArray<FWall> Walls;
	uint32 Stamp = 0;

	FData()
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("CalyxNoValley"))) return; // what the game costs without this ground, for check_perf.py and server memory
		const FString Path = FPaths::ProjectContentDir() / TEXT("Hunt/Valley/Valley.ground");
		int64 At = 0;
		auto Take = [this, &At](const int64 Size) -> const uint8*
		{
			if (Size < 0 || At + Size > Bytes.Num()) return nullptr;
			const uint8* Here = Bytes.GetData() + At;
			At += Size;
			return Here;
		};
		auto Number = [&Take]() { int32 N = -1; if (const uint8* B = Take(4)) FMemory::Memcpy(&N, B, 4); return N; };
		constexpr int64 Nodes = (int64)Cols * Rows;
		const bool bRead = FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent);
		const uint8* Magic = bRead ? Take(4) : nullptr;
		if (!Magic || FMemory::Memcmp(Magic, "VLY1", 4) != 0 || Number() != Cols || Number() != Rows)
		{
			UE_LOG(LogCalyx, Error, TEXT("Valley: %s is missing or has another size. Run scripts/valley_ground.py. Only the first region is open."), *Path);
			return;
		}
		FMap Read;
		const uint8* Heights = Take(Nodes * 2);
		Read.Edge = (const int8*)Take(Nodes);
		Read.Road = Take(Nodes);
		auto Point = [&Take]() { float P[2] = {}; if (const uint8* B = Take(8)) FMemory::Memcpy(P, B, 8); return FVector2D(P[0], P[1]); };
		const int32 RoadCount = Number();
		for (int32 I = 0; I < RoadCount && I < 64; ++I)
		{
			const uint8* Name = Take(32);
			if (!Name) break;
			FRoad& R = Roads.AddDefaulted_GetRef();
			for (int32 K = 0; K < 32 && Name[K]; ++K) R.Name.AppendChar((TCHAR)Name[K]);
			R.bLate = Number() != 0;
			const int32 Count = FMath::Clamp(Number(), 0, 4096);
			for (int32 K = 0; K < Count; ++K) R.Points.Add(Point());
		}
		const int32 WallCount = Number();
		for (int32 I = 0; I < WallCount && I < 4096; ++I) { FWall W; W.A = Point(); W.B = Point(); Walls.Add(W); }
		if (!Heights || !Read.Edge || !Read.Road || At != Bytes.Num() || WallCount < 1)
		{
			Roads.Reset(); Walls.Reset();
			UE_LOG(LogCalyx, Error, TEXT("Valley: %s is cut short. Run scripts/valley_ground.py. Only the first region is open."), *Path);
			return;
		}
		Read.Z = (const uint16*)Heights; // 12 bytes into an aligned block
		Map = Read;
		Stamp = FCrc::MemCrc32(Bytes.GetData(), Bytes.Num());
	}
};
const FData& Data() { static const FData D; return D; }
}

const FMap& Map() { return Data().Map; }
const TArray<FRoad>& Roads() { return Data().Roads; }
const TArray<FWall>& Walls() { return Data().Walls; }
uint32 Stamp() { return Data().Stamp; }
/** The walls stand 5 m out on the bank, and their inner face is 40 cm nearer. */
bool Contains(const FVector2D& P, const double Inset) { return Inside(P) >= Inset - 440.0; }

bool IsTileSolid(const int32 X, const int32 Y)
{
	if (!Map().Edge) return false;
	// the same test as valley_ground.py: a corner of some cell outside the first region lies within 14 m of the edge
	for (int32 J = Y * Tile; J < FMath::Min((Y + 1) * Tile, Rows - 1); ++J)
		for (int32 I = X * Tile; I < FMath::Min((X + 1) * Tile, Cols - 1); ++I)
		{
			const FVector2D Middle(West + (I + 0.5) * Step, North + (J + 0.5) * Step);
			if (InPatch(Middle)) continue;
			const int32 At = J * Cols + I;
			if (FMath::Max(FMath::Max(Map().Edge[At], Map().Edge[At + 1]), FMath::Max(Map().Edge[At + Cols], Map().Edge[At + Cols + 1])) > -28) return true;
		}
	return false;
}

// ------------------------------------------------------------------ landmarks
namespace
{
const FLinearColor Stone(.17f, .155f, .125f, 0), Pale(.30f, .29f, .26f, 0), Rust(.20f, .085f, .045f, 0), Steel(.10f, .115f, .125f, 0), Dark(.035f, .035f, .04f, 0),
	Timber(.12f, .075f, .04f, 0), Straw(.32f, .22f, .08f, 0), Ice(.25f, .38f, .45f, 0), Teal(.05f, .75f, .62f, 2.5f), Red(1.f, .08f, .025f, 3.f);

/** Places shapes in metres from a spot on the map: along a direction, to the right of it, and up. */
struct FSite
{
	TArray<FMark>& Out;
	FVector2D At, X, Y; // cm
	float Yaw, Base;

	FSite(TArray<FMark>& InOut, const double E, const double N, const double AlongEast, const double AlongNorth)
		: Out(InOut), At(E * 100, -N * 100), X(FVector2D(AlongEast, -AlongNorth).GetSafeNormal()), Y(-X.Y, X.X)
		, Yaw((float)FMath::RadiansToDegrees(FMath::Atan2(X.Y, X.X))), Base(Ground(At)) {}

	/** Stands on the ground under it and goes 2 m down, so a slope shows no gap. */
	void Stand(const EMark Shape, const double Along, const double Side, const FVector& Size, const FLinearColor& Tint, const float Turn = 0, const float Lean = 0)
	{
		const FVector2D P = At + X * Along * 100 + Y * Side * 100;
		const FRotator Rot(Lean, Yaw + Turn, 0);
		const FVector Foot(P, Ground(P) - 200);
		Out.Add({ Shape, FTransform(Rot, Foot + Rot.RotateVector(FVector(0, 0, Size.Z * 50 + 100)), Size + FVector(0, 0, 2)), Tint, true });
	}
	/** Hangs with its middle this far above the ground at the spot itself. */
	void Hang(const EMark Shape, const double Along, const double Side, const double Up, const FVector& Size, const FLinearColor& Tint, const FRotator& Turn = FRotator::ZeroRotator, const bool bSolid = true)
	{
		const FQuat Rot = FRotator(0, Yaw, 0).Quaternion() * Turn.Quaternion();
		Out.Add({ Shape, FTransform(Rot, FVector(At + X * Along * 100 + Y * Side * 100, Base + Up * 100), Size), Tint, bSolid });
	}
};

/** A box or drum lying between two points in cm. */
void Lay(TArray<FMark>& Out, const EMark Shape, const FVector& A, const FVector& B, const double Wide, const double Deep, const FLinearColor& Tint, const bool bSolid)
{
	const FQuat Rot = FRotationMatrix::MakeFromZX(B - A, FVector::UpVector).ToQuat();
	Out.Add({ Shape, FTransform(Rot, (A + B) * 0.5, FVector(Deep, Wide, (B - A).Size() / 100)), Tint, bSolid });
}

FVector OnLand(const double E, const double N, const double Up) { const FVector2D P(E * 100, -N * 100); return FVector(P, Ground(P) + Up * 100); }

TArray<FMark> MakeMarks()
{
	TArray<FMark> Out;
	if (!Map().Z) return Out;
	using enum EMark;

	// ---- the Reach
	{
		FSite S(Out, -52, 92, -30, 32); // the Dish: 24 m across on a 12 m stem, tipped back toward the town
		S.Stand(Drum, 8, 0, FVector(5, 5, 11), Pale);
		S.Hang(Drum, 7, 0, 15, FVector(24, 24, 1.6), Pale, FRotator(38, 0, 0));
		S.Hang(Cone, 3.5, 0, 19.5, FVector(1.6, 1.6, 9), Rust, FRotator(38, 0, 0));
	}
	{
		FSite S(Out, -225, 75, .78, .63); // the Broken Overpass: a deck across the High road, with a span down on one side
		for (const double Side : { -12., 12. }) for (const double Wide : { -3.5, 3.5 }) S.Stand(Box, Side, Wide, FVector(1.8, 1.8, 8), Stone);
		S.Hang(Box, 0, 0, 9, FVector(34, 11, 1.4), Stone);
		S.Stand(Box, 30, 0, FVector(1.8, 9, 7), Stone);
		S.Hang(Box, 41, 0, 3.2, FVector(20, 11, 1.4), Stone, FRotator(-17, 0, 4));
		S.Stand(Box, -32, 0, FVector(1.8, 9, 8), Stone);
	}
	{
		FSite S(Out, 130, 120, 0, 1); // Surveyor's Hill: a mast to see from the East road
		S.Stand(Box, 9, 0, FVector(1, 1, 16), Rust);
		S.Hang(Box, 9, 0, 15, FVector(.5, 8, .5), Rust);
		S.Stand(Box, 7, 7, FVector(4, 3, 2.6), Steel, 20);
	}
	// The aqueduct beyond the arches that are already there. The road crosses under it three times.
	{
		static const FVector2D Line[] = { { 105, -38 }, { 170, -62 }, { 240, -58 }, { 310, -42 }, { 390, -20 }, { 480, -18 }, { 560, -35 }, { 622, -45 } };
		FVector Last = FVector::ZeroVector;
		bool bLast = false;
		int32 Index = 0;
		for (int32 I = 0; I + 1 < UE_ARRAY_COUNT(Line); ++I)
		{
			const double Length = FVector2D::Distance(Line[I], Line[I + 1]);
			const int32 Steps = FMath::Max(1, FMath::RoundToInt32(Length / 22));
			for (int32 K = 0; K < Steps; ++K, ++Index)
			{
				const FVector2D P = FMath::Lerp(Line[I], Line[I + 1], (double)K / Steps), Way = Line[I + 1] - Line[I];
				const FVector Foot = OnLand(P.X, P.Y, 0);
				if (RoadDistance(FVector2D(Foot)) < 700 || FVector2D::Distance(P, FVector2D(290, -22)) < 20) { bLast = false; continue; }
				// one in five has come down to a stump
				const bool bStump = Index % 5 == 3;
				const double Top = FMath::Max(2500.0, Foot.Z + 1100);
				FSite S(Out, P.X, P.Y, Way.X, Way.Y);
				S.Stand(Box, 0, 0, FVector(3.6, 4.6, bStump ? 4.5 : (Top - Foot.Z) / 100), Stone);
				const FVector Head(FVector2D(Foot), Top);
				if (!bStump && bLast) Lay(Out, Box, Last, Head, 5, 2.2, Stone, true);
				Last = Head;
				bLast = !bStump;
			}
		}
	}
	{
		FSite S(Out, 290, -22, 55, -13); // the Aqueduct Gate: the pass into Redrock goes between these
		for (const double Side : { -9., 9. }) S.Stand(Box, 0, Side, FVector(6, 5, 17), Stone);
		S.Hang(Box, 0, 0, 19, FVector(6, 23, 4), Stone);
	}
	{
		FSite S(Out, -180, -95, 1, .4); // the Sower Fields: bales, to show how wide they are
		for (int32 I = 0; I < 9; ++I) S.Stand(Drum, -40 + 20 * (I % 5) + 4 * (I % 2), I < 5 ? 14 : -16, FVector(2.4, 2.4, 1.5), Straw);
	}

	// ---- Redrock
	{
		FSite S(Out, 520, -205, 65, -65); // Sunk Street: two rows of half-buried fronts along the road in
		static const double Row[][4] = { { -84, 11, 13, 9 }, { -66, 13, 15, 13 }, { -47, 10, 14, 7 }, { -28, 14, 16, 15 }, { -9, 11, 13, 10 } }; // along, how deep, how wide, how high
		for (const auto& R : Row)
		{
			S.Stand(Box, R[0], -15 - R[1] / 2, FVector(R[2], R[1], R[3]), Rust, 0, 2);
			S.Stand(Box, R[0] + 6, 15 + R[1] / 2, FVector(R[2], R[1], 21 - R[3]), Stone, 0, -3);
		}
	}
	{
		FSite S(Out, 560, -290, 0, -1); // Relay 2, the leaning tower: 46 m
		S.Stand(Drum, 13, 3, FVector(8, 8, 46), Rust, 0, 9);
		S.Hang(Drum, 20, 3, 44, FVector(10, 10, 2), Teal, FRotator(9, 0, 0));
	}
	{
		FSite S(Out, 725, -310, 1, .8); // the Raider Yard: a broken palisade and two lookouts
		for (int32 I = 0; I < 14; ++I)
		{
			const double A = 2 * PI * I / 14;
			if (RoadDistance(S.At + (S.X * FMath::Cos(A) + S.Y * FMath::Sin(A)) * 2400) < 700) continue; // the trail goes in one side and out the other
			S.Stand(Box, 24 * FMath::Cos(A), 24 * FMath::Sin(A), FVector(.8, 8, 3.6), Timber, (float)FMath::RadiansToDegrees(A));
		}
		for (const double Side : { -15., 15. }) S.Stand(Box, 4, Side, FVector(3, 3, 9), Timber);
		S.Stand(Box, -10, 12, FVector(6, 4, 3), Rust, 25); // beside the trail, not on it
	}
	{
		FSite S(Out, 800, -165, 55, 30); // Forge-Vault Alpha: a door in the rock
		S.Stand(Box, 22, 0, FVector(20, 34, 15), Dark);
		S.Hang(Box, 11.8, 0, 5, FVector(.6, 9, 10), Red);
	}
	{
		FSite S(Out, 640, -50, -40, 45); // the Foundry, until the yard itself moves here: a hall and three stacks
		S.Stand(Box, 34, 0, FVector(26, 44, 12), Rust);
		for (const double Side : { -14., 0., 14. }) S.Stand(Drum, 42, Side, FVector(5, 5, 38), Dark);
		S.Hang(Box, 20.8, 0, 4, FVector(.6, 8, 8), Red);
	}

	// ---- Frostveil
	{
		FSite S(Out, -75, 425, 85, 5); // Snowshed Camp: long low roofs off the road
		S.Stand(Box, 18, 16, FVector(22, 9, 5), Timber, 4);
		S.Stand(Box, 48, 18, FVector(18, 8, 4.5), Timber, -6);
		S.Stand(Box, 20, -20, FVector(12, 8, 4), Timber, 10);
	}
	{
		FSite S(Out, -60, 570, -1, .4); // Relay 3
		S.Stand(Drum, 11, 0, FVector(10, 10, 1.5), Pale);
		S.Stand(Box, 11, 0, FVector(1.6, 1.6, 20), Pale);
		S.Hang(Drum, 11, 0, 21, FVector(4, 4, 2), Teal);
	}
	{
		FSite S(Out, 150, 520, 65, 62); // the Frozen Channel: blocks of river ice
		static const double Floes[][4] = { { -30, -13, 9, 3 }, { -12, 15, 11, 4 }, { 8, -16, 12, 5 }, { 24, 14, 8, 3 }, { 38, -14, 10, 4 } };
		for (const auto& F : Floes) S.Stand(Box, F[0], F[1], FVector(F[2], F[2] * .6, F[3]), Ice, (float)F[0] * 3);
	}
	{
		FSite S(Out, 305, 600, .35, 1); // Cradle Bunker 09: a low slab with a lit door
		S.Stand(Box, 24, 0, FVector(20, 32, 8), Steel);
		S.Hang(Box, 13.8, 0, 3.5, FVector(.6, 7, 7), Teal);
	}
	{
		FSite S(Out, 450, 545, 1, 0); // the Storm Crossing: pylons in pairs along the pass
		for (const double Along : { -62., -21., 21., 62. }) for (const double Side : { -15., 15. })
		{
			const FVector2D P = S.At + S.X * Along * 100 + S.Y * Side * 100;
			if (RoadDistance(P) < 500) continue;
			S.Stand(Box, Along, Side, FVector(1.8, 1.8, 30), Steel);
			FSite Top(Out, P.X / 100, -P.Y / 100, 1, 0);
			Top.Hang(Box, 0, 0, 25, FVector(1, 13, 1), Steel);
			Top.Hang(Box, 0, 0, 30.6, FVector(1.2, 1.2, 1.2), Red);
		}
	}

	// ---- the Crater
	{
		FSite S(Out, 655, 545, .2, 1); // Relay 4
		S.Stand(Drum, 11, 0, FVector(10, 10, 1.5), Dark);
		S.Stand(Box, 11, 0, FVector(1.6, 1.6, 24), Dark);
		S.Hang(Drum, 11, 0, 25, FVector(4, 4, 2), Teal);
	}
	{
		FSite S(Out, 755, 555, 1, -.18); // the Transmitter, and the beam that says where the story ends
		S.Stand(Cone, 24, 0, FVector(22, 22, 78), Dark);
		S.Hang(Drum, 24, 0, 4, FVector(23, 23, 1.2), Red);
		S.Hang(Drum, 24, 0, 78 + 210, FVector(3.5, 3.5, 420), FLinearColor(1.f, .16f, .06f, 5.f), FRotator::ZeroRotator, false);
	}

	// ---- the Titan, lying along the north crest: feet west, head east
	{
		const FLinearColor Hide(.10f, .105f, .11f, 0);
		for (const double Side : { -13., 13. })
		{
			Lay(Out, Drum, OnLand(-35, 700 + Side, 6), OnLand(30, 742 + Side, 13), 15, 15, Hide, false);
			Lay(Out, Drum, OnLand(30, 742 + Side, 13), OnLand(104, 766 + Side, 12), 20, 20, Hide, false);
			Lay(Out, Box, OnLand(-37, 698 + Side, 4), OnLand(-41, 695 + Side, 26), 13, 9, Hide, false);
		}
		Lay(Out, Box, OnLand(100, 766, 14), OnLand(126, 768, 16), 42, 26, Hide, false);           // hips
		Lay(Out, Drum, OnLand(124, 768, 18), OnLand(212, 756, 24), 46, 40, Hide, false);           // chest
		for (int32 I = 0; I < 5; ++I) Lay(Out, Drum, OnLand(134 + I * 17, 767 - I * 2.3, 19 + I), OnLand(138 + I * 17, 766.5 - I * 2.3, 19 + I), 51, 46, Rust, false);
		Lay(Out, Drum, OnLand(212, 756, 20), OnLand(232, 750, 20), 16, 16, Hide, false);           // neck
		Lay(Out, Drum, OnLand(230, 751, 21), OnLand(262, 739, 22), 30, 27, Hide, false);           // head
		Lay(Out, Box, OnLand(196, 742, 22), OnLand(214, 712, 8), 15, 13, Hide, false);             // an arm, fallen down the slope
		Lay(Out, Box, OnLand(214, 712, 8), OnLand(204, 690, 3), 12, 11, Hide, false);
	}

	// ---- the Ash stair is shut at both ends until the finale. Last in the list, so no other piece changes its number
	if (!FParse::Param(FCommandLine::Get(), TEXT("CalyxAshStair")))
		for (const FRoad& R : Roads())
			if (R.bLate && R.Points.Num() > 8)
			{
				auto Gate = [&](const FVector2D& P, const FVector2D& Way)
				{
					FSite S(Out, P.X / 100, -P.Y / 100, Way.X, -Way.Y);
					S.Stand(Box, 0, 0, FVector(2, 44, 12), Dark);
					S.Hang(Box, 0, 0, 5, FVector(2.4, 6, 1), Red);
				};
				auto From = [&R](const bool bEnd, const double Distance, FVector2D& P, FVector2D& Way)
				{
					double Gone = 0;
					const int32 N = R.Points.Num();
					for (int32 I = 1; I < N; ++I)
					{
						const FVector2D A = R.Points[bEnd ? N - I : I - 1], B = R.Points[bEnd ? N - 1 - I : I];
						const double Long = FVector2D::Distance(A, B);
						if (Gone + Long >= Distance) { Way = (B - A).GetSafeNormal(); P = A + Way * (Distance - Gone); return; }
						Gone += Long;
					}
				};
				FVector2D P = R.Points[0], Way(1, 0);
				From(false, 6500, P, Way); Gate(P, Way);
				From(true, 16500, P, Way); Gate(P, Way);
			}
	return Out;
}

UStaticMesh* Shape(const TCHAR* Name)
{
	return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Hunt/Valley/Meshes/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
}
}

const TArray<FMark>& Marks() { static const TArray<FMark> All = MakeMarks(); return All; }

void Build(AActor* Owner)
{
	USceneComponent* Root = Owner ? Owner->GetRootComponent() : nullptr;
	if (!Root || !Map().Z) return;
	int32 Missing = 0, Pieces = 0;
	auto Ready = [Root](UStaticMeshComponent* C, UStaticMesh* Mesh, const bool bShadow)
	{
		C->SetupAttachment(Root);
		C->SetMobility(EComponentMobility::Static);
		C->SetStaticMesh(Mesh);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
		C->SetCastShadow(bShadow);
		if (!bShadow) C->SetAffectDistanceFieldLighting(false);
	};
	auto One = [&](const TCHAR* Name, const bool bShadow)
	{
		UStaticMesh* Mesh = Shape(Name);
		if (!Mesh) { ++Missing; return; }
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner);
		Ready(C, Mesh, bShadow);
		C->RegisterComponent();
		++Pieces;
	};
	for (int32 Y = 0; Y < TilesY; ++Y)
		for (int32 X = 0; X < TilesX; ++X) One(*FString::Printf(TEXT("SM_ValleyGround_%02d_%02d"), X, Y), false);
	One(TEXT("SM_ValleyRanges"), false);
	One(TEXT("SM_ValleyWater"), false);

	const TCHAR* Names[] = { TEXT("SM_ValleyBox"), TEXT("SM_ValleyDrum"), TEXT("SM_ValleyCone") };
	static_assert(UE_ARRAY_COUNT(Names) == (int32)EMark::Num);
	for (int32 K = 0; K < UE_ARRAY_COUNT(Names); ++K)
	{
		UStaticMesh* Mesh = Shape(Names[K]);
		if (!Mesh) { ++Missing; continue; }
		UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(Owner);
		Ready(C, Mesh, true);
		C->SetNumCustomDataFloats(4);
		C->RegisterComponent();
		TArray<FTransform> Places;
		for (const FMark& M : Marks()) if ((int32)M.Shape == K) Places.Add(M.At);
		C->AddInstances(Places, false);
		int32 I = 0;
		for (const FMark& M : Marks()) if ((int32)M.Shape == K) C->SetCustomData(I++, MakeArrayView(&M.Tint.R, 4));
		C->MarkRenderStateDirty();
	}
	UE_LOG(LogCalyx, Display, TEXT("Valley: %d pieces of land, %d landmark shapes, %d roads"), Pieces, Marks().Num(), Roads().Num());
	if (Missing) UE_LOG(LogCalyx, Error, TEXT("Valley: %d meshes missing. Run scripts/valley_import.py."), Missing);
}
}
