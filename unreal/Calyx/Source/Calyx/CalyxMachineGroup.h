#pragma once

#include "CalyxMachineData.h"
#include "CalyxPlacementData.h"

class AActor;
class ACalyxCharacter;
struct FCalyxMachineGroup;

/** What a machine is told before it enters the world. Everything but the kind may be left alone. */
struct FCalMachineSetup
{
	static constexpr int32 PackCount = 3;

	ECalMachine Kind = ECalMachine::Hound;
	int32 Level = 0; // 0 is the species' own
	ECalTier Tier = ECalTier::Ordinary;
	float RadiusCm = 0.f;
	float ReturnSec = 0.f;
	ECalTemper Temper = ECalTemper::Wary;
	TArray<FVector2D> Patrol; // This machine's own points. Empty wanders near home.
	TSharedPtr<FCalyxMachineGroup> Group;
	bool bPack = false; // One of three or more, which are met together and each have less health
	bool bPlaced = false; // Lives in the valley: sleeps when nobody is near and is not sent to players far away
};

/** What the population and a group ask of a machine, whichever class it is. Server only. */
class ICalyxPlacedMachine
{
public:
	virtual ~ICalyxPlacedMachine() = default;
	virtual bool IsDown() const = 0;
	virtual bool IsFighting() const = 0;
	/** Nothing is going on that sleep would freeze: at peace with full health, or down. */
	virtual bool IsSettled() const = 0;
	virtual bool IsAsleep() const = 0;
	virtual void SetAsleep(bool bSleep) = 0;
	/** Keeps the return time of a sleeping machine that is down. */
	virtual void TickAsleep() = 0;
};

enum class ECalGroupRole : uint8
{
	Hold,   // Faces the player and fights as it would alone
	Circle, // Goes round behind the player first
	Run,    // Flees together, or through the player when the lead is hurt
};

namespace CalyxGroups
{
	/** AliveMask has one bit per member, the leader's first. The leader holds while it lives, and a fallen holder is replaced. */
	ECalGroupRole Role(ECalMachine Kind, int32 Holders, uint32 AliveMask, int32 Member);

	/** The next point on a ring round the target, on the way to the side away from the holders. True once it is behind. */
	bool CirclePoint(const FVector& Target, const FVector& Holders, const FVector& Me, float RadiusCm, FVector& OutGoal);

	/** Flat direction to run from a noise, so that a herd opens to both sides of it. */
	FVector PartDirection(const FVector& Noise, const FVector& HerdCentre, const FVector& Me);

	/** Where each member stands: the leader on the spot, two flankers behind it, or a ring round it. */
	FVector2D Spot(const FVector2D& Centre, float YawDeg, float SpacingCm, int32 Count, int32 Member);

	inline constexpr float CircleRadiusCm = 430.f;
	inline constexpr float CircleMaxSec = 6.f;
}

/** One pack, herd or pair. The machines read it on their own ticks, so an alarm costs nothing until it is raised. Server only. */
struct FCalyxMachineGroup
{
	struct FMember
	{
		TWeakObjectPtr<AActor> Actor;
		ICalyxPlacedMachine* Machine = nullptr; // Valid while Actor is
	};
	struct FAlarm
	{
		uint32 Serial = 0;
		TWeakObjectPtr<ACalyxCharacter> Target;
		FVector Place = FVector::ZeroVector;
		bool bStampede = false;
	};

	const TCHAR* Id = TEXT("");
	ECalMachine Kind = ECalMachine::Hound;
	TArray<FMember, TInlineAllocator<FCalPlacement::MaxCount>> Members;
	FAlarm Alarm;

	void Add(AActor& Actor, ICalyxPlacedMachine& Machine) { Members.Add({ &Actor, &Machine }); }
	int32 IndexOf(const AActor& Actor) const;
	uint32 AliveMask() const;
	bool AnyFighting() const;
	ECalGroupRole RoleOf(const AActor& Actor, int32 Holders) const { return CalyxGroups::Role(Kind, Holders, AliveMask(), IndexOf(Actor)); }

	/** The middle of the living members. HoldersOnly leaves out whoever circles. Returns Fallback when nobody counts. */
	FVector Centre(const FVector& Fallback, int32 HoldersOnly = 0) const;

	/** One alarm for everyone. Returns its serial, so that whoever raised it does not answer itself. */
	uint32 Raise(ACalyxCharacter* Target, const FVector& Place, bool bStampede = false);

	/** Spaces wind-ups, and again the moments they let go: a chilled wind-up must not fall in line with the next. */
	bool TryWindup(double Now, float GapSec);
	bool TryRelease(double Now, float GapSec);

private:
	double NextWindupAt = 0.0;
	double NextReleaseAt = 0.0;
};
