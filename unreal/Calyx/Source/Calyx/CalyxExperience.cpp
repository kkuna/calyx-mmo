#include "CalyxExperience.h"

#include "CalyxCraft.h"
#include "CalyxGear.h"
#include "CalyxJobs.h"
#include "CalyxMachineData.h"

namespace
{
constexpr float PerPart = 0.1f;
constexpr int32 MaxPaidParts = 3;
constexpr int32 FirstRecipeKills = 2, LandmarkKills = 2, RelayKills = 3;
constexpr float SmallWork = 0.1f, Gathering = 0.05f; // of a kill

// Rows from "2 or more above" down to "5 or more below".
constexpr float GapScales[] = { 1.2f, 1.1f, 1.f, 1.f, .8f, .55f, .3f, .1f };
constexpr int32 TopGap = 2;
constexpr float PartyShares[] = { 1.f, .85f, .75f, .7f, .65f };

// East and north in metres, as in CalyxValley.cpp, whose shapes stand at the same places.
FVector2D At(const double East, const double North) { return FVector2D(East * 100.0, -North * 100.0); }
const CalyxExperience::FLandmark LandmarkTable[] = {
	{ TEXT("dish"),          TEXT("the Dish"),           At(-52, 92),   2500.0 },
	{ TEXT("overpass"),      TEXT("the Broken Overpass"), At(-225, 75), 3000.0 },
	{ TEXT("surveyor_hill"), TEXT("Surveyor's Hill"),    At(130, 120),  2500.0 },
	{ TEXT("aqueduct_gate"), TEXT("the Aqueduct Gate"),  At(290, -22),  3000.0 },
	{ TEXT("sower_fields"),  TEXT("the Sower Fields"),   At(-180, -95), 3000.0 },
};

FCalGain Make(FString Source, const int32 Level, const float Kills)
{
	FCalGain Out;
	Out.Source = MoveTemp(Source);
	Out.Level = Level;
	Out.Amount = FMath::Max(1, FMath::RoundToInt32(CalyxExperience::KillWorth(Level) * Kills));
	return Out;
}
}

namespace CalyxExperience
{
int32 KillWorth(const int32 Level) { return 40 + 10 * FMath::Max(1, Level); }

float GapScale(const int32 Gap) { return GapScales[FMath::Clamp(TopGap - Gap, 0, int32(UE_ARRAY_COUNT(GapScales)) - 1)]; }

float PartyShare(const int32 Near) { return PartyShares[FMath::Clamp(Near, 1, int32(UE_ARRAY_COUNT(PartyShares))) - 1]; }

FKill Machine(const ECalMachine Kind, const ECalTier Tier, const int32 Level, const uint8 Broken)
{
	FKill Out;
	Out.Machine = Kind == ECalMachine::Sower ? TEXT("sower") : Kind == ECalMachine::Fanear ? TEXT("fanear") : TEXT("hound");
	Out.Level = Level;
	Out.Weight = CalyxMachines::Get(Kind).XpWeight;
	Out.Tier = CalyxMachines::Tier(Tier).Xp;
	Out.Parts = FMath::CountBits(Broken);
	return Out;
}

float Worth(const FKill& Kill)
{
	const float One = float(KillWorth(Kill.Level));
	if (Kill.BossKills > 0) return One * Kill.BossKills;
	return One * Kill.Weight * Kill.Tier * (1.f + PerPart * FMath::Clamp(Kill.Parts, 0, MaxPaidParts));
}

TArray<FCalGain> Share(const FKill& Kill, const TConstArrayView<FHunter> Hunters)
{
	TArray<FCalGain> Out;
	Out.SetNum(Hunters.Num());
	const auto Near = [](const FHunter& Who) { return Who.bStruck || Who.DistanceCm <= PartyRangeCm; };
	for (int32 I = 0; I < Hunters.Num(); ++I)
	{
		const FHunter& Me = Hunters[I];
		if (!Near(Me)) continue;
		int32 Sharing = 1, Highest = Me.Level;
		bool bStruck = Me.bStruck;
		for (int32 J = 0; Me.Party != INDEX_NONE && J < Hunters.Num(); ++J)
		{
			const FHunter& Friend = Hunters[J];
			if (J == I || Friend.Party != Me.Party || !Near(Friend)) continue;
			++Sharing;
			Highest = FMath::Max(Highest, Friend.Level);
			bStruck |= Friend.bStruck;
		}
		if (!bStruck) continue;
		const float Gap = GapScale(Kill.Level - Highest), Mine = PartyShare(Sharing);
		FCalGain& Gain = Out[I];
		Gain.Source = TEXT("kill.") + Kill.Machine;
		Gain.Key = TEXT("kill:") + Kill.Life;
		Gain.Level = Kill.Level;
		Gain.Percent = FMath::RoundToInt32(Mine * 100.f);
		Gain.bGrey = Gap < 1.f;
		Gain.Amount = FMath::Max(1, FMath::RoundToInt32(Worth(Kill) * Gap * Mine));
	}
	return Out;
}

FCalGain Job(const FCalJobDef& Def, const int32 SeekerLevel)
{
	FCalGain Out;
	Out.Source = FString::Printf(TEXT("job.%d"), Def.Id);
	Out.Level = Def.Level;
	const float Gap = FMath::Min(1.f, GapScale(Def.Level - SeekerLevel)); // less for an old job, never more for a hard one
	Out.Amount = FMath::RoundToInt32(Def.RewardXP * Gap);
	Out.bGrey = Gap < 1.f;
	return Out;
}

FCalGain Recipe(const int32 RecipeId)
{
	const FCalRecipe* Found = CalyxCraft::Find(RecipeId);
	const int32 Level = Found ? CalyxGear::Info(Found->Product).Level : 1;
	FCalGain Out = Make(FString::Printf(TEXT("recipe.%d"), RecipeId), Level, FirstRecipeKills);
	Out.Key = FString::Printf(TEXT("recipe:%d"), RecipeId);
	Out.Again = Make(FString(), Level, SmallWork).Amount;
	return Out;
}

FCalGain Smith(const TCHAR* Action, const int32 ItemLevel) { return Make(Action, ItemLevel, SmallWork); }

FCalGain Gather(const bool bLeaf) { return Make(bLeaf ? TEXT("gather.sunleaf") : TEXT("gather.scrap"), ReachLevel, Gathering); }

FCalGain Relay()
{
	FCalGain Out = Make(TEXT("relay.ford"), ReachLevel, RelayKills);
	Out.Key = TEXT("relay:ford");
	return Out;
}

TConstArrayView<FLandmark> Landmarks() { return LandmarkTable; }

FCalGain Landmark(const FLandmark& Found)
{
	FCalGain Out = Make(FString(TEXT("landmark.")) + Found.Id, ReachLevel, LandmarkKills);
	Out.Key = FString(TEXT("landmark:")) + Found.Id;
	Out.What = FString(TEXT("Found ")) + Found.Name;
	return Out;
}

int32 Add(FCalProgress& State, const int32 Amount)
{
	const int32 Was = State.XP;
	const int32 Top = FMath::Max(Was, CalyxGear::LevelXP(CalyxGear::MaxLevel));
	State.XP = int32(FMath::Min<int64>(int64(Was) + FMath::Max(0, Amount), Top));
	return State.XP - Was;
}

void SetLevel(FCalProgress& State, const int32 Level) { State.XP = CalyxGear::LevelXP(FMath::Clamp(Level, 1, CalyxGear::MaxLevel)); }

int32 FromFirstTable(const int32 XP)
{
	// The craft skills still use the first table.
	const int32 Level = CalyxGear::SkillLevel(XP);
	const int32 From = CalyxGear::LevelXP(Level);
	if (Level >= CalyxGear::MaxLevel) return From;
	const int32 OldFrom = CalyxGear::SkillLevelXP(Level), OldSpan = CalyxGear::SkillLevelXP(Level + 1) - OldFrom;
	const int32 Span = CalyxGear::LevelXP(Level + 1) - From;
	return From + int32(int64(FMath::Max(0, XP - OldFrom)) * Span / OldSpan); // rounded down, so it never reaches the next level
}
}
