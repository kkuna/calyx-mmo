"""One picture of the Kinetic Shield at several sizes, on the real Seeker in the real game, to choose from. Nothing is built in.

    python scripts/trial_shield.py        results/casting/spear/shield-sizes.png

For each size: guarding, carried folded on the arm as today, and carried open on the arm. Each from the game's own camera and from closer.
The shield is scaled as it stands, in a film run only (CalyxTrial.h). To change its size for good, see design/armory.md.
"""
import csv
import json
import shutil
import subprocess
import sys

from PIL import Image, ImageDraw, ImageFont

from trial_film import H, W, play

# Thickness, width and height against today's. Each step up grows a little more in height than in width, or the shield turns into a square tray.
SIZES = [("Today", "40 x 43 cm open, 12 x 43 cm folded", (1, 1, 1)),
         ("About 1.35 times", "52 x 61 cm open, 16 x 61 cm folded", (1.15, 1.3, 1.42)),
         ("About 1.7 times", "64 x 79 cm open, 20 x 79 cm folded", (1.3, 1.6, 1.84))]
STATES = [("guard", "Guarding", dict(secondary=[[0.1, 9]])), ("folded", "Standing, folded on the arm", {}), ("open", "Standing, open on the arm", dict(worn=True))]
CLOSE = {"guard": {"from": 318, "away": 250, "high": 30, "look": 5, "fov": 60}, "folded": {"from": 290, "away": 250, "high": 25, "look": -5, "fov": 60},
         "open": {"from": 290, "away": 250, "high": 25, "look": -5, "fov": 60}}
CELL, TOP, SIDE = (560, 480), 92, 300


def main():
    from local_runtime import CACHE, ROOT
    work, scenes = CACHE / "spear-trial/films/shield", []
    for n, (_, _, size) in enumerate(SIZES):
        for key, _, how in STATES:
            for far in (True, False):
                scenes.append(dict(how, name=f"{n}-{key}-{'far' if far else 'near'}", seconds=1.3, shield_size=size, game_camera=far, **CLOSE[key]))
        scenes.append(dict(name=f"{n}-run", seconds=1.6, move=[1, 0], worn=True, shield_size=size, **CLOSE["open"]))  # not in the picture: how it goes with her when she runs
    if "--again" not in sys.argv:
        play(work, dict(scenes=[dict(scenes[0], name="warm", keep=False)] + scenes))
    last = {}
    with open(work / "frames.csv", newline="") as f:
        for row in csv.DictReader(f):
            last[row["scene"]] = int(row["frame"]) - 4  # settled, and before she is put back on her mark
    ffmpeg, order = shutil.which("ffmpeg"), sorted((n, k) for k, n in last.items() if k != "warm")
    subprocess.run([ffmpeg, "-y", "-loglevel", "error", "-i", "raw.mp4", "-vf", "select='" + "+".join(f"eq(n,{n})" for n, _ in order) + "'", "-fps_mode", "passthrough", "still_%02d.png"], cwd=work, check=True)
    still = {k: Image.open(work / f"still_{i + 1:02d}.png") for i, (_, k) in enumerate(order)}
    sheet = Image.new("RGB", (SIDE + CELL[0] * 6, TOP + CELL[1] * len(SIZES)), (24, 24, 26))
    draw, big, small = ImageDraw.Draw(sheet), ImageFont.truetype("segoeui.ttf", 32), ImageFont.truetype("segoeui.ttf", 23)
    for c, (key, title, _) in enumerate(STATES):
        draw.text((SIDE + CELL[0] * 2 * c + 16, 8), title, font=big, fill="white")
        for v, view in enumerate(("game camera", "closer")):
            draw.text((SIDE + CELL[0] * (2 * c + v) + 16, 54), view, font=small, fill=(190, 190, 190))
            for r in range(len(SIZES)):
                shot, h = still[f"{r}-{key}-{('far', 'near')[v]}"], H if v else 560
                w = h * CELL[0] // CELL[1]
                middle = (W // 2, H // 2 + (0 if v else 30))
                box = (middle[0] - w // 2, middle[1] - h // 2, middle[0] + w // 2, middle[1] + h // 2)
                at = (SIDE + CELL[0] * (2 * c + v), TOP + CELL[1] * r)
                sheet.paste(shot.crop(box).resize((CELL[0] - 4, CELL[1] - 4), Image.LANCZOS), at)
                draw.text((at[0] + 12, at[1] + CELL[1] - 42), f"{SIZES[r][0]}: {title.lower()}", font=small, fill="white", stroke_width=2, stroke_fill="black")
    for r, (name, what, _) in enumerate(SIZES):
        y = TOP + CELL[1] * r + 170
        draw.text((16, y), name, font=big, fill="white")
        for i, line in enumerate(what.split(", ")):
            draw.text((16, y + 50 + 30 * i), line, font=small, fill=(190, 190, 190))
    out = ROOT / "results/casting/spear/shield-sizes.png"
    sheet.save(out)
    print("Picture:", out)


if __name__ == "__main__":
    main()
