#pragma once
#include "CoreMinimal.h"

/**
 * What the two people of Sunreach do, as plain numbers. Everything follows the server's clock, so all players see the same blow land.
 * cm in mesh space: +X left, +Y forward, +Z up. Degrees, turns are positive to the right and pitches upwards.
 * check/people_check.py reads every constant in this file by name.
 */
namespace SunreachMotion
{
// ---- where things are. Centimetres in the forge's own frame: X towards the arrivals, Y to the left hand of somebody looking at it. From SunreachCamp.cpp
constexpr double ForgeYaw = 102, ForgeStandX = 99, ForgeStandY = -4;
constexpr double AnvilX = 158, AnvilY = 50, AnvilYaw = -28;
constexpr double HornAlong = 20, HornTop = 69.3;  // the place on the horn, and its top above the ground at the anvil
constexpr double HornRise = 14;                   // degrees the horn climbs towards its point
constexpr double StandX = 124, StandY = 84;       // the mechanic, between quench barrel and hearth with the anvil in front

// ---- the collar on the horn
constexpr double CollarIn = 6.2, CollarOut = 7.4;
constexpr double GripAt = 45;                     // where the tongs hold its rim, down from the top towards the mechanic

// ---- the mechanic's hands
constexpr double HammerHead = 27, HammerFace = 4.6; // from the fist to the middle of the head, and down to its face
constexpr double BlowTurn = -35, BlowLow = -4, BlowHigh = 72; // the handle's heading, and its pitch on the work and at the top
constexpr double RaiseX = -5, RaiseY = -4, RaiseZ = 28;       // how far the fist goes up with it
constexpr double TongX = 28, TongY = -14, TongZ = 12;         // left fist from the work
constexpr double RestRX = -33, RestRY = 3, RestRZ = 86, RestRTurn = 4, RestRPitch = -12;
constexpr double RestLX = 33, RestLY = 3, RestLZ = 86, RestLTurn = -8, RestLPitch = -12;
// ---- and the rest of the body, at work
constexpr double HipDown = 5.5, HipBack = 5, HipPitch = -9, BackPitch = -27, WorkNod = -40;

constexpr double Beat = 0.92;   // seconds from blow to blow
constexpr int32 Beats = 19;     // in one round: twelve at the anvil, then a breather
constexpr double TurnStep = 40; // degrees the collar moves on after three blows

struct FSmith
{
	float Work = 1;    // 1 over the anvil, 0 standing easy
	float Lift = 0;    // the hammer, 0 on the work and 1 at the top
	float Shift = 0;   // the tongs moving the collar on
	float Collar = 0;  // how far it has been turned, degrees
	float Facing = 0;  // 1 turned towards the camp
	float Stretch = 0; // straightening a stiff back
};

inline double Smooth(double A, double B, double X) { const double T = FMath::Clamp((X - A) / (B - A), 0., 1.); return T * T * (3 - 2 * T); }

/** One blow: a slow rise, a moment at the top, a quick fall and a small bounce. U is 0 to 1 and the blow lands at 0.63. */
inline double Blow(double U)
{
	if (U < 0.50) return Smooth(0., 0.42, U);
	if (U < 0.63) return 1 - FMath::Pow((U - 0.50) / 0.13, 2.2);
	return U < 0.83 ? 0.13 * FMath::Sin(UE_DOUBLE_PI * (U - 0.63) / 0.20) : 0.;
}

inline FSmith SmithAt(double Clock)
{
	FSmith S;
	const double All = FMath::Max(Clock, 0.) / (Beat * Beats), Round = FMath::FloorToDouble(All), B = (All - Round) * Beats;
	const int32 K = FMath::FloorToInt32(B);
	const double U = B - K;
	S.Work = float(B < 12 ? 1. : B < 15 ? 1 - Smooth(12., 13.5, B) : Smooth(17.5, 19., B));
	S.Facing = float(B < 15 ? Smooth(12.4, 14., B) : 1 - Smooth(17., 18.6, B));
	S.Stretch = float(Smooth(13.4, 14.4, B) * (1 - Smooth(14.8, 16., B)));
	double Turned = Round * 3 + FMath::Min(K / 4, 3);
	if (K < 12 && K % 4 == 3)
	{
		// The hammer waits just above while the tongs move the collar on.
		S.Shift = float(FMath::Sin(UE_DOUBLE_PI * U));
		S.Lift = float(0.3 * FMath::Square(FMath::Sin(UE_DOUBLE_PI * U)));
		Turned += Smooth(0.25, 0.7, U);
	}
	else if (K < 12) S.Lift = float(Blow(U) * (1 - 0.14 * (K % 4))); // three blows, each a little lighter
	S.Collar = float(FMath::Fmod(Turned * TurnStep, 360.));
	return S;
}

// ---- the guard's staff. Its foot goes down with the left foot and stays where it is until the left foot is done
constexpr double StaffFoot = 118;                            // from the fist down to the tip
constexpr double StaffX = -29, StaffY = 24;                  // where the tip stands beside somebody who waits
constexpr double StaffHandX = -27, StaffHandY = 26;          // and the fist above it
constexpr double StaffFollow = 0.28;                         // how much of the tip's way the fist goes along with
constexpr double StaffPlant = 0.25;                          // part of the stride before and after the left foot is under the body
constexpr double StaffLift = 7;

/** Degrees the guard looks to the side while nothing in particular is going on. */
inline double Scan(double Clock) { return 27 * FMath::Sin(Clock * 0.43) + 15 * FMath::Sin(Clock * 0.27 + 1.3); }
/** 1 for about two seconds in every eleven, when it is time to see whether the load still sits right. */
inline double Glance(double Clock) { const double T = FMath::Fmod(FMath::Max(Clock, 0.) + 4, 11.); return Smooth(0., 0.5, T) * (1 - Smooth(2.1, 2.7, T)); }
}
