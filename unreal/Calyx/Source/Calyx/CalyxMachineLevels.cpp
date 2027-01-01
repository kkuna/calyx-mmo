#include "CalyxMachineLevels.h"
#include "BellowBull.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxGear.h"
#include "CalyxProfileComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HuntPlayerComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ReachMachine.h"
#include "ScrapHound.h"

namespace
{
#if WITH_EDITOR
// -CalyxSeekerLevels=3,7 gives the Seekers of a check a level each, by seat. A saved one is measured by it too, and keeps its own gear and level.
int32 CheckLevel(int32 Seat)
{
	static const TArray<int32> Levels = []
	{
		TArray<int32> Out;
		FString Text;
		FParse::Value(FCommandLine::Get(), TEXT("CalyxSeekerLevels="), Text, false);
		TArray<FString> Each;
		Text.ParseIntoArray(Each, TEXT(","));
		for (const FString& One : Each) Out.Add(FMath::Clamp(FCString::Atoi(*One), 0, CalyxGear::MaxLevel));
		return Out;
	}();
	return Levels.IsValidIndex(Seat) ? Levels[Seat] : 0;
}
#endif

// The row of the gap table that an override stands in for.
constexpr int32 ChangedGap = 2;

// Unset means the file's table.
TOptional<FCalGapRule> GGapRule;
FCalLevelGap GGapRow;
TWeakObjectPtr<const UWorld> GGapWorld;

void ForgetGap()
{
	GGapRule.Reset();
	GGapWorld.Reset();
}

/** An override must not outlive the map it was set on. */
void WatchGapWorld()
{
	static bool bWatching = false;
	if (bWatching) return;
	bWatching = true;
	FWorldDelegates::OnWorldCleanup.AddLambda([](UWorld* World, bool, bool)
	{
		if (!GGapRule.IsSet() || (GGapWorld.IsValid() && GGapWorld.Get() != World)) return;
		if (World && World->IsGameWorld()) ForgetGap();
	});
}

void Scale(int32& Damage, float By)
{
	if (Damage > 0) Damage = CalyxMachines::ScaleByGap(Damage, By);
}

void Fit(FCalMachineAttack& Attack, float Damage, float Size)
{
	Scale(Attack.Damage, Damage);
	Scale(Attack.BrokenDamage, Damage);
	for (float* Range : { &Attack.EngageRangeCm, &Attack.ReachCm, &Attack.BrokenEngageRangeCm, &Attack.BrokenReachCm }) *Range *= Size;
}
}

namespace CalyxMachines
{
float GrowthScale(float PerLevel, int32 OwnLevel, int32 Level)
{
	return Level == OwnLevel ? 1.f : (1.f + PerLevel * (Level - 1)) / (1.f + PerLevel * (OwnLevel - 1));
}

FCalMachine Resolve(ECalMachine Kind, int32 Level, ECalTier InTier, float RadiusCm, float ReturnSec, float HealthShare)
{
	FCalMachine Out = Get(Kind);
	const FCalTier& Change = Tier(InTier);
	const int32 OwnLevel = Out.Level;
	if (Level > 0) Out.Level = FMath::Min(Level, Growth().MaxLevel);

	const float Grown = GrowthScale(Growth().HealthPerLevel, OwnLevel, Out.Level);
	const float Damage = GrowthScale(Growth().DamagePerLevel, OwnLevel, Out.Level) * Change.Damage;
	const float Pool = Grown * HealthShare * Change.Health;
	Scale(Out.SoloHp, Pool);
	for (int32* Extra : { &Out.Scaling.HpPerExtraPlayer, &Out.Scaling.HpPerGroupPlayer }) Scale(*Extra, Pool * Change.ExtraHealth);
	Fit(Out.Primary, Damage, Change.Size);
	Fit(Out.Secondary, Damage, Change.Size);

	Out.Size = Change.Size;
	Out.FuelDamage = Grown * HealthShare;
	Out.MinStandoffCm *= Change.Size;
	Out.DetectRadiusCm *= Change.Detect;
	if (Change.bNeverFlees) Out.bFleeWhenDegraded = false;
	if (Change.ReturnSec > 0.f) Out.ResetDelaySec = Change.ReturnSec;
	if (ReturnSec > 0.f) Out.ResetDelaySec = ReturnSec;
	if (RadiusCm > 0.f)
	{
		Out.LeashRadiusCm += RadiusCm - Out.ArenaRadiusCm;
		Out.ArenaRadiusCm = RadiusCm;
	}
	return Out;
}

float PackShare(ECalMachine Kind, int32 Count)
{
	return Count >= 3 ? Get(Kind).PackHealth : 1.f;
}

int32 ScaleMaxHp(const FCalMachine& Machine, int32 PlayerCount)
{
	const int32 N = FMath::Clamp(PlayerCount, 1, Machine.Scaling.MaxPlayers);
	return Machine.SoloHp + (N - 1) * Machine.Scaling.HpPerExtraPlayer + FMath::Max(0, N - 2) * Machine.Scaling.HpPerGroupPlayer;
}

const FCalLevelGap& GapFor(int32 MachineLevel, int32 SeekerLevel)
{
	const TConstArrayView<FCalLevelGap> Rows = LevelGaps();
	if (MachineLevel <= 0 || SeekerLevel <= 0) return Rows[0];
	const int32 Gap = FMath::Clamp(MachineLevel - SeekerLevel, 0, Rows.Num() - 1);
	if (GGapRule.IsSet())
	{
		if (!GGapRule->bOn) return Rows[0];
		if (Gap == ChangedGap) return GGapRow;
	}
	return Rows[Gap];
}

FCalGapRule FileGapRule()
{
	const FCalLevelGap& Row = LevelGaps()[ChangedGap];
	FCalGapRule Rule;
	Rule.Dealt = Row.PlayerDamage;
	Rule.Taken = Row.MachineDamage;
	return Rule;
}

FCalGapRule GapRule()
{
	return GGapRule.IsSet() ? GGapRule.GetValue() : FileGapRule();
}

void SetLocalGap(const FCalGapRule& Rule)
{
	const FCalGapRule File = FileGapRule();
	FCalGapRule Next = Rule;
	Next.Dealt = FMath::IsFinite(Rule.Dealt) ? FMath::Clamp(Rule.Dealt, 0.f, 1.f) : File.Dealt;
	Next.Taken = FMath::IsFinite(Rule.Taken) ? FMath::Clamp(Rule.Taken, 1.f, 10.f) : File.Taken;
	if (Next == File) return ForgetGap();
	WatchGapWorld();
	GGapRow = LevelGaps()[ChangedGap];
	GGapRow.PlayerDamage = GGapRow.Status = Next.Dealt;
	GGapRow.MachineDamage = Next.Taken;
	GGapRule = Next;
}

bool ServerOverrideGap(UWorld& World, const FCalGapRule& Rule)
{
	check(IsInGameThread());
	if (World.GetNetMode() == NM_Client) return false;
	SetLocalGap(Rule);
	const FCalGapRule Now = GapRule();
	if (GGapRule.IsSet()) GGapWorld = &World;
	for (TActorIterator<ACalyxCharacter> It(&World); It; ++It)
	{
		if (!It->Hunt || It->Hunt->GapRule == Now) continue;
		It->Hunt->GapRule = Now;
		It->ForceNetUpdate();
	}
	UE_LOG(LogCalyx, Display, TEXT("Level gap %s: %s, two levels up x%.2f dealt and x%.2f taken"),
		GGapRule.IsSet() ? TEXT("overridden") : TEXT("back to the machine file"), Now.bOn ? TEXT("on") : TEXT("off"), Now.Dealt, Now.Taken);
	return true;
}

bool ServerClearGap(UWorld& World)
{
	return ServerOverrideGap(World, FileGapRule());
}

int32 ScaleByGap(int32 Damage, float By)
{
	if (Damage <= 0 || By == 1.f) return Damage;
	return FMath::Max(1, FMath::RoundToInt(static_cast<float>(Damage) * By));
}

int32 SeekerLevel(const ACalyxCharacter* Seeker)
{
	if (!IsValid(Seeker)) return 0;
#if WITH_EDITOR
	if (const int32 Given = CheckLevel(Seeker->Seat)) return Given;
#endif
	return Seeker->Profile && Seeker->Profile->Playing() ? CalyxGear::Level(Seeker->Profile->Progress().XP) : 0;
}

int32 LevelOf(const AActor* Machine)
{
	if (const AScrapHound* Hound = Cast<AScrapHound>(Machine)) return Hound->Level();
	if (const AReachMachine* Animal = Cast<AReachMachine>(Machine)) return Animal->Level();
	if (const ABellowBull* Bull = Cast<ABellowBull>(Machine)) return Bull->Level();
	return 0;
}

const FCalLevelGap& GapBetween(const AActor* Machine, const ACalyxCharacter* Seeker)
{
	return GapFor(LevelOf(Machine), SeekerLevel(Seeker));
}
}
