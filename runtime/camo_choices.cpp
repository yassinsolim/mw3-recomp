#include "camo_choices.h"

#include "kernel/durable.h"

#include <fstream>

namespace camo_choices
{
    void Load(const std::filesystem::path& file, Choices& into)
    {
        std::ifstream in(file);
        std::string line;
        while (std::getline(in, line))
        {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t equals = line.find('=');
            if (equals == std::string::npos || equals == 0) continue;
            into[line.substr(0, equals)] = line.substr(equals + 1);
        }
    }

    bool Save(const std::filesystem::path& file, const Choices& choices)
    {
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        std::string text;
        for (const auto& [slot, key] : choices) text += slot + '=' + key + '\n';
        return kernel::WriteFileAtomically(file, text.data(), text.size());
    }
}
