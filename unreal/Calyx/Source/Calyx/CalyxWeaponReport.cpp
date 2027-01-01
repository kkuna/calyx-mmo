#include "CalyxWeaponReport.h"
#include "CalyxCombatComponent.h"
#include "CalyxPacing.h"
#include "CalyxWeaponData.h"
#include "Misc/AutomationTest.h"

namespace
{
constexpr double ReportFrame = 1.0 / 60, ReportSec = 120;

struct FReportTotals { double Body = 0, Weak = 0, Open = 0; };

/** Damage of everything one resolved move does to one target, now and later. */
void Count(const FCalyxResolveMoveEvent& Hit, double Now, double& OpenUntil, FReportTotals& Sum)
{
	const FCalMove& Move = CalyxWeapons::Get(Hit.Action);
	float Direct = Move.Damage, Later = 0;
	switch (Hit.Action)
	{
	case ECalAction::Arrow: Direct = CalyxWeapons::EvalDrawDamage(Hit.DrawAlpha); break;
	case ECalAction::MaulSmash: Direct = CalyxWeapons::EvalMaulSmashDamage(Hit.DrawAlpha); break;
	case ECalAction::PulseLob: Direct = CalyxWeapons::EvalPulseLobDamage(Hit.DrawAlpha); break;
	case ECalAction::Volley: Direct = Move.Damage * Move.ProjectileCount; break;
	case ECalAction::Slam: Direct = Move.Damage + (Hit.bEmpowered ? Move.EmpoweredBonusDamage : 0); break;
	case ECalAction::HealBeam: Direct = 0; break;
	default: break;
	}
	if (CalyxWeapons::WeaponFor(Hit.Action) == ECalyxWeapon::Maul && Hit.bEmpowered && Direct > 0) Direct += CalyxWeapons::Maul().Overdrive.BonusShockDamage;
	Later = Move.BurnDamage * Move.BurnTicks + Move.BlastDamage;

	float Weak = 1;
	if (CalyxWeapons::IsBow(Hit.Action) && (Hit.Action != ECalAction::Arrow || Hit.DrawAlpha >= CalyxPacing::Get().FullDrawAt))
		Weak = CalyxWeapons::Draw().WeakMultiplier * (Hit.bEmpowered ? CalyxPacing::Get().SteadyWeakScale : 1.f);
	Sum.Body += Direct + Later;
	Sum.Weak += Direct * Weak + Later;
	Sum.Open += (Direct + Later) * (Now < OpenUntil ? CalyxWeapons::Target().ExposedMultiplier : 1.f);
	if (Move.ExposedSec > 0 && Direct > 0) OpenUntil = FMath::Max(OpenUntil, Now + Move.ExposedSec);
}

bool DoesDamage(ECalAction Action)
{
	const FCalMove& Move = CalyxWeapons::Get(Action);
	return Action == ECalAction::Overdrive || Move.Damage > 0 || Move.BurnDamage > 0 || Move.BlastDamage > 0;
}

FReportTotals Fight(ECalyxWeapon Weapon, bool bSkills)
{
	FCalyxCombatSim Sim;
	Sim.Reset(0);
	FCalyxCombatContext Ctx;
	Ctx.Weapon = Ctx.PrimaryWeapon = Weapon;
	Ctx.SecondaryWeapon = CalyxWeapons::IsBow(CalyxWeapons::Primary(Weapon)) ? ECalyxWeapon::Spear : ECalyxWeapon::Bow;
	Ctx.bCanAct = Ctx.bGrounded = true;
	FReportTotals Sum;
	double OpenUntil = -1;
	const auto Took = [&](const FCalyxCombatStepEvents& Ev)
	{
		for (const FCalyxResolveMoveEvent& Hit : Ev.ResolvedMoves)
		{
			Count(Hit, Ctx.Now, OpenUntil, Sum);
			// The taunt feeds the shield in the rules themselves, the rest when they land.
			if (Hit.Action != ECalAction::Taunt) Sim.GainCharge(CalyxWeapons::Get(Hit.Action).ChargeGain);
		}
	};
	for (int32 Step = 0; Step < FMath::RoundToInt(ReportSec / ReportFrame); ++Step)
	{
		Ctx.Now = Step * ReportFrame;
		{
			FCalyxCombatStepEvents Ev;
			Sim.Tick(Ctx, Ev);
			Took(Ev);
		}
		const bool bDrawing = CalyxCombatQuery::IsDrawing(Sim.StanceState, Sim.ActionState, Sim.SwapState, Weapon, Ctx.Now);
		if (bSkills && !bDrawing && !Sim.Buffered.IsSet())
		{
			for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
			{
				const ECalAction Skill = CalyxWeapons::Skill(Weapon, Slot);
				if (!DoesDamage(Skill) || CalyxCombatQuery::SkillWaitLeft(Sim.Cooldowns, Skill, Ctx.Now) > 0) continue;
				FCalyxCombatStepEvents Ev;
				Sim.SkillPressed(Slot, Ctx, Ev);
				Took(Ev);
				break;
			}
		}
		FCalyxCombatStepEvents Ev;
		if (Weapon != ECalyxWeapon::Bow)
		{
			if (!Sim.bPrimaryHeld) Sim.PrimaryPressed(Ctx, Ev);
		}
		else if (bDrawing && CalyxCombatQuery::Draw01(Sim.StanceState, Sim.ActionState, Sim.SwapState, Weapon, Ctx.Now) >= 1)
		{
			Sim.PrimaryReleased(Ctx, Ev);
		}
		else if (!bDrawing && !Sim.Buffered.IsSet() && CalyxCombatQuery::ActiveAction(Sim.ActionState, Ctx.Now) == ECalAction::None)
		{
			Sim.PrimaryPressed(Ctx, Ev);
		}
		Took(Ev);
	}
	return Sum;
}
}

namespace CalyxWeaponReport
{
FCalWeaponReport For(ECalyxWeapon Weapon)
{
	const FReportTotals Plain = Fight(Weapon, false), Full = Fight(Weapon, true);
	FCalWeaponReport R;
	R.Weapon = Weapon;
	R.Basic = static_cast<float>(Plain.Body / ReportSec);
	R.BasicWeak = Weapon == ECalyxWeapon::Bow ? static_cast<float>(Plain.Weak / ReportSec) : 0.f;
	R.WithSkills = static_cast<float>(Full.Body / ReportSec);
	R.WithOpenings = static_cast<float>(Full.Open / ReportSec);
	return R;
}

float ShareOfMaul(float DamagePerSec)
{
	return DamagePerSec / FMath::Max(For(ECalyxWeapon::Maul).Basic, 0.01f);
}

TArray<FString> Table()
{
	TArray<FString> Lines;
	Lines.Add(FString::Printf(TEXT("%-28s %9s %6s %11s %6s %12s %7s %14s"), TEXT("Weapon"), TEXT("Basic/s"), TEXT("Share"), TEXT("Weak pt/s"), TEXT("Share"), TEXT("With skills"), TEXT("Adds"), TEXT("With openings")));
	const float Maul = FMath::Max(For(ECalyxWeapon::Maul).Basic, 0.01f);
	for (const ECalyxWeapon Weapon : { ECalyxWeapon::Maul, ECalyxWeapon::Bow, ECalyxWeapon::Pulse, ECalyxWeapon::Spear, ECalyxWeapon::Mender })
	{
		const FCalWeaponReport R = For(Weapon);
		const FString WeakText = R.BasicWeak > 0 ? FString::Printf(TEXT("%.1f"), R.BasicWeak) : FString(TEXT("-"));
		const FString WeakShare = R.BasicWeak > 0 ? FString::Printf(TEXT("%.0f%%"), R.BasicWeak / Maul * 100) : FString(TEXT("-"));
		Lines.Add(FString::Printf(TEXT("%-28s %9.1f %5.0f%% %11s %6s %12.1f %6.0f%% %14.1f"), CalyxWeapons::WeaponInfo(Weapon).Name,
			R.Basic, R.Basic / Maul * 100, *WeakText, *WeakShare, R.WithSkills, R.SkillsAdd() * 100, R.WithOpenings));
	}
	return Lines;
}
}

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxWeaponReportTest, "Calyx.Weapons.DamageReport",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCalyxWeaponReportTest::RunTest(const FString&)
{
	for (const FString& Line : CalyxWeaponReport::Table()) UE_LOG(LogTemp, Display, TEXT("DAMAGE| %s"), *Line);

	const FCalWeaponReport Maul = CalyxWeaponReport::For(ECalyxWeapon::Maul);
	TestEqual(TEXT("Shock-Maul does about 48 a second"), Maul.Basic, 48.f, 1.5f);

	// Shares from docs/12-combat-pacing.md. Three points either way.
	struct { ECalyxWeapon Weapon; float Share; } Rows[] = {
		{ ECalyxWeapon::Bow, .85f }, { ECalyxWeapon::Pulse, .85f }, { ECalyxWeapon::Spear, .75f }, { ECalyxWeapon::Mender, .45f } };
	for (const auto& Row : Rows)
	{
		const FCalWeaponReport R = CalyxWeaponReport::For(Row.Weapon);
		TestEqual(FString::Printf(TEXT("%s's share of the maul"), CalyxWeapons::WeaponInfo(Row.Weapon).Name), R.Basic / Maul.Basic, Row.Share, .03f);
	}
	const FCalWeaponReport Bow = CalyxWeaponReport::For(ECalyxWeapon::Bow);
	TestEqual(TEXT("A fully drawn arrow on a weak point"), Bow.BasicWeak / Maul.Basic, 1.5f, .05f);

	// Skills add about a third. The Mender's Staff has none that hurt: it has healing instead.
	for (const ECalyxWeapon Weapon : { ECalyxWeapon::Maul, ECalyxWeapon::Bow, ECalyxWeapon::Pulse, ECalyxWeapon::Spear })
		TestEqual(FString::Printf(TEXT("What skills add to %s"), CalyxWeapons::WeaponInfo(Weapon).Name), CalyxWeaponReport::For(Weapon).SkillsAdd(), .33f, .08f);
	TestEqual(TEXT("The Mender's skills do no damage"), CalyxWeaponReport::For(ECalyxWeapon::Mender).SkillsAdd(), 0.f, .01f);
	return true;
}

#endif
