// Development only. The debug menu in a real game: a local server and one player who uses the keyboard.
//   -CalyxDebugCheck=server  hosts. With -CalyxDebugSeed it first writes a Seeker into the isolated save of -CalyxProfileTest=<id>.
//                            It hits the player once before "No damage taken" is on and once after
//   -CalyxDebugCheck=play    opens the menu with F9 and works it with real key presses
//   -CalyxDebugCheck=again   after a restart: nothing is switched on any more, and every place can be reached
//   -CalyxDebugCheck=off     on a server without -CalyxDebug: F9 does nothing
//   -CalyxDebugCheck=refuse  that server. It makes the component a cheating client would need, by hand, and lets it ask for everything
// Pictures go to -CalyxDebugShots=<dir>. scripts/check_debug_menu.py drives all of it and reads the save afterwards.
#include "Calyx.h"

#if WITH_EDITOR && !UE_BUILD_SHIPPING

#include "CalyxCharacter.h"
#include "CalyxDebugComponent.h"
#include "CalyxDebugPanel.h"
#include "CalyxDebugPlaces.h"
#include "CalyxGear.h"
#include "CalyxJobs.h"
#include "CalyxMachineLevels.h"
#include "CalyxPacing.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileStore.h"
#include "CalyxRescue.h"
#include "CalyxWorld.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "HuntPlayerComponent.h"
#include "InputKeyEventArgs.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "ReachMachine.h"
#include "ScrapHound.h"
#include "UnrealClient.h"

namespace CalyxDebugCheck
{
namespace
{
	const TCHAR* const SeekerName = TEXT("Debug One");

	bool End(bool bPassed, const FString& Detail)
	{
		UE_LOG(LogCalyx, Display, TEXT("DEBUGCHECK %s %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"), *Detail);
		FPlatformMisc::RequestExit(false);
		return false;
	}

	void Note(const FString& Detail) { UE_LOG(LogCalyx, Display, TEXT("DEBUGCHECK MILESTONE %s"), *Detail); }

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
		FCalProgress State = CalyxGear::Starter(SeekerName, FCalLook());
		const FCalJobDef* Job = CalyxJobs::All().FindByPredicate([&State](const FCalJobDef& It) { return !It.Goals.IsEmpty() && CalyxJobs::Available(State, It.Id); });
		if (!Job || !CalyxJobs::Act(State, ECalJobVerb::Accept, Job->Giver, Job->Id, 0, Error)) { End(false, TEXT("no job to start with: ") + Error); return; }
		Error.Reset();
		{
			FCalyxProfileStore Store(Path);
			const auto Keep = [&Error](FCalSaveResult Result) { if (!Result.bOk) Error = Result.Error; };
			const FGuid Session = FGuid::NewGuid();
			Store.Open(1, Session, [](FCalSaveResult) {});
			Store.Create(1, Session, State, Keep);
			Store.Close(1, Session, Keep);
			Store.Flush();
		}
		if (!Error.IsEmpty()) { End(false, TEXT("the test Seeker was not saved: ") + Error); return; }
		UE_LOG(LogCalyx, Display, TEXT("DEBUGCHECK SEEDED"));
	}

	ACalyxCharacter* FirstSeeker()
	{
		UWorld* World = GameWorld();
		for (TActorIterator<ACalyxCharacter> It(World); World && It; ++It)
			if (It->Profile && It->Profile->Playing() && It->GetController()) return *It;
		return nullptr;
	}

	/** On the server: the same blow lands before the switch is thrown and does nothing after it. */
	bool Strike(int32& Step)
	{
		ACalyxCharacter* Seeker = FirstSeeker();
		UCalyxDebugComponent* Debug = UCalyxDebugComponent::Of(Seeker);
		if (!Seeker || !Debug || Seeker->Hunt->IsInvulnerable() || !Seeker->CanAct()) return true;
		const bool bSafe = Debug->IsOn(TEXT("character.no-damage"));
		if (Step == 0 && !bSafe)
		{
			const int32 Before = Seeker->Hunt->Hp;
			Seeker->Hunt->ServerApplyDamage(30, Seeker->GetActorLocation() + FVector(200, 0, 0));
			if (Seeker->Hunt->Hp >= Before) return true; // evading, perhaps. Try again
			Note(FString::Printf(TEXT("a blow took health from %d to %d"), Before, Seeker->Hunt->Hp));
			Step = 1;
		}
		else if (Step == 1 && bSafe)
		{
			const int32 Before = Seeker->Hunt->Hp;
			for (int32 I = 0; I < 5; ++I) Seeker->Hunt->ServerApplyDamage(30, Seeker->GetActorLocation() + FVector(200, 0, 0));
			if (Seeker->Hunt->Hp < Before) return End(false, TEXT("\"No damage taken\" let a blow through"));
			Note(FString::Printf(TEXT("five blows with no damage taken left health at %d"), Before));
			Step = 2;
			return false;
		}
		return true;
	}

	/** On a server with debug off: everything a client could ever send, as if the component were there. */
	bool Refuse()
	{
		ACalyxCharacter* Seeker = FirstSeeker();
		ACalyxController* PC = Seeker ? Cast<ACalyxController>(Seeker->GetController()) : nullptr;
		if (!PC || Seeker->Profile->Busy()) return true;
		if (PC->FindComponentByClass<UCalyxDebugComponent>()) return End(false, TEXT("a component exists though debug is off"));
		if (GameWorld()->GetSubsystem<UCalyxDebugSubsystem>()) return End(false, TEXT("the debug subsystem exists though debug is off"));
		const FCalProgress Before = Seeker->Profile->Progress();
		const FVector At = Seeker->GetActorLocation();
		UCalyxDebugComponent* Forged = NewObject<UCalyxDebugComponent>(PC);
		Forged->SetIsReplicated(false);
		Forged->RegisterComponent();
		int32 Asked = 0;
		for (const FCalDebugAction& Row : FCalyxDebugRegistry::Get().Rows())
		{
			Forged->ServerRun_Implementation(Row.Id, Row.Kind == ECalDebugKind::Toggle ? 1.f : Row.Max);
			if (Forged->LastOk()) return End(false, Row.Id.ToString() + TEXT(" was accepted though debug is off"));
			++Asked;
		}
		const bool bSame = Seeker->Profile->Progress() == Before && !Seeker->Profile->Busy() && FVector::Dist(At, Seeker->GetActorLocation()) < 1. && Forged->MarkText().IsEmpty();
		Forged->DestroyComponent();
		if (!bSame) return End(false, TEXT("a refused request changed something"));
		Note(FString::Printf(TEXT("the server refused all %d requests"), Asked));
		return false;
	}

	class FPlayer
	{
	public:
		explicit FPlayer(const FString& InPart) : Part(InPart)
		{
			FParse::Value(FCommandLine::Get(), TEXT("CalyxDebugShots="), Folder);
			Started = FPlatformTime::Seconds();
			if (Part == TEXT("play")) Play();
			else if (Part == TEXT("again")) Again();
			else Off();
		}

		bool Tick(float)
		{
			Now = FPlatformTime::Seconds();
			if (bFailed) return false;
			if (Now - Started > 150) return End(false, FString::Printf(TEXT("step %d never finished: %s"), Step, Panel() ? *Panel()->Feedback() : TEXT("no menu")));
			UWorld* World = GameWorld();
			PC = World ? Cast<ACalyxController>(World->GetFirstPlayerController()) : nullptr;
			Me = PC ? Cast<ACalyxCharacter>(PC->GetPawn()) : nullptr;
			if (!Me || !Me->Profile || !Me->HasActorBegunPlay()) return true;
			UCalyxProfileComponent& Profile = *Me->Profile;
			if (!Profile.Playing())
			{
				if (Profile.Busy() || Now < Until) return true;
				Until = Now + 1;
				if (Profile.Step() == ECalProfileStep::Choose) Profile.ServerOpen(1);
				else if (Profile.Step() == ECalProfileStep::Ready) Profile.ServerEnter();
				else if (Profile.Step() != ECalProfileStep::Loading) return End(false, TEXT("could not enter: ") + Profile.Notice());
				StepAt = Now;
				return true;
			}
			if (Held.IsValid())
			{
				if (Now < KeyUp) return true;
				Send(Held, false);
				Held = EKeys::Invalid;
				Until = Now + .07;
				return true;
			}
			if (Now < Until || FScreenshotRequest::IsScreenshotRequested()) return true;
			if (!Steps.IsValidIndex(Step)) return End(true, Part);
			if (Steps[Step]()) { ++Step; StepAt = Now; }
			else if (!bFailed && Now - StepAt > 20) return End(false, FString::Printf(TEXT("step %d did not finish: %s"), Step, Panel() ? *Panel()->Feedback() : TEXT("no menu")));
			return !bFailed;
		}

	private:
		using FStep = TFunction<bool()>;

		UCalyxDebugComponent* Debug() const { return PC ? PC->FindComponentByClass<UCalyxDebugComponent>() : nullptr; }
		FCalyxDebugPanel* Panel() const { return Debug() ? Debug()->Menu() : nullptr; }
		bool Fail(const FString& Why) { bFailed = true; End(false, Why); return false; }

		void Send(const FKey& Key, bool bDown)
		{
			PC->InputKey(FInputKeyEventArgs(PC->GetWorld()->GetGameViewport() ? PC->GetWorld()->GetGameViewport()->Viewport : nullptr,
				UInputDeviceLibrary::GetDefaultInputDevice(), Key, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
		}
		void Tap(const FKey& Key) { Send(Key, true); Held = Key; KeyUp = Now + .05; }

		void Do(FStep Work) { Steps.Add(MoveTemp(Work)); }
		void Press(const FKey& Key) { Do([this, Key]() { Tap(Key); return true; }); }
		void Wait(double Seconds) { Do([this, Seconds]() { Until = Now + Seconds; return true; }); }
		void Shot(const TCHAR* Name)
		{
			Wait(.45);
			Do([this, Name]() { if (!Folder.IsEmpty()) FScreenshotRequest::RequestScreenshot(Folder / (FString(Name) + TEXT(".png")), true, false); Until = Now + .2; return true; });
		}
		/** With the keys a player has: E for the next tab, then up or down. */
		void Select(FName Id)
		{
			Do([this, Id]()
			{
				const FCalDebugAction* Row = FCalyxDebugRegistry::Get().Find(Id);
				if (!Panel() || !Panel()->IsOpen() || !Row) return Fail(TEXT("the menu is not open for ") + Id.ToString());
				if (Panel()->Tab() != Row->Tab) { Tap(EKeys::E); return false; }
				if (Panel()->Selected() == Id) return true;
				const FCalyxDebugRegistry& All = FCalyxDebugRegistry::Get();
				Tap(All.IndexOf(Panel()->Selected()) < All.IndexOf(Id) ? EKeys::Down : EKeys::Up);
				return false;
			});
		}
		/** Waits for the server's answer to a press. */
		void Expect(const TCHAR* What, TFunction<bool()> Is) { Do([this, What, Is]() { if (!Is()) return false; Note(What); return true; }); }
		bool Holds(FName Id, float Value) const { return Debug() && Debug()->Value(Id) == Value; }

		void Open()
		{
			Do([this]() { return Debug() && Debug()->IsAllowed() && Me->CanAct(); });
			Press(EKeys::F9);
			Do([this]() { if (!Panel() || !Panel()->IsOpen()) return Fail(TEXT("F9 did not open the menu")); if (!PC->IsCursorFree()) return Fail(TEXT("the mouse is not free")); return true; });
		}

		AActor* Nearest(int32 Level) const
		{
			AActor* Best = nullptr;
			const auto Look = [&](AActor& It) { if (CalyxMachines::LevelOf(&It) == Level && FVector::Dist2D(It.GetActorLocation(), Me->GetActorLocation()) < 2000.) Best = &It; };
			for (TActorIterator<AScrapHound> It(PC->GetWorld()); It; ++It) Look(**It);
			for (TActorIterator<AReachMachine> It(PC->GetWorld()); It; ++It) Look(**It);
			return Best;
		}

		void Play()
		{
			Do([this]() { return Me->Hunt->Hp < 100; }); // the server's first blow
			Open();
			Shot(TEXT("character"));
			Select(TEXT("character.level"));
			Do([this]() { Send(EKeys::LeftShift, true); return true; });
			Press(EKeys::Right);
			Do([this]() { Send(EKeys::LeftShift, false); return true; });
			Do([this]() { const float Dialled = Panel()->ShownValue(*FCalyxDebugRegistry::Get().Find(TEXT("character.level"))); return Dialled == 11.f || Fail(FString::Printf(TEXT("dialled %.1f instead of 11"), Dialled)); });
			Press(EKeys::Enter);
			Expect(TEXT("level 11 is set"), [this]() { return CalyxGear::Level(Me->Profile->Progress().XP) == 11 && !Me->Profile->Busy(); });
			Select(TEXT("character.xp"));
			Press(EKeys::Enter);
			Expect(TEXT("500 experience arrives"), [this]() { return Me->Profile->Progress().XP >= CalyxGear::LevelXP(11) + 500 && !Me->Profile->Busy(); });
			Select(TEXT("character.shards"));
			Press(EKeys::Enter);
			Expect(TEXT("500 shards arrive"), [this]() { return Me->Profile->Progress().Shards >= 500 && !Me->Profile->Busy(); });
			Select(TEXT("character.give-gear"));
			Press(EKeys::Enter);
			Expect(TEXT("an Epic Arc-Spear of item level 10 is in the bag"), [this]()
			{
				return !Me->Profile->Busy() && Me->Profile->Progress().Items.ContainsByPredicate([](const FCalItemRow& It) { return It.Kind == ECalItem::ArcSpear && It.Quality == ECalRarity::Epic && It.ItemLevel == 10 && It.Affixes.Num() == 3; });
			});
			Select(TEXT("character.no-damage"));
			Press(EKeys::Enter);
			Expect(TEXT("no damage taken is on"), [this]() { return Holds(TEXT("character.no-damage"), 1.f); });
			Select(TEXT("character.stamina"));
			Press(EKeys::Enter);
			Select(TEXT("character.cooldowns"));
			Press(EKeys::Enter);
			Select(TEXT("character.damage"));
			Press(EKeys::Right);
			Press(EKeys::Right);
			Expect(TEXT("damage is multiplied by five"), [this]() { return Holds(TEXT("character.damage"), 2.f) && Holds(TEXT("character.stamina"), 1.f) && Holds(TEXT("character.cooldowns"), 1.f); });
			Shot(TEXT("character_on"));

			Select(TEXT("world.fast"));
			Press(EKeys::Enter);
			Expect(TEXT("three times the speed"), [this]() { return Me->GetCharacterMovement()->MaxWalkSpeed > 1600.f; });
			Shot(TEXT("world"));
			Select(TEXT("world.west-depot"));
			Press(EKeys::Enter);
			Expect(TEXT("at West Depot"), [this]() { return FVector2D::Distance(FVector2D(Me->GetActorLocation()), FVector2D(-10700, -300)) < 3000.; });
			Select(TEXT("world.fast"));
			Press(EKeys::Enter);
			Expect(TEXT("and at the usual speed again"), [this]() { return Holds(TEXT("world.fast"), 0.f) && Me->GetCharacterMovement()->MaxWalkSpeed < 800.f; });
			Shot(TEXT("world_west_depot"));
			Select(TEXT("world.hunting-ground"));
			Press(EKeys::Enter);
			Expect(TEXT("at the hunting ground"), [this]() { return FVector2D::Distance(FVector2D(Me->GetActorLocation()), FVector2D(300, 0)) < 3000.; });

			Select(TEXT("machines.frozen"));
			Press(EKeys::Enter);
			Expect(TEXT("machines are frozen"), [this]() { return Holds(TEXT("machines.frozen"), 1.f); });
			Select(TEXT("machines.labels"));
			Press(EKeys::Enter);
			Select(TEXT("machines.spawn-level"));
			for (int32 I = 0; I < 4; ++I) Press(EKeys::Right);
			Select(TEXT("machines.spawn"));
			Press(EKeys::Enter);
			Expect(TEXT("a level 9 machine stands in front of the player"), [this]() { Spawned = Nearest(9); if (Spawned.IsValid()) At = Spawned->GetActorLocation(); return Spawned.IsValid(); });
			Wait(1.5);
			Do([this]() { return (Spawned.IsValid() && FVector::Dist2D(At, Spawned->GetActorLocation()) < 30.) || Fail(TEXT("a frozen machine walked off")); });
			Shot(TEXT("machines"));

			Select(TEXT("combat.skill-gap"));
			Shot(TEXT("combat"));
			Select(TEXT("town.finish-step"));
			Press(EKeys::Enter);
			Expect(TEXT("a step of the job is done"), [this]() { const FCalJobRun* Run = Me->Profile->Progress().Journal.Jobs.FindByPredicate([](const FCalJobRun&) { return true; }); return Run && Run->Counts.Num() > 0 && Run->Counts[0] > 0 && !Me->Profile->Busy(); });
			Shot(TEXT("town"));
			Press(EKeys::C);
			Do([this]() { return Panel()->Feedback().StartsWith(TEXT("Copied X=")) || Fail(TEXT("the position was not copied")); });
			Press(EKeys::F9);
			Do([this]() { return (!Panel()->IsOpen() && !PC->IsCursorFree()) || Fail(TEXT("F9 did not close the menu and give the mouse back")); });
			Do([this]()
			{
				const FString Mark = Debug()->MarkText();
				for (const TCHAR* Word : { TEXT("No damage"), TEXT("Stamina"), TEXT("No cooldowns"), TEXT("Damage x5"), TEXT("Machines frozen") })
					if (!Mark.Contains(Word)) return Fail(TEXT("the mark does not show ") + FString(Word) + TEXT(": ") + Mark);
				if (Spawned.IsValid()) PC->SetControlRotation((Spawned->GetActorLocation() - Me->GetActorLocation()).Rotation());
				return true;
			});
			Shot(TEXT("mark_and_labels"));
			Press(EKeys::F9);
			Select(TEXT("machines.remove"));
			Press(EKeys::Enter);
			Expect(TEXT("the machine is gone"), [this]() { return Nearest(9) == nullptr; });
			Press(EKeys::Escape);
			Do([this]() { return (!Panel()->IsOpen() && !PC->IsDesktopOpen()) || Fail(TEXT("Esc should close the menu and nothing else")); });
			Wait(1.);
		}

		/** What the first part did not press. */
		void EveryOtherRow()
		{
			const auto Says = [this](const TCHAR* Id, const TCHAR* Answer)
			{
				Select(Id);
				Press(EKeys::Enter);
				Expect(Id, [this, Answer]() { return Panel()->Feedback().Contains(Answer) && !Me->Profile->Busy(); });
			};
			Do([this]() { Salvage = Me->Profile->Progress().Salvage; return true; });
			Says(TEXT("character.salvage"), TEXT("salvage"));
			Do([this]() { return Me->Profile->Progress().Salvage == Salvage + 25 || Fail(TEXT("25 salvage did not arrive")); });
			Says(TEXT("character.sunleaf"), TEXT("Sunleaf"));
			Says(TEXT("character.weapons"), TEXT("In your bag: Shock-Maul"));
			Says(TEXT("character.refill"), TEXT("are full"));
			Says(TEXT("machines.reset"), TEXT("machines are as they were"));
			// The client follows the server's rules, so this is the number its own fight runs on.
			Select(TEXT("combat.skill-gap"));
			Press(EKeys::Right);
			Expect(TEXT("the shared cooldown is a tenth longer"), []() { return FMath::IsNearlyEqual(CalyxPacing::Get().SharedCooldownSec, CalyxPacing::Defaults().SharedCooldownSec + .1f, .001f); });
			Select(TEXT("combat.attack-time"));
			Press(EKeys::Right);
			Expect(TEXT("attacks take a little longer"), []() { return FMath::IsNearlyEqual(CalyxPacing::Get().AttackTimeScale, CalyxPacing::Defaults().AttackTimeScale + .05f, .001f); });
			Select(TEXT("combat.gap-dealt"));
			Press(EKeys::Right);
			Expect(TEXT("a machine two levels up takes a little more"), []() { return FMath::IsNearlyEqual(CalyxMachines::GapFor(5, 3).PlayerDamage, CalyxMachines::FileGapRule().Dealt + .05f, .001f); });
			Select(TEXT("combat.gap-taken"));
			Press(EKeys::Right);
			Expect(TEXT("and hits a little harder"), []() { return FMath::IsNearlyEqual(CalyxMachines::GapFor(5, 3).MachineDamage, CalyxMachines::FileGapRule().Taken + .05f, .001f); });
			Select(TEXT("combat.gap-on"));
			Press(EKeys::Enter);
			Expect(TEXT("the level gap does not count"), []() { return CalyxMachines::GapFor(7, 3).Gap == 0; });
			Do([this]() { return Debug()->MarkText().Contains(TEXT("Combat numbers")) || Fail(TEXT("the mark does not name the combat numbers")); });
			Says(TEXT("combat.file-numbers"), TEXT("the file's again"));
			Expect(TEXT("the pace is the file's again"), []() { return CalyxPacing::Get() == CalyxPacing::Defaults(); });
			Expect(TEXT("and so is the level gap"), []() { return CalyxMachines::GapRule() == CalyxMachines::FileGapRule(); });
			Says(TEXT("town.reset-job"), TEXT("starts again"));
			Do([this]()
			{
				for (const FCalJobRun& Run : Me->Profile->Progress().Journal.Jobs) for (const int32 Count : Run.Counts) if (Count != 0) return Fail(TEXT("the job kept a step"));
				return true;
			});
			Says(TEXT("town.reset-town"), TEXT("starts again"));
		}

		void Again()
		{
			Open();
			Do([this]()
			{
				if (!Debug()->MarkText().IsEmpty()) return Fail(TEXT("still on after a restart: ") + Debug()->MarkText());
				if (CalyxGear::Level(Me->Profile->Progress().XP) != 11) return Fail(TEXT("the level was not kept"));
				Note(TEXT("after a restart nothing is switched on, and the level was kept"));
				return true;
			});
			Shot(TEXT("small_character"));
			for (const TPair<FName, const TCHAR*>& Page : TArray<TPair<FName, const TCHAR*>>{ { TEXT("world.fast"), TEXT("small_world") }, { TEXT("machines.kind"), TEXT("small_machines") }, { TEXT("combat.skill-gap"), TEXT("small_combat") }, { TEXT("town.reset-job"), TEXT("small_town") } })
			{
				Select(Page.Key);
				Shot(Page.Value);
			}
			EveryOtherRow();
			// Every place, by the same request a press sends.
			for (const FCalDebugPlace& Place : CalyxDebugPlaces())
			{
				Do([this, &Place]() { Debug()->Send(Place.Id, 0.f); Until = Now + .25; return true; });
				Do([this, &Place]()
				{
					const FVector Here = Me->GetActorLocation();
					const double Off = Place.Arrival == FCalDebugPlace::EArrival::Arena ? FVector::Dist2D(Here, CalyxRescue::FoundryCenter) : FVector2D::Distance(FVector2D(Here), Place.At());
					if (Off > 6100. || !Me->GetCharacterMovement()->IsMovingOnGround()) return false;
					Note(FString::Printf(TEXT("%s: %.0f m from the spot on the map"), Place.Name, Off / 100.));
					return true;
				});
			}
			Press(EKeys::F9);
		}

		void Off()
		{
			Wait(2.5);
			for (int32 I = 0; I < 2; ++I)
			{
				Press(EKeys::F9);
				Wait(.4);
				Do([this]() { return (!Debug() && !PC->IsCursorFree()) || Fail(TEXT("F9 did something though debug is off")); });
			}
			Do([this]() { Note(TEXT("F9 does nothing")); return true; });
			Wait(1.);
		}

		const FString Part;
		FString Folder;
		TArray<FStep> Steps;
		ACalyxController* PC = nullptr;
		ACalyxCharacter* Me = nullptr;
		TWeakObjectPtr<AActor> Spawned;
		FVector At = FVector::ZeroVector;
		FKey Held = EKeys::Invalid;
		double Started = 0, Now = 0, Until = 0, KeyUp = 0, StepAt = 0;
		int32 Step = 0, Salvage = 0;
		bool bFailed = false;
	};

	const struct FDebugCheckStart
	{
		FDebugCheckStart()
		{
			FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
			{
				FString Part;
				if (!FParse::Value(FCommandLine::Get(), TEXT("CalyxDebugCheck="), Part)) return;
				if (Part == TEXT("server") || Part == TEXT("refuse"))
				{
					if (FParse::Param(FCommandLine::Get(), TEXT("CalyxDebugSeed")))
					{
						Seed();
						FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Step = 0](float) mutable { return Strike(Step); }), .25f);
					}
					if (Part == TEXT("refuse")) FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) { return Refuse(); }), 1.f);
					return;
				}
				TSharedRef<FPlayer> Run = MakeShared<FPlayer>(Part);
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt) { return Run->Tick(Dt); }));
			});
		}
	} DebugCheckStart;
}
}

#endif
