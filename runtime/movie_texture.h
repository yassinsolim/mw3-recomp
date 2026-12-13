#pragma once

#include <cstdint>
#include "title.h"

#ifdef T_Cinematic_PublishFrame
#include <cstddef>
#include <memory>

namespace movie_texture
{
    // A pin on a published plane. Subsequent publishes do not overwrite it
    // until the texture reader has finished. Empty for ordinary textures.
    std::shared_ptr<const uint8_t[]> Read(uint32_t physical, size_t bytes);
    bool Contains(uint32_t physical);
}
#endif
