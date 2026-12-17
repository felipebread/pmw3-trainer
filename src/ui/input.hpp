#pragma once
#include "protocol/runtime.hpp"
#include "protocol/shortcut.hpp"
#include <Windows.h>
struct ImGuiContext;
namespace pmw3_trainer::ui {
extern volatile LONG input_blocked;
bool StartInput(HWND window, ImGuiContext* context);
void StopInput();
void SuspendInputForDeviceChange(); // Owner: detach GUI/cursor, retain subclass and held-release guard.
void RequestStopInput(); // Cross-thread fault signal; owner performs window/cursor cleanup.
void HideInput();
bool RestoreInputVisibility(bool visible); // Owner thread; false means retry when foreground.
bool InputVisible();
bool SetOverlayShortcut(std::uint32_t key); // Owner thread; accepts catalog entries only.
std::uint32_t OverlayShortcut();
void SetInputEscapeHandler(bool (*handler)()); // Owner thread; optional UI menu/popup close.
void BeginInputPoll();
bool EndInputPoll();
void FilterInputControl(void* control);
protocol::InputStatus InputSnapshot();
}
