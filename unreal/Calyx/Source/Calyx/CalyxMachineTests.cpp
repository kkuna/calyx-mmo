#include "CalyxMachineData.h"
#include "CalyxElements.h"
#include "Misc/AutomationTest.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxMachineDataCatalogTest,
	"Calyx.Machines.DataCatalog",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxMachineDataCatalogTest::RunTest(const FString& Parameters)
{
	// Scrap-Hound parity with existing ScrapHound.cpp values
	{
		const FCalMachine& Hound = CalyxMachines::Get(ECalMachine::Hound);
		TestEqualSensitive(TEXT("Hound Name"), FString(Hound.Name), FString(TEXT("Scrap-Hound")));
		TestEqual(TEXT("Hound SoloHp"), Hound.SoloHp, 1460);
		TestEqual(TEXT("Hound ScaleMaxHp(1)"), CalyxMachines::ScaleMaxHp(ECalMachine::Hound, 1), 1460);
		TestEqual(TEXT("Hound ScaleMaxHp(2)"), CalyxMachines::ScaleMaxHp(ECalMachine::Hound, 2), 2256);
		TestEqual(TEXT("Hound ScaleMaxHp(3)"), CalyxMachines::ScaleMaxHp(ECalMachine::Hound, 3), 3251);
		TestEqual(TEXT("Hound ScaleMaxHp(5)"), CalyxMachines::ScaleMaxHp(ECalMachine::Hound, 5), 5241);
		TestEqual(TEXT("Hound ScaleMaxHp(10)"), CalyxMachines::ScaleMaxHp(ECalMachine::Hound, 10), 10216);
		TestEqual(TEXT("Hound ScaleMaxHp(20)"), CalyxMachines::ScaleMaxHp(ECalMachine::Hound, 20), 20166);

		TestEqual(TEXT("Hound Swipe1 Windup"), Hound.Primary.WindupSec, 0.85f, 1e-5f);
		TestEqual(TEXT("Hound Swipe1 Duration"), Hound.Primary.DurationSec, 0.38f, 1e-5f);
		TestEqual(TEXT("Hound Swipe1 HitTime"), Hound.Primary.HitTimeSec, 0.14f, 1e-5f);
		TestEqual(TEXT("Hound Swipe1 Damage"), Hound.Primary.Damage, 14);
		TestEqual(TEXT("Hound Swipe1 BrokenDamage"), Hound.Primary.BrokenDamage, 11);
		TestEqual(TEXT("Hound Swipe1 Reach"), Hound.Primary.ReachCm, 290.0f, 1e-3f);
		TestEqual(TEXT("Hound Swipe1 BrokenReach"), Hound.Primary.BrokenReachCm, 220.0f, 1e-3f);
		TestEqual(TEXT("Hound Swipe2 Damage"), Hound.Secondary.Damage, 17);
		TestEqual(TEXT("Hound Swipe2 Reach"), Hound.Secondary.ReachCm, 305.0f, 1e-3f);
		TestTrue(TEXT("Half a second and more between the first bite and the second"), Hound.Primary.DurationSec - Hound.Primary.HitTimeSec + Hound.Secondary.HitTimeSec >= 0.5f);
		TestTrue(TEXT("Hound Swipe2 intact"), CalyxMachines::IsAttackAvailable(Hound.Secondary, 0));
		TestFalse(TEXT("Hound Swipe2 disabled on jaw break (0x01)"), CalyxMachines::IsAttackAvailable(Hound.Secondary, 0x01));
		TestEqual(TEXT("Hound DegradedBrokenMask"), static_cast<int32>(Hound.DegradedBrokenMask), 0x01);

		const FCalMachinePart* Jaw = CalyxMachines::FindPartByBit(ECalMachine::Hound, 0);
		TestNotNull(TEXT("Hound Jaw part (bit 0) exists"), Jaw);
		if (Jaw)
		{
			TestEqual(TEXT("Jaw index/bit is 0"), static_cast<int32>(Jaw->Bit), 0);
			TestTrue(TEXT("Jaw is breakable"), Jaw->bBreakable);
			TestEqual(TEXT("Jaw SoloHp"), Jaw->SoloHp, 438);
			TestEqual(TEXT("Jaw ScalePartHp(1460)"), CalyxMachines::ScalePartHp(*Jaw, 1460), 438);
			TestEqual(TEXT("Jaw ScalePartHp(2256)"), CalyxMachines::ScalePartHp(*Jaw, 2256), 677);
			TestEqual(TEXT("Jaw CritMultiplier"), Jaw->CritMultiplier, 1.75f, 1e-5f);
		}
		const FCalMachinePart* Cell = CalyxMachines::FindPartByBit(ECalMachine::Hound, 1);
		TestNotNull(TEXT("Hound Shock Cell (bit 1) exists"), Cell);
		if (Cell)
		{
			TestEqual(TEXT("Shock Cell index/bit is 1"), static_cast<int32>(Cell->Bit), 1);
			TestTrue(TEXT("Shock Cell flagged"), Cell->bShockCell);
			TestFalse(TEXT("Shock Cell not breakable"), Cell->bBreakable);
		}
	}

	// Fanear: focused pulse 1.45s (blocked by 0x03), lunge 0.55s, fans at bits 0 & 1, sensor weakpoint at bit 2 (0x04)
	{
		const FCalMachine& Fanear = CalyxMachines::Get(ECalMachine::Fanear);
		TestEqualSensitive(TEXT("Fanear Name"), FString(Fanear.Name), FString(TEXT("Fanear")));
		TestEqual(TEXT("Fanear Focus WindupSec"), Fanear.Primary.WindupSec, 1.45f, 1e-5f);
		TestEqual(TEXT("Fanear Lunge DurationSec"), Fanear.Secondary.DurationSec, 0.55f, 1e-5f);
		TestEqual(TEXT("Fanear Primary DisabledByBrokenMask"), static_cast<int32>(Fanear.Primary.DisabledByBrokenMask), 0x03);
		TestEqual(TEXT("Fanear DegradedBrokenMask"), static_cast<int32>(Fanear.DegradedBrokenMask), 0x03);

		TestTrue(TEXT("Fanear pulse available intact"), CalyxMachines::IsAttackAvailable(Fanear.Primary, 0));
		TestFalse(TEXT("Fanear pulse disabled when bit 0 (0x01) broken"), CalyxMachines::IsAttackAvailable(Fanear.Primary, 0x01));
		TestFalse(TEXT("Fanear pulse disabled when bit 1 (0x02) broken"), CalyxMachines::IsAttackAvailable(Fanear.Primary, 0x02));
		TestFalse(TEXT("Fanear pulse disabled when 0x03 broken"), CalyxMachines::IsAttackAvailable(Fanear.Primary, 0x03));
		TestTrue(TEXT("Fanear lunge remains when both fans (0x03) broken"), CalyxMachines::IsAttackAvailable(Fanear.Secondary, 0x03));

		const FCalMachinePart* FanL = CalyxMachines::FindPartByBit(ECalMachine::Fanear, 0);
		const FCalMachinePart* FanR = CalyxMachines::FindPartByBit(ECalMachine::Fanear, 1);
		const FCalMachinePart* Sensor = CalyxMachines::FindPartByBit(ECalMachine::Fanear, 2);
		TestNotNull(TEXT("Fanear bit 0 left fan exists"), FanL);
		TestNotNull(TEXT("Fanear bit 1 right fan exists"), FanR);
		TestNotNull(TEXT("Fanear bit 2 sensor exists"), Sensor);
		if (Sensor && FanL && FanR)
		{
			TestTrue(TEXT("Fan L breakable"), FanL->bBreakable);
			TestTrue(TEXT("Fan R breakable"), FanR->bBreakable);
			TestFalse(TEXT("Sensor unbreakable weakpoint"), Sensor->bBreakable);
			TestTrue(TEXT("Sensor crit in 1.75..2.0"), Sensor->CritMultiplier >= 1.75f && Sensor->CritMultiplier <= 2.0f);
		}
	}

	// Sower: paw windup 1.65s, charge 0.85s (blocked by 0x01), plow break bit 0 (0x01) exposes fuel bit 1 (0x02)
	{
		const FCalMachine& Sower = CalyxMachines::Get(ECalMachine::Sower);
		TestEqualSensitive(TEXT("Sower Name"), FString(Sower.Name), FString(TEXT("Sower")));
		TestEqual(TEXT("Sower Paw WindupSec"), Sower.Primary.WindupSec, 1.65f, 1e-5f);
		TestEqual(TEXT("Sower Charge DurationSec"), Sower.Primary.DurationSec, 0.85f, 1e-5f);
		TestTrue(TEXT("Sower flees when degraded"), Sower.bFleeWhenDegraded);
		TestEqual(TEXT("Sower Primary DisabledByBrokenMask"), static_cast<int32>(Sower.Primary.DisabledByBrokenMask), 0x01);
		TestEqual(TEXT("Sower DegradedBrokenMask"), static_cast<int32>(Sower.DegradedBrokenMask), 0x01);
		TestTrue(TEXT("Sower charge available intact"), CalyxMachines::IsAttackAvailable(Sower.Primary, 0));
		TestFalse(TEXT("Sower charge disabled on plow break (0x01)"), CalyxMachines::IsAttackAvailable(Sower.Primary, 0x01));
		TestFalse(TEXT("Sower has no secondary attack"), CalyxMachines::IsAttackAvailable(Sower.Secondary, 0));

		const FCalMachinePart* Plow = CalyxMachines::FindPartByBit(ECalMachine::Sower, 0);
		const FCalMachinePart* Fuel = CalyxMachines::FindPartByBit(ECalMachine::Sower, 1);
		TestNotNull(TEXT("Sower plow bit 0 exists"), Plow);
		TestNotNull(TEXT("Sower fuel bit 1 exists"), Fuel);
		if (Plow && Fuel)
		{
			TestTrue(TEXT("Plow breakable"), Plow->bBreakable);
			TestTrue(TEXT("Fuel flagged bFuel"), Fuel->bFuel);
			TestEqual(TEXT("Fuel requires 0x01"), static_cast<int32>(Fuel->RequiresBrokenMask), 0x01);
			TestFalse(TEXT("Fuel hidden before plow break"), CalyxMachines::IsPartExposed(*Fuel, 0));
			TestTrue(TEXT("Fuel exposed after plow break (0x01)"), CalyxMachines::IsPartExposed(*Fuel, 0x01));
		}
	}

	// Invalid machine enum fallback
	const ECalMachine BadKind = static_cast<ECalMachine>(99);
	TestFalse(TEXT("Invalid kind fails IsValid"), CalyxMachines::IsValid(BadKind));
	TestEqual(TEXT("Get(invalid) falls back to Hound"), CalyxMachines::Get(BadKind).Kind, ECalMachine::Hound);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxElementsFrostShockTest,
	"Calyx.Machines.ElementsFrostAndShock",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxElementsFrostShockTest::RunTest(const FString& Parameters)
{
	const FCalStatusTuning& St = CalyxMachines::Status();
	TestEqual(TEXT("Frost duration is 8s"), St.FrostDurationSec, 8.0f, 1e-5f);
	TestEqual(TEXT("Frost multiplier is 1.5x (+50%)"), St.FrostDamageMultiplier, 1.5f, 1e-5f);
	TestEqual(TEXT("Shock stun is 3.5s"), St.ShockStunSec, 3.5f, 1e-5f);

	// Frost buildup across cooldown (7s CD), proc -> 8s Brittle (+50% dmg), then expiry.
	{
		FCalElements E;
		const FCalElementResult Hit1 = E.Apply(ECalAction::Frost, 10.0, false, false);
		TestTrue(TEXT("Frost hit 1 applies buildup"), Hit1.bAppliedBuildup);
		TestFalse(TEXT("Frost hit 1 does not proc yet"), Hit1.bFrostTriggered);
		TestFalse(TEXT("Not brittle yet"), E.IsBrittle(10.0));
		TestEqual(TEXT("Damage multiplier 1.0 before brittle"), E.DamageMultiplier(10.0), 1.0f, 1e-5f);
		TestTrue(TEXT("Frost buildup decays after grace"), E.FrostBuildup01(17.0) < E.FrostBuildup01(10.0));
		TestTrue(TEXT("Frost buildup remains enough at 7s CD"), E.FrostBuildup01(17.0) > 0.4f);

		const FCalElementResult Hit2 = E.Apply(ECalAction::Frost, 17.0, false, false);
		TestTrue(TEXT("Frost hit 2 procs Brittle"), Hit2.bFrostTriggered);
		TestTrue(TEXT("Brittle active immediately"), E.IsBrittle(17.0));
		TestEqual(TEXT("Brittle +50% damage multiplier"), E.DamageMultiplier(20.0), 1.5f, 1e-5f);
		TestEqual(TEXT("Brittle remaining ~8s"), E.FrostRemainingSec(17.0), 8.0f, 1e-4f);
		TestEqual(TEXT("Buildup cleared while Brittle"), E.FrostBuildup01(18.0), 0.0f, 1e-5f);
		TestFalse(TEXT("Brittle expires at +8s"), E.IsBrittle(25.0));
		TestEqual(TEXT("Damage multiplier returns to 1.0 after Brittle"), E.DamageMultiplier(25.0), 1.0f, 1e-5f);
	}

	// Un-empowered Slam does NOT accrue shock; Shock Lunge + empowered Slam procs 3.5s stun.
	{
		FCalElements E;
		const FCalElementResult PlainSlam = E.Apply(ECalAction::Slam, 10.0, false, false, false);
		TestFalse(TEXT("Un-empowered Slam accrues no shock"), PlainSlam.bAppliedBuildup);
		TestEqual(TEXT("Shock stays 0 after plain Slam"), E.ShockBuildup01(10.0), 0.0f, 1e-5f);

		const FCalElementResult LungeHit = E.Apply(ECalAction::Lunge, 10.0, false, false);
		TestTrue(TEXT("Shock Lunge accrues shock"), LungeHit.bAppliedBuildup);
		TestFalse(TEXT("Single Lunge does not insta-stun body"), LungeHit.bShockTriggered);

		const FCalElementResult EmpSlam = E.Apply(ECalAction::Slam, 12.0, false, false, true);
		TestTrue(TEXT("Empowered Slam finishes Shock proc"), EmpSlam.bShockTriggered);
		TestFalse(TEXT("Body proc not flagged shock cell instant"), EmpSlam.bShockCellInstant);
		TestEqual(TEXT("Stun duration is 3.5s"), EmpSlam.StunDurationSec, 3.5f, 1e-5f);
		TestTrue(TEXT("IsShocked active at +2s"), E.IsShocked(14.0));
		TestFalse(TEXT("IsShocked expires at +3.5s"), E.IsShocked(15.5));
	}

	// Shock cell insta-stun on Shock only (ignored by non-shock hits).
	{
		FCalElements E;
		const FCalElementResult ArrowOnCell = E.Apply(ECalAction::Arrow, 10.0, true, false);
		TestFalse(TEXT("Plain Arrow on Shock Cell does not stun"), ArrowOnCell.bShockTriggered);
		TestFalse(TEXT("Not shocked by Arrow"), E.IsShocked(10.0));

		const FCalElementResult LungeOnCell = E.Apply(ECalAction::Lunge, 11.0, true, false);
		TestTrue(TEXT("Shock Lunge on Shock Cell insta-stuns"), LungeOnCell.bShockTriggered);
		TestTrue(TEXT("Shock Cell instant flag set"), LungeOnCell.bShockCellInstant);
		TestEqual(TEXT("Shock Cell stun is 3.5s"), LungeOnCell.StunDurationSec, 3.5f, 1e-5f);
		TestTrue(TEXT("Shocked active"), E.IsShocked(12.0));

		// Cannot re-trigger stun while already shocked.
		const FCalElementResult SecondHit = E.Apply(ECalAction::Lunge, 12.0, true, false);
		TestFalse(TEXT("No chain-stun while already shocked"), SecondHit.bShockTriggered);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxElementsFireFuelSafetyTest,
	"Calyx.Machines.ElementsFireFuelAndSafety",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxElementsFireFuelSafetyTest::RunTest(const FString& Parameters)
{
	const FCalStatusTuning& St = CalyxMachines::Status();
	TestEqual(TEXT("Fuel fuse is 2.0s"), St.FuelFuseSec, 2.0f, 1e-5f);

	// Fire buildup + exposed fuel 2s fuse consumed strictly once on server, then Reset restores state.
	FCalElements E;

	// Non-fire hit on exposed fuel does not light fuse.
	const FCalElementResult FrostOnFuel = E.Apply(ECalAction::Frost, 10.0, false, true);
	TestFalse(TEXT("Frost on fuel does not light fuse"), FrostOnFuel.bFuseLit);
	TestFalse(TEXT("Fuse not lit"), E.IsFuelFuseLit(10.0));

	// Fire arrow on exposed fuel lights 2s fuse and accrues Fire buildup.
	const FCalElementResult Fire1 = E.Apply(ECalAction::Fire, 10.0, false, true);
	TestTrue(TEXT("Fire on exposed fuel lights fuse"), Fire1.bFuseLit);
	TestTrue(TEXT("Fire accrues buildup"), Fire1.bAppliedBuildup);
	TestTrue(TEXT("Fuse lit at t=11"), E.IsFuelFuseLit(11.0));
	TestEqual(TEXT("Fuse remaining 1.0s at t=11"), E.FuelFuseRemainingSec(11.0), 1.0f, 1e-4f);
	TestFalse(TEXT("Cannot consume fuse early at t=11.9"), E.TryConsumeFuelExplosion(11.9));

	// Second Fire arrow while fuse is ticking finishes Fire buildup but does NOT re-light or extend fuse.
	const FCalElementResult Fire2 = E.Apply(ECalAction::Fire, 11.0, false, true);
	TestFalse(TEXT("Second Fire does not re-light ticking fuse"), Fire2.bFuseLit);
	TestTrue(TEXT("Second Fire procs Burning status"), Fire2.bFireTriggered);
	TestTrue(TEXT("IsBurning active"), E.IsBurning(11.5));
	TestEqual(TEXT("Original fuse deadline preserved"), E.FuelFuseRemainingSec(11.0), 1.0f, 1e-4f);

	// Consume fuse at t=12.0: fires once, never again.
	TestTrue(TEXT("Fuse ready at t=12.0"), E.IsFuelReadyToDetonate(12.0));
	TestTrue(TEXT("TryConsumeFuelExplosion succeeds once"), E.TryConsumeFuelExplosion(12.0));
	TestTrue(TEXT("Fuel marked consumed"), E.IsFuelConsumed());
	TestFalse(TEXT("TryConsumeFuelExplosion fails second time"), E.TryConsumeFuelExplosion(12.1));

	// Another Fire arrow on fuel after consumption cannot re-light fuse.
	const FCalElementResult Fire3 = E.Apply(ECalAction::Fire, 20.0, false, true);
	TestFalse(TEXT("Consumed fuel cannot re-light"), Fire3.bFuseLit);

	// Reset clears everything cleanly.
	E.Reset();
	TestFalse(TEXT("Reset clears brittle"), E.IsBrittle(10.0));
	TestFalse(TEXT("Reset clears burning"), E.IsBurning(11.5));
	TestFalse(TEXT("Reset clears consumed fuel"), E.IsFuelConsumed());
	TestFalse(TEXT("Reset clears fuse"), E.IsFuelFuseLit(11.0));
	TestEqual(TEXT("Reset clears Fire buildup"), E.FireBuildup01(10.0), 0.0f, 1e-5f);

	// Fresh fuse works after Reset even at Now = 0.0.
	const FCalElementResult Fresh = E.Apply(ECalAction::Fire, 0.0, false, true);
	TestTrue(TEXT("Fuse lights cleanly at Now=0.0"), Fresh.bFuseLit);
	TestTrue(TEXT("Fuse consumes at Now=2.0"), E.TryConsumeFuelExplosion(2.0));

	// Invalid inputs flagged safely.
	const float NaN = std::numeric_limits<float>::quiet_NaN();
	const FCalElementResult BadTime = E.Apply(ECalAction::Frost, static_cast<double>(NaN), false, false);
	TestFalse(TEXT("NaN timestamp ignored"), BadTime.bAppliedBuildup);
	const FCalElementResult BadSkill = E.Apply(static_cast<ECalAction>(99), 5.0, true, true);
	TestFalse(TEXT("Invalid skill ignored"), BadSkill.bAppliedBuildup || BadSkill.bFuseLit || BadSkill.bShockTriggered);
	TestFalse(TEXT("NaN consume ignored"), E.TryConsumeFuelExplosion(static_cast<double>(NaN)));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
