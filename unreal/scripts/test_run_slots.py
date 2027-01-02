"""Who may run when: slots, jobs that run alone, the player, memory and killed processes. No Unreal is started."""
import contextlib
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from unittest.mock import patch

import run_slots
from run_slots import Turn

HERE = Path(__file__).resolve().parent
PLENTY = (60000, 30000)


class SlotTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix="calyx-slots-")
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name) / "locks"
        self.folder.mkdir()
        self.turns, self.said = [], []
        # A PC with nothing else on it. Its real memory, ports and Unreal processes are none of these tests' business.
        for name, value in (("memory_mib", lambda: PLENTY), ("port_free", lambda port: True), ("unreal_processes", list),
                            ("used_by", lambda pid: (0, 0)), ("SETTINGS", self.folder / "run-slots.json")):
            patcher = patch.object(run_slots, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        env = patch.dict(os.environ)
        env.start()
        self.addCleanup(env.stop)
        for name in ("CALYX_SLOTS", "CALYX_TURN", "CALYX_TURN_WAIT"):
            os.environ.pop(name, None)

    def tearDown(self):
        for turn in self.turns:
            turn.release()

    def turn(self, what="a check", **how):
        turn = Turn(what, folder=self.folder, say=self.said.append, **how)
        self.turns.append(turn)
        return turn

    def running(self, what="a check", **how):
        turn = self.turn(what, **how)
        self.assertIsNone(turn._try_slot())
        return turn

    def test_two_runs_share_the_pc_and_the_third_waits(self):
        one, two, three = self.running("one"), self.running("two"), self.turn("three")
        self.assertEqual([1, 2], [one.slot, two.slot])
        self.assertNotEqual(run_slots.port_of(1), run_slots.port_of(2))
        self.assertEqual((False, True), (one.younger, two.younger))
        reason = three._try_slot()
        self.assertIn("a free slot", reason)
        self.assertIn("one", reason)
        self.assertIn("two", reason)
        one.release()
        self.assertIsNone(three._try_slot())
        self.assertEqual(1, three.slot)

    def test_the_number_of_slots_can_be_set_up_to_three(self):
        self.assertEqual(2, run_slots.slot_count())
        run_slots.SETTINGS.write_text('{"slots": 1}', encoding="utf-8")
        self.assertEqual(1, run_slots.slot_count())
        for text, count in (("3", 3), ("9", 3), ("0", 1)):
            os.environ["CALYX_SLOTS"] = text
            self.assertEqual(count, run_slots.slot_count())
        os.environ["CALYX_SLOTS"] = "many"
        with self.assertRaises(SystemExit):
            run_slots.slot_count()

    def test_the_player_s_port_is_the_first_one(self):
        # The packaged game and the C++ checks fall back to it.
        self.assertEqual(17857, run_slots.port_of(1))

    def test_a_job_that_runs_alone_waits_and_lets_nobody_else_start(self):
        check, build, late = self.running("check"), self.turn("build", alone=True), self.turn("late")
        self.assertIn("check", build._try_alone())
        self.assertIn("build", late._try_slot())  # there is a free slot, but the build asked first
        check.release()
        self.assertIsNone(build._try_alone())
        self.assertIn("build", late._try_slot())
        self.assertIn("build", self.turn("import", alone=True)._try_alone())
        build.release()
        self.assertIsNone(late._try_slot())

    def test_running_alone_covers_slots_that_are_switched_off(self):
        os.environ["CALYX_SLOTS"] = "3"
        third = [self.running(str(n)) for n in range(3)][2]
        for turn in self.turns[:2]:
            turn.release()
        os.environ["CALYX_SLOTS"] = "1"
        build = self.turn("build", alone=True)
        self.assertIsNotNone(build._try_alone())
        third.release()
        self.assertIsNone(build._try_alone())

    def test_the_player_goes_before_a_waiting_build(self):
        check, build, play = self.running("check"), self.turn("build", alone=True), self.turn("play", owner=True)
        self.assertIsNotNone(build._try_alone())
        before = play.signal.stat().st_mtime_ns if play.signal.exists() else 0
        self.assertTrue(play.playing.take())
        self.assertIsNotNone(play._try_alone())
        self.assertGreater(play.signal.stat().st_mtime_ns, before)  # what tells a scripted run to stop
        self.assertIn("player", build._try_alone())
        check.release()
        self.assertIn("player", self.turn("late")._try_slot())
        self.assertIsNone(play._try_alone())
        self.assertIn("player", build._try_alone())
        play.release()
        self.assertIsNone(build._try_alone())

    def test_memory_promised_to_a_run_that_still_starts_is_not_handed_out_again(self):
        need = (12000, 6000)
        with patch.object(run_slots, "memory_mib", lambda: (20000, 30000)):
            first = self.running("first", need=need)
            second = self.turn("second", need=need)
            self.assertIn("memory", second._try_slot())
            self.assertIsNone(second.slot)
            # The first has started everything by now, so what is free is free.
            with patch.object(run_slots, "used_by", lambda pid: need):
                self.assertIsNone(second._try_slot())
                self.assertEqual(2, second.slot)
            first.release(), second.release()
        with patch.object(run_slots, "memory_mib", lambda: (60000, 7000)):
            first = self.running("first, as any game would", need=need)
            self.assertIn("RAM", self.turn("second", need=need)._try_slot())

    def test_a_job_short_of_memory_does_not_hold_up_smaller_runs(self):
        big = self.turn("big", alone=True, need=(50000, 1000))
        with patch.object(run_slots, "memory_mib", lambda: (30000, 30000)):
            self.assertIn("memory", big._try_alone())
            self.running("small", need=(2000, 1000))

    def test_unreal_started_by_hand_holds_everything_up(self):
        mine = self.running("mine")
        with patch.object(run_slots, "unreal_processes", lambda: [(900, os.getpid(), "my child"), (901, 77, "the Fab inspection editor")]):
            self.assertIn("Fab", self.turn()._try_slot())
            mine.release()
            build = self.turn("build", alone=True)
            self.assertIn("Fab", build._try_alone())
            build.release()
        with patch.object(run_slots, "unreal_processes", lambda: [(900, os.getpid(), "a child of another slot")]):
            self.running("beside it")

    def test_a_port_that_is_still_busy_costs_only_its_own_slot(self):
        with patch.object(run_slots, "port_free", lambda port: port != run_slots.FIRST_PORT):
            self.assertEqual(2, self.running().slot)
            self.assertIn("port 17857", self.turn()._try_slot())

    def test_two_runs_never_write_one_report(self):
        self.running(out="results/rules-1")
        with self.assertRaises(RuntimeError):
            self.turn(out="results/rules-1")._try_slot()

    def test_waiting_says_so_once_and_ends(self):
        self.running("one"), self.running("two")
        with patch.object(run_slots.time, "sleep"), self.assertRaisesRegex(RuntimeError, "Gave up"):
            self.turn("three", wait=.002).take()
        self.assertEqual(1, len(self.said))
        self.assertIn("three: waiting for a free slot: one (since", self.said[0])

    def test_a_job_inside_one_that_runs_alone_does_not_wait_for_it(self):
        with self.turn("packaging", alone=True):
            inner = self.turn("cook", alone=True).take()
            self.assertTrue(inner.borrowed)
            inner.release()
            self.assertIn("packaging", self.turn("late")._try_slot())  # the inner one gave nothing away
        self.assertNotIn("CALYX_TURN", os.environ)
        os.environ["CALYX_TURN"] = "left over from an older shell"
        self.assertFalse(self.turn("check").take().borrowed)

    # Real processes from here on.

    def helper(self, code):
        """Another Python that works in the same folder. It says when it is ready."""
        text = (f"import sys, time; sys.path.insert(0, {str(HERE)!r}); import run_slots as r; from pathlib import Path; "
                f"r.unreal_processes = list; r.port_free = lambda port: True; folder = Path({str(self.folder)!r}); " + code)
        child = subprocess.Popen([sys.executable, "-c", text], stdout=subprocess.PIPE, text=True)
        self.addCleanup(child.stdout.close)
        self.addCleanup(child.wait)
        self.addCleanup(child.kill)
        return child

    def soon(self, happens, limit=5):
        """In a virtual environment python.exe is a small starter, and the real one ends a moment after it."""
        deadline = time.monotonic() + limit
        while not happens():
            self.assertLess(time.monotonic(), deadline, "It never happened")
            time.sleep(.02)

    def test_a_killed_run_gives_its_turn_back(self):
        for how, asks in (("", "_try_slot"), (", alone=True", "_try_alone"), (", owner=True", "_try_alone")):
            with self.subTest(how=how):
                other = self.helper(f"t = r.Turn('other', folder=folder{how}).take(); print('ready', flush=True); time.sleep(60)")
                self.assertEqual("ready\n", other.stdout.readline())
                mine = self.turn("mine", alone=True)
                self.assertIsNotNone(mine._try_alone())
                other.kill()
                self.soon(lambda: mine._try_alone() is None)
                mine.release()

    def test_a_killed_build_takes_its_compiler_along_and_is_remembered(self):
        # The builder starts a process that would go on writing. It must be gone before anyone else gets a turn.
        inner = "import os, time; print(os.getpid(), flush=True); time.sleep(60)"
        other = self.helper(f"r.run_alone('build', [sys.executable, '-c', {inner!r}], builds_editor=True, folder=folder)")
        compiler = run_slots.psutil.Process(int(other.stdout.readline()))
        self.soon(lambda: run_slots.unfinished_build(self.folder))
        other.kill()
        compiler.wait(5)
        self.assertIn("build", run_slots.unfinished_build(self.folder))
        # The next build that ends, whatever it says, clears it.
        code = run_slots.run_alone("again", [sys.executable, "-c", "raise SystemExit(6)"], builds_editor=True, folder=self.folder)
        self.assertEqual(6, code)
        self.assertIsNone(run_slots.unfinished_build(self.folder))

    def test_a_note_somebody_is_reading_never_fails_a_job(self):
        for how, lock in (({"alone": True}, "door"), ({}, "slot-1")):
            note = self.folder / f"{lock}.json"
            job = self.turn("the job", **how)
            job.take()
            with note.open():  # Windows lets nobody delete or replace it now
                job.release()
            self.assertTrue(note.exists())
            self.assertFalse(any(part.taken() for part in (job.door, *job.slots.values())))
            # A short look only holds it up, and the next holder writes over a note that stayed.
            reader = note.open()
            closing = threading.Timer(.15, reader.close)
            closing.start()
            job.take()
            self.assertEqual(job.token, json.loads(note.read_text())["token"])
            job.release()
            closing.join()
            self.assertFalse(note.exists())

    def test_a_batch_file_in_a_folder_with_spaces_gets_its_arguments_and_gives_its_code_back(self):
        # How build.ps1 reaches Build.bat under Program Files.
        batch = self.folder / "Program Files" / "Build.bat"
        batch.parent.mkdir()
        batch.write_text('@echo off\n>"%~dp0said.txt" echo %*\nexit /b 7\n', encoding="ascii")
        self.assertEqual(7, run_slots.run_alone("build", [str(batch), "CalyxEditor", "Win64", r"-Project=C:\a\Calyx.uproject"], folder=self.folder))
        self.assertEqual(r"CalyxEditor Win64 -Project=C:\a\Calyx.uproject", batch.with_name("said.txt").read_text().strip())

    def test_status_names_who_runs(self):
        self.running("check_forge.py")
        with contextlib.redirect_stdout(io.StringIO()) as said:
            run_slots.status(self.folder)
        self.assertIn("Slot 1, port 17857: check_forge.py", said.getvalue())
        self.assertEqual("check_forge.py", json.loads((self.folder / "slot-1.json").read_text())["what"])


if __name__ == "__main__":
    unittest.main()
