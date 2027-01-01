#!/usr/bin/env python3
"""
Offline audio preparation for Calyx's Unreal 5.9 desktop hunt.

Reuses ONLY verified CC0 1.0 recordings already shipped in game/apps/client/public/sfx/
(documented in game/apps/client/public/sfx/CREDITS.md), applying gentle EQ, trimming,
layering and RMS loudness calibration via local FFmpeg to produce clean 48 kHz 16-bit
PCM WAV files in game/unreal/assets/sound/ ready for UE 5.9 import.

No downloads, no synthesis/generation, no music, no voice. Deterministic & idempotent.
"""

from __future__ import annotations

import array
import json
import math
import shutil
import subprocess
import sys
import wave
from dataclasses import dataclass
from pathlib import Path

SAMPLE_RATE = 48000
ROOT_DIR = Path(__file__).resolve().parent.parent  # game/unreal
GAME_DIR = ROOT_DIR.parent  # game
SFX_DIR = GAME_DIR / "apps" / "client" / "public" / "sfx"
OUT_DIR = ROOT_DIR / "assets" / "sound"


@dataclass(frozen=True)
class LayerSpec:
    source: str  # filename inside game/apps/client/public/sfx/
    rate: float = 1.0
    hp_hz: float = 0.0
    lp_hz: float = 0.0
    eq_filters: tuple[str, ...] = ()
    start_s: float = 0.0
    duration_s: float | None = None
    offset_s: float = 0.0
    gain_db: float = 0.0
    fade_in_s: float = 0.003
    fade_out_s: float = 0.045


@dataclass(frozen=True)
class CueSpec:
    asset_name: str  # e.g. SW_StepGrass_0
    category: str
    description: str
    target_rms_dbfs: float
    channels: int  # 1 (mono) or 2 (stereo)
    looping: bool
    layers: tuple[LayerSpec, ...]
    peak_ceiling_dbfs: float = -2.2
    trim_tail_db: float | None = None  # optional trailing silence trim for one-shots


# Provenance table copied verbatim from game/apps/client/public/sfx/CREDITS.md
SOURCE_ATTRIBUTION: dict[str, dict[str, str]] = {
    "ambience_forest.ogg": {
        "creator": "yorgen (AustralWaves)",
        "work": "Nature, Rain & Water Ambiences — 08_Autumn_Forest_Morasko.mp3 (00:37–01:06 loop)",
        "url": "https://opengameart.org/node/198326",
        "license": "CC0 1.0 Universal",
    },
    "step_grass_0.ogg": {
        "creator": "Joseph SARDIN (BigSoundBank)",
        "work": "Footsteps in short grass (#0854, 0.334–0.680 s)",
        "url": "https://bigsoundbank.com/steps-in-the-short-grass-s0854.html",
        "license": "CC0 1.0 Universal",
    },
    "step_grass_1.ogg": {
        "creator": "Joseph SARDIN (BigSoundBank)",
        "work": "Footsteps in short grass (#0854, 3.230–3.620 s)",
        "url": "https://bigsoundbank.com/steps-in-the-short-grass-s0854.html",
        "license": "CC0 1.0 Universal",
    },
    "step_grass_2.ogg": {
        "creator": "Joseph SARDIN (BigSoundBank)",
        "work": "Footsteps in short grass (#0854, 5.045–5.415 s)",
        "url": "https://bigsoundbank.com/steps-in-the-short-grass-s0854.html",
        "license": "CC0 1.0 Universal",
    },
    "step_grass_3.ogg": {
        "creator": "Joseph SARDIN (BigSoundBank)",
        "work": "Footsteps in short grass (#0854, 7.725–8.110 s)",
        "url": "https://bigsoundbank.com/steps-in-the-short-grass-s0854.html",
        "license": "CC0 1.0 Universal",
    },
    "step_grass_4.ogg": {
        "creator": "Joseph SARDIN (BigSoundBank)",
        "work": "Footsteps in short grass (#0854, 10.513–10.855 s)",
        "url": "https://bigsoundbank.com/steps-in-the-short-grass-s0854.html",
        "license": "CC0 1.0 Universal",
    },
    "step_trail_0.ogg": {
        "creator": "Joseph SARDIN and Axeline T. (BigSoundBank)",
        "work": "Footsteps on gravel #4 (#3216, from 0.126 s)",
        "url": "https://bigsoundbank.com/footsteps-on-gravels-4-s3216.html",
        "license": "CC0 1.0 Universal",
    },
    "step_trail_1.ogg": {
        "creator": "Joseph SARDIN and Axeline T. (BigSoundBank)",
        "work": "Footsteps on gravel #4 (#3216, from 1.593 s)",
        "url": "https://bigsoundbank.com/footsteps-on-gravels-4-s3216.html",
        "license": "CC0 1.0 Universal",
    },
    "step_trail_2.ogg": {
        "creator": "Joseph SARDIN and Axeline T. (BigSoundBank)",
        "work": "Footsteps on gravel #4 (#3216, from 2.333 s)",
        "url": "https://bigsoundbank.com/footsteps-on-gravels-4-s3216.html",
        "license": "CC0 1.0 Universal",
    },
    "step_stone_0.ogg": {
        "creator": "Joseph SARDIN (BigSoundBank)",
        "work": "Fast footsteps on concrete (#1318, 1.942–2.165 s)",
        "url": "https://bigsoundbank.com/fast-steps-on-concrete-s1318.html",
        "license": "CC0 1.0 Universal",
    },
    "step_stone_1.ogg": {
        "creator": "Joseph SARDIN (BigSoundBank)",
        "work": "Fast footsteps on concrete (#1318, 4.989–5.190 s)",
        "url": "https://bigsoundbank.com/fast-steps-on-concrete-s1318.html",
        "license": "CC0 1.0 Universal",
    },
    "step_stone_2.ogg": {
        "creator": "Joseph SARDIN (BigSoundBank)",
        "work": "Fast footsteps on concrete (#1318, 6.223–6.430 s)",
        "url": "https://bigsoundbank.com/fast-steps-on-concrete-s1318.html",
        "license": "CC0 1.0 Universal",
    },
    "step_stone_3.ogg": {
        "creator": "Joseph SARDIN (BigSoundBank)",
        "work": "Fast footsteps on concrete (#1318, 16.322–16.540 s)",
        "url": "https://bigsoundbank.com/fast-steps-on-concrete-s1318.html",
        "license": "CC0 1.0 Universal",
    },
    "step_stone_4.ogg": {
        "creator": "Joseph SARDIN (BigSoundBank)",
        "work": "Fast footsteps on concrete (#1318, 25.101–25.300 s)",
        "url": "https://bigsoundbank.com/fast-steps-on-concrete-s1318.html",
        "license": "CC0 1.0 Universal",
    },
    "cloth_0.ogg": {
        "creator": "Kenney (RPG Audio)",
        "work": "cloth1.ogg",
        "url": "https://kenney.nl/assets/rpg-audio",
        "license": "CC0 1.0 Universal",
    },
    "cloth_1.ogg": {
        "creator": "Kenney (RPG Audio)",
        "work": "cloth2.ogg",
        "url": "https://kenney.nl/assets/rpg-audio",
        "license": "CC0 1.0 Universal",
    },
    "cloth_2.ogg": {
        "creator": "Kenney (RPG Audio)",
        "work": "cloth3.ogg",
        "url": "https://kenney.nl/assets/rpg-audio",
        "license": "CC0 1.0 Universal",
    },
    "cloth_3.ogg": {
        "creator": "Kenney (RPG Audio)",
        "work": "cloth4.ogg",
        "url": "https://kenney.nl/assets/rpg-audio",
        "license": "CC0 1.0 Universal",
    },
    "reedbinder_lift.ogg": {
        "creator": "OwlStorm (Ashe Kirk) & peridactyloptrix (Freesound)",
        "work": "Robotics (#209017) + Servo noises (#188821) layered mechanical motor",
        "url": "https://freesound.org/people/OwlStorm/sounds/209017/ ; https://freesound.org/people/peridactyloptrix/sounds/188821/",
        "license": "CC0 1.0 Universal",
    },
    "relay_catch.ogg": {
        "creator": "peridactyloptrix (Freesound)",
        "work": "Servo noises (#188821, 62.36–62.91 s latch clip)",
        "url": "https://freesound.org/people/peridactyloptrix/sounds/188821/",
        "license": "CC0 1.0 Universal",
    },
}


def build_specs() -> list[CueSpec]:
    specs: list[CueSpec] = [
        # 1. Quiet forest texture (stereo loop)
        CueSpec(
            asset_name="SW_AmbienceForest",
            category="ambience",
            description="Quiet forest wind and distant birds stereo loop",
            target_rms_dbfs=-28.0,
            channels=2,
            looping=True,
            layers=(
                LayerSpec(
                    source="ambience_forest.ogg",
                    hp_hz=110.0,
                    lp_hz=7200.0,
                    fade_in_s=0.0,
                    fade_out_s=0.0,
                ),
            ),
            peak_ceiling_dbfs=-8.0,
        ),
    ]

    # 2. Real outdoor grass footsteps (5 variants, crisp turf blades, zero drum thump)
    for idx in range(5):
        specs.append(
            CueSpec(
                asset_name=f"SW_StepGrass_{idx}",
                category="footstep_grass",
                description=f"Real outdoor short-grass boot step variant {idx}",
                target_rms_dbfs=-23.5,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source=f"step_grass_{idx}.ogg",
                        hp_hz=135.0,
                        lp_hz=9200.0,
                        eq_filters=(
                            "equalizer=f=240:t=q:w=1.0:g=-1.8",
                            "equalizer=f=2400:t=q:w=1.0:g=1.0",
                        ),
                        fade_in_s=0.002,
                        fade_out_s=0.055,
                    ),
                ),
            )
        )

    # 3. Worn dirt/gravel trail footsteps (3 variants, used on worn clearing ring/path)
    for idx in range(3):
        specs.append(
            CueSpec(
                asset_name=f"SW_StepTrail_{idx}",
                category="footstep_trail",
                description=f"Packed dirt and gravel trail step variant {idx}",
                target_rms_dbfs=-24.5,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source=f"step_trail_{idx}.ogg",
                        hp_hz=210.0,
                        lp_hz=8200.0,
                        fade_in_s=0.003,
                        fade_out_s=0.065,
                    ),
                ),
            )
        )

    # 4. Weapon cues (swap, spear thrust, bow draw, bow release)
    specs.extend(
        [
            CueSpec(
                asset_name="SW_WeaponSwap",
                category="weapon",
                description="Quiet shoulder-strap leather and latch weapon swap",
                target_rms_dbfs=-22.5,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source="cloth_1.ogg",
                        rate=1.12,
                        hp_hz=380.0,
                        lp_hz=6400.0,
                        duration_s=0.25,
                        fade_in_s=0.006,
                        fade_out_s=0.065,
                    ),
                    LayerSpec(
                        source="relay_catch.ogg",
                        rate=1.06,
                        hp_hz=950.0,
                        lp_hz=5600.0,
                        duration_s=0.12,
                        offset_s=0.022,
                        gain_db=-10.0,
                        fade_in_s=0.003,
                        fade_out_s=0.04,
                    ),
                ),
            ),
            CueSpec(
                asset_name="SW_SpearAttack_0",
                category="weapon",
                description="Crisp spear forward thrust air/leather whoosh (variant 0)",
                target_rms_dbfs=-21.0,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source="cloth_0.ogg",
                        rate=1.28,
                        hp_hz=420.0,
                        lp_hz=6800.0,
                        duration_s=0.22,
                        fade_in_s=0.004,
                        fade_out_s=0.075,
                    ),
                ),
            ),
            CueSpec(
                asset_name="SW_SpearAttack_1",
                category="weapon",
                description="Crisp spear forward thrust air/leather whoosh (variant 1)",
                target_rms_dbfs=-21.0,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source="cloth_2.ogg",
                        rate=1.36,
                        hp_hz=440.0,
                        lp_hz=6800.0,
                        duration_s=0.21,
                        fade_in_s=0.004,
                        fade_out_s=0.070,
                    ),
                ),
            ),
            CueSpec(
                asset_name="SW_BowDraw",
                category="weapon",
                description="Soft bowstring tension and glove creak on entering aim/draw",
                target_rms_dbfs=-24.5,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source="cloth_3.ogg",
                        rate=0.82,
                        hp_hz=360.0,
                        lp_hz=2900.0,
                        duration_s=0.26,
                        fade_in_s=0.018,
                        fade_out_s=0.085,
                    ),
                ),
            ),
            CueSpec(
                asset_name="SW_BowRelease_0",
                category="weapon",
                description="Bowstring snap and arrow fletching loose (variant 0)",
                target_rms_dbfs=-20.5,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source="cloth_2.ogg",
                        rate=1.48,
                        hp_hz=640.0,
                        lp_hz=8500.0,
                        duration_s=0.15,
                        fade_in_s=0.002,
                        fade_out_s=0.055,
                    ),
                    LayerSpec(
                        source="relay_catch.ogg",
                        rate=1.52,
                        hp_hz=980.0,
                        lp_hz=7200.0,
                        duration_s=0.10,
                        offset_s=0.004,
                        gain_db=-5.0,
                        fade_in_s=0.002,
                        fade_out_s=0.038,
                    ),
                ),
            ),
            CueSpec(
                asset_name="SW_BowRelease_1",
                category="weapon",
                description="Bowstring snap and arrow fletching loose (variant 1)",
                target_rms_dbfs=-20.5,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source="cloth_3.ogg",
                        rate=1.54,
                        hp_hz=660.0,
                        lp_hz=8500.0,
                        duration_s=0.15,
                        fade_in_s=0.002,
                        fade_out_s=0.055,
                    ),
                    LayerSpec(
                        source="relay_catch.ogg",
                        rate=1.60,
                        hp_hz=1020.0,
                        lp_hz=7400.0,
                        duration_s=0.10,
                        offset_s=0.004,
                        gain_db=-5.5,
                        fade_in_s=0.002,
                        fade_out_s=0.038,
                    ),
                ),
            ),
        ]
    )

    # 5. ScrapHound machine cues (telegraph, body hit, jaw weakpoint hit, jaw break, machine down)
    specs.extend(
        [
            CueSpec(
                asset_name="SW_HoundTelegraph",
                category="machine",
                description="Clear ScrapHound attack windup mechanical servo spool",
                target_rms_dbfs=-19.0,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source="reedbinder_lift.ogg",
                        rate=1.14,
                        hp_hz=180.0,
                        lp_hz=4600.0,
                        eq_filters=("equalizer=f=1450:t=q:w=1.1:g=2.5",),
                        duration_s=0.62,
                        fade_in_s=0.015,
                        fade_out_s=0.095,
                    ),
                ),
            ),
            CueSpec(
                asset_name="SW_HoundHit_0",
                category="machine",
                description="Solid strike on ScrapHound armor chassis (variant 0)",
                target_rms_dbfs=-19.5,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source="step_stone_0.ogg",
                        rate=0.82,
                        hp_hz=110.0,
                        lp_hz=2100.0,
                        fade_in_s=0.002,
                        fade_out_s=0.055,
                    ),
                    LayerSpec(
                        source="relay_catch.ogg",
                        rate=0.96,
                        hp_hz=520.0,
                        lp_hz=3800.0,
                        duration_s=0.13,
                        offset_s=0.004,
                        gain_db=-4.0,
                        fade_in_s=0.002,
                        fade_out_s=0.045,
                    ),
                ),
            ),
            CueSpec(
                asset_name="SW_HoundHit_1",
                category="machine",
                description="Solid strike on ScrapHound armor chassis (variant 1)",
                target_rms_dbfs=-19.5,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source="step_stone_2.ogg",
                        rate=0.88,
                        hp_hz=115.0,
                        lp_hz=2200.0,
                        fade_in_s=0.002,
                        fade_out_s=0.055,
                    ),
                    LayerSpec(
                        source="relay_catch.ogg",
                        rate=1.05,
                        hp_hz=560.0,
                        lp_hz=4000.0,
                        duration_s=0.13,
                        offset_s=0.004,
                        gain_db=-4.5,
                        fade_in_s=0.002,
                        fade_out_s=0.045,
                    ),
                ),
            ),
            CueSpec(
                asset_name="SW_HoundJawHit",
                category="machine",
                description="Crisp high-contrast weakpoint hit on ScrapHound jaw",
                target_rms_dbfs=-18.8,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source="relay_catch.ogg",
                        rate=1.38,
                        hp_hz=720.0,
                        lp_hz=6400.0,
                        eq_filters=("equalizer=f=2200:t=q:w=1.2:g=2.5",),
                        duration_s=0.19,
                        fade_in_s=0.002,
                        fade_out_s=0.055,
                    ),
                    LayerSpec(
                        source="step_stone_3.ogg",
                        rate=1.18,
                        hp_hz=420.0,
                        lp_hz=5200.0,
                        offset_s=0.003,
                        gain_db=-4.0,
                        fade_in_s=0.002,
                        fade_out_s=0.045,
                    ),
                ),
            ),
            CueSpec(
                asset_name="SW_HoundJawBreak",
                category="machine",
                description="Distinct ScrapHound jaw weakpoint break and scrap scatter",
                target_rms_dbfs=-18.5,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source="relay_catch.ogg",
                        rate=1.44,
                        hp_hz=650.0,
                        lp_hz=6800.0,
                        duration_s=0.18,
                        fade_in_s=0.002,
                        fade_out_s=0.05,
                    ),
                    LayerSpec(
                        source="reedbinder_lift.ogg",
                        rate=0.84,
                        hp_hz=380.0,
                        lp_hz=2800.0,
                        duration_s=0.34,
                        offset_s=0.028,
                        gain_db=-2.0,
                        fade_in_s=0.008,
                        fade_out_s=0.095,
                    ),
                    LayerSpec(
                        source="step_trail_1.ogg",
                        rate=1.08,
                        hp_hz=500.0,
                        lp_hz=6400.0,
                        offset_s=0.040,
                        gain_db=-6.0,
                        fade_in_s=0.006,
                        fade_out_s=0.09,
                    ),
                ),
            ),
            CueSpec(
                asset_name="SW_HoundDown",
                category="machine",
                description="ScrapHound mechanical power-down and grounded collapse",
                target_rms_dbfs=-19.0,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source="reedbinder_lift.ogg",
                        rate=0.68,
                        hp_hz=95.0,
                        lp_hz=1700.0,
                        duration_s=0.72,
                        fade_in_s=0.012,
                        fade_out_s=0.18,
                    ),
                    LayerSpec(
                        source="step_stone_4.ogg",
                        rate=0.64,
                        hp_hz=85.0,
                        lp_hz=680.0,
                        offset_s=0.15,
                        gain_db=-3.0,
                        fade_in_s=0.004,
                        fade_out_s=0.08,
                    ),
                ),
            ),
        ]
    )

    # 6. Player hurt, mantle drop acquisition, and mantle equip/unequip
    specs.extend(
        [
            CueSpec(
                asset_name="SW_PlayerHurt",
                category="player",
                description="Restrained muffled impact and cloth recoil on player damage",
                target_rms_dbfs=-21.0,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source="step_stone_1.ogg",
                        rate=0.66,
                        hp_hz=85.0,
                        lp_hz=520.0,
                        fade_in_s=0.003,
                        fade_out_s=0.065,
                    ),
                    LayerSpec(
                        source="cloth_0.ogg",
                        rate=0.88,
                        hp_hz=260.0,
                        lp_hz=1450.0,
                        duration_s=0.22,
                        offset_s=0.010,
                        gain_db=-5.0,
                        fade_in_s=0.006,
                        fade_out_s=0.075,
                    ),
                ),
            ),
            CueSpec(
                asset_name="SW_MantleDrop",
                category="drop",
                description="Tactile woven mantle pickup and bright clasp catch",
                target_rms_dbfs=-21.0,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source="cloth_1.ogg",
                        rate=0.96,
                        hp_hz=280.0,
                        lp_hz=5200.0,
                        duration_s=0.34,
                        fade_in_s=0.010,
                        fade_out_s=0.095,
                    ),
                    LayerSpec(
                        source="relay_catch.ogg",
                        rate=1.26,
                        hp_hz=1100.0,
                        lp_hz=4600.0,
                        duration_s=0.17,
                        offset_s=0.045,
                        gain_db=-4.0,
                        fade_in_s=0.004,
                        fade_out_s=0.065,
                    ),
                ),
            ),
            CueSpec(
                asset_name="SW_MantleEquip",
                category="drop",
                description="Warm fabric settle and quiet clasp when equipping or removing mantle",
                target_rms_dbfs=-22.0,
                channels=1,
                looping=False,
                layers=(
                    LayerSpec(
                        source="cloth_2.ogg",
                        rate=0.90,
                        hp_hz=240.0,
                        lp_hz=4200.0,
                        duration_s=0.36,
                        fade_in_s=0.012,
                        fade_out_s=0.10,
                    ),
                    LayerSpec(
                        source="relay_catch.ogg",
                        rate=1.04,
                        hp_hz=850.0,
                        lp_hz=4200.0,
                        duration_s=0.13,
                        offset_s=0.055,
                        gain_db=-7.0,
                        fade_in_s=0.004,
                        fade_out_s=0.05,
                    ),
                ),
            ),
        ]
    )

    return specs


def find_ffmpeg() -> str:
    exe = shutil.which("ffmpeg")
    if exe:
        return exe
    raise RuntimeError("ffmpeg was not found on PATH; install FFmpeg to prepare sound WAVs.")


def decode_layer(ffmpeg: str, layer: LayerSpec, channels: int) -> list[float]:
    src = SFX_DIR / layer.source
    if not src.is_file():
        raise FileNotFoundError(f"Missing verified CC0 source recording: {src}")

    filters: list[str] = [f"aresample={SAMPLE_RATE}"]
    if abs(layer.rate - 1.0) > 1e-4:
        filters.append(f"asetrate={round(SAMPLE_RATE * layer.rate)}")
        filters.append(f"aresample={SAMPLE_RATE}")
    if layer.hp_hz > 0.0:
        filters.append(f"highpass=f={layer.hp_hz:g}:poles=2")
    if layer.lp_hz > 0.0:
        filters.append(f"lowpass=f={layer.lp_hz:g}:poles=2")
    filters.extend(layer.eq_filters)

    cmd = [ffmpeg, "-nostdin", "-loglevel", "error"]
    if layer.start_s > 0.0:
        cmd.extend(["-ss", f"{layer.start_s:.4f}"])
    cmd.extend(["-i", str(src)])
    if layer.duration_s is not None:
        # Specify output duration after rate scaling
        filters.append(f"atrim=0:{layer.duration_s:.4f}")
    cmd.extend(
        [
            "-af",
            ",".join(filters),
            "-ac",
            str(channels),
            "-ar",
            str(SAMPLE_RATE),
            "-f",
            "f32le",
            "-",
        ]
    )

    proc = subprocess.run(cmd, check=True, capture_output=True)
    buf = array.array("f")
    buf.frombytes(proc.stdout)
    samples = list(buf)
    frames = len(samples) // channels
    if frames == 0:
        raise RuntimeError(f"Decoded empty audio from {src}")

    # Normalize each layer to unit peak before relative gain_db mixing so mixes are predictable.
    peak = max(abs(x) for x in samples) or 1.0
    scale = (10.0 ** (layer.gain_db / 20.0)) / peak
    fade_in_frames = min(frames, int(round(layer.fade_in_s * SAMPLE_RATE)))
    fade_out_frames = min(frames, int(round(layer.fade_out_s * SAMPLE_RATE)))

    for f in range(frames):
        env = 1.0
        if fade_in_frames > 0 and f < fade_in_frames:
            env *= 0.5 - 0.5 * math.cos(math.pi * f / fade_in_frames)
        if fade_out_frames > 0 and f >= frames - fade_out_frames:
            rem = frames - 1 - f
            env *= 0.5 - 0.5 * math.cos(math.pi * rem / fade_out_frames)
        g = scale * env
        base = f * channels
        for ch in range(channels):
            samples[base + ch] *= g

    return samples


def soft_limit(x: float, ceiling: float) -> float:
    knee = ceiling * 0.82
    ax = abs(x)
    if ax <= knee:
        return x
    excess = (ax - knee) / max(1e-6, ceiling - knee)
    shaped = knee + (ceiling - knee) * math.tanh(excess)
    return math.copysign(min(ceiling, shaped), x)


def render_cue(ffmpeg: str, spec: CueSpec) -> dict[str, object]:
    decoded: list[tuple[int, list[float]]] = []
    total_frames = 0
    for layer in spec.layers:
        buf = decode_layer(ffmpeg, layer, spec.channels)
        off_frames = int(round(layer.offset_s * SAMPLE_RATE))
        layer_frames = len(buf) // spec.channels
        total_frames = max(total_frames, off_frames + layer_frames)
        decoded.append((off_frames, buf))

    mix = [0.0] * (total_frames * spec.channels)
    for off_frames, buf in decoded:
        base_out = off_frames * spec.channels
        for i, val in enumerate(buf):
            mix[base_out + i] += val

    # Measure integrated RMS and scale to target_rms_dbfs with transparent soft-knee peak guard.
    sq_sum = sum(x * x for x in mix)
    rms = math.sqrt(sq_sum / max(1, len(mix))) or 1e-6
    target_rms = 10.0 ** (spec.target_rms_dbfs / 20.0)
    ceiling = 10.0 ** (spec.peak_ceiling_dbfs / 20.0)
    gain = target_rms / rms

    # Second pass after soft limiting so loudness stays closely calibrated without harsh clipping.
    out_floats = [soft_limit(x * gain, ceiling) for x in mix]
    peak = max(abs(x) for x in out_floats) or 1e-6
    final_rms = math.sqrt(sum(x * x for x in out_floats) / max(1, len(out_floats))) or 1e-6

    pcm = array.array("h", [max(-32767, min(32767, int(round(x * 32767.0)))) for x in out_floats])
    out_path = OUT_DIR / f"{spec.asset_name}.wav"
    with wave.open(str(out_path), "wb") as wf:
        wf.setnchannels(spec.channels)
        wf.setsampwidth(2)
        wf.setframerate(SAMPLE_RATE)
        wf.writeframes(pcm.tobytes())

    return {
        "asset_name": spec.asset_name,
        "ue_path": f"/Game/Hunt/Sound/{spec.asset_name}",
        "wav_file": out_path.name,
        "category": spec.category,
        "description": spec.description,
        "channels": spec.channels,
        "sample_rate": SAMPLE_RATE,
        "duration_s": round(total_frames / SAMPLE_RATE, 3),
        "looping": spec.looping,
        "rms_dbfs": round(20.0 * math.log10(final_rms), 2),
        "peak_dbfs": round(20.0 * math.log10(peak), 2),
        "sources": [layer.source for layer in spec.layers],
    }


def write_credits(manifest: list[dict[str, object]]) -> None:
    used_sources: list[str] = []
    for entry in manifest:
        for src in entry["sources"]:  # type: ignore[index]
            if src not in used_sources:
                used_sources.append(src)

    lines = [
        "# Calyx Sound Credits & Provenance",
        "",
        "All WAV files in this directory are prepared offline by `scripts/sound_prep.py` from verified **CC0 1.0 Universal** recordings already shipped in `game/apps/client/public/sfx/` (canonical credits: `game/apps/client/public/sfx/CREDITS.md`).",
        "",
        "No paid assets, downloaded third-party packs, music, voice, or procedurally generated audio are used.",
        "",
        "## Source Recordings Used",
        "",
        "| Local Source (`apps/client/public/sfx/`) | Creator | Original Work | Source URL | License |",
        "| --- | --- | --- | --- | --- |",
    ]
    for src in used_sources:
        info = SOURCE_ATTRIBUTION[src]
        lines.append(
            f"| `{src}` | {info['creator']} | {info['work']} | {info['url']} | {info['license']} |"
        )

    lines.extend(
        [
            "",
            "## Prepared Unreal Assets (`/Game/Hunt/Sound/*`)",
            "",
            "| Asset | Category | Ch | Duration | RMS (dBFS) | Peak (dBFS) | Looping | Source(s) |",
            "| --- | --- | ---: | ---: | ---: | ---: | :---: | --- |",
        ]
    )
    for entry in manifest:
        srcs = ", ".join(f"`{s}`" for s in entry["sources"])  # type: ignore[index]
        lines.append(
            f"| `{entry['asset_name']}` | {entry['category']} | {entry['channels']} | "
            f"{entry['duration_s']:.3f}s | {entry['rms_dbfs']:.1f} | {entry['peak_dbfs']:.1f} | "
            f"{'yes' if entry['looping'] else 'no'} | {srcs} |"
        )

    (OUT_DIR / "CREDITS.md").write_text("\n".join(lines) + "\n", encoding="utf-8")


def prepare_all() -> list[dict[str, object]]:
    ffmpeg = find_ffmpeg()
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    specs = build_specs()
    manifest = [render_cue(ffmpeg, spec) for spec in specs]
    (OUT_DIR / "manifest.json").write_text(
        json.dumps(
            {
                "sample_rate": SAMPLE_RATE,
                "source_dir": "game/apps/client/public/sfx",
                "target_ue_folder": "/Game/Hunt/Sound",
                "assets": manifest,
            },
            indent=2,
        )
        + "\n",
        encoding="utf-8",
    )
    write_credits(manifest)
    return manifest


def main() -> int:
    manifest = prepare_all()
    print(f"Prepared {len(manifest)} WAV assets in {OUT_DIR}")
    for entry in manifest:
        print(
            f"  {entry['asset_name']:<20} {entry['channels']}ch "
            f"{entry['duration_s']:6.3f}s  RMS {entry['rms_dbfs']:6.2f} dBFS  "
            f"Peak {entry['peak_dbfs']:6.2f} dBFS  loop={entry['looping']}"
        )
    return 0


if __name__ == "__main__":
    sys.exit(main())
