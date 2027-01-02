"""Whose turn it is to use Unreal on this PC. Builds, imports, checks and play all ask here first.

    python scripts/run_slots.py                               who runs, who waits, and how much memory is free
    python scripts/run_slots.py alone "why" -- command ...    run any command while nothing else of ours uses Unreal

Game checks share the PC, two at a time, each in its own slot with its own port and Saved folder. Whatever writes the
project (a build, a cook, an import) or measures time runs alone. Whoever finds no room waits. See design/parallel-runs.md.

Every claim is a lock Windows holds on an open file, so it ends with the process, however that ends. The .json files beside
the locks only say who holds them, for the messages. Nothing trusts one whose lock is free, so none ever needs deleting.
"""
import argparse
import contextlib
import ctypes
from ctypes import wintypes
import json
import msvcrt
import os
from pathlib import Path
import socket
import subprocess
import sys
import time
import uuid

import psutil

ROOT = Path(__file__).resolve().parents[1]
CACHE = ROOT / "cache"
LOCKS = CACHE / "locks"
SETTINGS = CACHE / "run-slots.json"  # {"slots": 2}
CEILING = 3
FIRST_PORT, PORT_STEP = 17857, 20  # The packaged game always looks for its server on the first one.
WAIT_MINUTES = 90
TOKEN = "CALYX_TURN"  # Set for the children of a job that runs alone, so a build inside packaging does not wait for its own parent.

# Most MiB one process was seen to commit and to hold in RAM. Measured on 2 January 2027, see design/parallel-runs.md.
DRAWN, PLAIN = (8300, 4000), (2400, 2400)
KEEP_COMMIT, KEEP_RAM = 4096, 3584  # Left for everything else on the PC when a run starts.


def slot_count():
    """How many checks may run at once: the CALYX_SLOTS variable, then cache/run-slots.json, then two."""
    wanted = os.environ.get("CALYX_SLOTS")
    if wanted is None:
        with contextlib.suppress(FileNotFoundError):
            wanted = json.loads(SETTINGS.read_text(encoding="utf-8-sig"))["slots"]
    try:
        return min(max(int(2 if wanted is None else wanted), 1), CEILING)
    except ValueError:
        raise SystemExit(f"The number of slots must be 1 to {CEILING}, not {wanted!r}. See CALYX_SLOTS and {SETTINGS}") from None


def port_of(slot):
    return FIRST_PORT + PORT_STEP * (slot - 1)


class MemoryStatus(ctypes.Structure):
    _fields_ = [("length", ctypes.c_uint32), ("load", ctypes.c_uint32)] + [
        (name, ctypes.c_uint64) for name in (
            "total_phys", "available_phys", "commit_limit", "commit_available",
            "total_address", "available_address", "reserved")]


def memory_mib():
    """Free MiB of commit and of RAM. RAM can look healthy when Windows cannot commit another allocation."""
    status = MemoryStatus()
    status.length = ctypes.sizeof(status)
    if not ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status)):
        raise ctypes.WinError()
    return status.commit_available // 1024**2, status.available_phys // 1024**2


def port_free(port):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        try:
            probe.bind(("127.0.0.1", port))
        except OSError:
            return False
    return True


def unreal_processes():
    """(pid, parent, description) of every Unreal editor process that works on this repository, however it was started."""
    found, here = [], os.path.normcase(str(ROOT))
    for p in psutil.process_iter(["name"]):
        if not (p.info["name"] or "").lower().startswith("unrealeditor"):
            continue
        try:
            line = subprocess.list2cmdline([p.exe(), *p.cmdline()[1:]])
            if here in os.path.normcase(line):
                kind = "the Fab inspection editor" if "fab-inspect" in line.lower() else p.info["name"]
                found.append((p.pid, p.ppid(), f"{kind} (process {p.pid})"))
        except psutil.Error:
            continue
    return found


def used_by(pid):
    """MiB of commit and RAM in the processes a runner started."""
    commit = ram = 0
    if not pid:
        return commit, ram
    with contextlib.suppress(psutil.Error):
        for child in psutil.Process(pid).children(recursive=True):
            with contextlib.suppress(psutil.Error):
                memory = child.memory_info()
                commit, ram = commit + memory.private // 1024**2, ram + memory.rss // 1024**2
    return commit, ram


def remove(path):
    """Delete a small file that another script may be reading just now. Windows refuses for that moment. False: it is still there."""
    for _ in range(40):
        try:
            Path(path).unlink(missing_ok=True)
            return True
        except PermissionError:
            time.sleep(.02)
    return False


class FileLock:
    """One byte of an open file, locked. Windows lets go of it when the process ends."""

    def __init__(self, path):
        self.path, self.file = Path(path), None

    def take(self):
        if self.file:
            return True
        self.path.parent.mkdir(parents=True, exist_ok=True)
        file = self.path.open("a+b")
        try:
            file.seek(0)
            msvcrt.locking(file.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError:
            file.close()
            return False
        self.file = file
        return True

    def drop(self):
        if self.file:
            self.file.close()
            self.file = None

    def taken(self):
        """Somebody holds it, this object included."""
        if self.file:
            return True
        if self.take():
            self.drop()
            return False
        return True


class Job:
    """Ends everything started under it when this process dies, so a killed script leaves no Unreal behind."""

    def __init__(self):
        k = self.kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        k.CreateJobObjectW.restype = wintypes.HANDLE
        k.CreateJobObjectW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR]
        k.SetInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD]
        k.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
        k.CloseHandle.argtypes = [wintypes.HANDLE]
        self.handle = k.CreateJobObjectW(None, None)
        if not self.handle:
            raise ctypes.WinError(ctypes.get_last_error())
        self._limit(0x2000)  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE

    def _limit(self, flags):
        info = (ctypes.c_byte * 144)()  # JOBOBJECT_EXTENDED_LIMIT_INFORMATION on 64-bit Windows, flags at byte 16
        ctypes.c_uint32.from_buffer(info, 16).value = flags
        if not self.kernel.SetInformationJobObject(self.handle, 9, info, len(info)):
            raise ctypes.WinError(ctypes.get_last_error())

    def add(self, child):
        if not self.kernel.AssignProcessToJobObject(self.handle, int(child._handle)) and child.poll() is None:
            raise ctypes.WinError(ctypes.get_last_error())

    def close(self, spare=False):
        """End whatever is left, or spare it: the compiler leaves a symbol server running that other builds may share."""
        if self.handle:
            if spare:
                self._limit(0)
            self.kernel.CloseHandle(self.handle)
            self.handle = None


class Turn:
    """A turn with Unreal, taken with `with`. An ordinary one is a slot. One that runs alone holds the door and every slot.

    The door is how nobody starves: a slot is only handed out by someone who holds the door, and a job that must run alone
    keeps the door from the moment it starts waiting. So no new check starts, and the running ones end.
    """

    def __init__(self, what, *, alone=False, owner=False, need=(0, 0), out=None, wait=None, folder=None, say=None):
        self.what, self.owner, self.alone = what, owner, alone or owner
        self.need, self.out = need, str(out) if out else None
        self.wait = float(os.environ.get("CALYX_TURN_WAIT", WAIT_MINUTES)) if wait is None else wait
        self.folder = Path(folder or LOCKS)
        self.say = say or (lambda text: print(text, flush=True))
        self.door = FileLock(self.folder / "door.lock")
        self.playing = FileLock(self.folder / "owner.lock")
        self.slots = {n: FileLock(self.folder / f"slot-{n}.lock") for n in range(1, CEILING + 1)}
        self.signal = self.folder.parent / "play-request"
        self.slot, self.token, self.borrowed, self.younger, self.since = None, uuid.uuid4().hex, False, False, None

    # What is known about the others

    def _note(self, lock, **more):
        path = lock.path.with_suffix(".json")
        text = json.dumps({"what": self.what, "pid": os.getpid(), "since": time.strftime("%H:%M:%S"), "need": self.need,
                           "out": self.out, "token": self.token, **more})
        scratch = path.with_suffix(f".{os.getpid()}.tmp")
        scratch.write_text(text, encoding="utf-8")
        for _ in range(40):
            try:
                return os.replace(scratch, path)
            except PermissionError:  # somebody is reading it
                time.sleep(.02)
        remove(scratch)  # the note is only for messages, so the run goes on without it

    def _read(self, lock):
        for _ in range(3):
            try:
                return json.loads(lock.path.with_suffix(".json").read_text(encoding="utf-8"))
            except (OSError, ValueError):
                time.sleep(.02)
        return {}

    def _who(self, lock):
        note = self._read(lock)
        if not note or not psutil.pid_exists(note["pid"]):  # a note outlives a holder that was killed
            return "another run"
        return f"{note['what']} (since {note['since']}, process {note['pid']})"

    def _others(self):
        return [self._read(lock) for lock in self.slots.values() if not lock.file and lock.taken()]

    def _strangers(self, others):
        """Unreal at work outside these turns: started by hand, or left open after its launcher was closed."""
        known = {os.getpid(), *(note.get("pid") for note in others)}
        return [text for _, parent, text in unreal_processes() if parent not in known]

    def _short_of_memory(self, others):
        """Count what the others said they need and have not taken yet, or two runs would both start into the same free memory."""
        if not any(self.need):
            return None
        free = list(memory_mib())
        for note in others:
            used = used_by(note.get("pid"))
            for i in (0, 1):
                free[i] -= max(0, note.get("need", (0, 0))[i] - used[i])
        # With no other run beside it, Windows makes room in RAM by itself, as it does for any game. Two would push each other out.
        need = self.need if others else (self.need[0], 0)
        for i, kind, keep in ((0, "commit", KEEP_COMMIT), (1, "RAM", KEEP_RAM)):
            if free[i] < need[i] + keep:
                return f"memory: {free[i]} MiB of {kind} free, this run needs {need[i]} and {keep} must stay free"
        return None

    # Taking a turn. Each try returns why it has to wait, or None.

    def _try_slot(self):
        if self.playing.taken():
            return "the player, who has Calyx open"
        if not self.door.take():
            return self._who(self.door)
        try:
            number, busy = None, []
            for n in range(1, slot_count() + 1):
                if not self.slots[n].take():
                    busy.append(self._who(self.slots[n]))
                elif port_free(port_of(n)):
                    number = n
                    break
                else:
                    self.slots[n].drop()
                    busy.append(f"something on port {port_of(n)}")
            if number is None:
                return "a free slot: " + ", ".join(busy)
            others = self._others()
            if self.out and any(note.get("out") == self.out for note in others):
                raise RuntimeError(f"Another run already writes to {self.out}. Start this one again.")
            reason = next(iter(self._strangers(others)), None) or self._short_of_memory(others)
            if reason is None:
                self.slot, self.younger = number, bool(others)
                self._note(self.slots[number])
            return reason
        finally:
            if self.slot is None:
                self._let_go()
            self.door.drop()

    def _try_alone(self):
        if self.owner:
            os.utime(self.signal) if self.signal.exists() else self.signal.touch()  # scripted runs stop when they see it
        elif self.playing.taken():
            self._let_go()
            return "the player, who has Calyx open"
        if not self.door.file:
            if not self.door.take():
                return self._who(self.door)
            self._note(self.door, state="waiting")
        busy = [lock for lock in self.slots.values() if not lock.take()]
        if busy:
            return ", ".join(self._who(lock) for lock in busy)
        reason = next(iter(self._strangers([])), None)
        if reason is None and (reason := self._short_of_memory([])):
            self._let_go()  # other programs hold the memory, so a smaller run may as well go first
        if reason is None:
            self.slot = 1
            self._note(self.door, state="alone")
        return reason

    def _inherited(self):
        """Started by a job that already runs alone."""
        token = os.environ.get(TOKEN)
        return bool(token) and self.door.taken() and self._read(self.door).get("token") == token

    def take(self):
        if self._inherited():
            self.slot, self.borrowed, self.since = 1, True, time.time()
            return self
        start, told, last = time.monotonic(), 0.0, None
        if self.owner:
            # The window before this one may still be saving.
            while not self.playing.take():
                if time.monotonic() - start > 20:
                    raise RuntimeError("Calyx is already open. Close its windows first.")
                time.sleep(.15)
        try:
            while (reason := self._try_alone() if self.alone else self._try_slot()) is not None:
                now = time.monotonic()
                if now - start > self.wait * 60:
                    raise RuntimeError(f"Gave up after {self.wait:g} minutes of waiting for {reason}")
                # The runs in the way stop within a second when the player asks, so do not worry the player with them.
                kind = reason.partition(":")[0]  # the numbers after it change all the time
                if (kind != last and now - told > 5 or now - told > 60) and not (self.owner and now - start < 3):
                    self.say(f"{time.strftime('%H:%M:%S')} {self.what}: waiting for {reason}")
                    told, last = now, kind
                time.sleep(.15 if self.owner else .4 if self.alone else .7)
        except BaseException:
            self.release()
            raise
        if told:
            self.say(f"{time.strftime('%H:%M:%S')} {self.what}: starting after {(time.monotonic() - start) / 60:.1f} minutes")
        if self.alone:
            os.environ[TOKEN] = self.token
        self.since = time.time()
        return self

    def _let_go(self):
        # A note that stays behind does no harm, see the top. A lock that did would stop everybody.
        if self.slot and not self.alone:
            remove(self.slots[self.slot].path.with_suffix(".json"))
        for lock in self.slots.values():
            lock.drop()
        if self.door.file and self.alone:
            remove(self.door.path.with_suffix(".json"))
        self.door.drop()
        self.slot = None

    def release(self):
        if os.environ.get(TOKEN) == self.token:
            del os.environ[TOKEN]
        self._let_go()
        self.playing.drop()

    def __enter__(self):
        return self.take()

    def __exit__(self, *_):
        self.release()


UNFINISHED = "build-unfinished"


def unfinished_build(folder=LOCKS):
    """A build of the editor was killed part way, so the files it writes may be half of one and half of another."""
    try:
        return (Path(folder) / UNFINISHED).read_text(encoding="utf-8")
    except FileNotFoundError:
        return None


def run_alone(what, command, *, builds_editor=False, folder=LOCKS, wait=None):
    """Run a command with every other Unreal job held off. Killing this process ends the command too."""
    with Turn(what, alone=True, folder=folder, wait=wait):
        mark, job = Path(folder) / UNFINISHED, Job()
        child = subprocess.Popen(command)
        job.add(child)
        if builds_editor:
            mark.write_text(f"{what}, {time.strftime('%d %B %Y %H:%M')}", encoding="utf-8")
        while True:
            try:
                code = child.wait()
                break
            except KeyboardInterrupt:  # the command got it too, and ends by itself
                continue
        job.close(spare=True)
        if builds_editor:  # It ended by itself. After a compile error the files of the last good build are still whole.
            if not remove(mark):
                print(f"Delete {mark} by hand. The build ended, but another program has that file open.", flush=True)
        return code


def status(folder=LOCKS):
    turn = Turn("status", folder=folder)
    commit, ram = memory_mib()
    print(f"{slot_count()} slots. Free: {commit} MiB of commit, {ram} MiB of RAM.")
    if turn.playing.taken():
        print("The player has Calyx open.")
    state = turn._read(turn.door).get("state") if turn.door.taken() else None
    if state:
        print("Waiting to run alone:" if state == "waiting" else "Running alone:", turn._who(turn.door))
    for number, lock in turn.slots.items():
        if state != "alone" and lock.taken():
            who = "kept free for the one that waits" if state == "waiting" and not turn._read(lock) else turn._who(lock)
            print(f"Slot {number}, port {port_of(number)}: {who}")
    for text in turn._strangers([turn._read(turn.door), *turn._others()]):
        print("Outside the slots:", text)
    if state != "alone" and unfinished_build(folder):
        print("Unfinished build:", unfinished_build(folder))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("mode", nargs="?", choices=("status", "alone", "held"), default="status",
                        help="held: exit code 0 inside a job that already runs alone, for the PowerShell scripts")
    parser.add_argument("what", nargs="?", default="a command")
    parser.add_argument("--wait", type=float, help=f"minutes, {WAIT_MINUTES} unless CALYX_TURN_WAIT says otherwise")
    parser.add_argument("--builds-editor", action="store_true", help="the command writes the editor build the checks use")
    argv = list(sys.argv[1:] if argv is None else argv)
    cut = argv.index("--") if "--" in argv else len(argv)
    options, command = parser.parse_args(argv[:cut]), argv[cut + 1:]
    if options.mode == "status":
        status()
        return 0
    if options.mode == "held":
        return 0 if Turn("held")._inherited() else 1
    if not command:
        parser.error("Put the command after --")
    return run_alone(options.what, command, builds_editor=options.builds_editor, wait=options.wait)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except RuntimeError as busy:
        sys.exit(str(busy))
