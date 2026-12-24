// The constants a stand-in is drawn with (runtime/gpu/vulkan/stand_in_constants.h):
// an object whose pipeline is compiling is drawn with its earlier draw's pixel
// constants, booleans and loop counts, which lie in the arena of the frame slot
// that draw was made in. A slot's arena is written again when the slot is begun
// again, three begins later, and a frame that spends two or three slots (a
// render target made anew in the middle of it) reaches that while the draw is
// still the frame before's. The windows are then kept before the slot is written
// over, and a stand-in reads them from where they are kept.
//
// The arena here is a byte array in three slots; a draw writes its windows into
// the slot it is made in, as the renderer's does, and a begin of a slot fills it
// with what the new frame's draws would write.
//
// And which draw stands in for an object whose indices are new, the title having
// merged it with other surfaces the frame before.
#include "stand_in_constants.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    int g_failures = 0;

    void Check(bool ok, const std::string& what)
    {
        if (ok) return;
        g_failures++;
        std::printf("FAILED: %s\n", what.c_str());
    }

    using namespace vk::stand_in;

    constexpr uint32_t kSlots = 3;
    constexpr uint32_t kSlotBytes = 64 * 1024;
    constexpr uint32_t kPixelBytes = 4096;

    // The renderer's State::Drawn, with what the rule reads of it.
    struct Draw
    {
        uint64_t id = 0;
        uint64_t slotBegin = 0;
        uint32_t pixelFloats = 0, booleans = 0, loops = 0;
        bool pixelConstants = false, held = false;
        uint64_t state = 0;
        uint32_t indices = 0, indexBytes = 0;
    };

    struct Frame
    {
        std::vector<Draw> draws;
        std::vector<uint8_t> kept;
    };

    // The renderer's arena and slot counter.
    struct Device
    {
        std::vector<uint8_t> arena = std::vector<uint8_t>(kSlots * kSlotBytes + kPixelBytes, 0);
        uint64_t begins = 0;
        uint32_t used = 0;          // in the current slot
        Frame frames[2];
        uint32_t now = 0;           // the frame being drawn

        uint32_t SlotBase() const { return uint32_t((begins - 1) % kSlots) * kSlotBytes; }

        // BeginFrame: the next slot, its draws kept first, then its arena written over.
        Kept Begin(uint8_t overwrite)
        {
            begins++;
            Kept total;
            for (Frame& frame : frames)
            {
                const Kept kept = Keep(frame.draws, frame.kept, arena.data(), begins, kSlots, kPixelBytes);
                total.draws += kept.draws;
                total.windows += kept.windows;
                total.bytes += kept.bytes;
                total.lost += kept.lost;
            }
            used = 0;
            // The new use of the slot overwrites all of it before the frame is
            // done; that is the worst case for a stand-in reading the old one.
            std::memset(arena.data() + SlotBase(), overwrite, kSlotBytes);
            return total;
        }

        // A draw's windows, written into the current slot: where it lies is
        // from the arena's start. `sharePixel` points at the window of the draw
        // before (no constant changed).
        Draw Record(uint64_t id, uint8_t pattern, bool pixelConstants, const Draw* sharePixel = nullptr)
        {
            Draw draw;
            draw.id = id;
            draw.slotBegin = begins;
            draw.pixelConstants = pixelConstants;
            if (sharePixel) draw.pixelFloats = sharePixel->pixelFloats;
            else
            {
                draw.pixelFloats = SlotBase() + used;
                std::memset(arena.data() + draw.pixelFloats, pattern, kPixelBytes);
                used += kPixelBytes;
            }
            draw.booleans = SlotBase() + used;
            std::memset(arena.data() + draw.booleans, pattern ^ 0x40, kBooleanBytes);
            used += kBooleanBytes;
            draw.loops = SlotBase() + used;
            std::memset(arena.data() + draw.loops, pattern ^ 0x80, kLoopBytes);
            used += kLoopBytes;
            frames[now].draws.push_back(draw);
            return draw;
        }

        void FinishFrame()
        {
            now ^= 1;
            frames[now].draws.clear();
            frames[now].kept.clear();
        }

        // What a stand-in for `draw` (one of the frame before's) reads.
        bool Reads(const Draw& draw, uint8_t pattern, bool pixel = true) const
        {
            const Frame& from = frames[now ^ 1];
            const uint8_t* p = From(draw, draw.pixelFloats, from.kept, arena.data());
            const uint8_t* b = From(draw, draw.booleans, from.kept, arena.data());
            const uint8_t* l = From(draw, draw.loops, from.kept, arena.data());
            bool same = true;
            if (pixel)
                for (uint32_t i = 0; i < kPixelBytes; i++) same = same && p[i] == pattern;
            for (uint32_t i = 0; i < kBooleanBytes; i++) same = same && b[i] == uint8_t(pattern ^ 0x40);
            for (uint32_t i = 0; i < kLoopBytes; i++) same = same && l[i] == uint8_t(pattern ^ 0x80);
            return same;
        }

        // Whether the draw's slot still stands as the draw left it: the rule
        // before this change (renderer_draw.cpp's guard).
        bool AliveBefore(const Draw& draw) const { return draw.slotBegin + kSlots > begins; }
    };

    // One slot a frame: a stand-in in the next frame finds the constants in the
    // arena, and nothing is copied.
    void OneSlotFrames()
    {
        Device d;
        d.Begin(0x11);
        const Draw a = d.Record(1, 0xA1, true);
        d.FinishFrame();
        const Kept kept = d.Begin(0x22);
        Check(kept.draws == 0 && kept.windows == 0 && kept.bytes == 0, "a frame of one slot copies nothing");
        Check(Alive(a, d.begins, kSlots) && !a.held, "its draw is alive, in the arena");
        Check(d.Reads(d.frames[d.now ^ 1].draws[0], 0xA1), "the stand-in reads the arena");
        // a second frame's begin: the frame before the next is the one of the second
        d.Record(2, 0xB2, true);
        d.FinishFrame();
        d.Begin(0x33);
        Check(d.frames[d.now ^ 1].kept.empty(), "still nothing kept after three frames");
    }

    // The fault: frame N takes slots 1 and 2 (a target made anew), the next
    // frame begins slot 3 and a target again slot 4, which writes slot 1 over.
    void MidFrameRetire()
    {
        Device d;
        d.Begin(0x11);                          // begin 1: frame N
        d.Record(1, 0xA1, true);
        d.Begin(0x12);                          // begin 2: frame N after a retire
        d.Record(2, 0xA2, true);
        d.FinishFrame();
        d.Begin(0x13);                          // begin 3: frame N+1
        // Frame N+1 makes a target anew: begin 4 writes the arena of begin 1.
        const Kept kept = d.Begin(0xEE);
        const Draw& first = d.frames[d.now ^ 1].draws[0];
        Check(d.AliveBefore(first) == false, "the rule before lost the first draw's constants");
        Check(Alive(first, d.begins, kSlots), "the constants of the first draw were kept");
        Check(first.held, "it is marked kept");
        Check(kept.draws == 1 && kept.windows == 3, "one draw, three windows kept at begin 4");
        Check(d.Reads(first, 0xA1), "the stand-in reads the first draw's own constants, not those written over");
        const Draw& second = d.frames[d.now ^ 1].draws[1];
        Check(!second.held && Alive(second, d.begins, kSlots), "the second draw's slot is not written yet");
        Check(d.Reads(second, 0xA2), "and it reads its own too");
        d.Begin(0xEF);                          // begin 5 writes the second's slot over
        Check(d.begins == 5, "five begins made");
        Check(d.frames[d.now ^ 1].draws[1].held, "kept at the next begin");
        Check(d.Reads(d.frames[d.now ^ 1].draws[1], 0xA2), "the second still reads its own");
        Check(d.Reads(d.frames[d.now ^ 1].draws[0], 0xA1), "the first still does");
    }

    // A stand-in's own draw is recorded in the frame it is made in; the frame
    // after it reads the copy that was made into that frame's arena.
    void DrawsOfTheFrameBeingDrawn()
    {
        Device d;
        d.Begin(0x11);
        d.Record(1, 0xA1, true);
        d.Begin(0x12);
        d.Begin(0x13);
        // The current frame's own draw of begin 1 is kept when begin 4 comes,
        // though the frame it is in has not finished.
        d.Begin(0x14);
        const Draw& draw = d.frames[d.now].draws[0];
        Check(draw.held && Alive(draw, d.begins, kSlots), "a draw of the frame being drawn is kept too");
        Check(d.frames[d.now].kept.size() == kPixelBytes + kBooleanBytes + kLoopBytes, "in that frame's own store");
        d.FinishFrame();
        Check(d.Reads(d.frames[d.now ^ 1].draws[0], 0xA1), "and read from it by the next frame");
    }

    // Draws that share a window (no constant changed between them) share one copy.
    void SharedWindows()
    {
        Device d;
        d.Begin(0x11);
        const Draw first = d.Record(1, 0xA1, true);
        d.Record(2, 0xA1, true, &first);
        d.Record(3, 0xA1, true, &first);
        d.FinishFrame();
        d.Begin(0x12);
        d.Begin(0x13);
        const Kept kept = d.Begin(0x14);
        Check(kept.draws == 3, "three draws in the slot");
        Check(kept.windows == 1 + 3 * 2, "one pixel window and a boolean and a loop window each");
        Check(kept.bytes == kPixelBytes + 3 * (kBooleanBytes + kLoopBytes), "and the bytes of those");
        const Frame& from = d.frames[d.now ^ 1];
        Check(from.draws[0].pixelFloats == from.draws[1].pixelFloats &&
                  from.draws[1].pixelFloats == from.draws[2].pixelFloats,
              "they still share it");
        for (uint32_t i = 0; i < 3; i++) Check(d.Reads(from.draws[i], 0xA1), "each reads the window");
    }

    // A pixel program that reads no constants has none kept: only the booleans and loops.
    void NoPixelConstants()
    {
        Device d;
        d.Begin(0x11);
        d.Record(1, 0xA1, false);
        d.FinishFrame();
        d.Begin(0x12);
        d.Begin(0x13);
        const Kept kept = d.Begin(0x14);
        Check(kept.windows == 2 && kept.bytes == kBooleanBytes + kLoopBytes, "only booleans and loops");
        Check(d.Reads(d.frames[d.now ^ 1].draws[0], 0xA1, false), "which read right");
    }

    // The draws of other begins are not touched.
    void OnlyThatSlot()
    {
        Device d;
        d.Begin(0x11);
        d.Record(1, 0xA1, true);
        d.Begin(0x12);
        d.Record(2, 0xA2, true);
        d.Begin(0x13);
        d.Record(3, 0xA3, true);
        const Kept kept = d.Begin(0x14);
        Check(kept.draws == 1, "the begin that writes slot 1 keeps only its draws");
        const Frame& frame = d.frames[d.now];
        Check(frame.draws[0].held && !frame.draws[1].held && !frame.draws[2].held, "the others stay in the arena");
        Check(Alive(frame.draws[1], d.begins, kSlots) && Alive(frame.draws[2], d.begins, kSlots), "and are alive");
        // again at the same begin: nothing more is copied
        const size_t size = d.frames[d.now].kept.size();
        Keep(d.frames[d.now].draws, d.frames[d.now].kept, d.arena.data(), d.begins, kSlots, kPixelBytes);
        Check(d.frames[d.now].kept.size() == size, "a second call at the same begin copies nothing");
    }

    // The store has a limit: a draw that does not fit is not kept, is not alive,
    // and is never read from the arena that was written over.
    void StoreFull()
    {
        Device d;
        d.Begin(0x11);
        // 4,200 draws of 4 KB windows each (distinct) cannot fit in 16 MB; the arena of the
        // test is small, so the windows are made to lie over each other and the sizes are
        // what the limit counts.
        Frame& frame = d.frames[d.now];
        for (uint32_t i = 0; i < 4200; i++)
        {
            Draw draw;
            draw.id = i;
            draw.slotBegin = d.begins;
            draw.pixelConstants = true;
            draw.pixelFloats = (i * 8) % (kSlotBytes - kPixelBytes);
            draw.booleans = 1024 * 40 + (i % 8) * kBooleanBytes + kLoopBytes * 16;
            draw.loops = 1024 * 40 + (i % 8) * kLoopBytes;
            frame.draws.push_back(draw);
        }
        // Make every pixel window distinct: more windows than the arena has offsets for
        // is not needed -- distinct offsets 8 bytes apart are distinct windows.
        d.Begin(0x12);
        d.Begin(0x13);
        const Kept kept = d.Begin(0x14);
        Check(kept.lost > 0, "some draws did not fit");
        Check(frame.kept.size() <= kMostKeptBytes, "the store stays within its limit");
        uint32_t held = 0, dead = 0;
        for (const Draw& draw : frame.draws)
        {
            if (draw.held) held++;
            else if (!Alive(draw, d.begins, kSlots)) dead++;
            else Check(false, "a draw neither kept nor lost");
        }
        Check(held + dead == 4200 && dead == kept.lost, "the draws are kept or not alive, nothing between");
        Check(held > 0, "the first draws were kept");
    }

    // Nothing to do before the arena has been written over once.
    void EarlyBegins()
    {
        std::vector<Draw> draws;
        std::vector<uint8_t> store;
        const std::vector<uint8_t> arena(16, 0);
        Check(Keep(draws, store, arena.data(), 1, kSlots, kPixelBytes).draws == 0, "no draws, nothing kept");
        Draw one;
        one.slotBegin = 1;
        draws.push_back(one);
        Check(Keep(draws, store, arena.data(), 2, kSlots, kPixelBytes).draws == 0, "too early at begin 2");
        Check(Keep(draws, store, arena.data(), 3, kSlots, kPixelBytes).draws == 0, "too early at begin 3");
        Check(Alive(one, 3, kSlots) && !Alive(one, 4, kSlots), "alive up to begin 3, not at 4 unless kept");
    }

    void Milestones()
    {
        Check(!Milestone(0) && Milestone(1) && !Milestone(2) && Milestone(10) && !Milestone(11) && Milestone(100) &&
                  !Milestone(200) && Milestone(1000000),
              "the count is logged at powers of ten");
    }

    void MergedSurfaces()
    {
        // World at War's Dome at the frames after the sun's shadows came on: the
        // runs of indices of one material, in one output state.
        const auto run = [](uint64_t state, uint32_t indices, uint32_t bytes) {
            Draw draw;
            draw.state = state;
            draw.indices = indices;
            draw.indexBytes = bytes;
            return draw;
        };
        const std::vector<Draw> draws = { run(1, 0xA631A346, 0xC0), run(1, 0xA631ACBE, 0x90), run(1, 0xA631AD60, 0x9C),
                                          run(2, 0xA631ACBE, 0x13E), run(1, 0xFFFFFFF0, 0x10), run(1, 0xA6320000, 0x40),
                                          run(1, 0xA6320000, 0x40) };
        Check(Merged(draws, 1, 0xA631A346, 0x48) == &draws[0], "part of a run: the run");
        Check(Merged(draws, 1, 0xA631ACBE, 0x13E) == &draws[2], "two runs drawn as one: the one that shares the most");
        Check(Merged(draws, 2, 0xA631A346, 0x48) == nullptr, "no run of another output state");
        Check(Merged(draws, 1, 0xA631A406, 0x18) == nullptr, "a run that begins where another ends shares nothing");
        Check(Merged(draws, 1, 0xA631A320, 0x26) == nullptr, "nor one that ends where it begins");
        Check(Merged(draws, 1, 0xA6320010, 0x10) == &draws[6], "drawn twice: the last of them");
        Check(Merged(draws, 1, 0xFFFFFFF8, 0x8) == &draws[4], "a run that ends where the addresses do");
        Check(Merged(draws, 1, 0xA631A346, 0) == nullptr, "no indices");
        Check(Merged(std::vector<Draw>(), 1, 0xA631A346, 0x48) == nullptr, "no frame before");
    }

    void WhatMayMerge()
    {
        // Modern Warfare 2's S.S.D.D. on the Retroid Pocket Flip 2, the frame the
        // sun's shadows came on: the world's surfaces are drawn in colour after
        // the depth was laid down, so they test it and write none, and are not
        // blended (1,200 of the frame before's 1,249 recorded draws). Seven runs
        // that had changed were skipped, though a run of the frame before in the
        // same state held all their indices, and stayed skipped: holes in the
        // ground for 15 frames.
        Check(MayMerge(false, false), "the world's colour after its depth: merged");
        Check(MayMerge(true, false), "what writes the depth: merged, as before");
        // Sprites and marks take new places in one buffer every frame: another
        // sprite's indices are not this one's.
        Check(!MayMerge(false, true), "a sprite or a mark: not merged");
        Check(MayMerge(true, true), "blended and writing the depth: as before");
    }
}

int main()
{
    OneSlotFrames();
    MidFrameRetire();
    DrawsOfTheFrameBeingDrawn();
    SharedWindows();
    NoPixelConstants();
    OnlyThatSlot();
    StoreFull();
    EarlyBegins();
    Milestones();
    MergedSurfaces();
    WhatMayMerge();
    if (g_failures) { std::printf("%d checks failed\n", g_failures); return 1; }
    std::printf("stand-in constants: all checks passed\n");
    return 0;
}
