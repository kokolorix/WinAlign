/**
 * \file GuideLineEditor.cpp
 * \ingroup guides
 * \brief Implementation of \ref walign::ShowGuideLineEditor.
 */
#include "pch.h"

#include "GuideLineEditor.h"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>

#include "Config.h"
#include "JsonEdit.h"
#include "Log.h"
#include "MonitorMap.h"

namespace walign {
namespace {

constexpr const wchar_t* kClassName = L"WinAlignGuideLines";

constexpr COLORREF kBack = RGB(24, 24, 24);
constexpr COLORREF kText = RGB(235, 235, 235);
constexpr COLORREF kGone = RGB(120, 120, 120);  ///< A line dragged off its monitor.

/// One monitor, with what a dragged line snaps to on it.
struct Screen {
    MonitorMap::Monitor monitor;
    RECT work{};                 ///< Its work area.
    std::vector<int> snaps[2];   ///< [vertical?]: positions a line snaps to, screen pixels.
};

/// The state of the open editor.
struct State {
    HWND controller = nullptr;
    HWND hwnd = nullptr;
    RECT bounds{};                 ///< All monitors; the window covers them.
    std::vector<Screen> screens;
    size_t primary = 0;            ///< Index of the primary monitor in \ref screens.
    std::vector<GuideLine> lines;
    COLORREF color = RGB(247, 99, 12);
    int  selected = -1;            ///< Index into \ref lines, or -1.
    int  dragScreen = -1;          ///< Monitor the selected line is dragged on, or -1.
    bool gone = false;             ///< The dragged line left its monitor and is removed on release.
    int  hover = 0;                ///< Button under the mouse, see \ref Button.
    int  pressed = 0;              ///< Button the left mouse button went down on.
    UINT dpi = 96;
    HFONT font = nullptr;
    HFONT labelFont = nullptr;  ///< The values at the lines. (Not "small": a macro of rpcndr.h.)

    int Px(int dip) const { return ::MulDiv(dip, static_cast<int>(dpi), 96); }
};

State* g_state = nullptr;

void Fill(HDC dc, const RECT& r, COLORREF color) {
    ::SetDCBrushColor(dc, color);
    ::FillRect(dc, &r, static_cast<HBRUSH>(::GetStockObject(DC_BRUSH)));
}

/// \return The range of \p r on the axis: x if \p x.
std::pair<int, int> Range(const RECT& r, bool x) {
    return x ? std::pair<int, int>{r.left, r.right} : std::pair<int, int>{r.top, r.bottom};
}

/// \return The monitor under \p pt, or -1.
int ScreenAt(const State& s, POINT pt) {
    for (size_t i = 0; i < s.screens.size(); ++i) {
        if (::PtInRect(&s.screens[i].monitor.rect, pt)) return static_cast<int>(i);
    }
    return -1;
}

// --- Buttons, as in the calibration -----------------------------------------

/// The buttons at the lower right of the primary monitor.
enum Button { kNoButton = 0, kCancel = 1, kOk = 2 };

RECT ButtonRect(const State& s, int b) {
    const RECT& p = s.screens[s.primary].monitor.rect;
    const int w = s.Px(96);
    const int h = s.Px(32);
    const int gap = s.Px(8);
    const int margin = s.Px(24);
    const int right = p.right - margin - (b == kCancel ? w + gap : 0);
    const int bottom = p.bottom - margin;
    return RECT{right - w, bottom - h, right, bottom};
}

int ButtonAt(const State& s, POINT pt) {
    for (const int b : {kCancel, kOk}) {
        const RECT r = ButtonRect(s, b);
        if (::PtInRect(&r, pt)) return b;
    }
    return kNoButton;
}

void PaintButton(const State& s, HDC dc, int b) {
    RECT r = ButtonRect(s, b);
    ::OffsetRect(&r, -s.bounds.left, -s.bounds.top);
    const bool hot = s.hover == b;
    const bool ok = b == kOk;
    const COLORREF face = ok ? (hot ? RGB(255, 160, 50) : s.color)
                             : (hot ? RGB(62, 62, 62) : RGB(45, 45, 45));
    const COLORREF border = ok ? face : RGB(85, 85, 85);
    const HGDIOBJ brush = ::SelectObject(dc, ::GetStockObject(DC_BRUSH));
    const HGDIOBJ pen = ::SelectObject(dc, ::GetStockObject(DC_PEN));
    ::SetDCBrushColor(dc, face);
    ::SetDCPenColor(dc, border);
    ::RoundRect(dc, r.left, r.top, r.right, r.bottom, s.Px(8), s.Px(8));
    ::SelectObject(dc, pen);
    ::SelectObject(dc, brush);
    ::SetTextColor(dc, ok ? RGB(20, 20, 20) : kText);
    ::DrawTextW(dc, ok ? L"OK" : L"Cancel", -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

// --- Lines ------------------------------------------------------------------

/// \return What the label of line \p l says.
std::wstring LabelText(const GuideLine& l, const RECT& monitor) {
    const int lo = l.vertical ? monitor.left : monitor.top;
    std::wstring text = l.vertical ? L"x " : L"y ";
    text += l.percent ? json::NumberLiteral(l.value, 2) + L" %"
                      : std::to_wstring(l.At(monitor) - lo) + L" px";
    if (l.monitor.empty()) text += L"  \x00B7  all monitors";
    return text;
}

void PaintLine(const State& s, HDC dc, const Screen& screen, size_t index) {
    const GuideLine& l = s.lines[index];
    const RECT& m = screen.monitor.rect;
    const bool selected = static_cast<int>(index) == s.selected;
    const bool gone = selected && s.gone;
    const COLORREF color = gone ? kGone : s.color;
    const int width = std::max(1, s.Px(selected ? 3 : 2));
    const auto [lo, hi] = Range(m, l.vertical);
    const int at = std::clamp(l.At(m), lo, std::max(lo, hi - width));

    RECT r = l.vertical ? RECT{at - width / 2, m.top, at - width / 2 + width, m.bottom}
                        : RECT{m.left, at - width / 2, m.right, at - width / 2 + width};
    ::OffsetRect(&r, -s.bounds.left, -s.bounds.top);
    Fill(dc, r, color);
    if (selected) {
        // A white middle marks the selected line.
        RECT core = r;
        if (l.vertical) ::InflateRect(&core, -(width / 3), 0);
        else ::InflateRect(&core, 0, -(width / 3));
        Fill(dc, core, kText);
    }

    // The value at the start of the line, clear of the edge of the monitor.
    const std::wstring text = LabelText(l, m);
    const HGDIOBJ oldFont = ::SelectObject(dc, s.labelFont);
    SIZE size{};
    ::GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
    const int pad = s.Px(6);
    const int w = size.cx + 2 * pad;
    const int h = size.cy + s.Px(4);
    RECT box{};
    if (l.vertical) {
        box.left = std::min(static_cast<int>(r.right) + s.Px(4), static_cast<int>(m.right - s.bounds.left) - w);
        box.top = m.top - s.bounds.top + s.Px(12);
    } else {
        box.left = m.left - s.bounds.left + s.Px(12);
        box.top = std::min(static_cast<int>(r.bottom) + s.Px(4), static_cast<int>(m.bottom - s.bounds.top) - h);
    }
    box.right = box.left + w;
    box.bottom = box.top + h;
    const HGDIOBJ brush = ::SelectObject(dc, ::GetStockObject(DC_BRUSH));
    const HGDIOBJ pen = ::SelectObject(dc, ::GetStockObject(DC_PEN));
    ::SetDCBrushColor(dc, selected ? color : kBack);
    ::SetDCPenColor(dc, color);
    ::RoundRect(dc, box.left, box.top, box.right, box.bottom, s.Px(8), s.Px(8));
    ::SelectObject(dc, pen);
    ::SelectObject(dc, brush);
    ::SetTextColor(dc, selected ? RGB(20, 20, 20) : color);
    ::DrawTextW(dc, text.c_str(), -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    ::SelectObject(dc, oldFont);
}

void Text(const State& s, HDC dc, const Screen& screen, const std::wstring& text) {
    RECT r = screen.monitor.rect;
    ::OffsetRect(&r, -s.bounds.left, -s.bounds.top);
    ::InflateRect(&r, -s.Px(40), -s.Px(40));
    // Clear of the buttons, which sit in the lower right of the primary monitor.
    if (screen.monitor.primary) r.bottom -= s.Px(32 + 24);
    ::SetTextColor(dc, kText);
    ::DrawTextW(dc, text.c_str(), -1, &r, DT_CENTER | DT_BOTTOM | DT_WORDBREAK | DT_NOPREFIX);
}

void Paint(const State& s, HDC dc) {
    const int width = s.bounds.right - s.bounds.left;
    const int height = s.bounds.bottom - s.bounds.top;
    Fill(dc, RECT{0, 0, width, height}, kBack);
    ::SetBkMode(dc, TRANSPARENT);
    const HGDIOBJ oldFont = ::SelectObject(dc, s.font);

    for (const Screen& screen : s.screens) {
        Text(s, dc, screen,
             screen.monitor.primary
                 ? L"Edit guide lines\n\n"
                   L"Double click: a new vertical line, with Shift a horizontal one (or V and H at the mouse). "
                   L"Drag a line to move it: it snaps to the middle, the thirds and quarters of the screen "
                   L"and to the edges of the windows; hold Ctrl to place it freely. "
                   L"Drag it off the screen, right click it or press Del to remove it.\n"
                   L"The selected line: arrow keys move it (with Shift by 10), P switches pixels and percent, "
                   L"A this monitor and all monitors, Tab selects the next one.\n"
                   L"OK or Enter saves, Cancel or Esc closes without saving."
                 : L"Double click: a new vertical line, with Shift a horizontal one");
        // The selected line last, so it lies on top.
        for (size_t i = 0; i < s.lines.size(); ++i) {
            if (static_cast<int>(i) != s.selected && s.lines[i].On(screen.monitor.id)) {
                PaintLine(s, dc, screen, i);
            }
        }
        if (s.selected >= 0 && s.lines[s.selected].On(screen.monitor.id)) {
            PaintLine(s, dc, screen, static_cast<size_t>(s.selected));
        }
    }
    PaintButton(s, dc, kCancel);
    PaintButton(s, dc, kOk);
    ::SelectObject(dc, oldFont);
}

/// \return The line nearest to \p pt on its monitor, if one is close enough; else -1.
int LineAt(const State& s, POINT pt) {
    const int screen = ScreenAt(s, pt);
    if (screen < 0) return -1;
    const MonitorMap::Monitor& m = s.screens[screen].monitor;
    int best = -1;
    int bestDistance = s.Px(6) + 1;
    for (size_t i = 0; i < s.lines.size(); ++i) {
        const GuideLine& l = s.lines[i];
        if (!l.On(m.id)) continue;
        const int d = std::abs((l.vertical ? pt.x : pt.y) - l.At(m.rect));
        if (d < bestDistance) {
            bestDistance = d;
            best = static_cast<int>(i);
        }
    }
    return best;
}

/**
 * Puts line \p l at \p v on monitor \p screen, in the unit it has.
 * \param snap Go to the nearest snap position of the monitor, if one is close.
 */
void Place(const State& s, GuideLine& l, const Screen& screen, int v, bool snap) {
    const RECT& m = screen.monitor.rect;
    const auto [lo, hi] = Range(m, l.vertical);
    if (snap) {
        int best = s.Px(8) + 1;
        int to = v;
        for (const int p : screen.snaps[l.vertical]) {
            if (std::abs(p - v) < best) {
                best = std::abs(p - v);
                to = p;
            }
        }
        v = to;
    }
    v = std::clamp(v, lo, std::max(lo, hi - 1));
    if (l.percent && hi > lo) {
        l.value = std::round(10000.0 * (v - lo) / (hi - lo)) / 100.0;
    } else {
        l.value = v - lo;
    }
}

/// Adds a line at the mouse, vertical if \p vertical, and selects it.
void Add(State& s, POINT pt, bool vertical) {
    const int screen = ScreenAt(s, pt);
    if (screen < 0) return;
    GuideLine l;
    l.vertical = vertical;
    l.monitor = s.screens[screen].monitor.id;
    Place(s, l, s.screens[screen], vertical ? pt.x : pt.y, (::GetKeyState(VK_CONTROL) & 0x8000) == 0);
    s.lines.push_back(std::move(l));
    s.selected = static_cast<int>(s.lines.size()) - 1;
}

void Remove(State& s, int index) {
    if (index < 0 || index >= static_cast<int>(s.lines.size())) return;
    s.lines.erase(s.lines.begin() + index);
    s.selected = -1;
}

/// The monitor the selected line is on: the one under the mouse, or the first that shows it.
const Screen* ScreenOf(const State& s, const GuideLine& l) {
    POINT pt{};
    ::GetCursorPos(&pt);
    const int under = ScreenAt(s, pt);
    if (under >= 0 && l.On(s.screens[under].monitor.id)) return &s.screens[under];
    for (const Screen& screen : s.screens) {
        if (l.On(screen.monitor.id)) return &screen;
    }
    return nullptr;
}

void Save(State& s) {
    std::wstring error;
    if (!ConfigStore::Instance().Write({{{L"guideLines", L"lines"}, GuideLinesLiteral(s.lines)}},
                                       &error)) {
        WRITE_WARNING_LOG(L"Guide lines could not be saved", error);
        ::MessageBoxW(s.hwnd, error.c_str(), L"WinAlign - guide lines not saved", MB_ICONERROR | MB_OK);
        return;
    }
    WRITE_INFO_LOG(L"Guide lines saved", log::dformat(L"{} line(s)", s.lines.size()));
    ::PostMessageW(s.controller, WM_WALIGN_SETTINGS, 0, 0);
}

POINT ScreenPoint(const State& s, LPARAM lParam) {
    return POINT{GET_X_LPARAM(lParam) + s.bounds.left, GET_Y_LPARAM(lParam) + s.bounds.top};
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

    case WM_LBUTTONDOWN: {
        const POINT pt = ScreenPoint(*s, lParam);
        s->pressed = ButtonAt(*s, pt);
        if (s->pressed != kNoButton) {
            ::SetCapture(hwnd);
            return 0;
        }
        s->selected = LineAt(*s, pt);
        if (s->selected >= 0) {
            s->dragScreen = ScreenAt(*s, pt);
            s->gone = false;
            ::SetCapture(hwnd);
        }
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        const POINT pt = ScreenPoint(*s, lParam);
        if (ButtonAt(*s, pt) != kNoButton || LineAt(*s, pt) >= 0) return 0;
        Add(*s, pt, (wParam & MK_SHIFT) == 0);
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_RBUTTONUP: {
        Remove(*s, LineAt(*s, ScreenPoint(*s, lParam)));
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_MOUSEMOVE: {
        const POINT pt = ScreenPoint(*s, lParam);
        const int hover = ButtonAt(*s, pt);
        if (hover != s->hover) {
            s->hover = hover;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (s->dragScreen >= 0 && s->selected >= 0) {
            const Screen& screen = s->screens[s->dragScreen];
            GuideLine& l = s->lines[s->selected];
            // Off its monitor, by more than a little: it goes on release.
            RECT keep = screen.monitor.rect;
            ::InflateRect(&keep, s->Px(16), s->Px(16));
            s->gone = !::PtInRect(&keep, pt);
            if (!s->gone) {
                Place(*s, l, screen, l.vertical ? pt.x : pt.y, (wParam & MK_CONTROL) == 0);
            }
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        // A button acts when it is released over the one it was pressed on.
        const int pressed = s->pressed;
        const bool dropped = s->dragScreen >= 0 && s->gone;
        s->pressed = kNoButton;
        s->dragScreen = -1;
        s->gone = false;
        ::ReleaseCapture();
        if (dropped) {
            Remove(*s, s->selected);
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (pressed != kNoButton && pressed == ButtonAt(*s, ScreenPoint(*s, lParam))) {
            if (pressed == kOk) Save(*s);
            ::DestroyWindow(hwnd);  // destroys s
        }
        return 0;
    }
    case WM_CAPTURECHANGED:
        if (s->gone) ::InvalidateRect(hwnd, nullptr, FALSE);
        s->dragScreen = -1;
        s->gone = false;
        s->pressed = kNoButton;
        return 0;
    case WM_SETCURSOR: {
        POINT pt{};
        ::GetCursorPos(&pt);
        if (ButtonAt(*s, pt) != kNoButton) {
            ::SetCursor(::LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        const int line = LineAt(*s, pt);
        if (line >= 0) {
            ::SetCursor(::LoadCursorW(nullptr, s->lines[line].vertical ? IDC_SIZEWE : IDC_SIZENS));
            return TRUE;
        }
        ::SetCursor(::LoadCursorW(nullptr, IDC_CROSS));
        return TRUE;
    }

    case WM_KEYDOWN: {
        const bool shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
        POINT mouse{};
        ::GetCursorPos(&mouse);
        switch (wParam) {
        case VK_ESCAPE:
            ::DestroyWindow(hwnd);
            return 0;
        case VK_RETURN:
            Save(*s);
            ::DestroyWindow(hwnd);
            return 0;
        case 'V':
            Add(*s, mouse, true);
            break;
        case 'H':
            Add(*s, mouse, false);
            break;
        case VK_TAB: {
            const int count = static_cast<int>(s->lines.size());
            if (count == 0) return 0;
            s->selected = s->selected < 0 ? (shift ? count - 1 : 0)
                                          : (s->selected + (shift ? count - 1 : 1)) % count;
            break;
        }
        default: {
            if (s->selected < 0 || s->dragScreen >= 0) return 0;
            GuideLine& l = s->lines[s->selected];
            const Screen* screen = ScreenOf(*s, l);
            if (!screen) return 0;
            const int at = l.At(screen->monitor.rect);
            const int step = shift ? 10 : 1;
            switch (wParam) {
            case VK_DELETE:
            case VK_BACK:
                Remove(*s, s->selected);
                break;
            case VK_LEFT:
            case VK_UP:
                if ((wParam == VK_LEFT) != l.vertical) return 0;
                Place(*s, l, *screen, at - step, false);
                break;
            case VK_RIGHT:
            case VK_DOWN:
                if ((wParam == VK_RIGHT) != l.vertical) return 0;
                Place(*s, l, *screen, at + step, false);
                break;
            case 'P':
                l.percent = !l.percent;
                Place(*s, l, *screen, at, false);
                break;
            case 'A':
                l.monitor = l.monitor.empty() ? screen->monitor.id : std::wstring();
                break;
            default:
                return 0;
            }
            break;
        }
        }
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_DPICHANGED:
        return 0;  // spans all monitors; keep the bounds it was given

    case WM_DESTROY:
        if (s->font) ::DeleteObject(s->font);
        if (s->labelFont) ::DeleteObject(s->labelFont);
        delete s;
        g_state = nullptr;
        return 0;

    default:
        return ::DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

/// Reads what is actually visible of a window, without the invisible resize border.
bool VisibleFrame(HWND window, RECT& frame) {
    return SUCCEEDED(::DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &frame,
                                             sizeof(frame))) ||
           ::GetWindowRect(window, &frame);
}

/// An ordinary window the user sees, whose edges a line may snap to.
bool IsUserWindow(HWND window) {
    if (!::IsWindowVisible(window) || ::IsIconic(window) || ::IsZoomed(window)) return false;
    const LONG_PTR ex = ::GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (ex & (WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return false;
    DWORD cloaked = 0;
    if (SUCCEEDED(::DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
        cloaked) {
        return false;
    }
    wchar_t name[32] = {};
    ::GetClassNameW(window, name, ARRAYSIZE(name));
    return ::lstrcmpW(name, L"Progman") != 0 && ::lstrcmpW(name, L"WorkerW") != 0;
}

/// Fills in what a line snaps to on each monitor: fractions, work area, window edges.
void CollectSnaps(State& s) {
    for (Screen& screen : s.screens) {
        const RECT& m = screen.monitor.rect;
        for (const bool x : {false, true}) {
            const auto [lo, hi] = Range(m, x);
            const auto [wlo, whi] = Range(screen.work, x);
            auto& snaps = screen.snaps[x];
            for (const int n : {2, 3, 4}) {
                for (int k = 1; k < n; ++k) snaps.push_back(lo + (hi - lo) * k / n);
            }
            snaps.push_back(wlo);
            snaps.push_back(whi);
        }
    }
    ::EnumWindows(
        [](HWND window, LPARAM param) -> BOOL {
            auto& state = *reinterpret_cast<State*>(param);
            RECT frame{};
            if (!IsUserWindow(window) || !VisibleFrame(window, frame)) return TRUE;
            for (Screen& screen : state.screens) {
                RECT common{};
                if (!::IntersectRect(&common, &frame, &screen.monitor.rect)) continue;
                for (const bool x : {false, true}) {
                    const auto [lo, hi] = Range(frame, x);
                    screen.snaps[x].push_back(lo);
                    screen.snaps[x].push_back(hi);
                }
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&s));
}

}  // namespace

bool ShowGuideLineEditor(HINSTANCE instance, HWND controller) {
    if (g_state) {
        ::SetForegroundWindow(g_state->hwnd);
        return true;
    }

    const Config& config = ConfigStore::Instance().current();
    const MonitorMap map = MonitorMap::Current({});
    auto state = std::make_unique<State>();
    state->controller = controller;
    state->lines = config.lines;
    state->color = config.lineLook.dark;  // on the dark layer
    for (const MonitorMap::Monitor& m : map.monitors()) {
        Screen screen;
        screen.monitor = m;
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        screen.work = ::GetMonitorInfoW(m.handle, &info) ? info.rcWork : m.rect;
        if (m.primary) state->primary = state->screens.size();
        if (state->screens.empty()) state->bounds = m.rect;
        else ::UnionRect(&state->bounds, &state->bounds, &m.rect);
        state->screens.push_back(std::move(screen));
    }
    if (state->screens.empty()) return false;
    // Before the editor covers them.
    CollectSnaps(*state);

    const RECT& p = state->screens[state->primary].monitor.rect;
    state->dpi = DpiForPoint(POINT{p.left, p.top});
    state->font = ::CreateFontW(-state->Px(16), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    state->labelFont = ::CreateFontW(-state->Px(12), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = &WndProc;
        wc.hInstance = instance;
        wc.lpszClassName = kClassName;
        wc.hCursor = ::LoadCursorW(nullptr, IDC_CROSS);
        if (!::RegisterClassExW(&wc)) return false;
        registered = true;
    }

    g_state = state.release();
    const RECT& b = g_state->bounds;
    g_state->hwnd = ::CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED, kClassName,
                                      L"WinAlign - guide lines", WS_POPUP, b.left, b.top,
                                      b.right - b.left, b.bottom - b.top, nullptr, nullptr,
                                      instance, nullptr);
    if (!g_state->hwnd) {
        if (g_state->font) ::DeleteObject(g_state->font);
        if (g_state->labelFont) ::DeleteObject(g_state->labelFont);
        delete g_state;
        g_state = nullptr;
        return false;
    }
    // See-through enough to place the lines against the windows behind.
    ::SetLayeredWindowAttributes(g_state->hwnd, 0, 190, LWA_ALPHA);
    ::ShowWindow(g_state->hwnd, SW_SHOW);
    ::SetForegroundWindow(g_state->hwnd);
    ::SetFocus(g_state->hwnd);
    WRITE_DEBUG_LOG(L"Guide line editor opened", log::dformat(L"{} line(s)", g_state->lines.size()));
    return true;
}

}  // namespace walign
