# Making and reusing Calyx models

Check the closest existing design before using credits. A different hood, a cracked plate or a machine with a second spool can usually be built locally. Keep the part that already works and change the part a player will notice.

| Building | Start here | What to preserve |
| --- | --- | --- |
| Worn pieces | [Seeker fitting](../unreal/design/fitting.md) and [wardrobe](../unreal/design/wardrobe.md) | Head, forearm and back anchors. Check hair, shoulders and the mantle in a roll. |
| Carried weapons | [Bow and quiver](../unreal/design/armory.md) and [maul and staves](../unreal/design/implements.md) | Keep the grip, striking point and mount on the back. Check both weapon slots. |
| Walking, running and attacks | [Foot contact](../unreal/design/footing.md), [combat poses](../unreal/design/battle-pose.md) and [motion candidates](#movement-and-weapon-animations) | Match the UE5 mannequin, preserve planted feet and time contact to the weapon data. |
| A new machine | The [Fanear](../unreal/design/fanear.md), [Sower](../unreal/design/sower.md) and [Bellow-Bull](../unreal/design/bull.md) notes, with their build and check scripts | A recognizable job and enough space for the mechanism to travel. Put pivots on real bearings. |
| Timber, cloth, rope and metal | [Blender workshop kit](waystation/README.md), made for the [browser build](../apps/README.md) and reused in Unreal | Reuse the material sheets and building tools. Derive solid supports and camera collision from the same measurements as the visible model. |
| Faces and surface detail | [First Seeker sculpt](seeker/README.md) | Measure eye spacing, lid travel, neck seam and hair clearance. Keep fine relief in maps. |

## Ready-made character options

All Seekers are [variations of one figure](../unreal/design/kin.md). They share one skeleton, one set of armor mounts and the same movements. A saved Seeker's face, hair and dyes are the player's own choice and live in the save. A guest gets a fixed look by seat.

Before making a new rig, compare these options at the loom and in a crowded clearing.

- [MPFB for Blender](https://static.makehumancommunity.org/mpfb.html) offers a way to make additional adult builds and faces. Check the [license for each pack](https://static.makehumancommunity.org/assets/assetpacks.html). The project labels Hair 01, Shoes 01 and Suits 02 as CC0. Some other packs require attribution. Check the shoulders, eyes, neck seam and guard fit after retargeting.
- [Quaternius Universal Base Characters](https://quaternius.itch.io/universal-base-characters) and the matching [modular fantasy outfits](https://quaternius.itch.io/modular-character-outfits-fantasy) give a consistent humanoid rig and a wardrobe of 62 parts. The creator lists the 12 face controls and 20 hairstyles in the Source edition. Trial the standard rig and one clothed outfit first. Compare its style against Calyx's worn leather, woven wraps and salvaged ceramic plates.

Neither pack is shipped with Calyx. Test a sprint, a hard turn, a blink, a roll, a bow draw and a gear change before committing to a new base. Record sources, permissions and attribution with any imported files.

## Free Fab assets

Check the local library and Fab when a feature needs art, sound, motion, a world-building tool or an example of an Unreal system. Keep the smallest piece that solves the problem. A sample can teach us how to build a feature without adding its project or plugins to Calyx. Use Tripo for missing 3D designs such as a machine, weapon or piece of armor.

The following are candidates, checked against Epic’s Fab catalogue on 1 January 2027. “Free” in a search can mean a single license tier. Verify the tier, price and format again before each acquisition.

| Candidate | Where it could save work | What Epic offered in Unreal 5.9 |
| --- | --- | --- |
| [Free Medieval Environment Props Collection](https://www.fab.com/listings/e1ca7a68-3914-4756-aa15-b7133167b45c) by Adman | Pick a few barrels, sacks or lanterns for the road and smithy. Keep the moving cart’s existing gameplay code. | FBX. Personal and Professional both free. |
| [Free Shrubs Pack (Ultra Realistic Wind)](https://www.fab.com/listings/7ca465ab-fb9c-4d6b-bddb-82c20f604657) by Greenleaf Vision | Test a patch along the ford. Check wind and the cost of dense foliage before scattering. | UE 5.9 asset pack. Both tiers free. |
| [Icelandic Rock Moss Scatter](https://www.fab.com/listings/a47d5ce5-dd6f-42c1-b253-d75cc94301a0) by Quixel Megascans | Break up the base of stonework with small patches of moss. | glTF. Both tiers free. |
| [Free Fantasy Weapon Sample Pack](https://www.fab.com/listings/d5be0dc9-1a41-4be2-a63a-5ed436f3445d) by AFox1 | Check a grip and carry pose from the available static and skeletal meshes. | UE 5.8 asset pack offered. Only Personal was free. Test compatibility. |

Use the [Fab editor tools](https://dev.epicgames.com/documentation/unreal-engine/fab-window-in-unreal-engine) in a separate content project. The game deliberately enables only the plugins it needs. Compare the listing with the player camera before importing a whole pack. Check scale, material references, draw cost, collision and how the model reads beside a Seeker.

Keep source downloads, marketplace projects and account data out of Git. Record the listing, creator, license, acquisition date and modifications for any chosen assets. Review the [applicable terms](https://www.fab.com/eula) before sharing anything, including a source asset in a repository. Only the account holder can accept a license. Never charge a paid tier or substitute store credit for a free listing.

### Art that is not in Git

Every set below is free, and each contributor claims it on their own Fab account. The game plays without any of them. When you bring in a new set, add a row here in the same commit: the listings, where the downloads go, the script that imports them and what they are used for. Give the listing, creator, license, acquisition date and your changes in a section of its own further down.

| Set | Listings to claim | Save the downloads to | Import with | Used for |
| --- | --- | --- | --- | --- |
| Workshop props | [Free Medieval Environment Props Collection](https://www.fab.com/listings/e1ca7a68-3914-4756-aa15-b7133167b45c) by Adman | `unreal/cache/fab-inspect/SourceArt/medievalassetpack.zip` | From `unreal`: `python.exe scripts/local_runtime.py workshop_props.py` | Crates, sacks, barrels and a lantern [west of the Reach](../unreal/design/west-reach.md) |
| Reach ground and rocks | Six by Quixel Megascans: [Forest Floor](https://www.fab.com/listings/dae56d09-862c-4f77-9e72-a41281c49633), [Uncut Grass](https://www.fab.com/listings/69f0e5f2-0fce-43f5-b737-b3d18de2eb62), [Forest Path](https://www.fab.com/listings/6614ed94-d322-48eb-aa7c-658c2d7db47e), [Pebble Ground](https://www.fab.com/listings/46b12aaf-9ea8-4246-af71-56512059a77d), [Mossy Forest Boulder](https://www.fab.com/listings/8cf6b5fa-fc74-4e00-aa37-8cb239bf9782), [Nordic Forest Cliff Large](https://www.fab.com/listings/3a67a52f-0d3c-4f84-aa60-67b771062e0a) | First add each listing to the library of the Epic account your editor is signed in to. Then download them to `unreal/cache/fab-world/`, as the six zips [named below](#scanned-ground-and-rocks). Do not unpack them | From `unreal`: `python.exe scripts/local_runtime.py fab_world_import.py` | Meadow, forest floor, road, creek bed, boulders and the cliffs in the banks. See [the scanned ground](../unreal/design/scanned-ground.md) |
| Roads and wrecks | 19 listings: 18 by Quixel Megascans and Burned-out Cars by Renafox. [The list](#roads-and-wrecks) | `unreal/cache/fab-inspect/SourceArt/road/`, as zips | From `unreal`: `blender -b --factory-startup --python-exit-code 1 --python scripts/fab_road_prep.py`, then `python.exe scripts/local_runtime.py fab_road_import.py` | [The old road](../unreal/design/old-road.md) under the Broken Overpass: asphalt, guard rail, barriers, car shells and scrap |
| Captured movement | [Game Animation Sample](https://www.fab.com/listings/880e319a-a59e-4ed2-b268-b32dac7fa016) by Epic Games | Anywhere, as the Unreal project Fab creates. Write its folder into `unreal/cache/motion-sample.txt`, or set `CALYX_MOTION_SAMPLE` | From `unreal`: `python.exe scripts/motion_import.py`, after building the editor. Then `python.exe scripts/move_import.py` for the slide and the vault | [How the Seeker walks, runs, turns, stops and jumps](../unreal/design/movement.md#captured-clips), [slides and vaults](../unreal/design/traversal-moves.md#the-recorded-clips) |
| Recorded fighting | [Paragon: Sparrow](https://www.fab.com/listings/7d76ddf0-d9ce-4d00-939e-d72793534d01) by Epic Games for the Hunter Bow, [Mega Spear Animation Pack](https://www.fab.com/listings/a6f8de4a-b0a3-4b9b-8afc-bd6f1bf20bfa) by Infectedfury for the Arc-Spear | Any Unreal project, with the editor's Fab window. Write that project's `Content` folder into `unreal/cache/kits.txt`, or set `CALYX_KITS` | From `unreal`: `python.exe scripts/kit_import.py Bow`, then `python.exe scripts/kit_import.py Spear`, after building the editor | [How she fights](../unreal/design/battle-pose.md#recorded-clips) |
| Clips on trial for the Arc-Spear | The five under [Clips on trial](#clips-on-trial) | `unreal/cache/fab-inspect/Content`, with the editor's Fab window | From `unreal`: `python.exe scripts/trial_clips.py Mega Dogun Terra Greystone Steel`. Nothing enters the game | Short films to choose from |

### Workshop prop check

On 1 January 2027 we acquired [Adman’s collection](https://www.fab.com/listings/e1ca7a68-3914-4756-aa15-b7133167b45c) under the [Fab Standard License](https://www.fab.com/eula). The local ArtInspect project holds five test props under `/Game/AdmanTest`. The [west of the Reach](../unreal/design/west-reach.md) uses local imports of those five pieces. Their source files and editable Unreal packages stay out of Git.

| Prop | Height | Triangles in Unreal | Best use |
| --- | ---: | ---: | --- |
| Wooden crate | 73 cm | 1,280 | Repeated supply stacks |
| Tied sack | 86 cm | 1,344 | Bundles by the cart |
| Barrel | 99 cm | 3,324 | A few at the smithy |
| Bucket | 41 cm | 5,580 | Close workbench detail |
| Round lantern | 43 cm | 8,816 | One near the player. Simplify it for repeated use. |

The FBXs imported at their supplied scale with a pivot at the base. Each has one UV channel, one material and one convex collision hull. The five materials use 16 source maps at 2048 × 2048. Calyx limits them to 1024 × 1024 for gameplay. Only the lantern has a metallic map. On reimport, replace the previous collision to avoid stacked hulls. Unreal reopened all 26 assets and the saved material connections passed the offline check.

The FBXs lack smoothing groups. In the Reach, enable instanced static mesh usage on each material before compiling and saving. The first depot pass showed grey props without that flag. The corrected game capture showed timber, hoops and sackcloth. The local meshes are decorative. [WestReachArt](../unreal/Calyx/Source/Calyx/WestReachArt.cpp) supplies the same play surfaces on the server and on clients without those assets. Keep the editable Blender scene and source downloads in the ignored review folder.

### Scanned ground and rocks

Six listings by Quixel Megascans, offered free under the [Fab Standard License](https://www.fab.com/eula).

**How we got our copy.** The files were downloaded on 1 January 2027 through the install call of the editor's Fab toolset (`InstallFabListing`), together with [DZ Sample Trees](#tree-trial). The toolset's library search (`SearchFabMyLibrary`) listed none of the seven at the time. Downloading anyway was a mistake: it should have waited for the owner. Only the account holder can accept a license, and a download link that works is not a claim. Later that day the owner's library on Fab's website showed all seven, along with the Medieval Village sample, Forest Strip and Sandstorm FX. We do not know whether they were there before the download. On the evening of 1 January 2027 the owner reported an unexplained problem with the accounts and downloads were paused. It was not an account problem, as the next paragraph explains, and downloads of listings the owner has confirmed may go ahead.

**Do not trust that search alone.** On the evening of 1 January 2027 the owner signed in again through the editor and compared account IDs: the editor and the website use the same Epic account. The website showed 15 items in its library; the editor's search showed one, asked twelve different ways (no terms, by keyword, by format, by order). So the search is at fault, not the account. Asked again a day later, on 2 January 2027, it still showed one. Epic's own code for these tools (`Engine/Plugins/Fab/Source/FabToolset`) says the list can lag behind the website, passes the server's answer on unchanged, and needs no library entry to install a free listing: only a limited-time-free or paid listing must be owned first, and a complete project cannot be installed by these tools at all. So the faulty list does not stop us using free listings. When it says a listing is missing, stop and have the account holder look at their library on the website. Their word that a listing is there is what allows a download; the search is not.

Add each listing to your own library first, then save its file to `unreal/cache/fab-world/`:

| Listing | File, glTF format | Size | Becomes |
| --- | --- | ---: | --- |
| Uncut Grass | `uncut_grass_oilpt20_2k_ue_mid.zip` | 25 MB | Turf everywhere in the Reach |
| Forest Floor | `forest_floor_sfjmafua_2k_ue_mid.zip` | 26 MB | Ground under trees |
| Forest Path | `forest_path_ugsnfawlw_2k_ue_mid.zip` | 26 MB | Roads, and the grain of brown tracks in the valley |
| Pebble Ground | `pebble_ground_uk1medslw_2k_ue_mid.zip` | 25 MB | The creek bed, and old cobbles in the road |
| Mossy Forest Boulder | `mossy_forest_boulder_wfstcdnaw_ue_high.zip` | 95 MB | All 145 boulders and the 21 kerb blocks of the western road |
| Nordic Forest Cliff Large | `nordic_forest_cliff_large_xibsff1_ue_high.zip` | 107 MB | 17 cliffs in the banks that close the valley |

- **Getting the files.** Once the listing is in the library of the account your editor is signed in to, choose glTF on its page, at 2K for the four surfaces and at the High tier for the two rocks. These names come from the editor's plugin. We have not compared them with a download from the website. A zip with another name works as long as the short code in it is there, such as `sfjmafua`.
- **Nothing else to set.** The import needs no plugin, no network and no step in the Fab window. It takes about 25 seconds and can be run again at any time. Build the editor first.
- **What we changed.** Textures are capped at 2048 × 2048, and the green of the normal maps is turned over for Unreal. Colours are scaled to the surfaces they replace. The boulder is squashed to three cuts of our own boulders' size. The cliff keeps its shape and gets a mirrored twin. Both use Nanite, at 14,252 and 20,292 triangles.
- **The rocks' textures come at 4K** and are used at 2K, which looks sharp at the game's camera distance. We did not compare the two side by side.
- **The cliff has no back.** Keep it in a hillside.
- **The path is wood chips and litter up close.** On its own it looks like garden mulch. Cobbles showing through in patches fixed that.
- **A surface scan on a steep slope looks wrong** when it is stretched to hide repeats, because the chips grow to the size of a hand. Steep ground keeps our own stone.


### Captured movement

Epic's [Game Animation Sample](https://www.fab.com/listings/880e319a-a59e-4ed2-b268-b32dac7fa016), free on Fab under its standard licence. We used the owner's copy of the UE 5.9 project on 2 January 2027. Add the sample to your own library and create the project, for example in `C:\Users\<you>\Documents\Unreal Projects\GameAnimationSample`.

- **What we take:** 363 movement clips (`M_Neutral_*`). None of its characters, code, blueprints or sounds.
- **What we change:** the clips are retargeted to the template's mannequin and lose their notifies and curves. The script only reads the sample. It works in `unreal/cache/motion-import` and writes to `Calyx/Content/Hunt/LocalMotion`, 340 MB, which Git ignores. It takes about two minutes.
- **For the slide and the vault** `move_import.py` takes four more in the same way: three of `Slide` and one of `Traversal/Hurdle`. They go to `LocalMotion/Moves`, 5 MB, in one minute. `motion_import.py` leaves that folder alone.
- **The page says "Allow use with AI: No".** Owner's decision, 2 January 2027: the mark is about training AI. Working with the clips through AI assistants is fine, so they stay.

### Recorded fighting

Two free listings on Fab, installed on 2 January 2027.

| Listing | Creator | Licence | For |
| --- | --- | --- | --- |
| [Paragon: Sparrow](https://www.fab.com/listings/7d76ddf0-d9ce-4d00-939e-d72793534d01) | Epic Games | Fab standard, both tiers free | Hunter Bow |
| [Mega Spear Animation Pack](https://www.fab.com/listings/a6f8de4a-b0a3-4b9b-8afc-bd6f1bf20bfa) | Infectedfury | Fab standard, Personal tier. The Professional tier is paid | Arc-Spear: the combo and Arc Slam |

**Licence of the Mega Spear pack:** the owner confirmed on 2 January 2027 that the project qualifies for Fab's Personal tier of the Mega Spear Animation Pack: a solo developer making a non-commercial game for a group of friends.

- **What we take:** the animations of the actions named in `unreal/scripts/kit_import.py`, retargeted to the template's mannequin. No model, material, effect, sound or code comes along. The import needs the skeleton and the mesh it belongs to, and leaves both in its scratch project, `unreal/cache/kit-import`.
- **Where it goes:** `Calyx/Content/Hunt/LocalKits/<weapon>`, which Git ignores. The bow takes 3 MB, the spear 1.2 MB. Without them both weapons fight with their drawn poses.
- **Retired:** the owner played clips for all five weapons on 2 January 2027 and liked only the bow's. [Feng Mao](https://www.fab.com/listings/af344d79-eca6-4b6c-aae9-87c617a27ba1) for the spear, [Kwang](https://www.fab.com/listings/f4c67e92-b976-4b5b-ab9f-4c25b010f6f3) for the maul, [Gideon](https://www.fab.com/listings/51935254-f70f-400a-8ca5-91a3e1b83e3b) and [The Fey](https://www.fab.com/listings/9afbcde6-4a14-4018-95c3-2f3a2e1da858) for the staffs are not needed. If `LocalKits` holds `Maul`, `Pulse` or `Mender`, or a `Spear` from before that day's change, move them out and import the spear again. The game uses whichever kits it finds there.

### Clips on trial

Five free sets, installed on 2 January 2027, so that the owner could choose the Arc-Spear's moves from film. Only the chosen one is [in the game](#recorded-fighting). Only the animations are used, with the skeleton and mesh they need for retargeting. They are retargeted as recorded: not mirrored, not limited and not stretched.

| Listing | Creator | Licence | What it has for a spear and shield |
| --- | --- | --- | --- |
| [Mega Spear Animation Pack](https://www.fab.com/listings/a6f8de4a-b0a3-4b9b-8afc-bd6f1bf20bfa) | Infectedfury | Fab standard. **Only the Personal tier is free**, the Professional tier is paid. [We use the Personal tier](#recorded-fighting) | One-handed jabs, thrusts, swings and a stab into the ground. No shield moves |
| [FREE Sword & Shield Animation Pack](https://www.fab.com/listings/6e1bc550-9e9d-45e7-a36a-a3bfd50dac85) | DOGUN | CC-BY. The game must name the work, the creator and the licence, link to both, and say that the clips were retargeted | Two combo cuts, a leap, a double cut and a held guard |
| [Paragon: Terra](https://www.fab.com/listings/5ea6bcb6-e43e-4bbe-813f-c19d8c907565) | Epic Games | Fab standard, both tiers free | Axe sweeps, a shield guard with a thrust from behind it, a raised weapon, a kneel behind the shield |
| [Paragon: Greystone](https://www.fab.com/listings/122fd7bf-6f12-4304-a930-cccbbacdaebc) | Epic Games | Fab standard, both tiers free | Sword cuts, a short parry, a shield raised in front |
| [Paragon: Steel](https://www.fab.com/listings/5c0e13c1-8d00-4213-8a05-5c501c01548d) | Epic Games | Fab standard, both tiers free | A shield charge. His right hand is empty, so only shield moves fit |

**The owner watched the films on 2 January 2027 and chose the Mega Spear Animation Pack.** The owner also said: "The shields need to be bigger."

Looked at and not downloaded: [Warrior Combat Mocap sample](https://www.fab.com/listings/45dd962a-16ca-404b-9aaa-06c9cea93abc) has sabre, two-handed axe and bow, and no shield. [Motifect Combat Motion Pack](https://www.fab.com/listings/af87dd66-962e-4079-8e2e-6ec665818c90) has 40 general clips, as FBX only.

- **Where it goes:** `unreal/cache/spear-trial`, a scratch project with a content plugin of its own. The game's `Content` never holds a trial clip, and no cook or package reads that folder. A film run mounts it for itself, and the code that does so is left out of Shipping builds.
- **How to make the films again:** [Choosing clips from film](../unreal/design/battle-pose.md#choosing-clips-from-film).

### Roads and wrecks

19 free listings dress the [old road](../unreal/design/old-road.md). 18 are by Quixel Megascans and one is by Renafox. We downloaded them on 2 January 2027 from a list the owner had approved. Fab's own details gave each as free for personal and professional use, without a time limit, under the [Fab Standard License](https://www.fab.com/eula). The game draws its own generated pieces where these are missing.

Add each listing to your own library first. Save its zip, without unpacking it, to `unreal/cache/fab-inspect/SourceArt/road/`. Choose glTF: 2K for the five flat ones, the High tier for the models. Take the FBX of the cars. Another file name works as long as the short code in it is there, such as `tiggcjdo`, or `burned-out-cars`.

| Listing | File | Becomes |
| --- | --- | --- |
| [Asphalt Road](https://www.fab.com/listings/fc52e5d3-8c95-4e0e-af45-0763cbd3ffd9) | `asphalt_road_tiggcjdo_2k_ue_mid.zip` | The smooth asphalt |
| [Asphalt Road, the coarse one](https://www.fab.com/listings/ac762235-2f74-4f42-bdd5-b9372615be87) | `asphalt_road_rltw3fp0_2k_ue_mid.zip` | The worn asphalt |
| [Asphalt Crack](https://www.fab.com/listings/faf4ac0f-c456-44e1-9d72-895c67d3a860) | `asphalt_crack_rmopu2p2_2k_ue_mid.zip` | Cracks, as a mask |
| [Road Crack](https://www.fab.com/listings/58ea4b71-bb82-447c-a873-8ff962d114c9) | `road_crack_sfisjpg_2k_ue_mid.zip` | Cracks, as a mask |
| [Damaged Road Marking](https://www.fab.com/listings/e9ac244c-2263-4e27-9fbe-a82f434d4d4f) | `damaged_road_marking_sblqjrp2_2k_ue_mid.zip` | How the lane line flakes, as a mask |
| [Asphalt Debris Pack](https://www.fab.com/listings/00f021df-e2f7-45ba-b3df-5dd40f671fe6) | `asphalt_debris_pack_tlhjacuva_ue_high.zip` | Broken chunks at the verge, 1.3 to 4.6 times their size |
| [Modular Metal Guardrail Kit](https://www.fab.com/listings/e9c477ce-b9e7-47c0-946a-d6a9b9b7ac4f) | `modular_metal_guardrail_kit_uh5gcflfa_ue_high.zip` | The guard rail, on the road and on the overpass |
| [Concrete Barrier](https://www.fab.com/listings/8ce89649-c62a-4779-96fa-ca8ed4006287) | `concrete_barrier_tlirffpfa_ue_high.zip` | A barrier |
| [Broken Concrete Barrier](https://www.fab.com/listings/b6e56b8e-2189-43d5-bff2-cc8ede1a6575) | `broken_concrete_barrier_tlirchzfa_ue_high.zip` | A broken barrier |
| [Old Concrete Barrier](https://www.fab.com/listings/a1cf1b6f-f259-4a9e-a471-3f8d51533818) | `old_concrete_barrier_vjcrfiy_ue_high.zip` | The long barrier, also on the overpass |
| [Traffic Cone](https://www.fab.com/listings/af905a0b-5d43-4d1f-8623-6213daed84af) | `traffic_cone_uhrhabqfa_ue_high.zip` | Two cones, bleached and dirty |
| [Burned-out Cars](https://www.fab.com/listings/27b166cf-8de6-47c0-9cc3-928db828cff1) | `burned-out-cars.zip` | The car shells. By Renafox, FBX |
| [Car Door Rusty 03](https://www.fab.com/listings/2d43ffc3-4f27-48cc-a4f2-3aec33a611a8) | `industrial_junkyard_vehicle_car_door_rusty_03_xgxnfd1_ue_high.zip` | Scrap by the cars |
| [Car Hood Rusty 01](https://www.fab.com/listings/0fbca98c-3c16-4884-9c13-7c2ac5ecddb8) | `industrial_junkyard_vehicle_car_hood_rusty_01_xgxnfbv_ue_high.zip` | The same |
| [Fender Rusty 01](https://www.fab.com/listings/f68ecc8e-c00d-4578-a5f5-508ec41074dc) | `industrial_junkyard_vehicle_fender_rusty_01_xf3rbbl_ue_high.zip` | The same |
| [Panel Body Rusty](https://www.fab.com/listings/e318bd36-387d-41fa-a19d-493d05793f13) | `industrial_junkyard_vehicle_panel_body_rusty_xgxnadr_ue_high.zip` | The same |
| [Trunk Lid Old](https://www.fab.com/listings/d1c03634-dace-4e0e-819b-95844b57ec27) | `industrial_junkyard_vehicle_trunk_lid_old_xgzhddc_ue_high.zip` | The same |
| [Scrap Car Part Rusty 01](https://www.fab.com/listings/823fd0b0-c27f-4caf-b998-cc861dabb3d6) | `industrial_junkyard_scrap_car_part_rusty_01_xh2kbey_ue_high.zip` | A clutch plate by a car |
| [Tire Rubber Weathered 01](https://www.fab.com/listings/38fce45f-30a3-4b84-ae6f-dc4fd90273c8) | `industrial_sawmill_vehicle_tire_rubber_weathered_01_yc2kdcsqx_ue_high.zip` | Tyres. A tractor's, at half size |

Then, from `unreal`, with the editor built:

```
blender -b --factory-startup --python-exit-code 1 --python scripts/fab_road_prep.py
python scripts/local_runtime.py fab_road_import.py
```

The first takes 40 seconds and the second about a minute. Set `FABROAD_ONLY=materials` for the second to redo only the materials, in 15 seconds.

**What we changed.** Textures are at most 2048 × 2048. Zinc, paint and soot become old rust, and the light and dark of the scan stay. The cars come 7.5 m long and are scaled to 4.6 m. The cracks and the flaking line are only used as masks. Each piece is turned and sized to the generated one it replaces.

**Tried and not used**, all downloaded the same day. Nobody needs them.

| Listing | Creator | Why not |
| --- | --- | --- |
| [Asphalt Rubble](https://www.fab.com/listings/242233c4-ff05-4f94-afc7-760c04a7ff03) | Quixel Megascans | The same chunk is in the Debris Pack |
| [Road Marking](https://www.fab.com/listings/845055d1-78a2-4035-a6f8-7b7f7f0fb1ef), [Worn Painted Road Marking](https://www.fab.com/listings/17104c3c-8fcf-4334-a0d8-18fbdb76699b) | Quixel Megascans | One flaking mask is enough |
| [Stop Slow Traffic Sign](https://www.fab.com/listings/d62fe2d0-ef61-4977-af21-38b36fde994a) | Quixel Megascans | A hand paddle with a readable word |
| [Weathered Concrete Barriers](https://www.fab.com/listings/4387aed8-fcfa-4d5e-8667-c95f0d00ce6a) | Guy in a Poncho | Strong red and yellow stripes |
| [Freeway Props](https://www.fab.com/listings/b200bac9-1cd3-4cfc-bd69-4e3fcd6f527f) | Dekogon Studios | 4 GB. Signs and lamps we can make ourselves, though the lamps are good |
| [Traffic Sign Pack VOL1](https://www.fab.com/listings/8253c19b-9d6c-405c-9404-37559697163e) | Broken Project | Plates of 256 triangles, easily generated |
| [Power Pole](https://www.fab.com/listings/6dc42f5b-ba6f-4ad4-b6a2-3bad5b248f35) | Octooooo | CC-BY, so it needs a credit in the game. Useful later for pylons |

**Not downloaded:** [Broken asphalt road - free](https://www.fab.com/listings/3e7209a9-d4eb-4a96-95e5-d924dc94f5a4) and [Tyres concrete heap](https://www.fab.com/listings/22aa1aa6-5484-4150-983a-d9c8517f1ca2) by matousekfoto. Only their personal license is free.

### Tree trial

On 1 January 2027 we tried [DZ Sample Trees](https://www.fab.com/listings/7c95ac5f-246e-42fb-9d2a-4807db87f69d) by DropZone Studios, offered under the same license, in the inspection project and then in the game. It was [downloaded the same way](#scanned-ground-and-rocks). Its pine, aspen and cork oak took the places of 11 trees beside the western road, at the same heights. They are not in the game now, and nobody needs to download them yet.

| | Today's trees | DropZone's |
| --- | --- | --- |
| Leaves | Large and flat, like cut paper | Small and natural. Colder and darker than the valley's green |
| Bark and light | Plain bark, heavy shade | Real bark, and light reaches the ground |
| GPU on Epic, western road, standing | 8.21 and 8.26 ms | 8.83 and 8.95 ms |
| The same while walking | 8.59 and 8.60 ms | 9.00 and 9.02 ms |
| The same standing, with shadows off | 7.63 ms | 7.98 ms |
| Files | In Git | 411 MB, out of Git, with textures up to 8K |

So 11 trees cost about 0.6 ms more, and nearly half of that is their shadows. The Reach has 906 trees.

- **Worth keeping:** the pine and the cork oak, as a few trees close to the paths, with their leaves tinted warmer.
- **Not worth keeping:** the aspen. It is a narrow column and looks like a garden cypress.
- **Not for the whole valley** until they have been made cheaper. Measure 40 or more of them together first. Distant trees can stay as they are.
- All three use Nanite with masked leaves. At their own size they are 28, 23 and 16 m tall, so the pine needs about 0.6 and the oak 1.0 to match ours. They have no collision, and ours stays.

### Medieval village sample

[Medieval Village Megascans Sample](https://www.fab.com/listings/2e11a225-a6ea-4781-a3e1-fe975b461894) is a complete project that the Fab tools inside the Unreal editor cannot download. It was never looked at, and on 2 January 2027 it was dropped: Sunreach is to be rebuilt on the ruins of a modern ground station, and medieval buildings do not fit. See [The Old World and what is left of it](../docs/13-old-world-and-what-is-left.md). Do not take buildings from it.

### Sound effects

Listen to the [existing cues](../unreal/design/sound.md) first. Compare a new take at the same perceived volume and camera distance. Keep attack warnings audible and preserve the limits on simultaneous sounds.

- [Free Realistic Sword Sound Effects](https://www.fab.com/listings/041c5773-f40e-4ae6-bb8b-8a3f36b20c27) has swings, hits and sharpening. Try one sharpening sound at the forge or a metal contact on a machine plate. Separate the swing from the impact so a miss stays a miss.
- The [300 SFX sampler](https://www.fab.com/listings/d1b36087-7ae3-4551-a53d-2202c588c9b5) offers two takes per cue, including spear hits, shield handling and footfalls. Compare its concrete walk to our local stone recordings. The creek already has [unused local splash recordings](../apps/client/public/sfx/CREDITS.md).

### Environments and Unreal tools

- [Electric Dreams](https://www.fab.com/listings/d79688f5-29be-4fb2-a650-2d4a813f5306) shows how Unreal can distribute plants and rocks along a curve. Study the spline example for a single stretch of the ford. Leave paths, combat sightlines and interactable objects clear. Keep shared collision, harvesting and spawn locations under server control.
- [Lyra Starter Game](https://www.fab.com/listings/93faede1-4434-47c0-85f1-bf27c0820ad0) is a useful reference for multiplayer gameplay systems. Check that a proposed tool works with our engine version, the Windows package and the headless server before adopting it. Keep editor-only tools out of the client and server builds.

### World and ground

Checked on 1 January 2027 against Fab’s public listing data. The [scanned ground and rocks](#scanned-ground-and-rocks) of the first batch are in the Reach. The rest is not in the game. “Both” means the Personal and Professional tiers are free.

Quixel Megascans are free on Fab today. Quixel [announced it](https://quixel.com/news/update-megascans-are-going-free-again) on 5 November 2026 and gave no end date. Add the ones we want to the library anyway. Megascans come from one creator and should look like they belong together. Most list FBX, glTF or texture downloads and no Unreal asset pack, so expect to import them and turn on Nanite ourselves.

The ground today is [generated meshes](../unreal/design/valley.md), not a Landscape. Surface textures can go on those meshes. An automatic landscape material has to wait for a Landscape.

| Candidate | Where it would go | What Fab listed |
| --- | --- | --- |
| [Forest Floor](https://www.fab.com/listings/dae56d09-862c-4f77-9e72-a41281c49633) and [Uncut Grass](https://www.fab.com/listings/69f0e5f2-0fce-43f5-b737-b3d18de2eb62) by Quixel Megascans | Under the Reach woods and meadows | Surface scans, 2 × 2 m. Both. |
| [Forest Path](https://www.fab.com/listings/6614ed94-d322-48eb-aa7c-658c2d7db47e) and [Pebble Ground](https://www.fab.com/listings/46b12aaf-9ea8-4246-af71-56512059a77d) by Quixel Megascans | Roads in the Reach and the bed of the ford | Surface scans, 2 × 2 m. Both. |
| [Canyon Rocky Ground](https://www.fab.com/listings/38029a85-6f25-4944-9f9d-60c9a6163f06) and [Cracked Sandstone Mud](https://www.fab.com/listings/f7b31bff-2684-43c3-b543-3df7e52c03f0) by Quixel Megascans | Redrock floor and dry channels | Surface scans, 2 × 2 m. Both. |
| [Fresh Snow](https://www.fab.com/listings/6b239c80-a0e3-48a4-a9bd-fdbb47ad539e) and [Volcanic Gravel Ground](https://www.fab.com/listings/3ca1a0c0-7a72-45f2-b7ba-78e47e3f53ff) by Quixel Megascans | Frostveil and the Signal Crater | Surface scans, 2 × 2 m and 3 × 3 m. Both. |
| [MW Landscape Auto Material](https://www.fab.com/listings/6602874e-ef24-48c9-9055-a7ac07384696) by MAWI United | Later, once the ground is a Landscape | UE 5.2 to 5.9 asset pack. Mostly 4K textures. Both. |
| [DZ Sample Trees](https://www.fab.com/listings/7c95ac5f-246e-42fb-9d2a-4807db87f69d) by DropZone Studios | First tree trial. Use the pine, aspen and cork oak and leave the palms | UE 5.1 to 5.9. Nanite, 62,000 to 493,000 triangles, mostly 4K. Both. |
| Megaplants [Baltic Pine](https://www.fab.com/listings/a2b04e81-5075-479f-a9d2-4940022f330a) and [English Oak](https://www.fab.com/listings/83642c38-7661-4df1-8629-0422e1898d26) by Quixel | Trial only. Compare with the trees above | UE 5.7 to 5.8. Needs the experimental Nanite Foliage setting. Both. |
| [Mossy Forest Boulder](https://www.fab.com/listings/8cf6b5fa-fc74-4e00-aa37-8cb239bf9782) and [Nordic Forest Cliff Large](https://www.fab.com/listings/3a67a52f-0d3c-4f84-aa60-67b771062e0a) by Quixel Megascans | Reach boulders, banks and the passes | FBX and glTF. About 2 m and 13 m across. Both. |
| [Red Sandstone Cliff](https://www.fab.com/listings/727ee1ec-189b-4719-96da-6493c472c423) and [Massive Sandstone Cliff](https://www.fab.com/listings/4f2be7b3-22de-418c-bd78-5b6dfe78e6a7) by Quixel Megascans | Redrock canyon walls | FBX and glTF. About 10 m and 18 m across. Both. |
| [Ice Cliff](https://www.fab.com/listings/82a92999-bb1e-4ad0-bfde-fbed9aa1535c) and [Volcanic Dolerite Cliff](https://www.fab.com/listings/75f33c57-50f6-4efe-9194-0cf93b922e7f) by Quixel Megascans | Frostveil channels and the Crater rim | FBX and glTF. About 7 m across. Both. |
| [Medieval Village Megascans Sample](https://www.fab.com/listings/2e11a225-a6ea-4781-a3e1-fe975b461894) by Quixel | Dropped on 2 January 2027. It does not fit [the Old-World look](../docs/13-old-world-and-what-is-left.md) | Complete UE 4.26 to 5.9 project. Both. |
| [Medieval Modular Wall](https://www.fab.com/listings/c43713b5-1633-40c6-8ec9-39a8b1bd9ee5), [Half Timbered Corner Wall](https://www.fab.com/listings/3bd5d618-43b5-47a7-bc68-f90871a1956c) and [Modular Wooden Fence](https://www.fab.com/listings/117eb23f-f678-4419-8752-7bc15ebe9620) by Quixel Megascans | Only the wooden fence, as Seeker infill between Old-World posts. The stone and half-timbered walls do not fit [the Old-World look](../docs/13-old-world-and-what-is-left.md) | FBX and glTF. Both. |
| [Unfinished Building](https://www.fab.com/listings/25f2e7e5-5cca-48a5-99a3-35c38b8240ac) by Quixel Megascans | Concrete frames in Sunk Street | UE 5.4 to 5.9 asset pack. 50 meshes, textures up to 8K. Both. |
| [Church Ruin Arch](https://www.fab.com/listings/cb1c3e85-2059-47a2-9bc3-8e03f4bf58ad) by Quixel Megascans | Try as part of an aqueduct pier or the Aqueduct Gate | FBX and glTF. 3.5 m tall. Both. |
| Industrial Purification [pipe](https://www.fab.com/listings/626dda59-1906-4a92-b35f-c567c26698ee) and [valve](https://www.fab.com/listings/5011d382-a947-4e44-add4-4465cfdfa4aa) by Quixel Megascans | Foundry and the broken aqueduct | FBX and glTF. Both. |
| [Wasteland Props Free Pack](https://www.fab.com/listings/14520abb-223c-4cc9-a286-f032b406b3fe) by Meshingun Studio | Barrels, tyres and crates for the Raider Yard | UE 5.1 to 5.9. 109 Nanite meshes, 4K textures. Both. |
| [Forest Strip, PCG Biome Generator](https://www.fab.com/listings/473b11b3-12c7-463e-8627-c37c8b4a68aa) by EzBiomes | Study its tree lines along roads and water | **Limited-time free.** UE 5.6 to 5.8 project. |
| [Sandstorm FX](https://www.fab.com/listings/707760fe-c844-477b-8463-bab6230d9bd8) by VFX4GAME | Redrock dust | **Limited-time free.** UE 5.0 to 5.9, about 2.8 GB. |

The two limited-time listings are paid ones discounted to free. The account holder has to claim them. Reports say the offer ends on 12 January 2027 at 14:59 UTC. Epic’s own page could not be read to confirm that.

Megaplants and Nanite Foliage are [experimental](https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-foliage) in 5.9. Quixel’s listings advise against shipping with them. Settle that before planting with them.

Megascans surfaces and buildings can carry 8K textures. Import at 2K unless the camera shows a difference. The art stays local and out of Git, so keep collision in code as the [west Reach](../unreal/design/west-reach.md) does.

Skip stylised village and nature packs. Of the free Epic samples, Valley of the Ancient needs about 205 GB, and Open World Demo Collection and Soul: Cave are old. Electric Dreams is still worth studying for its PCG graphs.

### Movement and weapon animations

The [Seeker follows the UE5 mannequin](../unreal/design/seeker.md). Check for clips on that skeleton before commissioning motion capture. These are candidates for review, with no imports yet.

- **Locomotion.** Epic’s [Game Animation Sample](https://www.fab.com/listings/880e319a-a59e-4ed2-b268-b32dac7fa016) demonstrates motion matching and traversal. Compare its run transitions and shoulder motion to the Seeker’s, particularly during changes of direction.
- **Attack weight.** [Warrior Combat Mocap sample](https://www.fab.com/listings/45dd962a-16ca-404b-9aaa-06c9cea93abc) includes a two-handed overhead chop, a side swing and two bow shots. Start by comparing the side swing with the [Shock-Maul](../unreal/design/role-pose.md). Preserve both grips and check that the hammer face meets the target on the frame the server applies damage. The sample’s bow string is static, so retain our string and release controls.
- **Starts and stops.** [Cosindra’s sampler](https://www.fab.com/listings/66b4c490-1276-40a6-b9cd-bcee21e7a098) has in-place starts, stops and a jog on Manny. Its 180° pivots suit a running turn. Repeated left-right strafes need a short plant and weight transfer with the torso still aimed forward. Check with [Calyx footing](../unreal/design/footing.md) on a slope as well as on level ground.
- **Spear.** [Mega Spear](https://www.fab.com/listings/a6f8de4a-b0a3-4b9b-8afc-bd6f1bf20bfa) is [in the game](#recorded-fighting). It has 219 clips, and the combo and the slam use four. It keeps the performer's turn on the [root bone](../unreal/design/battle-pose.md#the-spear).

Let the server keep movement, hit timing and damage. For the first comparison, play the pose in place and keep any travel from the clip out of the character’s position. Confirm that the attack reads from the front as well as over the shoulder.

## From Tripo Studio to Unreal

For an original design without a suitable base, **Tripo Studio generates the complete model in one job**. One agent takes that result through Blender cleanup, rigging, collision, levels of detail and Unreal integration. Show the whole design in a neutral, well-separated pose. For a hunter, include the boots, hands and all worn layers. For a machine, show its working mechanism, feet and tail. Keep a local copy of the intact result as the scale and material reference.

### Weapons and equipment

Use a light game mesh first. [Tripo Studio’s Smart Mesh settings](https://www.tripo3d.ai/product-doc/studio/model-generation/text-to-3d) let an artist choose a polygon target. Check what the connected Studio tool offers before submitting. Judge the silhouette over the shoulder and on the gear screen. A clean grip, a distinctive shape and two or three good surfaces matter more than tiny engraved detail. Bake fine wear into a texture and reuse Calyx material sheets where possible.

A standalone axe, helmet or shield is one complete design. A coordinated outfit is also one design. Generate it together and split the pieces locally where the straps and seams meet. A different dye or a chipped edge only needs a local change.

- **Weapons.** Start from the closest grip and carry positions in the existing armory. Preserve the other hand’s travel on the shaft, the effect origin and clearance for the quiver. Check a swap, a strike or draw and a sprint with the weapon on the back.
- **Armor.** Fit the piece to the clothed Seeker in the bind pose. Rigid pieces follow their mount. Copy and refine skin weights for flexible panels. Check both builds with the longest hair, a mantle and the bow. Keep the head, chest, gloves, legs and back slots interchangeable.

Use the [playable Seeker](../unreal/design/seeker.md) for scale and the [Scrap-Hound](../unreal/design/hound.md) for finding a pivot inside a generated joint. The [Bellow-Bull](../unreal/design/bull.md) illustrates how to make a broken valve readable from a distance.

Make cuts on a working copy in Blender. Fill hidden surfaces under an outfit. Split rigid plates, tools and equipment at their real joints and straps. Reuse the same base for the next variation. A broken spool, for example, needs a local cut, an exposed socket and a changed animation. It can keep the surrounding machine.

### Looks for gear quality

Loot quality shows on the piece itself. One small table in the game, [CalyxGearLooks.cpp](../unreal/Calyx/Source/Calyx/CalyxGearLooks.cpp), turns an item and its quality into a mesh and a finish. The server tells every player the quality of what a Seeker wears, so friends and late joiners see the same. Looks never change stats, reach or timing.

| Quality | Mesh | Finish | What it should say |
|---|---|---|---|
| Common | `SM_<Name>_Common` | the mesh's own | Plain, worn, no dye |
| Uncommon | `SM_<Name>_Common` | `MI_<Name>_Uncommon` | The same weapon with green dye |
| Rare | `SM_<Name>_Rare` | the mesh's own | The common mesh refinished: blue wraps, copper bands, tassels |
| Epic | `SM_<Name>_Epic` | the mesh's own | Its own silhouette, violet wraps, a little turquoise light |

Green, blue and violet are the colours the gear screen uses for the same qualities.

**To give another weapon its looks**

1. Make the three meshes and import them with this layout. `<Name>` is one word: `HunterBow`, `ShockMaul`, `PulseStaff` or `MenderStaff`.

   ```
   /Game/Hunt/<Name>/Meshes/SM_<Name>_Common, SM_<Name>_Rare, SM_<Name>_Epic
   /Game/Hunt/<Name>/Materials/M_<Name>, MI_<Name>_Common, MI_<Name>_Uncommon, MI_<Name>_Rare, MI_<Name>_Epic
   /Game/Hunt/<Name>/Textures/T_<Name>_<Look>_Color, _Surface, _Normal
   ```

2. In `CalyxGearLooks.cpp`, in the table `Weapons`, replace that weapon's `nullptr` with `TEXT("<Name>")`. That is the only code change.
3. Run the automation tests `Calyx.GearLooks`. They load every mesh and finish in the table and fail on a missing one.
4. Copy the spear's scenes in `CalyxGearLookCheck.cpp` for the new weapon and look at the pictures.

Everything under `/Game/Hunt` ships. Import only what the table uses, and keep raw files outside `Content`.

**Keep these, or the animations and effects will miss**

- One material slot, so a look is one draw and the Uncommon finish can replace the whole surface. Three levels, switching at 7 m and 18 m. No collision.
- The pivot, axes, length and striking point of the present mesh. Use `SM_Spear`, `SM_Bow` or the `SM_Implement_*` mesh as the scale reference.
- **Bow:** the limb tips sit 66 cm above and below the grip, 15.5 cm behind it. The game draws the string between those two points, so leave the string out of the mesh. The bow mesh does not bend.
- **Maul and staffs:** the block, drum and fan move inside the material. A new mesh needs the same UV3 channel and a material that reads the same custom data slots as `M_Implements`, listed in [implements.md](../unreal/design/implements.md). Start from that material instead of the spear's.
- **Both staffs have their looks.** They were built with the implements' own tools and no generation. They use one small palette with a second, green half instead of the painted sheets above. See [pulse-staff-looks.md](pulse-staff-looks.md) and [mender-staff-looks.md](mender-staff-looks.md).
- **The bow and the maul have their looks.** Both were built locally, without a generation. The bow has painted sheets like the spear, the maul a palette like the staffs. See [bow-looks.md](bow-looks.md) and [maul-looks.md](maul-looks.md).
- Budget: stay at or below the present mesh. The spear looks use 4,200 to 9,300 triangles near, 1,600 to 4,900 from 7 m and 700 to 1,700 from 18 m, with three 1K sheets each. A maul or staff now uses 13,000 to 20,000 near.

**Put the cues where the camera looks**

- The player sees their own weapon from behind and above. With a spear in hand, her body hides the shaft from the fist up to the collar: the butt and the very tip show. On the back, the head, collar and upper shaft show. Mark both ends.
- The bow lies open to the camera on the back and while drawing. The maul points the back of its head at the camera in hand, so its colour sits on the end plate.
- A cue needs about 7 cm of shaft in one flat colour to read at play distance. Engraving and inlay only read on the gear screen.
- Common and Rare need different colour, and Epic also a different outline. Check all four side by side in `sheet_held_play.png` and `sheet_back_play.png`.
- Paint a dye mask into the alpha of the Surface sheet, white where nothing changes and dark where the Uncommon finish turns green.
- Keep dyes dark, near a third of full brightness. Saturated ones look like plastic tape in sunlight. Keep lit glass dim enough to stay turquoise. Ours burned out to white at first.

**Armour** uses the same table. A set lives in `/Game/Hunt/<Set>` with `SKM_<Set><Piece>` meshes on Manny's skeleton, one shared `M_<Set>`, and `MI_<Set>_Epic` for the better finish. `Armours` in the same file says which item wears which piece and from which quality. The reasons for the salvor's helm and pauldrons are in [armor-looks.md](armor-looks.md), those for the spear in [spear-looks.md](spear-looks.md).

## What the first model taught us

The first Seeker head was a repair to an existing rig. Its original export had **4,468,926 triangles** and occupied **116.75 MB**. Meshopt brought the file to **29.86 MB** while keeping all 4,468,926 triangles. Check the triangle count as well as the download size before bringing any reference into the game.

- Keep enough geometry around the eyelids, lips, ears and hairline for a clean silhouette. Reduce hidden surfaces more aggressively. Bake fine relief from the dense surface onto the game mesh.
- Align the fitted eye centres with the skeleton. Move the eyes and the surrounding lids separately, then inspect an open eye and a full blink from the front and side.
- Fit clothing in the game's bind pose, on [Manny's skeleton](../unreal/design/seeker.md#rebuild). Drawing a part on the body and removing its visual must leave the same collider.
- Check the back view too. A shape that reads well in a portrait may hide a weapon, clip the knot of hair or obscure the next foothold.

## Record useful measurements

Run this local report on a source and on its game export. It reads GLB metadata and makes no network requests.

```sh
node art/inspect.mjs apps/client/public/models/waystation.glb
```

For the next design, put a short note beside its source. Include the silhouette and job, key dimensions and axes, joint clearance, material choices, topology or baking fixes, sizes before and after, reusable files and how to rebuild. Keep raw generation outputs and job records in the ignored `.artifacts/` directory. Record settings and cost in the notes without credentials or signed URLs.
