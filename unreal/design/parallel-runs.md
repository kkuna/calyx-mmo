# Parallel runs

Several people and helpers work on one PC, in one folder. This note says which Unreal jobs may run beside each other and how the scripts keep them apart. The owner asked for it on 1 January 2027, when two helpers spent more time waiting for each other than working.

[run_slots.py](../scripts/run_slots.py) holds the rules. [local_runtime.py](../scripts/local_runtime.py) asks it before every run, and the PowerShell scripts ask it before a build or a package.

## Who may run with whom

| Kind | What | Runs beside |
| --- | --- | --- |
| A check | Anything that only plays and reads | One other check, or two if set |
| A job that writes | Build, cook, package, import, navigation bake, `local_editor.py`, setup | Nothing |
| A quiet run | Measures time or frame rate, or has more than four players | Nothing |
| The player | Any `Play` file of the development game | Nothing. Scripted checks and quiet runs stop for it. |

The packaged game takes no turn. It reads only its own files, and packaging refuses to replace them while it runs.

## How a turn works

There is a lock for each slot and one for the door. A check takes the door, picks a free slot and lets go of the door again. A job that must run alone takes the door and keeps it, then waits until it has every slot. So nobody gets a slot once such a job waits, and the running checks end by themselves.

The player has a lock of their own. A waiting job lets go of everything when it sees that one, and a scripted run stops when the file `cache/play-request` changes.

Windows holds these locks for the process and drops them when it ends, however it ends. The scripts also put their Unreal processes in a Windows job, so killing a script ends its server and clients. The `.json` files beside the locks are for messages only.

A build of the editor that is killed can leave half-written files. `cache/locks/build-unfinished` remembers that, and no check starts until a build has ended by itself again.

Unreal that was started some other way, or a game left open after its console was closed, holds everything up too. The message names its process.

## What each slot has of its own

| What | Where | Why |
| --- | --- | --- |
| Server port | 17857, 17877, 17897 | Unreal would quietly take the next free port, and clients would meet the wrong server |
| Settings, logs, screenshots, crash reports, material statistics | `cache/slots/<n>/Saved` | Fixed file names. The settings are copied from the local game at every start, so each slot sees the same ones and a check never changes them. |
| Asset lists and generated shader headers | `cache/slots/<n>/Intermediate` | Rewritten at start. The first run in a new slot takes a little longer. |
| The server's stop file | `cache/slots/<n>/Saved/LocalPlay` | Also has a name of its own for each run |

These stay shared, for these reasons:

- **Test saves and test preferences** stay in `Calyx/Saved/ProfileTests` and `DesktopTests`. Every check makes a folder with the time and its process number, and a check that restarts its server may come back in the other slot.
- **Results.** Every run makes its own folder. If two start in the same second, the second one stops with a message.
- **The derived-data cache**, `cache/ddc`. Unreal writes each entry under a temporary name and then renames it, and teams share one over a network. At worst two runs make the same shader twice.
- **The editor build and the content.** Checks only read them. Whatever writes them runs alone.
- **The graphics card and the processor.** Both runs get slower. That is why measuring runs are alone.

`-UserDir` tells Unreal to use the slot's folder. `-CalyxPort` tells the game's own reconnect and the checks that leave and return which server is theirs. The packaged game understands it from the next package on. Until then it always looks on 17857, which is slot 1 and the player's port, and the one check with packaged clients runs alone.

## Memory

RAM is the limit on this PC, not the page file. The most one process was seen to use on 2 January 2027:

| Process | Commit | RAM |
| --- | --- | --- |
| A game that draws | 8.0 GiB | 3.9 GiB |
| A server, or a game that does not draw | 2.3 GiB | 2.3 GiB |

Each check says how many of both it starts. `DRAWN` and `PLAIN` in `run_slots.py` hold the figures with a little to spare.

- **To start,** a check needs room for all its processes, plus 4 GiB of commit and 3.5 GiB of RAM left over. What the run beside it asked for and has not taken yet counts as used. With nothing beside it only commit counts, because Windows makes room in RAM for a single game by itself.
- **While it runs,** a check stops when less than 1.1 GiB of commit or 2.5 GiB of RAM is free. The younger of two stops earlier, at 2.6 and 3.3 GiB, so the older one can finish.
- **A check that stopped for the one beside it starts again by itself,** from the beginning and alone. Its result is the result of that second go.

So what fits depends on what else is open. With a large game, a browser and a chat program open, about 13 GiB of RAM is free. By these figures that is room for two or three Unreal processes: one that draws and one or two that do not, or two that draw and need no server. A server with two clients fills it, so a second check then waits. Blender rendering beside that takes another 4 GiB and leaves room for one check.

## Measured

On 2 January 2027, with VALORANT, a browser and Discord open the whole time. The pair was `check_gear_looks.py`, which draws, beside `check_valley.py`, which does not. Time spent waiting for a turn is left out.

| | Gear looks | Valley | Both done after | Least RAM free |
| --- | ---: | ---: | ---: | ---: |
| One after the other | 114 s | 66 s | 180 s | 7.7 GiB |
| Together, first time | 111 s | 75 s | 111 s | 6.3 GiB |
| Together, second time, while an import had just ended | 174 s | 103 s | 174 s | 6.1 GiB |

Both pairs passed, with the same lines in the log and the same number of pictures as on their own. Together the two used at most 10.1 GiB of commit and 6.1 GiB of RAM. The first pair saved about 70 seconds of 180. The second saved almost nothing, so count on less than half.

Three more pairs had one check fail, and each showed something:

- Blender took 4 GiB in the middle of one, and the younger check stopped. Since then such a check starts again by itself.
- In two others new landmarks were in the content but their navigation was not baked yet. `check_gear_looks.py` reports that as a fault. All its pictures were there.

A heavier pair does not fit. `check_forge.py` beside `check_machines.py`, six processes, started only with the RAM rule switched off. The younger one was stopped after 32 seconds and the older one passed.

Also seen with real Unreal: a check waited for a build and a build for a check, a quiet run waited for two checks and then had the PC to itself, and a killed script's Unreal was gone and its slot free after 0.2 seconds.

**Not measured:** a third clean pair, more than one undisturbed run of each check on its own, two checks that both draw, three slots, and a check that gave way and started again in a real run. The last one is covered only by a unit test.
