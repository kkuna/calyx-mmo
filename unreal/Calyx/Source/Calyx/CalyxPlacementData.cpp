// AUTO-GENERATED FILE -- DO NOT EDIT BY HAND.
// Source: game/unreal/Calyx/Config/Placements.json
// Generator: python game/unreal/scripts/placement_data.py
// Freshness check: python game/unreal/scripts/placement_data.py --check

#include "CalyxPlacementData.h"

namespace
{
constexpr FCalPlacement GPlacements[] = {
	FCalPlacement{ .Id = TEXT("hunting-ground"), .Kind = ECalMachine::Hound, .Level = 1, .Tier = ECalTier::Ordinary, .Count = 1,
		.X = 300.0f, .Y = 0.0f, .YawDeg = 180.0f, .RadiusCm = 1400.0f, .SpacingCm = 0.0f, .ReturnSec = 25.0f,
		.Temper = ECalTemper::Wary, .SearchRings = 0, .bExact = true, .PatrolCount = 0 },
	FCalPlacement{ .Id = TEXT("clearing-fanear"), .Kind = ECalMachine::Fanear, .Level = 2, .Tier = ECalTier::Ordinary, .Count = 1,
		.X = 280.0f, .Y = 2770.0f, .YawDeg = -80.0f, .RadiusCm = 1500.0f, .SpacingCm = 0.0f, .ReturnSec = 25.0f,
		.Temper = ECalTemper::Wary, .SearchRings = 3, .bExact = false, .PatrolCount = 0 },
	FCalPlacement{ .Id = TEXT("meadow-sower-west"), .Kind = ECalMachine::Sower, .Level = 1, .Tier = ECalTier::Ordinary, .Count = 1,
		.X = -4150.0f, .Y = -1150.0f, .YawDeg = 20.0f, .RadiusCm = 1500.0f, .SpacingCm = 0.0f, .ReturnSec = 25.0f,
		.Temper = ECalTemper::Wary, .SearchRings = 3, .bExact = false, .PatrolCount = 0 },
	FCalPlacement{ .Id = TEXT("meadow-sower-east"), .Kind = ECalMachine::Sower, .Level = 1, .Tier = ECalTier::Ordinary, .Count = 1,
		.X = -2750.0f, .Y = -820.0f, .YawDeg = -10.0f, .RadiusCm = 1500.0f, .SpacingCm = 0.0f, .ReturnSec = 25.0f,
		.Temper = ECalTemper::Wary, .SearchRings = 3, .bExact = false, .PatrolCount = 0 },
	FCalPlacement{ .Id = TEXT("west-road-hound"), .Kind = ECalMachine::Hound, .Level = 2, .Tier = ECalTier::Ordinary, .Count = 1,
		.X = -8750.0f, .Y = -50.0f, .YawDeg = 150.0f, .RadiusCm = 1400.0f, .SpacingCm = 0.0f, .ReturnSec = 25.0f,
		.Temper = ECalTemper::Wary, .SearchRings = 1, .bExact = false, .PatrolCount = 0 },
	FCalPlacement{ .Id = TEXT("lost-cart-sower"), .Kind = ECalMachine::Sower, .Level = 1, .Tier = ECalTier::Ordinary, .Count = 1,
		.X = -6100.0f, .Y = 3400.0f, .YawDeg = -25.0f, .RadiusCm = 1500.0f, .SpacingCm = 0.0f, .ReturnSec = 25.0f,
		.Temper = ECalTemper::Wary, .SearchRings = 3, .bExact = false, .PatrolCount = 0 },
	FCalPlacement{ .Id = TEXT("sower-fields-herd"), .Kind = ECalMachine::Sower, .Level = 2, .Tier = ECalTier::Ordinary, .Count = 5,
		.X = -18600.0f, .Y = 11800.0f, .YawDeg = 35.0f, .RadiusCm = 1500.0f, .SpacingCm = 520.0f, .ReturnSec = 240.0f,
		.Temper = ECalTemper::Wary, .SearchRings = 3, .bExact = false, .PatrolCount = 0 },
	FCalPlacement{ .Id = TEXT("south-meadow-herd"), .Kind = ECalMachine::Sower, .Level = 3, .Tier = ECalTier::Ordinary, .Count = 4,
		.X = -26200.0f, .Y = 5800.0f, .YawDeg = 0.0f, .RadiusCm = 1500.0f, .SpacingCm = 520.0f, .ReturnSec = 240.0f,
		.Temper = ECalTemper::Wary, .SearchRings = 3, .bExact = false, .PatrolCount = 0 },
	FCalPlacement{ .Id = TEXT("west-depot-pack"), .Kind = ECalMachine::Hound, .Level = 4, .Tier = ECalTier::Ordinary, .Count = 3,
		.X = -13500.0f, .Y = 900.0f, .YawDeg = -60.0f, .RadiusCm = 1400.0f, .SpacingCm = 330.0f, .ReturnSec = 300.0f,
		.Temper = ECalTemper::Wary, .SearchRings = 3, .bExact = false, .PatrolCount = 0 },
	FCalPlacement{ .Id = TEXT("west-depot-alpha"), .Kind = ECalMachine::Hound, .Level = 6, .Tier = ECalTier::Alpha, .Count = 1,
		.X = -12200.0f, .Y = -2200.0f, .YawDeg = 90.0f, .RadiusCm = 1400.0f, .SpacingCm = 0.0f, .ReturnSec = 0.0f,
		.Temper = ECalTemper::Wary, .SearchRings = 3, .bExact = false, .PatrolCount = 0 },
	FCalPlacement{ .Id = TEXT("overpass-pack"), .Kind = ECalMachine::Hound, .Level = 5, .Tier = ECalTier::Ordinary, .Count = 3,
		.X = -25500.0f, .Y = -6200.0f, .YawDeg = 20.0f, .RadiusCm = 1400.0f, .SpacingCm = 330.0f, .ReturnSec = 300.0f,
		.Temper = ECalTemper::Wary, .SearchRings = 3, .bExact = false, .PatrolCount = 0 },
	FCalPlacement{ .Id = TEXT("dish-wreck-hound"), .Kind = ECalMachine::Hound, .Level = 3, .Tier = ECalTier::Ordinary, .Count = 1,
		.X = -6000.0f, .Y = -11900.0f, .YawDeg = -60.0f, .RadiusCm = 1400.0f, .SpacingCm = 0.0f, .ReturnSec = 180.0f,
		.Temper = ECalTemper::Calm, .SearchRings = 3, .bExact = false, .PatrolCount = 0 },
	FCalPlacement{ .Id = TEXT("east-road-wreck-hound"), .Kind = ECalMachine::Hound, .Level = 3, .Tier = ECalTier::Ordinary, .Count = 1,
		.X = 19300.0f, .Y = -2700.0f, .YawDeg = 60.0f, .RadiusCm = 1400.0f, .SpacingCm = 0.0f, .ReturnSec = 180.0f,
		.Temper = ECalTemper::Calm, .SearchRings = 3, .bExact = false, .PatrolCount = 0 },
	FCalPlacement{ .Id = TEXT("river-crossing-fanear"), .Kind = ECalMachine::Fanear, .Level = 3, .Tier = ECalTier::Ordinary, .Count = 1,
		.X = 6300.0f, .Y = -7700.0f, .YawDeg = 150.0f, .RadiusCm = 1500.0f, .SpacingCm = 0.0f, .ReturnSec = 180.0f,
		.Temper = ECalTemper::Calm, .SearchRings = 3, .bExact = false, .PatrolCount = 0 },
	FCalPlacement{ .Id = TEXT("surveyors-hill-pair"), .Kind = ECalMachine::Fanear, .Level = 4, .Tier = ECalTier::Ordinary, .Count = 2,
		.X = 13300.0f, .Y = -11600.0f, .YawDeg = 45.0f, .RadiusCm = 1500.0f, .SpacingCm = 700.0f, .ReturnSec = 240.0f,
		.Temper = ECalTemper::Calm, .SearchRings = 3, .bExact = false, .PatrolCount = 0 },
	FCalPlacement{ .Id = TEXT("gate-guard-pack"), .Kind = ECalMachine::Hound, .Level = 7, .Tier = ECalTier::Ordinary, .Count = 3,
		.X = 28400.0f, .Y = 3100.0f, .YawDeg = 180.0f, .RadiusCm = 1600.0f, .SpacingCm = 330.0f, .ReturnSec = 600.0f,
		.Temper = ECalTemper::Wary, .SearchRings = 3, .bExact = false, .PatrolCount = 4, .Patrol = { {28400.0f, 3100.0f}, {28500.0f, 2500.0f}, {28900.0f, 2100.0f}, {28500.0f, 2500.0f} } },
	FCalPlacement{ .Id = TEXT("gate-guard-fanears"), .Kind = ECalMachine::Fanear, .Level = 7, .Tier = ECalTier::Ordinary, .Count = 2,
		.X = 28800.0f, .Y = 1500.0f, .YawDeg = 61.0f, .RadiusCm = 1600.0f, .SpacingCm = 450.0f, .ReturnSec = 600.0f,
		.Temper = ECalTemper::Wary, .SearchRings = 3, .bExact = false, .PatrolCount = 0 },
};
}

namespace CalyxPlacements
{
TConstArrayView<FCalPlacement> All()
{
	return GPlacements;
}

uint32 SourceCrc()
{
	return 2198867853u;
}
}
