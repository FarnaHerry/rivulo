#pragma once

#include <windows.h>
#include <dwmapi.h>

namespace rivulo {
// ShowWindow and activation must run normally so HuxerUI schedules its first
// paint. Keep only the compositor output hidden until the swap chain presents.
class FirstFrame {
    bool cloaked_ = false;
    UINT_PTR timer() const { return reinterpret_cast<UINT_PTR>(this); }

public:
    void prepare(HWND window) {
        // Fail open if the system cannot cloak or the renderer never presents.
        if (!SetTimer(window, timer(), 2000, nullptr)) return;
        const BOOL hide = TRUE;
        cloaked_ = SUCCEEDED(DwmSetWindowAttribute(window, DWMWA_CLOAK, &hide, sizeof(hide)));
        if (!cloaked_) KillTimer(window, timer());
    }

    void reveal(HWND window) {
        if (!cloaked_) return;
        const BOOL hide = FALSE;
        if (SUCCEEDED(DwmSetWindowAttribute(window, DWMWA_CLOAK, &hide, sizeof(hide)))) {
            cloaked_ = false;
            KillTimer(window, timer());
        }
    }

    bool onTimer(HWND window, WPARAM id) {
        if (id != timer()) return false;
        reveal(window);
        return true;
    }
};
}
