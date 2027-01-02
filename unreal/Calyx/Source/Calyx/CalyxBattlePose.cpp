#include "CalyxBattlePose.h"
#include "CalyxCharacter.h"
#include "CalyxKit.h"

namespace CalyxBattle
{
using P = FBattlePose;

/** A key's time is in phases, so the poses stay on the authoritative timing when that is tuned: 0 press, 1 the blow lands, 2 recovery begins, 3 the action ends, 4 the follow-through is over. */
struct FKey { float At; float V[P::Num]; };
struct FMoveKeys { ECalAction Action; float Through; float Release; const FKey* Keys; int32 Num; }; // seconds of follow-through, and the phase where the body starts to let go

// >>> keys
// Columns: phase | hips x y z turn pitch | chest turn lean tilt, nod | right palm x y z, spear turn pitch, elbow x y z | left palm x y z, shield turn pitch, elbow x y z | follow
// Adapted from the browser client's seeker/combat/poses.ts.
const FKey SpearReady =  { 0,    { 0, -1, -5, 10, -2,      30, -6, 1, -1,     -27, -4, -37, -4, 5,     -32, -90, -20,   -3, 39, -20, -14, 5,    75, -10, -70,   0.7f } };
const FKey SpearGuard =  { 0,    { 0, -1.5f, -10, 10, -4,  24, -11, 0, -2,    -30, -8, -36, -5, 3,     -40, -90, -15,   -9, 40, -4, -3, 7,      80, 0, -65,     1 } };
const FKey Thrust1[] = { // a straight jab out from behind the shield
	{ 0, { 0, -1, -5, 10, -2,      30, -6, 1, -1,     -27, -4, -37, -4, 5,     -32, -90, -20,   -3, 39, -20, -14, 5,    75, -10, -70,   0.7f } },
	{ 0.4f, { 0, -4, -7, 15, -2,       40, -4, 0, 0,      -29, -18, -32, -4, 1,     -36, -90, -15,   -2, 42, -15, -6, 5,     75, -10, -70,   1 } },
	{ 1, { 1, 14, -10, -8, -5,      -24, -14, -3, 0,   -17, 63, -20, -5, 0,      -60, -30, -60,   28, 12, -27, -58, 5,    65, -60, -50,   1 } },
	{ 1.8f, { 1, 15, -10, -8, -5,      -27, -14, -3, 0,   -17, 63.5f, -20, -5, 0,   -60, -30, -60,   28, 9, -27, -58, 5,     65, -60, -50,   1 } },
	{ 3, { 0, 6, -7, 2, -4,         8, -9, 0, 0,       -24, 26, -34, -5, 3,      -45, -75, -30,   12, 28, -22, -32, 5,    70, -35, -60,   0.9f } },
	{ 4, { 0, -1, -5, 10, -2,      30, -6, 1, -1,     -27, -4, -37, -4, 5,     -32, -90, -20,   -3, 39, -20, -14, 5,    75, -10, -70,   0.7f } },
};
const FKey Thrust2[] = { // up from the hip and across, rising through the legs
	{ 0, { 0, -1, -5, 10, -2,      30, -6, 1, -1,     -27, -4, -37, -4, 5,     -32, -90, -20,   -3, 39, -20, -14, 5,    75, -10, -70,   0.7f } },
	{ 0.4f, { -3, 0, -13, 13, -3,      37, -13, -9, 2,    -31, -13, -47, -6, 14,    -32, -90, -35,   6, 42, -10, -14, 5,     75, -10, -70,   1 } },
	{ 1, { 3, 13, -6, -14, -2,      -36, -8, 9, 0,     -14, 61, -9, -4, 9,       -65, -30, -60,   34, 4, -10, -72, 12,    70, -60, -35,   1 } },
	{ 1.8f, { 3, 13.5f, -6, -14, -2,   -39, -7, 9, 0,     -14, 61, -7, -4, 10,       -65, -30, -60,   34, 1, -10, -72, 12,    70, -60, -35,   1 } },
	{ 3, { 0, 7, -6, 0, -3,         6, -9, 2, 0,       -23, 26, -29, -5, 6,      -45, -70, -35,   14, 27, -16, -38, 8,    70, -35, -60,   0.9f } },
	{ 4, { 0, -1, -5, 10, -2,      30, -6, 1, -1,     -27, -4, -37, -4, 5,     -32, -90, -20,   -3, 39, -20, -14, 5,    75, -10, -70,   0.7f } },
};
const FKey Thrust3[] = { // coiled right back over the rear leg, then everything goes in behind the point
	{ 0, { 0, -1, -5, 10, -2,      30, -6, 1, -1,     -27, -4, -37, -4, 5,     -32, -90, -20,   -3, 39, -20, -14, 5,    75, -10, -70,   0.7f } },
	{ 0.45f, { -3, -9, -13, 22, 2,      54, 1, 4, 0,       -32, -27, -28, -4, 0,     -55, -80, 0,     -2, 45, -5, -4, 5,      75, -10, -65,   1 } },
	{ 1, { 2, 22, -17, -18, -9,     -42, -23, -4, 2,   -16, 67, -24, -5, -1,     -60, -25, -60,   38, -4, -15, -90, 12,   60, -75, -20,   1 } },
	{ 2, { 2, 23, -17.5f, -18, -9,  -45, -24, -4, 2,   -16, 68, -24, -5, -1,     -60, -25, -60,   38, -7, -15, -90, 12,   60, -75, -20,   1 } },
	{ 3, { 1, 13, -11, -4, -5,      -10, -14, 0, 0,    -21, 35, -30, -4, 5,      -50, -60, -40,   24, 14, -22, -58, 5,    65, -50, -45,   0.9f } },
	{ 4, { 0, -1, -5, 10, -2,      30, -6, 1, -1,     -27, -4, -37, -4, 5,     -32, -90, -20,   -3, 39, -20, -14, 5,    75, -10, -70,   0.7f } },
};
const FKey Lunge[] = { // driven in behind the shield, which only swings clear for the blow
	{ 0, { 0, -1, -5, 10, -2,      30, -6, 1, -1,     -27, -4, -37, -4, 5,     -32, -90, -20,   -3, 39, -20, -14, 5,    75, -10, -70,   0.7f } },
	{ 0.5f, { 0, 1, -15, 14, -7,       40, -20, 0, 5,     -30, -20, -32, -4, 0,     -40, -90, -15,   -10, 43, -5, -2, 6,     80, 0, -65,     1 } },
	{ 1, { 2, 22, -15, -16, -10,    -38, -27, 0, 8,    -16, 68, -16, -5, 0,      -60, -25, -60,   32, 4, -12, -72, 8,     60, -60, -40,   1 } },
	{ 2.4f, { 2, 23, -15, -16, -10,    -41, -27, 0, 8,    -16, 68, -16, -5, 0,      -60, -25, -60,   32, 2, -12, -72, 8,     60, -60, -40,   1 } },
	{ 3.2f, { 0, 11, -10, -2, -5,      -6, -13, 0, 2,     -23, 29, -32, -4, 5,      -45, -70, -35,   20, 20, -20, -50, 5,    65, -45, -50,   0.9f } },
	{ 4, { 0, -1, -5, 10, -2,      30, -6, 1, -1,     -27, -4, -37, -4, 5,     -32, -90, -20,   -3, 39, -20, -14, 5,    75, -10, -70,   0.7f } },
};
const FKey Taunt[] = { // shaft against shield, once and hard, then open-chested at whatever heard it
	{ 0, { 0, -1, -5, 10, -2,      30, -6, 1, -1,     -27, -4, -37, -4, 5,     -32, -90, -20,   -3, 39, -20, -14, 5,    75, -10, -70,   0.3f } },
	{ 0.5f, { 0, -2, -5, 10, 0,        34, -2, 0, 2,      -40, 16, -14, -22, 44,    -70, -50, -40,   -2, 36, -16, 0, 0,      80, 0, -65,     0.3f } },
	{ 1, { 0, 5, -10, 4, -3,        10, -12, 0, 0,     -19, 45, -18, -58, 32,    -75, -30, -50,   -6, 33, -10, 8, 0,      80, 0, -65,     0.3f } },
	{ 1.7f, { 0, 5, -9, 4, -3,         11, -11, 0, 0,     -23, 43, -15, -50, 33,    -75, -30, -50,   -6, 33, -11, 8, 0,      80, 0, -65,     0.3f } },
	{ 2.7f, { 0, 3, -7, 4, 2,          14, 9, 0, 7,       -46, 16, -14, 14, 56,     -55, -50, -60,   36, 30, -14, -66, 10,   60, -50, -60,   0.2f } },
	{ 3.5f, { 0, 2, -6, 4, 1,          15, 7, 0, 5,       -44, 13, -17, 12, 51,     -55, -50, -60,   33, 30, -16, -62, 8,    60, -50, -60,   0.2f } },
	{ 4, { 0, 0, -4, 8, 0,          22, 0, 0, 0,       -36, 4, -28, 4, 26,       -42, -75, -40,   15, 34, -18, -38, 6,    70, -30, -65,   0.3f } },
};
const FKey Slam[] = { // overhead and down in front, the weight dropping with it
	{ 0, { 0, -1, -5, 10, -2,      30, -6, 1, -1,     -27, -4, -37, -4, 5,     -32, -90, -20,   -3, 39, -20, -14, 5,    75, -10, -70,   0.7f } },
	{ 0.5f, { 0, -3, -2, 14, 3,        36, 7, 0, 4,       -29, 4, 26, 4, 76,        -80, 20, -10,    0, 44, 0, -4, 14,       75, -5, -65,    0.5f } },
	{ 1, { 0, 16, -18, -10, -11,    -24, -26, 0, 6,    -16, 56, -35, -4, -25,    -65, -40, -45,   34, 6, -14, -70, 14,    65, -60, -40,   0.35f } },
	{ 1.6f, { 0, 16, -17, -10, -10,    -25, -25, 0, 6,    -16, 56, -33, -4, -22,    -65, -40, -45,   34, 4, -14, -70, 14,    65, -60, -40,   0.35f } },
	{ 2.4f, { 0, 16, -18, -10, -11,    -24, -26, 0, 6,    -16, 56, -35, -4, -25,    -65, -40, -45,   34, 5, -14, -70, 14,    65, -60, -40,   0.35f } },
	{ 3.2f, { 0, 9, -11, 0, -5,        0, -15, 0, 1,      -23, 26, -36, -3, -4,     -48, -70, -32,   18, 22, -20, -44, 8,    68, -40, -55,   0.6f } },
	{ 4, { 0, -1, -5, 10, -2,      30, -6, 1, -1,     -27, -4, -37, -4, 5,     -32, -90, -20,   -3, 39, -20, -14, 5,    75, -10, -70,   0.7f } },
};
const FKey Dome[] = { // the butt goes to ground and the shield over everyone
	{ 0, { 0, -1, -5, 10, -2,      30, -6, 1, -1,     -27, -4, -37, -4, 5,     -32, -90, -20,   -3, 39, -20, -14, 5,    75, -10, -70,   0 } },
	{ 0.5f, { 0, 0, -3, 10, 0,         28, -7, 0, 0,      -33, 18, -26, 0, 74,      -70, -40, -60,   -2, 40, -14, -2, 16,    80, 0, -60,     0 } },
	{ 1, { 0, 2, -16, 8, -5,        18, -4, 0, 9,      -34, 24, -49, 0, 87,      -70, -40, -60,   -8, 30, 27, 0, 52,      85, 15, -50,    0 } },
	{ 3.5f, { 0, 2, -15.5f, 8, -5,     18, -4, 0, 9,      -34, 24, -49.5f, 0, 87,   -70, -40, -60,   -8, 30, 26, 0, 52,      85, 15, -50,    0 } },
	{ 4, { 0, 1, -8, 9, -3,         24, -5, 0, 3,      -31, 12, -42, -2, 50,     -55, -60, -50,   -5, 36, 2, -7, 26,      80, 0, -60,     0.3f } },
};
// A skill arrow is nocked at 0 and fully drawn by 1, when it leaves. An ordinary arrow has no wind-up: its draw is BowNocked to BowDrawn.
// Bow columns: right palm is measured from the nock, then 1 = on the string, 1 = fingers open. Left hand angles are cant and lift of the bow.
const FKey BowNocked = { 0, { 0, 0, -3, 8, 0, 32, -4, 0, 0, 0, 0, 0, 1, 0, -72, -62, -64, 1, 61, -6, 14, 0, 75, -10, -55, 1 } };
const FKey BowDrawn =  { 0, { 0, -1, -4.5f, 14, 0, 52, -1, 0, -2, 0, 0, 0, 1, 0, -72, -62, -46, -7, 72, 11, 9, 0, 75, -10, -55, 1 } };
const FKey Arrow[] = { // the bow rolls forward in an open hand while the back carries on
	{ 1, { 0, -1, -4.5f, 14, 0, 52, -1, 0, -2, 0, 0, 0, 1, 0, -72, -62, -46, -7, 72, 11, 9, 0, 75, -10, -55, 1 } },
	{ 1.6f, { 0, -1, -4.5f, 14, 0, 57, 0, 0, -1, -6, -11, -1, 1, 1, -72, -62, -46, -7, 73, 10, 4, -7, 75, -10, -55, 1 } },
	{ 3, { 0, -1, -4, 13, 0, 55, -1, 0, -1, -11, -14, -6, 1, 1, -72, -62, -54, -7, 72, 9, -2, -15, 75, -10, -55, 1 } },
	{ 4, { 0, 0, -3, 8, 0, 38, -3, 0, 0, -14, -10, -18, 0.6f, 0.5f, -72, -60, -69, 1, 65, -4, 8, -12, 75, -10, -55, 0.8f } },
};
const FKey Fire[] = { // flicked up off the release
	{ 0, { 0, 0, -3, 8, 0, 32, -4, 0, 0, 0, 0, 0, 1, 0, -72, -62, -64, 1, 61, -6, 14, 0, 75, -10, -55, 1 } },
	{ 0.8f, { 0, 1, -6, 14, -1, 54, -4, 0, -2, 0, 0, 0, 1, 0, -72, -62, -46, -7, 72, 9, 12, -3, 75, -10, -55, 1 } },
	{ 1, { 0, 1, -6, 14, -1, 54, -4, 0, -2, 0, 0, 0, 1, 0, -72, -62, -46, -7, 72, 9, 12, -3, 75, -10, -55, 1 } },
	{ 1.6f, { 0, -2, -4, 14, 1, 58, 3, 0, -1, -7, -13, 3, 1, 1, -72, -60, -30, -7, 72, 14, 2, 11, 75, -10, -55, 1 } },
	{ 3, { 0, -1, -4, 13, 0, 55, 1, 0, -1, -13, -15, -2, 1, 1, -72, -62, -42, -7, 71, 12, -4, 4, 75, -10, -55, 1 } },
	{ 4, { 0, 0, -3, 8, 0, 38, -3, 0, 0, -14, -10, -18, 0.6f, 0.5f, -72, -60, -69, 1, 65, -4, 8, -8, 75, -10, -55, 0.8f } },
};
const FKey Frost[] = { // low and very still, only the string hand moves
	{ 0, { 0, 0, -3, 8, 0, 32, -4, 0, 0, 0, 0, 0, 1, 0, -72, -62, -64, 1, 61, -6, 14, 0, 75, -10, -55, 1 } },
	{ 0.8f, { 0, 0, -10, 15, -2, 54, -5, 0, -3, 0, 0, 0, 1, 0, -72, -62, -48, -7, 72, 9, 6, 0, 75, -10, -55, 1 } },
	{ 1, { 0, 0, -10, 15, -2, 54, -5, 0, -3, 0, 0, 0, 1, 0, -72, -62, -48, -7, 72, 9, 6, 0, 75, -10, -55, 1 } },
	{ 1.6f, { 0, 0, -10.5f, 15, -2, 55, -5, 0, -3, -4, -8, 0, 1, 1, -72, -62, -48, -7, 72.5f, 9, 5, -2, 75, -10, -55, 1 } },
	{ 3.3f, { 0, 0, -10, 15, -2, 55, -5, 0, -3, -8, -12, -3, 1, 1, -72, -62, -52, -7, 72, 9, 4, -4, 75, -10, -55, 1 } },
	{ 4, { 0, 0, -5, 9, 0, 40, -4, 0, 0, -14, -10, -18, 0.6f, 0.5f, -72, -60, -69, 1, 65, -4, 8, -8, 75, -10, -55, 0.8f } },
};
const FKey Tear[] = { // a heavy load: the whole body takes the kick
	{ 0, { 0, 0, -3, 8, 0, 32, -4, 0, 0, 0, 0, 0, 1, 0, -72, -62, -64, 1, 61, -6, 14, 0, 75, -10, -55, 1 } },
	{ 0.8f, { 0, 4, -9, 14, -3, 54, -8, 0, 0, 0, 0, 0, 1, 0, -72, -62, -46, -7, 72, 9, 10, -2, 75, -10, -55, 1 } },
	{ 1, { 0, 4, -9, 14, -3, 54, -8, 0, 0, 0, 0, 0, 1, 0, -72, -62, -46, -7, 72, 9, 10, -2, 75, -10, -55, 1 } },
	{ 1.7f, { 0, -9, -8, 18, 4, 62, 9, 2, -4, -10, -15, 1, 1, 1, -72, -58, -30, -3, 67, 15, -4, 17, 75, -10, -50, 1 } },
	{ 3, { 0, -6, -9, 16, 2, 57, 4, 1, -2, -14, -15, -5, 1, 1, -72, -62, -46, -7, 67, 9, -2, 5, 75, -10, -55, 1 } },
	{ 4, { 0, -1, -4, 9, 0, 40, -2, 0, 0, -14, -10, -18, 0.6f, 0.5f, -72, -60, -69, 1, 65, -4, 8, -8, 75, -10, -55, 0.8f } },
};
const FKey Volley[] = { // leaned back and loosed high
	{ 0, { 0, 0, -3, 8, 0, 32, -4, 0, 0, 0, 0, 0, 1, 0, -72, -62, -64, 1, 61, -6, 14, 0, 75, -10, -55, 1 } },
	{ 0.8f, { 0, -4, -7, 15, 2, 52, 8, 0, 4, 0, 0, 0, 1, 0, -72, -60, -59, -7, 67, 20, 16, 20, 75, -10, -55, 1 } },
	{ 1, { 0, -4, -7, 15, 2, 52, 8, 0, 4, 0, 0, 0, 1, 0, -72, -60, -59, -7, 67, 20, 16, 20, 75, -10, -55, 1 } },
	{ 1.7f, { 0, -5, -6, 15, 3, 57, 10, 0, 5, -7, -12, -2, 1, 1, -72, -60, -59, -7, 68, 22, 8, 25, 75, -10, -55, 1 } },
	{ 3, { 0, -4, -6, 14, 2, 55, 7, 0, 3, -12, -14, -8, 1, 1, -72, -62, -64, -7, 68, 18, 2, 12, 75, -10, -55, 1 } },
	{ 4, { 0, -1, -3, 9, 0, 40, -2, 0, 0, -14, -10, -18, 0.6f, 0.5f, -72, -60, -69, 1, 65, -2, 8, -4, 75, -10, -55, 0.8f } },
};
#define CALYX_KEYS(Name, Through, Release) { ECalAction::Name, Through, Release, Name, UE_ARRAY_COUNT(Name) }
const FMoveKeys Moves[] = {
	{ ECalAction::None, 0, 3, nullptr, 0 },
	CALYX_KEYS(Thrust1, 0.35f, 3), CALYX_KEYS(Thrust2, 0.35f, 3), CALYX_KEYS(Thrust3, 0.45f, 3),
	CALYX_KEYS(Lunge, 0.45f, 3.1f), CALYX_KEYS(Taunt, 0.5f, 3.4f), CALYX_KEYS(Slam, 0.5f, 3.1f), CALYX_KEYS(Dome, 0.6f, 3.4f),
	CALYX_KEYS(Arrow, 0.35f, 3), CALYX_KEYS(Fire, 0.35f, 3), CALYX_KEYS(Frost, 0.4f, 3.3f), CALYX_KEYS(Tear, 0.45f, 3), CALYX_KEYS(Volley, 0.4f, 3),
};
// <<< keys
#undef CALYX_KEYS
static_assert(UE_ARRAY_COUNT(Moves) == (int32)ECalAction::Volley + 1); // the other three weapons are in CalyxRolePose.cpp

/** Phase to seconds. */
float When(const FCalMove& M, const FMoveKeys& K, float At)
{
	if (At <= 1) return M.WindupSec * At;
	if (At <= 2) return FMath::Lerp(M.WindupSec, M.RecoveryStartSec, At - 1);
	if (At <= 3) return FMath::Lerp(M.RecoveryStartSec, M.DurationSec, At - 2);
	return M.DurationSec + K.Through * (At - 3);
}

/** Monotone cubic: limbs ease through the keys and never swing past one. */
void Sample(const FCalMove& M, const FMoveKeys& K, float T, FBattlePose& Out)
{
	int32 I = 0;
	while (I < K.Num - 2 && T > When(M, K, K.Keys[I + 1].At)) ++I;
	const FKey& A = K.Keys[I];
	const FKey& B = K.Keys[I + 1];
	const float TA = When(M, K, A.At), TB = When(M, K, B.At), H = FMath::Max(TB - TA, 1e-3f);
	const float H0 = I > 0 ? FMath::Max(TA - When(M, K, K.Keys[I - 1].At), 1e-3f) : 0, H1 = I + 2 < K.Num ? FMath::Max(When(M, K, K.Keys[I + 2].At) - TB, 1e-3f) : 0;
	auto Slope = [](float Before, float After, float L0, float L1)
	{
		if (Before * After <= 0) return 0.f;
		const float W0 = 2 * L1 + L0, W1 = L1 + 2 * L0;
		return (W0 + W1) / (W0 / Before + W1 / After);
	};
	const float X = FMath::Clamp((T - TA) / H, 0.f, 1.f), X2 = X * X, X3 = X2 * X;
	for (int32 C = 0; C < P::Num; ++C)
	{
		const float Rise = (B.V[C] - A.V[C]) / H;
		const float SA = I > 0 ? Slope((A.V[C] - K.Keys[I - 1].V[C]) / H0, Rise, H0, H) : 0;
		const float SB = I + 2 < K.Num ? Slope(Rise, (K.Keys[I + 2].V[C] - B.V[C]) / H1, H, H1) : 0;
		Out.V[C] = (2 * X3 - 3 * X2 + 1) * A.V[C] + (X3 - 2 * X2 + X) * H * SA + (3 * X2 - 2 * X3) * B.V[C] + (X3 - X2) * H * SB;
	}
}

void Ease(float& X, float& V, float Target, float W, float Dt)
{
	const float F = 1 + 2 * Dt * W, H = Dt * W * W, D = 1 / (F + Dt * H), N = (F * X + Dt * V + Dt * H * Target) * D;
	V = (V + H * (Target - X)) * D;
	X = N;
}
}

float FBattleLayer::Phase() const
{
	const FCalMove& M = CalyxWeapons::Get(Act);
	if (Age < M.WindupSec) return Age / M.WindupSec;
	if (Age < M.RecoveryStartSec) return 1 + (Age - M.WindupSec) / FMath::Max(M.RecoveryStartSec - M.WindupSec, 1e-3f);
	if (Age < M.DurationSec) return 2 + (Age - M.RecoveryStartSec) / FMath::Max(M.DurationSec - M.RecoveryStartSec, 1e-3f);
	return FMath::Min(3 + (Age - M.DurationSec) / FMath::Max(CalyxBattle::Moves[(int32)Act].Through, 0.05f), 4.f);
}

void FBattleLayer::Step(const FCalyxPoseInput& In, bool bBow, float Dt, const UCalyxKit* Natural)
{
	auto Pictured = [&](ECalAction Action, float T, FBattlePose& Out)
	{
		if (Natural && Natural->Find(Action)) FMemory::Memcpy(Out.V, CalyxBattle::SpearReady.V, sizeof(Out.V));
		else CalyxBattle::Sample(CalyxWeapons::Get(Action), CalyxBattle::Moves[(int32)Action], T, Out);
	};
	const bool bHeld = In.Held == (bBow ? ECalyxWeapon::Bow : ECalyxWeapon::Spear);
	const bool bMine = bHeld && In.Action != ECalAction::None && (int32)In.Action <= (int32)ECalAction::Volley && CalyxWeapons::IsBow(In.Action) == bBow;
	const bool bBroken = !bHeld || In.DodgeTime >= 0 || In.SwapTime >= 0;
	const bool bDrawing = bBow && bHeld && In.bDrawing && !bBroken;

	// The old motion probe never sends any of these, and keeps the pose it was measured with.
	if (In.Action != ECalAction::None || In.Guard > 0.01f || In.bDrawing) bKit = true;

	// Ages run on the table's clock, so a slower or faster attack plays the same poses over its own time.
	const float Pace = FMath::Clamp(In.ActionPace, 0.25f, 4.f), Fed = FMath::Max(In.ActionAge, 0.f) * Pace;

	// ---- the action, and the follow-through this layer plays by itself once the input has moved on
	if (bMine && !bBroken && (In.Action != FedAct || Fed + 0.02f < FedAge))
	{
		FBattlePose Start;
		// Another player's action can arrive a little way in. Carry on from there.
		Pictured(In.Action, Fed, Start);
		for (int32 C = 0; C < FBattlePose::Num; ++C) From.V[C] = Weight > 0 ? Pose.V[C] - Start.V[C] : 0.f;
		FromWeight = Weight - 1;
		Hold = HoldV = 0; // all of it is in From now, and the string may already be loose
		FromTime = 0;
		DrawnAt = In.Action == ECalAction::Arrow ? FMath::Max(Draw, 0.35f) : Fed < CalyxWeapons::Get(In.Action).WindupSec ? In.Draw : 0.9f;
		FromDraw = Weight > 0 ? Draw - DrawnAt : 0.f;
		Act = In.Action;
		++Count;
		Age = Fed;
		Cut = 1;
	}
	else if (bMine && In.ActionAge >= 0) Age = Fed;
	else Age += Dt * Pace;
	const FCalMove& Move = CalyxWeapons::Get(Act);
	if (Act != ECalAction::None && (bBroken || (!bMine && Age < Move.DurationSec * 0.85f) || (bDrawing && Age > Move.RecoveryStartSec) || Cut < 1)) Cut = FMath::Max(Cut - Dt * 12, 0.f);
	FedAct = bMine ? In.Action : ECalAction::None;
	FedAge = bMine ? Fed : -1.f;

	FBattlePose Hit;
	if (bBow && bMine && Act == In.Action && Age < Move.WindupSec) DrawnAt = In.Draw; // where it is let go from is where the draw had got to
	float BlowDraw = DrawnAt;
	Clip = 0;
	if (Act != ECalAction::None)
	{
		const CalyxBattle::FMoveKeys& K = CalyxBattle::Moves[(int32)Act];
		FromTime += Dt;
		// The string hand must be away at once. A blow may use half of its wind-up to get there.
		const float Fade = 1 - FMath::SmoothStep(0.f, bBow ? 0.06f : FMath::Clamp(Move.WindupSec * 0.6f, 0.05f, 0.09f), FromTime);
		Pictured(Act, Age, Hit);
		for (int32 C = 0; C < FBattlePose::Num; ++C) Hit.V[C] += From.V[C] * Fade;
		BlowDraw += FromDraw * Fade;
		const float Out = 1 - FMath::SmoothStep(CalyxBattle::When(Move, K, K.Release), CalyxBattle::When(Move, K, 4), Age);
		Clip = FMath::Clamp(Out + FromWeight * Fade, 0.f, 1.f) * Cut;
		if (Out <= 0 || Cut <= 0) { Act = ECalAction::None; Clip = 0; }
	}

	// ---- what is held between blows: the shield up, or an arrow on the string
	CalyxBattle::Ease(Guard, GuardV, !bBow && bHeld && !bBroken ? FMath::Clamp(In.Guard, 0.f, 1.f) : 0.f, 30.f, Dt);
	const float Ready = bDrawing ? 1.f : bHeld && bKit && !bBroken ? FMath::Max(In.Aim, bBow ? 0.f : In.Guard) : 0.f;
	CalyxBattle::Ease(Hold, HoldV, FMath::Clamp(Ready, 0.f, 1.f), bDrawing ? 21.f : !bBow && In.Guard > 0 ? 30.f : 14.f, Dt);
	if (Hold < 0.002f && Ready <= 0) Hold = HoldV = 0;
	if (Guard < 0.002f && In.Guard <= 0) Guard = GuardV = 0;
	const CalyxBattle::FKey& A = bBow ? CalyxBattle::BowNocked : CalyxBattle::SpearReady;
	const CalyxBattle::FKey& B = bBow ? CalyxBattle::BowDrawn : CalyxBattle::SpearGuard;
	const float Full = bBow ? FMath::SmoothStep(0.f, 0.8f, In.Draw) : FMath::Clamp(Guard, 0.f, 1.f);

	const float HoldPart = FMath::Clamp(Hold, 0.f, 1.f) * (1 - Clip);
	Weight = HoldPart + Clip;
	Blow = Weight > 0 ? Clip / Weight : 0.f;
	if (Weight <= 0) { Draw = 0; return; }
	for (int32 C = 0; C < FBattlePose::Num; ++C) Pose.V[C] = (FMath::Lerp(A.V[C], B.V[C], Full) * HoldPart + Hit.V[C] * Clip) / Weight;
	Draw = (FMath::Clamp(In.Draw, 0.f, 1.f) * HoldPart + BlowDraw * Clip) / Weight;
}
