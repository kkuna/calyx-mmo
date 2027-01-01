# Calyx asset credits and licenses

This build ships all fonts, models, motion tables and sound recordings locally as static files.

## Motion capture

The Seeker’s walking, striding, jogging and running gait tables were retargeted from 15 human motion captures, with the fastest gait adapted for sprinting.

The data used in this project was obtained from [mocap.cs.cmu.edu](https://mocap.cs.cmu.edu/). The database was created with funding from NSF EIA-0196217.

The source files are Bruce Hahne’s 2010 BVH conversion of the original ASF/AMC captures from the [una-dinosauria/cmu-mocap](https://github.com/una-dinosauria/cmu-mocap) mirror (captures `09_01`, `09_05`, `09_06`, `16_21`, `16_22`, `16_35`, `16_36`, `16_45`, `16_46`, `16_47`, `16_58`, `35_17`, `35_24`, `127_07` and `127_08`).

## Sound recordings

The 30 Ogg Vorbis recordings in `sfx/` are derived from [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) audio by OwlStorm (Ashe Kirk) and peridactyloptrix on Freesound, Joseph SARDIN and Axeline T. on BigSoundBank, Kenney (RPG Audio), yorgen (AustralWaves) on OpenGameArt and rubberduck on OpenGameArt. Web Audio provides procedural wind, jump and dodge layers, spatial positioning, relay signals and load-time fallbacks.

See [sfx/CREDITS.md](sfx/CREDITS.md) for file-by-file attributions, edits and source links.

## Fonts

The desktop interface bundles two open-source font families under the SIL Open Font License, Version 1.1:

| Font | Copyright | License file |
| --- | --- | --- |
| [Cinzel](https://github.com/NDISCOVER/Cinzel) | Copyright 2020 The Cinzel Project Authors | [licenses/cinzel.txt](licenses/cinzel.txt) |
| [Plus Jakarta Sans](https://github.com/tokotype/PlusJakartaSans) | Copyright 2020 The Plus Jakarta Sans Project Authors | [licenses/plus-jakarta-sans.txt](licenses/plus-jakarta-sans.txt) |

## Character, 3D models and visuals

- **Seeker character and `models/seeker-head.glb`** · Original Calyx character design. The bundled head mesh (`models/seeker-head.glb`) was built from a prior Tripo Studio head sculpt and reworked locally in Blender (remeshed, decimated, fitted with rebuilt eyelids, lashes and neck seam, and baked to embedded textures). The Seeker’s rig, body, eyes, outfit, woven crown, spool guards and weapons are original Calyx assets authored in code.
- **Weaver’s workshop (`models/waystation.glb`)** · Original Calyx model and textures built locally in Blender with no third-party assets.
- **World, machines and icon (`calyx.svg`)** · The Emerald Reach terrain, vegetation, ruins, Reedbinder machine and `calyx.svg` icon are original Calyx assets authored in code.
