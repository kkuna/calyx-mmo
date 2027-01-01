// Development only. Shows a weapon of each quality through the same outfit a real item sets. Loot, stats and saves stay as they were.
//   Calyx.GearLook HunterBow Common|Uncommon|Rare|Epic|Off   console command, for the local player's own view. Calyx.SpearLook Epic is short for the spear
//   -CalyxGearLooks=<dir>                  photographs every quality in the same poses, then closes
//   -CalyxGearLookOf=HunterBow             with the above: which weapon of Subjects below. The Arc-Spear without it
//   -CalyxGearLookOnly=Epic                with the above: just these qualities, separated by commas
// scripts/check_gear_looks.py drives the pictures. Notes in art/spear-looks.md and its neighbours. CalyxLookPeerCheck.cpp covers what friends see.
#include "Calyx.h"

#if !UE_BUILD_SHIPPING

#include "AssetCompilingManager.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxGear.h"
#include "CalyxGearLooks.h"
#include "CalyxProfileComponent.h"
#include "CalyxWeaponData.h"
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
#include "SeekerAppearanceComponent.h"
#include "SeekerImplementsComponent.h"
#include "UnrealClient.h"
#include "UObject/StrongObjectPtr.h"

namespace CalyxGearLook
{
namespace
{
	enum class EFrom : uint8 { Play, Side, Left, Front, Whole, Back };
	enum class EDo : uint8 { Stand, Blow, Draw, Loose, Charge };
	/** At: game seconds after the blow begins, or after the arrow leaves. For Charge it is how full the staff is, 0 to 1. */
	struct FPhoto { const TCHAR* Name; bool bBack; EDo Do; float At; EFrom From; };
	// The player's own camera sits 378 cm behind with a field of view of 82. Side, Left and Front stand 4 m off with the same lens.
	// In hand first, then on the back, so that the weapon changes hands once in the whole run.
	const FPhoto SpearPhotos[] = { // the blow lands at 0.1 and is held to 0.15
		{ TEXT("held_play"), false, EDo::Stand, 0, EFrom::Play },
		{ TEXT("held_front"), false, EDo::Stand, 0, EFrom::Front },
		{ TEXT("held_whole"), false, EDo::Stand, 0, EFrom::Whole },
		{ TEXT("windup_play"), false, EDo::Blow, 0.04f, EFrom::Play },
		{ TEXT("thrust_play"), false, EDo::Blow, 0.135f, EFrom::Play },
		{ TEXT("recover_play"), false, EDo::Blow, 0.3f, EFrom::Play },
		{ TEXT("thrust_side"), false, EDo::Blow, 0.135f, EFrom::Side },
		{ TEXT("back_play"), true, EDo::Stand, 0, EFrom::Play },
		{ TEXT("back_close"), true, EDo::Stand, 0, EFrom::Back },
	};
	const FPhoto BowPhotos[] = {
		{ TEXT("held_play"), false, EDo::Stand, 0, EFrom::Play },
		{ TEXT("held_front"), false, EDo::Stand, 0, EFrom::Front },
		{ TEXT("held_whole"), false, EDo::Stand, 0, EFrom::Whole },
		{ TEXT("draw_play"), false, EDo::Draw, 0, EFrom::Play },
		{ TEXT("draw_whole"), false, EDo::Draw, 0, EFrom::Whole },
		{ TEXT("draw_left"), false, EDo::Draw, 0, EFrom::Left },
		{ TEXT("loose_play"), false, EDo::Loose, 0.06f, EFrom::Play },
		{ TEXT("back_play"), true, EDo::Stand, 0, EFrom::Play },
		{ TEXT("back_close"), true, EDo::Stand, 0, EFrom::Back },
	};
	const FPhoto MaulPhotos[] = { // the blow lands at 0.18 and is held to 0.24
		{ TEXT("held_play"), false, EDo::Stand, 0, EFrom::Play },
		{ TEXT("held_front"), false, EDo::Stand, 0, EFrom::Front },
		{ TEXT("held_whole"), false, EDo::Stand, 0, EFrom::Whole },
		{ TEXT("windup_play"), false, EDo::Blow, 0.12f, EFrom::Play },
		{ TEXT("strike_play"), false, EDo::Blow, 0.2f, EFrom::Play },
		{ TEXT("recover_play"), false, EDo::Blow, 0.36f, EFrom::Play },
		{ TEXT("strike_side"), false, EDo::Blow, 0.2f, EFrom::Side },
		{ TEXT("back_play"), true, EDo::Stand, 0, EFrom::Play },
		{ TEXT("back_close"), true, EDo::Stand, 0, EFrom::Back },
	};
	const FPhoto PulsePhotos[] = { // the bolt leaves at 0.11. The drum turns all through the cast, and the light fills with the charge
		{ TEXT("held_play"), false, EDo::Stand, 0, EFrom::Play },
		{ TEXT("held_front"), false, EDo::Stand, 0, EFrom::Front },
		{ TEXT("held_whole"), false, EDo::Stand, 0, EFrom::Whole },
		{ TEXT("cast_play"), false, EDo::Blow, 0.05f, EFrom::Play },
		{ TEXT("recover_play"), false, EDo::Blow, 0.3f, EFrom::Play },
		{ TEXT("cast_side"), false, EDo::Blow, 0.12f, EFrom::Side },
		{ TEXT("charge_play"), false, EDo::Charge, 0.8f, EFrom::Play },
		{ TEXT("charge_front"), false, EDo::Charge, 0.8f, EFrom::Front },
		{ TEXT("back_play"), true, EDo::Stand, 0, EFrom::Play },
		{ TEXT("back_close"), true, EDo::Stand, 0, EFrom::Back },
	};
	const FPhoto MenderPhotos[] = { // the fan is open in her hand and folded on her back
		{ TEXT("held_play"), false, EDo::Stand, 0, EFrom::Play },
		{ TEXT("held_front"), false, EDo::Stand, 0, EFrom::Front },
		{ TEXT("held_whole"), false, EDo::Stand, 0, EFrom::Whole },
		{ TEXT("cast_play"), false, EDo::Blow, 0.12f, EFrom::Play },
		{ TEXT("recover_play"), false, EDo::Blow, 0.3f, EFrom::Play },
		{ TEXT("cast_side"), false, EDo::Blow, 0.12f, EFrom::Side },
		{ TEXT("back_play"), true, EDo::Stand, 0, EFrom::Play },
		{ TEXT("back_close"), true, EDo::Stand, 0, EFrom::Back },
	};
	/** A weapon to photograph. Long is its long axis and Middle a point half way along it, in its own space. */
	struct FSubject { const TCHAR* Name; ECalItem Kind; ECalyxWeapon Weapon; EAxis::Type Long; FVector Middle; TConstArrayView<FPhoto> Photos; };
	const FSubject Subjects[] = {
		{ TEXT("ArcSpear"), ECalItem::ArcSpear, ECalyxWeapon::Spear, EAxis::X, FVector(36, 0, 0), SpearPhotos },
		{ TEXT("HunterBow"), ECalItem::HunterBow, ECalyxWeapon::Bow, EAxis::Z, FVector(-8, 0, 0), BowPhotos },
		{ TEXT("ShockMaul"), ECalItem::ShockMaul, ECalyxWeapon::Maul, EAxis::X, FVector(36, 0, 0), MaulPhotos },
		{ TEXT("PulseStaff"), ECalItem::PulseStaff, ECalyxWeapon::Pulse, EAxis::X, FVector(10, 0, 0), PulsePhotos },
		{ TEXT("MenderStaff"), ECalItem::MenderStaff, ECalyxWeapon::Mender, EAxis::X, FVector(5, 0, 0), MenderPhotos },
	};
	const FSubject* SubjectOf(const FString& Name)
	{
		for (const FSubject& One : Subjects) if (Name.Equals(One.Name, ESearchCase::IgnoreCase)) return &One;
		return nullptr;
	}

	/** The mesh that draws it. The character keeps the spear and the bow, SeekerImplementsComponent makes the others as they are needed. */
	UStaticMeshComponent* PartOf(const ACalyxCharacter& Seeker, ECalyxWeapon Weapon)
	{
		const USeekerImplementsComponent::FFacts* Made = USeekerImplementsComponent::Facts(Weapon);
		const FString Name = Made ? FString(TEXT("Implement")) + Made->Name : FString(Weapon == ECalyxWeapon::Bow ? TEXT("Bow") : TEXT("Spear"));
		TInlineComponentArray<UStaticMeshComponent*> Parts(&Seeker);
		for (UStaticMeshComponent* Part : Parts) if (Made ? Part->GetName().StartsWith(Name) : Part->GetName() == Name) return Part;
		return nullptr;
	}

	bool Named(const FString& Name, ECalRarity& Out)
	{
		for (int32 Q = 0; Q < int32(ECalRarity::Count); ++Q)
			if (Name.Equals(CalyxGear::QualityName(ECalRarity(Q)), ESearchCase::IgnoreCase)) { Out = ECalRarity(Q); return true; }
		return false;
	}

	/** An item of this quality in the public outfit, which is all a real one sends. It takes the first slot if she does not carry the weapon. */
	bool Wear(const ACalyxCharacter& Seeker, const FSubject& Of, const FString& Name)
	{
		ECalRarity Quality = ECalRarity::Common;
		if (!Seeker.Outfit || (!Named(Name, Quality) && !Name.Equals(TEXT("Off"), ESearchCase::IgnoreCase))) return false;
		FCalOutfit Out = Seeker.Outfit->AppliedProfile();
		Out.bActive = !Name.Equals(TEXT("Off"), ESearchCase::IgnoreCase);
		if (Out.Primary != Of.Weapon && Out.Secondary != Of.Weapon) Out.Primary = Of.Weapon;
		Out.SetQuality(Out.Primary == Of.Weapon ? ECalSlot::Primary : ECalSlot::Secondary, Quality);
		Seeker.Outfit->ApplyProfile(Out);
		return true;
	}

	/** A guest fights with the spear and the bow only. For the pictures she gets another pair, in this process and nowhere else. */
	bool Arm(const ACalyxCharacter& Seeker, ECalyxWeapon Weapon)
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

	/** Whether the weapon shows what the table says. */
	bool Shows(const ACalyxCharacter& Seeker, const FSubject& Of, const FString& Name)
	{
		ECalRarity Quality = ECalRarity::Common;
		const UStaticMeshComponent* Part = PartOf(Seeker, Of.Weapon);
		if (!Part || !Part->GetStaticMesh() || !Named(Name, Quality)) return false;
		const CalyxGearLooks::FLook Look = CalyxGearLooks::Of(Of.Kind, Quality);
		return FSoftObjectPath(Part->GetStaticMesh()) == Look.Mesh && (Look.Material.IsNull() || FSoftObjectPath(Part->GetMaterial(0)) == Look.Material);
	}

	void Ask(const TArray<FString>& Args, UWorld* World, const TCHAR* Usage)
	{
		const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		const ACalyxCharacter* Seeker = PC ? Cast<ACalyxCharacter>(PC->GetPawn()) : nullptr;
		const FSubject* Of = Args.Num() == 2 ? SubjectOf(Args[0]) : nullptr;
		if (!Seeker || !Of || !Wear(*Seeker, *Of, Args[1])) UE_LOG(LogCalyx, Warning, TEXT("%s, with a Seeker in the world."), Usage);
	}
	FAutoConsoleCommandWithWorldAndArgs GGearLook(TEXT("Calyx.GearLook"), TEXT("A weapon you carry as Common, Uncommon, Rare or Epic, or Off. Your own view only."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			Ask(Args, World, TEXT("Calyx.GearLook ArcSpear|HunterBow|ShockMaul|PulseStaff|MenderStaff Common|Uncommon|Rare|Epic|Off"));
		}));
	FAutoConsoleCommandWithWorldAndArgs GSpearLook(TEXT("Calyx.SpearLook"), TEXT("Your Arc-Spear as Common, Uncommon, Rare or Epic, or Off. Your own view only."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			TArray<FString> Full{ TEXT("ArcSpear") };
			Full.Append(Args);
			Ask(Full, World, TEXT("Calyx.SpearLook Common|Uncommon|Rare|Epic|Off"));
		}));

	constexpr float Yaw = 30.f;          // the sun comes from behind her left shoulder
	constexpr float Slow = 0.1f;         // pace of a blow, so a slow frame cannot miss it

	class FLookRun
	{
	public:
		FLookRun()
		{
			FParse::Value(FCommandLine::Get(), TEXT("-CalyxGearLooks="), Folder);
			FString Only;
			FParse::Value(FCommandLine::Get(), TEXT("-CalyxGearLookOnly="), Only, false);
			Only.ParseIntoArray(Wanted, TEXT(","));
			if (!Wanted.Num()) for (int32 Q = 0; Q < int32(ECalRarity::Count); ++Q) Wanted.Add(CalyxGear::QualityName(ECalRarity(Q)));
			FString Name = TEXT("ArcSpear");
			FParse::Value(FCommandLine::Get(), TEXT("-CalyxGearLookOf="), Name);
			Of = SubjectOf(Name);
			if (Of) while (FirstOnBack < Of->Photos.Num() && !Of->Photos[FirstOnBack].bBack) ++FirstOnBack;
			Started = FPlatformTime::Seconds();
		}

		bool Tick(float)
		{
			if (!Of) return End(false, TEXT("no weapon has that name"));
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
				if (!Arm(*Me, Of->Weapon)) return End(false, TEXT("could not hand her the weapon"));
				TArray<FString> Names;
				for (const FPhoto& Each : Of->Photos) Names.Add(Each.Name);
				UE_LOG(LogCalyx, Display, TEXT("GEARLOOK shots %s"), *FString::Join(Names, TEXT(",")));
				for (const FString& Each : Wanted) // loaded up front, so their textures and shaders are ready in time
				{
					ECalRarity Quality = ECalRarity::Common;
					if (!Named(Each, Quality)) return End(false, TEXT("no quality is called ") + Each);
					const CalyxGearLooks::FLook Asked = CalyxGearLooks::Of(Of->Kind, Quality);
					UStaticMesh* Mesh = Cast<UStaticMesh>(Asked.Mesh.TryLoad());
					UObject* Finish = Asked.Material.TryLoad();
					if (!Mesh || (!Asked.Material.IsNull() && !Finish)) return End(false, TEXT("an asset is missing for ") + Each);
					Kept.Emplace(Mesh);
					Kept.Emplace(Finish);
					UE_LOG(LogCalyx, Display, TEXT("GEARLOOK mesh %s %s levels=%d triangles=%d,%d,%d materials=%d"), *Each, *Mesh->GetName(), Mesh->GetNumLODs(),
						Mesh->GetNumTriangles(0), Mesh->GetNumTriangles(1), Mesh->GetNumTriangles(2), Mesh->GetStaticMaterials().Num());
				}
				Until = Now + 8.0;
			}
			PC->SetControlRotation(FRotator(-6.f, Yaw, 0.f));
			const bool bBusy = FAssetCompilingManager::Get().GetNumRemainingAssets() > 0;
			if (Look < 0)
			{
				if (bBusy || Now < Until) return true;
				Look = 0;
				return Begin(*Me, Now);
			}
			const FPhoto& Photo = Of->Photos[Shot];
			const int32 NumPhotos = Of->Photos.Num();
			if (bTaken)
			{
				if (FScreenshotRequest::IsScreenshotRequested() || Now < Until) return true;
				UGameplayStatics::SetGlobalTimeDilation(World, 1.f);
				if (Photo.Do == EDo::Draw) Me->Combat->PrimaryReleased();
				if (Photo.Do == EDo::Charge) Me->Combat->Guard(false);
				bTaken = false;
				// Every quality in hand, then every quality on the back.
				if (++Shot == FirstOnBack || Shot == NumPhotos)
				{
					const bool bHeld = Shot == FirstOnBack;
					if (++Look == Wanted.Num())
					{
						if (!bHeld) return End(true, FString::Printf(TEXT("%d pictures"), Wanted.Num() * NumPhotos));
						Look = 0;
					}
					else Shot = bHeld ? 0 : FirstOnBack;
				}
				return Begin(*Me, Now);
			}
			// The right weapon first. A swap takes a moment and the cape another.
			const bool bReady = (Me->PoseInput.Held == Of->Weapon) != Photo.bBack;
			if (!bReady || Me->PoseInput.SwapTime >= 0)
			{
				if (!bReady && Now >= NextAsk) { Me->Combat->RequestSwap(); NextAsk = Now + 1.5; }
				if (Now - Since > 20.0) return End(false, FString::Printf(TEXT("the swap for %s never finished"), Photo.Name));
				Until = Now + 1.0;
				return true;
			}
			Aim(*PC, *Me, Photo.From);
			if (bBusy || Now < Until) return true;
			if (Photo.Do == EDo::Draw || Photo.Do == EDo::Loose)
			{
				if (!bPressed)
				{
					bPressed = true;
					Me->Combat->PrimaryPressed();
					Until = Now + 1.6; // full draw takes 0.65
					Since = Until;
					return true;
				}
				if (Photo.Do == EDo::Draw && Me->Combat->Draw01() < 0.99f) return End(false, TEXT("the bow was not drawn"));
				if (Photo.Do == EDo::Loose)
				{
					if (!bReleased)
					{
						bReleased = true;
						UGameplayStatics::SetGlobalTimeDilation(World, Slow);
						Me->Combat->PrimaryReleased();
						return true;
					}
					if (Me->PoseInput.Action != ECalAction::Arrow) return Now - Since < 10.0 ? true : End(false, TEXT("the arrow never left"));
					if (Me->PoseInput.ActionAge < Photo.At) return true;
				}
			}
			if (Photo.Do == EDo::Charge)
			{
				if (!bPressed) { bPressed = true; Since = Now; Me->Combat->Guard(true); return true; }
				if (Me->PoseInput.Charge < Photo.At) return Now - Since < 10.0 ? true : End(false, TEXT("the staff never charged"));
			}
			if (Photo.Do == EDo::Blow)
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
				if (Me->PoseInput.Action == ECalAction::None || CalyxWeapons::WeaponFor(Me->PoseInput.Action) != Of->Weapon)
					return Now - Since < 10.0 ? true : End(false, TEXT("the blow never began"));
				if (Me->PoseInput.ActionAge < Photo.At) return true;
			}
			if (!Shows(*Me, *Of, Wanted[Look])) return End(false, FString::Printf(TEXT("the %s does not show %s"), Of->Name, *Wanted[Look]));
			FScreenshotRequest::RequestScreenshot(Folder / FString::Printf(TEXT("%s_%s.png"), Photo.Name, *Wanted[Look].ToLower()), false, false);
			bTaken = true;
			Until = Now + 0.15;
			return true;
		}

	private:
		bool Begin(const ACalyxCharacter& Me, double Now)
		{
			const bool bChange = Shot == 0 || Shot == FirstOnBack;
			if (bChange && !Wear(Me, *Of, Wanted[Look])) return End(false, TEXT("could not put on ") + Wanted[Look]);
			bPressed = bReleased = false;
			Since = Now;
			Until = Now + (bChange ? 1.2 : 0.6);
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
			const UStaticMeshComponent* Part = PartOf(Me, Of->Weapon);
			if (!Part) return;
			const FTransform T = Part->GetComponentTransform();
			const FVector Along = T.GetUnitAxis(Of->Long), Body = Me.GetActorLocation();
			const float Facing = Me.GetActorRotation().Yaw;
			FVector Focus = Body + FVector(0, 0, 10), Eye;
			float Lens = 82.f;
			switch (From)
			{
			case EFrom::Side: Eye = Focus + FRotator(0, Facing + 80.f, 0).Vector() * 400.f + FVector(0, 0, 40); break;
			case EFrom::Left: Eye = Focus + FRotator(0, Facing - 80.f, 0).Vector() * 400.f + FVector(0, 0, 40); break;
			case EFrom::Front: Eye = Focus + FRotator(0, Facing + 30.f, 0).Vector() * 400.f + FVector(0, 0, 40); break;
			case EFrom::Back: Focus = Body + FVector(0, 0, 82); Eye = Focus + FRotator(0, Facing + 165.f, 0).Vector() * 250.f + FVector(0, 0, 15); Lens = 50.f; break;
			default:
			{
				// Square to the shaft, on the side away from her. A bow is seen in profile.
				FVector Out = Of->Weapon == ECalyxWeapon::Bow ? -T.GetUnitAxis(EAxis::Y) : FVector::CrossProduct(Along, FVector::UpVector).GetSafeNormal();
				if (Out.IsNearlyZero()) Out = FRotator(0, Facing + 90.f, 0).Vector();
				if ((Out | FRotator(0, Facing + 90.f, 0).Vector()) * (Of->Weapon == ECalyxWeapon::Bow ? -1.f : 1.f) < 0) Out = -Out;
				Focus = T.TransformPosition(Of->Middle);
				Eye = Focus + Out * 285.f + FVector(0, 0, 20);
				Lens = 50.f;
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

		const FSubject* Of = nullptr;
		FString Folder;
		TArray<FString> Wanted;
		TArray<TStrongObjectPtr<UObject>> Kept;
		TWeakObjectPtr<ACameraActor> Camera;
		double Started = 0, Until = 0, Since = 0, NextAsk = 0;
		int32 Look = INDEX_NONE, Shot = 0, FirstOnBack = 0;
		bool bPlaced = false, bTaken = false, bPressed = false, bReleased = false;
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
