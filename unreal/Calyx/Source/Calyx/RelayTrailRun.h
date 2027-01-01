#pragma once
#include "CoreMinimal.h"

/**
 * One player's run of the three relay beacons. Plain state with no world, actor or asset behind it, so it can be
 * tested anywhere: call Visit with the beacons' positions and where the player's feet are. Any order counts.
 * The rules are packages/shared/src/trail.ts in centimetres, plus a height check because one beacon stands on a plinth.
 */
struct FRelayTrailRun
{
	static constexpr double Reach = 215.0; // across the ground
	static constexpr double Below = 75.0;  // feet this far under a beacon's foot still touch it, so the last step counts
	static constexpr double Above = 260.0; // a jump still counts

	int32 Mask = 0;      // bit I is set once beacon I is awake
	int32 Awakened = 0;
	int32 Target = -1;   // nearest sleeping beacon. -1 before the first visit and once all are awake
	double Distance = 0; // to Target, across the ground
	float Since = 1000;  // seconds since the last beacon woke

	/** Returns the bits of the beacons this step woke, usually 0. */
	int32 Visit(TConstArrayView<FVector> Beacons, const FVector& Feet)
	{
		int32 Woken = 0;
		double Nearest = -1;
		Target = -1;
		for (int32 I = 0; I < Beacons.Num(); ++I)
		{
			const int32 Bit = 1 << I;
			if (Mask & Bit) continue;
			const double X = Beacons[I].X - Feet.X, Y = Beacons[I].Y - Feet.Y, Up = Feet.Z - Beacons[I].Z, Flat2 = X * X + Y * Y;
			const bool bTouching = Flat2 <= Reach * Reach && Up >= -Below && Up <= Above;
			if (bArming && bTouching) Held |= Bit;
			if (!bTouching) Held &= ~Bit;
			if (bTouching && !(Held & Bit))
			{
				Mask |= Bit;
				Woken |= Bit;
				++Awakened;
				Since = 0;
			}
			else if (Nearest < 0 || Flat2 < Nearest)
			{
				Nearest = Flat2;
				Target = I;
			}
		}
		bArming = false;
		Distance = Nearest < 0 ? 0 : FMath::Sqrt(Nearest);
		return Woken;
	}
	void Advance(float Seconds) { Since = FMath::Min(Since + Seconds, 1000.f); }
	/** Starts over. A beacon the player is standing at sleeps until they step away, so a reset is never undone at once. */
	void Reset()
	{
		*this = FRelayTrailRun();
		bArming = true;
	}
	/** 1 as a beacon wakes, easing to 0 in about two and a half seconds. */
	float Pulse() const { const float Left = FMath::Clamp(1 - Since / 2.5f, 0.f, 1.f); return Left * Left; }

private:
	int32 Held = 0;
	bool bArming = false;
};
