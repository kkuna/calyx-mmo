#include "CalyxCombatComponent.h"
#include "CalyxCombatStats.h"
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
	const FVector& AimDir2D = FVector::ForwardVector)
{
	FCalyxCombatContext Ctx;
	Ctx.Now = Now;
	Ctx.Weapon = Weapon;
	Ctx.bCanAct = bCanAct;
	Ctx.bDodging = bDodging;
	Ctx.bSprintingMoving = bSprintingMoving;
	Ctx.bGrounded = bGrounded;
	Ctx.OwnerLocation = Location;
	Ctx.AimDirection2D = AimDir2D;
	return Ctx;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatSpearComboAndBufferTest,
	"Calyx.Combat.SpearComboAndBuffer",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatSpearComboAndBufferTest::RunTest(const FString& Parameters)
{
	FCalyxCombatSim Sim;
	Sim.Reset(10.0);

	// 1. Start Thrust1 at t = 10.0
	{
		FCalyxCombatStepEvents Ev;
		Sim.PrimaryPressed(MakeCtx(10.0, ECalyxWeapon::Spear), Ev);
		TestEqual(TEXT("Thrust1 pose emitted"), Ev.PoseAction, ECalAction::Thrust1);
		TestEqual(TEXT("No immediate resolve during windup"), Ev.ResolvedMoves.Num(), 0);
		TestEqual(TEXT("Active action is Thrust1"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 10.0), ECalAction::Thrust1);
		TestEqual(TEXT("Combo advanced to step 1"), static_cast<int32>(Sim.ComboStepIndex), 1);
	}

	// 2. Too-early press at t = 10.05 (expires at 10.23 < ChainSec 10.30) must NOT chain
	{
		FCalyxCombatStepEvents Ev;
		Sim.PrimaryPressed(MakeCtx(10.05, ECalyxWeapon::Spear), Ev);
		TestEqual(TEXT("Still Thrust1 before windup"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 10.05), ECalAction::Thrust1);
	}

	// 3. Impact resolves exactly once at WindupSec (0.10s -> t = 10.10)
	{
		FCalyxCombatStepEvents Ev;
		Sim.Tick(MakeCtx(10.10, ECalyxWeapon::Spear), Ev);
		TestEqual(TEXT("Thrust1 resolves at 0.10s"), Ev.ResolvedMoves.Num(), 1);
		if (Ev.ResolvedMoves.Num() == 1)
		{
			TestEqual(TEXT("Resolved Thrust1"), Ev.ResolvedMoves[0].Action, ECalAction::Thrust1);
			TestEqual(TEXT("DrawAlpha is 0 for melee"), Ev.ResolvedMoves[0].DrawAlpha, 0.0f, 1e-5f);
			TestFalse(TEXT("Thrust1 not empowered"), Ev.ResolvedMoves[0].bEmpowered);
		}
	}

	// Subsequent tick must not double-resolve Thrust1; stale 10.05 buffer expires by 10.25
	{
		FCalyxCombatStepEvents Ev;
		Sim.Tick(MakeCtx(10.25, ECalyxWeapon::Spear), Ev);
		TestEqual(TEXT("No double resolve"), Ev.ResolvedMoves.Num(), 0);
	}
	{
		FCalyxCombatStepEvents Ev;
		Sim.Tick(MakeCtx(10.30, ECalyxWeapon::Spear), Ev);
		TestEqual(TEXT("Expired buffer did not chain at 10.30"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 10.30), ECalAction::Thrust1);
	}

	// 4. Restart and test valid 180ms buffer chaining Thrust1 -> Thrust2 -> Thrust3
	Sim.Reset(20.0);
	{
		FCalyxCombatStepEvents Ev;
		Sim.PrimaryPressed(MakeCtx(20.0), Ev);
		TestEqual(TEXT("Start Thrust1"), Ev.PoseAction, ECalAction::Thrust1);
	}
	{
		FCalyxCombatStepEvents Ev;
		Sim.Tick(MakeCtx(20.10), Ev);
		TestEqual(TEXT("Thrust1 impact"), Ev.ResolvedMoves.Num(), 1);
	}
	// Press at t = 20.20 (within 180ms of ChainSec at 20.30)
	{
		FCalyxCombatStepEvents Ev;
		Sim.PrimaryPressed(MakeCtx(20.20), Ev);
		TestEqual(TEXT("Buffered, still Thrust1 at 20.20"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 20.20), ECalAction::Thrust1);
	}
	// At t = 20.30 (ChainSec), buffer consumes into Thrust2 before Thrust1's 0.35s duration
	{
		FCalyxCombatStepEvents Ev;
		Sim.Tick(MakeCtx(20.30), Ev);
		TestEqual(TEXT("Chained into Thrust2 at 0.30s"), Ev.PoseAction, ECalAction::Thrust2);
		TestEqual(TEXT("Active action is Thrust2"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 20.30), ECalAction::Thrust2);
		TestEqual(TEXT("Combo step is 2"), static_cast<int32>(Sim.ComboStepIndex), 2);
	}
	// Thrust2 resolves at 20.40, chain into Thrust3 at 20.60
	{
		FCalyxCombatStepEvents Ev;
		Sim.Tick(MakeCtx(20.40), Ev);
		TestEqual(TEXT("Thrust2 impact"), Ev.ResolvedMoves.Num(), 1);
		TestEqual(TEXT("Resolved Thrust2"), Ev.ResolvedMoves[0].Action, ECalAction::Thrust2);
	}
	{
		FCalyxCombatStepEvents Ev;
		Sim.PrimaryPressed(MakeCtx(20.60), Ev);
		TestEqual(TEXT("Chained into Thrust3 at 20.60"), Ev.PoseAction, ECalAction::Thrust3);
	}
	// Thrust3 cannot chain early at 20.90 (Duration = ChainSec = 0.50s -> 21.10); resolves at 20.75
	{
		FCalyxCombatStepEvents Ev;
		Sim.Tick(MakeCtx(20.75), Ev);
		TestEqual(TEXT("Thrust3 impact at +0.15s"), Ev.ResolvedMoves.Num(), 1);
		TestEqual(TEXT("Resolved Thrust3"), Ev.ResolvedMoves[0].Action, ECalAction::Thrust3);
	}
	{
		FCalyxCombatStepEvents Ev;
		Sim.PrimaryPressed(MakeCtx(20.95), Ev); // within 180ms of 21.10
		TestEqual(TEXT("Thrust3 still active at 20.95"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 20.95), ECalAction::Thrust3);
	}
	{
		FCalyxCombatStepEvents Ev;
		Sim.Tick(MakeCtx(21.10), Ev);
		TestEqual(TEXT("Thrust3 finished and wrapped to Thrust1"), Ev.PoseAction, ECalAction::Thrust1);
	}

	// 5. Combo reset after Duration (0.35) + ComboResetSec (0.75) = 1.10s
	Sim.Reset(30.0);
	{
		FCalyxCombatStepEvents Ev;
		Sim.PrimaryPressed(MakeCtx(30.0), Ev);
		Sim.Tick(MakeCtx(30.10), Ev);
		Sim.Tick(MakeCtx(30.35), Ev);
		TestEqual(TEXT("Combo step kept at 1 while inside reset window"), static_cast<int32>(Sim.ComboStepIndex), 1);

		FCalyxCombatStepEvents ExpireEv;
		Sim.Tick(MakeCtx(31.11), ExpireEv);
		TestEqual(TEXT("Combo step reset to 0 after ComboResetSec"), static_cast<int32>(Sim.ComboStepIndex), 0);
	}

	// 6. Server frame hitch jumping past both windup and duration still resolves impact once
	Sim.Reset(40.0);
	{
		FCalyxCombatStepEvents StartEv;
		Sim.PrimaryPressed(MakeCtx(40.0), StartEv);
		FCalyxCombatStepEvents HitchEv;
		Sim.Tick(MakeCtx(40.60), HitchEv);
		TestEqual(TEXT("Hitch still resolved Thrust1 once"), HitchEv.ResolvedMoves.Num(), 1);
		TestEqual(TEXT("Action ended cleanly after hitch"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 40.60), ECalAction::None);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxCombatBowDrawReleaseAndBufferTest,
	"Calyx.Combat.BowDrawReleaseAndBuffer",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCombatBowDrawReleaseAndBufferTest::RunTest(const FString& Parameters)
{
	FCalyxCombatSim Sim;
	Sim.Reset(10.0);

	// 1. Measured draw & release
	{
		FCalyxCombatStepEvents Ev;
		Sim.PrimaryPressed(MakeCtx(10.0, ECalyxWeapon::Bow), Ev);
		TestEqual(TEXT("Drawing does not trigger CombatPose yet"), Ev.PoseAction, ECalAction::None);
		TestEqual(TEXT("Drawing does not resolve yet"), Ev.ResolvedMoves.Num(), 0);
		TestTrue(TEXT("IsDrawing true"), CalyxCombatQuery::IsDrawing(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Bow, 10.0));
		TestEqual(TEXT("Draw01 at start is 0"), CalyxCombatQuery::Draw01(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Bow, 10.0), 0.0f, 1e-4f);
	}

	// Duplicate PrimaryPressed while drawing is ignored (no phantom buffer)
	{
		FCalyxCombatStepEvents Ev;
		Sim.PrimaryPressed(MakeCtx(10.10, ECalyxWeapon::Bow), Ev);
		TestFalse(TEXT("No buffered input created while already drawing"), Sim.Buffered.IsSet());
	}

	// Half draw at +0.325s (FullDrawSec = 0.65s)
	TestEqual(TEXT("Draw01 at half draw"), CalyxCombatQuery::Draw01(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Bow, 10.325), 0.5f, 1e-3f);
	// Clamped full draw past +0.65s
	TestEqual(TEXT("Draw01 clamped at 1.0"), CalyxCombatQuery::Draw01(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Bow, 11.20), 1.0f, 1e-4f);

	// Release at half draw (10.325s)
	{
		FCalyxCombatStepEvents Ev;
		Sim.PrimaryReleased(MakeCtx(10.325, ECalyxWeapon::Bow), Ev);
		TestFalse(TEXT("No longer drawing after release"), CalyxCombatQuery::IsDrawing(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Bow, 10.325));
		TestEqual(TEXT("Arrow pose emitted on release"), Ev.PoseAction, ECalAction::Arrow);
		TestEqual(TEXT("Arrow resolved once on release"), Ev.ResolvedMoves.Num(), 1);
		if (Ev.ResolvedMoves.Num() == 1)
		{
			TestEqual(TEXT("Resolved Arrow"), Ev.ResolvedMoves[0].Action, ECalAction::Arrow);
			TestEqual(TEXT("Measured DrawAlpha is 0.5"), Ev.ResolvedMoves[0].DrawAlpha, 0.5f, 1e-3f);
		}
	}

	// 2. Buffered quick-release during Arrow loose (ends at 10.325 + 0.25 = 10.575)
	{
		FCalyxCombatStepEvents PressEv;
		Sim.PrimaryPressed(MakeCtx(10.45, ECalyxWeapon::Bow), PressEv);
		TestTrue(TEXT("Primary buffered during Arrow loose"), Sim.Buffered.Kind == ECalyxBufferedKind::Primary);

		FCalyxCombatStepEvents RelEv;
		Sim.PrimaryReleased(MakeCtx(10.48, ECalyxWeapon::Bow), RelEv);
		TestTrue(TEXT("Buffered press flagged quickRelease"), Sim.Buffered.bQuickRelease);
		TestEqual(TEXT("Does not fire before loose finishes"), RelEv.ResolvedMoves.Num(), 0);

		FCalyxCombatStepEvents ConsumeEv;
		Sim.Tick(MakeCtx(10.575, ECalyxWeapon::Bow), ConsumeEv);
		TestEqual(TEXT("Buffered quick-release fires Arrow at loose end"), ConsumeEv.PoseAction, ECalAction::Arrow);
		TestEqual(TEXT("Buffered quick-release resolves once"), ConsumeEv.ResolvedMoves.Num(), 1);
		if (ConsumeEv.ResolvedMoves.Num() == 1)
		{
			TestEqual(TEXT("Tap arrow uses MinTapDraw"), ConsumeEv.ResolvedMoves[0].DrawAlpha, CalyxWeapons::Draw().MinTapDraw, 1e-4f);
		}
	}

	// 3. CancelInput aborts draw cleanly without firing an arrow
	{
		FCalyxCombatStepEvents Ev;
		Sim.PrimaryPressed(MakeCtx(12.0, ECalyxWeapon::Bow), Ev);
		TestTrue(TEXT("Drawing started"), CalyxCombatQuery::IsDrawing(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Bow, 12.0));

		FCalyxCombatStepEvents CancelEv;
		Sim.CancelInput(MakeCtx(12.2, ECalyxWeapon::Bow), CancelEv);
		TestFalse(TEXT("CancelInput stopped draw"), CalyxCombatQuery::IsDrawing(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Bow, 12.2));

		FCalyxCombatStepEvents RelEv;
		Sim.PrimaryReleased(MakeCtx(12.25, ECalyxWeapon::Bow), RelEv);
		TestEqual(TEXT("Release after cancel fires no arrow"), RelEv.ResolvedMoves.Num(), 0);
	}

	// 4. Bow skill interrupts draw and fires immediately while preserving zoom aim
	{
		FCalyxCombatStepEvents Ev;
		Sim.Guard(true, MakeCtx(15.0, ECalyxWeapon::Bow), Ev);
		TestTrue(TEXT("Bow zoom aiming active"), CalyxCombatQuery::IsZoomAiming(Sim.StanceState, Sim.SwapState, ECalyxWeapon::Bow, 15.0));

		Sim.PrimaryPressed(MakeCtx(15.05, ECalyxWeapon::Bow), Ev);
		TestTrue(TEXT("Drawing while zoomed"), CalyxCombatQuery::IsDrawing(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Bow, 15.05));

		FCalyxCombatStepEvents SkillEv;
		Sim.SkillPressed(0, MakeCtx(15.20, ECalyxWeapon::Bow), SkillEv); // Fire Arrow
		TestFalse(TEXT("Skill cancelled draw"), CalyxCombatQuery::IsDrawing(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Bow, 15.20));
		TestTrue(TEXT("Zoom aiming preserved during bow skill"), CalyxCombatQuery::IsZoomAiming(Sim.StanceState, Sim.SwapState, ECalyxWeapon::Bow, 15.20));
		TestEqual(TEXT("Fire Arrow pose emitted"), SkillEv.PoseAction, ECalAction::Fire);
		TestEqual(TEXT("Fire Arrow resolves immediately"), SkillEv.ResolvedMoves.Num(), 1);
		TestEqual(TEXT("Fire Arrow cooldown set to 6.0s"), CalyxCombatQuery::CooldownLeft(Sim.Cooldowns, ECalAction::Fire, 15.20), 6.0f, 1e-4f);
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

	// 6. Guard buffer overrides earlier buffered Primary during Thrust1
	{
		Sim.Reset(50.0);
		FCalyxCombatStepEvents Ev;
		Sim.PrimaryPressed(MakeCtx(50.0), Ev);
		Sim.Tick(MakeCtx(50.10), Ev);
		Sim.PrimaryPressed(MakeCtx(50.20), Ev); // buffers Primary
		Sim.Guard(true, MakeCtx(50.25), Ev);    // overrides buffer with Guard

		FCalyxCombatStepEvents ChainEv;
		Sim.Tick(MakeCtx(50.30), ChainEv); // ChainSec: must NOT fire Thrust2
		TestEqual(TEXT("Guard buffer prevented Thrust2 chain"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 50.30), ECalAction::Thrust1);

		FCalyxCombatStepEvents EndEv;
		Sim.Tick(MakeCtx(50.35), EndEv); // Thrust1 ends -> Guard raises
		TestTrue(TEXT("Guard raised immediately at Thrust1 end"), CalyxCombatQuery::IsGuarding(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Spear, 50.35));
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

	// Buffer Bow Skill 0 (Fire) within 180ms of swap end (swap ends at 11.00)
	{
		FCalyxCombatStepEvents Ev;
		Sim.SkillPressed(0, MakeCtx(10.90, ECalyxWeapon::Bow), Ev);
		TestEqual(TEXT("Skill did not fire mid-swap"), Ev.PoseAction, ECalAction::None);

		FCalyxCombatStepEvents FinishEv;
		Sim.Tick(MakeCtx(11.00, ECalyxWeapon::Bow), FinishEv);
		TestFalse(TEXT("Swap completed at 11.00"), CalyxCombatQuery::IsSwapping(Sim.SwapState, 11.00));
		TestEqual(TEXT("Buffered Fire Arrow fired at swap end"), FinishEv.PoseAction, ECalAction::Fire);
		TestTrue(TEXT("Held RMB resumed Bow zoom aim after swap"), CalyxCombatQuery::IsZoomAiming(Sim.StanceState, Sim.SwapState, ECalyxWeapon::Bow, 11.00));
		TestEqual(TEXT("Spear Lunge CD still ticking (4.5s left)"), CalyxCombatQuery::CooldownLeft(Sim.Cooldowns, ECalAction::Lunge, 11.00), 4.5f, 1e-4f);
		TestEqual(TEXT("Bow Fire CD started (6.0s left)"), CalyxCombatQuery::CooldownLeft(Sim.Cooldowns, ECalAction::Fire, 11.00), 6.0f, 1e-4f);
	}

	// 2. Skill cooldown buffering: >180ms left must NOT buffer; <=180ms left MUST buffer & fire
	{
		FCalyxCombatStepEvents IdleEv;
		Sim.Tick(MakeCtx(11.30, ECalyxWeapon::Bow), IdleEv);

		// At t = 15.00, Fire has 2.0s left (> 0.18s) -> not buffered
		FCalyxCombatStepEvents TooEarlyEv;
		Sim.SkillPressed(0, MakeCtx(15.00, ECalyxWeapon::Bow), TooEarlyEv);
		TestFalse(TEXT("Skill with 2.0s CD left not buffered"), Sim.Buffered.IsSet());

		// At t = 16.90, Fire has 0.10s left (<= 0.18s) -> buffered and fires at 17.00
		FCalyxCombatStepEvents NearCdEv;
		Sim.SkillPressed(0, MakeCtx(16.90, ECalyxWeapon::Bow), NearCdEv);
		TestTrue(TEXT("Skill with 0.10s CD left buffered"), Sim.Buffered.Kind == ECalyxBufferedKind::Skill);

		FCalyxCombatStepEvents ReadyEv;
		Sim.Tick(MakeCtx(17.00, ECalyxWeapon::Bow), ReadyEv);
		TestEqual(TEXT("Buffered skill fired when CD hit 0"), ReadyEv.PoseAction, ECalAction::Fire);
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

	// 3. Recovery cancel rules: windup/active locked, recovery cancellable, draw/guard cancellable, swap preserved
	{
		Sim.Reset(10.0);
		FCalyxCombatStepEvents Ev;
		Sim.PrimaryPressed(MakeCtx(10.0, ECalyxWeapon::Spear), Ev); // Thrust1: Windup 0.10, RecoveryStart 0.15, Dur 0.35

		TestFalse(TEXT("Cannot dodge-cancel Thrust1 windup (0.05s)"), Sim.CanDodge(MakeCtx(10.05)));
		Sim.Tick(MakeCtx(10.10), Ev); // Impact fires
		TestFalse(TEXT("Cannot dodge-cancel active frames (0.12s < 0.15s)"), Sim.CanDodge(MakeCtx(10.12)));
		TestTrue(TEXT("Can dodge-cancel Thrust1 recovery (0.15s)"), Sim.CanDodge(MakeCtx(10.15)));

		FCalyxCombatStepEvents DodgeEv;
		Sim.OnDodge(MakeCtx(10.16), DodgeEv);
		TestEqual(TEXT("Dodge cancelled Thrust1 recovery to None"), CalyxCombatQuery::ActiveAction(Sim.ActionState, 10.16), ECalAction::None);
		TestEqual(TEXT("Dodge spent 25 stamina (100 -> 75)"), CalyxCombatQuery::EvalStamina(Sim.StaminaState, 10.16), 75.0f, 1e-3f);
		TestEqual(TEXT("Combo step preserved across recovery cancel"), static_cast<int32>(Sim.ComboStepIndex), 1);

		// Bow draw cancelled by dodge
		Sim.PrimaryPressed(MakeCtx(12.0, ECalyxWeapon::Bow), Ev);
		TestTrue(TEXT("Can dodge out of Bow draw"), Sim.CanDodge(MakeCtx(12.10, ECalyxWeapon::Bow)));
		Sim.OnDodge(MakeCtx(12.10, ECalyxWeapon::Bow), DodgeEv);
		TestFalse(TEXT("Dodge cancelled Bow draw"), CalyxCombatQuery::IsDrawing(Sim.StanceState, Sim.ActionState, Sim.SwapState, ECalyxWeapon::Bow, 12.10));

		// Swap survives dodge roll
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
	TestEqual(TEXT("Remote draw at +0.325s = 0.5"), CalyxCombatQuery::Draw01(StanceRep, IdleAction, NoSwap, ECalyxWeapon::Bow, 60.325), 0.5f, 1e-3f);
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

		// Buffer Skill 0 at 40.40 while facing +X
		FCalyxCombatStepEvents BufEv;
		Sim.SkillPressed(0, MakeCtx(40.40, ECalyxWeapon::Spear, true, false, false, FVector::ZeroVector, true, FVector(1.f, 0.f, 0.f)), BufEv);
		TestFalse(TEXT("Buffered Lunge does not move during swap"), BufEv.bStartLunge);

		// Turn camera to +Y by the time swap finishes at 40.50
		FCalyxCombatStepEvents FireEv;
		Sim.Tick(MakeCtx(40.50, ECalyxWeapon::Spear, true, false, false, FVector::ZeroVector, true, FVector(0.f, 1.f, 0.f)), FireEv);
		TestEqual(TEXT("Buffered Lunge starts at swap end"), FireEv.PoseAction, ECalAction::Lunge);
		TestTrue(TEXT("Buffered Lunge triggers movement when move begins"), FireEv.bStartLunge);
		TestTrue(TEXT("Buffered Lunge uses current +Y aim yaw"), FireEv.LungeDirection.Equals(FVector(0.f, 1.f, 0.f), 1e-4f));

		// Defeat mid-lunge requests root-motion cancel
		FCalyxCombatStepEvents CancelEv;
		Sim.Tick(MakeCtx(40.55, ECalyxWeapon::Spear, false), CancelEv);
		TestTrue(TEXT("Defeat during Lunge cancels root motion"), CancelEv.bCancelLungeMotion);
	}

	// 5. Buffered Lunge consumed in mid-air emits no airborne impulse
	{
		FCalyxCombatSim Sim;
		Sim.Reset(50.0);
		FCalyxCombatStepEvents SwapEv;
		Sim.RequestSwap(MakeCtx(50.0, ECalyxWeapon::Bow), SwapEv);
		FCalyxCombatStepEvents BufEv;
		Sim.SkillPressed(0, MakeCtx(50.40, ECalyxWeapon::Spear, true, false, false, FVector::ZeroVector, true), BufEv);

		FCalyxCombatStepEvents AirFireEv;
		Sim.Tick(MakeCtx(50.50, ECalyxWeapon::Spear, true, false, false, FVector::ZeroVector, false), AirFireEv);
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
	const FCalGearStats NullStats = CalyxCombatStats::StatsFor(nullptr, false);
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

	// 3. Light armor CooldownScale shortens cooldowns and cooperates with 180ms buffering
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

		// At t = 15.00 (0.10s left <= 0.18s buffer), pressing Fire buffers and fires at 15.10
		HasteCtx.Now = 15.00;
		FCalyxCombatStepEvents BufEv;
		Sim.SkillPressed(0, HasteCtx, BufEv);
		TestTrue(TEXT("Hasted Fire buffered within 180ms of 5.1s expiry"), Sim.Buffered.Kind == ECalyxBufferedKind::Skill);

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
		Ctx.SpearSkillMask = 0x07;
		Ctx.BowSkillMask = 0x01;

		FCalyxCombatStepEvents LockedEv;
		Sim.SkillPressed(3, Ctx, LockedEv);
		TestEqual(TEXT("Locked Spear slot 3 (Dome) rejected"), LockedEv.PoseAction, ECalAction::None);
		TestFalse(TEXT("Locked skill is not buffered"), Sim.Buffered.IsSet());

		FCalyxCombatStepEvents UnlockedEv;
		Sim.SkillPressed(0, Ctx, UnlockedEv);
		TestEqual(TEXT("Unlocked Spear slot 0 (Lunge) allowed"), UnlockedEv.PoseAction, ECalAction::Lunge);

		// Buffer unlocked Spear slot 2 during Lunge, then swap context to Bow where slot 2 is locked -> must clear, not cast
		Ctx.Now = 10.35;
		FCalyxCombatStepEvents BufEv;
		Sim.SkillPressed(2, Ctx, BufEv);
		TestTrue(TEXT("Unlocked Spear slot 2 buffered during Lunge"), Sim.Buffered.Kind == ECalyxBufferedKind::Skill);

		FCalyxCombatContext BowLockedCtx = MakeCtx(10.45, ECalyxWeapon::Bow);
		BowLockedCtx.SpearSkillMask = 0x07;
		BowLockedCtx.BowSkillMask = 0x01;
		FCalyxCombatStepEvents ConsumeEv;
		Sim.Tick(BowLockedCtx, ConsumeEv);
		TestEqual(TEXT("Buffered slot 2 rejected on Bow where locked"), ConsumeEv.PoseAction, ECalAction::None);
		TestFalse(TEXT("Locked buffered skill cleared"), Sim.Buffered.IsSet());

		// Non-playing profile (bCanAct = false, masks 0) cannot act at all
		FCalyxCombatContext BlockedCtx = MakeCtx(12.0, ECalyxWeapon::Spear, false);
		BlockedCtx.SpearSkillMask = 0;
		BlockedCtx.BowSkillMask = 0;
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

#endif // WITH_DEV_AUTOMATION_TESTS
