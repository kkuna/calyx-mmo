#include "CalyxCombatComponent.h"
#include "CalyxCombatStats.h"
#include "CalyxBowView.h"
#include "CalyxHuntCredit.h"
#include "CalyxElements.h"
#include "Misc/AutomationTest.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
FCalyxCombatContext MakeCtx(
	double Now,
	ECalyxWeapon Weapon = ECalyxWeapon::Spear,
	bool bCanAct = true,
	bool bDodging = false,
	bool bSprintingMoving = false,
	const FVector& Location = FVector::ZeroVector,
	bool bGrounded = true,
	const FVector& AimDir2D = FVector::ForwardVector,
	ECalyxWeapon PrimaryWeapon = ECalyxWeapon::Spear,
	ECalyxWeapon SecondaryWeapon = ECalyxWeapon::Bow)
{
	FCalyxCombatContext Ctx;
	Ctx.Now = Now;
	Ctx.Weapon = Weapon;
	Ctx.PrimaryWeapon = PrimaryWeapon;
	Ctx.SecondaryWeapon = SecondaryWeapon;
	Ctx.bCanAct = bCanAct;
	Ctx.bDodging = bDodging;
	Ctx.bSprintingMoving = bSprintingMoving;
	Ctx.bGrounded = bGrounded;
	Ctx.OwnerLocation = Location;
	Ctx.AimDirection2D = AimDir2D;
	return Ctx;
}

FCalyxCombatContext MakePairCtx(
	double Now,
	ECalyxWeapon Weapon,
	ECalyxWeapon PrimaryWeapon,
	ECalyxWeapon SecondaryWeapon,
	bool bCanAct = true,
	bool bDodging = false,
	bool bSprintingMoving = false,
	bool bGrounded = true,
	const FVector& AimDir2D = FVector::ForwardVector)
{
	return MakeCtx(Now, Weapon, bCanAct, bDodging, bSprintingMoving, FVector::ZeroVector, bGrounded, AimDir2D, PrimaryWeapon, SecondaryWeapon);
}

float SafeTestMoveDuration(const FCalMove& Move)
{
	if (Move.DurationSec > 0.0f)
	{
		return Move.DurationSec;
	}
	const float Sum = Move.WindupSec + Move.ActiveSec + Move.RecoverySec;
	return Sum > 0.0f ? Sum : 0.25f;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatSpearComboAndBufferTest,
	"Calyx.Combat.SpearComboAndBuffer",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatSpearComboAndBufferTest::RunTest(const FString& Parameters)
{
	FCalyxCombatSim Sim;
	const auto Press = [&Sim](double Now) { FCalyxCombatStepEvents Ev; Sim.PrimaryPressed(MakeCtx(Now), Ev); return Ev; };
	const auto Release = [&Sim](double Now) { FCalyxCombatStepEvents Ev; Sim.PrimaryReleased(MakeCtx(Now), Ev); return Ev; };
	const auto Tick = [&Sim](double Now) { FCalyxCombatStepEvents Ev; Sim.Tick(MakeCtx(Now), Ev); return Ev; };
	const auto Active = [&Sim](double Now) { return CalyxCombatQuery::ActiveAction(Sim.ActionState, Now); };

	// 1. A press starts the first thrust, which hits once after its wind-up of 0.2 s
	Sim.Reset(10.0);
	{
		const FCalyxCombatStepEvents Ev = Press(10.0);
		TestEqual(TEXT("Thrust1 pose emitted"), Ev.PoseAction, ECalAction::Thrust1);
		TestEqual(TEXT("No immediate resolve during windup"), Ev.ResolvedMoves.Num(), 0);
		TestEqual(TEXT("Active action is Thrust1"), Active(10.0), ECalAction::Thrust1);
		TestEqual(TEXT("Combo advanced to step 1"), static_cast<int32>(Sim.ComboStepIndex), 1);
	}
	Release(10.05);
	TestEqual(TEXT("Nothing hits before the wind-up is over"), Tick(10.19).ResolvedMoves.Num(), 0);
	{
		const FCalyxCombatStepEvents Ev = Tick(10.20);
		TestEqual(TEXT("Thrust1 resolves at 0.20s"), Ev.ResolvedMoves.Num(), 1);
		if (Ev.ResolvedMoves.Num() == 1)
		{
			TestEqual(TEXT("Resolved Thrust1"), Ev.ResolvedMoves[0].Action, ECalAction::Thrust1);
			TestEqual(TEXT("DrawAlpha is 0 for melee"), Ev.ResolvedMoves[0].DrawAlpha, 0.0f, 1e-5f);
			TestFalse(TEXT("Thrust1 not empowered"), Ev.ResolvedMoves[0].bEmpowered);
		}
	}

	// 2. A press more than 0.3 s before the end is forgotten
	Press(10.25);
	Release(10.28);
	TestEqual(TEXT("No double resolve"), Tick(10.50).ResolvedMoves.Num(), 0);
	TestEqual(TEXT("A press at 0.25s of a 0.6s thrust starts nothing"), Tick(10.60).PoseAction, ECalAction::None);
	TestEqual(TEXT("The thrust is over"), Active(10.60), ECalAction::None);

	// 3. Presses in the last 0.3 s are kept and run through the whole combo: 0.6, 0.6, 0.9 s
	Sim.Reset(20.0);
	Press(20.0);
	Release(20.05);
	TestEqual(TEXT("Thrust1 impact"), Tick(20.20).ResolvedMoves.Num(), 1);
	Press(20.35);
	Release(20.40);
	TestEqual(TEXT("Kept, still Thrust1 at 20.59"), Active(20.59), ECalAction::Thrust1);
	TestEqual(TEXT("Not before the weapon is ready"), Tick(20.59).PoseAction, ECalAction::None);
	{
		const FCalyxCombatStepEvents Ev = Tick(20.60);
		TestEqual(TEXT("Chained into Thrust2 at 0.60s"), Ev.PoseAction, ECalAction::Thrust2);
		TestEqual(TEXT("Combo step is 2"), static_cast<int32>(Sim.ComboStepIndex), 2);
	}
	{
		const FCalyxCombatStepEvents Ev = Tick(20.80);
		TestEqual(TEXT("Thrust2 impact"), Ev.ResolvedMoves.Num(), 1);
		TestTrue(TEXT("Resolved Thrust2"), Ev.ResolvedMoves.Num() == 1 && Ev.ResolvedMoves[0].Action == ECalAction::Thrust2);
	}
	TestEqual(TEXT("A press the moment it is over chains into Thrust3"), Press(21.20).PoseAction, ECalAction::Thrust3);
	Release(21.25);
	{
		const FCalyxCombatStepEvents Ev = Tick(21.50);
		TestTrue(TEXT("Thrust3 hits after 0.3s"), Ev.ResolvedMoves.Num() == 1 && Ev.ResolvedMoves[0].Action == ECalAction::Thrust3);
	}
	Press(21.85);
	Release(21.90);
	TestEqual(TEXT("Thrust3 takes its 0.9s"), Tick(22.09).PoseAction, ECalAction::None);
	TestEqual(TEXT("Thrust3 finished and wrapped to Thrust1"), Tick(22.10).PoseAction, ECalAction::Thrust1);

	// 4. Combo reset after Duration (0.6) + ComboResetSec (0.75) = 1.35s
	Sim.Reset(30.0);
	Press(30.0);
	Release(30.05);
	Tick(30.20);
	Tick(30.60);
	TestEqual(TEXT("Combo step kept at 1 while inside reset window"), static_cast<int32>(Sim.ComboStepIndex), 1);
	Tick(31.36);
	TestEqual(TEXT("Combo step reset to 0 after ComboResetSec"), static_cast<int32>(Sim.ComboStepIndex), 0);

	// 5. Server frame hitch jumping past both windup and duration still resolves impact once
	Sim.Reset(40.0);
	Press(40.0);
	Release(40.05);
	TestEqual(TEXT("Hitch still resolved Thrust1 once"), Tick(40.90).ResolvedMoves.Num(), 1);
	TestEqual(TEXT("Action ended cleanly after hitch"), Active(40.90), ECalAction::None);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatBowDrawReleaseAndBufferTest,
	"Calyx.Combat.BowDrawReleaseAndBuffer",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatBowDrawReleaseAndBufferTest::RunTest(const FString& Parameters)
{
	FCalyxCombatSim Sim;
	const auto Press = [&Sim](double Now) { FCalyxCombatStepEvents Ev; Sim.PrimaryPressed(MakeCtx(Now, ECalyxWeapon::Bow), Ev); return Ev; };
	const auto Release = [&Sim](double Now) { FCalyxCombatStepEvents Ev; Sim.PrimaryReleased(MakeCtx(Now, ECalyxWeapon::Bow), Ev); return Ev; };
	const auto Tick = [&Sim](double Now) { FCalyxCombatStepEvents Ev; Sim.Tick(MakeCtx(Now, ECalyxWeapon::Bow), Ev); return Ev; };
	const auto Drawing = [&Sim](double Now) { return CalyxCombatQuery::IsDrawing(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Bow, Now); };
	const auto Draw = [&Sim](double Now) { return CalyxCombatQuery::Draw01(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Bow, Now); };
	const auto Aiming = [&Sim](double Now) { return CalyxCombatQuery::IsZoomAiming(Sim.StanceState, Sim.SwapState, ECalyxWeapon::Bow, Now); };

	// 1. Measured draw & release
	Sim.Reset(10.0);
	{
		const FCalyxCombatStepEvents Ev = Press(10.0);
		TestEqual(TEXT("Drawing does not trigger CombatPose yet"), Ev.PoseAction, ECalAction::None);
		TestEqual(TEXT("Drawing does not resolve yet"), Ev.ResolvedMoves.Num(), 0);
		TestTrue(TEXT("IsDrawing true"), Drawing(10.0));
		TestEqual(TEXT("Draw01 at start is 0"), Draw(10.0), 0.0f, 1e-4f);
	}
	Press(10.10);
	TestFalse(TEXT("No kept press created while already drawing"), Sim.Buffered.IsSet());
	TestEqual(TEXT("Draw01 at half draw"), Draw(10.45), 0.5f, 1e-3f);
	TestEqual(TEXT("Draw01 clamped at 1.0"), Draw(11.20), 1.0f, 1e-4f);
	{
		const FCalyxCombatStepEvents Ev = Release(10.45);
		TestFalse(TEXT("No longer drawing after release"), Drawing(10.45));
		TestEqual(TEXT("Arrow pose emitted on release"), Ev.PoseAction, ECalAction::Arrow);
		TestEqual(TEXT("Arrow resolved once on release"), Ev.ResolvedMoves.Num(), 1);
		if (Ev.ResolvedMoves.Num() == 1)
		{
			TestEqual(TEXT("Resolved Arrow"), Ev.ResolvedMoves[0].Action, ECalAction::Arrow);
			TestEqual(TEXT("Measured DrawAlpha is 0.5"), Ev.ResolvedMoves[0].DrawAlpha, 0.5f, 1e-3f);
		}
	}

	// 2. A click during the wait after loosing (ends at 10.80) is kept, and becomes a snap shot at 40% of its own draw
	Press(10.60);
	TestTrue(TEXT("Primary kept during Arrow loose"), Sim.Buffered.Kind == ECalyxBufferedKind::Primary);
	TestEqual(TEXT("Does not fire before loose finishes"), Release(10.65).ResolvedMoves.Num(), 0);
	TestTrue(TEXT("Kept press flagged quickRelease"), Sim.Buffered.bQuickRelease);
	TestEqual(TEXT("The string starts back at loose end"), Tick(10.80).ResolvedMoves.Num(), 0);
	TestTrue(TEXT("Drawing although the button is up"), Drawing(10.80));
	TestEqual(TEXT("Nothing leaves before 40%"), Tick(11.15).ResolvedMoves.Num(), 0);
	{
		const FCalyxCombatStepEvents Ev = Tick(11.161);
		TestEqual(TEXT("The snap shot leaves at 40%"), Ev.PoseAction, ECalAction::Arrow);
		TestEqual(TEXT("It resolves once"), Ev.ResolvedMoves.Num(), 1);
		if (Ev.ResolvedMoves.Num() == 1)
		{
			TestEqual(TEXT("It was drawn 40%"), Ev.ResolvedMoves[0].DrawAlpha, CalyxWeapons::Draw().MinTapDraw, 2e-3f);
		}
	}

	// 3. CancelInput aborts draw cleanly without firing an arrow
	Press(13.0);
	TestTrue(TEXT("Drawing started"), Drawing(13.0));
	{
		FCalyxCombatStepEvents CancelEv;
		Sim.CancelInput(MakeCtx(13.2, ECalyxWeapon::Bow), CancelEv);
		TestFalse(TEXT("CancelInput stopped draw"), Drawing(13.2));
		TestEqual(TEXT("Release after cancel fires no arrow"), Release(13.25).ResolvedMoves.Num(), 0);
		TestEqual(TEXT("Nor does one leave later"), Tick(13.6).ResolvedMoves.Num(), 0);
	}

	// 4. A bow skill takes over the draw, holds its own for 0.5 s, and keeps the zoom
	{
		FCalyxCombatStepEvents Ev;
		Sim.Guard(true, MakeCtx(15.0, ECalyxWeapon::Bow), Ev);
		TestTrue(TEXT("Bow zoom aiming active"), Aiming(15.0));
		Press(15.05);
		TestTrue(TEXT("Drawing while zoomed"), Drawing(15.05));

		FCalyxCombatStepEvents SkillEv;
		Sim.SkillPressed(0, MakeCtx(15.20, ECalyxWeapon::Bow), SkillEv); // Fire Arrow
		TestFalse(TEXT("Skill replaced the draw"), Drawing(15.20));
		TestTrue(TEXT("Zoom aiming preserved during bow skill"), Aiming(15.20));
		TestEqual(TEXT("Fire Arrow pose emitted"), SkillEv.PoseAction, ECalAction::Fire);
		TestEqual(TEXT("Fire Arrow is still on the string"), SkillEv.ResolvedMoves.Num(), 0);
		TestEqual(TEXT("Fire Arrow cooldown set to 6.0s"), CalyxCombatQuery::CooldownLeft(Sim.Cooldowns, ECalAction::Fire, 15.20), 6.0f, 1e-4f);
		Release(15.30);
		TestEqual(TEXT("Not before its draw"), Tick(15.69).ResolvedMoves.Num(), 0);
		const FCalyxCombatStepEvents Loosed = Tick(15.70);
		TestTrue(TEXT("Fire Arrow leaves after 0.5 s"), Loosed.ResolvedMoves.Num() == 1 && Loosed.ResolvedMoves[0].Action == ECalAction::Fire);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatGuardChargeSlamAndMitigationTest,
	"Calyx.Combat.GuardChargeSlamAndMitigation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatGuardChargeSlamAndMitigationTest::RunTest(const FString& Parameters)
{
	FCalyxCombatSim Sim;
	Sim.Reset(10.0);

	// 1. Guard raise, mitigation (0.2x), and block charge gain (+30)
	{
		FCalyxCombatStepEvents Ev;
		Sim.Guard(true, MakeCtx(10.0, ECalyxWeapon::Spear), Ev);
		TestTrue(TEXT("Guarding active"), CalyxCombatQuery::IsGuarding(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Spear, 10.0));
		TestEqual(TEXT("Guard raise at half RaiseSec"), CalyxCombatQuery::GuardRaise01(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Spear, 10.075), 0.5f, 1e-3f);
		TestEqual(TEXT("Guard raise full at 0.15s"), CalyxCombatQuery::GuardRaise01(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Spear, 10.15), 1.0f, 1e-4f);

		bool bChanged = false;
		const int32 Chip = Sim.Mitigate(25, 10.20, ECalyxWeapon::Spear, false, bChanged);
		TestEqual(TEXT("Guarded 25 dmg mitigates to 5"), Chip, 5);
		TestTrue(TEXT("Guard block mutated charge"), bChanged);
		TestEqual(TEXT("Charge gained +30 from block"), static_cast<int32>(Sim.ChargeValue), 30);
	}

	// GainCharge clamping and non-positive rejection
	TestFalse(TEXT("GainCharge(0) no-op"), Sim.GainCharge(0));
	TestFalse(TEXT("GainCharge(-10) no-op"), Sim.GainCharge(-10));
	TestTrue(TEXT("GainCharge(15) succeeds"), Sim.GainCharge(15));
	TestEqual(TEXT("Charge is 45"), static_cast<int32>(Sim.ChargeValue), 45);

	// 2. Empowered Arc Slam consumes 30 charge at impact (0.20s)
	{
		FCalyxCombatStepEvents StartEv;
		Sim.SkillPressed(2, MakeCtx(11.0, ECalyxWeapon::Spear), StartEv);
		TestEqual(TEXT("Slam pose emitted"), StartEv.PoseAction, ECalAction::Slam);
		TestTrue(TEXT("Slam previews empowered"), Sim.ActionState.bEmpowered);
		TestEqual(TEXT("Charge not consumed before impact"), static_cast<int32>(Sim.ChargeValue), 45);

		FCalyxCombatStepEvents ImpactEv;
		Sim.Tick(MakeCtx(11.20, ECalyxWeapon::Spear), ImpactEv);
		TestEqual(TEXT("Slam resolved at 0.20s"), ImpactEv.ResolvedMoves.Num(), 1);
		if (ImpactEv.ResolvedMoves.Num() == 1)
		{
			TestEqual(TEXT("Resolved Slam"), ImpactEv.ResolvedMoves[0].Action, ECalAction::Slam);
			TestTrue(TEXT("Slam resolved empowered"), ImpactEv.ResolvedMoves[0].bEmpowered);
		}
		TestEqual(TEXT("Charge consumed by 30 (45 -> 15)"), static_cast<int32>(Sim.ChargeValue), 15);
	}

	// 3. Unempowered Arc Slam (Charge 15 < 30) does not consume charge
	{
		FCalyxCombatStepEvents StartEv;
		Sim.SkillPressed(2, MakeCtx(20.0, ECalyxWeapon::Spear), StartEv);
		TestFalse(TEXT("Slam previews unempowered"), Sim.ActionState.bEmpowered);

		FCalyxCombatStepEvents ImpactEv;
		Sim.Tick(MakeCtx(20.20, ECalyxWeapon::Spear), ImpactEv);
		TestEqual(TEXT("Unempowered Slam resolved"), ImpactEv.ResolvedMoves.Num(), 1);
		if (ImpactEv.ResolvedMoves.Num() == 1)
		{
			TestFalse(TEXT("Slam resolved unempowered"), ImpactEv.ResolvedMoves[0].bEmpowered);
		}
		TestEqual(TEXT("Charge preserved at 15"), static_cast<int32>(Sim.ChargeValue), 15);
	}

	// 4. Pulse Taunt grants personal 2.6s shield + 15 charge; shield absorbs 100% damage
	{
		FCalyxCombatStepEvents Ev;
		Sim.Guard(false, MakeCtx(22.0, ECalyxWeapon::Spear), Ev);
		Sim.SkillPressed(1, MakeCtx(22.0, ECalyxWeapon::Spear), Ev);
		FCalyxCombatStepEvents ImpactEv;
		Sim.Tick(MakeCtx(22.10, ECalyxWeapon::Spear), ImpactEv);
		TestEqual(TEXT("Taunt resolved at 0.10s"), ImpactEv.ResolvedMoves.Num(), 1);
		TestEqual(TEXT("Taunt granted 2.6s shield"), CalyxCombatQuery::ShieldTimeLeft(Sim.ShieldEndTime, 22.10), 2.6f, 1e-4f);
		TestEqual(TEXT("Taunt granted +15 charge (15 -> 30)"), static_cast<int32>(Sim.ChargeValue), 30);

		bool bChanged = false;
		TestEqual(TEXT("Personal shield absorbs 100%"), Sim.Mitigate(40, 23.0, ECalyxWeapon::Spear, false, bChanged), 0);
		TestFalse(TEXT("Un-guarded shield absorb does not add guard charge"), bChanged);

		// Shield + Guard simultaneously: 0 damage AND +30 block charge
		Sim.Guard(true, MakeCtx(23.5, ECalyxWeapon::Spear), Ev);
		TestEqual(TEXT("Shield + Guard absorbs 100%"), Sim.Mitigate(40, 23.5, ECalyxWeapon::Spear, false, bChanged), 0);
		TestTrue(TEXT("Shield + Guard awards block charge"), bChanged);
		TestEqual(TEXT("Charge is now 60"), static_cast<int32>(Sim.ChargeValue), 60);

		// After shield expires (22.10 + 2.6 = 24.70)
		Sim.Guard(false, MakeCtx(25.0, ECalyxWeapon::Spear), Ev);
		TestEqual(TEXT("Unprotected after shield expires"), Sim.Mitigate(40, 25.0, ECalyxWeapon::Spear, false, bChanged), 40);
	}

	// 5. Stationary Aegis Dome protects allies within 450 cm radius and expires after 3.5s
	{
		const FVector CastPos(1000.0f, 2000.0f, 100.0f);
		FCalyxCombatStepEvents StartEv;
		Sim.SkillPressed(3, MakeCtx(30.0, ECalyxWeapon::Spear, true, false, false, CastPos), StartEv);
		FCalyxCombatStepEvents ImpactEv;
		Sim.Tick(MakeCtx(30.15, ECalyxWeapon::Spear, true, false, false, CastPos), ImpactEv);

		TestEqual(TEXT("Dome resolved at 0.15s"), ImpactEv.ResolvedMoves.Num(), 1);
		TestEqual(TEXT("Dome duration is 3.5s"), CalyxCombatQuery::DomeTimeLeft(Sim.DomeState, 30.15), 3.5f, 1e-4f);
		TestTrue(TEXT("Dome center anchored at cast pos"), FVector(Sim.DomeState.Center).Equals(CastPos, 1.0f));

		const FVector AllyInside = CastPos + FVector(300.0f, 0.0f, 50.0f);
		const FVector AllyOutside = CastPos + FVector(500.0f, 0.0f, 0.0f);
		const FVector AllyHighAbove = CastPos + FVector(0.0f, 0.0f, 500.0f);
		TestTrue(TEXT("Ally inside 450 cm protected"), CalyxCombatQuery::IsPointInsideDome(AllyInside, Sim.DomeState, 31.0));
		TestFalse(TEXT("Ally outside 450 cm not protected"), CalyxCombatQuery::IsPointInsideDome(AllyOutside, Sim.DomeState, 31.0));
		TestFalse(TEXT("Ally 500 cm vertically above not protected"), CalyxCombatQuery::IsPointInsideDome(AllyHighAbove, Sim.DomeState, 31.0));

		// Ally combat sim receiving damage inside caster's stationary dome
		FCalyxCombatSim AllySim;
		AllySim.Reset(30.0);
		bool bAllyChanged = false;
		TestEqual(TEXT("Ally in stationary dome takes 0 dmg"), AllySim.Mitigate(50, 31.0, ECalyxWeapon::Bow, true, bAllyChanged), 0);

		// Dome expires at 30.15 + 3.50 = 33.65
		TestEqual(TEXT("Dome expired at 33.66"), CalyxCombatQuery::DomeTimeLeft(Sim.DomeState, 33.66), 0.0f, 1e-4f);
		TestFalse(TEXT("Ally no longer protected after expiration"), CalyxCombatQuery::IsPointInsideDome(AllyInside, Sim.DomeState, 33.66));
	}

	// 6. Blocking always works: it drops a thrust at once and forgets the press kept behind it
	{
		Sim.Reset(50.0);
		FCalyxCombatStepEvents Ev;
		Sim.PrimaryPressed(MakeCtx(50.0), Ev);
		Sim.PrimaryReleased(MakeCtx(50.05), Ev);
		Sim.Tick(MakeCtx(50.20), Ev);
		Sim.PrimaryPressed(MakeCtx(50.35), Ev); // kept
		Sim.PrimaryReleased(MakeCtx(50.38), Ev);
		Sim.Guard(true, MakeCtx(50.40), Ev);
		TestTrue(TEXT("Guard is up at once"), CalyxCombatQuery::IsGuarding(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Spear, 50.40));

		FCalyxCombatStepEvents LaterEv;
		Sim.Tick(MakeCtx(50.60), LaterEv);
		TestEqual(TEXT("No thrust follows"), LaterEv.PoseAction, ECalAction::None);
		TestTrue(TEXT("Guard stays up"), CalyxCombatQuery::IsGuarding(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Spear, 50.60));
	}

	// 7. A skill is a commitment: blocking waits until it has hit
	{
		Sim.Reset(60.0);
		FCalyxCombatStepEvents Ev;
		Sim.SkillPressed(0, MakeCtx(60.0), Ev);
		Sim.Guard(true, MakeCtx(60.05), Ev);
		TestEqual(TEXT("The lunge goes on"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 60.05), ECalAction::Lunge);
		FCalyxCombatStepEvents HitEv;
		Sim.Tick(MakeCtx(60.15), HitEv);
		TestEqual(TEXT("It hits"), HitEv.ResolvedMoves.Num(), 1);
		Sim.Tick(MakeCtx(60.20), HitEv);
		TestTrue(TEXT("Then the guard is up"), CalyxCombatQuery::IsGuarding(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Spear, 60.20));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatSwapAndCooldownsTest,
	"Calyx.Combat.SwapAndCooldowns",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatSwapAndCooldownsTest::RunTest(const FString& Parameters)
{
	FCalyxCombatSim Sim;
	Sim.Reset(10.0);

	// 1. Cast Lunge (5.5s CD), then swap Spear -> Bow and verify cooldowns remain independent
	{
		FCalyxCombatStepEvents Ev;
		Sim.SkillPressed(0, MakeCtx(10.0, ECalyxWeapon::Spear), Ev);
		TestEqual(TEXT("Lunge CD is 5.5s"), CalyxCombatQuery::CooldownLeft(Sim.Cooldowns, ECalAction::Lunge, 10.0), 5.5f, 1e-4f);
		Sim.Tick(MakeCtx(10.15, ECalyxWeapon::Spear), Ev); // Lunge impact
		Sim.Tick(MakeCtx(10.45, ECalyxWeapon::Spear), Ev); // Lunge ends
	}

	// Hold Guard (RMB) and request swap -> commits Bow immediately at swap start
	{
		FCalyxCombatStepEvents Ev;
		Sim.Guard(true, MakeCtx(10.50, ECalyxWeapon::Spear), Ev);
		TestTrue(TEXT("Guarding before swap"), CalyxCombatQuery::IsGuarding(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Spear, 10.50));

		FCalyxCombatStepEvents SwapEv;
		Sim.RequestSwap(MakeCtx(10.50, ECalyxWeapon::Spear), SwapEv);
		TestTrue(TEXT("CommitSwap emitted"), SwapEv.bCommitSwap);
		TestEqual(TEXT("CommitSwap target is Bow"), SwapEv.NewWeapon, ECalyxWeapon::Bow);
		TestTrue(TEXT("IsSwapping active"), CalyxCombatQuery::IsSwapping(Sim.SwapState, 10.50));
		TestFalse(TEXT("Guard dropped during swap"), CalyxCombatQuery::IsGuarding(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Bow, 10.50));
		TestEqual(TEXT("SwapTimeLeft at +0.2s"), CalyxCombatQuery::SwapTimeLeft(Sim.SwapState, 10.70), 0.30f, 1e-4f);
		TestEqual(TEXT("SwapProgress01 at +0.25s"), CalyxCombatQuery::SwapProgress01(Sim.SwapState, 10.75), 0.50f, 1e-4f);
	}

	// The swap (ends at 11.00) started the shared second (ends at 11.50), and Fire waits for it
	{
		FCalyxCombatStepEvents Ev;
		Sim.SkillPressed(0, MakeCtx(11.10, ECalyxWeapon::Bow), Ev);
		TestFalse(TEXT("A press 0.4s early is not kept"), Sim.Buffered.IsSet());
		Sim.SkillPressed(0, MakeCtx(11.25, ECalyxWeapon::Bow), Ev);
		TestTrue(TEXT("A press 0.25s early is"), Sim.Buffered.Kind == ECalyxBufferedKind::Skill);
		TestEqual(TEXT("Skill did not fire yet"), Ev.PoseAction, ECalAction::None);
		TestFalse(TEXT("Swap completed"), CalyxCombatQuery::IsSwapping(Sim.SwapState, 11.25));
		Sim.Tick(MakeCtx(11.45, ECalyxWeapon::Bow), Ev);
		TestEqual(TEXT("Still waiting for the shared second"), Ev.PoseAction, ECalAction::None);

		FCalyxCombatStepEvents FinishEv;
		Sim.Tick(MakeCtx(11.50, ECalyxWeapon::Bow), FinishEv);
		TestEqual(TEXT("Kept Fire Arrow starts with the shared second over"), FinishEv.PoseAction, ECalAction::Fire);
		TestTrue(TEXT("Held RMB resumed Bow zoom aim after swap"), CalyxCombatQuery::IsZoomAiming(Sim.StanceState, Sim.SwapState, ECalyxWeapon::Bow, 11.50));
		TestEqual(TEXT("Spear Lunge CD still ticking (4.0s left)"), CalyxCombatQuery::CooldownLeft(Sim.Cooldowns, ECalAction::Lunge, 11.50), 4.0f, 1e-4f);
		TestEqual(TEXT("Bow Fire CD started (6.0s left)"), CalyxCombatQuery::CooldownLeft(Sim.Cooldowns, ECalAction::Fire, 11.50), 6.0f, 1e-4f);
	}

	// 2. Skill cooldown: a press more than 0.3 s early is dropped; a later one is kept and fires
	{
		FCalyxCombatStepEvents IdleEv;
		Sim.Tick(MakeCtx(12.00, ECalyxWeapon::Bow), IdleEv);
		Sim.Tick(MakeCtx(12.50, ECalyxWeapon::Bow), IdleEv);

		FCalyxCombatStepEvents TooEarlyEv;
		Sim.SkillPressed(0, MakeCtx(17.10, ECalyxWeapon::Bow), TooEarlyEv);
		TestFalse(TEXT("Skill with 0.4s CD left not kept"), Sim.Buffered.IsSet());

		FCalyxCombatStepEvents NearCdEv;
		Sim.SkillPressed(0, MakeCtx(17.25, ECalyxWeapon::Bow), NearCdEv);
		TestTrue(TEXT("Skill with 0.25s CD left kept"), Sim.Buffered.Kind == ECalyxBufferedKind::Skill);

		FCalyxCombatStepEvents ReadyEv;
		Sim.Tick(MakeCtx(17.50, ECalyxWeapon::Bow), ReadyEv);
		TestEqual(TEXT("Kept skill fired when CD hit 0"), ReadyEv.PoseAction, ECalAction::Fire);
	}

	// Invalid slots safely ignored
	{
		FCalyxCombatStepEvents BadEv;
		Sim.SkillPressed(-1, MakeCtx(20.0, ECalyxWeapon::Spear), BadEv);
		Sim.SkillPressed(4, MakeCtx(20.0, ECalyxWeapon::Spear), BadEv);
		TestEqual(TEXT("Invalid slots ignored"), BadEv.PoseAction, ECalAction::None);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatStaminaDodgeAndRecoveryCancelTest,
	"Calyx.Combat.StaminaDodgeAndRecoveryCancel",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatStaminaDodgeAndRecoveryCancelTest::RunTest(const FString& Parameters)
{
	FCalyxCombatSim Sim;
	Sim.Reset(0.0);

	// 1. Sprint drains 18/s, pauses regen for 0.75s, then recovers at 28/s
	{
		FCalyxCombatStepEvents Ev;
		Sim.Tick(MakeCtx(0.0, ECalyxWeapon::Spear, true, false, true), Ev);
		TestEqual(TEXT("Stamina after 2s sprint = 64"), CalyxCombatQuery::EvalStamina(Sim.StaminaState, 2.0), 64.0f, 1e-3f);

		// Stop sprinting at t = 2.0
		Sim.Tick(MakeCtx(2.0, ECalyxWeapon::Spear, true, false, false), Ev);
		TestEqual(TEXT("Stamina stays 64 during 0.75s regen delay"), CalyxCombatQuery::EvalStamina(Sim.StaminaState, 2.74), 64.0f, 1e-3f);
		// 0.5s of regen after 2.75s = 64 + 14 = 78
		TestEqual(TEXT("Stamina regens at 28/s after delay"), CalyxCombatQuery::EvalStamina(Sim.StaminaState, 3.25), 78.0f, 1e-3f);
		TestEqual(TEXT("Stamina clamps at 100"), CalyxCombatQuery::EvalStamina(Sim.StaminaState, 10.0), 100.0f, 1e-4f);
	}

	// 2. Exhaustion blocks sprint & dodge until stamina recovers to >= 25
	{
		Sim.Reset(0.0);
		FCalyxCombatStepEvents StartEv;
		Sim.Tick(MakeCtx(0.0, ECalyxWeapon::Spear, true, false, true), StartEv);

		// 100 / 18 = 5.5556s -> by t = 5.60s stamina hits 0
		FCalyxCombatStepEvents ExhEv;
		Sim.Tick(MakeCtx(5.60, ECalyxWeapon::Spear, true, false, true), ExhEv);
		TestTrue(TEXT("Exhaustion stops sprint"), ExhEv.bStopSprint);
		TestTrue(TEXT("Exhausted at 0 stamina"), CalyxCombatQuery::EvalExhausted(Sim.StaminaState, 5.60));
		TestFalse(TEXT("Cannot sprint while exhausted"), Sim.CanSprint(5.60, ECalyxWeapon::Spear));
		TestFalse(TEXT("Cannot dodge while exhausted"), Sim.CanDodge(MakeCtx(5.60)));

		// After 0.75s delay + 0.50s regen -> stamina = 14 (< 25 threshold) -> still exhausted
		TestEqual(TEXT("Stamina at 14"), CalyxCombatQuery::EvalStamina(Sim.StaminaState, 6.85), 14.0f, 1e-2f);
		TestTrue(TEXT("Still exhausted below 25 threshold"), CalyxCombatQuery::EvalExhausted(Sim.StaminaState, 6.85));
		TestFalse(TEXT("Cannot sprint below 25 threshold"), Sim.CanSprint(6.85, ECalyxWeapon::Spear));

		// After 0.75s delay + 0.90s regen -> stamina = 25.2 (>= 25) -> recovered!
		TestFalse(TEXT("Exhaustion cleared at >= 25"), CalyxCombatQuery::EvalExhausted(Sim.StaminaState, 7.25));
		TestTrue(TEXT("Can sprint once recovered"), Sim.CanSprint(7.25, ECalyxWeapon::Spear));
		TestTrue(TEXT("Can dodge once recovered"), Sim.CanDodge(MakeCtx(7.25)));
	}

	// 3. A dodge gets out of a basic attack at any time, of a skill only once it has hit, of any draw or guard; a swap survives it
	{
		Sim.Reset(10.0);
		FCalyxCombatStepEvents Ev;
		Sim.PrimaryPressed(MakeCtx(10.0, ECalyxWeapon::Spear), Ev); // Thrust1: Windup 0.20, RecoveryStart 0.25, Dur 0.60
		Sim.PrimaryReleased(MakeCtx(10.05, ECalyxWeapon::Spear), Ev);
		TestTrue(TEXT("Can dodge out of Thrust1 windup"), Sim.CanDodge(MakeCtx(10.10)));
		Sim.Tick(MakeCtx(10.20), Ev); // Impact fires
		TestTrue(TEXT("Can dodge out of Thrust1 recovery"), Sim.CanDodge(MakeCtx(10.30)));

		FCalyxCombatStepEvents DodgeEv;
		Sim.OnDodge(MakeCtx(10.30), DodgeEv);
		TestEqual(TEXT("Dodge cancelled Thrust1 recovery to None"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 10.30), ECalAction::None);
		TestEqual(TEXT("Attacks cost no stamina, the dodge 25 (100 -> 75)"), CalyxCombatQuery::EvalStamina(Sim.StaminaState, 10.30), 75.0f, 1e-3f);
		TestEqual(TEXT("Combo step preserved across recovery cancel"), static_cast<int32>(Sim.ComboStepIndex), 1);

		FCalyxCombatStepEvents CutEv;
		Sim.PrimaryPressed(MakeCtx(11.50, ECalyxWeapon::Spear), CutEv);
		Sim.PrimaryReleased(MakeCtx(11.52, ECalyxWeapon::Spear), CutEv);
		Sim.OnDodge(MakeCtx(11.55), CutEv);
		Sim.Tick(MakeCtx(11.90), CutEv);
		TestEqual(TEXT("A thrust dodged out of in its wind-up hits nothing"), CutEv.ResolvedMoves.Num(), 0);

		Sim.Reset(12.0);
		Sim.SkillPressed(2, MakeCtx(12.0, ECalyxWeapon::Spear), Ev); // Slam: Windup 0.20, RecoveryStart 0.25
		TestFalse(TEXT("Cannot dodge out of a skill's windup"), Sim.CanDodge(MakeCtx(12.10)));
		Sim.Tick(MakeCtx(12.20), Ev);
		TestFalse(TEXT("Nor out of its hit"), Sim.CanDodge(MakeCtx(12.22)));
		TestTrue(TEXT("Its recovery can be cut"), Sim.CanDodge(MakeCtx(12.25)));
		Sim.Reset(12.9);

		// Bow draw cancelled by dodge
		Sim.PrimaryPressed(MakeCtx(13.0, ECalyxWeapon::Bow), Ev);
		TestTrue(TEXT("Can dodge out of Bow draw"), Sim.CanDodge(MakeCtx(13.10, ECalyxWeapon::Bow)));
		Sim.OnDodge(MakeCtx(13.10, ECalyxWeapon::Bow), DodgeEv);
		TestFalse(TEXT("Dodge cancelled Bow draw"), CalyxCombatQuery::IsDrawing(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Bow, 13.10));

		// Swap survives dodge roll
		Sim.PrimaryReleased(MakeCtx(13.20, ECalyxWeapon::Bow), Ev);
		Sim.RequestSwap(MakeCtx(14.0, ECalyxWeapon::Bow), Ev);
		TestTrue(TEXT("Can dodge during Swap"), Sim.CanDodge(MakeCtx(14.10, ECalyxWeapon::Spear)));
		Sim.OnDodge(MakeCtx(14.10, ECalyxWeapon::Spear), DodgeEv);
		TestTrue(TEXT("Swap timer continues during dodge"), CalyxCombatQuery::IsSwapping(Sim.SwapState, 14.10));
	}

	// 4. Defeat (bCanAct == false) cancels unresolved windup without firing ServerResolveMove
	{
		Sim.Reset(20.0);
		FCalyxCombatStepEvents StartEv;
		Sim.PrimaryPressed(MakeCtx(20.0, ECalyxWeapon::Spear, true), StartEv);

		FCalyxCombatStepEvents DefeatEv;
		Sim.Tick(MakeCtx(20.12, ECalyxWeapon::Spear, false), DefeatEv);
		TestEqual(TEXT("Defeated player does not resolve pending melee impact"), DefeatEv.ResolvedMoves.Num(), 0);
		TestEqual(TEXT("Defeated player cleared to None"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 20.12), ECalAction::None);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatReplicatedClockQueriesTest,
	"Calyx.Combat.ReplicatedClockQueries",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatReplicatedClockQueriesTest::RunTest(const FString& Parameters)
{
	// Verify client clock slightly behind server timestamp clamps cleanly without negative ages or NaN.
	FCalyxCombatActionRep ActionRep;
	ActionRep.Serial = 4;
	ActionRep.Action = ECalAction::Slam;
	ActionRep.StartTime = 50.0;
	ActionRep.Duration = CalyxWeapons::Get(ECalAction::Slam).DurationSec; // 0.55s
	ActionRep.bEmpowered = true;

	TestEqual(TEXT("Action active under slight client clock lag"), CalyxCombatQuery::ActiveAction(ActionRep, 49.97), ECalAction::Slam);
	TestEqual(TEXT("ActionAge clamps to 0 under clock lag"), CalyxCombatQuery::ActionAge(ActionRep, 49.97), 0.0f, 1e-5f);
	TestEqual(TEXT("ActionAge midpoint"), CalyxCombatQuery::ActionAge(ActionRep, 50.25), 0.25f, 1e-4f);
	TestEqual(TEXT("Action expires cleanly at Start + Duration"), CalyxCombatQuery::ActiveAction(ActionRep, 50.55), ECalAction::None);
	TestEqual(TEXT("ActionAge is 0 after expiry"), CalyxCombatQuery::ActionAge(ActionRep, 55.0), 0.0f, 1e-5f);

	// Remote held draw derives smooth 0..1 progress strictly from replicated StartTime + GameState clock.
	FCalyxCombatStanceRep StanceRep;
	StanceRep.bDrawing = true;
	StanceRep.DrawStartTime = 60.0;
	FCalyxCombatActionRep IdleAction;
	FCalyxCombatSwapRep NoSwap;

	TestEqual(TEXT("Remote draw clamps to 0 if clock lags"), CalyxCombatQuery::Draw01(StanceRep, IdleAction, NoSwap, ECalyxWeapon::Bow, 59.95), 0.0f, 1e-5f);
	TestEqual(TEXT("Remote draw at +0.45s = 0.5"), CalyxCombatQuery::Draw01(StanceRep, IdleAction, NoSwap, ECalyxWeapon::Bow, 60.45), 0.5f, 1e-3f);
	TestEqual(TEXT("Remote draw at +1.5s = 1.0"), CalyxCombatQuery::Draw01(StanceRep, IdleAction, NoSwap, ECalyxWeapon::Bow, 61.5), 1.0f, 1e-4f);
	TestFalse(TEXT("Remote draw false if weapon is Spear"), CalyxCombatQuery::IsDrawing(StanceRep, IdleAction, NoSwap, ECalyxWeapon::Spear, 60.325));

	// Remote swap window and late-join clean expiry.
	FCalyxCombatSwapRep SwapRep;
	SwapRep.Serial = 2;
	SwapRep.StartTime = 70.0;
	SwapRep.TargetWeapon = ECalyxWeapon::Bow;

	TestTrue(TEXT("Remote swap active at +0.2s"), CalyxCombatQuery::IsSwapping(SwapRep, 70.2));
	TestEqual(TEXT("Remote swap age"), CalyxCombatQuery::SwapAge(SwapRep, 70.2), 0.2f, 1e-4f);
	TestEqual(TEXT("Remote swap time left"), CalyxCombatQuery::SwapTimeLeft(SwapRep, 70.2), 0.3f, 1e-4f);
	TestFalse(TEXT("Late joiner sees expired swap as inactive"), CalyxCombatQuery::IsSwapping(SwapRep, 95.0));

	// Cooldown clamps to MaxCd under clock lag and hits 0 cleanly.
	FCalyxSkillCooldownsRep CdRep;
	CdRep.SetEndTime(ECalAction::Volley, 80.0 + 10.0);
	TestEqual(TEXT("Cooldown clamps to MaxCd under clock lag"), CalyxCombatQuery::CooldownLeft(CdRep, ECalAction::Volley, 79.95), 10.0f, 1e-4f);
	TestEqual(TEXT("Cooldown mid-way"), CalyxCombatQuery::CooldownLeft(CdRep, ECalAction::Volley, 84.5), 5.5f, 1e-4f);
	TestEqual(TEXT("Cooldown at 0 after expiry"), CalyxCombatQuery::CooldownLeft(CdRep, ECalAction::Volley, 90.0), 0.0f, 1e-5f);
	TestEqual(TEXT("Non-skill cooldown always 0"), CalyxCombatQuery::CooldownLeft(CdRep, ECalAction::Thrust1, 84.5), 0.0f, 1e-5f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatShockLungeMovementTest,
	"Calyx.Combat.ShockLungeMovementAndClamping",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatShockLungeMovementTest::RunTest(const FString& Parameters)
{
	// 1. Grounded Shock Lunge triggers forward movement along current aim yaw, sets 5.5s CD, resolves once at 0.15s
	{
		FCalyxCombatSim Sim;
		Sim.Reset(10.0);
		const FVector AimDir(0.6f, 0.8f, 0.0f);
		FCalyxCombatStepEvents StartEv;
		Sim.SkillPressed(0, MakeCtx(10.0, ECalyxWeapon::Spear, true, false, false, FVector::ZeroVector, true, AimDir), StartEv);

		TestEqual(TEXT("Lunge pose emitted"), StartEv.PoseAction, ECalAction::Lunge);
		TestTrue(TEXT("Grounded Lunge starts forward root motion"), StartEv.bStartLunge);
		TestTrue(TEXT("Lunge direction matches normalized aim yaw"), StartEv.LungeDirection.Equals(AimDir.GetSafeNormal2D(), 1e-4f));
		TestEqual(TEXT("Lunge CD set to 5.5s"), CalyxCombatQuery::CooldownLeft(Sim.Cooldowns, ECalAction::Lunge, 10.0), 5.5f, 1e-4f);
		TestEqual(TEXT("Lunge does not spend stamina"), CalyxCombatQuery::EvalStamina(Sim.StaminaState, 10.0), CalyxCombatConstants::MaxStamina, 1e-4f);
		TestEqual(TEXT("No impact before 0.15s windup"), StartEv.ResolvedMoves.Num(), 0);

		FCalyxCombatStepEvents ImpactEv;
		Sim.Tick(MakeCtx(10.15, ECalyxWeapon::Spear), ImpactEv);
		TestEqual(TEXT("Lunge resolves once at 0.15s"), ImpactEv.ResolvedMoves.Num(), 1);
		if (ImpactEv.ResolvedMoves.Num() == 1)
		{
			TestEqual(TEXT("Resolved action is Lunge"), ImpactEv.ResolvedMoves[0].Action, ECalAction::Lunge);
		}

		// Pressing Skill 0 again while on 5s CD must not trigger lunge motion
		FCalyxCombatStepEvents CdEv;
		Sim.SkillPressed(0, MakeCtx(10.50, ECalyxWeapon::Spear), CdEv);
		TestFalse(TEXT("Cooldown-rejected Skill 0 emits no lunge motion"), CdEv.bStartLunge);
	}

	// 2. Airborne Shock Lunge (bGrounded == false) must NOT trigger forward impulse
	{
		FCalyxCombatSim Sim;
		Sim.Reset(20.0);
		FCalyxCombatStepEvents AirEv;
		Sim.SkillPressed(0, MakeCtx(20.0, ECalyxWeapon::Spear, true, false, false, FVector::ZeroVector, false, FVector::ForwardVector), AirEv);
		TestEqual(TEXT("Airborne Lunge action still starts"), AirEv.PoseAction, ECalAction::Lunge);
		TestFalse(TEXT("Airborne Lunge emits no forward movement impulse"), AirEv.bStartLunge);
	}

	// 3. Invalid / Bow / defeated commands emit no lunge motion
	{
		FCalyxCombatSim Sim;
		Sim.Reset(30.0);
		FCalyxCombatStepEvents BowEv;
		Sim.SkillPressed(0, MakeCtx(30.0, ECalyxWeapon::Bow), BowEv); // Fire Arrow
		TestEqual(TEXT("Bow slot 0 is Fire"), BowEv.PoseAction, ECalAction::Fire);
		TestFalse(TEXT("Bow slot 0 emits no lunge motion"), BowEv.bStartLunge);

		FCalyxCombatStepEvents DeadEv;
		Sim.SkillPressed(0, MakeCtx(31.0, ECalyxWeapon::Spear, false), DeadEv);
		TestFalse(TEXT("Defeated Skill 0 emits no lunge motion"), DeadEv.bStartLunge);
	}

	// 4. Buffered Lunge uses current aim yaw & grounded state when actual server move begins
	{
		FCalyxCombatSim Sim;
		Sim.Reset(40.0);
		FCalyxCombatStepEvents SwapEv;
		Sim.RequestSwap(MakeCtx(40.0, ECalyxWeapon::Bow), SwapEv); // Swaps Bow -> Spear (ends at 40.50)

		// Keep Skill 0 at 40.80, before the shared second the swap started is over, while facing +X
		FCalyxCombatStepEvents BufEv;
		Sim.SkillPressed(0, MakeCtx(40.80, ECalyxWeapon::Spear, true, false, false, FVector::ZeroVector, true, FVector(1.f, 0.f, 0.f)), BufEv);
		TestFalse(TEXT("Kept Lunge does not move yet"), BufEv.bStartLunge);

		// Turn camera to +Y by the time it may start at 41.0
		FCalyxCombatStepEvents FireEv;
		Sim.Tick(MakeCtx(41.0, ECalyxWeapon::Spear, true, false, false, FVector::ZeroVector, true, FVector(0.f, 1.f, 0.f)), FireEv);
		TestEqual(TEXT("Kept Lunge starts with the shared second over"), FireEv.PoseAction, ECalAction::Lunge);
		TestTrue(TEXT("Buffered Lunge triggers movement when move begins"), FireEv.bStartLunge);
		TestTrue(TEXT("Buffered Lunge uses current +Y aim yaw"), FireEv.LungeDirection.Equals(FVector(0.f, 1.f, 0.f), 1e-4f));

		// Defeat mid-lunge requests root-motion cancel
		FCalyxCombatStepEvents CancelEv;
		Sim.Tick(MakeCtx(41.05, ECalyxWeapon::Spear, false), CancelEv);
		TestTrue(TEXT("Defeat during Lunge cancels root motion"), CancelEv.bCancelLungeMotion);
	}

	// 5. Buffered Lunge consumed in mid-air emits no airborne impulse
	{
		FCalyxCombatSim Sim;
		Sim.Reset(50.0);
		FCalyxCombatStepEvents SwapEv;
		Sim.RequestSwap(MakeCtx(50.0, ECalyxWeapon::Bow), SwapEv);
		FCalyxCombatStepEvents BufEv;
		Sim.SkillPressed(0, MakeCtx(50.80, ECalyxWeapon::Spear, true, false, false, FVector::ZeroVector, true), BufEv);

		FCalyxCombatStepEvents AirFireEv;
		Sim.Tick(MakeCtx(51.0, ECalyxWeapon::Spear, true, false, false, FVector::ZeroVector, false), AirFireEv);
		TestEqual(TEXT("Buffered Lunge starts in air"), AirFireEv.PoseAction, ECalAction::Lunge);
		TestFalse(TEXT("Buffered Lunge consumed in air emits no impulse"), AirFireEv.bStartLunge);
	}

	// 6. Open-ground & machine-standoff distance clamping (prevents clipping through machines)
	{
		const TArray<FCalyxLungeBlocker> EmptyBlockers;
		const float OpenDist = CalyxCombatQuery::ComputeLungeDistanceCm(
			FVector::ZeroVector, FVector(1.f, 0.f, 0.f), CalyxCombatConstants::LungeMaxDistanceCm, EmptyBlockers);
		TestEqual(TEXT("Open-ground lunge distance is 180 cm"), OpenDist, CalyxCombatConstants::LungeMaxDistanceCm, 1e-3f);
		TestEqual(TEXT("Open-ground lunge duration is 0.18s"), CalyxCombatQuery::ComputeLungeDurationSec(OpenDist), 0.18f, 1e-4f);

		// Automaton 415 cm ahead: full 180 cm lunge leaves ~235 cm standoff
		const FCalyxLungeBlocker FarDummy{ FVector(415.f, 0.f, 0.f), CalyxCombatConstants::LungeDummyStandoffCm };
		const float FarDist = CalyxCombatQuery::ComputeLungeDistanceCm(
			FVector::ZeroVector, FVector(1.f, 0.f, 0.f), CalyxCombatConstants::LungeMaxDistanceCm, TConstArrayView<FCalyxLungeBlocker>(&FarDummy, 1));
		TestEqual(TEXT("Gap-closing from 4.15m uses full 180 cm lunge"), FarDist, 180.f, 1e-3f);

		// Automaton 210 cm ahead: clamps cleanly to 95 cm (stopping at 115 cm standoff)
		const FCalyxLungeBlocker NearDummy{ FVector(210.f, 0.f, 0.f), CalyxCombatConstants::LungeDummyStandoffCm };
		const float NearDist = CalyxCombatQuery::ComputeLungeDistanceCm(
			FVector::ZeroVector, FVector(1.f, 0.f, 0.f), CalyxCombatConstants::LungeMaxDistanceCm, TConstArrayView<FCalyxLungeBlocker>(&NearDummy, 1));
		TestEqual(TEXT("Melee range 210 cm clamps lunge to 95 cm"), NearDist, 95.f, 1e-3f);
		TestEqual(TEXT("Clamped duration is 0.095s"), CalyxCombatQuery::ComputeLungeDurationSec(NearDist), 0.095f, 1e-4f);

		// Off-center melee (forward 210 cm, lateral 60 cm): stops on standoff circle (~111.89 cm) without glancing past
		const FCalyxLungeBlocker OffCenterDummy{ FVector(210.f, 60.f, 0.f), CalyxCombatConstants::LungeDummyStandoffCm };
		const float OffCenterDist = CalyxCombatQuery::ComputeLungeDistanceCm(
			FVector::ZeroVector, FVector(1.f, 0.f, 0.f), CalyxCombatConstants::LungeMaxDistanceCm, TConstArrayView<FCalyxLungeBlocker>(&OffCenterDummy, 1));
		const float ExpectedOffCenter = 210.f - FMath::Sqrt(115.f * 115.f - 60.f * 60.f);
		TestEqual(TEXT("Off-center melee stops on standoff circle"), OffCenterDist, ExpectedOffCenter, 1e-2f);

		// Already nose-to-nose (100 cm < 115 cm standoff): 0 distance, 0 duration (no clipping)
		const FCalyxLungeBlocker PointBlankDummy{ FVector(100.f, 0.f, 0.f), CalyxCombatConstants::LungeDummyStandoffCm };
		const float PointBlankDist = CalyxCombatQuery::ComputeLungeDistanceCm(
			FVector::ZeroVector, FVector(1.f, 0.f, 0.f), CalyxCombatConstants::LungeMaxDistanceCm, TConstArrayView<FCalyxLungeBlocker>(&PointBlankDummy, 1));
		TestEqual(TEXT("Point-blank lunge clamps to 0 cm"), PointBlankDist, 0.f, 1e-4f);
		TestEqual(TEXT("Point-blank duration is 0s"), CalyxCombatQuery::ComputeLungeDurationSec(PointBlankDist), 0.f, 1e-5f);

		// Sub-threshold 10 cm clearance suppresses micro-jolt
		TestEqual(TEXT("Sub-threshold clearance yields 0s duration"), CalyxCombatQuery::ComputeLungeDurationSec(10.f), 0.f, 1e-5f);

		// Aiming away, flanking wide (lateral 140 > 115), or vertically separated (|dZ| = 200 > 165) -> full 180 cm
		const FCalyxLungeBlocker BehindDummy{ FVector(-150.f, 0.f, 0.f), CalyxCombatConstants::LungeDummyStandoffCm };
		const FCalyxLungeBlocker WideDummy{ FVector(210.f, 140.f, 0.f), CalyxCombatConstants::LungeDummyStandoffCm };
		const FCalyxLungeBlocker AboveDummy{ FVector(150.f, 0.f, 200.f), CalyxCombatConstants::LungeDummyStandoffCm };
		const FCalyxLungeBlocker NonBlocking[] = { BehindDummy, WideDummy, AboveDummy };
		const float ClearDist = CalyxCombatQuery::ComputeLungeDistanceCm(
			FVector::ZeroVector, FVector(1.f, 0.f, 0.f), CalyxCombatConstants::LungeMaxDistanceCm, TConstArrayView<FCalyxLungeBlocker>(NonBlocking, UE_ARRAY_COUNT(NonBlocking)));
		TestEqual(TEXT("Non-blocking targets allow full 180 cm lunge"), ClearDist, 180.f, 1e-3f);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatGearStatsScalingTest,
	"Calyx.Combat.GearStatsScalingAndCoils",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatGearStatsScalingTest::RunTest(const FString& Parameters)
{
	// 1. Guest / default 1.0f identity scales remain bit-for-bit exact
	TestEqual(TEXT("Guest direct damage passthrough"), CalyxCombatStats::ScaleDirectDamage(46, 1.0f), 46);
	TestEqual(TEXT("Guest zero damage stays 0"), CalyxCombatStats::ScaleDirectDamage(0, 1.5f), 0);
	TestEqual(TEXT("Guest weak crit passthrough"), CalyxCombatStats::ScaleWeakCrit(1.8f, 1.0f), 1.8f, 1e-6f);
	TestEqual(TEXT("Guest non-positive crit stays 0"), CalyxCombatStats::ScaleWeakCrit(0.0f, 1.25f), 0.0f, 1e-6f);
	TestEqual(TEXT("Guest direct part tear passthrough"), CalyxCombatStats::ScalePartDamage(55, 1.0f, 1.0f), 55);
	TestEqual(TEXT("Guest Tearblast 2x part tear passthrough"), CalyxCombatStats::ScalePartDamage(34, 2.0f, 1.0f), 68);
	TestEqual(TEXT("Guest threat passthrough"), CalyxCombatStats::ScaleThreat(238.0f, 1.0f), 238.0f, 1e-5f);
	TestEqual(TEXT("Guest unguarded damage taken passthrough"), CalyxCombatStats::ApplyDamageTaken(25, 1.0f, false), 25);
	TestEqual(TEXT("Guest guarded damage taken exact 0.2x"), CalyxCombatStats::ApplyDamageTaken(25, 1.0f, true), 5);

	// 2. Non-finite / non-positive scale inputs safely fall back to 1.0f
	const float NaN = std::numeric_limits<float>::quiet_NaN();
	const float Inf = std::numeric_limits<float>::infinity();
	TestEqual(TEXT("NaN HitScale falls back to 1.0"), CalyxCombatStats::ScaleDirectDamage(40, NaN), 40);
	TestEqual(TEXT("Zero HitScale falls back to 1.0"), CalyxCombatStats::ScaleDirectDamage(40, 0.0f), 40);
	TestEqual(TEXT("Negative WeakScale falls back to 1.0"), CalyxCombatStats::ScaleWeakCrit(2.0f, -1.5f), 2.0f, 1e-6f);
	TestEqual(TEXT("Inf DamageTaken falls back to 1.0"), CalyxCombatStats::ApplyDamageTaken(25, Inf, false), 25);

	// 3. Direct damage, weakpoint, part tear, threat, and single-pass mitigation
	TestEqual(TEXT("HitScale 1.25x scales 46 -> 58"), CalyxCombatStats::ScaleDirectDamage(46, 1.25f), 58);
	TestEqual(TEXT("WeakScale 1.15x scales 2.0x -> 2.3x"), CalyxCombatStats::ScaleWeakCrit(2.0f, 1.15f), 2.3f, 1e-5f);
	TestEqual(TEXT("TearScale 1.12x scales direct part hit 50 -> 56"), CalyxCombatStats::ScalePartDamage(50, 1.0f, 1.12f), 56);
	TestEqual(TEXT("TearScale 1.12x scales Tearblast 2x part hit 34 -> 76"), CalyxCombatStats::ScalePartDamage(34, 2.0f, 1.12f), 76);
	TestEqual(TEXT("ThreatScale 1.25x scales 240 -> 300"), CalyxCombatStats::ScaleThreat(240.0f, 1.25f), 300.0f, 1e-4f);
	TestEqual(TEXT("Heavy armor DamageTaken 0.72x reduces 25 -> 18"), CalyxCombatStats::ApplyDamageTaken(25, 0.72f, false), 18);
	TestEqual(TEXT("Guard + Heavy armor 0.72x single-pass 25 * 0.2 * 0.72 -> 4"), CalyxCombatStats::ApplyDamageTaken(25, 0.72f, true), 4);
	TestEqual(TEXT("Unguarded positive damage never rounds to 0"), CalyxCombatStats::ApplyDamageTaken(1, 0.25f, false), 1);

	// 4. Null character defaults to Guest-safe play/stats/skills
	TestFalse(TEXT("Null character cannot play"), CalyxCombatStats::AllowsPlay(nullptr));
	const FCalGearStats NullStats = CalyxCombatStats::StatsFor(nullptr, ECalyxWeapon::Spear);
	TestEqual(TEXT("Null character HitScale is 1.0"), NullStats.HitScale, 1.0f, 1e-6f);
	TestEqual(TEXT("Null character DamageTaken is 1.0"), NullStats.DamageTaken, 1.0f, 1e-6f);

	// 5. FrostCoil scaling in FCalElements::Apply (without altering Brittle multiplier or duration)
	{
		FCalElements Baseline;
		const FCalElementResult BaseHit = Baseline.Apply(ECalAction::Frost, 10.0, false, false, false, 1.0f);
		TestTrue(TEXT("Baseline Frost applies buildup"), BaseHit.bAppliedBuildup);
		TestFalse(TEXT("Baseline Frost does not proc in 1 hit"), BaseHit.bFrostTriggered);
		TestEqual(TEXT("Baseline Frost buildup is 0.60"), Baseline.FrostBuildup01(10.0), 0.60f, 1e-4f);

		FCalElements Coiled;
		const FCalElementResult CoilHit = Coiled.Apply(ECalAction::Frost, 10.0, false, false, false, 1.25f);
		TestTrue(TEXT("Coiled Frost applies buildup"), CoilHit.bAppliedBuildup);
		TestFalse(TEXT("1.25x Frost does not proc in 1 hit"), CoilHit.bFrostTriggered);
		TestEqual(TEXT("1.25x Frost buildup is 0.75"), Coiled.FrostBuildup01(10.0), 0.75f, 1e-4f);

		FCalElements HighCoil;
		const FCalElementResult HighHit = HighCoil.Apply(ECalAction::Frost, 10.0, false, false, false, 1.70f);
		TestTrue(TEXT("1.70x Frost procs Brittle in 1 hit"), HighHit.bFrostTriggered);
		TestEqual(TEXT("Brittle multiplier remains 1.5x (never double-scaled)"), HighCoil.DamageMultiplier(12.0), 1.5f, 1e-5f);
		TestEqual(TEXT("Brittle duration remains 8.0s"), HighCoil.FrostRemainingSec(10.0), 8.0f, 1e-4f);

		FCalElements BadCoil;
		BadCoil.Apply(ECalAction::Frost, 10.0, false, false, false, NaN);
		TestEqual(TEXT("NaN FrostScale falls back to 0.60"), BadCoil.FrostBuildup01(10.0), 0.60f, 1e-4f);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatGearMitigationRegenCooldownAndUnlocksTest,
	"Calyx.Combat.GearMitigationRegenCooldownAndUnlocks",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatGearMitigationRegenCooldownAndUnlocksTest::RunTest(const FString& Parameters)
{
	// 1. Single-pass armor mitigation in FCalyxCombatSim::Mitigate (plus shield/dome priority)
	{
		FCalyxCombatSim Sim;
		Sim.Reset(10.0);

		bool bChanged = false;
		TestEqual(TEXT("Unguarded 40 dmg with 0.75 DamageTaken -> 30"),
			Sim.Mitigate(40, 10.0, ECalyxWeapon::Spear, false, bChanged, 0.75f), 30);
		TestFalse(TEXT("Unguarded mitigation does not mutate charge"), bChanged);

		FCalyxCombatStepEvents Ev;
		Sim.Guard(true, MakeCtx(10.0, ECalyxWeapon::Spear), Ev);
		TestEqual(TEXT("Guarded 40 dmg with 0.75 DamageTaken -> 40 * 0.2 * 0.75 = 6"),
			Sim.Mitigate(40, 10.2, ECalyxWeapon::Spear, false, bChanged, 0.75f), 6);
		TestTrue(TEXT("Guarded block awards charge"), bChanged);
		TestEqual(TEXT("Guard block charge is +30"), static_cast<int32>(Sim.ChargeValue), 30);

		// Ally dome still absorbs 100% regardless of DamageTaken
		TestEqual(TEXT("Aegis Dome absorbs 100% with DamageTaken 1.25"),
			Sim.Mitigate(40, 10.3, ECalyxWeapon::Spear, true, bChanged, 1.25f), 0);
	}

	// 2. Heavy armor RegenScale slows stamina recovery, delays exhaustion clearance, and snapshots cleanly on gear swap
	{
		FCalyxCombatSim Sim;
		Sim.Reset(0.0);

		FCalyxCombatContext SprintCtx = MakeCtx(0.0, ECalyxWeapon::Spear, true, false, true);
		SprintCtx.RegenScale = 0.75f;
		FCalyxCombatStepEvents Ev;
		Sim.Tick(SprintCtx, Ev);

		// Sprint to exhaustion at t = 5.60
		SprintCtx.Now = 5.60;
		FCalyxCombatStepEvents ExhEv;
		Sim.Tick(SprintCtx, ExhEv);
		TestTrue(TEXT("Exhausted after sprint"), ExhEv.bStopSprint);

		// After 0.75s delay + 0.90s regen:
		// Guest (1.0x) would be at 25.2 (>= 25 recovered), Heavy (0.75x) is at 18.9 (still exhausted!)
		TestEqual(TEXT("Heavy stamina at +1.65s is 18.9"),
			CalyxCombatQuery::EvalStamina(Sim.StaminaState, 7.25, 0.75f), 18.9f, 1e-2f);
		TestTrue(TEXT("Heavy armor still exhausted at 7.25s"),
			CalyxCombatQuery::EvalExhausted(Sim.StaminaState, 7.25, 0.75f));
		TestFalse(TEXT("Heavy armor cannot sprint at 7.25s"),
			Sim.CanSprint(7.25, ECalyxWeapon::Spear, 0.75f));

		// At +0.75s delay + 1.20s regen -> 25.2 (>= 25) -> recovered
		TestFalse(TEXT("Heavy armor recovers by 7.55s"),
			CalyxCombatQuery::EvalExhausted(Sim.StaminaState, 7.55, 0.75f));
		TestTrue(TEXT("Heavy armor can sprint at 7.55s"),
			Sim.CanSprint(7.55, ECalyxWeapon::Spear, 0.75f));

		// Mid-regen gear swap from 1.0x -> 0.5x preserves prior recovered stamina without jump
		Sim.Reset(10.0);
		FCalyxCombatContext DodgeCtx = MakeCtx(10.0, ECalyxWeapon::Spear);
		DodgeCtx.RegenScale = 1.0f;
		Sim.OnDodge(DodgeCtx, Ev); // Stamina = 75, delay = 0.75 (regen starts at 10.75)

		// At t = 11.25 (0.5s of 1.0x regen -> 75 + 14 = 89), swap to 0.5x RegenScale
		FCalyxCombatContext SwapGearCtx = MakeCtx(11.25, ECalyxWeapon::Spear);
		SwapGearCtx.RegenScale = 0.5f;
		FCalyxCombatStepEvents GearEv;
		Sim.Tick(SwapGearCtx, GearEv);
		TestTrue(TEXT("Mid-regen gear swap updates replicated stamina anchor"), GearEv.bStateChanged);
		TestEqual(TEXT("Stamina preserved at 89.0 at swap moment"),
			CalyxCombatQuery::EvalStamina(Sim.StaminaState, 11.25, 0.5f), 89.0f, 1e-2f);
		// Next 0.5s at 0.5x (14/s) -> 89 + 7 = 96
		TestEqual(TEXT("Subsequent regen uses new 0.5x rate (96.0)"),
			CalyxCombatQuery::EvalStamina(Sim.StaminaState, 11.75, 0.5f), 96.0f, 1e-2f);
	}

	// 3. Light armor CooldownScale shortens cooldowns and cooperates with the kept press
	{
		FCalyxCombatSim Sim;
		Sim.Reset(10.0);

		FCalyxCombatContext HasteCtx = MakeCtx(10.0, ECalyxWeapon::Bow);
		HasteCtx.CooldownScale = 0.85f; // Fire 6.0s -> 5.1s
		FCalyxCombatStepEvents CastEv;
		Sim.SkillPressed(0, HasteCtx, CastEv);
		TestEqual(TEXT("Fire Arrow fired with haste"), CastEv.PoseAction, ECalAction::Fire);
		TestEqual(TEXT("Fire Arrow CD scaled to 5.1s"),
			CalyxCombatQuery::CooldownLeft(Sim.Cooldowns, ECalAction::Fire, 10.0, 0.85f), 5.1f, 1e-4f);

		// At t = 15.00 (0.10s left), a press of Fire is kept and fires at 15.10
		HasteCtx.Now = 15.00;
		FCalyxCombatStepEvents BufEv;
		Sim.SkillPressed(0, HasteCtx, BufEv);
		TestTrue(TEXT("Hasted Fire kept just before its 5.1s are over"), Sim.Buffered.Kind == ECalyxBufferedKind::Skill);

		HasteCtx.Now = 15.10;
		FCalyxCombatStepEvents ReadyEv;
		Sim.Tick(HasteCtx, ReadyEv);
		TestEqual(TEXT("Buffered hasted Fire cast at 15.10"), ReadyEv.PoseAction, ECalAction::Fire);

		// Casting without haste (10.0s Volley) then inspecting with haste must not falsely clip remaining CD
		FCalyxCombatContext BaseCtx = MakeCtx(30.0, ECalyxWeapon::Bow);
		BaseCtx.CooldownScale = 1.0f;
		Sim.SkillPressed(3, BaseCtx, CastEv);
		TestEqual(TEXT("Existing 10s Volley CD not clipped by later haste query"),
			CalyxCombatQuery::CooldownLeft(Sim.Cooldowns, ECalAction::Volley, 30.5, 0.85f), 9.5f, 1e-4f);
	}

	// 4. Weapon skill unlocks (AllowsSkill masks) enforced on direct press and buffered consumption
	{
		FCalyxCombatSim Sim;
		Sim.Reset(10.0);

		// Spear slots 0,1,2 unlocked (0x07), slot 3 (Dome) locked; Bow only slot 0 unlocked (0x01)
		FCalyxCombatContext Ctx = MakeCtx(10.0, ECalyxWeapon::Spear);
		Ctx.SetSkillMask(ECalyxWeapon::Spear, 0x07);
		Ctx.SetSkillMask(ECalyxWeapon::Bow, 0x01);

		FCalyxCombatStepEvents LockedEv;
		Sim.SkillPressed(3, Ctx, LockedEv);
		TestEqual(TEXT("Locked Spear slot 3 (Dome) rejected"), LockedEv.PoseAction, ECalAction::None);
		TestFalse(TEXT("Locked skill is not buffered"), Sim.Buffered.IsSet());

		FCalyxCombatStepEvents UnlockedEv;
		Sim.SkillPressed(0, Ctx, UnlockedEv);
		TestEqual(TEXT("Unlocked Spear slot 0 (Lunge) allowed"), UnlockedEv.PoseAction, ECalAction::Lunge);

		// Keep unlocked Spear slot 2 during the shared second, then swap context to Bow where slot 2 is locked -> must clear, not cast
		Ctx.Now = 10.75;
		FCalyxCombatStepEvents BufEv;
		Sim.SkillPressed(2, Ctx, BufEv);
		TestTrue(TEXT("Unlocked Spear slot 2 kept during the shared second"), Sim.Buffered.Kind == ECalyxBufferedKind::Skill);

		FCalyxCombatContext BowLockedCtx = MakeCtx(11.0, ECalyxWeapon::Bow);
		BowLockedCtx.SetSkillMask(ECalyxWeapon::Spear, 0x07);
		BowLockedCtx.SetSkillMask(ECalyxWeapon::Bow, 0x01);
		FCalyxCombatStepEvents ConsumeEv;
		Sim.Tick(BowLockedCtx, ConsumeEv);
		TestEqual(TEXT("Buffered slot 2 rejected on Bow where locked"), ConsumeEv.PoseAction, ECalAction::None);
		TestFalse(TEXT("Locked buffered skill cleared"), Sim.Buffered.IsSet());

		// Non-playing profile (bCanAct = false, masks 0) cannot act at all
		FCalyxCombatContext BlockedCtx = MakeCtx(12.0, ECalyxWeapon::Spear, false);
		BlockedCtx.SetSkillMask(ECalyxWeapon::Spear, 0);
		BlockedCtx.SetSkillMask(ECalyxWeapon::Bow, 0);
		FCalyxCombatStepEvents NoActEv;
		Sim.PrimaryPressed(BlockedCtx, NoActEv);
		Sim.SkillPressed(0, BlockedCtx, NoActEv);
		Sim.RequestSwap(BlockedCtx, NoActEv);
		TestEqual(TEXT("Non-playing profile emits no combat action"), NoActEv.PoseAction, ECalAction::None);
		TestFalse(TEXT("Non-playing profile cannot swap"), NoActEv.bCommitSwap);
		TestFalse(TEXT("Non-playing profile cannot dodge"), Sim.CanDodge(BlockedCtx));
	}

	return true;
}

// ---------------------------------------------------------------- Part 8: All 5 Weapons, Charge, Channels, Overdrive

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatWeaponPairSwapAndNoLeaksTest,
	"Calyx.Combat.WeaponPairSwapAndNoLeaks",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatWeaponPairSwapAndNoLeaksTest::RunTest(const FString& Parameters)
{
	FCalyxCombatSim Sim;
	Sim.Reset(10.0);

	// 1. Non-default equipped pair (Maul primary + Mender secondary) swaps cleanly via CalyxRoster::Alternate
	{
		FCalyxCombatStepEvents SwapEv;
		Sim.RequestSwap(MakePairCtx(10.0, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Mender), SwapEv);
		TestTrue(TEXT("Swap emitted for Maul -> Mender"), SwapEv.bCommitSwap);
		TestEqual(TEXT("New weapon is Mender"), SwapEv.NewWeapon, ECalyxWeapon::Mender);
		TestTrue(TEXT("IsSwapping active"), CalyxCombatQuery::IsSwapping(Sim.SwapState, 10.0));

		FCalyxCombatStepEvents MidSwapEv;
		Sim.Tick(MakePairCtx(10.50, ECalyxWeapon::Mender, ECalyxWeapon::Maul, ECalyxWeapon::Mender), MidSwapEv);
		TestFalse(TEXT("Swap ended at +0.50s"), CalyxCombatQuery::IsSwapping(Sim.SwapState, 10.50));

		FCalyxCombatStepEvents SwapBackEv;
		Sim.RequestSwap(MakePairCtx(10.55, ECalyxWeapon::Mender, ECalyxWeapon::Maul, ECalyxWeapon::Mender), SwapBackEv);
		TestTrue(TEXT("Swap back emitted for Mender -> Maul"), SwapBackEv.bCommitSwap);
		TestEqual(TEXT("New weapon is Maul"), SwapBackEv.NewWeapon, ECalyxWeapon::Maul);
	}

	// 2. Leftover held RMB from Spear Guard swapping to Maul must NOT auto-start MaulSmash charge
	{
		Sim.Reset(20.0);
		FCalyxCombatStepEvents GuardEv;
		Sim.Guard(true, MakePairCtx(20.0, ECalyxWeapon::Spear, ECalyxWeapon::Spear, ECalyxWeapon::Maul), GuardEv);
		TestTrue(TEXT("Spear Guard raised"), CalyxCombatQuery::IsGuarding(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Spear, 20.0));

		FCalyxCombatStepEvents SwapEv;
		Sim.RequestSwap(MakePairCtx(20.1, ECalyxWeapon::Spear, ECalyxWeapon::Spear, ECalyxWeapon::Maul), SwapEv);
		TestEqual(TEXT("Swapped Spear -> Maul"), SwapEv.NewWeapon, ECalyxWeapon::Maul);

		// Swap completes at 20.60 while RMB is still held from Spear Guard
		FCalyxCombatStepEvents FinishEv;
		Sim.Tick(MakePairCtx(20.60, ECalyxWeapon::Maul, ECalyxWeapon::Spear, ECalyxWeapon::Maul), FinishEv);
		TestFalse(TEXT("Leftover Spear RMB hold does not auto-charge MaulSmash"),
			CalyxCombatQuery::IsSecondaryCharging(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Maul, 20.60));
		TestEqual(TEXT("No leaked MaulSmash fired"), FinishEv.ResolvedMoves.Num(), 0);

		// Releasing leftover RMB and pressing freshly starts MaulSmash charge normally
		FCalyxCombatStepEvents RelEv;
		Sim.Guard(false, MakePairCtx(20.65, ECalyxWeapon::Maul, ECalyxWeapon::Spear, ECalyxWeapon::Maul), RelEv);
		TestEqual(TEXT("Releasing locked-out RMB fires nothing"), RelEv.ResolvedMoves.Num(), 0);

		FCalyxCombatStepEvents FreshEv;
		Sim.Guard(true, MakePairCtx(20.70, ECalyxWeapon::Maul, ECalyxWeapon::Spear, ECalyxWeapon::Maul), FreshEv);
		TestTrue(TEXT("Fresh RMB press starts MaulSmash charge"),
			CalyxCombatQuery::IsSecondaryCharging(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Maul, 20.70));
	}

	// 3. Leftover held RMB from Bow Zoom swapping to Mender must NOT auto-start HealBeam; intentional post-swap buffer DOES
	{
		Sim.Reset(30.0);
		FCalyxCombatStepEvents ZoomEv;
		Sim.Guard(true, MakePairCtx(30.0, ECalyxWeapon::Bow, ECalyxWeapon::Bow, ECalyxWeapon::Mender), ZoomEv);

		FCalyxCombatStepEvents SwapEv;
		Sim.RequestSwap(MakePairCtx(30.1, ECalyxWeapon::Bow, ECalyxWeapon::Bow, ECalyxWeapon::Mender), SwapEv);
		TestEqual(TEXT("Swapped Bow -> Mender"), SwapEv.NewWeapon, ECalyxWeapon::Mender);

		FCalyxCombatStepEvents FinishEv;
		Sim.Tick(MakePairCtx(30.60, ECalyxWeapon::Mender, ECalyxWeapon::Bow, ECalyxWeapon::Mender), FinishEv);
		TestFalse(TEXT("Leftover Bow RMB hold does not leak HealBeam"), CalyxCombatQuery::IsChanneling(Sim.ActionState, 30.60));
		TestEqual(TEXT("No leaked HealBeam tick"), FinishEv.ResolvedMoves.Num(), 0);

		// Clean swap Mender -> Pulse -> buffer RMB near end of swap -> starts PulseLob charge cleanly
		Sim.Guard(false, MakePairCtx(30.65, ECalyxWeapon::Mender, ECalyxWeapon::Pulse, ECalyxWeapon::Mender), FinishEv);
		Sim.RequestSwap(MakePairCtx(30.70, ECalyxWeapon::Mender, ECalyxWeapon::Pulse, ECalyxWeapon::Mender), SwapEv);
		TestEqual(TEXT("Swapped Mender -> Pulse"), SwapEv.NewWeapon, ECalyxWeapon::Pulse);

		FCalyxCombatStepEvents BufEv;
		Sim.Guard(true, MakePairCtx(31.10, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Mender), BufEv);
		TestFalse(TEXT("PulseLob does not charge during swap"),
			CalyxCombatQuery::IsSecondaryCharging(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Pulse, 31.10));

		FCalyxCombatStepEvents PostSwapEv;
		Sim.Tick(MakePairCtx(31.20, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Mender), PostSwapEv);
		TestTrue(TEXT("Buffered RMB starts PulseLob charge at swap end"),
			CalyxCombatQuery::IsSecondaryCharging(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Pulse, 31.20));
	}

	// 4. External armory weapon change mid-action/channel/charge clears stale state with zero action leaks
	{
		Sim.Reset(40.0);
		FCalyxCombatStepEvents StartEv;
		Sim.SkillPressed(3, MakePairCtx(40.0, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Bow), StartEv); // Beam channel
		TestEqual(TEXT("Beam channel active"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 40.0), ECalAction::Beam);

		// Simulate external weapon replacement (now holding Spear)
		FCalyxCombatStepEvents MismatchEv;
		Sim.Tick(MakePairCtx(40.10, ECalyxWeapon::Spear, ECalyxWeapon::Spear, ECalyxWeapon::Bow), MismatchEv);
		TestEqual(TEXT("Stale Beam cancelled on weapon mismatch"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 40.10), ECalAction::None);
		TestEqual(TEXT("No leaked Beam tick on mismatched weapon"), MismatchEv.ResolvedMoves.Num(), 0);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatSecondaryChargeReleaseTest,
	"Calyx.Combat.SecondaryChargeRelease",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatSecondaryChargeReleaseTest::RunTest(const FString& Parameters)
{
	const FCalMove& SmashMove = CalyxWeapons::Get(ECalAction::MaulSmash);
	const FCalMove& LobMove = CalyxWeapons::Get(ECalAction::PulseLob);

	// 1. MaulSmash partial charge release preserves exact DrawAlpha through windup
	{
		FCalyxCombatSim Sim;
		Sim.Reset(10.0);

		FCalyxCombatStepEvents PressEv;
		Sim.Guard(true, MakePairCtx(10.0, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), PressEv);
		TestTrue(TEXT("MaulSmash charging active"),
			CalyxCombatQuery::IsSecondaryCharging(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Maul, 10.0));
		TestFalse(TEXT("Cannot sprint while charging MaulSmash"), Sim.CanSprint(10.0, ECalyxWeapon::Maul));
		TestTrue(TEXT("Can dodge out of MaulSmash charge"), Sim.CanDodge(MakePairCtx(10.1, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow)));

		// Duplicate Guard(true) while already charging must not reset ChargeStartTime or create a buffer
		FCalyxCombatStepEvents DupEv;
		Sim.Guard(true, MakePairCtx(10.15, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), DupEv);
		TestEqual(TEXT("Duplicate press kept ChargeStartTime"), Sim.StanceState.ChargeStartTime, 10.0, 1e-5);
		TestFalse(TEXT("Duplicate press created no buffer"), Sim.Buffered.IsSet());

		// Half charge release
		const float FullChargeSec = CalyxCombatQuery::SecondaryChargeDurationSec(ECalyxWeapon::Maul, -1000.0, 10.0);
		const double HalfTime = 10.0 + static_cast<double>(FullChargeSec * 0.5f);
		TestEqual(TEXT("SecondaryCharge01 at midpoint is 0.5"),
			CalyxCombatQuery::SecondaryCharge01(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Maul, HalfTime), 0.5f, 1e-3f);

		FCalyxCombatStepEvents RelEv;
		Sim.Guard(false, MakePairCtx(HalfTime, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), RelEv);
		TestFalse(TEXT("No longer charging after release"),
			CalyxCombatQuery::IsSecondaryCharging(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Maul, HalfTime));
		TestEqual(TEXT("MaulSmash pose emitted"), RelEv.PoseAction, ECalAction::MaulSmash);

		FCalyxCombatStepEvents ImpactEv;
		if (SmashMove.WindupSec > 0.0f)
		{
			TestEqual(TEXT("No resolve before MaulSmash windup"), RelEv.ResolvedMoves.Num(), 0);
			Sim.Tick(MakePairCtx(HalfTime + static_cast<double>(SmashMove.WindupSec), ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), ImpactEv);
		}
		else
		{
			ImpactEv = RelEv;
		}
		TestEqual(TEXT("MaulSmash resolved once"), ImpactEv.ResolvedMoves.Num(), 1);
		if (ImpactEv.ResolvedMoves.Num() == 1)
		{
			TestEqual(TEXT("Resolved MaulSmash"), ImpactEv.ResolvedMoves[0].Action, ECalAction::MaulSmash);
			TestEqual(TEXT("MaulSmash DrawAlpha preserved at 0.5"), ImpactEv.ResolvedMoves[0].DrawAlpha, 0.5f, 1e-3f);
		}
	}

	// 2. PulseLob auto-release at full charge (DrawAlpha == 1.0) and no auto-re-charge while RMB remains held
	{
		FCalyxCombatSim Sim;
		Sim.Reset(20.0);

		FCalyxCombatStepEvents PressEv;
		Sim.Guard(true, MakePairCtx(20.0, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Bow), PressEv);
		TestTrue(TEXT("PulseLob charging started"),
			CalyxCombatQuery::IsSecondaryCharging(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Pulse, 20.0));

		const float LobFullChargeSec = CalyxCombatQuery::SecondaryChargeDurationSec(ECalyxWeapon::Pulse, -1000.0, 20.0);
		const double FullTime = 20.0 + static_cast<double>(LobFullChargeSec);
		FCalyxCombatStepEvents AutoEv;
		Sim.Tick(MakePairCtx(FullTime, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Bow), AutoEv);
		TestEqual(TEXT("PulseLob auto-released on full charge"), AutoEv.PoseAction, ECalAction::PulseLob);

		FCalyxCombatStepEvents ResolveEv;
		if (LobMove.WindupSec > 0.0f)
		{
			Sim.Tick(MakePairCtx(FullTime + static_cast<double>(LobMove.WindupSec), ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Bow), ResolveEv);
		}
		else
		{
			ResolveEv = AutoEv;
		}
		TestEqual(TEXT("Full-charge PulseLob resolved once"), ResolveEv.ResolvedMoves.Num(), 1);
		if (ResolveEv.ResolvedMoves.Num() == 1)
		{
			TestEqual(TEXT("Resolved PulseLob"), ResolveEv.ResolvedMoves[0].Action, ECalAction::PulseLob);
			TestEqual(TEXT("Auto-released PulseLob DrawAlpha is 1.0"), ResolveEv.ResolvedMoves[0].DrawAlpha, 1.0f, 1e-4f);
		}

		// After PulseLob ends, continuing to hold RMB must NOT auto-start a second charge
		const double AfterLob = FullTime + static_cast<double>(SafeTestMoveDuration(LobMove)) + static_cast<double>(LobMove.CooldownSec) + 0.2;
		FCalyxCombatStepEvents StillHeldEv;
		Sim.Tick(MakePairCtx(AfterLob, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Bow), StillHeldEv);
		TestFalse(TEXT("Holding RMB after full auto-release does not auto-restart charge"),
			CalyxCombatQuery::IsSecondaryCharging(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Pulse, AfterLob));
		TestEqual(TEXT("No unintended second PulseLob"), StillHeldEv.PoseAction, ECalAction::None);
	}

	// 3. Cancellation on Dodge, Swap, CancelInput, Defeat, and Skill interruption never fires Smash/Lob
	{
		FCalyxCombatSim Sim;
		Sim.Reset(30.0);

		// Cancel via Dodge
		FCalyxCombatStepEvents Ev;
		Sim.Guard(true, MakePairCtx(30.0, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), Ev);
		FCalyxCombatStepEvents DodgeEv;
		Sim.OnDodge(MakePairCtx(30.2, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), DodgeEv);
		TestFalse(TEXT("Dodge cancelled MaulSmash charge"),
			CalyxCombatQuery::IsSecondaryCharging(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Maul, 30.2));
		TestEqual(TEXT("Dodge cancel did not fire MaulSmash"), DodgeEv.ResolvedMoves.Num(), 0);
		Sim.Guard(false, MakePairCtx(30.25, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), Ev);
		TestEqual(TEXT("Release after dodge cancel fires nothing"), Ev.ResolvedMoves.Num(), 0);

		// Cancel via CancelInput (focus loss)
		Sim.Guard(true, MakePairCtx(32.0, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Bow), Ev);
		FCalyxCombatStepEvents CancelEv;
		Sim.CancelInput(MakePairCtx(32.2, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Bow), CancelEv);
		TestFalse(TEXT("CancelInput aborted PulseLob charge"),
			CalyxCombatQuery::IsSecondaryCharging(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Pulse, 32.2));
		TestEqual(TEXT("CancelInput fired nothing"), CancelEv.ResolvedMoves.Num(), 0);

		// Cancel via Swap
		Sim.Guard(true, MakePairCtx(34.0, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Pulse), Ev);
		FCalyxCombatStepEvents SwapEv;
		Sim.RequestSwap(MakePairCtx(34.2, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Pulse), SwapEv);
		TestTrue(TEXT("Swap allowed out of charge"), SwapEv.bCommitSwap);
		TestEqual(TEXT("Swap cancelled charge without firing"), SwapEv.ResolvedMoves.Num(), 0);

		// Skill press interrupts charge immediately
		Sim.Reset(40.0);
		Sim.Guard(true, MakePairCtx(40.0, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Bow), Ev);
		FCalyxCombatStepEvents SkillEv;
		Sim.SkillPressed(0, MakePairCtx(40.2, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Bow), SkillEv); // Blaze
		TestEqual(TEXT("Skill Blaze interrupted PulseLob charge"), SkillEv.PoseAction, ECalAction::Blaze);
		TestFalse(TEXT("No longer charging after skill interrupt"),
			CalyxCombatQuery::IsSecondaryCharging(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Pulse, 40.2));
	}

	// 4. Buffered quick-release tap during MaulSwing fires tap-charged MaulSmash (SecondaryMinChargeAlpha)
	{
		FCalyxCombatSim Sim;
		Sim.Reset(50.0);
		const FCalMove& SwingMove = CalyxWeapons::Get(ECalAction::MaulSwing);
		const double SwingEnd = 50.0 + static_cast<double>(SafeTestMoveDuration(SwingMove));

		FCalyxCombatStepEvents Ev;
		Sim.PrimaryPressed(MakePairCtx(50.0, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), Ev);
		Sim.PrimaryReleased(MakePairCtx(50.005, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), Ev);
		const double TapTime = FMath::Max(50.01, SwingEnd - 0.10);
		Sim.Guard(true, MakePairCtx(TapTime, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), Ev);
		Sim.Guard(false, MakePairCtx(TapTime + 0.02, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), Ev);
		TestTrue(TEXT("Quick-tap secondary buffered"), Sim.Buffered.Kind == ECalyxBufferedKind::Guard && Sim.Buffered.bQuickRelease);

		FCalyxCombatStepEvents ConsumeEv;
		Sim.Tick(MakePairCtx(SwingEnd, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), ConsumeEv);
		TestEqual(TEXT("Buffered tap released MaulSmash at swing end"), ConsumeEv.PoseAction, ECalAction::MaulSmash);
		const float ExpectedMinTap = CalyxCombatQuery::SecondaryChargeMinTap(ECalyxWeapon::Maul);
		if (SmashMove.WindupSec > 0.0f)
		{
			FCalyxCombatStepEvents ImpactEv;
			Sim.Tick(MakePairCtx(SwingEnd + static_cast<double>(SmashMove.WindupSec), ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), ImpactEv);
			TestEqual(TEXT("Buffered tap MaulSmash resolved"), ImpactEv.ResolvedMoves.Num(), 1);
			if (ImpactEv.ResolvedMoves.Num() == 1)
			{
				TestEqual(TEXT("Tap MaulSmash uses MinTapCharge"), ImpactEv.ResolvedMoves[0].DrawAlpha, ExpectedMinTap, 1e-4f);
			}
		}
		else
		{
			bool bFoundSmash = false;
			for (const FCalyxResolveMoveEvent& R : ConsumeEv.ResolvedMoves)
			{
				if (R.Action == ECalAction::MaulSmash)
				{
					bFoundSmash = true;
					TestEqual(TEXT("Tap MaulSmash uses MinTapCharge"), R.DrawAlpha, ExpectedMinTap, 1e-4f);
				}
			}
			TestTrue(TEXT("Immediate tap MaulSmash resolved"), bFoundSmash);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatBoundedChannelsTest,
	"Calyx.Combat.BoundedChannels",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatBoundedChannelsTest::RunTest(const FString& Parameters)
{
	// 1. Pulse Overload Beam (Skill 3): exact repeated pulse schedule, bounded finish, and hitch safety
	{
		FCalyxCombatSim Sim;
		Sim.Reset(10.0);
		const FCalyxChannelSchedule Sched = CalyxCombatQuery::ComputeChannelSchedule(ECalAction::Beam, 1.0f);
		TestEqual(TEXT("Beam schedule matches Pulse.Beam.TickCount"), Sched.MaxTicks, CalyxWeapons::Pulse().Beam.TickCount);
		const FCalyxChannelSchedule WwSched = CalyxCombatQuery::ComputeChannelSchedule(ECalAction::Whirlwind, 1.0f);
		TestEqual(TEXT("Whirlwind schedule matches Maul.Whirlwind.TickCount"), WwSched.MaxTicks, CalyxWeapons::Maul().Whirlwind.TickCount);

		int32 TotalPulses = 0;
		FCalyxCombatStepEvents StartEv;
		Sim.SkillPressed(3, MakePairCtx(10.0, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Bow), StartEv);
		TestEqual(TEXT("Beam pose emitted"), StartEv.PoseAction, ECalAction::Beam);
		TestTrue(TEXT("IsChanneling true during Beam"), CalyxCombatQuery::IsChanneling(Sim.ActionState, 10.0));
		TestEqual(TEXT("Replicated Duration matches channel schedule"), Sim.ActionState.Duration, Sched.DurationSec, 1e-4f);
		TestFalse(TEXT("Cannot sprint while channeling Beam"), Sim.CanSprint(10.0, ECalyxWeapon::Pulse));
		TestTrue(TEXT("Can dodge-cancel Beam"), Sim.CanDodge(MakePairCtx(10.05, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Bow)));
		TotalPulses += StartEv.ResolvedMoves.Num();

		// Step in small increments across the full bounded duration
		const double Step = 0.05;
		for (double T = 10.05; T <= 10.0 + static_cast<double>(Sched.DurationSec) + 0.15; T += Step)
		{
			FCalyxCombatStepEvents Ev;
			Sim.Tick(MakePairCtx(T, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Bow), Ev);
			for (const FCalyxResolveMoveEvent& R : Ev.ResolvedMoves)
			{
				TestEqual(TEXT("Channel pulse is Beam"), R.Action, ECalAction::Beam);
				++TotalPulses;
			}
		}
		TestEqual(TEXT("Beam emitted exact bounded pulse count"), TotalPulses, Sched.MaxTicks);
		TestFalse(TEXT("Beam ended cleanly after bounded duration"),
			CalyxCombatQuery::IsChanneling(Sim.ActionState, 10.0 + static_cast<double>(Sched.DurationSec) + 0.01));
	}

	// 2. Beam cancellation on Dodge / Swap / CancelInput stops remaining pulses and preserves cooldown (no bypass)
	{
		FCalyxCombatSim Sim;
		Sim.Reset(20.0);
		const FCalMove& BeamMove = CalyxWeapons::Get(ECalAction::Beam);
		const FCalyxChannelSchedule Sched = CalyxCombatQuery::ComputeChannelSchedule(ECalAction::Beam, 1.0f);

		FCalyxCombatStepEvents StartEv;
		Sim.SkillPressed(3, MakePairCtx(20.0, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Bow), StartEv);
		const double CancelAt = 20.0 + static_cast<double>(Sched.FirstTickSec) + static_cast<double>(Sched.TickIntervalSec * 0.5f);

		FCalyxCombatStepEvents DodgeEv;
		Sim.OnDodge(MakePairCtx(CancelAt, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Bow), DodgeEv);
		TestEqual(TEXT("Dodge cancelled Beam to None"), CalyxCombatQuery::ActiveAction(Sim.ActionState, CancelAt), ECalAction::None);

		// Ticking past original Beam duration must emit zero leaked pulses
		FCalyxCombatStepEvents LaterEv;
		Sim.Tick(MakePairCtx(20.0 + static_cast<double>(Sched.DurationSec), ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Bow), LaterEv);
		TestEqual(TEXT("Zero leaked pulses after Beam dodge-cancel"), LaterEv.ResolvedMoves.Num(), 0);
		if (BeamMove.CooldownSec > 0.0f)
		{
			TestTrue(TEXT("Beam cooldown still active after early cancel"),
				CalyxCombatQuery::CooldownLeft(Sim.Cooldowns, ECalAction::Beam, CancelAt) > 0.0f);
		}
	}

	// 3. Mender HealBeam (hold RMB): cancels immediately on RMB release, stops at bound without looping, and yields to skills
	{
		FCalyxCombatSim Sim;
		Sim.Reset(30.0);
		const FCalyxChannelSchedule Sched = CalyxCombatQuery::ComputeChannelSchedule(ECalAction::HealBeam, 1.0f);

		FCalyxCombatStepEvents HoldEv;
		Sim.Guard(true, MakePairCtx(30.0, ECalyxWeapon::Mender, ECalyxWeapon::Mender, ECalyxWeapon::Bow), HoldEv);
		TestEqual(TEXT("HealBeam started on RMB hold"), HoldEv.PoseAction, ECalAction::HealBeam);
		TestTrue(TEXT("IsChanneling true during HealBeam"), CalyxCombatQuery::IsChanneling(Sim.ActionState, 30.0));
		TestTrue(TEXT("IsAiming true during HealBeam"), CalyxCombatQuery::IsAiming(Sim.StanceState, Sim.SwapState, 30.0));

		// Release RMB before second pulse
		const double RelAt = 30.0 + static_cast<double>(Sched.FirstTickSec) + static_cast<double>(Sched.TickIntervalSec * 0.5f);
		FCalyxCombatStepEvents RelEv;
		Sim.Guard(false, MakePairCtx(RelAt, ECalyxWeapon::Mender, ECalyxWeapon::Mender, ECalyxWeapon::Bow), RelEv);
		TestEqual(TEXT("HealBeam cancelled on RMB release"), CalyxCombatQuery::ActiveAction(Sim.ActionState, RelAt), ECalAction::None);
		TestFalse(TEXT("IsAiming cleared on HealBeam release"), CalyxCombatQuery::IsAiming(Sim.StanceState, Sim.SwapState, RelAt));

		FCalyxCombatStepEvents PostRelEv;
		Sim.Tick(MakePairCtx(RelAt + static_cast<double>(Sched.TickIntervalSec), ECalyxWeapon::Mender, ECalyxWeapon::Mender, ECalyxWeapon::Bow), PostRelEv);
		TestEqual(TEXT("No HealBeam pulse after release"), PostRelEv.ResolvedMoves.Num(), 0);

		// Bounded end while RMB remains held: terminates cleanly and does not loop
		Sim.Reset(40.0);
		Sim.Guard(true, MakePairCtx(40.0, ECalyxWeapon::Mender, ECalyxWeapon::Mender, ECalyxWeapon::Bow), HoldEv);
		int32 BoundedPulses = HoldEv.ResolvedMoves.Num();
		const double EndAt = 40.0 + static_cast<double>(Sched.DurationSec);
		FCalyxCombatStepEvents HitchToEndEv;
		Sim.Tick(MakePairCtx(EndAt + 0.05, ECalyxWeapon::Mender, ECalyxWeapon::Mender, ECalyxWeapon::Bow), HitchToEndEv);
		BoundedPulses += HitchToEndEv.ResolvedMoves.Num();
		TestEqual(TEXT("Hitch to HealBeam bound emitted exact MaxTicks"), BoundedPulses, Sched.MaxTicks);
		TestEqual(TEXT("HealBeam stopped at bound even while RMB held"), CalyxCombatQuery::ActiveAction(Sim.ActionState, EndAt + 0.05), ECalAction::None);

		FCalyxCombatStepEvents AfterBoundEv;
		Sim.Tick(MakePairCtx(EndAt + 0.50, ECalyxWeapon::Mender, ECalyxWeapon::Mender, ECalyxWeapon::Bow), AfterBoundEv);
		TestEqual(TEXT("HealBeam did not auto-loop while RMB stayed held"), AfterBoundEv.ResolvedMoves.Num(), 0);

		// Emergency Mender skill (Purge, slot 1) interrupts active HealBeam cleanly
		Sim.Reset(50.0);
		Sim.Guard(true, MakePairCtx(50.0, ECalyxWeapon::Mender, ECalyxWeapon::Mender, ECalyxWeapon::Bow), HoldEv);
		FCalyxCombatStepEvents PurgeEv;
		Sim.SkillPressed(1, MakePairCtx(50.10, ECalyxWeapon::Mender, ECalyxWeapon::Mender, ECalyxWeapon::Bow), PurgeEv);
		TestEqual(TEXT("Purge interrupted HealBeam immediately"), PurgeEv.PoseAction, ECalAction::Purge);
		TestEqual(TEXT("Active action is now Purge"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 50.10), ECalAction::Purge);
	}

	// 4. CancelInput and Defeat cancel Whirlwind cleanly with zero leaked ticks
	{
		FCalyxCombatSim Sim;
		Sim.Reset(60.0);
		FCalyxCombatStepEvents StartEv;
		Sim.SkillPressed(1, MakePairCtx(60.0, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), StartEv);
		TestEqual(TEXT("Whirlwind started"), StartEv.PoseAction, ECalAction::Whirlwind);

		FCalyxCombatStepEvents CancelEv;
		Sim.CancelInput(MakePairCtx(60.05, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), CancelEv);
		TestEqual(TEXT("CancelInput aborted Whirlwind"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 60.05), ECalAction::None);

		FCalyxCombatStepEvents LaterEv;
		Sim.Tick(MakePairCtx(61.0, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), LaterEv);
		TestEqual(TEXT("No leaked Whirlwind pulses after CancelInput"), LaterEv.ResolvedMoves.Num(), 0);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatOverdriveTimingAndShockTest,
	"Calyx.Combat.OverdriveTimingAndShock",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatOverdriveTimingAndShockTest::RunTest(const FString& Parameters)
{
	const FCalMove& OdMove = CalyxWeapons::Get(ECalAction::Overdrive);
	const FCalMove& SwingMove = CalyxWeapons::Get(ECalAction::MaulSwing);
	const float ExpectedOdBuffSec = (CalyxWeapons::Maul().Overdrive.DurationSec > 0.0f)
		? CalyxWeapons::Maul().Overdrive.DurationSec
		: CalyxCombatConstants::OverdriveDefaultDurationSec;
	const float Speed = (CalyxWeapons::Maul().Overdrive.AttackSpeedMultiplier > 1.0f)
		? CalyxWeapons::Maul().Overdrive.AttackSpeedMultiplier
		: CalyxCombatConstants::OverdriveAttackSpeedScale;

	FCalyxCombatSim Sim;
	Sim.Reset(10.0);

	// 1. Cast Overdrive (Maul Skill 3) -> activates Overdrive buff at windup (or immediately if WindupSec == 0)
	FCalyxCombatStepEvents StartOdEv;
	Sim.SkillPressed(3, MakePairCtx(10.0, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), StartOdEv);
	TestEqual(TEXT("Overdrive pose emitted"), StartOdEv.PoseAction, ECalAction::Overdrive);

	const double OdActiveAt = 10.0 + static_cast<double>(OdMove.WindupSec);
	if (OdMove.WindupSec > 0.0f)
	{
		FCalyxCombatStepEvents OdImpactEv;
		Sim.Tick(MakePairCtx(OdActiveAt, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), OdImpactEv);
		TestEqual(TEXT("Overdrive resolved at windup"), OdImpactEv.ResolvedMoves.Num(), 1);
	}
	TestTrue(TEXT("Overdrive active on Maul"), CalyxCombatQuery::IsOverdriveActive(Sim.OverdriveEndTime, ECalyxWeapon::Maul, OdActiveAt));
	TestEqual(TEXT("Overdrive duration matches table/default"),
		CalyxCombatQuery::OverdriveTimeLeft(Sim.OverdriveEndTime, ECalyxWeapon::Maul, OdActiveAt), ExpectedOdBuffSec, 1e-4f);
	TestEqual(TEXT("AttackSpeedScale is OverdriveAttackSpeedScale"),
		CalyxCombatQuery::AttackSpeedScale(Sim.OverdriveEndTime, ECalyxWeapon::Maul, OdActiveAt), Speed, 1e-4f);

	// 2. MaulSwing during Overdrive runs at compressed speed and resolves with bEmpowered = true (shock!)
	const double SwingAt = 10.0 + static_cast<double>(SafeTestMoveDuration(OdMove)) + 0.05;
	FCalyxCombatStepEvents SwingEv;
	Sim.PrimaryPressed(MakePairCtx(SwingAt, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), SwingEv);
	Sim.PrimaryReleased(MakePairCtx(SwingAt + 0.02, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), SwingEv);
	TestEqual(TEXT("MaulSwing started"), SwingEv.PoseAction, ECalAction::MaulSwing);
	TestEqual(TEXT("MaulSwing duration compressed by Overdrive"),
		Sim.ActionState.Duration, SafeTestMoveDuration(SwingMove) / Speed, 1e-4f);

	const float CompressedWindup = SwingMove.WindupSec / Speed;
	FCalyxCombatStepEvents SwingImpactEv;
	if (CompressedWindup > 0.0f)
	{
		Sim.Tick(MakePairCtx(SwingAt + static_cast<double>(CompressedWindup), ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), SwingImpactEv);
	}
	else
	{
		SwingImpactEv = SwingEv;
	}
	TestEqual(TEXT("Overdrive MaulSwing resolved once"), SwingImpactEv.ResolvedMoves.Num(), 1);
	if (SwingImpactEv.ResolvedMoves.Num() == 1)
	{
		TestTrue(TEXT("Overdrive MaulSwing resolved shock-empowered"), SwingImpactEv.ResolvedMoves[0].bEmpowered);
	}

	// 3. MaulSmash charge duration compressed by Overdrive
	const double ChargeAt = SwingAt + static_cast<double>(Sim.ActionState.Duration) + 0.05;
	FCalyxCombatStepEvents ChargeEv;
	Sim.Guard(true, MakePairCtx(ChargeAt, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), ChargeEv);
	const float BaseMaulChargeSec = (CalyxWeapons::Maul().Charge.FullChargeSec > 0.0f)
		? CalyxWeapons::Maul().Charge.FullChargeSec
		: CalyxCombatConstants::MaulSmashFullChargeSec;
	TestEqual(TEXT("MaulSmash charge duration compressed by Overdrive"),
		Sim.StanceState.ChargeDuration, BaseMaulChargeSec / Speed, 1e-4f);
	Sim.CancelInput(MakePairCtx(ChargeAt + 0.05, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), ChargeEv);
	TestTrue(TEXT("CancelInput preserves Overdrive buff timer"),
		CalyxCombatQuery::IsOverdriveActive(Sim.OverdriveEndTime, ECalyxWeapon::Maul, ChargeAt + 0.05));

	// 4. Whirlwind started near Overdrive expiry empowers ticks before expiry and unempowers ticks after expiry
	{
		const FCalyxChannelSchedule FastWw = CalyxCombatQuery::ComputeChannelSchedule(ECalAction::Whirlwind, Speed);
		const double OdExpiresAt = Sim.OverdriveEndTime;
		const double WwStart = OdExpiresAt - static_cast<double>(FastWw.FirstTickSec) - static_cast<double>(FastWw.TickIntervalSec * 0.5f);
		if (WwStart > ChargeAt + 0.10 && FastWw.MaxTicks >= 2)
		{
			FCalyxCombatStepEvents WwEv;
			Sim.SkillPressed(1, MakePairCtx(WwStart, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), WwEv);
			TestEqual(TEXT("Whirlwind started with compressed Overdrive duration"), Sim.ActionState.Duration, FastWw.DurationSec, 1e-4f);

			bool bSawEmpowered = false;
			bool bSawUnempowered = false;
			for (const FCalyxResolveMoveEvent& R : WwEv.ResolvedMoves)
			{
				bSawEmpowered |= R.bEmpowered;
				bSawUnempowered |= !R.bEmpowered;
			}
			for (double T = WwStart + 0.02; T <= WwStart + static_cast<double>(FastWw.DurationSec) + 0.05; T += 0.02)
			{
				FCalyxCombatStepEvents StepEv;
				Sim.Tick(MakePairCtx(T, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), StepEv);
				for (const FCalyxResolveMoveEvent& R : StepEv.ResolvedMoves)
				{
					bSawEmpowered |= R.bEmpowered;
					bSawUnempowered |= !R.bEmpowered;
				}
			}
			TestTrue(TEXT("Whirlwind tick before Overdrive expiry is shock-empowered"), bSawEmpowered);
			TestTrue(TEXT("Whirlwind tick after Overdrive expiry is not shock-empowered"), bSawUnempowered);
		}
	}

	// 5. Swapping away from Maul clears Overdrive immediately (no role buff leak, no cooldown bypass)
	{
		FCalyxCombatSim SwapSim;
		SwapSim.Reset(100.0);
		FCalyxCombatStepEvents Ev;
		SwapSim.SkillPressed(3, MakePairCtx(100.0, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), Ev);
		if (OdMove.WindupSec > 0.0f)
		{
			SwapSim.Tick(MakePairCtx(100.0 + static_cast<double>(OdMove.WindupSec), ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), Ev);
		}
		const double SwapAt = 100.0 + static_cast<double>(SafeTestMoveDuration(OdMove)) + 0.05;
		TestTrue(TEXT("Overdrive active before swap"), CalyxCombatQuery::IsOverdriveActive(SwapSim.OverdriveEndTime, ECalyxWeapon::Maul, SwapAt));

		FCalyxCombatStepEvents SwapEv;
		SwapSim.RequestSwap(MakePairCtx(SwapAt, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow), SwapEv);
		TestEqual(TEXT("Swapped Maul -> Bow"), SwapEv.NewWeapon, ECalyxWeapon::Bow);
		TestFalse(TEXT("Overdrive cleared on swap to Bow"), CalyxCombatQuery::IsOverdriveActive(SwapSim.OverdriveEndTime, ECalyxWeapon::Bow, SwapAt));
		TestFalse(TEXT("Overdrive stays cleared even if queried as Maul"), CalyxCombatQuery::IsOverdriveActive(SwapSim.OverdriveEndTime, ECalyxWeapon::Maul, SwapAt));
		if (OdMove.CooldownSec > 0.0f)
		{
			TestTrue(TEXT("Overdrive cooldown preserved after swap (no bypass)"),
				CalyxCombatQuery::CooldownLeft(SwapSim.Cooldowns, ECalAction::Overdrive, SwapAt + 0.5) > 0.0f);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatAllRolesCooldownsMasteryAndBufferingTest,
	"Calyx.Combat.AllRolesCooldownsMasteryAndBuffering",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatAllRolesCooldownsMasteryAndBufferingTest::RunTest(const FString& Parameters)
{
	// 1. Verify Breaker Leap (Maul Skill 2) grounded root-motion burst and airborne suppression
	{
		FCalyxCombatSim Sim;
		Sim.Reset(10.0);
		const FVector AimDir(0.0f, 1.0f, 0.0f);
		FCalyxCombatStepEvents LeapEv;
		Sim.SkillPressed(2, MakePairCtx(10.0, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow, true, false, false, true, AimDir), LeapEv);
		const float ExpectedLeapDist = (CalyxWeapons::Maul().Leap.MaxDistanceCm > 0.0f)
			? CalyxWeapons::Maul().Leap.MaxDistanceCm
			: CalyxCombatConstants::LeapMaxDistanceCm;
		const float ExpectedLeapSpeed = (CalyxWeapons::Maul().Leap.SpeedCmPerSec > 0.0f)
			? CalyxWeapons::Maul().Leap.SpeedCmPerSec
			: CalyxCombatConstants::LeapSpeedCmPerSec;
		TestEqual(TEXT("Leap pose emitted"), LeapEv.PoseAction, ECalAction::Leap);
		TestTrue(TEXT("Grounded Leap triggers forward movement burst"), LeapEv.bStartLunge);
		TestEqual(TEXT("Leap uses Maul.Leap.MaxDistanceCm"), LeapEv.LungeMaxDistanceCm, ExpectedLeapDist, 1e-3f);
		TestEqual(TEXT("Leap uses Maul.Leap.SpeedCmPerSec"), LeapEv.LungeSpeedCmPerSec, ExpectedLeapSpeed, 1e-3f);

		const FCalMove& LeapMove = CalyxWeapons::Get(ECalAction::Leap);
		TestTrue(TEXT("Landing after full travel"), LeapMove.WindupSec >= ExpectedLeapDist / ExpectedLeapSpeed);
		Sim.Reset(15.0);
		Sim.OverdriveEndTime = 20.0;
		FCalyxCombatStepEvents FastLeap;
		Sim.SkillPressed(2, MakePairCtx(15.0, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow, true, false, false, true, AimDir), FastLeap);
		const float FastImpact = LeapMove.WindupSec * Sim.ActionState.Duration / LeapMove.DurationSec;
		TestTrue(TEXT("Overdrive speeds up travel"), FastLeap.LungeSpeedCmPerSec > ExpectedLeapSpeed);
		TestTrue(TEXT("Overdrive landing after full travel"), FastImpact * FastLeap.LungeSpeedCmPerSec >= ExpectedLeapDist);
		Sim.Reset(20.0);
		FCalyxCombatStepEvents AirLeapEv;
		Sim.SkillPressed(2, MakePairCtx(20.0, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Bow, true, false, false, false, AimDir), AirLeapEv);
		TestEqual(TEXT("Airborne Leap still starts"), AirLeapEv.PoseAction, ECalAction::Leap);
		TestFalse(TEXT("Airborne Leap emits no movement burst"), AirLeapEv.bStartLunge);
	}

	// 2. Exercise all 18 new actions across Maul, Pulse, and Mender + verify independent enum-based cooldowns
	{
		FCalyxCombatSim Sim;
		double Now = 50.0;
		Sim.Reset(Now);

		auto VerifySingleAction = [&](ECalyxWeapon Weapon, ECalyxWeapon Alt, int32 SkillSlot, ECalAction Expected)
		{
			const FCalMove& Move = CalyxWeapons::Get(Expected);
			FCalyxCombatStepEvents StartEv;
			if (SkillSlot >= 0)
			{
				Sim.SkillPressed(SkillSlot, MakePairCtx(Now, Weapon, Weapon, Alt), StartEv);
			}
			else
			{
				Sim.PrimaryPressed(MakePairCtx(Now, Weapon, Weapon, Alt), StartEv);
				Sim.PrimaryReleased(MakePairCtx(Now + 0.01, Weapon, Weapon, Alt), StartEv);
			}
			TestEqual(FString::Printf(TEXT("Pose emitted for %s"), Move.Name), StartEv.PoseAction, Expected);

			int32 Hits = StartEv.ResolvedMoves.Num();
			const double EndAt = Now + static_cast<double>(Sim.ActionState.Duration) + 0.05;
			FCalyxCombatStepEvents EndEv;
			Sim.Tick(MakePairCtx(EndAt, Weapon, Weapon, Alt), EndEv);
			Hits += EndEv.ResolvedMoves.Num();
			TestTrue(FString::Printf(TEXT("At least one ServerResolveMove for %s"), Move.Name), Hits >= 1);

			if (Move.CooldownSec > 0.0f)
			{
				TestEqual(FString::Printf(TEXT("Cooldown set for %s"), Move.Name),
					CalyxCombatQuery::CooldownLeft(Sim.Cooldowns, Expected, Now), Move.CooldownSec, 1e-4f);
			}
			Now = EndAt + 1.0; // past the shared second
		};

		// Maul: MaulSwing + Cleave, Whirlwind, Leap, Overdrive
		VerifySingleAction(ECalyxWeapon::Maul, ECalyxWeapon::Pulse, -1, ECalAction::MaulSwing);
		VerifySingleAction(ECalyxWeapon::Maul, ECalyxWeapon::Pulse, 0, ECalAction::Cleave);
		VerifySingleAction(ECalyxWeapon::Maul, ECalyxWeapon::Pulse, 1, ECalAction::Whirlwind);
		VerifySingleAction(ECalyxWeapon::Maul, ECalyxWeapon::Pulse, 2, ECalAction::Leap);
		VerifySingleAction(ECalyxWeapon::Maul, ECalyxWeapon::Pulse, 3, ECalAction::Overdrive);

		// Pulse: PulseBolt + Blaze, Tether, Nova, Beam
		VerifySingleAction(ECalyxWeapon::Pulse, ECalyxWeapon::Mender, -1, ECalAction::PulseBolt);
		VerifySingleAction(ECalyxWeapon::Pulse, ECalyxWeapon::Mender, 0, ECalAction::Blaze);
		VerifySingleAction(ECalyxWeapon::Pulse, ECalyxWeapon::Mender, 1, ECalAction::Tether);
		VerifySingleAction(ECalyxWeapon::Pulse, ECalyxWeapon::Mender, 2, ECalAction::Nova);
		VerifySingleAction(ECalyxWeapon::Pulse, ECalyxWeapon::Mender, 3, ECalAction::Beam);

		// Mender: MenderBolt + Circle, Purge, Mark, Beacon
		VerifySingleAction(ECalyxWeapon::Mender, ECalyxWeapon::Maul, -1, ECalAction::MenderBolt);
		VerifySingleAction(ECalyxWeapon::Mender, ECalyxWeapon::Maul, 0, ECalAction::Circle);
		VerifySingleAction(ECalyxWeapon::Mender, ECalyxWeapon::Maul, 1, ECalAction::Purge);
		VerifySingleAction(ECalyxWeapon::Mender, ECalyxWeapon::Maul, 2, ECalAction::Mark);
		VerifySingleAction(ECalyxWeapon::Mender, ECalyxWeapon::Maul, 3, ECalAction::Beacon);
	}

	// 3. Per-weapon mastery masks across Maul, Pulse, and Mender + cooldown haste buffering
	{
		FCalyxCombatSim Sim;
		Sim.Reset(200.0);

		FCalyxCombatContext Ctx = MakePairCtx(200.0, ECalyxWeapon::Mender, ECalyxWeapon::Mender, ECalyxWeapon::Pulse);
		Ctx.SetSkillMask(ECalyxWeapon::Mender, 0x05); // Circle (0) + Mark (2) unlocked; Purge (1) + Beacon (3) locked
		Ctx.SetSkillMask(ECalyxWeapon::Pulse, 0x01);  // Blaze (0) unlocked; Tether/Nova/Beam locked
		Ctx.CooldownScale = 0.80f;

		FCalyxCombatStepEvents LockedEv;
		Sim.SkillPressed(1, Ctx, LockedEv); // Purge locked
		TestEqual(TEXT("Locked Mender Purge rejected"), LockedEv.PoseAction, ECalAction::None);
		TestFalse(TEXT("Locked Mender Purge not buffered"), Sim.Buffered.IsSet());

		FCalyxCombatStepEvents CastEv;
		Sim.SkillPressed(0, Ctx, CastEv); // Circle unlocked
		TestEqual(TEXT("Unlocked Mender Circle allowed"), CastEv.PoseAction, ECalAction::Circle);

		const FCalMove& CircleMove = CalyxWeapons::Get(ECalAction::Circle);
		if (CircleMove.CooldownSec > 0.0f)
		{
			const float ScaledCd = CircleMove.CooldownSec * 0.80f;
			TestEqual(TEXT("Mender Circle CD scaled by 0.80x"),
				CalyxCombatQuery::CooldownLeft(Sim.Cooldowns, ECalAction::Circle, 200.0, 0.80f), ScaledCd, 1e-4f);

			// Swap Mender -> Pulse -> swap back to Mender: Circle cooldown cannot be bypassed!
			const double AfterCast = 200.0 + static_cast<double>(Sim.ActionState.Duration) + 0.05;
			FCalyxCombatStepEvents SwapEv;
			Ctx.Now = AfterCast;
			Sim.RequestSwap(Ctx, SwapEv);
			TestEqual(TEXT("Swapped Mender -> Pulse"), SwapEv.NewWeapon, ECalyxWeapon::Pulse);
			TestTrue(TEXT("Mender Circle CD preserved while holding Pulse"),
				CalyxCombatQuery::CooldownLeft(Sim.Cooldowns, ECalAction::Circle, AfterCast + 0.5, 0.80f) > 0.0f);

			// Press Circle just before its scaled cooldown is over
			const double ReadyAt = 200.0 + static_cast<double>(ScaledCd);
			if (ReadyAt > AfterCast + 1.2)
			{
				FCalyxCombatContext ReturnCtx = Ctx;
				ReturnCtx.Weapon = ECalyxWeapon::Mender;
				ReturnCtx.Now = ReadyAt - 0.10;
				FCalyxCombatStepEvents BufEv;
				Sim.SkillPressed(0, ReturnCtx, BufEv);
				TestTrue(TEXT("Hasted Mender Circle kept"), Sim.Buffered.Kind == ECalyxBufferedKind::Skill);

				ReturnCtx.Now = ReadyAt;
				FCalyxCombatStepEvents FireEv;
				Sim.Tick(ReturnCtx, FireEv);
				TestEqual(TEXT("Buffered hasted Mender Circle cast at expiry"), FireEv.PoseAction, ECalAction::Circle);
			}
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxDelayedWeaponCreditTest,
	"Calyx.Combat.DelayedWeaponCredit",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxDelayedWeaponCreditTest::RunTest(const FString&)
{
	using namespace CalyxCombatStats;
	FCalyxHuntCredit Life;
	const FString Id(TEXT("archer"));
	const auto Bow = ECalyxWeapon::Bow;
	const auto Spear = ECalyxWeapon::Spear;
	const auto None = ECalAction::None;
	Life.Participate(Id, CreditWeapon(Bow, ECalAction::Fire, ECalAction::Fire));
	// Q to spear, then the final burn tick kills the machine without re-applying Fire.
	Life.Participate(Id, CreditWeapon(Spear, None, ECalAction::Fire));
	TestTrue(TEXT("Burn kill awards Bow at claim"), Life.EarnedWith(Id).Get(Spear) == Bow);
	TestTrue(TEXT("One claim"), Life.Claim(Id));
	TestFalse(TEXT("Duplicate claim"), Life.Claim(Id));
	TestTrue(TEXT("Delayed Tear impact before blast"), CreditWeapon(Spear, None, ECalAction::Tear) == Bow);
	TestTrue(TEXT("Ordinary actions still use their own weapon"), CreditWeapon(Bow, ECalAction::Thrust1, None) == Spear);
	TestTrue(TEXT("Legacy generic damage falls back to equipped weapon"), CreditWeapon(Spear, None, None) == Spear);
	TestEqual(TEXT("Leap tears a 40-point part hit for 70"), ScalePartDamage(40, CalyxWeapons::Maul().Leap.PartTearMultiplier, 1.f), 70);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxReleaseViewTest,
	"Calyx.Combat.Bow.ReleaseView",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxReleaseViewTest::RunTest(const FString& Parameters)
{
	using namespace CalyxBowView;
	// Moving Sower, a nearly vertical seam crossing, and replicated pitch wrapped to 0..360.
	for (const FRotator View : {FRotator(-9.90, -13.36, 0), FRotator(20., 179.999, 0.), FRotator(349.22, 345.40, 0.)})
	{
		const FRotator Shot = Unpack(Pack(View));
		TestTrue(TEXT("65 m sightline drifts by less than one centimetre"),
			FVector::Dist(Shot.Vector() * 6500., View.Vector() * 6500.) < 1.);
	}
	TestTrue(TEXT("Below the view range"), Unpack(Pack(FRotator(-88., -13., 30.))).Pitch == MinPitch);
	TestTrue(TEXT("Above the view range"), Unpack(Pack(FRotator(85., 170., -23.))).Pitch == MaxPitch);
	TestTrue(TEXT("Roll never accompanies a shot"), Unpack(Pack(FRotator(10., -20., 120.))).Roll == 0.);
	TestTrue(TEXT("All bits high give a finite, bounded direction"), !Unpack(0xffffffffu).ContainsNaN());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
