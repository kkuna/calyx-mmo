#pragma once

#include "CalyxMachineData.h"

/** Wary machines notice you: a Hound attacks, a Fanear warns first, a Sower runs. Calm ones wait until they are hurt. */
enum class ECalTemper : uint8
{
	Wary,
	Calm,
};

/** One row of Config/Placements.json: a machine, or a group that lives together. Centimetres, X east and Y south. */
struct FCalPlacement
{
	static constexpr int32 MaxCount = 8;
	static constexpr int32 MaxPatrol = 6;

	const TCHAR* Id = TEXT("");
	ECalMachine Kind = ECalMachine::Hound;
	int32 Level = 1;
	ECalTier Tier = ECalTier::Ordinary;
	int32 Count = 1;
	float X = 0.0f;
	float Y = 0.0f;
	float YawDeg = 0.0f;
	float RadiusCm = 0.0f;  // How far from its own spot each one chases
	float SpacingCm = 0.0f; // Between the leader and the others
	float ReturnSec = 0.0f; // After a kill. 0 takes the tier's time, then the species'.
	ECalTemper Temper = ECalTemper::Wary;
	int32 SearchRings = 0;  // Each looks another 175 cm further out for open ground
	bool bExact = false;    // Stands on the spot itself and never looks for open ground
	int32 PatrolCount = 0;
	struct FPoint { float X = 0.0f, Y = 0.0f; };
	FPoint Patrol[MaxPatrol] = {};
};

namespace CalyxPlacements
{
	/** Players further away are not sent a placed machine. It wakes before anyone can come this close, and sleeps well after. */
	inline constexpr float SeenWithinCm = 15000.f;
	inline constexpr float WakeWithinCm = 16000.f;
	inline constexpr float SleepAfterSec = 10.f;

	TConstArrayView<FCalPlacement> All();

	/** Of the Placements.json this table was written from. A test compares it with the file. */
	uint32 SourceCrc();

	/** What is wrong with a row, or nothing. The generator refuses the same rows, so this catches a table that bypassed it. */
	FString Problem(const FCalPlacement& Row);

	/** Logs an error for every bad row and every name used twice. Returns how many. */
	int32 Validate(TConstArrayView<FCalPlacement> Rows, TArray<FString>* OutProblems = nullptr);
}
