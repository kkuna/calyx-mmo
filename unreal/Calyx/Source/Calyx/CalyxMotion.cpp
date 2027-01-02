#include "CalyxMotion.h"
#include "Animation/AnimationPoseData.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Calyx.h"
#include "Misc/App.h"
#include "UObject/StrongObjectPtr.h"

bool UCalyxMotionSet::IsReady() const
{
	return Clips.Num() > 0 && Index.Num() == Clips.Num() && Mean.Num() == Width && Scale.Num() == Width && Features.Num() > 0 && Move.Num() == Down.Num()
		&& !Clips.Contains(nullptr);
}

static const TCHAR* MotionAsset = TEXT("/Game/Hunt/LocalMotion/DA_SeekerMotion");
static bool MotionShown() { return !IsRunningDedicatedServer() && FApp::CanEverRender(); }

static TStrongObjectPtr<UCalyxMotionSet> LoadedMotion;

void UCalyxMotionSet::Preload()
{
	check(IsInGameThread());
	static bool bAsked = false;
	if (bAsked || !MotionShown()) return;
	bAsked = true;
	if (!FPackageName::DoesPackageExist(MotionAsset))
	{
		UE_LOG(LogCalyx, Display, TEXT("Motion: the captured clips are not here, so the Seeker keeps the older movement. See scripts/motion_import.py"));
		return;
	}
	const double Began = FPlatformTime::Seconds();
	LoadPackageAsync(MotionAsset, FLoadPackageAsyncDelegate::CreateLambda([Began](const FName&, UPackage* Package, EAsyncLoadingResult::Type)
	{
		UCalyxMotionSet* Set = Package ? FindObject<UCalyxMotionSet>(Package, TEXT("DA_SeekerMotion")) : nullptr;
		if (!Set || !Set->IsReady())
		{
			UE_LOG(LogCalyx, Warning, TEXT("Motion: the captured clips did not load, so the Seeker keeps the older movement. Run scripts/motion_import.py again"));
			return;
		}
		LoadedMotion.Reset(Set);
		UE_LOG(LogCalyx, Display, TEXT("Motion: %d captured clips, %d frames to choose from, ready after %.0f ms in the background"), Set->Clips.Num(), Set->Features.Num() / Width, (FPlatformTime::Seconds() - Began) * 1000);
	}));
}

const UCalyxMotionSet* UCalyxMotionSet::Get()
{
	Preload();
	return LoadedMotion.Get();
}

float UCalyxMotionSet::Length(int32 Clip) const { return Index[Clip].Count / float(Rate); }

int32 UCalyxMotionSet::FrameAt(int32 Clip, float Time) const
{
	const FCalMotionClip& C = Index[Clip];
	const int32 N = FMath::RoundToInt(Time * Rate);
	return C.First + (C.bLoop ? ((N % C.Count) + C.Count) % C.Count : FMath::Clamp(N, 0, C.Count - 1));
}

const float* UCalyxMotionSet::FeatureAt(int32 Clip, float Time) const { return &Features[FrameAt(Clip, Time) / Skip * Width]; }

float UCalyxMotionSet::Cost(const float* Want, const float* Is, float PathWeight) const
{
	const VectorRegister4Float One = VectorOneFloat(), Path4 = VectorSetFloat1(PathWeight), Mixed = MakeVectorRegisterFloat(1.f, 1.f, PathWeight, PathWeight);
	VectorRegister4Float Sum = VectorZeroFloat();
	for (int32 N = 0; N < Width; N += 4)
	{
		const VectorRegister4Float D = VectorMultiply(VectorSubtract(VectorLoad(Want + N), VectorLoad(Is + N)), N < 12 ? One : N == 12 ? Mixed : Path4);
		Sum = VectorMultiplyAdd(D, D, Sum);
	}
	return VectorGetComponent(VectorDot4(Sum, VectorOneFloat()), 0);
}

UCalyxMotionSet::FFound UCalyxMotionSet::Search(const float* Want, uint32 Kinds, float Around, int32 NotClip, float NotTime, bool bHeavy, float PathWeight, float Passing, bool bStays) const
{
	FFound Best;
	for (int32 C = 0; C < Index.Num(); ++C)
	{
		const FCalMotionClip& Clip = Index[C];
		if (!(Kinds & CalBit(Clip.Kind))) continue;
		if (Around >= 0 && Clip.bHeavy != bHeavy) continue;
		if (Around >= 0 && Clip.Kind == ECalMotionKind::Land && Clip.bStays != bStays) continue; // a landing that walks on would walk on the spot
		// Nothing is entered so late that it is over again at once. Standing still is the exception: a stop may be joined at its end.
		const int32 Tail = Clip.bLoop ? 0 : Clip.Kind == ECalMotionKind::Stop || Clip.Kind == ECalMotionKind::Turn ? Rate / 10 : Rate / 3;
		int32 From = 0, To = Clip.Count - Tail;
		if (Around >= 0) { From = FMath::RoundToInt(Clip.Event * Rate); To = FMath::Min(Clip.Count, From + FMath::Max(FMath::RoundToInt(Around * Rate), 2)); }
		else if (Clip.Kind == ECalMotionKind::Land) From = FMath::RoundToInt((Clip.Event + 0.15f) * Rate);
		for (int32 F = Align(Clip.First + From, Skip); F < Clip.First + To; F += Skip)
		{
			const float Time = (F - Clip.First) / float(Rate);
			if (C == NotClip && FMath::Abs(Time - NotTime) < 0.25f) continue;
			const float Is = Cost(Want, &Features[F / Skip * Width], PathWeight) + (Clip.bLoop ? 0.f : Passing);
			if (Is < Best.Cost) { Best.Cost = Is; Best.Clip = C; Best.Time = Time; }
		}
	}
	return Best;
}

FString UCalyxMotionSet::Measure()
{
#if WITH_EDITOR
	Index.Reset(); Move.Reset(); Down.Reset(); Features.Reset();
	Mean.Init(0, Width);
	Scale.Init(0, Width);
	Clips.RemoveAll([](const TObjectPtr<UAnimSequence>& C) { return !C || C->GetPlayLength() < 0.2; });
	if (!Clips.Num()) return TEXT("no clip to measure");
	TArray<float> Raw;
	for (const TObjectPtr<UAnimSequence>& Seq : Clips)
	{
		const USkeleton* Skeleton = Seq->GetSkeleton();
		const FReferenceSkeleton& Ref = Skeleton->GetReferenceSkeleton();
		const TArray<FTransform>& Rest = Skeleton->GetRefLocalPoses();
		const FString Name = Seq->GetName();
		const double Length = Seq->GetPlayLength();
		FCalMotionClip C;
		C.Kind = Name.Contains(TEXT("Rifle_Idle")) ? ECalMotionKind::Ready : Name.Contains(TEXT("Stand_Idle_Break")) ? ECalMotionKind::Break : Name.Contains(TEXT("Stand_Idle")) ? ECalMotionKind::Stand
			: Name.Contains(TEXT("Stand_Turn")) ? ECalMotionKind::Turn : Name.Contains(TEXT("Loop_Fall")) ? ECalMotionKind::Fall : Name.Contains(TEXT("_Land_")) ? ECalMotionKind::Land
			: Name.StartsWith(TEXT("Jump")) ? ECalMotionKind::Leap : Name.Contains(TEXT("_Stop_")) ? ECalMotionKind::Stop : ECalMotionKind::Go;
		C.bLoop = Name.Contains(TEXT("_Loop")) || C.Kind == ECalMotionKind::Ready || C.Kind == ECalMotionKind::Stand;
		C.bHeavy = Name.Contains(TEXT("Heavy")) || Name.Contains(TEXT("_Off_"));
		C.First = Move.Num();
		C.Count = C.bLoop ? FMath::RoundToInt(Length * Rate) : FMath::FloorToInt(Length * Rate) + 1;
		C.Count -= C.Count % Skip; // so that searchable frames line up over all clips
		auto Bone = [&](int32 B, double Time)
		{
			FTransform Local = Rest[B];
			Seq->GetBoneTransform(Local, FSkeletonPoseBoneIndex(B), FAnimExtractContext(FMath::Clamp(Time, 0., Length)), true);
			return Local;
		};
		auto Root = [&](double Time)
		{
			if (C.Kind == ECalMotionKind::Ready) return FTransform::Identity;
			auto At = [&](double T) { FTransform R = Bone(0, T); R.SetScale3D(FVector::OneVector); return R; };
			FTransform Extra = FTransform::Identity;
			if (C.bLoop)
			{
				const FTransform Round = At(0).Inverse() * At(Length); // what one time round adds
				while (Time >= Length) { Time -= Length; Extra = Extra * Round; }
				return At(Time) * Extra;
			}
			if (Time > Length)
			{
				FTransform End = At(Length);
				End.AddToTranslation((At(Length).GetLocation() - At(Length - 0.1).GetLocation()) * 10 * (Time - Length));
				return End;
			}
			if (Time < 0)
			{
				FTransform Start = At(0);
				Start.AddToTranslation((At(0.1).GetLocation() - At(0).GetLocation()) * 10 * Time);
				return Start;
			}
			return At(Time);
		};
		auto InRoot = [&](int32 B, double Time)
		{
			if (C.bLoop) Time = FMath::Fmod(Time + Length, Length);
			FTransform At = FTransform::Identity;
			for (; B > 0; B = Ref.GetParentIndex(B)) At = At * Bone(B, Time);
			return At.GetLocation();
		};
		const int32 Ball[2] = { Ref.FindBoneIndex(TEXT("ball_l")), Ref.FindBoneIndex(TEXT("ball_r")) }, Pelvis = Ref.FindBoneIndex(TEXT("pelvis"));
		const double Dt = 1. / Rate;
		// Two frames more at each end than are kept, for speeds.
		TArray<FTransform> Roots;
		TArray<FVector> Feet[2], Hips;
		const int32 Span = C.Count + FMath::CeilToInt(Ahead[2] * Rate) + 4;
		for (int32 N = -2; N < Span; ++N)
		{
			const double T = N * Dt;
			Roots.Add(N < 0 && C.bLoop ? Root(Length + T) * (Root(0).Inverse() * Root(Length)).Inverse() : Root(T));
			if (N >= C.Count + 4) continue;
			const double Inside = C.bLoop ? T : FMath::Clamp(T, 0., Length);
			for (int32 S = 0; S < 2; ++S) Feet[S].Add(Roots.Last().TransformPosition(InRoot(Ball[S], Inside)));
			Hips.Add(Roots.Last().TransformPosition(InRoot(Pelvis, Inside)));
		}
		auto Speed = [Dt](const TArray<FVector>& P, int32 N) { return (P[N + 3] - P[N + 1]) / (2 * Dt); }; // P starts two frames early
		double Floor[2] = { 1e9, 1e9 };
		for (int32 S = 0; S < 2; ++S)
			for (int32 N = 0; N < C.Count; ++N)
				if (C.Kind != ECalMotionKind::Leap || N < 12) Floor[S] = FMath::Min(Floor[S], Feet[S][N + 2].Z);
		TArray<uint8> Flags;
		for (int32 N = 0; N < C.Count; ++N)
		{
			uint8 Flag = 0;
			const double Still = 65 + 0.2 * ((Roots[N + 3].GetLocation() - Roots[N + 1].GetLocation()) / (2 * Dt)).Size2D(); // a running foot never quite stands
			for (int32 S = 0; S < 2; ++S)
				if (C.Kind != ECalMotionKind::Fall && Feet[S][N + 2].Z < Floor[S] + 4 && Speed(Feet[S], N).Size() < Still) Flag |= 1 << S;
			Flags.Add(Flag);
		}
		for (int32 S = 0; S < 2; ++S) // neither a flicker nor a gap of a few hundredths
			for (int32 Want = 1; Want >= 0; --Want)
				for (int32 N = 0; N < C.Count; )
				{
					int32 E = N;
					while (E < C.Count && ((Flags[E] >> S) & 1) == Want) ++E;
					if (E == N) { ++N; continue; }
					if (E - N < 3 && N > 0 && E < C.Count) for (int32 K = N; K < E; ++K) Flags[K] ^= 1 << S;
					N = E;
				}
		if (C.Kind == ECalMotionKind::Leap || C.Kind == ECalMotionKind::Land)
		{
			int32 At = 0;
			// The actor's capsule goes first and the feet push off after it, so the clip has to start where its root rises. Any later and she hangs in the air.
			if (C.Kind == ECalMotionKind::Leap) { for (int32 N = 0; N < C.Count; ++N) if (FMath::Abs(Roots[N + 2].GetLocation().Z - Roots[2].GetLocation().Z) > 1) { At = N; break; } }
			else for (int32 N = 0; N < C.Count; ++N) if (FMath::Min(Feet[0][N + 2].Z - Floor[0], Feet[1][N + 2].Z - Floor[1]) < 4) { At = N; break; }
			C.Event = At / float(Rate);
		}
		for (int32 N = 0; N < C.Count; ++N)
		{
			const FTransform& Here = Roots[N + 2];
			const FQuat Facing = FRotator(0, Here.Rotator().Yaw, 0).Quaternion();
			auto Local = [&](const FVector& V) { return Facing.UnrotateVector(V); };
			const FVector V = Local((Roots[N + 3].GetLocation() - Roots[N + 1].GetLocation()) / (2 * Dt));
			Move.Add(FVector3f((float)V.X, (float)V.Y, FRotator::NormalizeAxis(Roots[N + 3].Rotator().Yaw - Roots[N + 1].Rotator().Yaw) / float(2 * Dt)));
			Down.Add(Flags[N]);
			if (N == C.Count - 1) C.bStays = FVector2f(Move.Last().X, Move.Last().Y).Size() < 30;
			if (N % Skip) continue;
			for (int32 S = 0; S < 2; ++S) { const FVector P = Local(Feet[S][N + 2] - Here.GetLocation()); Raw.Append({ (float)P.X, (float)P.Y, (float)P.Z }); }
			for (int32 S = 0; S < 2; ++S) { const FVector P = Local(Speed(Feet[S], N)); Raw.Append({ (float)P.X, (float)P.Y, (float)P.Z }); }
			const FVector H = Local(Speed(Hips, N));
			Raw.Append({ (float)H.X, (float)H.Y });
			for (const float T : Ahead) { const FVector P = Local(Roots[N + 2 + FMath::RoundToInt(T * Rate)].GetLocation() - Here.GetLocation()); Raw.Append({ (float)P.X, (float)P.Y }); }
			for (const float T : Ahead) { const FVector P = Local(FRotator(0, Roots[N + 2 + FMath::RoundToInt(T * Rate)].Rotator().Yaw, 0).RotateVector(FVector(0, 1, 0))); Raw.Append({ (float)P.X, (float)P.Y }); }
			Raw.Append({ 0.f, 0.f });
		}
		Index.Add(C);
		for (int32 N = 0; N < C.Count; ++N) // a frame out of line with both neighbours is a fault in the clip
			for (int32 S = 0; S < 2; ++S)
				if (const double Jerk = ((Feet[S][N + 1] + Feet[S][N + 3]) / 2 - Feet[S][N + 2]).Size(); Jerk > 6)
					UE_LOG(LogCalyx, Display, TEXT("MOTION ODD %s %.3f s foot %d %.1f cm"), *Name, N * Dt, S, Jerk);
		FVector3f Sum(0, 0, 0);
		int32 On[2] = {};
		for (int32 N = C.First; N < Move.Num(); ++N) { Sum += Move[N]; On[0] += Down[N] & 1; On[1] += Down[N] >> 1; }
		Sum /= C.Count;
		UE_LOG(LogCalyx, Display, TEXT("MOTION %s kind=%d loop=%d %.2fs travel=(%.0f,%.0f) turn=%.0f first=(%.0f,%.0f) last=(%.0f,%.0f) down=%.2f,%.2f event=%.2f floor=%.1f,%.1f hips=%.0f to %.0f"), *Name, (int32)C.Kind, C.bLoop, Length,
			Sum.X, Sum.Y, Sum.Z * Length, Move[C.First].X, Move[C.First].Y, Move.Last().X, Move.Last().Y, On[0] / float(C.Count), On[1] / float(C.Count), C.Event, Floor[0], Floor[1],
			Hips[2].Z - Roots[2].GetLocation().Z, Hips[C.Count + 1].Z - Roots[C.Count + 1].GetLocation().Z);
	}
	// One scale for each group of numbers that mean the same, so that no single direction counts for more than another.
	struct FGroup { int32 From, Count; float Weight; };
	static const FGroup Groups[] = { { 0, 6, 0.75f }, { 6, 6, 1.f }, { 12, 2, 1.f }, { Pose, 6, 1.2f }, { Pose + 6, 6, 1.4f } };
	const int32 Rows = Raw.Num() / Width;
	for (int32 N = 0; N < Width; ++N)
	{
		double Sum = 0;
		for (int32 R = 0; R < Rows; ++R) Sum += Raw[R * Width + N];
		Mean[N] = float(Sum / Rows);
	}
	for (const FGroup& G : Groups)
	{
		double Spread = 0;
		for (int32 N = G.From; N < G.From + G.Count; ++N)
		{
			double Sum = 0;
			for (int32 R = 0; R < Rows; ++R) Sum += FMath::Square(Raw[R * Width + N] - Mean[N]);
			Spread += FMath::Sqrt(Sum / Rows) / G.Count;
		}
		for (int32 N = G.From; N < G.From + G.Count; ++N) Scale[N] = float(G.Weight / FMath::Max(Spread, 1e-3));
	}
	Features.SetNumUninitialized(Raw.Num());
	for (int32 I = 0; I < Raw.Num(); ++I) Features[I] = Normal(I % Width, Raw[I]);
	MarkPackageDirty();
	return FString::Printf(TEXT("%d clips, %d frames"), Clips.Num(), Rows);
#else
	return TEXT("no clip: only the editor can measure");
#endif
}

// ---------------------------------------------------------------- playing them

static void Spring(float& X, float& V, float Target, float W, float Dt) // critically damped
{
	const float J = X - Target, K = V + W * J, E = FMath::Exp(-W * Dt);
	X = Target + (J + K * Dt) * E;
	V = (V - W * K * Dt) * E;
}

/** The pose half comes from the clip that plays, the other half from where the player is going. */
void FCalMotionPlayer::Ask26(const UCalyxMotionSet& Set, const FCalMotionAsk& Ask, float* Out) const
{
	if (Clip != INDEX_NONE && !Ask.bFresh) FMemory::Memcpy(Out, Set.FeatureAt(Clip, Time), sizeof(float) * UCalyxMotionSet::Pose);
	else
	{
		for (int32 S = 0; S < 2; ++S)
			for (int32 A = 0; A < 3; ++A)
			{
				Out[S * 3 + A] = Set.Normal(S * 3 + A, (float)Ask.Foot[S][A]);
				Out[6 + S * 3 + A] = Set.Normal(6 + S * 3 + A, (float)Ask.FootSpeed[S][A]);
			}
		Out[12] = Set.Normal(12, Ask.Speed.X);
		Out[13] = Set.Normal(13, Ask.Speed.Y);
	}
	constexpr float Ease = 0.16f, EaseTurn = 0.14f; // seconds. A little slower than the capsule, which no body could follow
	for (int32 N = 0; N < 3; ++N)
	{
		const float T = UCalyxMotionSet::Ahead[N], Gone = FMath::Exp(-T / Ease);
		const FVector2f P = Ask.Want * T + (Ask.Speed - Ask.Want) * (Ease * (1 - Gone));
		const float Turn = FMath::DegreesToRadians(Ask.TurnTo * (1 - FMath::Exp(-T / EaseTurn)));
		const int32 At = UCalyxMotionSet::Pose + N * 2;
		Out[At] = Set.Normal(At, P.X);
		Out[At + 1] = Set.Normal(At + 1, P.Y);
		Out[At + 6] = Set.Normal(At + 6, -FMath::Sin(Turn));
		Out[At + 7] = Set.Normal(At + 7, FMath::Cos(Turn));
	}
	Out[26] = Out[27] = Set.Normal(26, 0);
}

void FCalMotionPlayer::Play(const UCalyxMotionSet& Set, int32 InClip, float InTime, float Half)
{
	if (InClip == INDEX_NONE) return;
	Clip = InClip;
	Time = InTime;
	HalfLife = Half;
	Age = 0;
	bNew = true;
	++Switches;
}

void FCalMotionPlayer::Step(const UCalyxMotionSet& Set, const FCalMotionAsk& Ask)
{
	const float Dt = Ask.Dt, Speed = Ask.Speed.Size();
	Age += Dt;
	Since += Dt;
	auto Kind = [&]() { return Set.Index[Clip].Kind; };
	const bool bStanding = !Ask.bWish && Speed < 25.f;
	Steady = Ask.bWish && !Ask.bAir && !Ask.bHold && FMath::Abs(Ask.TurnTo) < 20.f && FVector2f::DistSquared(Ask.Speed, Ask.Want) < FMath::Square(60.f) ? Steady + Dt : 0.f;
	const uint32 Rest = CalBit(Ask.bUp ? ECalMotionKind::Ready : ECalMotionKind::Stand);
	if (Clip == INDEX_NONE)
	{
		FeetYaw = Ask.BodyYaw;
		for (int32 C = 0; C < Set.Index.Num(); ++C) if (Set.Index[C].Kind == ECalMotionKind::Stand) { Play(Set, C, 0, 0.05f); break; }
		if (Clip == INDEX_NONE) Play(Set, 0, 0, 0.05f);
		NextBreak = 6.f + Ask.Seed % 7;
	}
	else
	{
		Time += Dt * Pace;
		if (Set.Index[Clip].bLoop) Time = FMath::Fmod(Time, Set.Length(Clip));
	}
	const bool bEnd = !Set.Index[Clip].bLoop && Time > Set.Length(Clip) - 0.12f;
	alignas(16) float Want[UCalyxMotionSet::Width];

	if (Ask.bAir)
	{
		AirTime = bWasAir ? AirTime + Dt : 0.f;
		const bool bUpThere = Kind() == ECalMotionKind::Leap || Kind() == ECalMotionKind::Fall;
		if (!bWasAir && Ask.bJump)
		{
			Ask26(Set, Ask, Want);
			const UCalyxMotionSet::FFound F = Set.Search(Want, CalBit(ECalMotionKind::Leap), 0.07f);
			Play(Set, F.Clip, F.Time, 0.05f);
		}
		else if ((!bUpThere && AirTime > 0.12f) || (Kind() == ECalMotionKind::Leap && bEnd))
			for (int32 C = 0; C < Set.Index.Num(); ++C) if (Set.Index[C].Kind == ECalMotionKind::Fall) { Play(Set, C, 0, 0.14f); break; }
		Since = 0;
	}
	else
	{
		const bool bLanded = bWasAir && AirTime > 0.2f;
		// A key, a change of mind or the end of a clip asks at once. Otherwise ten times a second is plenty.
		const bool bMind = FVector2f::DistSquared(Ask.Want, LastWant) > FMath::Square(160.f) || (bWasHold && !Ask.bHold) || (bWasAir && !bLanded);
		const bool bCalm = Kind() == ECalMotionKind::Stand || Kind() == ECalMotionKind::Ready || Kind() == ECalMotionKind::Break || Kind() == ECalMotionKind::Turn;
		if (bLanded)
		{
			Ask26(Set, Ask, Want);
			const UCalyxMotionSet::FFound F = Set.Search(Want, CalBit(ECalMotionKind::Land), 0.07f, INDEX_NONE, 0, Ask.FallSpeed > 900.f, 1, 0, !Ask.bWish);
			Play(Set, F.Clip, F.Time, 0.045f);
			Since = -0.12f;
		}
		else if (Ask.bHold) {}
		else if (bStanding && bCalm)
		{
			RestTime += Dt;
			const bool bReady = Kind() == ECalMotionKind::Ready;
			const float Lag = FRotator::NormalizeAxis(Ask.BodyYaw - FeetYaw);
			if (Kind() != ECalMotionKind::Turn && FMath::Abs(Lag) > 40.f)
			{
				// The feet are left behind. Take the turn that comes nearest to what they need.
				int32 Best = INDEX_NONE;
				float Least = 1e9f;
				for (int32 C = 0; C < Set.Index.Num(); ++C)
				{
					if (Set.Index[C].Kind != ECalMotionKind::Turn) continue;
					float Whole = 0;
					for (int32 N = 0; N < Set.Index[C].Count; ++N) Whole += Set.Move[Set.Index[C].First + N].Z / UCalyxMotionSet::Rate;
					if (FMath::Abs(Whole - Lag) < Least) { Least = FMath::Abs(Whole - Lag); Best = C; }
				}
				Play(Set, Best, 0.1f, 0.08f);
			}
			else if (bEnd || (Kind() != ECalMotionKind::Turn && bReady != Ask.bUp) || (Kind() == ECalMotionKind::Turn && Age > 0.3f && FMath::Abs(Lag) < 2.f && Contact == 3))
			{
				for (int32 C = 0; C < Set.Index.Num(); ++C) if (Rest & CalBit(Set.Index[C].Kind)) { Play(Set, C, 0, 0.16f); break; }
				RestTime = 0;
			}
			else if (Kind() == ECalMotionKind::Stand && RestTime > NextBreak)
			{
				TArray<int32, TInlineAllocator<12>> Breaks;
				for (int32 C = 0; C < Set.Index.Num(); ++C) if (Set.Index[C].Kind == ECalMotionKind::Break) Breaks.Add(C);
				const uint32 Roll = HashCombine(Ask.Seed, uint32(Switches) * 2654435761u);
				if (Breaks.Num()) Play(Set, Breaks[Roll % Breaks.Num()], 0, 0.2f);
				NextBreak = 7.f + Roll / 64 % 9;
				RestTime = 0;
			}
		}
		else if (Since > 0.1f || bEnd || bMind)
		{
			Since = 0;
			RestTime = 0;
			Ask26(Set, Ask, Want);
			const bool bSettling = bStanding && (Kind() == ECalMotionKind::Stop || (Kind() == ECalMotionKind::Land && Set.Index[Clip].bStays));
			if (bSettling && !bEnd && !Ask.bUp) {} // let a stop run out
			else
			{
				const bool bHalt = !Ask.bWish && Ask.Want.SizeSquared() < 1.f; // the key is up: only a stop will do, whatever else runs slowly for a moment
				const uint32 Kinds = bStanding ? Rest | CalBit(ECalMotionKind::Stop) : bHalt ? CalBit(ECalMotionKind::Stop) : CalBit(ECalMotionKind::Go);
				const float PathWeight = Ask.bFresh ? 0.6f : 1.f; // after a dodge the feet count for more than the way
				// Running straight on belongs to the loops. The ends of starts and turns fit as well, but each has arms of its own and is over in a second.
				const float Passing = Steady > 0.3f ? 1.f : 0.f;
				const UCalyxMotionSet::FFound F = Set.Search(Want, Kinds, -1, Clip, Time, false, PathWeight, Passing);
				// Staying costs a little less than it measures, or the body would hop between clips that are nearly the same.
				const float Now = bEnd || !(Kinds & CalBit(Kind())) ? 1e9f : Set.Cost(Want, Set.FeatureAt(Clip, Time), PathWeight) + (Set.Index[Clip].bLoop ? 0.f : Passing);
				if (F.Clip != INDEX_NONE && (F.Cost < Now * 0.72f - 0.25f) && (bMind || Age > 0.14f || bEnd)) Play(Set, F.Clip, F.Time, bMind ? 0.075f : 0.1f);
			}
		}
		AirTime = 0;
	}
	bWasAir = Ask.bAir;
	bWasHold = Ask.bHold;
	LastWant = Ask.Want;

	// Fit the clip to the ground that is really covered: a part by its rate, the rest by the length of the steps, and the direction under the hips.
	const int32 Frame = Set.FrameAt(Clip, Time);
	const FVector3f M = Set.Move[Frame];
	const float Made = FMath::Sqrt(M.X * M.X + M.Y * M.Y);
	const ECalMotionKind K = Kind();
	bLanding = K == ECalMotionKind::Land;
	bResting = K == ECalMotionKind::Stand || K == ECalMotionKind::Ready || K == ECalMotionKind::Break;
	float PaceTo = 1, StrideTo = 1;
	WarpTo = 0;
	if (K == ECalMotionKind::Go || (K == ECalMotionKind::Land && Speed > 60.f) || (K == ECalMotionKind::Stop && Ask.bWish))
	{
		const float Ratio = FMath::Max(Speed, 30.f) / FMath::Max(Made, 60.f);
		PaceTo = FMath::Clamp(FMath::Pow(Ratio, 0.6f), 0.8f, 1.35f);
		StrideTo = FMath::Clamp(Ratio / PaceTo, 0.6f, 1.3f);
		if (Speed > 80.f && Made > 60.f)
		{
			const float Apart = FRotator::NormalizeAxis(FMath::RadiansToDegrees(FMath::Atan2(Ask.Speed.Y, Ask.Speed.X) - FMath::Atan2(M.Y, M.X)));
			if (FMath::Abs(Apart) < 70.f) WarpTo = FMath::Clamp(Apart, -48.f, 48.f);
		}
	}
	else if (K == ECalMotionKind::Land) PaceTo = 1.2f;
	else if (K == ECalMotionKind::Stop) PaceTo = Speed < 60.f ? 1.25f : 1.15f;
	if (bStanding && !Ask.bAir)
	{
		// The feet keep their place while the chest follows the aim. A turning clip then brings them round.
		float Lag = FRotator::NormalizeAxis(Ask.BodyYaw - FeetYaw);
		if (K == ECalMotionKind::Turn)
		{
			float Left = 0;
			for (int32 N = Frame; N < Set.Index[Clip].First + Set.Index[Clip].Count; ++N) Left += Set.Move[N].Z / UCalyxMotionSet::Rate;
			const float Gone = M.Z * Dt * Pace, Share = FMath::Abs(Left) > 2.f ? FMath::Clamp(Gone / Left, 0.f, 1.f) : 1 - FMath::Exp(-8 * Dt);
			FeetYaw += Lag * Share;
			PaceTo = 1.35f;
		}
		else if (!bResting) FeetYaw += Lag * (1 - FMath::Exp(-10 * Dt));
		Lag = FRotator::NormalizeAxis(Ask.BodyYaw - FeetYaw);
		if (FMath::Abs(Lag) > 75.f) { FeetYaw = Ask.BodyYaw - FMath::Sign(Lag) * 75.f; Lag = FMath::Sign(Lag) * 75.f; }
		Warp = -Lag;
		WarpV = 0;
	}
	else
	{
		Spring(Warp, WarpV, WarpTo, 18.f, Dt);
		FeetYaw = Ask.BodyYaw + Warp;
	}
	Spring(Pace, PaceV, PaceTo, 30.f, Dt);
	Spring(Stride, StrideV, StrideTo, 24.f, Dt);
	Travel = FVector2f(M.X, M.Y) * (Pace * Stride);
	Contact = Ask.bAir ? 0 : Set.Down[Frame];
}

void FCalInertia::Apply(FPoseContext& Output, bool bNew, float HalfLife, float Dt, TFunctionRef<void(FPoseContext&, double)> Earlier)
{
	const int32 Num = Output.Pose.GetNumBones();
	const FCompactPoseBoneIndex Hip(FMath::Min(1, Num - 1));
	if (Last.Num() != Num)
	{
		Last.SetNum(Num); Before.SetNum(Num);
		Off.Init(FVector::ZeroVector, Num); OffV.Init(FVector::ZeroVector, Num);
		for (const FCompactPoseBoneIndex B : Output.Pose.ForEachBoneIndex()) Last[B.GetInt()] = Before[B.GetInt()] = Output.Pose[B].GetRotation();
		LastHip = BeforeHip = Output.Pose[Hip].GetTranslation();
		HipOff = HipOffV = FVector::ZeroVector;
		bNew = false;
	}
	auto Between = [](const FQuat& A, const FQuat& B) // what turns B into A
	{
		FQuat D = A * B.Inverse();
		if (D.W < 0) D = D * -1.;
		return D.ToRotationVector();
	};
	if (bNew)
	{
		// The new clip starts where the body is and with the swing it has. Both die away.
		// Both are compared where they were a frame ago. Compared now, the body would stand still for that frame.
		const double Look = FMath::Clamp(Dt, 1. / 240, 1. / 20);
		FPoseContext Was(Output);
		Earlier(Was, Look);
		for (const FCompactPoseBoneIndex B : Output.Pose.ForEachBoneIndex())
		{
			const int32 N = B.GetInt();
			const FQuat Then = Was.Pose[B].GetRotation();
			Off[N] = Between(Last[N], Then);
			const FVector Had = LastDt > 1e-4f ? Between(Last[N], Before[N]) / LastDt : FVector::ZeroVector;
			OffV[N] = (Had - Between(Output.Pose[B].GetRotation(), Then) / Look).GetClampedToMaxSize(14.);
		}
		HipOff = LastHip - Was.Pose[Hip].GetTranslation();
		HipOffV = ((LastDt > 1e-4f ? (LastHip - BeforeHip) / LastDt : FVector::ZeroVector) - (Output.Pose[Hip].GetTranslation() - Was.Pose[Hip].GetTranslation()) / Look).GetClampedToMaxSize(150.);
	}
	const double Y = 1.3863 / FMath::Max(HalfLife, 0.01f), E = FMath::Exp(-Y * Dt);
	auto Fade = [&](FVector& X, FVector& V) { const FVector J = V + X * Y; X = (X + J * Dt) * E; V = (V - J * (Y * Dt)) * E; };
	for (const FCompactPoseBoneIndex B : Output.Pose.ForEachBoneIndex())
	{
		const int32 N = B.GetInt();
		if (Off[N].SizeSquared() > 1e-7 || OffV[N].SizeSquared() > 1e-5)
		{
			Fade(Off[N], OffV[N]);
			Output.Pose[B].SetRotation((FQuat::MakeFromRotationVector(Off[N]) * Output.Pose[B].GetRotation()).GetNormalized());
		}
		else Off[N] = OffV[N] = FVector::ZeroVector;
		Before[N] = Last[N];
		Last[N] = Output.Pose[B].GetRotation();
	}
	Fade(HipOff, HipOffV);
	Output.Pose[Hip].AddToTranslation(HipOff);
	BeforeHip = LastHip;
	LastHip = Output.Pose[Hip].GetTranslation();
	LastDt = Dt;
}

void FCalMotionPlayer::Sample(const UCalyxMotionSet& Set, FPoseContext& Output, float Dt)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const FCompactPoseBoneIndex Root(0);
	auto Take = [&](FPoseContext& To, double At)
	{
		To.ResetToRefPose();
		FAnimationPoseData Data(To);
		const bool bLoop = Set.Index[Clip].bLoop;
		const double Long = Set.Clips[Clip]->GetPlayLength();
		Set.Clips[Clip]->GetAnimationPose(Data, FAnimExtractContext(bLoop ? FMath::Fmod(At, Long) : FMath::Min(At, Long - 1e-3), false, {}, bLoop));
		To.Pose[Root] = Bones.GetRefPoseTransform(Root); // movement belongs to the capsule
	};
	Take(Output, Time);
	Output.Pose.NormalizeRotations();
	Inertia.Apply(Output, bNew, HalfLife, Dt, [&](FPoseContext& Was, double Look)
	{
		const bool bEarlier = Time > Look * Pace || Set.Index[Clip].bLoop;
		Take(Was, bEarlier ? FMath::Fmod(Time - Look * Pace + Set.Length(Clip), Set.Length(Clip)) : 0.);
	});
	bNew = false;
}
