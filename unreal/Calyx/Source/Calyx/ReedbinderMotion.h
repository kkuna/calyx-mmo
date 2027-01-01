#pragma once
/**
 * How the Reedbinder moves, as plain arithmetic with no engine types. scripts/reedbinder_check.py compiles this file on
 * its own, compares the joints with the web client's rig.ts and plays visits through it.
 *
 * Root space is the web client's: metres before the machine is scaled, +X the way it faces, +Y up from the water,
 * +Z towards the flank with the charm. The work follows a clock every machine shares, so nothing needs replicating.
 */
#include <cmath>
#include <cstdint>

namespace Reedbinder
{
constexpr double Pi = 3.14159265358979323846;
inline double Clamp(double V, double A, double B) { return V < A ? A : V > B ? B : V; }
inline double Mix(double A, double B, double T) { return A + (B - A) * T; }
inline double Smooth(double A, double B, double V) { const double T = Clamp((V - A) / (B - A), 0, 1); return T * T * (3 - 2 * T); }
/** 0 to 1, the same on every machine for the same numbers. */
inline double Hash(int64_t A, uint32_t Salt)
{
	uint32_t H = uint32_t(A) * 374761393u + Salt * 668265263u + 1274126177u;
	H = (H ^ (H >> 13)) * 1274126177u;
	H ^= H >> 16;
	return double(H & 0xFFFFFFu) / 16777216.0;
}

struct V3
{
	double X = 0, Y = 0, Z = 0;
	V3 operator+(const V3& O) const { return { X + O.X, Y + O.Y, Z + O.Z }; }
	V3 operator-(const V3& O) const { return { X - O.X, Y - O.Y, Z - O.Z }; }
	V3 operator*(double S) const { return { X * S, Y * S, Z * S }; }
	double Dot(const V3& O) const { return X * O.X + Y * O.Y + Z * O.Z; }
	V3 Cross(const V3& O) const { return { Y * O.Z - Z * O.Y, Z * O.X - X * O.Z, X * O.Y - Y * O.X }; }
	double Size() const { return std::sqrt(Dot(*this)); }
	V3 Unit() const { const double L = Size(); return L > 1e-9 ? *this * (1 / L) : V3{ 1, 0, 0 }; }
};
/** A rigid frame: three axes and where it sits. */
struct Frame
{
	V3 X{ 1, 0, 0 }, Y{ 0, 1, 0 }, Z{ 0, 0, 1 }, P;
	V3 Turn(const V3& V) const { return X * V.X + Y * V.Y + Z * V.Z; }
	V3 Point(const V3& V) const { return Turn(V) + P; }
	Frame operator*(const Frame& B) const { return { Turn(B.X), Turn(B.Y), Turn(B.Z), Point(B.P) }; }
	Frame Inverse() const
	{
		const Frame T{ { X.X, Y.X, Z.X }, { X.Y, Y.Y, Z.Y }, { X.Z, Y.Z, Z.Z }, {} };
		return { T.X, T.Y, T.Z, T.Turn(P) * -1 };
	}
};
inline Frame TurnX(double A, const V3& P = {}) { const double C = std::cos(A), S = std::sin(A); return { { 1, 0, 0 }, { 0, C, S }, { 0, -S, C }, P }; }
inline Frame TurnY(double A, const V3& P = {}) { const double C = std::cos(A), S = std::sin(A); return { { C, 0, -S }, { 0, 1, 0 }, { S, 0, C }, P }; }
inline Frame TurnZ(double A, const V3& P = {}) { const double C = std::cos(A), S = std::sin(A); return { { C, S, 0 }, { -S, C, 0 }, { 0, 0, 1 }, P }; }
inline Frame Blend(const Frame& A, const Frame& B, double T)
{
	const V3 Y = (A.Y * (1 - T) + B.Y * T).Unit(), Side = A.X * (1 - T) + B.X * T, X = (Side - Y * Side.Dot(Y)).Unit();
	return { X, Y, X.Cross(Y), A.P * (1 - T) + B.P * T };
}

// ------------------------------------------------------------------ joints: rig.ts, number for number
enum EBone : int
{
	Body, Spool, Dancer, Charm, Tail, Mat, Turret, Humerus, Radius, Neck, Head, TineA, TineB,
	Leg,                                // femur, tibia, tarsus, foot for each of four legs
	RamBone = Leg + 16,                 // barrel and rod for each ram
	NumRams = 13,
	Reed = RamBone + NumRams * 2,       // the three reeds it takes in turn. New here
	NumReeds = 3,
	NumBones = Reed + NumReeds
};
constexpr double FemurLength = 0.3, TibiaLength = 0.8, TarsusLength = 1.02, HumerusLength = 0.66, RadiusLength = 1.24, NeckLength = 0.62, HeadLength = 0.34, TineLength = 0.58;
/** From the last neck joint to the tine tips, and to where the tines hold a reed. */
constexpr double Tip = HeadLength + TineLength, Grip = 0.74;
constexpr double AnkleHeight = 0.1;
const V3 Shoulder{ 0.42, 1.8, 0 }, Hub{ -0.9, 1.54, 0 }, DancerAt{ -0.3, 1.83, 0 }, CharmAt{ 0.24, 1.6, 0.2 }, Seam{ 1.68, 0, 0 }, Pivot{ 0, 1.45, 0 };
/** Riverbed under each foot, from the water. The mesh is modelled standing on this. */
constexpr double Bed = -95.0 / 145.0;
/** The creek runs across its front, from one flank to the other, and carries rings and dropped reeds along +Z. */
constexpr double Current = 0.11;

struct FLegSpec { V3 Hip; double Side; bool bFront; double FootX, FootZ; };
const FLegSpec Legs[4] = {
	{ { 0.56, 1.3, 0.25 }, 1, true, 0.84, 0.59 }, { { 0.56, 1.3, -0.25 }, -1, true, 0.76, -0.59 },
	{ { -0.62, 1.22, 0.32 }, 1, false, -0.6, 0.6 }, { { -0.62, 1.22, -0.32 }, -1, false, -0.7, -0.6 },
};
struct FRam { int A; V3 PA; int B; V3 PB; double Barrel, Rod; };
inline FRam RamSpec(int I)
{
	static const FRam Boom[5] = {
		{ Turret, { 0.15, -0.03, 0 }, Humerus, { 0.31, -0.06, 0 }, 0.25, 0.26 },
		{ Humerus, { 0.06, 0.1, 0.03 }, Radius, { -0.11, 0.045, 0.03 }, 0.4, 0.38 },
		{ Humerus, { 0.06, 0.1, -0.03 }, Radius, { -0.11, 0.045, -0.03 }, 0.4, 0.38 },
		{ Radius, { RadiusLength - 0.44, 0.06, 0 }, Neck, { -0.03, 0.085, 0 }, 0.28, 0.3 },
		{ Neck, { NeckLength - 0.33, -0.045, 0 }, Head, { -0.02, -0.07, 0 }, 0.17, 0.2 },
	};
	if (I < 5) return Boom[I];
	const int L = (I - 5) / 2, Femur = Leg + L * 4;
	const double S = Legs[L].Side;
	if ((I - 5) % 2 == 0) return { Femur, { 0, -0.07, 0.055 * S }, Femur + 1, { 0.34, -0.052, 0.02 * S }, 0.3, 0.32 };
	return { Femur + 1, { 0.27, -0.055, -0.012 * S }, Femur + 2, { -0.085, -0.02, -0.012 * S }, 0.3, 0.33 };
}

struct FPose
{
	double X = 0, Y = 0, Z = 0, Pitch = 0, Yaw = 0, Roll = 0;          // chassis, off its neutral stance
	double JX = 1.58, JY = 0.95, JZ = 0;                               // last neck joint
	double NeckPitch = -1.3, HeadPitch = -1.47, HeadYaw = 0, HeadRoll = 0, Open = 0.07, Shear = 0;
	double Spool = 0, Dancer = 0, SwingX = 0, SwingZ = 0, TailX = 0, MatY = 0, MatPitch = 0, MatRoll = 0;
};

class FRig
{
public:
	Frame Bones[NumBones];
	double RamLength[NumRams] = {};

	void Solve(const FPose& In)
	{
		Frame& Chassis = Bones[Body];
		Chassis = TurnY(In.Yaw) * TurnZ(In.Pitch) * TurnX(In.Roll);
		Chassis.P = Pivot - Chassis.Turn(Pivot) + V3{ In.X, In.Y, In.Z };
		Bones[Spool] = Chassis * TurnZ(In.Spool, Hub);
		Bones[Dancer] = Chassis * TurnZ(In.Dancer, DancerAt);
		// The charm answers to gravity, not to the chassis.
		Bones[Charm] = TurnX(In.SwingX) * TurnZ(In.SwingZ);
		Bones[Charm].P = Chassis.Point(CharmAt);
		Bones[Tail] = Bones[Charm] * (TurnX(In.TailX, { 0, -0.15, 0 }) * TurnZ(In.SwingZ * 0.7));
		Bones[Mat] = TurnX(In.MatRoll, { Seam.X, In.MatY, Seam.Z }) * TurnZ(In.MatPitch);
		for (int I = 0; I < 4; ++I) SolveLeg(I);
		SolveBoom(In);
		for (int I = 0; I < NumRams; ++I)
		{
			const FRam R = RamSpec(I);
			const V3 From = Bones[R.A].Point(R.PA), To = Bones[R.B].Point(R.PB), Along = (To - From).Unit();
			RamLength[I] = (To - From).Size();
			const V3 Upward = Bones[R.A].Z.Cross(Along).Unit(), Side = Along.Cross(Upward);
			Bones[RamBone + I * 2] = { Along, Upward, Side, From };
			Bones[RamBone + I * 2 + 1] = { Along * -1, Upward, Side * -1, To };
		}
	}
	V3 TineTip(int Which) const { return Bones[Which ? TineB : TineA].Point({ TineLength, 0, 0 }); }

private:
	/** A link whose joint sits at (U, V) in the plane of O, pointing along Angle. */
	static Frame Link(const Frame& O, double U, double V, double Angle)
	{
		const double C = std::cos(Angle), S = std::sin(Angle);
		return { O.X * C + O.Y * S, O.X * -S + O.Y * C, O.Z, O.P + O.X * U + O.Y * V };
	}
	void SolveLeg(int I)
	{
		const FLegSpec& S = Legs[I];
		const V3 Foot{ S.FootX, Bed + AnkleHeight, S.FootZ }, Hip = Bones[Body].Point(S.Hip), Q = Foot - Hip;
		Frame Plane;
		Plane.Z = Q.Cross({ 1, 0, 0 }).Unit();
		Plane.Y = Plane.Z.Cross(Plane.X);
		Plane.P = Hip;
		const double FU = Q.Dot(Plane.X), FV = Q.Dot(Plane.Y);
		// The short femur gives first when the chassis sinks, like a bird settling its weight.
		const double Femur = (S.bFront ? -0.92 : -0.98) + ((S.Hip - Foot).Size() - Q.Size()) * 2.2;
		const double KU = std::cos(Femur) * FemurLength, KV = std::sin(Femur) * FemurLength;
		const double D = Clamp(std::hypot(FU - KU, FV - KV), 0.3, TibiaLength + TarsusLength - 1e-3);
		const double Lean = std::acos(Clamp((TibiaLength * TibiaLength + D * D - TarsusLength * TarsusLength) / (2 * TibiaLength * D), -1, 1));
		const double Tibia = std::atan2(FV - KV, FU - KU) - Lean;
		const double AU = KU + std::cos(Tibia) * TibiaLength, AV = KV + std::sin(Tibia) * TibiaLength;
		Frame* B = Bones + Leg + I * 4;
		B[0] = Link(Plane, 0, 0, Femur);
		B[1] = Link(Plane, KU, KV, Tibia);
		B[2] = Link(Plane, AU, AV, std::atan2(FV - AV, FU - AU));
		B[3] = TurnY(-0.2 * S.Side, Foot);
	}
	void SolveBoom(const FPose& In)
	{
		// Worked in the chassis frame, so the tines hold still while the body sways beneath them.
		const V3 Q = Bones[Body].Inverse().Point({ In.JX, In.JY, In.JZ }) - Shoulder;
		const Frame& T = Bones[Turret] = Bones[Body] * TurnY(std::atan2(-Q.Z, Q.X), Shoulder);
		double WU = std::hypot(Q.X, Q.Z) - std::cos(In.NeckPitch) * NeckLength, WV = Q.Y - std::sin(In.NeckPitch) * NeckLength;
		const double Far = std::fmax(std::hypot(WU, WV), 1e-4), D = Clamp(Far, RadiusLength - HumerusLength + 0.03, RadiusLength + HumerusLength - 0.01);
		WU *= D / Far; WV *= D / Far;
		const double Lift = std::acos(Clamp((HumerusLength * HumerusLength + D * D - RadiusLength * RadiusLength) / (2 * HumerusLength * D), -1, 1));
		const double Upper = std::atan2(WV, WU) + Lift, EU = std::cos(Upper) * HumerusLength, EV = std::sin(Upper) * HumerusLength;
		Bones[Humerus] = Link(T, 0, 0, Upper);
		Bones[Radius] = Link(T, EU, EV, std::atan2(WV - EV, WU - EU));
		Bones[Neck] = Link(T, WU, WV, In.NeckPitch);
		// Yaw about the boom's upright, then pitch, then roll along the bill.
		Frame H = TurnY(In.HeadYaw) * TurnZ(In.HeadPitch) * TurnX(In.HeadRoll);
		H.P = { WU + std::cos(In.NeckPitch) * NeckLength, WV + std::sin(In.NeckPitch) * NeckLength, 0 };
		Bones[Head] = T * H;
		for (int K = 0; K < 2; ++K)
		{
			const double S = K ? -1 : 1;
			Bones[TineA + K] = Bones[Head] * TurnZ(S * In.Open, { HeadLength + In.Shear * S, 0.017 * S, 0 });
		}
	}
};

// ------------------------------------------------------------------ the shared working day
/** One stitch, or one trip for a reed. Three stitches, then a reed. */
constexpr double Cycle = 11, Round = Cycle * 4;
constexpr double Dip = 1.9, Bottom = 3.1, Rise = 6.6, Clear = 8.3, Shake = 8.55;
constexpr double Cut = 3.5, Free = 4.1, Drop = 8.5;
/** Places along the seam, visited there and back so the tines never jump. */
inline double Station(int64_t Stitch)
{
	static const double At[9] = { -0.3, -0.17, -0.02, 0.14, 0.29, 0.2, 0.06, -0.09, -0.22 };
	return At[((Stitch % 9) + 9) % 9];
}
inline int64_t Floor(double V) { return int64_t(std::floor(V)); }

/** Where the three reeds stand, in an arc round the shoulder so each is an equal reach. */
constexpr double ReedReach = 1.9, ReedBearing = 1.05, ReedGrip = 0.68;
inline double ReedAngle(int I) { return ReedBearing + (I - 1) * 0.075; }
inline V3 ReedStand(int I) { const double A = ReedAngle(I), R = ReedReach + (I == 1 ? 0.05 : 0); return { Shoulder.X + std::cos(A) * R, 0, std::sin(A) * R }; }

/** What the boom wants while it works. */
struct FWork
{
	double JX = 0, JY = 0, JZ = 0, Neck = -1.3, Pitch = -1.47, Yaw = 0, Roll = 0, Open = 0.1, Shear = 0;
	double Weave = 0, Load = 0, Pull = 0, Beat = 0, Flick = 0, Shudder = 0;
};
/** Puts the point Reach along the bill at (X, Y, Z). */
inline void Aim(FWork& W, double X, double Y, double Z, double Reach)
{
	const double Side = std::atan2(Z - Shoulder.Z, X - Shoulder.X), Flat = std::cos(W.Pitch) * Reach;
	W.JX = X - std::cos(Side) * Flat; W.JZ = Z - std::sin(Side) * Flat; W.JY = Y - std::sin(W.Pitch) * Reach;
}
inline FWork Stitch(double P, double Here, double Next, double T)
{
	FWork W;
	const double Down = Smooth(Dip, Bottom, P), Upward = Smooth(Rise, Clear, P), Home = Smooth(Clear + 0.6, Cycle, P);
	W.Weave = Smooth(Bottom - 0.35, Bottom + 0.35, P) * (1 - Smooth(Rise - 0.5, Rise + 0.1, P));
	W.Beat = (P - Bottom) / (Rise - Bottom) * Pi * 6;
	const double Ready = Smooth(Dip - 0.9, Dip - 0.25, P) * (1 - Smooth(Dip - 0.2, Dip + 0.4, P)), Look = (1 - Down) * (1 - Smooth(1.1, 1.8, P));
	double Y = Mix(Mix(0.27, -0.115, Down), 0.47, Upward);
	Y = Mix(Y, 0.27, Smooth(Clear + 0.9, Cycle, P)) + Ready * 0.05 - W.Weave * 0.05 * std::sin(W.Beat) + 0.008 * std::sin(T * 1.3) * (1 - W.Weave);
	const double Since = P - Shake;
	W.Flick = Since > 0 && Since < 0.5 ? 1 - Since * 2 : 0;
	W.Pitch = -1.47 + 0.05 * W.Weave * std::sin(W.Beat + 0.8) + 0.16 * Upward * (1 - Home) + 0.05 * Look * std::sin(P * 2.1);
	W.Neck = -1.3 - 0.06 * Upward * (1 - Home) + 0.04 * W.Weave * std::sin(W.Beat);
	W.Roll = W.Weave * 0.42 * std::sin(W.Beat * 0.5 + 0.6) + (Since > 0 ? 0.34 * std::sin(Since * 41) * std::exp(-Since * 5.5) * Smooth(0, 0.08, Since) : 0);
	W.Load = Down - Upward;
	W.Open = Mix(0.1 + 0.04 * Look * std::sin(P * 5), 0.045 + 0.05 * W.Weave * (0.5 + 0.5 * std::cos(W.Beat * 2)), W.Load > 0 ? W.Load : 0);
	W.Shear = 0.013 * W.Weave * std::sin(W.Beat * 2);
	W.Pull = Upward * (1 - Smooth(Clear - 0.2, Clear + 0.9, P));
	Aim(W, Seam.X + 0.022 * W.Weave * std::cos(W.Beat) + 0.03 * Look * std::sin(P * 2.6), Y,
		Mix(Here, Next, Smooth(Clear, Cycle - 0.5, P)) + 0.035 * Look * std::sin(P * 3.4) + 0.012 * W.Weave * std::sin(W.Beat * 0.5), Tip);
	return W;
}
/** Swings out to the stand, turns its bill on edge, closes on a stem, tugs it free and lays it along the open seam. */
inline FWork Harvest(double P, double Here, int Which, double T)
{
	struct FKey { double At, Bearing, Out, Y, Pitch, Reach, Neck, Roll, Open; };
	const V3 S = ReedStand(Which);
	const double SeamX = Seam.X - Shoulder.X, B0 = std::atan2(Here, SeamX), R0 = std::hypot(SeamX, Here), B1 = ReedAngle(Which), R1 = std::hypot(S.X - Shoulder.X, S.Z), Edge = Pi / 2;
	const FKey K[] = {
		{ 0.0, B0, R0, 0.27, -1.47, Tip, -1.30, 0, 0.10 },
		{ 1.0, B0, R0 + 0.08, 0.80, -1.10, Tip, -1.22, 0.1, 0.10 },
		{ 2.3, B1, R1 - 0.16, ReedGrip + 0.11, -0.54, Grip, -1.10, Edge, 0.17 },
		{ 2.7, B1, R1 - 0.14, ReedGrip + 0.07, -0.54, Grip, -1.10, Edge, 0.20 },
		{ 3.2, B1, R1, ReedGrip, -0.50, Grip, -1.10, Edge, 0.16 },
		{ Cut, B1, R1, ReedGrip, -0.50, Grip, -1.10, Edge, 0.012 },
		{ Free, B1, R1 - 0.03, ReedGrip + 0.03, -0.48, Grip, -1.10, Edge, 0.012 },
		{ 5.2, B1, R1 - 0.10, 1.35, -0.40, Grip, -1.00, Edge, 0.012 },
		{ 7.1, B0, R0 + 0.12, 0.72, -0.85, Grip, -1.05, 0, 0.012 },
		{ 8.3, B0, R0 - 0.06, 0.03, -1.22, Grip, -1.25, 0, 0.012 },
		{ Drop, B0, R0 - 0.06, 0.03, -1.22, Grip, -1.25, 0, 0.012 },
		{ 8.85, B0, R0 - 0.06, 0.12, -1.25, Grip, -1.25, 0, 0.14 },
		{ 9.75, B0, R0 - 0.06, 0.12, -1.25, Grip, -1.25, 0, 0.10 },
		{ Cycle, B0, R0, 0.27, -1.47, Tip, -1.30, 0, 0.10 },
	};
	int I = 0;
	while (I < int(sizeof(K) / sizeof(K[0])) - 2 && P >= K[I + 1].At) ++I;
	const FKey& A = K[I]; const FKey& N = K[I + 1];
	const double F = Smooth(A.At, N.At, P);
	// Three pulls before the stem lets go, then three firm pats to seat it.
	const double Tug = P > Cut && P < Free ? std::sin((P - Cut) / (Free - Cut) * Pi * 3) * std::sin((P - Cut) / (Free - Cut) * Pi) : 0;
	const double Pat = P > 8.85 && P < 9.75 ? 0.5 - 0.5 * std::cos((P - 8.85) / 0.9 * Pi * 6) : 0;
	const double Ponder = Smooth(1.9, 2.3, P) * (1 - Smooth(2.6, 2.95, P));
	FWork W;
	W.Pitch = Mix(A.Pitch, N.Pitch, F) + 0.05 * Tug;
	W.Neck = Mix(A.Neck, N.Neck, F);
	W.Roll = Mix(A.Roll, N.Roll, F) + 0.16 * Ponder * std::sin(P * 9);
	W.Yaw = 0.07 * Ponder * std::sin(P * 7);
	W.Open = Mix(A.Open, N.Open, F) + 0.05 * Ponder * std::sin(P * 14);
	W.Load = 0.35 * Tug + 0.5 * Pat;
	W.Shudder = P > 3.2 && P < Free ? Smooth(3.2, Cut, P) * std::sin(P * 31) : 0;
	const double Bearing = Mix(A.Bearing, N.Bearing, F), Out = Mix(A.Out, N.Out, F) - 0.05 * Tug;
	Aim(W, Shoulder.X + std::cos(Bearing) * Out, Mix(A.Y, N.Y, F) + 0.06 * Tug - 0.085 * Pat + 0.008 * std::sin(T * 1.3) * (1 - Smooth(0, 1, P) + Smooth(9.75, Cycle, P)), std::sin(Bearing) * Out, Mix(A.Reach, N.Reach, F));
	return W;
}

// ------------------------------------------------------------------ attention
struct FVisitor
{
	int Id = 0;
	double X = 0, Z = 0;
	double Top = 1.9; // crown of the head, above the water
};

/** Decides what the machine attends to and turns it into a pose. No allocation. */
class FMind
{
public:
	static constexpr int MaxVisitors = 24;
	/** It looks up inside Notice of its bill or shoulder and forgets a visitor past Forget. Regard is for its own breaks. */
	static constexpr double Notice = 7.6, Forget = 9.6, Near = 3.9, Regard = 15;
	/** Seconds it gives a new arrival, and someone standing right beside it, before the work calls. */
	static constexpr double Greeting = 12, Company = 20;

	FPose Pose;
	Frame Reeds[NumReeds];
	double Attention = 0, Effort = 0, Flick = 0;
	double Phase = 0;
	bool bHarvest = false;
	int Which = 0;  // the reed whose turn it is
	int Target = 0; // visitor Id, 0 for nobody

	/** Starts mid-task, with everyone already in sight counted as familiar. */
	void Settle(double Clock)
	{
		*this = FMind();
		for (int I = 0; I < 120; ++I) Update(1.0 / 30, Clock - (120 - I) / 30.0, nullptr, 0);
		Age = 0;
	}

	void Update(double Dt, double T, const FVisitor* Visitors, int Count)
	{
		Age += Dt;
		const FVisitor* Who = Attend(T, Visitors, Count);
		const double On = Who ? 1 : 0;
		double Away = 4, Close = 0;
		if (Who)
		{
			SeenX = Who->X; SeenZ = Who->Z; SeenTop = Who->Top;
			Away = std::hypot(SeenX - Shoulder.X, SeenZ - Shoulder.Z);
			Close = Distance(*Who);
		}
		// Waking, the bill leaves the water before it turns. Settling, it swings back first and then sinks.
		const double Hurry = Who ? Mix(0.5, 1, Smooth(2, 5.5, Close)) : 1;
		const double Lift = Ease(AlertLift, On, Who ? 0.5 * Hurry : 1.7, Dt), Turn = Ease(AlertTurn, On, Who ? 0.7 * Hurry : 1.05, Dt), Reach = Ease(AlertReach, On, Who ? 0.8 * Hurry : 1.15, Dt);
		Attention = Lift;

		// ---- work, read straight off the shared clock
		const int64_t N = Floor(T / Cycle), Group = Floor(double(N) / 4);
		Phase = T - double(N) * Cycle;
		bHarvest = N - Group * 4 == 3;
		const int64_t S = N - Group; // trips for a reed do not move it along the seam
		Which = int(((Group % NumReeds) + NumReeds) % NumReeds);
		const FWork W = bHarvest ? Harvest(Phase, Station(S), Which, T) : Stitch(Phase, Station(S), Station(S + 1), T);
		Effort = W.Weave * (1 - Lift);
		Flick = W.Flick * (1 - Lift);

		// ---- watch: the boom leans towards the visitor and the head finishes the turn
		double Bearing = std::atan2(-(SeenZ - Shoulder.Z), SeenX - Shoulder.X);
		if (std::fabs(Bearing) > 2.5 && Bearing * Value[Bear] < 0) Bearing += Bearing > 0 ? -2 * Pi : 2 * Pi; // someone crossing behind it does not whip the boom round
		const bool bSteady = Who && Away > 0.5;
		const double Tight = Ease(Crowded, On * (1 - Smooth(1.5, 2.3, Away)), 0.45, Dt), Bow = Ease(Bowing, On * (1 - Smooth(3.6, 5.6, Away)) * Smooth(1.7, 2.4, Away), 0.8, Dt);
		const double Swing = Ease(Bear, bSteady ? Clamp(Bearing * 0.72, -1.35, 1.35) : Value[Bear], 0.55, Dt);
		const double Gaze = Ease(Gazing, bSteady ? Clamp(Bearing - Swing, -1.2, 1.2) : 0, 0.3, Dt);
		const double Tilt = Ease(Tilting, (Hash(Floor(T / 2.4), 11) - 0.5) * 0.62, 0.24, Dt);
		// Bends out over the bank for company, and always leaves a stride between its bill and a face.
		const double Stretch = Ease(Stretching, Who ? Clamp(Away - Tip - 0.75, 0.5, Mix(1.02, 1.32, Bow)) : 1.02, 0.4, Dt);
		const double Level = Mix(Mix(2.42, 2.08, Bow), 2.36, Tight), WatchY = Level + Ease(Clearance, On * Tight * Clamp(SeenTop + 0.45 - Level, 0, 0.5), 0.3, Dt) + 0.018 * std::sin(T * 1.15);
		const double DropTo = std::atan2(SeenTop - 0.14 - WatchY, std::fmax(0.8, Away - Stretch));
		const double WatchPitch = Ease(Pitching, Mix(Clamp(DropTo, -0.6, 0.3), 0.3, Tight), 0.35, Dt);
		const double WatchNeck = Mix(Mix(0.92, 0.55, Bow), 1.85, Tight);

		FPose& O = Pose;
		// Rising or sinking, the boom arcs outwards. Straight up would fold the elbow shut and whip it round.
		const double Arc = 0.9 * Lift * (1 - Lift) + 0.5 * Reach * (1 - Reach);
		O.JX = Mix(W.JX, Shoulder.X + std::cos(Swing) * Stretch, Reach);
		O.JZ = Mix(W.JZ, -std::sin(Swing) * Stretch, Reach);
		const double Out = std::fmax(0.3, std::hypot(O.JX - Shoulder.X, O.JZ));
		O.JX += (O.JX - Shoulder.X) / Out * Arc; O.JZ += O.JZ / Out * Arc;
		O.JY = Mix(W.JY, WatchY, Lift);
		O.NeckPitch = Mix(W.Neck, WatchNeck, Turn);
		O.HeadPitch = Mix(W.Pitch, WatchPitch, Turn);
		O.HeadYaw = Mix(W.Yaw, Gaze, Turn);
		O.HeadRoll = Mix(W.Roll, Tilt, Turn);
		// It may still be holding a reed when it looks up.
		const double Idle = 0.02 + 0.03 * std::pow(std::fmax(0, std::sin(T * 0.9)), 6);
		O.Open = Mix(W.Open, Holding >= 0 ? 0.012 : Idle, Turn);
		O.Shear = W.Shear * (1 - Turn);

		// ---- balance: the chassis answers the boom and keeps making small corrections
		const int64_t Beat = Floor(T / 2.6);
		const double Load = W.Load * (1 - Lift), Breath = std::sin(T * 0.95);
		O.X = Spring(SX, (Hash(Beat, 1) - 0.5) * 0.022 - (O.JX - 1.3) * 0.05 + 0.012 * Load * std::sin(W.Beat), 5.2, 0.5, Dt);
		O.Y = Spring(SY, 0.008 * Breath - 0.034 * Load + 0.022 * Lift, 4.4, 0.6, Dt);
		O.Z = Spring(SZ, (Hash(Beat, 2) - 0.5) * 0.034 - O.JZ * 0.06, 4.8, 0.5, Dt);
		O.Pitch = Spring(SPitch, -0.028 * Load + 0.03 * Lift - 0.02 * Bow * Lift + 0.005 * std::sin(T * 0.7), 5, 0.55, Dt);
		O.Roll = Spring(SRoll, (Hash(Beat, 3) - 0.5) * 0.022 - O.JZ * 0.035 + 0.004 * Breath, 5.6, 0.5, Dt);
		O.Yaw = Spring(SYaw, (Hash(Beat, 4) - 0.5) * 0.02 + Swing * 0.05 * Turn, 4.2, 0.6, Dt);

		// ---- running gear
		const double Pull = W.Pull * (1 - Lift);
		O.Spool -= Ease(Spinning, Mix(0.42 + 1.7 * Pull + 0.35 * W.Weave * (1 + std::sin(W.Beat)) - (bHarvest ? 0.2 : 0), 0.14, Lift), 0.5, Dt) * Dt;
		if (O.Spool < -2 * Pi) O.Spool += 2 * Pi;
		O.Dancer = Spring(SDancer, 0.16 * Pull - 0.07 * W.Weave * std::sin(W.Beat) + 0.02 * std::sin(T * 2.3), 9, 0.3, Dt);
		const double Gust = 0.5 + 0.5 * std::sin(T * 0.37) * std::sin(T * 0.83 + 1);
		O.SwingZ = Spring(SSwingZ, 0.05 + 0.13 * Gust * std::sin(T * 2.1) - Speed[SX] * 1.6, 7.5, 0.14, Dt);
		O.SwingX = Spring(SSwingX, 0.07 * Gust * std::sin(T * 1.7 + 2) + Speed[SZ] * 1.6, 7.1, 0.14, Dt);
		O.TailX = Spring(STail, O.SwingX * 1.5 + 0.1 * Gust * std::sin(T * 3.3), 8.5, 0.2, Dt);
		// The mat rides the creek and gives under each stitch.
		O.MatY = 0.016 + 0.006 * std::sin(T * 1.25) - 0.01 * W.Weave * (0.5 + 0.5 * std::sin(W.Beat)) * (1 - Lift);
		O.MatPitch = 0.009 * std::sin(T * 1.05 + 0.6) + 0.01 * W.Weave * std::sin(W.Beat) * (1 - Lift);
		O.MatRoll = 0.012 * std::sin(T * 0.85 + 2);
		Shudder = W.Shudder;
	}

	/** Call after the rig has solved this frame's pose: a held reed hangs off the real bill. */
	void CarryReeds(double T, const FRig& Rig)
	{
		const int64_t Group = Floor(T / Round);
		Holding = -1;
		for (int I = 0; I < NumReeds; ++I)
		{
			int64_t Turn = Group - (((Group - I) % NumReeds) + NumReeds) % NumReeds;
			double Since = T - (double(Turn) * Round + Cycle * 3);
			if (Since < 0) { Turn -= NumReeds; Since += Round * double(NumReeds); }
			FTrip& Trip = Trips[I];
			if (Trip.Turn != Turn) { Trip.Turn = Turn; Trip.From = Frame(); Trip.State = Since < Cut ? Standing : Since < Drop ? Undecided : Woven; }
			if (Since >= Cut && (Trip.State == Standing || Trip.State == Undecided)) Trip.State = Attention < 0.12 ? Held : Left; // it had looked up, so this one goes on growing
			if (Since >= Drop && Trip.State == Held)
			{
				Trip.State = Attention < 0.3 ? Woven : Fallen;
				Trip.From = Reeds[I];
			}

			const Frame Root = Planted(I, T, Since < Free ? Shudder : 0);
			switch (Trip.State)
			{
			case Held:
				Holding = I;
				Reeds[I] = Blend(Root, InBill(Rig.Bones[Head]), Smooth(Cut, Free, Since));
				break;
			case Fallen:
			case Woven:
			{
				if (Since > 70)
				{
					// The next shoot comes up in the same place.
					Reeds[I] = Root;
					Reeds[I].P.Y -= 1.4 * (1 - Smooth(74, 126, Since));
					break;
				}
				const double After = Since - Drop;
				if (Trip.State == Woven)
				{
					Frame Lies;
					Lies.Y = { 0, 0, -1 }; Lies.X = { 1, 0, 0 }; Lies.Z = Lies.X.Cross(Lies.Y);
					Lies.P = Rig.Bones[Mat].Point({ -0.06, 0.014, 0 }) + V3{ 0, 0, Station(Turn * 3 + 3) + ReedGrip };
					Lies.P.Y -= 0.09 * Smooth(26, 34, Since); // drawn under as the next stitches tighten
					Reeds[I] = Trip.From.P.Size() > 0.01 ? Blend(Trip.From, Lies, Smooth(0, 0.35, After)) : Lies;
				}
				else
				{
					// Let go in mid-air: it falls flat, drifts and waterlogs.
					Frame Flat = Trip.From;
					Flat.Y = V3{ Trip.From.Y.X, 0, Trip.From.Y.Z + 0.01 }.Unit();
					Flat.X = V3{ 0, 1, 0 }.Cross(Flat.Y).Unit(); Flat.Z = Flat.X.Cross(Flat.Y);
					Frame Now = Blend(Trip.From, Flat, Smooth(0, 0.6, After));
					const double Fall = Trip.From.P.Y - 4.9 * After * After;
					Now.P.Y = std::fmax(0.005 + 0.004 * std::sin(T * 1.6), Fall) - 0.12 * Smooth(5, 11, After);
					Now.P.Z += Current * std::fmax(0, After - 0.5);
					Reeds[I] = Now;
				}
				break;
			}
			default: Reeds[I] = Root;
			}
		}
	}
	bool IsHolding() const { return Holding >= 0; }

private:
	enum : int { AlertLift, AlertTurn, AlertReach, Gazing, Bear, Crowded, Bowing, Tilting, Spinning, Pitching, Clearance, Stretching, NumEased };
	enum : int { SX, SY, SZ, SPitch, SRoll, SYaw, SDancer, SSwingX, SSwingZ, STail, NumSprings };
	enum EReed : uint8_t { Standing, Undecided, Held, Left, Woven, Fallen };
	struct FKnown { int Id = 0; bool bIn = false, bNear = false, bHere = false; double Since = -1e9, NearSince = -1e9; };
	struct FTrip { int64_t Turn = -1000000; EReed State = Standing; Frame From; };

	double Value[NumEased] = { 0, 0, 0, 0, 0, 0, 0, 0, 0.42, -0.2, 0, 1.02 }, Rate[NumEased] = {};
	double Place[NumSprings] = {}, Speed[NumSprings] = {};
	FKnown Known[MaxVisitors];
	FTrip Trips[NumReeds];
	double Age = 0, SeenX = 4, SeenZ = 0, SeenTop = 1.9, Shudder = 0;
	int64_t Slice = -1;
	int Holding = -1;

	static double Distance(const FVisitor& V)
	{
		return std::fmin(std::hypot(V.X - Shoulder.X, V.Z - Shoulder.Z), std::hypot(V.X - Seam.X, V.Z - Seam.Z));
	}

	/**
	 * Someone new gets a good look. Company right beside it gets longer. Then it goes back to work, and once a round,
	 * between stitches, it looks up at whoever is about. Everything here reads the shared clock and positions all
	 * machines already have, so two players watching it see it look at the same person.
	 */
	const FVisitor* Attend(double T, const FVisitor* V, int Count)
	{
		Count = Count < MaxVisitors ? Count : MaxVisitors;
		for (FKnown& K : Known) K.bHere = false;
		const double InRound = T - double(Floor(T / Round)) * Round;
		const bool bBreak = InRound > Cycle + 8.7 && InRound < Cycle + 15;
		const FVisitor* Wanted[MaxVisitors];
		int NumWanted = 0, Arrived = -1;
		for (int I = 0; I < Count; ++I)
		{
			FKnown* K = nullptr;
			for (FKnown& Old : Known) if (Old.Id == V[I].Id) { K = &Old; break; }
			if (!K) for (FKnown& Free1 : Known) if (Free1.Id == 0) { K = &Free1; *K = FKnown(); K->Id = V[I].Id; break; }
			if (!K) continue;
			K->bHere = true;
			const double D = Distance(V[I]);
			const bool bWasIn = K->bIn, bWasNear = K->bNear;
			K->bIn = D < (bWasIn ? Forget : Notice);
			K->bNear = D < (bWasNear ? Near + 0.9 : Near);
			if (K->bIn && !bWasIn) { K->Since = Age < 4 ? -1e9 : T; if (Age >= 4) Arrived = NumWanted; }
			if (K->bNear && !bWasNear) K->NearSince = Age < 4 ? -1e9 : T;
			const bool bGreet = K->bIn && T - K->Since < Greeting, bBeside = K->bNear && T - K->NearSince < Company;
			if (bGreet || bBeside || (bBreak && D < Regard)) Wanted[NumWanted++] = V + I;
		}
		for (FKnown& K : Known) if (!K.bHere) K = FKnown();

		const FVisitor* Now = nullptr;
		for (int I = 0; I < NumWanted; ++I) if (Wanted[I]->Id == Target) Now = Wanted[I];
		const int64_t Share = Floor(T / 4.2);
		if (Arrived >= 0 && Arrived < NumWanted) Now = Wanted[Arrived];
		else if (NumWanted && (!Now || Share != Slice))
		{
			// The nearest has its turn, then somebody else.
			int Best = 0;
			if (Share % 2 == 0 || NumWanted == 1) { for (int I = 1; I < NumWanted; ++I) if (Distance(*Wanted[I]) < Distance(*Wanted[Best])) Best = I; }
			else
			{
				double Lot = 2;
				for (int I = 0; I < NumWanted; ++I) { const double L = Hash(Share * 131 + Wanted[I]->Id, 7); if (L < Lot) { Lot = L; Best = I; } }
			}
			Now = Wanted[Best];
		}
		Slice = Share;
		Target = Now ? Now->Id : 0;
		return Now;
	}

	static Frame Planted(int I, double T, double Tremble)
	{
		const double A = ReedAngle(I);
		const V3 Lean{ 0.03 * std::sin(T * 1.1 + I) + 0.012 * std::sin(T * 2.7 + I * 2) + 0.045 * Tremble, 1, 0.022 * std::sin(T * 0.9 + I * 1.7) + 0.02 * Tremble };
		Frame F;
		F.Y = Lean.Unit();
		const V3 Out{ std::cos(A), 0, std::sin(A) };
		F.X = (Out - F.Y * Out.Dot(F.Y)).Unit();
		F.Z = F.X.Cross(F.Y);
		F.P = ReedStand(I);
		return F;
	}
	/** Across the bill, so it stands upright while the bill is on edge and lies along the mat once the bill is level. */
	static Frame InBill(const Frame& H)
	{
		Frame F;
		F.X = H.X; F.Y = H.Z * -1; F.Z = H.Y;
		F.P = H.Point({ Grip, 0, 0 }) - F.Y * ReedGrip;
		return F;
	}

	/** Critically damped approach that takes about Time seconds. */
	double Ease(int I, double Goal, double Time, double Dt)
	{
		const double W = 2 / Time, X = W * Dt, E = 1 / (1 + X + 0.48 * X * X + 0.235 * X * X * X), D = Value[I] - Goal, Step = (Rate[I] + W * D) * Dt;
		Rate[I] = (Rate[I] - W * Step) * E;
		return Value[I] = Goal + (D + Step) * E;
	}
	/** Slightly loose: the small overshoot reads as a servo finding its mark. */
	double Spring(int I, double Goal, double Frequency, double Damping, double Dt)
	{
		Speed[I] = (Speed[I] + Frequency * Frequency * (Goal - Place[I]) * Dt) / (1 + 2 * Damping * Frequency * Dt);
		return Place[I] += Speed[I] * Dt;
	}
};

// ------------------------------------------------------------------ what it does to the creek: water.ts
class FCreek
{
public:
	static constexpr int NumRings = 28, NumDrops = 48;
	static constexpr double Gravity = 9.8;
	struct FRing { double X = 0, Z = 0, Born = -1e3, Life = 1, Height = 0, Speed = 0, Wave = 0.03, Start = 0; };
	struct FDrop { V3 P, V; double Born = -1e3, Size = 0; };
	FRing Rings[NumRings];
	FDrop Drops[NumDrops];
	double Time = 0;

	/** Centre, front radius, band width and crest height right now. False when the ring is spent or not yet born. */
	bool Ring(int I, V3& Centre, double& Front, double& Width, double& Height) const
	{
		const FRing& R = Rings[I];
		const double Old = Time - R.Born, T = Old / R.Life;
		if (Old < 0 || T >= 1) return false;
		Centre = { R.X, 0, R.Z + Current * Old };
		Front = R.Start + R.Speed * Old / (1 + 0.3 * Old);
		Width = R.Wave * (1 + 0.5 * Old);
		Height = R.Height * Smooth(0, 0.12, Old) * (1 - T) * (1 - T);
		return true;
	}
	bool DropAt(int I, V3& P, double& Size, double& Drawn) const
	{
		const FDrop& D = Drops[I];
		const double Old = Time - D.Born;
		P = D.P + D.V * Old;
		P.Y -= Gravity / 2 * Old * Old;
		if (Old < 0 || P.Y < 0 || Old > 3) return false;
		Size = D.Size * Smooth(0, 0.06, Old);
		Drawn = 1 + std::fmin(1.6, std::fabs(D.V.Y - Gravity * Old) * 0.42); // beads cling round, then draw out
		return true;
	}

	/** Rings and drips follow the real tine tips, so they stay true when work is interrupted. */
	void Update(double Dt, const FRig& Rig, const FMind& Mind)
	{
		Time += Dt;
		const V3 A = Rig.TineTip(0), B = Rig.TineTip(1);
		const double X = (A.X + B.X) / 2, Y = std::fmin(A.Y, B.Y), Z = (A.Z + B.Z) / 2;
		if (Before >= 0 && Y < 0) { Ripple(X, Z, 0.0125, 0.52, 0.036, 2.4); Scatter(X, 0.015, Z, 4, 0.32, 0.9); Churn = 0.35; }
		else if (Before < 0 && Y >= 0) { Ripple(X, Z, 0.0105, 0.44, 0.032, 2.3); Scatter(X, 0.02, Z, 3, 0.2, 0.6); Drip = 0; }
		if (Y < 0)
		{
			Wet = 1;
			Churn -= Dt;
			if (Churn <= 0) { Churn = Mix(1.1, 0.55, Mind.Effort) * Mix(0.85, 1.15, Random()); Ripple(X, Z, Mix(0.004, 0.0085, Mind.Effort), 0.42, 0.028, 2); }
		}
		else if (Wet > 0.02)
		{
			Wet *= std::exp(-Dt * 0.85);
			Drip -= Dt * (Wet * Wet * 17 + Mind.Flick * 34);
			if (Drip <= 0)
			{
				Drip = Mix(0.6, 1.4, Random());
				const double R = Random(), Fling = Mind.Flick * 0.9;
				const V3 P = Rig.Bones[Random() < 0.5 ? TineA : TineB].Point({ TineLength - R * R * 0.28, 0, 0 });
				Spill(P, { (Random() - 0.5) * Fling, Fling * 0.5 * Random(), (Random() - 0.5) * 2 * Fling }, Mix(0.0032, 0.0062, Random()));
			}
		}
		Before = Y;

		// A stem shakes rings out of the water as it is tugged, and runs with water once it is free.
		if (Mind.bHarvest && Mind.Phase > 3.3 && Mind.Phase < Free && Mind.Attention < 0.12)
		{
			Tugged -= Dt;
			if (Tugged <= 0) { Tugged = 0.2; const V3 S = ReedStand(Mind.Which); Ripple(S.X, S.Z, 0.009, 0.4, 0.03, 1.8); }
		}
		if (Mind.IsHolding() && Mind.Phase > Free)
		{
			Runs -= Dt;
			if (Runs <= 0) { Runs = Mix(0.05, 0.16, Random()) * (1 + 2 * (Mind.Phase - Free)); Spill(Mind.Reeds[Mind.Which].P, {}, Mix(0.0034, 0.0066, Random())); }
		}

		// The creek laps at whichever shank the chassis has just leaned on.
		Lap -= Dt;
		if (Lap > 0) return;
		Lap = Mix(0.5, 0.95, Random());
		LapLeg = (LapLeg + 1 + int(Random() * 3)) % 4;
		const Frame& Shank = Rig.Bones[Leg + LapLeg * 4 + 2];
		const V3 P = Shank.P + Shank.X * (-Shank.P.Y / (Shank.X.Y < -0.01 ? Shank.X.Y : -1));
		Ripple(P.X, P.Z, 0.0042, 0.3, 0.026, 1.9, 0, 0.03);
	}

private:
	double Before = 1, Wet = 0, Drip = 0, Churn = 0, Lap = 0.4, Tugged = 0, Runs = 0;
	int LapLeg = 0, NextRing = 0, NextDrop = 0;
	uint32_t Seed = 0x3b9d;

	double Random() { Seed ^= Seed << 13; Seed ^= Seed >> 17; Seed ^= Seed << 5; return double(Seed) / 4294967296.0; }
	void Ripple(double X, double Z, double Height, double Speed, double Wave, double Life, double Delay = 0, double Start = 0.02)
	{
		Rings[NextRing] = { X, Z, Time + Delay, Life, Height, Speed, Wave, Start };
		NextRing = (NextRing + 1) % NumRings;
	}
	/** Releases one droplet and books the small ring it makes when it lands. */
	void Spill(const V3& P, const V3& V, double Size)
	{
		if (P.Y <= 0.01) return;
		Drops[NextDrop] = { P, V, Time, Size };
		NextDrop = (NextDrop + 1) % NumDrops;
		if (Random() < 0.45)
		{
			const double T = (V.Y + std::sqrt(V.Y * V.Y + 2 * Gravity * P.Y)) / Gravity;
			Ripple(P.X + V.X * T, P.Z + V.Z * T, 0.0045, 0.3, 0.02, 0.9, T, 0.006);
		}
	}
	void Scatter(double X, double Y, double Z, int Count, double Out, double Upward)
	{
		for (int I = 0; I < Count; ++I)
		{
			const double A = Random() * 2 * Pi, K = Out * Mix(0.4, 1, Random());
			Spill({ X, Y, Z }, { std::cos(A) * K, Upward * Mix(0.5, 1, Random()), std::sin(A) * K }, Mix(0.003, 0.0062, Random()));
		}
	}
};
}
