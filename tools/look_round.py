#!/usr/bin/env python3
"""One measuring round of looking in a running game with MW2_TRACE_LOOK=1: four finger swipes on the right half
of the screen, then the four turns of the phone that gyro_feed.py's script feeds through the debug build's DebugGyro.
Prints, for each, the degrees the view was told to turn, summed from the runtime's `look: ... added <right> <down>`
lines between two marks, and which way that is. Needs a debug build of the app, in a level the player can look
around in, with Gyroscope aiming on for the turns of the phone to count.

    python tools/look_round.py --device <serial> --label <name> --out <folder> [--no-gyro] [--no-finger]
        [--adb <path to adb>]

Run `python tools/gyro_feed.py <package> <display rotation> gyro_seq.sh`, push it as /data/local/tmp/gyro_seq.sh
first. The swipes are a fifth of the screen's height long (200 px on 1080) on the right half of a landscape screen.
"""
import argparse
import re
import subprocess
import sys
import time

parser = argparse.ArgumentParser()
parser.add_argument("--device", required=True)
parser.add_argument("--label", required=True)
parser.add_argument("--out", required=True)
parser.add_argument("--adb", default="adb")
parser.add_argument("--no-gyro", action="store_true")
parser.add_argument("--no-finger", action="store_true")
arguments = parser.parse_args()


def adb(*args):
    return subprocess.run(
        [arguments.adb, "-s", arguments.device, *args], capture_output=True, check=True,
    ).stdout.decode("utf-8", "replace")


size = re.search(r"(\d+)x(\d+)", adb("shell", "wm", "size"))
width, height = sorted((int(size.group(1)), int(size.group(2))), reverse=True)

adb("logcat", "-c")
if not arguments.no_finger:
    x, y, run = int(width * 0.65), int(height * 0.74), int(height * 0.185)
    for name, (x0, y0, x1, y1) in [
        ("finger_up", (x, y, x, y - run)), ("finger_down", (x, y - run, x, y)),
        ("finger_right", (x - run // 2, y - run // 2, x + run // 2, y - run // 2)),
        ("finger_left", (x + run // 2, y - run // 2, x - run // 2, y - run // 2)),
    ]:
        adb("shell", "log -t GYROSEQ %s; input swipe %d %d %d %d 250; sleep 0.6" % (name, x0, y0, x1, y1))
if not arguments.no_gyro:
    adb("shell", "sh /data/local/tmp/gyro_seq.sh")
time.sleep(0.8)
text = adb("logcat", "-d")
with open("%s/%s.logcat.txt" % (arguments.out, arguments.label), "w", encoding="utf-8") as log:
    log.write(text)

marks = []
for line in text.splitlines():
    m = re.search(r"GYROSEQ\s*:\s*(\w+)", line)
    if m:
        marks.append([m.group(1), 0.0, 0.0, 0])
        continue
    m = re.search(r"look: yaw \S+ pitch \S+ added (\S+) (\S+)", line)
    if m and marks:
        right, down = float(m.group(1)), float(m.group(2))
        if abs(right) > 1e-3 or abs(down) > 1e-3:
            marks[-1][1] += right
            marks[-1][2] += down
            marks[-1][3] += 1


def word(value, positive, negative):
    return positive if value > 0.05 else negative if value < -0.05 else "-"


print("== %s" % arguments.label)
for name, right, down, count in marks:
    if name == "done":
        continue
    print("%-12s right %+8.3f  down %+8.3f   %-5s %-5s (%d lines)" % (
        name, right, down, word(down, "DOWN", "UP"), word(right, "RIGHT", "LEFT"), count))
sys.exit(0)
