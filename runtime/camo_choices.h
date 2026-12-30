#pragma once
// The player's choice of custom camouflage for each slot, kept between runs in
// saves/custom_camos.txt (mw3_custom_camos.cpp): a line `<slot>=<key>` each.
#include <filesystem>
#include <map>
#include <string>

namespace camo_choices
{
    using Choices = std::map<std::string, std::string>;

    // Adds what the file holds to `into`; a missing file adds nothing.
    void Load(const std::filesystem::path& file, Choices& into);

    // Puts `choices` in the file, in one step: a write that falls short (the
    // disk is full, the game is closed in the middle) leaves the file as it was.
    // False when it could not be written.
    bool Save(const std::filesystem::path& file, const Choices& choices);
}
