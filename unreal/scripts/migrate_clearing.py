"""Migrate the two generated trial actors in our map and enable the five paintable meshes."""
from pathlib import Path
import unreal

content = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()))
map_path = "/Game/Calyx/Clearing"
resave = b"/Script/CalyxTrial" in (content / "Calyx/Clearing.umap").read_bytes()
world = unreal.EditorLoadingAndSavingUtils.load_map(map_path)
if not world:
    raise RuntimeError("Cannot load the Emerald Reach map")
editor = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
for name, z in (("CalyxClearing", 0), ("CalyxPost", 100)):
    cls = unreal.load_class(None, "/Script/Calyx." + name)
    actors = unreal.GameplayStatics.get_all_actors_of_class(world, cls) if cls else []
    if len(actors) != 1:
        raise RuntimeError(f"Expected one generated {name}, got {len(actors)}")
    actor = actors[0]
    # A redirected map can retain the old instance overrides but lose the native
    # root reference. Recreate only those broken generated actors, at bake.py's transforms.
    if not actor.get_editor_property("root_component"):
        replacement = editor.spawn_actor_from_class(cls, unreal.Vector(0, 0, z))
        if not replacement or not replacement.get_editor_property("root_component"):
            raise RuntimeError(f"Could not restore {name}")
        replacement.set_actor_location(unreal.Vector(0, 0, z), False, True)
        if not editor.destroy_actor(actor):
            raise RuntimeError(f"Could not replace {name}")
        resave = True
        unreal.log(f"Recreated {name} with native components")
if resave:
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, map_path):
        raise RuntimeError("Failed to save the upgraded clearing")
    unreal.log("Updated the clearing")

for kind in ("Poppy", "GrassSeed", "GrassA", "OakA", "OakB"):
    path = "/Game/Hunt/Reach/Meshes/SM_Reach" + kind
    mesh = unreal.load_asset(path)
    if not mesh:
        raise RuntimeError("Missing meadow mesh " + path)
    if not mesh.get_editor_property("allow_cpu_access"):
        mesh.set_editor_property("allow_cpu_access", True)
        if not unreal.EditorAssetLibrary.save_asset(path, False):
            raise RuntimeError("Unable to save " + path)
        unreal.log("Enabled vertex colour access for " + path)
