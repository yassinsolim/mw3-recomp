#pragma once
// Which vertices a draw reaches, and what of a vertex buffer is copied for
// it. The rules only, with no device in them (tests/vertex_window_test.cpp);
// renderer_draw.cpp and renderer_arena.cpp apply them.
//
// The chip adds a number to every index of a draw before the vertex program
// has it (VGT_INDX_OFFSET, registers.h) -- an index read from the index
// buffer or one the chip counts itself -- and keeps 24 bits of the sum. It is
// how D3D passes DrawIndexedVertices' BaseVertexIndex and DrawVertices'
// StartVertex. A title that draws many meshes out of one vertex buffer, each
// by indices that count from its own first vertex, depends on it for every
// one of them; with the offset left out each is drawn from the buffer's
// first vertices, which is slabs and spikes where a level should be.
//
// A restart index is told by the index as the buffer has it, before the
// offset: the scan that finds a draw's least and greatest index leaves it out
// (renderer_arena.cpp), and the offset is added to what is left.
#include <algorithm>
#include <cstdint>

namespace vk::vertex_window
{
    // The greatest vertex the chip can be asked for.
    constexpr uint32_t kMostVertex = 0x00FFFFFF;

    // From the least and greatest index a draw names to the first and last
    // vertex it reaches. False, with nothing changed, where a sum leaves the
    // chip's 24 bits: such a draw's vertices are not where an index and an
    // offset say, and it is not made. An offset of nought is no offset at
    // all: the indices are the vertices, whatever they are.
    constexpr bool Reach(uint32_t& lowest, uint32_t& highest, int32_t offset)
    {
        if (!offset) return true;
        const int64_t first = int64_t(lowest) + offset, last = int64_t(highest) + offset;
        if (first < 0 || last > int64_t(kMostVertex)) return false;
        lowest = uint32_t(first);
        highest = uint32_t(last);
        return true;
    }

    // The first vertex of a draw without indices, whose vertices the chip
    // counts from the offset: D3D's StartVertex. For what reads such a
    // draw's vertices out of guest memory before the draw is made (a
    // clearing rectangle's corners).
    constexpr uint32_t FirstCounted(int32_t offset) { return offset > 0 ? uint32_t(offset) : 0; }

    // What a draw table entry counts from (bindings.h): the vertex the index
    // `countedFrom` names -- nought for a draw of 16-bit indices and for one
    // without indices, the least index of a draw of 32-bit ones. The vertex
    // stage adds an index's low bits to it, in 32 bits that wrap, so an
    // offset below nought is the same sum.
    constexpr uint32_t TableBase(uint32_t countedFrom, int32_t offset)
    {
        return countedFrom + uint32_t(offset);
    }

    // The dwords of a vertex buffer a draw reads through one fetch constant:
    // `first` dwords into the buffer, `words` of them; none where the draw
    // starts past the buffer's end.
    struct Span
    {
        uint32_t first = 0, words = 0;
    };

    // For a draw reaching vertices `lowest` to `highest` of a buffer the
    // fetch constant declares `declared` dwords long, a vertex being `stride`
    // dwords of which the program reads `tail`. The copy stops at the end of
    // the buffer the constant declares.
    constexpr Span Read(uint32_t lowest, uint32_t highest, uint32_t stride, uint32_t tail, uint32_t declared)
    {
        const uint64_t from = uint64_t(lowest) * stride;
        const uint64_t to = uint64_t(highest) * stride + tail;
        if (from >= declared) return {};
        const uint32_t first = uint32_t(from);
        const uint32_t last = uint32_t(std::min<uint64_t>(to, declared));
        if (last <= first) return {};
        return { first, last - first };
    }

    // A rectangle list's vertices are copied whole, `given` of them from the
    // draw's first vertex, and the corners it does not carry are written
    // after them: the dwords the buffer has of those.
    constexpr Span ReadRectangles(uint32_t lowest, uint32_t given, uint32_t stride, uint32_t declared)
    {
        const uint64_t from = uint64_t(lowest) * stride;
        if (from >= declared) return {};
        return { uint32_t(from), uint32_t(std::min<uint64_t>(uint64_t(given) * stride, declared - from)) };
    }

    // Whether a draw's vertices lie between the two bounds the chip holds a
    // vertex's index between after the offset is added (VGT_MIN_VTX_INDX and
    // VGT_MAX_VTX_INDX). The renderer does not hold them there: D3D sets the
    // bounds no tighter than what a draw names, and a run counts the draws
    // that say otherwise.
    constexpr bool Within(uint32_t lowest, uint32_t highest, uint32_t least, uint32_t most)
    {
        return lowest >= least && highest <= most;
    }

    // A vertex program is not handed the place of a copy but the place the
    // buffer's first vertex would have, `first` dwords before it, and adds
    // index times stride to that (WriteConstants). For a copy nearer the
    // share's start than its window is into the buffer that place is before
    // the share: a number that wrapped below nought, which the program
    // shifts down to dwords, two bits short of wrapping back when the
    // vertex is added. The dword it then names is 2^30 past the right one,
    // and is the right one only where the driver's own address, four times
    // that, wraps in 32 bits (an RTX 5080's did, with robust buffer access
    // on: 76 such copies in four frames drew the same picture). Under an
    // offset nearly every window is far into its buffer, so a copy made for
    // such a draw stands at least this many bytes into the frame slot's
    // share and depends on no driver for it.
    constexpr uint32_t LeastPlace(const Span& span) { return span.first * 4; }

    // What the vertex program is handed for a copy at `at` bytes into the
    // share: the byte the buffer's first vertex would be at.
    constexpr uint32_t Named(uint32_t at, const Span& span) { return at - span.first * 4; }
}
