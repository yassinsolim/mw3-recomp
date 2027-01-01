"""The read-only STFS container (tools/stfs.py), the console package read
beside it (tools/aw_dlc.py's header), and the tool itself: a LIVE package
of two files made here the way a console writes one, and read back through
everything the tools decide by — the header's numbers, the hash tables
between the data blocks, the chain of the directory's blocks, the entries'
paths with a folder among them, a damaged header, a package of another
game, a copy cut short, and the tool's own run over a folder of packages,
which names each line and can write the title update's patch out of it.
"""
import hashlib
import importlib.util
import io
import os
import struct
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
spec = importlib.util.spec_from_file_location("stfs", ROOT / "tools/stfs.py")
stfs = importlib.util.module_from_spec(spec)
spec.loader.exec_module(stfs)
spec = importlib.util.spec_from_file_location("aw_dlc", ROOT / "tools/aw_dlc.py")
aw_dlc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(aw_dlc)

BLOCK = stfs.BLOCK
PER = stfs.PER_TABLE
AW = 0x41560914
# Where the header ends and the first hash table is: the tool reads the
# first data block at 0xC000 and puts every group's table before its data.
HEADER = 0xC000 - BLOCK


def data_blocks(count):
    """`count` data blocks of filler, each its position's own."""
    return [bytes(block) for block in (bytes(((index * 7 + at) & 0xFF for at in range(BLOCK))) for index in range(count))]


def live(blocks, content=0x000B0000, title=AW, name="Test Package", magic=b"LIVE"):
    """A read-only LIVE package: `blocks` are the whole file's data blocks
    in the order of the file, the folder's own and the files' among them.
    The header is one hash table short of the first data block, every
    group's table is the BLOCK before its data, and the directory's chain
    is named by the header."""
    head = bytearray(magic)
    head += bytearray(HEADER - len(magic))
    struct.pack_into(">I", head, 0x340, HEADER)
    struct.pack_into(">I", head, 0x344, content)
    struct.pack_into(">IIII", head, 0x354, 0x1234ABCD, 3, 2, title)
    # The directory is one block here: the header names the number of its
    # blocks (0x37C, little) and the block it begins at: the directory's
    # own block, the first of the file (0x37E, little).
    struct.pack_into("<H", head, 0x37C, 1)
    head[0x37E:0x381] = struct.pack("<I", 0)[:3]
    head[0x411:0x411 + 2 * len(name)] = name.encode("utf-16-be")
    # The number of the file's data blocks (0x395, big), as the console
    # writes it (aw_dlc's header reads it back).
    struct.pack_into(">I", head, 0x395, len(blocks))
    # The header's own SHA-1, from the content type to its end, as the
    # console writes it (aw_dlc's header checks it).
    head[0x32C:0x340] = hashlib.sha1(head[0x344:HEADER]).digest()
    # Every group's table: one entry a block, its SHA-1 and its number.
    out = head
    for group in range((len(blocks) + PER - 1) // PER):
        group_blocks = blocks[group * PER:(group + 1) * PER]
        table = bytearray(BLOCK)
        for at, block in enumerate(group_blocks):
            entry_at = at * 0x18
            table[entry_at:entry_at + 0x14] = hashlib.sha1(block).digest()
            table[entry_at + 0x15:entry_at + 0x18] = struct.pack(">I", group * PER + at)[1:]
        out += table
        out += b"".join(block for block in group_blocks)
    return bytes(out)


def entry(name, parent, blocks, size, folder=False):
    """A 0x40-byte directory entry: `name`, its folder, its blocks (0x29,
    little) and their first (0x2F, little), its size (0x34, big)."""
    encoded = name.encode("latin-1")
    raw = bytearray(0x40)
    raw[0:len(encoded)] = encoded
    raw[0x28] = len(encoded) | (0x80 if folder else 0) | 0x40  # consecutive
    struct.pack_into("<I", raw, 0x29, blocks)
    struct.pack_into("<I", raw, 0x2F, blocks)
    struct.pack_into(">h", raw, 0x32, parent)
    struct.pack_into(">I", raw, 0x34, size)
    return bytes(raw)


def directory_block(directory):
    """The block a package's directory is kept in: the entries back to back."""
    raw = bytearray(BLOCK)
    for at, entry in enumerate(directory):
        raw[at * 0x40:at * 0x40 + len(entry)] = entry
    return raw


def package_of(content=0x000B0000, title=AW, name="Test Package", magic=b"LIVE"):
    """A package of a folder `content` with two files in it, as a console
    writes one. Returns the bytes."""
    directory = (
        entry("content", -1, 1, 0, folder=True),
        entry("readme.txt", 0, 1, 64),
        entry("image.png", 0, 2, 128),
    )
    # Blocks: the folder's own (whose directory is kept in it), then the
    # two files.
    blocks = data_blocks(3)
    # The directory replaces the folder block's filler: the console keeps
    # it in the folder's own block.
    blocks[0] = directory_block(directory)
    return live(blocks, content=content, title=title, name=name, magic=magic)


def package_of_update(name="Test Update", title=AW, content=aw_dlc.UPDATE):
    """A title update's package: one file, default_mp.xexp, of the content.
    A title update's files are at the top of the package, not in a folder."""
    directory = (
        entry("default_mp.xexp", -1, 1, BLOCK - 4),
    )
    blocks = data_blocks(2)
    blocks[0] = directory_block(directory)
    blocks[1] = b"the game's own patch, held whole in one block" + bytes(BLOCK - 45)
    return live(blocks, content=content, title=title, name=name)


class PackageTest(unittest.TestCase):
    """The container as the tool reads it, from a package it could have been given."""

    def test_a_package_of_two_files_in_a_folder(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder, "test")
            path.write_bytes(package_of())
            package = stfs.Package(str(path))
            self.assertEqual((package.magic, package.content_type, package.title_id), ("LIVE", 0x000B0000, AW))
            self.assertEqual((package.version, package.base_version), (3, 2))
            self.assertEqual(package.name, "Test Package")
            self.assertEqual([package.path(e) for e in package.entries],
                             [os.path.join(*parts) for parts in [("content",), ("content", "readme.txt"), ("content", "image.png")]])
            self.assertEqual([e["size"] for e in package.entries], [0, 64, 128])
            self.assertEqual(package.read(package.entries[1])[:64], package.read(package.entries[1]))
            self.assertTrue(package.entries[0]["folder"])

    def test_a_package_whose_header_tells_of_a_second_kind_of_table_is_refused(self):
        # A CON package (signed, two hash tables a group) is refused with
        # the sentence for it, and a LIVE one whose header says otherwise.
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder, "test")
            path.write_bytes(package_of(magic=b"CON "))
            with self.assertRaises(SystemExit):
                stfs.Package(str(path))

    def test_a_package_that_is_not_live_or_pirs_is_refused(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder, "test")
            path.write_bytes(b"XBOX" + bytes(HEADER))
            with self.assertRaises(SystemExit):
                stfs.Package(str(path))


class HeaderDamageTest(unittest.TestCase):
    """aw_dlc's word for a package that cannot be used."""

    def test_whole_package_is_read(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder, "update")
            path.write_bytes(package_of())
            self.assertEqual(aw_dlc.header(str(path), AW), (0x000B0000, "Test Package", None))

    def test_a_package_of_another_game_is_named(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder, "update")
            path.write_bytes(package_of(title=0x415608CB))
            kind, name, wrong = aw_dlc.header(str(path), AW)
            self.assertEqual((kind, name), (0x000B0000, "Test Package"))
            self.assertEqual(wrong, "is for another game (415608CB), not this one")

    def test_a_damaged_header_is_named(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder, "update")
            raw = bytearray(package_of())
            raw[0x400] ^= 0xFF
            path.write_bytes(bytes(raw))
            kind, name, wrong = aw_dlc.header(str(path), AW)
            self.assertEqual((name, wrong), ("Test Package", "is damaged: copy it again from your console"))

    def test_a_package_cut_short_is_named(self):
        # A copy cut short inside the header reads no package at all; one
        # cut inside the blocks is named as incomplete.
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder, "update")
            full = package_of()
            path.write_bytes(full[:HEADER + 512])
            kind, name, wrong = aw_dlc.header(str(path), AW)
            self.assertEqual((name, wrong), ("Test Package", "is incomplete: copy it again from your console"))

    def test_a_file_that_is_no_package_is_none(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder, "note.txt")
            path.write_text("not a package")
            self.assertIsNone(aw_dlc.header(str(path), AW))
            self.assertIsNone(aw_dlc.header(str(folder), AW))


class ToolTest(unittest.TestCase):
    """aw_dlc's own run: it names what a folder of packages holds."""

    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)

    def run_tool(self, *arguments):
        said = io.StringIO()
        with redirect_stdout(said):
            aw_dlc.main(list(arguments))
        return said.getvalue()

    def test_a_folder_of_packages_is_named(self):
        Path(self.folder.name, "update").write_bytes(package_of_update())
        Path(self.folder.name, "pack").write_bytes(package_of(content=aw_dlc.CONTENT))
        Path(self.folder.name, "note.txt").write_text("not a package")
        said = self.run_tool(self.folder.name)
        self.assertEqual([line.split("\t")[0] for line in said.splitlines()],
                         [f"root {os.path.abspath(self.folder.name)}",
                          f"pack {os.path.join(self.folder.name, 'pack')}",
                          f"update {os.path.join(self.folder.name, 'update')}"])

    def test_a_package_that_cannot_be_used_is_named_with_why(self):
        Path(self.folder.name, "other").write_bytes(package_of_update(name="Another Game", title=0x415608CB))
        Path(self.folder.name, "cut").write_bytes(package_of_update()[:aw_dlc.HEADER + 512])
        said = self.run_tool(self.folder.name)
        self.assertIn(f"bad {os.path.join(self.folder.name, 'other')}\tAnother Game is for another game (415608CB), not this one",
                      said)
        self.assertIn(f"bad {os.path.join(self.folder.name, 'cut')}\tTest Update is incomplete: copy it again from your console",
                      said)

    def test_the_patch_is_written_out_of_the_update(self):
        patch = Path(self.folder.name, "default_mp.xexp")
        Path(self.folder.name, "update").write_bytes(package_of_update())
        self.run_tool(self.folder.name, "--patch", str(patch))
        self.assertEqual(patch.read_bytes()[:45], b"the game's own patch, held whole in one block")
        self.assertEqual(patch.stat().st_size, BLOCK - 4)

    def test_a_patch_asked_of_a_folder_without_an_update_is_refused(self):
        with self.assertRaises(SystemExit):
            self.run_tool(self.folder.name, "--patch", str(Path(self.folder.name, "x.xexp")))

    def test_a_title_that_is_not_eight_hexadecimal_digits_is_refused(self):
        with self.assertRaises(SystemExit):
            self.run_tool(self.folder.name, "--title", "nothex")

    def test_a_folder_that_is_not_there_is_refused(self):
        with self.assertRaises(SystemExit):
            self.run_tool(os.path.join(self.folder.name, "nowhere"))


if __name__ == "__main__":
    unittest.main()
