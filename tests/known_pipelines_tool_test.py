"""The tool that writes the lists of known pipelines (tools/known_pipelines.py; runtime/gpu/vulkan/known_pipelines.h).

On logs made up here: a list holds every pipeline the logs built, once, in the order the logs came to them; a list
written before is added to and keeps its notes, its devices and its marks; the devices the runs were on are in the
heading; a pipeline no run built while the sun cast no shadows is marked as drawn only with them; a log of a device
that keys its pipelines by more than a list holds (render passes: the depth control and the mode) is refused, since a
list of it would name pipelines that are not the ones its draws ask for, and so is a log of a start that rebuilt a
previous run's recorded pipelines, which names every level that install drew. A list carries the stamp of the pipeline
key it was written for (runtime/gpu/vulkan/pipeline_key.h) and a run's log says the stamp of its renderer's: a run of
another key is refused, and so is a list of one (or of none, as before the stamps) as a source to add to, since
pipelines of another key are not the ones a draw asks for. Nothing of a title is read: the logs' lines are two
program names and numbers of state."""
import importlib.util
import io
import os
import sys
import tempfile
import unittest
import unittest.mock
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("known_pipelines", ROOT / "tools/known_pipelines.py")
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)

DEVICE = "Arm Mali (Mali-G57, vendor 13B5 device 90910010), driver Mali-G57 v1.r41p0 (41.0.0), Vulkan 1.3.225"
ADRENO = "Qualcomm Adreno (Turnip Adreno (TM) 650, vendor 5143 device 06050002), driver Turnip Mesa 27.0.0-devel, Vulkan 1.3.367"
SHADOWLESS = ("    0.348 [i] shadows: the sun casts none (sm_enable 0): no window of play has shown the room for them yet, or the"
              " last one with them came late; MW2_SHADOWS=1 keeps them\n")
SHADOWED = "   86.887 [i] shadows: the sun casts them again (sm_enable 1)\n"


def built(vertex, pixel, colour=37, depth=129, topology=3, samples=1, blend="00010001", mask="F",
          depth_control="00000000", mode="00000000"):
    return (f"    1.579 [i] renderer: building pipeline {vertex}/{pixel} (c={colour}, d={depth}, topo={topology}, "
            f"s={samples}, blend={blend}, mask={mask}, depth={depth_control}, mode={mode}, pass=0x0)...\n")


A = ("6F396A6C4CEA6FEF", "3C84454EDE2D3281")
B = ("6FF925AF38A19A76", "D0C7E9595FC160B9")
C = ("593ACC2A2026FA0C", "6586C965749E76FC")


class KnownPipelinesTool(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)

    def path(self, name):
        return os.path.join(self.folder.name, name)

    def log(self, name, lines, device=DEVICE, stamp=True):
        """A log of a run: the renderer's key stamp (True: this tree's; a string: another's; None: no line, as a
        build before the stamps), the device and what the test says the run did."""
        with open(self.path(name), "w", encoding="utf-8") as file:
            file.write("    0.100 [i] something else\n")
            if stamp:
                file.write(f"    0.120 [i] renderer: pipeline key stamp 0x{tool.key_stamp() if stamp is True else stamp}\n")
            if device:
                file.write(f"    1.275 [i] device: {device}; fallbacks: BC textures decoded in software\n")
            file.writelines(lines)
        return self.path(name)

    def run_tool(self, *arguments):
        with unittest.mock.patch("sys.stdout", new=io.StringIO()):
            tool.main(list(arguments))

    def test_a_list_is_every_pipeline_once_in_the_logs_order(self):
        first = self.log("first.log", [built(*A), built(*B), built(*A)])
        second = self.log("second.log", [built(*B), built(*C, blend="010B0706"), built(*C, blend="010B0706", mask="0")])
        out = self.path("known.inc")
        self.run_tool(out, first, second)
        keys, device = tool.read_list(out)
        self.assertEqual(device, DEVICE)
        self.assertEqual(keys, [
            (A[0], A[1], 37, 129, 3, "00010001", 0xF, 1),
            (B[0], B[1], 37, 129, 3, "00010001", 0xF, 1),
            (C[0], C[1], 37, 129, 3, "010B0706", 0xF, 1),
            (C[0], C[1], 37, 129, 3, "010B0706", 0x0, 1),
        ])
        text = Path(out).read_text(encoding="utf-8")
        self.assertIn("from the logs of 2 run(s): 4 pipelines (2, 2 of them new; 3, 2 of them new)", text)
        # What the C++ includes: one aggregate a line, nothing else but comments.
        for line in text.splitlines():
            self.assertTrue(line.startswith("// ") or line.startswith("#undef KNOWN_LIST_STAMP") or
                            line.startswith("#define KNOWN_LIST_STAMP 0x") or tool.LISTED.fullmatch(line), line)

    def test_a_list_written_before_is_added_to_and_keeps_its_notes(self):
        out = self.path("known.inc")
        self.run_tool(out, "--note", "the first runs", self.log("first.log", [built(*A)]))
        self.run_tool(out, "--note", "a later run", out, self.log("later.log", [built(*A), built(*B)]))
        keys, _ = tool.read_list(out)
        self.assertEqual([key[:2] for key in keys], [A, B])
        self.assertEqual(tool.notes_of(out), ["the first runs", "a later run"])
        self.assertIn("from 1 list(s) written before and the logs of 1 run(s): 2 pipelines", Path(out).read_text("utf-8"))
        # The same note twice is one note.
        self.run_tool(out, "--note", "a later run", out)
        self.assertEqual(tool.notes_of(out), ["the first runs", "a later run"])

    def test_only_one_target_of_the_colour_mask_is_kept(self):
        out = self.path("known.inc")
        self.run_tool(out, self.log("wide.log", [built(*A, mask="FF")]))
        self.assertEqual(tool.read_list(out)[0][0][6], 0xF)

    def test_a_device_of_render_passes_is_refused(self):
        for field in ("depth_control", "mode"):
            log = self.log(field + ".log", [built(*A, **{field: "00000070"})])
            with self.assertRaises(SystemExit) as refused:
                self.run_tool(self.path("known.inc"), log)
            self.assertIn("not a device of dynamic rendering", str(refused.exception))

    def test_a_log_that_built_nothing_gives_an_empty_list_and_says_so(self):
        out = self.path("known.inc")
        self.run_tool(out, self.log("nothing.log", []))
        self.assertEqual(tool.read_list(out)[0], [])
        self.assertIn(": 0 pipelines", Path(out).read_text("utf-8"))

    def test_a_pipeline_drawn_only_with_the_shadows_on_is_marked(self):
        # The Flip's run: A before the shadows came on, B and C after; the Thor's: C with them off.
        flip = self.log("flip.log", [SHADOWLESS, built(*A), SHADOWED, built(*B), built(*C)], device=ADRENO)
        thor = self.log("thor.log", [SHADOWLESS, built(*C)])
        out = self.path("known.inc")
        self.run_tool(out, flip, thor)
        self.assertEqual([key[:2] for key in tool.read_list(out)[0]], [A, B, C])
        self.assertEqual({key[:2] for key in tool.shadows_of(out)}, {B})
        text = Path(out).read_text(encoding="utf-8")
        self.assertIn("// Drawn only with the sun's shadows on (vk::known::kShadowsOnly): 1 of them.", text)
        self.assertIn("0xF, 1, vk::known::kShadowsOnly },", text)
        for line in text.splitlines():
            self.assertTrue(line.startswith("// ") or line.startswith("#undef KNOWN_LIST_STAMP") or
                            line.startswith("#define KNOWN_LIST_STAMP 0x") or tool.LISTED.fullmatch(line), line)
        # Read back and added to, the mark stays where no run drew the pipeline without the shadows, and goes where
        # a later one does.
        self.run_tool(out, out)
        self.assertEqual({key[:2] for key in tool.shadows_of(out)}, {B})
        self.run_tool(out, out, self.log("later.log", [SHADOWLESS, built(*B)]))
        self.assertEqual(tool.shadows_of(out), set())

    def test_a_log_that_says_nothing_of_the_shadows_marks_nothing(self):
        # Black Ops III's: its shadows are the title's, and no line says when they go or come.
        out = self.path("known.inc")
        self.run_tool(out, self.log("bo3.log", [built(*A), built(*B)]))
        self.assertEqual(tool.shadows_of(out), set())
        self.assertNotIn("kShadowsOnly", Path(out).read_text(encoding="utf-8"))

    def test_a_run_begun_with_the_shadows_chosen_on_marks_what_it_built_alone(self):
        chosen = "    0.022 [i] app: graphics: FPS limit 60, sun shadows on (chosen), field of view 85\n"
        out = self.path("known.inc")
        self.run_tool(out, self.log("on.log", [chosen, built(*A), built(*B)]), self.log("off.log", [SHADOWLESS, built(*A)]))
        self.assertEqual({key[:2] for key in tool.shadows_of(out)}, {B})

    def test_a_start_from_recorded_pipelines_is_refused(self):
        log = self.log("warm.log", ["    0.415 [i] renderer: prewarming 287 recorded pipelines\n", built(*A)])
        with self.assertRaises(SystemExit) as refused:
            self.run_tool(self.path("known.inc"), log)
        self.assertIn("fresh install", str(refused.exception))

    def test_a_list_carries_the_stamp_of_the_key_it_is_of(self):
        out = self.path("known.inc")
        self.run_tool(out, self.log("first.log", [built(*A)]))
        self.assertEqual(tool.stamp_of(out), tool.key_stamp())
        text = Path(out).read_text(encoding="utf-8")
        self.assertEqual(text.count("#define KNOWN_LIST_STAMP 0x" + tool.key_stamp() + "\n"), 1)
        self.assertEqual(text.count("#undef KNOWN_LIST_STAMP\n"), 1)
        # Where the C++ has it: after the heading's comments, before the first pipeline.
        lines = text.splitlines()
        first = min(i for i, line in enumerate(lines) if tool.LISTED.fullmatch(line))
        self.assertLess(max(i for i, line in enumerate(lines) if line.startswith("// ")), first)
        self.assertLess(lines.index("#undef KNOWN_LIST_STAMP"), first)
        # A list added to is of the same stamp still.
        self.run_tool(out, out, self.log("later.log", [built(*B)]))
        self.assertEqual(tool.stamp_of(out), tool.key_stamp())

    def test_the_stamp_the_tool_writes_is_the_one_the_header_has(self):
        header = (ROOT / "runtime/gpu/vulkan/pipeline_key.h").read_text(encoding="utf-8")
        self.assertIn("constexpr uint32_t kKeyStamp = 0x" + tool.key_stamp() + ";", header)

    def test_a_run_of_another_key_is_refused(self):
        for stamp, said in (("DEADBEEF", "of pipeline key stamp 0xDEADBEEF"), (None, "with no pipeline key stamp")):
            log = self.log("other.log", [built(*A)], stamp=stamp)
            with self.assertRaises(SystemExit) as refused:
                self.run_tool(self.path("known.inc"), log)
            self.assertIn("a run of a renderer " + said, str(refused.exception))
            self.assertIn("0x" + tool.key_stamp(), str(refused.exception))
            self.assertFalse(os.path.exists(self.path("known.inc")))

    def test_a_run_of_another_key_among_runs_of_the_key_refuses_the_whole(self):
        mine = self.log("mine.log", [built(*A)])
        other = self.log("other.log", [built(*B)], stamp="DEADBEEF")
        with self.assertRaises(SystemExit):
            self.run_tool(self.path("known.inc"), mine, other)
        self.assertFalse(os.path.exists(self.path("known.inc")))

    def test_a_list_of_another_key_is_not_added_to(self):
        out = self.path("known.inc")
        self.run_tool(out, self.log("first.log", [built(*A)]))
        written = Path(out).read_text(encoding="utf-8")
        stale = self.path("stale.inc")
        Path(stale).write_text(written.replace("0x" + tool.key_stamp(), "0xDEADBEEF"), encoding="utf-8")
        unstamped = self.path("old.inc")
        Path(unstamped).write_text("\n".join(line for line in written.splitlines() if "KNOWN_LIST_STAMP" not in line) + "\n",
                                   encoding="utf-8")
        self.assertEqual(tool.stamp_of(stale), "DEADBEEF")
        self.assertIsNone(tool.stamp_of(unstamped))
        for path, said in ((stale, "a list of pipeline key stamp 0xDEADBEEF"), (unstamped, "a list with no pipeline key stamp")):
            with self.assertRaises(SystemExit) as refused:
                self.run_tool(self.path("again.inc"), path, self.log("later.log", [built(*B)]))
            self.assertIn(said, str(refused.exception))
            self.assertFalse(os.path.exists(self.path("again.inc")))

    def test_every_device_is_kept(self):
        out = self.path("known.inc")
        self.run_tool(out, self.log("k56.log", [built(*A)]), self.log("flip.log", [built(*B)], device=ADRENO))
        self.run_tool(out, out, self.log("again.log", [built(*C)]))
        self.assertEqual(tool.devices_of(out), [DEVICE, ADRENO])
        self.assertEqual(tool.read_list(out)[1], DEVICE)

    def test_the_lists_the_app_carries_are_this_tools(self):
        # Each list in the tree reads back whole: as many pipelines as its heading says, as many marked as it says, the
        # K56's device first (its runs are a list's first), a note.
        lists = sorted((ROOT / "runtime/gpu/vulkan").glob("known_*.inc"))
        self.assertEqual([path.name for path in lists],
                         ["known_aw.inc", "known_bo1.inc", "known_bo1mp.inc", "known_bo3zm.inc", "known_cod4.inc",
                          "known_cod4mp.inc", "known_ghosts.inc", "known_mw3.inc", "known_mw3mp.inc"])
        for path in lists:
            keys, device = tool.read_list(str(path))
            text = path.read_text(encoding="utf-8")
            said = int(text.split(" pipelines (")[0].rsplit(" ", 1)[1])
            self.assertEqual(len(keys), said, path.name)
            self.assertEqual(len(keys), len(set(keys)), path.name)
            marked = tool.shadows_of(str(path))
            self.assertTrue(marked <= set(keys), path.name)
            if marked:
                self.assertIn(": %d of them.\n" % len(marked), text, path.name)
            self.assertEqual(text.count("kShadowsOnly },"), len(marked), path.name)
            self.assertTrue(device and device.startswith("Arm Mali"), path.name)
            self.assertTrue(tool.notes_of(str(path)), path.name)
            # Of the key the renderer has: the app's build and tests/known_pipelines_test.cpp say so as well.
            self.assertEqual(tool.stamp_of(str(path)), tool.key_stamp(), path.name)


if __name__ == "__main__":
    unittest.main()
