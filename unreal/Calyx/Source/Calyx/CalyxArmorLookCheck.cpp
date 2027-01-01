// Development only. Puts the salvor's helm and pauldrons on the Seeker for a look. They are not in loot, the catalogue or saves.
//   Calyx.ArmorLook helm|pauldrons|both|off   in the console of a development game: this client's own view, never replicated
//   -CalyxArmorLook=<dir>      play the poses where rigid shoulder pieces usually fail, take the pictures and leave
//   -CalyxArmorLookOnly=a,b    only these parts
//   -CalyxArmorLookBones       also write every bone of every frame to bones.csv, for scripts/salvor_check.py. Works with -nullrhi
// scripts/check_armor_look.py drives it. It needs no hook: the keys go in at the viewport, as in CalyxPilot.cpp.
#include "Calyx.h"

#if !UE_BUILD_SHIPPING

#include "CalyxCharacter.h"
#include "CalyxProfileTypes.h"
#include "ReachTraversal.h"
#include "SeekerAppearanceComponent.h"

#include "AnimationRuntime.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/HUD.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"
#include "UObject/UObjectIterator.h"
#if WITH_EDITOR
#include "AssetCompilingManager.h"
#endif

namespace CalyxArmorLook
{
	const TCHAR* const Paths[] = { TEXT("/Game/Hunt/Salvor/SKM_SalvorHelm.SKM_SalvorHelm"), TEXT("/Game/Hunt/Salvor/SKM_SalvorPauldrons.SKM_SalvorPauldrons") };
	const FName Names[] = { TEXT("ArmorLookHelm"), TEXT("ArmorLookPauldrons") };
	enum EPiece : uint8 { Nothing = 0, Helm = 1, Pauldrons = 2, Both = 3 };

	/** Worn the way SeekerWardrobe.cpp wears its pieces. Returns false when a mesh has not been imported. */
	bool Wear(ACalyxCharacter& Seeker, uint8 Pieces)
	{
		bool bAll = true;
		USkeletalMeshComponent* Driver = Seeker.GetMesh();
		for (int32 I = 0; I < 2; ++I)
		{
			USkeletalMeshComponent* Piece = nullptr;
			TInlineComponentArray<USkeletalMeshComponent*> All(&Seeker);
			for (USkeletalMeshComponent* One : All) if (One->ComponentHasTag(Names[I])) Piece = One;
			const bool bOn = (Pieces >> I & 1) != 0;
			if (Piece) Piece->SetVisibility(bOn);
			if (Piece || !bOn || !FApp::CanEverRender()) continue;
			USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, Paths[I], nullptr, LOAD_Quiet | LOAD_NoWarn);
			if (!Mesh) { UE_LOG(LogCalyx, Warning, TEXT("ARMORLOOK %s is missing. Run scripts/salvor_import.py."), Paths[I]); bAll = false; continue; }
			Piece = NewObject<USkeletalMeshComponent>(&Seeker, MakeUniqueObjectName(&Seeker, USkeletalMeshComponent::StaticClass(), Names[I]), RF_Transient);
			Piece->ComponentTags.Add(Names[I]);
			Piece->SetSkeletalMeshAsset(Mesh);
			Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Piece->SetGenerateOverlapEvents(false);
			Piece->SetCanEverAffectNavigation(false);
			Piece->bIgnoreLeaderPoseComponentLOD = true;
			Piece->SetupAttachment(Driver);
			Piece->RegisterComponent();
			Piece->SetLeaderPoseComponent(Driver);
		}
		return bAll;
	}

	/** The catalogue's own shoulder pieces sit in the same place. A real slot would leave them off. */
	void HideOtherShoulders(ACalyxCharacter& Seeker)
	{
		TInlineComponentArray<USkeletalMeshComponent*> All(&Seeker);
		for (USkeletalMeshComponent* One : All)
			if (const USkeletalMesh* Mesh = One->GetSkeletalMeshAsset(); Mesh && (Mesh->GetName() == TEXT("SKM_FoundrySpaulders") || Mesh->GetName() == TEXT("SKM_WeaverEpaulettes")))
				One->SetVisibility(false);
	}

	FAutoConsoleCommandWithWorldAndArgs Command(TEXT("Calyx.ArmorLook"), TEXT("helm, pauldrons, both or off. Your own view only."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			ACalyxCharacter* Me = PC ? Cast<ACalyxCharacter>(PC->GetPawn()) : nullptr;
			if (!Me) return;
			const FString What = Args.Num() ? Args[0].ToLower() : TEXT("both");
			Wear(*Me, What == TEXT("helm") ? Helm : What == TEXT("pauldrons") ? Pauldrons : What == TEXT("off") ? Nothing : Both);
		}));

	enum class EDress : uint8 { Base, Cuirass, CuirassMantle, Coat, Crop, Puff, Coil, Plait };
	struct FPart
	{
		const TCHAR* Name;
		TArray<float> Photos;         // seconds into the part
		float Around = 0;             // camera bearing from her front, degrees. 180 is behind
		float Away = 400, Up = 20, Fov = 50, Aim = 5; // cm. Aim is above the middle of the capsule
		EDress Dress = EDress::Base;
		uint8 Worn = Both;
		bool bBow = false;
		TArray<FKey> Hold = {};       // from half a second on
		FKey Tap = EKeys::Invalid;
		float TapAt = 1.2f;
		bool bPlay = false;           // through the player's own camera
		float Sun = 35.f;             // how far the sun stands round from the camera
	};

	constexpr float Settle = 1.0f;
	const TArray<FPart>& Parts()
	{
		const TArray<FKey> W = { EKeys::W }, Run = { EKeys::W, EKeys::LeftShift }, Draw = { EKeys::LeftMouseButton }, Aimed = { EKeys::RightMouseButton, EKeys::LeftMouseButton };
		static const TArray<FPart> All = {
			{ .Name = TEXT("front"), .Photos = { 1.5f } },
			{ .Name = TEXT("side"), .Photos = { 1.5f }, .Around = 90 },
			{ .Name = TEXT("back"), .Photos = { 1.5f }, .Around = 180 },
			{ .Name = TEXT("play"), .Photos = { 1.5f }, .Around = 180, .bPlay = true },
			{ .Name = TEXT("bare"), .Photos = { 1.5f }, .Worn = Nothing },
			{ .Name = TEXT("close"), .Photos = { 1.5f }, .Around = 28, .Away = 165, .Up = 62, .Fov = 38, .Aim = 58 },
			{ .Name = TEXT("close_back"), .Photos = { 1.5f }, .Around = 150, .Away = 165, .Up = 74, .Fov = 38, .Aim = 58 },
			{ .Name = TEXT("bow_front"), .Photos = { 1.3f, 2.2f }, .Around = 20, .Away = 300, .Up = 40, .Aim = 30, .bBow = true, .Hold = Draw },
			{ .Name = TEXT("bow_left"), .Photos = { 2.2f }, .Around = -75, .Away = 300, .Up = 40, .Aim = 30, .bBow = true, .Hold = Draw },
			{ .Name = TEXT("bow_back"), .Photos = { 2.2f }, .Around = 165, .Away = 300, .Up = 50, .Aim = 30, .bBow = true, .Hold = Aimed },
			{ .Name = TEXT("thrust_front"), .Photos = { 1.27f, 1.34f, 1.44f, 1.6f }, .Around = 40, .Away = 320, .Up = 40, .Aim = 25, .Tap = EKeys::LeftMouseButton },
			{ .Name = TEXT("thrust_back"), .Photos = { 1.27f, 1.34f, 1.44f }, .Around = 150, .Away = 320, .Up = 50, .Aim = 25, .Tap = EKeys::LeftMouseButton },
			{ .Name = TEXT("roll_side"), .Photos = { 1.27f, 1.34f, 1.44f, 1.57f }, .Around = 75, .Away = 400, .Aim = 0, .Hold = W, .Tap = EKeys::SpaceBar },
			{ .Name = TEXT("roll_front"), .Photos = { 1.3f, 1.4f, 1.5f }, .Around = 20, .Away = 400, .Aim = 0, .Hold = W, .Tap = EKeys::SpaceBar },
			{ .Name = TEXT("sprint_side"), .Photos = { 1.5f, 1.6f, 1.7f, 1.8f }, .Around = 80, .Hold = Run },
			{ .Name = TEXT("sprint_front"), .Photos = { 1.5f, 1.67f }, .Around = 25, .Away = 320, .Up = 40, .Aim = 25, .Hold = Run },
			{ .Name = TEXT("sprint_back"), .Photos = { 1.5f, 1.67f }, .Around = 160, .Away = 320, .Up = 50, .Aim = 25, .Hold = Run },
			{ .Name = TEXT("cuirass"), .Photos = { 1.5f }, .Around = 25, .Away = 300, .Up = 40, .Aim = 30, .Dress = EDress::Cuirass },
			{ .Name = TEXT("mantle_front"), .Photos = { 1.5f }, .Around = 25, .Away = 300, .Up = 45, .Aim = 30, .Dress = EDress::CuirassMantle },
			{ .Name = TEXT("mantle_back"), .Photos = { 1.5f }, .Around = 155, .Away = 300, .Up = 55, .Aim = 30, .Dress = EDress::CuirassMantle },
			{ .Name = TEXT("coat"), .Photos = { 1.5f }, .Around = -25, .Away = 300, .Up = 40, .Aim = 30, .Dress = EDress::Coat },
			// a chest piece leaves the cape off, as pauldrons in a real slot should
			{ .Name = TEXT("bow_nocape"), .Photos = { 2.2f }, .Around = -75, .Away = 300, .Up = 40, .Aim = 30, .Dress = EDress::Coat, .bBow = true, .Hold = Draw },
			{ .Name = TEXT("thrust_nocape"), .Photos = { 1.27f, 1.34f, 1.44f }, .Around = -40, .Away = 320, .Up = 40, .Aim = 25, .Dress = EDress::Cuirass, .Tap = EKeys::LeftMouseButton },
			{ .Name = TEXT("sprint_nocape"), .Photos = { 1.5f, 1.67f }, .Around = -150, .Away = 320, .Up = 50, .Aim = 25, .Dress = EDress::Cuirass, .Hold = Run },
			{ .Name = TEXT("hair_crop"), .Photos = { 1.5f }, .Around = 130, .Away = 165, .Up = 74, .Fov = 34, .Aim = 66, .Dress = EDress::Crop },
			{ .Name = TEXT("hair_puff"), .Photos = { 1.5f }, .Around = 130, .Away = 165, .Up = 74, .Fov = 34, .Aim = 66, .Dress = EDress::Puff },
			{ .Name = TEXT("hair_coil"), .Photos = { 1.5f }, .Around = 130, .Away = 165, .Up = 74, .Fov = 34, .Aim = 66, .Dress = EDress::Coil },
			{ .Name = TEXT("hair_plait"), .Photos = { 1.5f }, .Around = 130, .Away = 165, .Up = 74, .Fov = 34, .Aim = 66, .Dress = EDress::Plait },
		};
		return All;
	}

	FCalOutfit Outfit(EDress Dress)
	{
		FCalOutfit Out;
		if (Dress == EDress::Base) return Out; // the first Seeker, in her cape
		Out.bActive = true;
		Out.Look.Dye = 6;
		Out.Look.Style = Dress == EDress::Crop ? 1 : Dress == EDress::Puff ? 2 : Dress == EDress::Coil ? 3 : Dress == EDress::Plait ? 4 : 0;
		Out.Chest = Dress == EDress::Coat ? 1 : Dress == EDress::Cuirass || Dress == EDress::CuirassMantle ? 2 : 0;
		Out.Back = Dress == EDress::CuirassMantle ? 2 : 0;
		return Out;
	}

	class FRun
	{
	public:
		explicit FRun(const FString& InDirectory) : Directory(InDirectory)
		{
			FString Only;
			FParse::Value(FCommandLine::Get(), TEXT("CalyxArmorLookOnly="), Only, false);
			TArray<FString> Chosen;
			Only.ParseIntoArray(Chosen, TEXT(","));
			for (int32 I = 0; I < Parts().Num(); ++I) if (!Chosen.Num() || Chosen.Contains(Parts()[I].Name)) Order.Add(I);
			bBones = FParse::Param(FCommandLine::Get(), TEXT("CalyxArmorLookBones"));
			bPictures = FApp::CanEverRender() && !FParse::Param(FCommandLine::Get(), TEXT("nullrhi"));
		}

		/** Runs after the frame, so whatever is set here is what the next frame draws. */
		bool Tick(float)
		{
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts()) if (Context.WorldType == EWorldType::Game) World = Context.World();
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			ACalyxCharacter* Me = PC ? Cast<ACalyxCharacter>(PC->GetPawn()) : nullptr;
			if (!Me || !Me->HasActorBegunPlay()) return true;
			const float Dt = World->GetDeltaSeconds();
			if (!bReady)
			{
				int32 Busy = 0;
#if WITH_EDITOR
				Busy = FAssetCompilingManager::Get().GetNumRemainingAssets();
#endif
				Waited += Dt;
				Settled = Busy > 0 || Dt > 0.08f ? 0.f : Settled + Dt;
				if (Settled < 3.f && Waited < 120.f) return true;
				bReady = true;
				// A picture costs several frames of time. At a fixed step none of it comes out of the movement.
				FApp::SetFixedDeltaTime(1.0 / 60.0);
				FApp::SetUseFixedTimeStep(true);
				Me->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
				Me->SetCanBeDamaged(false);
				if (AHUD* Hud = PC->GetHUD()) Hud->bShowHUD = false;
				if (bPictures)
				{
					Camera = World->SpawnActor<ACameraActor>();
					Camera->GetCameraComponent()->bConstrainAspectRatio = false;
				}
				if (bBones) WriteHeader(*Me->GetMesh());
				UE_LOG(LogCalyx, Display, TEXT("ARMORLOOK ready after %.0f s, %d parts"), Waited, Order.Num());
				Begin(*PC, *Me);
				return true;
			}
			if (!Order.IsValidIndex(Step)) return Finish(*PC);
			const FPart& Part = Parts()[Order[Step]];
			Time += Dt;
			if (bBones && Time > Settle) Sample(*Me->GetMesh(), Part.Name);
			for (const FKey& Key : Tapped) Press(Key, false);
			Tapped.Reset();
			if (Time > 0.5f) for (const FKey& Key : Part.Hold) Press(Key, true);
			if (Part.Tap.IsValid() && !bTapped && Time >= Part.TapAt) { bTapped = true; Press(Part.Tap, true); Tapped.Add(Part.Tap); }
			if (Part.Dress != EDress::Base && Part.Worn != Nothing) HideOtherShoulders(*Me);
			PC->SetControlRotation(FRotator(Part.bPlay ? -8.f : 0.f, Facing, 0));
			if (bPictures) Look(*PC, *Me, Part, Dt);
			if (Part.Photos.IsValidIndex(Shot) && Time >= Part.Photos[Shot] && !FScreenshotRequest::IsScreenshotRequested())
			{
				if (bPictures)
				{
					const FString Name = Part.Photos.Num() > 1 ? FString::Printf(TEXT("%s_%d"), Part.Name, Shot + 1) : FString(Part.Name);
					FScreenshotRequest::RequestScreenshot(Directory / (Name + TEXT(".png")), false, false);
				}
				++Shot;
				++Taken;
			}
			if (Shot >= Part.Photos.Num() && Time > Part.Photos.Last() + 0.25f && !FScreenshotRequest::IsScreenshotRequested())
			{
				for (const TPair<FKey, bool>& Key : TMap<FKey, bool>(Keys)) Press(Key.Key, false);
				++Step;
				if (Order.IsValidIndex(Step)) Begin(*PC, *Me);
			}
			return true;
		}

	private:
		void Press(const FKey& Key, bool bDown)
		{
			bool& bWas = Keys.FindOrAdd(Key);
			if (bWas == bDown || !GEngine->GameViewport || !GEngine->GameViewport->Viewport) return;
			bWas = bDown;
			GEngine->GameViewport->InputKey(FInputKeyEventArgs(GEngine->GameViewport->Viewport, UInputDeviceLibrary::GetDefaultInputDevice(), Key,
				bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
		}

		void Begin(APlayerController& PC, ACalyxCharacter& Me)
		{
			const FPart& Part = Parts()[Order[Step]];
			Time = 0;
			Shot = 0;
			bTapped = false;
			// Flat ground with nothing solid on it, the lane of CalyxStrideCheck.cpp. She faces so that the sun stands behind the camera's shoulder.
			float Sunward = 145.f;
			for (TObjectIterator<UDirectionalLightComponent> It; It; ++It) if (It->GetWorld() == Me.GetWorld()) { Sunward = (-It->GetForwardVector()).Rotation().Yaw; break; }
			Facing = FRotator::NormalizeAxis(Sunward + Part.Sun - Part.Around);
			const FVector2D Spot = FVector2D(-800, -375) - (Part.Hold.Contains(EKeys::W) ? FVector2D(FRotator(0, Facing, 0).Vector()) * 420.0 : FVector2D::ZeroVector);
			Me.GetCharacterMovement()->StopMovementImmediately();
			Me.SetActorLocationAndRotation(FVector(Spot, ReachTraversal::SurfaceZ(Spot) + 100.0), FRotator(0, Facing, 0), false, nullptr, ETeleportType::TeleportPhysics);
			PC.SetControlRotation(FRotator(0, Facing, 0));
			if (Me.Outfit) Me.Outfit->ApplyProfile(Outfit(Part.Dress));
			if (!Wear(Me, Part.Worn)) bMissing = true;
			if ((Me.Weapon == ECalyxWeapon::Bow) != Part.bBow) { Press(EKeys::Q, true); Tapped.Add(EKeys::Q); }
		}

		void Look(APlayerController& PC, const ACalyxCharacter& Me, const FPart& Part, float Dt)
		{
			AActor* Through = Part.bPlay ? (AActor*)&Me : (AActor*)Camera.Get();
			if (!Through) return;
			if (PC.GetViewTarget() != Through) PC.SetViewTarget(Through);
			if (Part.bPlay) return;
			const FVector Centre = Me.GetActorLocation() + Me.GetVelocity() * Dt + FVector(0, 0, Part.Aim);
			const FVector From = Centre + FRotator(0, Facing + Part.Around, 0).Vector() * Part.Away + FVector(0, 0, Part.Up - Part.Aim);
			Camera->GetCameraComponent()->SetFieldOfView(Part.Fov);
			Camera->SetActorLocationAndRotation(From, (Centre - From).Rotation());
		}

		/** Names, then the bind pose as a first row, so a reader can turn every later row into bind-to-posed without knowing bone axes. */
		void WriteHeader(const USkeletalMeshComponent& Body)
		{
			Rows = TEXT("part,time");
			for (int32 B = 0; B < Body.GetNumBones(); ++B) Rows += TEXT(",") + Body.GetBoneName(B).ToString();
			const FReferenceSkeleton& Skeleton = Body.GetSkeletalMeshAsset()->GetRefSkeleton();
			TArray<FTransform> Bind;
			FAnimationRuntime::FillUpComponentSpaceTransforms(Skeleton, Skeleton.GetRefBonePose(), Bind);
			Rows += TEXT("\nbind,0");
			for (const FTransform& T : Bind) Write(T);
			Rows += TEXT("\n");
		}

		/** Each bone as x y z qx qy qz qw in the mesh's own space. */
		void Write(const FTransform& T)
		{
			const FVector P = T.GetLocation();
			const FQuat Q = T.GetRotation();
			Rows += FString::Printf(TEXT(",%.3f %.3f %.3f %.5f %.5f %.5f %.5f"), P.X, P.Y, P.Z, Q.X, Q.Y, Q.Z, Q.W);
		}

		void Sample(const USkeletalMeshComponent& Body, const TCHAR* Part)
		{
			Rows += FString::Printf(TEXT("%s,%.4f"), Part, Time);
			for (int32 B = 0; B < Body.GetNumBones(); ++B) Write(Body.GetSocketTransform(Body.GetBoneName(B), RTS_Component));
			Rows += TEXT("\n");
		}

		bool Finish(const APlayerController&)
		{
			if (bBones) FFileHelper::SaveStringToFile(Rows, *(Directory / TEXT("bones.csv")));
			UE_LOG(LogCalyx, Display, TEXT("ARMORLOOK %s parts=%d pictures=%d"), bMissing ? TEXT("FAIL a mesh is missing") : TEXT("PASS"), Order.Num(), bPictures ? Taken : 0);
			FPlatformMisc::RequestExit(false);
			return false;
		}

		FString Directory, Rows;
		TArray<int32> Order;
		TMap<FKey, bool> Keys;
		TArray<FKey> Tapped;
		TWeakObjectPtr<ACameraActor> Camera;
		float Waited = 0, Settled = 0, Time = 0, Facing = 0;
		int32 Step = 0, Shot = 0, Taken = 0;
		bool bReady = false, bTapped = false, bBones = false, bPictures = false, bMissing = false;
	};

	const struct FStart
	{
		FStart()
		{
			FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
			{
				FString Directory;
				if (!FParse::Value(FCommandLine::Get(), TEXT("CalyxArmorLook="), Directory) || Directory.IsEmpty()) return;
				TSharedRef<FRun> Run = MakeShared<FRun>(Directory);
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt) { return Run->Tick(Dt); }));
			});
		}
	} Start;
}

#endif
