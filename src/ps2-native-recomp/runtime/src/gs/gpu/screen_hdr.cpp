// Whether the screen a window is on is in HDR mode, and how bright Windows makes ordinary white on it (screen_hdr.hpp).
// DXGI names the screen's colour space (HDR10 when Windows' "Use HDR" is on) and its peak; the display configuration API has the
// "SDR content brightness" slider as the SDR white level. dxgi.dll is loaded when first needed, so nothing else links against it.
#include "screen_hdr.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dxgi1_6.h>
#include <cwchar>
#include <vector>

namespace ps2::gs::gpu::screen {
namespace {

IDXGIFactory1 *g_factory = nullptr;
HMONITOR g_monitor = nullptr;
ULONGLONG g_asked = 0;  // GetTickCount64 of the last full look-up
Hdr g_last;

IDXGIFactory1 *make_factory() {
    static HMODULE dxgi = LoadLibraryW(L"dxgi.dll");
    if (!dxgi) return nullptr;
    using Create = HRESULT(WINAPI *)(REFIID, void **);
    const auto create = reinterpret_cast<Create>(reinterpret_cast<void *>(GetProcAddress(dxgi, "CreateDXGIFactory1")));
    IDXGIFactory1 *factory = nullptr;
    if (!create || FAILED(create(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory)))) return nullptr;
    return factory;
}

// The SDR white level of the screen whose GDI name is `device` (\\.\DISPLAY1 ...), in nits; 0 when Windows does not say.
float sdr_white_of(const wchar_t *device) {
    UINT32 paths = 0, modes = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &paths, &modes) != ERROR_SUCCESS) return 0.0f;
    std::vector<DISPLAYCONFIG_PATH_INFO> path(paths);
    std::vector<DISPLAYCONFIG_MODE_INFO> mode(modes);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &paths, path.data(), &modes, mode.data(), nullptr) != ERROR_SUCCESS) return 0.0f;
    for (UINT32 i = 0; i < paths; ++i) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof source;
        source.header.adapterId = path[i].sourceInfo.adapterId;
        source.header.id = path[i].sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS || std::wcscmp(source.viewGdiDeviceName, device) != 0) continue;
        DISPLAYCONFIG_SDR_WHITE_LEVEL white = {};
        white.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL;
        white.header.size = sizeof white;
        white.header.adapterId = path[i].targetInfo.adapterId;
        white.header.id = path[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&white.header) != ERROR_SUCCESS) return 0.0f;
        return static_cast<float>(white.SDRWhiteLevel) * 80.0f / 1000.0f;  // in thousandths of 80 nits
    }
    return 0.0f;
}

Hdr look_up(HMONITOR monitor) {
    Hdr out;
    IDXGIAdapter1 *adapter = nullptr;
    for (UINT a = 0; g_factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
        IDXGIOutput *output = nullptr;
        for (UINT o = 0; adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; ++o) {
            IDXGIOutput6 *output6 = nullptr;
            DXGI_OUTPUT_DESC1 d = {};
            const bool known = SUCCEEDED(output->QueryInterface(__uuidof(IDXGIOutput6), reinterpret_cast<void **>(&output6))) &&
                               SUCCEEDED(output6->GetDesc1(&d));
            if (output6) output6->Release();
            output->Release();
            if (!known || d.Monitor != monitor) continue;
            out.on = d.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
            out.peak = d.MaxLuminance;
            if (const float white = sdr_white_of(d.DeviceName); white > 0.0f) out.sdr_white = white;
            adapter->Release();
            return out;
        }
        adapter->Release();
    }
    return out;
}

}  // namespace

Hdr query(void *hwnd) {
    const HMONITOR monitor = MonitorFromWindow(static_cast<HWND>(hwnd), MONITOR_DEFAULTTONEAREST);
    // A new screen or a changed display setup (Windows' HDR switch, a screen plugged in): ask again; and every 2 seconds, for the
    // brightness slider, which does not always make the factory stale.
    const ULONGLONG now = GetTickCount64();
    if (g_factory && monitor == g_monitor && g_factory->IsCurrent() && now - g_asked < 2000) return g_last;
    g_asked = now;
    if (g_factory && !g_factory->IsCurrent()) {
        g_factory->Release();
        g_factory = nullptr;
    }
    if (!g_factory) g_factory = make_factory();
    g_monitor = monitor;
    g_last = g_factory ? look_up(monitor) : Hdr{};
    return g_last;
}

}  // namespace ps2::gs::gpu::screen

#else

namespace ps2::gs::gpu::screen {
Hdr query(void *) { return {}; }
}  // namespace ps2::gs::gpu::screen

#endif
