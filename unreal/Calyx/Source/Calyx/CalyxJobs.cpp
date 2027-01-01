#include "CalyxJobs.h"

#include "Calyx.h"
#include "CalyxGear.h"
#include "Dom/JsonObject.h"
#include "Misc/Crc.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace CalyxJobsPrivate
{
	// Ceilings for the catalogue, so a typo cannot hand out levels. A Scrap-Hound wreck alone is worth 110 XP and 28 shards.
	constexpr int32 MaxRewardXP = 250;
	constexpr int32 MaxRewardShards = 100;

	// ------------------------------------------------------------------ Catalogue

	bool ReadEvent(const FString& Text, ECalJobEvent& Out)
	{
		if (Text == TEXT("kill")) { Out = ECalJobEvent::Kill; return true; }
		if (Text == TEXT("break_part")) { Out = ECalJobEvent::BreakPart; return true; }
		if (Text == TEXT("collect")) { Out = ECalJobEvent::Collect; return true; }
		if (Text == TEXT("interact")) { Out = ECalJobEvent::Interact; return true; }
		if (Text == TEXT("reach_zone")) { Out = ECalJobEvent::ReachZone; return true; }
		if (Text == TEXT("activate_relay")) { Out = ECalJobEvent::ActivateRelay; return true; }
		if (Text == TEXT("clear_vault")) { Out = ECalJobEvent::ClearVault; return true; }
		return false;
	}

	bool ReadSite(const FString& Text, ECalJobSite& Out)
	{
		if (Text == TEXT("none")) { Out = ECalJobSite::None; return true; }
		if (Text == TEXT("mechanic")) { Out = ECalJobSite::Mechanic; return true; }
		if (Text == TEXT("lodge")) { Out = ECalJobSite::Lodge; return true; }
		if (Text == TEXT("cart")) { Out = ECalJobSite::Cart; return true; }
		if (Text == TEXT("relay")) { Out = ECalJobSite::Relay; return true; }
		if (Text == TEXT("camp")) { Out = ECalJobSite::Camp; return true; }
		if (Text == TEXT("lost_cart")) { Out = ECalJobSite::LostCart; return true; }
		if (Text == TEXT("west_depot")) { Out = ECalJobSite::WestDepot; return true; }
		return false;
	}

	/** Only what the world can really report today. Add a target here together with the code that sends it. */
	bool IsPlayable(ECalJobEvent Event, const FString& Target)
	{
		switch (Event)
		{
		case ECalJobEvent::Kill:
		case ECalJobEvent::Collect:
			return Target == TEXT("hound") || Target == TEXT("fanear") || Target == TEXT("sower") || Target == TEXT("bull");
		case ECalJobEvent::BreakPart:
			return Target == TEXT("fanear_fan");
		case ECalJobEvent::Interact:
			return Target == TEXT("cart") || Target == TEXT("lost_cart") || Target == TEXT("west_depot");
		case ECalJobEvent::ReachZone:
			return Target == TEXT("reach") || Target == TEXT("foundry");
		case ECalJobEvent::ActivateRelay:
			return Target == TEXT("ford");
		default:
			return false; // No vault to clear yet.
		}
	}

	bool ReadText(const FJsonObject& From, const TCHAR* Field, int32 MaxLength, FString& Out, FString& Error)
	{
		if (!From.TryGetStringField(Field, Out) || Out.IsEmpty() || Out.Len() > MaxLength)
		{
			Error = FString::Printf(TEXT("\"%s\" needs 1 to %d characters"), Field, MaxLength);
			return false;
		}
		return true;
	}

	bool ReadWhole(const FJsonObject& From, const TCHAR* Field, int32 Low, int32 High, int32& Out, FString& Error)
	{
		double Value = 0;
		if (!From.TryGetNumberField(Field, Value) || Value < Low || Value > High || Value != FMath::FloorToDouble(Value))
		{
			Error = FString::Printf(TEXT("\"%s\" needs a whole number from %d to %d"), Field, Low, High);
			return false;
		}
		Out = static_cast<int32>(Value);
		return true;
	}

	bool ReadGoal(const FJsonObject& From, FCalJobGoal& Out, FString& Error)
	{
		FString Event, Target, Hint;
		if (!ReadText(From, TEXT("event"), 32, Event, Error) || !ReadText(From, TEXT("target"), 32, Target, Error)
			|| !ReadText(From, TEXT("hint"), 32, Hint, Error) || !ReadText(From, TEXT("label"), 64, Out.Label, Error)
			|| !ReadWhole(From, TEXT("need"), 1, CalyxJobs::MaxCount, Out.Need, Error)
			|| (From.HasField(TEXT("found")) && !ReadText(From, TEXT("found"), 96, Out.Found, Error)))
		{
			return false;
		}
		if (!ReadEvent(Event, Out.Event) || !IsPlayable(Out.Event, Target))
		{
			Error = FString::Printf(TEXT("nothing in the world reports \"%s\" for \"%s\""), *Event, *Target);
			return false;
		}
		if (!ReadSite(Hint, Out.Hint))
		{
			Error = FString::Printf(TEXT("unknown hint \"%s\""), *Hint);
			return false;
		}
		Out.Target = FName(*Target);
		return true;
	}

	bool ReadJob(const FJsonObject& From, FCalJobDef& Out, FString& Error)
	{
		FString Giver;
		const TArray<TSharedPtr<FJsonValue>>* Goals = nullptr;
		if (!ReadWhole(From, TEXT("id"), 1, MAX_int32, Out.Id, Error)
			|| !ReadText(From, TEXT("title"), 40, Out.Title, Error)
			|| !ReadText(From, TEXT("offer"), 280, Out.Offer, Error)
			|| !ReadText(From, TEXT("return"), 160, Out.ReturnLine, Error)
			|| !ReadText(From, TEXT("giver"), 32, Giver, Error)
			|| !ReadWhole(From, TEXT("requires"), 0, MAX_int32, Out.RequiresId, Error)
			|| !ReadWhole(From, TEXT("minLevel"), 1, CalyxGear::MaxLevel, Out.MinLevel, Error)
			|| !ReadWhole(From, TEXT("xp"), 0, MaxRewardXP, Out.RewardXP, Error)
			|| !ReadWhole(From, TEXT("shards"), 0, MaxRewardShards, Out.RewardShards, Error))
		{
			return false;
		}
		FString Gear;
		if (From.TryGetStringField(TEXT("gear"), Gear))
		{
			Out.RewardGear = Gear == TEXT("uncommon") ? ECalRarity::Uncommon : Gear == TEXT("rare") ? ECalRarity::Rare : ECalRarity::Common;
			if (Out.RewardGear == ECalRarity::Common)
			{
				Error = TEXT("\"gear\" can be \"uncommon\" or \"rare\"");
				return false;
			}
		}
		if (!From.TryGetBoolField(TEXT("repeatable"), Out.bRepeatable))
		{
			Error = TEXT("\"repeatable\" needs true or false");
			return false;
		}
		if (!ReadSite(Giver, Out.Giver) || (Out.Giver != ECalJobSite::Mechanic && Out.Giver != ECalJobSite::Lodge))
		{
			Error = FString::Printf(TEXT("\"%s\" does not hand out jobs"), *Giver);
			return false;
		}
		if (!From.TryGetArrayField(TEXT("goals"), Goals) || Goals->IsEmpty() || Goals->Num() > CalyxJobs::MaxGoals)
		{
			Error = FString::Printf(TEXT("needs 1 to %d goals"), CalyxJobs::MaxGoals);
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Goals)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object->IsValid())
			{
				Error = TEXT("a goal is not an object");
				return false;
			}
			if (!ReadGoal(**Object, Out.Goals.AddDefaulted_GetRef(), Error))
			{
				return false;
			}
		}
		return true;
	}

	bool CheckLinks(const TArray<FCalJobDef>& Jobs, FString& Error)
	{
		const auto Lookup = [&Jobs](int32 Id) { return Jobs.FindByPredicate([Id](const FCalJobDef& Def) { return Def.Id == Id; }); };
		for (const FCalJobDef& Job : Jobs)
		{
			if (Lookup(Job.Id) != &Job)
			{
				Error = FString::Printf(TEXT("job %d appears twice"), Job.Id);
				return false;
			}
			// More steps than there are jobs means the chain is a loop.
			int32 Steps = 0;
			for (int32 Next = Job.RequiresId; Next != 0; ++Steps)
			{
				const FCalJobDef* Before = Lookup(Next);
				if (!Before || Steps >= Jobs.Num())
				{
					Error = FString::Printf(TEXT("job %d can never be unlocked"), Job.Id);
					return false;
				}
				Next = Before->RequiresId;
			}
		}
		return true;
	}

	bool Parse(const FString& Text, TArray<FCalJobDef>& Out, FString& Error)
	{
		TSharedPtr<FJsonObject> Root;
		const TArray<TSharedPtr<FJsonValue>>* Jobs = nullptr;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<TCHAR>::Create(Text), Root) || !Root.IsValid()
			|| !Root->TryGetArrayField(TEXT("jobs"), Jobs) || Jobs->IsEmpty())
		{
			Error = TEXT("not JSON with a \"jobs\" list");
			return false;
		}
		for (int32 Index = 0; Index < Jobs->Num(); ++Index)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!(*Jobs)[Index].IsValid() || !(*Jobs)[Index]->TryGetObject(Object) || !Object->IsValid())
			{
				Error = FString::Printf(TEXT("entry %d is not an object"), Index);
				return false;
			}
			if (!ReadJob(**Object, Out.AddDefaulted_GetRef(), Error))
			{
				Error = FString::Printf(TEXT("entry %d: %s"), Index, *Error);
				return false;
			}
		}
		return CheckLinks(Out, Error);
	}

	TArray<FCalJobDef> Load()
	{
		const FString Path = FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("Jobs.json"));
		TArray<FCalJobDef> Jobs;
		FString Text, Error;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			Error = TEXT("cannot read the file");
		}
		else if (Parse(Text, Jobs, Error))
		{
			UE_LOG(LogCalyx, Display, TEXT("Jobs: %d in the catalogue"), Jobs.Num());
			return Jobs;
		}
		// Half a catalogue would be worse than none. Saved journals are left alone either way.
		UE_LOG(LogCalyx, Error, TEXT("Jobs: %s: %s. No jobs are available."), *Path, *Error);
		return TArray<FCalJobDef>();
	}

	// ------------------------------------------------------------------ Journal

	bool InProgress(ECalJobState State)
	{
		return State == ECalJobState::Active || State == ECalJobState::Ready;
	}

	FCalJobRun* Row(FCalJournal& Journal, int32 Id)
	{
		return Journal.Jobs.FindByPredicate([Id](const FCalJobRun& Entry) { return Entry.Id == Id; });
	}

	/** Fits saved progress to the goals as they are now, counts a relay found earlier, and marks the job Ready when all is done. */
	void Settle(FCalJobRun& Entry, const FCalJobDef& Def, uint32 Discovered)
	{
		if (!InProgress(Entry.State))
		{
			return;
		}
		Entry.Counts.SetNumZeroed(Def.Goals.Num());
		bool bDone = true;
		for (int32 Index = 0; Index < Def.Goals.Num(); ++Index)
		{
			const FCalJobGoal& Goal = Def.Goals[Index];
			const bool bKnownRelay = Goal.Event == ECalJobEvent::ActivateRelay && (Discovered & CalyxJobs::FordRelay) != 0;
			int32& Have = Entry.Counts[Index];
			// Ready was earned. A later change to the catalogue does not take it back.
			Have = (bKnownRelay || Entry.State == ECalJobState::Ready) ? Goal.Need : FMath::Clamp(Have, 0, Goal.Need);
			bDone &= Have >= Goal.Need;
		}
		if (bDone)
		{
			Entry.State = ECalJobState::Ready;
		}
	}

	/** When the pinned job ends, the pin moves to another one in progress. Something to hand in goes first. */
	void MovePin(FCalJournal& Journal, int32 EndedId)
	{
		if (Journal.Pinned != EndedId)
		{
			return;
		}
		Journal.Pinned = 0;
		for (const FCalJobRun& Entry : Journal.Jobs)
		{
			if (Entry.State == ECalJobState::Ready)
			{
				Journal.Pinned = Entry.Id;
				return;
			}
			if (Entry.State == ECalJobState::Active && Journal.Pinned == 0)
			{
				Journal.Pinned = Entry.Id;
			}
		}
	}

	bool Credit(FCalJournal& Journal, ECalJobEvent Event, FName Target, int32 Count)
	{
		bool bChanged = false;
		for (FCalJobRun& Entry : Journal.Jobs)
		{
			const FCalJobDef* Def = Entry.State == ECalJobState::Active ? CalyxJobs::Find(Entry.Id) : nullptr;
			if (!Def || !Def->Goals.ContainsByPredicate([&](const FCalJobGoal& Goal) { return Goal.Event == Event && Goal.Target == Target; }))
			{
				continue;
			}
			FCalJobRun Next = Entry;
			Settle(Next, *Def, Journal.Discovered);
			for (int32 Index = 0; Index < Def->Goals.Num(); ++Index)
			{
				const FCalJobGoal& Goal = Def->Goals[Index];
				if (Goal.Event == Event && Goal.Target == Target)
				{
					Next.Counts[Index] += FMath::Min(Count, Goal.Need - Next.Counts[Index]);
				}
			}
			Settle(Next, *Def, Journal.Discovered);
			if (!(Next == Entry))
			{
				Entry = MoveTemp(Next);
				bChanged = true;
			}
		}
		return bChanged;
	}

	/** The clue this Seeker already has from a place, while the job is still in the journal. */
	FString KnownClue(const FCalJournal& Journal, FName Target)
	{
		for (const FCalJobRun& Entry : Journal.Jobs)
		{
			const FCalJobDef* Def = InProgress(Entry.State) ? CalyxJobs::Find(Entry.Id) : nullptr;
			for (int32 Index = 0; Def && Index < Def->Goals.Num(); ++Index)
			{
				const FCalJobGoal& Goal = Def->Goals[Index];
				if (Goal.Event == ECalJobEvent::Interact && Goal.Target == Target && !Goal.Found.IsEmpty()
					&& Entry.Counts.IsValidIndex(Index) && Entry.Counts[Index] >= Goal.Need)
				{
					return Goal.Found;
				}
			}
		}
		return FString();
	}

	bool UseSite(FCalJournal& Journal, ECalJobSite Site, FString& Error)
	{
		if (Site == ECalJobSite::LostCart || Site == ECalJobSite::WestDepot)
		{
			const FName Target(Site == ECalJobSite::LostCart ? TEXT("lost_cart") : TEXT("west_depot"));
			if (!Credit(Journal, ECalJobEvent::Interact, Target, 1))
			{
				Error = KnownClue(Journal, Target);
				if (Error.IsEmpty())
				{
					Error = TEXT("There is nothing new here.");
				}
				return false;
			}
			return true;
		}
		if (Site == ECalJobSite::Cart)
		{
			if (!Credit(Journal, ECalJobEvent::Interact, FName(TEXT("cart")), 1))
			{
				Error = TEXT("The load is secure."); // No active job wants it. Nothing to save.
				return false;
			}
			return true;
		}
		if (Site == ECalJobSite::Relay)
		{
			Journal.Discovered |= CalyxJobs::FordRelay;
			for (FCalJobRun& Entry : Journal.Jobs)
			{
				if (const FCalJobDef* Def = CalyxJobs::Find(Entry.Id))
				{
					Settle(Entry, *Def, Journal.Discovered);
				}
			}
			return true;
		}
		Error = TEXT("There is nothing to use here.");
		return false;
	}

	FString ReturnTo(ECalJobSite Giver)
	{
		return Giver == ECalJobSite::Lodge
			? TEXT("Go to the Lodge board by the stash at Sunreach.")
			: TEXT("Go to the mechanic at the Sunreach forge.");
	}

	bool Accept(const FCalProgress& Player, FCalJournal& Journal, const FCalJobDef& Def, FString& Error)
	{
		FCalJobRun* Entry = Row(Journal, Def.Id);
		if (Entry && InProgress(Entry->State))
		{
			Error = TEXT("You already have this job.");
			return false;
		}
		if (Entry && Entry->Completions > 0 && !Def.bRepeatable)
		{
			Error = TEXT("You have already finished this job.");
			return false;
		}
		if (CalyxGear::Level(Player.XP) < Def.MinLevel)
		{
			Error = FString::Printf(TEXT("Reach level %d first."), Def.MinLevel);
			return false;
		}
		if (!CalyxJobs::Available(Player, Def.Id))
		{
			const FCalJobDef* Before = CalyxJobs::Find(Def.RequiresId);
			Error = Before ? FString::Printf(TEXT("Finish \"%s\" first."), *Before->Title) : FString(TEXT("This job is not available."));
			return false;
		}
		if (!Entry)
		{
			if (Journal.Jobs.Num() >= CalyxJobs::MaxRows)
			{
				Error = TEXT("Your journal is full.");
				return false;
			}
			int32 At = 0;
			while (At < Journal.Jobs.Num() && Journal.Jobs[At].Id < Def.Id)
			{
				++At;
			}
			Entry = &Journal.Jobs.InsertDefaulted_GetRef(At);
			Entry->Id = Def.Id;
		}
		if (Entry->Run >= MAX_int32)
		{
			Error = TEXT("This job is not available.");
			return false;
		}
		++Entry->Run;
		Entry->State = ECalJobState::Active;
		Entry->Counts.Reset();
		Settle(*Entry, Def, Journal.Discovered);
		if (Journal.Pinned == 0)
		{
			Journal.Pinned = Def.Id;
		}
		return true;
	}
}

namespace CalyxJobs
{
	const TArray<FCalJobDef>& All()
	{
		check(IsInGameThread());
		static const TArray<FCalJobDef> Catalogue = CalyxJobsPrivate::Load();
		return Catalogue;
	}

	const FCalJobDef* Find(int32 Id)
	{
		return Id > 0 ? All().FindByPredicate([Id](const FCalJobDef& Def) { return Def.Id == Id; }) : nullptr;
	}

	const FCalJobRun* Run(const FCalJournal& Journal, int32 Id)
	{
		return Journal.Jobs.FindByPredicate([Id](const FCalJobRun& Entry) { return Entry.Id == Id; });
	}

	bool Available(const FCalProgress& Player, int32 Id)
	{
		const FCalJobDef* Def = Find(Id);
		if (!Def || CalyxGear::Level(Player.XP) < Def->MinLevel)
		{
			return false;
		}
		if (Def->RequiresId != 0)
		{
			const FCalJobRun* Before = Run(Player.Journal, Def->RequiresId);
			if (!Before || Before->Completions <= 0)
			{
				return false;
			}
		}
		const FCalJobRun* Entry = Run(Player.Journal, Id);
		return !Entry || (!CalyxJobsPrivate::InProgress(Entry->State) && (Entry->Completions == 0 || Def->bRepeatable));
	}

	bool Valid(const FCalJournal& Journal, FString& Error)
	{
		// The database thread calls this. Keep the catalogue out of it.
		Error.Reset();
		if (Journal.Jobs.Num() > MaxRows || Journal.Pinned < 0)
		{
			Error = TEXT("Invalid journal size or pin.");
			return false;
		}
		TSet<int32> Seen;
		bool bPinFound = Journal.Pinned == 0;
		for (const FCalJobRun& Entry : Journal.Jobs)
		{
			bool bKnownId = false;
			Seen.Add(Entry.Id, &bKnownId);
			const bool bInProgress = CalyxJobsPrivate::InProgress(Entry.State);
			if (Entry.Id <= 0 || bKnownId || Entry.Run < 0 || Entry.Completions < 0 || Entry.Completions > Entry.Run
				|| Entry.State > ECalJobState::Completed || Entry.Counts.Num() > MaxGoals
				|| (bInProgress && (Entry.Counts.IsEmpty() || Entry.Completions >= Entry.Run))
				|| (Entry.State == ECalJobState::Completed && Entry.Completions == 0)
				|| Entry.Counts.ContainsByPredicate([](int32 Count) { return Count < 0 || Count > MaxCount; }))
			{
				Error = FString::Printf(TEXT("Invalid journal entry for job %d."), Entry.Id);
				return false;
			}
			bPinFound |= bInProgress && Entry.Id == Journal.Pinned;
		}
		if (!bPinFound)
		{
			Error = TEXT("The pinned job is not in progress.");
			return false;
		}
		return true;
	}

	bool Act(FCalProgress& Player, ECalJobVerb Verb, ECalJobSite Site, int32 Id, int32 SeenRun, FString& Error)
	{
		using namespace CalyxJobsPrivate;

		if (!Valid(Player.Journal, Error))
		{
			return false;
		}
		FCalJournal Next = Player.Journal;
		if (Verb == ECalJobVerb::Use)
		{
			if (!UseSite(Next, Site, Error))
			{
				return false;
			}
			Player.Journal = MoveTemp(Next);
			return true;
		}
		if (Verb > ECalJobVerb::Abandon)
		{
			Error = TEXT("That is not something a job can do.");
			return false;
		}

		FCalJobRun* Entry = Row(Next, Id);
		if (SeenRun != (Entry ? Entry->Run : 0))
		{
			Error = TEXT("This job has changed. Open it again.");
			return false;
		}
		const FCalJobDef* Def = Find(Id);
		const bool bAtGiver = Verb == ECalJobVerb::Accept || Verb == ECalJobVerb::TurnIn;
		if (bAtGiver && (!Def || Site != Def->Giver))
		{
			Error = Def ? ReturnTo(Def->Giver) : FString(TEXT("This job is not available."));
			return false;
		}
		if (Verb == ECalJobVerb::Accept)
		{
			if (!Accept(Player, Next, *Def, Error))
			{
				return false;
			}
			Player.Journal = MoveTemp(Next);
			return true;
		}
		if (!Entry || !InProgress(Entry->State))
		{
			Error = Verb == ECalJobVerb::TurnIn && Entry && Entry->State == ECalJobState::Completed
				? TEXT("You have already been paid for this job.")
				: TEXT("You are not on this job.");
			return false;
		}

		int32 XP = Player.XP;
		int32 Shards = Player.Shards;
		TOptional<FCalItemRow> Gear;
		switch (Verb)
		{
		case ECalJobVerb::TurnIn:
			Settle(*Entry, *Def, Next.Discovered);
			if (Entry->State != ECalJobState::Ready)
			{
				Error = TEXT("This job is not finished yet.");
				return false;
			}
			if (Def->RewardGear != ECalRarity::Common)
			{
				if (CalyxGear::BagCount(Player) >= CalyxGear::BagSize)
				{
					Error = TEXT("Your bag is full. Make space for the reward first.");
					return false;
				}
				// The same Seeker always gets the same roll for the same job, so trying again can't fish for a better one.
				// Only a repeatable job counts its runs. Any other could be abandoned and accepted again for new dice.
				const uint32 Run = Def->bRepeatable ? uint32(Entry->Run) : 0u;
				FRandomStream Dice(static_cast<int32>(HashCombineFast(FCrc::StrCrc32(*Player.Name), HashCombineFast(uint32(Id), Run))));
				Gear = CalyxGear::RollReward(Player, Def->RewardGear, Dice);
				do { Gear->Id = FGuid::NewGuid(); } while (CalyxGear::Find(Player, Gear->Id));
			}
			Entry->State = ECalJobState::Completed;
			++Entry->Completions;
			XP = static_cast<int32>(FMath::Min<int64>(int64(XP) + Def->RewardXP, FMath::Max(XP, CalyxGear::LevelXP(CalyxGear::MaxLevel))));
			Shards = static_cast<int32>(FMath::Min<int64>(int64(Shards) + Def->RewardShards, MAX_int32));
			MovePin(Next, Id);
			break;
		case ECalJobVerb::Abandon:
			Entry->State = ECalJobState::Available;
			Entry->Counts.Reset();
			MovePin(Next, Id);
			break;
		case ECalJobVerb::Pin:
			Next.Pinned = Id;
			break;
		case ECalJobVerb::Unpin:
			Next.Pinned = Next.Pinned == Id ? 0 : Next.Pinned;
			break;
		default:
			return false;
		}
		Player.Journal = MoveTemp(Next);
		Player.XP = XP;
		Player.Shards = Shards;
		if (Gear)
		{
			Player.Items.Add(MoveTemp(*Gear));
		}
		return true;
	}

	bool Advance(FCalProgress& Player, ECalJobEvent Event, FName Target, int32 Count)
	{
		return Count > 0 && !Target.IsNone() && CalyxJobsPrivate::Credit(Player.Journal, Event, Target, Count);
	}

	FString Clue(const FCalJournal& Before, const FCalJournal& After)
	{
		for (const FCalJobRun& Now : After.Jobs)
		{
			const FCalJobDef* Def = CalyxJobsPrivate::InProgress(Now.State) ? Find(Now.Id) : nullptr;
			const FCalJobRun* Old = Def ? Run(Before, Now.Id) : nullptr;
			if (!Old || Old->Run != Now.Run)
			{
				continue;
			}
			for (int32 Index = 0; Index < Def->Goals.Num(); ++Index)
			{
				const FCalJobGoal& Goal = Def->Goals[Index];
				const int32 Had = Old->Counts.IsValidIndex(Index) ? Old->Counts[Index] : 0;
				if (!Goal.Found.IsEmpty() && Had < Goal.Need && Now.Counts.IsValidIndex(Index) && Now.Counts[Index] >= Goal.Need)
				{
					return Goal.Found;
				}
			}
		}
		return FString();
	}
}
