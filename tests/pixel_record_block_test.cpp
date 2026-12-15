// A pixel program that takes its record's texels from a uniform block
// (shader::Translate's `recordBlock`, vk::pipeline::PixelRecordBlock): in the
// form that reads its own record a pixel as texels the module fetches no
// texel of the arena and declares the block at bindings::kPixelRecord; in
// every other form, and without the option, the module is what it was
// before there was one.
//
// The pixel shader is written here, not a title's: one 2D fetch of slot 0
// into r0, and r0 to the colour. It reads the record for the alpha test and
// for the texture.
#include "shader_translator.h"

#include <cstdint>
#include <cstdio>
#include <set>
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

    // alloc colours; exec_end 1, 2 (a fetch, then an ALU);
    // tfetch r0.xyzw, r0, tf0 2d; max export0.xyzw, r0, r0.
    const uint32_t kProgram[9] = {
        0x00000000, 0x2001C400, 0x20000001,
        0x38080001, 0x1F1FF688, 0x00004000,
        0xC80F8000, 0x00000000, 0xE2000000,
    };

    constexpr uint32_t kOpDecorate = 71, kBinding = 33, kDescriptorSet = 34;
    constexpr uint32_t kOpImageFetch = 95;

    struct Seen
    {
        uint32_t fetches = 0;
        // What is decorated as the block's binding, and what as set 2's.
        std::set<uint32_t> atBinding, inSet;
        bool Block() const
        {
            for (uint32_t id : atBinding)
                if (inSet.count(id)) return true;
            return false;
        }
    };

    Seen Read(const std::vector<uint32_t>& spirv)
    {
        Seen seen;
        for (size_t at = 5; at < spirv.size() && (spirv[at] >> 16); at += spirv[at] >> 16)
        {
            const uint32_t op = spirv[at] & 0xFFFF;
            if (op == kOpImageFetch) seen.fetches++;
            if (op != kOpDecorate) continue;
            if (spirv[at + 2] == kBinding && spirv[at + 3] == vk::bindings::kPixelRecord) seen.atBinding.insert(spirv[at + 1]);
            if (spirv[at + 2] == kDescriptorSet && spirv[at + 3] == vk::bindings::kArenaSet) seen.inSet.insert(spirv[at + 1]);
        }
        return seen;
    }
}

int main()
{
    struct Form
    {
        const char* name; shader::PixelRecord record; shader::PixelConstants constants; shader::PixelArena arena;
        bool block;     // whether the option changes this form
    };
    const Form forms[] = {
        { "a record a pixel as texels, constants uniform (a Mali's)", shader::PixelRecord::Pixel,
          shader::PixelConstants::Uniform, shader::PixelArena::Texels, true },
        { "a record a pixel from the arena", shader::PixelRecord::Pixel, shader::PixelConstants::Uniform,
          shader::PixelArena::Storage, false },
        { "a record a subgroup as texels", shader::PixelRecord::Subgroup, shader::PixelConstants::Uniform,
          shader::PixelArena::Texels, false },
        { "a record a subgroup, constants in the arena", shader::PixelRecord::Subgroup, shader::PixelConstants::Arena,
          shader::PixelArena::Storage, false },
    };
    for (const Form& form : forms)
    {
        const auto translate = [&](bool block) {
            return shader::Translate(shader::Type::Pixel, kProgram, std::size(kProgram), false, form.record,
                                     form.constants, shader::VertexOrder::Guest, shader::VertexArena::Storage,
                                     form.arena, 0, false, false, false, vk::bindings::kImageCount, false,
                                     shader::kNoParamGen, block);
        };
        const std::string name = form.name;
        const shader::Translation plain = translate(false), block = translate(true);
        Check(plain.ok && block.ok, name + ": the program translates both ways");
        if (!plain.ok || !block.ok) continue;
        const shader::Translation before =
            shader::Translate(shader::Type::Pixel, kProgram, std::size(kProgram), false, form.record, form.constants,
                              shader::VertexOrder::Guest, shader::VertexArena::Storage, form.arena);
        Check(plain.spirv == before.spirv, name + ": without the option it is the module it was");
        Check(!Read(plain.spirv).Block(), name + ": without the option there is no block");
        if (!form.block)
        {
            Check(block.spirv == plain.spirv, name + ": the option changes nothing in this form");
            continue;
        }
        Check(Read(plain.spirv).fetches != 0, name + ": without the option the record is fetched");
        const Seen seen = Read(block.spirv);
        Check(seen.fetches == 0, name + ": with the option no texel of the arena is fetched");
        Check(seen.Block(), name + ": with the option the block is declared at its binding of set 2");
        Check(block.textureMask == plain.textureMask && block.colourMask == plain.colourMask &&
                  block.interpolatorMask == plain.interpolatorMask &&
                  block.constantsRead == plain.constantsRead,
              name + ": the two read and write the same");
        // What the block is bound again by: the texels the program reads. The
        // alpha test's and its one slot's, and not the row of offsets, which
        // is another for every model drawn.
        const uint64_t alpha = uint64_t(1) << vk::bindings::kRecordPixel / 4;
        const uint64_t slot = uint64_t(1) << vk::bindings::kRecordPixelTexels / 4;
        Check((block.recordTexels & alpha) && (block.recordTexels & slot),
              name + ": the program is known to read the alpha test's texel and its slot's");
        Check(!(block.recordTexels & 1), name + ": and not the texel of the offsets");
        Check(!(block.recordTexels >> (vk::bindings::kRecordPixelTexels / 4 + block.textureTexels)),
              name + ": nor a texel after its slots'");
        Check(block.recordTexels == plain.recordTexels, name + ": the same texels fetched or from the block");

        uint32_t bound[vk::bindings::kRecordTexelVertexTextures]{}, own[vk::bindings::kRecordTexelVertexTextures]{};
        const uint32_t words = vk::bindings::kRecordPixelTexels + 4 * block.textureTexels;
        for (uint32_t i = 0; i < words; i++) bound[i] = own[i] = 0x1000 + i;
        using vk::bindings::RecordTexelsDiffer;
        Check(!RecordTexelsDiffer(block.recordTexels, bound, words, own), name + ": a record like the bound one joins");
        for (uint32_t i = 0; i < vk::bindings::kRecordPixel; i++) own[i] ^= 0xFFFF;
        Check(!RecordTexelsDiffer(block.recordTexels, bound, words, own),
              name + ": other offsets, another generated parameter and another viewport are not this program's");
        own[vk::bindings::kRecordPixel + 1] ^= 1;
        Check(RecordTexelsDiffer(block.recordTexels, bound, words, own), name + ": another alpha reference binds");
        own[vk::bindings::kRecordPixel + 1] ^= 1;
        own[vk::bindings::kRecordPixelTexels + 2] ^= 1;
        Check(RecordTexelsDiffer(block.recordTexels, bound, words, own), name + ": another texture binds");
        own[vk::bindings::kRecordPixelTexels + 2] ^= 1;
        Check(RecordTexelsDiffer(block.recordTexels, bound, vk::bindings::kRecordPixelTexels, own),
              name + ": a bound record that ends before the program's slots binds");
        Check(RecordTexelsDiffer(block.recordTexels, bound, 0, own), name + ": nothing bound yet binds");
        Check(!RecordTexelsDiffer(0, bound, 0, own), name + ": a program that reads no texel never binds");
        // The generated parameter's texel begins with where the pixel
        // constants are, which is left out of it.
        const uint64_t generated = uint64_t(1) << vk::bindings::kRecordParamGen / 4;
        for (uint32_t i = 0; i < words; i++) own[i] = bound[i];
        own[vk::bindings::kRecordParamGen - 1] ^= 1;
        Check(!RecordTexelsDiffer(generated, bound, words, own), name + ": the pixel constants' offset is not compared");
        own[vk::bindings::kRecordParamGen] ^= 1;
        Check(RecordTexelsDiffer(generated, bound, words, own), name + ": the generated parameter's words are");
        // Word by word: each word of a texel the program reads binds -- the
        // first of a texel (the alpha function, a texture's image and
        // sampler) and the last (the gamma flag, a texture's height) as
        // much as those between -- and no word of another texel does.
        for (uint32_t i = 0; i < words; i++) own[i] = bound[i];
        for (uint32_t i = 0; i < words; i++)
        {
            const bool read = block.recordTexels >> i / 4 & 1;
            const bool generates = i / 4 == vk::bindings::kRecordParamGen / 4 && i >= vk::bindings::kRecordParamGen;
            own[i] ^= 1;
            Check(RecordTexelsDiffer(block.recordTexels, bound, words, own) == read,
                  name + ": word " + std::to_string(i) + (read ? " binds" : " is not this program's"));
            Check(RecordTexelsDiffer(generated, bound, words, own) == generates,
                  name + ": word " + std::to_string(i) +
                      (generates ? " binds a program with the generated parameter" : " is not the generated parameter's"));
            own[i] = bound[i];
        }
    }

    // A vertex program is the same module either way.
    const shader::Translation vertex = shader::Translate(shader::Type::Vertex, kProgram, std::size(kProgram));
    const shader::Translation vertexBlock =
        shader::Translate(shader::Type::Vertex, kProgram, std::size(kProgram), false, shader::PixelRecord::Pixel,
                          shader::PixelConstants::Uniform, shader::VertexOrder::Guest, shader::VertexArena::Storage,
                          shader::PixelArena::Texels, 0, false, false, false, vk::bindings::kImageCount, false,
                          shader::kNoParamGen, true);
    const shader::Translation vertexPlain =
        shader::Translate(shader::Type::Vertex, kProgram, std::size(kProgram), false, shader::PixelRecord::Pixel,
                          shader::PixelConstants::Uniform, shader::VertexOrder::Guest, shader::VertexArena::Storage,
                          shader::PixelArena::Texels);
    Check(vertex.ok == vertexBlock.ok && vertexBlock.spirv == vertexPlain.spirv,
          "a vertex program is the same asked or not");

    if (g_failures) std::printf("%d failures\n", g_failures);
    else std::printf("pixel record block: all checks passed\n");
    return g_failures ? 1 : 0;
}
