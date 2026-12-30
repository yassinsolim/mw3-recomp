package com.mw2.recomp

/**
 * The relay's last answer about open lobbies, from the lines nativeLiveLobbies
 * (runtime/android/jni.cpp) writes. A line that is not one of them is passed
 * over. Nothing in it says who is in a lobby or where he is.
 */
class LiveLobbies(val state: Int, val title: String, val games: List<Game>, val lobbies: List<Lobby>) {
    /** [title] is its id in hex; [players] everybody in it, [lobbies] those anyone can join. */
    data class Game(val title: String, val players: Int, val lobbies: Int)

    /** [token] is what joins it. [people] leaves its [bots] out; [map] is a file's name, empty in a lobby. */
    data class Lobby(
        val token: Long,
        val people: Int,
        val slots: Int,
        val bots: Int,
        val playing: Boolean,
        val map: String,
        val mode: String,
    ) {
        /** "mp_dome" as a player reads it. */
        val place: String
            get() = map.removePrefix("mp_").removePrefix("zm_").replace('_', ' ').trim().replaceFirstChar { it.uppercaseChar() }
    }

    companion object {
        // OpenLobbies::State in runtime/online/service.h.
        const val LOOKING = 1
        const val LISTED = 2

        fun parse(text: String): LiveLobbies {
            val lines = text.split('\n').map { it.split('\t') }
            return LiveLobbies(
                lines[0][0].toIntOrNull() ?: 0,
                lines[0].getOrElse(1) { "" },
                lines.filter { it[0] == "g" }.mapNotNull(::game),
                lines.filter { it[0] == "l" }.mapNotNull(::lobby),
            )
        }

        private fun game(of: List<String>): Game? {
            if (of.size != 4) return null
            return Game(of[1], of[2].toIntOrNull() ?: return null, of[3].toIntOrNull() ?: return null)
        }

        private fun lobby(of: List<String>): Lobby? {
            if (of.size != 8) return null
            return Lobby(
                of[1].toULongOrNull(16)?.toLong() ?: return null,
                of[2].toIntOrNull() ?: return null,
                of[3].toIntOrNull() ?: return null,
                of[4].toIntOrNull() ?: return null,
                of[5] == "1",
                of[6],
                of[7],
            )
        }
    }
}
