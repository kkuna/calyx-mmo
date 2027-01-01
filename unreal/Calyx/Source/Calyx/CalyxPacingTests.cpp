#include "CalyxPacing.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxMachineLevels.h"
#include "CalyxWeaponData.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

// How fast a fight goes: docs/12-combat-pacing.md, as built in unreal/design/pacing.md.

namespace
{
constexpr double PacingFrame = 1.0 / 120;
constexpr EAutomationTestFlags PacingTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

/** One player with one weapon in hand and a server that ticks. */
struct FPacingPlayer
{
	FCalyxCombatSim Sim;
	FCalyxCombatContext Ctx;
	TArray<TPair<double, FCalyxResolveMoveEvent>> Hits;
	TArray<TPair<double, ECalAction>> Starts;

	explicit FPacingPlayer(ECalyxWeapon Weapon, double Now = 100)
	{
		Ctx.Now = Now;
		Ctx.Weapon = Weapon;
		Ctx.PrimaryWeapon = Weapon;
		Ctx.SecondaryWeapon = Weapon == ECalyxWeapon::Bow ? ECalyxWeapon::Spear : ECalyxWeapon::Bow;
		Ctx.bCanAct = true;
		Ctx.bGrounded = true;
		Sim.Reset(Now);
	}
	void Took(const FCalyxCombatStepEvents& Ev)
	{
		if (Ev.PoseAction != ECalAction::None) Starts.Emplace(Ctx.Now, Ev.PoseAction);
		for (const FCalyxResolveMoveEvent& Hit : Ev.ResolvedMoves) Hits.Emplace(Ctx.Now, Hit);
		if (Ev.bCommitSwap) Ctx.Weapon = Ev.NewWeapon;
	}
	void Press() { FCalyxCombatStepEvents Ev; Sim.PrimaryPressed(Ctx, Ev); Took(Ev); }
	void Release() { FCalyxCombatStepEvents Ev; Sim.PrimaryReleased(Ctx, Ev); Took(Ev); }
	void Click() { Press(); Release(); }
	void Skill(int32 Slot) { FCalyxCombatStepEvents Ev; Sim.SkillPressed(Slot, Ctx, Ev); Took(Ev); }
	void Right(bool bHeld) { FCalyxCombatStepEvents Ev; Sim.Guard(bHeld, Ctx, Ev); Took(Ev); }
	void Swap() { FCalyxCombatStepEvents Ev; Sim.RequestSwap(Ctx, Ev); Took(Ev); }
	void Dodge() { FCalyxCombatStepEvents Ev; Sim.OnDodge(Ctx, Ev); Took(Ev); }
	bool Break() { FCalyxCombatStepEvents Ev; const bool bBroken = Sim.BreakHold(Ctx, Ev); Took(Ev); return bBroken; }
	bool Lower() { FCalyxCombatStepEvents Ev; return Sim.LowerBow(Ctx, Ev); }
	void Run(double Seconds)
	{
		for (const double End = Ctx.Now + Seconds; Ctx.Now < End - 1e-9;)
		{
			Ctx.Now = FMath::Min(End, Ctx.Now + PacingFrame);
			FCalyxCombatStepEvents Ev;
			Sim.Tick(Ctx, Ev);
			Took(Ev);
		}
	}
	ECalAction Doing() const { return CalyxCombatQuery::ActiveAction(Sim.ActionState, Ctx.Now); }
	bool Drawing() const { return CalyxCombatQuery::IsDrawing(Sim.StanceState, Sim.ActionState, Sim.SwapState, Ctx.Weapon, Ctx.Now); }
	bool Charging() const { return CalyxCombatQuery::IsSecondaryCharging(Sim.StanceState, Sim.ActionState, Sim.SwapState, Ctx.Weapon, Ctx.Now); }
	float Draw() const { return CalyxCombatQuery::Draw01(Sim.StanceState, Sim.ActionState, Sim.SwapState, Ctx.Weapon, Ctx.Now); }
	ECalMoveClass Feet() const { return CalyxCombatQuery::MoveClass(Sim.StanceState, Sim.ActionState, Sim.SwapState, Ctx.Weapon, Ctx.Now); }
	float Shared() const { return CalyxCombatQuery::SharedCooldownLeft(Sim.Cooldowns, Ctx.Now); }
};

const TCHAR* PacingName(ECalyxWeapon Weapon)
{
	switch (Weapon)
	{
	case ECalyxWeapon::Spear: return TEXT("Spear");
	case ECalyxWeapon::Bow: return TEXT("Bow");
	case ECalyxWeapon::Maul: return TEXT("Maul");
	case ECalyxWeapon::Pulse: return TEXT("Pulse");
	default: return TEXT("Mender");
	}
}
const ECalyxWeapon PacingMelee[] = { ECalyxWeapon::Spear, ECalyxWeapon::Maul, ECalyxWeapon::Pulse, ECalyxWeapon::Mender };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxPacingPaceTest, "Calyx.Pacing.EveryWeaponKeepsItsPace", PacingTestFlags)
bool FCalyxPacingPaceTest::RunTest(const FString&)
{
	struct { ECalyxWeapon Weapon; double Cycle; int32 HitsPerCycle; } Rows[] = {
		{ ECalyxWeapon::Spear, 2.1, 3 }, { ECalyxWeapon::Maul, 1.0, 1 }, { ECalyxWeapon::Pulse, 0.9, 1 }, { ECalyxWeapon::Mender, 0.9, 1 } };
	for (const auto& Row : Rows)
	{
		// Holding the button repeats at the weapon's pace.
		FPacingPlayer Holder(Row.Weapon);
		Holder.Press();
		Holder.Run(Row.Cycle * 10 - 0.01);
		TestEqual(FString::Printf(TEXT("%s held for ten rounds"), PacingName(Row.Weapon)), Holder.Hits.Num(), Row.HitsPerCycle * 10);
		Holder.Release();
		const int32 Before = Holder.Hits.Num();
		Holder.Run(3);
		TestEqual(FString::Printf(TEXT("%s stops when let go"), PacingName(Row.Weapon)), Holder.Hits.Num(), Before);

		// A client that sends forty presses a second gets nothing more.
		FPacingPlayer Spammer(Row.Weapon);
		for (double T = 0; T < Row.Cycle * 10 - 0.02; T += 0.025)
		{
			Spammer.Click();
			Spammer.Run(0.025);
		}
		TestTrue(FString::Printf(TEXT("%s pressed forty times a second: %d hits"), PacingName(Row.Weapon), Spammer.Hits.Num()),
			Spammer.Hits.Num() <= Row.HitsPerCycle * 10 && Spammer.Hits.Num() >= Row.HitsPerCycle * 10 - 1);
		for (int32 i = 1; i < Spammer.Starts.Num(); ++i)
		{
			const float Needs = CalyxWeapons::Get(Spammer.Starts[i - 1].Value).ChainSec > 0
				? CalyxWeapons::Get(Spammer.Starts[i - 1].Value).ChainSec : CalyxWeapons::Get(Spammer.Starts[i - 1].Value).DurationSec;
			if (Spammer.Starts[i].Key - Spammer.Starts[i - 1].Key < Needs - 0.05)
			{
				AddError(FString::Printf(TEXT("%s attacked again after %.3f s, needs %.3f"), PacingName(Row.Weapon), Spammer.Starts[i].Key - Spammer.Starts[i - 1].Key, Needs));
				break;
			}
		}
		TestEqual(FString::Printf(TEXT("%s attacks cost no stamina"), PacingName(Row.Weapon)),
			CalyxCombatQuery::EvalStamina(Spammer.Sim.StaminaState, Spammer.Ctx.Now), CalyxCombatConstants::MaxStamina, 1e-3f);

		// Cutting an attack short after its hit does not bring the next one forward.
		FPacingPlayer Roller(Row.Weapon);
		const FCalMove& First = CalyxWeapons::Get(CalyxWeapons::Primary(Row.Weapon));
		Roller.Press();
		Roller.Run(First.RecoveryStartSec + 0.01);
		Roller.Dodge();
		Roller.Run(First.DurationSec - First.RecoveryStartSec - 0.03);
		TestEqual(FString::Printf(TEXT("%s dodged out of starts nothing early"), PacingName(Row.Weapon)), Roller.Starts.Num(), 1);
		Roller.Run(0.05);
		TestEqual(FString::Printf(TEXT("%s then goes on"), PacingName(Row.Weapon)), Roller.Starts.Num(), 2);
	}

	// Bow: the button held keeps the arrow on the string; an archer who lets go at full draw looses one every 1.25 s.
	FPacingPlayer Patient(ECalyxWeapon::Bow);
	Patient.Press();
	Patient.Run(5);
	TestEqual(TEXT("A held arrow stays on the string"), Patient.Hits.Num(), 0);
	TestEqual(TEXT("At full draw"), Patient.Draw(), 1.0f, 1e-4f);

	FPacingPlayer Archer(ECalyxWeapon::Bow);
	double Next = Archer.Ctx.Now + 0.9;
	Archer.Press();
	while (Archer.Hits.Num() < 9)
	{
		Archer.Run(FMath::Max(0.0, Next - Archer.Ctx.Now));
		Archer.Release();
		Archer.Press();
		Next = Archer.Ctx.Now + 1.25;
	}
	TestEqual(TEXT("Nine full arrows take 0.9 s and eight rounds of 1.25 s"), Archer.Hits.Last().Key - 100.0, 0.9 + 8 * 1.25, 0.05);
	for (const auto& Hit : Archer.Hits) TestTrue(TEXT("Each fully drawn"), Hit.Value.DrawAlpha > 0.98f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxPacingKeptPressTest, "Calyx.Pacing.KeptPress", PacingTestFlags)
bool FCalyxPacingKeptPressTest::RunTest(const FString&)
{
	for (const ECalyxWeapon Weapon : PacingMelee)
	{
		const double Full = CalyxWeapons::Get(CalyxWeapons::Primary(Weapon)).DurationSec;
		FPacingPlayer Early(Weapon);
		Early.Click();
		Early.Run(Full - 0.35);
		Early.Click();
		Early.Run(1);
		TestEqual(FString::Printf(TEXT("%s: a press 0.35 s early is dropped"), PacingName(Weapon)), Early.Starts.Num(), 1);

		FPacingPlayer Good(Weapon);
		Good.Click();
		Good.Run(Full - 0.28);
		Good.Click();
		Good.Run(0.26);
		TestEqual(FString::Printf(TEXT("%s: a press 0.28 s early waits"), PacingName(Weapon)), Good.Starts.Num(), 1);
		Good.Run(0.04);
		TestEqual(FString::Printf(TEXT("%s: and starts the next attack"), PacingName(Weapon)), Good.Starts.Num(), 2);
		Good.Run(3);
		TestEqual(FString::Printf(TEXT("%s: once"), PacingName(Weapon)), Good.Starts.Num(), 2);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxPacingSharedCooldownTest, "Calyx.Pacing.SharedCooldown", PacingTestFlags)
bool FCalyxPacingSharedCooldownTest::RunTest(const FString&)
{
	for (int32 W = 0; W < CalyxRoster::WeaponCount; ++W)
	{
		const ECalyxWeapon Weapon = ECalyxWeapon(W);
		FPacingPlayer P(Weapon);
		P.Ctx.CooldownScale = 0.5f; // gear that halves every cooldown
		P.Skill(0);
		TestEqual(FString::Printf(TEXT("%s: gear never shortens the shared second"), PacingName(Weapon)), P.Shared(), 1.0f, 1e-3f);
		// Mash the other three: a second has to pass between any two.
		for (double T = 0; T < 6; T += 0.05)
		{
			for (int32 Slot = 1; Slot < 4; ++Slot) P.Skill(Slot);
			P.Run(0.05);
		}
		TestTrue(FString::Printf(TEXT("%s: all four went out"), PacingName(Weapon)), P.Starts.Num() >= 4);
		for (int32 i = 1; i < P.Starts.Num(); ++i)
			TestTrue(FString::Printf(TEXT("%s: %.2f s between skills"), PacingName(Weapon), P.Starts[i].Key - P.Starts[i - 1].Key), P.Starts[i].Key - P.Starts[i - 1].Key >= 1.0 - 1e-3);

		// A swap starts it too.
		FPacingPlayer S(Weapon);
		S.Swap();
		TestEqual(FString::Printf(TEXT("%s: a swap starts the shared second"), PacingName(Weapon)), S.Shared(), 1.0f, 1e-3f);
		S.Run(0.55);
		S.Skill(0);
		TestTrue(FString::Printf(TEXT("%s: no skill right after it"), PacingName(Weapon)), S.Starts.IsEmpty() && !S.Sim.Buffered.IsSet());
		S.Run(0.46);
		S.Skill(0);
		TestEqual(FString::Printf(TEXT("%s: after the second it goes"), PacingName(Weapon)), S.Starts.Num(), 1);

		// Basic attacks are not on it.
		FPacingPlayer B(Weapon);
		B.Swap();
		B.Run(0.55);
		B.Press();
		TestTrue(FString::Printf(TEXT("%s: a basic attack does not wait for it"), PacingName(Weapon)), B.Drawing() || B.Starts.Num() == 1);
	}
	TestEqual(TEXT("The heal beam is not a skill"), CalyxCombatQuery::SkillWaitLeft(FPacingPlayer(ECalyxWeapon::Mender).Sim.Cooldowns, ECalAction::HealBeam, 100.0), 0.0f);

	FPacingPlayer Blocker(ECalyxWeapon::Spear);
	Blocker.Skill(1);
	Blocker.Run(0.5);
	Blocker.Right(true);
	TestTrue(TEXT("Blocking does not wait for it"), Blocker.Sim.StanceState.bGuarding && Blocker.Shared() > 0);
	TestTrue(TEXT("Nor does a dodge"), Blocker.Sim.CanDodge(Blocker.Ctx));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxPacingCancelTest, "Calyx.Pacing.DodgeAndSkillCutRecovery", PacingTestFlags)
bool FCalyxPacingCancelTest::RunTest(const FString&)
{
	for (const ECalyxWeapon Weapon : PacingMelee)
	{
		const FCalMove& Basic = CalyxWeapons::Get(CalyxWeapons::Primary(Weapon));
		FPacingPlayer P(Weapon);
		P.Click();
		P.Run(Basic.RecoveryStartSec + 0.02);
		TestEqual(FString::Printf(TEXT("%s: the blow has landed"), PacingName(Weapon)), P.Hits.Num(), 1);
		TestTrue(FString::Printf(TEXT("%s: a dodge may cut the recovery"), PacingName(Weapon)), P.Sim.CanDodge(P.Ctx));
		P.Dodge();
		TestEqual(FString::Printf(TEXT("%s: and does"), PacingName(Weapon)), P.Doing(), ECalAction::None);

		// A skill pressed early in a swing waits for the blow, then cuts the recovery.
		FPacingPlayer S(Weapon);
		S.Click();
		S.Run(0.1);
		S.Skill(0);
		TestEqual(FString::Printf(TEXT("%s: the swing goes on"), PacingName(Weapon)), S.Doing(), CalyxWeapons::Primary(Weapon));
		S.Run(Basic.RecoveryStartSec);
		TestTrue(FString::Printf(TEXT("%s: it landed"), PacingName(Weapon)), S.Hits.Num() >= 1 && S.Hits[0].Value.Action == Basic.Action);
		TestEqual(FString::Printf(TEXT("%s: then the skill took over"), PacingName(Weapon)), S.Doing(), CalyxWeapons::Skill(Weapon, 0));
	}
	for (int32 W = 0; W < CalyxRoster::WeaponCount; ++W)
	{
		const ECalyxWeapon Weapon = ECalyxWeapon(W);
		for (int32 Slot = 0; Slot < 4; ++Slot)
		{
			const FCalMove& Move = CalyxWeapons::Get(CalyxWeapons::Skill(Weapon, Slot));
			FPacingPlayer P(Weapon);
			P.Skill(Slot);
			P.Run(Move.WindupSec * 0.5);
			const bool bFree = Weapon == ECalyxWeapon::Bow || CalyxCombatQuery::IsChannelAction(Move.Action);
			TestEqual(FString::Printf(TEXT("%s: dodging out of the wind-up"), Move.Name), P.Sim.CanDodge(P.Ctx), bFree);
			P.Run(Move.RecoveryStartSec - Move.WindupSec * 0.5 + 0.01);
			TestTrue(FString::Printf(TEXT("%s: its recovery can be cut"), Move.Name), P.Sim.CanDodge(P.Ctx));
			TestTrue(FString::Printf(TEXT("%s: wind-up is never longer than a machine's reach time"), Move.Name), bFree || Move.RecoveryStartSec < 0.7f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxPacingBowTest, "Calyx.Pacing.BowDraw", PacingTestFlags)
bool FCalyxPacingBowTest::RunTest(const FString&)
{
	const FCalPacing& Rules = CalyxPacing::Get();
	// Snap shot: let go at once, it leaves at 40% and is well under the strength of a full one.
	FPacingPlayer Snap(ECalyxWeapon::Bow);
	Snap.Click();
	Snap.Run(0.35);
	TestEqual(TEXT("Nothing leaves before 40%"), Snap.Hits.Num(), 0);
	Snap.Run(0.02);
	TestEqual(TEXT("Then the snap shot does"), Snap.Hits.Num(), 1);
	if (Snap.Hits.Num() == 1)
	{
		const float Alpha = Snap.Hits[0].Value.DrawAlpha;
		TestTrue(TEXT("It is no full draw: no weak point, no part"), Alpha >= 0.4f && Alpha < Rules.FullDrawAt);
		TestTrue(TEXT("It is weak"), CalyxWeapons::EvalDrawDamage(Alpha) < CalyxWeapons::EvalDrawDamage(1) / 2);
		TestFalse(TEXT("Nor steady"), Snap.Hits[0].Value.bEmpowered);
	}
	// Spamming clicks looses snap shots no faster than draw and wait allow.
	FPacingPlayer Spam(ECalyxWeapon::Bow);
	for (int32 i = 0; i < 284; ++i) { Spam.Click(); Spam.Run(0.025); }
	TestTrue(FString::Printf(TEXT("Clicking wildly for 7.1 s gives ten arrows, not %d"), Spam.Hits.Num()), Spam.Hits.Num() >= 9 && Spam.Hits.Num() <= 10);

	// Full from 90%
	FPacingPlayer Full(ECalyxWeapon::Bow);
	Full.Press();
	Full.Run(0.82);
	TestTrue(TEXT("0.82 s is full enough"), Full.Draw() >= Rules.FullDrawAt);
	Full.Release();
	TestTrue(TEXT("The arrow knows"), Full.Hits.Num() == 1 && Full.Hits[0].Value.DrawAlpha >= Rules.FullDrawAt);

	// Steady: a fifth faster, and marked for the extra damage
	FPacingPlayer Steady(ECalyxWeapon::Bow);
	Steady.Ctx.bStill = true;
	Steady.Press();
	Steady.Run(0.72);
	TestEqual(TEXT("Standing still it is full after 0.72 s"), Steady.Draw(), 1.0f, 1e-3f);
	Steady.Release();
	TestTrue(TEXT("And steady"), Steady.Hits.Num() == 1 && Steady.Hits[0].Value.bEmpowered);
	TestEqual(TEXT("Fifteen percent more on a weak point"), Rules.SteadyWeakScale, 1.15f, 1e-4f);

	// A step gives it up without the string sliding forward
	FPacingPlayer Stepped(ECalyxWeapon::Bow);
	Stepped.Ctx.bStill = true;
	Stepped.Press();
	Stepped.Run(0.36);
	const float Before = Stepped.Draw();
	Stepped.Ctx.bStill = false;
	Stepped.Run(PacingFrame);
	TestTrue(TEXT("The string does not slip"), Stepped.Draw() >= Before && Stepped.Draw() < Before + 0.03f);
	Stepped.Run(0.43);
	TestTrue(TEXT("The rest takes its usual time"), Stepped.Draw() > 0.95f && Stepped.Draw() < 1);
	Stepped.Run(0.1);
	Stepped.Release();
	TestTrue(TEXT("Not steady any more"), Stepped.Hits.Num() == 1 && !Stepped.Hits[0].Value.bEmpowered);

	// Standing still late earns nothing
	FPacingPlayer Late(ECalyxWeapon::Bow);
	Late.Press();
	Late.Run(0.4);
	Late.Ctx.bStill = true;
	Late.Run(0.6);
	Late.Release();
	TestTrue(TEXT("The whole draw has to be still"), Late.Hits.Num() == 1 && !Late.Hits[0].Value.bEmpowered);

	// Skill arrows
	for (int32 Slot = 0; Slot < 4; ++Slot)
	{
		const double Needs = Slot == 3 ? 0.8 : 0.5;
		for (const bool bStill : { false, true })
		{
			FPacingPlayer P(ECalyxWeapon::Bow);
			P.Ctx.bStill = bStill;
			P.Skill(Slot);
			P.Run(Needs * (bStill ? 0.8 : 1) - 0.02);
			TestEqual(FString::Printf(TEXT("Skill arrow %d is still on the string"), Slot + 1), P.Hits.Num(), 0);
			TestEqual(TEXT("And slows the archer"), P.Feet(), ECalMoveClass::Drawn);
			P.Run(0.04);
			TestEqual(FString::Printf(TEXT("Skill arrow %d leaves"), Slot + 1), P.Hits.Num(), 1);
			TestTrue(FString::Printf(TEXT("Skill arrow %d steady only when still"), Slot + 1), P.Hits.Num() == 1 && P.Hits[0].Value.bEmpowered == bStill);
		}
	}

	// Jump or dodge: the bow comes down, nothing is loosed, the skill is not spent
	FPacingPlayer Jumper(ECalyxWeapon::Bow);
	Jumper.Press();
	Jumper.Run(0.5);
	TestTrue(TEXT("Lowered"), Jumper.Lower());
	Jumper.Ctx.bGrounded = false;
	Jumper.Run(0.5);
	TestTrue(TEXT("It stays down in the air"), !Jumper.Drawing() && Jumper.Hits.IsEmpty());
	Jumper.Ctx.bGrounded = true;
	Jumper.Run(0.1);
	TestTrue(TEXT("Still held, it comes up on landing, from nothing"), Jumper.Drawing() && Jumper.Draw() < 0.2f);

	FPacingPlayer Roller(ECalyxWeapon::Bow);
	Roller.Skill(2);
	Roller.Run(0.3);
	TestTrue(TEXT("A skill arrow can be dodged out of"), Roller.Sim.CanDodge(Roller.Ctx));
	Roller.Dodge();
	Roller.Run(1);
	TestTrue(TEXT("No arrow left"), Roller.Hits.IsEmpty());
	TestEqual(TEXT("And Tearblast is ready again"), CalyxCombatQuery::SkillWaitLeft(Roller.Sim.Cooldowns, ECalAction::Tear, Roller.Ctx.Now), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxPacingHeavyHitTest, "Calyx.Pacing.HeavyHitBreaksHolds", PacingTestFlags)
bool FCalyxPacingHeavyHitTest::RunTest(const FString&)
{
	TestFalse(TEXT("24 damage is a light hit"), CalyxCombatQuery::IsHeavyHit(24));
	TestTrue(TEXT("26 damage is a heavy hit"), CalyxCombatQuery::IsHeavyHit(26));
	// A higher level or a level gap makes a bite hurt more, and it is still a bite.
	for (const ECalMachine Kind : { ECalMachine::Hound, ECalMachine::Fanear, ECalMachine::Sower })
	{
		const FCalMachine& Own = CalyxMachines::Get(Kind);
		bool bSame = true;
		for (int32 Level = 1; Level <= CalyxMachines::Growth().MaxLevel; ++Level)
		{
			const FCalMachine Grown = CalyxMachines::Resolve(Kind, Level);
			const float Growth = CalyxMachines::GrowthScale(CalyxMachines::Growth().DamagePerLevel, Own.Level, Level);
			for (const FCalLevelGap& Gap : CalyxMachines::LevelGaps())
				for (const auto& [Plain, Now] : { MakeTuple(Own.Primary.Damage, Grown.Primary.Damage), MakeTuple(Own.Secondary.Damage, Grown.Secondary.Damage) })
					bSame &= CalyxCombatQuery::IsHeavyHit(CalyxMachines::ScaleByGap(Now, Gap.MachineDamage), Growth * Gap.MachineDamage) == (Plain >= 25);
		}
		TestTrue(FString::Printf(TEXT("%s: light stays light and heavy stays heavy at every level"), Own.Name), bSame);
	}

	FPacingPlayer Archer(ECalyxWeapon::Bow);
	Archer.Press();
	Archer.Run(0.8);
	TestTrue(TEXT("Breaks a draw"), Archer.Break());
	TestFalse(TEXT("No longer drawing"), Archer.Drawing());
	Archer.Release();
	Archer.Run(0.5);
	TestTrue(TEXT("Nothing was loosed"), Archer.Hits.IsEmpty());

	for (const ECalyxWeapon Weapon : { ECalyxWeapon::Maul, ECalyxWeapon::Pulse })
	{
		FPacingPlayer P(Weapon);
		P.Right(true);
		P.Run(0.5);
		TestTrue(TEXT("Charging"), P.Charging());
		TestTrue(TEXT("Breaks a charge"), P.Break());
		P.Run(0.2);
		TestFalse(TEXT("It does not start again while the button stays down"), P.Charging());
		P.Right(false);
		P.Run(1);
		TestTrue(TEXT("Nothing came of it"), P.Hits.IsEmpty());
	}

	FPacingPlayer Beam(ECalyxWeapon::Pulse);
	Beam.Skill(3);
	Beam.Run(0.7);
	const int32 Ticks = Beam.Hits.Num();
	TestTrue(TEXT("Beaming"), Ticks > 0);
	TestTrue(TEXT("Breaks a beam"), Beam.Break());
	Beam.Run(1);
	TestEqual(TEXT("It stays broken"), Beam.Hits.Num(), Ticks);

	FPacingPlayer Healer(ECalyxWeapon::Mender);
	Healer.Right(true);
	Healer.Run(0.5);
	TestTrue(TEXT("Breaks a heal beam"), Healer.Break() && Healer.Doing() == ECalAction::None);

	FPacingPlayer Swinger(ECalyxWeapon::Maul);
	Swinger.Click();
	Swinger.Run(0.2);
	TestFalse(TEXT("A swing is not broken"), Swinger.Break());
	Swinger.Run(0.3);
	TestEqual(TEXT("It lands"), Swinger.Hits.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxPacingMovementTest, "Calyx.Pacing.MovementShares", PacingTestFlags)
bool FCalyxPacingMovementTest::RunTest(const FString&)
{
	const auto Share = [](const FPacingPlayer& P) { return CalyxPacing::MoveShare(P.Feet()); };
	struct { ECalyxWeapon Weapon; float Attack; } Rows[] = {
		{ ECalyxWeapon::Spear, .35f }, { ECalyxWeapon::Maul, .35f }, { ECalyxWeapon::Pulse, .6f }, { ECalyxWeapon::Mender, .6f }, { ECalyxWeapon::Bow, .45f } };
	for (const auto& Row : Rows)
	{
		FPacingPlayer P(Row.Weapon);
		TestEqual(FString::Printf(TEXT("%s idle"), PacingName(Row.Weapon)), Share(P), 1.0f);
		TestTrue(FString::Printf(TEXT("%s idle may sprint"), PacingName(Row.Weapon)), P.Sim.CanSprint(P.Ctx.Now, Row.Weapon));
		P.Press();
		P.Run(0.1);
		TestEqual(FString::Printf(TEXT("%s attacking"), PacingName(Row.Weapon)), Share(P), Row.Attack, 1e-4f);
		TestFalse(FString::Printf(TEXT("%s attacking may not sprint"), PacingName(Row.Weapon)), P.Sim.CanSprint(P.Ctx.Now, Row.Weapon));
	}
	for (const ECalyxWeapon Weapon : { ECalyxWeapon::Maul, ECalyxWeapon::Pulse })
	{
		FPacingPlayer P(Weapon);
		P.Right(true);
		P.Run(0.3);
		TestEqual(FString::Printf(TEXT("%s charging"), PacingName(Weapon)), Share(P), .45f, 1e-4f);
	}
	FPacingPlayer Beam(ECalyxWeapon::Pulse);
	Beam.Skill(3);
	Beam.Run(0.5);
	TestEqual(TEXT("Overload Beam"), Share(Beam), .45f, 1e-4f);
	FPacingPlayer Healer(ECalyxWeapon::Mender);
	Healer.Right(true);
	Healer.Run(0.3);
	TestEqual(TEXT("Heal beam"), Share(Healer), .6f, 1e-4f);
	FPacingPlayer Spin(ECalyxWeapon::Maul);
	Spin.Skill(1);
	Spin.Run(0.3);
	TestEqual(TEXT("Whirlwind Surge keeps its own"), Share(Spin), CalyxWeapons::Maul().Whirlwind.MoveSpeedMultiplier, 1e-4f);

	// The server's judge: a slowdown is allowed the time a message takes, once, and no more.
	FCalyxFeetJudge Judge;
	double Now = 50;
	TestEqual(TEXT("Free"), Judge.Limit(1, Now, 0.2), 1.0f);
	TestEqual(TEXT("A swing starts: the old speed is allowed while the news travels"), Judge.Limit(.35f, Now += 0.5, 0.2), 1.0f);
	TestEqual(TEXT("Still within it"), Judge.Limit(.35f, Now += 0.15, 0.2), 1.0f);
	TestEqual(TEXT("Then the swing's"), Judge.Limit(.35f, Now += 0.1, 0.2), .35f);
	TestEqual(TEXT("The blink between two swings"), Judge.Limit(1, Now += 0.5, 0.2), 1.0f);
	TestEqual(TEXT("Buys no new run"), Judge.Limit(.35f, Now += 0.02, 0.2), .35f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxPacingOverrideTest, "Calyx.Pacing.RulesCanBeChangedWhilePlaying", PacingTestFlags)
bool FCalyxPacingOverrideTest::RunTest(const FString&)
{
	const FCalPacing File = CalyxPacing::Get();
	TestTrue(TEXT("The file's rules are in force"), File == CalyxPacing::Defaults());
	ON_SCOPE_EXIT { CalyxPacing::SetLocal(CalyxPacing::Defaults()); };

	FCalPacing Slow = File;
	Slow.AttackTimeScale = 2;
	Slow.SharedCooldownSec = 3;
	Slow.MeleeMoveShare = .1f;
	CalyxPacing::SetLocal(Slow);
	FPacingPlayer P(ECalyxWeapon::Maul);
	P.Press();
	P.Run(0.79);
	TestEqual(TEXT("Twice the wind-up"), P.Hits.Num(), 0);
	P.Run(0.02);
	TestEqual(TEXT("Then it lands"), P.Hits.Num(), 1);
	TestEqual(TEXT("Movement follows"), CalyxPacing::MoveShare(P.Feet()), .1f, 1e-4f);
	P.Release();
	P.Run(2);
	P.Skill(0);
	TestEqual(TEXT("And the shared cooldown"), P.Shared(), 3.0f, 1e-3f);

	FPacingPlayer Archer(ECalyxWeapon::Bow);
	Archer.Press();
	Archer.Run(0.9);
	TestEqual(TEXT("And the draw"), Archer.Draw(), 0.5f, 1e-2f);

	FCalPacing Mad = File;
	Mad.AttackTimeScale = 0;
	Mad.CastMoveShare = -3;
	Mad.FullDrawSec = std::numeric_limits<float>::quiet_NaN();
	const FCalPacing Safe = CalyxPacing::Checked(Mad);
	TestTrue(TEXT("Values that would break combat are brought into range"),
		Safe.AttackTimeScale > 0 && Safe.CastMoveShare >= 0 && FMath::IsFinite(Safe.FullDrawSec) && Safe.FullDrawSec > 0);
	return true;
}

#endif
