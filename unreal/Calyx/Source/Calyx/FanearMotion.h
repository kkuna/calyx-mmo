#pragma once
/**
 * How the Fanear stands, listens, strikes and breaks, as plain arithmetic with no engine types and no allocation.
 * Shape() and Volumes() are stateless: the same numbers give the same answer on a headless server and on every client.
 * FMotion adds what only a viewer needs: springs, planted feet, fans that come off. fanear_check.py compiles this alone.
 *
 * Centimetres and degrees in the actor's space: ground pivot, +X forward, +Y right, +Z up.
 */
#include <cmath>
#include <cstdint>

namespace Fanear
{
constexpr double Pi = 3.14159265358979323846, Rad = Pi / 180;
inline double Clamp(double V, double A, double B) { return V < A ? A : V > B ? B : V; }
inline double Mix(double A, double B, double T) { return A + (B - A) * T; }
inline double Ramp(double A, double B, double V) { const double T = Clamp((V - A) / (B - A), 0, 1); return T * T * (3 - 2 * T); }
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
	Frame operator*(const Frame& O) const { return { Turn(O.X), Turn(O.Y), Turn(O.Z), Point(O.P) }; }
	Frame Inverse() const
	{
		Frame R{ { X.X, Y.X, Z.X }, { X.Y, Y.Y, Z.Y }, { X.Z, Y.Z, Z.Z }, {} };
		R.P = R.Turn(P) * -1;
		return R;
	}
};
inline Frame Move(const V3& P) { Frame F; F.P = P; return F; }
/** Nose to the right. */
inline Frame Yaw(double Deg, const V3& P = {}) { const double C = std::cos(Deg * Rad), S = std::sin(Deg * Rad); return { { C, S, 0 }, { -S, C, 0 }, { 0, 0, 1 }, P }; }
/** Nose up. */
inline Frame Pitch(double Deg, const V3& P = {}) { const double C = std::cos(Deg * Rad), S = std::sin(Deg * Rad); return { { C, 0, S }, { 0, 1, 0 }, { -S, 0, C }, P }; }
/** Right side down. */
inline Frame Roll(double Deg, const V3& P = {}) { const double C = std::cos(Deg * Rad), S = std::sin(Deg * Rad); return { { 1, 0, 0 }, { 0, C, -S }, { 0, S, C }, P }; }
/** X along Dir, Z as near to Near as it can be. */
inline Frame Along(const V3& Dir, const V3& Near, const V3& P)
{
	Frame F; F.X = Dir.Unit(); F.Y = Near.Cross(F.X).Unit(); F.Z = F.X.Cross(F.Y); F.P = P;
	return F;
}
inline Frame Blend(const Frame& A, const Frame& B, double T)
{
	Frame F = Along(A.X * (1 - T) + B.X * T, A.Z * (1 - T) + B.Z * T, A.P * (1 - T) + B.P * T);
	return F;
}

// ------------------------------------------------------------------ the animal
constexpr int NumLegs = 3, NumFans = 2, NumPanels = 16, NumLines = NumPanels + 1;
enum EBone : int
{
	Body, Head, Lid,
	Leg,                                  // coxa, femur, tibia, foot, collar, ram barrel, ram rod: front left, front right, rear
	LegBones = 7,
	Fan = Leg + LegBones * NumLegs,       // mast, hub, stub, ram barrel, ram rod, then the pleats from the top down: left, right
	FanPanel = 5,
	FanBones = FanPanel + NumPanels,
	NumBones = Fan + FanBones * NumFans
};
const V3 Middle{ -6, 0, 60 }, Neck{ 62, 0, 62 }, Sensor{ 92, 0, 58 }, LidAt{ 74, 0, 72 }, Hub{ 0, 46, 80 };
const V3 Hips[NumLegs] = { { 36, -38, 58 }, { 36, 38, 58 }, { -56, 0, 60 } };
const V3 Stand[NumLegs] = { { 74, -102, 0 }, { 74, 102, 0 }, { -108, 0, 0 } };
constexpr double Ankle = 12, Femur[NumLegs] = { 46, 46, 40 }, Tibia[NumLegs] = { 64, 64, 58 };
/** Pleats run from Inner to Outer. One panel between two fold lines spans Panel degrees however far the fan is open. */
constexpr double Inner = 16, Outer = 108, Panel = 11.5;
/** Left is -1 and right is +1, so one set of numbers serves both fans. */
inline double Side(int I) { return I ? 1 : -1; }

/** How one fan is held. Pan turns its face outwards, Roll tips its top outwards, Lean lays it back. */
struct FFan
{
	double Pan = 0, Rolled = 0, Lean = 0;
	double Mid = 54;    // where its centre line points, from straight up towards the outside
	double Sweep = 146; // how far it is open
	double Cup = 0;     // how far the pleats lean into a dish
};
/** Everything that can be posed, before feet and springs. */
struct FShape
{
	double X = 0, Y = 0, Z = 0, Pitched = 0, Rolled = 0, Turned = 0; // body, about Middle
	double HeadYaw = 0, HeadPitch = 0, LidUp = 0;
	FFan Fans[NumFans];
};
constexpr int NumChannels = sizeof(FShape) / sizeof(double);

/** What the game knows. The same values UFanearVisualComponent::Present receives. */
struct FInput
{
	double Alert = 0, Focus = 0, Lunge = 0, Hurt = 0, Down = 0, Turn = 0, Time = 0;
	int Broken = 0; // bit 1 left fan, bit 2 right fan
	bool Has(int I) const { return !(Broken & (1 << I)); }
};

/** One reading: stamp a foot, turn the fans to a new bearing, hold still and listen. */
constexpr double Reading = 4.6;
inline double Held(double T, uint32_t Salt, double From, double To)
{
	const double K = T / Reading; const int64_t N = int64_t(std::floor(K));
	return Mix(Hash(N - 1, Salt), Hash(N, Salt), Ramp(From, To, K - double(N)));
}
/** Which foot is stamped in this reading, and how high it is now. */
inline double Stamp(double T, int I)
{
	const double K = T / Reading; const int64_t N = int64_t(std::floor(K)); const double S = (K - double(N)) * Reading;
	if (int(Hash(N, 31) * 3) % NumLegs != I || S > 0.62) return 0;
	return S < 0.44 ? 15 * Ramp(0, 0.36, S) : 15 * (1 - Clamp((S - 0.44) / 0.09, 0, 1)); // up slowly, down hard
}

inline void Lay(FFan& A, const FFan& B, double T)
{
	A.Pan = Mix(A.Pan, B.Pan, T); A.Rolled = Mix(A.Rolled, B.Rolled, T); A.Lean = Mix(A.Lean, B.Lean, T);
	A.Mid = Mix(A.Mid, B.Mid, T); A.Sweep = Mix(A.Sweep, B.Sweep, T); A.Cup = Mix(A.Cup, B.Cup, T);
}
/** The whole animal's pose from what the game knows. No memory. */
inline FShape Shape(const FInput& In)
{
	const double A = Clamp(In.Alert, 0, 1), F = Clamp(In.Focus, 0, 1), L = Clamp(In.Lunge, 0, 1), H = Clamp(In.Hurt, 0, 1), D = Clamp(In.Down, 0, 1), T = In.Time;
	const double Aim = Ramp(0, 0.25, F), Fold = Ramp(0.25, 0.58, F), Snap = Ramp(0.70, 0.83, F), Hold = Ramp(0.83, 0.9, F);
	const double Tuck = Ramp(0, 0.16, L) * (1 - Ramp(0.6, 0.95, L)), Reach = std::sin(Pi * Ramp(0.05, 1, L));
	const bool bLeft = In.Has(0), bRight = In.Has(1), bWhole = bLeft && bRight, bOne = bLeft != bRight;
	const double Awake = 1 - D;
	FShape S;

	// ---- fans
	for (int I = 0; I < NumFans; ++I)
	{
		FFan& N = S.Fans[I]; const uint32_t Salt = 40 + uint32_t(I) * 7;
		// Surveying, each fan keeps its own bearing and opens as far as that reading needs.
		N.Pan = Mix(-8, 64, Held(T, Salt, 0.17, 0.36)); N.Sweep = Mix(100, 146, Held(T, Salt + 1, 0.15, 0.42)); N.Mid = Mix(46, 58, Held(T, Salt + 2, 0.17, 0.4));
		N.Lean = Mix(8, 26, Held(T, Salt + 3, 0.2, 0.4)); N.Cup = Mix(4, 16, Held(T, Salt + 4, 0.34, 0.5)); N.Rolled = 4;
		Lay(N, { 12 + 5 * std::sin(T * 1.7 + I * 2), 4, 7, 46, 136, 11 }, A);
		if (!bWhole)
		{
			// The one that is left swings across to cover both sides, overshoots, and tries again.
			const int64_t Try = int64_t(std::floor(T / 0.85)); const double K = Ramp(0, 0.2, T / 0.85 - double(Try));
			const double Hunt = Mix(Hash(Try - 1, 91), Hash(Try, 91), K) - 0.5;
			Lay(N, { -12 + 44 * Hunt, -6, 3, 25 + 12 * Hunt, 120, 14 }, 0.45 + 0.55 * A);
		}
		Lay(N, { 2, 3, 4, 48, 140, 15 }, Aim);
		Lay(N, { 12, 14, 70, 48, 32, 2 }, Fold);                                         // ears back
		if (bWhole) Lay(N, { -8, 2, -3, 49, 140, 30 }, Snap); else Lay(N, { -9, -6, 2, 30, 118, 12 }, Snap); // and forward into one dish
		N.Cup += Hold * 0.9 * std::sin(T * 47 + I); N.Sweep += Hold * 1.2 * std::sin(T * 39 + I * 2);
		Lay(N, { 8, 12, 62, 50, 58, 4 }, Tuck);
		Lay(N, { N.Pan + 22, N.Rolled + 10, N.Lean + 24, N.Mid + 8, N.Sweep * 0.55, -5 }, H * Awake);
		// Dead, one lies spread on the grass and the other is caught half shut.
		if (I) Lay(N, { 22, 21, 74, 62, 132, -2 }, Ramp(0.15, 0.95, D)); else Lay(N, { 8, 24, 66, 74, 76, 1 }, Ramp(0.3, 1, D));
	}

	// ---- body: low and busy, up to look, down to gather, forward to strike
	const double Breath = std::sin(T * 1.15);
	S.Z = Mix(-10 + 0.7 * Breath, -4 + 0.4 * Breath, A); S.Pitched = Mix(-1.5, 2.5, A); S.X = -2 * A;
	S.HeadYaw = Mix(26 * (Held(T, 77, 0.2, 0.34) - 0.5), 0, A); S.HeadPitch = Mix(-13, 2, A); S.LidUp = Mix(4, 16, A);
	S.X += Mix(0, -11, Fold) + Mix(0, 19, Snap); S.Z += Mix(0, -9, Fold) + Mix(0, 9, Snap); S.Pitched += Mix(0, 5, Fold) + Mix(0, -9, Snap);
	S.HeadPitch += Mix(0, -6, Fold) + Mix(0, 8, Snap); S.LidUp += Mix(0, -15, Fold) + Mix(0, 19, Snap);
	S.X += 24 * Reach; S.Z += -9 * Tuck - 3 * Reach; S.Pitched += -8 * Reach; S.HeadPitch += -7 * Reach; S.LidUp = Mix(S.LidUp, -2, Tuck);
	if (bOne)
	{
		// It leans under the fan it has left, and turns that shoulder to whatever it is facing.
		const double K = bRight ? 1 : -1, Full = (1 - 0.7 * Tuck) * Awake;
		S.Rolled += 7.5 * K * Full; S.Turned -= 15 * K * Full; S.HeadYaw += 13 * K * Full; S.Y -= 3 * K * Full;
	}
	else if (!bLeft)
	{
		S.Z -= 5; S.HeadYaw += 17 * std::sin(T * 2.3) * (1 - 0.6 * F) * Awake; S.HeadPitch += 4;
	}
	S.X -= 13 * H * Awake; S.Z -= 8 * H * Awake; S.Pitched += 8 * H * Awake; S.Rolled += 5 * H * Awake * (bRight ? 1 : -1); S.HeadPitch -= 14 * H * Awake; S.LidUp = Mix(S.LidUp, -4, H);
	const double Sink = Ramp(0, 0.55, D), Settle = Ramp(0.35, 1, D);
	S.X = Mix(S.X, 7, Sink); S.Y *= 1 - Sink; S.Z = Mix(S.Z, -27, Sink); S.Pitched = Mix(S.Pitched, -4.5, Settle); S.Rolled = Mix(S.Rolled, 8, Settle); S.Turned = Mix(S.Turned, 4, Settle);
	S.HeadPitch = Mix(S.HeadPitch, -19, Settle); S.HeadYaw = Mix(S.HeadYaw, 15, Settle); S.LidUp = Mix(S.LidUp, -4, Settle);
	return S;
}

inline Frame BodyFrame(const FShape& S)
{
	return Move(Middle + V3{ S.X, S.Y, S.Z }) * Yaw(S.Turned) * Pitch(S.Pitched) * Roll(S.Rolled) * Move(Middle * -1);
}
inline V3 HubAt(int I) { return { Hub.X, Hub.Y * Side(I), Hub.Z }; }
inline Frame MastFrame(const Frame& B, const FFan& N, int I) { return B * Yaw(N.Pan * Side(I), HubAt(I)); }
inline Frame HubFrame(const Frame& Mast, const FFan& N, int I) { return Mast * Roll(N.Rolled * Side(I)) * Pitch(N.Lean); }
inline Frame HeadFrame(const Frame& B, const FShape& S) { return B * Move(Neck) * Yaw(S.HeadYaw) * Pitch(S.HeadPitch); }
/**
 * How far fold lines stand in front of and behind the fan's own surface, in degrees. The angle between neighbouring
 * lines is always Panel, so no pleat ever stretches and a closing fan gets thicker.
 */
inline double Pleat(double Sweep, double Cup)
{
	const double Gap = std::cos(Clamp(Sweep / NumPanels, 0.5, Panel - 0.2) * Rad);
	return std::acos(Clamp((2 * std::cos(Panel * Rad) + std::cos(2 * Cup * Rad) * (1 - Gap)) / (1 + Gap), -1, 1)) * 0.5 / Rad;
}
/** Direction of a fold line in the hub's space. Even lines carry ribs and stand forward. */
inline V3 Fold(const FFan& N, int I, int J, double Deep, double Flutter = 0)
{
	const double At = (N.Mid + (double(J) / NumPanels - 0.5) * N.Sweep) * Rad, Rise = (N.Cup + (J % 2 ? -Deep : Deep) + Flutter) * Rad;
	return { std::sin(Rise), Side(I) * std::cos(Rise) * std::sin(At), std::cos(Rise) * std::cos(At) };
}
/** Every pleat as a rigid frame in the hub's space: X out along its middle, Y towards the next pleat down. */
inline void Pleats(const FFan& N, int I, const double* Flutter, const Frame& Base, Frame* Panels)
{
	const double Deep = Pleat(N.Sweep, N.Cup); V3 A = Fold(N, I, 0, Deep, Flutter ? Flutter[0] : 0);
	for (int J = 0; J < NumPanels; ++J)
	{
		const V3 B = Fold(N, I, J + 1, Deep, Flutter ? Flutter[J + 1] : 0);
		Frame F; F.X = (A + B).Unit(); F.Y = (B - A); F.Y = (F.Y - F.X * F.X.Dot(F.Y)).Unit(); F.Z = F.X.Cross(F.Y);
		Panels[J] = Base * F; A = B;
	}
}

// ------------------------------------------------------------------ for hit detection
struct FBox { V3 Centre, X{ 1, 0, 0 }, Y{ 0, 1, 0 }, Z{ 0, 0, 1 }, Half; };
struct FVolumes
{
	FBox Torso;
	V3 Eye; double EyeRadius = 14;
	/** X is the way the fan faces, Z runs from the hub along its middle, Y along its edge. */
	FBox Fans[NumFans];
	V3 Hubs[NumFans];
	bool bFan[NumFans] = { true, true };
};
/** Where everything solid is, in the actor's space. Multiply by the actor's transform. */
inline FVolumes Volumes(const FInput& In)
{
	const FShape S = Shape(In); const Frame B = BodyFrame(S); FVolumes V;
	V.Torso = { B.Point(Middle), B.X, B.Y, B.Z, { 88, 58, 27 } };
	V.Eye = (HeadFrame(B, S) * Move(Sensor - Neck)).P;
	for (int I = 0; I < NumFans; ++I)
	{
		const FFan& N = S.Fans[I]; const Frame H = HubFrame(MastFrame(B, N, I), N, I);
		// A dish is flatter seen along its own middle, so the box leans with half of it.
		const double Cup = N.Cup * 0.5 * Rad, Deep = Pleat(N.Sweep, N.Cup), Mid = N.Mid * Rad, S1 = Side(I);
		const V3 Out{ 0, S1 * std::sin(Mid), std::cos(Mid) }, Across{ 0, S1 * std::cos(Mid), -std::sin(Mid) };
		const V3 Length = Out * std::cos(Cup) + V3{ std::sin(Cup), 0, 0 }, Face = V3{ std::cos(Cup), 0, 0 } - Out * std::sin(Cup);
		double Lo[3] = { 1e9, 1e9, 1e9 }, Hi[3] = { -1e9, -1e9, -1e9 };
		for (int J = 0; J < NumLines; ++J) for (int K = 0; K < 2; ++K)
		{
			const V3 P = Fold(N, I, J, Deep) * (K ? Outer : Inner); const double Q[3] = { P.Dot(Face), P.Dot(Across), P.Dot(Length) };
			for (int G = 0; G < 3; ++G) { Lo[G] = std::fmin(Lo[G], Q[G] - 1); Hi[G] = std::fmax(Hi[G], Q[G] + 1); }
		}
		V.Fans[I] = { H.Point(Face * ((Lo[0] + Hi[0]) / 2) + Across * ((Lo[1] + Hi[1]) / 2) + Length * ((Lo[2] + Hi[2]) / 2)), H.Turn(Face), H.Turn(Across), H.Turn(Length), { (Hi[0] - Lo[0]) / 2, (Hi[1] - Lo[1]) / 2, (Hi[2] - Lo[2]) / 2 } };
		V.Hubs[I] = H.P; V.bFan[I] = In.Has(I);
	}
	return V;
}

/**
 * Does a moving ball of this radius, going from A to B in the actor's space, touch fan I itself? A fan's box has large empty
 * corners; use this after the box says maybe. Along is 0 at A and 1 at B.
 */
inline bool TouchesFan(const FInput& In, int I, const V3& A, const V3& B, double Radius, double& Along)
{
	if (!In.Has(I)) return false;
	const FShape S = Shape(In); const Frame Base = HubFrame(MastFrame(BodyFrame(S), S.Fans[I], I), S.Fans[I], I);
	Frame Panels[NumPanels]; Pleats(S.Fans[I], I, nullptr, Base, Panels);
	const double Slope = std::tan(Panel * Rad / 2), Reach = std::fmax(Radius, 0.5); bool bHit = false; Along = 1;
	for (const Frame& P : Panels)
	{
		const Frame Back = P.Inverse(); const V3 From = Back.Point(A), D = Back.Point(B) - From;
		// The stretch of the path that lies within reach of this pleat's plane.
		double T0 = 0, T1 = 1;
		if (std::fabs(D.Z) > 1e-6) { const double U = (-Reach - From.Z) / D.Z, V = (Reach - From.Z) / D.Z; T0 = std::fmax(0, std::fmin(U, V)); T1 = std::fmin(1, std::fmax(U, V)); }
		else if (std::fabs(From.Z) > Reach) continue;
		if (T0 > T1) continue;
		// Then cut it by the pleat's four sides.
		const auto Cut = [&](double Start, double Rate) { if (std::fabs(Rate) < 1e-9) { if (Start < 0) T0 = 2; } else if (Rate > 0) T0 = std::fmax(T0, -Start / Rate); else T1 = std::fmin(T1, -Start / Rate); };
		Cut(From.X - Inner + Reach, D.X); Cut(Outer + Reach - From.X, -D.X); Cut(From.X * Slope + Reach - From.Y, D.X * Slope - D.Y); Cut(From.X * Slope + Reach + From.Y, D.X * Slope + D.Y);
		if (T0 <= T1 && T0 <= Along) { Along = T0; bHit = true; }
	}
	return bHit;
}

// ------------------------------------------------------------------ the rig
struct FRamSpec { V3 From, To; double Barrel, Rod; };
/** From the mast, which only pans, to the back of the hub, which leans. */
const FRamSpec FanRam{ { -15, 0, -17 }, { -5, 0, 5 }, 14, 14.5 };
/** From the coxa to the underside of the femur. */
const FRamSpec LegRam{ { -4, 0, -21 }, { 15.5, 0, -4.5 }, 18.3, 18.6 };

struct FRig
{
	Frame Bones[NumBones];
	double RamLength[NumLegs + NumFans] = {};

	/** Feet are soles in the actor's space. Press lowers each collar into the soil. */
	void Solve(const FShape& S, const Frame Feet[NumLegs], const double Press[NumLegs], const double Flutter[NumFans][NumLines] = nullptr)
	{
		const Frame B = BodyFrame(S);
		Bones[Body] = B * Move(Middle);
		Bones[Head] = HeadFrame(B, S);
		Bones[Lid] = Bones[Head] * Pitch(S.LidUp, LidAt - Neck);
		for (int I = 0; I < NumLegs; ++I)
		{
			Frame* F = Bones + Leg + I * LegBones;
			const V3 Hip = B.Point(Hips[I]), Foot = Feet[I].Point({ 0, 0, Ankle }), Q = Foot - Hip;
			// The coxa turns about the body's own upright to face the foot, then both links work in that plane.
			const V3 Flat = Q - B.Z * Q.Dot(B.Z);
			F[0] = Along(Flat, B.Z, Hip);
			const double U = Q.Dot(F[0].X), W = Q.Dot(F[0].Z), A = Femur[I], C = Tibia[I];
			const double R = Clamp(std::hypot(U, W), C - A + 2, A + C - 0.5), Aim = std::atan2(W, U);
			const double Bend = std::acos(Clamp((A * A + R * R - C * C) / (2 * A * R), -1, 1)), Lift = Aim + Bend; // knees stand high and wide
			F[1] = F[0] * Pitch(Lift / Rad);
			const V3 Knee = F[1].Point({ A, 0, 0 });
			F[2] = Along(Foot - Knee, F[0].X, Knee); // its back is towards the body
			F[3] = Feet[I]; F[3].P = Foot;
			F[4] = F[3] * Move({ 0, 0, -3.5 * Press[I] });
			Ram(F[0], F[1], LegRam, F + 5, RamLength[I]);
		}
		for (int I = 0; I < NumFans; ++I)
		{
			Frame* F = Bones + Fan + I * FanBones;
			F[0] = MastFrame(B, S.Fans[I], I);
			F[1] = F[2] = HubFrame(F[0], S.Fans[I], I);
			Ram(F[0], F[1], FanRam, F + 3, RamLength[NumLegs + I]);
			Pleats(S.Fans[I], I, Flutter ? Flutter[I] : nullptr, F[1], F + FanPanel);
		}
	}
	/** The pose the mesh is modelled in. */
	void Rest() { Frame Feet[NumLegs]; for (int I = 0; I < NumLegs; ++I) Feet[I].P = Stand[I]; const double None[NumLegs] = {}; Solve(FShape(), Feet, None); }

private:
	static void Ram(const Frame& A, const Frame& B, const FRamSpec& R, Frame* Out, double& Length)
	{
		const V3 From = A.Point(R.From), To = B.Point(R.To);
		Length = (To - From).Size();
		Out[0] = Along(To - From, A.Y, From);
		Out[1] = Along(From - To, A.Y, To);
	}
};

// ------------------------------------------------------------------ what a viewer sees
/** Height of the ground under a point, all in world space. Return Z when nothing is known. */
typedef double (*FGround)(void* Context, double X, double Y, double Z);

class FMotion
{
public:
	static constexpr int NumSparks = 28;
	struct FSpark { V3 P, V; double Life = 0, Full = 1; };
	/** A fan that has come off, in world space. */
	struct FLoose { double Age = -1, Fall = 0.5; Frame From; V3 V; double Floor = 0, Spin = 0; };

	FRig Rig;                       // in the actor's space
	bool bFanShown[NumFans] = { true, true }, bStub[NumFans] = {};
	double Charge = 0;              // membranes, 0 to 1
	double Warning = 0;             // sensor, 0 teal to 1 amber
	double Eye = 1;                 // sensor brightness
	double PulseAge = -1;           // seconds since a pulse left, or -1
	FSpark Sparks[NumSparks];       // in world space
	bool bSparks = false;
	FShape Now;                     // the pose being drawn

	/** Places the animal at rest. Nothing that is already broken or dead makes an event of it. */
	void Reset() { bStarted = false; }

	void Update(const Frame& Where, double Dt, const FInput& In, double Speed, FGround Ground = nullptr, void* Context = nullptr)
	{
		Dt = Clamp(Dt, 0, 0.2);
		if (!bStarted || (Where.P - Was.P).Size() > 200) Begin(Where, In, Ground, Context);
		Notice(Where, In, Ground, Context);
		const int Steps = int(std::ceil(Dt * 90)); const double Step = Steps ? Dt / Steps : 0;
		const V3 Went = Where.P - Was.P;
		const V3 Drift = Dt > 1e-5 ? Went * (1 / Dt) : Velocity;
		for (int I = 0; I < Steps; ++I)
		{
			Velocity = Velocity + (Drift - Velocity) * Clamp(Step * 22, 0, 1);
			Walk(Where, Step, In, Speed, Ground, Context);
			Ease(Step, In);
		}
		Was = Where; Last = In;
		Finish(Where, Dt, In);
	}

private:
	struct FFoot { V3 At, From, To; double Swing = -1, Lasts = 0.3, Heading = 0, HeadingFrom = 0, HeadingTo = 0, Pressed = 1, Rest = 0; };
	FFoot Feet[NumLegs];
	FLoose Loose[NumFans];
	double Value[NumChannels] = {}, Rate[NumChannels] = {};
	Frame Was; V3 Velocity; FInput Last;
	double Gait = 0, Shiver = 0, Clock = 0;
	bool bStarted = false;
	uint32_t Seed = 20270101u;

	static double Heading(const Frame& F) { return std::atan2(F.X.Y, F.X.X) / Rad; }
	static double Near(double A, double B) { double D = std::fmod(A - B, 360); if (D > 180) D -= 360; if (D < -180) D += 360; return B + D; }
	double Random() { Seed = Seed * 1664525u + 1013904223u; return double(Seed >> 8) / 16777216.0; }

	void Begin(const Frame& Where, const FInput& In, FGround Ground, void* Context)
	{
		const FShape S = Shape(In); const double* From = reinterpret_cast<const double*>(&S);
		for (int I = 0; I < NumChannels; ++I) { Value[I] = From[I]; Rate[I] = 0; }
		for (int I = 0; I < NumLegs; ++I) { Feet[I] = FFoot(); Feet[I].At = Drop(Where.Point(Spread(I, In)), Ground, Context); Feet[I].Heading = Heading(Where); }
		for (int I = 0; I < NumFans; ++I) { Loose[I] = FLoose(); }
		for (FSpark& P : Sparks) P.Life = 0;
		Was = Where; Velocity = {}; Last = In; PulseAge = -1; Gait = 0; Shiver = 0; bSparks = false; bStarted = true;
	}
	static V3 Drop(V3 P, FGround Ground, void* Context) { if (Ground) P.Z = Ground(Context, P.X, P.Y, P.Z); return P; }
	/** Where a foot wants to be. They slide apart as it goes down. */
	static V3 Spread(int I, const FInput& In) { const double D = Ramp(0, 0.6, In.Down); V3 P = Stand[I]; P.Y *= 1 + 0.12 * D; P.X += (I < 2 ? 9 : -9) * D; return P; }

	void Kick(double& Channel, double By) { Rate[&Channel - reinterpret_cast<double*>(&Now)] += By; }

	/** Turns changes in what the game says into events. */
	void Notice(const Frame& Where, const FInput& In, FGround Ground, void* Context)
	{
		const bool bAlive = In.Down < 0.02;
		if (Last.Focus > 0.9 && In.Focus < 0.1 && !In.Broken && bAlive && In.Hurt < 0.3)
		{
			PulseAge = 0; Charge = 1;
			Kick(Now.X, -210); Kick(Now.Pitched, 60);
			for (int I = 0; I < NumFans; ++I) { Kick(Now.Fans[I].Cup, -420); Kick(Now.Fans[I].Lean, 260); }
		}
		if (In.Hurt > Last.Hurt + 0.25) { const double S = Random() < 0.5 ? -1 : 1; Kick(Now.X, -90); Kick(Now.Rolled, 75 * S); Kick(Now.HeadYaw, 160 * S); Shiver = 1; }
		for (int I = 0; I < NumFans; ++I)
		{
			if (In.Has(I)) { Loose[I].Age = -1; continue; }
			if (!Last.Has(I)) continue;
			FLoose& L = Loose[I]; const double S = Side(I);
			L.Age = 0; L.From = Where * Rig.Bones[Fan + I * FanBones + 1];
			L.V = Where.Turn({ -70 - 60 * Random(), S * (150 + 60 * Random()), 250 }); L.Spin = S * (1.0 + 0.25 * Random());
			const V3 Land = L.From.P + V3{ L.V.X, L.V.Y, 0 } * 0.7; L.Floor = Ground ? Ground(Context, Land.X, Land.Y, Where.P.Z) : Where.P.Z;
			const double High = std::fmax(5, L.From.P.Z - L.Floor - 9);
			L.Fall = (L.V.Z + std::sqrt(L.V.Z * L.V.Z + 2 * 980 * High)) / 980;
			Kick(Now.Rolled, -150 * S); Kick(Now.Y, -120 * S); Kick(Now.Z, -90); Shiver = 1;
			if (bAlive || In.Down < 1) Burst(L.From.P, L.V * 0.5, 16);
		}
	}
	void Burst(const V3& P, const V3& Push, int Count)
	{
		for (FSpark& B : Sparks)
		{
			if (B.Life > 0) continue;
			if (--Count < 0) return;
			B.P = P; B.V = Push + V3{ Random() * 2 - 1, Random() * 2 - 1, Random() * 1.6 - 0.5 } * 260; B.Life = B.Full = 0.25 + 0.5 * Random();
		}
	}

	/** Feet stay where they were put until it is their turn. One at a time when slow; when fast, both hands and then the foot. */
	void Walk(const Frame& Where, double Dt, const FInput& In, double Speed, FGround Ground, void* Context)
	{
		const double Flat = std::hypot(Velocity.X, Velocity.Y), Fast = Ramp(150, 330, std::fmax(Flat, std::fmin(Speed, Flat * 1.3)));
		const double Stride = Mix(54, 140, Clamp(Flat / 420, 0, 1)), Turning = std::fabs(In.Turn) * Rad * 85;
		const double Period = Clamp(Stride / std::fmax(1, Flat + Turning * 0.8), 0.36, 1.15), Swing = Period * Mix(0.30, 0.60, Fast);
		static const double Slow[NumLegs] = { 0, 0.667, 0.333 }, Bound[NumLegs] = { 0, 0.05, 0.5 };
		bool bWants = false; int InAir = 0;
		for (int I = 0; I < NumLegs; ++I) { bWants |= (Feet[I].At - Where.Point(Spread(I, In))).Size() > 15 || Feet[I].Swing >= 0; InAir += Feet[I].Swing >= 0; }
		const bool bGoing = Flat > 8 || Turning > 8 || bWants;
		const double Before = Gait;
		if (bGoing) Gait += Dt / Period; else Gait = 0.999;
		for (int I = 0; I < NumLegs; ++I)
		{
			FFoot& F = Feet[I]; const V3 Home = Where.Point(Spread(I, In));
			const double Off = Mix(Slow[I], Bound[I], Fast); const V3 Gap = { F.At.X - Home.X, F.At.Y - Home.Y, 0 };
			if (F.Swing < 0)
			{
				const bool bTurn = std::floor(Before - Off) != std::floor(Gait - Off), bLeap = In.Lunge > (I < 2 ? 0.10 : 0.2) && In.Lunge < 0.6 && Flat > 150;
				const bool bLate = bLeap || Gap.Size() > (Fast > 0.5 ? 44.0 : InAir ? 74.0 : 54.0);
				if (In.Lunge <= 0.02 || In.Lunge > 0.5 || bLate) if ((bTurn && (Gap.Size() > 5 || std::fabs(Near(Heading(Where), F.Heading) - F.Heading) > 5)) || bLate)
				{
					F.Swing = 0; ++InAir; F.Lasts = bLeap ? std::fmax(0.14, (0.86 - In.Lunge) * 0.55) : Clamp(Swing, 0.13, 0.36); F.From = F.At; F.HeadingFrom = F.Heading;
				}
			}
			if (F.Swing >= 0)
			{
				// Aims for the middle of the next stance, and keeps correcting until it lands.
				const V3 Lead = { Velocity.X, Velocity.Y, 0 }; const double Ahead = F.Lasts * (1 - Clamp(F.Swing, 0, 1)) + (Period - F.Lasts) * 0.5;
				if (F.Swing < 0.92) { F.To = Drop(Home + Lead * Ahead, Ground, Context); F.HeadingTo = Near(Heading(Where) + In.Turn * 0.12, F.HeadingFrom); }
				F.Swing += Dt / F.Lasts;
				const double K = Clamp(F.Swing, 0, 1), E = Ramp(0, 1, K);
				F.At = F.From + (F.To - F.From) * E; F.At.Z += std::sin(Pi * std::pow(K, 0.8)) * Mix(I < 2 ? 15 : 11, 20, Fast); F.Heading = Mix(F.HeadingFrom, F.HeadingTo, E);
				F.Pressed = std::fmax(0, F.Pressed - Dt * 12);
				if (F.Swing >= 1) { F.Swing = -1; F.At = F.To; F.Rest = 0; }
			}
			else { F.Rest += Dt; F.Pressed += (Ramp(0.05, 0.3, F.Rest) - F.Pressed) * Clamp(Dt * 14, 0, 1); }
		}
	}

	void Ease(double Dt, const FInput& In)
	{
		Clock += Dt;
		const FShape Want = Shape(In); const double* Goal = reinterpret_cast<const double*>(&Want);
		// The snap has to land on time. Everything else has some weight to it.
		const bool bSnap = (In.Focus > 0.68 && In.Focus < 0.9) || (In.Lunge > 0 && In.Lunge < 0.3);
		for (int I = 0; I < NumChannels; ++I)
		{
			const bool bFan = I >= NumChannels - NumFans * int(sizeof(FFan) / sizeof(double));
			const double W = bFan ? (bSnap ? 42 : 22) : (bSnap ? 30 : 13), Damp = bFan ? (bSnap ? 0.8 : 0.66) : 0.7;
			Rate[I] = (Rate[I] + W * W * (Goal[I] - Value[I]) * Dt) / (1 + 2 * Damp * W * Dt);
			Value[I] += Rate[I] * Dt;
		}
		Shiver *= std::exp(-Dt * 5);
		for (FLoose& L : Loose) if (L.Age >= 0) L.Age += Dt;
		if (PulseAge >= 0) PulseAge = PulseAge > 1 ? -1 : PulseAge + Dt;
		const double Full = !In.Broken && In.Down <= 0 ? Ramp(0.68, 1, In.Focus) : 0.25 * Ramp(0.7, 1, In.Focus) * (Hash(int64_t(Clock * 22), 5) > 0.45);
		Charge += (Full - Charge) * Clamp(Dt * (Full > Charge ? 18 : 7), 0, 1);
		Warning += (std::fmax(0.25 * In.Alert, Ramp(0.05, 0.4, std::fmax(In.Focus, In.Lunge))) - Warning) * Clamp(Dt * 9, 0, 1);
		const double Lit = In.Down > 0.5 ? 0 : In.Down > 0.05 || In.Hurt > 0.4 ? double(Hash(int64_t(Clock * 17), 9) > 0.5) : 0.8 + 0.2 * std::sin(Clock * 2.2) + 0.9 * In.Focus;
		Eye += (Lit - Eye) * Clamp(Dt * 20, 0, 1);
		bSparks = false;
		for (FSpark& B : Sparks) if (B.Life > 0) { B.Life -= Dt; B.V.Z -= 980 * Dt; B.P = B.P + B.V * Dt; bSparks = true; }
	}

	void Finish(const Frame& Where, double Dt, const FInput& In)
	{
		(void)Dt;
		double* Out = reinterpret_cast<double*>(&Now);
		for (int I = 0; I < NumChannels; ++I) Out[I] = Value[I];
		for (FFan& N : Now.Fans) { N.Sweep = Clamp(N.Sweep, 12, 168); N.Cup = Clamp(N.Cup, -20, 44); }

		// ---- feet, and a body that leans over the ones that carry it
		const Frame Home = Where.Inverse(); Frame Soles[NumLegs]; double Press[NumLegs], Low[NumLegs]; V3 Lean; double Carry = 0;
		const double Idle = (1 - In.Alert) * (1 - Ramp(4, 20, std::hypot(Velocity.X, Velocity.Y))) * (In.Down > 0 || In.Hurt > 0.1 || In.Focus > 0 ? 0 : 1);
		for (int I = 0; I < NumLegs; ++I)
		{
			const FFoot& F = Feet[I]; Soles[I] = Yaw(F.Heading - Heading(Where)); Soles[I].P = Home.Point(F.At);
			Low[I] = F.Swing < 0 ? Soles[I].P.Z : Home.Point(F.To).Z;
			if (F.Swing < 0) { Lean = Lean + (Soles[I].P - Stand[I]); Lean = Lean + V3{ Stand[I].X, Stand[I].Y, 0 } * 0.34; Carry += 1; }
			const double High = F.Swing < 0 ? Stamp(In.Time, I) * Idle : 0;
			Soles[I].P.Z += High; Press[I] = F.Pressed * (High > 0.5 ? 0 : 1);
			Lifted[I] += ((High > 0 ? 1.0 : 0.0) - Lifted[I]) * 0.2;
		}
		if (Carry > 0) Lean = Lean * (1 / Carry);
		const double K = Clamp(Dt * 7, 0, 1) * (Dt > 0 ? 1 : 0);
		Sway = Sway + (V3{ Clamp(Lean.X, -40, 40), Clamp(Lean.Y, -40, 40), 0 } - Sway) * K;
		Rise += ((Low[0] + Low[1] + Low[2]) / 3 - Rise) * K; Tip += (std::atan2((Low[0] + Low[1]) / 2 - Low[2], 150) / Rad - Tip) * K; Bank += (std::atan2(Low[0] - Low[1], 176) / Rad - Bank) * K;
		FShape S = Now;
		S.X += Sway.X * 0.22; S.Y += Sway.Y * 0.24; S.Rolled += Sway.Y * 0.10 + Clamp(Bank, -18, 18) * 0.8; S.Pitched += Clamp(Tip, -18, 18) * 0.8; S.Z += Clamp(Rise, -35, 35);
		S.Y += Lifted[0] * 3 - Lifted[1] * 3; S.Rolled += Lifted[0] * 1.5 - Lifted[1] * 1.5;
		const double Jitter = Shiver * std::sin(Clock * 58); S.Rolled += Jitter * 1.6; S.HeadYaw += Jitter * 3;

		// ---- pleats shiver as sound runs through them, hub to edge, and blow about when it is hit
		double Flutter[NumFans][NumLines];
		const double Listen = (0.55 + 0.35 * In.Alert) * (1 - Ramp(0, 0.4, In.Down)), After = PulseAge >= 0 ? std::exp(-PulseAge * 6) * 2.2 : 0;
		for (int I = 0; I < NumFans; ++I) for (int J = 0; J < NumLines; ++J) Flutter[I][J] = Listen * std::sin(Clock * 5.2 - J * 0.62 + I * 1.9) + (After + Shiver * 2.2) * std::sin(Clock * 61 - J * 0.9) + Charge * 0.5 * std::sin(Clock * 90 + J * 0.8);
		// A leg that cannot reach drags its foot. It never comes apart.
		const Frame Trunk = BodyFrame(S);
		for (int I = 0; I < NumLegs; ++I)
		{
			const V3 Hip = Trunk.Point(Hips[I]), To = Soles[I].Point({ 0, 0, Ankle }) - Hip; const double Most = Femur[I] + Tibia[I] - 1.5, Far = To.Size();
			if (Far > Most) Soles[I].P = Soles[I].P - To * (1 - Most / Far);
		}
		Rig.Solve(S, Soles, Press, Flutter);

		for (int I = 0; I < NumFans; ++I)
		{
			bStub[I] = !In.Has(I); bFanShown[I] = In.Has(I);
			FLoose& L = Loose[I];
			if (bFanShown[I]) continue;
			Frame* F = Rig.Bones + Fan + I * FanBones;
			// The bare hub still tries to aim a fan that is not there.
			const Frame Twitch = Yaw(7 * Side(I) * std::sin(Clock * 3.1) * (Hash(int64_t(Clock * 1.3), 3) > 0.4) * (1 - In.Down)); F[2] = F[1] = F[1] * Twitch;
			if (L.Age < 0 || L.Age > Gone) continue;
			bFanShown[I] = true;
			const Frame At = Home * Tumble(L, I);
			FFan Limp = Now.Fans[I]; const double Shut = Ramp(0, L.Fall, L.Age); Limp.Mid = Mix(Limp.Mid, 60, Shut); Limp.Sweep = Mix(Limp.Sweep, 96, Shut); Limp.Cup = Mix(Limp.Cup, 1, Shut);
			const double Ring = std::exp(-std::fmax(0, L.Age - L.Fall) * 7) * (L.Age > L.Fall ? 5 : 1.5);
			double Loosely[NumLines]; for (int J = 0; J < NumLines; ++J) Loosely[J] = Ring * std::sin(Clock * 44 - J);
			Pleats(Limp, I, Loosely, At, F + FanPanel);
		}
	}
	/** Seconds a fan lies in the grass before it sinks. Long enough to walk over and look at. */
	static constexpr double Gone = 16;
	double Lifted[NumLegs] = {}, Rise = 0, Tip = 0, Bank = 0;
	V3 Sway;

	static Frame Tumble(const FLoose& L, int I)
	{
		const double T = std::fmin(L.Age, L.Fall), K = T / L.Fall, After = L.Age - L.Fall;
		// Comes down flat on its back with the pleats to the sky, outer edge resting on the grass.
		const V3 Flat = V3{ L.From.X.X, L.From.X.Y, 0 }.Unit();
		Frame Lies = Along(Flat, { 0, 0, 1 }, {}) * Pitch(86);
		Frame F = Blend(L.From, Lies, Ramp(0.1, 1, K)) * Roll(360 * std::floor(L.Spin) * Ramp(0, 1, K)) * Pitch(-22 * std::sin(Pi * K));
		F.P = L.From.P + L.V * T + V3{ 0, 0, -490 * T * T };
		if (After > 0)
		{
			const double Hop = 0.24; F.P.Z = L.Floor + 9 + (After < Hop ? 9 * std::sin(Pi * After / Hop) : 0);
			const V3 Slide = V3{ L.V.X, L.V.Y, 0 } * 0.10 * (1 - std::exp(-After * 7)); F.P = F.P + Slide;
			F = F * Roll(6 * Side(I) * std::exp(-After * 6) * std::sin(After * 26));
			F.P.Z -= 34 * Ramp(Gone - 2.5, Gone, L.Age);
		}
		return F;
	}
};
}
