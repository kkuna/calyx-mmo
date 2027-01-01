# Calyx for Windows

For a solo game on this PC, open [Play Standalone](../Play-Standalone.cmd). The assembled Windows build opens local character selection and runs independently of the editor. [Play Calyx](../Play-Calyx.cmd) opens the local development version. [Play Together](../Play-Together.cmd) starts two windows on a private world server. Click in a window to control that Seeker. Only the first plays sound. Guest progress lasts for the running world. [Local profiles](#create-a-seeker-and-keep-your-gear) keep a Seeker between sessions. Hosted accounts and internet play come later.

## Create a Seeker and keep your gear

Open `.\Play-Standalone.cmd` for one Seeker or `.\Play-Together.cmd` for two. Pick different slots. In the development build, run `.\Play-Calyx.cmd --profiles` from the game repository. Without that switch, the development launcher starts a temporary guest. A single running world owns the save. Close the solo game before opening a shared one.

1. Pick one of 20 slots with the mouse or the arrow keys and press **Enter**. An empty slot opens the creator. Give your Seeker a unique name with 3–20 characters. Choose a build, face, complexion, hairstyle, hair and eye color, freckles, markings and cloth dye. Turn the model with **A/D** or drag it. **V** changes the zoom.
2. You start with an Arc-Spear, Hunter Bow, Weaver Coat, Reed Gaiters and three Healing Salves. Press **I** and try the Reed Crown, Copper Guards or Reed Charm. Preview a piece, inspect the stat changes and confirm, or press **R** to go back. An unconfirmed outfit is yours alone to see.
3. Kill a Scrap-Hound. Approach the wreck and press **F**. Open your bag and put the Hound Mantle on your back. For different gear, hunt a Fanear for its visor, a Sower for greaves or a Bellow-Bull for gauntlets and a Focus Coil. Weapons and chest armor can accept compatible coils. Select a compatible item and press **U** to review the sockets. Confirm the host and coil. Recover a coil here when there is space in the bag.
4. Near the loom at Sunreach Camp, open **C** and select **Appearance** to restyle your Seeker. In the sheet, **H** hides the headpiece while keeping its stats. **Tab** switches between your gear and appearance. Use **Sign out** or press **F8** twice to return to slot selection.

These slots belong to the Windows user. Anyone playing on that PC can select a free slot. The regular save is `%LOCALAPPDATA%\Calyx\Local\Reach.sqlite`. Keep the database private. A sale, trade or shared town inventory is outside this build. The forge and stash at camp mark future interaction points.

## A first trip through the Reach

- **Explore the creek.** Follow the gold direction marker to the nearest sleeping relay and step close. Wake all three to light the broken ring. Look for the Reedbinder near the reeds. It weaves a mat and looks up when a Seeker approaches.
- **Visit the loom.** Turn left from the starting view, go through the broken arch and climb to the weaver’s terrace. Press **C**. A saved Seeker can edit their appearance here. A guest can use **1** and **2** to try the crown and guards. **Enter** wears the pieces. **Esc** cancels the preview.
- **Practice as a pair.** The Training Automaton is to the right of the starting position. Attack it to wake it. Block its pulse, then spend the stored charge on Arc Slam. Try the bow against its raised crown. The automaton resets after a knockout.
- **Hunt the Scrap-Hound.** Break its jaw to shorten its reach and stop its second swipe. Help defeat it, approach the wreck and press **F** to claim your own mantle. With a saved Seeker, use **I** to equip it. Guests can press **F** again away from the wreck to toggle it.
- **Listen for the Fanear.** Head right from spawn past the training court. Tear off a fan to silence its focused pulse. Keep room for its lunge.
- **Follow the Sowers.** Look for a pair grazing behind the starting trail, toward the workshop side. Shoot the plow to interrupt a charge. As the machine backs away, aim a Fire Arrow at the exposed fuel canister. Step away from the blast. Press **F** by the wreck for your share of salvage.
- **Meet a friend.** Press **P** to invite a player from the roster or mute a guest. Guests can change their display name here. Saved Seekers keep the name chosen at creation. Press **Enter** for chat. Try `/invite Maren Vale` using a friend's full name, then `/accept`, `/decline` or `/leave`. Use `/say` for the world and `/party` for the group. An invited party has a private channel. An open tag groups anyone who types the same tag.

## Through the ring to Redrock Foundry

1. **Take the stairs to the broken ring.** Step onto the upper terrace and press **F** when “Enter Redrock Foundry” appears. Anyone on the same server can join the fight. Wait in the sheltered arrival area for friends to arrive.
2. **Watch the Bull's shoulders.** Aim the bow at a pressure valve and use **3** for Tearblast. Step out of a red cone, dodge across the path of a charge and move clear of the circular smash. A broken valve leaves one side safe from the vapor sweep. Breaking both puts an end to sweeps and makes the Bull charge more often.
3. **Share the gold ring.** Check the number on the cast bar. Get that many Seekers inside the ring before the timer reaches zero to spread the impact.
4. **Help someone up.** Get close to a downed player with a clear line of sight and press **F** once. Stay there for three seconds. Press **F** again or dodge to break away. A downed Seeker normally has 20 seconds. If everyone falls, the team returns to the shelter sooner.
5. **Salvage the wreck.** Move close and press **F** before the next Bull appears. Damage the Bull or revive a teammate who damaged it to earn a share. Each player gets one salvage plus one per broken valve.
6. **Go home.** Walk back to the round floor marker behind the arrival point. Use **F** after combat ends to return to the terrace. The trip keeps your outfit and the lights you woke along the trail.

## Controls

| Keys | Action |
| --- | --- |
| WASD and mouse | Move and look |
| Shift, X | Hold to sprint or walk slowly |
| E, Space | Jump or dodge in your movement direction |
| Q | Swap the Arc-Spear and Hunter Bow |
| Left mouse | Chain spear strikes or hold to draw the bow and release to fire |
| Right mouse | Raise the kinetic shield or zoom the bow |
| 1 · 2 · 3 · 4 with spear | Shock Lunge · Pulse Taunt · Arc Slam · Aegis Dome |
| 1 · 2 · 3 · 4 with bow | Fire Arrow · Frost Arrow · Tearblast Shot · Volley Rain |
| F | Revive, cancel a rescue, travel, salvage or toggle a guest mantle |
| C, I | Character and inventory for a saved Seeker. Guests can use C near the loom. |
| 5 | Use a Healing Salve from a saved inventory |
| R, V, H in the sheet | Cancel the draft, change the view, hide or reveal headgear |
| P, Enter, H | Players, chat, toggle teammate names |
| F1, Tab | Hold for help, free or recapture the pointer |
| Home | Return to your starting spot, reset the relay trail and remove loom pieces |
| F5 | Retry a dropped connection when the prompt appears |
| Esc | Close the top panel or open the game menu. The shared world keeps running. |
| F10 | Open settings at character selection |
| F11, Alt+Enter | Switch fullscreen during play. Confirm a display change within 15 seconds to keep it. |

Saved Seekers unlock the fourth ability on each weapon at **mastery 2** (120 XP with that weapon). Guests can try all four right away.

Click the game after switching back to resume controls and audio. Use **Esc** to change keybindings, sensitivity, sound, HUD, camera shake and graphics. A display change that times out reverts to the previous mode.

## First setup on a development PC

1. Check out the repository with Git LFS. Ensure the large files are present with `git lfs pull` from the game repository after the binaries have been published.
2. Use Windows x64, an Unreal Engine 5.9 installation with C++ sources, Templates and Feature Packs, the matching Visual Studio C++ tools and Windows SDK, and Python 3.10+ with `psutil`. For the automated hunt and movement analyzers, put Node.js (`node.exe`) on PATH. Everyday play needs no Node runtime. The default engine directory is `C:\Program Files\Epic Games\UE_5.9`. Set `CALYX_UE` to override it.
3. From the game repository, use PowerShell to run the following commands in the same environment.

```powershell
.\unreal\scripts\setup.ps1
.\Play-Calyx.cmd
```

Setup verifies the 128 template dependencies against a manifest before copying missing files from the local Epic installation. It preserves locally modified templates. It builds the editor target, stages a private runtime under `cache/` with TCP trace control disabled, then loads the map and key packages. It records the active Python path locally. No game service credentials are required.

For a source change, close the local game and run `.\unreal\scripts\build.ps1`. Repeat setup after an engine or compiler change. Work with a single build or editor process owner at a time. The first launch can take longer while shaders compile.

## Build a standalone game

On a prepared development PC, close Calyx and run `.\unreal\scripts\package.ps1` in PowerShell from the game repository. It builds Win64 Shipping, cooks the content, stages the game and checks the staged files and opening frame. The script accepts `-Phase Build`, `Cook`, `Stage` or `Verify` to repeat one step. Verify launches offscreen with audio muted. The player launcher uses normal sound.

Keep the full `unreal/cache/staged/Windows` directory together. [Play Standalone](../Play-Standalone.cmd) runs the top-level `Calyx.exe` with local profiles. A fresh installation defaults to 1600 × 900 and the launcher leaves the saved display settings in effect. The loose files stay local. [Play Together](../Play-Together.cmd) runs two 960 × 540 windows with reduced graphics and a separate local development server. It uses the packaged clients when available, otherwise the development runtime. Close both windows to end the shared session.

## Local checks

Run these from `game/unreal` in the Python environment used during setup. The launcher records that interpreter locally in `cache/python-path.txt`. Use one command at a time. Results and logs stay under the ignored `results/` and `cache/` folders. Each client uses a local Unreal world. There is no browser server to start.

| Command | What it checks |
| --- | --- |
| `python.exe scripts/weapon_data.py --check` | Native combat numbers match [Weapons.json](Calyx/Config/Weapons.json) |
| `python.exe scripts/local_runtime.py verify_content.py` | The map, native actors, terrain and required art load |
| `python.exe scripts/view_opening.py` | A single 1080p opening frame with clean shutdown |
| `python.exe scripts/check_route.py --connected` | Walk a networked route through both loom choices and all three beacons |
| `python.exe scripts/check_rules.py` | Run Unreal's Calyx automation cases with no rendered window |
| `python.exe scripts/check_hunt_save.py` | Create a Seeker, hunt a real Scrap-Hound, equip the mantle, restart the server and compare inventory, rewards and audit entries. |
| `python.exe scripts/check_profiles.py --grouped` | Exercise slot locks, duplicate names, two characters, a test award, sockets, sign-out, restart and a late observer. Omit `--grouped` for separate client processes on a PC with more memory. |
| `python.exe scripts/check_wardrobe.py` | Use a fresh local slot to drive creation and gear controls and capture five offscreen views. |
| `python.exe scripts/check_desktop.py` | Test key remapping and simulated display rollback, focus loss and resume. Save screenshots of the menu and HUD. |
| `python.exe scripts/check_loop_play.py` | Create a local test character, fight, use menus and chat, sign out and rejoin. Add `--seconds 900` for a 15-minute offscreen run. The display and focus changes are simulated and sound is disabled. |
| `python.exe scripts/staged_pair.py --two-windows --profiles` | Connect two packaged clients to one local editor server. Check that both reach character selection at the same time using a disposable test world. Add `--players 1` for a smaller diagnostic. |
| `python.exe scripts/check_guests.py` | Three guests, party chat, mute and a short absence with a return to the same world |
| `python.exe scripts/check_party.py` | Private invitations, acceptance, decline, channel isolation, reconnect and a founder leaving |
| `python.exe scripts/check_combat.py --render` | Two players against the shared automaton. Omit `--render` for a headless check |
| `python.exe scripts/check_stride.py` | Rapid lateral reversals, foot movement and frame times |
| `python.exe scripts/check_return.py` | A guest reconnects mid-hunt, keeps their outfit and gets one reward |
| `python.exe scripts/machine_data.py --check` | Machine and part definitions match the native tables |
| `python.exe scripts/check_route.py --connected --foundry --headless` | Walk to Redrock and back, keeping the outfit and relay lights. Omit `--headless` for captures on a PC with enough memory. |
| `python.exe scripts/check_bull.py` | Run the solo, group and wipe scenarios in sequence. Use `--scenario group` for just the late join, soak, rescue and personal claims. |
| `python.exe scripts/check_bull.py --capture-solo` | Render a solo fight without a second engine process. Use the connected runs above to check replication. |
| `python.exe scripts/check_navigation.py` | Traversable navigation paths across the valley |
| `python.exe scripts/check_machines.py --render` | Fanear break and late join, Sower retreat and fuel reaction |
| `python.exe scripts/hunt.py test --players 20 --worlds-per-process 20 --render 0 --seconds 48 --lag 60 --loss 1` | Twenty local clients hunt the Scrap-Hound and claim together under simulated lag and loss |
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
- [Design notes](design/) record the original trial and asset construction choices. Current requirements live in the [roadmap](../docs/04-master-build-plan.md) and [migration notes](../docs/08-unreal-migration.md). A few offline art rebuilds use the repo's Three.js generators, Blender, Node tools or a locally retained raw export.
- [Server target](Calyx/Source/CalyxServer.Target.cs) is a definition for a matching Unreal source build. Standalone server compilation, cooking, staging and external deployment are separate tasks. The launcher uses the local editor in server mode for development.
