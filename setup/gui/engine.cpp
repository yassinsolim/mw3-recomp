#include "engine.h"

#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <type_traits>

#ifndef SETUP_TAG
#define SETUP_TAG ""
#endif

namespace setup {

const char* const kTag = SETUP_TAG;

namespace {

struct CloseHandleOf { void operator()(HANDLE handle) const { if (handle && handle != INVALID_HANDLE_VALUE) CloseHandle(handle); } };
using Handle = std::unique_ptr<std::remove_pointer_t<HANDLE>, CloseHandleOf>;

struct Stopped {};                                      // the player pressed Cancel
struct Problem { std::wstring message; };               // said to the player as it is

std::wstring systemProgram(const wchar_t* name) {
    wchar_t folder[MAX_PATH] = L"";
    GetSystemDirectoryW(folder, MAX_PATH);
    return (fs::path(folder) / name).wstring();
}

std::wstring windowsSays(DWORD error) {
    wchar_t text[512] = L"";
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0, text, 512, nullptr);
    std::wstring message = text;
    while (!message.empty() && (message.back() == L'\n' || message.back() == L'\r' || message.back() == L' ')) message.pop_back();
    return message;
}

// Runs a program without a window and gives its output line by line, and
// `idle` about twice a second. Everything it starts is in a job that ends with
// this function, so a cancelled build leaves no compiler running, nor does one
// whose window was closed.
DWORD run(std::wstring command, const fs::path& folder, const std::atomic<bool>& cancel,
          const std::function<void(std::string_view)>& line, const std::function<void()>& idle = {}) {
    const Handle job(CreateJobObjectW(nullptr, nullptr));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof limits);

    SECURITY_ATTRIBUTES inherit{ sizeof inherit, nullptr, TRUE };
    HANDLE readEnd = nullptr, writeEnd = nullptr;
    if (!CreatePipe(&readEnd, &writeEnd, &inherit, 1 << 16)) throw Problem{ windowsSays(GetLastError()) };
    const Handle output(readEnd);
    Handle input(writeEnd);
    SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);
    const Handle nothing(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr));

    STARTUPINFOW startup{ sizeof startup };
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = nothing.get();
    startup.hStdOutput = startup.hStdError = writeEnd;
    PROCESS_INFORMATION started{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS,
                        nullptr, folder.empty() ? nullptr : folder.c_str(), &startup, &started))
        throw Problem{ windowsSays(GetLastError()) + L" (" + command.substr(0, command.find(L' ')) + L")" };
    const Handle process(started.hProcess), thread(started.hThread);
    AssignProcessToJobObject(job.get(), process.get());
    ResumeThread(thread.get());
    input.reset();

    std::string pending;
    ULONGLONG last = 0;
    const auto take = [&] {
        DWORD waiting = 0;
        bool any = false;
        while (PeekNamedPipe(output.get(), nullptr, 0, nullptr, &waiting, nullptr) && waiting) {
            char buffer[4096];
            DWORD got = 0;
            if (!ReadFile(output.get(), buffer, std::min<DWORD>(waiting, sizeof buffer), &got, nullptr) || !got) break;
            pending.append(buffer, got);
            any = true;
            size_t from = 0;
            for (size_t end; (end = pending.find('\n', from)) != pending.npos; from = end + 1)
                line(std::string_view(pending).substr(from, end - from - (end > from && pending[end - 1] == '\r')));
            pending.erase(0, from);
        }
        return any;
    };
    for (;;) {
        if (cancel) {
            TerminateJobObject(job.get(), 1);
            WaitForSingleObject(process.get(), 5000);
            throw Stopped{};
        }
        const bool any = take();
        if (idle && GetTickCount64() - last > 500) { idle(); last = GetTickCount64(); }
        // A program it left behind may keep the pipe open: the process's own
        // end is what counts.
        if (!any && WaitForSingleObject(process.get(), 100) == WAIT_OBJECT_0) break;
    }
    take();
    if (!pending.empty()) line(pending);
    DWORD code = 1;
    GetExitCodeProcess(process.get(), &code);
    return code;
}

std::string wholeFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(file), {} };
}

void writeFile(const fs::path& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
    file.close();
    if (!file) throw Problem{ L"Could not write " + path.wstring() + L". Is the drive full?" };
}

std::string endOf(const fs::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);     // shared: ninja is writing it
    if (!file) return {};
    const auto size = std::streamoff(file.tellg());
    const auto from = std::max<std::streamoff>(0, size - 8192);
    std::string text(size_t(size - from), '\0');
    file.seekg(from);
    file.read(text.data(), std::streamsize(text.size()));
    text.resize(size_t(file.gcount()));
    return text;
}

uint64_t folderBytes(const fs::path& folder) {
    uint64_t bytes = 0;
    std::error_code error;
    for (fs::recursive_directory_iterator at(folder, error), end; !error && at != end; at.increment(error)) {
        std::error_code ignored;
        if (at->is_regular_file(ignored)) bytes += at->file_size(ignored);
    }
    return bytes;
}

fs::path versionFile(const fs::path& folder) { return folder / L"source-version.txt"; }
fs::path listFile(const fs::path& folder) { return folder / L"source-files.txt"; }

class Builder {
public:
    Builder(const Choices& choices, const std::function<void(const Update&)>& tell, const std::atomic<bool>& cancel)
        : choices_(choices), tell_(tell), cancel_(cancel) {}

    Outcome go() {
        prepare();
        source();
        compile();
        if (choices_.cleanAfter) clean();
        say(1, L"Ready to play", L"");
        return { Work::Done, L"" };
    }

private:
    void say(double fraction, std::wstring step, std::wstring line) {
        if (!line.empty() && log_) { log_ << utf8(line) << "\n"; log_.flush(); }
        tell_({ fraction, std::move(step), std::move(line) });
    }

    void prepare() {
        std::error_code error;
        fs::create_directories(choices_.folder, error);
        if (error) throw Problem{ L"Could not make the folder " + choices_.folder.wstring() + L": " + windowsSays(DWORD(error.value())) };
        writeFile(choices_.folder / kFolderMark, std::string(choices_.game->key) +
                  "\nThis folder was made by the game's setup program, which knows it by this file.\n");
        log_.open(choices_.folder / L"setup-log.txt", std::ios::binary | std::ios::trunc);
        for (const wchar_t* name : { L"curl.exe", L"tar.exe" })
            if (!fs::exists(systemProgram(name), error))
                throw Problem{ L"This Windows is too old: it has no " + std::wstring(name) + L". Windows 10 version 1803 or newer is needed." };
    }

    // The version to get: the one this program came with, or the newest.
    std::string version() {
        if (*kTag) return kTag;
        std::string address;
        const DWORD code = run(commandLine({ systemProgram(L"curl.exe"), L"--silent", L"--show-error", L"--retry", L"3", L"--connect-timeout", L"20",
                                             L"--output", L"NUL", L"--write-out", L"%{redirect_url}\\n",
                                             L"https://github.com/" + wide(choices_.game->repository) + L"/releases/latest" }),
                               {}, cancel_, [&](std::string_view line) { if (line.find("/tag/") != line.npos) address = line; });
        const size_t at = address.rfind("/tag/");
        const std::string tag = code || at == address.npos ? "" : address.substr(at + 5);
        const bool plain = tag.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_") == tag.npos;
        return plain ? tag : "";
    }

    void source() {
        say(0, L"Getting the port's source", L"");
        fs::path archive = choices_.archive;
        const fs::path target = choices_.source(), folder = choices_.folder;
        const bool there = fs::exists(target / L"setup" / L"setup.ps1");
        std::string wanted;
        if (archive.empty()) {
            wanted = version();
            if (wanted.empty()) {
                if (there) { say(0.01, L"Getting the port's source", L"GitHub does not answer: building the version that is here."); return; }
                throw Problem{ L"GitHub does not answer. Check the internet connection and press Try again." };
            }
        } else {
            // By its content, so that a rebuilt archive of the same name counts.
            std::ifstream file(archive, std::ios::binary);
            if (!file) throw Problem{ L"The source archive cannot be opened: " + archive.wstring() };
            wanted = "archive " + sha256([&](uint8_t* into, size_t room) {
                file.read(reinterpret_cast<char*>(into), std::streamsize(room));
                return size_t(file.gcount());
            });
        }
        if (there && wholeFile(versionFile(folder)) == wanted + "\n") {
            say(0.01, L"Getting the port's source", L"The source of " + wide(wanted) + L" is here already.");
            return;
        }
        if (archive.empty()) {
            archive = folder / L"source.zip";
            say(0, L"Downloading the port's source (" + wide(wanted) + L")", L"Downloading " + wide(wanted) + L" of " + wide(choices_.game->repository));
            std::wstring said;
            const DWORD code = run(commandLine({ systemProgram(L"curl.exe"), L"--location", L"--fail", L"--silent", L"--show-error", L"--retry", L"3",
                                                 L"--connect-timeout", L"20", L"--output", archive.wstring(),
                                                 L"https://github.com/" + wide(choices_.game->repository) + L"/archive/refs/tags/" + wide(wanted) + L".zip" }),
                                   {}, cancel_, [&](std::string_view line) { said = wideFromConsole(line); say(0, L"Downloading the port's source", said); });
            if (code) throw Problem{ L"The download failed. Check the internet connection and press Try again. (" + said + L")" };
        }
        // Unpacked beside the old source and brought over file by file, so that
        // an update compiles again only what it changed.
        const fs::path fresh = folder / L"src.new";
        fs::remove_all(fresh);
        fs::create_directories(fresh);
        say(0.005, L"Unpacking the port's source", L"Unpacking " + archive.wstring());
        std::wstring said;
        if (run(commandLine({ systemProgram(L"tar.exe"), L"-xmf", archive.wstring(), L"--strip-components=1", L"-C", fresh.wstring() }),
                {}, cancel_, [&](std::string_view line) { said = wideFromConsole(line); say(0.005, L"Unpacking the port's source", said); }))
            throw Problem{ L"The source could not be unpacked: " + said };
        if (!fs::exists(fresh / L"setup" / L"setup.ps1")) throw Problem{ L"The source archive has no setup\\setup.ps1 in it." };

        std::vector<std::string> previous;
        std::ifstream list(listFile(folder), std::ios::binary);
        for (std::string name; std::getline(list, name);) previous.push_back(name);
        list.close();
        std::error_code ignored;
        fs::remove(versionFile(folder), ignored);       // until it is whole it is no version
        std::string names;
        for (const std::string& name : updateTree(fresh, target, previous)) names += name + "\n";
        writeFile(listFile(folder), names);
        writeFile(versionFile(folder), wanted + "\n");
        fs::remove_all(fresh, ignored);
        if (choices_.archive.empty()) fs::remove(archive, ignored);
    }

    void compile() {
        Progress progress;
        const auto at = [&] { return 0.01 + 0.98 * progress.fraction(); };
        const uint64_t disc = [&] {
            std::error_code error;
            const uint64_t size = fs::file_size(choices_.disc, error);
            return error ? 0 : size;
        }();
        const fs::path game = choices_.play() / L"game";
        ULONGLONG counted = 0;
        const DWORD code = run(setupCommand(choices_, powershellPath()), choices_.source(), cancel_,
            [&](std::string_view bytes) {
                const std::wstring text = wideFromConsole(bytes);
                // An earlier run's log would read as a finished compile.
                std::error_code ignored;
                if (progress.line(text) && !progress.log().empty()) fs::remove(choices_.source() / progress.log(), ignored);
                say(at(), progress.step(), text);
            },
            [&] {
                bool changed = false;
                if (!progress.log().empty()) changed = progress.compileLog(endOf(choices_.source() / progress.log()));
                if (progress.copying() && GetTickCount64() - counted > 2000) {
                    changed |= progress.copied(folderBytes(game), disc);
                    counted = GetTickCount64();
                }
                if (changed) say(at(), progress.step(), L"");
            });
        if (code) {
            // A compile's own words are in its log, which the script names.
            if (!progress.log().empty()) say(at(), progress.step(), wide(endOf(choices_.source() / progress.log())));
            throw Problem{ explainFailure(progress.lastProblem()) };
        }
        if (modesIn(choices_.play()).empty())
            throw Problem{ L"The build finished, but there is no game to start in " + choices_.play().wstring() + L"." };
    }

    // What only the build needs. A later update makes it again.
    void clean() {
        say(0.99, L"Deleting the build's own files", L"Deleting the build's own files");
        const fs::path source = choices_.source();
        std::vector<fs::path> away = { source / L".toolchain", source / L"XenonRecomp" };
        std::error_code error;
        for (const auto& entry : fs::directory_iterator(source, error))
            if (entry.path().filename().wstring().rfind(L"ppc_", 0) == 0) away.push_back(entry.path());
        for (const auto& entry : fs::directory_iterator(source / L"out", error))
            if (entry.path().filename().wstring().rfind(L"build-pc", 0) == 0) away.push_back(entry.path());
        for (const fs::path& path : away) {
            if (cancel_) return;                        // the game is finished either way
            // git marks its objects read-only, which Windows does not delete.
            for (fs::recursive_directory_iterator at(path, error), end; !error && at != end; at.increment(error))
                if (const DWORD is = GetFileAttributesW(at->path().c_str()); is != INVALID_FILE_ATTRIBUTES && is & FILE_ATTRIBUTE_READONLY)
                    SetFileAttributesW(at->path().c_str(), is & ~DWORD(FILE_ATTRIBUTE_READONLY));
            fs::remove_all(path, error);
        }
    }

    const Choices& choices_;
    const std::function<void(const Update&)>& tell_;
    const std::atomic<bool>& cancel_;
    std::ofstream log_;
};

} // namespace

std::wstring powershellPath() { return systemProgram(L"WindowsPowerShell\\v1.0\\powershell.exe"); }

Outcome build(const Choices& choices, const std::function<void(const Update&)>& tell, const std::atomic<bool>& cancel) {
    // An hour's build is not cut off by the PC going to sleep.
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);
    Outcome outcome;
    try {
        outcome = Builder(choices, tell, cancel).go();
    } catch (const Stopped&) {
        outcome = { Work::Cancelled, L"Stopped. What is done is kept: Try again goes on from there." };
    } catch (const Problem& problem) {
        outcome = { Work::Failed, problem.message };
    } catch (const fs::filesystem_error& error) {
        outcome = { Work::Failed, windowsSays(DWORD(error.code().value())) + L" (" + error.path1().wstring() + L")" };
    } catch (const std::exception& error) {
        outcome = { Work::Failed, wide(error.what()) };
    }
    SetThreadExecutionState(ES_CONTINUOUS);
    return outcome;
}

std::wstring installedVersion(const fs::path& folder) {
    std::string text = wholeFile(versionFile(folder));
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    return text.rfind("archive ", 0) == 0 ? L"a source archive" : wide(text);
}

std::wstring play(const Mode& mode) {
    std::vector<std::wstring> arguments{ mode.executable.wstring() };
    arguments.insert(arguments.end(), mode.arguments.begin(), mode.arguments.end());
    std::wstring command = commandLine(arguments);
    SetEnvironmentVariableW(L"MW2_LAUNCH_DATA", mode.launchData.empty() ? nullptr : wide(mode.launchData).c_str());
    STARTUPINFOW startup{ sizeof startup };
    PROCESS_INFORMATION started{};
    const BOOL ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                                   mode.executable.parent_path().c_str(), &startup, &started);
    const DWORD error = GetLastError();
    SetEnvironmentVariableW(L"MW2_LAUNCH_DATA", nullptr);
    if (!ok) return L"The game did not start: " + windowsSays(error);
    AllowSetForegroundWindow(started.dwProcessId);
    CloseHandle(started.hThread);
    CloseHandle(started.hProcess);
    return {};
}

fs::path desktopFolder() {
    PWSTR path = nullptr;
    fs::path folder;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &path))) folder = path;
    CoTaskMemFree(path);
    return folder;
}

std::wstring makeShortcut(const Game& game, const Mode& mode, const fs::path& desktop) {
    std::wstring name = std::wstring(game.title) + L" - " + mode.name;
    name.erase(std::remove(name.begin(), name.end(), L':'), name.end());
    // A mode with launch data needs its .cmd, which sets it; its console stays small.
    const bool script = !mode.launchData.empty();
    IShellLinkW* link = nullptr;
    HRESULT result = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link));
    if (SUCCEEDED(result)) {
        link->SetPath((script ? mode.launcher : mode.executable).c_str());
        if (!script) link->SetArguments(commandLine(mode.arguments).c_str());
        link->SetWorkingDirectory(mode.executable.parent_path().c_str());
        link->SetIconLocation(mode.executable.c_str(), 0);
        link->SetShowCmd(script ? SW_SHOWMINNOACTIVE : SW_SHOWNORMAL);
        IPersistFile* file = nullptr;
        result = link->QueryInterface(IID_PPV_ARGS(&file));
        if (SUCCEEDED(result)) {
            result = file->Save((desktop / (name + L".lnk")).c_str(), TRUE);
            file->Release();
        }
        link->Release();
    }
    return SUCCEEDED(result) ? L"" : L"The shortcut could not be made: " + windowsSays(DWORD(result));
}

} // namespace setup
