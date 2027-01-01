#pragma once

#include "CoreMinimal.h"

// The plan of Sunreach: one lane from the west gate to the cart yard, and what stands along it. Distances in cm.
// EmeraldReach.cpp keeps the meadow out of it, SunreachCamp.cpp makes it solid, and scripts/camp_build.py models it.
// scripts/reach_layout.py and scripts/camp_check.py share this block.
// >>> town layout
namespace SunreachTown
{
/** In a building's own frame X is the way its front faces and Z is up from the ground at its middle. */
enum EBuilding : int32 { Hall, House, Bunks, Trader, Tower, Well, WestGate, EastGate, Garden, Dyer, BuildingCount };
struct FBuilding { float X, Y, Yaw, HalfX, HalfY; }; // the halves are the footprint kept free of plants
inline const FBuilding Buildings[BuildingCount] = {
	{ -860.f, -2790.f, 90.f, 290.f, 345.f },   // Hall: the Seekers' Lodge, beside its own board
	{ 870.f, -3370.f, 96.f, 185.f, 255.f },    // House: Nell's, up the slope between the forge and the cart yard
	{ -860.f, -1640.f, -90.f, 215.f, 215.f },  // Bunks: where Seekers sleep
	{ 920.f, -1858.f, -90.f, 120.f, 175.f },   // Trader: road goods, across from the cart yard
	{ 1330.f, -1930.f, -90.f, 130.f, 130.f },  // Tower: watches the road and the ford
	{ -95.f, -2030.f, 0.f, 80.f, 80.f },       // Well
	{ -1960.f, -2255.f, 0.f, 50.f, 300.f },    // WestGate
	{ 1660.f, -2345.f, 38.7f, 50.f, 360.f },   // EastGate: square to the cart road
	{ -1470.f, -2780.f, 90.f, 135.f, 165.f },  // Garden
	{ 654.f, -1868.f, -90.f, 75.f, 105.f },    // Dyer: wet cloth, out of the smoke
};
/** Low walls and rails from post to post. Gaps between them are ways through. */
struct FFence { float AX, AY, BX, BY; bool bStone; };
inline const FFence Fences[] = {
	{ -1960.f, -2545.f, -1800.f, -2650.f, true }, { -1800.f, -2650.f, -1640.f, -2660.f, true },
	{ -1960.f, -1965.f, -1740.f, -1925.f, true }, { -1740.f, -1925.f, -1420.f, -1935.f, false }, // then the wicket to the hunting ground
	{ -430.f, -1870.f, -180.f, -1885.f, true }, { -180.f, -1885.f, 85.f, -1835.f, true },        // up to the old gate
	{ 575.f, -1785.f, 720.f, -1790.f, true },
	{ 1854.f, -2640.f, 1790.f, -2910.f, false }, { 1790.f, -2910.f, 1590.f, -3190.f, false },    // behind the cart yard
};
inline const FVector2D Lamps[] = { { -1720, -2085 }, { -1085, -2425 }, { -590, -2105 }, { 75, -2035 }, { 680, -1985 }, { 1190, -2075 } };
/** What people walk on every day: the lane, the yard, and the spurs to each door. */
struct FTread { float AX, AY, BX, BY, Half; };
inline const FTread Treads[] = {
	{ -2700.f, -2210.f, -1960.f, -2255.f, 70.f }, { -1960.f, -2255.f, -1400.f, -2260.f, 120.f }, { -1400.f, -2260.f, -700.f, -2290.f, 135.f }, { -700.f, -2290.f, -100.f, -2225.f, 125.f }, { -100.f, -2225.f, 250.f, -2240.f, 110.f },
	{ 250.f, -2240.f, 950.f, -2230.f, 130.f }, { 950.f, -2230.f, 1660.f, -2345.f, 120.f },
	{ -860.f, -2330.f, -860.f, -2530.f, 110.f }, { -420.f, -2350.f, -330.f, -2540.f, 70.f }, { -330.f, -2540.f, -150.f, -2640.f, 60.f },
	{ 250.f, -2240.f, 318.f, -1700.f, 75.f }, { 560.f, -2330.f, 560.f, -2760.f, 95.f }, { 560.f, -2620.f, 830.f, -2640.f, 70.f }, { 780.f, -2640.f, 800.f, -2900.f, 45.f }, { 800.f, -2900.f, 910.f, -3120.f, 45.f },
	{ -860.f, -1810.f, -860.f, -2260.f, 70.f }, { 920.f, -1990.f, 920.f, -2230.f, 100.f }, { -1260.f, -2230.f, -1170.f, -1700.f, 50.f }, { -95.f, -2060.f, -95.f, -2230.f, 105.f },
	{ 1130.f, -2230.f, 1130.f, -1780.f, 45.f }, { -1470.f, -2330.f, -1470.f, -2640.f, 50.f },
};
inline float Segment(const FVector2D& P, double AX, double AY, double BX, double BY)
{
	const double DX = BX - AX, DY = BY - AY;
	const double T = FMath::Clamp(((P.X - AX) * DX + (P.Y - AY) * DY) / (DX * DX + DY * DY), 0.0, 1.0);
	return (float)FVector2D(P.X - AX - DX * T, P.Y - AY - DY * T).Size();
}
/** Cm outside the nearest trodden strip. Negative on it. */
inline float TreadGap(const FVector2D& P)
{
	float D = 1e9f;
	for (const FTread& T : Treads) D = FMath::Min(D, Segment(P, T.AX, T.AY, T.BX, T.BY) - T.Half);
	return D;
}
/** Cm outside the nearest building or fence. Negative inside one. */
inline float WallGap(const FVector2D& P)
{
	float D = 1e9f;
	for (const FBuilding& B : Buildings)
	{
		const double A = B.Yaw * 0.017453292519943295, C = FMath::Cos(A), S = FMath::Sin(A), X = P.X - B.X, Y = P.Y - B.Y;
		const double U = FMath::Abs(X * C + Y * S) - B.HalfX, V = FMath::Abs(Y * C - X * S) - B.HalfY;
		D = FMath::Min(D, U > 0 || V > 0 ? (float)FVector2D(FMath::Max(U, 0.0), FMath::Max(V, 0.0)).Size() : (float)FMath::Max(U, V));
	}
	for (const FFence& F : Fences) D = FMath::Min(D, Segment(P, F.AX, F.AY, F.BX, F.BY) - 14.f);
	return D;
}
/** 1 in the settlement, falling to 0 over the last few metres round it. Brush, trees and tall grass stay out. */
inline float Inside(const FVector2D& P)
{
	const float East = 1860.f, West = -2000.f, North = -3330.f, South = P.X > 90 && P.X < 570 ? -1900.f : -1760.f;
	const double X = FMath::Max(P.X - East, West - P.X), Y = FMath::Max(P.Y - South, North - P.Y);
	const float Out = (float)FMath::Max(X, Y);
	return FMath::Clamp(1.f - Out / 260.f, 0.f, 1.f);
}
}
// <<< town layout
