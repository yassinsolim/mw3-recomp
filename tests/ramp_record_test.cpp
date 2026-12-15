// A pixel program that looks a value up in a 1D texture, where the device
// asks for such programs out of the waterfall
// (shader::PixelRecord::SubgroupButRamps; Turnip, vk::pipeline): it is the
// module the form with a record a pixel gives, with no broadcast and with
// the textures indexed NonUniform; a program without such a fetch is the
// module the waterfall gives; and a vertex program, which has no waterfall,
// is the same module whichever is asked. In every form a device is given.
//
// The pixel shaders are written here, not a title's: one fetch of slot 0
// into r0, 2D or 1D, and r0 to the colour.
#include "shader_translator.h"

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

    // alloc colours; exec_end 1, 2 (a fetch, then an ALU);
    // tfetch r0.xyzw, r0, tf0 2d; max export0.xyzw, r0, r0.
    const uint32_t kPlain[9] = {
        0x00000000, 0x2001C400, 0x20000001,
        0x38080001, 0x1F1FF688, 0x00004000,
        0xC80F8000, 0x00000000, 0xE2000000,
    };
    // The same with the fetch 1D: tfetch r0.xyzw, r0, tf0 1d.
    const uint32_t kRamp[9] = {
        0x00000000, 0x2001C400, 0x20000001,
        0x38080001, 0x1F1FF688, 0x00000000,
        0xC80F8000, 0x00000000, 0xE2000000,
    };

    // How many instructions of one opcode a module has, and how many of its
    // decorations are one decoration.
    uint32_t Count(const std::vector<uint32_t>& spirv, uint32_t opcode, uint32_t decoration = 0)
    {
        uint32_t found = 0;
        for (size_t at = 5; at < spirv.size() && (spirv[at] >> 16); at += spirv[at] >> 16)
            if ((spirv[at] & 0xFFFF) == opcode && (!decoration || ((spirv[at] >> 16) >= 3 && spirv[at + 2] == decoration)))
                found++;
        return found;
    }
    constexpr uint32_t kOpDecorate = 71, kOpGroupNonUniformBroadcastFirst = 338, kNonUniform = 5300;
}

int main()
{
    struct Form { const char* name; shader::PixelConstants constants; shader::PixelArena arena; };
    const Form forms[] = {
        { "constants in the arena", shader::PixelConstants::Arena, shader::PixelArena::Storage },
        { "constants uniform", shader::PixelConstants::Uniform, shader::PixelArena::Storage },
        { "the arena as texels (Turnip's)", shader::PixelConstants::Uniform, shader::PixelArena::Texels },
    };
    for (const Form& form : forms)
    {
        const auto translate = [&](shader::Type type, const uint32_t* program, shader::PixelRecord record) {
            return shader::Translate(type, program, 9, false, record, form.constants, shader::VertexOrder::Guest,
                                     shader::VertexArena::Storage, form.arena);
        };
        const std::string name = form.name;
        const auto pixel = [&](const uint32_t* program, shader::PixelRecord record) {
            return translate(shader::Type::Pixel, program, record);
        };

        // The ramp: out of the waterfall where that is asked, in it otherwise.
        const shader::Translation rampApart = pixel(kRamp, shader::PixelRecord::SubgroupButRamps);
        const shader::Translation rampPixel = pixel(kRamp, shader::PixelRecord::Pixel);
        const shader::Translation rampSubgroup = pixel(kRamp, shader::PixelRecord::Subgroup);
        Check(rampApart.ok && rampPixel.ok && rampSubgroup.ok, name + ": the program with a 1D fetch translates in each form");
        if (rampApart.ok && rampPixel.ok && rampSubgroup.ok)
        {
            Check(rampApart.ramp && rampPixel.ramp && rampSubgroup.ramp, name + ": it is known as one in each form");
            Check(rampApart.spirv == rampPixel.spirv, name + ": asked out of the waterfall, it is the module with a record a pixel");
            Check(Count(rampApart.spirv, kOpGroupNonUniformBroadcastFirst) == 0, name + ": which takes no record for its subgroup");
            Check(Count(rampApart.spirv, kOpDecorate, kNonUniform) != 0, name + ": and indexes its texture NonUniform");
            Check(Count(rampSubgroup.spirv, kOpGroupNonUniformBroadcastFirst) == 1 &&
                      Count(rampSubgroup.spirv, kOpDecorate, kNonUniform) == 0,
                  name + ": with the waterfall asked for every program it is in it");
            Check(rampApart.textureMask == rampSubgroup.textureMask && rampApart.colourMask == rampSubgroup.colourMask &&
                      rampApart.interpolatorMask == rampSubgroup.interpolatorMask,
                  name + ": the two read and write the same");
        }

        // Any other program: the waterfall, the module it was.
        const shader::Translation plainApart = pixel(kPlain, shader::PixelRecord::SubgroupButRamps);
        const shader::Translation plainSubgroup = pixel(kPlain, shader::PixelRecord::Subgroup);
        Check(plainApart.ok && plainSubgroup.ok, name + ": the program with a 2D fetch translates in both");
        if (plainApart.ok && plainSubgroup.ok)
        {
            Check(!plainApart.ramp && !plainSubgroup.ramp, name + ": it is not known as one with a 1D fetch");
            Check(plainApart.spirv == plainSubgroup.spirv, name + ": it is the waterfall's module whichever is asked");
            Check(Count(plainApart.spirv, kOpGroupNonUniformBroadcastFirst) == 1, name + ": which takes one record for its subgroup");
        }

        // A vertex program has no waterfall to be kept out of.
        const shader::Translation vertexApart = translate(shader::Type::Vertex, kRamp, shader::PixelRecord::SubgroupButRamps);
        const shader::Translation vertexSubgroup = translate(shader::Type::Vertex, kRamp, shader::PixelRecord::Subgroup);
        Check(vertexApart.ok == vertexSubgroup.ok && vertexApart.spirv == vertexSubgroup.spirv && !vertexApart.ramp,
              name + ": a vertex program is the same module whichever is asked");
    }

    if (g_failures) std::printf("%d failures\n", g_failures);
    else std::printf("ramp record: all checks passed\n");
    return g_failures ? 1 : 0;
}
