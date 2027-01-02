#include "CalyxRolePose.h"
#include "CalyxCharacter.h"

namespace CalyxRole // named fully, since a unity build shares short names between files
{
using P = FRolePose;

struct FHips { float V[5]; };
struct FChest { float V[4]; };
struct FRight { float V[10]; };
struct FLeft { float V[12]; };
struct FFeet { float V[11]; };
/** A key's time is in phases, as in CalyxBattlePose.cpp: 0 press, 1 the blow lands, 2 recovery begins, 3 the action ends, 4 the follow-through is over. */
struct FRoleKey { float At; FHips Hips; FChest Chest; FRight Right; FLeft Left; FFeet Feet; float Follow; float Spin; };
static_assert(sizeof(FRoleKey) == sizeof(float) * (P::Num + 1));

/** The left fist on the shaft, so far up it, with the elbow out that way. */
constexpr FLeft On(float Slide, float X = 60, float Y = -20, float Z = -45) { return { 1, Slide, 8, 34, -24, 0, 10, 0, 0, X, Y, Z }; }
/** The left hand on its own: palm, where the fingers point (turn, pitch) and the hand's roll, 1 open or 2 pointing, elbow. */
constexpr FLeft Off(float X, float Y, float Z, float Turn, float Pitch, float Roll, float Open, float EX = 70, float EY = -30, float EZ = -50) { return { 0, 34, X, Y, Z, Turn, Pitch, Roll, Open, EX, EY, EZ }; }

// >>> keys
// Headings all run round the front, from -140 over her left shoulder to 140 on her right, so that nothing ever takes the way behind her.
// Columns: phase | hips x y z turn pitch | chest turn lean tilt nod | right palm x y z, shaft turn pitch, face turn pitch, elbow x y z | left hand | feet | follow, spin
// Feet: 0 while standing or 1 always | left ball x y z turn heel | right ball x y z turn heel

// ---------------- the Shock-Maul. Left hand high on the shaft, so she loads over the left leg and swings to her right.
constexpr FFeet Braced{ 0,  19, -8, 0, -30, 0,    -15, 30, 0, 4, 0 };
constexpr FFeet Strode{ 0,  19, -8, 0, 2, 34,     -17, 54, 0, 8, 0 };
constexpr FFeet Passed{ 0,  17, 48, 0, 10, 0,     -18, -4, 0, 34, 24 };
constexpr FFeet Squat{ 0,   23, 4, 0, -24, 0,     -21, 26, 0, 20, 0 };
constexpr FFeet Landed{ 1,  18, -28, 0, -6, 46,   -17, 42, 0, 6, 0 };
constexpr FFeet Axis{ 0,    3, 9, 0, 0, 20,       -27, 2, 9, 10, 20 };

const FRoleKey MaulCarry = { 0,  { 0, 0, 0, 0, 0 },  { 0, 0, 0, 0 },  { -9, 21, -50,  -100, 50,  4, 0,  -60, -50, -50 },  On(33),  Braced,  0, 0 };
const FRoleKey MaulReady = { 0,  { 2, -2, -7, -12, -3 },  { -26, -7, -2, 0 },  { -5, 28, -44,  -112, 60,  0, 0,  -62, -35, -55 },  On(38),  Braced,  0.5f, 0 };
const FRoleKey MaulRaised = { 0, { 3, -8, -10, -14, 5 },  { -22, 13, -5, -3 },  { -7, 25, 28,  8, 127,  0, 37,  -75, 25, 5 },  On(20, 75, 20, 5),  Braced,  0.3f, 0 };

const FRoleKey MaulSwing[] = { // across from the left shoulder, the right foot stepping into it
	{ 0,     { 2, -2, -7, -12, -3 },    { -26, -7, -2, 0 },   { -5, 28, -44,  -112, 60,  0, 0,  -62, -35, -55 },  On(38),  Braced,  0.5f, 0 },
	{ 0.42f, { 5, -6, -10, -22, -1 },   { -52, -3, -5, 0 },   { 7, 29, -36,  -140, 32,  -40, 0,  -60, -20, -60 },  On(37),  Strode,  0.7f, 0 },
	{ 1,     { -1, 12, -14, 8, -6 },    { 34, -18, 3, 0 },    { -12, 39, -33,  -14, 0,  82, -4,  -65, -25, -60 },  On(21, 60, -35, -45),  Strode,  0.8f, 0 },
	{ 1.5f,  { -3, 13, -14, 13, -6 },   { 41, -29, 5, 0 },    { -21, 41, -34,  22, 6,  121, -2,  -67, -30, -55 },  On(14, 60, -10, -50),  Strode,  0.7f, 0 },
	{ 2,     { -4, 17, -14, 18, -5 },   { 54, -17, 6, 0 },    { -24, 38, -33,  73, -3,  162, 0,  -70, -40, -50 },  On(15, 60, 5, -50),  Strode,  0.6f, 0 },
	{ 2.5f,  { -6, 11, -13, 22, -4 },   { 57, -10, 7, 0 },     { -33, 18, -34,  110, 2,  200, 0,  -65, -60, -45 },  On(14, 50, 30, -55),  Strode,  0.5f, 0 },
	{ 3,     { -6, 7, -11, 20, -3 },    { 54, -8, 6, 0 },     { -30, 20, -35,  116, 12,  206, 0,   -62, -62, -48 },  On(14, 50, 25, -55),  Strode,  0.5f, 0 },
	{ 3.45f, { -2, 4, -9, 4, -3 },      { 16, -14, 2, 0 },     { -20, 39, -29,  23, 76,  118, 4,  -62, -45, -55 },  On(22),  Braced,  0.5f, 0 },
	{ 4,     { 2, -2, -7, -12, -3 },    { -26, -7, -2, 0 },   { -5, 28, -44,  -112, 60,  0, 0,  -62, -35, -55 },  On(38),  Braced,  0.5f, 0 },
};
const FRoleKey MaulBack[] = { // the weight is out on the right already: hauled back across on the beak
	{ 0,     { -5, 6, -11, 18, -3 },    { 50, -8, 6, 0 },     { -30, 20, -35,  112, 12,  202, 0,   -62, -62, -48 },  On(14, 50, 25, -55),  Strode,  0.5f, 0 },
	{ 0.42f, { -7, 3, -12, 22, -2 },    { 57, -7, 7, 0 },     { -30, 21, -29,  126, 19,  214, 0,  -62, -62, -45 },  On(14, 50, 30, -55),  Passed,  0.7f, 0 },
	{ 0.75f, { -3, 7, -14, 8, -5 },     { 42, -19, 2, 0 },    { -22, 40, -31,  69, 16,  152, 0,  -64, -45, -50 },  On(14, 58, 10, -52),  Passed,  0.8f, 0 },
	{ 1,     { 2, 16, -14, -6, -6 },    { 27, -23, -2, 0 },   { -13, 43, -33,  -11, 5,  98, 0,  -65, -35, -55 },  On(16, 65, -15, -50),  Passed,  0.8f, 0 },
	{ 2,     { 5, 13, -13, -18, -5 },   { -24, -12, -5, 0 },  { 3, 31, -33,  -68, 6,  22, 0,  -60, 5, -60 },  On(18, 65, -40, -45),  Passed,  0.6f, 0 },
	{ 2.5f,  { 6, 8, -11, -20, -4 },    { -46, -9, -5, 0 },   { 9, 26, -35,  -102, 20,  -8, 0,     -60, 0, -60 },  On(28, 65, -45, -45),  Passed,  0.5f, 0 },
	{ 3,     { 5, 3, -9, -18, -3 },     { -40, -8, -4, 0 },   { 3, 25, -40,  -112, 42,  -8, 0,     -60, -15, -58 },  On(32, 62, -35, -45),  Braced,  0.5f, 0 },
	{ 4,     { 2, -2, -7, -12, -3 },    { -26, -7, -2, 0 },   { -5, 28, -44,  -112, 60,  0, 0,  -62, -35, -55 },  On(38),  Braced,  0.5f, 0 },
};
const FRoleKey MaulSmash[] = { // the top hand slides down to the other as the weight falls
	{ 0,     { 3, -8, -10, -14, 5 },    { -22, 13, -5, -3 },  { -7, 25, 28,  8, 127,  0, 37,  -75, 25, 5 },  On(20, 75, 20, 5),  Braced,  0.3f, 0 },
	{ 0.45f, { 2, -5, -4, -12, 7 },     { -16, 15, -4, -4 },  { -6, 29, 33,  6, 119,  0, 29,  -75, 28, 5 },  On(18, 75, 25, 5),  Strode,  0.3f, 0 },
	{ 1,     { 0, 17, -29, 0, -14 },    { 24, -42, 0, 12 },    { -16, 24, -42,  -15, -33,  -15, -123,  -65, -25, -50 },  On(14, 60, -30, -45),  Strode,  0.1f, 0 },
	{ 1.7f,  { 0, 17, -27, 0, -13 },    { 24, -39, 0, 11 },    { -16, 24, -42,  -15, -33,  -15, -123,  -65, -25, -50 },  On(14, 60, -30, -45),  Strode,  0.1f, 0 },
	{ 2.3f,  { 0, 16, -29, 0, -14 },    { 24, -41, 0, 10 },    { -16, 24, -42,  -15, -33,  -15, -123,  -65, -25, -50 },  On(14, 60, -30, -45),  Strode,  0.1f, 0 },
	{ 3,     { 1, 13, -22, -4, -11 },   { 10, -29, 0, 6 },    { -15, 25, -42,  -18, -18,  -12, -108,  -64, -32, -52 },  On(19, 60, -28, -45),  Strode,  0.2f, 0 },
	{ 3.5f,  { 2, 4, -12, -9, -6 },     { -18, -15, -1, 2 },  { -10, 24, -40,  -52, 26,  4, -46,  -62, -38, -55 },  On(26),  Braced,  0.4f, 0 },
	{ 4,     { 2, -2, -7, -12, -3 },    { -26, -7, -2, 0 },   { -5, 28, -44,  -112, 60,  0, 0,  -62, -35, -55 },  On(38),  Braced,  0.5f, 0 },
};
const FRoleKey Cleave[] = { // low and as wide as it goes. The left hand lets go at the end of the sweep
	{ 0,     { 2, -2, -7, -12, -3 },    { -26, -7, -2, 0 },   { -5, 28, -44,  -112, 60,  0, 0,  -62, -35, -55 },  On(38),  Braced,  0.5f, 0 },
	{ 0.42f, { 7, -8, -17, -28, -3 },   { -66, -12, -8, 2 },  { 10, 22, -41,  -126, 8,  -34, 0,  -55, -5, -65 },  On(28, 65, -50, -40),  Strode,  0.3f, 0 },
	{ 1,     { -2, 17, -22, 10, -9 },   { 32, -32, 5, 8 },    { -16, 39, -41,  -12, -12,  84, 0,  -65, -25, -60 },  On(14, 60, -35, -45),  Strode,  0.3f, 0 },
	{ 2,     { -7, 18, -19, 26, -6 },   { 55, -20, 9, 3 },    { -43, 33, -29,  86, 5,  182, 0,  -60, -60, -50 },  { 0.55f, 14, 20, 24, -30, 10, -10, 30, 0.5f, 60, -40, -40 },  Strode,  0.3f, 0 },
	{ 2.5f,  { -8, 14, -16, 30, -4 },   { 69, -14, 9, 0 },    { -44, 20, -18,  125, 14,  226, 0,  -50, -70, -40 },  Off(44, 8, -32, -32, -20, 40, 0.8f, 60, -60, -30),  Strode,  0.3f, 0 },
	{ 3,     { -7, 9, -14, 26, -3 },    { 64, -9, 8, 0 },     { -48, 12, -29,  140, 4,  230, 0,  -50, -70, -42 },  Off(40, 12, -36, -28, -20, 30, 0.7f, 60, -60, -35),  Strode,  0.3f, 0 },
	{ 3.45f, { -3, 4, -11, 8, -3 },     { 34, -11, 3, 0 },    { -22, 34, -31,  40, 66,  144, 2,  -62, -45, -50 },  { 0.4f, 18, 8, 32, -36, 20, -6, 0, 0.4f, 60, -30, -45 },  Braced,  0.4f, 0 },
	{ 4,     { 2, -2, -7, -12, -3 },    { -26, -7, -2, 0 },   { -5, 28, -44,  -112, 60,  0, 0,  -62, -35, -55 },  On(38),  Braced,  0.5f, 0 },
};
const FRoleKey CleaveBack[] = { // the same from the right, on the beak
	{ 0,     { -5, 6, -13, 18, -3 },    { 50, -10, 6, 0 },    { -30, 20, -36,  112, 6,  202, 0,    -62, -62, -48 },  On(14, 50, 25, -55),  Strode,  0.4f, 0 },
	{ 0.42f, { -8, 0, -17, 26, -3 },    { 63, -3, 8, 2 },    { -37, 18, -35,  133, 8,  226, 0,  -60, -65, -42 },  On(14, 50, 30, -55),  Passed,  0.3f, 0 },
	{ 0.75f, { -3, 9, -21, 8, -7 },     { 52, -23, 2, 5 },    { -23, 34, -37,  74, 2,  152, 0,  -64, -45, -52 },  On(14, 58, 10, -52),  Passed,  0.3f, 0 },
	{ 1,     { 3, 15, -23, -8, -9 },    { 29, -34, -3, 8 },   { -14, 39, -40,  -7, -7,  78, 0,  -65, -35, -58 },  On(16, 65, -15, -50),  Passed,  0.3f, 0 },
	{ 2,     { 7, 16, -20, -22, -7 },   { -32, -17, -7, 4 },  { 4, 31, -38,  -84, 2,  6, 0,        -60, 5, -62 },  On(20, 65, -40, -45),  Passed,  0.3f, 0 },
	{ 2.5f,  { 8, 10, -16, -26, -5 },   { -50, -11, -7, 0 },  { 9, 28, -36,  -114, 14,  -22, 0,    -60, 0, -62 },  On(28, 65, -45, -45),  Passed,  0.3f, 0 },
	{ 3,     { 6, 4, -12, -22, -4 },    { -44, -9, -5, 0 },   { 4, 28, -39,  -116, 36,  -14, 0,    -60, -12, -60 },  On(34, 62, -35, -45),  Braced,  0.4f, 0 },
	{ 4,     { 2, -2, -7, -12, -3 },    { -26, -7, -2, 0 },   { -5, 28, -44,  -112, 60,  0, 0,     -62, -35, -55 },  On(38),  Braced,  0.5f, 0 },
};
const FRoleKey Whirlwind[] = { // two full turns like a hammer thrower, leaning away from the weight. It passes everybody once each half turn
	{ 0,     { 2, -2, -7, -12, -3 },    { -26, -7, -2, 0 },   { -5, 28, -44,  -112, 60,  0, 0,  -62, -35, -55 },  On(38),  Braced,  0.5f, 0 },
	{ 0.45f, { 5, -5, -12, -18, -1 },   { -40, -4, -4, 0 },   { 6, 24, -38,  -112, 30,  -20, 0,    -60, -15, -60 },  On(30),  Axis,  0, -14 },
	{ 1,     { 0, -5, -13, 0, 4 },      { 18, 8, 0, -5 },     { -10, 38, -33,  -20, 2,  68, 0,  -65, -30, -58 },  On(16, 60, -30, -48),  Axis,  0, 50 },
	{ 1.25f, { 0, -8, -12, 4, 6 },      { 30, 12, 1, -8 },     { -15, 39, -29,  -15, -1,  86, 0,  -65, -30, -58 },  On(14, 60, -30, -48),  Axis,  0, 230 },
	{ 1.5f,  { 0, -8, -11, 4, 6 },      { 30, 12, 1, -8 },     { -15, 39, -26,  -15, 3,  86, 0,  -65, -30, -58 },  On(14, 60, -30, -48),  Axis,  0, 415 },
	{ 1.75f, { 0, -8, -12, 4, 6 },      { 30, 12, 1, -8 },     { -15, 39, -29,  -15, -1,  90, 0,  -65, -30, -58 },  On(14, 60, -30, -48),  Axis,  0, 595 },
	{ 2,     { -3, 1, -16, 10, 0 },     { 43, -27, 4, 0 },     { -27, 43, -30,  7, 4,  128, 0,  -68, -35, -55 },  On(14, 60, 0, -50),  Strode,  0, 712 },
	{ 2.5f,  { -6, 10, -18, 20, -6 },   { 62, -23, 7, 2 },    { -29, 33, -31,  78, -3,  172, 0,  -65, -55, -48 },  On(14, 50, 25, -55),  Strode,  0.2f, 720 },
	{ 3,     { -6, 10, -16, 20, -5 },    { 53, -20, 7, 2 },    { -22, 26, -42,  119, -7,  198, 0,  -62, -60, -48 },  On(14, 50, 25, -55),  Strode,  0.3f, 720 },
	{ 3.5f,  { -2, 3, -11, 4, -4 },     { 28, -11, 2, 0 },    { -18, 34, -32,  22, 72,  116, 4,  -62, -45, -55 },  On(18),  Braced,  0.5f, 720 },
	{ 4,     { 2, -2, -7, -12, -3 },    { -26, -7, -2, 0 },   { -5, 28, -44,  -112, 60,  0, 0,  -62, -35, -55 },  On(38),  Braced,  0.5f, 720 },
};
const FRoleKey Leap[] = { // knees up, the maul over her head, and all of it comes down at once. She travels all the while, so her feet leave the ground early
	{ 0,     { 2, -2, -7, -12, -3 },    { -26, -7, -2, 0 },   { -5, 28, -44,  -112, 60,  0, 0,  -62, -35, -55 },  On(38),  Braced,  0.5f, 0 },
	{ 0.12f, { 2, 0, -15, -12, -10 },   { -28, -18, -3, 6 },  { -9, 27, -36,  -84, 82,  0, 10,  -65, -20, -50 },  On(33),  { 1,  18, -12, 0, -14, 20,  -15, 14, 0, 4, 20 },  0.3f, 0 },
	{ 0.52f, { 2, -2, 34, -10, 8 },     { -14, 16, -4, -2 },  { -6, 27, 31,  7, 125,  0, 35,  -75, 28, 5 },  On(19, 75, 25, 5),  { 1,  12, -20, 48, 0, 40,  -12, 20, 50, 0, 10 },  0.2f, 0 },
	{ 1,     { 0, 14, -33, 0, -14 },    { 24, -43, 0, 14 },    { -16, 24, -42,  -15, -32,  -15, -122,  -65, -25, -50 },  On(14, 60, -30, -45),  Landed,  0, 0 },
	{ 1.6f,  { 0, 14, -34, 0, -15 },    { 24, -43, 0, 14 },    { -16, 24, -42,  -15, -32,  -15, -122,  -65, -25, -50 },  On(14, 60, -30, -45),  Landed,  0, 0 },
	{ 2.4f,  { 0, 14, -34, 0, -14 },    { 24, -43, 0, 10 },    { -16, 24, -42,  -15, -32,  -15, -122,  -65, -25, -50 },  On(14, 60, -30, -45),  Landed,  0, 0 },
	{ 3,     { 1, 11, -25, -4, -11 },   { 10, -29, 0, 6 },    { -15, 25, -42,  -18, -18,  -12, -108,  -64, -32, -52 },  On(19, 60, -28, -45),  { 0.4f,  18, -24, 0, -12, 34,  -17, 42, 0, 6, 0 },  0.1f, 0 },
	{ 3.5f,  { 2, 4, -13, -9, -6 },     { -18, -15, -1, 2 },  { -10, 24, -40,  -52, 26,  4, -46,  -62, -38, -55 },  On(26),  Braced,  0.4f, 0 },
	{ 4,     { 2, -2, -7, -12, -3 },    { -26, -7, -2, 0 },   { -5, 28, -44,  -112, 60,  0, 0,  -62, -35, -55 },  On(38),  Braced,  0.5f, 0 },
};
const FRoleKey Overdrive[] = { // wrung tight against the chest, then thrown open
	{ 0,     { 2, -2, -7, -12, -3 },    { -26, -7, -2, 0 },   { -5, 28, -44,  -112, 60,  0, 0,  -62, -35, -55 },  On(38),  Braced,  0.5f, 0 },
	{ 1,     { 0, 0, -17, 0, -7 },      { 0, -18, 0, 9 },     { -9, 35, -46,  -40, 72,  0, -16,  -72, -15, -50 },  On(24, 72, -15, -50),  Squat,  0, 0 },
	{ 1.7f,  { 0, 1, -18, 0, -7 },      { 0, -19, 0, 10 },    { -9, 34, -47,  -40, 72,  0, -16,  -72, -15, -50 },  On(24, 72, -15, -50),  Squat,  0, 0 },
	{ 2.8f,  { 0, 3, -5, 0, 5 },        { 0, 13, 0, 13 },     { -17, 30, 1,  -62, 24,  14, 0,      -80, -10, -30 },  On(37, 80, -10, -30),  Squat,  0, 0 },
	{ 3.4f,  { 0, 3, -6, 0, 4 },        { -2, 10, 0, 10 },    { -17, 30, -3,  -64, 26,  12, 0,     -80, -12, -34 },  On(37, 80, -10, -34),  Squat,  0, 0 },
	{ 4,     { 2, -2, -7, -12, -3 },    { -26, -7, -2, 0 },   { -5, 28, -44,  -112, 60,  0, 0,  -62, -35, -55 },  On(38),  Braced,  0.5f, 0 },
};

// ---------------- the pulse staff. Left foot and left hand lead, the right hand drives the foot of the shaft.
constexpr FFeet Bladed{ 0,  12, 34, 0, 4, 0,      -19, -8, 0, 38, 0 };
constexpr FFeet Lunged{ 0,  13, 48, 0, 2, 0,      -18, -8, 0, 22, 32 };
constexpr FFeet Anchor{ 0,  17, 41, 0, 4, 0,      -24, -22, 0, 42, 0 };

const FRoleKey PulseCarry = { 0,  { 0, 0, 0, 0, 0 },  { 0, 0, 0, 0 },  { -29, 5, -52,  -6, 42,  0, -48,  -50, -75, -50 },  Off(24, 10, -50, 0, -40, 0, 0.5f),  Bladed,  0, 0 };
const FRoleKey PulseReady = { 0,  { 0, -1, -5, 12, -2 },  { 26, -5, 0, 0 },  { -23, 14, -41,  -12, 36,  0, -54,  -65, -60, -40 },  On(34),  Bladed,  0.8f, 0 };
const FRoleKey PulseSlung = { 0,  { -3, -7, -9, 20, 4 },  { 36, 9, 4, -3 },  { -27, 25, -33,  3, 112,  0, 22,  -70, -50, -30 },  On(30, 70, 0, -40),  Bladed,  0.4f, 0 };

const FRoleKey PulseBolt[] = { // a straight thrust through the top hand, and the kick that comes back
	{ 0,     { 0, -1, -5, 12, -2 },     { 26, -5, 0, 0 },     { -23, 14, -41,  -12, 36,  0, -54,   -65, -60, -40 },  On(34),  Bladed,  0.8f, 0 },
	{ 0.5f,  { -1, -5, -7, 17, 0 },     { 36, -2, 1, -1 },    { -26, 5, -36,  -12, 32,  0, -58,    -60, -75, -25 },  On(39),  Bladed,  0.9f, 0 },
	{ 1,     { 1, 9, -9, 2, -5 },       { 13, -11, -1, 0 },    { -17, 26, -29,  -4, 8,  0, -82,  -70, -45, -40 },  On(29, 60, -30, -50),  Bladed,  1, 0 },
	{ 1.9f,  { 1, 8, -8, 3, -3 },       { 8, -7, -1, 0 },     { -18, 27, -26,  -5, 21,  0, -69,    -70, -50, -38 },  On(31, 60, -30, -50),  Bladed,  1, 0 },
	{ 3,     { 0, 2, -6, 9, -2 },       { 21, -5, 0, 0 },     { -22, 17, -37,  -10, 34,  0, -56,   -66, -58, -40 },  On(34),  Bladed,  0.9f, 0 },
	{ 4,     { 0, -1, -5, 12, -2 },     { 26, -5, 0, 0 },     { -23, 14, -41,  -12, 36,  0, -54,   -65, -60, -40 },  On(34),  Bladed,  0.8f, 0 },
};
const FRoleKey PulseFlick[] = { // the second one is thrown off the side, with a turn of both wrists
	{ 0,     { 0, -1, -5, 12, -2 },     { 26, -5, 0, 0 },     { -23, 14, -41,  -12, 36,  0, -54,   -65, -60, -40 },  On(34),  Bladed,  0.8f, 0 },
	{ 0.5f,  { 2, -2, -8, 4, -1 },      { 6, -4, -4, 0 },     { -15, 21, -41,  -52, 34,  0, -40,   -70, -40, -45 },  On(35, 65, -45, -45),  Bladed,  0.9f, 0 },
	{ 1,     { -1, 7, -8, 12, -4 },     { 30, -10, 2, 0 },    { -22, 25, -33,  2, 9,  0, -80,  -68, -50, -40 },  On(30, 60, -30, -50),  Bladed,  1, 0 },
	{ 1.9f,  { -2, 6, -7, 17, -3 },     { 38, -7, 3, 0 },     { -30, 24, -32,  8, 20,  8, -70,  -66, -56, -38 },  On(30, 60, -20, -50),  Bladed,  0.9f, 0 },
	{ 3,     { -1, 1, -6, 14, -2 },     { 31, -5, 1, 0 },     { -25, 16, -38,  2, 33,  6, -56,     -66, -60, -40 },  On(33),  Bladed,  0.8f, 0 },
	{ 4,     { 0, -1, -5, 12, -2 },     { 26, -5, 0, 0 },     { -23, 14, -41,  -12, 36,  0, -54,   -65, -60, -40 },  On(34),  Bladed,  0.8f, 0 },
};
const FRoleKey PulseLob[] = { // slung over the shoulder like a stone from a sling
	{ 0,     { -3, -7, -9, 20, 4 },     { 36, 9, 4, -3 },     { -27, 25, -33,  3, 112,  0, 22,  -70, -50, -30 },  On(30, 70, 0, -40),  Bladed,  0.4f, 0 },
	{ 0.4f,  { -2, -3, -7, 16, 3 },     { 32, 8, 3, -3 },     { -28, 31, -27,  4, 106,  0, 16,  -72, -45, -30 },  On(30, 70, 0, -40),  Lunged,  0.5f, 0 },
	{ 1,     { 1, 11, -11, -2, -5 },    { 8, -8, -2, 3 },    { -26, 24, -14,  -10, 50,  0, -40,  -75, -20, -40 },  On(30, 60, -5, -45),  Lunged,  0.6f, 0 },
	{ 1.9f,  { 3, 14, -13, -10, -8 },   { 6, -18, -3, 3 },  { -20, 21, -33,  -12, 8,  0, -82,  -68, -25, -55 },  On(29, 60, -30, -50),  Lunged,  0.5f, 0 },
	{ 3,     { 2, 8, -10, 0, -5 },      { 8, -12, -1, 1 },   { -22, 20, -38,  -12, 16,  0, -74,  -66, -45, -48 },  On(30),  Lunged,  0.7f, 0 },
	{ 4,     { 0, -1, -5, 12, -2 },     { 26, -5, 0, 0 },     { -23, 14, -41,  -12, 36,  0, -54,   -65, -60, -40 },  On(34),  Bladed,  0.8f, 0 },
};
const FRoleKey Blaze[] = { // scooped up from low, as if the ember lay on the ground
	{ 0,     { 0, -1, -5, 12, -2 },     { 26, -5, 0, 0 },     { -23, 14, -41,  -12, 36,  0, -54,   -65, -60, -40 },  On(34),  Bladed,  0.8f, 0 },
	{ 0.55f, { -2, 2, -17, 18, -7 },    { 38, -19, 5, 6 },    { -25, 11, -42,  6, -8,  0, -98,  -62, -62, -40 },  On(30, 60, -25, -50),  Lunged,  0.2f, 0 },
	{ 1,     { 1, 11, -10, 4, -2 },     { 16, -8, 0, 2 },     { -22, 23, -33,  -8, 30,  0, -60,  -70, -40, -45 },  On(30, 60, -25, -50),  Lunged,  0.4f, 0 },
	{ 2,     { 2, 11, -3, -6, 3 },      { -12, 7, -3, 6 },    { -20, 30, -14,  -15, 66,  0, -24,  -76, -20, -40 },  On(31, 66, -10, -45),  Lunged,  0.4f, 0 },
	{ 3,     { 1, 7, -4, 0, 1 },        { -2, 2, -2, 3 },     { -21, 28, -24,  -15, 58,  0, -32,  -72, -35, -42 },  On(32, 64, -15, -45),  Lunged,  0.6f, 0 },
	{ 4,     { 0, -1, -5, 12, -2 },     { 26, -5, 0, 0 },     { -23, 14, -41,  -12, 36,  0, -54,   -65, -60, -40 },  On(34),  Bladed,  0.8f, 0 },
};
const FRoleKey Tether[] = { // cast like a line, then hauled tight with her whole weight
	{ 0,     { 0, -1, -5, 12, -2 },     { 26, -5, 0, 0 },     { -23, 14, -41,  -12, 36,  0, -54,   -65, -60, -40 },  On(34),  Bladed,  0.8f, 0 },
	{ 0.5f,  { 1, 1, -6, 8, 0 },        { 18, -2, 0, 0 },     { -20, 20, -30,  -14, 58,  0, -32,   -70, -45, -35 },  On(33, 65, -15, -45),  Bladed,  0.8f, 0 },
	{ 1,     { 1, 13, -12, 0, -7 },     { 20, -15, -2, 2 },   { -17, 25, -27,  -7, 1,  0, -89,  -66, -35, -50 },  On(30, 60, -35, -50),  Lunged,  1, 0 },
	{ 1.8f,  { 1, 13, -12, 0, -7 },     { 20, -15, -2, 2 },   { -17, 25, -28,  -7, -2,  0, -92,  -66, -35, -50 },  On(30, 60, -35, -50),  Lunged,  1, 0 },
	{ 3,     { -2, -8, -20, 16, 8 },   { 42, 7, 3, -4 },     { -27, 8, -39,  -10, 22,  0, -68,  -55, -78, -30 },  On(36, 66, -30, -45),  Anchor,  0.7f, 0 },
	{ 3.45f, { -2, -8, -19, 15, 7 },   { 40, 6, 3, -4 },     { -27, 9, -40,  -10, 24,  0, -66,  -55, -78, -30 },  On(36, 66, -30, -45),  Anchor,  0.7f, 0 },
	{ 4,     { 0, -1, -5, 12, -2 },     { 26, -5, 0, 0 },     { -23, 14, -41,  -12, 36,  0, -54,   -65, -60, -40 },  On(34),  Bladed,  0.8f, 0 },
};
const FRoleKey Nova[] = { // the foot of the staff is driven into the ground and the cold pushed out ahead
	{ 0,     { 0, -1, -5, 12, -2 },     { 26, -5, 0, 0 },     { -23, 14, -41,  -12, 36,  0, -54,   -65, -60, -40 },  On(34),  Bladed,  0.8f, 0 },
	{ 0.5f,  { 0, 0, -6, 8, 2 },         { 20, 5, 0, 2 },      { -26, 27, -22,  -10, 82,  0, -8,  -78, -30, -35 },  On(30, 72, -10, -40),  Bladed,  0.1f, 0 },
	{ 1,     { 0, 5, -15, 4, -7 },      { 16, -15, 0, 6 },    { -21, 33, -53,  -6, 84,  0, -6,  -74, -35, -50 },  { 0.5f, 30, 10, 26, -18, 0, 50, -55, 1, 70, -25, -45 },  Bladed,  0, 0 },
	{ 2.3f,  { 1, 9, -16, -2, -8 },     { 0, -17, -1, 6 },    { -22, 33, -53,  -4, 83,  0, -7,  -74, -35, -50 },  Off(13, 56, -11, 4, 52, -58, 1, 70, -30, -45),  Bladed,  0, 0 },
	{ 3,     { 1, 8, -14, 0, -7 },      { 4, -14, -1, 4 },    { -27, 32, -54,  -5, 82,  0, -8,  -74, -38, -50 },  Off(14, 52, -14, 4, 46, -58, 0.9f, 70, -30, -45),  Bladed,  0.1f, 0 },
	{ 4,     { 0, -1, -5, 12, -2 },     { 26, -5, 0, 0 },     { -23, 14, -41,  -12, 36,  0, -54,   -65, -60, -40 },  On(34),  Bladed,  0.8f, 0 },
};
const FRoleKey Beam[] = { // dug in behind it and slowly driven back. At the end it lifts out of her hold
	{ 0,     { 0, -1, -5, 12, -2 },     { 26, -5, 0, 0 },     { -23, 14, -41,  -12, 36,  0, -54,   -65, -60, -40 },  On(34),  Bladed,  0.8f, 0 },
	{ 0.5f,  { -1, -5, -11, 18, 0 },    { 38, -3, 2, -1 },    { -26, 7, -38,  -12, 24,  0, -66,    -58, -75, -30 },  On(38, 64, -30, -45),  Anchor,  0.9f, 0 },
	{ 1,     { 0, 9, -16, 12, -7 },     { 30, -17, 1, 2 },    { -20, 23, -34,  -6, 2,  0, -88,  -62, -62, -42 },  On(30, 62, -35, -50),  Anchor,  1, 0 },
	{ 1.1f,  { 0, 5, -17, 14, -5 },     { 33, -13, 1, 1 },    { -22, 20, -33,  -7, 4,  0, -86,  -60, -66, -40 },  On(30, 62, -35, -50),  Anchor,  1, 0 },
	{ 1.5f,  { -1, 6, -18, 14, -6 },    { 33, -15, 2, 1 },    { -22, 20, -34,  -7, 2,  0, -88,  -60, -66, -40 },  On(30, 62, -35, -50),  Anchor,  1, 0 },
	{ 1.95f, { -1, 1, -18, 16, -3 },    { 32, -10, 2, 0 },    { -23, 17, -33,  -8, 4,  0, -86,  -58, -68, -38 },  On(31, 62, -35, -50),  Anchor,  1, 0 },
	{ 2.4f,  { -1, -5, -12, 18, 4 },    { 38, 4, 2, 0 },      { -25, 14, -24,  -12, 42,  0, -48,   -66, -60, -25 },  On(35, 64, -20, -45),  Anchor,  0.9f, 0 },
	{ 3,     { -1, -4, -9, 15, 1 },     { 33, 0, 1, 0 },      { -24, 14, -32,  -12, 42,  0, -48,   -66, -60, -34 },  On(34),  Anchor,  0.8f, 0 },
	{ 4,     { 0, -1, -5, 12, -2 },     { 26, -5, 0, 0 },     { -23, 14, -41,  -12, 36,  0, -54,   -65, -60, -40 },  On(34),  Bladed,  0.8f, 0 },
};

// ---------------- the Mender's staff. It stays near the ground in the right hand and the left one does the fine work.
constexpr FFeet Open1{ 0,   14, 28, 0, 0, 0,      -18, 2, 0, 28, 0 };
constexpr FFeet Reach1{ 0,  13, 46, 0, 0, 0,      -18, 2, 0, 24, 26 };
constexpr FFeet Wide1{ 0,   24, 14, 0, -16, 0,    -24, 12, 0, 18, 0 };
constexpr FFeet Toes1{ 0,   14, 20, 0, 0, 26,     -14, 16, 0, 8, 26 };

const FRoleKey MenderCarry = { 0,  { 0, 0, 0, 0, 0 },  { 0, 0, 0, 0 },  { -31, 13, -46,  -4, 76,  0, -14,  -60, -65, -50 },  Off(24, 10, -50, 0, -40, 0, 0.5f),  Open1,  0, 0 };
const FRoleKey MenderReady = { 0,  { 0, -1, -4, 7, -1 },  { 15, -3, 0, 0 },  { -30, 20, -42,  -8, 68,  0, -22,  -66, -60, -45 },  Off(13, 36, -26, 14, 18, 62, 0.8f),  Open1,  0.3f, 0 };
const FRoleKey MenderMend = { 0,   { 0, 3, -8, 8, -4 },  { 18, -8, 0, 2 },  { -25, 25, -38,  -12, 26,  0, -64,  -66, -58, -42 },  Off(7, 50, -14, 2, 40, -70, 1, 70, -30, -50),  Open1,  1, 0 };

const FRoleKey MenderBolt[] = { // the head of the staff nods and a light leaves it
	{ 0,     { 0, -1, -4, 7, -1 },      { 15, -3, 0, 0 },     { -30, 20, -42,  -8, 68,  0, -22,    -66, -60, -45 },  Off(13, 36, -26, 14, 18, 62, 0.8f),  Open1,  0.3f, 0 },
	{ 0.5f,  { -1, -3, -5, 11, 0 },     { 24, 0, 1, 0 },      { -33, 15, -35,  -8, 80,  0, -10,    -68, -60, -35 },  Off(13, 42, -20, 8, 24, 40, 0.8f),  Open1,  0.5f, 0 },
	{ 1,     { 1, 6, -6, 1, -3 },       { -1, -8, -1, 2 },    { -22, 35, -32,  -5, 30,  0, -60,    -72, -40, -42 },  Off(22, 28, -32, 24, 10, 70, 0.7f),  Open1,  0.9f, 0 },
	{ 1.9f,  { 1, 6, -6, 0, -3 },       { -4, -8, -1, 2 },    { -21, 36, -35,  -5, 24,  0, -66,    -72, -40, -45 },  Off(25, 24, -35, 28, 6, 74, 0.7f),  Open1,  0.8f, 0 },
	{ 3,     { 0, 2, -5, 4, -2 },       { 8, -5, 0, 1 },      { -27, 26, -40,  -7, 52,  0, -38,    -68, -54, -45 },  Off(18, 31, -30, 20, 13, 66, 0.8f),  Open1,  0.5f, 0 },
	{ 4,     { 0, -1, -4, 7, -1 },      { 15, -3, 0, 0 },     { -30, 20, -42,  -8, 68,  0, -22,    -66, -60, -45 },  Off(13, 36, -26, 14, 18, 62, 0.8f),  Open1,  0.3f, 0 },
};
const FRoleKey MenderPush[] = { // the second one is sent off the open palm
	{ 0,     { 0, -1, -4, 7, -1 },      { 15, -3, 0, 0 },     { -30, 20, -42,  -8, 68,  0, -22,    -66, -60, -45 },  Off(13, 36, -26, 14, 18, 62, 0.8f),  Open1,  0.3f, 0 },
	{ 0.5f,  { 1, -2, -5, 2, 0 },       { 4, -1, 0, 0 },      { -29, 22, -40,  -8, 66,  0, -24,  -68, -56, -45 },  Off(18, 24, -18, 10, 42, -30, 0.9f),  Open1,  0.6f, 0 },
	{ 1,     { 0, 6, -7, 13, -3 },      { 31, -8, 1, 1 },     { -33, 13, -41,  -6, 60,  0, -30,  -60, -72, -40 },  Off(3, 60, -8, 4, 56, -58, 1, 70, -35, -50),  Open1,  1, 0 },
	{ 1.9f,  { 0, 6, -7, 14, -3 },      { 33, -8, 1, 1 },     { -33, 12, -41,  -6, 59,  0, -31,  -60, -72, -40 },  Off(3, 61, -10, 4, 50, -58, 1, 70, -35, -50),  Open1,  0.9f, 0 },
	{ 3,     { 0, 2, -5, 10, -2 },      { 23, -5, 0, 0 },     { -31, 17, -42,  -7, 64,  0, -26,    -64, -65, -43 },  Off(8, 47, -19, 7, 36, -10, 0.9f),  Open1,  0.6f, 0 },
	{ 4,     { 0, -1, -4, 7, -1 },      { 15, -3, 0, 0 },     { -30, 20, -42,  -8, 68,  0, -22,    -66, -60, -45 },  Off(13, 36, -26, 14, 18, 62, 0.8f),  Open1,  0.3f, 0 },
};
const FRoleKey Circle[] = { // she goes down beside the staff and lays her hand over the ground
	{ 0,     { 0, -1, -4, 7, -1 },      { 15, -3, 0, 0 },     { -30, 20, -42,  -8, 68,  0, -22,    -66, -60, -45 },  Off(13, 36, -26, 14, 18, 62, 0.8f),  Open1,  0.3f, 0 },
	{ 0.45f, { 0, 0, -3, 8, 0 },        { 18, 1, 0, 2 },      { -28, 27, -28,  -6, 82,  0, -8,     -74, -45, -38 },  Off(15, 38, -8, 10, 20, -40, 0.9f),  Reach1,  0.1f, 0 },
	{ 1,     { 1, 10, -25, 2, -10 },    { 6, -27, 0, 11 },    { -27, 32, -44,  -4, 84,  0, -6,  -72, -40, -45 },  Off(10, 46, -36, 6, -12, -66, 1, 70, -35, -30),  Reach1,  0, 0 },
	{ 2,     { 1, 11, -30, 1, -12 },    { 2, -32, 0, 12 },    { -27, 32, -39,  -4, 84,  0, -6,  -72, -40, -42 },  Off(10, 47, -43, 4, -18, -66, 1, 70, -35, -30),  Reach1,  0, 0 },
	{ 3,     { 1, 10, -27, 3, -11 },    { 5, -28, 0, 8 },     { -31, 31, -42,  -5, 83,  0, -7,  -72, -42, -44 },  Off(12, 45, -40, 8, -14, -70, 1, 70, -35, -30),  Reach1,  0, 0 },
	{ 4,     { 0, -1, -4, 7, -1 },      { 15, -3, 0, 0 },     { -30, 20, -42,  -8, 68,  0, -22,    -66, -60, -45 },  Off(13, 36, -26, 14, 18, 62, 0.8f),  Open1,  0.3f, 0 },
};
const FRoleKey Purge[] = { // gathered in, then both arms thrown wide
	{ 0,     { 0, -1, -4, 7, -1 },      { 15, -3, 0, 0 },     { -30, 20, -42,  -8, 68,  0, -22,    -66, -60, -45 },  Off(13, 36, -26, 14, 18, 62, 0.8f),  Open1,  0.3f, 0 },
	{ 0.55f, { 0, 0, -12, 2, -5 },      { 4, -14, 0, 6 },     { -23, 28, -38,  -8, 84,  0, -6,  -74, -35, -45 },  Off(4, 27, -27, 48, 14, 30, 0.5f, 72, -25, -45),  Wide1,  0, 0 },
	{ 1,     { 0, 2, -6, 0, 3 },        { 0, 7, 0, 8 },       { -38, 25, -9,  22, 76,  0, -14,  -80, -25, -35 },  Off(39, 24, -4, -12, 30, 52, 1, 80, -25, -40),  Wide1,  0, 0 },
	{ 1.9f,  { 0, 2, -4, 0, 5 },        { 0, 12, 0, 10 },     { -44, 20, 2,  32, 70,  0, -20,  -80, -25, -30 },  Off(46, 17, 5, -32, 36, 56, 1, 80, -25, -40),  Wide1,  0, 0 },
	{ 3,     { 0, 1, -5, 3, 2 },        { 5, 5, 0, 5 },       { -38, 21, -18,  14, 71,  0, -19,  -74, -42, -38 },  Off(33, 27, -14, -4, 26, 56, 0.9f, 76, -28, -45),  Wide1,  0.1f, 0 },
	{ 4,     { 0, -1, -4, 7, -1 },      { 15, -3, 0, 0 },     { -30, 20, -42,  -8, 68,  0, -22,    -66, -60, -45 },  Off(13, 36, -26, 14, 18, 62, 0.8f),  Open1,  0.3f, 0 },
};
const FRoleKey Mark[] = { // she points it out, the staff held back out of the way
	{ 0,     { 0, -1, -4, 7, -1 },      { 15, -3, 0, 0 },     { -30, 20, -42,  -8, 68,  0, -22,    -66, -60, -45 },  Off(13, 36, -26, 14, 18, 62, 0.8f),  Open1,  0.3f, 0 },
	{ 0.5f,  { 1, -2, -4, 6, 0 },       { 14, 0, 0, 0 },      { -31, 17, -43,  -4, 72,  0, -18,  -64, -65, -45 },  Off(10, 32, -6, 4, 46, 0, 1.4f, 75, -20, -40),  Open1,  0.6f, 0 },
	{ 1,     { 0, 5, -6, 15, -3 },      { 40, -6, 1, 0 },     { -35, 6, -43,  10, 66,  0, -24,  -52, -80, -40 },  Off(5, 70, 4, 7, 2, -30, 2, 75, -25, -45),  Open1,  1, 0 },
	{ 2.4f,  { 0, 5, -6, 15, -3 },      { 41, -6, 1, 0 },     { -35, 5, -43,  10, 66,  0, -24,  -52, -80, -40 },  Off(5, 70, 3, 7, 0, -30, 2, 75, -25, -45),  Open1,  1, 0 },
	{ 3,     { 0, 3, -5, 12, -2 },      { 32, -5, 0, 0 },     { -33, 11, -43,  3, 67,  0, -23,  -58, -72, -42 },  Off(8, 56, -7, 7, 4, 0, 1.7f, 74, -27, -46),  Open1,  0.8f, 0 },
	{ 4,     { 0, -1, -4, 7, -1 },      { 15, -3, 0, 0 },     { -30, 20, -42,  -8, 68,  0, -22,    -66, -60, -45 },  Off(13, 36, -26, 14, 18, 62, 0.8f),  Open1,  0.3f, 0 },
};
const FRoleKey Beacon[] = { // both hands lift it as high as she can, up on her toes
	{ 0,     { 0, -1, -4, 7, -1 },      { 15, -3, 0, 0 },     { -30, 20, -42,  -8, 68,  0, -22,    -66, -60, -45 },  Off(13, 36, -26, 14, 18, 62, 0.8f),  Open1,  0.3f, 0 },
	{ 0.5f,  { 0, 1, -14, 2, -5 },      { 4, -12, 0, 2 },     { -22, 30, -45,  -4, 86,  0, -4,  -74, -35, -45 },  On(28, 72, -30, -45),  Open1,  0, 0 },
	{ 1,     { 0, 3, 1, 0, 1 },         { 0, 5, 0, 12 },      { -7, 33, 3,  -2, 90,  0, 0,         -82, -5, -25 },  On(27, 80, -5, -25),  Toes1,  0, 0 },
	{ 2.2f,  { 0, 3, 5, 0, 2 },         { 0, 8, 0, 16 },      { -6, 31, 12,  -2, 91,  0, 1,        -84, 5, -15 },  On(27, 82, 5, -15),  Toes1,  0, 0 },
	{ 3,     { 0, 3, 4, 0, 2 },         { 0, 7, 0, 15 },      { -6, 31, 10,  -2, 91,  0, 1,        -84, 5, -15 },  On(27, 82, 5, -15),  Toes1,  0, 0 },
	{ 3.5f,  { 0, 2, -3, 3, 0 },        { 6, 1, 0, 6 },       { -23, 29, -25,  -4, 84,  0, -6,  -76, -30, -38 },  { 0.3f, 27, 8, 34, -10, 8, 24, 20, 0.5f, 74, -20, -42 },  Open1,  0.1f, 0 },
	{ 4,     { 0, -1, -4, 7, -1 },      { 15, -3, 0, 0 },     { -30, 20, -42,  -8, 68,  0, -22,    -66, -60, -45 },  Off(13, 36, -26, 14, 18, 62, 0.8f),  Open1,  0.3f, 0 },
};
// <<< keys

struct FTrack { const FRoleKey* Keys; int32 Num; float Through; float Release; }; // seconds of follow-through, and the phase where the body starts to let go
#define CALYX_TRACK(Name, Through, Release) { Name, UE_ARRAY_COUNT(Name), Through, Release }
// >>> tracks
const FTrack Tracks[] = { // from ECalAction::MaulSwing on
	CALYX_TRACK(MaulSwing, 0.6f, 3.3f), CALYX_TRACK(MaulSmash, 0.6f, 3.3f), CALYX_TRACK(Cleave, 0.7f, 3.3f), CALYX_TRACK(Whirlwind, 0.6f, 3.3f), CALYX_TRACK(Leap, 0.65f, 3.3f), CALYX_TRACK(Overdrive, 0.65f, 3.3f),
	CALYX_TRACK(PulseBolt, 0.35f, 3.1f), CALYX_TRACK(PulseLob, 0.45f, 3.1f), CALYX_TRACK(Blaze, 0.5f, 3.2f), CALYX_TRACK(Tether, 0.6f, 3.4f), CALYX_TRACK(Nova, 0.55f, 3.3f), CALYX_TRACK(Beam, 0.5f, 3.2f),
	CALYX_TRACK(MenderBolt, 0.35f, 3.1f), { nullptr, 0, 0, 3 }, CALYX_TRACK(Circle, 0.65f, 3.4f), CALYX_TRACK(Purge, 0.55f, 3.3f), CALYX_TRACK(Mark, 0.5f, 3.3f), CALYX_TRACK(Beacon, 0.75f, 3.5f),
	// The other way of a blow.
	CALYX_TRACK(MaulBack, 0.55f, 3.3f), CALYX_TRACK(PulseFlick, 0.35f, 3.1f), CALYX_TRACK(MenderPush, 0.35f, 3.1f), CALYX_TRACK(CleaveBack, 0.6f, 3.3f),
};
// <<< tracks
#undef CALYX_TRACK
constexpr int32 FirstAction = (int32)ECalAction::MaulSwing, OtherTracks = CalyxWeapons::ActionCount - FirstAction;
static_assert(UE_ARRAY_COUNT(Tracks) == OtherTracks + 4);

float When(const FCalMove& M, const FTrack& K, float At)
{
	if (At <= 1) return M.WindupSec * At;
	if (At <= 2) return FMath::Lerp(M.WindupSec, M.RecoveryStartSec, At - 1);
	if (At <= 3) return FMath::Lerp(M.RecoveryStartSec, M.DurationSec, At - 2);
	return M.DurationSec + K.Through * (At - 3);
}

const float* Values(const FRoleKey& K) { return reinterpret_cast<const float*>(&K) + 1; } // the key is nothing but floats, in the order of the channels

FRolePose Flat(const FRoleKey& K)
{
	FRolePose Out;
	FMemory::Memcpy(Out.V, Values(K), sizeof(Out.V));
	return Out;
}

/** Monotone cubic through the keys: limbs ease through them and never swing past one. */
void Sample(const FCalMove& M, const FTrack& K, float T, FRolePose& Out)
{
	int32 I = 0;
	while (I < K.Num - 2 && T > When(M, K, K.Keys[I + 1].At)) ++I;
	const float *A = Values(K.Keys[I]), *B = Values(K.Keys[I + 1]), *Before = I > 0 ? Values(K.Keys[I - 1]) : nullptr, *After = I + 2 < K.Num ? Values(K.Keys[I + 2]) : nullptr;
	const float TA = When(M, K, K.Keys[I].At), TB = When(M, K, K.Keys[I + 1].At), H = FMath::Max(TB - TA, 1e-3f);
	const float H0 = Before ? FMath::Max(TA - When(M, K, K.Keys[I - 1].At), 1e-3f) : 1, H1 = After ? FMath::Max(When(M, K, K.Keys[I + 2].At) - TB, 1e-3f) : 1;
	auto Slope = [](float S0, float S1, float L0, float L1)
	{
		if (S0 * S1 <= 0) return 0.f;
		const float W0 = 2 * L1 + L0, W1 = L1 + 2 * L0;
		return (W0 + W1) / (W0 / S0 + W1 / S1);
	};
	const float X = FMath::Clamp((T - TA) / H, 0.f, 1.f), X2 = X * X, X3 = X2 * X;
	for (int32 C = 0; C < P::Num; ++C)
	{
		const float Rise = (B[C] - A[C]) / H;
		const float SA = Before ? Slope((A[C] - Before[C]) / H0, Rise, H0, H) : 0, SB = After ? Slope(Rise, (After[C] - B[C]) / H1, H, H1) : 0;
		Out.V[C] = (2 * X3 - 3 * X2 + 1) * A[C] + (X3 - 2 * X2 + X) * H * SA + (3 * X2 - 2 * X3) * B[C] + (X3 - X2) * H * SB;
	}
}

void Ease(float& X, float& V, float Target, float W, float Dt, float Damping = 1)
{
	const float F = 1 + 2 * Dt * W * Damping, H = Dt * W * W, D = 1 / (F + Dt * H), N = (F * X + Dt * V + Dt * H * Target) * D;
	V = (V + H * (Target - X)) * D;
	X = N;
}

const FCalMove& MoveOf(ECalAction Act) { return CalyxWeapons::Get(Act); }
}

const FRolePose& FRoleLayer::Carry(ECalyxWeapon Weapon)
{
	static const FRolePose All[3] = { CalyxRole::Flat(CalyxRole::MaulCarry), CalyxRole::Flat(CalyxRole::PulseCarry), CalyxRole::Flat(CalyxRole::MenderCarry) };
	return All[Weapon == ECalyxWeapon::Pulse ? 1 : Weapon == ECalyxWeapon::Mender ? 2 : 0];
}

/** Takes up a blow. At is how far into it she is: another player's can arrive a little late. */
void FRoleLayer::Begin(const FCalyxPoseInput& In, float At)
{
	using namespace CalyxRole;
	const ECalAction Last = Act;
	Act = In.Action;
	const int32 Row = (int32)Act - FirstAction;
	// A staff's primary casts take turns while they follow on from each other. The maul comes back from the side its weight is on.
	const int32 Pair = Act == ECalAction::MaulSwing ? 0 : Act == ECalAction::PulseBolt ? 1 : Act == ECalAction::MenderBolt ? 2 : Act == ECalAction::Cleave ? 3 : -1;
	const bool bMaul = Pair == 0 || Pair == 3;
	bOther = Pair >= 0 && Weight > 0.3f && (bMaul ? Pose[FRolePose::STurn] > 45 : Last == Act && !bOther);
	Track = bOther ? OtherTracks + Pair : Row;
	const FTrack& K = Tracks[Track];
	const FCalMove& M = MoveOf(Act);

	// Join the path no later than the end of the backswing, so the blow itself is always the whole one.
	EnterAt = At;
	JoinAt = FMath::Max(When(M, K, K.Keys[1].At), At + 0.06f);
	Sample(M, K, JoinAt, Join);
	Start = Weight > 0.02f ? Pose : Flat(K.Keys[0]);
	if (FMath::Abs(Start[FRolePose::STurn] - Join[FRolePose::STurn]) > 150) // too far to haul it in that time: go straight into the blow
	{
		JoinAt = FMath::Max(JoinAt, When(M, K, 1));
		Sample(M, K, JoinAt, Join);
	}
	FRolePose Next;
	Sample(M, K, JoinAt + 0.004f, Next);
	const float H = JoinAt - EnterAt;
	for (int32 C = 0; C < FRolePose::Num; ++C)
	{
		JoinV.V[C] = (Next.V[C] - Join.V[C]) / 0.004f;
		// What moves keeps moving, but not so fast that it would fly past the backswing.
		const float Most = 2.5f * FMath::Abs(Join.V[C] - Start.V[C]) + 3;
		StartV.V[C] = Weight > 0.02f ? FMath::Clamp(Speed.V[C] * H, -Most, Most) / H : 0.f;
	}
	FromWeight = Weight - 1;
	FromTime = 0;
	Hold = HoldV = Load = LoadV = Mend = MendV = 0; // all of it is in Start now
	Cut = 1;
}

void FRoleLayer::Path(float T, FRolePose& Out) const
{
	using namespace CalyxRole;
	Sample(MoveOf(Act), Tracks[Track], T, Out);
	if (T >= JoinAt) return;
	const float Spin = Out[FRolePose::Spin], H = JoinAt - EnterAt, X = FMath::Clamp((T - EnterAt) / H, 0.f, 1.f), X2 = X * X, X3 = X2 * X;
	for (int32 C = 0; C < FRolePose::Num; ++C)
		Out.V[C] = (2 * X3 - 3 * X2 + 1) * Start.V[C] + (X3 - 2 * X2 + X) * H * StartV.V[C] + (3 * X2 - 2 * X3) * Join.V[C] + (X3 - X2) * H * JoinV.V[C];
	Out.V[FRolePose::Spin] = Spin;
	if (Kind == ECalyxWeapon::Maul)
	{
		// Hauled right across from her right side, the maul goes over the top, or its foot would pass through her waist.
		const float A = Start[FRolePose::STurn], B = Join[FRolePose::STurn];
		const float Over = 28.9f * X3 * FMath::Square(1 - X) * FMath::SmoothStep(70.f, 150.f, FMath::Abs(B - A)) * FMath::SmoothStep(40.f, 90.f, FMath::Max(A, B)); // 1 at its highest
		Out.V[FRolePose::RY] += 8 * Over;
		Out.V[FRolePose::SPitch] += 65 * Over;
		Out.V[FRolePose::Lean] -= 5 * Over;
	}
}

float FRoleLayer::Phase() const
{
	const FCalMove& M = CalyxWeapons::Get(Act);
	if (Age < M.WindupSec) return Age / M.WindupSec;
	if (Age < M.RecoveryStartSec) return 1 + (Age - M.WindupSec) / FMath::Max(M.RecoveryStartSec - M.WindupSec, 1e-3f);
	if (Age < M.DurationSec) return 2 + (Age - M.RecoveryStartSec) / FMath::Max(M.DurationSec - M.RecoveryStartSec, 1e-3f);
	return FMath::Min(3 + (Age - M.DurationSec) / FMath::Max(CalyxRole::Tracks[Track].Through, 0.05f), 4.f);
}

void FRoleLayer::Step(const FCalyxPoseInput& In, float Dt)
{
	using namespace CalyxRole;
	const bool bHeld = Draws(In.Held);
	// The numbers stay with the old weapon until they have faded.
	if (bHeld && In.Held != Kind && (Weight <= 0.01f || In.SwapTime > 0.17f)) { *this = FRoleLayer(); Kind = In.Held; }
	const bool bMine = bHeld && In.Held == Kind, bBroken = !bMine || In.DodgeTime >= 0 || In.SwapTime >= 0;
	const bool bKnown = bMine && In.Action != ECalAction::None && CalyxWeapons::IsValid(In.Action) && CalyxWeapons::WeaponFor(In.Action) == Kind;
	const bool bMend = bKnown && In.Action == ECalAction::HealBeam && !bBroken; // held for as long as it is wanted, so it is a stance and not a blow
	const bool bBlow = bKnown && In.Action != ECalAction::HealBeam;
	const bool bLoading = bMine && In.bCharging && !bBroken;
	const float Pace = FMath::Clamp(In.ActionPace, 0.25f, 4.f), Fed = FMath::Max(In.ActionAge, 0.f) * Pace;
	const FRolePose Was = Pose;
	const float WasWeight = Weight;

	// ---- the blow, and the follow-through this layer plays by itself once the input has moved on
	if (bBlow && !bBroken && (In.Action != FedAct || Fed + 0.02f < FedAge))
	{
		Begin(In, Fed);
		Age = Fed;
	}
	else if (bBlow && In.ActionAge >= 0) Age = Fed;
	else Age += Dt * Pace;
	const FCalMove& Move = CalyxWeapons::Get(Act);
	if (Act != ECalAction::None && (bBroken || (!bBlow && Age < Move.DurationSec * 0.85f) || ((bLoading || bMend) && Age > Move.RecoveryStartSec) || Cut < 1)) Cut = FMath::Max(Cut - Dt * (bBroken ? 8 : 7), 0.f);
	FedAct = bBlow ? In.Action : ECalAction::None;
	FedAge = bBlow ? Fed : -1.f;

	FRolePose Out;
	float Clip = 0, Around = 0;
	if (Act != ECalAction::None)
	{
		const FTrack& K = Tracks[Track];
		FromTime += Dt;
		Path(Age, Out);
		const float Remains = 1 - FMath::SmoothStep(When(Move, K, K.Release), When(Move, K, 4), Age);
		const float Fade = 1 - FMath::SmoothStep(0.f, FMath::Clamp(Move.WindupSec * 0.6f, 0.06f, 0.1f), FromTime);
		Clip = FMath::Clamp(Remains + FromWeight * Fade, 0.f, 1.f) * FMath::SmoothStep(0.f, 1.f, Cut);
		Around = Out[FRolePose::Spin];
		if (Remains <= 0 || Cut <= 0) { Act = ECalAction::None; Clip = 0; Around = 0; }
	}

	// ---- the turning body. Broken off, she carries on round the way she was going and comes to rest facing ahead
	if (Act == ECalAction::Whirlwind && Cut >= 1)
	{
		if (bTurning && Dt > 1e-4f) SpinV = FMath::Clamp((Around - Turned) / Dt, -900.f, 900.f);
		Turned = Around;
		bTurning = true;
	}
	else
	{
		if (bTurning)
		{
			bTurning = false;
			Turned = FRotator::NormalizeAxis(Turned);
			if (SpinV > 200 && Turned > 75) Turned -= 360;
		}
		Ease(Turned, SpinV, 0, 13, Dt);
		if (FMath::Abs(Turned) < 0.05f && FMath::Abs(SpinV) < 1) Turned = SpinV = 0;
	}

	// ---- what is held between blows: on guard, a charge building up, or the beam that mends
	const float Ready = bLoading || bMend ? 1.f : bMine && !bBroken ? FMath::Clamp(In.Aim, 0.f, 1.f) : 0.f;
	Ease(Hold, HoldV, Ready, bLoading || bMend ? 24.f : 12.f, Dt);
	Ease(Load, LoadV, bLoading ? FMath::SmoothStep(0.f, 0.9f, FMath::Max(In.Charge, 0.12f)) : 0.f, bLoading ? 17.f : 9.f, Dt); // heavy things get going slowly
	Ease(Mend, MendV, bMend ? 1.f : 0.f, bMend ? 17.f : 9.f, Dt);
	if (Hold < 0.002f && Ready <= 0) Hold = HoldV = 0;
	// All of it is gone by the time the weapon changes places with the one on her back.
	const float Away = bMine || In.SwapTime < 0 ? 1.f : 1 - FMath::SmoothStep(0.f, 0.17f, In.SwapTime);
	const float HoldPart = FMath::Clamp(Hold, 0.f, 1.f) * (1 - Clip) * Away;
	Clip *= Away;
	Weight = HoldPart + Clip;
	Blow = Weight > 0 ? Clip / Weight : 0.f;
	if (Weight <= 0) { Weight = 0; Load = LoadV = Mend = MendV = 0; Speed = FRolePose(); return; }

	const FRoleKey& Calm = Kind == ECalyxWeapon::Maul ? MaulReady : Kind == ECalyxWeapon::Pulse ? PulseReady : MenderReady;
	const FRoleKey& Most = Kind == ECalyxWeapon::Maul ? MaulRaised : Kind == ECalyxWeapon::Pulse ? PulseSlung : MenderMend;
	const float Full = FMath::Clamp(Kind == ECalyxWeapon::Mender ? Mend : Load, 0.f, 1.f);
	FRolePose Rest = Flat(Calm), Top = Flat(Most);
	Breath = FMath::Fmod(Breath + Dt, 60.f * UE_PI);
	for (int32 C = 0; C < FRolePose::Num; ++C) Rest.V[C] = FMath::Lerp(Rest.V[C], Top.V[C], Full);
	Rest.V[FRolePose::RZ] += 0.7f * FMath::Sin(Breath * 2.2f);
	Rest.V[FRolePose::SPitch] += (Kind == ECalyxWeapon::Maul ? 0.8f : 1.4f) * FMath::Sin(Breath * 1.1f);
	Rest.V[FRolePose::Lean] += 0.6f * FMath::Sin(Breath * 2.2f - 0.6f);
	Rest.V[FRolePose::LZ] += 1.2f * FMath::Sin(Breath * 1.7f) * (1 + Mend);

	for (int32 C = 0; C < FRolePose::Num; ++C) Pose.V[C] = (Rest.V[C] * HoldPart + Out.V[C] * Clip) / Weight;
	// On the way round the right foot comes down to push off each half turn.
	if (Act == ECalAction::Whirlwind) Pose.V[FRolePose::FRZ] *= FMath::Square(FMath::Sin(FMath::DegreesToRadians(Turned)));

	if (WasWeight > 0.02f && Dt > 1e-4f)
	{
		for (int32 C = 0; C < FRolePose::Num; ++C) Speed.V[C] = FMath::Lerp(Speed.V[C], (Pose.V[C] - Was.V[C]) / Dt, 0.6f);
	}
	else Speed = FRolePose();
}
