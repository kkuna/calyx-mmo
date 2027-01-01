#include "CalyxDebugProfile.h"
#include "CalyxCombatComponent.h"
#include "CalyxDebugRegistry.h"
#include "CalyxGear.h"
#include "CalyxJobs.h"
#include "CalyxProfileComponent.h"
#include "CalyxWeaponKind.h"

namespace CalyxDebugChanges
{
FString Source(FName Row)
{
	// The tab is left out: "character.level" is saved as "debug_menu.level".
	FString Tab, Rest;
	return FString(Action) + TEXT(".") + (Row.ToString().Split(TEXT("."), &Tab, &Rest) ? Rest : Row.ToString());
}

namespace
{
	const ECalyxWeapon Weapons[] = { ECalyxWeapon::Spear, ECalyxWeapon::Bow, ECalyxWeapon::Maul, ECalyxWeapon::Pulse, ECalyxWeapon::Mender };

	const TCHAR* NameOf(ECalItem Kind) { return CalyxGear::Info(Kind).Name; }

	bool Keep(FCalProgress& State, FCalProgress&& Next, FString& Error)
	{
		if (!CalyxGear::IsValid(Next))
		{
			Error = TEXT("That would leave your Seeker in a state the game cannot save.");
			return false;
		}
		State = MoveTemp(Next);
		return true;
	}

	bool AddCount(int32& Has, int32 Count, const TCHAR* Of, FString& Error, FString& Done)
	{
		if (Count < 1 || Has > MAX_int32 - Count)
		{
			Error = FString::Printf(TEXT("You cannot carry that much %s."), Of);
			return false;
		}
		Has += Count;
		Done = FString::Printf(TEXT("+%s %s, %s in all"), *FString::FormatAsNumber(Count), Of, *FString::FormatAsNumber(Has));
		return true;
	}
}

bool SetLevel(FCalProgress& State, int32 Level, FString& Error, FString& Done)
{
	if (Level < 1 || Level > CalyxGear::MaxLevel)
	{
		Error = FString::Printf(TEXT("Levels run from 1 to %d."), CalyxGear::MaxLevel);
		return false;
	}
	FCalProgress Next = State;
	CalyxExperience::SetLevel(Next, Level);
	int32 Off = 0;
	const auto TooHigh = [Level](const FCalItemRow& Row) { return CalyxGear::IsGear(Row.Kind) && CalyxGear::RequiredLevel(Row) > Level; };

	TArray<ECalItem> Loose;
	for (FCalItemRow& Row : Next.Items)
	{
		for (int32 I = Row.Coils.Num() - 1; I >= 0; --I)
		{
			if (CalyxGear::Info(Row.Coils[I]).Level <= Level) continue;
			Loose.Add(Row.Coils[I]);
			Row.Coils.RemoveAt(I);
			++Off;
		}
		if (Row.Equipped != ECalSlot::None && !CalyxGear::IsWeapon(Row.Kind) && TooHigh(Row))
		{
			Row.Equipped = ECalSlot::None;
			++Off;
		}
	}
	// Both hands always hold something. A weapon that is now too strong changes places with the best one of its kind they can lift.
	for (const ECalSlot Hand : { ECalSlot::Primary, ECalSlot::Secondary })
	{
		const int32 Held = Next.Items.IndexOfByPredicate([Hand](const FCalItemRow& Row) { return Row.Equipped == Hand; });
		if (Held == INDEX_NONE || !TooHigh(Next.Items[Held])) continue;
		const ECalItem Kind = Next.Items[Held].Kind;
		int32 Best = INDEX_NONE;
		for (int32 I = 0; I < Next.Items.Num(); ++I)
		{
			const FCalItemRow& Row = Next.Items[I];
			if (Row.Kind == Kind && Row.Equipped == ECalSlot::None && !TooHigh(Row)
				&& (Best == INDEX_NONE || CalyxGear::WeaponPower(Row) > CalyxGear::WeaponPower(Next.Items[Best]))) Best = I;
		}
		if (Best == INDEX_NONE)
		{
			FCalItemRow& Plain = Next.Items.AddDefaulted_GetRef();
			Plain.Id = FGuid::NewGuid();
			Plain.Kind = Kind;
			Best = Next.Items.Num() - 1;
		}
		Next.Items[Held].Equipped = ECalSlot::None;
		Next.Items[Best].Equipped = Hand;
		++Off;
	}
	for (const ECalItem Coil : Loose)
	{
		FCalItemRow& Row = Next.Items.AddDefaulted_GetRef();
		Row.Id = FGuid::NewGuid();
		Row.Kind = Coil;
	}
	if (CalyxGear::BagCount(Next) > CalyxGear::BagSize)
	{
		Error = FString::Printf(TEXT("Your gear is too good for level %d and there is no room in your bag to take it off. Make space first."), Level);
		return false;
	}
	if (!Keep(State, MoveTemp(Next), Error)) return false;
	Done = FString::Printf(TEXT("You are level %d%s"), Level, Off > 0 ? *FString::Printf(TEXT(". %d pieces that need more went to your bag"), Off) : TEXT(""));
	return true;
}

FCalGain Experience(FName Row, int32 Amount, int32 Level)
{
	FCalGain Gain;
	Gain.Source = Source(Row);
	Gain.Amount = Amount;
	Gain.Level = Level;
	Gain.What = TEXT("Debug menu");
	return Gain;
}

bool AddShards(FCalProgress& State, int32 Count, FString& Error, FString& Done) { return AddCount(State.Shards, Count, TEXT("shards"), Error, Done); }
bool AddSalvage(FCalProgress& State, int32 Count, FString& Error, FString& Done) { return AddCount(State.Salvage, Count, TEXT("salvage"), Error, Done); }

bool AddSunleaf(FCalProgress& State, int32 Count, FString& Error, FString& Done)
{
	const int32 Room = CalyxGear::MaxSunleaf - CalyxGear::ItemCount(State, ECalItem::Sunleaf);
	if (Count < 1 || Room < 1)
	{
		Error = FString::Printf(TEXT("You can only carry %d Sunleaf."), CalyxGear::MaxSunleaf);
		return false;
	}
	Count = FMath::Min(Count, Room);
	if (!CalyxGear::AddItem(State, ECalItem::Sunleaf, Count, Error)) return false;
	Done = FString::Printf(TEXT("+%d Sunleaf, %d in all"), Count, CalyxGear::ItemCount(State, ECalItem::Sunleaf));
	return true;
}

bool GiveGear(FCalProgress& State, ECalItem Kind, int32 ItemLevel, ECalRarity Quality, FRandomStream& Dice, FString& Error, FString& Done)
{
	if (!Gear().Contains(Kind) || ItemLevel < 1 || ItemLevel > CalyxGear::MaxItemLevel || Quality >= ECalRarity::Count)
	{
		Error = TEXT("There is no such piece of gear.");
		return false;
	}
	if (CalyxGear::BagCount(State) >= CalyxGear::BagSize)
	{
		Error = TEXT("Your bag is full. Make space first.");
		return false;
	}
	FCalProgress Next = State;
	FCalItemRow& Row = Next.Items.Add_GetRef(CalyxGear::Roll(Kind, ItemLevel, Quality, Dice));
	Row.Id = FGuid::NewGuid();
	const FString Title = CalyxGear::Title(Row);
	const int32 Needs = CalyxGear::RequiredLevel(Row);
	if (!Keep(State, MoveTemp(Next), Error)) return false;
	Done = FString::Printf(TEXT("%s, item level %d, is in your bag%s"), *Title, ItemLevel,
		Needs > CalyxGear::Level(State.XP) ? *FString::Printf(TEXT(". It needs level %d"), Needs) : TEXT(""));
	return true;
}

bool GiveWeapons(FCalProgress& State, FString& Error, FString& Done)
{
	FCalProgress Next = State;
	TArray<FString> New;
	for (const ECalyxWeapon Weapon : Weapons)
	{
		const ECalItem Kind = CalyxGear::WeaponKind(Weapon);
		if (CalyxGear::Owns(Next, Kind)) continue;
		if (!CalyxGear::AddItem(Next, Kind, 1, Error)) return false;
		New.Add(NameOf(Kind));
	}
	if (New.IsEmpty())
	{
		Error = TEXT("You own one of each weapon already.");
		return false;
	}
	if (!Keep(State, MoveTemp(Next), Error)) return false;
	Done = TEXT("In your bag: ") + FString::Join(New, TEXT(", "));
	return true;
}

const FCalJobRun* CurrentJob(const FCalProgress& State)
{
	const auto Open = [](const FCalJobRun* Run) { return Run && (Run->State == ECalJobState::Active || Run->State == ECalJobState::Ready) && CalyxJobs::Find(Run->Id); };
	if (const FCalJobRun* Pinned = CalyxJobs::Run(State.Journal, State.Journal.Pinned); Open(Pinned)) return Pinned;
	return State.Journal.Jobs.FindByPredicate([&Open](const FCalJobRun& Run) { return Open(&Run); });
}

bool FinishStep(FCalProgress& State, FString& Error, FString& Done)
{
	const FCalJobRun* Run = CurrentJob(State);
	if (!Run)
	{
		Error = TEXT("You are not on a job. Accept one first.");
		return false;
	}
	const FCalJobDef& Def = *CalyxJobs::Find(Run->Id);
	for (int32 I = 0; I < Def.Goals.Num(); ++I)
	{
		const FCalJobGoal& Goal = Def.Goals[I];
		const int32 Has = Run->Counts.IsValidIndex(I) ? Run->Counts[I] : 0;
		if (Has >= Goal.Need) continue;
		// Exactly the credit the real event would have given, so another job that wanted the same thing gets it too.
		if (!CalyxJobs::Advance(State, Goal.Event, Goal.Target, Goal.Need - Has))
		{
			Error = TEXT("That step cannot be finished from here.");
			return false;
		}
		Done = FString::Printf(TEXT("%s: %s"), *Def.Title, *Goal.Label);
		return true;
	}
	Error = FString::Printf(TEXT("%s has no steps left. Turn it in where you got it."), *Def.Title);
	return false;
}

bool ResetJob(FCalProgress& State, FString& Error, FString& Done)
{
	const FCalJobRun* Run = CurrentJob(State);
	if (!Run)
	{
		Error = TEXT("You are not on a job.");
		return false;
	}
	const int32 Id = Run->Id;
	FCalProgress Next = State;
	FCalJobRun& Row = *Next.Journal.Jobs.FindByPredicate([Id](const FCalJobRun& It) { return It.Id == Id; });
	for (int32& Count : Row.Counts) Count = 0;
	Row.State = ECalJobState::Active;
	if (Next == State)
	{
		Error = TEXT("That job is at its first step already.");
		return false;
	}
	if (!Keep(State, MoveTemp(Next), Error)) return false;
	Done = CalyxJobs::Find(Id)->Title + TEXT(" starts again from its first step");
	return true;
}

const TArray<ECalItem>& Gear()
{
	static const TArray<ECalItem> All = []()
	{
		TArray<ECalItem> Found;
		for (int32 I = 1; I < int32(ECalItem::Count); ++I)
			if (CalyxGear::IsGear(ECalItem(I))) Found.Add(ECalItem(I));
		return Found;
	}();
	return All;
}
}

// ---------------------------------------------------------------- saving

void FCalyxDebugAccess::Commit(UCalyxProfileComponent& Profile, const TCHAR* Action, FName Row, FWork Work, FAnswer Done)
{
	// The menu has checked already. This is the door to the save, so it asks again.
	if (CalyxDebug::Access() == CalyxDebug::EAccess::Off) return Done(false, TEXT("Debug is not on."));
	FString Error;
	if (!Profile.Enabled()) return Done(false, TEXT("You are playing as a guest. This needs a saved Seeker."));
	if (!Profile.ValidateServerRpc(Error)) return Done(false, Error);
	if (!Profile.Playing()) return Done(false, TEXT("Enter the world first."));
	// A save of job credit may be running. It takes one change in line, and that one is checked from the start again.
	if (Profile.bSavingCredit && !Profile.Held)
	{
		Profile.HoldForCredit([Weak = TWeakObjectPtr<UCalyxProfileComponent>(&Profile), Action, Row, Work, Done]()
		{
			if (UCalyxProfileComponent* Self = Weak.Get()) Commit(*Self, Action, Row, Work, Done);
		});
		return;
	}
	if (Profile.Busy()) return Done(false, TEXT("Your last change is still being saved. Try again."));

	FCalProgress Candidate = Profile.State;
	const int32 Credits = Profile.JobCredit.Num();
	Profile.AddWaitingCredit(Candidate);
	FString Text;
	if (!Work(Candidate, Error, Text) || !CalyxGear::IsValid(Candidate)) return Done(false, Error.IsEmpty() ? FString(TEXT("That did not work.")) : Error);
	const FString Receipt = UCalyxProfileComponent::SmithReceipt(Action, Row.ToString(), Profile.State.Revision);
	Profile.CommitCandidate(Candidate, Action, Receipt, [Done, Text, Weak = TWeakObjectPtr<UCalyxProfileComponent>(&Profile)](bool bSaved)
	{
		const UCalyxProfileComponent* Self = Weak.Get();
		Done(bSaved, bSaved ? Text : Self && !Self->Notice().IsEmpty() ? Self->Notice() : FString(TEXT("The change was not saved.")));
	}, Credits, CalyxDebugChanges::Source(Row));
}

void FCalyxDebugAccess::Change(UCalyxProfileComponent& Profile, FName Row, FWork Work, FAnswer Done)
{
	Commit(Profile, CalyxDebugChanges::Action, Row, MoveTemp(Work), MoveTemp(Done));
}

void FCalyxDebugAccess::Gain(UCalyxProfileComponent& Profile, FName Row, int32 Amount, FAnswer Done)
{
	if (CalyxDebug::Access() == CalyxDebug::EAccess::Off) return Done(false, TEXT("Debug is not on."));
	if (!Profile.Enabled()) return Done(false, TEXT("You are playing as a guest. This needs a saved Seeker."));
	if (!Profile.Playing()) return Done(false, TEXT("Enter the world first."));
	if (Profile.State.XP >= CalyxGear::LevelXP(CalyxGear::MaxLevel)) return Done(false, TEXT("You are at the highest level already."));
	// Paid like a kill: it waits its turn behind a running save, and the store adds it and writes the audit row.
	Profile.ServerGain(CalyxDebugChanges::Experience(Row, Amount, CalyxGear::Level(Profile.State.XP)));
	Done(true, FString::Printf(TEXT("+%s experience"), *FString::FormatAsNumber(Amount)));
}

void FCalyxDebugAccess::ResetTown(UCalyxProfileComponent& Profile, FName Row, FAnswer Done)
{
	Commit(Profile, CalyxDebugChanges::TownReset, Row, [](FCalProgress&, FString&, FString& Text)
	{
		Text = TEXT("The town's project starts again. The lanterns go dark the next time you start the game");
		return true;
	}, [Weak = TWeakObjectPtr<UCalyxProfileComponent>(&Profile), Done](bool bSaved, const FString& Text)
	{
		UCalyxProfileWorldSubsystem* World = bSaved && Weak.IsValid() ? Weak->GetProfileSubsystem() : nullptr;
		if (World)
		{
			// PublishTown only ever believes a larger tally. This is the one time a smaller one is the newer.
			World->Town = FCalTown();
			World->Town.bKnown = true;
			for (const TWeakObjectPtr<UCalyxProfileComponent>& It : World->RegisteredComponents)
				if (It.IsValid()) It->SetTown(World->Town);
		}
		Done(bSaved, Text);
	});
}

void FCalyxDebugAccess::Refill(UCalyxCombatComponent& Combat, bool bStamina, bool bCooldowns)
{
	if (!Combat.HasOwnerAuthority()) return;
	FCalyxCombatSim& Sim = Combat.Sim;
	const double Now = Combat.GetClockTime();
	bool bChanged = false;
	// Left alone above nine tenths, so that sprinting does not send a new number every frame.
	if (bStamina && Combat.Stamina01() < .9f)
	{
		Sim.StaminaState.Value = CalyxCombatConstants::MaxStamina;
		Sim.StaminaState.Timestamp = Now;
		Sim.StaminaState.bExhausted = false;
		bChanged = true;
	}
	if (bCooldowns && (Sim.Cooldowns.SharedEndTime > Now || Sim.Cooldowns.EndTimes.ContainsByPredicate([Now](double End) { return End > Now; })))
	{
		Sim.Cooldowns.Reset();
		bChanged = true;
	}
	if (!bChanged) return;
	Combat.PushReplicatedFromSim();
	if (AActor* Owner = Combat.GetOwner()) Owner->ForceNetUpdate();
}
