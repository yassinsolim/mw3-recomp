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
        val manifest = DocumentBuilderFactory.newInstance().apply { isNamespaceAware = true }
            .newDocumentBuilder().parse(File("src/main/AndroidManifest.xml"))
        val activities = manifest.getElementsByTagName("activity")
        assertTrue("no activity in the manifest", activities.length > 0)
        for (i in 0 until activities.length) {
            val activity = activities.item(i) as Element
            val name = activity.getAttributeNS(ANDROID, "name")
            val changes = activity.getAttributeNS(ANDROID, "configChanges").split('|').toSet()
            for (wanted in listOf("keyboard", "keyboardHidden", "navigation"))
                assertTrue("$name: its configChanges have no $wanted", wanted in changes)
        }
    }

    private companion object {
        const val ANDROID = "http://schemas.android.com/apk/res/android"
    }
}
