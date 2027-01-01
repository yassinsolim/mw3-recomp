// The Adreno 6xx "gen1" class -- 615, 616, 618 and 619, the graphics chips of
// the Snapdragon 670/710/712/720G/730/732G/480/690/695/750G of 2019-21, about a
// quarter of a Snapdragon 865's (docs/drafts/older-hardware.md, section 6) --
// and what the app and the runtime give that class and no other chip. It is
// Mesa's own grouping (freedreno_devices.py: "a6xx gen1" is 615, 616, 618 and
// 619; 605 to 613 are "gen1 low", 620 and up gen2 and later), which a model
// the kernel names is read against here.
//
// Nothing of Android in it, so that the class, and what is given to it, are
// checked on the PC over a table of chip names and a phone each of the class and
// of the chips it must leave alone (tests/adreno_class_test.cpp). The Kotlin side
// (android/app/.../FrameRates.kt, adreno6xxGen1) reads the same text by the same
// rule and is checked over the same names (FrameRatesTest).
#pragma once

#include <cstdint>
#include <cstring>
#include <string>

namespace adreno
{
    // The chip number a kgsl model names, 0 where it names none. The kernel's
    // gpu_model node (/sys/class/kgsl/kgsl-3d0/gpu_model) says "Adreno650v3":
    // the word, the number and the revision. Some builds space the word from the
    // number ("Adreno 618"), and a revision letter may follow it ("Adreno619L",
    // "Adreno642L"): the number is the first run of digits after "Adreno", and
    // nothing else is read. A text that does not begin with "Adreno" (a Mali's
    // gpuinfo, an empty node) names no number.
    inline uint32_t Number(const char* model)
    {
        if (!model) return 0;
        const char word[] = "Adreno";
        const char* at = model;
        for (const char* letter = word; *letter; letter++, at++)
        {
            const char c = *at >= 'A' && *at <= 'Z' ? char(*at - 'A' + 'a') : *at;
            if (c != (*letter >= 'A' && *letter <= 'Z' ? char(*letter - 'A' + 'a') : *letter)) return 0;
        }
        while (*at == ' ') at++;
        uint32_t number = 0;
        for (; *at >= '0' && *at <= '9'; at++)
        {
            number = number * 10 + uint32_t(*at - '0');
            if (number > 99999) return 0;
        }
        return number;
    }

    // Whether the model is of the 6xx gen1 class: a 615 to a 619. 610 and 612
    // (gen1 low) are weaker still and are left as they were, as are 620 and
    // every 630, 640, 642L, 643, 644, 650 and 660 above them.
    inline bool Gen1(const char* model)
    {
        const uint32_t number = Number(model);
        return number >= 615 && number <= 619;
    }

    // The instant-boot shader budget (android::perf::PrewarmBudget): how many
    // recorded pipelines the start compiles before the first frame and for how
    // long. A strong phone compiles more up front and warms sooner; a weak one
    // keeps the conservative 15 pipelines / 250 ms. Sized by the device's memory
    // and fast cores, as it was, and for the gen1 class whatever its memory: an
    // 8 GB phone of that class has the memory and not the chip, and its two fast
    // cores took it to the second tier (25 / 400) before.
    struct Prewarm
    {
        uint32_t maxSync, deadlineMs;
    };
    inline Prewarm PrewarmTier(uint32_t totalMB, uint32_t fastCores, bool gen1)
    {
        if (gen1) return { 15, 250 };
        if (totalMB >= 8000 && fastCores >= 4) return { 40, 600 };
        if (totalMB >= 6000) return { 25, 400 };
        return { 15, 250 };
    }

    // Whether Turnip is opened with TU_DEBUG=syncdraw for `game` (game_name.h's
    // kGameName) on the chip: the Adreno 650 alone, and only the games shown to
    // hang it. On the Retroid Pocket Flip 2 (SM8250, kernel 4.19) Turnip
    // v27.0.0-R2 hung the GPU (kgsl "GPU hang detected") 7 times in 75 minutes
    // of Modern Warfare 3's ten-minute loop (status 00E59005), once in 71 minutes
    // of Modern Warfare 2 (00E59005, the same front-end stall). Black Ops hung
    // once in 70 minutes with another status, 00E795C7 (its back end busy as
    // well), not shown to be the same fault nor to be stopped by the flag, which
    // costs it about 22 points of scene width, so it is left out (an open fault,
    // docs/android.md). Call of Duty 4 played 65 minutes without a hang, but
    // then hung in its campaign 91 seconds into play on main 138826d6 with the
    // same 00E59005, so it is given the flag too. World at War played 66
    // minutes without a hang, and so did Black Ops II's multiplayer for 78.
    // Black Ops II's campaign, which is its own executable, lost the device
    // in Angola in a minute or two of play, more than once (00E59485 and the
    // like), and not with the flag, so `campaign` tells the two apart. The
    // flag costs: Modern Warfare 3's scene ran at 81% of its
    // width with it against 93 without, and 71.3 frames a second uncapped
    // against 81.4; Black Ops II's multiplayer at 58% against 70 to 100, 64.9 frames a
    // second uncapped against 80.6. The narrower flushall cost more uncapped,
    // gmem and nolrz hung (docs/android.md). With syncdraw, which has the
    // command processor wait for the GPU to be idle and its memory written at
    // each draw's flush, Modern Warfare 3 ran 130 minutes without a hang. Not
    // measured on another 6xx, so they are left as they were.
    inline bool TurnipSyncsDraws(const char* model, const char* game, bool campaign)
    {
        if (Number(model) != 650 || !game) return false;
        for (const char* hangs : { "Modern Warfare 3", "Modern Warfare 2", "Call of Duty 4: Modern Warfare" })
            if (std::strcmp(game, hangs) == 0) return true;
        return campaign && std::strcmp(game, "Call of Duty: Black Ops II") == 0;
    }

    // `flags`, a TU_DEBUG list (Mesa splits it at commas and spaces), with
    // `flag` added at its end, unless one of its flags is already that one.
    inline std::string WithFlag(std::string flags, const char* flag)
    {
        const std::string wanted = flag;
        for (size_t at = 0; at <= flags.size();)
        {
            size_t end = flags.find_first_of(", ", at);
            if (end == std::string::npos) end = flags.size();
            if (flags.compare(at, end - at, wanted) == 0) return flags;
            at = end + 1;
        }
        if (!flags.empty()) flags += ',';
        return flags + wanted;
    }

    // The TU_DEBUG Turnip is opened with (runtime/android/driver.cpp,
    // SetTurnipDebugOnAdreno6): what was asked (MW2_DRIVER_ENV, the game
    // folder's .env), noubwc on every 6xx unless MW2_ADRENO6_UBWC keeps the
    // compression on, and syncdraw where TurnipSyncsDraws says unless
    // MW2_ADRENO650_NO_SYNCDRAW leaves the draws as they were, to study the
    // hang. A switch only keeps a flag from being added: what was asked stays.
    inline std::string TurnipDebug(const char* asked, const char* model, const char* game, bool campaign,
                                   bool keepUbwc, bool noSyncdraw)
    {
        std::string flags = asked ? asked : "";
        if (!keepUbwc) flags = WithFlag(flags, "noubwc");
        if (!noSyncdraw && TurnipSyncsDraws(model, game, campaign)) flags = WithFlag(flags, "syncdraw");
        return flags;
    }
}
