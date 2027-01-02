// The Emerald Reach: a ruined aqueduct crossing a late-summer valley. What is drawn, and the list of what is solid.
// See design/reach.md and design/traversal.md.
#include "CalyxWorld.h"
#include "CalyxValley.h"
#include "CalyxLandmarks.h"
#include "ReachTraversal.h"
#include "ReachNavigation.h"
#include "CalyxRescue.h"
#include "FoundryYard.h"
#include "RelayLandmark.h"
#include "WeaverWorkshop.h"
#include "SunreachCamp.h"
#include "LodgeBoard.h"
#include "SignalPost.h"
#include "SunreachGather.h"
#include "CalyxProfileComponent.h"
#include "RoadCart.h"
#include "SunreachPeople.h"
#include "Reedbinder.h"
#include "ReachVista.h"
#include "ReachLocalArt.h"
#include "ReachLighting.h"
#include "SunreachTown.h"
#include "WestReach.h"
#include "WestReachArt.h"
#include "ReachMeadow.h"
#include "Calyx.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/RotatingMovementComponent.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Rendering/ColorVertexBuffer.h"
#include "StaticMeshComponentLODInfo.h"
#include "StaticMeshResources.h"

namespace
{
// >>> layout
// Pure maths with no engine calls beyond FMath, WestReach.h, SunreachTown.h and the shared block of CalyxValley.h. scripts/reach_layout.py compiles this block on its own
// to build the terrain mesh, the previews and the clearance checks, so the three can never disagree.
// Centimetres. X is the way the hunter faces at the start, Y is to the right.
namespace Reach
{
enum EKind : int32
{
	Ground, Mountains, Water, Fall, Birds, Motes,
	LowerA, LowerB, LowerBroken, UpperA, UpperB, UpperBroken, Rubble,
	Wall, Gate, Block, BoulderA, BoulderB, Crag, Paver, IvyWall, IvyHang,
	OakA, OakB, PineA, PineB, Bush,
	GrassA, GrassSeed, GrassShort, Clover, Fern, Daisy, Bell, Butter, Poppy,
	KindCount
};

constexpr float WaterLevel = -95.f;
constexpr float SunYaw = 58.f, SunPitch = -37.f;
constexpr float Bay = 1100.f;
constexpr float LowerTop = 1700.f;
const FVector2D SpanOrigin(5200, 0), SpanDir(0.5, -0.8660254);
const FVector2D FallBase(4009, 1483); // below the last whole stretch of channel
const FVector2D RelaySite(3900, 430); // the broken ring stands here on its plinth, built elsewhere. Kept clear of plants and stones
constexpr float RelayYaw = 198.f, RelayTop = 120.f; // its front faces the hunter, across the creek
const FVector2D ReedbinderSite(3330, -1100); // a peaceful machine works in the creek here
constexpr float Rim = 4850.f; // how far a Seeker can walk from the middle, or from the line WestReach draws west of it

inline float Smooth(float A, float B, float X) { const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f); return T * T * (3 - 2 * T); }
inline float Hash(int32 A, int32 B = 0)
{
	uint32 H = (uint32)A * 374761393u + (uint32)B * 668265263u + 1274126177u;
	H = (H ^ (H >> 13)) * 1274126177u;
	H ^= H >> 16;
	return (float)(H & 0xFFFFFF) / 16777216.f;
}
inline float Noise(const FVector2D& P)
{
	const float FX = (float)FMath::Floor(P.X), FY = (float)FMath::Floor(P.Y);
	const int32 X = (int32)FX, Y = (int32)FY;
	float U = (float)P.X - FX, V = (float)P.Y - FY;
	U = U * U * (3 - 2 * U); V = V * V * (3 - 2 * V);
	return FMath::Lerp(FMath::Lerp(Hash(X, Y), Hash(X + 1, Y), U), FMath::Lerp(Hash(X, Y + 1), Hash(X + 1, Y + 1), U), V);
}
inline float SegmentDistance(const FVector2D& P, const FVector2D& A, const FVector2D& B)
{
	const FVector2D D = B - A, Q = P - A;
	const double T = FMath::Clamp((Q.X * D.X + Q.Y * D.Y) / (D.X * D.X + D.Y * D.Y), 0.0, 1.0);
	return (float)(Q - D * T).Size();
}
/** The creek slides past the hunting ground, turns under the third arch and runs up the valley. */
inline float CreekDistance(const FVector2D& At)
{
	static const FVector2D Path[] = { {600, -15000}, {1300, -9000}, {2300, -6000}, {3050, -3600}, {3380, -1700}, {3330, -300}, {3180, 700}, {3300, 1700}, {3800, 2436}, {4700, 2950}, {6200, 3300}, {9000, 2700}, {15000, 3600} };
	const FVector2D P = At + FVector2D(70 * FMath::Sin(At.Y * 0.0043), 70 * FMath::Sin(At.X * 0.0051 + 1));
	float D = SegmentDistance(P, FallBase, FVector2D(3270, 1560)) + 90.f; // the plunge pool's outlet is narrower
	D = FMath::Min(D, (float)(P - FallBase).Size() + 10.f);
	for (int32 I = 0; I + 1 < 13; ++I) D = FMath::Min(D, SegmentDistance(P, Path[I], Path[I + 1]));
	return D;
}
/** Zero and perfectly flat across the walkable disc, because the collision floor there is a flat box. */
inline float Height(const FVector2D& P)
{
	const float R = (float)P.Size(), C = CreekDistance(P);
	const float Out = Smooth(2150, 3300, R);
	const float Axis = 3000.f * Smooth(2500, 9000, (float)P.X);
	const float V = (float)P.Y - Axis, A = FMath::Abs(V);
	float Sides = 2500.f * Smooth(2600, 8200, A) + 4200.f * Smooth(8000, 19000, A);
	Sides *= 1.f + 0.22f * FMath::Sin((float)P.X * 0.00071f + (V > 0 ? 1.3f : 4.1f));
	const float Back = 900.f * Smooth(2600, 9000, -(float)P.X); // wooded rise behind the hunter
	const float Lumps = 120.f * (Noise(P * 0.0011) - 0.35f) + 34.f * (Noise(P * 0.0047) - 0.5f);
	const float Knolls = 420.f * (Noise(P * 0.00042 + FVector2D(7, 3)) - 0.3f) * Smooth(4500, 9000, R);
	const float Bank = Smooth(330, 2400, C);
	const float Cut = 1 - Smooth(210, 640, C);
	return Out * (Bank * (Sides + Back + Lumps + Knolls) - 190.f * Cut + 14.f * (1 - Cut));
}
/** The land as it was shaped: the first region's own up to 50 m from its middle line, and the whole valley's from 56 m. */
inline float Shaped(const FVector2D& P)
{
	const float D = (float)WestReach::DistanceToSpine(P);
	if (D < Valley::Kept || !Valley::Covers(P)) return Height(P);
	const float T = Smooth(Valley::Kept, Valley::Joined, D);
	return T >= 1 ? Valley::Ground(P) : FMath::Lerp(Height(P), Valley::Ground(P), T);
}
/**
 * The height the ground mesh really has. Its cells are 75 cm wide near the middle and up to 4 m wide at the far end of the
 * western valley, where the finest lumps in Height() fall between its corners. Same axis and diagonals as scripts/reach_layout.py.
 * The last column is where the valley's own ground takes over.
 */
struct FFarGround
{
	static constexpr int32 Cols = 41, Rows = 161;
	float West[Cols]; // cm west of the middle
	float Z[Rows][Cols];
	FFarGround()
	{
		float Step = 75.f;
		West[0] = 6000.f;
		for (int32 I = 1; I < Cols; ++I) { Step *= 1.045f; West[I] = West[I - 1] + Step; }
		West[Cols - 1] = (float)-Valley::PatchWest;
		for (int32 J = 0; J < Rows; ++J)
			for (int32 I = 0; I < Cols; ++I) Z[J][I] = Shaped(FVector2D(-West[I], (J - 80) * 75.f));
	}
};
inline float Surface(const FVector2D& P)
{
	if (!Valley::InPatch(P)) return Valley::Covers(P) ? Valley::Ground(P) : Height(P);
	if (P.X >= -6000) return Shaped(P);
	static const FFarGround Far;
	int32 I = 1;
	while (I < FFarGround::Cols - 1 && Far.West[I] < -P.X) ++I;
	const int32 J = FMath::Min((int32)FMath::Floor(P.Y / 75.0) + 80, FFarGround::Rows - 2);
	const float U = (float)((Far.West[I] + P.X) / (Far.West[I] - Far.West[I - 1])), V = (float)(P.Y / 75.0 - (J - 80));
	const float A = Far.Z[J][I], B = Far.Z[J + 1][I - 1];
	if (U > V) { const float C = Far.Z[J][I - 1]; return A + U * (C - A) + V * (B - C); }
	const float C = Far.Z[J + 1][I];
	return A + V * (C - A) + U * (B - C);
}
/** Ground a Seeker can get to beyond the first region, with a margin in cm. */
inline bool InValley(const FVector2D& P, float Extra = 0) { return Valley::Inside(P) > -Extra; }
/** Signed distances in the aqueduct's own frame: X along the span, Y behind it. */
inline FVector2D SpanFrame(const FVector2D& P) { const FVector2D Q = P - SpanOrigin; return FVector2D(Q.X * SpanDir.X + Q.Y * SpanDir.Y, -Q.X * SpanDir.Y + Q.Y * SpanDir.X); }
inline FVector2D OnSpan(float S, float Back = 0) { return SpanOrigin + SpanDir * S + FVector2D(-SpanDir.Y, SpanDir.X) * Back; }
/** A point beside the relay: LX towards the hunter, LY to the hunter's left. */
inline FVector2D OnRelay(float LX, float LY) { const double C = -0.9510565, S = -0.3090170; return RelaySite + FVector2D(LX * C - LY * S, LX * S + LY * C); }
/** How far outside the weaver's workshop a point is. Zero on its footprint. */
inline float WorkshopDistance(const FVector2D& P) { return (float)FVector2D(FMath::Max(FMath::Abs(P.X - 200.0) - 530.0, 0.0), FMath::Max(FMath::Abs(P.Y + 2785.0) - 615.0, 0.0)).Size(); }
/** The same for the terrace, its stair and its loose stones, and for the forge beside them. */
inline float TerraceDistance(const FVector2D& P)
{
	const double X = FMath::Max(FMath::Abs(P.X - 200.0) - 262.0, 0.0), Y = FMath::Max(FMath::Abs(P.Y + 2850.0) - 500.0, 0.0), Forge = (P - FVector2D(610, -2850)).Size() - 175.0, Stash = (P - FVector2D(-190, -2700)).Size() - 130.0;
	return (float)FMath::Max(FMath::Min(FVector2D(X, Y).Size(), FMath::Min(Forge, Stash)), 0.0);
}
/** Trodden ways out of the hunting ground. Kept clear of stones, brush and tall grass. */
struct FPath { FVector2D A, B; };
inline const TArray<FPath>& Paths()
{
	static const TArray<FPath> Ways = {
		{ FVector2D(1740, 60), FVector2D(2780, 180) },                                            // to the ford
		{ FVector2D(330, -1540), FVector2D(330, -1880) }, { FVector2D(330, -1880), FVector2D(215, -2240) }, // through the broken gate to the workshop
		{ FVector2D(4450, 275), FVector2D(4560, 500) },                                            // relay to the aqueduct steps
	};
	return Ways;
}
inline float PathDistance(const FVector2D& P) { float D = 1e9f; for (const FPath& W : Paths()) D = FMath::Min(D, SegmentDistance(P, W.A, W.B)); return D; }
/** Distance to the line of the ford and its stair, and to the steps up the aqueduct's pier. */
inline float FordDistance(const FVector2D& P) { return SegmentDistance(P, OnRelay(1200, -110), OnRelay(430, -110)); }
inline float StepsDistance(const FVector2D& P) { return SegmentDistance(P, OnSpan(-800, -300), OnSpan(-1450, -300)); }
/** Bare earth: the trail in, the trampled ring where machines graze, and soft patches between. */
inline float Worn(const FVector2D& P)
{
	const float R = (float)P.Size(), Side = FMath::Abs((float)P.Y - 90.f * FMath::Sin((float)P.X * 0.0031f) + 40.f * (Noise(P * 0.006) - 0.5f));
	const float Trail = P.X < 200 && P.X > -3400 ? 1 - Smooth(55, 150, Side) : 0.f;
	const float Scuff = (1 - Smooth(300, 900, (float)(P - FVector2D(260, 0)).Size())) * Smooth(0.42f, 0.66f, Noise(P * 0.0052 + FVector2D(3, 9)));
	const float Patches = (1 - Smooth(1500, 2300, R)) * Smooth(0.66f, 0.80f, Noise(P * 0.0031 + FVector2D(11, 2)));
	// the lane and its spurs, trodden hard in the middle and frayed at the edge
	const float Lane = 1 - Smooth(-50, 75, SunreachTown::TreadGap(P) + 90.f * (Noise(P * 0.0085 + FVector2D(5, 31)) - 0.5f));
	// the roads and trails that leave for the rest of the valley
	const float Way = 1 - Smooth(110, 260, Valley::RoadDistance(P) + 110.f * (Noise(P * 0.0085 + FVector2D(5, 31)) - 0.5f));
	return FMath::Max(FMath::Max(FMath::Max(Trail, Lane), Way) * 0.95f, FMath::Max(Scuff * 0.85f, Patches * 0.7f));
}

// ---- the western valley. Its ways and sites come from WestReach.h; the woods and stones between them are set out here
/** Within this far of the old highway, or of one of the two byways. */
inline bool OnWay(const FVector2D& P, double Road, double Byway) { return P.X < -2400 && (WestReach::RoadDistance(P) < Road || WestReach::BywayDistance(P) < Byway); }
/** Ground a site or something to gather needs for itself. */
inline bool Taken(const FVector2D& P, double Extra) { return WestReach::InClearing(P, Extra) || WestReach::NearGather(P, Extra); }
/** Walkable ground beyond the first 48.5 m, and a margin round it. */
inline bool Westward(const FVector2D& P, double Margin) { return P.X < 0 && P.Size() > Rim - 100 && WestReach::DistanceToSpine(P) < Rim + Margin; }
/** How far into the nearest site a point is: 0 in the middle, 1 at its edge. */
inline float SiteEdge(const FVector2D& P)
{
	return (float)FMath::Min((P - WestReach::Depot).Size() / 1050, FMath::Min((P - WestReach::LostCart).Size() / 590, (P - WestReach::Lookout).Size() / 480));
}
/** Cm outside the western edge at a distance along it: down the right flank, round the far end and back up the left. */
constexpr float EdgeLong = 2 * WestReach::Extension + PI * Rim;
inline FVector2D OnRim(float Along, float Off)
{
	if (Along < WestReach::Extension) return FVector2D(-Along, Rim + Off);
	const float Turn = (Along - WestReach::Extension) / Rim;
	if (Turn < PI) return FVector2D(-WestReach::Extension - FMath::Sin(Turn) * (Rim + Off), FMath::Cos(Turn) * (Rim + Off));
	return FVector2D(Along - EdgeLong, -(Rim + Off));
}
/** Which way the edge is made at a place: thicket when low, broken rock when high. */
inline float EdgeMood(float Along) { return Noise(FVector2D(Along * 0.00105f + 3, 61.5)); }
/**
 * Stands of trees. They hide the next site behind each bend of the road and leave broad grass between.
 * Pine is the share that are pines. Gap is the space between trunks, which the scatter can close by a quarter.
 */
struct FGrove { float X, Y, HalfX, HalfY, Yaw, Pine, Gap; };
inline const FGrove Groves[] = {
	{ -5650, 640, 760, 450, 12, 0.88f, 420 },     // inside the first bend
	{ -5750, -1560, 740, 470, -14, 0.20f, 600 },  // oaks between the road and the ridge path
	{ -7420, 860, 880, 470, 6, 0.92f, 410 },      // hides the depot until the road comes round it
	{ -7050, -1780, 660, 450, 20, 0.45f, 540 },
	{ -8850, -1120, 680, 450, -24, 0.95f, 410 },  // the lookout sees over the near end of these to the depot
	{ -8420, 3330, 1080, 560, -6, 0.93f, 420 },   // up the right-hand slope
	{ -5450, 3120, 1020, 600, 8, 0.50f, 500 },
	{ -10550, 2480, 900, 680, 28, 0.82f, 430 },
	{ -12150, 1260, 600, 950, 10, 0.95f, 410 },   // dark behind the depot, so its frames stand out
	{ -12300, -1750, 600, 880, -16, 0.92f, 420 },
	{ -10750, -2950, 960, 560, 18, 0.42f, 540 },
	{ -6050, -3950, 1040, 470, 4, 0.95f, 410 },   // the high wood above the ridge path
	{ -9000, -4020, 800, 420, -8, 0.92f, 420 },
	// where the flanks steepen, so the wood comes down to meet the meadow
	{ -7050, 4180, 620, 380, -4, 0.95f, 420 }, { -4150, 4150, 760, 400, 6, 0.65f, 470 }, { -4050, -4150, 720, 380, -4, 0.90f, 430 }, { -7650, -4420, 460, 260, 0, 0.95f, 420 }, { -9950, 3980, 560, 360, 24, 0.90f, 430 },
};
/** Under 1 inside a grove, with a ragged edge. */
inline float GroveEdge(const FGrove& G, const FVector2D& P)
{
	const float A = FMath::DegreesToRadians(G.Yaw), C = FMath::Cos(A), S = FMath::Sin(A), X = (float)P.X - G.X, Y = (float)P.Y - G.Y;
	return (float)FVector2D((X * C + Y * S) / G.HalfX, (Y * C - X * S) / G.HalfY).Size() + 0.5f * (Noise(P * 0.0034 + FVector2D(19, 3)) - 0.5f);
}
inline float NearestGrove(const FVector2D& P) { float E = 9; for (const FGrove& G : Groves) E = FMath::Min(E, GroveEdge(G, P)); return E; }
/** Stones breaking through the open grass: cover in a fight, and something to steer by. */
struct FOutcrop { float X, Y, Size; };
inline const FOutcrop Outcrops[] = {
	{ -4750, -640, 1.4f }, { -4380, 840, 1.3f }, { -6480, 420, 1.9f }, { -6420, -2050, 1.5f }, { -4300, -3150, 2.0f }, { -8180, -950, 1.6f },
	{ -8650, 830, 2.1f }, { -9180, 2450, 1.7f }, { -6900, 3150, 2.2f }, { -9350, -3050, 1.9f }, { -11250, -1850, 1.6f }, { -11780, 2760, 1.8f }, { -4450, 2350, 1.7f },
};

/** Things placed by hand around the hunting ground. Half extents are for collision; zero means walk through. */
struct FSpot { EKind Kind; FVector At; FRotator Rot; float Scale; FVector Half; };
inline const TArray<FSpot>& Edge()
{
	static const TArray<FSpot> Spots = {
		// left frame: the broken gate and what is left of its wall, sun behind it
		{ Gate, {330, -1810, 0}, {0, 8, 0}, 1.f, {0, 0, 0} }, // its two piers are solid, and the way between them is open. See ReachSolids
		{ Wall, {870, -1640, 0}, {0, 24, 0}, 1.f, {225, 32, 90} },
		{ Block, {-95, -1745, 8}, {6, 37, 11}, 1.1f, {58, 42, 40} },
		{ Block, {40, -1600, -6}, {-9, 71, 4}, 0.9f, {0, 0, 0} },
		{ BoulderA, {-560, -1890, -20}, {0, 200, 0}, 1.15f, {120, 100, 90} },
		// far side: low courses the eye can clear, so the machine stays framed by open valley
		{ Wall, {1690, -760, -62}, {0, -66, 0}, 1.f, {225, 32, 60} },
		{ Block, {1560, -330, -12}, {3, 12, -14}, 1.0f, {0, 0, 0} },
		{ Block, {1690, -210, -4}, {-4, 64, 3}, 1.2f, {64, 46, 45} },
		{ BoulderB, {1800, 420, -24}, {0, 40, 0}, 0.8f, {85, 75, 55} },
		{ Wall, {1600, 900, -48}, {0, 62, 0}, 1.f, {225, 32, 65} },
		// right frame: boulders, a fallen pile and the far stump of the wall
		{ BoulderA, {1080, 1500, -25}, {0, 75, 0}, 1.0f, {105, 90, 80} },
		{ BoulderB, {880, 1640, -18}, {0, 160, 0}, 1.25f, {130, 110, 85} },
		{ Block, {560, 1670, -5}, {12, 22, 5}, 1.25f, {66, 48, 46} },
		{ Wall, {20, 1830, -20}, {0, 176, 0}, 1.f, {225, 32, 85} },
		{ BoulderA, {-700, 1760, -30}, {0, 300, 0}, 1.3f, {135, 115, 105} },
		{ BoulderB, {-1420, 1250, -20}, {0, 15, 0}, 1.0f, {105, 90, 70} },
		{ Wall, {-1640, -800, -40}, {0, 112, 0}, 1.f, {225, 32, 70} },
		{ BoulderA, {-1830, 420, -35}, {0, 120, 0}, 0.9f, {95, 80, 65} },
	};
	return Spots;
}
/** True for the stones above, which bring their own collision or are meant to have none. */
inline bool OnEdge(const FVector& At) { for (const FSpot& E : Edge()) if (E.At.X == At.X && E.At.Y == At.Y) return true; return false; }
struct FTree { EKind Kind; float X, Y, Scale; };
/** Flower and seed drifts laid by hand. They replace grass, so they add no plants. */
struct FDrift { EKind Kind; float X, Y, HalfX, HalfY, Fill, Tall; };
inline const TArray<FDrift>& Drifts()
{
	static const TArray<FDrift> List = {
		// Few, and each for a reason: the sunny foot of a wall, a wood's edge, or damp ground by the water. Between them it is grass.
		{ Daisy, -190, -1770, 300, 75, 0.60f, 0.80f },      // the south face of the town wall
		{ Butter, -1730, -2790, 150, 120, 0.60f, 0.80f },   // gone wild behind the garden
		{ Bell, 1370, -3190, 200, 110, 0.50f, 0.85f },      // the bank above the cart yard
		{ GrassSeed, 120, -1430, 720, 210, 0.66f, 0.90f }, { GrassSeed, -120, 1330, 600, 230, 0.66f, 0.90f }, // the rim of the hunting ground, never grazed
		{ Bell, 2760, -900, 190, 620, 0.55f, 0.90f }, { Daisy, 2700, 1150, 200, 560, 0.52f, 0.90f }, { GrassSeed, 2250, -1750, 620, 420, 0.70f, 1.05f }, // the near bank of the creek
		// west: one band to walk towards between each pair of ways
		{ Daisy, -4750, 980, 560, 190, 0.55f, 0.90f }, { GrassSeed, -4650, -1250, 820, 420, 0.72f, 1.05f }, { Bell, -7850, -1500, 480, 210, 0.55f, 0.90f }, { GrassSeed, -7500, 2950, 620, 300, 0.72f, 1.10f },
		{ Butter, -6150, 2560, 520, 190, 0.55f, 0.90f }, { Poppy, -8200, -3680, 520, 180, 0.52f, 0.90f }, { GrassSeed, -9700, 1950, 560, 420, 0.72f, 1.05f }, { GrassSeed, -4300, 2850, 600, 420, 0.70f, 1.05f },
	};
	return List;
}
/** Groves where the oaks have begun to turn, the two that frame the view, and the one that marks the depot from afar. */
inline bool Turning(const FVector2D& P)
{
	return (P - FVector2D(4300, -800)).Size() < 200 || (P - FVector2D(1950, 2250)).Size() < 200 || (P - FVector2D(-9560, -820)).Size() < 200 || Noise(P * 0.00047 + FVector2D(21, 5)) > 0.60f;
}
/** Trees that compose the view or throw the dappled shade. The wood behind them is scattered. */
// Sunreach fells the slope between the town and the morning sun, for timber and for light. True for a tree whose shade
// would reach the lane. The numbers are how far the sun in BeginPlay throws a shadow per cm of height: change them together.
inline bool ShadesTown(const FVector2D& P, float Tall)
{
	const float H = Surface(P) + Tall;
	const double X = P.X + 0.703 * H, Y = P.Y + 1.125 * H;
	return P.Y < -2500 && Y > -2950 && X > -2150 && X < 1900;
}
inline const TArray<FTree>& HeroTrees()
{
	static const TArray<FTree> Trees = {
		// Sunreach: one oak over the stash and the Lodge board, one by the garden, one that frames the east gate. Nothing stands in the lane's view.
		{ OakA, -640, -3400, 0.85f }, { OakB, 1650, -3480, 0.95f }, { OakA, 2620, -3080, 0.85f }, { PineA, 1050, -3750, 1.05f },
		{ OakB, 1950, 2250, 1.0f }, { PineB, 1420, 2950, 1.1f }, { PineA, 2350, 3050, 1.0f }, { OakA, 250, 2650, 1.1f },
		{ OakB, -2450, 900, 1.0f }, { OakA, -2350, -1500, 1.1f }, { PineB, -1700, 2500, 1.0f },
		// a small gold oak and stepped pines left of the relay. Nothing stands behind its opening
		{ OakA, 4300, -800, 0.50f }, { PineA, 6300, -700, 0.90f }, { PineA, 7000, -1500, 1.2f }, { PineB, 7900, -650, 0.70f }, { PineA, 8200, -1900, 1.0f }, { OakA, 6100, 2100, 1.0f },
		// west: single trees with room round them. The gold one stands short of the depot, off the line of the road
		{ OakA, -9560, -820, 1.15f }, { OakB, -7330, 1380, 0.95f }, { PineB, -7030, -3560, 1.05f }, { OakB, -5080, -820, 1.0f }, { OakA, -8280, 2420, 1.1f }, { PineA, -6280, 1080, 0.85f }, { OakA, -10150, 1120, 0.95f }, { PineA, -11650, -1350, 1.2f }, { OakB, -4200, -1420, 0.9f },
	};
	return Trees;
}

/** Where the older scatter below gives way to the rules in ReachPlanting.inl, which plant the rest of the Reach. Without the valley's ground it goes on as it did. */
inline bool Ruled(const FVector2D& P) { return Valley::Map().Z && !Valley::InPatch(P); }
template <class F> void Wild(F&& Put);

/** Calls Put(Kind, Location, Rotation, Scale) for every object in the valley except the meadow plants. Collision is worked out from this. */
template <class F> void Scene(F&& Draw)
{
	// The depot's pack and its Alpha came after this wood, which stands back from them: everything taller than a knee, 9 to 10 m round each.
	auto Put = [&Draw](const EKind K, const FVector& At, const FRotator& Rot, const FVector& Scale)
	{
		const bool bTall = (K >= OakA && K <= PineB) || K == Bush || K == BoulderA || K == BoulderB;
		const FVector2D P(At.X, At.Y);
		if (!bTall || ((P - FVector2D(-13500, 900)).Size() > 1050 && (P - FVector2D(-12200, -2200)).Size() > 900)) Draw(K, At, Rot, Scale);
	};
	const FRotator Flat(0, 0, 0);
	const FVector One(1, 1, 1);
	for (int32 K = Ground; K <= Water; ++K) Put((EKind)K, FVector(0, 0, 0), Flat, One);
	const float SpanYaw = -60.f;
	Put(Fall, FVector(FallBase, WaterLevel), FRotator(0, SpanYaw, 0), One);
	Put(Birds, FVector(6200, -1500, 4300), Flat, One);
	for (int32 I = 0; I < 5; ++I) Put(Motes, FVector(-500 + 900 * I, (I % 2 ? 700 : -800), 30), FRotator(0, I * 71.f, 0), One);

	// ---- the aqueduct, right to left. Bays 7 and 8 have fallen.
	for (int32 I = 0; I < 13; ++I)
	{
		const float S = -6113.f + Bay * I;
		const FVector2D P = OnSpan(S);
		const FRotator Along(0, SpanYaw, 0), Back(0, SpanYaw + 180.f, 0);
		const FVector Low(P, 0), High(P, LowerTop);
		// only a narrow stub of bay 5 still clings to the whole arches, which leaves the relay's opening clear
		if (I == 5) Put(LowerBroken, FVector(OnSpan(S - 247.5f), 0), Along, FVector(0.55, 1, 1));
		else if (I == 7) Put(LowerBroken, Low, Back, FVector(1, 1, 0.94));
		else if (I != 6) Put(I % 3 == 1 ? LowerB : LowerA, Low, I % 2 ? Back : Along, One);
		if (I == 4) Put(UpperBroken, High, Along, One);
		else if (I == 8) Put(UpperBroken, High, Back, One);
		else if (I < 4 || I > 8) Put(I % 2 ? UpperB : UpperA, High, I % 4 > 1 ? Back : Along, One);
		const float Ground0 = Height(P);
		if (I >= 4 && I <= 8)
			for (int32 J = 0; J < 2; ++J)
			{
				if (I == 5 && J == 1) continue; // the steps rise here
				const FVector2D Q = OnSpan(S + 260 - 520 * J, -260 + 420 * Hash(I, J));
				Put(Rubble, FVector(Q, Height(Q) - 25), FRotator(0, 360 * Hash(I, J + 9), 0), One * (0.85f + 0.5f * Hash(I, J + 4)));
			}
		// ivy climbs the near faces and hangs from the channel
		if (Ground0 < 1100 && I != 6)
		{
			const bool bStump = I == 5 || I == 7;
			const float Pier = S + 450 * (I == 5 ? -1.f : I == 7 ? 1.f : Hash(I, 21) > 0.5f ? 1.f : -1.f);
			const float Tall = 0.9f + 0.5f * Hash(I, 22);
			Put(IvyWall, FVector(OnSpan(Pier, -232), Ground0 - 10), Along, FVector(I == 5 ? 0.6f : 1.f, 1, Tall));
			if (!bStump && Hash(I, 23) > 0.35f) Put(IvyHang, FVector(OnSpan(S + 300 * (Hash(I, 24) - 0.5f), -236), LowerTop + 10), Along, One * (1.1f + 0.5f * Hash(I, 25)));
			if (!bStump && I != 4 && I != 8) Put(IvyHang, FVector(OnSpan(S + 500 * (Hash(I, 26) - 0.5f), -170), LowerTop + 792), Along, One * (0.9f + 0.5f * Hash(I, 27)));
		}
	}

	// ---- the edge of the hunting ground
	for (const FSpot& E : Edge()) Put(E.Kind, E.At, E.Rot, One * E.Scale);
	Put(IvyWall, FVector(150, -1778, 0), FRotator(0, 188, 0), FVector(0.55, 0.9, 0.5));
	Put(IvyHang, FVector(905, -1588, 150), FRotator(0, 204, 0), One * 0.5f);
	for (int32 I = 0; I < 34; ++I) // brush and broken stone stitched between the big pieces
	{
		const float A = FMath::DegreesToRadians(I * 360.f / 34 + 7 * Hash(I, 31)), R = 1880 + 230 * Hash(I, 32);
		const FVector2D P(FMath::Cos(A) * R, FMath::Sin(A) * R);
		if (P.X < -900 && FMath::Abs(P.Y) < 330) continue; // the trail stays open
		if (PathDistance(P) < 190 || SunreachTown::Inside(P) > 0) continue;
		const bool bAhead = P.X > 1200; // keep brush low behind the machine
		if (Hash(I, 33) < 0.55f) Put(Bush, FVector(P, -8), FRotator(0, 360 * Hash(I, 34), 0), One * (bAhead ? 0.5f + 0.15f * Hash(I, 35) : 0.75f + 0.5f * Hash(I, 35)));
		else Put(Block, FVector(P, -14), FRotator(20 * Hash(I, 36) - 10, 360 * Hash(I, 34), 16 * Hash(I, 37) - 8), One * (0.5f + 0.5f * Hash(I, 35)));
	}
	for (int32 I = 0; I < 11; ++I) // the old service road, mostly swallowed by the meadow
	{
		if (I % 3 == 1) continue; // more sandy trail than paving
		const float X = -2250 + 225.f * I + 60 * Hash(I, 41);
		Put(Paver, FVector(X, 90.f * FMath::Sin(X * 0.0031f) + 90 * (Hash(I, 42) - 0.5f), 0), FRotator(0, 25 * (Hash(I, 43) - 0.5f) + 180 * (I % 2), 0), One);
	}

	for (const FPath& W : Paths())
	{
		const FVector2D D = W.B - W.A;
		const float Long = (float)D.Size(), Yaw = FMath::RadiansToDegrees(FMath::Atan2((float)D.Y, (float)D.X));
		for (float T = 70; T < Long - 30; T += 190)
		{
			const FVector2D P = W.A + D * (T / Long);
			if (P.X > 2580 && P.X < 3000) continue; // the bank is too steep for a flat slab
			Put(Paver, FVector(P, Height(P)), FRotator(0, Yaw + 20 * (Hash((int32)P.X, 92) - 0.5f), 0), FVector(0.85, 0.85, 1));
		}
	}

	// ---- across the creek: fallen aqueduct blocks laid as a ford, then a stair up the relay's plinth.
	// Every rise is 32 cm or less, and the blocks reach the bed so nothing hangs over the water.
	auto Stack = [&Put](const FVector2D& P, float Top, float Foot, float Yaw, const FVector& Size, int32 Seed)
	{
		const float Tall = 82.f * (float)Size.Z;
		for (float T = Top; T > Foot; T -= Tall - 3) Put(Block, FVector(P, T - Tall * 0.5f), FRotator(0, Yaw + 3 * (Hash(Seed, (int32)T) - 0.5f), 0), Size);
	};
	// Interlocking slabs leave a continuous path for both a boot and a machine's
	// wider stance. The visible blocks and server collision use this same layout.
	for (int32 I = 0; I < 4; ++I) Stack(OnRelay(736.f + 118.f * I, -110 + 10 * (Hash(I, 93) - 0.5f)), -68.f, -100.f, RelayYaw, FVector(1.08, 2.24, 1.5), 700 + I);
	for (int32 I = 0; I < 6; ++I) Stack(OnRelay(433.f + 40.f * I, -110), 94.f - 27.f * I, -105.f, RelayYaw + 90, FVector(1.58, 0.95, 1), 710 + I);
	for (int32 I = 0; I < 3; ++I) Stack(OnRelay(-0.8660f * (435 + 42 * I), 0.5f * (435 + 42 * I)), 92.f - 28.f * I, 12.f, RelayYaw + 240, FVector(1.58, 0.95, 1), 720 + I); // down the back
	// the plinth was cast for level ground. Packed stone carries its front and one footing where the bank falls away
	for (int32 I = 0; I < 24; ++I)
	{
		const float A = PI * I / 12;
		const FVector2D P = OnRelay(428 * FMath::Cos(A), 428 * FMath::Sin(A));
		if (Height(P) < -40) Stack(P, -34 + 10 * Hash(I, 94), Height(P) + 10, RelayYaw + 90 + 15 * I, FVector(1.1, 0.95, 1), 730 + I);
	}
	for (int32 I = 0; I < 8; ++I)
	{
		const bool bEnd = I < 4;
		const FVector2D P = bEnd ? OnRelay(-150.f + 100 * I, -700) : OnRelay(I % 2 ? 186.f : -186.f, I < 6 ? -590.f : -485.f);
		if (Height(P) < -40) Stack(P, -34 + 10 * Hash(I, 95), Height(P) + 10, bEnd ? RelayYaw : RelayYaw + 90, FVector(1.0, 0.95, 1), 760 + I);
	}

	// ---- a way up the aqueduct: fallen blocks stacked against its last standing pier, to a ledge above the plunge pool
	for (int32 I = 0; I < 9; ++I) Stack(OnSpan(-860.f - 45.f * I, -290), 50.f + 30.f * I, 5.f, 30.f, FVector(1.1, 1.35, 1.35), 770 + I);
	for (int32 I = 0; I < 2; ++I) Stack(OnSpan(-1315.f - 112.f * I, -300), 292.f, -50.f, 30.f, FVector(1.35, 1.35, 1.35), 780 + I);

	// ---- where the first region used to end: boulders and hazel, thinned now that people walk out between them
	for (int32 I = 0; I < 120; ++I)
	{
		if (I % 4 > 1) continue;
		const float A = 2 * PI * (I + 0.4f * Hash(I, 96)) / 120, R = Rim + 60 + 90 * Hash(I, 97), Size = 1.0f + 0.6f * Hash(I, 98);
		const FVector2D P(FMath::Cos(A) * R, FMath::Sin(A) * R), S = SpanFrame(P);
		if (P.X < 0) continue; // open to the west
		if (FMath::Abs(S.Y) < 330 && S.X < -900) continue; // the piers stand here
		if (Valley::RoadDistance(P) < 550) continue;
		const FRotator Spin(0, 360 * Hash(I, 99), 0);
		if (I % 2 == 0 || CreekDistance(P) < 480) Put(I % 8 ? BoulderA : BoulderB, FVector(P, Surface(P) - 20 * Size), Spin, One * Size);
		else Put(Bush, FVector(P, Surface(P) - 8), Spin, One * Size);
	}

	// The same in the west: shoulders of broken rock, then thicket, with the wood standing close behind. Two in five are left,
	// so there are ways through on every side.
	for (int32 I = 0; I < 140; ++I)
	{
		const float Along = (I + 0.5f * Hash(I, 201)) * EdgeLong / 140, Mood = EdgeMood(Along), Turn = 360 * Hash(I, 202);
		if (Hash(I, 215) > 0.4f || Valley::RoadDistance(OnRim(Along, 0)) < 650) continue;
		if (Mood > 0.52f || I % 3 == 0)
		{
			const float Size = (Mood > 0.52f ? 1.5f : 1.1f) + 0.8f * Hash(I, 203);
			const FVector2D P = OnRim(Along, 50 + 52 * Size);
			Put(I % 2 ? BoulderA : BoulderB, FVector(P, Surface(P) - 16 * Size), FRotator(16 * Hash(I, 204) - 8, Turn, 0), FVector(Size, Size, Size * (0.9f + 0.5f * Hash(I, 205))));
			if (Mood < 0.52f || Hash(I, 206) > 0.6f) continue;
			const float Small = 0.35f + 0.5f * Hash(I, 207); // what has rolled off it
			const FVector2D Q = OnRim(Along + 120, -30 - 190 * Hash(I, 208));
			Put(I % 2 ? BoulderB : BoulderA, FVector(Q, Surface(Q) - 18 * Small), FRotator(20 * Hash(I, 209), Turn + 90, 0), One * Small);
		}
		else for (int32 J = 0; J < 2; ++J)
		{
			const float Size = 1.0f + 0.65f * Hash(I, 210 + J);
			const FVector2D P = OnRim(Along + 115 * J, 40 + 150 * J);
			Put(Bush, FVector(P, Surface(P) - 10), FRotator(0, Turn + 130 * J, 0), One * Size);
		}
	}
	for (int32 I = 0; I < 190; ++I) // the wood behind it, thinner over the rock
	{
		const float Along = (I + 0.6f * Hash(I, 221)) * EdgeLong / 190, Mood = EdgeMood(Along), Size = 0.85f + 0.55f * Hash(I, 222);
		if (Along < 500 || Along > EdgeLong - 500 || Hash(I, 223) < 0.9f * Smooth(0.5f, 0.75f, Mood)) continue;
		const FVector2D P = OnRim(Along, 190 + 1000 * ((I * 89) % 144) / 144.f); // neighbours along the edge stand far apart in depth
		if (Ruled(P) || ShadesTown(P, 1600 * Size) || Valley::RoadDistance(P) < 380) continue;
		Put(Hash(I, 224) < 0.8f ? (I % 2 ? PineA : PineB) : (I % 2 ? OakA : OakB), FVector(P, Surface(P) - 15), FRotator(0, 360 * Hash(I, 225), 0), FVector(Size, Size, Size * (0.95f + 0.25f * Hash(I, 226))));
	}
	// Tall pines along the crest. The far ranges were cut to what the eastern disc can see, and from the high flanks
	// a strip of empty sky would show under some of them.
	for (int32 I = 0; I < 100; ++I)
	{
		const float Along = 700 + (I + 0.5f * Hash(I, 311)) * (EdgeLong - 1400) / 100, Size = 1.05f + 0.35f * Hash(I, 312);
		const FVector2D P = OnRim(Along, 1300 + 1300 * ((I * 37) % 64) / 64.f);
		if (Ruled(P) || Valley::RoadDistance(P) < 380) continue;
		Put(I % 2 ? PineB : PineA, FVector(P, Surface(P) - 20), FRotator(0, 360 * Hash(I, 313), 0), FVector(Size, Size, Size * (1 + 0.2f * Hash(I, 314))));
	}
	for (int32 I = 0; I < 15; ++I) // cliffs above it, out of the camera's reach
	{
		const float Size = 0.9f + 0.8f * Hash(I, 231);
		const FVector2D P = OnRim((I + 0.2f + 0.6f * Hash(I, 232)) * EdgeLong / 15, 430 + 520 * Size);
		if (P.X > -1200 || InValley(P, 600)) continue; // a crag has no collision
		Put(Crag, FVector(P, Surface(P) - 200 * Size), FRotator(0, 360 * Hash(I, 233), 0), FVector(1, 1, 0.8f + 0.6f * Hash(I, 234)) * Size);
	}

	// ---- the western valley: groves, their skirts and stones in the grass
	int32 Id = 0;
	for (const FGrove& G : Groves)
	{
		const float A = FMath::DegreesToRadians(G.Yaw), C = FMath::Cos(A), Sin = FMath::Sin(A);
		const int32 Seed = 1000 + 400 * Id++, NI = (int32)(1.3f * G.HalfX / G.Gap) + 1, NJ = (int32)(1.5f * G.HalfY / G.Gap) + 1;
		for (int32 J = -NJ; J <= NJ; ++J)
			for (int32 I = -NI; I <= NI; ++I)
			{
				const int32 K = Seed + (J + NJ) * (2 * NI + 1) + I + NI;
				const float X = (I + ((J + NJ) % 2) * 0.5f + 0.26f * (Hash(K, 241) - 0.5f)) * G.Gap, Y = (J * 0.87f + 0.26f * (Hash(K, 242) - 0.5f)) * G.Gap;
				const FVector2D P(G.X + X * C - Y * Sin, G.Y + X * Sin + Y * C);
				const float E = GroveEdge(G, P);
				if (E > 1 || Hash(K, 243) < 0.10f) continue; // a glade here and there
				const bool bPine = Hash(K, 244) < G.Pine;
				if (!Westward(P, -270) || OnWay(P, bPine ? 300 : 380, bPine ? 200 : 240) || Taken(P, 110) || Valley::RoadDistance(P) < 300) continue;
				bool bNear = false;
				for (const FTree& T : HeroTrees()) bNear |= FMath::Square(P.X - T.X) + FMath::Square(P.Y - T.Y) < 220000;
				for (const FOutcrop& O : Outcrops) bNear |= (P - FVector2D(O.X, O.Y)).Size() < 70 + 200 * O.Size;
				if (bNear || ShadesTown(P, 1650)) continue;
				const float Size = (bPine ? 0.95f : 0.85f) + 0.35f * Hash(K, 245) - 0.28f * Smooth(0.55f, 1.f, E); // the young ones are outside
				Put(bPine ? (K % 2 ? PineA : PineB) : (K % 2 ? OakA : OakB), FVector(P, Surface(P) - 15), FRotator(0, 360 * Hash(K, 246), 0), FVector(Size, Size, Size * (0.92f + 0.25f * Hash(K, 247))));
			}
		const int32 Brush = (int32)((G.HalfX + G.HalfY) / 42); // broken skirts of hazel, never a hedge
		for (int32 I = 0; I < Brush; ++I)
		{
			const float T = 2 * PI * (I + Hash(Seed + I, 251)) / Brush, Out = 0.72f + 0.42f * Hash(Seed + I, 252);
			const float X = FMath::Cos(T) * G.HalfX * Out, Y = FMath::Sin(T) * G.HalfY * Out;
			const FVector2D P(G.X + X * C - Y * Sin, G.Y + X * Sin + Y * C);
			if (Noise(P * 0.0026 + FVector2D(2, 8)) < 0.42f || !Westward(P, 0) || OnWay(P, 260, 150) || Taken(P, 70) || Valley::RoadDistance(P) < 200) continue;
			Put(Bush, FVector(P, Surface(P) - 10), FRotator(0, 360 * Hash(Seed + I, 253), 0), One * (0.6f + 0.65f * Hash(Seed + I, 254)));
		}
	}
	for (const FOutcrop& O : Outcrops)
	{
		const int32 Seed = (int32)O.X;
		for (int32 I = 0; I < 6; ++I)
		{
			const float Size = I ? O.Size * (0.22f + 0.34f * Hash(Seed, 260 + I)) : O.Size, T = 2 * PI * (I + Hash(Seed, 270 + I)) / 5, Out = I ? O.Size * (105 + 95 * Hash(Seed, 280 + I)) : 0.f;
			const FVector2D P(O.X + FMath::Cos(T) * Out, O.Y + FMath::Sin(T) * Out);
			if (OnWay(P, 240 + 100 * Size, 120 + 100 * Size) || Taken(P, 40 + 100 * Size)) continue;
			if (I == 4) Put(Bush, FVector(P, Surface(P) - 10), FRotator(0, 360 * T, 0), One * 0.8f);
			else Put((I + Id) % 2 ? BoulderA : BoulderB, FVector(P, Surface(P) - 18 * Size), FRotator(18 * Hash(Seed, 290 + I) - 9, 360 * Hash(Seed, 300 + I), 0), One * Size);
		}
		++Id;
	}

	// ---- creek stones, crags and woods
	for (int32 I = 0; I < 620; ++I)
	{
		const FVector2D P(-2500 + 12500 * Hash(I, 51), -8500 + 13500 * Hash(I, 52));
		const float C = CreekDistance(P);
		if (C > 430 || C < 120 || P.Size() < 2200) continue;
		if (WestReach::DistanceToSpine(P) > Valley::Kept || Valley::RoadDistance(P) < 320) continue; // past there the river runs in a bed of its own
		if (FordDistance(P) < 330 || (P - RelaySite).Size() < 620 || (P - OnRelay(0, -600)).Size() < 380 || (P - ReedbinderSite).Size() < 420 || StepsDistance(P) < 300) continue;
		const float Size = 0.16f + 0.5f * FMath::Square(Hash(I, 53));
		Put(I % 2 ? BoulderA : BoulderB, FVector(P, Height(P) - 20 * Size), FRotator(30 * Hash(I, 54), 360 * Hash(I, 55), 0), One * Size);
	}
	for (int32 I = 0; I < 90; ++I)
	{
		const float A = 2 * PI * Hash(I, 61), R = 5200 + 9500 * Hash(I, 62);
		const FVector2D P(FMath::Cos(A) * R, FMath::Sin(A) * R), S = SpanFrame(P);
		const float Z = Surface(P);
		const float Size = 0.8f + 1.1f * Hash(I, 65);
		if (InValley(P, 800)) continue;
		if (Z < 900 || (FMath::Abs(S.Y) < 1400 && S.X > -6800 && S.X < 7800)) continue;
		if (Westward(P, 430 + 520 * Size)) continue; // crags are scenery, so none within reach of a Seeker or the camera
		Put(Crag, FVector(P, Z - 160), FRotator(0, 360 * Hash(I, 63), 0), FVector(1, 1, 0.8 + 0.7 * Hash(I, 64)) * Size);
	}
	// tall stacks that break the skyline left of the relay, paler with each step back
	for (const FVector& C : { FVector(9400, -3900, 2.0), FVector(10200, -5400, 2.3), FVector(10500, -1500, 1.35), FVector(11700, -1150, 1.0) })
	{
		const FVector2D P(C.X, C.Y);
		if (InValley(P, 800)) continue;
		Put(Crag, FVector(P, Surface(P) - 190 * C.Z), FRotator(0, 360 * Hash((int32)C.X, 66), 0), FVector(0.85, 0.85, 1.6) * C.Z);
	}
	for (const FTree& T : HeroTrees()) { const FVector2D P(T.X, T.Y); Put(T.Kind, FVector(P, Surface(P) - 15), FRotator(0, 360 * Hash((int32)T.X, (int32)T.Y), 0), One * T.Scale); }
	for (int32 I = 0; I < 2100; ++I)
	{
		const float A = 2 * PI * Hash(I, 71), R = 2700 + 13500 * FMath::Pow(Hash(I, 72), 0.75f);
		const FVector2D P(FMath::Cos(A) * R, FMath::Sin(A) * R), S = SpanFrame(P);
		const float Z = Surface(P), C = CreekDistance(P), Grove = Noise(P * 0.00062 + FVector2D(5, 1));
		const bool bSpan = FMath::Abs(S.Y) < 620 && S.X > -6900 && S.X < 7900;
		const float Bearing = FMath::RadiansToDegrees(FMath::Atan2((float)P.Y, (float)P.X + 1400));
		// nothing tall may stand between the hunter and the aqueduct, or in the gap beyond it
		const bool bView = Bearing > -33 && Bearing < 40 && (S.Y < 0 || (Bearing > -14 && Bearing < 6 && R < 15500));
		// and nothing may shade the machine: step back along the sun from the hunting ground
		const bool bSunLane = P.Y < 0 && FMath::Abs((float)P.X - 300 - (float)P.Y * 0.625f) < 650 && P.Y > -3700;
		if (WorkshopDistance(P) < 650 || PathDistance(P) < 300 || SunreachTown::Inside(P) > 0 || SunreachTown::WallGap(P) < 380) continue;
		if (Ruled(P) || Westward(P, 190) || OnWay(P, 380, 240) || Valley::RoadDistance(P) < 420) continue; // the groves above stand there instead
		if (bSpan || bView || bSunLane || C < 620 || Grove < FMath::Lerp(0.56f, 0.34f, Smooth(300, 2600, Z))) continue;
		bool bNear = false;
		for (const FTree& T : HeroTrees()) bNear |= FMath::Square(P.X - T.X) + FMath::Square(P.Y - T.Y) < 360000;
		if (bNear || ShadesTown(P, 1600)) continue;
		const float Pine = Smooth(200, 2400, Z) * 0.65f + 0.2f, K = Hash(I, 73), Size = 0.75f + 0.55f * Hash(I, 74);
		Put(K < Pine ? (I % 2 ? PineA : PineB) : (I % 2 ? OakA : OakB), FVector(P, Surface(P) - 15), FRotator(0, 360 * Hash(I, 75), 0), FVector(Size, Size, Size * (0.9f + 0.25f * Hash(I, 76))));
	}
	for (int32 I = 0; I < 1700; ++I)
	{
		const float A = 2 * PI * Hash(I, 81), R = 2250 + 8200 * Hash(I, 82);
		const FVector2D P(FMath::Cos(A) * R, FMath::Sin(A) * R), S = SpanFrame(P);
		const float C = CreekDistance(P);
		if (Ruled(P) || C < 430 || Noise(P * 0.0013 + FVector2D(2, 8)) < 0.52f || FMath::Abs(P.Y) < 260 && P.X < 0) continue;
		const bool bLow = P.X > 1500 && FMath::Abs((float)P.Y) < 1500; // open view down the valley
		if (FMath::Abs(S.Y) < 260 || (P - RelaySite).Size() < 760) continue;
		if (SunreachTown::Inside(P) > 0 || SunreachTown::WallGap(P) < 150 || SunreachTown::TreadGap(P) < 130) continue;
		if (WorkshopDistance(P) < 110 || PathDistance(P) < 210 || FordDistance(P) < 300 || StepsDistance(P) < 260 || (P - ReedbinderSite).Size() < 420) continue;
		if (OnWay(P, 260, 150) || Taken(P, 70) || Valley::RoadDistance(P) < 230) continue;
		Put(Bush, FVector(P, Surface(P) - 10), FRotator(0, 360 * Hash(I, 83), 0), One * ((bLow ? 0.45f : 0.7f) + 0.55f * Hash(I, 84)));
	}
	Wild(Put);
}

/** Which of Count looks a clump takes. One kind leads in each stand a few metres across, with strays of the others. */
inline int32 Variant(const FVector2D& P, int32 Count)
{
	const float Stand = Noise(P * 0.0041 + FVector2D(41, 7)), Stray = Hash((int32)FMath::Floor(P.X * 4), (int32)FMath::Floor(P.Y * 4));
	return FMath::Clamp((int32)((Stand * 0.9f + Stray * 0.7f - 0.3f) * Count), 0, Count - 1);
}
/**
 * One cell of the first region's meadow: a jittered grid with at most one plant in each, so nothing ever stacks up.
 * False past the end of it, where the rules in ReachPlanting.inl go on. Grass and flowers are in nobody's way. Safe on any thread.
 */
template <class F> bool MeadowCell(const int32 I, const int32 J, F&& Put)
{
	constexpr float Cell = 27.f, Radius = 5600.f;
	const int32 Id = J * 4096 + I;
	const FVector2D P((I + Hash(Id, 1)) * Cell, (J + Hash(Id, 2)) * Cell);
	const float R = (float)P.Size();
	const float Edge0 = (float)WestReach::DistanceToSpine(P); // the same as R in the east
	if (Edge0 > Radius) return false;
	float Thin = FMath::Lerp(1.f, 0.30f, Smooth(1700, Radius, R));
	const float West = P.X < -3000 ? Smooth(3000, 5000, -(float)P.X) : 0.f;
	if (West > 0) // deep meadow in some stretches and light sward in others, thinning only past the edge
		Thin = FMath::Lerp(Thin, FMath::Lerp(0.36f, 0.62f, Smooth(0.38f, 0.62f, Noise(P * 0.00092 + FVector2D(51, 9)))) * (1 - 0.5f * Smooth(4500, Radius, Edge0)), West);
	const float Bare = Worn(P);
	if (Hash(Id, 3) > Thin * (1 - Bare * 1.04f)) return true;
	const float C = CreekDistance(P);
	if ((R > 2100 && C < 395) || (P - RelaySite).Size() < 470) return true;
	const float Town = SunreachTown::Inside(P), Wall = Town > 0 ? SunreachTown::WallGap(P) : 1000.f, Tread = P.X > -2900 ? SunreachTown::TreadGap(P) : 1000.f;
	if (TerraceDistance(P) < 15 || Wall < 6 || PathDistance(P) < 55 + 55 * Hash(Id, 7) || StepsDistance(P) < 100) return true;
	const float Way = Valley::RoadDistance(P); // the roads that leave for the rest of the valley
	if (Way < 110 + 70 * Hash(Id, 7)) return true;
	float Shade = 0, Trodden = FMath::Max(Smooth(150, 20, Tread), Smooth(420, 170, Way)); // people wear the verges of a path short
	if (P.X < -2600)
	{
		const float Road = (float)WestReach::RoadDistance(P), Byway = (float)WestReach::BywayDistance(P), Site = SiteEdge(P);
		if (Road < 150 + 80 * Hash(Id, 7) || Byway < 35 + 60 * Hash(Id, 7) || WestReach::NearGather(P)) return true;
		if (Hash(Id, 9) > 0.12f + 0.88f * Smooth(0.35f, 1.05f, Site)) return true;
		Trodden = FMath::Max3(Trodden, 1 - Smooth(0.7f, 1.2f, Site), FMath::Max(1 - Smooth(190, 520, Road), 1 - Smooth(70, 220, Byway)));
		Shade = 1 - Smooth(0.75f, 1.12f, NearestGrove(P));
	}
	const float Big = Noise(P * 0.0019), Fine = Noise(P * 0.0083 + FVector2D(4, 4)), Kind = Hash(Id, 4), Size = Hash(Id, 5);
	const float Meadow = Smooth(900, 1900, R), Wet = (1 - Smooth(450, 1100, C)) * Smooth(2000, 2500, R);
	const FVector At(P, Surface(P) - 1.5f);
	const float Uneven = 0.74f + 0.52f * Noise(P * 0.0105 + FVector2D(7, 23)); // seed heads rise and dip every metre or so
	const float Far = 1 + 0.5f * Smooth(2600, Radius, R); // wider clumps cover thinner planting
	auto Plant = [&](EKind K, float Wide, float Tall)
	{
		const float Yaw = K >= Daisy ? SunYaw + 180 + 150 * (Hash(Id, 6) - 0.5f) : 360 * Hash(Id, 6); // flowers turn to the sun
		Put(K, At, FRotator(0, Yaw, 0), FVector(Wide * Far, Wide * Far, Tall));
	};
	// In the settlement feet and goats keep it down. It grows out only where nobody walks: along the foot of a wall or a fence.
	// Above the town the ground climbs towards the camera, so seed heads there would fill the view behind the Lodge.
	const bool bBank = P.X > -2200 && P.X < 1900 && P.Y < -2950 && P.Y > -4500;
	if (Town > 0.35f)
	{
		bool bSown = false; // the two drifts inside the walls
		for (const FDrift& D : Drifts()) bSown |= D.Kind != GrassSeed && FMath::Square((P.X - D.X) / D.HalfX) + FMath::Square((P.Y - D.Y) / D.HalfY) < 1;
		const float Foot = Wall < 45 ? 1 - Trodden : 0.f;
		if (!bSown)
		{
			if (Foot > 0.3f && Kind < 0.5f) Plant(GrassA, 0.75f + 0.3f * Size, 0.55f + 0.35f * Size);
			else if (Foot > 0.3f && Kind > 0.95f) Plant(Fern, 0.6f + 0.3f * Size, 0.6f + 0.3f * Size);
			else if (Kind < 0.62f * (1 - 0.6f * Trodden)) Plant(Kind < 0.13f ? Clover : GrassShort, 0.9f + 0.4f * Size, 0.55f + 0.4f * Size);
			return true;
		}
	}
	// under the trees: fern and clover, with the meadow coming in where the light does
	if (Kind < 0.72f * Shade) { Plant(Kind < 0.34f * Shade ? Fern : Clover, 0.9f + 0.5f * Size, 0.8f + 0.5f * Size); return true; }
	bool bDrift = false;
	for (const FDrift& D : Drifts())
	{
		const float Edge2 = (float)(FMath::Square((P.X - D.X) / D.HalfX) + FMath::Square((P.Y - D.Y) / D.HalfY)) + 1.2f * (Fine - 0.5f);
		if (Kind >= D.Fill * (1 - Smooth(0.45f, 1.20f, Edge2))) continue;
		const bool bGuest = D.Kind != GrassSeed && Hash(Id, 8) > 0.90f; // a few neighbours of another colour
		Plant(!bGuest ? D.Kind : D.Kind == Poppy || D.Kind == Butter ? Daisy : Butter, 0.95f + 0.45f * Size, D.Tall * (1 - 0.4f * Trodden) * (0.66f + 0.5f * Size) * (D.Kind == GrassSeed ? Uneven : 1.f));
		bDrift = true;
		break;
	}
	if (bDrift) return true;
	// flowers grow in drifts, one colour at a time. Warm reds stay out of the hunting ground.
	const float Drift = Noise(P * 0.0027 + FVector2D(31, 17)), Hue = Noise(P * 0.0014 + FVector2D(13, 47));
	const float Bloom = Smooth(0.60f, 0.80f, Drift) * 0.22f * Meadow * FMath::Max(Wet, 0.18f); // strays by the water, hardly any elsewhere
	if (Kind < Bloom)
	{
		const EKind K = Hue < 0.40f ? Daisy : Hue < 0.58f ? Bell : Hue < 0.72f || R < 1500 ? Butter : Poppy;
		Plant(K, 0.8f + 0.4f * Size, (K == Bell && R < 1300 ? 0.55f : 0.72f) + 0.4f * Size);
		return true;
	}
	if (Wet > 0.2f && Kind > 1 - 0.30f * Wet) { Plant(Fern, 0.8f + 0.5f * Size, 0.8f + 0.5f * Size); return true; }
	if (R > 1700 && Kind > 0.985f) { Plant(Fern, 0.7f + 0.4f * Size, 0.7f + 0.4f * Size); return true; }
	// ankle high where the fight is, knee high beyond it
	// a low sward towards the pool, so water shows under the arches
	const float Look = FMath::RadiansToDegrees(FMath::Atan2((float)P.Y, (float)P.X + 1400));
	const float Open = Smooth(3, 8, Look) * Smooth(36, 29, Look) * Smooth(1500, 2100, R);
	const float Tall = FMath::Lerp(0.55f, 1.12f, Meadow) * (0.66f + 0.5f * Big + 0.28f * Fine) * (1 - 0.45f * Bare) * (1 - 0.58f * Open) * (1 - 0.5f * Trodden) * (bBank ? 0.62f : 1.f);
	if (Kind > 0.90f - 0.2f * Fine && R < 3200) Plant(Clover, 0.9f + 0.5f * Size, 0.8f + 0.4f * Size);
	else if (!bBank && Meadow > 0.3f && Open < 0.3f && Trodden < 0.5f && Kind > 0.80f - 0.45f * Smooth(0.5f, 0.75f, Big)) Plant(GrassSeed, 0.9f + 0.35f * Size, Tall * (0.8f + 0.4f * Size) * Uneven);
	else if ((Meadow < 0.55f || Trodden > 0.6f) && Kind < 0.45f) Plant(GrassShort, 0.95f + 0.4f * Size, 0.7f + 0.5f * Size);
	else Plant(GrassA, 0.9f + 0.4f * Size, Tall * (0.8f + 0.4f * Size));
	return true;
}
/** The first region's grass and flowers. The offline checks look at all of it at once; the game draws squares of it, see ReachMeadow.cpp. */
template <class F> void Grasses(F&& Put)
{
	const int32 N = (int32)(5600.f / 27.f), Far0 = (int32)(WestReach::Extension / 27.f);
	for (int32 J = -N; J < N; ++J) for (int32 I = -N - Far0; I < N; ++I) MeadowCell(I, J, Put);
}
}
#include "ReachPlanting.inl"
namespace Reach
{
template <class F> void Layout(F&& Put) { Scene(Put); Grasses(Put); }
}
// <<< layout

/** Trees further than this from where anyone can stand keep their own baked shade and cast none. So does all brush. They are ordinary meshes, and together they filled the shadow maps' queue. */
constexpr double ShadeWithin = 750;
bool CastsShade(const int32 Kind, const FVector2D& P) { return Kind < Reach::OakA || Kind > Reach::PineB || (Reach::Ruled(P) ? Valley::Inside(P) > -ShadeWithin : WestReach::DistanceToSpine(P) < Reach::Rim + ShadeWithin); }

struct FLook
{
	const TCHAR* Mesh;
	bool bShadow;
	float Cull;      // cm, 0 never
	int32 WindWithin; // cm, wind stops beyond this so shadow pages stay cached. 0 means the mesh has no wind or always moves
	const TCHAR* Stand; // trial mesh used until reach_import.py has run
};
const FLook Looks[Reach::KindCount] = {
	{ TEXT("SM_ReachGround"), true, 0, 0, TEXT("SM_Ground") }, { TEXT("SM_ReachMountains"), false, 0, 0, nullptr }, { TEXT("SM_ReachWater"), false, 0, 0, nullptr },
	{ TEXT("SM_ReachFall"), false, 0, 0, nullptr }, { TEXT("SM_ReachBirds"), false, 0, 0, nullptr }, { TEXT("SM_ReachMotes"), false, 0, 0, nullptr },
	{ TEXT("SM_ReachLowerA"), true, 0, 0, nullptr }, { TEXT("SM_ReachLowerB"), true, 0, 0, nullptr }, { TEXT("SM_ReachLowerBroken"), true, 0, 0, nullptr },
	{ TEXT("SM_ReachUpperA"), true, 0, 0, nullptr }, { TEXT("SM_ReachUpperB"), true, 0, 0, nullptr }, { TEXT("SM_ReachUpperBroken"), true, 0, 0, nullptr },
	{ TEXT("SM_ReachRubble"), true, 0, 0, nullptr }, { TEXT("SM_ReachWall"), true, 0, 0, nullptr }, { TEXT("SM_ReachGate"), true, 0, 0, nullptr },
	{ TEXT("SM_ReachBlock"), true, 0, 0, TEXT("SM_Rock") }, { TEXT("SM_ReachBoulderA"), true, 0, 0, TEXT("SM_Rock") }, { TEXT("SM_ReachBoulderB"), true, 0, 0, TEXT("SM_Rock") },
	{ TEXT("SM_ReachCrag"), true, 0, 0, nullptr }, { TEXT("SM_ReachPaver"), false, 0, 0, nullptr },
	{ TEXT("SM_ReachIvyWall"), false, 0, 2500, nullptr }, { TEXT("SM_ReachIvyHang"), false, 0, 2500, nullptr },
	{ TEXT("SM_ReachOakA"), true, 0, 4500, TEXT("SM_TreeA") }, { TEXT("SM_ReachOakB"), true, 0, 4500, TEXT("SM_TreeB") },
	{ TEXT("SM_ReachPineA"), true, 0, 4500, TEXT("SM_TreeA") }, { TEXT("SM_ReachPineB"), true, 0, 4500, TEXT("SM_TreeB") },
	{ TEXT("SM_ReachBush"), false, 11000, 3000, nullptr },
	{ TEXT("SM_ReachGrassA"), false, 6400, 4000, TEXT("SM_GrassA") }, { TEXT("SM_ReachGrassSeed"), false, 6400, 4000, TEXT("SM_GrassB") }, { TEXT("SM_ReachGrassShort"), false, 3600, 2500, TEXT("SM_GrassC") },
	{ TEXT("SM_ReachClover"), false, 3200, 2000, TEXT("SM_GrassC") }, { TEXT("SM_ReachFern"), false, 5600, 3000, TEXT("SM_GrassB") },
	{ TEXT("SM_ReachDaisy"), false, 5600, 3000, TEXT("SM_Bloom") }, { TEXT("SM_ReachBell"), false, 5600, 3000, TEXT("SM_Bloom") },
	{ TEXT("SM_ReachButter"), false, 5600, 3000, TEXT("SM_Bloom") }, { TEXT("SM_ReachPoppy"), false, 5600, 3000, TEXT("SM_Bloom") },
};

UStaticMesh* ReachMesh(const FLook& L)
{
	auto Find = [](const TCHAR* Folder, const TCHAR* Name) { return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), Folder, Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet); };
	if (UStaticMesh* M = Find(TEXT("/Game/Hunt/Reach/Meshes"), L.Mesh)) return M;
	return L.Stand ? Find(TEXT("/Game/Calyx/Meshes"), L.Stand) : nullptr;
}

/** Finer grass and flowers for the walkable valley, from scripts/meadow_import.py. They wear the same plant material. See design/meadow.md. */
struct FMeadow { Reach::EKind Kind; TArray<const TCHAR*> Meshes; };
const TArray<FMeadow>& Meadow()
{
	static const TArray<FMeadow> List = {
		{ Reach::GrassA, { TEXT("SM_MeadowBladeA"), TEXT("SM_MeadowBladeB") } },
		{ Reach::GrassSeed, { TEXT("SM_MeadowSeedA"), TEXT("SM_MeadowSeedB"), TEXT("SM_MeadowSeedC") } },
		{ Reach::Daisy, { TEXT("SM_MeadowDaisyA"), TEXT("SM_MeadowDaisyB") } },
		{ Reach::Bell, { TEXT("SM_MeadowBellA"), TEXT("SM_MeadowBellB") } },
		{ Reach::Butter, { TEXT("SM_MeadowButter") } },
		{ Reach::Poppy, { TEXT("SM_MeadowPoppyA"), TEXT("SM_MeadowPoppyB") } },
	};
	return List;
}
/** Every look of one kind. Falls back to the single Reach mesh until all of them have been imported. */
TArray<UStaticMesh*> MeshesFor(const int32 Kind, int32& Older)
{
	TArray<UStaticMesh*> Out;
	if (const FMeadow* Set = Meadow().FindByPredicate([Kind](const FMeadow& F) { return F.Kind == Kind; }))
	{
		for (const TCHAR* Name : Set->Meshes)
			if (UStaticMesh* Found = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Hunt/Meadow/Meshes/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet)) Out.Add(Found);
		if (Out.Num() == Set->Meshes.Num()) return Out;
		Out.Reset();
		++Older;
	}
	if (UStaticMesh* Found = ReachMesh(Looks[Kind])) Out.Add(Found);
	return Out;
}

/** Second colourings of meshes the meadow already has. Each is a repaint of the mesh's own vertex colours. */
enum EPaint : int32 { Plain, Pink, Ivory, Pale, Lush, Gold, PaintCount };
EPaint PaintAt(const int32 Kind, const FVector2D& P)
{
	switch (Kind)
	{
	case Reach::Poppy: // red only far out, where it cannot be taken for a signal from the machine
		if (P.Size() > 3000 && Reach::Noise(P * 0.0011 + FVector2D(9, 27)) > 0.58f) return Plain;
		return Reach::Noise(P * 0.0036 + FVector2D(3, 40)) < 0.40f ? Ivory : Pink;
	case Reach::GrassSeed: return P.Size() < 2000 || Reach::Noise(P * 0.0015 + FVector2D(17, 6)) > 0.42f ? Pale : Plain;
	case Reach::GrassA: return Reach::Noise(P * 0.0019 + FVector2D(29, 12)) > 0.46f ? Lush : Plain;
	case Reach::OakA: case Reach::OakB: return Reach::Turning(P) ? Gold : Plain;
	default: return Plain;
	}
}
FColor Repaint(const FColor& C, const EPaint Paint)
{
	auto Mix = [&C](const FVector& A, const FVector& B, const float T) { const FVector V = FMath::Lerp(A, B, FMath::Clamp(T, 0.f, 1.f)); return FColor((uint8)V.X, (uint8)V.Y, (uint8)V.Z, C.A); }; // alpha is wind
	const FVector Was(C.R, C.G, C.B);
	const bool bPetal = C.R > 110 && C.R > C.G * 1.5f;
	switch (Paint)
	{
	case Pink: return bPetal ? Mix(FVector(190, 74, 112), FVector(238, 150, 176), (C.R - 148) / 70.f) : C;
	case Ivory: return bPetal ? Mix(FVector(214, 184, 122), FVector(244, 234, 208), (C.R - 148) / 70.f) : C;
	case Pale: return C.R > 140 && C.R > C.G ? Mix(Was, FVector(240, 226, 184), 0.60f) : C;
	case Lush: return C.G >= C.R ? Mix(Was, FVector(C.R * 0.86f, FMath::Min(255.f, C.G * 1.12f), C.B * 0.95f), 1.f) : C;
	case Gold: return FColor((uint8)FMath::Min(255.f, C.R * 1.15f), 255, C.B, C.A); // leaves read R as shade, G as how far they have turned
	default: return C;
	}
}
/** Gives one component its own vertex colours. Call before it registers. False if the mesh's colours cannot be read here. */
bool PaintMesh(UStaticMeshComponent* H, const UStaticMesh* Mesh, const EPaint Paint)
{
	const FStaticMeshRenderData* Data = Mesh->GetRenderData();
	if (!Data || Data->LODResources.Num() == 0) return false;
	const int32 Levels = Data->LODResources.Num();
	for (int32 I = 0; I < Levels; ++I)
	{
		const FStaticMeshLODResources& Level = Data->LODResources[I];
		const FColorVertexBuffer& Source = Level.VertexBuffers.ColorVertexBuffer;
		if (!Source.GetVertexData() || Source.GetNumVertices() == 0 || (int32)Source.GetNumVertices() != Level.GetNumVertices()) return false;
	}
	H->SetLODDataCount(Levels, Levels);
	for (int32 I = 0; I < Levels; ++I)
	{
		const FColorVertexBuffer& Source = Data->LODResources[I].VertexBuffers.ColorVertexBuffer;
		TArray<FColor> Colors;
		Colors.Reserve(Source.GetNumVertices());
		for (uint32 V = 0; V < Source.GetNumVertices(); ++V) Colors.Add(Repaint(Source.VertexColor(V), Paint));
		FColorVertexBuffer* Buffer = new FColorVertexBuffer; // the component's LOD entry owns and releases it
		Buffer->InitFromColorArray(Colors);
		H->LODData[I].OverrideVertexColors = Buffer;
		BeginInitResource(Buffer);
	}
	return true;
}

/** One component for a kind of plant or stone, registered and empty. False in bPainted if it had to keep the mesh's own colours. */
UHierarchicalInstancedStaticMeshComponent* MakeInstances(AActor& Owner, const int32 K, UStaticMesh* Mesh, const EPaint Paint, const bool bShadow, bool& bPainted)
{
	const FLook& L = Looks[K];
	UHierarchicalInstancedStaticMeshComponent* H = NewObject<UHierarchicalInstancedStaticMeshComponent>(&Owner);
	H->SetupAttachment(Owner.GetRootComponent());
	H->SetMobility(EComponentMobility::Static);
	H->SetStaticMesh(Mesh);
	bPainted = Paint == Plain || PaintMesh(H, Mesh, Paint);
	// a red poppy must never stand in for a pink one beside the machine
	if (!bPainted && (Paint == Pink || Paint == Ivory)) if (UStaticMesh* White = ReachMesh(Looks[Reach::Daisy])) H->SetStaticMesh(White);
	H->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	H->SetCastShadow(bShadow);
	if (!bShadow) H->SetAffectDistanceFieldLighting(false); // meadow, water and far ridges stay out of Lumen's scene
	if (L.Cull > 0) H->SetCullDistances((int32)(L.Cull * 0.7f), (int32)L.Cull);
	if (L.WindWithin > 0) H->SetWorldPositionOffsetDisableDistance(L.WindWithin);
	// Keep the cached shade while the leaves sway. Redrawing it for the oaks' wind took half of every frame on the western road.
	if (K == Reach::OakA || K == Reach::OakB || K == Reach::PineA || K == Reach::PineB || K == Reach::Bush)
		H->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Rigid;
	H->RegisterComponent();
	return H;
}

// ---- the looks ReachMeadow.cpp draws: a kind, a colouring and one of its meshes
constexpr int32 MostMeshes = 4;
int32 LookOf(const int32 Kind, const int32 Paint, const int32 Mesh) { return (Kind * PaintCount + Paint) * MostMeshes + Mesh; }
const TArray<UStaticMesh*>& GrassMeshes(const int32 Kind) // the meadow component keeps them loaded
{
	static TArray<TWeakObjectPtr<UStaticMesh>> Held[Reach::KindCount];
	static TArray<UStaticMesh*> Out;
	int32 Older = 0;
	if (Held[Kind].IsEmpty() || !Held[Kind][0].IsValid())
	{
		Held[Kind].Reset();
		for (UStaticMesh* M : MeshesFor(Kind, Older)) Held[Kind].Add(M);
	}
	Out.Reset();
	for (const TWeakObjectPtr<UStaticMesh>& M : Held[Kind]) Out.Add(M.Get());
	return Out;
}
/** How many meshes a kind is meant to have, for the threads that may not load them. If some are missing the last one that is there stands in. */
int32 MeshCount(const int32 Kind) { const FMeadow* Set = Meadow().FindByPredicate([Kind](const FMeadow& F) { return F.Kind == Kind; }); return Set ? Set->Meshes.Num() : 1; }
}

float ReachMeadow::TileSize() { return Reach::TileCells * Reach::GrassCell; }

TArray<ReachMeadow::FGroup> ReachMeadow::Plant(const FIntPoint Tile, const float Density)
{
	TArray<FGroup> Out;
	TMap<int32, int32> Known;
	Reach::GrassTile(Tile.X, Tile.Y, [&](const Reach::EKind K, const FVector& At, const FRotator& Rot, const FVector& Scale)
	{
		const FVector2D P(At.X, At.Y);
		if (Density < 1 && Reach::Hash((int32)P.X, (int32)P.Y) > Density) return;
		if (RoadCartRoute::Covers(P) || LodgeBoardCovers(P) || SunreachGather::Covers(P)) return;
		const int32 Count = MeshCount(K), Look = LookOf(K, PaintAt(K, P), Count > 1 ? Reach::Variant(P, Count) : 0);
		const int32* Group = Known.Find(Look);
		if (!Group) { Group = &Known.Add(Look, Out.Num()); Out.AddDefaulted_GetRef().Look = Look; }
		Out[*Group].At.Add(FTransform(Rot, At, Scale));
	});
	return Out;
}

UHierarchicalInstancedStaticMeshComponent* ReachMeadow::Make(AActor& Owner, const int32 Look)
{
	const int32 Kind = Look / MostMeshes / PaintCount;
	const TArray<UStaticMesh*>& Found = GrassMeshes(Kind);
	if (Found.IsEmpty()) return nullptr;
	bool bPainted = true;
	UHierarchicalInstancedStaticMeshComponent* H = MakeInstances(Owner, Kind, Found[FMath::Min(Look % MostMeshes, Found.Num() - 1)], (EPaint)(Look / MostMeshes % PaintCount), false, bPainted);
	static bool bSaid = false;
	if (!bPainted && !bSaid) UE_LOG(LogCalyx, Warning, TEXT("Reach meadow: a colouring fell back. Turn on Allow CPU Access for the poppy and grass meshes."));
	bSaid |= !bPainted;
	return H;
}

TArray<UStaticMesh*> ReachMeadow::Meshes()
{
	TArray<UStaticMesh*> Out;
	int32 Older = 0, Missing = 0;
	for (int32 K = Reach::GrassA; K < Reach::KindCount; ++K)
	{
		const TArray<UStaticMesh*> Found = MeshesFor(K, Older);
		Missing += Found.IsEmpty();
		Out.Append(Found);
	}
	if (Older) UE_LOG(LogCalyx, Warning, TEXT("Reach meadow: %d kinds of plant use their older mesh. Run scripts/meadow_import.py in the editor."), Older);
	if (Missing) UE_LOG(LogCalyx, Warning, TEXT("Reach meadow: %d kinds of plant have no mesh. Run scripts/reach_import.py in the editor."), Missing);
	return Out;
}

// ---------------------------------------------------------------- what is solid

static_assert(Reach::Rim == ReachTraversal::Rim && Reach::Rim == WestReach::Radius, "The stones at the edge must stand where the edge is");

float ReachTraversal::SurfaceZ(const FVector2D& XY) { return Reach::Surface(XY); }
float ReachTraversal::Moved(const FVector2D& XY) { return Reach::Surface(XY) - Reach::Height(XY); }

TArray<FReachSolid> ReachSolids()
{
	TArray<FReachSolid> Out;
	// a box between two corners, in the frame of the thing it belongs to
	auto AddBox = [&Out](const FTransform& Frame, const FVector& Lo, const FVector& Hi, const bool bStep = true)
	{
		FReachSolid& S = Out.AddDefaulted_GetRef();
		S.At = FTransform(Frame.GetRotation(), Frame.TransformPosition((Lo + Hi) * 0.5));
		S.Half = (Hi - Lo) * 0.5 * Frame.GetScale3D();
		S.bStep = bStep;
	};
	auto AddTrunk = [&Out](const FVector& Middle, const float Radius, const float HalfHeight)
	{
		FReachSolid& S = Out.AddDefaulted_GetRef();
		S.Shape = EReachShape::Trunk;
		S.At = FTransform(Middle);
		S.Half = FVector(Radius, Radius, HalfHeight);
		S.bStep = S.bCamera = false;
	};
	auto AddHull = [&Out](const TCHAR* Name, const FTransform& At)
	{
		FReachSolid& S = Out.AddDefaulted_GetRef();
		S.Shape = EReachShape::Hull;
		S.At = At;
		S.Hull = Name;
	};

	// ---- the hand-placed stones round the hunting ground, exactly as the hunt was tuned
	for (const Reach::FSpot& E : Reach::Edge())
	{
		const FTransform At(FRotator(0, E.Rot.Yaw, 0), FVector(E.At.X, E.At.Y, E.Half.Z));
		if (E.Half.X > 0) AddBox(At, -E.Half, E.Half, false);
		if (E.Kind == Reach::Gate) // one whole pier and one stump, with 236 cm between them
		{
			AddBox(At, FVector(-238, -44, -40), FVector(-118, 44, 350), false);
			AddBox(At, FVector(118, -44, -40), FVector(234, 44, 118), false);
		}
	}

	// ---- everything else that stands within reach, from the placements that are drawn
	Reach::Scene([&](const Reach::EKind K, const FVector& At, const FRotator& Rot, const FVector& Scale)
	{
		// From the middle, or from the line west of it. Whatever stands on the rest of the valley's ground counts as near.
		const double R = Reach::InValley(FVector2D(At.X, At.Y), 500) ? 0.0 : WestReach::DistanceToSpine(FVector2D(At.X, At.Y));
		const FTransform Frame(Rot, At, Scale);
		const float Wide = (float)Scale.X;
		const int32 Before = Out.Num();
		switch (K)
		{
		case Reach::LowerA: case Reach::LowerB: // half a pier at each end and the wall above the arch
			if (R > Reach::Rim + 700) break;
			AddBox(Frame, FVector(-552, -236, -420), FVector(-392, 236, 900));
			AddBox(Frame, FVector(392, -236, -420), FVector(552, 236, 900));
			AddBox(Frame, FVector(-552, -206, 1370), FVector(552, 206, 1700));
			break;
		case Reach::LowerBroken:
			if (R > Reach::Rim + 700) break;
			AddBox(Frame, FVector(-552, -236, -420), FVector(-258, 236, 900));
			AddBox(Frame, FVector(385, -236, -420), FVector(552, 236, 125));
			break;
		case Reach::Rubble: if (R < Reach::Rim + 400) AddHull(TEXT("Rubble"), Frame); break;
		case Reach::BoulderA: if (R < Reach::Rim + 200 && Wide >= 0.3f && !Reach::OnEdge(At)) AddHull(TEXT("BoulderA"), Frame); break;
		case Reach::BoulderB: if (R < Reach::Rim + 200 && Wide >= 0.3f && !Reach::OnEdge(At)) AddHull(TEXT("BoulderB"), Frame); break;
		case Reach::Block: if (R < Reach::Rim + 200 && !Reach::OnEdge(At)) AddBox(Frame, FVector(-59, -42, -40), FVector(59, 42, 41)); break;
		case Reach::OakA: case Reach::OakB: case Reach::PineA: case Reach::PineB:
			if (R < Reach::Rim + 150) AddTrunk(At + FVector(0, 0, 240), Wide * (K == Reach::OakA ? 48.f : K == Reach::OakB ? 41.f : K == Reach::PineA ? 36.f : 29.f), 300.f);
			break;
		default: break;
		}
		if (Out.Num() > Before && ((K >= Reach::OakA && K <= Reach::PineB) || K == Reach::BoulderA || K == Reach::BoulderB)) Out.Last().bPlanted = Reach::Ruled(FVector2D(At.X, At.Y));
	});

	// ---- the relay. Measured from its meshes, whose placement is in RelayLandmark.cpp
	const FTransform Relay(FRotator(0, Reach::RelayYaw, 0), FVector(Reach::RelaySite, Reach::RelayTop));
	// A round slab: eight boxes through one middle share their sides with a sixteen-sided one.
	auto AddSlab = [&](const float Radius, const float Lo, const float Hi)
	{
		const float Out2 = Radius * FMath::Cos(PI / 16), Side = Radius * FMath::Sin(PI / 16);
		for (int32 I = 0; I < 8; ++I) AddBox(FTransform(FRotator(0, I * 22.5f, 0)) * Relay, FVector(-Out2, -Side, Lo), FVector(Out2, Side, Hi));
	};
	AddSlab(454.f, -290.f, 0.f);
	AddSlab(412.f, -20.f, 20.f);
	AddSlab(324.f, 0.f, 52.f);
	AddBox(Relay, FVector(-200, 430, -290), FVector(200, 716, 0)); // the two footings
	AddBox(Relay, FVector(-200, -716, -290), FVector(200, -430, 0));
	AddTrunk(Relay.TransformPosition(FVector(0, 0, 190)), 95.f, 210.f); // the seed and its cradle
	for (int32 I = 0; I < 30; ++I) // the ring, as thirty straight lengths
	{
		const float A = 2 * PI * I / 30, Sin = FMath::Sin(A), Cos = FMath::Cos(A);
		const FQuat Lean = FRotationMatrix::MakeFromYZ(FVector(0, Cos, Sin), FVector(0, -Sin, Cos)).ToQuat();
		const FTransform Link = FTransform(Lean, FVector(0, 647 * Sin, 600 - 647 * Cos)) * Relay;
		if (I == 17) // split casing just past the crown, at 204 degrees in SM_RelayRing
		{
			AddBox(Link, FVector(-105, -69, -102), FVector(105, 69, -34));
			AddBox(Link, FVector(-105, -69,   34), FVector(105, 69, 102));
		}
		else AddBox(Link, FVector(-105, -69, -102), FVector(105, 69, 102));
	}
	// Poles and guide beacons share their authored locations with the trail. The two pennants in the meadow are gone: see QuietTrail.
	AddTrunk(Relay.TransformPosition(FVector(215, -355, 190)), 14.f, 200.f);
	const TArray<FVector> Beacons = CalyxTrailBeacons();
	for (int32 I = 0; I < Beacons.Num(); ++I)
	{
		const bool bTerrace = I == 2;
		AddTrunk(Beacons[I] + FVector(0, 0, bTerrace ? 92 : 120), bTerrace ? 30.f : 38.f, bTerrace ? 120.f : 150.f);
	}
	WestReachArt::AppendSolids(Out);
	Landmarks::AppendSolids(Out);

	// ---- the plain shapes that mark the rest of the valley. Last, because the gates on the Ash stair come and go
	for (const Valley::FMark& M : Valley::Marks())
	{
		if (!M.bSolid) continue;
		const FVector Half = M.At.GetScale3D() * 50;
		const FTransform Frame(M.At.GetRotation(), M.At.GetLocation());
		if (M.Shape == Valley::EMark::Box) { AddBox(Frame, -Half, Half); continue; }
		// Four boxes through one middle share their sides with an eight-sided drum. A cone narrows, so it gets three drums.
		const int32 Floors = M.Shape == Valley::EMark::Cone ? 3 : 1;
		for (int32 F = 0; F < Floors; ++F)
		{
			const double Wide = 1 - (F + 0.5) / Floors * (Floors > 1), Out2 = Half.X * Wide, Side = Out2 * FMath::Tan(PI / 8);
			const double Lo = -Half.Z + 2 * Half.Z * F / Floors, Hi = Lo + 2 * Half.Z / Floors;
			for (int32 I = 0; I < 4; ++I) AddBox(FTransform(FRotator(0, I * 45.f, 0)) * Frame, FVector(-Out2, -Side, Lo), FVector(Out2, Side, Hi));
		}
	}
	return Out;
}

/**
 * The relay's beacons stand where quests need them. From the town they read as loose columns of light and stray flags, so each shaft now
 * shows only to somebody close to its stone, and the two pennants that marked nothing are taken down. The one on the plinth stays.
 */
static void QuietTrail(const AActor* Owner)
{
	constexpr float Near = 1500.f;
	TInlineComponentArray<UStaticMeshComponent*> Parts(Owner);
	for (UStaticMeshComponent* C : Parts)
	{
		const UStaticMesh* Mesh = C->GetStaticMesh();
		if (!Mesh) continue;
		const FString Name = Mesh->GetName();
		const bool bShaft = Name == TEXT("SM_RelayBeam") && C->Mobility == EComponentMobility::Static && C->GetRelativeScale3D().Z < 2; // not the relay's own tower of light
		if (bShaft) C->SetCullDistance(Near);
		else if (Name.StartsWith(TEXT("SM_RelayPennant")) && C->GetRelativeLocation().X < 2000) C->DestroyComponent();
	}
}

void ACalyxClearing::BeginPlay()
{
	Super::BeginPlay();

	BuildWeaverWorkshop(this);
	BuildSunreachCamp(this);
	BuildLodgeBoard(this);
	BuildReachSignal(this);
	SunreachGather::Build(this);
	SetReachSignalRestored(this, UCalyxProfileComponent::RelayRestoredIn(GetWorld()), false);
	BuildReedbinder(this);
	static_assert(CalyxRescue::FoundryRadiusCm == FoundryYard::CourtRadius);
	BuildFoundryYard(*this, CalyxRescue::FoundryCenter);
	ReachNavigation::NotifyLateSolidsAndBuild(GetWorld());
	// The ground and outdoor collision came from UReachTraversalComponent on every machine.
	// A headless client has no view to draw the meadow, fog, sky or birds.
	if (IsNetMode(NM_DedicatedServer)) return;
	BuildRelayLandmark(this);
	QuietTrail(this);
	if (FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))) return;
	Valley::Build(this);
	BuildReachVista(this);
	WestReachArt::Build(this);
	BuildReachLighting(this);
	URoadCartComponent* Cart = NewObject<URoadCartComponent>(this, TEXT("RoadCart"));
	Cart->SetupAttachment(RootComponent);
	Cart->RegisterComponent();
	BuildSunreachPeople(this);

	auto Make = [this]<typename T>(T*) { T* C = NewObject<T>(this); C->SetupAttachment(RootComponent); return C; };

	// ---- light: late afternoon from the left, low enough to rake the masonry and light leaves from behind
	UDirectionalLightComponent* Sun = Make((UDirectionalLightComponent*)nullptr);
	Sun->SetWorldRotation(FRotator(Reach::SunPitch, Reach::SunYaw, 0));
	Sun->SetIntensity(7.f);
	Sun->SetLightColor(FLinearColor(1.f, 0.90f, 0.74f)); // the atmosphere warms it further
	Sun->SetSpecularScale(0.4f); // grass normals all point up, so a full highlight turns whole clumps white against the sun
	Sun->SetAtmosphereSunLight(true);
	Sun->LightSourceAngle = 0.7f;
	Sun->ContactShadowLength = 0.03f; // grounds the grass, which casts no shadow maps of its own
	Sun->SetVolumetricScatteringIntensity(1.4f);
	Sun->RegisterComponent();
	USkyAtmosphereComponent* Air = Make((USkyAtmosphereComponent*)nullptr);
	Air->SetAerialPespectiveViewDistanceScale(2.0f); // the valley is only 2.6 km deep; the sky itself is unchanged
	Air->RegisterComponent();
	if (UMaterialInterface* CloudM = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")))
	{
		UVolumetricCloudComponent* Cloud = Make((UVolumetricCloudComponent*)nullptr);
		Cloud->SetMaterial(CloudM);
		Cloud->RegisterComponent();
	}
	USkyLightComponent* Sky = Make((USkyLightComponent*)nullptr);
	Sky->SetMobility(EComponentMobility::Movable); // the default, Stationary, is skipped by some dynamic sky lighting
	Sky->bRealTimeCapture = true;
	Sky->SetIntensity(3.1f);
	Sky->SetLowerHemisphereColor(FLinearColor(0.085f, 0.085f, 0.055f)); // sunlit meadow bounce; the default is black
	Sky->SetVolumetricScatteringIntensity(0.5f); // fill the shadows, not the air
	Sky->RegisterComponent();

	// ---- haze: clear over the hunting ground, filling the valley floor, lifting the ridges apart
	UExponentialHeightFogComponent* Fog = Make((UExponentialHeightFogComponent*)nullptr);
	Fog->SetFogDensity(0.014f);
	Fog->SetFogHeightFalloff(0.045f); // reaches up the far mountain
	Fog->SetSkyAtmosphereAmbientContributionColorScale(FLinearColor(1.28f, 1.22f, 1.12f)); // pale distance, no longer blue
	Fog->SetFogInscatteringColor(FLinearColor(0.055f, 0.041f, 0.025f)); // late-summer dust, so the ridges stay warm even facing away from the sun
	Fog->SetStartDistance(2600.f);
	Fog->SetFogMaxOpacity(0.88f);
	Fog->SetDirectionalInscatteringExponent(6.f);
	Fog->SetDirectionalInscatteringStartDistance(4000.f);
	Fog->SetDirectionalInscatteringColor(FLinearColor(0.24f, 0.18f, 0.115f));
	Fog->SetVolumetricFog(true); // shafts through the arches
	Fog->SetVolumetricFogDistance(9000.f);
	Fog->SetVolumetricFogStartDistance(1500.f);
	Fog->SetVolumetricFogNearFadeInDistance(1500.f);
	Fog->SetVolumetricFogExtinctionScale(0.55f);
	Fog->SetVolumetricFogScatteringDistribution(0.45f);
	Fog->RegisterComponent();

	UPostProcessComponent* Post = Make((UPostProcessComponent*)nullptr);
	Post->bUnbound = true;
	FPostProcessSettings& S = Post->Settings;
	S.bOverride_AutoExposureMinBrightness = S.bOverride_AutoExposureMaxBrightness = S.bOverride_AutoExposureBias = true;
	S.AutoExposureMinBrightness = S.AutoExposureMaxBrightness = 1.f;
	S.AutoExposureBias = 1.45f;
	S.bOverride_FilmToe = true; S.FilmToe = 0.45f; // opens the deepest shadows
	S.bOverride_LumenDiffuseColorBoost = true; S.LumenDiffuseColorBoost = 1.35f; // sunlit ground bounces more
	S.bOverride_LumenSkylightLeaking = true; S.LumenSkylightLeaking = 0.16f; // keeps the shade under the trees off black
	S.bOverride_LumenFullSkylightLeakingDistance = true; S.LumenFullSkylightLeakingDistance = 400.f;
	S.bOverride_VignetteIntensity = true; S.VignetteIntensity = 0.12f;
	S.bOverride_MotionBlurAmount = true; S.MotionBlurAmount = 0.f;
	S.bOverride_BloomIntensity = true; S.BloomIntensity = 0.4f;
	Post->RegisterComponent();

	// ---- everything else
	TArray<FTransform> Places[Reach::KindCount][PaintCount * 2]; // the second half stands too far off to cast a shadow
	const double Began = FPlatformTime::Seconds();
	Reach::Scene([&Places](Reach::EKind K, const FVector& At, const FRotator& Rot, const FVector& Scale)
	{
		const FVector2D Ground(At.X, At.Y);
		Places[K][PaintAt(K, Ground) + (CastsShade(K, Ground) ? 0 : PaintCount)].Add(FTransform(Rot, At, Scale));
	});
	int32 Trees = 0, Brush = 0, Casters = 0, Missing = 0, Unpainted = 0, Older = 0;
	for (int32 K = 0; K < Reach::GrassA; ++K)
	{
		const FLook& L = Looks[K];
		if (ReachVistaReplaces(L.Mesh)) continue;
		int32 Count = 0;
		for (const TArray<FTransform>& Group : Places[K]) Count += Group.Num();
		if (Count == 0) continue;
		const TArray<UStaticMesh*> Meshes = MeshesFor(K, Older);
		if (Meshes.IsEmpty()) { ++Missing; continue; }
		if (K == Reach::Birds) // a few crows wheeling over the break
		{
			UStaticMeshComponent* Flock = Make((UStaticMeshComponent*)nullptr);
			Flock->SetMobility(EComponentMobility::Movable);
			Flock->SetStaticMesh(Meshes[0]);
			Flock->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Flock->SetCastShadow(false);
			Flock->SetRelativeTransform(Places[K][Plain][0]);
			Flock->RegisterComponent();
			URotatingMovementComponent* Wheel = NewObject<URotatingMovementComponent>(this);
			Wheel->RotationRate = FRotator(0, 9.f, 0);
			Wheel->SetUpdatedComponent(Flock);
			Wheel->RegisterComponent();
			continue;
		}
		for (int32 Slot = 0; Slot < 2 * PaintCount * Meshes.Num(); ++Slot) // every look in every colouring, near and far
		{
			const int32 Set = Slot / Meshes.Num(), Paint = Set % PaintCount, Look = Slot % Meshes.Num();
			const bool bShadow = L.bShadow && Set < PaintCount;
			UStaticMesh* Mesh = Meshes[Look];
			const TArray<FTransform> Group = Places[K][Set].FilterByPredicate([&Meshes, Look](const FTransform& At) { return Meshes.Num() == 1 || Reach::Variant(FVector2D(At.GetLocation()), Meshes.Num()) == Look; });
			if (Group.IsEmpty()) continue;
			bool bPainted = true;
			UHierarchicalInstancedStaticMeshComponent* H = MakeInstances(*this, K, Mesh, (EPaint)Paint, bShadow, bPainted);
			Unpainted += !bPainted;
			H->AddInstances(Group, false);
			if (bShadow && !Mesh->HasValidNaniteData()) Casters += Group.Num();
		}
		if (K >= Reach::OakA && K <= Reach::PineB) Trees += Count;
		else if (K == Reach::Bush) Brush = Count;
	}
	UReachMeadowComponent* Meadow = NewObject<UReachMeadowComponent>(this, TEXT("Meadow")); // grass and flowers, round the camera
	Meadow->RegisterComponent();
	ReachLocalArt::Apply(this);
	UE_LOG(LogCalyx, Display, TEXT("Emerald Reach: %d trees, %d bushes, %d ordinary meshes that cast shadows, placed in %.0f ms"), Trees, Brush, Casters, (FPlatformTime::Seconds() - Began) * 1000);
	if (Unpainted) UE_LOG(LogCalyx, Warning, TEXT("Emerald Reach: %d colour variants fell back. Turn on Allow CPU Access for the oak meshes."), Unpainted);
	if (Older) UE_LOG(LogCalyx, Warning, TEXT("Emerald Reach: %d kinds of plant use their older mesh. Run scripts/meadow_import.py in the editor."), Older);
	if (Missing) UE_LOG(LogCalyx, Warning, TEXT("Emerald Reach: %d meshes missing. Run scripts/reach_import.py in the editor."), Missing);
}
