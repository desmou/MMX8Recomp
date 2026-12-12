#pragma once
// What Windows does with the screen a window is on (screen_hdr.cpp): for the HDR output of gpu.cpp.

namespace ps2::gs::gpu::screen {

struct Hdr {
    bool on = false;            // Windows shows this screen in HDR (its desktop is HDR10)
    float sdr_white = 80.0f;    // nits of ordinary white on it: the "SDR content brightness" setting of Windows (80 when unknown)
    float peak = 0.0f;          // the screen's reported peak brightness in nits (0 when unknown)
};

// The screen the window `hwnd` (an HWND) is on. Cheap when neither the screen nor the display setup changed since the last call: then
// the last answer. Always {} off Windows.
Hdr query(void *hwnd);

}  // namespace ps2::gs::gpu::screen
