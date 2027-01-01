// Development only. Experience on a real local server: a kill alone, the next one in a party of two, and a defeat afterwards.
//   -CalyxExperienceCheck=server  writes two Seekers into the isolated save of -CalyxProfileTest=<id>, stands both at the first Hound
//                                 and fells it with a blow from the first one. Once they are a party it does the same again
//   -CalyxExperienceCheck=one     level 1. Strikes, invites the other, and takes the pictures for -CalyxExperienceShots=<dir>
//   -CalyxExperienceCheck=two     level 4. Never strikes, and accepts the invitation
// scripts/check_experience.py drives it and compares the amounts with docs/11-levels-and-experience.md.
#include "Calyx.h"

#if WITH_EDITOR && !UE_BUILD_SHIPPING

#include "CalyxCharacter.h"
#include "CalyxGear.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileStore.h"
#include "CalyxSocial.h"
#include "CalyxWorld.h"
#include "Components/CapsuleComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "HuntPlayerComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "ScrapHound.h"
#include "UnrealClient.h"

namespace CalyxExperienceCheck
{
namespace
{
	const TCHAR* const Names[] = { TEXT("Levels One"), TEXT("Levels Two") };
	constexpr int32 Levels[] = { 1, 4 };
	const FVector2D HuntingGround(300, 0);

	bool End(bool bPassed, const FString& Detail)
	{
		UE_LOG(LogCalyx, Display, TEXT("EXPERIENCECHECK %s %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"), *Detail);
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
		{
			FCalyxProfileStore Store(Path);
			const auto Note = [&Failed](FCalSaveResult Result) { if (!Result.bOk) Failed = Result.Error; };
			for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
			{
				FCalProgress State = CalyxGear::Starter(Names[I], FCalLook());
				State.XP = CalyxGear::LevelXP(Levels[I]);
				const FGuid Session = FGuid::NewGuid();
				Store.Open(I + 1, Session, [](FCalSaveResult) {}); // an empty slot is no mistake here
				Store.Create(I + 1, Session, State, Note);
				Store.Close(I + 1, Session, Note);
				Store.Flush();
			}
		}
		if (!Failed.IsEmpty()) { End(false, TEXT("the test Seekers were not saved: ") + Failed); return; }
		UE_LOG(LogCalyx, Display, TEXT("EXPERIENCECHECK SEEDED"));
	}

	class FHost
	{
	public:
		bool Tick(float)
		{
			UWorld* World = GameWorld();
			const double Now = FPlatformTime::Seconds();
			ACalyxCharacter* Who[2] = {};
			for (TActorIterator<ACalyxCharacter> It(World); World && It; ++It)
				for (int32 I = 0; I < 2; ++I)
					if (It->Profile && It->Profile->Playing() && It->Profile->Progress().Name == Names[I]) Who[I] = *It;
			if (!Who[0] || !Who[1] || Now < Until) return true;
			AScrapHound* Hound = nullptr;
			for (TActorIterator<AScrapHound> It(World); It; ++It)
				if (!It->IsDead() && FVector2D::Distance(FVector2D(It->GetActorLocation()), HuntingGround) < 2500.) Hound = *It;
			const auto Xp = [&Who](int32 I) { return Who[I]->Profile->Progress().XP; };
			const auto Say = [&](const TCHAR* What)
			{
				UE_LOG(LogCalyx, Display, TEXT("EXPERIENCECHECK PAID %s level=%d parts=%d one=%d two=%d"), What, Level, Parts, Xp(0) - Before[0], Xp(1) - Before[1]);
			};
			switch (Step)
			{
			case 0:
			case 3:
				if (!Hound || Who[0]->Profile->Busy() || Who[1]->Profile->Busy()) return true;
				if (Step == 3 && !Who[0]->GetPlayerState<ACalyxPlayerState>()->IsInSameParty(Who[1]->GetPlayerState<ACalyxPlayerState>())) return true;
				for (int32 I = 0; I < 2; ++I)
				{
					const double Half = Who[I]->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
					const FVector Ground(HuntingGround.X - 900, HuntingGround.Y + (I ? 260 : 0), Who[I]->GetActorLocation().Z + Half);
					if (Step == 0) Who[I]->TeleportTo(Ground, FRotator::ZeroRotator, false, false);
				}
				++Step;
				Until = Now + 2;
				return true;
			case 1:
			case 4:
				if (!Hound) return true;
				for (int32 I = 0; I < 2; ++I) Before[I] = Xp(I);
				Level = Hound->Level();
				Hound->ServerHit(Who[0], 100000, false, ECalAction::Thrust1);
				if (!Hound->IsDead()) return End(false, TEXT("the blow did not fell the Hound"));
				Parts = FMath::CountBits(Hound->BrokenMask());
				++Step;
				Until = Now + 3;
				return true;
			case 2:
				Say(TEXT("alone"));
				++Step;
				return true;
			case 5:
				Say(TEXT("party"));
				Before[0] = Xp(0);
				Who[0]->Hunt->ServerApplyDamage(100000, FVector(HuntingGround, 0));
				if (!Who[0]->Hunt->IsDefeated()) return true; // safe for a moment, so try again
				Until = Now + 4;
				++Step;
				return true;
			case 6:
				UE_LOG(LogCalyx, Display, TEXT("EXPERIENCECHECK DEFEATED lost=%d"), Before[0] - Xp(0));
				UE_LOG(LogCalyx, Display, TEXT("EXPERIENCECHECK PASS server"));
				++Step;
				return true;
			default: return true;
			}
		}

	private:
		double Until = 0;
		int32 Step = 0, Level = 0, Parts = 0, Before[2] = {};
	};

	class FSeeker
	{
	public:
		explicit FSeeker(int32 InWho) : Who(InWho), Started(FPlatformTime::Seconds()) { FParse::Value(FCommandLine::Get(), TEXT("CalyxExperienceShots="), Folder); }

		bool Tick(float)
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - Started > 120) return End(false, FString::Printf(TEXT("saw %d kills in time"), Seen));
			UWorld* World = GameWorld();
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			ACalyxCharacter* Me = PC ? Cast<ACalyxCharacter>(PC->GetPawn()) : nullptr;
			ACalyxPlayerState* Mine = Me ? Me->GetPlayerState<ACalyxPlayerState>() : nullptr;
			if (!Mine || !Me->Profile || !Me->HasActorBegunPlay() || Now < Until) return true;
			UCalyxProfileComponent& Profile = *Me->Profile;
			if (!Profile.Playing())
			{
				if (Profile.Busy()) return true;
				Until = Now + 1;
				if (Profile.Step() == ECalProfileStep::Choose) Profile.ServerOpen(Who + 1);
				else if (Profile.Step() == ECalProfileStep::Ready) Profile.ServerEnter();
				else return End(false, TEXT("could not enter: ") + Profile.Notice());
				return true;
			}
			// What the HUD draws from. The second Seeker is paid once, and only for the kill in the party.
			const TArray<UCalyxProfileComponent::FGainShown>& Gains = Profile.RecentGains();
			if (Gains.Num() > Seen)
			{
				const UCalyxProfileComponent::FGainShown& Gain = Gains[Seen];
				if (World->GetTimeSeconds() - Gain.Time < .5) return true;
				UE_LOG(LogCalyx, Display, TEXT("EXPERIENCECHECK LINE amount=%d level=%d share=%d"), Gain.Note.Amount, Gain.Note.Level, Gain.Note.Percent);
				if (!Folder.IsEmpty()) FScreenshotRequest::RequestScreenshot(Folder / (Seen ? TEXT("gain_party.png") : TEXT("gain_alone.png")), true, false);
				++Seen;
				Until = Now + 1;
				return true;
			}
			if (!Mine->IsInInvitedParty())
			{
				Until = Now + 1;
				if (Who == 0 && Seen == 1)
				{
					for (TActorIterator<ACalyxPlayerState> It(World); It; ++It)
						if (*It != Mine) Mine->ServerInvitePlayerByGuestId(It->GetGuestId());
				}
				else if (Who == 1 && Mine->HasPendingPartyInvite()) Mine->ServerAcceptPartyInvite();
				return true;
			}
			if (Seen < (Who == 0 ? 2 : 1)) return true;
			Until = Now + 10; // the server defeats the first one and compares the totals
			if (bLast) return End(true, FString::Printf(TEXT("saw %d gains"), Seen));
			bLast = true;
			return true;
		}

	private:
		const int32 Who;
		const double Started;
		FString Folder;
		double Until = 0;
		int32 Seen = 0;
		bool bLast = false;
	};

	const struct FExperienceCheckStart
	{
		FExperienceCheckStart()
		{
			FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
			{
				FString Part;
				if (!FParse::Value(FCommandLine::Get(), TEXT("CalyxExperienceCheck="), Part)) return;
				if (Part == TEXT("server"))
				{
					Seed();
					TSharedRef<FHost> Run = MakeShared<FHost>();
					FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt) { return Run->Tick(Dt); }), .25f);
					return;
				}
				TSharedRef<FSeeker> Run = MakeShared<FSeeker>(Part == TEXT("one") ? 0 : 1);
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt) { return Run->Tick(Dt); }));
			});
		}
	} ExperienceCheckStart;
}
}

#endif
