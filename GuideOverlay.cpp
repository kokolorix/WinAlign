/**
 * \file GuideOverlay.cpp
 * \ingroup guides
 * \brief Implementation of \ref walign::GuideOverlay.
 */
#include "pch.h"

#include "GuideOverlay.h"

#include <dwmapi.h>

#include <algorithm>

#include "Log.h"

namespace walign {
namespace {

constexpr const wchar_t* kClassName = L"WinAlignGuides";

constexpr COLORREF kKey    = RGB(1, 2, 3);        ///< Transparent.
constexpr COLORREF kAccent = RGB(28, 111, 232);   ///< Nearest side and exact alignment.
constexpr COLORREF kQuiet  = RGB(112, 112, 112);  ///< The farther sides.
constexpr COLORREF kPaper  = RGB(255, 255, 255);  ///< Labels and the halo of the lines.

constexpr int kToleranceDip = 8;  ///< An edge this close counts as nearly aligned, and snaps.

/// Reads what is actually visible of a window, without the invisible resize border.
bool VisibleFrame(HWND window, RECT& frame) {
    return SUCCEEDED(::DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &frame,
                                             sizeof(frame))) ||
           ::GetWindowRect(window, &frame);
}

/// Is \p inner completely covered by \p outer?
bool Covers(const RECT& outer, const RECT& inner) {
    return outer.left <= inner.left && outer.top <= inner.top && outer.right >= inner.right &&
           outer.bottom >= inner.bottom;
}

/// An ordinary window the user sees - not the desktop, the taskbar or a helper.
bool IsUserWindow(HWND window) {
    if (!::IsWindowVisible(window) || ::IsIconic(window)) return false;

    const LONG_PTR ex = ::GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (ex & (WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return false;

    DWORD cloaked = 0;  // other virtual desktops, suspended Store apps
    if (SUCCEEDED(::DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
        cloaked) {
        return false;
    }
    wchar_t name[32] = {};
    ::GetClassNameW(window, name, ARRAYSIZE(name));
    return ::lstrcmpW(name, L"Progman") != 0 && ::lstrcmpW(name, L"WorkerW") != 0;
}

/// Docked by Windows to a half or a quarter of the screen?
bool IsArranged(HWND window) {
    using Fn = BOOL(WINAPI*)(HWND);  // no import library has it
    static const Fn isArranged = reinterpret_cast<Fn>(
        reinterpret_cast<void*>(::GetProcAddress(::GetModuleHandleW(L"user32.dll"), "IsWindowArranged")));
    return isArranged && isArranged(window);
}

}  // namespace

GuideOverlay::~GuideOverlay() {
    Destroy();
}

bool GuideOverlay::Create(HINSTANCE instance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &GuideOverlay::WndProc;
    wc.hInstance = instance;
    wc.lpszClassName = kClassName;
    if (!::RegisterClassExW(&wc)) return false;

    hwnd_ = ::CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, kClassName,
        L"WinAlign guides", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
    return hwnd_ && ::SetLayeredWindowAttributes(hwnd_, kKey, 0, LWA_COLORKEY);
}

void GuideOverlay::Destroy() {
    target_ = nullptr;
    ReleaseBuffer();
    if (hwnd_) ::DestroyWindow(hwnd_);
    hwnd_ = nullptr;
}

void GuideOverlay::ReleaseBuffer() {
    if (buffer_) {
        ::SelectObject(buffer_, oldFont_);
        ::SelectObject(buffer_, oldBitmap_);
        ::DeleteDC(buffer_);
    }
    if (bitmap_) ::DeleteObject(bitmap_);
    if (font_) ::DeleteObject(font_);
    buffer_ = nullptr;
    bitmap_ = nullptr;
    font_ = nullptr;
    monitor_ = nullptr;
    drawn_.clear();
}

void GuideOverlay::Begin(HWND window, const GuideOptions& options) {
    if (!hwnd_) return;
    target_ = window;
    options_ = options;
    frame_ = RECT{};
    if (!VisibleFrame(window, start_)) start_ = RECT{};
    Update();
}

void GuideOverlay::Snap() {
    if (!target_ || !options_.snap || (::GetAsyncKeyState(VK_CONTROL) & 0x8000) ||
        ::IsZoomed(target_) || ::IsIconic(target_) || IsArranged(target_)) {
        return;
    }
    Update();  // the last step may not have been reported
    if (!target_) return;

    const Guides guides = ComputeGuides(frame_, area_, others_, Px(kToleranceDip));
    const RECT to = ComputeSnap(start_, frame_, guides.aligns);
    RECT window{};
    if (::EqualRect(&to, &frame_) || !::GetWindowRect(target_, &window)) return;

    // The window is larger than its visible frame by the invisible border.
    window.left += to.left - frame_.left;
    window.top += to.top - frame_.top;
    window.right += to.right - frame_.right;
    window.bottom += to.bottom - frame_.bottom;

    const bool sameSize = to.right - to.left == frame_.right - frame_.left &&
                          to.bottom - to.top == frame_.bottom - frame_.top;
    // Asynchronous, so that a program that hangs does not block this one.
    if (::SetWindowPos(target_, nullptr, window.left, window.top, window.right - window.left,
                       window.bottom - window.top,
                       SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS |
                           (sameSize ? SWP_NOSIZE : 0))) {
        WRITE_DEBUG_LOG(L"Window snapped",
                        log::dformat(L"{}, {}, {}, {} -> {}, {}, {}, {}", frame_.left, frame_.top,
                                     frame_.right, frame_.bottom, to.left, to.top, to.right,
                                     to.bottom));
    } else {
        WRITE_WARNING_LOG(L"Window could not be snapped", log::dformat(L"error {}", ::GetLastError()));
    }
}

void GuideOverlay::End() {
    target_ = nullptr;
    if (hwnd_) ::ShowWindow(hwnd_, SW_HIDE);
    ReleaseBuffer();  // a screen of pixels is not worth keeping until the next time
    others_.clear();
}

void GuideOverlay::Update() {
    if (!target_) return;

    RECT frame{};
    if (!VisibleFrame(target_, frame) || ::EqualRect(&frame, &frame_)) return;
    frame_ = frame;

    const HMONITOR monitor = ::MonitorFromRect(&frame, MONITOR_DEFAULTTONEAREST);
    if (monitor != monitor_ && !MoveToMonitor(monitor)) {
        WRITE_WARNING_LOG(L"Guides could not be drawn on this monitor", log::Describe(target_));
        End();
        return;
    }
    if (!options_.draws()) return;
    Guides guides = ComputeGuides(frame, area_, others_, Px(kToleranceDip));
    // A centre alignment runs through the middle of the window, across the
    // whole screen when it is the work area's: it belongs to the crosshair.
    std::erase_if(guides.aligns, [this](const AlignLine& a) {
        return a.kind == AlignKind::Centre ? !options_.crosshair : !options_.align;
    });
    if (!options_.crosshair) guides.distances.clear();
    Draw(guides, frame);
}

bool GuideOverlay::MoveToMonitor(HMONITOR monitor) {
    ReleaseBuffer();

    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!::GetMonitorInfoW(monitor, &info)) return false;
    area_ = info.rcWork;
    dpi_ = DpiForPoint(POINT{area_.left, area_.top});
    const int width = area_.right - area_.left;
    const int height = area_.bottom - area_.top;

    CollectWindows();
    if (!options_.draws()) {
        monitor_ = monitor;
        return true;
    }

    HDC screen = ::GetDC(nullptr);
    buffer_ = ::CreateCompatibleDC(screen);
    bitmap_ = ::CreateCompatibleBitmap(screen, width, height);
    ::ReleaseDC(nullptr, screen);
    font_ = ::CreateFontW(-Px(12), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                          OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                          DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    if (!buffer_ || !bitmap_ || !font_) {
        ReleaseBuffer();
        return false;
    }
    oldBitmap_ = ::SelectObject(buffer_, bitmap_);
    oldFont_ = ::SelectObject(buffer_, font_);
    ::SetBkMode(buffer_, TRANSPARENT);
    monitor_ = monitor;

    const RECT all{0, 0, width, height};
    HBRUSH key = ::CreateSolidBrush(kKey);
    ::FillRect(buffer_, &all, key);
    ::DeleteObject(key);

    // Directly behind the moving window.
    ::SetWindowPos(hwnd_, target_, area_.left, area_.top, width, height,
                   SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
    ::InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void GuideOverlay::CollectWindows() {
    others_.clear();
    if (!options_.draws() && !options_.snap) return;

    // EnumWindows runs from top to bottom, so whatever could cover a window
    // has been seen before it. A window nobody can see is no help to align to.
    struct Search {
        const GuideOverlay* self;
        std::vector<RECT> seen;
        std::vector<RECT> found;
    } search{this, {}, {}};

    ::EnumWindows(
        [](HWND window, LPARAM param) -> BOOL {
            auto& s = *reinterpret_cast<Search*>(param);
            RECT frame{};
            RECT common{};
            if (window == s.self->target_ || !IsUserWindow(window) ||
                !VisibleFrame(window, frame) ||
                !::IntersectRect(&common, &frame, &s.self->area_)) {
                return TRUE;
            }
            const bool hidden = std::any_of(s.seen.begin(), s.seen.end(),
                                            [&](const RECT& r) { return Covers(r, common); });
            s.seen.push_back(frame);
            // The edges of a maximized window are those of the work area.
            if (!hidden && !::IsZoomed(window)) s.found.push_back(frame);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    others_ = std::move(search.found);
}

// --- Drawing ---------------------------------------------------------------

void GuideOverlay::Fill(RECT r, COLORREF color) {
    ::SetDCBrushColor(buffer_, color);
    ::FillRect(buffer_, &r, static_cast<HBRUSH>(::GetStockObject(DC_BRUSH)));
}

void GuideOverlay::DrawLine(bool horizontal, int at, int from, int to, COLORREF color,
                            bool dashed) {
    const int width = std::max(1, Px(1));
    const int halo = std::max(1, Px(1));
    const int dash = Px(8);
    auto rect = [&](int a, int b, int grow) {
        return horizontal ? RECT{a, at - grow, b, at + width + grow}
                          : RECT{at - grow, a, at + width + grow, b};
    };
    // The light halo keeps the line visible on a background of any colour.
    const RECT outer = rect(from, to, halo);
    drawn_.push_back(outer);
    Fill(outer, kPaper);
    if (!dashed) {
        Fill(rect(from, to, 0), color);
        return;
    }
    for (int p = from; p < to; p += 2 * dash) Fill(rect(p, std::min(p + dash, to), 0), color);
}

SIZE GuideOverlay::LabelSize(const std::wstring& text) const {
    SIZE size{};
    ::GetTextExtentPoint32W(buffer_, text.c_str(), static_cast<int>(text.size()), &size);
    return SIZE{size.cx + 2 * Px(6), size.cy + 2 * Px(2)};
}

void GuideOverlay::DrawLabel(const std::wstring& text, POINT centre, COLORREF color) {
    const SIZE size = LabelSize(text);
    const int maxX = std::max(0, static_cast<int>(area_.right - area_.left - size.cx));
    const int maxY = std::max(0, static_cast<int>(area_.bottom - area_.top - size.cy));
    RECT r{};
    r.left = std::clamp(static_cast<int>(centre.x - size.cx / 2), 0, maxX);
    r.top = std::clamp(static_cast<int>(centre.y - size.cy / 2), 0, maxY);
    r.right = r.left + size.cx;
    r.bottom = r.top + size.cy;
    drawn_.push_back(r);

    const HGDIOBJ brush = ::SelectObject(buffer_, ::GetStockObject(DC_BRUSH));
    const HGDIOBJ pen = ::SelectObject(buffer_, ::GetStockObject(DC_PEN));
    ::SetDCBrushColor(buffer_, kPaper);
    ::SetDCPenColor(buffer_, color);
    ::RoundRect(buffer_, r.left, r.top, r.right, r.bottom, Px(8), Px(8));
    ::SelectObject(buffer_, pen);
    ::SelectObject(buffer_, brush);

    ::SetTextColor(buffer_, color);
    ::DrawTextW(buffer_, text.c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

void GuideOverlay::Draw(const Guides& guides, const RECT& frame) {
    // Take back the previous drawing; it has to be refreshed on screen, too.
    for (const RECT& r : drawn_) {
        Fill(r, kKey);
        ::InvalidateRect(hwnd_, &r, FALSE);
    }
    drawn_.clear();

    RECT window = frame;
    ::OffsetRect(&window, -area_.left, -area_.top);
    const int line = std::max(1, Px(1));

    for (const AlignLine& a : guides.aligns) {
        const int origin = a.vertical ? area_.left : area_.top;
        const int cross = a.vertical ? area_.top : area_.left;
        int at = a.at - origin;
        // Just outside the edge, where the moving window does not hide it.
        if (a.kind == AlignKind::LowEdge) at -= line;
        // The edges of the work area themselves: just inside, or it is not seen.
        const int size = a.vertical ? area_.right - area_.left : area_.bottom - area_.top;
        at = std::clamp(at, 0, std::max(0, size - line));
        DrawLine(!a.vertical, at, a.from - cross - Px(12), a.to - cross + Px(12), kAccent,
                 a.offset != 0);
    }

    for (const DistanceLine& d : guides.distances) {
        const int origin = d.horizontal ? area_.left : area_.top;
        const int cross = d.horizontal ? area_.top : area_.left;
        const COLORREF color = d.nearest ? kAccent : kQuiet;
        const int at = d.at - cross;
        const int from = d.from - origin;
        const int to = d.to - origin;
        DrawLine(d.horizontal, at, from, to, color, false);

        // Anchor at the edge of the work area.
        const int half = Px(4);
        const int thick = Px(3);
        const int a = d.edgeAtFrom ? from : to - thick;
        const RECT anchor = d.horizontal ? RECT{a, at - half, a + thick, at + half + line}
                                         : RECT{at - half, a, at + half + line, a + thick};
        drawn_.push_back(anchor);
        Fill(anchor, color);
    }
    // Labels last, so that no line crosses a number.
    for (const DistanceLine& d : guides.distances) {
        const std::wstring text = std::to_wstring(d.to - d.from);
        const SIZE size = LabelSize(text);
        const int length = d.horizontal ? size.cx : size.cy;
        const int middle = d.from + (d.to - d.from) / 2;
        POINT centre = d.horizontal ? POINT{middle - area_.left, d.at - area_.top}
                                    : POINT{d.at - area_.left, middle - area_.top};
        // A gap too short for the number: put it beside the window's edge line.
        if (d.to - d.from < length + Px(8)) {
            if (d.horizontal) {
                centre.x = d.edgeAtFrom ? size.cx / 2 : area_.right - area_.left - size.cx / 2;
                centre.y = window.top - size.cy;
            } else {
                centre.y = d.edgeAtFrom ? size.cy / 2 : area_.bottom - area_.top - size.cy / 2;
                centre.x = window.left - size.cx;
            }
        }
        DrawLabel(text, centre, d.nearest ? kAccent : kQuiet);
    }

    // Position and size, under the lower left corner or above the upper one.
    if (options_.crosshair) {
        const std::wstring info = log::dformat(
            L"{}, {}   {} \u00D7 {}", frame.left - area_.left, frame.top - area_.top,
            frame.right - frame.left, frame.bottom - frame.top);
        const SIZE size = LabelSize(info);
        const int gap = Px(8);
        int y = window.bottom + gap + size.cy / 2;
        if (y + size.cy / 2 > area_.bottom - area_.top) y = window.top - gap - size.cy / 2;
        if (y - size.cy / 2 >= 0) DrawLabel(info, POINT{window.left + size.cx / 2, y}, kAccent);
    }

    for (const RECT& r : drawn_) ::InvalidateRect(hwnd_, &r, FALSE);
    ::UpdateWindow(hwnd_);
}

LRESULT CALLBACK GuideOverlay::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    const auto* self = reinterpret_cast<const GuideOverlay*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = ::BeginPaint(hwnd, &ps);
        if (self && self->buffer_) {
            ::BitBlt(dc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right - ps.rcPaint.left,
                     ps.rcPaint.bottom - ps.rcPaint.top, self->buffer_, ps.rcPaint.left,
                     ps.rcPaint.top, SRCCOPY);
        }
        ::EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    default:
        return ::DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

}  // namespace walign
