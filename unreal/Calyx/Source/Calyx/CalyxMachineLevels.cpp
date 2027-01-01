#include "CalyxMachineLevels.h"
#include "CalyxCharacter.h"
#include "CalyxGear.h"
#include "CalyxProfileComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ReachMachine.h"
#include "ScrapHound.h"

namespace
{
#if WITH_EDITOR
// -CalyxSeekerLevels=3,7 gives the unsaved Seekers of a check a level each, by seat.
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

FCalMachine Resolve(ECalMachine Kind, int32 Level, ECalTier InTier, float RadiusCm, float ReturnSec)
{
	FCalMachine Out = Get(Kind);
	const FCalTier& Change = Tier(InTier);
	const int32 OwnLevel = Out.Level;
	if (Level > 0) Out.Level = FMath::Min(Level, Growth().MaxLevel);

	const float Health = GrowthScale(Growth().HealthPerLevel, OwnLevel, Out.Level);
	const float Damage = GrowthScale(Growth().DamagePerLevel, OwnLevel, Out.Level) * Change.Damage;
	for (int32* Pool : { &Out.SoloHp, &Out.Scaling.HpPerExtraPlayer, &Out.Scaling.HpPerGroupPlayer }) Scale(*Pool, Health * Change.Health);
	Fit(Out.Primary, Damage, Change.Size);
	Fit(Out.Secondary, Damage, Change.Size);

	Out.Size = Change.Size;
	Out.FuelDamage = Health;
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

int32 ScaleMaxHp(const FCalMachine& Machine, int32 PlayerCount)
{
	const int32 N = FMath::Clamp(PlayerCount, 1, Machine.Scaling.MaxPlayers);
	return Machine.SoloHp + (N - 1) * Machine.Scaling.HpPerExtraPlayer + FMath::Max(0, N - 2) * Machine.Scaling.HpPerGroupPlayer;
}

const FCalLevelGap& GapFor(int32 MachineLevel, int32 SeekerLevel)
{
	const TConstArrayView<FCalLevelGap> Rows = LevelGaps();
	if (MachineLevel <= 0 || SeekerLevel <= 0) return Rows[0];
	return Rows[FMath::Clamp(MachineLevel - SeekerLevel, 0, Rows.Num() - 1)];
}

int32 ScaleByGap(int32 Damage, float By)
{
	if (Damage <= 0 || By == 1.f) return Damage;
	return FMath::Max(1, FMath::RoundToInt(static_cast<float>(Damage) * By));
}

int32 SeekerLevel(const ACalyxCharacter* Seeker)
{
	if (!IsValid(Seeker)) return 0;
	if (Seeker->Profile && Seeker->Profile->Playing()) return CalyxGear::Level(Seeker->Profile->Progress().XP);
#if WITH_EDITOR
	return CheckLevel(Seeker->Seat);
#else
	return 0;
#endif
}

int32 LevelOf(const AActor* Machine)
{
	if (const AScrapHound* Hound = Cast<AScrapHound>(Machine)) return Hound->Level();
	if (const AReachMachine* Animal = Cast<AReachMachine>(Machine)) return Animal->Level();
	return 0;
}

const FCalLevelGap& GapBetween(const AActor* Machine, const ACalyxCharacter* Seeker)
{
	return GapFor(LevelOf(Machine), SeekerLevel(Seeker));
}
}
