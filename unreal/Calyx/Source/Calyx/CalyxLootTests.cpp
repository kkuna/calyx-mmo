#include "CalyxGear.h"
#include "BellowBullRules.h"
#include "CalyxHuntCredit.h"
#include "CalyxJobs.h"
#include "CalyxMachineData.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxLootRollTest, "Calyx.Loot.Rolls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCalyxLootRollTest::RunTest(const FString&)
{
	const FCalProgress Fresh = CalyxGear::Starter(TEXT("Loot Tester"), FCalLook());
	FString Error;
	struct FMachine { const TCHAR* Kind; int32 Level; double CommonMin, CommonMax, EpicMin, EpicMax; };
	for (const FMachine& Machine : { FMachine{ TEXT("hound"), CalyxMachines::Get(ECalMachine::Hound).Level, .50, .66, .01, .035 }, FMachine{ TEXT("bellow_bull"), BellowBullRules::BossLevel, 0., 0., .07, .13 } })
	{
		int32 Found[4] = {}, Total = 0;
		TSet<FString> Titles;
		for (int32 Seed = 1; Seed <= 4000; ++Seed)
		{
			FCalProgress P = Fresh;
			if (!TestTrue(TEXT("Claim succeeds"), CalyxGear::Award(P, Machine.Kind, 0, ECalyxWeapon::Spear, Seed, Error))) return false;
			FCalProgress Again = Fresh;
			CalyxGear::Award(Again, Machine.Kind, 0, ECalyxWeapon::Spear, Seed, Error);
			if (!TestEqual(TEXT("Same seed, same shards"), P.Shards, Again.Shards)) return false;
			int32 Signature = 0;
			for (const FCalItemRow& Row : P.Items)
			{
				if (Row.ItemLevel == 0) continue;
				if (!TestEqual(TEXT("With no level given it is the species' own"), CalyxGear::ItemLevel(Row), Machine.Level)) return false;
				if (Signature++ == 0) continue;
				++Found[int32(CalyxGear::Quality(Row))];
				++Total;
				Titles.Add(CalyxGear::Title(Row));
				if (!TestEqual(TEXT("One bonus per step of quality"), Row.Affixes.Num(), int32(Row.Quality))) return false;
			}
		}
		const double Common = double(Found[0]) / Total, Epic = double(Found[3]) / Total;
		AddInfo(FString::Printf(TEXT("%s: %d drops, %.1f%% common, %.1f%% uncommon, %.1f%% rare, %.1f%% epic, %d names"), Machine.Kind, Total,
			100. * Common, 100. * Found[1] / Total, 100. * Found[2] / Total, 100. * Epic, Titles.Num()));
		TestTrue(TEXT("Common share"), Common >= Machine.CommonMin && Common <= Machine.CommonMax);
		TestTrue(TEXT("Epic share"), Epic >= Machine.EpicMin && Epic <= Machine.EpicMax);
		TestTrue(TEXT("Drops vary"), Titles.Num() > 20);
	}
	FRandomStream Dice(7);
	double Last = 0.;
	for (const ECalRarity Quality : { ECalRarity::Common, ECalRarity::Uncommon, ECalRarity::Rare, ECalRarity::Epic })
	{
		const double Armor = CalyxGear::Armor(CalyxGear::Roll(ECalItem::FoundryCuirass, 10, Quality, Dice));
		TestTrue(TEXT("Better quality has more armor"), Armor > Last);
		Last = Armor;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxLootSpendTest, "Calyx.Loot.Spending",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCalyxLootSpendTest::RunTest(const FString&)
{
	FString Error;
	FRandomStream Dice(11);
	FCalProgress P = CalyxGear::Starter(TEXT("Shard Tester"), FCalLook());
	FCalItemRow Spear = CalyxGear::Roll(ECalItem::ArcSpear, 3, ECalRarity::Rare, Dice);
	Spear.Id = FGuid::NewGuid();
	P.Items.Add(Spear);
	if (!TestTrue(TEXT("A rolled drop is a valid save"), CalyxGear::IsValid(P))) return false;

	const int32 PowerBefore = CalyxGear::Stats(P, ECalyxWeapon::Spear).Power;
	TestTrue(TEXT("A better spear replaces the old one in the field"), CalyxGear::Equip(P, Spear.Id, true, Error));
	TestTrue(TEXT("It hits harder"), CalyxGear::Stats(P, ECalyxWeapon::Spear).Power > PowerBefore);
	TestTrue(TEXT("It is the one in hand"), CalyxGear::Worn(P, ECalSlot::Primary)->Id == Spear.Id);
	TestFalse(TEXT("Worn gear can't be scrapped"), CalyxGear::Scrap(P, Spear.Id, Error));

	const FCalItemRow* Old = P.Items.FindByPredicate([](const FCalItemRow& Row) { return Row.Kind == ECalItem::ArcSpear && Row.Equipped == ECalSlot::None; });
	if (!TestNotNull(TEXT("The old spear is in the bag"), Old)) return false;
	TestEqual(TEXT("Free armory weapons are worth nothing"), CalyxGear::ScrapValue(*Old).Shards, 0);
	const FGuid OldId = Old->Id;
	TestTrue(TEXT("It can still be cleared out"), CalyxGear::Scrap(P, OldId, Error) && P.Shards == 0 && !CalyxGear::Find(P, OldId));

	FCalProgress Poor = P;
	TestFalse(TEXT("Tempering costs something"), CalyxGear::Temper(Poor, Spear.Id, Error));
	TestTrue(TEXT("A refusal changes nothing"), Poor == P);
	P.Shards = 5000;
	P.Salvage = 50;
	TestFalse(TEXT("Level 1 can't wear item level 4"), CalyxGear::Temper(P, Spear.Id, Error));
	P.XP = CalyxGear::LevelXP(5);
	const CalyxGear::FPrice Price = CalyxGear::TemperPrice(*CalyxGear::Find(P, Spear.Id));
	const CalyxGear::FTemperStep Shown = CalyxGear::TemperStep(*CalyxGear::Find(P, Spear.Id));
	TestTrue(TEXT("Temper"), CalyxGear::Temper(P, Spear.Id, Error));
	TestTrue(TEXT("It did what the preview said"), Shown.Level == 4 && Shown.PowerThen == CalyxGear::Power(*CalyxGear::Find(P, Spear.Id))
		&& Shown.ArmorThen == CalyxGear::Armor(*CalyxGear::Find(P, Spear.Id)));
	TestTrue(TEXT("Charged once"), P.Shards == 5000 - Price.Shards && P.Salvage == 50 - Price.Salvage
		&& CalyxGear::ItemLevel(*CalyxGear::Find(P, Spear.Id)) == 4);
	const TArray<FCalAffix> Bonus = CalyxGear::Find(P, Spear.Id)->Affixes;
	TestTrue(TEXT("Retune"), CalyxGear::Retune(P, Spear.Id, 99, Error));
	TestTrue(TEXT("New bonuses are offered, the old ones are still on it"), CalyxGear::Find(P, Spear.Id)->Affixes == Bonus
		&& CalyxGear::Find(P, Spear.Id)->Pending != Bonus && CalyxGear::Find(P, Spear.Id)->Pending.Num() == 2);
	TestTrue(TEXT("Take the new ones"), CalyxGear::Choose(P, Spear.Id, true, Error) && CalyxGear::Find(P, Spear.Id)->Affixes != Bonus);

	// No item may ever be worth more as scrap than it cost to improve or buy.
	for (int32 Level = 1; Level < CalyxGear::MaxItemLevel; ++Level)
		for (int32 Quality = 0; Quality < 4; ++Quality)
		{
			FCalItemRow Low = CalyxGear::Roll(ECalItem::ReedCrown, Level, ECalRarity(Quality), Dice), High = Low;
			const CalyxGear::FTemperStep Step = CalyxGear::TemperStep(Low);
			if (!Step.Grows()) continue;
			High.ItemLevel = uint8(Step.Level);
			if (!TestTrue(TEXT("Temper then scrap loses shards"), CalyxGear::ScrapValue(High).Shards - CalyxGear::ScrapValue(Low).Shards < Step.Price.Shards)) return false;
		}

	const TArray<CalyxGear::FShelfItem> Shelf = CalyxGear::Shelf(P);
	if (!TestEqual(TEXT("Nell has four pieces"), Shelf.Num(), CalyxGear::ShelfSize)) return false;
	for (int32 i = 0; i < Shelf.Num(); ++i)
	{
		TestTrue(TEXT("Everything for sale can be worn"), CalyxGear::RequiredLevel(Shelf[i].Row) <= CalyxGear::Level(P.XP));
		TestTrue(TEXT("Buying to scrap loses shards"), CalyxGear::ScrapValue(Shelf[i].Row).Shards < Shelf[i].Price.Shards);
	}
	TestFalse(TEXT("A stale offer is refused"), CalyxGear::Buy(P, 0, FGuid::NewGuid(), Error));
	const int32 Had = P.Shards;
	TestTrue(TEXT("Buy"), CalyxGear::Buy(P, 1, Shelf[1].Row.Id, Error));
	TestEqual(TEXT("Paid the price"), P.Shards, Had - Shelf[1].Price.Shards);
	TestFalse(TEXT("Only one of each"), CalyxGear::Buy(P, 1, Shelf[1].Row.Id, Error));
	TestTrue(TEXT("The shelf shows it sold"), CalyxGear::Shelf(P)[1].bSold);

	FCalProgress Bad = P;
	Bad.Items.Last().Affixes.Add({ ECalAffix::Might, 5000 });
	TestFalse(TEXT("An impossible bonus is rejected"), CalyxGear::IsValid(Bad));
	return CalyxGear::IsValid(P);
}

// A retune is paid for first, shows both sets of bonus stats, and holds up everything else until one is kept.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxRetuneTest, "Calyx.Loot.Retune",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxRetuneTest::RunTest(const FString& Parameters)
{
	FString Error;
	FRandomStream Dice(23);
	FCalProgress Start = CalyxGear::Starter(TEXT("Retune Tester"), FCalLook());
	Start.XP = CalyxGear::LevelXP(10);
	FGuid Ids[4];
	for (int32 Quality = 0; Quality < 4; ++Quality)
	{
		FCalItemRow Row = CalyxGear::Roll(ECalItem::ForgeVisor, 9, ECalRarity(Quality), Dice);
		Row.Id = Ids[Quality] = FGuid::NewGuid();
		Start.Items.Add(Row);
	}
	const auto Row = [](const FCalProgress& P, const FGuid& Id) -> const FCalItemRow& { return *CalyxGear::Find(P, Id); };

	// No look at a roll without the whole price.
	for (int32 Quality = 1; Quality < 4; ++Quality)
		for (const bool bHold : { false, true })
		{
			const CalyxGear::FPrice Price = CalyxGear::RetunePrice(Row(Start, Ids[Quality]), bHold), Plain = CalyxGear::RetunePrice(Row(Start, Ids[Quality]));
			TestTrue(TEXT("Holding a stat costs double"), Price.Shards == Plain.Shards * (bHold ? 2 : 1) && Price.Salvage == Plain.Salvage * (bHold ? 2 : 1));
			const ECalAffix Hold = bHold ? Row(Start, Ids[Quality]).Affixes[0].Stat : ECalAffix::None;
			FCalProgress P = Start;
			P.Shards = Price.Shards - 1;
			P.Salvage = Price.Salvage;
			const FCalProgress Short = P;
			TestTrue(TEXT("One shard short shows nothing"), !CalyxGear::Retune(P, Ids[Quality], 5, Error, Hold) && P == Short);
			P.Shards = Price.Shards;
			const bool bAllowed = !bHold || Quality > 1;
			TestEqual(TEXT("Only a piece with two or more can hold one"), CalyxGear::Retune(P, Ids[Quality], 5, Error, Hold), bAllowed);
			if (bAllowed) TestTrue(TEXT("The price is taken at once"), P.Shards == 0 && P.Salvage == 0 && Row(P, Ids[Quality]).Pending.Num() == Quality);
		}

	FCalProgress Rich = Start;
	Rich.Shards = 100000;
	Rich.Salvage = 1000;
	FCalProgress P = Rich;
	TestTrue(TEXT("A common piece has nothing to retune"), !CalyxGear::Retune(P, Ids[0], 5, Error) && P == Rich);
	TestTrue(TEXT("There is nothing to choose before a retune"), !CalyxGear::Choose(P, Ids[3], true, Error) && P == Rich);

	// While a choice waits.
	const FGuid Id = Ids[3];
	if (!TestTrue(TEXT("Retune"), CalyxGear::Retune(P, Id, 5, Error))) return false;
	const FCalProgress Waiting = P;
	TestTrue(TEXT("It wears its old stats until then"), Row(P, Id).Affixes == Row(Rich, Id).Affixes && CalyxGear::IsValid(P));
	TestTrue(TEXT("It can't be retuned again"), !CalyxGear::Retune(P, Id, 6, Error) && P == Waiting);
	TestTrue(TEXT("Or tempered"), !CalyxGear::Temper(P, Id, Error) && P == Waiting);
	TestTrue(TEXT("Or scrapped"), !CalyxGear::Scrap(P, Id, Error) && P == Waiting);
	TestTrue(TEXT("Another piece can be worked on"), CalyxGear::Temper(P, Ids[2], Error) && Row(P, Id).Pending == Row(Waiting, Id).Pending);
	P = Waiting;
	TestTrue(TEXT("It can be worn"), CalyxGear::Equip(P, Id, true, Error) && Row(P, Id).Pending == Row(Waiting, Id).Pending);
	TestTrue(TEXT("And still settled"), CalyxGear::Choose(P, Id, true, Error) && Row(P, Id).Affixes == Row(Waiting, Id).Pending);

	// Either way it costs nothing more, and only the bonus stats differ.
	for (const bool bNew : { false, true })
	{
		P = Waiting;
		TestTrue(TEXT("Choose"), CalyxGear::Choose(P, Id, bNew, Error));
		FCalProgress Want = Waiting;
		FCalItemRow& Piece = *Want.Items.FindByPredicate([&Id](const FCalItemRow& It) { return It.Id == Id; });
		if (bNew) Piece.Affixes = Piece.Pending;
		Piece.Pending.Reset();
		TestTrue(TEXT("The choice is all that changes"), P == Want && CalyxGear::IsValid(P));
		const FCalProgress Settled = P;
		TestTrue(TEXT("It is made once"), !CalyxGear::Choose(P, Id, !bNew, Error) && P == Settled);
	}

	// A held stat stays as it is, in its place, and never comes twice.
	TestTrue(TEXT("A stat the piece does not have can't be held"), [&]
	{
		for (int32 Stat = 1; Stat < int32(ECalAffix::Count); ++Stat)
		{
			const ECalAffix Hold = ECalAffix(Stat);
			if (Row(Rich, Id).Affixes.ContainsByPredicate([Hold](const FCalAffix& It) { return It.Stat == Hold; })) continue;
			FCalProgress Try = Rich;
			if (CalyxGear::Retune(Try, Id, 5, Error, Hold) || !(Try == Rich)) return false;
		}
		return true;
	}());
	for (int32 Seed = 0; Seed < 200; ++Seed)
	{
		const int32 At = Seed % 3;
		P = Rich;
		const FCalAffix Held = Row(P, Id).Affixes[At];
		if (!CalyxGear::Retune(P, Id, Seed, Error, Held.Stat)) return TestTrue(TEXT("Hold: ") + Error, false);
		const TArray<FCalAffix>& New = Row(P, Id).Pending;
		TSet<ECalAffix> Kinds;
		for (const FCalAffix& It : New) Kinds.Add(It.Stat);
		if (!TestTrue(TEXT("The held stat is untouched and no stat comes twice"), New.Num() == 3 && New[At] == Held && Kinds.Num() == 3 && CalyxGear::IsValid(P))) return false;
	}
	return true;
}

namespace CalyxLootTestHelpers
{
	FGuid Give(FCalProgress& P, FCalItemRow Row)
	{
		Row.Id = FGuid::NewGuid();
		P.Items.Add(Row);
		return Row.Id;
	}

	FGuid GivePlain(FCalProgress& P, ECalItem Kind)
	{
		FCalItemRow Row;
		Row.Kind = Kind;
		return Give(P, Row);
	}

	// Same piece apart from its identity, which is new for every grant.
	bool SamePiece(FCalItemRow A, const FCalItemRow& B)
	{
		A.Id = B.Id;
		return A == B;
	}

	int32 CountOf(const FCalProgress& P, ECalItem Kind)
	{
		int32 Count = 0;
		for (const FCalItemRow& Row : P.Items) Count += Row.Kind == Kind;
		return Count;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxLootSignatureTest, "Calyx.Loot.SignatureOnce",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCalyxLootSignatureTest::RunTest(const FString&)
{
	using namespace CalyxLootTestHelpers;
	struct FFirst { const TCHAR* Machine; ECalItem Piece; };
	for (const FFirst& First : { FFirst{ TEXT("hound"), ECalItem::HoundMantle }, FFirst{ TEXT("fanear"), ECalItem::ForgeVisor },
		FFirst{ TEXT("sower"), ECalItem::FurnaceGreaves }, FFirst{ TEXT("bellow_bull"), ECalItem::BullGauntlets } })
	{
		FString Error;
		FCalProgress P = CalyxGear::Starter(TEXT("Sign Tester"), FCalLook());
		GivePlain(P, First.Piece); // Bought or found earlier. It must not stand in for the real one.
		if (!TestTrue(TEXT("First kill"), CalyxGear::Award(P, First.Machine, 0, ECalyxWeapon::Spear, 0, Error))) return false;
		TestEqual(TEXT("A copy does not block the first piece"), CountOf(P, First.Piece), 2);
		TestTrue(TEXT("It is remembered"), (P.Signatures & CalyxGear::SignatureBit(First.Piece)) != 0u);
		while (const FCalItemRow* Row = P.Items.FindByPredicate([&](const FCalItemRow& Item) { return Item.Kind == First.Piece; }))
		{
			const FGuid Id = Row->Id;
			if (!TestTrue(TEXT("Scrap it"), CalyxGear::Scrap(P, Id, Error))) return false;
		}
		TestTrue(TEXT("Second kill"), CalyxGear::Award(P, First.Machine, 0, ECalyxWeapon::Spear, 0, Error));
		TestEqual(TEXT("Scrapping does not bring it back"), CountOf(P, First.Piece), 0);
	}
	FCalProgress Bad = CalyxGear::Starter(TEXT("Sign Tester"), FCalLook());
	Bad.Signatures = CalyxGear::SignatureBit(ECalItem::ReedCrown);
	TestFalse(TEXT("Only signature pieces can be marked"), CalyxGear::IsValid(Bad));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxLootFullBagTest, "Calyx.Loot.FullBagRetry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCalyxLootFullBagTest::RunTest(const FString&)
{
	using namespace CalyxLootTestHelpers;
	FString Error;
	FCalProgress Roomy = CalyxGear::Starter(TEXT("Full Tester"), FCalLook());
	Roomy.Signatures = CalyxGear::AllSignatures;
	Roomy.XP = CalyxGear::LevelXP(5);
	FCalProgress Full = Roomy;
	FGuid Spare;
	while (CalyxGear::BagCount(Full) < CalyxGear::BagSize) Spare = GivePlain(Full, ECalItem::ReedCrown);

	int32 Refused = 0, Empty = 0;
	for (int32 i = 0; i < 100; ++i)
	{
		const int32 Seed = CalyxGear::LootSeed(FString::Printf(TEXT("wreck-%d"), i), Full.Name);
		if (!TestTrue(TEXT("A real claim never uses the plain path"), Seed > 0)) return false;
		FCalProgress Want = Roomy, P = Full;
		if (!TestTrue(TEXT("Claim with room"), CalyxGear::Award(Want, TEXT("hound"), 0, ECalyxWeapon::Spear, Seed, Error))) return false;
		if (Want.Items.Num() == Roomy.Items.Num())
		{
			++Empty;
			TestTrue(TEXT("Nothing to carry, nothing to refuse"), CalyxGear::Award(P, TEXT("hound"), 0, ECalyxWeapon::Spear, Seed, Error));
			continue;
		}
		++Refused;
		for (int32 Press = 0; Press < 3; ++Press)
		{
			if (!TestFalse(TEXT("A full bag refuses every press"), CalyxGear::Award(P, TEXT("hound"), 0, ECalyxWeapon::Spear, Seed, Error))
				|| !TestTrue(TEXT("With the same reason, and nothing lost"), Error == CalyxGear::LootNeedsSpace && P == Full)) return false;
		}
		if (!TestTrue(TEXT("Make room and claim"), CalyxGear::Scrap(P, Spare, Error)
			&& CalyxGear::Award(P, TEXT("hound"), 0, ECalyxWeapon::Spear, Seed, Error))) return false;
		if (!TestTrue(TEXT("It is the piece that was waiting"), SamePiece(P.Items.Last(), Want.Items.Last()) && P.Shards == Want.Shards)) return false;
	}
	TestTrue(TEXT("Both outcomes were seen"), Refused > 20 && Empty > 20);
	TestNotEqual(TEXT("Two Seekers roll apart"), CalyxGear::LootSeed(TEXT("wreck"), TEXT("Ana")), CalyxGear::LootSeed(TEXT("wreck"), TEXT("Ben")));

	// The wreck waits for the refused Seeker alone, for one fixed time, and keeps the weapon that decides the loot.
	FCalyxHuntCredit Credit;
	Credit.Participate(TEXT("a"));
	Credit.Participate(TEXT("b"), ECalyxWeapon::Bow);
	TestFalse(TEXT("Nobody is waiting"), Credit.IsHeld(10.));
	Credit.DeferredHold(TEXT("a"), ECalyxWeapon::Maul, 130.)();
	Credit.DeferredHold(TEXT("a"), ECalyxWeapon::Spear, 900.)();
	TestTrue(TEXT("Held for two minutes"), Credit.IsHeld(129.));
	TestFalse(TEXT("Pressing again does not extend it"), Credit.IsHeld(131.));
	TestTrue(TEXT("The weapon is settled"), Credit.EarnedWith(TEXT("a")) == TOptional<ECalyxWeapon>(ECalyxWeapon::Maul));
	TestTrue(TEXT("Claim"), Credit.Claim(TEXT("a")));
	TestFalse(TEXT("A claimed wreck is free to go"), Credit.IsHeld(20.));
	Credit.DeferredHold(TEXT("stranger"), ECalyxWeapon::Bow, 130.)();
	TestFalse(TEXT("A stranger cannot hold it"), Credit.IsHeld(20.));
	const TFunction<void()> Late = Credit.DeferredHold(TEXT("b"), ECalyxWeapon::Bow, 130.);
	Credit.Reset();
	Late();
	TestFalse(TEXT("A late refusal cannot hold the next life"), Credit.IsHeld(20.));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxLootWearableTest, "Calyx.Loot.BossAndLevels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCalyxLootWearableTest::RunTest(const FString&)
{
	FString Error;
	for (const TCHAR* Machine : { TEXT("hound"), TEXT("sower"), TEXT("fanear"), TEXT("bellow_bull") })
	{
		const bool bBull = FCString::Strcmp(Machine, TEXT("bellow_bull")) == 0;
		for (int32 Level = 1; Level <= CalyxGear::MaxLevel; ++Level)
			for (const int32 Above : { -6, -1, 0, 1, 2, 5 })
			for (const uint32 Given : { 0u, CalyxGear::AllSignatures })
				for (int32 Seed = 1; Seed <= 24; ++Seed)
				{
					const int32 MachineLevel = FMath::Clamp(Level + Above, 1, CalyxGear::MaxLevel);
					FCalProgress P = CalyxGear::Starter(TEXT("Level Tester"), FCalLook());
					P.XP = CalyxGear::LevelXP(Level);
					P.Signatures = Given;
					const int32 Before = P.Items.Num();
					if (!TestTrue(TEXT("Claim"), CalyxGear::Award(P, Machine, uint8(Seed & 3), ECalyxWeapon::Spear, Seed, Error, MachineLevel))) return false;
					bool bRare = false;
					for (int32 i = Before; i < P.Items.Num(); ++i)
					{
						const FCalItemRow& Row = P.Items[i];
						if (!CalyxGear::IsGear(Row.Kind)) continue;
						bRare |= CalyxGear::Quality(Row) >= ECalRarity::Rare;
						if (!TestEqual(TEXT("A drop has its machine's level, not its finder's"), CalyxGear::ItemLevel(Row), MachineLevel)) return false;
						if (MachineLevel <= Level + 2 && !TestTrue(TEXT("From a machine up to two levels above, it can be worn now"), CalyxGear::RequiredLevel(Row) <= Level)) return false;
					}
					if (bBull && !TestTrue(TEXT("The Bull leaves something rare"), bRare)) return false;
				}
	}
	// The plain path follows the same rule: the level 2 Cuirass waits.
	FCalProgress P = CalyxGear::Starter(TEXT("Level Tester"), FCalLook());
	TestTrue(TEXT("Two Sowers at level 1"), CalyxGear::Award(P, TEXT("sower"), 0, ECalyxWeapon::Spear, 0, Error)
		&& CalyxGear::Award(P, TEXT("sower"), 0, ECalyxWeapon::Spear, 0, Error));
	TestFalse(TEXT("No Cuirass yet"), CalyxGear::Owns(P, ECalItem::FoundryCuirass));
	P.XP = CalyxGear::LevelXP(2);
	TestTrue(TEXT("It comes at level 2"), CalyxGear::Award(P, TEXT("sower"), 0, ECalyxWeapon::Spear, 0, Error)
		&& CalyxGear::Owns(P, ECalItem::FoundryCuirass));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxLootJobRewardTest, "Calyx.Loot.JobRewards",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCalyxLootJobRewardTest::RunTest(const FString&)
{
	using namespace CalyxLootTestHelpers;
	using V = ECalJobVerb;
	using S = ECalJobSite;
	FString Error;
	int32 Checked = 0;
	for (const FCalJobDef& Def : CalyxJobs::All())
	{
		if (Def.RewardGear == ECalRarity::Common) continue;
		++Checked;
		for (int32 i = 0; i < 26; ++i)
		{
			FCalProgress P = CalyxGear::Starter(FString::Printf(TEXT("Job Tester%c"), TCHAR('a' + i)), FCalLook());
			P.XP = CalyxGear::LevelXP(Def.MinLevel);
			FCalJobRun& Run = P.Journal.Jobs.AddDefaulted_GetRef();
			Run.Id = Def.Id;
			Run.Run = 1;
			Run.State = ECalJobState::Active;
			for (const FCalJobGoal& Goal : Def.Goals) Run.Counts.Add(Goal.Need);
			P.Journal.Discovered = CalyxJobs::FordRelay;
			const FCalProgress Ready = P;

			while (CalyxGear::BagCount(P) < CalyxGear::BagSize) GivePlain(P, ECalItem::ReedCrown);
			const FCalProgress Full = P;
			if (!TestFalse(TEXT("No room, no turn-in"), CalyxJobs::Act(P, V::TurnIn, Def.Giver, Def.Id, 1, Error))
				|| !TestTrue(TEXT("The job stays ready to hand in"), P == Full)) return false;
			P = Ready;
			if (!TestTrue(TEXT("Hand in"), CalyxJobs::Act(P, V::TurnIn, Def.Giver, Def.Id, 1, Error))) return false;
			const FCalItemRow& Piece = P.Items.Last();
			if (!TestTrue(TEXT("The promised quality"), P.Items.Num() == Ready.Items.Num() + 1 && Piece.Quality >= Def.RewardGear)
				|| !TestTrue(TEXT("Wearable when it is given"), CalyxGear::RequiredLevel(Piece) <= CalyxGear::Level(Ready.XP))) return false;
		}
	}
	TestTrue(TEXT("Some jobs give gear"), Checked > 0);

	// What is worn must not steer the reward: a good piece counts from the bag just the same.
	for (int32 Seed = 1; Seed <= 40; ++Seed)
	{
		FRandomStream Dice(Seed);
		FCalProgress Dressed = CalyxGear::Starter(TEXT("Job Tester"), FCalLook());
		for (FCalItemRow& Row : Dressed.Items)
			if (CalyxGear::IsGear(Row.Kind) && !CalyxGear::IsWeapon(Row.Kind))
			{
				Row.ItemLevel = uint8(Dice.RandRange(1, 12));
				Row.Quality = ECalRarity::Common;
			}
		FCalProgress Bare = Dressed;
		for (FCalItemRow& Row : Bare.Items)
			if (!CalyxGear::IsWeapon(Row.Kind)) Row.Equipped = ECalSlot::None;
		FRandomStream One(Seed * 7), Two(Seed * 7);
		if (!TestTrue(TEXT("Undressing changes nothing"), SamePiece(CalyxGear::RollReward(Dressed, ECalRarity::Rare, One), CalyxGear::RollReward(Bare, ECalRarity::Rare, Two)))) return false;
	}

	// Giving up and starting over brings the same piece. Job 6 opens from the start and is done once.
	TOptional<FCalItemRow> First;
	for (int32 Abandons = 0; Abandons < 4; ++Abandons)
	{
		FCalProgress P = CalyxGear::Starter(TEXT("Job Tester"), FCalLook());
		int32 Run = 0;
		for (; Run < Abandons; ++Run)
		{
			if (!TestTrue(TEXT("Accept, then give up"), CalyxJobs::Act(P, V::Accept, S::Lodge, 6, Run, Error)
				&& CalyxJobs::Act(P, V::Abandon, S::None, 6, Run + 1, Error))) return false;
		}
		if (!TestTrue(TEXT("Do the job"), CalyxJobs::Act(P, V::Accept, S::Lodge, 6, Run, Error)
			&& CalyxJobs::Act(P, V::Use, S::LostCart, 0, 0, Error) && CalyxJobs::Act(P, V::Use, S::WestDepot, 0, 0, Error)
			&& CalyxJobs::Act(P, V::TurnIn, S::Lodge, 6, Run + 1, Error))) return false;
		if (!First) First = P.Items.Last();
		else TestTrue(TEXT("The same piece every time"), SamePiece(P.Items.Last(), *First));
	}
	return true;
}

// One press of Temper always improves the piece, does what the preview said and costs what the levels it passes cost one by one.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxLootTemperPreviewTest, "Calyx.Loot.TemperPreview",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCalyxLootTemperPreviewTest::RunTest(const FString&)
{
	using namespace CalyxLootTestHelpers;
	FString Error;
	// The price of each single level as it has always been, written out again so that a change to the rule shows up here.
	auto LevelShards = [](int32 From, int32 Quality)
	{
		static constexpr float Scale[] = { 1.f, 1.5f, 2.2f, 3.5f };
		return FMath::RoundToInt(float(6 + 4 * From) * Scale[Quality]);
	};
	FCalProgress Base = CalyxGear::Starter(TEXT("Temper Tester"), FCalLook());
	Base.XP = CalyxGear::LevelXP(CalyxGear::MaxLevel);
	Base.Shards = 1000000;
	Base.Salvage = 10000;
	for (int32 Kind = 1; Kind < int32(ECalItem::Count); ++Kind)
	{
		if (!CalyxGear::IsGear(ECalItem(Kind))) continue;
		for (int32 Quality = 0; Quality < 4; ++Quality)
		{
			FCalItemRow Row;
			Row.Kind = ECalItem(Kind);
			Row.Quality = ECalRarity(Quality);
			int32 Longest = 0, Dearest = 0, Presses = 0;
			for (int32 Level = 1; Level <= CalyxGear::MaxItemLevel; ++Level)
			{
				Row.ItemLevel = uint8(Level);
				const int32 Was = CalyxGear::Armor(Row) + CalyxGear::Power(Row);
				FCalItemRow Next = Row;
				int32 Shards = 0, Salvage = 0;
				while (Next.ItemLevel < CalyxGear::MaxItemLevel && CalyxGear::Armor(Next) + CalyxGear::Power(Next) == Was)
				{
					Shards += LevelShards(Next.ItemLevel, Quality);
					Salvage += 1 + Next.ItemLevel / 5;
					++Next.ItemLevel;
				}
				const bool bGains = CalyxGear::Armor(Next) + CalyxGear::Power(Next) > Was;
				const CalyxGear::FTemperStep Step = CalyxGear::TemperStep(Row);
				FCalProgress P = Base;
				const FGuid Id = Give(P, Row);
				const FCalProgress Before = P;
				if (!bGains)
				{
					if (!TestTrue(TEXT("Nothing left to gain: no price, and it says so"), !Step.Grows() && Step.Price.Shards == 0 && Step.Price.Salvage == 0
						&& CalyxGear::TemperText(Step).Contains(TEXT("can't improve")))) return false;
					if (!TestTrue(TEXT("And nothing is taken"), !CalyxGear::Temper(P, Id, Error) && !Error.IsEmpty() && P == Before)) return false;
					continue;
				}
				if (!TestTrue(TEXT("It goes to the first level that helps"), Step.Level == Next.ItemLevel
					&& Step.ArmorThen == CalyxGear::Armor(Next) && Step.PowerThen == CalyxGear::Power(Next))) return false;
				if (!TestTrue(TEXT("It costs the levels it passes"), Step.Price.Shards == Shards && Step.Price.Salvage == Salvage)) return false;
				if (!TestTrue(TEXT("Temper"), CalyxGear::Temper(P, Id, Error))) return false;
				const FCalItemRow& Now = *CalyxGear::Find(P, Id);
				if (!TestTrue(TEXT("The result is the preview, for the price shown"), Now.ItemLevel == Step.Level && CalyxGear::Armor(Now) == Step.ArmorThen
					&& CalyxGear::Power(Now) == Step.PowerThen && P.Shards == Before.Shards - Shards && P.Salvage == Before.Salvage - Salvage)) return false;
				if (!TestEqual(TEXT("Smith practice counts every level"), P.ForgingXP, CalyxGear::AddSkillXP(Before.ForgingXP, 40 * (Step.Level - Level)))) return false;

				// One shard short of the sum is refused whole. Nobody gets part of the way.
				P = Before;
				P.Shards = Shards - 1;
				const FCalProgress Poor = P;
				if (!TestTrue(TEXT("Short of the price"), !CalyxGear::Temper(P, Id, Error) && P == Poor)) return false;
				Longest = FMath::Max(Longest, Step.Level - Level);
				Dearest = FMath::Max(Dearest, Shards);
			}
			for (Row.ItemLevel = 1; CalyxGear::TemperStep(Row).Grows(); ++Presses) Row.ItemLevel = uint8(CalyxGear::TemperStep(Row).Level);
			if (Quality == 0 || Quality == 2)
				AddInfo(FString::Printf(TEXT("TEMPER %s %s: %d presses from level 1 to %d, at most %d levels and %d shards in one"), CalyxGear::QualityName(ECalRarity(Quality)),
					CalyxGear::Info(ECalItem(Kind)).Name, Presses, int32(Row.ItemLevel), Longest, Dearest));
		}
	}

	// A jump may never carry a piece past what its owner can wear.
	FCalProgress Young = Base;
	Young.XP = 0;
	FCalItemRow Charm;
	Charm.Kind = ECalItem::ReedCharm;
	Charm.ItemLevel = 3;
	const FGuid Small = Give(Young, Charm);
	const FCalProgress Before = Young;
	TestTrue(TEXT("The level it lands on decides who may do it"), !CalyxGear::Temper(Young, Small, Error) && Error.StartsWith(TEXT("Reach level")) && Young == Before);
	return true;
}

// What a kill pays on average and what Nell charges, from the real rules. Printed for docs/02, so prices can be argued with numbers.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxLootIncomeTest, "Calyx.Loot.Income",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCalyxLootIncomeTest::RunTest(const FString&)
{
	FString Error;
	constexpr int32 Kills = 600;
	for (const int32 Level : { 1, 5, 10, 15, 20 })
	{
		FCalProgress Base = CalyxGear::Starter(TEXT("Income Tester"), FCalLook());
		Base.XP = CalyxGear::LevelXP(Level);
		Base.Signatures = CalyxGear::AllSignatures;
		for (const ECalItem Coil : { ECalItem::FocusCoil, ECalItem::TearCoil, ECalItem::FrostCoil, ECalItem::MendingCoil })
		{
			FCalItemRow& Row = Base.Items.AddDefaulted_GetRef();
			Row.Id = FGuid::NewGuid();
			Row.Kind = Coil;
		}
		double Hound = 0.;
		for (const TCHAR* Machine : { TEXT("sower"), TEXT("fanear"), TEXT("hound"), TEXT("bellow_bull") })
		{
			double Paid = 0., Scrapped = 0., Salvage = 0.;
			for (int32 Seed = 1; Seed <= Kills; ++Seed)
			{
				FCalProgress P = Base;
				if (!TestTrue(TEXT("Claim"), CalyxGear::Award(P, Machine, uint8(Seed % 2), ECalyxWeapon::Spear, Seed, Error, Level))) return false;
				Paid += P.Shards;
				Salvage += P.Salvage;
				for (int32 i = Base.Items.Num(); i < P.Items.Num(); ++i)
				{
					Scrapped += CalyxGear::ScrapValue(P.Items[i]).Shards;
					Salvage += CalyxGear::ScrapValue(P.Items[i]).Salvage;
				}
			}
			AddInfo(FString::Printf(TEXT("INCOME level %d %s: %.0f shards, %.0f more if every drop is scrapped, %.1f salvage"),
				Level, Machine, Paid / Kills, Scrapped / Kills, Salvage / Kills));
			if (FCString::Strcmp(Machine, TEXT("hound")) == 0) Hound = Paid / Kills;
			if (FCString::Strcmp(Machine, TEXT("bellow_bull")) == 0) TestTrue(TEXT("The Bull pays at least twice a Hound"), Paid / Kills > 2. * Hound);
		}
		FRandomStream Dice(3);
		int32 Temper[4], Passed[4], Retune[4];
		for (int32 Quality = 0; Quality < 4; ++Quality)
		{
			const FCalItemRow Row = CalyxGear::Roll(ECalItem::ReedCrown, Level, ECalRarity(Quality), Dice);
			const CalyxGear::FTemperStep Step = CalyxGear::TemperStep(Row);
			Temper[Quality] = Step.Price.Shards;
			Passed[Quality] = Step.Level - CalyxGear::ItemLevel(Row);
			Retune[Quality] = CalyxGear::RetunePrice(Row).Shards;
		}
		double Shelf = 0.;
		for (int32 Visit = 0; Visit < 100; ++Visit)
		{
			Base.SalvagingXP = Visit * CalyxGear::RestockXP;
			for (const CalyxGear::FShelfItem& Item : CalyxGear::Shelf(Base)) Shelf += Item.Price.Shards / 400.;
		}
		AddInfo(FString::Printf(TEXT("PRICES item level %d: temper %d/%d/%d/%d for %d/%d/%d/%d levels, retune -/%d/%d/%d, shelf piece %.0f on average"),
			Level, Temper[0], Temper[1], Temper[2], Temper[3], Passed[0], Passed[1], Passed[2], Passed[3], Retune[1], Retune[2], Retune[3], Shelf));
		TestTrue(TEXT("Each level of a fitting uncommon piece costs no more than a few Hounds"), Temper[1] < 4. * Hound * Passed[1]);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxLootWeaponChoiceTest, "Calyx.Loot.WeaponChoice",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCalyxLootWeaponChoiceTest::RunTest(const FString&)
{
	using namespace CalyxLootTestHelpers;
	FString Error;
	FCalProgress P = CalyxGear::Starter(TEXT("Arms Tester"), FCalLook());
	P.XP = CalyxGear::LevelXP(5);
	TestTrue(TEXT("A spear can replace a spear in the field"), CalyxGear::Wields(P, ECalItem::ArcSpear) && CalyxGear::Wields(P, ECalItem::HunterBow));
	TestFalse(TEXT("A maul cannot"), CalyxGear::Wields(P, ECalItem::ShockMaul));
	TestFalse(TEXT("Armor is not wielded"), CalyxGear::Wields(P, ECalItem::WeaverCoat));

	auto Maul = [](int32 Level, int32 Might, std::initializer_list<ECalItem> Coils)
	{
		FCalItemRow Row;
		Row.Kind = ECalItem::ShockMaul;
		Row.ItemLevel = uint8(Level);
		Row.Quality = ECalRarity::Uncommon;
		if (Might > 0) Row.Affixes.Add({ ECalAffix::Might, Might });
		Row.Coils = Coils;
		return Row;
	};
	const FGuid Plain = Give(P, Maul(3, 0, {}));
	const FGuid Mighty = Give(P, Maul(1, 20, {}));
	const FGuid TooHigh = Give(P, Maul(20, 20, {}));
	TestTrue(TEXT("Base power alone would mislead"), CalyxGear::Power(*CalyxGear::Find(P, Plain)) > CalyxGear::Power(*CalyxGear::Find(P, Mighty))
		&& CalyxGear::WeaponPower(*CalyxGear::Find(P, Plain)) < CalyxGear::WeaponPower(*CalyxGear::Find(P, Mighty)));
	auto Chosen = [&](const FCalProgress& From)
	{
		FCalProgress Next = From;
		return TestTrue(TEXT("Change weapon"), CalyxGear::SetWeapon(Next, ECalyxWeapon::Maul, false, Error)) ? CalyxGear::Worn(Next, ECalSlot::Primary)->Id : FGuid();
	};
	TestTrue(TEXT("Might counts, and a maul above this level is passed over"), Chosen(P) == Mighty && Chosen(P) != TooHigh);

	FCalProgress Coiled = P;
	Coiled.Items.RemoveAll([&](const FCalItemRow& Row) { return Row.Id == Mighty; });
	const FGuid WithCoil = Give(Coiled, Maul(3, 0, { ECalItem::FocusCoil }));
	TestTrue(TEXT("A coil breaks the tie"), Chosen(Coiled) == WithCoil);
	Coiled.Items.Swap(Coiled.Items.Num() - 1, Coiled.Items.IndexOfByPredicate([&](const FCalItemRow& Row) { return Row.Id == Plain; }));
	TestTrue(TEXT("In either order"), Chosen(Coiled) == WithCoil);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxLootShelfTest, "Calyx.Loot.Shelf",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCalyxLootShelfTest::RunTest(const FString&)
{
	FString Error;
	auto Ids = [](const FCalProgress& P)
	{
		TArray<FGuid> Out;
		for (const CalyxGear::FShelfItem& Item : CalyxGear::Shelf(P)) Out.Add(Item.Row.Id);
		return Out;
	};
	FCalProgress P = CalyxGear::Starter(TEXT("Shelf Tester"), FCalLook());
	P.Shards = 100000;
	TSet<FGuid> Seen;
	int32 Visits = 0;
	for (int32 Level = 1; Level <= CalyxGear::MaxLevel; ++Level)
		for (int32 Step = 0; Step < 10; ++Step)
		{
			P.XP = CalyxGear::LevelXP(Level);
			P.SalvagingXP = Step * CalyxGear::RestockXP;
			const TArray<FGuid> Now = Ids(P);
			++Visits;
			for (const CalyxGear::FShelfItem& Item : CalyxGear::Shelf(P))
			{
				Seen.Add(Item.Row.Id);
				if (!TestTrue(TEXT("Everything for sale can be worn"), CalyxGear::RequiredLevel(Item.Row) <= Level)) return false;
			}
			P.SalvagingXP += CalyxGear::RestockXP - 1;
			if (!TestTrue(TEXT("A few wrecks do not change the shelf"), Ids(P) == Now)) return false;
		}
	TestEqual(TEXT("No two visits share a piece"), Seen.Num(), Visits * CalyxGear::ShelfSize);

	FCalProgress Other = CalyxGear::Starter(TEXT("Other Tester"), FCalLook());
	Other.XP = P.XP;
	Other.SalvagingXP = P.SalvagingXP;
	TestTrue(TEXT("Two Seekers never share a piece"), Ids(Other)[0] != Ids(P)[0]);

	const CalyxGear::FShelfItem Item = CalyxGear::Shelf(P)[1];
	const int32 Before = P.Shards;
	TestTrue(TEXT("Buy and scrap"), CalyxGear::Buy(P, 1, Item.Row.Id, Error) && CalyxGear::Scrap(P, Item.Row.Id, Error) && P.Shards < Before);
	TestTrue(TEXT("It stays sold"), CalyxGear::Shelf(P)[1].bSold);
	TestFalse(TEXT("And cannot be bought again"), CalyxGear::Buy(P, 1, Item.Row.Id, Error));
	P.SalvagingXP += CalyxGear::RestockXP;
	TestTrue(TEXT("New stock, and the old purchase is forgotten"), CalyxGear::Buy(P, 0, CalyxGear::Shelf(P)[0].Row.Id, Error) && P.Bought.Num() == 1);
	return true;
}

#endif
