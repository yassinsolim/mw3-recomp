// The setup program's window and its command line.
#include "engine.h"

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <fstream>
#include <memory>
#include <thread>

#ifndef SETUP_GAME
#define SETUP_GAME ""
#endif

using namespace setup;

namespace {

// ---- controls ------------------------------------------------------------------

enum Id : int {
    kGame = 100, kGameLabel,
    kSlot,                                              // each slot has kPerSlot of them
    kPerSlot = 4, kLabel = 0, kPath, kBrowse, kStatus,
    kFolderText = kSlot + 3 * kPerSlot, kFolderPath, kFolderBrowse, kFolderStatus, kClean,
    kStep, kBar, kPercent, kResult, kDetails, kLog,
    kPlay, kModes = 5, kShortcut = kPlay + kModes, kOpenFolder,
    kBack, kNext, kEnd,
};

constexpr UINT WM_CHECKED = WM_APP + 1, WM_UPDATE = WM_APP + 2, WM_OUTCOME = WM_APP + 3;
constexpr UINT_PTR kTypingTimer = 1;                    // + the slot; kFolderTimer after them
constexpr UINT_PTR kFolderTimer = kTypingTimer + Wizard::Slots;

constexpr int kWidth = 640, kHeight = 500, kBand = 76, kFooter = 56, kMargin = 24;
constexpr COLORREF kGood = RGB(16, 110, 40), kBad = RGB(176, 32, 24), kQuiet = RGB(90, 90, 90);

struct Checked { Wizard::Slot slot; int ticket; bool good; std::wstring message; uint64_t bytes; };

class Window {
public:
    Window(HINSTANCE instance, const Game* branded, Choices given)
        : instance_(instance), branded_(branded), given_(std::move(given)),
          wizard_(branded ? *branded : given_.game ? *given_.game : games().front()) {}

    ~Window() {
        cancelBuild_ = true;
        if (building_.joinable()) building_.join();
        for (Check& check : checks_) check.end();
        if (taskbar_) taskbar_->Release();
        for (const HFONT font : { font_, bold_, title_ }) if (font) DeleteObject(font);
        if (bandBrush_) DeleteObject(bandBrush_);
    }

    bool create(int show) {
        WNDCLASSEXW type{ sizeof type };
        type.lpfnWndProc = procedure;
        type.hInstance = instance_;
        type.hIcon = LoadIconW(instance_, MAKEINTRESOURCEW(1));
        type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        type.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
        type.lpszClassName = L"CodSetup";
        RegisterClassExW(&type);
        constexpr DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
        window_ = CreateWindowExW(WS_EX_CONTROLPARENT, L"CodSetup", L"Setup", style, CW_USEDEFAULT, CW_USEDEFAULT, 100, 100,
                                  nullptr, nullptr, instance_, this);
        if (!window_) return false;
        dpi_ = GetDpiForWindow(window_);
        controls();
        fonts();
        RECT size{ 0, 0, px(kWidth), px(kHeight) };
        AdjustWindowRectExForDpi(&size, style, FALSE, WS_EX_CONTROLPARENT, dpi_);
        MONITORINFO monitor{ sizeof monitor };
        GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTOPRIMARY), &monitor);
        const int width = size.right - size.left, height = size.bottom - size.top;
        SetWindowPos(window_, nullptr, (monitor.rcWork.left + monitor.rcWork.right - width) / 2,
                     (monitor.rcWork.top + monitor.rcWork.bottom - height) / 2, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
        chooseGame(wizard_.game(), given_);
        ShowWindow(window_, show);
        return true;
    }

    int loop() {
        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            if (IsDialogMessageW(window_, &message)) continue;
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        return int(message.wParam);
    }

    // Goes through every page of every game with made-up answers, and looks at
    // what a player would see: each control inside the window, clear of the
    // others, its text not cut off. Returns what is wrong.
    std::wstring selfTest() {
        std::wstring wrong;
        for (const Game& game : games()) {
            if (branded_ && &game != branded_) continue;
            chooseGame(game, {}, false);
            const auto look = [&](const wchar_t* where) {
                refresh();
                for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&message);
                const std::wstring found = layoutFault();
                if (!found.empty()) wrong += wide(game.key) + L", " + where + L": " + found + L"\n";
            };
            look(L"empty");
            for (const Wizard::Slot slot : { Wizard::Disc1, Wizard::Disc2, Wizard::Packages })
                if (wizard_.needs(slot))
                    wizard_.checked(slot, wizard_.choose(slot, L"D:\\x"), false, L"This is " + std::wstring(game.title) +
                        L", but a version this port does not support (default_mp.xex is 0123456789ab…). The original disc, unmodified, is needed.");
            look(L"refused discs");
            if (wizard_.next()) wrong += wide(game.key) + L": went on with refused discs\n";
            for (const Wizard::Slot slot : { Wizard::Disc1, Wizard::Disc2, Wizard::Packages })
                if (wizard_.needs(slot)) wizard_.checked(slot, wizard_.choose(slot, L"D:\\x"), true, L"Recognised.", 1);
            if (!wizard_.next()) wrong += wide(game.key) + L": did not go on with good discs\n";
            wizard_.setFolder({ false, L"This path is too long for the build tools: 40 characters at most. C:\\Games is a good place." });
            look(L"folder");
            wizard_.setFolder({ true, L"100 GB free." });
            if (!wizard_.next()) wrong += wide(game.key) + L": did not go on with a good folder\n";
            look(L"build");
            wizard_.start();
            update({ 0.4, L"Compiling the multiplayer and Zombies with title update 18", L"[00:00:00] a line" });
            showLog_ = true;
            look(L"building");
            wizard_.finished(Work::Failed);
            result_ = L"The title update in the folder is not the version this port needs. Update the game on your console and copy the folder again.";
            look(L"failed");
            wizard_.start();
            wizard_.finished(Work::Done);
            result_ = L"";
            for (const wchar_t* name : { L"Campaign", L"Multiplayer", L"Exo Zombies", L"Multiplayer with map packs" }) {
                Mode mode;
                mode.name = name;
                modes_.push_back(mode);
            }
            look(L"done");
            showLog_ = false;
        }
        return wrong;
    }

private:
    struct Check {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> stop;
        void end() {
            if (stop) *stop = true;
            if (thread.joinable()) thread.join();
        }
    };

    int px(int units) const { return MulDiv(units, int(dpi_), 96); }
    HWND item(int id) const { return GetDlgItem(window_, id); }
    static int slotId(int slot, int part) { return kSlot + slot * kPerSlot + part; }

    HWND add(int id, const wchar_t* type, const wchar_t* text, DWORD style, DWORD extended = 0) {
        return CreateWindowExW(extended, type, text, WS_CHILD | style, 0, 0, 0, 0, window_, HMENU(INT_PTR(id)), instance_, nullptr);
    }

    void controls() {
        constexpr DWORD tab = WS_TABSTOP;
        add(kGameLabel, L"STATIC", L"Game", 0);
        add(kGame, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | tab);
        for (const Game& game : games()) ComboBox_AddString(item(kGame), game.title);
        for (int slot = 0; slot < Wizard::Slots; ++slot) {
            add(slotId(slot, kLabel), L"STATIC", L"", SS_NOPREFIX | SS_ENDELLIPSIS);
            add(slotId(slot, kPath), L"EDIT", L"", ES_AUTOHSCROLL | tab, WS_EX_CLIENTEDGE);
            add(slotId(slot, kBrowse), L"BUTTON", L"Browse…", tab);
            add(slotId(slot, kStatus), L"STATIC", L"", SS_NOPREFIX);
        }
        add(kFolderText, L"STATIC",
            L"The game is built here from your disc, and played from here. Building takes about a quarter of an hour on a fast PC "
            L"and longer on a slower one, and can be stopped and continued.\r\n\r\nInstall folder", SS_NOPREFIX);
        add(kFolderPath, L"EDIT", L"", ES_AUTOHSCROLL | tab, WS_EX_CLIENTEDGE);
        add(kFolderBrowse, L"BUTTON", L"Browse…", tab);
        add(kFolderStatus, L"STATIC", L"", SS_NOPREFIX);
        add(kClean, L"BUTTON", L"Delete the build's own files when the game is ready (saves about 4 GB)", BS_AUTOCHECKBOX | tab);
        Button_SetCheck(item(kClean), given_.cleanAfter ? BST_CHECKED : BST_UNCHECKED);
        add(kStep, L"STATIC", L"", SS_NOPREFIX | SS_ENDELLIPSIS);
        add(kBar, PROGRESS_CLASSW, L"", PBS_SMOOTH);
        SendMessageW(item(kBar), PBM_SETRANGE32, 0, 1000);
        add(kPercent, L"STATIC", L"", SS_NOPREFIX | SS_ENDELLIPSIS);
        add(kResult, L"STATIC", L"", SS_NOPREFIX);
        add(kDetails, L"BUTTON", L"Show details", tab);
        add(kLog, L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | tab, WS_EX_CLIENTEDGE);
        SendMessageW(item(kLog), EM_SETLIMITTEXT, 4 << 20, 0);
        for (int i = 0; i < kModes; ++i) add(kPlay + i, L"BUTTON", L"", tab);
        add(kShortcut, L"BUTTON", L"Create desktop shortcuts", tab);
        add(kOpenFolder, L"BUTTON", L"Open the game's folder", tab);
        add(kBack, L"BUTTON", L"Back", tab);
        add(kNext, L"BUTTON", L"Next", tab | BS_DEFPUSHBUTTON);
        SHAutoComplete(item(slotId(Wizard::Disc1, kPath)), SHACF_FILESYSTEM);
        SHAutoComplete(item(slotId(Wizard::Disc2, kPath)), SHACF_FILESYSTEM);
    }

    void fonts() {
        const auto make = [&](int points, int weight) {
            return CreateFontW(-MulDiv(points, int(dpi_), 72), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        };
        for (const HFONT font : { font_, bold_, title_ }) if (font) DeleteObject(font);
        font_ = make(9, FW_NORMAL);
        bold_ = make(10, FW_SEMIBOLD);
        title_ = make(16, FW_SEMIBOLD);
        for (int id = kGame; id < kEnd; ++id)
            if (item(id)) SendMessageW(item(id), WM_SETFONT, WPARAM(id == kStep || (id >= kPlay && id < kPlay + kModes) ? bold_ : font_), TRUE);
    }

    void place(int id, int x, int y, int width, int height) {
        SetWindowPos(item(id), nullptr, px(x), px(y), px(width), px(height), SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
        ShowWindow(item(id), SW_SHOWNA);
        shown_[id] = true;
    }

    void text(int id, const std::wstring& text) {
        wchar_t now[1024];
        if (GetWindowTextW(item(id), now, 1024) < 1023 && text == now) return;     // no flicker
        SetWindowTextW(item(id), text.c_str());
        InvalidateRect(item(id), nullptr, TRUE);
    }

    // Puts on the window what the wizard says.
    void refresh() {
        std::fill(std::begin(shown_), std::end(shown_), false);
        constexpr int wide_ = kWidth - 2 * kMargin, browse = 90;
        const Game& game = wizard_.game();
        int y = kBand + 18;
        if (wizard_.page() == Page::Discs) {
            if (!branded_) {
                place(kGameLabel, kMargin, y + 4, 60, 18);
                place(kGame, kMargin + 66, y, wide_ - 66, 300);
                y += 42;
            }
            const wchar_t* const disc = game.installPackages.empty() ? L"Your disc image (.iso)" : L"Disc 1, the game disc (.iso)";
            const std::wstring packages = std::wstring(game.packagesHelp) + (game.packages == Extra::Required ? L" (needed)" : L" (optional)");
            const std::wstring labels[] = { disc, L"Disc 2, the install disc (.iso)", packages };
            for (int i = 0; i < Wizard::Slots; ++i) {
                const auto slot = Wizard::Slot(i);
                if (!wizard_.needs(slot)) continue;
                text(slotId(i, kLabel), labels[i]);
                place(slotId(i, kLabel), kMargin, y, wide_, 18);
                place(slotId(i, kPath), kMargin, y + 20, wide_ - browse - 8, 25);
                place(slotId(i, kBrowse), kMargin + wide_ - browse, y + 20, browse, 25);
                text(slotId(i, kStatus), wizard_.checking(slot) ? L"Checking…" : wizard_.message(slot));
                place(slotId(i, kStatus), kMargin, y + 49, wide_, 34);
                y += 96;
            }
        } else if (wizard_.page() == Page::Folder) {
            place(kFolderText, kMargin, y, wide_, 72);
            place(kFolderPath, kMargin, y + 74, wide_ - browse - 8, 25);
            place(kFolderBrowse, kMargin + wide_ - browse, y + 74, browse, 25);
            text(kFolderStatus, wizard_.folder().message);
            place(kFolderStatus, kMargin, y + 104, wide_, 34);
            place(kClean, kMargin, y + 150, wide_, 22);
        } else {
            build(y, wide_);
        }
        for (int id = kGame; id < kBack; ++id) if (!shown_[id] && item(id)) ShowWindow(item(id), SW_HIDE);

        const bool running = wizard_.work() == Work::Running, last = wizard_.page() == Page::Build;
        const int foot = kHeight - kFooter + 14;
        text(kBack, L"Back");
        text(kNext, !last ? L"Next" : running ? L"Stop" : wizard_.work() == Work::Done ? L"Update or repair"
                    : wizard_.work() == Work::Idle ? L"Build" : L"Try again");
        place(kBack, kWidth - kMargin - 246, foot, 96, 28);
        place(kNext, kWidth - kMargin - 142, foot, 142, 28);
        EnableWindow(item(kBack), wizard_.canBack());
        EnableWindow(item(kNext), last ? running || wizard_.work() == Work::Done || wizard_.canBuild() : wizard_.canNext());
        InvalidateRect(window_, nullptr, TRUE);
    }

    void build(int y, int width) {
        const Work work = wizard_.work();
        const bool done = work == Work::Done;
        std::wstring step = step_;
        if (work == Work::Idle) step = L"Everything is ready to build.";
        if (done) step = std::wstring(wizard_.game().title) + L" is ready.";
        if (work == Work::Failed) step = L"The setup did not finish.";
        if (work == Work::Cancelled) step = L"Stopped.";
        text(kStep, step);
        place(kStep, kMargin, y, width, 22);
        y += 28;
        if (!done) {
            place(kBar, kMargin, y, width - 60, 18);
            place(kPercent, kMargin + width - 50, y, 50, 18);
            SendMessageW(item(kBar), PBM_SETPOS, WPARAM(fraction_ * 1000), 0);
            text(kPercent, std::to_wstring(int(fraction_ * 100)) + L" %");
            y += 28;
        }
        std::wstring result = result_;
        if (work == Work::Idle)
            result = L"About a quarter of an hour on a fast PC, longer on a slower one. Windows asks once for permission if Microsoft's C++ Build Tools are not on this PC yet. "
                     L"You can go on using the PC, and stop and continue whenever you like.";
        if (work == Work::Running) result = L"You can go on using the PC. Closing this window stops the build; it continues from there next time.";
        text(kResult, result);
        place(kResult, kMargin, y, width, 50);
        y += 56;
        if (done) {
            const int count = std::min<int>(kModes, int(modes_.size()));
            constexpr int gap = 10;
            const int each = (width - gap) / 2;
            for (int i = 0; i < count; ++i) {
                text(kPlay + i, L"Play " + modes_[size_t(i)].name);
                place(kPlay + i, kMargin + (i % 2) * (each + gap), y + (i / 2) * 44, each, 36);
            }
            y += (count + 1) / 2 * 44 + 6;
            place(kShortcut, kMargin, y, each, 28);
            place(kOpenFolder, kMargin + each + gap, y, each, 28);
            y += 38;
        }
        if (work == Work::Idle) return;
        text(kDetails, showLog_ ? L"Hide details" : L"Show details");
        place(kDetails, kMargin, y, 110, 26);
        y += 32;
        const int room = kHeight - kFooter - 8 - y;
        if (showLog_ && room > 40) place(kLog, kMargin, y, width, room);
    }

    std::wstring layoutFault() const {
        std::vector<std::pair<int, RECT>> seen;
        RECT client;
        GetClientRect(window_, &client);
        for (int id = kGame; id < kEnd; ++id) {
            if (!shown_[id]) continue;
            RECT at;
            GetWindowRect(item(id), &at);
            MapWindowPoints(nullptr, window_, reinterpret_cast<POINT*>(&at), 2);
            const std::wstring name = L"control " + std::to_wstring(id);
            if (at.left < 0 || at.top < px(kBand) || at.right > client.right || at.bottom > client.bottom) return name + L" is outside the window";
            for (const auto& [other, there] : seen) {
                RECT both;
                if (IntersectRect(&both, &at, &there)) return name + L" lies over control " + std::to_wstring(other);
            }
            seen.emplace_back(id, at);
            wchar_t type[32] = L"", text[1024] = L"";
            GetClassNameW(item(id), type, 32);
            GetWindowTextW(item(id), text, 1024);
            if (_wcsicmp(type, L"Static") && _wcsicmp(type, L"Button")) continue;
            const HDC dc = GetDC(item(id));
            const HGDIOBJ before = SelectObject(dc, HFONT(SendMessageW(item(id), WM_GETFONT, 0, 0)));
            const bool button = !_wcsicmp(type, L"Button");
            const bool single = button || at.bottom - at.top < px(30);
            RECT needed{ 0, 0, at.right - at.left, 0 };
            DrawTextW(dc, text, -1, &needed, DT_CALCRECT | DT_NOPREFIX | (single ? DT_SINGLELINE : DT_WORDBREAK));
            SelectObject(dc, before);
            ReleaseDC(item(id), dc);
            if (needed.right > at.right - at.left - (button ? px(8) : 0) || needed.bottom > at.bottom - at.top) return name + L" cuts off \"" + text + L"\"";
        }
        return {};
    }

    void paint() {
        PAINTSTRUCT paint;
        const HDC dc = BeginPaint(window_, &paint);
        RECT client;
        GetClientRect(window_, &client);
        RECT band{ 0, 0, client.right, px(kBand) };
        FillRect(dc, &band, bandBrush_);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        RECT line{ px(kMargin), px(12), client.right - px(kMargin), px(44) };
        const HGDIOBJ before = SelectObject(dc, title_);
        DrawTextW(dc, wizard_.game().title, -1, &line, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        static const wchar_t* const steps[] = { L"Step 1 of 3: your disc", L"Step 2 of 3: where to install", L"Step 3 of 3: build and play" };
        const std::wstring under = std::wstring(L"Windows setup  ·  ") + steps[int(wizard_.page())];
        SelectObject(dc, font_);
        line = { px(kMargin), px(44), client.right - px(kMargin), px(66) };
        DrawTextW(dc, under.c_str(), -1, &line, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        RECT foot{ 0, client.bottom - px(kFooter), client.right, client.bottom };
        FillRect(dc, &foot, GetSysColorBrush(COLOR_BTNFACE));
        SelectObject(dc, before);
        EndPaint(window_, &paint);
    }

    // ---- what the player does ------------------------------------------------------

    fs::path memory(const Game& game) const {
        PWSTR path = nullptr;
        fs::path file;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path))) file = fs::path(path) / L"cod-setup" / (wide(game.key) + L".txt");
        CoTaskMemFree(path);
        return file;
    }

    void chooseGame(const Game& game, const Choices& given, bool remember = true) {
        for (Check& check : checks_) check.end();
        wizard_.setGame(game);
        modes_.clear();
        step_ = result_ = L"";
        fraction_ = 0;
        SetWindowTextW(item(kLog), L"");
        if (bandBrush_) DeleteObject(bandBrush_);
        bandBrush_ = CreateSolidBrush(RGB(game.colour >> 16 & 255, game.colour >> 8 & 255, game.colour & 255));
        SetWindowTextW(window_, (std::wstring(game.title) + L" setup" + (*kTag ? L" " + wide(kTag) : L"")).c_str());
        ComboBox_SetCurSel(item(kGame), int(&game - games().data()));

        std::array<std::wstring, 4> last;
        if (remember) {
            std::ifstream file(memory(game), std::ios::binary);
            for (std::wstring& each : last) {
                std::string line;
                std::getline(file, line);
                each = wide(line);
            }
        }
        const std::wstring paths[] = { given.disc.empty() ? last[0] : given.disc.wstring(), given.installDisc.empty() ? last[1] : given.installDisc.wstring(),
                                       given.packages.empty() ? last[2] : given.packages.wstring() };
        const std::wstring folder = given.folder.empty() || given.folder == defaultFolder(game) ? last[3].empty() ? defaultFolder(game) : last[3]
                                                                                                : given.folder.wstring();
        quiet_ = true;
        for (int i = 0; i < Wizard::Slots; ++i) SetWindowTextW(item(slotId(i, kPath)), wizard_.needs(Wizard::Slot(i)) ? paths[i].c_str() : L"");
        SetWindowTextW(item(kFolderPath), folder.c_str());
        quiet_ = false;
        if (remember) {
            for (int i = 0; i < Wizard::Slots; ++i) if (wizard_.needs(Wizard::Slot(i))) checkSlot(Wizard::Slot(i));
            checkInstallFolder();
            modes_ = wizard_.folder().good ? modesIn(choices().play()) : std::vector<Mode>{};
            if (!modes_.empty()) { result_ = versionText(); wizard_.alreadyBuilt(); }
        }
        refresh();
    }

    std::wstring versionText() const {
        const std::wstring have = installedVersion(choices().folder);
        if (have.empty()) return L"";
        if (*kTag && have != wide(kTag)) return L"Installed: " + have + L". This setup has " + wide(kTag) + L": press Update or repair to get it. Your saves stay.";
        return L"Installed: " + have + L".";
    }

    std::wstring typed(int id) const {
        std::wstring text(32768, L'\0');
        text.resize(size_t(GetWindowTextW(item(id), text.data(), int(text.size()))));
        while (!text.empty() && (text.back() == L' ' || text.back() == L'"')) text.pop_back();
        text.erase(0, text.find_first_not_of(L" \""));      // Explorer's "Copy as path" quotes it
        return text;
    }

    Choices choices() const {
        Choices choices;
        choices.game = &wizard_.game();
        choices.disc = wizard_.path(Wizard::Disc1);
        choices.installDisc = wizard_.path(Wizard::Disc2);
        choices.packages = wizard_.path(Wizard::Packages);
        std::wstring folder = typed(kFolderPath);
        while (folder.size() > 3 && folder.back() == L'\\') folder.pop_back();
        choices.folder = folder;
        choices.archive = given_.archive;
        choices.cleanAfter = Button_GetCheck(item(kClean)) == BST_CHECKED;
        return choices;
    }

    void checkSlot(Wizard::Slot slot) {
        const std::wstring path = typed(slotId(slot, kPath));
        Check& check = checks_[slot];
        check.end();
        const int ticket = wizard_.choose(slot, path);
        if (!ticket) return;
        check.stop = std::make_shared<std::atomic<bool>>(false);
        check.thread = std::thread([window = window_, &game = wizard_.game(), slot, ticket, path, stop = check.stop] {
            auto answer = std::make_unique<Checked>(Checked{ slot, ticket, false, L"", 0 });
            if (slot == Wizard::Packages) {
                const PackagesResult result = checkPackages(game, path);
                answer->good = result.good;
                answer->message = result.message;
            } else {
                const DiscResult result = checkDisc(game, slot == Wizard::Disc2 ? 2 : 1, path, [&](double) { return !*stop; });
                if (result.verdict == DiscVerdict::Cancelled) return;
                answer->good = result.verdict == DiscVerdict::Good;
                answer->message = result.message;
                answer->bytes = result.bytes;
            }
            if (PostMessageW(window, WM_CHECKED, 0, LPARAM(answer.get()))) answer.release();
        });
    }

    void checkInstallFolder() {
        wizard_.setFolder(checkFolder(wizard_.game(), choices().folder.wstring(), wizard_.discBytes()));
    }

    void browse(int edit, bool folder) {
        IFileOpenDialog* dialog = nullptr;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return;
        DWORD options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
        const COMDLG_FILTERSPEC kinds[] = { { L"Disc images (*.iso)", L"*.iso" }, { L"All files", L"*.*" } };
        if (!folder) dialog->SetFileTypes(2, kinds);
        IShellItem* chosen = nullptr;
        if (SUCCEEDED(dialog->Show(window_)) && SUCCEEDED(dialog->GetResult(&chosen))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(chosen->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                std::wstring text = path;
                // A folder that has other things in it gets one of its own for the game.
                std::error_code error;
                if (edit == kFolderPath && fs::exists(text, error) && !fs::is_empty(text, error) && !fs::exists(fs::path(text) / kFolderMark, error))
                    text = (fs::path(text) / wide(wizard_.game().key)).wstring();
                SetWindowTextW(item(edit), text.c_str());
            }
            CoTaskMemFree(path);
            chosen->Release();
        }
        dialog->Release();
    }

    void startBuild() {
        checkInstallFolder();
        if (!wizard_.start()) { refresh(); return; }
        const Choices chosen = choices();
        const fs::path file = memory(wizard_.game());
        std::error_code ignored;
        fs::create_directories(file.parent_path(), ignored);
        std::ofstream(file, std::ios::binary | std::ios::trunc) << utf8(chosen.disc.wstring()) << "\n" << utf8(chosen.installDisc.wstring()) << "\n"
                                                                << utf8(chosen.packages.wstring()) << "\n" << utf8(chosen.folder.wstring()) << "\n";
        SetWindowTextW(item(kLog), L"");
        fraction_ = 0;
        step_ = L"Starting";
        result_.clear();
        modes_.clear();
        cancelBuild_ = false;
        if (building_.joinable()) building_.join();
        building_ = std::thread([this, chosen] {
            const Outcome outcome = setup::build(chosen, [this](const Update& update) {
                auto copy = std::make_unique<Update>(update);
                if (PostMessageW(window_, WM_UPDATE, 0, LPARAM(copy.get()))) copy.release();
            }, cancelBuild_);
            auto copy = std::make_unique<Outcome>(outcome);
            if (PostMessageW(window_, WM_OUTCOME, 0, LPARAM(copy.get()))) copy.release();
        });
        refresh();
    }

    void update(const Update& update) {
        fraction_ = std::max(fraction_, update.fraction);
        step_ = update.step;
        if (!update.line.empty()) {
            std::wstring line = update.line + L"\n";
            for (size_t at = 0; (at = line.find(L'\n', at)) != line.npos; at += 2)
                if (!at || line[at - 1] != L'\r') line.insert(at, 1, L'\r'); else --at;
            const HWND log = item(kLog);
            const int end = GetWindowTextLengthW(log);
            Edit_SetSel(log, end, end);
            Edit_ReplaceSel(log, line.c_str());
        }
        if (wizard_.work() != Work::Running) return;
        text(kStep, step_);
        text(kPercent, std::to_wstring(int(fraction_ * 100)) + L" %");
        SendMessageW(item(kBar), PBM_SETPOS, WPARAM(fraction_ * 1000), 0);
        taskbar(TBPF_NORMAL);
    }

    void taskbar(TBPFLAG state) {
        if (!taskbar_ && FAILED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&taskbar_)))) return;
        taskbar_->SetProgressState(window_, state);
        if (state == TBPF_NORMAL) taskbar_->SetProgressValue(window_, ULONGLONG(fraction_ * 1000), 1000);
    }

    void finished(const Outcome& outcome) {
        if (building_.joinable()) building_.join();
        wizard_.finished(outcome.work);
        result_ = outcome.message;
        if (outcome.work == Work::Done) {
            modes_ = modesIn(choices().play());
            result_ = versionText();
        }
        taskbar(outcome.work == Work::Failed ? TBPF_ERROR : TBPF_NOPROGRESS);
        FLASHWINFO flash{ sizeof flash, window_, FLASHW_ALL | FLASHW_TIMERNOFG, 3, 0 };
        FlashWindowEx(&flash);
        if (closing_) { DestroyWindow(window_); return; }
        refresh();
    }

    void stopBuild() {
        cancelBuild_ = true;
        text(kResult, L"Stopping…");
        EnableWindow(item(kNext), FALSE);
    }

    void pressed(int id) {
        const int slot = (id - kSlot) / kPerSlot;
        if (id >= kSlot && id < kFolderText && (id - kSlot) % kPerSlot == kBrowse) { browse(slotId(slot, kPath), slot == Wizard::Packages); return; }
        if (id >= kPlay && id < kPlay + kModes && wizard_.canPlay() && size_t(id - kPlay) < modes_.size()) {
            const std::wstring problem = play(modes_[size_t(id - kPlay)]);
            if (!problem.empty()) MessageBoxW(window_, problem.c_str(), wizard_.game().title, MB_ICONERROR);
            return;
        }
        switch (id) {
        case kFolderBrowse: browse(kFolderPath, true); break;
        case kDetails: showLog_ = !showLog_; refresh(); break;
        case kOpenFolder: ShellExecuteW(window_, L"open", choices().play().c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
        case kShortcut: {
            result_.clear();
            for (const Mode& mode : modes_)
                if (result_.empty()) result_ = makeShortcut(wizard_.game(), mode, desktopFolder());
            if (result_.empty()) result_ = L"The shortcuts are on your desktop.";
            refresh();
            break;
        }
        case kBack:
            if (wizard_.back()) { refresh(); SetFocus(window_); }
            break;
        case kNext:
            if (wizard_.work() == Work::Running) { stopBuild(); break; }
            if (wizard_.page() == Page::Build) {
                if (wizard_.canBuild()) { startBuild(); break; }
                // A game built earlier whose disc image is no longer there.
                while (wizard_.back()) {}
                refresh();
                break;
            }
            if (wizard_.page() == Page::Discs) checkInstallFolder();
            if (wizard_.next()) { refresh(); SetFocus(window_); }
            break;
        }
    }

    LRESULT handle(UINT message, WPARAM wide, LPARAM lng) {
        switch (message) {
        case WM_COMMAND: {
            const int id = LOWORD(wide), what = HIWORD(wide);
            if (what == EN_CHANGE && !quiet_) {
                // Looked at when the typing pauses.
                if (id == kFolderPath) SetTimer(window_, kFolderTimer, 300, nullptr);
                else if (id >= kSlot && id < kFolderText) SetTimer(window_, kTypingTimer + UINT_PTR((id - kSlot) / kPerSlot), 300, nullptr);
            } else if (id == kGame && what == CBN_SELCHANGE) {
                const int chosen = ComboBox_GetCurSel(item(kGame));
                if (chosen >= 0) chooseGame(games()[size_t(chosen)], {});
            } else if (id == IDOK) {
                // Enter goes on, but does not start or stop a build by itself.
                if (wizard_.page() != Page::Build && wizard_.canNext()) pressed(kNext);
            } else if (id == IDCANCEL) {
                SendMessageW(window_, WM_CLOSE, 0, 0);          // Escape
            } else if (what == BN_CLICKED && lng) {
                pressed(id);
            }
            return 0;
        }
        case WM_TIMER:
            KillTimer(window_, wide);
            if (wide == kFolderTimer) checkInstallFolder(); else checkSlot(Wizard::Slot(wide - kTypingTimer));
            refresh();
            return 0;
        case WM_CHECKED: {
            const std::unique_ptr<Checked> answer(reinterpret_cast<Checked*>(lng));
            if (wizard_.checked(answer->slot, answer->ticket, answer->good, answer->message, answer->bytes)) refresh();
            return 0;
        }
        case WM_UPDATE: update(*std::unique_ptr<Update>(reinterpret_cast<Update*>(lng))); return 0;
        case WM_OUTCOME: finished(*std::unique_ptr<Outcome>(reinterpret_cast<Outcome*>(lng))); return 0;
        case WM_CTLCOLORSTATIC: {
            const int id = GetDlgCtrlID(HWND(lng));
            COLORREF colour = GetSysColor(COLOR_WINDOWTEXT);
            if (id >= kSlot && id < kFolderText && (id - kSlot) % kPerSlot == kStatus) {
                const auto slot = Wizard::Slot((id - kSlot) / kPerSlot);
                colour = wizard_.checking(slot) ? kQuiet : wizard_.good(slot) ? kGood : kBad;
            }
            if (id == kFolderStatus) colour = wizard_.folder().good ? kGood : kBad;
            if (id == kResult) colour = wizard_.work() == Work::Failed ? kBad : kQuiet;
            SetTextColor(HDC(wide), colour);
            SetBkColor(HDC(wide), GetSysColor(COLOR_WINDOW));
            return LRESULT(GetSysColorBrush(COLOR_WINDOW));
        }
        case WM_SETFOCUS: SetFocus(GetNextDlgTabItem(window_, nullptr, FALSE)); return 0;
        case WM_PAINT: paint(); return 0;
        case WM_DPICHANGED: {
            dpi_ = HIWORD(wide);
            const RECT& to = *reinterpret_cast<const RECT*>(lng);
            SetWindowPos(window_, nullptr, to.left, to.top, to.right - to.left, to.bottom - to.top, SWP_NOZORDER | SWP_NOACTIVATE);
            fonts();
            refresh();
            return 0;
        }
        case WM_QUERYENDSESSION: return TRUE;
        case WM_CLOSE:
            if (wizard_.work() == Work::Running) {
                if (MessageBoxW(window_, L"The game is still being built. Stop and close? What is done is kept, and the build continues from there next time.",
                                wizard_.game().title, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return 0;
                if (wizard_.work() == Work::Running) {          // it may have finished behind the question
                    closing_ = true;
                    stopBuild();
                    return 0;
                }
            }
            DestroyWindow(window_);
            return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        }
        return DefWindowProcW(window_, message, wide, lng);
    }

    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wide, LPARAM lng) {
        if (message == WM_NCCREATE) {
            auto* self = static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(lng)->lpCreateParams);
            self->window_ = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, LONG_PTR(self));
        }
        auto* self = reinterpret_cast<Window*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        return self ? self->handle(message, wide, lng) : DefWindowProcW(window, message, wide, lng);
    }

    HINSTANCE instance_;
    const Game* branded_;
    Choices given_;
    Wizard wizard_;
    HWND window_ = nullptr;
    UINT dpi_ = 96;
    HFONT font_ = nullptr, bold_ = nullptr, title_ = nullptr;
    HBRUSH bandBrush_ = nullptr;
    ITaskbarList3* taskbar_ = nullptr;
    bool shown_[kEnd] = {};
    bool quiet_ = false, showLog_ = false, closing_ = false;
    std::wstring step_, result_;
    double fraction_ = 0;
    std::vector<Mode> modes_;
    std::array<Check, Wizard::Slots> checks_;
    std::thread building_;
    std::atomic<bool> cancelBuild_{ false };
};

// ---- without a window ------------------------------------------------------------------

// A program of the window kind has no console of its own: it writes to the
// pipe or file it was given, else to the console it was started from.
void print(const std::wstring& text) {
    static const HANDLE out = [] {
        const HANDLE given = GetStdHandle(STD_OUTPUT_HANDLE);
        if (given && given != INVALID_HANDLE_VALUE) return given;
        if (!AttachConsole(ATTACH_PARENT_PROCESS)) return HANDLE(nullptr);
        return CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    }();
    if (!out) return;
    DWORD mode = 0, wrote = 0;
    if (GetConsoleMode(out, &mode)) {
        WriteConsoleW(out, text.data(), DWORD(text.size()), &wrote, nullptr);
    } else {
        const std::string bytes = utf8(text);
        WriteFile(out, bytes.data(), DWORD(bytes.size()), &wrote, nullptr);
    }
}

std::atomic<bool> interrupted{ false };

int headless(const Options& options) {
    const Choices& choices = options.choices;
    const Game& game = *choices.game;
    bool good = true;
    const auto say = [&](const wchar_t* what, bool fine, const std::wstring& message) {
        print((std::wstring(what) + std::wstring(19, L' ')).substr(0, 19) + (fine ? L"ok: " : L"error: ") + message + L"\n");
        good &= fine;
    };
    print(std::wstring(game.title) + L"\n");
    const DiscResult disc = checkDisc(game, 1, choices.disc);
    say(L"disc image", disc.verdict == DiscVerdict::Good, disc.message);
    if (!game.installPackages.empty()) {
        if (choices.installDisc.empty()) say(L"install disc", false, L"This game has two discs. Give disc 2 with --install-iso.");
        else {
            const DiscResult second = checkDisc(game, 2, choices.installDisc);
            say(L"install disc", second.verdict == DiscVerdict::Good, second.message);
        }
    } else if (!choices.installDisc.empty()) say(L"install disc", false, L"This game has one disc.");
    if (!choices.packages.empty()) {
        const PackagesResult packages = checkPackages(game, choices.packages);
        say(L"update, map packs", packages.good, packages.message);
    } else if (game.packages == Extra::Required) say(L"update, map packs", false, L"This game needs its title update. Give the folder with --dlc.");
    const FolderResult folder = checkFolder(game, choices.folder.wstring(), disc.bytes);
    say(L"install folder", folder.good, folder.message);
    if (!good) return 1;
    if (options.mode == Options::Mode::DryRun) print(L"\nwould run: " + setupCommand(choices, powershellPath()) + L"\n");
    if (options.mode != Options::Mode::Build) return 0;

    SetConsoleCtrlHandler([](DWORD) -> BOOL { interrupted = true; return TRUE; }, TRUE);
    int percent = -1;
    const Outcome outcome = setup::build(choices, [&](const Update& update) {
        const int now = int(update.fraction * 100);
        if (update.line.empty() && now == percent) return;
        percent = now;
        print(L"[" + std::to_wstring(now) + L" %] " + (update.line.empty() ? update.step : update.line) + L"\n");
    }, interrupted);
    if (outcome.work != Work::Done) { print(L"error: " + outcome.message + L"\n"); return 2; }
    for (const Mode& mode : modesIn(choices.play())) print(L"ready: " + mode.launcher.wstring() + L"\n");
    return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    // Only Windows' own copies of the libraries, whatever lies beside a
    // program that was started from a downloads folder.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    wchar_t self[32768] = L"";
    GetModuleFileNameW(nullptr, self, 32768);
    const Game* branded = *SETUP_GAME ? gameNamed(SETUP_GAME) : gameOfFileName(self);

    int count = 0;
    LPWSTR* const given = CommandLineToArgvW(GetCommandLineW(), &count);
    Options options = readArguments({ given + (count > 0), given + count }, branded);
    // setup.ps1 runs in the source's folder, not in this one.
    for (fs::path* path : { &options.choices.disc, &options.choices.installDisc, &options.choices.packages, &options.choices.folder, &options.choices.archive })
        if (std::error_code ignored; !path->empty()) *path = fs::absolute(*path, ignored);
    LocalFree(given);
    using Mode = Options::Mode;
    if (!options.error.empty()) { print(L"error: " + options.error + L"\nRun with --help for the arguments.\n"); return 1; }
    if (options.mode == Mode::Help) { print(kUsage); return 0; }
    if (options.mode == Mode::Version) {
        print((branded ? std::wstring(branded->title) : L"Call of Duty ports") + L" setup " + (*kTag ? wide(kTag) : L"(newest release)") + L"\n");
        return 0;
    }
    if (options.mode == Mode::Check || options.mode == Mode::DryRun || options.mode == Mode::Build) return headless(options);

    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return 1;
    const INITCOMMONCONTROLSEX common{ sizeof common, ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS };
    InitCommonControlsEx(&common);
    int code = 1;
    {
        Window window(instance, branded, options.choices);
        if (!window.create(options.mode == Mode::SelfTest ? SW_HIDE : show)) {
            print(L"error: the window could not be made\n");
        } else if (options.mode == Mode::SelfTest) {
            const std::wstring wrong = window.selfTest();
            print(wrong.empty() ? L"self-test: every page is all right\n" : wrong);
            code = wrong.empty() ? 0 : 1;
        } else {
            code = window.loop();
        }
    }
    CoUninitialize();
    return code;
}
