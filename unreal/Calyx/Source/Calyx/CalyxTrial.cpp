// Development only. Films recorded clips on the Seeker at the speed they were recorded, next to what the game does today.
//   -CalyxTrialFilm=<plan.json>   scripts/trial_film.py writes the plan, starts the game with a fixed time step and adds the captions
// The clips are in a folder of their own outside Content. It is mounted here, for this run only, as /SpearTrial/. Combat never hears of them:
// a scene either plays clips or presses the real keys, and the film goes to ffmpeg frame by frame.
#include "CalyxTrial.h"

#if !UE_BUILD_SHIPPING

#include "Animation/AnimationPoseData.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "AssetCompilingManager.h"
#include "BellowBull.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxPreferences.h"
#include "CalyxWeaponData.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "ReachMachine.h"
#include "ReachTraversal.h"
#include "ScrapHound.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealClient.h"
#include "UObject/StrongObjectPtr.h"

FCalTrialNow CalyxTrial::Now;

void FCalTrialPlayer::Lay(FPoseContext& Output, const FCalTrialNow& Now, float Dt)
{
	if (!Now.bOn) return;
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const int32 Num = Output.Pose.GetNumBones();
	auto Find = [&](const TCHAR* Name) { const int32 M = Bones.GetPoseBoneIndexForBoneName(Name); return M == INDEX_NONE ? INDEX_NONE : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(M)).GetInt(); };
	static const TCHAR* Names[5] = { TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05") };
	static const float Share[5] = { 0.35f, 0.6f, 0.82f, 1.f, 1.f }; // as in SampleKit: on the move each part of the back is nearer to the clip than the one below
	int32 Spine[5];
	for (int32 N = 0; N < 5; ++N) Spine[N] = Find(Names[N]);
	const int32 Hand = Find(TEXT("hand_r")), Hang = Find(TEXT("ik_hand_r"));
	if (Spine[0] == INDEX_NONE || Hand == INDEX_NONE || Hang == INDEX_NONE) return;

	auto Solve = [&](const FCompactPose& P, TArray<FTransform>& Out)
	{
		Out.SetNum(Num);
		for (const FCompactPoseBoneIndex B : P.ForEachBoneIndex())
		{
			const FCompactPoseBoneIndex Parent = P.GetParentBoneIndex(B);
			Out[B.GetInt()] = Parent.IsValid() ? P[B] * Out[Parent.GetInt()] : P[B];
		}
	};
	FPoseContext Own(Output);
	Own = Output;
	TArray<FTransform> OwnAt;
	Solve(Own.Pose, OwnAt);

	auto Compose = [&](FPoseContext& To, double At)
	{
		To = Own;
		if (!Now.Clip) return;
		FPoseContext Clip(Output);
		Clip.ResetToRefPose();
		FAnimationPoseData Data(Clip);
		Now.Clip->GetAnimationPose(Data, FAnimExtractContext(FMath::Clamp(At, 0., Now.Clip->GetPlayLength() - 1e-3), false, {}, false));
		Clip.Pose[FCompactPoseBoneIndex(0)] = Own.Pose[FCompactPoseBoneIndex(0)]; // the film moves her by the clip's own way
		Clip.Pose.NormalizeRotations();
		TArray<FTransform> ClipAt, NewAt;
		Solve(Clip.Pose, ClipAt);
		NewAt.SetNum(Num);
		TArray<bool> Above;
		Above.Init(false, Num);
		for (const FCompactPoseBoneIndex B : To.Pose.ForEachBoneIndex())
		{
			const int32 N = B.GetInt();
			if (!N) { NewAt[N] = To.Pose[B]; continue; }
			const int32 Parent = To.Pose.GetParentBoneIndex(B).GetInt();
			Above[N] = N == Spine[0] || Above[Parent];
			const FString Name = Bones.GetReferenceSkeleton().GetBoneName(Bones.MakeMeshPoseIndex(B).GetInt()).ToString();
			// Her right fist stays closed round the shaft, as it is today.
			const bool bFinger = Name.EndsWith(TEXT("_r")) && (Name.StartsWith(TEXT("index_")) || Name.StartsWith(TEXT("middle_")) || Name.StartsWith(TEXT("ring_")) || Name.StartsWith(TEXT("pinky_")) || Name.StartsWith(TEXT("thumb_")));
			FTransform Moving = Above[N] ? Clip.Pose[B] : Own.Pose[B];
			for (int32 S = 0; S < 5; ++S) if (N == Spine[S])
			{
				Moving = Own.Pose[B];
				Moving.SetRotation(NewAt[Parent].GetRotation().Inverse() * FQuat::Slerp(OwnAt[N].GetRotation(), ClipAt[N].GetRotation(), Share[S]));
			}
			NewAt[N] = Moving * NewAt[Parent];
			FTransform Is;
			Is.Blend(Moving, Clip.Pose[B], Now.Legs);
			if (bFinger) Is = Own.Pose[B];
			Is.NormalizeRotation();
			To.Pose[B] = Is;
		}
	};
	FPoseContext Made(Output);
	Compose(Made, Now.Time);
	const bool bNew = Now.Serial != Last;
	Last = Now.Serial;
	Inertia.Apply(Made, bNew, Now.HalfLife, Dt, [&](FPoseContext& Was, double Look) { Compose(Was, Now.Time - Look); });
	Output = Made;

	// The spear sits in the fist as the recorded weapon did.
	if (Held < 0.01f) Grip = Now.Grip;
	Held = FMath::FInterpConstantTo(Held, Now.Clip ? 1.f : 0.f, Dt, Now.Clip ? 9.f : 5.f);
	Grip = FQuat::Slerp(Grip, Now.Grip, 1 - FMath::Exp(-25 * Dt));
	TArray<FTransform> At;
	Solve(Output.Pose, At);
	FTransform Rel = OwnAt[Hang].GetRelativeTransform(OwnAt[Hand]);
	const float W = FMath::SmoothStep(0.f, 1.f, Held);
	Rel.SetRotation(FQuat::Slerp(Rel.GetRotation(), Grip, W));
	Rel.SetLocation(FMath::Lerp(Rel.GetLocation(), FVector(-8.5, 3, 0), (double)W)); // the middle of a closed right fist
	const FCompactPoseBoneIndex I(Hang);
	Output.Pose[I] = (Rel * At[Hand]).GetRelativeTransform(At[Output.Pose.GetParentBoneIndex(I).GetInt()]);
	Output.Pose[I].NormalizeRotation();
}

namespace CalyxTrialFilm
{
namespace
{
	struct FPart
	{
		TStrongObjectPtr<UAnimSequence> Clip;
		float At = 0, From = 0, To = 0, Rate = 1, Legs = 1, HalfLife = 0.06f;
		bool bShield = false, bTravel = false;
		TArray<FQuat> Grip; // one for the clip, or sixty a second
		TArray<FVector> Plate; // face and top of the shield, sixty pairs a second
	};
	struct FScene
	{
		FString Name;
		float Seconds = 2, SkillAt = 0.3f, Slow = 1;
		int32 Skill = -1;
		bool bKeep = true; // false plays it before the film begins, so that everything has loaded
		TArray<FVector2f> Primary, Secondary, Up;
		FVector2f Move = FVector2f::ZeroVector; // ahead, right
		float From = 205, Away = 400, High = 60, Look = 10, Fov = 60;
		TArray<FPart> Parts;
	};
	constexpr float Yaw = 30.f;

	struct FFilm
	{
		TArray<FScene> List;
		FString Rows = TEXT("frame,scene,t,clip,second,x,y,hx,hy,hz,tx,ty,tz,lx,ly,lz,rx,ry,rz,px,py,pz,action,age\n"), Folder;
		TWeakObjectPtr<ACameraActor> Camera;
		void* PipeIn = nullptr;
		void* PipeOut = nullptr;
		FProcHandle Coder;
		FString Ffmpeg, Video;
		FVector Focus = FVector::ZeroVector;
		float T = 0, Rest = -3, Waited = 0, NextAsk = 0;
		int32 At = 0, Frames = 0, Playing = -1;
		bool bPlaced = false, bRun = false, bPrimary = false, bSecondary = false, bSkill = false;

		bool Read(const FString& File)
		{
			FString Text;
			TSharedPtr<FJsonObject> Root;
			if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<TCHAR>::Create(Text), Root) || !Root.IsValid()) return false;
			Ffmpeg = Root->GetStringField(TEXT("ffmpeg"));
			Video = Root->GetStringField(TEXT("video"));
			Folder = FPaths::GetPath(Video);
			FString Mount;
			if (Root->TryGetStringField(TEXT("mount"), Mount)) FPackageName::RegisterMountPoint(TEXT("/SpearTrial/"), Mount / TEXT(""));
			auto Spans = [](const TSharedPtr<FJsonObject>& O, const TCHAR* Name)
			{
				TArray<FVector2f> Out;
				const TArray<TSharedPtr<FJsonValue>>* Rows2;
				if (O->TryGetArrayField(Name, Rows2)) for (const TSharedPtr<FJsonValue>& V : *Rows2) Out.Add(FVector2f(V->AsArray()[0]->AsNumber(), V->AsArray()[1]->AsNumber()));
				return Out;
			};
			for (const TSharedPtr<FJsonValue>& V : Root->GetArrayField(TEXT("scenes")))
			{
				const TSharedPtr<FJsonObject> O = V->AsObject();
				FScene& S = List.AddDefaulted_GetRef();
				S.Name = O->GetStringField(TEXT("name"));
				auto Num = [](const TSharedPtr<FJsonObject>& From, const TCHAR* Name, float& To) { double D; if (From->TryGetNumberField(Name, D)) To = D; };
				Num(O, TEXT("seconds"), S.Seconds); Num(O, TEXT("skill_at"), S.SkillAt); Num(O, TEXT("slow"), S.Slow);
				Num(O, TEXT("from"), S.From); Num(O, TEXT("away"), S.Away); Num(O, TEXT("high"), S.High); Num(O, TEXT("look"), S.Look); Num(O, TEXT("fov"), S.Fov);
				O->TryGetNumberField(TEXT("skill"), S.Skill);
				O->TryGetBoolField(TEXT("keep"), S.bKeep);
				S.Primary = Spans(O, TEXT("primary")); S.Secondary = Spans(O, TEXT("secondary")); S.Up = Spans(O, TEXT("up"));
				const TArray<TSharedPtr<FJsonValue>>* Way;
				if (O->TryGetArrayField(TEXT("move"), Way)) S.Move = FVector2f((*Way)[0]->AsNumber(), (*Way)[1]->AsNumber());
				const TArray<TSharedPtr<FJsonValue>>* Parts;
				if (!O->TryGetArrayField(TEXT("parts"), Parts)) continue;
				CalyxTrial::Now.bOn = true;
				for (const TSharedPtr<FJsonValue>& PV : *Parts)
				{
					const TSharedPtr<FJsonObject> Q = PV->AsObject();
					FPart& P = S.Parts.AddDefaulted_GetRef();
					const FString Path = Q->GetStringField(TEXT("clip"));
					P.Clip.Reset(LoadObject<UAnimSequence>(nullptr, *(Path + TEXT(".") + FPackageName::GetShortName(Path))));
					if (!P.Clip) { UE_LOG(LogCalyx, Error, TEXT("TRIAL no clip %s"), *Path); return false; }
					P.To = P.Clip->GetPlayLength();
					Num(Q, TEXT("at"), P.At); Num(Q, TEXT("from"), P.From); Num(Q, TEXT("to"), P.To); Num(Q, TEXT("rate"), P.Rate); Num(Q, TEXT("legs"), P.Legs); Num(Q, TEXT("half"), P.HalfLife);
					Q->TryGetBoolField(TEXT("shield"), P.bShield); Q->TryGetBoolField(TEXT("travel"), P.bTravel);
					for (const TSharedPtr<FJsonValue>& G : Q->GetArrayField(TEXT("grip"))) { const auto& A = G->AsArray(); P.Grip.Add(FQuat(A[0]->AsNumber(), A[1]->AsNumber(), A[2]->AsNumber(), A[3]->AsNumber()).GetNormalized()); }
					const TArray<TSharedPtr<FJsonValue>>* Plate;
					if (Q->TryGetArrayField(TEXT("plate"), Plate)) for (const TSharedPtr<FJsonValue>& V2 : *Plate)
					{
						const auto& A = V2->AsArray();
						for (int32 K = 0; K < 6; K += 3) P.Plate.Add(FVector(A[K]->AsNumber(), A[K + 1]->AsNumber(), A[K + 2]->AsNumber()));
					}
					if (!P.Grip.Num()) return false;
				}
			}
			return List.Num() > 0;
		}

		void Take(int32 W, int32 H, const TArray<FColor>& Colors)
		{
			if (!Coder.IsValid())
			{
				FPlatformProcess::CreatePipe(PipeIn, PipeOut, true);
				const FString Args = FString::Printf(TEXT("-y -loglevel error -f rawvideo -pix_fmt bgra -s %dx%d -r 60 -i - -an -c:v libx264 -preset fast -crf 14 -pix_fmt yuv420p \"%s\""), W, H, *Video);
				Coder = FPlatformProcess::CreateProc(*Ffmpeg, *Args, false, true, true, nullptr, 0, nullptr, nullptr, PipeIn);
			}
			const uint8* Data = (const uint8*)Colors.GetData();
			for (int32 Left = Colors.Num() * 4; Left > 0;)
			{
				int32 Done = 0;
				if (!FPlatformProcess::WritePipe(PipeOut, Data, Left, &Done) || Done <= 0) { UE_LOG(LogCalyx, Error, TEXT("TRIAL ffmpeg takes no more")); return; }
				Data += Done;
				Left -= Done;
			}
			++Frames;
		}

		bool End(bool bPassed, const FString& Why)
		{
			FPlatformProcess::ClosePipe(PipeIn, PipeOut);
			if (Coder.IsValid()) FPlatformProcess::WaitForProc(Coder);
			FFileHelper::SaveStringToFile(Rows, *(Folder / TEXT("frames.csv")));
			UE_LOG(LogCalyx, Display, TEXT("TRIAL %s %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"), *Why);
			FPlatformMisc::RequestExit(false);
			return false;
		}

		/** A teleport forgets how she moved, and the picture then smears. So only a new scene is one. */
		void Put(ACalyxCharacter& Me, const FVector2D& Flat, ETeleportType How = ETeleportType::TeleportPhysics)
		{
			Me.SetActorLocationAndRotation(FVector(Flat, ReachTraversal::SurfaceZ(Flat) + 92.0), FRotator(0, Yaw, 0), false, nullptr, How);
		}

		void Second(APlayerController& PC, bool bDown)
		{
			bSecondary = bDown;
			PC.InputKey(FInputKeyEventArgs::CreateSimulated(CalyxPrefs::Get(PC.GetWorld()).Key(ECalBind::Aim), bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
		}

		/** The clip of this moment, and the way it goes. */
		void Play(ACalyxCharacter& Me, const FScene& S, float Dt)
		{
			FCalTrialNow& N = CalyxTrial::Now;
			int32 Is = -1;
			for (int32 P = 0; P < S.Parts.Num(); ++P) if (bRun && T >= S.Parts[P].At && T < S.Parts[P].At + (S.Parts[P].To - S.Parts[P].From) / S.Parts[P].Rate) Is = P;
			if (Is != Playing) { Playing = Is; ++N.Serial; N.HalfLife = Is >= 0 ? S.Parts[Is].HalfLife : 0.09f; N.Clip = nullptr; }
			N.bUp = false;
			for (const FVector2f& U : S.Up) N.bUp |= bRun && T >= U.X && T < U.Y;
			N.bShield = Is >= 0 && S.Parts[Is].bShield;
			if (Is < 0) return;
			const FPart& P = S.Parts[Is];
			const float Was = P.From + FMath::Max(T - Dt - P.At, 0.f) * P.Rate;
			N.Clip = P.Clip.Get();
			N.Time = P.From + (T - P.At) * P.Rate;
			N.Legs = P.Legs;
			N.Grip = P.Grip[FMath::Clamp(FMath::RoundToInt(N.Time * 60), 0, P.Grip.Num() - 1)];
			const int32 Pair = FMath::Clamp(FMath::RoundToInt(N.Time * 60), 0, P.Plate.Num() / 2 - 1) * 2;
			N.Face = P.Plate.Num() ? P.Plate[Pair] : FVector::ZeroVector;
			N.Top = P.Plate.Num() ? P.Plate[Pair + 1] : FVector::ZeroVector;
			N.bUp = true;
			if (P.bTravel && P.Legs > 0.5f)
			{
				const FVector Way = Me.GetMesh()->GetComponentQuat().RotateVector(P.Clip->ExtractRootMotionFromRange(Was, N.Time, FAnimExtractContext()).GetTranslation());
				if (Way.SizeSquared2D() > 1e-4) Put(Me, FVector2D(Me.GetActorLocation() + Way), ETeleportType::None);
			}
		}

		void Write(const ACalyxCharacter& Me, const FScene& S)
		{
			const USkeletalMeshComponent* M = Me.GetMesh();
			const FTransform Own = M->GetComponentTransform();
			const FVector Here = Me.GetActorLocation();
			Rows += FString::Printf(TEXT("%d,%s,%.4f,%s,%.4f,%.2f,%.2f"), Frames, *S.Name, T, CalyxTrial::Now.Clip ? *CalyxTrial::Now.Clip->GetName() : TEXT("-"), CalyxTrial::Now.Time, Here.X, Here.Y);
			auto Put3 = [&](const FVector& V) { Rows += FString::Printf(TEXT(",%.2f,%.2f,%.2f"), V.X, V.Y, V.Z); };
			Put3(Own.InverseTransformPosition(M->GetSocketLocation(TEXT("hand_r"))));
			Put3(Own.InverseTransformPosition(M->GetSocketTransform(TEXT("ik_hand_r")).TransformPosition(FVector(126.7, 0, 0)))); // the point of the spear
			Put3(M->GetSocketLocation(TEXT("ball_l")));
			Put3(M->GetSocketLocation(TEXT("ball_r")));
			Put3(Own.InverseTransformPosition(M->GetSocketLocation(TEXT("pelvis"))));
			Rows += FString::Printf(TEXT(",%d,%.4f\n"), (int32)Me.PoseInput.Action, Me.PoseInput.ActionAge);
		}

		bool Tick(float Dt)
		{
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts()) if (Context.WorldType == EWorldType::Game) World = Context.World();
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			ACalyxCharacter* Me = PC ? Cast<ACalyxCharacter>(PC->GetPawn()) : nullptr;
			if (!Me) return true;
			Waited += Dt;
			if (Waited > 400) return End(false, TEXT("took too long"));
			const FVector2D Mark(-850, 250); // the flat lane of the movement check
			if (!bPlaced)
			{
				bPlaced = true;
				Me->SetCanBeDamaged(false);
				if (AHUD* Hud = PC->GetHUD()) Hud->bShowHUD = false;
				Put(*Me, Mark);
				Camera = World->SpawnActor<ACameraActor>();
				Camera->GetCameraComponent()->bConstrainAspectRatio = false;
			}
			auto Clear = [World](auto* Kind) { for (TActorIterator<std::remove_pointer_t<decltype(Kind)>> It(World); It; ++It) It->Destroy(); };
			Clear((AReachMachine*)nullptr);
			Clear((AScrapHound*)nullptr);
			Clear((ABellowBull*)nullptr);
			if (!bRun && FAssetCompilingManager::Get().GetNumRemainingAssets() > 0) return true;
			const FScene& S = List[At];
			const FVector Want = Me->GetActorLocation() + Me->GetVelocity() * Dt;
			Focus = bRun ? FMath::Lerp(Focus, Want, 1 - FMath::Exp(-9 * Dt)) + Me->GetVelocity() * (Dt * FMath::Exp(-9 * Dt)) : Want; // a jerk of the body is not one of the camera
			const FVector Eye = Focus + FRotator(0, Yaw + S.From, 0).Vector() * S.Away + FVector(0, 0, S.High), Seen = Focus + FVector(0, 0, S.Look);
			Camera->SetActorLocationAndRotation(Eye, (Seen - Eye).Rotation());
			Camera->GetCameraComponent()->SetFieldOfView(S.Fov);
			if (PC->GetViewTarget() != Camera.Get()) PC->SetViewTarget(Camera.Get());
			PC->SetControlRotation(FRotator(-4, Yaw, 0));
			if (!bRun)
			{
				Play(*Me, S, Dt);
				if (Me->PoseInput.Held != ECalyxWeapon::Spear) { if (Waited > NextAsk) { Me->Combat->RequestSwap(); NextAsk = Waited + 1.5f; } return true; }
				Rest += Dt;
				if (Rest < 0.8f || (S.Skill >= 0 && Me->Combat->CooldownLeft(CalyxWeapons::Skill(ECalyxWeapon::Spear, S.Skill)) > 0)) return true;
				bRun = true;
				bSkill = false;
				T = 0;
			}
			Write(*Me, S);
			auto Held = [this](const TArray<FVector2f>& Keys) { for (const FVector2f& K : Keys) if (T >= K.X && T < K.Y) return true; return false; };
			if (Held(S.Primary) != bPrimary) { bPrimary = !bPrimary; bPrimary ? Me->Combat->PrimaryPressed() : Me->Combat->PrimaryReleased(); }
			if (Held(S.Secondary) != bSecondary) Second(*PC, !bSecondary);
			if (S.Skill >= 0 && !bSkill && T >= S.SkillAt) { bSkill = true; Me->Combat->SkillPressed(S.Skill); }
			Play(*Me, S, Dt);
			const FVector Way = FRotator(0, Yaw, 0).RotateVector(FVector(S.Move.X, S.Move.Y, 0));
			if (!Way.IsNearlyZero()) Me->AddMovementInput(Way, CalyxTrial::Now.Clip ? S.Slow : 1.f);
			if (S.bKeep) FScreenshotRequest::RequestScreenshot(Folder / TEXT("frame.png"), false, false);
			T += Dt;
			if (T < S.Seconds) return true;
			if (bPrimary) { bPrimary = false; Me->Combat->PrimaryReleased(); }
			if (bSecondary) Second(*PC, false);
			bRun = false;
			Rest = 0;
			if (At + 1 >= List.Num()) return End(Frames > 0, FString::Printf(TEXT("%d scenes, %d frames"), List.Num(), Frames));
			++At;
			Me->GetCharacterMovement()->StopMovementImmediately();
			Put(*Me, Mark);
			return true;
		}
	};

	const struct FFilmStart
	{
		FFilmStart()
		{
			FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
			{
				FString Plan;
				if (!FParse::Value(FCommandLine::Get(), TEXT("-CalyxTrialFilm="), Plan) || Plan.IsEmpty()) return;
				TSharedRef<FFilm> Film = MakeShared<FFilm>();
				if (!Film->Read(Plan)) { UE_LOG(LogCalyx, Error, TEXT("TRIAL FAIL the plan could not be read")); FPlatformMisc::RequestExit(false); return; }
				UGameViewportClient::OnScreenshotCaptured().AddLambda([Film](int32 W, int32 H, const TArray<FColor>& Colors) { Film->Take(W, H, Colors); });
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Film](float Dt) { return Film->Tick(Dt); }));
			});
		}
	} FilmStart;
}
}

#endif
