"""Checks the Fanear without starting Unreal. Plain Python, a few seconds. Needs the MSVC the project builds with.

Compiles FanearMotion.h on its own with the warnings Unreal treats as errors, then runs the animal through its day:
  reach      legs arrive at their feet, rams stay in their barrels, pleats never stretch
  clearance  fans pass clear of legs, head, ground and each other, standing and through every strike
  gait       planted feet do not slide, enough of them are down, nothing jumps
  events     a pulse leaves only when it should, a fan comes off once, and never for someone who joins late
  volumes    how far the drawn animal strays from what Volumes() tells the server
  mesh       the exported mesh was modelled in the pose the component undoes
  --all      prints what passed as well
  --rest     writes assets/fanear/export/rest.json, which export_fanear.ts models on
  --poses    writes posed bones to assets/fanear/qa/poses.json for fanear_view.py
"""
import json, os, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); ART = os.path.join(ROOT, 'assets', 'fanear'); SRC = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx')
SRC = SRC if os.path.exists(os.path.join(SRC, 'FanearMotion.h')) else os.path.join(ART, 'cpp')
sys.path.insert(0, HERE); sys.dont_write_bytecode = True
import reach_layout as Reach

MAIN = r'''
#include "FanearMotion.h"
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <vector>
#include <functional>
#include <chrono>
#include <string>
using namespace Fanear;
static int Bad = 0;
static void Want(bool bOk, const char* What, double V, const char* Note = "") { printf("%s %-72s %9.3f  %s\n", bOk ? "ok  " : "FAIL", What, V, Note); if (!bOk) ++Bad; }
static void Put(const Frame& F) { printf("[%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.4f,%.4f,%.4f]", F.X.X, F.X.Y, F.X.Z, F.Y.X, F.Y.Y, F.Y.Z, F.Z.X, F.Z.Y, F.Z.Z, F.P.X, F.P.Y, F.P.Z); }
static double Hills(void*, double X, double Y, double) { return 9 * std::sin(X * .006) + 7 * std::sin(Y * .008 + 1); }
struct Beat { double At; FInput In; double Speed; double Yaw; };
/** Everything a fight does, one after another. Seconds are from the start of the act. */
struct Act
{
	const char* Name; double Length; std::function<void(double, FInput&, double&, double&)> Play; // time, what the game says, speed ahead, turn
};
static double Wind(double T, double Start) { return T >= Start && T < Start + 1.45 ? (T - Start) / 1.45 : 0; }
static double Dart(double T, double Start) { return T >= Start && T < Start + .55 ? (T - Start) / .55 : 0; }
static double Hit(double T, double Start) { return T >= Start ? std::max(0., 1 - (T - Start) / .5) : 0; }
static std::vector<Act> Acts()
{
	return {
		{ "survey", 40, [](double, FInput&, double&, double&) {} },
		{ "walk", 14, [](double T, FInput& I, double& V, double& Turn) { V = 95 * Ramp(.5, 1.2, T); Turn = 35 * std::sin(T * .7); } },
		{ "alert", 8, [](double T, FInput& I, double& V, double& Turn) { I.Alert = Ramp(1, 1.3, T); Turn = T > 2 && T < 4 ? 90 : 0; } },
		{ "pulse", 7, [](double T, FInput& I, double& V, double& Turn) { I.Alert = 1; I.Focus = Wind(T, 1); if (T >= 2.45 && T < 2.5) I.Focus = 1; } },
		{ "lunge", 5, [](double T, FInput& I, double& V, double& Turn) { I.Alert = 1; I.Lunge = Dart(T, 1); V = 520 * (I.Lunge > .15 && I.Lunge < .85); } },
		{ "run", 8, [](double T, FInput& I, double& V, double& Turn) { I.Alert = 1; V = 380 * Ramp(.4, 1, T); Turn = 50 * std::sin(T); } },
		{ "both", 7, [](double T, FInput& I, double& V, double& Turn) { I.Alert = 1; I.Focus = Wind(T, 1); if (T >= 2.45 && T < 2.5) I.Focus = 1; I.Lunge = Dart(T, 2.52); V = 520 * (I.Lunge > .15 && I.Lunge < .85); I.Hurt = Hit(T, 4); } },
		{ "left off", 20, [](double T, FInput& I, double& V, double& Turn) { I.Alert = 1; I.Broken = T > 1 ? 1 : 0; I.Hurt = Hit(T, 1); I.Focus = Wind(T, 6); I.Lunge = Dart(T, 9); V = 520 * (I.Lunge > .15 && I.Lunge < .85); } },
		{ "right off", 20, [](double T, FInput& I, double& V, double& Turn) { I.Alert = 1; I.Broken = T > 1 ? 2 : 0; I.Hurt = Hit(T, 1); I.Focus = Wind(T, 6); I.Lunge = Dart(T, 9); V = 80 * (T > 12); } },
		{ "both off", 20, [](double T, FInput& I, double& V, double& Turn) { I.Alert = 1; I.Broken = (T > 1 ? 1 : 0) | (T > 4 ? 2 : 0); I.Hurt = std::max(Hit(T, 1), Hit(T, 4)); I.Lunge = Dart(T, 9); V = 80 * (T > 12); } },
		{ "death", 6, [](double T, FInput& I, double& V, double& Turn) { I.Alert = 1; I.Hurt = Hit(T, 1); I.Down = Clamp((T - 1) / .9, 0, 1); } },
	};
}
struct Stage
{
	FMotion M; Frame Where; double Heading = 0, T = 0; FInput In; double Speed = 0, Turn = 0; FGround G = nullptr;
	void Step(const Act& A, double Dt, double T0)
	{
		In = FInput(); Speed = Turn = 0; In.Time = T0 + T; A.Play(T, In, Speed, Turn); In.Turn = Turn;
		Heading += Turn * Dt; Frame F = Yaw(Heading); F.P = Where.P + F.X * (Speed * Dt); if (G) F.P.Z = G(nullptr, F.P.X, F.P.Y, 0); Where = F;
		M.Update(Where, Dt, In, Speed, G); T += Dt;
	}
};
static double Segment(const V3& P, const V3& A, const V3& B) { const V3 D = B - A; const double K = Clamp((P - A).Dot(D) / D.Dot(D), 0, 1); return (P - (A + D * K)).Size(); }
/** Rim and middle of each pleat. */
template <class F> static void Skin(const Frame* Bones, int I, F&& See) { for (int J = 0; J < NumPanels; ++J) for (double R : { 40., 75., 106. }) for (double S : { -1., 0., 1. }) See(Bones[Fan + I * FanBones + FanPanel + J].Point({ R, S * R * std::tan(Panel * Rad / 2), 0 }), R); }

int main(int Argc, char** Args)
{
	const double T0 = 5000;
	if (Argc > 1 && !strcmp(Args[1], "rest")) { FRig R; R.Rest(); printf("["); for (int B = 0; B < NumBones; ++B) { if (B) printf(","); Put(R.Bones[B]); } printf("]"); return 0; }
	if (Argc > 1 && !strcmp(Args[1], "poses"))
	{
		struct Shot { const char* Name; const char* Act; double At; };
		const Shot Shots[] = { { "survey", "survey", 2.2 }, { "survey2", "survey", 7.4 }, { "stamp", "survey", 14.1 }, { "walk1", "walk", 4.1 }, { "walk2", "walk", 4.45 }, { "walk3", "walk", 4.8 }, { "step1", "walk", 6.00 }, { "step2", "walk", 6.12 }, { "step3", "walk", 6.24 }, { "step4", "walk", 6.36 }, { "step5", "walk", 6.48 }, { "step6", "walk", 6.60 }, { "alert", "alert", 6.5 }, { "swivel", "pulse", 1.38 }, { "flatten", "pulse", 1.95 }, { "focus", "pulse", 2.4 }, { "release", "pulse", 2.54 },
			{ "coil", "lunge", 1.1 }, { "lunge", "lunge", 1.32 }, { "run1", "run", 4.0 }, { "run2", "run", 4.16 }, { "hurt", "both", 4.12 }, { "shear", "left off", 1.3 }, { "oneright", "left off", 4.6 }, { "oneright2", "left off", 5.5 }, { "oneleft", "right off", 5.2 }, { "stubs", "both off", 7.5 }, { "stublunge", "both off", 9.3 }, { "falling", "death", 1.35 }, { "dead", "death", 5 } };
		printf("{"); bool bFirst = true;
		for (const Shot& S : Shots) for (const Act& A : Acts()) if (!strcmp(A.Name, S.Act))
		{
			Stage W; while (W.T < S.At) W.Step(A, 1 / 60., T0);
			printf("%s\"%s\":{\"stub\":[%d,%d],\"fan\":[%d,%d],\"charge\":%.3f,\"warning\":%.3f,\"eye\":%.3f,\"bones\":[", bFirst ? "" : ",", S.Name, W.M.bStub[0], W.M.bStub[1], W.M.bFanShown[0], W.M.bFanShown[1], W.M.Charge, W.M.Warning, W.M.Eye); bFirst = false;
			for (int B = 0; B < NumBones; ++B) { if (B) printf(","); Put(W.M.Rig.Bones[B]); } printf("],\"boxes\":["); const FVolumes V = Volumes(W.In); for (int I = 0; I < 2; ++I) { Frame F; F.X = V.Fans[I].X; F.Y = V.Fans[I].Y; F.Z = V.Fans[I].Z; F.P = V.Fans[I].Centre; if (I) printf(","); Put(F); printf(",[%.2f,%.2f,%.2f]", V.Fans[I].Half.X, V.Fans[I].Half.Y, V.Fans[I].Half.Z); } printf("]}");
		}
		printf("}"); return 0;
	}
	// ---- every act, on rolling ground, at 60 Hz
	for (const Act& A : Acts())
	{
		Stage W; W.G = Hills; Frame Was[NumBones]; V3 Feet[NumLegs]; double Gap = 0, Slack = 99, Hold = 99, Wide = 0, Leg = 99, Eye = 99, Turf = 99, Mate = 99, Jump = 0, Slip = 0, Stray = 0, Torso = 0, Tip = 0; int GapI = 0, SlackI = 0, HoldI = 0, JumpB = 0, Fewest = 3, Pulses = 0, LegI = 0; long Near = 0, Seen = 0; double LegT = 0, EyeT = 0, TurfT = 0, MateT = 0, JumpT = 0, StrayT = 0, GapT = 0, SlackT = 0; bool bPulse = false; int Frames = 0; double Downs = 0;
		while (W.T < A.Length)
		{
			W.Step(A, 1 / 60., T0); ++Frames; const Frame* B = W.M.Rig.Bones; const double T = W.T;
			for (int I = 0; I < NumLegs; ++I) { const Frame* F = B + Fanear::Leg + I * LegBones; const double D = (F[2].Point({ Tibia[I], 0, 0 }) - F[3].P).Size(); if (D > Gap) { Gap = D; GapI = I; GapT = T; } }
			for (int I = 0; I < NumLegs + NumFans; ++I) { const FRamSpec& R = I < NumLegs ? LegRam : FanRam; const double L = W.M.Rig.RamLength[I], X = L - std::max(R.Barrel, R.Rod), Y = R.Barrel + R.Rod - L; if (X < Slack) { Slack = X; SlackI = I; SlackT = T; } if (Y < Hold) { Hold = Y; HoldI = I; } }
			int Planted = 0;
			for (int I = 0; I < NumLegs; ++I) { const V3 P = W.Where.Point(B[Fanear::Leg + I * LegBones + 3].P); if (Frames > 1) { const double D = (P - Feet[I]).Size(); if (std::hypot(P.X - Feet[I].X, P.Y - Feet[I].Y) < .02) ++Planted; else if (D < .15) Slip = std::max(Slip, D); } Feet[I] = P; }
			if (Frames > 1) { Fewest = std::min(Fewest, Planted); Downs += Planted; }
			for (int I = 0; I < NumFans; ++I)
			{
				if (!W.In.Has(I)) continue;
				const V3 X = B[Fan + I * FanBones + FanPanel].X, Y = B[Fan + I * FanBones + FanPanel + NumPanels - 1].X; (void)X; (void)Y;
				for (int J = 0; J + 1 < NumPanels; ++J) { const Frame &P = B[Fan + I * FanBones + FanPanel + J], &Q = B[Fan + I * FanBones + FanPanel + J + 1]; const double S = std::tan(Panel * Rad / 2) * 100; Wide = std::max(Wide, (P.Point({ 100, S, 0 }) - Q.Point({ 100, -S, 0 })).Size()); }
				const FVolumes V = Volumes(W.In); const FBox& Box = V.Fans[I];
				Skin(B, I, [&](const V3& P, double)
				{
					for (int L = 0; L < NumLegs; ++L) { const Frame* F = B + Fanear::Leg + L * LegBones; const double D = std::min(Segment(P, F[1].P, F[2].P) - 7, Segment(P, F[2].P, F[3].P) - 5); if (D < Leg) { Leg = D; LegT = T; LegI = L + 10 * I; } }
					if (W.In.Down <= 0) { double D = (P - B[Head].Point({ 24, 0, 0 })).Size() - 20; if (D < Eye) { Eye = D; EyeT = T; } D = P.Z; if (D < Turf) { Turf = D; TurfT = T; } }
					if (W.In.Has(1 - I)) { const double D = (P - B[Body].P).Dot(B[Body].Y) * Side(I); if (D < Mate) { Mate = D; MateT = T; } }
					const V3 Q = P - Box.Centre; const double D = std::max({ std::fabs(Q.Dot(Box.X)) - Box.Half.X, std::fabs(Q.Dot(Box.Y)) - Box.Half.Y, std::fabs(Q.Dot(Box.Z)) - Box.Half.Z }); ++Seen; Near += D < 10; if (T > 1.35 && D > Stray) { Stray = D; StrayT = T; }
				});
			}
			Torso = std::max(Torso, (B[Body].P - Volumes(W.In).Torso.Centre).Size()); { const V3 P = W.Where.Point(B[Head].P); (void)P; Tip = std::max(Tip, std::fabs(std::asin(B[Body].Y.Z)) / Rad); }
			if (Frames > 1) for (int K = 0; K < NumBones; ++K) { if (K >= Fan && !W.In.Has((K - Fan) / FanBones)) continue; const bool bPleat = K >= Fan && (K - Fan) % FanBones >= FanPanel; const Frame Now = W.Where * B[K]; const double D = bPleat ? (Now.Point({ 60, 0, 0 }) - Was[K].Point({ 60, 0, 0 })).Size() : (Now.P - Was[K].P).Size(); if (D > Jump) { Jump = D; JumpB = K; JumpT = T; } }
			for (int K = 0; K < NumBones; ++K) Was[K] = W.Where * B[K];
			if (W.M.PulseAge >= 0 && !bPulse) ++Pulses; bPulse = W.M.PulseAge >= 0;
		}
		char N[200]; printf("---- %s\n", A.Name);
		snprintf(N, 200, "leg %d at %.2f s", GapI, GapT); Want(Gap < .6, "reach: shank to foot, cm apart at worst", Gap, N);
		snprintf(N, 200, "ram %d at %.2f s", SlackI, SlackT); Want(Slack > .05, "reach: rams do not bottom out, cm left", Slack, N); snprintf(N, 200, "ram %d, slack left %.1f", HoldI, Slack); Want(Hold > .3, "reach: rods stay in their barrels, cm left", Hold, N);
		Want(Wide < 2.4, "reach: pleats meet at every fold, cm apart at worst", Wide);
		if (Leg < 99) { snprintf(N, 200, "fan %d leg %d at %.2f s", LegI / 10, LegI % 10, LegT); Want(Leg > 0 || A.Name[0] == 'd', "clearance: fan to leg, cm", Leg, N); snprintf(N, 200, "at %.2f s", EyeT); Want(Eye > 1, "clearance: fan to head, cm", Eye, N); snprintf(N, 200, "at %.2f s", TurfT); Want(Turf > 3, "clearance: fan to ground, cm", Turf, N); if (Mate < 99) { snprintf(N, 200, "at %.2f s", MateT); Want(Mate > 0, "clearance: fan to the middle line, cm", Mate, N); } }
		Want(Slip < .1, "gait: planted feet do not slide, cm in a frame", Slip); printf("     feet down: fewest %d, on average %.2f. Body rolls %.1f degrees at most\n", Fewest, Downs / Frames, Tip);
		snprintf(N, 200, "bone %d at %.2f s", JumpB, JumpT); Want(Jump < (A.Name[0] == 'b' || A.Name[0] == 'p' || A.Name[0] == 'l' || A.Name[0] == 'r' ? 36 : 20), "gait: nothing jumps, cm in a frame", Jump, N);
		snprintf(N, 200, "at %.2f s", StrayT); printf("     volumes: fan up to %.1f cm outside its box %s, within 10 cm %.0f%% of the time. Torso up to %.1f cm away\n", Stray, N, 100. * Near / std::max(Seen, 1L), Torso);
		const int Due = !strcmp(A.Name, "pulse") || !strcmp(A.Name, "both"); Want(Pulses == Due, "events: pulses", Pulses);
	}
	{ // ---- late joins
		printf("---- joining late\n"); for (int Mask = 0; Mask < 4; ++Mask) for (int D = 0; D < 2; ++D) { Stage W; const Act A = { "", 1, [=](double, FInput& I, double&, double&) { I.Alert = 1; I.Broken = Mask; I.Down = D; I.Hurt = D; I.Focus = .95; } }; bool bQuiet = true; double Move = 0; V3 P; for (int F = 0; F < 60; ++F) { W.Step(A, 1 / 60., T0); bQuiet &= !W.M.bSparks && W.M.PulseAge < 0 && W.M.bFanShown[0] == !(Mask & 1) && W.M.bFanShown[1] == !(Mask & 2); const V3 Q = W.M.Rig.Bones[Body].P; if (F) Move = std::max(Move, (Q - P).Size()); P = Q; } char N[60]; snprintf(N, 60, "mask %d, %s", Mask, D ? "dead" : "alive"); Want(bQuiet && Move < 1, "events: nothing happens, fans shown match", Move, N); }
	}
	{ // ---- breaking and mending
		Stage W; int Bursts = 0; bool bWas = false; const Act A = { "", 30, [](double T, FInput& I, double&, double&) { I.Alert = 1; I.Broken = T > 1 && T < 22 ? 1 : 0; } }; double Lowest = 99, Gone = 0; while (W.T < 24) { W.Step(A, 1 / 60., T0); if (W.M.bSparks && !bWas) ++Bursts; bWas = W.M.bSparks; if (W.In.Broken && W.M.bFanShown[0]) { Gone = W.T; if (W.T > 3 && W.T < 14) Skin(W.M.Rig.Bones, 0, [&](const V3& P, double) { Lowest = std::min(Lowest, P.Z); }); } }
		Want(Bursts == 1, "events: one burst of sparks for one break", Bursts); Want(Gone > 15 && Gone < 18, "events: the fan is gone by", Gone); Want(Lowest > -3 && Lowest < 8, "events: it lies on the ground, lowest point", Lowest); Want(W.M.bFanShown[0] && !W.M.bStub[0], "events: a fresh animal has both fans", 1);
	}
	{ // ---- frame rates
		double Worst = 0, At = 0; for (const Act& A : Acts()) { Stage W[3]; const int Hz[3] = { 120, 60, 30 }; for (int F = 0; F < int(A.Length * 30); ++F) { for (int K = 0; K < 3; ++K) for (int N = 0; N < Hz[K] / 30; ++N) W[K].Step(A, 1. / Hz[K], T0); for (int K = 1; K < 3; ++K) { const double D = (W[K].M.Rig.Bones[Body].P - W[0].M.Rig.Bones[Body].P).Size(); if (D > Worst) { Worst = D; At = W[0].T; } } } } char N[60]; snprintf(N, 60, "at %.2f s", At); Want(Worst < 14, "30, 60 and 120 Hz draw the same body, cm apart at worst", Worst, N);
	}
	{ // ---- shots at the fan itself, against a brute search along the path
		int Wrong = 0, Hits = 0, InBox = 0; const int Shots = 4000; for (int N = 0; N < Shots; ++N)
		{
			FInput I; I.Time = T0 + N * .11; I.Alert = N % 2; I.Focus = N % 5 ? 0 : Hash(N, 1); const int Which = N & 1; const FVolumes V = Volumes(I); const V3 Aim = V.Fans[Which].Centre + V3{ Hash(N, 2) - .5, Hash(N, 3) - .5, Hash(N, 4) - .5 } * 180, Way = V3{ Hash(N, 5) - .5, Hash(N, 6) - .5, Hash(N, 7) - .5 }.Unit(), A = Aim - Way * 400, B = Aim + Way * 400; double At = 0; const bool bHit = TouchesFan(I, Which, A, B, 3, At);
			const FShape S = Shape(I); Frame P[NumPanels]; Pleats(S.Fans[Which], Which, nullptr, HubFrame(MastFrame(BodyFrame(S), S.Fans[Which], Which), S.Fans[Which], Which), P); double Near = 99; bool bBox = false;
			for (int K = 0; K <= 1600; ++K) { const V3 Q = A + (B - A) * (K / 1600.); for (const Frame& F : P) { const V3 L = F.Inverse().Point(Q); const double R = Clamp(L.X, Inner, Outer), Y = Clamp(L.Y, -R * std::tan(Panel * Rad / 2), R * std::tan(Panel * Rad / 2)); Near = std::min(Near, (L - V3{ R, Y, 0 }).Size()); } const V3 C = Q - V.Fans[Which].Centre; bBox |= std::fabs(C.Dot(V.Fans[Which].X)) < V.Fans[Which].Half.X && std::fabs(C.Dot(V.Fans[Which].Y)) < V.Fans[Which].Half.Y && std::fabs(C.Dot(V.Fans[Which].Z)) < V.Fans[Which].Half.Z; }
			Hits += bHit; InBox += bBox; Wrong += (bHit && Near > 5.5) || (!bHit && Near < 2.5);
		}
		char N[90]; snprintf(N, 90, "%d shots: %d through the box, %d touched the fan", Shots, InBox, Hits); Want(Wrong == 0, "volumes: TouchesFan is wrong, times", Wrong, N);
	}
	{ // ---- volumes, standing, for the document
		for (const char* S : { "survey", "alert", "focus", "flat" }) { double Lo[3] = { 1e9, 1e9, 1e9 }, Hi[3] = { -1e9, -1e9, -1e9 }, H[3] = {}; for (int K = 0; K < 400; ++K) { FInput I; I.Time = T0 + K * .37; I.Alert = S[0] != 's'; I.Focus = S[0] == 'f' ? (S[1] == 'o' ? .95 : .6) : 0; const FVolumes V = Volumes(I); const FBox& B = V.Fans[1]; const double C[3] = { B.Centre.X, B.Centre.Y, B.Centre.Z }; const double Q[3] = { B.Half.X, B.Half.Y, B.Half.Z }; for (int G = 0; G < 3; ++G) { Lo[G] = std::min(Lo[G], C[G]); Hi[G] = std::max(Hi[G], C[G]); H[G] = std::max(H[G], Q[G]); } } printf("     volume of the right fan, %-6s centre %.0f..%.0f, %.0f..%.0f, %.0f..%.0f, half up to %.0f %.0f %.0f\n", S, Lo[0], Hi[0], Lo[1], Hi[1], Lo[2], Hi[2], H[0], H[1], H[2]); }
	}
	{ // ---- what it costs, the median of many frames
		std::vector<double> A, B; Stage W; const Act X = Acts()[5]; double Keep = 0; for (int F = 0; F < 4000; ++F) { auto T = std::chrono::steady_clock::now(); W.Step(X, 1 / 60., T0); A.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - T).count()); T = std::chrono::steady_clock::now(); Keep += Volumes(W.In).Eye.X; B.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - T).count()); } std::sort(A.begin(), A.end()); std::sort(B.begin(), B.end()); printf("     cost: %.1f microseconds to move and pose, %.1f for Volumes%s\n", A[2000], B[2000], Keep == 1 ? " " : "");
	}
	printf("%d problems\n", Bad); return Bad ? 1 : 0;
}
'''

def main():
    bad = 0; work = tempfile.mkdtemp(prefix='fanear_'); cl, env = Reach.msvc(); src, exe = os.path.join(work, 'motion.cpp'), os.path.join(work, 'motion.exe'); open(src, 'w', encoding='utf-8').write(MAIN)
    r = subprocess.run([cl, '/nologo', '/O2', '/EHsc', '/std:c++20', '/W4', '/we4456', '/we4457', '/we4458', '/we4459', '/we4701', '/wd4100', '/D_CRT_SECURE_NO_WARNINGS', '/I' + SRC, '/Fe' + exe, '/Fo' + work + '\\', src], env=env, capture_output=True, text=True, cwd=work)
    if r.returncode: sys.exit(r.stdout + r.stderr)
    for l in r.stdout.splitlines():
        if 'warning' in l: print(l)
    rest = subprocess.run([exe, 'rest'], capture_output=True, text=True).stdout; path = os.path.join(ART, 'export', 'rest.json')
    if '--rest' in sys.argv: open(path, 'w').write(rest); print('wrote', path)
    made = os.path.join(ART, 'export', 'fanear.json')
    if os.path.exists(made):
        want = json.load(open(made))['rest']; mine = json.loads(rest); off = max(abs(a - b) for x, y in zip(mine, want) for a, b in zip(x, y)); ok = len(mine) == len(want) and off < 1e-3; bad += not ok
        print('ok  ' if ok else 'FAIL', 'mesh: modelled in the pose the component undoes, %d bones, worst difference %.5f' % (len(want), off))
    if '--poses' in sys.argv: os.makedirs(os.path.join(ART, 'qa'), exist_ok=True); open(os.path.join(ART, 'qa', 'poses.json'), 'w').write(subprocess.run([exe, 'poses'], capture_output=True, text=True).stdout)
    r = subprocess.run([exe], capture_output=True, text=True); print('\n'.join(l for l in r.stdout.splitlines() if '--all' in sys.argv or not l.startswith('ok'))); bad += r.returncode != 0
    print('ALL GOOD' if not bad else 'FAILED'); return bad

if __name__ == '__main__': sys.exit(1 if main() else 0)
