#pragma once

#include "CoreMinimal.h"
#include "CalyxCharacter.h"
#include "CalyxGear.h"
#include "CalyxProfileComponent.h"
#include "CalyxWeaponData.h"

/**
 * Pure authoritative combat stat resolution and scaling helpers bridging UCalyxProfileComponent
 * / FCalGearStats into weapon strikes, mitigation, stamina/cooldowns, part tear, and threat.
 *
 * Guests (Profile == nullptr or !Profile->Enabled()) always evaluate to exact 1.0f identity scales
 * and full skill masks so guest and automated baseline behavior stay bit-for-bit identical.
 */
namespace CalyxCombatStats
{
	inline constexpr uint8 AllSkillMask = static_cast<uint8>((1u << CalyxWeapons::SkillSlotCount) - 1u);

	// Fire ticks suppress re-ignition, and Tear applies its effect only on the blast.
	// Keep mastery and gear tied to the original attack even if the player has since swapped.
	inline ECalyxWeapon CreditWeapon(ECalyxWeapon Held, ECalAction Effect, ECalAction Source)
	{
		if (Source != ECalAction::None && CalyxWeapons::IsValid(Source)) return CalyxWeapons::WeaponFor(Source);
		if (Effect != ECalAction::None && CalyxWeapons::IsValid(Effect)) return CalyxWeapons::WeaponFor(Effect);
		return Held;
	}

	inline float SanitizeScale(float Scale, float MinVal, float MaxVal)
	{
		return (FMath::IsFinite(Scale) && Scale > 0.0f)
			? FMath::Clamp(Scale, MinVal, MaxVal)
			: 1.0f;
	}

	inline float SafeHitScale(float Scale)      { return SanitizeScale(Scale, 0.25f, 4.0f); }
	inline float SafeWeakScale(float Scale)     { return SanitizeScale(Scale, 0.25f, 4.0f); }
	inline float SafeTearScale(float Scale)     { return SanitizeScale(Scale, 0.25f, 4.0f); }
	inline float SafeFrostScale(float Scale)    { return SanitizeScale(Scale, 0.25f, 4.0f); }
	inline float SafeDamageTaken(float Scale)   { return SanitizeScale(Scale, 0.20f, 2.0f); }
	inline float SafeRegenScale(float Scale)    { return SanitizeScale(Scale, 0.25f, 3.0f); }
	inline float SafeCooldownScale(float Scale) { return SanitizeScale(Scale, 0.25f, 3.0f); }
	inline float SafeThreatScale(float Scale)   { return SanitizeScale(Scale, 0.25f, 4.0f); }

	inline bool AllowsPlay(const ACalyxCharacter* Char)
	{
		return Char && Char->HasEnteredWorld();
	}

	inline FCalGearStats StatsFor(const ACalyxCharacter* Char, ECalyxWeapon Weapon)
	{
		if (Char && Char->Profile && Char->Profile->Playing())
		{
			return Char->Profile->Stats(Weapon);
		}
		return FCalGearStats{};
	}

	inline bool AllowsSkill(const ACalyxCharacter* Char, ECalyxWeapon Weapon, int32 Slot)
	{
		if (Slot < 0 || Slot >= CalyxWeapons::SkillSlotCount)
		{
			return false;
		}
		if (!Char || !Char->Profile || !Char->Profile->Enabled())
		{
			return true;
		}
		return Char->Profile->Playing() && Char->Profile->AllowsSkill(Weapon, Slot);
	}

	inline uint8 SkillMaskFor(const ACalyxCharacter* Char, ECalyxWeapon Weapon)
	{
		if (!Char || !Char->Profile || !Char->Profile->Enabled())
		{
			return AllSkillMask;
		}
		if (!Char->Profile->Playing())
		{
			return 0u;
		}
		uint8 Mask = 0u;
		for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
		{
			if (Char->Profile->AllowsSkill(Weapon, Slot))
			{
				Mask |= static_cast<uint8>(1u << Slot);
			}
		}
		return Mask;
	}

	// Compatibility for the spear / bow practice pilots and original rule cases.
	inline FCalGearStats StatsFor(const ACalyxCharacter* Char, bool bBow)
	{
		return StatsFor(Char, bBow ? ECalyxWeapon::Bow : ECalyxWeapon::Spear);
	}
	inline bool AllowsSkill(const ACalyxCharacter* Char, bool bBow, int32 Slot)
	{
		return AllowsSkill(Char, bBow ? ECalyxWeapon::Bow : ECalyxWeapon::Spear, Slot);
	}
	inline uint8 SkillMaskFor(const ACalyxCharacter* Char, bool bBow)
	{
		return SkillMaskFor(Char, bBow ? ECalyxWeapon::Bow : ECalyxWeapon::Spear);
	}

	/** Scales direct weapon/DoT/blast base damage once by HitScale (exact passthrough at 1.0f). */
	inline int32 ScaleDirectDamage(int32 BaseDamage, float HitScale)
	{
		if (BaseDamage <= 0)
		{
			return 0;
		}
		const float Safe = SafeHitScale(HitScale);
		if (FMath::IsNearlyEqual(Safe, 1.0f, 1e-6f))
		{
			return BaseDamage;
		}
		return FMath::Max(1, FMath::RoundToInt(static_cast<float>(BaseDamage) * Safe));
	}

	/** Scales a positive weakpoint crit multiplier once by WeakScale (exact passthrough at 1.0f). */
	inline float ScaleWeakCrit(float BaseCrit, float WeakScale)
	{
		if (BaseCrit <= 0.0f)
		{
			return BaseCrit;
		}
		const float Safe = SafeWeakScale(WeakScale);
		if (FMath::IsNearlyEqual(Safe, 1.0f, 1e-6f))
		{
			return BaseCrit;
		}
		return BaseCrit * Safe;
	}

	/** Scales breakable-part tear damage once by BaseMultiplier * TearScale (exact passthrough at 1.0f). */
	inline int32 ScalePartDamage(int32 AppliedDamage, float BaseMultiplier, float TearScale)
	{
		if (AppliedDamage <= 0 || BaseMultiplier <= 0.0f)
		{
			return 0;
		}
		const float Total = BaseMultiplier * SafeTearScale(TearScale);
		if (FMath::IsNearlyEqual(Total, 1.0f, 1e-6f))
		{
			return AppliedDamage;
		}
		return FMath::Max(1, FMath::RoundToInt(static_cast<float>(AppliedDamage) * Total));
	}

	/** Scales threat gain once by ThreatScale (exact passthrough at 1.0f). */
	inline float ScaleThreat(float BaseThreat, float ThreatScale)
	{
		if (BaseThreat <= 0.0f)
		{
			return 0.0f;
		}
		const float Safe = SafeThreatScale(ThreatScale);
		if (FMath::IsNearlyEqual(Safe, 1.0f, 1e-6f))
		{
			return BaseThreat;
		}
		return BaseThreat * Safe;
	}

	/**
	 * Applies Kinetic Guard (when active) and gear DamageTaken in a single rounding pass.
	 * Unguarded positive damage never rounds below 1; guarded hits match original FMath::Max(0, ...).
	 */
	inline int32 ApplyDamageTaken(int32 Damage, float DamageTakenScale, bool bGuarded)
	{
		if (Damage <= 0)
		{
			return 0;
		}
		const float Taken = SafeDamageTaken(DamageTakenScale);
		if (!bGuarded && FMath::IsNearlyEqual(Taken, 1.0f, 1e-6f))
		{
			return Damage;
		}
		const float GuardMult = bGuarded ? CalyxWeapons::Spear().Guard.DamageMultiplier : 1.0f;
		const int32 Rounded = FMath::RoundToInt(static_cast<float>(Damage) * GuardMult * Taken);
		return FMath::Max(bGuarded ? 0 : 1, Rounded);
	}
}
