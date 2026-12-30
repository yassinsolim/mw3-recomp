#pragma once
// MW2_PIXEL_RECORD_BLOCK: where a pixel program's record texels are a dynamic
// uniform block (bindings::kPixelRecord), which devices have it and what a
// draw does with set 2 for it: the rules alone, with no device in them
// (tests/pixel_record_block_test.cpp). pipeline.cpp CreateDevice asks On,
// renderer_draw.cpp DrawInSlot asks For.
//
// A draw's record is another for nearly every draw: its first row says where
// the vertex constants are, which is another for every model. A block bound
// at every new record would begin a hardware draw at every one (Call of Duty
// 4's first scene pass went from 13.2 to 17.3 ms a frame on a Mali-G57 that
// way). So the block stays where it is while the draw's pixel program would
// read the same from it as from its own record, and such a draw joins the
// hardware draw before it as it did without the block.
#include <algorithm>
#include <cstdint>
#include <cstring>

#include "../../env.h"
#include "bindings.h"
#include "pipeline_cache_rules.h"

namespace vk::record_block
{
    constexpr uint32_t kArm = pipeline::cache_rules::kArm;

    // What MW2_PIXEL_RECORD_BLOCK says: -1 unset, else 0 or 1 as every flag
    // is read (env::Flag).
    inline int Asked()
    {
        return env::Text("MW2_PIXEL_RECORD_BLOCK") ? int(env::Flag("MW2_PIXEL_RECORD_BLOCK")) : -1;
    }

    // Whether the pixel shaders are built with the block. `form`: the device
    // has the one form the block replaces fetches in, a record a pixel read
    // as texels with the constants a uniform block already. There a Mali has
    // it unasked (measured on one, a Mali-G57 MC1), nothing else does, and
    // the switch decides either way: 0 is the fetches again on a Mali.
    //
    // Not an Adreno 650 under Turnip, which has the form and drew a frame in
    // 7 to 17% less of the chip's time with the block: Black Ops II's
    // campaign then took a GPU page fault or hang in 4 of 12 runs on a Flip 2
    // (Turnip 27.0.0-R2), some of them a lost device. That was the set bound
    // again between draws: the recorded start of a match faulted in 8 of 11
    // runs so and in none of 6 with the block in windows, which bind nothing
    // (pixel_windows.h). Still not unasked: no more than that recording was
    // run with the two together.
    constexpr bool On(bool form, int asked, uint32_t vendorID)
    {
        return form && (asked >= 0 ? asked != 0 : vendorID == kArm);
    }

    // The record the block is bound at, as a dword offset in the slot's
    // share (UINT32_MAX before a draw has bound it), and a copy of what
    // that record holds.
    struct Bound
    {
        uint32_t at = UINT32_MAX;
        uint32_t words = 0;
        uint32_t block[bindings::kRecordTexelVertexTextures]{};
    };

    // What a draw does with set 2: bound again or not, whether for the
    // record's block alone (a hardware draw the pixel constants would not
    // have begun), and whether the draw has another record than the block's
    // and reads the same from it, so bound nothing.
    struct Decision
    {
        bool bind = false, forRecordAlone = false, shared = false;
    };

    // `on`: the block is in use. `constantsMoved`: the draw's pixel shader
    // reads float constants that are elsewhere than set 2 is bound at, which
    // binds the set whatever the record. `texels`: what the draw's pixel
    // program reads of its record. `at`, `own`, `words`: the draw's record.
    // A bind moves the block to the draw's record, for the constants too:
    // the set is bound with both offsets, and the copy is the record's.
    inline Decision For(bool on, bool constantsMoved, const bindings::RecordTexels& texels, Bound& bound,
                        uint32_t at, const uint32_t* own, uint32_t words)
    {
        const bool other = on && bound.at != at;
        const bool moved = other && bindings::RecordTexelsDiffer(texels, bound.block, bound.words, own);
        if (!constantsMoved && !moved) return { false, false, other && texels.Any() };
        if (on)
        {
            bound.at = at;
            bound.words = std::min(words, bindings::kRecordTexelVertexTextures);
            std::memcpy(bound.block, own, bound.words * 4);
        }
        return { true, !constantsMoved, false };
    }
}
