#!/usr/bin/env python3
"""Writes a shell script that turns the phone without a hand, through the debug build's DebugGyro receiver.

    python tools/gyro_feed.py <package> <display rotation 0-3> <out.sh> [cycles]

Each cycle is the four turns LookDirectionTest uses: tip the top edge towards the player (look up), tip it away
(look down), turn the phone clockwise seen from above (look right), anticlockwise (look left), each half a degree
in 5 ms of the `nanos` fed, with a mark in logcat (tag GYROSEQ) before it. Between two the phone is put back more
than 250 ms later, which GyroLook takes for a fresh start, so the way back is not a turn. The attitudes are those of
a phone held up in front of a player facing north with the display at <display rotation> (Surface.ROTATION_*; the
AYN Thor's two screens are at 1). Push it as /data/local/tmp/gyro_seq.sh and run it with `adb shell sh`; with
MW2_TRACE_LOOK=1 the runtime logs `look: ... added <right> <down>` for each turn (tools/look_round.py reads them).
"""
import math
import sys


def mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
        aw * bw - ax * bx - ay * by - az * bz,
    )


def about(x, y, z, degrees):
    half = math.radians(degrees) / 2
    return (x * math.sin(half), y * math.sin(half), z * math.sin(half), math.cos(half))


def held(rotation, lean=0.0):
    turns = {1: 90.0, 2: 180.0, 3: -90.0}.get(rotation, 0.0)
    return mul(mul(about(1, 0, 0, lean), about(1, 0, 0, 90)), about(0, 0, 1, turns))


def feed(package, q, nanos):
    return (
        "am broadcast -n %s/com.mw2.recomp.DebugGyro --ef x %.9f --ef y %.9f --ef z %.9f --ef w %.9f --el nanos %d"
        " > /dev/null" % (package, q[0], q[1], q[2], q[3], nanos)
    )


if len(sys.argv) < 4:
    sys.exit(__doc__)
package, rotation, out = sys.argv[1], int(sys.argv[2]), sys.argv[3]
cycles = int(sys.argv[4]) if len(sys.argv) > 4 else 1
base = held(rotation)
moves = [
    ("tip_up", mul(about(1, 0, 0, 0.5), base)),
    ("tip_down", mul(about(1, 0, 0, -0.5), base)),
    ("turn_right", mul(about(0, 0, 1, -0.5), base)),
    ("turn_left", mul(about(0, 0, 1, 0.5), base)),
]

lines = ["#!/system/bin/sh"]
clock = 10_000_000_000
lines.append(feed(package, base, clock))
for _ in range(cycles):
    for name, tilted in moves:
        lines.append("log -t GYROSEQ %s" % name)
        lines.append(feed(package, tilted, clock + 5_000_000))
        clock += 1_000_000_000
        lines.append(feed(package, base, clock))
lines.append("log -t GYROSEQ done")
with open(out, "w", newline="\n") as script:
    script.write("\n".join(lines) + "\n")
print("rotation %d: base %s" % (rotation, ", ".join("%.6f" % v for v in base)))
