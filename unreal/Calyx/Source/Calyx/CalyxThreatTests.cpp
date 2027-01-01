#include "CalyxThreat.h"
#include "BellowBullRules.h"
#include "CalyxElements.h"
#include "CalyxMachineData.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxThreatTauntGuardAndHysteresisTest,
	"Calyx.Threat.TauntGuardAndHysteresis",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxThreatTauntGuardAndHysteresisTest::RunTest(const FString& Parameters)
{
	using namespace CalyxThreat;

	// Vanguard actions carry elevated threat multipliers; non-Vanguard actions stay 1.0x.
	TestTrue(TEXT("Spear thrust threat > 1.0x"), ActionThreatMultiplier(ECalAction::Thrust1) > 1.0f);
	TestTrue(TEXT("Shock Lunge threat > Thrust"), ActionThreatMultiplier(ECalAction::Lunge) > ActionThreatMultiplier(ECalAction::Thrust1));
	TestTrue(TEXT("Empowered Slam threat > plain Slam"), ActionThreatMultiplier(ECalAction::Slam, true) > ActionThreatMultiplier(ECalAction::Slam, false));
	TestEqual(TEXT("Bow arrow threat is 1.0x"), ActionThreatMultiplier(ECalAction::Arrow), 1.0f, 1e-5f);
	TestEqual(TEXT("Maul swing threat is 1.0x"), ActionThreatMultiplier(ECalAction::MaulSwing), 1.0f, 1e-5f);
	TestEqual(TEXT("Pulse bolt threat is 1.0x"), ActionThreatMultiplier(ECalAction::PulseBolt), 1.0f, 1e-5f);

	// Reliable Taunt snap-to-top + Guard block threat + hysteresis on FCalyxThreatTable.
	FCalyxThreatTable Table;
	const FString TankId(TEXT("guest-vanguard"));
	const FString DpsId(TEXT("guest-bruiser"));
	const FVector Origin = FVector::ZeroVector;
	const FCalyxThreatTable::FCandidate Candidates[2] = {
		{ DpsId, FVector(200.0, 0.0, 0.0) },
		{ TankId, FVector(200.0, 0.0, 0.0) },
	};

	// DPS builds a massive lead (1000 threat) before Tank taunts.
	Table.RecordHit(DpsId, 1000, 1000.f, 10.0);
	TestEqual(TEXT("DPS initially holds aggro"),
		Table.SelectTargetIndex(Candidates, Origin, FString(), 0.0, FString(), 10.0), 0);

	// Tank taunts with small damage (18): snaps strictly above DPS threat * 1.10 + 45.
	Table.RecordTaunt(TankId, 18, 120.f, 11.0);
	TestTrue(TEXT("Taunt snaps Tank strictly above DPS threat"), Table.GetThreat(TankId) > Table.GetThreat(DpsId));
	TestEqual(TEXT("Tank holds top threat ratio 1.0"), Table.GetThreatRatio(TankId), 1.0f, 1e-4f);
	TestTrue(TEXT("DPS threat ratio < 1.0 after Taunt"), Table.GetThreatRatio(DpsId) < 0.95f && Table.GetThreatRatio(DpsId) > 0.75f);

	// Even after forced Taunt fixation ends (TauntedUntil=14.2, Now=15.0), Tank retains aggro!
	TestEqual(TEXT("Tank keeps aggro after fixation expires"),
		Table.SelectTargetIndex(Candidates, Origin, TankId, 14.2, TankId, 15.0), 1);

	// Sustained focus hysteresis: DPS slightly exceeding Tank (< 10% + flat) does NOT flip aggro off sticky Tank.
	const float TankThreat = Table.GetThreat(TankId);
	const float SmallOvertake = (TankThreat - Table.GetThreat(DpsId)) + 30.f;
	Table.RecordHit(DpsId, 30, SmallOvertake, 16.0);
	TestTrue(TEXT("DPS raw threat slightly exceeds Tank"), Table.GetThreat(DpsId) > TankThreat);
	TestEqual(TEXT("Hysteresis prevents rapid target ping-pong"),
		Table.SelectTargetIndex(Candidates, Origin, FString(), 0.0, TankId, 16.0), 1);

	// Kinetic Guard block rewards sustained threat WITHOUT adding fake damage contribution.
	const int32 ContribBeforeGuard = Table.GetContribution(TankId);
	const float GuardGain = ComputeGuardBlockThreat(40, 1.25f);
	TestTrue(TEXT("Guard block threat is positive"), GuardGain >= GuardBlockThreatMin);
	Table.RecordGuardBlock(TankId, GuardGain, 17.0);
	TestEqual(TEXT("Guard block creates zero fake damage"), Table.GetContribution(TankId), ContribBeforeGuard);
	TestTrue(TEXT("Guard block restores Tank threat lead"), Table.GetThreat(TankId) > Table.GetThreat(DpsId));

	// 12s reconnect hold grace (ThreatHoldGraceSec = 13s): threat survives at +11.5s, prunes past +13s.
	Table.PruneExpiredThreat(28.5);
	TestTrue(TEXT("Tank threat survives 11.5s disconnect"), Table.HasThreat(TankId));
	Table.PruneExpiredThreat(31.0);
	TestFalse(TEXT("Stale threat prunes past 13s grace"), Table.HasThreat(TankId));
	TestEqual(TEXT("Contribution persists until Reset"), Table.GetContribution(TankId), ContribBeforeGuard);

	Table.Reset();
	TestEqual(TEXT("Reset clears active threat"), Table.ActiveThreatCount(), 0);
	TestEqual(TEXT("Reset clears participants"), Table.ParticipantCount(), 0);

	// Verify matching BellowBullRules::FBullThreatLedger Taunt & Guard behavior.
	BellowBullRules::FBullThreatLedger BullLedger;
	BullLedger.RecordHit(DpsId, 800, 800.f, 20.0);
	BullLedger.RecordTaunt(TankId, 18, 220.f, 21.0);
	TestTrue(TEXT("Bull Taunt snaps Tank above DPS"), BullLedger.GetThreat(TankId) > BullLedger.GetThreat(DpsId));
	BullLedger.RecordGuardBlock(TankId, ComputeGuardBlockThreat(34, 1.0f), 22.0);
	TestEqual(TEXT("Bull guard block adds zero fake damage"), BullLedger.GetContribution(TankId), 18);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxThreatHealingAndSupportCreditTest,
	"Calyx.Threat.HealingAndSupportCredit",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxThreatHealingAndSupportCreditTest::RunTest(const FString& Parameters)
{
	using namespace CalyxThreat;

	// Modest healing threat scaling
	TestEqual(TEXT("Zero restored HP -> 0 threat"), ComputeHealingThreat(0, 1.0f), 0.f, 1e-5f);
	TestEqual(TEXT("Negative restored HP -> 0 threat"), ComputeHealingThreat(-10, 1.0f), 0.f, 1e-5f);
	TestEqual(TEXT("40 effective HP -> 14 beam threat"), ComputeHealingThreat(40, 1.0f), 14.f, 1e-4f);
	TestEqual(TEXT("Circle credits effective HP only"), ComputeHealingThreat(10, 1.f, ECalAction::Circle), 3.5f, 1e-4f);
	TestEqual(TEXT("Purge includes the caster's threat scale"), ComputeHealingThreat(28, 1.5f, ECalAction::Purge), 14.7f, 1e-4f);
	TestTrue(TEXT("Healing threat stays modest relative to HP restored"), ComputeHealingThreat(50, 1.0f) < 50.f);

	auto VerifyTable = [&](auto& Ledger, const TCHAR* Label)
	{
		const FString TankId(TEXT("guest-tank"));
		const FString MenderId(TEXT("guest-mender"));
		const FString BystanderId(TEXT("guest-bystander"));
		const FString SecondHealerId(TEXT("guest-mender-2"));

		bool bCredit = false;
		// Healing a bystander who has NOT contributed fails completely.
		TestFalse(FString::Printf(TEXT("%s: reject healing non-contributor"), Label),
			Ledger.RecordHealing(MenderId, BystanderId, 40, 20.f, 10.0, bCredit));
		TestFalse(FString::Printf(TEXT("%s: no credit from non-contributor"), Label), bCredit);
		TestFalse(FString::Printf(TEXT("%s: no threat from non-contributor"), Label), Ledger.HasThreat(MenderId));

		// Tank deals real combat damage at t=10.
		Ledger.RecordHit(TankId, 150, 200.f, 10.0);

		// Self-heal is rejected.
		TestFalse(FString::Printf(TEXT("%s: reject self-heal"), Label),
			Ledger.RecordHealing(TankId, TankId, 30, 15.f, 12.0, bCredit));

		// Overheal (0 effective HP) is rejected.
		TestFalse(FString::Printf(TEXT("%s: reject zero effective HP"), Label),
			Ledger.RecordHealing(MenderId, TankId, 0, 10.f, 12.0, bCredit));

		// Small 10 HP heal (< MinHealingCreditHp=20): generates modest threat, does NOT grant loot credit yet.
		TestTrue(FString::Printf(TEXT("%s: accept small real heal on recent fighter"), Label),
			Ledger.RecordHealing(MenderId, TankId, 10, 5.f, 12.0, bCredit));
		TestFalse(FString::Printf(TEXT("%s: below anti-farm threshold grants no credit yet"), Label), bCredit);
		TestEqual(FString::Printf(TEXT("%s: modest threat recorded"), Label), Ledger.GetThreat(MenderId), 5.f, 1e-4f);
		TestEqual(FString::Printf(TEXT("%s: participant count stays 1 before threshold"), Label), Ledger.ParticipantCount(), 1);

		// Second 12 HP heal reaches 22 >= 20 -> earns support credit ONCE with ZERO fake damage.
		TestTrue(FString::Printf(TEXT("%s: second heal crosses credit threshold"), Label),
			Ledger.RecordHealing(MenderId, TankId, 12, 6.f, 14.0, bCredit));
		TestTrue(FString::Printf(TEXT("%s: newly earned support credit flagged"), Label), bCredit);
		TestEqual(FString::Printf(TEXT("%s: participant count becomes 2"), Label), Ledger.ParticipantCount(), 2);
		TestEqual(FString::Printf(TEXT("%s: zero fake damage for healer"), Label), Ledger.GetContribution(MenderId), 0);
		TestEqual(FString::Printf(TEXT("%s: cumulative threat matches"), Label), Ledger.GetThreat(MenderId), 11.f, 1e-4f);

		// Subsequent heal does not re-flag newly earned credit.
		TestTrue(FString::Printf(TEXT("%s: third heal applies threat"), Label),
			Ledger.RecordHealing(MenderId, TankId, 20, 10.f, 16.0, bCredit));
		TestFalse(FString::Printf(TEXT("%s: credit not double-flagged"), Label), bCredit);

		// Anti-chain farming: a second healer healing the first healer (0 damage contribution) is REJECTED.
		TestFalse(FString::Printf(TEXT("%s: healer-healing-healer chain rejected"), Label),
			Ledger.RecordHealing(SecondHealerId, MenderId, 40, 20.f, 17.0, bCredit));
		TestFalse(FString::Printf(TEXT("%s: second healer earns no threat"), Label), Ledger.HasThreat(SecondHealerId));

		// Stale contribution (> 15s since Tank last damaged) is rejected.
		TestFalse(FString::Printf(TEXT("%s: stale patient contribution rejected"), Label),
			Ledger.RecordHealing(SecondHealerId, TankId, 30, 15.f, 30.0, bCredit));

		// Reset clears healing totals and support state.
		Ledger.Reset();
		TestEqual(FString::Printf(TEXT("%s: reset clears healing done"), Label), Ledger.GetHealingDone(MenderId), 0);
		TestEqual(FString::Printf(TEXT("%s: reset clears participants"), Label), Ledger.ParticipantCount(), 0);
	};

	FCalyxThreatTable MachineTable;
	VerifyTable(MachineTable, TEXT("MachineTable"));

	BellowBullRules::FBullThreatLedger BullLedger;
	VerifyTable(BullLedger, TEXT("BullLedger"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxThreatCueAndMarkTest,
	"Calyx.Threat.CueReplicationAndMark",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxThreatCueAndMarkTest::RunTest(const FString& Parameters)
{
	using namespace CalyxThreat;

	// Replicated threat cue quantization and delta throttling (zero redundant updates).
	FCalyxThreatCueRep Cue;
	TestFalse(TEXT("Empty cue has no aggro on seat 0"), Cue.HasAggroSeat(0));
	TestEqual(TEXT("Empty cue ratio is 0"), Cue.GetSeatRatio(0), 0.f, 1e-5f);

	const uint16 Initial[2] = {
		PackSeatRatio(0, QuantizeRatio(1.0f)),
		PackSeatRatio(1, QuantizeRatio(0.5f)),
	};
	TestTrue(TEXT("Initial cue update mutates"), UpdateThreatCue(Cue, 0, Initial));
	TestTrue(TEXT("Seat 0 has aggro"), Cue.HasAggroSeat(0));
	TestFalse(TEXT("Seat 1 does not have aggro"), Cue.HasAggroSeat(1));
	TestEqual(TEXT("Seat 0 ratio ~1.0"), Cue.GetSeatRatio(0), 1.0f, 0.01f);
	TestEqual(TEXT("Seat 1 ratio ~0.5"), Cue.GetSeatRatio(1), 0.5f, 0.01f);

	// Sub-threshold ratio jitter (<= 3/255) does NOT dirty the replicated cue.
	const uint16 TinyShift[2] = {
		PackSeatRatio(0, 255u),
		PackSeatRatio(1, static_cast<uint8>(QuantizeRatio(0.5f) + 2u)),
	};
	TestFalse(TEXT("Sub-threshold jitter skips net update"), UpdateThreatCue(Cue, 0, TinyShift));

	// Meaningful shift (>= 4/255) DOES update.
	const uint16 RealShift[2] = {
		PackSeatRatio(0, 255u),
		PackSeatRatio(1, static_cast<uint8>(QuantizeRatio(0.5f) + 12u)),
	};
	TestTrue(TEXT("Meaningful threat shift updates cue"), UpdateThreatCue(Cue, 0, RealShift));

	// Aggro handoff immediately updates even with identical ratios.
	TestTrue(TEXT("Aggro seat change updates cue"), UpdateThreatCue(Cue, 1, RealShift));
	TestTrue(TEXT("Seat 1 now has aggro"), Cue.HasAggroSeat(1));

	// Resetting to empty updates once, then stays clean.
	TestTrue(TEXT("Clearing cue mutates once"), UpdateThreatCue(Cue, FCalyxThreatCueRep::NoSeat, {}));
	TestFalse(TEXT("Repeated clear is a no-op"), UpdateThreatCue(Cue, FCalyxThreatCueRep::NoSeat, {}));

	// Replicated Hunter's Mark epoch, expiry, and allied seat-mask scoping.
	FCalyxMarkRep Mark;
	Mark.Epoch = 3;
	Mark.SeatMask = (1u << 0) | (1u << 2); // Caster at seat 0 + Ally at seat 2
	Mark.EndTime = 18.0; // 8s from t=10

	TestTrue(TEXT("Mark active during 8s window on matching epoch"), Mark.IsActive(3, 14.0));
	TestFalse(TEXT("Mark inactive at exact expiry"), Mark.IsActive(3, 18.0));
	TestFalse(TEXT("Mark inactive on new encounter epoch"), Mark.IsActive(4, 14.0));
	TestTrue(TEXT("Mark visible to caster seat 0"), Mark.MatchesSeat(0));
	TestTrue(TEXT("Mark visible to allied seat 2"), Mark.MatchesSeat(2));
	TestFalse(TEXT("Mark hidden from non-allied seat 1"), Mark.MatchesSeat(1));

	// Marked weak hits gain +20% final damage; body hits & unmarked weak hits stay exact.
	TestEqual(TEXT("Marked weak hit gains +20%"), ApplyMarkedWeakDamage(100, true, true), 120);
	TestEqual(TEXT("Marked body hit gets +0%"), ApplyMarkedWeakDamage(100, false, true), 100);
	TestEqual(TEXT("Unmarked weak hit gets +0%"), ApplyMarkedWeakDamage(100, true, false), 100);
	TestEqual(TEXT("Zero damage stays 0"), ApplyMarkedWeakDamage(0, true, true), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxThreatRoleElementsTest,
	"Calyx.Threat.RoleElementsAndReactions",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxThreatRoleElementsTest::RunTest(const FString& Parameters)
{
	// Cryo Nova accumulates Frost -> 8s Brittle (+50% dmg).
	{
		FCalElements E;
		const FCalElementResult N1 = E.Apply(ECalAction::Nova, 10.0, false, false, false, 1.0f);
		TestTrue(TEXT("Nova 1 builds Frost"), N1.bAppliedBuildup);
		TestFalse(TEXT("Nova 1 alone does not proc Brittle"), N1.bFrostTriggered);

		TestEqual(TEXT("Nova adds 65 Frost"), E.FrostBuildup01(10.0), 0.65f, 1e-5f);
		const FCalElementResult N2 = E.Apply(ECalAction::Nova, 12.0, false, false, false, 1.0f);
		TestTrue(TEXT("Nova 2 triggers Brittle"), N2.bFrostTriggered);
		TestTrue(TEXT("Machine is Brittle after 2 Novas"), E.IsBrittle(15.0));
		TestEqual(TEXT("Brittle multiplier is 1.5x"), E.DamageMultiplier(15.0), 1.5f, 1e-5f);
	}

	// Blaze Bomb / ground pool lights exposed fuel fuse once and builds Fire -> Burning.
	{
		FCalElements E;
		const FCalElementResult B1 = E.Apply(ECalAction::Blaze, 20.0, false, true, false);
		TestTrue(TEXT("Blaze lights exposed fuel fuse"), B1.bFuseLit);
		TestTrue(TEXT("Blaze builds Fire"), B1.bAppliedBuildup);
		TestFalse(TEXT("Single Blaze tick does not finish Burning"), B1.bFireTriggered);
		TestTrue(TEXT("Fuse lit"), E.IsFuelFuseLit(21.0));

		const FCalElementResult B2 = E.Apply(ECalAction::Blaze, 21.0, false, true, false);
		TestFalse(TEXT("Second Blaze tick does not re-light ticking fuse"), B2.bFuseLit);
		TestEqual(TEXT("Two ticks build 40 Fire"), E.FireBuildup01(21.0), 0.4f, 1e-5f);
		TestFalse(TEXT("Second tick still building"), B2.bFireTriggered);
		E.Apply(ECalAction::Blaze, 21.25, false, true, false);
		E.Apply(ECalAction::Blaze, 21.5, false, true, false);
		TestFalse(TEXT("Burn has not started early"), E.IsBurning(21.5));
		TestTrue(TEXT("Fifth tick ignites at 100"), E.Apply(ECalAction::Blaze, 21.75, false, true, false).bFireTriggered);
		TestTrue(TEXT("Burning active"), E.IsBurning(22.0));
		TestTrue(TEXT("Fuel detonates at +2s"), E.TryConsumeFuelExplosion(22.0));
		TestFalse(TEXT("Fuel detonates strictly once"), E.TryConsumeFuelExplosion(22.1));
	}

	// Shock Tether builds Shock (and instant-stuns Shock Cells).
	{
		FCalElements E;
		const FCalElementResult T1 = E.Apply(ECalAction::Tether, 30.0, false, false, false);
		TestTrue(TEXT("Tether builds Shock"), T1.bAppliedBuildup);
		TestFalse(TEXT("Single Tether on body does not fill Shock"), T1.bShockTriggered);

		TestEqual(TEXT("Tether adds 55 Shock"), E.ShockBuildup01(30.0), 0.55f, 1e-5f);
		const FCalElementResult T2 = E.Apply(ECalAction::Tether, 31.0, false, false, false);
		TestTrue(TEXT("Second Tether fills Shock stun"), T2.bShockTriggered);
		TestTrue(TEXT("Shocked active"), E.IsShocked(32.0));

		FCalElements CellE;
		const FCalElementResult CellT = CellE.Apply(ECalAction::Tether, 30.0, true, false, false);
		TestTrue(TEXT("Tether on Shock Cell insta-stuns"), CellT.bShockTriggered && CellT.bShockCellInstant);
	}

	// Each Overload Beam pulse builds ten Shock on an ordinary body hit.
	{
		FCalElements E;
		for (int32 Pulse = 1; Pulse <= 10; ++Pulse)
		{
			const double Now = 40.0 + Pulse * .2;
			const FCalElementResult R = E.Apply(ECalAction::Beam, Now, false, false, false);
			TestTrue(TEXT("Beam pulse builds Shock"), R.bAppliedBuildup);
			TestEqual(TEXT("Tenth pulse reaches threshold"), R.bShockTriggered, Pulse == 10);
			if (Pulse < 10) TestEqual(TEXT("Per-pulse buildup"), E.ShockBuildup01(Now), Pulse * 0.1f, 1e-5f);
		}
	}

	// Shock-Maul builds Shock ONLY while Overdrive is active (bEmpowered=true).
	{
		FCalElements PlainE;
		const FCalElementResult PlainSwing = PlainE.Apply(ECalAction::MaulSwing, 50.0, true, false, false);
		TestFalse(TEXT("Plain MaulSwing without Overdrive builds no Shock"), PlainSwing.bAppliedBuildup);
		TestFalse(TEXT("Plain MaulSwing does not trigger Shock Cell"), PlainSwing.bShockTriggered);

		FCalElements OdE;
		const FCalElementResult OdSmash1 = OdE.Apply(ECalAction::MaulSmash, 50.0, false, false, true);
		TestEqual(TEXT("Overdrive heavy adds 25 Shock"), OdE.ShockBuildup01(50.0), 0.25f, 1e-5f);
		const FCalElementResult OdLeap = OdE.Apply(ECalAction::Leap, 51.0, false, false, true);
		const FCalElementResult OdCleave = OdE.Apply(ECalAction::Cleave, 52.0, false, false, true);
		const FCalElementResult OdWhirl = OdE.Apply(ECalAction::Whirlwind, 53.0, false, false, true);
		TestTrue(TEXT("Overdrive Maul hits build Shock"), OdSmash1.bAppliedBuildup && OdLeap.bAppliedBuildup && OdCleave.bAppliedBuildup);
		TestTrue(TEXT("Sustained Overdrive Maul hits trigger Shock stun"), OdWhirl.bShockTriggered);

		FCalElements Spin;
		Spin.Apply(ECalAction::Whirlwind, 52.0, false, false, true);
		TestEqual(TEXT("Overdrive spin adds 25 Shock"), Spin.ShockBuildup01(52.0), 0.25f, 1e-5f);
		FCalElements OdCellE;
		const FCalElementResult OdCell = OdCellE.Apply(ECalAction::MaulSwing, 50.0, true, false, true);
		TestTrue(TEXT("Overdrive MaulSwing on Shock Cell insta-stuns"), OdCell.bShockTriggered && OdCell.bShockCellInstant);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
