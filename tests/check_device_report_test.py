"""The device report checker (tools/check_device_report.py) holds a device to the floors the runtime holds it to
(runtime/gpu/vulkan/pipeline.cpp, CreateDevice): what a stage may reach of an update-after-bind layout is set 1's
images, set 2's two views of the arena and its two uniform blocks, and the pixel stage's colour target. The floors are
read out of the runtime's source, so one that changes there and not in the tool fails here. On a report made up here;
nothing is downloaded."""
import importlib.util
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("check_device_report", ROOT / "tools/check_device_report.py")
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)

PIPELINE = (ROOT / "runtime/gpu/vulkan/pipeline.cpp").read_text(encoding="utf-8")
BINDINGS = (ROOT / "runtime/gpu/vulkan/bindings.h").read_text(encoding="utf-8")


def constant(source, name):
    return int(re.search(r"constexpr uint32_t " + name + r" = (\d+);", source).group(1))


def report(limits):
    return tool.Report({"profiles": {"made up": {"label": "made up", "api-version": "1.3.0"}},
                        "capabilities": {"device": {"properties": {"VkPhysicalDeviceVulkan12Properties": limits}}}})


def line_of(walked, name):
    found = [(status, detail) for status, _, detail in walked.lines if detail.startswith(name + " ")]
    assert len(found) == 1, found
    return found[0]


class StageResourcesTest(unittest.TestCase):
    def test_the_tools_numbers_are_the_runtimes(self):
        self.assertEqual(tool.IMAGE_COUNT, constant(BINDINGS, "kImageCount"))
        self.assertEqual(tool.SAMPLER_COUNT, constant(BINDINGS, "kSamplerCount"))
        self.assertEqual(tool.ARENA_VIEWS, constant(PIPELINE, "kArenaViews"))
        self.assertEqual(tool.UNIFORM_BLOCKS, constant(PIPELINE, "kUniformBlocks"))
        self.assertIn("const uint32_t kStageResources = g.imageCount + kArenaViews + kUniformBlocks + 1;", PIPELINE)
        self.assertIn("limits.maxPerStageUpdateAfterBindResources < kStageResources", PIPELINE)
        self.assertEqual(tool.STAGE_RESOURCES, tool.IMAGE_COUNT + tool.ARENA_VIEWS + tool.UNIFORM_BLOCKS + 1)

    def test_a_stage_with_room_for_all_of_it_passes(self):
        walked = tool.walk(report({"maxPerStageUpdateAfterBindResources": tool.STAGE_RESOURCES}))
        status, detail = line_of(walked, "maxPerStageUpdateAfterBindResources")
        self.assertEqual(status, "PASS", detail)
        self.assertFalse([line for line in walked.lines
                          if line[0] == "FAIL" and line[1] == "room for every texture in one set"])

    def test_a_stage_one_short_is_refused_as_the_runtime_refuses_it(self):
        # 65,540: more than the 65,539 the runtime asked for before a stage had the two uniform blocks, and one
        # short of what it asks for now.
        walked = tool.walk(report({"maxPerStageUpdateAfterBindResources": tool.STAGE_RESOURCES - 1}))
        status, detail = line_of(walked, "maxPerStageUpdateAfterBindResources")
        self.assertEqual(status, "FAIL", detail)
        self.assertEqual(walked.refused, "room for every texture in one set: maxPerStageUpdateAfterBindResources"
                                         f" {tool.STAGE_RESOURCES - 1} < {tool.STAGE_RESOURCES}")


if __name__ == "__main__":
    unittest.main()
