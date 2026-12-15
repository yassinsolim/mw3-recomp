// The lists of known_pipelines.h, a title each: what tools/known_pipelines.py
// wrote from the logs of runs of the title on the devices named in the list.
// Each line of a list is two program names (hashes of microcode) and six
// numbers of state, and a seventh where the runs drew it only with the sun's
// shadows on (kShadowsOnly); a list's heading says which runs it is of.
//
// Which title's list a build carries is its executable's, as CMakeLists.txt
// defines it: every title but Modern Warfare 2 is built with MW3_TITLE, and
// Ghosts with AW_TITLE as well, so a title's own name is asked first.
#include "known_pipelines.h"
#include "pipeline_key.h"

#include <iterator>

namespace
{
    constexpr vk::known::Pipeline kList[] = {
// Black Ops II is built as Black Ops' variant (BO1_TITLE beside BO2_TITLE): its programs are its own and
// no list was made of them, so it has none.
#if defined(BO2_TITLE)
#elif defined(BO1_TITLE) && defined(BO1_TITLE_MP)
#include "known_bo1mp.inc"
#elif defined(BO1_TITLE)
#include "known_bo1.inc"
#elif defined(COD4_TITLE) && defined(COD4_TITLE_MP)
#include "known_cod4mp.inc"
#elif defined(COD4_TITLE)
#include "known_cod4.inc"
#elif defined(BO3_TITLE) && defined(BO3_TITLE_ZM)
#include "known_bo3zm.inc"
#elif defined(AW_TITLE) && !defined(AW_TITLE_MP) && !defined(GHOSTS_TITLE)
#include "known_aw.inc"
#elif defined(GHOSTS_TITLE) && !defined(GHOSTS_TITLE_MP)
#include "known_ghosts.inc"
#elif defined(MW3_TITLE) && defined(MW3_TITLE_MP) && !defined(AW_TITLE) && !defined(BO3_TITLE) && \
    !defined(GHOSTS_TITLE) && !defined(WAW_TITLE)
#include "known_mw3mp.inc"
#elif defined(MW3_TITLE) && !defined(AW_TITLE) && !defined(BO3_TITLE) && !defined(GHOSTS_TITLE) && !defined(WAW_TITLE)
#include "known_mw3.inc"
#endif
        // The array's end, not a pipeline: a title without a list has it alone.
        {},
    };

    // The renderer's own number is what its key hashes to (pipeline_key.h): a
    // key whose fields or revision changed and whose kKeyStamp did not would
    // let every list through the comparison below with the rows of the key
    // before. Here and not in the header, so that the test still builds and
    // says the number to write.
    static_assert(vk::renderer::detail::kKeyStamp == vk::renderer::detail::KeyStampNow(),
                  "PipelineKey's layout or kKeyRevision changed and kKeyStamp did not: tests/known_pipelines_test.cpp "
                  "(ctest -R known-pipelines) says the number to write (runtime/gpu/vulkan/pipeline_key.h)");

    // A list is of the pipeline key it was written for (pipeline_key.h): one
    // of another key names pipelines no draw of this renderer asks for, and a
    // build that carries it does not compile; nor does one that carries a
    // list without a stamp (written before the stamps, or a merge that lost
    // the line), which nothing could compare.
#if defined(KNOWN_LIST_STAMP)
    static_assert(KNOWN_LIST_STAMP == vk::renderer::detail::kKeyStamp,
                  "the list this build carries is of another pipeline key than the renderer's: make it again "
                  "(runtime/gpu/vulkan/pipeline_key.h, tools/known_pipelines.py)");
#else
    static_assert(std::size(kList) == 1,
                  "the list this build carries has no KNOWN_LIST_STAMP: make it again "
                  "(runtime/gpu/vulkan/pipeline_key.h, tools/known_pipelines.py)");
#endif
}

std::span<const vk::known::Pipeline> vk::known::List() { return { kList, std::size(kList) - 1 }; }

vk::known::Title vk::known::ThisTitle()
{
#if defined(BO2_TITLE)
    return Title::None;
#elif defined(BO1_TITLE) && defined(BO1_TITLE_MP)
    return Title::BlackOpsMultiplayer;
#elif defined(BO1_TITLE)
    return Title::BlackOps;
#elif defined(COD4_TITLE) && defined(COD4_TITLE_MP)
    return Title::CallOfDuty4Multiplayer;
#elif defined(COD4_TITLE)
    return Title::CallOfDuty4;
#elif defined(BO3_TITLE) && defined(BO3_TITLE_ZM)
    return Title::BlackOps3Zombies;
#elif defined(AW_TITLE) && !defined(AW_TITLE_MP) && !defined(GHOSTS_TITLE)
    return Title::AdvancedWarfare;
#elif defined(GHOSTS_TITLE) && !defined(GHOSTS_TITLE_MP)
    return Title::GhostsCampaign;
#elif defined(MW3_TITLE) && defined(MW3_TITLE_MP) && !defined(AW_TITLE) && !defined(BO3_TITLE) && \
    !defined(GHOSTS_TITLE) && !defined(WAW_TITLE)
    return Title::ModernWarfare3Multiplayer;
#elif defined(MW3_TITLE) && !defined(AW_TITLE) && !defined(BO3_TITLE) && !defined(GHOSTS_TITLE) && !defined(WAW_TITLE)
    return Title::ModernWarfare3;
#else
    return Title::None;
#endif
}
