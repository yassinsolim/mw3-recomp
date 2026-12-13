#include "movie_texture.h"

#ifdef T_Cinematic_PublishFrame
#include <ppc_recomp_shared.h>
#include "guest.h"
#include "kernel/physical.h"
#include "log.h"

#include <array>
#include <atomic>
#include <cstring>
#include <mutex>

namespace
{
    // R_Cinematic_Update publishes a Bink buffer only after its decode has
    // finished. The PowerPC routine writes back the planes' cache lines before
    // exposing their texture headers. On the host, recompiled Bink writes
    // directly into guest RAM, so a late GPU texture read can otherwise see the
    // slot change out from under it (#16). Keep the bytes visible at writeback
    // separate from the decoder's live working memory.
    constexpr uint32_t kCinematic = 0x83C902E8;
    constexpr uint32_t kSlotStride = 0x70, kSizesStride = 0x20;
    constexpr size_t kCacheLine = 128;
    struct PlaneOffsets { uint32_t address, size; };
    constexpr std::array kPlanes = { PlaneOffsets{0x8F0, 0x554}, PlaneOffsets{0x650, 0x548},
                                     PlaneOffsets{0x730, 0x54C}, PlaneOffsets{0x810, 0x550} };
    constexpr uint32_t kExtents = 0x870;
    constexpr uint32_t kExtentsBytes = 8;
    struct Plane
    {
        std::shared_ptr<uint8_t[]> bytes;
        size_t capacity = 0, size = 0;
        uint32_t physical = 0;
    };
    std::mutex g_mutex;
    std::atomic<bool> g_active{false};
    std::array<std::array<Plane, kPlanes.size()>, 2> g_slots;

    const Plane* Find(uint32_t physical)
    {
        for (const auto& slot : g_slots)
            for (const Plane& plane : slot)
                if (plane.physical == physical) return &plane;
        return nullptr;
    }

    void Publish(uint32_t slot)
    {
        if (slot >= g_slots.size())
        {
            if (g_active.exchange(false, std::memory_order_acq_rel))
            {
                const std::lock_guard lock(g_mutex);
                g_slots = {};
            }
            return;
        }
        const std::lock_guard lock(g_mutex);
        for (size_t i = 0; i < kPlanes.size(); ++i)
        {
            const auto offsets = kPlanes[i];
            const uint32_t address = *GuestPtr<be32>(kCinematic + offsets.address + slot * kSlotStride);
            const uint32_t header = *GuestPtr<be32>(kCinematic + kExtents + slot * kSlotStride);
            uint32_t extentsBytes = *GuestPtr<be32>(kCinematic + offsets.size + slot * kSizesStride);
            if (offsets.size == kPlanes[0].size && header && *GuestPtr<be32>(header) == uint32_t(address) &&
                *GuestPtr<be32>(header + 4) > extentsBytes)
                extentsBytes = *GuestPtr<be32>(header + 4);
            const uint32_t bytes = extentsBytes;
            Plane& plane = g_slots[slot][i];
            const uint32_t physical = address && bytes ? kernel::ToPhysical(address) : 0;
            if (!physical) { plane = {}; continue; }
            const size_t size = (size_t(bytes) + kCacheLine - 1) & ~(kCacheLine - 1);
            if (plane.capacity < size || plane.bytes.use_count() != 1)
            {
                plane.bytes = std::make_shared_for_overwrite<uint8_t[]>(size);
                plane.capacity = size;
            }
            std::memcpy(plane.bytes.get(), GuestPtr<uint8_t>(address), size);
            plane.physical = physical;
            plane.size = size;
        }
        g_active.store(true, std::memory_order_release);
    }
}

std::shared_ptr<const uint8_t[]> movie_texture::Read(uint32_t physical, size_t bytes)
{
    if (!physical || !g_active.load(std::memory_order_acquire)) return {};
    const std::lock_guard lock(g_mutex);
    const Plane* plane = Find(physical);
    if (plane && bytes > plane->size)
        LOGI("ssdd: published plane %08X has %zu of requested %zu bytes", physical, plane->size, bytes);
    return plane && bytes <= plane->size ? plane->bytes : nullptr;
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
