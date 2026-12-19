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
#include <iterator>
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
    int  pressed = 0;              ///< Button the mouse or a finger went down on.
    bool snap = true;              ///< Lines snap while they are dragged; Ctrl turns it around.
    POINT spot{};                  ///< Last tap or click on the empty layer: where a button adds a line.
    bool hasSpot = false;          ///< \ref spot is set.
    int  lastScreen = -1;          ///< Monitor of the last press, for the keys and buttons.
    UINT32 touch = 0;              ///< The finger or pen that is down, or 0.
    DWORD tapTime = 0;             ///< When the last tap on the empty layer was, for a double tap.
    POINT tap{};                   ///< Where it was.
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

// --- Buttons ------------------------------------------------------------------

/**
 * The buttons at the lower right of the primary monitor, large enough for a
 * finger: the tools in the upper row, Cancel and OK below them. Everything
 * the keyboard does can be done with them.
 */
enum Button {
    kNoButton = 0,
    kCancel, kOk,                                     // lower row, from the right: OK, Cancel
    kVertical, kHorizontal, kDelete, kUnit, kScope, kSnap,  // upper row, from the left
};

constexpr int kTools[] = {kVertical, kHorizontal, kDelete, kUnit, kScope, kSnap};

RECT ButtonRect(const State& s, int b) {
    const RECT& p = s.screens[s.primary].monitor.rect;
    const int w = s.Px(120);
    const int h = s.Px(40);
    const int gap = s.Px(8);
    const int margin = s.Px(24);
    const int bottom = p.bottom - margin;
    if (b == kOk || b == kCancel) {
        const int right = p.right - margin - (b == kCancel ? w + gap : 0);
        return RECT{right - w, bottom - h, right, bottom};
    }
    const int count = static_cast<int>(std::size(kTools));
    const int index = static_cast<int>(std::find(std::begin(kTools), std::end(kTools), b) - std::begin(kTools));
    const int left = p.right - margin - count * w - (count - 1) * gap + index * (w + gap);
    const int top = bottom - 2 * h - gap;
    return RECT{left, top, left + w, top + h};
}

/// \return Whether button \p b can do anything now.
bool Enabled(const State& s, int b) {
    return (b != kDelete && b != kUnit && b != kScope) || s.selected >= 0;
}

int ButtonAt(const State& s, POINT pt) {
    for (const int b : {kCancel, kOk, kVertical, kHorizontal, kDelete, kUnit, kScope, kSnap}) {
        const RECT r = ButtonRect(s, b);
        if (::PtInRect(&r, pt)) return b;
    }
    return kNoButton;
}

std::wstring ButtonText(const State& s, int b) {
    const GuideLine* l = s.selected >= 0 ? &s.lines[s.selected] : nullptr;
    switch (b) {
    case kOk:         return L"OK";
    case kCancel:     return L"Cancel";
    case kVertical:   return L"+ Vertical";
    case kHorizontal: return L"+ Horizontal";
    case kDelete:     return L"Delete";
    case kUnit:       return l && l->percent ? L"Percent" : L"Pixels";
    case kScope:      return l && l->monitor.empty() ? L"All monitors" : L"This monitor";
    case kSnap:       return s.snap ? L"Snap: on" : L"Snap: off";
    default:          return std::wstring();
    }
}

void PaintButton(const State& s, HDC dc, int b) {
    RECT r = ButtonRect(s, b);
    ::OffsetRect(&r, -s.bounds.left, -s.bounds.top);
    const bool enabled = Enabled(s, b);
    const bool hot = enabled && (s.hover == b || s.pressed == b);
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
    ::SetTextColor(dc, ok ? RGB(20, 20, 20) : enabled ? kText : kGone);
    const std::wstring text = ButtonText(s, b);
    ::DrawTextW(dc, text.c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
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
    if (screen.monitor.primary) r.bottom -= s.Px(2 * 40 + 8 + 24);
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
                   L"Tap or click where a line should go, then + Vertical or + Horizontal; a double tap or "
                   L"double click adds a vertical line, with Shift a horizontal one (or V and H at the mouse). "
                   L"Drag a line to move it: it snaps to the middle, the thirds and quarters of the screen "
                   L"and to the edges of the windows (Snap, or hold Ctrl). "
                   L"Drag it off the screen, or select it and press Delete, to remove it.\n"
                   L"Keyboard: arrow keys move the selected line (with Shift by 10), P switches pixels and "
                   L"percent, A this monitor and all monitors, Tab selects the next one.\n"
                   L"OK or Enter saves, Cancel or Esc closes without saving."
                 : L"Tap where a line should go, then + Vertical or + Horizontal on the main monitor");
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
    // Where the buttons add a line.
    if (s.hasSpot) {
        const int arm = s.Px(10);
        const int t = std::max(1, s.Px(2));
        const int x = s.spot.x - s.bounds.left;
        const int y = s.spot.y - s.bounds.top;
        Fill(dc, RECT{x - arm, y - t / 2, x + arm + 1, y - t / 2 + t}, kText);
        Fill(dc, RECT{x - t / 2, y - arm, x - t / 2 + t, y + arm + 1}, kText);
    }
    for (const int b : {kCancel, kOk, kVertical, kHorizontal, kDelete, kUnit, kScope, kSnap}) {
        PaintButton(s, dc, b);
    }
    ::SelectObject(dc, oldFont);
}

/**
 * \return The line nearest to \p pt on its monitor, if one is close enough; else -1.
 * \param reach How close, in DIPs: a finger needs more than the mouse.
 */
int LineAt(const State& s, POINT pt, int reach = 6) {
    const int screen = ScreenAt(s, pt);
    if (screen < 0) return -1;
    const MonitorMap::Monitor& m = s.screens[screen].monitor;
    int best = -1;
    int bestDistance = s.Px(reach) + 1;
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

/// Adds a line at \p pt, vertical if \p vertical, and selects it.
void Add(State& s, POINT pt, bool vertical, bool snap) {
    const int screen = ScreenAt(s, pt);
    if (screen < 0) return;
    GuideLine l;
    l.vertical = vertical;
    l.monitor = s.screens[screen].monitor.id;
    Place(s, l, s.screens[screen], vertical ? pt.x : pt.y, snap);
    s.lines.push_back(std::move(l));
    s.selected = static_cast<int>(s.lines.size()) - 1;
}

void Remove(State& s, int index) {
    if (index < 0 || index >= static_cast<int>(s.lines.size())) return;
    s.lines.erase(s.lines.begin() + index);
    s.selected = -1;
}

/// The monitor the selected line is on: the one last pressed on, or the first that shows it.
const Screen* ScreenOf(const State& s, const GuideLine& l) {
    const int last = s.lastScreen;
    if (last >= 0 && l.On(s.screens[last].monitor.id)) return &s.screens[last];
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

/// \return Whether Ctrl is held: it turns \ref State::snap around.
bool CtrlDown() {
    return (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
}

/// Where the buttons add a line: the last tap, or the middle of the primary work area.
POINT AddSpot(const State& s) {
    if (s.hasSpot) return s.spot;
    const RECT& w = s.screens[s.primary].work;
    return POINT{w.left + (w.right - w.left) / 2, w.top + (w.bottom - w.top) / 2};
}

/// The P key and the Pixels/Percent button.
void ToggleUnit(State& s) {
    if (s.selected < 0) return;
    GuideLine& l = s.lines[s.selected];
    const Screen* screen = ScreenOf(s, l);
    if (!screen) return;
    const int at = l.At(screen->monitor.rect);
    l.percent = !l.percent;
    Place(s, l, *screen, at, false);
}

/// The A key and the monitor button.
void ToggleScope(State& s) {
    if (s.selected < 0) return;
    GuideLine& l = s.lines[s.selected];
    const Screen* screen = ScreenOf(s, l);
    if (screen) l.monitor = l.monitor.empty() ? screen->monitor.id : std::wstring();
}

/**
 * Does what button \p b does.
 * \return \c true if the editor is closed; the state is gone then.
 */
bool Act(State& s, int b) {
    switch (b) {
    case kOk:
        Save(s);
        ::DestroyWindow(s.hwnd);
        return true;
    case kCancel:
        ::DestroyWindow(s.hwnd);
        return true;
    case kVertical:
    case kHorizontal:
        Add(s, AddSpot(s), b == kVertical, s.snap);
        break;
    case kDelete: Remove(s, s.selected); break;
    case kUnit:   ToggleUnit(s); break;
    case kScope:  ToggleScope(s); break;
    case kSnap:   s.snap = !s.snap; break;
    default:      break;
    }
    return false;
}

/**
 * The mouse button or a finger went down at \p pt.
 * \param touch A finger or a pen: lines are easier to hit.
 * \return \c true if something is held now that wants the capture.
 */
bool Press(State& s, POINT pt, bool touch) {
    s.lastScreen = ScreenAt(s, pt);
    s.pressed = ButtonAt(s, pt);
    if (s.pressed != kNoButton) {
        if (!Enabled(s, s.pressed)) s.pressed = kNoButton;
        return s.pressed != kNoButton;
    }
    s.selected = LineAt(s, pt, touch ? 24 : 6);
    if (s.selected >= 0) {
        s.dragScreen = s.lastScreen;
        s.gone = false;
        return true;
    }
    if (s.lastScreen >= 0) {
        s.spot = pt;
        s.hasSpot = true;
    }
    return false;
}

/// The mouse or the finger moved to \p pt while down; \p snap: the line snaps.
void Drag(State& s, POINT pt, bool snap) {
    if (s.dragScreen < 0 || s.selected < 0) return;
    const Screen& screen = s.screens[s.dragScreen];
    GuideLine& l = s.lines[s.selected];
    // Off its monitor, by more than a little: it goes on release.
    RECT keep = screen.monitor.rect;
    ::InflateRect(&keep, s.Px(16), s.Px(16));
    s.gone = !::PtInRect(&keep, pt);
    if (!s.gone) Place(s, l, screen, l.vertical ? pt.x : pt.y, snap);
}

/**
 * The mouse button or the finger came up at \p pt.
 * \return \c true if the editor is closed; the state is gone then.
 */
bool Release(State& s, POINT pt) {
    // A button acts when it is released over the one it was pressed on.
    const int pressed = s.pressed;
    const bool dropped = s.dragScreen >= 0 && s.gone;
    s.pressed = kNoButton;
    s.dragScreen = -1;
    s.gone = false;
    if (dropped) Remove(s, s.selected);
    return pressed != kNoButton && pressed == ButtonAt(s, pt) && Act(s, pressed);
}

/// Lets go of a press without acting on it, e.g. when the capture is lost.
void Cancel(State& s) {
    s.pressed = kNoButton;
    s.dragScreen = -1;
    s.gone = false;
    s.touch = 0;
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

    // --- Fingers and pens. Handled here and not left to the mouse messages
    // Windows would make of them: those come late, a press and hold turns into
    // a right click, and a double tap rarely lands as a double click.
    case WM_POINTERDOWN:
    case WM_POINTERUPDATE:
    case WM_POINTERUP: {
        const UINT32 id = GET_POINTERID_WPARAM(wParam);
        POINTER_INPUT_TYPE type = PT_POINTER;
        if (!::GetPointerType(id, &type) || type == PT_MOUSE) break;  // the mouse messages follow
        // Screen coordinates, unlike those of the mouse messages.
        const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (msg == WM_POINTERDOWN) {
            if (s->touch != 0) return 0;  // one finger at a time
            s->touch = id;
            const bool held = Press(*s, pt, true);
            if (!held && ButtonAt(*s, pt) == kNoButton && s->selected < 0 && s->lastScreen >= 0) {
                // A second tap close to the first, soon after it: a vertical line.
                const int reach = s->Px(24);
                if (::GetTickCount() - s->tapTime <= ::GetDoubleClickTime() &&
                    std::abs(pt.x - s->tap.x) <= reach && std::abs(pt.y - s->tap.y) <= reach) {
                    Add(*s, s->tap, true, s->snap);
                    s->tapTime = 0;
                } else {
                    s->tapTime = ::GetTickCount();
                    s->tap = pt;
                }
            }
        } else if (id == s->touch) {
            if (msg == WM_POINTERUPDATE) {
                Drag(*s, pt, s->snap);
            } else {
                s->touch = 0;
                if (Release(*s, pt)) return 0;  // closed
            }
        }
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_POINTERCAPTURECHANGED:
        if (GET_POINTERID_WPARAM(wParam) == s->touch) {
            Cancel(*s);
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;

    // --- The mouse
    case WM_LBUTTONDOWN:
        if (Press(*s, ScreenPoint(*s, lParam), false)) ::SetCapture(hwnd);
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDBLCLK: {
        const POINT pt = ScreenPoint(*s, lParam);
        if (ButtonAt(*s, pt) != kNoButton) {
            // Two quick clicks on a button are two clicks.
            if (Press(*s, pt, false)) ::SetCapture(hwnd);
        } else if (LineAt(*s, pt) < 0) {
            Add(*s, pt, (wParam & MK_SHIFT) == 0, s->snap != ((wParam & MK_CONTROL) != 0));
        }
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_RBUTTONUP:
        Remove(*s, LineAt(*s, ScreenPoint(*s, lParam)));
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_MOUSEMOVE: {
        const POINT pt = ScreenPoint(*s, lParam);
        const int hover = ButtonAt(*s, pt);
        if (hover != s->hover) {
            s->hover = hover;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (s->dragScreen >= 0) {
            Drag(*s, pt, s->snap != ((wParam & MK_CONTROL) != 0));
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        const POINT pt = ScreenPoint(*s, lParam);
        const bool captured = ::GetCapture() == hwnd;
        if (Release(*s, pt)) return 0;  // closed
        if (captured) ::ReleaseCapture();
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_CAPTURECHANGED:
        if (s->touch == 0) {
            Cancel(*s);
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_SETCURSOR: {
        POINT pt{};
        ::GetCursorPos(&pt);
        const int button = ButtonAt(*s, pt);
        if (button != kNoButton) {
            ::SetCursor(::LoadCursorW(nullptr, Enabled(*s, button) ? IDC_HAND : IDC_ARROW));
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

    // --- The keyboard
    case WM_KEYDOWN: {
        const bool shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
        POINT mouse{};
        ::GetCursorPos(&mouse);
        switch (wParam) {
        case VK_ESCAPE:
            Act(*s, kCancel);
            return 0;
        case VK_RETURN:
            Act(*s, kOk);
            return 0;
        case 'V':
        case 'H':
            s->lastScreen = ScreenAt(*s, mouse);
            Add(*s, mouse, wParam == 'V', s->snap != CtrlDown());
            break;
        case VK_TAB: {
            const int count = static_cast<int>(s->lines.size());
            if (count == 0) return 0;
            s->selected = s->selected < 0 ? (shift ? count - 1 : 0)
                                          : (s->selected + (shift ? count - 1 : 1)) % count;
            break;
        }
        case VK_DELETE:
        case VK_BACK:
            Remove(*s, s->selected);
            break;
        case 'P':
            ToggleUnit(*s);
            break;
        case 'A':
            ToggleScope(*s);
            break;
        case VK_LEFT:
        case VK_UP:
        case VK_RIGHT:
        case VK_DOWN: {
            if (s->selected < 0 || s->dragScreen >= 0) return 0;
            GuideLine& l = s->lines[s->selected];
            const bool horizontalKey = wParam == VK_LEFT || wParam == VK_RIGHT;
            if (horizontalKey != l.vertical) return 0;
            const Screen* screen = ScreenOf(*s, l);
            if (!screen) return 0;
            const int step = (shift ? 10 : 1) * (wParam == VK_LEFT || wParam == VK_UP ? -1 : 1);
            Place(*s, l, *screen, l.At(screen->monitor.rect) + step, false);
            break;
        }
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
        if (s->labelFont) ::DeleteObject(s->labelFont);
        delete s;
        g_state = nullptr;
        return 0;

    default:
        break;
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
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
