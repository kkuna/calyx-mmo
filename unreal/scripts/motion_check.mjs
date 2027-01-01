// An approximate, offline check of the maul and staff motion. It is not the game: see "What this can tell" below.
//   node motion_check.mjs [files|poses|moves|chains|swaps|stances|running|breaks|all] [--only A,B] [--pictures DIR] [--source DIR]... [--strict]
// No dependencies and no Unreal or Blender. Works from unreal/scripts and from any folder below unreal/.
//   --source DIR   take the C++ files found there instead of the live ones in Calyx/Source/Calyx. Repeat it for more folders, the first one wins.
//   --pictures DIR also write pictures, in "poses", "stances", "breaks", "running" and "swaps": from the side and from the game's own camera distance.
//   --only A,B     only the blows or sequences whose name contains one of these.
//   "all" leaves out "poses" and takes half a minute on a desktop. It runs its parts in up to 8 processes.
//   --strict       end with exit code 1 when a limit is passed. Errors in the files always do.
// What this can tell
//   [file]   read from the C++ itself: pose tables, action times, weapon measurements, back mounts. These are facts about the source.
//   [solver] a copy by hand of FRoleLayer and of the parts of FCalyxAnimProxy::Shape that move her here, on her real skeleton, body and weapon meshes,
//            with the bind pose for the idle clip, a made-up stride for the run clips, and level ground. Approximate. When the C++ changes this copy must follow:
//            it compares a fingerprint of that code and says so when they part.
//   [game]   nothing here. Compiling, clips, slopes, clothing, other builds and the look in motion need the game.
import fs from "node:fs";
import path from "node:path";
import zlib from "node:zlib";
import crypto from "node:crypto";
import os from "node:os";
import { spawn } from "node:child_process";
import { fileURLToPath } from "node:url";
const ARG = process.argv.slice(2), OPT = { source: [] };
let PART = "all";
for (let i = 0; i < ARG.length; i++) {
  const a = ARG[i];
  if (a === "--source") OPT.source.push(path.resolve(ARG[++i]));
  else if (a === "--pictures") OPT.pictures = path.resolve(ARG[++i]);
  else if (a === "--only") OPT.only = ARG[++i].split(",");
  else if (a === "--strict") OPT.strict = true;
  else if (/^(files|poses|moves|chains|swaps|stances|running|breaks|all)$/.test(a)) PART = a;
  else {
    console.error(`Unknown argument ${a}. See the top of this file.`);
    process.exit(2);
  }
}
// "all" runs its parts side by side, each in a process of its own that leaves out the header and the summary.
const PARTIAL = process.env.MOTION_CHECK_PART === "1";
const OUT = OPT.pictures, want = OPT.only;
const ROOT = (() => {
  for (let d = path.dirname(fileURLToPath(import.meta.url)); ; d = path.dirname(d)) {
    if (fs.existsSync(path.join(d, "Calyx/Source/Calyx"))) return d;
    if (path.dirname(d) === d) {
      console.error("No Calyx/Source/Calyx above this script.");
      process.exit(2);
    }
  }
})();
const USED = {}, source = (n) => {
  for (const d of [...OPT.source, path.join(ROOT, "Calyx/Source/Calyx")]) {
    const f = path.join(d, n);
    if (fs.existsSync(f)) {
      USED[n] = path.relative(ROOT, f).replace(/\\/g, "/");
      return fs.readFileSync(f, "utf8").replace(/\r/g, "");
    }
  }
  console.error(`${n} not found`);
  process.exit(2);
};
const PROBLEMS = [], problem = (kind, text) => PROBLEMS.push([kind, text]);
// The skeleton and the weapon meshes come with the repository. Only the body mesh may be missing.
const input = (n) => {
  const f = path.join(ROOT, n);
  if (!fs.existsSync(f)) {
    console.error(`Missing input: ${n} (looked below ${ROOT})`);
    process.exit(2);
  }
  return fs.readFileSync(f);
};

// ---- maths, Unreal's conventions
const add = (a, b) => [a[0] + b[0], a[1] + b[1], a[2] + b[2]], sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]], mul = (a, s) => [a[0] * s, a[1] *
s, a[2] * s], dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]], len = (a) => Math.hypot(...a), unit = (a) => {
  const l = len(a);
  return l > 1e-9 ? mul(a, 1 / l) : [0, 0, 0];
}, dist = (a, b) => len(sub(a, b)), lerp = (a, b, t) => a + (b - a) * t, lerp3 = (a, b, t) => a.map((x, i) => lerp(x, b[i], t));
const clamp = (x, a, b) => Math.min(b, Math.max(a, x)), smooth = (a, b, x) => {
  const t = clamp((x - a) / (b - a), 0, 1);
  return t * t * (3 - 2 * t);
}, rad = Math.PI / 180;
const qm = (a, b) => [a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0], a[3] * b[2] + a[0] *
b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]];
const qi = (q) => [-q[0], -q[1], -q[2], q[3]], qr = (q, v) => {
  const t = mul(cross(q, v), 2);
  return add(add(v, mul(t, q[3])), cross(q, t));
}, qn = (q) => {
  const l = Math.hypot(...q);
  return q.map((x) => x / l);
}, ax = (a, r) => {
  const s = Math.sin(r / 2);
  return [a[0] * s, a[1] * s, a[2] * s, Math.cos(r / 2)];
};
const slerp = (a, b, t) => {
  let c = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
  const s = c < 0 ? -1 : 1;
  c *= s;
  let x = 1 - t, y = t;
  if (c < 0.9999) {
    const o = Math.acos(c), d = 1 / Math.sin(o);
    x = Math.sin((1 - t) * o) * d;
    y = Math.sin(t * o) * d;
  }
  return qn(a.map((v, i) => v * x + b[i] * y * s));
};
const between = (a, b) => {
  const w = 1 + dot(a, b);
  if (w > 1e-6) return qn([...cross(a, b), w]);
  return Math.abs(a[0]) > Math.abs(a[1]) ? qn([-a[2], 0, a[0], 0]) : qn([0, -a[2], a[1], 0]);
};
const fromAxes = (x, y, z) => {
  const m00 = x[0], m11 = y[1], m22 = z[2], t = m00 + m11 + m22;
  if (t > 0) {
    const s2 = 0.5 / Math.sqrt(t + 1);
    return qn([(y[2] - z[1]) * s2, (z[0] - x[2]) * s2, (x[1] - y[0]) * s2, 0.25 / s2]);
  }
  if (m00 > m11 && m00 > m22) {
    const s2 = 2 * Math.sqrt(1 + m00 - m11 - m22);
    return qn([0.25 * s2, (y[0] + x[1]) / s2, (z[0] + x[2]) / s2, (y[2] - z[1]) / s2]);
  }
  if (m11 > m22) {
    const s2 = 2 * Math.sqrt(1 + m11 - m00 - m22);
    return qn([(y[0] + x[1]) / s2, 0.25 * s2, (z[1] + y[2]) / s2, (z[0] - x[2]) / s2]);
  }
  const s = 2 * Math.sqrt(1 + m22 - m00 - m11);
  return qn([(z[0] + x[2]) / s, (z[1] + y[2]) / s, 0.25 * s, (x[1] - y[0]) / s]);
};
const fromXZ = (X, Z) => {
  const x = unit(X), y = unit(cross(Z, x));
  return fromAxes(x, y, cross(x, y));
}, fromZX = (Z, X) => {
  const z = unit(Z), y = unit(cross(z, X));
  return fromAxes(cross(y, z), y, z);
};
const Up = [0, 0, 1], Fwd = [0, 1, 0], Left = [1, 0, 0], ID = [0, 0, 0, 1], Yaw = (d) => ax(Up, d * rad), Pitch = (d) => ax(Left, d * rad), Roll = (d) => ax(
Fwd, d * rad), twist = (q, a) => {
  let r = 2 * Math.atan2(dot(q, a), q[3]);
  while (r > Math.PI) r -= 2 * Math.PI;
  while (r < -Math.PI) r += 2 * Math.PI;
  return r;
}, unwind = (r) => {
  while (r > Math.PI) r -= 2 * Math.PI;
  while (r < -Math.PI) r += 2 * Math.PI;
  return r;
};
const TF = (q, t) => ({ q, t }), tm = (a, b) => TF(qn(qm(b.q, a.q)), add(qr(b.q, a.t), b.t)), rel = (a, b) => {
  const i = qi(b.q);
  return TF(qn(qm(i, a.q)), qr(i, sub(a.t, b.t)));
}, tp = (T2, p) => add(qr(T2.q, p), T2.t), ptSeg = (p, a, b) => {
  const d = sub(b, a), t = clamp(dot(sub(p, a), d) / dot(d, d), 0, 1);
  return dist(p, add(a, mul(d, t)));
};

// ---- skeleton
const REF = JSON.parse(input("assets/seeker/source/manny_refpose.json")), J = Object.fromEntries(REF.map((b, i) => [b.name, i])), N = REF.length, RC = REF.
map((b) => TF(qn(b.q), b.t)), RL = REF.map((b, i) => b.parent < 0 ? RC[i] : rel(RC[i], RC[b.parent]));

// ---- tables
const cpp = source("CalyxRolePose.cpp"), hdr = source("CalyxRolePose.h"), anim = source("CalyxAnim.cpp"), clean = (s) => s.replace(/\/\/.*$/gm, "");
const CH = clean(hdr.match(/enum EChannel\s*\{([\s\S]*?)\bNum\b/)[1]).split(",").map((s) => s.trim()).filter(Boolean), C = Object.fromEntries(CH.map((n, i) => [
n, i])), NC = CH.length;
const On = (s, x = 60, y = -20, z = -45) => [1, s, 8, 34, -24, 0, 10, 0, 0, x, y, z], Off = (x, y, z, t, p, r, o, a = 70, b = -30, c = -50) => [0, 34,
x, y, z, t, p, r, o, a, b, c];
const keysText = clean(cpp.split("// >>> keys")[1].split("// <<< keys")[0]), FEET = {}, T = {};
const row = (s) => {
  const js = s.replace(/(\d)f\b/g, "$1").replace(/\{/g, "[").replace(/\}/g, "]").replace(/\b[A-Z]\w*\b/g, (m) => FEET[m] ? `FEET.${m}` : m);
  const v = Function("On", "Off", "FEET", `return [${js}].flat(3)`)(On, Off, FEET);
  if (v.length !== NC + 1 || v.some((x) => typeof x !== "number" || Number.isNaN(x))) throw Error(`row ${s.slice(0, 80)}: ${v.length}`);
  return { at: v[0], v: v.slice(1) };
};
for (const m of keysText.matchAll(/constexpr FFeet (\w+)\{([^}]*)\};/g)) FEET[m[1]] = m[2].split(",").map(parseFloat);
for (const m of keysText.matchAll(/const FRoleKey (\w+)(\[\])? = \{([\s\S]*?)\n?\};/g)) {
  T[m[1]] = m[2] ? m[3].trim().split(/\n/).map((l) => row(l.trim().replace(/^\{/, "").replace(/\},?$/, ""))) : row(m[3]);
}
const TRACK = {};
for (const m of cpp.split("// >>> tracks")[1].split("// <<< tracks")[0].matchAll(/CALYX_TRACK\((\w+), ([\d.]+)f, ([\d.]+)f\)/g)) {
  const K = T[m[1]];
  TRACK[m[1]] = { name: m[1], keys: K, through: +m[2], release: +m[3] };
  for (let i = 1; i < K.length; i++) if (K[i].at <= K[i - 1].at) throw Error(m[1]);
  if (K.at(-1).at !== 4) throw Error(m[1]);
}
const MOVE = Object.fromEntries([...source("CalyxWeaponData.cpp").split("constexpr FCalMove GMoves")[1].matchAll(/\.Action = ECalAction::(\w+)[\s\S]*?\.WindupSec = ([\d.]+)f[\s\S]*?\.RecoveryStartSec = ([\d.]+)f[\s\S]*?\.DurationSec = ([\d.]+)f/g)].
map((m) => [m[1], { w: +m[2], r: +m[3], d: +m[4] }]));
// Weapon measurements, and where each hangs on her back (bind pose, mesh space).
const FACT = {}, BACK = { Spear: [[16, -19, 92], [-0.42, 0, 0.9], [0, -1, 0]], Bow: [[-2, -22, 122], [0, -1, 0], [0.5, 0, 0.86]] }, QUIVER = {};
for (const m of source("SeekerImplementsComponent.cpp").split("FFacts Table[] = {")[1].split("};")[0].matchAll(/\{ TEXT\("(\w+)"\), (.*) \},/g)) {
  const v = [...m[2].matchAll(/FVector\(([^)]*)\)|(-?[\d.]+)f/g)].map((x) => x[1] ? x[1].split(",").map(Number) : +x[2]), k = m[1] === "Sling" ? "Puls\
e" : m[1];
  if (v.length !== 12 || v.flat().some(Number.isNaN)) throw Error(`weapon row ${m[1]}`);
  FACT[k] = { file: m[1], butt: v[6], least: v[7], most: v[9], strike: v[10], tip: { Maul: 98, Pulse: 96, Mender: 82 }[k] };
  BACK[k] = v.slice(0, 3);
  QUIVER[k] = v.slice(3, 6);
}
FACT.Spear = { file: "Spear", butt: -78, strike: [125, 0, 0], tip: 150 };
FACT.Bow = { file: "Bow", butt: -70, strike: [0, 0, 0], tip: 70 };
const DRAWS = /* @__PURE__ */ new Set(["Maul", "Pulse", "Mender"]);
const KIND = (a) => /^(Maul|Cleave|Whirl|Leap|Over)/.test(a) ? "Maul" : /^(Mender|Heal|Circle|Purge|Mark|Beacon)/.test(a) ? "Mender" : "Pulse";
const spring = (s, goal, w, dt, z = 1) => {
  const f = 1 + 2 * dt * w * z, h = dt * w * w, d = 1 / (f + dt * h), n = (f * s.x + dt * s.v + dt * h * goal) * d;
  s.v = (s.v + h * (goal - s.x)) * d;
  s.x = n;
}, S0 = () => ({ x: 0, v: 0 }), norm = (a) => {
  a %= 360;
  return a > 180 ? a - 360 : a <= -180 ? a + 360 : a;
};

// ---- FRoleLayer
const when = (m, k, at) => at <= 1 ? m.w * at : at <= 2 ? lerp(m.w, m.r, at - 1) : at <= 3 ? lerp(m.r, m.d, at - 2) : m.d + k.through * (at - 3);
function sample(m, k, t) {
  let i = 0;
  const K = k.keys, w = (j) => when(m, k, K[j].at);
  while (i < K.length - 2 && t > w(i + 1)) i++;
  const A = K[i].v, B = K[i + 1].v, P = i > 0 ? K[i - 1].v : null, N2 = i + 2 < K.length ? K[i + 2].v : null, ta = w(i), tb = w(i + 1), H = Math.max(tb -
  ta, 1e-3), h0 = P ? Math.max(ta - w(i - 1), 1e-3) : 1, h1 = N2 ? Math.max(w(i + 2) - tb, 1e-3) : 1, sl = (a, b, l0, l1) => {
    if (a * b <= 0) return 0;
    const w0 = 2 * l1 + l0, w1 = l1 + 2 * l0;
    return (w0 + w1) / (w0 / a + w1 / b);
  }, x = clamp((t - ta) / H, 0, 1), x2 = x * x, x3 = x2 * x;
  return A.map((a, c) => {
    const r = (B[c] - a) / H, sa = P ? sl((a - P[c]) / h0, r, h0, H) : 0, sb = N2 ? sl(r, (N2[c] - B[c]) / h1, H, h1) : 0;
    return (2 * x3 - 3 * x2 + 1) * a + (x3 - 2 * x2 + x) * H * sa + (3 * x2 - 2 * x3) * B[c] + (x3 - x2) * H * sb;
  });
}
const PAIR = { MaulSwing: "MaulBack", PulseBolt: "PulseFlick", MenderBolt: "MenderPush", Cleave: "CleaveBack" };
class Layer {
  constructor() {
    Object.assign(this, { pose: Array(NC).fill(0), weight: 0, turned: 0, kind: "Maul", act: null, fed: null, other: false, age: 0, fedAge: -1, hold: S0(),
    load: S0(), mend: S0(), cut: 1, fromW: 0, fromT: 0, sv: 0, breath: 0, turning: false, speed: Array(NC).fill(0), enter: 0, join: 0 });
  }
  begin(In, at) {
    const last = this.act;
    this.act = In.action;
    this.other = !!PAIR[this.act] && this.weight > 0.3 && (/^(MaulSwing|Cleave)$/.test(this.act) ? this.pose[C.STurn] > 45 : last === this.act && !this.
    other);
    const k = this.k = TRACK[this.other ? PAIR[this.act] : this.act], m = MOVE[this.act];
    this.enter = at;
    this.join = Math.max(when(m, k, k.keys[1].at), at + 0.06);
    this.J = sample(m, k, this.join);
    this.S = this.weight > 0.02 ? [...this.pose] : [...k.keys[0].v];
    if (Math.abs(this.S[C.STurn] - this.J[C.STurn]) > 150) {
      this.join = Math.max(this.join, when(m, k, 1));
      this.J = sample(m, k, this.join);
    }
    const nx = sample(m, k, this.join + 4e-3);
    const H = this.join - at;
    this.JV = nx.map((v, c) => (v - this.J[c]) / 4e-3);
    this.SV = this.S.map((s, c) => {
      const most = 2.5 * Math.abs(this.J[c] - s) + 3;
      return this.weight > 0.02 ? clamp(this.speed[c] * H, -most, most) / H : 0;
    });
    this.fromW = this.weight - 1;
    this.fromT = 0;
    this.hold = S0();
    this.load = S0();
    this.mend = S0();
    this.cut = 1;
  }
  blow(t) {
    const o = sample(MOVE[this.act], this.k, t);
    if (t >= this.join) return o;
    const spin = o[C.Spin], H = this.join - this.enter, x = clamp((t - this.enter) / H, 0, 1), x2 = x * x, x3 = x2 * x, r = o.map((_, c) => (2 * x3 - 3 *
    x2 + 1) * this.S[c] + (x3 - 2 * x2 + x) * H * this.SV[c] + (3 * x2 - 2 * x3) * this.J[c] + (x3 - x2) * H * this.JV[c]);
    r[C.Spin] = spin;
    const far = this.kind === "Maul" ? 28.9 * x3 * (1 - x) ** 2 * smooth(70, 150, Math.abs(this.J[C.STurn] - this.S[C.STurn])) * smooth(40, 90, Math.max(
    this.J[C.STurn], this.S[C.STurn])) : 0;
    r[C.RY] += 8 * far;
    r[C.SPitch] += 65 * far;
    r[C.Lean] -= 5 * far;
    return r;
  }
  step(In, dt) {
    const held = DRAWS.has(In.held);
    if (held && In.held !== this.kind && (this.weight <= 0.01 || (In.swap ?? -1) > 0.17)) {
      Object.assign(this, new Layer());
      this.kind = In.held;
    }
    const mine = held && In.held === this.kind, broken = !mine || (In.dodge ?? -1) >= 0 || (In.swap ?? -1) >= 0, known = mine && In.action && KIND(In.
    action) === this.kind, mend = known && In.action === "HealBeam" && !broken, blow = known && In.action !== "HealBeam", loading = mine && In.charging &&
    !broken, pace = clamp(In.pace ?? 1, 0.25, 4), fed = Math.max(In.age ?? 0, 0) * pace, was = [...this.pose], wasW = this.weight;
    if (blow && !broken && (In.action !== this.fed || fed + 0.02 < this.fedAge)) {
      this.begin(In, fed);
      this.age = fed;
    } else if (blow && In.age >= 0) this.age = fed;
    else this.age += dt * pace;
    const m = MOVE[this.act];
    if (this.act && (broken || !blow && this.age < m.d * 0.85 || (loading || mend) && this.age > m.r || this.cut < 1)) this.cut = Math.max(this.cut - dt *
    (broken ? 8 : 7), 0);
    this.fed = blow ? In.action : null;
    this.fedAge = blow ? fed : -1;
    let out, clip = 0, around = 0;
    if (this.act) {
      this.fromT += dt;
      out = this.blow(this.age);
      const rem = 1 - smooth(when(m, this.k, this.k.release), when(m, this.k, 4), this.age), fade = 1 - smooth(0, clamp(m.w * 0.6, 0.06, 0.1), this.fromT);
      clip = clamp(rem + this.fromW * fade, 0, 1) * smooth(0, 1, this.cut);
      around = out[C.Spin];
      if (rem <= 0 || this.cut <= 0) {
        this.act = null;
        clip = 0;
        around = 0;
      }
    }
    if (this.act === "Whirlwind" && this.cut >= 1) {
      if (this.turning && dt > 1e-4) this.sv = clamp((around - this.turned) / dt, -900, 900);
      this.turned = around;
      this.turning = true;
    } else {
      if (this.turning) {
        this.turning = false;
        this.turned = norm(this.turned);
        if (this.sv > 200 && this.turned > 75) this.turned -= 360;
      }
      const s = { x: this.turned, v: this.sv };
      spring(s, 0, 13, dt);
      this.turned = s.x;
      this.sv = s.v;
      if (Math.abs(this.turned) < 0.05 && Math.abs(this.sv) < 1) this.turned = this.sv = 0;
    }
    const ready2 = loading || mend ? 1 : mine && !broken ? clamp(In.aim ?? 0, 0, 1) : 0;
    spring(this.hold, ready2, loading || mend ? 24 : 12, dt);
    spring(this.load, loading ? smooth(0, 0.9, Math.max(In.charge ?? 0, 0.12)) : 0, loading ? 17 : 9, dt);
    spring(this.mend, mend ? 1 : 0, mend ? 17 : 9, dt);
    if (this.hold.x < 2e-3 && ready2 <= 0) this.hold = S0();
    const away = mine || (In.swap ?? -1) < 0 ? 1 : 1 - smooth(0, 0.17, In.swap), hp = clamp(this.hold.x, 0, 1) * (1 - clip) * away;
    clip *= away;
    this.weight = hp + clip;
    if (this.weight <= 0) {
      this.weight = 0;
      this.load = S0();
      this.mend = S0();
      this.speed.fill(0);
      return;
    }
    const calm = T[this.kind + "Ready"].v, most = { Maul: T.MaulRaised, Pulse: T.PulseSlung, Mender: T.MenderMend }[this.kind].v, full = clamp(this.kind ===
    "Mender" ? this.mend.x : this.load.x, 0, 1), rest = calm.map((v, c) => lerp(v, most[c], full));
    this.breath += dt;
    const b = this.breath;
    rest[C.RZ] += 0.7 * Math.sin(b * 2.2);
    rest[C.SPitch] += (this.kind === "Maul" ? 0.8 : 1.4) * Math.sin(b * 1.1);
    rest[C.Lean] += 0.6 * Math.sin(b * 2.2 - 0.6);
    rest[C.LZ] += 1.2 * Math.sin(b * 1.7) * (1 + this.mend.x);
    this.pose = rest.map((r, c) => (r * hp + (clip > 0 ? out[c] * clip : 0)) / this.weight);
    if (this.act === "Whirlwind") this.pose[C.FRZ] *= Math.sin(this.turned * rad) ** 2;
    if (wasW > 0.02 && dt > 1e-4) {
      this.speed = this.speed.map((v, c) => lerp(v, (this.pose[c] - was[c]) / dt, 0.6));
    } else this.speed.fill(0);
  }
}

// ---- FCalyxAnimProxy, as far as it matters here
class Seeker {
  constructor(held = "Maul") {
    this.role = new Layer();
    this.role.kind = held;
    this.feet = [0, 1].map(() => ({ lock: false, armed: true, pos: [0, 0, 0], ox: S0(), oy: S0(), lift: S0(), ground: S0(), since: 1 }));
    this.first = true;
    this.drop = S0();
    this.steps = [0, 0];
    this.at = [0, 0, 0];
    this.move = S0();
    this.phase = 0;
    this.leg = S0();
    this.crouch = S0();
    this.tip = S0();
    this.leanX = S0();
    this.leanY = S0();
    this.was = [0, 0, 0];
    this.lead = 0;
    this.way = [0, 1, 0];
  }
  set(i, T2) {
    const p = REF[i].parent;
    this.P[i] = p < 0 ? T2 : rel(T2, this.CS[p]);
    this.CS[i] = T2;
  }
  solve(f = 0) {
    for (let i = f; i < N; i++) {
      const p = REF[i].parent;
      this.CS[i] = p < 0 ? this.P[i] : tm(this.P[i], this.CS[p]);
    }
  }
  turn(i, q) {
    const T2 = this.CS[i];
    this.set(i, TF(qn(qm(q, T2.q)), T2.t));
    this.solve(i + 1);
  }
  limb(a, b, c, hint, goal, end) {
    const A = this.CS[a], B = this.CS[b], E = this.CS[c], l1 = dist(A.t, B.t), l2 = dist(B.t, E.t), D2 = sub(goal, A.t), L = len(D2), d = unit(D2);
    let n = cross(d, sub(hint, A.t)), bend = unit(sub(sub(hint, A.t), mul(d, dot(sub(hint, A.t), d)))), K, G = goal;
    this.degenerate = Math.min(this.degenerate ?? 9, len(unit(n)) ? len(n) / Math.max(len(sub(hint, A.t)), 1e-6) : 0);
    if (L >= l1 + l2) {
      G = add(A.t, mul(d, l1 + l2));
      K = add(A.t, mul(d, l1));
    } else {
      const c0 = clamp((l1 * l1 + L * L - l2 * l2) / (2 * l1 * L), -1, 1);
      K = add(add(A.t, mul(d, l1 * c0)), mul(bend, l1 * Math.sqrt(1 - c0 * c0)));
    }
    const qa = qn(qm(between(unit(sub(B.t, A.t)), unit(sub(K, A.t))), A.q)), qb = qn(qm(between(unit(sub(E.t, B.t)), unit(sub(G, K))), B.q));
    this.set(a, TF(qa, A.t));
    this.set(b, TF(qb, K));
    this.set(c, TF(end ?? E.q, G));
    this.solve(a + 1);
  }
  rot(s, thumb, fingers) {
    return s ? fromZX(thumb, mul(fingers, -1)) : fromZX(mul(thumb, -1), fingers);
  }
  grip(s, q) {
    const m = s ? 1 : -1;
    return qr(q, [-8.5 * m, 3 * m, 0]);
  }
  palm(s) {
    const h = this.CS[J[s ? "hand_r" : "hand_l"]];
    return add(h.t, this.grip(s, h.q));
  }
  strike(s, palm, rot, pole, W, slack = 0) {
    if (W < 0.01) return;
    (this.inline ??= {})[s] = () => {
      const r = this.CS[J[s ? "upperarm_r" : "upperarm_l"]].t;
      return [dot(unit(sub(palm, r)), unit(pole)).toFixed(2), dist(r, this.CS[J[s ? "hand_r" : "hand_l"]].t).toFixed(1), palm.map((x) => +x.toFixed(0)),
      unit(pole).map((x) => +x.toFixed(2)), W.toFixed(2)];
    };
    const e = s ? "_r" : "_l", bl = J["clavicle" + e], A = ["upperarm", "lowerarm", "hand"].map((n) => J[n + e]), CS = this.CS;
    {
      const out = unit(sub(CS[A[0]].t, CS[bl].t)), to = unit(sub(palm, CS[A[0]].t));
      this.turn(bl, slerp(ID, between(out, unit(add(out, mul(to, 0.25)))), W));
    }
    const root = CS[A[0]].t, p = unit(pole);
    if (slack) {
      const l1 = dist(root, CS[A[1]].t), l2 = dist(CS[A[1]].t, CS[A[2]].t), w = sub(palm, this.grip(s, rot)), line = unit(sub(w, root)), L = clamp(dist(
      w, root), 5, l1 + l2), x = (l1 * l1 + L * L - l2 * l2) / (2 * L), fore = sub(w, add(add(root, mul(line, x)), mul(unit(sub(p, mul(line, dot(p, line)))),
      Math.sqrt(Math.max(l1 * l1 - x * x, 0))))), f = qr(rot, [s ? -1 : 1, 0, 0]), ac = qr(rot, [0, 1, 0]);
      rot = qm(ax(ac, clamp(Math.atan2(dot(cross(f, fore), ac), dot(f, fore)) / rad, -slack, slack) * rad), rot);
    }
    const was = CS[A[2]], end = slerp(was.q, rot, W), goal = lerp3(was.t, sub(palm, this.grip(s, rot)), W);
    this.limb(...A, lerp3(CS[A[1]].t, add(root, mul(p, 45)), W), goal, end);
    (this.miss ??= {})[s] = Math.max(0, dist(CS[A[2]].t, goal));
    const B = A.map((i) => ({ ...CS[i] })), R0 = A.map((i) => RC[i]), hinge = unit(cross(sub(R0[1].t, R0[0].t), sub(R0[2].t, R0[1].t))), bend = unit(cross(
    p, sub(B[2].t, B[0].t)));
    for (let j = 0; j < 2; j++) {
      const a = unit(sub(B[j + 1].t, B[j].t)), is = qr(qm(B[j].q, qi(R0[j].q)), hinge);
      B[j].q = qn(qm(ax(a, Math.atan2(dot(cross(is, bend), a), dot(is, bend) - dot(is, a) * dot(bend, a)) * W), B[j].q));
    }
    A.forEach((i, j) => this.set(i, B[j]));
    this.solve(A[0] + 1);
    const sh = qm(CS[bl].q, qi(RC[bl].q)), since = B.map((b, j) => qm(b.q, qi(R0[j].q))), up = unit(sub(B[1].t, B[0].t)), lo = unit(sub(B[2].t, B[1].t)),
    as = twist(qm(since[0], qi(sh)), up), mid = s ? -Math.PI / 2 : Math.PI / 2, aw = mid + unwind(twist(qm(since[2], qi(since[1])), lo) - mid);
    (this.wrist ??= {})[s] = { bend: Math.acos(clamp(dot(qr(CS[A[2]].q, [s ? -1 : 1, 0, 0]), lo), -1, 1)) / rad, twist: aw / rad };
    for (const [n, a, g] of [["upperarm_twist_01", up, -0.66 * as], ["upperarm_twist_02", up, -0.33 * as], ["lowerarm_twist_02", lo, 0.34 * aw], ["low\
erarm_twist_01", lo, 0.69 * aw]]) {
      const i = J[n + e], T2 = tm(RL[i], CS[REF[i].parent]);
      T2.q = slerp(CS[i].q, qm(ax(a, g), T2.q), W);
      this.set(i, T2);
    }
    this.solve(A[0] + 1);
  }
  step(In, dt) {
    this.role.step(In, dt);
    const L = this.role, K = L.pose, W = Math.min(L.weight, 1), at = (i) => [K[i], K[i + 1], K[i + 2]], pitch = In.pitch ?? 0;
    this.P = RL.map((t) => ({ ...t }));
    this.CS = [];
    this.degenerate = 9;
    this.miss = {};
    this.wrist = {};
    this.solve();
    this.turn(J.upperarm_l, Roll(25));
    this.turn(J.upperarm_r, Roll(-25));
    // the whole body turns in a whirlwind, and planted feet stay in the world
    const world = Yaw(-L.turned), vel = In.vel ?? [0, 0, 0], speed = len(vel), inBody = (v) => qr(qi(world), v), D2 = In.dodge ?? -1;
    // A dodge, and a stride made up from the clips' measured length: the foot goes straight back under her, then swings through with a bent knee.
    if (D2 >= 0 && !(this.lastD >= 0)) {
      this.way = speed > 1 ? unit(vel) : [0, -1, 0];
      const d = inBody(this.way);
      this.lead = Math.abs(d[0]) > 0.35 ? d[0] > 0 ? 0 : 1 : (this.phase + 0.1) % 1 >= 0.5 ? 0 : 1;
    }
    this.lastD = D2;
    spring(this.tip, D2 < 0 ? 0 : D2 < 0.2 ? 1.5 : D2 < 0.38 ? -0.6 : 0, 20, dt);
    spring(this.leg, D2 >= 0 && D2 < 0.22 ? 1 : 0, 26, dt);
    spring(this.crouch, D2 >= 0 && D2 < 0.27 ? 1 : 0, 22, dt, 0.85);
    const dodging = clamp(this.leg.x, 0, 1), crouched = Math.max(this.crouch.x, 0), to = inBody(this.way);
    const wantMove = Math.max(clamp(speed / 220, 0, 1), dodging);
    spring(this.move, wantMove, wantMove > this.move.x ? 28 : 18, dt);
    const mw = clamp(this.move.x, 0, 1);
    let acc = dt > 1e-4 ? mul(sub(vel, this.was), 1 / (dt * 3800)) : [0, 0, 0];
    this.was = [...vel];
    if (len(acc) > 1.2) acc = mul(unit(acc), 1.2);
    acc = mul(acc, D2 >= 0 ? 0.3 : 1);
    spring(this.leanX, acc[0], 21, dt);
    spring(this.leanY, acc[1], 21, dt);
    const lean = add(inBody([this.leanX.x, this.leanY.x, 0]), mul(to, this.tip.x)), amount = len(lean), tilt = (d) => amount > 0.01 ? ax(mul(cross(Up,
    lean), 1 / amount), amount * d * rad) : ID;
    const scale = clamp((Math.max(speed, 1) / 550) ** 0.4, 0.5, 1.2), stride = 318 * scale;
    if (speed > 15) this.dir8 = unit(inBody(vel));
    const dir8 = this.dir8 ?? Fwd;
    this.phase += speed / Math.max(stride, 100) * dt;
    this.at = add(this.at, mul(vel, dt));
    const at8 = (s) => {
      const p = ((this.phase + (s ? 0.5 : 0) + 0.5) % 1 + 1) % 1 - 0.5;
      if (Math.abs(p) < 0.13) return [-p * stride, 0, p];
      const k = ((p < 0 ? p + 1 : p) - 0.13) / 0.74;
      return [lerp(-0.13, 0.13, smooth(0, 1, k)) * stride, 26 * Math.sin(Math.PI * k ** 0.8), p];
    };
    const leg = ["_l", "_r"].map((e) => ["thigh", "calf", "foot", "ball"].map((n) => J[n + e])), CS = this.CS, ball = [], ankle = [], foot = [], stand = W *
    (1 - dodging) * lerp((1 - mw) ** 2, 1, clamp(K[C.Legs], 0, 1));
    this.stand = stand;
    for (let s = 0; s < 2; s++) {
      const c = s ? C.FRX : C.FLX;
      ball[s] = [...CS[leg[s][3]].t];
      ankle[s] = sub(CS[leg[s][2]].t, ball[s]);
      foot[s] = CS[leg[s][2]].q;
      if (mw > 1e-3) {
        const [u, z] = at8(s);
        ball[s] = lerp3(ball[s], [(s ? -9 : 9) + dir8[0] * u, dir8[1] * u + 2, z], mw);
      }
      if (dodging > 1e-3) {
        const ld = s === this.lead, g = add(add([0, 0, ld ? 8 * Math.sin(Math.PI * clamp(D2 / 0.28, 0, 1)) : 12], mul(to, ld ? 34 : -38)), [s ? -9 : 9,
        0, 0]);
        ball[s] = lerp3(ball[s], g, dodging);
        const pt = Pitch(ld ? 6 * dodging : -32 * dodging);
        ankle[s] = qr(pt, ankle[s]);
        foot[s] = qm(pt, foot[s]);
      }
      if (stand > 1e-3) {
        ball[s] = lerp3(ball[s], add(at(c), [0, 0, 0.8]), stand);
        const was = foot[s];
        foot[s] = slerp(was, qm(qm(Yaw(K[c + 3]), Pitch(-K[c + 4])), RC[leg[s][2]].q), stand);
        ankle[s] = qr(qm(foot[s], qi(was)), ankle[s]);
      }
    }
    const pel = J.pelvis, lift = (dz) => {
      this.set(pel, TF(CS[pel].q, add(CS[pel].t, [0, 0, dz])));
      this.solve(pel + 1);
    };
    const mine = W * Math.max(1 - 0.55 * mw, clamp(K[C.Legs], 0, 1));
    this.set(pel, TF(qm(qm(Yaw(K[C.HipTurn] * mine), Pitch(K[C.HipPitch] * mine)), qm(tilt(13 * 0.45), CS[pel].q)), add(add(CS[pel].t, add(mul(lean, 7),
    [0, 0, -amount * 2.5 - 20 * crouched - 3 * mw])), mul(at(C.HipX), mine))));
    this.solve(pel + 1);
    const goal = [], LL = [], turnedFoot = [];
    for (let s = 0; s < 2; s++) {
      const F2 = this.feet[s], O = this.feet[1 - s], hip = CS[leg[s][0]].t;
      LL[s] = dist(hip, CS[leg[s][1]].t) + dist(CS[leg[s][1]].t, CS[leg[s][2]].t);
      F2.since += dt;
      const still = mw < 0.25 || stand > 0.5, ph = at8(s)[2], may = !(stand > 0.5 && K[s ? C.FRZ : C.FLZ] > 3) && !(D2 >= 0.07 && D2 < 0.26), plant = may &&
      (still || ph > -0.115 && ph < 0.15), off = Math.hypot(F2.ox.x, F2.oy.x);
      if (!plant || off < 6 && F2.since > 0.12) F2.armed = true;
      if (this.first) {
        F2.ox = S0();
        F2.oy = S0();
        F2.lock = false;
        F2.armed = true;
      }
      const toW = (v) => add(qr(world, v), this.at), toM = (v) => qr(qi(world), sub(v, this.at));
      if (!F2.lock && plant && F2.armed && (!still || off < 2)) {
        F2.lock = true;
        F2.pos = toW(add(ball[s], [F2.ox.x, F2.oy.x, 0]));
      }
      if (F2.lock) {
        const d = sub(toM(F2.pos), ball[s]), f = add(add(ball[s], [d[0], d[1], 0]), ankle[s]), reach2 = (0.985 * LL[s]) ** 2 - Math.max(hip[2] - 4 - f[2],
        0) ** 2, far = Math.hypot(d[0], d[1]), tooFar = (f[0] - hip[0]) ** 2 + (f[1] - hip[1]) ** 2 > Math.max(reach2, 0);
        if (!plant || tooFar || (still ? far > 16 && (O.lock || far > 45) : far > 32)) {
          F2.lock = F2.armed = false;
          F2.since = 0;
          this.steps[s]++;
        } else {
          if (dt > 1e-4) {
            F2.ox.v = clamp((d[0] - F2.ox.x) / dt, -700, 700);
            F2.oy.v = clamp((d[1] - F2.oy.x) / dt, -700, 700);
          }
          F2.ox.x = d[0];
          F2.oy.x = d[1];
        }
      }
      if (!F2.lock) {
        const w = still ? lerp(12, 25, stand) : 22;
        spring(F2.ox, 0, w, dt);
        spring(F2.oy, 0, w, dt);
      }
      const gap = Math.hypot(F2.ox.x, F2.oy.x);
      spring(F2.lift, F2.lock ? 0 : clamp(gap * 0.35, 0, 10) * (1 - clamp(ball[s][2] / 12, 0, 1)), 35, dt);
      spring(F2.ground, F2.lock ? 1 : 0, 45, dt);
      goal[s] = add([ball[s][0] + F2.ox.x, ball[s][1] + F2.oy.x, lerp(ball[s][2], Math.min(ball[s][2], 0.5), clamp(F2.ground.x, 0, 1)) + Math.max(F2.lift.
      x, 0)], ankle[s]);
    }
    {
      let need = 0;
      for (let s = 0; s < 2; s++) if (this.feet[s].lock) {
        const hip = CS[leg[s][0]].t, A = goal[s];
        need = Math.max(need, hip[2] - A[2] - Math.sqrt(Math.max((0.98 * LL[s]) ** 2 - (A[0] - hip[0]) ** 2 - (A[1] - hip[1]) ** 2, 0)));
      }
      need = Math.min(need, 4 + 6 * W + 6 * stand);
      spring(this.drop, need, need > this.drop.x ? 60 : 14, dt);
      lift(-this.drop.x);
    }
    this.legMiss = [0, 0];
    for (let s = 0; s < 2; s++) {
      const hip = CS[leg[s][0]].t;
      if (!this.feet[s].lock) {
        const to2 = sub(goal[s], hip), l = len(to2), so = 0.95 * LL[s], ro = 0.045 * LL[s];
        if (l > so) goal[s] = add(hip, mul(to2, (so + ro * (1 - Math.exp(-(l - so) / ro))) / l));
      }
      this.limb(leg[s][0], leg[s][1], leg[s][2], lerp3(add(CS[leg[s][1]].t, [0, 12, 0]), add(mul(add(hip, goal[s]), 0.5), qr(Yaw(K[s ? C.FRTurn : C.FLTurn]),
      [s ? -6 : 6, 40, 20])), Math.min(stand * 2, 1)), goal[s], foot[s]);
      this.legMiss[s] = dist(CS[leg[s][2]].t, goal[s]);
      const i = leg[s][3];
      if (stand > 1e-3) this.set(i, TF(slerp(CS[i].q, qm(Yaw(K[s ? C.FRTurn : C.FLTurn]), RC[i].q), stand), CS[i].t));
    }
    // back and head
    const ch = J.spine_05;
    if (amount > 0.01 || crouched > 1e-3) for (let n = 1; n < 6; n++) this.turn(J[`spine_0${n}`], qm(Pitch(-13 * crouched * (1 - 0.6 * (In.aim ?? 0)) /
    5), tilt(13 * 0.55 / 5)));
    if (W > 0) {
      const was = qm(CS[ch].q, qi(RC[ch].q)), f = qr(was, Fwd), tn = clamp(K[C.Turn] - Math.atan2(-f[0], f[1]) / rad, -110, 110) * W, bk = (K[C.Lean] +
      pitch * 0.5 * K[C.Follow] * (1 - (In.aim ?? 0))) * W;
      [0.12, 0.16, 0.2, 0.24, 0.28].forEach((sh, n) => this.turn(J[`spine_0${n + 1}`], qm(qm(Yaw(tn * sh), Pitch(bk / 5)), Roll(K[C.Tilt] * W / 5))));
      const look = qm(Pitch(pitch * 0.5 + K[C.Nod]), RC[J.head].q);
      this.turn(J.neck_01, slerp(ID, qm(look, qi(CS[J.head].q)), 0.45 * W));
      this.turn(J.head, slerp(ID, qm(look, qi(CS[J.head].q)), 0.9 * W));
    }
    // the weapon and the two hands
    const bob = sub(CS[ch].t, [-1, -5, 138]), sh2 = add(CS[ch].t, [0, -2, 3]), sw = In.swap ?? -1, before = sw >= 0 && sw <= 0.17, trade = sw >= 0, over = !trade ?
    0 : before ? smooth(0, 0.17, sw) : 1 - smooth(0.17, 0.45, sw), inHand = trade && before ? In.stowed : In.held, F = FACT[inHand];
    const OS = [add(bob, [17, -17, 150]), add(bob, [-20, -14, 166])];
    const grasp = (s, palm2, shaft, poleAt) => {
      const A = ["upperarm", "lowerarm", "hand"].map((n) => CS[J[n + (s ? "_r" : "_l")]].t), root = A[0], pole = unit(poleAt), l1 = dist(root, A[1]), l2 = dist(
      A[1], A[2]), us = [0, 0.6, -0.8];
      let fore = unit(sub(palm2, root)), rot;
      for (let n = 0; n < 3; n++) {
        const fi = add(sub(fore, mul(shaft, dot(fore, shaft))), mul(sub(us, mul(shaft, dot(us, shaft))), 0.25));
        rot = this.rot(s, shaft, unit(fi));
        const wr = sub(palm2, this.grip(s, rot)), line = unit(sub(wr, root)), L2 = clamp(dist(wr, root), 5, l1 + l2), x = (l1 * l1 + L2 * L2 - l2 * l2) /
        (2 * L2), el = add(add(root, mul(line, x)), mul(unit(sub(pole, mul(line, dot(pole, line)))), Math.sqrt(Math.max(l1 * l1 - x * x, 0))));
        fore = unit(add(fore, unit(sub(wr, el))));
      }
      return rot;
    };
    const swapW = trade ? Math.sin(clamp(sw / 0.42, 0, 1) * Math.PI) : 0, back = (w) => {
      const B = (In.held === "Bow" || In.stowed === "Bow" ? QUIVER[w] : null) ?? BACK[w];
      return tm(rel(TF(fromXZ(B[1], B[2]), B[0]), RC[ch]), CS[ch]);
    };
    const reach = (s, palm2, rot, w) => {
      if (w < 0.01) return;
      const e = ["upperarm", "lowerarm", "hand"].map((n) => J[n + (s ? "_r" : "_l")]), was = CS[e[2]];
      this.limb(...e, lerp3(CS[e[1]].t, add(CS[e[0]].t, [s ? -26 : 26, -14, -34]), w), lerp3(was.t, sub(palm2, this.grip(s, rot)), w), slerp(was.q, rot,
      w));
    };
    // Bow and a long weapon: the left hand brings the bow over her left shoulder, as the right one does with the weapon.
    const bowSwap = trade && (In.held === "Bow" || In.stowed === "Bow"), front = (In.aim ?? 0) * (1 - over), aimQ = Pitch(pitch * 0.95);
    if (bowSwap && (In.held === "Bow" || before)) reach(0, add(add(bob, [-3, 0, 148]), mul(qr(aimQ, Fwd), 60)), this.rot(0, qr(aimQ, Up), qr(aimQ, Fwd)),
    front);
    const bowHand = () => {
      if (!bowSwap) return;
      const pole = lerp3([26, -14, -34], [60, 25, 30], over), to2 = add(add(bob, [20, -14, 166]), mul([2, 26, 8], 4 * (1 - over)));
      this.strike(0, to2, grasp(0, to2, Up, pole), pole, over, 35);
      if (inHand !== "Bow") return;
      const q = CS[J.hand_l].q, hang = fromZX(mul(qr(q, Up), -1), qr(q, Left)), b = back("Bow");
      this.weapon = TF(slerp(slerp(hang, fromXZ(qr(aimQ, Fwd), qr(aimQ, Up)), front), b.q, over), lerp3(this.palm(0), b.t, over));
    };
    if (inHand === "Bow") {
      if (trade) this.strike(1, add(OS[1], mul([-2, 26, 8], 4 * (1 - over))), grasp(1, OS[1], Up, [-60, 25, 30]), [-60, 25, 30], over, 35);
      this.weapon = TF(ID, this.palm(0));
      bowHand();
      this.short = this.pushed = 0;
      this.offShaft = 0;
      this.fact = F;
      this.inHand = inHand;
      this.first = false;
      this.world = world;
      return this;
    }
    if (!DRAWS.has(inHand)) {
      const d = unit([0.1, 0.95, 0.3]), e = ["upperarm_r", "lowerarm_r", "hand_r"].map((n) => J[n]), q = this.rot(1, d, [0, 0, -1]), p = add([-29, 4, 92],
      mul(bob, 0.6));
      this.limb(...e, add(CS[e[0]].t, [-26, -14, -34]), sub(p, this.grip(1, q)), q);
      if (trade) this.strike(1, add(OS[1], mul([-2, 26, 8], 4 * (1 - over))), grasp(1, OS[1], Up, [-60, 25, 30]), [-60, 25, 30], over, 35);
      const b = back("Spear"), h = fromXZ(d, Up);
      this.weapon = TF(slerp(h, b.q, over), lerp3(this.palm(1), b.t, over));
      this.short = this.pushed = this.offShaft = 0;
      this.fact = F;
      this.inHand = inHand;
      this.first = false;
      this.world = world;
      return this;
    }
    const along = (t, r) => qr(qm(Yaw(t), Pitch(r)), Fwd), ca = T[inHand + "Carry"].v, mix = (i) => lerp(ca[i], K[i], W), mix3 = (i) => [0, 1, 2].map(
    (j) => lerp(ca[i + j], K[i + j], W)), home = 1 - over, trunk = qm(CS[ch].q, qi(RC[ch].q)), frame = slerp(slerp(ID, trunk, 0.6), Pitch(pitch * 0.95 *
    K[C.Follow]), W);
    let dir = qr(frame, along(mix(C.STurn), mix(C.SPitch))), palm = add(sh2, qr(frame, mix3(C.RX)));
    palm = add(palm, mul(sub(this.palm(1), [-24, 6, 88]), 0.3 * (1 - W) * (1 - ca[C.Two])));
    const meant = palm, aimed = dir;
    const body2 = [[pel, ch, 15, 14.5], [leg[1][0], leg[1][1], 11, 8], [leg[0][0], leg[0][1], 11, 8], [leg[1][1], leg[1][2], 8, 6], [leg[0][1], leg[0][2],
    8, 6], [leg[1][2], leg[1][3], 5, 4], [leg[0][2], leg[0][3], 5, 4]].map(([a, b, r, q]) => [CS[a].t, sub(CS[b].t, CS[a].t), r + 3, q + 3]);
    const ahead = unit([qr(trunk, Fwd)[0], qr(trunk, Fwd)[1], 0]);
    for (let pass = 0; pass < 2; pass++) for (const [A, AB, RA, RB] of body2) {
      let way = [0, 0, 0], lever = 0, sum = 0;
      for (let n = 0; n <= 8; n++) {
        const l = lerp(F.butt, 20, n / 8), p = add(palm, mul(dir, l)), t = clamp(dot(sub(p, A), AB) / dot(AB, AB), 0, 1), v0 = sub(p, add(A, mul(AB, t))),
        fr = dot(v0, ahead) - 3, v = add(v0, mul(ahead, (Math.sqrt(fr * fr + 9) - fr) / 2)), far = Math.max(len(v), 1e-3), deep = lerp(RA, RB, t) - far,
        d = (deep + Math.sqrt(deep * deep + 4)) / 2, w = d ** 4;
        way = add(way, mul(v, d * w / far));
        lever += l * w;
        sum += w;
      }
      if (sum < 1e-9) continue;
      way = mul(way, home / sum);
      lever /= sum;
      const give = 900 / (900 + lever * lever);
      palm = add(palm, mul(way, give));
      dir = unit(add(dir, mul(way, lever / (900 + lever * lever))));
    }
    {
      const w = 200, f = (st, v) => v.map((x, i) => {
        if (this.first) {
          st[i].x = x;
          st[i].v = 0;
        } else spring(st[i], x, w, dt);
        return st[i].x;
      });
      this.push ??= [S0(), S0(), S0()];
      this.tilted ??= [S0(), S0(), S0()];
      palm = add(meant, f(this.push, sub(palm, meant)));
      dir = unit(add(aimed, f(this.tilted, sub(dir, aimed))));
    }
    this.gave = dist(palm, meant);
    let face = qr(frame, along(mix(C.FTurn), mix(C.FPitch)));
    this.faceOff = Math.asin(clamp(dot(face, dir), -1, 1)) / rad;
    face = sub(face, mul(dir, dot(face, dir)));
    face = len(face) > 1e-4 ? unit(face) : [0, 0, -1];
    const lowest = Math.min(dir[2] * F.butt, dir[2] * F.strike[0] - face[2] * F.strike[2]);
    this.pushed = Math.max(0.5 - palm[2] - lowest, 0);
    palm[2] += this.pushed;
    const rp = lerp3(mix3(C.RPX), [-60, 25, 30], over);
    const rt = lerp3(palm, add(OS[1], mul([-2, 26, 8], 4 * home)), over);
    this.strike(1, rt, grasp(1, rt, unit(lerp3(dir, Up, over)), rp), rp, 1, 35);
    const fist = this.palm(1), two = clamp(mix(C.Two), 0, 1), much = lerp(ca[C.Two], 1, W) * (1 - smooth(0, 0.5, over));
    this.short = 0;
    if (much > 0.01) {
      const pole = mix3(C.LPX), root = CS[J.upperarm_l].t, want2 = clamp(mix(C.Slide), F.least, F.most);
      let sl = want2;
      const on = grasp(0, add(fist, mul(dir, sl)), dir, pole), from = sub(sub(fist, this.grip(0, on)), root), al = dist(root, CS[J.lowerarm_l].t) + dist(
      CS[J.lowerarm_l].t, CS[J.hand_l].t), near = dot(from, dir), spare = Math.max(near * near - dot(from, from) + (0.985 * al) ** 2, 0), room = spare /
      Math.sqrt(spare + 100);
      {
        const most = room - near;
        sl = clamp(Math.max((sl + most - Math.hypot(sl - most, 3)) / 2, -near - room), F.least, F.most);
      }
      this.short = (want2 - sl) * two;
      const h = qm(qm(frame, Yaw(mix(C.LTurn))), Pitch(mix(C.LPitch))), loose = this.rot(0, qr(qm(h, Roll(mix(C.LRoll))), Up), qr(h, Fwd));
      this.strike(0, lerp3(add(sh2, qr(frame, mix3(C.LX))), add(fist, mul(dir, sl)), two), slerp(loose, on, two), pole, much, 35 * two);
      this.slide = sl;
    }
    this.two = two * much;
    this.dir = dir;
    this.face = face;
    const held = TF(fromXZ(dir, mul(face, -1)), fist);
    this.offShaft = two > 0.99 && much > 0.99 ? len(cross(sub(this.palm(0), fist), dir)) : 0;
    if (trade) {
      const b = back(inHand);
      this.weapon = TF(slerp(held.q, b.q, over), lerp3(fist, b.t, over));
    } else this.weapon = held;
    bowHand();
    this.fact = F;
    this.inHand = inHand;
    this.first = false;
    this.world = world;
    return this;
  }
}

// ---- meshes
function npz(file) {
  const b = fs.readFileSync(file), o = {};
  let e = b.lastIndexOf(Buffer.from("PK"));
  let p = b.readUInt32LE(e + 16), n = b.readUInt16LE(e + 10);
  for (; n--; ) {
    const m = b.readUInt16LE(p + 10), cs = b.readUInt32LE(p + 20), nl = b.readUInt16LE(p + 28), xl = b.readUInt16LE(p + 30), cl = b.readUInt16LE(p + 32),
    lo = b.readUInt32LE(p + 42), name = b.toString("latin1", p + 46, p + 46 + nl);
    const d = lo + 30 + b.readUInt16LE(lo + 26) + b.readUInt16LE(lo + 28);
    let r = b.subarray(d, d + cs);
    if (m) r = zlib.inflateRawSync(r);
    const hl = r.readUInt16LE(8), t = r.toString("latin1", 10, 10 + hl).match(/'descr': '([^']+)'/)[1], c = r.subarray(10 + hl), ab = c.buffer.slice(c.
    byteOffset, c.byteOffset + c.length);
    o[name.slice(0, -4)] = t === "<f4" ? new Float32Array(ab) : t === "<i4" ? new Int32Array(ab) : t === "|u1" ? new Uint8Array(ab) : ab;
    p += 46 + nl + xl + cl;
  }
  return o;
}
// Git-ignored: without it there are only capsules and no pictures
const BODY = `${ROOT}/assets/outfit/source/body.npz`, body = fs.existsSync(BODY) ? (() => {
  const z = npz(BODY), n = z.P.length / 3;
  return { P: z.P, F: z.F, W: Array.from({ length: n }, (_, i) => [0, 1, 2, 3].map((k) => [z.J[i * 4 + k], z.W[i * 4 + k] / 255]).filter((x) => x[1])) };
})() : null;
const skin = (m, S) => {
  const M = S.CS.map((c, i) => {
    const q = qn(qm(c.q, qi(RC[i].q)));
    return TF(q, sub(c.t, qr(q, RC[i].t)));
  }), o = new Float32Array(m.P.length);
  for (let i = 0; i < m.W.length; i++) {
    const p = [m.P[i * 3], -m.P[i * 3 + 1], m.P[i * 3 + 2]];
    let s = 0, r = [0, 0, 0];
    for (const [b, w] of m.W[i]) {
      r = add(r, mul(tp(M[b], p), w));
      s += w;
    }
    o.set(mul(r, 1 / (s || 1)), i * 3);
  }
  return o;
};
const imp = (n, l) => {
  const b = input(`assets/implements/mesh/${n}.lod${l}.imp`), nv = b.readUInt32LE(4), nt = b.readUInt32LE(8), P = [], F = [];
  for (let i = 0; i < nv; i++) for (let k = 0; k < 3; k++) P.push(b.readFloatLE(12 + i * 56 + k * 4));
  for (let i = 0; i < nt * 3; i++) F.push(b.readUInt32LE(12 + nv * 56 + i * 4));
  return { P, F };
}, placed = (m, X) => {
  const o = new Float32Array(m.P.length);
  for (let i = 0; i < o.length; i += 3) o.set(tp(X, [m.P[i], m.P[i + 1], m.P[i + 2]]), i);
  return { P: o, F: m.F };
};
const GEAR = Object.fromEntries(Object.entries(FACT).filter(([k]) => DRAWS.has(k)).map(([k, f]) => [k, imp(f.file, 2)]));
const region = body?.W.map((w) => REF[w.reduce((a, b) => b[1] > a[1] ? b : a)[0]].name);
// How far the weapon is from her real skin, arms and hands left out. Points along the shaft with its thickness, and the corners of the head.
const PART_OF = (r) => /^(spine|clavicle|neck)/.test(r) ? "chest" : r === "pelvis" || r === "spine_01" ? "belly" : /^thigh/.test(r) ? r.replace(/_twist_\d\d/,
"") : /^calf/.test(r) ? r.replace(/_twist_\d\d/, "") : r === "head" ? "head" : /^(foot|ball)/.test(r) ? r.replace("ball", "foot") : /^upperarm/.test(r) ?
"" : null;
const HIDE = (() => {
  if (!body) return null;
  const out = [];
  for (let i = 0; i < body.W.length; i++) {
    let part = /^spine_0[12]$/.test(region[i]) ? "belly" : PART_OF(region[i]);
    if (part === null || part === "head" && i % 10 || /calf/.test(part) && i % 2) continue;
    out.push({ part, p: [body.P[i * 3], -body.P[i * 3 + 1], body.P[i * 3 + 2]], w: body.W[i] });
  }
  return out;
})();
const probes = {};
for (const k in GEAR) {
  const F = FACT[k], o = [], from = k === "Maul" ? 74 : 54;
  for (let x = F.butt + 1; x < from; x += 3) o.push([[x, 0, 0], 2]);
  const P = GEAR[k].P;
  for (let i = 0; i < P.length; i += 3 * (k === "Maul" ? 9 : 5)) if (P[i] > from) o.push([[P[i], P[i + 1], P[i + 2]], 0]);
  probes[k] = o;
}
const SHELL = body && body.F.filter((_, i) => {
  const t = i - i % 3;
  return ![0, 1, 2].every((k) => /^(head|hand|lowerarm|upperarm|thumb|index|middle|ring|pinky)/.test(region[body.F[t + k]]));
});
const SHOWN = body && [...new Set(SHELL)], POSED = body && new Float32Array(body.P.length), BW = body && { b: new Int32Array(body.W.length * 4), w: new Float64Array(
body.W.length * 4) };
if (body) body.W.forEach((W, i) => {
  const t = W.reduce((a, x) => a + x[1], 0);
  [...W].sort((a, b) => b[1] - a[1]).forEach(([b, w], k) => {
    BW.b[i * 4 + k] = b;
    BW.w[i * 4 + k] = w / t;
  });
});
function posed(M) {
  for (const i of SHOWN) {
    const x = body.P[i * 3], y = -body.P[i * 3 + 1], z = body.P[i * 3 + 2];
    let u = 0, v = 0, o = 0;
    for (let k = i * 4; k < i * 4 + 4 && BW.w[k] > 0; k++) {
      const m = BW.b[k] * 12, g = BW.w[k];
      u += g * (M[m] * x + M[m + 1] * y + M[m + 2] * z + M[m + 3]);
      v += g * (M[m + 4] * x + M[m + 5] * y + M[m + 6] * z + M[m + 7]);
      o += g * (M[m + 8] * x + M[m + 9] * y + M[m + 10] * z + M[m + 11]);
    }
    POSED[i * 3] = u;
    POSED[i * 3 + 1] = v;
    POSED[i * 3 + 2] = o;
  }
  return POSED;
}
function within(P, x, y, z) {
  let sum = 0;
  for (let i = 0; i < SHELL.length; i += 3) {
    const a = SHELL[i] * 3, b = SHELL[i + 1] * 3, c = SHELL[i + 2] * 3, ax2 = P[a] - x, ay = P[a + 1] - y, az = P[a + 2] - z, bx = P[b] - x, by = P[b +
    1] - y, bz = P[b + 2] - z, cx = P[c] - x, cy = P[c + 1] - y, cz = P[c + 2] - z, A = Math.sqrt(ax2 * ax2 + ay * ay + az * az), B = Math.sqrt(bx * bx +
    by * by + bz * bz), C2 = Math.sqrt(cx * cx + cy * cy + cz * cz);
    sum += Math.atan2(ax2 * (by * cz - bz * cy) + ay * (bz * cx - bx * cz) + az * (bx * cy - by * cx), A * B * C2 + (ax2 * bx + ay * by + az * bz) * C2 +
    (bx * cx + by * cy + bz * cz) * A + (cx * ax2 + cy * ay + cz * az) * B);
  }
  return Math.abs(sum) > Math.PI;
}
// Flat numbers, since this runs for every picture frame: bone, weight, place and normal of each point of skin.
const SKIN = HIDE && { n: HIDE.length, b: new Int32Array(HIDE.length * 4), w: new Float64Array(HIDE.length * 4), p: new Float64Array(HIDE.length * 3),
at: new Float64Array(HIDE.length * 3), near: new Int32Array(HIDE.length) };
if (SKIN) HIDE.forEach((H, i) => {
  const t = H.w.reduce((a, x) => a + x[1], 0);
  [...H.w].sort((a, b) => b[1] - a[1]).forEach(([b, w], k) => {
    SKIN.b[i * 4 + k] = b;
    SKIN.w[i * 4 + k] = w / t;
  });
  SKIN.p.set(H.p, i * 3);
});
function touch(S) {
  const M = new Float64Array(N * 12);
  S.CS.forEach((c, i) => {
    const q = qn(qm(c.q, qi(RC[i].q))), x = qr(q, Left), y = qr(q, Fwd), z = qr(q, Up), t = sub(c.t, qr(q, RC[i].t));
    M.set([x[0], y[0], z[0], t[0], x[1], y[1], z[1], t[1], x[2], y[2], z[2], t[2]], i * 12);
  });
  const X = S.weapon, a = tp(X, [S.fact.butt, 0, 0]), e = sub(tp(X, [S.fact.tip, 0, 0]), a), ee = dot(e, e), { b, w, p, at, near } = SKIN;
  let count = 0;
  for (let i = 0; i < SKIN.n; i++) {
    const x = p[i * 3], y = p[i * 3 + 1], z = p[i * 3 + 2];
    let u = 0, v = 0, o = 0;
    for (let k = i * 4; k < i * 4 + 4 && w[k] > 0; k++) {
      const m = b[k] * 12, g = w[k];
      u += g * (M[m] * x + M[m + 1] * y + M[m + 2] * z + M[m + 3]);
      v += g * (M[m + 4] * x + M[m + 5] * y + M[m + 6] * z + M[m + 7]);
      o += g * (M[m + 8] * x + M[m + 9] * y + M[m + 10] * z + M[m + 11]);
    }
    const du = u - a[0], dv = v - a[1], dw = o - a[2], t = clamp((du * e[0] + dv * e[1] + dw * e[2]) / ee, 0, 1), f = (du - e[0] * t) ** 2 + (dv - e[1] *
    t) ** 2 + (dw - e[2] * t) ** 2;
    if (f < 900) {
      at[i * 3] = u;
      at[i * 3 + 1] = v;
      at[i * 3 + 2] = o;
      near[count++] = i;
    }
  }
  let best = [99, ""];
  if (!count) return best;
  // How near first, then which side of the skin for those near enough to matter: the whole surface seen from there fills the view from within
  // and cancels out from outside
  const spot = (h) => HIDE[h].part;
  let P = null, last = null;
  for (const [l, r] of probes[S.inHand]) {
    const g = tp(X, l), gx = g[0], gy = g[1], gz = g[2];
    let m = 900, h = -1;
    for (let k = 0; k < count; k++) {
      const i = near[k] * 3, d2 = (at[i] - gx) ** 2 + (at[i + 1] - gy) ** 2 + (at[i + 2] - gz) ** 2;
      if (d2 < m) {
        m = d2;
        h = near[k];
      }
    }
    if (h < 0 || !spot(h)) continue;
    let d = Math.sqrt(m);
    const same = last && dist(last.g, g) < Math.max(last.d, d), inside = same ? last.inside : d < 14 && within(P ??= posed(M), gx, gy, gz);
    last = { g, d, inside };
    if (inside) d = -d;
    d -= r;
    if (d < best[0]) best = [d, spot(h), l[0]];
  }
  return best;
}
const COL = { body: [150, 140, 122], held: [90, 200, 220] };
// From the side without perspective, or from the eye of a camera: scale is then its focal length in pixels, c the middle of the picture
function draw(parts, az, el = 6, w = 420, h = 420, c = [0, 8, 62], scale = 2.25, eye = null) {
  const img = new Uint8Array(w * h * 3), Z = new Float32Array(w * h).fill(-1e9), a = az * rad, e = el * rad, right = [-Math.cos(a), -Math.sin(a), 0].map(
  (x) => -x), view = [Math.sin(a) * Math.cos(e), -Math.cos(a) * Math.cos(e), Math.sin(e)].map((x, i) => i === 2 ? x : -x), up = cross(view, right).map(
  (x) => x);
  const R = right, V = view, U = dot(up, Up) < 0 ? mul(up, -1) : up;
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    img.set([46, 50, 56], (y * w + x) * 3);
  }
  const tri = (A, col) => {
    const p = A.map((v) => {
      const d = sub(v, eye ?? c), k = eye ? -dot(d, V) : 1, o = eye ? sub(c, eye) : [0, 0, 0], ko = eye ? -dot(o, V) : 1;
      return [w / 2 + (dot(d, R) / k - dot(o, R) / ko) * scale, h / 2 - (dot(d, U) / k - dot(o, U) / ko) * scale, eye ? 1e3 / k : dot(d, V)];
    });
    if (eye && p.some((q) => q[2] <= 0)) return;
    const n = unit(cross(sub(A[1], A[0]), sub(A[2], A[0]))), l = 0.35 + 0.65 * Math.abs(dot(n, unit(add(V, [0.2, 0, 0.7])))), ar = (p[1][0] - p[0][0]) *
    (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0]);
    if (Math.abs(ar) < 1e-9) return;
    const x0 = Math.max(0, Math.floor(Math.min(p[0][0], p[1][0], p[2][0]))), x1 = Math.min(w - 1, Math.ceil(Math.max(p[0][0], p[1][0], p[2][0]))), y0 = Math.
    max(0, Math.floor(Math.min(p[0][1], p[1][1], p[2][1]))), y1 = Math.min(h - 1, Math.ceil(Math.max(p[0][1], p[1][1], p[2][1])));
    for (let y = y0; y <= y1; y++) for (let x = x0; x <= x1; x++) {
      const X = x + 0.5, Y = y + 0.5, b = ((X - p[0][0]) * (p[2][1] - p[0][1]) - (Y - p[0][1]) * (p[2][0] - p[0][0])) / ar, g = ((p[1][0] - p[0][0]) *
      (Y - p[0][1]) - (p[1][1] - p[0][1]) * (X - p[0][0])) / ar;
      if (b < -0.01 || g < -0.01 || b + g > 1.01) continue;
      const z = p[0][2] + (p[1][2] - p[0][2]) * b + (p[2][2] - p[0][2]) * g, i = y * w + x;
      if (z > Z[i]) {
        Z[i] = z;
        img.set(col.map((v) => v * l), i * 3);
      }
    }
  };
  const gr = 90;
  for (let i = -gr; i < gr; i += 15) for (let j = -gr; j < gr; j += 15) {
    const k = (i + j) / 15 & 1 ? [70, 76, 70] : [84, 90, 84];
    tri([[i, j, 0], [i + 15, j, 0], [i + 15, j + 15, 0]], k);
    tri([[i, j, 0], [i + 15, j + 15, 0], [i, j + 15, 0]], k);
  }
  for (const [n, m] of parts) for (let i = 0; i < m.F.length; i += 3) tri([0, 1, 2].map((k) => [m.P[m.F[i + k] * 3], m.P[m.F[i + k] * 3 + 1], m.P[m.F[i +
  k] * 3 + 2]]), COL[n]);
  return { w, h, img };
}
function sheet(file, tiles, cols) {
  const w = tiles[0].w, h = tiles[0].h, rows = Math.ceil(tiles.length / cols), W = w * cols, raw = Buffer.alloc((W * 3 + 1) * h * rows);
  tiles.forEach((t, n) => {
    const ox = n % cols * w, oy = Math.floor(n / cols) * h;
    for (let y = 0; y < h; y++) Buffer.from(t.img.buffer, y * w * 3, w * 3).copy(raw, (oy + y) * (W * 3 + 1) + 1 + ox * 3);
  });
  const T2 = Array.from({ length: 256 }, (_, n) => {
    for (let k = 0; k < 8; k++) n = n & 1 ? 3988292384 ^ n >>> 1 : n >>> 1;
    return n >>> 0;
  }), crc = (b) => {
    let c = ~0;
    for (const x of b) c = T2[(c ^ x) & 255] ^ c >>> 8;
    return ~c >>> 0;
  }, chunk = (t, d) => {
    const o = Buffer.alloc(12 + d.length);
    o.writeUInt32BE(d.length);
    o.write(t, 4);
    d.copy(o, 8);
    o.writeUInt32BE(crc(o.subarray(4, 8 + d.length)), 8 + d.length);
    return o;
  }, hd = Buffer.alloc(13);
  hd.writeUInt32BE(W);
  hd.writeUInt32BE(h * rows, 4);
  hd[8] = 8;
  hd[9] = 2;
  fs.writeFileSync(file, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk("IHDR", hd), chunk("IDAT", zlib.deflateSync(raw)), chunk(
  "IEND", Buffer.alloc(0))]));
}

// ---- running it
// The pose input of a fighter who does what the script says
class Player {
  constructor(held, dt, stowed = "Mender") {
    this.S = new Seeker(held);
    this.dt = dt;
    this.t = 0;
    this.In = { held, stowed, aim: 1, action: null, age: -1, pace: 1, vel: [0, 0, 0] };
    this.end = 0;
  }
  act(a, pace = 1, hold = 0) {
    this.In.action = a;
    this.In.age = 0;
    this.In.pace = a === "HealBeam" ? 1 : pace;
    this.end = hold || MOVE[a].d / pace;
  }
  dodge(way = [0, -1, 0]) {
    this.In.action = null;
    this.In.age = -1;
    this.In.charging = false;
    this.In.dodge = 0;
    this.way = way;
    this.kept = this.In.vel;
  }
  tick() {
    const In = this.In;
    if ((In.dodge ?? -1) >= 0) In.vel = mul(this.way, In.dodge < 0.28 ? 900 : lerp(900, 0, clamp((In.dodge - 0.28) / 0.12, 0, 1)));
    this.S.step(In, this.dt);
    this.t += this.dt;
    if (In.action) {
      In.age += this.dt;
      if (In.age >= this.end) {
        In.action = null;
        In.age = -1;
      }
    }
    if ((In.dodge ?? -1) >= 0) {
      In.dodge += this.dt;
      if (In.dodge > 0.43) {
        In.dodge = -1;
        In.vel = this.kept;
      }
    }
    if ((In.swap ?? -1) >= 0) {
      this.raised ??= In.aim;
      In.aim *= Math.exp(-9 * this.dt);
      In.swap += this.dt;
      if (In.swap > 0.5) In.swap = -1;
    } else if (this.raised !== void 0 && In.aim < this.raised) In.aim = lerp(In.aim, this.raised, 1 - Math.exp(-16 * this.dt));
  }
  run(sec, f) {
    const n = Math.round(sec / this.dt);
    for (let i = 0; i < n; i++) {
      this.tick();
      f?.(this);
    }
  }
}
const segs = (S) => {
  const F = S.fact, X = S.weapon;
  return F.file === "Maul" ? [[tp(X, [F.butt, 0, 0]), tp(X, [72, 0, 0]), 2], [tp(X, [85.7, 0, -16]), tp(X, [85.7, 0, 18]), 8]] : [[tp(X, [F.butt, 0, 0]),
  tp(X, [50, 0, 0]), 2], [tp(X, [58, 0, 0]), tp(X, [F.tip - 6, 0, 0]), 7]];
};
const capsules = (S) => {
  const t = (n) => S.CS[J[n]].t, h = S.CS[J.head], c = add(h.t, qr(qm(h.q, qi(RC[J.head].q)), [0, 2, 9]));
  return [["head", c, c, 12], ["chest", t("spine_03"), t("spine_05"), 14], ["belly", t("pelvis"), t("spine_02"), 14], ["thigh_l", t("thigh_l"), t("cal\
f_l"), 8], ["thigh_r", t("thigh_r"), t("calf_r"), 8], ["calf_l", t("calf_l"), t("foot_l"), 5.5], ["calf_r", t("calf_r"), t("foot_r"), 5.5]];
};
const roughly = (S) => {
  let b = [99, ""];
  for (const [n, a, c, r] of capsules(S)) for (const [p, q, w] of segs(S)) for (let i = 0; i <= 24; i++) {
    const x = lerp3(p, q, i / 24), d = ptSeg(x, a, add(c, [0, 0, 0.01])) - r - w;
    if (d < b[0]) b = [d, n];
  }
  return b;
};
// The limits. Jumps are the change of speed from one frame to the next at 240 frames a second.
const LIMIT = { hand: 1, wrist: 70, twist: 130, inside: -2.5, foot: 1 };
class Watch {
  constructor(skin2 = true) {
    this.skin = skin2;
    this.m = {};
    this.pv = null;
    this.in = 0;
    this.at = -1;
  }
  up(k, v, t, part = "", low = false) {
    const o = this.m[k];
    if (!o || (low ? v < o[0] : v > o[0])) this.m[k] = [v, t, part];
  }
  see(p) {
    const S = p.S, t = p.t, dt = p.dt, held = DRAWS.has(S.inHand), trade = (p.In.swap ?? -1) >= 0;
    this.up("handL", S.miss[0] ?? 0, t);
    this.up("handR", S.miss[1] ?? 0, t);
    this.up("offShaft", S.offShaft ?? 0, t);
    this.up("wristL", S.wrist[0]?.bend ?? 0, t);
    this.up("wristR", S.wrist[1]?.bend ?? 0, t);
    this.up("twistL", Math.abs((S.wrist[0]?.twist ?? 90) - 90), t);
    this.up("twistR", Math.abs((S.wrist[1]?.twist ?? -90) + 90), t);
    this.up("pushed", S.pushed, t);
    this.up("short", Math.abs(S.short), t);
    this.up("foot", Math.max(...S.legMiss), t);
    this.up("gave", S.gave ?? 0, t);
    if (held && !trade) {
      const c = roughly(S);
      this.up("capsules", c[0], t, c[1], true);
      if (HIDE && this.skin && t - this.at >= 1 / 80 - 1e-6) {
        const c2 = touch(S);
        if (this.at >= 0 && c2[0] < LIMIT.inside) this.in += Math.min(t - this.at, 0.05);
        this.at = t;
        this.up("skin", c2[0], t, c2[1], true);
      }
    }
    const X = (v2) => qr(S.world, v2), pts = { hips: S.CS[J.pelvis].t, head: S.CS[J.head].t, handL: S.palm(0), handR: S.palm(1), elbL: S.CS[J.lowerarm_l].
    t, elbR: S.CS[J.lowerarm_r].t, tip: tp(S.weapon, [S.fact.strike[0], 0, 0]), kneeL: S.CS[J.calf_l].t, kneeR: S.CS[J.calf_r].t };
    for (const k in pts) if (pts[k].some(Number.isNaN)) throw Error("NaN " + k + " " + t);
    const at = Object.fromEntries(Object.entries(pts).map(([k, q]) => [k, X(q)]));
    if (!this.pv) {
      this.pv = { p: at };
      return;
    }
    const v = {};
    for (const k in pts) {
      v[k] = mul(sub(at[k], this.pv.p[k]), 1 / dt);
      this.up("v " + k, len(v[k]), t);
      if (this.pv.v) this.up("jump " + k, len(sub(v[k], this.pv.v[k])), t);
    }
    this.pv = { p: at, v };
  }
  line(ks, d = 0) {
    return ks.map((k) => this.m[k] ? `${k.replace(/^(v|jump) /, "")} ${this.m[k][0].toFixed(d)}@${this.m[k][1].toFixed(2)}${this.m[k][2] ? " " + this.
    m[k][2] : ""}` : "").filter(Boolean).join("  ");
  }
  report(name, verbose = true) {
    const g = (k) => this.m[k]?.[0] ?? 0, bad = [];
    for (const k of ["handL", "handR"]) if (g(k) > LIMIT.hand) bad.push(`${k} ${g(k).toFixed(1)} cm from its place`);
    for (const k of ["wristL", "wristR"]) if (g(k) > LIMIT.wrist) bad.push(`${k} ${g(k).toFixed(0)} degrees`);
    for (const k of ["twistL", "twistR"]) if (g(k) > LIMIT.twist) bad.push(`${k} ${g(k).toFixed(0)} degrees`);
    if (g("foot") > LIMIT.foot) bad.push(`foot ${g("foot").toFixed(1)} cm from its place`);
    const sk = this.m.skin ?? this.m.capsules;
    if (sk && sk[0] < LIMIT.inside) bad.push(`weapon ${(-sk[0]).toFixed(1)} cm inside ${sk[2]}`);
    const s = this.m.skin;
    console.log(`${name}  ${s ? `nearest to skin ${s[0].toFixed(1)}@${s[1].toFixed(2)} ${s[2]}, ${(this.in * 1e3).toFixed(0)} ms inside by more than ${-LIMIT.
    inside}` : ""}`);
    if (verbose) console.log(`    ${this.line(["capsules", "handL", "handR", "wristL", "wristR", "twistL", "twistR", "short", "pushed", "gave", "foot"],
    1)}
    fastest cm/s  ${this.line(PTS.map((x) => "v " + x))}
    jumps cm/s    ${this.line(PTS.map((x) => "jump " + x))}`);
    for (const b of bad) {
      console.log(`    over the limit: ${b}`);
      problem("solver", `${name}: ${b}`);
    }
  }
}
const PTS = ["tip", "handR", "handL", "elbR", "elbL", "hips", "head", "kneeL", "kneeR"], ALL = Object.keys(TRACK), OTHER = Object.fromEntries(Object.entries(
PAIR).map(([a, b]) => [b, a])), only = (list) => want ? list.filter((n) => want.some((x) => n === x) || !list.some((n2) => want.includes(n2)) && want.
some((x) => n.includes(x))) : list, title = (t) => console.log(`
== ${t}`);
const ready = (k, dt, vel = [0, 0, 0]) => {
  const p = new Player(k, dt);
  p.In.vel = vel;
  p.run(1);
  return p;
};
const begin = (n, dt, vel) => {
  const a = OTHER[n] ?? n, p = ready(KIND(a), dt, vel);
  if (n === "MaulSmash" || n === "PulseLob") {
    p.In.charging = true;
    p.In.charge = 0;
    p.run(0.8, (q) => q.In.charge = Math.min(1, q.In.charge + dt / 0.8));
    p.In.charging = false;
  }
  if (OTHER[n]) {
    const f = n === "CleaveBack" ? "MaulSwing" : OTHER[n];
    p.act(f);
    p.run(MOVE[f].d);
  }
  p.act(a);
  return p;
};
const model = (S) => [["body", { P: skin(body, S), F: body.F }], ...GEAR[S.inHand] ? [["held", placed(GEAR[S.inHand], S.weapon)]] : []];
const shot = (S, az, w = 300, h = 320) => draw(model(S), az, 8, w, h, [0, 20, 100], 1.12);
// What the player sees: 378 cm behind, 48 to the right and 22 up from the boom's foot, 82 degrees across 1920 pixels. Cut out round her.
const seen = (S, w = 420, h = 660) => draw(model(S), 180, 0, w, h, [0, 0, 106], 960 / Math.tan(41 * rad), [-48, -378, 171]);
const save = (name, tiles, cols) => {
  if (!OUT || !tiles.length) return;
  fs.mkdirSync(OUT, { recursive: true });
  const f = path.join(OUT, name);
  sheet(f, tiles, cols);
  console.log(`    picture ${f}`);
};
if (OUT && !body) {
  console.log("No pictures: assets/outfit/source/body.npz is not here.");
}
const PICS = OUT && body;
const does = (p, list, f) => {
  const dt = p.dt;
  for (const [s, a, pace, hold] of list) {
    if (s === "charge") {
      p.In.charging = true;
      p.In.charge = 0;
      p.run(a, (q) => {
        q.In.charge = Math.min(1, q.In.charge + dt / a);
        f(q);
      });
      p.In.charging = false;
    } else if (s === "go") p.In.vel = a;
    else if (s === "dodge") {
      p.dodge(a);
      p.run(0.43, f);
    } else {
      if (a) p.act(a, pace, hold);
      p.run(s, f);
    }
  }
};

// ---- the file itself
const print = (text) => crypto.createHash("sha1").update(text.replace(/\/\/.*$/gm, "").replace(/\s+/g, "")).digest("hex").slice(0, 12), cut = (t, a, b) => {
  const i = t.indexOf(a), j = t.indexOf(b, i + 1);
  return i < 0 || j < 0 ? "" : t.slice(i, j);
};
const COPIED = { layer: print(cpp.split("// <<< tracks")[1] ?? ""), stance: print(cut(anim, "if (Stand > 0.001f)", "if (Rescue.Legs > 0)")), hands: print(
cut(anim, "const FVector OverShoulder", "auto HangingBow") + cut(anim, "const FVector Shoulders2 =", "for (int32 K = 0; K < 2; ++K)") + cut(anim, "aut\
o Grasp = [&]", "// Kneeling: the weapon is something")) }, KNOWN = { layer: "08b2ddfa8479", stance: "6420f1088244", hands: "5d4db7627e75" };
if (!PARTIAL) {
  console.log("Approximate offline check of the maul and staff motion. Nothing here ran in the game.");
  for (const n in USED) console.log(`  [file] ${n.padEnd(30)} ${USED[n]}`);
  for (const k in COPIED) if (COPIED[k] !== KNOWN[k]) {
    console.log(`  [file] The C++ behind "${k}" is not the version this copy was made from (${COPIED[k]}, known ${KNOWN[k]}). Compare them before you tr\
ust the [solver] numbers, then enter the new fingerprint in KNOWN.`);
    problem("copy", `${k} differs from the C++`);
  }
  if (!body) console.log("  [solver] assets/outfit/source/body.npz is not here: distances come from rough capsules.");
}
if (PART === "files" || PART === "all") {
  title("[file] tables and times");
  for (const n of ALL) {
    const a = OTHER[n] ?? n, m = MOVE[a], K = TRACK[n].keys, bad = (t) => {
      console.log(`  ${n}: ${t}`);
      problem("file", `${n}: ${t}`);
    };
    if (!m) {
      bad("no action of that name in the weapon data");
      continue;
    }
    if (!(m.w > 0 && m.r >= m.w && m.d > m.r)) bad("its times do not follow each other");
    for (const k of K) {
      const v = k.v;
      if (Math.abs(v[C.STurn]) > 141) bad(`phase ${k.at}: shaft heading ${v[C.STurn]} runs behind her`);
      if (v[C.Two] > 0.5 && (v[C.Slide] < FACT[KIND(a)].least || v[C.Slide] > FACT[KIND(a)].most)) bad(`phase ${k.at}: left fist at ${v[C.Slide]}, out\
side the grip`);
    }
    if (K.some((k, i) => i && Math.abs(k.v[C.STurn] - K[i - 1].v[C.STurn]) > 180)) bad("a turn of more than 180 degrees between two keys");
    const rest = T[KIND(a) + "Ready"].v;
    if (K.at(-1).v.some((x, c) => c !== C.Spin && Math.abs(x - rest[c]) > 0.01)) bad("does not end in the ready pose");
  }
  console.log(`  ${ALL.length} tracks, ${NC} channels. Blows land after ${ALL.filter((n) => !OTHER[n]).map((n) => `${n} ${MOVE[n].w}`).join(", ")} s`);
}
if (PART === "poses") {
  title("[solver] every key pose");
  for (const n of only(ALL)) {
    const m = MOVE[OTHER[n] ?? n], k = TRACK[n], p = begin(n, 1 / 120), ats = k.keys.map((x) => x.at).filter((x) => x < 4), times = ats.map((x) => when(
    m, k, x)), t0 = p.t, front = [], side = [];
    let i = 0;
    while (i < times.length) {
      p.tick();
      if (p.t - t0 < times[i] - 1e-6) continue;
      const S = p.S, near = HIDE ? touch(S) : roughly(S);
      console.log(`${n}@${ats[i]}  hands ${S.miss[0]?.toFixed(1)}/${S.miss[1].toFixed(1)}  wrists ${S.wrist[0]?.bend.toFixed(0)}/${S.wrist[1].bend.toFixed(
      0)}  slide ${S.slide?.toFixed(0)} short ${S.short.toFixed(1)}  tip ${tp(S.weapon, S.fact.strike).map(Math.round)}  nearest ${near[0].toFixed(1)}\
 ${near[1]}`);
      if (PICS) {
        front.push(shot(S, 35));
        side.push(shot(S, 100));
      }
      i++;
    }
    save(`${n}.png`, [...front, ...side], front.length);
  }
}
// What a player does: [seconds, action, pace]
const D = (n) => MOVE[n]?.d, CHAINS = {
  "maul combo": ["Maul", [[0.5, "MaulSwing"], [0.5, "MaulSwing"], [0.5, "MaulSwing"], [0.5, "Cleave"], [0.5, "MaulSwing"]]],
  "maul at overdrive": ["Maul", [[0.37, "MaulSwing", 1.35], [0.37, "MaulSwing", 1.35], [0.37, "Cleave", 1.35], [1.04, "Whirlwind", 1.35], [0.37, "Maul\
Swing", 1.35]]],
  "maul leap and smash": ["Maul", [[D("Leap"), "Leap"], ["charge", 0.8], [0.56, "MaulSmash"], [0.4, "Overdrive"], [0.37, "MaulSwing", 1.35]]],
  "maul leap with its travel": ["Maul", [["go", [0, 1400, 0]], [D("Leap") - 0.424, "Leap"], ["go", [0, 0, 0]], [0.424], [0.5, "MaulSwing"]]],
  "maul leap at overdrive": ["Maul", [[D("Leap") / 1.35, "Leap", 1.35], [0.37, "MaulSwing", 1.35]]],
  "pulse combo": ["Pulse", [[0.4, "PulseBolt"], [0.4, "PulseBolt"], [0.4, "PulseBolt"], [0.35, "Blaze"], [0.35, "Tether"], [0.5, "Nova"], [0.4, "Pulse\
Bolt"]]],
  "pulse lob and beam": ["Pulse", [["charge", 0.75], [0.4, "PulseLob"], [2.1, "Beam"], [0.4, "PulseBolt"]]],
  "mender combo": ["Mender", [[0.4, "MenderBolt"], [0.4, "MenderBolt"], [0.45, "Circle"], [0.4, "Purge"], [0.35, "Mark"], [0.45, "Beacon"], [0.4, "Men\
derBolt"]]],
  "mender beam": ["Mender", [[1.8, "HealBeam", 1, 1.8], [0.4, "MenderBolt"], [0.6, "HealBeam", 1, 0.6], [0.35, "Mark"]]]
};
if (PART === "all") {
  const halves = (part, list) => [0, 1].map((h) => [part, list.filter((_, i) => i % 2 === h).join(",")]);
  const jobs = want ? ["stances", "moves", "chains", "breaks", "running", "swaps"].map((p) => [p, want.join(",")]) : [["stances"], ...halves("moves", ALL),
    ...halves("chains", Object.keys(CHAINS)), ["breaks"], ["running", "Maul"], ["running", "Pulse"], ["running", "Mender"], ["swaps"]];
  const run = ([part, names]) => new Promise((done) => {
    const args = [fileURLToPath(import.meta.url), part, ...OPT.source.flatMap((d) => ["--source", d]), ...OUT ? ["--pictures", OUT] : [], ...names ? ["--only", names] : []];
    const child = spawn(process.execPath, args, { env: { ...process.env, MOTION_CHECK_PART: "1" }, windowsHide: true });
    let text = "", err = "";
    child.stdout.on("data", (b) => text += b);
    child.stderr.on("data", (b) => err += b);
    child.on("close", () => done({ part, text, err }));
  });
  const results = [], queue = jobs.entries();
  await Promise.all(Array.from({ length: Math.max(1, Math.min(8, os.availableParallelism() - 2)) }, async () => {
    for (const [i, job] of queue) results[i] = await run(job);
  }));
  let last = "";
  for (const { part, text, err } of results) {
    const at = text.lastIndexOf("@problems "), lines = (at < 0 ? text : text.slice(0, at)).trim().split("\n");
    if (part !== last) console.log("");
    console.log(lines.slice(part === last ? 1 : 0).join("\n"));
    last = part;
    if (at < 0) {
      console.log(`  ${part} stopped early: ${err.trim()}`);
      problem("file", `${part} stopped early`);
    } else PROBLEMS.push(...JSON.parse(text.slice(at + 10)).filter((p) => p[0] === "solver"));
  }
}
if (PART === "stances") {
  title("[solver] held stances");
  const tiles = [];
  for (const k of DRAWS) for (const st of [{ aim: 0 }, { aim: 1 }, { aim: 1, charging: true, charge: 1 }, { aim: 1, pitch: 30 }, { aim: 1, pitch: -30 }]) {
    const p = new Player(k, 1 / 120), w = new Watch();
    if (st.charging && k === "Mender") {
      p.run(1);
      p.act("HealBeam", 1, 3);
    } else Object.assign(p.In, st);
    p.run(1.2);
    p.run(0.3, (q) => w.see(q));
    w.report(`${k} ${k === "Mender" && st.charging ? "HealBeam" : JSON.stringify(st).replace(/["{}]/g, "")}`, false);
    if (PICS) tiles.push(shot(p.S, 35), shot(p.S, 100));
  }
  save("stances.png", tiles, 10);
}
if (PART === "moves") {
  title("[solver] every blow alone, 240 frames a second");
  for (const n of only(ALL)) {
    const p = begin(n, 1 / 240), w = new Watch();
    p.run(MOVE[OTHER[n] ?? n].d + TRACK[n].through + 0.3, (q) => w.see(q));
    w.report(n);
  }
}
if (PART === "chains") {
  title("[solver] one after the other");
  for (const n of only(Object.keys(CHAINS))) {
    const [k, list] = CHAINS[n], tips = [];
    for (const fps of [30, 60, 240]) {
      const p = ready(k, 1 / fps), w = new Watch(fps === 240), f = (q) => w.see(q);
      does(p, list, f);
      p.run(1, f);
      tips.push(w.m["v tip"][0].toFixed(0));
      if (fps === 240) w.report(n);
    }
    console.log(`    fastest tip at 30/60/240 frames a second  ${tips.join(" / ")}`);
  }
}
const strip = (name, p, sec, count, f) => {
  const a = [], b = [], at = Array.from({ length: count }, (_, i) => p.t + sec * i / (count - 1 || 1));
  p.run(sec + p.dt, (q) => {
    f(q);
    if (PICS && at.length && q.t >= at[0] - 1e-6) {
      at.shift();
      a.push(seen(q.S));
      b.push(shot(q.S, 35, 420, 660));
    }
  });
  save(`${name}.png`, [...a, ...b], a.length);
};
const BREAKS = { "beam cut off by a dodge back": ["Pulse", [[1, "Beam"]], [0, -1, 0]], "beam cut off by a dodge left": ["Pulse", [[1, "Beam"]], [1, 0,
0]], "beam let go early": ["Pulse", [[0.8, "Beam"]], null], "beam cut off in the windup": ["Pulse", [[0.2, "Beam"]], [-1, 0, 0]], "heal beam cut off b\
y a dodge": ["Mender", [[0.9, "HealBeam", 1, 3]], [-1, 0, 0]], "whirlwind cut off by a dodge": ["Maul", [[0.55, "Whirlwind"]], [0, -1, 0]], "leap cut \
off by a dodge": ["Maul", [[0.3, "Leap"]], [0, 1, 0]] };
if (PART === "breaks") {
  title("[solver] broken off");
  for (const n of only(Object.keys(BREAKS))) {
    const [k, list, way] = BREAKS[n], p = ready(k, 1 / 240), w = new Watch(), f = (q) => w.see(q);
    does(p, list, f);
    if (way) p.dodge(way);
    else {
      p.In.action = null;
      p.In.age = -1;
    }
    strip(n.replace(/ /g, "-"), p, 0.6, 7, f);
    p.act(k === "Maul" ? "MaulSwing" : k + "Bolt");
    p.run(1, f);
    w.report(n);
  }
}
const WAYS = { forward: [0, 1, 0], left: [1, 0, 0], right: [-1, 0, 0], back: [0, -1, 0] };
if (PART === "running") {
  title("[solver] on the move at 550 cm/s, with a made-up stride");
  for (const [k, acts] of Object.entries({ Maul: ["MaulSwing", "Cleave", "MaulSmash", "Whirlwind", "Overdrive"], Pulse: ["PulseBolt", "PulseLob", "Tet\
her", "Beam", "Nova"], Mender: ["MenderBolt", "HealBeam", "Circle", "Purge", "Mark"] })) for (const [way, v] of Object.entries(WAYS)) {
    const n = `${k} ${way}`;
    if (!only([n]).length) continue;
    const p = ready(k, 1 / 240, mul(v, 550)), w = new Watch(), f = (q) => w.see(q), names = acts;
    p.run(0.7, f);
    for (const a of names) {
      if (a === "MaulSmash" || a === "PulseLob") {
        p.In.charging = true;
        p.In.charge = 0;
        p.run(0.6, (q) => {
          q.In.charge = Math.min(1, q.In.charge + p.dt / 0.6);
          f(q);
        });
        p.In.charging = false;
      }
      const d = a === "HealBeam" ? 1 : MOVE[a].d;
      p.act(a, 1, a === "HealBeam" ? 1 : 0);
      if (PICS) strip(`running-${k}-${way}-${a}`, p, d, 7, f);
      else p.run(d, f);
    }
    p.run(0.8, f);
    w.report(n, false);
  }
}
if (PART === "swaps") {
  title("[solver] weapon swaps");
  const tiles = [];
  for (const [a, b] of [["Maul", "Mender"], ["Mender", "Maul"], ["Pulse", "Maul"], ["Mender", "Pulse"], ["Maul", "Spear"], ["Spear", "Pulse"], ["Maul",
  "Bow"], ["Bow", "Maul"], ["Pulse", "Bow"], ["Bow", "Mender"]]) {
    const n = `${a} to ${b}`;
    if (!only([n]).length) continue;
    for (const aim of [0, 1]) {
      const p = new Player(a, 1 / 240, b), w = new Watch();
      p.In.aim = aim;
      p.run(1);
      p.In.held = b;
      p.In.stowed = a;
      p.In.swap = 0;
      const row2 = [], at = [0, 0.08, 0.16, 0.19, 0.26, 0.34, 0.46];
      p.run(0.6, (q) => {
        if (PICS && aim && at.length && q.In.swap >= at[0]) {
          at.shift();
          row2.push(seen(q.S));
        }
        if (b !== "Bow" || q.In.swap >= 0) w.see(q);
      });
      tiles.push(...row2);
      w.report(`${n}${aim ? ", raised" : ""}`, false);
      console.log(`    ${w.line(["handL", "handR", "wristL", "wristR"], 1)}   jumps ${w.line(["jump handR", "jump handL", "jump elbR", "jump elbL", "j\
ump tip"])}`);
    }
  }
  save("swaps.png", tiles, 7);
}
if (PARTIAL) {
  console.log(`@problems ${JSON.stringify(PROBLEMS)}`);
} else {
  title("Summary");
  for (const [kind, name] of [["copy", "[file] copy against the C++"], ["file", "[file] tables and times"], ["solver", "[solver] limits"]]) {
    const n = PROBLEMS.filter((p) => p[0] === kind);
    if (kind === "solver" && PART === "files") continue;
    console.log(`  ${name}: ${n.length ? `${n.length} to look at` : "nothing to report"}`);
  }
  console.log("  [game] not checked here. Use check_roles.py and look at the blows in the game.");
  process.exitCode = PROBLEMS.some((p) => p[0] === "file") || OPT.strict && PROBLEMS.length ? 1 : 0;
}
