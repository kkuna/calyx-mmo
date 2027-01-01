# The relay and its trail

The practice trail at the hunting ground, carried over from the paused [browser build](../../README.md#threejs-reference): three guide beacons, woken by walking up to them, and the broken ring that answers. Local to each player. Nothing is saved, replicated or solid.

## Mechanics

- **Waking:** a beacon wakes when the player's feet come within 2.15 m across the ground. No button. Any order counts.
- **Height:** feet may be 75 cm below the beacon's foot or 2.6 m above it. The beacon on the plinth cannot be woken from the meadow below.
- **Guide:** the goal is always the nearest sleeping beacon.
- **Reset:** all three sleep again. A beacon the player is standing at stays asleep until they step away, so a reset while a respawn is still on its way is not undone.
- **Players:** every local player has their own run. The world is drawn once, so its lights follow the first local player.

| Beacon | Name | Foot | Where |
| --- | --- | --- | --- |
| A | Meadow | 1790, -1050 | Past the low wall, on the way to the creek |
| B | Creek bend | 2700, -190 | Near bank, in front of the ring's left foot |
| C | High terrace | 3603, 186, 138 | Front edge of the plinth, 1.4 m to the left of the way up |

A and B settle on the ground's collision when the relay is built.

## What the player sees

| Moment | Response |
| --- | --- |
| Asleep | Turquoise beacon with a soft shaft over it, drawn within 15 m of the stone. The ring's inlay is lit at its resting brightness |
| A beacon wakes | It flashes and turns amber, its shaft swells once and thins away, a ripple crosses the grass and a few sparks lift off. The ring brightens in answer |
| First | The plinth's circuit brightens |
| Second | The inner armature brightens. It turns faster with every beacon |
| Third | The ring surges. A light and sixteen glints climb to the break, a shockwave crosses the creek, and a 36 m shaft rises from the seed |
| After | The ring stays bright, with embers spiralling through it, until a reset |

Differences from the browser version: light rises through the plinth, armature and ring as whole pieces, because the relay material has one brightness for each mesh. Ripples stay turquoise. Sounds are not part of this.

## Files

| File | Job |
| --- | --- |
| `RelayLandmark.h` | The public calls |
| `RelayLandmark.cpp` | Placement, names and resting brightness, all at the top |
| `RelayTrailRun.h` | The rules, as plain state |
| `RelayTrail.h/.cpp` | Follows local players, moves the light and sparks |

`BuildRelayLandmark` runs only on machines that draw, after the ground's collision exists. Without the relay meshes the trail still counts.

## Testing without rendering

`FRelayTrailRun` needs no world, assets or component:

```cpp
const TArray<FVector> Beacons = CalyxTrailBeacons(World); // or no argument for the authored heights
FRelayTrailRun Run;
const int32 Woken = Run.Visit(Beacons, FeetLocation);     // bits woken by this step
```

`Run.Mask`, `Awakened`, `Target` and `Distance` hold the state. `Advance(Seconds)` only drives `Pulse()`. Step at most about 1 m between visits. In game, each beacon logs `Relay trail: Meadow awake, 1 of 3`.
