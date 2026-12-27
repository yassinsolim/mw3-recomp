"""setup/setup.sh run again, with or without --install-iso, after the copy of Advanced Warfare's (or Ghosts') install
disc was cut short: Ctrl+C, a full disk, an image on a drive that went away.

The install disc's content packages are copied into aw/install (ghosts/install), file by file and each in place,
and the script took a package's name in that folder for the sign that it was there (missing_install_packages). A
package cut short in the middle has its name, so a run with --install-iso did not copy it again, and a run without
it pushed the half package to the phone's dlc folder, where the runtime refuses it as cut short
(runtime/kernel/volume.cpp): the game disc does not start without it, and running setup again never mended it. Now
a copy of the install disc that did not finish is marked beside the folder, and until it has, no package counts as
there: --install-iso copies them again (files already whole are skipped) and a run without it pushes none; packages
copied in full, however they were made, are taken as before.

The script's own missing_install_packages and copy_install_disc run here in bash, with tools/xdvdfs.py reading a disc
image made for the test. Needs bash and python3 (Linux, WSL, Git for Windows)."""
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SETUP = ROOT / "setup/setup.sh"
BASH = shutil.which("bash")
SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
PACKAGES = "content/0000000000000000/41560914/00000002/"
FILES = {
    PACKAGES + "41560914051BF3C0": b"first package " * 300,
    PACKAGES + "4156091407406280": b"second package " * 3000,
    "french/vo.pak": b"voix " * 200,
    "german/vo.pak": b"stimmen " * 200,
}

# tools/xdvdfs.py as a full disk leaves it: the file named in stop.txt is written half, then the copy fails.
STOPPING = r'''
import os, sys
here = os.path.dirname(os.path.abspath(__file__))
source = open(os.path.join(here, "xdvdfs_real.py")).read()
body, main = source.split('if __name__ == "__main__":')
tool = {"__name__": "xdvdfs", "__file__": __file__}
exec(body, tool)
whole = tool["XDvdFs"].extract
stop = os.path.join(here, "stop.txt")
def extract(self, sector, size, dest):
    if os.path.exists(stop) and dest.replace("\\", "/").endswith(open(stop).read().strip()):
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        self.f.seek(self.base + sector * tool["SECTOR"])
        with open(dest, "wb") as o:
            o.write(self.f.read(size // 2))
        raise OSError(28, "No space left on device")
    whole(self, sector, size, dest)
tool["XDvdFs"].extract = extract
exec("if True:" + main, tool)
'''


def image_bytes(files):
    """An XDVDFS image holding `files` (path: bytes, folders by '/'), as tools/xdvdfs.py reads one."""
    tree = {}
    for path, data in files.items():
        node = tree
        *folders, name = path.split("/")
        for folder in folders:
            node = node.setdefault(folder, {})
        node[name] = data
    image = bytearray(34 * SECTOR)

    def place(data):
        at = len(image) // SECTOR
        image.extend(data + b"\0" * (-len(data) % SECTOR))
        return at

    def table(node):
        names = sorted(node)
        placed = {}
        # Files in the order of their names; a folder's table after what it holds.
        for name in names:
            if isinstance(node[name], dict):
                placed[name] = table(node[name]) + (0x10,)
            else:
                placed[name] = (place(node[name]), len(node[name]), 0x20)
        raw = bytearray()
        for i, name in enumerate(names):
            sector, size, attr = placed[name]
            entry = struct.pack("<HHIIBB", 0, 0, sector, size, attr, len(name)) + name.encode()
            entry += b"\xff" * (-len(entry) % 4)
            right = (len(raw) + len(entry)) // 4 if i + 1 < len(names) else 0
            raw += entry[:2] + struct.pack("<H", right) + entry[4:]
        return place(bytes(raw)), len(raw)

    root, size = table(tree)
    vd = 32 * SECTOR
    image[vd:vd + 20] = MAGIC
    struct.pack_into("<II", image, vd + 0x14, root, size)
    image[vd + 0x7EC:vd + 0x800] = MAGIC
    return bytes(image)


def function(name):
    """The text of one of setup.sh's functions (it starts at the margin and ends with a closing brace there)."""
    found = re.search(r"^%s\(\) \{.*?^\}\n" % name, SETUP.read_text(encoding="utf-8"), re.S | re.M)
    if not found:
        raise AssertionError(f"setup.sh has no function {name}")
    return found.group(0)


def definition(line):
    """A one-line function of setup.sh's."""
    found = re.search(r"^%s.*\n" % re.escape(line), SETUP.read_text(encoding="utf-8"), re.M)
    if not found:
        raise AssertionError(f"setup.sh has no line {line}")
    return found.group(0)


# Run by bash: `$1` is the mode, the paths come as variables. As step 1 sets them for Advanced Warfare.
DRIVER = r"""
set -euo pipefail
START=$(date +%s)
@HELPERS@
python3() { "$PYTHON" "$@"; }
LOGS=$REPO/logs; mkdir -p "$LOGS"
GAME_NAME='Advanced Warfare'
INSTALL_FOLDER=$REPO/aw/install
INSTALL_PACKAGES=(41560914051BF3C0 4156091407406280)
LANGUAGE_FOLDER=$REPO/aw/languages
LANGUAGES=(french german italian polish portuguese russian spanish spanishna)
INSTALL_PATH=content/0000000000000000/41560914/00000002/
INSTALL_WHAT='the two content packages'; INSTALL_SIZE='4 GB'
@FUNCTIONS@
case "$MODE" in
    copy) copy_install_disc ;;
    missing) echo "missing: $(missing_install_packages | paste -sd' ')" ;;
esac
"""


@unittest.skipUnless(BASH and shutil.which("git"), "bash is not here")
class UnfinishedInstallCopyTest(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.repo = self.dir / "repo"
        self.tools = self.repo / "tools"
        self.tools.mkdir(parents=True)
        shutil.copy(ROOT / "tools/xdvdfs.py", self.tools / "xdvdfs_real.py")
        (self.tools / "xdvdfs.py").write_text(STOPPING, encoding="utf-8")
        self.iso = self.dir / "install.iso"
        self.iso.write_bytes(image_bytes(FILES))
        helpers = "".join(definition(line) for line in ("step()", "note()", "warn()", "die()")) + function("logged")
        functions = definition("INSTALL_UNFINISHED=") + "".join(function(name) for name in ("missing_install_packages", "copy_install_disc"))
        self.driver = self.dir / "driver.sh"
        self.driver.write_text(DRIVER.replace("@HELPERS@", helpers).replace("@FUNCTIONS@", functions), encoding="utf-8", newline="\n")
        self.install = self.repo / "aw/install" / PACKAGES
        self.languages = self.repo / "aw/languages"

    def drive(self, mode):
        run = subprocess.run(
            [BASH, self.driver.as_posix()], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, text=True, timeout=120,
            env={"PATH": os.environ["PATH"], "MODE": mode, "REPO": self.repo.as_posix(),
                 "INSTALL_ISO": self.iso.as_posix(), "PYTHON": Path(sys.executable).as_posix()})
        return run.returncode, run.stdout

    def copy(self, stop=None):
        stopfile = self.tools / "stop.txt"
        if stop:
            stopfile.write_text(stop)
        try:
            return self.drive("copy")
        finally:
            stopfile.unlink(missing_ok=True)

    def missing(self):
        code, output = self.drive("missing")
        self.assertEqual(code, 0, output)
        return output.split("missing:")[1].split()

    def assertWholeCopy(self):
        for path, data in FILES.items():
            where = self.repo / "aw/install" / path if path.startswith(PACKAGES) else self.languages / path
            self.assertEqual(where.read_bytes(), data, path)

    def cut_short(self, stop="4156091407406280"):
        """The first run, whose copy stops in the middle of a file: the disk is full."""
        code, output = self.copy(stop)
        self.assertNotEqual(code, 0, output)
        log = "extract_install_packages.log" if stop.startswith("4156") else "extract_languages.log"
        self.assertIn("No space left", (self.repo / "logs" / log).read_text("utf-8"))

    def test_a_copy_in_full_leaves_no_package_missing(self):
        code, output = self.copy()
        self.assertEqual(code, 0, output)
        self.assertWholeCopy()
        self.assertEqual(self.missing(), [])

    def test_nothing_copied_misses_both_packages(self):
        self.assertEqual(self.missing(), ["41560914051BF3C0", "4156091407406280"])

    def test_a_package_cut_short_is_missing_still(self):
        self.cut_short()
        self.assertTrue((self.install / "4156091407406280").exists(), "the package's name is there, half of it")
        self.assertNotEqual(self.missing(), [])

    def test_languages_cut_short_leave_the_copy_unfinished(self):
        self.cut_short("german/vo.pak")
        self.assertNotEqual(self.missing(), [])

    def test_run_again_with_the_image_finishes_the_copy(self):
        self.cut_short()
        code, output = self.copy()
        self.assertEqual(code, 0, output)
        self.assertWholeCopy()
        self.assertEqual(self.missing(), [])

    def test_packages_copied_in_full_before_this_check_are_taken_as_there(self):
        # A player's install folder from an earlier setup: both packages, nothing else marking it.
        self.install.mkdir(parents=True)
        for path, data in FILES.items():
            if path.startswith(PACKAGES):
                (self.repo / "aw/install" / path).write_bytes(data)
        self.assertEqual(self.missing(), [])

    def test_the_install_folder_holds_only_the_packages(self):
        # What goes to the phone is every file in it (adb push of aw/install).
        self.cut_short()
        code, output = self.copy()
        self.assertEqual(code, 0, output)
        self.assertEqual(sorted(p.name for p in (self.repo / "aw/install").rglob("*") if p.is_file()),
                         sorted(path.rsplit("/", 1)[1] for path in FILES if path.startswith(PACKAGES)))

    def test_the_script_runs_the_function_and_pushes_nothing_of_an_unfinished_copy(self):
        text = SETUP.read_text(encoding="utf-8")
        self.assertIn('[ -z "$INSTALL_ISO" ] || copy_install_disc', text)
        self.assertIn('[ -d "$LANGUAGE_FOLDER" ] && [ ! -f "$INSTALL_UNFINISHED" ]', text)


if __name__ == "__main__":
    unittest.main()
