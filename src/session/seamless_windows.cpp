// Seamless on Windows, for PC games. The game keeps a real borderless window right below CATui's
// and has focus, so it reads input by itself and nothing is injected. CATui stays on top, lets
// clicks through and shows the game with Windows.Graphics.Capture, without leaving the GPU
// (GpuImage). When the dock opens, CATui takes focus and the game is suspended. All processes
// belong to a job object, so the session ends with the last one and none of them outlives CATui.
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
#include <SDL3/SDL.h>
#include <objbase.h>
#include <d3d11_4.h>
#include <dxgi1_2.h>
#include <roapi.h>
#include <shobjidl.h>
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winstring.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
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

// Largest visible window, ignoring splash screens (tool windows) and consoles.
HWND window_of(const std::vector<int>& processes) {
    struct Look { const std::vector<int>& of; HWND found; int64_t area; } look{processes, nullptr, 0};
    EnumWindows([](HWND w, LPARAM at) -> BOOL {
        Look& l = *reinterpret_cast<Look*>(at);
        if (!IsWindowVisible(w) || GetWindow(w, GW_OWNER) || (GetWindowLongW(w, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) || !has(l.of, process_of(w))) return TRUE;
        wchar_t kind[64] = {};
        GetClassNameW(w, kind, 64);
        WINDOWPLACEMENT at_rest{};
        at_rest.length = sizeof at_rest;
        RECT r{};
        if (IsIconic(w) ? GetWindowPlacement(w, &at_rest) : GetWindowRect(w, &r)) if (IsIconic(w)) r = at_rest.rcNormalPosition;
        const int64_t wide = r.right - r.left, high = r.bottom - r.top;
        if (std::wcscmp(kind, L"ConsoleWindowClass") == 0 || wide < 64 || high < 64 || wide * high <= l.area) return TRUE;
        l.found = w, l.area = wide * high;
        return TRUE;
    }, LPARAM(&look));
    return look.found;
}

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

struct Shared {  // Shared by the session, the keeper thread and calls queued for the main thread.
    Handle job;
    std::atomic<HWND> window{nullptr};
    std::atomic<bool> ready{false}, playing{false}, paused{false}, closing{false}, over{false};
    // False if the player switched to another program. We must not steal focus then.
    std::atomic<bool> in_front{true};
};
using SharedPtr = std::shared_ptr<Shared>;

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
    if (s.in_front) {
        ours_over(window, true, s.playing);
        if (mine && s.playing && game) focus(game);
    } else if (SDL_GetWindowFlags(window) & SDL_WINDOW_ALWAYS_ON_TOP) {
        ours_over(window, false, false);
        SetWindowPos(ours, front, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (game) SetWindowPos(game, ours, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }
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

// Makes the game borderless and moves it below CATui. Gives up after kTries if the game resists,
// it's still shown.
struct Placed {
    static constexpr int kTries = 40;
    HWND window = nullptr;
    int tries = 0;
    void keep(HWND w) {
        if (w != window) window = w, tries = 0;
        const HWND ours = g_ours;
        if (!ours || IsHungAppWindow(w) || tries >= kTries) return;
        if (IsIconic(w)) return void(ShowWindowAsync(w, SW_SHOWNOACTIVATE));
        wchar_t kind[8] = {};
        GetClassNameW(w, kind, 8);
        const bool asks = std::wcscmp(kind, L"#32770") == 0;  // Dialogs are only centered.
        RECT to{}, at{};
        POINT corner{};
        if (IsIconic(ours) || !GetClientRect(ours, &to) || !ClientToScreen(ours, &corner) || !GetWindowRect(w, &at)) return;
        OffsetRect(&to, corner.x, corner.y);
        if (asks) {
            const LONG wide = at.right - at.left, high = at.bottom - at.top;
            to.left = (to.left + to.right - wide) / 2, to.top = (to.top + to.bottom - high) / 2, to.right = to.left + wide, to.bottom = to.top + high;
        } else if (const LONG_PTR style = GetWindowLongPtrW(w, GWL_STYLE), bare = (style & ~LONG_PTR(WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MAXIMIZE)) | WS_POPUP; style != bare) {
            SetWindowLongPtrW(w, GWL_STYLE, bare);
            ++tries;
        }
        const bool above = GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TOPMOST;
        if (EqualRect(&to, &at) && !above) return;
        ++tries;
        SetWindowPos(w, HWND_NOTOPMOST, to.left, to.top, to.right - to.left, to.bottom - to.top, SWP_ASYNCWINDOWPOS | SWP_NOACTIVATE | SWP_FRAMECHANGED | (above ? 0 : SWP_NOZORDER));
    }
};

// Reacts to window events right away, so new game windows go below CATui before they are visible.
// Also hides them from the taskbar.
struct Unseen {
    static inline thread_local const SharedPtr* of = nullptr;
    static inline thread_local ITaskbarList* bar = nullptr;
    HWINEVENTHOOK made, focused;
    explicit Unseen(const SharedPtr& s) {
        of = &s;
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_ITaskbarList, reinterpret_cast<void**>(&bar))) && FAILED(bar->HrInit())) bar->Release(), bar = nullptr;
        made = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_SHOW, nullptr, told, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        focused = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, told, 0, 0, WINEVENT_OUTOFCONTEXT);
    }
    ~Unseen() {
        for (const HWINEVENTHOOK h : {made, focused})
            if (h) UnhookWinEvent(h);
        if (bar) bar->Release(), bar = nullptr;
        CoUninitialize();
    }
    static void CALLBACK told(HWINEVENTHOOK, DWORD event, HWND w, LONG object, LONG child, DWORD, DWORD) {
        if (event == EVENT_SYSTEM_FOREGROUND) return on_main(arrange, *of);
        const HWND ours = g_ours;
        if (object != OBJID_WINDOW || child != CHILDID_SELF || !ours || event == EVENT_OBJECT_DESTROY || (*of)->paused || GetAncestor(w, GA_ROOT) != w || !has(processes_in((*of)->job.get()), process_of(w))) return;
        RECT r{};
        if (event == EVENT_OBJECT_CREATE && GetWindowRect(ours, &r)) SetWindowPos(w, nullptr, r.left, r.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        if (event != EVENT_OBJECT_SHOW) return;
        on_main(arrange, *of);
        if (bar) bar->DeleteTab(w);
    }
    void wait(DWORD ms) {
        const ULONGLONG until = GetTickCount64() + ms;
        for (ULONGLONG now; (now = GetTickCount64()) < until;) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, DWORD(until - now), QS_ALLINPUT);
            for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
        }
    }
};

void keep(SharedPtr s) {
    constexpr DWORD kTurn = 50;
    Unseen unseen(s);
    s->ready = true;
    Placed placed;
    for (; !s->closing; unseen.wait(kTurn)) {
        if (s->paused) continue;
        const std::vector<int> all = processes_in(s->job.get());
        if (all.empty()) break;
        const HWND now = s->window, best = window_of(all);
        if (best && best != now) s->window = best;
        on_main(arrange, s);
        if (best) placed.keep(best);
    }
    s->over = true;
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
        stop();
        window_ = w;
        ComPtr<IGraphicsCaptureItemInterop> items;
        ComPtr<capture::IDirect3D11CaptureFramePoolStatics2> pools;
        ComPtr<capture::IGraphicsCaptureItem> item;
        if (!factory(L"Windows.Graphics.Capture.GraphicsCaptureItem", items) || !factory(L"Windows.Graphics.Capture.Direct3D11CaptureFramePool", pools) ||
            FAILED(items->CreateForWindow(w, __uuidof(capture::IGraphicsCaptureItem), reinterpret_cast<void**>(item.GetAddressOf()))) || FAILED(item->get_Size(&size_))) return false;
        size_.Width = std::max(1, size_.Width), size_.Height = std::max(1, size_.Height);
        if (FAILED(pools->CreateFreeThreaded(device_.Get(), kFormat, kPictures, size_, &pool_)) || FAILED(pool_->CreateCaptureSession(item.Get(), &session_))) return stop(), false;
        ComPtr<capture::IGraphicsCaptureSession2> pointer;
        ComPtr<capture::IGraphicsCaptureSession3> border;
        if (SUCCEEDED(session_.As(&pointer))) pointer->put_IsCursorCaptureEnabled(FALSE);
        if (SUCCEEDED(session_.As(&border))) border->put_IsBorderRequired(FALSE);
        return SUCCEEDED(session_->StartCapture()) || (stop(), false);
    }
    HWND window() const { return window_; }

    // Gets the latest frame, if there is a new one. `came` is called with the time of every frame
    // received.
    template <class F> bool next(F&& came) {
        bool another = false;
        for (ComPtr<capture::IDirect3D11CaptureFrame> f; pool_ && SUCCEEDED(pool_->TryGetNextFrame(&f)) && f;) {
            SizeInt32 size{};
            ABI::Windows::Foundation::TimeSpan at{};
            f->get_ContentSize(&size), f->get_SystemRelativeTime(&at);
            if (size.Width < 1 || size.Height < 1) { close(f); continue; }
            // This frame is cropped or padded, the next one will have the right size.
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
            frame_ = f, texture_ = texture, shown_ = size, at_ = double(at.Duration) / 1e7;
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
    static constexpr auto kFormat = ABI::Windows::Graphics::DirectX::DirectXPixelFormat_B8G8R8A8UIntNormalized;
    static constexpr int kPictures = 3;

    void stop() { close(session_), close(pool_); }

    HWND window_ = nullptr;
    ComPtr<ID3D11Device> card_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<d3d::IDirect3DDevice> device_;
    std::shared_ptr<void> kept_card_;
    ComPtr<capture::IDirect3D11CaptureFramePool> pool_;
    ComPtr<capture::IGraphicsCaptureSession> session_;
    ComPtr<capture::IDirect3D11CaptureFrame> frame_;
    ComPtr<ID3D11Texture2D> texture_, memory_;
    D3D11_TEXTURE2D_DESC in_memory_{};
    SizeInt32 size_{}, shown_{};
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
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!job || !SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof limits)) return error = "job", false;
        shared_ = std::make_shared<Shared>();
        shared_->job = job;
        // Keep receiving gamepad input while the game has focus, for the dock button.
        on_main([](Shared&) { g_ours = handle_of(our_window()), SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"); }, shared_);
        if (!capture_.open()) return error = tr("a placa de vídeo não mostra a imagem de outro programa", "the graphics card does not show the picture of another program"), false;
        std::wstring line = quoted(launch.program.wstring()), env = environment(launch.env);
        for (const std::string& a : launch.args) line += L" " + quoted(std::filesystem::path(a).wstring());
        STARTUPINFOW how{};
        how.cb = sizeof how;
        if (RECT at{}; g_ours && GetWindowRect(g_ours, &at))
            how.dwFlags = STARTF_USEPOSITION | STARTF_USESIZE, how.dwX = DWORD(at.left), how.dwY = DWORD(at.top), how.dwXSize = DWORD(at.right - at.left), how.dwYSize = DWORD(at.bottom - at.top);
        PROCESS_INFORMATION made{};
        if (!CreateProcessW(launch.program.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT, env.data(),
                            launch.workdir.empty() ? nullptr : launch.workdir.c_str(), &how, &made)) {
            const DWORD why = GetLastError();
            log("%s: error %lu of Windows", launch.program.string().c_str(), (unsigned long)why);
            return error = why == ERROR_ELEVATION_REQUIRED ? tr("esse jogo pede administrador: abra ele fora do catui", "this game asks for an administrator: open it outside catui")
                                                           : tr("não deu pra abrir o jogo", "the game could not be opened"), false;
        }
        const Handle process = held(made.hProcess), thread = held(made.hThread);
        if (!AssignProcessToJobObject(job.get(), made.hProcess)) return TerminateProcess(made.hProcess, 1), error = "job", false;
        keeper_ = std::thread(keep, shared_);
        // Wait until the hooks are installed, so we don't miss the first window.
        while (!shared_->ready) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        ResumeThread(made.hThread);
        const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(launch.wait);
        while (!abandoned) {
            if (shared_->over) return error = tr("o jogo fechou antes de aparecer", "the game closed before it appeared"), false;
            if (const HWND w = shared_->window; w && (w == capture_.window() || capture_.from(w)) && capture_.next([](double) {})) return ++serial_, true;
            if (std::chrono::steady_clock::now() > until) return error = tr("o jogo não apareceu", "the game did not appear"), false;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        return false;
    }

    double fps() const override { return 0; }
    double sample_rate() const override { return 0; }

    void step(const Players&, AudioSink&) override {
        shared_->playing = true;
        if (const HWND w = shared_->window; w != capture_.window() && !capture_.from(w)) log("the window of the game gives no picture");
        const bool another = capture_.next([&](double at) {
            if (last_ > 0 && at > last_ && pictures_.size() < 4096) pictures_.push_back(float(at - last_));
            last_ = at;
        });
        if (another) ++serial_;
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
    bool goes_alone() const override { return true; }
    bool running() const override { return !shared_->over; }
    bool fills() const override { return true; }
    std::function<std::vector<int>()> processes() const override {
        return [s = shared_] { return processes_in(s->job.get()); };
    }
    void take_pictures(std::vector<float>& since) override { since.clear(), since.swap(pictures_); }

    void pause(bool on) override {
        if (on == shared_->paused) return;
        if (!on) return resume();
        shared_->paused = true;
        ours_back(*shared_);  // Do this first, a suspended program doesn't give up focus.
        static const OnProcess stop = of_ntdll("NtSuspendProcess");
        for (const int pid : processes_in(shared_->job.get()))
            if (const Handle p = held(OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, DWORD(pid))); p && stop && stop(p.get()) >= 0) stopped_.push_back(p);
    }

private:
    void resume() {
        static const OnProcess go = of_ntdll("NtResumeProcess");
        for (const Handle& p : stopped_)
            if (go) go(p.get());
        stopped_.clear();
        last_ = 0;  // Don't count the time while paused.
        shared_->paused = false;
    }
    void read() {
        if (!capture_.read(pixels_)) pixels_.clear();
    }
    // The game has keyboard focus, so read CATui's hotkeys here and send them as SDL events. They
    // are handled in input.cpp.
    void keys() {
        static constexpr std::pair<int, SDL_Scancode> kOurs[] = {{VK_HOME, SDL_SCANCODE_HOME}, {VK_F8, SDL_SCANCODE_F8}, {VK_F11, SDL_SCANCODE_F11}};
        const HWND front = GetForegroundWindow();
        const bool game = front && process_of(front) == process_of(shared_->window);
        for (size_t i = 0; i < std::size(kOurs); ++i) {
            const bool down = game && (GetAsyncKeyState(kOurs[i].first) & 0x8000);
            if (down == down_[i]) continue;
            down_[i] = down;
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
    double last_ = 0;
    uint64_t serial_ = 0;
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
