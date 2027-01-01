#pragma once
/**
 * How the Alpha Bellow-Bull stands, breathes, vents, rams, smashes and breaks, as plain arithmetic with no engine types and
 * no allocation. bull_check.py compiles this alone.
 *
 * FPoser is for everyone: give it the same FInput on a server and on a client and its Volumes() agree with what is drawn.
 * FMotion is for viewers. It holds an FPoser and adds planted hooves, vapor, dust, sparks and valves that come off.
 *
 * Centimetres and degrees in the actor's space: ground pivot, +X forward, +Y right, +Z up.
 */
#include <cmath>
#include <cstdint>
#include "FanearMotion.h" // vectors and frames only

namespace Bull
{
using Fanear::Pi; using Fanear::Rad; using Fanear::Clamp; using Fanear::Mix; using Fanear::Ramp; using Fanear::Hash;
using Fanear::V3; using Fanear::Frame; using Fanear::Move; using Fanear::Yaw; using Fanear::Pitch; using Fanear::Roll; using Fanear::Along; using Fanear::Blend;

// ------------------------------------------------------------------ the animal
constexpr int NumLegs = 4, NumSides = 2, NumRidges = 6, NumTail = 4, NumLouvres = 3, NumCaps = 3;
enum EBone : int
{
	Body, Rump, Neck, Head, Jaw, Ring, EarL, EarR,
	Louvre = 8,                           // three flaps along the throat: left, then right
	Cap = Louvre + NumLouvres * NumSides, // lids on the stacks, front to back
	NeckRam = Cap + NumCaps,              // barrel and rod: left, then right
	Tail = NeckRam + 4,
	Leg = Tail + NumTail,                 // front left, front right, rear left, rear right
	LegBones = 10,                        // blade, upper, lower, hoof, outer toe, inner toe, hip ram barrel and rod, knee ram barrel and rod
	Flank = Leg + LegBones * NumLegs,     // left, then right
	FlankBones = NumRidges + 5,           // folds from the body outwards, end board, feed barrel, feed slide, valve, torn socket
	FlankBoard = NumRidges, FlankBarrel, FlankSlide, FlankValve, FlankStub,
	NumBones = Flank + FlankBones * NumSides
};
const V3 Middle{ 10, 0, 165 }, Waist{ -72, 0, 172 }, NeckAt{ 112, 0, 190 }, HeadAt{ 172, 0, 176 }, JawAt{ 184, 0, 142 }, RingAt{ 251, 0, 145 }, TailAt{ -214, 0, 204 };
/** Left side. The right is the same across the middle. */
const V3 Hips[2] = { { 92, 60, 146 }, { -132, 54, 142 } }, Stand[2] = { { 98, 96, 0 }, { -150, 84, 0 } };
constexpr double Ankle = 20, Upper[2] = { 73, 71 }, Lower[2] = { 70, 71 };
/** Where a chamber meets the body, and how thick one fold is when empty and when full. */
const V3 Root{ -22, 56, 168 };
constexpr double FoldShut = 7.5, FoldFull = 18.5;
/** From the middle of an end board: the seat of its valve, and the way the valve looks. */
const V3 Seat{ 38, 9, 22 };
constexpr double ValveTurn = 34; // degrees from straight out towards the front
const V3 Feed{ 66, 62, 214 }, Nozzle{ 80, 0, -25 }; // feed pipe on the body; nozzle from HeadAt
constexpr double ValveRadius = 25;
const double TailLength[NumTail] = { 22, 20, 18, 30 }, TailDown[NumTail] = { 24, 44, 62, 74 };
inline double Side(int I) { return I ? 1 : -1; }
inline V3 Flip(const V3& P, int I) { return { P.X, P.Y * Side(I), P.Z }; }

/** What the game knows. Everything runs 0 to 1 unless it says otherwise. */
struct FInput
{
	double Speed = 0;                // cm/s
	double Turn = 0;                 // degrees a second, positive to the right
	double Time = 0;                 // the synchronised clock, seconds
	double Alert = 0;
	double Charge = 0, Vent = 0;     // chambers fill and the throat heats; then the sweep
	double Brace = 0, Rush = 0;      // head down and pawing; then the ram
	double Heave = 0, Smash = 0;     // the front lifts; then it comes down, landing at SmashLands
	double Hurt = 0;                 // jumps to 1 and runs down
	double Stagger = 0;              // held at 1 while it is on its knees
	double Down = 0;                 // climbs to 1 and stays
	int Broken = 0;                  // bit 1 left valve, bit 2 right valve
	bool bCold = false;              // freezing vapor instead of hot
	bool Has(int I) const { return !(Broken & (1 << I)); }
};
/** The point in Smash at which the hooves meet the ground. */
constexpr double SmashLands = 0.25;

/** The bearings a sweep covers, degrees from straight ahead, positive to the right. Nothing once both valves are gone. */
struct FArc { double From = 0, To = 0; bool bAny = false; };
inline FArc SweepArc(int Broken)
{
	const bool bLeft = !(Broken & 1), bRight = !(Broken & 2);
	return { bLeft ? -55.0 : 0.0, bRight ? 55.0 : 0.0, bLeft || bRight };
}
/** Where the nozzle points, Vent of the way through a sweep. */
inline double SweepYaw(double Vent, int Broken)
{
	const FArc A = SweepArc(Broken); const double K = Clamp((Vent - 0.06) / 0.88, 0, 1);
	return Mix(A.From, A.To, K * 0.6 + Ramp(0, 1, K) * 0.4);
}
/** Vapor is leaving the nozzle. */
inline bool IsVenting(const FInput& In) { return In.Vent > 0.02 && In.Vent < 0.96 && (In.Broken & 3) != 3 && In.Down <= 0 && In.Stagger < 0.2; }

/** Everything that can be posed, before hooves and springs. */
struct FShape
{
	double X = 0, Y = 0, Z = 0, Pitched = 0, Rolled = 0, Turned = 0; // body, about Middle
	double WaistPitch = 0, WaistYaw = 0;
	double NeckPitch = 0, NeckYaw = 0, HeadPitch = 0, HeadYaw = 0, HeadRoll = 0;
	double JawOpen = 0, Gills = 0, Ears = 0, Lids = 0;
	double Fill[NumSides] = { 0.4, 0.4 };
	double Slack[NumSides] = {};
	double Lift = 0;                 // both front hooves, up with the body
	double PawX = 0, PawZ = 0;       // the right front hoof, scraping
	double Kneel = 0, Fold = 0;      // front knees and hocks going down
};
constexpr int NumChannels = sizeof(FShape) / sizeof(double);
inline int ChannelOf(const double FShape::* M) { const FShape S; return int(&(S.*M) - reinterpret_cast<const double*>(&S)); }

inline double Wander(double T, double Every, uint32_t Salt, double From, double To)
{
	const double K = T / Every; const int64_t N = int64_t(std::floor(K));
	return Mix(Hash(N - 1, Salt), Hash(N, Salt), Ramp(From, To, K - double(N)));
}

/** The whole animal's pose from what the game knows. No memory. */
inline FShape Shape(const FInput& In)
{
	const double A = Clamp(In.Alert, 0, 1), C = Clamp(In.Charge, 0, 1), V = Clamp(In.Vent, 0, 1), B = Clamp(In.Brace, 0, 1), R = Clamp(In.Rush, 0, 1);
	const double H = Clamp(In.Heave, 0, 1), M = Clamp(In.Smash, 0, 1), G = Clamp(In.Stagger, 0, 1), D = Clamp(In.Down, 0, 1), T = In.Time;
	const double Able = (1 - G) * (1 - D); const bool bAny = (In.Broken & 3) != 3;
	FShape S;

	// ---- at work: nose to the road, one chamber filling while the other empties
	const double Calm = std::sin(T * 1.45), Quick = std::sin(T * 2.7);
	S.Z = Mix(-4, -7, A) + 1.2 * Mix(Calm, Quick, A); S.Pitched = Mix(-1.5, 0.5, A); S.Rolled = 0.8 * std::sin(T * 0.72);
	S.NeckPitch = Mix(-19, 5, A) + 2.5 * Calm * (1 - A); S.HeadPitch = Mix(-9, -6, A) + 1.5 * Quick * A;
	S.NeckYaw = Mix(34 * (Wander(T, 5.2, 11, 0.15, 0.42) - 0.5), 0, A); S.HeadYaw = Mix(22 * (Wander(T, 3.1, 23, 0.2, 0.42) - 0.5), 0, A);
	S.Ears = 16 * (Wander(T, 1.9, 37, 0.1, 0.16) - 0.3) * (1 - A) + 12 * A; S.Lids = 8 + 8 * Calm; S.Gills = 0.08 + 0.05 * Calm;
	for (int I = 0; I < NumSides; ++I) S.Fill[I] = 0.34 + Side(I) * Mix(0.2 * Calm, 0.13 * Quick, A);
	const double TurnIn = Clamp(In.Turn, -70, 70) * Able; S.WaistYaw = -TurnIn * 0.10; S.NeckYaw += TurnIn * 0.16; S.Rolled += TurnIn * 0.02;

	// ---- drawing breath: both chambers swell, the weight sinks back, the throat opens
	if (C > 0)
	{
		const double Swell = Ramp(0.02, 0.86, C), Open = Ramp(0.40, 0.74, C), Aim = Ramp(0.5, 0.95, C), Tight = Ramp(0.78, 1, C);
		for (double& F : S.Fill) F = Mix(F, 1, Swell);
		S.X += -12 * Swell; S.Z += -7 * Swell; S.Pitched += 5 * Swell; S.WaistPitch += -3 * Swell;
		S.NeckPitch = Mix(S.NeckPitch, 15, Swell); S.HeadPitch = Mix(S.HeadPitch, -15, Swell); S.Gills = Mix(S.Gills, 1, Open); S.JawOpen += 9 * Tight; S.Lids = Mix(S.Lids, 46, Open); S.Ears = Mix(S.Ears, -18, Swell);
		const double At = bAny ? SweepYaw(0, In.Broken) * Aim : 0; S.Turned += 0.16 * At; S.NeckYaw = Mix(S.NeckYaw, 0.44 * At, Aim); S.HeadYaw = Mix(S.HeadYaw, 0.40 * At, Aim);
		S.Rolled += Tight * 0.5 * std::sin(T * 51); S.HeadPitch += Tight * 0.9 * std::sin(T * 43);
	}
	// ---- the sweep: chambers drive shut while the head carries the jet across
	if (V > 0)
	{
		const double At = bAny ? SweepYaw(V, In.Broken) : 9 * std::sin(T * 5), On = Ramp(0, 0.05, V) * (1 - Ramp(0.95, 1, V)), Left = 1 - Ramp(0.0, 1.04, V) * 0.97;
		for (double& F : S.Fill) F = Mix(0.02, 1, Left);
		S.Turned = 0.16 * At; S.NeckYaw = 0.44 * At; S.HeadYaw = 0.40 * At; S.Rolled = -0.05 * At;
		S.X = -9 * On; S.Z = -12; S.Pitched = -1.5; S.WaistPitch = 2;
		S.NeckPitch = Mix(0, -8, On) + 0.6 * On * std::sin(T * 47); S.HeadPitch = Mix(-6, 1.5, On); S.JawOpen = (bAny ? 27 : 12) * On; S.Gills = Mix(0.3, 1, On); S.Lids = 30 * On; S.Ears = -22;
	}
	// ---- the ram: brow down, two scrapes of a hoof, and everything it weighs behind it
	if (B > 0 || R > 0)
	{
		const double In1 = B > 0 ? Ramp(0, 0.3, B) : 1, Coil = B > 0 ? Ramp(0.74, 1, B) : 0, Toss = Ramp(0.8, 0.97, R), Push = R > 0 ? 1 - Toss : 0;
		S.NeckPitch = Mix(S.NeckPitch, Mix(-27, 12, Toss), In1); S.HeadPitch = Mix(S.HeadPitch, Mix(-24, 9, Toss), In1); S.NeckYaw *= 1 - In1; S.HeadYaw *= 1 - In1;
		S.Pitched += -5 * In1 + 9 * Toss; S.X += -11 * In1 * (B > 0) - 15 * Coil + 12 * Push - 10 * Toss; S.Z += -5 * In1 - 9 * Coil; S.WaistPitch += 4 * In1 - 5 * Coil - 5 * Toss; S.Ears = Mix(S.Ears, -32, In1); S.Gills = Mix(S.Gills, 0.35, In1);
		for (double& F : S.Fill) F = Mix(F, R > 0 ? 0.2 + 0.1 * std::sin(T * 13) : 0.5 + 0.2 * Coil, In1);
		static const double Scrapes[2] = { 0.18, 0.46 };
		for (const double From : Scrapes) if (B > 0) // up and forward, then hard back along the ground
		{
			const double K = Clamp((B - From) / 0.28, 0, 1); if (K <= 0 || K >= 1) continue;
			S.PawX = K < 0.45 ? 26 * Ramp(0, 0.45, K) : Mix(26, -34, Ramp(0.45, 0.8, K)) * (1 - Ramp(0.86, 1, K)); S.PawZ = K < 0.45 ? 26 * std::sin(Pi * K / 0.45 * 0.5) : 26 * (1 - Ramp(0.45, 0.55, K)) + 9 * std::sin(Pi * Ramp(0.84, 1, K));
			S.NeckYaw += 5 * std::sin(Pi * K); S.Rolled += -2.5 * std::sin(Pi * K);
		}
	}
	// ---- the smash: up over its own haunches, hang, and down
	if (H > 0 || M > 0)
	{
		const double Fell = Clamp(M / SmashLands, 0, 1), Up = H > 0 ? Ramp(0.12, 0.88, H) : 1 - Fell * Fell, Dip = H > 0 ? Ramp(0, 0.14, H) * (1 - Ramp(0.14, 0.4, H)) : 0;
		const double Land = M > 0 ? Ramp(0.20, 0.30, M) * (1 - Ramp(0.42, 1, M)) : 0, Calmer = M > 0 ? 1 - Ramp(0.6, 1, M) : Ramp(0, 0.2, H);
		// Turning about the hocks rather than the middle is what keeps the rear hooves under it.
		const double Tilt = 23 * Up + 1.5 * Up * std::sin(T * 9) * (H > 0.85); const double Arm = Middle.X - Hips[1].X;
		S.Pitched += Tilt - 8 * Land - 5 * Dip; S.X += Arm * (std::cos(Tilt * Rad) - 1) - 10 * Up; S.Z += Arm * std::sin(Tilt * Rad) - 12 * Up - 17 * Land - 12 * Dip; S.WaistPitch += -5 * Up + 4 * Land;
		S.NeckPitch = Mix(S.NeckPitch, 12 * Up - 30 * Land, Calmer); S.HeadPitch = Mix(S.HeadPitch, -24 * Up - 4 * Land, Calmer); S.NeckYaw *= 1 - Calmer; S.HeadYaw *= 1 - Calmer;
		S.Lift = H > 0 ? Ramp(0.16, 0.5, H) : 1 - Ramp(0.3, 1, Fell); S.Ears = Mix(S.Ears, -30, Calmer); S.Lids = Mix(S.Lids, 50 * Land, Calmer);
		for (double& F : S.Fill) F = Mix(F, Mix(0.85, 0.05, M > 0 ? Ramp(0.18, 0.34, M) : 0), Calmer * (M > 0 ? 1 : Up));
	}
	// ---- a chamber without its valve cannot hold anything. It hangs, and flaps at every try.
	for (int I = 0; I < NumSides; ++I) if (!In.Has(I))
	{
		const double Try = std::fabs(std::sin(T * 3.3 + I)) * (0.4 + 0.6 * std::fmax(C, V));
		S.Fill[I] = 0.07 + 0.15 * Try + 0.12 * std::fmin(1, S.Fill[I]); S.Slack[I] = 1; S.Rolled += 1.8 * Side(I) * Able;
	}
	// ---- blows
	const double Hit = Clamp(In.Hurt, 0, 1) * Able;
	S.X += -7 * Hit; S.Z += -4 * Hit; S.Pitched += 2 * Hit; S.NeckPitch += -8 * Hit; S.HeadRoll += 9 * Hit; S.Ears += -14 * Hit;
	if (G > 0)
	{
		const double Rock = std::sin(T * 2.1), K = Ramp(0, 1, G);
		S.X = Mix(S.X, 10, K); S.Z = Mix(S.Z, -33, K); S.Pitched = Mix(S.Pitched, -14 + 1.2 * Rock, K); S.Rolled = Mix(S.Rolled, 3 * Rock, K); S.Turned *= 1 - K; S.WaistPitch = Mix(S.WaistPitch, 7, K);
		S.NeckPitch = Mix(S.NeckPitch, -7 + 3 * Rock, K); S.HeadPitch = Mix(S.HeadPitch, -4, K); S.NeckYaw = Mix(S.NeckYaw, 7 * std::sin(T * 1.3), K); S.HeadYaw = Mix(S.HeadYaw, 6 * std::sin(T * 1.7), K); S.HeadRoll = Mix(S.HeadRoll, 6 * Rock, K);
		S.JawOpen = Mix(S.JawOpen, 13, K); S.Gills = Mix(S.Gills, 0.9, K); S.Lids = Mix(S.Lids, 38, K); S.Ears = Mix(S.Ears, -26, K); S.Lift *= 1 - K; S.PawX *= 1 - K; S.PawZ *= 1 - K; S.Kneel = 0.82 * K;
		for (int I = 0; I < NumSides; ++I) S.Fill[I] = Mix(S.Fill[I], 0.16 + 0.10 * std::fabs(Rock) * In.Has(I), K);
	}
	if (D > 0)
	{
		// Knees, then haunches, then the head. The chambers let go of one last breath after it is down.
		const double Knees = Ramp(0, 0.34, D), Seat01 = Ramp(0.24, 0.62, D), Rest = Ramp(0.5, 1, D), Bump = std::sin(Pi * Clamp((D - 0.62) / 0.14, 0, 1));
		S.X = Mix(S.X, 12, Knees); S.Y *= 1 - Knees; S.Z = Mix(Mix(S.Z, -46, Knees), -79, Seat01) + 3.5 * Bump; S.Pitched = Mix(Mix(S.Pitched, -15, Knees), -1.5, Seat01); S.Rolled = Mix(S.Rolled, 4.5, Rest); S.Turned = Mix(S.Turned, -3, Rest);
		S.WaistPitch = Mix(Mix(S.WaistPitch, 8, Knees), 1, Seat01); S.WaistYaw = Mix(S.WaistYaw, 5, Rest); S.NeckPitch = Mix(Mix(S.NeckPitch, 8, Knees), -20, Rest); S.NeckYaw = Mix(S.NeckYaw, 15, Rest); S.HeadPitch = Mix(S.HeadPitch, 10, Rest); S.HeadYaw = Mix(S.HeadYaw, 12, Rest); S.HeadRoll = Mix(S.HeadRoll, 11, Rest);
		S.JawOpen = Mix(S.JawOpen, 12, Knees); S.Gills = Mix(S.Gills, 0.5, Rest); S.Lids = Mix(S.Lids, 14, Rest); S.Ears = Mix(S.Ears, -40, Rest); S.Lift *= 1 - Knees; S.PawX *= 1 - Knees; S.PawZ *= 1 - Knees; S.Kneel = Mix(S.Kneel, 1, Knees); S.Fold = Seat01;
		for (int I = 0; I < NumSides; ++I) S.Fill[I] = Mix(S.Fill[I], 0.01, Ramp(0.05, 0.42, D)) + (In.Has(I) ? 0.34 : 0.1) * Ramp(0.5, 0.66, D) * (1 - Ramp(0.7, 1, D));
	}
	return S;
}

// ------------------------------------------------------------------ frames shared by the drawing and the hit shapes
inline Frame BodyFrame(const FShape& S) { return Move(Middle + V3{ S.X, S.Y, S.Z }) * Yaw(S.Turned) * Pitch(S.Pitched) * Roll(S.Rolled) * Move(Middle * -1); }
/** Like the body's, it maps points as modelled to where they are now. */
inline Frame RumpFrame(const Frame& B, const FShape& S) { return B * Move(Waist) * Yaw(S.WaistYaw) * Pitch(S.WaistPitch) * Move(Waist * -1); }
inline Frame NeckFrame(const Frame& B, const FShape& S) { return B * Move(NeckAt) * Yaw(S.NeckYaw) * Pitch(S.NeckPitch); }
inline Frame HeadFrame(const Frame& N, const FShape& S) { return N * Move(HeadAt - NeckAt) * Yaw(S.HeadYaw) * Pitch(S.HeadPitch) * Roll(S.HeadRoll); }
inline double FoldOf(double Fill) { return Mix(FoldShut, FoldFull, Fill); }
inline Frame BoardFrame(const Frame& B, const FShape& S, int I) { return B * Move({ Root.X, Side(I) * (Root.Y + NumRidges * FoldOf(S.Fill[I])), Root.Z - 3.5 * S.Slack[I] }) * Roll(4 * Side(I) * S.Slack[I]); }
/** X is the way the valve looks. */
inline Frame ValveFrame(const Frame& Board, int I) { return Board * Move(Flip(Seat, I)) * Yaw(Side(I) * (90 - ValveTurn)); }
/** How far ahead of a shoulder this high its knee meets the road. The shin then lies back along it. */
inline double KneesAt(double High) { const double Z = High - 19; return std::sqrt(std::fmax(0, Upper[0] * Upper[0] - Z * Z)); }
/** Ankle of a hoof that has not been planted anywhere in particular. */
inline V3 AnkleAt(const Frame& B, const FShape& S, int I, V3 Sole)
{
	const int R = I / 2, E = I % 2; const double Down = R ? S.Fold : S.Kneel;
	V3 P = Sole + V3{ 0, 0, Ankle };
	if (!R && E) { P.X += S.PawX; P.Z += S.PawZ; }
	const V3 Hip = B.Point(Flip(Hips[R], E)), Under = R ? V3{ Hip.X + 26, Hip.Y + 26 * Side(E), Sole.Z + Ankle } : V3{ Hip.X + KneesAt(Hip.Z - Sole.Z) - Lower[0] + 2, Hip.Y + 17 * Side(E), Sole.Z + Ankle - 2 };
	P = P + (Under - P) * Down;
	if (!R && S.Lift > 0) P = P + (B.Point({ 118, 82 * Side(E), 84 }) - P) * S.Lift;
	return P;
}
struct FLimb { V3 Hip, Knee, Foot; V3 Ahead; };
/** Front knees lead and hocks trail. A hoof out of reach is dragged. */
inline FLimb Bend(const V3& Hip, V3 Foot, const V3& Forward, int R)
{
	const double A = Upper[R], C = Lower[R]; V3 Q = Foot - Hip; double L = Q.Size();
	if (L > A + C - 1) { Foot = Hip + Q * ((A + C - 1) / L); Q = Foot - Hip; L = A + C - 1; }
	const double Least = 24; if (L < Least) { Foot = Hip + Q.Unit() * Least; Q = Foot - Hip; L = Least; }
	FLimb M; M.Hip = Hip; M.Foot = Foot; const V3 D = Q * (1 / L); M.Ahead = (Forward - D * D.Dot(Forward)).Unit();
	const double U = (A * A + L * L - C * C) / (2 * L), W = std::sqrt(std::fmax(0, A * A - U * U));
	M.Knee = Hip + D * U + M.Ahead * (R ? -W : W);
	return M;
}

// ------------------------------------------------------------------ for hit detection
enum class EForm : uint8_t { Box, Capsule, Ball };
constexpr int BodyPart = -1, LeftValve = 0, RightValve = 1, Throat = 2;
/** Half: a box's half sizes; a capsule's radius in X and half its length, caps included, in Z; a ball's radius in X. Never changes. */
struct FSpec { EForm Form; int Part; V3 Half; };
constexpr FSpec Specs[] = {
	{ EForm::Box, BodyPart, { 84, 50, 62 } },   // chest
	{ EForm::Box, BodyPart, { 66, 40, 26 } },   // hump
	{ EForm::Box, BodyPart, { 72, 50, 52 } },   // haunches
	{ EForm::Box, BodyPart, { 46, 33, 32 } },   // skull
	{ EForm::Capsule, BodyPart, { 34, 0, 58 } },// neck
	{ EForm::Capsule, Throat, { 21, 0, 46 } },
	{ EForm::Box, BodyPart, { 62, 28, 52 } }, { EForm::Box, BodyPart, { 62, 28, 52 } }, // left chamber, inner and outer half
	{ EForm::Box, BodyPart, { 62, 28, 52 } }, { EForm::Box, BodyPart, { 62, 28, 52 } },
	{ EForm::Capsule, BodyPart, { 19, 0, 74 } }, { EForm::Capsule, BodyPart, { 19, 0, 74 } }, { EForm::Capsule, BodyPart, { 19, 0, 72 } }, { EForm::Capsule, BodyPart, { 19, 0, 72 } },
	{ EForm::Ball, LeftValve, { ValveRadius, 0, 0 } }, { EForm::Ball, RightValve, { ValveRadius, 0, 0 } },
};
constexpr int NumShapes = sizeof(Specs) / sizeof(FSpec), FirstValveShape = NumShapes - 2;
struct FValve { V3 Centre, Facing; double Radius = ValveRadius; bool bOn = true; };
struct FVolumes
{
	V3 Centre;                       // the middle of the chest. Aim here
	FValve Valve[NumSides];          // where it belongs, even once it is off
	V3 ThroatAt;
	Frame NozzleAt;                  // X is the way the vapor goes
	Frame At[NumShapes];             // one for each of Specs. Ignore a valve's shape once bOn is false
};
/** Capsule frame: Z from one end to the other. */
inline Frame Rod(const V3& A, const V3& B, const V3& Near)
{
	Frame F; F.Z = (B - A).Unit(); F.Y = F.Z.Cross(Near).Unit(); F.X = F.Y.Cross(F.Z); F.P = (A + B) * 0.5; return F;
}
inline FVolumes VolumesOf(const FShape& S, int Broken)
{
	FVolumes V; const Frame B = BodyFrame(S), R = RumpFrame(B, S), N = NeckFrame(B, S), H = HeadFrame(N, S);
	V.At[0] = B * Move({ 26, 0, 172 }); V.At[1] = B * Move({ 34, 0, 252 }); V.At[2] = R * Move({ -142, 0, 176 }); V.At[3] = H * Move({ 36, 0, -4 });
	V.Centre = V.At[0].P;
	V.At[4] = Rod(B.Point(NeckAt + V3{ -14, 0, 2 }), H.P, B.Z);
	V.At[5] = Rod(B.Point({ 112, 0, 138 }), H.Point({ 14, 0, -34 }), B.Z); V.ThroatAt = V.At[5].P;
	V.NozzleAt = H * Move(Nozzle) * Pitch(-5);
	for (int I = 0; I < NumSides; ++I)
	{
		const Frame E = BoardFrame(B, S, I); const double Out = NumRidges * FoldOf(S.Fill[I]), Far = Out + 4 - 28, Near = std::fmin(28, Far);
		V.At[6 + I * 2] = B * Move({ Root.X, Side(I) * (Root.Y + Near), Root.Z }); V.At[7 + I * 2] = B * Move({ Root.X, Side(I) * (Root.Y + Far), Root.Z - 2 * S.Slack[I] });
		const Frame F = ValveFrame(E, I) * Move({ 11, 0, 0 }); V.Valve[I].Centre = F.P; V.Valve[I].Facing = F.X; V.Valve[I].bOn = !(Broken & (1 << I)); V.At[FirstValveShape + I] = F;
	}
	for (int I = 0; I < NumLegs; ++I)
	{
		const int Q = I / 2, E = I % 2; const Frame& T = Q ? R : B; const FLimb L = Bend(T.Point(Flip(Hips[Q], E)), AnkleAt(T, S, I, Flip(Stand[Q], E)), T.X, Q);
		V.At[10 + I] = Rod(L.Hip, L.Foot, T.X); V.At[10 + I].P = V.At[10 + I].P + (L.Knee - V.At[10 + I].P) * 0.3;
	}
	return V;
}

/** Height of the ground above the actor's pivot, at a point in the actor's space. */
typedef double (*FGround)(void* Context, double X, double Y);

/** The pose with its weight and the lie of the land. One for each bull, on the server and on every client. */
class FPoser
{
public:
	FShape Now;       // the pose, settled onto the ground
	FInput Last;
	void Reset() { bFresh = true; }
	void Update(const FInput& In, double Dt, FGround Ground = nullptr, void* Context = nullptr)
	{
		Dt = Clamp(Dt, 0, 0.25);
		double F[NumLegs]; for (int I = 0; I < NumLegs; ++I) F[I] = Ground ? Clamp(Ground(Context, Stand[I / 2].X, Stand[I / 2].Y * Side(I % 2)), -90, 90) : 0;
		const double Fore = (F[0] + F[1]) / 2, Hind = (F[2] + F[3]) / 2, Span = Stand[0].X - Stand[1].X, Ahead = (Middle.X - Stand[1].X) / Span;
		const double Want[3] = { Mix(Hind, Fore, Ahead), std::atan2(Fore - Hind, Span) / Rad * 0.9, std::atan2((F[0] + F[2] - F[1] - F[3]) / 2, 180) / Rad * 0.75 };
		for (int I = 0; I < 3; ++I) Land[I] = bFresh ? Want[I] : Want[I] + (Land[I] - Want[I]) * std::exp(-Dt * 7);
		const FShape Goal = Shape(In); const double* To = reinterpret_cast<const double*>(&Goal);
		if (bFresh) { for (int I = 0; I < NumChannels; ++I) { Value[I] = To[I]; Rate[I] = 0; } bFresh = false; }
		static const int HeadFrom = ChannelOf(&FShape::NeckPitch), FillFrom = HeadFrom + 9, FeetFrom = ChannelOf(&FShape::Lift);
		const bool bFall = In.Smash > 0 && In.Smash < 0.45, bAim = In.Vent > 0;
		const int Steps = int(std::ceil(Dt * 120)); const double H = Steps ? Dt / Steps : 0;
		for (int N = 0; N < Steps; ++N) for (int I = 0; I < NumChannels; ++I)
		{
			// Four tonnes answer slowly. The fall and the nozzle have to be where the game says they are.
			const double W = bFall ? 46 : I >= FeetFrom ? 24 : I >= FillFrom ? 15 : I >= HeadFrom ? (bAim ? 30 : 12) : (bAim ? 22 : 9.5), Damping = bFall ? 0.9 : I >= HeadFrom ? 0.82 : 0.78;
			Rate[I] = (Rate[I] + W * W * (To[I] - Value[I]) * H) / (1 + 2 * Damping * W * H); Value[I] += Rate[I] * H;
		}
		double* Out = reinterpret_cast<double*>(&Now); for (int I = 0; I < NumChannels; ++I) Out[I] = Value[I];
		for (double& X : Now.Fill) X = Clamp(X, -0.05, 1.06);
		Now.Lift = Clamp(Now.Lift, 0, 1); Now.Kneel = Clamp(Now.Kneel, 0, 1); Now.Fold = Clamp(Now.Fold, 0, 1); Now.PawZ = std::fmax(0, Now.PawZ); Now.JawOpen = std::fmax(-1, Now.JawOpen); Now.Lids = std::fmax(0, Now.Lids); Now.Gills = Clamp(Now.Gills, 0, 1.1);
		Now.Z += Land[0]; Now.Pitched += Clamp(Land[1], -22, 22); Now.Rolled += Clamp(Land[2], -16, 16);
		Last = In;
	}
	/** A push that the springs take up. */
	void Kick(double FShape::* Channel, double By) { Rate[ChannelOf(Channel)] += By; }
	FVolumes Volumes() const { return VolumesOf(Now, Last.Broken); }
private:
	double Value[NumChannels] = {}, Rate[NumChannels] = {}, Land[3] = {};
	bool bFresh = true;
};

// ------------------------------------------------------------------ the rig
struct FRamSpec { V3 From, To; double Barrel, Rod; };
/** Left side. Body to upper limb, upper to lower limb, body to neck, body to end board. */
const FRamSpec HipRam[2] = { { { 40, 60, 208 }, { 48, 0, -14 }, 70, 70 }, { { -160, 56, 208 }, { 48, 0, 8 }, 66, 66 } };
const FRamSpec KneeRam[2] = { { { 13, 0, -15 }, { 17, 0, -13 }, 38, 38 }, { { 13, 0, 15 }, { 17, 0, 13 }, 38, 38 } };
const FRamSpec NeckRamAt{ { 76, 30, 232 }, { 44, 25, 20 }, 51, 51 };
const FRamSpec FeedPipe{ Feed, { Seat.X + 2, Seat.Y + 1, Seat.Z + 22 }, 63, 64 };
constexpr int NumRams = NumLegs * 2 + 2 + 2;

struct FRig
{
	Frame Bones[NumBones];
	double RamLength[NumRams] = {};
	struct FExtra
	{
		V3 Ankles[NumLegs]; Frame Soles[NumLegs]; double Load[NumLegs] = { 1, 1, 1, 1 };
		double Ripple[NumSides][NumRidges] = {}, RingSwing = 0, TailYaw[NumTail] = {}, TailPitch[NumTail] = {}, EarFlick[2] = {}, CapJump[NumCaps] = {};
	};
	void Solve(const FShape& S, const FExtra& E)
	{
		const Frame B = BodyFrame(S), R = RumpFrame(B, S), N = NeckFrame(B, S), H = HeadFrame(N, S);
		Bones[Body] = B * Move(Middle); Bones[Rump] = R * Move(Waist); Bones[Neck] = N; Bones[Head] = H;
		Bones[Jaw] = H * Move(JawAt - HeadAt) * Pitch(-S.JawOpen);
		Bones[Ring] = H * Move(RingAt - HeadAt) * Pitch(-S.HeadPitch * 0.7 - S.NeckPitch * 0.7 - S.Pitched * 0.7 + E.RingSwing);
		for (int I = 0; I < 2; ++I) Bones[EarL + I] = H * Move(Flip({ 4, 27, 12 }, I)) * Yaw(Side(I) * (90 - S.Ears - E.EarFlick[I])) * Pitch(-8);
		for (int I = 0; I < NumSides; ++I) for (int K = 0; K < NumLouvres; ++K) Bones[Louvre + I * NumLouvres + K] = N * Move(Flip({ 34.0 - 15 * K, 21, -31.0 - 4 * K }, I)) * Yaw(Side(I) * (180 - 46 * Clamp(S.Gills * 1.25 - K * 0.12, 0, 1)));
		for (int K = 0; K < NumCaps; ++K) Bones[Cap + K] = B * Move({ 56.0 - 34 * K, 0, 290.0 - 3 * K - 2.5 * K * K }) * Pitch(-Clamp(S.Lids * (1 - 0.18 * K) + E.CapJump[K], 0, 72));
		for (int I = 0; I < 2; ++I) Ram(B, N, Mirror(NeckRamAt, I), Bones + NeckRam + I * 2, RamLength[NumLegs * 2 + I]);
		{
			Frame At = R * Move(TailAt) * Yaw(180); double Before = 0;
			for (int K = 0; K < NumTail; ++K) { At = At * Yaw(E.TailYaw[K]) * Pitch(-(TailDown[K] - Before) + E.TailPitch[K]); Before = TailDown[K]; Bones[Tail + K] = At; At = At * Move({ TailLength[K], 0, 0 }); }
		}
		for (int I = 0; I < NumLegs; ++I)
		{
			Frame* F = Bones + Leg + I * LegBones; const int Q = I / 2, Z = I % 2; const Frame& T = Q ? R : B; const double Down = Q ? S.Fold : S.Kneel;
			const FLimb L = Bend(T.Point(Flip(Hips[Q], Z)), E.Ankles[I], T.X, Q);
			const V3 To = L.Knee - L.Hip; const double Swing = std::atan2(To.Dot(T.X), -To.Dot(T.Z)) / Rad;
			F[0] = T * Move(Flip(Hips[Q], Z)) * Pitch(Clamp(0.34 * (Swing - RestSwing(Q)), -14, 14));
			F[1] = Along(To, L.Ahead, L.Hip); F[2] = Along(L.Foot - L.Knee, L.Ahead, L.Knee);
			const double Tuck = Q ? -14 * Down : -74 * Down - 42 * S.Lift * (1 - Down);
			F[3] = E.Soles[I] * Pitch(Tuck); F[3].P = L.Foot;
			for (int K = 0; K < 2; ++K) { const double Y = (K ? -1 : 1) * Side(Z); F[4 + K] = F[3] * Move({ 9, 12.0 * Y, -7 }) * Yaw(Y * (4 + 7 * E.Load[I])) * Pitch(-9 * (1 - E.Load[I])); }
			Ram(T, F[1], Mirror(HipRam[Q], Z), F + 6, RamLength[I * 2]); Ram(F[1], F[2], KneeRam[Q], F + 8, RamLength[I * 2 + 1]);
		}
		for (int I = 0; I < NumSides; ++I)
		{
			Frame* F = Bones + Flank + I * FlankBones; const double D = FoldOf(S.Fill[I]);
			for (int K = 0; K < NumRidges; ++K) { const double At = (K + 0.5) / NumRidges, Hang = S.Slack[I] * (7.5 * std::sin(Pi * At) + 2.5 * At + 1.4 * std::sin(K * 2.6)); F[K] = B * Move({ Root.X + 0.9 * S.Slack[I] * std::sin(K * 4.1), Side(I) * (Root.Y + D * (K + 0.5) + E.Ripple[I][K]), Root.Z - Hang }) * Roll(Side(I) * S.Slack[I] * (4 * At + 2.5 * std::sin(K * 3.3))); }
			F[FlankBoard] = BoardFrame(B, S, I);
			Ram(B, F[FlankBoard], Mirror(FeedPipe, I), F + FlankBarrel, RamLength[NumLegs * 2 + 2 + I]);
			F[FlankValve] = F[FlankStub] = ValveFrame(F[FlankBoard], I);
		}
	}
	/** The pose the mesh is modelled in. */
	void Rest() { FExtra E; for (int I = 0; I < NumLegs; ++I) { E.Soles[I] = Frame(); E.Ankles[I] = Flip(Stand[I / 2], I % 2) + V3{ 0, 0, Ankle }; } Solve(FShape(), E); }
	static double RestSwing(int Q)
	{
		static const double Was[2] = { RestAt(0), RestAt(1) }; return Was[Q];
	}
	static void Ram(const Frame& A, const Frame& B, const FRamSpec& R, Frame* Out, double& Length)
	{
		const V3 From = A.Point(R.From), To = B.Point(R.To); Length = (To - From).Size();
		Out[0] = Along(To - From, A.Z, From); Out[1] = Along(From - To, A.Z, To);
	}
	static FRamSpec Mirror(const FRamSpec& R, int I) { return { Flip(R.From, I), Flip(R.To, I), R.Barrel, R.Rod }; }
private:
	static double RestAt(int Q) { const FLimb L = Bend(Flip(Hips[Q], 1), Flip(Stand[Q], 1) + V3{ 0, 0, Ankle }, { 1, 0, 0 }, Q); return std::atan2(L.Knee.X - L.Hip.X, L.Hip.Z - L.Knee.Z) / Rad; }
};

// ------------------------------------------------------------------ what a viewer sees
class FMotion
{
public:
	static constexpr int NumSparks = 40, NumPuffs = 120;
	struct FSpark { V3 P, V; double Life = 0, Full = 1; };
	/** Kind 0 vapor, 1 dust. Heat runs 1 hot to 0 spent. Everything here is in world space. */
	struct FPuff { V3 P, V; double Age = 0, Life = 0, From = 10, To = 60, Turn = 0, Seed = 0, Thick = 1, Heat = 0; int Kind = 0; };
	struct FLook { double Size, Alpha; };
	/** How big a puff is now, as the radius of its card, and how much of what is behind it it hides. */
	static FLook LookOf(const FPuff& P) { const double K = Clamp(P.Age / std::fmax(P.Life, 1e-3), 0, 1); return { Mix(P.From, P.To, std::sqrt(K)), P.Thick * Ramp(0, P.Heat > 0.5 ? 0.008 : 0.06, K) * (1 - Ramp(0.35, 1, K)) }; }
	struct FLoose { double Age = -1, Fall = 0.5, Floor = 0, Spin = 1; Frame From; V3 V; };

	FPoser Poser;
	FRig Rig;                       // in the actor's space
	FShape Drawn;
	bool bValveShown[NumSides] = { true, true }, bStub[NumSides] = {};
	double Heat = 0, Eye = 1, Warning = 0, Lamp[NumSides] = { 1, 1 }, Embers = 1; // for the paint
	double Blast = 0;               // how hard the nozzle is blowing
	bool bCold = false;
	FSpark Sparks[NumSparks]; FPuff Puffs[NumPuffs];
	bool bSparks = false, bPuffs = false;
	int Landings = 0;               // counts smashes that have hit the ground, for camera shake and sound

	/** Places the animal as it is. Nothing that is already broken or dead makes an event of it. */
	void Reset() { bStarted = false; }

	void Update(const Frame& Where, double Dt, const FInput& In, FGround Ground = nullptr, void* Context = nullptr)
	{
		Dt = Clamp(Dt, 0, 0.2); Home = Where.Inverse(); Under = Ground; Ask = Context;
		if (!bStarted || (Where.P - Was.P).Size() > 400) Begin(Where, In);
		Poser.Update(In, Dt, Ground, Context);
		Notice(Where, In);
		const V3 Drift = Dt > 1e-5 ? (Where.P - Was.P) * (1 / Dt) : Velocity; const int Steps = int(std::ceil(Dt * 90)); const double H = Steps ? Dt / Steps : 0;
		for (int I = 0; I < Steps; ++I) { Velocity = Velocity + (Drift - Velocity) * Clamp(H * 16, 0, 1); Walk(Where, H, In); Live(Where, H, In); }
		Was = Where; Last = In;
		Finish(Where, Dt, In);
	}

private:
	struct FFoot { V3 At, From, To; double Swing = -1, Lasts = 0.4, Heading = 0, HeadingFrom = 0, HeadingTo = 0, Load = 1; };
	FFoot Feet[NumLegs]; FLoose Loose[NumSides]; Frame Was, Home; V3 Velocity; FInput Last;
	FGround Under = nullptr; void* Ask = nullptr;
	double Gait = 0, Galloping = 0, Shiver = 0, Clock = 0, Due = 0, StackDue = 0, LeakDue = 0, Torn[NumSides] = { 99, 99 }, TailYaw = 0, TailRate = 0, RingAngle = 0, RingRate = 0, CapRate[NumCaps] = {}, CapAt[NumCaps] = {}, Bob = 0;
	V3 Sway; bool bStarted = false, bSighed = false; uint32_t Seed = 20270101u; int NextPuff = 0;

	static double Heading(const Frame& F) { return std::atan2(F.X.Y, F.X.X) / Rad; }
	static double Near(double A, double B) { double D = std::fmod(A - B, 360); if (D > 180) D -= 360; if (D < -180) D += 360; return B + D; }
	double Random() { Seed = Seed * 1664525u + 1013904223u; return double(Seed >> 8) / 16777216.0; }
	double Spread() { return Random() * 2 - 1; }
	V3 Scatter() { return { Spread(), Spread(), Spread() }; }
	V3 Drop(const Frame& Where, V3 P) const { if (!Under) { P.Z = Where.P.Z; return P; } V3 L = Home.Point(P); L.Z = Under(Ask, L.X, L.Y); return Where.Point(L); }

	void Begin(const Frame& Where, const FInput& In)
	{
		Poser.Reset(); Was = Where; Last = In; Velocity = {}; Gait = 0; Galloping = 0; Shiver = 0; Bob = 0; Sway = {}; bSighed = In.Down > 0; bSparks = bPuffs = false; bStarted = true; Blast = 0; bCold = In.bCold;
		Heat = In.Down > 0 ? 0 : 0.12; Eye = In.Down > 0.5 ? 0 : 1; Warning = In.Alert; Embers = In.Down > 0.5 ? 0 : 1;
		for (int I = 0; I < NumLegs; ++I) { Feet[I] = FFoot(); Feet[I].At = Drop(Where, Where.Point(Flip(Stand[I / 2], I % 2))); Feet[I].Heading = Heading(Where); }
		for (int I = 0; I < NumSides; ++I) { Loose[I] = FLoose(); Torn[I] = 99; Lamp[I] = In.Has(I); }
		for (FSpark& P : Sparks) P.Life = 0;
		for (FPuff& P : Puffs) P.Life = 0;
	}

	/** Turns changes in what the game says into events. */
	void Notice(const Frame& Where, const FInput& In)
	{
		if (In.Hurt > Last.Hurt + 0.25 && In.Down <= 0) { const double S = Random() < 0.5 ? -1 : 1; Poser.Kick(&FShape::Rolled, 20 * S); Poser.Kick(&FShape::NeckYaw, 70 * S); Shiver = std::fmax(Shiver, 0.6); }
		if (In.Smash >= SmashLands && Last.Smash < SmashLands && Last.Smash > 0 && In.Smash < 0.7 && In.Down <= 0) Stamp(Where);
		for (int I = 0; I < NumSides; ++I)
		{
			if (In.Has(I)) { Loose[I].Age = -1; Torn[I] = 99; continue; }
			if (!Last.Has(I)) continue;
			FLoose& L = Loose[I]; const Frame At = Where * Rig.Bones[Flank + I * FlankBones + FlankValve]; const double S = Side(I);
			L.Age = 0; L.From = At; L.V = At.X * (230 + 60 * Random()) + Where.X * 40 + V3{ 0, 0, 330 }; L.Spin = S * (1 + Random());
			const V3 Land = Drop(Where, L.From.P + V3{ L.V.X, L.V.Y, 0 } * 0.85); L.Floor = Land.Z;
			const double High = std::fmax(5, L.From.P.Z - L.Floor - 12); L.Fall = (L.V.Z + std::sqrt(L.V.Z * L.V.Z + 2 * 980 * High)) / 980;
			Torn[I] = 0; Poser.Kick(&FShape::Rolled, -46 * S); Poser.Kick(&FShape::Y, -95 * S); Shiver = 1; Burst(At.P, At.X * 190, 22);
		}
	}
	void Stamp(const Frame& Where)
	{
		++Landings; Shiver = 1; CapRate[0] += 700; CapRate[1] += 560; CapRate[2] += 430;
		for (int I = 0; I < 30; ++I)
		{
			const double A = (I + 0.7 * Random()) / 30 * 2 * Pi; const V3 Out = Where.Turn({ std::cos(A), std::sin(A), 0 }), P = Drop(Where, Where.Point({ 104, 0, 0 }) + Out * (62 + 30 * Random()));
			FPuff& D = Puff(P + V3{ 0, 0, 12 }, Out * (260 + 260 * Random()) + V3{ 0, 0, 50 + 80 * Random() }, 1.0 + 0.7 * Random(), 24, 95 + 45 * Random()); D.Kind = 1; D.Thick = 0.6;
		}
		for (int E = 0; E < 2; ++E) Burst(Where.Point({ 110, Side(E) * 92, 8 }), { 0, 0, 120 }, 7);
	}
	void Burst(const V3& P, const V3& Push, int Count)
	{
		for (FSpark& B : Sparks) { if (B.Life > 0) continue; if (--Count < 0) return; B.P = P; B.V = Push + (Scatter() + V3{ 0, 0, 0.5 }) * 330; B.Life = B.Full = 0.25 + 0.6 * Random(); }
	}
	FPuff& Puff(const V3& P, const V3& V, double Life, double From, double To)
	{
		FPuff& N = Puffs[NextPuff]; NextPuff = (NextPuff + 1) % NumPuffs; N = FPuff(); N.P = P; N.V = V; N.Life = Life; N.From = From; N.To = To; N.Turn = Random() * 360; N.Seed = Random(); return N;
	}

	/** Hooves stay where they were put until it is their turn. Four beats at a walk, two and two flat out. */
	void Walk(const Frame& Where, double Dt, const FInput& In)
	{
		const double Flat = std::hypot(Velocity.X, Velocity.Y), Goes = Ramp(330, 620, Flat); Galloping += (Goes - Galloping) * Clamp(Dt * 9, 0, 1); const double Fast = Galloping;
		const double Stride = Mix(Mix(95, 205, Clamp(Flat / 260, 0, 1)), 430, Ramp(260, 900, Flat)), Turning = std::fabs(In.Turn) * Rad * 130, Period = Clamp(Stride / std::fmax(1, std::hypot(Flat, Turning)), 0.42, 1.9), Swing = Period * Mix(0.30, 0.60, Fast);
		static const double Slow[NumLegs] = { 0.25, 0.75, 0.0, 0.5 }, Bound[NumLegs] = { 0.5, 0.62, 0.0, 0.12 };
		const bool bHeld = Poser.Now.Kneel > 0.2 || Poser.Now.Fold > 0.05; int InAir = 0; bool bWants = false;
		for (int I = 0; I < NumLegs; ++I) { const V3 G = Feet[I].At - Where.Point(Flip(Stand[I / 2], I % 2)); InAir += Feet[I].Swing >= 0; bWants |= std::hypot(G.X, G.Y) > 20 || Feet[I].Swing >= 0; }
		const double Before = Gait; if (!bHeld && (Flat > 10 || Turning > 10 || bWants)) Gait += Dt / Period; else Gait = 0.999;
		for (int I = 0; I < NumLegs; ++I)
		{
			FFoot& F = Feet[I]; const V3 Stands = Where.Point(Flip(Stand[I / 2], I % 2)); const V3 Gap{ F.At.X - Stands.X, F.At.Y - Stands.Y, 0 };
			if (I < 2 && Poser.Now.Lift > 0.25) { F.At = Drop(Where, Stands); F.Swing = -1; F.Heading = Heading(Where); F.Load = 0; continue; }
			if (F.Swing < 0)
			{
				const double Off = Mix(Slow[I], Bound[I], Fast); const bool bTurn = std::floor(Before - Off) != std::floor(Gait - Off), bLate = !bHeld && Gap.Size() > (Fast > 0.5 ? 150 : InAir > 1 ? 120 : 95);
				if (!bHeld && ((bTurn && (Gap.Size() > 7 || std::fabs(Near(Heading(Where), F.Heading) - F.Heading) > 5)) || bLate)) { F.Swing = 0; ++InAir; F.Lasts = Clamp(Swing, 0.2, 0.52); F.From = F.At; F.HeadingFrom = F.Heading; }
			}
			if (F.Swing >= 0)
			{
				const double Ahead = F.Lasts * (1 - Clamp(F.Swing, 0, 1)) + (Period - F.Lasts) * 0.5;
				if (F.Swing < 0.9) { F.To = Drop(Where, Stands + V3{ Velocity.X, Velocity.Y, 0 } * Ahead); F.HeadingTo = Near(Heading(Where) + In.Turn * 0.15, F.HeadingFrom); }
				F.Swing += Dt / F.Lasts; const double K = Clamp(F.Swing, 0, 1), E = Ramp(0, 1, K);
				F.At = F.From + (F.To - F.From) * E; F.At.Z += std::sin(Pi * std::pow(K, 0.75)) * Mix(17, 34, Fast); F.Heading = Mix(F.HeadingFrom, F.HeadingTo, E); F.Load = std::fmax(0, F.Load - Dt * 9);
				if (F.Swing >= 1)
				{
					F.Swing = -1; F.At = F.To; Bob -= Mix(10, 34, Fast);
					if (Flat > 90) for (int N = 0; N < (Fast > 0.5 ? 2 : 1); ++N) { FPuff& D = Puff(F.At + V3{ 0, 0, 8 } + Scatter() * 10, V3{ Spread() * 60, Spread() * 60, 30 + 40 * Random() } + Velocity * 0.12, Mix(0.6, 1.1, Fast), 12, Mix(34, 85, Fast)); D.Kind = 1; D.Thick = Mix(0.28, 0.55, Fast); }
				}
			}
			else F.Load += (1 - F.Load) * Clamp(Dt * 10, 0, 1);
		}
	}

	/** Heat, breath and everything loose in the air. */
	void Live(const Frame& Where, double Dt, const FInput& In)
	{
		Clock += Dt; const bool bAlive = In.Down <= 0; const int Whole = In.Has(0) + In.Has(1); const FVolumes V = Poser.Volumes(); bCold = In.bCold;
		const double Want = !bAlive ? 0 : In.Vent > 0 ? Mix(1, 0.45, In.Vent) : In.Charge > 0 ? Ramp(0.05, 0.9, In.Charge) : In.Stagger > 0.3 ? 0.3 : 0.10 + 0.05 * std::sin(Clock * 1.45);
		const double Cap01 = Whole ? 1 : 0.45 + 0.2 * (Hash(int64_t(Clock * 12), 3) > 0.5); Heat += (Want * Cap01 - Heat) * Clamp(Dt * (Want > Heat ? 7 : bAlive ? 1.1 : 0.6), 0, 1);
		Warning += (std::fmax(In.Alert * 0.45, Ramp(0.02, 0.35, std::fmax(std::fmax(In.Charge, In.Vent), std::fmax(std::fmax(In.Brace, In.Rush), std::fmax(In.Heave, In.Smash))))) - Warning) * Clamp(Dt * 8, 0, 1);
		const double Lit = In.Down > 0.55 ? 0 : In.Down > 0 || In.Hurt > 0.5 || In.Stagger > 0.3 ? 0.25 + 0.75 * (Hash(int64_t(Clock * 15), 9) > 0.45) : 1; Eye += (Lit - Eye) * Clamp(Dt * 18, 0, 1);
		Embers += ((bAlive ? 0.75 + 0.25 * std::sin(Clock * 3.1) + 0.5 * Ramp(0, 1, In.Charge) : 0) - Embers) * Clamp(Dt * (bAlive ? 5 : 0.7), 0, 1);
		for (int I = 0; I < NumSides; ++I) { const double L = !In.Has(I) || In.Down > 0.4 ? 0 : 0.7 + 0.1 * std::sin(Clock * 2 + I * 3) + 1.5 * In.Charge * In.Charge + (In.Vent > 0 ? 0.8 : 0); Lamp[I] += (L - Lamp[I]) * Clamp(Dt * 14, 0, 1); Torn[I] += Dt; }
		Shiver *= std::exp(-Dt * 4.5);

		// ---- the jet. It leaves at the nozzle's own bearing, so what is drawn is what sweeps.
		const Frame Out = Where * V.NozzleAt; Blast += ((IsVenting(In) ? (Whole > 1 ? 1 : 0.85) : 0) - Blast) * Clamp(Dt * 22, 0, 1);
		if (IsVenting(In)) for (Due += Dt * 92; Due >= 1; Due -= 1)
		{
			FPuff& P = Puff(Out.P + Out.X * (8 + 20 * Random()), Out.X * (1750 + 300 * Random()) + Out.Y * (Spread() * 125) + Out.Z * (Spread() * 75) + Velocity * 0.5, 0.95 + 0.3 * Random(), 15 + 8 * Random(), 120 + 50 * Random()); P.Heat = 1; P.Thick = 0.55; // thin enough to see who is in it
		}
		else if (In.Vent > 0.02 && Whole == 0 && bAlive) for (Due += Dt * 9; Due >= 1; Due -= 1) { FPuff& P = Puff(Out.P, Out.X * (120 + 90 * Random()) + Scatter() * 30, 0.8, 8, 42); P.Thick = 0.3; } // a cough
		// ---- torn sockets blow hard at first, then weep whenever the chamber tries
		for (int I = 0; I < NumSides; ++I) if (!In.Has(I) && In.Down < 0.8)
		{
			const Frame& Hole = Rig.Bones[Flank + I * FlankBones + FlankStub]; const double Hard = std::exp(-Torn[I] * 1.3), Weep = 2.2 + 9 * std::fmax(In.Charge, In.Vent);
			if (Random() < Dt * (55 * Hard + Weep)) { FPuff& P = Puff(Where.Point(Hole.Point({ 9, 0, 0 })), Where.Turn(Hole.X) * (150 + 620 * Hard) * (0.7 + 0.6 * Random()) + Scatter() * 45 + V3{ 0, 0, 40 }, 0.8 + 0.5 * Random(), 7, 38 + 46 * Hard); P.Heat = 0.5 * Hard; P.Thick = 0.35 + 0.4 * Hard; }
		}
		// ---- stacks breathe, and roar while it draws
		if (In.Down < 0.3) { const double Rate01 = 2.2 + 16 * In.Charge + 7 * In.Rush + 5 * In.Alert; if (Random() < Dt * Rate01) { const int K = int(Random() * 2.999); const Frame B = Where * BodyFrame(Poser.Now); FPuff& P = Puff(B.Point({ 50.0 - 34 * K, 0, 294.0 - 5 * K }), V3{ Spread() * 22, Spread() * 22, 110 + 60 * Random() + 130 * In.Charge } + Velocity * 0.3, 1.1 + 0.7 * Random(), 8, 44 + 26 * In.Charge); P.Thick = 0.26 + 0.25 * In.Charge; P.Heat = 0.25 * In.Charge; } }
		if (In.Brace > 0.1 || In.Rush > 0) if (Random() < Dt * 16) { FPuff& P = Puff(Out.P, Out.X * 180 + Out.Z * -130 + Scatter() * 50 + Velocity, 0.6, 8, 48); P.Thick = 0.4; }
		if (In.Brace > 0 && Last.Brace > 0 && Poser.Now.PawX < 8 && Poser.Now.PawX > -33 && Poser.Now.PawZ < 6 && std::fabs(Poser.Now.PawX) > 3 && Random() < Dt * 60) { FPuff& D = Puff(Where.Point({ 98 + Poser.Now.PawX, 96, 8 }), Where.X * (-220 - 120 * Random()) + V3{ Spread() * 60, Spread() * 60, 90 + 60 * Random() }, 0.7, 12, 55); D.Kind = 1; D.Thick = 0.6; }
		// ---- the last breath
		if (!bSighed && In.Down > 0.66) { bSighed = true; for (int N = 0; N < 14; ++N) { FPuff& P = Puff(Out.P + Scatter() * 8, Out.X * (70 + 190 * Random()) + Scatter() * 35, 1.6 + 1.2 * Random(), 12, 75 + 30 * Random()); P.Thick = 0.4; } for (int N = 0; N < 16; ++N) { const double A = N / 16.0 * 2 * Pi; FPuff& D = Puff(Drop(Where, Where.Point({ -20 + 190 * std::cos(A), 120 * std::sin(A), 0 })) + V3{ 0, 0, 10 }, Where.Turn({ std::cos(A), std::sin(A), 0 }) * 130 + V3{ 0, 0, 25 }, 1.5, 20, 95); D.Kind = 1; D.Thick = 0.42; } Shiver = 0.5; }
		if (bAlive) bSighed = false;

		for (FLoose& L : Loose) if (L.Age >= 0) L.Age += Dt;
		bSparks = bPuffs = false;
		for (FSpark& B : Sparks) if (B.Life > 0) { B.Life -= Dt; B.V.Z -= 980 * Dt; B.P = B.P + B.V * Dt; bSparks = true; }
		for (FPuff& P : Puffs) if (P.Life > 0)
		{
			P.Age += Dt; if (P.Age >= P.Life) { P.Life = 0; continue; }
			const double Drag = std::exp(-Dt * (P.Kind ? 2.6 : 1.75)); P.V = P.V * Drag; P.V.Z += (P.Kind ? -8 : bCold ? -30 : 55) * Dt; P.P = P.P + P.V * Dt;
			if (P.P.Z < Where.P.Z + 14 && P.V.Z < 0) { P.V.Z *= -0.1; } // rolls along the road
			P.Heat *= std::exp(-Dt * 2.4); P.Turn += Dt * 40 * (P.Seed - 0.5); bPuffs = true;
		}
		// ---- things that swing
		const V3 Push = Home.Turn(Velocity); const double TailWant = Clamp(-In.Turn * 0.25, -22, 22) + 9 * std::sin(Clock * 1.1) * bAlive;
		TailRate += ((TailWant - TailYaw) * 26 - TailRate * 3.2) * Dt; TailYaw += TailRate * Dt; RingRate += (-RingAngle * 60 - RingRate * 3 + Clamp((Push.X - RingWas) / std::fmax(Dt, 1e-4), -900, 900) * 0.25 + Shiver * 260 * std::sin(Clock * 31)) * Dt; RingAngle = Clamp(RingAngle + RingRate * Dt, -50, 50); RingWas = Push.X;
		for (int K = 0; K < NumCaps; ++K) { CapRate[K] += (-CapAt[K] * 90 - CapRate[K] * 4) * Dt - (CapAt[K] > 0 ? 300 : 0) * Dt; CapAt[K] += CapRate[K] * Dt; if (CapAt[K] < 0) { CapAt[K] = 0; CapRate[K] *= -0.35; } CapAt[K] = std::fmin(CapAt[K], 60); }
		BobRate += (-BobAt * 210 - BobRate * 18 + Bob * 60) * Dt; BobAt += BobRate * Dt; Bob *= std::exp(-Dt * 22);
	}
	double RingWas = 0, BobAt = 0, BobRate = 0;

	void Finish(const Frame& Where, double Dt, const FInput& In)
	{
		FShape S = Poser.Now; FRig::FExtra E; V3 Lean; double Carry = 0;
		for (int I = 0; I < NumLegs; ++I) { const V3 P = Home.Point(Feet[I].At); if (Feet[I].Swing < 0) { const V3 St = Flip(Stand[I / 2], I % 2); Lean = Lean + (P - St) + V3{ 0, St.Y, 0 } * 0.30; Carry += 1; } }
		if (Carry > 0) Lean = Lean * (1 / Carry);
		const double K = Clamp(Dt * 6, 0, 1), Still = 1 - std::fmax(std::fmax(S.Kneel, S.Fold), S.Lift); Sway = Sway + (V3{ Clamp(Lean.X, -40, 40), Clamp(Lean.Y, -30, 30), 0 } - Sway) * K;
		const double Phase = 2 * Pi * Gait, Fast = Galloping * Still;
		S.X += Sway.X * 0.14 * Still; S.Y += Sway.Y * 0.30 * Still; S.Rolled += Sway.Y * 0.07 * Still; S.Z += Clamp(BobAt, -5, 4) * Still;
		S.Pitched += Fast * 4.2 * std::sin(Phase - 0.6); S.WaistPitch += Fast * 5.5 * std::sin(Phase + 1.2); S.Z += Fast * 4 * std::sin(Phase + 0.8); S.NeckPitch -= Fast * 3.5 * std::sin(Phase - 0.9);
		const double Flat = std::hypot(Velocity.X, Velocity.Y), Nod = Ramp(20, 90, Flat) * (1 - Galloping) * Still; S.NeckPitch += Nod * 2.6 * std::sin(Phase * 2 + 0.5); S.WaistYaw += Nod * 2.2 * std::sin(Phase); S.WaistPitch += Nod * 1.0 * std::sin(Phase * 2);
		const double Jitter = Shiver * std::sin(Clock * 54); S.Rolled += Jitter * 0.7; S.HeadYaw += Jitter * 1.6; S.Z += Shiver * 0.7 * std::sin(Clock * 67);
		Drawn = S; const Frame B = BodyFrame(S), R = RumpFrame(B, S);
		for (int I = 0; I < NumLegs; ++I)
		{
			const FFoot& F = Feet[I]; const V3 Sole = Home.Point(F.At); E.Soles[I] = Yaw(F.Heading - Heading(Where)); E.Load[I] = F.Load * (1 - (I < 2 ? S.Lift : 0)) * (I == 1 && S.PawZ > 2 ? 0.2 : 1);
			E.Ankles[I] = AnkleAt(I < 2 ? B : R, S, I, Sole);
			if (F.Swing >= 0) E.Soles[I] = E.Soles[I] * Pitch(-26 * std::sin(Pi * Clamp(F.Swing * 1.3, 0, 1)) + 8 * Ramp(0.7, 0.9, F.Swing) * (1 - Ramp(0.9, 1, F.Swing)));
			else if (Under) { const V3 L{ Sole.X, Sole.Y, 0 }; const double Slope = std::atan2(Under(Ask, L.X + 14, L.Y) - Under(Ask, L.X - 14, L.Y), 28) / Rad; E.Soles[I] = E.Soles[I] * Pitch(Clamp(Slope, -24, 24)); }
		}
		for (int I = 0; I < NumSides; ++I) for (int N = 0; N < NumRidges; ++N)
		{
			// Air runs down the folds ahead of the board, and a slack skin claps.
			const double At = std::sin(Pi * (N + 0.5) / NumRidges); E.Ripple[I][N] = At * (0.7 * std::sin(Clock * 6 - N * 1.1 + I) + 1.5 * Blast * std::sin(Clock * 38 - N * 1.7) + 1.4 * Shiver * std::sin(Clock * 44 - N) + 1.1 * S.Slack[I] * std::sin(Clock * 9 - N * 1.5));
		}
		E.RingSwing = RingAngle; for (int N = 0; N < NumCaps; ++N) E.CapJump[N] = CapAt[N] + 6 * In.Charge * std::fabs(std::sin(Clock * 23 + N * 2));
		for (int N = 0; N < 2; ++N) E.EarFlick[N] = (Hash(int64_t(Clock * 0.8) + N * 77, 15) > 0.7 ? 20 * std::sin(Pi * (Clock * 0.8 - std::floor(Clock * 0.8))) * std::sin(Clock * 22) : 0) * (In.Down <= 0);
		const double Limp = Ramp(0.3, 1, In.Down); for (int N = 0; N < NumTail; ++N) { E.TailYaw[N] = TailYaw * (0.3 + 0.16 * N) + Fast * 5 * std::sin(Phase - N); E.TailPitch[N] = N == 0 ? 13 * Fast + 10 * S.Lift - S.Pitched * 0.5 + 22 * Limp : N == 1 ? 8 * Fast + 12 * Limp : 4 * Fast * std::sin(Phase - N) + 7 * Limp; }
		Rig.Solve(S, E);
		for (int I = 0; I < NumSides; ++I)
		{
			bStub[I] = !In.Has(I); bValveShown[I] = In.Has(I); FLoose& L = Loose[I];
			if (!bValveShown[I] && L.Age >= 0 && L.Age < Gone) { bValveShown[I] = true; Rig.Bones[Flank + I * FlankBones + FlankValve] = Home * Tumble(L); }
		}
	}
	/** Seconds a valve lies in the road before it sinks. */
	static constexpr double Gone = 18;
	static Frame Tumble(const FLoose& L)
	{
		const double T = std::fmin(L.Age, L.Fall), K = T / L.Fall, After = std::fmax(0, L.Age - L.Fall);
		const V3 Flat = V3{ L.From.X.X, L.From.X.Y, 0 }.Unit(); const Frame Lies = Along(Flat, { 0, 0, 1 }, {}) * Pitch(62) * Roll(20);
		Frame F = Blend(L.From, Lies, Ramp(0.2, 1, K)) * Roll(360 * std::floor(L.Spin) * Ramp(0, 1, K)) * Pitch(-50 * std::sin(Pi * K));
		F.P = L.From.P + L.V * T + V3{ 0, 0, -490 * T * T };
		if (After > 0) { const double Hop = 0.3; F.P.Z = L.Floor + 12 + (After < Hop ? 15 * std::sin(Pi * After / Hop) : 0); F.P = F.P + V3{ L.V.X, L.V.Y, 0 } * 0.16 * (1 - std::exp(-After * 5)); F = F * Roll(70 * (1 - std::exp(-After * 4))); F.P.Z -= 45 * Ramp(Gone - 3, Gone, L.Age); }
		return F;
	}
};
}
