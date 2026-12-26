// The friends server's client (runtime/online/social_client.h) as a process of
// its own, for the Android app's test of the whole way to a real server
// (SocialServerTest.kt): the app's Kotlin carries the requests, this decides
// them, as the game's library does behind JNI on a phone.
//
// One line in, one line out, the parts apart by tabs; the JSON has neither a
// tab nor a line's end in it.
//   connecting <why> | off | heard <json> | answered <id> <status> <body>
//   take <ms>            -> request <id> <method> <path> <body>, or none
//   do <verb> <argument> -> yes or no
//   joinable <120 hex digits, or nothing>
//   map <name, or nothing: in the menus> | nextjoin -> the session in hex, or none | snapshot -> JSON
#include "online/service.h"
#include "online/social_client.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv)
{
    const uint32_t title = argc > 1 ? uint32_t(std::strtoul(argv[1], nullptr, 16)) : 0x415608C3;
    const uint32_t network = argc > 2 ? uint32_t(std::strtoul(argv[2], nullptr, 10)) : 1;
    online::social::Client client(title, network);
    for (std::string line; std::getline(std::cin, line);)
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> part(1);
        for (const char c : line)
        {
            if (c == '\t') part.emplace_back();
            else part.back() += c;
        }
        part.resize(4);
        std::string out = "ok";
        if (part[0] == "connecting") client.Connecting(part[1]);
        else if (part[0] == "off") client.Off();
        else if (part[0] == "heard") out = client.Heard(part[1]) ? "yes" : "no";
        else if (part[0] == "answered") client.Answered(uint32_t(std::strtoul(part[1].c_str(), nullptr, 10)), std::atoi(part[2].c_str()), part[3]);
        else if (part[0] == "take")
        {
            const auto request = client.Take(std::chrono::milliseconds(std::atoi(part[1].c_str())));
            out = request ? "request\t" + std::to_string(request->id) + "\t" + request->method + "\t" + request->path + "\t" + request->body : "none";
        }
        else if (part[0] == "do") out = client.Do(part[1], part[2]) ? "yes" : "no";
        else if (part[0] == "joinable")
        {
            online::Joinable joinable;
            const bool some = part[1].size() == sizeof joinable.session * 2;
            for (size_t i = 0; some && i < sizeof joinable.session; i++)
                joinable.session[i] = uint8_t(std::strtoul(part[1].substr(i * 2, 2).c_str(), nullptr, 16));
            client.SetJoinable(some ? &joinable : nullptr);
        }
        else if (part[0] == "map") client.SetPlaying(!part[1].empty(), part[1]);
        else if (part[0] == "nextjoin")
        {
            online::Invite invite;
            out = "none";
            if (client.NextJoin(invite))
            {
                out.clear();
                char two[3];
                for (const uint8_t byte : invite.session) { std::snprintf(two, sizeof two, "%02x", byte); out += two; }
            }
        }
        else if (part[0] == "snapshot") out = client.Snapshot();
        else out = "?";
        std::cout << out << std::endl;
    }
}
