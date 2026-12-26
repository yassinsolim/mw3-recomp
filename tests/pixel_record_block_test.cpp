// A pixel program that takes its record's texels from a uniform block
// (shader::Translate's `recordBlock`, vk::pipeline::PixelRecordBlock): in the
// form that reads its own record a pixel as texels the module fetches no
// texel of the arena and declares the block at bindings::kPixelRecord; in
// every other form, and without the option, the module is what it was
// before there was one.
//
// The pixel shader is written here, not a title's: one 2D fetch of slot 0
// into r0, and r0 to the colour. It reads the record for the alpha test and
// for the texture. A second one fetches a volume from slot 0 and a 2D image
// from slot 1: a volume's slot has two texels of the record.
//
// And the two rules of runtime/gpu/vulkan/record_block.h: which devices have
// the block (On: a Mali unasked, MW2_PIXEL_RECORD_BLOCK either way) and what
// a draw does with set 2 for it (For: bound again only where the draw's
// pixel program would read another value than the block holds).
#include "record_block.h"
#include "shader_translator.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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

    // alloc colours; exec_end 1, 3 (two fetches, then an ALU);
    // tfetch r0.xyzw, r0, tf0 3d; tfetch r0.xyzw, r0, tf1 2d;
    // max export0.xyzw, r0, r0.
    const uint32_t kVolumeProgram[12] = {
        0x00000000, 0x3001C400, 0x20000005,
        0x38080001, 0x1F1FF688, 0x00008000,
        0x38180001, 0x1F1FF688, 0x00004000,
        0xC80F8000, 0x00000000, 0xE2000000,
    };

    // MW2_PIXEL_RECORD_BLOCK for this process; "" is unset.
    void Ask(const char* value)
    {
#ifdef _WIN32
        _putenv_s("MW2_PIXEL_RECORD_BLOCK", value);
#else
        if (*value) setenv("MW2_PIXEL_RECORD_BLOCK", value, 1);
        else unsetenv("MW2_PIXEL_RECORD_BLOCK");
#endif
    }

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
        // Not asked is the default: callers that do not name the option get
        // this module. (That it is the module of the translator before the
        // option existed is not something this test can see; the two were
        // compared over a title's programs when the option was added.)
        const shader::Translation unasked =
            shader::Translate(shader::Type::Pixel, kProgram, std::size(kProgram), false, form.record, form.constants,
                              shader::VertexOrder::Guest, shader::VertexArena::Storage, form.arena);
        Check(plain.spirv == unasked.spirv, name + ": the option is off where a caller does not name it");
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
        const uint32_t alpha = vk::bindings::kRecordPixel / 4;
        const uint32_t slot = vk::bindings::kRecordPixelTexels / 4;
        Check(block.recordTexels.Reads(alpha) && block.recordTexels.Reads(slot),
              name + ": the program is known to read the alpha test's texel and its slot's");
        Check(!block.recordTexels.Reads(0), name + ": and not the texel of the offsets");
        for (uint32_t texel = slot + block.textureTexels; texel < vk::bindings::kRecordBlockRows; texel++)
            Check(!block.recordTexels.Reads(texel), name + ": nor texel " + std::to_string(texel) + ", after its slots'");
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
        Check(!RecordTexelsDiffer({}, bound, 0, own), name + ": a program that reads no texel never binds");
        // The generated parameter's texel begins with where the pixel
        // constants are, which is left out of it.
        vk::bindings::RecordTexels generated;
        generated.Note(vk::bindings::kRecordParamGen / 4);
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
            const bool read = block.recordTexels.Reads(i / 4);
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

    // A volume's slot: the image and sampler in one texel of the record and
    // the depth in the next, and the program reads both, so another value in
    // either binds the block.
    {
        const auto translate = [](bool block) {
            return shader::Translate(shader::Type::Pixel, kVolumeProgram, std::size(kVolumeProgram), false,
                                     shader::PixelRecord::Pixel, shader::PixelConstants::Uniform,
                                     shader::VertexOrder::Guest, shader::VertexArena::Storage,
                                     shader::PixelArena::Texels, 0, false, false, false, vk::bindings::kImageCount,
                                     false, shader::kNoParamGen, block);
        };
        const shader::Translation plain = translate(false), block = translate(true);
        const uint32_t first = vk::bindings::kRecordPixelTexels / 4;
        Check(plain.ok && block.ok, "the program with a volume translates in both forms");
        Check(block.textureTexels == 3, "a volume's slot has two texels of the record and the 2D slot after it one");
        Check(Read(plain.spirv).fetches != 0 && Read(block.spirv).fetches == 0 && Read(block.spirv).Block(),
              "the program with a volume fetches no texel of the arena with the block");
        Check(block.recordTexels.Reads(first), "a volume's first texel is known to be read");
        Check(block.recordTexels.Reads(first + 1), "a volume's second texel, its depth, is known to be read");
        Check(block.recordTexels.Reads(first + 2), "and the texel of the slot after the volume's");
        Check(!block.recordTexels.Reads(first + 3), "and none after the program's slots");
        Check(block.recordTexels == plain.recordTexels, "the volume's texels are the same fetched or from the block");

        uint32_t bound[vk::bindings::kRecordTexelVertexTextures]{}, own[vk::bindings::kRecordTexelVertexTextures]{};
        const uint32_t words = vk::bindings::kRecordPixelTexels + 4 * block.textureTexels;
        for (uint32_t i = 0; i < words; i++) bound[i] = own[i] = 0x2000 + i;
        Check(!vk::bindings::RecordTexelsDiffer(block.recordTexels, bound, words, own),
              "a volume's record like the bound one joins");
        for (uint32_t i = vk::bindings::kRecordPixelTexels; i < words; i++)
        {
            own[i] ^= 1;
            Check(vk::bindings::RecordTexelsDiffer(block.recordTexels, bound, words, own),
                  "word " + std::to_string(i) + " of the volume program's slots binds");
            own[i] = bound[i];
        }
        Check(vk::bindings::RecordTexelsDiffer(block.recordTexels, bound, words - 8, own),
              "a bound record that ends before the volume's second texel binds");
    }

    // Every row of the block has its bit: the last slots' rows are past the
    // sixty-fourth.
    {
        using namespace vk::bindings;
        Check(kRecordBlockRows == 69 && kRecordBlockRows * 4 == kRecordTexelVertexTextures,
              "the block has 69 rows, every texel up to the vertex textures'");
        uint32_t bound[kRecordTexelVertexTextures]{}, own[kRecordTexelVertexTextures]{};
        for (uint32_t row = 0; row < kRecordBlockRows; row++)
        {
            RecordTexels reads;
            Check(!reads.Any() && !reads.Reads(row), "row " + std::to_string(row) + " is not read before it is noted");
            reads.Note(row);
            Check(reads.Any() && reads.Reads(row), "row " + std::to_string(row) + " is noted");
            for (uint32_t other = 0; other < kRecordBlockRows; other++)
                if (other != row) Check(!reads.Reads(other), "row " + std::to_string(row) + " noted is no other row");
            const uint32_t word = row * 4 + 3;
            own[word] ^= 1;
            Check(RecordTexelsDiffer(reads, bound, kRecordTexelVertexTextures, own),
                  "another value in row " + std::to_string(row) + " binds a program that reads it");
            own[word] ^= 1;
            Check(!RecordTexelsDiffer(reads, bound, kRecordTexelVertexTextures, own),
                  "row " + std::to_string(row) + " the same joins");
            Check(RecordTexelsDiffer(reads, bound, row * 4, own),
                  "a bound record that ends before row " + std::to_string(row) + " binds");
        }
        RecordTexels past;
        past.Note(kRecordBlockRows);
        past.Note(127);
        past.Note(4096);
        Check(!past.Any() && !past.Reads(kRecordBlockRows), "nothing is noted past the block's last row");
    }

    // What a draw does with set 2 (record_block::For, as DrawInSlot asks).
    {
        using namespace vk::bindings;
        using vk::record_block::Bound;
        using vk::record_block::Decision;
        using vk::record_block::For;
        RecordTexels reads;
        reads.Note(kRecordPixel / 4);
        reads.Note(kRecordPixelTexels / 4);
        const RecordTexels nothing;
        // Three records: `a`; `b`, another model with the same material
        // (other offsets, the pixel's texels the same); `c`, another texture.
        const uint32_t words = kRecordPixelTexels + 4;
        uint32_t a[kRecordMostWords]{}, b[kRecordMostWords]{}, c[kRecordMostWords]{};
        for (uint32_t i = 0; i < words; i++) a[i] = b[i] = c[i] = 0x3000 + i;
        for (uint32_t i = 0; i < kRecordParamGen; i++) b[i] ^= 0xFF00;
        c[kRecordPixelTexels] ^= 1;
        const auto holds = [&](const Bound& bound, uint32_t at, const uint32_t* record) {
            return bound.at == at && bound.words == words && !std::memcmp(bound.block, record, words * 4);
        };

        Bound bound;
        Decision draw = For(true, false, reads, bound, 100, a, words);
        Check(draw.bind && draw.forRecordAlone && !draw.shared, "the first draw binds the block, for the record alone");
        Check(holds(bound, 100, a), "and the block is at its record, with a copy of it");
        draw = For(true, false, reads, bound, 100, a, words);
        Check(!draw.bind && !draw.forRecordAlone && !draw.shared, "a draw with the block's record binds nothing");
        draw = For(true, false, reads, bound, 200, b, words);
        Check(!draw.bind && !draw.forRecordAlone && draw.shared,
              "another record its pixel program reads the same from binds nothing and is counted as sharing");
        Check(holds(bound, 100, a), "and the block stays at the record it was bound at");
        draw = For(true, false, reads, bound, 100, a, words);
        Check(!draw.bind && !draw.shared, "so a draw with that record again shares nothing: it is the block's");
        draw = For(true, false, reads, bound, 300, c, words);
        Check(draw.bind && draw.forRecordAlone && !draw.shared,
              "a record with another texture binds the block, for the record alone");
        Check(holds(bound, 300, c), "and the block is at that record, with a copy of it");
        draw = For(true, false, reads, bound, 200, b, words);
        Check(draw.bind && draw.forRecordAlone && holds(bound, 200, b),
              "a record is compared with the block's, not with the draw before's");
        draw = For(true, false, nothing, bound, 300, c, words);
        Check(!draw.bind && !draw.shared && holds(bound, 200, b),
              "a program that reads no texel of its record binds nothing and shares nothing");
        // The pixel constants bind the set whatever the record, and the
        // block moves with it: the set is bound with both offsets.
        draw = For(true, true, reads, bound, 400, a, words);
        Check(draw.bind && !draw.forRecordAlone && !draw.shared && holds(bound, 400, a),
              "other pixel constants bind the set, not for the record alone, and the block moves to the draw's record");
        draw = For(true, true, reads, bound, 500, c, words);
        Check(draw.bind && !draw.forRecordAlone && holds(bound, 500, c),
              "other pixel constants and another texture: the bind is the constants', not the record's alone");
        draw = For(true, true, nothing, bound, 500, c, words);
        Check(draw.bind && !draw.forRecordAlone && holds(bound, 500, c),
              "other pixel constants at the block's record bind the set");
        // A record shorter than what the program reads, and one longer than
        // the block.
        Bound brief;
        draw = For(true, false, nothing, brief, 100, a, kRecordPixelTexels);
        Check(!draw.bind && brief.at == UINT32_MAX && brief.words == 0, "a program that reads nothing binds no first block");
        draw = For(true, true, nothing, brief, 100, a, kRecordPixelTexels);
        Check(draw.bind && brief.at == 100 && brief.words == kRecordPixelTexels, "a record without slots is copied as it is");
        draw = For(true, false, reads, brief, 200, a, words);
        Check(draw.bind && draw.forRecordAlone && brief.at == 200 && brief.words == words,
              "a program that reads a slot the block's record ends before binds, the words the same or not");
        draw = For(true, false, reads, brief, 600, a, kRecordMostWords);
        Check(!draw.bind && draw.shared, "a longer record that reads the same joins");
        draw = For(true, true, reads, brief, 600, a, kRecordMostWords);
        Check(draw.bind && brief.at == 600 && brief.words == kRecordTexelVertexTextures,
              "no more of a record is copied than the block has rows for");
        // Without the block the set is the pixel constants' alone.
        Bound off;
        draw = For(false, false, reads, off, 100, a, words);
        Check(!draw.bind && !draw.forRecordAlone && !draw.shared, "without the block a record binds nothing");
        draw = For(false, false, reads, off, 300, c, words);
        Check(!draw.bind && !draw.shared, "without the block another texture binds nothing either");
        draw = For(false, true, reads, off, 300, c, words);
        Check(draw.bind && !draw.forRecordAlone && !draw.shared, "without the block other pixel constants bind the set");
        Check(off.at == UINT32_MAX && off.words == 0, "and nothing is kept of a record without the block");
    }

    // Which devices have the block (record_block::On, as CreateDevice asks).
    {
        using vk::record_block::Asked;
        using vk::record_block::On;
        constexpr uint32_t kArm = 0x13B5, kQualcomm = 0x5143, kNvidia = 0x10DE, kImagination = 0x1010;
        Check(vk::record_block::kArm == kArm, "a Mali is vendor 0x13B5");
        Ask("");
        Check(Asked() == -1, "unset, the switch says nothing");
        Check(On(true, Asked(), kArm, false), "unset: a Mali with the form has the block");
        Check(!On(false, Asked(), kArm, false), "unset: a Mali without the form has no block");
        Check(On(true, Asked(), kQualcomm, true), "unset: an Adreno under Turnip with the form has the block");
        Check(!On(false, Asked(), kQualcomm, true), "unset: a Turnip that reads a record a subgroup has no block");
        for (uint32_t vendor : { kQualcomm, kNvidia, kImagination, 0u })
            Check(!On(true, Asked(), vendor, false) && !On(false, Asked(), vendor, false),
                  "unset: vendor " + std::to_string(vendor) + "'s own driver has no block");
        Ask("0");
        Check(Asked() == 0, "0 is read as off");
        Check(!On(true, Asked(), kArm, false), "0: a Mali fetches a pixel again");
        Check(!On(true, Asked(), kQualcomm, true), "0: a Turnip fetches a pixel again");
        Check(!On(true, Asked(), kQualcomm, false), "0: another chip has no block");
        Ask("1");
        Check(Asked() == 1, "1 is read as on");
        Check(On(true, Asked(), kArm, false), "1: a Mali has the block");
        for (uint32_t vendor : { kQualcomm, kNvidia, kImagination, 0u })
            Check(On(true, Asked(), vendor, false), "1: vendor " + std::to_string(vendor) + " with the form has the block");
        for (uint32_t vendor : { kArm, kQualcomm })
            Check(!On(false, Asked(), vendor, true), "1: no block without the form, vendor " + std::to_string(vendor));
        Ask("");
        Check(Asked() == -1 && On(true, Asked(), kArm, false) && !On(true, Asked(), kQualcomm, false),
              "unset again, as at first");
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
