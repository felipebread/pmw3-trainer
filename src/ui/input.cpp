#include "input.hpp"
#include "imgui.h"
#include <commctrl.h>
#include <array>
#include <cstring>
#include <intrin.h>
#include <xmmintrin.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);
namespace pmw3_trainer::ui {
volatile LONG input_blocked = 0;
namespace {
enum Word { Installed, Visible, Focused, Blocking, Waiting, Error, Window, Thread, Messages,
            Swallowed, Polls, Controls, Filtered, Captures, FocusLosses, Reserved, Count };
volatile LONG words[Count]{};
HWND window = nullptr, prior_capture = nullptr;
ImGuiContext* context = nullptr;
RECT prior_clip{};
HCURSOR prior_cursor = nullptr;
bool cursor_owned = false, clip_saved = false, waiting = false, activity = false;
std::uint32_t shortcut = protocol::kDefaultOverlayShortcut, shortcut_down = 0;
bool escape_down = false;
bool healthy = true, suspended = false;
bool (*escape_handler)() = nullptr;
volatile LONG stop_requested = 0;
thread_local bool poll_owner = false;
unsigned show_calls = 0, neutral_polls = 0;
struct FloatingPoint {
    alignas(16) unsigned char saved[512];
    FloatingPoint() { _fxsave(saved); __asm fninit
        _mm_setcsr(0x1F80); }
    ~FloatingPoint() { _fxrstor(saved); }
};
void Set(Word word, std::uint32_t value) { InterlockedExchange(&words[word], static_cast<LONG>(value)); }
bool Get(Word word) { return InterlockedCompareExchange(&words[word], 0, 0) != 0; }
bool Owner() { return GetCurrentThreadId() == static_cast<DWORD>(InterlockedCompareExchange(&words[Thread], 0, 0)) && (window || suspended); }
bool Foreground() { return window && GetForegroundWindow() == GetAncestor(window, GA_ROOT) && !IsIconic(window); }
void Block(bool value) { InterlockedExchange(&input_blocked, value ? 1 : 0); Set(Blocking, value); }
void ClearGui() {
    if (!context) return;
    const auto previous = ImGui::GetCurrentContext(); ImGui::SetCurrentContext(context);
    auto& io = ImGui::GetIO(); io.ClearEventsQueue(); io.ClearInputKeys(); io.ClearInputMouse();
    ImGui::SetCurrentContext(previous);
}
void ReleaseCursor(bool restore) {
    if (!cursor_owned) return;
    if (GetCapture() == window) ReleaseCapture();
    if (restore) {
        if (clip_saved) ClipCursor(&prior_clip);
        if (prior_capture && IsWindow(prior_capture) && GetWindowThreadProcessId(prior_capture, nullptr) == GetCurrentThreadId()) SetCapture(prior_capture);
        if (prior_cursor) SetCursor(prior_cursor);
    }
    while (show_calls) { ShowCursor(FALSE); --show_calls; }
    cursor_owned = false; prior_capture = nullptr; clip_saved = false;
}
void Visibility(bool visible, bool restore_cursor = true) {
    if (visible == Get(Visible)) return;
    if (visible && (!Owner() || !Foreground())) return;
    ClearGui();
    if (visible) {
        prior_capture = GetCapture(); clip_saved = GetClipCursor(&prior_clip) != FALSE;
        prior_cursor = GetCursor();
        if (prior_capture == window) ReleaseCapture();
        ClipCursor(nullptr);
        // Balance exactly our increments, including a pre-existing negative count.
        do { ++show_calls; } while (ShowCursor(TRUE) < 0 && show_calls < 64);
        SetCursor(LoadCursorW(nullptr, IDC_ARROW)); cursor_owned = true;
        InterlockedIncrement(&words[Captures]);
    } else ReleaseCursor(restore_cursor && Foreground());
    Set(Visible, visible); waiting = true; neutral_polls = 0; Set(Waiting, 1); Block(true);
}
bool InputMessage(UINT msg) {
    return (msg >= WM_KEYFIRST && msg <= WM_KEYLAST) ||
           (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || msg == WM_INPUT ||
           msg == WM_UNICHAR || msg == WM_APPCOMMAND;
}
LRESULT CALLBACK Subclass(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    FloatingPoint floating;
    if (InterlockedExchange(&stop_requested,0)) { StopInput(); return DefSubclassProc(hwnd,msg,wp,lp); }
    InterlockedIncrement(&words[Messages]);
    const auto previous = ImGui::GetCurrentContext();
    if (context) ImGui::SetCurrentContext(context);
    struct Restore { ImGuiContext* value; ~Restore() { ImGui::SetCurrentContext(value); } } restore{previous};
    if (msg == WM_KILLFOCUS || (msg == WM_ACTIVATEAPP && !wp) || (msg == WM_SIZE && wp == SIZE_MINIMIZED)) {
        if (Get(Visible)) InterlockedIncrement(&words[FocusLosses]);
        Visibility(false, false); ClearGui(); Set(Focused, 0);
    }
    if (msg == WM_NCDESTROY) {
        Visibility(false, false); RemoveWindowSubclass(hwnd, Subclass, reinterpret_cast<UINT_PTR>(&Subclass));
        Set(Installed, 0); window = nullptr; context = nullptr;
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    const bool focused = Foreground(); Set(Focused, focused);
    const bool down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
    const bool up = msg == WM_KEYUP || msg == WM_SYSKEYUP;
    if ((msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) && (wp == VK_TAB || wp == VK_F4))
        return DefSubclassProc(hwnd, msg, wp, lp);
    if ((down || up) && focused && (wp == shortcut || (up && wp == shortcut_down))) {
        if (healthy && context && down && !shortcut_down && !(lp & (1LL << 30))) {
            shortcut_down = static_cast<std::uint32_t>(wp);
            Visibility(!Get(Visible));
        }
        if (up && wp == shortcut_down) shortcut_down = 0;
        InterlockedIncrement(&words[Swallowed]); return 0;
    }
    if ((down || up) && wp == VK_ESCAPE && (Get(Visible) || escape_down)) {
        bool popup = false;
        if (context && Get(Visible)) popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
        if (down && !escape_down && !(lp & (1LL << 30))) {
            if (popup)
                ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp);
            else if (!escape_handler || !escape_handler()) Visibility(false);
        }
        if (up && context && Get(Visible)) ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp);
        escape_down = down; InterlockedIncrement(&words[Swallowed]); return 0;
    }
    if (Get(Visible) && focused && context) {
        ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp);
        if (msg == WM_SETCURSOR && LOWORD(lp) == HTCLIENT) { SetCursor(LoadCursorW(nullptr, IDC_ARROW)); return TRUE; }
    }
    if (focused && Get(Blocking) && InputMessage(msg)) {
        InterlockedIncrement(&words[Swallowed]);
        // DefWindowProc performs required raw-input cleanup without forwarding
        // the packet to the game. Keep system activation/Alt+Tab native.
        return msg == WM_INPUT ? DefWindowProcW(hwnd, msg, wp, lp) : 0;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}
bool NeutralControl(void* control, bool& active) {
    const auto address = reinterpret_cast<std::uintptr_t>(control);
    MEMORY_BASIC_INFORMATION memory{};
    if (!address || address % 4 || VirtualQuery(control, &memory, sizeof(memory)) != sizeof(memory) ||
        memory.State != MEM_COMMIT || (memory.Type != MEM_PRIVATE && memory.Type != MEM_IMAGE) ||
        (memory.Protect != PAGE_READWRITE && !(memory.Type == MEM_IMAGE && memory.Protect == PAGE_WRITECOPY))) return false;
    const auto region = reinterpret_cast<std::uintptr_t>(memory.BaseAddress);
    if (address < region || address - region > memory.RegionSize || memory.RegionSize - (address - region) < 0x38) return false;
    __try {
        auto* fields = static_cast<volatile LONG*>(control);
        active = fields[0x14 / 4] != 0;
        fields[0x14 / 4] = 0; fields[0x18 / 4] = 0;
        for (unsigned offset = 0x24; offset <= 0x34; offset += 4) fields[offset / 4] = 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
}
bool StartInput(HWND hwnd, ImGuiContext* gui) {
    if (window == hwnd && context == gui && !suspended) return true;
    if (!hwnd || !gui || GetWindowThreadProcessId(hwnd, nullptr) != GetCurrentThreadId()) return false;
    const bool resuming = suspended;
    if (resuming && !Owner()) return false;
    if (resuming && window && window != hwnd) {
        RemoveWindowSubclass(window,Subclass,reinterpret_cast<UINT_PTR>(&Subclass));
        window = nullptr;
    } else if (!resuming && window) StopInput();
    window = hwnd; context = gui;
    InterlockedExchange(&stop_requested,0);
    if (!resuming) { healthy = true; Set(Error, 0); }
    if (!SetWindowSubclass(hwnd, Subclass, reinterpret_cast<UINT_PTR>(&Subclass), 0)) {
        Set(Error, GetLastError()); window = nullptr; context = nullptr; return false;
    }
    suspended = false;
    Set(Installed, 1); Set(Window, static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(hwnd)));
    Set(Thread, GetCurrentThreadId()); Set(Focused, Foreground()); return true;
}
void HideInput() { if (Owner()) Visibility(false); }
bool RestoreInputVisibility(bool visible) {
    if (!Owner() || !context || !healthy) return false;
    Visibility(visible); return Get(Visible) == visible;
}
void SuspendInputForDeviceChange() {
    if (!Owner()) return;
    Visibility(false); ReleaseCursor(Foreground()); ClearGui();
    context = nullptr; escape_handler = nullptr; suspended = true;
    // Keep the window subclass/poll owner and neutral-poll progress alive even
    // while no ImGui context exists. A held control must not leak through the gap.
}
void StopInput() {
    if (!Owner()) return;
    Visibility(false); ReleaseCursor(Foreground()); ClearGui();
    if (window) RemoveWindowSubclass(window, Subclass, reinterpret_cast<UINT_PTR>(&Subclass));
    window = nullptr; context = nullptr; shortcut_down = 0; escape_down = false;
    suspended = false; waiting = false; Set(Waiting, 0); Set(Installed, 0); Set(Focused, 0); Block(false);
    escape_handler = nullptr;
}
void RequestStopInput() {
    if (Owner()) { StopInput(); return; }
    InterlockedExchange(&stop_requested,1); Set(Visible,0); Set(Waiting,0); Block(false);
}
bool InputVisible() { return Get(Visible); }
bool SetOverlayShortcut(std::uint32_t key) {
    if (!Owner() || !protocol::ValidOverlayShortcut(key)) return false;
    shortcut = key;
    return true;
}
std::uint32_t OverlayShortcut() { return shortcut; }
void SetInputEscapeHandler(bool (*handler)()) { if (Owner()) escape_handler = handler; }
void BeginInputPoll() {
    InterlockedIncrement(&words[Polls]); poll_owner = Owner();
    if (!poll_owner) return;
    if (InterlockedExchange(&stop_requested,0)) { StopInput(); poll_owner = false; return; }
    activity = false;
    const bool focused = Foreground(); Set(Focused, focused);
    if (!focused) { Visibility(false, false); shortcut_down = 0; escape_down = false; }
    Block(Get(Visible) || waiting);
    if (Get(Visible)) ClipCursor(nullptr);
}
bool EndInputPoll() {
    if (!poll_owner) return false;
    const bool blocked = Get(Blocking);
    if (waiting && !Get(Visible) && Get(Focused)) {
        neutral_polls = activity ? 0 : neutral_polls + 1;
        if (neutral_polls >= 2) { waiting = false; Set(Waiting, 0); Block(false); }
    }
    return blocked;
}
void FilterInputControl(void* control) {
    if (!Owner()) return;
    InterlockedIncrement(&words[Controls]);
    if (InterlockedCompareExchange(&input_blocked, 0, 0) == 0) return;
    bool active = false;
    if (!NeutralControl(control, active)) { healthy = false; Set(Error, ERROR_NOACCESS); HideInput(); return; }
    activity = activity || active; InterlockedIncrement(&words[Filtered]);
}
protocol::InputStatus InputSnapshot() {
    std::array<std::uint32_t, Count> values{};
    for (std::size_t i = 0; i < values.size(); ++i) values[i] = static_cast<std::uint32_t>(InterlockedCompareExchange(&words[i], 0, 0));
    protocol::InputStatus result{}; static_assert(sizeof(result) == sizeof(values));
    std::memcpy(&result, values.data(), sizeof(result)); return result;
}
}
