#pragma once

#include "CoreMinimal.h"

class AActor;

// The ground of the whole valley, 1,440 x 1,360 m with a height every 2 m. Distances in cm unless a name says metres.
// scripts/valley_ground.py works it out from the points that draw docs/images/world-plan.png and writes Content/Hunt/Valley/Valley.ground.
// Meshes, collision, scenery and the server's questions about height all read that one file, so they cannot disagree.
// scripts/reach_layout.py shares this block.
// >>> valley layout
namespace Valley
{
constexpr int32 Cols = 721, Rows = 681;
constexpr double Step = 200, West = -45000, North = -86000, East = 99000, South = 50000;
/** The finer ground made for the first region. It fills this box, and the 2 m ground begins at its sides. */
constexpr double PatchWest = -14000, PatchEast = 6000, PatchSide = 6000;
/** Today's ground is exactly as it was to this far from WestReach's line. Over the next 6 m it becomes the valley's. */
constexpr float Kept = 5000.f, Joined = 5600.f;

struct FMap
{
	const uint16* Z = nullptr;    // cm above -4000
	const int8* Edge = nullptr;   // half metres inside the walkable ground. Negative outside it
	const uint8* Road = nullptr;  // quarter metres to the middle of the nearest road
};
/** Empty if the file is missing. Then the old ground stands alone. */
const FMap& Map();

inline bool Covers(const FVector2D& P) { return P.X >= West && P.X <= East && P.Y >= North && P.Y <= South && Map().Z; }
inline bool InPatch(const FVector2D& P) { return P.X >= PatchWest && P.X <= PatchEast && P.Y >= -PatchSide && P.Y <= PatchSide; }
/** The cell a point is in, and how far across it. */
struct FCell
{
	int32 At;
	float U, V;
	explicit FCell(const FVector2D& P)
	{
		const double X = (P.X - West) / Step, Y = (P.Y - North) / Step;
		const int32 I = FMath::Min((int32)X, Cols - 2), J = FMath::Min((int32)Y, Rows - 2);
		At = J * Cols + I; U = (float)(X - I); V = (float)(Y - J);
	}
	/** On the two triangles the mesh has here. */
	template <class T> float On(const T* Field) const
	{
		const float A = Field[At], B = Field[At + Cols + 1];
		if (U > V) { const float C = Field[At + 1]; return A + U * (C - A) + V * (B - C); }
		const float C = Field[At + Cols];
		return A + V * (C - A) + U * (B - C);
	}
};
/** Ask Covers first. */
inline float Ground(const FVector2D& P) { return FCell(P).On(Map().Z) - 4000.f; }
/** Cm inside the edge of the walkable ground, up to 60 m. Negative outside. */
inline float Inside(const FVector2D& P) { return Covers(P) ? FCell(P).On(Map().Edge) * 50.f : -6000.f; }
/** Cm to the middle of the nearest road or trail on the plan, up to 60 m. */
inline float RoadDistance(const FVector2D& P) { return Covers(P) ? FCell(P).On(Map().Road) * 25.f : 6000.f; }
}
// <<< valley layout

namespace Valley
{
/** One road or trail of the plan, from end to end. */
struct FRoad
{
	FString Name;
	TArray<FVector2D> Points;
	bool bLate = false; // the Ash stair, shut until the finale
};
const TArray<FRoad>& Roads();
/** Straight lengths of the invisible wall behind the banks that close the valley. */
struct FWall { FVector2D A, B; };
const TArray<FWall>& Walls();
/** Somewhere a capsule may stand: inside the edge with this much to spare. */
bool Contains(const FVector2D& P, double Inset = 0.0);
/** Changes whenever the file does. */
uint32 Stamp();

/** A plain shape that stands in for a landmark until its region is built. One metre each way before At scales it. */
enum class EMark : uint8 { Box, Drum, Cone, Num };
struct FMark
{
	EMark Shape;
	FTransform At;
	FLinearColor Tint; // alpha is how brightly it glows
	bool bSolid;
};
/** The same list in the same order on every machine. */
const TArray<FMark>& Marks();

/** Pieces of ground 128 m wide, as scripts/valley_ground.py cuts them. */
constexpr int32 Tile = 64, TilesX = 12, TilesY = 11;
/** True if somebody can reach any of this piece, so it has collision. */
bool IsTileSolid(int32 X, int32 Y);

/** Ground, far ranges, water and landmarks. Only where there is a view to draw. */
void Build(AActor* Owner);
}
