/**
 * Writes the original workshop pieces, part by part, for scripts/fitting_build.py to refit. From the repository's root:
 *   node --import tsx unreal/assets/fitting/export.mts
 * It runs the browser game's own builders with a recorder in place of the mesh builder, so no measurement is retyped.
 */
import { writeFileSync } from 'node:fs';
import { buildCrown } from '../../../apps/client/src/entities/seeker/crown.ts';
import { buildGuards } from '../../../apps/client/src/entities/seeker/guards.ts';
import { M } from '../../../apps/client/src/entities/seeker/palette.ts';
import { SKULL, onWrap } from '../../../apps/client/src/entities/seeker/head.ts';
import { ELBOW, FOREARM_X, WRIST, vambraceRadius } from '../../../apps/client/src/entities/seeker/gloves.ts';
import { B } from '../../../apps/client/src/entities/seeker/skeleton.ts';

const names = Object.keys(M) as (keyof typeof M)[];
const round = (v: number): number => Math.round(v * 1e6) / 1e6;
function record(build: (b: never) => void): unknown[] {
  const parts: unknown[] = [];
  const builder = {
    occlusionShift: 0,
    add(part: { pos: number[]; tri: number[]; mat: unknown[]; uv: number[]; open?: boolean }, skin: unknown, crease = 40) {
      const loose: number[] = [], bones = new Set<number>();
      for (let i = 0; i < part.pos.length; i += 3) {
        const w = typeof skin === 'number' ? [[skin, 1]] : (skin as (x: number, y: number, z: number) => number[][])(part.pos[i]!, part.pos[i + 1]!, part.pos[i + 2]!);
        // How far each point gives: half at a reed's or streamer's middle joint, all of it at the tip.
        loose.push(round(w.reduce((n, [b, k]) => n + (b === B.reed || b === B.tuftMid ? 0.5 * k! : b === B.reedTip || b === B.tuftTip ? k! : 0), 0)));
        for (const [b, k] of w) if (k! > 0) bones.add(b!);
      }
      parts.push({ pos: part.pos.map(round), tri: part.tri, uv: part.uv.map(round), mat: part.mat.map((m) => names.findIndex((n) => M[n] === m)), crease, loose, bones: [...bones], streamer: bones.has(B.tuftTip) || bones.has(B.tuftMid) });
      return builder;
    },
  };
  build(builder as never);
  return parts;
}
const wrap = Array.from({ length: 97 }, (_, i) => onWrap((i / 96) * Math.PI * 2, 0, 0));
const out = { surfaces: names.map((n) => ({ name: n, ...M[n] })), crown: record(buildCrown as never), guards: record(buildGuards as never), skull: SKULL, wrap, arm: { elbow: ELBOW, wrist: WRIST, x: FOREARM_X, top: vambraceRadius(ELBOW), bottom: vambraceRadius(WRIST) } };
writeFileSync(new URL('./source/parts.json', import.meta.url), JSON.stringify(out));
const count = (p: unknown[]): number => (p as { tri: number[] }[]).reduce((n, q) => n + q.tri.length / 3, 0);
console.log(`parts: crown ${out.crown.length} (${count(out.crown)} triangles), guards ${out.guards.length} (${count(out.guards)} triangles)`);
