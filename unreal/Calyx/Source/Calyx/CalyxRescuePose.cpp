#include "CalyxRescuePose.h"
#include "CalyxCharacter.h"
#include "HuntPlayerComponent.h"
#include "Components/SkeletalMeshComponent.h"

namespace CalyxKneel // named fully, since a unity build shares short names between files
{
using P = FRescuePose;

// >>> keys
// hips x y z turn pitch | chest turn lean tilt | head turn pitch tilt | left foot x y turn | right toes x y turn pitch | weapon x y z turn pitch, elbow x y z | free hand x y z, elbow x y z
// Rows: spear downed, spear helping, bow downed, bow helping.
const float Keys[4][P::Num] = {
	{ 0, -19, 42, 6, -22,   8, -55, 5,   -4, -58, 6,   15, 40, -8,   -13, -37, 4, -62,   -34, 42, 0, 0, 82, -70, -30, -50,   -17, 10, 11.5f, 80, -7, -16 },
	{ 0, -5, 47, 4, -8,   10, -24, 0,   0, -24, 0,   16, 42, -8,   -13, -32, 4, -62,   -40, 30, 0, 0, 88, -70, -30, -50,   0, 0, 0, 70, -10, -50 },
	{ 0, -19, 43, -4, -22,   -8, -53, -5,   4, -56, -6,   15, 40, -8,   -13, -37, 4, -62,   4, 23, 10.5f, 40, -6, 70, -10, -40,   7.5f, 16, -4.5f, -47, 19, -44 },
	{ 0, -5, 47, -4, -12,   -12, -38, 0,   0, -34, 0,   16, 42, -8,   -13, -32, 4, -62,   4, 23, 11, 36, -5, 70, -10, -40,   0, 0, 0, -70, -10, -50 },
};
// <<< keys
}

/** Backward Euler, as the other springs of the pose, so a long frame cannot make it shoot past. */
void FRescueLayer::FEased::Step(float Goal, float W, float Dt, float Damping)
{
	const float F = 1 + 2 * Dt * W * Damping, H = Dt * W * W, D = 1 / (F + Dt * H);
	const float N = (F * X + Dt * V + Dt * H * Goal) * D;
	V = (V + H * (Goal - X)) * D;
	X = N;
}

FRescueInput FRescueInput::Gather(const ACalyxCharacter& Who)
{
	FRescueInput R;
	const UHuntPlayerComponent* Hunt = Who.Hunt;
	if (!Hunt) return R;
	R.bDowned = Hunt->IsDowned();
	R.bHelping = !R.bDowned && Hunt->IsRescuing();
	if (!R.bDowned && !R.bHelping) return R;
	if (R.bDowned) R.DownAge = FMath::Clamp((float)(Hunt->GetClockTime() - Hunt->DownStartTime()), 0.f, 60.f);
	R.Revive = Hunt->Revive01();
	const ACalyxCharacter* Other = R.bHelping ? Hunt->GetRescueTarget() : Hunt->IsBeingRevived() ? Hunt->GetRescuer() : nullptr;
	if (Other && Other != &Who && Other->GetMesh())
	{
		// Worked out from where the other body is, not from its bones: those may be written on a worker thread right now.
		R.bPartner = true;
		R.Partner = Other->GetMesh()->GetComponentLocation() + (R.bHelping ? Other->GetActorForwardVector() * 18. + FVector(0, 0, 76) : FVector(0, 0, 112));
	}
	return R;
}

void FRescueLayer::Step(const FRescueInput& In, const FCalyxPoseInput& Body, bool bGround, bool bSnap, float Dt)
{
	// A helper who strikes, dodges, swaps or walks off gets up at once. The server ends the rescue a moment later.
	const bool bBusy = Body.Action != ECalAction::None || Body.DodgeTime >= 0 || Body.SwapTime >= 0;
	const bool bDown = In.bDowned && bGround;
	const bool bHelp = In.bHelping && bGround && !bBusy && Body.Velocity.SizeSquared2D() < FMath::Square(60.);
	const float Want = bDown || bHelp ? 1.f : 0.f;
	if (Want == 0 && Leg.X < 0.003f && Arm.X < 0.003f && FMath::Abs(Back.X) < 0.003f && FMath::Abs(Turned.X) < 0.05f)
	{
		*this = FRescueLayer();
		return;
	}
	const bool bFresh = Leg.X < 0.02f && Arm.X < 0.02f;
	if (bFresh) bBow = Body.Held == ECalyxWeapon::Bow;
	const bool bOtherWeapon = bBow != (Body.Held == ECalyxWeapon::Bow);
	if (In.bPartner) Partner = In.Partner;

	// ---- how far into the pose: the knees give first, the back folds after them and sags a little past
	if (Want > 0 && (bFresh || bSnap)) { Part.X = bDown ? 1.f : 0.f; Part.V = 0; Age = In.DownAge; }
	const float LetGo = bBusy ? 18.f : 7.5f;
	Leg.Step(Want, Want > 0 ? 9.5f : LetGo, Dt);
	Back.Step(Want, Want > 0 ? 8.f : LetGo, Dt, bDown ? 0.68f : 1.f);
	Arm.Step(bOtherWeapon ? 0.f : Want, Want > 0 && !bOtherWeapon ? 8.5f : bBusy || bOtherWeapon ? 24.f : 9.f, Dt);
	if (Want > 0) Part.Step(bDown ? 1.f : 0.f, 8.f, Dt);
	const float Help = bDown && In.bPartner ? 0.45f + 0.55f * In.Revive : 0.f;
	Ease.Step(Help, 5.f, Dt);

	// ---- the helper turns to whoever needs it. Only the drawn body does, through the root bone, as it does in any turn
	float Aim = 0;
	if (bHelp && In.bPartner)
	{
		const FVector To = In.Partner - Body.MeshToWorld.GetLocation();
		if (To.SizeSquared2D() > FMath::Square(25.)) Aim = FRotator::NormalizeAxis((float)To.Rotation().Yaw - Body.ActorYaw);
	}
	Turned.X = FRotator::NormalizeAxis(Turned.X);
	Turned.Step(Turned.X + FRotator::NormalizeAxis(Aim - Turned.X), 8.f, Dt);

	if (bSnap)
	{
		Leg = Back = Arm = FEased();
		Leg.X = Back.X = Arm.X = Want;
		Ease.X = Help; Ease.V = 0;
		Turned.X = Aim; Turned.V = 0;
	}
	Legs = FMath::Clamp(Leg.X, 0.f, 1.f);
	Chest = FMath::Clamp(Back.X, 0.f, 1.15f);
	Arms = FMath::Clamp(Arm.X, 0.f, 1.f);
	Hurt = FMath::Clamp(Part.X, 0.f, 1.f);
	Relief = FMath::Clamp(Ease.X, 0.f, 1.f);
	Face = Turned.X;

	const float (&A)[FRescuePose::Num] = CalyxKneel::Keys[bBow ? 3 : 1], (&B)[FRescuePose::Num] = CalyxKneel::Keys[bBow ? 2 : 0];
	for (int32 C = 0; C < FRescuePose::Num; ++C) Pose.V[C] = FMath::Lerp(A[C], B[C], Hurt);

	// ---- life. Driven by the shared clock, so everybody sees the same breath and the same stroke
	Age += Dt;
	if (In.bDowned) Age = FMath::Abs(In.DownAge - Age) > 1 ? In.DownAge : Age + (In.DownAge - Age) * FMath::Min(1.f, 4 * Dt);
	const float Breath = FMath::Sin(Age * 2.6f);
	const float Tired = FMath::SmoothStep(3.f, 17.f, Age) * (1 - Relief);      // she sinks as the seconds run out
	const float Pain = FMath::Square(FMath::Sin(UE_PI * FMath::Clamp((FMath::Fmod(Age, 5.2f) - 3.4f) / 0.9f, 0.f, 1.f))) * (1 - Relief);
	Pose.V[FRescuePose::HipX] += Hurt * 1.1f * FMath::Sin(Age * 0.9f);
	Pose.V[FRescuePose::HipY] += Hurt * (0.8f * FMath::Sin(Age * 0.63f) - 1.5f * Tired);
	Pose.V[FRescuePose::Lean] += Hurt * (Breath * (1.7f + 0.8f * Tired) - 5.f * Tired - 3.5f * Pain + 15.f * Relief) + (1 - Hurt) * Breath * 0.5f;
	Pose.V[FRescuePose::Tilt] += Hurt * (1.5f * FMath::Sin(Age * 0.9f) + (bBow ? -2.f : 2.f) * Pain) * (1 - 0.6f * Relief);
	Pose.V[FRescuePose::HeadPitch] += Hurt * (Breath * 1.2f - 7.f * Tired - 5.f * Pain + 30.f * Relief);

	if (In.bHelping)
	{
		Push = FMath::Square(FMath::Sin(UE_PI * 4 * In.Revive)); // four strokes in the three seconds
		Done = FMath::SmoothStep(0.86f, 1.f, In.Revive);
	}
	const float Work = 1 - Hurt;
	Pose.V[FRescuePose::Lean] += Work * ((bBow ? 3.f : 6.f) * Done - 2.5f * Push);
	Pose.V[FRescuePose::HeadPitch] -= Work * 1.5f * Push;
}
