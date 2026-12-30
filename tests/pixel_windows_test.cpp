// Set 2 bound once a command buffer (runtime/gpu/vulkan/pixel_windows.h).
//
// Turnip's vkCmdBindDescriptorSets on an Adreno 6xx is not safe between the
// draws of a pass: draws in flight then read another draw's descriptors. What
// stood in the way of not binding was the dynamic offset of the pixel
// constants. Checked here, with no device:
//
//   * an Adreno 650 under Turnip is given the windows unasked, no other
//     driver or chip is, and MW2_PIXEL_WINDOWS decides either way;
//   * every block a draw may name is whole inside the window it is placed
//     in, and the windows cover the share of the arena;
//   * a pixel program built for them has no binding a dynamic offset could
//     belong to: one array at kPixelConstants, the record's block in it too,
//     and a push constant block that says where.
//
// tests/param_gen_draw_test.cpp draws with them (pixel-windows-draw).
#include "pixel_windows.h"
#include "shader_translator.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace bindings = vk::bindings;
namespace windows = vk::pixel_windows;

namespace
{
    int g_failures = 0;

    void Check(bool ok, const std::string& what)
    {
        if (ok) return;
        g_failures++;
        std::printf("FAILED: %s\n", what.c_str());
    }

    // alloc colours; exec_end 1, 1 (an ALU); max export0.xyzw, c5, c5.
    const uint32_t kProgram[6] = {
        0x00000000, 0x1001C400, 0x20000000,
        0xC80F8000, 0x00000000, 0x22050500,
    };

    // MW2_PIXEL_WINDOWS for this process; "" is unset.
    void Ask(const char* value)
    {
#ifdef _WIN32
        _putenv_s("MW2_PIXEL_WINDOWS", value);
#else
        if (*value) setenv("MW2_PIXEL_WINDOWS", value, 1);
        else unsetenv("MW2_PIXEL_WINDOWS");
#endif
    }

    constexpr uint32_t kOpCapability = 17, kOpTypeArray = 28, kOpTypePointer = 32, kOpConstant = 43, kOpVariable = 59,
                       kOpDecorate = 71;
    constexpr uint32_t kDecorationBinding = 33;
    constexpr uint32_t kStorageUniform = 2, kStoragePushConstant = 9;
    constexpr uint32_t kUniformBufferArrayDynamicIndexing = 28;

    struct Module
    {
        std::map<uint32_t, uint32_t> constants, pointees, arrays;   // an id's value, type or length's id
        std::map<uint32_t, uint32_t> binding;
        std::map<uint32_t, uint32_t> uniforms;                      // a Uniform variable's id and its type's
        std::set<uint32_t> capabilities;
        uint32_t pushes = 0;

        explicit Module(const std::vector<uint32_t>& spirv)
        {
            for (size_t at = 5; at < spirv.size() && (spirv[at] >> 16); at += spirv[at] >> 16)
            {
                const uint32_t* word = &spirv[at];
                switch (word[0] & 0xFFFF)
                {
                case kOpCapability: capabilities.insert(word[1]); break;
                case kOpTypeArray: arrays[word[1]] = word[3]; break;
                case kOpTypePointer: pointees[word[1]] = word[3]; break;
                case kOpConstant: constants[word[2]] = word[3]; break;
                case kOpDecorate:
                    if (word[2] == kDecorationBinding) binding[word[1]] = word[3];
                    break;
                case kOpVariable:
                    if (word[3] == kStorageUniform) uniforms[word[2]] = word[1];
                    if (word[3] == kStoragePushConstant) pushes++;
                    break;
                }
            }
        }

        // How many uniform blocks are at a binding: 0 where none is.
        uint32_t BlocksAt(uint32_t number) const
        {
            uint32_t most = 0;
            for (const auto& [variable, pointer] : uniforms)
            {
                const auto at = binding.find(variable);
                if (at == binding.end() || at->second != number) continue;
                const auto array = arrays.find(pointees.at(pointer));
                const uint32_t blocks = array == arrays.end() ? 1 : constants.at(array->second);
                if (blocks > most) most = blocks;
            }
            return most;
        }
    };

    Module Built(shader::PixelConstants constants, bool recordBlock)
    {
        const shader::Translation made = shader::Translate(
            shader::Type::Pixel, kProgram, std::size(kProgram), false, shader::PixelRecord::Pixel, constants,
            shader::VertexOrder::Guest, shader::VertexArena::Storage, shader::PixelArena::Texels, 0, false, false,
            false, bindings::kImageCount, false, shader::kNoParamGen, recordBlock);
        Check(made.ok, "the program translates");
        return Module(made.spirv);
    }
}

int main()
{
    // Which devices. The Flip 2's as its log has it: "Turnip Adreno (TM) 650
    // (vendor 0x5143 device 0x06050002)".
    constexpr uint32_t kAdreno650 = 0x06050002, kAdreno740 = 0x43050a01, kAdreno750 = 0x43051401;
    Ask("");
    Check(windows::Asked() == -1, "MW2_PIXEL_WINDOWS unset asks for nothing");
    Check(windows::On(true, windows::Asked(), true, kAdreno650), "an Adreno 650 under Turnip has the windows unasked");
    Check(!windows::On(true, windows::Asked(), false, kAdreno650), "and not under another driver");
    Check(!windows::On(true, windows::Asked(), true, kAdreno740) && !windows::On(true, windows::Asked(), true, kAdreno750),
          "nor a 7xx under Turnip");
    Check(!windows::On(false, windows::Asked(), true, kAdreno650), "nor a device that cannot take them");
    Ask("0");
    Check(!windows::On(true, windows::Asked(), true, kAdreno650), "MW2_PIXEL_WINDOWS=0 takes them away");
    Ask("1");
    Check(windows::On(true, windows::Asked(), false, kAdreno740), "MW2_PIXEL_WINDOWS=1 gives them to any device able");
    Check(!windows::On(false, windows::Asked(), false, kAdreno740), "and to none that is not");

    // Where a block is: from its first byte to its last in one window, and
    // the byte it was asked for.
    for (uint32_t share : { 1u << 20, 24u << 20, 96u << 20, windows::kMostShare })
    {
        const uint32_t count = windows::CountFor(share);
        Check(count <= windows::kMost, "the binding is as long as the share needs");
        uint32_t wrong = 0;
        for (uint32_t offset = 0; offset < share; offset += 256)
        {
            const windows::Place place = windows::For(offset);
            wrong += place.window >= count || place.row * 16 + windows::kLongest > windows::kBytes ||
                     uint64_t(place.window) * windows::kStride + place.row * 16 != offset;
        }
        Check(!wrong, std::to_string(wrong) + " places of a share of " + std::to_string(share >> 20) + " MB are wrong");
    }

    // What a program declares. Bound once: an array, and the place pushed.
    for (const bool recordBlock : { false, true })
    {
        const std::string with = recordBlock ? " (the record's block too)" : "";
        const Module built = Built(shader::PixelConstants::Windows, recordBlock);
        Check(built.BlocksAt(bindings::kPixelConstants) == windows::kMost, "the constants are in the windows" + with);
        Check(built.BlocksAt(bindings::kPixelRecord) == 0, "nothing is left at the record's own binding" + with);
        Check(built.pushes == 1, "the draw's place is in push constants" + with);
        Check(built.capabilities.count(kUniformBufferArrayDynamicIndexing), "the array may be indexed so" + with);

        // And the form of every other device: a block a binding, no push.
        const Module bound = Built(shader::PixelConstants::Uniform, recordBlock);
        Check(bound.BlocksAt(bindings::kPixelConstants) == 1 && bound.BlocksAt(bindings::kPixelRecord) == recordBlock &&
                  !bound.pushes && !bound.capabilities.count(kUniformBufferArrayDynamicIndexing),
              "another device's program is as it was" + with);
    }

    if (g_failures) std::printf("%d failures\n", g_failures);
    else std::printf("pixel windows: all checks passed\n");
    return g_failures ? 1 : 0;
}
