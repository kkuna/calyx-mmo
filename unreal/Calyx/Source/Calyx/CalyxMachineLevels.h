#pragma once

#include "CoreMinimal.h"
#include "CalyxMachineData.h"
#include "CalyxMachineLevels.generated.h"

class AActor;
class ACalyxCharacter;
class UWorld;

/** What a server may change about the level gap while playing. The file's numbers are in Config/Machines.json. */
USTRUCT()
struct FCalGapRule
{
	GENERATED_BODY()

	/** Off: every machine fights as if it were of your own level. */
	UPROPERTY() bool bOn = true;
	/** A machine two levels up: what is left of your damage and build-up, and what its damage is multiplied by. */
	UPROPERTY() float Dealt = .55f;
	UPROPERTY() float Taken = 1.45f;

	bool operator==(const FCalGapRule& Other) const { return bOn == Other.bOn && Dealt == Other.Dealt && Taken == Other.Taken; }
	bool operator!=(const FCalGapRule& Other) const { return !(*this == Other); }
};

/**
 * Levels in two layers.
 * Growth is flat against the player: a machine of your own level is the same fight at level 2 and at level 12.
 * The gap between a machine and each Seeker makes it steep. The server applies it; clients read it only to show it.
 */
namespace CalyxMachines
{
	/** The row for one level and tier. RadiusCm and ReturnSec come from the placement, and 0 keeps the row's own. */
	FCalMachine Resolve(ECalMachine Kind, int32 Level = 0, ECalTier Tier = ECalTier::Ordinary, float RadiusCm = 0.0f, float ReturnSec = 0.0f, float HealthShare = 1.0f);

	/** What each of Count machines met together keeps of its health. Less than all of it from three on. */
	float PackShare(ECalMachine Kind, int32 Count);

	/** ScaleMaxHp for a resolved row. */
	int32 ScaleMaxHp(const FCalMachine& Machine, int32 PlayerCount);

	/** A level-L value over the value at the species' own level. Exactly 1 there. */
	float GrowthScale(float PerLevel, int32 OwnLevel, int32 Level);

	/** The one rule for a level gap. A level of 0 on either side means nobody knows it, and changes nothing. */
	const FCalLevelGap& GapFor(int32 MachineLevel, int32 SeekerLevel);

	/** The file's gap rule, and the one in force here. GapFor already follows it. */
	FCalGapRule FileGapRule();
	FCalGapRule GapRule();

	/** Server only: false and no change on a client. Every player's client follows. It lasts until cleared or the map closes, and is never saved. */
	bool ServerOverrideGap(UWorld& World, const FCalGapRule& Rule);
	bool ServerClearGap(UWorld& World);

	/** For a client following its server, and for tests. Gameplay code uses ServerOverrideGap. */
	void SetLocalGap(const FCalGapRule& Rule);

	/** Unchanged at 1, and never rounded away to nothing. */
	int32 ScaleByGap(int32 Damage, float Scale);

	/** 0 for a guest without a saved Seeker. Other people's levels are known to the server only. */
	int32 SeekerLevel(const ACalyxCharacter* Seeker);

	/** 0 for anything that is not a Scrap-Hound, Fanear, Sower or Bellow-Bull. */
	int32 LevelOf(const AActor* Machine);

	const FCalLevelGap& GapBetween(const AActor* Machine, const ACalyxCharacter* Seeker);
}
