#include "CalyxCraft.h"
#include "CalyxGear.h"
#include "CalyxTown.h"
#include "LodgeBoard.h"
#include "SunreachCamp.h"
#include "SunreachPeople.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FCalProgress Carrying(int32 Shards, int32 Salvage, int32 Leaf)
	{
		FCalProgress P = CalyxGear::Starter(TEXT("Giver"), FCalLook());
		P.Shards = Shards;
		P.Salvage = Salvage;
		if (Leaf > 0)
		{
			FCalItemRow& Row = P.Items.AddDefaulted_GetRef();
			Row.Id = FGuid::NewGuid();
			Row.Kind = ECalItem::Sunleaf;
			Row.Quantity = Leaf;
		}
		return P;
	}

	FCalTown Given(FCalTownSum Sum, bool bDone = false)
	{
		FCalTown Town;
		Town.bKnown = true;
		FCalTownWorks& Works = Town.Works.AddDefaulted_GetRef();
		Works.Project = CalyxTown::Lanterns;
		Works.Given = Sum;
		Works.bDone = bDone;
		return Town;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxTownBillTest, "Calyx.Town.Bill",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxTownBillTest::RunTest(const FString& Parameters)
{
	using S = ECalTownSupply;
	TSet<int32> Ids;
	for (const FCalTownProject& It : CalyxTown::Projects())
	{
		TestTrue(TEXT("Every project has its own number, a title and a bill"), It.Id > 0 && !Ids.Contains(It.Id) && *It.Title && !It.Bill.IsZero());
		TestTrue(TEXT("And unlocks a recipe"), CalyxCraft::Recipes().ContainsByPredicate([&It](const FCalRecipe& R) { return R.Project == It.Id; }));
		Ids.Add(It.Id);
	}
	for (const FCalRecipe& It : CalyxCraft::Recipes())
		TestTrue(TEXT("No recipe waits for a project that does not exist"), It.Project == 0 || CalyxTown::Find(It.Project));

	const int32 Id = CalyxTown::Lanterns;
	const FCalTownProject* Project = CalyxTown::Find(Id);
	if (!TestNotNull(TEXT("The lanterns"), Project)) return false;
	const FCalTownSum Bill = Project->Bill;
	TestTrue(TEXT("An untouched board asks for the whole bill"), CalyxTown::Left(FCalTown(), Id) == Bill && CalyxTown::Done01(FCalTown(), Id) == 0.f);
	TestTrue(TEXT("An unknown project asks for nothing"), CalyxTown::Left(FCalTown(), 99).IsZero());

	const FCalTown Half = Given({ Bill.Shards - 100, 0, Bill.Sunleaf });
	TestTrue(TEXT("What is left"), CalyxTown::Left(Half, Id) == FCalTownSum(100, Bill.Salvage, 0));
	TestTrue(TEXT("Progress is between nothing and all"), CalyxTown::Done01(Half, Id) > .6f && CalyxTown::Done01(Half, Id) < .7f);

	const FCalProgress Rich = Carrying(900, 7, 12);
	TestEqual(TEXT("No more than is asked"), CalyxTown::Offer(Rich, FCalTown(), Id, S::Shards, 25), 25);
	TestEqual(TEXT("No more than is needed"), CalyxTown::Offer(Rich, Half, Id, S::Shards, 900), 100);
	TestEqual(TEXT("No more than is carried"), CalyxTown::Offer(Rich, Half, Id, S::Salvage, MAX_int32), 7);
	TestEqual(TEXT("Nothing once that part is full"), CalyxTown::Offer(Rich, Half, Id, S::Sunleaf, 5), 0);
	TestEqual(TEXT("A negative wish gives nothing"), CalyxTown::Offer(Rich, FCalTown(), Id, S::Shards, -50), 0);
	TestEqual(TEXT("A made-up supply gives nothing"), CalyxTown::Offer(Rich, FCalTown(), Id, S(200), 50), 0);

	// A finished project stays finished, even if a later version of the game asks for more.
	const FCalTown Done = Given({ 1, 1, 1 }, true);
	TestTrue(TEXT("Nothing is left on a finished bill"), CalyxTown::Left(Done, Id).IsZero() && CalyxTown::Done01(Done, Id) == 1.f);
	TestEqual(TEXT("And it takes nothing more"), CalyxTown::Offer(Rich, Done, Id, S::Shards, 50), 0);

	FString Error;
	FCalProgress P = Rich;
	TestTrue(TEXT("Give shards"), CalyxTown::Take(P, S::Shards, 400, Error));
	TestTrue(TEXT("Give salvage"), CalyxTown::Take(P, S::Salvage, 7, Error));
	TestTrue(TEXT("Give Sunleaf"), CalyxTown::Take(P, S::Sunleaf, 5, Error));
	TestTrue(TEXT("Each leaves the bag once"), P.Shards == 500 && P.Salvage == 0 && CalyxCraft::LeafCount(P) == 7 && CalyxGear::IsValid(P));
	const FCalProgress Kept = P;
	for (const TPair<S, int32>& Bad : TArray<TPair<S, int32>>{ { S::Shards, 501 }, { S::Salvage, 1 }, { S::Sunleaf, 8 }, { S::Shards, 0 }, { S::Shards, -5 }, { S(200), 1 } })
	{
		TestFalse(TEXT("A gift the player cannot make is refused"), CalyxTown::Take(P, Bad.Key, Bad.Value, Error));
		TestTrue(TEXT("With a reason, and without touching anything"), !Error.IsEmpty() && P == Kept);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxTownUnlockTest, "Calyx.Town.Kettle",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxTownUnlockTest::RunTest(const FString& Parameters)
{
	constexpr int32 Kettle = 5;
	const FCalTown Lit = Given({ 1, 1, 1 }, true), Dark = Given({ 1, 1, 1 });
	FString Error;
	FCalProgress P = Carrying(0, 1, 4);
	P.Items.RemoveAll([](const FCalItemRow& Row) { return Row.Kind == ECalItem::HealingSalve; });
	const FCalProgress Kept = P;
	TestFalse(TEXT("Locked while nobody knows"), CalyxCraft::Make(P, Kettle, Error));
	TestFalse(TEXT("Locked while the lane is dark"), CalyxCraft::Make(P, Kettle, Error, Dark));
	TestTrue(TEXT("Refusing takes nothing and says why"), P == Kept && !Error.IsEmpty());
	TestTrue(TEXT("Brewed once the lane is lit"), CalyxCraft::Make(P, Kettle, Error, Lit));
	TestEqual(TEXT("Three salves"), CalyxGear::ItemCount(P, ECalItem::HealingSalve), 3);
	TestTrue(TEXT("For one salvage and four Sunleaf"), P.Salvage == 0 && CalyxCraft::LeafCount(P) == 0 && P.Shards == 0);
	TestTrue(TEXT("It is brewing, not forging"), P.BrewingXP == 100 && P.ForgingXP == 0 && CalyxGear::IsValid(P));

	auto Salves = [](FCalProgress Player, int32 Count)
	{
		FCalItemRow& Row = Player.Items.AddDefaulted_GetRef();
		Row.Id = FGuid::NewGuid();
		Row.Kind = ECalItem::HealingSalve;
		Row.Quantity = Count;
		return Player;
	};
	FCalProgress Room = Salves(Kept, CalyxGear::MaxSalves - 3);
	TestTrue(TEXT("Exactly enough room"), CalyxCraft::Make(Room, Kettle, Error, Lit));
	TestEqual(TEXT("Up to the limit"), CalyxGear::ItemCount(Room, ECalItem::HealingSalve), CalyxGear::MaxSalves);
	FCalProgress Tight = Salves(Kept, CalyxGear::MaxSalves - 2);
	const FCalProgress Before = Tight;
	TestFalse(TEXT("No salve is thrown away"), CalyxCraft::Make(Tight, Kettle, Error, Lit));
	TestTrue(TEXT("And nothing is spent"), Tight == Before);
	TestTrue(TEXT("The plain brew needs no town"), CalyxCraft::Make(Tight, 1, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxTownBoardTest, "Calyx.Town.Board",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxTownBoardTest::RunTest(const FString& Parameters)
{
	const FVector Stand = TownBoardStand(), Sign = TownBoardSign();
	TestTrue(TEXT("Reading does not put the player inside the board"), FVector::Dist2D(Stand, Sign) > 80. && FVector::Dist2D(Stand, Sign) < 180.);
	TestTrue(TEXT("The sign is overhead"), Sign.Z > Stand.Z + 200.);
	TestTrue(TEXT("It is not mixed up with the other places to press E"), FVector::Dist2D(Stand, LodgeBoardStand()) > 500.
		&& FVector::Dist2D(Stand, SunreachMechanicStand()) > 300. && FVector::Dist2D(Stand, SunreachStashPosition()) > 300.);
	for (int32 Seat = 0; Seat < SunreachArrivals; ++Seat)
		TestTrue(TEXT("Nobody arrives inside it"), FVector::Dist2D(SunreachCampSpawn(Seat).GetLocation(), Sign) > 150.);
	TestTrue(TEXT("Nothing grows through it"), LodgeBoardCovers(FVector2D(Sign)) && LodgeBoardCovers(FVector2D(Stand)));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
