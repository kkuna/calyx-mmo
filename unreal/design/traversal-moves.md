# Slide and vault

What the Seeker can do with her body beyond walking, jumping and the dodge. The owner asked for both on 2 January 2027.

## Slide

**Left Ctrl while sprinting.** A tap, not a hold. She drops onto one hip, keeps her momentum and passes under anything 1.1 m up.

| Rule | Value |
| --- | --- |
| Starts | On the ground, sprinting, at 600 cm/s or more, when she may act, 0.5 s after the last slide |
| Speed | Hers at the start. Friction takes 350 cm/s², the slope gives or takes 980 × sin |
| On the flat | 6.4 m in 1.2 s. It never adds speed |
| Downhill | Longer. Past 21° she speeds up, to 1100 cm/s at most |
| Uphill | Cannot start where the next metre climbs more than 10°, and stops where the ground becomes that steep |
| Steering | 40° a second, by the movement keys. Pulling straight back does nothing |
| Ends | Below 300 cm/s, with the key again, a jump, a dodge, an attack, a skill, aiming or guarding, against a wall, or off an edge. What ended it goes through at once, and a jump or a fall keeps her speed |
| Height | 104 cm instead of 184. Under a low ceiling she stays down and creeps on at 200 cm/s until there is room |
| Costs | Nothing, and no sprint stamina meanwhile. She can be hit, and a hit does not end it |

A press up to 0.18 s too early still counts, for instance just before landing. A step of more than 20 cm is a wall while she slides.

## Vault

**Jump while moving towards a low obstacle.** She puts a hand on it and goes over without losing her speed. Anywhere else the key is the normal jump. She never vaults by herself.

| Rule | Value |
| --- | --- |
| Starts | On the ground, at 150 cm/s or more, no more than 40° off square, and with free hands. An arrow on the string or a charge means a jump |
| Within | 80 cm of it, or 0.2 s before she gets there if that is further. At a sprint that is 147 cm |
| Obstacle | 40 to 120 cm high and at most 120 cm deep |
| Far side | Walkable ground within 50 cm of the height she started from, with room to pass and to stand. It is a way across, never a way up |
| What counts | The stones, blocks, landmarks and ground of the Reach. Not machines, players, the workshop or the invisible walls |
| Takes | 0.5 to 0.7 s, and she leaves with the speed she came with. She lands 0.5 s further on at that speed. Where that is not free she lands right behind the obstacle, and crosses it more slowly |
| Costs | Nothing. She can be hit, and a hit does not stop it. Attacks and skills wait until she lands |

The owner decided against climbing and pull-ups on 2 January 2027, so ledges are reached only by stairs, ramps and jumps.

## How it works

Each is a custom movement mode of `UCalyxMovement`, so the engine already sends it with every move, corrects it and shows it to friends. One free bit of each move carries the wish to slide. The owner and the server then make the same move from the same rules, and nothing waits for the network. Every count runs in the time moved, not on a clock. Walking, steps, edges and walls are the engine's own, and only the speed is ours.

The server decides for itself whether a slide may begin. Word of the sprint and of an attack travels apart from the moves, so there it allows for a delay of up to 0.4 s, and it insists on the speed.

The vault needs no bit of its own. The jump key is in every move already, and both sides look at the same stones with the same test. Her place then depends only on the time moved since. The path was checked before she left the ground, so it runs without collision. If a correction starts a vault the owner never made, she drops and the next one carries her over.

| File | What |
| --- | --- |
| `CalyxTraversalMoves.{h,cpp}` | The numbers in `CalyxSlide` and `CalyxVault`, the rules and the movement |
| `CalyxCharacter.{h,cpp}` | The saved move, the correction and the calls that end a slide |
| `CalyxTraversalPose.{h,cpp}` | The pose: a layer over the run, in an anim instance of its own. Plays the recorded clips, or the poses made in code |
| `scripts/move_import.py` | Brings the clips |
| `CalyxTraversalCheck.{h,cpp}`, `CalyxTraversalTests.cpp` | The checks |

For the pose the character shows `Move`, `MoveTime`, `Vault`, `Climb` and `bLow` in `FCalyxPoseInput`. A friend's screen has them from the replicated movement mode. Only the path of a vault is sent beside it, once, so the hand finds the stone.

## The recorded clips

Four clips of Epic's Game Animation Sample, which [Git does not hold](../../art/README.md#captured-movement). Without them, or with `calyx.MoveClips 0`, she takes the poses made in code, and everything else stays the same. Only the picture changes: nobody is ever moved by a clip.

- **Slide:** letting herself fall, lying, and up again into the run. The recorded slider leans on the right hand, which is where the weapon is, so the clip is turned left for right unless she holds the bow. The other hand rests in front of her and keeps the weapon pointing ahead. A jump, a dodge or an attack skips the getting up.
- **Vault:** the clip jumps a hurdle 100 cm high and 50 cm deep. Her place between the edges of the real stone picks the moment of the clip, so a friend sees hand and stone together whatever the ping. The hips go up or down by the difference in height, and the free hand is put on the stone's real top.

## Checking

`python scripts/check_traversal.py` takes about a minute and draws nothing.

- **Alone** (`--alone`): on the flat, down a gentle and a steep hill, up one, without a sprint, out by jump, key, dodge and attack, into a wall, under a beam and off an edge. Then a vault over a block of the Reach and two boxes, and refusals: too deep, too high, too low, a live Scrap-Hound, an invisible wall, one behind the obstacle, and higher ground behind it.
- **With a friend** (`--peers`): a server, the owner and a friend with 100 ms ping. Five slides and a vault, compared on all three. The server also corrects one check in ten although nothing is wrong, because making the moves again must lead to the same place.
- **Pictures** (`--film`): strips of each move from the side and from in front, with the obstacles drawn, and the hand on a real block from near by. They show whichever poses are installed.

`Calyx.Traversal.SlideRules` tests the numbers without a world.
