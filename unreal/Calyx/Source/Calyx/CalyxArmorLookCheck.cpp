// Development only. Dresses the Seeker in the heavy helm and cuirass of a quality through the public outfit, as a real item does. Loot, stats and saves stay as they were.
//   Calyx.ArmorLook common|uncommon|rare|epic|off   in the console of a development game: your own view only
//   -CalyxArmorLook=<dir>      play the poses where rigid shoulder pieces usually fail, take the pictures and leave
//   -CalyxArmorLookOnly=a,b    only these parts
//   -CalyxArmorLookBones       also write every bone of every frame to bones.csv, for scripts/salvor_check.py. Works with -nullrhi
// scripts/check_armor_look.py drives it. It needs no hook: the keys go in at the viewport, as in CalyxPilot.cpp.
#include "Calyx.h"

#if !UE_BUILD_SHIPPING

#include "CalyxCharacter.h"
#include "CalyxGear.h"
#include "CalyxGearLooks.h"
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
	enum class EDress : uint8 { Full, Mantle, Coat, Cape, Crop, Puff, Coil, Plait };
	FCalOutfit Outfit(EDress Dress, ECalRarity Quality)
	{
		FCalOutfit Out;
		Out.bActive = true;
		Out.Look.Dye = 6;
		Out.Look.Style = Dress == EDress::Crop ? 1 : Dress == EDress::Puff ? 2 : Dress == EDress::Coil ? 3 : Dress == EDress::Plait ? 4 : 0;
		Out.Head = 2;
		Out.Chest = Dress == EDress::Coat ? 1 : Dress == EDress::Cape ? 0 : 2;
		Out.Back = Dress == EDress::Mantle ? 2 : 0;
		for (const ECalSlot Slot : { ECalSlot::Primary, ECalSlot::Head, ECalSlot::Chest }) Out.SetQuality(Slot, Quality);
		return Out;
	}

	/** Empty when her body shows what the table asks for and nothing that should have made room. */
	FString Fault(const ACalyxCharacter& Seeker)
	{
		const FCalOutfit& Worn = Seeker.Outfit->AppliedProfile();
		const CalyxGearLooks::FDress Top = CalyxGearLooks::Dress(Worn);
		TSet<FString> On;
		TInlineComponentArray<USkeletalMeshComponent*> All(&Seeker);
		for (const USkeletalMeshComponent* One : All)
		{
			if (!One->IsVisible() || !One->GetSkeletalMeshAsset()) continue;
			const FSoftObjectPath Mesh(One->GetSkeletalMeshAsset());
			On.Add(Mesh.GetAssetName());
			for (const CalyxGearLooks::FLook& Look : { Top.Head, Top.Shoulders })
				if (Look.Mesh == Mesh && !Look.Material.IsNull() && FSoftObjectPath(One->GetMaterial(0)) != Look.Material) return Mesh.GetAssetName() + TEXT(" without its finish");
		}
		if (!Top.Head.Mesh.IsNull() && !On.Contains(Top.Head.Mesh.GetAssetName())) return TEXT("the helm is not on");
		if (On.Contains(TEXT("SKM_SalvorPauldrons")) == Top.Shoulders.Mesh.IsNull()) return TEXT("pauldrons against the rule");
		if (On.Contains(TEXT("SKM_SeekerDrape")) != Top.bCape) return TEXT("cape against the rule");
		if (!Top.bShoulders && (On.Contains(TEXT("SKM_FoundrySpaulders")) || On.Contains(TEXT("SKM_WeaverEpaulettes")))) return TEXT("shoulder pieces under the mantle");
		return FString();
	}

	FAutoConsoleCommandWithWorldAndArgs Command(TEXT("Calyx.ArmorLook"), TEXT("The heavy helm and cuirass as common, uncommon, rare or epic, or off. Your own view only."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			ACalyxCharacter* Me = PC ? Cast<ACalyxCharacter>(PC->GetPawn()) : nullptr;
			if (!Me || !Me->Outfit) return;
			FCalOutfit Out;
			for (int32 Q = 0; Q < int32(ECalRarity::Count); ++Q)
				if (Args.Num() && Args[0].Equals(CalyxGear::QualityName(ECalRarity(Q)), ESearchCase::IgnoreCase)) Out = Outfit(EDress::Full, ECalRarity(Q));
			Me->Outfit->ApplyProfile(Out);
		}));

	struct FPart
	{
		const TCHAR* Name;
		TArray<float> Photos;         // seconds into the part
		float Around = 0;             // camera bearing from her front, degrees. 180 is behind
		float Away = 400, Up = 20, Fov = 50, Aim = 5; // cm. Aim is above the middle of the capsule
		EDress Dress = EDress::Full;
		ECalRarity Quality = ECalRarity::Rare;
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
			{ .Name = TEXT("front"), .Photos = { 1.2f }, .Around = 15, .Away = 330 },
			{ .Name = TEXT("front_epic"), .Photos = { 1.2f }, .Around = 15, .Away = 330, .Quality = ECalRarity::Epic },
			{ .Name = TEXT("front_uncommon"), .Photos = { 1.2f }, .Around = 15, .Away = 330, .Quality = ECalRarity::Uncommon },
			{ .Name = TEXT("play"), .Photos = { 1.2f }, .Around = 180, .bPlay = true },
			{ .Name = TEXT("play_epic"), .Photos = { 1.2f }, .Around = 180, .Quality = ECalRarity::Epic, .bPlay = true },
			{ .Name = TEXT("play_uncommon"), .Photos = { 1.2f }, .Around = 180, .Quality = ECalRarity::Uncommon, .bPlay = true },
			{ .Name = TEXT("cape"), .Photos = { 1.2f }, .Around = 165, .Away = 300, .Up = 50, .Aim = 30, .Dress = EDress::Cape },
			{ .Name = TEXT("cape_bow"), .Photos = { 2.0f }, .Around = -75, .Away = 300, .Up = 40, .Aim = 30, .Dress = EDress::Cape, .bBow = true, .Hold = Draw },
			{ .Name = TEXT("close"), .Photos = { 1.2f }, .Around = 28, .Away = 165, .Up = 62, .Fov = 38, .Aim = 58 },
			{ .Name = TEXT("close_epic"), .Photos = { 1.2f }, .Around = 28, .Away = 165, .Up = 62, .Fov = 38, .Aim = 58, .Quality = ECalRarity::Epic },
			{ .Name = TEXT("close_back"), .Photos = { 1.2f }, .Around = 150, .Away = 165, .Up = 74, .Fov = 38, .Aim = 58 },
			{ .Name = TEXT("bow_front"), .Photos = { 2.0f }, .Around = 20, .Away = 300, .Up = 40, .Aim = 30, .bBow = true, .Hold = Draw },
			{ .Name = TEXT("bow_left"), .Photos = { 2.0f }, .Around = -75, .Away = 300, .Up = 40, .Aim = 30, .bBow = true, .Hold = Draw },
			{ .Name = TEXT("bow_back"), .Photos = { 2.0f }, .Around = 165, .Away = 300, .Up = 50, .Aim = 30, .bBow = true, .Hold = Aimed },
			{ .Name = TEXT("thrust_front"), .Photos = { 1.24f, 1.28f, 1.34f, 1.44f }, .Around = 40, .Away = 320, .Up = 40, .Aim = 25, .Tap = EKeys::LeftMouseButton },
			{ .Name = TEXT("thrust_back"), .Photos = { 1.24f, 1.28f, 1.34f, 1.44f }, .Around = 150, .Away = 320, .Up = 50, .Aim = 25, .Tap = EKeys::LeftMouseButton },
			{ .Name = TEXT("roll_side"), .Photos = { 1.34f, 1.5f }, .Around = 75, .Away = 400, .Aim = 0, .Hold = W, .Tap = EKeys::SpaceBar },
			{ .Name = TEXT("sprint_side"), .Photos = { 1.5f, 1.67f, 1.82f }, .Around = 80, .Away = 320, .Up = 40, .Aim = 25, .Hold = Run },
			{ .Name = TEXT("sprint_back"), .Photos = { 1.5f, 1.67f }, .Around = 160, .Away = 320, .Up = 50, .Aim = 25, .Hold = Run },
			{ .Name = TEXT("mantle_front"), .Photos = { 1.2f }, .Around = 25, .Away = 300, .Up = 45, .Aim = 30, .Dress = EDress::Mantle },
			{ .Name = TEXT("mantle_back"), .Photos = { 1.2f }, .Around = 155, .Away = 300, .Up = 55, .Aim = 30, .Dress = EDress::Mantle },
			{ .Name = TEXT("mantle_bow"), .Photos = { 2.0f }, .Around = -75, .Away = 300, .Up = 40, .Aim = 30, .Dress = EDress::Mantle, .bBow = true, .Hold = Draw },
			{ .Name = TEXT("coat"), .Photos = { 1.2f }, .Around = -25, .Away = 300, .Up = 40, .Aim = 30, .Dress = EDress::Coat },
			{ .Name = TEXT("hair_crop"), .Photos = { 1.2f }, .Around = 130, .Away = 165, .Up = 74, .Fov = 34, .Aim = 66, .Dress = EDress::Crop },
			{ .Name = TEXT("hair_puff"), .Photos = { 1.2f }, .Around = 130, .Away = 165, .Up = 74, .Fov = 34, .Aim = 66, .Dress = EDress::Puff },
			{ .Name = TEXT("hair_coil"), .Photos = { 1.2f }, .Around = 130, .Away = 165, .Up = 74, .Fov = 34, .Aim = 66, .Dress = EDress::Coil },
			{ .Name = TEXT("hair_plait"), .Photos = { 1.2f }, .Around = 130, .Away = 165, .Up = 74, .Fov = 34, .Aim = 66, .Dress = EDress::Plait },
		};
		return All;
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
			PC->SetControlRotation(FRotator(Part.bPlay ? -8.f : 0.f, Facing, 0));
			if (bPictures) Look(*PC, *Me, Part, Dt);
			if (Part.Photos.IsValidIndex(Shot) && Time >= Part.Photos[Shot] && !FScreenshotRequest::IsScreenshotRequested())
			{
				if (const FString Wrong = Fault(*Me); !Wrong.IsEmpty()) { UE_LOG(LogCalyx, Display, TEXT("ARMORLOOK %s: %s"), Part.Name, *Wrong); bWrong = true; }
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
			Me.Outfit->ApplyProfile(Outfit(Part.Dress, Part.Quality));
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
			UE_LOG(LogCalyx, Display, TEXT("ARMORLOOK %s parts=%d pictures=%d"), bWrong ? TEXT("FAIL she shows something else than the rules say") : TEXT("PASS"), Order.Num(), bPictures ? Taken : 0);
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
		bool bReady = false, bTapped = false, bBones = false, bPictures = false, bWrong = false;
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
