/**
 * \file Common.cpp
 * \ingroup app
 * \brief DPI helpers.
 */
#include "pch.h"

#include "Common.h"

#include <shellscalingapi.h>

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

}  // namespace walign
