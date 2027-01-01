#include "CalyxFooting.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Calyx.h"
#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "Components/BoxComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"

static TAutoConsoleVariable<int32> CVarFooting(TEXT("calyx.Footing"), 1, TEXT("Fit feet and hips to slopes and steps. 2 also draws the traces."));

namespace CalyxFooting
{
constexpr double UpReach = 50; // a little over the 45 cm a Seeker can step

FName TreadTag()
{
	static const FName Tag(TEXT("CalyxTreads44"));
	return Tag;
}

float Nearness(const AActor& Who)
{
	if (CVarFooting.GetValueOnGameThread() == 0 || !FApp::CanEverRender() || Who.IsNetMode(NM_DedicatedServer)) return 0;
	const UWorld* World = Who.GetWorld();
	const APlayerController* Viewer = World ? World->GetFirstPlayerController() : nullptr;
	if (!Viewer || !Viewer->PlayerCameraManager || !Who.WasRecentlyRendered(0.25f)) return 0;
	return 1 - FMath::SmoothStep(1800.f, 2400.f, (float)FVector::Dist(Viewer->PlayerCameraManager->GetCameraLocation(), Who.GetActorLocation()));
}

/** The smooth incline runs through the middle of every tread, so the tread can be worked out from the incline alone. */
static bool OnTread(const UPrimitiveComponent& Incline, FVector& P)
{
	const UBoxComponent* Box = Cast<UBoxComponent>(&Incline);
	if (!Box) return false;
	constexpr double Going = 44;
	const FTransform& T = Box->GetComponentTransform();
	const FVector Half = Box->GetScaledBoxExtent(), X = T.GetUnitAxis(EAxis::X), Y = T.GetUnitAxis(EAxis::Y);
	const bool bX = FMath::Abs(X.Z) > FMath::Abs(Y.Z);
	FVector Uphill = bX ? X : Y;
	if (Uphill.Z < 0) Uphill = -Uphill;
	const double Level = Uphill.Size2D();
	if (Level < 0.5 || Uphill.Z < 0.1) return false;
	const FVector Head = T.GetLocation() + Uphill * (bX ? Half.X : Half.Y) + T.GetUnitAxis(EAxis::Z) * Half.Z;
	const double Down = ((Head.X - P.X) * Uphill.X + (Head.Y - P.Y) * Uphill.Y) / Level;
	P.Z = Down < 0 ? Head.Z : Head.Z - Going * Uphill.Z / Level * (FMath::FloorToDouble(Down / Going) + 0.5);
	return true;
}

static bool Trace(const AActor& Who, const FVector2D& Foot, double BodyZ, double Down, FVector& At, FVector& Normal)
{
	// Only things that never move and that stop a hunter. Creatures, other players and camera blockers are not ground.
	static const FCollisionResponseParams Ground = [] { FCollisionResponseParams R(ECR_Ignore); R.CollisionResponse.SetResponse(ECC_WorldStatic, ECR_Block); return R; }();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxFeet), false, &Who);
	FHitResult Hit;
	const FVector From(Foot, BodyZ + UpReach), To(Foot, BodyZ - Down);
	bool bGood = Who.GetWorld()->LineTraceSingleByChannel(Hit, From, To, ECC_Pawn, Params, Ground) && !Hit.bStartPenetrating && Hit.ImpactNormal.Z > 0.69;
	const UPrimitiveComponent* On = Hit.GetComponent();
	if (bGood && On)
	{
		At = Hit.ImpactPoint;
		Normal = Hit.ImpactNormal;
		if (On->ComponentHasTag(TreadTag()) && OnTread(*On, At)) Normal = FVector::UpVector;
		// Boulders and walls that a hunter may not step on are not worth reaching for either.
		if (At.Z - BodyZ > 10 && On->CanCharacterStepUpOn == ECB_No) bGood = false;
	}
#if ENABLE_DRAW_DEBUG
	if (CVarFooting.GetValueOnGameThread() > 1)
	{
		DrawDebugLine(Who.GetWorld(), From, bGood ? At : To, bGood ? FColor::Green : FColor::Red, false, 0);
		if (bGood) DrawDebugLine(Who.GetWorld(), At, At + Normal * 15, FColor::Cyan, false, 0);
	}
#endif
	return bGood && On;
}

FFootGround Find(const AActor& Who, const FVector2D& Foot, const FVector2D& Reach, double BodyZ, double Down)
{
	FFootGround G;
	FVector Normal;
	G.bHit = Trace(Who, Foot, BodyZ, Down, G.At, Normal);
	if (!G.bHit) return G;
	G.Grade = FVector2D(-Normal.X, -Normal.Y) / Normal.Z;
	FVector Next;
	if (!Reach.IsNearlyZero(1.) && Trace(Who, Foot + Reach, BodyZ, Down, Next, Normal))
		G.Ahead = (float)FMath::Clamp(Next.Z - (G.At.Z + (G.Grade | Reach)) - 2., 0., 45.); // a plain slope gives nothing
	return G;
}

/** Reads the leg chains straight from the clip, with the root held still as the pose does. */
static bool Measure(const UAnimSequence& Clip, int32 Direction, FClipMarkers& Out)
{
	const USkeleton* Skeleton = Clip.GetSkeleton();
	if (!Skeleton) return false;
	const FReferenceSkeleton& Ref = Skeleton->GetReferenceSkeleton();
	const TArray<FTransform>& Rest = Skeleton->GetRefLocalPoses();
	const double Length = Clip.GetPlayLength();
	const int32 N = FMath::Clamp(FMath::RoundToInt(Length * 30), 24, 120), Pelvis = Ref.FindBoneIndex(TEXT("pelvis"));
	if (Pelvis == INDEX_NONE || Length < 0.2) return false;
	auto Where = [&](int32 Bone, double Time)
	{
		FTransform At = FTransform::Identity;
		for (int32 B = Bone; B != INDEX_NONE; B = Ref.GetParentIndex(B))
		{
			FTransform Local = Rest[B];
			if (B > 0) Clip.GetBoneTransform(Local, FSkeletonPoseBoneIndex(B), FAnimExtractContext(Time), false);
			At = At * Local;
		}
		return At.GetLocation();
	};
	const float Angle = Direction * UE_PI / 4;
	const FVector Travel(-FMath::Sin(Angle), FMath::Cos(Angle), 0);
	TArray<double, TInlineAllocator<120>> Hips;
	for (int32 I = 0; I < N; ++I) Hips.Add(Where(Pelvis, Length * I / N) | Travel);

	double Slide = 0; // how fast a standing foot is carried back, in cm per sample
	int32 Count[2] = {}, Slides = 0;
	for (int32 S = 0; S < 2; ++S)
	{
		const int32 Ball = Ref.FindBoneIndex(S ? TEXT("ball_r") : TEXT("ball_l"));
		if (Ball == INDEX_NONE) return false;
		TArray<double, TInlineAllocator<120>> Along, High;
		double Low = 1e9, Front = -1e9, Back = 1e9;
		for (int32 I = 0; I < N; ++I)
		{
			const FVector P = Where(Ball, Length * I / N);
			Along.Add(P | Travel);
			High.Add(P.Z);
			Low = FMath::Min(Low, P.Z);
			Front = FMath::Max(Front, Along[I] - Hips[I]);
			Back = FMath::Min(Back, Along[I] - Hips[I]);
		}
		const double Middle = (Front + Back) / 2;
		float* Marks = S ? Out.R : Out.L;
		for (int32 I = 0; I < N; ++I)
		{
			const int32 J = (I + 1) % N;
			const double A = Along[I] - Hips[I] - Middle, B = Along[J] - Hips[J] - Middle;
			if (A <= 0 || B > 0 || High[I] > Low + 6) continue;
			const float T = (float)((I + A / (A - B)) / N);
			const float Apart = (float)(0.3 / Length);
			if (Count[S] && (T - Marks[Count[S] - 1] < Apart || Marks[0] + 1 - T < Apart)) continue; // a wobble, not another step
			if (Count[S] == 4) return false;
			Marks[Count[S]++] = T;
			const int32 K = FMath::Max(FMath::RoundToInt(0.06 / Length * N), 1);
			Slide += (Along[(I - K + N) % N] - Along[(J + K) % N]) / (2 * K + 1);
			++Slides;
		}
	}
	if (Count[0] != Count[1] || Count[0] == 0) return false;
	Out.Speed = (float)(Slide / Slides * N / Length);
	Out.Stride = Out.Speed * (float)Length / Count[0];
	if (Out.Stride < 60 || Out.Stride > 320 || Out.Speed < 60 || Out.Speed > 400) return false;
	Out.Cycles = Count[0];
	return true;
}

const FClipMarkers* WalkMarkers(TConstArrayView<const UAnimSequence*> Clips)
{
	check(IsInGameThread());
	static FClipMarkers Table[16];
	static bool bMeasured = false;
	if (!bMeasured && Clips.Num() == 16)
	{
		bMeasured = true;
		int32 Good = 0;
		for (int32 I = 0; I < 16; ++I)
		{
			FClipMarkers M;
			if (Clips[I] && Measure(*Clips[I], I % 8, M)) { Table[I] = M; ++Good; }
			else UE_LOG(LogCalyx, Warning, TEXT("Walk gait: no usable steps in %s. That direction keeps the slowed jog."), *GetNameSafe(Clips[I]));
		}
		UE_LOG(LogCalyx, Display, TEXT("Walk gait: %d of 16 clips. Forward %.0f cm a stride at %.0f cm/s, with a weapon up %.0f at %.0f"), Good, Table[0].Stride, Table[0].Speed, Table[8].Stride, Table[8].Speed);
	}
	return Table;
}
}
