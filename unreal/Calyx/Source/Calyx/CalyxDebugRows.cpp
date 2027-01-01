// Every row of the debug menu. Adding one is a few lines here: see unreal/design/debug-menu.md.
#include "CalyxDebugRegistry.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxDebugComponent.h"
#include "CalyxDebugPlaces.h"
#include "CalyxDebugProfile.h"
#include "CalyxGear.h"
#include "CalyxMachineLevels.h"
#include "CalyxPacing.h"
#include "CalyxProfileComponent.h"
#include "CalyxRescue.h"
#include "CalyxWorld.h"
#include "Components/CapsuleComponent.h"
#include "HuntPlayerComponent.h"
#include "SunreachCamp.h"

namespace
{
using ETab = ECalDebugTab;
using EKind = ECalDebugKind;

const FCalProgress* Saved(const UCalyxDebugComponent& Debug)
{
	const ACalyxCharacter* Who = Debug.Seeker();
	return Who && Who->Profile && Who->Profile->Playing() ? &Who->Profile->Progress() : nullptr;
}

/** A row that changes the saved Seeker through the one audited path. */
TFunction<void(const FCalDebugCall&)> Saves(FName Row, TFunction<bool(FCalProgress&, const FCalDebugCall&, FString&, FString&)> Work)
{
	return [Row, Work](const FCalDebugCall& Call)
	{
		FCalyxDebugAccess::Change(*Call.Seeker.Profile, Row, [Work, Call](FCalProgress& State, FString& Error, FString& Done) { return Work(State, Call, Error, Done); }, Call.Done);
	};
}

TFunction<void(const FCalDebugCall&)> Adds(FName Row, bool (*Change)(FCalProgress&, int32, FString&, FString&))
{
	return Saves(Row, [Change](FCalProgress& State, const FCalDebugCall& Call, FString& Error, FString& Done) { return Change(State, Call.Whole(), Error, Done); });
}

void CharacterRows(FCalyxDebugRegistry& Menu)
{
	constexpr ETab Tab = ETab::Character;
	Menu.Add(Tab, TEXT("Progress"), TEXT("character.level"), TEXT("Level"), EKind::Number)
		.Range(1, CalyxGear::MaxLevel, 1, 1).Says(TEXT("Set"))
		.Help(TEXT("The start of that level. Going down takes off gear that needs more, and nothing is lost."))
		.Reads([](const UCalyxDebugComponent& Debug) { const FCalProgress* P = Saved(Debug); return P ? float(CalyxGear::Level(P->XP)) : 1.f; })
		.Does(Adds(TEXT("character.level"), &CalyxDebugChanges::SetLevel));
	Menu.Add(Tab, TEXT("Progress"), TEXT("character.xp"), TEXT("Experience"), EKind::Number)
		.Range(100, 20000, 100, 500).Says(TEXT("Add")).Help(TEXT("Paid like a kill, up to the start of the highest level."))
		.Does([](const FCalDebugCall& Call) { FCalyxDebugAccess::Gain(*Call.Seeker.Profile, TEXT("character.xp"), Call.Whole(), Call.Done); });
	Menu.Add(Tab, TEXT("Progress"), TEXT("character.shards"), TEXT("Shards"), EKind::Number)
		.Range(50, 10000, 50, 500).Says(TEXT("Add")).Help(TEXT("Shown as \"Debug menu\" in the shard report."))
		.Does(Adds(TEXT("character.shards"), &CalyxDebugChanges::AddShards));
	Menu.Add(Tab, TEXT("Progress"), TEXT("character.salvage"), TEXT("Salvage"), EKind::Number)
		.Range(5, 500, 5, 25).Says(TEXT("Add"))
		.Does(Adds(TEXT("character.salvage"), &CalyxDebugChanges::AddSalvage));
	Menu.Add(Tab, TEXT("Progress"), TEXT("character.sunleaf"), TEXT("Sunleaf"), EKind::Number)
		.Range(1, CalyxGear::MaxSunleaf, 1, 10).Says(TEXT("Add")).Help(TEXT("As many as you still have room for."))
		.Does(Adds(TEXT("character.sunleaf"), &CalyxDebugChanges::AddSunleaf));

	TArray<FString> Kinds, Qualities;
	for (const ECalItem Kind : CalyxDebugChanges::Gear()) Kinds.Add(CalyxGear::Info(Kind).Name);
	for (int32 I = 0; I < int32(ECalRarity::Count); ++I) Qualities.Add(CalyxGear::QualityName(ECalRarity(I)));
	Menu.Add(Tab, TEXT("Gear"), TEXT("character.gear-kind"), TEXT("Piece"), EKind::Choice).Of(MoveTemp(Kinds)).Help(TEXT("What \"Give this piece\" makes."));
	Menu.Add(Tab, TEXT("Gear"), TEXT("character.gear-quality"), TEXT("Quality"), EKind::Choice).Of(MoveTemp(Qualities), int32(ECalRarity::Epic));
	Menu.Add(Tab, TEXT("Gear"), TEXT("character.gear-level"), TEXT("Item level"), EKind::Number).Range(1, CalyxGear::MaxItemLevel, 1, 10);
	Menu.Add(Tab, TEXT("Gear"), TEXT("character.give-gear"), TEXT("Give this piece")).Says(TEXT("Give"))
		.Help(TEXT("Rolled with the same dice a wreck uses, so the bonus stats differ each time."))
		.Does(Saves(TEXT("character.give-gear"), [](FCalProgress& State, const FCalDebugCall& Call, FString& Error, FString& Done)
		{
			FRandomStream Dice(FMath::Rand());
			const TArray<ECalItem>& All = CalyxDebugChanges::Gear();
			const int32 Kind = FMath::RoundToInt(Call.Debug.Value(TEXT("character.gear-kind")));
			return CalyxDebugChanges::GiveGear(State, All.IsValidIndex(Kind) ? All[Kind] : ECalItem::None, FMath::RoundToInt(Call.Debug.Value(TEXT("character.gear-level"))),
				ECalRarity(FMath::RoundToInt(Call.Debug.Value(TEXT("character.gear-quality")))), Dice, Error, Done);
		}));
	Menu.Add(Tab, TEXT("Gear"), TEXT("character.weapons"), TEXT("Every weapon")).Says(TEXT("Give")).Help(TEXT("A plain one of each kind you do not own."))
		.Does(Saves(TEXT("character.weapons"), [](FCalProgress& State, const FCalDebugCall&, FString& Error, FString& Done) { return CalyxDebugChanges::GiveWeapons(State, Error, Done); }));

	Menu.Add(Tab, TEXT("In a fight"), TEXT("character.refill"), TEXT("Health and stamina")).Says(TEXT("Refill")).Help(TEXT("Also gets you up when you are down."))
		.Does([](const FCalDebugCall& Call)
		{
			UHuntPlayerComponent& Hunt = *Call.Seeker.Hunt;
			const bool bDown = Hunt.IsDefeated();
			if (bDown) Hunt.ServerRespawn();
			Hunt.Hp = UHuntPlayerComponent::MaxHp;
			FCalyxDebugAccess::Refill(*Call.Seeker.Combat, true, true);
			Call.Seeker.ForceNetUpdate();
			Call.Ok(bDown ? TEXT("You are up again, somewhere safe") : TEXT("Health and stamina are full"));
		});
	Menu.Add(Tab, TEXT("In a fight"), TEXT("character.no-damage"), TEXT("No damage taken"), EKind::Toggle).Marks(TEXT("No damage")).Help(TEXT("Machines still attack. Nothing takes health away."));
	Menu.Add(Tab, TEXT("In a fight"), TEXT("character.stamina"), TEXT("Unlimited stamina"), EKind::Toggle).Marks(TEXT("Stamina"));
	Menu.Add(Tab, TEXT("In a fight"), TEXT("character.cooldowns"), TEXT("No cooldowns"), EKind::Toggle).Marks(TEXT("No cooldowns")).Help(TEXT("Neither a skill's own nor the one all four share."));
	Menu.Add(Tab, TEXT("In a fight"), TEXT("character.damage"), TEXT("Damage you deal"), EKind::Choice).Of({ TEXT("x1"), TEXT("x2"), TEXT("x5"), TEXT("x20") }).Marks(TEXT("Damage"))
		.Help(TEXT("Spear, bow, maul and staffs, and what they set on fire."));
}

void WorldRows(FCalyxDebugRegistry& Menu)
{
	constexpr ETab Tab = ETab::World;
	Menu.Add(Tab, TEXT("Getting about"), TEXT("world.fast"), TEXT("Move three times as fast"), EKind::Toggle).Marks(TEXT("Fast")).Help(TEXT("Jogging and sprinting. Dodges and lunges keep their length."));
	for (const FCalDebugPlace& Place : CalyxDebugPlaces())
	{
		Menu.Add(Tab, Place.Region, Place.Id, Place.Name).Says(TEXT("Go")).Help(Place.Note)
			.Does([&Place](const FCalDebugCall& Call)
			{
				FString Error;
				bool bThere = false;
				switch (Place.Arrival)
				{
				case FCalDebugPlace::EArrival::Town:
					for (int32 I = 0; I < SunreachArrivals && !bThere; ++I) bThere = Call.Debug.TravelTo(SunreachCampSpawn(Call.Seeker.Seat + I), Error);
					break;
				case FCalDebugPlace::EArrival::Arena:
				{
					const FVector Alcove = CalyxRescue::FoundryCenter + FVector(CalyxRescue::FoundryAlcoveOffset, Call.Seeker.GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 4.);
					for (const double Aside : { 0., 120., -120., 240., -240. })
						if (!bThere) bThere = Call.Debug.TravelTo(FTransform(FRotator::ZeroRotator, Alcove + FVector(0, Aside, 0)), Error);
					break;
				}
				default: bThere = Call.Debug.Travel(Place.At(), Error); break;
				}
				if (bThere) Call.Ok(FString(TEXT("You are at ")) + Place.Name);
				else Call.Fail(Error);
			});
	}
}

void MachineRows(FCalyxDebugRegistry& Menu)
{
	constexpr ETab Tab = ETab::Machines;
	TArray<FString> Kinds, Tiers;
	for (int32 I = 0; I < CalyxMachines::MachineCount; ++I) Kinds.Add(CalyxMachines::Get(ECalMachine(I)).Name);
	for (int32 I = 0; I < CalyxMachines::TierCount; ++I) Tiers.Add(CalyxMachines::Tier(ECalTier(I)).Name);
	if (Tiers[0].IsEmpty()) Tiers[0] = TEXT("Ordinary");
	Menu.Add(Tab, TEXT("Put one in front of you"), TEXT("machines.kind"), TEXT("Kind"), EKind::Choice).Of(MoveTemp(Kinds));
	Menu.Add(Tab, TEXT("Put one in front of you"), TEXT("machines.spawn-level"), TEXT("Level"), EKind::Number).Range(1, CalyxMachines::Growth().MaxLevel, 1, 5)
		.Help(TEXT("The gap to your own level decides how hard it hits and what your hits do."));
	Menu.Add(Tab, TEXT("Put one in front of you"), TEXT("machines.tier"), TEXT("Rank"), EKind::Choice).Of(MoveTemp(Tiers));
	Menu.Add(Tab, TEXT("Put one in front of you"), TEXT("machines.spawn"), TEXT("Spawn it")).Says(TEXT("Spawn"))
		.Help(TEXT("Seven metres ahead. It comes back after a while when you bring it down, like any other, until you remove it."))
		.Does([](const FCalDebugCall& Call)
		{
			FString Error;
			UCalyxDebugSubsystem* World = UCalyxDebugSubsystem::Get(Call.Debug);
			const int32 Level = FMath::RoundToInt(Call.Debug.Value(TEXT("machines.spawn-level")));
			const AActor* Made = World ? World->SpawnMachine(Call.Seeker, FMath::RoundToInt(Call.Debug.Value(TEXT("machines.kind"))), Level,
				FMath::RoundToInt(Call.Debug.Value(TEXT("machines.tier"))), Error) : nullptr;
			if (Made) Call.Ok(FString::Printf(TEXT("A level %d %s is in front of you"), CalyxMachines::LevelOf(Made),
				CalyxMachines::Get(ECalMachine(FMath::RoundToInt(Call.Debug.Value(TEXT("machines.kind"))))).Name));
			else Call.Fail(Error);
		});

	Menu.Add(Tab, TEXT("All of them"), TEXT("machines.labels"), TEXT("Show level, health and state"), EKind::Toggle).Marks(TEXT("Labels")).Help(TEXT("Above every machine within 150 metres. Only you see it."));
	Menu.Add(Tab, TEXT("All of them"), TEXT("machines.frozen"), TEXT("Freeze"), EKind::Toggle).Marks(TEXT("Machines frozen")).Help(TEXT("They stand where they are, for everybody. They can still be hurt."))
		.Reads([](const UCalyxDebugComponent& Debug) { const UCalyxDebugSubsystem* World = UCalyxDebugSubsystem::Get(Debug); return World && World->IsFrozen() ? 1.f : 0.f; })
		.Does([](const FCalDebugCall& Call)
		{
			UCalyxDebugSubsystem* World = UCalyxDebugSubsystem::Get(Call.Debug);
			if (!World) return Call.Fail(TEXT("There is no world to freeze."));
			World->Freeze(Call.Value != 0.f);
			Call.Ok(World->IsFrozen() ? TEXT("Every machine stands still") : TEXT("The machines move again"));
		});
	Menu.Add(Tab, TEXT("All of them"), TEXT("machines.reset"), TEXT("Back to how they started")).Says(TEXT("Reset")).Help(TEXT("Full health, whole parts, back at their own place. Also brings back any that are down."))
		.Does([](const FCalDebugCall& Call)
		{
			UCalyxDebugSubsystem* World = UCalyxDebugSubsystem::Get(Call.Debug);
			if (!World) return Call.Fail(TEXT("There is no world to reset."));
			Call.Ok(FString::Printf(TEXT("%d machines are as they were"), World->ResetMachines()));
		});
	Menu.Add(Tab, TEXT("All of them"), TEXT("machines.remove"), TEXT("Remove those within 40 metres")).Says(TEXT("Remove"))
		.Help(TEXT("One that belongs to the valley stays away until the server starts again. The Bellow-Bull is left alone."))
		.Does([](const FCalDebugCall& Call)
		{
			UCalyxDebugSubsystem* World = UCalyxDebugSubsystem::Get(Call.Debug);
			const int32 Gone = World ? World->RemoveMachines(Call.Seeker.GetActorLocation(), 4000.f) : 0;
			if (Gone > 0) Call.Ok(FString::Printf(TEXT("%d removed"), Gone));
			else Call.Fail(TEXT("There is no machine within 40 metres."));
		});
}

/** One number of the fight's pace. It reads the rules in force and changes them for everybody on this server. */
void Pace(FCalyxDebugRegistry& Menu, const TCHAR* Section, const TCHAR* Id, const TCHAR* Label, float FCalPacing::* Member, float Min, float Max, float Step, const TCHAR* Unit, const TCHAR* Note)
{
	FCalDebugAction& Row = Menu.Add(ECalDebugTab::Combat, Section, Id, Label, EKind::Number);
	const FString Name = Label;
	Row.Range(Min, Max, Step, CalyxPacing::Defaults().*Member, Unit).Help(Note)
		.Reads([Member](const UCalyxDebugComponent&) { return CalyxPacing::Get().*Member; })
		.Does([Member, Name, Unit](const FCalDebugCall& Call)
		{
			FCalPacing Rules = CalyxPacing::Get();
			Rules.*Member = Call.Value;
			if (!CalyxPacing::ServerOverride(*Call.Player.GetWorld(), Rules)) return Call.Fail(TEXT("The server did not take that number."));
			Call.Ok(FString::Printf(TEXT("%s is now %.2f%s, %.2f in the file"), *Name, CalyxPacing::Get().*Member, Unit, CalyxPacing::Defaults().*Member));
		});
}

/** One number of the level-gap table, for a machine two levels up. */
void GapNumber(FCalyxDebugRegistry& Menu, const TCHAR* Section, const TCHAR* Id, const TCHAR* Label, float FCalGapRule::* Member, float Min, float Max, const TCHAR* Note)
{
	const FString Name = Label;
	Menu.Add(ECalDebugTab::Combat, Section, Id, Label, EKind::Number).Range(Min, Max, .05f, CalyxMachines::FileGapRule().*Member, TEXT("x")).Help(Note)
		.Reads([Member](const UCalyxDebugComponent&) { return CalyxMachines::GapRule().*Member; })
		.Does([Member, Name](const FCalDebugCall& Call)
		{
			FCalGapRule Rule = CalyxMachines::GapRule();
			Rule.*Member = Call.Value;
			if (!CalyxMachines::ServerOverrideGap(*Call.Player.GetWorld(), Rule)) return Call.Fail(TEXT("The server did not take that number."));
			Call.Ok(FString::Printf(TEXT("%s is now %.2fx, %.2f in the file"), *Name, CalyxMachines::GapRule().*Member, CalyxMachines::FileGapRule().*Member));
		});
}

void CombatRows(FCalyxDebugRegistry& Menu)
{
	constexpr ETab Tab = ETab::Combat;
	Menu.Add(Tab, TEXT("Files"), TEXT("combat.file-numbers"), TEXT("Back to the file's numbers")).Says(TEXT("Restore")).Marks(TEXT("Combat numbers"))
		.Help(TEXT("Undoes everything below. Nothing here is written to a file: note down what you like."))
		.Reads([](const UCalyxDebugComponent&) { return CalyxPacing::Get() != CalyxPacing::Defaults() || CalyxMachines::GapRule() != CalyxMachines::FileGapRule() ? 1.f : 0.f; })
		.Does([](const FCalDebugCall& Call)
		{
			UWorld& World = *Call.Player.GetWorld();
			if (CalyxPacing::ServerClearOverride(World) && CalyxMachines::ServerClearGap(World)) Call.Ok(TEXT("The numbers are the file's again"));
			else Call.Fail(TEXT("The server did not put them back."));
		});

	const TCHAR* Pressing = TEXT("Pace");
	Pace(Menu, Pressing, TEXT("combat.skill-gap"), TEXT("Shared skill cooldown"), &FCalPacing::SharedCooldownSec, 0, 5, .1f, TEXT(" s"), TEXT("How long one skill or a swap locks all four skills. Gear never shortens it."));
	Pace(Menu, Pressing, TEXT("combat.attack-time"), TEXT("Attack time"), &FCalPacing::AttackTimeScale, .5f, 3, .05f, TEXT("x"), TEXT("Stretches every attack, draw, charge and cast. 2 is half as fast."));
	Pace(Menu, Pressing, TEXT("combat.kept-press"), TEXT("Early press kept for"), &FCalPacing::KeptPressSec, 0, .6f, .02f, TEXT(" s"), TEXT("A press this long before an attack ends starts the next one."));
	const TCHAR* Bow = TEXT("Bow");
	Pace(Menu, Bow, TEXT("combat.draw-time"), TEXT("Full draw"), &FCalPacing::FullDrawSec, .2f, 3, .05f, TEXT(" s"), TEXT("Before attack time stretches it."));
	Pace(Menu, Bow, TEXT("combat.snap-draw"), TEXT("Earliest release"), &FCalPacing::SnapDrawAt, .1f, 1, .05f, TEXT(""), TEXT("The share of a draw at which an arrow can first leave."));
	Pace(Menu, Bow, TEXT("combat.steady-draw"), TEXT("Draw, standing still"), &FCalPacing::SteadyDrawTimeScale, .25f, 1, .05f, TEXT("x"), TEXT(""));
	const TCHAR* Feet = TEXT("Walking speed that is left");
	Pace(Menu, Feet, TEXT("combat.move-melee"), TEXT("While striking"), &FCalPacing::MeleeMoveShare, 0, 1, .05f, TEXT("x"), TEXT("Spear and maul."));
	Pace(Menu, Feet, TEXT("combat.move-cast"), TEXT("While casting"), &FCalPacing::CastMoveShare, 0, 1, .05f, TEXT("x"), TEXT("Skills and staff bolts."));
	Pace(Menu, Feet, TEXT("combat.move-drawn"), TEXT("With the bow drawn"), &FCalPacing::DrawnMoveShare, 0, 1, .05f, TEXT("x"), TEXT(""));
	Pace(Menu, Feet, TEXT("combat.move-charge"), TEXT("While charging"), &FCalPacing::ChargingMoveShare, 0, 1, .05f, TEXT("x"), TEXT("A maul smash or a Pulse lob."));
	Pace(Menu, Feet, TEXT("combat.move-beam"), TEXT("While healing"), &FCalPacing::HealBeamMoveShare, 0, 1, .05f, TEXT("x"), TEXT("The Mender's beam."));

	const TCHAR* Gap = TEXT("Level gap");
	Menu.Add(Tab, Gap, TEXT("combat.gap-on"), TEXT("Level gap counts"), EKind::Toggle).Range(0, 1, 1, 1)
		.Help(TEXT("Off, every machine fights as if it were of your own level, whatever its plate says."))
		.Reads([](const UCalyxDebugComponent&) { return CalyxMachines::GapRule().bOn ? 1.f : 0.f; })
		.Does([](const FCalDebugCall& Call)
		{
			FCalGapRule Rule = CalyxMachines::GapRule();
			Rule.bOn = Call.Value != 0.f;
			if (!CalyxMachines::ServerOverrideGap(*Call.Player.GetWorld(), Rule)) return Call.Fail(TEXT("The server did not take that."));
			Call.Ok(Rule.bOn ? TEXT("The level gap counts") : TEXT("The level gap does not count"));
		});
	GapNumber(Menu, Gap, TEXT("combat.gap-dealt"), TEXT("Your damage, machine 2 levels up"), &FCalGapRule::Dealt, 0, 1, TEXT("Also what you do to its parts, and frost, shock and fire. The other levels keep the file's numbers."));
	GapNumber(Menu, Gap, TEXT("combat.gap-taken"), TEXT("Its damage, 2 levels up"), &FCalGapRule::Taken, 1, 4, TEXT("What you take from it. The other levels keep the file's numbers."));
}

void TownRows(FCalyxDebugRegistry& Menu)
{
	constexpr ETab Tab = ETab::Town;
	Menu.Add(Tab, TEXT("Your job"), TEXT("town.finish-step"), TEXT("Finish the current step")).Says(TEXT("Finish")).Help(TEXT("The first open step of your pinned job. Turn the job in yourself, so that its reward is paid as usual."))
		.Does(Saves(TEXT("town.finish-step"), [](FCalProgress& State, const FCalDebugCall&, FString& Error, FString& Done) { return CalyxDebugChanges::FinishStep(State, Error, Done); }));
	Menu.Add(Tab, TEXT("Your job"), TEXT("town.reset-job"), TEXT("Start the job again")).Says(TEXT("Reset")).Help(TEXT("Every step of your pinned job back to nothing."))
		.Does(Saves(TEXT("town.reset-job"), [](FCalProgress& State, const FCalDebugCall&, FString& Error, FString& Done) { return CalyxDebugChanges::ResetJob(State, Error, Done); }));
	Menu.Add(Tab, TEXT("Sunreach"), TEXT("town.reset-town"), TEXT("Town project back to nothing")).Says(TEXT("Reset")).Help(TEXT("For everybody in this save. Nobody gets back what they gave."))
		.Does([](const FCalDebugCall& Call) { FCalyxDebugAccess::ResetTown(*Call.Seeker.Profile, TEXT("town.reset-town"), Call.Done); });
}
}

void AddCalyxDebugRows(FCalyxDebugRegistry& Menu)
{
	CharacterRows(Menu);
	WorldRows(Menu);
	MachineRows(Menu);
	CombatRows(Menu);
	TownRows(Menu);
}
