// AUTO-GENERATED FILE -- DO NOT EDIT BY HAND.
// Source: game/unreal/Calyx/Config/Machines.json
// Generator: python game/unreal/scripts/machine_data.py
// Freshness check: python game/unreal/scripts/machine_data.py --check

#include "CalyxMachineData.h"
#include "Calyx.h"

namespace
{
constexpr FCalStatusTuning GStatus{
	.Threshold = 100.0f,
	.DecayGraceSec = 3.5f,
	.DecayPerSec = 2.0f,
	.FrostPerArrow = 60.0f,
	.FrostDurationSec = 8.0f,
	.FrostDamageMultiplier = 1.5f,
	.ShockPerLunge = 55.0f,
	.ShockPerEmpoweredSlam = 60.0f,
	.ShockStunSec = 3.5f,
	.FirePerArrow = 60.0f,
	.FireDurationSec = 5.0f,
	.FuelFuseSec = 2.0f,
	.FuelExplosionDamage = 500,
	.FuelExplosionRadiusCm = 550.0f,
};

constexpr FCalGrowth GGrowth{
	.HealthPerLevel = 0.052f,
	.DamagePerLevel = 0.042f,
	.MaxLevel = 20,
};

// Row 0 is a machine of the player's own level or below. The last row is that gap and anything wider.
constexpr FCalLevelGap GLevelGaps[] = {
	FCalLevelGap{ .Gap = 0, .PlayerDamage = 1.0f, .MachineDamage = 1.0f, .Status = 1.0f, .bBreaksParts = true },
	FCalLevelGap{ .Gap = 1, .PlayerDamage = 0.9f, .MachineDamage = 1.1f, .Status = 0.9f, .bBreaksParts = true },
	FCalLevelGap{ .Gap = 2, .PlayerDamage = 0.55f, .MachineDamage = 1.45f, .Status = 0.55f, .bBreaksParts = true },
	FCalLevelGap{ .Gap = 3, .PlayerDamage = 0.3f, .MachineDamage = 1.9f, .Status = 0.3f, .bBreaksParts = true },
	FCalLevelGap{ .Gap = 4, .PlayerDamage = 0.1f, .MachineDamage = 2.5f, .Status = 0.0f, .bBreaksParts = false },
};

constexpr FCalTier GTiers[CalyxMachines::TierCount] = {
	FCalTier{ .Tier = ECalTier::Ordinary, .Name = TEXT(""), .Health = 1.0f, .ExtraHealth = 1.0f, .Damage = 1.0f, .Size = 1.0f, .Detect = 1.0f, .ReturnSec = 0.0f, .Xp = 1.0f, .bDropsNamedPart = false, .bNeverFlees = false },
	FCalTier{ .Tier = ECalTier::Alpha, .Name = TEXT("Alpha"), .Health = 4.5f, .ExtraHealth = 0.36f, .Damage = 1.0f, .Size = 1.3f, .Detect = 1.0f, .ReturnSec = 900.0f, .Xp = 3.0f, .bDropsNamedPart = true, .bNeverFlees = false },
	FCalTier{ .Tier = ECalTier::Corrupted, .Name = TEXT("Corrupted"), .Health = 1.0f, .ExtraHealth = 1.0f, .Damage = 1.0f, .Size = 1.0f, .Detect = 1.5f, .ReturnSec = 0.0f, .Xp = 1.5f, .bDropsNamedPart = false, .bNeverFlees = true },
	FCalTier{ .Tier = ECalTier::Apex, .Name = TEXT("Apex"), .Health = 1.0f, .ExtraHealth = 1.0f, .Damage = 1.0f, .Size = 1.0f, .Detect = 1.0f, .ReturnSec = 0.0f, .Xp = 4.0f, .bDropsNamedPart = false, .bNeverFlees = true },
};

constexpr FCalMachine GMachines[CalyxMachines::MachineCount] = {
	// Hound
	FCalMachine{
		.Kind = ECalMachine::Hound, .Name = TEXT("Scrap-Hound"), .Level = 2, .SoloHp = 1460,
		.XpWeight = 1.0f, .GroupWindupGapSec = 0.7f, .GroupHolders = 2, .StampedeDamage = 1.0f, .PackHealth = 0.57f,
		.Scaling = FCalEncounterScaling{ .MaxPlayers = 20, .HpPerExtraPlayer = 796, .HpPerGroupPlayer = 199, .CheckRadiusCm = 2600.0f },
		.ArenaRadiusCm = 1400.0f, .LeashRadiusCm = 1550.0f, .DetectRadiusCm = 640.0f, .MinStandoffCm = 140.0f, .LootClaimRadiusCm = 420.0f,
		.PatrolSpeedCmPerSec = 165.0f, .ChaseSpeedCmPerSec = 435.0f, .RetreatSpeedCmPerSec = 0.0f, .PatrolTurnDegPerSec = 160.0f,
		.ChaseTurnDegPerSec = 240.0f, .WindupTurnDegPerSec = 135.0f, .FollowupTurnDegPerSec = 110.0f, .CooldownTurnDegPerSec = 95.0f,
		.PatrolPauseSec = 1.85f, .CooldownPrimarySec = 1.25f, .CooldownDegradedSec = 1.05f, .BreakStaggerSec = 3.2f,
		.ResetDelaySec = 25.0f, .DisengageSec = 5.5f, .PatrolHealGraceSec = 3.0f,
		.bFleeWhenDegraded = false, .DegradedBrokenMask = 1u,
		.Primary = FCalMachineAttack{
			.Name = TEXT("Jaw Swipe 1"), .WindupSec = 0.85f, .WindupTrackFraction = 0.58f, .DurationSec = 0.38f, .HitTimeSec = 0.14f,
			.EngageRangeCm = 250.0f, .EngageHalfAngleDeg = 38.0f, .ReachCm = 290.0f, .HalfAngleDeg = 62.0f, .LungeSpeedCmPerSec = 300.0f, .Damage = 14,
			.BrokenEngageRangeCm = 195.0f, .BrokenReachCm = 220.0f, .BrokenHalfAngleDeg = 52.0f, .BrokenLungeSpeedCmPerSec = 175.0f, .BrokenDamage = 11, .DisabledByBrokenMask = 0u,
		},
		.Secondary = FCalMachineAttack{
			.Name = TEXT("Jaw Swipe 2"), .WindupSec = 0.0f, .WindupTrackFraction = 0.0f, .DurationSec = 0.64f, .HitTimeSec = 0.4f,
			.EngageRangeCm = 250.0f, .EngageHalfAngleDeg = 38.0f, .ReachCm = 305.0f, .HalfAngleDeg = 68.0f, .LungeSpeedCmPerSec = 270.0f, .Damage = 17,
			.BrokenEngageRangeCm = 0.0f, .BrokenReachCm = 0.0f, .BrokenHalfAngleDeg = 0.0f, .BrokenLungeSpeedCmPerSec = 0.0f, .BrokenDamage = 0, .DisabledByBrokenMask = 1u,
		},
		.PartCount = 2,
		.Parts = {
			FCalMachinePart{ .Bit = 0u, .Name = TEXT("Jaw Spring"), .SoloHp = 438, .HpRatio = 0.3f, .MinHp = 24, .CritMultiplier = 1.75f, .RequiresBrokenMask = 0u, .bBreakable = true, .bShockCell = false, .bFuel = false },
			FCalMachinePart{ .Bit = 1u, .Name = TEXT("Shock Cell"), .SoloHp = 0, .HpRatio = 0.0f, .MinHp = 0, .CritMultiplier = 1.75f, .RequiresBrokenMask = 0u, .bBreakable = false, .bShockCell = true, .bFuel = false },
			FCalMachinePart{},
		},
	},
	// Fanear
	FCalMachine{
		.Kind = ECalMachine::Fanear, .Name = TEXT("Fanear"), .Level = 3, .SoloHp = 1655,
		.XpWeight = 1.0f, .GroupWindupGapSec = 0.9f, .GroupHolders = 2, .StampedeDamage = 1.0f, .PackHealth = 0.64f,
		.Scaling = FCalEncounterScaling{ .MaxPlayers = 20, .HpPerExtraPlayer = 910, .HpPerGroupPlayer = 207, .CheckRadiusCm = 2600.0f },
		.ArenaRadiusCm = 1500.0f, .LeashRadiusCm = 1650.0f, .DetectRadiusCm = 780.0f, .MinStandoffCm = 150.0f, .LootClaimRadiusCm = 420.0f,
		.PatrolSpeedCmPerSec = 140.0f, .ChaseSpeedCmPerSec = 360.0f, .RetreatSpeedCmPerSec = 0.0f, .PatrolTurnDegPerSec = 145.0f,
		.ChaseTurnDegPerSec = 210.0f, .WindupTurnDegPerSec = 115.0f, .FollowupTurnDegPerSec = 90.0f, .CooldownTurnDegPerSec = 90.0f,
		.PatrolPauseSec = 2.1f, .CooldownPrimarySec = 1.4f, .CooldownDegradedSec = 1.15f, .BreakStaggerSec = 3.0f,
		.ResetDelaySec = 25.0f, .DisengageSec = 5.5f, .PatrolHealGraceSec = 3.0f,
		.bFleeWhenDegraded = false, .DegradedBrokenMask = 3u,
		.Primary = FCalMachineAttack{
			.Name = TEXT("Focused Pulse"), .WindupSec = 1.45f, .WindupTrackFraction = 0.65f, .DurationSec = 0.35f, .HitTimeSec = 0.12f,
			.EngageRangeCm = 620.0f, .EngageHalfAngleDeg = 28.0f, .ReachCm = 720.0f, .HalfAngleDeg = 22.0f, .LungeSpeedCmPerSec = 0.0f, .Damage = 38,
			.BrokenEngageRangeCm = 0.0f, .BrokenReachCm = 0.0f, .BrokenHalfAngleDeg = 0.0f, .BrokenLungeSpeedCmPerSec = 0.0f, .BrokenDamage = 0, .DisabledByBrokenMask = 3u,
		},
		.Secondary = FCalMachineAttack{
			.Name = TEXT("Close Lunge"), .WindupSec = 0.55f, .WindupTrackFraction = 0.5f, .DurationSec = 0.55f, .HitTimeSec = 0.22f,
			.EngageRangeCm = 300.0f, .EngageHalfAngleDeg = 36.0f, .ReachCm = 320.0f, .HalfAngleDeg = 42.0f, .LungeSpeedCmPerSec = 480.0f, .Damage = 18,
			.BrokenEngageRangeCm = 0.0f, .BrokenReachCm = 0.0f, .BrokenHalfAngleDeg = 0.0f, .BrokenLungeSpeedCmPerSec = 0.0f, .BrokenDamage = 0, .DisabledByBrokenMask = 0u,
		},
		.PartCount = 3,
		.Parts = {
			FCalMachinePart{ .Bit = 0u, .Name = TEXT("Left Fan"), .SoloHp = 455, .HpRatio = 0.275f, .MinHp = 22, .CritMultiplier = 1.85f, .RequiresBrokenMask = 0u, .bBreakable = true, .bShockCell = false, .bFuel = false },
			FCalMachinePart{ .Bit = 1u, .Name = TEXT("Right Fan"), .SoloHp = 455, .HpRatio = 0.275f, .MinHp = 22, .CritMultiplier = 1.85f, .RequiresBrokenMask = 0u, .bBreakable = true, .bShockCell = false, .bFuel = false },
			FCalMachinePart{ .Bit = 2u, .Name = TEXT("Sensor Eye"), .SoloHp = 0, .HpRatio = 0.0f, .MinHp = 0, .CritMultiplier = 2.0f, .RequiresBrokenMask = 0u, .bBreakable = false, .bShockCell = false, .bFuel = false },
		},
	},
	// Sower
	FCalMachine{
		.Kind = ECalMachine::Sower, .Name = TEXT("Sower"), .Level = 1, .SoloHp = 1000,
		.XpWeight = 0.8f, .GroupWindupGapSec = 0.25f, .GroupHolders = 1, .StampedeDamage = 0.5f, .PackHealth = 1.0f,
		.Scaling = FCalEncounterScaling{ .MaxPlayers = 20, .HpPerExtraPlayer = 528, .HpPerGroupPlayer = 111, .CheckRadiusCm = 2600.0f },
		.ArenaRadiusCm = 1500.0f, .LeashRadiusCm = 1650.0f, .DetectRadiusCm = 600.0f, .MinStandoffCm = 160.0f, .LootClaimRadiusCm = 420.0f,
		.PatrolSpeedCmPerSec = 155.0f, .ChaseSpeedCmPerSec = 390.0f, .RetreatSpeedCmPerSec = 460.0f, .PatrolTurnDegPerSec = 150.0f,
		.ChaseTurnDegPerSec = 210.0f, .WindupTurnDegPerSec = 105.0f, .FollowupTurnDegPerSec = 0.0f, .CooldownTurnDegPerSec = 90.0f,
		.PatrolPauseSec = 2.2f, .CooldownPrimarySec = 1.5f, .CooldownDegradedSec = 1.2f, .BreakStaggerSec = 2.8f,
		.ResetDelaySec = 25.0f, .DisengageSec = 5.5f, .PatrolHealGraceSec = 3.0f,
		.bFleeWhenDegraded = true, .DegradedBrokenMask = 1u,
		.Primary = FCalMachineAttack{
			.Name = TEXT("Plow Charge"), .WindupSec = 1.65f, .WindupTrackFraction = 0.55f, .DurationSec = 0.85f, .HitTimeSec = 0.25f,
			.EngageRangeCm = 460.0f, .EngageHalfAngleDeg = 32.0f, .ReachCm = 240.0f, .HalfAngleDeg = 48.0f, .LungeSpeedCmPerSec = 640.0f, .Damage = 36,
			.BrokenEngageRangeCm = 0.0f, .BrokenReachCm = 0.0f, .BrokenHalfAngleDeg = 0.0f, .BrokenLungeSpeedCmPerSec = 0.0f, .BrokenDamage = 0, .DisabledByBrokenMask = 1u,
		},
		.Secondary = FCalMachineAttack{
			.Name = TEXT("None"), .WindupSec = 0.0f, .WindupTrackFraction = 0.0f, .DurationSec = 0.0f, .HitTimeSec = 0.0f,
			.EngageRangeCm = 0.0f, .EngageHalfAngleDeg = 0.0f, .ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .LungeSpeedCmPerSec = 0.0f, .Damage = 0,
			.BrokenEngageRangeCm = 0.0f, .BrokenReachCm = 0.0f, .BrokenHalfAngleDeg = 0.0f, .BrokenLungeSpeedCmPerSec = 0.0f, .BrokenDamage = 0, .DisabledByBrokenMask = 0u,
		},
		.PartCount = 2,
		.Parts = {
			FCalMachinePart{ .Bit = 0u, .Name = TEXT("Shoulder Plow"), .SoloHp = 300, .HpRatio = 0.3f, .MinHp = 20, .CritMultiplier = 1.75f, .RequiresBrokenMask = 0u, .bBreakable = true, .bShockCell = false, .bFuel = false },
			FCalMachinePart{ .Bit = 1u, .Name = TEXT("Fuel Cartridge"), .SoloHp = 0, .HpRatio = 0.0f, .MinHp = 0, .CritMultiplier = 2.0f, .RequiresBrokenMask = 1u, .bBreakable = false, .bShockCell = false, .bFuel = true },
			FCalMachinePart{},
		},
	},
};

static_assert(UE_ARRAY_COUNT(GMachines) == CalyxMachines::MachineCount);
static_assert(GStatus.Threshold > 0.0f);
static_assert(GStatus.FrostDurationSec > 0.0f && GStatus.FrostDamageMultiplier >= 1.0f);
static_assert(GStatus.ShockStunSec > 0.0f && GStatus.FuelFuseSec > 0.0f);
static_assert(GTiers[static_cast<uint8>(ECalTier::Ordinary)].Tier == ECalTier::Ordinary);
static_assert(GTiers[static_cast<uint8>(ECalTier::Alpha)].Tier == ECalTier::Alpha);
static_assert(GTiers[static_cast<uint8>(ECalTier::Corrupted)].Tier == ECalTier::Corrupted);
static_assert(GTiers[static_cast<uint8>(ECalTier::Apex)].Tier == ECalTier::Apex);
static_assert(GMachines[static_cast<uint8>(ECalMachine::Hound)].Kind == ECalMachine::Hound);
static_assert(GMachines[static_cast<uint8>(ECalMachine::Fanear)].Kind == ECalMachine::Fanear);
static_assert(GMachines[static_cast<uint8>(ECalMachine::Sower)].Kind == ECalMachine::Sower);
static_assert(GMachines[static_cast<uint8>(ECalMachine::Hound)].Parts[0].Bit == 0u);
static_assert(GMachines[static_cast<uint8>(ECalMachine::Hound)].Parts[1].Bit == 1u);
static_assert(GMachines[static_cast<uint8>(ECalMachine::Fanear)].Parts[0].Bit == 0u);
static_assert(GMachines[static_cast<uint8>(ECalMachine::Fanear)].Parts[1].Bit == 1u);
static_assert(GMachines[static_cast<uint8>(ECalMachine::Fanear)].Parts[2].Bit == 2u);
static_assert(GMachines[static_cast<uint8>(ECalMachine::Sower)].Parts[0].Bit == 0u);
static_assert(GMachines[static_cast<uint8>(ECalMachine::Sower)].Parts[1].Bit == 1u);
}

namespace CalyxMachines
{
bool IsValid(ECalMachine Kind)
{
	return static_cast<uint8>(Kind) < static_cast<uint8>(MachineCount);
}

const FCalMachine& Get(ECalMachine Kind)
{
	const uint8 Index = static_cast<uint8>(Kind);
	if (Index >= static_cast<uint8>(MachineCount))
	{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxMachines::Get: invalid ECalMachine (%u); returning Hound"), static_cast<uint32>(Index));
		return GMachines[0];
	}
	return GMachines[Index];
}

const FCalStatusTuning& Status()
{
	return GStatus;
}

const FCalGrowth& Growth()
{
	return GGrowth;
}

TConstArrayView<FCalLevelGap> LevelGaps()
{
	return GLevelGaps;
}

const FCalTier& Tier(ECalTier InTier)
{
	const uint8 Index = static_cast<uint8>(InTier);
	return GTiers[Index < static_cast<uint8>(TierCount) ? Index : 0];
}

uint32 SourceCrc()
{
	return 1244367717u;
}

TConstArrayView<FCalMachinePart> Parts(ECalMachine Kind)
{
	const FCalMachine& Machine = Get(Kind);
	return TConstArrayView<FCalMachinePart>(Machine.Parts, Machine.PartCount);
}

const FCalMachinePart* FindPartByBit(ECalMachine Kind, uint8 Bit)
{
	for (const FCalMachinePart& Part : Parts(Kind))
	{
		if (Part.Bit == Bit)
		{
			return &Part;
		}
	}
	return nullptr;
}

bool IsPartExposed(const FCalMachinePart& Part, uint8 BrokenMask)
{
	return (BrokenMask & Part.RequiresBrokenMask) == Part.RequiresBrokenMask;
}

bool IsAttackAvailable(const FCalMachineAttack& Attack, uint8 BrokenMask)
{
	return Attack.DurationSec > 0.0f && (BrokenMask & Attack.DisabledByBrokenMask) == 0;
}

int32 ScaleMaxHp(ECalMachine Kind, int32 PlayerCount)
{
	const FCalMachine& Machine = Get(Kind);
	if (PlayerCount < 1)
	{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxMachines::ScaleMaxHp: invalid PlayerCount (%d); clamping to 1"), PlayerCount);
	}
	const int32 N = FMath::Clamp(PlayerCount, 1, Machine.Scaling.MaxPlayers);
	return Machine.SoloHp
		+ (N - 1) * Machine.Scaling.HpPerExtraPlayer
		+ FMath::Max(0, N - 2) * Machine.Scaling.HpPerGroupPlayer;
}

int32 ScalePartHp(const FCalMachinePart& Part, int32 ScaledMaxHp)
{
	if (!Part.bBreakable || ScaledMaxHp <= 0)
	{
		return 0;
	}
	return FMath::Max(Part.MinHp, FMath::RoundToInt(static_cast<float>(ScaledMaxHp) * Part.HpRatio));
}
}
