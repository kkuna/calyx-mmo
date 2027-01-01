"""Read-only editor check for the active game map, actors and required packages."""
from pathlib import Path

import unreal

manifest = Path(__file__).with_name("required_assets.txt")
for path in manifest.read_text(encoding="utf-8").splitlines():
    # Commandlets do not necessarily scan mounted engine content into the asset registry.
    # Load the same object path the game uses, including the package's primary export.
    if unreal.load_object(None, f"{path}.{path.rsplit('/', 1)[-1]}") is None:
        raise RuntimeError(f"Cannot load {path}. Check Git LFS and the template restore step.")
    unreal.log("Loaded " + path)

world = unreal.EditorLoadingAndSavingUtils.load_map("/Game/Calyx/Clearing")
if not world:
    raise RuntimeError("Could not load the Emerald Reach map")
for name in ("CalyxClearing", "CalyxPost"):
    cls = unreal.load_class(None, "/Script/Calyx." + name)
    if not cls or len(unreal.GameplayStatics.get_all_actors_of_class(world, cls)) != 1:
        raise RuntimeError(f"Expected one {name} in Clearing")
    actor = unreal.GameplayStatics.get_all_actors_of_class(world, cls)[0]
    root = actor.get_editor_property("root_component")
    components = actor.get_components_by_class(unreal.SceneComponent)
    unreal.log(f"Map actor {name} has root {root} and {len(components)} scene components")
    if not root:
        raise RuntimeError(f"Missing root for {name}")
    if name == "CalyxClearing":
        traversal = unreal.load_class(None, "/Script/Calyx.ReachTraversalComponent")
        if not traversal or len(actor.get_components_by_class(traversal)) != 1:
            raise RuntimeError("The clearing must have exactly one native traversal component")
        if any(c.get_name() in ("Ground", "Edge0") for c in components):
            raise RuntimeError("The clearing still contains the old arena floor or walls")
for name in ("CalyxGameMode", "CalyxPlayerState", "CalyxGuestSession", "CalyxTrainingDummy", "CalyxCombatComponent",
             "ScrapHound", "ReachMachine", "ReachMachineRig", "BellowBull", "BullRig", "BullVisualComponent",
             "HuntTelegraph"):
    if not unreal.load_class(None, "/Script/Calyx." + name):
        raise RuntimeError(f"Native game class {name} did not load")
unreal.log("Calyx map and gameplay packages verified")
