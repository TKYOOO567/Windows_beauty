#pragma once

#include <windows.h>

namespace lume::surface_z_order {

inline bool IsTopmost(HWND window) {
    return (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
}

inline bool DirectlyBelow(HWND surface, HWND anchor) {
    return GetWindow(anchor, GW_HWNDNEXT) == surface && IsTopmost(surface) == IsTopmost(anchor);
}

inline bool PlaceBelow(HWND surface, HWND anchor, UINT flags) {
    const bool topmost = IsTopmost(anchor);
    // Inserting after the last topmost HWND can leave a surface in the normal
    // band. Switch bands while hidden, then reveal it below its anchor.
    if (IsTopmost(surface) != topmost &&
        !SetWindowPos(surface, topmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                      (flags & ~SWP_SHOWWINDOW) | SWP_HIDEWINDOW)) return false;
    return SetWindowPos(surface, anchor, 0, 0, 0, 0, flags);
}

}  // namespace lume::surface_z_order
