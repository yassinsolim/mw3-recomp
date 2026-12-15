#pragma once
// A pipeline's key, and the stamp of its layout the lists of known pipelines
// carry.
//
// The app carries a list of the pipelines each title's levels are drawn with
// (known_pipelines.h, known_<title>.inc, written by tools/known_pipelines.py
// from the logs of runs). An entry is the key a draw looks its pipeline up by:
// two program names, the two formats, the topology, the blend control, the
// colour mask and the sample count -- this struct's fields as the warm-up
// fills them (RecordedOf in renderer_pipelines.cpp), the two registers a
// pipeline of dynamic rendering does not hold left at nought. A list written
// for another key names pipelines no draw asks for: they are never looked up,
// or are built for nothing, and nothing says so -- a stale list is late and
// wasteful, never wrong, which is why it needs a check of its own.
//
// So every list carries the stamp of the key it was written for
// (`#define KNOWN_LIST_STAMP 0x...` at its head), the renderer says which key
// it has (kKeyStamp below), and they are compared where a list is included
// (known_pipelines.cpp: a build with a stale list does not compile) and in
// tests/known_pipelines_test.cpp (every list the app carries, all nine).
//
// The stamp has two parts, neither of which has to be remembered:
//  * The key's layout, which this file computes from the struct's size and its
//    fields' offsets and sizes (KeyLayout). Add, remove, reorder or retype a
//    field and KeyLayout changes; the count of fields is checked as well, so
//    a field nobody added to the layout's list does not compile.
//  * kKeyRevision, for what the layout does not say: how a field's value is
//    derived from the title's registers (the formats' mapping, the topology,
//    the blend control's bits) or how a program is named (the hash of its
//    microcode and the form it is built in, ShaderFor). A change of those
//    makes every entry of every list a name for some other draw: raise the
//    revision in the same commit.
// kKeyStamp is both, as a number tools/known_pipelines.py can read; the test
// says the number to put there when it is not what the key hashes to, and a
// title's build does not compile until it is (known_pipelines.cpp).
//
// What follows a change of the key, whether its layout or its revision:
//  1. No title builds, and the test (ctest -R known-pipelines) fails with the
//     stamp to write as kKeyStamp.
//  2. With that written, the test fails for each of the nine lists and a
//     build that carries one does not compile: every list has the stamp of
//     the key before. Each is one of two cases, and which is a judgement about
//     its rows, not about the build:
//      * The change leaves its rows right (a field every listed pipeline has
//        at its default, say): its stamp line is changed by hand, once.
//      * Its rows name other pipelines now: the list is made again from the
//        logs of runs of the new renderer. The tool refuses a log of another
//        stamp, and a list of another one as a source to add to.
//  3. Making a list again needs a build of its title, which the list itself
//     stands in the way of. Leave it with no rows for those runs (its notes
//     and the new stamp; the title then builds as one without a list, and the
//     test's "the list is empty" is the reminder that it is not done). Never
//     give the old rows the new stamp to get that build: the warm-up builds a
//     list's rows behind the loading screen, the log has them as the same
//     `building pipeline` lines a draw's are, and the tool would write them
//     into the new list under the new stamp -- the stale list this file is
//     here to stop. (MW2_KNOWN_PIPELINES=0 in the game folder's .env keeps a
//     run from using a list it carries.)
//  4. The runs are the ones a list's notes name, on the devices of its
//     `Built on` lines: first visits on fresh installs with the app's
//     defaults (known_pipelines.h), then
//       python tools/known_pipelines.py known_<title>.inc --note "<which runs>" <a run>/game.log ...
//     and the checks: ctest -R known-pipelines, tests/known_pipelines_tool_test.py.
//
// No Vulkan in it: the host tests include it.
#include <compare>
#include <cstddef>
#include <cstdint>

namespace vk::renderer::detail
{
    // Everything about a pipeline: the two shaders, the formats of the targets
    // they draw into (dynamic rendering: there is no render pass object), and
    // the fixed-function register bits they are drawn with.
    struct PipelineKey
    {
        uint64_t vertexShader = 0, pixelShader = 0;
        uint32_t colourFormat = 0, depthFormat = 0;
        uint32_t topology = 0;
        uint32_t blendControl = 0;
        uint32_t colourMask = 0;
        uint32_t samples = 1;   // the render pass's, so the rasteriser matches it
        uint32_t depthControl = 0; // for legacy mode where depth/stencil is static
        uint32_t modeCntl = 0;     // for legacy mode where cull/frontface is static
        auto operator<=>(const PipelineKey&) const = default;
    };

    namespace key_stamp
    {
        // The fields PipelineKey has, which KeyLayout lists: a structured
        // binding takes exactly as many names as the struct has fields, so a
        // field added, or removed, stops this compiling until the line below
        // and KeyLayout are made to match it.
        constexpr bool HasTheFieldsKeyLayoutNames()
        {
            PipelineKey key;
            auto& [vertexShader, pixelShader, colourFormat, depthFormat, topology, blendControl, colourMask, samples,
                   depthControl, modeCntl] = key;
            (void)vertexShader; (void)pixelShader; (void)colourFormat; (void)depthFormat; (void)topology;
            (void)blendControl; (void)colourMask; (void)samples; (void)depthControl; (void)modeCntl;
            return true;
        }
        static_assert(HasTheFieldsKeyLayoutNames(),
                      "PipelineKey's fields changed: name them in key_stamp::KeyLayout and the line above it, set "
                      "kKeyStamp to the number tests/known_pipelines_test.cpp prints, and make every list of known "
                      "pipelines again (pipeline_key.h)");

        constexpr uint32_t Mix(uint32_t hash, uint32_t value)
        {
            // FNV-1a over the four bytes of a number.
            for (int shift = 0; shift < 32; shift += 8)
                hash = (hash ^ ((value >> shift) & 0xFFu)) * 16777619u;
            return hash;
        }

        // The key's size and each field's offset and size, in the order they are declared.
        constexpr uint32_t KeyLayout()
        {
            uint32_t hash = 2166136261u;
            hash = Mix(hash, uint32_t(sizeof(PipelineKey)));
#define MW2_KEY_FIELD(name) \
    hash = Mix(hash, uint32_t(offsetof(PipelineKey, name))); \
    hash = Mix(hash, uint32_t(sizeof(PipelineKey::name)))
            MW2_KEY_FIELD(vertexShader);
            MW2_KEY_FIELD(pixelShader);
            MW2_KEY_FIELD(colourFormat);
            MW2_KEY_FIELD(depthFormat);
            MW2_KEY_FIELD(topology);
            MW2_KEY_FIELD(blendControl);
            MW2_KEY_FIELD(colourMask);
            MW2_KEY_FIELD(samples);
            MW2_KEY_FIELD(depthControl);
            MW2_KEY_FIELD(modeCntl);
#undef MW2_KEY_FIELD
            return hash;
        }
    }

    // What the layout does not say: raise it when how a field's value is made
    // from the title's registers, or how a program is named, changes (above).
    constexpr uint32_t kKeyRevision = 1;

    // The stamp of the key the renderer has: the layout, mixed with the
    // revision. What a list's `KNOWN_LIST_STAMP` has to be.
    constexpr uint32_t KeyStampOf(uint32_t layout, uint32_t revision) { return key_stamp::Mix(layout, revision); }
    constexpr uint32_t KeyStampNow() { return KeyStampOf(key_stamp::KeyLayout(), kKeyRevision); }

    // The number of that, written out where tools/known_pipelines.py reads it
    // (a line of exactly this form). tests/known_pipelines_test.cpp fails
    // while it is not KeyStampNow().
    constexpr uint32_t kKeyStamp = 0x874496CC;
}
