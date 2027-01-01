#include "BellowBull.h"
#include "BellowBullRules.h"
#include "CalyxHuntCredit.h"
#include "CalyxHuntLedger.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FBellowBullArenaAndScalingTest,
	"Calyx.Bull.ArenaAndScaling",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FBellowBullArenaAndScalingTest::RunTest(const FString& Parameters)
{
	using namespace BellowBullRules;

	// Foundry yard bounds & arrival alcove safety
	const FVector Center = DefaultArenaCenter();
	const FVector Home = Center + HomeOffset();
	const FVector Arrival = Center + ArrivalOffset();
	TestTrue(TEXT("Boss home is inside foundry yard"), IsInFoundryYard(Home));
	TestTrue(TEXT("Arrival alcove is inside foundry yard"), IsInFoundryYard(Arrival));
	TestTrue(TEXT("Arrival point is protected in arrival alcove"), IsInArrivalAlcove(Arrival));
	TestFalse(TEXT("Boss home is outside arrival alcove"), IsInArrivalAlcove(Home));
	TestFalse(TEXT("Mid-arena combat floor is outside arrival alcove"), IsInArrivalAlcove(Center + FVector(-1400.0, 0.0, 0.0)));
	TestFalse(TEXT("Emerald Reach origin is outside foundry yard"), IsInFoundryYard(FVector::ZeroVector));
	TestFalse(TEXT("High Z offset is outside foundry yard"), IsInFoundryYard(Center + FVector(0, 0, 900)));

	// Pursuit radius clamp (2350 cm from arena center)
	const FVector FarPoint = Center + FVector(2800.0, 0.0, 40.0);
	const FVector Clamped = ClampToPursuitRadius(FarPoint);
	TestEqual(TEXT("Pursuit clamp limits distance to 2350 cm"), static_cast<float>(FVector::Dist2D(Clamped, Center)), PursuitRadiusCm, 1e-2f);
	TestEqual(TEXT("Pursuit clamp flattens Z to arena floor"), static_cast<float>(Clamped.Z), static_cast<float>(Center.Z), 1e-3f);

	// Rush length clamping against pursuit rim & max 1.6s @ 900 cm/s = 1440 cm
	const float RushTowardCenter = ComputeRushLengthCm(Home, FVector(-1.0, 0.0, 0.0));
	TestEqual(TEXT("Rush inward caps at 1440 cm"), RushTowardCenter, RushMaxLengthCm, 1e-2f);
	TestEqual(TEXT("Max rush duration is 1.6s"), ComputeRushDurationSec(RushTowardCenter), RushMaxDurationSec, 1e-4f);

	const float RushNearRim = ComputeRushLengthCm(Center + FVector(1900.0, 0.0, 0.0), FVector(1.0, 0.0, 0.0));
	TestEqual(TEXT("Rush outward clamps to pursuit rim (450 cm)"), RushNearRim, 450.f, 1e-2f);
	TestEqual(TEXT("Clamped rush duration matches 450/900 = 0.5s"), ComputeRushDurationSec(RushNearRim), 0.5f, 1e-4f);

	// 1..20 player HP & valve scaling
	const int32 Hp1 = ScaleMaxHp(1);
	const int32 Hp4 = ScaleMaxHp(4);
	const int32 Hp20 = ScaleMaxHp(20);
	TestEqual(TEXT("Solo HP matches SoloHp"), Hp1, SoloHp);
	TestTrue(TEXT("4p HP strictly exceeds solo"), Hp4 > Hp1);
	TestTrue(TEXT("20p HP strictly exceeds 4p"), Hp20 > Hp4);
	TestEqual(TEXT("Clamps player count <= 0 to 1"), ScaleMaxHp(0), Hp1);
	TestEqual(TEXT("Clamps player count > 20 to 20"), ScaleMaxHp(25), Hp20);
	TestTrue(TEXT("Valve HP scales monotonically"), ScaleValveHp(Hp20) > ScaleValveHp(Hp4) && ScaleValveHp(Hp4) > ScaleValveHp(Hp1));

	// Mid-fight join scaling preserves damage without undoing progress or killing
	{
		const int32 OldMax = ScaleMaxHp(1);
		const int32 OldHp = OldMax - 400; // 400 dmg dealt (~28.6%)
		const int32 NewMax = ScaleMaxHp(2);
		const int32 NewHp = ScalePoolPreservingDamage(OldHp, OldMax, NewMax);
		TestTrue(TEXT("Join scaling preserves >= original damage dealt"), (NewMax - NewHp) >= 400);
		TestTrue(TEXT("Join scaling keeps boss alive"), NewHp >= 1 && NewHp < NewMax);
		const float OldRatio = static_cast<float>(OldHp) / static_cast<float>(OldMax);
		const float NewRatio = static_cast<float>(NewHp) / static_cast<float>(NewMax);
		TestTrue(TEXT("Join scaling does not heal percentage HP"), NewRatio <= OldRatio + 0.01f);
		TestEqual(TEXT("Full HP scales to full new max"), ScalePoolPreservingDamage(OldMax, OldMax, NewMax), NewMax);
		TestEqual(TEXT("Zero HP stays zero"), ScalePoolPreservingDamage(0, OldMax, NewMax), 0);
	}

	// Non-lethal single-hit guarantees across 1..20 players
	for (int32 Players = 1; Players <= MaxPlayers; ++Players)
	{
		TestTrue(TEXT("Sweep tick non-lethal"), ScaleAttackDamage(BaseSweepTickDamage, Players) < 100);
		TestTrue(TEXT("Rush hit non-lethal"), ScaleAttackDamage(BaseRushDamage, Players) < 100);
		TestTrue(TEXT("Smash hit non-lethal"), ScaleAttackDamage(BaseSmashDamage, Players) < 100);
		TestTrue(TEXT("Unsoaked pressure non-lethal"), ScaleAttackDamage(BasePressureUnsoaked, Players) <= MaxNonLethalSingleHit);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FBellowBullSweepSafeSideTest,
	"Calyx.Bull.SweepSafeSideAndGeometry",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FBellowBullSweepSafeSideTest::RunTest(const FString& Parameters)
{
	using namespace BellowBullRules;

	const FVector Origin = DefaultArenaCenter();
	const FVector Forward(1.0, 0.0, 0.0); // +X forward, -Y left (neg yaw), +Y right (pos yaw)

	// Sweep arc bounds by BrokenMask
	{
		const FSweepArc Full = ComputeSweepArc(0);
		TestTrue(TEXT("Intact sweep active"), Full.bAny);
		TestEqual(TEXT("Intact starts -55"), Full.FromDeg, -55.f, 1e-4f);
		TestEqual(TEXT("Intact ends +55"), Full.ToDeg, 55.f, 1e-4f);

		const FSweepArc LeftBroken = ComputeSweepArc(LeftValveBit);
		TestTrue(TEXT("Left broken sweep still active"), LeftBroken.bAny);
		TestEqual(TEXT("Left broken starts 0"), LeftBroken.FromDeg, 0.f, 1e-4f);
		TestEqual(TEXT("Left broken ends +55"), LeftBroken.ToDeg, 55.f, 1e-4f);

		const FSweepArc RightBroken = ComputeSweepArc(RightValveBit);
		TestTrue(TEXT("Right broken sweep still active"), RightBroken.bAny);
		TestEqual(TEXT("Right broken starts -55"), RightBroken.FromDeg, -55.f, 1e-4f);
		TestEqual(TEXT("Right broken ends 0"), RightBroken.ToDeg, 0.f, 1e-4f);

		const FSweepArc BothBroken = ComputeSweepArc(BothValvesMask);
		TestFalse(TEXT("Both valves broken disables sweep"), BothBroken.bAny);
		TestFalse(TEXT("IsVentJetActive false when both broken"), IsVentJetActive(0.5f, BothValvesMask));
	}

	// Left valve broken (0..+55): -Y side must NEVER be damaged even at -1 deg when jet starts at 0 deg
	{
		const FVector SafeLeftClose = Origin + FVector(500.0, -10.0, 0.0); // ~ -1.15 deg (broken left side!)
		const FVector UnsafeRightStart = Origin + FVector(500.0, 20.0, 0.0); // ~ +2.29 deg (intact right side!)
		const FVector OutOfRange = Origin + FVector(1150.0, 50.0, 0.0); // > 1100 cm length

		for (int32 Step = 0; Step < 24; ++Step)
		{
			const float P0 = static_cast<float>(Step) / 24.f;
			const float P1 = static_cast<float>(Step + 1) / 24.f;
			TestFalse(TEXT("Left safe side never hit when left valve broken"),
				IsPointInClampedSweep(SafeLeftClose, Origin, Forward, P0, P1, LeftValveBit));
		}
		TestTrue(TEXT("Right intact side hit near start of vent"),
			IsPointInClampedSweep(UnsafeRightStart, Origin, Forward, 0.04f, 0.12f, LeftValveBit));
		TestFalse(TEXT("Beyond 1100 cm length never hit"),
			IsPointInClampedSweep(OutOfRange, Origin, Forward, 0.04f, 0.12f, LeftValveBit));
	}

	// Right valve broken (-55..0): +Y side must NEVER be damaged even at +1 deg when jet ends at 0 deg
	{
		const FVector SafeRightClose = Origin + FVector(500.0, 10.0, 0.0); // ~ +1.15 deg (broken right side!)
		const FVector UnsafeLeftStart = Origin + FVector(500.0, -600.0, 0.0); // ~ -50.2 deg (intact left side!)
		for (int32 Step = 0; Step < 24; ++Step)
		{
			const float P0 = static_cast<float>(Step) / 24.f;
			const float P1 = static_cast<float>(Step + 1) / 24.f;
			TestFalse(TEXT("Right safe side never hit when right valve broken"),
				IsPointInClampedSweep(SafeRightClose, Origin, Forward, P0, P1, RightValveBit));
		}
		TestTrue(TEXT("Left intact side hit during right-broken vent"),
			IsPointInClampedSweep(UnsafeLeftStart, Origin, Forward, 0.05f, 0.20f, RightValveBit));
	}

	// Rush corridor (180 cm half-width) & longitudinal swept window
	{
		const FVector InsideCorridor = Origin + FVector(600.0, 170.0, 0.0);
		const FVector OutsideWidth = Origin + FVector(600.0, 195.0, 0.0);
		const FVector FarAhead = Origin + FVector(1200.0, 0.0, 0.0);

		TestTrue(TEXT("Inside 180 cm rush corridor hit as bull passes"),
			IsPointInRushSweep(InsideCorridor, Origin, Forward, 450.f, 540.f));
		TestFalse(TEXT("Outside 180 cm rush half-width missed"),
			IsPointInRushSweep(OutsideWidth, Origin, Forward, 450.f, 540.f));
		TestFalse(TEXT("Target far ahead not hit prematurely"),
			IsPointInRushSweep(FarAhead, Origin, Forward, 0.f, 100.f));
	}

	// Smash circle & 25% impact timing
	{
		TestEqual(TEXT("Smash impact is 25% through smash"), SmashImpactFraction, 0.25f, 1e-5f);
		TestTrue(TEXT("Point inside 480 cm smash circle hit"),
			IsPointInCircle(Origin + FVector(470.0, 0.0, 0.0), Origin, SmashRadiusCm));
		TestFalse(TEXT("Point outside 480 cm smash circle safe"),
			IsPointInCircle(Origin + FVector(495.0, 0.0, 0.0), Origin, SmashRadiusCm));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FBellowBullPressureSoakAndAITest,
	"Calyx.Bull.PressureSoakAndAI",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FBellowBullPressureSoakAndAITest::RunTest(const FString& Parameters)
{
	using namespace BellowBullRules;

	// Solo & group gold pressure ring mitigation
	TestEqual(TEXT("Solo requires 1 soaker"), ComputeRequiredSoakers(1), 1);
	TestEqual(TEXT("Duo requires 2 soakers"), ComputeRequiredSoakers(2), 2);
	TestEqual(TEXT("4p party requires 2 soakers"), ComputeRequiredSoakers(4), 2);
	TestEqual(TEXT("6p group requires 3 soakers"), ComputeRequiredSoakers(6), 3);
	TestEqual(TEXT("20p raid requires 4 soakers"), ComputeRequiredSoakers(20), 4);

	{
		const FPressureOutcome SoloOk = EvaluatePressureCollapse(1, 1, 1);
		const FPressureOutcome SoloMiss = EvaluatePressureCollapse(0, 1, 1);
		TestTrue(TEXT("Solo 1/1 contained"), SoloOk.bContained && !SoloOk.bUnsoakedYardBurst);
		TestTrue(TEXT("Solo 0/1 triggers unsoaked burst"), SoloMiss.bUnsoakedYardBurst && !SoloMiss.bContained);
		TestTrue(TEXT("Contained solo damage strictly lower than unsoaked"), SoloOk.SoakerDamage < SoloMiss.UnsoakedDamage);
		TestTrue(TEXT("Solo unsoaked still non-lethal"), SoloMiss.UnsoakedDamage <= MaxNonLethalSingleHit);
	}

	{
		const FPressureOutcome GroupPartial = EvaluatePressureCollapse(1, 2, 4);
		const FPressureOutcome GroupFull = EvaluatePressureCollapse(2, 2, 4);
		const FPressureOutcome RaidStacked = EvaluatePressureCollapse(6, 4, 20);
		TestFalse(TEXT("1/2 is partial soak"), GroupPartial.bContained || GroupPartial.bUnsoakedYardBurst);
		TestTrue(TEXT("2/2 is fully contained"), GroupFull.bContained);
		TestTrue(TEXT("Sufficient nearby players mitigate damage"), GroupFull.SoakerDamage < GroupPartial.SoakerDamage);
		TestTrue(TEXT("More stacked players split damage further"), RaidStacked.SoakerDamage < GroupFull.SoakerDamage);
		TestTrue(TEXT("Partial soak remains non-lethal"), GroupPartial.SoakerDamage <= MaxNonLethalSingleHit);
	}

	// AI attack selection: both valves broken shuts off sweep and emphasizes ram
	{
		FAttackSelectInput In;
		In.BrokenMask = BothValvesMask;
		In.TargetDistCm = 520.f;
		In.RushAvailableLengthCm = 1100.f;
		In.bFacingTarget = true;
		In.bHasPressureTarget = true;
		In.Now = 30.0;
		In.SweepReadyAt = 0.0;
		In.RushReadyAt = 0.0;
		In.SmashReadyAt = 0.0;
		In.PressureReadyAt = 40.0; // pressure on CD
		TestEqual(TEXT("Both valves broken picks Rush instead of Sweep"), SelectNextAttack(In), EAttackChoice::Rush);

		// Even at close range when Rush is off cooldown and wasn't last move, Ram is emphasized
		In.TargetDistCm = 350.f;
		TestEqual(TEXT("Both valves broken emphasizes Rush at mid-close range"), SelectNextAttack(In), EAttackChoice::Rush);

		// After Rush, switches to Smash in close range and never picks Sweep
		In.LastChoice = EAttackChoice::Rush;
		TestEqual(TEXT("After Rush, picks Smash and never Sweep"), SelectNextAttack(In), EAttackChoice::Smash);
	}

	// Intact valves pick Sweep at mid-range and Pressure when ready
	{
		FAttackSelectInput In;
		In.BrokenMask = 0;
		In.TargetDistCm = 650.f;
		In.RushAvailableLengthCm = 1200.f;
		In.bFacingTarget = true;
		In.bHasPressureTarget = true;
		In.Now = 20.0;
		In.PressureReadyAt = 30.0;
		TestEqual(TEXT("Intact bull opens with Sweep at mid-range"), SelectNextAttack(In), EAttackChoice::Sweep);

		In.Now = 31.0;
		TestEqual(TEXT("Pressure ring chosen when off cooldown"), SelectNextAttack(In), EAttackChoice::Pressure);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FBellowBullThreatReconnectTest,
	"Calyx.Bull.ThreatReconnectAndReset",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FBellowBullThreatReconnectTest::RunTest(const FString& Parameters)
{
	using namespace BellowBullRules;

	FBullThreatLedger Ledger;
	const FString TankId = TEXT("guest-tank-01");
	const FString BowId = TEXT("guest-bow-02");

	Ledger.RecordHit(TankId, 120, 120.f + TauntThreatBonus, 10.0);
	Ledger.RecordHit(BowId, 180, 180.f, 11.0);

	// Tank disconnects for 11.5s (< 12s hold, < 13s ThreatHoldGraceSec): threat & contribution MUST survive!
	Ledger.PruneExpiredThreat(21.5);
	TestTrue(TEXT("Tank threat preserved through 11.5s disconnect"), Ledger.HasThreat(TankId));
	TestEqual(TEXT("Tank contribution preserved"), Ledger.GetContribution(TankId), 120);
	TestEqual(TEXT("Participant count preserved"), Ledger.ParticipantCount(), 2);

	// Tank returns at t=21.5: still wins threat over Bow!
	const FVector Center = DefaultArenaCenter();
	const FTargetCandidate Candidates[2] = {
		{ BowId, Center + FVector(100.0, 0.0, 0.0) },
		{ TankId, Center + FVector(200.0, 0.0, 0.0) },
	};
	const int32 Picked = Ledger.SelectTargetIndex(Candidates, Center, FString(), 0.0, FString(), 21.5);
	TestEqual(TEXT("Returning tank retains top threat"), Picked, 1);

	// Active Taunt overrides higher threat
	const int32 TauntPicked = Ledger.SelectTargetIndex(Candidates, Center, BowId, 25.0, TankId, 22.0);
	TestEqual(TEXT("Taunt forces target override"), TauntPicked, 0);

	// After 14s absent (> ThreatHoldGraceSec), stale threat prunes while contribution stays until reset
	Ledger.PruneExpiredThreat(26.0);
	TestFalse(TEXT("Stale tank threat pruned past hold grace"), Ledger.HasThreat(TankId));
	TestEqual(TEXT("Contribution remains until full encounter reset"), Ledger.GetContribution(TankId), 120);
	const FString Helper(TEXT("rescue-only"));
	TestFalse(TEXT("A bystander cannot earn support credit from an unrelated injury"), Ledger.RecordRescue(Helper, TEXT("observer")));
	TestFalse(TEXT("A self-revive does not count"), Ledger.RecordRescue(BowId, BowId));
	TestTrue(TEXT("A healer can qualify without ever attacking"), Ledger.RecordRescue(Helper, TankId));
	TestTrue(TEXT("Repeat rescues preserve the original credit"), Ledger.RecordRescue(Helper, BowId));
	TestEqual(TEXT("One additional contributor"), Ledger.ParticipantCount(), 3);
	TestEqual(TEXT("Support is not credited as damage"), Ledger.GetContribution(Helper), 0);
	TestFalse(TEXT("Support does not inherit the tank's threat"), Ledger.HasThreat(Helper));
	TestTrue(TEXT("A fighter can also rescue"), Ledger.RecordRescue(TankId, BowId));
	TestEqual(TEXT("Existing damage preserved"), Ledger.GetContribution(TankId), 120);

	// Full reset clears both threat and contribution
	Ledger.Reset();
	TestEqual(TEXT("Reset clears participants"), Ledger.ParticipantCount(), 0);
	TestEqual(TEXT("Reset clears active threat"), Ledger.ActiveThreatCount(), 0);
	TestEqual(TEXT("Reset clears contribution"), Ledger.GetContribution(TankId), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FBellowBullSalvageBridgeTest,
	"Calyx.Bull.SalvageBridge",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FBellowBullSalvageBridgeTest::RunTest(const FString& Parameters)
{
	using namespace BellowBullRules;

	const FString Kind(TEXT("bellow_bull"));
	TestTrue(TEXT("bellow_bull is a valid ledger kind"), FCalHuntLedger::IsValidStableId(Kind, FCalHuntLedger::MaxKindLength));
	TestEqual(TEXT("2-bit broken-valve mask matches ledger eligible mask"),
		static_cast<int32>(BothValvesMask), static_cast<int32>(FCalHuntLedger::EligiblePartMask));
	TestTrue(TEXT("Loot claim radius clears bull body"), ABellowBull::LootClaimRadius > BodyRadiusCm);
	TestEqual(TEXT("Loot claim vertical tolerance matches 240 cm convention"), ABellowBull::MaxLootClaimDeltaZCm, 240.f, 1e-4f);

	// 2-bit broken-valve mask -> 1..3 salvage units
	TestEqual(TEXT("Intact valves -> 1 salvage"), FCalHuntLedger::ComputeSalvageUnits(0x00u), 1);
	TestEqual(TEXT("Left valve broken -> 2 salvage"), FCalHuntLedger::ComputeSalvageUnits(LeftValveBit), 2);
	TestEqual(TEXT("Right valve broken -> 2 salvage"), FCalHuntLedger::ComputeSalvageUnits(RightValveBit), 2);
	TestEqual(TEXT("Both valves broken -> 3 salvage"), FCalHuntLedger::ComputeSalvageUnits(BothValvesMask), 3);

	FCalyxHuntCredit Credit;
	FCalHuntLedger HuntLedger;

	const FString TankId(TEXT("guest-bull-tank"));
	const FString RevivedReturnedId(TEXT("guest-bull-revived-returned"));
	const FString SpectatorId(TEXT("guest-bull-spectator"));
	const FString RecycledSeatId(TEXT("guest-bull-new-seat"));

	Credit.Participate(FString());
	Credit.Participate(TankId);
	Credit.Participate(RevivedReturnedId);
	Credit.Participate(TankId, ECalyxWeapon::Pulse);
	Credit.Participate(TankId, ECalyxWeapon::Spear);
	Credit.Participate(TankId); // a later non-weapon event cannot move mastery
	TestTrue(TEXT("Last contributing weapon survives until claim"), Credit.EarnedWith(TankId).Get(ECalyxWeapon::Maul) == ECalyxWeapon::Spear);
	TestFalse(TEXT("Another player cannot inherit the weapon"), Credit.EarnedWith(RevivedReturnedId).IsSet());
	TestEqual(TEXT("Only real unique contributors counted"), Credit.Num(), 2);

	// Spectator and recycled-seat occupant cannot claim
	TestFalse(TEXT("Spectator has no salvage right"), Credit.CanClaim(SpectatorId));
	TestFalse(TEXT("Recycled seat guest has no salvage right"), Credit.CanClaim(RecycledSeatId));

	// Life 1: both valves broken (0x03) -> +3 salvage each, no mantle, unique per (GuestId, LifeKey)
	const FString Life1 = Credit.LifeKey();
	TestFalse(TEXT("Life 1 key is non-empty"), Life1.IsEmpty());

	const uint8 EarnedMask1 = static_cast<uint8>((BothValvesMask | 0x04u) & BothValvesMask);
	int32 TankTotal = 0;
	TestTrue(TEXT("Tank can claim life 1"), Credit.CanClaim(TankId));
	TestTrue(TEXT("Tank ledger grant commits for bellow_bull"), HuntLedger.Grant(TankId, Life1, Kind, EarnedMask1, false, TankTotal));
	TestTrue(TEXT("Tank credit marked claimed"), Credit.Claim(TankId));
	TestEqual(TEXT("Tank earned 3 salvage (base + 2 broken valves)"), TankTotal, 3);
	TestFalse(TEXT("Tank cannot claim twice on same life"), Credit.CanClaim(TankId));

	int32 DupTotal = 999;
	TestFalse(TEXT("Ledger rejects duplicate bellow_bull grant for same life"), HuntLedger.Grant(TankId, Life1, Kind, EarnedMask1, false, DupTotal));
	TestEqual(TEXT("OutTotal untouched on rejected duplicate"), DupTotal, 999);

	int32 ReturnedTotal = 0;
	TestTrue(TEXT("Revived / reconnected guest retains claim right"), Credit.CanClaim(RevivedReturnedId));
	TestTrue(TEXT("Revived / reconnected guest ledger grant commits"), HuntLedger.Grant(RevivedReturnedId, Life1, Kind, EarnedMask1, false, ReturnedTotal));
	TestTrue(TEXT("Revived / reconnected credit marked claimed"), Credit.Claim(RevivedReturnedId));
	TestEqual(TEXT("Revived / reconnected guest earned 3 salvage"), ReturnedTotal, 3);

	// Bellow-Bull never grants Scrap-Hound mantle
	int32 RestoredTotal = 0;
	bool bOwnsMantle = true;
	bool bEquippedMantle = true;
	TestTrue(TEXT("Restore succeeds for Tank"), HuntLedger.Restore(TankId, RestoredTotal, bOwnsMantle, bEquippedMantle));
	TestEqual(TEXT("Restored Tank salvage matches"), RestoredTotal, 3);
	TestFalse(TEXT("Bellow-Bull does not grant mantle"), bOwnsMantle);
	TestFalse(TEXT("Bellow-Bull does not equip mantle"), bEquippedMantle);

	// Reset clears prior participants and allocates a fresh server life key
	Credit.Reset();
	TestFalse(TEXT("Mastery attribution resets on the next life"), Credit.EarnedWith(TankId).IsSet());
	TestEqual(TEXT("Reset clears credit participants"), Credit.Num(), 0);
	TestFalse(TEXT("Prior contributor cannot claim after reset"), Credit.CanClaim(TankId));

	Credit.Participate(TankId);
	const FString Life2 = Credit.LifeKey();
	TestFalse(TEXT("Life 2 key is non-empty"), Life2.IsEmpty());
	TestNotEqual(TEXT("Reset produces a fresh encounter life key"), Life2, Life1);

	TestTrue(TEXT("Tank can claim life 2 with 1 broken valve"), HuntLedger.Grant(TankId, Life2, Kind, LeftValveBit, false, TankTotal));
	TestTrue(TEXT("Life 2 credit marked claimed"), Credit.Claim(TankId));
	TestEqual(TEXT("Tank cumulative salvage = 3 + 2 = 5"), TankTotal, 5);

	// Verify audit_log rows match bellow_bull kind, 2-bit masks, and zero mantle grants
	TArray<FCalHuntAuditRow> AuditRows;
	TestTrue(TEXT("ReadAuditLog succeeds"), HuntLedger.ReadAuditLog(AuditRows));
	TestEqual(TEXT("Exactly 3 committed audit rows (no duplicate row)"), AuditRows.Num(), 3);
	if (AuditRows.Num() == 3)
	{
		TestEqual(TEXT("Audit[0] action"), AuditRows[0].Action, FString(TEXT("hunt_grant")));
		TestEqual(TEXT("Audit[0] kind"), AuditRows[0].Kind, Kind);
		TestEqual(TEXT("Audit[0] mask"), static_cast<int32>(AuditRows[0].SalvageMask), static_cast<int32>(BothValvesMask));
		TestEqual(TEXT("Audit[0] delta"), AuditRows[0].SalvageDelta, 3);
		TestEqual(TEXT("Audit[0] encounter key"), AuditRows[0].EncounterKey, Life1);
		TestFalse(TEXT("Audit[0] no mantle"), AuditRows[0].bOwnsMantle);

		TestEqual(TEXT("Audit[1] guest"), AuditRows[1].GuestId, RevivedReturnedId);
		TestEqual(TEXT("Audit[1] kind"), AuditRows[1].Kind, Kind);

		TestEqual(TEXT("Audit[2] encounter key"), AuditRows[2].EncounterKey, Life2);
		TestEqual(TEXT("Audit[2] mask"), static_cast<int32>(AuditRows[2].SalvageMask), static_cast<int32>(LeftValveBit));
		TestEqual(TEXT("Audit[2] delta"), AuditRows[2].SalvageDelta, 2);
		TestEqual(TEXT("Audit[2] cumulative total"), AuditRows[2].SalvageTotal, 5);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
