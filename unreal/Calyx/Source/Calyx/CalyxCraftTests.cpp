#include "CalyxCraft.h"
#include "CalyxGear.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace CalyxCraftTestHelpers
{
	FCalProgress Fresh()
	{
		return CalyxGear::Starter(TEXT("Sora"), FCalLook());
	}

	FGuid Put(FCalProgress& State, ECalItem Kind, int32 Quantity = 1)
	{
		FCalItemRow Row;
		Row.Id = FGuid::NewGuid();
		Row.Kind = Kind;
		Row.Quantity = Quantity;
		State.Items.Add(Row);
		return Row.Id;
	}

	void Drop(FCalProgress& State, ECalItem Kind)
	{
		State.Items.RemoveAll([Kind](const FCalItemRow& Row) { return Row.Kind == Kind; });
	}

	// Copper Guards do not stack, so they fill spaces without touching salves or Sunleaf.
	void Fill(FCalProgress& State)
	{
		while (CalyxGear::BagCount(State) < CalyxGear::BagSize)
		{
			Put(State, ECalItem::CopperGuards);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCraftRecipesTest,
	"Calyx.Craft.Recipes",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCraftRecipesTest::RunTest(const FString& Parameters)
{
	using namespace CalyxCraftTestHelpers;

	struct FExpected { int32 Id; ECalItem Product; int32 Shards, Salvage, Leaf, Brewing, Forging; };
	const FExpected Table[] =
	{
		{ 1, ECalItem::HealingSalve,   0,  0, 2, 50, 0 },
		{ 2, ECalItem::TearCoil,       20, 2, 0, 0,  75 },
		{ 3, ECalItem::FocusCoil,      35, 3, 0, 0,  90 },
		{ 4, ECalItem::FoundryCuirass, 65, 4, 0, 0,  150 },
	};
	TestEqual(TEXT("Five recipes"), CalyxCraft::Recipes().Num(), 5);

	for (const FExpected& Want : Table)
	{
		// Exactly the price, at the level the cuirass needs.
		FCalProgress State = Fresh();
		State.XP = CalyxGear::LevelXP(2);
		State.Shards = Want.Shards;
		State.Salvage = Want.Salvage;
		if (Want.Leaf > 0) Put(State, ECalItem::Sunleaf, Want.Leaf);
		const int32 Before = CalyxGear::ItemCount(State, Want.Product);
		const int32 Revision = State.Revision;

		FString Error;
		const FCalProgress Copy = State;
		TestTrue(FString::Printf(TEXT("Recipe %d can be made"), Want.Id), CalyxCraft::CanMake(State, Want.Id, Error));
		TestTrue(TEXT("CanMake changes nothing"), State == Copy);
		TestTrue(FString::Printf(TEXT("Recipe %d is made"), Want.Id), CalyxCraft::Make(State, Want.Id, Error));
		TestEqual(TEXT("One product"), CalyxGear::ItemCount(State, Want.Product), Before + 1);
		TestEqual(TEXT("Shards spent"), State.Shards, 0);
		TestEqual(TEXT("Salvage spent"), State.Salvage, 0);
		TestEqual(TEXT("Sunleaf spent"), CalyxCraft::LeafCount(State), 0);
		TestEqual(TEXT("Brewing XP"), State.BrewingXP, Want.Brewing);
		TestEqual(TEXT("Forging XP"), State.ForgingXP, Want.Forging);
		TestEqual(TEXT("Revision belongs to the caller"), State.Revision, Revision);
		TestTrue(TEXT("Result is valid"), CalyxGear::IsValid(State));

		// One short of each part of the price.
		for (int32 Part = 0; Part < 3; ++Part)
		{
			FCalProgress Short = Copy;
			if (Part == 0 && Want.Shards > 0) --Short.Shards;
			else if (Part == 1 && Want.Salvage > 0) --Short.Salvage;
			else if (Part == 2 && Want.Leaf > 0)
			{
				Drop(Short, ECalItem::Sunleaf);
				Put(Short, ECalItem::Sunleaf, Want.Leaf - 1);
			}
			else continue;
			const FCalProgress Kept = Short;
			TestFalse(FString::Printf(TEXT("Recipe %d refuses a short price"), Want.Id), CalyxCraft::Make(Short, Want.Id, Error));
			TestTrue(TEXT("Nothing spent"), Short == Kept);
			TestFalse(TEXT("Refusal is explained"), Error.IsEmpty());
		}
	}

	FCalProgress State = Fresh();
	FString Error;
	TestFalse(TEXT("Recipe 0 is unknown"), CalyxCraft::Make(State, 0, Error));
	TestFalse(TEXT("Recipe 6 is unknown"), CalyxCraft::CanMake(State, 6, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCraftLimitsTest,
	"Calyx.Craft.Limits",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCraftLimitsTest::RunTest(const FString& Parameters)
{
	using namespace CalyxCraftTestHelpers;

	FString Error;
	auto Refuses = [&](const TCHAR* What, FCalProgress State, int32 Id)
	{
		const FCalProgress Kept = State;
		TestTrue(FString::Printf(TEXT("%s: setup is valid"), What), CalyxGear::IsValid(State));
		TestFalse(FString::Printf(TEXT("%s: CanMake"), What), CalyxCraft::CanMake(State, Id, Error));
		TestFalse(FString::Printf(TEXT("%s: Make"), What), CalyxCraft::Make(State, Id, Error));
		TestTrue(FString::Printf(TEXT("%s: unchanged"), What), State == Kept);
	};

	FCalProgress Rich = Fresh();
	Rich.XP = CalyxGear::LevelXP(2);
	Rich.Shards = 500;
	Rich.Salvage = 50;

	FCalProgress Young = Rich;
	Young.XP = CalyxGear::LevelXP(2) - 1;
	Refuses(TEXT("Cuirass below level 2"), Young, 4);

	FCalProgress Owner = Rich;
	const FGuid Coil = Put(Owner, ECalItem::TearCoil);
	Refuses(TEXT("Coil in the bag"), Owner, 2);
	const FCalItemRow* Spear = CalyxGear::Worn(Owner, ECalSlot::Primary);
	if (!TestNotNull(TEXT("Starter spear"), Spear)) return false;
	const FGuid SpearId = Spear->Id;
	TestTrue(TEXT("Coil goes into the spear"), CalyxGear::Socket(Owner, SpearId, Coil, Error));
	Refuses(TEXT("Coil in a socket"), Owner, 2);

	FCalProgress Armored = Rich;
	const FGuid Cuirass = Put(Armored, ECalItem::FoundryCuirass);
	TestTrue(TEXT("Cuirass is worn"), CalyxGear::Equip(Armored, Cuirass, true, Error));
	Refuses(TEXT("Cuirass already worn"), Armored, 4);

	FCalProgress Full = Rich;
	Fill(Full);
	Refuses(TEXT("Gear with a full bag"), Full, 3);

	FCalProgress Stocked = Rich;
	Drop(Stocked, ECalItem::HealingSalve);
	Put(Stocked, ECalItem::HealingSalve, CalyxGear::MaxSalves);
	Put(Stocked, ECalItem::Sunleaf, 6);
	Refuses(TEXT("Ten salves"), Stocked, 1);

	// A full bag can still brew into an open stack, or into the space the last leaves leave behind.
	FCalProgress Stack = Rich;
	Put(Stack, ECalItem::Sunleaf, 6);
	Fill(Stack);
	TestTrue(TEXT("Brews into the open stack"), CalyxCraft::Make(Stack, 1, Error));
	TestEqual(TEXT("Four leaves left"), CalyxCraft::LeafCount(Stack), 4);

	FCalProgress Last = Rich;
	Drop(Last, ECalItem::HealingSalve);
	Put(Last, ECalItem::Sunleaf, 2);
	Fill(Last);
	TestTrue(TEXT("Brews into the freed space"), CalyxCraft::Make(Last, 1, Error));
	TestEqual(TEXT("Bag is still full"), CalyxGear::BagCount(Last), CalyxGear::BagSize);

	FCalProgress Blocked = Rich;
	Drop(Blocked, ECalItem::HealingSalve);
	Put(Blocked, ECalItem::Sunleaf, 3);
	Fill(Blocked);
	Refuses(TEXT("No stack and no freed space"), Blocked, 1);

	FCalProgress Master = Rich;
	Master.ForgingXP = CalyxGear::SkillLevelXP(CalyxGear::MaxLevel);
	TestTrue(TEXT("A master can still forge"), CalyxCraft::Make(Master, 2, Error));
	TestEqual(TEXT("Skill XP stops at level 20"), Master.ForgingXP, CalyxGear::SkillLevelXP(CalyxGear::MaxLevel));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCraftGatherTest,
	"Calyx.Craft.Gather",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCraftGatherTest::RunTest(const FString& Parameters)
{
	using namespace CalyxCraftTestHelpers;

	FString Error;
	FCalProgress State = Fresh();
	TestTrue(TEXT("First plant"), CalyxCraft::Gather(State, true, Error));
	TestTrue(TEXT("Second plant"), CalyxCraft::Gather(State, true, Error));
	TestEqual(TEXT("Two leaves each"), CalyxCraft::LeafCount(State), 4);
	TestEqual(TEXT("Foraging XP"), State.ForagingXP, 100);
	TestEqual(TEXT("Leaves share one row"), State.Items.FilterByPredicate(
		[](const FCalItemRow& Row) { return Row.Kind == ECalItem::Sunleaf; }).Num(), 1);

	TestTrue(TEXT("Salvage pile"), CalyxCraft::Gather(State, false, Error));
	TestEqual(TEXT("One salvage"), State.Salvage, 1);
	TestEqual(TEXT("Salvaging XP"), State.SalvagingXP, 50);

	FCalProgress Near = Fresh();
	Put(Near, ECalItem::Sunleaf, CalyxGear::MaxSunleaf - 1);
	TestTrue(TEXT("Room for one leaf"), CalyxCraft::Gather(Near, true, Error));
	TestEqual(TEXT("Stops at 30"), CalyxCraft::LeafCount(Near), CalyxGear::MaxSunleaf);
	TestEqual(TEXT("Full XP for one leaf"), Near.ForagingXP, 50);
	const FCalProgress AtCap = Near;
	TestFalse(TEXT("No room for more"), CalyxCraft::Gather(Near, true, Error));
	TestTrue(TEXT("Refusal changes nothing"), Near == AtCap);

	FCalProgress Full = Fresh();
	Fill(Full);
	const FCalProgress Kept = Full;
	TestFalse(TEXT("A full bag has no space for a first leaf"), CalyxCraft::Gather(Full, true, Error));
	TestTrue(TEXT("Full bag unchanged"), Full == Kept);
	TestTrue(TEXT("Salvage needs no bag space"), CalyxCraft::Gather(Full, false, Error));

	// Sunleaf is a material. It cannot be worn, socketed or carried past 30 in several rows.
	FCalProgress Leafy = Fresh();
	const FGuid Leaf = Put(Leafy, ECalItem::Sunleaf, 20);
	TestTrue(TEXT("20 leaves are valid"), CalyxGear::IsValid(Leafy));
	TestFalse(TEXT("Sunleaf cannot be worn"), CalyxGear::Equip(Leafy, Leaf, true, Error));
	TestFalse(TEXT("Sunleaf is not a coil"), CalyxGear::IsCoil(ECalItem::Sunleaf));
	Put(Leafy, ECalItem::Sunleaf, 11);
	TestFalse(TEXT("31 leaves are invalid"), CalyxGear::IsValid(Leafy));

	FCalProgress Hunter = Fresh();
	TestTrue(TEXT("Hound wreck"), CalyxGear::Award(Hunter, TEXT("hound"), 0, ECalyxWeapon::Spear, Error));
	TestEqual(TEXT("Wreck salvaging XP"), Hunter.SalvagingXP, CalyxGear::WreckSkillXP);
	TestTrue(TEXT("Bull wreck"), CalyxGear::Award(Hunter, TEXT("bellow_bull"), 0, ECalyxWeapon::Spear, Error));
	TestEqual(TEXT("The Bull gives no salvaging XP"), Hunter.SalvagingXP, CalyxGear::WreckSkillXP);
	return true;
}

#endif
