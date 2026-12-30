package com.mw2.recomp

import android.content.Context
import android.content.SharedPreferences
import android.util.Log
import android.util.Xml
import org.xmlpull.v1.XmlPullParser
import java.io.File
import java.io.IOException
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import java.nio.file.attribute.BasicFileAttributes
import java.nio.file.attribute.FileTime

/**
 * The settings (Prefs) in the file Android's shared preferences kept them in
 * and in its form, so an app updated from an older version finds them, for
 * two processes that both write them.
 *
 * Android's own class moves the file away before it writes the new one. A
 * process that read in that moment found no file, went on with no settings
 * and wrote those few it then set over all of them: the first start after an
 * update, where the launcher notes its choice of driver as the game's process
 * starts, put every setting back to its default in one start of a few
 * (Retroid Pocket Flip 2). And each process wrote its whole copy, which put
 * back what the other had changed since.
 *
 * Here a change is made to what the file holds then, under the lock
 * ([SharedFile]), and is in the file when apply or commit returns: a process
 * started next reads it. A read looks whether the file is another one than
 * the last time, which is one stat, and waits for no write.
 */
class SettingsFile(file: File) : SharedPreferences {

    private val shared = SharedFile(file)

    /** Which file the entries were read from: a changed one is a new one, renamed over the old. */
    private data class Stamp(val key: Any?, val changed: FileTime, val size: Long)

    /** The file as last read; no stamp for one that was not there. */
    private class Read(val stamp: Stamp?, val entries: Map<String, Any>)

    @Volatile
    private var last = Read(null, emptyMap())

    /** Whether [last] holds a change the file could not take: the next change writes it too. */
    @Volatile
    private var unwritten = false

    init {
        // Where Android's own class leaves the settings when the process ends in the middle of its write.
        val backup = File(file.path + ".bak")
        if (backup.exists()) try {
            shared.locked {
                if (backup.exists()) Files.move(backup.toPath(), file.toPath(), StandardCopyOption.REPLACE_EXISTING)
            }
        } catch (error: IOException) {
            Log.w(TAG, "settings: the copy an interrupted write left could not be put back: $error")
        }
    }

    private fun stamp(): Stamp? = try {
        val now = Files.readAttributes(shared.file.toPath(), BasicFileAttributes::class.java)
        Stamp(now.fileKey(), now.lastModifiedTime(), now.size())
    } catch (_: IOException) {
        null
    }

    /** What the file holds now. The stamp is taken before the file is read: one renamed over it in between is read the next time. */
    private fun current(): Map<String, Any> {
        val now = stamp()
        val before = last
        if (now == before.stamp) return before.entries
        val entries = if (now == null) emptyMap() else read() ?: before.entries
        last = Read(now, entries)
        return entries
    }

    /** The file's entries; null when it cannot be read. */
    private fun read(): Map<String, Any>? = try {
        shared.file.inputStream().use { input ->
            val found = HashMap<String, Any>()
            val xml = Xml.newPullParser()
            xml.setInput(input, "UTF-8")
            while (xml.next() != XmlPullParser.END_DOCUMENT) {
                if (xml.eventType != XmlPullParser.START_TAG) continue
                val name = xml.getAttributeValue(null, "name") ?: continue
                val value = xml.getAttributeValue(null, "value")
                when (xml.name) {
                    "string" -> found[name] = xml.nextText()
                    "int" -> found[name] = value.toInt()
                    "long" -> found[name] = value.toLong()
                    "float" -> found[name] = value.toFloat()
                    "boolean" -> found[name] = value.toBoolean()
                }
            }
            found
        }
    } catch (error: Exception) {
        Log.e(TAG, "settings: the file cannot be read", error)
        null
    }

    private fun write(entries: Map<String, Any>) = shared.replace { out ->
        val text = StringBuilder("<?xml version='1.0' encoding='utf-8' standalone='yes' ?>\n<map>\n")
        for ((name, value) in entries) {
            text.append("    ")
            when (value) {
                is String -> text.append("<string name=\"").escaped(name).append("\">").escaped(value).append("</string>\n")
                is Int -> text.append("<int name=\"").escaped(name).append("\" value=\"").append(value).append("\" />\n")
                is Long -> text.append("<long name=\"").escaped(name).append("\" value=\"").append(value).append("\" />\n")
                is Float -> text.append("<float name=\"").escaped(name).append("\" value=\"").append(value).append("\" />\n")
                is Boolean -> text.append("<boolean name=\"").escaped(name).append("\" value=\"").append(value).append("\" />\n")
            }
        }
        out.write(text.append("</map>\n").toString().toByteArray())
    }

    private fun StringBuilder.escaped(text: String): StringBuilder {
        for (char in text) when {
            char == '&' -> append("&amp;")
            char == '<' -> append("&lt;")
            char == '>' -> append("&gt;")
            char == '"' -> append("&quot;")
            char == '\t' || char == '\n' || char == '\r' -> append("&#").append(char.code).append(';')
            // The others below the space cannot stand in an XML file.
            char >= ' ' -> append(char)
        }
        return this
    }

    private fun changed(entries: Map<String, Any>, clear: Boolean, sets: Map<String, Any?>): Map<String, Any> {
        val all = if (clear) HashMap() else HashMap(entries)
        for ((name, value) in sets) if (value == null) all.remove(name) else all[name] = value
        return all
    }

    /** Makes [sets] (a null removes the entry) to what the file holds. Where nothing can be written, they last as long as this process. */
    private fun change(clear: Boolean, sets: Map<String, Any?>): Boolean = try {
        shared.locked {
            val entries = current()
            val all = changed(entries, clear, sets)
            if (all != entries || unwritten) {
                write(all)
                last = Read(stamp(), all)
                unwritten = false
            }
        }
        true
    } catch (error: IOException) {
        Log.e(TAG, "settings: not written", error)
        val before = last
        last = Read(before.stamp, changed(before.entries, clear, sets))
        unwritten = true
        false
    }

    override fun getAll(): MutableMap<String, *> = HashMap(current())
    override fun getString(key: String, defValue: String?): String? = current()[key] as String? ?: defValue
    override fun getInt(key: String, defValue: Int): Int = current()[key] as Int? ?: defValue
    override fun getLong(key: String, defValue: Long): Long = current()[key] as Long? ?: defValue
    override fun getFloat(key: String, defValue: Float): Float = current()[key] as Float? ?: defValue
    override fun getBoolean(key: String, defValue: Boolean): Boolean = current()[key] as Boolean? ?: defValue
    override fun contains(key: String): Boolean = key in current()
    override fun edit(): SharedPreferences.Editor = Edit()

    // Nothing the app keeps is a set, and nothing listens.
    override fun getStringSet(key: String, defValues: MutableSet<String>?): MutableSet<String>? = throw UnsupportedOperationException()
    override fun registerOnSharedPreferenceChangeListener(listener: SharedPreferences.OnSharedPreferenceChangeListener?): Unit =
        throw UnsupportedOperationException()
    override fun unregisterOnSharedPreferenceChangeListener(listener: SharedPreferences.OnSharedPreferenceChangeListener?): Unit =
        throw UnsupportedOperationException()

    private inner class Edit : SharedPreferences.Editor {
        private val sets = HashMap<String, Any?>()
        private var clear = false

        private fun set(key: String, value: Any?): SharedPreferences.Editor {
            sets[key] = value
            return this
        }

        override fun putString(key: String, value: String?) = set(key, value)
        override fun putInt(key: String, value: Int) = set(key, value)
        override fun putLong(key: String, value: Long) = set(key, value)
        override fun putFloat(key: String, value: Float) = set(key, value)
        override fun putBoolean(key: String, value: Boolean) = set(key, value)
        override fun putStringSet(key: String, values: MutableSet<String>?): SharedPreferences.Editor = throw UnsupportedOperationException()
        override fun remove(key: String) = set(key, null)
        override fun clear(): SharedPreferences.Editor {
            clear = true
            return this
        }
        override fun commit(): Boolean = change(clear, sets)
        override fun apply() {
            change(clear, sets)
        }
    }

    companion object {
        private const val TAG = "mw2"
        private val files = HashMap<String, SettingsFile>()

        /** The app's settings: one object a process, so a change of the file is read once. */
        fun of(context: Context): SettingsFile {
            val file = File(context.applicationContext.dataDir, "shared_prefs/mw2.xml")
            return synchronized(files) { files.getOrPut(file.path) { SettingsFile(file) } }
        }
    }
}
