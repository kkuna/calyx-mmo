# Calyx for Windows

For a solo game on this PC, open [Play Standalone](../Play-Standalone.cmd). The assembled Windows build opens local character selection and runs independently of the editor. [Play Calyx](../Play-Calyx.cmd) opens the local development version. [Play Together](../Play-Together.cmd) starts two windows on a private world server. Click in a window to control that Seeker. Only the first plays sound. Guest progress lasts for the running world. [Local profiles](#create-a-seeker-and-keep-your-gear) keep a Seeker between sessions. Hosted accounts and internet play come later.

## Create a Seeker and keep your gear

Open `.\Play-Standalone.cmd` for one Seeker or `.\Play-Together.cmd` for two. Pick different slots. In the development build, run `.\Play-Calyx.cmd --profiles` from the game repository. Without that switch, the development launcher starts a temporary guest. A single running world owns the save. Close the solo game before opening a shared one.

1. Pick one of 20 slots with the mouse or the arrow keys and press **Enter**. An empty slot opens the creator. Give your Seeker a unique name with 3–20 characters. Choose a build, face, complexion, hairstyle, hair and eye color, freckles, markings and cloth dye. Turn the model with **A/D** or drag it. **V** changes the zoom.
2. You start with an Arc-Spear, Hunter Bow, Weaver Coat, Reed Gaiters and three Healing Salves. Press **I** and try the Reed Crown, Copper Guards or Reed Charm. Preview a piece, inspect the stat changes and confirm, or press **R** to go back. An unconfirmed outfit is yours alone to see.
3. Kill a Scrap-Hound. Approach the wreck and press **F**. Open your bag and put the Hound Mantle on your back. For different gear, hunt a Fanear for its visor, a Sower for greaves or a Bellow-Bull for gauntlets and a Focus Coil. Weapons and chest armor can accept compatible coils. Select a compatible item and press **U** to review the sockets. Confirm the host and coil. Recover a coil here when there is space in the bag.
4. Walk to the loom in Sunreach. While out of combat, open **C** or **I**, then press **Tab** for **Armory**. Pick slot **1** or **2**, browse with the up and down arrows and press **Enter** to equip. **R** cancels a preview. The armory supplies a bound copy the first time you pick a weapon. Leave one bag slot free when taking a new weapon. A displaced weapon keeps its coils in your pack. Selecting the other slot's weapon exchanges the two. Press **Q** in the world to draw the other weapon.
5. **Tab** cycles between **Gear & Pack**, **Armory** and **Appearance**. Press **V** during creation to switch between the full outfit, torso and face. At the loom you can also restyle your Seeker. **H** in the sheet hides the headpiece while keeping its stats. Select **Sign out** or press **F8** twice to return to slot selection.

These slots belong to the Windows user. Anyone playing on that PC can select a free slot. The regular save is `%LOCALAPPDATA%\Calyx\Local\Reach.sqlite`. Opening a save from an older version copies it first and then upgrades it. The copy sits beside the save and is named for the first step it needed, such as `Reach.sqlite.pre-v7.bak.sqlite`. Existing backup names get a numbered fallback. A failed backup stops the upgrade. Old builds cannot load the upgraded save. Returning to the backup loses later progress. Make fresh backups with the game and server closed. Keep the database private.

## A first trip through the Reach

A new saved Seeker arrives in [Sunreach](design/camp.md), just inside the west gate. Guests start at the hunting ground south of town, facing the Scrap-Hound. A gap in the town's south fence joins the two.

- **Take The Empty Cart.** With a saved Seeker, follow the gold marker down the lane. Find Nell by the anvil at the forge. Press **F**, then **Enter** to accept. Approach the salvage cart with the amber lamp. Press **F** beside it, even while it rolls. If you miss it, the guard and cart return every two minutes or so.
- **Fix the [ford relay](design/signal.md).** Press **F** by the small ring beside the ford. Everyone can see the repair. Each friend still tunes the station once to unlock it on their own map. Both errands work in either order.
- **Return to Nell.** Open **M**, select Sunreach Camp and press **Enter** to travel. Stand on safe ground in the Reach, out of combat and clear of pursuit. At the forge, press **F** and choose **Hand in** for 300 experience and 20 shards. Open **J** to switch tracking or review a completed job.
- **Make your first coil.** Search two scrap piles with **F**. One lies between the cookfire and the forge. The second is near the meadow beacon. Spend the two salvage and Nell’s 20 shards at her forge. Press **B**, choose **Tear Coil** and press **Enter**. Open **I**, choose your weapon and use **U** to fit the coil. It adds 12% tear against machine parts, useful for Nell’s next job.
- **Brew a salve.** Look for a cluster of tall gold flowers near the broken camp gate. Pick it with **F**. Two Sunleaf make one Healing Salve at Nell’s forge. Use **5** when hurt. Each Seeker gets their own harvest, so friends can gather side by side.
- **Trace the second signal.** Accept **Quiet the Fanear** and break a fan near the training court. Return to Nell for **One Cart, Two Signals**. In the west meadow, defeat a Sower you helped fight and press **F** at its wreck before it resets. Each Seeker needs a personal salvage claim for this job.
- **Take the passage.** After handing in the Sower job, accept **An Answer in Redrock**. Use the passage at the big ring and defeat the Bellow-Bull. Nearby party members can share the kill. Claim your loot before leaving and take the return passage to report to Nell.
- **Take a bounty.** Find the [Lodge board](design/road-cart.md) near the stash. Press **F** and accept the Scrap-Hound Bounty. Nearby party members can share hunt progress. Each Seeker takes and hands in their own job. Return for 180 experience and 10 shards each time.
- **Find the [western routes](design/west-reach.md).** Press **F** at the Lodge board, choose **The Last Shift** and press **Enter**. Open **M** to see West Depot, Pine Lookout and the overturned cart. Check the cart and the depot board with **F** in either order. Follow the highway or cut through open ground. Take the ridge to avoid the Hound. Hand in at the Lodge for 420 experience and 20 shards.
- **Give to the town.** At the [town board](design/camp.md) by the lane, press **F** and choose how many shards, pieces of salvage or Sunleaf to give toward [the lanterns](../docs/02-gameplay-systems.md#town-projects). Everyone in the world shares one total.
- **Walk the valley.** Every road on the [world plan](../docs/09-world-plan.md) can be walked. Past the Reach the ground is bare, and the map (**M**) covers the first region only.
- **Explore the creek.** The three practice beacons light the big broken ring for the session. They are separate from the saved ford relay. Look for the Reedbinder near the reeds. It weaves a mat and looks up when a Seeker approaches.
- **Visit the loom.** In Sunreach, climb to the weaver’s terrace beside the forge. From the hunting ground, turn left and go through the broken arch. Press **C**. A saved Seeker can edit their appearance here. A guest can use **1** and **2** to try the crown and guards. **Enter** wears the pieces. **Esc** cancels the preview.
- **Try the new weapons.** At the loom, put the Shock-Maul in slot 1 and the Pulse Staff in slot 2. Use **2** with the maul to spin through a group, then press **Q**, aim at a machine and press **3** to hit the group around it with Cryo Nova. To play support, take the Mender’s Staff. Hold the right mouse button over an injured ally to heal. Press **3** on a machine to give allies 20% extra weakpoint damage for eight seconds. In an invited group, healing and Mark benefit party members in the same zone.
- **Practice as a pair.** The Training Automaton stands at the hunting ground, to the right as a guest starts. Attack it to wake it. Block its pulse, then spend the stored charge on Arc Slam. Try the bow against its raised crown. The automaton resets after a knockout.
- **Hunt the Scrap-Hound.** Break its jaw to shorten its reach and stop its second swipe. Help defeat it, approach the wreck and press **F** to claim your own mantle. With a saved Seeker, use **I** to equip it. Guests can press **F** again away from the wreck to toggle it.
- **Listen for the Fanear.** From the hunting ground, head past the training court. Tear off a fan to silence its focused pulse. Keep room for its lunge.
- **Follow the Sowers.** Look for them grazing in the meadow west of the hunting ground. Shoot the plow to interrupt a charge. As the machine backs away, aim a Fire Arrow at the exposed fuel cartridge. Step away from the blast. Press **F** by the wreck for your share of salvage.
- **Meet a friend.** Press **P** to invite a player from the roster or mute a guest. Guests can change their display name here. Saved Seekers keep the name chosen at creation. Press **Enter** for chat. Try `/invite Maren Vale` using a friend's full name, then `/accept`, `/decline` or `/leave`. Use `/say` for the world and `/party` for the group. An invited party has a private channel. An open tag groups anyone who types the same tag.

## Through the ring to Redrock Foundry

1. **Take the stairs to the broken ring.** Step onto the upper terrace and press **F** when “Enter Redrock Foundry” appears. Anyone on the same server can join the fight. Wait in the sheltered arrival area for friends to arrive.
2. **Watch the Bull's shoulders.** Aim the bow at a pressure valve and use **3** for Tearblast. Step out of a red cone, dodge across the path of a charge and move clear of the circular smash. A broken valve leaves one side safe from the vapor sweep. Breaking both puts an end to sweeps and makes the Bull charge more often.
3. **Share the gold ring.** Check the number on the cast bar. Get that many Seekers inside the ring before the timer reaches zero to spread the impact.
4. **Help someone up.** Get close to a downed player with a clear line of sight and press **F** once. Stay there for three seconds. If a Revive Beacon is active on the fallen player when you start, the rescue takes 1.5 seconds. If it’s still active at the finish, they recover 15 extra HP. Press **F** again or dodge to break away. A downed Seeker normally has 20 seconds. If everyone falls, the team returns to the shelter sooner.
5. **Salvage the wreck.** Move close and press **F** before the next Bull appears. To earn a share, damage the Bull, finish reviving a player who damaged it or restore 20 HP in total to allies who hit it in the 15 seconds before each heal. Only missing health counts. Healing yourself, shielding alone or joining the party gives no credit. Each player gets one salvage plus one per broken valve.
6. **Go home.** Walk back to the round floor marker behind the arrival point. Use **F** after combat ends to return to the terrace. The trip keeps your outfit and the lights you woke along the trail.

## Controls

| Keys | Action |
| --- | --- |
| WASD and mouse | Move and look |
| Shift, X | Hold to sprint or walk slowly |
| E, Space | Jump or dodge in your movement direction |
| Q | Swap the two carried weapons |
| Left mouse | Chain spear strikes, swing the maul or fire a staff bolt. With a bow, hold to draw and release to fire. |
| Right mouse | Hold to guard, zoom a bow or channel a healing beam. Charge a maul smash or a Pulse lob, then release. |
| 1 · 2 · 3 · 4 with spear | Shock Lunge · Pulse Taunt · Arc Slam · Aegis Dome |
| 1 · 2 · 3 · 4 with bow | Fire Arrow · Frost Arrow · Tearblast Shot · Volley Rain |
| 1 · 2 · 3 · 4 with maul | Rending Cleave · Whirlwind Surge · Breaker Leap · Overdrive |
| 1 · 2 · 3 · 4 with Pulse | Blaze Bomb · Shock Tether · Cryo Nova · Overload Beam |
| 1 · 2 · 3 · 4 with Mender | Verdant Circle · Purge Pulse · Hunter's Mark · Revive Beacon |
| F | Revive, cancel a rescue, use a passage, salvage, gather, talk, check a job site or toggle a guest mantle |
| J, M | Open the saved Seeker's journal or map. Use the arrow keys to choose, Enter to confirm and Esc to leave. |
| Right-click on M, Delete | Place or move a personal waypoint on the map. Right-click the pin again or press Delete to clear it. |
| B | Browse Workshop recipes and skill progress anywhere. At Nell’s forge, choose a recipe with ↑/↓ and press Enter to make it. |
| C, I | Character and inventory for a saved Seeker. Guests can use C near the loom. |
| 5 | Use a Healing Salve from a saved inventory |
| R, V, H in the sheet | Cancel the draft, change the view, hide or reveal headgear |
| P, Enter, H | Players, chat, toggle teammate names |
| F1, Tab | Hold for help, free or recapture the pointer during play. Inside the sheet, Tab changes pages. |
| Home | Return to your starting spot, reset the relay trail and remove loom pieces |
| F5 | Retry a dropped connection when the prompt appears |
| Esc | Close the top panel or open the game menu. The shared world keeps running. |
| F10 | Open settings at character selection |
| F9 | Open the [debug menu](#debug-menu) when you play on the PC that runs the world |
| F11, Alt+Enter | Switch fullscreen during play. Confirm a display change within 15 seconds to keep it. |

Saved Seekers unlock the fourth ability on each weapon at **mastery 2** (120 XP with that weapon). Temporary guests have the spear and bow with all four skills unlocked.

Click the game after switching back to resume controls and audio. Use **Esc** to change keybindings, sensitivity, sound, HUD, camera shake and graphics. A display change that times out reverts to the previous mode.

## Debug menu

Press **F9** in a game started with one of the `Play` files to set your level, give yourself gear, travel, spawn a machine or change how fast a fight goes. What you give a saved Seeker stays, so use a slot you do not mind changing. Toggles and combat numbers are gone when the game closes. While one is on, **DEBUG** shows in the top right corner.

The `Play` files pass `-CalyxDebug` to the server. It lets only players on that same PC use the menu. A server started without the flag has no debug menu, and F9 does nothing there. [The design note](design/debug-menu.md) lists the rules and shows how to add a row, which takes a few lines in `CalyxDebugRows.cpp`.

## First setup on a development PC

1. Install Git LFS (Large File Storage) before cloning. If the large files are missing, run `git lfs pull` from the game repository.
2. Use Windows x64, an Unreal Engine 5.9 installation with C++ sources, Templates and Feature Packs, the matching Visual Studio C++ tools and Windows SDK, and Python 3.10+ with `psutil`. For the automated hunt and movement analyzers, put Node.js (`node.exe`) on PATH. Everyday play needs no Node runtime. The default engine directory is `C:\Program Files\Epic Games\UE_5.9`. Set `CALYX_UE` to override it.
3. From the game repository, use PowerShell to run the following commands in the same environment.

```powershell
.\unreal\scripts\setup.ps1
.\Play-Calyx.cmd
```

Setup verifies the 128 template dependencies against a manifest before copying missing files from the local Epic installation. It preserves locally modified templates. It builds the editor target, stages a private runtime under `cache/` with TCP trace control disabled, then loads the map and key packages. It records the active Python path locally. No game service credentials are required.

For a source change, close the local game and run `.\unreal\scripts\build.ps1`. It waits for running checks to end. Repeat setup after an engine or compiler change. The first launch can take longer while shaders compile.

## Build a standalone game

On a prepared development PC, close Calyx and run `.\unreal\scripts\package.ps1` in PowerShell from the game repository. It waits for running checks and then keeps others off until it is done. While the packaged game is open it stops rather than replace it. It builds Win64 Shipping, cooks the content, stages the game and checks the staged files and opening frame. The script accepts `-Phase Build`, `Cook`, `Stage` or `Verify` to repeat one step. Verify launches offscreen with audio muted. The player launcher uses normal sound.

Keep the full `unreal/cache/staged/Windows` directory together. [Play Standalone](../Play-Standalone.cmd) runs the top-level `Calyx.exe` with local profiles. A fresh installation defaults to 1600 × 900 and the launcher leaves the saved display settings in effect. The loose files stay local. [Play Together](../Play-Together.cmd) runs two 960 × 540 windows with reduced graphics and a separate local development server. It uses the packaged clients when available, otherwise the development runtime. Close both windows to end the shared session.

## Local checks

Run these from `game/unreal` in the Python environment used during setup. The launcher records that interpreter locally in `cache/python-path.txt`. Results and logs stay under the ignored `results/` and `cache/` folders. Each client uses a local Unreal world.

### Several checks at once

Start checks whenever you like. Two may run side by side, and the scripts sort out the rest:

- **A slot each.** A check gets one of two slots, with its own server port and its own folder under `cache/slots` for the settings, logs and screenshots Unreal writes.
- **Alone.** Builds, cooks, packaging, imports and navigation bakes have the PC to themselves. So do runs that measure: `check_perf.py`, `check_fights.py`, `check_stride.py`, `check_population.py --cost`, `staged_pair.py`, `hunt.py movement` and `hunt.py test` with `--population` or more than four players. Set `$env:CALYX_QUIET = "1"` to run any other check alone.
- **Waiting.** Whoever finds no room prints what it waits for and starts by itself, after 90 minutes at most. Change that with `$env:CALYX_TURN_WAIT`, in minutes. A job that must run alone goes before checks that come later.
- **Memory.** A second check starts only when there is RAM for it. With a large game and a browser open that means small checks: one that draws beside one or two processes that do not. A server with two clients fills the PC by itself. If another program takes the memory later, the younger check stops and starts again by itself, alone.
- **You come first.** Opening the game with one of the `Play` files stops scripted checks and holds new ones off. If a build or an import is running, the window says so and the game opens when it is done.

To allow one or three at a time, put `{"slots": 3}` in `cache/run-slots.json`, or set `$env:CALYX_SLOTS` for one PowerShell window. Three is the limit.

**If something waits forever,** run `python.exe scripts/run_slots.py`. It names every run that has a turn and its process, and anything from Unreal that runs outside the slots. Close that one, or end its Python process, which takes its Unreal along. There is nothing to clean up by hand: a turn ends with its process. If it says a build was stopped part way, run `build.ps1` again. [How runs share the PC](design/parallel-runs.md) has the details.

### The commands


| Command | What it checks |
| --- | --- |
| `python.exe scripts/check_links.py` | Every relative link and image in the repository's Markdown files leads somewhere, headings included. Takes a few seconds and needs no engine. |
| `python.exe scripts/run_slots.py` | Who uses Unreal right now, who waits, and how much memory is free |
| `python.exe -m unittest discover -s scripts -p "test_*.py"` | Tests of the scripts themselves, including the rules for sharing the PC. Starts no Unreal. About a minute. |
| `python.exe scripts/check_perf.py` | Frame times from a fixed view on a private copy of the staged game, with sound off. See [how performance is measured](design/performance.md#measuring). |
| `python.exe scripts/weapon_data.py --check` | Native combat numbers match [Weapons.json](Calyx/Config/Weapons.json) |
| `python.exe scripts/weapon_report.py` | Print the damage a second of every weapon, with and without skills, from the same numbers. See [combat pacing](design/pacing.md#damage-a-second). |
| `python.exe scripts/local_runtime.py verify_content.py` | The map, native actors, terrain and required art load |
| `python.exe scripts/view_opening.py` | A single 1080p opening frame with clean shutdown |
| `python.exe scripts/check_route.py --connected` | Walk through both loom choices and all three beacons. Add `--camp` to stop at the cart, forge and Lodge. |
| `python.exe scripts/check_rules.py` | Run Unreal's Calyx automation cases with no rendered window |
| `python.exe scripts/check_hunt_save.py` | Create a Seeker, hunt a real Scrap-Hound, equip the mantle, restart the server and compare inventory, rewards and audit entries. |
| `python.exe scripts/check_profiles.py --grouped` | Exercise slot locks, duplicate names, two characters, a test award, sockets, sign-out, restart and a late observer. Omit `--grouped` for separate client processes on a PC with more memory. |
| `python.exe scripts/check_wardrobe.py` | Use a fresh local slot to drive creation and gear controls and capture five offscreen views. |
| `python.exe scripts/check_wardrobe.py --west` | Cross the old boundary on foot, inspect both clues, travel home and check the Lodge reward on an isolated save. |
| `python.exe scripts/check_wardrobe.py --road` | Use an isolated character at each job site. Check the first reward, journal, fast travel, second offer and Lodge board. |
| `python.exe scripts/check_wardrobe.py --workshop` | Continue the same trip through gathering, brewing and forging. Check the first job pays for a Tear Coil. |
| `python.exe scripts/check_wardrobe.py --gear` | Wear and take off by right-click and double-click, try the refusals, temper and retune at the forge, then restart and read the save back. `--size 2560x1440` and `--ui-scale 1.5` repeat it at another window or interface size. |
| `python.exe scripts/check_gear_looks.py` | Photograph the Arc-Spear at each quality in the hand, on the back and through a thrust, with comparison sheets. `--weapon HunterBow`, `ShockMaul`, `PulseStaff` or `MenderStaff` does the same for another weapon. |
| `python.exe scripts/check_armor_look.py` | Photograph the heavy helm and shoulders with cape, mantle, bow, thrust, sprint and every hair style, and check which pieces show. |
| `python.exe scripts/check_look_peers.py` | A friend joins late, then watches another Seeker change between qualities. Compares meshes and finishes with what the server equipped. `--pair ShockMaul,HunterBow` picks the two weapons. `--moving` watches her run, turn about and stop instead. `--fighting` watches every attack of the first weapon and puts 72 pictures into one sheet |
| `python.exe scripts/check_desktop.py` | Test key remapping and simulated display rollback, focus loss and resume, and the frame limit row. Save screenshots of the menu, HUD and settings. |
| `python.exe scripts/check_town.py` | Two Seekers pay for the lanterns at the town board, the server restarts, and a third arrives to find the lane lit and the Kettle of Salve unlocked. Saves pictures of the board, its panel and the lane. |
| `python.exe scripts/check_forge.py` | Two Seekers at Nell's forge: one claims a Bull's valves, orders a piece and retunes with real key presses, the other sends false and doubled requests. Both leave with a retune unchosen, the server restarts, and both return to the same choice. Reads the save back afterwards. |
| `python.exe scripts/shard_report.py <save>` | Read a profile database and list shard and salvage income and spending by source and by character level. Changes nothing. |
| `python.exe scripts/experience_report.py <save>` | Read a profile database and list [experience](design/experience.md) by source and by character level, with experience an hour and how long the level takes at that pace. Changes nothing. |
| `python.exe scripts/check_experience.py` | Two Seekers of level 1 and 4: one kills a Scrap-Hound alone, then another in a party of two, and is then defeated. Compares the amounts paid, the line on the screen and the log in the save with the rules. Saves pictures. |
| `python.exe scripts/check_debug_menu.py` | Open the debug menu with F9 on a local server and set a level, give an Epic weapon, turn on no damage, travel and spawn a machine with real key presses. Restart and visit every place, then check that a server without `-CalyxDebug` refuses everything. Saves pictures at two window sizes. |
| `python.exe scripts/ui_tour.py start <name> --players 2 --seed` | Hold a game open with one or two players on an isolated save, and take pictures of any screen on command: `do <name> one "key C" "shot sheet"` sends keys, clicks and debug menu rows, `stop <name>` ends it. The script's own text lists the words. It keeps its place among the running checks and a build waits for it, so stop it as soon as the pictures are taken. |
| `python.exe scripts/check_armory.py` | Start from a two-weapon test save, check the upgrade, try all ten pairs, then restore and check the equipped slot, mastery and coils. |
| `python.exe scripts/check_wardrobe.py --kits` | Use the character sheet to preview, undo and commit weapon changes, then capture the three new kits in action. Add `--portraits` to inspect face lighting and camera framing during creation. Add `--paired-size` for the 960×540 two-window layout. |
| `python.exe scripts/check_roles.py` | Stage five local saved characters at the Bull with 120 XP granted for testing. Check threat, attacks, healing and personal claims. Use `--players 4` for the group without Pulse or `--lag 50` to request 50 ms each way. |
| `python.exe scripts/check_loop_play.py` | Create a local test character, fight, use menus and chat, sign out and rejoin. Add `--seconds 900` for a 15-minute offscreen run. The display and focus changes are simulated and sound is disabled. |
| `python.exe scripts/staged_pair.py --two-windows --profiles` | Connect two packaged clients to one local editor server. Check that both reach character selection at the same time using a disposable test world. Add `--players 1` for a smaller diagnostic. |
| `python.exe scripts/check_guests.py` | Three guests, party chat, mute and a short absence with a return to the same world |
| `python.exe scripts/check_party.py --grouped` | Three party members test invitations, privacy, a reconnect and the founder leaving. The leader and observer share a process with separate worlds. Omit `--grouped` for one process per player. |
| `python.exe scripts/check_combat.py --render` | Two players against the shared automaton. Omit `--render` for a headless check |
| `python.exe scripts/check_stride.py` | Rapid lateral reversals, foot movement and frame times. `--film` makes strips of pictures instead, `--made` uses the [movement without the captured clips](design/movement.md#captured-clips) |
| `python.exe scripts/check_fight.py HunterBow` | Photograph every attack of one weapon and measure hands, feet and aim. `ArcSpear` fails when the point is more than 3 degrees off the aim at a blow. `--made` uses the drawn poses instead of the [recorded clips](design/battle-pose.md#recorded-clips), `--front` films from ahead of her |
| `python.exe scripts/check_return.py` | A guest reconnects mid-hunt, keeps their outfit and gets one reward |
| `python.exe scripts/machine_data.py --check` | Machine and part definitions match the native tables |
| `python.exe scripts/placement_data.py --check` | The table of where machines live matches [Placements.json](Calyx/Config/Placements.json). Run it without `--check` after an edit. See [the machines of the valley](design/population.md). |
| `python.exe scripts/planting_check.py` | The rules for trees, grass and stones in the Emerald Reach, without opening Unreal: nothing in water or on a road, room round every machine, and a budget. Draws a map. See [planting](design/planting.md). |
| `python.exe scripts/check_population.py` | Two Seekers of level 3 and 7 fight each species at two levels, wake a pack, start a stampede, read the warning at the pass, and check that machines sleep, return and wake. The second one joins late. Add `--render` for pictures. |
| `python.exe scripts/check_population.py --cost` | What the server spends on a full valley with nobody in it |
| `python.exe scripts/check_route.py --connected --foundry --headless` | Walk to Redrock and back, keeping the outfit and relay lights. Omit `--headless` for captures on a PC with enough memory. |
| `python.exe scripts/check_bull.py` | Run the solo, group and wipe scenarios in sequence. Use `--scenario group` for just the late join, soak, rescue and personal claims. |
| `python.exe scripts/check_bull.py --capture-solo` | Render a solo fight without a second engine process. Use the connected runs above to check replication. |
| `python.exe scripts/check_navigation.py` | Machines can path along every road of the valley, and nothing leads through its walls. Prints server start-up time and memory. Add `--bake` after changing the valley's ground or moving anything solid outside the first region. |
| `python.exe scripts/check_valley.py` | Walk every road of the valley with normal movement and print the walking times. Add `--shots` for pictures from 18 places. |
| `python.exe scripts/check_traversal.py` | The [slide](design/traversal-moves.md) on flat ground, hills, under a beam, into a wall and off an edge, and the vault over what fits and not over what does not, then both with a friend looking on at 100 ms ping. `--alone` or `--peers` runs one half. |
| `python.exe scripts/check_landmarks.py` | Walk over, under and through the [built landmarks](design/landmarks.md) with normal movement. Add `--shots` for 33 pictures, some from the bridge's deck. |
| `python.exe scripts/check_fights.py` | Scripted Seekers fight every species on one server, faster than the clock. Prints how long each fight lasts against [the targets](design/machine-tuning.md), how long the machine is Exposed, and how many hits it takes to go down. About a minute. |
| `python.exe scripts/check_machines.py --render` | Break a Fanear’s parts, join late and ignite a fleeing Sower. Check the shot direction at release against the server trace under simulated lag. |
| `python.exe scripts/hunt.py test --players 20 --worlds-per-process 20 --render 0 --seconds 48 --lag 60 --loss 1` | Twenty local clients hunt the Scrap-Hound and claim together under simulated lag and loss. Add `--population` to fill the valley with its machines as well. |
| `python.exe scripts/hunt.py test --target bull --players 20 --worlds-per-process 20 --render 0 --seconds 75 --lag 60 --loss 1` | Twenty clients fight the same scaled Bull. See [what this checks](#local-twenty-player-check). |
| `python.exe scripts/hunt.py test --target bull --saved-hunt --players 20 --worlds-per-process 20 --render 0 --seconds 75 --lag 60 --loss 1` | Create 20 saved characters in an isolated test, start them together in the Foundry, collect individual loot and verify the database after shutdown. |
| `python.exe scripts/hunt.py --help` | Development controls for local play and scripted hunts |

The multiplayer hunt can group headless clients into separate worlds in one process. That tests distinct connections and shared outcomes. At most two views render. See [what the local tests establish](../docs/07-platform-and-hosting.md) before interpreting performance numbers.

For a recovery rehearsal, run `python.exe scripts/check_hunt_save.py --recover`. It backs up the hunt, restores into an isolated second world, moves to another safe spot, and closes the client while signed in. A third process verifies the new position, gear, rewards and clean session close. For a manual local backup, [profile_backup.py](scripts/profile_backup.py) accepts `backup --source <database> --output <new-file>`, `verify --database <file>` and `restore --backup <file> --output <new-file>`. Keep backups outside the repository in a private folder. They contain account and session records. Use the main database path even while the game is open. Restore always writes a separate file and leaves the current save in place.

The profile checks use new databases under `Calyx/Saved/ProfileTests/`. To reduce memory during editor captures, set `$env:CALYX_PREVIEW_MEMORY = "compact"` in the PowerShell session. This lowers internal resolution and the cost of lighting and shadows only in offscreen editor gameplay. Visible games, cooking and staged clients keep their own settings.

### Local twenty-player check

One headless editor server runs the encounter. One other process hosts 20 separate client worlds with 20 gameplay connections. Each client uses a different player and sends its own inputs. The server and clients stay on loopback. The packet simulation adds 60 ms per direction and 1% loss in the example above.

In `redrock-group20-claim-a`, 20 simulated players landed 276 hits on one 18,050 HP Bull, broke both valves and won. Each player interacted with the wreck and received three salvage. The server recorded exactly 20 claims. The typical delay from grant to client display was 91 ms and the slowest was 110 ms. All 14 checks passed.

The server averaged 59.81 ticks per second across 864 intervals. The 99th percentile interval was 18.7 ms. Across 15.46 seconds after joining, Unreal counted 237 KiB/s outbound and 39 KiB/s inbound on average, before provider overhead. This short local test uses guest characters. In a [separate saved-character run](../docs/07-platform-and-hosting.md#local-character-saves), all 21 combat and persistence checks passed. Repeat with a packaged dedicated server, a weaker second PC, normal client rendering, a real network and a long session before relying on these numbers for hosting.

Each run writes a summary, per-process telemetry, logs and memory samples under `results/`. Renderer cost, travel across the internet and sustained server capacity remain separate measurements.

## Source and content

- [Project](Calyx/Calyx.uproject) and [runtime](Calyx/Source/Calyx/) contain the active game. C++ uses centimetres, with Z up and +X toward the relay from spawn.
- [Original artwork](assets/) contains prepared meshes, textures, effects and [sound credits](assets/sound/CREDITS.md). [Import tools](scripts/) accompany the Unreal packages. Reimport only the affected asset group. The checked-in game packages are sufficient for normal setup.
- [Design notes](design/) say how each piece of the game is built and how to rebuild it. What grows in the Emerald Reach, and how to change a rule, is in [planting](design/planting.md). The Broken Overpass and the Aqueduct Gate, and how to add the next landmark, are in [landmarks](design/landmarks.md). How checks and builds share one PC is in [parallel runs](design/parallel-runs.md). Plans and rules live in the [numbered documents](../docs/README.md). Most art rebuilds use Blender. A few export shapes from the paused [browser build](../apps/README.md) with Node, or need a raw export kept on one PC.
- [Server target](Calyx/Source/CalyxServer.Target.cs) is a definition for a matching Unreal source build. Standalone server compilation, cooking, staging and external deployment are separate tasks. The launcher uses the local editor in server mode for development.
