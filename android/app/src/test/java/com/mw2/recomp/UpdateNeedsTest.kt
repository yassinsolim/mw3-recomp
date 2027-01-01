package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import javax.xml.parsers.DocumentBuilderFactory

/**
 * What each game's setup says of a title update package by its own number
 * (UpdateNeeds): the one the game needs, another number, or none needed at
 * all. Black Ops III's setup said "This title update does not apply to this
 * disc's default.xex" to players whose disc was right and whose update was
 * another (Discord C0116, C0119: "title 8" among them).
 */
class UpdateNeedsTest {
    private val mw2 = 0x41560817L
    private val mw3 = 0x415608CBL
    private val cod4 = 0x415607E6L
    private val aw = 0x41560914L
    private val bo3 = 0x4156091DL

    private val waw = 0x4156081CL
    private val bo1 = 0x41560855L
    private val ghosts = 0x415608FCL
    private val bo2 = 0x415608C3L

    private fun message(title: Long, version: Int) = UpdateNeeds.message(title, "Title Update", version)

    // ---- Black Ops II: title update 18 ----------------------------------------------

    @Test
    fun blackOpsTwoNamesItsUpdateAndIsNeverRefusedByTheNumber() {
        val need = UpdateNeeds.need(bo2)!!
        assertEquals(18, need.number)
        assertEquals("tu00000002_00000000", need.files)
        // The package's header says 2 (the disc's version) and base version 2: no number of the update, so the patch decides.
        for (found in listOf(0, 2, 17, 18)) {
            assertTrue("$found", UpdateNeeds.verdict(bo2, found) is UpdateNeeds.Verdict.Unverified)
            assertNull(message(bo2, found))
        }
        val hint = UpdateNeeds.hint(bo2)!!
        assertEquals(R.string.build_update_hint, hint.id)
        assertEquals(listOf<Any>(18, "tu00000002_00000000"), hint.args)
    }

    // ---- Black Ops III: title update 5 --------------------------------------------

    @Test
    fun blackOpsThreeNeedsTitleUpdateFiveAndNamesItsFile() {
        val need = UpdateNeeds.need(bo3)!!
        assertEquals(5, need.number)
        assertEquals("tu00000005_00000000", need.files)
        assertTrue(UpdateNeeds.verdict(bo3, 5) is UpdateNeeds.Verdict.Fits)
        assertNull(message(bo3, 5))
    }

    @Test
    fun anotherNumberIsToldAsThatNumberWithTheOneNeeded() {
        // "title 8", and the numbers either side.
        for (found in listOf(0, 1, 4, 6, 8, 17)) {
            val verdict = UpdateNeeds.verdict(bo3, found)
            assertTrue("$found", verdict is UpdateNeeds.Verdict.Wrong)
            val said = message(bo3, found)!!
            assertEquals(R.string.dlc_check_wrong_update, said.id)
            assertEquals(listOf<Any>("Title Update", found, 5, "tu00000005_00000000"), said.args)
        }
    }

    @Test
    fun blackOpsThreeNamesTheNewestUpdateByItsLengthAfterAFailure() {
        val need = UpdateNeeds.need(bo3)!!
        assertEquals(116_740_096L, need.bytes)
        // Without the lengths of what was added the older sentence, with them the exact one.
        assertEquals(R.string.build_update_hint, UpdateNeeds.hint(bo3)!!.id)
        val hint = UpdateNeeds.hint(bo3, listOf(123_998_208L))!!
        assertEquals(R.string.build_update_hint_exact, hint.id)
        assertEquals(listOf<Any>("tu00000005_00000000", 116_740_096L, listOf(123_998_208L)), hint.args)
        assertEquals("123,998,208, 123,985,920", UpdateNeeds.shown(listOf(123_998_208L, 123_985_920L), java.util.Locale.US))
        assertEquals("116,740,096", UpdateNeeds.shown(116_740_096L, java.util.Locale.US))
        assertEquals("116.740.096", UpdateNeeds.shown(116_740_096L, java.util.Locale.GERMANY))
    }

    /** The lengths and block counts of the updates that were read (14 December 2026), against the one the app needs. */
    @Test
    fun theOlderBlackOpsThreeUpdatesAreToldByTheirBlockCountAndLength() {
        val need = UpdateNeeds.need(bo3)!!
        // The needed update: 28,322 blocks, exactly 116,740,096 bytes; it is not an older one.
        assertEquals(28_322, need.blocks)
        assertEquals(need.bytes, PackageCheck.length(need.blocks))
        assertNull(UpdateNeeds.older(bo3, need.blocks))
        val known = mapOf(2 to 54_083_584L, 3 to 59_355_136L, 4 to 105_443_328L, 5 to 123_998_208L, 6 to 123_985_920L)
        assertEquals(known.keys, need.older.map { it.label }.toSet())
        for (older in need.older) {
            // The block count gives the length (the layout of a read-only package), and it is the length that was measured.
            assertEquals(known.getValue(older.label), older.bytes)
            assertEquals("Title Update ${older.label}", older.bytes, PackageCheck.length(older.blocks))
            assertEquals(older.label, UpdateNeeds.older(bo3, older.blocks)!!.label)
            val said = UpdateNeeds.olderMessage(bo3, "COD: Black Ops III Title Update", older.blocks)!!
            assertEquals(R.string.dlc_check_older_update, said.id)
            assertEquals(listOf<Any>("COD: Black Ops III Title Update", older.bytes, older.label, "tu00000005_00000000", 116_740_096L), said.args)
        }
        // The player of C0520 had "Title Update 5": 123,998,208 bytes, the length they gave.
        assertEquals(5, UpdateNeeds.older(bo3, 30_082)!!.label)
        assertEquals(123_998_208L, PackageCheck.length(30_082))
        // Another game has no such list, and a length that is not known is the patch's to judge.
        assertNull(UpdateNeeds.older(aw, 30_082))
        assertNull(UpdateNeeds.older(bo3, 12_345))
        assertNull(UpdateNeeds.olderMessage(bo3, "x", 12_345))
    }

    /**
     * The reference update, read in place and never copied into the repository: set MW2_TEST_BO3_TU5 to its path to
     * run this (skipped otherwise). It is the one the app is built for: its length, its SHA-256 and its block count.
     */
    @Test
    fun theReferenceBlackOpsThreeUpdateIsTheOneTheAppNeeds() {
        val reference = "de5c4c1f91cc6b3f23fd564038662b667cec4aee0a8cc4615e9e0b1cfbb29bc4"
        val path = System.getenv("MW2_TEST_BO3_TU5")
        org.junit.Assume.assumeTrue("MW2_TEST_BO3_TU5 is not set", !path.isNullOrEmpty() && File(path).isFile)
        val file = File(path!!)
        assertEquals(UpdateNeeds.need(bo3)!!.bytes, file.length())
        val digest = java.security.MessageDigest.getInstance("SHA-256")
        file.inputStream().use { input ->
            val buffer = ByteArray(1 shl 20)
            while (true) {
                val read = input.read(buffer)
                if (read <= 0) break
                digest.update(buffer, 0, read)
            }
        }
        assertEquals(reference, digest.digest().joinToString("") { "%02x".format(it) })
        val head = file.inputStream().use { it.readNBytes(PackageCheck.HEADER) }
        val found = PackageCheck.header(head, file.length(), 0x4156091D, true)
        assertNull(found.problem)
        assertEquals(UpdateNeeds.need(bo3)!!.blocks, found.blocks)
    }

    // ---- Advanced Warfare: title update 17 ----------------------------------------

    @Test
    fun advancedWarfareNamesItsUpdateButIsNeverRefusedByTheNumber() {
        val need = UpdateNeeds.need(aw)!!
        assertEquals(17, need.number)
        assertTrue(need.files.contains("tu00000010_00000000") && need.files.contains("tu00000015_00000000"))
        // Its two pressings have a package each, and a header's version has not been read from both: the patch decides.
        for (found in listOf(0, 5, 16, 17, 21)) {
            assertTrue("$found", UpdateNeeds.verdict(aw, found) is UpdateNeeds.Verdict.Unverified)
            assertNull(message(aw, found))
        }
        val hint = UpdateNeeds.hint(aw)!!
        assertEquals(R.string.build_update_hint, hint.id)
        assertEquals(17, hint.args[0])
    }

    // ---- the games that need none --------------------------------------------------

    @Test
    fun theGamesThatPlayTheDiscAsItIsNeedNoUpdateAndSayWhenOneIsAdded() {
        val none = buildList {
            add(mw2)
            add(mw3)
            add(bo1)
            add(ghosts)
        }
        for (title in none) {
            assertNull("%08X".format(title), UpdateNeeds.need(title))
            assertTrue(UpdateNeeds.verdict(title, 5) is UpdateNeeds.Verdict.NotNeeded)
            val said = message(title, 5)!!
            assertEquals(R.string.dlc_check_unneeded_update, said.id)
            assertEquals(listOf<Any>("Title Update"), said.args)
            assertNull(UpdateNeeds.hint(title))
        }
    }

    @Test
    fun aGameWithoutAnUpdateHereNeedsNone() {
        assertNotNull(UpdateNeeds.need(aw))
        assertNotNull(UpdateNeeds.need(bo3))
        assertNotNull(UpdateNeeds.need(cod4))
        assertNull(UpdateNeeds.need(0x12345678L))
    }

    // ---- Call of Duty 4: the update's number is in the package's name -----------------

    @Test
    fun callOfDuty4ReadsItsUpdateNumberFromThePackageName() {
        // Title update 4's header carries version 1, the disc's, so the number at the end of the name decides.
        assertEquals(4, UpdateNeeds.need(cod4)!!.number)
        assertEquals(4, UpdateNeeds.numberInName("Call of Duty 4 Modern Warfare Title Update #4"))
        assertNull(UpdateNeeds.numberInName("Call of Duty 4 Modern Warfare Title Update"))
        assertTrue(UpdateNeeds.verdict(cod4, 1, "Call of Duty 4 Modern Warfare Title Update #4") is UpdateNeeds.Verdict.Fits)
        assertTrue(UpdateNeeds.verdict(cod4, 1, "Call of Duty 4 Modern Warfare Title Update #3") is UpdateNeeds.Verdict.Wrong)
        // No number in the name: the package cannot be told apart here, and the patch decides when the code is built.
        assertTrue(UpdateNeeds.verdict(cod4, 1, "Title Update") is UpdateNeeds.Verdict.Unverified)
        assertTrue(UpdateNeeds.verdict(cod4, 1) is UpdateNeeds.Verdict.Unverified)
    }

    @Test
    fun worldAtWarReadsItsUpdateNumberFromThePackageName() {
        // Title update 7's header carries version 8, the disc's.
        assertEquals(7, UpdateNeeds.need(waw)!!.number)
        assertTrue(UpdateNeeds.verdict(waw, 8, "Call of Duty: World at War Title Update #7") is UpdateNeeds.Verdict.Fits)
        assertTrue(UpdateNeeds.verdict(waw, 8, "Call of Duty: World at War Title Update #6") is UpdateNeeds.Verdict.Wrong)
        assertTrue(UpdateNeeds.verdict(waw, 8, "Title Update") is UpdateNeeds.Verdict.Unverified)
    }

    @Test
    fun theVersionLineNamesTheUpdateOnlyWhileItIsInUse() {
        val line = "COD4 · vcode 1 · NO TITLE UPDATE · DISC VERSION"
        assertEquals("$line · MULTIPLAYER: TITLE UPDATE 4", UpdateNeeds.versionLine(line, cod4, true))
        assertEquals(line, UpdateNeeds.versionLine(line, cod4, false))
        assertEquals(line, UpdateNeeds.versionLine(line, mw3, true))
        assertEquals("", UpdateNeeds.versionLine("", cod4, true))
    }

    // ---- the sentences in every language -------------------------------------------

    @Test
    fun theSentencesAreInEveryLanguageWithTheSameFillIns() {
        val names = listOf(
            "dlc_check_wrong_update", "dlc_check_unneeded_update", "build_update_hint", "dlc_check_older_update", "build_update_hint_exact",
            "setup_disc_version_newer", "setup_disc_version_older",
        )
        val folders = File("src/main/res").listFiles { file -> file.name == "values" || file.name.startsWith("values-") }.orEmpty()
            .filter { File(it, "strings.xml").isFile }
        assertEquals("English and the thirteen translations", 14, folders.size)
        fun strings(folder: File): Map<String, String> {
            val document = DocumentBuilderFactory.newInstance().newDocumentBuilder().parse(File(folder, "strings.xml"))
            val list = document.getElementsByTagName("string")
            return (0 until list.length).associate { list.item(it).attributes.getNamedItem("name").nodeValue to list.item(it).textContent }
        }
        val fill = Regex("%\\d\\$[sd]")
        val english = strings(File("src/main/res/values"))
        for (folder in folders) {
            val have = strings(folder)
            for (name in names) {
                val text = have[name]
                assertNotNull("${folder.name} lacks $name", text)
                assertEquals(
                    "${folder.name} $name",
                    fill.findAll(english.getValue(name)).map { it.value }.toSortedSet(),
                    fill.findAll(text!!).map { it.value }.toSortedSet(),
                )
            }
        }
    }

    @Test
    fun theUpdateNumbersInNamesAreTheOnesAtTheirEnds() {
        // The number the name ends in, as the console's downloads have them:
        // up to three digits, with the blanks about it as the line is.
        assertEquals(4, UpdateNeeds.numberInName("Call of Duty 4 Modern Warfare Title Update #4"))
        assertEquals(18, UpdateNeeds.numberInName(" Call of Duty 4 Title Update #18 "))
        assertNull(UpdateNeeds.numberInName("Call of Duty 4 Title Update #"))
        assertNull(UpdateNeeds.numberInName("Call of Duty 4 Title Update #4th"))
        assertNull(UpdateNeeds.numberInName("Call of Duty 4 Title Update #1234"))
        // A package whose name ends in another's number is refused by it.
        assertTrue(UpdateNeeds.verdict(cod4, 1, "Call of Duty 4 Title Update #5") is UpdateNeeds.Verdict.Wrong)
    }
}
