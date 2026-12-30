// XenonRecomp's patcher (XenonUtils/xex_patcher.cpp), compiled with its
// copies as moves.
//
// A delta patch moves parts of the image over themselves, and the patcher
// does it with memcpy, which need not copy overlapping bytes in order:
// Windows' and a Snapdragon 865's do, a Snapdragon 8 Gen 2's does not, and
// Advanced Warfare's title update came out as another executable on the AYN
// Thor (27,793 bytes of it differed). The patcher is the recompiler's source
// and stays as it is: a change to this repository's patch to it would have
// every game's code built again (cmake/game_abi.cmake).
//
// It also makes room for the update's image alone and unpacks the disc's
// there, and an update can make an image smaller: World at War's title update
// 7 takes 512 KB off the multiplayer's, which the patcher refused. It makes
// room for the larger of the two here; what is left over is behind the image
// the new header describes.
//
// Everything the patcher includes is included first, so the words are replaced
// in its own lines alone. A build without the recompiler's source has no
// patcher (CMakeLists.txt) and this file is empty in it.
#ifdef MW2_HAVE_XEX_PATCHER
#include <xex_patcher.h>
#include <xex.h>
#include <memory_mapped_file.h>

#include <algorithm>
#include <bit>
#include <cassert>
#include <climits>
#include <cstring>
#include <fstream>

#include <aes.hpp>
#include <lzx.h>
#include <mspack.h>
#include <TinySHA1.hpp>

namespace
{
    struct SecurityInfoWithRoom : Xex2SecurityInfo
    {
        // The patcher asks the update's header for the room to make, and the
        // disc's for the size of what it unpacks.
        uint32_t Room(const uint8_t* disc, const Xex2Header* discHeader) const
        {
            const auto* discInfo = reinterpret_cast<const Xex2SecurityInfo*>(disc + discHeader->securityOffset);
            return this == discInfo ? discInfo->imageSize.get()
                                    : std::max(imageSize.get(), discInfo->imageSize.get());
        }
    };
}

#define memcpy memmove
#define Xex2SecurityInfo SecurityInfoWithRoom
#define imageSize Room(xexBytes, xexHeader)
#include <xex_patcher.cpp>
#endif
