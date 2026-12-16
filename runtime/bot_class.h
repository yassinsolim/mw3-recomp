#pragma once

// Which of the five default classes a bot asks for (bots.cpp, the class menu).
// A bot answers the title's class menu with one of the five default classes: a
// random one, as it always has, or the one a player pinned with
// MW2_BOT_CLASS=<1-5> or the console's `bots class <1-5>` (C0436: bots that
// all take the sniper's class for a quickscoping match). The five are in the
// menu's order, 1 the first (`class0`, or `assault_mp` in Call of Duty 4 and
// World at War) and 5 the last (`class4`, `sniper_mp`).
//
// Pure functions on text and numbers, so tests/bot_class_test.cpp holds the
// rule without a title.
#include <cstdint>

namespace bots
{
    // The default classes a title's class menu answers (class0 to class4).
    constexpr int kDefaultClasses = 5;

    // No class pinned: every bot draws one at random.
    constexpr int kAnyClass = -1;

    namespace detail
    {
        constexpr char Lower(char c)
        {
            return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
        }

        constexpr bool Space(char c)
        {
            return c == ' ' || c == '\t' || c == '\r' || c == '\n';
        }

        // The word starting at `text` is exactly `word` (lower case), ended by
        // a space or the end of the text.
        constexpr bool Word(const char* text, const char* word)
        {
            while (*word) {
                if (Lower(*text) != *word) return false;
                ++text, ++word;
            }
            return *text == '\0' || Space(*text);
        }
    }

    // A player's answer as the class to pin: "1" to "5" are the first to the
    // last default class (0 to 4), and "0", "random", "any" and "off" ask for
    // none pinned (kAnyClass). Anything else, an empty text and a null one
    // included, is not an answer and gives `fallback` (the setting as it
    // stood), so a typing mistake does not change what a match is run with.
    // Leading blanks are skipped; a blank after the answer ends it.
    constexpr int ParseClass(const char* text, int fallback)
    {
        if (!text) return fallback;
        while (detail::Space(*text)) ++text;
        if (text[0] >= '1' && text[0] <= '5' && (text[1] == '\0' || detail::Space(text[1])))
            return text[0] - '1';
        if ((text[0] == '0' && (text[1] == '\0' || detail::Space(text[1]))) ||
            detail::Word(text, "random") || detail::Word(text, "any") || detail::Word(text, "off"))
            return kAnyClass;
        return fallback;
    }

    // The class a bot asks for: the pinned one, or `draw` (a random number the
    // caller has drawn, one every time so the server's random sequence is the
    // same pinned or not) folded into 0 to 4.
    constexpr int ChooseClass(int pinned, int draw)
    {
        if (pinned >= 0 && pinned < kDefaultClasses) return pinned;
        const int folded = draw % kDefaultClasses;
        return folded < 0 ? folded + kDefaultClasses : folded;
    }

    // The host's console line `bots class <1-5|random>`, as bots::ConsoleLine
    // has it once "bots " is taken off: `rest` starts with the word "class"
    // (any case) and nothing glued to it; the answer is what follows (ParseClass).
    constexpr bool IsClassLine(const char* rest)
    {
        return rest && detail::Word(rest, "class");
    }
}
