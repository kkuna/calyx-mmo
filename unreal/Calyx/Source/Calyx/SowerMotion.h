#pragma once
// How a Sower stands, walks, tends its seed, charges and falls. Plain arithmetic with no engine types, so that
// scripts/sower_check.py and sower_preview.py can compile and watch the very code the game runs. See design/sower.md.
// Centimetres in Unreal's axes: +X forward, +Y right, +Z up. Pitch lifts the nose, yaw turns right, roll leans right.
#include <cmath>
#include <cstdint>
#include <initializer_list>

namespace SowerRig
{
constexpr double Pi = 3.14159265358979323846, Deg = Pi / 180;
struct V3
{
	double X = 0, Y = 0, Z = 0;
	V3 operator+(const V3& O) const { return { X + O.X, Y + O.Y, Z + O.Z }; }
	V3 operator-(const V3& O) const { return { X - O.X, Y - O.Y, Z - O.Z }; }
	V3 operator*(double S) const { return { X * S, Y * S, Z * S }; }
};
inline double Dot(const V3& A, const V3& B) { return A.X * B.X + A.Y * B.Y + A.Z * B.Z; }
inline V3 Cross(const V3& A, const V3& B) { return { A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X }; }
inline double Length(const V3& A) { return std::sqrt(Dot(A, A)); }
inline V3 Unit(const V3& A) { const double L = Length(A); return L > 1e-9 ? A * (1 / L) : V3{ 0, 0, 1 }; }
inline double Clamp(double V, double A, double B) { return V < A ? A : V > B ? B : V; }
inline double Mix(double A, double B, double T) { return A + (B - A) * T; }
inline V3 Mix(const V3& A, const V3& B, double T) { return A + (B - A) * T; }
inline double Smooth(double A, double B, double V) { const double T = Clamp((V - A) / (B - A), 0, 1); return T * T * (3 - 2 * T); }
inline double Window(double V, double A, double B, double C, double D) { return Smooth(A, B, V) * (1 - Smooth(C, D, V)); }
inline double Wrap(double V) { return V - std::floor(V); }
inline double Near(double A) { return A - 2 * Pi * std::floor((A + Pi) / (2 * Pi)); }
inline double Hash(double N) { return Wrap(std::sin(N * 12.9898 + 4.137) * 43758.5453); }

/** Where a part's own axes point, and where its joint is. Z may be longer or shorter than one: that is the squeeze of a leaf spring. */
struct Frame
{
	V3 X{ 1, 0, 0 }, Y{ 0, 1, 0 }, Z{ 0, 0, 1 }, P;
	V3 Turn(const V3& V) const { return X * V.X + Y * V.Y + Z * V.Z; }
	V3 At(const V3& V) const { return P + Turn(V); }
};
inline Frame Turned(double Yaw, double Pitch, double Roll)
{
	const double Cy = std::cos(Yaw), Sy = std::sin(Yaw), Cp = std::cos(Pitch), Sp = std::sin(Pitch), Cr = std::cos(Roll), Sr = std::sin(Roll);
	const V3 Fwd{ Cy * Cp, Sy * Cp, Sp }, Side{ -Sy, Cy, 0 }, Up{ -Cy * Sp, -Sy * Sp, Cp };
	return { Fwd, Side * Cr - Up * Sr, Up * Cr + Side * Sr, {} };
}
inline Frame Joined(const Frame& Parent, const V3& At, const Frame& Own) { return { Parent.Turn(Own.X), Parent.Turn(Own.Y), Parent.Turn(Own.Z), Parent.At(At) }; }

struct Springy
{
	double Value = 0, Speed = 0;
	void Step(double Rest, double Stiffness, double Damping, double Dt)
	{
		for (double Left = Dt; Left > 1e-6; Left -= 1.0 / 120)
		{
			const double H = Left < 1.0 / 120 ? Left : 1.0 / 120;
			Speed += ((Rest - Value) * Stiffness - Speed * Damping) * H;
			Value += Speed * H;
		}
	}
};

// ---- the model's joints, as sower_model.ts has them. sower_check.py compares the two.
enum EPart : int32_t { Body, Drum, Neck1, Neck2, Head, EarL, EarR, Plow, Guard, Fuel, Spent, Boom, CombL, CombM, CombR, Leg0, NumParts = Leg0 + 16 }; // legs FL FR RL RR, each Upper Shank Spring Hoof
constexpr V3 Pivot[Leg0] = { { 0, 0, 118 }, { -42, 0, 113 }, { 55, 0, 133 }, { 73.5, 0, 166 }, { 89, 0, 194 }, { 87.5, -5, 201 }, { 87.5, 5, 201 }, { 46, 0, 104 }, { -36, 0, 63.5 }, { -58, 0, 70 }, { -58, 0, 70 }, { -84, 0, 115 }, { -123, -14, 74 }, { -123, 0, 74 }, { -123, 14, 74 } };
constexpr V3 Shoulder{ 38, 25, 102 }, Hip{ -58, 31, 102 };
constexpr double UpperF = 31, UpperR = 33, ShankF = 40, ShankR = 47, Spring = 45, Ankle = 7.5, FootF = 40, FootR = -64;
constexpr double LooseSeconds = 14, SinkSeconds = 2;   // a plow on the ground lies this long, then sinks out of sight

struct Input
{
	double Dt = 0;
	V3 At;            // the actor's origin in the world, on the ground
	double Yaw = 0;   // radians
	double Speed = 0, Alert = 0, Paw = 0, Charge = 0, Hurt = 0, Down = 0, Turn = 0 /* degrees per second */, Time = 0;
	bool bNoPlow = false, bNoFuel = false;
};

struct Rig
{
	struct Foot
	{
		V3 At, From, Normal{ 0, 0, 1 };   // the sole, in the world
		double Yaw = 0, Swing = 0, Squeeze = 0, Lift = 0;
		bool bUp = false, bSettling = false;
	};
	// ---- results, in the world
	Frame Part[NumParts];
	bool bShown[NumParts];
	double Eyes = 1, Cell = 0.5, Ember = 0, Anger = 0, Flash = 0, Sow = 0, SeedDrop = 78, Pace = 0;
	Foot Feet[4];
	double Short[4] = {};   // how far a leg fell short of its foot, for the offline check

	template <class TGround> void Update(const Input& In, TGround&& Surface)
	{
		const double Dt = Clamp(In.Dt, 0, 0.1);
		const V3 Step = In.At - Last;
		const bool bJump = Dot(Step, Step) > 250.0 * 250.0;
		const bool bFirst = !bReady;
		if (Dt <= 0 && !bFirst && !bJump) return;
		Last = In.At;
		const V3 Fwd{ std::cos(In.Yaw), std::sin(In.Yaw), 0 }, Right{ -Fwd.Y, Fwd.X, 0 };
		const double Speed = Clamp(std::fabs(In.Speed), 0, 1500), W = Clamp(In.Turn, -400, 400) * Deg;
		auto Damp = [&](double& V, double To, double Rate) { V = bFirst ? To : To + (V - To) * std::exp(-Rate * Dt); };

		// Away from the shared terrain, on a bridge or a slab, the ground is taken as level with the actor.
		const double OnLand = 1 - Smooth(20, 45, std::fabs(Surface(In.At.X, In.At.Y) - In.At.Z));
		auto Ground = [&](double X, double Y) { return In.At.Z + OnLand * Clamp(Surface(X, Y) - In.At.Z, -80, 80); };

		if (bFirst) { Seed = Hash(std::floor(In.At.X * 0.1) + std::floor(In.At.Y * 0.1) * 1.7); Clock = In.Time; }
		Clock += Dt;
		const double Late = In.Time - Clock;
		Clock = std::fabs(Late) > 0.5 ? In.Time : Clock + Late * 0.05; // a clock of our own, so a corrected server clock never jerks the pose
		if (bFirst || bJump) Velocity = Fwd * Speed;
		else
		{
			const double K = 1 - std::exp(-14 * Dt);
			Velocity = Velocity + (V3{ Step.X, Step.Y, 0 } * (1 / Dt) - Velocity) * K;
		}

		// ---- moods
		const bool bPlow = !In.bNoPlow;
		const double Brace = bPlow ? Clamp(In.Charge > 0 ? 1.0 : Smooth(0, 0.34, In.Paw), 0, 1) : 0;
		Damp(Low, Brace * (1 - Fall), Brace > Low ? 11 : 4.5);
		Damp(Wary, Clamp(In.Alert, 0, 1) * (1 - Fall), In.Alert > Wary ? 9 : 2.5);
		Damp(Pace, (Speed > 0.6 * Length(Velocity) ? Speed : 0.6 * Length(Velocity)) + std::fabs(W) * 40, 11);
		const bool bMoving = Pace > 14 && Fall < 0.02;
		const double Going = Smooth(8, 60, Pace), Trot = Smooth(150, 270, Pace), Bound = Smooth(360, 500, Pace), Flee = Bound * (1 - Low);
		Damp(Calm, (1 - Going) * (1 - Smooth(0.15, 0.5, Wary)) * (1 - Low) * (1 - Fall) * (In.Paw > 0 ? 0 : 1), 3);
		Damp(Anger, Low * (1 - Fall), 8);

		// ---- hurt: one flinch as the blow lands
		if (!bFirst && In.Hurt > 0.15 && HurtWas <= 0.15)
		{
			const double Side = Hash(std::floor(Clock * 7) + Seed * 31) < 0.5 ? -1 : 1;
			FlinchPitch.Speed += 1.5; FlinchRoll.Speed += Side * 1.9; Whip.Speed += Side * 4.5; Dip.Speed -= 75;
		}
		HurtWas = In.Hurt;
		Flash = Clamp(In.Hurt, 0, 1) * (1 - Fall);

		// ---- what has been broken, and whether we saw it happen
		if (!bFirst && In.bNoPlow && !bNoPlow) Shed(Fwd, Right);
		if (!In.bNoPlow) Loose.bOut = false;
		if (!bFirst && In.bNoFuel && !bNoFuel) { Heat = 1; FlinchPitch.Speed -= 1.6; FlinchRoll.Speed += 1.2; Dip.Speed += 60; }
		if (!In.bNoFuel) Heat = 0;
		bNoPlow = In.bNoPlow; bNoFuel = In.bNoFuel;
		Heat *= std::exp(-Dt * 0.45);

		// ---- falling: takes a moment of its own even if it arrives as a step
		const double Want = Clamp(In.Down, 0, 1);
		if (bFirst) Fall = Want; else Fall = Want > Fall ? (Fall + Dt / 0.95 < Want ? Fall + Dt / 0.95 : Want) : (Fall - Dt / 0.7 > Want ? Fall - Dt / 0.7 : Want);
		const double Drop = Fall < 0.62 ? (Fall / 0.62) * (Fall / 0.62) : 1, Knock = Fall > 0.62 ? std::sin((Fall - 0.62) / 0.38 * Pi) * 0.07 * (Fall < 0.999) : 0;

		// ---- gait: walk, trot, then bounds on both pairs
		const double Stride = 70 + 0.42 * Pace, Rate = bMoving ? (Pace / Stride > 0.55 ? Pace / Stride : 0.55) : 0, Duty = Mix(Mix(0.64, 0.46, Trot), 0.25, Bound);
		Phase = Wrap(Phase + Rate * Dt);
		const double Offset[4] = { Mix(0.25, 0.5, Trot), Mix(Mix(0.75, 1.0, Trot), 0.56, Bound), 0, Mix(0.5, 0.06, Bound) };
		const double Height = Mix(Mix(11, 18, Trot), 27, Bound) * (1 - 0.35 * Low);

		// ---- the ground under the animal, as an offset from its actor so that a steady slope has no lag
		double Under[4];
		for (int i = 0; i < 4; ++i) { const V3 H = Home(i, In.At, Fwd, Right); Under[i] = Ground(H.X, H.Y) - In.At.Z; }
		const double Fore = (Under[0] + Under[1]) / 2, Hind = (Under[2] + Under[3]) / 2, Span = FootF - FootR;
		Damp(LandZ, Hind + (Fore - Hind) * (-FootR / Span), 14);
		Damp(LandPitch, std::atan2(Fore - Hind, Span) * 0.92, 12);
		Damp(LandRoll, -std::atan2((Under[1] + Under[3] - Under[0] - Under[2]) / 2, 56) * 0.55, 10);

		for (int i = 0; i < 4; ++i) Walk(i, In, Fwd, Right, W, bFirst || bJump, bMoving, Wrap(Phase + Offset[i]), Duty, Rate, Height, Going, Ground, Dt);

		// ---- seed tending. One round takes eleven seconds: rake, sniff the soil, look about.
		const double Round = Wrap(Clock / 11 + Seed), Rake = Calm * Window(Round, 0.0, 0.05, 0.34, 0.4), Sniff = Calm * Window(Round, 0.42, 0.5, 0.64, 0.71), Look = Calm * Window(Round, 0.73, 0.77, 0.94, 0.99);
		const double Sweep = std::sin((Round - 0.02) / 0.36 * 2 * Pi * 4);
		Damp(Sow, (Rake + (1 - Calm) * Going * (1 - 0.6 * Bound)) * (1 - Smooth(0.3, 0.7, Wary)) * (1 - Low) * (1 - Fall), 6);
		// The drum rolls along with the ground, and ticks round one rib at a time while the animal stands and rakes.
		const double Ticks = Clamp(Round / 0.38, 0, 1) * 8, Tick = (std::floor(Ticks) + Smooth(0, 0.35, Wrap(Ticks))) * (2 * Pi / 14);
		if (bFirst) TickWas = Tick;
		Spin = Near(Spin + Pace * Going * (1 - Fall) * Dt / 62 + Clamp(Tick - TickWas, 0, 0.3) * Calm);
		TickWas = Tick;

		// ---- body
		const double Beat = 2 * Pi * Phase, Sigh = std::sin(Clock * 1.9 + Seed * 9);
		const double Hop = -std::cos(2 * Beat - 4 * Pi * (Duty / 2)) * Mix(1.1, 4.2, Trot), Leap = -std::cos(2 * (Beat - 2 * Pi * 0.14)) * 5.5 + std::sin(Beat - 2 * Pi * 0.11) * 5;
		const double Bob = Going * (1 - 0.45 * Low) * (Mix(Hop, Leap, Bound) + 3 * Bound) + Sigh * 0.5 * (1 - Going);
		const double Rock = Going * (Bound * 6.5 * std::sin(Beat - 2 * Pi * 0.11) * (1 - 0.45 * Low) + (1 - Bound) * std::sin(2 * Beat) * 0.9) * Deg;
		const double Roll = Going * (1 - Trot) * std::sin(Beat) * 2.0 * Deg + Rake * Sweep * -1.6 * Deg, Lean = Clamp(W * Pace * 0.00034, -0.19, 0.19);
		Damp(Tilt, Lean, 6);
		const double Load = Low * Smooth(0.72, 1, In.Paw) * (In.Charge > 0 ? 0 : 1), Brake = Low * Smooth(0.8, 0.97, In.Charge), Shiver = Load * std::sin(Clock * 47) * 0.5;
		Damp(Crouch, Low * 19 + Load * 3 + Sniff * 2 + Wary * (1 - Going) * -2.5, 12);
		Damp(Nose, (Low * -8.5 + Load * 2.5 + Brake * 9 + Sniff * -3 + Wary * (1 - Going) * 1.5 - Flee * 1.0) * Deg, 11);
		Damp(Shift, Low * -3 - Load * 9 - Brake * 10 + Wary * (1 - Going) * -2, 10);
		Damp(Aside, Scrape(In.Paw) * -4.5, 9);
		FlinchPitch.Step(0, 190, 15, Dt); FlinchRoll.Step(0, 190, 13, Dt); Whip.Step(0, 120, 11, Dt); Dip.Step(0, 260, 20, Dt);

		const double Stand = Pivot[Body].Z + LandZ + Bob - Crouch + Dip.Value + Shiver;
		const double Pitch = LandPitch + (Rock + Nose + FlinchPitch.Value) * (1 - Drop), LieRoll = (bPlow ? 50 : 68) * Deg;
		const double Over = Mix(LandRoll + Roll + Tilt + FlinchRoll.Value, LieRoll - Knock * 1.6, Drop);
		double Flat, FlatPitch; Lie(Over, bPlow, Flat, FlatPitch);
		Part[Body] = Turned(In.Yaw, Mix(Pitch, LandPitch + FlatPitch, Drop), Over);
		Part[Body].P = In.At + Fwd * (Shift * (1 - Drop)) + Right * (Aside + Drop * 26) + V3{ 0, 0, Mix(Stand, LandZ + Flat, Drop) + Knock * 60 };
		// On a slope or in a long stride the body sinks until every planted foot is within reach.
		double Need = 0;
		for (int i = 0; i < 4; ++i)
		{
			if (Feet[i].bUp) continue;
			const V3& J = i < 2 ? Shoulder : Hip; const V3 Top = Part[Body].At(V3{ J.X, J.Y * (i % 2 ? 1 : -1), J.Z } - Pivot[Body]), D = Top - (Feet[i].At + Feet[i].Normal * Ankle);
			const double Most = (i < 2 ? UpperF + ShankF : UpperR + ShankR) * 0.995 + Spring * (1 - Feet[i].Squeeze) - 0.6, Flatly = D.X * D.X + D.Y * D.Y, Over2 = D.Z - std::sqrt(Clamp(Most * Most - Flatly, 2500, 1e9));
			Need = Over2 > Need ? Over2 : Need;
		}
		Damp(Sag, Clamp(Need, 0, 34) * (1 - Drop), Need > Sag ? 60 : 6);
		Part[Body].P.Z -= Sag;
		const Frame& B = Part[Body];
		auto Hang = [&](EPart Which, EPart Parent, const Frame& Own) { Part[Which] = Joined(Part[Parent], Pivot[Which] - Pivot[Parent], Own); };

		Hang(Drum, Body, Turned(0, -Spin, 0));

		// ---- neck and head. The head keeps its own level while the body works below it.
		const double Glance = std::floor(Clock / 0.85 + Seed * 5), Dart = (Hash(Glance) - 0.5) * 2 * (Hash(Glance + 0.5) > 0.35);
		const double About = Look * (Smooth(0.76, 0.79, Round) - 2 * Smooth(0.84, 0.88, Round) + Smooth(0.92, 0.96, Round)) * -50 * Deg;
		Damp(Gaze, (Clamp(W * 0.32, -0.6, 0.6) + Wary * (1 - Going) * Dart * 34 * Deg) * (1 - Low), 13);
		const double Nibble = Sniff * std::sin(Clock * 8.5) * 2.2, Nod = Going * (1 - Bound) * std::sin(2 * Beat + 0.9) * 2.2;
		Damp(Neck[0], (-5 + Wary * 15 - Sniff * 46 + Low * 31 - Flee * 15 * (1 - 0.4 * Wary)) * Deg, 9);
		Damp(Neck[1], (-3 + Wary * 8 - Sniff * 78 - Low * 66 - Flee * 3) * Deg, 8);
		Damp(Neck[2], (-3 + Wary * 5 - Sniff * 44 - Low * 8 + Flee * 5) * Deg, 10);
		const double Limp = Drop * Smooth(0.3, 0.9, Fall), Awake = 1 - Limp, Sight = (Gaze + About + Whip.Value * 0.4) * Awake;
		const double A = (Neck[0] + Nod * Deg - Rock * 0.5) * Awake - (bPlow ? 54 : 18) * Deg * Limp, C = (Neck[1] - Rock * 0.4) * Awake - (bPlow ? 42 : 12) * Deg * Limp;
		Hang(Neck1, Body, Turned(Sight * 0.34 + Limp * 0.5, A, 0));
		Hang(Neck2, Neck1, Turned(Sight * 0.33 + Limp * 0.35, C, 0));
		const double Level = Neck[2] + Nibble * Deg - (Pitch - LandPitch * 0.5) - A - C;
		Hang(Head, Neck2, Turned(Sight * 0.4 + Limp * 0.15, Mix(Level, (bPlow ? 40 : 29) * Deg, Limp), std::sin(Clock * 0.7 + Seed * 5) * Wary * 5 * Deg * Awake));
		for (int s = 0; s < 2; ++s)
		{
			const double Side = s ? 1 : -1, Beatlet = std::floor(Clock / 1.3 + s * 0.37 + Seed * 3), Flick = Hash(Beatlet + s * 7) > 0.62 ? Window(Wrap(Clock / 1.3 + s * 0.37 + Seed * 3), 0, 0.05, 0.09, 0.2) : 0;
			Damp(Ear[s], (-Wary * 20 + Low * 46 + Flee * 30 + Limp * 50 + In.Hurt * 30) * Deg, 15);
			Hang(s ? EarR : EarL, Head, Turned(Side * (Wary * -12 + Low * 8) * Deg + Gaze * 0.3, Ear[s] + Flick * 24 * Deg * Awake + Rock * -0.8, Side * (Low * -6 + Flick * 16) * Deg));
		}

		// ---- plow, guard and cartridge
		if (bPlow) { Damp(Share, (Low * -19 + Brake * 6) * Deg, 10); Hang(Plow, Body, Turned(0, Share + Rock * -0.3 + Going * (1 - Low) * std::sin(2 * Beat + 2) * 0.7 * Deg, 0)); }
		else Tumble(Ground, Dt);
		if (bFirst) { Lash.Value = Drop * -40 * Deg; }
		if (bFirst) Flap.Value = bPlow ? 0 : 76 * Deg;
		const double Jolt = Clamp(-Rock * 2.5 + Going * std::sin(2 * Beat) * 0.09, -0.35, 0.35);
		Flap.Step(bPlow ? 0 : Mix(76 * Deg, 30 * Deg, Drop) + Jolt, bPlow ? 500 : 95, bPlow ? 30 : 5, Dt);
		Flap.Value = Clamp(Flap.Value, 0, 1.75);
		Hang(Guard, Body, Turned(0, Flap.Value, 0));
		Hang(Fuel, Body, Turned(0, 0, 0)); Hang(Spent, Body, Turned(0, 0, 0));

		// ---- boom and comb: trailing in the grass, raised like a deer's tail when it runs
		const double Flag = Clamp(Flee + Wary * 0.35 + Low * 0.3, 0, 1) * (1 - Drop);
		Wag.Step(Clamp(-W * 0.3, -0.45, 0.45) * (1 - Drop) + Rake * Sweep * 15 * Deg + Flee * std::sin(Beat) * 0.1 - Drop * 0.1, 70, 9, Dt);
		Lash.Step((Flag * -40 + Rake * std::cos((Round - 0.02) / 0.36 * 2 * Pi * 8) * 3) * Deg - Rock * 1.1 - (Pitch - LandPitch) * (1 - Flag) * 0.9 + Load * std::sin(Clock * 31) * 0.05 - Drop * 40 * Deg, 110, 13, Dt);
		Hang(Boom, Body, Turned(Wag.Value, Lash.Value, -Over * 0.95 * Drop));   // a fallen animal's comb still lies flat
		const Frame& Tail = Part[Boom];
		for (int k = 0; k < 3; ++k)
		{
			// The reeds are turned about their bar until the tips just touch the soil behind.
			const EPart Which = EPart(CombL + k);
			const V3 Bar = Tail.At(Pivot[Which] - Pivot[Boom]), Tip = Bar - Part[Body].X * 30;
			const double High = Bar.Z - Ground(Tip.X, Tip.Y) - 2, Reach = 78, Rest = 22.6 * Deg, Own = std::asin(Clamp(Tail.X.Z, -1, 1));
			const double Drag = Rest - std::acos(Clamp(High / Reach, -0.2, 1)), Spread = (k - 1) * (Flag * 13 + Low * 5) * Deg;
			const double Goal = Mix(Drag, (-38 + 9 * std::sin(Beat * 1 - 0.8 * k) * Bound) * Deg, Flag) - Own;
			Reed[k].Step(Goal + (k - 1) * Wag.Value * 0.22, 420, 30, Dt);
			if (bFirst) { Reed[k].Value = Goal; Reed[k].Speed = 0; }
			Hang(Which, Boom, Turned(-Spread + Rake * std::sin((Round - 0.02) / 0.36 * 2 * Pi * 4 - 0.5 * k) * 3 * Deg, Reed[k].Value, Spread * 0.5));
		}

		// ---- legs
		for (int i = 0; i < 4; ++i)
		{
			const bool bFront = i < 2; const double Side = i % 2 ? 1 : -1, Lp = Wrap(Phase + Offset[i]);
			Foot& F = Feet[i];
			const V3 J = bFront ? Shoulder : Hip, Top = B.At(V3{ J.X, J.Y * Side, J.Z } - Pivot[Body]);
			const double Carry = F.bUp ? -0.03 : Going * std::sin(Pi * Clamp(Lp / Duty, 0, 1)) * Mix(0.05, 0.16, Trot) + (bFront ? Low * 0.05 : Load * 0.13 + Brake * 0.12);
			Damp(F.Squeeze, Carry * (1 - Drop), 24);
			V3 Sole = F.At; double Toe = F.bUp ? (-46 * std::sin(Pi * std::pow(F.Swing, 0.7)) + 12 * Smooth(0.6, 1, F.Swing)) * Deg * Mix(0.5, 1, Trot) * (F.bSettling ? 0.5 : 1) : 0, Tuck = F.Lift / 27;
			if (i == 1 && F.bUp) { Damp(Stroke, 0, 20); Damp(StrokeUp, 0, 20); }
			if (i == 1 && !F.bUp)
			{
				double Back, Up; PawStroke(In.Paw * (In.Charge > 0 ? 0 : 1) * (bPlow ? 1 : 0), Back, Up);
				Damp(Stroke, Back * (1 - Going), 30); Damp(StrokeUp, Up * (1 - Going), 30);
				Sole = Sole + Fwd * Stroke; Sole.Z = Ground(Sole.X, Sole.Y) + StrokeUp; Toe = -StrokeUp * 2.6 * Deg + Clamp(-Stroke, 0, 30) * -0.7 * Deg; Tuck = StrokeUp / 27;
			}
			V3 N = Unit(Mix(F.Normal, V3{ 0, 0, 1 }, F.bUp ? std::sin(Pi * F.Swing) : 0.0));
			V3 Joint = Sole + N * Ankle;
			if (Drop > 0)
			{
				const V3 Slack = B.At(V3{ bFront ? (i ? 62.0 : 48.0) : (i == 3 ? -98.0 : -80.0), (bFront ? 24 : 28) * Side, bFront ? 62.0 : 54.0 } - Pivot[Body]);
				V3 Lying = Slack; Lying.Z = Ground(Slack.X, Slack.Y) + (i % 2 ? 14 : 15);
				Joint = Mix(Joint, Lying, Drop); Toe = Mix(Toe, -50 * Deg, Drop);
			}
			Limb(i, Top, Joint, B.Y, F.Squeeze, Tuck * (1 - Drop) + 0.35 * Drop);
			// The hoof lies on the slope it stands on, and keeps the heading it was set down with.
			const Frame Flat2 = Turned(F.Yaw, Toe, Drop * (Over * 0.6));
			const V3 Zed = Unit(Flat2.Z + (N - V3{ 0, 0, 1 })), Wye = Unit(Flat2.Y - Zed * Dot(Flat2.Y, Zed));
			Part[Leg0 + i * 4 + 3] = { Cross(Wye, Zed), Wye, Zed, Part[Leg0 + i * 4 + 3].P };
		}

		// ---- lights and what can be seen
		const double Flicker = Fall > 0.02 && Fall < 0.9 ? (Hash(std::floor(Clock * 19)) > 0.45 ? 1 : 0.2) : 1;
		Eyes = (1 + 0.25 * Wary + 0.5 * Low) * (1 - Smooth(0.2, 0.95, Fall)) * Flicker + Flash * 0.5;
		Cell = (bPlow ? 0.55 : 1.55 + 0.45 * std::sin(Clock * 5.2)) * (1 - 0.8 * Smooth(0.3, 1, Fall)) + Flash * 0.4;
		Ember = Heat * 2.2 * (0.8 + 0.2 * std::sin(Clock * 13));
		SeedDrop = Part[Body].P.Z - In.At.Z - 40;
		for (bool& b : bShown) b = true;
		bShown[Plow] = bPlow || (Loose.bOut && Loose.Age < LooseSeconds + SinkSeconds);
		bShown[Fuel] = !bNoFuel; bShown[Spent] = bNoFuel;
		bReady = true;
	}

	/** True while a torn-off plow is still moving or sinking, so that a distant animal is not posed too rarely. */
	bool IsPlowLoose() const { return Loose.bOut && Loose.Age < LooseSeconds + SinkSeconds; }

private:
	struct FLoose { bool bOut = false; double Age = 0, Yaw = 0, Pitch = 0, Roll = 0, YawRate = 0, PitchRate = 0, RollRate = 0; V3 At, Speed; } Loose;
	Springy FlinchPitch, FlinchRoll, Whip, Dip, Flap, Wag, Lash, Reed[3];
	V3 Last, Velocity;
	double Seed = 0, Clock = 0, Phase = 0, Low = 0, Wary = 0, Calm = 1, Fall = 0, Heat = 0, HurtWas = 0, LandZ = 0, LandPitch = 0, LandRoll = 0, Spin = 0, TickWas = 0, Tilt = 0;
	double Sag = 0, Crouch = 0, Nose = 0, Shift = 0, Aside = 0, Gaze = 0, Neck[3] = {}, Ear[2] = {}, Share = 0, Stroke = 0, StrokeUp = 0;
	bool bReady = false, bNoPlow = false, bNoFuel = false;

	static V3 Home(int i, const V3& At, const V3& Fwd, const V3& Right) { return At + Fwd * (i < 2 ? FootF : FootR) + Right * ((i % 2 ? 1 : -1) * (i < 2 ? Shoulder.Y : Hip.Y)); }

	/** One foot. It stays where it was set down in the world until its turn comes, then swings to where it will be needed. */
	template <class TGround> void Walk(int i, const Input& In, const V3& Fwd, const V3& Right, double W, bool bPlace, bool bMoving, double Lp, double Duty, double Rate, double Height, double Going, TGround&& Ground, double Dt)
	{
		Foot& F = Feet[i];
		const double Tight = i < 2 ? Low : 0;   // behind a lowered plow the front feet keep back, clear of its edge
		const V3 H = Home(i, In.At, Fwd, Right) - Fwd * (17 * Tight), R = H - In.At, V = Velocity + V3{ -R.Y, R.X, 0 } * W;
		auto Land = [&](V3 P)
		{
			P.Z = Ground(P.X, P.Y); F.At = P; F.bUp = F.bSettling = false; F.Lift = 0; F.Yaw = In.Yaw;
			F.Normal = Unit(V3{ (Ground(P.X - 6, P.Y) - Ground(P.X + 6, P.Y)) / 12, (Ground(P.X, P.Y - 6) - Ground(P.X, P.Y + 6)) / 12, 1 });
		};
		if (bPlace) { Land(H); return; }
		const V3 Off{ F.At.X - H.X, F.At.Y - H.Y, 0 };
		const double Far = Length(Off), Part01 = bMoving && Lp >= Duty ? (Lp - Duty) / (1 - Duty) : -1;
		if (!F.bUp)
		{
			const bool bTurnCome = Part01 >= 0 && Part01 < 0.5, bLost = Far > 78;
			const bool bScraping = i == 1 && In.Paw > 0.12 && In.Charge <= 0, bSettle = !bMoving && !bScraping && Far > 7 && Fall < 0.02 && !Feet[i ^ 1].bUp && !Feet[i ^ 2].bUp && !Feet[i ^ 3].bUp;
			if (bTurnCome || bLost || bSettle) { F.bUp = true; F.bSettling = !bTurnCome; F.Swing = 0; F.From = F.At; }
			else { F.At.Z = Ground(F.At.X, F.At.Y); return; }
		}
		const double Air = bMoving ? (1 - Duty) / Rate : 0.28, Quick = F.bSettling ? (Air < 0.28 ? Air : 0.28) : Air;
		F.Swing += Dt / Quick * (Part01 > F.Swing + 0.02 ? 1.35 : Part01 >= 0 && Part01 < F.Swing - 0.02 ? 0.8 : 1);
		const double Lead = bMoving ? 0.5 * Duty / Rate : 0, Far2 = Length(V) * Lead, Cap = Mix(50, 27, Tight), Keep = Far2 > Cap ? Cap / Far2 : 1;
		const V3 To = H + V * ((F.Swing < 1 ? 1 - F.Swing : 0) * Quick) + V * (Lead * Keep);
		if (F.Swing >= 1) { Land(To); return; }
		const double T = F.Swing, K = T * T * (3 - 2 * T), Low0 = Ground(F.From.X, F.From.Y), Low1 = Ground(To.X, To.Y);
		V3 P = Mix(F.From, To, K);
		const double Here = Ground(P.X, P.Y), Line = Mix(Low0, Low1, K);
		F.Lift = std::sin(Pi * std::pow(T, 0.85)) * (F.bSettling ? 7 : Height * Mix(0.6, 1, Going));
		P.Z = (Here > Line ? Here : Line) + F.Lift;
		F.At = P;
		F.Yaw = F.Yaw + Near(In.Yaw - F.Yaw) * (1 - std::exp(-16 * Dt));
	}

	/** A leaf spring that leans with the leg, and the two bones that reach its top. */
	void Limb(int i, const V3& Top, V3 Joint, const V3& BodySide, double Squeeze, double Tuck)
	{
		const bool bFront = i < 2;
		const double L0 = bFront ? UpperF : UpperR, L1 = bFront ? ShankF : ShankR, L2 = Spring * (1 - Clamp(Squeeze, -0.06, 0.25)), Most = (L0 + L1) * 0.995, Least = std::fabs(L0 - L1) + 9;
		V3 D = Top - Joint; double R = Length(D); Short[i] = 0;
		if (R > Most + L2 - 0.05) { Short[i] = R - (Most + L2 - 0.05); Joint = Top - D * ((Most + L2 - 0.05) / R); R = Most + L2 - 0.05; }
		const V3 U = Unit(D), S = Unit(BodySide - U * Dot(BodySide, U)), F = Cross(S, U);
		double Angle = (bFront ? 3.69 + 42 * Tuck : -24.45 - 30 * Tuck) * Deg;
		const double Fit = std::acos(Clamp((R * R + L2 * L2 - Most * Most) / (2 * R * L2), -1, 1)), Keep = std::acos(Clamp((R * R + L2 * L2 - Least * Least) / (2 * R * L2), -1, 1));
		const double Sign = Angle < 0 ? -1 : 1; double Size = std::fabs(Angle); if (Size > Fit) Size = Fit; if (Size < Keep) Size = Keep; Angle = Sign * Size;
		const V3 Hock = Joint + (U * std::cos(Angle) + F * std::sin(Angle)) * L2, E = Hock - Top;
		const double Dist = Length(E), Along = (L0 * L0 - L1 * L1 + Dist * Dist) / (2 * Dist), Out = std::sqrt(Clamp(L0 * L0 - Along * Along, 0, 1e9)) * (bFront ? -1 : 1);
		const V3 G = Unit(E), Knee = Top + G * Along + Cross(G, S) * Out;
		Frame* Out4 = &Part[Leg0 + i * 4];
		auto Bone = [&](const V3& From, const V3& To, double Stretch) { const V3 Z = Unit(From - To); return Frame{ Cross(S, Z), S, Z * Stretch, From }; };
		Out4[0] = Bone(Top, Knee, 1); Out4[1] = Bone(Knee, Hock, 1); Out4[2] = Bone(Hock, Joint, L2 / Spring); Out4[3].P = Joint;
	}

	/** Three scrapes of the right front hoof while Paw01 runs: reach out, drag back hard, recover. */
	static double Scrape(double Paw) { return Window(Paw, 0.12, 0.24, 0.86, 0.97); }
	static void PawStroke(double Paw, double& Back, double& Up)
	{
		Back = Up = 0;
		for (const double Start : { 0.2, 0.44, 0.68 })
		{
			const double U = (Paw - Start) / 0.22;
			if (U <= 0 || U >= 1) continue;
			Back = Smooth(0, 0.34, U) * 11 - Smooth(0.38, 0.62, U) * 43 + Smooth(0.68, 1, U) * 32;
			Up = Window(U, 0, 0.2, 0.28, 0.4) * 21 + Window(U, 0.62, 0.76, 0.84, 1) * 9;
		}
	}

	/** Height and pitch of a body lying on its right side, from the points that would touch the ground. */
	static void Lie(double Roll, bool bPlow, double& Z, double& Pitch)
	{
		const double C = std::cos(Roll), S = std::sin(Roll);
		auto Lowest = [&](std::initializer_list<V3> Points) { double L = 1e9; for (const V3& P : Points) { const double H = P.Z * C - std::fabs(P.Y * S); L = H < L ? H : L; } return -L; };
		const double Front = bPlow ? Lowest({ { 50, 50, -36 }, { 50, 50, 14 }, { 95, 2, -62 } }) : Lowest({ { 38, 32, -22 }, { 30, 18, -20 } });
		const double Back = Lowest({ { -42, 29, -38 }, { -58, 34, -20 }, { -60, 11, -58 } });
		const double XF = bPlow ? 50 : 38, XB = -50, Slope = (Front - Back) / (XF - XB);
		Pitch = std::atan(Slope); Z = Back - XB * Slope;
	}

	void Shed(const V3& Fwd, const V3& Right)
	{
		const Frame& P = Part[Plow]; const double Side = Hash(Clock) < 0.5 ? -1 : 1;
		Loose = {}; Loose.bOut = true; Loose.At = P.P; Loose.Speed = Velocity * 0.5 + Fwd * 130 + Right * (Side * 95) + V3{ 0, 0, 250 };
		Loose.Yaw = std::atan2(P.X.Y, P.X.X); Loose.Pitch = std::asin(Clamp(P.X.Z, -1, 1)); Loose.Roll = 0; Loose.PitchRate = 2.6; Loose.YawRate = Side * 1.5; Loose.RollRate = Side * 1.1;
		FlinchPitch.Speed += 1.9; FlinchRoll.Speed -= Side * 1.3; Dip.Speed += 95; Flap.Speed += 6;
	}
	/** The plow on its own: thrown, turned over on to its back and left in the grass. */
	template <class TGround> void Tumble(TGround&& Ground, double Dt)
	{
		if (!Loose.bOut) { Hide(); return; }
		Loose.Age += Dt;
		for (double Left = Dt; Left > 1e-6; Left -= 1.0 / 60)
		{
			const double H = Left < 1.0 / 60 ? Left : 1.0 / 60;
			Loose.Speed.Z -= 980 * H; Loose.At = Loose.At + Loose.Speed * H;
			Loose.Yaw += Loose.YawRate * H; Loose.Pitch += Loose.PitchRate * H; Loose.Roll += Loose.RollRate * H;
			const Frame Q = Turned(Loose.Yaw, Loose.Pitch, Loose.Roll); double Low1 = 1e9;
			for (const V3& C : { V3{ 58, 0, -49 }, V3{ 57, 0, 13 }, V3{ 30, 42, 2 }, V3{ 30, -42, 2 }, V3{ 8, 50, 30 }, V3{ 8, -50, 30 }, V3{ 6, 49, -22 }, V3{ 6, -49, -22 }, V3{ -3, 20, 0 }, V3{ -3, -20, 0 }, V3{ 48, 28, -44 }, V3{ 48, -28, -44 } }) { const double Z = Q.Turn(C).Z; Low1 = Z < Low1 ? Z : Low1; }
			const double Floor = Ground(Loose.At.X, Loose.At.Y) - Low1 - 1.5;
			if (Loose.At.Z < Floor)
			{
				Loose.At.Z = Floor; if (Loose.Speed.Z < 0) Loose.Speed.Z *= Loose.Speed.Z < -120 ? -0.28 : 0;
				const double K = std::exp(-9 * H); Loose.Speed.X *= K; Loose.Speed.Y *= K; Loose.YawRate *= K;
				// it settles on its arms and horns, share to the sky
				Loose.PitchRate = Mix(Loose.PitchRate, (78 * Deg - Loose.Pitch) * 7, 1 - K); Loose.RollRate = Mix(Loose.RollRate, -Loose.Roll * 7, 1 - K);
			}
		}
		Part[Plow] = Turned(Loose.Yaw, Loose.Pitch, Loose.Roll); Part[Plow].P = Loose.At - V3{ 0, 0, Smooth(LooseSeconds, LooseSeconds + SinkSeconds, Loose.Age) * 75 };
	}
	void Hide() { Part[Plow] = Joined(Part[Body], Pivot[Plow] - Pivot[Body], Frame{}); }
};
}
