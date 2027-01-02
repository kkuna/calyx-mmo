// Development only. One Seeker changes between pieces of every quality on a real local server while a friend who joined late looks on.
//   -CalyxLookPeer=server   writes a Seeker with the pieces into the isolated save of -CalyxProfileTest=<id>, before the world opens it
//   -CalyxLookPeer=owner    plays that Seeker, waits for the friend, then changes clothes through the same requests the gear sheet sends
//   -CalyxLookPeer=friend   makes a Seeker in slot 2, compares what the other one shows with CalyxGearLooks and takes pictures into -CalyxLookPeerShots=<dir>
//   -CalyxLookPeerPair=ShockMaul+HunterBow   for the server, owner and friend alike: the two weapons she carries. The Arc-Spear and the Hunter Bow without it
// scripts/check_look_peers.py drives all three.
#include "Calyx.h"

#if WITH_EDITOR && !UE_BUILD_SHIPPING

#include "BellowBull.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxGear.h"
#include "CalyxGearLooks.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileStore.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "ReachMachine.h"
#include "ScrapHound.h"
#include "SeekerAppearanceComponent.h"
#include "SeekerImplementsComponent.h"
#include "UnrealClient.h"

namespace CalyxLookPeer
{
namespace
{
	/** What the owner wears, one scene after another. The first is already on when the friend arrives. */
	struct FScene { const TCHAR* Name; ECalRarity Quality; bool bMantle; };
	const FScene Scenes[] = {
		{ TEXT("epic_late_join"), ECalRarity::Epic, false },
		{ TEXT("epic_mantle"), ECalRarity::Epic, true },
		{ TEXT("rare"), ECalRarity::Rare, false },
		{ TEXT("uncommon"), ECalRarity::Uncommon, false },
		{ TEXT("common"), ECalRarity::Common, false },
	};
	constexpr int32 NumScenes = UE_ARRAY_COUNT(Scenes);
	constexpr double SceneSeconds = 6.5;
	const TCHAR* const WeaponNames[] = { TEXT("ArcSpear"), TEXT("HunterBow"), TEXT("ShockMaul"), TEXT("PulseStaff"), TEXT("MenderStaff") }; // by ECalyxWeapon
	static_assert(UE_ARRAY_COUNT(WeaponNames) == CalyxRoster::WeaponCount);

	/** The two weapons of this run, first slot first. Empty when the switch makes no sense. */
	TArray<ECalyxWeapon> Pair()
	{
		FString Names = TEXT("ArcSpear+HunterBow"), First, Second;
		FParse::Value(FCommandLine::Get(), TEXT("CalyxLookPeerPair="), Names);
		TArray<ECalyxWeapon> Out;
		if (!Names.Split(TEXT("+"), &First, &Second)) return Out;
		for (const FString& Name : { First, Second })
			for (int32 W = 0; W < CalyxRoster::WeaponCount; ++W) if (Name == WeaponNames[W]) Out.AddUnique(ECalyxWeapon(W));
		if (Out.Num() != 2) Out.Reset();
		return Out;
	}
	TArray<ECalItem> Pieces()
	{
		TArray<ECalItem> Out{ ECalItem::ForgeVisor, ECalItem::FoundryCuirass };
		for (const ECalyxWeapon Weapon : Pair()) Out.Add(CalyxGear::WeaponKind(Weapon));
		return Out;
	}
	/** A weapon may sit in either slot, so it is found by kind. */
	const FCalItemRow* On(const FCalProgress& State, ECalItem Kind)
	{
		return State.Items.FindByPredicate([Kind](const FCalItemRow& Row) { return Row.Kind == Kind && Row.Equipped != ECalSlot::None; });
	}

	bool End(bool bPassed, const FString& Detail)
	{
		UE_LOG(LogCalyx, Display, TEXT("LOOKPEER %s %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"), *Detail);
		FPlatformMisc::RequestExit(false);
		return false;
	}

	void Seed()
	{
		FString Id, Path, Error;
		// Never anywhere but an isolated test save.
		if (!FParse::Value(FCommandLine::Get(), TEXT("CalyxProfileTest="), Id) || Id.IsEmpty()
			|| !UCalyxProfileWorldSubsystem::ResolveDatabasePath(Path, Error) || !Path.Contains(TEXT("ProfileTests")))
		{
			End(false, TEXT("needs -CalyxProfileTest=<id>"));
			return;
		}
		const TArray<ECalyxWeapon> Carried = Pair();
		if (Carried.Num() != 2) { End(false, TEXT("-CalyxLookPeerPair takes two different weapons")); return; }
		FCalLook Look;
		Look.Style = 2; // the fullest hair, under the helm
		FCalProgress State = CalyxGear::Starter(TEXT("Look One"), Look);
		State.XP = CalyxGear::LevelXP(6);
		for (int32* XP : { &State.SpearXP, &State.BowXP, &State.MaulXP, &State.PulseXP, &State.MenderXP }) *XP = CalyxGear::MasteryXP(2); // the fourth skill
		FRandomStream Dice(11);
		const auto Put = [&State, &Dice](ECalItem Kind, ECalRarity Quality, ECalSlot Worn)
		{
			FCalItemRow Row = CalyxGear::Roll(Kind, 2, Quality, Dice);
			Row.Id = FGuid::NewGuid();
			Row.Equipped = Worn;
			if (Worn != ECalSlot::None) State.Items.RemoveAll([Worn](const FCalItemRow& Old) { return Old.Equipped == Worn; });
			State.Items.Add(Row);
		};
		for (int32 Q = 0; Q < int32(ECalRarity::Count); ++Q)
			for (const ECalItem Kind : Pieces())
			{
				const ECalSlot Slot = Kind == CalyxGear::WeaponKind(Carried[0]) ? ECalSlot::Primary : Kind == CalyxGear::WeaponKind(Carried[1]) ? ECalSlot::Secondary : CalyxGear::Info(Kind).Slot;
				Put(Kind, ECalRarity(Q), ECalRarity(Q) == ECalRarity::Epic ? Slot : ECalSlot::None);
			}
		Put(ECalItem::HoundMantle, ECalRarity::Rare, ECalSlot::None);
		Put(ECalItem::ReedCharm, ECalRarity::Common, ECalSlot::None);
		FString Failed = CalyxGear::IsValid(State) ? FString() : FString(TEXT("the made-up Seeker is not a valid one"));
		if (Failed.IsEmpty())
		{
			FCalyxProfileStore Store(Path);
			const FGuid Session = FGuid::NewGuid();
			const auto Note = [&Failed](FCalSaveResult Result) { if (!Result.bOk) Failed = Result.Error; };
			Store.Open(1, Session, [](FCalSaveResult) {}); // an empty slot is no mistake here
			Store.Create(1, Session, State, Note);
			Store.Close(1, Session, Note);
			Store.Flush();
		}
		if (!Failed.IsEmpty()) { End(false, TEXT("the test Seeker was not saved: ") + Failed); return; }
		UE_LOG(LogCalyx, Display, TEXT("LOOKPEER SEEDED"));
	}

	FString NameOf(const UObject* Asset) { return Asset ? Asset->GetName() : FString(TEXT("nothing")); }

	class FPeer
	{
	public:
		explicit FPeer(bool bInOwner) : bOwner(bInOwner)
		{
			FParse::Value(FCommandLine::Get(), TEXT("CalyxLookPeerShots="), Folder);
			Started = FPlatformTime::Seconds();
		}

		bool Tick(float)
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - Started > 240) return End(false, FString::Printf(TEXT("took longer than 240 seconds, scene %d"), Scene));
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts()) if (Context.WorldType == EWorldType::Game) World = Context.World();
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			ACalyxCharacter* Me = PC ? Cast<ACalyxCharacter>(PC->GetPawn()) : nullptr;
			if (!Me || !Me->Profile || !Me->HasActorBegunPlay()) return true;
			UCalyxProfileComponent& Profile = *Me->Profile;
			if (!Profile.Playing())
			{
				if (Profile.Busy() || Now < NextAsk) return true;
				NextAsk = Now + 1.0;
				switch (Profile.Step())
				{
				case ECalProfileStep::Choose: Profile.ServerOpen(bOwner ? 1 : 2); break;
				case ECalProfileStep::Create: if (bOwner) return End(false, TEXT("slot 1 is empty")); Profile.ServerCreate(TEXT("Look Two"), FCalLook()); break;
				case ECalProfileStep::Ready: Profile.ServerEnter(); break;
				case ECalProfileStep::Failed: return End(false, Profile.Notice());
				default: break;
				}
				return true;
			}
			ACalyxCharacter* Friend = nullptr;
			for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
				if (*It != Me && It->Profile && It->Profile->Worn().bActive) Friend = *It; // what a Seeker wears is public, the rest of the profile is not
			static const bool bMove = FParse::Param(FCommandLine::Get(), TEXT("CalyxLookPeerMove"));
			if (bMove) return bOwner ? Run(*Me, Friend != nullptr, Now) : Follow(*PC, *Me, Friend, Now);
			static const bool bFight = FParse::Param(FCommandLine::Get(), TEXT("CalyxLookPeerFight"));
			if (bFight) return bOwner ? Fight(*PC, *Me, Friend != nullptr, Now) : Admire(*PC, *Me, Friend, Now);
			return bOwner ? Change(Profile, Friend != nullptr, Now) : Watch(*PC, *Me, Friend, Now);
		}

	private:
		// ---- Instead of clothes: one runs, stops and turns about, the other watches the feet ----
		bool Run(ACalyxCharacter& Me, bool bFriend, double Now)
		{
			if (!bToldReady) { bToldReady = true; UE_LOG(LogCalyx, Display, TEXT("LOOKPEER DRESSED")); }
			if (!bFriend) { Until = Now; return true; }
			if (Now - Until > 24) return End(true, TEXT("owner ran"));
			const double Round = FMath::Fmod(Now - Until, 4.); // there, straight back, stand
			const float Way = Round < 1.1 ? 1.f : Round < 2.2 ? -1.f : 0.f;
			if (Way != 0) Me.AddMovementInput(FVector(0, Way, 0));
			return true;
		}
		bool Follow(APlayerController& PC, ACalyxCharacter& Me, ACalyxCharacter* Friend, double Now)
		{
			if (!Friend) return Now - Started > 75 ? End(false, TEXT("nobody else was seen in 75 seconds")) : true;
			if (Scene < 0)
			{
				Scene = 0;
				Camera = PC.GetWorld()->SpawnActor<ACameraActor>();
				Camera->GetCameraComponent()->bConstrainAspectRatio = false;
				Camera->GetCameraComponent()->SetFieldOfView(38.f);
				PC.SetViewTarget(Camera.Get());
				Me.SetActorHiddenInGame(true);
				if (AHUD* Hud = PC.GetHUD()) Hud->bShowHUD = false;
				Until = Now + 8;
			}
			// The feet come from the last finished frame, and so does the report.
			// After a stall of the PC or the network the whole Seeker is put somewhere else. That is no slide, but it is counted.
			TInlineComponentArray<USkeletalMeshComponent*> Meshes(Friend);
			const double Step = FVector::Dist2D(Friend->GetMesh()->GetComponentLocation(), LastAt);
			LastAt = Friend->GetMesh()->GetComponentLocation();
			if (Step > 60 && Now > Until)
			{
				++Jumps;
				UE_LOG(LogCalyx, Display, TEXT("LOOKPEER JUMP the Seeker moved %.0f cm in a frame of %.0f ms, after picture %d"), Step, FApp::GetDeltaTime() * 1000, Shot);
				bWasDown[0] = bWasDown[1] = false;
			}
			for (const USkeletalMeshComponent* M : Meshes)
				if (M->GetFName() == TEXT("SeekerBody") && Now > Until && Step <= 60)
					for (int32 S = 0; S < 2; ++S)
					{
						const FVector Ball = M->GetSocketLocation(S ? TEXT("ball_r") : TEXT("ball_l"));
						const bool bDown = S ? Friend->PoseReport.bRightPlanted : Friend->PoseReport.bLeftPlanted;
						if (bDown && !bWasDown[S]) { Planted[S] = Ball; ++Plants; }
						else if (bDown) Drift = FMath::Max(Drift, FVector::Dist2D(Ball, Planted[S]));
						bWasDown[S] = bDown;
					}
			const FVector At = Friend->GetActorLocation() + Friend->GetVelocity() * FApp::GetDeltaTime(), From = At + FVector(560, 0, 18);
			Camera->SetActorLocationAndRotation(From, (At - From).Rotation());
			if (Now < Until) return true;
			const bool bRuns = Friend->GetVelocity().Size2D() > 300;
			if (Shot == 0 && !bRuns) return true; // begin with a run
			if (Shot < 24 && Now > NextAsk && !FScreenshotRequest::IsScreenshotRequested())
			{
				NextAsk = Now + 0.1;
				FScreenshotRequest::RequestScreenshot(Folder / FString::Printf(TEXT("moving_%02d.png"), Shot++), false, false);
			}
			if (Now - Until < 12) return true;
			UE_LOG(LogCalyx, Display, TEXT("LOOKPEER FEET %d plants, the worst wandered %.1f cm, %d jumps of the whole Seeker, clip %d"), Plants, Drift, Jumps, Friend->PoseReport.Clip);
			return End(Plants > 10 && Drift < 6, TEXT("friend watched the feet"));
		}
		FVector Planted[2];
		bool bWasDown[2] = {};
		FVector LastAt = FVector::ZeroVector;
		int32 Plants = 0, Jumps = 0;
		double Drift = 0;

		// ---- Or one fights the air with every attack of the weapon in her hand, and the other takes a picture of it all ----
		bool Fight(APlayerController& PC, ACalyxCharacter& Me, bool bFriend, double Now)
		{
			if (!bToldReady) { bToldReady = true; UE_LOG(LogCalyx, Display, TEXT("LOOKPEER DRESSED")); }
			if (!bFriend) { Until = Now + 9; return true; } // the friend's textures and shaders
			PC.SetControlRotation(FRotator(-3, 0, 0));
			const double T = Now - Until;
			if (T < 0) return true;
			const int32 Turn = int32(T / 2.5);
			const double At = T - Turn * 2.5;
			if (Turn >= 6) return End(true, TEXT("owner fought"));
			const bool bHold = Turn < 2 && At < 1.1;
			if (bHold != bHeld) { bHeld = bHold; bHold ? Me.Combat->PrimaryPressed() : Me.Combat->PrimaryReleased(); }
			if (Turn == 1) Me.AddMovementInput(FVector(0, -1, 0)); // the second time on the move
			if (Turn >= 2 && Asked < Turn) { Asked = Turn; Me.Combat->SkillPressed(Turn - 2); }
			return true;
		}
		bool Admire(APlayerController& PC, ACalyxCharacter& Me, ACalyxCharacter* Friend, double Now)
		{
			if (!Friend) return Now - Started > 75 ? End(false, TEXT("nobody else was seen in 75 seconds")) : true;
			if (Scene < 0)
			{
				Scene = 0;
				Camera = PC.GetWorld()->SpawnActor<ACameraActor>();
				Camera->GetCameraComponent()->bConstrainAspectRatio = false;
				Camera->GetCameraComponent()->SetFieldOfView(38.f);
				PC.SetViewTarget(Camera.Get());
				Me.SetActorHiddenInGame(true);
				if (AHUD* Hud = PC.GetHUD()) Hud->bShowHUD = false;
			}
			const FVector At = Friend->GetActorLocation() + Friend->GetVelocity() * FApp::GetDeltaTime() + FVector(30, 0, 10), From = At + FVector(260, 480, 40);
			Camera->SetActorLocationAndRotation(From, (At - From).Rotation());
			const FCalyxPoseInput& P = Friend->PoseInput;
			if (P.Action != ECalAction::None) Seen.Add(int32(P.Action));
			for (TActorIterator<AActor> It(PC.GetWorld()); It; ++It) // a machine that heard the fight may not stand in front of the camera
				if (!It->IsHidden() && (It->IsA<AReachMachine>() || It->IsA<AScrapHound>() || It->IsA<ABellowBull>())) It->SetActorHiddenInGame(true);
			if (Shot == 0 && !P.bDrawing && P.Action == ECalAction::None) return Now - Started < 120 ? true : End(false, TEXT("the other one never fought"));
			if (Shot < 72 && Now > NextAsk && !FScreenshotRequest::IsScreenshotRequested())
			{
				NextAsk = FMath::Max(NextAsk + 0.2, Now + 0.1);
				FScreenshotRequest::RequestScreenshot(Folder / FString::Printf(TEXT("fight_%02d.png"), Shot++), false, false);
			}
			if (Shot < 72 || FScreenshotRequest::IsScreenshotRequested()) return true;
			int32 Skills = 0;
			for (const int32 Kind : Seen) Skills += CalyxWeapons::Get(ECalAction(Kind)).SkillSlot >= 0;
			UE_LOG(LogCalyx, Display, TEXT("LOOKPEER ACTIONS %d kinds, %d of 4 skills"), Seen.Num(), Skills);
			return End(Skills == 4 && Seen.Num() > 4, TEXT("friend watched the fight"));
		}
		bool bHeld = false;
		int32 Asked = 0;
		TSet<int32> Seen;

		// ---- The one who changes clothes ----
		bool Change(UCalyxProfileComponent& Profile, bool bFriend, double Now)
		{
			if (Scene < 0)
			{
				if (!bToldReady) { bToldReady = true; UE_LOG(LogCalyx, Display, TEXT("LOOKPEER DRESSED")); } // the script lets the friend in now
				if (!bFriend) return true;
				Scene = 0;
				Until = Now + SceneSeconds + 6; // the friend's textures and shaders
				return true;
			}
			if (Now < Until) { if (Profile.Busy() || Now < NextAsk) return true; }
			else if (++Scene == NumScenes) return End(true, TEXT("owner wore every scene"));
			else Until = Now + SceneSeconds;
			NextAsk = Now + 0.15;
			// One request at a time, whatever is still different from the scene.
			const FScene& Want = Scenes[Scene];
			const FCalProgress& State = Profile.Progress();
			for (const ECalItem Kind : Pieces())
				if (const FCalItemRow* Has = On(State, Kind); !Has || CalyxGear::Quality(*Has) != Want.Quality)
					for (const FCalItemRow& Row : State.Items)
						if (Row.Kind == Kind && Row.Equipped == ECalSlot::None && Row.ItemLevel > 0 && Row.Quality == Want.Quality) { Profile.ServerEquip(Row.Id, true); return true; }
			const ECalItem Back = Want.bMantle ? ECalItem::HoundMantle : ECalItem::ReedCharm;
			if (const FCalItemRow* On = CalyxGear::Worn(State, ECalSlot::Back); Scene > 0 && (!On || On->Kind != Back))
				for (const FCalItemRow& Row : State.Items) if (Row.Kind == Back && Row.Equipped == ECalSlot::None) { Profile.ServerEquip(Row.Id, true); return true; }
			return true;
		}

		// ---- The friend ----
		bool Watch(APlayerController& PC, ACalyxCharacter& Me, ACalyxCharacter* Friend, double Now)
		{
			if (!Friend) return Now - Started > 75 ? End(false, TEXT("nobody else was seen in 75 seconds")) : true;
			if (Scene < 0)
			{
				Scene = 0;
				Camera = PC.GetWorld()->SpawnActor<ACameraActor>();
				Camera->GetCameraComponent()->bConstrainAspectRatio = false;
				Camera->GetCameraComponent()->SetFieldOfView(50.f);
				PC.SetViewTarget(Camera.Get());
				Me.SetActorHiddenInGame(true);
				if (AHUD* Hud = PC.GetHUD()) Hud->bShowHUD = false;
				Until = Now + 6;
			}
			const float Facing = Friend->GetActorRotation().Yaw;
			const FVector At = Friend->GetActorLocation() + FVector(0, 0, 15), From = At + FRotator(0, Facing + (Shot == 0 ? 155.f : 25.f), 0).Vector() * 330.f + FVector(0, 0, 45);
			Camera->SetActorLocationAndRotation(From, (At - From).Rotation());
			if (FScreenshotRequest::IsScreenshotRequested()) return true;

			const FScene& Want = Scenes[Scene];
			const FString Wrong = Compare(*Friend, Want);
			if (!Wrong.IsEmpty())
			{
				Last = Wrong;
				if (Shot > 0) return End(false, FString::Printf(TEXT("%s changed too early: %s"), Want.Name, *Wrong));
				if (Now - Started > 200) return End(false, FString::Printf(TEXT("%s was never seen: %s"), Want.Name, *Wrong));
				Until = FMath::Max(Until, Now + 1.0);
				return true;
			}
			if (Now < Until) return true;
			if (Shot < 2)
			{
				if (Shot == 0) UE_LOG(LogCalyx, Display, TEXT("LOOKPEER SEEN %s: %s"), Want.Name, *Said);
				if (!Folder.IsEmpty()) FScreenshotRequest::RequestScreenshot(Folder / FString::Printf(TEXT("friend_%s_%s.png"), Want.Name, Shot == 0 ? TEXT("back") : TEXT("front")), false, false);
				++Shot;
				Until = Now + 0.8;
				return true;
			}
			Shot = 0;
			Until = Now + 0.5;
			return ++Scene < NumScenes ? true : End(true, TEXT("friend saw every scene"));
		}

		/** What is on the other Seeker's body right now against the scene, by asset name. Empty when it matches. */
		FString Compare(const ACalyxCharacter& Friend, const FScene& Want)
		{
			const FCalOutfit& Worn = Friend.Profile->Worn();
			if (Friend.Profile->Progress().Items.Num()) return TEXT("the private bag reached a friend");
			const int32 Q = int32(Want.Quality);
			static const TCHAR* const Shape[] = { TEXT("Common"), TEXT("Common"), TEXT("Rare"), TEXT("Epic") };
			static const TCHAR* const Surface[] = { TEXT("Common"), TEXT("Uncommon"), TEXT("Rare"), TEXT("Epic") };
			const TArray<ECalyxWeapon> Carried = Pair();
			FString Wrong, Arms;
			TMap<FString, FString> Skins;
			TInlineComponentArray<UMeshComponent*> All(&Friend);
			for (const ECalyxWeapon Weapon : Carried)
			{
				// The character holds the spear and the bow. The others are made as they are needed, under a name that starts the same.
				const USeekerImplementsComponent::FFacts* Made = USeekerImplementsComponent::Facts(Weapon);
				const FString Part = Made ? FString(TEXT("Implement")) + Made->Name : FString(Weapon == ECalyxWeapon::Bow ? TEXT("Bow") : TEXT("Spear"));
				FString Mesh, Finish;
				for (const UMeshComponent* One : All)
					if (const UStaticMeshComponent* Static = Cast<UStaticMeshComponent>(One); Static && Static->IsVisible() && !Static->bHiddenInGame && (Made ? Static->GetName().StartsWith(Part) : Static->GetName() == Part))
						{ Mesh = NameOf(Static->GetStaticMesh()); Finish = NameOf(Static->GetMaterial(0)); }
				const TCHAR* Name = WeaponNames[int32(Weapon)];
				Arms += FString::Printf(TEXT("%s %s, "), *Mesh, *Finish);
				if (Mesh != FString::Printf(TEXT("SM_%s_%s"), Name, Shape[Q]) || Finish != FString::Printf(TEXT("MI_%s_%s"), Name, Surface[Q])) Wrong = Name;
			}
			for (const UMeshComponent* One : All)
			{
				if (!One->IsVisible() || One->bHiddenInGame) continue;
				if (const USkeletalMeshComponent* Skinned = Cast<USkeletalMeshComponent>(One)) Skins.Add(NameOf(Skinned->GetSkeletalMeshAsset()), NameOf(Skinned->GetMaterial(0)));
			}
			TArray<FString> Names;
			Skins.GenerateKeyArray(Names);
			Said = FString::Printf(TEXT("%s%s, helm finish %s"), *Arms, *FString::Join(Names, TEXT(" ")), *Skins.FindRef(TEXT("SKM_SalvorHelm")));
			if (Carried.Num() != 2 || CalyxGearLooks::QualityOf(Worn, Carried[0]) != Want.Quality || CalyxGearLooks::QualityOf(Worn, Carried[1]) != Want.Quality || (Worn.Back == 2) != Want.bMantle) return TEXT("another outfit, ") + Said;
			if (!Wrong.IsEmpty()) return Wrong + TEXT(", ") + Said;
			const bool bSalvor = Q >= int32(ECalRarity::Rare);
			if (Skins.Contains(TEXT("SKM_SalvorHelm")) != bSalvor || Skins.Contains(TEXT("SKM_ForgeVisor")) == bSalvor) return TEXT("head, ") + Said;
			if (Skins.Contains(TEXT("SKM_SalvorPauldrons")) != (bSalvor && !Want.bMantle) || Skins.Contains(TEXT("SKM_FoundrySpaulders")) != (!bSalvor && !Want.bMantle)) return TEXT("shoulders, ") + Said;
			if (bSalvor && Skins.FindRef(TEXT("SKM_SalvorHelm")) != (Q == int32(ECalRarity::Epic) ? TEXT("MI_Salvor_Epic") : TEXT("M_Salvor"))) return TEXT("finish, ") + Said;
			if (Skins.Contains(TEXT("SKM_SeekerDrape"))) return TEXT("the cape is out, ") + Said;
			return FString();
		}

		bool bOwner, bToldReady = false;
		FString Folder, Said, Last;
		TWeakObjectPtr<ACameraActor> Camera;
		double Started = 0, NextAsk = 0, Until = 0;
		int32 Scene = INDEX_NONE, Shot = 0;
	};

	const struct FPeerStart
	{
		FPeerStart()
		{
			FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
			{
				FString Part;
				if (!FParse::Value(FCommandLine::Get(), TEXT("CalyxLookPeer="), Part)) return;
				if (Part == TEXT("server")) { Seed(); return; }
				TSharedRef<FPeer> Run = MakeShared<FPeer>(Part == TEXT("owner"));
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt) { return Run->Tick(Dt); }));
			});
		}
	} PeerStart;
}
}

#endif
