#include "movie_texture.h"

#ifdef T_Cinematic_PublishFrame
#include <ppc_recomp_shared.h>
#include "guest.h"
#include "kernel/physical.h"
#include "log.h"
#include "movie_planes.h"

#include <array>
#include <atomic>
#include <cstring>
#include <mutex>

namespace
{
    // R_Cinematic_Update publishes a Bink buffer only after its decode has
    // finished. The PowerPC routine writes back the planes' cache lines before
    // exposing their texture headers. On the host, recompiled Bink writes
    // directly into guest RAM, and the renderer reads a texture a frame or so
    // after the title drew with it: at the 30 FPS limit that read could come
    // while the decoder was writing the slot's next picture, and the picture
    // on screen was two of the movie's, split across (#16). Texture reads of
    // a published plane are given the bytes as they were at writeback.
    constexpr uint32_t kCinematic = 0x83C902E8;
    constexpr uint32_t kSlotStride = 0x70, kSizesStride = 0x20;
    struct PlaneOffsets { uint32_t address, size; };
    constexpr std::array kPlanes = { PlaneOffsets{0x8F0, 0x554}, PlaneOffsets{0x650, 0x548},
                                     PlaneOffsets{0x730, 0x54C}, PlaneOffsets{0x810, 0x550} };
    struct Plane
    {
        movie_planes::Copy copy;
        uint32_t physical = 0, address = 0;
        // A read larger than its picture can be was told of (once a plane).
        bool tooLarge = false;
    };
    std::mutex g_mutex;
    std::atomic<bool> g_active{false};
    std::array<std::array<Plane, kPlanes.size()>, 2> g_slots;
    // Reads given a published copy, and of those the ones the decoder had
    // already written over in guest memory (sampled): each of those would
    // have drawn a picture other than the one published, or two at once.
    uint64_t g_reads = 0, g_overtaken = 0;

    Plane* Find(uint32_t physical)
    {
        for (auto& slot : g_slots)
            for (Plane& plane : slot)
                if (plane.physical == physical) return &plane;
        return nullptr;
    }

    bool Overtaken(const Plane& plane)
    {
        constexpr size_t kSamples = 8;
        const uint8_t* live = GuestPtr<uint8_t>(plane.address);
        const size_t step = plane.copy.size / kSamples & ~(movie_planes::kCacheLine - 1);
        for (size_t i = 0; i < kSamples; i++)
            if (std::memcmp(plane.copy.bytes.get() + i * step, live + i * step, movie_planes::kCacheLine))
                return true;
        return false;
    }

    void Publish(uint32_t slot)
    {
        if (slot >= g_slots.size())
        {
            if (g_active.exchange(false, std::memory_order_acq_rel))
            {
                const std::lock_guard lock(g_mutex);
                g_slots = {};
                if (g_reads)
                    LOGI("movie: %llu texture reads were given a published picture, %llu of them while the "
                         "decoder was writing over it", (unsigned long long)g_reads,
                         (unsigned long long)g_overtaken);
                g_reads = g_overtaken = 0;
            }
            return;
        }
        const std::lock_guard lock(g_mutex);
        for (size_t i = 0; i < kPlanes.size(); ++i)
        {
            const auto offsets = kPlanes[i];
            const uint32_t address = *GuestPtr<be32>(kCinematic + offsets.address + slot * kSlotStride);
            const uint32_t bytes = *GuestPtr<be32>(kCinematic + offsets.size + slot * kSizesStride);
            Plane& plane = g_slots[slot][i];
            const uint32_t physical = address && bytes ? kernel::ToPhysical(address) : 0;
            // Another movie's buffer: what reads asked of the last one does not hold.
            if (physical != plane.physical) plane = {};
            if (!physical) continue;
            plane.physical = physical;
            plane.address = address;
            plane.copy.Publish(GuestPtr<uint8_t>(address), bytes);
        }
        g_active.store(true, std::memory_order_release);
    }
}

std::shared_ptr<const uint8_t[]> movie_texture::Read(uint32_t physical, size_t bytes)
{
    if (!physical || !g_active.load(std::memory_order_acquire)) return {};
    const std::lock_guard lock(g_mutex);
    Plane* plane = Find(physical);
    if (!plane) return {};
    const size_t published = plane->copy.size;
    switch (plane->copy.Widen(GuestPtr<uint8_t>(plane->address), bytes))
    {
    case movie_planes::Copy::Fit::kTooLarge:
        if (!plane->tooLarge)
            LOGW("movie: plane %08X is read as %zu bytes, more than a texture of its %zu-byte picture is; "
                 "that read is given guest memory", physical, bytes, plane->copy.decoded);
        plane->tooLarge = true;
        return {};
    case movie_planes::Copy::Fit::kWidened:
        LOGI("movie: plane %08X is read as %zu bytes, the decoder's %zu; its copies hold that much now",
             physical, bytes, published);
        break;
    case movie_planes::Copy::Fit::kHeld:
        break;
    }
    g_reads++;
    if (Overtaken(*plane)) g_overtaken++;
    return plane->copy.bytes;
}

bool movie_texture::Contains(uint32_t physical)
{
    if (!physical || !g_active.load(std::memory_order_acquire)) return false;
    const std::lock_guard lock(g_mutex);
    return Find(physical) != nullptr;
}

GUEST_HOOK(T_Cinematic_PublishFrame)
{
    const uint32_t slot = ctx.r3.u32;
    Publish(slot);
    GUEST_ORIG(T_Cinematic_PublishFrame)(ctx, base);
}
#endif
