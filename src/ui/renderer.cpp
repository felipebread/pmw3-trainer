#include "renderer.hpp"
#include "input.hpp"
#include "metro.hpp"
#include "render_profile.hpp"
#include "imgui.h"
#include "backends/imgui_impl_dx9.h"
#include "backends/imgui_impl_win32.h"
#include <intrin.h>
#include <xmmintrin.h>
#include <array>
#include <cstring>

namespace pmw3_trainer::ui {
namespace {
using protocol::RendererStage;
enum Word { Stage, Error, Device, Window, Thread, Frames, Draws, Presents, Resets, ResetOk, ResetFailed,
            LostFrames, StateFailed, DeviceChanges, Width, Height, FontFallbacks, FontReserved,
            DeviceReleases, ReleaseTeardowns, ReleaseErrors, ReleaseReserved,
            ClientWidth, ClientHeight, ReportedDpi, UiSizePercent, UiScaleEighths, LayoutReserved, Count };
volatile LONG words[Count]{};
volatile LONG enabled = 0;
std::uintptr_t device_slot = 0;
IDirect3DDevice9* bound_device = nullptr; // Backend owns the one retained device reference.
ImGuiContext* context = nullptr;
HWND window = nullptr;
volatile LONG owner_thread = 0;
LARGE_INTEGER last_tick{}, frequency{};
thread_local bool busy = false;
IDirect3DDevice9* caps_device = nullptr; // Identity only, no retained reference.
DWORD cached_target_count = 0;
MetroUi metro;
volatile LONG appearance_words[4]{0, kDefaultMetroAccent, 100, protocol::kDefaultOverlayShortcut};
volatile LONG appearance_sequence = 0;
bool restore_menu = false;
bool EscapeMetro() { return metro.Escape(); }
#ifdef PMW3_RENDERER_TEST_SEAMS
bool fail_capture = false, fail_restore = false;
unsigned caps_queries = 0;
bool show_menu_for_test = false;
float dpi_for_test = 0;
unsigned missing_fonts_for_test = 0;
#endif

void Set(Word word, std::uint32_t value) { InterlockedExchange(&words[word], static_cast<LONG>(value)); }
void PublishAppearance() {
    const auto& settings = metro.Settings();
    InterlockedIncrement(&appearance_sequence);
    MemoryBarrier();
    InterlockedExchange(&appearance_words[0],settings.light ? 1 : 0);
    InterlockedExchange(&appearance_words[1],settings.accent);
    InterlockedExchange(&appearance_words[2],settings.size_percent);
    InterlockedExchange(&appearance_words[3],static_cast<LONG>(settings.shortcut));
    MemoryBarrier();
    InterlockedIncrement(&appearance_sequence);
}
void State(RendererStage stage, HRESULT error = S_OK) {
    Set(Error, static_cast<std::uint32_t>(error)); Set(Stage, static_cast<std::uint32_t>(stage));
}
void RestoreFault() {
    StopInput();
    InterlockedIncrement(&words[StateFailed]); State(RendererStage::Faulted, E_FAIL); InterlockedExchange(&enabled, 0);
}
struct FloatingPoint {
    alignas(16) unsigned char saved[512];
    FloatingPoint() {
        _fxsave(saved);
        __asm fninit
        _mm_setcsr(0x1F80);
    }
    ~FloatingPoint() { _fxrstor(saved); }
};
template<class T> struct Com {
    T* value = nullptr;
    ~Com() { if (value) value->Release(); }
};

// D3DSBT_ALL does not retain render targets/depth surfaces. Save them explicitly.
// Capture before backend initialization/NewFrame as well as drawing.
struct GraphicsState {
    IDirect3DDevice9* device;
    Com<IDirect3DStateBlock9> block;
    std::array<Com<IDirect3DSurface9>, 4> targets;
    Com<IDirect3DSurface9> depth;
    D3DMATRIX world{}, view{}, projection{};
    DWORD target_count = 0;
    bool valid = false;
    GraphicsState(IDirect3DDevice9* value, DWORD count) : device(value), target_count(count) {
        RenderProfileTimer capture(RenderStage::Capture);
#ifdef PMW3_RENDERER_TEST_SEAMS
        if (fail_capture) { fail_capture = false; return; }
#endif
        if (target_count == 0 || FAILED(device->CreateStateBlock(D3DSBT_ALL, &block.value)) ||
            FAILED(block.value->Capture()) || FAILED(device->GetTransform(D3DTS_WORLD, &world)) ||
            FAILED(device->GetTransform(D3DTS_VIEW, &view)) || FAILED(device->GetTransform(D3DTS_PROJECTION, &projection))) return;
        for (DWORD index = 0; index < target_count; ++index) {
            const auto hr = device->GetRenderTarget(index, &targets[index].value);
            if (FAILED(hr) && hr != D3DERR_NOTFOUND) return;
        }
        const auto hr = device->GetDepthStencilSurface(&depth.value);
        if (FAILED(hr) && hr != D3DERR_NOTFOUND) return;
        valid = targets[0].value != nullptr;
    }
    bool Restore() {
        RenderProfileTimer restore(RenderStage::Restore);
        if (!valid) return false;
        bool ok = SUCCEEDED(device->SetDepthStencilSurface(nullptr));
        for (DWORD index = 1; index < target_count; ++index) ok = SUCCEEDED(device->SetRenderTarget(index, nullptr)) && ok;
        ok = SUCCEEDED(device->SetRenderTarget(0, targets[0].value)) && ok;
        for (DWORD index = 1; index < target_count; ++index) ok = SUCCEEDED(device->SetRenderTarget(index, targets[index].value)) && ok;
        ok = SUCCEEDED(device->SetDepthStencilSurface(depth.value)) && ok;
        ok = SUCCEEDED(block.value->Apply()) && ok;
        ok = SUCCEEDED(device->SetTransform(D3DTS_WORLD, &world)) && ok;
        ok = SUCCEEDED(device->SetTransform(D3DTS_VIEW, &view)) && ok;
        ok = SUCCEEDED(device->SetTransform(D3DTS_PROJECTION, &projection)) && ok;
        valid = false;
#ifdef PMW3_RENDERER_TEST_SEAMS
        if (fail_restore) { fail_restore = false; ok = false; }
#endif
        return ok;
    }
    ~GraphicsState() { if (valid && !Restore()) RestoreFault(); }
};

void Shutdown(bool device_change = false) {
    if (device_change) SuspendInputForDeviceChange(); else StopInput();
    if (!context) return;
    metro.Shutdown();
    const auto previous = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(context);
    if (ImGui::GetIO().BackendRendererUserData) ImGui_ImplDX9_Shutdown();
    if (ImGui::GetIO().BackendPlatformUserData) ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext(context);
    ImGui::SetCurrentContext(previous == context ? nullptr : previous);
    context = nullptr; bound_device = nullptr; window = nullptr;
}

void Draw(IDirect3DDevice9* device) {
    if (InterlockedCompareExchange(&enabled, 0, 0) == 0 || busy) return;
    IDirect3DDevice9* expected = nullptr; SIZE_T read = 0;
    if (!device_slot || !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(device_slot),
        &expected, sizeof(expected), &read) || read != sizeof(expected) || device != expected || !device) return;
    InterlockedIncrement(&words[Frames]);
    const DWORD thread = GetCurrentThreadId();
    const auto owner = static_cast<DWORD>(InterlockedCompareExchange(&owner_thread, 0, 0));
    if (owner != 0 && owner != thread) return;
    busy = true;
    struct Exit { ~Exit() { busy = false; } } exit;
    const auto cooperative = device->TestCooperativeLevel();
    if (FAILED(cooperative)) { InterlockedIncrement(&words[LostFrames]); State(RendererStage::Lost, cooperative); return; }
    D3DDEVICE_CREATION_PARAMETERS creation{};
    DWORD pid = 0;
    if (FAILED(device->GetCreationParameters(&creation)) || !IsWindow(creation.hFocusWindow) ||
        GetWindowThreadProcessId(creation.hFocusWindow, &pid) != thread || pid != GetCurrentProcessId()) {
        State(RendererStage::Unsupported, E_INVALIDARG); return;
    }
    if (IsIconic(creation.hFocusWindow)) { State(RendererStage::Suspended); return; }
    InterlockedExchange(&owner_thread, static_cast<LONG>(thread)); Set(Thread, thread);
    if (caps_device != device) {
        D3DCAPS9 caps{};
#ifdef PMW3_RENDERER_TEST_SEAMS
        ++caps_queries;
#endif
        const auto result = device->GetDeviceCaps(&caps);
        if (FAILED(result)) { InterlockedIncrement(&words[StateFailed]); State(RendererStage::Suspended, result); return; }
        cached_target_count = caps.NumSimultaneousRTs < 4 ? caps.NumSimultaneousRTs : 4;
        caps_device = device;
    }
    Com<IDirect3DSurface9> backbuffer;
    D3DSURFACE_DESC desc{};
    if (FAILED(device->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&backbuffer.value)) ||
        FAILED(backbuffer.value->GetDesc(&desc))) { State(RendererStage::Lost,D3DERR_DEVICELOST); return; }
    Set(Width,desc.Width); Set(Height,desc.Height);
    RECT client{};
    const ImVec2 client_size = GetClientRect(creation.hFocusWindow,&client) && client.right > 0 && client.bottom > 0 ?
        ImVec2(static_cast<float>(client.right),static_cast<float>(client.bottom)) :
        ImVec2(static_cast<float>(desc.Width),static_cast<float>(desc.Height));
    float dpi = WindowDpi(creation.hFocusWindow);
#ifdef PMW3_RENDERER_TEST_SEAMS
    if (dpi_for_test > 0) dpi = dpi_for_test;
#endif
    Set(ClientWidth,static_cast<std::uint32_t>(client_size.x)); Set(ClientHeight,static_cast<std::uint32_t>(client_size.y));
    Set(ReportedDpi,static_cast<std::uint32_t>(dpi));
    auto publish_layout = [&] {
        metro.UpdateLayout(client_size);
        Set(UiSizePercent,static_cast<std::uint32_t>(metro.Settings().size_percent));
        Set(UiScaleEighths,static_cast<std::uint32_t>(metro.Layout().scale*8));
    };
    if (context && bound_device == device) {
        if (restore_menu && RestoreInputVisibility(true)) restore_menu = false;
        publish_layout();
    }
    bool menu_visible = InputVisible();
#ifdef PMW3_RENDERER_TEST_SEAMS
    menu_visible = menu_visible || show_menu_for_test;
#endif
    if (context && bound_device == device && !menu_visible) {
        // Input polling/window routing remain installed independently. Keep
        // copied statuses/receipts current without touching graphics state or
        // running an empty ImGui/backend frame. First initialization and every
        // visible frame retain both full state blocks.
        metro.Controls().Refresh(GetTickCount64());
        State(RendererStage::Ready); return;
    }
    GraphicsState graphics(device, cached_target_count);
    // Capture is read-only. A transient capture failure has changed no device
    // state, so skip this frame and retry instead of quarantining the session.
    if (!graphics.valid) { InterlockedIncrement(&words[StateFailed]); State(RendererStage::Suspended, E_FAIL); return; }
    const auto previous_context = ImGui::GetCurrentContext();
    struct RestoreContext { ImGuiContext* previous; ~RestoreContext() { ImGui::SetCurrentContext(previous); } } restore{previous_context};
    if (context && bound_device != device) {
        restore_menu = restore_menu || InputVisible(); Shutdown(true); InterlockedIncrement(&words[DeviceChanges]);
    }
    if (!context) {
        RenderProfileTimer initialize(RenderStage::Initialize);
        context = ImGui::CreateContext(); ImGui::SetCurrentContext(context);
        auto& io = ImGui::GetIO(); io.IniFilename = nullptr; io.LogFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NoMouseCursorChange;
#ifdef PMW3_RENDERER_TEST_SEAMS
        metro.missing_fonts_for_test = missing_fonts_for_test;
#endif
        if (!metro.Initialize(context)) {
            Shutdown(); State(RendererStage::Faulted, E_OUTOFMEMORY); InterlockedExchange(&enabled, 0); return;
        }
        Set(FontFallbacks,metro.FontFallbacks());
        if (!ImGui_ImplWin32_Init(creation.hFocusWindow) || !ImGui_ImplDX9_Init(device)) {
            Shutdown(); State(RendererStage::Faulted, E_FAIL); InterlockedExchange(&enabled, 0); return;
        }
        bound_device = device; window = creation.hFocusWindow;
        if (!StartInput(window, context)) {
            Shutdown(); State(RendererStage::Faulted, E_FAIL); InterlockedExchange(&enabled, 0); return;
        }
        SetOverlayShortcut(metro.Settings().shortcut);
        SetInputEscapeHandler(EscapeMetro);
        if (restore_menu && RestoreInputVisibility(true)) restore_menu = false;
        publish_layout();
        QueryPerformanceFrequency(&frequency); QueryPerformanceCounter(&last_tick);
        Set(Device, static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(device)));
        Set(Window, static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(window)));
    }
    ImGui::SetCurrentContext(context);
    if (FAILED(device->SetDepthStencilSurface(nullptr))) return;
    for (DWORD index = 1; index < graphics.target_count; ++index) if (FAILED(device->SetRenderTarget(index, nullptr))) return;
    if (FAILED(device->SetRenderTarget(0, backbuffer.value))) return;
    device->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
        D3DCOLORWRITEENABLE_BLUE | D3DCOLORWRITEENABLE_ALPHA);
    device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    device->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
    device->SetStreamSourceFreq(0, 1);
    D3DVIEWPORT9 viewport{0, 0, desc.Width, desc.Height, 0, 1}; device->SetViewport(&viewport);
    {
    RenderProfileTimer ui_build(RenderStage::UiBuild);
    if (!ImGui_ImplDX9_CreateDeviceObjects()) { StopInput(); State(RendererStage::Faulted, E_FAIL); InterlockedExchange(&enabled, 0); return; }
    ImGui_ImplDX9_NewFrame();
    menu_visible = InputVisible();
#ifdef PMW3_RENDERER_TEST_SEAMS
    menu_visible = menu_visible || show_menu_for_test;
#endif
    if (menu_visible) ImGui_ImplWin32_NewFrame();
    auto& io = ImGui::GetIO(); io.DisplaySize = ImVec2(static_cast<float>(desc.Width), static_cast<float>(desc.Height));
    io.DisplaySize = client_size;
    LARGE_INTEGER now{}; QueryPerformanceCounter(&now);
    io.DeltaTime = static_cast<float>(static_cast<double>(now.QuadPart - last_tick.QuadPart) / static_cast<double>(frequency.QuadPart));
    if (io.DeltaTime <= 0 || io.DeltaTime > 1) io.DeltaTime = 1.0f / 60.0f;
    last_tick = now;
    ImGui::NewFrame();
    const double animation_seconds = static_cast<double>(now.QuadPart)/static_cast<double>(frequency.QuadPart);
    metro.Draw(menu_visible, io.DisplaySize, animation_seconds);
    SetOverlayShortcut(metro.Settings().shortcut);
    PublishAppearance();
    Set(UiSizePercent,static_cast<std::uint32_t>(metro.Settings().size_percent));
    Set(UiScaleEighths,static_cast<std::uint32_t>(metro.Layout().scale*8));
    ImGui::Render();
    auto* data = ImGui::GetDrawData();
    // Win32 input is in client coordinates; DX9's pinned backend renders in
    // backbuffer coordinates and does not apply DisplayFramebufferScale.
    const ImVec2 scale(static_cast<float>(desc.Width) / data->DisplaySize.x,
                       static_cast<float>(desc.Height) / data->DisplaySize.y);
    if (scale.x != 1.0f || scale.y != 1.0f) {
        data->ScaleClipRects(scale);
        for (auto* list : data->CmdLists) for (auto& vertex : list->VtxBuffer) {
            vertex.pos.x *= scale.x; vertex.pos.y *= scale.y;
        }
        data->DisplaySize = ImVec2(static_cast<float>(desc.Width), static_cast<float>(desc.Height));
    }
    }
    {
    RenderProfileTimer backend(RenderStage::Backend);
    if (SUCCEEDED(device->BeginScene())) {
        ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
        const auto end = device->EndScene();
        if (SUCCEEDED(end)) { InterlockedIncrement(&words[Draws]); State(RendererStage::Ready); }
        else State(RendererStage::Lost, end);
    } else State(RendererStage::Suspended, D3DERR_INVALIDCALL);
    }
    if (!graphics.Restore()) {
        RestoreFault();
    }
}
}

void ConfigureRenderer(std::uintptr_t slot) { device_slot = slot; caps_device = nullptr; cached_target_count = 0; State(protocol::RendererStage::Dormant); }
void ConfigureAppearance(const SavedAppearance& settings) {
    auto& current = metro.Settings();
    current.light = settings.light != 0; current.accent = static_cast<int>(settings.accent);
    current.size_percent = static_cast<int>(settings.size_percent); current.shortcut = settings.shortcut;
    PublishAppearance();
}
bool TryAppearanceSnapshot(SavedAppearance& result) {
    const LONG before = InterlockedCompareExchange(&appearance_sequence,0,0);
    if (before & 1) return false;
    SavedAppearance copy{};
    copy.light = static_cast<std::uint32_t>(InterlockedCompareExchange(&appearance_words[0],0,0));
    copy.accent = static_cast<std::uint32_t>(InterlockedCompareExchange(&appearance_words[1],0,0));
    copy.size_percent = static_cast<std::uint32_t>(InterlockedCompareExchange(&appearance_words[2],0,0));
    copy.shortcut = static_cast<std::uint32_t>(InterlockedCompareExchange(&appearance_words[3],0,0));
    MemoryBarrier();
    if (before != InterlockedCompareExchange(&appearance_sequence,0,0)) return false;
    result = copy;
    return true;
}
void BindFeatureSource(FeatureSource source) { metro.Controls().Bind(source); }
void ActivateRenderer() { State(protocol::RendererStage::Watching); InterlockedExchange(&enabled, 1); }
void StopRenderer() { InterlockedExchange(&enabled, 0); Shutdown(); restore_menu = false; caps_device = nullptr; cached_target_count = 0; State(protocol::RendererStage::Dormant); }
void DrawRenderer(IDirect3DDevice9* device) noexcept {
    FloatingPoint floating;
    RenderProfileTimer frame(RenderStage::Frame);
    try { Draw(device); } catch (...) { StopInput(); InterlockedExchange(&enabled, 0); State(protocol::RendererStage::Faulted, E_OUTOFMEMORY); }
}
void BeforeDeviceRelease(IDirect3DDevice9* device) noexcept {
    InterlockedIncrement(&words[DeviceReleases]);
    if (!device) return;
    const auto owner = static_cast<DWORD>(InterlockedCompareExchange(&owner_thread,0,0));
    if (GetCurrentThreadId() != owner) {
        // Consult published identity only. Context and backend pointers belong
        // exclusively to the render owner, even on the unsupported fault path.
        if (static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(device)) !=
            static_cast<std::uint32_t>(InterlockedCompareExchange(&words[Device],0,0))) return;
        InterlockedIncrement(&words[ReleaseErrors]); InterlockedExchange(&enabled,0);
        RequestStopInput(); State(RendererStage::Unsupported,E_UNEXPECTED); return;
    }
    if (!context || device != bound_device) return;
    if (busy) {
        // Unsupported lifecycle. Never perform COM teardown from another thread.
        InterlockedIncrement(&words[ReleaseErrors]); InterlockedExchange(&enabled,0);
        RequestStopInput();
        State(RendererStage::Unsupported,E_UNEXPECTED); return;
    }
    FloatingPoint floating;
    try {
        restore_menu = restore_menu || InputVisible();
        Shutdown(true); caps_device = nullptr; cached_target_count = 0;
        InterlockedIncrement(&words[ReleaseTeardowns]); InterlockedIncrement(&words[DeviceChanges]);
        Set(Device,0); Set(Window,0); Set(Width,0); Set(Height,0);
        Set(ClientWidth,0); Set(ClientHeight,0); Set(ReportedDpi,0); Set(UiScaleEighths,0);
        if (InterlockedCompareExchange(&enabled,0,0)) State(RendererStage::Watching);
    } catch (...) {
        restore_menu = false; InterlockedIncrement(&words[ReleaseErrors]); InterlockedExchange(&enabled,0);
        State(RendererStage::Faulted,E_FAIL);
    }
}
void BeforeDeviceReset(IDirect3DDevice9* device) noexcept {
    InterlockedIncrement(&words[Resets]);
    if (GetCurrentThreadId() != static_cast<DWORD>(InterlockedCompareExchange(&owner_thread, 0, 0)) ||
        device != bound_device || !context) return;
    FloatingPoint floating; const auto previous = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(context); ImGui_ImplDX9_InvalidateDeviceObjects(); ImGui::SetCurrentContext(previous);
    if (InterlockedCompareExchange(&enabled, 0, 0) != 0) State(protocol::RendererStage::Lost);
}
void AfterDeviceReset(IDirect3DDevice9*, HRESULT result) noexcept {
    InterlockedIncrement(&words[SUCCEEDED(result) ? ResetOk : ResetFailed]);
    if (InterlockedCompareExchange(&enabled, 0, 0) == 0) return;
    State(SUCCEEDED(result) ? protocol::RendererStage::Watching : protocol::RendererStage::Lost, result);
}
void AfterDevicePresent(IDirect3DDevice9* device, HRESULT result) noexcept {
    InterlockedIncrement(&words[Presents]);
    if (result == D3DERR_DEVICELOST || result == D3DERR_DEVICENOTRESET) {
        if (GetCurrentThreadId() == static_cast<DWORD>(InterlockedCompareExchange(&owner_thread, 0, 0)) && device == bound_device && context) {
            FloatingPoint floating; const auto previous = ImGui::GetCurrentContext(); ImGui::SetCurrentContext(context);
            ImGui_ImplDX9_InvalidateDeviceObjects(); ImGui::SetCurrentContext(previous);
        }
        if (InterlockedCompareExchange(&enabled, 0, 0) != 0) State(protocol::RendererStage::Lost, result);
    }
}
protocol::RendererStatus RendererSnapshot() {
    std::array<std::uint32_t, Count> values{};
    for (std::size_t index = 0; index < values.size(); ++index) values[index] = static_cast<std::uint32_t>(InterlockedCompareExchange(&words[index], 0, 0));
    protocol::RendererStatus result{}; static_assert(sizeof(result) == sizeof(values));
    std::memcpy(&result, values.data(), sizeof(result)); return result;
}
#ifdef PMW3_RENDERER_TEST_SEAMS
void BeginAppearanceWriteForTest() { InterlockedIncrement(&appearance_sequence); }
void EndAppearanceWriteForTest() { InterlockedIncrement(&appearance_sequence); }
void FailNextCaptureForTest() { fail_capture = true; }
void FailNextRestoreForTest() { fail_restore = true; }
unsigned CapsQueriesForTest() { return caps_queries; }
void ShowMenuForTest(bool visible) { show_menu_for_test = visible; }
void SetDpiForTest(float dpi) { dpi_for_test = dpi; }
void SetMissingFontsForTest(unsigned mask) { missing_fonts_for_test = mask; }
float MetroScaleForTest() { return metro.Layout().scale; }
MetroUi& MetroForTest() { return metro; }
#endif
}
