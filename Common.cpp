/**
 * \file Common.cpp
 * \ingroup app
 * \brief DPI helpers and dialog placement.
 */
#include "pch.h"

#include "Common.h"

#include <shellscalingapi.h>

#include <algorithm>

namespace walign {

UINT DpiForPoint(POINT pt) {
    UINT x = 0;
    UINT y = 0;
    const HMONITOR monitor = ::MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (SUCCEEDED(::GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &x, &y)) && x != 0) return x;
    return USER_DEFAULT_SCREEN_DPI;
}

UINT WindowDpi(HWND hwnd) {
    const UINT dpi = ::GetDpiForWindow(hwnd);
    return dpi ? dpi : USER_DEFAULT_SCREEN_DPI;
}

void CentreOnPointerScreen(HWND dialog) {
    POINT pt{};
    ::GetCursorPos(&pt);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!::GetMonitorInfoW(::MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi)) return;

    RECT r{};
    ::GetWindowRect(dialog, &r);
    const int w = r.right - r.left;
    const int h = r.bottom - r.top;
    const RECT& work = mi.rcWork;
    ::SetWindowPos(dialog, nullptr,
                   work.left + std::max(0L, ((work.right - work.left) - w) / 2),
                   work.top + std::max(0L, ((work.bottom - work.top) - h) / 2), 0, 0,
                   SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

}  // namespace walign
