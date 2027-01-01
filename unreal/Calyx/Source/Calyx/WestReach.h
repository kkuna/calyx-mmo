#pragma once

#include "CoreMinimal.h"

// The old highway ran west from the hunting ground. Distances in cm.
// scripts/reach_layout.py shares this block with the offline placement tools.
// >>> west layout
namespace WestReach
{
inline constexpr float Radius = 4850.f;
inline constexpr float Extension = 8400.f;
inline const FVector2D Depot(-10700, -350);
inline const FVector2D LostCart(-6650, 1960);
inline const FVector2D Lookout(-7630, -3180);

inline double DistanceToSpine(const FVector2D& P)
{
	return FVector2D(P.X - FMath::Clamp(P.X, -double(Extension), 0.0), P.Y).Size();
}

inline bool Contains(const FVector2D& P, double Inset = 0.0)
{
	return DistanceToSpine(P) <= Radius - Inset;
}

inline bool InClearing(const FVector2D& P, double Extra = 0.0)
{
	return (P - Depot).Size() <= 1050 + Extra || (P - LostCart).Size() <= 590 + Extra
		|| (P - Lookout).Size() <= 480 + Extra;
}

// Only the freight road is paved. Preserve two routes people can cut across without using it.
inline const FVector2D Road[] = {
	{-2970, -36}, {-3460, 72}, {-3920, 162}, {-4370, 156}, {-4820, 55},
	{-5270, -148}, {-5630, -395}, {-6160, -601}, {-6600, -640}, {-7060, -581},
	{-7570, -362}, {-8040, -75}, {-8480, 108}, {-8960, 176}, {-9460, 108},
	{-9820, -10}, {-10250, -234}, Depot
};
inline const FVector2D RidgePath[] = {
	{-3090, -1740}, {-4080, -2340}, {-5060, -2670}, {-5980, -2640},
	{-6850, -3010}, Lookout, {-8560, -2810}, {-9290, -2240}, {-9910, -1320}, Depot
};
inline const FVector2D MeadowPath[] = {
	{-3110, 620}, {-4020, 1270}, {-5070, 1650}, {-6000, 1790}, LostCart,
	{-7530, 2040}, {-8560, 1840}, {-9470, 1360}, {-10050, 550}, Depot
};

template <int32 N>
inline double PathGap(const FVector2D& P, const FVector2D (&Points)[N])
{
	double Best = 1.e18;
	for (int32 I = 1; I < N; ++I)
	{
		const FVector2D D = Points[I] - Points[I - 1], A = P - Points[I - 1];
		const double T = FMath::Clamp((A.X * D.X + A.Y * D.Y) / (D.X * D.X + D.Y * D.Y), 0.0, 1.0);
		const FVector2D B = A - D * T;
		Best = FMath::Min(Best, B.X * B.X + B.Y * B.Y);
	}
	return FMath::Sqrt(Best);
}
inline double RoadDistance(const FVector2D& P) { return PathGap(P, Road); }
inline double BywayDistance(const FVector2D& P) { return FMath::Min(PathGap(P, RidgePath), PathGap(P, MeadowPath)); }

// Preserve order. The first ten harvest IDs are in SunreachGather.cpp.
struct FFind { bool bLeaf; double X, Y, Yaw, Size; };
inline constexpr FFind Finds[] = {
	{true, -5320, -2150, 235, 1.07}, {false, -8470, -3170, 148, 1.06},
	{true, -4990, 1400, 315, .98},   {false, -7570, 2550, 201, 1.10},
	{true, -9250, 1830, 233, 1.08},  {false, -10180, 710, 74, .98},
	{false, -5260, -450, 80, .96},   {true, -9750, -1770, 272, 1.06}
};

inline bool NearGather(const FVector2D& P, double Extra = 0.0)
{
	if (P.X > -4600 + Extra) return false;
	for (const FFind& Spot : Finds)
		if (FMath::Square(P.X - Spot.X) + FMath::Square(P.Y - Spot.Y) < FMath::Square(125.0 + Extra)) return true;
	return false;
}
}
// <<< west layout

namespace WestReach
{
/** Contact on the shipped terrain, for site markers and interactables. */
FVector Feet(const FVector2D& P);
}