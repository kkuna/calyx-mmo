// Offline analyzer for the isolated UE5.9 Calyx ScrapHound hunt.
// Consumes server.jsonl and client1.jsonl..clientN.jsonl in <run-dir>, writes a JSON summary,
// and exits nonzero if any acceptance criterion fails. Zero external dependencies.
//
// Usage:
//   node scripts/check-hunt.mjs <run-dir> [--players=N] [--out=<path>] [--all-claim] [--strict-sockets] [--json]

import { existsSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

const args = process.argv.slice(2);
let runDir = null;
let expectedPlayers = null;
let outPath = null;
let requireAllClaim = false;
let strictSockets = false;
let jsonStdout = false;

for (const a of args) {
  if (a === '--all-claim') requireAllClaim = true;
  else if (a === '--strict-sockets') strictSockets = true;
  else if (a === '--json') jsonStdout = true;
  else if (a.startsWith('--players=')) expectedPlayers = Number(a.slice('--players='.length));
  else if (a.startsWith('--out=')) outPath = a.slice('--out='.length);
  else if (a === '--help' || a === '-h') {
    console.log('Usage: node scripts/check-hunt.mjs <run-dir> [--players=N] [--out=<path>] [--all-claim] [--strict-sockets] [--json]');
    process.exit(0);
  } else if (!a.startsWith('--') && !runDir) {
    runDir = a;
  } else {
    console.error(`Unknown argument: ${a}`);
    process.exit(2);
  }
}

if (!runDir) {
  console.error('Missing required <run-dir> argument.');
  process.exit(2);
}

const dir = resolve(runDir);
const summaryFile = outPath ? resolve(outPath) : join(dir, 'summary.json');

const r = (x, n = 1) => (Number.isFinite(x) ? +x.toFixed(n) : null);
const pct = (xs, p) => {
  const s = xs.filter(Number.isFinite).sort((a, b) => a - b);
  return s.length ? s[Math.min(s.length - 1, Math.floor(s.length * p))] : NaN;
};
const dist2D = (a, b) => Math.hypot(a[0] - b[0], a[1] - b[1]);

function loadJsonl(filePath) {
  if (!existsSync(filePath)) return { exists: false, lines: [], malformed: 0 };
  const raw = readFileSync(filePath, 'utf8').split(/\r?\n/);
  const lines = [];
  let malformed = 0;
  for (const line of raw) {
    const trimmed = line.trim();
    if (!trimmed) continue;
    if (!trimmed.endsWith('}')) {
      malformed++;
      continue;
    }
    try {
      lines.push(JSON.parse(trimmed));
    } catch {
      malformed++;
    }
  }
  return { exists: true, lines, malformed };
}

function discoverClientFiles(baseDir, expectN) {
  const found = new Map();
  if (existsSync(baseDir)) {
    for (const name of readdirSync(baseDir)) {
      const m = /^client(\d+)\.jsonl$/i.exec(name);
      if (m) found.set(Number(m[1]), join(baseDir, name));
    }
  }
  const indices = [...found.keys()].sort((a, b) => a - b);
  const count = Number.isInteger(expectN) && expectN > 0 ? expectN : Math.max(indices.length, 0);
  const result = [];
  for (let i = 1; i <= count; i++) {
    result.push({ idx: i, path: found.get(i) ?? join(baseDir, `client${i}.jsonl`) });
  }
  // Include any extra client logs beyond expectN if present
  for (const idx of indices) {
    if (idx > count) result.push({ idx, path: found.get(idx) });
  }
  return result;
}

function getHuntSamples(log) {
  return log.lines
    .filter((e) => e.ev === 'hunt' && typeof e.wall === 'number' && (typeof e.t !== 'number' || e.t >= -0.05))
    .sort((a, b) => a.wall - b.wall);
}

// Returns all samples in sorted `series` whose wall clock is in [wall - backSec, wall + fwdSec].
// Falls back to nearest sample if within 1.0s of the series end.
function windowSlice(series, wall, backSec = 0.55, fwdSec = 0.15) {
  if (!series.length) return [];
  const loT = wall - backSec;
  const hiT = wall + fwdSec;
  // Binary search first index >= loT
  let lo = 0;
  let hi = series.length;
  while (lo < hi) {
    const mid = (lo + hi) >> 1;
    if (series[mid].wall < loT) lo = mid + 1;
    else hi = mid;
  }
  const out = [];
  for (let i = lo; i < series.length && series[i].wall <= hiT; i++) {
    out.push(series[i]);
  }
  if (out.length) return out;
  // Check nearest boundary if within 1.0s
  const last = series[series.length - 1];
  if (wall > last.wall && wall - last.wall <= 1.0) return [last];
  const first = series[0];
  if (wall < first.wall && first.wall - wall <= 1.0) return [first];
  return [];
}

function checkMonotonicNonIncreasing(values) {
  for (let i = 1; i < values.length; i++) {
    if (values[i] > values[i - 1]) return { ok: false, jump: `${values[i - 1]}->${values[i]}` };
  }
  return { ok: true };
}

function extractPhaseSpans(samples, getter, minSamples = 2, minDurSec = 0.15) {
  const spans = [];
  let cur = null;
  for (const s of samples) {
    const name = getter(s);
    const active = typeof name === 'string' && name.length > 0 && name !== 'none';
    if (active) {
      if (cur && cur.name === name && s.wall - cur.endWall <= 0.35) {
        cur.endWall = s.wall;
        cur.count++;
      } else {
        if (cur) spans.push(cur);
        cur = { name, startWall: s.wall, endWall: s.wall, count: 1 };
      }
    } else if (cur) {
      spans.push(cur);
      cur = null;
    }
  }
  if (cur) spans.push(cur);
  return spans.filter((sp) => sp.count >= minSamples || sp.endWall - sp.startWall >= minDurSec);
}

function hasPhaseNear(samples, getter, name, startWall, endWall, padBack = 0.45, padFwd = 0.85) {
  const lo = startWall - padBack;
  const hi = endWall + padFwd;
  for (const s of samples) {
    if (s.wall < lo) continue;
    if (s.wall > hi) break;
    if (getter(s) === name) return true;
  }
  return false;
}

function hasEqToggleCycle(samples, seat) {
  // Looks for 1 -> 0 -> 1 on players[seat].eq after players[seat].mantle === 1
  let stage = 0; // 0: waiting for mantle=1 & eq=1, 1: waiting for eq=0, 2: waiting for eq=1
  for (const s of samples) {
    const p = s.players?.[seat];
    if (!p) continue;
    if (stage === 0 && p.mantle === 1 && p.eq === 1) stage = 1;
    else if (stage === 1 && p.mantle === 1 && p.eq === 0) stage = 2;
    else if (stage === 2 && p.mantle === 1 && p.eq === 1) return true;
  }
  return false;
}

function sampleRateHz(samples) {
  if (samples.length < 2) return 0;
  const span = samples[samples.length - 1].wall - samples[0].wall;
  return span > 0 ? (samples.length - 1) / span : 0;
}

const checks = [];
const metrics = {};
const check = (name, ok, detail) => checks.push({ name, ok: !!ok, detail });

// 1. Load server & client logs
const serverRaw = loadJsonl(join(dir, 'server.jsonl'));
// Match one complete hunt, and independently validate the next spawn. A downed
// machine cannot have gained health before an explicit server reset.
const kill = serverRaw.lines.find(e => e.ev === 'kill');
const reset = serverRaw.lines.find(e => e.ev === 'phase' && e.reset === 1 && e.from === 'Dead');
const fullServer = getHuntSamples(serverRaw);
const serverSamples = fullServer.filter(s => !reset || s.wall < reset.wall);
const clientFiles = discoverClientFiles(dir, expectedPlayers);
const clients = clientFiles.map((cf) => {
  const raw = loadJsonl(cf.path);
  const full = getHuntSamples(raw);
  const restart = raw.lines.find(e => e.ev === 'saw_phase' && e.from === 'Dead' && e.to !== 'Dead');
  const samples = full.filter(s => !restart || s.wall < restart.wall);
  const actions = raw.lines.filter((e) => e.ev === 'hunt_action');
  const me = samples.find((s) => typeof s.me === 'string' && s.me !== '?')?.me ?? null;
  return { idx: cf.idx, path: cf.path, exists: raw.exists, malformed: raw.malformed, samples, actions, me, full, restart };
});

const playerCount = Number.isInteger(expectedPlayers) && expectedPlayers > 0 ? expectedPlayers : clients.length;
const seats = clients.map((c) => c.me).filter(Boolean);
const uniqueSeats = [...new Set(seats)].sort();
const serverSpan = serverSamples.length >= 2 ? serverSamples[serverSamples.length - 1].wall - serverSamples[0].wall : 0;
const clientsReady =
  clients.length >= 1 &&
  clients.length === playerCount &&
  clients.every((c) => c.exists && !c.malformed && c.samples.length >= 15) &&
  uniqueSeats.length === playerCount;

const allSawAllPlayers =
  serverSamples.some((s) => (s.nPlayers ?? Object.keys(s.players ?? {}).length) >= playerCount) &&
  clients.every((c) => c.samples.some((s) => (s.nPlayers ?? Object.keys(s.players ?? {}).length) >= playerCount));

metrics.players_expected = playerCount;
metrics.seats = uniqueSeats;
metrics.server_samples = serverSamples.length;
metrics.duration_s = r((fullServer.at(-1)?.wall ?? 0) - (fullServer[0]?.wall ?? 0), 2);
metrics.sample_rate_hz = {
  server: r(sampleRateHz(serverSamples), 1),
  clients_min: r(Math.min(...clients.map((c) => sampleRateHz(c.samples))), 1),
  clients_median: r(pct(clients.map((c) => sampleRateHz(c.samples)), 0.5), 1),
};

check(
  'logs_complete',
  serverRaw.exists && !serverRaw.malformed && serverSamples.length >= 15 && serverSpan >= 2.0 && clientsReady && allSawAllPlayers,
  `server=${serverSamples.length} (${r(serverSpan, 1)}s), clients=${clients.filter((c) => c.exists).length}/${playerCount}, seats=[${uniqueSeats.join(',')}], allSawN=${allSawAllPlayers}`
);

if (serverSamples.length >= 2 && clientsReady) {
  const sHoundSamples = serverSamples.filter((s) => s.hound);
  const firstServer = sHoundSamples[0];
  const lastServer = sHoundSamples[sHoundSamples.length - 1];

  // Check recorded reset and require all clients that stayed through it to
  // agree on full HP, an intact jaw and unchanged armor ownership.
  const resetExpected = kill && fullServer.at(-1).wall - kill.wall > kill.resetSec + 0.5;
  if (reset || resetExpected || clients.some(c=>c.restart)) {
    const resetErrors = [];
    if (!reset || !kill || Math.abs(reset.t - kill.t - kill.resetSec) > 0.45 ||
        reset.hp !== reset.maxHp || reset.jawHp !== reset.maxJawHp || reset.to !== 'Patrol') {
      resetErrors.push('unexpected server respawn');
    }
    for (const c of clients) {
      if (reset && c.full.at(-1).wall < reset.wall && !c.restart && !resetExpected) continue;
      const start = c.restart;
      const after = start && c.full.find(s => s.wall >= start.wall && s.hound);
      const before = c.samples.at(-1);
      if (!reset || !start || !before?.hound?.dead || start.wall < reset.wall - 0.02 ||
          start.wall > reset.wall + 1 || start.hp !== reset.hp || start.jawHp !== reset.jawHp ||
          !after || after.hound.dead || after.hound.hp !== reset.hp || after.hound.jawHp !== reset.jawHp ||
          uniqueSeats.some(id => before.players[id]?.mantle !== after.players[id]?.mantle ||
                                 before.players[id]?.eq !== after.players[id]?.eq)) {
        resetErrors.push('invalid respawn on ' + c.me);
      }
    }
    check('respawn_agreement', !resetErrors.length, resetErrors.join(', ') || 'Full health and jaw restored, personal gear retained');
  }

  // 2. Spawn ring & anti-crowding check
  if (firstServer) {
    const firstFull = sHoundSamples.find((s) => Object.keys(s.players ?? {}).length >= playerCount) ?? firstServer;
    const initPlayers = Object.values(firstFull.players ?? {});
    const spawnDistsFromHound = initPlayers.map((p) => dist2D(p.p, firstFull.hound.p));
    const minSpawnFromHound = Math.min(...spawnDistsFromHound);
    const maxSpawnFromHound = Math.max(...spawnDistsFromHound);

    let initMinPairwise = Infinity;
    for (let i = 0; i < initPlayers.length; i++) {
      for (let j = i + 1; j < initPlayers.length; j++) {
        initMinPairwise = Math.min(initMinPairwise, dist2D(initPlayers[i].p, initPlayers[j].p));
      }
    }

    if (playerCount === 1) {
      metrics.spawn_ring_cm = { min: r(minSpawnFromHound, 0), max: r(maxSpawnFromHound, 0) };
      check('spawn_and_spread', minSpawnFromHound >= 600, `solo spawn=${r(minSpawnFromHound, 0)} cm from hound`);
    } else {
      const aliveSamples = sHoundSamples.filter((s) => !s.hound.dead && Object.keys(s.players ?? {}).length >= playerCount);
      const nnDists = [];
      let packedFrames = 0;
      for (const s of aliveSamples) {
        const pts = Object.values(s.players).map((p) => p.p);
        let cx = 0;
        let cy = 0;
        for (const p of pts) {
          cx += p[0];
          cy += p[1];
        }
        cx /= pts.length;
        cy /= pts.length;
        const maxFromCentroid = Math.max(...pts.map((p) => Math.hypot(p[0] - cx, p[1] - cy)));
        if (maxFromCentroid < 120) packedFrames++;

        for (let i = 0; i < pts.length; i++) {
          let best = Infinity;
          for (let j = 0; j < pts.length; j++) {
            if (i === j) continue;
            const d = dist2D(pts[i], pts[j]);
            if (d < best) best = d;
          }
          nnDists.push(best);
        }
      }
      const medNN = pct(nnDists, 0.5);
      const packedPct = aliveSamples.length ? (100 * packedFrames) / aliveSamples.length : 0;
      metrics.spawn_ring_cm = { min: r(minSpawnFromHound, 0), max: r(maxSpawnFromHound, 0), init_min_pairwise: r(initMinPairwise, 0) };
      metrics.combat_spread = { median_nearest_neighbor_cm: r(medNN, 1), packed_frames_pct: r(packedPct, 1) };
      check(
        'spawn_and_spread',
        minSpawnFromHound >= 600 && initMinPairwise >= 80 && medNN >= 85 && packedPct < 15,
        `spawn=${r(minSpawnFromHound, 0)}..${r(maxSpawnFromHound, 0)}cm, initPair=${r(initMinPairwise, 0)}cm, combatMedNN=${r(medNN, 0)}cm, packed=${r(packedPct, 1)}%`
      );
    }
  } else {
    check('spawn_and_spread', false, 'no hound samples on server');
  }

  // 3. Hound health progression & causal-window replication agreement
  const sMaxHp = firstServer?.hound?.maxHp ?? 0;
  const sHpVals = sHoundSamples.map((s) => s.hound.hp);
  const sHpMono = checkMonotonicNonIncreasing(sHpVals);
  const sHpReachedZero = sHpVals.length > 0 && sHpVals[sHpVals.length - 1] === 0 && sHpVals[0] > 0;

  let hpAgreeSamples = 0;
  let hpCheckedSamples = 0;
  const hpArrivalMs = [];
  const hpClientFailures = [];

  // Record first server wall time for each distinct HP drop level
  const serverHpDropTimes = new Map(serverRaw.lines.filter(e => e.ev === 'hit' && e.target === 'hound' && (!reset || e.wall < reset.wall)).map(e => [e.hp, e.wall]));
  for (const s of sHoundSamples) {
    if (!serverHpDropTimes.has(s.hound.hp)) serverHpDropTimes.set(s.hound.hp, s.wall);
  }

  for (const c of clients) {
    const ch = c.samples.filter((s) => s.hound);
    const vals = ch.map((s) => s.hound.hp);
    const mono = checkMonotonicNonIncreasing(vals);
    const maxOk = ch.length > 0 && ch[0].hound.maxHp === sMaxHp;
    const zeroOk = vals.length > 0 && vals[vals.length - 1] === 0;
    let cAgree = 0;
    let cCheck = 0;
    for (const s of ch) {
      const win = windowSlice(sHoundSamples, s.wall);
      if (!win.length) continue;
      cCheck++;
      const minW = Math.min(...win.map((w) => w.hound.hp));
      const maxW = Math.max(...win.map((w) => w.hound.hp));
      if (s.hound.hp >= minW && s.hound.hp <= maxW) cAgree++;
    }
    hpAgreeSamples += cAgree;
    hpCheckedSamples += cCheck;
    const rate = cCheck ? cAgree / cCheck : 0;
    if (!mono.ok || !maxOk || !zeroOk || rate < 0.98) {
      hpClientFailures.push(`${c.me}(mono=${mono.ok},max=${maxOk},end=${vals.at(-1)},agree=${r(rate * 100, 1)}%)`);
    }
    for (const [hpVal, sWall] of serverHpDropTimes.entries()) {
      if (hpVal === sMaxHp) continue;
      const firstC = ch.find((s) => s.hound.hp <= hpVal);
      if (firstC) hpArrivalMs.push((firstC.wall - sWall) * 1000);
    }
  }
  const hpAgreePct = hpCheckedSamples ? (100 * hpAgreeSamples) / hpCheckedSamples : 0;
  metrics.hound_hp = {
    maxHp: sMaxHp,
    finalHp: lastServer?.hound?.hp ?? null,
    agree_pct: r(hpAgreePct, 2),
    arrival_ms_median: r(pct(hpArrivalMs, 0.5), 1),
    arrival_ms_max: r(hpArrivalMs.length ? Math.max(...hpArrivalMs) : NaN, 1),
  };
  check(
    'hound_health_agreement',
    sMaxHp > 0 && sHpMono.ok && sHpReachedZero && hpClientFailures.length === 0,
    hpClientFailures.length
      ? `failures: ${hpClientFailures.join('; ')}`
      : `maxHp=${sMaxHp}->0, agree=${r(hpAgreePct, 2)}%, lagMed=${metrics.hound_hp.arrival_ms_median}ms`
  );

  // 4. Jaw weakpoint break & replication agreement
  const sMaxJaw = firstServer?.hound?.maxJawHp ?? 0;
  const sJawVals = sHoundSamples.map((s) => s.hound.jawHp);
  const sJawMono = checkMonotonicNonIncreasing(sJawVals);
  const sBreakSample = sHoundSamples.find((s) => s.hound.jawHp === 0);
  const jawBreakArrivalMs = [];
  const jawFailures = [];
  let jawAgree = 0;
  let jawChecked = 0;

  for (const c of clients) {
    const ch = c.samples.filter((s) => s.hound);
    const vals = ch.map((s) => s.hound.jawHp);
    const mono = checkMonotonicNonIncreasing(vals);
    const maxOk = ch.length > 0 && ch[0].hound.maxJawHp === sMaxJaw;
    const cBreak = ch.find((s) => s.hound.jawHp === 0);
    const delayMs = sBreakSample && cBreak ? (cBreak.wall - (serverRaw.lines.find(e => e.ev === 'break')?.wall ?? sBreakSample.wall)) * 1000 : NaN;
    if (Number.isFinite(delayMs)) jawBreakArrivalMs.push(delayMs);

    let cAgree = 0;
    let cCheck = 0;
    for (const s of ch) {
      const win = windowSlice(sHoundSamples, s.wall);
      if (!win.length) continue;
      cCheck++;
      const minW = Math.min(...win.map((w) => w.hound.jawHp));
      const maxW = Math.max(...win.map((w) => w.hound.jawHp));
      if (s.hound.jawHp >= minW && s.hound.jawHp <= maxW) cAgree++;
    }
    jawAgree += cAgree;
    jawChecked += cCheck;
    const rate = cCheck ? cAgree / cCheck : 0;
    const timingOk = Number.isFinite(delayMs) && delayMs >= -250 && delayMs <= 1000;
    if (!mono.ok || !maxOk || !cBreak || !timingOk || rate < 0.98) {
      jawFailures.push(`${c.me}(mono=${mono.ok},broken=${!!cBreak},lag=${r(delayMs, 0)}ms,agree=${r(rate * 100, 1)}%)`);
    }
  }
  const jawAgreePct = jawChecked ? (100 * jawAgree) / jawChecked : 0;
  metrics.jaw_break = {
    maxJawHp: sMaxJaw,
    break_t_s: sBreakSample ? r(sBreakSample.t ?? sBreakSample.elapsed, 2) : null,
    agree_pct: r(jawAgreePct, 2),
    arrival_ms_median: r(pct(jawBreakArrivalMs, 0.5), 1),
    arrival_ms_max: r(jawBreakArrivalMs.length ? Math.max(...jawBreakArrivalMs) : NaN, 1),
  };
  check(
    'jaw_break_agreement',
    sMaxJaw > 0 && sJawVals[0] > 0 && sJawMono.ok && !!sBreakSample && jawFailures.length === 0,
    jawFailures.length
      ? `failures: ${jawFailures.join('; ')}`
      : `maxJaw=${sMaxJaw}->0 at t=${metrics.jaw_break.break_t_s}s, agree=${r(jawAgreePct, 2)}%, lagMax=${metrics.jaw_break.arrival_ms_max}ms`
  );

  // 5. Hound death & replication agreement
  const sDeathSample = sHoundSamples.find((s) => s.hound.dead === 1);
  const sStayedDead = sDeathSample ? sHoundSamples.filter((s) => s.wall >= sDeathSample.wall).every((s) => s.hound.dead === 1) : false;
  const deathArrivalMs = [];
  const deathFailures = [];
  for (const c of clients) {
    const ch = c.samples.filter((s) => s.hound);
    const cDeath = ch.find((s) => s.hound.dead === 1);
    const stayed = cDeath ? ch.filter((s) => s.wall >= cDeath.wall).every((s) => s.hound.dead === 1) : false;
    const delayMs = sDeathSample && cDeath ? (cDeath.wall - (kill?.wall ?? sDeathSample.wall)) * 1000 : NaN;
    if (Number.isFinite(delayMs)) deathArrivalMs.push(delayMs);
    if (!cDeath || !stayed || !Number.isFinite(delayMs) || delayMs < -250 || delayMs > 1000) {
      deathFailures.push(`${c.me}(dead=${!!cDeath},stayed=${stayed},lag=${r(delayMs, 0)}ms)`);
    }
  }
  metrics.hound_death = {
    death_t_s: sDeathSample ? r(sDeathSample.t ?? sDeathSample.elapsed, 2) : null,
    arrival_ms_median: r(pct(deathArrivalMs, 0.5), 1),
    arrival_ms_max: r(deathArrivalMs.length ? Math.max(...deathArrivalMs) : NaN, 1),
  };
  check(
    'hound_death_agreement',
    !!sDeathSample && sStayedDead && deathFailures.length === 0,
    deathFailures.length
      ? `failures: ${deathFailures.join('; ')}`
      : `dead at t=${metrics.hound_death.death_t_s}s, lagMed=${metrics.hound_death.arrival_ms_median}ms, lagMax=${metrics.hound_death.arrival_ms_max}ms`
  );

  // 6. Weapon Q-swap replication & agreement
  const seatsSwappedToBow = uniqueSeats.filter((seat) => serverSamples.some((s) => s.players?.[seat]?.wp === 1));
  let wpAgree = 0;
  let wpChecked = 0;
  const wpFailures = [];

  // Durable weapon states seen on server per seat (held >= 3 samples)
  const serverDurableWeapons = new Map();
  for (const seat of uniqueSeats) {
    const held = new Set();
    let cur = null;
    let run = 0;
    for (const s of serverSamples) {
      const w = s.players?.[seat]?.wp;
      if (w === undefined) continue;
      if (w === cur) run++;
      else {
        cur = w;
        run = 1;
      }
      if (run >= 3) held.add(w);
    }
    serverDurableWeapons.set(seat, held);
  }

  for (const c of clients) {
    for (const seat of uniqueSeats) {
      let cAgree = 0;
      let cCheck = 0;
      const seenWeapons = new Set();
      for (const s of c.samples) {
        const p = s.players?.[seat];
        if (!p) continue;
        seenWeapons.add(p.wp);
        const win = windowSlice(serverSamples, s.wall);
        const serverWps = win.map((w) => w.players?.[seat]?.wp).filter((x) => x !== undefined);
        if (!serverWps.length) continue;
        cCheck++;
        if (serverWps.includes(p.wp)) cAgree++;
      }
      wpAgree += cAgree;
      wpChecked += cCheck;
      const rate = cCheck ? cAgree / cCheck : 0;
      const sFinal = serverSamples.findLast((s) => s.players?.[seat])?.players?.[seat]?.wp;
      const cFinal = c.samples.findLast((s) => s.players?.[seat])?.players?.[seat]?.wp;
      const missingDurable = [...(serverDurableWeapons.get(seat) ?? [])].filter((w) => !seenWeapons.has(w));
      if (rate < 0.98 || sFinal !== cFinal || missingDurable.length > 0) {
        wpFailures.push(`${c.me}->${seat}(agree=${r(rate * 100, 1)}%,final=${cFinal}/${sFinal},miss=[${missingDurable}])`);
      }
    }
  }
  const wpAgreePct = wpChecked ? (100 * wpAgree) / wpChecked : 0;
  metrics.weapon_agreement_pct = r(wpAgreePct, 2);
  check(
    'weapon_swap_agreement',
    seatsSwappedToBow.length === playerCount && wpFailures.length === 0,
    wpFailures.length
      ? `swappedToBow=${seatsSwappedToBow.length}/${playerCount}; ${wpFailures.slice(0, 5).join('; ')}`
      : `all ${playerCount} seats swapped to bow, agree=${r(wpAgreePct, 2)}% across ${clients.length * uniqueSeats.length} views`
  );

  // 7. Combat flow: bow jaw shots + spear finish where practical
  let bowJawDamageObserved = false;
  for (let i = 1; i < sHoundSamples.length; i++) {
    const prev = sHoundSamples[i - 1];
    const cur = sHoundSamples[i];
    if (cur.hound.jawHp < prev.hound.jawHp) {
      const anyBow = Object.values(cur.players ?? {}).some((p) => p.wp === 1) || Object.values(prev.players ?? {}).some((p) => p.wp === 1);
      if (anyBow) {
        bowJawDamageObserved = true;
        break;
      }
    }
  }
  const postBreakAliveSec =
    sBreakSample && sDeathSample ? sDeathSample.wall - sBreakSample.wall : 0;
  const spearFinishPractical = playerCount <= 2 || postBreakAliveSec >= 3.0;
  const spearCloseObserved = sHoundSamples.some((s) => {
    if (s.hound.dead) return false;
    if (sBreakSample && s.wall < sBreakSample.wall - 0.5) return false;
    return Object.values(s.players ?? {}).some((p) => p.wp === 0 && dist2D(p.p, s.hound.p) <= 320);
  });
  metrics.combat_flow = {
    bow_jaw_damage: bowJawDamageObserved,
    post_break_alive_s: r(postBreakAliveSec, 2),
    spear_finish_practical: spearFinishPractical,
    spear_close_observed: spearCloseObserved,
  };
  check(
    'combat_flow',
    bowJawDamageObserved && (!spearFinishPractical || spearCloseObserved),
    `bowJawDmg=${bowJawDamageObserved}, postBreakAlive=${r(postBreakAliveSec, 1)}s, spearClose=${spearCloseObserved} (required=${spearFinishPractical})`
  );

  // 8. The machine uses articulated components, and characters evaluate poses
  // in their animation proxy. Neither one plays UAnimMontage assets.
  const refPhases = extractPhaseSpans(sHoundSamples, s=>s.hound?.phase);
  const actionFailures = [];
  const phaseFailures = [];
  for (const c of clients) {
    for (const sp of refPhases) {
      if (!hasPhaseNear(c.samples, s=>s.hound?.phase, sp.name, sp.startWall, sp.endWall))
        phaseFailures.push(c.me + ' missed ' + sp.name);
    }
    for (const seat of uniqueSeats) {
      const attacks = new Set(serverSamples.map(s=>s.players?.[seat]?.atk).filter(n=>n>0));
      const poses = c.samples.map(s=>s.players?.[seat]).filter(p=>p && p.strike>=0 && p.strike<0.9);
      if (!attacks.size || !poses.some(p=>attacks.has(p.atk)) ||
          new Set(poses.map(p=>p.strike)).size < 2) {
        actionFailures.push(c.me + ' saw no evaluated strikes for ' + seat);
      }
    }
  }
  const phases = refPhases.map(s=>s.name);
  const hasBreakAndKill = phases.includes('Stagger') && phases.includes('Dead');
  metrics.procedural_animation = {phases, phaseErrors:phaseFailures, poseErrors:actionFailures};
  check('machine_phase_agreement', hasBreakAndKill && !phaseFailures.length,
    phaseFailures.slice(0,5).join(', ') || phases.join(' → '));
  check('attack_poses_evaluated', !actionFailures.length, actionFailures.slice(0,5).join(', ') ||
    'Local and remote attack poses evaluated in all ' + clients.length + ' views');

  // 9. Mantle drop claim (F) & toggle off/on replication agreement
  const deathWall = sDeathSample?.wall ?? Infinity;
  const serverClaimers = uniqueSeats.filter((seat) => {
    const firstClaim = serverSamples.find((s) => s.players?.[seat]?.mantle === 1);
    return firstClaim && firstClaim.wall >= deathWall - 0.25;
  });
  const claimCountOk =
    serverClaimers.length >= 1 &&
    (requireAllClaim ? serverClaimers.length === playerCount : serverClaimers.length === 1 || serverClaimers.length === playerCount);

  const mantleFailures = [];
  const mantleArrivalMs = [];
  let mantleAgree = 0;
  let mantleChecked = 0;

  for (const claimer of serverClaimers) {
    const sFirstClaim = serverSamples.find((s) => s.players?.[claimer]?.mantle === 1);
    const sToggled = hasEqToggleCycle(serverSamples, claimer);
    if (!sToggled) mantleFailures.push(`server did not observe eq 1->0->1 toggle for ${claimer}`);

    for (const c of clients) {
      const cFirstClaim = c.samples.find((s) => s.players?.[claimer]?.mantle === 1);
      if (!cFirstClaim) {
        mantleFailures.push(`${c.me} never saw mantle claim for ${claimer}`);
      } else if (sFirstClaim) {
        mantleArrivalMs.push((cFirstClaim.wall - sFirstClaim.wall) * 1000);
      }
      if (!hasEqToggleCycle(c.samples, claimer)) {
        mantleFailures.push(`${c.me} missed eq 1->0->1 toggle for ${claimer}`);
      }
    }
  }

  // Causal-window & final-state agreement for every (client, seat) on both mantle & eq
  for (const c of clients) {
    for (const seat of uniqueSeats) {
      let cAgree = 0;
      let cCheck = 0;
      for (const s of c.samples) {
        const p = s.players?.[seat];
        if (!p) continue;
        const win = windowSlice(serverSamples, s.wall, 0.6, 0.15);
        const sPairs = win.map((w) => w.players?.[seat]).filter(Boolean);
        if (!sPairs.length) continue;
        cCheck++;
        if (sPairs.some((sp) => sp.mantle === p.mantle && sp.eq === p.eq)) cAgree++;
      }
      mantleAgree += cAgree;
      mantleChecked += cCheck;
      const rate = cCheck ? cAgree / cCheck : 0;
      const sEnd = serverSamples.findLast((s) => s.players?.[seat])?.players?.[seat];
      const cEnd = c.samples.findLast((s) => s.players?.[seat])?.players?.[seat];
      const finalMatch = sEnd && cEnd && sEnd.mantle === cEnd.mantle && sEnd.eq === cEnd.eq;
      if (rate < 0.98 || !finalMatch) {
        mantleFailures.push(
          `${c.me}->${seat}(agree=${r(rate * 100, 1)}%,final=${cEnd?.mantle}/${cEnd?.eq} vs ${sEnd?.mantle}/${sEnd?.eq})`
        );
      }
    }
  }

  const mantleAgreePct = mantleChecked ? (100 * mantleAgree) / mantleChecked : 0;
  metrics.mantle = {
    claimers: serverClaimers,
    agree_pct: r(mantleAgreePct, 2),
    claim_arrival_ms_median: r(pct(mantleArrivalMs, 0.5), 1),
    claim_arrival_ms_max: r(mantleArrivalMs.length ? Math.max(...mantleArrivalMs) : NaN, 1),
  };
  check(
    'mantle_claim_and_toggle_agreement',
    claimCountOk && mantleFailures.length === 0,
    !claimCountOk
      ? `claimers=${serverClaimers.length}/${playerCount} (${serverClaimers.join(',')})`
      : mantleFailures.length
      ? mantleFailures.slice(0, 5).join('; ')
      : `claimers=[${serverClaimers.join(',')}], all completed 1->0->1 toggle, agree=${r(mantleAgreePct, 2)}%`
  );

  // 10. Performance & corrections summary metrics
  metrics.performance = {
    server_tick_ms_median: r(pct(serverSamples.map((s) => s.ms), 0.5), 2),
    server_tick_ms_p99: r(pct(serverSamples.map((s) => s.ms), 0.99), 2),
    clients: Object.fromEntries(
      clients.map((c) => {
        const last = c.samples.at(-1);
        return [
          c.me,
          {
            frame_ms_median: r(pct(c.samples.map((s) => s.ms), 0.5), 2),
            frame_ms_p99: r(pct(c.samples.map((s) => s.ms), 0.99), 2),
            cpu_ms_median: r(pct(c.samples.map((s) => s.cpu), 0.5), 2),
            gpu_ms_median: r(pct(c.samples.map((s) => s.gpu), 0.5), 2),
            corrections: last?.corr ?? 0,
            max_correction_cm: r(last?.corrMax ?? 0, 1),
          },
        ];
      })
    ),
  };
}

// Optional loopback socket check (always run if sockets.txt exists or --strict-sockets is passed)
const socketsFile = join(dir, 'sockets.txt');
if (strictSockets || existsSync(socketsFile)) {
  const sockets = existsSync(socketsFile)
    ? readFileSync(socketsFile, 'utf8')
        .replace(/^\uFEFF/, '')
        .split(/\r?\n/)
        .map((s) => s.trim())
        .filter(Boolean)
    : [];
  const nonLoopback = sockets.filter((s) => !/^(udp|tcp) (127\.0\.0\.1|::1):/.test(s));
  // Each independent test world needs its own UDP client endpoint. Multiple
  // player snapshots from a single connection cannot establish this.
  const peers = new Set(sockets.filter(s => /^udp [^ ]+ client\d+$/.test(s)).map(s => s.split(' ')[1]));
  if (strictSockets) check(
    'distinct_client_endpoints',
    peers.size >= playerCount && sockets.some(s => /^udp [^ ]+ server$/.test(s)),
    `${peers.size} distinct client UDP endpoints for ${playerCount} players`
  );
  check(
    'sockets_loopback',
    sockets.length > 0 && nonLoopback.length === 0,
    nonLoopback.length ? nonLoopback.join('; ') : `${sockets.length} loopback socket(s)`
  );
}

const passed = checks.filter((c) => c.ok).length;
const summary = {
  passed,
  total: checks.length,
  ok: passed === checks.length,
  runDir: dir,
  checks,
  metrics,
};

writeFileSync(summaryFile, JSON.stringify(summary, null, 2) + '\n', 'utf8');

if (jsonStdout) {
  console.log(JSON.stringify(summary, null, 2));
} else {
  for (const c of checks) {
    console.log(`${c.ok ? 'PASS' : 'FAIL'}  ${c.name}  [${c.detail}]`);
  }
  console.log(`${passed}/${checks.length} checks passed (summary: ${summaryFile})`);
}

process.exit(passed === checks.length ? 0 : 1);
