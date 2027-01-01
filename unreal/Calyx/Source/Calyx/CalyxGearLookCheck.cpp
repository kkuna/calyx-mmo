// Development only. Puts a trial look on the Seeker's Arc-Spear, in the hand and on the back. Nothing here touches loot, stats or the save.
//   Calyx.SpearLook Common|Rare|Epic|Off   console command, for the local player, until the next load
//   -CalyxGearLooks=<dir>                  photographs the present spear and the three looks in the same poses, then closes
//   -CalyxGearLookOnly=Epic                with the above: just these looks, separated by commas. "Now" is the present spear
// scripts/check_gear_looks.py drives the pictures. Notes in art/spear-looks.md.
#include "Calyx.h"

#if !UE_BUILD_SHIPPING

#include "AssetCompilingManager.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "ReachTraversal.h"
#include "UnrealClient.h"
#include "UObject/StrongObjectPtr.h"

namespace CalyxGearLook
{
namespace
{
	const TCHAR* const Looks[] = { TEXT("Now"), TEXT("Common"), TEXT("Rare"), TEXT("Epic") };

	UStaticMeshComponent* SpearOf(const ACalyxCharacter& Seeker)
	{
		TInlineComponentArray<UStaticMeshComponent*> Parts(&Seeker);
		for (UStaticMeshComponent* Part : Parts) if (Part->GetFName() == TEXT("Spear")) return Part;
		return nullptr;
	}

	UStaticMesh* MeshFor(const FString& Look)
	{
		if (Look.Equals(TEXT("Now"), ESearchCase::IgnoreCase) || Look.Equals(TEXT("Off"), ESearchCase::IgnoreCase))
			return LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Calyx/Meshes/SM_Spear.SM_Spear"));
		for (const TCHAR* Known : Looks)
			if (Look.Equals(Known, ESearchCase::IgnoreCase))
				return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Hunt/ArcSpear/Meshes/SM_ArcSpear_%s.SM_ArcSpear_%s"), Known, Known));
		return nullptr;
	}

	bool Wear(const ACalyxCharacter& Seeker, const FString& Look)
	{
		UStaticMeshComponent* Spear = SpearOf(Seeker);
		UStaticMesh* Mesh = MeshFor(Look);
		if (!Spear || !Mesh) return false;
		Spear->SetStaticMesh(Mesh);
		return true;
	}

	FAutoConsoleCommandWithWorldAndArgs GSpearLook(TEXT("Calyx.SpearLook"), TEXT("Trial look for your Arc-Spear: Common, Rare, Epic or Off."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			const ACalyxCharacter* Seeker = PC ? Cast<ACalyxCharacter>(PC->GetPawn()) : nullptr;
			if (!Seeker || Args.Num() != 1 || !Wear(*Seeker, Args[0])) UE_LOG(LogCalyx, Warning, TEXT("Calyx.SpearLook Common|Rare|Epic|Off, with a Seeker in the world."));
		}));

	enum class EFrom : uint8 { Play, Side, Front, Whole, Head, Back };
	struct FPhoto { const TCHAR* Name; bool bBack; bool bThrust; EFrom From; };
	// The player's own camera sits 378 cm behind with a field of view of 82. Side and Front stand 4 m off with the same lens.
	const FPhoto Photos[] = {
		{ TEXT("held_play"), false, false, EFrom::Play },
		{ TEXT("held_front"), false, false, EFrom::Front },
		{ TEXT("held_side"), false, false, EFrom::Side },
		{ TEXT("held_whole"), false, false, EFrom::Whole },
		{ TEXT("held_head"), false, false, EFrom::Head },
		{ TEXT("thrust_play"), false, true, EFrom::Play },
		{ TEXT("thrust_side"), false, true, EFrom::Side },
		{ TEXT("back_play"), true, false, EFrom::Play },
		{ TEXT("back_close"), true, false, EFrom::Back },
	};
	constexpr float Yaw = 30.f;          // the sun comes from behind her left shoulder
	constexpr float Slow = 0.1f;         // pace of the thrust, so a slow frame cannot miss it
	constexpr float ThrustShot = 0.135f; // game seconds after the press. The blow lands at 0.1 and is held to 0.15

	class FLookRun
	{
	public:
		FLookRun()
		{
			FParse::Value(FCommandLine::Get(), TEXT("-CalyxGearLooks="), Folder);
			FString Only;
			FParse::Value(FCommandLine::Get(), TEXT("-CalyxGearLookOnly="), Only, false);
			Only.ParseIntoArray(Wanted, TEXT(","));
			if (!Wanted.Num()) for (const TCHAR* Each : Looks) Wanted.Add(Each);
			Started = FPlatformTime::Seconds();
		}

		bool Tick(float)
		{
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
				if (Context.WorldType == EWorldType::Game) World = Context.World();
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			ACalyxCharacter* Me = PC ? Cast<ACalyxCharacter>(PC->GetPawn()) : nullptr;
			const double Now = FPlatformTime::Seconds();
			if (Now - Started > 400.0) return End(false, TEXT("took longer than 400 seconds"));
			if (!Me) return true;
			if (!bPlaced)
			{
				bPlaced = true;
				const FVector2D At(-850, 250); // the flat lane of the movement check
				Me->GetCharacterMovement()->StopMovementImmediately();
				Me->SetActorLocationAndRotation(FVector(At, ReachTraversal::SurfaceZ(At) + 100.0), FRotator(0, Yaw, 0), false, nullptr, ETeleportType::TeleportPhysics);
				Me->SetCanBeDamaged(false);
				if (AHUD* Hud = PC->GetHUD()) Hud->bShowHUD = false;
				for (const FString& Each : Wanted) // loaded up front, so their textures and shaders are ready in time
				{
					UStaticMesh* Mesh = MeshFor(Each);
					if (!Mesh) return End(false, TEXT("no mesh for the look ") + Each);
					Kept.Add(TStrongObjectPtr<UStaticMesh>(Mesh));
					UE_LOG(LogCalyx, Display, TEXT("GEARLOOK mesh %s levels=%d triangles=%d,%d,%d materials=%d"), *Mesh->GetName(), Mesh->GetNumLODs(),
						Mesh->GetNumTriangles(0), Mesh->GetNumTriangles(1), Mesh->GetNumTriangles(2), Mesh->GetStaticMaterials().Num());
				}
				Until = Now + 12.0;
			}
			PC->SetControlRotation(FRotator(-6.f, Yaw, 0.f));
			const bool bBusy = FAssetCompilingManager::Get().GetNumRemainingAssets() > 0;
			if (Look < 0)
			{
				if (bBusy || Now < Until) return true;
				Look = 0;
				return Begin(*Me, Now);
			}
			const FPhoto& Photo = Photos[Shot];
			if (bTaken)
			{
				if (FScreenshotRequest::IsScreenshotRequested() || Now < Until) return true;
				UGameplayStatics::SetGlobalTimeDilation(World, 1.f);
				bTaken = false;
				if (++Shot == UE_ARRAY_COUNT(Photos))
				{
					Shot = 0;
					if (++Look == Wanted.Num()) return End(true, FString::Printf(TEXT("%d pictures"), Wanted.Num() * int32(UE_ARRAY_COUNT(Photos))));
				}
				return Begin(*Me, Now);
			}
			// The right weapon first. A swap takes a moment and the cape another.
			const ECalyxWeapon Want = Photo.bBack ? ECalyxWeapon::Bow : ECalyxWeapon::Spear;
			if (Me->PoseInput.Held != Want || Me->PoseInput.SwapTime >= 0)
			{
				if (Me->PoseInput.Held != Want && Now >= NextAsk) { Me->Combat->RequestSwap(); NextAsk = Now + 1.5; }
				if (Now - Since > 20.0) return End(false, FString::Printf(TEXT("the swap for %s never finished"), Photo.Name));
				Until = Now + 1.2;
				return true;
			}
			Aim(*PC, *Me, Photo.From);
			if (bBusy || Now < Until) return true;
			if (Photo.bThrust)
			{
				if (!bPressed)
				{
					bPressed = true;
					UGameplayStatics::SetGlobalTimeDilation(World, Slow);
					Me->Combat->PrimaryPressed();
					Me->Combat->PrimaryReleased();
					Until = Now;
					Since = Now;
					return true;
				}
				if (Me->PoseInput.Action != ECalAction::Thrust1 && Me->PoseInput.Action != ECalAction::Thrust2 && Me->PoseInput.Action != ECalAction::Thrust3)
					return Now - Since < 10.0 ? true : End(false, TEXT("the thrust never began"));
				if (Me->PoseInput.ActionAge < ThrustShot) return true;
			}
			FScreenshotRequest::RequestScreenshot(Folder / FString::Printf(TEXT("%s_%s.png"), Photo.Name, *Wanted[Look].ToLower()), false, false);
			bTaken = true;
			Until = Now + 0.35;
			return true;
		}

	private:
		bool Begin(const ACalyxCharacter& Me, double Now)
		{
			if (Shot == 0 && !Wear(Me, Wanted[Look])) return End(false, TEXT("could not put on ") + Wanted[Look]);
			bPressed = false;
			Since = Now;
			Until = Now + (Shot == 0 ? 2.5 : 1.0);
			return true;
		}

		void Aim(APlayerController& PC, const ACalyxCharacter& Me, EFrom From)
		{
			if (From == EFrom::Play) { if (PC.GetViewTarget() != &Me) PC.SetViewTarget(const_cast<ACalyxCharacter*>(&Me)); return; }
			if (!Camera.IsValid())
			{
				ACameraActor* New = PC.GetWorld()->SpawnActor<ACameraActor>();
				if (!New) return;
				New->GetCameraComponent()->bConstrainAspectRatio = false;
				Camera = New;
			}
			const UStaticMeshComponent* Spear = SpearOf(Me);
			if (!Spear) return;
			const FTransform T = Spear->GetComponentTransform();
			const FVector Along = T.GetUnitAxis(EAxis::X), Body = Me.GetActorLocation();
			const float Facing = Me.GetActorRotation().Yaw;
			FVector Focus = Body + FVector(0, 0, 10), Eye;
			float Lens = 82.f;
			switch (From)
			{
			case EFrom::Side: Eye = Focus + FRotator(0, Facing + 80.f, 0).Vector() * 400.f + FVector(0, 0, 40); break;
			case EFrom::Front: Eye = Focus + FRotator(0, Facing + 30.f, 0).Vector() * 400.f + FVector(0, 0, 40); break;
			case EFrom::Back: Focus = Body + FVector(0, 0, 82); Eye = Focus + FRotator(0, Facing + 165.f, 0).Vector() * 250.f + FVector(0, 0, 15); Lens = 50.f; break;
			default:
			{
				// Square to the shaft, on the side away from her.
				FVector Out = FVector::CrossProduct(Along, FVector::UpVector).GetSafeNormal();
				if (Out.IsNearlyZero()) Out = FRotator(0, Facing + 90.f, 0).Vector();
				if ((Out | FRotator(0, Facing + 90.f, 0).Vector()) < 0) Out = -Out;
				const bool bHead = From == EFrom::Head;
				Focus = T.TransformPosition(FVector(bHead ? 118 : 36, 0, 0));
				// The blade lies flat in her hand, so its face is seen from above.
				FVector Face = T.GetUnitAxis(EAxis::Z);
				if (Face.Z < 0) Face = -Face;
				Eye = bHead ? Focus + (Face * 0.85f + Out * 0.53f) * 105.f : Focus + Out * 285.f + FVector(0, 0, 20);
				Lens = bHead ? 45.f : 50.f;
				Eye.Z = FMath::Max(Eye.Z, ReachTraversal::SurfaceZ(FVector2D(Eye)) + 25.0);
			}
			}
			Camera->GetCameraComponent()->SetFieldOfView(Lens);
			Camera->SetActorLocationAndRotation(Eye, (Focus - Eye).Rotation());
			if (PC.GetViewTarget() != Camera.Get()) PC.SetViewTarget(Camera.Get());
		}

		bool End(bool bPassed, const FString& Detail)
		{
			UE_LOG(LogCalyx, Display, TEXT("GEARLOOK %s %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"), *Detail);
			FPlatformMisc::RequestExit(false);
			return false;
		}

		FString Folder;
		TArray<FString> Wanted;
		TArray<TStrongObjectPtr<UStaticMesh>> Kept;
		TWeakObjectPtr<ACameraActor> Camera;
		double Started = 0, Until = 0, Since = 0, NextAsk = 0;
		int32 Look = INDEX_NONE, Shot = 0;
		bool bPlaced = false, bTaken = false, bPressed = false;
	};

	const struct FLookStart
	{
		FLookStart()
		{
			FCoreDelegates::OnPostEngineInit.AddLambda([]()
			{
				FString Folder;
				if (!FParse::Value(FCommandLine::Get(), TEXT("-CalyxGearLooks="), Folder) || Folder.IsEmpty()) return;
				TSharedRef<FLookRun> Run = MakeShared<FLookRun>();
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt) { return Run->Tick(Dt); }));
			});
		}
	} LookStart;
}
}

#endif
