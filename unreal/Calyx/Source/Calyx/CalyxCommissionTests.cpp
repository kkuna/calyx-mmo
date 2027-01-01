#include "CalyxCommission.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FCalProgress Buyer(int32 Level, int32 Parts, int32 Shards, int32 Salvage)
	{
		FCalProgress P = CalyxGear::Starter(TEXT("Commission Tester"), FCalLook());
		P.XP = CalyxGear::LevelXP(Level);
		P.Shards = Shards;
		P.Salvage = Salvage;
		if (Parts > 0) CalyxCommission::AddParts(P, TEXT("bellow_bull"), 1);
		if (Parts > 1) P.Parts[0].Count = Parts;
		return P;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxCommissionPartsTest, "Calyx.Commission.Parts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCalyxCommissionPartsTest::RunTest(const FString&)
{
	const FCalProgress Fresh = CalyxGear::Starter(TEXT("Part Tester"), FCalLook());
	FString Error;
	struct FKill { const TCHAR* Machine; uint8 Broken; int32 Valves; };
	for (const FKill& Kill : { FKill{ TEXT("bellow_bull"), 0, 0 }, FKill{ TEXT("bellow_bull"), 1, 1 }, FKill{ TEXT("bellow_bull"), 2, 1 }, FKill{ TEXT("bellow_bull"), 3, 2 },
		FKill{ TEXT("bellow_bull"), 0xFF, 2 }, FKill{ TEXT("hound"), 0xFF, 0 }, FKill{ TEXT("sower"), 0xFF, 0 }, FKill{ TEXT("fanear"), 0xFF, 0 } })
	{
		FCalProgress P = Fresh;
		TestTrue(TEXT("Claim the wreck"), CalyxGear::Award(P, Kill.Machine, Kill.Broken, ECalyxWeapon::Spear, 7, Error));
		TestEqual(FString::Printf(TEXT("Valves from %s with parts %d"), Kill.Machine, Kill.Broken), CalyxCommission::Count(P, CalyxCommission::BullValve), Kill.Valves);
		TestTrue(TEXT("An empty count is not kept as a row"), (P.Parts.Num() > 0) == (Kill.Valves > 0));
	}

	// A claim that is refused gives nothing, so the valves come with the claim that works and never twice.
	FCalProgress Full = Fresh;
	while (CalyxGear::BagCount(Full) < CalyxGear::BagSize)
	{
		FCalItemRow Row;
		Row.Id = FGuid::NewGuid();
		Row.Kind = ECalItem::ReedCrown;
		Full.Items.Add(Row);
	}
	const FCalProgress Before = Full;
	if (!CalyxGear::Award(Full, TEXT("bellow_bull"), 3, ECalyxWeapon::Spear, 7, Error)) TestTrue(TEXT("A refused claim changes nothing"), Full == Before);
	else AddError(TEXT("A full bag should refuse the claim"));

	FCalProgress P = Buyer(1, CalyxCommission::MaxParts, 0, 0);
	CalyxCommission::AddParts(P, TEXT("bellow_bull"), 3);
	TestEqual(TEXT("The count stops at its limit"), CalyxCommission::Count(P, CalyxCommission::BullValve), CalyxCommission::MaxParts);
	TestTrue(TEXT("And is still a valid save"), CalyxGear::IsValid(P));
	for (const TArray<FCalPartCount>& Bad : TArray<TArray<FCalPartCount>>{ { { CalyxCommission::BullValve, 0 } }, { { CalyxCommission::BullValve, -1 } },
		{ { 999, 1 } }, { { CalyxCommission::BullValve, 1 }, { CalyxCommission::BullValve, 1 } }, { { CalyxCommission::BullValve, CalyxCommission::MaxParts + 1 } } })
	{
		P = Fresh;
		P.Parts = Bad;
		TestFalse(TEXT("A bad count is refused"), CalyxGear::IsValid(P));
	}
	for (const FCalCommission& Order : CalyxCommission::Orders())
		TestTrue(TEXT("Every order has its part, and can be paid for"), CalyxCommission::FindPart(Order.Part) && Order.Count > 0 && Order.Count <= CalyxCommission::MaxParts);
	TestEqual(TEXT("Every piece of gear can be asked for"), CalyxCommission::Kinds().Num(), 15);
	for (const ECalItem Kind : CalyxCommission::Kinds()) TestTrue(TEXT("And is gear"), CalyxGear::IsGear(Kind));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxCommissionMakeTest, "Calyx.Commission.Make",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCalyxCommissionMakeTest::RunTest(const FString&)
{
	FString Error;
	FGuid Made;
	for (const FCalCommission& Order : CalyxCommission::Orders())
	{
		int32 Epics = 0, Total = 0;
		for (int32 Level = 1; Level <= CalyxGear::MaxLevel; ++Level)
		{
			const FCalProgress Rich = Buyer(Level, Order.Count + 3, 100000, 1000);
			const CalyxGear::FPrice Price = CalyxCommission::Price(Rich, Order);
			for (const ECalItem Kind : CalyxCommission::Kinds())
			{
				const bool bWearable = CalyxGear::Info(Kind).Level <= Level;
				for (int32 Seed = 1; Seed <= 12; ++Seed)
				{
					FCalProgress P = Rich;
					const bool bDone = CalyxCommission::Make(P, Order.Id, Kind, Seed * 7919 + Level, Made, Error);
					if (!TestEqual(TEXT("Only what can be worn is made"), bDone, bWearable)) return false;
					if (!bDone)
					{
						TestTrue(TEXT("And a refusal takes nothing"), P == Rich && !Error.IsEmpty());
						break;
					}
					const FCalItemRow* Row = CalyxGear::Find(P, Made);
					if (!TestTrue(TEXT("It is the piece that was asked for"), Row && Row->Kind == Kind && P.Items.Num() == Rich.Items.Num() + 1)) return false;
					const ECalRarity Quality = CalyxGear::Quality(*Row);
					if (!TestTrue(TEXT("Rare or better, with its bonus stats"), Quality >= ECalRarity::Rare && Row->Affixes.Num() == int32(Quality))) return false;
					if (!TestTrue(TEXT("It can be worn at once"), CalyxGear::RequiredLevel(*Row) <= Level && CalyxGear::ItemLevel(*Row) == CalyxCommission::ItemLevel(Rich))) return false;
					const FCalItemRow Shown = CalyxCommission::Preview(Rich, Kind, Quality);
					TestTrue(TEXT("The preview told the truth"), CalyxGear::Armor(Shown) == CalyxGear::Armor(*Row) && CalyxGear::Power(Shown) == CalyxGear::Power(*Row));
					TestTrue(TEXT("It costs exactly the price"), P.Shards == Rich.Shards - Price.Shards && P.Salvage == Rich.Salvage - Price.Salvage
						&& CalyxCommission::Count(P, Order.Part) == 3);
					// Parts, shards and salvage go in, and no quality or level gives any of them back at a gain.
					const CalyxGear::FPrice Scrap = CalyxGear::ScrapValue(*Row);
					TestTrue(TEXT("Scrapping it is a loss"), Scrap.Shards * 2 < Price.Shards && Scrap.Salvage * 2 < Price.Salvage);
					TestFalse(TEXT("The same parts do not pay twice"), CalyxCommission::CanMake(P, Order.Id, Kind, Error));
					Epics += Quality == ECalRarity::Epic;
					++Total;
				}
			}
			if (Level == 1 || Level % 5 == 0)
				AddInfo(FString::Printf(TEXT("Level %d: %d parts, %d shards, %d salvage for item level %d"), Level, Order.Count, Price.Shards, Price.Salvage, CalyxCommission::ItemLevel(Rich)));
		}
		const double Share = double(Epics) / Total;
		AddInfo(FString::Printf(TEXT("%d made, %.1f%% Epic"), Total, 100. * Share));
		TestTrue(TEXT("About as many are Epic as the page says"), FMath::Abs(Share - Order.EpicOdds) < .03);

		const CalyxGear::FPrice Price = CalyxCommission::Price(Buyer(5, 0, 0, 0), Order);
		const ECalItem Crown = ECalItem::ReedCrown;
		struct FShort { int32 Parts, Shards, Salvage; ECalItem Kind; int32 Order; };
		for (const FShort& It : { FShort{ Order.Count - 1, Price.Shards, Price.Salvage, Crown, Order.Id }, FShort{ Order.Count, Price.Shards - 1, Price.Salvage, Crown, Order.Id },
			FShort{ Order.Count, Price.Shards, Price.Salvage - 1, Crown, Order.Id }, FShort{ Order.Count, Price.Shards, Price.Salvage, Crown, 999 },
			FShort{ Order.Count, Price.Shards, Price.Salvage, ECalItem::HealingSalve, Order.Id }, FShort{ Order.Count, Price.Shards, Price.Salvage, ECalItem::TearCoil, Order.Id },
			FShort{ Order.Count, Price.Shards, Price.Salvage, ECalItem(200), Order.Id } })
		{
			FCalProgress P = Buyer(5, It.Parts, It.Shards, It.Salvage);
			const FCalProgress Was = P;
			TestTrue(TEXT("One short, or nothing Nell makes, is refused whole"), !CalyxCommission::Make(P, It.Order, It.Kind, 5, Made, Error) && P == Was && !Made.IsValid() && !Error.IsEmpty());
		}
		FCalProgress P = Buyer(5, Order.Count, Price.Shards, Price.Salvage);
		TestTrue(TEXT("The exact price is enough"), CalyxCommission::Make(P, Order.Id, Crown, 5, Made, Error) && P.Shards == 0 && P.Salvage == 0 && P.Parts.Num() == 0);
		P = Buyer(5, Order.Count, Price.Shards, Price.Salvage);
		while (CalyxGear::BagCount(P) < CalyxGear::BagSize)
		{
			FCalItemRow Row;
			Row.Id = FGuid::NewGuid();
			Row.Kind = ECalItem::ReedCrown;
			P.Items.Add(Row);
		}
		const FCalProgress Was = P;
		TestTrue(TEXT("A full bag keeps its parts"), !CalyxCommission::Make(P, Order.Id, Crown, 5, Made, Error) && P == Was);
	}
	return true;
}

#endif
