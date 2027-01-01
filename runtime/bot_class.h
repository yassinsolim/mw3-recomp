#pragma once

// Which of the five default classes a bot asks for (bots.cpp, the class menu).
// A bot answers the title's class menu with one of the five default classes:
// drawn from all five, from a subset/exclusion pool (MW2_BOT_CLASS=!5 or
// no-shield to keep Modern Warfare 2 bots out of Riot Control, or a comma/range
// list such as 1,2,4 or 1-4), or pinned to one class (MW2_BOT_CLASS=<1-5>, or
// the console's `bots class <...>`, C0436: bots that all take the sniper's
// class for a quickscoping match). The five are in the menu's order, 1 the
// first (`class0`, or `assault_mp` in Call of Duty 4 and World at War) and 5
// the last (`class4`, `sniper_mp`, Riot Control in Modern Warfare 2).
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

    // 5-bit class pool masks: bit i allows default class i (1-based class i+1).
    constexpr uint8_t kAllClasses = (1u << kDefaultClasses) - 1u;  // 0x1F: classes 1..5
    constexpr uint8_t kNoRiotShield = kAllClasses & ~uint8_t(1u << 4); // 0x0F: classes 1..4 (MW2 excludes Riot Control)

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

        constexpr bool ClassDigit(char c)
        {
            return c >= '1' && c <= ('0' + kDefaultClasses);
        }
    }

    constexpr uint8_t MaskForPinned(int pinned)
    {
        return (pinned >= 0 && pinned < kDefaultClasses) ? uint8_t(1u << pinned) : kAllClasses;
    }

    constexpr int CountPool(uint8_t mask)
    {
        mask &= kAllClasses;
        int n = 0;
        for (int i = 0; i < kDefaultClasses; ++i)
            if (mask & uint8_t(1u << i)) ++n;
        return n;
    }

    // If `mask` allows exactly one class, returns its 0-based index; otherwise kAnyClass.
    constexpr int SingleClass(uint8_t mask)
    {
        mask &= kAllClasses;
        if (CountPool(mask) != 1) return kAnyClass;
        for (int i = 0; i < kDefaultClasses; ++i)
            if (mask & uint8_t(1u << i)) return i;
        return kAnyClass;
    }

    // A player's answer as a 5-bit pool of allowed default classes:
    //   - "0", "random", "any", "off", "all"  -> kAllClasses (0x1F)
    //   - "no-shield", "noshield", "no-riot"  -> kNoRiotShield (0x0F, excludes class 5)
    //   - Comma-separated items of single class ("3"), range ("1-4"), or
    //     exclusion ("!5", "!3-5"): all-exclusion starts from kAllClasses and
    //     clears each excluded bit; positive items select those bits (and any
    //     exclusions then clear from them). An empty resulting pool or any
    //     malformed item returns `fallback`.
    constexpr uint8_t ParseClassPool(const char* text, uint8_t fallback)
    {
        const uint8_t safeFallback = (fallback & kAllClasses) ? uint8_t(fallback & kAllClasses) : kAllClasses;
        if (!text) return safeFallback;
        while (detail::Space(*text)) ++text;
        if (*text == '\0') return safeFallback;

        if ((text[0] == '0' && (text[1] == '\0' || detail::Space(text[1]))) ||
            detail::Word(text, "random") || detail::Word(text, "any") ||
            detail::Word(text, "off") || detail::Word(text, "all"))
            return kAllClasses;

        if (detail::Word(text, "no-shield") || detail::Word(text, "noshield") ||
            detail::Word(text, "no-riot"))
            return kNoRiotShield;

        uint8_t include = 0;
        uint8_t exclude = 0;
        bool hasInclude = false;
        bool hasExclude = false;

        const char* p = text;
        while (*p && !detail::Space(*p)) {
            bool neg = false;
            if (*p == '!') {
                neg = true;
                ++p;
            }
            if (!detail::ClassDigit(*p)) return safeFallback;
            const int first = *p - '1';
            ++p;
            int last = first;
            if (*p == '-') {
                ++p;
                if (!detail::ClassDigit(*p)) return safeFallback;
                last = *p - '1';
                ++p;
                if (last < first) return safeFallback;
            }
            uint8_t bits = 0;
            for (int i = first; i <= last; ++i) bits |= uint8_t(1u << i);
            if (neg) {
                exclude |= bits;
                hasExclude = true;
            } else {
                include |= bits;
                hasInclude = true;
            }
            if (*p == ',') {
                ++p;
                if (*p == '\0' || detail::Space(*p)) return safeFallback;
            } else if (*p != '\0' && !detail::Space(*p)) {
                return safeFallback;
            }
        }
        if (!hasInclude && !hasExclude) return safeFallback;
        const uint8_t result = uint8_t((hasInclude ? include : kAllClasses) & ~exclude) & kAllClasses;
        return result ? result : safeFallback;
    }

    // Draws uniformly from the classes set in `mask`. Empty/corrupt masks draw
    // from all five classes.
    constexpr int ChooseFromPool(uint8_t mask, int draw)
    {
        mask &= kAllClasses;
        if (!mask) mask = kAllClasses;
        const int count = CountPool(mask);
        int pick = draw % count;
        if (pick < 0) pick += count;
        for (int i = 0; i < kDefaultClasses; ++i) {
            if (mask & uint8_t(1u << i)) {
                if (pick == 0) return i;
                --pick;
            }
        }
        return 0;
    }

    // Legacy single-class parser preserved for callers/tests that expect a
    // single pin (0..4) or kAnyClass.
    constexpr int ParseClass(const char* text, int fallback)
    {
        if (!text) return fallback;
        while (detail::Space(*text)) ++text;
        if (detail::ClassDigit(text[0]) && (text[1] == '\0' || detail::Space(text[1])))
            return text[0] - '1';
        if ((text[0] == '0' && (text[1] == '\0' || detail::Space(text[1]))) ||
            detail::Word(text, "random") || detail::Word(text, "any") || detail::Word(text, "off"))
            return kAnyClass;
        return fallback;
    }

    // The class a bot asks for: the pinned one, or `draw` folded into 0 to 4.
    constexpr int ChooseClass(int pinned, int draw)
    {
        return ChooseFromPool(MaskForPinned(pinned), draw);
    }

    // The host's console line `bots class <...>`, as bots::ConsoleLine has it
    // once "bots " is taken off: `rest` starts with the word "class" (any case)
    // and nothing glued to it; the answer is what follows.
    constexpr bool IsClassLine(const char* rest)
    {
        return rest && detail::Word(rest, "class");
    }
}
