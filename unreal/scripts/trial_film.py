"""Film our Seeker with clips on trial, or with what the game does today, always in the same order, place, light and camera.

    python scripts/trial_film.py reference          today's spear, through the real keys
    python scripts/trial_film.py built              the same with the recorded clips that are in the game, and a fight with a Scrap Hound
    python scripts/trial_film.py a-mega-spear       a candidate of scripts/trial_sets.py. Retarget its clips first with trial_clips.py
    python scripts/trial_film.py all-Mega           every clip of one set of trial_clips.py, one after another from her side, to choose from
    python scripts/trial_film.py <name> --only combo,slam     some of the scenes, to work on them
    python scripts/trial_film.py <name> --sheet 0.1           a contact sheet of every scene as well, one picture each tenth of a second

The film is results/casting/spear/<name>.mp4, 1280 x 720 at 60 pictures a second. frames.csv beside the raw film in cache/spear-trial/films/<name>
has the hands, the feet and the point of the spear in every picture. Takes one or two minutes. Needs ffmpeg and the editor build of the game.
Uses a private game on this PC, no profile and no network. Combat numbers are not touched: a candidate never reaches the combat code.
"""
import argparse
import csv
import json
from pathlib import Path
import shutil
import subprocess

from trial_clips import SETS
from trial_sets import BUILT, CAMERA, CANDIDATES, ORDER, REFERENCE

OURS = dict(reference=("As it is today", REFERENCE), built=("Built into the game", BUILT))  # through the real keys

W, H = 1280, 720


def scenes_of(name, only):
    """The scenes of one film. A candidate names its clips, and this looks up how its weapon lay in the hand."""
    from local_runtime import CACHE
    if name.startswith("all-"):
        known = json.loads((CACHE / f"spear-trial/{name[4:]}.json").read_text(encoding="utf-8"))
        return [dict(name=c, caption=c, seconds=min(k["length"], 3.4), parts=[dict(clip=f"/SpearTrial/{name[4:]}/{c}", grip=k["grip"], plate=k.get("plate", []), travel=True, half=0.01)], **CAMERA["close"])
                for c, k in known.items() if not only or any(o in c for o in only)]
    kit, out, facts = OURS[name][1] if name in OURS else CANDIDATES[name]["scenes"], [], {}
    for key, caption in ORDER:
        if key not in kit or (only and key not in only):
            continue
        note = kit[key].get("note")
        scene = dict(kit[key], name=key, caption=caption + (f" ({note})" if note else ""), **CAMERA[key if key in CAMERA else "wide"])
        for part in scene.get("parts", ()):
            set_, clip = part["clip"].split("/")
            known = facts.setdefault(set_, json.loads((CACHE / f"spear-trial/{set_}.json").read_text(encoding="utf-8")) if set_ not in facts else None) or facts[set_]
            part.update(clip=f"/SpearTrial/{set_}/{clip}", grip=known[clip]["grip"], plate=known[clip].get("plate", []))
        out.append(scene)
    if name in OURS:  # the first use of an effect waits for it to load
        out = [dict(s, keep=False) for s in sorted(out, key=lambda s: ("dome", "taunt").index(s["name"]) if s["name"] in ("dome", "taunt") else 9)
               if s["name"] in ("combo", "slam", "guard", "lunge", "taunt", "dome")] + out  # the dome first, or it still stands when the film begins
    else:
        out = [dict(out[0], keep=False)] + out
    return out


def play(work, plan, kits=0):
    """Run the game through the scenes of a plan, and leave raw.mp4 and frames.csv in the work folder."""
    from local_runtime import LocalRuntime
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    plan.update(ffmpeg=Path(shutil.which("ffmpeg")).as_posix(), video=(work / "raw.mp4").as_posix())
    (work / "plan.json").write_text(json.dumps(plan), encoding="utf-8")
    with LocalRuntime(work, drawn=1, plain=0) as rt:
        game = rt.start("film", ["/Game/Calyx/Clearing", "-game", "-RenderOffscreen", "-windowed", "-ForceRes", f"-ResX={W}", f"-ResY={H}", "-notracethreading",
                                 "-UseFixedTimeStep", "-FPS=60", "-CalyxTrialFilm=" + (work / "plan.json").as_posix(),
                                 f"-ExecCmds=t.IdleWhenNotForeground 0,calyx.Kits {kits}"], render=True)
        rt.until(lambda: game.poll() is not None, 600, f"Check {work / 'film.log'}")
    lines = (work / "film.log").read_text(encoding="utf-8", errors="replace").splitlines()
    print("\n".join(s[s.index("TRIAL"):] for s in lines if "TRIAL " in s))
    if not any("TRIAL PASS" in s for s in lines):
        raise SystemExit(f"The film did not finish. See {work / 'film.log'}")


def film(name, only, sheet, again):
    from local_runtime import CACHE, ROOT
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        raise SystemExit("ffmpeg is not installed.")
    work, results = CACHE / "spear-trial/films" / (name + ("-part" if only else "")), ROOT / "results/casting/spear"
    if again:
        return finish(name, work, results, ffmpeg, json.loads((work / "plan.json").read_text(encoding="utf-8")), only, sheet)
    results.mkdir(parents=True, exist_ok=True)
    plan = dict(scenes=scenes_of(name, only))
    if name not in OURS:
        plan["mount"] = (CACHE / "spear-trial/Retarget/Plugins/SpearTrial/Content").as_posix()
    play(work, plan, kits=int(name == "built"))
    finish(name, work, results, ffmpeg, plan, only, sheet)


def finish(name, work, results, ffmpeg, plan, only, sheet):
    """Captions and sheets, from the raw film."""
    spans, last = {}, None
    with open(work / "frames.csv", newline="") as f:
        for row in csv.DictReader(f):
            if row["scene"] != last:  # a scene that was also played to warm up comes again, and that time counts
                spans[row["scene"]] = [int(row["frame"])] * 2
            last = row["scene"]
            spans[last][1] = int(row["frame"]) + 1
    title = OURS[name][0] if name in OURS else CANDIDATES[name]["title"] if name in CANDIDATES else name
    font = "fontfile='C\\:/Windows/Fonts/segoeui.ttf':fontcolor=white:shadowcolor=black@0.7:shadowx=2:shadowy=2"
    (work / "title.txt").write_text(title, encoding="utf-8")
    # The last picture of a scene is taken when she is already back on her mark.
    draws = ["select='not(" + "+".join(f"eq(n,{b - 1})" for _, b in spans.values()) + ")'", "setpts=N/60/TB", f"drawtext={font}:fontsize=26:x=28:y=24:textfile='title.txt'"]
    for scene in plan["scenes"]:
        if scene.get("keep") is False:
            continue
        a, b = spans[scene["name"]] = [v - list(spans).index(scene["name"]) - k for k, v in enumerate(spans[scene["name"]])]
        (work / f"{scene['name']}.txt").write_text(scene["caption"], encoding="utf-8")
        draws.append(f"drawtext={font}:fontsize=34:x=28:y=h-66:textfile='{scene['name']}.txt':enable='gte(n,{a})*lt(n,{b})'")
    (work / "captions.txt").write_text(",\n".join(draws), encoding="utf-8")
    final = (work if only or name.startswith("all-") else results) / f"{name}.mp4"
    subprocess.run([ffmpeg, "-y", "-loglevel", "error", "-i", "raw.mp4", "-/filter:v", "captions.txt", "-c:v", "libx264", "-preset", "medium", "-crf", "17",
                    "-pix_fmt", "yuv420p", "-movflags", "+faststart", str(final)], cwd=work, check=True)
    print("Film:", final)
    if sheet:
        jobs = []
        for key, (a, b) in spans.items():
            step = max(round(sheet * 60), 1)
            count = (b - a + step - 1) // step
            jobs.append(subprocess.Popen([ffmpeg, "-y", "-loglevel", "error", "-threads", "2", "-i", str(final), "-vf",
                            f"select='gte(n,{a})*lt(n,{b})*not(mod(n-{a},{step}))',crop=620:620:330:60,scale=300:300,tile=6x{(count + 5) // 6}", "-frames:v", "1", f"sheet_{key}.jpg"], cwd=work))
            if len(jobs) % 4 == 0:
                jobs[-4].wait()
        if any(job.wait() for job in jobs):
            raise SystemExit("A sheet was not made")
        print("Sheets:", work)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("name", choices=[*OURS, *CANDIDATES, *(f"all-{s}" for s in SETS)])
    parser.add_argument("--only", default="")
    parser.add_argument("--sheet", type=float, default=0)
    parser.add_argument("--again", action="store_true", help="only the captions and sheets, from the last run")
    chosen = parser.parse_args()
    film(chosen.name, [s for s in chosen.only.split(",") if s], chosen.sheet, chosen.again)
