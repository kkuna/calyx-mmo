"""Shared helper to compute honest server network traffic rates from cumulative net_stats samples.

Headless Unreal Engine NetDriver builds leave InBytesPerSecond/OutBytesPerSecond at 0,
while cumulative counters (inBytes, outBytes, inPkts, outPkts, inLost, outLost) advance
accurately. This helper derives interval rates exclusively by differencing valid monotonic
cumulative samples over actual monotonic wall-clock deltas, and separates the measured
rate window from cumulative totals since NetDriver creation.
"""
from __future__ import annotations

import math
from typing import Any


def _is_finite_number(val: Any) -> bool:
    return isinstance(val, (int, float)) and not isinstance(val, bool) and math.isfinite(val)


def _is_nonneg_int(val: Any) -> bool:
    return isinstance(val, int) and not isinstance(val, bool) and val >= 0


def _rnd(val: float | None, digits: int = 2) -> float | None:
    if val is None or not math.isfinite(val):
        return None
    return round(val, digits)


def summarize_net_stats(
    net_stats: list[dict[str, Any]],
    players: int | None = None,
    min_peak_dt_sec: float = 0.05,
) -> dict[str, Any] | None:
    """Summarize server net_stats events without inventing rates or extrapolating missing data.

    Returns None if there are no valid cumulative samples.
    When at least 2 valid monotonic samples span a positive wall delta:
      - Totals (`inTotal*`, `outTotal*`) report cumulative counters at the last valid sample
        (covering everything since NetDriver creation, including pre-GoTime joins).
      - Window metrics (`rateWindowSec`, `window*`, `mean*KiBps`, `mean*PktsPerSec`) report
        the exact delta from the first to the last valid monotonic sample divided by actual
        wall-clock delta.
      - Peak interval rates (`peakInKiBps`, `peakOutKiBps`) report the maximum rate across
        adjacent valid monotonic intervals with wall delta >= `min_peak_dt_sec`.
    When fewer than 2 valid monotonic samples exist, totals are still reported and all rate
    fields are None with `rateSource = "unavailable"`.
    """
    if not net_stats:
        return None

    monotonic: list[dict[str, Any]] = []
    skipped = 0
    for s in net_stats:
        if not isinstance(s, dict):
            skipped += 1
            continue
        wall = s.get("wall")
        in_b = s.get("inBytes")
        out_b = s.get("outBytes")
        if not (_is_finite_number(wall) and _is_nonneg_int(in_b) and _is_nonneg_int(out_b)):
            skipped += 1
            continue
        if monotonic:
            prev = monotonic[-1]
            if wall <= prev["wall"] or in_b < prev["inBytes"] or out_b < prev["outBytes"]:
                skipped += 1
                continue
        monotonic.append(s)

    if not monotonic:
        return None

    first = monotonic[0]
    last = monotonic[-1]
    total_in = last["inBytes"]
    total_out = last["outBytes"]
    in_pkts = last["inPkts"] if _is_nonneg_int(last.get("inPkts")) else None
    out_pkts = last["outPkts"] if _is_nonneg_int(last.get("outPkts")) else None
    in_lost = last["inLost"] if _is_nonneg_int(last.get("inLost")) else None
    out_lost = last["outLost"] if _is_nonneg_int(last.get("outLost")) else None

    result: dict[str, Any] = {
        "samples": len(net_stats),
        "validSamples": len(monotonic),
        "skippedSamples": skipped,
        "intervals": max(0, len(monotonic) - 1),
        "rateSource": "unavailable",
        # Cumulative counters since NetDriver creation (includes pre-GoTime startup/join traffic).
        "inTotalBytes": total_in,
        "outTotalBytes": total_out,
        "inTotalKiB": _rnd(total_in / 1024.0, 1),
        "outTotalKiB": _rnd(total_out / 1024.0, 1),
        "inTotalPackets": in_pkts if in_pkts is not None else 0,
        "outTotalPackets": out_pkts if out_pkts is not None else 0,
        "inTotalPacketsLost": in_lost if in_lost is not None else 0,
        "outTotalPacketsLost": out_lost if out_lost is not None else 0,
        # Rate window (first -> last valid monotonic sample, actual wall delta).
        "rateWindowSec": None,
        "windowInBytes": None,
        "windowOutBytes": None,
        "windowInKiB": None,
        "windowOutKiB": None,
        "meanInKiBps": None,
        "meanOutKiBps": None,
        "meanOutKiBpsPerClient": None,
        "peakInKiBps": None,
        "peakOutKiBps": None,
        "peakOutIntervalSec": None,
        "meanInPktsPerSec": None,
        "meanOutPktsPerSec": None,
    }

    if len(monotonic) < 2:
        return result

    window_sec = float(last["wall"]) - float(first["wall"])
    if not (math.isfinite(window_sec) and window_sec > 0.0):
        return result

    win_in = total_in - first["inBytes"]
    win_out = total_out - first["outBytes"]
    mean_in_kibps = (win_in / window_sec) / 1024.0
    mean_out_kibps = (win_out / window_sec) / 1024.0

    peak_in_kibps: float | None = None
    peak_out_kibps: float | None = None
    peak_out_dt: float | None = None
    for a, b in zip(monotonic, monotonic[1:]):
        dt = float(b["wall"]) - float(a["wall"])
        if dt < min_peak_dt_sec:
            continue
        in_rate = ((b["inBytes"] - a["inBytes"]) / dt) / 1024.0
        out_rate = ((b["outBytes"] - a["outBytes"]) / dt) / 1024.0
        if peak_in_kibps is None or in_rate > peak_in_kibps:
            peak_in_kibps = in_rate
        if peak_out_kibps is None or out_rate > peak_out_kibps:
            peak_out_kibps = out_rate
            peak_out_dt = dt

    mean_in_pps: float | None = None
    mean_out_pps: float | None = None
    if _is_nonneg_int(first.get("inPkts")) and in_pkts is not None and in_pkts >= first["inPkts"]:
        mean_in_pps = (in_pkts - first["inPkts"]) / window_sec
    if _is_nonneg_int(first.get("outPkts")) and out_pkts is not None and out_pkts >= first["outPkts"]:
        mean_out_pps = (out_pkts - first["outPkts"]) / window_sec

    result.update({
        "rateSource": "cumulative_delta",
        "rateWindowSec": _rnd(window_sec, 3),
        "windowInBytes": win_in,
        "windowOutBytes": win_out,
        "windowInKiB": _rnd(win_in / 1024.0, 1),
        "windowOutKiB": _rnd(win_out / 1024.0, 1),
        "meanInKiBps": _rnd(mean_in_kibps, 2),
        "meanOutKiBps": _rnd(mean_out_kibps, 2),
        "meanOutKiBpsPerClient": _rnd(mean_out_kibps / players, 2) if (players and players > 0) else None,
        "peakInKiBps": _rnd(peak_in_kibps, 2),
        "peakOutKiBps": _rnd(peak_out_kibps, 2),
        "peakOutIntervalSec": _rnd(peak_out_dt, 3),
        "meanInPktsPerSec": _rnd(mean_in_pps, 1),
        "meanOutPktsPerSec": _rnd(mean_out_pps, 1),
    })
    return result
