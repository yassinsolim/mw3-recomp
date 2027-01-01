"""tools/visualqa's checks on pictures drawn here: no frame of a game is needed or kept."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import cv2
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/visualqa"))

import detectors  # noqa: E402
import device  # noqa: E402
import frames  # noqa: E402
import gamelog  # noqa: E402
import scenarios  # noqa: E402
import screen  # noqa: E402
import visualqa  # noqa: E402

WIDTH, HEIGHT = 960, 540


def scene(seed=1):
    """A textured picture: blurred noise over a slope of brightness, as a wall and a floor are."""
    noise = np.random.default_rng(seed).integers(70, 190, (HEIGHT // 12, WIDTH // 12, 3)).astype(np.uint8)
    return cv2.GaussianBlur(cv2.resize(noise, (WIDTH, HEIGHT), interpolation=cv2.INTER_CUBIC), (0, 0), 8)


def run_of(pictures, rate=60.0):
    return frames.measure(frames.Frame(index, index / rate, picture) for index, picture in enumerate(pictures))


def checks(pictures, rate=60.0, **context):
    found = detectors.from_pictures(run_of(pictures, rate), detectors.Context(**context), detectors.Thresholds())
    return {finding.check: finding.severity for finding in found}


def drifting(count, base=None):
    """Frames of one scene sliding sideways two pixels a frame: a view that moves and has no fault."""
    base = scene() if base is None else base
    return [np.roll(base, 2 * index, axis=1) for index in range(count)]


class PictureChecks(unittest.TestCase):
    def test_clean_run_passes(self):
        self.assertEqual(checks(drifting(40)), {})

    def test_whole_frame_flash(self):
        pictures = drifting(40)
        pictures[20] = cv2.add(pictures[20], 13)
        self.assertEqual(checks(pictures).get("flicker"), detectors.FAIL)
        # In a menu too: the fault it was measured on was seen in a lobby.
        self.assertEqual(checks(pictures, assume_play=False).get("flicker"), detectors.FAIL)

    def test_flash_nobody_sees_is_not_flicker(self):
        pictures = drifting(40)
        pictures[20] = cv2.add(pictures[20], 1)
        self.assertEqual(checks(pictures), {})

    def test_a_step_that_stays_is_not_flicker(self):
        pictures = drifting(40)
        for index in range(20, 40):
            pictures[index] = cv2.add(pictures[index], 13)
        self.assertNotIn("flicker", checks(pictures))

    def test_flash_at_thirty_frames_a_second(self):
        # Each of the game's frames recorded twice: the flash is two frames of the recording long.
        game = drifting(20)
        game[10] = cv2.add(game[10], 13)
        pictures = [picture for picture in game for _ in range(2)]
        self.assertEqual(checks(pictures).get("flicker"), detectors.FAIL)

    def wedge(self, picture):
        lit = picture.copy()
        cv2.fillPoly(lit, [np.array([[100, 500], [900, 150], [900, 420]])], (235, 240, 250))
        return lit

    def bar(self, picture, left=300, wide=14):
        lit = picture.copy()
        lit[60:420, left:left + wide] = (235, 240, 250)
        return lit

    def test_rain_bar_is_said_where_it_rains_and_failed_elsewhere(self):
        # A drop close to the camera, the view standing: a bright bar 1.5% of the picture wide, two thirds of it high.
        still = [scene()] * 60
        still[20] = self.bar(still[20])
        self.assertEqual(checks(still).get("local-flicker"), detectors.FAIL)
        self.assertEqual(checks(still, rain=True).get("local-flicker"), detectors.NOTE)
        # A broad patch is not a drop, nor a squat one, nor one that went dark for a frame.
        broad = [scene()] * 60
        broad[20] = self.bar(broad[20], wide=90)
        self.assertEqual(checks(broad, rain=True).get("local-flicker"), detectors.FAIL)
        squat = [scene()] * 60
        squat[20] = squat[20].copy()
        squat[20][150:300, 300:340] = (235, 240, 250)
        self.assertEqual(checks(squat, rain=True).get("local-flicker"), detectors.FAIL)
        dark = [scene()] * 60
        dark[20] = dark[20].copy()
        dark[20][60:420, 300:314] = 0
        self.assertEqual(checks(dark, rain=True).get("local-flicker"), detectors.FAIL)

    def test_a_frame_of_another_view_is_said_where_the_map_has_them(self):
        # The whole view shifted for one frame, further than a jolt of a hit moves it (The Giant, on the PC build too).
        blocks = np.random.default_rng(3).integers(0, 255, (54, 96, 3)).astype(np.uint8)
        base = cv2.resize(blocks, (WIDTH, HEIGHT), interpolation=cv2.INTER_NEAREST)
        still = [base] * 60
        still[20] = np.roll(base, 230, axis=1)
        self.assertEqual(checks(still).get("local-flicker"), detectors.FAIL)
        self.assertEqual(checks(still, view_jumps=True).get("local-flicker"), detectors.NOTE)

    def test_patch_lit_for_one_frame(self):
        pictures = drifting(60)
        pictures[20] = self.wedge(pictures[20])
        # One frame of it in a run is the fault: the faults found were single frames.
        self.assertEqual(checks(pictures).get("local-flicker"), detectors.FAIL)
        # A menu's own animation may flash; the patches are judged in play alone.
        self.assertNotIn("local-flicker", checks(pictures, assume_play=False))

    def test_in_a_fight_flashes_are_remarked_not_failed(self):
        pictures = drifting(60)
        pictures[20] = self.wedge(pictures[20])
        pictures[40] = self.wedge(pictures[40])
        self.assertEqual(checks(pictures, combat_from=0.0).get("local-flicker"), detectors.NOTE)
        # A patch that lights a third of the frame moves its mean, and is still not the whole frame's flicker.
        self.assertNotIn("flicker", checks(pictures))

    def solid(self, first, last, colour, at=(600, 200), grow=0, step=2, count=60):
        """A sliding view with a block of one colour in frames `first` to `last`, that goes with the view (`step`
        pixels a frame) and gets wider by `grow` pixels a frame."""
        pictures = drifting(count)
        for index in range(first, last + 1):
            left = at[0] + step * index
            pictures[index] = pictures[index].copy()
            pictures[index][at[1]:at[1] + 120, left:left + 110 + grow * (index - first)] = colour
        return pictures

    def test_a_block_solid_black_or_white_for_some_frames(self):
        # World at War on the Flip 2 as the sun's shadows come on: a wall's block black for 3 frames, the sunlit ground
        # white for 6 different ones. Too long for the one-frame check, which passed both runs.
        for frames_long, colour in ((3, (4, 2, 3)), (6, (250, 255, 252)), (12, (0, 0, 0))):
            pictures = self.solid(20, 19 + frames_long, colour)
            self.assertEqual(checks(pictures), {"solid-patch": detectors.FAIL})
            self.assertEqual(checks(pictures, assume_play=False), {})
        # The game at 30 frames a second, each of its frames recorded twice.
        pictures = [picture for picture in self.solid(10, 13, (0, 0, 0), count=30) for _ in range(2)]
        self.assertEqual(checks(pictures), {"solid-patch": detectors.FAIL})
        # Another one near it that comes and goes first is not the end of it: the faulty one is still counted.
        pictures = self.solid(20, 25, (0, 0, 0), at=(400, 200))
        for index in (21, 22):
            pictures[index] = pictures[index].copy()
            pictures[index][200:320, 590 + 2 * index:700 + 2 * index] = 0
        self.assertEqual(checks(pictures), {"solid-patch": detectors.FAIL})
        # A little of it covered, and more of its colour near by: it has not moved there.
        pictures = self.solid(20, 25, (0, 0, 0), at=(400, 200))
        for index in (22, 23):
            pictures[index] = pictures[index].copy()
            pictures[index][200:220, 400 + 2 * index:430 + 2 * index] = 128
            pictures[index][140:400, 525 + 2 * index:775 + 2 * index] = 0
        # So much black at once is also a warning of the check for missing parts: that one is not asked about here.
        self.assertEqual(checks(pictures).get("solid-patch"), detectors.FAIL)

    def test_what_a_solid_patch_is_not(self):
        # One frame of it is the one-frame check's, and is said once.
        self.assertEqual(checks(self.solid(20, 20, (0, 0, 0))), {"local-flicker": detectors.FAIL})
        # Two frames are a muzzle's flash as often as a fault.
        self.assertNotIn("solid-patch", checks(self.solid(20, 21, (255, 255, 255))))
        # What stays is a door that opened, or a lamp.
        self.assertNotIn("solid-patch", checks(self.solid(20, 59, (0, 0, 0))))
        self.assertNotIn("solid-patch", checks(self.solid(20, 55, (0, 0, 0))))
        # A block of the scene's own brightness range is dark, not black.
        self.assertNotIn("solid-patch", checks(self.solid(20, 24, (30, 30, 30))))
        # One that narrows (a figure that turns, a gap that closes) changes its shape before it goes.
        self.assertNotIn("solid-patch", checks(self.solid(20, 26, (0, 0, 0), grow=-14)))
        # Another scene behind it when it goes: a cut, or something that crossed the view.
        pictures = self.solid(20, 24, (0, 0, 0))
        pictures[25:] = drifting(35, scene(9))
        self.assertNotIn("solid-patch", checks(pictures))

    def test_a_solid_patch_in_a_fight_is_judged_where_the_suns_shadows_switch(self):
        # In a fight an explosion's middle is white for as long; at the switch it is the fault that was recorded.
        pictures = self.solid(20, 24, (0, 0, 0))
        self.assertEqual(checks(pictures, combat_from=0.0), {"solid-patch": detectors.NOTE})
        line = "   {:.3f} [i] adaptive: the sun's shadows {}: the frames have room for them\n"
        for at, word, severity in ((0.3, "on", detectors.FAIL), (0.3, "off", detectors.FAIL),
                                   (0.6, "on", detectors.NOTE)):
            log = gamelog.parse(line.format(at, word))
            self.assertEqual(log.sun_switches, [at])
            self.assertEqual(checks(pictures, combat_from=0.0, log=log), {"solid-patch": severity})

    def found(self, pictures, check="flicker", rate=60.0, **context):
        found = detectors.from_pictures(run_of(pictures, rate), detectors.Context(**context), detectors.Thresholds())
        return sorted(finding.severity for finding in found if finding.check == check)

    def train(self, states, rate=60.0, lead=40, tail=40, share=1.0, soft=False, rows=9):
        """A view sliding sideways whose brightness alternates: `states` are the lengths in frames of the dark and
        the lit state in turn, the first dark (the view is dark for `lead` frames before and `tail` after); `share`
        of the picture's width, from the left, and `rows` of its nine rows of regions, from the top, are what is lit;
        `soft`: the first lit frame is lit by half (an extra step)."""
        pictures = drifting(lead + sum(states) + tail)
        at, lit = lead, False
        high = rows * HEIGHT // 9
        for length in states:
            if lit:
                for index in range(at, at + length):
                    pictures[index][:high, :int(WIDTH * share)] = cv2.add(pictures[index][:high, :int(WIDTH * share)],
                                                                           30 if soft and index == at == lead + states[0] else 40)
            at, lit = at + length, not lit
        return pictures

    def bursts(self, lit, dark):
        """A train of `lit` bursts, each of the given number of frames, with `dark` frames before each (the first
        dark state is the dark the view was in already)."""
        return self.train([length for pair in zip(dark, lit) for length in pair])

    def notes(self, pictures, check="flicker"):
        found = detectors.from_pictures(run_of(pictures), detectors.Context(), detectors.Thresholds())
        return [finding.text for finding in found if finding.check == check and finding.severity == detectors.NOTE]

    def test_light_alternating_over_the_whole_scene_is_said_not_judged(self):
        # Black Ops' train, as it was measured: lit and dark states of two to six frames, one dark frame among them.
        black_ops = self.train([3, 4, 3, 2, 2, 3, 3, 3, 1, 2, 3, 3, 2, 2])
        self.assertEqual(self.found(black_ops), [detectors.NOTE])
        # A lit state of one frame in the middle of a train does not decide it either (one such state is excused).
        self.assertEqual(self.found(self.train([3, 4, 3, 2, 3, 1, 3, 3, 3, 2, 3, 3])), [detectors.NOTE])
        # The note is for the train: one note, in a view with no patch to say.
        self.assertEqual(self.found(black_ops, "local-flicker"), [])
        # What is said is said whatever the ratio of lit to dark time, at any period of four frames or more.
        self.assertEqual(self.found(self.train([2, 2] * 4)), [detectors.NOTE])
        self.assertEqual(self.found(self.train([8, 2] * 4)), [detectors.NOTE])
        self.assertEqual(self.found(self.train([2, 8] * 4)), [detectors.NOTE])

    def test_states_of_one_frame_or_a_period_under_four_are_a_fault_whatever_the_ratio(self):
        # Lit for one frame in five (fixed period, unequal time lit and dark): the frame slots', not a light.
        self.assertEqual(set(self.found(self.train([4, 1] * 6))), {detectors.FAIL})
        self.assertEqual(set(self.found(self.train([1, 4] * 6))), {detectors.FAIL})
        # Dark for one frame in five, the lit state long.
        self.assertEqual(set(self.found(self.train([1, 4] * 6 + [1]))), {detectors.FAIL})
        # A period of three frames or less: every second frame, one in three.
        self.assertEqual(set(self.found(self.train([1, 1] * 8))), {detectors.FAIL})
        self.assertEqual(set(self.found(self.train([2, 1] * 6))), {detectors.FAIL})
        self.assertEqual(set(self.found(self.train([1, 2] * 6))), {detectors.FAIL})
        # The one-frame states are most of the train: more than one inside it, and its median is one frame.
        self.assertIn(detectors.FAIL, self.found(self.train([4, 1, 4, 1, 4, 2, 4, 1, 4, 2, 4, 1])))

    def test_a_train_is_said_only_of_enough_steps_close_together_and_short_enough(self):
        # Three bursts (six steps), the middle one of one frame: said. Two bursts (four steps): the one frame fails.
        self.assertEqual(self.found(self.train([3, 2, 3, 1, 3, 2])), [detectors.NOTE])
        self.assertEqual(self.found(self.train([3, 2, 3, 1])), [detectors.FAIL])
        # Four steps, or five (one burst rising in two), are not a train: no note, though every state is long enough;
        # seven are.
        self.assertEqual(self.found(self.train([3, 2, 3, 2])), [])
        self.assertEqual(self.found(self.train([3, 2, 3, 2], soft=True)), [])
        self.assertEqual(self.found(self.train([3, 2, 3, 2, 3, 2])), [detectors.NOTE])
        self.assertEqual(self.found(self.train([3, 2, 3, 2, 3, 2], soft=True)), [detectors.NOTE])
        # The bursts a fifth of a second apart are one train; a third of a second apart they are separate ones.
        self.assertEqual(self.found(self.train([12, 2, 12, 1, 12, 2])), [detectors.NOTE])
        self.assertEqual(self.found(self.train([20, 2, 20, 1, 20, 2])), [detectors.FAIL])
        # Seven bursts in half a second are said; fifteen, the same pattern over 1.2 s, are not one scene's.
        self.assertEqual(self.found(self.train([3, 2] * 3 + [3, 1] + [3, 2] * 3)), [detectors.NOTE])
        self.assertEqual(self.found(self.train([3, 2] * 7 + [3, 1] + [3, 2] * 7)), [detectors.FAIL])
        # The seconds are real ones: the same states at 30 frames a second last twice as long, 0.8 s in all.
        self.assertEqual(self.found(self.train([3, 2] * 2 + [3, 1] + [3, 2] * 2, rate=30.0), rate=30.0), [detectors.NOTE])
        self.assertEqual(self.found(self.train([3, 2] * 3 + [3, 1] + [3, 2] * 3, rate=30.0), rate=30.0), [detectors.FAIL])

    def test_a_train_is_over_most_of_the_scene_not_a_part_of_it(self):
        # Three bursts, the middle of one frame, lit over 60% of the width (dark parts of a room stay dark): said.
        # Over 40% it is a patch's, and the one frame is not said: neither a train nor a whole-frame step.
        self.assertEqual(self.found(self.train([3, 2, 3, 1, 3, 2], share=0.6)), [detectors.NOTE])
        self.assertEqual(self.found(self.train([3, 2, 3, 1, 3, 2], share=0.4)), [])

    def test_a_whole_scene_step_that_is_not_in_a_train_is_still_a_fault(self):
        for count in (1, 2):
            pictures = drifting(200)
            for index in range(100, 100 + 7 * count, 7):
                pictures[index] = cv2.add(pictures[index], 40)
            self.assertEqual(set(self.found(pictures)), {detectors.FAIL})

    def test_one_state_of_one_frame_inside_a_train_is_excused_two_are_a_fault(self):
        # Seven bursts of three frames with three dark: one burst of one frame among them is a note, which says so.
        one = self.bursts([3, 3, 3, 1, 3, 3, 3], [3] * 7)
        self.assertEqual(self.found(one), [detectors.NOTE])
        self.assertIn("one state of one frame inside", self.notes(one)[0])
        self.assertIn("shortest state inside 1 frame", self.notes(one)[0])
        # A dark state of one frame is excused as well.
        self.assertEqual(self.found(self.bursts([3] * 7, [3, 3, 3, 1, 3, 3, 3])), [detectors.NOTE])
        # The same train with a second one-frame state, lit or dark, near or far from the first: no train, the
        # one-frame rule decides.
        for lit, dark in (([3, 3, 1, 1, 3, 3, 3], [3] * 7), ([3, 1, 3, 3, 3, 1, 3], [3] * 7),
                          ([3, 3, 3, 1, 3, 3, 3], [3, 3, 3, 3, 1, 3, 3]), ([3] * 7, [3, 3, 1, 3, 1, 3, 3])):
            self.assertEqual(set(self.found(self.bursts(lit, dark))), {detectors.FAIL})
            self.assertEqual(self.notes(self.bursts(lit, dark)), [])
        # A train without one says the shortest state, not the one-frame sentence.
        plain = self.notes(self.bursts([3] * 7, [3, 3, 3, 2, 3, 3, 3]))[0]
        self.assertIn("shortest state inside 2 frames", plain)
        self.assertNotIn("one state of one frame", plain)
        # The train's first and last bursts are states like the others: a burst of one frame at each end and one
        # inside are three states of one frame.
        self.assertEqual(set(self.found(self.bursts([1, 3, 3, 1, 3, 3, 1], [3] * 7))), {detectors.FAIL})
        self.assertEqual(set(self.found(self.bursts([1, 3, 3, 3, 3, 3, 1], [3] * 7))), {detectors.FAIL})

    def test_a_state_cut_by_the_end_of_a_train_is_not_counted(self):
        # The dark frame before the first burst is a little lighter than the ones before it: a step, the train's
        # first, that leaves the picture dark. The dark state it begins is one frame long in the train and as long
        # as the dark before it in the recording; it is not the second state of one frame.
        pictures = self.bursts([3, 3, 3, 1, 3, 3, 3], [3] * 7)
        pictures[42] = cv2.add(pictures[42], 12)
        self.assertEqual(self.found(pictures), [detectors.NOTE])
        self.assertIn("one state of one frame inside", self.notes(pictures)[0])
        # The same at the train's other end: the dark frame after the last burst is a little lighter.
        pictures = self.bursts([3, 3, 3, 1, 3, 3, 3], [3] * 7)
        pictures[40 + 40] = cv2.add(pictures[40 + 40], 12)
        self.assertEqual(self.found(pictures), [detectors.NOTE])

    def test_a_frame_that_steps_away_and_back_inside_a_train_is_counted_like_a_state_of_one_frame(self):
        # Seven bursts of three frames with five dark; in the middle of a dark state one frame is lighter by 15 (a
        # flash of the whole scene that does not reach the lit side, so no state of its own). One is excused, and
        # the note says so; two or more are not a train's, and each fails as it does alone.
        def flashes(count, lit=(3,) * 7):
            pictures = self.bursts(list(lit), [5] * 7)
            for index in (50, 58, 66, 74, 82)[:count]:
                pictures[index] = cv2.add(pictures[index], 15)
            return pictures
        self.assertEqual(self.found(flashes(1)), [detectors.NOTE])
        self.assertIn("one frame that steps away and back inside", self.notes(flashes(1))[0])
        self.assertEqual(self.found(flashes(2)), [detectors.FAIL] * 2)
        self.assertEqual(self.found(flashes(5)), [detectors.FAIL] * 5)
        self.assertEqual(self.notes(flashes(5)), [])
        # One such frame and one state of one frame are two.
        self.assertEqual(self.found(flashes(1, (3, 3, 3, 1, 3, 3, 3))), [detectors.FAIL] * 2)

        # The same for a lit frame darker by 15 than the lit frames beside it (it stays lit).
        def dips(count):
            pictures = self.bursts([5] * 7, [3] * 7)
            for index in (45, 53, 61, 69, 77)[:count]:
                pictures[index] = cv2.subtract(pictures[index], (15, 15, 15, 0))
            return pictures
        self.assertEqual(self.found(dips(1)), [detectors.NOTE])
        self.assertEqual(self.found(dips(2)), [detectors.FAIL] * 2)
        self.assertEqual(self.found(dips(5)), [detectors.FAIL] * 5)

    def test_a_lit_frame_brighter_than_both_its_neighbours_is_the_bursts_own_peak(self):
        # Bursts of five frames whose middle frame is brighter by 15: the peak of a burst, one in each burst, and
        # the note counts them.
        pictures = self.bursts([5] * 7, [3] * 7)
        for index in (45, 53, 61, 69, 77):
            pictures[index] = cv2.add(pictures[index], 15)
        self.assertEqual(self.found(pictures), [detectors.NOTE])
        self.assertIn("5 lit frames brighter than both their neighbours, not counted", self.notes(pictures)[0])
        self.assertNotIn("steps away and back", self.notes(pictures)[0])

    def test_a_one_frame_flash_at_a_cut_end_of_a_train_is_counted(self):
        # The view is half lit (+24), one frame flashes (+40), then the view is at +17 and a train begins from
        # there: the flash is at the train's first step and on the side of the split the view was on, so its
        # state is cut. It is one frame that steps away and back all the same.
        def led(lit):
            pictures = self.bursts(lit, [3] * 6)
            for index in range(39):
                pictures[index] = cv2.add(pictures[index], 24)
            pictures[39] = cv2.add(pictures[39], 40)
            for index in range(40, 43):
                pictures[index] = cv2.add(pictures[index], 17)
            return pictures
        self.assertEqual(self.found(led([3] * 6)), [detectors.NOTE])
        self.assertIn("one frame that steps away and back inside", self.notes(led([3] * 6))[0])
        # With one burst of one frame inside the train as well they are two.
        self.assertEqual(self.found(led([3, 3, 1, 3, 3, 3])), [detectors.FAIL] * 2)
        self.assertEqual(self.notes(led([3, 3, 1, 3, 3, 3])), [])

    def test_a_small_patch_inside_a_train_is_judged_like_any_other(self):
        # A wedge (a fifth of the frame) lit for one frame in a dark state of a train, in a calm scene: the train
        # does not cover it.
        pictures = self.bursts([3] * 7, [5] * 7)
        pictures[50] = self.wedge(pictures[50])
        self.assertEqual(self.found(pictures, "local-flicker"), [detectors.FAIL])
        # The train's own state of one frame, the whole scene's step seen as a patch, is not a patch to judge.
        self.assertEqual(self.found(self.bursts([3, 3, 3, 1, 3, 3, 3], [5] * 7), "local-flicker"), [])
        self.assertEqual(self.found(self.bursts([3, 3, 3, 1, 3, 3, 3], [5] * 7)), [detectors.NOTE])

    def test_a_flash_in_a_state_cut_by_the_end_of_a_train_is_not_the_bursts_peak(self):
        # The view is lit as the bursts are (+40) before the train, so the train's first state is a lit one that
        # began before it: cut, and no burst. One-frame flashes (+15) in it are not a burst's own peak.
        def lead(lit, flashes):
            pictures = self.bursts(lit, [3] * len(lit))
            for index in range(40):
                pictures[index] = cv2.add(pictures[index], 40)
            for index in flashes:
                pictures[index] = cv2.add(pictures[index], 15)
            return pictures
        # Three flashes three frames apart in the 0.2 s before a plain train: three faults and no note for them.
        near = lead([3] * 6, (29, 32, 35))
        self.assertEqual(self.found(near).count(detectors.FAIL), 3)
        self.assertEqual(self.notes(near), [])
        # The same three flashes half a second before the train are counted as they always were.
        self.assertEqual(self.found(lead([3] * 6, (9, 12, 15))).count(detectors.FAIL), 3)
        # One flash in the cut state is one frame that steps away and back (excused, said); with a burst of one
        # frame inside the train as well they are two, at the end of the lit state or far from it.
        self.assertEqual(self.found(lead([3] * 6, (37,))), [detectors.NOTE])
        self.assertEqual(self.found(lead([3, 3, 1, 3, 3, 3], (37,))), [detectors.FAIL] * 2)
        self.assertEqual(self.found(lead([3, 3, 1, 3, 3, 3], (28,))), [detectors.FAIL] * 2)

        # The view stays lit after the train: one flash three frames after its last step.
        def tail(lit, flashes):
            pictures = self.bursts(lit, [3] * len(lit))
            end = 40 + sum(lit) + 3 * len(lit)
            for index in range(end, len(pictures)):
                pictures[index] = cv2.add(pictures[index], 40)
            for index in flashes:
                pictures[end + index] = cv2.add(pictures[end + index], 15)
            return pictures
        self.assertEqual(self.found(tail([3, 3, 1, 3, 3, 3], (3,))), [detectors.FAIL] * 2)
        self.assertEqual(self.found(tail([3, 3, 1, 3, 3, 3], ())), [detectors.NOTE])

    def test_at_most_one_peak_in_a_lit_burst_is_the_bursts_own(self):
        # Two flashes (+15) three frames apart in each of six bursts of six frames: twelve one-frame flashes.
        pictures = self.bursts([6] * 6, [3] * 6)
        for burst in range(6):
            for index in (1, 4):
                pictures[40 + 3 + 9 * burst + index] = cv2.add(pictures[40 + 3 + 9 * burst + index], 15)
        self.assertEqual(self.found(pictures), [detectors.FAIL] * 12)
        self.assertEqual(self.notes(pictures), [])
        # One flash in each of the six bursts is still the burst's own peak.
        pictures = self.bursts([6] * 6, [3] * 6)
        for burst in range(6):
            pictures[40 + 3 + 9 * burst + 1] = cv2.add(pictures[40 + 3 + 9 * burst + 1], 15)
        self.assertEqual(self.found(pictures), [detectors.NOTE])
        self.assertIn("6 lit frames brighter than both their neighbours, not counted", self.notes(pictures)[0])

    def test_a_patch_is_not_judged_inside_a_train_only_on_the_frames_the_train_names(self):
        # Three patches of 45% of the frame, half of them +30 and half -30 so that the frame's level does not move,
        # one frame each in three dark states of a train: the train does not name them, they are judged.
        def patches(frames_at, share=0.45):
            pictures = self.bursts([3] * 7, [5] * 7)
            for index in frames_at:
                picture = pictures[index].copy()
                half, whole = int(WIDTH * share / 2), int(WIDTH * share)
                picture[:, :half] = cv2.add(picture[:, :half], 30)
                picture[:, half:whole] = cv2.subtract(picture[:, half:whole], (30, 30, 30, 0))
                pictures[index] = picture
            return pictures
        self.assertEqual(self.found(patches((50, 58, 66)), "local-flicker"), [detectors.FAIL])
        self.assertEqual(self.found(patches((50, 58, 66)), "flicker"), [detectors.NOTE])

        # A patch on a frame the train names stays unjudged: the burst's own peak (+60 over half the frame) and
        # the train's one state of one frame (a burst of one frame, in the existing test above).
        def peaks(share):
            pictures = self.bursts([5] * 7, [3] * 7)
            for burst in range(1, 6):
                index = 40 + 3 + 8 * burst + 2
                picture = pictures[index].copy()
                picture[:, :int(WIDTH * share)] = cv2.add(picture[:, :int(WIDTH * share)], 60)
                pictures[index] = picture
            return pictures
        self.assertEqual(self.found(peaks(0.5), "local-flicker"), [])
        self.assertEqual(self.found(peaks(0.3), "local-flicker"), [detectors.FAIL])

    def test_a_train_of_mostly_one_frame_states_is_a_fault(self):
        # Light for one frame, then more of it, in the numbers of lit frames of a burst each, dark for three or four
        # frames between: every pattern here has two or more states of one frame inside it.
        dark = [3, 4, 3, 4, 3, 4, 3]
        for lit in ([1, 1, 1, 4, 4, 4], [1, 2, 1, 2, 1, 2, 2], [1, 1, 1, 2, 2, 2, 2], [1, 1, 1, 1, 2, 2, 2]):
            self.assertEqual(set(self.found(self.bursts(lit, dark[:len(lit)]))), {detectors.FAIL}, lit)
            self.assertEqual(self.notes(self.bursts(lit, dark[:len(lit)])), [], lit)
        # Five bursts of three frames, the dark states between them one frame, three, one, three.
        self.assertEqual(set(self.found(self.bursts([3] * 5, [3, 1, 3, 1, 3]))), {detectors.FAIL})

    def test_the_lit_and_dark_states_are_judged_by_their_median_not_by_the_longest(self):
        # Three bursts, the dark states between them of one frame and two: a state of one frame in a train of so few
        # states is too much to excuse (their median is a frame and a half); the longest dark state, two, would pass.
        self.assertEqual(set(self.found(self.bursts([3, 3, 3], [3, 1, 2]))), {detectors.FAIL})
        self.assertEqual(self.found(self.bursts([3, 3, 3], [3, 2, 2])), [detectors.NOTE])
        # The train's first and last bursts are in the median of the lit states: two of three of one frame.
        self.assertEqual(set(self.found(self.bursts([1, 3, 1], [3, 3, 3]))), {detectors.FAIL})
        self.assertEqual(self.found(self.bursts([1, 3, 2], [3, 3, 3])), [detectors.NOTE])

        # The lit median decides where the count does not: the view stays half lit after the last burst, so the
        # last burst's lit state is cut and is not counted; with bursts of three, one and one frames the count is
        # one state of one frame, and the median of the lit states is one frame.
        def stays_lit(lit):
            pictures = self.bursts(lit, [3, 3, 3])
            for index in range(40 + sum(lit) + 9, len(pictures)):
                pictures[index] = cv2.add(pictures[index], 26)
            return pictures
        self.assertEqual(self.found(stays_lit([3, 1, 1])), [detectors.FAIL])
        self.assertEqual(self.found(stays_lit([3, 3, 1])), [detectors.NOTE])

    def test_a_period_under_four_frames_is_no_train_though_the_median_states_are_long_enough(self):
        # Bursts of one, two and two frames with two dark between them: the median of each state is two, the period,
        # onset to onset, 3.5 frames (the burst of one frame is the one state that is excused).
        self.assertEqual(set(self.found(self.bursts([1, 2, 2], [3, 2, 2]))), {detectors.FAIL})
        self.assertEqual(self.found(self.bursts([2, 2, 2], [3, 2, 2])), [detectors.NOTE])

    def test_one_burst_is_no_train(self):
        # One burst that rises and falls in three steps each way is six steps, one lit state between two dark ones
        # of two frames: no train.
        pictures = drifting(100)
        for at, level in ((40, 12), (41, 12), (42, 24), (43, 36), (44, 24), (45, 12), (46, 12)):
            pictures[at] = cv2.add(pictures[at], level)
        self.assertEqual(self.notes(pictures), [])

    def test_a_train_is_judged_by_thresholds_that_are_not_slack(self):
        # The bursts 0.27 s apart (the limit is 0.25) are two trains of two bursts, not one.
        self.assertEqual(self.found(self.train([16, 2, 16, 1, 16, 2])), [detectors.FAIL])
        # A train over 0.52 of the regions is said, over 0.47 is not (the limit is 0.5; the regions are those of a
        # 16 by 9 grid, less the ones the HUD's mask takes).
        self.assertEqual(self.found(self.train([3, 2, 3, 1, 3, 2], share=0.75, rows=6)), [detectors.NOTE])
        self.assertEqual(self.found(self.train([3, 2, 3, 1, 3, 2], share=11 / 16, rows=6)), [])

    def test_jolt_of_a_hit_is_not_flicker(self):
        # One frame of the same picture moved and back, as a hit moves the player's view.
        base = scene()
        pictures = [base] * 20 + [np.roll(base, 24, axis=1)] + [base] * 20 + [np.roll(base, -20, axis=0)] + [base] * 20
        pictures = [cv2.add(picture, index % 2) for index, picture in enumerate(pictures)]
        self.assertNotIn("local-flicker", checks(pictures))

    def test_fast_turn_is_not_flicker(self):
        base = scene()
        pictures = [np.roll(base, 37 * index, axis=1) for index in range(40)]
        self.assertEqual(checks(pictures), {})

    def test_post_passing_in_a_turn_is_not_flicker(self):
        # A dark post 60 pixels thick crossing the view 100 pixels a frame: where it stands in a
        # frame neither neighbour has it, and each neighbour has it a little further on.
        pictures = []
        for index in range(12):
            picture = scene().copy()
            picture[60:480, 150 + 100 * (index % 6):210 + 100 * (index % 6)] = 20
            pictures.append(cv2.add(picture, index % 2))
        self.assertNotIn("local-flicker", checks(pictures))
        # The same patch in one frame alone is in neither neighbour anywhere.
        still = drifting(12)
        still[6] = still[6].copy()
        still[6][60:480, 450:510] = 20
        self.assertEqual(checks(still).get("local-flicker"), detectors.FAIL)

    def test_post_passed_close_while_strafing_is_not_flicker(self):
        # A post so near that it crosses the picture between two frames: a narrow band from the
        # top down most of the picture in one frame alone, while the view moves.
        base = scene()
        moving = [np.roll(base, 14 * index, axis=1) for index in range(12)]
        post = [picture.copy() for picture in moving]
        post[6][0:470, 600:700] = 25
        self.assertNotIn("local-flicker", checks(post))
        # Standing still, the same band is a flash.
        still = drifting(12)
        still[6] = still[6].copy()
        still[6][0:470, 600:700] = 25
        self.assertEqual(checks(still).get("local-flicker"), detectors.FAIL)
        # And so is a wide patch from the top while the view moves.
        wide = [picture.copy() for picture in moving]
        wide[6][0:470, 200:700] = 25
        self.assertEqual(checks(wide).get("local-flicker"), detectors.FAIL)

    def lattice(self, picture):
        holed = picture.copy()
        for row in range(8):
            for column in range(12):
                left = 60 + column * 45
                top = 30 + row * 30 + (15 if column % 2 else 0)
                holed[top:top + 17, left:left + 17] = 0
        return holed

    def test_block_lattice(self):
        pictures = drifting(30)
        for index in range(10, 16):
            pictures[index] = self.lattice(pictures[index])
        found = checks(pictures)
        self.assertEqual(found.get("blocks"), detectors.FAIL)

    def test_a_lattice_that_moves_with_the_picture_is_said_where_the_map_has_a_wall(self):
        # A wall of blocks a block's size passing in a turn: the lattice slides with the picture, 6 pixels a frame.
        wall = self.lattice(scene())
        moving = [np.roll(wall, 6 * index, axis=1) for index in range(30)]
        self.assertEqual(checks(moving).get("blocks"), detectors.FAIL)
        self.assertEqual(checks(moving, block_wall=True).get("blocks"), detectors.NOTE)
        # A game at 30 frames a second, recorded twice a frame: the repeated frames say nothing either way.
        self.assertEqual(checks([picture for picture in moving for _ in range(2)], block_wall=True).get("blocks"),
                         detectors.NOTE)

    def test_a_lattice_that_stands_on_the_frame_fails_where_the_map_has_a_wall(self):
        # The renderer's blocks keep their place while the view moves (the test above's lattice, frames 10 to 15)...
        pictures = drifting(30)
        for index in range(10, 16):
            pictures[index] = self.lattice(pictures[index])
        self.assertEqual(checks(pictures, block_wall=True).get("blocks"), detectors.FAIL)
        # ...blocks of one grid that come and go from frame to frame, a third of them each time, are new in theirs...
        rng = np.random.default_rng(7)
        pictures = drifting(30)
        for index in range(10, 16):
            holed = pictures[index].copy()
            for row in range(9):
                for column in range(14):
                    if rng.random() < 0.67:
                        holed[60 + row * 34:77 + row * 34, 170 + column * 34:187 + column * 34] = 0
            pictures[index] = holed
        self.assertEqual(checks(pictures, block_wall=True).get("blocks"), detectors.FAIL)
        # ...a chequer of blocks that swaps its squares every frame on a ground that shows nothing else (Modern
        # Warfare 3's Dome's came back a block along over its sky) has nothing round it that moved with it...
        ground = np.full((HEIGHT, WIDTH, 3), 128, np.uint8)
        pictures = [ground] * 30
        for index in range(10, 16):
            chequer = ground.copy()
            for row in range(8):
                for column in range(20):
                    if (row + column + index) % 2 == 0:
                        chequer[100 + row * 16:114 + row * 16, 200 + column * 16:214 + column * 16] = 0
            pictures[index] = chequer
        self.assertEqual(checks(pictures, block_wall=True).get("blocks"), detectors.FAIL)
        # ...and a lattice found a whole block along, with its picture, reads as the renderer's grid.
        wall = self.lattice(scene())
        self.assertEqual(checks([np.roll(wall, 16 * index, axis=1) for index in range(30)], block_wall=True).get(
            "blocks"), detectors.FAIL)

    def test_how_far_a_lattice_moved(self):
        keep = np.ones((HEIGHT, WIDTH), bool)
        wall = frames.block_picture(self.lattice(scene()))

        def moved(before, now):
            return frames.lattice_moved(before, now, frames.block_lattice(now, keep)[3], keep)

        self.assertEqual(moved(wall, wall), 0.0)
        # 5 pixels of the picture the block check reads, 960 wide, are 10 of one 1920 wide.
        self.assertEqual(moved(wall, np.roll(wall, 5, axis=1)), 10.0)
        # Blocks that were not in the frame before, or with another picture round them, are not found there.
        self.assertTrue(np.isnan(moved(frames.block_picture(scene()), wall)))
        self.assertTrue(np.isnan(moved(frames.block_picture(self.lattice(scene(seed=4))), wall)))
        self.assertTrue(np.isnan(moved(None, wall)))

    def test_round_holes_are_not_a_block_lattice(self):
        # Solar's honeycomb wall through the encoder: holes of a block's size in rows and columns
        # with their corners gone, 0.85 of the box round each.
        pictures = drifting(30)
        corners = np.array([(5, 0), (12, 0), (17, 5), (17, 12), (12, 17), (5, 17), (0, 12), (0, 5)])
        for index in range(10, 16):
            for row in range(8):
                for column in range(12):
                    place = (60 + column * 45, 30 + row * 30 + (15 if column % 2 else 0))
                    cv2.fillPoly(pictures[index], [corners + place], (0, 0, 0))
        self.assertNotIn("blocks", checks(pictures))

    def test_small_square_holes_are_not_a_block_lattice(self):
        # A perforated screen on Riot: square holes in rows and columns, half a block's side.
        pictures = drifting(30)
        for index in range(10, 16):
            for row in range(10):
                for column in range(14):
                    left, top = 300 + column * 12, 100 + row * 12
                    pictures[index][top:top + 8, left:left + 8] = 0
        self.assertNotIn("blocks", checks(pictures))

    def test_scattered_rectangles_are_not_a_lattice(self):
        picture = scene()
        spots = np.random.default_rng(5).integers(0, 400, (12, 2))
        for across, down in spots:
            side = 10 + (across % 14)
            picture[down:down + side, across * 2:across * 2 + side] = 0
        self.assertNotIn("blocks", checks([picture] * 8 + drifting(8, picture)))

    def test_black_in_play(self):
        pictures = drifting(30) + [np.zeros((HEIGHT, WIDTH, 3), np.uint8)] * 360 + drifting(30)
        self.assertEqual(checks(pictures).get("black"), detectors.FAIL)
        self.assertNotIn("black", checks(pictures, assume_play=False))

    def test_short_fade_is_not_a_fault(self):
        pictures = drifting(30) + [np.zeros((HEIGHT, WIDTH, 3), np.uint8)] * 60 + drifting(30)
        self.assertNotIn("black", checks(pictures))

    def test_dark_wall_is_not_black(self):
        # A wall of an unlit doorway seen up close: levels 4 to 13 all over, varying by 1.2 among its
        # pixels (Black Tuesday's walls: 1.9 to 3.0).
        noise = np.random.default_rng(3).integers(3, 15, (HEIGHT // 4, WIDTH // 4, 3)).astype(np.uint8)
        wall = cv2.GaussianBlur(cv2.resize(noise, (WIDTH, HEIGHT), interpolation=cv2.INTER_CUBIC), (0, 0), 2)
        pictures = drifting(30) + drifting(360, wall) + drifting(30)
        self.assertNotIn("black", checks(pictures))
        self.assertNotIn("uniform", checks(pictures))

    def test_washed_white(self):
        washed = cv2.add(cv2.convertScaleAbs(scene(), alpha=0.2), 200)
        self.assertEqual(checks(drifting(30) + [washed] * 360).get("white"), detectors.FAIL)

    def test_ground_gone(self):
        pictures = drifting(60)
        for index in (20, 21, 40, 41):
            pictures[index] = pictures[index].copy()
            pictures[index][300:540, 200:760] = (128, 128, 128)
        self.assertEqual(checks(pictures).get("missing"), detectors.FAIL)

    def test_post_filling_a_column_is_not_ground_gone(self):
        # A post of one colour strafed past close by: the frame before, its edge was inside a
        # column of regions (60 pixels wide here); now it fills that column, the rest standing.
        def strafed(paint):
            pictures = drifting(60)
            for index in (19, 20, 39, 40):
                pictures[index] = pictures[index].copy()
                left = 510 if index in (19, 39) else 478
                paint(pictures[index], left)
            return pictures

        def post(picture, left):
            picture[0:360, left:left + 64] = (40, 50, 60)

        self.assertNotIn("missing", checks(strafed(post)))

        # Flat region by region but a different colour in each, it is not one surface, and fails.
        def patched(picture, left):
            for row in range(6):
                picture[60 * row:60 * row + 60, left:left + 64] = 20 + 30 * (row % 2)

        self.assertEqual(checks(strafed(patched)).get("missing"), detectors.FAIL)

    def test_frozen_while_the_game_runs(self):
        still = scene()
        pictures = drifting(60) + [still] * 240 + drifting(60)
        log = gamelog.parse("".join(
            f"[i] report: second {second}: 60 frames, 60 on time, the longest 17 ms; a frame\n" for second in range(0, 8))
            + "[i] report: 400 frames in 7 s, 400 of them of the world\n")
        self.assertEqual(checks(pictures, log=log).get("frozen"), detectors.FAIL)
        # Without a log nothing says the game went on: a still view is not a fault.
        self.assertNotIn("frozen", checks(pictures))


BLACK = np.zeros((HEIGHT, WIDTH, 3), np.uint8)


def play_log(seconds, began=2.0, more=""):
    """A run's log: in play from `began`, and 60 frames made in each of its first `seconds` seconds."""
    return gamelog.parse(
        f"[i] stutters: in play at {began:.3f} s, watching\n"
        + "".join(f"[i] report: second {second}: 60 frames, 60 on time, the longest 17 ms; a frame\n"
                  for second in range(seconds))
        + more + f"[i] report: {60 * seconds} frames in {seconds} s, {60 * seconds} of them of the world\n")


class OpeningFade(unittest.TestCase):
    """A level that opens on black and fades in (Shadows of Evil: 5.4 s from 1 s before the log's "in play at")."""

    def test_opening_on_black_is_said_not_failed(self):
        # Ten pictures a second: the loading screen's last second, six seconds of black from one second
        # before the log says the level is in play, then the level.
        pictures = drifting(10) + [BLACK] * 60 + drifting(20)
        found = checks(pictures, rate=10.0, log=play_log(12))
        self.assertEqual(found.get("black"), detectors.NOTE)
        self.assertEqual(found.get("frozen"), detectors.NOTE)

    def test_black_later_in_play_fails(self):
        # The same black twenty seconds into the level is the world gone.
        pictures = drifting(200) + [BLACK] * 60 + drifting(20)
        found = checks(pictures, rate=10.0, log=play_log(30))
        self.assertEqual(found.get("black"), detectors.FAIL)
        self.assertEqual(found.get("frozen"), detectors.FAIL)

    def test_black_that_outlasts_the_opening_fails(self):
        # From the opening on, but still black twenty seconds after the level came into play.
        pictures = drifting(10) + [BLACK] * 200 + drifting(20)
        found = checks(pictures, rate=10.0, log=play_log(25))
        self.assertEqual(found.get("black"), detectors.FAIL)
        self.assertEqual(found.get("frozen"), detectors.FAIL)

    def test_every_level_of_a_run_opens(self):
        # Black Ops III's zombies come into play at the title's lobby and again at the level, after a stall.
        log = play_log(30, began=1.0, more="[i] stutters: in play at 20.000 s, watching\n")
        self.assertEqual(log.plays_from, [1.0, 20.0])
        self.assertAlmostEqual(log.in_play_at, 1.0)
        pictures = drifting(190) + [BLACK] * 60 + drifting(20)
        self.assertEqual(checks(pictures, rate=10.0, log=log).get("black"), detectors.NOTE)

    def test_a_frozen_picture_in_the_opening_that_is_not_black_fails(self):
        still = scene()
        pictures = drifting(10) + [still] * 60 + drifting(20)
        self.assertEqual(checks(pictures, rate=10.0, log=play_log(12)).get("frozen"), detectors.FAIL)


ZOMBIES_STATS = "[i] dw: kept stats_zm for 0009c12374867017, 240 bytes"


def zombies_log(seconds, down_at, more=""):
    """Black Ops III's zombies in play from 2 s: the scripted player goes down at `down_at` (the title keeps
    its zombies stats then), and `more` (a stall's lines) follows the line of that second."""
    rows = [f"[i] report: second {second}: 60 frames, 60 on time, the longest 17 ms; a frame"
            for second in range(seconds)]
    rows.insert(down_at, ZOMBIES_STATS + "\n" + more)
    return gamelog.parse(f"{ZOMBIES_STATS}\n[i] stutters: in play at 2.000 s, watching\n" + "\n".join(rows)
                         + f"\n[i] report: {60 * seconds} frames in {seconds} s, {60 * seconds} of them of the world\n")


class ZombiesGameOver(unittest.TestCase):
    """An idle scripted player goes down, and alone that ends the game: Game Over over a still picture."""

    def test_reads_when_the_game_ended(self):
        # The stats the title keeps as it loads, before play, are not the game's end; the first in play is.
        self.assertEqual(zombies_log(40, 20).game_over_at, 20.0)
        # Nor are those kept in a stall (the title's lobby, which comes into play and stops drawing the world).
        log = gamelog.parse("[i] stutters: in play at 2.000 s, watching\n"
                            "[w] STALL: no world frame since 2.100 s; what every thread is doing follows\n"
                            f"{ZOMBIES_STATS}\n"
                            "[w] STALL: over at 40.000 s, 37.9 s after the last world frame\n")
        self.assertIsNone(log.game_over_at)
        self.assertIsNone(play_log(30).game_over_at)

    def test_a_cut_of_the_opening_film_is_said_not_failed(self):
        # One picture between two black ones, 1 s after the level came into play (The Giant's film cuts so).
        black = np.zeros((HEIGHT, WIDTH, 3), np.uint8)
        pictures = [black] * 20 + [scene()] + [black] * 20
        self.assertEqual(checks(pictures, rate=10.0, log=zombies_log(40, 35)).get("flicker"), detectors.NOTE)
        # The same in the middle of play is a fault.
        play = drifting(20) + [cv2.add(scene(), 40)] + drifting(20)
        self.assertEqual(checks(play, rate=10.0, log=zombies_log(40, 35)).get("flicker"), detectors.FAIL)

    def test_flashes_are_remarked_from_the_player_going_down(self):
        t = detectors.Thresholds()
        log = zombies_log(40, 20)
        # Before the game ended nothing is changed; from 3.5 s ahead of the line the checks only remark.
        self.assertEqual(detectors.combat_start(None, log, t), 20.0 - t.down_lead)
        self.assertEqual(detectors.combat_start(10.0, log, t), 10.0)
        self.assertEqual(detectors.combat_start(19.0, log, t), 16.5)
        self.assertIsNone(detectors.combat_start(None, play_log(30), t))
        self.assertEqual(detectors.combat_start(12.0, None, t), 12.0)
        # A patch lit for one frame under it is a note, before it a fault: ten pictures a second, 2 s of lead.
        pictures = drifting(250)

        def flash_at(frame):
            lit = list(pictures)
            lit[frame] = PictureChecks.wedge(None, lit[frame])
            return lit

        start = detectors.combat_start(None, log, t)
        self.assertEqual(checks(flash_at(200), rate=10.0, log=log, offset=0.0, combat_from=start).get("local-flicker"),
                         detectors.NOTE)
        self.assertEqual(checks(flash_at(100), rate=10.0, log=log, offset=0.0, combat_from=start).get("local-flicker"),
                         detectors.FAIL)

    def test_frozen_under_the_game_over_screen_is_said_not_failed(self):
        # Ten pictures a second; the picture stands still from 25 s for four seconds.
        pictures = drifting(250) + [scene(2)] * 40 + drifting(20)
        self.assertEqual(checks(pictures, rate=10.0, log=zombies_log(40, 20)).get("frozen"), detectors.NOTE)
        # The same picture standing still before the player went down is a fault.
        self.assertEqual(checks(pictures, rate=10.0, log=zombies_log(40, 35)).get("frozen"), detectors.FAIL)

    def test_stall_after_the_game_ended_is_said_not_failed(self):
        stall = "[w] STALL: no world frame since 30.500 s; what every thread is doing follows"
        # The After Action Report and the lobby after the Game Over screen: no world to the end of the log.
        found = log_checks(zombies_log(31, 20, stall))
        self.assertEqual(found.get("stall"), detectors.NOTE)
        # In play, before the game ended, it is a fault.
        stall = ("[w] STALL: no world frame since 15.000 s; what every thread is doing follows\n"
                 "[w] STALL: over at 17.000 s, 2.0 s after the last world frame")
        rows = "\n".join(f"[i] report: second {second}: 60 frames, 60 on time, the longest 17 ms; a frame"
                         for second in range(40))
        log = gamelog.parse(f"[i] stutters: in play at 2.000 s, watching\n{stall}\n{rows}\n{ZOMBIES_STATS}\n"
                            "[i] report: 2400 frames in 40 s, 2400 of them of the world\n")
        self.assertEqual(log.game_over_at, 40.0)
        self.assertEqual(log_checks(log).get("stall"), detectors.FAIL)


LOG = """
===== new run, pid 1 =====
[i] android: MW2_FPS_LIMIT=60
[i] driver: libvulkan_freedreno.so from /data/user/0/app/files/drivers/turnip
[i] stutters: in play at 10.200 s, watching
{seconds}
[w] STUTTER 1: 2 blanks lost at 12.500 s -- 41.0 ms between world frames; the title presented late; of that, 30.1 ms reading new textures (3)
{tail}
"""


class BotsFight(unittest.TestCase):
    """A match's fight begins when its first bot spawns, which may be before the scenario's clock says so."""

    JOINED = ("  100.013 [i] bots: Bot Sable joined in slot 18\n"
              "  100.019 [i] bots: Bot Sable entered the match\n"
              "  100.019 [i] bots: Bot Wren answers \"mr 16 4 autoassign\" (team 3, session 2)\n")
    SPAWNED = ("  100.811 [i] bots: Bot Yarrow spawned (team 2)\n"
               "  101.062 [i] bots: Bot Wren spawned (team 1)\n")

    def test_reads_when_the_first_bot_spawned(self):
        self.assertEqual(play_log(120, more=self.JOINED + self.SPAWNED).bots_from, 100.811)
        # A bot that joined, or answered a menu, is not in the match yet; a log with no bots has no such second.
        self.assertIsNone(play_log(120, more=self.JOINED).bots_from)
        self.assertIsNone(play_log(120).bots_from)
        # Lines without their time: the latest second the log has named.
        self.assertEqual(play_log(30, more="[i] bots: Bot Yarrow spawned (team 2)\n").bots_from, 30.0)

    def test_the_fight_begins_with_the_first_bot_or_the_scenarios_clock(self):
        t = detectors.Thresholds()
        log = play_log(120, more=self.SPAWNED)
        self.assertEqual(detectors.combat_start(110.0, log, t), 100.811)
        self.assertEqual(detectors.combat_start(90.0, log, t), 90.0)
        self.assertEqual(detectors.combat_start(110.0, play_log(120), t), 110.0)

    def test_a_flash_is_remarked_after_the_first_bot_and_fails_before_it(self):
        # Ten pictures a second; the first bot spawns 15 s into the run, the scenario's clock says 22 s.
        log = play_log(25, more="   15.000 [i] bots: Bot Yarrow spawned (team 2)\n")
        start = detectors.combat_start(22.0, log, detectors.Thresholds())
        pictures = drifting(250)

        def flash_at(frame):
            lit = list(pictures)
            lit[frame] = PictureChecks.wedge(None, lit[frame])
            return lit

        self.assertEqual(checks(flash_at(180), rate=10.0, log=log, offset=0.0, combat_from=start).get("local-flicker"),
                         detectors.NOTE)
        self.assertEqual(checks(flash_at(100), rate=10.0, log=log, offset=0.0, combat_from=start).get("local-flicker"),
                         detectors.FAIL)


def log_of(rows, tail="[i] report: 5000 frames in 100 s, 4000 of them of the world"):
    lines = "\n".join(f"[i] report: second {second}: {made} frames, {made} on time, the longest {longest} ms; a frame"
                      for second, made, longest in rows)
    return gamelog.parse(LOG.format(seconds=lines, tail=tail))


def log_checks(log, **more):
    return {finding.check: finding.severity for finding in detectors.from_log(log, detectors.Thresholds(), **more)}


class LogChecks(unittest.TestCase):
    def test_reads_the_run(self):
        log = log_of([(second, 60, 17) for second in range(11, 100)])
        self.assertTrue(log.finished)
        self.assertEqual(log.driver, "libvulkan_freedreno.so")
        self.assertEqual(log.fps_limit, 60)
        self.assertAlmostEqual(log.in_play_at, 10.2)
        self.assertTrue(log.in_play(50.5))
        self.assertFalse(log.in_play(10.5))
        self.assertEqual(len(log.stutters), 1)
        self.assertTrue(log.stutters[0].textures)

    def test_steady_run_passes(self):
        found = log_checks(log_of([(second, 60, 17) for second in range(11, 100)]), expect_driver="bundled")
        self.assertEqual(found, {"pop-in": detectors.NOTE})

    def test_first_visit_is_said_not_failed(self):
        rows = [(second, 20 if second < 20 else 60, 400 if second < 20 else 17) for second in range(11, 100)]
        self.assertEqual(log_checks(log_of(rows)).get("first-visit"), detectors.NOTE)
        self.assertNotIn("pacing", log_checks(log_of(rows)))

    def test_slow_after_the_first_visit_fails(self):
        rows = [(second, 20 if second > 70 else 60, 17) for second in range(11, 100)]
        self.assertEqual(log_checks(log_of(rows)).get("pacing"), detectors.FAIL)

    def test_stall(self):
        tail = ("[w] STALL: no world frame since 60.000 s; what every thread is doing follows\n"
                "[w] STALL: over at 64.500 s, 4.5 s after the last world frame\n"
                "[i] report: 5000 frames in 100 s, 4000 of them of the world")
        log = log_of([(second, 60, 17) for second in range(11, 100)], tail)
        self.assertEqual(log_checks(log).get("stall"), detectors.FAIL)
        # A stall the scenario expects (a level loading) is not one.
        self.assertNotIn("stall", log_checks(log, exempt=((0.0, 65.0),)))

    def test_run_that_never_ended(self):
        tail = "[w] STALL: no world frame since 60.000 s; what every thread is doing follows"
        found = log_checks(log_of([(second, 60, 17) for second in range(11, 60)], tail))
        self.assertEqual(found.get("unfinished"), detectors.FAIL)
        self.assertEqual(found.get("stall"), detectors.FAIL)
        # A run somebody played and closed has no closing report either: analysing its recording does not fail on that.
        log = log_of([(second, 60, 17) for second in range(11, 60)], "")
        self.assertEqual(log_checks(log, by_hand=True).get("unfinished"), detectors.NOTE)

    def test_a_run_that_lost_the_device_fails(self):
        # The game writes its closing report on the way out of a lost device too, so the run counts as finished;
        # what tells it from a run that met its deadline is the exit's own line (runtime/main.cpp, "exiting: ...").
        # On the Flip 2 (30 Dec 2026) two runs of mw3-campaign ended so at 54 and 130 s of 170 and passed.
        tail = ("   54.675 [E] vulkan: the device was lost at a frame's submission -- the driver reset the graphics chip\n"
                "   54.690 [i] --------------------------------------------------\n"
                "   54.690 [i] exiting: the Vulkan device was lost\n"
                "   54.900 [i] report: 3234 frames in 54 s, 1900 of them of the world")
        log = log_of([(second, 60, 17) for second in range(11, 54)], tail)
        self.assertTrue(log.finished)
        self.assertEqual(log.exit_reason, "the Vulkan device was lost")
        self.assertEqual(log_checks(log).get("device-lost"), detectors.FAIL)
        # Nobody playing loses the device on purpose: a run by hand fails on it as well.
        self.assertEqual(log_checks(log, by_hand=True).get("device-lost"), detectors.FAIL)
        # A run that met its deadline does not.
        ended = log_of([(second, 60, 17) for second in range(11, 100)],
                       "  170.405 [i] exiting: the run deadline was reached\n[i] report: 5000 frames in 100 s, 4000 of them of the world")
        self.assertEqual(ended.exit_reason, "the run deadline was reached")
        self.assertNotIn("device-lost", log_checks(ended))

    def test_the_phones_own_driver_fails_a_run(self):
        text = LOG.format(seconds="", tail="[i] report: 5 frames in 1 s, 0 of them of the world")
        log = gamelog.parse(text + "[i] driver: the system's libvulkan.so\n")
        self.assertEqual(log.driver, "system")
        self.assertEqual(log_checks(log, expect_driver="bundled").get("driver"), detectors.FAIL)
        self.assertNotIn("driver", log_checks(log, expect_driver="system"))


class Locks(unittest.TestCase):
    def test_reserved_device(self):
        class Waited(Exception):
            pass

        def wait(seconds):
            raise Waited

        with tempfile.TemporaryDirectory() as folder:
            reservation = Path(folder) / "thor.next"
            reservation.write_text("DrawDrop\n")
            asleep = device.time.sleep
            device.time.sleep = wait
            try:
                # Free, and kept for somebody else: it is waited for, not taken.
                other = device.DeviceLock(folder, "thor", "VisualQA", "test")
                with self.assertRaises(Waited):
                    other.acquire(say=lambda text: None)
                self.assertFalse((Path(folder) / "thor.lock").exists())
                # The one it is kept for takes it and removes the reservation.
                named = device.DeviceLock(folder, "thor", "DrawDrop", "test")
                named.acquire(say=lambda text: None)
                self.assertTrue((Path(folder) / "thor.lock" / "owner.txt").is_file())
                self.assertFalse(reservation.exists())
                # Held: nobody else takes it.
                with self.assertRaises(Waited):
                    other.acquire(say=lambda text: None)
                named.release()
                self.assertFalse((Path(folder) / "thor.lock").exists())
            finally:
                device.time.sleep = asleep


class Scenarios(unittest.TestCase):
    def test_scripts(self):
        for scenario in scenarios.SUITE:
            # A scenario whose menus are steps has no script by the clock before its level.
            entries = [entry for entry in scenario.input_script().split(",") if entry]
            for entry in entries:
                parts = entry.split(":")
                self.assertIn(len(parts), (2, 3), entry)
                float(parts[0])
            times = [float(entry.split(":")[0]) for entry in entries]
            self.assertLess(max(times, default=0), scenario.seconds)
            # The walk a step writes counts its times from the moment the game reads it.
            written = [entry for entry in scenario.step_script().split(",") if entry]
            fired = [float(entry.split(":")[0]) for entry in entries + written if entry.split(":")[1] == "rt"]
            # The player fires in the fight alone: a shot's flash in the calm part would be taken for flicker.
            self.assertEqual(bool(fired), scenario.combat_from is not None)
            if not scenario.steps:
                self.assertTrue(all(at >= scenario.combat_from for at in fired))
            if not scenario.prepared:
                self.assertIn(scenario.game, scenarios.DISC_IMAGES)

    def test_a_level_is_walked_live_from_where_the_log_says_it_began(self):
        levels = [scenario for scenario in scenarios.SUITE if scenario.level is not None]
        self.assertTrue(levels)
        for scenario in levels:
            # The walk is not in the fixed script: its times would be the ones of a load that was another.
            self.assertNotIn("ly+", scenario.input_script())
            entries = [entry.split(":") for entry in scenario.live_script().split(",")]
            for parts in entries:
                self.assertIn(len(parts), (2, 3), parts)
                float(parts[0])
            self.assertTrue(any(parts[1] == "ly+" for parts in entries))
            fired = [float(parts[0]) for parts in entries if parts[1] == "rt"]
            self.assertTrue(all(at >= scenario.level_walk_from + scenario.combat_after for at in fired))
            # The title's lobby is the log's first level: the scenario's level is the `level`th line after it.
            log = gamelog.GameLog(plays_from=[6.3 + 20.0 * index for index in range(scenario.level + 1)])
            at = 6.3 + 20.0 * scenario.level
            self.assertEqual(scenario.judged_from(log), at)
            self.assertEqual(scenario.combat_at(log), at + scenario.combat_after)
            # Before the level is in play it is the scenario's own second.
            before = gamelog.GameLog(plays_from=[6.3 + 20.0 * index for index in range(scenario.level)])
            self.assertEqual(scenario.judged_from(before), scenario.play_from)

    def test_black_ops_iii_runs_in_the_app_that_is_set_up(self):
        bo3 = [scenario for scenario in scenarios.SUITE if scenario.game == "bo3"]
        self.assertEqual({scenario.name for scenario in bo3}, {"bo3-soe", "bo3-giant", "bo3-bots"})
        self.assertTrue(all(scenario.prepared for scenario in bo3))
        self.assertEqual(scenarios.named("bo3-giant").needs_pack, "The Giant")
        # What dims the picture or covers it is off in a run: the first-run help, the touch controls, the statistics.
        self.assertTrue(device.RUN_PREFS["seenGameHelp"])
        self.assertFalse(device.RUN_PREFS["touchControls"])
        self.assertFalse(device.RUN_PREFS["showStats"])

    def test_tranzit_is_judged_to_forty_seconds_of_play_and_knows_its_wall(self):
        zombies = scenarios.named("bo2-zombies")
        self.assertTrue(zombies.block_wall)
        self.assertFalse(any(scenario.block_wall for scenario in scenarios.SUITE if scenario is not zombies))
        # The Flip 2's run of 8 December: in play at 68.442 s; the player went down and the log was back in the
        # System Link lobby at 115.878 s, with no world frame from 116.136 s to the end of the log.
        tail = "[w] STALL: no world frame since 116.136 s; what every thread is doing follows"
        log = log_of([(second, 57, 30) for second in range(69, 116)], tail)
        log.in_play_at = 68.442
        over = zombies.over_at(log)
        self.assertAlmostEqual(over, 108.442)
        self.assertEqual(log_checks(log).get("stall"), detectors.FAIL)
        # What examine() exempts: the menus before the scenario's play and everything after the game is over.
        self.assertNotIn("stall", log_checks(log, exempt=((0.0, zombies.play_from), (over, float("inf")))))

    def test_menu_steps_wait_for_screens_that_exist(self):
        for scenario in scenarios.SUITE:
            names = []
            for step in scenario.steps:
                self.assertNotIn(step.name, names)
                if step.after:
                    self.assertIn(step.after, names)
                self.assertTrue(step.wait or step.send or step.only_if, step.name)
                for entry in filter(None, step.send.split(",")):
                    # A console line (`!bots 6`) is a line of the live script of its own.
                    if entry.startswith("!"):
                        continue
                    parts = entry.split(":")
                    self.assertIn(len(parts), (2, 3), entry)
                    float(parts[0])
                names.append(step.name)
            if scenario.level is not None:
                # One step starts the level: the checks count the log's `in play at` from it.
                self.assertEqual(sum(step.starts_level for step in scenario.steps), 1, scenario.name)
        bots = scenarios.named("bo3-bots")
        # A step that follows a first run's menus only is made after the one that found them.
        self.assertTrue(any(step.after for step in bots.steps))
        # Start Game starts the match's load; the team intro stands still and Choose Class follows: the A that takes
        # the class begins play, so the intro's wait is never judged; the level's own walk is written after it.
        names = [step.name for step in bots.steps]
        self.assertEqual(names[-3:], ["Start Game", "team intro and loading", "Choose Class"])
        self.assertTrue(bots.steps[-1].begins_play)
        self.assertEqual(bots.steps[-2].wait, "choose class")


class OwnerFiles(unittest.TestCase):
    """The owner's installed app and its folders are never read unless the run says `--owner-files`."""

    class Phone:
        """A phone with a disc image and no pushed executables, that notes every path it is asked about."""
        asked = []

        def __init__(self, serial, suffix, *rest):
            pass

        def disc_image(self, game, names):
            return "/sdcard/Download/disc.iso"

        def has(self, path):
            self.asked.append(path)
            return False

        def owner_game(self, game):
            return f"/sdcard/Android/data/com.{game}.recomp/files/game"

    def record(self, name, owner_files):
        import argparse
        from unittest import mock

        self.Phone.asked = []
        arguments = argparse.Namespace(out=tempfile.mkdtemp(), suffix=".vq", owner_files=owner_files)
        with mock.patch.object(visualqa.phone, "Device", self.Phone):
            try:
                visualqa.record_on_device(scenarios.named(name), "flip", "serial", arguments)
            except RuntimeError as error:
                return str(error), list(self.Phone.asked)
        self.fail("the run went on without executables")

    def test_every_game_with_a_match_has_a_folder_to_push_to(self):
        for scenario in scenarios.SUITE:
            if not scenario.prepared:
                self.assertIn(scenario.game, scenarios.TEST_FILES)
                self.assertTrue(scenarios.TEST_FILES[scenario.game].startswith("/sdcard/Download/visualqa-"))

    def test_a_game_without_pushed_executables_stops_with_what_to_push_where_and_reads_nothing_of_the_owner(self):
        for name, game in (("mw2-bots", "mw2"), ("cod4-bots", "cod4"), ("mw3-bots", "mw3")):
            message, asked = self.record(name, owner_files=False)
            self.assertIn(f"/sdcard/Download/visualqa-{game}", message)
            self.assertIn("default.xex", message)
            self.assertIn("default_mp.xex", message)
            self.assertEqual(asked, [f"/sdcard/Download/visualqa-{game}/default.xex"])
            self.assertFalse(any("com.%s.recomp" % game in path for path in asked))

    def test_the_owner_s_folder_is_read_only_when_asked_for(self):
        message, asked = self.record("mw2-bots", owner_files=True)
        self.assertEqual(asked, ["/sdcard/Android/data/com.mw2.recomp/files/game/default.xex"])


class LentPackages(unittest.TestCase):
    """The lend of a test folder's content packages to the app's `dlc` folder (`Device.lend`, `Device.restore_lent`) on a
    phone that is a dictionary of files. On the Flip 2 a `mv` from Download to the app's folder is a copy (another
    inode, 6 to 22 s for 2 GB): with less free space than the file it ended short with exit status 0 and the old
    date (2 GB came out 1.3 GB), and a copy cut after 3 s left 1.3 GB in `dlc` that the harness's `mv` back put over
    the whole file in Download (3 December 2026, a file of random bytes of our own)."""
    HOME, DLC = "/sdcard/Download/visualqa-aw", "/sdcard/Android/data/app/files/dlc"
    PACKAGES = {"pk1": bytes(range(256)) * 40, "pk2": bytes(reversed(range(256))) * 30}

    class Phone(device.Device):
        """Only the commands a lend uses, on files in memory. A copy that runs out of room or is cut ends short and
        says nothing, as the phone's does."""
        def __init__(self, files, free=10 ** 12):
            self.files, self.free, self.cut_at = dict(files), free, None

        def shell(self, command, timeout=900):
            return ""

        def _size(self, path):
            return len(self.files[path]) if path in self.files else None

        def _sha(self, path):
            import hashlib
            return hashlib.sha256(self.files[path]).hexdigest() if path in self.files else None

        def _free(self, path):
            return self.free

        def _copy(self, source, target):
            data = self.files[source]
            self.files[target] = data[:self.cut_at] if self.cut_at is not None else data
            return True

        def _rename(self, source, target):
            self.files[target] = self.files.pop(source)

        def _remove(self, path):
            self.files.pop(path, None)

        def _read(self, path):
            data = self.files.get(path)
            return data.decode() if data else ""

        def _write(self, path, text):
            self.files[path] = text.encode()

        def _names(self, folder):
            return [path.rsplit("/", 1)[1] for path in self.files
                    if path.rsplit("/", 1)[0] == folder and not path.endswith(".part")]

    def phone(self, **arguments):
        files = {f"{self.HOME}/{name}": data for name, data in self.PACKAGES.items()}
        files[f"{self.HOME}/default.xex"] = b"xex"
        return self.Phone(files, **arguments)

    def home(self, phone):
        return {name: phone.files.get(f"{self.HOME}/{name}") for name in self.PACKAGES}

    def lent(self, phone):
        return {name: phone.files.get(f"{self.DLC}/{name}") for name in self.PACKAGES}

    def test_the_decisions(self):
        size = 2 << 30
        self.assertTrue(device.lend_room(size + device.LEND_MARGIN, size))
        self.assertFalse(device.lend_room(size + device.LEND_MARGIN - 1, size))
        self.assertFalse(device.lend_room(1_300_000_000, size))           # the run that lost 0.8 GB
        self.assertEqual(device.restore_choice(True, False), "keep")
        self.assertEqual(device.restore_choice(True, True), "keep")      # a whole file at home is never replaced
        self.assertEqual(device.restore_choice(False, True), "return")
        self.assertEqual(device.restore_choice(False, False), "lost")
        record = device.format_lent("/sdcard/Download/visualqa-aw", [("a" * 64, 7, "pk1"), ("b" * 64, 9, "pk2")])
        self.assertEqual(device.parse_lent(record), ("/sdcard/Download/visualqa-aw",
                                                     [("a" * 64, 7, "pk1"), ("b" * 64, 9, "pk2")]))
        self.assertIsNone(device.parse_lent("/sdcard/Download/visualqa-aw\n"))      # the marker of the mv harness

    def test_a_lend_and_the_restore_give_back_the_same_bytes(self):
        phone = self.phone()
        phone.lend(self.HOME, "/sdcard/Android/data/app/files")
        self.assertEqual(self.lent(phone), self.PACKAGES)
        self.assertEqual(self.home(phone), {"pk1": None, "pk2": None})
        self.assertIn(f"{self.HOME}/default.xex", phone.files)                  # the executables are not lent
        phone.restore_lent("/sdcard/Android/data/app/files")
        self.assertEqual(self.home(phone), self.PACKAGES)
        self.assertEqual(self.lent(phone), {"pk1": None, "pk2": None})
        self.assertNotIn(f"{self.DLC}/{device.LENT}", phone.files)
        self.assertFalse([path for path in phone.files if path.endswith(".part")])

    def test_less_free_space_than_the_file_needs_stops_the_lend_and_touches_nothing(self):
        # The packages are a few KB: the margin is the limit, one byte short of room for the first.
        phone = self.phone(free=device.LEND_MARGIN + len(self.PACKAGES["pk1"]) - 1)
        with self.assertRaises(device.LendError) as caught:
            phone.lend(self.HOME, "/sdcard/Android/data/app/files")
        self.assertIn("free space", str(caught.exception))
        self.assertEqual(self.home(phone), self.PACKAGES)
        self.assertEqual(self.lent(phone), {"pk1": None, "pk2": None})
        phone.restore_lent("/sdcard/Android/data/app/files")                     # what remove does next
        self.assertEqual(self.home(phone), self.PACKAGES)

    def test_a_copy_that_comes_out_short_is_not_taken_for_a_lend(self):
        phone = self.phone()
        phone.cut_at = 1000
        with self.assertRaises(device.LendError):
            phone.lend(self.HOME, "/sdcard/Android/data/app/files")
        self.assertEqual(self.home(phone), self.PACKAGES)                        # the source is never removed
        self.assertEqual(self.lent(phone), {"pk1": None, "pk2": None})
        self.assertFalse([path for path in phone.files if path.endswith(".part")])

    def test_a_partial_copy_left_by_a_cut_run_does_not_replace_the_whole_file_at_home(self):
        # The run cut after 3 s: the copy in dlc is short, the original is still whole, the marker says what was lent.
        phone = self.phone()
        phone.lend(self.HOME, "/sdcard/Android/data/app/files")
        phone.files[f"{self.HOME}/pk1"] = self.PACKAGES["pk1"]
        phone.files[f"{self.DLC}/pk1"] = self.PACKAGES["pk1"][:500]
        phone.restore_lent("/sdcard/Android/data/app/files")
        self.assertEqual(self.home(phone), {"pk1": self.PACKAGES["pk1"], "pk2": self.PACKAGES["pk2"]})
        self.assertEqual(self.lent(phone), {"pk1": None, "pk2": None})

    def test_a_whole_lent_copy_goes_back_where_the_folders_copy_is_missing_or_short(self):
        for home in (None, b"short"):
            phone = self.phone()
            phone.lend(self.HOME, "/sdcard/Android/data/app/files")
            if home is not None:
                phone.files[f"{self.HOME}/pk1"] = home
            phone.restore_lent("/sdcard/Android/data/app/files")
            self.assertEqual(self.home(phone), self.PACKAGES)

    def test_a_package_whole_in_neither_place_is_named_and_nothing_is_deleted(self):
        phone = self.phone()
        phone.lend(self.HOME, "/sdcard/Android/data/app/files")
        phone.files[f"{self.DLC}/pk2"] = self.PACKAGES["pk2"][:100]
        phone.files[f"{self.HOME}/pk2"] = self.PACKAGES["pk2"][:200]
        with self.assertRaises(device.LendError) as caught:
            phone.restore_lent("/sdcard/Android/data/app/files")
        self.assertIn("pk2", str(caught.exception))
        self.assertEqual(phone.files[f"{self.DLC}/pk2"], self.PACKAGES["pk2"][:100])
        self.assertEqual(phone.files[f"{self.HOME}/pk2"], self.PACKAGES["pk2"][:200])
        self.assertIn(f"{self.DLC}/{device.LENT}", phone.files)

    def test_a_return_that_runs_out_of_room_keeps_the_lent_copy_and_replaces_nothing(self):
        phone = self.phone()
        phone.lend(self.HOME, "/sdcard/Android/data/app/files")
        phone.files[f"{self.HOME}/pk1"] = b"short"
        phone.cut_at = 300
        with self.assertRaises(device.LendError):
            phone.restore_lent("/sdcard/Android/data/app/files")
        self.assertEqual(phone.files[f"{self.DLC}/pk1"], self.PACKAGES["pk1"])
        self.assertEqual(phone.files[f"{self.HOME}/pk1"], b"short")

    def test_a_marker_of_the_mv_harness_is_not_guessed_at(self):
        phone = self.phone()
        phone.files[f"{self.DLC}/{device.LENT}"] = (self.HOME + "\n").encode()
        phone.files[f"{self.DLC}/pk1"] = b"whatever"
        with self.assertRaises(device.LendError):
            phone.restore_lent("/sdcard/Android/data/app/files")
        self.assertEqual(phone.files[f"{self.DLC}/pk1"], b"whatever")


class FakeClock:
    """The time `visualqa.drive` and `screen.wait_for` read, one that only the script's own waits move."""
    def __init__(self):
        self.now = 0.0

    def monotonic(self):
        return self.now

    def sleep(self, seconds):
        self.now += seconds


class FakeTitle:
    """A title's match menus as a phone's screen reads them, for `visualqa.drive`: the lobby loads, the
    team menu opens at `team_at` and the title is frozen until `thaw_at` (the first-visit hold: the picture does
    not change, the presses are kept and made when it ends). An A on the team menu opens the class menu, or the
    dialog (the END GAME? dialog, or another screen: the entry the cursor is on) when the cursor stands on a wrong
    entry (`cursor_on_end_game`); an A in the dialog closes it (back to the team menu); an A on the class menu starts
    the match. The default texts are made up from what the K56's frames showed (a menu's words, in the order the
    recognition reads them); `texts` are what a phone's screen read, per title: no frame of a game is kept here."""
    TEXT = {
        "loading": "INTEL Waiting for other players Team Deathmatch",
        "team": "CHOOSE TEAM SPETSNAZ DELTA AUTO ASSIGN END GAME DOME Friends Back",
        "class": "CHOOSE CLASS GRENADIER FIRST RECON OVERWATCH SCOUT SNIPER RIOT CONTROL Spetsnaz Friends Back",
        "dialog": "CHOOSE TEAM SPETSNAZ DELTA END GAME? YES NO",
        "match": "Delta Force 20 TIC 99",
    }

    def __init__(self, clock, team_at, thaw_at, cursor_on_end_game=False, texts=None, first="team"):
        # `first` is the menu the match opens on: "team", or "class" for a title that has no team menu.
        self.clock, self.team_at, self.thaw_at, self.first = clock, team_at, thaw_at, first
        self.cursor_on_end_game = cursor_on_end_game
        self.TEXT = texts or FakeTitle.TEXT
        self.stage, self.queue, self.lines, self.stick_in_menu = "loading", 0, [], False

    def live(self, game, line):
        self.lines.append((self.clock.now, line))
        if line == "0:a":
            self.queue += 1
        elif "ly+" in line and self.stage != "match":
            self.stick_in_menu = True

    def text(self, device=None, folder=None):
        now = self.clock.now
        if self.stage == "loading" and now >= self.team_at:
            self.stage = self.first
        if now >= self.thaw_at:
            while self.queue and self.stage != "loading":
                self.queue -= 1
                if self.stage == self.first:
                    self.stage = "dialog" if self.cursor_on_end_game else ("class" if self.first == "team" else "match")
                elif self.stage == "dialog":
                    self.stage = self.first
                elif self.stage == "class":
                    self.stage = "match"
        return self.TEXT[self.stage]


class MatchMenuTests:
    """The step logic of a scenario whose team and class menus are steps (`scenarios._match_menus`), against the
    screens its title shows, with no phone. A title's class sets what its screens read as (`TEXTS`, and the reads
    of the Flip 2 probe runs of 3 December 2026 in `TEAM_READS`, `CLASS_READS` and `MATCH_READS`, the recognition's
    noise included: the phrases of the steps are checked against every one of them)."""
    SCENARIO = "mw3-bots"
    TEXTS = None
    MADE = ("team select", "class select", "in the match", "six bots")
    BOTS = True
    TEAM = "choose team"          # what the first menu's last read says when it was never left
    FIRST = "team"                # the menu the match opens on ("class": the title has no team menu)
    STEP, FAIL = "team select", "never left team select"
    PRESSES = 2                   # an A at each menu
    TEAM_READS = CLASS_READS = MATCH_READS = ()

    def title(self, clock, **arguments):
        return FakeTitle(clock, texts=self.TEXTS, first=self.FIRST, **arguments)

    def drive(self, title, clock):
        from unittest import mock

        class Run:
            plays = []

        stopped, made, started = [], [], []
        with mock.patch.object(screen, "read", title.text), mock.patch.object(screen, "time", clock), \
                mock.patch.object(visualqa, "time", clock):
            visualqa.drive(scenarios.named(self.SCENARIO), title, Run(), stopped, made, started)
        return stopped, made

    def presses(self, title):
        return [at for at, line in title.lines if line == "0:a"]

    def test_a_fast_phone_presses_once_at_each_menu_and_walks_in_the_match(self):
        clock = FakeClock()
        title = self.title(clock, team_at=5.0, thaw_at=0.0)
        stopped, made = self.drive(title, clock)
        self.assertEqual(stopped, [])
        self.assertEqual(made, list(self.MADE))
        self.assertEqual(len(self.presses(title)), self.PRESSES)
        self.assertFalse(title.stick_in_menu)
        self.assertEqual(title.stage, "match")

    def test_a_press_in_the_first_visit_hold_is_not_made_again_and_the_walk_waits_for_the_match(self):
        # The A12 run: the team menu is up at 58 s and the title frozen for 15 s.
        clock = FakeClock()
        title = self.title(clock, team_at=58.0, thaw_at=73.0)
        stopped, made = self.drive(title, clock)
        self.assertEqual(stopped, [])
        self.assertEqual(len(self.presses(title)), self.PRESSES)
        walked = [at for at, line in title.lines if "ly+" in line]
        self.assertTrue(walked and min(walked) >= 73.0)
        self.assertFalse(title.stick_in_menu)
        bots = [at for at, line in title.lines if line == "!bots 6"]
        if self.BOTS:
            # The six bots come 36 s after the walk, as the fixed script had them 36 s after its play.
            self.assertEqual(len(bots), 1)
            self.assertAlmostEqual(bots[0] - min(walked), 36.0, delta=2.0)
        else:
            self.assertEqual(bots, [])

    def test_a_15_s_hold_that_ends_while_the_press_is_waited_on_presses_once_per_menu(self):
        clock = FakeClock()
        title = self.title(clock, team_at=20.0, thaw_at=35.0)
        stopped, made = self.drive(title, clock)
        self.assertEqual(stopped, [])
        self.assertEqual(title.stage, "match")
        self.assertEqual(len(self.presses(title)), self.PRESSES)
        self.assertFalse(title.stick_in_menu)

    def test_a_hold_longer_than_a_wait_presses_again_and_still_ends_in_the_match(self):
        clock = FakeClock()
        title = self.title(clock, team_at=5.0, thaw_at=50.0)
        stopped, made = self.drive(title, clock)
        self.assertEqual(stopped, [])
        self.assertEqual(title.stage, "match")
        # The second press was taken by the class menu: the class step found the match and pressed nothing.
        self.assertEqual(len(self.presses(title)), 2)
        self.assertFalse(title.stick_in_menu)

    def test_a_cursor_on_a_wrong_entry_is_a_named_failure_and_no_stick_is_ever_sent(self):
        # The A11 / A12 runs of mw3-bots: the A opens the END GAME? dialog.
        clock = FakeClock()
        title = self.title(clock, team_at=58.0, thaw_at=73.0, cursor_on_end_game=True)
        stopped, made = self.drive(title, clock)
        self.assertEqual(len(stopped), 1)
        name, wanted, timeout, text = stopped[0]
        self.assertEqual(name, self.FAIL)
        # The second press closed the dialog (an A on NO): the team menu is what the screen read last.
        self.assertIn(self.TEAM, text)
        # At most two presses in all, and nothing else was written: the walk's stick never moved the menu.
        self.assertEqual(len(self.presses(title)), 2)
        self.assertFalse(any("ly+" in line for _, line in title.lines))
        self.assertEqual(made, [self.STEP])

    def test_a_team_menu_that_never_opens_fails_as_the_step_that_waits_for_it(self):
        clock = FakeClock()
        title = self.title(clock, team_at=1e9, thaw_at=0.0)
        stopped, made = self.drive(title, clock)
        self.assertEqual(len(stopped), 1)
        self.assertEqual(stopped[0][0], self.STEP)
        self.assertEqual(title.lines, [])

    def test_one_garbled_read_of_the_team_menu_is_not_the_menu_being_gone(self):
        # Two of six Thor runs of mw3-bots (mb-f1, mb-f3): one read of the team menu without its words took the
        # screen for a past one, nothing was pressed, and the walk's stick moved the cursor in the menu for 20 s.
        clock = FakeClock()

        class Garbled(FakeTitle):
            reads_of_team = 0

            def text(self, device=None, folder=None):
                text = super().text(device, folder)
                if self.stage == self.first:
                    self.reads_of_team += 1
                    if self.reads_of_team == 2:      # the read right after the wait saw the menu
                        return "menu"
                return text

        title = Garbled(clock, team_at=5.0, thaw_at=0.0, texts=self.TEXTS, first=self.FIRST)
        stopped, made = self.drive(title, clock)
        self.assertEqual(stopped, [])
        self.assertEqual(made, list(self.MADE))
        self.assertEqual(len(self.presses(title)), self.PRESSES)
        self.assertFalse(title.stick_in_menu)

    def test_a_menu_that_four_reads_lost_and_the_next_shows_is_pressed(self):
        # m3o5 (Flip 2, 21 December 2026): the wait saw CHOOSE TEAM, the four reads after it did not (the menu was up
        # the whole time, the recording shows it), the fifth did, and the script stopped at "never left team select"
        # without one press: 272 s of the team menu.
        clock = FakeClock()

        class Lost(FakeTitle):
            reads_of_menu = 0

            def text(self, device=None, folder=None):
                text = super().text(device, folder)
                if self.stage == self.first:
                    self.reads_of_menu += 1
                    if 2 <= self.reads_of_menu <= 5:
                        return "menu"
                return text

        title = Lost(clock, team_at=5.0, thaw_at=0.0, texts=self.TEXTS, first=self.FIRST)
        stopped, made = self.drive(title, clock)
        self.assertEqual(stopped, [])
        self.assertEqual(made, list(self.MADE))
        self.assertEqual(len(self.presses(title)), self.PRESSES)
        self.assertFalse(title.stick_in_menu)

    def losing(self, clock, menu, count, since=2):
        """A title whose `menu` stays up while the recognition loses its words: `count` reads of it in a row from its
        read number `since` say only "menu" (None: every read from then on)."""
        class Lost(FakeTitle):
            reads_of_menu = 0

            def text(self, device=None, folder=None):
                text = super().text(device, folder)
                if self.stage == menu:
                    self.reads_of_menu += 1
                    if self.reads_of_menu >= since and (count is None or self.reads_of_menu < since + count):
                        return "menu"
                return text

        return Lost(clock, team_at=5.0, thaw_at=0.0, texts=self.TEXTS, first=self.FIRST)

    def test_a_menu_that_five_or_eight_reads_lost_is_pressed_when_it_is_read_again(self):
        # The first menu is up the whole time; the wait reads it, then 5 or 8 reads in a row do not. With 5 the run
        # stopped at the class menu's step without a press (the title with no team menu walked in its class menu);
        # with 8 both menus were listed as passed without a press and the walk was written into the menu, with no
        # stop: a run that never played would have been judged as play.
        for count in (5, 8):
            with self.subTest(lost=count):
                clock = FakeClock()
                title = self.losing(clock, self.FIRST, count)
                stopped, made = self.drive(title, clock)
                self.assertFalse(title.stick_in_menu)
                self.assertEqual(stopped, [])
                self.assertEqual(made, list(self.MADE))
                self.assertEqual(len(self.presses(title)), self.PRESSES)
                self.assertEqual(title.stage, "match")

    def test_a_menu_that_no_later_read_shows_stops_the_run_by_name_and_nothing_is_sent(self):
        # The same menu, and no read after the wait's shows its words: nothing says it is gone, so the run stops
        # at its step with what was read last. It is never walked in, and it is not a pass.
        clock = FakeClock()
        title = self.losing(clock, self.FIRST, None)
        stopped, made = self.drive(title, clock)
        self.assertFalse(title.stick_in_menu)
        self.assertEqual([name for name, *_ in stopped], [self.FAIL])
        self.assertEqual(stopped[0][3], "menu")
        self.assertEqual(title.lines, [])
        self.assertEqual(made, [])
        self.assertEqual(title.stage, self.FIRST)

    def test_the_press_of_one_menu_does_not_pass_the_next_that_no_read_shows(self):
        # The class menu opens (the team menu's press took it) and its words are lost on every read but the first:
        # the one press made was the team menu's, so the class menu is not taken for gone, and there is no walk.
        clock = FakeClock()
        title = self.losing(clock, "class", None)
        stopped, made = self.drive(title, clock)
        self.assertFalse(title.stick_in_menu)
        self.assertEqual([name for name, *_ in stopped], ["never left class select"])
        self.assertEqual(len(self.presses(title)), self.PRESSES - 1)
        self.assertEqual(made, list(self.MADE[:self.PRESSES - 1]))
        self.assertEqual(title.stage, "class")

    def test_a_title_that_takes_no_press_is_stopped_at_a_menu_and_never_walked_in(self):
        clock = FakeClock()

        class Frozen(FakeTitle):
            """The team menu stays up (the hold never ends: no press is made) and its words are read on one read
            in seven, the worst the recording of m3o5 had (six frames in a row lost, a second apart)."""
            reads_of_menu = 0

            def text(self, device=None, folder=None):
                text = super().text(device, folder)
                if self.stage == self.first:
                    self.reads_of_menu += 1
                    if self.reads_of_menu % 7 != 1:
                        return "menu"
                return text

        title = Frozen(clock, team_at=5.0, thaw_at=1e9, texts=self.TEXTS, first=self.FIRST)
        stopped, made = self.drive(title, clock)
        if self.FIRST == "class":
            # The title's one menu is the match's last. After its own press three reads in a row without its words
            # pass it, so the steps do not stop the run and the walk is written into the menu. What fails the run
            # is the check after it: the pictures of that "play" read as the menu, and the fault names the step.
            self.assertEqual(stopped, [])
            self.assertTrue(title.stick_in_menu)
            found = self.read_after([title.text() for _ in range(visualqa.MENU_PICTURES)])
            self.assertEqual([(finding.check, finding.severity) for finding in found], [("menu", detectors.FAIL)])
            self.assertIn('"class select"', found[0].text)
            return
        # The team menu's press is taken for made when three reads in a row lose the menu; the class menu is then
        # never read while the team menu is, so the run stops there and the walk is not written.
        self.assertFalse(title.stick_in_menu)
        self.assertEqual([name for name, *_ in stopped], ["never left class select"])
        self.assertEqual(title.stage, "team")
        self.assertNotIn("in the match", made)

    def read_after(self, texts):
        """The faults of the check after a run (`visualqa.menu_in_play`) for pictures of its play, 17 s apart,
        that read as these texts."""
        from unittest import mock

        texts = list(texts)
        with tempfile.TemporaryDirectory() as folder, mock.patch.object(screen, "words_of", lambda picture: texts.pop(0)):
            pictures = [(70.0 + 17.0 * index, scene()) for index in range(len(texts))]
            return visualqa.menu_in_play(pictures, visualqa.menus_of(scenarios.named(self.SCENARIO)), folder)[0]

    def test_a_last_menu_that_takes_no_press_is_walked_in_and_fails_the_run_after_it(self):
        clock = FakeClock()

        class Stuck(FakeTitle):
            """The class menu, the match's last, takes no press and stays up; its words are read on one read in
            seven (m3o5's worst), so the three reads after its press lose it."""
            reads_of_menu = 0

            def text(self, device=None, folder=None):
                text = super().text(device, folder)
                if self.stage == "match":
                    self.stage, text = "class", self.TEXT["class"]
                if self.stage == "class":
                    self.reads_of_menu += 1
                    if self.reads_of_menu % 7 != 1:
                        return "menu"
                return text

        title = Stuck(clock, team_at=5.0, thaw_at=0.0, texts=self.TEXTS, first=self.FIRST)
        stopped, made = self.drive(title, clock)
        # Not stopped by the steps: the menu's own press was made and three reads lost its words.
        self.assertEqual(stopped, [])
        self.assertIn("in the match", made)
        self.assertTrue(title.stick_in_menu)
        # The run's pictures are read afterwards, ten of them: the menu's words come back in one or two.
        found = self.read_after([title.text() for _ in range(visualqa.MENU_PICTURES)])
        self.assertEqual([(finding.check, finding.severity) for finding in found], [("menu", detectors.FAIL)])
        self.assertIn('"class select"', found[0].text)

    def test_what_a_match_reads_as_is_no_menu_after_the_run_and_what_a_menu_reads_as_is(self):
        match = self.MATCH_READS or ((self.TEXTS or FakeTitle.TEXT)["match"],)
        self.assertEqual(self.read_after(match), [])
        texts = self.TEXTS or FakeTitle.TEXT
        menus = {"class select": self.CLASS_READS or (texts["class"],)}
        if self.FIRST == "team":
            menus["team select"] = self.TEAM_READS or (texts["team"],)
        for name, reads in menus.items():
            # Each read of a menu alone among a match's reads fails the run, by the menu's step.
            for text in reads:
                found = self.read_after((*match[:3], text, *match[:3]))
                self.assertEqual([finding.severity for finding in found], [detectors.FAIL], text)
                self.assertIn(f'"{name}"', found[0].text, text)

    def test_a_second_press_does_not_pass_the_next_menu_while_the_first_is_still_read(self):
        if self.FIRST == "class":
            self.skipTest("the title has one menu")
        clock = FakeClock()

        class Held(FakeTitle):
            """The team menu stays up and takes no press. One read in three shows it, so its first press is never
            taken for made (no three lost reads in a row); the three reads after the second press lose it."""
            reads_of_menu = lost_after_second = 0

            def text(self, device=None, folder=None):
                text = super().text(device, folder)
                if self.stage != self.first:
                    return text
                if len(self.lines) == 2 and self.lost_after_second < 3:
                    self.lost_after_second += 1
                    return "menu"
                self.reads_of_menu += 1
                return text if self.reads_of_menu % 3 == 1 else "menu"

        title = Held(clock, team_at=5.0, thaw_at=1e9, texts=self.TEXTS, first=self.FIRST)
        stopped, made = self.drive(title, clock)
        # Two presses went to the team menu, so one could have been kept for the class menu. The class step's reads
        # show the team menu again, so no press took the class menu: the run stops there and does not walk.
        self.assertEqual(len(self.presses(title)), 2)
        self.assertFalse(title.stick_in_menu)
        self.assertEqual([name for name, *_ in stopped], ["never left class select"])
        self.assertNotIn("in the match", made)

    def test_a_menu_that_is_really_gone_is_listed_as_passed_without_a_press(self):
        clock = FakeClock()

        class Goes(FakeTitle):
            """The first menu is seen once (by the wait) and is gone on every read after: the title moved on by itself."""
            seen = False

            def text(self, device=None, folder=None):
                if self.seen:
                    self.stage = ("class" if self.first == "team" else "match") if self.stage in (self.first, "loading") \
                        else self.stage
                text = super().text(device, folder)
                if self.stage == self.first:
                    self.seen = True
                return text

        title = Goes(clock, team_at=5.0, thaw_at=0.0, texts=self.TEXTS, first=self.FIRST)
        stopped, made = self.drive(title, clock)
        if self.FIRST == "class":
            # A match's last menu has no menu after it, and nothing the run reads says "the match" (its screen reads
            # as noise, the log's lines do not tell a menu from play). Gone with no press of the run's, it reads the
            # same as a menu whose words are lost: the run stops at its step and does not walk.
            self.assertEqual([name for name, *_ in stopped], [self.FAIL])
            self.assertEqual(title.lines, [])
            return
        self.assertEqual(stopped, [])
        self.assertEqual(made, [f"{self.STEP} (passed without a press)", *self.MADE[1:]])
        self.assertEqual(len(self.presses(title)), self.PRESSES - 1)

    def test_the_menus_phrases_hold_for_every_read_the_phone_had(self):
        menus = [step for step in scenarios.named(self.SCENARIO).steps if step.only_if]
        team, klass = menus if len(menus) == 2 else (None, menus[0])
        for text in self.TEAM_READS:
            self.assertTrue(screen.shows(text, team.wait), text)
            self.assertTrue(screen.shows(text, team.only_if), text)
            self.assertFalse(screen.shows(text, team.passed), text)
            self.assertFalse(screen.shows(text, klass.only_if), text)
        for text in self.CLASS_READS:
            self.assertTrue(screen.shows(text, klass.only_if), text)
            self.assertTrue(screen.shows(text, klass.wait), text)
            self.assertFalse(screen.shows(text, klass.passed), text)
            if team:
                self.assertTrue(screen.shows(text, team.passed), text)
                self.assertFalse(screen.shows(text, team.only_if), text)
        for text in self.MATCH_READS:
            # No read of the match is taken for a menu, and every one is a menu that is left.
            self.assertFalse(screen.shows(text, klass.only_if), text)
            self.assertTrue(screen.shows(text, klass.passed), text)
            if team:
                self.assertFalse(screen.shows(text, team.only_if), text)
                self.assertTrue(screen.shows(text, team.passed), text)

    def test_play_begins_at_the_second_the_game_read_the_match_walk(self):
        scenario = scenarios.named(self.SCENARIO)
        # The live scripts are written in the order of the steps that send one.
        sends = [step.name for step in scenario.steps if step.send]
        seconds = (55.43, 59.91, 78.5, 99.1)
        text = "\n".join(f"  {at} [i] input: live at {at} s: x" for at in seconds)
        self.assertEqual(visualqa.matched_at(scenario, sends, text), seconds[sends.index("in the match")])
        self.assertIsNone(visualqa.matched_at(scenario, sends, ""))
        self.assertIsNone(visualqa.matched_at(scenarios.named("mw3-survival"), [], text))

    def test_play_begins_at_the_log_time_when_the_scripts_clock_started_late(self):
        # bo3-bots on the Thor (4 December 2026): the title's input clock started 14.58 s after the log's, so
        # `input: live at 90.90 s` was written at 105.478 s of the run, after the first world frame at 94.849 s.
        scenario = scenarios.named("bo3-bots")
        sends = ["main menu", "Play Local", "Choose Class"]
        lines = [(19.167, 4.59), (24.047, 9.47), (105.478, 90.90)]
        text = "\n".join(f"  {at:.3f} [i] input: live at {on:.2f} s: x" for at, on in lines)
        self.assertEqual(visualqa.matched_at(scenario, sends, text), 105.478)
        # Not the second the line says: that is before the world frame, and the intro's standstill was judged as play.
        self.assertGreater(visualqa.matched_at(scenario, sends, text), 94.849)

    def test_the_scenario_has_no_walk_by_the_clock_and_its_menus_are_steps(self):
        scenario = scenarios.named(self.SCENARIO)
        self.assertNotIn("ly+", scenario.input_script())
        clocked = [float(entry.split(":")[0]) for entry in scenario.input_script().split(",") if entry]
        # By the clock only what comes before the match loads (the title, the lobby, Start Game).
        self.assertLess(max(clocked, default=0.0), 56.0)
        self.assertIn("ly+", scenario.step_script())
        self.assertNotIn("bots", scenario.console)
        self.assertEqual("six bots" in [step.name for step in scenario.steps], self.BOTS)


class Mw3MatchMenus(MatchMenuTests, unittest.TestCase):
    """mw3-bots, the first scenario made so: the texts are the K56's, made up from its frames."""


class GhostsMatchMenus(MatchMenuTests, unittest.TestCase):
    """ghosts-bots on the Flip 2 (probe run pg1, 3 December 2026): A on Auto-Assign, then on the first loadout; the
    bots are in the match from its start. The lobby's text stands for the wrong entry (Back): modelled, not read."""
    SCENARIO = "ghosts-bots"
    MADE = ("team select", "class select", "in the match")
    BOTS = False
    TEAM = "change team"
    TEXTS = {
        "loading": "menu team prison bre l want more control of your killstreak helicopter hop into the cockpit of an "
                   "aas 72x as a helo pilot",
        "team": "1 change team auto assign ghosts federation spectator back menu team deathmatch gain points by "
                "eliminating enemy players fir 3c czarn 75 dinu prison break",
        "class": "1 change loadout loadout 1 loadout 2 loadout 3 loadout 4 loadout 5 loadout 6 back primary menu sa 805 "
                 "m9a1 secondary lethal perks tactical assault strike package",
        "dialog": "menu 1 local play start match game setup create a soldier flip2 6416 disciplined friendly bots bot "
                  "difficulty enemy bots bot difficulty i start the match prison break team deathmatch back match "
                  "summary regular regular friends o",
        "match": "fu ded losing 100 score d aa sa 805 custom",
    }
    TEAM_READS = (
        "1 change team auto assign ghosts federation spectator back menu team deathmatch gain points by eliminating enemy players first team to 75 wins prison break",
        "1 change team auto assign ghosts federation spectator back menu team deathmatch rprujnr 3 by elirninacirjg err rny pl 1 fir 3c czarn cru 75 ding prison break",
        "1 change team auto assign ghosts federation spectator back menu plo team deathmatch gain prujrj 3 by elirnifl tinr j fir 3c czarn 75 dinu prison break",
    )
    CLASS_READS = (
        "1 change loadout loadout 1 loadout 2 loadout 3 loadout 4 loadout 5 loadout 6 back menu sa 805 m9a1 secondary lethal perks tactical assault strike package",
        "1 change loadout loadout 1 loadout 2 loadout 3 loadout 4 loadout 5 loadout 6 back primary menu sa 805 m9a1 secondary lethal perks tactical assault strike package",
    )
    MATCH_READS = (
        "fu ded losing 100 score d aa sa 805 custom", "100 score d raccta aa g e l losing", "racca 100 1 score el i team deathmatch",
        "", "menu", "ygnus xi tactical kr ife 0 03 s fp6 menu killcam respawn",
        "ur n aiiuface marathon ouickdraw extra tactical fully loaded", "menu kaijuface 2nd", "kai uface core ere",
        "ghudson yee haw 0 03 s ameli killed menu killcam respawn", "kaijuface yenu 0 0 2 b ciei losing",
        "lopez 20 20 1 2 killed by vepr 11 menu killcam respawn",
        "kaijuface marathona quickdraw extra tactica fully loaded 1 2 1 losing a ieb",
        "menu gvkaijuface reload 1 10 team deathmatch",
    )


class AwMatchMenus(MatchMenuTests, unittest.TestCase):
    """aw-match on the Flip 2 (probe run pa1): the team menu stood 38 s on screen. The lobby's text stands for the
    wrong entry (Back): modelled, not read."""
    SCENARIO = "aw-match"
    MADE = ("team select", "class select", "in the match")
    BOTS = False
    TEAM = "change team"
    TEXTS = {
        "loading": "menu a mot aitin team deathmatch crouch with the exo shield to cover your feet and get maximum protection",
        "team": "change team auto assi n sentinel atlas spectator team deathmatch gain points by eliminating enemy "
                "players first team to 75 points wins riot menu o friends",
        "class": "change loadout custom 2 custom 3 custom custom 5 custom 6 custom 7 custom 8 custom 9 custom 10 balanced "
                 "run and gun sniper support heavy asmi attachments foregrip advanced rifting red dot sight combat knife "
                 "attachments no attachments available wildcard i prinry gunfighter lightweight danger close cold "
                 "blooded perk 3 toughness exo ability exo stirn launcher semtex wildcard 3 menu scorestreak i uav",
        "dialog": "system link start game game setup create a class operator retreat team deathmatch menu select team "
                  "recommended max players 12 options summary flip2 friends back",
        "match": "tied menu asmi custom auto 45",
    }
    TEAM_READS = (
        "change team auto assi n sentinel atlas spectator team deathmatch gain points by eliminating enemy players first team to 75 points wins riot menu o friends",
        "change team auto assi n sentinel atlas spectator team deathmatch gain points by eliminating enemy players first team to 75 points wins riot ii o friends menu o",
        "change team auto assi n sentinel atlas spectator team deathmatch gain points by eliminating enemy players first team to 75 points wins riot friends menu back",
    )
    CLASS_READS = (TEXTS["class"],)
    MATCH_READS = (
        "tied menu asmi custom auto 45", "team deathmatch menu 45", "9 16 team deathmatch menu 45 nit", "tied menu 45 illii",
        "menu alibiij o tied 110 45", "8 56 team deathmatch menu 45", "tied ill 45", "8 29 tied me 45", "", "eer", "menu",
    )


class Mw2MatchMenus(MatchMenuTests, unittest.TestCase):
    """mw2-bots on the Flip 2 (probe run pm1): the recognition loses CHOOSE TEAM in some reads and garbles AUTO ASSIGN
    in others, never both. The END GAME? dialog of the wrong entry is modelled on Modern Warfare 3's: not read."""
    SCENARIO = "mw2-bots"
    TEAM = "auto assign"
    TEXTS = {
        "loading": "menu",
        "team": "menu choose team opfor tf 141 auto assign end game r ust back o",
        "class": "menu choose class grenadier 1 first recon overwatch scout sniper riot control back grenadier famas spas 12 "
                 "frag scavenger pro extra mags stun grenade x2 stopping power pro extra damage vs vehicles commando pro "
                 "no falling damage copycat",
        "dialog": "CHOOSE TEAM OPFOR TF 141 END GAME? YES NO",
        "match": "opfoc",
    }
    TEAM_READS = (
        "choose opfor muto mssign end game", "menu choose team opfor tf 141 auto assign end game r ust back o",
        "menu choose team opfor tf 141 auto assign end game back r ust 73", "choose n uto mssign end game",
        "choose team opfor tf 141 auto assign end game back o menu r ust",
    )
    CLASS_READS = (TEXTS["class"],)
    MATCH_READS = (
        "opfoc", "menu tie", "menu ft ib", "menu 8 55 tie", "menu", "menu tea m", "heo 4 g 36",
        "menu bot pike connected bot onyx connect f bot nettle connected bot marrow connected 8 28 tie", "menu losing",
        "menu ili 7 32 orjz ibo", "menu kill cam 0 00 4 respawn killed by col d bl ooded pro scrambler pt bling 1 20", "",
    )


class Cod4MatchMenus(MatchMenuTests, unittest.TestCase):
    """cod4-bots on the Flip 2 (probe run pc1). Never at the team menu does the recognition read both CHOOSE TEAM
    and AUTO ASSIGN wrongly; the class menu's perks (STOPPING POWER, MARTYRDOM) come back on a death screen of the
    match, so they are not a phrase. The wrong entry's dialog is modelled on Modern Warfare 3's: not read."""
    SCENARIO = "cod4-bots"
    TEAM = "opfor marines"
    TEXTS = {
        "loading": "",
        "team": "choose team opfor marines auto assign end game back menu sh",
        "class": "menu choose class ghost survivalist pointman marksman warfighter close quarters overwatch defender "
                 "sharpshooter accuracy damage fire rate back m16a4 grenade launcher no attachment grenade launcher "
                 "grenade launcher attachment stopping power increased bullet damage martyrdom drop a live grenade when "
                 "killed frag flashxl",
        "dialog": "CHOOSE TEAM OPFOR MARINES END GAME? YES NO",
        "match": "menu se s tied 0 0",
    }
    TEAM_READS = (
        "choose team opfor marines auto assign end game back menu sh", "choose team opfor marines end game back menu ash",
        "choose team opfor marines auto assiqn end game back menu ash", "choose team opfor marines auto assian end game back menu ash",
    )
    CLASS_READS = (TEXTS["class"],)
    MATCH_READS = (
        "l menu", "y menuy k 60", "menu se s tied 0 0", "menu efrur yyrerj", "menu ne bot umber 8 37", "jesper",
        "menu sw w 110 8 06 opping power martyrdom 60", "menu se s", "menu n ne e 110 se 8 30", "",
    )


class Bo1MatchMenus(MatchMenuTests, unittest.TestCase):
    """bo1-bots on the Flip 2 (probe run pb1): the multiplayer opens on CHOOSE CLASS and has no team menu; it stood
    50 s on screen, and the match's own screens read almost nothing. A wrong entry's screen is modelled as the menu
    staying (what it opens was not read)."""
    SCENARIO = "bo1-bots"
    MADE = ("class select", "in the match")
    BOTS = False
    FIRST = "class"
    STEP, FAIL = "class select", "never left class select"
    PRESSES = 1
    TEAM = "custom 1 custom 2"
    TEXTS = {
        "loading": "nuretovvn team deathmatch menu",
        "class": "menu choose class o custom 1 custom 2 custom 3 custom 4 custom 5 smg cqb assault lmg snt er b back frag "
                 "lightweight pro mp5k willy pete hardened pro select equipment tactical mask pro",
        "dialog": "menu choose class o custom 1 custom 2 custom 3 custom 4 custom 5 edit class back",
        "match": "menu wt rrm cm e delivcrv 8 12 r erl 600",
    }
    CLASS_READS = (
        "menu choose class custom 1 custom 2 custom 3 custom 4 custom 5 smg cqb assault lmg snt er 1b back frag 4 lightweight pro mp5k willy pete hardened pro s select equipment tactical mask pro",
        "menu choose class o custom 1 custom 2 custom 3 custom 4 custom 5 smg cqb assault lmg snwer b back frag lightweight pro mp5k willy pete hardened pro select equipment tactical mask pro",
        "choose class o custom 1 custom 2 custom 3 custom 4 custom 5 smg cqb assault lmg sniper b back frag lightweight pro mp5k willy pete hardened pro menu select equipment tactical mask pro",
        "menu choose class 0 custom 1 custom 2 custom 3 custom 4 custom 5 smg cqb assault lmg sniper b back frag 4 lightweight pro mp5k willy pete hardened pro s select equipment tactical mask pro",
    )
    MATCH_READS = (
        "ooe none", "", "menu", "menu wt rrm cm e delivcrv 8 12 r erl 600",
        "menu o oo o shotguns are only effective at short range hardline harde tactical m49k x espawn dmroche",
        "menu 3arc daa an g5c46 jrfi 900", "900", "726 menu preys a to 1000 900", "7 16 tied 1000",
    )


class WawMatchMenus(MatchMenuTests, unittest.TestCase):
    """waw-bots on the Flip 2 (probe run pw1): CHANGE TEAM (not CHOOSE TEAM), and the class menu's perks (FIREWORKS,
    MARTYRDOM, ORDNANCE TRAINING) are still in the read of the frame after it, so they are not phrases. The END GAME?
    dialog of the wrong entry is modelled on Modern Warfare 3's: not read."""
    SCENARIO = "waw-bots"
    TEAM = "wehrmacht red army"
    TEXTS = {
        "loading": "u game set60g team o eathmatch dome",
        "team": "menu change team wehrmacht red army auto assign end game back dome team deathmatch",
        "class": "choose class demolitionist infiltrator specialist pointman infantryman veteran avenger enforcer guardian "
                 "marksman primary weapon attributes accuracy damage range f fire rate mobility back rifle grenade no 74 st "
                 "attachm ent menu mi garand walther p38 tabun gas weapon attachment fireworks higher explosive weapon "
                 "damage martyrdom drop a live grenade when killed ordnance training decreases the reload",
        "dialog": "CHANGE TEAM WEHRMACHT RED ARMY END GAME? YES NO",
        "match": "s nw menu tied o o e d army fireworks martyrdom rd ance training cerzne l 9 54",
    }
    TEAM_READS = ("menu change team wehrmacht red army auto assign end game back dome team deathmatch",)
    CLASS_READS = (TEXTS["class"],)
    MATCH_READS = (
        "s nw menu tied o o e d army fireworks martyrdom rd ance training cerzne l 9 54", "menu", "menu sw w", "menu 9 24",
        "", "n ne e menu se 9 07", "menu e s sw w tied o o 9 03", "10 8 52", "w nw n menu ne bot tundra 130 10 8 41",
        "w nw n ne 130 10 menu 8 33", "menu se s sw w bot sable bot umber 130 20 8 24", "menu 621 bo vesper bot wren 140 30",
        "s menu sw w nw bot wren 150 30 bot vespe 8 08",
        "menu llcam respawn urrj j r special grenades x 3 as mask steady aim o oo o water cooler",
    )


def recording_of(folder, pictures, name="recording.avi"):
    """A recording of these pictures, a second each, as a file (the check after a run reads its frames from one)."""
    path = Path(folder) / name
    writer = cv2.VideoWriter(str(path), cv2.VideoWriter_fourcc(*"MJPG"), 1.0, (WIDTH, HEIGHT))
    for picture in pictures:
        writer.write(picture)
    writer.release()
    return path


class MenuInPlay(unittest.TestCase):
    """The check after a run on its recording (`visualqa.examine` with a scenario's menus): frames of the judged
    play are read for the menus' words. The recordings are drawn here, a frame a second: a flat bright picture
    stands for a menu and a textured one for play, and the recognition is a reader that tells them by that."""
    SCENARIO = "mw3-bots"
    MENU = "CHOOSE TEAM SPETSNAZ DELTA AUTO ASSIGN END GAME"
    PLAY = "Delta Force 20 TIC 99"

    def setUp(self):
        from unittest import mock

        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.read = []
        quiet = mock.patch.object(visualqa, "say", lambda text: None)
        quiet.start()
        self.addCleanup(quiet.stop)

    def words(self, picture):
        """The reader: the menu's words for a bright flat frame, a match's for any other."""
        self.read.append(Path(picture).name)
        return self.MENU if cv2.imread(str(picture)).mean() > 200 else self.PLAY

    def examined(self, pictures, reader=None, menus=None, **arguments):
        from unittest import mock

        recording = recording_of(self.folder.name, pictures)
        out = Path(self.folder.name) / "out"
        with mock.patch.object(screen, "words_of", reader or self.words):
            menus = visualqa.menus_of(scenarios.named(self.SCENARIO)) if menus is None else menus
            report = visualqa.examine([(recording, 0.0)], out, menus=menus, **arguments)
        return report, visualqa.write_report(report, out, "flip/mw3-bots")

    @staticmethod
    def menu_then_play(menu, play):
        return [np.full((HEIGHT, WIDTH, 3), 235, np.uint8)] * menu + drifting(play)

    @staticmethod
    def faults(report):
        return [finding for finding in report["findings"] if finding["check"] == "menu"]

    def test_a_menu_read_in_the_play_fails_the_run_by_the_step_and_the_second_and_keeps_the_picture(self):
        # The menu never left: the play judged from 30 s on is the menu.
        report, text = self.examined(self.menu_then_play(120, 0), play_from=30.0)
        (fault,) = self.faults(report)
        self.assertEqual(report["verdict"], "FAIL")
        self.assertEqual(fault["severity"], detectors.FAIL)
        self.assertIn('the step "team select"', fault["text"])
        # The recording's last frame is at 118 s. The first of the ten pictures of 88 s of play, each in the middle
        # of its 8.8 s, is wanted at 34.4 s: the frame of 35 s.
        self.assertEqual(fault["seconds"], 35.0)
        self.assertIn("in 10 of the 10 pictures", fault["text"])
        self.assertEqual(fault["count"], 10)
        self.assertTrue(Path(fault["picture"]).is_file())
        self.assertIn("menu", text)
        self.assertIn(fault["picture"], text)

    def test_the_same_recording_passes_when_its_menu_ends_before_the_play(self):
        # 30 s of the menu, then the match: the menu's frames are before the play and are not read.
        report, text = self.examined(self.menu_then_play(30, 90), play_from=30.0)
        self.assertEqual(self.faults(report), [])
        self.assertEqual(len(self.read), visualqa.MENU_PICTURES)
        self.assertEqual(report["menus"], "10 of 10 pictures of the play (35 s to 114 s) could be read; no menu's words in them")
        self.assertIn("  menus: 10 of 10 pictures of the play", text)
        # And the menu's fault is what fails the recording above: with the menu still up at 30 s it is found.
        self.read.clear()
        report, _ = self.examined(self.menu_then_play(40, 80), play_from=30.0)
        self.assertEqual([fault["seconds"] for fault in self.faults(report)], [35.0])
        self.assertIn("in 1 of the 10 pictures", self.faults(report)[0]["text"])

    def test_one_picture_that_reads_the_menu_among_lost_reads_fails_the_run(self):
        # m3o5's losses: of the ten pictures of a menu five read as nothing, four fail in the recognition, one reads.
        answers = ["", "", RuntimeError("the recognition failed"), "", self.MENU, RuntimeError("the recognition failed"),
                   "", RuntimeError("the recognition failed"), "", RuntimeError("the recognition failed")]

        def losing(picture):
            answer = answers.pop(0)
            if isinstance(answer, Exception):
                raise answer
            return answer

        report, text = self.examined(self.menu_then_play(120, 0), reader=losing, play_from=30.0)
        (fault,) = self.faults(report)
        self.assertEqual(report["verdict"], "FAIL")
        self.assertIn("in 1 of the 1 pictures of the play that could be read", fault["text"])
        self.assertEqual(fault["seconds"], 70.0)
        self.assertIn("1 of 10 pictures of the play", report["menus"])

    def test_a_run_with_no_picture_that_could_be_read_fails_as_not_known(self):
        for reader in (lambda picture: "", mock_failure):
            with self.subTest(reader=reader.__name__):
                report, text = self.examined(self.menu_then_play(0, 120), reader=reader, play_from=30.0)
                (fault,) = self.faults(report)
                self.assertEqual((report["verdict"], fault["severity"]), ("FAIL", detectors.FAIL))
                self.assertIn("none of the 10 pictures of the play could be read", fault["text"])
                self.assertIn("not known", fault["text"])
                self.assertIn("0 of 10 pictures of the play", report["menus"])

    def test_a_picture_that_could_not_be_written_is_said_as_that_and_not_as_one_without_words(self):
        # cv2 writes no file into a folder whose name it cannot take (a letter outside ASCII, on Windows) and says
        # so only by what it returns; the recognition gives no words for a file that is not there.
        from unittest import mock

        write, asked = cv2.imwrite, []

        def unwritten(file, *rest):
            return False if Path(file).name.startswith("menu_") else write(file, *rest)

        def reader(picture):
            asked.append(picture)
            return ""

        with mock.patch.object(cv2, "imwrite", unwritten):
            report, text = self.examined(self.menu_then_play(0, 120), reader=reader, play_from=30.0)
        (fault,) = self.faults(report)
        self.assertEqual((report["verdict"], fault["severity"]), ("FAIL", detectors.FAIL))
        self.assertIn("none of the 10 pictures of the play could be read", fault["text"])
        self.assertIn("could not be written", fault["text"])
        # The picture by its name, not by the folder it was to go into.
        self.assertIn("menu_", fault["text"])
        self.assertNotIn(Path(self.folder.name).name, fault["text"])
        self.assertNotIn("gave no words", fault["text"])
        self.assertIn("not known", fault["text"])
        # No file, so nothing was given to the recognition.
        self.assertEqual(asked, [])

    def test_a_scenario_without_menu_steps_is_read_for_nothing(self):
        self.assertEqual(visualqa.menus_of(scenarios.named("mw3-survival")), [])
        self.assertEqual(visualqa.menus_of(scenarios.named("bo3-bots")), [])
        report, text = self.examined(self.menu_then_play(120, 0), menus=[], play_from=30.0)
        self.assertEqual(self.read, [])
        self.assertEqual(self.faults(report), [])
        self.assertNotIn("menus", report)
        self.assertNotIn("menus:", text)

    def test_a_run_with_no_recording_is_judged_as_before_and_the_report_says_it_was_not_read(self):
        from unittest import mock

        out = Path(self.folder.name) / "out"
        with mock.patch.object(screen, "words_of", self.words):
            report = visualqa.examine([], out, menus=visualqa.menus_of(scenarios.named(self.SCENARIO)), play_from=30.0)
            bare = visualqa.examine([], out, play_from=30.0)
        self.assertEqual(self.read, [])
        self.assertEqual((report["verdict"], report["findings"]), (bare["verdict"], bare["findings"]))
        self.assertEqual(report["verdict"], "PASS")
        self.assertIn("no picture of the judged play", report["menus"])
        self.assertIn("not read for a menu", visualqa.write_report(report, out, "flip/mw3-bots"))

    def test_the_play_is_read_to_the_level_s_end_and_no_further(self):
        # The match is over at 60 s and its results screen (bright, as a menu) follows: no picture is taken there.
        report, _ = self.examined(drifting(60) + self.menu_then_play(60, 0), play_from=30.0, over_at=60.0)
        self.assertEqual(self.faults(report), [])
        self.assertIn("(34 s to 57 s)", report["menus"])

    def test_the_pictures_are_ten_at_most_spread_over_the_play_and_never_closer_than_seven_seconds(self):
        self.assertEqual(visualqa.play_seconds(70.0, 340.0), [83.5 + 27.0 * index for index in range(10)])
        self.assertEqual(visualqa.play_seconds(70.0, 140.0), [73.5 + 7.0 * index for index in range(10)])
        self.assertEqual(visualqa.play_seconds(70.0, 100.0), [73.75, 81.25, 88.75, 96.25])
        self.assertEqual(visualqa.play_seconds(70.0, 74.0), [72.0])
        self.assertEqual(visualqa.play_seconds(70.0, 70.0), [])
        self.assertEqual(visualqa.play_seconds(70.0, -1.0), [])

    def test_the_frames_of_a_second_segment_are_taken_by_the_run_s_seconds(self):
        # Two segments as a phone writes them, the second begun 100 s into the run: a second of the run that the
        # first holds comes from it and a later one from the second; one between the two and one past the end
        # come from neither.
        first = recording_of(self.folder.name, [np.full((HEIGHT, WIDTH, 3), 10 + index, np.uint8) for index in range(100)], "a.avi")
        second = recording_of(self.folder.name, [np.full((HEIGHT, WIDTH, 3), 120 + index, np.uint8) for index in range(50)], "b.avi")
        taken = visualqa.play_pictures([(first, 0.0), (second, 100.0)], [40.5, 99.5, 120.0, 151.0])
        self.assertEqual([at for at, _ in taken], [41.0, 120.0])
        self.assertEqual([round(float(picture.mean())) for _, picture in taken], [51, 140])


def mock_failure(picture):
    raise RuntimeError("reading the screen needs Windows' text recognition (ocr.ps1)")


class FakePhone:
    """A phone that has a game's disc image and its pushed executables, for `visualqa.record_on_device`: nothing
    is installed, started or recorded. Its screen and its live input are a title's (a FakeTitle, as the steps
    are tested with); its recording is drawn pictures, a frame a second, the first `began` s into the run; its
    game log is that of a run that ended, with an `input: live at` line for each live script the run wrote."""
    NOUGHT = 5000.0               # the phone's time at the run's second nought

    class Clock:
        """What `device.Device.start` returns: a run whose log named its seconds and no level of its own."""
        plays = []

        def close(self):
            pass

        def nought(self):
            return FakePhone.NOUGHT

    def __init__(self, title, pictures, began):
        self.title, self.pictures, self.began = title, pictures, began
        self.asked = []           # what the run did with the phone, in order

    def external(self, game):
        return f"/sdcard/Android/data/com.{game}.recomp.vq/files"

    def disc_image(self, game, names):
        return "/sdcard/Download/disc.iso"

    def has(self, path):
        return True

    def battery(self):
        return 90, 30.0

    def install(self, game, apks):
        self.asked.append("install")

    def provision(self, game, image, files, packages=False):
        self.asked.append("provision")

    def start(self, game, title, options):
        self.asked.append("start")
        return self.Clock()

    def live(self, game, line):
        self.title.live(game, line)

    def record(self, seconds, folder, stem):
        self.asked.append(f"record {seconds:g} s")
        return [(recording_of(folder, self.pictures, f"{stem}_0.avi"), self.NOUGHT + self.began)]

    def running(self, game):
        return False

    def stop(self, game):
        self.asked.append("stop")

    def pull_log(self, game, local):
        self.asked.append("log")
        sent = "".join(f"{at:9.3f} [i] input: live at {at:.2f} s\n" for at, line in self.title.lines)
        rows = "".join(f"[i] report: second {second}: 60 frames, 60 on time, the longest 17 ms; a frame\n"
                       for second in range(170))
        Path(local).write_text("[i] stutters: in play at 2.000 s, watching\n" + sent + rows
                               + "[i] report: 10200 frames in 170 s, 10200 of them of the world\n", encoding="utf-8")
        return local

    def remove(self, game):
        self.asked.append("remove")


class PhoneRun(unittest.TestCase):
    """A scenario's run on a phone from its start to its report (`visualqa.record_on_device` and the check it
    returns), with no phone (FakePhone): the steps of a match with bots pass its menus and write the walk, and
    the run's recording is then read for those menus. The recording is of a moving view, a frame a second, the
    lead before the play and the play; a menu is a flat bright panel over the moving view (`under_a_menu`), which
    no check of the picture alone faults, and the recognition is a reader that tells a menu by the panel. The
    thread the menus are driven in is a real one, waited for where it is started (the steps are over before the
    recording is asked for), and the time of the steps is a FakeClock."""
    SCENARIO = "mw3-bots"
    LEAD = 10                     # seconds recorded before the play
    PANEL = (slice(HEIGHT // 6, HEIGHT * 5 // 6), slice(WIDTH // 12, WIDTH * 5 // 12))

    @classmethod
    def under_a_menu(cls, pictures):
        shown = [picture.copy() for picture in pictures]
        for picture in shown:
            picture[cls.PANEL] = 235
        return shown

    @classmethod
    def words(cls, picture):
        """The reader: a menu's words for a picture with the panel, a match's for one without."""
        return MenuInPlay.MENU if cv2.imread(str(picture))[cls.PANEL].mean() > 200 else MenuInPlay.PLAY

    def run_on_a_phone(self, menu_for):
        """The run whose recording has a menu over its first `menu_for` seconds: (its report, the text of its
        report file, the steps it made, what it did with the phone)."""
        import argparse
        import threading
        import types
        from unittest import mock

        class Joined(threading.Thread):
            def start(self):
                super().start()
                self.join(60)

        scenario = scenarios.named(self.SCENARIO)
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        clock = FakeClock()
        title = FakeTitle(clock, team_at=5.0, thaw_at=0.0)
        # As long as the run asks for: from the lead before its play to two seconds after its end.
        pictures = drifting(self.LEAD + scenario.seconds - int(scenario.play_from) + 2)
        pictures = self.under_a_menu(pictures[:menu_for]) + pictures[menu_for:]
        target = FakePhone(title, pictures, scenario.play_from - self.LEAD)
        arguments = argparse.Namespace(
            out=folder.name, suffix=".vq", owner_files=False, apks=".", battery_floor=20, dump_every=0,
            frame_log=None, switch=[], lead=float(self.LEAD), driver=None, keep=False)
        with mock.patch.object(visualqa.phone, "Device", lambda serial, suffix: target), \
                mock.patch.object(visualqa, "threading", types.SimpleNamespace(Thread=Joined)), \
                mock.patch.object(visualqa, "time", clock), mock.patch.object(screen, "time", clock), \
                mock.patch.object(screen, "read", title.text), mock.patch.object(screen, "words_of", self.words), \
                mock.patch.object(visualqa, "say", lambda text: None):
            report = visualqa.record_on_device(scenario, "flip", "serial", arguments)()
        out = Path(folder.name) / "flip" / scenario.name
        return (report, (out / "report.txt").read_text(encoding="utf-8"),
                (out / "steps.txt").read_text(encoding="utf-8").splitlines(), target.asked)

    def test_a_menu_up_in_the_play_fails_the_run_though_its_steps_passed_and_no_other_check_found_a_fault(self):
        # The menu never left (m3o5): the steps took it for gone and wrote the walk, and the recording shows it
        # from its first frame to its last.
        report, text, made, _ = self.run_on_a_phone(menu_for=10 ** 6)
        self.assertEqual(made, list(MatchMenuTests.MADE))
        self.assertEqual(report["verdict"], "FAIL")
        # The menu's fault is the run's only one: without the read after the run it is a PASS.
        (fault,) = report["findings"]
        self.assertEqual((fault["check"], fault["severity"]), ("menu", detectors.FAIL))
        self.assertIn('the step "team select"', fault["text"])
        self.assertIn("in 10 of the 10 pictures", fault["text"])
        # The play is judged from 70 s and the recording ends at 171 s: the first of its ten pictures is of 75 s.
        self.assertEqual(fault["seconds"], 75.0)
        self.assertTrue(Path(fault["picture"]).is_file())
        self.assertTrue(text.startswith("FAIL  flip/mw3-bots\n"))
        self.assertIn("  menus: 10 of 10 pictures of the play (75 s to 165 s) could be read; a menu's words in 10 of them",
                      text)
        self.assertIn(fault["picture"], text)

    def test_a_run_whose_menus_left_before_its_play_passes_and_its_report_says_what_was_read(self):
        # The same run with the menu up in the lead only, before the play: those frames are not read.
        report, text, made, asked = self.run_on_a_phone(menu_for=self.LEAD)
        self.assertEqual(made, list(MatchMenuTests.MADE))
        self.assertEqual((report["verdict"], report["findings"]), ("PASS", []))
        said = "10 of 10 pictures of the play (75 s to 165 s) could be read; no menu's words in them"
        self.assertEqual(report.get("menus"), said)
        self.assertIn(f"\n  menus: {said}\n", text)
        # All of a run was made: recorded from the lead before the play, and the test app taken off the phone.
        self.assertEqual(asked, ["install", "provision", "start", "record 112 s", "stop", "log", "remove"])


class ScreenPhrases(unittest.TestCase):
    def test_and_binds_closer_than_or(self):
        menu = "CHOOSE TEAM SPETSNAZ DELTA END GAME"
        dialog = "CHOOSE TEAM SPETSNAZ END GAME? YES NO"
        match = "Delta Force 20"
        phrase = "choose class|!choose team&!yes no"
        self.assertFalse(screen.shows(menu, phrase))
        self.assertFalse(screen.shows(dialog, phrase))
        self.assertTrue(screen.shows(match, phrase))
        self.assertTrue(screen.shows("CHOOSE CLASS GRENADIER", phrase))

    def test_a_menu_known_by_several_words_is_absent_only_when_all_of_them_are(self):
        # `!a|b` is "no a, or b"; a menu's `passed` phrase needs "neither a nor b" (`scenarios._match_menus`).
        menu = "choose team opfor marines auto assign end game back"
        words = "choose team|auto assign|opfor marines"
        gone = "!choose team&!auto assign&!opfor marines"
        self.assertTrue(screen.shows(menu, "!" + words))
        self.assertFalse(screen.shows(menu, gone))
        self.assertFalse(screen.shows("choose team", gone))
        self.assertFalse(screen.shows("opfor marines", gone))
        self.assertTrue(screen.shows("menu se s tied 0 0", gone))
        self.assertTrue(screen.shows("", gone))


class ScreenText(unittest.TestCase):
    def test_words_are_found_to_the_letters_the_recognition_gets_wrong(self):
        text = "Multiplauer CHOOSE SPECIALIST SPECIAL There are nine different specialists PRESS To Erowse"
        self.assertTrue(screen.shows(text, "choose specialist"))
        self.assertTrue(screen.shows(text, "to browse"))
        self.assertFalse(screen.shows(text, "setup bots"))
        # Either of two, and a phrase that must be gone.
        self.assertTrue(screen.shows(text, "setup game|choose specialist"))
        self.assertTrue(screen.shows(text, "!change game mode"))
        self.assertFalse(screen.shows(text, "!choose specialist"))
        # Words the recognition joined.
        self.assertTrue(screen.shows("SETUPBOTS DESIRED TEAMSIZE", "desired team size"))

    def test_a_run_keeps_what_each_read_of_the_screen_said(self):
        import types
        from unittest import mock
        clock, said = FakeClock(), iter(["Choose  TEAM\nSpectator", "", "PRESS START"])
        kept, plain = types.SimpleNamespace(reads=[]), types.SimpleNamespace()
        with mock.patch.object(screen, "recognise", lambda device, folder=None: next(said)), \
                mock.patch.object(screen, "time", clock):
            clock.now = 41.0
            self.assertEqual(screen.read(kept), "Choose  TEAM\nSpectator")
            clock.now = 42.5
            screen.read(kept)
            # A device that has no list is read all the same and keeps nothing.
            self.assertEqual(screen.read(plain), "PRESS START")
        self.assertEqual(visualqa.reads_text(kept.reads), "    0.0 s  choose team spectator\n    1.5 s  \n")
        self.assertEqual(visualqa.reads_text([]), "")


class ReadNotes(unittest.TestCase):
    """What a read of the screen that fails says and leaves behind (`screen.recognise`, `screen.read`,
    `visualqa.drive`), and the lines a run's reads get that are not reads. No phone: adb's answer to the screenshot
    call is given here (the return code, the output, the error text, or the time limit it ran into), the
    recognition is a reader, and the time is a FakeClock."""
    PNG = b"\x89PNG\r\n\x1a\n" + bytes(16)
    CLOSED = (1, b"", b"error: closed\r\n")

    def setUp(self):
        import types

        self.clock = FakeClock()
        self.shots = []           # the screenshot calls made, each the time it was made at
        self.phone = types.SimpleNamespace(adb_path="adb", serial="serial", reads=[])

    def answered(self, shot, words=lambda picture: "PRESS START"):
        """The phone's screenshot call answered by `shot()` (return code, output, error text; an exception is
        raised) and the recognition by `words`, in the time of the clock."""
        import contextlib
        from unittest import mock

        def run(command, **arguments):
            self.assertEqual(command[-3:], ["exec-out", "screencap", "-p"])
            self.shots.append(self.clock.now)
            answer = shot()
            if isinstance(answer, Exception):
                raise answer
            return subprocess.CompletedProcess(command, *answer)

        stack = contextlib.ExitStack()
        stack.enter_context(mock.patch.object(screen.subprocess, "run", run))
        stack.enter_context(mock.patch.object(screen, "words_of", words))
        stack.enter_context(mock.patch.object(screen, "time", self.clock))
        stack.enter_context(mock.patch.object(visualqa, "time", self.clock))
        return stack

    def time_limit(self, seconds=60):
        """The screenshot call that runs into its time limit: the clock goes on by it."""
        self.clock.now += seconds
        return subprocess.TimeoutExpired(["adb", "-s", "serial", "exec-out", "screencap", "-p"], seconds, output=b"", stderr=b"")

    def failure(self, shot, **arguments):
        with self.answered(shot, **arguments), self.assertRaises(RuntimeError) as failed:
            screen.recognise(self.phone)
        return str(failed.exception)

    def driven(self, title, shot):
        """`visualqa.drive` of a match with bots on a title's screens, its screenshot calls answered by `shot`:
        (the steps it stopped at, the steps made, the lines of its reads)."""
        class Run:
            plays = []

        title.adb_path, title.serial, title.reads = "adb", "serial", []
        stopped, made, started = [], [], []
        with self.answered(shot, words=title.text):
            visualqa.drive(scenarios.named("mw3-bots"), title, Run(), stopped, made, started)
        return stopped, made, visualqa.reads_text(title.reads).splitlines()

    def assertNamesNoFolderOfThePc(self, text):
        """Neither the user's folder nor the temp folder is in a text, with either slash and in any case."""
        import re

        def flat(said):
            return re.sub(r"[\\/]+", "/", said).lower()

        for folder in (Path.home(), tempfile.gettempdir()):
            self.assertNotIn(flat(str(folder)), flat(text))

    def test_adb_s_text_that_names_a_file_of_the_pc_is_said_without_the_folder(self):
        # adb's own text can name a file: where its log is, when its daemon does not start. The text is given
        # here with the temp folder as Windows writes it and the user's folder with the other slash (and, on
        # Windows, in capitals).
        import os

        log = Path(tempfile.gettempdir()) / "adb.log"
        home = str(Path.home()).upper() if os.name == "nt" else str(Path.home())
        key = home.replace("\\", "/") + "/.android/adbkey"
        said = self.failure(lambda: (1, b"", f"* failed to start daemon\r\nfull startup log: {log}\r\nno key in {key}\r\n".encode()))
        self.assertIn(f"* failed to start daemon full startup log: <temp>{os.sep}adb.log no key in <home>/.android/adbkey", said)
        self.assertNamesNoFolderOfThePc(said)
        # The folder is taken out before the text is cut to its 200 characters, so no first part of it is left.
        said = self.failure(lambda: (1, b"", f"{'x' * 193} {log}".encode()))
        self.assertTrue(said.endswith(f"error text: {'x' * 193} <temp>"), said)
        # The line of a read that failed says the same.
        with self.answered(lambda: (1, b"", f"full startup log: {log}".encode())), self.assertRaises(RuntimeError):
            screen.read(self.phone)
        (line,) = visualqa.reads_text(self.phone.reads).splitlines()
        self.assertTrue(line.endswith(f"error text: full startup log: <temp>{os.sep}adb.log"), line)

    def test_a_read_that_cannot_write_its_picture_leaves_a_line_without_the_folder(self):
        # Python's own error of a file names it whole; the screen's picture is written into the temp folder.
        import os

        gone = Path(tempfile.gettempdir()) / f"vq_no_such_folder_{os.getpid()}"
        self.assertFalse(gone.exists())
        with self.answered(lambda: (0, self.PNG, b"")), self.assertRaises(OSError) as failed:
            screen.read(self.phone, gone)
        # The error is raised as it was; the line kept of it is without the folder.
        self.assertIn(gone.name, str(failed.exception))
        (line,) = visualqa.reads_text(self.phone.reads).splitlines()
        self.assertTrue(line.startswith("    0.0 s  -- not read: "), line)
        self.assertIn("'<temp>", line)
        self.assertIn(gone.name, line)
        self.assertTrue(line.endswith(f"vq_screen_{os.getpid()}.png'"), line)
        self.assertNamesNoFolderOfThePc(line)

    def test_the_recognition_s_error_text_is_said_without_the_folders_it_names(self):
        # PowerShell's error text names the script and the picture by their whole paths. Given here: a script
        # under the user's folder, and the picture the read wrote (in the temp folder).
        import os
        from unittest import mock

        script = Path.home() / "kit" / "ocr.ps1"

        def run(command, **arguments):
            if command[0] != "powershell":
                return subprocess.CompletedProcess(command, 0, self.PNG, b"")
            return subprocess.CompletedProcess(command, 1, "", f"{script} : Cannot find path '{command[-1]}' because it does not exist.\n")

        with mock.patch.object(screen.subprocess, "run", run), mock.patch.object(screen, "time", self.clock), \
                self.assertRaises(RuntimeError) as failed:
            screen.read(self.phone)
        said = (f"reading the screen needs Windows' text recognition (ocr.ps1): <home>{os.sep}kit{os.sep}ocr.ps1 : "
                f"Cannot find path '<temp>{os.sep}vq_screen_{os.getpid()}.png' because it does not exist.")
        self.assertEqual(str(failed.exception), said)
        self.assertNamesNoFolderOfThePc(str(failed.exception))
        self.assertEqual(visualqa.reads_text(self.phone.reads), f"    0.0 s  -- not read: {said}\n")

    def test_a_screenshot_that_fails_says_what_the_call_gave(self):
        said = self.failure(lambda: (1, b"", b"adb.exe: device 'serial' not found\r\n"))
        # adb's own text, without the phone's serial: the error goes into the run's report.
        self.assertTrue(said.startswith("the phone gave no screenshot: "), said)
        self.assertIn("returned 1", said)
        self.assertIn("0 bytes of output", said)
        self.assertIn("adb.exe: device '<serial>' not found", said)
        self.assertNotIn("'serial'", said)
        # Output that is no picture: how much, and how it begins. No error text is said too.
        said = self.failure(lambda: (0, b"error: closed\n" + bytes(1000), b""))
        self.assertIn("returned 0", said)
        self.assertIn("1014 bytes of output", said)
        self.assertIn("error: closed", said)
        self.assertIn("error text: none", said)
        # Only the first part of a long error text, on one line.
        said = self.failure(lambda: (255, b"", b"first line\r\nsecond line\r\n" + b"x" * 5000))
        self.assertIn("first line second line", said)
        self.assertLess(len(said), 400)

    def test_a_screenshot_that_runs_into_its_time_limit_is_a_failed_read_that_says_so(self):
        said = self.failure(self.time_limit)
        self.assertTrue(said.startswith("the phone gave no screenshot: "), said)
        self.assertIn("did not end in 60 s", said)
        self.assertIn("0 bytes of output", said)
        # In a run it stops the script at the step, as any read that fails does, and the 160 characters the report
        # keeps of what was read hold the reason.
        self.clock.now = 0.0
        stopped, made, lines = self.driven(FakeTitle(self.clock, team_at=5.0, thaw_at=0.0), self.time_limit)
        ((name, wanted, seconds, text),) = stopped
        self.assertEqual((name, made, seconds), ("team select", [], 60.0))
        self.assertIn("the phone gave no screenshot: screencap did not end in 60 s", text[:160])
        self.assertEqual(len(lines), 1)
        self.assertTrue(lines[0].startswith("    0.0 s  -- not read: the phone gave no screenshot: screencap did not end in 60 s"), lines)

    def test_the_recognition_that_runs_into_its_time_limit_says_so(self):
        from unittest import mock

        def run(command, **arguments):
            raise subprocess.TimeoutExpired(command, arguments["timeout"])

        with tempfile.TemporaryDirectory() as folder, mock.patch.object(screen.subprocess, "run", run):
            with self.assertRaises(RuntimeError) as failed:
                screen.words_of(Path(folder) / "picture.png")
            self.assertIn("did not end in 60 s", str(failed.exception))
            # The read of a run's play says it as the reason no picture could be read.
            found, _, _ = visualqa.menu_in_play([(35.0, scene())], [("team select", "choose team")], folder)
        (fault,) = found
        self.assertIn("none of the 1 pictures of the play could be read", fault.text)
        self.assertIn("did not end in 60 s", fault.text)

    def test_a_read_that_fails_leaves_a_line_with_its_time_and_the_reason(self):
        import types

        def no_recognition(picture):
            raise RuntimeError("reading the screen needs Windows' text recognition (ocr.ps1): no such file")

        shots = iter([(0, self.PNG, b""), self.CLOSED])
        with self.answered(lambda: next(shots)):
            self.clock.now = 41.0
            self.assertEqual(screen.read(self.phone), "PRESS START")
            self.clock.now = 43.5
            with self.assertRaises(RuntimeError):
                screen.read(self.phone)
        # The recognition's failure is one too.
        with self.answered(lambda: (0, self.PNG, b""), words=no_recognition):
            self.clock.now = 45.0
            with self.assertRaises(RuntimeError):
                screen.read(self.phone)
            # A device that has no list fails the same and keeps nothing.
            with self.assertRaises(RuntimeError):
                screen.read(types.SimpleNamespace(adb_path="adb", serial="serial"))
        self.assertEqual(visualqa.reads_text(self.phone.reads).splitlines(), [
            "    0.0 s  press start",
            "    2.5 s  -- not read: the phone gave no screenshot: screencap returned 1, 0 bytes of output, "
            "error text: error: closed",
            "    4.0 s  -- not read: reading the screen needs Windows' text recognition (ocr.ps1): no such file"])

    def test_the_first_read_that_fails_stops_the_script_and_the_report_and_the_reads_say_when(self):
        # m3r3 (Flip 2, 22 December 2026): the reads of the wait for the team menu worked until 42.6 s, then the
        # phone gave no screenshot; the report said "in 150 s" (the step's limit) and the reads had no line of it.
        title = FakeTitle(self.clock, team_at=10 ** 6, thaw_at=0.0)
        stopped, made, lines = self.driven(title, lambda: (0, self.PNG, b"") if self.clock.now < 42.0 else self.CLOSED)
        ((name, wanted, seconds, text),) = stopped
        self.assertEqual((name, made, title.lines), ("team select", [], []))
        self.assertEqual(text, "the screen could not be read: the phone gave no screenshot: screencap returned 1, "
                               "0 bytes of output, error text: error: closed")
        # The seconds the step had waited when the read failed, not the 150 s it may wait.
        self.assertEqual(seconds, 42.0)
        # A read a second, and none after the one that failed.
        self.assertEqual(self.shots, [float(second) for second in range(43)])
        self.assertEqual(len(lines), 43)
        self.assertEqual(lines[-2], "   41.0 s  intel waiting for other players team deathmatch")
        self.assertEqual(lines[-1], "   42.0 s  -- not read: the phone gave no screenshot: screencap returned 1, "
                                    "0 bytes of output, error text: error: closed")

    def test_each_script_sent_leaves_a_line_among_the_reads(self):
        title = FakeTitle(self.clock, team_at=5.0, thaw_at=0.0)
        stopped, made, lines = self.driven(title, lambda: (0, self.PNG, b""))
        self.assertEqual(stopped, [])
        self.assertEqual(made, list(MatchMenuTests.MADE))
        # One for each script written, with the step's name and the time it was written at (the reads' zero is
        # the first read's, at the clock's 0): the team menu's A, the class menu's, the walk and the bots.
        self.assertEqual([line for line in lines if "  -- " in line],
                         [f"{at:7.1f} s  -- sent for the step \"{name}\": {script[:80]}"
                          for name, (at, script) in zip(made, title.lines)])
        self.assertEqual(len(title.lines), 4)
        # The press of the team menu comes after a read of it and before the reads of the class menu.
        press = lines.index(f"{title.lines[0][0]:7.1f} s  -- sent for the step \"team select\": 0:a")
        self.assertIn("choose team", lines[press - 1])
        self.assertIn("choose class", lines[press + 1])


class SavePictures(unittest.TestCase):
    """The pictures of a report's findings (`visualqa.save_pictures`): the frame each finding was at, read
    again from the recording, between the frames before and after it, with the faults first and a limit on
    how many are written."""

    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.recording = recording_of(self.folder.name,
                                      [np.full((HEIGHT, WIDTH, 3), 10 + index, np.uint8) for index in range(40)])
        self.pictures = Path(self.folder.name, "pictures")

    def finding(self, check="flicker", severity=detectors.FAIL, seconds=0.0, frame=-1):
        return detectors.Finding(check, severity, seconds, "said in the test", frame=frame)

    def test_each_finding_with_a_frame_is_written_between_its_neighbours(self):
        saved = visualqa.save_pictures(self.recording, [self.finding(seconds=4.0, frame=4)], self.pictures, "rec0")
        ((frame, path),) = saved.items()
        self.assertEqual((frame, path.parent), (4, self.pictures))
        self.assertTrue(path.name.startswith("rec0_flicker_") and path.name.endswith("_f4.jpg"))
        sheet = cv2.imread(str(path))
        # Three frames of one colour side by side, each resized to 640 wide: the recording's codec blurs the
        # colours, so the frames are told apart by their order, not their exact level.
        self.assertEqual(sheet.shape, (HEIGHT * visualqa.PICTURE_WIDTH // WIDTH, 3 * visualqa.PICTURE_WIDTH, 3))
        middle = HEIGHT * visualqa.PICTURE_WIDTH // WIDTH // 2
        columns = [int(sheet[middle, column * visualqa.PICTURE_WIDTH + 40][2]) for column in range(3)]
        self.assertEqual(columns, sorted(columns))

    def test_the_faults_come_first_and_no_more_than_the_limit(self):
        findings = [self.finding(severity=detectors.NOTE, seconds=number / 10.0, frame=number) for number in range(30)]
        findings[29] = self.finding(severity=detectors.FAIL, seconds=29.0, frame=29)
        saved = visualqa.save_pictures(self.recording, findings, self.pictures, "rec0")
        self.assertEqual(len(saved), visualqa.MOST_PICTURES)
        # The one fault is kept, the last remarks are not.
        self.assertIn(29, saved)
        self.assertNotIn(25, saved)

    def test_the_first_and_last_frames_have_no_missing_neighbour(self):
        saved = visualqa.save_pictures(self.recording, [self.finding(seconds=0.0, frame=0),
                                                        self.finding(seconds=9.0, frame=9)], self.pictures, "rec0")
        self.assertEqual({path.name.split("_f")[-1] for path in saved.values()}, {"0.jpg", "9.jpg"})
        sheet = cv2.imread(str(saved[0]))
        self.assertEqual(sheet.shape[1], 2 * visualqa.PICTURE_WIDTH)

    def test_a_finding_without_a_frame_is_written_nothing(self):
        saved = visualqa.save_pictures(self.recording, [self.finding(seconds=1.0, frame=-1)], self.pictures, "rec0")
        self.assertEqual(saved, {})
        self.assertEqual(list(self.pictures.iterdir()), [])


class MeasuredCache(unittest.TestCase):
    """`visualqa.measured` reads a recording once and keeps its measurements beside the report; while the cache
    is newer than the recording it is used as it is."""

    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)

    def test_the_cache_of_a_recording_that_has_not_changed_is_kept(self):
        recording = recording_of(self.folder.name, [np.full((HEIGHT, WIDTH, 3), 10 + index, np.uint8) for index in range(12)])
        cache = Path(self.folder.name, "measurements.npz")
        first = visualqa.measured(recording, "hud", cache)
        after = cache.stat().st_mtime_ns
        again = visualqa.measured(recording, "hud", cache)
        self.assertEqual(cache.stat().st_mtime_ns, after, "a cache read changes nothing on disk")
        self.assertEqual(len(again), len(first))

    def test_a_recording_that_changed_since_is_read_again(self):
        recording = recording_of(self.folder.name, [np.full((HEIGHT, WIDTH, 3), 10, np.uint8) for _ in range(4)])
        cache = Path(self.folder.name, "measurements.npz")
        visualqa.measured(recording, "hud", cache)
        recording_of(self.folder.name, [np.full((HEIGHT, WIDTH, 3), 10 + index, np.uint8) for index in range(12)])
        m = visualqa.measured(recording, "hud", cache)
        self.assertEqual(len(m), 12)

    def test_a_run_without_a_cache_to_read_measures_and_writes_none(self):
        recording = recording_of(self.folder.name, [np.full((HEIGHT, WIDTH, 3), 10, np.uint8) for _ in range(2)])
        m = visualqa.measured(recording, "hud", None)
        self.assertEqual(len(m), 2)


if __name__ == "__main__":
    unittest.main()
