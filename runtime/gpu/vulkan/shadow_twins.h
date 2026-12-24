// Which programs draw a surface with the sun's shadows on, by the ones that
// draw it with them off.
//
// These titles hold a material's programs in a technique set, one technique
// for each way it is drawn: lit by the sun, lit by the sun with its shadows,
// and so on. `sm_enable` picks between the two, so every lit surface changes
// its programs in the frame the shadows come on, and the pipelines with the
// new ones have never been asked for. The title's loader
// (runtime/waw_shadow_techniques.cpp) says which goes with which; the renderer
// builds the shadowed pipeline of each unshadowed one it has drawn with before
// the shadows come on (renderer_pipelines.cpp, PrepareShadows).
//
// No device and no lock in here, so that it can be tested alone
// (tests/shadow_twins_test.cpp).
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace vk::shadow_twins
{
    // The two programs of a pass, by the names the renderer gives them (ShaderHash).
    struct Programs
    {
        uint64_t vertex = 0, pixel = 0;
        bool operator==(const Programs&) const = default;
    };

    class Twins
    {
    public:
        // A pass drawn with `lit` is drawn with `shadowed` under the sun's
        // shadows. False where that says nothing new: the same programs, or
        // a pair already known.
        bool Add(const Programs& lit, const Programs& shadowed)
        {
            if (lit == shadowed) return false;
            std::vector<Programs>& twins = m_twins[lit];
            if (std::ranges::find(twins, shadowed) != twins.end()) return false;
            twins.push_back(shadowed);
            m_pairs++;
            return true;
        }

        // What `lit` is drawn with under the shadows: more than one where
        // two materials share the unshadowed programs alone, none for
        // programs the shadows do not change.
        std::span<const Programs> Of(const Programs& lit) const
        {
            const auto found = m_twins.find(lit);
            return found == m_twins.end() ? std::span<const Programs>{} : std::span<const Programs>(found->second);
        }

        size_t Pairs() const { return m_pairs; }

    private:
        struct Hash
        {
            size_t operator()(const Programs& programs) const
            {
                // Both are hashes already.
                return size_t(programs.vertex ^ (programs.pixel * 0x9E3779B97F4A7C15ull));
            }
        };
        std::unordered_map<Programs, std::vector<Programs>, Hash> m_twins;
        size_t m_pairs = 0;
    };
}
