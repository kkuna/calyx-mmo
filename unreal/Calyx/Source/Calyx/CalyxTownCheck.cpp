// Development only. Sunreach's town project on a real local server: two Seekers pay for it, the server restarts, and a third arrives afterwards.
//   -CalyxTownCheck=server  hosts, and moves each Seeker to the board or the forge. With -CalyxTownSeed it first writes three Seekers with
//                           materials into the isolated save of -CalyxProfileTest=<id>
//   -CalyxTownCheck=one     carries most of the bill. Waits for the first gift, then gives everything, pressing twice each time
//   -CalyxTownCheck=two     reads the board and gives with real key presses, pays the last of it and watches the lane light up
//   -CalyxTownCheck=three   comes after the restart: the lane is lit, the names are on the board, and the kettle can be brewed
// Pictures go to -CalyxTownShots=<dir>. scripts/check_town.py drives all of it.
#include "Calyx.h"

#if WITH_EDITOR && !UE_BUILD_SHIPPING

#include "CalyxCharacter.h"
#include "CalyxCraft.h"
#include "CalyxGear.h"
#include "CalyxJobPanel.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileStore.h"
#include "CalyxTown.h"
#include "CalyxWorld.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "InputKeyEventArgs.h"
#include "LodgeBoard.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "SunreachCamp.h"
#include "SunreachGather.h"
#include "UnrealClient.h"

namespace CalyxTownCheck
{
namespace
{
	constexpr int32 Id = CalyxTown::Lanterns;
	constexpr int32 Kettle = 5;
	const TCHAR* const Names[] = { TEXT("Town One"), TEXT("Town Two"), TEXT("Town Three") };
	FCalTownSum Bill() { return CalyxTown::Find(Id)->Bill; }
	/** What the second Seeker pays at the end, after a first 25 shards. The first Seeker brings the rest. */
	const FCalTownSum Last(475, 10, 30);

	bool End(bool bPassed, const FString& Detail)
	{
		UE_LOG(LogCalyx, Display, TEXT("TOWNCHECK %s %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"), *Detail);
		FPlatformMisc::RequestExit(false);
		return false;
	}

	UWorld* GameWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
			if (Context.WorldType == EWorldType::Game && Context.World()) return Context.World();
		return nullptr;
	}

	void Seed()
	{
		FString Test, Path, Error;
		// Never anywhere but an isolated test save.
		if (!FParse::Value(FCommandLine::Get(), TEXT("CalyxProfileTest="), Test) || Test.IsEmpty()
			|| !UCalyxProfileWorldSubsystem::ResolveDatabasePath(Path, Error) || !Path.Contains(TEXT("ProfileTests")))
		{
			End(false, TEXT("needs -CalyxProfileTest=<id>"));
			return;
		}
		const FCalTownSum Carried[] = {
			{ Bill().Shards - Last.Shards - 25, Bill().Salvage - Last.Salvage, Bill().Sunleaf - Last.Sunleaf },
			{ Last.Shards + 25 + 300, Last.Salvage + 5, Last.Sunleaf },
			{ 900, 8, 12 } };
		FString Failed;
		FRandomStream Dice(7);
		{
			FCalyxProfileStore Store(Path);
			const auto Note = [&Failed](FCalSaveResult Result) { if (!Result.bOk) Failed = Result.Error; };
			for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
			{
				FCalProgress State = CalyxGear::Starter(Names[I], FCalLook());
				State.XP = CalyxGear::LevelXP(6);
				State.Shards = Carried[I].Shards;
				State.Salvage = Carried[I].Salvage;
				State.Items.RemoveAll([](const FCalItemRow& Row) { return Row.Kind == ECalItem::HealingSalve; });
				FCalItemRow Row;
				Row.Id = FGuid::NewGuid();
				Row.Kind = ECalItem::Sunleaf;
				Row.Quantity = Carried[I].Sunleaf;
				State.Items.Add(Row);
				// Something for the temper page: a small piece, where a level can add nothing, and a big one.
				for (const ECalItem Kind : { ECalItem::ReedCharm, ECalItem::FoundryCuirass })
				{
					const ECalSlot Slot = CalyxGear::Info(Kind).Slot;
					State.Items.RemoveAll([Slot](const FCalItemRow& Old) { return Old.Equipped == Slot; });
					Row = CalyxGear::Roll(Kind, 4, ECalRarity::Uncommon, Dice);
					Row.Id = FGuid::NewGuid();
					Row.Equipped = Slot;
					State.Items.Add(Row);
				}
				if (!CalyxGear::IsValid(State)) { Failed = TEXT("a made-up Seeker is not a valid one"); break; }
				const FGuid Session = FGuid::NewGuid();
				Store.Open(I + 1, Session, [](FCalSaveResult) {}); // an empty slot is no mistake here
				Store.Create(I + 1, Session, State, Note);
				Store.Close(I + 1, Session, Note);
				Store.Flush();
			}
		}
		if (!Failed.IsEmpty()) { End(false, TEXT("the test Seekers were not saved: ") + Failed); return; }
		UE_LOG(LogCalyx, Display, TEXT("TOWNCHECK SEEDED"));
	}

	/** Puts every Seeker at the board once, and the third at the forge after a while there. */
	bool Host(TMap<FString, double>& Arrived)
	{
		UWorld* World = GameWorld();
		const double Now = FPlatformTime::Seconds();
		for (TActorIterator<ACalyxCharacter> It(World); World && It; ++It)
		{
			if (!It->Profile || !It->Profile->Playing()) continue;
			const FString& Name = It->Profile->Progress().Name;
			const int32 Who = Name == Names[0] ? 0 : Name == Names[1] ? 1 : 2;
			const FVector Up(0, 0, It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 4.f);
			const double Since = Arrived.Contains(Name) ? Now - Arrived[Name] : -1;
			if (Since < 0)
			{
				const FVector Look = TownBoardSign() - TownBoardStand();
				if (It->TeleportTo(TownBoardStand() + FVector(Who == 0 ? 75 : 0, 0, 0) + Up, FRotator(0, Look.Rotation().Yaw, 0), false, true)) Arrived.Add(Name, Now);
			}
			else if (Who == 2 && Since > 22 && !SunreachGather::AtForge(**It))
			{
				It->TeleportTo(SunreachForgePosition() + Up, It->GetActorRotation(), false, true);
			}
		}
		return true;
	}

	class FSeeker
	{
	public:
		explicit FSeeker(int32 InWho) : Who(InWho)
		{
			FParse::Value(FCommandLine::Get(), TEXT("CalyxTownShots="), Folder);
			Started = FPlatformTime::Seconds();
		}

		bool Tick(float)
		{
			Now = FPlatformTime::Seconds();
			if (Now - Started > 150) return End(false, FString::Printf(TEXT("step %d never finished"), Step));
			UWorld* World = GameWorld();
			ACalyxController* PC = World ? Cast<ACalyxController>(World->GetFirstPlayerController()) : nullptr;
			ACalyxCharacter* Me = PC ? Cast<ACalyxCharacter>(PC->GetPawn()) : nullptr;
			if (!Me || !Me->Profile || !Me->HasActorBegunPlay()) return true;
			UCalyxProfileComponent& Profile = *Me->Profile;
			if (!Profile.Playing())
			{
				if (Profile.Busy() || Now < Until) return true;
				Until = Now + 1;
				if (Profile.Step() == ECalProfileStep::Choose) Profile.ServerOpen(Who + 1);
				else if (Profile.Step() == ECalProfileStep::Ready) Profile.ServerEnter();
				else return End(false, TEXT("could not enter: ") + Profile.Notice());
				return true;
			}
			if (Held.IsValid())
			{
				if (Now < KeyUp) return true;
				Send(*PC, Held, false);
				Held = EKeys::Invalid;
				Until = Now + .35;
				return true;
			}
			if (Now < Until || FScreenshotRequest::IsScreenshotRequested()) return true;
			return Who == 0 ? Give(Profile) : Who == 1 ? Read(*PC, *Me) : Arrive(*PC, *Me);
		}

	private:
		void Next(double Wait = .3) { ++Step; Until = Now + Wait; }
		void Press(ACalyxController& PC, const FKey& Key) { Send(PC, Key, true); Held = Key; KeyUp = Now + .12; }
		static void Send(ACalyxController& PC, const FKey& Key, bool bDown)
		{
			PC.InputKey(FInputKeyEventArgs(PC.GetWorld()->GetGameViewport() ? PC.GetWorld()->GetGameViewport()->Viewport : nullptr,
				UInputDeviceLibrary::GetDefaultInputDevice(), Key, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
		}
		void Shot(const TCHAR* Name) const { if (!Folder.IsEmpty()) FScreenshotRequest::RequestScreenshot(Folder / (FString(Name) + TEXT(".png")), false, false); }
		/** Looks along the lane from above its west end, or back at the player's own view. */
		void Look(ACalyxController& PC, const FVector* From = nullptr, const FVector* At = nullptr)
		{
			if (!Camera.IsValid())
			{
				Camera = PC.GetWorld()->SpawnActor<ACameraActor>();
				Camera->GetCameraComponent()->bConstrainAspectRatio = false;
				Camera->GetCameraComponent()->SetFieldOfView(75.f);
			}
			if (From) Camera->SetActorLocationAndRotation(*From, (*At - *From).Rotation());
			PC.SetViewTarget(From ? static_cast<AActor*>(Camera.Get()) : PC.GetPawn());
			if (AHUD* Hud = PC.GetHUD()) Hud->bShowHUD = !From;
		}
		static bool Owns(const FCalProgress& P, FCalTownSum Want)
		{
			return P.Shards == Want.Shards && P.Salvage == Want.Salvage && CalyxCraft::LeafCount(P) == Want.Sunleaf;
		}

		/** The first Seeker. Each material in one press, sent twice as a double click would. */
		bool Give(UCalyxProfileComponent& Profile)
		{
			const FCalTownWorks* Works = CalyxTown::Works(Profile.Town(), Id);
			if (Step == 0)
			{
				if (!Profile.AtTownBoard() || !Works || Works->Givers.IsEmpty()) return true;
				if (Works->Givers[0].Name != Names[1] || Works->Given != FCalTownSum(25, 0, 0)) return End(false, TEXT("the first gift is not the friend's 25 shards"));
				Next();
				return true;
			}
			if (Profile.Busy()) return true;
			if (Step <= CalTownSupplies)
			{
				const int32 Seen = Profile.Progress().Revision;
				for (int32 Twice = 0; Twice < 2; ++Twice) Profile.ServerGive(Id, ECalTownSupply(Step - 1), MAX_int32, Seen);
				Next(1.5);
				return true;
			}
			if (!Owns(Profile.Progress(), {})) return End(false, TEXT("not everything was given: ") + Profile.Notice());
			if (Step == CalTownSupplies + 1)
			{
				if (!Works || Works->Given != FCalTownSum(Bill().Shards - Last.Shards, Bill().Salvage - Last.Salvage, Bill().Sunleaf - Last.Sunleaf))
					return End(false, TEXT("the board does not show both gifts"));
				UE_LOG(LogCalyx, Display, TEXT("TOWNCHECK GAVE"));
				Next();
				return true;
			}
			return CalyxTown::IsDone(Profile.Town(), Id) ? End(true, TEXT("gave, double presses counted once, and saw the friend finish it")) : true;
		}

		/** The second Seeker, with the keyboard only. */
		bool Read(ACalyxController& PC, ACalyxCharacter& Me)
		{
			UCalyxProfileComponent& Profile = *Me.Profile;
			const FCalTownWorks* Works = CalyxTown::Works(Profile.Town(), Id);
			const bool bOpen = PC.Jobs && PC.Jobs->Current() == ECalJobView::Town;
			if (Profile.Busy()) return true;
			switch (Step)
			{
			case 0: if (Profile.AtTownBoard()) Next(7); return true; // textures and shaders
			case 1: Look(PC, &LaneFrom, &LaneAt); Next(2.5); return true;
			case 2: Shot(TEXT("lane_dark")); Next(); return true;
			case 3: Look(PC, &BoardFrom, &BoardAt); Next(1.5); return true;
			case 4: Shot(TEXT("board_close")); Next(); return true;
			case 5: Look(PC); Next(1.5); return true;
			case 6: Shot(TEXT("board_prompt")); Next(); return true;
			case 7: Press(PC, EKeys::F); Next(1); return true;
			case 8: if (!bOpen) return End(false, TEXT("F did not open the board")); Shot(TEXT("panel_new")); Next(); return true;
			case 9: Press(PC, EKeys::Enter); Next(1.5); return true; // "Give 25" is the first button
			case 10:
				// The first Seeker may already be giving, so only this one's own line counts.
				if (!Works || Works->Givers.IsEmpty() || Works->Givers[0].Name != Names[1] || Works->Givers[0].Given != FCalTownSum(25, 0, 0))
					return End(false, TEXT("Enter did not give 25 shards: ") + Profile.Notice());
				Next();
				return true;
			case 11: // the other Seeker gives now
				if (!Works || CalyxTown::Left(Profile.Town(), Id) != Last) return true;
				Next(1);
				return true;
			case 12: Shot(TEXT("panel_shared")); Next(); return true;
			case 13: case 16: case 19:
				if (!bOpen) return End(false, TEXT("the board closed by itself"));
				if (Step > 13 && PC.Jobs->ChosenId() != FCalyxJobPanel::FirstSupplyId + (Step - 13) / 3) { Press(PC, EKeys::Down); return true; }
				Next(.2);
				return true;
			case 14: case 17: case 20: // to the last button, which gives everything that is still wanted
				if (PC.Jobs->FocusedButton() < PC.Jobs->Buttons().Num() - 1) { Press(PC, EKeys::Right); return true; }
				if (Step == 20)
				{
					Look(PC, &LaneFrom, &LaneAt);
				}
				Next(.2);
				return true;
			case 15: case 18: Press(PC, EKeys::Enter); Next(1.5); return true;
			case 21: Press(PC, EKeys::Enter); Next(1.9); return true;
			case 22:
				if (!CalyxTown::IsDone(Profile.Town(), Id)) return End(false, TEXT("the last gift did not finish it: ") + Profile.Notice());
				Shot(TEXT("lane_lighting"));
				Next(5);
				return true;
			case 23: Shot(TEXT("lane_lit")); Next(); return true;
			case 24: Look(PC); Next(1); return true;
			case 25: if (!bOpen) Press(PC, EKeys::F); Next(1); return true;
			case 26: Shot(TEXT("panel_done")); Next(); return true;
			default:
				if (!Owns(Profile.Progress(), { 300, 5, 0 })) return End(false, TEXT("the last gifts took the wrong amount"));
				return End(true, TEXT("read the board, paid the last of it and watched the lanterns go up"));
			}
		}

		/** The third Seeker, after the restart. */
		bool Arrive(ACalyxController& PC, ACalyxCharacter& Me)
		{
			UCalyxProfileComponent& Profile = *Me.Profile;
			const FCalTownWorks* Works = CalyxTown::Works(Profile.Town(), Id);
			if (Profile.Busy()) return true;
			switch (Step)
			{
			case 0:
				if (!Profile.AtTownBoard()) return true;
				if (!Works || !Works->bDone || Works->Given != Bill() || Works->Givers.Num() != 2 || Works->Givers[0].Name != Names[1] || Works->Givers[1].Name != Names[0])
					return End(false, TEXT("the finished board did not survive the restart"));
				Profile.ServerGive(Id, ECalTownSupply::Shards, 100, Profile.Progress().Revision); // must take nothing
				Next(7);
				return true;
			case 1:
				if (!Owns(Profile.Progress(), { 900, 8, 12 })) return End(false, TEXT("a finished board still took a gift"));
				Look(PC, &LaneFrom, &LaneAt);
				Next(2.5);
				return true;
			case 2: Shot(TEXT("late_lane")); Next(); return true;
			case 3: Look(PC, &LampFrom, &LampAt); Next(1.5); return true;
			case 4: Shot(TEXT("late_lanterns")); Next(); return true;
			case 5: Look(PC); if (SunreachGather::AtForge(Me)) Next(2); return true;
			case 6: Press(PC, EKeys::B); Next(1); return true;
			case 7: case 11: // the list: recipes, then tempering
			{
				const int32 Want = Step == 7 ? Kettle : FCalyxJobPanel::TemperId;
				if (!PC.Jobs || PC.Jobs->Current() != ECalJobView::Workshop) return End(false, TEXT("B did not open the Workshop"));
				if (PC.Jobs->RecipeId() != Want) { Press(PC, EKeys::Down); return true; }
				Next(.5);
				return true;
			}
			case 8: Shot(TEXT("kettle")); Next(); return true;
			case 9: Press(PC, EKeys::Enter); Next(1.5); return true;
			case 10:
				if (CalyxGear::ItemCount(Profile.Progress(), ECalItem::HealingSalve) != 3 || !Owns(Profile.Progress(), { 900, 7, 8 }))
					return End(false, TEXT("the kettle did not make three salves: ") + Profile.Notice());
				Next();
				return true;
			case 12: case 14: Shot(Step == 12 ? TEXT("temper_first") : TEXT("temper_last")); Next(); return true;
			case 13:
				if (PC.Jobs->ChosenPiece() != PC.Jobs->WornPieces().Last()) { Press(PC, EKeys::Right); return true; }
				Next(.5);
				return true;
			default: return End(true, TEXT("came after the restart, found it lit and brewed a kettle"));
			}
		}

		const FVector LaneFrom = FVector(-820, -2330, 330), LaneAt = FVector(500, -2090, 230);
		const FVector BoardFrom = FVector(330, -2330, 190), BoardAt = FVector(400, -2060, 150);
		const FVector LampFrom = FVector(420, -2330, 190), LampAt = FVector(900, -2010, 330);
		const int32 Who;
		FString Folder;
		FKey Held = EKeys::Invalid;
		TWeakObjectPtr<ACameraActor> Camera;
		double Started = 0, Now = 0, Until = 0, KeyUp = 0;
		int32 Step = 0;
	};

	const struct FTownCheckStart
	{
		FTownCheckStart()
		{
			FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
			{
				FString Part;
				if (!FParse::Value(FCommandLine::Get(), TEXT("CalyxTownCheck="), Part)) return;
				if (Part == TEXT("server"))
				{
					if (FParse::Param(FCommandLine::Get(), TEXT("CalyxTownSeed"))) Seed();
					FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Arrived = TMap<FString, double>()](float) mutable { return Host(Arrived); }), .25f);
					return;
				}
				TSharedRef<FSeeker> Run = MakeShared<FSeeker>(Part == TEXT("one") ? 0 : Part == TEXT("two") ? 1 : 2);
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt) { return Run->Tick(Dt); }));
			});
		}
	} TownCheckStart;
}
}

#endif
