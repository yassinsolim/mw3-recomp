// The playlists files the release ships (relay/playlists*.info), read for
// what every title's reader asks of one.
//
// A title says nothing about a playlists file it cannot use: it drops a line,
// a playlist or the whole file, and the player finds Find Match with less in
// it, or empty. These are text files changed by hand with no phone at hand, so
// each is read here for the faults that are the same in all nine titles:
//
//   * it fits the room its title has for it, less what the runtime wraps it
//     in on the way (runtime/online/demonware.cpp), and is plain text whose
//     last line is ended;
//   * `version`, a number above 0, comes first and once;
//   * a game type is defined once and has a script;
//   * a playlist's number is one its title's table holds and is used once;
//     it has a name and a rotation of at least one line, each line with the
//     title's fields, a game type defined above it and a weight above 0, and
//     none twice;
//   * a category a playlist or a category names is defined, and every
//     playlist is in one a menu lists.
//
// A file in relay/ that is not in the table below fails, so a new title's is
// not left unread. What differs by title -- the reader's words, the script
// game types and the maps on its disc, its buffers for rules -- is in
// relay/tests/playlists.rs, and that each file reaches its title whole through
// the runtime in tests/demonware_test.cpp.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace
{
    namespace fs = std::filesystem;

    int g_failures = 0;
    int g_checks = 0;

    void Check(bool ok, const std::string& what)
    {
        g_checks++;
        if (ok) return;
        g_failures++;
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    }

    // How a title's menus come by a playlist.
    enum class Menus
    {
        All,      // Find Match lists every playlist
        Named,    // a playlist names its categories (`categories`)
        Included, // the category TOP includes playlists and categories (`include`)
        Single,   // a playlist names its one category (`category`)
    };

    struct File
    {
        const char* name;
        size_t room;     // the bytes the title takes, less the runtime's wrapping
        int first, last; // the playlist numbers its table holds
        size_t fields;   // of a rotation's line: map, game type, weight
        Menus menus;
    };

    // The room is the title's buffer for the text: 128 KB less its end in
    // Modern Warfare 2, 64 KB less its end in Call of Duty 4 and World at War,
    // the 0xF000 bytes of the aggregate less its header and the compressor's in
    // Modern Warfare 3, Ghosts and Advanced Warfare, 0xFFFF less the signature
    // line and the compressor's in Black Ops III, and in Black Ops and Black
    // Ops II the pool the file's rules and texts go to, which a file no longer
    // than it cannot overfill.
    constexpr size_t kAggregate = 0xF000 - (8 + 4 * 256) - 11;
    const File kFiles[] = {
        { "playlists.info", 0x20000 - 1, 0, 23, 3, Menus::All },
        { "playlists_cod4.info", 0xFFFF, 0, 31, 3, Menus::All },
        { "playlists_mw3.info", kAggregate, 1, 20, 3, Menus::All },
        { "playlists_aw.info", kAggregate, 1, 40, 3, Menus::Included },
        { "playlists_bo3.info", 0xFFFF - 64 - 11 - 15 - 1, 1, 249, 3, Menus::Single },
        { "playlists_waw.info", 0xFFFF, 0, 31, 3, Menus::Named },
        { "playlists_bo1.info", 0x8000, 0, 63, 3, Menus::Named },
        { "playlists_ghosts.info", kAggregate, 1, 40, 3, Menus::Included },
        { "playlists_bo2.info", 0x4000, 0, 199, 3, Menus::Named },
        { "playlists_bo2_zm.info", 0x4000, 0, 199, 4, Menus::Named },
    };

    // A line's words as the titles cut them: what stands between spaces, a
    // quoted text as one, and nothing from `//` on.
    std::vector<std::string> Words(const std::string& line)
    {
        std::vector<std::string> words;
        size_t at = 0;
        while (true)
        {
            while (at < line.size() && line[at] <= ' ') at++;
            if (at == line.size() || line.compare(at, 2, "//") == 0) return words;
            const bool quoted = line[at] == '"';
            const size_t from = quoted ? at + 1 : at;
            size_t end = from;
            while (end < line.size() && (quoted ? line[end] != '"' : line[end] > ' ')) end++;
            words.push_back(line.substr(from, end - from));
            at = end < line.size() && quoted ? end + 1 : end;
        }
    }

    std::vector<std::string> Split(const std::string& text, char by)
    {
        std::vector<std::string> parts(1);
        for (char c : text)
        {
            if (c == by) parts.emplace_back();
            else parts.back() += c;
        }
        return parts;
    }

    std::string Lower(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        return text;
    }

    bool Number(const std::string& text, int& value)
    {
        if (text.empty() || text.size() > 9 || !std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isdigit(c); })) return false;
        value = std::atoi(text.c_str());
        return true;
    }

    bool Opens(const std::string& word)
    {
        for (const char* kind : { "gametype", "playlist", "playlistCoop", "category", "categoryCoop", "supercategory", "maplist" })
            if (word == kind) return true;
        return false;
    }

    // Everything in `text` its title would drop or not list.
    std::vector<std::string> Faults(const File& file, const std::string& text)
    {
        std::vector<std::string> faults;
        const auto fault = [&](size_t line, const std::string& what) { faults.push_back("line " + std::to_string(line) + ": " + what); };

        if (text.empty() || text.size() > file.room) fault(0, std::to_string(text.size()) + " bytes, and the title has room for " + std::to_string(file.room));
        if (std::any_of(text.begin(), text.end(), [](unsigned char c) { return c >= 0x7F || (c < ' ' && c != '\n'); })) fault(0, "a byte that is not plain text");
        if (text.empty() || text.back() != '\n') fault(0, "the last line is not ended");

        std::set<std::string> gametypes, defined, listed; // defined: "category player", "supercategory zm_transit"
        std::map<std::string, std::set<int>> numbers;     // by `playlist` and `playlistCoop`
        std::map<std::string, std::vector<std::string>> includes;
        std::string kind, name;                           // the block the line is in
        std::set<std::string> rotation;
        size_t opened = 0;
        bool versioned = false, scripted = false, named = false, in_category = false;

        // What the block that ends here was left without.
        const auto close = [&] {
            if (kind == "gametype" && !scripted) fault(opened, "game type " + name + " has no script");
            if (kind.starts_with("playlist"))
            {
                if (!named) fault(opened, "playlist " + name + " has no name");
                if (rotation.empty()) fault(opened, "playlist " + name + " has no map to play");
                if (file.menus != Menus::All && file.menus != Menus::Included && !in_category) fault(opened, "playlist " + name + " is in no category, and no menu lists it");
            }
        };

        size_t at = 0;
        for (const std::string& line : Split(text, '\n'))
        {
            at++;
            const std::vector<std::string> words = Words(line);
            if (words.empty()) continue;
            const std::string& first = words[0];
            const std::string second = words.size() > 1 ? words[1] : "";
            int number = 0;

            if (first == "version")
            {
                if (versioned || !kind.empty() || !Number(second, number) || number < 1) fault(at, "one version, a number above 0, comes first");
                versioned = true;
            }
            else if (Opens(first) && !(file.menus == Menus::Single && first == "category" && kind == "playlist"))
            {
                close();
                kind = first, name = second, opened = at;
                scripted = named = in_category = false;
                rotation.clear();
                if (words.size() != 2) fault(at, first + " takes one name");
                if (first == "gametype")
                {
                    if (!gametypes.insert(Lower(name)).second) fault(at, "game type " + name + " is defined twice");
                }
                else if (first.starts_with("playlist"))
                {
                    if (!Number(name, number) || number < file.first || number > file.last) fault(at, "the title's table has no playlist " + name);
                    else if (!numbers[first].insert(number).second) fault(at, "playlist " + name + " is defined twice");
                }
                else
                {
                    if (file.menus == Menus::All || !defined.insert(first + " " + name).second) fault(at, first + " " + name + " is defined twice, or the title has none");
                }
            }
            else if (kind.empty())
            {
                fault(at, first + " is in no block");
            }
            else if (first == "script")
            {
                if (kind != "gametype" || scripted || words.size() != 2) fault(at, "a game type has one script, of one word");
                scripted = true;
            }
            else if (first == "name")
            {
                named = true;
            }
            else if (first == "categories" || first == "supercategories" || (first == "category" && kind == "playlist"))
            {
                // A playlist's are categories of its own kind, a category's the menus above it.
                const std::string of = first == "supercategories" ? "supercategory" : kind == "playlistCoop" ? "categoryCoop" : "category";
                for (const std::string& item : Split(second, ','))
                    if (!defined.count(of + " " + item)) fault(at, of + " " + item + " is not defined above");
                in_category = true;
            }
            else if (first == "include")
            {
                if (file.menus != Menus::Included || kind != "category") fault(at, "include is a category's, where TOP lists the menu");
                for (const std::string& item : Split(second, ',')) includes[name].push_back(item);
            }
            else if (first.find(',') != std::string::npos)
            {
                // A rotation's line: map, game type, weight, with no space in it.
                const std::vector<std::string> fields = Split(first, ',');
                const std::string what = first.substr(0, first.rfind(','));
                if (!kind.starts_with("playlist") || words.size() != 1 || fields.size() != file.fields || fields[0].empty())
                    fault(at, "\"" + line + "\" is not a map, a game type and a weight in a playlist");
                else if (!gametypes.count(Lower(fields[1])))
                    fault(at, "game type " + fields[1] + " is not defined above");
                else if (!Number(fields.back(), number) || number < 1)
                    fault(at, "the weight of " + what + " is not a number above 0");
                else if (!rotation.insert(what).second)
                    fault(at, what + " is in the rotation twice");
            }
        }
        close();
        if (!versioned) fault(0, "no version");
        if (numbers["playlist"].empty()) fault(0, "no playlist");

        // What TOP includes, and what that includes: every playlist, and
        // nothing that is not defined or is there twice.
        if (file.menus == Menus::Included)
        {
            std::vector<std::string> open = { "TOP" };
            while (!open.empty())
            {
                const std::string category = open.back();
                open.pop_back();
                if (!defined.count("category " + category) || !listed.insert("category " + category).second)
                {
                    fault(0, "category " + category + " is included twice, or not defined");
                    continue;
                }
                for (const std::string& item : includes[category])
                {
                    int number = 0;
                    if (!Number(item, number)) open.push_back(item);
                    else if (!numbers["playlist"].count(number) || !listed.insert(item).second) fault(0, "playlist " + item + " is included twice, or not defined");
                }
            }
            for (int number : numbers["playlist"])
                if (!listed.count(std::to_string(number))) fault(0, "playlist " + std::to_string(number) + " is in nothing TOP includes, and no menu lists it");
        }
        return faults;
    }

    // The checks above find what they are for: one fault each in a file that
    // has none without it.
    void TestFaultsAreFound()
    {
        const File plain = { "plain", 256, 0, 3, 3, Menus::All };
        const File menu = { "menu", 256, 1, 3, 3, Menus::Included };
        const std::string head = "version 1\ngametype tdm\nscript war\n";
        const std::string good = head + "playlist 0\nname english \"Team Deathmatch\"\nmp_a,tdm,1\nmp_b,tdm,1\n";
        const std::string listed = head + "playlist 1\nname english A\nmp_a,tdm,1\ncategory TOP\ninclude 1,B\ncategory B\n";
        Check(Faults(plain, good).empty(), "a file with no fault has none");
        Check(Faults(menu, listed).empty(), "a file with a menu and no fault has none");

        const auto one = [&](const File& file, const std::string& text, const char* what) {
            const std::vector<std::string> faults = Faults(file, text);
            Check(faults.size() == 1, std::string(what) + " is one fault, found " + std::to_string(faults.size()) + (faults.empty() ? "" : ": " + faults[0]));
        };
        one(plain, good + "playlist 0\nname english B\nmp_a,tdm,1\n", "a playlist's number used twice");
        one(plain, good + "playlist 4\nname english B\nmp_a,tdm,1\n", "a playlist the table has no row for");
        one(plain, good + "playlist 1\nname english B\n", "a playlist with no map");
        one(plain, good + "mp_c,dom,1\n", "a game type that is not defined");
        one(plain, good + "mp_a,tdm,2\n", "a map twice with one game type");
        one(plain, good + "mp_c,tdm,0\n", "a weight of 0");
        one(plain, good + "mp_c,tdm\n", "a line with a field too few");
        one(plain, good + "gametype TDM\nscript war\n", "a game type defined twice");
        one(plain, good + "gametype dom\n", "a game type with no script");
        one(plain, good.substr(10), "no version");
        one(plain, good + "// " + std::string(256, '.') + "\n", "a file longer than the title's room");
        one(plain, good + "categories player\n", "a category that is not defined");
        one(plain, good.substr(0, good.size() - 1), "a last line that is not ended");
        one(menu, listed + "playlist 2\nname english B\nmp_a,tdm,1\n", "a playlist TOP does not include");
        one(menu, listed + "include C\n", "an included category that is not defined");
        one(menu, listed + "include 1\n", "a playlist included twice");
    }

    std::string Text(const fs::path& path)
    {
        std::ifstream in(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
}

// argv[1] is the relay's folder, where the release's playlists are.
int main(int argc, char** argv)
{
    TestFaultsAreFound();

    if (argc != 2)
    {
        std::fprintf(stderr, "usage: playlists-test RELAY_FOLDER\n");
        return 2;
    }
    const fs::path folder = argv[1];
    for (const File& file : kFiles)
    {
        const std::string text = Text(folder / file.name);
        Check(!text.empty(), std::string(file.name) + " is read");
        const std::vector<std::string> faults = Faults(file, text);
        for (const std::string& fault : faults) std::fprintf(stderr, "%s, %s\n", file.name, fault.c_str());
        Check(faults.empty(), std::string(file.name) + " is one its title lists whole (" + std::to_string(text.size()) + " of " + std::to_string(file.room) + " bytes)");
    }
    std::error_code ec;
    for (const fs::directory_entry& entry : fs::directory_iterator(folder, ec))
    {
        const std::string name = entry.path().filename().string();
        if (!name.starts_with("playlists") || entry.path().extension() != ".info") continue;
        Check(std::any_of(std::begin(kFiles), std::end(kFiles), [&](const File& file) { return name == file.name; }), name + " is a title's in the table here");
    }

    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
