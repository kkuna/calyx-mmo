# Calyx for Windows

For a solo game on this PC, open [Play Standalone](../Play-Standalone.cmd). The assembled Windows build runs independently of the editor. [Play Calyx](../Play-Calyx.cmd) opens the local development version. [Play Together](../Play-Together.cmd) starts two windows on a private world server. Click in a window to control that Seeker. Only the first plays sound. Guest progress belongs to the running world. Accounts and internet hosting come later.

## A first trip through the Reach

- **Explore the creek.** Follow the gold direction marker to the nearest sleeping relay and step close. Wake all three to light the broken ring. Look for the Reedbinder near the reeds. It weaves a mat and looks up when a Seeker approaches.
- **Try the loom.** From the starting view, turn left and go through the broken arch. Climb to the weaver's terrace. Press **C** at the loom, **1** and **2** to try the reed crown and copper guards, **V** to switch views and **A/D** or the mouse to turn. **Enter** wears the pieces. **Esc** cancels the preview.
- **Practice as a pair.** The Training Automaton is to the right of the starting position. Attack it to wake it. Block its pulse, then spend the stored charge on Arc Slam. Try the bow against its raised crown. The automaton resets after a knockout.
- **Hunt the Scrap-Hound.** Break its jaw to shorten its reach and stop its second swipe. Help defeat it, approach the wreck and press **F** to claim your own mantle. Press **F** again away from the wreck to remove or wear it.
- **Listen for the Fanear.** Head right from spawn past the training court. Tear off a fan to silence its focused pulse. Keep room for its lunge.
- **Follow the Sowers.** Look for a pair grazing behind the starting trail, toward the workshop side. Shoot the plow to interrupt a charge. As the machine backs away, aim a Fire Arrow at the exposed fuel canister. Step away from the blast. Press **F** by the wreck for your share of salvage.
- **Meet a friend.** Press **P** to pick a display name, invite a player from the roster or mute a guest. Press **Enter** for chat. Try `/invite Maren Vale` using a friend's full name, then `/accept`, `/decline` or `/leave`. Use `/say` for the world and `/party` for the group. An invited party has a private channel. An open tag groups anyone who types the same tag.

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
| F, C | Salvage or toggle the mantle, fit gear at the loom |
| P, Enter, H | Players, chat, toggle teammate names |
| F1, Tab | Hold for help, free or recapture the pointer |
| Home | Return to your starting spot, reset the relay trail and remove loom pieces |
| F5 | Retry a dropped connection when the prompt appears |
| Esc | Close an open panel or exit the game |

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

Keep the full `unreal/cache/staged/Windows` directory together. [Play Standalone](../Play-Standalone.cmd) runs its top-level `Calyx.exe` in a 1600 × 900 window. The loose files stay local. Multiplayer on this PC uses [Play Together](../Play-Together.cmd) and the separate development runtime.

## Local checks

Run these from `game/unreal` in the Python environment used during setup. The launcher records that interpreter locally in `cache/python-path.txt`. Use one command at a time. Results and logs stay under the ignored `results/` and `cache/` folders. Each client uses a local Unreal world. There is no browser server to start.

| Command | What it checks |
| --- | --- |
| `python.exe scripts/weapon_data.py --check` | Native combat numbers match [Weapons.json](Calyx/Config/Weapons.json) |
| `python.exe scripts/local_runtime.py verify_content.py` | The map, native actors, terrain and required art load |
| `python.exe scripts/view_opening.py` | A single 1080p opening frame with clean shutdown |
| `python.exe scripts/check_route.py --connected` | Walk a networked route through both loom choices and all three beacons |
| `python.exe scripts/check_rules.py` | Run Unreal's Calyx automation cases with no rendered window |
| `python.exe scripts/check_guests.py` | Three guests, party chat, mute and a short absence with a return to the same world |
| `python.exe scripts/check_party.py` | Private invitations, acceptance, decline, channel isolation, reconnect and a founder leaving |
| `python.exe scripts/check_combat.py --render` | Two players against the shared automaton. Omit `--render` for a headless check |
| `python.exe scripts/check_stride.py` | Rapid lateral reversals, foot movement and frame times |
| `python.exe scripts/check_return.py` | A guest reconnects mid-hunt, keeps their outfit and gets one reward |
| `python.exe scripts/machine_data.py --check` | Machine and part definitions match the native tables |
| `python.exe scripts/check_navigation.py` | Traversable navigation paths across the valley |
| `python.exe scripts/check_machines.py --render` | Fanear break and late join, Sower retreat and fuel reaction |
| `python.exe scripts/hunt.py test --players 20 --worlds-per-process 20 --render 0 --seconds 48 --lag 60 --loss 1` | Twenty local clients fight and claim together under simulated lag and loss |
| `python.exe scripts/hunt.py --help` | Development controls for local play and scripted hunts |

The multiplayer hunt can group headless clients into separate worlds in one process. That tests distinct connections and shared outcomes. At most two views render. See [what the local tests establish](../docs/07-platform-and-hosting.md) before interpreting performance numbers.

## Source and content

- [Project](Calyx/Calyx.uproject) and [runtime](Calyx/Source/Calyx/) contain the active game. C++ uses centimetres, with Z up and +X toward the relay from spawn.
- [Original artwork](assets/) contains prepared meshes, textures, effects and [sound credits](assets/sound/CREDITS.md). [Import tools](scripts/) accompany the Unreal packages. Reimport only the affected asset group. The checked-in game packages are sufficient for normal setup.
- [Design notes](design/) record the original trial and asset construction choices. Current requirements live in the [roadmap](../docs/04-master-build-plan.md) and [migration notes](../docs/08-unreal-migration.md). A few offline art rebuilds use the repo's Three.js generators, Blender, Node tools or a locally retained raw export.
- [Server target](Calyx/Source/CalyxServer.Target.cs) is a definition for a matching Unreal source build. Standalone server compilation, cooking, staging and external deployment are separate tasks. The launcher uses the local editor in server mode for development.
