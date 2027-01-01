"""Turns the GLB's own WebP maps into the PNGs Unreal imports. Pixels are untouched.

& "C:/Program Files/Blender Foundation/Blender 5.3/blender.exe" -b --factory-startup --python-exit-code 1 --python scripts/workshop_textures.py

Needed again only if art/waystation is rebuilt and export_workshop.ts writes new files to assets/workshop/src.
"""
import os, bpy
ART = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'assets', 'workshop')
NAMES = {'cloth-color': 'T_WorkshopCloth_D', 'cloth-normal': 'T_WorkshopCloth_N', 'hard-color': 'T_WorkshopFrame_D', 'hard-normal': 'T_WorkshopFrame_N', 'hard-orm': 'T_WorkshopFrame_ORM'}
os.makedirs(os.path.join(ART, 'tex'), exist_ok=True)
for source, name in NAMES.items():
    image = bpy.data.images.load(os.path.join(ART, 'src', source + '.webp')); image.colorspace_settings.name = 'Non-Color'
    size = tuple(image.size); image.pixels[0]  # reads the file before its path changes
    image.filepath_raw = os.path.join(ART, 'tex', name + '.png'); image.file_format = 'PNG'; image.save()
    assert all(n & (n - 1) == 0 for n in size), (name, size, 'mips need powers of two')
    print('%-22s %d x %d, %d channels' % (name, *size, image.channels))
