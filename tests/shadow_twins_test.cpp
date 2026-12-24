// What the sun's shadows draw a surface with, by what it is drawn with
// without them (runtime/gpu/vulkan/shadow_twins.h).
#include "shadow_twins.h"

#include <cstdio>

namespace
{
    int g_failures = 0;
    void Check(bool ok, const char* what)
    {
        if (ok) return;
        g_failures++;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

int main()
{
    using vk::shadow_twins::Programs;
    vk::shadow_twins::Twins twins;
    const Programs lit{ 1, 2 }, shadowed{ 3, 4 }, other{ 1, 5 };

    Check(twins.Of(lit).empty() && twins.Pairs() == 0, "nothing is known at first");
    Check(!twins.Add(lit, lit) && twins.Of(lit).empty(), "the same programs are no change");
    Check(twins.Add(lit, shadowed), "a pair is new once");
    Check(!twins.Add(lit, shadowed) && twins.Pairs() == 1, "and known the second time");
    Check(twins.Of(lit).size() == 1 && twins.Of(lit)[0] == shadowed, "the unshadowed programs give the shadowed ones");
    Check(twins.Of(shadowed).empty(), "not the other way round");
    Check(twins.Of({ 2, 1 }).empty() && twins.Of({ 1, 4 }).empty(), "both programs are asked about, each in its place");
    // One vertex shader of two changed, as where two materials share the rest.
    Check(twins.Add(lit, other) && twins.Of(lit).size() == 2 && twins.Of(lit)[1] == other && twins.Pairs() == 2,
          "two materials with the same unshadowed programs have both their shadowed ones");

    if (!g_failures) std::puts("ok");
    return g_failures ? 1 : 0;
}
