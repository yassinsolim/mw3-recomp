package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assume
import org.junit.Test
import java.io.File
import java.io.InputStream
import java.security.MessageDigest

/**
 * PackageCheck against packages made here, header and hashes and all: a
 * console's own are the player's and no test's fixture. One case for each
 * thing a copied folder was seen or expected to hold: a whole package, a
 * file that is none, another game's, another kind, a damaged header, a
 * damaged block, a copy that stopped part-way, a title update.
 */
class PackageCheckTest {
    private val block = 0x1000
    private val game = 0x41560914
    private val content = 2
    private val update = 0x000B0000

    private fun put(data: ByteArray, at: Int, value: Int) {
        for (i in 0 until 4) data[at + i] = (value shr (24 - 8 * i)).toByte()
    }

    private fun sha1(data: ByteArray, from: Int, length: Int): ByteArray =
        MessageDigest.getInstance("SHA-1").apply { update(data, from, length) }.digest()

    /** The header's own hash, as the console writes it last. */
    private fun seal(data: ByteArray) = sha1(data, 0x344, PackageCheck.HEADER - 0x344).copyInto(data, 0x32C)

    /** A package of [blocks] data blocks of [title], each block hashed in its group's table. */
    private fun pack(blocks: Int, title: Int = game, type: Int = content, version: Int = 0, name: String = "Compatibility Pack 3"): ByteArray {
        val data = ByteArray(PackageCheck.offset(blocks - 1).toInt() + block)
        "LIVE".toByteArray().copyInto(data)
        put(data, 0x340, 0xAD0E)
        put(data, 0x344, type)
        put(data, 0x358, version)
        put(data, 0x360, title)
        put(data, 0x395, blocks)
        name.toByteArray(Charsets.UTF_16BE).copyInto(data, 0x411)
        for (number in 0 until blocks) {
            val at = PackageCheck.offset(number).toInt()
            for (i in 0 until block) data[at + i] = (number * 7 + i).toByte()
            val table = PackageCheck.offset(number - number % 0xAA).toInt() - block
            sha1(data, at, block).copyInto(data, table + (number % 0xAA) * 0x18)
        }
        seal(data)
        return data
    }

    private fun header(data: ByteArray, size: Long = data.size.toLong(), title: Int = game, takesUpdate: Boolean = true) =
        PackageCheck.header(data.copyOf(minOf(data.size, PackageCheck.HEADER)), size, title, takesUpdate)

    /** Whether [data], handed over in pieces of [piece] bytes as a copy reads them, is the whole package its header says. */
    private fun blocksWhole(data: ByteArray, piece: Int = 70_001): Boolean {
        val blocks = PackageCheck.Blocks(header(data, 0).blocks)
        var at = 0
        while (at < data.size) {
            val length = minOf(piece, data.size - at)
            blocks.feed(data, at, length)
            at += length
        }
        return blocks.whole
    }

    @Test
    fun aWholePackageIsTaken() {
        // Past the first hash table's 170 blocks, so a second table is read.
        val data = pack(400, version = 5)
        val found = header(data)
        assertNull(found.problem)
        assertEquals("Compatibility Pack 3", found.name)
        assertFalse(found.update)
        assertEquals(5, found.version)
        assertEquals(400, found.blocks)
        assertEquals(data.size.toLong(), found.bytes)
        assertTrue(blocksWhole(data))
        assertTrue(blocksWhole(data, piece = block))
        assertTrue(blocksWhole(data, piece = 1 shl 20))
    }

    @Test
    fun aTitleUpdateIsTakenByTheGameThatPlaysIt() {
        val data = pack(3, type = update, name = "Advanced Warfare Title Update")
        assertTrue(header(data).update)
        assertNull(header(data).problem)
        assertEquals(PackageCheck.Problem.UNNEEDED_UPDATE, header(data, takesUpdate = false).problem)
    }

    @Test
    fun aTitleUpdateOfAnotherNumberIsToldWithItsNumber() {
        val blackOps3 = 0x4156091D
        // Title update 5 is the one Black Ops III's app needs; the package says which it is in its header (version at 0x358).
        val right = pack(3, title = blackOps3, type = update, version = 5, name = "COD: Black Ops III Title Update")
        assertNull(header(right, title = blackOps3).problem)
        assertTrue(header(right, title = blackOps3).update)
        assertEquals(5, header(right, title = blackOps3).version)
        for (number in listOf(1, 4, 6, 8)) {
            val wrong = pack(3, title = blackOps3, type = update, version = number, name = "COD: Black Ops III Title Update")
            val found = header(wrong, title = blackOps3)
            assertEquals(PackageCheck.Problem.WRONG_UPDATE, found.problem)
            assertEquals(number, found.version)
            assertEquals("COD: Black Ops III Title Update", found.name)
        }
        // Advanced Warfare's two pressings have packages whose numbers were not both read: never refused by it.
        for (number in listOf(0, 16, 17, 21)) {
            assertNull(header(pack(3, type = update, version = number), title = game).problem)
        }
    }

    /**
     * The owner's own title update 5 package, read in place and never copied into the repository: set
     * MW2_TEST_BO3_TU5 to its path to run this (skipped otherwise). Its header says title update 5; the same
     * header with another version, made whole again with its own hash, is refused as that number.
     */
    @Test
    fun aRealBlackOpsThreeTitleUpdateSaysFiveAndAnotherNumberIsRefused() {
        val path = System.getenv("MW2_TEST_BO3_TU5")
        Assume.assumeTrue("MW2_TEST_BO3_TU5 is not set", !path.isNullOrEmpty() && File(path).isFile)
        val blackOps3 = 0x4156091D
        val head = File(path!!).inputStream().use { it.readNBytes(PackageCheck.HEADER) }
        val real = PackageCheck.header(head, File(path).length(), blackOps3, true)
        assertNull(real.problem)
        assertTrue(real.update)
        assertEquals(5, real.version)
        for (number in listOf(4, 8)) {
            val other = head.copyOf()
            put(other, 0x358, number)
            seal(other)
            val found = PackageCheck.header(other, File(path).length(), blackOps3, true)
            assertEquals(PackageCheck.Problem.WRONG_UPDATE, found.problem)
            assertEquals(number, found.version)
        }
    }

    /**
     * Call of Duty 4's title update 4 says 1 in its header, the disc's version; the name the console shows ends in
     * the update's number, which is what a package of another update is refused by. A name without a number is
     * taken: the patch decides when the code is built.
     */
    @Test
    fun callOfDuty4sTitleUpdateIsToldByTheNumberItsNameEndsIn() {
        val callOfDuty4 = 0x415607E6
        val right = header(pack(3, title = callOfDuty4, type = update, version = 1, name = "Call of Duty 4 Modern Warfare Title Update #4"), title = callOfDuty4)
        assertNull(right.problem)
        assertTrue(right.update)
        for (number in listOf(1, 2, 3, 5)) {
            val name = "Call of Duty 4 Modern Warfare Title Update #$number"
            val found = header(pack(3, title = callOfDuty4, type = update, version = 1, name = name), title = callOfDuty4)
            assertEquals(name, PackageCheck.Problem.WRONG_UPDATE, found.problem)
            assertEquals(name, found.name)
        }
        // The version says nothing either way.
        for (version in listOf(0, 1, 4)) {
            assertNull(header(pack(3, title = callOfDuty4, type = update, version = version, name = "Title Update"), title = callOfDuty4).problem)
            assertNull(header(pack(3, title = callOfDuty4, type = update, version = version, name = "Call of Duty 4 Modern Warfare Title Update #4"), title = callOfDuty4).problem)
        }
        // A map pack of the game is no update, whatever its name ends in.
        val map = header(pack(3, title = callOfDuty4, name = "Variety Map Pack #1"), title = callOfDuty4)
        assertNull(map.problem)
        assertFalse(map.update)
        assertEquals(PackageCheck.Problem.OTHER_GAME, header(pack(3, title = callOfDuty4, type = update, version = 1), title = game).problem)
    }

    /**
     * The owner's own title update 4 package, read in place and never copied into the repository: set
     * MW2_TEST_COD4_TU4 to its path to run this (skipped otherwise). Its header says version 1 and its name ends in
     * #4; the whole file is the package its hashes say.
     */
    @Test
    fun aRealCallOfDuty4TitleUpdateIsTakenAndIsWholeByItsOwnHashes() {
        val path = System.getenv("MW2_TEST_COD4_TU4")
        Assume.assumeTrue("MW2_TEST_COD4_TU4 is not set", !path.isNullOrEmpty() && File(path).isFile)
        val callOfDuty4 = 0x415607E6
        val file = File(path!!)
        val head = file.inputStream().use { it.readNBytes(PackageCheck.HEADER) }
        val real = PackageCheck.header(head, file.length(), callOfDuty4, true)
        assertNull(real.problem)
        assertTrue(real.update)
        assertEquals(1, real.version)
        assertEquals("Call of Duty 4 Modern Warfare Title Update #4", real.name)
        assertEquals(UpdateNeeds.Verdict.Fits, UpdateNeeds.verdict(callOfDuty4.toLong(), real.version, real.name))
        val blocks = PackageCheck.readBlocks({ file.inputStream() }, real.blocks)
        assertTrue("${file.name}: ${blocks?.detail}", blocks?.whole == true)
        assertEquals(PackageCheck.Problem.OTHER_GAME, PackageCheck.header(head, file.length(), game, true).problem)
    }

    /**
     * World at War's title update 7, read in place and never copied into the repository: set MW2_TEST_WAW_TU7 to its
     * path to run this (skipped otherwise). Its header says version 8, the disc's, and its name ends in #7.
     */
    @Test
    fun aRealWorldAtWarTitleUpdateIsTakenAndIsWholeByItsOwnHashes() {
        val path = System.getenv("MW2_TEST_WAW_TU7")
        Assume.assumeTrue("MW2_TEST_WAW_TU7 is not set", !path.isNullOrEmpty() && File(path).isFile)
        val worldAtWar = 0x4156081C
        val file = File(path!!)
        val head = file.inputStream().use { it.readNBytes(PackageCheck.HEADER) }
        val real = PackageCheck.header(head, file.length(), worldAtWar, true)
        assertNull(real.problem)
        assertTrue(real.update)
        assertEquals(8, real.version)
        assertEquals("Call of Duty: World at War Title Update #7", real.name)
        assertEquals(885, real.blocks)
        assertEquals(UpdateNeeds.Verdict.Fits, UpdateNeeds.verdict(worldAtWar.toLong(), real.version, real.name))
        val blocks = PackageCheck.readBlocks({ file.inputStream() }, real.blocks)
        assertTrue("${file.name}: ${blocks?.detail}", blocks?.whole == true)
        assertEquals(PackageCheck.Problem.OTHER_GAME, PackageCheck.header(head, file.length(), game, true).problem)
    }

    /**
     * Black Ops II's title update 18 says 2 in its header, as the disc's version: it is taken whatever the version
     * (UpdateNeeds says so), and a game with no update refuses it as one.
     */
    @Test
    fun theTitleUpdateOfBlackOpsTwoIsTakenAndItsVersionSaysNothing() {
        val blackOps2 = 0x415608C3
        for (number in listOf(0, 2, 17, 18)) {
            val data = pack(3, title = blackOps2, type = update, version = number, name = "COD: Black Ops II Title Update")
            val found = header(data, title = blackOps2)
            assertNull("$number", found.problem)
            assertTrue(found.update)
            assertEquals(number, found.version)
        }
        val data = pack(3, title = blackOps2, type = update, version = 2)
        assertEquals(PackageCheck.Problem.UNNEEDED_UPDATE, header(data, title = blackOps2, takesUpdate = false).problem)
        assertEquals(PackageCheck.Problem.OTHER_GAME, header(data, title = game).problem)
    }

    /**
     * The owner's own title update 18 package, read in place and never copied into the repository: set MW2_TEST_BO2_TU18
     * to its path to run this (skipped otherwise). It is whole by its own account (the header's hash, the block count
     * against the length) and by every block's hash, and says version 2 and the one title it is for.
     */
    @Test
    fun aRealBlackOpsTwoTitleUpdateIsWholeByItsOwnHashes() {
        val path = System.getenv("MW2_TEST_BO2_TU18")
        Assume.assumeTrue("MW2_TEST_BO2_TU18 is not set", !path.isNullOrEmpty() && File(path).isFile)
        val file = File(path!!)
        val head = file.inputStream().use { it.readNBytes(PackageCheck.HEADER) }
        val real = PackageCheck.header(head, file.length(), 0x415608C3, true)
        assertNull(real.problem)
        assertTrue(real.update)
        assertEquals(2, real.version)
        assertEquals(file.length(), real.bytes)
        val blocks = PackageCheck.Blocks(real.blocks)
        file.inputStream().use { input ->
            val buffer = ByteArray(1 shl 20)
            while (true) {
                val read = input.read(buffer)
                if (read <= 0) break
                blocks.feed(buffer, 0, read)
            }
        }
        assertTrue(blocks.whole)
        // The same read as a file that is already in the dlc folder gets (Dlc.verify).
        assertEquals(true, PackageCheck.readBlocks({ file.inputStream() }, real.blocks)?.whole)
        // Another game's app refuses it by the title in its header.
        assertEquals(PackageCheck.Problem.OTHER_GAME, PackageCheck.header(head, file.length(), game, true).problem)
    }

    /**
     * The owner's own Black Ops II map packs, read in place and never copied into the repository: set MW2_TEST_BO2_PACKS
     * to a folder of them to run this (skipped otherwise). Each is taken, by its header and by every block of it.
     */
    @Test
    fun realBlackOpsTwoPacksAreTaken() {
        val path = System.getenv("MW2_TEST_BO2_PACKS")
        val files = path?.let { File(it).listFiles() }.orEmpty().filter { it.isFile }.sortedBy { it.name }
        Assume.assumeTrue("MW2_TEST_BO2_PACKS is not set to a folder of packs", files.isNotEmpty())
        for (file in files) {
            val real = PackageCheck.header({ file.inputStream() }, file.length(), 0x415608C3, true)
            assertNull("${file.name}: ${real.detail}", real.problem)
            assertEquals(file.name, file.length(), real.bytes)
            val blocks = PackageCheck.readBlocks({ file.inputStream() }, real.blocks)
            assertTrue("${file.name}: ${blocks?.detail}", blocks?.whole == true)
            println("taken: ${real.name}, ${file.length()} bytes, ${real.blocks} blocks")
        }
    }

    /**
     * A package of [blocks] data blocks behind [head], two gigabytes of it made as it is read. Its layout is written
     * out here by what lies between the groups of 170 blocks, not by [PackageCheck.offset]: a hash table before each
     * group, one of the second level at the second group and at every 170th, one of the third at the first of those.
     * Data blocks are zeros but [changed], and the higher tables hold bytes that no check may take for a hash or data.
     */
    private inner class LongPack(private val head: ByteArray, private val blocks: Int, private val changed: Int = -1) : InputStream() {
        private val zeros = ByteArray(block)
        private val other = ByteArray(block) { 1 }
        private val higher = ByteArray(block) { 0x5A }
        private val table = ByteArray(block).also { for (i in 0 until 170) sha1(zeros, 0, block).copyInto(it, i * 0x18) }
        private val parts = sequence {
            yield(head)
            for (number in 0 until blocks) {
                val group = number / 170
                if (number % 170 == 0) {
                    if (group == 170) yield(higher)
                    if (group == 1 || (group > 0 && group % 170 == 0)) yield(higher)
                    yield(table)
                }
                yield(if (number == changed) other else zeros)
            }
        }.iterator()
        private var part = ByteArray(0)
        private var at = 0

        override fun read(): Int = throw UnsupportedOperationException()

        override fun read(bytes: ByteArray, offset: Int, length: Int): Int {
            var done = 0
            while (done < length) {
                if (at == part.size) {
                    if (!parts.hasNext()) break
                    part = parts.next()
                    at = 0
                }
                val take = minOf(length - done, part.size - at)
                part.copyInto(bytes, offset + done, at, at + take)
                at += take
                done += take
            }
            return if (done == 0) -1 else done
        }
    }

    /**
     * Vengeance and Apocalypse, the two largest map packs, by their block counts and lengths (the owner's own files have
     * them): each is past the 28,900 blocks that one table of the second level covers. A pack of that shape is taken,
     * by its header and by every block, and one with its last block changed is not.
     */
    @Test
    fun packsAsLongAsVengeanceAndApocalypseAreReadToTheirLastBlock() {
        for ((name, blocks, size) in listOf(Triple("Vengeance", 506_397, 2_086_526_976L), Triple("Apocalypse", 516_601, 2_128_568_320L))) {
            val head = pack(1, title = 0x415608C3, name = name).copyOf(PackageCheck.HEADER)
            put(head, 0x395, blocks)
            seal(head)
            val found = PackageCheck.header({ LongPack(head, blocks) }, size, 0x415608C3, true)
            assertNull("$name: ${found.detail}", found.problem)
            assertEquals(name, size, found.bytes)
            assertEquals(PackageCheck.Problem.INCOMPLETE, PackageCheck.header(head, size - 1, 0x415608C3, true).problem)
            var length = 0L
            val whole = PackageCheck.readBlocks({ LongPack(head, blocks) }, found.blocks, progress = { length = it })!!
            assertTrue("$name: ${whole.detail}", whole.whole)
            assertEquals(name, size, length)
            val changed = PackageCheck.readBlocks({ LongPack(head, blocks, changed = blocks - 1) }, found.blocks)!!
            assertFalse(name, changed.whole)
            val place = "the first is block ${blocks - 1} at 0x${"%X".format(java.util.Locale.US, size - block)},"
            assertTrue(changed.detail, place in changed.detail)
        }
    }

    @Test
    fun aTitleUpdateForAGameThatNeedsNoneIsToldSo() {
        val found = header(pack(3, title = 0x415608CB.toInt(), type = update, version = 7), title = 0x415608CB.toInt(), takesUpdate = false)
        assertEquals(PackageCheck.Problem.UNNEEDED_UPDATE, found.problem)
        assertEquals(7, found.version)
        // A saved game or a theme is still another kind of content.
        assertEquals(PackageCheck.Problem.OTHER_KIND, header(pack(3, type = 1), takesUpdate = false).problem)
    }

    @Test
    fun aFileThatIsNoPackage() {
        assertEquals(PackageCheck.Problem.NOT_A_PACKAGE, header(ByteArray(0x20000)).problem)
        assertEquals(PackageCheck.Problem.NOT_A_PACKAGE, header(ByteArray(2)).problem)
        // A save or a profile: signed by the console, with two hash tables a group.
        val save = pack(3)
        "CON ".toByteArray().copyInto(save)
        assertEquals(PackageCheck.Problem.NOT_A_PACKAGE, header(save).problem)
        val layout = pack(3)
        put(layout, 0x340, 0x971A)
        seal(layout)
        assertEquals(PackageCheck.Problem.NOT_A_PACKAGE, header(layout).problem)
    }

    @Test
    fun anotherGamesPackageSaysWhose() {
        val found = header(pack(3, title = 0x415608CB.toInt(), name = "Collection 1"))
        assertEquals(PackageCheck.Problem.OTHER_GAME, found.problem)
        assertEquals(0x415608CB.toInt(), found.titleId)
        assertEquals("Collection 1", found.name)
    }

    @Test
    fun anotherKindOfContent() {
        // A saved game of this game, an avatar item, a theme.
        for (type in listOf(1, 0x9000, 0x30000)) {
            assertEquals(PackageCheck.Problem.OTHER_KIND, header(pack(3, type = type)).problem)
        }
    }

    @Test
    fun aDamagedHeaderIsToldByItsOwnHash() {
        val data = pack(3)
        data[0x420] = (data[0x420] + 1).toByte()
        assertEquals(PackageCheck.Problem.DAMAGED, header(data).problem)
        // Another game's package edited to pass for this one's.
        val edited = pack(3, title = 0x415608CB.toInt())
        put(edited, 0x360, game)
        assertEquals(PackageCheck.Problem.DAMAGED, header(edited).problem)
    }

    private fun hex(bytes: ByteArray) = bytes.joinToString("") { "%02x".format(java.util.Locale.US, it) }

    @Test
    fun aLicenceTableIsNoPartOfWhatTheHeadersHashCovers() {
        // Tools and consoles write the table at 0x22C (who may use the pack): the hash begins at the content type, 0x344.
        for (magic in listOf("LIVE", "PIRS")) {
            val data = pack(3)
            magic.toByteArray().copyInto(data)
            for (at in 0x22C until 0x32C) data[at] = 0x5A
            assertNull(header(data).problem)
            assertEquals("", header(data).detail)
            // The first byte the hash covers and the last.
            for (at in listOf(0x344, PackageCheck.HEADER - 1)) {
                val changed = data.copyOf()
                changed[at] = (changed[at] + 1).toByte()
                assertEquals(PackageCheck.Problem.DAMAGED, header(changed).problem)
            }
        }
    }

    @Test
    fun aRefusedHeaderSaysWhichCheckFailedAndItsValues() {
        val good = pack(3)
        val data = good.copyOf()
        data[0x420] = (data[0x420] + 1).toByte()
        val stored = hex(data.copyOfRange(0x32C, 0x32C + 20))
        val computed = hex(sha1(data, 0x344, PackageCheck.HEADER - 0x344))
        assertEquals(
            "check failed: header hash (LIVE, header size 0xAD0E, header SHA-1 stored $stored computed $computed, title 41560914, " +
                "type 00000002, version 00000000, 3 blocks, ${good.size} bytes by its header; the file is ${good.size} bytes long)",
            header(data).detail,
        )
        val stale = good.copyOf().also { it[0x32C] = (it[0x32C] + 1).toByte() }
        assertEquals(PackageCheck.Problem.DAMAGED, header(stale).problem)
        val console = good.copyOf().also { "CON ".toByteArray().copyInto(it) }
        assertEquals("check failed: magic (it begins with 434f4e20, not LIVE or PIRS; the file is ${good.size} bytes long)", header(console).detail)
        val layout = good.copyOf().also { put(it, 0x340, 0x971A) }
        assertTrue(header(layout).detail, header(layout).detail.startsWith("check failed: header size (LIVE, header size 0x971A,"))
        assertTrue(header(good, title = 1).detail.startsWith("check failed: title ("))
        assertTrue(header(pack(3, type = 1)).detail.startsWith("check failed: content type ("))
        assertTrue(header(good, size = good.size - 1L).detail.startsWith("check failed: length ("))
        assertEquals(
            "check failed: length (LIVE, but it ends after 16384 bytes, inside its header of 45056; the file is 16384 bytes long)",
            header(good.copyOf(0x4000)).detail,
        )
        assertEquals("", header(good).detail)
    }

    @Test
    fun aFileThatCannotBeReadSaysTheErrorAndNoPath() {
        val refused = PackageCheck.header(
            { throw java.io.FileNotFoundException("/storage/emulated/0/Someone/pack: open failed: EACCES (Permission denied)") }, 10, game, true,
        )
        assertEquals("check failed: reading the file (FileNotFoundException EACCES after 0 bytes)", refused.detail)
        assertEquals("check failed: opening the file (nothing was given to read)", PackageCheck.header({ null }, 10, game, true).detail)
        assertEquals("SecurityException", PackageCheck.failure(SecurityException("no access to content://someone/pack")))
    }

    @Test
    fun aRefusedBlockSaysWhichItIs() {
        val good = pack(400)
        fun read(data: ByteArray) = PackageCheck.readBlocks({ data.inputStream() }, 400)!!
        assertEquals("", read(good).detail)
        val at = PackageCheck.offset(250).toInt()
        val changed = good.copyOf().also { it[at + 17] = (it[at + 17] + 1).toByte() }
        assertEquals(
            "check failed: block hash (1 of 400 blocks are not what their hash says; the first is block 250 at 0x${"%X".format(java.util.Locale.US, at)}, " +
                "SHA-1 stored ${hex(sha1(good, at, block))} computed ${hex(sha1(changed, at, block))})",
            read(changed).detail,
        )
        val empty = good.copyOf().also { it.fill(0, at, at + block) }
        assertTrue(read(empty).detail, read(empty).detail.endsWith(", all zeros)"))
        val cut = good.copyOf(at)
        assertEquals("check failed: length (it ends after 250 of 400 blocks, $at of ${good.size} bytes)", read(cut).detail)
    }

    @Test
    fun aDamagedBlockIsToldByItsHash() {
        for (number in listOf(0, 169, 170, 399)) {
            val data = pack(400)
            val at = PackageCheck.offset(number).toInt() + 17
            data[at] = (data[at] + 1).toByte()
            assertNull(header(data).problem)
            assertFalse(blocksWhole(data))
        }
        // A hash table that is damaged damages what it vouches for.
        val data = pack(400)
        data[PackageCheck.offset(170).toInt() - block + 3] = 0x55
        assertFalse(blocksWhole(data))
    }

    @Test
    fun aCopyThatStoppedPartWay() {
        val data = pack(400)
        // By its length, where the length is known before it is read,
        assertEquals(PackageCheck.Problem.INCOMPLETE, header(data, size = data.size - 1L).problem)
        assertEquals(PackageCheck.Problem.INCOMPLETE, header(data.copyOf(0x4000)).problem)
        // and by its blocks where it is not (a document that tells no size).
        assertNull(header(data, size = 0).problem)
        assertFalse(blocksWhole(data.copyOf(data.size - block)))
        assertFalse(blocksWhole(data.copyOf(PackageCheck.offset(200).toInt())))
    }

    /** What Add DLC sees of a file already in the dlc folder of the length [size]: its header by what the file gives. */
    private fun there(data: ByteArray, size: Long = data.size.toLong()) = PackageCheck.header({ data.inputStream() }, size, game, true)

    @Test
    fun aFileOfTheRightLengthThatIsNoPackageIsCopiedAgain() {
        // B18: a file in the dlc folder with the pack's name and length, and wrong first bytes (a copy that broke, or one put there by hand).
        val good = pack(3)
        val bad = good.copyOf()
        for (i in 0 until 4) bad[i] = 0
        val wrong = there(bad)
        assertEquals(PackageCheck.Problem.NOT_A_PACKAGE, wrong.problem)
        assertFalse(PackageCheck.kept(good.size.toLong(), bad.size.toLong()) { wrong })
    }

    @Test
    fun aFileOfTheRightLengthWithAWrongHeaderHashIsCopiedAgain() {
        val good = pack(3)
        val bad = good.copyOf()
        bad[0x345] = (bad[0x345] + 1).toByte()
        assertEquals(PackageCheck.Problem.DAMAGED, there(bad).problem)
        assertFalse(PackageCheck.kept(good.size.toLong(), bad.size.toLong()) { there(bad) })
    }

    @Test
    fun aFileOfTheRightLengthThatIsAWholePackageIsKept() {
        val good = pack(3)
        assertTrue(PackageCheck.kept(good.size.toLong(), good.size.toLong()) { there(good) })
    }

    @Test
    fun aFileOfAnotherLengthIsCopiedAgainWithoutReadingIt() {
        val good = pack(3)
        var read = false
        assertFalse(PackageCheck.kept(good.size.toLong(), good.size - 1L) { read = true; there(good) })
        assertFalse(read)
        // A copy that stopped short is told by its length too.
        assertFalse(PackageCheck.kept(good.size.toLong(), 0) { there(good) })
    }

    @Test
    fun aFileThatCannotBeReadIsNotToldAsNoPackage() {
        val good = pack(3)
        // Opening fails (permission, a document that is gone).
        val refused = PackageCheck.header({ throw java.io.FileNotFoundException("open failed: EACCES") }, good.size.toLong(), game, true)
        assertEquals(PackageCheck.Problem.UNREADABLE, refused.problem)
        // Reading fails part-way.
        val broken = object : java.io.InputStream() {
            override fun read(): Int = throw java.io.IOException("I/O error")
            override fun read(b: ByteArray, off: Int, len: Int): Int = throw java.io.IOException("I/O error")
        }
        val interrupted = PackageCheck.header({ broken }, good.size.toLong(), game, true)
        assertEquals(PackageCheck.Problem.UNREADABLE, interrupted.problem)
        // A document provider that gives no stream, or a refusal it raises as a security exception.
        assertEquals(PackageCheck.Problem.UNREADABLE, PackageCheck.header({ null }, good.size.toLong(), game, true).problem)
        assertEquals(PackageCheck.Problem.UNREADABLE, PackageCheck.header({ throw SecurityException("no grant") }, good.size.toLong(), game, true).problem)
        // Nor is it a copy to keep.
        assertFalse(PackageCheck.kept(good.size.toLong(), good.size.toLong()) { refused })
        // A readable file with nothing in it still is no package.
        assertEquals(PackageCheck.Problem.NOT_A_PACKAGE, there(ByteArray(0), 0).problem)
        // And a whole one read through the stream is whole.
        assertNull(there(good).problem)
    }

    @Test
    fun aBlockThatBrokeInAFileWithAGoodHeaderIsFoundByReadingItToItsEnd() {
        // Two hash tables' worth of blocks, so a damaged table and a damaged data block both lie in the file.
        val good = pack(400)
        val blocks = header(good).blocks
        assertEquals(true, PackageCheck.readBlocks({ java.io.ByteArrayInputStream(good) }, blocks)?.whole)

        val dataBlock = good.copyOf()
        val inData = PackageCheck.offset(250).toInt() + 17
        dataBlock[inData] = (dataBlock[inData] + 1).toByte()
        // The header does not see it: it is the same length with a header that says it is whole.
        assertNull(header(dataBlock).problem)
        assertEquals(false, PackageCheck.readBlocks({ java.io.ByteArrayInputStream(dataBlock) }, blocks)?.whole)

        val hashTable = good.copyOf()
        val inTable = PackageCheck.offset(170).toInt() - block + 3
        hashTable[inTable] = (hashTable[inTable] + 1).toByte()
        assertNull(header(hashTable).problem)
        assertEquals(false, PackageCheck.readBlocks({ java.io.ByteArrayInputStream(hashTable) }, blocks)?.whole)

        // A copy that stopped part-way is not whole either.
        assertEquals(false, PackageCheck.readBlocks({ java.io.ByteArrayInputStream(good.copyOf(good.size / 2)) }, blocks)?.whole)
    }

    @Test
    fun aFileThatCannotBeReadToItsEndHasNoVerdict() {
        val good = pack(30)
        val blocks = header(good).blocks
        val told = ArrayList<String>()
        assertNull(PackageCheck.readBlocks({ null }, blocks, failed = { told.add(it) }))
        val broken = object : java.io.InputStream() {
            override fun read(): Int = throw java.io.IOException("the card went away")
            override fun read(b: ByteArray, off: Int, len: Int): Int = throw java.io.IOException("the card went away")
        }
        assertNull(PackageCheck.readBlocks({ broken }, blocks, failed = { told.add(it) }))
        assertEquals(listOf("nothing was given to read", "IOException after 0 bytes"), told)
        // Stopped by the caller between megabytes.
        assertNull(PackageCheck.readBlocks({ java.io.ByteArrayInputStream(good) }, blocks, cancelled = { true }, failed = { told.add(it) }))
        assertEquals(2, told.size)
        // The bytes read so far are told as they go.
        var bytes = 0L
        assertEquals(true, PackageCheck.readBlocks({ java.io.ByteArrayInputStream(good) }, blocks, progress = { bytes = it })?.whole)
        assertEquals(good.size.toLong(), bytes)
    }

    @Test
    fun aCopyWithABrokenBlockIsNotKeptAndOneWithoutIsRead() {
        val good = pack(30)
        val size = good.size.toLong()
        // Same length, whole header, every block whole: kept.
        assertTrue(PackageCheck.kept(size, size, whole = { true }) { header(good) })
        // Same length, whole header, a block that broke: copied again.
        assertFalse(PackageCheck.kept(size, size, whole = { false }) { header(good) })
        // The blocks are read only for a file whose length and header say it may be kept.
        var read = 0
        assertFalse(PackageCheck.kept(size, size - 1, whole = { read++; true }) { header(good) })
        assertFalse(PackageCheck.kept(size, size, whole = { read++; true }) { header(good, title = 0x41560915) })
        assertEquals(0, read)
        assertTrue(PackageCheck.kept(size, size, whole = { read++; true }) { header(good) })
        assertEquals(1, read)
        // As before without a verdict asked for.
        assertTrue(PackageCheck.kept(size, size) { header(good) })
    }
}
