"""The last step of scripts/motion_import.py, in the game's own editor: list the clips in one asset and measure them."""
import unreal

PATH, NAME = "/Game/Hunt/LocalMotion", "DA_SeekerMotion"
READY = "/Game/Characters/Mannequins/Anims/Rifle/MF_Rifle_Idle_ADS"  # from the engine's template: the stance behind a raised weapon

library = unreal.EditorAssetLibrary
unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([PATH], True)
if library.does_asset_exist(f"{PATH}/{NAME}"):
    asset = unreal.load_asset(f"{PATH}/{NAME}")
else:
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", unreal.CalyxMotionSet)
    asset = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, PATH, unreal.CalyxMotionSet, factory)
clips = [unreal.load_asset(p) for p in [*sorted(library.list_assets(PATH + "/Clips", True, False)), READY]]
asset.set_editor_property("clips", [c for c in clips if isinstance(c, unreal.AnimSequence)])
report = asset.measure()
if "no clip" in report or not library.save_loaded_asset(asset, False):
    raise RuntimeError("The index was not built: " + report)
unreal.log("MOTION INDEX OK " + report)
