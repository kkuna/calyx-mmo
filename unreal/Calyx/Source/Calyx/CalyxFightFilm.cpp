// Development only. Plays every attack of one weapon and photographs each as a strip, with the numbers of every frame beside it.
//   -CalyxFightFilm=<dir> -CalyxFightWeapon=HunterBow   ArcSpear, HunterBow, ShockMaul, PulseStaff or MenderStaff
//   -CalyxFightFrom=80                                  where the camera stands, degrees to the right of where she faces
// scripts/check_fight.py drives it with a fixed time step, so a picture that takes long cannot disturb the next one. Same calls as the keys.
#include "Calyx.h"

#if !UE_BUILD_SHIPPING

#include "AssetCompilingManager.h"
#include "BellowBull.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxProfileComponent.h"
#include "CalyxWeaponData.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "CalyxPreferences.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "ReachMachine.h"
#include "ReachTraversal.h"
#include "ScrapHound.h"
#include "SeekerImplementsComponent.h"
#include "UnrealClient.h"

namespace CalyxFight
{
namespace
{
	/** One strip. Keys are held from their first to their second number, in seconds. */
	struct FScene
	{
		const TCHAR* Name;
		float Seconds;
		TArray<FVector2f> Primary, Secondary;
		int32 Skill = -1;
		float SkillAt = 0.1f;
		FVector2f Move = FVector2f::ZeroVector; // ahead, right
		float Pitch = -4;
		float DodgeAt = -1;
	};
	TArray<FScene> Scenes(ECalyxWeapon Weapon)
	{
		TArray<FScene> Out;
		auto Add = [&](const TCHAR* Name, float Seconds) -> FScene& { FScene S; S.Name = Name; S.Seconds = Seconds; Out.Add(S); return Out.Last(); };
		if (Weapon == ECalyxWeapon::Bow)
		{
			Add(TEXT("draw"), 2.4f).Primary = { { 0.1f, 1.3f } };
			Add(TEXT("taps"), 2.4f).Primary = { { 0.1f, 0.2f }, { 0.75f, 0.85f }, { 1.4f, 1.5f } };
			{ FScene& S = Add(TEXT("strafe"), 2.4f); S.Primary = { { 0.1f, 1.3f } }; S.Move = { 0, -1 }; }
			{ FScene& S = Add(TEXT("retreat"), 2.4f); S.Primary = { { 0.1f, 1.3f } }; S.Move = { -1, 0 }; }
			{ FScene& S = Add(TEXT("up"), 2.4f); S.Primary = { { 0.1f, 1.3f } }; S.Pitch = 38; }
			{ FScene& S = Add(TEXT("down"), 2.4f); S.Primary = { { 0.1f, 1.3f } }; S.Pitch = -32; }
			{ FScene& S = Add(TEXT("aim"), 2.4f); S.Secondary = { { 0.1f, 1.8f } }; }
		}
		else
		{
			Add(TEXT("primary"), 3.0f).Primary = { { 0.1f, 2.4f } };
			{ FScene& S = Add(TEXT("strafe"), 2.4f); S.Primary = { { 0.1f, 1.9f } }; S.Move = { 0, -1 }; }
			{ FScene& S = Add(TEXT("advance"), 2.4f); S.Primary = { { 0.1f, 1.9f } }; S.Move = { 1, 0 }; }
			{ FScene& S = Add(TEXT("up"), 1.8f); S.Primary = { { 0.1f, 0.2f } }; S.Pitch = 30; }
			Add(TEXT("heavy"), 2.8f).Secondary = { { 0.1f, 1.4f } };
		}
		for (int32 N = 0; N < 4; ++N) { static const TCHAR* Names[] = { TEXT("skill1"), TEXT("skill2"), TEXT("skill3"), TEXT("skill4") }; FScene& S = Add(Names[N], 2.6f); S.Skill = N; }
		{ FScene& S = Add(TEXT("dodge"), 1.6f); S.Primary = { { 0.1f, 0.4f } }; S.DodgeAt = 0.55f; S.Move = { 0, -1 }; }
		{ const FScene First = Out[0]; Out.Insert(First, 0); Out[0].Name = TEXT("warm"); } // the first blow of a run waits for things to load, so it is played once before it counts
		return Out;
	}
	constexpr int32 Shots = 12;
	constexpr float Yaw = 30.f;

	bool Arm(const ACalyxCharacter& Seeker, ECalyxWeapon Weapon) // as in CalyxGearLookCheck.cpp: in this process and nowhere else
	{
		if (!USeekerImplementsComponent::Draws(Weapon)) return true;
		const FStructProperty* Worn = FindFProperty<FStructProperty>(UCalyxProfileComponent::StaticClass(), TEXT("Outfit"));
		if (!Seeker.Profile || Seeker.Profile->Enabled() || !Worn || Worn->Struct != FCalOutfit::StaticStruct()) return false;
		FCalOutfit& Out = *Worn->ContainerPtrToValuePtr<FCalOutfit>(Seeker.Profile.Get());
		Out.bActive = true;
		Out.Primary = Weapon;
		Out.Secondary = ECalyxWeapon::Bow;
		return true;
	}

	struct FFilm
	{
		FString Folder, Rows = TEXT("scene,t,action,age,draw,aim,speed,yaw,pitch,lx,ly,lz,llock,rx,ry,rz,rlock,px,py,pz,hx,hy,hz,cx,cy,cz,wlx,wly,wlz,wrx,wry,wrz,gx,gy,gz,gfx,gfy,gfz,floor\n");
		ECalyxWeapon Weapon = ECalyxWeapon::Spear;
		TArray<FScene> List;
		TWeakObjectPtr<ACameraActor> Camera;
		float From = 80, Waited = 0, T = 0, Rest = 0, NextAsk = 0;
		int32 At = 0, Shot = 0, Dodges = 0;
		bool bPlaced = false, bPrimary = false, bSecondary = false, bSkill = false, bRun = false;

		bool End(bool bPassed, const FString& Why)
		{
			FFileHelper::SaveStringToFile(Rows, *(Folder / TEXT("fight.csv")));
			UE_LOG(LogCalyx, Display, TEXT("FIGHT %s %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"), *Why);
			FPlatformMisc::RequestExit(false);
			return false;
		}

		void Put(ACalyxCharacter& Me)
		{
			const FVector2D Flat(-850, 250); // the flat lane of the movement check
			Me.GetCharacterMovement()->StopMovementImmediately();
			Me.SetActorLocationAndRotation(FVector(Flat, ReachTraversal::SurfaceZ(Flat) + 92.0), FRotator(0, Yaw, 0), false, nullptr, ETeleportType::TeleportPhysics);
		}

		/** The real key, because the controller puts aiming and guarding back to what the mouse says in every frame. */
		void Second(APlayerController& PC, bool bDown)
		{
			bSecondary = bDown;
			PC.InputKey(FInputKeyEventArgs::CreateSimulated(CalyxPrefs::Get(PC.GetWorld()).Key(ECalBind::Aim), bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
		}

		bool Tick(float Dt)
		{
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts()) if (Context.WorldType == EWorldType::Game) World = Context.World();
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			ACalyxCharacter* Me = PC ? Cast<ACalyxCharacter>(PC->GetPawn()) : nullptr;
			if (!Me) return true;
			Waited += Dt;
			if (Waited > 120) return End(false, TEXT("took longer than two minutes of game time"));
			if (!bPlaced)
			{
				bPlaced = true;
				if (!Arm(*Me, Weapon)) return End(false, TEXT("could not hand her the weapon"));
				Me->SetCanBeDamaged(false);
				if (AHUD* Hud = PC->GetHUD()) Hud->bShowHUD = false;
				Put(*Me);
				Camera = World->SpawnActor<ACameraActor>();
				Camera->GetCameraComponent()->bConstrainAspectRatio = false;
				Camera->GetCameraComponent()->SetFieldOfView(34.f);
				Rest = -4;
				TArray<FString> Names;
				for (const FScene& S : List) Names.Add(S.Name);
				UE_LOG(LogCalyx, Display, TEXT("FIGHT scenes %s shots %d"), *FString::Join(Names, TEXT(",")), Shots);
			}
			// A machine that heard her walks into the picture, and can knock a cast out of her hands.
			auto Clear = [World](auto* Kind) { for (TActorIterator<std::remove_pointer_t<decltype(Kind)>> It(World); It; ++It) It->Destroy(); };
			Clear((AReachMachine*)nullptr);
			Clear((AScrapHound*)nullptr);
			Clear((ABellowBull*)nullptr);
			// Between scenes only. An effect's first use compiles shaders while the game runs on, and a pause here would cut those frames out of the record.
			if (!bRun && FAssetCompilingManager::Get().GetNumRemainingAssets() > 0) return true;
			const FVector Focus = Me->GetActorLocation() + FVector(0, 0, 6) + Me->GetVelocity() * Dt;
			const FVector Eye = Focus + FRotator(0, Yaw + From, 0).Vector() * 620.f + FVector(0, 0, 40);
			Camera->SetActorLocationAndRotation(Eye, (Focus - Eye).Rotation());
			if (PC->GetViewTarget() != Camera.Get()) PC->SetViewTarget(Camera.Get());
			const FScene& S = List[At];
			PC->SetControlRotation(FRotator(bRun ? S.Pitch : -4.f, Yaw, 0.f));
			if (!bRun)
			{
				if (Me->PoseInput.Held != Weapon) { if (Waited > NextAsk) { Me->Combat->RequestSwap(); NextAsk = Waited + 1.5f; } return true; }
				Rest += Dt;
				if (Rest < 0.9f || (S.Skill >= 0 && Me->Combat->CooldownLeft(CalyxWeapons::Skill(Weapon, S.Skill)) > 0)) return true;
				bRun = true;
				bPrimary = bSecondary = bSkill = false;
				Dodges = 0;
				T = 0;
				Shot = 0;
			}
			Write(*Me, S);
			auto Held = [this](const TArray<FVector2f>& Keys) { for (const FVector2f& K : Keys) if (T >= K.X && T < K.Y) return true; return false; };
			if (Held(S.Primary) != bPrimary) { bPrimary = !bPrimary; bPrimary ? Me->Combat->PrimaryPressed() : Me->Combat->PrimaryReleased(); }
			if (Held(S.Secondary) != bSecondary) Second(*PC, !bSecondary);
			if (S.Skill >= 0 && !bSkill && T >= S.SkillAt) { bSkill = true; Me->Combat->SkillPressed(S.Skill); }
			const FVector Way = FRotator(0, Yaw, 0).RotateVector(FVector(S.Move.X, S.Move.Y, 0));
			if (!Way.IsNearlyZero()) Me->AddMovementInput(Way, 1.f);
			if (S.DodgeAt >= 0 && !Dodges && T >= S.DodgeAt) { ++Dodges; Me->Dodge(Way); }
			if (Shot < Shots && T >= Shot * S.Seconds / Shots && !FScreenshotRequest::IsScreenshotRequested())
				FScreenshotRequest::RequestScreenshot(Folder / FString::Printf(TEXT("%s_%d.png"), S.Name, Shot++), false, false);
			T += Dt;
			if (T < S.Seconds || FScreenshotRequest::IsScreenshotRequested()) return true;
			if (bPrimary) Me->Combat->PrimaryReleased();
			if (bSecondary) Second(*PC, false);
			bRun = false;
			Rest = 0;
			Put(*Me);
			return ++At < List.Num() ? true : End(true, FString::Printf(TEXT("%d scenes"), List.Num()));
		}

		void Write(const ACalyxCharacter& Me, const FScene& S)
		{
			const USkeletalMeshComponent* M = Me.GetMesh();
			const FTransform Own = M->GetComponentTransform();
			const FCalyxPoseInput& P = Me.PoseInput;
			Rows += FString::Printf(TEXT("%s,%.4f,%d,%.4f,%.4f,%.3f,%.1f,%.2f,%.2f"), S.Name, T, (int32)P.Action, P.ActionAge, P.Draw, P.Aim, Me.GetVelocity().Size2D(), Me.GetActorRotation().Yaw, P.ViewPitch);
			auto World3 = [&](const TCHAR* Bone) { const FVector V = M->GetSocketLocation(Bone); Rows += FString::Printf(TEXT(",%.3f,%.3f,%.3f"), V.X, V.Y, V.Z); };
			auto Mesh3 = [&](const TCHAR* Bone) { const FVector V = Own.InverseTransformPosition(M->GetSocketLocation(Bone)); Rows += FString::Printf(TEXT(",%.3f,%.3f,%.3f"), V.X, V.Y, V.Z); };
			World3(TEXT("ball_l"));
			Rows += Me.PoseReport.bLeftPlanted ? TEXT(",1") : TEXT(",0");
			World3(TEXT("ball_r"));
			Rows += Me.PoseReport.bRightPlanted ? TEXT(",1") : TEXT(",0");
			for (const TCHAR* Bone : { TEXT("pelvis"), TEXT("head"), TEXT("spine_05"), TEXT("hand_l"), TEXT("hand_r") }) Mesh3(Bone);
			const TCHAR* Grip = Weapon == ECalyxWeapon::Bow ? TEXT("ik_hand_l") : TEXT("ik_hand_r"); // where the weapon hangs, and where it points
			Mesh3(Grip);
			const FVector Point = Own.InverseTransformVectorNoScale(M->GetSocketTransform(Grip).GetUnitAxis(EAxis::X));
			Rows += FString::Printf(TEXT(",%.4f,%.4f,%.4f,%.3f\n"), Point.X, Point.Y, Point.Z, Own.GetLocation().Z);
		}
	};

	const struct FFilmStart
	{
		FFilmStart()
		{
			FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
			{
				FString Folder, Name = TEXT("ArcSpear");
				if (!FParse::Value(FCommandLine::Get(), TEXT("-CalyxFightFilm="), Folder) || Folder.IsEmpty()) return;
				FParse::Value(FCommandLine::Get(), TEXT("-CalyxFightWeapon="), Name);
				TSharedRef<FFilm> Film = MakeShared<FFilm>();
				Film->Folder = Folder;
				FParse::Value(FCommandLine::Get(), TEXT("-CalyxFightFrom="), Film->From);
				Film->Weapon = Name == TEXT("HunterBow") ? ECalyxWeapon::Bow : Name == TEXT("ShockMaul") ? ECalyxWeapon::Maul : Name == TEXT("PulseStaff") ? ECalyxWeapon::Pulse : Name == TEXT("MenderStaff") ? ECalyxWeapon::Mender : ECalyxWeapon::Spear;
				Film->List = Scenes(Film->Weapon);
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Film](float Dt) { return Film->Tick(Dt); }));
			});
		}
	} FilmStart;
}
}

#endif
