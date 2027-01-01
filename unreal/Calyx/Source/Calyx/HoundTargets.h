#pragma once
#include "CoreMinimal.h"

/**
 * Where the Scrap-Hound's jaw spring and shock cell are, for hit proxies. Plain maths: no component, mesh or world, so a
 * dedicated server runs it too. It repeats the body, neck and skull part of FHoundRig in ScrapHoundVisualComponent.cpp,
 * springs included, and takes the same inputs as UpdatePose. If those numbers change there, change them here.
 *
 *   Body  = (-9 + Back, 0, 97 + Drop), turned by Yaw(0.16 Swing) Pitch(-4 + Tilt) Roll(Lean)
 *   Cell  = Body + BodyRot * (-80.52, 0, -9.64)
 *   Neck  = Body + BodyRot * (53.68, 0, 6.71)        NeckRot = Yaw(0.16 Swing) Roll(0.3 Lean) Yaw(0.42 Swing + 0.45 Look) Pitch(NeckUp)
 *   Skull = Neck + NeckRot * (34, 0, 0)              HeadRot = Yaw(0.16 Swing) Roll(0.3 Lean) Yaw(0.86 Swing + Look) Pitch(HeadUp) Roll(Tip)
 *   Jaw   = Skull + HeadRot * (37.02, 0, 12.56)
 *
 * Left out, because it is random or runs on each machine's own clock: hit recoil, idle looking about, the bounce of single steps.
 * The average sag at speed is in. Death is out too: switch the proxies off and call Reset on a respawn or a teleport.
 *
 * Measured against the real rig with the encounter's own timings, server at 60 Hz. Largest error in cm, with the error of a fixed proxy in brackets:
 *   bites       jaw 12 (55)   cell 4 (44)      broken bite  jaw 13 (35)   cell 3 (26)      stun  jaw 12 (25)   cell 1 (7)
 *   165 to 435 cm/s   jaw 4 (6)   cell 3 (6)   turning      jaw 5 (18)    cell 4 (7)       idle  jaw 20 (20), all of it the head looking about
 * At 30 Hz the bites give jaw 12 and cell 5. So radius 34 for the jaw and 24 for the cell cover what is seen.
 *
 * In AScrapHound, with a member FHoundTargets Targets. Ease VisualSpeed and VisualStun01 BEFORE Tick returns on a dedicated server:
 *   if (!IsDead())
 *   {
 *       Targets.Update(Dt, GetActorRotation().Yaw, VisualSpeed, Windup01(), Swipe01(), VisualStun01, IsJawBroken());
 *       JawCollider->SetRelativeLocation(Targets.Jaw);
 *       CellCollider->SetRelativeLocation(Targets.CellProxy());
 *   }
 *   if (IsNetMode(NM_DedicatedServer)) return;
 * Call Targets.Reset() where Dead turns to Patrol, in EnterPhase and in OnRep_Phase, and in ServerResetEncounter.
 */
struct FHoundTargets
{
	/** Centres relative to the actor, in cm. +X nose, +Y right, floor at 0. */
	FVector Jaw = FVector(111.97, 0, 92.39), Cell = FVector(-90, 0, 93);

	/**
	 * Centre for the cell's proxy. A bite throws the body up to 40 cm forward, which would bury the cell inside the fixed
	 * torso box (rear face at X -84). Held at -90 or further back it stays reachable, and a shot from behind still lines up.
	 */
	FVector CellProxy() const { return FVector(FMath::Min(Cell.X, -90.0), Cell.Y, Cell.Z); }

	void Reset() { *this = FHoundTargets(); }

	/** Once per tick, on every machine. Yaw is the actor's, in degrees. Stun01 is the eased value that UpdatePose gets. */
	void Update(float Dt, float Yaw, float Speed, float Windup01, float Swipe01, float Stun01, bool bBroken)
	{
		Dt = FMath::Clamp(Dt, 0.f, 0.1f);
		if (Dt <= 1e-4f) return;
		Speed = FMath::Abs(Speed);
		const float Windup = FMath::Clamp(Windup01, 0.f, 1.f), Swipe = FMath::Clamp(Swipe01, 0.f, 1.f);
		if (!bStarted) { bStarted = true; LastYaw = Yaw; bWasBroken = bBroken; }

		float Turned = Yaw - LastYaw;
		Turned -= 360.f * FMath::RoundToFloat(Turned / 360.f);
		LastYaw = Yaw;
		TurnRate += (FMath::Clamp(Turned / Dt, -260.f, 260.f) - TurnRate) * Ease(8, Dt);
		const float Before = Pace;
		Pace += (Speed - Pace) * Ease(14, Dt);
		Accel += (FMath::Clamp((Pace - Before) / Dt, -1400.f, 1400.f) - Accel) * Ease(7, Dt);
		Gait += (Speed - Gait) * Ease(9, Dt);
		Stun += (FMath::Clamp(Stun01, 0.f, 1.f) - Stun) * Ease(9, Dt);
		Wind = Windup >= Wind ? Windup : FMath::Max(Windup, Wind - Dt * 7.f);

		const float Run = FMath::Clamp(Gait / 420.f, 0.f, 1.f), Move = Sm(8, 70, Gait), S = Stun;
		const float W = Wind * (Swipe > 0 ? 1 - Sm(0, 0.14f, Swipe) : 1.f) * (1 - S);
		const float Click1 = Sm(0.18f, 0.25f, W), Click2 = Sm(0.46f, 0.53f, W), Tense = Sm(0.6f, 0.95f, W);
		const float On = Swipe > 0 ? Sm(0, 0.06f, Swipe) * (1 - Sm(0.88f, 1, Swipe)) : 0.f;

		// The ratchet, the snaps and the breaking spring each kick the skull once.
		if (!bBroken && LastWind < 0.18f && Windup >= 0.18f) HeadUp.V += 120;
		if (LastWind < 0.46f && Windup >= 0.46f) HeadUp.V += bBroken ? 40.f : 120.f;
		if (!bBroken) for (const float Beat : { 0.24f, 0.72f }) if (LastSwipe < Beat && Swipe >= Beat) HeadUp.V -= 90;
		if (bBroken && !bWasBroken) HeadUp.V += 300;
		LastWind = Windup; LastSwipe = Swipe; bWasBroken = bBroken;

		// The strike: how far the skull swings, and how far the whole body is thrown forward.
		float SwingGoal = 0, Reach = 0;
		if (Swipe > 0 && !bBroken)
		{
			static constexpr FBeat Y[] = { { 0, 0 }, { .11f, 38 }, { .27f, -46 }, { .42f, -41 }, { .55f, -46 }, { .76f, 46 }, { .87f, 32 }, { 1, 0 } };
			static constexpr FBeat R[] = { { 0, -19 }, { .10f, 6 }, { .25f, 36 }, { .44f, 14 }, { .58f, 18 }, { .74f, 40 }, { .86f, 20 }, { 1, 0 } };
			SwingGoal = Keys(Y, Swipe); Reach = Keys(R, Swipe);
		}
		else if (Swipe > 0)
		{
			static constexpr FBeat Y[] = { { 0, 0 }, { .2f, 26 }, { .48f, -28 }, { .7f, -18 }, { 1, 0 } };
			static constexpr FBeat R[] = { { 0, -8 }, { .2f, -4 }, { .46f, 17 }, { .7f, 8 }, { 1, 0 } };
			SwingGoal = Keys(Y, Swipe); Reach = Keys(R, Swipe);
		}

		const float Idle = (1 - Move) * (1 - FMath::Max(W, On)) * (1 - S);
		const float BackGoal = -7 * Click1 - 8 * Click2 - 4 * Tense + Reach;
		const float DropGoal = -0.9f * Idle - 3 * Click1 - 6 * Click2 - 3 * Tense - 7 * On - 12 * S - 3 * Run * Move;
		const float TiltGoal = -2.5f * Click1 - 3.5f * Click2 + 3 * On - 4 * S + FMath::Clamp(Accel * 0.006f, -6.f, 5.f);
		const float LeanGoal = FMath::Clamp(TurnRate * 0.035f, -6.f, 6.f) * Move + 4 * S;
		const float NeckGoal = -31 + 9 * Click1 + 7 * Click2 + 3 * Tense + 15 * On + 4 * Run * Move - 6 * S - (bBroken ? 3.f : 0.f);
		const float HeadGoal = -4 - 4 * Click1 - 5 * Click2 + 2 * On - 7 * S;
		const float LookGoal = FMath::Clamp(TurnRate * 0.16f, -24.f, 24.f) + 9 * Click1 + 7 * Click2;
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(Dt * 120.f));
		const float H = Dt / Steps;
		for (int32 i = 0; i < Steps; ++i)
		{
			Back.Step(BackGoal, Swipe > 0 ? 9.f : 4.5f, 0.8f, H);
			Drop.Step(DropGoal, 3.6f, 0.5f, H);
			Tilt.Step(TiltGoal, 3.4f, 0.5f, H);
			Lean.Step(LeanGoal, 2.8f, 0.5f, H);
			NeckUp.Step(NeckGoal, Swipe > 0 ? 7.f : 3.4f, 0.62f, H);
			HeadUp.Step(HeadGoal, 4.2f, 0.5f, H);
			Look.Step(LookGoal, 3.2f, 0.6f, H);
			Swing.Step(SwingGoal, 13.f, 0.8f, H);
		}

		const FQuat Twist = Turn(0.16f * Swing.X), Level = Twist * Roll(0.3f * Lean.X), BodyRot = Twist * Pitch(-4 + Tilt.X) * Roll(Lean.X);
		const FQuat NeckRot = Level * Turn(0.42f * Swing.X + 0.45f * Look.X) * Pitch(NeckUp.X);
		const float Aside = 0.44f * Swing.X + 0.55f * Look.X;
		const FQuat HeadRot = Level * Turn(0.86f * Swing.X + Look.X) * Pitch(HeadUp.X) * Roll(0.28f * Aside + (bBroken ? 5.f : 0.f) + 8 * S);
		const FVector Body(-9 + Back.X, 0, 97 + Drop.X);
		Cell = Body + BodyRot.RotateVector(FVector(-80.52, 0, -9.64));
		Jaw = Body + BodyRot.RotateVector(FVector(53.68, 0, 6.71)) + NeckRot.RotateVector(FVector(34, 0, 0)) + HeadRot.RotateVector(FVector(37.02, 0, 12.56));
	}

private:
	struct FBeat { float T, V; };
	struct FSpring
	{
		float X = 0, V = 0;
		void Step(float Goal, float Hz, float Damping, float Dt) { const float W = 6.2832f * Hz; V += (W * W * (Goal - X) - 2 * Damping * W * V) * Dt; X += V * Dt; }
	};
	static float Ease(float Rate, float Dt) { return 1 - FMath::Exp(-Dt * Rate); }
	static float Sm(float A, float B, float X) { const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f); return T * T * (3 - 2 * T); }
	template <int32 N> static float Keys(const FBeat (&K)[N], float T)
	{
		for (int32 i = 1; i < N; ++i) if (T < K[i].T) return FMath::Lerp(K[i - 1].V, K[i].V, Sm(K[i - 1].T, K[i].T, T));
		return K[N - 1].V;
	}
	static FQuat Pitch(float Deg) { return FQuat(FVector(0, 1, 0), -FMath::DegreesToRadians(Deg)); } // + lifts the nose
	static FQuat Turn(float Deg) { return FQuat(FVector(0, 0, 1), FMath::DegreesToRadians(Deg)); }   // + turns right
	static FQuat Roll(float Deg) { return FQuat(FVector(1, 0, 0), FMath::DegreesToRadians(Deg)); }

	FSpring Back, Drop, Tilt, Lean, Look, Swing, NeckUp{ -31, 0 }, HeadUp{ -4, 0 };
	float LastYaw = 0, TurnRate = 0, Pace = 0, Accel = 0, Gait = 0, Stun = 0, Wind = 0, LastWind = 0, LastSwipe = 0;
	bool bStarted = false, bWasBroken = false;
};
