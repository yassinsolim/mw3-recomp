package com.mw2.recomp

/**
 * What the install screen says of the text the runtime's installer returns
 * when it did not finish (NativeBridge.nativeInstall).
 *
 * A stop the player asked for with CANCEL is no failure, and the installer
 * says it with one word, [CANCELLED] (runtime/install/install.cpp). That word
 * is no sentence for a player: it was put after "The install did not finish:"
 * as if it were a reason, while the sentence written for this
 * (install_cancelled: what was copied is kept, starting again carries on) was
 * only said for a copy of a cloud document.
 */
object InstallError {
    /** The installer's word for a stop the player asked for; install.cpp says it when its cancel flag is set. */
    const val CANCELLED = "cancelled"

    fun isCancelled(error: String?): Boolean = error == CANCELLED

    /** The sentence for [error]: [cancelled] for a stop the player asked for, else [failed] given the installer's own text. */
    fun said(error: String, cancelled: () -> String, failed: (String) -> String): String =
        if (isCancelled(error)) cancelled() else failed(error)
}
