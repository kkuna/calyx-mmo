#include "BellowBullRules.h"
#include "CalyxElements.h"
#include "CalyxGear.h"
#include "CalyxJobPanel.h"
#include "CalyxMachineGroup.h"
#include "CalyxMachineLevels.h"
#include "CalyxPlacementData.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

/** The same sum the generators write into the tables: CRC-32 of the file with plain line ends. */
bool FileCrc(const TCHAR* Name, uint32& OutCrc)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *(FPaths::ProjectConfigDir() / Name))) return false;
	Bytes.RemoveAll([](uint8 C) { return C == '\r'; });
	OutCrc = FCrc::MemCrc32(Bytes.GetData(), Bytes.Num());
	return true;
}

struct FQuietMachine : ICalyxPlacedMachine
{
	bool bDown = false, bFighting = false;
	virtual bool IsDown() const override { return bDown; }
	virtual bool IsFighting() const override { return bFighting; }
	virtual bool IsSettled() const override { return !bFighting; }
	virtual bool IsAsleep() const override { return false; }
	virtual void SetAsleep(bool) override {}
	virtual void TickAsleep() override {}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxPlacementTableTest, "Calyx.Population.PlacementTable", TestFlags)
bool FCalyxPlacementTableTest::RunTest(const FString&)
{
	TArray<FString> Problems;
	TestEqual(TEXT("Every row is sound"), CalyxPlacements::Validate(CalyxPlacements::All(), &Problems), 0);
	for (const FString& Line : Problems) AddError(Line);

	uint32 Crc = 0;
	if (TestTrue(TEXT("Placements.json can be read"), FileCrc(TEXT("Placements.json"), Crc)))
		TestEqual(TEXT("The table matches Placements.json. Run scripts/placement_data.py"), CalyxPlacements::SourceCrc(), Crc);
	if (TestTrue(TEXT("Machines.json can be read"), FileCrc(TEXT("Machines.json"), Crc)))
		TestEqual(TEXT("The table matches Machines.json. Run scripts/machine_data.py"), CalyxMachines::SourceCrc(), Crc);

	// The machines that stood in the valley before the table did. Two have come down a level since, for a new Seeker's first fights.
	struct FOld { const TCHAR* Id; ECalMachine Kind; int32 Level; float X, Y, Yaw; };
	for (const FOld& Old : { FOld{ TEXT("hunting-ground"), ECalMachine::Hound, 1, 300, 0, 180 }, FOld{ TEXT("clearing-fanear"), ECalMachine::Fanear, 2, 280, 2770, -80 },
		FOld{ TEXT("meadow-sower-west"), ECalMachine::Sower, 1, -4150, -1150, 20 }, FOld{ TEXT("meadow-sower-east"), ECalMachine::Sower, 1, -2750, -820, -10 },
		FOld{ TEXT("west-road-hound"), ECalMachine::Hound, 2, -8750, -50, 150 }, FOld{ TEXT("lost-cart-sower"), ECalMachine::Sower, 1, -6100, 3400, -25 } })
	{
		const FCalPlacement* Row = CalyxPlacements::All().FindByPredicate([&Old](const FCalPlacement& It) { return FCString::Strcmp(It.Id, Old.Id) == 0; });
		if (!TestNotNull(Old.Id, Row)) continue;
		TestTrue(FString::Printf(TEXT("%s is where it was"), Old.Id), Row->Kind == Old.Kind && Row->Level == Old.Level && Row->Count == 1
			&& Row->Tier == ECalTier::Ordinary && Row->X == Old.X && Row->Y == Old.Y && Row->YawDeg == Old.Yaw && Row->ReturnSec == 25.f);
	}

	FCalPlacement Good;
	Good.Id = TEXT("good");
	Good.Count = 3;
	Good.RadiusCm = 1400.f;
	Good.SpacingCm = 330.f;
	TestTrue(TEXT("The example row is sound"), CalyxPlacements::Problem(Good).IsEmpty());
	auto Refuses = [this, &Good](const TCHAR* What, TFunctionRef<void(FCalPlacement&)> Break)
	{
		FCalPlacement Bad = Good;
		Break(Bad);
		TestFalse(What, CalyxPlacements::Problem(Bad).IsEmpty());
	};
	Refuses(TEXT("No id"), [](FCalPlacement& R) { R.Id = TEXT(""); });
	Refuses(TEXT("Unknown species"), [](FCalPlacement& R) { R.Kind = ECalMachine(99); });
	Refuses(TEXT("Level 0"), [](FCalPlacement& R) { R.Level = 0; });
	Refuses(TEXT("Level 99"), [](FCalPlacement& R) { R.Level = 99; });
	Refuses(TEXT("Unknown tier"), [](FCalPlacement& R) { R.Tier = ECalTier(99); });
	Refuses(TEXT("Nobody"), [](FCalPlacement& R) { R.Count = 0; });
	Refuses(TEXT("A crowd"), [](FCalPlacement& R) { R.Count = FCalPlacement::MaxCount + 1; });
	Refuses(TEXT("Nowhere"), [](FCalPlacement& R) { R.X = NAN; });
	Refuses(TEXT("No territory"), [](FCalPlacement& R) { R.RadiusCm = 0.f; });
	Refuses(TEXT("A pack on one spot"), [](FCalPlacement& R) { R.SpacingCm = 0.f; });
	Refuses(TEXT("A loner with spacing"), [](FCalPlacement& R) { R.Count = 1; });
	Refuses(TEXT("Returns in the past"), [](FCalPlacement& R) { R.ReturnSec = -1.f; });
	Refuses(TEXT("An exact pack"), [](FCalPlacement& R) { R.bExact = true; });
	Refuses(TEXT("A path of one point"), [](FCalPlacement& R) { R.PatrolCount = 1; });
	Refuses(TEXT("A path out of the territory"), [](FCalPlacement& R) { R.PatrolCount = 2; R.Patrol[1].X = 9000.f; });

	const FCalPlacement Twice[] = { Good, Good };
	TestEqual(TEXT("An id used twice is one problem"), CalyxPlacements::Validate(Twice, &Problems), 1);
	TestEqual(TEXT("An empty table is a problem"), CalyxPlacements::Validate({}, &Problems), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxMachineGrowthTest, "Calyx.Population.LevelGrowth", TestFlags)
bool FCalyxMachineGrowthTest::RunTest(const FString&)
{
	for (const ECalMachine Kind : { ECalMachine::Hound, ECalMachine::Fanear, ECalMachine::Sower })
	{
		const FCalMachine& Row = CalyxMachines::Get(Kind);
		const FCalMachine Own = CalyxMachines::Resolve(Kind, Row.Level);
		TestTrue(FString::Printf(TEXT("%s at its own level is the row itself"), Row.Name), Own.SoloHp == Row.SoloHp && Own.Primary.Damage == Row.Primary.Damage
			&& Own.Primary.BrokenDamage == Row.Primary.BrokenDamage && Own.Secondary.Damage == Row.Secondary.Damage && Own.Scaling.HpPerExtraPlayer == Row.Scaling.HpPerExtraPlayer
			&& Own.ResetDelaySec == Row.ResetDelaySec && Own.LeashRadiusCm == Row.LeashRadiusCm && Own.DetectRadiusCm == Row.DetectRadiusCm && Own.FuelDamage == 1.f);
		TestEqual(TEXT("And so is its health for a party"), CalyxMachines::ScaleMaxHp(Own, 4), CalyxMachines::ScaleMaxHp(Kind, 4));
		FString Line = Row.Name;
		int32 Last = 0;
		for (int32 Level = 1; Level <= CalyxMachines::Growth().MaxLevel; ++Level)
		{
			const FCalMachine At = CalyxMachines::Resolve(Kind, Level);
			TestEqual(TEXT("It knows its level"), At.Level, Level);
			TestTrue(TEXT("Each level has more health"), At.SoloHp > Last);
			Last = At.SoloHp;
			if (Level <= 7 && Level % 2) Line += FString::Printf(TEXT(" | level %d: %d health, hits %d and %d"), Level, At.SoloHp, At.Primary.Damage, At.Secondary.Damage);
		}
		AddInfo(Line);
	}

	// What a Seeker of each level can do in uncommon gear of that level, against a machine of that level.
	auto Seeker = [](int32 Level, double& OutHit, double& OutTaken)
	{
		FRandomStream Dice(Level);
		OutHit = OutTaken = 0;
		constexpr int32 Tries = 40;
		for (int32 Try = 0; Try < Tries; ++Try)
		{
			FCalProgress P;
			P.XP = CalyxGear::LevelXP(Level);
			for (const TPair<ECalItem, ECalSlot>& Piece : { TPair<ECalItem, ECalSlot>{ ECalItem::ArcSpear, ECalSlot::Primary }, { ECalItem::ReedCrown, ECalSlot::Head },
				{ ECalItem::WeaverCoat, ECalSlot::Chest }, { ECalItem::CopperGuards, ECalSlot::Gloves }, { ECalItem::ReedGaiters, ECalSlot::Legs }, { ECalItem::ReedCharm, ECalSlot::Back } })
			{
				FCalItemRow Row = CalyxGear::Roll(Piece.Key, Level, ECalRarity::Uncommon, Dice);
				Row.Id = FGuid::NewGuid();
				Row.Quantity = 1;
				Row.Equipped = Piece.Value;
				P.Items.Add(Row);
			}
			const FCalGearStats Gear = CalyxGear::Stats(P, ECalyxWeapon::Spear);
			OutHit += Gear.HitScale / Tries;
			OutTaken += Gear.DamageTaken / Tries;
		}
	};
	double Hit2 = 0, Taken2 = 0;
	Seeker(2, Hit2, Taken2);
	const FCalMachine Two = CalyxMachines::Resolve(ECalMachine::Hound, 2);
	for (const int32 Level : { 1, 2, 3, 4, 5, 7, 10, 12 })
	{
		double Hit = 0, Taken = 0;
		Seeker(Level, Hit, Taken);
		const FCalMachine At = CalyxMachines::Resolve(ECalMachine::Hound, Level);
		const double ToFell = (At.SoloHp / Hit) / (Two.SoloHp / Hit2), ToFall = (Two.Primary.Damage * Taken2) / (At.Primary.Damage * Taken);
		AddInfo(FString::Printf(TEXT("A hound of your own level %d: %.0f%% of the hits to fell it and %.0f%% of the hits to fall, against level 2"), Level, 100 * ToFell, 100 * ToFall));
		TestTrue(TEXT("As long to fell as at level 2"), FMath::Abs(ToFell - 1) < 0.15);
		TestTrue(TEXT("As many hits to fall as at level 2"), FMath::Abs(ToFall - 1) < 0.15);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxLevelGapTest, "Calyx.Population.LevelGap", TestFlags)
bool FCalyxLevelGapTest::RunTest(const FString&)
{
	struct FRow { int32 Gap; float Out, In, Status; bool bBreaks; int32 Of100Out, Of18In; };
	for (const FRow& Want : { FRow{ -5, 1.f, 1.f, 1.f, true, 100, 18 }, FRow{ -1, 1.f, 1.f, 1.f, true, 100, 18 }, FRow{ 0, 1.f, 1.f, 1.f, true, 100, 18 },
		FRow{ 1, .9f, 1.1f, .9f, true, 90, 20 }, FRow{ 2, .55f, 1.45f, .55f, true, 55, 26 }, FRow{ 3, .3f, 1.9f, .3f, true, 30, 34 },
		FRow{ 4, .1f, 2.5f, 0.f, false, 10, 45 }, FRow{ 9, .1f, 2.5f, 0.f, false, 10, 45 } })
	{
		const FCalLevelGap& Is = CalyxMachines::GapFor(10 + Want.Gap, 10);
		const FString Name = FString::Printf(TEXT("Gap %+d"), Want.Gap);
		TestEqual(Name + TEXT(" row"), Is.Gap, FMath::Clamp(Want.Gap, 0, 4));
		TestEqual(Name + TEXT(" to the machine"), Is.PlayerDamage, Want.Out, 1e-5f);
		TestEqual(Name + TEXT(" to the Seeker"), Is.MachineDamage, Want.In, 1e-5f);
		TestEqual(Name + TEXT(" status"), Is.Status, Want.Status, 1e-5f);
		TestEqual(Name + TEXT(" parts"), Is.bBreaksParts, Want.bBreaks);
		TestEqual(Name + TEXT(" of a 100 hit"), CalyxMachines::ScaleByGap(100, Is.PlayerDamage), Want.Of100Out);
		TestEqual(Name + TEXT(" of an 18 bite"), CalyxMachines::ScaleByGap(18, Is.MachineDamage), Want.Of18In);
	}
	TestEqual(TEXT("Two friends at one machine differ"), CalyxMachines::GapFor(7, 7).Gap + 10 * CalyxMachines::GapFor(7, 3).Gap, 40);
	TestEqual(TEXT("A guest without a level is not held back"), CalyxMachines::GapFor(7, 0).Gap, 0);
	TestEqual(TEXT("Nor is a thing without one"), CalyxMachines::GapFor(0, 3).Gap, 0);
	TestEqual(TEXT("A blow is never rounded away"), CalyxMachines::ScaleByGap(3, 0.1f), 1);
	TestEqual(TEXT("And nothing stays nothing"), CalyxMachines::ScaleByGap(0, 2.5f), 0);

	FCalElements Full, Weak, None;
	Full.Apply(ECalAction::Frost, 1.0);
	Weak.Apply(ECalAction::Frost, 1.0, false, false, false, 1.f, 0.55f);
	TestEqual(TEXT("Build-up shrinks with the gap"), Weak.FrostBuildup01(1.0), Full.FrostBuildup01(1.0) * 0.55f, 0.01f);
	for (int32 I = 0; I < 12; ++I)
	{
		const FCalElementResult Cell = None.Apply(ECalAction::Lunge, 1.0 + I * 0.1, true, false, false, 1.f, 0.f);
		const FCalElementResult Fuel = None.Apply(ECalAction::Fire, 1.0 + I * 0.1, false, true, false, 1.f, 0.f);
		TestFalse(TEXT("No status at all at the last step"), Cell.bAppliedBuildup || Cell.bShockTriggered || Cell.bShockCellInstant || Fuel.bFireTriggered || Fuel.bFuseLit);
	}
	return true;
}

// A job's marker leads to what this Seeker can fight, on the real table of places.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxJobMarkerLevelTest, "Calyx.Population.JobMarkers", TestFlags)
bool FCalyxJobMarkerLevelTest::RunTest(const FString&)
{
	TestTrue(TEXT("One level above is still pointed at, two is not"), CalyxJobUI::ShouldPointAt(4, 3) && !CalyxJobUI::ShouldPointAt(5, 3));
	TestTrue(TEXT("However far below is fine"), CalyxJobUI::ShouldPointAt(1, 20));
	TestTrue(TEXT("An unknown level hides nothing"), CalyxJobUI::ShouldPointAt(7, 0) && CalyxJobUI::ShouldPointAt(0, 1));
	TestTrue(TEXT("The Bellow-Bull waits for level 5"), !CalyxJobUI::ShouldPointAt(BellowBullRules::BossLevel, 4) && CalyxJobUI::ShouldPointAt(BellowBullRules::BossLevel, 5));
	for (const ECalMachine Kind : { ECalMachine::Hound, ECalMachine::Fanear, ECalMachine::Sower })
	{
		bool bAnyForNew = false;
		for (const FCalPlacement& Place : CalyxPlacements::All())
		{
			if (Place.Kind != Kind) continue;
			bAnyForNew |= CalyxJobUI::ShouldPointAt(Place.Level, 1);
			if (Place.Tier == ECalTier::Alpha) TestFalse(TEXT("No marker sends a level 3 Seeker to the Alpha"), CalyxJobUI::ShouldPointAt(Place.Level, 3));
		}
		TestTrue(FString::Printf(TEXT("A new Seeker is shown a %s"), CalyxMachines::Get(Kind).Name), bAnyForNew);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxGapOverrideTest, "Calyx.Population.GapCanBeChangedWhilePlaying", TestFlags)
bool FCalyxGapOverrideTest::RunTest(const FString&)
{
	using namespace CalyxMachines;
	const FCalGapRule File = FileGapRule();
	if (!TestTrue(TEXT("The file's rule is in force"), GapRule() == File)) return false;
	TestTrue(TEXT("What a client assumes before it hears from the server is the file's rule"), FCalGapRule() == File);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, false);
	ON_SCOPE_EXIT { SetLocalGap(FileGapRule()); };
	if (!TestNotNull(TEXT("A world"), World)) return false;

	FCalGapRule Rule = File;
	Rule.Dealt = .8f;
	Rule.Taken = 2.f;
	TestTrue(TEXT("The server takes it"), ServerOverrideGap(*World, Rule));
	TestTrue(TEXT("Your blows, build-up and its blows follow"), GapFor(5, 3).PlayerDamage == .8f && GapFor(5, 3).Status == .8f && GapFor(5, 3).MachineDamage == 2.f);
	TestTrue(TEXT("It is still two levels up, and its parts still break"), GapFor(5, 3).Gap == 2 && GapFor(5, 3).bBreaksParts);
	for (const int32 Other : { 0, 1, 3, 4 }) TestTrue(TEXT("Every other gap keeps the file's row"), &GapFor(3 + Other, 3) == &LevelGaps()[Other]);

	Rule.bOn = false;
	ServerOverrideGap(*World, Rule);
	for (int32 Gap = 0; Gap < 6; ++Gap) TestEqual(TEXT("Switched off, every machine is of your own level"), GapFor(3 + Gap, 3).Gap, 0);

	TestTrue(TEXT("Back to the file"), ServerClearGap(*World) && GapRule() == File && &GapFor(5, 3) == &LevelGaps()[2]);

	Rule.bOn = true;
	Rule.Dealt = std::numeric_limits<float>::quiet_NaN();
	Rule.Taken = -4.f;
	ServerOverrideGap(*World, Rule);
	TestTrue(TEXT("A number that is none is the file's, and one out of range is brought in"), GapRule().Dealt == File.Dealt && GapRule().Taken == 1.f);

	World->CleanupWorld();
	TestTrue(TEXT("Nothing outlives the map"), GapRule() == File);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxMachineTierTest, "Calyx.Population.Tiers", TestFlags)
bool FCalyxMachineTierTest::RunTest(const FString&)
{
	for (const ECalMachine Kind : { ECalMachine::Hound, ECalMachine::Fanear, ECalMachine::Sower })
	{
		const FCalMachine Plain = CalyxMachines::Resolve(Kind, 6), Alpha = CalyxMachines::Resolve(Kind, 6, ECalTier::Alpha);
		const FCalTier& Lead = CalyxMachines::Tier(ECalTier::Alpha);
		TestTrue(TEXT("Several times the health"), Lead.Health > 3.f && FMath::Abs(double(Alpha.SoloHp) / Plain.SoloHp - Lead.Health) < 0.02);
		const double Four = double(CalyxMachines::ScaleMaxHp(Alpha, 4)) / Alpha.SoloHp, PlainFour = double(CalyxMachines::ScaleMaxHp(Plain, 4)) / Plain.SoloHp;
		TestTrue(TEXT("Four Seekers get through an Alpha in well under half the time one needs, an ordinary one keeps its share"), Four / 4 < 0.45 && PlainFour / 4 > 0.6);
		TestEqual(TEXT("The same bite"), Alpha.Primary.Damage, Plain.Primary.Damage);
		TestTrue(TEXT("Larger, with a longer reach"), Alpha.Size > 1.2f && Alpha.Primary.ReachCm > Plain.Primary.ReachCm);
		TestEqual(TEXT("Back after fifteen minutes"), Alpha.ResetDelaySec, 900.f);
		TestEqual(TEXT("Unless the place says otherwise"), CalyxMachines::Resolve(Kind, 6, ECalTier::Alpha, 0.f, 60.f).ResetDelaySec, 60.f);
		TestTrue(TEXT("An ordinary one is unchanged"), Plain.Size == 1.f && Plain.ResetDelaySec == CalyxMachines::Get(Kind).ResetDelaySec);
	}
	for (const ECalMachine Kind : { ECalMachine::Hound, ECalMachine::Fanear, ECalMachine::Sower })
	{
		const FCalMachine Alone = CalyxMachines::Resolve(Kind, 5), Packed = CalyxMachines::Resolve(Kind, 5, ECalTier::Ordinary, 0.f, 0.f, CalyxMachines::PackShare(Kind, 3));
		TestTrue(TEXT("A pair is two ordinary machines"), CalyxMachines::PackShare(Kind, 1) == 1.f && CalyxMachines::PackShare(Kind, 2) == 1.f && CalyxMachines::PackShare(Kind, 8) == Alone.PackHealth);
		TestTrue(TEXT("One of a pack has its share of the health, and the same bite"), FMath::Abs(double(Packed.SoloHp) / Alone.SoloHp - Alone.PackHealth) < 0.01
			&& FMath::Abs(double(CalyxMachines::ScaleMaxHp(Packed, 4)) / CalyxMachines::ScaleMaxHp(Alone, 4) - Alone.PackHealth) < 0.01 && Packed.Primary.Damage == Alone.Primary.Damage);
	}
	TestTrue(TEXT("Only the Alpha always drops its named part"), CalyxMachines::Tier(ECalTier::Alpha).bDropsNamedPart && !CalyxMachines::Tier(ECalTier::Ordinary).bDropsNamedPart);
	const FCalMachine& Row = CalyxMachines::Get(ECalMachine::Hound);
	const FCalMachine Wide = CalyxMachines::Resolve(ECalMachine::Hound, 0, ECalTier::Ordinary, Row.ArenaRadiusCm + 300.f);
	TestEqual(TEXT("A wider territory moves the leash with it"), Wide.LeashRadiusCm, Row.LeashRadiusCm + 300.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxMachineGroupTest, "Calyx.Population.Groups", TestFlags)
bool FCalyxMachineGroupTest::RunTest(const FString&)
{
	using namespace CalyxGroups;
	auto Roles = [](ECalMachine Kind, uint32 Alive, int32 Count)
	{
		FString Out;
		const int32 Holders = CalyxMachines::Get(Kind).GroupHolders;
		for (int32 I = 0; I < Count; ++I) Out += !(Alive & (1u << I)) ? TEXT("-") : Role(Kind, Holders, Alive, I) == ECalGroupRole::Hold ? TEXT("H")
			: Role(Kind, Holders, Alive, I) == ECalGroupRole::Circle ? TEXT("C") : TEXT("R");
		return Out;
	};
	TestEqual(TEXT("Two hold and one circles"), Roles(ECalMachine::Hound, 0b111, 3), FString(TEXT("HHC")));
	TestEqual(TEXT("A fallen leader is replaced"), Roles(ECalMachine::Hound, 0b110, 3), FString(TEXT("-HH")));
	TestEqual(TEXT("A fallen second is replaced"), Roles(ECalMachine::Hound, 0b101, 3), FString(TEXT("H-H")));
	TestEqual(TEXT("The last one fights alone"), Roles(ECalMachine::Hound, 0b100, 3), FString(TEXT("--H")));
	TestEqual(TEXT("A herd runs"), Roles(ECalMachine::Sower, 0b11111, 5), FString(TEXT("RRRRR")));
	TestEqual(TEXT("Fanears both hold"), Roles(ECalMachine::Fanear, 0b11, 2), FString(TEXT("HH")));

	// Walk a circling hound from among the holders to the far side.
	const FVector Target(1000, 1000, 0), Holders(1000, 1400, 0);
	FVector Me(1060, 1430, 0), Goal;
	double Nearest = 1e9;
	int32 Steps = 0;
	while (!CirclePoint(Target, Holders, Me, CircleRadiusCm, Goal) && ++Steps < 400)
	{
		Me += (Goal - Me).GetClampedToMaxSize2D(20.0);
		Nearest = FMath::Min(Nearest, FVector::Dist2D(Me, Target));
	}
	TestTrue(TEXT("It gets behind"), Steps < 400 && Me.Y < Target.Y - 200);
	TestTrue(TEXT("Without crossing the Seeker"), Nearest > 250);
	TestTrue(TEXT("And inside its time"), Steps * 20.0 / CalyxMachines::Get(ECalMachine::Hound).ChaseSpeedCmPerSec < CircleMaxSec);

	const FVector Noise(0, 0, 0), Herd(800, 0, 0);
	const FVector Left = PartDirection(Noise, Herd, FVector(800, -300, 0)), Right = PartDirection(Noise, Herd, FVector(800, 300, 0));
	TestTrue(TEXT("A herd parts to both sides and away"), Left.Y < -0.5 && Right.Y > 0.5 && Left.X > 0 && Right.X > 0);

	for (const int32 Count : { 2, 3, 5 })
		for (int32 A = 0; A < Count; ++A)
			for (int32 B = 0; B < A; ++B)
				TestTrue(TEXT("Nobody spawns in another"), FVector2D::Distance(Spot({ 0, 0 }, 30, 520, Count, A), Spot({ 0, 0 }, 30, 520, Count, B)) > 400);
	TestTrue(TEXT("The leader has the spot"), Spot({ 70, 90 }, 30, 520, 5, 0).Equals(FVector2D(70, 90)));

	FQuietMachine One, Two;
	AActor* First = NewObject<AActor>(GetTransientPackage()), *Second = NewObject<AActor>(GetTransientPackage());
	FCalyxMachineGroup Group;
	Group.Id = TEXT("test");
	Group.Kind = ECalMachine::Fanear;
	Group.Add(*First, One);
	Group.Add(*Second, Two);
	const uint32 Serial = Group.Raise(nullptr, FVector(5, 6, 7));
	TestTrue(TEXT("One alarm reaches everybody"), Group.Alarm.Serial == Serial && Group.Alarm.Place == FVector(5, 6, 7) && !Group.Alarm.bStampede);
	TestTrue(TEXT("The next is a new one"), Group.Raise(nullptr, FVector::ZeroVector, true) > Serial && Group.Alarm.bStampede);
	TestFalse(TEXT("A quiet group"), Group.AnyFighting());
	Two.bFighting = true;
	TestTrue(TEXT("One fighting is enough"), Group.AnyFighting());
	One.bDown = true;
	TestEqual(TEXT("The fallen do not count"), int32(Group.AliveMask()), 0b10);

	const float Gap = CalyxMachines::Get(ECalMachine::Fanear).GroupWindupGapSec;
	TestTrue(TEXT("The first pulse starts"), Gap >= 0.5f && Group.TryWindup(10.0, Gap));
	TestFalse(TEXT("The second waits"), Group.TryWindup(10.0 + Gap * 0.9, Gap));
	TestTrue(TEXT("And then starts"), Group.TryWindup(10.01 + Gap, Gap));
	TestTrue(TEXT("The first lets go"), Group.TryRelease(20.0, Gap));
	TestFalse(TEXT("Never both in one instant"), Group.TryRelease(20.0, Gap));
	TestTrue(TEXT("But soon after"), Group.TryRelease(20.01 + Gap * 0.5, Gap));
	return true;
}

#endif
