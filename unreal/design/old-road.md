# The old road

130 m of the High road under the Broken Overpass, dressed as what it was: a two-lane road that nobody has looked after for decades. It is the trial for the first pass of the [Old World restyle](../../docs/13-old-world-and-what-is-left.md), roads and wrecks. The rest of the High road and the western road are still plain dirt.

In the game since 2 January 2027. [old_road_build.py](../scripts/old_road_build.py) makes it, and [landmarks_build.py](../scripts/landmarks_build.py) writes its place list beside the overpass's. [CalyxLandmarks.cpp](../Calyx/Source/Calyx/CalyxLandmarks.cpp) draws it.

## What is there

| Piece | Where |
| --- | --- |
| Asphalt | A crust 3 cm proud of the dirt, in broken plates. It shows over 47% of the old road: at the edges, in patches, and most of all in the dry under the deck. Worn away where the Meadow path joins |
| Lane line | A broken line down the middle and a thin one at each edge, flaking off |
| Guard rail | On the right as you walk north, 16 lengths of 4 m with gaps. Six are bent |
| Barriers | Two by the pier across from the rail, one further north. None on the track |
| Signs | A diamond to the south and an octagon to the north. Nothing on them can be read |
| Car shells | Three, sunk to their sills, without glass or paint. An oak grows through one bonnet, a pine through another car's boot |
| Loose parts | Doors, a bonnet, a wing, a boot lid, tyres, two cones, and 74 chunks of asphalt at the verge. Only with the scans |

The track players walk on, the overpass and the machines' places did not move. 30 solid boxes were added for the rail, barriers, signs and cars, all beside the track. Rails and sign posts stop a Seeker and let the camera through.

## Two versions of each piece

The scans come from [free Fab listings](../../art/README.md#roads-and-wrecks) and stay out of Git. So everything solid, and the asphalt, also exists as a generated piece that is in Git. Where the scans have been imported, the game draws those in the same places.

- **Collision is the same on every PC.** It comes from the place list, never from a scan.
- **All of the scans or none.** One missing file brings back the whole generated set.
- `-CalyxNoScans` shows the generated version on a PC that has the scans.
- A name that starts with `SM_ScanRoad` in the place list has no generated version. Never make one of those solid.
- The log says which version is drawn, in the line that starts with `Landmarks:`.

## What the pieces cost

All use Nanite. Triangles are for one piece at full detail.

| Piece | Scan | Generated |
| --- | ---: | ---: |
| Asphalt, the whole stretch | the same mesh | 128,820 |
| Guard rail, 4 m | 23,114 | 688 |
| Barriers | 11,088 to 18,952 | 1,000 to 1,520 |
| Signs | None | 148 and 212 |
| Car shells | 1,494 and 1,957 | 1,760 and 1,680 |
| Doors, panels, tyres and the like | 12,594 to 30,032 | None |
| Chunks of asphalt | 8,622 to 10,726 | None |

**Frame time** from the road in front of the overpass, 2 January 2027: Shipping, 2560x1440, still view of 8 seconds, median milliseconds.

| | Epic, frame / GPU | Default, frame / GPU |
| --- | --- | --- |
| Before the old road | 8.2 / 6.9 | 5.0 / 3.7 |
| With the scans, two rounds | 8.5 / 7.2 and 8.1 / 7.0 | 5.1 / 3.9 and 4.9 / 3.8 |
| With `-CalyxNoScans` | 8.3 / 7.0 | 5.1 / 3.9 |

Any cost is smaller than the difference between two rounds. Other programs used over two processor cores, so the slowest frames say nothing. The views by the cars and on the deck were not measured.

## Lessons for the rest of the roads

- **Keep the asphalt dark.** Dust in the colour of the dirt made the old road vanish. The gap between grey and tan is what makes it read from 30 m.
- **Big plates.** At 1 m they looked like paving stones. At 2.1 m they look like a broken road.
- **Flat normals on the plates,** or the road turns into a row of pillows.
- **Rust lies in the world, not on the piece,** so a row of equal rails does not repeat.
- **Soot out of the cars.** The shells were sold as burned out. Everything here was left behind, not bombed.

## Build it again

The commands are in [landmarks.md](landmarks.md#build-it-again): `road`, then `table`, then the import. The scans are in [art/README.md](../../art/README.md#roads-and-wrecks). The frame is the overpass's. Most places are given along the road: how far along, and how far to the right of its middle.

After moving anything solid, bake the navigation.

## Check it

| Check | What it covers |
| --- | --- |
| `check_landmarks.py` | One of its ten routes walks the whole stretch |
| `check_landmarks.py --shots oldroad` | Seven pictures: from the road both ways, by two cars, by a sign, from under the deck and from on top. Add `--plain` for the generated version |
| `check_valley.py` | The High road still passes |
