"""Checks where the Reach's plants grow, and draws a map of them. Starts neither Unreal nor its build tool. About 10 seconds.

python scripts/planting_check.py

It compiles the rules of EmeraldReach.cpp and ReachPlanting.inl on their own, plants the whole region and counts. It fails if anything tall
stands on a road, in the water, or within 6 m of a machine in Config/Placements.json, or if a player could have too many plants around them.
The map goes to assets/valley/work/planting.png. See design/planting.md.
"""
import json, math, os, subprocess, sys
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); sys.path.insert(0, HERE); import reach_layout as L
WORK = os.path.join(ROOT, 'assets', 'valley', 'work')
BUDGET = 65000   # grass and flowers within 64 m of a player past the first region. Further off none is drawn. meadow_check.py looks after the first region, which has up to 78,000
MAIN = r'''
#include <chrono>
#include <cstdlib>
static std::vector<uint8_t> Whole;
const Valley::FMap& Valley::Map() {
  static FMap M; const size_t N = (size_t)Cols * Rows;
  if (!M.Z && Whole.size() > 12 + 4 * N) { M.Z = (const uint16*)(Whole.data() + 12); M.Edge = (const int8*)(Whole.data() + 12 + 2 * N); M.Road = Whole.data() + 12 + 3 * N; }
  return M; }
using namespace Reach;
constexpr int PX = 50, X0 = -41000, Y0 = -28000, W = 1520, H = 1240; // cm a pixel
static std::vector<uint8_t> Img(W * H * 3);
static void Dot(double X, double Y, double R, int C0, int C1, int C2, float A) {
  int I0 = (int)((X - R - X0) / PX), I1 = (int)((X + R - X0) / PX), J0 = (int)((Y - R - Y0) / PX), J1 = (int)((Y + R - Y0) / PX);
  for (int J = J0; J <= J1; ++J) for (int I = I0; I <= I1; ++I) { if (I < 0 || J < 0 || I >= W || J >= H) continue; double DX = X0 + (I + .5) * PX - X, DY = Y0 + (J + .5) * PX - Y; if (R > PX && DX * DX + DY * DY > R * R) continue;
    uint8_t* P = &Img[(J * W + I) * 3]; int C[3] = { C0, C1, C2 }; for (int K = 0; K < 3; ++K) P[K] = (uint8_t)(P[K] + A * (C[K] - P[K])); } }
int main(int Args, char** Arg) {
  { FILE* F = fopen(Arg[1], "rb"); fseek(F, 0, SEEK_END); Whole.resize(ftell(F)); fseek(F, 0, SEEK_SET); fread(Whole.data(), 1, Whole.size(), F); fclose(F); }
  std::vector<FVector2D> Homes; for (int I = 4; I + 1 < Args; I += 2) Homes.push_back(FVector2D(atof(Arg[I]), atof(Arg[I + 1])));
  auto Now = [] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
  double T = Now(); WildAt(FVector2D(0, 0)); printf("land_ms %.1f\n", Now() - T);
  T = Now(); int All = 0; Scene([&All](EKind, const FVector&, const FRotator&, const FVector&) { ++All; }); printf("scene_ms %.1f\n", Now() - T);
  for (int J = 0; J < H; ++J) for (int I = 0; I < W; ++I) { FVector2D P(X0 + (I + .5) * PX, Y0 + (J + .5) * PX); auto N = WildAt(P); float D = Surface(P + FVector2D(100, 100)) - Surface(P - FVector2D(100, 100)); float S = FMath::Clamp(1 + D / 260, .35f, 1.5f);
    float In = Valley::Inside(P); int C[3] = { 148, 138, 92 }; if (N.Slope > 42) { C[0] = 120; C[1] = 108; C[2] = 96; } if (N.Water < 0) { C[0] = 60; C[1] = 120; C[2] = 160; } if (In < 0) S *= .62f; if (Valley::RoadDistance(P) < 150 + 110 * N.Main) { C[0] = 240; C[1] = 220; C[2] = 165; }
    for (int K = 0; K < 3; ++K) Img[(J * W + I) * 3 + K] = (uint8_t)FMath::Clamp(C[K] * S, 0.f, 255.f); }
  // ---- grass
  int Count[KindCount] = {}, Wet = 0; float Close = 1e9f; std::vector<int> Dense((size_t)(W / 8) * (H / 8)); double Worst = 0, Sum = 0; int Tiles = 0; const float Side = TileCells * GrassCell; size_t Most = 0;
  for (int TY = (int)(Y0 / Side) - 1; TY <= (int)((Y0 + H * PX) / Side); ++TY) for (int TX = (int)(X0 / Side) - 1; TX <= (int)((X0 + W * PX) / Side); ++TX) {
    size_t Here = 0; T = Now();
    GrassTile(TX, TY, [&](EKind K, const FVector& P, const FRotator&, const FVector& S) { ++Count[K]; ++Here; FVector2D Q(P.X, P.Y);
      if (Ruled(Q)) { auto N = WildAt(Q); Wet += N.Water < -125; Close = FMath::Min(Close, Valley::RoadDistance(Q)); }
      int I = (int)((P.X - X0) / PX / 8), J = (int)((P.Y - Y0) / PX / 8); if (I >= 0 && J >= 0 && I < W / 8 && J < H / 8) ++Dense[J * (W / 8) + I];
      if (K == GrassSeed) Dot(P.X, P.Y, 25, 205, 190, 120, .10f * (float)S.Z); else if (K == Daisy) Dot(P.X, P.Y, 25, 255, 255, 255, .7f); else if (K == Bell) Dot(P.X, P.Y, 25, 120, 70, 220, .7f); else if (K == Butter) Dot(P.X, P.Y, 25, 255, 210, 30, .7f); else if (K == Poppy) Dot(P.X, P.Y, 25, 240, 50, 60, .7f);
      else Dot(P.X, P.Y, 25, K == Fern ? 50 : 96, K == Fern ? 105 : 132, 50, .09f); });
    double Took = Now() - T; Worst = FMath::Max(Worst, Took); Sum += Took; Tiles += Here > 0; Most = Here > Most ? Here : Most; }
  printf("tile_ms_mean %.2f\ntile_ms_worst %.2f\ntiles %d\ntile_most %d\ngrass_in_water %d\ngrass_from_road %.0f\n", Sum / FMath::Max(Tiles, 1), Worst, Tiles, (int)Most, Wet, Close);
  int Peak = 0; double PeakX = 0, PeakY = 0; const int R = 16; // squares of 4 m within 64 m
  for (int J = 0; J < H / 8; J += 2) for (int I = 0; I < W / 8; I += 2) { FVector2D P(X0 + (I + .5) * PX * 8, Y0 + (J + .5) * PX * 8); if (Valley::Inside(P) < 0 || !Ruled(P)) continue; int N = 0;
    for (int V = -R; V <= R; ++V) for (int U = -R; U <= R; ++U) if (U * U + V * V <= R * R && I + U >= 0 && J + V >= 0 && I + U < W / 8 && J + V < H / 8) N += Dense[(J + V) * (W / 8) + I + U];
    if (N > Peak) { Peak = N; PeakX = P.X; PeakY = P.Y; } }
  printf("peak_64m %d\npeak_x %.0f\npeak_y %.0f\n", Peak, PeakX, PeakY);
  // ---- trees, brush and stones past the first region
  int Solid = 0, Trees = 0, Casters = 0, WetTall = 0; float Road = 1e9f, Home = 1e9f, Steepest = 0;
  Scene([&](EKind K, const FVector& P, const FRotator&, const FVector& S) { ++Count[K]; FVector2D Q(P.X, P.Y); const bool bTree = K >= OakA && K <= PineB, bStone = K == BoulderA || K == BoulderB;
    if (bTree) Dot(P.X, P.Y, (K <= OakB ? 620 : 380) * S.X, K <= OakB ? 74 : 30, K <= OakB ? 110 : 74, K <= OakB ? 34 : 44, .55f); if (K == Bush) Dot(P.X, P.Y, 130 * S.X, 60, 92, 30, .8f); if (bStone) Dot(P.X, P.Y, 90 * S.X, 205, 200, 190, .9f); if (K == Crag) Dot(P.X, P.Y, 500 * S.X, 170, 150, 130, .8f);
    if (bTree || K == Bush || (bStone && S.X >= .3)) for (const FVector2D& M : Homes) Home = FMath::Min(Home, (float)(Q - M).Size());
    if (!Ruled(Q) || !(bTree || bStone || K == Bush)) return; auto N = WildAt(Q); const bool bReach = Valley::Inside(Q) > -500;
    if (bTree) { ++Trees; Casters += Valley::Inside(Q) > -750; } if (bReach && (bTree || (bStone && S.X >= .3))) ++Solid;
    if (bTree || K == Bush || S.X >= .3) { WetTall += N.Water < 0; Road = FMath::Min(Road, Valley::RoadDistance(Q) - (bTree ? 45 : bStone ? 90 : 130) * (float)S.X); Steepest = bTree ? FMath::Max(Steepest, N.Slope) : Steepest; } });
  printf("wild_trees %d\nwild_casters %d\nwild_solid %d\ntall_in_water %d\ntall_from_road %.0f\ntall_from_machine %.0f\nsteepest_tree %.0f\n", Trees, Casters, Solid, WetTall, Road, Home, Steepest);
  for (const FVector2D& M : Homes) Dot(M.X, M.Y, 120, 255, 60, 30, 1);
  for (int K = OakA; K < KindCount; ++K) printf("kind%d %d\n", K, Count[K]); printf("kind%d %d\nkind%d %d\n", BoulderA, Count[BoulderA], BoulderB, Count[BoulderB]);
  FILE* F = fopen(Arg[2], "wb"); fprintf(F, "P6 %d %d 255\n", W, H); fwrite(Img.data(), 1, Img.size(), F); fclose(F);
  // ---- what valley_ground.py needs to colour the ground: trees close by, and how much of a field it is, every 2 m
  std::vector<float> Shade((size_t)Valley::Cols * Valley::Rows), Out(Shade.size() * 2);
  Scene([&](EKind K, const FVector& P, const FRotator&, const FVector& S) { if (K < OakA || K > PineB) return; const float Wide = (K <= OakB ? 560 : 430) * (float)S.X; const int R2 = (int)(Wide / 200) + 1, CI = (int)((P.X - Valley::West) / 200), CJ = (int)((P.Y - Valley::North) / 200);
    for (int J = CJ - R2; J <= CJ + R2; ++J) for (int I = CI - R2; I <= CI + R2; ++I) { if (I < 0 || J < 0 || I >= Valley::Cols || J >= Valley::Rows) continue; const float D = (float)(FVector2D(Valley::West + I * 200., Valley::North + J * 200.) - FVector2D(P.X, P.Y)).Size(); float& V = Shade[J * Valley::Cols + I]; V = 1 - (1 - V) * (1 - .85f * Smooth(Wide, Wide * .35f, D)); } });
  for (int J = 0; J < Valley::Rows; ++J) for (int I = 0; I < Valley::Cols; ++I) { FVector2D P(Valley::West + I * 200., Valley::North + J * 200.); size_t At = (size_t)J * Valley::Cols + I; Out[At * 2] = Shade[At]; Out[At * 2 + 1] = Smooth(-100, 400, FieldDepth(P) + 260 * (Noise(P * 0.0023 + FVector2D(61, 2)) - 0.5f)); }
  F = fopen(Arg[3], "wb"); fwrite(Out.data(), 4, Out.size(), F); fclose(F);
  return 0; }
'''


def plant():
    """Compiles the rules, plants everything and returns what was counted. Leaves planting.ppm and planting.bin in assets/valley/work."""
    os.makedirs(WORK, exist_ok=True)
    src, exe = os.path.join(WORK, 'planting.cpp'), os.path.join(WORK, 'planting.exe')
    with open(src, 'w', encoding='utf-8') as f: f.write(L.SHIM + L.block() + MAIN)
    cl, env = L.msvc()
    r = subprocess.run([cl, '/nologo', '/O2', '/EHsc', '/std:c++20', '/Fe' + exe, '/Fo' + WORK + '\\', src], env=env, capture_output=True, text=True, cwd=WORK)
    if r.returncode: sys.exit('\n'.join(x for x in (r.stdout + r.stderr).splitlines() if 'error' in x)[:3000])
    places = json.load(open(os.path.join(ROOT, 'Calyx', 'Config', 'Placements.json'), encoding='utf-8'))['places']
    first = lambda p: -10000 < p['xCm'] < 6000 and abs(p['yCm']) < 6000   # the first region's own machines look for open ground themselves
    homes = [str(v) for p in places if not first(p) for v in (p['xCm'], p['yCm'])]
    out = subprocess.run([exe, L.VALLEY, os.path.join(WORK, 'planting.ppm'), os.path.join(WORK, 'planting.bin')] + homes, check=True, capture_output=True, text=True).stdout
    return {a: float(b) for a, b in (x.split() for x in out.splitlines())}


if __name__ == '__main__':
    n = plant(); kinds = L.kinds()
    print('\n'.join(f'{k:18}{v:12,.1f}'.replace('.0', '') for k, v in n.items() if not k.startswith('kind')))
    print(', '.join(f'{kinds[int(k[4:])]} {v:,.0f}' for k, v in n.items() if k.startswith('kind')))
    try:
        from PIL import Image
        Image.open(os.path.join(WORK, 'planting.ppm')).save(os.path.join(WORK, 'planting.png')); print('Map:', os.path.join(WORK, 'planting.png'))
    except ImportError: pass
    bad = [text for wrong, text in (
        (n['peak_64m'] > BUDGET, f"{n['peak_64m']:,.0f} plants round a player at {n['peak_x']:.0f}, {n['peak_y']:.0f}. The budget is {BUDGET:,}"),
        (n['grass_in_water'] or n['tall_in_water'], 'something grows in the water'),
        (n['grass_from_road'] < 125, 'grass on a road'), (n['tall_from_road'] < 150, 'something tall on a road'),
        (n['tall_from_machine'] < 600, 'something tall within 6 m of a machine: move the clearing in ReachPlanting.inl with the machine, then bake the navigation'),
        (n['steepest_tree'] > 40, 'a tree on a bank that is too steep')) if wrong]
    print('\n'.join('FAIL ' + b for b in bad) or 'PASS planting'); sys.exit(bool(bad))
