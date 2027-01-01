#include "CalyxJobPanel.h"

#include "BellowBull.h"
#include "BellowBullRules.h"
#include "CalyxActionMap.h"
#include "CalyxCharacter.h"
#include "CalyxCraft.h"
#include "CalyxDesktop.h"
#include "CalyxGear.h"
#include "CalyxJobs.h"
#include "CalyxJobWorld.h"
#include "CalyxMachineLevels.h"
#include "CalyxPassage.h"
#include "CalyxProfileComponent.h"
#include "CalyxRescue.h"
#include "CalyxTown.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
#include "LodgeBoard.h"
#include "ReachMachine.h"
#include "ScrapHound.h"
#include "SignalPost.h"
#include "SunreachGather.h"
#include "WestReach.h"
#include "Engine/World.h"
#include "EngineUtils.h"

namespace CalyxJobUI
{
	// The Foundry is far outside the Reach. Nothing beyond this can be walked to.
	constexpr double SameGround = 35000.0;
	constexpr uint32 RelayBit = 1u;

	static bool Unfinished(const FCalJournal& Journal, ECalJobSite Hint, FName Target)
	{
		for (const FCalJobDef& Job : CalyxJobs::All())
		{
			const FCalJobRun* Run = CalyxJobs::Run(Journal, Job.Id);
			if (!Run || Run->State != ECalJobState::Active) continue;
			for (int32 I = 0; I < Job.Goals.Num(); ++I)
				if ((Job.Goals[I].Hint == Hint || Job.Goals[I].Target == Target) && Count(Journal, Job, I) < Job.Goals[I].Need) return true;
		}
		return false;
	}

	static bool HasUse(const FCalJournal& Journal, ECalJobSite Site)
	{
		switch (Site)
		{
		case ECalJobSite::Mechanic:
		case ECalJobSite::Lodge:
		case ECalJobSite::TownBoard: return true;
		case ECalJobSite::Cart:  return Unfinished(Journal, Site, FName(TEXT("cart")));
		case ECalJobSite::Relay: return !KnowsRelay(Journal) || Unfinished(Journal, Site, FName(TEXT("ford")));
		case ECalJobSite::LostCart:  return Unfinished(Journal, Site, FName(TEXT("lost_cart")));
		case ECalJobSite::WestDepot: return Unfinished(Journal, Site, FName(TEXT("west_depot")));
		default: return false;
		}
	}

	template <typename T, typename FWanted>
	static bool Nearest(const ACalyxCharacter& Seeker, FVector& OutPlace, FWanted Wanted)
	{
		double Best = FMath::Square(SameGround);
		bool bFound = false;
		for (TActorIterator<T> It(Seeker.GetWorld()); It; ++It)
		{
			if (!IsValid(*It) || It->IsHidden() || !Wanted(**It)) continue;
			const double Away = FVector::DistSquared2D(Seeker.GetActorLocation(), It->GetActorLocation());
			if (Away < Best) { Best = Away; OutPlace = It->GetActorLocation(); bFound = true; }
		}
		return bFound;
	}

	/** Where to go for a machine: the player's own wreck first when salvage is wanted, then one that still has what the goal needs. */
	template <typename T, typename FWanted>
	static bool FindPrey(const ACalyxCharacter& Seeker, ECalJobEvent Event, FVector& OutPlace, FWanted Wanted)
	{
		if (Event == ECalJobEvent::Collect && Seeker.Hunt && Nearest<T>(Seeker, OutPlace, [&](const T& It)
		{
			return Wanted(It) && Seeker.Hunt->HasUnclaimedSalvage(&It);
		})) return true;
		const int32 Mine = CalyxMachines::SeekerLevel(&Seeker);
		return Nearest<T>(Seeker, OutPlace, [&Wanted, Mine](const T& It) { return !It.IsDead() && ShouldPointAt(It.Level(), Mine) && Wanted(It); });
	}

	bool ShouldPointAt(const int32 MachineLevel, const int32 SeekerLevel) { return MachineLevel <= 0 || SeekerLevel <= 0 || MachineLevel <= SeekerLevel + 1; }

	bool KnowsRelay(const FCalJournal& Journal) { return (Journal.Discovered & RelayBit) != 0; }

	ECalJobShelf Shelf(const FCalProgress& Player, const FCalJobDef& Job)
	{
		const FCalJobRun* Run = CalyxJobs::Run(Player.Journal, Job.Id);
		if (Run && Run->State == ECalJobState::Ready) return ECalJobShelf::Ready;
		if (Run && Run->State == ECalJobState::Active) return ECalJobShelf::Active;
		const bool bDone = Run && (Run->Completions > 0 || Run->State == ECalJobState::Completed);
		if (bDone && !Job.bRepeatable) return ECalJobShelf::Done;
		if (CalyxJobs::Available(Player, Job.Id)) return ECalJobShelf::Offered;
		return bDone ? ECalJobShelf::Done : ECalJobShelf::Hidden;
	}

	int32 Count(const FCalJournal& Journal, const FCalJobDef& Job, int32 Goal)
	{
		if (!Job.Goals.IsValidIndex(Goal)) return 0;
		const FCalJobRun* Run = CalyxJobs::Run(Journal, Job.Id);
		if (!Run) return 0;
		if (Run->State == ECalJobState::Ready) return Job.Goals[Goal].Need;
		return Run->Counts.IsValidIndex(Goal) ? FMath::Clamp(Run->Counts[Goal], 0, Job.Goals[Goal].Need) : 0;
	}

	TCHAR MarkFor(const FCalProgress& Player, ECalJobSite Giver)
	{
		TCHAR Mark = 0;
		for (const FCalJobDef& Job : CalyxJobs::All())
		{
			if (Job.Giver != Giver) continue;
			const ECalJobShelf Where = Shelf(Player, Job);
			if (Where == ECalJobShelf::Ready) return TEXT('?');
			if (Where == ECalJobShelf::Offered) Mark = TEXT('!');
		}
		return Mark;
	}

	const TCHAR* SiteName(ECalJobSite Site)
	{
		switch (Site)
		{
		case ECalJobSite::Mechanic: return TEXT("Nell");
		case ECalJobSite::Lodge:    return TEXT("Lodge board");
		case ECalJobSite::Cart:     return TEXT("Salvage cart");
		case ECalJobSite::Relay:    return TEXT("Ford relay");
		case ECalJobSite::Camp:     return TEXT("Sunreach Camp");
		case ECalJobSite::LostCart: return TEXT("Overturned cart");
		case ECalJobSite::WestDepot: return TEXT("West Depot");
		case ECalJobSite::TownBoard: return TEXT("Town board");
		default:                    return TEXT("");
		}
	}

	FVector Above(ECalJobSite Site, const UWorld* World)
	{
		switch (Site)
		{
		case ECalJobSite::Lodge: return LodgeBoardSign();
		case ECalJobSite::TownBoard: return TownBoardSign();
		case ECalJobSite::Relay: return ReachSignalMarker();
		case ECalJobSite::Cart:  return CalyxJobWorld::At(Site, World) + FVector(0, 0, 235);
		default:                 return CalyxJobWorld::At(Site, World) + FVector(0, 0, 220);
		}
	}

	bool PlaceOf(const ACalyxCharacter& Seeker, const FCalJobGoal& Goal, FVector& OutPlace)
	{
		const UWorld* World = Seeker.GetWorld();
		if (!World) return false;
		bool bFound = false;
		if (Goal.Event == ECalJobEvent::Kill || Goal.Event == ECalJobEvent::BreakPart || Goal.Event == ECalJobEvent::Collect)
		{
			const FString Prey = Goal.Target.ToString();
			if (Prey.StartsWith(TEXT("hound")))
				bFound = FindPrey<AScrapHound>(Seeker, Goal.Event, OutPlace, [](const AScrapHound&) { return true; });
			else if (Prey.StartsWith(TEXT("fanear")) || Prey.StartsWith(TEXT("sower")))
			{
				const ECalMachine Kind = Prey.StartsWith(TEXT("sower")) ? ECalMachine::Sower : ECalMachine::Fanear;
				// A Fanear that has lost both fans has nothing left to break.
				const bool bNeedsFan = Goal.Event == ECalJobEvent::BreakPart && Kind == ECalMachine::Fanear;
				bFound = FindPrey<AReachMachine>(Seeker, Goal.Event, OutPlace, [Kind, bNeedsFan](const AReachMachine& It)
				{
					return It.Kind() == Kind && (!bNeedsFan || !It.IsPartBroken(0) || !It.IsPartBroken(1));
				});
			}
			else if (Prey.StartsWith(TEXT("bull")))
			{
				bFound = FindPrey<ABellowBull>(Seeker, Goal.Event, OutPlace, [](const ABellowBull&) { return true; });
				// The passage leads to the Bull only from the Reach. Inside, a fallen Bull leaves nowhere to point.
				if (!bFound && !CalyxRescue::IsInFoundry(Seeker.GetActorLocation()) && ShouldPointAt(BellowBullRules::BossLevel, CalyxMachines::SeekerLevel(&Seeker)))
				{
					OutPlace = CalyxPassage::ReachOutboundMarkerLocation();
					bFound = true;
				}
			}
		}
		else if (Goal.Event == ECalJobEvent::ReachZone && Goal.Target == FName(TEXT("foundry")))
		{
			OutPlace = CalyxPassage::ReachOutboundMarkerLocation();
			bFound = true;
		}
		if (!bFound && Goal.Hint != ECalJobSite::None)
		{
			OutPlace = Above(Goal.Hint, World);
			bFound = true;
		}
		return bFound && FVector::DistSquared2D(OutPlace, Seeker.GetActorLocation()) < FMath::Square(SameGround);
	}

	/** A rescue, a passage or the player's own wreck. F already did these, so they come first, in the order the server tries them. */
	static bool HuntWantsKey(const ACalyxCharacter& Seeker)
	{
		const UHuntPlayerComponent* Hunt = Seeker.Hunt;
		if (Hunt->IsRescuing() || Hunt->FindRevivePromptTarget() || Hunt->CanEnterFoundry() || Hunt->CanLeaveFoundry()) return true;
		FVector Ignored;
		auto IsMine = [Hunt](const auto& Wreck) { return Hunt->CanSalvage(&Wreck); };
		return Nearest<AScrapHound>(Seeker, Ignored, IsMine) || Nearest<AReachMachine>(Seeker, Ignored, IsMine) || Nearest<ABellowBull>(Seeker, Ignored, IsMine);
	}

	ECalJobSite Context(const ACalyxCharacter& Seeker)
	{
		const UHuntPlayerComponent* Hunt = Seeker.Hunt;
		const UCalyxProfileComponent* Profile = Seeker.Profile;
		if (!Hunt || !Profile || !Profile->Playing() || !Seeker.CanAct()) return ECalJobSite::None;

		const ECalJobSite Near = CalyxJobWorld::Nearby(Seeker);
		if (Near == ECalJobSite::None) return Near;

		if (HuntWantsKey(Seeker)) return ECalJobSite::None;

		const FCalJournal& Journal = Profile->Progress().Journal;
		if (HasUse(Journal, Near)) return Near;
		// A cart with nothing to check must not stand in the way of the person beside it.
		for (const ECalJobSite Other : { ECalJobSite::Mechanic, ECalJobSite::Lodge, ECalJobSite::TownBoard, ECalJobSite::Relay, ECalJobSite::Cart })
			if (Other != Near && HasUse(Journal, Other) && CalyxJobWorld::CanUse(Seeker, Other)) return Other;
		return ECalJobSite::None;
	}

	const FCalGatherSpot* GatherSpot(const ACalyxCharacter& Seeker)
	{
		if (!Seeker.Hunt || !Seeker.Profile || !Seeker.Profile->Playing() || !Seeker.CanAct()) return nullptr;
		const FCalGatherSpot* Spot = SunreachGather::Nearby(Seeker);
		return Spot && !HuntWantsKey(Seeker) && Context(Seeker) == ECalJobSite::None ? Spot : nullptr;
	}

	FCalJobLead LeadFor(const ACalyxCharacter& Seeker, const FCalJobDef& Job)
	{
		FCalJobLead Out;
		const UCalyxProfileComponent* Profile = Seeker.Profile;
		if (!Profile) return Out;
		const FCalProgress& Player = Profile->Progress();
		Out.Job = &Job;
		Out.Shelf = Shelf(Player, Job);
		if (Out.Shelf == ECalJobShelf::Active)
		{
			double Best = TNumericLimits<double>::Max();
			for (int32 I = 0; I < Job.Goals.Num(); ++I)
			{
				if (Count(Player.Journal, Job, I) >= Job.Goals[I].Need) continue;
				FVector Place;
				if (!PlaceOf(Seeker, Job.Goals[I], Place))
				{
					if (Out.Goal == INDEX_NONE) Out.Goal = I;
					continue;
				}
				// Lean towards the written order, so the marker does not flicker between two places equally far away.
				const double Away = FVector::Dist2D(Place, Seeker.GetActorLocation()) + I * 600.0;
				if (Away < Best)
				{
					Best = Away;
					Out.Goal = I;
					Out.Site = Job.Goals[I].Hint;
					Out.Place = Place;
					Out.bHasPlace = true;
				}
			}
		}
		else if (Out.Shelf == ECalJobShelf::Ready || Out.Shelf == ECalJobShelf::Offered)
		{
			Out.Site = Job.Giver;
			Out.Place = Above(Job.Giver, Seeker.GetWorld());
			Out.bHasPlace = FVector::DistSquared2D(Out.Place, Seeker.GetActorLocation()) < FMath::Square(SameGround);
		}
		return Out;
	}

	FCalJobLead Lead(const ACalyxCharacter& Seeker)
	{
		const UCalyxProfileComponent* Profile = Seeker.Profile;
		if (!Profile || !Profile->Playing()) return {};
		const FCalProgress& Player = Profile->Progress();
		if (const FCalJobDef* Pinned = CalyxJobs::Find(Player.Journal.Pinned))
		{
			const ECalJobShelf Where = Shelf(Player, *Pinned);
			if (Where == ECalJobShelf::Active || Where == ECalJobShelf::Ready) return LeadFor(Seeker, *Pinned);
		}
		// Nothing pinned. If there are jobs under way, the player chose that. Otherwise point to the first job they have never done.
		const FCalJobDef* First = nullptr;
		for (const FCalJobDef& Job : CalyxJobs::All())
		{
			const ECalJobShelf Where = Shelf(Player, Job);
			if (Where == ECalJobShelf::Active || Where == ECalJobShelf::Ready) return {};
			const FCalJobRun* Run = CalyxJobs::Run(Player.Journal, Job.Id);
			if (!First && Where == ECalJobShelf::Offered && (!Run || Run->Completions == 0)) First = &Job;
		}
		return First ? LeadFor(Seeker, *First) : FCalJobLead();
	}
}

namespace
{
	double JobClock(const ACalyxController& PC) { return PC.GetWorld() ? PC.GetWorld()->GetRealTimeSeconds() : 0.0; }

	ACalyxCharacter* JobSeeker(const ACalyxController& PC)
	{
		ACalyxCharacter* C = Cast<ACalyxCharacter>(PC.GetPawn());
		return C && C->Profile && C->Profile->Playing() && C->CanAct() ? C : nullptr;
	}

	ECalJobView ViewOf(ECalBind Bind)
	{
		return Bind == ECalBind::Map ? ECalJobView::Map : Bind == ECalBind::Workshop ? ECalJobView::Workshop : ECalJobView::Journal;
	}

	bool JobChord(const ACalyxController& PC)
	{
		return PC.IsInputKeyDown(EKeys::LeftAlt) || PC.IsInputKeyDown(EKeys::RightAlt)
			|| PC.IsInputKeyDown(EKeys::LeftControl) || PC.IsInputKeyDown(EKeys::RightControl);
	}
}

// ------------------------------------------------------------------ opening and closing

void FCalyxJobPanel::Hold(const ACalyxController& PC, ECalBind Bind)
{
	Held = PC.Desktop ? PC.Desktop->Prefs.Key(Bind) : CalyxActions::DefaultKey(Bind);
	HeldAt = JobClock(PC);
	HeldFrame = GFrameCounter;
}

void FCalyxJobPanel::WatchHeldKey(const ACalyxController& PC)
{
	if (!Held.IsValid()) return;
	// Opening and closing flush the keys, which reports a release that did not happen. Skip it.
	const bool bLetGo = GFrameCounter > HeldFrame + 2 && PC.WasInputKeyJustReleased(Held);
	if (PC.IsInputKeyDown(Held)) HeldAt = JobClock(PC);
	if (bLetGo || JobClock(PC) - HeldAt > 0.6) Held = FKey();
}

bool FCalyxJobPanel::Tapped(const ACalyxController& PC, ECalBind Bind) const
{
	if (!PC.ActionPressed(Bind)) return false;
	return !Held.IsValid() || Held != (PC.Desktop ? PC.Desktop->Prefs.Key(Bind) : CalyxActions::DefaultKey(Bind));
}

void FCalyxJobPanel::Open(ACalyxController& PC, ECalJobView Want, ECalJobSite At)
{
	const bool bWasOpen = IsOpen();
	// An answer about a job means nothing in the Workshop, and the other way round.
	if (bWasOpen && (View == ECalJobView::Workshop) != (Want == ECalJobView::Workshop)) Last = FRequest();
	View = Want;
	Site = At;
	bAsking = false;
	Focus = 0;
	BeginHits();
	RightPress.Reset();
	HoverAct = PressAct = ECalJobAct::None;
	OpenedAt = JobClock(PC);
	if (bWasOpen) return;
	Last = FRequest();
	Chosen = 0;
	RecipesRevision = INDEX_NONE; // perhaps another character since last time
	bCursorWasFree = PC.IsCursorFree();
	// This also lets go of the trigger, the guard and every held key.
	if (bCursorWasFree) PC.FlushPressedKeys();
	else PC.SetCursorFree(true);
}

void FCalyxJobPanel::Close(ACalyxController& PC)
{
	if (!IsOpen()) return;
	View = ECalJobView::Closed;
	Site = ECalJobSite::None;
	bAsking = false;
	Hits.Reset();
	HoverAct = PressAct = ECalJobAct::None;
	if (PC.IsCursorFree() != bCursorWasFree) PC.SetCursorFree(bCursorWasFree);
	else PC.FlushPressedKeys();
}

void FCalyxJobPanel::Sync(ACalyxController& PC)
{
	WatchHeldKey(PC);
	if (IsOpen() && !JobSeeker(PC)) Close(PC);
	// Being down keeps the pin. Leaving the character does not.
	const ACalyxCharacter* C = Cast<ACalyxCharacter>(PC.GetPawn());
	if (!C || !C->Profile || !C->Profile->Playing()) OwnPin.Reset();
}

bool FCalyxJobPanel::TryOpen(ACalyxController& PC)
{
	const ACalyxCharacter* C = JobSeeker(PC);
	if (IsOpen() || !C || JobChord(PC)) return false;
	const ECalBind Bind = Tapped(PC, ECalBind::Map) ? ECalBind::Map : Tapped(PC, ECalBind::Workshop) ? ECalBind::Workshop : ECalBind::Journal;
	if (Bind == ECalBind::Journal && !Tapped(PC, Bind)) return false;
	Open(PC, ViewOf(Bind));
	if (Bind == ECalBind::Journal) Chosen = C->Profile->Progress().Journal.Pinned;
	Hold(PC, Bind);
	Rebuild(*C);
	return true;
}

bool FCalyxJobPanel::Interact(ACalyxController& PC)
{
	const ACalyxCharacter* C = JobSeeker(PC);
	if (!C) return false;
	const ECalJobSite Near = CalyxJobUI::Context(*C);
	if (Near == ECalJobSite::None) return Gather(PC, *C);
	if (!Tapped(PC, ECalBind::Interact)) return true;
	if (Near == ECalJobSite::Mechanic || Near == ECalJobSite::Lodge || Near == ECalJobSite::TownBoard)
	{
		Open(PC, Near == ECalJobSite::TownBoard ? ECalJobView::Town : ECalJobView::Giver, Near);
		Hold(PC, ECalBind::Interact);
		Rebuild(*C);
		return true;
	}
	if (JobClock(PC) - UsedAt > 0.5)
	{
		UsedAt = JobClock(PC);
		C->Profile->ServerJob(ECalJobVerb::Use, Near, 0, 0);
	}
	return true;
}

/** True if a plant or pile is what F is for here, even when it has nothing to give yet. */
bool FCalyxJobPanel::Gather(ACalyxController& PC, const ACalyxCharacter& Seeker)
{
	const FCalGatherSpot* Spot = CalyxJobUI::GatherSpot(Seeker);
	if (!Spot) return false;
	if (!Tapped(PC, ECalBind::Interact) || JobClock(PC) - UsedAt <= 0.5) return true;
	if (Seeker.Profile->Busy() || Seeker.Profile->GatherSecondsLeft(Spot->Id) > 0.f) return true;
	UsedAt = JobClock(PC);
	Seeker.Profile->ServerGather(Spot->Id, Seeker.Profile->Progress().Revision);
	return true;
}

// ------------------------------------------------------------------ what there is to choose from

int32 FCalyxJobPanel::TownProject(const FCalTown& Town)
{
	int32 Last = 0;
	for (const FCalTownProject& It : CalyxTown::Projects())
	{
		Last = It.Id;
		if (!CalyxTown::IsDone(Town, It.Id)) break;
	}
	return Last;
}

void FCalyxJobPanel::CheckRecipes(const FCalProgress& Player, const FCalTown& Town)
{
	int32 Built = 0;
	for (const FCalTownWorks& It : Town.Works) Built += It.bDone;
	if (RecipesRevision == Player.Revision && RecipesBuilt == Built && Recipes.Num() > 0) return;
	RecipesRevision = Player.Revision;
	RecipesBuilt = Built;
	Recipes.Reset();
	for (const FCalRecipe& It : CalyxCraft::Recipes())
	{
		FCalRecipeState& Out = Recipes.AddDefaulted_GetRef();
		Out.Id = It.Id;
		Out.bStacks = CalyxGear::StackLimit(It.Product) > 1;
		Out.Owned = Out.bStacks ? CalyxGear::ItemCount(Player, It.Product) : int32(CalyxGear::Owns(Player, It.Product));
		Out.bCanMake = CalyxCraft::CanMake(Player, It.Id, Out.Why, Town);
	}
	Pieces.Reset();
	for (int32 Slot = int32(ECalSlot::Primary); Slot <= int32(ECalSlot::Back); ++Slot)
		if (const FCalItemRow* Row = CalyxGear::Worn(Player, ECalSlot(Slot))) Pieces.Add(Row->Id);
	if (!Pieces.Contains(Piece)) Piece = Pieces.Num() ? Pieces[0] : FGuid();
	if (const FCalItemRow* Row = CalyxGear::Find(Player, Piece))
	{
		FCalRecipeState& Out = Recipes.AddDefaulted_GetRef();
		Out.Id = TemperId;
		Out.bStacks = true; // never finished
		Out.Owned = CalyxGear::ItemLevel(*Row); // goes up when a temper is saved
		FCalProgress Test = Player;
		Out.bCanMake = CalyxGear::Temper(Test, Piece, Out.Why);
	}
	for (int32 Index = 0; Index < CalyxCommission::Orders().Num(); ++Index)
	{
		const FCalCommission& It = CalyxCommission::Orders()[Index];
		FCalRecipeState& Out = Recipes.AddDefaulted_GetRef();
		Out.Id = FirstOrderId + Index;
		Out.bStacks = true; // never finished
		Out.Owned = -CalyxCommission::Count(Player, It.Part); // goes up when the parts are spent
		Out.bCanMake = CalyxCommission::CanMake(Player, It.Id, Wanted, Out.Why);
	}
	Shelf = CalyxGear::Shelf(Player);
	for (int32 Index = 0; Index < Shelf.Num(); ++Index)
	{
		const CalyxGear::FShelfItem& It = Shelf[Index];
		FCalRecipeState& Out = Recipes.AddDefaulted_GetRef();
		Out.Id = FirstShelfId + Index;
		Out.Owned = It.bSold ? 1 : 0;
		if (It.bSold) Out.Why = TEXT("You already bought that one.");
		else if (Player.Shards < It.Price.Shards) Out.Why = FString::Printf(TEXT("Needs %d shards. You have %d."), It.Price.Shards, Player.Shards);
		else if (CalyxGear::BagCount(Player) >= CalyxGear::BagSize) Out.Why = TEXT("Your bag is full. Make space first.");
		Out.bCanMake = Out.Why.IsEmpty();
	}
}

void FCalyxJobPanel::Rebuild(const ACalyxCharacter& Seeker)
{
	const FCalProgress& Player = Seeker.Profile->Progress();
	RowIds.Reset();
	Actions.Reset();
	auto Offer = [this](ECalJobAct Act, const TCHAR* Label, int32 Id = 0, bool bEnabled = true) { Actions.Add({ Act, Label, Id, bEnabled }); };

	if (View == ECalJobView::Workshop)
	{
		CheckRecipes(Player, Seeker.Profile->Town());
		for (const FCalRecipeState& It : Recipes) RowIds.Add(It.Id);
		if (!RowIds.Contains(Recipe))
		{
			// Start on something that can be made right now.
			const FCalRecipeState* Ready = Recipes.FindByPredicate([](const FCalRecipeState& It) { return It.bCanMake; });
			Recipe = Ready ? Ready->Id : RowIds.Num() ? RowIds[0] : 0;
		}
		const FCalRecipe* Want = CalyxCraft::Find(Recipe);
		const FCalRecipeState* Now = StateOf(Recipe);
		if (Want && Now)
			Actions.Add({ ECalJobAct::Craft, FString::Printf(TEXT("%s %s"), CalyxCraft::IsBrew(*Want) ? TEXT("Brew") : TEXT("Forge"), CalyxCraft::Name(*Want)),
				Recipe, Now->bCanMake && Seeker.Profile->AtForge() });
		if (const FCalItemRow* Row = Recipe == TemperId ? CalyxGear::Find(Player, Piece) : nullptr; Row && Now)
		{
			const CalyxGear::FTemperStep Step = CalyxGear::TemperStep(*Row);
			Actions.Add({ ECalJobAct::Craft, Step.Grows() ? FString::Printf(TEXT("Temper to item level %d"), Step.Level)
				: FString(TEXT("Temper")), Recipe, Now->bCanMake && Seeker.Profile->AtForge() });
		}
		if (OrderAt(Recipe) && Now)
			Actions.Add({ ECalJobAct::Craft, FString::Printf(TEXT("Have Nell make the %s"), CalyxGear::Info(Wanted).Name), Recipe, Now->bCanMake && Seeker.Profile->AtForge() });
		if (const CalyxGear::FShelfItem* Offered = ShelfAt(Recipe); Offered && Now)
			Actions.Add({ ECalJobAct::Craft, FString::Printf(TEXT("Buy for %d shards"), Offered->Price.Shards), Recipe, Now->bCanMake && Seeker.Profile->AtForge() });
		Focus = 0;
		return;
	}

	if (View == ECalJobView::Town)
	{
		const FCalTown& Town = Seeker.Profile->Town();
		const int32 Project = TownProject(Town);
		if (CalyxTown::IsDone(Town, Project))
		{
			Chosen = 0;
			Offer(ECalJobAct::Close, TEXT("Leave"));
			Focus = 0;
			return;
		}
		const FCalTownSum Left = CalyxTown::Left(Town, Project);
		for (int32 I = 0; I < CalTownSupplies; ++I) RowIds.Add(FirstSupplyId + I);
		if (!RowIds.Contains(Chosen))
		{
			// Start on something this player can give.
			Chosen = RowIds[0];
			for (int32 I = CalTownSupplies - 1; I >= 0; --I)
				if (CalyxTown::Offer(Player, Town, Project, ECalTownSupply(I), MAX_int32) > 0) Chosen = FirstSupplyId + I;
		}
		// Two round amounts and everything that is carried or still wanted, whichever is less. The server works the amount out again.
		const int32 All = CalyxTown::Offer(Player, Town, Project, Supply(), MAX_int32);
		for (const int32 Some : { Supply() == ECalTownSupply::Shards ? 25 : Supply() == ECalTownSupply::Salvage ? 1 : 2, Supply() == ECalTownSupply::Shards ? 100 : Supply() == ECalTownSupply::Salvage ? 5 : 10 })
			if (Some != All) Actions.Add({ ECalJobAct::Give, FString::Printf(TEXT("Give %d"), Some), Some, Some < All });
		if (All > 0) Actions.Add({ ECalJobAct::Give, FString::Printf(TEXT("Give %s %d"), All == Left.Of(Supply()) ? TEXT("the last") : TEXT("all"), All), All, true });
		Focus = FMath::Clamp(Focus, 0, Actions.Num() - 1);
		return;
	}

	if (View == ECalJobView::Map)
	{
		const FVector Me = Seeker.GetActorLocation();
		const bool bHere = !Seeker.Hunt->IsInFoundry();
		auto Far = [&](ECalJobSite To) { return bHere && FVector::Dist2D(Me, CalyxJobWorld::At(To, Seeker.GetWorld())) > 900.0; };
		Offer(ECalJobAct::Travel, TEXT("Sunreach Camp"), int32(ECalJobSite::Camp), Far(ECalJobSite::Camp));
		Offer(ECalJobAct::Travel, TEXT("Ford relay"), int32(ECalJobSite::Relay), CalyxJobUI::KnowsRelay(Player.Journal) && Far(ECalJobSite::Relay));
		Focus = FMath::Clamp(Focus, 0, Actions.Num() - 1);
		return;
	}

	for (const ECalJobShelf Want : { ECalJobShelf::Ready, ECalJobShelf::Active, ECalJobShelf::Offered, ECalJobShelf::Done })
		for (const FCalJobDef& Job : CalyxJobs::All())
		{
			if (CalyxJobUI::Shelf(Player, Job) != Want) continue;
			if (View == ECalJobView::Giver && (Job.Giver != Site || Want == ECalJobShelf::Done)) continue;
			RowIds.Add(Job.Id);
		}
	if (!RowIds.Contains(Chosen)) { Chosen = RowIds.Num() ? RowIds[0] : 0; bAsking = false; }

	const FCalJobDef* Job = CalyxJobs::Find(Chosen);
	const ECalJobShelf Where = Job ? CalyxJobUI::Shelf(Player, *Job) : ECalJobShelf::Hidden;
	const bool bUnderWay = Where == ECalJobShelf::Active || Where == ECalJobShelf::Ready;
	bAsking &= bUnderWay;
	if (View == ECalJobView::Giver)
	{
		if (Where == ECalJobShelf::Ready) Offer(ECalJobAct::TurnIn, TEXT("Hand in"));
		if (Where == ECalJobShelf::Offered) Offer(ECalJobAct::Accept, TEXT("Accept job"));
		Offer(ECalJobAct::Close, TEXT("Leave"));
	}
	else if (bAsking)
	{
		Offer(ECalJobAct::Keep, TEXT("Keep job"));
		Offer(ECalJobAct::Abandon, TEXT("Abandon job"));
	}
	else if (Job)
	{
		if (bUnderWay)
		{
			const bool bPinned = Player.Journal.Pinned == Chosen;
			Offer(bPinned ? ECalJobAct::Unpin : ECalJobAct::Pin, bPinned ? TEXT("Stop tracking") : TEXT("Track job"));
		}
		if (Where != ECalJobShelf::Done) Offer(ECalJobAct::Map, TEXT("Show on map"));
		if (bUnderWay) Offer(ECalJobAct::AskAbandon, TEXT("Abandon"));
	}
	Focus = FMath::Clamp(Focus, 0, FMath::Max(0, Actions.Num() - 1));
}

// ------------------------------------------------------------------ requests

void FCalyxJobPanel::Ask(ACalyxController& PC, ECalJobVerb Verb, ECalJobSite At, int32 Id)
{
	ACalyxCharacter* C = JobSeeker(PC);
	if (!C || C->Profile->Busy() || JobClock(PC) - Last.At < (Last.bWaiting ? 1.0 : 0.35)) return;
	const FCalJobRun* Run = CalyxJobs::Run(C->Profile->Progress().Journal, Id);
	Last = FRequest();
	Last.Verb = Verb;
	Last.Id = Id;
	Last.Run = Run ? Run->Run : 0;
	Last.Completions = Run ? Run->Completions : 0;
	Last.From = C->GetActorLocation();
	Last.OldNotice = C->Profile->Notice();
	Last.At = JobClock(PC);
	Last.bWaiting = true;
	C->Profile->ServerJob(Verb, At, Id, Last.Run);
}

void FCalyxJobPanel::AskCraft(ACalyxController& PC, int32 Id)
{
	ACalyxCharacter* C = JobSeeker(PC);
	const FCalRecipeState* Now = StateOf(Id);
	if (!C || !Now || !Now->bCanMake || C->Profile->Busy() || JobClock(PC) - Last.At < (Last.bWaiting ? 1.0 : 0.35)) return;
	Last = FRequest();
	Last.bCraft = true;
	Last.Id = Id;
	Last.Completions = Now->Owned;
	Last.OldNotice = C->Profile->Notice();
	Last.At = JobClock(PC);
	Last.bWaiting = true;
	Made = 0;
	MadePiece.Invalidate();
	if (const FCalCommission* Order = OrderAt(Id)) C->Profile->ServerCommission(Order->Id, Wanted, C->Profile->Progress().Revision);
	else if (Id == TemperId) C->Profile->ServerTemper(Piece, C->Profile->Progress().Revision);
	else if (const CalyxGear::FShelfItem* Offered = ShelfAt(Id)) C->Profile->ServerBuy(Id - FirstShelfId, Offered->Row.Id, C->Profile->Progress().Revision);
	else C->Profile->ServerCraft(Id, C->Profile->Progress().Revision);
}

void FCalyxJobPanel::AskGive(ACalyxController& PC, int32 Amount)
{
	ACalyxCharacter* C = JobSeeker(PC);
	if (!C || Amount <= 0 || C->Profile->Busy() || JobClock(PC) - Last.At < (Last.bWaiting ? 1.0 : 0.35)) return;
	Last = FRequest();
	Last.bGive = true;
	Last.Id = Chosen;
	Last.Completions = CalyxTown::Carried(C->Profile->Progress(), Supply());
	Last.OldNotice = C->Profile->Notice();
	Last.At = JobClock(PC);
	Last.bWaiting = true;
	C->Profile->ServerGive(TownProject(C->Profile->Town()), Supply(), Amount, C->Profile->Progress().Revision);
}

double FCalyxJobPanel::MadeAge(const ACalyxController& PC, int32 Id) const
{
	return Made && Made == Id ? JobClock(PC) - MadeAt : 1000.0;
}

/** Waits for the saved progress to show what was asked for, then gets out of the way. */
void FCalyxJobPanel::Follow(ACalyxController& PC)
{
	ACalyxCharacter* C = JobSeeker(PC);
	if (!C || !Last.bWaiting) return;
	if (JobClock(PC) - Last.At > 6.0) { Last.bWaiting = false; return; }

	const FCalProgress& Player = C->Profile->Progress();
	if (Last.bGive)
	{
		// The board stays open too, for the next gift.
		if (CalyxTown::Carried(Player, ECalTownSupply(Last.Id - FirstSupplyId)) < Last.Completions) Last.bWaiting = false;
		return;
	}
	if (Last.bCraft)
	{
		// The Workshop stays open, so several salves can be made in a row.
		CheckRecipes(Player, C->Profile->Town());
		const FCalRecipeState* Now = StateOf(Last.Id);
		if (!Now || Now->Owned <= Last.Completions) return;
		Last.bWaiting = false;
		Made = Last.Id;
		MadeAt = JobClock(PC);
		// The new piece goes on at the end of the list.
		if (OrderAt(Last.Id) && Player.Items.Num() && Player.Items.Last().Kind == Wanted) MadePiece = Player.Items.Last().Id;
		return;
	}
	const FCalJobRun* Run = CalyxJobs::Run(Player.Journal, Last.Id);
	const FCalJobDef* Job = CalyxJobs::Find(Last.Id);
	const ECalJobShelf Where = Job ? CalyxJobUI::Shelf(Player, *Job) : ECalJobShelf::Hidden;
	switch (Last.Verb)
	{
	case ECalJobVerb::Accept:
		if (!Run || Run->Run == Last.Run || (Where != ECalJobShelf::Active && Where != ECalJobShelf::Ready)) return;
		Last.bWaiting = false;
		if (Player.Journal.Pinned == 0) C->Profile->ServerJob(ECalJobVerb::Pin, ECalJobSite::None, Last.Id, Run->Run);
		if (Where == ECalJobShelf::Active) Close(PC);
		return;
	case ECalJobVerb::TurnIn:
		if (!Run || Run->Completions <= Last.Completions) return;
		Last.bWaiting = false;
		// Show the next job from the same place, if there is one. Otherwise back to the world.
		for (const ECalJobShelf Want : { ECalJobShelf::Ready, ECalJobShelf::Offered })
			for (const FCalJobDef& Next : CalyxJobs::All())
				if (Next.Id != Last.Id && Next.Giver == Site && CalyxJobUI::Shelf(Player, Next) == Want) { Chosen = Next.Id; Focus = 0; return; }
		Close(PC);
		return;
	case ECalJobVerb::Pin:     if (Player.Journal.Pinned == Last.Id) Last.bWaiting = false; return;
	case ECalJobVerb::Unpin:   if (Player.Journal.Pinned != Last.Id) Last.bWaiting = false; return;
	case ECalJobVerb::Abandon: if (Where != ECalJobShelf::Active && Where != ECalJobShelf::Ready) { Last.bWaiting = false; bAsking = false; } return;
	case ECalJobVerb::Travel:
		if (FVector::Dist2D(C->GetActorLocation(), Last.From) > 600.0) { Last.bWaiting = false; Close(PC); }
		return;
	default: Last.bWaiting = false; return;
	}
}

FString FCalyxJobPanel::Reply(const ACalyxController& PC) const
{
	const ACalyxCharacter* C = JobSeeker(PC);
	const double Age = JobClock(PC) - Last.At;
	if (!C || Age > 8.0) return FString();
	if (C->Profile->Busy()) return Last.bWaiting && Age > 0.3 ? FString(TEXT("Saving\u2026")) : FString();
	const FString& Notice = C->Profile->Notice();
	// The same refusal twice in a row reads the same, so give it a moment and show it again.
	return Notice != Last.OldNotice || (Last.bWaiting && Age > 0.7) ? Notice : FString();
}

void FCalyxJobPanel::Do(ACalyxController& PC, ECalJobAct Act, int32 Id)
{
	switch (Act)
	{
	case ECalJobAct::Select:
		if (View == ECalJobView::Map)
		{
			const int32 At = Actions.IndexOfByPredicate([Id](const FCalJobButton& It) { return It.Id == Id; });
			if (At != INDEX_NONE) Focus = At;
		}
		else if (View == ECalJobView::Workshop) Recipe = Id;
		else if (Chosen != Id) { Chosen = Id; Focus = 0; bAsking = false; }
		return;
	case ECalJobAct::Accept:     Ask(PC, ECalJobVerb::Accept, Site, Chosen); return;
	case ECalJobAct::TurnIn:     Ask(PC, ECalJobVerb::TurnIn, Site, Chosen); return;
	case ECalJobAct::Pin:        Ask(PC, ECalJobVerb::Pin, ECalJobSite::None, Chosen); return;
	case ECalJobAct::Unpin:      Ask(PC, ECalJobVerb::Unpin, ECalJobSite::None, Chosen); return;
	case ECalJobAct::AskAbandon: bAsking = true; Focus = 0; return;
	case ECalJobAct::Abandon:    Ask(PC, ECalJobVerb::Abandon, ECalJobSite::None, Chosen); return;
	case ECalJobAct::Keep:       bAsking = false; Focus = 0; return;
	case ECalJobAct::Travel:     Ask(PC, ECalJobVerb::Travel, ECalJobSite(uint8(Id)), 0); return;
	case ECalJobAct::Journal:    Open(PC, ECalJobView::Journal); return;
	case ECalJobAct::Map:        Open(PC, ECalJobView::Map); return;
	case ECalJobAct::Workshop:   Open(PC, ECalJobView::Workshop); return;
	case ECalJobAct::Craft:      AskCraft(PC, Id); return;
	case ECalJobAct::Give:       AskGive(PC, Id); return;
	case ECalJobAct::ClearWaypoint: OwnPin.Reset(); return;
	case ECalJobAct::Piece:
		// Not while the last one is being saved: its answer is read from the piece that is chosen.
		if (OrderAt(Recipe))
		{
			if (!CalyxCommission::Kinds().IsValidIndex(Id) || Last.bWaiting || CalyxCommission::Kinds()[Id] == Wanted) return;
			Wanted = CalyxCommission::Kinds()[Id];
			Made = 0;
			MadePiece.Invalidate();
			RecipesRevision = INDEX_NONE;
			return;
		}
		if (!Pieces.IsValidIndex(Id) || Last.bWaiting) return;
		Piece = Pieces[Id];
		Made = 0;
		RecipesRevision = INDEX_NONE;
		return;
	case ECalJobAct::Close:      Close(PC); return;
	default: return;
	}
}

// ------------------------------------------------------------------ keys and mouse while open

/** Sets the player's own pin, or takes it up. Like the left button, it must go down and come up in the same place. */
void FCalyxJobPanel::RightClickMap(const ACalyxController& PC, const FVector2D& At, bool bOnMap)
{
	if (PC.WasInputKeyJustPressed(EKeys::RightMouseButton))
	{
		RightPress.Reset();
		if (bOnMap) RightPress = At;
	}
	if (!PC.WasInputKeyJustReleased(EKeys::RightMouseButton)) return;
	const bool bClick = bOnMap && RightPress.IsSet() && FVector2D::Distance(RightPress.GetValue(), At) < 8.0;
	RightPress.Reset();
	if (!bClick) return;
	if (WaypointGrip.IsInside(At)) { OwnPin.Reset(); return; }
	const FVector2D Land = MapOrigin + (At - MapCorner) * CmPerPixel;
	if (WestReach::Contains(Land, 50.0)) OwnPin = Land; // as near the edge as a Seeker can stand
}

void FCalyxJobPanel::HandleInput(ACalyxController& PC)
{
	ACalyxCharacter* C = JobSeeker(PC);
	if (!IsOpen() || !C) return;
	Follow(PC);
	if (!IsOpen()) return;
	Rebuild(*C);

	// Mouse. A button acts when it is let go over the same button it was pressed on, so no click leaks into an attack.
	float X = 0, Y = 0;
	HoverAct = ECalJobAct::None;
	const bool bMouse = PC.GetMousePosition(X, Y);
	if (bMouse)
	{
		const FVector2D At(X, Y);
		for (int32 I = Hits.Num() - 1; I >= 0; --I)
			if (Hits[I].Box.IsInside(At)) { HoverAct = Hits[I].Act; HoverId = Hits[I].Id; break; }
		if (!At.Equals(Mouse, 0.5))
		{
			Mouse = At;
			const int32 Over = Actions.IndexOfByPredicate([this](const FCalJobButton& It) { return It.Act == HoverAct && It.Id == HoverId; });
			if (Over != INDEX_NONE) Focus = Over;
		}
	}
	if (PC.WasInputKeyJustPressed(EKeys::LeftMouseButton)) { PressAct = HoverAct; PressId = HoverId; }
	if (PC.WasInputKeyJustReleased(EKeys::LeftMouseButton))
	{
		const bool bSame = PressAct != ECalJobAct::None && PressAct == HoverAct && PressId == HoverId;
		const ECalJobAct Act = PressAct;
		PressAct = ECalJobAct::None;
		const FCalJobButton* Button = Actions.FindByPredicate([&](const FCalJobButton& It) { return It.Act == Act && It.Id == PressId; });
		if (bSame && (!Button || Button->bEnabled)) { Do(PC, Act, PressId); return; }
	}

	// The only things to select on this page are places on the map itself, and a pin may stand on those.
	RightClickMap(PC, FVector2D(X, Y), bMouse && View == ECalJobView::Map && CmPerPixel > 0.0 && (HoverAct == ECalJobAct::None || HoverAct == ECalJobAct::Select));

	// Keys. Esc backs out of one thing at a time.
	if (PC.WasInputKeyJustPressed(EKeys::Escape))
	{
		if (bAsking) Do(PC, ECalJobAct::Keep, 0);
		else Close(PC);
		return;
	}
	if (JobChord(PC)) return;
	for (const ECalBind Bind : { ECalBind::Journal, ECalBind::Map, ECalBind::Workshop })
	{
		if (!Tapped(PC, Bind)) continue;
		const ECalJobView Want = ViewOf(Bind);
		if (View == Want) Close(PC);
		else Open(PC, Want);
		Hold(PC, Bind);
		return;
	}
	if (View == ECalJobView::Map && PC.WasInputKeyJustPressed(EKeys::Delete)) { Do(PC, ECalJobAct::ClearWaypoint, 0); return; }
	if (PC.WasInputKeyJustPressed(EKeys::Tab))
	{
		if (View == ECalJobView::Giver || View == ECalJobView::Town) Close(PC);
		else Open(PC, View == ECalJobView::Journal ? ECalJobView::Map : View == ECalJobView::Map ? ECalJobView::Workshop : ECalJobView::Journal);
		return;
	}
	const int32 Down = int32(PC.WasInputKeyJustPressed(EKeys::Down)) - int32(PC.WasInputKeyJustPressed(EKeys::Up));
	const int32 Along = int32(PC.WasInputKeyJustPressed(EKeys::Right)) - int32(PC.WasInputKeyJustPressed(EKeys::Left));
	if (Down && RowIds.Num())
	{
		const int32 Current = View == ECalJobView::Workshop ? Recipe : Chosen;
		Do(PC, ECalJobAct::Select, RowIds[FMath::Clamp(RowIds.IndexOfByKey(Current) + Down, 0, RowIds.Num() - 1)]);
		return;
	}
	if (Along && View == ECalJobView::Workshop && Recipe == TemperId)
	{
		Do(PC, ECalJobAct::Piece, FMath::Clamp(Pieces.IndexOfByKey(Piece) + Along, 0, Pieces.Num() - 1));
		return;
	}
	if (Along && View == ECalJobView::Workshop && OrderAt(Recipe))
	{
		Do(PC, ECalJobAct::Piece, FMath::Clamp(CalyxCommission::Kinds().IndexOfByKey(Wanted) + Along, 0, CalyxCommission::Kinds().Num() - 1));
		return;
	}
	if (Down || Along)
	{
		Focus = FMath::Clamp(Focus + (Along ? Along : Down), 0, FMath::Max(0, Actions.Num() - 1));
		return;
	}
	const bool bUsedInteract = Tapped(PC, ECalBind::Interact);
	const bool bConfirm = PC.WasInputKeyJustPressed(EKeys::Enter) || bUsedInteract;
	if (bConfirm && JobClock(PC) - OpenedAt > 0.15 && Actions.IsValidIndex(Focus) && Actions[Focus].bEnabled)
	{
		const FCalJobButton Button = Actions[Focus];
		// Confirming travel with Enter must leave the first F at the destination available.
		if (bUsedInteract) Hold(PC, ECalBind::Interact);
		Do(PC, Button.Act, Button.Id);
	}
}
