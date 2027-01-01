#include "CalyxExperience.h"

#include "CalyxCraft.h"
#include "CalyxGear.h"
#include "CalyxJobs.h"
#include "CalyxMachineData.h"
#include "CalyxProfileStore.h"
#include "CalyxSql.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace CalyxExperienceTests // named, since a unity build shares short names between files
{
constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

struct FTempSave
{
	FString Path = FPaths::ProjectSavedDir() / TEXT("ProfileStoreTests") / (TEXT("xp_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".sqlite"));
	FTempSave() { IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true); }
	~FTempSave()
	{
		TArray<FString> Left;
		IFileManager::Get().FindFiles(Left, *(Path + TEXT("*")), true, false);
		for (const FString& Name : Left) IFileManager::Get().Delete(*(FPaths::GetPath(Path) / Name), false, true, true);
	}
	bool Run(const TCHAR* Sql) const
	{
		FCalSqlDatabase Db;
		if (!Db.Open(*Path, ECalSqlOpenMode::ReadWrite)) return false;
		FCalSqlStatement Stmt = Db.PrepareStatement(Sql);
		return Stmt.IsValid() && Stmt.Step() == ECalSqlStepResult::Done;
	}
	FString Ask(const TCHAR* Sql, const TCHAR* Suffix = TEXT("")) const
	{
		FCalSqlDatabase Db;
		FString Out;
		if (!Db.Open(*(Path + Suffix), ECalSqlOpenMode::ReadOnly)) return TEXT("cannot open");
		FCalSqlStatement Stmt = Db.PrepareStatement(Sql);
		if (!Stmt.IsValid() || Stmt.Step() != ECalSqlStepResult::Row || !Stmt.GetColumnValueByIndex(0, Out)) return TEXT("no answer");
		return Out;
	}
};

CalyxExperience::FKill Hound(const int32 Level)
{
	CalyxExperience::FKill Kill;
	Kill.Machine = TEXT("hound");
	Kill.Life = TEXT("LIFE");
	Kill.Level = Level;
	return Kill;
}

CalyxExperience::FHunter Hunter(const int32 Level, const int32 Party, const bool bStruck, const double Metres = 10)
{
	CalyxExperience::FHunter Out;
	Out.Level = Level;
	Out.Party = Party;
	Out.bStruck = bStruck;
	Out.DistanceCm = Metres * 100;
	return Out;
}

TArray<int32> Amounts(const CalyxExperience::FKill& Kill, const TArray<CalyxExperience::FHunter>& Hunters)
{
	TArray<int32> Out;
	for (const FCalGain& Gain : CalyxExperience::Share(Kill, Hunters)) Out.Add(Gain.Amount);
	return Out;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxExperienceTableTest, "Calyx.Experience.TableMatchesDocument", CalyxExperienceTests::Flags)
bool FCalyxExperienceTableTest::RunTest(const FString&)
{
	FString Text;
	const FString Path = FPaths::ProjectDir() / TEXT("../../docs/11-levels-and-experience.md");
	if (!TestTrue(TEXT("The document is there"), FFileHelper::LoadFileToString(Text, *Path))) return false;
	TMap<int32, int32> Steps;
	int32 Total = 0;
	TArray<FString> Lines;
	Text.ParseIntoArrayLines(Lines);
	bool bTable = false;
	for (const FString& Line : Lines)
	{
		if (Line.StartsWith(TEXT("| To reach |"))) { bTable = true; continue; }
		if (!bTable) continue;
		if (!Line.StartsWith(TEXT("|"))) break;
		TArray<FString> Cells;
		Line.Replace(TEXT("**"), TEXT("")).Replace(TEXT(","), TEXT("")).ParseIntoArray(Cells, TEXT("|"));
		for (int32 I = 0; I + 1 < Cells.Num(); I += 2)
		{
			const FString Key = Cells[I].TrimStartAndEnd(), Value = Cells[I + 1].TrimStartAndEnd();
			if (Key.StartsWith(TEXT("All"))) Total = FCString::Atoi(*Value);
			else if (Key.IsNumeric()) Steps.Add(FCString::Atoi(*Key), FCString::Atoi(*Value));
		}
	}
	TestEqual(TEXT("Nineteen steps"), Steps.Num(), CalyxGear::MaxLevel - 1);
	for (int32 Level = 2; Level <= CalyxGear::MaxLevel; ++Level)
		TestEqual(FString::Printf(TEXT("To reach level %d"), Level), CalyxGear::LevelXP(Level) - CalyxGear::LevelXP(Level - 1), Steps.FindRef(Level));
	TestEqual(TEXT("And the whole way"), CalyxGear::LevelXP(CalyxGear::MaxLevel), Total);
	TestTrue(TEXT("Skills keep the pace they had"), CalyxGear::SkillLevelXP(2) == 350 && CalyxGear::SkillLevelXP(20) == 85025 && CalyxGear::SkillLevel(349) == 1
		&& CalyxGear::SkillLevel(350) == 2 && CalyxGear::SkillLevel(MAX_int32) == 20 && CalyxGear::SkillLevel(-5) == 1);
	TestTrue(TEXT("And weapon mastery its own"), CalyxGear::MasteryXP(2) == 120 && CalyxGear::MasteryXP(20) == 45885);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxExperienceKillTest, "Calyx.Experience.MachineWorth", CalyxExperienceTests::Flags)
bool FCalyxExperienceKillTest::RunTest(const FString&)
{
	using namespace CalyxExperience;
	using namespace CalyxExperienceTests;
	for (int32 Level = 1; Level <= 20; ++Level)
	{
		const TArray<FHunter> Equal = { Hunter(Level, INDEX_NONE, true) };
		TestEqual(FString::Printf(TEXT("Level %d pays 40 + 10 x level"), Level), Amounts(Hound(Level), Equal)[0], 40 + 10 * Level);
	}
	const TArray<FHunter> Six = { Hunter(6, INDEX_NONE, true) };
	FKill Kill = Hound(6);
	for (int32 Parts = 0; Parts <= 5; ++Parts)
	{
		Kill.Parts = Parts;
		TestEqual(FString::Printf(TEXT("%d broken parts"), Parts), Amounts(Kill, Six)[0], 100 + 10 * FMath::Min(Parts, 3));
	}
	Kill.Parts = 1;
	Kill.Weight = .8f;
	Kill.Tier = 3;
	TestEqual(TEXT("Weight, tier and parts multiply"), Amounts(Kill, Six)[0], 264);
	Kill.BossKills = BullKills;
	TestEqual(TEXT("A boss pays its set amount"), Amounts(Kill, Six)[0], 800);

	struct FTierPay { ECalTier Tier; float Kills; };
	for (const FTierPay& Row : { FTierPay{ ECalTier::Ordinary, 1.f }, { ECalTier::Corrupted, 1.5f }, { ECalTier::Alpha, 3.f }, { ECalTier::Apex, 4.f } })
		for (const ECalMachine Kind : { ECalMachine::Hound, ECalMachine::Fanear, ECalMachine::Sower })
		{
			// The way a real death is paid, from the tier a machine was placed with.
			const FKill Dead = Machine(Kind, Row.Tier, 6, 0);
			TestEqual(FString::Printf(TEXT("%s %s pays its tier"), CalyxMachines::Tier(Row.Tier).Name, CalyxMachines::Get(Kind).Name), Amounts(Dead, Six)[0],
				FMath::RoundToInt32(100 * CalyxMachines::Get(Kind).XpWeight * Row.Kills));
		}
	TestTrue(TEXT("A Sower is worth less than a Scrap-Hound"), CalyxMachines::Get(ECalMachine::Sower).XpWeight < CalyxMachines::Get(ECalMachine::Hound).XpWeight);

	struct FRow { int32 Gap; float Pays; bool bGrey; };
	for (const FRow& Row : { FRow{ 9, 1.2f, false }, { 2, 1.2f, false }, { 1, 1.1f, false }, { 0, 1.f, false }, { -1, 1.f, false }, { -2, .8f, true },
		{ -3, .55f, true }, { -4, .3f, true }, { -5, .1f, true }, { -19, .1f, true } })
	{
		const FString Name = FString::Printf(TEXT("A machine %d above"), Row.Gap);
		TestEqual(Name, GapScale(Row.Gap), Row.Pays);
		if (Row.Gap > 5 || Row.Gap < -10) continue;
		const FCalGain Gain = Share(Hound(8), TArray<FHunter>{ Hunter(8 - Row.Gap, INDEX_NONE, true) })[0];
		TestTrue(Name + TEXT(" pays that, and says so when it is less"), Gain.Amount == FMath::RoundToInt32(120 * Row.Pays) && Gain.bGrey == Row.bGrey && Gain.Level == 8);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxExperiencePartyTest, "Calyx.Experience.Parties", CalyxExperienceTests::Flags)
bool FCalyxExperiencePartyTest::RunTest(const FString&)
{
	using namespace CalyxExperience;
	using namespace CalyxExperienceTests;
	const int32 Shares[] = { 100, 85, 75, 70, 65, 65, 65 };
	for (int32 Size = 1; Size <= 7; ++Size)
	{
		TArray<FHunter> Party;
		for (int32 I = 0; I < Size; ++I) Party.Add(Hunter(6, 0, I == 0));
		const TArray<FCalGain> Gains = Share(Hound(6), Party);
		for (const FCalGain& Gain : Gains)
			TestTrue(FString::Printf(TEXT("%d near, everybody gets %d"), Size, Shares[Size - 1]), Gain.Amount == Shares[Size - 1] && Gain.Percent == Shares[Size - 1]);
	}
	TestTrue(TEXT("60 m is near, and further is not"), Amounts(Hound(6), { Hunter(6, 0, true), Hunter(6, 0, false, 60), Hunter(6, 0, false, 60.1) }) == TArray<int32>({ 85, 85, 0 }));
	TestTrue(TEXT("The highest level near the kill decides for all"), Amounts(Hound(6), { Hunter(6, 0, true), Hunter(10, 0, false) }) == TArray<int32>({ 26, 26 })); // 100 x 30% x 85%
	TestTrue(TEXT("A high friend out of range does not"), Amounts(Hound(6), { Hunter(6, 0, true), Hunter(10, 0, false, 90) }) == TArray<int32>({ 100, 0 }));
	TestTrue(TEXT("Unless they struck it and left"), Amounts(Hound(6), { Hunter(6, 0, true), Hunter(10, 0, true, 90) }) == TArray<int32>({ 26, 26 }));
	TestTrue(TEXT("A low friend is paid on the high friend's scale"), Amounts(Hound(7), { Hunter(7, 0, true), Hunter(5, 0, false) }) == TArray<int32>({ 94, 94 })); // 110 x 85%
	TestTrue(TEXT("Somebody outside is paid alone, by their own level, and costs the party nothing"),
		Amounts(Hound(6), { Hunter(6, 0, true), Hunter(6, 0, false), Hunter(4, INDEX_NONE, true), Hunter(8, INDEX_NONE, true) }) == TArray<int32>({ 85, 85, 120, 80 }));
	TestTrue(TEXT("Standing by is worth nothing without a party that fought"),
		Amounts(Hound(6), { Hunter(6, 0, true), Hunter(6, INDEX_NONE, false), Hunter(6, 2, false), Hunter(6, 2, false) }) == TArray<int32>({ 100, 0, 0, 0 }));
	TestTrue(TEXT("Two parties share by themselves"), Amounts(Hound(6), { Hunter(6, 0, true), Hunter(6, 1, true), Hunter(6, 0, false), Hunter(6, 1, false), Hunter(6, 1, false) })
		== TArray<int32>({ 85, 75, 85, 75, 75 }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxExperienceSmallTest, "Calyx.Experience.JobsAndSmallSources", CalyxExperienceTests::Flags)
bool FCalyxExperienceSmallTest::RunTest(const FString&)
{
	using namespace CalyxExperience;
	if (!TestTrue(TEXT("The catalogue loads"), CalyxJobs::All().Num() > 0)) return false;
	for (const FCalJobDef& Def : CalyxJobs::All())
	{
		const float Kills = float(Def.RewardXP) / KillWorth(Def.Level);
		const bool bLast = Def.Id == 5;
		TestTrue(FString::Printf(TEXT("%s pays %.1f kills"), *Def.Title, Kills), Def.bRepeatable ? FMath::IsNearlyEqual(Kills, 3.f, .1f)
			: bLast ? FMath::IsNearlyEqual(Kills, 20.f, .1f) : Kills >= 6.f && Kills <= 10.f);
		TestEqual(TEXT("In full at its own level"), Job(Def, Def.Level).Amount, Def.RewardXP);
		TestEqual(TEXT("And no more to somebody who took it early"), Job(Def, 1).Amount, Def.RewardXP);
		TestEqual(TEXT("A tenth to somebody far above"), Job(Def, Def.Level + 5).Amount, FMath::RoundToInt32(Def.RewardXP * .1f));
		TestTrue(TEXT("Two levels above is the first step down"), Job(Def, Def.Level + 2).Amount == FMath::RoundToInt32(Def.RewardXP * .8f) && Job(Def, Def.Level + 2).bGrey);
	}
	for (const FCalRecipe& Each : CalyxCraft::Recipes())
	{
		const FCalGain Gain = Recipe(Each.Id);
		const int32 Worth = KillWorth(CalyxGear::Info(Each.Product).Level);
		TestTrue(TEXT("A first recipe is two kills, and then a tenth of one"), Gain.Amount == 2 * Worth && Gain.Again == FMath::RoundToInt32(Worth * .1f) && !Gain.Key.IsEmpty());
	}
	TestTrue(TEXT("Smith work is a tenth of a kill at the item's level"), Smith(TEXT("temper"), 1).Amount == 5 && Smith(TEXT("retune"), 16).Amount == 20 && Smith(TEXT("temper"), 16).Key.IsEmpty());
	TestTrue(TEXT("Gathering is a twentieth at the region's"), Gather(true).Amount == 4 && Gather(false).Amount == 4 && Gather(true).Source != Gather(false).Source);
	TestTrue(TEXT("The Relay is three kills, once"), Relay().Amount == 3 * KillWorth(ReachLevel) && !Relay().Key.IsEmpty() && Relay().Again == 0);
	TSet<FString> Keys;
	for (const FLandmark& Each : Landmarks())
	{
		const FCalGain Gain = Landmark(Each);
		TestTrue(TEXT("A landmark is two kills, once"), Gain.Amount == 2 * KillWorth(ReachLevel) && Gain.Again == 0 && Gain.What.StartsWith(TEXT("Found ")));
		Keys.Add(Gain.Key);
	}
	TestTrue(TEXT("Each has its own receipt"), Keys.Num() == Landmarks().Num() && Keys.Num() == 5);

	FCalProgress State = CalyxGear::Starter(TEXT("Oona"), FCalLook());
	SetLevel(State, 12);
	TestTrue(TEXT("Set level starts that level"), State.XP == CalyxGear::LevelXP(12) && CalyxGear::Level(State.XP) == 12);
	SetLevel(State, 99);
	TestTrue(TEXT("Nothing past the last level"), State.XP == CalyxGear::LevelXP(20) && Add(State, 50) == 0 && State.XP == CalyxGear::LevelXP(20));
	SetLevel(State, 1);
	TestTrue(TEXT("Never taken away"), Add(State, -50) == 0 && Add(State, 50) == 50 && State.XP == 50);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxExperienceRescaleTest, "Calyx.Experience.SaveUpgrade", CalyxExperienceTests::Flags)
bool FCalyxExperienceRescaleTest::RunTest(const FString&)
{
	using namespace CalyxExperienceTests;
	for (int32 XP = 0; XP <= 90000; XP += 7)
	{
		const int32 Level = CalyxGear::SkillLevel(XP), Now = CalyxExperience::FromFirstTable(XP);
		if (!TestEqual(TEXT("The level is kept"), CalyxGear::Level(Now), Level)) return false;
		if (Level == CalyxGear::MaxLevel) continue;
		const auto Share = [Level](const int32 At, int32 (*Table)(int32)) { return double(At - Table(Level)) / (Table(Level + 1) - Table(Level)); };
		if (!TestTrue(TEXT("And the share of the way"), FMath::IsNearlyEqual(Share(XP, &CalyxGear::SkillLevelXP), Share(Now, &CalyxGear::LevelXP), 1.0 / 500))) return false;
	}

	FTempSave Temp;
	FCalSaveResult Last;
	auto Receive = [&Last](FCalSaveResult Result) { Last = MoveTemp(Result); };
	const FGuid Session = FGuid::NewGuid();
	FCalProgress First = CalyxGear::Starter(TEXT("Edda"), FCalLook());
	First.ForgingXP = 1000;
	{
		FCalyxProfileStore Store(Temp.Path);
		Store.Open(1, Session, Receive);
		Store.Create(1, Session, First, Receive);
		Store.Commit(1, Session, First, TEXT("craft"), TEXT("craft:2:1"), Receive);
		Store.Close(1, Session);
		Store.Flush();
	}
	// Level 3 on the first table and two fifths of the way to 4: 875 + 0.4 x 750.
	if (!TestTrue(TEXT("Put version 6 back, with a fault in the way"), Temp.Run(TEXT("UPDATE characters SET xp = 1175, level = 3;"))
		&& Temp.Run(TEXT("CREATE TRIGGER fault BEFORE INSERT ON audit_log BEGIN SELECT RAISE(ABORT, 'fault'); END;"))
		&& Temp.Run(TEXT("PRAGMA user_version = 6;")))) return false;
	AddExpectedMessage(TEXT("FCalyxProfileStore schema initialization failed"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0, false);
	{
		FCalyxProfileStore Store(Temp.Path);
		Store.Open(1, FGuid::NewGuid(), Receive);
		Store.Flush();
		TestFalse(TEXT("An upgrade that fails does not open the save"), Last.bOk);
	}
	TestTrue(TEXT("And leaves version 6 as it was"), Temp.Ask(TEXT("PRAGMA user_version;")) == TEXT("6") && Temp.Ask(TEXT("SELECT xp FROM characters;")) == TEXT("1175"));
	if (!TestTrue(TEXT("Clear the fault"), Temp.Run(TEXT("DROP TRIGGER fault;")))) return false;
	for (int32 Visit = 0; Visit < 2; ++Visit)
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Again = FGuid::NewGuid();
		Store.Open(1, Again, Receive);
		Store.Flush();
		if (!TestTrue(TEXT("It opens, once upgraded and then as it is"), Last.bOk && Last.State.XP == 1650 + 710 && CalyxGear::Level(Last.State.XP) == 3)) return false;
		TestEqual(TEXT("Craft skills are not touched"), Last.State.ForgingXP, 1000);
		Store.Close(1, Again);
		Store.Flush();
	}
	TestEqual(TEXT("Version 7"), Temp.Ask(TEXT("PRAGMA user_version;")), FString(TEXT("7")));
	TestTrue(TEXT("The copy has the old totals"), Temp.Ask(TEXT("SELECT xp FROM characters;"), TEXT(".pre-v7.bak.sqlite")) == TEXT("1175"));
	TestEqual(TEXT("One line in the log"), Temp.Ask(TEXT("SELECT group_concat(summary) FROM audit_log WHERE action = 'experience_rescale';")), FString(TEXT("xp:1175:2360")));
	TestEqual(TEXT("What was made before is not a first time"), Temp.Ask(TEXT("SELECT group_concat(grant_key) FROM grant_receipts WHERE action = 'gain';")), FString(TEXT("recipe:2")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxExperienceSaveTest, "Calyx.Experience.PaidOnce", CalyxExperienceTests::Flags)
bool FCalyxExperienceSaveTest::RunTest(const FString&)
{
	using namespace CalyxExperience;
	using namespace CalyxExperienceTests;
	FTempSave Temp;
	FCalSaveResult Last;
	auto Receive = [&Last](FCalSaveResult Result) { Last = MoveTemp(Result); };
	FGuid One = FGuid::NewGuid();
	const FGuid Two = FGuid::NewGuid();
	FCalyxProfileStore Store(Temp.Path);
	Store.Open(1, One, Receive);
	Store.Create(1, One, CalyxGear::Starter(TEXT("Alva"), FCalLook()), Receive);
	Store.Flush();
	FCalProgress Alva = Last.State;
	Store.Open(2, Two, Receive);
	Store.Create(2, Two, CalyxGear::Starter(TEXT("Birk"), FCalLook()), Receive);
	Store.Flush();
	if (!TestTrue(TEXT("Two Seekers"), Last.bOk)) return false;
	const FCalProgress Birk = Last.State;
	const auto Save = [&](const int32 Slot, const FCalProgress& From, const TCHAR* Action, const FString& Key, const TArray<FCalGain>& Gains)
	{
		Store.Commit(Slot, Slot == 1 ? One : Two, From, Action, Key, Receive, FString(), FCalTownGift(), Gains);
		Store.Flush();
		return Last.bOk;
	};
	const TArray<FCalGain> Kill = Share(Hound(2), TArray<FHunter>{ Hunter(1, 0, true), Hunter(1, 0, false) }); // 60 x 110% x 85%
	if (!TestTrue(TEXT("The kill pays"), Save(1, Alva, TEXT("experience"), FString(), { Kill[0] }) && Last.bGainsDone && Last.State.XP == 56 && Last.Paid.Num() == 1)) return false;
	Alva = Last.State;
	TestEqual(TEXT("And the log says what, at which levels and how much"), Temp.Ask(TEXT("SELECT summary FROM audit_log WHERE action = 'experience';")),
		FString(TEXT("xp:0:56 gain:kill.hound:2:1:56")));
	TestTrue(TEXT("Asked again, it pays nothing and writes nothing"), Save(1, Alva, TEXT("experience"), FString(), { Kill[0] }) && Last.bDuplicate && Last.bGainsDone
		&& Last.Paid.IsEmpty() && Last.State == Alva && Temp.Ask(TEXT("SELECT COUNT(*) FROM audit_log WHERE action = 'experience';")) == TEXT("1"));
	TestTrue(TEXT("The friend has a receipt of their own"), Save(2, Birk, TEXT("experience"), FString(), { Kill[1] }) && Last.State.XP == 56);

	// The same death rides along with something else that is being saved: the rest goes through, the payment does not.
	FCalProgress P = Alva;
	FString Error;
	TestTrue(TEXT("Claim the wreck"), CalyxGear::Award(P, TEXT("hound"), 0, ECalyxWeapon::Spear, Error));
	TestEqual(TEXT("A wreck holds no experience"), P.XP, Alva.XP);
	if (!TestTrue(TEXT("The claim is saved, with a second kill and the first one again"), Save(1, P, TEXT("award"), TEXT("LIFE"),
		{ Kill[0], [&] { FCalGain Next = Kill[0]; Next.Key = TEXT("kill:NEXT"); return Next; }() }) && Last.State.XP == 112 && Last.Paid.Num() == 1 && Last.State.Shards == P.Shards)) return false;
	Alva = Last.State;
	TestTrue(TEXT("A replayed claim pays nothing it carries"), Save(1, P, TEXT("award"), TEXT("LIFE"), { [&] { FCalGain Next = Kill[0]; Next.Key = TEXT("kill:THIRD"); return Next; }() })
		&& Last.bDuplicate && !Last.bGainsDone && Last.State == Alva);

	P = Alva;
	P.XP += 500;
	TestTrue(TEXT("Nothing but a gain adds experience"), Save(1, P, TEXT("style"), FString(), {}) && Last.State.XP == Alva.XP);
	Alva = Last.State;
	P = Alva;
	P.XP = 0;
	TestTrue(TEXT("And nothing takes it away"), Save(1, P, TEXT("style"), FString(), {}) && Last.State.XP == Alva.XP);
	Alva = Last.State;

	// First times.
	const FCalGain Brew = Recipe(1);
	TestTrue(TEXT("The first salve pays two kills"), Save(1, Alva, TEXT("craft"), TEXT("craft:1:a"), { Brew }) && Last.Paid.Num() == 1 && Last.Paid[0].Amount == 100);
	Alva = Last.State;
	TestTrue(TEXT("The next a tenth of one"), Save(1, Alva, TEXT("craft"), TEXT("craft:1:b"), { Brew }) && Last.Paid.Num() == 1 && Last.Paid[0].Amount == 5);
	Alva = Last.State;
	TestTrue(TEXT("The same press again nothing"), Save(1, Alva, TEXT("craft"), TEXT("craft:1:b"), { Brew }) && Last.bDuplicate && Last.State == Alva);
	TestTrue(TEXT("Brewing without a receipt is refused"), !Save(1, Alva, TEXT("style"), FString(), { Brew }));
	TestTrue(TEXT("So is a gain without one of its own"), !Save(1, Alva, TEXT("style"), FString(), { Gather(true) }));
	TestTrue(TEXT("Gathering and smith work use the receipt of the work"), Save(1, Alva, TEXT("gather"), TEXT("gather:1:a"), { Gather(true) }) && Last.State.XP == Alva.XP + 4);
	Alva = Last.State;
	TestTrue(TEXT("Temper"), Save(1, Alva, TEXT("temper"), TEXT("temper:a"), { Smith(TEXT("temper"), 6) }) && Last.State.XP == Alva.XP + 10);
	Alva = Last.State;
	for (const FCalGain& Find : { Landmark(Landmarks()[0]), Relay() })
	{
		TestTrue(TEXT("A find pays the first time"), Save(1, Alva, TEXT("experience"), FString(), { Find }) && Last.State.XP == Alva.XP + Find.Amount);
		Alva = Last.State;
		TestTrue(TEXT("And never again"), Save(1, Alva, TEXT("experience"), FString(), { Find }) && Last.State == Alva && Last.Paid.IsEmpty());
	}
	Store.Close(1, One);
	One = FGuid::NewGuid();
	Store.Open(1, One, Receive);
	Store.Flush();
	TestTrue(TEXT("All of it is there after coming back"), Last.bOk && Last.State == Alva);
	TestTrue(TEXT("Finds are remembered by the save"), Save(1, Alva, TEXT("experience"), FString(), { Landmark(Landmarks()[0]) }) && Last.State == Alva);

	const FCalJobDef* Road = CalyxJobs::Find(1);
	if (!TestNotNull(TEXT("A job"), Road)) return false;
	TestTrue(TEXT("A turn-in pays with its receipt"), Save(1, Alva, TEXT("job_turnin"), TEXT("job:1:1"), { Job(*Road, 1) }) && Last.State.XP == Alva.XP + Road->RewardXP);
	Alva = Last.State;
	TestTrue(TEXT("Once"), Save(1, Alva, TEXT("job_turnin"), TEXT("job:1:1"), { Job(*Road, 1) }) && Last.State == Alva);
	TestTrue(TEXT("The log never holds an unexplained change"), Temp.Ask(TEXT("SELECT COUNT(*) FROM audit_log WHERE summary LIKE 'xp:%' AND summary NOT LIKE '%gain:%';")) == TEXT("0"));

	P = Alva;
	SetLevel(P, 20);
	TestTrue(TEXT("The debug menu may set a level"), Save(1, P, TEXT("debug_menu"), TEXT("debug:1"), {}) && CalyxGear::Level(Last.State.XP) == 20);
	Alva = Last.State;
	TestTrue(TEXT("At the last level nothing is added"), Save(1, Alva, TEXT("gather"), TEXT("gather:1:z"), { Gather(true) }) && Last.State.XP == Alva.XP && Last.Paid.IsEmpty());
	Store.Close(1, One);
	Store.Close(2, Two);
	Store.Flush();
	return true;
}

#endif
