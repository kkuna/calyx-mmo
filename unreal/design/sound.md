# Sound in the Reach

The game uses edited field recordings from the [local CC0 library](../assets/sound/CREDITS.md). The current build uses five grass and three gravel recordings. It lowers the pitch of grass steps in the creek and raises the pitch of gravel on stone. The [next sound pass](combat-audio.md#6-remaining-audio-follow-ups-separate-assetscript-pass) can use the separate local recordings for those surfaces. The [combat mix](combat-audio.md) leaves room for incoming attacks. The desktop launchers play one mix even with multiple local clients.

## Listening checks

Walk from the clearing over the stone steps and into shallow water. Listen for the change of surface as the foot lands. Stand still, shuffle, sprint and stop. A foot that stays planted should be silent. Nearby combat should leave enough room to hear a shot or a warning. Listen again while approaching the group from behind.

[HuntSoundComponent.cpp](../Calyx/Source/Calyx/HuntSoundComponent.cpp) limits footfalls to two simultaneous voices, local combat to three and shared combat to four. It varies the selected sample and trims overlapping hits. These are separate limits for each group. Headless tests run silently and cannot verify the listening experience.

## Rebuilding the library

Git LFS holds the prepared WAV files and the game sound assets. A normal checkout already has the imported cues. To change the preparation, run these commands from `game/unreal` with the game closed. The preparation uses the local FFmpeg executable.

```powershell
python.exe scripts/sound_prep.py
python.exe scripts/local_runtime.py sound_import.py
```

[Preparation](../scripts/sound_prep.py) trims, layers, filters and level-matches the source clips into 48 kHz 16-bit WAVs. The [manifest](../assets/sound/manifest.json) and credits record the source and edit of each cue. [Import](../scripts/sound_import.py) creates the matching sounds under `/Game/Hunt/Sound`. There is no API request during play.

### Verified CC0 1.0 Source Recordings

| Source (`game/apps/client/public/sfx/`) | Creator | Original Work | License |
| --- | --- | --- | --- |
| `ambience_forest.ogg` | yorgen (AustralWaves) | *Nature, Rain & Water Ambiences* — `08_Autumn_Forest_Morasko.mp3` (26s stereo loop) | CC0 1.0 |
| `step_grass_0..4.ogg` | Joseph SARDIN (BigSoundBank) | *Footsteps in short grass* (`#0854`) | CC0 1.0 |
| `step_trail_0..2.ogg` | Joseph SARDIN & Axeline T. (BigSoundBank) | *Footsteps on gravel #4* (`#3216`) | CC0 1.0 |
| `step_stone_0..4.ogg` | Joseph SARDIN (BigSoundBank) | *Fast footsteps on concrete* (`#1318`) | CC0 1.0 |
| `cloth_0..3.ogg` | Kenney | *RPG Audio* (`cloth1..4.ogg`) | CC0 1.0 |
| `reedbinder_lift.ogg` | OwlStorm (Ashe Kirk) & peridactyloptrix (Freesound) | *Robotics* (`#209017`) + *Servo noises* (`#188821`) | CC0 1.0 |
| `relay_catch.ogg` | peridactyloptrix (Freesound) | *Servo noises* (`#188821`, latch segment) | CC0 1.0 |

Full URLs, per-asset measurements, and cut details are preserved in `assets/sound/CREDITS.md` (and canonically in `game/apps/client/public/sfx/CREDITS.md`).

---
