#pragma once
#include "protocol/runtime.hpp"
#include "feature_controls.hpp"
#include <d3d9.h>
#include <cstdint>

namespace pmw3_trainer::ui {
struct SavedAppearance { std::uint32_t light, accent, size_percent, shortcut; };
void ConfigureAppearance(const SavedAppearance& settings);
// Returns false when the owner is publishing; the caller retains its last copy.
bool TryAppearanceSnapshot(SavedAppearance& result);
void ConfigureRenderer(std::uintptr_t device_slot);
void BindFeatureSource(FeatureSource source); // Before activation, immutable callbacks thereafter.
void ActivateRenderer();
void StopRenderer(); // Render thread only; releases backend resources, never hooks.
void DrawRenderer(IDirect3DDevice9* device) noexcept;
void BeforeDeviceRelease(IDirect3DDevice9* device) noexcept;
void BeforeDeviceReset(IDirect3DDevice9* device) noexcept;
void AfterDeviceReset(IDirect3DDevice9* device, HRESULT result) noexcept;
void AfterDevicePresent(IDirect3DDevice9* device, HRESULT result) noexcept;
protocol::RendererStatus RendererSnapshot();
#ifdef PMW3_RENDERER_TEST_SEAMS
void BeginAppearanceWriteForTest();
void EndAppearanceWriteForTest();
void FailNextCaptureForTest();
void FailNextRestoreForTest();
unsigned CapsQueriesForTest();
void ShowMenuForTest(bool visible);
void SetDpiForTest(float dpi);
void SetMissingFontsForTest(unsigned mask);
float MetroScaleForTest();
class MetroUi;
MetroUi& MetroForTest();
#endif
}
