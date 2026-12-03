// Which vertices a draw reaches under a vertex index offset, what of a vertex
// buffer is copied for it, and that the vertex stage's own arithmetic then
// finds every vertex of the draw inside that copy
// (runtime/gpu/vulkan/vertex_window.h). An offset of nought changes nothing:
// the draws of the titles that never set one are made as they were.
#include "vertex_window.h"

#include <cstdint>
#include <cstdio>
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

    using namespace vk::vertex_window;

    // The scan of a draw's indices as renderer_arena.cpp makes it: the
    // restart index (all ones) is not a vertex; a list of nothing but
    // restarts comes out as vertex 0.
    template <typename Index>
    void Scan(const std::vector<Index>& indices, uint32_t& lowest, uint32_t& highest)
    {
        const Index restart = Index(~Index(0));
        Index low = restart, high = 0;
        for (const Index value : indices)
        {
            if (value < low) low = value;
            const Index counted = value == restart ? Index(0) : value;
            if (counted > high) high = counted;
        }
        lowest = low;
        highest = high;
        if (lowest > highest) lowest = highest;
    }

    constexpr uint32_t kIndexBits = 16;   // bindings::kTableIndexBits

    // The vertex a vertex program is given for one index of a draw: the
    // index as the index stream holds it (the entry above its low bits, and
    // below them the title's index less what the entry's first index is),
    // then the entry's base and the low bits added, in 32 bits.
    uint32_t VertexOf(uint32_t index, uint32_t countedFrom, int32_t offset)
    {
        const uint32_t encoded = index - countedFrom;                 // the draw's first entry is entry 0 here
        const uint32_t entry = encoded >> kIndexBits;
        const uint32_t base = TableBase(countedFrom, offset) + (entry << kIndexBits);
        return base + (encoded & ((1u << kIndexBits) - 1));
    }

    // The dword of the frame slot's share a vertex program reads a vertex's
    // first dword at: what it is handed for the buffer, shifted down to
    // dwords, and vertex times stride (shader_translator.cpp).
    uint32_t DwordOf(uint32_t named, uint32_t vertex, uint32_t stride) { return (named >> 2) + vertex * stride; }

    // Where a copy of `span` is made in a share whose arena has got to
    // `used` bytes, aligned as the arena aligns (renderer_arena.cpp,
    // AllocateBeyond).
    uint32_t PlaceOf(uint32_t used, const Span& span, uint32_t alignment = 256)
    {
        const uint32_t from = used > LeastPlace(span) ? used : LeastPlace(span);
        return (from + alignment - 1) & ~(alignment - 1);
    }

    // A whole draw: every index's vertex lies in the copy made for it.
    void DrawFindsItsVertices(const char* what, const std::vector<uint32_t>& indices, bool wide, int32_t offset,
                              uint32_t stride, uint32_t tail, uint32_t declared, uint32_t used)
    {
        uint32_t lowest = 0, highest = 0;
        if (wide) Scan(indices, lowest, highest);
        else Scan(std::vector<uint16_t>(indices.begin(), indices.end()), lowest, highest);
        const uint32_t countedFrom = wide ? lowest : 0;
        Check(Reach(lowest, highest, offset), std::string(what) + ": the draw is within reach");
        const Span span = Read(lowest, highest, stride, tail, declared);
        Check(span.words != 0, std::string(what) + ": something is copied");
        const uint32_t at = PlaceOf(used, span);
        Check(at >= LeastPlace(span), std::string(what) + ": the copy stands where the buffer's start has a place");
        const uint32_t named = Named(at, span);
        Check(named <= at, std::string(what) + ": what the program is handed did not wrap below nought");
        for (const uint32_t index : indices)
        {
            if (index == (wide ? 0xFFFFFFFFu : 0xFFFFu)) continue;      // a restart is no vertex
            const uint32_t vertex = VertexOf(index, countedFrom, offset);
            Check(vertex == uint32_t(int64_t(index) + offset), std::string(what) + ": a vertex is its index and the offset");
            const uint32_t dword = DwordOf(named, vertex, stride);
            Check(dword >= at / 4 && dword + tail <= at / 4 + span.words,
                  std::string(what) + ": a vertex is read inside the copy");
            // And it is the buffer's own dword: the copy starts `first` dwords in.
            Check(dword - at / 4 + span.first == vertex * stride, std::string(what) + ": and is the buffer's vertex");
        }
    }
}

int main()
{
    // ---- no offset: nothing is changed, whatever the indices are -------------
    {
        uint32_t lowest = 7, highest = 4000;
        Check(Reach(lowest, highest, 0) && lowest == 7 && highest == 4000, "no offset leaves a draw's vertices its indices");
        lowest = 0x12345678; highest = 0xFFFFFFF0;
        Check(Reach(lowest, highest, 0) && lowest == 0x12345678 && highest == 0xFFFFFFF0,
              "no offset refuses nothing, indices past 24 bits included");
        Check(TableBase(0, 0) == 0 && TableBase(1234, 0) == 1234, "no offset: an entry counts from the index it did");
        // The window copied is what it was: from the lowest vertex to the
        // tail of the highest, cut at the end the constant declares.
        const Span whole = Read(10, 19, 8, 6, 100000);
        Check(whole.first == 80 && whole.words == 19 * 8 + 6 - 80, "a window is lowest * stride to highest * stride + tail");
        const Span cut = Read(10, 19, 8, 6, 100);
        Check(cut.first == 80 && cut.words == 20, "cut at the buffer's declared end");
        Check(Read(10, 19, 8, 6, 80).words == 0, "nothing where the window starts at the buffer's end");
        Check(Read(10, 19, 8, 6, 79).words == 0, "nor past it");
        Check(Read(0, 0, 8, 0, 100).words == 0, "nor where the program reads nothing of a vertex");
        // A rectangle list's three corners each, from the buffer's start.
        const Span corners = ReadRectangles(0, 6, 5, 1000);
        Check(corners.first == 0 && corners.words == 30, "two rectangles' corners from the buffer's start");
        Check(ReadRectangles(0, 6, 5, 12).words == 12, "as many of them as the buffer declares");
        // A copy stands wherever the arena has got to.
        Check(LeastPlace(Span{ 0, 64 }) == 0 && Named(4096, Span{ 0, 64 }) == 4096, "a window at the buffer's start is named by its own place");
        Check(PlaceOf(4096, Span{ 0, 64 }) == 4096, "and is made where the arena is");
    }

    // ---- an offset moves the reach, and only the reach -----------------------
    {
        uint32_t lowest = 0, highest = 383;
        Check(Reach(lowest, highest, 171125) && lowest == 171125 && highest == 171508, "a mesh 171,125 vertices into its buffer");
        lowest = 300; highest = 900;
        Check(Reach(lowest, highest, -300) && lowest == 0 && highest == 600, "an offset below nought that the indices make up for");
        lowest = 299; highest = 900;
        Check(!Reach(lowest, highest, -300) && lowest == 299 && highest == 900,
              "one they do not make up for is out of reach, and nothing is changed");
        lowest = 0; highest = 0xFFFF;
        Check(Reach(lowest, highest, int32_t(kMostVertex) - 0xFFFF) && highest == kMostVertex, "up to the chip's last vertex");
        lowest = 0; highest = 0xFFFF;
        Check(!Reach(lowest, highest, int32_t(kMostVertex) - 0xFFFE), "and not one past it");
        lowest = 0x01000000; highest = 0x01000010;
        Check(!Reach(lowest, highest, 1), "nor 32-bit indices past 24 bits, once there is an offset");
        // A draw without indices counts its vertices from the offset: D3D's StartVertex.
        lowest = 0; highest = 5;
        Check(Reach(lowest, highest, 4096) && lowest == 4096 && highest == 4101, "six counted vertices from the 4,096th");
        Check(TableBase(0, 4096) == 4096, "whose entry counts from there");
        const Span corners = ReadRectangles(4096, 6, 5, 4096 * 5 + 12);
        Check(corners.first == 4096 * 5 && corners.words == 12, "a rectangle list's corners are read from its first vertex");
        Check(ReadRectangles(4096, 6, 5, 4096 * 5).words == 0, "none past the buffer's end");
        Check(FirstCounted(4096) == 4096 && FirstCounted(0) == 0, "what reads such a draw's vertices beforehand starts there too");
        Check(FirstCounted(-5) == 0, "and at the buffer's start for an offset no counted draw is made with");
    }

    // ---- the title's bounds do not size the copy ------------------------------
    // The chip holds a vertex's index between two bounds after the offset is
    // added; the renderer does not, and counts the draws that reach past
    // them. The copy is of the vertices the indices name, so such a draw
    // still reads inside it.
    {
        Check(Within(100, 200, 0, 0xFFFF) && Within(0, 0xFFFF, 0, 0xFFFF), "a draw inside its bounds");
        Check(!Within(16, 16, 14, 15), "one vertex at 16 is outside bounds of 14 to 15");
        Check(!Within(13, 15, 14, 15) && !Within(14, 16, 14, 15), "below the lower bound, above the upper");
        uint32_t lowest = 0, highest = 5;
        Check(Reach(lowest, highest, 16) && !Within(lowest, highest, 14, 15), "six counted vertices from 16, bounds 14 to 15");
        const Span span = Read(lowest, highest, 4, 4, 1u << 16);
        Check(span.first == 16 * 4 && span.words == 6 * 4, "the copy is of vertices 16 to 21, whatever the bounds");
    }

    // ---- restarts: told before the offset, and not vertices -------------------
    {
        const std::vector<uint16_t> strip = { 5, 6, 7, 0xFFFF, 9, 10, 11 };
        uint32_t lowest = 0, highest = 0;
        Scan(strip, lowest, highest);
        Check(lowest == 5 && highest == 11, "a restart index is not among a draw's vertices");
        Check(Reach(lowest, highest, 1000) && lowest == 1005 && highest == 1011, "nor is it moved by the offset");
        const std::vector<uint16_t> empty = { 0xFFFF, 0xFFFF };
        Scan(empty, lowest, highest);
        Check(lowest == 0 && highest == 0, "a list of nothing but restarts is vertex 0");
        Check(Reach(lowest, highest, 77) && lowest == 77 && highest == 77, "which the offset moves like any other");
        const std::vector<uint32_t> wide = { 70000, 0xFFFFFFFF, 70002, 70001 };
        Scan(wide, lowest, highest);
        Check(lowest == 70000 && highest == 70002, "the same for 32-bit indices");
    }

    // ---- the vertex stage finds every vertex of a draw in its copy -----------
    // 16-bit indices: one entry, counted from the offset.
    DrawFindsItsVertices("16-bit, no offset", { 0, 1, 2, 2, 1, 3 }, false, 0, 8, 8, 1u << 20, 4096);
    DrawFindsItsVertices("16-bit, a mesh far into its buffer", { 0, 1, 2, 383, 200, 7 }, false, 171125, 11, 11, 1u << 23, 4096);
    DrawFindsItsVertices("16-bit, the buffer's last vertices", { 65533, 65534, 65535 - 1 }, false, 289217, 8, 5, 1u << 23, 1 << 20);
    DrawFindsItsVertices("16-bit, an offset below nought", { 300, 301, 899 }, false, -300, 6, 6, 1u << 20, 0);
    DrawFindsItsVertices("16-bit with restarts", { 5, 6, 7, 0xFFFF, 9, 10, 11 }, false, 1000, 4, 4, 1u << 20, 8192);
    // 32-bit indices: counted from the least, as many entries as they span.
    DrawFindsItsVertices("32-bit, no offset", { 70000, 70001, 70002 }, true, 0, 8, 8, 1u << 23, 4096);
    DrawFindsItsVertices("32-bit across two entries", { 70000, 140000, 135535, 70001 }, true, 5000, 8, 8, 1u << 23, 4096);
    DrawFindsItsVertices("32-bit, an offset below nought", { 70000, 70001, 70002 }, true, -70000, 8, 8, 1u << 20, 0);
    // The copy of a window far into its buffer, made when the arena has not
    // got that far. Made where the arena is, the place the program is handed
    // wraps below nought and the dword it names for a vertex is 2^30 past
    // the right one: right only where a driver's address wraps back.
    {
        const Span span = Read(289217, 289300, 11, 11, 1u << 23);
        Check(LeastPlace(span) == 289217u * 11 * 4, "a window's least place is its start in the buffer");
        const uint32_t wrapped = Named(4096, span);
        Check(wrapped > 4096, "a copy made 4 KB into the share is named by a place that wrapped");
        Check(DwordOf(wrapped, 289217, 11) == (1u << 30) + 4096 / 4, "whose first vertex is named 2^30 dwords off");
        Check(PlaceOf(4096, span) >= LeastPlace(span), "the copy is made no nearer the share's start");
        Check(PlaceOf(64u << 20, span) == 64u << 20, "and where the arena is, once it is past that");
        Check(Named(PlaceOf(4096, span), span) < 256, "the buffer's first vertex is then at the share's start");
        Check(DwordOf(Named(PlaceOf(4096, span), span), 289217, 11) == PlaceOf(4096, span) / 4,
              "and the first vertex of the window is the first dword of the copy");
    }

    if (g_failures)
    {
        std::printf("%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("vertex window ok\n");
    return 0;
}
