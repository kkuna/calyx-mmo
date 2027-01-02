#include "CalyxAnim.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "AnimationRuntime.h"
#include "HAL/IConsoleManager.h"
#include "SeekerAppearanceComponent.h"
#include "SeekerImplementsComponent.h"
#include "TwoBoneIK.h"
#include "UObject/ConstructorHelpers.h"

#include "AnimMarkers.inl"

static TAutoConsoleVariable<int32> CVarFootLock(TEXT("calyx.FootLock"), 1, TEXT("Hold planted feet still in the world."));
static TAutoConsoleVariable<int32> CVarTorso(TEXT("calyx.Torso"), 1, TEXT("Lean into acceleration and lead turns with the chest."));
static TAutoConsoleVariable<int32> CVarGrip(TEXT("calyx.Grip"), 1, TEXT("Close the fingers around the weapon."));

static TAutoConsoleVariable<int32> CVarHeading(TEXT("calyx.Heading"), 1, TEXT("Ease the visible body into turns. The capsule is never changed."));
static TAutoConsoleVariable<int32> CVarWalk(TEXT("calyx.Walk"), 1, TEXT("Use the walk clips at a steady low speed."));

static TAutoConsoleVariable<int32> CVarMotion(TEXT("calyx.Motion"), 1, TEXT("Play the captured movement clips if they are installed. 0 is the older movement."));
static TAutoConsoleVariable<int32> CVarKits(TEXT("calyx.Kits"), 1, TEXT("Fight with the recorded clips if they are installed. 0 is the drawn poses."));
static TAutoConsoleVariable<int32> CVarRescue(TEXT("calyx.Rescue"), 1, TEXT("Kneel when downed and when helping a downed friend."));

static constexpr float DodgeSeconds = 0.43f, DodgeLand = 0.28f; // the leading foot comes down at DodgeLand


void FSpring::Step(float Target, float W, float Dt, float Damping)
{
	const float F = 1 + 2 * Dt * W * Damping, H = Dt * W * W, D = 1 / (F + Dt * H);
	const float N = (F * X + Dt * V + Dt * H * Target) * D;
	V = (V + H * (Target - X)) * D;
	X = N;
}

UCalyxAnimInstance::UCalyxAnimInstance()
{
	static const TCHAR* Dirs[8] = { TEXT("Fwd"), TEXT("Fwd_Right"), TEXT("Right"), TEXT("Bwd_Right"), TEXT("Bwd"), TEXT("Bwd_Left"), TEXT("Left"), TEXT("Fwd_Left") };
	for (const TCHAR* Set : { TEXT("Unarmed"), TEXT("Rifle") })
		for (const TCHAR* D : Dirs)
		{
			ConstructorHelpers::FObjectFinder<UAnimSequence> F(*FString::Printf(TEXT("/Game/Characters/Mannequins/Anims/%s/Jog/MF_%s_Jog_%s"), Set, Set, D));
			Jog.Add(F.Object);
			ConstructorHelpers::FObjectFinder<UAnimSequence> W(*FString::Printf(TEXT("/Game/Characters/Mannequins/Anims/%s/Walk/MF_%s_Walk_%s"), Set, Set, D));
			Walk.Add(W.Object);
		}
	ConstructorHelpers::FObjectFinder<UAnimSequence> I(TEXT("/Game/Characters/Mannequins/Anims/Unarmed/MM_Idle"));
	ConstructorHelpers::FObjectFinder<UAnimSequence> A(TEXT("/Game/Characters/Mannequins/Anims/Rifle/MF_Rifle_Idle_ADS"));
	Idle = I.Object;
	IdleArmed = A.Object;
}

void FCalyxAnimProxy::PreUpdate(UAnimInstance* Instance, float Dt)
{
	FAnimInstanceProxy::PreUpdate(Instance, Dt);
	const UCalyxAnimInstance* I = CastChecked<UCalyxAnimInstance>(Instance);
	if (Jog.Num() == 0)
	{
		for (UAnimSequence* S : I->Jog) Jog.Add(S);
		for (UAnimSequence* S : I->Walk) Walk.Add(S);
		Idle = I->Idle;
		IdleArmed = I->IdleArmed;
		const AActor* Owner = Instance->GetOwningActor();
		if (Owner && !Owner->IsNetMode(NM_DedicatedServer)) WalkMarks = CalyxFooting::WalkMarkers(Walk); // nobody sees a server's pose
	}
	if (const ACalyxCharacter* C = Cast<ACalyxCharacter>(Instance->GetOwningActor()))
	{
		In = C->PoseInput;
		const UCalyxMotionSet* Set = CVarMotion.GetValueOnGameThread() != 0 ? UCalyxMotionSet::Get() : nullptr;
		if (Set != Motion) { Motion = Set; Player.Reset(); Trail = FVector::ZeroVector; }
		const bool bKits = CVarKits.GetValueOnGameThread() != 0;
		Kits[0] = bKits ? UCalyxKit::Get(ECalyxWeapon::Spear) : nullptr;
		Kits[1] = bKits ? UCalyxKit::Get(ECalyxWeapon::Bow) : nullptr;
		Kits[2] = bKits ? UCalyxKit::Get(Role.Weapon()) : nullptr;
		Seed = C->GetUniqueID();
		bSeeker = true;
		Build = C->Outfit ? C->Outfit->Build() : 1;
		// The mesh may be posed before or after the character ticks. Read these together so they always describe the same moment.
		In.MeshToWorld = Instance->GetSkelMeshComponent()->GetComponentTransform();
		In.Velocity = C->GetVelocity();
		In.ActorYaw = C->GetActorRotation().Yaw;
		if (C->IsLocallyControlled())
		{
			// The character gathers this after the pose has run, which would show every key press a frame late.
			const FVector Push = C->GetCharacterMovement()->GetCurrentAcceleration();
			In.bWish = Push.SizeSquared2D() > 1.;
			if (In.bWish) In.WishYaw = Push.Rotation().Yaw;
		}
		Aid = CVarRescue.GetValueOnGameThread() != 0 ? FRescueInput::Gather(*C) : FRescueInput();
		// Keys still held must not start the legs of somebody who kneels.
		if (Aid.bDowned) { In.bWish = In.bSprinting = false; In.DodgeTime = -1; }
		else if (Aid.bHelping && In.Velocity.SizeSquared2D() < FMath::Square(60.)) In.bWish = In.bSprinting = false;
		bAir = C->GetCharacterMovement()->IsFalling();
		// The pose left word of where each foot is going. A foot that is planted keeps what was found under it.
		GroundNear = bAir ? 0.f : CalyxFooting::Nearness(*C);
		const double Down = FMath::Lerp(36., 58., FMath::Clamp(In.Velocity.Size2D() / 150., 0., 1.)); // someone standing at an edge does not stretch for the ground below
		for (FFootLock& F : Feet)
		{
			if (GroundNear <= 0 || !F.bProbe) { F.Under = FFootGround(); F.bSettled = false; continue; }
			if (F.bLocked && F.bSettled) continue;
			F.Under = CalyxFooting::Find(*C, F.Probe, F.Reach, In.MeshToWorld.GetLocation().Z, Down);
			F.bSettled = F.bLocked;
		}
	}
	Step = FMath::Min(Step + Dt, 0.1f);
}

void FCalyxAnimProxy::PostUpdate(UAnimInstance* Instance) const
{
	FAnimInstanceProxy::PostUpdate(Instance);
	if (ACalyxCharacter* C = Cast<ACalyxCharacter>(Instance->GetOwningActor())) C->PoseReport = Report;
}

/** Maps the shared stride phase to a time in one clip, using that clip's own left and right mid-stance times. */
static float ClipFraction(const FClipMarkers& M, float Phase, int32 Cycle)
{
	const int32 C = Cycle % M.Cycles;
	const bool bSecondHalf = Phase >= 0.5f;
	const float A = bSecondHalf ? 0.f : M.L[C];
	auto After = [](const float* T, int32 N, float X) { float Best = 9; for (int32 I = 0; I < N; ++I) { float D = T[I] - X; if (D <= 0.001f) D += 1; Best = FMath::Min(Best, D); } return X + Best; };
	const float R = After(M.R, M.Cycles, M.L[C]);
	if (!bSecondHalf) return FMath::Frac(FMath::Lerp(A, R, Phase * 2));
	return FMath::Frac(FMath::Lerp(R, After(M.L, M.Cycles, R), Phase * 2 - 1));
}

void FCalyxAnimProxy::UpdateDodge(float Dt)
{
	const float T = In.DodgeTime < DodgeSeconds ? In.DodgeTime : -1.f;
	const bool bNew = T >= 0 && (LastDodge < 0 || T < LastDodge);
	LastDodge = T;
	// The burst may reach this character a few frames after the dodge begins, so let real motion correct the first guess.
	if (bNew || (T >= 0 && T < 0.12f))
	{
		if (In.Velocity.Size2D() > 250.f) DodgeDir = In.Velocity.GetSafeNormal2D();
		else if (bNew) DodgeDir = FRotator(0, In.bWish ? In.WishYaw : In.ActorYaw, 0).Vector();
	}
	// Sideways, the near foot reaches. Forwards or back, use whichever foot is due to land next.
	const FVector D = In.MeshToWorld.InverseTransformVectorNoScale(DodgeDir);
	if (FMath::Abs(D.X) > 0.35) { if (T >= 0 && T < 0.06f) LeadFoot = D.X > 0 ? 0 : 1; }
	else if (bNew && Motion) LeadFoot = ((SeenSpeed[0] - SeenSpeed[1]) | D) > 0 ? 0 : 1; // the one that swings
	else if (bNew) LeadFoot = FMath::Frac(Phase + 0.1f) >= 0.5f ? 0 : 1;
	// Springs, not curves, so a dodge that is cancelled or repeated never snaps. Lean in, then sit back against the landing.
	const float Tip = T < 0 ? 0.f : T < 0.2f ? 1.5f : T < 0.38f ? -0.6f : 0.f;
	DodgeX.Step(DodgeDir.X * Tip, 20.f, Dt);
	DodgeY.Step(DodgeDir.Y * Tip, 20.f, Dt);
	DodgeLeg.Step(T >= 0 && T < 0.22f ? 1.f : 0.f, 26.f, Dt);
	Crouch.Step(T >= 0 && T < 0.27f ? 1.f : 0.f, 22.f, Dt, 0.85f);
}

/**
 * The capsule starts, stops and reverses its 760 degrees a second within one frame. A body cannot, and every bone jerks with it.
 * So the visible body follows on a spring and the root bone makes up the difference. Everything in between works in the eased frame.
 */
void FCalyxAnimProxy::UpdateHeading(float Dt)
{
	// Two reversals within a third of a second are a shuffle, not two about-turns: the body then keeps nearer the middle and the feet do the work.
	SinceFlip += Dt;
	if (In.bWish)
	{
		const bool bFlip = FMath::Cos(FMath::DegreesToRadians(In.WishYaw - FlipYaw)) < -0.3f;
		if (bFlip) { bShuffle = SinceFlip < 0.32f; SinceFlip = 0; }
		if (bFlip || SinceFlip > 0.32f) FlipYaw = In.WishYaw;
	}
	if (SinceFlip > 0.32f) bShuffle = false;
	Restless.Step(bShuffle ? 1.f : 0.f, 14.f, Dt);
	// Aim and blows go exactly where the capsule points.
	Steady.Step(FMath::Max(In.Aim, Fighting), 14.f, Dt);
	if (bFirst || CVarHeading.GetValueOnAnyThread() == 0 || FVector::DistSquared2D(In.MeshToWorld.GetLocation(), LastBody) > FMath::Square(150.))
	{
		Heading.X = In.ActorYaw;
		Heading.V = 0;
		return;
	}
	Heading.X = FRotator::NormalizeAxis(Heading.X);
	Heading.Step(Heading.X + FRotator::NormalizeAxis(In.ActorYaw - Heading.X), FMath::Lerp(40.f, 22.f, FMath::Clamp(Restless.X, 0.f, 1.f)), Dt);
}

/** Chooses between walk and jog from velocity alone, so other players need no extra data. */
void FCalyxAnimProxy::UpdateGait(float Dt)
{
	const float Speed = In.Velocity.Size2D();
	// Every jog start, stop and reversal passes through walking speed. Only a speed that settles there is a walk.
	// Remote velocity arrives in steps, so it has to stay settled for longer than the gap between two updates.
	const bool bSteady = Dt > 1e-4f && (In.Velocity - LastVelocity).Size2D() < 1600.f * Dt;
	SlowTime = bSteady && Speed > 40.f && Speed < 280.f ? SlowTime + Dt : 0.f;
	if (Speed > 330.f || In.bSprinting || In.DodgeTime >= 0 || !WalkMarks || CVarWalk.GetValueOnAnyThread() == 0) bWalk = false;
	else if (SlowTime > 0.08f) bWalk = true;
	GaitEase.Step(bWalk ? 1.f : 0.f, bWalk ? 19.f : 28.f, Dt);
	if (!bWalk && GaitEase.X < 0.004f) GaitEase = FSpring();
	Gait = FMath::Clamp(GaitEase.X, 0.f, 1.f);
}

/** What the ground does to the whole body: the climb along the path, and single frames that lift the capsule onto a step. */
void FCalyxAnimProxy::UpdateTerrain(float Dt)
{
	const FVector Body = In.MeshToWorld.GetLocation();
	bMoved = bFirst || FVector::DistSquared2D(Body, LastBody) > FMath::Square(150.);
	if (bMoved) { Hips = HillX = HillY = FSpring(); }
	FVector2D Climb = FVector2D::ZeroVector;
	if (!bMoved && !bAir && !bWasAir && Dt > 1e-4f)
	{
		const double Dz = Body.Z - LastBody.Z, Run = FMath::Max(FVector::Dist2D(Body, LastBody), In.Velocity.Size2D() * Dt), Slope = Run * 0.75 + 0.5;
		Hips.X -= (float)(Dz - FMath::Clamp(Dz, -Slope, Slope)); // steeper than any slope: a step. The hips stay and then follow
		if (In.Velocity.Size2D() > 60.) Climb = FVector2D(In.Velocity.GetSafeNormal2D()) * FMath::Clamp(Dz / Run, -10., 10.);
	}
	HillX.Step((float)Climb.X, 6.f, Dt);
	HillY.Step((float)Climb.Y, 6.f, Dt);
}

/** Height of one foot above the body's level. Exactly 0 on level ground. */
void FCalyxAnimProxy::UpdateRise(FFootLock& F, const FVector2D& XY, float Contact, float Dt)
{
	const double BodyZ = In.MeshToWorld.GetLocation().Z;
	double Want = 0;
	const bool bGround = !bAir && F.Under.bHit;
	if (bGround)
	{
		Want = FMath::Clamp(F.Under.Height(XY) + (F.bLocked ? 0.f : F.Under.Ahead) - BodyZ, -58., 50.);
		Want *= FMath::SmoothStep(0.5, 1.5, FMath::Abs(Want)) * GroundNear; // the capsule floats a few millimetres up and down by itself
	}
	const double Top = BodyZ + Want, Moved = FVector2D::Distance(XY, F.LastXY);
	if (bMoved) F.Ease = F.GradeX = F.GradeY = FSpring();
	else if (bAir != bWasAir) F.Ease.X = F.Rise - (float)Want; // in the air the foot goes with the body, on the ground it stays in the world
	else if (!bAir)
	{
		const double Jump = Top - F.LastTop, Slope = Moved * 0.75 + 0.5;
		F.Ease.X -= (float)(Jump - FMath::Clamp(Jump, -Slope, Slope));
	}
	F.Ease.Step(0, 40.f, Dt);
	F.Rise = FMath::Clamp((float)Want + F.Ease.X, -58.f, 50.f);
	const FVector2D Grade = bGround ? F.Under.Grade.GetClampedToMaxSize(0.6) * (GroundNear * Contact) : FVector2D::ZeroVector;
	F.GradeX.Step((float)Grade.X, 30.f, Dt);
	F.GradeY.Step((float)Grade.Y, 30.f, Dt);

	// Where to look before the next pose: under the foot, and a stride fraction ahead while it swings.
	const FVector2D Speed = bMoved || Dt < 1e-4f ? FVector2D::ZeroVector : (XY - F.LastXY) / Dt;
	F.Pace = (float)Speed.Size();
	F.Probe = XY + (Speed * Dt).GetClampedToMaxSize(30.);
	F.Reach = Speed.SizeSquared() > FMath::Square(120.) ? (Speed * 0.1).GetClampedToMaxSize(52.) : FVector2D::ZeroVector;
	F.bProbe = true;
	F.LastTop = Top;
	F.LastXY = XY;
}

void FCalyxAnimProxy::SampleLocomotion(FPoseContext& Output)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const float Dt = Step;
	Clock += Dt;
	const float Speed = In.Velocity.Size2D();
	UpdateDodge(Dt);
	for (int32 W = 0; W < 2; ++W) Fight[W].Step(In, W == 1, Dt, Kits[W] && Kits[W]->IsNatural() ? Kits[W] : nullptr);
	Fighting = FMath::Max3(Fight[0].Weight, Fight[1].Weight, Role.Weight);
	UpdateGait(Dt);
	UpdateTerrain(Dt);
	if (Motion) return SampleMotion(Output);
	const float Dodging = FMath::Clamp(DodgeLeg.X, 0.f, 1.f);
	const bool bSprint = In.bSprinting && In.DodgeTime < 0 && FMath::Max(In.Aim, Fighting) < 0.5f;
	Sprint.Step(bSprint ? FMath::Max(FMath::Clamp((Speed - 560.f) / 150.f, 0.f, 1.f), In.bWish ? 0.3f : 0.f) : 0.f, 9.f, Dt);

	// Which way the body travels relative to where it faces, spread over the two nearest of eight clips.
	float Want[8] = {};
	if (Speed > 15.f)
	{
		// A free-running body turns to face its path. Until it has, blending in the backward clips only scrambles the feet.
		const float Limit = FMath::Lerp(50.f, 180.f, FMath::Max(FMath::SmoothStep(0.3f, 0.7f, FMath::Max(In.Aim, Fighting)), In.bWish ? Dodging : 1.f));
		const float A = FRotator::ClampAxis(FMath::Clamp(FRotator::NormalizeAxis(In.Velocity.Rotation().Yaw - In.ActorYaw), -Limit, Limit)) / 45.f;
		const int32 Lo = FMath::FloorToInt(A) % 8;
		Want[(Lo + 1) % 8] = A - FMath::FloorToFloat(A);
		Want[Lo] = 1 - Want[(Lo + 1) % 8];
	}
	else FMemory::Memcpy(Want, DirWeight, sizeof(Want));
	float Sum = 0;
	if (bFirst) for (int32 I = 0; I < 8; ++I) DirEase[I].X = DirWeight[I];
	for (int32 I = 0; I < 8; ++I)
	{
		FSpring& E = DirEase[I];
		E.Step(Want[I], 26.f, Dt);
		if (E.X < 0) { E.X = 0; E.V = FMath::Max(E.V, 0.f); }
		DirWeight[I] = E.X;
		Sum += E.X;
	}
	Sum = FMath::Max(Sum, 0.01f);
	// How much of each clip set and direction is walk. A walk clip that could not be measured leaves its direction to the jog.
	auto Walking = [this](int32 Set, int32 I) { return Gait > 0 && WalkMarks && WalkMarks[Set * 8 + I].Cycles > 0 && Walk.IsValidIndex(Set * 8 + I) && Walk[Set * 8 + I] ? Gait : 0.f; };
	float Stride = 0, Usual = 0; // the speed these clips were made for
	StrideDir = FVector::ZeroVector;
	for (int32 I = 0; I < 8; ++I)
	{
		DirWeight[I] /= Sum;
		for (int32 Set = 0; Set < 2; ++Set)
		{
			const float W = DirWeight[I] * (Set ? In.Aim : 1 - In.Aim), G = Walking(Set, I);
			Stride += W * FMath::Lerp((Set ? RifleMarkers : UnarmedMarkers)[I].Stride, G > 0 ? WalkMarks[Set * 8 + I].Stride : 0.f, G);
			Usual += W * FMath::Lerp(550.f, G > 0 ? WalkMarks[Set * 8 + I].Speed : 0.f, G);
		}
		const float A = I * UE_PI / 4;
		StrideDir += FVector(-FMath::Sin(A), FMath::Cos(A), 0) * DirWeight[I];
	}

	// Speed changes both step length and step rate. 735 cm/s comes out at 1.12 times the jog stride and 1.9 strides a second.
	// Hills shorten the step.
	const float Steep = FMath::Clamp(FMath::Sqrt(HillX.X * HillX.X + HillY.X * HillY.X) - 0.06f, 0.f, 0.7f);
	StrideScale = FMath::Clamp(FMath::Pow(FMath::Max(Speed, 1.f) / FMath::Max(Usual, 60.f), 0.4f), 0.5f, 1.2f) * (1 - 0.3f * Steep);
	const float WantMove = FMath::Max3(FMath::Clamp(Speed / FMath::Lerp(220.f, 110.f, Gait), 0.f, 1.f), In.bWish ? 0.75f : 0.f, Dodging);
	MoveEase.Step(WantMove, WantMove > MoveWeight ? 28.f : 18.f, Dt);
	MoveWeight = FMath::Clamp(MoveEase.X, 0.f, 1.f);
	float Cadence = FMath::Max(Speed / (FMath::Max(Stride, 100.f) * StrideScale), In.bWish ? FMath::Lerp(1.15f, 0.7f, Gait) : 0.f);

	// A reversal is one planted foot: bring the next foot down at once, then hold it there while the body swings over it.
	const bool bAgainst = In.bWish && Speed > 60.f && (In.Velocity.GetSafeNormal2D() | FRotator(0, In.WishYaw, 0).Vector()) < -0.3f;
	PivotTime = bAir || In.DodgeTime >= 0 ? 0.f : bAgainst ? 0.14f : FMath::Max(PivotTime - Dt, 0.f);
	if (PivotTime > 0) Cadence = Feet[0].bLocked || Feet[1].bLocked ? 0.6f : 2.8f;
	if (bAir) Cadence *= 0.35f;
	Pace.Step(Cadence, 25.f, Dt); // legs speed up and slow down, they do not change rate between two frames
	Cadence = FMath::Max(Pace.X, 0.f);
	if (LastDodge >= 0 && LastDodge < DodgeLand)
	{
		// Arrive at the landing with the leading foot about to take weight, so the run continues from there.
		const float ToGo = FMath::Frac((LeadFoot ? 0.4f : 0.9f) - Phase + 0.5f) - 0.5f;
		Phase += ToGo * FMath::Min(1.f, Dt / FMath::Max(DodgeLand - LastDodge, 0.001f));
	}
	else Phase += Cadence * Dt;
	Phase = FMath::Fmod(Phase + 12.f, 12.f); // 12 strides is a whole number of loops for every clip
	const float Frac = FMath::Frac(Phase);
	const int32 Cycle = FMath::FloorToInt(Phase);

	// Sum rotations on the reference pose's side of the sphere. Pairwise shortest-path blending depends on the order of the clips,
	// and a bone that flips side between two frames throws both feet across the ground.
	struct FSum { FQuat Q; FVector T, S; };
	TArray<FSum, TInlineAllocator<160>> Mix;
	Mix.Init({ FQuat(0, 0, 0, 0), FVector::ZeroVector, FVector::ZeroVector }, Output.Pose.GetNumBones());
	float Total = 0;
	auto Add = [&](const UAnimSequence* Clip, double Time, float W)
	{
		if (!Clip || W < 0.004f) return;
		FPoseContext One(Output);
		FAnimationPoseData Data(One);
		Clip->GetAnimationPose(Data, FAnimExtractContext(Time, false, {}, true));
		Total += W;
		for (const FCompactPoseBoneIndex B : One.Pose.ForEachBoneIndex())
		{
			const FTransform& Src = One.Pose[B];
			FSum& M = Mix[B.GetInt()];
			const FQuat Q = Src.GetRotation();
			M.Q += Q * ((Q | Bones.GetRefPoseTransform(B).GetRotation()) < 0 ? -W : W);
			M.T += Src.GetTranslation() * W;
			M.S += Src.GetScale3D() * W;
		}
		if (Total == W) Output.Curve.CopyFrom(One.Curve);
		else Output.Curve.LerpTo(One.Curve, W / Total);
	};
	Output.ResetToRefPose();
	for (int32 Set = 0; Set < 2; ++Set)
	{
		const float SetW = Set ? In.Aim : 1 - In.Aim;
		const UAnimSequence* Still = Set ? IdleArmed : Idle;
		if (Still) Add(Still, FMath::Fmod(Clock, (double)Still->GetPlayLength()), SetW * (1 - MoveWeight));
		for (int32 I = 0; I < 8; ++I)
		{
			const float W = SetW * MoveWeight * DirWeight[I], G = Walking(Set, I);
			if (const UAnimSequence* Clip = Jog.IsValidIndex(Set * 8 + I) ? Jog[Set * 8 + I] : nullptr)
				Add(Clip, ClipFraction((Set ? RifleMarkers : UnarmedMarkers)[I], Frac, Cycle) * Clip->GetPlayLength(), W * (1 - G));
			if (G > 0) Add(Walk[Set * 8 + I], ClipFraction(WalkMarks[Set * 8 + I], Frac, Cycle) * Walk[Set * 8 + I]->GetPlayLength(), W * G);
		}
	}
	if (Total > 0)
		for (const FCompactPoseBoneIndex B : Output.Pose.ForEachBoneIndex())
		{
			const FSum& M = Mix[B.GetInt()];
			Output.Pose[B] = FTransform(M.Q.GetNormalized(), M.T / Total, M.S / Total);
		}
	Output.Pose[FCompactPoseBoneIndex(0)] = Bones.GetRefPoseTransform(FCompactPoseBoneIndex(0)); // movement belongs to the capsule
	Output.Pose.NormalizeRotations();
	Report.Phase = Frac;
	Report.MoveWeight = MoveWeight;
}

/** The same with captured clips: one at a time, chosen by CalyxMotion, already leaning, turning and swinging its arms by itself. */
void FCalyxAnimProxy::SampleMotion(FPoseContext& Output)
{
	const float Dt = Step, Speed = In.Velocity.Size2D(), Raised = FMath::Max(In.Aim, Fighting);
	const float Dodging = FMath::Clamp(DodgeLeg.X, 0.f, 1.f);
	const bool bSprint = In.bSprinting && In.DodgeTime < 0 && Raised < 0.5f;
	Sprint.Step(bSprint ? FMath::Clamp((Speed - 560.f) / 150.f, 0.f, 1.f) : 0.f, 9.f, Dt);
	auto Flat = [this](const FVector& World) { const FVector V = In.MeshToWorld.InverseTransformVectorNoScale(FVector(World.X, World.Y, 0)); return FVector2f((float)V.X, (float)V.Y); };

	FCalMotionAsk Ask;
	Ask.Dt = Dt;
	Ask.Speed = Flat(In.Velocity);
	Ask.bWish = In.bWish;
	if (In.bWish)
	{
		// Busy hands slow the feet, and only the speed itself tells that for everybody. A speed that holds is the one that is wanted.
		const bool bSteady = Speed > 60.f && Dt > 1e-4f && (In.Velocity - LastVelocity).Size2D() < 900.f * Dt;
		Ask.Want = Flat(FRotator(0, In.WishYaw, 0).Vector() * (bSteady ? Speed : bSprint ? 735.f : 550.f));
	}
	else if (bMoved || Speed > 25.f && Dt > 1e-4f && In.Velocity.Size2D() > LastVelocity.Size2D() - 300.f * Dt) Ask.Want = Ask.Speed; // pushed by something else
	Ask.TurnTo = In.bWish && Raised < 0.5f ? FRotator::NormalizeAxis(In.WishYaw - In.ActorYaw) : 0.f;
	// Near half a turn, go by the side the capsule is already turning to.
	if (const float Gone = FRotator::NormalizeAxis(CapsuleYaw - LastYaw); FMath::Abs(Ask.TurnTo) > 110.f && !bFirst && FMath::Abs(Gone) > 0.5f && Gone * Ask.TurnTo < 0) Ask.TurnTo += FMath::Sign(Gone) * 360.f;
	Ask.BodyYaw = In.ActorYaw;
	Ask.bUp = Raised > 0.5f;
	Ask.bAir = bAir;
	Ask.bJump = In.Velocity.Z > 150.;
	if (bAir) FallSpeed = (float)FMath::Max(-In.Velocity.Z, 0.);
	Ask.FallSpeed = FallSpeed;
	Ask.bHold = LastDodge >= 0 && LastDodge < 0.24f;
	Ask.bFresh = (LastDodge >= 0 && LastDodge < DodgeSeconds) || bWasAir != bAir;
	for (int32 S = 0; S < 2; ++S) { Ask.Foot[S] = SeenBall[S]; Ask.FootSpeed[S] = SeenSpeed[S] + FVector(Ask.Speed.X, Ask.Speed.Y, 0); }
	Ask.Seed = Seed;
	Player.Step(*Motion, Ask);
	Player.Sample(*Motion, Output, Dt);

	if (Speed > 15.f) StrideDir = FVector(Ask.Speed.X / Speed, Ask.Speed.Y / Speed, 0);
	StrideScale = Player.Stride;
	MoveEase.Step(FMath::Max(FMath::Clamp(Speed / 110.f, 0.f, 1.f), Dodging), 28.f, Dt);
	MoveWeight = FMath::Clamp(MoveEase.X, 0.f, 1.f);
	PivotTime = 0;
	// The capsule is at full speed or at rest within a seventh of a second. The body may fall a hand's breadth behind it, or run on a little.
	const FVector2f Ahead = FVector2f(Player.Travel) - Ask.Speed;
	const bool bFree = !bMoved && !bAir && Dodging < 0.05f && LastDodge < 0;
	if (bFree) Trail += In.MeshToWorld.TransformVectorNoScale(FVector(Ahead.X, Ahead.Y, 0)) * Dt;
	Trail *= FMath::Exp(-(bFree ? 7.f : 16.f) * Dt);
	Trail = Trail.GetClampedToMaxSize2D(14.) * (bMoved ? 0.f : 1.f);
	Output.Pose.NormalizeRotations();
	Report.MoveWeight = MoveWeight;
	Report.Clip = Player.Clip;
	Report.ClipTime = Player.Time;
	Report.ClipPace = Player.Pace;
	Report.Warp = Player.Warp;
}

/** Local pose plus its component-space copy, kept in step while bones are edited. */
struct FRig
{
	FCompactPose& Pose;
	TArray<FTransform, TInlineAllocator<160>> CS;
	FRig(FCompactPose& P) : Pose(P) { CS.SetNum(P.GetNumBones()); Solve(); }
	/** Parents always come before children, so nothing before From can have moved. */
	void Solve(int32 From = 0)
	{
		for (int32 N = From; N < CS.Num(); ++N)
		{
			const FCompactPoseBoneIndex I(N), P = Pose.GetParentBoneIndex(I);
			CS[N] = P.IsValid() ? Pose[I] * CS[P.GetInt()] : Pose[I];
		}
	}
	FCompactPoseBoneIndex Find(FName Name) const
	{
		const FBoneContainer& B = Pose.GetBoneContainer();
		const int32 M = B.GetPoseBoneIndexForBoneName(Name);
		return M == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : B.MakeCompactPoseIndex(FMeshPoseBoneIndex(M));
	}
	const FTransform& At(FCompactPoseBoneIndex I) const { return CS[I.GetInt()]; }
	void Set(FCompactPoseBoneIndex I, const FTransform& T)
	{
		const FCompactPoseBoneIndex P = Pose.GetParentBoneIndex(I);
		Pose[I] = P.IsValid() ? T.GetRelativeTransform(CS[P.GetInt()]) : T;
		Pose[I].NormalizeRotation();
		CS[I.GetInt()] = T;
	}
	void Turn(FCompactPoseBoneIndex I, const FQuat& Q)
	{
		if (!I.IsValid()) return;
		FTransform T = At(I);
		T.SetRotation(Q * T.GetRotation());
		Set(I, T);
		Solve(I.GetInt() + 1);
	}
	void Limb(FCompactPoseBoneIndex A, FCompactPoseBoneIndex B, FCompactPoseBoneIndex C, const FVector& Hint, const FVector& Goal, const FQuat* EndRot)
	{
		FTransform TA = At(A), TB = At(B), TC = At(C);
		const FQuat Keep = TC.GetRotation();
		AnimationCore::SolveTwoBoneIK(TA, TB, TC, Hint, Goal, false, 1.0, 1.0);
		TC.SetRotation(EndRot ? *EndRot : Keep);
		Set(A, TA); Set(B, TB); Set(C, TC);
		Solve(A.GetInt() + 1);
	}
};

static const FVector Up(0, 0, 1), Fwd(0, 1, 0), Left(1, 0, 0); // mesh space
static FQuat Yaw(float Deg) { return FQuat(Up, FMath::DegreesToRadians(Deg)); }
static FQuat Pitch(float Deg) { return FQuat(Left, FMath::DegreesToRadians(Deg)); }
/** Tips something upright towards a horizontal direction, by that many degrees per unit of length. */
static FQuat Tilt(const FVector& To, float DegPerUnit)
{
	const float N = To.Size();
	return N > 0.01f ? FQuat((Up ^ To) / N, FMath::DegreesToRadians(N * DegPerUnit)) : FQuat::Identity;
}

/** A bone's place in the reference pose, mesh space. */
static FTransform RefMesh(const FCompactPose& Pose, FCompactPoseBoneIndex I)
{
	FTransform T = FTransform::Identity;
	for (; I.IsValid(); I = Pose.GetParentBoneIndex(I)) T = T * Pose.GetRefPose(I);
	return T;
}
/** How far a rotation turns about an axis, in radians from -pi to pi. */
static double TwistAbout(const FQuat& Q, const FVector& Axis)
{
	return FMath::UnwindRadians(2 * FMath::Atan2(FVector(Q.X, Q.Y, Q.Z) | Axis, Q.W));
}

/**
 * Recorded fighting, laid over the walk, jog or idle before the feet and hands are fitted. Standing, all of the body comes from the clip.
 * On the move the legs keep running and the back turns the chest to where the clip has it.
 */
void FCalyxAnimProxy::SampleKit(FPoseContext& Output)
{
	const float Dt = Step;
	struct { ECalAction Doing; float Phase, Blow, Weight; } F;
	auto Much = [this](int32 I) { return I == 2 ? FMath::Min(Role.Weight, 1.f) : Fight[I].Weight; };
	int32 K = FRoleLayer::Draws(In.Held) ? 2 : In.Held == ECalyxWeapon::Bow ? 1 : 0;
	for (int32 I = 0; I < 3 && Much(K) <= 0; ++I) if (Much(I) > 0) K = I; // one on its way to her back may still be lowered
	if (K == 2) F = { Role.Doing(), Role.Doing() != ECalAction::None ? Role.Phase() : 0.f, Role.Blow, Much(2) };
	else F = { Fight[K].Doing(), Fight[K].Phase(), Fight[K].Blow, Fight[K].Weight };
	const UCalyxKit* Set = Kits[K];
	Kit = FCalKitPose();
	Blow.Clip = nullptr;
	bLifted[0] = bLifted[1] = false;
	if (Kits[0] && Kits[0]->IsNatural()) SampleBlow(Output, *Kits[0]);
	if (Set && Set->IsNatural()) Set = nullptr;
	const bool bStart = K != KitOf || Set != KitSet || KitShare.X <= 0;
	if (!Set || F.Weight < 0.001f || K != KitOf || Set != KitSet) { KitPlayer.Reset(); KitShare = FSpring(); KitOf = K; KitSet = Set; }
	if (!Set || F.Weight < 0.001f) return;

	// What she does, as a second of a clip.
	const float Draw = FMath::Clamp(In.Draw, 0.f, 1.f), At = F.Phase;
	const bool bBlow = F.Doing != ECalAction::None && F.Blow > 0.5f;
	const FCalKitMove* Move = bBlow ? Set->Find(F.Doing, K == 2 && Role.Back()) : nullptr;
	const bool bShaft = Set->Shafts.Num() > 0, bLoad = !bShaft && (!Move || (Move->bLoads && At < 1));
	const int32 Tenth = FMath::Min(FMath::FloorToInt(Draw * 10), 9);
	int32 Clip = Set->Load;
	float Time = (float)FMath::Lerp(Set->LoadAt[Tenth], Set->LoadAt[Tenth + 1], Draw * 10 - Tenth);
	if (bShaft && !Move)
	{
		// Between blows she has her own stance. What is left of the last one fades on its last picture.
		if (bStart || KitShare.X < 0.01f) { KitPlayer.Reset(); KitShare = FSpring(); return; }
		Clip = KitClip;
		Time = KitTime;
	}
	else if (!bLoad)
	{
		Clip = Move->Clip;
		int32 N = 0;
		while (N < Move->Keys.Num() - 2 && At > Move->Keys[N + 1].X) ++N;
		const FVector2D A = Move->Keys[N], B = Move->Keys[N + 1];
		Time = (float)FMath::Lerp(A.Y, B.Y, FMath::Clamp((At - A.X) / FMath::Max(B.X - A.X, 1e-3), 0., 1.));
	}
	KitClip = Clip;
	KitTime = Time;
	const bool bPlays = Move || (!bBlow && !bShaft);
	KitShare.Step(bPlays ? 1.f : 0.f, 30.f, Dt);
	if (bStart) { KitShare.X = !bPlays || (bShaft && F.Weight > 0.3f) ? 0.01f : 1.f; KitPlayer.OnString = 1; } // out of a raised guard it takes over, and out of nothing it comes in with the blow
	const bool bString = bLoad || At < 1;
	KitPlayer.OnString = bString ? FMath::Min(KitPlayer.OnString + Dt * 9, 1.f) : FMath::Max(KitPlayer.OnString - Dt * 40, 0.f); // fingers open at once
	const float Exact = bLoad ? 1.f : Move && Move->bAimed ? 1 - FMath::SmoothStep(1.7f, 2.7f, At) : 0.f;
	KitPlayer.Aimed += (Exact - KitPlayer.Aimed) * (1 - FMath::Exp(-Dt * 25));

	FPoseContext One(Output);
	KitPlayer.Sample(*Set, Clip, Time, One, Dt);
	if (bShaft) KitPlayer.Hold(*Set, Kit, Dt);
	FRig L(Output.Pose), Q(One.Pose);
	static const TCHAR* Names[5] = { TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05") };
	FCompactPoseBoneIndex Spine[5] = { L.Find(Names[0]), L.Find(Names[1]), L.Find(Names[2]), L.Find(Names[3]), L.Find(Names[4]) };
	const FCompactPoseBoneIndex Head = L.Find(TEXT("head"));
	const FCompactPoseBoneIndex Arm[2][2] = { { L.Find(TEXT("lowerarm_l")), L.Find(TEXT("hand_l")) }, { L.Find(TEXT("lowerarm_r")), L.Find(TEXT("hand_r")) } };
	if (!Head.IsValid() || !Spine[0].IsValid() || !Spine[4].IsValid() || !Arm[0][1].IsValid() || !Arm[1][1].IsValid()) return;
	// A pose that is held still breathes.
	KitBreath = FMath::Fmod(KitBreath + Dt, 60.f * UE_PI);
	Q.Turn(Spine[2], Pitch(0.7f * FMath::Sin(KitBreath * 2.2f) * (1 - 0.5f * Draw)));
	for (const FCompactPoseBoneIndex B : { Spine[4], Head }) Q.Turn(B, Pitch(-0.35f * FMath::Sin(KitBreath * 2.2f - 0.4f) * (1 - 0.5f * Draw)));

	const float Dodging = FMath::Clamp(DodgeLeg.X, 0.f, 1.f);
	Kit.Weight = F.Weight * FMath::Clamp(KitShare.X, 0.f, 1.f);
	Kit.Stand = bAir || Set->bUpperBody ? 0.f : Kit.Weight * FMath::Square(1 - MoveWeight) * (1 - Dodging) * (1 - Rescue.Legs);
	Kit.Aimed = KitPlayer.Aimed;
	Kit.OnString = KitPlayer.OnString;
	Kit.Head = Q.At(Head).GetRotation();
	const FVector Middle = Q.At(Spine[4]).GetLocation() + FVector(0, -2, 3);
	for (int32 S = 0; S < 2; ++S)
	{
		Kit.Elbow[S] = Q.At(Arm[S][0]).GetLocation() - Middle;
		Kit.Wrist[S] = Q.At(Arm[S][1]).GetLocation() - Middle;
		Kit.Hand[S] = Q.At(Arm[S][1]).GetRotation();
	}

	// On the move: the hips stay with the legs, and each part of the back is nearer to the clip than the one below.
	const int32 Num = Output.Pose.GetNumBones();
	TArray<FTransform, TInlineAllocator<160>> Was;
	TArray<bool, TInlineAllocator<160>> Above;
	Above.Init(false, Num);
	for (const FCompactPoseBoneIndex B : Output.Pose.ForEachBoneIndex())
	{
		Was.Add(Output.Pose[B]);
		const FCompactPoseBoneIndex Parent = Output.Pose.GetParentBoneIndex(B);
		Above[B.GetInt()] = B == Spine[0] || (Parent.IsValid() && Above[Parent.GetInt()]);
	}
	FQuat Of[5];
	for (int32 N = 0; N < 5; ++N) Of[N] = Spine[N].IsValid() ? L.At(Spine[N]).GetRotation() : FQuat::Identity;
	static const float Share[5] = { 0.35f, 0.6f, 0.82f, 1.f, 1.f };
	for (int32 N = 0; N < 5; ++N)
	{
		if (!Spine[N].IsValid()) continue;
		FTransform T = L.At(Spine[N]);
		T.SetRotation(FQuat::Slerp(Of[N], Q.At(Spine[N]).GetRotation(), Share[N]));
		L.Set(Spine[N], T);
		L.Solve(Spine[N].GetInt() + 1);
	}
	const float Standing = Kit.Weight > 0 ? Kit.Stand / Kit.Weight : 0.f;
	auto Mix = [](const FTransform& A, const FTransform& B, float W) { return FTransform(FQuat::Slerp(A.GetRotation(), B.GetRotation(), W), FMath::Lerp(A.GetTranslation(), B.GetTranslation(), W), FMath::Lerp(A.GetScale3D(), B.GetScale3D(), W)); };
	for (const FCompactPoseBoneIndex B : Output.Pose.ForEachBoneIndex())
	{
		if (B.GetInt() == 0) continue;
		const bool bSpine = B == Spine[0] || B == Spine[1] || B == Spine[2] || B == Spine[3] || B == Spine[4];
		const FTransform& Moving = Above[B.GetInt()] && !bSpine ? One.Pose[B] : Output.Pose[B];
		Output.Pose[B] = Mix(Was[B.GetInt()], Mix(Moving, One.Pose[B], Standing), Kit.Weight);
	}
}

/**
 * A recorded blow that plays as it was made, at its own speed. Here only the hips and legs, so that Shape can fit the feet to the ground.
 * The rest goes on top of the finished pose, in BlowPlayer.
 */
void FCalyxAnimProxy::SampleBlow(FPoseContext& Output, const UCalyxKit& Set)
{
	const FBattleLayer& F = Fight[0];
	const FCalKitMove* Move = In.Held == ECalyxWeapon::Spear && In.SwapTime < 0 && !F.IsBroken() && F.Weight > 0 && Rescue.Arms <= 0 ? Set.Find(F.Doing()) : nullptr;
	if (Move && F.Seconds() >= Move->End - Move->Begin) Move = nullptr; // she settles into her stance
	const FCalKitGrip* Grip = Move ? &Set.Grips[Move->Clip] : nullptr;
	BlowStep.Step(Move && Move->bSteps && !In.bWish ? 1.f : 0.f, 40.f, Step);
	const float Dodging = FMath::Clamp(DodgeLeg.X, 0.f, 1.f), Moves = MoveWeight * (1 - FMath::Clamp(BlowStep.X, 0.f, 1.f));
	const float Standing = bAir ? 0.f : FMath::Square(1 - Moves) * (1 - Dodging) * (1 - Rescue.Legs);
	Blow.HalfLife = Move ? (float)Move->Blend : 0.09f;
	Blow.Stand = Standing;
	if (Move)
	{
		Blow.Clip = BlowClip = Set.Clips[Move->Clip];
		Blow.Serial = F.Number();
		Blow.Time = Move->Begin + F.Seconds();
		Blow.Look = In.ViewPitch * Move->Follow;
		Blow.Turn = Move->Turn;
		Blow.Point = Move->Point;
		const int32 N = FMath::Clamp(FMath::RoundToInt(Blow.Time * 60), 0, Grip->Turn.Num() - 1);
		Blow.Grip = Grip->Turn[N];
		bLifted[0] = !Grip->DownLeft[N];
		bLifted[1] = !Grip->DownRight[N];
	}
	BlowLegs.Step(Move ? 1.f : 0.f, 30.f, Step);
	Kit.Stand = BlowClip ? Standing * FMath::Clamp(BlowLegs.X, 0.f, 1.f) : 0.f;
	if (Kit.Stand < 0.001f) return;
	FPoseContext One(Output);
	CalyxKits::Take(*BlowClip, Blow.Time, Blow.Turn, One);
	const int32 Spine = Output.Pose.GetBoneContainer().GetPoseBoneIndexForBoneName(TEXT("spine_01"));
	const FCompactPoseBoneIndex Back = Spine == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Output.Pose.GetBoneContainer().MakeCompactPoseIndex(FMeshPoseBoneIndex(Spine));
	TArray<bool, TInlineAllocator<160>> Above;
	Above.Init(false, Output.Pose.GetNumBones());
	for (const FCompactPoseBoneIndex B : Output.Pose.ForEachBoneIndex())
	{
		const FCompactPoseBoneIndex Parent = Output.Pose.GetParentBoneIndex(B);
		Above[B.GetInt()] = B == Back || (Parent.IsValid() && Above[Parent.GetInt()]);
		if (Parent.IsValid() && !Above[B.GetInt()]) Output.Pose[B].BlendWith(One.Pose[B], Kit.Stand);
	}
}

void FCalyxAnimProxy::Shape(FCompactPose& Pose)
{
	const float Dt = Step;
	FRig R(Pose);
	const FCompactPoseBoneIndex Pelvis = R.Find(TEXT("pelvis")), Chest = R.Find(TEXT("spine_05")), Head = R.Find(TEXT("head")), Neck = R.Find(TEXT("neck_01"));
	const FCompactPoseBoneIndex Spine[5] = { R.Find(TEXT("spine_01")), R.Find(TEXT("spine_02")), R.Find(TEXT("spine_03")), R.Find(TEXT("spine_04")), Chest };
	const FCompactPoseBoneIndex Leg[2][4] = { { R.Find(TEXT("thigh_l")), R.Find(TEXT("calf_l")), R.Find(TEXT("foot_l")), R.Find(TEXT("ball_l")) }, { R.Find(TEXT("thigh_r")), R.Find(TEXT("calf_r")), R.Find(TEXT("foot_r")), R.Find(TEXT("ball_r")) } };
	const FCompactPoseBoneIndex Arm[2][3] = { { R.Find(TEXT("upperarm_l")), R.Find(TEXT("lowerarm_l")), R.Find(TEXT("hand_l")) }, { R.Find(TEXT("upperarm_r")), R.Find(TEXT("lowerarm_r")), R.Find(TEXT("hand_r")) } };
	const FCompactPoseBoneIndex Blade[2] = { R.Find(TEXT("clavicle_l")), R.Find(TEXT("clavicle_r")) };
	const FCompactPoseBoneIndex Grip[2] = { R.Find(TEXT("ik_hand_l")), R.Find(TEXT("ik_hand_r")) };
	if (!Pelvis.IsValid() || !Chest.IsValid() || !Head.IsValid() || !Leg[1][3].IsValid() || !Arm[1][2].IsValid()) return;

	const float Made = Motion ? 0.f : 1.f; // how much of the older, drawn movement goes on top of the clips
	if (Motion && FMath::Abs(Player.Warp) > 0.05f)
	{
		// The legs face where they travel, or where they still stand, and the back turns the chest forward again.
		FTransform P = R.At(Pelvis);
		P = P * FTransform(Yaw(Player.Warp));
		R.Set(Pelvis, P);
		R.Solve(Pelvis.GetInt() + 1);
		static const float Back[5] = { 0.16f, 0.2f, 0.22f, 0.22f, 0.2f };
		for (int32 N = 0; N < 5; ++N) R.Turn(Spine[N], Yaw(-Player.Warp * Back[N]));
	}
	if (bFirst) { LastVelocity = In.Velocity; LastYaw = CapsuleYaw; LastBody = In.MeshToWorld.GetLocation(); bFirst = false; }
	const bool bTorso = CVarTorso.GetValueOnAnyThread() != 0;
	const float Raised = FMath::Max(In.Aim, Fighting), Loose = 1 - Raised, Dodging = FMath::Clamp(DodgeLeg.X, 0.f, 1.f), Run = FMath::Clamp(Sprint.X, 0.f, 1.f);
	const float Crouched = FMath::Max(Crouch.X, 0.f);
	// The maul and the staffs place her feet: always while she stands, and on the move only where a blow says so.
	const float RoleLeft = Role.Weight * (KitOf == 2 ? 1 - FMath::Clamp(KitShare.X, 0.f, 1.f) : 1.f); // what a recorded clip leaves for the drawn poses
	const float RoleLegs = Kits[2] && Kits[2]->bUpperBody ? Role.Weight : RoleLeft;
	const float Stand = bAir ? 0.f : RoleLegs * (1 - Dodging) * (1 - Rescue.Legs) * FMath::Lerp(FMath::Square(1 - MoveWeight), 1.f, FMath::Clamp(Role.Pose[FRolePose::Legs], 0.f, 1.f));
	const float Planted = FMath::Max(Stand, Kit.Stand);
	auto Drawn = [&](int32 I) { return Fight[I].Weight * (I == KitOf ? 1 - FMath::Clamp(KitShare.X, 0.f, 1.f) : 1.f); }; // what is left for the drawn poses
	auto ToMesh = [&](double X, double Y) { FVector V = In.MeshToWorld.InverseTransformVectorNoScale(FVector(X, Y, 0)); V.Z = 0; return V; };

	// Measured acceleration drives the lean. Remote players get it too, no extra data sent.
	FVector Accel = Dt > 1e-4f ? (In.Velocity - LastVelocity) / (Dt * 3800.f) : FVector::ZeroVector;
	LastVelocity = In.Velocity;
	Accel = Accel.GetClampedToMaxSize2D(1.2f) * (LastDodge >= 0 ? 0.3f : 1.f) * (Motion ? 0.35f : 1.f); // the dodge brings its own lean, and so do the captured clips
	LeanX.Step(Accel.X, 21.f, Dt);
	LeanY.Step(Accel.Y, 21.f, Dt);
	// The hips go first. The upper spine follows late and swings a little past, and the arms trail behind both.
	const float TipX = LeanX.X + DodgeX.X, TipY = LeanY.X + DodgeY.X;
	ChestX.Step(TipX, 14.f, Dt, 0.55f);
	ChestY.Step(TipY, 14.f, Dt, 0.55f);
	ArmX.Step(-TipX, 10.f, Dt, 0.5f);
	ArmY.Step(-TipY, 10.f, Dt, 0.5f);
	// Lean into a climb, and a little back on the way down. Single steps are smoothed into the slope they add up to.
	const float HillSize = FMath::Sqrt(HillX.X * HillX.X + HillY.X * HillY.X);
	const float HillLean = HillSize > 0.06f ? (FMath::Min(HillSize, 0.76f) - 0.06f) / HillSize * (HillX.X * In.Velocity.X + HillY.X * In.Velocity.Y < 0 ? 0.3f : 0.55f) * (1 - Dodging) : 0.f;
	const FVector Hill = ToMesh(HillX.X * HillLean, HillY.X * HillLean);
	const FVector Lean = ToMesh(TipX, TipY) + Hill, ChestLean = ToMesh(ChestX.X, ChestY.X) + Hill, ArmDrag = ToMesh(ArmX.X, ArmY.X);

	const float ToWish = In.bWish && Raised < 0.5f ? FRotator::NormalizeAxis(In.WishYaw - In.ActorYaw) : 0.f;
	// When the wish is nearly behind, lead towards the side the body is really turning to. Works the same for remote players.
	// The capsule shows that side at once. The eased body may still be swinging the old way.
	const float Turned = FRotator::NormalizeAxis(CapsuleYaw - LastYaw);
	LastYaw = CapsuleYaw;
	if (FMath::Abs(Turned) > 0.5f) TurnSide = FMath::Sign(Turned);
	const float Lead = FMath::Abs(ToWish) > 110.f ? FMath::Abs(ToWish) * TurnSide : ToWish;
	const float MostLead = FMath::Lerp(36.f, 22.f, FMath::Clamp(Restless.X, 0.f, 1.f));
	Twist.Step(FMath::Clamp(Lead * (Motion ? 0.42f : 0.5f), -MostLead, MostLead), 24.f, Dt); // quick enough that the chest goes before the hips
	const float LookSide = FRotator::NormalizeAxis(In.ViewYaw - In.ActorYaw);
	const float LookFade = 1 - FMath::SmoothStep(80.f, 130.f, FMath::Abs(LookSide));
	HeadYaw.Step(FMath::Clamp(LookSide, -60.f, 60.f) * LookFade * 0.55f * Loose, 10.f, Dt);

	// Feet: remember where the clip put them before the hips move.
	FVector Ball[2], Ankle[2]; // ball of the foot in mesh space, and the ankle measured from it
	FQuat FootRot[2];
	const FVector HipsWere = R.At(Pelvis).GetLocation();
	if (!bAir || bMoved) LeftGround = In.MeshToWorld.GetLocation().Z;
	const double AirRoom = bAir && Motion ? FMath::Clamp(In.MeshToWorld.GetLocation().Z - LeftGround, 0., 40.) : 0.;
	const FVector DodgeTo = ToMesh(DodgeDir.X, DodgeDir.Y);
	for (int32 S = 0; S < 2; ++S)
	{
		Ball[S] = R.At(Leg[S][3]).GetLocation();
		Ankle[S] = R.At(Leg[S][2]).GetLocation() - Ball[S];
		FootRot[S] = R.At(Leg[S][2]).GetRotation();
		Ball[S].Z = FMath::Max(Ball[S].Z, -AirRoom); // mixed clips can dip below the ground. Off the ground, a leg that pushes off or reaches down may
		// Longer or shorter steps along the line of travel, and knees that rise to match.
		const float Stride = MoveWeight * (KitShare.X > 0 ? 1.f : 1 - Kit.Stand);
		Ball[S] += StrideDir * (((Ball[S] - HipsWere) | StrideDir) * (StrideScale - 1) * Stride);
		Ball[S].Z *= FMath::Lerp(1.f, StrideScale, 0.6f * Stride);
		if (Dodging > 0.001f)
		{
			// One foot reaches where the body is going, the other trails off its toes.
			const bool bLead = S == LeadFoot;
			const float Rise = bLead ? 8.f * FMath::Sin(UE_PI * FMath::Clamp(LastDodge / DodgeLand, 0.f, 1.f)) : 12.f;
			const FVector Goal = FVector(HipsWere.X, HipsWere.Y, Rise) + DodgeTo * (bLead ? 34.f : -38.f) + Left * (S ? -9.f : 9.f);
			Ball[S] = FMath::Lerp(Ball[S], Goal, Dodging);
			const FQuat Point = Pitch(bLead ? 6.f * Dodging : -32.f * Dodging);
			Ankle[S] = Point.RotateVector(Ankle[S]);
			FootRot[S] = Point * FootRot[S];
		}
		if (Stand > 0.001f)
		{
			// The foot lock turns a new place for the foot into a step.
			const int32 C = S ? FRolePose::FRX : FRolePose::FLX;
			Ball[S] = FMath::Lerp(Ball[S], Role.Pose.At(C) + Up * 0.8, Stand);
			const FQuat Was = FootRot[S];
			FootRot[S] = FQuat::Slerp(Was, Yaw(Role.Pose[C + 3]) * Pitch(-Role.Pose[C + 4]) * RefMesh(Pose, Leg[S][2]).GetRotation(), Stand);
			Ankle[S] = (FootRot[S] * Was.Inverse()).RotateVector(Ankle[S]);
		}
		if (Rescue.Legs > 0)
		{
			// Left foot flat in front, right foot on its toes behind the knee that goes down. The steps there are the foot lock's own.
			const FRescuePose& K = Rescue.Pose;
			Ball[S] = FMath::Lerp(Ball[S], S ? FVector(K[FRescuePose::ToeX], K[FRescuePose::ToeY], 0.8) : FVector(K[FRescuePose::FootX], K[FRescuePose::FootY], 0.8), Rescue.Legs);
			const FQuat Place = S ? Yaw(K[FRescuePose::ToeTurn]) * Pitch(K[FRescuePose::ToePitch]) : Yaw(K[FRescuePose::FootTurn]);
			const FQuat Was = FootRot[S];
			FootRot[S] = FQuat::Slerp(Was, Place * RefMesh(Pose, Leg[S][2]).GetRotation(), Rescue.Legs);
			Ankle[S] = (FootRot[S] * Was.Inverse()).RotateVector(Ankle[S]); // the foot itself does not bend here
		}
	}

	float Thrust = 0, Side = 0;
	const bool bSpear = In.Held == ECalyxWeapon::Spear;
	if (bSpear && In.AttackTime >= 0 && !Fight[0].bKit)
	{
		const float T = In.AttackTime;
		Thrust = T < 0.12f ? -14.f * FMath::SmoothStep(0.f, 0.12f, T) : T < 0.21f ? FMath::Lerp(-14.f, 42.f, FMath::InterpEaseOut(0.f, 1.f, (T - 0.12f) / 0.09f, 2.4f)) : 42.f * (1 - FMath::SmoothStep(0.28f, 0.6f, T));
		Side = T < 0.6f ? Thrust / 42.f : 0.f;
	}
	const float Amount = Lean.Size();
	if (Motion) Report.Phase = FMath::Frac(FMath::Asin(FMath::Clamp((float)((Ball[1] - Ball[0]) | StrideDir) / 75.f, -1.f, 1.f)) / (2 * UE_PI) + 1.f);
	const float Swing = FMath::Sin(2 * UE_PI * Report.Phase) * MoveWeight * (1 - Dodging); // +1 when the left arm is furthest forward
	const float Shoulders = Swing * (3.f + 7.f * Run) * Loose * Made;
	if (bTorso)
	{
		FTransform P = R.At(Pelvis);
		const float Bounce = -1.5f * Run * Made * FMath::Cos(4 * UE_PI * Report.Phase); // lowest as each foot takes the weight
		P.AddToTranslation(Lean * 7.f + Fwd * Side * 11.f - Up * (FMath::Abs(Side) * 5.f + Amount * 2.5f + Crouched * 20.f - Bounce));
		// The actor landed from higher up. Our jump is over in a second and the next step is already due.
		SoftLand.Step(Motion && Player.Landing() ? 0.4f : 0.f, 16.f, Dt);
		P.AddToTranslation(Up * (FMath::Clamp(SoftLand.X, 0.f, 1.f) * FMath::Max(86. - HipsWere.Z, 0.)));
		P.SetRotation(Yaw(-Shoulders * 0.4f) * Pitch(-3.f * Run * Made) * Tilt(Lean, 13.f * 0.45f) * P.GetRotation());
		if (Fighting > 0)
		{
			// Blows start in the hips. On the move the legs keep more of the say.
			const float Plant = 1 - 0.55f * MoveWeight;
			for (int32 N = 0; N < 2; ++N)
			{
				const FBattlePose& B = Fight[N].Pose;
				const float W = Drawn(N) * Plant * (N == 0 && KitShare.X <= 0 ? 1 - Kit.Stand : 1.f); // standing, a recorded blow moves the hips itself
				P.AddToTranslation(B.At(FBattlePose::HipX) * W);
				P.SetRotation(Yaw(B[FBattlePose::HipTurn] * W) * Pitch(B[FBattlePose::HipPitch] * W) * P.GetRotation());
			}
			const float Mine = RoleLegs * FMath::Max(Plant, FMath::Clamp(Role.Pose[FRolePose::Legs], 0.f, 1.f));
			P.AddToTranslation(Role.Pose.At(FRolePose::HipX) * Mine);
			P.SetRotation(Yaw(Role.Pose[FRolePose::HipTurn] * Mine) * Pitch(Role.Pose[FRolePose::HipPitch] * Mine) * P.GetRotation());
		}
		R.Set(Pelvis, P);
		R.Solve(Pelvis.GetInt() + 1);
	}

	if (Rescue.Legs > 0)
	{
		FTransform P = R.At(Pelvis);
		P.SetLocation(FMath::Lerp(P.GetLocation(), Rescue.Pose.At(FRescuePose::HipX), Rescue.Legs));
		P.SetRotation(FQuat::Slerp(P.GetRotation(), Yaw(Rescue.Pose[FRescuePose::HipTurn]) * Pitch(Rescue.Pose[FRescuePose::HipPitch]) * RefMesh(Pose, Pelvis).GetRotation(), Rescue.Legs));
		R.Set(Pelvis, P);
		R.Solve(Pelvis.GetInt() + 1);
	}

	const bool bLockFeet = CVarFootLock.GetValueOnAnyThread() != 0;
	// The ground under each foot, from where the foot is about to be.
	for (int32 S = 0; S < 2; ++S)
	{
		FFootLock& F = Feet[S];
		if (bMoved) F = FFootLock();
		else if (!bLockFeet) { F.bLocked = false; F.bArmed = true; F.OffX = F.OffY = F.Lift = F.Ground = F.Clear = FSpring(); F.Turn = 0; F.SinceRelease = 1; }
		const FVector World = In.MeshToWorld.TransformPosition(Ball[S]);
		UpdateRise(F, F.bLocked ? FVector2D(F.Pos) : FVector2D(World.X + F.OffX.X, World.Y + F.OffY.X), F.bLocked ? 1.f : 1 - FMath::Clamp((float)Ball[S].Z / 14.f, 0.f, 1.f), Dt);
	}
	// Hips settle between the two feet, nearer the lower one, and rise smoothly over steps.
	{
		const float Low = FMath::Min(Feet[0].Rise, Feet[1].Rise), Mid = (Feet[0].Rise + Feet[1].Rise) * 0.5f;
		const float Rest = bAir ? 0.f : FMath::Clamp(Mid * 0.75f + Low * 0.25f, -22.f, 6.f);
		Hips.Step(Rest, 11.f + 0.4f * FMath::Min(FMath::Abs(Hips.X - Rest), 40.f), Dt); // quicker when a flight of stairs leaves them behind
		Hips.X = FMath::Clamp(Hips.X, -56.f, 44.f);
		if (FMath::Abs(Hips.X) > 0.001f)
		{
			FTransform P = R.At(Pelvis);
			P.AddToTranslation(Up * Hips.X);
			R.Set(Pelvis, P);
			R.Solve(Pelvis.GetInt() + 1);
		}
	}
	const float Uneven = FMath::Min(FMath::Max(FMath::Abs(Feet[0].Rise), FMath::Abs(Feet[1].Rise)) * 0.6f, 16.f);

	// Legs: a planted foot keeps its ball and its heading in the world. In the air it catches up with the clip.
	const bool bStill = (Motion ? Player.Resting() : MoveWeight < 0.25f) || Planted > 0.5f, bPivot = PivotTime > 0;
	const bool bLeap = LastDodge >= 0.07f && LastDodge < DodgeLand - 0.02f;
	const float BodyYaw = In.MeshToWorld.Rotator().Yaw, Speed = In.Velocity.Size2D();
	const float MaxDrop = (bPivot ? 16.f : 4.f) + Uneven + 6.f * Fighting + 6.f * Planted;
	const bool bStopping = !Motion && !In.bWish && LastDodge < 0 && Speed < 320.f;
	LastBody = In.MeshToWorld.GetLocation();
	bWasAir = bAir;
	// Step out ahead of the body when it is being slowed down.
	const float Braking = Speed > 60.f && LastDodge < 0 ? FMath::Clamp(-(In.Velocity.X * LeanX.X + In.Velocity.Y * LeanY.X) / Speed, 0., 1.) : 0.;
	const FVector Ahead = Speed > 1.f && !Motion ? In.Velocity / Speed * (Braking * FMath::Min(Speed * Speed / 8800.f * 0.6f, 22.f)) : FVector::ZeroVector;
	float LegLength[2], NeedDrop = 0;
	FVector AnkleGoal[2];
	FQuat AnkleRot[2];
	for (int32 S = 0; S < 2; ++S)
	{
		FFootLock& F = Feet[S];
		const FFootLock& Other = Feet[1 - S];
		const FVector Hip = R.At(Leg[S][0]).GetLocation();
		LegLength[S] = FVector::Dist(Hip, R.At(Leg[S][1]).GetLocation()) + FVector::Dist(R.At(Leg[S][1]).GetLocation(), R.At(Leg[S][2]).GetLocation());
		const float P = FMath::Frac(Report.Phase + (S ? 0.5f : 0.f) + 0.5f) - 0.5f; // 0 at this foot's mid-stance
		const bool bMayPlant = bLockFeet && !bAir && !bLeap && !(Stand > 0.5f && Role.Pose[S ? FRolePose::FRZ : FRolePose::FLZ] > 3) && !(Kit.Stand > 0.5f && (bLifted[S] || Ball[S].Z > 5)); // nor a foot that a blow has lifted
		// A walking foot is down for well over half the stride, a running one for about a quarter.
		const float Until = FMath::Lerp(FMath::Lerp(0.15f, 0.11f, FMath::SmoothStep(560.f, 720.f, Speed)), 0.24f, Gait);
		// Coming to a stop, a foot that is down stays down wherever the stride has got to. Otherwise the blend to standing drags both along the ground.
		const bool bStopped = bStopping && (F.bLocked || (Ball[S].Z < 2 && F.Pace < 400.f));
		const bool bPlant = bMayPlant && (bStill || (Motion && Player.Down(S) && (F.bLocked || Ball[S].Z < 6)) || bStopped || (!Motion && P > FMath::Lerp(-0.115f, -0.22f, Gait) && P < Until));
		const FVector World = In.MeshToWorld.TransformPosition(Ball[S]);
		F.SinceRelease += Dt;
		const float Off = FMath::Sqrt(F.OffX.X * F.OffX.X + F.OffY.X * F.OffY.X);
		if (!bPlant || (Off < 6.f && F.SinceRelease > 0.12f)) F.bArmed = true;
		if (bPlant && !F.bLocked && F.bArmed && (!bStill || Off < 2.f) && FMath::Abs(F.Ease.X) < 6.f) // not before it has come down on a step
		{
			F.bLocked = true;
			F.Pos = World + FVector(F.OffX.X, F.OffY.X, 0);
			F.HeldYaw = BodyYaw + F.Turn;
		}
		if (F.bLocked)
		{
			const FVector D = F.Pos - World;
			// Past what an ankle can take, the foot swivels on its ball.
			const float Turn = FMath::Clamp(FRotator::NormalizeAxis(F.HeldYaw - BodyYaw), -50.f, 50.f);
			const FVector Foot = Ball[S] + In.MeshToWorld.InverseTransformVectorNoScale(FVector(D.X, D.Y, 0)) + Yaw(Turn).RotateVector(Ankle[S]) + Up * F.Rise;
			const float Spare = FMath::Max(MaxDrop, Drop.X);
			const double Reach = FMath::Square(0.985 * LegLength[S]) - FMath::Square(FMath::Max(Hip.Z - Spare - Foot.Z, 0.));
			const bool bTooFar = FVector::DistSquared2D(Foot, Hip) > FMath::Max(Reach, 0.);
			// While pivoting, stay down until the other foot has taken over. Standing still, lift one foot at a time.
			const bool bHold = bPlant || (bMayPlant && bPivot && !Other.bLocked && P > 0 && P < 0.4f);
			const double Far = D.Size2D();
			const bool bStray = bStill ? Far > 16. && (Other.bLocked || Far > 45.) : Far > (bPivot ? 55. : 32.);
			if (!bHold || bTooFar || bStray) { F.bLocked = F.bArmed = false; F.SinceRelease = 0; }
			else
			{
				// Keep the offset's speed as well, so the foot leaves the ground from rest.
				if (Dt > 1e-4f) { F.OffX.V = FMath::Clamp((D.X - F.OffX.X) / Dt, -700., 700.); F.OffY.V = FMath::Clamp((D.Y - F.OffY.X) / Dt, -700., 700.); }
				F.OffX.X = D.X; F.OffY.X = D.Y;
				F.Turn = Turn;
				F.HeldYaw = BodyYaw + Turn;
			}
		}
		if (!F.bLocked && bLockFeet)
		{
			const float W = bStill ? FMath::Lerp(12.f, 25.f, Planted) : 22.f; // a step into a blow is down before the blow lands
			F.OffX.Step(Ahead.X, W, Dt);
			F.OffY.Step(Ahead.Y, W, Dt);
			F.Turn *= FMath::Exp(-Dt * 14.f);
		}
		// A foot that has to catch up while the clip has it on the ground steps there instead of sliding.
		const float Gap = FMath::Sqrt(F.OffX.X * F.OffX.X + F.OffY.X * F.OffY.X);
		F.Lift.Step(F.bLocked || bAir ? 0.f : FMath::Clamp(Gap * 0.35f, 0.f, 10.f) * (1 - FMath::Clamp((float)Ball[S].Z / 12.f, 0.f, 1.f)), 35.f, Dt);
		// A foot that travels clears the ground. Mixed clips hang lower than either clip, by 15 cm half way, and drop there within a frame,
		// so this is a height to stay above that follows the foot's speed. Anything added to the clip's own height comes too late.
		F.Clear.Step(F.bLocked || bAir ? 0.f : 5.f * FMath::SmoothStep(40.f, 240.f, F.Pace), 60.f, Dt);
		F.Ground.Step(F.bLocked ? 1.f : 0.f, 45.f, Dt);
		(S ? Report.bRightPlanted : Report.bLeftPlanted) = F.bLocked;
		if (F.bLocked) { F.Probe = FVector2D(F.Pos); F.Reach = FVector2D::ZeroVector; }

		FVector Goal = Ball[S] + In.MeshToWorld.InverseTransformVectorNoScale(FVector(F.OffX.X, F.OffY.X, 0));
		Goal.Z = FMath::Lerp(Ball[S].Z, FMath::Min(Ball[S].Z, 0.5), FMath::Clamp(F.Ground.X, 0.f, 1.f)) + FMath::Max(F.Lift.X, 0.f);
		if (F.Clear.X > 0.001f)
		{
			const double Over = Goal.Z - F.Clear.X; // rounded, so the foot meets that height without a corner in its path
			const double Kept = F.Clear.X + 0.5 * (Over + FMath::Sqrt(Over * Over + FMath::Square(0.5 * F.Clear.X)));
			Goal.Z = bAir ? FMath::Lerp(Goal.Z, Kept, FMath::Clamp(F.Clear.X / 5.f, 0.f, 1.f)) : Kept;
		}
		Goal.Z += F.Rise;
		FQuat Hold = Yaw(F.Turn);
		if (F.GradeX.X * F.GradeX.X + F.GradeY.X * F.GradeY.X > 1e-6f) Hold = FQuat::FindBetweenNormals(Up, (Up - ToMesh(F.GradeX.X, F.GradeY.X)).GetSafeNormal()) * Hold; // the sole lies on the slope
		AnkleGoal[S] = Goal + Hold.RotateVector(Ankle[S]);
		AnkleRot[S] = Hold * FootRot[S];
		if (F.bLocked)
		{
			const double Flat = FMath::Square(0.98 * LegLength[S]) - FVector::DistSquared2D(AnkleGoal[S], Hip);
			NeedDrop = FMath::Max(NeedDrop, (float)(Hip.Z - AnkleGoal[S].Z - FMath::Sqrt(FMath::Max(Flat, 0.))));
		}
	}
	// Sink the hips when a planted leg would otherwise run out of length.
	NeedDrop = FMath::Min(NeedDrop, MaxDrop);
	Drop.Step(NeedDrop, NeedDrop > Drop.X ? FMath::Lerp(60.f, 30.f, Uneven / 16.f) : 14.f, Dt); // stairs ask for it at every step, so give way more softly there
	{
		FTransform P = R.At(Pelvis);
		P.AddToTranslation(Up * -Drop.X);
		R.Set(Pelvis, P);
		R.Solve(Pelvis.GetInt() + 1);
	}
	// Kneeling: the right knee carries weight, so it rests on the ground exactly. It lies a shin's length ahead of wherever
	// that foot really came down, and the hips settle to the height a thigh's length above it.
	FVector KneeDown = FVector::ZeroVector;
	if (Rescue.Legs > 0)
	{
		const FVector Hip = R.At(Leg[1][0]).GetLocation(), Knee = R.At(Leg[1][1]).GetLocation(), Foot = AnkleGoal[1];
		const double Thigh = FVector::Dist(Hip, Knee), Shin = FVector::Dist(Knee, R.At(Leg[1][2]).GetLocation()), Floor = FRescueLayer::KneeHeight + Feet[1].Rise;
		KneeDown = Foot + Yaw(Feet[1].Turn).RotateVector(Fwd) * FMath::Sqrt(FMath::Max(Shin * Shin - FMath::Square(Foot.Z - Floor), 0.));
		KneeDown.Z = Floor;
		const double Height = Floor + FMath::Sqrt(FMath::Max(Thigh * Thigh - FVector::DistSquared2D(Hip, KneeDown), 0.));
		FTransform P = R.At(Pelvis);
		P.AddToTranslation(Up * (FMath::Clamp(Height - Hip.Z, -9., 9.) * FMath::SmoothStep(0.5f, 1.f, Rescue.Legs)));
		R.Set(Pelvis, P);
		R.Solve(Pelvis.GetInt() + 1);
	}
	for (int32 S = 0; S < 2; ++S)
	{
		const FVector Hip = R.At(Leg[S][0]).GetLocation();
		if (!Feet[S].bLocked)
		{
			// Ease into a straight leg. Meeting the limit abruptly is what makes knees pop.
			const FVector To = AnkleGoal[S] - Hip;
			const double Long = To.Size(), Soft = 0.95 * LegLength[S], Room = 0.045 * LegLength[S];
			if (Long > Soft) AnkleGoal[S] = Hip + To * ((Soft + Room * (1 - FMath::Exp(-(Long - Soft) / Room))) / Long);
		}
		FVector Knee = R.At(Leg[S][1]).GetLocation() + Yaw(Feet[S].Turn * 0.5f).RotateVector(Fwd) * (12.f + 14.f * Crouched);
		// In a deep stance the clip's knee can lie on the line from hip to ankle, and the leg would bend either way. Point it over the toes.
		if (Stand > 0) Knee = FMath::Lerp(Knee, (Hip + AnkleGoal[S]) * 0.5 + Yaw(Feet[S].Turn + Role.Pose[S ? FRolePose::FRTurn : FRolePose::FLTurn]).RotateVector(FVector(S ? -6 : 6, 40, 20)), (double)FMath::Min(Stand * 2, 1.f));
		if (Rescue.Legs > 0)
		{
			// The clip's knee ends up under the floor once the hips are down. Point ahead of the line from hip to ankle instead.
			const FVector Ahead2 = (Hip + AnkleGoal[S]) * 0.5 + Yaw(Feet[S].Turn).RotateVector(S ? FVector(0, 40, 0) : FVector(4, 40, 40));
			Knee = FMath::Lerp(Knee, S ? FMath::Lerp(Ahead2, KneeDown, Rescue.Legs) : Ahead2, FMath::Min(Rescue.Legs * 5, 1.f));
		}
		R.Limb(Leg[S][0], Leg[S][1], Leg[S][2], Knee, AnkleGoal[S], &AnkleRot[S]);
		if (Rescue.Legs > 0)
		{
			// Toes stay flat under a raised heel.
			FTransform Toes = R.At(Leg[S][3]);
			const FQuat Flat = AnkleRot[S] * FootRot[S].Inverse() * Yaw(Rescue.Pose[S ? FRescuePose::ToeTurn : FRescuePose::FootTurn]) * RefMesh(Pose, Leg[S][3]).GetRotation();
			Toes.SetRotation(FQuat::Slerp(Toes.GetRotation(), Flat, Rescue.Legs));
			R.Set(Leg[S][3], Toes);
		}
		else if (Stand > 0.001f)
		{
			FTransform Toes = R.At(Leg[S][3]);
			const FQuat Flat = AnkleRot[S] * FootRot[S].Inverse() * Yaw(Role.Pose[S ? FRolePose::FRTurn : FRolePose::FLTurn]) * RefMesh(Pose, Leg[S][3]).GetRotation();
			Toes.SetRotation(FQuat::Slerp(Toes.GetRotation(), Flat, Stand));
			R.Set(Leg[S][3], Toes);
		}
	}

	if (bTorso)
	{
		const float Aimed = In.ViewPitch * In.Aim;
		const float Turn = Twist.X - Side * 24.f + Shoulders * 1.4f; // the extra undoes the hips
		const float Curl = Aimed * 0.55f - (2.5f * MoveWeight * Loose * Made + 6.f * Run * Made + 13.f * Crouched * (1 - 0.6f * In.Aim));
		static const float Share[5] = { 0.12f, 0.16f, 0.2f, 0.24f, 0.28f }; // the ribs turn more than the small of the back
		for (int32 N = 0; N < 5; ++N)
			R.Turn(Spine[N], Yaw(Turn * Share[N]) * Pitch(Curl / 5) * Tilt(FMath::Lerp(Lean, ChestLean, N / 4.f), 13.f * 0.55f / 5));
		if (Motion)
		{
			// The captured starts and landings bow deeper than is readable from behind. Give back part of what goes past a runner's lean.
			const FVector Spire = (R.At(Chest).GetRotation() * RefMesh(Pose, Chest).GetRotation().Inverse()).RotateVector(Up);
			const float Bow = FMath::RadiansToDegrees((float)FMath::Acos(FMath::Clamp(Spire.Z, -1., 1.))), Most = FMath::Lerp(32.f, 16.f, Raised);
			const FVector Axis = (Spire ^ Up).GetSafeNormal();
			if (const float Over = FMath::Max(Bow - Most, 0.f) * 0.6f * (1 - Dodging) * (1 - Kit.Weight); Over > 0.01f && !Axis.IsNearlyZero())
			{
				for (int32 N = 0; N < 5; ++N) R.Turn(Spine[N], FQuat(Axis, FMath::DegreesToRadians(Over * Share[N])));
				for (const FCompactPoseBoneIndex B : { Neck, Head }) R.Turn(B, FQuat(Axis, FMath::DegreesToRadians(-Over * 0.4f)));
			}
		}
		// The head stays level and keeps looking where the player looks.
		const float HeadTurn = HeadYaw.X - Twist.X * 0.25f - Shoulders + Side * 24.f;
		const FVector HeadLean = (Lean + ChestLean) * 0.5f;
		for (const FCompactPoseBoneIndex B : { Neck, Head })
			R.Turn(B, Yaw(HeadTurn * 0.5f) * Tilt(HeadLean, -13.f * 0.35f) * Pitch(Aimed * 0.2f + 3.5f * Run * Made + 6.f * Crouched * (1 - 0.6f * In.Aim)));

		// Arms: a bigger, bent-elbow drive in a sprint, drag through changes of speed, and a low guard in a dodge.
		for (int32 S = 0; S < 2; ++S)
		{
			const float Free = Loose * (S == (In.Held == ECalyxWeapon::Bow ? 0 : 1) ? 0.6f : 1.f); // the hand with the weapon is steadier
			if (Free < 0.01f) continue;
			const float Out = S ? -1.f : 1.f, Drive = Swing * Out;
			FVector Drag = ArmDrag;
			if (Drag.X * Out < 0) Drag.X *= 0.3f; // not through the ribs or the satchel
			const float Spread = 2.f * Run * Made + Dodging * (DodgeTo.X * Out > 0.3 ? 6.f : 26.f);
			const FQuat Whole = Tilt(Drag, -14.f) * Pitch(Drive * (4.f + 20.f * Run) * Made - 8.f * Dodging) * FQuat(Fwd, FMath::DegreesToRadians(-Out * Spread));
			R.Turn(Arm[S][0], FQuat::Slerp(FQuat::Identity, Whole, Free));
			const FVector Upper = (R.At(Arm[S][1]).GetLocation() - R.At(Arm[S][0]).GetLocation()).GetSafeNormal();
			const FVector Lower = (R.At(Arm[S][2]).GetLocation() - R.At(Arm[S][1]).GetLocation()).GetSafeNormal();
			FVector Hinge = Upper ^ Lower;
			Hinge = Hinge.Size() > 0.08 ? Hinge.GetSafeNormal() : Left;
			R.Turn(Arm[S][1], FQuat(Hinge, FMath::DegreesToRadians(Free * (Run * (16.f + 10.f * Drive) * Made + 28.f * Dodging + 6.f * (float)ArmDrag.Size()))));
		}
	}

	// Fighting: the chest and head take a heading of their own, whatever the clip underneath is doing with them.
	// Behind a raised shield the shoulders still answer the legs. The hands and the head stay where they are.
	const float Sway = Swing * 5.f * FMath::Clamp(In.Guard, 0.f, 1.f);
	static_assert((int32)FRolePose::HipX == (int32)FBattlePose::HipX && (int32)FRolePose::Turn == (int32)FBattlePose::Turn && (int32)FRolePose::Nod == (int32)FBattlePose::Nod);
	auto LeadChest = [&](const float* V, float Following, float Weight) // the first nine channels are common to every layer
	{
		if (Weight <= 0 || !bTorso) return;
		const FQuat Was = R.At(Chest).GetRotation() * RefMesh(Pose, Chest).GetRotation().Inverse();
		const FVector Facing = Was.RotateVector(Fwd);
		const float Turn = FMath::Clamp(V[FBattlePose::Turn] + Sway - FMath::RadiansToDegrees((float)FMath::Atan2(-Facing.X, Facing.Y)), -110.f, 110.f) * Weight;
		const float Back = (V[FBattlePose::Lean] + In.ViewPitch * 0.5f * Following * (1 - In.Aim)) * Weight; // a raised weapon already bends the back to the aim
		static const float Share[5] = { 0.12f, 0.16f, 0.2f, 0.24f, 0.28f };
		for (int32 N = 0; N < 5; ++N)
			R.Turn(Spine[N], Yaw(Turn * Share[N]) * Pitch(Back / 5) * FQuat(Fwd, FMath::DegreesToRadians(V[FBattlePose::Tilt] * Weight / 5)));
		const FQuat Look = Yaw(FMath::Clamp(LookSide, -40.f, 40.f) * LookFade) * Pitch(In.ViewPitch * 0.5f + V[FBattlePose::Nod]) * RefMesh(Pose, Head).GetRotation();
		R.Turn(Neck, FQuat::Slerp(FQuat::Identity, Look * R.At(Head).GetRotation().Inverse(), 0.45f * Weight));
		R.Turn(Head, FQuat::Slerp(FQuat::Identity, Look * R.At(Head).GetRotation().Inverse(), 0.9f * Weight));
	};
	for (int32 N = 0; N < 2; ++N) LeadChest(Fight[N].Pose.V, Fight[N].Pose[FBattlePose::Follow], Drawn(N));
	if (Kit.Weight > 0 && bTorso)
	{
		const FQuat Look = Yaw(FMath::Clamp(LookSide, -40.f, 40.f) * LookFade) * Pitch(In.ViewPitch * 0.5f) * Kit.Head;
		R.Turn(Neck, FQuat::Slerp(FQuat::Identity, Look * R.At(Head).GetRotation().Inverse(), 0.45f * Kit.Weight));
		R.Turn(Head, FQuat::Slerp(FQuat::Identity, Look * R.At(Head).GetRotation().Inverse(), 0.9f * Kit.Weight));
	}
	LeadChest(Role.Pose.V, Role.Pose[FRolePose::Follow], RoleLeft);

	// Kneeling: back, neck and head take their own place whatever lies underneath.
	const FVector Friend = In.MeshToWorld.InverseTransformPosition(Rescue.Partner);
	if (Rescue.Chest > 0)
	{
		const FRescuePose& K = Rescue.Pose;
		const float W = FMath::Min(Rescue.Chest, 1.f), Sag = FMath::Max(Rescue.Chest - 1, 0.f) * 40.f; // dropping onto the knee folds her a little further
		auto To = [&](FCompactPoseBoneIndex I, const FQuat& Q)
		{
			if (I.IsValid()) R.Turn(I, FQuat::Slerp(FQuat::Identity, Q * RefMesh(Pose, I).GetRotation() * R.At(I).GetRotation().Inverse(), W));
		};
		auto Back = [&](float C)
		{
			return Yaw(FMath::Lerp(K[FRescuePose::HipTurn], K[FRescuePose::Turn], C)) * FQuat(Fwd, FMath::DegreesToRadians(K[FRescuePose::Tilt] * C)) * Pitch(FMath::Lerp(K[FRescuePose::HipPitch], K[FRescuePose::Lean] - Sag, C));
		};
		static const float Bent[5] = { 0.16f, 0.36f, 0.6f, 0.82f, 1.f }; // rounded over its whole length, not hinged at the waist
		for (int32 N = 0; N < 5; ++N) To(Spine[N], Back(Bent[N]));
		// Downed she lifts her face to the one who helps. The helper watches her hands.
		const FVector See = Friend - R.At(Head).GetLocation();
		const float Side2 = FMath::Clamp(FMath::RadiansToDegrees((float)FMath::Atan2(-See.X, See.Y)), -38.f, 38.f) * FMath::Lerp(0.7f, Rescue.Relief, Rescue.Hurt) * (See.SizeSquared2D() > 400. ? 1.f : 0.f);
		const FQuat Look = Yaw(K[FRescuePose::HeadTurn] + Side2) * FQuat(Fwd, FMath::DegreesToRadians(K[FRescuePose::HeadTilt])) * Pitch(K[FRescuePose::HeadPitch] - Sag);
		To(Neck, FQuat::Slerp(Back(1), Look, 0.45f));
		To(Head, Look);
	}

	// Arms. Right hand: fingers -X, palm +Y, thumb +Z. Left hand mirrors every axis.
	auto HandRotT = [](int32 S, const FVector& Thumb, const FVector& Fingers) { return S ? FRotationMatrix::MakeFromZX(Thumb, -Fingers).ToQuat() : FRotationMatrix::MakeFromZX(-Thumb, Fingers).ToQuat(); };
	auto GripFrom = [](int32 S, const FQuat& Rot) { const float M = S ? 1.f : -1.f; return Rot.RotateVector(FVector(-8.5f * M, 3.f * M, 0)); }; // wrist to the middle of a closed fist
	auto Reach = [&](int32 S, FVector Palm, FQuat Rot, float W, const FVector& ElbowAt = FVector(-26, -14, -34))
	{
		if (W < 0.01f) return;
		const FTransform Was = R.At(Arm[S][2]);
		const FVector Goal = FMath::Lerp(Was.GetLocation(), Palm - GripFrom(S, Rot), W);
		const FQuat End = FQuat::Slerp(Was.GetRotation(), Rot, W);
		const FVector Elbow = R.At(Arm[S][0]).GetLocation() + FVector(S ? ElbowAt.X : -ElbowAt.X, ElbowAt.Y, ElbowAt.Z);
		R.Limb(Arm[S][0], Arm[S][1], Arm[S][2], FMath::Lerp(R.At(Arm[S][1]).GetLocation(), Elbow, W), Goal, &End);
	};
	auto PalmOf = [&](int32 S) { const FTransform& H = R.At(Arm[S][2]); return H.GetLocation() + GripFrom(S, H.GetRotation()); };
	// Lays each finger round the handle: three joint directions, measured from straight fingers towards the palm.
	auto Close = [&](int32 S, const float (&Bend)[3], float W, bool bThumb, int32 Last = 4)
	{
		if (W < 0.02f || CVarGrip.GetValueOnAnyThread() == 0) return;
		static const FName Names[2][5][3] = {
			{ { "index_01_l", "index_02_l", "index_03_l" }, { "middle_01_l", "middle_02_l", "middle_03_l" }, { "ring_01_l", "ring_02_l", "ring_03_l" }, { "pinky_01_l", "pinky_02_l", "pinky_03_l" }, { "thumb_01_l", "thumb_02_l", "thumb_03_l" } },
			{ { "index_01_r", "index_02_r", "index_03_r" }, { "middle_01_r", "middle_02_r", "middle_03_r" }, { "ring_01_r", "ring_02_r", "ring_03_r" }, { "pinky_01_r", "pinky_02_r", "pinky_03_r" }, { "thumb_01_r", "thumb_02_r", "thumb_03_r" } } };
		const FQuat H = R.At(Arm[S][2]).GetRotation();
		const float M = S ? 1.f : -1.f;
		const FVector Along = H.RotateVector(FVector(-M, 0, 0)), In2 = H.RotateVector(FVector(0, M, 0)), Thumb = H.RotateVector(FVector(0, 0, M));
		for (int32 N = 0; N <= (bThumb ? Last : FMath::Min(Last, 3)); ++N)
		{
			const FCompactPoseBoneIndex B[3] = { R.Find(Names[S][N][0]), R.Find(Names[S][N][1]), R.Find(Names[S][N][2]) };
			if (!B[0].IsValid() || !B[1].IsValid() || !B[2].IsValid()) continue; // dropped at this level of detail
			for (int32 J = N == 4 ? 1 : 0; J < 3; ++J)
			{
				FVector Is;
				if (J < 2) Is = (R.At(B[J + 1]).GetLocation() - R.At(B[J]).GetLocation()).GetSafeNormal();
				else
				{
					// The last joint has no child. Its X axis runs along the finger, one way on the left hand and the other on the right.
					const FVector Before = R.At(B[2]).GetLocation() - R.At(B[1]).GetLocation(), X = R.At(B[1]).GetRotation().GetAxisX();
					Is = R.At(B[2]).GetRotation().GetAxisX() * ((X | Before) < 0 ? -1. : 1.);
				}
				FVector Want;
				if (N == 4) Want = J == 1 ? Along * 0.75f + In2 * 0.6f + Thumb * 0.25f : Along * 0.95f + In2 * 0.15f - Thumb * 0.2f;
				else
				{
					const float A = FMath::DegreesToRadians(Bend[J]);
					Want = Along * FMath::Cos(A) + In2 * FMath::Sin(A) + Thumb * ((Is | Thumb) * 0.5); // keeps some of the clip's spread
				}
				R.Turn(B[J], FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(Is, Want.GetSafeNormal()), N == 4 ? W * 0.6f : W));
			}
		}
	};
	// Angles that follow a circle of the handle's radius plus half a finger, starting at the knuckle.
	static const float Fist[3] = { 63, 134, 181 }, Handle[3] = { 58, 124, 168 }, Hook[3] = { 25, 95, 140 }, Straight[3] = { 6, 12, 16 };

	const FVector Bob = R.At(Chest).GetLocation() - FVector(-1, -5, 138);
	const FQuat AimQ = Pitch(In.ViewPitch * 0.95f);
	const FVector AimDir = AimQ.RotateVector(Fwd), AimUp = AimQ.RotateVector(Up);
	const float SwapW = In.SwapTime >= 0 ? FMath::Sin(FMath::Clamp(In.SwapTime / 0.42f, 0.f, 1.f) * PI) : 0.f;
	FTransform Held = FTransform::Identity;
	float Closed[2] = { 0, 0 };
	// Trading one of the long weapons: the gear changes places at 0.17 s, when the hand is over the shoulder. Until then she still has the old one.
	const bool bSwapping = In.SwapTime >= 0, bBefore = bSwapping && In.SwapTime <= 0.17f, bTrade = bSwapping && (FRoleLayer::Draws(In.Held) || FRoleLayer::Draws(In.Stowed));
	const float Over = !bTrade ? 0.f : bBefore ? FMath::SmoothStep(0.f, 0.17f, In.SwapTime) : 1 - FMath::SmoothStep(0.17f, 0.45f, In.SwapTime);
	const ECalyxWeapon InHand = bTrade && bBefore ? In.Stowed : In.Held;
	const FVector OverShoulder[2] = { Bob + FVector(20, -14, 166), Bob + FVector(-20, -14, 166) };
	const FVector Round(-2, 26, 8), OverPole(-60, 25, 30); // the hand goes round the shoulder joint and not through it, with the elbow up. The left hand mirrors both
	auto HangingBow = [&]() { const FQuat Q = R.At(Arm[0][2]).GetRotation(); return FTransform(FRotationMatrix::MakeFromZX((-Q.GetAxisZ()).GetSafeNormal(), Q.GetAxisX()).ToQuat(), PalmOf(0)); };
	auto SpearInFist = [&]() { const FQuat Q = R.At(Arm[1][2]).GetRotation(); return FTransform(FRotationMatrix::MakeFromXZ(Q.GetAxisZ(), Q.GetAxisX()).ToQuat(), PalmOf(1)); };
	if (bSpear)
	{
		// Relaxed: one-handed at the hip, point forward, swinging with the arm and turning with the chest. Raised: two hands along the line of aim.
		// An actor's empty hand swings up to the chin in a sprint. One with a spear in it keeps to the hip.
		const FVector HipCarry = FVector(-29, 4, 92) + Bob * 0.6f + (PalmOf(1) - FVector(-24, 6, 88)) * (Motion ? 0.24f - 0.04f * Run : 0.3f + 0.25f * Run);
		const FVector CarryDir = Yaw(Twist.X * 0.35f + Shoulders * 0.5f).RotateVector(FVector(0.1f, 0.95f, 0.3f - 0.1f * Run - 0.18f * Dodging - 0.05f * Swing).GetSafeNormal());
		const FVector Rear = Bob + FVector(-17, -10, 116) + AimDir * Thrust;
		const float Both = Fight[0].bKit ? 0.f : In.Aim; // with a shield on the arm the spear stays in one hand
		const FVector Dir = FMath::Lerp(CarryDir, AimDir, Both).GetSafeNormal();
		const FVector Palm = FMath::Lerp(HipCarry, Rear, Both);
		Reach(1, Palm, HandRotT(1, Dir, -Up), bTrade ? 1.f : 1 - SwapW, FMath::Lerp(FVector(-30, -40, -16), FVector(-26, -14, -34), Motion ? (double)Both : 1.)); // behind her, never in line with the arm
		// The front hand takes the shaft where it really is, as far along as the arm can reach.
		const FQuat FrontRot = HandRotT(0, Dir, FVector(-0.5f, 0, 0.8f));
		const FVector Shaft = PalmOf(1), From = Shaft - GripFrom(0, FrontRot) - R.At(Arm[0][0]).GetLocation();
		const double ArmLength = FVector::Dist(R.At(Arm[0][0]).GetLocation(), R.At(Arm[0][1]).GetLocation()) + FVector::Dist(R.At(Arm[0][1]).GetLocation(), R.At(Arm[0][2]).GetLocation());
		const double Near = From | Dir, Room = Near * Near - From.SizeSquared() + FMath::Square(0.985 * ArmLength);
		const double Along = FMath::Clamp(FMath::Min(48. - FMath::Max(Thrust, 0.f) * 0.7, -Near + FMath::Sqrt(FMath::Max(Room, 0.))), 18., 60.);
		Reach(0, Shaft + Dir * Along, FrontRot, Both * (1 - SwapW));
		if (SwapW > 0 && !bTrade) Reach(1, Bob + FVector(-17, -17, 152), HandRotT(1, Up, -Fwd), SwapW);
		Held = FTransform(FRotationMatrix::MakeFromXZ(SwapW > 0.3f && !bTrade ? R.At(Arm[1][2]).GetRotation().GetAxisZ() : Dir, Up).ToQuat(), PalmOf(1));
		Closed[0] = Fight[0].bKit ? 1 - SwapW : In.Aim * (1 - SwapW);
		Closed[1] = 1 - 0.8f * (bTrade ? Over : SwapW);
	}
	else if (FRoleLayer::Draws(In.Held))
	{
		// The arms follow below. Only a spear or a bow on its way to the back is dealt with here.
		if (bBefore && In.Stowed == ECalyxWeapon::Spear)
		{
			const FVector Dir = FVector(0.1, 0.95, 0.3).GetSafeNormal();
			Reach(1, FVector(-29, 4, 92) + Bob * 0.6, HandRotT(1, Dir, -Up), 1);
			Held = FTransform(FRotationMatrix::MakeFromXZ(Dir, Up).ToQuat(), PalmOf(1));
		}
		else if (bBefore && In.Stowed == ECalyxWeapon::Bow)
		{
			Reach(0, Bob + FVector(-3, 0, 148) + AimDir * 60, HandRotT(0, AimUp, AimDir), In.Aim * (1 - Over));
			Closed[0] = 1 - 0.8f * Over;
		}
		Closed[1] = 1 - 0.8f * Over;
	}
	else
	{
		if (Motion)
		{
			// The bow goes along at her side, level, instead of being pumped up and down like an empty hand.
			const float Calm = MoveWeight * (0.45f + 0.25f * Run) * Loose * (1 - Dodging) * (1 - (bTrade ? Over : SwapW)) * (bAir ? 0.6f : 1.f);
			const FVector Level = Yaw(Twist.X * 0.35f + Shoulders * 0.5f).RotateVector(FVector(-0.12f, 0.95f, 0.22f).GetSafeNormal());
			Carry.Step(Calm, 14.f, Dt);
			const FVector Side2 = Bob * 0.6f + FVector(31, 12, 90);
			Reach(0, Side2 + (PalmOf(0) - Side2) * 0.35f, FQuat::Slerp(R.At(Arm[0][2]).GetRotation(), HandRotT(0, Level, -Up), 0.8f), FMath::Clamp(Carry.X, 0.f, 1.f), FVector(-30, -40, -16));
		}
		const FVector Line = Bob + FVector(-3, 0, 148);
		const FVector Front = Line + AimDir * 60.f;
		const float Ours = KitOf == 1 ? 1 - FMath::Clamp(KitShare.X, 0.f, 1.f) : 1.f; // a recorded clip places both arms itself
		Reach(0, Front, HandRotT(0, AimUp, AimDir), In.Aim * (1 - (bTrade ? Over : SwapW)) * Ours);
		const float Pull = In.Aim * FMath::SmoothStep(0.f, 0.2f, In.Draw) * (1 - SwapW) * Ours;
		const FVector String = FMath::Lerp(Front, PalmOf(0), In.Aim) - AimDir * (16.f + 46.f * In.Draw); // from the bow as it is held, not as planned
		Reach(1, String, HandRotT(1, AimUp, AimDir), Pull);
		if (SwapW > 0 && !bTrade) Reach(0, Bob + FVector(17, -17, 150), HandRotT(0, Up, -Fwd), SwapW);
		// Relaxed bow hangs level from the hand; raised bow stands up on the line of aim.
		const FQuat Standing = FRotationMatrix::MakeFromXZ(AimDir, AimUp).ToQuat();
		Held = FTransform(FQuat::Slerp(HangingBow().GetRotation(), Standing, In.Aim), PalmOf(0));
		Closed[0] = 1 - 0.8f * (bTrade ? Over : SwapW);
		Closed[1] = Pull;
	}

	// Fighting: the same hands, taken over by the blow. At weight 0 nothing here runs.
	const FCompactPoseBoneIndex Twists[2][4] = { { R.Find(TEXT("upperarm_twist_01_l")), R.Find(TEXT("upperarm_twist_02_l")), R.Find(TEXT("lowerarm_twist_02_l")), R.Find(TEXT("lowerarm_twist_01_l")) },
		{ R.Find(TEXT("upperarm_twist_01_r")), R.Find(TEXT("upperarm_twist_02_r")), R.Find(TEXT("lowerarm_twist_02_r")), R.Find(TEXT("lowerarm_twist_01_r")) } };
	FQuat Shaft2 = FQuat::Identity, Limbs2 = FQuat::Identity; // where the blow wants the spear and the bow
	const FVector Shoulders2 = R.At(Chest).GetLocation() + FVector(0, -2, 3);
	// Slack is how far a shaft may lie across the palm to spare the wrist.
	auto Strike = [&](int32 S, const FVector& Palm, FQuat Rot, const FVector& PoleAt, float Much, float Slack = 0)
	{
		if (Much < 0.01f) return;
		// The shoulder blade goes along with the arm.
		if (Blade[S].IsValid())
		{
			const FVector Out = (R.At(Arm[S][0]).GetLocation() - R.At(Blade[S]).GetLocation()).GetSafeNormal(), To = (Palm - R.At(Arm[S][0]).GetLocation()).GetSafeNormal();
			R.Turn(Blade[S], FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(Out, (Out + To * 0.25).GetSafeNormal()), Much));
		}
		const FVector Root = R.At(Arm[S][0]).GetLocation(), Pole = PoleAt.GetSafeNormal();
		if (Slack > 0)
		{
			const double L1 = FVector::Dist(Root, R.At(Arm[S][1]).GetLocation()), L2 = FVector::Dist(R.At(Arm[S][1]).GetLocation(), R.At(Arm[S][2]).GetLocation());
			const FVector Wrist = Palm - GripFrom(S, Rot), Line = (Wrist - Root).GetSafeNormal();
			const double Long = FMath::Clamp(FVector::Dist(Wrist, Root), 5., L1 + L2), X = (L1 * L1 + Long * Long - L2 * L2) / (2 * Long);
			const FVector Fore = Wrist - (Root + Line * X + (Pole - Line * (Pole | Line)).GetSafeNormal() * FMath::Sqrt(FMath::Max(L1 * L1 - X * X, 0.)));
			const FVector Fingers = Rot.RotateVector(FVector(S ? -1 : 1, 0, 0)), Across = Rot.RotateVector(FVector(0, 1, 0));
			Rot = FQuat(Across, FMath::DegreesToRadians(FMath::Clamp(FMath::RadiansToDegrees((float)FMath::Atan2((Fingers ^ Fore) | Across, Fingers | Fore)), -Slack, Slack))) * Rot;
		}
		const FTransform Was = R.At(Arm[S][2]);
		const FQuat End = FQuat::Slerp(Was.GetRotation(), Rot, Much);
		const FVector Elbow = Root + Pole * 45;
		R.Limb(Arm[S][0], Arm[S][1], Arm[S][2], FMath::Lerp(R.At(Arm[S][1]).GetLocation(), Elbow, Much), FMath::Lerp(Was.GetLocation(), Palm - GripFrom(S, Rot), Much), &End);
		// Two-bone IK only points the bones. Roll them as well, so the elbow bends the way an elbow does and the forearm carries the turn of the hand.
		FTransform Bone[3] = { R.At(Arm[S][0]), R.At(Arm[S][1]), R.At(Arm[S][2]) };
		const FTransform Rest[3] = { RefMesh(Pose, Arm[S][0]), RefMesh(Pose, Arm[S][1]), RefMesh(Pose, Arm[S][2]) };
		const FVector Hinge = ((Rest[1].GetLocation() - Rest[0].GetLocation()) ^ (Rest[2].GetLocation() - Rest[1].GetLocation())).GetSafeNormal();
		const FVector Bend = (Pole ^ (Bone[2].GetLocation() - Bone[0].GetLocation())).GetSafeNormal();
		for (int32 J = 0; J < 2; ++J)
		{
			const FVector Axis = (Bone[J + 1].GetLocation() - Bone[J].GetLocation()).GetSafeNormal(), Is = (Bone[J].GetRotation() * Rest[J].GetRotation().Inverse()).RotateVector(Hinge);
			Bone[J].SetRotation(FQuat(Axis, FMath::Atan2((Is ^ Bend) | Axis, (Is | Bend) - (Is | Axis) * (Bend | Axis)) * Much) * Bone[J].GetRotation());
		}
		for (int32 J = 0; J < 3; ++J) R.Set(Arm[S][J], Bone[J]);
		R.Solve(Arm[S][0].GetInt() + 1);
		auto Spread = [&](FCompactPoseBoneIndex I, const FVector& Axis, double Angle)
		{
			if (!I.IsValid()) return; // dropped at this level of detail
			FTransform T = Pose.GetRefPose(I) * R.At(Pose.GetParentBoneIndex(I));
			T.SetRotation(FQuat::Slerp(R.At(I).GetRotation(), FQuat(Axis, Angle) * T.GetRotation(), Much));
			R.Set(I, T);
		};
		const FQuat Shoulder = R.At(Blade[S].IsValid() ? Blade[S] : Chest).GetRotation() * RefMesh(Pose, Blade[S].IsValid() ? Blade[S] : Chest).GetRotation().Inverse();
		const FQuat Since[3] = { Bone[0].GetRotation() * Rest[0].GetRotation().Inverse(), Bone[1].GetRotation() * Rest[1].GetRotation().Inverse(), Bone[2].GetRotation() * Rest[2].GetRotation().Inverse() };
		const FVector Upper = (Bone[1].GetLocation() - Bone[0].GetLocation()).GetSafeNormal(), Lower = (Bone[2].GetLocation() - Bone[1].GetLocation()).GetSafeNormal();
		const double AtShoulder = TwistAbout(Since[0] * Shoulder.Inverse(), Upper), Middle = S ? -UE_DOUBLE_HALF_PI : UE_DOUBLE_HALF_PI;
		const double AtWrist = Middle + FMath::UnwindRadians(TwistAbout(Since[2] * Since[1].Inverse(), Lower) - Middle); // counted from the middle of what a hand can turn
		Spread(Twists[S][0], Upper, AtShoulder * -0.66);
		Spread(Twists[S][1], Upper, AtShoulder * -0.33);
		Spread(Twists[S][2], Lower, AtWrist * 0.34);
		Spread(Twists[S][3], Lower, AtWrist * 0.69);
	};
	for (int32 K = 0; K < 2; ++K)
	{
		const FBattlePose& B = Fight[K].Pose;
		const float W = Drawn(K);
		if (W <= 0) continue;
		const FQuat Aim = Pitch(In.ViewPitch * 0.95f * B[FBattlePose::Follow]);
		const FVector Right = Shoulders2 + Aim.RotateVector(B.At(FBattlePose::RX)), Front = Shoulders2 + Aim.RotateVector(B.At(FBattlePose::LX));
		const FVector Poles[2] = { B.At(FBattlePose::LPX), B.At(FBattlePose::RPX) };
		if (K == 0)
		{
			// Spear: thumb to the point, and the fist rolls with it, so it stays defined when the spear stands upright.
			const FQuat Point = Aim * Yaw(B[FBattlePose::RTurn]) * Pitch(B[FBattlePose::RPitch]);
			Strike(1, Right, HandRotT(1, Point.RotateVector(Fwd), Point.RotateVector(-Up)), Poles[1], W, 35);
			// Shield: a fist round an upright bar behind it, the back of the hand towards its face.
			const FQuat Face = Aim * Yaw(B[FBattlePose::LTurn]) * Pitch(B[FBattlePose::LPitch]);
			const FVector Top = Face.RotateVector(Up);
			Strike(0, Front, HandRotT(0, Top, Top ^ Face.RotateVector(Fwd)), Poles[0], W);
			Shaft2 = FRotationMatrix::MakeFromXZ(Point.RotateVector(Fwd), Point.RotateVector(Up)).ToQuat();
			Closed[0] = FMath::Lerp(Closed[0], 1.f, W);
		}
		else
		{
			const FQuat Cant = Aim * FQuat(Fwd, FMath::DegreesToRadians(-B[FBattlePose::LTurn]));
			const FQuat Bow = Cant * Pitch(B[FBattlePose::LPitch]), Fist2 = Cant * Pitch(B[FBattlePose::LPitch] * 0.5f); // it rolls a little in an open hand
			Strike(0, Front, HandRotT(0, Fist2.RotateVector(Up), Fist2.RotateVector(Fwd)), Poles[0], W);
			// The gear code lays the string this far behind the bow.
			const float On = W * FMath::Clamp(B[FBattlePose::RTurn], 0.f, 1.f);
			const FVector Nock = FMath::Lerp(Front, PalmOf(0), W) - Aim.RotateVector(Fwd) * (16.f + 46.f * Fight[1].Draw);
			Strike(1, Nock + Aim.RotateVector(B.At(FBattlePose::RX)), HandRotT(1, Cant.RotateVector(Up), (Cant * Yaw(-30)).RotateVector(Fwd)), Poles[1], On); // fingers hook in from the side
			Limbs2 = FRotationMatrix::MakeFromXZ(Bow.RotateVector(Fwd), Bow.RotateVector(Up)).ToQuat();
			Closed[1] = FMath::Lerp(Closed[1], FMath::Clamp(1 - B[FBattlePose::RPitch], 0.f, 1.f), On);
		}
	}

	if (Kit.Weight > 0 && KitOf == 1 && Kits[1])
	{
		// The recorded archer held another bow. Her arms go along with the aim, ours points exactly there when it counts, and the string hand is where our string is.
		const UCalyxKit& Of = *Kits[1];
		const float W = Kit.Weight, On = Kit.OnString;
		const float Rise = FMath::RadiansToDegrees((float)FMath::Asin(FMath::Clamp(Kit.Hand[0].RotateVector(Of.GripForward).Z, -1., 1.)));
		const FQuat Aim = Pitch(In.ViewPitch * 0.95f), Arms = Aim * Pitch(FMath::Clamp(Rise, -20.f, 20.f) - Rise);
		const FQuat Hands[2] = { Arms * Kit.Hand[0], Arms * Kit.Hand[1] };
		const FQuat True = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(Hands[0].RotateVector(Of.GripForward), Aim.RotateVector(Fwd)), Kit.Aimed);
		const FQuat BowHand = True * Hands[0], StringHand = FQuat::Slerp(Hands[1], True * Hands[1], On);
		const FVector Ahead2 = BowHand.RotateVector(Of.GripForward).GetSafeNormal();
		auto Place = [&](int32 S, const FVector& Wrist, const FQuat& Rot)
		{
			const FVector Elbow = Shoulders2 + Arms.RotateVector(Kit.Elbow[S]);
			const FQuat End = FQuat::Slerp(R.At(Arm[S][2]).GetRotation(), Rot, W);
			R.Limb(Arm[S][0], Arm[S][1], Arm[S][2], FMath::Lerp(R.At(Arm[S][1]).GetLocation(), Elbow, W), FMath::Lerp(R.At(Arm[S][2]).GetLocation(), Wrist, W), &End);
		};
		FVector Palm = Shoulders2 + Arms.RotateVector(Kit.Wrist[0]) + GripFrom(0, Hands[0]);
		const FVector Theirs = Shoulders2 + Arms.RotateVector(Kit.Wrist[1]) + Hands[1].RotateVector(Of.Nock);
		const double Length = 16 + 46 * FMath::Clamp(In.Draw, 0.f, 1.f);
		Palm -= Ahead2 * (FMath::Clamp((FVector::Dist(Palm, Theirs) - Length) * 0.5, -4., 9.) * On); // both hands share what the strings differ by
		Place(0, Palm - GripFrom(0, BowHand), BowHand);
		const FVector Nock = PalmOf(0) - Ahead2 * Length;
		Place(1, FMath::Lerp(Shoulders2 + Arms.RotateVector(Kit.Wrist[1]), Nock - StringHand.RotateVector(Of.Nock), (double)On), StringHand);
		const FQuat Points = FRotationMatrix::MakeFromXZ(Ahead2, BowHand.RotateVector(Of.GripUp)).ToQuat();
		Limbs2 = FQuat::Slerp(Limbs2, Points, FMath::Clamp(KitShare.X, 0.f, 1.f));
		Closed[0] = FMath::Lerp(Closed[0], 1.f, W);
		Closed[1] = FMath::Lerp(Closed[1], On, W);
	}

	// The maul and the staffs: the shaft goes where the carry or the blow wants it, and each fist takes it the way its own forearm comes in.
	const USeekerImplementsComponent::FFacts* Tool = USeekerImplementsComponent::Facts(InHand);
	float Pointing = 0;
	const bool bNewTool = KeptFor != InHand;
	KeptFor = InHand;
	// A hand closed round a shaft, its knuckles as near to the line of the forearm as the shaft allows.
	auto Grasp = [&](int32 S, const FVector& Palm, const FVector& Shaft, const FVector& PoleAt)
	{
		const FVector Root = R.At(Arm[S][0]).GetLocation(), Pole = PoleAt.GetSafeNormal(), Usual(0, 0.6, -0.8);
		const double L1 = FVector::Dist(Root, R.At(Arm[S][1]).GetLocation()), L2 = FVector::Dist(R.At(Arm[S][1]).GetLocation(), R.At(Arm[S][2]).GetLocation());
		FVector Fore = (Palm - Root).GetSafeNormal();
		FQuat Rot = FQuat::Identity;
		for (int32 N = 0; N < 3; ++N)
		{
			const FVector Fingers = Fore - Shaft * (Fore | Shaft) + (Usual - Shaft * (Usual | Shaft)) * 0.25;
			Rot = HandRotT(S, Shaft, Fingers.GetSafeNormal());
			const FVector Wrist = Palm - GripFrom(S, Rot), Line = (Wrist - Root).GetSafeNormal();
			const double Long = FMath::Clamp(FVector::Dist(Wrist, Root), 5., L1 + L2), X = (L1 * L1 + Long * Long - L2 * L2) / (2 * Long);
			const FVector Elbow = Root + Line * X + (Pole - Line * (Pole | Line)).GetSafeNormal() * FMath::Sqrt(FMath::Max(L1 * L1 - X * X, 0.));
			Fore = (Fore + (Wrist - Elbow).GetSafeNormal()).GetSafeNormal();
		}
		return Rot;
	};
	if (Tool)
	{
		auto Along = [](float Turn, float Rise) { return (Yaw(Turn) * Pitch(Rise)).RotateVector(Fwd); };
		const FRolePose &C = FRoleLayer::Carry(InHand), &K = Role.Pose;
		const float W = FMath::Min(RoleLeft, 1.f), Home = 1 - Over;
		auto Mix = [&](int32 I) { return FMath::Lerp(C[I], K[I], W); };
		auto Mix3 = [&](int32 I) { return FMath::Lerp(C.At(I), K.At(I), (double)W); };
		// Carried, the weapon goes along with the chest. In a blow it follows the aim.
		const FQuat Trunk = R.At(Chest).GetRotation() * RefMesh(Pose, Chest).GetRotation().Inverse();
		const FQuat Frame = FQuat::Slerp(FQuat::Slerp(FQuat::Identity, Trunk, 0.6), Pitch(In.ViewPitch * 0.95f * K[FRolePose::Follow]), W);
		FVector Dir = Frame.RotateVector(Along(Mix(FRolePose::STurn), Mix(FRolePose::SPitch)));
		FVector Palm = Shoulders2 + Frame.RotateVector(Mix3(FRolePose::RX));
		Palm += (PalmOf(1) - FVector(-24, 6, 88)) * ((0.3f + 0.25f * Run) * (1 - W) * (1 - C[FRolePose::Two])); // one-handed, it swings with the arm
		// The shaft keeps out of her body and legs, wherever a blow, the aim or a stride would bring them together. Near the fist the hand gives way,
		// further down the shaft turns in it. The radii are her own, with the shaft's 2 cm and 1 to spare.
		{
			struct FRound { FCompactPoseBoneIndex From, To; double Thick, Thin; };
			const FRound Body[] = { { Pelvis, Chest, 18, 17.5 }, { Leg[1][0], Leg[1][1], 14, 11 }, { Leg[0][0], Leg[0][1], 14, 11 }, { Leg[1][1], Leg[1][2], 11, 9 }, { Leg[0][1], Leg[0][2], 11, 9 }, { Leg[1][2], Leg[1][3], 8, 7 }, { Leg[0][2], Leg[0][3], 8, 7 } };
			const FVector Meant = Palm, Aimed = Dir, Outward = Trunk.RotateVector(Fwd).GetSafeNormal2D();
			for (int32 Pass = 0; Pass < 2; ++Pass)
				for (const FRound& B : Body)
				{
					const FVector A = R.At(B.From).GetLocation(), Axis = R.At(B.To).GetLocation() - A;
					FVector Way = FVector::ZeroVector;
					double Lever = 0, Sum = 0;
					for (int32 N = 0; N <= 8; ++N)
					{
						const double L = FMath::Lerp((double)Tool->Butt, 20., N / 8.);
						const FVector P = Palm + Dir * L;
						const double T = FMath::Clamp(((P - A) | Axis) / FMath::Max(Axis.SizeSquared(), 1.), 0., 1.);
						FVector V = P - (A + Axis * T);
						const double Front = (V | Outward) - 3;
						V += Outward * ((FMath::Sqrt(Front * Front + 9) - Front) * 0.5); // always out at the front or the side, even from behind the middle
						const double Far = FMath::Max(V.Size(), 1e-3), In3 = FMath::Lerp(B.Thick, B.Thin, T) - Far, Depth = (In3 + FMath::Sqrt(In3 * In3 + 4)) * 0.5, Say = FMath::Square(Depth * Depth);
						Way += V * (Depth * Say / Far);
						Lever += L * Say;
						Sum += Say;
					}
					if (Sum < 1e-9) continue;
					Way *= Home / Sum;
					Lever /= Sum;
					const double Give = 1 / (900 + Lever * Lever);
					Palm += Way * (900 * Give);
					Dir = (Dir + Way * (Lever * Give)).GetSafeNormal();
				}
			const FVector Move = Palm - Meant, Turned2 = Dir - Aimed;
			for (int32 N = 0; N < 3; ++N)
			{
				if (bNewTool) { KeepMove[N] = KeepTurn[N] = FSpring(); KeepMove[N].X = Move[N]; KeepTurn[N].X = Turned2[N]; }
				else { KeepMove[N].Step(Move[N], 200.f, Dt); KeepTurn[N].Step(Turned2[N], 200.f, Dt); } // only takes the edge off
			}
			Palm = Meant + FVector(KeepMove[0].X, KeepMove[1].X, KeepMove[2].X);
			Dir = (Aimed + FVector(KeepTurn[0].X, KeepTurn[1].X, KeepTurn[2].X)).GetSafeNormal();
		}
		FVector Face = Frame.RotateVector(Along(Mix(FRolePose::FTurn), Mix(FRolePose::FPitch)));
		Face = (Face - Dir * (Face | Dir)).GetSafeNormal(UE_SMALL_NUMBER, -Up);
		// Nothing goes into the ground: a staff that is stamped down stands on it, and the maul stops there.
		const double Floor = (Feet[0].Rise + Feet[1].Rise) * 0.5 + 0.5, Lowest = FMath::Min(Dir.Z * Tool->Butt, Dir.Z * Tool->Strike.X - Face.Z * Tool->Strike.Z);
		Palm.Z += FMath::Max(Floor - Palm.Z - Lowest, 0.);

		const FVector RightPole = FMath::Lerp(Mix3(FRolePose::RPX), OverPole, (double)Over);
		const FVector Right = FMath::Lerp(Palm, OverShoulder[1] + Round * (4 * Home), (double)Over);
		Strike(1, Right, Grasp(1, Right, FMath::Lerp(Dir, Up, (double)Over).GetSafeNormal(), RightPole), RightPole, 1, 35);
		const FVector Fist2 = PalmOf(1);
		const float Two = FMath::Clamp(Mix(FRolePose::Two), 0.f, 1.f), Much = FMath::Lerp(C[FRolePose::Two], 1.f, W) * (1 - FMath::SmoothStep(0.f, 0.5f, Over)); // it lets go before the shaft goes up
		if (Much > 0.01f)
		{
			const FVector Pole = Mix3(FRolePose::LPX), Root = R.At(Arm[0][0]).GetLocation();
			// The top hand slides along the shaft and never further than the arm goes.
			double Slide = FMath::Clamp(Mix(FRolePose::Slide), Tool->LeftLeast, Tool->LeftMost);
			const FQuat On = Grasp(0, Fist2 + Dir * Slide, Dir, Pole);
			const FVector From = Fist2 - GripFrom(0, On) - Root;
			const double ArmLength = FVector::Dist(Root, R.At(Arm[0][1]).GetLocation()) + FVector::Dist(R.At(Arm[0][1]).GetLocation(), R.At(Arm[0][2]).GetLocation());
			const double Near = From | Dir, Spare = FMath::Max(Near * Near - From.SizeSquared() + FMath::Square(0.985 * ArmLength), 0.), Room = Spare / FMath::Sqrt(Spare + 100); // a root without its sudden start
			const double Most = Room - Near, Gap = Slide - Most; // it eases into that limit
			Slide = FMath::Clamp(FMath::Max((Slide + Most - FMath::Sqrt(Gap * Gap + 9)) * 0.5, -Near - Room), (double)Tool->LeftLeast, (double)Tool->LeftMost);
			const FQuat Hand = Frame * Yaw(Mix(FRolePose::LTurn)) * Pitch(Mix(FRolePose::LPitch));
			const FQuat Loose2 = HandRotT(0, (Hand * FQuat(Fwd, FMath::DegreesToRadians(Mix(FRolePose::LRoll)))).RotateVector(Up), Hand.RotateVector(Fwd));
			Strike(0, FMath::Lerp(Shoulders2 + Frame.RotateVector(Mix3(FRolePose::LX)), Fist2 + Dir * Slide, (double)Two), FQuat::Slerp(Loose2, On, Two), Pole, Much, 35 * Two);
		}
		Held = FTransform(FRotationMatrix::MakeFromXZ(Dir, -Face).ToQuat(), Fist2);
		const float Opened = Mix(FRolePose::Open);
		Pointing = FMath::Clamp(Opened - 1, 0.f, 1.f) * (1 - Two) * Much;
		Closed[0] = FMath::Lerp(Closed[0], FMath::Lerp(FMath::Abs(1 - Opened), 1.f, Two), Much);
		Closed[1] = 1 - 0.8f * Over;
	}
	FVector GripShift = FVector::ZeroVector; // her fist is not always where the weapon is usually held
	if (Kit.Weight > 0 && Kits[KitOf] && Kits[KitOf]->Shafts.Num())
	{
		// A recorded blow: the shaft points where it pointed, and her hands run along ours as the recorded ones did along theirs.
		const float W = Kit.Weight;
		const double Hold = Tool ? -Tool->Butt : FRescueLayer::ButtLength, Full = Tool ? Tool->Strike.X - Tool->Butt : 205., Most = Full - (Tool ? 24. : 65.); // no hand on the head
		const double Scale = FMath::Min(Full / Kits[KitOf]->ShaftLength, 1.);
		const FQuat Aim = Pitch(In.ViewPitch * 0.6f), Turn = Aim * Kit.Shaft;
		const FVector Dir = Turn.GetAxisX();
		FQuat Hand[2] = { Aim * Kit.Hand[0], Aim * Kit.Hand[1] };
		for (int32 S = 0; S < 2; ++S)
		{
			// The fist closes round the shaft. It may lie a little across the palm.
			const FVector Thumb = Hand[S].RotateVector(FVector(0, 0, S ? 1 : -1));
			const double Angle = FMath::Acos(FMath::Clamp(Thumb | Dir, -1., 1.)), Slack = FMath::DegreesToRadians(18.);
			if (Angle > Slack) Hand[S] = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(Thumb, Dir), (1 - Slack / Angle) * Kit.On[S]) * Hand[S];
		}
		FVector Palm[2];
		for (int32 S = 0; S < 2; ++S) Palm[S] = Shoulders2 + Aim.RotateVector(Kit.Wrist[S]) + GripFrom(S, Hand[S]);
		const double Both = Kit.On[0] * Kit.On[1];
		double Right = Kit.Along[1] * Scale, Left2 = FMath::Lerp(Kit.Along[0] * Scale, Right + ((Palm[0] - Palm[1]) | Dir), Both);
		const double Low = Kit.On[0] > Kit.On[1] ? FMath::Lerp(Left2, FMath::Min(Right, Left2), Both) : FMath::Lerp(Right, FMath::Min(Right, Left2), Both);
		const double High = Kit.On[0] > Kit.On[1] ? FMath::Lerp(Left2, FMath::Max(Right, Left2), Both) : FMath::Lerp(Right, FMath::Max(Right, Left2), Both);
		const double Fit = FMath::Max(5 - Low, 0.) - FMath::Max(High - Most, 0.);
		Right += Fit;
		Left2 += Fit;
		auto Place = [&](int32 S, const FVector& At)
		{
			const FVector Elbow = Shoulders2 + Aim.RotateVector(Kit.Elbow[S]);
			const FQuat End = FQuat::Slerp(R.At(Arm[S][2]).GetRotation(), Hand[S], W);
			R.Limb(Arm[S][0], Arm[S][1], Arm[S][2], FMath::Lerp(R.At(Arm[S][1]).GetLocation(), Elbow, W), FMath::Lerp(R.At(Arm[S][2]).GetLocation(), At - GripFrom(S, Hand[S]), W), &End);
		};
		// The right hand leads. Where it lets go the left one has the weapon.
		const double Leads = Kit.On[1] / FMath::Max(Kit.On[1] + Kit.On[0] * (1 - Kit.On[1]), 0.01f);
		const FVector Foot = FMath::Lerp(Palm[0] - Dir * Left2, Palm[1] - Dir * Right, Leads);
		Place(1, FMath::Lerp(Palm[1], Foot + Dir * Right, (double)Kit.On[1]));
		const FVector Real = FMath::Lerp(Foot, PalmOf(1) - Dir * Right, Leads * W); // as far as the arm really got
		Place(0, FMath::Lerp(Palm[0], Real + Dir * Left2, (double)Kit.On[0]));
		GripShift = (Real + Dir * Hold - PalmOf(1)) * W;
		const float Share = FMath::Clamp(KitShare.X, 0.f, 1.f);
		Shaft2 = FQuat::Slerp(Shaft2, Turn, Share);
		if (Tool) Held.SetRotation(FQuat::Slerp(Held.GetRotation(), Turn, W));
		for (int32 S = 0; S < 2; ++S) Closed[S] = FMath::Lerp(Closed[S], FMath::Max(Kit.On[S], 0.25f), W);
	}
	if (bTrade && (In.Held == ECalyxWeapon::Bow || In.Stowed == ECalyxWeapon::Bow))
	{
		// The bow goes over the left shoulder the same way.
		const FVector Pole = FMath::Lerp(FVector(26, -14, -34), FVector(60, 25, 30), (double)Over), Palm = OverShoulder[0] + FVector(2, 26, 8) * (4 * (1 - Over));
		Strike(0, Palm, Grasp(0, Palm, Up, Pole), Pole, Over, 35);
		if (InHand == ECalyxWeapon::Bow) Held = FTransform(FQuat::Slerp(HangingBow().GetRotation(), FRotationMatrix::MakeFromXZ(AimDir, AimUp).ToQuat(), In.Aim * (1 - Over)), PalmOf(0));
	}
	if (bTrade && !Tool) Strike(1, OverShoulder[1] + Round * (4 * (1 - Over)), Grasp(1, OverShoulder[1], Up, OverPole), OverPole, Over, 35); // the same way with a spear, or with the hand that leaves a staff there for the bow

	// Kneeling: the weapon is something to lean on, and the other hand guards the ribs or works.
	const bool bHeadDown = InHand == ECalyxWeapon::Maul; // too short to stand on its foot, so she leans on it the other way up
	FQuat Prop = FQuat::Identity;
	FVector PropAt = FVector::ZeroVector; // from the fist to the weapon's own origin
	const int32 Holds = Rescue.bBow ? 0 : 1;
	if (Rescue.Arms > 0)
	{
		const FRescuePose& K = Rescue.Pose;
		const float W = Rescue.Arms;
		if (Rescue.bBow)
		{
			// The forearm lies over the raised knee and the bow hangs slanted in front of it.
			const FQuat Hang = FQuat(Fwd, FMath::DegreesToRadians(K[FRescuePose::WTurn])) * Pitch(K[FRescuePose::WPitch]);
			FVector Palm = R.At(Leg[0][1]).GetLocation() + K.At(FRescuePose::WX);
			// That knee is lower until its foot has stepped out. The lower tip stays off the ground all the same.
			const double Tip = (Palm + Hang.RotateVector(FVector(0, -16, -70))).Z - (Feet[0].Rise + Feet[1].Rise) * 0.5;
			Palm.Z += FMath::Max(3 + 56 * W * (1 - W) - Tip, 0.);
			Strike(0, Palm, HandRotT(0, Hang.RotateVector(Up), Hang.RotateVector(Fwd)), K.At(FRescuePose::WPX), W);
			Prop = FRotationMatrix::MakeFromXZ(Hang.RotateVector(Fwd), Hang.RotateVector(Up)).ToQuat();
		}
		else
		{
			// The butt stands on the ground, so the hand goes wherever the shaft puts it.
			const FQuat Point = Yaw(K[FRescuePose::WTurn]) * Pitch(K[FRescuePose::WPitch]);
			const FVector Shaft = Point.RotateVector(Fwd), Butt = K.At(FRescuePose::WX) + Up * ((Feet[0].Rise + Feet[1].Rise) * 0.5 + 24 * W * (1 - W)); // swung over the ground on the way there
			Strike(1, Butt + Shaft * (bHeadDown ? 62.f : FRescueLayer::ButtLength), HandRotT(1, Shaft, Point.RotateVector(-Up)), K.At(FRescuePose::WPX), W, 35);
			Prop = FRotationMatrix::MakeFromXZ(bHeadDown ? -Shaft : Shaft, Point.RotateVector(Up)).ToQuat();
			if (bHeadDown) PropAt = Shaft * 36; // its crown is 98 cm up the shaft
		}
		const int32 S = 1 - Holds;
		const double Out = S ? -1. : 1.;
		const FQuat Torso = R.At(Chest).GetRotation() * RefMesh(Pose, Chest).GetRotation().Inverse();
		// Downed: with the spear the left forearm lies across the raised thigh, turned so that the folded shield on it faces out in front of her.
		// With the bow the right hand presses against the ribs on the far side. It turns with the chest, so it breathes too.
		const FVector Guarded = Rescue.bBow ? R.At(Chest).GetLocation() + Torso.RotateVector(K.At(FRescuePose::FX)) : R.At(Leg[0][1]).GetLocation() + K.At(FRescuePose::FX);
		const FQuat GuardRot = Rescue.bBow ? HandRotT(S, Torso.RotateVector(FVector(0, 0.15, 1)), Torso.RotateVector(FVector(-Out, 0.1, -0.1))) : HandRotT(S, FVector(0, -0.9, 0.4), FVector(-1, 0.15, 0));
		// Helping: as far towards the friend's chest as the arm goes. At the edge of the range that is a hand held out, not a stretched arm.
		const FVector Root = R.At(Arm[S][0]).GetLocation(), To = Friend - Root;
		const FVector Way = FVector(FMath::Clamp(To.X, -45., 45.), FMath::Max(To.Y, 30.), FMath::Clamp(To.Z, -40., 5.)).GetSafeNormal();
		const FVector Working = Root + Way * (FMath::Clamp(To.Size(), 42., 54.) + 3.5 * Rescue.Push - 7 * Rescue.Done) + Up * (5 * Rescue.Done);
		const FQuat WorkRot = HandRotT(S, FVector(-Out, 0, 0.55 + 0.25 * Rescue.Push), Way);
		Strike(S, FMath::Lerp(Working, Guarded, Rescue.Hurt), FQuat::Slerp(WorkRot, GuardRot, Rescue.Hurt), K.At(FRescuePose::FPX), W);
		Closed[S] = FMath::Lerp(Closed[S], FMath::Lerp(0.12f, 0.35f, Rescue.Hurt), W);
		Closed[Holds] = FMath::Lerp(Closed[Holds], 1.f, W);
	}

	// The gear hangs on the two unused hand targets. Until the swap passes the shoulder each hand still holds the old weapon. The shield rides on lowerarm_twist_01_l.
	const bool bOld = In.SwapTime >= 0 && In.SwapTime <= 0.17f;
	auto Follow = [&](const FTransform& Rest, const FQuat& Blow, int32 K, int32 S)
	{
		const float W = Fight[K].Weight;
		const FTransform T = W > 0 ? FTransform(FQuat::Slerp(Rest.GetRotation(), Blow, W), PalmOf(S) + (K == 0 ? GripShift : FVector::ZeroVector)) : Rest;
		return Rescue.Arms > 0 && S == Holds ? FTransform(FQuat::Slerp(T.GetRotation(), Prop, Rescue.Arms), PalmOf(S)) : T;
	};
	if (bTrade)
	{
		// From the hand to its own place on the back, or from there to the hand, so that nothing jumps when the gear changes places.
		auto OnBack = [&](ECalyxWeapon Weapon)
		{
			const bool bQuiver = In.Held == ECalyxWeapon::Bow || In.Stowed == ECalyxWeapon::Bow;
			const USeekerImplementsComponent::FFacts* F = USeekerImplementsComponent::Facts(Weapon);
			const bool bBow = Weapon == ECalyxWeapon::Bow; // spear and bow as in ACalyxCharacter::UpdateGear
			const FVector At = F ? bQuiver ? F->QuiverAt : F->BackAt : bBow ? FVector(-2, -22, 122) : FVector(16, -19, 92);
			const FVector X = F ? bQuiver ? F->QuiverX : F->BackX : bBow ? FVector(0, -1, 0) : FVector(-0.42, 0, 0.9), Z = F ? bQuiver ? F->QuiverZ : F->BackZ : bBow ? FVector(0.5, 0, 0.86) : FVector(0, -1, 0);
			return FTransform(FRotationMatrix::MakeFromXZ(X, Z).ToQuat(), At).GetRelativeTransform(RefMesh(Pose, Chest)) * R.At(Chest);
		};
		const int32 S = InHand == ECalyxWeapon::Bow ? 0 : 1;
		const FTransform Back = OnBack(InHand), Now(Held.GetRotation(), PalmOf(S));
		if (Grip[S].IsValid()) R.Set(Grip[S], FTransform(FQuat::Slerp(Now.GetRotation(), Back.GetRotation(), Over), FMath::Lerp(Now.GetLocation(), Back.GetLocation(), (double)Over)));
	}
	else if (Tool)
	{
		const float W = Holds == 1 ? Rescue.Arms : 0.f;
		if (Grip[1].IsValid()) R.Set(Grip[1], FTransform(FQuat::Slerp(Held.GetRotation(), Prop, W), PalmOf(1) + GripShift + PropAt * W));
	}
	else
	{
		if (Grip[0].IsValid() && (!bSpear || (bOld && Fight[0].bKit))) R.Set(Grip[0], Follow(bSpear ? HangingBow() : Held, Limbs2, 1, 0));
		if (Grip[1].IsValid() && (bSpear || (bOld && Fight[0].bKit))) R.Set(Grip[1], Follow(bSpear ? Held : SpearInFist(), Shaft2, 0, 1));
	}
	const bool bBowHand = In.Held == ECalyxWeapon::Bow;
	Close(1, bBowHand ? Hook : Fist, Closed[1], !bBowHand);
	Close(0, bBowHand ? Handle : Fist, Closed[0], true);
	if (Pointing > 0) Close(0, Straight, Pointing, false, 0); // the index finger again
	for (int32 S = 0; S < 2; ++S)
	{
		const FVector Is = R.At(Leg[S][3]).GetLocation();
		SeenSpeed[S] = Dt > 1e-4f ? ((Is - SeenBall[S]) / Dt).GetClampedToMaxSize(1500.) : FVector::ZeroVector;
		SeenBall[S] = Is;
	}
	Report.Twist = Twist.X;
	Report.Lean = Amount * 13.f;
}

/**
 * How much fuller or slimmer each bone carries what is skinned to it, across its length: fore and aft, then side to side.
 * A name that ends in _ stands for both sides. Head, hands and feet keep their size, and the neck changes by little, so heads, collars and grips still fit.
 */
struct FGirthRow { const TCHAR* Bone; float SlightY, SlightZ, BroadY, BroadZ; };
static const FGirthRow GirthRows[] =
{
	{ TEXT("pelvis"),              -0.05f, -0.08f,  0.06f,  0.09f },
	{ TEXT("spine_01"),            -0.07f, -0.10f,  0.08f,  0.09f },
	{ TEXT("spine_02"),            -0.07f, -0.11f,  0.09f,  0.11f },
	{ TEXT("spine_03"),            -0.07f, -0.11f,  0.10f,  0.14f },
	{ TEXT("spine_04"),            -0.07f, -0.11f,  0.10f,  0.14f },
	{ TEXT("spine_05"),            -0.05f, -0.08f,  0.08f,  0.10f },
	{ TEXT("neck_01"),             -0.02f, -0.02f,  0.03f,  0.03f },
	{ TEXT("clavicle_"),           -0.07f, -0.07f,  0.10f,  0.10f },
	{ TEXT("upperarm_"),           -0.12f, -0.12f,  0.14f,  0.14f },
	{ TEXT("upperarm_twist_01_"),  -0.12f, -0.12f,  0.14f,  0.14f },
	{ TEXT("upperarm_twist_02_"),  -0.12f, -0.12f,  0.13f,  0.13f },
	{ TEXT("lowerarm_"),           -0.11f, -0.11f,  0.12f,  0.12f },
	{ TEXT("lowerarm_twist_02_"),  -0.10f, -0.10f,  0.10f,  0.10f },
	{ TEXT("lowerarm_twist_01_"),  -0.05f, -0.05f,  0.05f,  0.05f },
	{ TEXT("thigh_"),              -0.10f, -0.10f,  0.11f,  0.11f },
	{ TEXT("thigh_twist_01_"),     -0.11f, -0.11f,  0.12f,  0.12f },
	{ TEXT("thigh_twist_02_"),     -0.10f, -0.10f,  0.11f,  0.11f },
	{ TEXT("calf_"),               -0.10f, -0.10f,  0.10f,  0.10f },
	{ TEXT("calf_twist_02_"),      -0.10f, -0.10f,  0.10f,  0.10f },
	{ TEXT("calf_twist_01_"),      -0.05f, -0.05f,  0.05f,  0.05f },
};

struct FGirth { FName Bone; FVector Slight, Broad; };
static const TArray<FGirth>& Girths()
{
	static const TArray<FGirth> All = []
	{
		TArray<FGirth> Out;
		for (const FGirthRow& Row : GirthRows)
		{
			const FVector Slight(1, 1 + Row.SlightY, 1 + Row.SlightZ), Broad(1, 1 + Row.BroadY, 1 + Row.BroadZ);
			const FString Base(Row.Bone);
			if (!Base.EndsWith(TEXT("_"))) { Out.Add(FGirth{ FName(*Base), Slight, Broad }); continue; }
			Out.Add(FGirth{ FName(*(Base + TEXT("l"))), Slight, Broad });
			Out.Add(FGirth{ FName(*(Base + TEXT("r"))), Slight, Broad });
		}
		return Out;
	}();
	return All;
}

FVector CalyxGirth(FName Bone, uint8 Build)
{
	const FGirth* Found = Build == 1 ? nullptr : Girths().FindByPredicate([Bone](const FGirth& G) { return G.Bone == Bone; });
	return Found ? (Build == 0 ? Found->Slight : Found->Broad) : FVector::OneVector;
}

/**
 * The three builds. Runs last and moves no joint: every bone keeps its place, length and heading, so reach, stride, grips and footing are untouched.
 * Body, hair, cloth and armour all copy these bones and fill out together.
 */
void FCalyxAnimProxy::Fill(FCompactPose& Pose) const
{
	if (Build == 1) return;
	TArray<FVector, TInlineAllocator<160>> Size;
	Size.Init(FVector::OneVector, Pose.GetNumBones());
	const FBoneContainer& Bones = Pose.GetBoneContainer();
	for (const FGirth& G : Girths())
	{
		const int32 At = Bones.GetPoseBoneIndexForBoneName(G.Bone);
		if (At == INDEX_NONE) continue;
		const FCompactPoseBoneIndex I = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(At));
		if (I.IsValid()) Size[I.GetInt()] = Build == 0 ? G.Slight : G.Broad;
	}
	for (const FCompactPoseBoneIndex I : Pose.ForEachBoneIndex())
	{
		const FCompactPoseBoneIndex Parent = Pose.GetParentBoneIndex(I);
		const FVector Over = Parent.IsValid() ? Size[Parent.GetInt()] : FVector::OneVector; // a child takes its parent's girth off again
		Pose[I].SetTranslation(Pose[I].GetTranslation() / Over);
		Pose[I].SetScale3D(Pose[I].GetScale3D() * Size[I.GetInt()] / Over);
	}
}

#if WITH_EDITOR
static FCriticalSection PoseCostLock;
static TArray<float> PoseCosts;
FVector CalyxPoseCost()
{
	FScopeLock Lock(&PoseCostLock);
	PoseCosts.Sort();
	const int32 N = PoseCosts.Num();
	const FVector Out = N ? FVector(PoseCosts[N / 2], PoseCosts[N * 95 / 100], N) : FVector::ZeroVector;
	PoseCosts.Reset();
	return Out;
}
#endif

bool FCalyxAnimProxy::Evaluate(FPoseContext& Output)
{
#if WITH_EDITOR
	static const bool bMeasured = FString(FCommandLine::Get()).Contains(TEXT("CalyxStrideCheck="));
	const bool bCost = bMeasured && bSeeker;
	const uint64 Began = bCost ? FPlatformTime::Cycles64() : 0;
	ON_SCOPE_EXIT
	{
		if (!bCost) return;
		FScopeLock Lock(&PoseCostLock);
		PoseCosts.Add(float(FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - Began) * 1000));
	};
#endif
	Role.Step(In, Step);
	UpdateHeading(Step);
	const FTransform Capsule = In.MeshToWorld;
	CapsuleYaw = In.ActorYaw;
	Rescue.Step(Aid, In, !bAir, bFirst || FVector::DistSquared2D(Capsule.GetLocation(), LastBody) > FMath::Square(150.), Step);
	const float Behind = FRotator::NormalizeAxis(Heading.X - CapsuleYaw) * (1 - FMath::Clamp(Steady.X, 0.f, 1.f)) + Rescue.Face + Role.Turned;
	const FQuat Ease(FVector::UpVector, FMath::DegreesToRadians(Behind));
	In.MeshToWorld.SetRotation(Ease * Capsule.GetRotation());
	In.ActorYaw = FRotator::NormalizeAxis(CapsuleYaw + Behind);
	SampleLocomotion(Output);
	SampleKit(Output);
	const FVector Off = Motion ? Trail * (1 - FMath::Clamp(Steady.X, 0.f, 1.f)) * (1 - Rescue.Legs) : FVector::ZeroVector;
	In.MeshToWorld.AddToTranslation(Off);
	Shape(Output.Pose);
#if !UE_BUILD_SHIPPING
	if (bSeeker && CalyxTrial::Now.bOn) Trial.Lay(Output, CalyxTrial::Now, Step);
#endif
	if (bSeeker && Kits[0] && Kits[0]->IsNatural() && In.Held == ECalyxWeapon::Spear)
	{
		Blow.Shift = In.MeshToWorld.InverseTransformVectorNoScale(Off);
		Blow.Aim = FMath::Clamp(-FRotator::NormalizeAxis(Behind), -40.f, 40.f); // while the body still comes round
		BlowPlayer.Lay(Output, Blow, Step);
	}
	else BlowPlayer.Forget();
	FTransform& Root = Output.Pose[FCompactPoseBoneIndex(0)];
	Root = Root * FTransform(Ease); // the component still turns with the capsule
	Root.AddToTranslation(Capsule.InverseTransformVectorNoScale(Off));
	Root.NormalizeRotation();
	Fill(Output.Pose);
	In.MeshToWorld = Capsule;
	In.ActorYaw = CapsuleYaw;
	Report.StrikeEvaluated = In.AttackTime;
	Step = 0;
	return true;
}
