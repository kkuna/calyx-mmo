# Slide

What the Seeker can do with her body beyond walking, jumping and the dodge. The owner asked for it on 2 January 2027.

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

The owner decided against climbing and pull-ups on 2 January 2027, so ledges are reached only by stairs, ramps and jumps.

A press up to 0.18 s too early still counts, for instance just before landing. A step of more than 20 cm is a wall while she slides.

## How it works

A slide is a custom movement mode of `UCalyxMovement`, so the engine already sends it with every move, corrects it and shows it to friends. One free bit of each move carries the wish to slide. The owner and the server then make the same move from the same rules, and nothing waits for the network. Every count runs in the time moved, not on a clock. Walking, steps, edges and walls are the engine's own, and only the speed is ours.

The server decides for itself whether a slide may begin. Word of the sprint and of an attack travels apart from the moves, so there it allows for a delay of up to 0.4 s, and it insists on the speed.

| File | What |
| --- | --- |
| `CalyxTraversalMoves.{h,cpp}` | The numbers in `CalyxSlide`, the rules and the movement |
| `CalyxCharacter.{h,cpp}` | The saved move, the correction and the calls that end a slide |
| `CalyxTraversalPose.{h,cpp}` | The pose: a layer over the run, in an anim instance of its own. Made in code, without a clip |
| `CalyxTraversalCheck.{h,cpp}`, `CalyxTraversalTests.cpp` | The checks |

For the pose the character shows `Move`, `MoveTime`, `Climb` and `bLow` in `FCalyxPoseInput`. They come from the replicated movement mode, so a friend's screen needs nothing more.

## Checking

`python scripts/check_traversal.py` takes about a minute and draws nothing.

- **Alone** (`--alone`): on the flat, down a gentle and a steep hill, up one, without a sprint, out by jump, key, dodge and attack, into a wall, under a beam and off an edge.
- **With a friend** (`--peers`): a server, the owner and a friend with 100 ms ping. Five slides, compared on all three. The server also corrects one check in ten although nothing is wrong, because making the moves again must lead to the same place.
- **Pictures** (`--film`): strips of each move from the side and from in front.

`Calyx.Traversal.SlideRules` tests the numbers without a world.
