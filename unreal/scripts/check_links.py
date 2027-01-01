"""Check that every relative link and image in the repository's Markdown files leads somewhere.

Covers the files Git knows or would add, so an ignored file counts as missing: nobody else has it. Headings after a # are
checked too. Web addresses are not opened. Exits with 1 if anything is broken. Needs no engine: python scripts/check_links.py
"""
import posixpath
import re
import subprocess
import sys
from pathlib import Path
from urllib.parse import unquote

ROOT = Path(__file__).resolve().parents[2]
SKIP = ("node_modules/", ".artifacts/", "unreal/cache/", "unreal/results/")
FENCE = re.compile(r"^ {0,3}(```|~~~)")
LINK = re.compile(r"\]\(\s*<?([^)<>\s]+)>?(?:\s+[\"'][^)]*)?\)|(?:src|href)=\"([^\"]+)\"|^ {0,3}\[[^\]]+\]:\s+<?([^\s>]+)")
HEADING = re.compile(r"^ {0,3}#{1,6}\s+(.+?)\s*#*$")


def listed(*args):
    out = subprocess.run(["git", "-C", str(ROOT), "ls-files", "-z", *args], capture_output=True, check=True).stdout
    return {name for name in out.decode("utf-8").split("\0") if name and not any(part in "/" + name for part in ("/" + s for s in SKIP))}


def prose(path):
    """Lines outside code blocks, with their numbers."""
    fence = None
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        mark = FENCE.match(line)
        if mark and fence in (None, mark[1]):
            fence = None if fence else mark[1]
        elif not fence:
            yield number, line


def anchors(path):
    """The heading names GitHub makes: lower case, punctuation dropped, spaces to dashes, repeats numbered."""
    found, seen = set(), {}
    for _, line in prose(path):
        found.update(re.findall(r"<a (?:id|name)=\"([^\"]+)\"", line))
        if title := HEADING.match(line):
            text = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", title[1]).strip().lower()
            slug = re.sub(r"[^\w\- ]", "", text).replace(" ", "-")
            count = seen[slug] = seen.get(slug, -1) + 1
            found.add(f"{slug}-{count}" if count else slug)
    return found


def main():
    tracked = listed()
    files = {name for name in tracked | listed("--others", "--exclude-standard") if (ROOT / name).is_file()}
    folders = {parent.as_posix() for name in files for parent in Path(name).parents}
    headings, broken, pending, checked = {}, [], set(), 0
    pages = sorted(name for name in files if name.lower().endswith(".md"))
    for page in pages:
        for number, line in prose(ROOT / page):
            for match in LINK.finditer(re.sub(r"`[^`]*`", "``", line)):
                target = next(group for group in match.groups() if group)
                if re.match(r"[a-zA-Z][a-zA-Z0-9+.-]*:|//", target):
                    continue
                checked += 1
                where, _, anchor = unquote(target).partition("#")
                start = page if not where else where.lstrip("/") if where.startswith("/") else posixpath.join(posixpath.dirname(page), where)
                name = posixpath.normpath(start)
                if name.startswith(".."):
                    broken.append(f"{page}:{number}: {target} leaves the repository")
                    continue
                if name not in files and name not in folders:
                    broken.append(f"{page}:{number}: {target} not found")
                elif anchor and name.lower().endswith(".md"):
                    if name not in headings:
                        headings[name] = anchors(ROOT / name)
                    if anchor not in headings[name]:
                        broken.append(f"{page}:{number}: {target} has no such heading")
                if page in tracked and name in files - tracked:
                    pending.add(name)
    for line in broken:
        print(line)
    for name in sorted(pending):
        print(f"Note: {name} is linked but not committed yet")
    print(f"{checked} links in {len(pages)} files, {len(broken)} broken")
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())
