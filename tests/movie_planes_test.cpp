// What a texture read of a movie plane is given (runtime/movie_planes.h): the picture as it was published, while the
// decoder writes the slot's next one into the same memory (mw2-recomp#16, S.S.D.D.'s briefing split across at the
// 30 FPS limit), and all of what the read asks for when the texture's rows run on past the decoder's (MW2's 1280x720
// luma read as 1280x736), up to an eighth more than the picture: a read of more is not the movie's.
#include "movie_planes.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <memory>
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

    using movie_planes::Copy;

    // MW2's luma plane: 1280x720 decoded, read as 1280x736.
    constexpr size_t kDecoded = 1280 * 720, kRead = 1280 * 736;

    // A plane the decoder has written `picture` into; the rows past the picture are `padding`.
    std::vector<uint8_t> Memory(uint8_t picture, uint8_t padding)
    {
        std::vector<uint8_t> memory(kRead, padding);
        std::fill(memory.begin(), memory.begin() + kDecoded, picture);
        return memory;
    }

    bool All(const uint8_t* bytes, size_t from, size_t to, uint8_t value)
    {
        for (size_t i = from; i < to; i++)
            if (bytes[i] != value) return false;
        return true;
    }

    void AReadDuringADecodeIsGivenThePublishedPicture()
    {
        std::vector<uint8_t> memory = Memory(1, 0xEE);
        Copy copy;
        copy.Publish(memory.data(), kDecoded);
        // The decoder has written the upper half of the next picture.
        std::fill(memory.begin(), memory.begin() + kDecoded / 2, 2);
        copy.Widen(memory.data(), kDecoded);
        Check(All(copy.bytes.get(), 0, kDecoded, 1), "a read mid-decode is the published picture, whole");
    }

    void AWiderReadKeepsThePictureAndTakesThePadding()
    {
        std::vector<uint8_t> memory = Memory(1, 0xEE);
        Copy copy;
        copy.Publish(memory.data(), kDecoded);
        Check(copy.size == kDecoded, "a publish copies the decoder's bytes");
        std::fill(memory.begin(), memory.begin() + kDecoded, 2);
        Check(copy.Widen(memory.data(), kRead) == Copy::Fit::kWidened, "a read of the texture's whole extent widens the copy");
        Check(copy.size == kRead && copy.extent == kRead, "the copy holds what the read asked for");
        Check(All(copy.bytes.get(), 0, kDecoded, 1), "the widened copy keeps the published picture");
        Check(All(copy.bytes.get(), kDecoded, kRead, 0xEE), "and the padding below it");
        Check(copy.Widen(memory.data(), kRead) == Copy::Fit::kHeld, "the next read of the same extent leaves it");
        copy.Publish(memory.data(), kDecoded);
        Check(copy.size == kRead, "a publish after a wider read copies the wider extent");
        Check(All(copy.bytes.get(), 0, kDecoded, 2) && All(copy.bytes.get(), kDecoded, kRead, 0xEE),
              "the next picture and the padding");
    }

    void AReaderKeepsItsPictureThroughThePublishesAfterIt()
    {
        std::vector<uint8_t> memory = Memory(1, 0);
        Copy copy;
        copy.Publish(memory.data(), kDecoded);
        const std::shared_ptr<const uint8_t[]> reading = copy.bytes;
        std::fill(memory.begin(), memory.begin() + kDecoded, 2);
        copy.Publish(memory.data(), kDecoded);
        Check(All(reading.get(), 0, kDecoded, 1), "a picture being read is not written over by the next publish");
        Check(All(copy.bytes.get(), 0, kDecoded, 2), "the next publish is in a buffer of its own");
        const uint8_t* buffer = copy.bytes.get();
        copy.Publish(memory.data(), kDecoded);
        Check(copy.bytes.get() == buffer, "a buffer nobody reads is used again");
    }

    void ACopyIsWholeCacheLines()
    {
        std::vector<uint8_t> memory(1024, 7);
        Copy copy;
        copy.Publish(memory.data(), 300);
        Check(copy.size == 384, "a publish copies whole 128-byte lines");
        Check(copy.Widen(memory.data(), 400) == Copy::Fit::kWidened && copy.size == 512, "a widening read too");
    }

    void AReadLargerThanAPictureCanBeIsLeftToGuestMemory()
    {
        // MW2's chroma planes: 768x360 decoded, read as 768x384, 6.7 % more.
        constexpr size_t kChroma = 768 * 360, kChromaRead = 768 * 384;
        std::vector<uint8_t> chroma(kChromaRead, 3);
        Copy small;
        small.Publish(chroma.data(), kChroma);
        Check(small.Widen(chroma.data(), kChromaRead) == Copy::Fit::kWidened, "a chroma plane's texture is given the copy");

        std::vector<uint8_t> memory(kDecoded * 2, 1);
        Copy copy;
        copy.Publish(memory.data(), kDecoded);
        Check(copy.Widen(memory.data(), kDecoded * 2) == Copy::Fit::kTooLarge,
              "a read of twice the picture is not this movie's, and is not given the copy");
        Check(copy.size == kDecoded && copy.extent == 0, "it leaves the copy as it was");
        Check(copy.Widen(memory.data(), Copy::Limit(kDecoded)) == Copy::Fit::kWidened && copy.size == Copy::Limit(kDecoded),
              "a read up to the limit still widens it");
        // Another movie's smaller picture at the same address: what reads asked of the last one does not hold.
        copy.Publish(memory.data(), kDecoded / 4);
        Check(copy.size == movie_planes::Lines(kDecoded / 4), "a smaller movie's publish copies its own picture");
        Check(copy.Widen(memory.data(), kRead) == Copy::Fit::kTooLarge, "and its plane is held to that picture's limit");
    }
}

int main()
{
    AReadDuringADecodeIsGivenThePublishedPicture();
    AWiderReadKeepsThePictureAndTakesThePadding();
    AReaderKeepsItsPictureThroughThePublishesAfterIt();
    ACopyIsWholeCacheLines();
    AReadLargerThanAPictureCanBeIsLeftToGuestMemory();
    if (g_failures) { std::printf("%d checks failed\n", g_failures); return 1; }
    std::printf("movie planes: all checks passed\n");
    return 0;
}
