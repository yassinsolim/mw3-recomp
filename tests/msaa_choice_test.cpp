// Whether the title's multisampled surfaces are drawn at one sample
// (runtime/gpu/vulkan/msaa_choice.h):
//
//   * MW2_NO_MSAA on and no count: one sample (the app's Off and FXAA, the phone's default);
//   * MW2_NO_MSAA on and MW2_MSAA=2 or more: the count stands, a player's .env line at Off;
//   * MW2_NO_MSAA on and MW2_MSAA of 0 or 1: still one sample;
//   * MW2_NO_MSAA off: multisampling whatever the count (the 2x stop, the 4x stop, a PC);
//   * a count is read from 2 to 8: "-1" (which strtoull wraps to the largest number),
//     4294967296 (zero in the renderer's 32-bit count) and 9 or more are none;
//   * the launcher shows what the game draws for both lines (msaa::Shown);
//   * the renderer reads the environment through msaa::OffFromEnv and ForcedFromEnv, and
//     nothing else (the last checks read renderer.cpp, renderer_targets.cpp and
//     launcher/settings.cpp: a call to msaa::Off with other arguments, or none, fails here).
#include "gpu/vulkan/msaa_choice.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
    int g_failures = 0;
    int g_checks = 0;

    void Check(bool ok, const std::string& what)
    {
        g_checks++;
        if (ok) return;
        g_failures++;
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    }

    void Set(const char* name, const char* value)
    {
#ifdef _WIN32
        _putenv_s(name, value ? value : "");  // an empty value removes the variable on Windows
#else
        if (value) setenv(name, value, 1);
        else unsetenv(name);
#endif
    }

    // The renderer's reading of the two variables, as the game would see them.
    struct Env { const char* noMsaa; const char* count; };

    std::string Read(const std::string& relative)
    {
        std::ifstream in(std::string(MW2_RUNTIME_DIR) + "/" + relative, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        return text.str();
    }

    bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

    int Count(const std::string& text, const std::string& part)
    {
        int n = 0;
        for (size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) n++;
        return n;
    }
}

int main()
{
    Check(msaa::Off(true, 0), "off with no count is 1x");
    Check(msaa::Off(true, 1), "off with a count of 1 is 1x");
    for (uint64_t count : { 2ull, 3ull, 4ull, 8ull })
        Check(!msaa::Off(true, count), "off with MW2_MSAA=" + std::to_string(count) + " draws the count");
    for (uint64_t count : { 0ull, 1ull, 2ull, 4ull, 8ull })
        Check(!msaa::Off(false, count), "not off with MW2_MSAA=" + std::to_string(count) + " is multisampled");

    // A count is 2 to 8. A typo is none: -1 is the largest number strtoull makes, and
    // 2^32 is zero once the renderer holds it in 32 bits (it drew 8x and 4x).
    for (uint64_t count : { 9ull, 16ull, 255ull, 256ull, 4294967295ull, 4294967296ull, 4294967298ull,
                            4294967300ull, 9223372036854775808ull, 18446744073709551615ull })
    {
        Check(msaa::Off(true, count), "off with MW2_MSAA=" + std::to_string(count) + " is still 1x");
        Check(msaa::Forced(count) == 0, "MW2_MSAA=" + std::to_string(count) + " is no count");
    }
    for (uint64_t count : { 0ull, 1ull })
        Check(msaa::Forced(count) == 0, "MW2_MSAA=" + std::to_string(count) + " is no count");
    for (uint32_t count = 2; count <= 8; count++)
        Check(msaa::Forced(count) == count, "MW2_MSAA=" + std::to_string(count) + " is the count");

    // MW2_MSAA set empty (what the app writes for a title with no multisampling) reads as no count.
    static_assert(msaa::Off(true, 0), "empty count");
    static_assert(!msaa::Off(true, 4), "a count of 4");
    static_assert(msaa::Off(true, 4294967296ull), "2^32 is not a count");
    static_assert(msaa::Off(true, 18446744073709551615ull), "-1 is not a count");
    static_assert(!msaa::Off(true, 8) && msaa::Off(true, 9), "8 is the most");

    // What the launcher shows: the same answer as the game's.
    Check(msaa::Shown(true, 0) == 0, "launcher: off alone shows 0");
    Check(msaa::Shown(true, 1) == 0, "launcher: off with 1 shows 0");
    Check(msaa::Shown(true, 4) == 4, "launcher: off with MW2_MSAA=4 shows 4, as the game draws it");
    Check(msaa::Shown(true, 8) == 8, "launcher: off with MW2_MSAA=8 shows 8");
    Check(msaa::Shown(true, 18446744073709551615ull) == 0, "launcher: off with -1 shows 0");
    Check(msaa::Shown(false, 0) == 2, "launcher: nothing set shows the console's 2");
    Check(msaa::Shown(false, 4) == 4, "launcher: MW2_MSAA=4 shows 4");
    Check(msaa::Shown(false, 16) == 2, "launcher: a count past 8 is the title's 2");
    for (uint64_t count : { 0ull, 1ull, 2ull, 3ull, 4ull, 8ull, 9ull, 4294967296ull, 18446744073709551615ull })
        for (bool noMsaa : { false, true })
            Check((msaa::Shown(noMsaa, count) == 0) == msaa::Off(noMsaa, count),
                  "launcher and game agree on one sample, MW2_NO_MSAA " + std::to_string(noMsaa) + " MW2_MSAA " + std::to_string(count));

    // The environment as the renderer reads it (renderer.cpp's msaa::OffFromEnv and
    // renderer_targets.cpp's msaa::ForcedFromEnv, through env.h's own parsing).
    struct Row { Env env; bool off; uint32_t forced; };
    const Row rows[] = {
        { { nullptr, nullptr }, false, 0 },
        { { "1", nullptr }, true, 0 },
        { { "1", "" }, true, 0 },
        { { "1", "0" }, true, 0 },
        { { "1", "1" }, true, 0 },
        { { "1", "abc" }, true, 0 },
        { { "1", "2" }, false, 2 },
        { { "1", "4" }, false, 4 },
        { { "1", " 4" }, false, 4 },
        { { "1", "8" }, false, 8 },
        { { "1", "9" }, true, 0 },
        { { "1", "-1" }, true, 0 },
        { { "1", "4294967296" }, true, 0 },
        { { "1", "18446744073709551616" }, true, 0 },
        { { "0", "4" }, false, 4 },
        { { "", "4" }, false, 4 },
        { { nullptr, "-1" }, false, 0 },
        { { nullptr, "4294967296" }, false, 0 },
        { { nullptr, "4" }, false, 4 },
    };
    for (const Row& row : rows)
    {
        Set("MW2_NO_MSAA", row.env.noMsaa);
        Set("MW2_MSAA", row.env.count);
        const std::string what = std::string("MW2_NO_MSAA=") + (row.env.noMsaa ? row.env.noMsaa : "<unset>") +
                                 " MW2_MSAA=" + (row.env.count ? row.env.count : "<unset>");
        Check(msaa::OffFromEnv() == row.off, what + ": one sample " + (row.off ? "yes" : "no"));
        Check(msaa::ForcedFromEnv() == row.forced, what + ": the forced count is " + std::to_string(row.forced));
    }
    Set("MW2_NO_MSAA", nullptr);
    Set("MW2_MSAA", nullptr);

    // The wiring: the renderer asks the environment only through the two functions above, and
    // the launcher through msaa::Shown. A reader of its own, a flipped answer or a dropped call
    // changes these lines.
    const std::string renderer = Read("gpu/vulkan/renderer.cpp");
    Check(Has(renderer, "const bool off = msaa::OffFromEnv();"), "renderer.cpp: off comes from msaa::OffFromEnv");
    Check(Count(renderer, "msaa::") == 1, "renderer.cpp: msaa:: is used once, for the off switch");
    Check(!Has(renderer, "env::Flag(\"MW2_NO_MSAA\")") && !Has(renderer, "env::Number(\"MW2_MSAA\")"),
          "renderer.cpp: no reader of the two variables of its own (the log line reads MW2_MSAA as text only)");
    Check(Has(renderer, "g.msaa = !off && depthResolve"), "renderer.cpp: g.msaa is off when the switch says so");
    const std::string targets = Read("gpu/vulkan/renderer_targets.cpp");
    Check(Has(targets, "static const uint32_t forced = msaa::ForcedFromEnv();"), "renderer_targets.cpp: the count comes from msaa::ForcedFromEnv");
    Check(Has(targets, "if (forced && guestSamples)"), "renderer_targets.cpp: a count is used when there is one");
    Check(!Has(targets, "\"MW2_MSAA\""), "renderer_targets.cpp: no reader of its own");
    const std::string launcher = Read("../launcher/settings.cpp");
    Check(Has(launcher, "return int(msaa::Shown(noMsaa, count));"), "launcher/settings.cpp: Msaa() shows msaa::Shown");
    Check(Has(launcher, "msaa_choice.h"), "launcher/settings.cpp: includes msaa_choice.h");

    if (g_failures)
    {
        std::fprintf(stderr, "%d of %d checks failed\n", g_failures, g_checks);
        return 1;
    }
    std::printf("msaa-choice: %d checks passed\n", g_checks);
    return 0;
}
