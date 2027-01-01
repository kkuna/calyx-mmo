#pragma once

#include "CalyxMachineData.h"

class AActor;
class ACalyxCharacter;

/**
 * Levels in two layers.
 * Growth is flat against the player: a machine of your own level is the same fight at level 2 and at level 12.
 * The gap between a machine and each Seeker makes it steep. The server applies it; clients read it only to show it.
 */
namespace CalyxMachines
{
	/** The row for one level and tier. RadiusCm and ReturnSec come from the placement, and 0 keeps the row's own. */
	FCalMachine Resolve(ECalMachine Kind, int32 Level = 0, ECalTier Tier = ECalTier::Ordinary, float RadiusCm = 0.0f, float ReturnSec = 0.0f);

	/** ScaleMaxHp for a resolved row. */
	int32 ScaleMaxHp(const FCalMachine& Machine, int32 PlayerCount);

	/** A level-L value over the value at the species' own level. Exactly 1 there. */
	float GrowthScale(float PerLevel, int32 OwnLevel, int32 Level);

	/** The one rule for a level gap. A level of 0 on either side means nobody knows it, and changes nothing. */
	const FCalLevelGap& GapFor(int32 MachineLevel, int32 SeekerLevel);

	/** Unchanged at 1, and never rounded away to nothing. */
	int32 ScaleByGap(int32 Damage, float Scale);

	/** 0 for a guest without a saved Seeker. Other people's levels are known to the server only. */
	int32 SeekerLevel(const ACalyxCharacter* Seeker);

	/** 0 for anything that is not a Scrap-Hound, Fanear or Sower. */
	int32 LevelOf(const AActor* Machine);

	const FCalLevelGap& GapBetween(const AActor* Machine, const ACalyxCharacter* Seeker);
}
