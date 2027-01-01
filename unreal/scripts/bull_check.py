"""Checks the Bellow-Bull without starting Unreal. Plain Python, a few seconds. Needs the MSVC the project builds with.

Compiles BullPose.h on its own with the warnings Unreal treats as errors, then runs the animal through a fight:
  reach      limbs arrive at their hooves, rams and feed pipes stay in their barrels
  ground     belly, knees, jaw, ring and horns stay out of the road, and it really rests on it when it is down
  gait       planted hooves do not slide, enough of them are down, nothing jumps
  strikes    the smash lands when the game says so, the nozzle points where the sweep says and never at the safe side
  shapes     a server at 30 Hz and a viewer at 60 Hz agree on where valves and body are
  events     one landing, one burst for each valve, and nothing at all for someone who joins late
  mesh       the exported mesh was modelled in the pose the component undoes
  --shader   also compiles the material text in bull_import.py with the Windows SDK's shader compiler
  --cpp      also parses BullVisualComponent.cpp against the engine headers, writing nothing
  --all      prints what passed as well
  --rest     writes assets/bull/export/rest.json, which export_bull.ts models on
  --poses    writes posed bones to assets/bull/qa/poses.json for bull_view.py
"""
import glob, json, os, re, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); ART = os.path.join(ROOT, 'assets', 'bull')
SRC = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx')
sys.path.insert(0, HERE); sys.dont_write_bytecode = True
import reach_layout as Reach

MAIN = r'''
#include "BullPose.h"
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <vector>
#include <functional>
#include <chrono>
using namespace Bull;
static int Bad = 0;
static void Want(bool bOk, const char* What, double V, const char* Note = "") { printf("%s %-74s %9.3f  %s\n", bOk ? "ok  " : "FAIL", What, V, Note); if (!bOk) ++Bad; }
static void Put(const Frame& F) { printf("[%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.4f,%.4f,%.4f]", F.X.X, F.X.Y, F.X.Z, F.Y.X, F.Y.Y, F.Y.Z, F.Z.X, F.Z.Y, F.Z.Z, F.P.X, F.P.Y, F.P.Z); }
struct Act { const char* Name; double Length; std::function<void(double, FInput&)> Play; };
static double Run(double T, double Start, double Lasts) { return T >= Start && T < Start + Lasts ? (T - Start) / Lasts : 0; }
static double Hit(double T, double Start) { return T >= Start ? std::max(0., 1 - (T - Start) / .5) : 0; }
static void Sweep(double T, FInput& I, double At) { I.Charge = Run(T, At, 1.6); I.Vent = Run(T, At + 1.6, 2.4); }
static std::vector<Act> Acts()
{
	return {
		{ "work", 30, [](double, FInput&) {} },
		{ "walk", 16, [](double T, FInput& I) { I.Speed = 130 * Ramp(.5, 1.8, T); I.Turn = 20 * std::sin(T * .6); } },
		{ "alert", 9, [](double T, FInput& I) { I.Alert = Ramp(1, 1.4, T); I.Turn = T > 3 && T < 6 ? 55 : 0; } },
		{ "sweep", 8, [](double T, FInput& I) { I.Alert = 1; Sweep(T, I, 1); } },
		{ "ram", 7, [](double T, FInput& I) { I.Alert = 1; I.Brace = Run(T, 1, 1.2); I.Rush = Run(T, 2.2, 1.5); I.Speed = 900 * Ramp(.0, .16, I.Rush) * (1 - Ramp(.84, 1, I.Rush)); } },
		{ "smash", 6, [](double T, FInput& I) { I.Alert = 1; I.Heave = Run(T, 1, 1.1); I.Smash = Run(T, 2.1, .9); } },
		{ "chase", 9, [](double T, FInput& I) { I.Alert = 1; I.Speed = 320 * Ramp(.4, 1.6, T); I.Turn = 28 * std::sin(T); } },
		{ "left off", 14, [](double T, FInput& I) { I.Alert = 1; I.Broken = T > 1 ? 1 : 0; I.Hurt = Hit(T, 1); Sweep(T, I, 6); } },
		{ "right off", 14, [](double T, FInput& I) { I.Alert = 1; I.Broken = T > 1 ? 2 : 0; I.Hurt = Hit(T, 1); Sweep(T, I, 6); I.bCold = true; } },
		{ "both off", 15, [](double T, FInput& I) { I.Alert = 1; I.Broken = (T > 1 ? 1 : 0) | (T > 3 ? 2 : 0); I.Hurt = std::max(Hit(T, 1), Hit(T, 3)); Sweep(T, I, 5); I.Brace = Run(T, 10, 1.2); I.Rush = Run(T, 11.2, 1.5); I.Speed = 900 * Ramp(0, .16, I.Rush) * (1 - Ramp(.84, 1, I.Rush)); } },
		{ "stagger", 7, [](double T, FInput& I) { I.Alert = 1; I.Hurt = Hit(T, 1); I.Stagger = Ramp(1, 1.5, T) * (1 - Ramp(4.2, 5, T)); } },
		{ "death", 9, [](double T, FInput& I) { I.Alert = 1; I.Hurt = Hit(T, 1); I.Down = Clamp((T - 1) / 2.6, 0, 1); } },
		{ "death in stagger", 9, [](double T, FInput& I) { I.Alert = 1; I.Broken = 1; I.Stagger = T > .5 ? 1 : 0; I.Down = Clamp((T - 2) / 2.6, 0, 1); } },
	};
}
static double Hill(double X, double Y) { return 10 * std::sin(X * .004) + 8 * std::sin(Y * .005 + 1); }
struct Stage
{
	FMotion M; Frame Where; double Heading = 0, T = 0; FInput In; bool bHills = false;
	static double Ground(void* Me, double X, double Y) { const Stage* S = static_cast<const Stage*>(Me); const V3 P = S->Where.Point({ X, Y, 0 }); return S->bHills ? Hill(P.X, P.Y) - S->Where.P.Z : 0; }
	void Move(const Act& A, double Dt) { In = FInput(); In.Time = 5000 + T; A.Play(T, In); Heading += In.Turn * Dt; Frame F = Yaw(Heading); F.P = Where.P + F.X * (In.Speed * Dt); F.P.Z = bHills ? Hill(F.P.X, F.P.Y) : 0; Where = F; T += Dt; }
	void Step(const Act& A, double Dt) { Move(A, Dt); M.Update(Where, Dt, In, &Stage::Ground, this); }
};
static double Bearing(const V3& X) { return std::atan2(X.Y, X.X) / Rad; }

int main(int Argc, char** Args)
{
	if (Argc > 1 && !strcmp(Args[1], "rest")) { FRig R; R.Rest(); printf("["); for (int B = 0; B < NumBones; ++B) { if (B) printf(","); Put(R.Bones[B]); } printf("]"); return 0; }
	if (Argc > 1 && !strcmp(Args[1], "poses"))
	{
		struct Shot { const char* Name; const char* Act; double At; };
		const Shot Shots[] = { { "work", "work", 3.1 }, { "work2", "work", 9.3 }, { "walk1", "walk", 6.0 }, { "walk2", "walk", 6.3 }, { "walk3", "walk", 6.6 }, { "walk4", "walk", 6.9 }, { "alert", "alert", 2.9 }, { "turn", "alert", 5.0 }, { "draw", "sweep", 1.8 }, { "full", "sweep", 2.55 }, { "vent1", "sweep", 3.0 }, { "vent2", "sweep", 3.75 }, { "vent3", "sweep", 4.6 },
			{ "paw1", "ram", 1.42 }, { "paw2", "ram", 1.56 }, { "coil", "ram", 2.15 }, { "ram1", "ram", 2.75 }, { "ram2", "ram", 2.87 }, { "ram3", "ram", 2.99 }, { "ram4", "ram", 3.11 }, { "toss", "ram", 3.6 }, { "heave", "smash", 1.55 }, { "hang", "smash", 2.06 }, { "fall", "smash", 2.24 }, { "land", "smash", 2.40 }, { "after", "smash", 2.75 }, { "run1", "chase", 5.0 }, { "run2", "chase", 5.25 },
			{ "tear", "left off", 1.25 }, { "oneright", "left off", 4.5 }, { "halfsweep", "left off", 8.9 }, { "cold", "right off", 8.9 }, { "slack", "both off", 6.3 }, { "slackram", "both off", 11.9 }, { "buckle", "stagger", 1.5 }, { "knees", "stagger", 3.0 }, { "die1", "death", 1.9 }, { "die2", "death", 2.6 }, { "die3", "death", 3.1 }, { "dead", "death", 8 } };
		printf("{"); bool bFirst = true;
		for (const Shot& S : Shots) for (const Act& A : Acts()) if (!strcmp(A.Name, S.Act))
		{
			Stage W; while (W.T < S.At) W.Step(A, 1 / 60.); const FMotion& M = W.M; const Frame Home = W.Where.Inverse();
			printf("%s\"%s\":{\"stub\":[%d,%d],\"valve\":[%d,%d],\"heat\":%.3f,\"warning\":%.3f,\"eye\":%.3f,\"embers\":%.3f,\"lamp\":[%.3f,%.3f],\"bones\":[", bFirst ? "" : ",", S.Name, M.bStub[0], M.bStub[1], M.bValveShown[0], M.bValveShown[1], M.Heat, M.Warning, M.Eye, M.Embers, M.Lamp[0], M.Lamp[1]); bFirst = false;
			for (int B = 0; B < NumBones; ++B) { if (B) printf(","); Put(M.Rig.Bones[B]); } printf("],\"shapes\":["); const FVolumes V = M.Poser.Volumes(); bool bAny = false;
			for (int I = 0; I < NumShapes; ++I) { if (I >= FirstValveShape && !V.Valve[I - FirstValveShape].bOn) continue; printf("%s[%d,[%.1f,%.1f,%.1f],", bAny ? "," : "", int(Specs[I].Form), Specs[I].Half.X, Specs[I].Half.Y, Specs[I].Half.Z); Put(V.At[I]); printf("]"); bAny = true; }
			printf("],\"puffs\":["); bAny = false; for (const auto& P : M.Puffs) if (P.Life > 0) { const V3 Q = Home.Point(P.P); const FMotion::FLook L = FMotion::LookOf(P); printf("%s[%.1f,%.1f,%.1f,%.1f,%.3f,%.3f,%d,%.3f,%d]", bAny ? "," : "", Q.X, Q.Y, Q.Z, L.Size, L.Alpha, P.Heat, P.Kind, P.Seed, M.bCold); bAny = true; }
			printf("],\"sparks\":["); bAny = false; for (const auto& P : M.Sparks) if (P.Life > 0) { const V3 Q = Home.Point(P.P); printf("%s[%.1f,%.1f,%.1f]", bAny ? "," : "", Q.X, Q.Y, Q.Z); bAny = true; } printf("]}");
		}
		printf("}"); return 0;
	}
	if (Argc > 1 && !strcmp(Args[1], "anchors"))
	{
		for (int Q = 0; Q < 2; ++Q)
		{
			std::vector<Frame> Rel; for (const Act& A : Acts()) { Stage W; W.bHills = true; while (W.T < A.Length) { W.Step(A, 1 / 30.); const Frame* B = W.M.Rig.Bones; const Frame T = B[Q ? Rump : Body] * Move((Q ? Waist : Middle) * -1); Rel.push_back(T.Inverse() * B[Leg + (Q * 2) * LegBones + 1]); } }
			struct Found { double Score, Lo, Hi; V3 F, T; }; std::vector<Found> Best;
			for (double X = Q ? -180 : 40; X <= (Q ? -96 : 112); X += 10) for (double Y : { 60. }) for (double Z = 110; Z <= 212; Z += 6) for (double U = 24; U <= 52; U += 7) for (double N = -16; N <= 16; N += 8)
			{
				const V3 F{ X, -Y, Z }, T{ U, 0, N }; double Lo = 1e9, Hi = 0; for (const Frame& R : Rel) { const double L = (R.Point(T) - F).Size(); Lo = std::min(Lo, L); Hi = std::max(Hi, L); } Best.push_back({ -std::hypot(X - Hips[Q].X, Z - Hips[Q].Z) - .15 * U, Lo, Hi, F, T });
			}
			std::sort(Best.begin(), Best.end(), [](const Found& A, const Found& B) { return A.Score < B.Score; }); int Shown = 0; for (const Found& B : Best) if (B.Hi < 1.9 * B.Lo - 2 && Shown++ < 400) printf("%d from %.0f %.0f %.0f to %.0f %.0f: %.1f..%.1f\n", Q, B.F.X, B.F.Y, B.F.Z, B.T.X, B.T.Z, B.Lo, B.Hi);
			if (!Shown) for (int I = 0; I < 6; ++I) { const Found& B = Best[I]; printf("none; %d from %.0f %.0f %.0f to %.0f %.0f: %.1f..%.1f\n", Q, B.F.X, B.F.Y, B.F.Z, B.T.X, B.T.Z, B.Lo, B.Hi); }
		}
		return 0;
	}
	char N[200];
	for (const Act& A : Acts())
	{
		Stage W; W.bHills = true; FPoser Server; Stage Far; Far.bHills = true; double FarT = 0;
		Frame Was[NumBones]; V3 Feet[NumLegs]; double Gap = 0, GapT = 0, Slip = 0, Jump = 0, JumpT = 0, Low = 99, LowT = 0, Ring01 = 99, Valve = 0, ValveT = 0, Trunk = 0, TrunkT = 0, Widest = 0, Tallest = 0, Long = 0; int JumpB = 0, LowI = 0, Fewest = 4, GapI = 0, Bursts = 0, Frames = 0; bool bSparks = false; int Creep[NumLegs] = {}, Thin = 0; double Least[NumRams], Most[NumRams], Aim = 0, AimT = 0, Edge = 0, Land = 99; std::fill(Least, Least + NumRams, 999.); std::fill(Most, Most + NumRams, 0.);
		while (W.T < A.Length)
		{
			W.Step(A, 1 / 60.); ++Frames; const Frame* B = W.M.Rig.Bones; const double T = W.T; const bool bDown = W.In.Down > 0 || W.In.Stagger > 0;
			while (FarT < T - 1e-6) { Far.Move(A, 1 / 30.); FarT += 1 / 30.; Server.Update(Far.In, 1 / 30., &Stage::Ground, &Far); }
			for (int I = 0; I < NumLegs; ++I) { const Frame* F = B + Leg + I * LegBones; const double D = std::max((F[2].Point({ Lower[I / 2], 0, 0 }) - F[3].P).Size(), (F[1].Point({ Upper[I / 2], 0, 0 }) - F[2].P).Size()); if (D > Gap) { Gap = D; GapI = I; GapT = T; } }
			for (int I = 0; I < NumRams; ++I) { Least[I] = std::min(Least[I], W.M.Rig.RamLength[I]); Most[I] = std::max(Most[I], W.M.Rig.RamLength[I]); }
			const auto Over = [&](int Id, const V3& P) { const double Z = P.Z - Stage::Ground(&W, P.X, P.Y); if (Z < Low) { Low = Z; LowI = Id; LowT = T; } };
			for (int S = 0; S < 2; ++S) { Over(1, B[Body].Point(V3{ 70, S ? 26. : -26, 93 } - Middle)); Over(2, B[Body].Point(V3{ -50, S ? 26. : -26, 93 } - Middle)); Over(3, B[Rump].Point(V3{ -140, S ? 20. : -20, 110 } - Waist)); Over(4, B[Head].Point({ 81, S ? 91. : -91, 63 })); Over(5, B[Jaw].Point({ 62, S ? 14. : -14, -12 })); Over(6, B[Head].Point({ 74, S ? 16. : -16, -14 })); }
			for (int I = 0; I < NumLegs; ++I) { const Frame& K = B[Leg + I * LegBones + 2]; Over(10 + I, K.P + V3{ 0, 0, -17 }); }
			Ring01 = std::min(Ring01, (B[Ring].P + V3{ 0, 0, -16 }).Z - Stage::Ground(&W, B[Ring].P.X, B[Ring].P.Y));
			int Planted = 0; for (int I = 0; I < NumLegs; ++I) { const V3 P = W.Where.Point(B[Leg + I * LegBones + 3].P); if (Frames > 1) { const double D = std::hypot(P.X - Feet[I].X, P.Y - Feet[I].Y); if (D < .05) { ++Planted; Creep[I] = 0; } else if (D < .4 && std::fabs(P.Z - Ankle - (W.bHills ? Hill(P.X, P.Y) : 0)) < .6 && !bDown && W.In.Brace <= 0) { if (++Creep[I] > 3) Slip = std::max(Slip, D); } else Creep[I] = 0; } Feet[I] = P; } if (Frames > 1 && !bDown && W.In.Heave <= 0 && W.In.Smash <= 0) { Fewest = std::min(Fewest, Planted); Thin += Planted < 2; }
			if (Frames > 1) for (int K = 0; K < NumBones; ++K) { const int S = K >= Flank ? (K - Flank) / FlankBones : 0, P = K >= Flank ? (K - Flank) % FlankBones : -1; if (P == FlankValve && !W.In.Has(S)) continue; const double D = ((W.Where * B[K]).P - Was[K].P).Size() - W.In.Speed / 60; if (D > Jump) { Jump = D; JumpB = K; JumpT = T; } } for (int K = 0; K < NumBones; ++K) Was[K] = W.Where * B[K];
			const FVolumes V = Server.Volumes(), Mine = W.M.Poser.Volumes(); for (int S = 0; S < 2; ++S) { const double D = (V.Valve[S].Centre - W.M.Rig.Bones[Flank + S * FlankBones + FlankStub].Point({ 11, 0, 0 })).Size(); if (D > Valve && T > .1) { Valve = D; ValveT = T; } Widest = std::max(Widest, std::fabs(V.Valve[S].Centre.Y)); } { const double D = (V.Centre - B[Body].Point(V3{ 26, 0, 172 } - Middle)).Size(); if (D > Trunk && T > .1) { Trunk = D; TrunkT = T; } }
			if (IsVenting(W.In) && W.In.Vent > .12 && W.In.Vent < .93) { const double D = std::fabs(Bearing(Mine.NozzleAt.X) - SweepYaw(W.In.Vent, W.In.Broken)); if (D > Aim) { Aim = D; AimT = T; } const FArc R = SweepArc(W.In.Broken); Edge = std::max(Edge, std::max(R.From - Bearing(Mine.NozzleAt.X), Bearing(Mine.NozzleAt.X) - R.To)); }
			if (W.In.Smash >= SmashLands && Land > 98) { Land = 0; for (int I = 0; I < 2; ++I) { const V3 P = B[Leg + I * LegBones + 3].P; Land = std::max(Land, std::fabs(P.Z - Ankle - Stage::Ground(&W, P.X, P.Y))); } }
			if (W.M.bSparks && !bSparks) ++Bursts; bSparks = W.M.bSparks; Tallest = std::max(Tallest, B[Cap].P.Z); Long = std::max(Long, B[Head].Point({ 80, 0, 0 }).X);
		}
		printf("---- %s\n", A.Name);
		snprintf(N, 200, "leg %d at %.2f s", GapI, GapT); Want(Gap < .6, "reach: limb to hoof, cm apart at worst", Gap, N);
		for (int I = 0; I < NumRams; ++I) { const int K = I < 8 ? I % 2 : I < 10 ? 2 : 3, Q = I < 4 ? 0 : 1; const FRamSpec& R = K == 0 ? HipRam[Q] : K == 1 ? KneeRam[Q] : K == 2 ? NeckRamAt : FeedPipe; snprintf(N, 200, "ram %d, %.1f to %.1f, barrel %.0f rod %.0f", I, Least[I], Most[I], R.Barrel, R.Rod); if (Least[I] < std::max(R.Barrel, R.Rod) || Most[I] > R.Barrel + R.Rod - 1) Want(false, "reach: ram leaves its barrel or bottoms out", Least[I], N); }
		const bool bFloor = strstr(A.Name, "death") || strstr(A.Name, "stagger"); snprintf(N, 200, "point %d at %.2f s", LowI, LowT); Want(Low > (bFloor ? -7 : 8), "ground: lowest solid part, cm above it", Low, N); Want(Ring01 > -4, "ground: nose ring, cm above it", Ring01);
		Want(Slip < .15, "gait: planted hooves do not slide, cm in a frame", Slip); printf("     hooves down: fewest %d, under two for %d%% of the time. Valves out to %.0f cm, stacks up to %.0f cm, snout to %.0f cm\n", Fewest, Thin * 100 / Frames, Widest, Tallest, Long);
		snprintf(N, 200, "bone %d at %.2f s", JumpB, JumpT); Want(Jump < (A.Name[0] == 's' || A.Name[0] == 'r' || A.Name[0] == 'b' ? 42 : A.Name[0] == 'c' ? 30 : 24), "gait: nothing jumps, cm in a frame beyond its own travel", Jump, N);
		snprintf(N, 200, "at %.2f s", ValveT); Want(Valve < 14, "shapes: server's valve to the drawn one, cm at worst", Valve, N); snprintf(N, 200, "at %.2f s", TrunkT); Want(Trunk < 14, "shapes: server's chest to the drawn one, cm at worst", Trunk, N);
		if (AimT > 0) { snprintf(N, 200, "at %.2f s", AimT); Want(Aim < 6, "strikes: nozzle off the sweep's bearing, degrees", Aim, N); Want(Edge < 4, "strikes: nozzle beyond the arc, degrees", Edge); }
		if (!strcmp(A.Name, "smash")) { Want(W.M.Landings == 1, "strikes: landings", W.M.Landings); Want(Land < 5, "strikes: hooves off the ground when it lands, cm", Land); }
		const int Due = !strcmp(A.Name, "both off") ? 2 : strstr(A.Name, "off") ? 1 : !strcmp(A.Name, "smash") ? 1 : 0; Want(Bursts == Due, "events: bursts of sparks", Bursts);
	}
	printf("---- joining late\n"); for (int Mask = 0; Mask < 4; ++Mask) for (int D = 0; D < 2; ++D) { Stage W; const Act A = { "", 1, [=](double, FInput& I) { I.Alert = 1; I.Broken = Mask; I.Down = D; I.Hurt = D; } }; bool bQuiet = true; double Go = 0; V3 P; for (int F = 0; F < 60; ++F) { W.Step(A, 1 / 60.); bQuiet &= !W.M.bSparks && W.M.Landings == 0 && W.M.bValveShown[0] == !(Mask & 1) && W.M.bValveShown[1] == !(Mask & 2); const V3 Q = W.M.Rig.Bones[Body].P; if (F) Go = std::max(Go, (Q - P).Size()); P = Q; } snprintf(N, 200, "mask %d, %s", Mask, D ? "dead" : "alive"); Want(bQuiet && Go < 1, "events: nothing happens, valves shown match", Go, N); }
	{ Stage W; const Act A = { "", 40, [](double T, FInput& I) { I.Alert = 1; I.Broken = T > 1 && T < 24 ? 1 : 0; } }; double Gone = 0, Lowest = 999; while (W.T < 26) { W.Step(A, 1 / 60.); if (W.In.Broken && W.M.bValveShown[0]) { Gone = W.T; if (W.T > 4 && W.T < 15) Lowest = std::min(Lowest, W.M.Rig.Bones[Flank + FlankValve].P.Z); } } Want(Gone > 17 && Gone < 20, "events: the valve has sunk by", Gone); Want(Lowest > 5 && Lowest < 20, "events: it lies on the road, its middle at", Lowest); Want(W.M.bValveShown[0] && !W.M.bStub[0], "events: a fresh animal has both valves", 1); }
	{ double Worst = 0; const char* On = ""; for (const Act& A : Acts()) { Stage W[3]; const int Hz[3] = { 120, 60, 30 }; for (int F = 0; F < int(A.Length * 30); ++F) { for (int K = 0; K < 3; ++K) for (int Q = 0; Q < Hz[K] / 30; ++Q) W[K].Step(A, 1. / Hz[K]); for (int K = 1; K < 3; ++K) { const double D = (W[K].M.Poser.Volumes().Centre - W[0].M.Poser.Volumes().Centre).Size(); if (D > Worst) { Worst = D; On = A.Name; } } } } Want(Worst < 12, "30, 60 and 120 Hz stand in the same place, cm apart at worst", Worst, On); }
	{ std::vector<double> A, B; Stage W; const Act X = Acts()[3]; double Keep = 0; FPoser P; for (int F = 0; F < 4000; ++F) { if (W.T > X.Length) W.T = 0; auto T = std::chrono::steady_clock::now(); W.Step(X, 1 / 60.); A.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - T).count()); T = std::chrono::steady_clock::now(); P.Update(W.In, 1 / 60., &Stage::Ground, &W); Keep += P.Volumes().Centre.X; B.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - T).count()); } std::sort(A.begin(), A.end()); std::sort(B.begin(), B.end()); printf("     cost: %.1f microseconds for a viewer's frame, %.1f for a server's%s\n", A[2000], B[2000], Keep == 1 ? " " : ""); }
	printf("%d problems\n", Bad); return Bad ? 1 : 0;
}
'''

def shader():
    """Runs bull_import.py against a stand-in editor as far as its materials, and puts their text through the real compiler."""
    import types, unittest.mock as mock
    import reach_check as R
    header, pub = R.header_names(); names = lambda t: {R.snake(x) for x in re.findall(r'\b(\w+)(?:\s*:\s*1|\s*=\s*[^;\n]+|\[\w+\])?;', t)}; known = names(header); codes = []; fed = {}; cache = {}
    class Enough(Exception): pass
    def props(cls):
        if cls not in cache: t = open(os.path.join(pub, 'Public', 'Materials', cls + '.h'), encoding='utf-8', errors='ignore').read(); up = re.search(r'class\s+(?:\w+\s+)?U%s\s*(?:final\s*)?:\s*public\s+U(\w+)' % cls, t).group(1); cache[cls] = names(t) | (props(up) if up != 'MaterialExpression' else set())
        return cache[cls]
    class Node:
        def __init__(s, kind='Node'): s.kind, s.d, s.wires = kind, {}, {}
        def set_editor_property(s, k, v):
            assert s.kind not in ('Material',) or k in known, ('Material has no', k); assert not s.kind.startswith('MaterialExpression') or k in props(s.kind), (s.kind, 'has no', k); s.d[k] = v
    width = lambda e: {'ScalarParameter': 1, 'PerInstanceCustomData': 1, 'DepthFade': 1, 'PixelDepth': 1, 'Constant': 1, 'TextureCoordinate': 2, 'TextureObject': 9}.get(e.kind[18:], 3)
    def create(m, cls, *a): e = Node(cls); codes.append(e) if cls.endswith('Custom') else None; return e
    def connect(a, o, b, pin): assert pin in [i.d['input_name'] for i in b.d['inputs']]; b.wires[pin] = width(a); return True
    def feed(e, o, prop): assert o in ('', 'return', *[x.d['output_name'] for x in e.d.get('additional_outputs', [])]), o; fed.setdefault(prop, 0); return True
    u = mock.MagicMock(); u.CustomInput = lambda: Node('In'); u.CustomOutput = lambda: Node('Out')
    for c in glob.glob(os.path.join(pub, 'Public', 'Materials', 'MaterialExpression*.h')): n = os.path.basename(c)[:-2]; setattr(u, n, n)
    u.CustomMaterialOutputType = types.SimpleNamespace(**{'CMOT_FLOAT%d' % i: i for i in (1, 2, 3)}); u.EditorAssetLibrary.does_asset_exist.return_value = False; u.AssetToolsHelpers.get_asset_tools().create_asset = lambda *a: Node('Material')
    u.MaterialEditingLibrary.create_material_expression = create; u.MaterialEditingLibrary.connect_material_expressions = connect; u.MaterialEditingLibrary.connect_material_property = feed; u.MaterialEditingLibrary.recompile_material.return_value = []
    def log(t):
        if 'materials' in t: raise Enough
    u.log = log; was = sys.modules.get('unreal'); sys.modules['unreal'] = u; path = os.path.join(HERE, 'bull_import.py')
    try: exec(compile(open(path, encoding='utf-8').read(), path, 'exec'), {'__file__': path, '__name__': '__main__'})
    except Enough: pass
    T = ('', 'float', 'float2', 'float3'); lines, calls = ['Texture2D Map : register(t0); SamplerState Smp : register(s0);'], []
    for i, e in enumerate(codes):
        pins = [x.d['input_name'] for x in e.d['inputs']]; assert set(pins) == set(e.wires); more = [(x.d['output_name'], x.d['output_type']) for x in e.d.get('additional_outputs', [])]
        lines.append('%s f%d(%s) {\n%s\n}' % (T[e.d['output_type']], i, ', '.join(['Texture2D %s, SamplerState %sSampler' % (k, k) if w == 9 else T[w] + ' ' + k for k, w in e.wires.items()] + ['inout %s %s' % (T[w], k) for k, w in more]), e.d['code']))
        calls.append(' '.join('%s %s%d = 0;' % (T[w], k, i) for k, w in more) + ' o += f%d(%s);' % (i, ', '.join(['Map, Smp' if w == 9 else 'v.' + 'xyz'[:w] for w in e.wires.values()] + [k + str(i) for k, _ in more])) + ''.join(' o += %s%d;' % (k, i) for k, _ in more))
    with tempfile.TemporaryDirectory() as d:
        f = os.path.join(d, 'bull.hlsl'); open(f, 'w').write('\n'.join(lines) + '\nfloat4 main(float4 p : SV_Position, float4 v : TEXCOORD0) : SV_Target { float3 o = 0; ' + ' '.join(calls) + ' return float4(o, 1); }\n')
        dxc = sorted(glob.glob(r'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\dxc.exe'))[-1]; r = subprocess.run([dxc, '-T', 'ps_6_0', '-E', 'main', '-Fo', 'NUL', f], capture_output=True, text=True)
    ok = r.returncode == 0 and len(codes) == 3; print('ok  ' if ok else 'FAIL', 'shader: %d material texts compile' % len(codes), r.stderr[:2500]); return not ok

def cpp():
    """As battlefx_check.py does it: syntax only, nothing written. Only Unreal's own tool can write the generated header, so the Scrap-Hound's stands in."""
    UE = r'C:\Program Files\Epic Games\UE_5.9\Engine'; name = 'BullVisualComponent'; source = os.path.join(SRC, name + '.cpp'); head = open(os.path.join(SRC, name + '.h'), encoding='utf-8').read().splitlines(); trial = os.path.join(ROOT, 'Calyx', 'Intermediate', 'Build', 'Win64'); cl, env = Reach.msvc()
    dirs = os.path.join(trial, 'x64', 'UnrealEditor', 'Development', 'Calyx'); shared = open(os.path.join(dirs, 'Calyx.Shared.rsp'), encoding='utf-8').read(); pch = os.path.join(trial, 'x64', 'CalyxEditor', 'Development', 'UnrealEd', 'SharedPCH.UnrealEd.Project.ValApi.ValExpApi.Cpp20.h'); uht = os.path.join(trial, 'UnrealEditor', 'Inc', 'Calyx', 'UHT')
    at = lambda t: next(i for i, x in enumerate(head, 1) if x.strip().startswith(t)); gen = open(os.path.join(uht, 'ScrapHoundVisualComponent.generated.h'), encoding='utf-8').read()
    gen = re.sub(r'_h_(\d+)_(\w+)', lambda m: '_h_%d_%s' % (at('UCLASS' if m[2] == 'PROLOG' else 'GENERATED_BODY()'), m[2]), gen).replace('ScrapHoundVisualComponent', name).replace('USceneComponent', 'UActorComponent')
    with tempfile.TemporaryDirectory() as d:
        open(os.path.join(d, name + '.generated.h'), 'w', encoding='utf-8').write(gen); rsp = os.path.join(d, 'check.rsp')
        with open(rsp, 'w', encoding='utf-8') as f: f.write(f'"{source}"\n/Zs\n/I"{d}"\n/I"{SRC}"\n/FI"{pch}"\n/FI"{os.path.join(dirs, "Definitions.Calyx.h")}"\n' + (f'/Yu"{pch}"\n/Fp"{pch}.pch"\n' if os.path.exists(pch + '.pch') else '') + shared.replace('\n/c\n', '\n') + '\n/nologo\n/TP\n/GR-\n/std:c++20\n/wd5054\n')
        r = subprocess.run([cl, '@' + rsp], cwd=UE + r'\Source', env=env, capture_output=True, text=True, errors='ignore', timeout=240)
    bad = [x for x in (r.stdout + r.stderr).splitlines() if 'error' in x or 'Bull' in x and 'warning' in x]; ok = r.returncode == 0; print('ok  ' if ok else 'FAIL', 'cpp: BullVisualComponent.cpp parses against the engine headers', '\n'.join(bad[:25] or ([] if ok else [r.stdout[-1500:]]))); return not ok

def main():
    bad = 0; work = tempfile.mkdtemp(prefix='bull_'); cl, env = Reach.msvc(); src, exe = os.path.join(work, 'pose.cpp'), os.path.join(work, 'pose.exe'); open(src, 'w', encoding='utf-8').write(MAIN)
    r = subprocess.run([cl, '/nologo', '/O2', '/EHsc', '/std:c++20', '/W4', '/we4456', '/we4457', '/we4458', '/we4459', '/we4701', '/wd4100', '/D_CRT_SECURE_NO_WARNINGS', '/I' + SRC, '/Fe' + exe, '/Fo' + work + '\\', src], env=env, capture_output=True, text=True, cwd=work)
    if r.returncode: sys.exit(r.stdout + r.stderr)
    for l in r.stdout.splitlines():
        if 'warning' in l: print(l)
    print('checking', os.path.relpath(SRC, ROOT)); rest = subprocess.run([exe, 'rest'], capture_output=True, text=True).stdout; path = os.path.join(ART, 'export', 'rest.json')
    if '--rest' in sys.argv: open(path, 'w').write(rest); print('wrote', path)
    made = os.path.join(ART, 'export', 'bull.json')
    if os.path.exists(made) and '--rest' not in sys.argv:
        want = json.load(open(made))['rest']; mine = json.loads(rest); off = max(abs(a - b) for x, y in zip(mine, want) for a, b in zip(x, y)); ok = len(mine) == len(want) and off < 1e-3; bad += not ok
        print('ok  ' if ok else 'FAIL', 'mesh: modelled in the pose the component undoes, %d bones, worst difference %.5f' % (len(want), off))
    if '--anchors' in sys.argv: print(subprocess.run([exe, 'anchors'], capture_output=True, text=True).stdout); return 0
    if '--poses' in sys.argv: os.makedirs(os.path.join(ART, 'qa'), exist_ok=True); open(os.path.join(ART, 'qa', 'poses.json'), 'w').write(subprocess.run([exe, 'poses'], capture_output=True, text=True).stdout)
    r = subprocess.run([exe], capture_output=True, text=True); print('\n'.join(l for l in r.stdout.splitlines() if '--all' in sys.argv or not l.startswith('ok'))); bad += r.returncode != 0
    if '--shader' in sys.argv: bad += shader()
    if '--cpp' in sys.argv: bad += cpp()
    print('ALL GOOD' if not bad else 'FAILED'); return bad

if __name__ == '__main__': sys.exit(1 if main() else 0)
