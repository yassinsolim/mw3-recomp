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
    Check(bots::ChooseClass(5, 3) == 3, "pin 5, one past the last class, is no pin");

    // The same text and draw always give the same class.
    Check(bots::ChooseClass(bots::ParseClass("5", bots::kAnyClass), 0) == 4, "MW2_BOT_CLASS=5 is the last class");
    Check(bots::ChooseClass(bots::ParseClass("1", bots::kAnyClass), 4) == 0, "MW2_BOT_CLASS=1 is the first class");

    // The console line: "class" as a whole word, any case, then the answer.
    Check(bots::IsClassLine("class 3"), "class 3 is a class line");
    Check(bots::IsClassLine("CLASS random"), "CLASS random is a class line");
    Check(bots::IsClassLine("class"), "class alone is a class line");
    Check(bots::IsClassLine("class\r\n"), "class with a line end is a class line");
    Check(!bots::IsClassLine("classic"), "classic is not a class line");
    Check(!bots::IsClassLine("clas 3"), "clas is not a class line");
    Check(!bots::IsClassLine("skill 3"), "skill is not a class line");
    Check(!bots::IsClassLine("3"), "a count is not a class line");
    Check(!bots::IsClassLine(""), "an empty rest is not a class line");
    Check(!bots::IsClassLine(nullptr), "no rest is not a class line");
    {
        const char* line = "class 4";
        Check(bots::IsClassLine(line) && bots::ParseClass(line + 5, bots::kAnyClass) == 3, "bots class 4 pins the fourth class");
        line = "class sniper";
        Check(bots::IsClassLine(line) && bots::ParseClass(line + 5, 2) == 2, "bots class sniper keeps the setting");
        line = "class";
        Check(bots::IsClassLine(line) && bots::ParseClass(line + 5, 1) == 1, "bots class alone keeps the setting");
    }

    // 5-bit class pools: exclusions (!5 / no-shield), comma lists and ranges.
    Check(bots::ParseClassPool("no-shield", bots::kAllClasses) == bots::kNoRiotShield, "no-shield excludes class 5");
    Check(bots::ParseClassPool("NoShield", bots::kAllClasses) == bots::kNoRiotShield, "NoShield is case-insensitive");
    Check(bots::ParseClassPool("no-riot", bots::kAllClasses) == bots::kNoRiotShield, "no-riot excludes class 5");
    Check(bots::ParseClassPool("!5", bots::kAllClasses) == bots::kNoRiotShield, "!5 excludes class 5");
    Check(bots::ParseClassPool("1-4", bots::kAllClasses) == bots::kNoRiotShield, "1-4 selects classes 1..4");
    Check(bots::ParseClassPool("1,2,4", bots::kAllClasses) == 0x0Bu, "1,2,4 sets bits 0,1,3");
    Check(bots::ParseClassPool("1-5,!5", bots::kAllClasses) == bots::kNoRiotShield, "1-5,!5 clears bit 4");
    Check(bots::ParseClassPool("!3,!5", bots::kAllClasses) == 0x0Bu, "!3,!5 leaves 1,2,4");
    Check(bots::ParseClassPool("4", bots::kAllClasses) == 0x08u, "single class 4 sets bit 3");
    Check(bots::SingleClass(0x08u) == 3, "SingleClass(0x08) == 3");
    Check(bots::SingleClass(bots::kNoRiotShield) == bots::kAnyClass, "SingleClass(4-class pool) == kAnyClass");
    Check(bots::CountPool(bots::kNoRiotShield) == 4, "CountPool(kNoRiotShield) == 4");
    for (const char* allWord : { "0", "random", "any", "off", "all", " ALL\n" })
        Check(bots::ParseClassPool(allWord, bots::kNoRiotShield) == bots::kAllClasses,
              std::string("all-pool word ") + allWord);
    // Invalid or empty pools keep the fallback.
    for (const char* bad : { "", " ", "!1-5", "5-1", "1,", ",2", "1-6", "!0", "1x", "sniper" })
        Check(bots::ParseClassPool(bad, 0x0Bu) == 0x0Bu, std::string("bad pool keeps fallback: ") + bad);
    Check(bots::ParseClassPool(nullptr, 0x0Bu) == 0x0Bu, "null pool keeps fallback");

    // ChooseFromPool never returns an excluded class and covers every allowed class.
    bool seen[bots::kDefaultClasses]{};
    for (int draw = -20; draw < 40; ++draw) {
        const int picked = bots::ChooseFromPool(bots::kNoRiotShield, draw);
        Check(picked >= 0 && picked < 4, "kNoRiotShield never picks class 5 (index 4)");
        seen[picked] = true;
    }
    Check(seen[0] && seen[1] && seen[2] && seen[3] && !seen[4], "kNoRiotShield covers classes 1..4 only");
    Check(bots::ChooseFromPool(0, 3) == 3, "empty mask falls back to all five classes");

    if (g_failures) {
        std::printf("%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("bot class: all checks passed\n");
    return 0;
}
