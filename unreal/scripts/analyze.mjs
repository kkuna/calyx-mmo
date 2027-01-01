// Reads the three logs from one run and checks what each machine actually saw. No dependencies.
import { readFileSync, existsSync, writeFileSync } from 'node:fs';
const dir = process.argv[2];
const load = (f) => existsSync(`${dir}/${f}`) ? readFileSync(`${dir}/${f}`, 'utf8').split('\n').filter((l) => l.endsWith('}')).map((l) => JSON.parse(l)) : [];
const server = load('server.jsonl'), logs = [load('client1.jsonl'), load('client2.jsonl')];
const seat = (s) => logs.find((l) => l.find((e) => e.ev === 'f')?.me === s) ?? [];
const A = seat('A'), B = seat('B');
const checks = [], metrics = {};
const check = (name, ok, detail) => checks.push({ name, ok: !!ok, detail });
const wrap = (d) => ((d + 540) % 360 + 360) % 360 - 180;
const pct = (xs, p) => { const s = [...xs].sort((a, b) => a - b); return s.length ? s[Math.min(s.length - 1, Math.floor(s.length * p))] : NaN; };
const r = (x, n = 1) => Number.isFinite(x) ? +x.toFixed(n) : null;
const ev = (log, k) => log.filter((e) => e.ev === k);
const frames = (log) => ev(log, 'f');

check('both clients and the server logged a full run', server.length > 500 && A.length > 500 && B.length > 500, `${server.length}/${A.length}/${B.length} lines`);
if (A.length && B.length && server.length) {
  // Replicated HP
  const hp = (log) => ev(log, 'hp').map((e) => e.hp).join(' ');
  const want = '88 76 64 52 34 16 0 100';
  check('server HP follows the expected damage', hp(server) === want, hp(server));
  check('client A saw the same HP sequence', hp(A) === hp(server), hp(A));
  check('client B saw the same HP sequence', hp(B) === hp(server), hp(B));
  const by = ev(server, 'hp').map((e) => e.by);
  check('both players damaged the post', by.includes('A') && by.includes('B'), by.join(' '));
  const hpDelay = [A, B].flatMap((l) => ev(l, 'hp').map((e, i) => (e.wall - ev(server, 'hp')[i]?.wall) * 1000)).filter(Number.isFinite);
  metrics.hp_arrival_ms = { median: r(pct(hpDelay, .5)), max: r(Math.max(...hpDelay)) };

  // Equipment swap
  const swaps = (l, k, w) => ev(l, k).filter((e) => e.who === w && e.t > 1);
  check('B saw every swap A made', swaps(server, 'swap', 'A').length === 4 && swaps(B, 'saw_swap', 'A').map((e) => e.weapon).join() === swaps(server, 'swap', 'A').map((e) => e.weapon).join(), `server ${swaps(server, 'swap', 'A').map((e) => e.weapon)} / B saw ${swaps(B, 'saw_swap', 'A').map((e) => e.weapon)}`);
  check('A saw the swap B made', swaps(A, 'saw_swap', 'B').length === 1 && swaps(server, 'swap', 'B').length === 1, `${swaps(A, 'saw_swap', 'B').length}`);

  // Server authority
  const first = ev(server, 'resolved').find((e) => e.who === 'A');
  check('out-of-reach spear attack did nothing', first && first.hit === 0 && first.weapon === 0 && !ev(server, 'hp').some((e) => e.t < 13), JSON.stringify(first));
  const spam = server.filter((e) => e.who === 'A' && /^attack_/.test(e.ev) && e.t > 21.5 && e.t < 22.4);
  check('five attacks sent at once counted as one', spam.filter((e) => e.ev === 'attack_accepted').length === 1 && spam.filter((e) => e.ev === 'attack_rejected').length === 4, spam.map((e) => e.ev.slice(7)).join(' '));
  const cheat = ev(A, 'cheat_teleport')[0];
  const sA = ev(server, 's').filter((e) => e.who === 'A'), sB = ev(server, 's').filter((e) => e.who === 'B');
  if (cheat) {
    const before = sA.filter((e) => e.t < cheat.t - .05).at(-1), moved = Math.max(...sA.filter((e) => e.t > cheat.t).map((e) => Math.hypot(e.p[0] - before.p[0], e.p[1] - before.p[1])));
    const seen = Math.max(...frames(B).filter((e) => e.t > cheat.t && e.A).map((e) => Math.hypot(e.A.p[0] - before.p[0], e.A.p[1] - before.p[1])));
    const back = frames(A).find((e) => e.wall > cheat.wall + .005 && Math.hypot(e.A.p[0] - before.p[0], e.A.p[1] - before.p[1]) < 60);
    check('a 9 m client teleport was refused and corrected', moved < 30 && seen < 30 && back, `server moved ${r(moved)} cm, B saw ${r(seen)} cm, A pulled back after ${r((back?.wall - cheat.wall) * 1000, 0)} ms`);
  } else check('a 9 m client teleport was refused and corrected', false, 'never sent');

  // Movement agreement before the deliberate cheat
  const legit = (e) => e.t < (cheat?.t ?? 99) - .1;
  const at = (s, w) => { let i = s.findIndex((e) => e.wall >= w); if (i <= 0) return null; const a = s[i - 1], b = s[i], k = (w - a.wall) / (b.wall - a.wall); return [0, 1].map((n) => a.p[n] + (b.p[n] - a.p[n]) * k); };
  const view = (log, who, s) => { // find the delay that best lines this client's view up with the server
    const f = frames(log).filter((e) => e.t > 1 && e.t < 9.6 && e[who]); let best = null;
    for (let d = -250; d <= 400; d += 5) { const errs = f.map((e) => { const p = at(s, e.wall - d / 1000); return p ? Math.hypot(p[0] - e[who].p[0], p[1] - e[who].p[1]) : null; }).filter((x) => x !== null); const m = errs.reduce((x, y) => x + y, 0) / errs.length; if (!best || m < best.m) best = { d, m, p95: pct(errs, .95) }; }
    return { behind_server_ms: best.d, mean_error_cm: r(best.m), p95_error_cm: r(best.p95) };
  };
  metrics.own_view_of_A = view(A, 'A', sA);
  metrics.remote_view_of_A = view(B, 'A', sA);
  const lastLegit = frames(A).filter(legit).at(-1);
  metrics.corrections_in_normal_play = { A: lastLegit.corr, B: frames(B).at(-1).corr, largest_cm: r(Math.max(lastLegit.corrMax, frames(B).at(-1).corrMax)) };
  check('remote view tracks the server path', metrics.remote_view_of_A.mean_error_cm < 15, JSON.stringify(metrics.remote_view_of_A));
  // Both players let go of the keys by 23.1 s. Compare on the shared machine clock just before the cheat at 23.6 s, so delayed news has arrived.
  const rest = (cheat?.wall ?? Infinity) - .03;
  const end = (l, w) => frames(l).filter((e) => e.wall < rest && e[w]).at(-1)[w].p, sEnd = (s) => s.filter((e) => e.wall < rest).at(-1).p, gap = (a, b) => Math.hypot(a[0] - b[0], a[1] - b[1]);
  const gaps = [gap(end(A, 'A'), sEnd(sA)), gap(end(B, 'A'), sEnd(sA)), gap(end(A, 'B'), sEnd(sB)), gap(end(B, 'B'), sEnd(sB))];
  check('all three machines agree on resting positions', Math.max(...gaps) < 5, gaps.map((g) => r(g)).join(' / ') + ' cm');

  // Reversal feel, measured separately on the mover's own screen and the other player's
  const feel = (log, who, from, to) => {
    const f = frames(log).filter((e) => e.t > from && e.t < to && e[who]); const turn = [], chest = [], flips = [], slide = [], locks = []; let sign = 0, flipAt = 0;
    for (let i = 1; i < f.length; i++) {
      const a = f[i - 1][who], b = f[i][who], dt = f[i].wall - f[i - 1].wall; if (dt <= .002 || dt > .06) continue;
      turn.push(Math.abs(wrap(b.yaw - a.yaw)) / dt); chest.push(Math.abs(wrap(b.chest - a.chest)) / dt);
      for (const s of ['L', 'R']) if (a[s][3] && b[s][3]) slide.push(Math.hypot(b[s][0] - a[s][0], b[s][1] - a[s][1]) / dt);
      locks.push((b.L[3] || b.R[3]) ? 1 : 0);
      const v = b.v[1];
      if (Math.abs(v) > 400 && Math.sign(v) !== sign) { if (sign) flips.push((f[i].wall - flipAt) * 1000); sign = Math.sign(v); }
      if (Math.abs(v) > 400) flipAt = f[i].wall;
    }
    return { reversals: flips.length, left_400_to_right_400_cm_s_ms: r(pct(flips, .5), 0), body_turn_deg_s_p95: r(pct(turn, .95), 0), chest_turn_deg_s_p95: r(pct(chest, .95), 0), chest_turn_deg_s_max: r(Math.max(...chest), 0), planted_foot_slide_cm_s_median: r(pct(slide, .5)), planted_foot_slide_cm_s_p95: r(pct(slide, .95)), frames_with_a_planted_foot_pct: r(100 * locks.reduce((x, y) => x + y, 0) / locks.length, 0) };
  };
  metrics.run_reversals_own = feel(A, 'A', 1.1, 3.7);
  metrics.run_reversals_remote = feel(B, 'A', 1.1, 3.9);
  metrics.aimed_strafe_own = feel(A, 'A', 7.9, 9.6);
  metrics.aimed_strafe_remote = feel(B, 'A', 7.9, 9.8);
  check('A reversed direction at full speed on both screens', metrics.run_reversals_own.reversals >= 4 && metrics.run_reversals_remote.reversals >= 4, `${metrics.run_reversals_own.reversals} own, ${metrics.run_reversals_remote.reversals} remote`);

  const perf = (l) => { const f = frames(l).filter((e) => e.t > 2); return { frame_ms_median: r(pct(f.map((e) => e.ms), .5)), frame_ms_p99: r(pct(f.map((e) => e.ms), .99)), cpu_ms_median: r(pct(f.map((e) => e.cpu), .5)), gpu_ms_median: r(pct(f.map((e) => e.gpu), .5)) }; };
  metrics.performance = { A: perf(A), B: perf(B) };
}
const sockets = existsSync(`${dir}/sockets.txt`) ? readFileSync(`${dir}/sockets.txt`, 'utf8').replace(/^\uFEFF/, '').split(/\r?\n/).filter(Boolean) : [];
const open = sockets.filter((s) => !/^(udp|tcp) (127\.0\.0\.1|::1):/.test(s));
check('every socket we own is bound to loopback', sockets.length && !open.length, open.length ? open.join('; ') : `${sockets.length} sockets`);
const passed = checks.filter((c) => c.ok).length;
writeFileSync(`${dir}/summary.json`, JSON.stringify({ passed, total: checks.length, checks, metrics }, null, 2));
for (const c of checks) console.log(`${c.ok ? 'PASS' : 'FAIL'}  ${c.name}  [${c.detail}]`);
console.log(JSON.stringify(metrics, null, 1));
console.log(`${passed}/${checks.length} checks passed`);
process.exit(passed === checks.length ? 0 : 1);
