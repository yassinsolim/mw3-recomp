"""The checks: what in a run's measurements and log is a fault.

Each check has one or two numbers it decides by, kept in `Thresholds` with
what they were measured against. docs/visualqa.md has the labelled
recordings and the precision and recall the numbers below gave on them
(`visualqa.py calibrate` measures them again).
"""
from dataclasses import dataclass, asdict

import cv2
import numpy as np

from frames import CELLS

FAIL = "FAIL"
WARN = "warn"
NOTE = "note"


@dataclass
class Thresholds:
    # Whole-frame flicker: the mean brightness of one frame against both its
    # neighbours, in levels of 255. Advanced Warfare's gamma fault was 13.4
    # on every flash (33 flashes in six recordings); with Brightness four
    # steps down, where nobody saw it, 0.4. The largest in a clean recording
    # was 2.4, in the fastest turn of a match.
    whole_flash_levels: float = 5.0
    # Every region has to step with it: the tenth of them that stepped least
    # by at least this share of the middle one's step. The gamma fault moved
    # the least 0.56 to 0.79 of the middle; a weapon's flash, sparks and an
    # explosion, which light the frame by 6 to 40 levels for a frame, 0.00
    # to 0.25, the regions far from them not at all.
    whole_flash_even: float = 0.4
    whole_flash_events: int = 1
    # Local flicker: the largest patch that differed for one frame alone, as
    # a share of the frame. The sun shadow's wedge is 0.03 to 0.29 of it and
    # the lit patches seen through a doorway 0.008 to 0.009 (83 frames in
    # twelve seconds); clean menus and a clean match standing still 0.0014
    # at most. A fast turn makes patches of its own, up to 0.037 with 0.83
    # of the picture changing, so the share asked for grows with the turn.
    # The turn is measured two ways and the larger taken: by how the two
    # neighbours differ, and by how the frame differs from the one before
    # beyond the patch itself. A ribbed wall sliding past by one rib a frame
    # leaves the neighbours alike and the frame between them different
    # (Rust at 120 Hz: patches of 0.061 with 0.6 of the picture changing and
    # 0.025 with 0.2); Dome's sun shadow lost for a frame in a turn was 0.080
    # with 0.43.
    local_flash_share: float = 0.004
    local_flash_per_moving: float = 0.12
    # A patch that is in a neighbour at another place moved and is not
    # counted at all (frames.py, FLASH_REACH). What is left in calm play is
    # a fault: no frame of the labelled set's clean recordings has one, the
    # empty matches on both phones among them, and the two faults a suite found were
    # one frame each in forty seconds (Rust with half its draws missing,
    # Dome's sun shadow lost). So one such frame fails a run, where the
    # scenario is calm. In a fight the weapons' flashes, sparks and the
    # jolt of a hit are such frames by design (Context.combat_from).
    local_flash_events: int = 1
    # Falling rain (a scenario says where it rains: Shadows of Evil's, Context.rain): a drop close to the camera
    # is a bright bar for a frame, in neither neighbour. One was 19 by 175 pixels of a picture 480 by 270 (4% of
    # its width, 65% of its height, 1.6% of the frame) with the view standing, and thin ones of 7 by 27 to 39
    # showed in the same second, in the pictures either side too. Such a bar, brighter than its neighbours, at
    # most `streak_wide` of the width and `streak_aspect` times higher than wide in pixels, is said and not judged
    # where it rains; a patch that is broad, squat or darker than the frames either side is judged as before.
    streak_wide: float = 0.06
    # The whole view for one frame (Context.view_jumps): The Giant shows one frame of another view, the camera a
    # few degrees off, about once in a thousand frames, and so does the PC build with the same inputs (3 in 2029
    # frames, 5 to 40% of the picture's brightness changing in a patch of the whole frame; the Thor's was 62.5%
    # with the neighbouring frames alike). A patch of this share is said, not judged, where the scenario says so.
    view_jump_share: float = 0.3
    streak_aspect: float = 5.0
    # The game's own light that repeats (a series of flashes is not a lost frame). A one-frame patch is one of a
    # series when `repeat_flashes` others like it, at the same place (within `repeat_place` of the frame's height),
    # of a size within `repeat_size` times its own and at least `repeat_floor` of the share a patch is judged at,
    # fall within `repeat_seconds` before or after it, the picture at that place the same before each (within
    # `repeat_level` levels) and the gaps between them not all alike (`repeat_irregular` seconds apart at least):
    # a fault of the renderer comes on a count of frames, a light of the game's at the game's own times.
    # Modern Warfare 2's hangar (Flip 2, 20 December 2026): a figure in front of a vehicle flashes for one to three
    # frames at gaps of 0.27 to 1.1 s, the patches 0.2 to 0.7% of the frame, and one of them failed a run; in the
    # same recording a lone patch of 2.9% was a true fault (a crate stack with a camouflage net's texture), with
    # no patch within 0.2 of its place in the seconds round it.
    repeat_seconds: float = 4.0
    repeat_place: float = 0.15
    repeat_size: float = 4.0
    repeat_floor: float = 0.5
    repeat_flashes: int = 2
    repeat_level: float = 40.0
    repeat_irregular: float = 0.04
    # A light does not flash on neighbouring frames: a like patch within `repeat_apart` seconds of the patch makes
    # it a flicker of the renderer, judged. Lit patches through a doorway (Flip 2 tester recordings, the sun
    # shadow's flicker, labelled a fault) came 65 times in 9 s at 0.8% at one place, many of them on frames
    # 0.02 to 0.1 s apart; the hangar's light never closer than 0.27 s.
    repeat_apart: float = 0.25
    # A whole-frame flash of a strobe: the mean brightness of the frame jumping by at least `strobe_jump` of the
    # flash's own step, to or from the level it returned to (within `strobe_level` of that step) at least
    # `strobe_jumps` times other than its own two within `strobe_seconds` either side, the gaps between those
    # jumps irregular (`repeat_irregular`: a frame that alternates on every frame is a fault, not a light).
    # Black Ops, Operation 40 (Flip 2, 21 December 2026): gunfire in a dark room, frame means 12 to 17 and 39 to 63
    # in 30 frames, whole-frame steps of 20 and 28 levels.
    strobe_seconds: float = 1.0
    strobe_jump: float = 0.5
    strobe_level: float = 0.5
    strobe_jumps: int = 4
    # Blocks: rectangles of one size on one lattice in a frame. The recorded
    # lattices have 9 to 59 with a regularity of 0.94 to 1.00 across and
    # down (0.8 and more in 82 of 89 frames of Dome's); clean play has at
    # most 5 rectangles of a size, and they are not in rows and columns.
    # Eight positions at random reach 0.85 both ways one time in sixty, six
    # one time in four: under eight blocks the regularity says nothing.
    block_count: int = 8
    # The renderer's blocks are 32 pixels of a frame 1920 wide (30 to 36 as
    # measured, in all three recordings); Solar's honeycomb wall is a lattice
    # of 40 to 46, and the holes of a perforated screen on Riot (16 to 18),
    # Rust's wire fence (22) and Dome's window grilles (18) are smaller.
    block_side_least: float = 26.0
    block_side_most: float = 38.0
    block_regular: float = 0.85
    block_frames: int = 3
    # A wall of the map built of blocks a block's size and square (Context.block_wall): the renderer's blocks
    # stand on the frame's own grid, or come and go on it, a wall's move with the picture. Where the scenario says
    # its map has such a wall, a run of lattice frames is the wall when in at least this share of its frames the
    # blocks were in the frame before, with what is round them, this far away or further (frames.lattice_moved,
    # pixels of a frame 1920 wide: one pixel of the picture the block check reads): said, not judged. A lattice
    # that stands, is new in its frame or came back a block along is judged as anywhere else.
    block_wall_moved: float = 2.0
    block_wall_share: float = 0.5
    # Black, white and one-colour frames, in play: how much of the frame, and
    # for how long. A fade between scenes is black for under two seconds; the
    # world missing behind the HUD (Black Ops III) stays.
    black_share: float = 0.97
    # A black picture has nothing in its black. The walls of an unlit doorway
    # on Black Tuesday, seen up close at levels 3 to 8 (both phones, 149 to
    # 161 s of a run with the apps built at f39fd7b), vary by 1.9 to 3.0
    # levels among their pixels under 16, in the game's own frames and
    # through the encoder; a frame drawn black varies by none.
    black_flat: float = 1.0
    white_share: float = 0.60
    # A washed frame has nothing dark in it at all: the level 5% of it is under.
    washed_darkest: float = 150.0
    uniform_spread: float = 3.0
    # A level's own black (Black Tuesday opens on eight seconds of it, and
    # fades for four) is before the scenario's play; in play five seconds
    # of nothing is a fault.
    blank_seconds: float = 5.0
    # ...but for a level's opening fade from black, counted from the log's
    # "in play at" of that level: Shadows of Evil opens on 5.4 s of black that
    # begins 1.0 s before the log's line (the recording's clock and the
    # loading screen's last frames) and is over 4.4 s after it (Thor, 1 Dec
    # 2026). Black wholly inside this stretch is said, not failed; black that
    # starts later, or is still there at its end, is a fault.
    fade_in_lead: float = 2.0
    fade_in_seconds: float = 15.0
    # Black Ops III's zombies: a player who only walks goes down, and the picture turns red 0.6 to 3.4 s before
    # the log's line that the game ended (GameLog.game_over_at; five runs on the Thor and the Flip). From the
    # player going down the view is the title's last-stand pass, then the Game Over screen, the After Action
    # Report and the lobby: the single-frame checks remark there, as in a fight (`combat_from`), and do not judge.
    down_lead: float = 3.5
    # Missing geometry: regions that had texture (a spread of 6 levels or
    # more inside the region) and from one frame to the next are one flat
    # colour (under 0.8: the encoder leaves 0.2 to 0.5 on a flat field),
    # four or more together, while no more than this share of the picture
    # changed outside them. The sun shadow's wedge changes 0.10 of the rest;
    # a walk up to a dark wall, which goes flat as well, 0.45 to 0.58.
    textured: float = 6.0
    flat: float = 0.8
    # Four together: three went flat twice in a run on Solar with nothing
    # missing (a dark doorway and a bare wall filling them in a turn).
    missing_regions: int = 4
    # A region that went flat is the flat surface beside it slid in when a
    # region one or two across from it had no texture the frame before and was within this many levels
    # of its colour (Solar's bare walls in a turn: 1 to 4 levels apart).
    flat_slid_levels: float = 8.0
    missing_elsewhere: float = 0.2
    missing_events: int = 2
    # Frozen: no new picture for this long while the log says frames were made.
    frozen_seconds: float = 2.0
    # Pacing, from the log. A second is slow under this share of the rate the
    # run was held to, and has a hitch when its longest frame is this long.
    slow_share: float = 0.5
    hitch_ms: int = 250
    # The first visit to a level compiles and reads what it has never seen:
    # for this long into play slow seconds and hitches are said, not failed.
    first_visit_seconds: float = 30.0
    # After that, this share of the seconds may be slow or hitch.
    bad_seconds_share: float = 0.05
    # Pop-in that lasts: seconds after the first visit in which the renderer
    # still stopped to read textures it had not seen, as a share of them.
    lasting_texture_share: float = 0.5
    # A stall of the log's is a second or more without a world frame.
    stall_seconds: float = 1.0


@dataclass
class Finding:
    check: str
    severity: str
    seconds: float        # of the run where the log places it, else of the recording
    text: str
    frame: int = -1       # row of the recording, -1 for a finding from the log
    until: float = None
    count: int = 1

    def as_dict(self):
        return asdict(self)


@dataclass
class Context:
    """Where a recording lies in the run, and which of its seconds are judged."""
    log: object = None
    # Seconds of the run at the recording's first frame.
    offset: float = 0.0
    # With no log: whether the recording is taken as play throughout.
    assume_play: bool = True
    # Seconds of the run from which the scenario has a fight on screen: shots,
    # sparks and explosions light patches for single frames by design, so
    # from here the checks that would take them for faults only remark.
    combat_from: float = None
    # (from, to): loading screens and cutscenes the scenario knows of.
    exempt: tuple = ()
    # Whether it rains where the scenario is: a drop close to the camera is a bar of one frame, not a fault
    # (Thresholds.streak_wide).
    rain: bool = False
    # Whether the map shows a frame of another view now and then, as the PC build does (Thresholds.view_jump_share).
    view_jumps: bool = False
    # Whether the map has a wall of blocks of a block's size (Thresholds.block_wall_moved): a lattice that moves
    # with the picture is the wall.
    block_wall: bool = False

    def run_seconds(self, seconds):
        return seconds + self.offset

    def in_play(self, seconds):
        at = self.run_seconds(seconds)
        if any(start <= at <= end for start, end in self.exempt):
            return False
        if self.log is None or not self.log.seconds:
            return self.assume_play
        return self.log.in_play(at)

    def in_combat(self, seconds):
        return self.combat_from is not None and self.run_seconds(seconds) >= self.combat_from


def _runs(flags):
    """(first, last) rows of each run of true values."""
    padded = np.concatenate(([False], np.asarray(flags, bool), [False]))
    edges = np.flatnonzero(padded[1:] != padded[:-1])
    return [(int(a), int(b) - 1) for a, b in zip(edges[::2], edges[1::2])]


def _grouped(rows, seconds, gap=1.0):
    """Rows less than `gap` seconds apart, as lists: one fault seen over several frames."""
    groups = []
    for row in rows:
        if groups and seconds[row] - seconds[groups[-1][-1]] < gap:
            groups[-1].append(row)
        else:
            groups.append([row])
    return groups


def whole_flicker(m, context, t):
    """Frames whose whole brightness stepped away from both neighbours and back."""
    distinct = np.flatnonzero(m.repeat == 0)
    if len(distinct) < 3:
        return []
    luma = m.luma[distinct].astype(np.float64)
    rise = luma[1:-1] - luma[:-2]
    fall = luma[1:-1] - luma[2:]
    apart = np.abs(luma[:-2] - luma[2:])
    step = np.where(np.sign(rise) == np.sign(fall), np.minimum(np.abs(rise), np.abs(fall)), 0)
    # A patch bright enough to move the mean is the local check's, which
    # says where it is; this one is for a frame in which everything stepped.
    cells = m.cells[distinct].astype(np.float64)
    cell_rise = cells[1:-1] - cells[:-2]
    cell_fall = cells[1:-1] - cells[2:]
    cell_step = np.where(np.sign(cell_rise) == np.sign(cell_fall), np.minimum(np.abs(cell_rise), np.abs(cell_fall)), 0)
    cell_step = cell_step * np.sign(cell_rise) * np.sign(rise)[:, None]
    hits = []
    for hit in np.flatnonzero((step >= t.whole_flash_levels) & (apart <= 0.5 * step)):
        steps = cell_step[hit][~np.isnan(cells[hit + 1])]
        middle = float(np.median(steps))
        if middle > 0 and float(np.percentile(steps, 10)) >= t.whole_flash_even * middle:
            hits.append(int(hit) + 1)
    rows = [int(distinct[hit]) for hit in hits]
    if not rows:
        return []
    levels = [float(step[hit - 1] * np.sign(rise[hit - 1])) for hit in hits]
    # A cut of a level's opening film (The Giant's) is one picture between two black ones: said, not judged.
    cuts = []
    for hit, row in zip(hits, rows):
        start = context.run_seconds(m.seconds[row])
        cuts.append(m.black[distinct[hit - 1]] >= t.black_share and m.black[distinct[hit + 1]] >= t.black_share
                    and _opening_fade(context, t, start, start) is not None)
    strobes = [not cut and _strobing(luma, m.seconds[distinct], hit, abs(level), t)
               for hit, level, cut in zip(hits, levels, cuts)]
    judged = [row for row, cut, strobe in zip(rows, cuts, strobes) if not (cut or strobe)]
    severity = FAIL if len(judged) >= t.whole_flash_events else WARN
    findings = []
    for row, level, cut, strobe in zip(rows, levels, cuts, strobes):
        text = f"the whole frame {'brighter' if level > 0 else 'darker'} by {abs(level):.1f} levels for one frame"
        if cut:
            text += ", between two black frames in the level's opening film: not judged"
        if strobe:
            text += (f", one of a run of alternations between the same levels within {t.strobe_seconds:g} s: "
                     "a strobing light of the game's, said and not judged")
        findings.append(Finding("flicker", NOTE if cut or strobe else severity, context.run_seconds(m.seconds[row]),
                                text, frame=row))
    return findings


def _calm_and_combat(check, rows, m, context, events, weight, describe):
    """Findings for single-frame faults: judged where the scenario is calm, remarked on in a fight."""
    calm = [row for row in rows if not context.in_combat(m.seconds[row])]
    fight = [row for row in rows if context.in_combat(m.seconds[row])]
    severity = FAIL if len(calm) >= events else WARN
    findings = []
    for group in _grouped(calm, m.seconds):
        worst = max(group, key=weight)
        findings.append(Finding(check, severity, context.run_seconds(m.seconds[worst]), describe(group, worst),
                                frame=worst, until=context.run_seconds(m.seconds[group[-1]]), count=len(group)))
    if fight:
        worst = max(fight, key=weight)
        findings.append(Finding(check, NOTE, context.run_seconds(m.seconds[worst]),
                                f"in the fight, where shots and explosions do this by design and it is not judged: "
                                f"{describe(fight, worst)}", frame=worst,
                                until=context.run_seconds(m.seconds[fight[-1]]), count=len(fight)))
    return findings


def _irregular(moments, t):
    """Whether the gaps between these moments (seconds) are not all alike."""
    gaps = np.diff(np.sort(np.asarray(moments, np.float64)))
    return len(gaps) > 0 and float(gaps.max() - gaps.min()) >= t.repeat_irregular


def _strobing(luma, moments, frame, size, t):
    """Whether the frame `frame` of `luma` (of the frames that differ from the one before, `moments` their seconds)
    is one of a run of alternations of a light of the game's: see Thresholds.strobe_seconds."""
    base = luma[frame - 1]
    jumps = [int(i) for i in np.flatnonzero(np.abs(moments[:-1] - moments[frame]) <= t.strobe_seconds)
             if i not in (frame - 1, frame) and abs(luma[i + 1] - luma[i]) >= t.strobe_jump * size
             and min(abs(luma[i] - base), abs(luma[i + 1] - base)) <= t.strobe_level * size]
    return len(jumps) >= t.strobe_jumps and _irregular(moments[sorted(jumps + [frame - 1, frame])], t)


def _place_level(m, row, x, y):
    """The mean brightness of the three by three regions round a place (fractions of the frame) in a frame, or None."""
    across, down = int(x * CELLS[0]), int(y * CELLS[1])
    block = m.cells[row].reshape(CELLS[1], CELLS[0])[max(0, down - 1):down + 2, max(0, across - 1):across + 2]
    block = block[~np.isnan(block)]
    return float(block.mean()) if block.size else None


def _repeating(m, rows, context, t):
    """The rows of `rows` that are one of a series of flashes at one place: see Thresholds.repeat_seconds."""
    if not rows:
        return set()
    aspect = m.size[0] / m.size[1] if m.size[1] else 16 / 9
    pool = [int(row) for row in np.flatnonzero((m.flash >= t.repeat_floor * t.local_flash_share) & (m.repeat == 0))
            if context.in_play(m.seconds[row])]
    series = set()
    for row in rows:
        x, y = m.flash_x[row], m.flash_y[row]
        level = _place_level(m, max(row - 1, 0), x, y)
        kin = []
        for other in pool:
            if other == row or abs(m.seconds[other] - m.seconds[row]) > t.repeat_seconds:
                continue
            if not (m.flash[row] / t.repeat_size <= m.flash[other] <= m.flash[row] * t.repeat_size):
                continue
            if np.hypot((m.flash_x[other] - x) * aspect, m.flash_y[other] - y) > t.repeat_place:
                continue
            before = _place_level(m, max(other - 1, 0), x, y)
            if level is not None and before is not None and abs(before - level) > t.repeat_level:
                continue
            kin.append(other)
        crowded = any(abs(m.seconds[other] - m.seconds[row]) < t.repeat_apart for other in kin)
        if len(kin) >= t.repeat_flashes and not crowded and _irregular(m.seconds[[row] + kin], t):
            series.add(row)
    return series


def local_flicker(m, context, t, whole_rows=()):
    """Patches that differed for one frame alone: a sun shadow lit or lost, a wedge."""
    turning = np.maximum(m.flash_moving, m.moved - m.flash)
    need = t.local_flash_share + t.local_flash_per_moving * turning
    whole = set(whole_rows)
    rows = [int(row) for row in np.flatnonzero(m.flash >= need)
            if row not in whole and context.in_play(m.seconds[row])]

    bars = []
    if context.rain:
        bars = [row for row in rows if m.flash_lit[row] and m.flash_wide[row] <= t.streak_wide
                and m.flash_high[row] * 9 >= t.streak_aspect * m.flash_wide[row] * 16]
        rows = [row for row in rows if row not in bars]

    def describe(group, worst):
        return (f"{len(group)} single-frame patch{'es' if len(group) > 1 else ''}, the largest "
                f"{m.flash[worst] * 100:.1f}% of the frame at {m.flash_x[worst]:.2f},{m.flash_y[worst]:.2f}")

    jumps = []
    if context.view_jumps:
        jumps = [row for row in rows if m.flash[row] >= t.view_jump_share]
        rows = [row for row in rows if row not in jumps]
    series = _repeating(m, [row for row in rows if not context.in_combat(m.seconds[row])], context, t)
    rows = [row for row in rows if row not in series]
    findings = _calm_and_combat("local-flicker", rows, m, context, t.local_flash_events,
                                lambda row: m.flash[row], describe)
    if bars:
        worst = max(bars, key=lambda row: m.flash[row])
        findings.append(Finding("local-flicker", NOTE, context.run_seconds(m.seconds[worst]),
                                f"{len(bars)} bright upright bar{'s' if len(bars) > 1 else ''} where it rains, a drop "
                                f"close to the camera, said and not judged: the largest {m.flash[worst] * 100:.1f}% of "
                                f"the frame, {m.flash_wide[worst] * 100:.0f}% of its width and "
                                f"{m.flash_high[worst] * 100:.0f}% of its height, at "
                                f"{m.flash_x[worst]:.2f},{m.flash_y[worst]:.2f}", frame=worst,
                                until=context.run_seconds(m.seconds[bars[-1]]), count=len(bars)))
    if jumps:
        worst = max(jumps, key=lambda row: m.flash[row])
        findings.append(Finding("local-flicker", NOTE, context.run_seconds(m.seconds[worst]),
                                f"{len(jumps)} frame{'s' if len(jumps) > 1 else ''} of another view (the whole picture, "
                                f"the largest {m.flash[worst] * 100:.0f}%), which the PC build shows too: said and not "
                                "judged", frame=worst, until=context.run_seconds(m.seconds[jumps[-1]]),
                                count=len(jumps)))
    for group in _grouped(sorted(series), m.seconds, t.repeat_seconds):
        worst = max(group, key=lambda row: m.flash[row])
        findings.append(Finding("local-flicker", NOTE, context.run_seconds(m.seconds[worst]),
                                f"{len(group)} single-frame patch{'es' if len(group) > 1 else ''} in a series of "
                                f"flashes at one place, the game's own repeating light, said and not judged: the "
                                f"largest {m.flash[worst] * 100:.1f}% of the frame at "
                                f"{m.flash_x[worst]:.2f},{m.flash_y[worst]:.2f}", frame=worst,
                                until=context.run_seconds(m.seconds[group[-1]]), count=len(group)))
    return findings


def _moves_with_the_picture(m, group, t):
    """Whether a run of lattice frames is a wall of the map: in most of its frames (a repeated frame of the
    recording says nothing) its blocks moved with what is round them since the frame before."""
    rows = [row for row in group if not m.repeat[row]]
    moved = sum(1 for row in rows if m.blocks_moved[row] >= t.block_wall_moved)
    return bool(rows) and moved >= t.block_wall_share * len(rows)


def blocks(m, context, t):
    """Frames with a lattice of blocks left out or drawn alone."""
    rows = [int(row) for row in np.flatnonzero((m.blocks >= t.block_count) & (m.blocks_regular >= t.block_regular)
                                             & (m.blocks_side >= t.block_side_least) & (m.blocks_side <= t.block_side_most))
            if context.in_play(m.seconds[row])]
    groups = _grouped(rows, m.seconds)
    walls = [context.block_wall and _moves_with_the_picture(m, group, t) for group in groups]
    judged = sum(len(group) for group, wall in zip(groups, walls) if not wall)
    severity = FAIL if judged >= t.block_frames else WARN
    findings = []
    for group, wall in zip(groups, walls):
        worst = max(group, key=lambda row: m.blocks[row])
        text = f"a lattice of {int(m.blocks[worst])} blocks {int(m.blocks_side[worst])} px a side, in {len(group)} frames"
        if wall:
            text += ", moving with the picture: the map's own wall of blocks, not judged"
        findings.append(Finding(
            "blocks", NOTE if wall else severity, context.run_seconds(m.seconds[worst]), text,
            frame=worst, until=context.run_seconds(m.seconds[group[-1]]), count=len(group)))
    return findings


def _opening_fade(context, t, start, end):
    """The second a level came into play at, when the stretch from `start` to `end` (seconds of the run) lies in
    its opening fade from black (Thresholds.fade_in_seconds); else None."""
    if context.log is None:
        return None
    for began in context.log.plays_from:
        if began - t.fade_in_lead <= start and end <= began + t.fade_in_seconds:
            return began
    return None


def blank(m, context, t):
    """Black, white-washed and one-colour pictures that stay, in play."""
    findings = []
    play = np.array([context.in_play(seconds) for seconds in m.seconds])
    kinds = (
        ("black", (m.black >= t.black_share) & (m.dark_spread < t.black_flat), "the picture is black"),
        ("white", (m.white >= t.white_share) | (m.darkest >= t.washed_darkest), "the picture is washed white"),
        ("uniform", (m.spread <= t.uniform_spread) & (m.black < t.black_share), "the picture is one flat colour"),
    )
    for check, flags, text in kinds:
        for first, last in _runs(flags & play):
            length = m.seconds[last] - m.seconds[first]
            if length < t.blank_seconds:
                continue
            start, end = context.run_seconds(m.seconds[first]), context.run_seconds(m.seconds[last])
            began = _opening_fade(context, t, start, end) if check == "black" else None
            if began is None:
                findings.append(Finding(check, FAIL, start, f"{text} for {length:.1f} s in play",
                                        frame=(first + last) // 2, until=end, count=last - first + 1))
            else:
                when = f"{abs(start - began):.1f} s {'before' if start < began else 'after'}"
                findings.append(Finding(check, NOTE, start,
                                        f"{text} for {length:.1f} s from {when} the level came into play at "
                                        f"{began:.1f} s: its opening fade from black, not judged",
                                        frame=(first + last) // 2, until=end, count=last - first + 1))
    return findings


def missing_geometry(m, context, t):
    """Regions that were textured and are one flat colour from one frame to the next."""
    across, down = CELLS
    regions = across * down
    texture = np.nan_to_num(m.texture, nan=0.0)
    went_flat = np.zeros(texture.shape, bool)
    went_flat[1:] = (texture[:-1] >= t.textured) & (texture[1:] < t.flat)
    rows = []
    sizes = {}
    colour = np.nan_to_num(m.colour, nan=0.0)
    for row in np.flatnonzero(went_flat.sum(axis=1) >= t.missing_regions):
        if not context.in_play(m.seconds[row]):
            continue
        # A flat wall sliding into a region in a turn, as the edge that was
        # in it slides out, is flat there too: the region beside it was that
        # colour, without texture, the frame before. Geometry that goes missing leaves a
        # colour its neighbours did not have.
        was_flat = (texture[row - 1] < t.textured).reshape(down, across)
        before = colour[row - 1].reshape(down, across, 3)
        now = colour[row].reshape(down, across, 3)
        grid = went_flat[row].reshape(down, across).astype(np.uint8)
        for at_down, at_across in zip(*np.nonzero(grid)):
            beside = (slice(max(0, at_down - 1), at_down + 2), slice(max(0, at_across - 2), at_across + 3))
            alike = np.abs(before[beside] - now[at_down, at_across]).max(axis=2) <= t.flat_slid_levels
            if (alike & was_flat[beside]).any():
                grid[at_down, at_across] = 0
        count, labels, boxes, _ = cv2.connectedComponentsWithStats(grid, connectivity=4)
        largest = 0
        for label in range(1, count):
            area = int(boxes[label, cv2.CC_STAT_AREA])
            # A post or a pillar close by, strafed past, fills a column of
            # regions with its own one colour as the edge that was in them
            # slides out (Solar on the Thor, two columns of five and six
            # regions, 0 to 4 levels apart): geometry that goes missing
            # leaves more than one column's width, and not one colour down it.
            if boxes[label, cv2.CC_STAT_WIDTH] == 1:
                cells = now[labels == label]
                if (cells.max(axis=0) - cells.min(axis=0)).max() <= t.flat_slid_levels:
                    continue
            largest = max(largest, area)
        # A view turning towards a dark wall or the sky goes flat there too,
        # with the rest of the picture moving; where geometry goes missing
        # the rest stands.
        elsewhere = m.moved[row] - max(float(m.flash[row]), largest / regions)
        if largest >= t.missing_regions and elsewhere <= t.missing_elsewhere:
            rows.append(int(row))
            sizes[int(row)] = largest

    def describe(group, worst):
        return f"{sizes[worst]} of {regions} regions went from textured to one flat colour in a frame"

    return _calm_and_combat("missing", rows, m, context, t.missing_events, lambda row: sizes[row], describe)


def frozen(m, context, t):
    """The picture standing still while the log says the game made frames."""
    if context.log is None or not context.log.seconds:
        return []
    made = {row.second: row.frames for row in context.log.seconds}
    distinct = np.flatnonzero(m.repeat == 0)
    findings = []
    times = np.append(m.seconds[distinct], m.seconds[-1])
    for index, row in enumerate(distinct):
        length = times[index + 1] - times[index]
        if length < t.frozen_seconds:
            continue
        start = context.run_seconds(times[index])
        # Every second of it must be play with frames made: a menu and a
        # loading screen stand still by right.
        seconds = range(int(start) + 1, int(start + length))
        judged = context.in_play(times[index]) and context.in_play(times[index + 1])
        if judged and seconds and all(made.get(second, 0) > 0 for second in seconds):
            text = (f"the picture did not change for {length:.1f} s while the game made "
                    f"{sum(made[second] for second in seconds)} frames")
            # The black of a level's opening fade stands still too.
            black = m.black[row] >= t.black_share and m.dark_spread[row] < t.black_flat
            if black and _opening_fade(context, t, start, start + length) is not None:
                findings.append(Finding("frozen", NOTE, start, f"{text}, black, in the level's opening fade: "
                                        "not judged", frame=int(row), until=start + length))
            elif _game_over(context.log, start):
                findings.append(Finding("frozen", NOTE, start, f"{text}, {_game_over(context.log, start)}",
                                        frame=int(row), until=start + length))
            else:
                findings.append(Finding("frozen", FAIL, start, text, frame=int(row), until=start + length))
    return findings


def _game_over(log, seconds):
    """What is said of a fault at this second of the run when it is after the zombies' game ended; else ''."""
    if log is None or log.game_over_at is None or seconds < log.game_over_at:
        return ""
    return (f"after the zombies game ended at {log.game_over_at:.1f} s (the player went down): "
            "the Game Over screen and what follows it, not judged")


def combat_start(combat_from, log, t):
    """The second of the run from which single-frame flashes are remarked and not judged.

    The scenario's own `combat_from`, or sooner by the log. A zombies game that ended began with the player
    going down (Thresholds.down_lead before the log's line), and what the screen shows from then is the
    last-stand view, the Game Over screen, the After Action Report and the lobby. A match's bots fight from
    the second the first of them spawns (GameLog.bots_from), which a scenario's clock only guesses."""
    starts = [combat_from]
    if log is not None and log.game_over_at is not None:
        starts.append(log.game_over_at - t.down_lead)
    if log is not None and log.bots_from is not None:
        starts.append(log.bots_from)
    starts = [start for start in starts if start is not None]
    return min(starts) if starts else None


def from_log(log, t, expect_driver=None, exempt=(), by_hand=False, levels=0):
    """The checks the log alone answers: whether the run ended, its driver, stalls, pacing, pop-in."""
    findings = []
    if levels and len(log.plays_from) < levels:
        # A menu that waited for an input (a first run's Choose Specialist) keeps a scripted run in the lobby, whose
        # frames count as play: the log says it only by the level never coming in.
        findings.append(Finding("no-level", FAIL, 0.0,
                                f"the run never reached its level: the log has {len(log.plays_from)} \"in play at\" "
                                f"line{'s' if len(log.plays_from) != 1 else ''}, the scenario's level is line {levels}: "
                                "a menu stopped the script"))
    if expect_driver and log.driver is not None:
        bundled = log.driver != "system"
        if (expect_driver == "bundled") != bundled:
            findings.append(Finding(
                "driver", FAIL, 0.0,
                f"the run used {'the phone’s own Vulkan driver' if not bundled else log.driver}, not "
                f"{'the Turnip the build carries' if expect_driver == 'bundled' else 'the phone’s own'}: "
                "its picture says nothing of a release"))
    if not log.finished:
        last = log.seconds[-1].second if log.seconds else 0
        # A run somebody played and closed has no closing report either, and is not a run that died.
        findings.append(Finding("unfinished", NOTE if by_hand else FAIL, float(last),
                                f"the log has no closing report: the run stopped or was killed after second {last}"))

    def exempted(seconds):
        return any(start <= seconds <= end for start, end in exempt)

    for stall in log.stalls:
        if exempted(stall.start):
            continue
        if stall.over and stall.length < t.stall_seconds:
            continue
        length = f"{stall.length:.1f} s" if stall.over else "to the end of the log"
        over = _game_over(log, stall.start)
        findings.append(Finding("stall", NOTE if over else FAIL, stall.start,
                                f"no world frame for {length}{', ' + over if over else ''}",
                                until=stall.start + (stall.length or 0.0)))
    if not log.seconds:
        # A build older than MW2_REPORT_SECONDS says when play began and has no line a second.
        if log.finished and log.in_play_at is None:
            findings.append(Finding("no-play", FAIL, 0.0, "the run never reached play: no second of it has a frame of the world"))
        return findings

    rates = sorted(row.frames for row in log.seconds)
    # What the run was held to: the limit when it had one, else what most
    # seconds reached.
    target = log.fps_limit or rates[int(len(rates) * 0.9)]
    first = log.in_play_at if log.in_play_at is not None else log.seconds[0].second
    settled = [row for row in log.seconds if row.second >= first + t.first_visit_seconds and not exempted(row.second)]
    visiting = [row for row in log.seconds if row.second < first + t.first_visit_seconds]

    def bad(row):
        return row.frames < t.slow_share * target or row.longest_ms >= t.hitch_ms

    early = [row for row in visiting if bad(row)]
    if early:
        worst = max(early, key=lambda row: row.longest_ms)
        findings.append(Finding("first-visit", NOTE, float(early[0].second),
                                f"{len(early)} slow seconds in the first {t.first_visit_seconds:.0f} s of play, "
                                f"the longest frame {worst.longest_ms} ms", until=float(early[-1].second), count=len(early)))
    late = [row for row in settled if bad(row)]
    if late:
        worst = max(late, key=lambda row: row.longest_ms)
        slowest = min(late, key=lambda row: row.frames)
        severity = FAIL if len(late) > t.bad_seconds_share * len(settled) else WARN
        findings.append(Finding("pacing", severity, float(late[0].second),
                                f"{len(late)} of {len(settled)} seconds slow or hitching after the first visit: "
                                f"the longest frame {worst.longest_ms} ms (second {worst.second}), "
                                f"the slowest second {slowest.frames} frames of {target} (second {slowest.second})",
                                until=float(late[-1].second), count=len(late)))
    reads = sorted({int(stutter.seconds) for stutter in log.stutters if stutter.textures})
    if reads:
        lasting = [second for second in reads if second >= first + t.first_visit_seconds and not exempted(second)]
        share = len(lasting) / max(1, len(settled))
        severity = FAIL if settled and share > t.lasting_texture_share else NOTE
        findings.append(Finding("pop-in", severity, float(reads[0]),
                                f"textures read for the first time in {len(reads)} seconds of play, {len(lasting)} of "
                                f"them after the first visit ({share * 100:.0f}% of those seconds), the last at {reads[-1]} s",
                                until=float(reads[-1]), count=len(reads)))
    return findings


def from_pictures(m, context, t):
    """Every picture check over one recording's measurements."""
    if len(m) == 0:
        return [Finding("no-picture", FAIL, context.offset, "the recording has no frames")]
    whole = whole_flicker(m, context, t)
    findings = list(whole)
    findings += local_flicker(m, context, t, [finding.frame for finding in whole])
    findings += blocks(m, context, t)
    findings += blank(m, context, t)
    findings += missing_geometry(m, context, t)
    findings += frozen(m, context, t)
    return findings


def verdict(findings):
    return FAIL if any(finding.severity == FAIL for finding in findings) else "PASS"
