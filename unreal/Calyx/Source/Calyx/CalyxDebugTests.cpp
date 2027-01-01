// The debug menu's rules: who may use it, what it accepts, that nothing outlives the server, and that every grant is saved and audited.
#include "CalyxDebugComponent.h"
#include "CalyxDebugPlaces.h"
#include "CalyxDebugProfile.h"
#include "CalyxDebugRegistry.h"
#include "CalyxGear.h"
#include "CalyxJobs.h"
#include "CalyxProfileStore.h"
#include "CalyxSql.h"
#include "CalyxTown.h"
#include "CalyxWorld.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

/** A world nobody plays in, with one player at the server's own keyboard. */
struct FDebugWorld
{
	UWorld* World = UWorld::CreateWorld(EWorldType::None, false, NAME_None, nullptr, false);
	ACalyxController* Player = World ? NewObject<ACalyxController>(World->GetCurrentLevel(), NAME_None, RF_Transient) : nullptr;
	UCalyxDebugComponent* Debug = Player ? NewObject<UCalyxDebugComponent>(Player) : nullptr;
	FDebugWorld() { if (Player) Player->SetAsLocalPlayerController(); }
	~FDebugWorld() { if (World) World->DestroyWorld(false); }
};

/** A value the row would take if debug were on. */
float Allowed(const FCalDebugAction& Row) { return Row.Kind == ECalDebugKind::Toggle ? 1.f : Row.Max; }

struct FDebugSave
{
	FString Path;
	FDebugSave()
	{
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("ProfileStoreTests");
		IFileManager::Get().MakeDirectory(*Dir, true);
		Path = Dir / FString::Printf(TEXT("debug_%s.sqlite"), *FGuid::NewGuid().ToString());
	}
	~FDebugSave()
	{
		for (const TCHAR* End : { TEXT(""), TEXT("-wal"), TEXT("-shm"), TEXT("-journal") }) IFileManager::Get().Delete(*(Path + End), false, true, true);
	}
	int64 Count(const FString& Sql) const
	{
		FCalSqlDatabase Db;
		if (!Db.Open(*Path, ECalSqlOpenMode::ReadOnly)) return -1;
		int64 Value = -1;
		{
			FCalSqlStatement Ask = Db.PrepareStatement(*Sql);
			if (Ask.IsValid() && Ask.Step() == ECalSqlStepResult::Row) Ask.GetColumnValueByIndex(0, Value);
			Ask.Reset();
		}
		Db.Close();
		return Value;
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxDebugSwitchTest, "Calyx.Debug.Switch", Flags)

bool FCalyxDebugSwitchTest::RunTest(const FString& Parameters)
{
	using CalyxDebug::EAccess;
	TestTrue(TEXT("Off unless asked for"), CalyxDebug::ParseAccess(TEXT("Calyx.uproject /Game/Calyx/Clearing -server -CalyxProfiles")) == EAccess::Off);
	TestTrue(TEXT("No command line at all"), CalyxDebug::ParseAccess(nullptr) == EAccess::Off);
	TestTrue(TEXT("On for this PC"), CalyxDebug::ParseAccess(TEXT("-server -CalyxDebug -CalyxProfiles")) == EAccess::Local);
	TestTrue(TEXT("On for everybody"), CalyxDebug::ParseAccess(TEXT("-server -CalyxDebug=all")) == EAccess::Everyone);
	TestTrue(TEXT("Any other word is a mistake, and a mistake is off"), CalyxDebug::ParseAccess(TEXT("-CalyxDebug=friends")) == EAccess::Off);
	TestTrue(TEXT("A longer flag is another flag"), CalyxDebug::ParseAccess(TEXT("-CalyxDebugCheck=run")) == EAccess::Off);

	for (const TCHAR* Here : { TEXT("127.0.0.1"), TEXT("::1"), TEXT("[::1]") }) TestTrue(TEXT("This PC"), CalyxDebug::Admits(EAccess::Local, false, Here));
	for (const TCHAR* Away : { TEXT(""), TEXT("192.168.1.20"), TEXT("127.0.0.1.example"), TEXT("10.0.0.1"), TEXT("localhost") })
		TestFalse(TEXT("Another PC, or one that cannot be told"), CalyxDebug::Admits(EAccess::Local, false, Away));
	TestTrue(TEXT("The server's own keyboard"), CalyxDebug::Admits(EAccess::Local, true, FString()));
	TestTrue(TEXT("Everybody means everybody"), CalyxDebug::Admits(EAccess::Everyone, false, TEXT("192.168.1.20")));
	TestFalse(TEXT("Off means nobody, not even here"), CalyxDebug::Admits(EAccess::Off, true, TEXT("127.0.0.1")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxDebugRegistryTest, "Calyx.Debug.Registry", Flags)

bool FCalyxDebugRegistryTest::RunTest(const FString& Parameters)
{
	const FCalyxDebugRegistry& Menu = FCalyxDebugRegistry::Get();
	FString Error;
	TestNull(TEXT("A made-up row"), Menu.Check(TEXT("character.crown"), 0.f, Error));
	TestFalse(TEXT("And says so"), Error.IsEmpty());

	TSet<ECalDebugTab> Tabs;
	TSet<FString> Sources;
	for (const FCalDebugAction& Row : Menu.Rows())
	{
		const FString Id = Row.Id.ToString();
		Tabs.Add(Row.Tab);
		bool bTwice = false;
		Sources.Add(CalyxDebugChanges::Source(Row.Id), &bTwice);
		TestFalse(Id + TEXT(" has its own name in the audit log"), bTwice);
		TestTrue(Id + TEXT(" fits the store's 32 characters"), CalyxDebugChanges::Source(Row.Id).Len() <= 32);
		TestTrue(Id + TEXT(" has a label, a section and a sane range"), !Row.Label.IsEmpty() && !Row.Section.IsEmpty() && Row.Min <= Row.Max && Row.Default >= Row.Min && Row.Default <= Row.Max && Row.Step > 0.f);
		TestTrue(Id + TEXT(" has something to choose from"), Row.Kind != ECalDebugKind::Choice || Row.Choices.Num() > 1);
		if (!Row.Disabled.IsEmpty())
		{
			TestNull(Id + TEXT(" is refused while it is disabled"), Menu.Check(Row.Id, Row.Default, Error));
			TestEqual(Id + TEXT(" says what it needs"), Error, Row.Disabled);
			continue;
		}
		TestNotNull(Id + TEXT(" takes its smallest value"), Menu.Check(Row.Id, Row.Min, Error));
		TestNotNull(Id + TEXT(" takes its largest value"), Menu.Check(Row.Id, Row.Max, Error));
		for (const float Bad : { Row.Min - Row.Step, Row.Max + Row.Step, 1e30f, -1e30f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() })
			TestNull(Id + TEXT(" refuses a value outside its range"), Menu.Check(Row.Id, Bad, Error));
		if (Row.IsWhole()) TestNull(Id + TEXT(" refuses half a step"), Menu.Check(Row.Id, Row.Min + .5f, Error));
	}
	TestEqual(TEXT("Every tab has rows"), Tabs.Num(), int32(ECalDebugTab::Count));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxDebugRefusedTest, "Calyx.Debug.ServerRefusesWhenOff", Flags)

bool FCalyxDebugRefusedTest::RunTest(const FString& Parameters)
{
	// This session was started without -CalyxDebug, so what runs here is exactly what runs on any other server.
	if (!TestTrue(TEXT("Debug is off in this process"), CalyxDebug::Access() == CalyxDebug::EAccess::Off)) return false;
	AddExpectedMessagePlain(TEXT("Debug menu: refused"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	FDebugWorld Here;
	if (!TestNotNull(TEXT("A player"), Here.Player)) return false;

	TestFalse(TEXT("The part that hands out components is not wanted"), UCalyxDebugSubsystem::IsWanted(CalyxDebug::Access()));
	TestFalse(TEXT("And is not made"), GetDefault<UCalyxDebugSubsystem>()->ShouldCreateSubsystem(Here.World));
	TestFalse(TEXT("This player may not use it"), CalyxDebug::Admits(CalyxDebug::Access(), *Here.Player));

	// Suppose a client got hold of a component all the same, and sent everything there is.
	UCalyxDebugComponent& Debug = *Here.Debug;
	for (const FCalDebugAction& Row : FCalyxDebugRegistry::Get().Rows())
	{
		Debug.ServerRun_Implementation(Row.Id, Allowed(Row));
		TestFalse(Row.Id.ToString() + TEXT(" is refused"), Debug.LastOk());
		TestEqual(Row.Id.ToString() + TEXT(" is refused for the right reason"), Debug.LastAnswer(), FString(TEXT("Debug is not on for you.")));
	}
	TestTrue(TEXT("Nothing was switched on"), Debug.MarkText().IsEmpty() && Debug.DamageScale() == 1.f && !Debug.IsOn(TEXT("character.no-damage")));
	TestFalse(TEXT("No damage is off for other systems"), CalyxDebug::TakesNoDamage(Here.Player));
	TestEqual(TEXT("And hits do what they always do"), CalyxDebug::DamageScale(Here.Player), 1.f);

	// The same request on a server that allows it, so that the refusals above mean something.
	Debug.Execute(CalyxDebug::EAccess::Local, TEXT("character.no-damage"), 1.f);
	TestTrue(TEXT("Accepted when debug is on"), Debug.LastOk() && Debug.IsOn(TEXT("character.no-damage")));
	Debug.Execute(CalyxDebug::EAccess::Local, TEXT("character.damage"), 9.f);
	TestTrue(TEXT("A value outside the list is refused even then"), !Debug.LastOk() && Debug.DamageScale() == 1.f);
	TestFalse(TEXT("Even then the hooks follow the process, not the component"), CalyxDebug::TakesNoDamage(Here.Player));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxDebugRestartTest, "Calyx.Debug.NothingSurvivesARestart", Flags)

bool FCalyxDebugRestartTest::RunTest(const FString& Parameters)
{
	{
		FDebugWorld Before;
		if (!TestNotNull(TEXT("A player"), Before.Debug)) return false;
		for (const FCalDebugAction& Row : FCalyxDebugRegistry::Get().Rows())
		{
			if (Row.Mark.IsEmpty() || Row.Run) continue;
			Before.Debug->Execute(CalyxDebug::EAccess::Local, Row.Id, Row.Max);
			TestTrue(Row.Id.ToString() + TEXT(" is on, and the corner of the screen says so"), Before.Debug->LastOk() && Before.Debug->MarkText().Contains(Row.Mark));
		}
		TestEqual(TEXT("Twenty times the damage"), Before.Debug->DamageScale(), 20.f);
	}
	FDebugWorld After;
	TestTrue(TEXT("Nothing is on after a restart"), After.Debug->MarkText().IsEmpty() && After.Debug->DamageScale() == 1.f);
	for (const FCalDebugAction& Row : FCalyxDebugRegistry::Get().Rows())
		if (!Row.Read) TestEqual(Row.Id.ToString() + TEXT(" is back to its own value"), After.Debug->Value(Row.Id), Row.Default);
	TestFalse(TEXT("The machines move"), NewObject<UCalyxDebugSubsystem>(After.World)->IsFrozen());

	// Nothing here can reach a save: no property is marked for saving or for the config files.
	for (const UClass* Class : { UCalyxDebugComponent::StaticClass(), UCalyxDebugSubsystem::StaticClass() })
		for (TFieldIterator<FProperty> It(Class, EFieldIteratorFlags::ExcludeSuper); It; ++It)
			TestFalse(It->GetName() + TEXT(" is not saved"), It->HasAnyPropertyFlags(CPF_SaveGame | CPF_Config));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxDebugGrantsTest, "Calyx.Debug.GrantsAreSavedAndAudited", Flags)

bool FCalyxDebugGrantsTest::RunTest(const FString& Parameters)
{
	using namespace CalyxDebugChanges;
	FDebugSave Save;
	FRandomStream Dice(7);
	const FGuid Session = FGuid::NewGuid();
	FCalProgress Last;
	int32 Made = 0;
	{
		FCalyxProfileStore Store(Save.Path);
		FCalSaveResult Result;
		const auto Keep = [&Result](FCalSaveResult In) { Result = MoveTemp(In); };
		Store.Open(1, Session, Keep);
		Store.Create(1, Session, CalyxGear::Starter(TEXT("Tinker"), FCalLook()), Keep);
		Store.Flush();
		if (!TestTrue(TEXT("A new Seeker"), Result.bOk)) return false;
		Last = Result.State;

		using FWork = TFunctionRef<bool(FCalProgress&, FString&, FString&)>;
		const auto Grant = [&](const TCHAR* Row, const TCHAR* Says, FWork Work)
		{
			FCalProgress Next = Last;
			FString Error, Done;
			if (!TestTrue(FString(Says) + TEXT(": ") + Error, Work(Next, Error, Done) && !Done.IsEmpty() && CalyxGear::IsValid(Next))) return;
			const FString Receipt = FString::Printf(TEXT("%s:%s:%d"), Action, Row, Last.Revision);
			Store.Commit(1, Session, Next, Action, Receipt, Keep, Source(Row));
			Store.Flush();
			TestTrue(FString(Says) + TEXT(" is saved. ") + Result.Error, Result.bOk && !Result.bDuplicate);
			Next.Revision = Result.State.Revision;
			TestTrue(FString(Says) + TEXT(" comes back as it was made"), Result.State == Next);
			Last = Result.State;
			++Made;
			TestEqual(FString(Says) + TEXT(" has one audit row that names its row of the menu"),
				Save.Count(FString::Printf(TEXT("SELECT COUNT(*) FROM audit_log WHERE action = 'debug_menu' AND revision = %d AND summary LIKE '%%from:%s%%';"), Last.Revision, *Source(Row))), int64(1));
			// The same receipt again, as after a lost answer.
			Store.Commit(1, Session, Next, Action, Receipt, Keep, Source(Row));
			Store.Flush();
			TestTrue(FString(Says) + TEXT(" is not given twice"), Result.bDuplicate && Result.State == Last);
		};
		Grant(TEXT("character.level"), TEXT("Level 20"), [](FCalProgress& P, FString& E, FString& D) { return SetLevel(P, 20, E, D); });
		TestEqual(TEXT("They are level 20"), CalyxGear::Level(Last.XP), 20);
		const int32 Shards = Last.Shards, Salvage = Last.Salvage;
		Grant(TEXT("character.shards"), TEXT("Shards"), [](FCalProgress& P, FString& E, FString& D) { return AddShards(P, 500, E, D); });
		Grant(TEXT("character.salvage"), TEXT("Salvage"), [](FCalProgress& P, FString& E, FString& D) { return AddSalvage(P, 25, E, D); });
		TestTrue(TEXT("The purse grew by exactly that"), Last.Shards == Shards + 500 && Last.Salvage == Salvage + 25);
		Grant(TEXT("character.sunleaf"), TEXT("Sunleaf"), [](FCalProgress& P, FString& E, FString& D) { return AddSunleaf(P, 30, E, D); });
		TestEqual(TEXT("As much as fits"), CalyxGear::ItemCount(Last, ECalItem::Sunleaf), CalyxGear::MaxSunleaf);
		Grant(TEXT("character.weapons"), TEXT("Every weapon"), [](FCalProgress& P, FString& E, FString& D)
		{
			// Starters own one of each already. Take two away first.
			P.Items.RemoveAll([](const FCalItemRow& Row) { return Row.Equipped == ECalSlot::None && CalyxGear::IsWeapon(Row.Kind); });
			return GiveWeapons(P, E, D);
		});
		for (int32 I = 0; I < CalyxRoster::WeaponCount; ++I) TestTrue(TEXT("Owns it"), CalyxGear::Owns(Last, CalyxGear::WeaponKind(ECalyxWeapon(I))));
		Grant(TEXT("character.give-gear"), TEXT("An Epic spear"), [&Dice](FCalProgress& P, FString& E, FString& D) { return GiveGear(P, ECalItem::ArcSpear, 20, ECalRarity::Epic, Dice, E, D); });
		const FGuid Epic = Last.Items.Last().Id;
		TestTrue(TEXT("Epic, of that level, rolled"), CalyxGear::Quality(Last.Items.Last()) == ECalRarity::Epic && Last.Items.Last().ItemLevel == 20 && Last.Items.Last().Affixes.Num() == 3);
		Grant(TEXT("character.give-gear"), TEXT("A heavy chest piece"), [&Dice](FCalProgress& P, FString& E, FString& D) { return GiveGear(P, ECalItem::FoundryCuirass, 20, ECalRarity::Rare, Dice, E, D); });
		const FGuid Chest = Last.Items.Last().Id;

		// Dressed for level 20, then sent back to level 1.
		FString Error;
		FCalProgress Dressed = Last;
		TestTrue(TEXT("Wear both"), CalyxGear::Equip(Dressed, Epic, true, Error) && CalyxGear::Equip(Dressed, Chest, true, Error));
		Store.Commit(1, Session, Dressed, TEXT("equip"), FString(), Keep);
		Store.Flush();
		if (!TestTrue(TEXT("Dressed"), Result.bOk)) return false;
		Last = Result.State;
		const int32 Pieces = Last.Items.Num();
		Grant(TEXT("character.level"), TEXT("Back to level 1"), [](FCalProgress& P, FString& E, FString& D) { return SetLevel(P, 1, E, D); });
		TestTrue(TEXT("Nothing was lost and the big pieces are in the bag"), Last.Items.Num() >= Pieces
			&& CalyxGear::Find(Last, Epic)->Equipped == ECalSlot::None && CalyxGear::Find(Last, Chest)->Equipped == ECalSlot::None);
		TestTrue(TEXT("They still hold a spear"), CalyxGear::Wields(Last, ECalItem::ArcSpear));
		// Experience is paid by the store, the way UCalyxProfileComponent::ServerGain asks for it.
		FCalGain Gain = Experience(TEXT("character.xp"), 250, CalyxGear::Level(Last.XP));
		Gain.Key = TEXT("once:debugtest");
		for (int32 I = 0; I < 2; ++I)
		{
			Store.Commit(1, Session, Last, TEXT("experience"), FString(), Keep, FString(), FCalTownGift(), { Gain });
			Store.Flush();
			TestTrue(TEXT("Experience is saved. ") + Result.Error, Result.bOk);
			Last = Result.State;
			TestEqual(TEXT("From the start of level 1, and once"), Last.XP, CalyxGear::LevelXP(1) + 250);
		}
		TestEqual(TEXT("The audit row names the menu"), Save.Count(TEXT("SELECT COUNT(*) FROM audit_log WHERE summary LIKE '%gain:debug_menu.xp:%';")), int64(1));

		// A job: one step at a time, then from the start.
		const FCalJobDef* Job = CalyxJobs::All().FindByPredicate([&](const FCalJobDef& It) { return !It.Goals.IsEmpty() && CalyxJobs::Available(Last, It.Id); });
		if (TestNotNull(TEXT("A job to take"), Job))
		{
			FCalProgress Busy = Last;
			TestTrue(TEXT("Take it"), CalyxJobs::Act(Busy, ECalJobVerb::Accept, Job->Giver, Job->Id, 0, Error));
			Store.Commit(1, Session, Busy, TEXT("job_accept"), FString(), Keep);
			Store.Flush();
			TestTrue(TEXT("Taken ") + Result.Error, Result.bOk);
			Last = Result.State;
			for (int32 I = 0; I < Job->Goals.Num(); ++I) Grant(TEXT("town.finish-step"), TEXT("One step"), [](FCalProgress& P, FString& E, FString& D) { return FinishStep(P, E, D); });
			TestTrue(TEXT("Ready to turn in, and not paid by the menu"), CalyxJobs::Run(Last.Journal, Job->Id)->State == ECalJobState::Ready && CalyxJobs::Run(Last.Journal, Job->Id)->Completions == 0);
			FCalProgress Same = Last;
			FString Done;
			TestFalse(TEXT("There is no further step"), FinishStep(Same, Error, Done));
			Grant(TEXT("town.reset-job"), TEXT("From the start"), [](FCalProgress& P, FString& E, FString& D) { return ResetJob(P, E, D); });
			TestTrue(TEXT("Under way with nothing done"), CalyxJobs::Run(Last.Journal, Job->Id)->State == ECalJobState::Active);
		}

		// The town: one gift, then back to nothing. The giver gets nothing back.
		FCalTownGift Gift;
		Gift.Project = CalyxTown::Lanterns;
		Gift.Sum = FCalTownSum(50, 0, 0);
		FCalProgress Poorer = Last;
		Poorer.Shards -= 50;
		Store.Commit(1, Session, Poorer, TEXT("town_give"), TEXT("town_give:test:1"), Keep, FString(), Gift);
		Store.Flush();
		TestTrue(TEXT("A gift ") + Result.Error, Result.bOk);
		Last = Result.State;
		TestEqual(TEXT("The town has it"), Save.Count(TEXT("SELECT shards FROM town_projects;")), int64(50));
		Store.Commit(1, Session, Last, TownReset, TEXT("debug_town_reset:town.reset:1"), Keep, Source(TEXT("town.reset-town")));
		Store.Flush();
		TestTrue(TEXT("The reset is saved ") + Result.Error, Result.bOk && Result.State.Shards == Last.Shards);
		Last = Result.State;
		TestEqual(TEXT("Nothing is given"), Save.Count(TEXT("SELECT (SELECT COUNT(*) FROM town_projects) + (SELECT COUNT(*) FROM town_gifts);")), int64(0));
		TestEqual(TEXT("The audit row says what there was"), Save.Count(TEXT("SELECT COUNT(*) FROM audit_log WHERE action = 'debug_town_reset' AND summary LIKE '%town_%:50/0/0:0%';")), int64(1));
		Store.Close(1, Session, Keep);
		Store.Flush();
	}
	TestEqual(TEXT("One receipt for each change"), Save.Count(TEXT("SELECT COUNT(*) FROM grant_receipts WHERE action = 'debug_menu';")), int64(Made));
	FCalyxProfileStore Again(Save.Path);
	FCalSaveResult Opened;
	Again.Open(1, FGuid::NewGuid(), [&Opened](FCalSaveResult In) { Opened = MoveTemp(In); });
	Again.Flush();
	TestTrue(TEXT("It is all there after a restart"), Opened.bOk && Opened.State == Last);

	// What cannot be done changes nothing.
	FCalProgress Full = Last;
	FString Error, Done;
	while (CalyxGear::BagCount(Full) < CalyxGear::BagSize && GiveGear(Full, ECalItem::ReedCrown, 1, ECalRarity::Common, Dice, Error, Done)) {}
	const FCalProgress Kept = Full;
	TestFalse(TEXT("A full bag takes nothing"), GiveGear(Full, ECalItem::ReedCrown, 1, ECalRarity::Common, Dice, Error, Done));
	TestFalse(TEXT("There is no level 21"), SetLevel(Full, 21, Error, Done));
	TestFalse(TEXT("Nor a level 0"), SetLevel(Full, 0, Error, Done));
	TestFalse(TEXT("A salve is not gear"), GiveGear(Full, ECalItem::HealingSalve, 5, ECalRarity::Epic, Dice, Error, Done));
	TestFalse(TEXT("No quality beyond the last"), GiveGear(Full, ECalItem::ReedCrown, 5, ECalRarity::Count, Dice, Error, Done));
	Full.Shards = MAX_int32 - 10;
	TestFalse(TEXT("A purse that would overflow"), AddShards(Full, 500, Error, Done));
	Full.Shards = Kept.Shards;
	TestTrue(TEXT("And nothing changed"), Full == Kept);
	return true;
}

#endif
