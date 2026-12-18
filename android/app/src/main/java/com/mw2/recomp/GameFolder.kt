package com.mw2.recomp

import android.content.Context
import java.io.File

/**
 * The game folder, made sure of from the Java side before the runtime's
 * installer is asked to write into it.
 *
 * The runtime (runtime/install/install.cpp) makes the folder itself with a
 * plain mkdir, and that cannot always work: the app's external folder
 * (Android/data/<package>/files) is made by the system when the app asks
 * Context.getExternalFilesDir, and a native mkdir directly under Android/data
 * is refused on some phones ("No such file or directory", C0592: an OPPO on
 * Android 16, where the same install worked at one attempt and failed at the
 * next). So each attempt asks the system for the folder again first, then
 * makes the game folder in it, and says so in a sentence for the player when
 * that does not give a folder, instead of the runtime's errno text.
 */
object GameFolder {

    /**
     * The game folder after asking the system for the app's external folder
     * again and making the folder in it, or null when there is none to write
     * to. Never moves the game to another storage: the one chosen stays. A caller that gets null still asks the
     * runtime to install (its own mkdir may work where this one did not) and says the sentence only if that fails.
     */
    fun ensure(context: Context): File? = Setup.gameFolder(context).takeIf { make(it) }

    /** Whether [folder] is a folder after this: it was, or is now. Another thread making it first counts. */
    fun make(folder: File): Boolean = folder.isDirectory || folder.mkdirs() || folder.isDirectory
}
