package com.mw2.recomp

import org.junit.Assert.assertTrue
import org.junit.Test
import org.w3c.dom.Element
import java.io.File
import javax.xml.parsers.DocumentBuilderFactory

/**
 * A controller that brings a keyboard with it (many Bluetooth pads, in some of their modes) changes the
 * configuration's keyboard and navigation as it connects and goes. A screen that does not take those changes
 * itself is started again by the system, and loses what it had open: the launcher's dialogs (the bots match's
 * map list, the update's), a step of the setup. The run's own screen has always taken them.
 */
class ManifestConfigChangesTest {

    @Test
    fun everyScreenTakesAControllersKeyboardAsItComes() {
        // Every source set's manifest: main's screens and the debug build's own.
        val manifests = File("src").listFiles().orEmpty().map { File(it, "AndroidManifest.xml") }.filter { it.isFile }
        assertTrue("no main manifest", manifests.any { it.parentFile.name == "main" })
        var screens = 0
        for (file in manifests) {
            val manifest = DocumentBuilderFactory.newInstance().apply { isNamespaceAware = true }
                .newDocumentBuilder().parse(file)
            val activities = manifest.getElementsByTagName("activity")
            for (i in 0 until activities.length) {
                val activity = activities.item(i) as Element
                val name = activity.getAttributeNS(ANDROID, "name")
                val changes = activity.getAttributeNS(ANDROID, "configChanges").split('|').toSet()
                for (wanted in listOf("keyboard", "keyboardHidden", "navigation", "touchscreen"))
                    assertTrue("${file.parentFile.name}: $name: its configChanges have no $wanted", wanted in changes)
                screens++
            }
        }
        assertTrue("no activity in the manifests", screens > 0)
    }

    private companion object {
        const val ANDROID = "http://schemas.android.com/apk/res/android"
    }
}
