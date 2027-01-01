#pragma once

#include "CoreMinimal.h"
#include "CalyxWeaponData.h"

class ACalyxCharacter;
struct FMinimalViewInfo;

/**
 * Bounded hit energy and the camera lean that follows it: one smooth lean and return, never a rattle.
 * The view trails the energy at the same rate the energy fades, so it starts from rest without a pop, peaks
 * after 50 ms and is nearly gone by 300 ms. Both steps are solved exactly, so frame rate does not change the curve.
 */
struct FCalImpactMotion
{
	static constexpr float Rate = 20.f;       // 1/s
	static constexpr float QuietRate = 60.f;  // 1/s, used to settle when aiming begins or a menu opens

	// Share of the camera limits. Push stays in 0..1 and roll in -1..1. A single full hit peaks at 1/e.
	float PushTrauma = 0.f, RollTrauma = 0.f;
	float Push = 0.f, Roll = 0.f;

	/** Strength 0..1 is squared, so small hits stay small. Side -1..1 leans left or right. */
	void Kick(float Strength, float Side)
	{
		const float Shake = FMath::Square(FMath::Clamp(Strength, 0.f, 1.f));
		PushTrauma = FMath::Min(PushTrauma + Shake, 1.f);
		RollTrauma = FMath::Clamp(RollTrauma + Shake * FMath::Clamp(Side, -1.f, 1.f), -1.f, 1.f);
	}

	void Step(float Dt, bool bQuiet)
	{
		if (bQuiet) PushTrauma = RollTrauma = 0.f;
		if (Dt <= 0.f || IsStill()) return;
		const float Turn = (bQuiet ? QuietRate : Rate) * Dt;
		const float Keep = FMath::Exp(-Turn);
		Push = (Push + PushTrauma * Turn) * Keep;
		Roll = (Roll + RollTrauma * Turn) * Keep;
		PushTrauma *= Keep;
		RollTrauma *= Keep;
		constexpr float Rest = 1e-3f;  // 0.01 cm, too small to see
		if (Push < Rest && PushTrauma < Rest && FMath::Abs(Roll) < Rest && FMath::Abs(RollTrauma) < Rest) Reset();
	}

	bool IsStill() const { return Push == 0.f && Roll == 0.f && PushTrauma == 0.f && RollTrauma == 0.f; }
	void Reset() { *this = FCalImpactMotion(); }
};

namespace CalyxImpactCamera
{
	inline constexpr float MaxRollDeg = 1.6f;  // one full hit peaks near 0.6 degrees
	inline constexpr float MaxPushCm = 10.f;   // one full hit peaks near 3.7 cm

	/** 0 for light hits, burns and pulses, which never move the camera. */
	float HitStrength(ECalAction Action, bool bWeak);
	/** 0 below a heavy wound. Any blow that empties health counts in full. */
	float WoundStrength(int32 Damage, bool bDefeated);
	/** Only roll and a push along the view line, so the point under the crosshair never moves. */
	void Apply(const FCalImpactMotion& Motion, const FVector& Pivot, FMinimalViewInfo& View);
}

/** Owner-only presentation. Reads feedback that already reached this client and changes nothing but the final view. */
class FCalyxImpactCamera
{
public:
	/** Call last in CalcCamera for the local hunter. bStaged means a fitting or profile camera owns this frame. */
	void Present(const ACalyxCharacter& Me, float Dt, bool bStaged, FMinimalViewInfo& View);

private:
	void ReadHits(const ACalyxCharacter& Me, float Now, bool bQuiet, const FVector& ViewRight);

	FCalImpactMotion Motion;
	uint32 SeenHit = 0;
	float SeenWound = -100.f;
	bool bSeeded = false;
};
