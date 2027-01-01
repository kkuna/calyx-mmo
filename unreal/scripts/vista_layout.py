"""Asks EmeraldReach.cpp where the ground is and what stands on it, for the vista tools. Plain Python, no Unreal.

Compiles the same layout block as reach_layout.py and writes to assets/vista/work (scratch, never committed):
  places.bin   every object in the valley: kind, location, rotation, scale
  ring.bin     ground height on circles from 150 to 190 m, where the ranges leave the ground mesh
  near.bin     ground height, creek distance on a 50 cm grid out to 190 m
"""
import json, os, subprocess, sys
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import reach_layout as L
WORK = os.path.join(os.path.dirname(HERE), 'assets', 'vista', 'work')
MAIN = r'''
int main(int, char** A) {
  FILE* F = fopen(A[1], "wb");
  Reach::Layout([F](Reach::EKind K, const FVector& P, const FRotator& R, const FVector& S) { float V[10] = { (float)K, (float)P.X, (float)P.Y, (float)P.Z, (float)R.Pitch, (float)R.Yaw, (float)R.Roll, (float)S.X, (float)S.Y, (float)S.Z }; fwrite(V, 4, 10, F); });
  fclose(F);
  F = fopen(A[2], "wb");
  for (int R = 0; R < 41; ++R) for (int T = 0; T < 1440; ++T) { float Q = 15000.f + R * 100.f, W = T * PI / 720.f; float H = Reach::Height(FVector2D(std::cos(W) * Q, std::sin(W) * Q)); fwrite(&H, 4, 1, F); }
  fclose(F);
  F = fopen(A[3], "wb");
  for (int J = -380; J <= 380; ++J) for (int I = -380; I <= 380; ++I) { FVector2D P(I * 50.f, J * 50.f); float V[2] = { Reach::Height(P), Reach::CreekDistance(P) }; fwrite(V, 4, 2, F); }
  fclose(F);
  return 0; }
'''

def main():
    os.makedirs(WORK, exist_ok=True)
    src, exe = os.path.join(WORK, 'layout.cpp'), os.path.join(WORK, 'layout.exe')
    with open(src, 'w', encoding='utf-8') as f: f.write(L.SHIM + L.block() + MAIN)
    cl, env = L.msvc()
    r = subprocess.run([cl, '/nologo', '/O2', '/EHsc', '/std:c++20', '/Fe' + exe, '/Fo' + WORK + '\\', src], env=env, capture_output=True, text=True, cwd=WORK)
    if r.returncode: sys.exit(r.stdout + r.stderr)
    subprocess.run([exe] + [os.path.join(WORK, n + '.bin') for n in ('places', 'ring', 'near')], check=True)
    json.dump(dict(kinds=L.kinds()), open(os.path.join(WORK, 'layout.json'), 'w'))
    print('VISTA layout: %d kinds' % len(L.kinds()))

if __name__ == '__main__': main()
