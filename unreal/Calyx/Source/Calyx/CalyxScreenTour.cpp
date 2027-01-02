// Development only. A remote control for a running game, for taking pictures of its screens. scripts/ui_tour.py drives it.
//   -CalyxTour=<dir> -CalyxTourWho=<name>  reads <dir>/<name>.txt line by line as the script adds to it, and does what each line says.
//                                          <dir>/<name>.done holds how many lines are finished, <dir>/<name>.say what they answered
//   -CalyxTourSeed                         on the server: first writes two Seekers into the isolated save of -CalyxProfileTest=<id>
// A client gets keys, mouse moves and clicks through the doors real ones come through. The desktop's own mouse is never touched.
#include "Calyx.h"

#if WITH_EDITOR && !UE_BUILD_SHIPPING

#include "BellowBull.h"
#include "CalyxCharacter.h"
#include "CalyxCommission.h"
#include "CalyxDebugComponent.h"
#include "CalyxGear.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileStore.h"
#include "CalyxSocial.h"
#include "CalyxWorld.h"
#include "AssetCompilingManager.h"
#include "Components/CapsuleComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "HuntPlayerComponent.h"
#include "InputKeyEventArgs.h"
#include "LodgeBoard.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "ReachMachine.h"
#include "ScrapHound.h"
#include "Slate/SceneViewport.h"
#include "SunreachCamp.h"
#include "UnrealClient.h"

namespace CalyxScreenTour
{
namespace
{
	UWorld* GameWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
			if (Context.WorldType == EWorldType::Game && Context.World()) return Context.World();
		return nullptr;
	}

	FString Seed()
	{
		FString Test, Path, Error;
		// Never anywhere but an isolated test save.
		if (!FParse::Value(FCommandLine::Get(), TEXT("CalyxProfileTest="), Test) || Test.IsEmpty()
			|| !UCalyxProfileWorldSubsystem::ResolveDatabasePath(Path, Error) || !Path.Contains(TEXT("ProfileTests")))
			return TEXT("needs -CalyxProfileTest=<id>");
		FRandomStream Dice(23);
		const TCHAR* const Names[] = { TEXT("Wren"), TEXT("Tamsin") };
		FCalyxProfileStore Store(Path);
		const auto Note = [&Error](FCalSaveResult Result) { if (!Result.bOk) Error = Result.Error; };
		for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
		{
			FCalLook Look;
			if (I == 1) { Look.Face = 1; Look.Tone = 4; Look.Style = 2; Look.Hair = 1; Look.Dye = 3; }
			FCalProgress State = CalyxGear::Starter(Names[I], Look);
			State.XP = CalyxGear::LevelXP(9) + 700;
			State.SpearXP = State.BowXP = 400;
			State.MaulXP = State.PulseXP = State.MenderXP = 180;
			State.Shards = 2480;
			State.Salvage = 64;
			State.SalvagingXP = 420;
			State.ForagingXP = 160;
			State.ForgingXP = 210;
			State.BrewingXP = 90;
			FCalPartCount Valves;
			Valves.Part = CalyxCommission::BullValve;
			Valves.Count = CalyxCommission::Orders()[0].Count;
			State.Parts.Add(Valves);
			const auto Give = [&State, &Dice](ECalItem Kind, int32 Level, ECalRarity Quality, bool bWorn)
			{
				FCalItemRow Row = CalyxGear::Roll(Kind, Level, Quality, Dice);
				Row.Id = FGuid::NewGuid();
				if (bWorn)
				{
					Row.Equipped = CalyxGear::Info(Kind).Slot;
					State.Items.RemoveAll([&Row](const FCalItemRow& Old) { return Old.Equipped == Row.Equipped; });
				}
				State.Items.Add(Row);
			};
			Give(ECalItem::ReedCrown, 6, ECalRarity::Uncommon, true);
			Give(ECalItem::WeaverCoat, 7, ECalRarity::Rare, true);
			Give(ECalItem::CopperGuards, 5, ECalRarity::Common, true);
			Give(ECalItem::ReedGaiters, 6, ECalRarity::Uncommon, true);
			if (I == 0)
			{
				// One of each quality for the item cards, better and worse than what she wears, and one she may not wear yet.
				Give(ECalItem::ForgeVisor, 9, ECalRarity::Epic, false);
				Give(ECalItem::FoundryCuirass, 9, ECalRarity::Rare, false);
				Give(ECalItem::BullGauntlets, 8, ECalRarity::Uncommon, false);
				Give(ECalItem::FurnaceGreaves, 4, ECalRarity::Common, false);
				Give(ECalItem::HoundMantle, 8, ECalRarity::Rare, false);
				Give(ECalItem::HunterBow, 9, ECalRarity::Epic, false);
				Give(ECalItem::ShockMaul, 7, ECalRarity::Uncommon, false);
				Give(ECalItem::WeaverCoat, 14, ECalRarity::Epic, false);
				Give(ECalItem::CopperGuards, 3, ECalRarity::Common, false);
			}
			for (const auto& [Kind, Many] : { TPair<ECalItem, int32>(ECalItem::Sunleaf, 14), TPair<ECalItem, int32>(ECalItem::FocusCoil, 1), TPair<ECalItem, int32>(ECalItem::MendingCoil, 1) })
			{
				FCalItemRow Row;
				Row.Id = FGuid::NewGuid();
				Row.Kind = Kind;
				Row.Quantity = Many;
				State.Items.Add(Row);
			}
			if (!CalyxGear::IsValid(State)) return FString(Names[I]) + TEXT(" is not a valid Seeker");
			const FGuid Session = FGuid::NewGuid();
			Store.Open(I + 1, Session, [](FCalSaveResult) {}); // an empty slot is no mistake here
			Store.Create(I + 1, Session, State, Note);
			Store.Close(I + 1, Session, Note);
			Store.Flush();
		}
		return Error;
	}

	class FTour
	{
	public:
		FTour(const FString& InFolder, const FString& InWho) : Folder(InFolder), Who(InWho)
		{
			bServer = Who == TEXT("server");
			if (bServer && FParse::Param(FCommandLine::Get(), TEXT("CalyxTourSeed")))
			{
				const FString Wrong = Seed();
				Say(Wrong.IsEmpty() ? TEXT("seeded") : TEXT("FAIL seed: ") + Wrong);
			}
			Mark();
		}

		bool Tick(float Dt)
		{
			Now = FPlatformTime::Seconds();
			UWorld* World = GameWorld();
			if (!World) return true;
			PC = bServer ? nullptr : Cast<ACalyxController>(World->GetFirstPlayerController());
			Me = PC ? Cast<ACalyxCharacter>(PC->GetPawn()) : nullptr;
			Background();
			for (int32 Budget = 0; Budget < 20 && Now >= Until && !FScreenshotRequest::IsScreenshotRequested(); ++Budget)
			{
				if (!Lines.IsValidIndex(Next))
				{
					if (Now < NextRead) break;
					NextRead = Now + .1;
					FString Text;
					TArray<FString> Read;
					FFileHelper::LoadFileToString(Text, *(Folder / (Who + TEXT(".txt"))), FFileHelper::EHashOptions::None, FILEREAD_AllowWrite | FILEREAD_Silent);
					Text.ParseIntoArrayLines(Read);
					// The last line may still be half written, so it counts only once an "end" follows it.
					while (Read.Num() > 0 && Read.Last() != TEXT("end")) Read.Pop();
					if (Read.Num() <= Lines.Num()) break;
					Lines = MoveTemp(Read);
				}
				if (Waiting == 0) Waiting = Now;
				TArray<FString> Word;
				Lines[Next].ParseIntoArrayWS(Word);
				const int32 Result = Word.IsEmpty() || Word[0] == TEXT("end") ? 1 : Run(Word, Lines[Next]);
				if (Result == 0 && Now - Waiting < 15) break; // not yet
				if (Result <= 0) Say(TEXT("FAIL ") + Lines[Next]);
				Waiting = 0;
				++Next;
				Mark();
				if (Until > Now) break;
			}
			return true;
		}

	private:
		void Say(const FString& Text)
		{
			FFileHelper::SaveStringToFile(Text + LINE_TERMINATOR, *(Folder / (Who + TEXT(".say"))), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append | FILEWRITE_AllowRead);
		}
		void Mark() const { FFileHelper::SaveStringToFile(FString::FromInt(Next), *(Folder / (Who + TEXT(".done")))); }

		static double Num(const TArray<FString>& Word, int32 At, double Else = 0) { return Word.IsValidIndex(At) ? FCString::Atod(*Word[At]) : Else; }

		void Send(const FKey& Key, bool bDown)
		{
			if (!PC) return;
			UGameViewportClient* View = PC->GetWorld()->GetGameViewport();
			PC->InputKey(FInputKeyEventArgs(View ? View->Viewport : nullptr, UInputDeviceLibrary::GetDefaultInputDevice(), Key,
				bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
		}

		/** A place in the picture as the place on Slate's own screen. */
		FVector2D Screen(double X, double Y) const
		{
			UGameViewportClient* Client = PC->GetWorld()->GetGameViewport();
			const TSharedPtr<SWidget> View = Client ? Client->GetGameViewportWidget() : nullptr;
			FIntPoint Size = Client && Client->Viewport ? Client->Viewport->GetSizeXY() : FIntPoint(1920, 1080);
			if (!View) return FVector2D(X, Y);
			return FVector2D(View->GetTickSpaceGeometry().GetAbsolutePositionAtCoordinates(FVector2f(float(X / Size.X), float(Y / Size.Y))));
		}
		void Point(double X, double Y)
		{
			FSlateApplication& App = FSlateApplication::Get();
			const FVector2D At = Screen(X, Y), From = App.GetCursorPos();
			App.SetCursorPos(At);
			App.ProcessMouseMoveEvent(FPointerEvent(FSlateApplication::CursorPointerIndex, At, From, TSet<FKey>(), EKeys::Invalid, 0.f, FModifierKeysState()));
		}
		void Button(double X, double Y, const FKey& Key, bool bDown, bool bDouble = false)
		{
			FSlateApplication& App = FSlateApplication::Get();
			const FVector2D At = Screen(X, Y);
			const FPointerEvent Event(FSlateApplication::CursorPointerIndex, At, At, bDown ? TSet<FKey>{ Key } : TSet<FKey>(), Key, 0.f, FModifierKeysState());
			if (!bDown) App.ProcessMouseButtonUpEvent(Event);
			else if (bDouble) App.ProcessMouseButtonDoubleClickEvent(nullptr, Event);
			else App.ProcessMouseButtonDownEvent(nullptr, Event);
		}

		AActor* NearestMachine() const
		{
			AActor* Best = nullptr;
			double Least = 1e12;
			const auto Look = [&](AActor* It)
			{
				const double D = FVector::DistSquared(It->GetActorLocation(), Me->GetActorLocation());
				if (D < Least) { Least = D; Best = It; }
			};
			for (TActorIterator<AScrapHound> It(Me->GetWorld()); It; ++It) Look(*It);
			for (TActorIterator<AReachMachine> It(Me->GetWorld()); It; ++It) Look(*It);
			for (TActorIterator<ABellowBull> It(Me->GetWorld()); It; ++It) Look(*It);
			return Best;
		}

		/** What goes on beside the lines: keeping a machine in view, pressing a key again and again, letting go of a key. */
		void Background()
		{
			if (!PC || !Me) return;
			if (Held.IsValid() && Now >= KeyUp) { Send(Held, false); Held = EKeys::Invalid; }
			if (bTrack)
				if (const AActor* Machine = NearestMachine())
					PC->SetControlRotation(FRotator(TrackPitch, (Machine->GetActorLocation() - Me->GetActorLocation()).Rotation().Yaw + TrackAside, 0));
			for (FMash& It : Mash)
			{
				if (It.bDown && Now >= It.At + It.Hold) { Send(It.Key, false); It.bDown = false; }
				else if (!It.bDown && Now >= It.At + It.Every) { Send(It.Key, true); It.bDown = true; It.At = Now; }
			}
		}

		ACalyxCharacter* Named(const FString& Name) const
		{
			for (TActorIterator<ACalyxCharacter> It(GameWorld()); It; ++It)
				if (It->Profile && It->Profile->Playing() && It->Profile->Progress().Name == Name) return *It;
			return nullptr;
		}

		/** 1 done, 0 not yet, -1 cannot. */
		int32 Run(const TArray<FString>& Word, const FString& Line)
		{
			const FString& Verb = Word[0];
			if (Verb == TEXT("wait")) { Until = Now + Num(Word, 1, .5); return 1; }
			return bServer ? Host(Word, Verb) : PC ? Play(Word, Verb, Line) : 0;
		}

		int32 Host(const TArray<FString>& Word, const FString& Verb)
		{
			ACalyxCharacter* Seeker = Word.IsValidIndex(1) ? Named(Word[1]) : nullptr;
			if (!Seeker) return 0;
			const double Half = Seeker->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 4.;
			if (Verb == TEXT("at") && Word.IsValidIndex(2))
			{
				FVector To, Look;
				if (Word[2] == TEXT("forge")) { To = SunreachForgePosition(); Look = To + FVector(0, -300, 0); }
				else if (Word[2] == TEXT("lodge")) { To = LodgeBoardStand(); Look = LodgeBoardSign(); }
				else if (Word[2] == TEXT("town")) { To = TownBoardStand(); Look = TownBoardSign(); }
				else if (Word[2] == TEXT("stash")) { To = SunreachStashPosition(); Look = To + FVector(0, -300, 0); }
				else return -1;
				return Seeker->TeleportTo(To + FVector(Num(Word, 3), Num(Word, 4), Half), FRotator(0, (Look - To).Rotation().Yaw, 0), false, true) ? 1 : 0;
			}
			if (Verb == TEXT("place"))
				return Seeker->TeleportTo(FVector(Num(Word, 2), Num(Word, 3), Num(Word, 4)), FRotator(0, Num(Word, 5), 0), false, false) ? 1 : 0;
			if (Verb == TEXT("beside") && Word.IsValidIndex(2))
			{
				const ACalyxCharacter* Other = Named(Word[2]);
				return Other && Seeker->TeleportTo(Other->GetActorLocation() + FVector(Num(Word, 3, 200), Num(Word, 4), 20), Seeker->GetActorRotation(), false, false) ? 1 : 0;
			}
			if (Verb == TEXT("hurt"))
			{
				if (Seeker->Hunt->IsInvulnerable()) return 0;
				Seeker->Hunt->ServerApplyDamage(FMath::RoundToInt(Num(Word, 2, 20)), Seeker->GetActorLocation() + FVector(200, 0, 0));
				return 1;
			}
			if (Verb == TEXT("award") && Word.IsValidIndex(3))
			{
				if (Seeker->Profile->Busy()) return 0;
				Seeker->Profile->ServerAward(FString::Printf(TEXT("tour:%d"), ++Awards), Word[2], uint8(Num(Word, 3)), [](bool) {});
				return 1;
			}
			return -1;
		}

		int32 Play(const TArray<FString>& Word, const FString& Verb, const FString& Line)
		{
			FString Rest;
			Line.TrimStartAndEnd().Split(TEXT(" "), nullptr, &Rest);
			if (Verb == TEXT("shot"))
			{
				if (FAssetCompilingManager::Get().GetNumRemainingAssets() > 0 && Now - Waiting < 12) return 0;
				FScreenshotRequest::RequestScreenshot(Folder / (Rest + TEXT(".png")), true, false, false, FIntRect(), true);
				return 1;
			}
			const FKey Key = Word.IsValidIndex(1) ? FKey(*Word[1]) : EKeys::Invalid;
			if (Verb == TEXT("key"))
			{
				if (!Key.IsValid() || Held.IsValid()) return Key.IsValid() ? 0 : -1;
				Send(Key, true);
				Held = Key;
				KeyUp = Now + .08;
				Until = Now + .2;
				return 1;
			}
			if (Verb == TEXT("down") || Verb == TEXT("up")) { if (!Key.IsValid()) return -1; Send(Key, Verb == TEXT("down")); return 1; }
			if (Verb == TEXT("mash")) { Mash.Add({ Key, Num(Word, 2, .6), Num(Word, 3, .08), 0, false }); return Key.IsValid() ? 1 : -1; }
			if (Verb == TEXT("rest")) { for (const FMash& It : Mash) Send(It.Key, false); Mash.Reset(); bTrack = false; return 1; }
			if (Verb == TEXT("slate") || Verb == TEXT("text"))
			{
				const ULocalPlayer* Local = PC->GetLocalPlayer();
				const uint32 User = Local ? uint32(FMath::Max(0, FSlateApplication::Get().GetUserIndexForController(Local->GetControllerId()))) : 0;
				if (Verb == TEXT("text")) { for (const TCHAR C : Rest) FSlateApplication::Get().ProcessKeyCharEvent(FCharacterEvent(C, FModifierKeysState(), User, false)); return 1; }
				const FKeyEvent Event(Key, FModifierKeysState(), User, false, 0, 0);
				FSlateApplication::Get().ProcessKeyDownEvent(Event);
				FSlateApplication::Get().ProcessKeyUpEvent(Event);
				return 1;
			}
			if (Verb == TEXT("hover")) { Point(Num(Word, 1), Num(Word, 2)); Until = Now + .1; return 1; }
			if (Verb == TEXT("press") || Verb == TEXT("release"))
			{
				const FKey Side = Word.IsValidIndex(3) && Word[3] == TEXT("right") ? EKeys::RightMouseButton : EKeys::LeftMouseButton;
				Point(Num(Word, 1), Num(Word, 2));
				Button(Num(Word, 1), Num(Word, 2), Side, Verb == TEXT("press"), Word.IsValidIndex(3) && Word[3] == TEXT("double"));
				Until = Now + .1;
				return 1;
			}
			if (Verb == TEXT("look")) { PC->SetControlRotation(FRotator(Num(Word, 2), Num(Word, 1), 0)); return 1; }
			if (Verb == TEXT("open"))
			{
				if (!Me || !Me->Profile || !Me->HasActorBegunPlay() || Me->Profile->Busy()) return 0;
				if (Me->Profile->Step() != ECalProfileStep::Choose) return Me->Profile->Step() == ECalProfileStep::Ready ? 1 : 0;
				Me->Profile->ServerOpen(FMath::RoundToInt(Num(Word, 1, 1)));
				Until = Now + 1;
				return 1;
			}
			if (Verb == TEXT("enter"))
			{
				if (!Me || !Me->Profile || Me->Profile->Busy()) return 0;
				if (Me->Profile->Playing()) return 1;
				if (Me->Profile->Step() == ECalProfileStep::Ready) { Me->Profile->ServerEnter(); Until = Now + .5; }
				return 0;
			}
			if (Verb == TEXT("choosing")) return Me && Me->Profile && Me->HasActorBegunPlay() && Me->Profile->Step() == ECalProfileStep::Choose && !Me->Profile->Busy() ? 1 : 0;
			if (!Me || !Me->HasActorBegunPlay()) return 0;
			if (Verb == TEXT("track")) { bTrack = true; TrackPitch = Num(Word, 1, -12); TrackAside = Num(Word, 2); return 1; }
			if (Verb == TEXT("debug"))
			{
				UCalyxDebugComponent* Debug = UCalyxDebugComponent::Of(Me);
				if (!Debug || !Debug->IsAllowed() || Me->Profile->Busy()) return 0;
				Debug->Send(*Word[1], float(Num(Word, 2)));
				Until = Now + .6;
				return 1;
			}
			ACalyxPlayerState* Social = PC->GetPlayerState<ACalyxPlayerState>();
			if (Verb == TEXT("invite")) { if (!Social) return 0; Social->ServerInvitePlayerByName(Rest); return 1; }
			if (Verb == TEXT("accept")) { if (!Social || Social->GetPendingInviteSenderGuestId().IsEmpty()) return 0; Social->ServerAcceptPartyInvite(); return 1; }
			if (Verb == TEXT("say")) { if (!Social) return 0; Social->ServerSendChatMessage(ECalyxChatChannel::Party, Rest); return 1; }
			if (Verb == TEXT("where"))
			{
				const AActor* Machine = NearestMachine();
				Say(FString::Printf(TEXT("at %s view %s hp %d machine %s at %s, notice '%s', debug '%s'"), *Me->GetActorLocation().ToCompactString(), *PC->GetControlRotation().ToCompactString(),
					Me->Hunt->Hp, Machine ? *Machine->GetName() : TEXT("none"), Machine ? *Machine->GetActorLocation().ToCompactString() : TEXT("-"), *Me->Profile->Notice(),
					UCalyxDebugComponent::Of(Me) ? *UCalyxDebugComponent::Of(Me)->LastAnswer() : TEXT("")));
				return 1;
			}
			return -1;
		}

		struct FMash { FKey Key; double Every, Hold, At; bool bDown; };

		const FString Folder, Who;
		TArray<FString> Lines;
		TArray<FMash> Mash;
		ACalyxController* PC = nullptr;
		ACalyxCharacter* Me = nullptr;
		FKey Held = EKeys::Invalid;
		double Now = 0, Until = 0, KeyUp = 0, NextRead = 0, Waiting = 0, TrackPitch = -12, TrackAside = 0;
		int32 Next = 0, Awards = 0;
		bool bServer = false, bTrack = false;
	};

	const struct FScreenTourStart
	{
		FScreenTourStart()
		{
			FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
			{
				FString Folder, Who;
				if (!FParse::Value(FCommandLine::Get(), TEXT("CalyxTour="), Folder) || !FParse::Value(FCommandLine::Get(), TEXT("CalyxTourWho="), Who)) return;
				TSharedRef<FTour> Run = MakeShared<FTour>(Folder, Who);
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt) { return Run->Tick(Dt); }));
			});
		}
	} ScreenTourStart;
}
}

#endif
