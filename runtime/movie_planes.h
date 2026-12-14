#pragma once

// A movie plane's bytes as the title published them, apart from the memory
// the decoder goes on writing (movie_texture.cpp). No guest memory in here:
// the caller hands over the live bytes, so tests/movie_planes_test.cpp can
// put the decoder's writes and the texture reads in any order.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>

namespace movie_planes
{
    constexpr size_t kCacheLine = 128;

    inline size_t Lines(size_t bytes) { return (bytes + kCacheLine - 1) & ~(kCacheLine - 1); }

    struct Copy
    {
        std::shared_ptr<uint8_t[]> bytes;
        size_t capacity = 0, size = 0;
        // The most a texture read has asked of the plane. A plane's texture is
        // larger than the picture: its rows are rounded up to whole tiles, and
        // MW2's 1280x720 luma is read as 1280x736, 942,080 bytes against the
        // decoder's 921,600.
        size_t extent = 0;

        // The plane is published: `decoded` bytes at `live` are one whole
        // picture. They are copied, with as many more as a read has asked of
        // the plane, into a buffer no reader holds.
        void Publish(const uint8_t* live, size_t decoded)
        {
            const size_t wanted = std::max(Lines(decoded), extent);
            if (capacity < wanted || bytes.use_count() != 1)
            {
                bytes = std::make_shared_for_overwrite<uint8_t[]>(wanted);
                capacity = wanted;
            }
            std::memcpy(bytes.get(), live, wanted);
            size = wanted;
        }

        // Before a texture read of `wanted` bytes is given the copy: one that
        // asks for more than the copy holds widens it, the published bytes
        // kept and the rest taken from `live` as it is now -- rows below the
        // picture, which the decoder does not write and nothing draws -- and
        // every publish after it copies that much. True when it widened.
        bool Widen(const uint8_t* live, size_t wanted)
        {
            if (wanted <= size) return false;
            const size_t wider = Lines(wanted);
            auto grown = std::make_shared_for_overwrite<uint8_t[]>(wider);
            if (size) std::memcpy(grown.get(), bytes.get(), size);
            std::memcpy(grown.get() + size, live + size, wider - size);
            bytes = std::move(grown);
            capacity = size = extent = wider;
            return true;
        }
    };
}
