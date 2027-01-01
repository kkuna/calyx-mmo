# Calyx Sound Credits & Provenance

All WAV files in this directory are prepared offline by `scripts/sound_prep.py` from verified **CC0 1.0 Universal** recordings already shipped in `game/apps/client/public/sfx/` (canonical credits: `game/apps/client/public/sfx/CREDITS.md`).

No paid assets, downloaded third-party packs, music, voice, or procedurally generated audio are used.

## Source Recordings Used

| Local Source (`apps/client/public/sfx/`) | Creator | Original Work | Source URL | License |
| --- | --- | --- | --- | --- |
| `ambience_forest.ogg` | yorgen (AustralWaves) | Nature, Rain & Water Ambiences — 08_Autumn_Forest_Morasko.mp3 (00:37–01:06 loop) | https://opengameart.org/node/198326 | CC0 1.0 Universal |
| `step_grass_0.ogg` | Joseph SARDIN (BigSoundBank) | Footsteps in short grass (#0854, 0.334–0.680 s) | https://bigsoundbank.com/steps-in-the-short-grass-s0854.html | CC0 1.0 Universal |
| `step_grass_1.ogg` | Joseph SARDIN (BigSoundBank) | Footsteps in short grass (#0854, 3.230–3.620 s) | https://bigsoundbank.com/steps-in-the-short-grass-s0854.html | CC0 1.0 Universal |
| `step_grass_2.ogg` | Joseph SARDIN (BigSoundBank) | Footsteps in short grass (#0854, 5.045–5.415 s) | https://bigsoundbank.com/steps-in-the-short-grass-s0854.html | CC0 1.0 Universal |
| `step_grass_3.ogg` | Joseph SARDIN (BigSoundBank) | Footsteps in short grass (#0854, 7.725–8.110 s) | https://bigsoundbank.com/steps-in-the-short-grass-s0854.html | CC0 1.0 Universal |
| `step_grass_4.ogg` | Joseph SARDIN (BigSoundBank) | Footsteps in short grass (#0854, 10.513–10.855 s) | https://bigsoundbank.com/steps-in-the-short-grass-s0854.html | CC0 1.0 Universal |
| `step_trail_0.ogg` | Joseph SARDIN and Axeline T. (BigSoundBank) | Footsteps on gravel #4 (#3216, from 0.126 s) | https://bigsoundbank.com/footsteps-on-gravels-4-s3216.html | CC0 1.0 Universal |
| `step_trail_1.ogg` | Joseph SARDIN and Axeline T. (BigSoundBank) | Footsteps on gravel #4 (#3216, from 1.593 s) | https://bigsoundbank.com/footsteps-on-gravels-4-s3216.html | CC0 1.0 Universal |
| `step_trail_2.ogg` | Joseph SARDIN and Axeline T. (BigSoundBank) | Footsteps on gravel #4 (#3216, from 2.333 s) | https://bigsoundbank.com/footsteps-on-gravels-4-s3216.html | CC0 1.0 Universal |
| `cloth_1.ogg` | Kenney (RPG Audio) | cloth2.ogg | https://kenney.nl/assets/rpg-audio | CC0 1.0 Universal |
| `relay_catch.ogg` | peridactyloptrix (Freesound) | Servo noises (#188821, 62.36–62.91 s latch clip) | https://freesound.org/people/peridactyloptrix/sounds/188821/ | CC0 1.0 Universal |
| `cloth_0.ogg` | Kenney (RPG Audio) | cloth1.ogg | https://kenney.nl/assets/rpg-audio | CC0 1.0 Universal |
| `cloth_2.ogg` | Kenney (RPG Audio) | cloth3.ogg | https://kenney.nl/assets/rpg-audio | CC0 1.0 Universal |
| `cloth_3.ogg` | Kenney (RPG Audio) | cloth4.ogg | https://kenney.nl/assets/rpg-audio | CC0 1.0 Universal |
| `reedbinder_lift.ogg` | OwlStorm (Ashe Kirk) & peridactyloptrix (Freesound) | Robotics (#209017) + Servo noises (#188821) layered mechanical motor | https://freesound.org/people/OwlStorm/sounds/209017/ ; https://freesound.org/people/peridactyloptrix/sounds/188821/ | CC0 1.0 Universal |
| `step_stone_0.ogg` | Joseph SARDIN (BigSoundBank) | Fast footsteps on concrete (#1318, 1.942–2.165 s) | https://bigsoundbank.com/fast-steps-on-concrete-s1318.html | CC0 1.0 Universal |
| `step_stone_2.ogg` | Joseph SARDIN (BigSoundBank) | Fast footsteps on concrete (#1318, 6.223–6.430 s) | https://bigsoundbank.com/fast-steps-on-concrete-s1318.html | CC0 1.0 Universal |
| `step_stone_3.ogg` | Joseph SARDIN (BigSoundBank) | Fast footsteps on concrete (#1318, 16.322–16.540 s) | https://bigsoundbank.com/fast-steps-on-concrete-s1318.html | CC0 1.0 Universal |
| `step_stone_4.ogg` | Joseph SARDIN (BigSoundBank) | Fast footsteps on concrete (#1318, 25.101–25.300 s) | https://bigsoundbank.com/fast-steps-on-concrete-s1318.html | CC0 1.0 Universal |
| `step_stone_1.ogg` | Joseph SARDIN (BigSoundBank) | Fast footsteps on concrete (#1318, 4.989–5.190 s) | https://bigsoundbank.com/fast-steps-on-concrete-s1318.html | CC0 1.0 Universal |

## Prepared Unreal Assets (`/Game/Hunt/Sound/*`)

| Asset | Category | Ch | Duration | RMS (dBFS) | Peak (dBFS) | Looping | Source(s) |
| --- | --- | ---: | ---: | ---: | ---: | :---: | --- |
| `SW_AmbienceForest` | ambience | 2 | 26.000s | -28.0 | -13.0 | yes | `ambience_forest.ogg` |
| `SW_StepGrass_0` | footstep_grass | 1 | 0.344s | -23.5 | -6.4 | no | `step_grass_0.ogg` |
| `SW_StepGrass_1` | footstep_grass | 1 | 0.387s | -23.5 | -3.2 | no | `step_grass_1.ogg` |
| `SW_StepGrass_2` | footstep_grass | 1 | 0.368s | -23.5 | -4.5 | no | `step_grass_2.ogg` |
| `SW_StepGrass_3` | footstep_grass | 1 | 0.404s | -23.5 | -8.6 | no | `step_grass_3.ogg` |
| `SW_StepGrass_4` | footstep_grass | 1 | 0.339s | -23.5 | -4.8 | no | `step_grass_4.ogg` |
| `SW_StepTrail_0` | footstep_trail | 1 | 0.332s | -24.7 | -2.2 | no | `step_trail_0.ogg` |
| `SW_StepTrail_1` | footstep_trail | 1 | 0.332s | -24.5 | -2.8 | no | `step_trail_1.ogg` |
| `SW_StepTrail_2` | footstep_trail | 1 | 0.332s | -24.6 | -2.3 | no | `step_trail_2.ogg` |
| `SW_WeaponSwap` | weapon | 1 | 0.250s | -22.6 | -2.2 | no | `cloth_1.ogg`, `relay_catch.ogg` |
| `SW_SpearAttack_0` | weapon | 1 | 0.220s | -21.5 | -2.2 | no | `cloth_0.ogg` |
| `SW_SpearAttack_1` | weapon | 1 | 0.210s | -21.0 | -2.6 | no | `cloth_2.ogg` |
| `SW_BowDraw` | weapon | 1 | 0.260s | -24.5 | -4.1 | no | `cloth_3.ogg` |
| `SW_BowRelease_0` | weapon | 1 | 0.150s | -20.5 | -2.6 | no | `cloth_2.ogg`, `relay_catch.ogg` |
| `SW_BowRelease_1` | weapon | 1 | 0.150s | -20.5 | -2.4 | no | `cloth_3.ogg`, `relay_catch.ogg` |
| `SW_HoundTelegraph` | machine | 1 | 0.617s | -19.0 | -2.6 | no | `reedbinder_lift.ogg` |
| `SW_HoundHit_0` | machine | 1 | 0.268s | -19.6 | -2.3 | no | `step_stone_0.ogg`, `relay_catch.ogg` |
| `SW_HoundHit_1` | machine | 1 | 0.233s | -19.6 | -2.2 | no | `step_stone_2.ogg`, `relay_catch.ogg` |
| `SW_HoundJawHit` | machine | 1 | 0.188s | -18.8 | -3.0 | no | `relay_catch.ogg`, `step_stone_3.ogg` |
| `SW_HoundJawBreak` | machine | 1 | 0.365s | -18.5 | -2.7 | no | `relay_catch.ogg`, `reedbinder_lift.ogg`, `step_trail_1.ogg` |
| `SW_HoundDown` | machine | 1 | 0.716s | -19.0 | -2.3 | no | `reedbinder_lift.ogg`, `step_stone_4.ogg` |
| `SW_PlayerHurt` | player | 1 | 0.333s | -21.4 | -2.2 | no | `step_stone_1.ogg`, `cloth_0.ogg` |
| `SW_MantleDrop` | drop | 1 | 0.340s | -21.1 | -2.2 | no | `cloth_1.ogg`, `relay_catch.ogg` |
| `SW_MantleEquip` | drop | 1 | 0.360s | -22.0 | -4.0 | no | `cloth_2.ogg`, `relay_catch.ogg` |
