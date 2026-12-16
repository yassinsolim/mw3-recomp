// Which default class a bot asks for (runtime/bot_class.h): a player's pin
// ("1" to "5", "random", ...) is read, a mistyped one keeps the setting as it
// stood, and a pinned class is the one every bot asks for while an unpinned
// bot takes the random draw, whatever the draw is.
//
// It asserts rather than reporting, so ctest passes or fails.
#include "bot_class.h"

#include <cstdio>
#include <string>

namespace
{
    int g_failures = 0;

    void Check(bool ok, const std::string& what)
    {
        if (ok) return;
        g_failures++;
        std::printf("FAILED: %s\n", what.c_str());
    }

    void Parse(const char* text, int fallback, int want)
    {
        const int got = bots::ParseClass(text, fallback);
        Check(got == want, std::string("ParseClass(\"") + (text ? text : "null") + "\", " + std::to_string(fallback) +
                           ") = " + std::to_string(got) + ", wanted " + std::to_string(want));
    }
}

int main()
{
    // 1 to 5 are the five default classes in the menu's order, 0 to 4.
    for (int n = 1; n <= 5; ++n) {
        const std::string text = std::to_string(n);
        Parse(text.c_str(), bots::kAnyClass, n - 1);
        Parse(text.c_str(), 3, n - 1);
    }
    Parse("  5", bots::kAnyClass, 4);
    Parse("5\n", bots::kAnyClass, 4);
    Parse("2 trailing words", bots::kAnyClass, 1);

    // No pin, however it is asked for.
    for (const char* word : { "0", "random", "Random", "RANDOM", "any", "off", " random\r\n" }) {
        Parse(word, 2, bots::kAnyClass);
        Parse(word, bots::kAnyClass, bots::kAnyClass);
    }

    // Not an answer: the setting stays as it was.
    for (const char* bad : { "", " ", "6", "7", "10", "15", "-1", "+2", "1x", "randomly", "ran", "sniper", "class4", "99999999999" }) {
        Parse(bad, 2, 2);
        Parse(bad, bots::kAnyClass, bots::kAnyClass);
    }
    Parse(nullptr, 4, 4);
    Parse(nullptr, bots::kAnyClass, bots::kAnyClass);

    // A pinned class is the one every bot asks for, whatever was drawn.
    for (int pinned = 0; pinned < bots::kDefaultClasses; ++pinned)
        for (int draw : { 0, 1, 2, 3, 4, 5, 99, -1, -7 })
            Check(bots::ChooseClass(pinned, draw) == pinned,
                  "pinned " + std::to_string(pinned) + " draw " + std::to_string(draw));

    // Unpinned, the draw decides, and it stays inside the five classes.
    for (int draw = 0; draw < bots::kDefaultClasses; ++draw)
        Check(bots::ChooseClass(bots::kAnyClass, draw) == draw, "unpinned draw " + std::to_string(draw));
    for (int draw : { 5, 6, 9, 100, -1, -5, -6, 2147483647, -2147483647 - 1 }) {
        const int got = bots::ChooseClass(bots::kAnyClass, draw);
        Check(got >= 0 && got < bots::kDefaultClasses, "unpinned draw " + std::to_string(draw) + " gives " + std::to_string(got));
    }
    // A pin that is outside the five (a stale or corrupt value) pins nothing.
    Check(bots::ChooseClass(7, 3) == 3, "pin 7 is no pin");
    Check(bots::ChooseClass(-5, 2) == 2, "pin -5 is no pin");

    // The same text and draw always give the same class.
    Check(bots::ChooseClass(bots::ParseClass("5", bots::kAnyClass), 0) == 4, "MW2_BOT_CLASS=5 is the last class");
    Check(bots::ChooseClass(bots::ParseClass("1", bots::kAnyClass), 4) == 0, "MW2_BOT_CLASS=1 is the first class");

    if (g_failures) {
        std::printf("%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("bot class: all checks passed\n");
    return 0;
}
