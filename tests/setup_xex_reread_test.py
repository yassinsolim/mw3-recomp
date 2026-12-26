"""setup\\setup.ps1 run a second time with the right disc image, after a first run left an executable in the
disc's folder that this port refuses: the image of another game or pressing, the install disc's for Advanced
Warfare, or a copy cut short when the first run was stopped or the disk filled up.

The executable is read out of the image only when the disc's folder has none, so the refused one stayed and
was refused again by every later run, whatever image it was given, until the player found the file and deleted
it (setup.sh deletes one it refuses for this reason). Given an image, the script reads the executable out of it
again in place of one it refuses; given none, it leaves the file alone, as before.

The script's own Exec and Read-DiscXex run here, with tools/xdvdfs.py reading a disc image made for the test;
the port's check of an executable stands in as a comparison with the image's bytes. Windows only."""
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
POWERSHELL = shutil.which("powershell")
SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
GOOD = b"the disc build this port supports"


def write_image(path, files):
    """An XDVDFS image whose root holds `files` (name: bytes), as tools/xdvdfs.py reads one."""
    names = sorted(files)
    root = bytearray()
    first = 34
    sectors = []
    for i, name in enumerate(names):
        sectors.append(first)
        first += max(1, -(-len(files[name]) // SECTOR))
    for i, name in enumerate(names):
        entry = struct.pack("<HHIIBB", 0, 0, sectors[i], len(files[name]), 0x20, len(name)) + name.encode()
        entry += b"\xff" * (-len(entry) % 4)
        # Each entry's right-hand neighbour is the next one, in 4-byte units.
        right = (len(root) + len(entry)) // 4 if i + 1 < len(names) else 0
        root += entry[:2] + struct.pack("<H", right) + entry[4:]
    image = bytearray(first * SECTOR)
    vd = 32 * SECTOR
    image[vd:vd + 20] = MAGIC
    struct.pack_into("<II", image, vd + 0x14, 33, len(root))
    image[vd + 0x7EC:vd + 0x800] = MAGIC
    image[33 * SECTOR:33 * SECTOR + len(root)] = root
    for i, name in enumerate(names):
        image[sectors[i] * SECTOR:sectors[i] * SECTOR + len(files[name])] = files[name]
    path.write_bytes(bytes(image))


DRIVER = r"""
param([string]$Setup, [string]$Repo, [string]$Iso, [string]$Python, [string]$Good)
$ErrorActionPreference = 'Stop'
$ast = [System.Management.Automation.Language.Parser]::ParseFile($Setup, [ref]$null, [ref]$null)
foreach ($f in $ast.FindAll({ param($n) $n -is [System.Management.Automation.Language.FunctionDefinitionAst] }, $true)) {
    if ($f.Name -in 'Step', 'Note', 'Warn', 'Exec', 'Read-DiscXex') { . ([scriptblock]::Create($f.Extent.Text)) }
}
$Clock = [Diagnostics.Stopwatch]::StartNew()
$Disc = 'mw3'; $GameName = 'Modern Warfare 3'
$Logs = Join-Path $Repo 'logs'; New-Item -ItemType Directory -Force $Logs | Out-Null
# The port's check: tools/check_mw3_xex.py and the others, here the image's bytes.
function Test-Xex($python, $t) {
    $xex = Join-Path $Repo "$Disc/$($t.Xex).xex"
    if ([IO.File]::ReadAllText($xex) -ne $Good) { throw "$($t.Xex).xex is not a disc build this port supports" }
    "$($t.Xex).xex: supported"
}
$t = @{ Xex = 'default' }
Read-DiscXex $t
Test-Xex $Python $t
"""


@unittest.skipUnless(POWERSHELL, "Windows PowerShell is not here")
class RereadRefusedXexTest(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.repo = self.dir / "repo"
        (self.repo / "tools").mkdir(parents=True)
        shutil.copy(ROOT / "tools/xdvdfs.py", self.repo / "tools/xdvdfs.py")
        self.iso = self.dir / "right disc.iso"
        write_image(self.iso, {"default.xex": GOOD, "default_mp.xex": b"mp"})
        self.driver = self.dir / "driver.ps1"
        self.driver.write_text(DRIVER, encoding="utf-8-sig")
        self.xex = self.repo / "mw3/default.xex"

    def setup_with(self, iso):
        run = subprocess.run(
            [POWERSHELL, "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", str(self.driver),
             "-Setup", str(ROOT / "setup/setup.ps1"), "-Repo", str(self.repo), "-Python", sys.executable,
             "-Good", GOOD.decode(), *(("-Iso", str(iso)) if iso else ())],
            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=120)
        return run.returncode, run.stdout

    def left_by_the_first_run(self, data):
        self.xex.parent.mkdir(parents=True)
        self.xex.write_bytes(data)

    def test_first_run(self):
        code, output = self.setup_with(self.iso)
        self.assertEqual(code, 0, output)
        self.assertEqual(self.xex.read_bytes(), GOOD)

    def test_another_discs_executable_is_read_again_from_the_right_image(self):
        self.left_by_the_first_run(b"the install disc's default.xex")
        code, output = self.setup_with(self.iso)
        self.assertEqual(code, 0, output)
        self.assertEqual(self.xex.read_bytes(), GOOD)

    def test_a_copy_cut_short_is_read_again(self):
        self.left_by_the_first_run(GOOD[:10])
        code, output = self.setup_with(self.iso)
        self.assertEqual(code, 0, output)
        self.assertEqual(self.xex.read_bytes(), GOOD)

    def test_without_an_image_a_refused_one_is_left_alone(self):
        self.left_by_the_first_run(b"someone's own build")
        code, output = self.setup_with(None)
        self.assertNotEqual(code, 0, output)
        self.assertIn("not a disc build this port supports", output)
        self.assertEqual(self.xex.read_bytes(), b"someone's own build")

    def test_a_supported_one_is_not_read_again(self):
        self.left_by_the_first_run(GOOD)
        before = self.xex.stat().st_mtime_ns
        code, output = self.setup_with(self.iso)
        self.assertEqual(code, 0, output)
        self.assertNotIn("extract default.xex", output)
        self.assertEqual(self.xex.stat().st_mtime_ns, before)


if __name__ == "__main__":
    unittest.main()
