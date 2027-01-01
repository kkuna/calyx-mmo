#pragma once

#include "CoreMinimal.h"
#include "CalyxMachineData.generated.h"

/**
 * Valley hunt machine identifiers.
 * Native tuning tables are generated offline into CalyxMachineData.cpp from Config/Machines.json
 * via game/unreal/scripts/machine_data.py (use --check to verify freshness).
 */
UENUM()
enum class ECalMachine : uint8
{
	Hound = 0,
	Fanear = 1,
	Sower = 2,
};

/** A named set of changes on top of any machine row. Add the value here, a row in Machines.json and a line in machine_data.py. */
UENUM()
enum class ECalTier : uint8
{
	Ordinary = 0,
	Alpha = 1,
	Corrupted = 2, // Experience is settled. Its other numbers wait for the machine itself, as the Apex's do.
	Apex = 3,
};

/** How one level compares with the next. Follows what a Seeker gains, so a machine of your own level stays the same fight. */
struct FCalGrowth
{
	float HealthPerLevel = 0.0f;
	float DamagePerLevel = 0.0f;
	int32 MaxLevel = 1;
};

/** What changes between one Seeker and a machine this many levels above them. */
struct FCalLevelGap
{
	int32 Gap = 0;
	float PlayerDamage = 1.0f;  // To the machine and its parts
	float MachineDamage = 1.0f; // To that Seeker
	float Status = 1.0f;        // Build-up of frost, shock and fire
	bool bBreaksParts = true;
};

struct FCalTier
{
	ECalTier Tier = ECalTier::Ordinary;
	const TCHAR* Name = TEXT("");
	float Health = 1.0f;
	float ExtraHealth = 1.0f; // On what each further Seeker adds, after Health. Below 1 a party gets through it faster
	float Damage = 1.0f;
	float Size = 1.0f;
	float Detect = 1.0f;
	float ReturnSec = 0.0f; // 0 leaves the species' own time
	float Xp = 1.0f;        // Kills' worth of experience
	bool bDropsNamedPart = false;
	bool bNeverFlees = false;
};

/** Common elemental buildup, reaction, and exposed-fuel fuse tuning shared by all machines. */
struct FCalStatusTuning
{
	float Threshold = 100.0f;
	float DecayGraceSec = 3.5f;
	float DecayPerSec = 2.0f;

	float FrostPerArrow = 60.0f;
	float FrostDurationSec = 8.0f;
	float FrostDamageMultiplier = 1.5f;

	float ShockPerLunge = 55.0f;
	float ShockPerEmpoweredSlam = 60.0f;
	float ShockStunSec = 3.5f;

	float FirePerArrow = 60.0f;
	float FireDurationSec = 5.0f;

	float FuelFuseSec = 2.0f;
	int32 FuelExplosionDamage = 90;
	float FuelExplosionRadiusCm = 550.0f;
};

/** Dynamic 1..MaxPlayers encounter HP scaling rules. */
struct FCalEncounterScaling
{
	int32 MaxPlayers = 20;
	int32 HpPerExtraPlayer = 0;
	int32 HpPerGroupPlayer = 0;
	float CheckRadiusCm = 2600.0f;
};

/**
 * Per-part weakpoint, breakable HP, and elemental tag specification.
 * Bit is the 0-based part index matching Parts[Bit] and BrokenMask bit (1u << Bit):
 *   Bit 0 (0x01): Jaw Spring / Left Fan / Shoulder Plow
 *   Bit 1 (0x02): Shock Cell / Right Fan / Fuel Cartridge
 *   Bit 2 (0x04): Fanear Sensor Eye
 * Runtime body hits use INDEX_NONE.
 */
struct FCalMachinePart
{
	uint8 Bit = 0;
	const TCHAR* Name = TEXT("");
	int32 SoloHp = 0;
	float HpRatio = 0.0f;
	int32 MinHp = 0;
	float CritMultiplier = 1.75f;
	uint8 RequiresBrokenMask = 0;
	bool bBreakable = false;
	bool bShockCell = false;
	bool bFuel = false;
};

/** Per-attack timing, geometry, speed, and damage specification (cm, seconds, degrees, cm/s). */
struct FCalMachineAttack
{
	const TCHAR* Name = TEXT("");
	float WindupSec = 0.0f;
	float WindupTrackFraction = 0.0f;
	float DurationSec = 0.0f;
	float HitTimeSec = 0.0f;

	float EngageRangeCm = 0.0f;
	float EngageHalfAngleDeg = 0.0f;
	float ReachCm = 0.0f;
	float HalfAngleDeg = 0.0f;
	float LungeSpeedCmPerSec = 0.0f;
	int32 Damage = 0;

	float BrokenEngageRangeCm = 0.0f;
	float BrokenReachCm = 0.0f;
	float BrokenHalfAngleDeg = 0.0f;
	float BrokenLungeSpeedCmPerSec = 0.0f;
	int32 BrokenDamage = 0;

	uint8 DisabledByBrokenMask = 0;
};

/** Immutable per-machine tuning record (no spawn positions). CalyxMachines::Resolve gives the copy for one level and tier. */
struct FCalMachine
{
	static constexpr int32 MaxParts = 3;

	ECalMachine Kind = ECalMachine::Hound;
	const TCHAR* Name = TEXT("");
	int32 Level = 1;
	int32 SoloHp = 0;
	float XpWeight = 1.0f; // Times 40 + 10 x level. CalyxExperience.h
	float GroupWindupGapSec = 0.0f; // Least time between two wind-ups inside one group
	int32 GroupHolders = 1;         // How many of a pack keep the eye while the rest circle
	float StampedeDamage = 1.0f;    // On each charge while a whole herd runs
	float PackHealth = 1.0f;        // On each member of a group of three or more
	float Size = 1.0f;              // From the tier
	float FuelDamage = 1.0f;        // Keeps a fuel cartridge worth the same share of a machine at any level
	FCalEncounterScaling Scaling;

	float ArenaRadiusCm = 0.0f;
	float LeashRadiusCm = 0.0f;
	float DetectRadiusCm = 0.0f;
	float MinStandoffCm = 0.0f;
	float LootClaimRadiusCm = 0.0f;

	float PatrolSpeedCmPerSec = 0.0f;
	float ChaseSpeedCmPerSec = 0.0f;
	float RetreatSpeedCmPerSec = 0.0f;
	float PatrolTurnDegPerSec = 0.0f;
	float ChaseTurnDegPerSec = 0.0f;
	float WindupTurnDegPerSec = 0.0f;
	float FollowupTurnDegPerSec = 0.0f;
	float CooldownTurnDegPerSec = 0.0f;

	float PatrolPauseSec = 0.0f;
	float CooldownPrimarySec = 0.0f;
	float CooldownDegradedSec = 0.0f;
	float BreakStaggerSec = 0.0f;
	float ResetDelaySec = 0.0f;
	float DisengageSec = 0.0f;
	float PatrolHealGraceSec = 0.0f;

	bool bFleeWhenDegraded = false;
	uint8 DegradedBrokenMask = 0;

	FCalMachineAttack Primary;
	FCalMachineAttack Secondary;

	int32 PartCount = 0;
	FCalMachinePart Parts[MaxParts] = {};
};

namespace CalyxMachines
{
	inline constexpr int32 MachineCount = 3;
	inline constexpr int32 TierCount = 4;

	/** True if Kind is within [0, MachineCount). */
	bool IsValid(ECalMachine Kind);

	/** Safe lookup for any ECalMachine. Flags invalid values with a warning and falls back to Hound. */
	const FCalMachine& Get(ECalMachine Kind);

	/** Common elemental buildup, reaction, and fuel-fuse tuning. */
	const FCalStatusTuning& Status();

	const FCalGrowth& Growth();
	TConstArrayView<FCalLevelGap> LevelGaps();
	const FCalTier& Tier(ECalTier InTier);

	/** Of the Machines.json this table was written from. A test compares it with the file. */
	uint32 SourceCrc();

	/** Returns the valid part slice for a machine. */
	TConstArrayView<FCalMachinePart> Parts(ECalMachine Kind);

	/** Finds a machine part by its 0-based part index/bit (0..PartCount-1), or nullptr if absent. */
	const FCalMachinePart* FindPartByBit(ECalMachine Kind, uint8 Bit);

	/** True when all prerequisite break bits for Part are set in BrokenMask. */
	bool IsPartExposed(const FCalMachinePart& Part, uint8 BrokenMask);

	/** True when Attack is defined (DurationSec > 0) and not disabled by BrokenMask. */
	bool IsAttackAvailable(const FCalMachineAttack& Attack, uint8 BrokenMask);

	/** Computes scaled MaxHp for 1..MaxPlayers (clamped). Flags non-positive player counts. */
	int32 ScaleMaxHp(ECalMachine Kind, int32 PlayerCount);

	/** Computes scaled HP for a breakable part given ScaledMaxHp (0 for non-breakable parts). */
	int32 ScalePartHp(const FCalMachinePart& Part, int32 ScaledMaxHp);
}
