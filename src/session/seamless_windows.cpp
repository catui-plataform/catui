// Seamless on Windows, for PC games. The game keeps a real borderless window right below CATui's
// and has focus, so it reads input by itself and nothing is injected. CATui stays on top, lets
// clicks through and shows the game with Windows.Graphics.Capture, without leaving the GPU
// (GpuImage). Capturing and composing a second fullscreen window is expensive, so it's only done
// while CATui has something to draw over the game. Otherwise the game's window is on top
// (show_alone) and CATui stays right below it. When the dock opens, CATui takes focus and the game
// is suspended. All processes belong to a job object, so the session ends with the last one and
// none of them outlives CATui.
// What a program asks before its game (a message, a launcher) is answered out of the screen, while the
// loading card stays (Behind). Only what we can't answer is shown: its own window, in the middle of CATui.
// `keep` runs in its own thread, since calls on the game's window can block until the game
// responds. It finds, places and closes the window. `arrange` moves CATui's window and always runs
// on the main thread.
#ifdef _WIN32
#undef NTDDI_VERSION
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00  // Windows 10
#define NTDDI_VERSION 0x0A000006
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dwmapi.h>
#include <SDL3/SDL.h>
#include <objbase.h>
#include <d3d11_4.h>
#include <dxgi1_2.h>
#include <roapi.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <uiautomationclient.h>
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winstring.h>
#include <wrl/client.h>

#include <fstream>
#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

#include "core/platform.hpp"
#include "session/session.hpp"

namespace catui {
namespace {

using Microsoft::WRL::ComPtr;
using Handle = std::shared_ptr<void>;
Handle held(HANDLE h) { return Handle(h, [](HANDLE one) { if (one) CloseHandle(one); }); }

std::vector<int> processes_in(HANDLE job) {
    constexpr size_t kMost = 256;
    alignas(JOBOBJECT_BASIC_PROCESS_ID_LIST) uint8_t room[sizeof(JOBOBJECT_BASIC_PROCESS_ID_LIST) + kMost * sizeof(ULONG_PTR)] = {};
    auto* list = reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST*>(room);
    if (!QueryInformationJobObject(job, JobObjectBasicProcessIdList, list, sizeof room, nullptr) && GetLastError() != ERROR_MORE_DATA) return {};
    std::vector<int> out;
    for (DWORD i = 0; i < list->NumberOfProcessIdsInList; ++i) out.push_back(int(list->ProcessIdList[i]));
    return out;
}

int process_of(HWND w) {
    DWORD pid = 0;
    if (w) GetWindowThreadProcessId(w, &pid);
    return int(pid);
}
bool has(const std::vector<int>& all, int one) { return std::find(all.begin(), all.end(), one) != all.end(); }

std::wstring class_of(HWND w) {
    wchar_t kind[128] = {};
    GetClassNameW(w, kind, 128);
    return kind;
}
bool is_dialog(HWND w) { return class_of(w) == L"#32770"; }  // Includes message boxes.

RECT place_of(HWND w) {  // Not minimized.
    RECT r{};
    WINDOWPLACEMENT at_rest{};
    at_rest.length = sizeof at_rest;
    if (!IsIconic(w)) GetWindowRect(w, &r);
    else if (GetWindowPlacement(w, &at_rest)) r = at_rest.rcNormalPosition;
    return r;
}
// Client area on the screen.
bool inside_of(HWND w, RECT& r) {
    POINT corner{};
    if (!w || !GetClientRect(w, &r) || !ClientToScreen(w, &corner)) return false;
    return OffsetRect(&r, corner.x, corner.y);
}
// The same of CATui, without the line it has out of the monitor in full screen (share_monitor).
bool inside_of_ours(HWND ours, RECT& r) {
    MONITORINFO on{};
    on.cbSize = sizeof on;
    if (!inside_of(ours, r)) return false;
    if (GetMonitorInfoW(MonitorFromWindow(ours, MONITOR_DEFAULTTONEAREST), &on) && r.left == on.rcMonitor.left && r.right == on.rcMonitor.right && r.bottom == on.rcMonitor.bottom) r.top = std::max(r.top, on.rcMonitor.top);
    return true;
}

// A launcher is smaller than us and made with a toolkit for forms.
bool is_small(HWND w, HWND ours) {
    RECT to{};
    const RECT r = place_of(w);
    return inside_of_ours(ours, to) && r.right - r.left < to.right - to.left && r.bottom - r.top < to.bottom - to.top;
}
bool has_forms(HWND w) {
    const std::wstring kind = class_of(w);
    const auto begins = [&](const wchar_t* with) { return kind.rfind(with, 0) == 0; };
    // XNA games use Windows Forms too, but without any control.
    if (begins(L"HwndWrapper[") || (begins(L"WindowsForms10.") && GetWindow(w, GW_CHILD))) return true;
    // Games are made with these too, but they can be resized.
    return !(GetWindowLongW(w, GWL_STYLE) & WS_THICKFRAME) &&
           (begins(L"Chrome_WidgetWin_") || (begins(L"Qt") && kind.find(L"QWindow") != std::wstring::npos) || FindWindowExW(w, nullptr, L"Button", nullptr));
}

struct Found {
    HWND game = nullptr;  // Largest one.
    HWND asks = nullptr;  // Topmost dialog, or launcher while there is no game.
};
// Decided once for each window, since we change the style and size of games.
struct Seen {
    enum { Waits, Game, Launcher } is;
    ULONGLONG since;
};
Found windows_of(const std::vector<int>& processes, HWND ours, std::map<HWND, Seen>& windows) {
    // Launchers may add their controls after they are visible.
    static constexpr ULONGLONG kDecide = 300;
    struct Look { const std::vector<int>& of; HWND ours; std::map<HWND, Seen>& windows; HWND game, dialog, launcher; int64_t area; } look{processes, ours, windows, nullptr, nullptr, nullptr, 0};
    EnumWindows([](HWND w, LPARAM at) -> BOOL {
        Look& l = *reinterpret_cast<Look*>(at);
        if (!IsWindowVisible(w) || !has(l.of, process_of(w))) return TRUE;
        const RECT r = place_of(w);
        const int64_t wide = r.right - r.left, high = r.bottom - r.top;
        if (wide < 64 || high < 64) return TRUE;
        if (is_dialog(w)) {
            if (!l.dialog) l.dialog = w;
            return TRUE;
        }
        // Splash screens are tool windows.
        if (GetWindow(w, GW_OWNER) || (GetWindowLongW(w, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) || class_of(w) == L"ConsoleWindowClass") return TRUE;
        const ULONGLONG now = GetTickCount64();
        Seen& seen = l.windows.try_emplace(w, Seen{Seen::Waits, now}).first->second;
        if (seen.is == Seen::Waits) {
            if (!is_small(w, l.ours)) seen.is = Seen::Game;
            else if (has_forms(w)) seen.is = Seen::Launcher;
            else if (now - seen.since >= kDecide) seen.is = Seen::Game;
        }
        if (seen.is == Seen::Launcher) {
            if (!l.launcher) l.launcher = w;
        } else if (seen.is == Seen::Game && wide * high > l.area) l.game = w, l.area = wide * high;
        return TRUE;
    }, LPARAM(&look));
    for (auto it = windows.begin(); it != windows.end();) it = IsWindow(it->first) ? std::next(it) : windows.erase(it);
    return {look.game, look.dialog ? look.dialog : look.game ? nullptr : look.launcher};
}

std::string utf8(const std::wstring& text) {
    std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), int(out.size()), nullptr, nullptr);
    return out;
}
std::wstring text_of(HWND w) {
    wchar_t text[2048] = {};
    DWORD_PTR got = 0;
    SendMessageTimeoutW(w, WM_GETTEXT, 2048, LPARAM(text), SMTO_ABORTIFHUNG, 100, &got);
    return text;
}

struct Shared {  // Shared by the session, the keeper thread and calls queued for the main thread.
    Handle job;
    std::atomic<HWND> window{nullptr};
    std::atomic<HWND> asks{nullptr};  // Dialog or launcher shown over CATui, see Found.
    std::atomic<HWND> behind{nullptr};  // The same, being answered out of the screen.
    std::mutex lock;
    std::string said;  // Last message closed that way, the reason if the game ends.
    std::atomic<bool> ready{false}, playing{false}, paused{false}, closing{false}, over{false};
    // False if the player switched to another program. We must not steal focus then.
    std::atomic<bool> in_front{true};
    bool fusion = false;  // See is_fusion. Set before the keeper starts.
    std::atomic<bool> leaving{false};  // The game was asked to leave full screen and hasn't yet, its picture is no good.
    std::atomic<bool> framed{false};  // The game doesn't let go of its title bar, see Placed::insists.
    std::atomic<bool> fixed{false};  // The game is at its own size, smaller than CATui, see Placed::own.
    std::array<float, 4> picture{};  // Desktop::left, top, right, bottom. Uses the lock.
    std::atomic<bool> took{false};  // The game went full screen where CATui already is, see shows_itself.
    std::atomic<bool> alone{false};  // The game's window is above ours, and nothing is captured.
    // See Launch. Set before the keeper starts.
    std::wstring within;
    bool through = false;
    int turn = 0;  // Of g_launches.
    ULONGLONG since = 0;  // When the game was launched (FILETIME).
    std::atomic<bool> arrived{false};  // A process of the game was seen.
    std::atomic<bool> steam_asks{false};  // Steam has a window of its own open before the game.
};
using SharedPtr = std::shared_ptr<Shared>;

struct Answer {  // Shared with the thread that looks for it.
    std::atomic<ULONGLONG> pressed{0};  // When.
    std::atomic<bool> unsure{false};    // Only the player can answer.
};

// Text of a button: without the mark of its key, spaces or signs around it, in lower case.
bool named(std::wstring text, std::initializer_list<const wchar_t*> names) {
    text.erase(std::remove(text.begin(), text.end(), L'&'), text.end());
    while (!text.empty() && !IsCharAlphaNumericW(text.front())) text.erase(text.begin());
    while (!text.empty() && !IsCharAlphaNumericW(text.back())) text.pop_back();
    CharLowerBuffW(text.data(), DWORD(text.size()));
    return std::any_of(names.begin(), names.end(), [&](const wchar_t* n) { return text == n; });
}

// Answers a message if there is only one thing to answer, or if it's the warning of Unreal games about
// old drivers, which offers to open the page of the vendor: no. It's recognized by the address, since the
// text is translated. A real choice is for the player, it can be about their saves.
void answer_dialog(HWND w, Answer& to, Shared& s) {
    std::wstring text;
    for (const wchar_t* kind : {L"Static", L"Edit"})
        for (HWND one = nullptr; (one = FindWindowExW(w, one, kind, nullptr));) text += text_of(one) + L" ";
    std::wstring line = text_of(w) + L": " + text;
    std::replace_if(line.begin(), line.end(), [](wchar_t c) { return c == L'\n' || c == L'\r'; }, L' ');
    std::vector<HWND> buttons;
    EnumChildWindows(w, [](HWND one, LPARAM at) -> BOOL {
        const LONG kind = GetWindowLongW(one, GWL_STYLE) & BS_TYPEMASK;
        if (class_of(one) == L"Button" && IsWindowVisible(one) && IsWindowEnabled(one) && (kind == BS_PUSHBUTTON || kind == BS_DEFPUSHBUTTON)) reinterpret_cast<std::vector<HWND>*>(at)->push_back(one);
        return TRUE;
    }, LPARAM(&buttons));
    // Message box of Windows, or the one of Unreal with its own ids.
    constexpr int kUnrealYes = 1003, kUnrealNo = 1004;
    HWND button = nullptr;
    if (text.find(L"http") != std::wstring::npos && (text.find(L"amd.com/") != std::wstring::npos || text.find(L"nvidia.com/") != std::wstring::npos || text.find(L"intel.com/") != std::wstring::npos))
        button = GetDlgItem(w, IDYES) ? GetDlgItem(w, IDNO) : GetDlgItem(w, kUnrealYes) ? GetDlgItem(w, kUnrealNo) : nullptr;
    // Not "cancel", which is the only button while something is installed.
    if (!button && buttons.size() == 1 && named(text_of(buttons[0]), {L"ok", L"close", L"fechar", L"continue", L"continuar", L"ignore", L"ignorar", L"skip", L"pular"})) {
        button = buttons[0];
        const std::lock_guard hold(s.lock);
        s.said = utf8(line.size() > 140 ? line.substr(0, 140) + L"..." : line);
    }
    if (button) PostMessageW(GetParent(button), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(button), BN_CLICKED), LPARAM(button)), to.pressed = GetTickCount64();
    else if (buttons.size() > 1) to.unsure = true;
    if (button || to.unsure) log("the game says: %s (%s)", utf8(line).c_str(), button ? "answered" : "for the player to answer");
}

// Presses the button that opens the game, found by its text with the accessibility of Windows, which knows
// every toolkit and works out of the screen.
void answer_launcher(HWND w, IUIAutomation* ui, Answer& to) {
    ComPtr<IUIAutomationElement> all;
    ComPtr<IUIAutomationCondition> is_button;
    ComPtr<IUIAutomationElementArray> buttons;
    VARIANT kind{};
    kind.vt = VT_I4, kind.lVal = UIA_ButtonControlTypeId;
    int many = 0;
    if (!ui || FAILED(ui->ElementFromHandle(w, &all)) || !all || FAILED(ui->CreatePropertyCondition(UIA_ControlTypePropertyId, kind, &is_button)) ||
        FAILED(all->FindAll(TreeScope_Descendants, is_button.Get(), &buttons)) || !buttons || FAILED(buttons->get_Length(&many))) return;
    for (int i = 0; i < many; ++i) {
        ComPtr<IUIAutomationElement> one;
        ComPtr<IUIAutomationInvokePattern> press;
        BSTR name = nullptr;
        BOOL enabled = FALSE;
        if (FAILED(buttons->GetElement(i, &one)) || FAILED(one->get_CurrentName(&name)) || !name) continue;
        const std::wstring text = name;
        SysFreeString(name);
        if (!named(text, {L"play", L"play game", L"play now", L"start", L"start game", L"launch", L"launch game", L"run game", L"jogar", L"jogar agora", L"iniciar", L"iniciar jogo", L"começar", L"jugar", L"iniciar juego", L"jouer", L"spielen", L"gioca"}) ||
            FAILED(one->get_CurrentIsEnabled(&enabled)) || !enabled || FAILED(one->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&press))) || !press) continue;
        to.pressed = GetTickCount64();  // Before, since it can take as long as the launcher wants.
        log("launcher: pressed %s", utf8(text).c_str());
        press->Invoke();
        return;
    }
}

// What is being answered out of the screen.
struct Behind {
    static constexpr ULONGLONG kLook = 15'000, kOpens = 20'000;
    struct One { std::shared_ptr<Answer> answer; ULONGLONG since; };
    std::map<HWND, One> all;
    // False if it has to be shown: a choice, a button we don't know, or nothing happened after it.
    bool hides(HWND w, const SharedPtr& s) {
        const ULONGLONG now = GetTickCount64();
        for (auto it = all.begin(); it != all.end();) it = IsWindow(it->first) ? std::next(it) : all.erase(it);
        const auto [it, first] = all.try_emplace(w, One{std::make_shared<Answer>(), now});
        // In a thread, since the program can take long to answer.
        if (first) std::thread([w, s, to = it->second.answer, now, dialog = is_dialog(w)] {
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            {
                ComPtr<IUIAutomation> ui;
                if (!dialog) CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ui));
                while (IsWindow(w) && !to->pressed && !to->unsure && GetTickCount64() - now < kLook) {
                    if (dialog) answer_dialog(w, *to, *s);
                    else answer_launcher(w, ui.Get(), *to);
                    Sleep(dialog ? 50 : 400);
                }
            }
            CoUninitialize();
        }).detach();
        const Answer& a = *it->second.answer;
        const ULONGLONG pressed = a.pressed;
        return !a.unsure && (pressed ? now < pressed + kOpens : now - it->second.since < kLook);
    }
};

std::wstring quoted(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (const wchar_t c : arg) {
        if (c == L'"') out.append(slashes + 1, L'\\');  // those before a quote count twice
        slashes = c == L'\\' ? slashes + 1 : 0;
        out += c;
    }
    return out.append(slashes, L'\\') + L"\"";
}

// Our environment with the game's variables on top.
std::wstring environment(const std::vector<std::pair<std::string, std::string>>& more) {
    struct Less { bool operator()(const std::wstring& a, const std::wstring& b) const { return _wcsicmp(a.c_str(), b.c_str()) < 0; } };
    std::map<std::wstring, std::wstring, Less> all;
    wchar_t* const ours = GetEnvironmentStringsW();
    for (const wchar_t* at = ours; at && *at; at += wcslen(at) + 1) {
        const std::wstring one = at;
        if (const size_t is = one.find(L'=', 1); is != std::wstring::npos) all[one.substr(0, is)] = one.substr(is + 1);  // from 1: "=C:=C:\" is one
    }
    if (ours) FreeEnvironmentStringsW(ours);
    for (const auto& [k, v] : more) all[std::filesystem::path(k).wstring()] = std::filesystem::path(v).wstring();
    std::wstring out;
    for (const auto& [k, v] : all) out += k + L"=" + v + L'\0';
    return out + L'\0';
}

// Null when running without a window (catui shot). Main thread only.
SDL_Window* our_window() {
    int n = 0;
    SDL_Window** const all = SDL_GetWindows(&n);
    SDL_Window* const first = n > 0 ? all[0] : nullptr;
    SDL_free(all);
    return first;
}
HWND handle_of(SDL_Window* w) { return w ? HWND(SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr)) : nullptr; }
std::atomic<HWND> g_ours{nullptr};  // Copy for the keeper thread, which can't call SDL.

// Sets topmost and click-through. Only calls Windows if something changed.
void ours_over(SDL_Window* window, bool over, bool through) {
    const HWND w = handle_of(window);
    if (bool(SDL_GetWindowFlags(window) & SDL_WINDOW_ALWAYS_ON_TOP) != over) SDL_SetWindowAlwaysOnTop(window, over);
    const LONG_PTR now = GetWindowLongPtrW(w, GWL_EXSTYLE), kThrough = WS_EX_LAYERED | WS_EX_TRANSPARENT, want = through ? now | kThrough : now & ~kThrough;
    if (now == want) return;
    SetWindowLongPtrW(w, GWL_EXSTYLE, want);
    if (through) SetLayeredWindowAttributes(w, 0, 255, LWA_ALPHA);
}

void focus(HWND w) {
    if (!w || GetForegroundWindow() == w) return;
    // Windows only allows this for the process that got the last input, which is us when the dock
    // is opened.
    if (process_of(GetForegroundWindow()) != int(GetCurrentProcessId())) {
        INPUT nothing{};
        nothing.type = INPUT_MOUSE;
        SendInput(1, &nothing, sizeof nothing);
    }
    SetForegroundWindow(w);
}

// Puts CATui right below the game. A topmost window becomes a regular one by this.
void ours_under(SDL_Window* window, HWND game) {
    const HWND ours = handle_of(window);
    HWND above = GetWindow(ours, GW_HWNDPREV);
    while (above && !IsWindowVisible(above)) above = GetWindow(above, GW_HWNDPREV);
    const bool over = SDL_GetWindowFlags(window) & SDL_WINDOW_ALWAYS_ON_TOP;
    if (!over && above && process_of(above) == process_of(game)) return;
    // Below a topmost window ours would become topmost too.
    const HWND after = GetWindowLongPtrW(game, GWL_EXSTYLE) & WS_EX_TOPMOST ? HWND_NOTOPMOST : game;
    SetWindowPos(ours, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    ours_over(window, false, false);
}

// A game that changes its style can lose the mark of a topmost window and stay above us.
bool is_over(HWND game, HWND ours) {
    for (HWND w = ours; w && game && (w = GetWindow(w, GW_HWNDPREV));)
        if (w == game) return true;
    return false;
}

// The cursor is on our title bar or borders, which have to work even while clicks go through the rest.
bool on_frame(HWND ours) {
    POINT p{};
    RECT all{}, inside{};
    return GetCursorPos(&p) && GetWindowRect(ours, &all) && PtInRect(&all, p) && inside_of(ours, inside) && !PtInRect(&inside, p);
}

// Keeps CATui on top of the game, with the game focused. If the player switches to another program,
// both go behind it.
void arrange(Shared& s) {
    SDL_Window* const window = our_window();
    const HWND ours = handle_of(window), game = s.window;
    g_ours = ours;
    if (!ours || s.paused || s.closing || s.over) return;
    const HWND front = GetForegroundWindow();
    if (!front) return;
    const int pid = process_of(front);
    const bool mine = pid == int(GetCurrentProcessId());
    const std::vector<int> all = processes_in(s.job.get());
    // The game just closed, so the player didn't choose the current window.
    if (all.empty()) return;
    s.in_front = mine || has(all, pid);
    // The player would be typing into something that isn't seen.
    if (!s.asks && !s.window && front == s.behind) return focus(ours);
    if (s.in_front) {
        const HWND asks = s.asks;
        const bool held = on_frame(ours) || (GetAsyncKeyState(VK_LBUTTON) & 0x8000);  // Being moved or resized.
        if (asks) ours_under(window, asks);
        else if (s.alone && game) ours_under(window, game);
        else {
            ours_over(window, true, s.playing && !on_frame(ours));
            if (is_over(game, ours)) SetWindowPos(ours, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        if (mine && !held && (asks || (s.playing && game))) focus(asks ? asks : game);
    } else if (SDL_GetWindowFlags(window) & SDL_WINDOW_ALWAYS_ON_TOP) {
        ours_over(window, false, false);
        SetWindowPos(ours, front, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (game) SetWindowPos(game, ours, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    } else if (const HWND asks = s.asks; asks || (s.alone && game)) ours_under(window, asks ? asks : game);
}

// Turns CATui back into a regular window, focused if the player is here.
void ours_back(const Shared& s) {
    SDL_Window* const window = our_window();
    if (!window) return;
    const int front = process_of(GetForegroundWindow());
    const std::vector<int> all = processes_in(s.job.get());
    // The game closed and Windows picked the next window.
    const bool here = front == int(GetCurrentProcessId()) || has(all, front) || ((!front || all.empty()) && s.in_front);
    ours_over(window, false, false);
    if (!here) return;
    SetWindowPos(handle_of(window), HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    focus(handle_of(window));
}

void on_main(void (*what)(Shared&), const SharedPtr& s) {
    struct Call { void (*what)(Shared&); SharedPtr s; };
    auto* const call = new Call{what, s};
    if (!SDL_RunOnMainThread([](void* at) { const std::unique_ptr<Call> c(static_cast<Call*>(at)); c->what(*c->s); }, call, false)) delete call;
}

// The frame of a window is in sight, on any monitor.
bool shows_frame(HWND w) {
    RECT in{}, out{};
    if (!inside_of(w, in) || FAILED(DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &out, sizeof out))) return true;
    for (const RECT& side : {RECT{out.left, out.top, out.right, in.top}, RECT{out.left, in.bottom, out.right, out.bottom}, RECT{out.left, in.top, in.left, in.bottom}, RECT{in.right, in.top, out.right, in.bottom}})
        if (!IsRectEmpty(&side) && MonitorFromRect(&side, MONITOR_DEFAULTTONULL)) return true;
    return false;
}

// The game's window covers exactly what we would draw. Games that keep their own size are scaled by us.
bool same_place(HWND game) {
    RECT a{}, b{};
    return game && IsWindowVisible(game) && !IsIconic(game) && inside_of_ours(g_ours, a) && inside_of(game, b) && EqualRect(&a, &b);
}

bool is_bare(HWND w) { return (GetWindowLongPtrW(w, GWL_STYLE) & WS_CAPTION) != WS_CAPTION; }

// Moves a window out of the screen at once, even if its program is busy and can't be resized. Windows
// only does that if nothing has to be asked to the program before (SWP_NOSIZE, SWP_NOSENDCHANGING). The
// call itself still returns only when the program answers, so it has a thread of its own.
void throw_far(HWND w) {
    static std::atomic<int> waiting{0};
    if (waiting >= 8) return;
    ++waiting;
    std::thread([w] {
        const int x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 100;
        SetWindowPos(w, nullptr, x, GetSystemMetrics(SM_YVIRTUALSCREEN), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
        --waiting;
    }).detach();
}

// Unreal opens its window at the size of the screen and applies its own settings again seconds later,
// and both would show out of CATui. It takes the place from the command line.
std::wstring unreal_place(const Launch& launch) {
    std::error_code e;
    const std::wstring name = launch.game.stem().wstring(), mark = L"-Shipping";
    const bool unreal = std::filesystem::is_directory(launch.game.parent_path() / "Engine" / "Binaries", e) ||
                        (name.size() > mark.size() && name.compare(name.size() - mark.size(), mark.size(), mark) == 0);
    RECT to{};
    if (!unreal || !inside_of_ours(g_ours, to)) return L"";
    return L" -windowed -ResX=" + std::to_wstring(to.right - to.left) + L" -ResY=" + std::to_wstring(to.bottom - to.top) + L" -WinX=" + std::to_wstring(to.left) + L" -WinY=" + std::to_wstring(to.top);
}

// Clickteam Fusion (Five Nights at Freddy's and many small games) goes full screen by changing the
// resolution of the monitor, and has no argument against it. Its runtime is at the start of the program.
bool is_fusion(const fs::path& program) {
    std::string head(4 << 20, '\0');
    std::ifstream file(program, std::ios::binary);
    file.read(head.data(), std::streamsize(head.size())), head.resize(size_t(std::max<std::streamsize>(0, file.gcount())));
    const std::string name = "Mf2MainClassTh";
    std::string wide;
    for (const char c : name) wide += c, wide += '\0';
    return head.find(wide) != std::string::npos || head.find(name) != std::string::npos;
}

SIZE monitor_size() {
    DEVMODEW now{};
    now.dmSize = sizeof now;
    return EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &now) ? SIZE{LONG(now.dmPelsWidth), LONG(now.dmPelsHeight)} : SIZE{};
}

// Clickteam Fusion raises its window over everything each time it changes between full screen and window,
// for longer than a frame. Until it's in place (Shared::leaving) it's moved out at once and transparent.
// It undoes both with each change, so they are looked at all the time, by a thread each: the change of
// style waits for the game.
void veil(const SharedPtr& s, bool moves) {
    const auto each = [&](bool on) {
        const std::vector<int> all = processes_in(s->job.get());
        for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, L"Mf2MainClassTh", nullptr));) {
            const LONG_PTR now = GetWindowLongPtrW(w, GWL_EXSTYLE);
            if (!has(all, process_of(w))) continue;
            if (moves) {
                if (on && now & WS_EX_TOPMOST && MonitorFromWindow(w, MONITOR_DEFAULTTONULL))
                    SetWindowPos(w, nullptr, GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 100, 0, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
            } else if (bool(now & WS_EX_LAYERED) != on) {
                SetWindowLongPtrW(w, GWL_EXSTYLE, now ^ WS_EX_LAYERED);
                if (on) SetLayeredWindowAttributes(w, 0, 0, LWA_ALPHA);
            }
        }
    };
    while (s->leaving && !s->closing && !s->over) each(true), SDL_DelayNS(1'000'000);
    each(false);
}

// A Fusion game draws in a window inside of its own, which stays at its size if the game doesn't scale.
bool drawn_size(HWND w, SIZE& size) {
    RECT r{};
    const HWND inner = FindWindowExW(w, nullptr, L"Mf2EditClassTh", nullptr);
    if (!inner || !GetClientRect(inner, &r) || r.right < 64 || r.bottom < 64) return false;
    return size = {r.right, r.bottom}, true;
}
bool is_sized(HWND w, const SIZE& size) {
    RECT r{};
    return GetClientRect(w, &r) && r.right == size.cx && r.bottom == size.cy;
}

// A game that doesn't scale stays at its size below CATui, which draws it larger. It reads the mouse where
// it is on the screen, so its window moves to have under the cursor what the picture shows there. It's
// always inside of CATui, being smaller. In a thread, since the call waits for the game.
void follow(const SharedPtr& s) {
    constexpr DWORD kMoves = 2, kIdle = 50;
    while (!s->closing && !s->over) {
        const HWND game = s->window, ours = g_ours;
        RECT all{}, in{};
        POINT at{};
        std::array<float, 4> to{};
        if (s->fixed) {
            const std::lock_guard hold(s->lock);
            to = s->picture;
        }
        if (!s->fixed || s->paused || !s->playing || to[2] <= to[0] || to[3] <= to[1] || IsIconic(ours) || IsIconic(game) || !inside_of_ours(ours, all) || !inside_of(game, in) || !GetCursorPos(&at)) {
            Sleep(kIdle);
            continue;
        }
        // Where the window goes, along one axis. Over the black bars it's the edge of the game that is under
        // the cursor, never its title bar.
        const auto place = [](LONG cursor, LONG begins, LONG ends, float from, float until, LONG size) {
            cursor = std::clamp(cursor, begins, ends - 1);
            const double wide = double(ends - begins), first = double(begins) + double(from) * wide, share = (double(cursor) + 0.5 - first) / (double(until - from) * wide);
            return cursor - std::clamp(LONG(std::floor(share * double(size))), 0L, size - 1);
        };
        const LONG x = place(at.x, all.left, all.right, to[0], to[2], in.right - in.left) - in.left, y = place(at.y, all.top, all.bottom, to[1], to[3], in.bottom - in.top) - in.top;
        RECT now{};
        if ((x || y) && GetWindowRect(game, &now)) SetWindowPos(game, nullptr, now.left + x, now.top + y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING);
        Sleep(kMoves);
    }
}

// Makes the game borderless and moves it below CATui, or centers what asks something. Gives up after
// kTries at the same place if the program resists, it's still shown.
struct Placed {
    static constexpr int kTries = 40, kMost = 4;
    HWND window = nullptr;
    RECT wanted{};
    int tries = 0;
    ULONGLONG last = 0;  // Time of the last try.
    std::array<RECT, 8> asked{};  // Latest places.
    size_t next = 0;
    bool fitted = false;  // It accepted a place, so covering the monitor later is full screen.
    int left = 0;  // Times it was asked to leave it.
    ULONGLONG leaving = 0;
    // It puts its title bar back whenever it's taken. The game is then placed by what is inside of it, so
    // the frame ends up below that of CATui, which has the same size, or out of the screen.
    bool insists = false;
    int bared = 0;  // Times its frame was taken.
    bool fusion = false, framed = false;  // framed: it had a title bar, so it's in a window.
    ULONGLONG born = 0;  // When the window was first seen.
    SIZE own{};  // The size of a game that doesn't scale, once it's known.
    ULONGLONG unlike = 0;  // Since when what it draws has another size than its window.
    bool fixed = false;  // It's kept at that size, and moved by follow().
    SIZE monitor = monitor_size();  // Before the game.
    // A game in full screen takes the monitor again each time it's moved, and minimizes itself without
    // focus. It has to leave it by itself, with the shortcut every engine and DXGI know. Never sent to one
    // that is only as large as the screen, which would enter full screen: it's moved like any other.
    // Full screen that can be told without looking at its place: Fusion has a title bar soon after it opens
    // unless it's in full screen, and others change the resolution.
    bool in_full(HWND w) {
        if ((GetWindowLongPtrW(w, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) framed = true;
        constexpr ULONGLONG kOpens = 500;
        if (fusion) return !framed && GetTickCount64() - born > kOpens;
        const SIZE now = monitor_size();
        return now.cx != monitor.cx || now.cy != monitor.cy;
    }
    // Returns true while it's in full screen and may still leave it.
    bool leave_full(HWND w) {
        constexpr ULONGLONG kApart = 700;
        RECT at{}, ours{};
        MONITORINFO on{};
        on.cbSize = sizeof on;
        if (w != window || IsIconic(w)) return false;
        const bool sure = in_full(w);
        if (!sure) {
            if ((!fitted && tries < 3) || !inside_of_ours(g_ours, ours) || !GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &on)) return false;
            if (!GetWindowRect(w, &at) || !EqualRect(&at, &on.rcMonitor) || EqualRect(&at, &ours)) return false;
        }
        const ULONGLONG now = GetTickCount64();
        if (left >= kMost) return false;
        if (now - leaving < kApart) return sure;
        ++left, leaving = now, tries = 0, fitted = false;  // Asked again only if it refuses its place again.
        constexpr LPARAM kAlt = 1 << 29, kScan = 0x1C << 16, kUp = LPARAM(0xC0000000);
        PostMessageW(w, WM_SYSKEYDOWN, VK_RETURN, kAlt | kScan | 1), PostMessageW(w, WM_SYSKEYUP, VK_RETURN, kAlt | kScan | kUp | 1);
        return sure;
    }
    static bool is_far(HWND w) {
        RECT at{};
        return !GetWindowRect(w, &at) || at.left >= GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    }
    static bool inside_ours(HWND w) {
        RECT in{}, ours{}, both{};
        return inside_of(w, in) && inside_of_ours(g_ours, ours) && IntersectRect(&both, &in, &ours) && EqualRect(&both, &in);
    }
    // Its picture is as it should be: it covers CATui, or is at the only size it has.
    bool settled(HWND w) const { return fixed ? is_sized(w, own) && inside_ours(w) : same_place(w) && !unlike; }
    // The game opened or changed its window by itself. Keeps it out of the screen until it can be placed.
    // Places we asked for are fine, even old ones: it may still be following CATui.
    void stray(HWND w) {
        const HWND ours = g_ours;
        RECT at{};
        if (!ours || IsIconic(ours) || IsIconic(w) || !IsWindowVisible(w) || !GetWindowRect(w, &at) || at.right - at.left < 64 || at.bottom - at.top < 64) return;
        if (w == window && fixed && is_sized(w, own) && inside_ours(w)) return;
        if (leave_full(w)) return is_far(w) ? void() : throw_far(w);
        if (w == window && (tries >= kTries || std::any_of(asked.begin(), asked.end(), [&](const RECT& r) { return EqualRect(&r, &at); }))) return;
        // It answered with a size of its own. Give it a moment, unless it's one that covers the desktop.
        if (w == window && GetTickCount64() - last < 300 && at.right - at.left <= wanted.right - wanted.left && at.bottom - at.top <= wanted.bottom - wanted.top) return;
        if (is_dialog(w) || GetWindow(w, GW_OWNER) || (GetWindowLongW(w, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) return;
        if (!is_far(w) && !(same_place(w) && (insists || is_bare(w)))) throw_far(w);
    }
    void keep(HWND w, bool asks) {
        const HWND ours = g_ours;
        RECT to{}, at{};
        if (!ours) return;
        // Minimized along with us, or it would stay on the desktop.
        if (IsIconic(ours)) return void(IsIconic(w) || ShowWindowAsync(w, SW_SHOWMINNOACTIVE));
        if (!inside_of_ours(ours, to)) return;
        if (w != window) fitted = framed = insists = fixed = false, own = {}, unlike = 0, left = bared = 0, born = GetTickCount64();
        if (w != window || !EqualRect(&to, &wanted)) window = w, wanted = to, tries = 0;
        if (!asks && leave_full(w)) return is_far(w) ? void() : throw_far(w);
        // Its picture stays black for good if it's resized before it leaves full screen.
        if (!asks && fusion && !framed && left < kMost) return is_far(w) ? void() : throw_far(w);
        const LONG room_wide = to.right - to.left, room_high = to.bottom - to.top;
        fixed = !asks && own.cx && own.cx <= room_wide && own.cy <= room_high && (own.cx < room_wide || own.cy < room_high);
        // The calls below that change the style wait for the program, which may be busy loading.
        DWORD_PTR answer = 0;
        if (tries >= kTries) return;
        if (!SendMessageTimeoutW(w, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 30, &answer)) return stray(w);
        if (asks && IsIconic(w)) return void(ShowWindowAsync(w, SW_SHOWNOACTIVATE));
        bool changed = false;
        if (fixed) {
            RECT in{};
            const bool stays = is_sized(w, own) && inside_ours(w) && inside_of(w, in);
            to.left = stays ? in.left : to.left + (room_wide - own.cx) / 2, to.top = stays ? in.top : to.top + (room_high - own.cy) / 2;
            to.right = to.left + own.cx, to.bottom = to.top + own.cy;
        }
        if (asks) {
            if (!GetWindowRect(w, &at)) return;
            const LONG wide = at.right - at.left, high = at.bottom - at.top;
            to.left = (to.left + to.right - wide) / 2, to.top = std::max(to.top, (to.top + to.bottom - high) / 2), to.right = to.left + wide, to.bottom = to.top + high;
        } else if (insists) {
            RECT in{};
            if (!IsIconic(w) && inside_of(w, in) && GetWindowRect(w, &at)) to.left += at.left - in.left, to.top += at.top - in.top, to.right += at.right - in.right, to.bottom += at.bottom - in.bottom;
        } else if (const LONG_PTR style = GetWindowLongPtrW(w, GWL_STYLE), bare = (style & ~LONG_PTR(WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MAXIMIZE)) | WS_POPUP; style != bare) {
            constexpr int kPatience = 6;
            SetWindowLongPtrW(w, GWL_STYLE, bare);
            if (++bared > kPatience && !is_bare(w)) insists = true, tries = 0;
            changed = true;
        }
        if (IsIconic(w)) {  // Games start like this (Program::start), so they only appear here.
            MONITORINFO on{};
            on.cbSize = sizeof on;
            GetMonitorInfoW(MonitorFromRect(&to, MONITOR_DEFAULTTONEAREST), &on);
            WINDOWPLACEMENT there{};
            there.length = sizeof there, there.flags = WPF_ASYNCWINDOWPLACEMENT, there.showCmd = SW_SHOWNOACTIVATE, there.rcNormalPosition = to;
            OffsetRect(&there.rcNormalPosition, on.rcMonitor.left - on.rcWork.left, on.rcMonitor.top - on.rcWork.top);
            ++tries;
            return void(SetWindowPlacement(w, &there));
        }
        const bool above = GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TOPMOST;
        if (!GetWindowRect(w, &at) || (EqualRect(&to, &at) && !above && !changed)) {
            // It accepted the place, so when it changes by itself later that's something new.
            if (GetTickCount64() - last > 2000) tries = 0;
            fitted = true;
            constexpr ULONGLONG kDraws = 200;
            SIZE drawn{};
            if (asks || !fusion || fixed || own.cx || !drawn_size(w, drawn) || is_sized(w, drawn)) unlike = 0;
            else if (!unlike) unlike = GetTickCount64();
            else if (GetTickCount64() - unlike > kDraws) own = drawn, unlike = 0, tries = 0;
            return;
        }
        ++tries, last = GetTickCount64(), asked[next++ % asked.size()] = to;
        SetWindowPos(w, HWND_NOTOPMOST, to.left, to.top, to.right - to.left, to.bottom - to.top, SWP_ASYNCWINDOWPOS | SWP_NOACTIVATE | SWP_FRAMECHANGED | (above ? 0 : SWP_NOZORDER) |
                     (insists ? SWP_NOSENDCHANGING : 0));  // Or a frame can't be larger than the monitor.
    }
};

// Reacts to window events right away, so new game windows go below CATui before they are visible.
// Also hides them from the taskbar.
struct Unseen {
    static inline thread_local const SharedPtr* of = nullptr;
    static inline thread_local ITaskbarList* bar = nullptr;
    static inline thread_local Placed* placed = nullptr;  // The game's window.
    static inline thread_local bool soon = false;  // Something changed, so end the wait.
    HWINEVENTHOOK made, focused, moved, resized = nullptr;
    int watched = 0;
    Unseen(const SharedPtr& s, Placed& game) {
        of = &s, placed = &game;
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_ITaskbarList, reinterpret_cast<void**>(&bar))) && FAILED(bar->HrInit())) bar->Release(), bar = nullptr;
        made = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_SHOW, nullptr, told, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        focused = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, told, 0, 0, WINEVENT_OUTOFCONTEXT);
        moved = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, told, GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT);
    }
    ~Unseen() {
        for (const HWINEVENTHOOK h : {made, focused, moved, resized})
            if (h) UnhookWinEvent(h);
        if (bar) bar->Release(), bar = nullptr;
        CoUninitialize();
    }
    // Games go to full screen by themselves when they load their settings. Only of its process, since
    // all of the system would wake us each time the mouse moves.
    void watch(int process) {
        if (process == watched) return;
        if (resized) UnhookWinEvent(resized);
        watched = process, resized = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, told, DWORD(process), 0, WINEVENT_OUTOFCONTEXT);
    }
    static void CALLBACK told(HWINEVENTHOOK, DWORD event, HWND w, LONG object, LONG child, DWORD, DWORD) {
        const HWND ours = g_ours;
        if (event == EVENT_OBJECT_LOCATIONCHANGE) {
            // Restored, or centered by its program.
            if (object == OBJID_WINDOW && w == (*of)->behind && !IsIconic(w) && !Placed::is_far(w)) return throw_far(w);
            const bool game = w == (*of)->window;
            if (object != OBJID_WINDOW || (w != ours && !game)) return;
            if (game && placed->fixed && is_sized(w, placed->own) && Placed::inside_ours(w)) return;  // follow()
            if (game && !(*of)->paused) placed->stray(w);
            return void(soon = true);
        }
        if (event == EVENT_SYSTEM_FOREGROUND) {
            // Clicking our title bar raises us above the game. The main thread is busy while the window
            // is dragged, so go back below from here.
            if (const HWND game = (*of)->window; w == ours && game && (*of)->alone && !(*of)->asks) SetWindowPos(ours, game, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
            return on_main(arrange, *of);
        }
        if (object != OBJID_WINDOW || child != CHILDID_SELF || !ours || event == EVENT_OBJECT_DESTROY || (*of)->paused || GetAncestor(w, GA_ROOT) != w || !has(processes_in((*of)->job.get()), process_of(w))) return;
        RECT r{};
        if (event == EVENT_OBJECT_CREATE && inside_of_ours(ours, r)) {
            // Usually before it's visible. Ones larger than CATui would stick out of it.
            const RECT at = place_of(w);
            const LONG wide = r.right - r.left, high = r.bottom - r.top;
            const bool large = !is_dialog(w) && !GetWindow(w, GW_OWNER) && (at.right - at.left > wide || at.bottom - at.top > high);
            SetWindowPos(w, nullptr, r.left, r.top, wide, high, (large ? 0 : SWP_NOSIZE) | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        }
        if (event != EVENT_OBJECT_SHOW) return;
        if (class_of(w) == L"ConsoleWindowClass") return void(ShowWindowAsync(w, SW_HIDE));
        // Before the game nothing else is shown, splash screens too, unless the player is using a launcher.
        if (!(*of)->window && !(*of)->asks && !IsIconic(w) && IsWindowVisible(w)) throw_far(w);
        else placed->stray(w);
        soon = true;
        on_main(arrange, *of);
        if (bar) bar->DeleteTab(w);
    }
    void wait(DWORD ms) {
        const ULONGLONG until = GetTickCount64() + ms;
        for (ULONGLONG now; !soon && (now = GetTickCount64()) < until;) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, DWORD(until - now), QS_ALLINPUT);
            for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
        }
        soon = false;
    }
};

std::atomic<int> g_launches{0};

std::wstring file_of(HANDLE process) {
    wchar_t file[2048];
    DWORD size = DWORD(std::size(file));
    return QueryFullProcessImageNameW(process, 0, file, &size) ? std::wstring(file, size) : std::wstring();
}

// A game that Steam opens is not our child, and some that we open ask Steam to open them again and
// close. Its processes are found by their folder and put in our job, like the others.
struct Adopting {
    std::set<DWORD> known;  // Already looked at.
    void look(Shared& s) {
        const Handle all = held(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
        PROCESSENTRY32W one{};
        one.dwSize = sizeof one;
        std::set<DWORD> now;
        for (BOOL more = all.get() != INVALID_HANDLE_VALUE && Process32FirstW(all.get(), &one); more; more = Process32NextW(all.get(), &one)) {
            const DWORD pid = one.th32ProcessID;
            now.insert(pid);
            if (known.count(pid)) continue;
            const Handle p = held(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, pid));
            FILETIME made{}, none{};
            if (!p || !GetProcessTimes(p.get(), &made, &none, &none, &none)) continue;
            if ((ULONGLONG(made.dwHighDateTime) << 32 | made.dwLowDateTime) < s.since) continue;
            const std::wstring file = file_of(p.get());
            BOOL ours = FALSE;
            if (file.size() <= s.within.size() || _wcsnicmp(file.c_str(), s.within.c_str(), s.within.size()) != 0) continue;
            if (IsProcessInJob(p.get(), s.job.get(), &ours) && !ours && !AssignProcessToJobObject(s.job.get(), p.get()))
                log("a process of the game can't be followed: error %lu of Windows", (unsigned long)GetLastError());
        }
        known = std::move(now);
    }
};

// Steam asks some things before a game (which saves to keep, an update). It can't take the focus from us by
// itself, so what stays open for a while is brought to the front. The rest closes alone.
struct SteamAsks {
    static constexpr ULONGLONG kStays = 3000;
    std::map<HWND, ULONGLONG> seen;  // Since when, or 0 for those from before.
    std::set<HWND> shown;
    SteamAsks() {
        for (const HWND w : open()) seen[w] = 0;
    }
    static std::vector<HWND> open() {
        std::vector<HWND> out;
        EnumWindows([](HWND w, LPARAM to) -> BOOL {
            RECT r{};
            if (!IsWindowVisible(w) || IsIconic(w) || GetWindowTextLengthW(w) == 0 || !GetWindowRect(w, &r) || r.right - r.left < 64 || r.bottom - r.top < 64) return TRUE;
            const Handle p = held(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(process_of(w))));
            const std::wstring name = p ? std::filesystem::path(file_of(p.get())).filename().wstring() : L"";
            if (_wcsicmp(name.c_str(), L"steamwebhelper.exe") == 0 || _wcsicmp(name.c_str(), L"steam.exe") == 0) reinterpret_cast<std::vector<HWND>*>(to)->push_back(w);
            return TRUE;
        }, LPARAM(&out));
        return out;
    }
    bool look() {
        const ULONGLONG now = GetTickCount64();
        bool any = false;
        for (const HWND w : open()) {
            const ULONGLONG since = seen.try_emplace(w, now).first->second;
            if (!since || now - since < kStays) continue;
            any = true;
            if (shown.insert(w).second) focus(w);
        }
        return any;
    }
};

void keep(SharedPtr s) {
    constexpr DWORD kTurn = 50, kQuiet = 250;
    Placed placed, asking;
    HWND shown = nullptr;  // The window of a Fusion game that is already in place.
    ULONGLONG still = GetTickCount64();  // Since when it is.
    placed.fusion = s->fusion;
    Unseen unseen(s, placed);
    s->ready = true;
    std::map<HWND, Seen> windows;
    Behind behind;
    Adopting adopting;
    std::optional<SteamAsks> steam;
    if (s->through) steam.emplace();
    // Between a process that closes and the one Steam opens in its place.
    constexpr ULONGLONG kAgain = 10'000, kLook = 250;
    ULONGLONG last = GetTickCount64(), asked = 0;
    for (; !s->closing; unseen.wait(s->alone ? kQuiet : kTurn)) {
        if (s->paused) {
            // It can't follow CATui while suspended, but can be taken out of sight if CATui no longer covers it.
            if (const HWND w = s->window; w && IsWindowVisible(w) && !IsIconic(w) && !Placed::is_far(w) && !Placed::inside_ours(w))
                throw_far(w), placed.tries = 0;
            continue;
        }
        if (!s->within.empty() && !s->window) adopting.look(*s);
        const std::vector<int> all = processes_in(s->job.get());
        if (all.empty()) {
            const std::lock_guard hold(s->lock);
            const bool waits = !s->within.empty() && !s->window && s->said.empty() && ((s->through && !s->arrived) || GetTickCount64() - last < kAgain);
            if (!waits) break;
            if (steam && GetTickCount64() - asked >= kLook) s->steam_asks = steam->look(), asked = GetTickCount64();
            continue;
        }
        last = GetTickCount64(), s->arrived = true, s->steam_asks = false;
        const Found found = windows_of(all, g_ours, windows);
        if (found.game) s->window = found.game;
        // While something is asked and there is no game yet, it's answered out of the screen. A message
        // over the game is shown.
        const bool hidden = found.asks && !s->window && behind.hides(found.asks, s);
        s->behind = hidden ? found.asks : nullptr, s->asks = hidden ? nullptr : found.asks;
        if (hidden) {
            unseen.watch(process_of(found.asks));
            if (IsIconic(found.asks)) ShowWindowAsync(found.asks, SW_SHOWNOACTIVATE);  // Toolkits don't make their buttons before.
            else if (!Placed::is_far(found.asks)) throw_far(found.asks);
        } else if (found.asks) asking.keep(found.asks, true);
        on_main(arrange, s);
        if (found.game) {
            unseen.watch(process_of(found.game));
            if (same_place(found.game) && GetWindowLongPtrW(found.game, GWL_EXSTYLE) & WS_EX_TOPMOST) s->took = true;
            placed.keep(found.game, false);
            s->framed = placed.insists;
            s->fixed = placed.fixed && placed.settled(found.game);
            s->leaving = placed.left < Placed::kMost && placed.in_full(found.game);
            if (s->fusion && shown != found.game) {
                constexpr ULONGLONG kStill = 200;
                const bool there = placed.framed && placed.settled(found.game) && (placed.insists || is_bare(found.game)) && !is_over(found.game, g_ours);
                if (!there) still = GetTickCount64();
                const bool ready = GetTickCount64() - still > kStill || placed.left >= Placed::kMost;
                if (ready) shown = found.game;
                s->leaving = !ready;  // Its picture is blank until then, and it's transparent (veil).
            }
        }
    }
    s->over = true;
    // Steam was already told to open it, and can't be told to stop. Unless the player opened another game
    // since, it's closed as it comes.
    constexpr int kLate = 300;
    for (int i = 0; s->through && !s->arrived && i < kLate && s->turn == g_launches; ++i, unseen.wait(kTurn)) {
        adopting.look(*s);
        if (!processes_in(s->job.get()).empty()) break;
    }
    // Ask the game to close. If it doesn't, the job is terminated shortly after.
    if (const HWND w = s->window; w && !processes_in(s->job.get()).empty()) PostMessageW(w, WM_CLOSE, 0, 0);
    for (int i = 0; i < 60 && !processes_in(s->job.get()).empty(); ++i) unseen.wait(kTurn);
    TerminateJobObject(s->job.get(), 1);
}

namespace capture = ABI::Windows::Graphics::Capture;
namespace d3d = ABI::Windows::Graphics::DirectX::Direct3D11;
using ABI::Windows::Graphics::SizeInt32;

template <class T> std::shared_ptr<void> shared_com(const ComPtr<T>& p) {
    return std::shared_ptr<void>(ComPtr<T>(p).Detach(), [](void* at) { static_cast<T*>(at)->Release(); });
}
template <class T> void close(ComPtr<T>& p) {
    ComPtr<ABI::Windows::Foundation::IClosable> c;
    if (p && SUCCEEDED(p.As(&c))) c->Close();
    p.Reset();
}
template <class T> bool factory(const wchar_t* name, ComPtr<T>& out) {
    HSTRING_HEADER header;
    HSTRING text = nullptr;
    return SUCCEEDED(WindowsCreateStringReference(name, UINT32(std::wcslen(name)), &header, &text)) &&
           SUCCEEDED(RoGetActivationFactory(text, __uuidof(T), reinterpret_cast<void**>(out.GetAddressOf())));
}

class Capture {
public:
    ~Capture() { stop(), close(frame_); }

    bool open() {
        static const bool ready = [] { CO_MTA_USAGE_COOKIE kept; return SUCCEEDED(CoIncrementMTAUsage(&kept)); }();
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IInspectable> made;
        ComPtr<ID3D11Multithread> lock;
        if (!ready || FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &card_, nullptr, &context_)) ||
            FAILED(card_.As(&dxgi)) || FAILED(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(), &made)) || FAILED(made.As(&device_))) return false;
        if (SUCCEEDED(card_.As(&lock))) lock->SetMultithreadProtected(TRUE);
        kept_card_ = shared_com(card_);
        return true;
    }

    // Captures a new window. The last frame is kept until the new one delivers its first.
    bool from(HWND w) {
        bool on = false;
        // the item can't be used in the main thread, which is an STA
        std::thread([&] { on = start(w); }).join();
        return on;
    }
    HWND window() const { return window_; }
    bool on() const { return session_ != nullptr; }
    void stop() { close(session_), close(pool_); }  // Keeps the last frame.

    // Gets the latest frame, if there is a new one. `came` is called with the time of every frame
    // received.
    template <class F> bool next(F&& came) {
        bool another = false;
        for (ComPtr<capture::IDirect3D11CaptureFrame> f; pool_ && SUCCEEDED(pool_->TryGetNextFrame(&f)) && f;) {
            SizeInt32 size{};
            ABI::Windows::Foundation::TimeSpan at{};
            f->get_ContentSize(&size), f->get_SystemRelativeTime(&at);
            if (size.Width < 1 || size.Height < 1) { close(f); continue; }
            // start over, a new pool alone would still crop a window that lost its frame
            if (const SizeInt32 now = size_of(window_); now.Width != placed_.Width || now.Height != placed_.Height) {
                close(f);
                from(window_);
                break;
            }
            // the content of a window with a frame is always smaller than the window
            if (size.Width != size_.Width || size.Height != size_.Height) {
                close(f);
                size_ = size;
                if (FAILED(pool_->Recreate(device_.Get(), kFormat, kPictures, size_))) break;
                continue;
            }
            ComPtr<d3d::IDirect3DSurface> surface;
            ComPtr<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess> inside;
            ComPtr<ID3D11Texture2D> texture;
            if (FAILED(f->get_Surface(&surface)) || FAILED(surface.As(&inside)) || FAILED(inside->GetInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(texture.GetAddressOf())))) { close(f); continue; }
            close(frame_);  // Return it to the pool.
            frame_ = f, shown_ = size, texture_ = inner(texture), at_ = double(at.Duration) / 1e7;
            another = true;
            came(at_);
        }
        return another;
    }

    int width() const { return shown_.Width; }
    int height() const { return shown_.Height; }
    double at() const { return at_; }
    GpuImage image() const {
        GpuImage g;
        // The presenter holds a reference, so the address can't be reused for another texture.
        if (texture_) g.device = kept_card_, g.texture = shared_com(texture_), g.id = uint64_t(uintptr_t(texture_.Get()));
        return g;
    }

    // Copies the frame to memory, for stills or if the GPU can't share it.
    bool read(std::vector<uint32_t>& out) {
        if (!texture_) return false;
        D3D11_TEXTURE2D_DESC d{};
        texture_->GetDesc(&d);
        if (!memory_ || in_memory_.Width != d.Width || in_memory_.Height != d.Height) {
            d.Usage = D3D11_USAGE_STAGING, d.BindFlags = 0, d.MiscFlags = 0, d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            memory_.Reset();
            if (FAILED(card_->CreateTexture2D(&d, nullptr, &memory_))) return false;
            in_memory_ = d;
        }
        context_->CopyResource(memory_.Get(), texture_.Get());
        D3D11_MAPPED_SUBRESOURCE at{};
        if (FAILED(context_->Map(memory_.Get(), 0, D3D11_MAP_READ, 0, &at))) return false;
        out.resize(size_t(shown_.Width) * size_t(shown_.Height));
        const int wide = std::min(shown_.Width, int(d.Width)), high = std::min(shown_.Height, int(d.Height));
        for (int y = 0; y < high; ++y) {
            const auto* line = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(at.pData) + size_t(y) * at.RowPitch);
            std::transform(line, line + wide, out.data() + size_t(y) * size_t(shown_.Width), [](uint32_t c) { return c | 0xff000000u; });
        }
        context_->Unmap(memory_.Get(), 0);
        return true;
    }

private:
    // Only what is inside the window, if it has a frame (Shared::framed). Changes shown_.
    ComPtr<ID3D11Texture2D> inner(const ComPtr<ID3D11Texture2D>& whole) {
        RECT in{}, out{}, again{};
        // Read twice, since it can be moving (follow).
        const auto frame = [&](RECT& r) { return SUCCEEDED(DwmGetWindowAttribute(window_, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)); };
        if (is_bare(window_)) return whole;
        for (int i = 0; i < 8 && (i == 0 || !EqualRect(&out, &again)); ++i)
            if (!frame(out) || !inside_of(window_, in) || !frame(again)) return whole;
        const LONG x = std::max(0L, in.left - out.left), y = std::max(0L, in.top - out.top);
        const int wide = std::min<int>(in.right - in.left, shown_.Width - x), high = std::min<int>(in.bottom - in.top, shown_.Height - y);
        if (wide < 1 || high < 1) return whole;
        // The presenter may still be drawing the previous one.
        ComPtr<ID3D11Texture2D>& to = inside_[turn_++ % std::size(inside_)];
        D3D11_TEXTURE2D_DESC d{};
        if (to) to->GetDesc(&d);
        if (!to || int(d.Width) != wide || int(d.Height) != high) {
            whole->GetDesc(&d);
            d.Width = UINT(wide), d.Height = UINT(high), d.MipLevels = d.ArraySize = 1, d.Usage = D3D11_USAGE_DEFAULT, d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, d.CPUAccessFlags = d.MiscFlags = 0;
            to.Reset();
            if (FAILED(card_->CreateTexture2D(&d, nullptr, &to))) return whole;
        }
        const D3D11_BOX box{UINT(x), UINT(y), 0, UINT(x + wide), UINT(y + high), 1};
        context_->CopySubresourceRegion(to.Get(), 0, 0, 0, 0, whole.Get(), 0, &box);
        shown_ = {wide, high};
        return to;
    }
    static constexpr auto kFormat = ABI::Windows::Graphics::DirectX::DirectXPixelFormat_B8G8R8A8UIntNormalized;
    static constexpr int kPictures = 3;

    static SizeInt32 size_of(HWND w) {
        RECT r{};
        GetWindowRect(w, &r);
        return {r.right - r.left, r.bottom - r.top};
    }
    bool start(HWND w) {
        stop();
        if (w != window_) window_ = w, item_.Reset();
        ComPtr<capture::IDirect3D11CaptureFramePoolStatics2> pools;
        if ((!item_ && !find_item()) || !factory(L"Windows.Graphics.Capture.Direct3D11CaptureFramePool", pools) || FAILED(item_->get_Size(&size_))) return false;
        placed_ = size_of(w);
        size_.Width = std::max(1, size_.Width), size_.Height = std::max(1, size_.Height);
        if (FAILED(pools->CreateFreeThreaded(device_.Get(), kFormat, kPictures, size_, &pool_)) || FAILED(pool_->CreateCaptureSession(item_.Get(), &session_))) return stop(), false;
        ComPtr<capture::IGraphicsCaptureSession2> pointer;
        ComPtr<capture::IGraphicsCaptureSession3> border;
        if (SUCCEEDED(session_.As(&pointer))) pointer->put_IsCursorCaptureEnabled(FALSE);
        if (SUCCEEDED(session_.As(&border))) border->put_IsBorderRequired(FALSE);
        return SUCCEEDED(session_->StartCapture()) || (stop(), false);
    }
    // Windows 10 refuses windows without a taskbar button, but the item still works once it is removed
    bool find_item() {
        ComPtr<IGraphicsCaptureItemInterop> items;
        if (!factory(L"Windows.Graphics.Capture.GraphicsCaptureItem", items)) return false;
        const auto create = [&] { return SUCCEEDED(items->CreateForWindow(window_, __uuidof(capture::IGraphicsCaptureItem), reinterpret_cast<void**>(item_.ReleaseAndGetAddressOf()))); };
        if (create()) return true;
        ComPtr<ITaskbarList> bar;
        if (FAILED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&bar))) || FAILED(bar->HrInit())) return false;
        bar->AddTab(window_);
        const bool created = create();
        bar->DeleteTab(window_);
        return created;
    }

    HWND window_ = nullptr;
    ComPtr<capture::IGraphicsCaptureItem> item_;
    ComPtr<ID3D11Device> card_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<d3d::IDirect3DDevice> device_;
    std::shared_ptr<void> kept_card_;
    ComPtr<capture::IDirect3D11CaptureFramePool> pool_;
    ComPtr<capture::IGraphicsCaptureSession> session_;
    ComPtr<capture::IDirect3D11CaptureFrame> frame_;
    ComPtr<ID3D11Texture2D> texture_, memory_, inside_[3];
    unsigned turn_ = 0;
    D3D11_TEXTURE2D_DESC in_memory_{};
    SizeInt32 placed_{}, size_{}, shown_{};
    double at_ = 0;
};

using OnProcess = LONG(NTAPI*)(HANDLE);
OnProcess of_ntdll(const char* name) { return reinterpret_cast<OnProcess>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), name))); }

class Program final : public Session {
public:
    ~Program() override {
        if (!shared_) return;
        resume();
        const bool kept = keeper_.joinable();
        shared_->closing = true;
        if (kept) keeper_.detach();  // It finishes closing the game in the background.
        on_main([](Shared& s) { ours_back(s), SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "0"); }, shared_);
    }

    bool start(const Launch& launch, std::string& error, const std::atomic<bool>& abandoned) {
        const Handle job = held(CreateJobObjectW(nullptr, nullptr));
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        // Games can undo the error mode below, and then the message of a crash stays on the screen after they close.
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
        if (!job || !SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof limits)) return error = "job", false;
        shared_ = std::make_shared<Shared>();
        shared_->job = job;
        if ((shared_->fusion = is_fusion(launch.game))) {
            shared_->leaving = true;
            // The monitor would go black. Not for every game: one that can't enter full screen may just close.
            JOBOBJECT_BASIC_UI_RESTRICTIONS kept{JOB_OBJECT_UILIMIT_DISPLAYSETTINGS};
            SetInformationJobObject(job.get(), JobObjectBasicUIRestrictions, &kept, sizeof kept);
        }
        shared_->turn = ++g_launches, shared_->through = launch.through;
        if (!launch.within.empty()) shared_->within = std::filesystem::path(launch.within).make_preferred().wstring() + L"\\";
        FILETIME now{};
        GetSystemTimeAsFileTime(&now);
        shared_->since = ULONGLONG(now.dwHighDateTime) << 32 | now.dwLowDateTime;
        // Keep receiving gamepad input while the game has focus, for the dock button.
        on_main([](Shared&) { g_ours = handle_of(our_window()), SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"); }, shared_);
        if (!capture_.open()) return error = tr("a placa de vídeo não mostra a imagem de outro programa", "the graphics card does not show the picture of another program"), false;
        std::wstring line = quoted(launch.program.wstring()), env = environment(launch.env);
        for (const std::string& a : launch.args) line += L" " + quoted(std::filesystem::path(a).wstring());
        line += unreal_place(launch);
        STARTUPINFOW how{};
        how.cb = sizeof how;
        if (RECT at{}; g_ours && GetWindowRect(g_ours, &at))
            how.dwFlags = STARTF_USEPOSITION | STARTF_USESIZE, how.dwX = DWORD(at.left), how.dwY = DWORD(at.top), how.dwXSize = DWORD(at.right - at.left), how.dwYSize = DWORD(at.bottom - at.top);
        // Its first window opens minimized, and is restored once it's in place. Otherwise it's visible out
        // of CATui until the game responds, which can take seconds. Not needed if we cover the screen, unless
        // the game comes over us (veil).
        if (RECT at{}; g_ours && GetWindowRect(g_ours, &at) && (shared_->fusion || GetSystemMetrics(SM_CMONITORS) > 1 || at.right - at.left < GetSystemMetrics(SM_CXSCREEN) || at.bottom - at.top < GetSystemMetrics(SM_CYSCREEN)) && !launch.through)
            how.dwFlags |= STARTF_USESHOWWINDOW, how.wShowWindow = SW_SHOWMINNOACTIVE;
        PROCESS_INFORMATION made{};
        // Inherited by the game: Windows ends it if it can't start or crashes, without a message of its
        // own that would stay outside of CATui. We say what happened instead.
        const UINT errors = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        const BOOL created = CreateProcessW(launch.program.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW, env.data(),
                                            launch.workdir.empty() ? nullptr : launch.workdir.c_str(), &how, &made);
        const DWORD why = GetLastError();
        SetErrorMode(errors);
        if (!created) {
            log("%s: error %lu of Windows", launch.program.string().c_str(), (unsigned long)why);
            return error = why == ERROR_ELEVATION_REQUIRED ? tr("esse jogo pede administrador: abra ele fora do catui", "this game asks for an administrator: open it outside catui")
                                                           : tr("não deu pra abrir o jogo", "the game could not be opened"), false;
        }
        const Handle process = held(made.hProcess), thread = held(made.hThread);
        // Steam itself, or its messenger, is never ours to close.
        if (!launch.through && !AssignProcessToJobObject(job.get(), made.hProcess)) return TerminateProcess(made.hProcess, 1), error = "job", false;
        keeper_ = std::thread(keep, shared_);
        // Wait until the hooks are installed, so we don't miss the first window.
        while (!shared_->ready) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        for (const bool moves : {true, false})
            if (shared_->fusion) std::thread(veil, shared_, moves).detach();
        if (shared_->fusion) std::thread(follow, shared_).detach();
        ResumeThread(made.hThread);
        auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(launch.wait);
        // Its first pictures can still have its title bar, or another size.
        constexpr auto kSettles = std::chrono::seconds(5);
        std::optional<std::chrono::steady_clock::time_point> appeared;
        while (!abandoned) {
            if (shared_->over) {
                constexpr DWORD kDllMissing = 0xC0000135, kEntryMissing = 0xC0000139;  // ntstatus.h
                DWORD code = 0;
                if (!launch.through) GetExitCodeProcess(process.get(), &code);
                const bool missing = code == kDllMissing || code == kEntryMissing;
                log("%s: closed with %lx", launch.program.string().c_str(), (unsigned long)code);
                const std::lock_guard hold(shared_->lock);
                if (!missing && !shared_->said.empty()) return error = shared_->said, false;
                return error = missing ? tr("falta uma dll do jogo: instale o visual c++ e o directx", "a dll of the game is missing: install visual c++ and directx")
                                       : tr("o jogo fechou antes de aparecer", "the game closed before it appeared"), false;
            }
            // Messages and launchers take their time.
            if (shared_->asks || shared_->behind || shared_->steam_asks) until = std::chrono::steady_clock::now() + std::chrono::duration<double>(launch.wait);
            const auto now = std::chrono::steady_clock::now();
            if (shared_->window && !appeared) appeared = now;
            const bool settled = appeared && ((!shared_->leaving && (shared_->fixed || same_place(shared_->window)) && (shared_->framed || is_bare(shared_->window))) || now - *appeared > kSettles);
            if (const HWND w = shared_->window; settled && ((w == capture_.window() && capture_.on()) || capture_.from(w)) && capture_.next([](double) {})) return ++serial_, true;
            if (std::chrono::steady_clock::now() > until) return error = !shared_->arrived ? tr("a steam não abriu o jogo: veja o que ela diz", "steam did not open the game: see what it says") : tr("o jogo não apareceu", "the game did not appear"), false;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        return false;
    }

    double fps() const override { return 0; }
    double sample_rate() const override { return 0; }

    void step(const Players&, AudioSink&) override {
        shared_->playing = true;
        if (shared_->alone && !covering_) return keys();
        if (const HWND w = shared_->window; w != capture_.window() || !capture_.on()) {
            const bool first = w != capture_.window();
            if (!capture_.from(w) && first) log("the window of the game gives no picture");
        }
        const bool another = capture_.next([&](double at) {
            if (last_ > 0 && at > last_ && pictures_.size() < 4096) pictures_.push_back(float(at - last_));
            last_ = at;
        });
        if (another || heard_ <= 0) heard_ = double(SDL_GetTicksNS()) / 1e9;
        if (another) ++serial_, fresh_ = true;
        if (!gpu_images.load() && (another || pixels_.empty())) read();
        keys();
    }

    Frame frame() const override {
        Frame f;
        f.width = f.stride = capture_.width(), f.height = capture_.height(), f.serial = serial_, f.at = capture_.at(), f.bgra = true;
        if (gpu_images.load()) gpu_ = capture_.image(), f.gpu = gpu_.texture ? &gpu_ : nullptr;
        else if (pixels_.size() == size_t(f.width) * size_t(f.height)) f.pixels = pixels_.data();
        return f;
    }
    Frame grab() override {
        read();
        Frame f = frame();
        f.gpu = nullptr, f.pixels = pixels_.size() == size_t(f.width) * size_t(f.height) ? pixels_.data() : nullptr;
        return f;
    }
    void desktop(const Desktop& d) override {
        const std::lock_guard hold(shared_->lock);
        shared_->picture = {d.left, d.top, d.right, d.bottom};
    }
    bool alone() const override { return shared_->alone; }
    bool goes_alone() const override { return true; }
    bool shows_itself() const override {
        constexpr double kSilent = 1.5;
        return (shared_->took || shared_->framed) && heard_ > 0 && double(SDL_GetTicksNS()) / 1e9 - heard_ > kSilent && same_place(shared_->window);
    }
    bool show_alone(bool on) override {
        const double now = double(SDL_GetTicksNS()) / 1e9;
        const HWND game = shared_->window;
        on = on && same_place(game) && !(shared_->framed && shows_frame(game));
        if (!shared_->alone) {
            if (!on || shared_->paused || shared_->asks) return wanted_ = 0, false;
            if (wanted_ <= 0) wanted_ = now;
            // Wait a little, so a series of short notices doesn't switch back and forth.
            if (now - wanted_ < kSettle) return false;
            shared_->alone = true, covering_ = drawn_ = false;
            arrange(*shared_);
            capture_.stop();
            return true;
        }
        if (on && !covering_) return true;
        // Capture again, draw the first frame while still below the game, and only then go above it.
        // Otherwise the last picture we drew would flash.
        if (!covering_) return covering_ = true, fresh_ = drawn_ = false, wanted_ = now, last_ = 0, true;
        if (!fresh_ && now - wanted_ < kMostWait) return true;
        if (!drawn_) return drawn_ = true, false;
        shared_->alone = covering_ = false, wanted_ = 0;
        arrange(*shared_);
        return false;
    }
    bool running() const override { return !shared_->over; }
    GameShape shape() const override { return GameShape::Program; }
    std::function<std::vector<int>()> processes() const override {
        return [s = shared_] { return processes_in(s->job.get()); };
    }
    void take_pictures(std::vector<float>& since) override { since.clear(), since.swap(pictures_); }

    void pause(bool on) override {
        if (on == shared_->paused) return;
        if (!on) return resume();
        shared_->paused = true, shared_->alone = covering_ = false, wanted_ = 0;
        ours_back(*shared_);  // Do this first, a suspended program doesn't give up focus.
        static const OnProcess stop = of_ntdll("NtSuspendProcess");
        for (const int pid : processes_in(shared_->job.get()))
            if (const Handle p = held(OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, DWORD(pid))); p && stop && stop(p.get()) >= 0) stopped_.push_back(p);
    }

private:
    static constexpr std::pair<int, SDL_Scancode> kOurs[] = {{VK_HOME, SDL_SCANCODE_HOME}, {VK_F8, SDL_SCANCODE_F8}, {VK_F11, SDL_SCANCODE_F11}};
    static constexpr double kSettle = 0.4, kMostWait = 0.4;
    void resume() {
        static const OnProcess go = of_ntdll("NtResumeProcess");
        for (const Handle& p : stopped_)
            if (go) go(p.get());
        stopped_.clear();
        for (size_t i = 0; i < std::size(kOurs); ++i) down_[i] = GetAsyncKeyState(kOurs[i].first) & 0x8000;
        last_ = 0;  // Don't count the time while paused.
        shared_->paused = false;
    }
    void read() {
        if (!capture_.read(pixels_)) pixels_.clear();
    }
    // The game has keyboard focus, so read CATui's hotkeys here and send them as SDL events. They
    // are handled in input.cpp.
    void keys() {
        const HWND front = GetForegroundWindow();
        const bool game = front && process_of(front) == process_of(shared_->window);
        for (size_t i = 0; i < std::size(kOurs); ++i) {
            const bool down = GetAsyncKeyState(kOurs[i].first) & 0x8000;
            if (down == down_[i]) continue;
            down_[i] = down;
            // Pressed in another window, like the key that just closed the dock.
            if (down && !game) continue;
            SDL_Event e{};
            e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            e.key.scancode = kOurs[i].second, e.key.down = down;
            SDL_PushEvent(&e);
        }
    }

    SharedPtr shared_;
    std::thread keeper_;
    Capture capture_;
    std::vector<Handle> stopped_;
    std::vector<uint32_t> pixels_;
    std::vector<float> pictures_;
    mutable GpuImage gpu_;
    std::array<bool, 3> down_{};
    double last_ = 0, wanted_ = 0;  // wanted_: when the current change of show_alone was asked for.
    bool covering_ = false, fresh_ = false, drawn_ = false;
    uint64_t serial_ = 0;
    double heard_ = 0;  // When the last picture came.
};

}  // namespace

std::unique_ptr<Session> open_seamless(const Launch& launch, std::string& error, const std::atomic<bool>& abandoned) {
    auto one = std::make_unique<Program>();
    if (!one->start(launch, error, abandoned)) return nullptr;
    return one;
}
int seamless_host(int, char**) { return 125; }  // Only needed on Linux.

}  // namespace catui
#endif
