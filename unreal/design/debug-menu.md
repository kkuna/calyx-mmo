# The debug menu

**F9** opens a panel on the right of the screen for trying things out while playing: set a level, give gear, go somewhere, put a machine in front of you, change how fast a fight goes. It works in the development build and in the packaged Shipping game.

## Who can use it

The switch is a flag on the **server's** command line. Nothing in the game can turn it on later, and a client cannot ask for it.

| Started with | F9 works for |
| --- | --- |
| nothing | Nobody. F9 does nothing and the server refuses every request. |
| `-CalyxDebug` | Whoever plays on the server's own PC. |
| `-CalyxDebug=all` | Every player on that server. Any other word after `=` counts as off. |

`Play-Calyx.cmd`, `Play-Together.cmd` and `Play-Standalone.cmd` pass `-CalyxDebug`. Measured runs and checks do not. To play without the menu, start the game yourself and leave the flag out.

"The server's own PC" is the server's own keyboard, or a connection from `127.0.0.1` or `::1`. A tunnel or relay program running on the host makes every friend look like a local connection, so do not use `-CalyxDebug` on a server that friends reach that way.

## How it is kept shut

1. Without the flag, `UCalyxDebugSubsystem` is not created, and it is the only thing that gives a player a `UCalyxDebugComponent`. The server functions live on that component, so a client has nothing to call.
2. Every request goes through `UCalyxDebugComponent::Execute`, which checks the player, then that the row exists and works, then the value. Nothing from the client is used before all three pass.
3. `FCalyxDebugAccess`, the way into a saved Seeker, checks the flag again.

`Calyx.Debug.ServerRefusesWhenOff` builds the component by hand in a session without the flag and sends every row. `check_debug_menu.py` does the same on a running server.

## What is saved and what is not

- **Saved:** level, experience, shards, salvage, Sunleaf, gear, job steps and the town project. Each goes through `UCalyxProfileComponent::CommitCandidate` like any other change: one `BEGIN IMMEDIATE` transaction, one receipt and one row in `audit_log`. The action is `debug_menu` (`debug_town_reset` for the town) and the summary ends in `from:debug_menu.<row>`. `shard_report.py` lists them as "Debug menu". Experience alone is paid through `UCalyxProfileComponent::ServerGain`, like a kill, and its audit row has `gain:debug_menu.xp`. `experience_report.py` keeps it apart from what was earned.
- **Never saved:** every toggle, the damage multiplier, frozen machines and the combat numbers. They are in the server's memory and end when it stops. The player's own toggles also end when they leave.

While anything unsaved is switched on, the top right corner shows **DEBUG** and what it is. Frozen machines and changed combat numbers show there for every player on a debug server.

## Keys

**F9** or **Esc** closes. **Q** and **E** change tab, **↑ ↓** pick a row, **← →** change a value (hold **Shift** for steps of ten), **Enter** presses the button and **C** copies the position. The mouse does all of it too. The Seeker stands still while the panel is open, as with every other panel, and the world goes on.

## Adding a row

Rows are written in [CalyxDebugRows.cpp](../Calyx/Source/Calyx/CalyxDebugRows.cpp), one function for each tab. The panel, the keys, the range check and the permission come with it. Nothing else has to change.

A button that does something on the server:

```cpp
Menu.Add(ETab::World, TEXT("Getting about"), TEXT("world.jump"), TEXT("Jump very high"))
	.Says(TEXT("Jump"))                                  // the word on the button
	.Help(TEXT("Straight up, twenty metres."))           // shown while the row is selected
	.Does([](const FCalDebugCall& Call)
	{
		Call.Seeker.LaunchCharacter(FVector(0, 0, 2000), false, true);
		Call.Ok(TEXT("Up you go"));                      // or Call.Fail(TEXT("why not"))
	});
```

A number that changes something at once, and shows what the server holds:

```cpp
Menu.Add(ETab::World, TEXT("Getting about"), TEXT("world.gravity"), TEXT("Gravity"), EKind::Number)
	.Range(0.1f, 2, 0.1f, 1, TEXT("x"))                  // smallest, largest, step, usual value, unit
	.Marks(TEXT("Gravity"))                              // named in the corner while it is not the usual value
	.Reads([](const UCalyxDebugComponent& Debug) { return Debug.Seeker() ? Debug.Seeker()->GetCharacterMovement()->GravityScale : 1.f; })
	.Does([](const FCalDebugCall& Call) { Call.Seeker.GetCharacterMovement()->GravityScale = Call.Value; Call.Ok(TEXT("Done")); });
```

- **Kinds.** `Button`, `Toggle` (0 or 1), `Number` and `Choice` (`.Of({ TEXT("One"), TEXT("Two") })`, the value is the position in the list). A number or choice with `.Says` waits for its button. Without it, the value is sent as it changes.
- **Without `.Does`** the server only remembers the value. Another row can read it with `Call.Debug.Value(TEXT("the.id"))`, as "Give this piece" reads the three rows above it. Another system can ask through a small function in the `CalyxDebug` namespace, as damage does with `CalyxDebug::DamageScale`.
- **A change to the saved Seeker** goes in `CalyxDebugChanges` as a plain function on `FCalProgress`, and the row uses `Saves(...)`. Never write to the database from a row. Add the function to `Calyx.Debug.GrantsAreSavedAndAudited`.
- **Answer exactly once,** with `Call.Ok` or `Call.Fail`. A handler may keep a copy of the call and answer when a save returns.
- **The id** is `tab.name` in lower case. `audit_log` keeps only `debug_menu.` and the name, so the name must not be used on another tab either, and the two together have to fit in 32 characters. A test checks that.
- **A row that cannot work yet** gets `.NotYet(TEXT("what it is waiting for"))`. It is drawn greyed out with that text, and the server refuses it.
- **A combat number** that is part of `FCalPacing` is one `Pace(...)` line. The level gap has its own three rows, which change `FCalGapRule` through `CalyxMachines::ServerOverrideGap`. "Back to the file's numbers" resets both.
- **A place** is one line in [CalyxDebugPlaces.cpp](../Calyx/Source/Calyx/CalyxDebugPlaces.cpp). Its coordinates come from `PLACES` in `scripts/world_plan_map.py`, and the check fails if the two differ. The player arrives at the nearest open point of a road, since the spot itself may be a building or a lake.

The registry is built in the same order on the server and the client, and values travel by position. Client and server therefore have to be the same build, which they already do.

## Limits worth knowing

- The game has one fixed sun, so there is no row for the time of day.
- "Remove" takes the valley's own machines away until the server starts again. "Reset" does not bring those back.
- A frozen machine's clock keeps running, so an attack it had begun lands the moment it is unfrozen.
- Resetting the town clears the tally for everybody in that save. The lanterns already lit go dark at the next start.
- A temporary guest has nothing saved, so the rows that change a saved Seeker answer that they need one.

## Files

| File | Holds |
| --- | --- |
| `CalyxDebugRegistry.*` | The switch, the row type, the range check and the hooks other systems call |
| `CalyxDebugRows.cpp`, `CalyxDebugPlaces.*` | The rows and the places |
| `CalyxDebugComponent.*` | The server functions, what is switched on, travel, machines |
| `CalyxDebugProfile.*` | Changes to a saved Seeker and the one way they are saved |
| `CalyxDebugPanel.*` | The panel, the corner mark and the labels over machines |
| `CalyxDebugTests.cpp`, `CalyxDebugCheck.cpp` | `Calyx.Debug.*` in `check_rules.py`, and the parts `check_debug_menu.py` plays |
