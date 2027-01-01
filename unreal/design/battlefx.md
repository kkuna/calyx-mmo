# Combat effects

The light of the spear and bow skills. All of it is original project work made by arithmetic: four small meshes, one 256 px noise texture and four unlit materials in `/Game/Hunt/BattleFx`. The dome keeps the browser's idea of a husk of six petals, drawn here along the edges of a six-sided lattice.

## Calls

```cpp
BattleFx = CreateDefaultSubobject<UCalyxBattleFx>(TEXT("BattleFx"));

BattleFx->Present(Dt, Action, ActionAge, DomeTimeLeft, DomeCenter, ShieldTimeLeft); // every client tick, for every character
BattleFx->Arrow(Action, Start, End, Flight);                                        // once per arrow, so three times for a volley
BattleFx->Impact(Action, At, Normal, bWeak);                                        // once when it lands
```

| Moment | What shows |
| --- | --- |
| Aegis Dome | Cells light from the ground to the crown in 0.45 s. Petals, a clean line on the ground at exactly `RadiusCm`, and short roots pointing inwards. The middle stays clear. Over the last 0.7 s it goes out from the crown down. |
| Shield | A faint outline round the character. Hidden inside any dome, which already says the same thing. |
| Pulse Taunt | A low wave runs out to `RadiusCm`. Chevrons behind it point back at the caster. |
| Shock Lunge | A thrust of light at spear height and two low trails beside the feet, which are what its own player sees. |
| Arc Slam | Cracks tear forward over `ReachCm` and `HalfAngleDeg`, along the character's facing. |
| Fire | Tongues of flame, then a fireball with embers |
| Frost | Swept barbs, a six-armed flake, then falling shards |
| Tear | Two crossing threads and a ringing hoop. It hums where it lands, then a double ring bursts. |
| Volley | Slim gold dashes, small gold sparks |
| Weak spot | Gold sparks inside a gold hoop |

Each has its own shape, so none depends on colour alone. Turquoise belongs to the players. Nothing uses the red and ember of a machine's warning.

## Rules for the caller

- **Strikes.** The taunt, slam and lunge start from `Present` when `ActionAge` passes `WindupSec`. Reset `Action` to `None`, or send the next age from 0. An age that falls by more than 0.25 s is a new action. One first seen over 0.35 s late is skipped.
- **Everyone has to hear about it.** `Impact` and `Arrow` draw only on the machine that calls them. Other players see a hit only if it reaches their client too.
- **Tear.** Call `Impact(Tear)` when the arrow lands. The blast follows after `BlastDelaySec`. A second call for the blast, within 1.5 m and 0.35 s of its time, is the same blast and never doubles it.
- **Burning.** Do not call `Impact(Fire)` for burn ticks. Each call is a full fireball.
- **Dome.** Send this character's own dome only. `DomeCenter` may be the capsule's middle or the feet: the floor is found below it. Someone who arrives late finds the dome standing. If the time drops to 0 early, it closes in 0.45 s.
- **Shield.** Short top-ups under 0.1 s do not start the outline.
- **Hiding.** Pieces belong to the character. Hiding the whole actor or destroying it takes a standing dome along. On defeat, hide its meshes instead.
- **Raised ground.** Rings follow the terrain. On the plinth or a fallen block they lie flat at that height and overhang its edge. In the creek they follow the bed.

## Cost

- An effect is sent to the GPU once, when it starts. Its shaders run on the clock, so nothing is updated per spark or per frame. `Present` only retires pieces, and moves the small light while it is lit.
- At most 14 pieces for one character, made on first use: dome 2, waves 2, shield 1, tapes 5, bursts 4. When all of a kind are busy, the one nearest its end is reused.
- Dome 1,464 triangles, ground ring 3,552, tape 74, burst 60. No shadows, collision, navigation or Lumen.
- One light without shadows per character, only for fire, frost and tear within 35 m of the camera, and at most six in the world.
- Strikes and hits beyond 70 m are skipped. Other players' are drawn at 65%. Domes that stand together each dim, down to 40%.
- One 280 x 160 height map for the whole valley out to the depot, a value every 70 cm, filled from `ReachTraversal::SurfaceZ` in a few ms with the first character. Its corner and size stand in both `CalyxBattleFx.cpp` and `LIFT` in `battlefx_import.py`. Build and import together when they change. All rings share it and one material instance.
- A dedicated server or `-nullrhi` client returns from every call before it loads anything.

## Rebuilding

From `game/unreal`:

1. `python scripts/battlefx_build.py` writes the meshes and the texture. 1 second.
2. `python scripts/battlefx_check.py` checks sizes, runs the importer twice against a stand-in editor, compiles every shader text and the C++ for syntax. 3 seconds.
3. `python scripts/local_runtime.py battlefx_import.py` creates `/Game/Hunt/BattleFx`. `battlefx_ground_import.py` in its place rebuilds `M_BattleFxGround` and nothing else, as does `-battlefxgroundonly` on the editor's command line.
4. `scripts/battlefx_preview.py` in Blender draws 20 views with the real shader text to `assets/battlefx/preview`, half of them over a captured frame of the valley. 13 seconds.

To tune brightness, change the one `Glow` value in `battlefx_import.py` and import again. It is 2.4. The preview has the same number.

## Still to judge in the game

The preview has no bloom, fog, motion or engine anti-aliasing. Check brightness in sun and shade, the dome from inside while aiming, thin trails in fast camera turns, and the frame time with several domes overlapping on a modest GPU.
