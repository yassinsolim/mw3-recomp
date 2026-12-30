"""setup\\setup.ps1 run again, without -InstallIso, after the copy of Advanced Warfare's (or Ghosts') install disc
was cut short: Ctrl+C, a full disk, an image on a drive that went away.

The install disc's content packages are copied into aw\\install (ghosts\\install), file by file and each in place,
and the script took a package's name in that folder for the sign that it was there. A package cut short in the
middle has its name, so a run without -InstallIso asked for no image, copied nothing and left the game a package
the runtime refuses as cut short (runtime/kernel/volume.cpp): the game disc does not start without it, and running
setup again never mended it. Given the image it does finish the copy, files already there being skipped. Now a copy
of the install disc that did not finish is marked, and a run without the image asks for it (the interactive prompt,
or "Give the install disc's image with -InstallIso" when nobody can type); packages copied in full, however they
were made, ask for none.

The script's own Test-InstallCopied and Copy-InstallDisc run here, with tools/xdvdfs.py reading a disc image made
for the test. Windows only."""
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


DRIVER = r"""
param([string]$Setup, [string]$Repo, [string]$Mode, [string]$InstallIso, [string]$Python, [switch]$GameOnly)
$ErrorActionPreference = 'Stop'
$ast = [System.Management.Automation.Language.Parser]::ParseFile($Setup, [ref]$null, [ref]$null)
foreach ($f in $ast.FindAll({ param($n) $n -is [System.Management.Automation.Language.FunctionDefinitionAst] }, $true)) {
    if ($f.Name -in 'Step', 'Note', 'Warn', 'Exec', 'Test-InstallCopied', 'Copy-InstallDisc') { . ([scriptblock]::Create($f.Extent.Text)) }
}
$Clock = [Diagnostics.Stopwatch]::StartNew()
$Logs = Join-Path $Repo 'logs'; New-Item -ItemType Directory -Force $Logs | Out-Null
$GameName = 'Advanced Warfare'
# As step 1 sets them for Advanced Warfare.
$InstallFolder = Join-Path $Repo 'aw\install'
$InstallPackages = @('41560914051BF3C0', '4156091407406280')
$LanguageFolder = Join-Path $Repo 'aw\languages'
$Languages = @('french', 'german', 'italian', 'polish', 'portuguese', 'russian', 'spanish', 'spanishna')
$InstallPath = 'content/0000000000000000/41560914/00000002/'
# As the script asks for the image: $Aw is true.
$needInstallIso = -not $GameOnly -and -not (Test-InstallCopied)
if ($Mode -eq 'copy') {
    # As step 3 does it.
    Copy-InstallDisc $needInstallIso
} elseif ($needInstallIso) { 'asks for the image' } else { 'copied' }
"""


@unittest.skipUnless(POWERSHELL, "Windows PowerShell is not here")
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
        self.driver = self.dir / "driver.ps1"
        self.driver.write_text(DRIVER, encoding="utf-8-sig")
        self.install = self.repo / "aw/install" / PACKAGES
        self.languages = self.repo / "aw/languages"

    def drive(self, mode, iso=None, game_only=False):
        run = subprocess.run(
            [POWERSHELL, "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", str(self.driver),
             "-Setup", str(ROOT / "setup/setup.ps1"), "-Repo", str(self.repo), "-Mode", mode,
             "-Python", sys.executable, *(("-InstallIso", str(iso)) if iso else ()), *(("-GameOnly",) if game_only else ())],
            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=120)
        return run.returncode, run.stdout

    def copy(self, stop=None):
        stopfile = self.tools / "stop.txt"
        if stop:
            stopfile.write_text(stop)
        try:
            return self.drive("copy", self.iso)
        finally:
            stopfile.unlink(missing_ok=True)

    def asks_for_the_image(self):
        code, output = self.drive("check")
        self.assertEqual(code, 0, output)
        return "asks for the image" in output

    def assertWholeCopy(self):
        for path, data in FILES.items():
            where = self.repo / "aw/install" / path if path.startswith(PACKAGES) else self.languages / path
            self.assertEqual(where.read_bytes(), data, path)

    def cut_short(self, stop="4156091407406280"):
        """The first run, whose copy stops in the middle of a file: the disk is full."""
        code, output = self.copy(stop)
        self.assertNotEqual(code, 0, output)
        log = "extract_install_packages.log" if stop.startswith("4156") else "extract_languages.log"
        self.assertIn("No space left", (self.repo / "logs" / log).read_text("utf-8-sig"))

    def test_a_copy_in_full_asks_for_no_image(self):
        code, output = self.copy()
        self.assertEqual(code, 0, output)
        self.assertWholeCopy()
        self.assertFalse(self.asks_for_the_image())

    def test_nothing_copied_asks_for_the_image(self):
        self.assertTrue(self.asks_for_the_image())

    def test_a_package_cut_short_asks_for_the_image_again(self):
        self.cut_short()
        self.assertTrue((self.install / "4156091407406280").exists(), "the package's name is there, half of it")
        self.assertTrue(self.asks_for_the_image())

    def test_languages_cut_short_ask_for_the_image_again(self):
        self.cut_short("german/vo.pak")
        self.assertTrue(self.asks_for_the_image())

    def test_run_again_with_the_image_finishes_the_copy(self):
        self.cut_short()
        code, output = self.copy()
        self.assertEqual(code, 0, output)
        self.assertWholeCopy()
        self.assertFalse(self.asks_for_the_image())

    def test_packages_copied_in_full_before_this_check_ask_for_no_image(self):
        # A player's install folder from an earlier setup: both packages, nothing else marking it.
        self.install.mkdir(parents=True)
        for path, data in FILES.items():
            if path.startswith(PACKAGES):
                (self.repo / "aw/install" / path).write_bytes(data)
        self.assertFalse(self.asks_for_the_image())

    def test_a_game_only_run_with_the_image_leaves_a_cut_package_marked(self):
        # setup.cmd -GameOnly -InstallIso <image> after the cut copy: -GameOnly copies no packages, so the half
        # one is still half, and the next full run must still ask for the image to finish it.
        self.cut_short()
        code, output = self.drive("copy", self.iso, game_only=True)
        self.assertEqual(code, 0, output)
        self.assertNotEqual((self.install / "4156091407406280").read_bytes(), FILES[PACKAGES + "4156091407406280"])
        self.assertTrue(self.asks_for_the_image())

    def test_the_install_folder_holds_only_the_packages(self):
        self.cut_short()
        code, output = self.copy()
        self.assertEqual(code, 0, output)
        self.assertEqual(sorted(p.name for p in (self.repo / "aw/install").rglob("*") if p.is_file()),
                         sorted(path.rsplit("/", 1)[1] for path in FILES if path.startswith(PACKAGES)))

    def test_the_script_asks_through_the_functions(self):
        text = (ROOT / "setup/setup.ps1").read_text(encoding="utf-8")
        self.assertIn("-not (Test-InstallCopied)", text)
        self.assertIn("Copy-InstallDisc $needInstallIso", text)


if __name__ == "__main__":
    unittest.main()
