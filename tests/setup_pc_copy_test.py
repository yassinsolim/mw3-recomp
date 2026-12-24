"""setup\\setup.ps1 run again, without -Iso, after the copy of the Windows game's files from the disc image was
cut short: Ctrl+C, a full disk, an image on a drive that went away.

The disc's files are copied in the order of their names, and the executable is one of the first (on the Modern
Warfare 3 disc: the 17th of 218 files, 0.4 GB in of 8.0 GB), so a copy cut short had it. The script took that
executable for the sign that the copy was done: run again without -Iso it asked for no image, copied nothing, built
the game and left the player a game folder without its zones (the game reports a dirty disc). Given the image it
does finish the copy, files already there being skipped. Now an unfinished copy is marked, and a run without an
image asks for it (the interactive prompt, or "Give the disc image with -Iso" when nobody can type); a folder
copied in full, however it was made, asks for none.

The script's own Test-PcGameCopied and Copy-PcGame run here, with tools/xdvdfs.py reading a disc image made for the
test. Windows only."""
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
FILES = {
    "a_zone.ff": b"early zone " * 400,
    "default.xex": b"the executable",
    "z_zone.ff": b"late zone " * 3000,
}


def image_bytes(files):
    """An XDVDFS image whose root holds `files` (name: bytes), as tools/xdvdfs.py reads one."""
    names = sorted(files)
    root = bytearray()
    first = 34
    sectors = []
    for name in names:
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
    return bytes(image), sectors


DRIVER = r"""
param([string]$Setup, [string]$Repo, [string]$Mode, [string]$Iso, [string]$Python)
$ErrorActionPreference = 'Stop'
$ast = [System.Management.Automation.Language.Parser]::ParseFile($Setup, [ref]$null, [ref]$null)
foreach ($f in $ast.FindAll({ param($n) $n -is [System.Management.Automation.Language.FunctionDefinitionAst] }, $true)) {
    if ($f.Name -in 'Step', 'Note', 'Warn', 'Exec', 'Test-PcGameCopied', 'Copy-PcGame') { . ([scriptblock]::Create($f.Extent.Text)) }
}
$Clock = [Diagnostics.Stopwatch]::StartNew()
$Logs = Join-Path $Repo 'logs'; New-Item -ItemType Directory -Force $Logs | Out-Null
$PcFolder = Join-Path $Repo 'out\pc'
$pcGame = Join-Path $PcFolder 'game'
if ($Mode -eq 'copy') {
    # As step 6 does it.
    New-Item -ItemType Directory -Force $pcGame | Out-Null
    Copy-PcGame $pcGame
} else {
    # As the script asks for the image: $ForPc is true here.
    if (Test-PcGameCopied) { 'copied' } else { 'asks for the image' }
}
"""


@unittest.skipUnless(POWERSHELL, "Windows PowerShell is not here")
class UnfinishedPcCopyTest(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.repo = self.dir / "repo"
        (self.repo / "tools").mkdir(parents=True)
        shutil.copy(ROOT / "tools/xdvdfs.py", self.repo / "tools/xdvdfs.py")
        image, sectors = image_bytes(FILES)
        self.iso = self.dir / "disc.iso"
        self.iso.write_bytes(image)
        # The same image cut off inside its last file, as a copy off a drive that went away is.
        self.cut = self.dir / "cut.iso"
        self.cut.write_bytes(image[:(sectors[-1] + 1) * SECTOR])
        self.driver = self.dir / "driver.ps1"
        self.driver.write_text(DRIVER, encoding="utf-8-sig")
        self.game = self.repo / "out/pc/game"

    def drive(self, mode, iso=None):
        run = subprocess.run(
            [POWERSHELL, "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", str(self.driver),
             "-Setup", str(ROOT / "setup/setup.ps1"), "-Repo", str(self.repo), "-Mode", mode,
             "-Python", sys.executable, *(("-Iso", str(iso)) if iso else ())],
            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=120)
        return run.returncode, run.stdout

    def copy(self, iso):
        return self.drive("copy", iso)

    def asks_for_the_image(self):
        code, output = self.drive("check")
        self.assertEqual(code, 0, output)
        return "asks for the image" in output

    def assertWholeGame(self):
        for name, data in FILES.items():
            self.assertEqual((self.game / name).read_bytes(), data, name)

    def cut_short(self):
        """The first run, whose copy stops after the executable."""
        code, output = self.copy(self.cut)
        self.assertNotEqual(code, 0, output)
        self.assertTrue((self.game / "default.xex").exists(), "the executable is copied before the cut")
        late = self.game / "z_zone.ff"
        self.assertFalse(late.exists() and late.read_bytes() == FILES["z_zone.ff"])

    def test_a_copy_in_full_asks_for_no_image(self):
        code, output = self.copy(self.iso)
        self.assertEqual(code, 0, output)
        self.assertWholeGame()
        self.assertFalse(self.asks_for_the_image())

    def test_nothing_copied_asks_for_the_image(self):
        self.assertTrue(self.asks_for_the_image())

    def test_a_copy_cut_short_asks_for_the_image_again(self):
        self.cut_short()
        self.assertTrue(self.asks_for_the_image())

    def test_run_again_with_the_image_finishes_the_copy(self):
        self.cut_short()
        code, output = self.copy(self.iso)
        self.assertEqual(code, 0, output)
        self.assertWholeGame()
        self.assertFalse(self.asks_for_the_image())

    def test_a_folder_copied_in_full_before_this_check_asks_for_no_image(self):
        # A player's game folder from an earlier setup: all its files, nothing else marking it.
        self.game.mkdir(parents=True)
        for name, data in FILES.items():
            (self.game / name).write_bytes(data)
        self.assertFalse(self.asks_for_the_image())

    def test_the_game_folder_holds_only_the_discs_files(self):
        self.cut_short()
        code, output = self.copy(self.iso)
        self.assertEqual(code, 0, output)
        self.assertEqual(sorted(p.name for p in self.game.iterdir()), sorted(FILES))

    def test_the_script_asks_through_the_function(self):
        text = (ROOT / "setup/setup.ps1").read_text(encoding="utf-8")
        self.assertIn("-not (Test-PcGameCopied)", text)
        self.assertIn("Copy-PcGame $pcGame", text)


if __name__ == "__main__":
    unittest.main()
