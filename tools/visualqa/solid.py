"""Solid patches: a part of the picture that turns pure black or pure white in one frame and, some frames later, is
again what it was.

What a draw left out, or drawn with constants that are not its own, looks like when it lasts for more than the one
frame that `frames.flash` looks for. The picture is read at frames.SMALL, one frame at a time.
"""
from dataclasses import dataclass

import cv2
import numpy as np

# Solid: every colour of a pixel at most this much, or at least that much, of 255. The two recorded faults, World at
# War on the Flip 2 at the moment the sun's shadows come on: black objects 0 to 9, white ground 247 to 255.
BLACK_MOST = 12
WHITE_LEAST = 245
# The patch that came and the patch that went are each this share of what is looked at, or more, in one piece.
SOLID_SHARE = 0.006
# The picture was this far from it (levels, the mean over the patch) in the frame before, and is in the frame after.
SOLID_STEP = 25.0
# It lasted at most this long: what stays longer is not told from a door that opened.
SOLID_SECONDS = 0.5
# What a patch is looked for within, across and down, in the frames either side (frames.FLASH_REACH).
SOLID_REACH = (72, 40)
# A patch that was solid in the neighbouring frame at another place moved there: no more than this share of it at one
# shift. The faults 0.00 to 0.04; a dark gap behind a rock walked past (Ghosts' campaign) 0.29 to 0.33.
SOLID_MOVED = 0.25
# The picture is again what it was: where the patch had been, and a little round it, the frame before it came and the
# frame after it went agree at one shift by this much (a correlation).
SOLID_ALIKE = 0.7
# It was there for this many different frames: a shorter one is the flash check's (one frame) or a muzzle's (one or two).
SOLID_FRAMES = 3
# In every frame between, this share of the patch was solid at one shift: a figure that crosses the view changes shape.
SOLID_STEADY = 0.9
SOLID_PATCHES = 3
SOLID_ROUND = 8
_NEAR = np.ones((9, 9), np.uint8)

ROWS = ("solid", "solid_frames", "solid_x", "solid_y", "solid_wide", "solid_high", "solid_lit")


def faulty(facts):
    """Whether a patch that ended is a fault: it came and went whole, kept its shape and left the picture as it was."""
    return (facts["frames"] >= SOLID_FRAMES and facts["steady"] >= SOLID_STEADY and facts["alike"] >= SOLID_ALIKE
            and facts["moved"] < SOLID_MOVED and facts["gone_moved"] < SOLID_MOVED)


def values(patch, facts):
    """The patch as the numbers of ROWS."""
    height, width = patch.before.shape
    left, top, wide, high = patch.box
    return (patch.share, facts["frames"], (left + wide / 2) / width, (top + high / 2) / height, wide / width,
            high / height, float(patch.lit))


@dataclass
class Patch:
    row: int
    seconds: float
    number: int          # distinct frames read before it
    lit: bool
    share: float
    box: tuple
    mask: np.ndarray     # its pixels in the box
    before: np.ndarray   # the picture of the frame before it came
    facts: dict = None
    at: tuple = (0, 0)   # how far from its box it was in the frame last read, across and down


def _shift_share(patch, solid, last=(0, 0)):
    """The largest share of the patch (a mask in its box) that `solid` covers at one shift within reach, and the
    shift nearest `last` at which the patch is still there: covered steadily, or failing that as much as anywhere."""
    (left, top, wide, high), mask = patch
    across, down = SOLID_REACH
    around = cv2.copyMakeBorder(solid.astype(np.float32), down, down, across, across, cv2.BORDER_CONSTANT, value=0)
    around = around[top:top + high + 2 * down, left:left + wide + 2 * across]
    covered = cv2.matchTemplate(around, mask.astype(np.float32), cv2.TM_CCORR)
    most = float(covered.max())
    # Counts of pixels, with the transform's rounding. A little more of the colour elsewhere is not the patch moving.
    rows, columns = np.nonzero(covered >= min(most, SOLID_STEADY * float(mask.sum())) - 0.5)
    nearest = np.argmin((columns - across - last[0]) ** 2 + (rows - down - last[1]) ** 2)
    return most / float(mask.sum()), (int(columns[nearest]) - across, int(rows[nearest]) - down)


def _came(before, after, grey_before, grey_after, seen):
    """The patches solid in `after` and not near a solid pixel of `before`: (share, box, mask, moved), the largest first."""
    new = after & seen & ~(cv2.dilate(before.astype(np.uint8), _NEAR) > 0)
    if new.sum() < SOLID_SHARE * seen.sum():
        return []
    count, labels, boxes, _ = cv2.connectedComponentsWithStats(new.astype(np.uint8), connectivity=8)
    order = 1 + np.argsort(boxes[1:, cv2.CC_STAT_AREA])[::-1][:SOLID_PATCHES]
    found = []
    for index in order:
        share = float(boxes[index, cv2.CC_STAT_AREA]) / float(seen.sum())
        if share < SOLID_SHARE:
            break
        left, top, wide, high = box = tuple(int(value) for value in boxes[index, :4])
        place = np.s_[top:top + high, left:left + wide]
        mask = labels[place] == index
        if float(np.abs(grey_after[place] - grey_before[place])[mask].mean()) < SOLID_STEP:
            continue
        found.append((share, box, mask, _shift_share((box, mask), before)[0]))
    return found


def _alike(before, after, box):
    """How alike the two frames are where the patch was and a little round it, at the best shift within reach."""
    left, top, wide, high = box
    height, width = before.shape
    x0, y0 = max(0, left - SOLID_ROUND), max(0, top - SOLID_ROUND)
    x1, y1 = min(width, left + wide + SOLID_ROUND), min(height, top + high + SOLID_ROUND)
    across, down = SOLID_REACH
    around = after[max(0, y0 - down):y1 + down, max(0, x0 - across):x1 + across]
    return float(cv2.matchTemplate(around, before[y0:y1, x0:x1], cv2.TM_CCOEFF_NORMED).max())


def _covered(patch, box, mask):
    """The share of the patch, where it was in the frame last read, that the pixels of `mask` in `box` cover."""
    left, top = patch.box[0] + patch.at[0], patch.box[1] + patch.at[1]
    x0, y0 = max(left, box[0]), max(top, box[1])
    x1, y1 = min(left + patch.box[2], box[0] + box[2]), min(top + patch.box[3], box[1] + box[3])
    if x0 >= x1 or y0 >= y1:
        return 0.0
    both = patch.mask[y0 - top:y1 - top, x0 - left:x1 - left] & mask[y0 - box[1]:y1 - box[1], x0 - box[0]:x1 - box[0]]
    return float(both.sum()) / float(patch.mask.sum())


class SolidPatches:
    """Reads the distinct frames of a run in turn; `feed` returns the patches that ended with the frame it is given."""

    def __init__(self, seen):
        self.seen = seen
        self.last = None
        self.number = 0
        self.open = []

    def feed(self, row, seconds, colour, grey):
        solid = (colour.max(axis=2) <= BLACK_MOST, colour.min(axis=2) >= WHITE_LEAST)
        ended = []
        if self.last is not None:
            solid_before, grey_before = self.last
            self.open = [patch for patch in self.open if seconds - patch.seconds <= SOLID_SECONDS]
            come = []
            for lit in (False, True):
                for share, box, mask, moved in _came(solid[lit], solid_before[lit], grey, grey_before, self.seen):
                    for patch in [one for one in self.open if one.lit == lit]:
                        # What went is this patch only where it was: another of its colour near by may go first.
                        if _covered(patch, box, mask) < 0.4:
                            continue
                        facts = dict(patch.facts, gone_moved=moved, gone=share,
                                     alike=_alike(patch.before, grey, patch.box), frames=self.number - patch.number)
                        ended.append((patch, facts))
                        self.open.remove(patch)
                for share, box, mask, moved in _came(solid_before[lit], solid[lit], grey_before, grey, self.seen):
                    come.append(Patch(row, seconds, self.number, lit, share, box, mask, grey_before,
                                           {"moved": moved, "steady": 1.0}))
            for patch in self.open:
                held, patch.at = _shift_share((patch.box, patch.mask), solid[patch.lit], patch.at)
                patch.facts["steady"] = min(patch.facts["steady"], held)
            self.open += come
        self.last = solid, grey
        self.number += 1
        return ended
