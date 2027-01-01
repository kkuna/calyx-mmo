"""Checks the Reedbinder without starting Unreal. Plain Python, a few seconds. Needs the MSVC the project builds with.

Compiles ReedbinderMotion.h on its own with the warnings Unreal treats as errors, then:
  joints    every bone against the web client's rig.ts, from assets/reedbinder/export/parity.json
  work      five minutes of its day at 60 Hz: feet planted, rams inside their barrels, nothing jumps
  visit     someone walks up, stays, walks off; it looks, goes back to work, and looks up again later
  agreement machines with different frame rates, clock errors and join times show the same pose
  site      bed height, clear ground and shared constants against EmeraldReach.cpp and the exported mesh
  --poses   also writes posed bones to assets/reedbinder/qa/poses.json for reedbinder_view.py
"""
import json, os, re, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); SRC = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx'); ART = os.path.join(ROOT, 'assets', 'reedbinder')
sys.path.insert(0, HERE); sys.dont_write_bytecode = True
import reach_layout as Reach

MAIN = r'''
#include "ReedbinderMotion.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>
using namespace Reedbinder;
static int Bad = 0;
static void Want(bool bOk, const char* What, double V) { printf("%s %-66s %.5f\n", bOk ? "ok  " : "FAIL", What, V); if (!bOk) ++Bad; }
static void Put(const Frame& F) { printf("[%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f]", F.X.X, F.X.Y, F.X.Z, F.Y.X, F.Y.Y, F.Y.Z, F.Z.X, F.Z.Y, F.Z.Z, F.P.X, F.P.Y, F.P.Z); }
static double Apart(const Frame& A, const Frame& B) { return std::max({ (A.P - B.P).Size(), (A.X - B.X).Size() * .3, (A.Y - B.Y).Size() * .3, (A.Z - B.Z).Size() * .3 }); }
/** A reed under the water can move to its next place unseen. */
static bool Sunk(const Frame& F) { return std::max(F.P.Y, F.Point({ 0, 1.2, 0 }).Y) < .01; }
struct World { FMind Mind; FRig Rig; FCreek Creek; void Step(double Dt, double T, const std::vector<FVisitor>& V) { Mind.Update(Dt, T, V.data(), int(V.size())); Rig.Solve(Mind.Pose); Mind.CarryReeds(T, Rig); for (int I = 0; I < NumReeds; ++I) Rig.Bones[Reed + I] = Mind.Reeds[I]; Creek.Update(Dt, Rig, Mind); } };
/** Rods must stay inside their barrels, and must not bottom out. */
struct Strokes { double Slack = 9, Hold = 9; int SlackAt = -1, HoldAt = -1; double SlackT = 0, HoldT = 0; void See(const FRig& R, double T) { for (int I = 0; I < NumRams; ++I) { const FRam S = RamSpec(I); const double A = R.RamLength[I] - std::max(S.Barrel, S.Rod), B = S.Barrel + S.Rod - R.RamLength[I]; if (A < Slack) { Slack = A; SlackAt = I; SlackT = T; } if (B < Hold) { Hold = B; HoldAt = I; HoldT = T; } } } };

int main(int Argc, char** Args)
{
	if (Argc > 1 && !strcmp(Args[1], "parity"))
	{
		// Poses arrive on stdin in FPose order, bones leave on stdout.
		FPose P; double* V = reinterpret_cast<double*>(&P); const int N = sizeof(FPose) / sizeof(double); bool bFirst = true; printf("[");
		for (;;) { for (int I = 0; I < N; ++I) if (scanf("%lf", V + I) != 1) { printf("]"); return 0; } FRig R; R.Solve(P); printf(bFirst ? "[" : ",["); bFirst = false; for (int B = 0; B < Reed; ++B) { if (B) printf(","); Put(R.Bones[B]); } printf("]"); }
	}
	const double Start = 1000 * Round;
	if (Argc > 1 && !strcmp(Args[1], "poses"))
	{
		struct Shot { const char* Name; double At; double VX, VZ; double Arrive; };
		const Shot Shots[] = { { "weave", 4.6, 0, 0, 1e9 }, { "draw", 8.0, 0, 0, 1e9 }, { "ponder", 33 + 2.5, 0, 0, 1e9 }, { "grip", 33 + 3.5, 0, 0, 1e9 }, { "lift", 33 + 5.2, 0, 0, 1e9 }, { "carry", 33 + 6.3, 0, 0, 1e9 }, { "lay", 33 + 8.4, 0, 0, 1e9 },
			{ "watch", 22 + 7, 6.5, 2.0, 22 + 3 }, { "bend", 22 + 8, 3.9, 1.1, 22 + 3 }, { "holding", 33 + 8.2, 5.5, 2.5, 33 + 5.5 } };
		printf("{"); bool bFirst = true;
		for (const Shot& S : Shots) { World W; W.Mind.Settle(Start); for (double T = 0; T < S.At; T += 1 / 60.) { std::vector<FVisitor> V; if (T > S.Arrive) V.push_back({ 7, S.VX, S.VZ, 1.9 }); W.Step(1 / 60., Start + T, V); } printf("%s\"%s\":[", bFirst ? "" : ",", S.Name); bFirst = false; for (int B = 0; B < NumBones; ++B) { if (B) printf(","); Put(W.Rig.Bones[B]); } printf("]"); }
		FRig R; R.Solve(FPose()); for (int I = 0; I < NumReeds; ++I) R.Bones[Reed + I].P = ReedStand(I); printf(",\"rest\":["); for (int B = 0; B < NumBones; ++B) { if (B) printf(","); Put(R.Bones[B]); } printf("]}"); return 0;
	}

	{ // ---- work
		World W; W.Mind.Settle(Start); const double Dt = 1 / 60.; Frame Was[NumBones]; double Jump = 0, JumpT = 0, Slip = 0, Low = 9, High = -9, Grip1 = 9, LegClear = 9, LegT = 0; int JumpB = -1, Dips = 0, Took = 0, Rings = 0, Drops = 0; bool bUnder = false, bHad = false; Strokes S;
		for (int F = 0; F < 60 * 300; ++F)
		{
			const double T = Start + F * Dt; W.Step(Dt, T, {});
			for (int B = 0; B < NumBones; ++B) { if (F > 1 && B != Spool && !(B >= Reed && Sunk(Was[B]))) { const double D = (W.Rig.Bones[B].P - Was[B].P).Size() + (W.Rig.Bones[B].X - Was[B].X).Size() * .3; if (D > Jump) { Jump = D; JumpB = B; JumpT = T - Start; } } Was[B] = W.Rig.Bones[B]; }
			for (int L = 0; L < 4; ++L) { const Frame& A = W.Rig.Bones[Leg + L * 4 + 2]; Slip = std::max(Slip, (A.Point({ TarsusLength, 0, 0 }) - W.Rig.Bones[Leg + L * 4 + 3].P).Size()); }
			const double Y = std::min(W.Rig.TineTip(0).Y, W.Rig.TineTip(1).Y); Low = std::min(Low, Y); High = std::max(High, Y);
			if ((Y < -.05) != bUnder) { bUnder = Y < -.05; Dips += bUnder; }
			if (W.Mind.IsHolding() && !bHad) { ++Took; } bHad = W.Mind.IsHolding();
			if (W.Mind.bHarvest && W.Mind.Phase > Cut && W.Mind.Phase < Cut + Dt * 1.5) Grip1 = (W.Rig.Bones[Head].Point({ Grip, 0, 0 }) - W.Mind.Reeds[W.Mind.Which].Point({ 0, ReedGrip, 0 })).Size();
			// the boom must pass clear of the near front leg
			for (int A = 0; A <= 8; ++A) for (int P = 0; P < 2; ++P) for (int C = 0; C <= 8; ++C) for (int Q = 1; Q < 3; ++Q) { const Frame& X = W.Rig.Bones[P ? Neck : Radius]; const V3 U = X.Point({ A / 8. * (P ? NeckLength : RadiusLength), 0, 0 }); const V3 V = W.Rig.Bones[Leg + Q].Point({ C / 8. * (Q == 1 ? TibiaLength : TarsusLength), 0, 0 }); const double D = (U - V).Size(); if (D < LegClear) { LegClear = D; LegT = T - Start; } }
			S.See(W.Rig, T - Start); double A, B, C; V3 P; for (int I = 0; I < FCreek::NumRings; ++I) Rings += W.Creek.Ring(I, P, A, B, C); for (int I = 0; I < FCreek::NumDrops; ++I) Drops += W.Creek.DropAt(I, P, A, B);
		}
		Want(Slip < 1e-4, "work: feet stay planted, metres off", Slip);
		printf("     fastest step is bone %d at %.2f s\n", JumpB, JumpT); Want(Jump < .075, "work: nothing jumps, largest move in one 60 Hz frame", Jump);
		Want(Dips >= 20, "work: tines go under, times", Dips); Want(Took == 7 || Took == 6, "work: reeds taken in five minutes", Took); Want(Grip1 < .06, "work: bill meets the stem, metres off", Grip1);
		printf("     ram %d at %.2f s, ram %d at %.2f s\n", S.SlackAt, S.SlackT, S.HoldAt, S.HoldT); Want(S.Slack > .01, "work: rams do not bottom out", S.Slack); Want(S.Hold > .02, "work: rods stay in their barrels", S.Hold);
		printf("     nearest pass %.2f s\n", LegT); Want(LegClear > .12, "work: boom clears the near front leg", LegClear);
		Want(Rings > 0 && Rings / 18000. < 20, "work: rings alive on average", Rings / 18000.); Want(Drops > 0, "work: drops alive on average", Drops / 18000.);
	}
	{ // ---- visit, arriving at every moment of the round and from every side
		double Worst = 0, Slow = 0, Late = 0, Stay = 1e9, Back = 0, WorstT = 0; int WorstB = 0; Strokes S; int Again = 0, Runs = 0, Fell = 0;
		for (int K = 0; K < 44; ++K) for (int Side = -2; Side <= 2; ++Side)
		{
			World W; const double T0 = Start + K + .37 * Side; W.Mind.Settle(T0); Frame Was[NumBones]; double Up = -1, Down = -1; bool bAgain = false; ++Runs;
			for (int F = 0; F < 60 * 75; ++F)
			{
				const double T = F / 60., A = Side * .55, D = T < 5 ? 14 : T < 8 ? 14 - (T - 5) * 3.3 : 4.1; // jogs up to the bank and stays
				W.Step(1 / 60., T0 + T, { { 3, Shoulder.X + std::cos(A) * D, std::sin(A) * D, 1.9 } });
				if (Up < 0 && W.Mind.Target == 3 && T > 7.1 && W.Mind.Attention > .95) Up = T;
				if (Up > 0 && Down < 0 && W.Mind.Target == 0) Down = T;
				if (Down > 0 && T > Down + 4 && W.Mind.Attention > .9) bAgain = true;
				for (int B = 0; B < NumBones; ++B) { if (F > 1 && B != Spool && !(B >= Reed && Sunk(Was[B]))) { const double M = (W.Rig.Bones[B].P - Was[B].P).Size(); if (M > Worst) { Worst = M; WorstB = B; WorstT = T; } } Was[B] = W.Rig.Bones[B]; }
				S.See(W.Rig, T);
				if (T > 11 && Down < 0 && W.Mind.Target == 3) { const Frame& H = W.Rig.Bones[Head]; const V3 To = (V3{ Shoulder.X + std::cos(A) * 4.1, 1.76, std::sin(A) * 4.1 } - H.P).Unit(); if (W.Mind.Attention > .99 && T > Up + 2.5) Slow = std::max(Slow, std::acos(Clamp(H.X.Dot(To), -1, 1)) * 57.3); }
			}
			Late = std::max(Late, Up); Stay = std::min(Stay, Down - Up); Back = std::max(Back, Down - Up); Again += bAgain; (void)Fell;
		}
		printf("     fastest bone %d at %.2f s\n", WorstB, WorstT); Want(Worst < .11, "visit: nothing jumps, largest move in one 60 Hz frame", Worst); Want(Late < 9.5, "visit: has looked up by, seconds after starting 14 m out", Late);
		Want(Slow < 16, "visit: bill points at the face, worst degrees off", Slow); Want(Stay > 8, "visit: shortest look", Stay); Want(Back < 42, "visit: longest look before work resumes", Back);
		Want(Again == Runs, "visit: looks up again later while they stay, share", double(Again) / Runs);
		printf("     ram %d at %.2f s, ram %d at %.2f s\n", S.SlackAt, S.SlackT, S.HoldAt, S.HoldT); Want(S.Slack > .01, "visit: rams do not bottom out", S.Slack); Want(S.Hold > .02, "visit: rods stay in their barrels", S.Hold);
	}
	{ // ---- agreement: three machines, one of them late and with a clock 40 ms out, each at its own frame rate
		struct Seat { World W; double Hz, Off, Join, Next; bool bOn; }; static Seat Seats[3]; const double Hz[3] = { 144, 60, 31 }, Off[3] = { 0, .04, -.03 }, Join[3] = { 0, 0, 37 };
		for (int I = 0; I < 3; ++I) { Seats[I].Hz = Hz[I]; Seats[I].Off = Off[I]; Seats[I].Join = Join[I]; Seats[I].Next = Join[I]; Seats[I].bOn = false; }
		double Sum = 0, Top = 0, TopT = 0; int N = 0, Same = 0, Looks = 0;
		for (int F = 0; F < 30 * 260; ++F)
		{
			const double T = F / 30.; std::vector<FVisitor> V;
			for (int P = 0; P < 20; ++P) { const double A = Hash(P, 3) * 5 - 2.5 + .2 * std::sin(T * .2 + P), D = 9 + 7 * std::sin(T * (.05 + .05 * Hash(P, 4)) + P * 2.1); V.push_back({ P + 256, std::cos(A) * D, std::sin(A) * D, 1.9 }); }
			for (Seat& S : Seats) { if (T < S.Join) continue; if (!S.bOn) { S.W.Mind.Settle(Start + T + S.Off); S.bOn = true; } while (S.Next <= T) { S.W.Step(1 / S.Hz, Start + S.Next + S.Off, V); S.Next += 1 / S.Hz; } }
			if (T < 55) continue; // the late one has had time to meet everybody
			for (int I = 1; I < 3; ++I) { const double D = Apart(Seats[0].W.Rig.Bones[Head], Seats[I].W.Rig.Bones[Head]); Sum += D; ++N; if (D > Top) { Top = D; TopT = T; } Looks += Seats[0].W.Mind.Target != 0; Same += Seats[0].W.Mind.Target != 0 && Seats[0].W.Mind.Target == Seats[I].W.Mind.Target; }
		}
		Want(Sum / N < .06, "agreement: mean gap between heads, metres", Sum / N); printf("     widest gap %.2f at %.1f s\n", Top, TopT); Want(Looks > 0 && double(Same) / Looks > .9, "agreement: looking at the same person, share", double(Same) / std::max(Looks, 1));
	}
	{ // ---- a clock that has run for a month still moves smoothly
		World W; const double T0 = 2.6e6; W.Mind.Settle(T0); double Jump = 0; V3 Was; for (int F = 0; F < 60 * 60; ++F) { W.Step(1 / 60., T0 + F / 60., {}); const V3 P = W.Rig.Bones[Head].P; if (F > 1) Jump = std::max(Jump, (P - Was).Size()); Was = P; } Want(Jump < .075, "a month of uptime: largest move in one frame", Jump);
	}
	printf("%d problems\n", Bad); return Bad ? 1 : 0;
}
'''
SITE = r'''
#include <cstdlib>
int main(int N, char** A) { for (int I = 1; I + 1 < N; I += 2) { FVector2D P(atof(A[I]), atof(A[I + 1])); printf("%.2f %.2f\n", Reach::Height(P), Reach::CreekDistance(P)); }
  Reach::Layout([](Reach::EKind K, const FVector& P, const FRotator&, const FVector& S) { if (K > Reach::Motes && K < Reach::GrassA && std::hypot(P.X - 3330, P.Y + 1100) < 900) printf("near %d %.0f %.0f %.0f %.3f\n", (int)K, P.X, P.Y, P.Z, S.X); }); }
'''

def compile_(work, name, text, *flags):
    cl, env = Reach.msvc(); src, exe = os.path.join(work, name + '.cpp'), os.path.join(work, name + '.exe'); open(src, 'w', encoding='utf-8').write(text)
    r = subprocess.run([cl, '/nologo', '/O2', '/EHsc', '/std:c++20', *flags, '/I' + SRC, '/Fe' + exe, '/Fo' + work + '\\', src], env=env, capture_output=True, text=True, cwd=work)
    if r.returncode: sys.exit(r.stdout + r.stderr)
    return exe

def main():
    bad = 0; work = tempfile.mkdtemp(prefix='reedbinder_')
    def want(ok, what, v=''): nonlocal bad; bad += not ok; print('ok  ' if ok else 'FAIL', what, v)
    exe = compile_(work, 'motion', MAIN, '/W4', '/we4456', '/we4457', '/we4458', '/we4459', '/we4701', '/D_CRT_SECURE_NO_WARNINGS')
    parity = os.path.join(ART, 'export', 'parity.json')
    if os.path.exists(parity):
        d = json.load(open(parity)); got = json.loads(subprocess.run([exe, 'parity'], input='\n'.join(' '.join(map(repr, p)) for p in d['poses']), capture_output=True, text=True).stdout)
        off = max(abs(a - b) for g, w in zip(got, d['bones']) for x, y in zip(g, w) for a, b in zip(x, y)); want(len(got) == len(d['bones']) and off < 2e-5, 'joints: %d poses against rig.ts, worst difference' % len(got), '%.7f' % off)
    else: want(False, 'joints: run export_reedbinder.ts first')
    poses = subprocess.run([exe, 'poses'], capture_output=True, text=True).stdout; made = os.path.join(ART, 'export', 'machine.json')
    if os.path.exists(made):
        rest = json.load(open(made))['rest']; mine = json.loads(poses)['rest']; off = max(abs(a - b) for x, y in zip(mine, rest) for a, b in zip(x, y)); want(len(mine) == len(rest) and off < 2e-5, 'joints: the mesh was modelled in the pose the component undoes, %d parts' % len(rest), '%.7f' % off)
    r = subprocess.run([exe], capture_output=True, text=True); print(r.stdout, end=''); bad += r.returncode != 0
    if '--poses' in sys.argv: os.makedirs(os.path.join(ART, 'qa'), exist_ok=True); open(os.path.join(ART, 'qa', 'poses.json'), 'w').write(poses)
    site(work, want); print('ALL GOOD' if not bad else '%d FAILED' % bad); return bad

def site(work, want):
    import math
    cpp = os.path.join(SRC, 'Reedbinder.cpp')
    if not os.path.exists(cpp): return
    s = open(cpp, encoding='utf-8').read(); num = r'(-?[\d.]+)f?'
    X, Y = map(float, re.search(r'FVector2D Site\(%s, %s\)' % (num, num), s).groups()); yaw, scale, water = (float(re.search(r'%s = %s' % (k, num), s).group(1)) for k in ('SiteYaw', 'MachineScale', 'WaterZ'))
    c, q = math.cos(math.radians(yaw)), math.sin(math.radians(yaw)); world = lambda x, z: (X + 100 * scale * (x * c + z * q), Y + 100 * scale * (x * q - z * c))   # web +Z is the machine's left
    feet = [world(*p) for p in ((.84, .59), (.76, -.59), (-.6, .6), (-.7, -.6))]; clumps = [tuple(map(float, m)) for m in re.findall(r'\{ %s, %s, %s, %s, [01] \}' % ((num,) * 4), s)]
    exe = compile_(work, 'site', Reach.SHIM + Reach.block() + SITE); pts = feet + [(a[0], a[1]) for a in clumps]; out = subprocess.run([exe] + [str(v) for p in pts for v in p], capture_output=True, text=True).stdout.split('\n')
    h = [tuple(map(float, l.split())) for l in out[:len(pts)]]; bed = water - 95.0
    want(abs(water - float(re.search(r'WaterLevel = %s' % num, Reach.block()).group(1))) < .01, 'site: water level matches EmeraldReach.cpp', water)
    want(all(abs(a[0] - bed) < 6 for a in h[:4]), 'site: bed under the four feet, modelled at %.0f' % bed, [round(a[0]) for a in h[:4]])
    want(len(clumps) > 6 and all(water - 75 < a[0] < water + 12 for a in h[4:]), 'site: %d reed clumps stand in the shallows, bed heights' % len(clumps), [round(a[0]) for a in h[4:]])
    near = [l.split()[1:] for l in out if l.startswith('near')]; kinds = Reach.kinds(); hits = []
    for k, x, y, z, size in near:
        x, y, z, size = float(x), float(y), float(z), float(size); reach = 130 * size
        if z + 95 * size < water - 8: continue   # under water
        for px, pz, r in ((0, 0, 1.25), (1.9, 0, .8), (1.3, 1.5, .5)):
            wx, wy = world(px, pz)
            if math.hypot(wx - x, wy - y) < r * 100 * scale + reach: hits.append((kinds[int(k)], x, y))
    want(not hits, 'site: no scenery stands in the machine, its mat or its reeds', hits)
    want(math.hypot(X - 3900, Y - 430) > 1200, 'site: clear of the relay, cm', round(math.hypot(X - 3900, Y - 430)))

if __name__ == '__main__': sys.exit(1 if main() else 0)
