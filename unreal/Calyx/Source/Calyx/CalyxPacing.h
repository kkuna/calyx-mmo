#pragma once

#include "CoreMinimal.h"
#include "CalyxPacing.generated.h"

class UWorld;

/** What somebody's feet are allowed to do while their hands are busy. Three bits: clients send it with every move. */
enum class ECalMoveClass : uint8
{
	Free = 0,
	/** The step forward that opens a thrust or a swing. */
	Step = 1,
	Melee = 2,
	Cast = 3,
	Drawn = 4,
	Charging = 5,
	HealBeam = 6,
	/** Whirlwind Surge, which has its own share in the weapon file. */
	Spin = 7,
};

/**
 * How fast a fight goes: the rules every weapon shares, in native units (seconds, cm, cm/s).
 * The file's values come from Config/Weapons.json through scripts/weapon_data.py. Attack times of each weapon are in its moves.
 * A server may override the lot while playing, see CalyxPacing::ServerOverride.
 */
USTRUCT()
struct FCalPacing
{
	GENERATED_BODY()

	/** Stretches every attack, draw, charge and cast. 2 is half as fast. A swap and the heal beam keep their time. */
	UPROPERTY() float AttackTimeScale = 1.f;
	/** What a skill or a swap locks all four skills for. Gear never shortens it. */
	UPROPERTY() float SharedCooldownSec = 1.f;
	/** A press this long before an attack ends is kept and starts the next one. */
	UPROPERTY() float KeptPressSec = .3f;

	UPROPERTY() float FullDrawSec = .9f;
	/** Share of the draw at which an arrow can first leave. */
	UPROPERTY() float SnapDrawAt = .4f;
	/** Share of the draw from which an arrow strikes weak points and tears parts. */
	UPROPERTY() float FullDrawAt = .9f;
	/** Standing still for the whole draw: its time, and its damage to a weak point. */
	UPROPERTY() float SteadyDrawTimeScale = .8f;
	UPROPERTY() float SteadyWeakScale = 1.15f;

	/** Share of walking speed that is left during each. */
	UPROPERTY() float MeleeMoveShare = .35f;
	UPROPERTY() float CastMoveShare = .6f;
	UPROPERTY() float DrawnMoveShare = .45f;
	UPROPERTY() float ChargingMoveShare = .45f;
	UPROPERTY() float HealBeamMoveShare = .6f;

	/** The step forward at the start of a thrust or a swing. */
	UPROPERTY() float MeleeStepCm = 50.f;
	UPROPERTY() float MeleeStepSpeedCmPerSec = 350.f;

	/** A hit for at least this share of full health, before armor, breaks a draw, a charge or a beam. */
	UPROPERTY() float HeavyHitShare = .25f;

	bool operator==(const FCalPacing& Other) const;
	bool operator!=(const FCalPacing& Other) const { return !(*this == Other); }
};

namespace CalyxPacing
{
	/** The file's rules. */
	const FCalPacing& Defaults();

	/** The rules in force here. The one place combat, movement, animation and the HUD read them from. */
	const FCalPacing& Get();

	/**
	 * The one place to change the rules while playing. Server only: false and no change on a client.
	 * Values are brought into a safe range. Every player's client follows, and the change lasts until cleared or the map closes.
	 */
	bool ServerOverride(UWorld& World, const FCalPacing& Rules);

	/** Back to the file's rules. */
	bool ServerClearOverride(UWorld& World);

	/** The same values inside the range combat can work with. */
	FCalPacing Checked(const FCalPacing& Rules);

	/** For a client following its server, and for tests. Gameplay code uses ServerOverride. */
	void SetLocal(const FCalPacing& Rules);

	/** Share of walking speed left in this class. 1 when free. */
	float MoveShare(ECalMoveClass Class);

	/** How long something the file gives as Seconds takes now. */
	inline float Scaled(float Seconds) { return Seconds * Get().AttackTimeScale; }
}
