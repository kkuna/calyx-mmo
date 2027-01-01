#include "ScrapHoundVisualComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

// RIG BEGIN  (scripts/hound_check.py compiles everything between these markers on its own and runs it offline)
namespace Hound
{
	enum EPart : int32
	{
		Body, Plate, Tail1, Tail2, Tail3, Neck, Head, Jaw, Spring, SpringStub, EyeL, EyeR,
		SleeveL, RodL, SleeveR, RodR,
		FrontL_Upper, FrontL_Lower, FrontL_Foot, FrontR_Upper, FrontR_Lower, FrontR_Foot,
		RearL_Upper, RearL_Lower, RearL_Foot, RearR_Upper, RearR_Lower, RearR_Foot,
		NumParts
	};
	struct FPartInfo { const TCHAR* Mesh; FVector Pivot; };
	// Pivots are bearing centres in the modelled stance, from assets/hound/export/hound_parts.json. The check script compares the two.
	// PIVOTS BEGIN
	static const FPartInfo Info[NumParts] = {
		{ TEXT("Body"), FVector(0.00, 0.00, 120.17) }, // Body
		{ TEXT("Plate"), FVector(-6.71, 0.00, 136.34) }, // Plate
		{ TEXT("Tail1"), FVector(-83.17, 0.00, 132.52) }, // Tail1
		{ TEXT("Tail2"), FVector(-109.50, 0.00, 133.90) }, // Tail2
		{ TEXT("Tail3"), FVector(-129.20, 0.00, 137.86) }, // Tail3
		{ TEXT("Neck"), FVector(53.68, 0.00, 126.88) }, // Neck
		{ TEXT("Head"), FVector(71.98, 0.00, 136.94) }, // Head
		{ TEXT("Jaw"), FVector(93.03, 0.00, 129.47) }, // Jaw
		{ TEXT("Spring"), FVector(92.11, 0.00, 156.07) }, // Spring
		{ TEXT("SpringStub"), FVector(92.11, 0.00, 156.07) }, // SpringStub
		{ TEXT("Eye"), FVector(113.31, -28.82, 143.53) }, // EyeL
		{ TEXT("Eye"), FVector(113.31, 27.42, 144.08) }, // EyeR
		{ TEXT("PistonSleeve"), FVector(0.00, 0.00, 0.00) }, // SleeveL
		{ TEXT("PistonRod"), FVector(0.00, 0.00, 0.00) }, // RodL
		{ TEXT("PistonSleeve"), FVector(0.00, 0.00, 0.00) }, // SleeveR
		{ TEXT("PistonRod"), FVector(0.00, 0.00, 0.00) }, // RodR
		{ TEXT("FrontL_Upper"), FVector(42.40, -24.12, 118.34) }, // FrontL_Upper
		{ TEXT("FrontL_Lower"), FVector(58.21, -36.99, 73.20) }, // FrontL_Lower
		{ TEXT("FrontL_Foot"), FVector(70.75, -46.67, 27.45) }, // FrontL_Foot
		{ TEXT("FrontR_Upper"), FVector(42.40, 24.12, 118.34) }, // FrontR_Upper
		{ TEXT("FrontR_Lower"), FVector(58.21, 36.99, 73.20) }, // FrontR_Lower
		{ TEXT("FrontR_Foot"), FVector(70.75, 46.67, 27.45) }, // FrontR_Foot
		{ TEXT("RearL_Upper"), FVector(-50.33, -12.52, 118.19) }, // RearL_Upper
		{ TEXT("RearL_Lower"), FVector(-60.20, -37.94, 71.22) }, // RearL_Lower
		{ TEXT("RearL_Foot"), FVector(-56.30, -48.63, 23.64) }, // RearL_Foot
		{ TEXT("RearR_Upper"), FVector(-50.33, 12.52, 118.19) }, // RearR_Upper
		{ TEXT("RearR_Lower"), FVector(-60.20, 37.94, 71.22) }, // RearR_Lower
		{ TEXT("RearR_Foot"), FVector(-56.30, 48.63, 23.64) }, // RearR_Foot
	};
	// PIVOTS END
	constexpr int32 NumSparks = 56;
	static const FVector CellMount(-80.52, 0, -9.64); // centre of the shock cell in the body's own axes, from assets/hound/cell/cell.json

	static float Sm(float A, float B, float X) { const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f); return T * T * (3 - 2 * T); }
	static FQuat Pitch(float Deg) { return FQuat(FVector(0, 1, 0), -FMath::DegreesToRadians(Deg)); } // + lifts the nose
	static FQuat Yaw(float Deg) { return FQuat(FVector(0, 0, 1), FMath::DegreesToRadians(Deg)); }    // + turns right
	static FQuat Roll(float Deg) { return FQuat(FVector(1, 0, 0), FMath::DegreesToRadians(Deg)); }
	struct FHoundPoseKey { float T, V; };
	template <int32 N> static float Keys(const FHoundPoseKey (&K)[N], float T)
	{
		if (T <= K[0].T) return K[0].V;
		for (int32 i = 1; i < N; ++i) if (T < K[i].T) return FMath::Lerp(K[i - 1].V, K[i].V, Sm(K[i - 1].T, K[i].T, T));
		return K[N - 1].V;
	}
	/** Damped spring. Everything heavy rides on one of these. */
	struct FSpring
	{
		float X = 0, V = 0;
		float Step(float Goal, float Hz, float Damping, float Dt)
		{
			const float W = 6.2832f * Hz;
			V += (W * W * (Goal - X) - 2 * Damping * W * V) * Dt;
			X += V * Dt;
			return X;
		}
	};
	struct FLeg
	{
		FVector Plant = FVector(0, 0, 0), From = FVector(0, 0, 0); // ground point below the ankle, world space
		float PlantYaw = 0, FromYaw = 0, Swing = 1, SwingFrom = 0, Tip = 0;
		bool bSwing = false, bGait = false;
	};
	struct FSparkBit { FVector P = FVector(0, 0, 0), V = FVector(0, 0, 0); float Life = 0, Full = 1; };
}

struct FHoundRig
{
	FTransform Pose[Hound::NumParts]; // relative to the component
	bool bShow[Hound::NumParts];
	Hound::FSparkBit Bits[Hound::NumSparks];
	float Eye = 1, Alert = 0, Scan = 0, Heat = 0;
	bool bAnySparks = false;

	void Hit(bool bWeak)
	{
		const float Side = Rand() < 0.5f ? -1.f : 1.f;
		BackX.V -= bWeak ? 95.f : 40.f;
		PitchS.V += bWeak ? 85.f : 30.f;
		RollS.V += Side * (bWeak ? 70.f : 45.f);
		HeadYaw.V += Side * (bWeak ? 420.f : 170.f);
		HeadPitch.V += bWeak ? 330.f : 110.f;
		JawS.V -= bWeak ? 620.f : 130.f;
		PlateS.V += bWeak ? 160.f : 240.f;
		Blink = bWeak ? 0.22f : 0.09f;
		PendingWeak += bWeak ? 1 : 0;
		PendingBody += bWeak ? 0 : 1;
	}

	void Update(const FTransform& World, float InDt, float Speed, float Windup, float Swipe, float Stun, float Death, bool bBroken)
	{
		using namespace Hound;
		const float Dt = FMath::Clamp(InDt, 0.f, 0.1f);
		const FVector At = World.GetLocation();
		const FQuat Facing = World.GetRotation();
		const float Heading = FMath::RadiansToDegrees(FMath::Atan2(Facing.RotateVector(FVector(1, 0, 0)).Y, Facing.RotateVector(FVector(1, 0, 0)).X));
		Speed = FMath::Abs(Speed);
		Windup = FMath::Clamp(Windup, 0.f, 1.f);
		Swipe = FMath::Clamp(Swipe, 0.f, 1.f);
		Stun = FMath::Clamp(Stun, 0.f, 1.f);
		Death = FMath::Clamp(Death, 0.f, 1.f);

		// A spawn, a respawn or a teleport starts from a clean stance.
		const bool bFresh = !bStarted || (At - LastAt).SizeSquared() > 250.f * 250.f || (LastDeath > 0.5f && Death < 0.05f);
		if (bFresh)
		{
			const float KeepTime = Time;
			ResetMotion();
			Time = KeepTime;
			for (int32 i = 0; i < 4; ++i) { Legs[i] = FLeg(); Legs[i].Plant = World.TransformPosition(Neutral(i)); Legs[i].PlantYaw = Heading; }
			LastAt = At;
			LastHeading = Heading;
			bWasBroken = bBroken;
			if (!bBroken) Loose = -1;
		}
		bStarted = true;
		Time += Dt;

		// ---- what the ground is doing under it
		if (Dt > 1e-4f)
		{
			const FVector Raw = (At - LastAt) * (1.f / Dt);
			const float K = 1 - FMath::Exp(-Dt * 14.f);
			const float Before = (float)Vel.Size();
			Vel = Vel + (FVector(Raw.X, Raw.Y, 0) - Vel) * K;
			Accel += (FMath::Clamp(((float)Vel.Size() - Before) / Dt, -1400.f, 1400.f) - Accel) * (1 - FMath::Exp(-Dt * 7.f));
			float Turn = Heading - LastHeading;
			Turn -= 360.f * FMath::RoundToFloat(Turn / 360.f);
			TurnRate += (FMath::Clamp(Turn / Dt, -260.f, 260.f) - TurnRate) * (1 - FMath::Exp(-Dt * 8.f));
		}
		LastAt = At;
		LastHeading = Heading;
		Gait += (Speed - Gait) * (1 - FMath::Exp(-Dt * 9.f));

		const float Alive = 1 - Sm(0.f, 0.2f, Death);
		const float Run = FMath::Clamp(Gait / 420.f, 0.f, 1.f), Move = Sm(8.f, 70.f, Gait) * Alive;
		const float Stride = FMath::Lerp(92.f, 205.f, Run), Duty = FMath::Lerp(0.67f, 0.47f, Run);
		const bool bMoving = Speed > 12.f && Gait > 12.f && Death <= 0;
		if (bMoving) Phase = FMath::Frac(Phase + Gait / Stride * Dt);

		// Rise follows the caller exactly, since it is the telegraph. Release is eased so a cancelled windup never pops.
		Wind = Windup >= Wind ? Windup : FMath::Max(Windup, Wind - Dt * 7.f);
		StunS += (Stun - StunS) * (1 - FMath::Exp(-Dt * 9.f));
		const float S = StunS * (1 - Sm(0.f, 0.5f, Death));
		const bool bSwipe = Swipe > 0 && Death <= 0;
		const float W = Wind * (bSwipe ? 1 - Sm(0.f, 0.14f, Swipe) : 1.f) * Alive * (1 - S);
		const float Click1 = Sm(0.18f, 0.25f, W), Click2 = Sm(0.46f, 0.53f, W), Tense = Sm(0.6f, 0.95f, W);

		// ---- ratchet, snap and break beats fire once as their moment passes
		if (Death <= 0)
		{
			for (const float Beat : { 0.18f, 0.46f })
				if (LastWind < Beat && Windup >= Beat && !(bBroken && Beat < 0.3f))
				{
					JawS.V -= bBroken ? 90.f : 240.f;
					HeadPitch.V += bBroken ? 40.f : 120.f;
					PlateS.V += bBroken ? 30.f : 150.f;
					HeatS = 1;
					PendingJaw += bBroken ? 3 : 7;
				}
			if (bBroken) { if (LastSwipe < 0.45f && Swipe >= 0.45f) PendingTeeth += 5; }
			else if (LastSwipe < 0.5f && Swipe >= 0.5f) { PlateS.V += 150.f; HeatS = 1; PendingJaw += 7; } // the spring cocks again for the second snap
			if (!bBroken) for (const float Beat : { 0.24f, 0.72f }) if (LastSwipe < Beat && Swipe >= Beat) { PendingTeeth += 11; HeadPitch.V -= 90.f; }
		}
		LastWind = Windup;
		LastSwipe = Swipe;
		LastDeath = Death;
		const bool bSnapped = bBroken && !bWasBroken;
		bWasBroken = bBroken;
		if (!bBroken) Loose = -1;

		// ---- swipe keys: a double cross-cut, or one short lunge without the spring
		float SwYaw = 0, SwJaw = 0, SwReach = 0, SwNeck = 0, SwOn = 0;
		if (bSwipe)
		{
			SwOn = Sm(0.f, 0.06f, Swipe) * (1 - Sm(0.88f, 1.f, Swipe));
			if (!bBroken)
			{
				static const FHoundPoseKey Y[] = { { 0, 0 }, { .11f, 38 }, { .27f, -46 }, { .42f, -41 }, { .55f, -46 }, { .76f, 46 }, { .87f, 32 }, { 1, 0 } };
				static const FHoundPoseKey J[] = { { 0, -26 }, { .12f, -30 }, { .24f, 11 }, { .33f, 9 }, { .50f, -27 }, { .60f, -30 }, { .72f, 11 }, { .84f, 9 }, { 1, 8 } };
				static const FHoundPoseKey R[] = { { 0, -19 }, { .10f, 6 }, { .25f, 36 }, { .44f, 14 }, { .58f, 18 }, { .74f, 40 }, { .86f, 20 }, { 1, 0 } };
				SwYaw = Keys(Y, Swipe); SwJaw = Keys(J, Swipe); SwReach = Keys(R, Swipe);
			}
			else
			{
				static const FHoundPoseKey Y[] = { { 0, 0 }, { .2f, 26 }, { .48f, -28 }, { .7f, -18 }, { 1, 0 } };
				static const FHoundPoseKey J[] = { { 0, -4 }, { .25f, -12 }, { .45f, 4 }, { 1, -2 } };
				static const FHoundPoseKey R[] = { { 0, -8 }, { .2f, -4 }, { .46f, 17 }, { .7f, 8 }, { 1, 0 } };
				SwYaw = Keys(Y, Swipe); SwJaw = Keys(J, Swipe); SwReach = Keys(R, Swipe);
			}
			SwNeck = 15 * SwOn;
		}

		// ---- goals for the heavy masses
		const float Cycle = Phase * 6.2832f, Breath = FMath::Sin(Time * 1.5f);
		const float Busy = FMath::Max(W, SwOn);
		const float Idle = (1 - Move) * (1 - Busy) * (1 - S) * Alive;
		const float Tremble = Tense * (1 - SwOn) * FMath::Sin(Time * 71.f) * 0.9f + S * FMath::Sin(Time * 53.f) * FMath::Max(0.f, FMath::Sin(Time * 2.9f) - 0.72f) * 9.f;
		const float BackGoal = -7 * Click1 - 8 * Click2 - 4 * Tense + SwReach;
		const float DropGoal = -Idle * 0.9f * (1 - Breath) - 3 * Click1 - 6 * Click2 - 3 * Tense - 7 * SwOn - 12 * S - 3 * Run * Move + Move * FMath::Lerp(1.5f, 3.4f, Run) * FMath::Sin(Cycle * 2 + 0.6f);
		const float PitchGoal = -2.5f * Click1 - 3.5f * Click2 + 3 * SwOn - 4 * S + FMath::Clamp(Accel * 0.006f, -6.f, 5.f) + Move * FMath::Lerp(0.8f, 2.2f, Run) * FMath::Sin(Cycle * 2 - 0.5f);
		const float RollGoal = Move * FMath::Lerp(2.8f, 1.1f, Run) * FMath::Sin(Cycle + 0.5f) + FMath::Clamp(TurnRate * 0.035f, -6.f, 6.f) * Move + S * (4 + 2.5f * FMath::Sin(Time * 1.9f));
		const float Look = Idle * (15 * FMath::Sin(Time * 0.63f) + 9 * FMath::Sin(Time * 1.47f + 1)) + FMath::Clamp(TurnRate * 0.16f, -24.f, 24.f);

		float NeckGoal = -31 + Idle * (3.5f * FMath::Sin(Time * 0.41f) + 1.2f * Breath) + 9 * Click1 + 7 * Click2 + 3 * Tense + SwNeck + 4 * Run * Move - 6 * S + (bBroken ? -3.f : 0.f);
		float HeadGoal = -4 - 4 * Click1 - 5 * Click2 + 2 * SwOn - 7 * S + Idle * 3 * FMath::Sin(Time * 0.9f);
		const float YawGoal = Look + 9 * Click1 + 7 * Click2 + S * 11 * FMath::Sin(Time * 1.7f);
		float JawGoal = bBroken ? -2 - 8 * Click2 + 1.5f * FMath::Sin(Time * 2.3f) : 8 - 13 * Click1 - 14 * Click2 - 7 * Tense;
		if (bSwipe) JawGoal = FMath::Lerp(JawGoal, SwJaw, Sm(0.f, 0.05f, Swipe));
		JawGoal += -11 * S + Idle * 1.5f * FMath::Sin(Time * 2.1f);
		const float PlateGoal = 5 * Click1 + 7 * Click2 + 2 * Tense + 5 * SwOn;

		// Stable at any frame rate: the springs always step at 120 Hz or finer.
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(Dt * 120.f));
		for (int32 i = 0; i < Steps && Dt > 0; ++i)
		{
			const float H = Dt / Steps;
			BackX.Step(BackGoal, bSwipe ? 9.f : 4.5f, 0.8f, H);
			DropZ.Step(DropGoal, 3.6f, 0.5f, H);
			PitchS.Step(PitchGoal, 3.4f, 0.5f, H);
			RollS.Step(RollGoal, 2.8f, 0.5f, H);
			NeckS.Step(NeckGoal, bSwipe ? 7.f : 3.4f, 0.62f, H);
			HeadPitch.Step(HeadGoal, 4.2f, 0.5f, H);
			HeadYaw.Step(YawGoal, 3.2f, 0.6f, H);
			SwingYaw.Step(SwYaw, 13.f, 0.8f, H);
			JawS.Step(JawGoal, 15.f, bBroken ? 0.28f : 0.6f, H);
			PlateS.Step(PlateGoal, 8.f, 0.3f, H);
			TailYaw.Step(-TurnRate * 0.10f + Move * 7 * FMath::Sin(Cycle - 0.9f) + Idle * 6 * FMath::Sin(Time * 0.8f) - SwingYaw.X * 0.45f, 2.2f, 0.4f, H);
			TailPitch.Step(Busy * 13 - 15 * S + 2 * Breath * Idle - DropZ.X * 0.5f + 5 * Run * Move, 2.6f, 0.35f, H);
		}
		JawS.X = FMath::Clamp(JawS.X, -34.f, 12.f);
		PlateS.X = FMath::Clamp(PlateS.X, -0.5f, 20.f);

		// ---- collapse
		static const FHoundPoseKey DZ[] = { { 0, 0 }, { .22f, -15 }, { .54f, -54 }, { .62f, -51 }, { .72f, -55 }, { 1, -55 } };
		static const FHoundPoseKey DP[] = { { 0, 0 }, { .22f, -10 }, { .50f, 5 }, { .62f, 1 }, { .75f, 4 }, { 1, 4 } };
		static const FHoundPoseKey DR[] = { { 0, 0 }, { .30f, 4 }, { .55f, 9 }, { .68f, 6 }, { 1, 7 } };
		static const FHoundPoseKey DN[] = { { 0, -31 }, { .25f, -12 }, { .48f, 8 }, { .66f, -10 }, { .75f, -6 }, { .86f, -11 }, { 1, -11 } };
		static const FHoundPoseKey DH[] = { { 0, -4 }, { .25f, 12 }, { .48f, 15 }, { .66f, -2 }, { 1, 1 } };
		static const FHoundPoseKey DJ[] = { { 0, 8 }, { .3f, -20 }, { .55f, 5 }, { .66f, 8 }, { .78f, 4 }, { 1, 9 } };
		const float Dead = Sm(0.f, 0.12f, Death), Limp = 1 - Dead;

		const FQuat BodyRot = Yaw(SwingYaw.X * 0.16f * Limp) * Pitch(-4 + PitchS.X * Limp + Keys(DP, Death) + Tremble * 0.25f) * Roll(RollS.X * Limp + Keys(DR, Death));
		const FVector BodyAt(RestX + BackX.X * Limp, Move * 2.2f * FMath::Sin(Cycle + 0.5f) * (1 - Run * 0.6f), RestZ + DropZ.X * Limp + Keys(DZ, Death));
		const FTransform BodyT(BodyRot, BodyAt);
		Pose[Body] = BodyT;
		auto Hang = [&](int32 Part, const FTransform& Parent, int32 ParentPart, const FQuat& Local) { Pose[Part] = FTransform(Parent.GetRotation() * Local, Parent.TransformPosition(Info[Part].Pivot - Info[ParentPart].Pivot)); };
		Hang(Plate, BodyT, Body, Pitch(PlateS.X * Limp));
		const float TY = TailYaw.X * Limp, TP = TailPitch.X * Limp;
		// The tail grows backwards, so lifting it is a nose-down turn. Later joints lag the first.
		Hang(Tail1, BodyT, Body, Yaw(TY * 0.7f) * Pitch(-TP * 0.5f - 3 * Limp + 7 * Dead));
		Hang(Tail2, Pose[Tail1], Tail1, Yaw(TY) * Pitch(-TP * 0.7f - 5 * Limp + 5 * Dead));
		Hang(Tail3, Pose[Tail2], Tail2, Yaw(TY * 1.2f) * Pitch(-TP * 0.8f - 6 * Limp + 1 * Dead));

		// Neck and skull hold their own attitude so the eyes stay steady over the gait.
		const float NP = FMath::Lerp(NeckS.X, Keys(DN, Death), Dead), HP = FMath::Lerp(HeadPitch.X, Keys(DH, Death), Dead);
		const float NY = (HeadYaw.X * 0.45f + SwingYaw.X * 0.42f) * Limp + 6 * Dead, HY = (HeadYaw.X * 0.55f + SwingYaw.X * 0.44f) * Limp + 9 * Dead;
		const FQuat Level = Yaw(SwingYaw.X * 0.16f * Limp) * Roll(RollS.X * 0.3f * Limp);
		const FQuat NeckRot = Level * Yaw(NY) * Pitch(NP);
		Pose[Neck] = FTransform(NeckRot, BodyT.TransformPosition(Info[Neck].Pivot - Info[Body].Pivot));
		const FVector HeadAt = Pose[Neck].TransformPosition(FVector(NeckLength, 0, 0));
		const float HeadTilt = HY * 0.28f + (bBroken ? 5.f : 0.f) * Limp + 7 * Dead + S * 8;
		Pose[Head] = FTransform(Level * Yaw(NY + HY) * Pitch(HP + Tremble * 0.6f) * Roll(HeadTilt), HeadAt);
		const float JawDeg = FMath::Lerp(JawS.X, Keys(DJ, Death), Dead) + Tremble * 0.5f;
		Hang(Jaw, Pose[Head], Head, Pitch(JawDeg) * Yaw(bBroken ? 1.6f : 0.f) * Roll(bBroken ? -4.5f : 0.f)); // without the spring it hangs crooked
		Hang(EyeL, Pose[Head], Head, FQuat(0, 0, 0, 1));
		Hang(EyeR, Pose[Head], Head, FQuat(0, 0, 0, 1));
		Hang(Spring, Pose[Head], Head, Pitch(SpringPitch));
		Pose[SpringStub] = Pose[Spring];
		// Opening the jaws cocks the spring: it shortens against the brow cup.
		const float Cocked = FMath::Clamp((8 - JawDeg) / 34.f, -0.1f, 1.1f);
		Pose[Spring].SetScale3D(FVector(1 - 0.24f * Cocked, 1 + 0.03f * Cocked, 1 + 0.03f * Cocked));

		for (int32 i = 0; i < 2; ++i) // neck rams: the sleeve rides on the chest, the rod on the skull, each aimed at the other
		{
			const float Sd = i ? 1.f : -1.f;
			const FVector A = BodyT.TransformPosition(FVector(50, Sd * 18.5f, 131) - Info[Body].Pivot), B = Pose[Head].TransformPosition(FVector(77, Sd * 14.5f, 129) - Info[Head].Pivot);
			const FQuat Aim = FQuat::FindBetweenNormals(FVector(1, 0, 0), (B - A).GetSafeNormal());
			Pose[i ? SleeveR : SleeveL] = FTransform(Aim, A);
			Pose[i ? RodR : RodL] = FTransform(Aim * Yaw(180), B);
		}

		// ---- feet: planted in the world until the gait or a turn asks for a step
		const float StanceTime = bMoving ? Duty * Stride / FMath::Max(Gait, 20.f) : 0.f;
		FVector Reach = Vel * (StanceTime * 0.5f);
		if (Reach.Size() > 44.f) Reach = Reach * (44.f / Reach.Size());
		Lead = Lead + (Reach - Lead) * (1 - FMath::Exp(-Dt * 12.f)); // eased, so an abrupt stop does not yank a foot out of the air
		int32 InAir = 0;
		for (const FLeg& L : Legs) InAir += L.bSwing ? 1 : 0;
		for (int32 i = 0; i < 4; ++i)
		{
			FLeg& L = Legs[i];
			const bool bFront = i < 2;
			const FVector Home = World.TransformPosition(Neutral(i));
			const FVector Goal = Home + Lead;
			// Walk order RL FL RR FR closes up into a diagonal trot with speed.
			const float Offset = i == 0 ? FMath::Lerp(0.25f, 0.5f, Run) : i == 1 ? FMath::Lerp(0.75f, 1.f, Run) : i == 2 ? 0.f : 0.5f;
			const float P = FMath::Frac(Phase + Offset);
			const float Err = (float)(Home - L.Plant).Size();
			const bool bWindow = bMoving && P > Duty;
			if (!L.bSwing)
			{
				const bool bSettle = !bMoving && Busy < 0.05f && S < 0.5f && Death <= 0 && InAir < 1 && Err > 9.f;
				if (bWindow || bSettle || (Err > 62.f && Death <= 0))
				{
					L.bSwing = true; L.bGait = bWindow; L.From = L.Plant; L.FromYaw = L.PlantYaw; L.Swing = 0;
					L.SwingFrom = bWindow ? FMath::Min((P - Duty) / (1 - Duty), 0.8f) : 0.f;
					++InAir;
				}
			}
			float Lift = 0, Tip = 0;
			FVector Ground = L.Plant;
			float FootYaw = L.PlantYaw;
			if (L.bSwing)
			{
				bool bDown;
				if (L.bGait && bWindow) { L.Swing = FMath::Max(L.Swing, ((P - Duty) / (1 - Duty) - L.SwingFrom) / (1 - L.SwingFrom)); bDown = false; }
				else { bDown = L.bGait && bMoving; L.Swing += Dt / 0.26f; L.bGait = L.bGait && bMoving; }
				bDown = bDown || L.Swing >= 1;
				const float T = bDown ? 1.f : L.Swing;
				float Delta = Heading - L.FromYaw;
				Delta -= 360.f * FMath::RoundToFloat(Delta / 360.f);
				Ground = L.From + (Goal - L.From) * Sm(0.05f, 0.95f, T);
				FootYaw = L.FromYaw + Delta * T;
				const float Far = FMath::Clamp((float)(Goal - L.From).Size() / 60.f, 0.45f, 1.f);
				Lift = FMath::Sin(FMath::Pow(T, 0.8f) * 3.1416f) * FMath::Lerp(13.f, 21.f, Run) * Far;
				Tip = Far * (-30 * FMath::Sin(FMath::Clamp(T * 1.7f, 0.f, 1.f) * 3.1416f) + 13 * Sm(0.55f, 0.85f, T) * (1 - Sm(0.9f, 1.f, T)));
				if (bDown)
				{
					L.bSwing = false; L.Plant = Goal; L.PlantYaw = Heading; Lift = Tip = 0; Ground = Goal; FootYaw = Heading; --InAir;
					const float Weight = Far * (0.35f + 0.65f * Run); // each landing loads the frame
					DropZ.V -= 34.f * Weight; PitchS.V += (bFront ? -26.f : 15.f) * Weight; RollS.V += (i % 2 ? 1.f : -1.f) * 16.f * Weight; PlateS.V += 42.f * Weight; HeadPitch.V -= (bFront ? 26.f : 9.f) * Weight;
				}
			}
			FVector Foot = World.InverseTransformPosition(Ground);
			if (!L.bSwing) // the heel peels up as the body passes over
				Tip = -FMath::Clamp(((float)(Neutral(i).X - Foot.X) - 16.f) * 1.1f, 0.f, 24.f) * Move;
			L.Tip += (Tip - L.Tip) * (1 - FMath::Exp(-Dt * 30.f));
			float FootPitch = L.Tip, Turned = FootYaw - Heading;

			// Falling: forelegs slide ahead, hind legs trail behind.
			const float Slide = Sm(bFront ? 0.03f : 0.2f, bFront ? 0.42f : 0.55f, Death);
			if (Slide > 0)
			{
				const FVector Sprawl = Neutral(i) + FVector(bFront ? 72.f : -74.f, (i % 2 ? 1.f : -1.f) * (bFront ? 5.f : 9.f), 0);
				Foot = Foot + (Sprawl - Foot) * Slide;
				Lift *= 1 - Slide;
				FootPitch = FMath::Lerp(FootPitch, bFront ? 0.f : -24.f, Slide);
				Turned = FMath::Lerp(Turned, (i % 2 ? 1.f : -1.f) * 12.f, Slide);
			}
			Foot.Z = FMath::Max((float)Foot.Z * (1 - Slide), -40.f) + Lift;
			Solve(i, Foot, FootPitch, Turned);
		}

		// ---- light
		Blink = FMath::Max(0.f, Blink - Dt);
		HeatS = FMath::Max(0.f, HeatS - Dt * 2.6f);
		const float Flicker = FMath::Sin(Time * 47.f) * FMath::Sin(Time * 19.f) > 0.15f ? 1.f : 0.12f;
		Eye = (Blink > 0 ? 0.1f : 1.f) * (1 + 0.9f * W + 0.9f * SwOn) * FMath::Lerp(1.f, 0.55f * Flicker, S);
		if (Death > 0) Eye *= (Death < 0.55f ? Flicker : 1.f) * (1 - Sm(0.45f, 0.75f, Death));
		Alert = FMath::Clamp(FMath::Max(Click1 * 0.5f + Click2 * 0.5f, SwOn), 0.f, 1.f);
		Scan = FMath::Sin(Time * (1.3f + 2.2f * Busy)) * (1 - Busy);
		Heat = FMath::Clamp(HeatS * 0.7f + Cocked * 0.65f * FMath::Max(Busy, 0.f), 0.f, 1.5f) * Alive;

		// ---- sparks and the thrown spring
		const FVector WSpring = World.TransformPosition(Pose[Spring].TransformPosition(FVector(17, 0, 0)));
		const FVector WHinge = World.TransformPosition(Pose[Jaw].GetLocation()), WTeeth = World.TransformPosition(Pose[Jaw].TransformPosition(FVector(44, 0, -12)));
		const FVector Ahead = Facing.RotateVector(FVector(1, 0, 0)), Right = Facing.RotateVector(FVector(0, 1, 0)), Up(0, 0, 1);
		for (; PendingWeak > 0; --PendingWeak) Burst(WSpring, Ahead * 120 + Up * 170, 20, 300);
		for (; PendingBody > 0; --PendingBody) Burst(World.TransformPosition(BodyT.TransformPosition(FVector(30, 0, 30))), Up * 150, 9, 240);
		if (PendingJaw > 0) { Burst(WHinge + Right * 17, Right * 160 + Up * 60, PendingJaw, 120); Burst(WHinge - Right * 17, Right * -160 + Up * 60, PendingJaw, 120); PendingJaw = 0; }
		if (PendingTeeth > 0) { Burst(WTeeth, Ahead * 180 + Up * 60, PendingTeeth, 260); PendingTeeth = 0; }
		if (bSnapped && Death <= 0)
		{
			Burst(WSpring, Ahead * 160 + Up * 260, 26, 380);
			Loose = 0;
			LooseAt = World.TransformPosition(Pose[Spring].GetLocation());
			LooseRot = Facing * Pose[Spring].GetRotation();
			LooseVel = Ahead * 210 + Right * (Rand() < 0.5f ? -170.f : 170.f) + Up * 430;
			JawS.V -= 700; HeadPitch.V += 300;
		}
		Arc -= Dt;
		if (Arc <= 0 && (S > 0.25f || (Death > 0 && Death < 0.9f)))
		{
			Burst(World.TransformPosition(BodyT.TransformPosition(CellMount)), Ahead * -120 + Up * 90, 4, 210); // the shock cell shorting out
			Arc = 0.08f + 0.28f * Rand();
		}
		bAnySparks = false;
		for (FSparkBit& B : Bits)
		{
			if (B.Life <= 0) continue;
			B.Life -= Dt;
			B.V = B.V * FMath::Exp(-Dt * 1.6f) + FVector(0, 0, -980.f * Dt);
			B.P = B.P + B.V * Dt;
			if (B.P.Z < At.Z + 1 && B.V.Z < 0) { B.P.Z = At.Z + 1; B.V = FVector(B.V.X * 0.55f, B.V.Y * 0.55f, B.V.Z * -0.35f); }
			bAnySparks = bAnySparks || B.Life > 0;
		}
		for (int32 i = 0; i < NumParts; ++i) bShow[i] = true;
		bShow[SpringStub] = bBroken;
		bShow[Spring] = !bBroken;
		if (bBroken && Loose >= 0 && Loose < 2.6f)
		{
			Loose += Dt;
			LooseVel.Z -= 980.f * Dt;
			LooseAt = LooseAt + LooseVel * Dt;
			if (LooseAt.Z < At.Z + 6 && LooseVel.Z < 0) { LooseAt.Z = At.Z + 6; LooseVel = FVector(LooseVel.X * 0.5f, LooseVel.Y * 0.5f, LooseVel.Z < -60 ? LooseVel.Z * -0.42f : 0.f); }
			const float Spin = FMath::Min((float)LooseVel.Size() * 2.4f, 900.f) * Dt;
			LooseRot = (Yaw(Spin * 0.5f) * Pitch(Spin) * LooseRot).GetNormalized();
			const float Shrink = 1 - Sm(2.2f, 2.6f, Loose);
			Pose[Spring] = FTransform(Facing.Inverse() * LooseRot, World.InverseTransformPosition(LooseAt), FVector(FMath::Max(Shrink, 0.02f)));
			bShow[Spring] = true;
		}
	}

	FVector SpringCentre() const { return bStarted ? Pose[Hound::Head].TransformPosition(FVector(109, 0, 149.5f) - Hound::Info[Hound::Head].Pivot) : FVector(112, 0, 90); }

	FVector CellCentre() const { return bStarted ? Pose[Hound::Body].TransformPosition(Hound::CellMount) : FVector(-90, 0, 93); }

	static constexpr float NeckLength = 34.f, SpringPitch = -13.6f, RestX = -9.f, RestZ = 97.f;
	/** Height of the ankle bearing over the sole. */
	static float Ankle(int32 Leg) { return Leg < 2 ? 25.8f : 25.94f; }
	/** Standing point below each ankle. Legs run FL FR RL RR, left is -Y. */
	static FVector Neutral(int32 Leg) { return FVector(Leg < 2 ? 42.f : -66.f, (Leg % 2 ? 1.f : -1.f) * (Leg < 2 ? 43.f : 45.f), 0); }

	Hound::FLeg Legs[4];
	float Phase = 0;

private:
	/** Two-link leg with a real hip axle: one roll to reach sideways, then both knees and hips turn on their bearings. */
	void Solve(int32 Leg, const FVector& Foot, float FootPitch, float FootYaw)
	{
		using namespace Hound;
		const int32 U = FrontL_Upper + Leg * 3, L = U + 1, F = U + 2;
		const FVector A = Info[L].Pivot - Info[U].Pivot, B = Info[F].Pivot - Info[L].Pivot;
		const FQuat FootRot = Yaw(FootYaw) * Pitch(FootPitch);
		const FVector Ball(FootPitch < 0 ? (Leg < 2 ? 35.f : 31.f) : (Leg < 2 ? -13.f : -18.f), 0, 0); // tipping rolls over the toes or the heel
		const FVector Want = Foot + Yaw(FootYaw).RotateVector(Ball) + FootRot.RotateVector(FVector(0, 0, Ankle(Leg)) - Ball);
		const FQuat BodyRot = Pose[Body].GetRotation();
		const FVector Hip = Pose[Body].TransformPosition(Info[U].Pivot - Info[Body].Pivot);
		const FVector D = BodyRot.Inverse().RotateVector(Want - Hip);
		const float Out = (float)(A.Y + B.Y), Rho = FMath::Max((float)FMath::Sqrt(D.Y * D.Y + D.Z * D.Z), FMath::Abs(Out) + 1);
		const float Fall = -FMath::Sqrt(Rho * Rho - Out * Out);
		const float Splay = FMath::Atan2((float)D.Z, (float)D.Y) - FMath::Atan2(Fall, Out);
		const float La = FMath::Sqrt((float)(A.X * A.X + A.Z * A.Z)), Lb = FMath::Sqrt((float)(B.X * B.X + B.Z * B.Z));
		const float Raw = FMath::Sqrt((float)(D.X * D.X) + Fall * Fall), R = FMath::Clamp(Raw, FMath::Abs(La - Lb) + 8, La + Lb - 0.6f);
		const float Aim = FMath::Atan2(Fall, (float)D.X);
		const float Bend = FMath::Acos(FMath::Clamp((La * La + R * R - Lb * Lb) / (2 * La * R), -1.f, 1.f));
		const float TU = Aim - Bend; // knees fold backwards
		const float KX = La * FMath::Cos(TU), KZ = La * FMath::Sin(TU);
		const float TL = FMath::Atan2(R * FMath::Sin(Aim) - KZ, R * FMath::Cos(Aim) - KX);
		const FQuat Hinge = BodyRot * Roll(FMath::RadiansToDegrees(Splay));
		Pose[U] = FTransform(Hinge * Pitch(FMath::RadiansToDegrees(TU - FMath::Atan2((float)A.Z, (float)A.X))), Hip);
		Pose[L] = FTransform(Hinge * Pitch(FMath::RadiansToDegrees(TL - FMath::Atan2((float)B.Z, (float)B.X))), Pose[U].TransformPosition(A));
		Pose[F] = FTransform(FootRot, Pose[L].TransformPosition(B));
	}

	void Burst(const FVector& P, const FVector& Push, int32 Count, float Spread)
	{
		for (Hound::FSparkBit& B : Bits)
		{
			if (Count <= 0) return;
			if (B.Life > 0) continue;
			--Count;
			B.P = P;
			B.V = Push + FVector(Rand() * 2 - 1, Rand() * 2 - 1, Rand() * 1.6f - 0.6f) * Spread;
			B.Life = B.Full = 0.22f + 0.5f * Rand();
		}
	}
	float Rand() { Seed = Seed * 1664525u + 1013904223u; return (Seed >> 8) * (1.f / 16777216.f); }
	void ResetMotion() { for (Hound::FSpring* X : { &BackX, &DropZ, &PitchS, &RollS, &HeadPitch, &HeadYaw, &SwingYaw, &PlateS, &TailYaw, &TailPitch }) *X = Hound::FSpring(); NeckS.X = -31; NeckS.V = 0; JawS.X = 8; JawS.V = 0; HeadPitch.X = -4; Vel = Lead = FVector(0, 0, 0); Accel = TurnRate = Gait = Wind = StunS = HeatS = Blink = 0; LastWind = LastSwipe = 0; }

	Hound::FSpring BackX, DropZ, PitchS, RollS, NeckS, HeadPitch, HeadYaw, SwingYaw, JawS, PlateS, TailYaw, TailPitch;
	FVector LastAt = FVector(0, 0, 0), Vel = FVector(0, 0, 0), Lead = FVector(0, 0, 0), LooseAt = FVector(0, 0, 0), LooseVel = FVector(0, 0, 0);
	FQuat LooseRot = FQuat(0, 0, 0, 1);
	float LastHeading = 0, Accel = 0, TurnRate = 0, Gait = 0, Wind = 0, StunS = 0, HeatS = 0, Blink = 0, Arc = 0, Loose = -1, Time = 0;
	float LastWind = 0, LastSwipe = 0, LastDeath = 0;
	int32 PendingWeak = 0, PendingBody = 0, PendingJaw = 0, PendingTeeth = 0;
	uint32 Seed = 20270101u;
	bool bStarted = false, bWasBroken = false;
};
// RIG END

static UStaticMesh* HoundMesh(const TCHAR* Name) { return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Hunt/Hound/Meshes/SM_Hound_%s.SM_Hound_%s"), Name, Name)); }

UScrapHoundVisualComponent::UScrapHoundVisualComponent()
{
	PrimaryComponentTick.bCanEverTick = false; // the owner drives UpdatePose
	SetMobility(EComponentMobility::Movable);
}

void UScrapHoundVisualComponent::BeginPlay()
{
	Super::BeginPlay();
	if (Build()) UpdatePose(0, 0, 0, 0, 0, 0, false); // stand up before the first tick
}

bool UScrapHoundVisualComponent::Build()
{
	if (Rig.IsValid()) return true;
	AActor* Owner = GetOwner();
	if (bTried || !Owner || !GetWorld() || !IsRegistered()) return false;
	bTried = true;
	if (IsNetMode(NM_DedicatedServer)) return false;

	auto Setup = [this](UStaticMeshComponent* C, UStaticMesh* Mesh)
	{
		C->SetupAttachment(this);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
		C->CanCharacterStepUpOn = ECB_No;
		C->SetStaticMesh(Mesh);
		C->RegisterComponent();
	};
	int32 Missing = 0;
	for (int32 i = 0; i < Hound::NumParts; ++i)
	{
		UStaticMesh* Mesh = HoundMesh(Hound::Info[i].Mesh);
		Missing += Mesh ? 0 : 1;
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner, NAME_None, RF_Transient);
		Setup(C, Mesh);
		Parts.Add(C);
	}
	if (Missing) UE_LOG(LogTemp, Error, TEXT("Scrap-Hound: %d meshes missing under /Game/Hunt/Hound. Run scripts/hound_import.py in the editor."), Missing);

	// Bolted below the tail, where a player behind the hound can see and shoot it.
	if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Hunt/Hound/Cell/SM_Hound_Cell.SM_Hound_Cell")))
	{
		Cell = NewObject<UStaticMeshComponent>(Owner, NAME_None, RF_Transient);
		Setup(Cell, Mesh);
	}
	else UE_LOG(LogTemp, Error, TEXT("Scrap-Hound: the shock cell is missing. Run scripts/cell_import.py in the editor."));

	Sparks = NewObject<UInstancedStaticMeshComponent>(Owner, NAME_None, RF_Transient);
	Sparks->SetUsingAbsoluteLocation(true);
	Sparks->SetUsingAbsoluteRotation(true);
	Sparks->SetUsingAbsoluteScale(true);
	Sparks->SetCastShadow(false);
	Setup(Sparks, HoundMesh(TEXT("Spark")));
	SparkPose.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector(0.001f)), Hound::NumSparks);
	Sparks->AddInstances(SparkPose, false, false);
	Sparks->SetVisibility(false);

	Glow = NewObject<UPointLightComponent>(Owner, NAME_None, RF_Transient);
	Glow->SetupAttachment(this);
	Glow->SetMobility(EComponentMobility::Movable);
	Glow->SetCastShadows(false);
	Glow->SetIntensityUnits(ELightUnits::Candelas);
	Glow->SetAttenuationRadius(210.f);
	Glow->RegisterComponent();

	Rig = MakeShared<FHoundRig>();
	return true;
}

void UScrapHoundVisualComponent::UpdatePose(float Dt, float SpeedCmPerSec, float Windup01, float Swipe01, float Stun01, float Death01, bool bBroken)
{
	if (!Build()) return;
	Rig->Update(GetComponentTransform(), Dt, SpeedCmPerSec, Windup01, Swipe01, Stun01, Death01, bBroken);
	Apply();
	if (Cell)
	{
		// It dims with the eyes on a hit, flickers out on death, and arcs for as long as the stun lasts.
		Cell->SetCustomPrimitiveDataFloat(0, FMath::Min(Rig->Eye, 1.3f));
		Cell->SetCustomPrimitiveDataFloat(1, FMath::Clamp(Stun01, 0.f, 1.f));
	}
}

void UScrapHoundVisualComponent::PlayHit(bool bWeakSpot)
{
	if (Build()) Rig->Hit(bWeakSpot);
}

FVector UScrapHoundVisualComponent::GetJawSpringLocation() const
{
	return GetComponentTransform().TransformPosition(Rig.IsValid() ? Rig->SpringCentre() : FVector(112, 0, 90));
}

FVector UScrapHoundVisualComponent::GetShockCellLocation() const
{
	return GetComponentTransform().TransformPosition(Rig.IsValid() ? Rig->CellCentre() : FVector(-90, 0, 93));
}

void UScrapHoundVisualComponent::Apply()
{
	if (Cell) Cell->SetRelativeTransform(FTransform(Hound::CellMount) * Rig->Pose[Hound::Body]);
	for (int32 i = 0; i < Parts.Num(); ++i)
	{
		UStaticMeshComponent* C = Parts[i];
		if (!C) continue;
		if (C->IsVisible() != Rig->bShow[i]) C->SetVisibility(Rig->bShow[i]);
		if (Rig->bShow[i]) C->SetRelativeTransform(Rig->Pose[i]);
	}
	for (const int32 i : { (int32)Hound::EyeL, (int32)Hound::EyeR })
		if (Parts[i])
		{
			Parts[i]->SetCustomPrimitiveDataFloat(0, Rig->Eye);
			Parts[i]->SetCustomPrimitiveDataFloat(1, Rig->Alert);
			Parts[i]->SetCustomPrimitiveDataFloat(2, Rig->Scan);
		}
	if (Parts[Hound::Spring]) Parts[Hound::Spring]->SetCustomPrimitiveDataFloat(0, Rig->Heat);
	if (Glow)
	{
		Glow->SetRelativeLocation(Rig->Pose[Hound::Head].TransformPosition(FVector(62, 0, 14)));
		Glow->SetLightColor(FMath::Lerp(FLinearColor(0.05f, 0.9f, 0.75f), FLinearColor(1.f, 0.32f, 0.05f), Rig->Alert));
		Glow->SetIntensity(Rig->Eye * 5.f);
	}
	DrawSparks();
}

void UScrapHoundVisualComponent::DrawSparks()
{
	if (!Sparks || (!Rig->bAnySparks && !bSparksShown)) return;
	for (int32 i = 0; i < Hound::NumSparks; ++i)
	{
		const Hound::FSparkBit& B = Rig->Bits[i];
		const float K = B.Life > 0 ? FMath::Min(B.Life / B.Full * 1.6f, 1.f) : 0.001f;
		const float Long = FMath::Clamp((float)B.V.Size() * 0.028f, 1.5f, 13.f);
		SparkPose[i] = FTransform(FRotationMatrix::MakeFromX(B.V.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector)).ToQuat(), B.P, FVector(Long * K, 0.75f * K, 0.75f * K));
	}
	Sparks->BatchUpdateInstancesTransforms(0, SparkPose, false, true, true);
	if (bSparksShown != Rig->bAnySparks) { bSparksShown = Rig->bAnySparks; Sparks->SetVisibility(bSparksShown); }
}

void UScrapHoundVisualComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	for (UStaticMeshComponent* C : Parts) if (IsValid(C)) C->DestroyComponent();
	if (IsValid(Cell)) Cell->DestroyComponent();
	if (IsValid(Sparks)) Sparks->DestroyComponent();
	if (IsValid(Glow)) Glow->DestroyComponent();
	Parts.Reset();
	Cell = nullptr;
	Sparks = nullptr;
	Glow = nullptr;
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}
