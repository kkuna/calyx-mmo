#include "CalyxTrainingDummy.h"
#include "TrainingVisualComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/HitResult.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxTrainingCollidersAndDefaultsTest,
	"Calyx.Training.CollidersAndDefaults",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxTrainingCollidersAndDefaultsTest::RunTest(const FString& Parameters)
{
	const ACalyxTrainingDummy* Cdo = GetDefault<ACalyxTrainingDummy>();
	if (!TestNotNull(TEXT("CDO exists"), Cdo))
	{
		return false;
	}

	// Replication & initial HUD defaults
	TestTrue(TEXT("Replicates"), Cdo->GetIsReplicated());
	TestTrue(TEXT("Always relevant"), Cdo->bAlwaysRelevant);
	TestFalse(TEXT("Stationary actor skips movement replication"), Cdo->IsReplicatingMovement());

	TestEqual(TEXT("Initial MaxHp matches weapon data"), Cdo->GetMaxHp(), CalyxWeapons::Target().MaxHp);
	TestEqual(TEXT("Initial Hp equals MaxHp"), Cdo->GetHp(), Cdo->GetMaxHp());
	TestEqual(TEXT("Initial Epoch is 1"), Cdo->Epoch(), 1u);
	TestEqual(TEXT("Initial state is Idle"), Cdo->GetState(), ETrainingDummyState::Idle);
	TestFalse(TEXT("Not down initially"), Cdo->IsDown());
	TestFalse(TEXT("Not engaged initially"), Cdo->IsEngaged());
	TestFalse(TEXT("Not winding up initially"), Cdo->IsWindingUp());
	TestEqual(TEXT("Pulse radius matches TrainingAutomaton"), Cdo->GetPulseRadiusCm(), TrainingAutomaton::TelegraphRadius, 1e-3f);
	TestEqual(TEXT("Pulse height matches TrainingAutomaton"), Cdo->GetPulseHeightCm(), TrainingAutomaton::TelegraphHeight, 1e-3f);
	TestEqual(TEXT("Pulse damage matches weapon data"), Cdo->GetPulseDamage(), CalyxWeapons::Target().PulseDamage);
	TestEqual(TEXT("No hit yet (HitId == 0)"), Cdo->GetLastHitId(), 0u);
	TestEqual(TEXT("No pulse yet (PulseSerial == 0)"), Cdo->GetLastPulseSerial(), 0u);
	TestNotNull(TEXT("Default UTrainingVisualComponent attached"), Cdo->GetVisualComponent());

	// Collider geometry and channel configuration
	const UCapsuleComponent* Post = Cdo->GetPostCollider();
	const UBoxComponent* Pad = Cdo->GetBodyPadCollider();
	const UBoxComponent* Boss = Cdo->GetBodyBossCollider();
	const USphereComponent* Crown = Cdo->GetCrownCollider();
	if (!TestNotNull(TEXT("PostCollider exists"), Post)
		|| !TestNotNull(TEXT("BodyPadCollider exists"), Pad)
		|| !TestNotNull(TEXT("BodyBossCollider exists"), Boss)
		|| !TestNotNull(TEXT("CrownCollider exists"), Crown))
	{
		return false;
	}

	TestEqual(TEXT("Post radius"), Post->GetUnscaledCapsuleRadius(), TrainingAutomaton::PostRadius, 1e-3f);
	TestEqual(TEXT("Post half-height"), Post->GetUnscaledCapsuleHalfHeight(), TrainingAutomaton::PostTop * 0.5f, 1e-3f);
	TestEqual(TEXT("Post blocks Pawn"), Post->GetCollisionResponseToChannel(ECC_Pawn), ECR_Block);
	TestEqual(TEXT("Post ignores Visibility"), Post->GetCollisionResponseToChannel(ECC_Visibility), ECR_Ignore);
	TestEqual(TEXT("Post ignores Camera"), Post->GetCollisionResponseToChannel(ECC_Camera), ECR_Ignore);

	TestEqual(TEXT("Pad blocks Visibility"), Pad->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
	TestEqual(TEXT("Pad ignores Pawn"), Pad->GetCollisionResponseToChannel(ECC_Pawn), ECR_Ignore);
	TestEqual(TEXT("Boss blocks Visibility"), Boss->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
	TestEqual(TEXT("Boss ignores Pawn"), Boss->GetCollisionResponseToChannel(ECC_Pawn), ECR_Ignore);

	TestEqual(TEXT("Crown center Z"), static_cast<float>(Crown->GetRelativeLocation().Z), static_cast<float>(TrainingAutomaton::CrownCentre.Z), 1e-3f);
	TestEqual(TEXT("Crown radius"), Crown->GetUnscaledSphereRadius(), TrainingAutomaton::CrownRadius, 1e-3f);
	TestEqual(TEXT("Crown blocks Visibility"), Crown->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
	TestEqual(TEXT("Crown ignores Pawn"), Crown->GetCollisionResponseToChannel(ECC_Pawn), ECR_Ignore);

	// Crown bottom stays strictly above body colliders so front/angled headshots remain unobstructed.
	const float CrownBottomZ = static_cast<float>(Crown->GetRelativeLocation().Z) - Crown->GetUnscaledSphereRadius();
	const float PadTopZ = static_cast<float>(Pad->GetRelativeLocation().Z + Pad->GetUnscaledBoxExtent().Z);
	const float BossTopZ = static_cast<float>(Boss->GetRelativeLocation().Z + Boss->GetUnscaledBoxExtent().Z);
	TestTrue(TEXT("Crown bottom clears Pad top"), CrownBottomZ > PadTopZ);
	TestTrue(TEXT("Crown bottom clears Boss top"), CrownBottomZ > BossTopZ);

	// IsWeakHit classification
	FHitResult EmptyHit;
	TestFalse(TEXT("Empty hit is not weak"), Cdo->IsWeakHit(EmptyHit));

	FHitResult CrownHit;
	CrownHit.Component = const_cast<USphereComponent*>(Crown);
	TestTrue(TEXT("Crown hit is weak"), Cdo->IsWeakHit(CrownHit));

	FHitResult PadHit;
	PadHit.Component = const_cast<UBoxComponent*>(Pad);
	TestFalse(TEXT("Body pad hit is not weak"), Cdo->IsWeakHit(PadHit));

	FHitResult BossHit;
	BossHit.Component = const_cast<UBoxComponent*>(Boss);
	TestFalse(TEXT("Body boss hit is not weak"), Cdo->IsWeakHit(BossHit));

	FHitResult PostHit;
	PostHit.Component = const_cast<UCapsuleComponent*>(Post);
	TestFalse(TEXT("Post hit is not weak"), Cdo->IsWeakHit(PostHit));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxTrainingDamageAndEffectsTest,
	"Calyx.Training.DamageExposedAndActionEffects",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxTrainingDamageAndEffectsTest::RunTest(const FString& Parameters)
{
	FTrainingDummyCore Core;
	Core.InitializeFromWeaponData();

	const FVector Dir(-1.f, 0.f, 0.f);
	const FVector BodyLoc(0.f, 0.f, 116.f);
	const FVector CrownLoc(0.f, 0.f, 193.f);

	// Zero / negative damage rejected with zero state mutation.
	TestEqual(TEXT("Zero damage rejected"), Core.ApplyHit(10.0, 0, false, ECalAction::Thrust1, false, Dir, BodyLoc), 0);
	TestEqual(TEXT("Negative damage rejected"), Core.ApplyHit(10.0, -15, false, ECalAction::Thrust1, false, Dir, BodyLoc), 0);
	TestEqual(TEXT("Hp unchanged after rejections"), Core.Hp, 500);
	TestEqual(TEXT("HitId stays 0 after rejections"), Core.LastHit.HitId, 0u);
	TestEqual(TEXT("State stays Idle after rejections"), Core.State, ETrainingDummyState::Idle);

	// Opening Thrust1 hit engages and immediately starts windup (1.15s).
	const int32 Dmg1 = Core.ApplyHit(10.0, 22, false, ECalAction::Thrust1, false, Dir, BodyLoc);
	TestEqual(TEXT("Unexposed Thrust1 deals exact raw damage"), Dmg1, 22);
	TestEqual(TEXT("Hp reduced to 478"), Core.Hp, 478);
	TestEqual(TEXT("State enters WindingUp"), Core.State, ETrainingDummyState::WindingUp);
	TestEqual(TEXT("WindupEndTime is 11.15"), Core.WindupEndTime, 11.15, 1e-4);
	TestEqual(TEXT("HitId increments to 1"), Core.LastHit.HitId, 1u);
	TestFalse(TEXT("Thrust1 not weak"), Core.LastHit.IsWeak());
	TestFalse(TEXT("Thrust1 not exposed-boosted"), Core.LastHit.IsExposed());

	// Frost Arrow halfway through windup (at 10.65 -> 0.50s left) adds 0.25s chill (-> 0.75s left) and 6.0s Exposed.
	// Note: caller applies weakpoint crit before ServerHit; bWeak=true does not multiply RawDamage again here.
	const int32 DmgFrost = Core.ApplyHit(10.65, 32, true, ECalAction::Frost, false, Dir, CrownLoc);
	TestEqual(TEXT("Frost hit itself is not self-exposed and does not double-apply weak crit"), DmgFrost, 32);
	TestEqual(TEXT("Hp reduced to 446"), Core.Hp, 446);
	TestEqual(TEXT("Windup chilled by +0.25s to 11.40"), Core.WindupEndTime, 11.40, 1e-4);
	TestTrue(TEXT("Exposed active after Frost"), FTrainingDummyCore::IsExposedAt(Core.State, Core.Hp, Core.ExposedEndTime, 10.65));
	TestEqual(TEXT("Exposed lasts 6.0s"), FTrainingDummyCore::ComputeRemainingExposedSec(Core.State, Core.Hp, Core.ExposedEndTime, 10.65), 6.0f, 1e-4f);
	TestTrue(TEXT("Frost weak flag stored"), Core.LastHit.IsWeak());

	// Another Frost Arrow near start of windup never pushes remaining windup past WindupSec (1.15s).
	Core.WindupEndTime = 11.75; // 1.05s left at t=10.70
	Core.ApplyHit(10.70, 10, false, ECalAction::Frost, false, Dir, BodyLoc);
	TestEqual(TEXT("Chill caps remaining windup at 1.15s"), FTrainingDummyCore::ComputeRemainingWindupSec(Core.State, Core.Hp, Core.WindupEndTime, 10.70), FTrainingDummyCore::WindupSec, 1e-4f);
	TestEqual(TEXT("Exposed applied 1.5x to 10 -> 15"), Core.LastHit.Damage, 15);
	TestTrue(TEXT("Exposed flag stored on hit"), Core.LastHit.IsExposed());

	// Empowered Arc Slam while Exposed: caller supplies pre-empowered RawDamage (80) -> 1.5x = 120,
	// cancels active windup into Engaged, schedules 2.2s stagger delay, never shortens longer Frost exposure.
	const double PrevExposedEnd = Core.ExposedEndTime; // 16.70
	const int32 DmgSlam = Core.ApplyHit(11.0, 80, false, ECalAction::Slam, true, Dir, BodyLoc);
	TestEqual(TEXT("Empowered Slam under Exposed deals 120 (not double-empowered)"), DmgSlam, 120);
	TestTrue(TEXT("Empowered flag stored"), Core.LastHit.IsEmpowered());
	TestEqual(TEXT("Slam stagger cancels windup into Engaged"), Core.State, ETrainingDummyState::Engaged);
	TestEqual(TEXT("Slam stagger pushes NextPulseReadyTime to 13.2"), Core.NextPulseReadyTime, 13.2, 1e-4);
	TestEqual(TEXT("Longer Frost exposure preserved over shorter Slam exposure"), Core.ExposedEndTime, PrevExposedEnd, 1e-4);

	// Burn tick (ECalAction::None) while Exposed applies 1.5x without altering stagger or provoking windup.
	const int32 DmgBurn = Core.ApplyHit(11.5, 12, false, ECalAction::None, false, Dir, BodyLoc);
	TestEqual(TEXT("Burn tick under Exposed deals 18"), DmgBurn, 18);
	TestEqual(TEXT("Burn tick keeps dummy staggered in Engaged"), Core.State, ETrainingDummyState::Engaged);
	TestEqual(TEXT("Burn tick preserves stagger cooldown"), Core.NextPulseReadyTime, 13.2, 1e-4);

	// Pulse Taunt during stagger immediately provokes windup.
	const int32 DmgTaunt = Core.ApplyHit(12.0, 18, false, ECalAction::Taunt, false, Dir, BodyLoc);
	TestEqual(TEXT("Taunt under Exposed deals 27"), DmgTaunt, 27);
	TestEqual(TEXT("Taunt provokes WindingUp immediately"), Core.State, ETrainingDummyState::WindingUp);
	TestEqual(TEXT("Provoked windup ends at 13.15"), Core.WindupEndTime, 13.15, 1e-4);

	// Tearblast delayed blast callback (ECalAction::Tear) staggers for 1.8s and extends Exposed to t + 4.0s.
	const int32 DmgTear = Core.ApplyHit(12.5, 34, true, ECalAction::Tear, false, Dir, BodyLoc);
	TestEqual(TEXT("Tear blast under Exposed deals 51"), DmgTear, 51);
	TestEqual(TEXT("Tear staggers out of WindingUp"), Core.State, ETrainingDummyState::Engaged);
	TestEqual(TEXT("Tear stagger pushes NextPulseReadyTime to 14.3"), Core.NextPulseReadyTime, 14.3, 1e-4);

	// After exposure expires (t=17.0 > 16.70), damage returns to 1.0x.
	TestFalse(TEXT("Exposure expired at t=17.0"), FTrainingDummyCore::IsExposedAt(Core.State, Core.Hp, Core.ExposedEndTime, 17.0));
	const int32 DmgPlain = Core.ApplyHit(17.0, 20, false, ECalAction::Arrow, false, Dir, BodyLoc);
	TestEqual(TEXT("Post-exposure hit returns to 1.0x"), DmgPlain, 20);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxTrainingPulseCycleAndRecoveryTest,
	"Calyx.Training.PulseCycleCooldownAndRecovery",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxTrainingPulseCycleAndRecoveryTest::RunTest(const FString& Parameters)
{
	FTrainingDummyCore Core;
	Core.InitializeFromWeaponData();

	const FVector Dir(-1.f, 0.f, 0.f);
	const FVector BodyLoc(0.f, 0.f, 116.f);

	// Hit at t = 10.0 -> 400 HP, WindingUp until 11.15.
	Core.ApplyHit(10.0, 100, false, ECalAction::Thrust3, false, Dir, BodyLoc);
	TestEqual(TEXT("Charge01 at windup start is 0.0"), FTrainingDummyCore::ComputeCharge01(Core.State, Core.Hp, Core.WindupEndTime, 10.0), 0.0f, 1e-4f);
	TestEqual(TEXT("Charge01 at midpoint is 0.5"), FTrainingDummyCore::ComputeCharge01(Core.State, Core.Hp, Core.WindupEndTime, 10.575), 0.5f, 1e-3f);

	// Step right before windup completion: no pulse yet.
	FTrainingStepResult Pre = Core.Step(11.10, 0.05f);
	TestFalse(TEXT("No early pulse"), Pre.bPulseFired);
	TestEqual(TEXT("Still winding up"), Core.State, ETrainingDummyState::WindingUp);

	// Step at windup completion: pulse fires ONCE, transitions to Engaged with 2.6s cooldown.
	FTrainingStepResult Fire = Core.Step(11.15, 0.05f);
	TestTrue(TEXT("Pulse fires at 11.15"), Fire.bPulseFired);
	TestTrue(TEXT("State changed on pulse"), Fire.bStateChanged);
	TestEqual(TEXT("LastPulseSerial incremented to 1"), Core.LastPulseSerial, 1u);
	TestEqual(TEXT("PulseAge is 0 at release"), FTrainingDummyCore::ComputeEventAge(Core.LastPulseSerial, Core.LastPulseTime, 11.15), 0.0f, 1e-4f);
	TestEqual(TEXT("State is Engaged after pulse"), Core.State, ETrainingDummyState::Engaged);
	TestEqual(TEXT("Charge01 resets to 0 after pulse"), FTrainingDummyCore::ComputeCharge01(Core.State, Core.Hp, Core.WindupEndTime, 11.15), 0.0f, 1e-4f);

	// Next tick does NOT repeat pulse.
	FTrainingStepResult After = Core.Step(11.20, 0.05f);
	TestFalse(TEXT("No repeated pulse on next tick"), After.bPulseFired);

	// Still on 2.6s cooldown at 13.70, starts next windup at 13.75.
	TestFalse(TEXT("Still cooling down at 13.70"), Core.Step(13.70, 0.05f).bStateChanged);
	TestEqual(TEXT("Still Engaged at 13.70"), Core.State, ETrainingDummyState::Engaged);
	TestTrue(TEXT("Next windup starts at 13.75"), Core.Step(13.75, 0.05f).bStateChanged);
	TestEqual(TEXT("WindingUp again at 13.75"), Core.State, ETrainingDummyState::WindingUp);

	// Second pulse fires at 14.90 -> cooldown until 17.50 -> third windup at 17.50 -> fires at 18.65.
	TestTrue(TEXT("Second pulse fires at 14.90"), Core.Step(14.90, 0.05f).bPulseFired);
	TestTrue(TEXT("Third windup starts at 17.50"), Core.Step(17.50, 0.05f).bStateChanged);
	TestTrue(TEXT("Third pulse fires at 18.65"), Core.Step(18.65, 0.05f).bPulseFired);
	TestEqual(TEXT("LastPulseSerial is 3"), Core.LastPulseSerial, 3u);

	// Disengages at t = 19.0 (9.0s after last hit at 10.0), starts 2.0s quiet heal delay (-> 21.0).
	FTrainingStepResult Disengage = Core.Step(19.0, 0.05f);
	TestTrue(TEXT("Disengages at 19.0"), Disengage.bStateChanged);
	TestEqual(TEXT("State is Idle after disengage"), Core.State, ETrainingDummyState::Idle);
	TestFalse(TEXT("Not quiet healing before 2.0s delay"), FTrainingDummyCore::IsQuietHealingAt(Core.State, Core.Hp, Core.MaxHp, Core.QuietHealStartTime, 20.95));
	Core.Step(20.95, 0.05f);
	TestEqual(TEXT("Hp still 400 before quiet delay finishes"), Core.Hp, 400);

	// At 21.05 (+0.05s past 21.0), heals 3 HP (60 HP/s).
	TestTrue(TEXT("Quiet healing active at 21.0"), FTrainingDummyCore::IsQuietHealingAt(Core.State, Core.Hp, Core.MaxHp, Core.QuietHealStartTime, 21.0));
	FTrainingStepResult Heal1 = Core.Step(21.05, 0.05f);
	TestTrue(TEXT("Healed on first quiet tick"), Heal1.bHealed);
	TestEqual(TEXT("Healed +3 HP to 403"), Core.Hp, 403);

	// Stepping 2.0s later heals all the way to MaxHp = 500 without overshooting.
	for (int32 i = 0; i < 40; ++i)
	{
		Core.Step(21.10 + i * 0.05, 0.05f);
	}
	TestEqual(TEXT("Quiet heal caps cleanly at MaxHp"), Core.Hp, 500);
	TestFalse(TEXT("Not quiet healing once at MaxHp"), FTrainingDummyCore::IsQuietHealingAt(Core.State, Core.Hp, Core.MaxHp, Core.QuietHealStartTime, 24.0));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxTrainingDownRespawnAndEpochTest,
	"Calyx.Training.DownRespawnEpochAndReset",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxTrainingDownRespawnAndEpochTest::RunTest(const FString& Parameters)
{
	FTrainingDummyCore Core;
	Core.InitializeFromWeaponData();

	const FVector Dir(-1.f, 0.f, 0.f);
	const FVector BodyLoc(0.f, 0.f, 116.f);

	// Expose first, then deal lethal overkill hit.
	Core.ApplyHit(10.0, 100, false, ECalAction::Frost, false, Dir, BodyLoc);
	TestEqual(TEXT("Epoch starts at 1"), Core.Epoch, 1u);
	const uint32 CapturedEpoch = Core.Epoch;

	// Remaining HP = 400; RawDamage 300 under 1.5x Exposed = 450 -> downs the dummy.
	const int32 LethalDmg = Core.ApplyHit(10.5, 300, true, ECalAction::Arrow, false, Dir, BodyLoc);
	TestEqual(TEXT("Lethal hit returns full post-exposed damage"), LethalDmg, 450);
	TestEqual(TEXT("Hp clamped to 0"), Core.Hp, 0);
	TestEqual(TEXT("State is Down"), Core.State, ETrainingDummyState::Down);
	TestTrue(TEXT("Downed flag recorded on hit feedback"), Core.LastHit.WasDowned());
	TestFalse(TEXT("Exposed cleared when downed"), FTrainingDummyCore::IsExposedAt(Core.State, Core.Hp, Core.ExposedEndTime, 10.5));

	// Repeated hits while Down are rejected (return 0, no HitId mutation, no timer reset).
	const uint32 HitIdAtDown = Core.LastHit.HitId;
	const double DownEndAtDown = Core.DownEndTime;
	TestEqual(TEXT("Hit while Down returns 0"), Core.ApplyHit(11.0, 50, true, ECalAction::Slam, true, Dir, BodyLoc), 0);
	TestEqual(TEXT("HitId unchanged while Down"), Core.LastHit.HitId, HitIdAtDown);
	TestEqual(TEXT("DownEndTime unchanged while Down"), Core.DownEndTime, DownEndAtDown, 1e-6);

	// Down01 stays 1.0 until final WakeSeconds (1.1s), then ramps smoothly to 0.
	// DownEndTime = 14.5 (10.5 + 4.0); wake ramp is [13.4 .. 14.5].
	TestEqual(TEXT("Down01 is 1.0 at t=12.0"), FTrainingDummyCore::ComputeDown01(Core.State, Core.Hp, Core.DownEndTime, 12.0), 1.0f, 1e-4f);
	TestEqual(TEXT("Down01 is 1.0 at t=13.4"), FTrainingDummyCore::ComputeDown01(Core.State, Core.Hp, Core.DownEndTime, 13.4), 1.0f, 1e-4f);
	TestEqual(TEXT("Down01 is 0.5 at t=13.95"), FTrainingDummyCore::ComputeDown01(Core.State, Core.Hp, Core.DownEndTime, 13.95), 0.5f, 1e-3f);

	// No pulse fires during downtime.
	TestFalse(TEXT("No pulse while Down"), Core.Step(13.0, 0.05f).bPulseFired);
	TestFalse(TEXT("Not respawned at 14.45"), Core.Step(14.45, 0.05f).bRespawned);

	// Respawns at t = 14.5 -> full HP, Idle, Epoch increments so delayed effects from CapturedEpoch abort.
	const FTrainingStepResult Respawn = Core.Step(14.5, 0.05f);
	TestTrue(TEXT("Respawned at 14.5"), Respawn.bRespawned);
	TestEqual(TEXT("Hp restored to 500"), Core.Hp, 500);
	TestEqual(TEXT("State restored to Idle"), Core.State, ETrainingDummyState::Idle);
	TestEqual(TEXT("Down01 is 0.0 once alive"), FTrainingDummyCore::ComputeDown01(Core.State, Core.Hp, Core.DownEndTime, 14.5), 0.0f, 1e-4f);
	TestNotEqual(TEXT("Epoch changed on respawn"), Core.Epoch, CapturedEpoch);
	TestEqual(TEXT("Epoch incremented to 2"), Core.Epoch, 2u);

	// Explicit Reset() restores HP and increments Epoch again.
	Core.ApplyHit(15.0, 50, false, ECalAction::Thrust1, false, Dir, BodyLoc);
	Core.Reset();
	TestEqual(TEXT("Reset restores HP to 500"), Core.Hp, 500);
	TestEqual(TEXT("Reset restores Idle"), Core.State, ETrainingDummyState::Idle);
	TestEqual(TEXT("Reset increments Epoch to 3"), Core.Epoch, 3u);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxTrainingPulseEligibilityTest,
	"Calyx.Training.PulseEligibilityAndClockSafety",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxTrainingPulseEligibilityTest::RunTest(const FString& Parameters)
{
	const FVector DummyGround(100.f, -200.f, 50.f);

	// Cylinder boundary checks (370 cm horizontal, 240 cm vertical).
	TestTrue(TEXT("At exact horizontal edge (370 cm)"), FTrainingDummyCore::IsPointInPulseCylinder(DummyGround, DummyGround + FVector(370.f, 0.f, 0.f)));
	TestFalse(TEXT("Just outside horizontal edge (371 cm)"), FTrainingDummyCore::IsPointInPulseCylinder(DummyGround, DummyGround + FVector(371.f, 0.f, 0.f)));
	TestTrue(TEXT("At exact upper height edge (+240 cm)"), FTrainingDummyCore::IsPointInPulseCylinder(DummyGround, DummyGround + FVector(100.f, 0.f, 240.f)));
	TestFalse(TEXT("Above height edge (+241 cm)"), FTrainingDummyCore::IsPointInPulseCylinder(DummyGround, DummyGround + FVector(100.f, 0.f, 241.f)));
	TestTrue(TEXT("At exact lower height edge (-240 cm)"), FTrainingDummyCore::IsPointInPulseCylinder(DummyGround, DummyGround + FVector(100.f, 0.f, -240.f)));
	TestFalse(TEXT("Below height edge (-241 cm)"), FTrainingDummyCore::IsPointInPulseCylinder(DummyGround, DummyGround + FVector(100.f, 0.f, -241.f)));

	// Eligibility predicate enforces every protection flag.
	const FVector InRange = DummyGround + FVector(200.f, 0.f, 0.f);
	TestTrue(TEXT("Eligible engaged hunter in range with LOS"), FTrainingDummyCore::CanHunterReceivePulse(true, false, true, false, false, true, DummyGround, InRange));
	TestFalse(TEXT("Invalid actor excluded"), FTrainingDummyCore::CanHunterReceivePulse(false, false, true, false, false, true, DummyGround, InRange));
	TestFalse(TEXT("Away/held guest excluded"), FTrainingDummyCore::CanHunterReceivePulse(true, true, true, false, false, true, DummyGround, InRange));
	TestFalse(TEXT("Cannot act (defeated) excluded"), FTrainingDummyCore::CanHunterReceivePulse(true, false, false, false, false, true, DummyGround, InRange));
	TestFalse(TEXT("Server invulnerable excluded"), FTrainingDummyCore::CanHunterReceivePulse(true, false, true, true, false, true, DummyGround, InRange));
	TestFalse(TEXT("Dodge i-frame evading excluded"), FTrainingDummyCore::CanHunterReceivePulse(true, false, true, false, true, true, DummyGround, InRange));
	TestFalse(TEXT("Blocked LOS excluded"), FTrainingDummyCore::CanHunterReceivePulse(true, false, true, false, false, false, DummyGround, InRange));

	// Event age safety under slight client clock skew vs unset events.
	TestTrue(TEXT("Unset event age is negative"), FTrainingDummyCore::ComputeEventAge(0u, 10.0, 10.5) < 0.f);
	TestEqual(TEXT("Slight negative client skew clamps to 0.0"), FTrainingDummyCore::ComputeEventAge(1u, 10.02, 10.0), 0.0f, 1e-5f);
	TestEqual(TEXT("Normal positive age preserved"), FTrainingDummyCore::ComputeEventAge(1u, 10.0, 10.35), 0.35f, 1e-4f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
