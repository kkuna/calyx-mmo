"""What one run of Unreal is given: its port, its folder, and the right to write the project. No Unreal is started."""
from pathlib import Path
import tempfile
import unittest
from unittest.mock import MagicMock, patch

import local_runtime
import run_slots
from local_runtime import LocalRuntime, writes_project


class LocalRuntimeTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix="calyx-runtime-")
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        for name in ("local", "trace-build"):
            (self.root / "cache" / name).mkdir(parents=True)
            (self.root / "cache" / name / "UnrealEditor-TraceLog.dll").write_bytes(b"ours")
        (self.root / "engine").mkdir()
        (self.root / "engine/UnrealEditor-TraceLog.dll").write_bytes(b"theirs")
        settings = self.root / "Calyx/Saved/Config/WindowsEditor"
        settings.mkdir(parents=True)
        (settings / "GameUserSettings.ini").write_text("the local game's own")
        self.launched = MagicMock()
        for target, name, value in (
                (local_runtime, "ROOT", self.root), (local_runtime, "CACHE", self.root / "cache"), (local_runtime, "BASE", self.root / "engine"),
                (local_runtime, "SHADOW", self.root / "cache/local"), (local_runtime.subprocess, "Popen", self.launched),
                (local_runtime, "Job", MagicMock()), (local_runtime, "unfinished_build", lambda: None), (local_runtime, "memory_mib", lambda: (60000, 30000)),
                (run_slots, "LOCKS", self.root / "cache/locks"), (run_slots, "memory_mib", lambda: (60000, 30000)),
                (run_slots, "unreal_processes", list), (run_slots, "port_free", lambda port: True)):
            patcher = patch.object(target, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        env = patch.dict(local_runtime.os.environ, CALYX_SLOTS="2", CALYX_QUIET="")
        env.start()
        self.addCleanup(env.stop)
        local_runtime.os.environ.pop("CALYX_TURN", None)

    def begin(self, name, **how):
        rt = LocalRuntime(self.root / name, **how)
        rt.__enter__()
        self.addCleanup(rt.turn.release)
        return rt

    def line(self):
        return self.launched.call_args.args[0]

    def test_two_runs_share_no_port_and_no_folder(self):
        lines = []
        for name in ("results/one", "results/two"):
            rt = self.begin(name)
            rt.start("server", ["/Game/Calyx/Clearing", "-server", f"-port={rt.port}"])
            lines.append(self.line())
            self.assertIn(f"-CalyxPort={rt.port}", self.line())
            self.assertIn(f"-UserDir={self.root / 'cache/slots' / str(rt.turn.slot)}", self.line())
            self.assertTrue(rt.stop_file.is_relative_to(rt.saved))
            self.assertEqual("the local game's own", (rt.saved / "Config/WindowsEditor/GameUserSettings.ini").read_text())
        for start in ("-port=", "-UserDir=", "-CalyxPort=", "-abslog="):
            self.assertEqual(2, len({a for line in lines for a in line if a.startswith(start)}), start)

    def test_a_fixed_port_is_refused_in_the_other_slot(self):
        self.begin("results/one")
        two = self.begin("results/two")
        for args in (["-server", "-port=17857"], ["127.0.0.1:17857", "-game"]):
            with self.assertRaisesRegex(ValueError, "rt.port"):
                two.start("x", args)
        self.launched.assert_not_called()

    def test_only_a_job_that_runs_alone_may_write_the_project(self):
        looks, bakes = ["-run=pythonscript", r"-script=C:\a b\scripts\verify_content.py"], ["-server", "-CalyxNavBake"]
        self.assertFalse(writes_project(looks))
        for args in (bakes, ["-run=Cook"], ["-run=pythonscript", r"-script=C:\a\camp_import.py"]):
            self.assertTrue(writes_project(args))
        check = self.begin("results/one")
        check.start("look", looks)
        with self.assertRaisesRegex(ValueError, "writes=True"):
            check.start("bake", bakes)
        check.turn.release()
        job = self.begin("imports/camp", writes=True)
        job.start("bake", bakes)
        self.assertFalse([a for a in self.line() if a.startswith("-UserDir")])  # what it makes belongs to the project
        self.assertFalse(job.scripted)

    def test_the_player_keeps_the_usual_port_and_settings(self):
        play = self.begin("cache/play/now")
        self.assertTrue(play.interactive and play.turn.alone)
        play.start("server", ["-server", f"-port={play.port}"])
        self.assertEqual(17857, play.port)
        self.assertFalse([a for a in self.line() if a.startswith("-UserDir")])
        self.assertIsNone(play.job)  # closing the console leaves the game open

    def test_a_quiet_run_keeps_its_own_folder_and_gives_way_to_the_player(self):
        run = self.begin("results/perf", quiet=True)
        self.assertTrue(run.turn.alone and run.scripted)
        self.assertNotEqual(self.root / "Calyx/Saved", run.saved)
        run.play_signal.touch()
        run.started, run.next_check = 0, 0
        with self.assertRaises(InterruptedError):
            run.check()

    def test_of_two_runs_short_of_memory_the_younger_stops(self):
        one, two = self.begin("results/one"), self.begin("results/two")
        with patch.object(local_runtime, "memory_mib", lambda: (2000, 30000)):
            one.check_memory()
            with self.assertRaisesRegex(RuntimeError, "preserve system memory"):
                two.check_memory()

    def test_a_check_that_gave_way_starts_again_alone(self):
        self.begin("results/one")
        self.launched.return_value.wait.return_value = 3
        with patch.object(local_runtime.sys, "argv", [__file__]), patch.object(local_runtime.sys, "orig_argv", ["python", "check_x.py", "--shots"]):
            with self.assertRaises(SystemExit) as end, LocalRuntime(self.root / "results/two") as two:
                with patch.object(local_runtime, "memory_mib", lambda: (60000, 3000)):
                    two.check_memory()
        self.assertEqual(3, end.exception.code)  # the second go decides
        self.assertEqual(["check_x.py", "--shots"], self.line()[1:])
        self.assertEqual("1", self.launched.call_args.kwargs["env"]["CALYX_QUIET"])
        self.assertIsNone(two.turn.slot)  # its slot was free again before that

    def test_a_check_on_its_own_does_not_start_again(self):
        with self.assertRaisesRegex(RuntimeError, "preserve system memory"), LocalRuntime(self.root / "results/one") as one:
            with patch.object(local_runtime, "memory_mib", lambda: (60000, 2000)):
                one.check_memory()
        self.launched.assert_not_called()


if __name__ == "__main__":
    unittest.main()
