#pragma once

#include "CoreMinimal.h"
#include "CalyxWeaponKind.h"

/** What one weapon does to a single machine in front of it, in damage a second. Body hits unless it says otherwise. */
struct FCalWeaponReport
{
	ECalyxWeapon Weapon = ECalyxWeapon::Spear;
	/** The attack button held, or for the bow every arrow drawn to the full. */
	float Basic = 0;
	/** The same on a weak point. Only the bow's own rules say how much that is, so it is 0 for the others. */
	float BasicWeak = 0;
	/** Basics, with every skill that does damage used the moment it may be. */
	float WithSkills = 0;
	/** The same again, counting the time the machine is open to half as much damage again because of those skills. */
	float WithOpenings = 0;

	/** What skills add to the basics, 0.33 for a third. */
	float SkillsAdd() const { return Basic > 0 ? WithSkills / Basic - 1 : 0; }
};

/**
 * Damage a second, worked out by playing the combat rules for two minutes against a machine that stands still.
 * Everything comes from Config/Weapons.json and the rules in CalyxCombatComponent, so a changed number or rule shows here.
 * No world and nobody playing. Starting gear hits for exactly the file's numbers.
 */
namespace CalyxWeaponReport
{
	FCalWeaponReport For(ECalyxWeapon Weapon);

	/** A weapon's basic damage against the Shock-Maul's, which the others are measured by. */
	float ShareOfMaul(float DamagePerSec);

	/** One line of plain text for each weapon, heading first. */
	TArray<FString> Table();
}
