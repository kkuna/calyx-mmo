# Ground warnings

The shapes a boss draws on the floor before it strikes. Original project work: one mesh of 258 triangles and one unlit material in `/Game/Hunt/Tells`. The only thing borrowed is the noise texture of the [combat effects](battlefx.md). `UHuntTelegraph` knows nothing about bosses, damage or timing.

## Calls

```cpp
Tell = NewObject<UHuntTelegraph>(this);   // one for each warning that can be up at the same time
Tell->RegisterComponent();

// every rendered frame, one of these
Tell->ShowCircle(Origin, RadiusCm, Progress);
Tell->ShowSector(Origin, Yaw, MinYaw, MaxYaw, LengthCm, Progress);      // -55, 55  or 0, 55  or -55, 0
Tell->ShowLane(Origin, Yaw, LengthCm, HalfWidthCm, Progress);
Tell->ShowShared(Origin, RadiusCm, Progress);
Tell->Hide();
```

- `Origin` is in world space and its Z is the floor. Pass the ground, not the middle of a capsule.
- `Yaw` is world yaw in degrees. `MinYaw` and `MaxYaw` count from it, positive to the right.
- A sector's `Origin` is its point. A lane's is the middle of its near end.
- `Progress` is `(ServerNow - Start) / (Strike - Start)`. It is clamped and used as it is, so a late joiner sees the right moment.

| Warning | Colour | What shows | At 1 |
| --- | --- | --- | --- |
| Circle | Red | One rim with teeth pointing out. Cracks light up from the middle. | The fill meets the rim |
| Sector | Red | Two straight sides and an arc. Breath streams out from the point. | The fill meets the arc |
| Lane | Red | A rectangle with flat ends. Arrowheads run the way the charge goes. | The fill meets the far end |
| Shared | Gold | Two rims with arrowheads drifting in. The middle stays clear. | The closing ring meets the small one |

The whole outline is there from the first frame. The fill is the clock. Over the last quarter the rim grows and brightens once, and nothing flashes. Red tells people to leave and gold to gather, and each has its own shape, so none depends on colour alone. Turquoise stays with the players.

## Where the edge is

- The outer side of the bright rim is the edge. Lines too thin for the screen grow inwards, never out. A dark line just outside sets it off from pale dust.
- The sheet clears the floor by 2.5 cm, but every point slides up along its own line of sight. On screen it stays where it would be at 0 cm, so there is no shift at shallow angles. Stones that stand more than 2.5 cm above `Origin` poke through.
- Measured at a slant on all four shapes, and on both one-sided sectors: the light stops within 0.35 cm of the true edge.
- A light 10 cm high stands on the edge for shallow views. It is faint, and it is not the edge.
- Boots and hooves hide the ground light behind them. Only the lowest 2.5 cm can be tinted.

## Rules for the caller

- **Hide is instant.** Call it on the strike and on a cancelled cast. Impact effects belong to the boss.
- **Hide from the start.** The first call loads the art and creates the piece, hidden. That keeps the load out of the first cast.
- **Hiding the actor** hides its warnings. Destroying it removes them.
- **Bad numbers** hide the warning: not finite, under 5 cm, or a sector with no width. So does a sector whose two sides have both gone.
- **Missing art** logs one warning and draws nothing. Run the import before testing a fight.
- **Flat floors only.** It does not follow terrain.

## Cost

One draw call for each warning, without shadows, collision, navigation or Lumen. Every warning uses the same material, with no instances. One number is sent each frame, and the other nine only when the shape changes. Nothing is allocated from frame to frame. Two texture reads per pixel. Dedicated servers and `-nullrhi` clients return before loading anything.

## Rebuilding

From `game/unreal`:

1. `python scripts/tells_check.py` runs the importer twice against a stand-in editor, compiles the shaders for D3D12 and D3D11, compares the numbers C++ sends with those the shader reads, and compiles the C++ for syntax. 5 seconds.
2. `python scripts/local_runtime.py tells_import.py` creates `/Game/Hunt/Tells`. It needs `/Game/Hunt/BattleFx`.
3. `scripts/tells_preview.py` in Blender measures the edges and draws each warning at three moments to `assets/tells/preview`. Pass `edges`, `top` or view names for one part. Run one at a time, as several together can exhaust the memory.

To tune brightness, change the one `Glow` value in `tells_import.py` and import again. It is 2.4, the same as the combat effects.

## Still to judge in the game

The preview has no bloom, fog, moving camera or engine anti-aliasing, and its yard is a stand-in. Check the rim in the real yard in sun and shade, thin far edges while the camera turns, the boss's dust over the sector, and several warnings at once with 20 players' effects.
