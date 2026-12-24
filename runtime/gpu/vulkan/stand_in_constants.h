#pragma once
// The constants a stand-in is drawn with (MW2_ASYNC_PIPELINES, renderer_draw.cpp,
// State::Drawn). An object whose pipeline is still compiling is drawn with the
// shaders it had the frame before and with the pixel constants, booleans and
// loop counts it was drawn with then. Those lie in the arena of the frame slot
// the draw was made in, and a slot's arena is written again when the slot is
// begun again, kFrameSlots begins later.
//
// A begin is not a frame: BeginFrame also runs in the middle of a frame, when a
// render target or a resolve destination is made anew (RetireBeforeDestroy),
// when the arena is half spent, and for a query bracket. Such a frame spends
// two or three slots, and a stand-in in the next frame, or later in the same
// one, finds the slot of its object's draw written again: the offsets it holds
// then name the constants of another draw.
//
// So the constants are kept before that can happen. When a slot is begun, the
// draws recorded in the slot it is about to write over (they are in the frames
// the stand-ins read from, this one and the one before) have their windows
// copied out of the arena into the frame's own store, once for every window
// the draws share; a stand-in reads them from there. Nothing is copied by the
// draws themselves, and a frame that spends one slot copies nothing: the begin
// that overwrites a slot comes kFrameSlots begins after the draws, and a
// frame's draws are kept for one frame more.
//
// The rule, without a device in it: tests/stand_in_constants_test.cpp.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace vk::stand_in
{
    // The booleans and the loop counts of a draw, in the arena.
    constexpr uint32_t kBooleanBytes = 8 * 4;
    constexpr uint32_t kLoopBytes = 32 * 4;
    // The most a frame's store holds. A window that does not fit is not kept;
    // its draw is then not stood in for (Alive is false), never given
    // another's constants.
    constexpr size_t kMostKeptBytes = size_t(16) << 20;

    // What one begin of a slot did.
    struct Kept
    {
        uint32_t draws = 0;     // draws that were in the slot written over
        uint32_t windows = 0;   // distinct windows copied
        uint64_t bytes = 0;     // bytes copied
        uint32_t lost = 0;      // draws whose windows did not fit
    };

    // `draws` are recorded in order of the slot begin they were drawn in
    // (`slotBegin`), the frame's draws and the stand-ins among them alike. Each
    // has `pixelFloats`, `booleans` and `loops`: where its windows lie in the
    // arena, from the arena's start; `pixelConstants`: its pixel program
    // reads the first (`pixelBytes` of them); and `held`, false until the
    // windows are copied, from when they are offsets into `store`.
    //
    // `begun` is the number of begins now made, the one just made included: it
    // writes the arena of the slot begun `slots` begins before it, and the draws
    // of that begin are the ones kept. Call it before anything is written
    // there. `arena` is the arena's memory, whose offsets the draws hold.
    template <class Draw>
    Kept Keep(std::vector<Draw>& draws, std::vector<uint8_t>& store, const uint8_t* arena, uint64_t begun,
              uint32_t slots, uint32_t pixelBytes)
    {
        Kept kept;
        if (begun < slots || draws.empty()) return kept;
        const uint64_t written = begun - slots;
        const auto before = [](const Draw& draw, uint64_t at) { return draw.slotBegin < at; };
        const auto first = std::lower_bound(draws.begin(), draws.end(), written, before);
        if (first == draws.end() || first->slotBegin != written) return kept;
        // Its windows, by where each lies in the arena: draws that did not
        // change the constants point at the same one.
        std::unordered_map<uint32_t, uint32_t> placed;
        for (auto draw = first; draw != draws.end() && draw->slotBegin == written; ++draw)
        {
            kept.draws++;
            if (draw->held) continue;
            // All or nothing: a draw is never left with some of its windows
            // kept and the others gone.
            const uint32_t at[3] = { draw->pixelConstants ? draw->pixelFloats : UINT32_MAX, draw->booleans, draw->loops };
            const uint32_t size[3] = { pixelBytes, kBooleanBytes, kLoopBytes };
            size_t needed = 0;
            for (uint32_t i = 0; i < 3; i++)
                if (at[i] != UINT32_MAX && !placed.contains(at[i])) needed += size[i];
            if (store.size() + needed > kMostKeptBytes)
            {
                kept.lost++;
                continue;
            }
            uint32_t to[3] = { 0, 0, 0 };
            for (uint32_t i = 0; i < 3; i++)
            {
                if (at[i] == UINT32_MAX) continue;
                auto [place, fresh] = placed.try_emplace(at[i], uint32_t(store.size()));
                if (fresh)
                {
                    store.insert(store.end(), arena + at[i], arena + at[i] + size[i]);
                    kept.windows++;
                    kept.bytes += size[i];
                }
                to[i] = place->second;
            }
            if (draw->pixelConstants) draw->pixelFloats = to[0];
            draw->booleans = to[1];
            draw->loops = to[2];
            draw->held = true;
        }
        return kept;
    }

    // Whether a stand-in can read the draw's windows: they are still in the
    // arena (its slot has not been begun again) or were kept.
    template <class Draw>
    bool Alive(const Draw& draw, uint64_t begun, uint32_t slots)
    {
        return draw.held || draw.slotBegin + slots > begun;
    }

    // The counts that are written to the log as they are reached (a run that
    // is stopped from outside writes no summary): 1, 10, 100, 1000 ...
    constexpr bool Milestone(uint64_t count)
    {
        if (!count) return false;
        while (count % 10 == 0) count /= 10;
        return count == 1;
    }

    // Where a window of a draw that is Alive is now: `at` is the field of the
    // draw that names it (pixelFloats, booleans or loops).
    template <class Draw>
    const uint8_t* From(const Draw& draw, uint32_t at, const std::vector<uint8_t>& store, const uint8_t* arena)
    {
        return (draw.held ? store.data() : arena) + at;
    }

    // The draw of the frame before that shares the most of an object's indices,
    // where none has the very same ones: of the same output state and first
    // vertex (`state`), its `indexBytes` bytes of indices from `indices`
    // overlapping `bytes` from `from`; the last of those that share the most, or
    // null. The title draws the world's surfaces in view that share a material as
    // one, over the run of indices they lie in, so the run changes as the view
    // moves; indices two such runs share are the same surface in the same material.
    template <class Draw>
    const Draw* Merged(const std::vector<Draw>& draws, uint64_t state, uint32_t from, uint32_t bytes)
    {
        const Draw* found = nullptr;
        uint64_t most = 1;
        for (const Draw& draw : draws)
        {
            if (draw.state != state) continue;
            const uint64_t first = std::max(from, draw.indices);
            const uint64_t end = std::min(uint64_t(from) + bytes, uint64_t(draw.indices) + draw.indexBytes);
            if (end < first + most) continue;
            most = end - first;
            found = &draw;
        }
        return found;
    }

    // Whether an object with no draw of the very same indices the frame before
    // may be stood in for by Merged's. The world's surfaces are merged runs both
    // where they lay the depth down and where they are drawn in colour over a
    // depth laid down before, testing it and writing none; neither is blended.
    // Sprites and marks are, and take new places in one buffer every frame:
    // another's indices there are not the same surface.
    inline bool MayMerge(bool writesDepth, bool blended)
    {
        return writesDepth || !blended;
    }
}
