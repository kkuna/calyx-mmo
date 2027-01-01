// Development only. Nell's commissions and retuning on a real local server with two Seekers, before and after a restart.
//   -CalyxForgeCheck=server  hosts. With -CalyxForgeSeed it first writes both into the isolated save of -CalyxProfileTest=<id>, brings them
//                            to the forge and pays the second one a Bellow-Bull with both valves broken, twice, as a claim would
//   -CalyxForgeCheck=one     no picture. Asks for things it must not get, then sends every real request twice
//   -CalyxForgeCheck=two     sees the valves arrive and does everything with real key presses
//   Both quit with a retune paid for and not yet chosen. With -CalyxForgeBack they return to it and choose.
// Pictures go to -CalyxForgeShots=<dir>. scripts/check_forge.py drives all of it and reads the save afterwards.
#include "Calyx.h"

#if WITH_EDITOR && !UE_BUILD_SHIPPING

#include "CalyxCharacter.h"
#include "CalyxCommission.h"
#include "CalyxGear.h"
#include "CalyxJobPanel.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfilePanel.h"
#include "CalyxProfileStore.h"
#include "CalyxWorld.h"
#include "Components/CapsuleComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "InputKeyEventArgs.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "SunreachCamp.h"
#include "UnrealClient.h"

namespace CalyxForgeCheck
{
namespace
{
	const TCHAR* const Names[] = { TEXT("Forge One"), TEXT("Forge Two") };
	constexpr int32 Valve = CalyxCommission::BullValve;
	constexpr int32 Level = 10;

	bool End(bool bPassed, const FString& Detail)
	{
		UE_LOG(LogCalyx, Display, TEXT("FORGECHECK %s %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"), *Detail);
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
		FString Failed;
		FRandomStream Dice(19);
		{
			FCalyxProfileStore Store(Path);
			const auto Note = [&Failed](FCalSaveResult Result) { if (!Result.bOk) Failed = Result.Error; };
			for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
			{
				FCalProgress State = CalyxGear::Starter(Names[I], FCalLook());
				State.XP = CalyxGear::LevelXP(Level);
				State.Shards = 5000;
				State.Salvage = 90;
				FCalPartCount Parts;
				Parts.Part = Valve;
				Parts.Count = CalyxCommission::Orders()[0].Count - (I == 0 ? 0 : 2);
				State.Parts.Add(Parts);
				// First in the pack, so it is the one the sheet opens on.
				State.Items.RemoveAll([](const FCalItemRow& Row) { return Row.Equipped == ECalSlot::None; });
				FCalItemRow Row = CalyxGear::Roll(ECalItem::ForgeVisor, 9, ECalRarity::Epic, Dice);
				Row.Id = FGuid::NewGuid();
				State.Items.Add(Row);
				if (!CalyxGear::IsValid(State)) { Failed = TEXT("a made-up Seeker is not a valid one"); break; }
				const FGuid Session = FGuid::NewGuid();
				Store.Open(I + 1, Session, [](FCalSaveResult) {}); // an empty slot is no mistake here
				Store.Create(I + 1, Session, State, Note);
				Store.Close(I + 1, Session, Note);
				Store.Flush();
			}
		}
		if (!Failed.IsEmpty()) { End(false, TEXT("the test Seekers were not saved: ") + Failed); return; }
		UE_LOG(LogCalyx, Display, TEXT("FORGECHECK SEEDED"));
	}

	/** Brings each Seeker to the forge once. The second then claims the same Bull twice. */
	bool Host(TMap<FString, double>& Arrived, int32& Claims)
	{
		UWorld* World = GameWorld();
		const double Now = FPlatformTime::Seconds();
		for (TActorIterator<ACalyxCharacter> It(World); World && It; ++It)
		{
			if (!It->Profile || !It->Profile->Playing()) continue;
			const FString& Name = It->Profile->Progress().Name;
			const bool bOne = Name == Names[0];
			if (!Arrived.Contains(Name))
			{
				const double Half = It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
				for (const FVector& Aside : { FVector(bOne ? 110 : 0, 0, 0), FVector(-150, 0, 0), FVector(0, 150, 0), FVector(0, -150, 0) })
				{
					if (!It->TeleportTo(SunreachForgePosition() + Aside + FVector(0, 0, Half + 4.), It->GetActorRotation(), false, false)) continue;
					Arrived.Add(Name, Now);
					break;
				}
			}
			else if (!bOne && Claims < 2 && Now - Arrived[Name] > 4 && !It->Profile->Busy())
			{
				++Claims;
				It->Profile->ServerAward(TEXT("forgecheck:bull"), TEXT("bellow_bull"), 3, [](bool) {});
			}
		}
		return true;
	}

	class FSeeker
	{
	public:
		explicit FSeeker(int32 InWho) : Who(InWho)
		{
			FParse::Value(FCommandLine::Get(), TEXT("CalyxForgeShots="), Folder);
			if (FParse::Param(FCommandLine::Get(), TEXT("CalyxForgeBack"))) Step = Back;
			Started = FPlatformTime::Seconds();
		}

		bool Tick(float)
		{
			Now = FPlatformTime::Seconds();
			if (Now - Started > 110) return End(false, FString::Printf(TEXT("step %d never finished"), Step));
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
			if (Now < Until || FScreenshotRequest::IsScreenshotRequested() || Profile.Busy()) return true;
			return Who == 0 ? Requests(Profile) : Keys(*PC, Profile);
		}

	private:
		static constexpr int32 Back = 50; // the first step after the restart

		static const FCalItemRow* Visor(const FCalProgress& P) { return P.Items.FindByPredicate([](const FCalItemRow& It) { return It.Kind == ECalItem::ForgeVisor; }); }

		/** One retune paid for and nothing else changed: the old bonus stats are on the piece, as many new ones wait. */
		static FString Retuned(const FCalProgress& Was, const FCalProgress& Is, bool bHold)
		{
			const FCalItemRow* Old = Visor(Was);
			const FCalItemRow* New = Visor(Is);
			if (!Old || !New) return TEXT("the Visor is gone");
			const CalyxGear::FPrice Price = CalyxGear::RetunePrice(*Old, bHold);
			if (Is.Shards != Was.Shards - Price.Shards || Is.Salvage != Was.Salvage - Price.Salvage) return TEXT("the retune did not cost its price once");
			if (New->Affixes != Old->Affixes || New->Pending.Num() != Old->Affixes.Num()) return TEXT("the retune does not offer a choice");
			return FString();
		}

		/** The choice made, at no further cost. */
		static FString Chosen(const FCalProgress& Was, const FCalProgress& Is, bool bNew)
		{
			const FCalItemRow* Old = Visor(Was);
			const FCalItemRow* New = Visor(Is);
			if (!Old || !New || New->Pending.Num() > 0 || New->Affixes != (bNew ? Old->Pending : Old->Affixes)) return TEXT("the piece does not have the stats that were chosen");
			return Is.Shards == Was.Shards && Is.Salvage == Was.Salvage && Is.Revision == Was.Revision + 1 ? FString() : FString(TEXT("the choice did more than it should"));
		}

		void Next(double Wait = .3) { ++Step; Until = Now + Wait; }
		void Press(ACalyxController& PC, const FKey& Key, double Wait = .5) { Send(PC, Key, true); Held = Key; KeyUp = Now + .12; ++Step; AfterKey = Wait; }
		void Tap(ACalyxController& PC, const FKey& Key) { Send(PC, Key, true); Held = Key; KeyUp = Now + .12; }
		static void Send(ACalyxController& PC, const FKey& Key, bool bDown)
		{
			PC.InputKey(FInputKeyEventArgs(PC.GetWorld()->GetGameViewport() ? PC.GetWorld()->GetGameViewport()->Viewport : nullptr,
				UInputDeviceLibrary::GetDefaultInputDevice(), Key, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
		}
		void Shot(const TCHAR* Name) { if (!Folder.IsEmpty()) FScreenshotRequest::RequestScreenshot(Folder / (FString(Name) + TEXT(".png")), true, false); Next(); }

		/** One order paid for, and one new piece of that kind, Rare or better and ready to wear. */
		static FString Ordered(const FCalProgress& Was, const FCalProgress& Is, ECalItem Kind)
		{
			const FCalCommission& Order = CalyxCommission::Orders()[0];
			const CalyxGear::FPrice Price = CalyxCommission::Price(Was, Order);
			if (CalyxCommission::Count(Is, Valve) != CalyxCommission::Count(Was, Valve) - Order.Count) return TEXT("the valves were not taken once");
			if (Is.Shards != Was.Shards - Price.Shards || Is.Salvage != Was.Salvage - Price.Salvage) return TEXT("the price paid is not the price shown");
			if (Is.Items.Num() != Was.Items.Num() + 1) return TEXT("there is not exactly one new piece");
			const FCalItemRow& Row = Is.Items.Last();
			if (Row.Kind != Kind || CalyxGear::Quality(Row) < ECalRarity::Rare || CalyxGear::RequiredLevel(Row) > CalyxGear::Level(Is.XP)) return TEXT("it is not the piece that was ordered");
			return FString();
		}

		/** The first Seeker. Sends its requests straight to the server. */
		bool Requests(UCalyxProfileComponent& Profile)
		{
			const FCalProgress& P = Profile.Progress();
			const int32 Order = CalyxCommission::Orders()[0].Id;
			switch (Step)
			{
			case 0:
				if (!Profile.AtForge()) return true;
				Before = P;
				Profile.ServerCommission(999, ECalItem::ReedCrown, P.Revision);
				Profile.ServerCommission(Order, ECalItem::HealingSalve, P.Revision);
				Profile.ServerCommission(Order, ECalItem(30), P.Revision); // no such piece. Anything over 31 would arrive as another number
				Profile.ServerCommission(Order, ECalItem::ReedCrown, P.Revision + 5);
				Next(1.5);
				return true;
			case 1:
				if (!(P == Before)) return End(false, TEXT("a false order changed something"));
				for (int32 Twice = 0; Twice < 2; ++Twice) Profile.ServerCommission(Order, ECalItem::HoundMantle, Before.Revision);
				Next(1.5);
				return true;
			case 2:
				if (const FString Why = Ordered(Before, P, ECalItem::HoundMantle); !Why.IsEmpty()) return End(false, Why + TEXT(": ") + Profile.Notice());
				UE_LOG(LogCalyx, Display, TEXT("FORGECHECK MILESTONE false orders refused, a double press made one piece"));
				Before = P;
				Piece = Visor(P)->Id;
				// A stat the piece does not have, one that does not exist, and a choice nobody offered.
				for (int32 Stat = 1; Stat < int32(ECalAffix::Count); ++Stat)
				{
					if (Visor(P)->Affixes.ContainsByPredicate([Stat](const FCalAffix& It) { return It.Stat == ECalAffix(Stat); })) continue;
					Profile.ServerRetune(Piece, ECalAffix(Stat), P.Revision);
					break;
				}
				Profile.ServerRetune(Piece, ECalAffix(15), P.Revision);
				Profile.ServerRetuneChoice(Piece, true, P.Revision);
				Next(1.5);
				return true;
			case 3:
				if (!(P == Before)) return End(false, TEXT("a false retune changed something"));
				for (int32 Twice = 0; Twice < 2; ++Twice) Profile.ServerRetune(Piece, ECalAffix::None, Before.Revision);
				Next(1.5);
				return true;
			case 4:
				if (const FString Why = Retuned(Before, P, false); !Why.IsEmpty()) return End(false, Why + TEXT(": ") + Profile.Notice());
				Before = P;
				Profile.ServerRetune(Piece, ECalAffix::None, P.Revision);
				Profile.ServerTemper(Piece, P.Revision);
				Profile.ServerScrap(Piece, P.Revision);
				Next(1.5);
				return true;
			case 5:
				if (!(P == Before)) return End(false, TEXT("work went on before the choice was made"));
				for (int32 Twice = 0; Twice < 2; ++Twice) Profile.ServerRetuneChoice(Piece, true, P.Revision);
				Next(1.5);
				return true;
			case 6:
				if (const FString Why = Chosen(Before, P, true); !Why.IsEmpty()) return End(false, Why + TEXT(": ") + Profile.Notice());
				Before = P;
				Profile.ServerRetune(Piece, ECalAffix::None, P.Revision);
				Next(1.5);
				return true;
			case 7:
				if (const FString Why = Retuned(Before, P, false); !Why.IsEmpty()) return End(false, Why + TEXT(": ") + Profile.Notice());
				return End(true, TEXT("double presses paid once, nothing skips the choice. Left with one open"));
			case Back:
				if (!Visor(P) || Visor(P)->Pending.Num() != 3) return End(false, TEXT("the choice did not wait"));
				Before = P;
				Piece = Visor(P)->Id;
				for (int32 Twice = 0; Twice < 2; ++Twice) Profile.ServerRetuneChoice(Piece, false, P.Revision);
				Next(1.5);
				return true;
			case Back + 1:
				if (const FString Why = Chosen(Before, P, false); !Why.IsEmpty()) return End(false, Why + TEXT(": ") + Profile.Notice());
				return End(true, TEXT("came back to the choice and kept the old stats"));
			default: return true;
			}
		}

		/** The second Seeker, with the keyboard only. */
		bool Keys(ACalyxController& PC, UCalyxProfileComponent& Profile)
		{
			if (AfterKey > 0) { Until = Now + AfterKey; AfterKey = 0; return true; }
			const FCalProgress& P = Profile.Progress();
			FCalyxJobPanel* Shop = PC.Jobs && PC.Jobs->Current() == ECalJobView::Workshop ? PC.Jobs.Get() : nullptr;
			const int32 Need = CalyxCommission::Orders()[0].Count;
			switch (Step)
			{
			case 0:
				if (!Profile.AtForge() || CalyxCommission::Count(P, Valve) < Need) return true;
				Next(.9);
				return true;
			case 1: Shot(TEXT("valves_arrive")); return true;
			case 2: Next(3); return true; // the second claim of the same Bull has come and gone
			case 3:
				if (CalyxCommission::Count(P, Valve) != Need) return End(false, TEXT("one Bull gave its valves twice"));
				Press(PC, EKeys::B);
				return true;
			case 4:
				if (!Shop) return End(false, TEXT("B did not open the Workshop"));
				if (Shop->RecipeId() != FCalyxJobPanel::FirstOrderId) { Tap(PC, EKeys::Down); return true; }
				Next(.5);
				return true;
			case 5: Shot(TEXT("order_first")); return true;
			case 6:
				if (!Shop) return End(false, TEXT("the Workshop closed"));
				if (Shop->ChosenKind() != ECalItem::FoundryCuirass) { Tap(PC, EKeys::Right); return true; }
				Next(.5);
				return true;
			case 7: Shot(TEXT("order_ready")); return true;
			case 8: Before = P; Press(PC, EKeys::Enter, 1.5); return true;
			case 9:
				if (const FString Why = Ordered(Before, P, ECalItem::FoundryCuirass); !Why.IsEmpty()) return End(false, Why + TEXT(": ") + Profile.Notice());
				if (!Shop || Shop->Commissioned() != P.Items.Last().Id) return End(false, TEXT("the page does not show the new piece"));
				Shot(TEXT("order_made"));
				return true;
			case 10: Press(PC, EKeys::Enter, 1); return true; // nothing left to pay with
			case 11:
				if (P.Revision != Before.Revision + 1) return End(false, TEXT("an order went through without valves"));
				UE_LOG(LogCalyx, Display, TEXT("FORGECHECK MILESTONE saw the valves, chose a piece and had it made"));
				Press(PC, EKeys::B);
				return true;
			case 12: Press(PC, EKeys::I, 1); return true;
			case 13: if (!PC.IsProfileOpen()) return End(false, TEXT("the gear sheet did not open")); Press(PC, EKeys::G); return true;
			case 14: Shot(TEXT("retune_ask")); return true;
			case 15: Press(PC, EKeys::Two); return true;
			case 16: Shot(TEXT("retune_hold")); return true;
			case 17: Before = P; Press(PC, EKeys::Enter, 1.5); return true;
			case 18:
				if (const FString Why = Retuned(Before, P, true); !Why.IsEmpty()) return End(false, Why + TEXT(": ") + Profile.Notice());
				if (Visor(P)->Pending[1] != Visor(P)->Affixes[1]) return End(false, TEXT("the held stat changed"));
				Shot(TEXT("retune_choice"));
				Before = P;
				return true;
			case 19: Press(PC, EKeys::X); return true;
			case 20: Press(PC, EKeys::Enter, 1); return true;
			case 21: Press(PC, EKeys::T, 1); return true;
			case 22: Press(PC, EKeys::G); return true;
			case 23:
				// X, T and G were refused. Enter still wears the piece, with its old stats.
				if (!Visor(P) || Visor(P)->Equipped != ECalSlot::Head) return End(false, TEXT("a piece that waits for a choice can't be worn"));
				if (Visor(P)->Pending != Visor(Before)->Pending || Visor(P)->Affixes != Visor(Before)->Affixes || Visor(P)->ItemLevel != Visor(Before)->ItemLevel
					|| P.Shards != Before.Shards || P.Salvage != Before.Salvage) return End(false, TEXT("a key worked on the piece before the choice"));
				return End(true, TEXT("held a stat, saw both sets, left without choosing"));
			case Back:
				if (!Visor(P) || Visor(P)->Pending.Num() != 3) return End(false, TEXT("the choice did not wait"));
				Before = P;
				Press(PC, EKeys::I, 1);
				return true;
			case Back + 1: Shot(TEXT("choice_after_restart")); return true;
			case Back + 2: Press(PC, EKeys::Two, 1.5); return true;
			case Back + 3:
				if (const FString Why = Chosen(Before, P, true); !Why.IsEmpty()) return End(false, Why + TEXT(": ") + Profile.Notice());
				Shot(TEXT("new_stats_taken"));
				return true;
			case Back + 4: return End(true, TEXT("came back to the choice and took the new stats"));
			default: return true;
			}
		}

		const int32 Who;
		FString Folder;
		FKey Held = EKeys::Invalid;
		FCalProgress Before;
		FGuid Piece;
		double Started = 0, Now = 0, Until = 0, KeyUp = 0, AfterKey = 0;
		int32 Step = 0;
	};

	const struct FForgeCheckStart
	{
		FForgeCheckStart()
		{
			FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
			{
				FString Part;
				if (!FParse::Value(FCommandLine::Get(), TEXT("CalyxForgeCheck="), Part)) return;
				if (Part == TEXT("server"))
				{
					// After the restart both must come back on their own, to what was saved.
					if (!FParse::Param(FCommandLine::Get(), TEXT("CalyxForgeSeed"))) return;
					Seed();
					FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Arrived = TMap<FString, double>(), Claims = 0](float) mutable { return Host(Arrived, Claims); }), .25f);
					return;
				}
				TSharedRef<FSeeker> Run = MakeShared<FSeeker>(Part == TEXT("one") ? 0 : 1);
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt) { return Run->Tick(Dt); }));
			});
		}
	} ForgeCheckStart;
}
}

#endif
