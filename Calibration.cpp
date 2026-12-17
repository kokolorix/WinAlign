/**
 * \file Calibration.cpp
 * \ingroup guides
 * \brief Implementation of \ref walign::ShowCalibration.
 */
#include "pch.h"

#include "Calibration.h"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cwchar>
#include <memory>

#include "Config.h"
#include "Log.h"
#include "MonitorMap.h"

namespace walign {
namespace {

constexpr const wchar_t* kClassName = L"WinAlignCalibration";

constexpr COLORREF kBack = RGB(24, 24, 24);
constexpr COLORREF kReference = RGB(28, 111, 232);
constexpr COLORREF kHandle = RGB(255, 140, 0);
constexpr COLORREF kText = RGB(235, 235, 235);

/// One monitor to calibrate against the primary one.
struct Target {
    MonitorMap::Monitor monitor;
    bool   x = false;   ///< Calibrated horizontally: it lies above or below the primary monitor.
    int    lines[2]{};  ///< Where its two lines are, in its pixels on the axis.
};

/// The state of the open calibration.
struct State {
    HWND controller = nullptr;
    HWND hwnd = nullptr;
    RECT bounds{};                  ///< All monitors; the window covers them.
    MonitorMap::Monitor primary;
    std::vector<Target> targets;
    int  reference[2][2]{};         ///< [axis x?][line]: the lines on the primary monitor.
    int  selected = 0;              ///< Line in the selection order: target * 2 + line.
    bool dragging = false;
    UINT dpi = 96;
    HFONT font = nullptr;

    int Px(int dip) const { return ::MulDiv(dip, static_cast<int>(dpi), 96); }
};

State* g_state = nullptr;

/// \return The range of \p r on the axis: x if \p x.
std::pair<int, int> Range(const RECT& r, bool x) {
    return x ? std::pair<int, int>{r.left, r.right} : std::pair<int, int>{r.top, r.bottom};
}

bool Overlap(const RECT& a, const RECT& b, bool x) {
    const auto [alo, ahi] = Range(a, x);
    const auto [blo, bhi] = Range(b, x);
    return alo < bhi && blo < ahi;
}

/// Puts a line inside its monitor.
int ClampTo(const Target& t, int v) {
    const auto [lo, hi] = Range(t.monitor.rect, t.x);
    return std::clamp(v, lo, std::max(lo, hi - 1));
}

void Fill(HDC dc, const RECT& r, COLORREF color) {
    ::SetDCBrushColor(dc, color);
    ::FillRect(dc, &r, static_cast<HBRUSH>(::GetStockObject(DC_BRUSH)));
}

/// A line across monitor \p m, at \p at on the axis: vertical if \p x. Client coordinates.
void Line(const State& s, HDC dc, const RECT& m, bool x, int at, COLORREF color, int width) {
    const int half = width / 2;
    RECT r = x ? RECT{at - half, m.top, at - half + width, m.bottom}
               : RECT{m.left, at - half, m.right, at - half + width};
    ::OffsetRect(&r, -s.bounds.left, -s.bounds.top);
    Fill(dc, r, color);
}

void Text(const State& s, HDC dc, const RECT& monitor, const std::wstring& text) {
    RECT r = monitor;
    ::OffsetRect(&r, -s.bounds.left, -s.bounds.top);
    ::InflateRect(&r, -s.Px(40), -s.Px(40));
    ::SetTextColor(dc, kText);
    ::DrawTextW(dc, text.c_str(), -1, &r, DT_CENTER | DT_BOTTOM | DT_WORDBREAK | DT_NOPREFIX);
}

void Paint(const State& s, HDC dc) {
    const int width = s.bounds.right - s.bounds.left;
    const int height = s.bounds.bottom - s.bounds.top;
    Fill(dc, RECT{0, 0, width, height}, kBack);
    ::SetBkMode(dc, TRANSPARENT);
    const HGDIOBJ oldFont = ::SelectObject(dc, s.font);

    const int thin = std::max(1, s.Px(1));
    const int thick = std::max(3, s.Px(3));
    bool refX = false;
    bool refY = false;
    for (const Target& t : s.targets) (t.x ? refX : refY) = true;
    for (const bool x : {false, true}) {
        if (!(x ? refX : refY)) continue;
        for (const int at : s.reference[x]) Line(s, dc, s.primary.rect, x, at, kReference, thick);
    }
    Text(s, dc, s.primary.rect,
         L"Calibrate monitors\n\n"
         L"Move the orange lines on the other monitors until they continue the blue lines here, "
         L"as you see them on the desk.\n"
         L"Drag them with the mouse, or: Tab selects a line, the arrow keys move it "
         L"(with Shift by 10), Backspace resets the monitor.\n"
         L"Enter saves, Esc cancels.");

    for (size_t i = 0; i < s.targets.size(); ++i) {
        const Target& t = s.targets[i];
        for (int k = 0; k < 2; ++k) {
            const bool selected = s.selected == static_cast<int>(i * 2 + k);
            Line(s, dc, t.monitor.rect, t.x, t.lines[k], kHandle, selected ? thick : thin * 2);
            if (selected) Line(s, dc, t.monitor.rect, t.x, t.lines[k], kText, thin);
        }
        Text(s, dc, t.monitor.rect, L"Move the orange lines onto the blue ones of the primary monitor");
    }
    ::SelectObject(dc, oldFont);
}

/// Scale and shift of a target from its two lines; \c false if they do not make sense.
bool Solve(const State& s, const Target& t, MonitorCalibration& out) {
    const int r1 = s.reference[t.x][0];
    const int r2 = s.reference[t.x][1];
    const int h1 = t.lines[0];
    const int h2 = t.lines[1];
    if (h1 == h2) return false;
    const double scale = static_cast<double>(r2 - r1) / (h2 - h1);
    if (scale < 0.25 || scale > 4.0) return false;
    const double origin = t.x ? t.monitor.rect.left : t.monitor.rect.top;
    const double shift = r1 - origin - scale * (h1 - origin);
    out.id = t.monitor.id;
    out.scale = scale;
    out.shiftX = t.x ? shift : 0.0;
    out.shiftY = t.x ? 0.0 : shift;
    return true;
}

std::wstring Number(double v, int decimals) {
    wchar_t text[64] = {};
    std::swprintf(text, ARRAYSIZE(text), L"%.*f", decimals, v);
    return text;
}

void Save(State& s) {
    std::vector<ConfigEdit> edits;
    for (const Target& t : s.targets) {
        MonitorCalibration c;
        if (!Solve(s, t, c)) {
            WRITE_WARNING_LOG(L"Monitor not calibrated, its lines cross or are too far apart", t.monitor.id);
            continue;
        }
        edits.push_back({{L"edges", L"monitors", c.id, L"scale"}, Number(c.scale, 5)});
        edits.push_back({{L"edges", L"monitors", c.id, L"shiftX"}, Number(c.shiftX, 1)});
        edits.push_back({{L"edges", L"monitors", c.id, L"shiftY"}, Number(c.shiftY, 1)});
    }
    if (edits.empty()) return;
    edits.push_back({{L"edges", L"acrossMonitors"}, L"true"});

    std::wstring error;
    if (!ConfigStore::Instance().Write(edits, &error)) {
        WRITE_WARNING_LOG(L"Calibration could not be saved", error);
        ::MessageBoxW(s.hwnd, error.c_str(), L"WinAlign - calibration not saved", MB_ICONERROR | MB_OK);
        return;
    }
    WRITE_INFO_LOG(L"Monitors calibrated", log::dformat(L"{} monitor(s)", s.targets.size()));
    ::PostMessageW(s.controller, WM_WALIGN_SETTINGS, 0, 0);
}

int LineCount(const State& s) {
    return static_cast<int>(s.targets.size()) * 2;
}

int& SelectedLine(State& s) {
    return s.targets[s.selected / 2].lines[s.selected % 2];
}

/// Selects the target line nearest to \p pt, if one is close enough.
bool Pick(State& s, POINT pt) {
    int best = -1;
    int bestDistance = s.Px(12);
    for (size_t i = 0; i < s.targets.size(); ++i) {
        const Target& t = s.targets[i];
        if (!::PtInRect(&t.monitor.rect, pt)) continue;
        for (int k = 0; k < 2; ++k) {
            const int d = std::abs((t.x ? pt.x : pt.y) - t.lines[k]);
            if (d <= bestDistance) {
                bestDistance = d;
                best = static_cast<int>(i * 2 + k);
            }
        }
    }
    if (best < 0) return false;
    s.selected = best;
    return true;
}

POINT ScreenPoint(const State& s, LPARAM lParam) {
    return POINT{GET_X_LPARAM(lParam) + s.bounds.left, GET_Y_LPARAM(lParam) + s.bounds.top};
}

void Close(State& s) {
    ::DestroyWindow(s.hwnd);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    State* s = g_state;
    if (!s || s->hwnd != hwnd) return ::DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = ::BeginPaint(hwnd, &ps);
        const int width = s->bounds.right - s->bounds.left;
        const int height = s->bounds.bottom - s->bounds.top;
        HDC buffer = ::CreateCompatibleDC(dc);
        HBITMAP bitmap = ::CreateCompatibleBitmap(dc, width, height);
        if (buffer && bitmap) {
            const HGDIOBJ old = ::SelectObject(buffer, bitmap);
            Paint(*s, buffer);
            ::BitBlt(dc, 0, 0, width, height, buffer, 0, 0, SRCCOPY);
            ::SelectObject(buffer, old);
        } else {
            Paint(*s, dc);
        }
        if (bitmap) ::DeleteObject(bitmap);
        if (buffer) ::DeleteDC(buffer);
        ::EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;

    case WM_LBUTTONDOWN:
        if (Pick(*s, ScreenPoint(*s, lParam))) {
            s->dragging = true;
            ::SetCapture(hwnd);
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_MOUSEMOVE: {
        const POINT pt = ScreenPoint(*s, lParam);
        if (s->dragging) {
            const Target& t = s->targets[s->selected / 2];
            SelectedLine(*s) = ClampTo(t, t.x ? pt.x : pt.y);
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        if (s->dragging) {
            s->dragging = false;
            if (msg == WM_LBUTTONUP) ::ReleaseCapture();
        }
        return 0;
    case WM_SETCURSOR: {
        POINT pt{};
        ::GetCursorPos(&pt);
        for (const Target& t : s->targets) {
            if (!::PtInRect(&t.monitor.rect, pt)) continue;
            for (const int at : t.lines) {
                if (std::abs((t.x ? pt.x : pt.y) - at) <= s->Px(12)) {
                    ::SetCursor(::LoadCursorW(nullptr, t.x ? IDC_SIZEWE : IDC_SIZENS));
                    return TRUE;
                }
            }
        }
        ::SetCursor(::LoadCursorW(nullptr, IDC_ARROW));
        return TRUE;
    }

    case WM_KEYDOWN: {
        const bool shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const int step = shift ? 10 : 1;
        Target& t = s->targets[s->selected / 2];
        switch (wParam) {
        case VK_ESCAPE:
            Close(*s);
            return 0;
        case VK_RETURN:
            Save(*s);
            Close(*s);
            return 0;
        case VK_TAB:
            s->selected = (s->selected + (shift ? LineCount(*s) - 1 : 1)) % LineCount(*s);
            break;
        case VK_UP:
        case VK_LEFT:
            SelectedLine(*s) = ClampTo(t, SelectedLine(*s) - step);
            break;
        case VK_DOWN:
        case VK_RIGHT:
            SelectedLine(*s) = ClampTo(t, SelectedLine(*s) + step);
            break;
        case VK_BACK:
            for (int k = 0; k < 2; ++k) t.lines[k] = ClampTo(t, s->reference[t.x][k]);
            break;
        default:
            return 0;
        }
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_DPICHANGED:
        return 0;  // spans all monitors; keep the bounds it was given

    case WM_DESTROY:
        if (s->font) ::DeleteObject(s->font);
        delete s;
        g_state = nullptr;
        return 0;

    default:
        return ::DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

}  // namespace

bool ShowCalibration(HINSTANCE instance, HWND controller) {
    if (g_state) {
        ::SetForegroundWindow(g_state->hwnd);
        return true;
    }

    const MonitorMap map = MonitorMap::Current(ConfigStore::Instance().current().monitors);
    auto state = std::make_unique<State>();
    state->controller = controller;
    const MonitorMap::Monitor* primary = nullptr;
    for (const MonitorMap::Monitor& m : map.monitors()) {
        if (m.primary) primary = &m;
    }
    if (!primary) return false;
    state->primary = *primary;

    const RECT& p = primary->rect;
    // Far apart, so that the scale comes out precisely: near both ends of
    // what the primary monitor shares with the monitors beside it.
    for (const bool x : {false, true}) {
        auto [lo, hi] = Range(p, x);
        for (const MonitorMap::Monitor& m : map.monitors()) {
            if (m.primary || !Overlap(m.rect, p, x) || Overlap(m.rect, p, !x)) continue;
            const auto [mlo, mhi] = Range(m.rect, x);
            if (std::max(lo, mlo) < std::min(hi, mhi)) {
                lo = std::max(lo, mlo);
                hi = std::min(hi, mhi);
            }
        }
        state->reference[x][0] = lo + (hi - lo) / 8;
        state->reference[x][1] = hi - (hi - lo) / 8;
    }
    state->bounds = p;
    for (const MonitorMap::Monitor& m : map.monitors()) {
        ::UnionRect(&state->bounds, &state->bounds, &m.rect);
        if (m.primary) continue;
        // Beside the primary monitor, heights are compared; above or below it, positions across.
        Target t;
        t.monitor = m;
        if (Overlap(m.rect, p, false)) t.x = false;
        else if (Overlap(m.rect, p, true)) t.x = true;
        else continue;
        // Start where the current calibration puts the reference lines.
        for (int k = 0; k < 2; ++k) {
            t.lines[k] = ClampTo(t, static_cast<int>(std::lround(
                                        MonitorMap::FromPrimary(m, t.x, state->reference[t.x][k]))));
        }
        state->targets.push_back(std::move(t));
    }
    if (state->targets.empty()) return false;

    state->dpi = DpiForPoint(POINT{p.left, p.top});
    state->font = ::CreateFontW(-state->Px(16), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &WndProc;
        wc.hInstance = instance;
        wc.lpszClassName = kClassName;
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        if (!::RegisterClassExW(&wc)) return false;
        registered = true;
    }

    g_state = state.release();
    const RECT& b = g_state->bounds;
    g_state->hwnd = ::CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED, kClassName,
                                      L"WinAlign - calibrate monitors", WS_POPUP, b.left, b.top,
                                      b.right - b.left, b.bottom - b.top, nullptr, nullptr,
                                      instance, nullptr);
    if (!g_state->hwnd) {
        if (g_state->font) ::DeleteObject(g_state->font);
        delete g_state;
        g_state = nullptr;
        return false;
    }
    // See-through enough to make out the bezels and the desk around them.
    ::SetLayeredWindowAttributes(g_state->hwnd, 0, 225, LWA_ALPHA);
    ::ShowWindow(g_state->hwnd, SW_SHOW);
    ::SetForegroundWindow(g_state->hwnd);
    ::SetFocus(g_state->hwnd);
    WRITE_DEBUG_LOG(L"Calibration opened", log::dformat(L"{} monitor(s) to calibrate", g_state->targets.size()));
    return true;
}

}  // namespace walign
