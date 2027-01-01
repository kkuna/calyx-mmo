#include "CalyxPassage.h"
#include "CalyxValley.h"
#include "WestReach.h"

namespace CalyxPassage
{
namespace
{
// cos(198 deg) and sin(198 deg), matching Reach::OnRelay in EmeraldReach.cpp.
constexpr double RelayCos = -0.9510565162951535;
constexpr double RelaySin = -0.3090169943749474;

ECalPassageBlockReason ValidateCommonPassageState(const FCalPassageCheck& Check)
{
	if (!Check.bAlive || Check.bDowned)
	{
		return ECalPassageBlockReason::DeadOrDowned;
	}
	if (Check.bRescuing)
	{
		return ECalPassageBlockReason::Rescuing;
	}
	if (!Check.bConnected || Check.bAway)
	{
		return ECalPassageBlockReason::DisconnectedOrAway;
	}
	if (Check.LastPassageTime > CalyxRescue::InactiveTime + 1.0
		&& Check.Now + CalyxRescue::TimeEpsilon < Check.LastPassageTime + static_cast<double>(PassageCooldownSec))
	{
		return ECalPassageBlockReason::Cooldown;
	}
	if (!Check.bGrounded)
	{
		return ECalPassageBlockReason::NotGrounded;
	}
	if (Check.bDodging)
	{
		return ECalPassageBlockReason::Dodging;
	}
	if (Check.bInCombat)
	{
		return ECalPassageBlockReason::InCombat;
	}
	if (Check.bFittingActive)
	{
		return ECalPassageBlockReason::FittingActive;
	}
	return ECalPassageBlockReason::None;
}
}

FVector RelayLocalToWorld(double LocalX, double LocalY, double LocalZ)
{
	return FVector(
		ReachRelaySite.X + LocalX * RelayCos - LocalY * RelaySin,
		ReachRelaySite.Y + LocalX * RelaySin + LocalY * RelayCos,
		ReachRelaySite.Z + LocalZ);
}

FVector ReachOutboundMarkerLocation()
{
	// Open front deck of the upper plinth slab (r = 230 cm, clear of center cradle, BeaconC, and PennantB).
	return RelayLocalToWorld(230.0, 0.0, static_cast<double>(PlinthUpperTopZ - PlinthLowerTopZ));
}

FVector FoundryReturnAnchor()
{
	return FVector(
		CalyxRescue::FoundryCenter.X + FoundryReturnOffset.X,
		CalyxRescue::FoundryCenter.Y + FoundryReturnOffset.Y,
		static_cast<double>(CalyxRescue::FoundryFloorZ));
}

bool IsInReachOutboundZone(const FVector& Location, double FeetZ)
{
	if (FeetZ < static_cast<double>(ReachOutboundMinFeetZ) || FeetZ > static_cast<double>(ReachOutboundMaxFeetZ))
	{
		return false;
	}
	const FVector2D Relay2D(ReachRelaySite.X, ReachRelaySite.Y);
	const double MaxDistSq = FMath::Square(static_cast<double>(ReachOutboundRangeCm));
	return FVector2D::DistSquared(FVector2D(Location.X, Location.Y), Relay2D) <= MaxDistSq;
}

bool IsInFoundryReturnZone(const FVector& Location, double FeetZ)
{
	if (!CalyxRescue::IsInFoundry(Location))
	{
		return false;
	}
	if (FeetZ < static_cast<double>(FoundryReturnMinFeetZ) || FeetZ > static_cast<double>(FoundryReturnMaxFeetZ))
	{
		return false;
	}
	const FVector Anchor = FoundryReturnAnchor();
	const double MaxDistSq = FMath::Square(static_cast<double>(FoundryReturnRangeCm));
	return FVector2D::DistSquared(FVector2D(Location.X, Location.Y), FVector2D(Anchor.X, Anchor.Y)) <= MaxDistSq;
}

bool IsInsideReachPlayableRim(const FVector2D& XY, float CapsuleRadiusCm)
{
	static_assert(ReachRimCm == WestReach::Radius);
	const double Margin = double(FMath::Max(0.f, CapsuleRadiusCm)) + ReachReturnRimMarginCm;
	return Valley::Map().Z ? Valley::Contains(XY, Margin) : WestReach::Contains(XY, Margin);
}

double ExpectedReachReturnSurfaceZ(const FVector2D& XY, double FallbackTerrainZ)
{
	const double Dist = FVector2D::Distance(XY, FVector2D(ReachRelaySite.X, ReachRelaySite.Y));
	if (Dist <= static_cast<double>(PlinthUpperRadiusCm))
	{
		return static_cast<double>(PlinthUpperTopZ);
	}
	if (Dist <= static_cast<double>(PlinthMiddleRadiusCm))
	{
		return static_cast<double>(PlinthMiddleTopZ);
	}
	if (Dist <= static_cast<double>(PlinthLowerRadiusCm))
	{
		return static_cast<double>(PlinthLowerTopZ);
	}
	return FallbackTerrainZ;
}

FRotator FacingReachClearing(const FVector& FromLocation)
{
	FVector ToClearing = ReachClearingFocus - FromLocation;
	ToClearing.Z = 0.0;
	if (!ToClearing.Normalize())
	{
		return FRotator(0.0f, ReachRelayYawDeg, 0.0f);
	}
	FRotator Rot = ToClearing.Rotation();
	Rot.Pitch = 0.0f;
	Rot.Roll = 0.0f;
	return Rot;
}

void BuildReachReturnCandidates(uint8 Seat, float CapsuleRadiusCm, TArray<FVector2D>& OutCandidates)
{
	OutCandidates.Reset();

	// 20 deterministic, mutually non-overlapping (>= 111 cm apart) plinth deck slots in Relay local polar space:
	// - Every slot keeps |LX| >= 168 cm to clear the stone ring arch (|LX| <= 105 cm) and footings (|LY| >= 430 cm).
	// - Outer middle-slab arc (r = 375 cm, top Z = 140 cm): clears BeaconC (358, 140) and PennantB (215, -355).
	// - Inner upper-slab arc (r = 230 cm, top Z = 172 cm): 135 cm outside the 95 cm center cradle, 145 cm inside outer arc.
	struct FPolarSlot
	{
		double RadiusCm;
		double AngleDeg;
	};
	static constexpr FPolarSlot PlinthSlots[20] = {
		{ 375.0,   -8.0 }, // Front terrace right beside route waypoint (3515, 365)
		{ 230.0,  -14.0 },
		{ 230.0,   14.0 },
		{ 375.0,  -25.0 },
		{ 230.0,  -43.0 },
		{ 230.0,   43.0 },
		{ 375.0,  -42.0 },
		{ 375.0,   44.0 },
		{ 375.0,   61.0 },
		{ 230.0, -166.0 },
		{ 230.0,  166.0 },
		{ 375.0,  180.0 },
		{ 230.0, -137.0 },
		{ 230.0,  137.0 },
		{ 375.0, -162.0 },
		{ 375.0,  162.0 },
		{ 375.0, -144.0 },
		{ 375.0,  144.0 },
		{ 375.0, -126.0 },
		{ 375.0,  126.0 },
	};

	constexpr int32 SlotCount = UE_ARRAY_COUNT(PlinthSlots);
	const int32 StartSlot = static_cast<int32>(Seat) % SlotCount;
	OutCandidates.Reserve(SlotCount + 6);

	auto PushIfSafe = [&](const FVector2D& Point)
	{
		if (IsInsideReachPlayableRim(Point, CapsuleRadiusCm))
		{
			OutCandidates.Add(Point);
		}
	};

	for (int32 Step = 0; Step < SlotCount; ++Step)
	{
		const FPolarSlot& Slot = PlinthSlots[(StartSlot + Step) % SlotCount];
		const double Rad = FMath::DegreesToRadians(Slot.AngleDeg);
		const FVector WorldPos = RelayLocalToWorld(FMath::Cos(Rad) * Slot.RadiusCm, FMath::Sin(Rad) * Slot.RadiusCm, 0.0);
		PushIfSafe(FVector2D(WorldPos.X, WorldPos.Y));
	}

	// Extra safe fallbacks: exact route terrace stop, opposite rear arc, and open west bank approach.
	PushIfSafe(FVector2D(3515.0, 365.0));
	{
		const double Rad = FMath::DegreesToRadians(-174.0);
		const FVector WorldPos = RelayLocalToWorld(FMath::Cos(Rad) * 365.0, FMath::Sin(Rad) * 365.0, 0.0);
		PushIfSafe(FVector2D(WorldPos.X, WorldPos.Y));
	}
	PushIfSafe(FVector2D(2565.0, 48.0));
	PushIfSafe(FVector2D(2480.0, 106.0));
}

FVector2D SelectReachReturnSpawn2D(
	uint8 Seat,
	float CapsuleRadiusCm,
	TConstArrayView<FVector2D> OccupiedPawns,
	TFunctionRef<bool(const FVector2D&)> IsWorldClear)
{
	TArray<FVector2D> Candidates;
	BuildReachReturnCandidates(Seat, CapsuleRadiusCm, Candidates);

	const double MinPawnSep = static_cast<double>(2.0f * FMath::Max(0.0f, CapsuleRadiusCm) + CalyxRescue::SpawnPawnClearanceCm);
	const double MinPawnSepSq = MinPawnSep * MinPawnSep;

	auto IsClearOfPawns = [&](const FVector2D& Point) -> bool
	{
		for (const FVector2D& Other : OccupiedPawns)
		{
			if (FVector2D::DistSquared(Point, Other) < MinPawnSepSq)
			{
				return false;
			}
		}
		return true;
	};

	// Pass 1: Clear of both world solids and other players.
	for (const FVector2D& Candidate : Candidates)
	{
		if (IsClearOfPawns(Candidate) && IsWorldClear(Candidate))
		{
			return Candidate;
		}
	}

	// Pass 2: Clear of world solids even if terrace is crowded.
	for (const FVector2D& Candidate : Candidates)
	{
		if (IsWorldClear(Candidate))
		{
			return Candidate;
		}
	}

	return Candidates.Num() > 0 ? Candidates[0] : FVector2D(3515.0, 365.0);
}

ECalPassageBlockReason ValidateEnterFoundry(const FCalPassageCheck& Check)
{
	const ECalPassageBlockReason Common = ValidateCommonPassageState(Check);
	if (Common != ECalPassageBlockReason::None)
	{
		return Common;
	}
	if (CalyxRescue::IsInFoundry(Check.Location))
	{
		return ECalPassageBlockReason::WrongZone;
	}

	const FVector2D Relay2D(ReachRelaySite.X, ReachRelaySite.Y);
	const double MaxDistSq = FMath::Square(static_cast<double>(ReachOutboundRangeCm));
	if (FVector2D::DistSquared(FVector2D(Check.Location.X, Check.Location.Y), Relay2D) > MaxDistSq)
	{
		return ECalPassageBlockReason::OutOfRange;
	}
	if (Check.FeetZ < static_cast<double>(ReachOutboundMinFeetZ) || Check.FeetZ > static_cast<double>(ReachOutboundMaxFeetZ))
	{
		return ECalPassageBlockReason::WrongHeight;
	}
	return ECalPassageBlockReason::None;
}

ECalPassageBlockReason ValidateLeaveFoundry(const FCalPassageCheck& Check)
{
	const ECalPassageBlockReason Common = ValidateCommonPassageState(Check);
	if (Common != ECalPassageBlockReason::None)
	{
		return Common;
	}
	if (!CalyxRescue::IsInFoundry(Check.Location))
	{
		return ECalPassageBlockReason::WrongZone;
	}

	const FVector Anchor = FoundryReturnAnchor();
	const double MaxDistSq = FMath::Square(static_cast<double>(FoundryReturnRangeCm));
	if (FVector2D::DistSquared(FVector2D(Check.Location.X, Check.Location.Y), FVector2D(Anchor.X, Anchor.Y)) > MaxDistSq)
	{
		return ECalPassageBlockReason::OutOfRange;
	}
	if (Check.FeetZ < static_cast<double>(FoundryReturnMinFeetZ) || Check.FeetZ > static_cast<double>(FoundryReturnMaxFeetZ))
	{
		return ECalPassageBlockReason::WrongHeight;
	}
	if (Check.FoundryEngagedUntil > CalyxRescue::InactiveTime + 1.0
		&& Check.Now + CalyxRescue::TimeEpsilon < Check.FoundryEngagedUntil)
	{
		return ECalPassageBlockReason::EngagedInFoundry;
	}
	return ECalPassageBlockReason::None;
}

bool IsInPostPassageMantleGrace(double LastPassageTime, double Now)
{
	return LastPassageTime > CalyxRescue::InactiveTime + 1.0
		&& Now + CalyxRescue::TimeEpsilon < LastPassageTime + static_cast<double>(PostPassageMantleGraceSec);
}

const TCHAR* BlockReasonName(ECalPassageBlockReason Reason)
{
	switch (Reason)
	{
	case ECalPassageBlockReason::None: return TEXT("none");
	case ECalPassageBlockReason::DeadOrDowned: return TEXT("dead_or_downed");
	case ECalPassageBlockReason::Rescuing: return TEXT("rescuing");
	case ECalPassageBlockReason::DisconnectedOrAway: return TEXT("away");
	case ECalPassageBlockReason::Cooldown: return TEXT("cooldown");
	case ECalPassageBlockReason::NotGrounded: return TEXT("airborne");
	case ECalPassageBlockReason::Dodging: return TEXT("dodge");
	case ECalPassageBlockReason::InCombat: return TEXT("combat");
	case ECalPassageBlockReason::FittingActive: return TEXT("fitting");
	case ECalPassageBlockReason::WrongZone: return TEXT("wrong_zone");
	case ECalPassageBlockReason::OutOfRange: return TEXT("range");
	case ECalPassageBlockReason::WrongHeight: return TEXT("height");
	case ECalPassageBlockReason::EngagedInFoundry: return TEXT("engaged");
	default: return TEXT("unknown");
	}
}
}
