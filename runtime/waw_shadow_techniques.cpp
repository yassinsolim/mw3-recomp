// Which programs the title draws a surface with once the sun casts shadows.
//
// A material's programs are in a technique set: a table of techniques, one
// for each way the title draws it, each with its passes, each of those with a
// pixel shader and a vertex shader for every vertex format it may be drawn
// from. With `sm_enable 0` a surface lit by the sun is drawn with the
// technique for the sun alone, with 1 with the one next to it that reads the
// shadow map. So all of them change in the frame the shadows are switched on,
// and none of the pipelines they change to has been drawn with. The zone
// loader reads a set with everything it names, and this tells the renderer
// which programs take which one's place, before a surface is drawn at all
// (vk::renderer::ShadowTwin).
//
// Read after the loader's own routine, which has bound each vertex shader to
// its vertex format by then: D3D rewrites the shader's fetches in place for
// it, and the rewritten microcode is what the command stream loads and what
// the renderer names a shader by (shader_preload.cpp has the objects' layout).
#include <ppc_recomp_shared.h>
#include "title.h"
#include "guest.h"
#include "log.h"
#include "adaptive.h"
#include "env.h"
#include "gpu/vulkan/renderer.h"

#include <chrono>
#include <unordered_map>
#include <vector>

#ifdef T_DB_LoadTechniqueSet
namespace
{
    uint32_t Word(uint32_t at)
    {
        return __builtin_bswap32(*reinterpret_cast<const uint32_t*>(guest::Base() + at));
    }
    uint32_t Half(uint32_t at)
    {
        return __builtin_bswap16(*reinterpret_cast<const uint16_t*>(guest::Base() + at));
    }

    // The technique without the sun's shadows and the one with them, by
    // their places in the set (the techniques' own names in the title's
    // zones). `sm_enable` switches the spot lights' shadows as well.
    constexpr struct { uint8_t lit, shadowed; } kPairs[] = {
        { 5, 6 },     // emissive
        { 10, 12 },   // sun
        { 11, 13 },   // sun, fading out
        { 14, 16 },   // spot light
        { 15, 17 },   // spot light, fading out
        // The same six again, for the title's second kind of surface.
        { 24, 26 }, { 25, 27 }, { 28, 30 }, { 29, 31 },
    };
    constexpr uint32_t kTechniques = 12;       // the table's place in the set
    constexpr uint32_t kPasses = 8, kPassBytes = 88;
    constexpr uint32_t kVertexShaders = 4, kVertexFormats = 16, kPixelShader = 72;

    struct Program
    {
        std::vector<uint32_t> code;
        uint64_t name = 0;
        vk::renderer::Microcode Handed() const { return { name, code.data(), code.size() }; }
    };
    // The programs of one shader record: a vertex shader made for predicated
    // tiling has two, which the command stream may load either of.
    using Programs = std::vector<Program>;

    void Take(Programs& into, uint32_t table, uint32_t base)
    {
        const uint32_t offset = Word(table), bytes = Word(table + 4);
        if (!base || !bytes || (bytes & 3) || bytes > (256u << 10) || offset > (256u << 10)) return;
        Program& program = into.emplace_back();
        program.code.resize(bytes / 4);
        for (uint32_t i = 0; i < bytes / 4; i++) program.code[i] = Word(base + offset + i * 4);
        program.name = vk::renderer::ShaderHash(program.code.data(), program.code.size());
    }

    Programs Read(bool pixel, uint32_t record)
    {
        Programs programs;
        const uint32_t object = Word(record + 4);
        if (!object) return programs;
        const uint32_t header = object + (pixel ? 40 : 872), magic = Word(header);
        if (pixel)
        {
            if ((magic & 0xFFFFFF00) == 0x102A1100) Take(programs, header + Word(header + 24), Word(record + 8));
            return programs;
        }
        // Bound, D3D has flags of its own in the magic's low byte.
        if ((magic & 0xFFFFFF00) != 0x102A1100) return programs;
        for (uint32_t variant = 0; variant < (magic & 0x20 ? 2u : 1u); variant++)
            Take(programs, header + Word(header + 24 + variant * 8), Word(object + 32));
        return programs;
    }

    struct Totals
    {
        uint32_t sets = 0, pairs = 0;
        std::chrono::nanoseconds took{};
    } g_totals;   // the loader's thread's alone

    void ReadSet(uint32_t set)
    {
        // A set's techniques share most of their vertex shaders.
        std::unordered_map<uint32_t, Programs> read;
        const auto programs = [&](bool pixel, uint32_t record) -> const Programs& {
            const auto [at, fresh] = read.try_emplace(record);
            if (fresh) at->second = Read(pixel, record);
            return at->second;
        };
        for (const auto& pair : kPairs)
        {
            const uint32_t lit = Word(set + kTechniques + pair.lit * 4);
            const uint32_t shadowed = Word(set + kTechniques + pair.shadowed * 4);
            if (!lit || !shadowed || lit == shadowed) continue;
            const uint32_t passes = Half(lit + 6);
            if (passes != Half(shadowed + 6)) continue;
            for (uint32_t pass = 0; pass < passes; pass++)
            {
                const uint32_t from = lit + kPasses + pass * kPassBytes, to = shadowed + kPasses + pass * kPassBytes;
                const uint32_t litPixel = Word(from + kPixelShader), shadowedPixel = Word(to + kPixelShader);
                if (!litPixel || !shadowedPixel) continue;
                const Programs& pixelFrom = programs(true, litPixel);
                const Programs& pixelTo = programs(true, shadowedPixel);
                if (pixelFrom.empty() || pixelTo.empty()) continue;
                for (uint32_t format = 0; format < kVertexFormats; format++)
                {
                    const uint32_t litVertex = Word(from + kVertexShaders + format * 4);
                    const uint32_t shadowedVertex = Word(to + kVertexShaders + format * 4);
                    if (!litVertex || !shadowedVertex) continue;
                    const Programs& vertexFrom = programs(false, litVertex);
                    const Programs& vertexTo = programs(false, shadowedVertex);
                    if (vertexFrom.size() != vertexTo.size()) continue;
                    for (size_t variant = 0; variant < vertexFrom.size(); variant++)
                        if (vk::renderer::ShadowTwin(vertexFrom[variant].Handed(), pixelFrom[0].Handed(),
                                                     vertexTo[variant].Handed(), pixelTo[0].Handed()))
                            g_totals.pairs++;
                }
            }
        }
    }
}

GUEST_HOOK(T_DB_LoadTechniqueSet)
{
    GUEST_ORIG(T_DB_LoadTechniqueSet)(ctx, base);
    static const bool wanted = adaptive::On() && env::Number("MW2_SHADOWS_AHEAD", 1);
    const uint32_t set = Word(T_DB_TechniqueSetRecord);
    if (!wanted || !set) return;
    const auto start = std::chrono::steady_clock::now();
    ReadSet(set);
    g_totals.took += std::chrono::steady_clock::now() - start;
    if (!(++g_totals.sets % 256))
        LOGI("shadows: %u technique sets read, %u program pairs the sun's shadows change, %lld ms in all",
             g_totals.sets, g_totals.pairs,
             (long long)std::chrono::duration_cast<std::chrono::milliseconds>(g_totals.took).count());
}
#endif
