/**
 * \file GuideOverlay.cpp
 * \ingroup guides
 * \brief Implementation of \ref walign::GuideOverlay.
 */
#include "pch.h"

#include "GuideOverlay.h"

#include <dwmapi.h>

#include <algorithm>

#include "DarkMode.h"
#include "Log.h"
#include "MonitorMap.h"

namespace walign {
namespace {

constexpr const wchar_t* kClassName = L"WinAlignGuides";

constexpr COLORREF kKey    = RGB(1, 2, 3);        ///< Transparent.

/// A colour that can be drawn: the key colour itself would be transparent.
COLORREF Visible(COLORREF c) {
    return c == kKey ? RGB(0, 2, 3) : c;
}

/// \return The opacity of a layer for \c SetLayeredWindowAttributes.
BYTE Alpha(const LineLook& look) {
    return static_cast<BYTE>(::MulDiv(std::clamp(look.opacity, 0, 100), 255, 100));
}

/// The style of an alignment line: \ref LineStyle::Auto tells close from exact.
LineStyle AlignStyle(LineStyle style, bool exact) {
    if (style != LineStyle::Auto) return style;
    return exact ? LineStyle::Solid : LineStyle::Dashed;
}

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

/// \return The bounding box of all monitors, or \p fallback if there is only one.
RECT AllMonitors(const RECT& fallback) {
    struct Union {
        RECT box{};
        int  count = 0;
    } u;
    ::EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR, HDC, LPRECT r, LPARAM param) -> BOOL {
            auto& u = *reinterpret_cast<Union*>(param);
            if (u.count++ == 0) u.box = *r;
            else ::UnionRect(&u.box, &u.box, r);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&u));
    return u.count > 1 ? u.box : fallback;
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

    for (Layer* layer : {&edges_, &crosshair_}) {
        layer->hwnd = ::CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, kClassName,
            L"WinAlign guides", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, layer);
        if (!layer->hwnd ||
            !::SetLayeredWindowAttributes(layer->hwnd, kKey, 255, LWA_COLORKEY | LWA_ALPHA)) {
            return false;
        }
    }
    return true;
}

void GuideOverlay::Destroy() {
    target_ = nullptr;
    ReleaseBuffer();
    for (Layer* layer : {&edges_, &crosshair_}) {
        if (layer->hwnd) ::DestroyWindow(layer->hwnd);
        layer->hwnd = nullptr;
    }
}

void GuideOverlay::ReleaseLayer(Layer& layer) {
    if (layer.buffer) {
        ::SelectObject(layer.buffer, layer.oldFont);
        ::SelectObject(layer.buffer, layer.oldBitmap);
        ::DeleteDC(layer.buffer);
    }
    if (layer.bitmap) ::DeleteObject(layer.bitmap);
    layer.buffer = nullptr;
    layer.bitmap = nullptr;
    layer.drawn.clear();
}

void GuideOverlay::ReleaseBuffer() {
    ReleaseLayer(edges_);
    ReleaseLayer(crosshair_);
    if (font_) ::DeleteObject(font_);
    font_ = nullptr;
    monitor_ = nullptr;
}

void GuideOverlay::Begin(HWND window, const GuideOptions& options) {
    if (!edges_.hwnd || !crosshair_.hwnd) return;
    target_ = window;
    options_ = options;
    frame_ = RECT{};
    if (!VisibleFrame(window, start_)) start_ = RECT{};
    // The middle of a line follows the app mode, so it reads like text there.
    dark_ = darkmode::IsDark();
    core_ = dark_ ? RGB(255, 255, 255) : RGB(0, 0, 0);
    ::SetLayeredWindowAttributes(edges_.hwnd, kKey, Alpha(options_.edgeLook),
                                 LWA_COLORKEY | LWA_ALPHA);
    ::SetLayeredWindowAttributes(crosshair_.hwnd, kKey, Alpha(options_.crosshairLook),
                                 LWA_COLORKEY | LWA_ALPHA);
    Update();
}

void GuideOverlay::Snap() {
    if (!target_ || !options_.snap || (::GetAsyncKeyState(VK_CONTROL) & 0x8000) ||
        ::IsZoomed(target_) || ::IsIconic(target_) || IsArranged(target_)) {
        return;
    }
    Update();  // the last step may not have been reported
    if (!target_) return;

    const Guides guides =
        ComputeGuides(start_, frame_, area_, others_, fixed_, Px(options_.toleranceDip));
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
    for (Layer* layer : {&edges_, &crosshair_}) {
        if (layer->hwnd) ::ShowWindow(layer->hwnd, SW_HIDE);
    }
    ReleaseBuffer();  // a screen of pixels is not worth keeping until the next time
    others_.clear();
    fixed_.clear();
    own_ = nullptr;
    map_ = MonitorMap{};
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
    Guides guides = ComputeGuides(start_, frame, area_, others_, fixed_, Px(options_.toleranceDip));
    // A centre alignment is an edge, but it runs through the middle of the
    // window, across the whole screen when it is the work area's - it looks
    // like a crosshair. So it is drawn as an edge, and only with the crosshair.
    std::erase_if(guides.aligns, [this](const AlignLine& a) {
        return !options_.align || (a.kind == AlignKind::Centre && !options_.crosshair);
    });
    if (!options_.crosshair) guides.distances.clear();
    Draw(guides, frame);
}

bool GuideOverlay::CreateBuffer(Layer& layer, int width, int height) {
    HDC screen = ::GetDC(nullptr);
    layer.buffer = ::CreateCompatibleDC(screen);
    layer.bitmap = ::CreateCompatibleBitmap(screen, width, height);
    ::ReleaseDC(nullptr, screen);
    if (!layer.buffer || !layer.bitmap) return false;
    layer.oldBitmap = ::SelectObject(layer.buffer, layer.bitmap);
    layer.oldFont = ::SelectObject(layer.buffer, font_);
    ::SetBkMode(layer.buffer, TRANSPARENT);

    const RECT all{0, 0, width, height};
    HBRUSH key = ::CreateSolidBrush(kKey);
    ::FillRect(layer.buffer, &all, key);
    ::DeleteObject(key);
    return true;
}

bool GuideOverlay::MoveToMonitor(HMONITOR monitor) {
    ReleaseBuffer();

    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!::GetMonitorInfoW(monitor, &info)) return false;
    area_ = info.rcWork;
    CollectLines(info.rcMonitor, options_.lines.empty() ? std::wstring() : MonitorId(info.szDevice));
    // The windows to align with lie here, too. The edges buffer then holds a
    // screen's worth of pixels per monitor, so only when it is asked for.
    edgeArea_ = options_.acrossMonitors ? AllMonitors(area_) : area_;
    map_ = MonitorMap{};
    own_ = nullptr;
    if (options_.acrossMonitors) {
        map_ = MonitorMap::Current(options_.calibrations);
        own_ = map_.Find(monitor);
    }
    dpi_ = DpiForPoint(POINT{area_.left, area_.top});
    const int width = area_.right - area_.left;
    const int height = area_.bottom - area_.top;

    CollectWindows();
    if (!options_.draws()) {
        monitor_ = monitor;
        return true;
    }

    font_ = ::CreateFontW(-Px(12), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                          OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                          DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    // The crosshair buffer also measures the labels, so it is there whenever
    // anything is drawn; its window is shown only for the crosshair.
    if (!font_ || !CreateBuffer(crosshair_, width, height) ||
        ((options_.align || ShowsLines()) && !CreateBuffer(edges_, edgeArea_.right - edgeArea_.left,
                                         edgeArea_.bottom - edgeArea_.top))) {
        ReleaseBuffer();
        return false;
    }
    monitor_ = monitor;

    // Directly behind the moving window; the crosshair goes in last, so it
    // ends up between the window and the edges.
    ShowLayer(edges_, options_.align || ShowsLines(), edgeArea_);
    ShowLayer(crosshair_, options_.crosshair, area_);
    return true;
}

void GuideOverlay::ShowLayer(Layer& layer, bool shown, const RECT& bounds) {
    if (!shown) {
        ::ShowWindow(layer.hwnd, SW_HIDE);
        return;
    }
    ::SetWindowPos(layer.hwnd, target_, bounds.left, bounds.top, bounds.right - bounds.left,
                   bounds.bottom - bounds.top, SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
    ::InvalidateRect(layer.hwnd, nullptr, FALSE);
}

void GuideOverlay::CollectWindows() {
    others_.clear();
    if (!options_.draws() && !options_.snap) return;

    // EnumWindows runs from top to bottom, so whatever could cover a window
    // has been seen before it. A window nobody can see is no help to align to.
    struct Search {
        const GuideOverlay* self;
        RECT area;
        std::vector<RECT> seen;
        std::vector<RECT> found;
    } search{this, edgeArea_, {}, {}};

    ::EnumWindows(
        [](HWND window, LPARAM param) -> BOOL {
            auto& s = *reinterpret_cast<Search*>(param);
            RECT frame{};
            RECT common{};
            if (window == s.self->target_ || !IsUserWindow(window) ||
                !VisibleFrame(window, frame) ||
                !::IntersectRect(&common, &frame, &s.area)) {
                return TRUE;
            }
            const bool hidden = std::any_of(s.seen.begin(), s.seen.end(),
                                            [&](const RECT& r) { return Covers(r, common); });
            s.seen.push_back(frame);
            // The edges of a maximized window are those of the work area.
            if (hidden || ::IsZoomed(window)) return TRUE;
            // A window on another monitor, where it physically lies next to this one.
            const MonitorMap::Monitor* own = s.self->own_;
            const MonitorMap::Monitor* on = own ? s.self->map_.Find(frame) : nullptr;
            if (on && on != own) frame = MonitorMap::Convert(*on, *own, frame);
            s.found.push_back(frame);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    others_ = std::move(search.found);
}

void GuideOverlay::CollectLines(const RECT& monitor, const std::wstring& id) {
    fixed_.clear();
    for (const GuideLine& l : options_.lines) {
        if (!l.On(id)) continue;
        const int at = l.At(monitor);
        // Under the taskbar no window can go, so a line there is of no use.
        const int lo = l.vertical ? area_.left : area_.top;
        const int hi = l.vertical ? area_.right : area_.bottom;
        if (at >= lo && at <= hi) fixed_.push_back({l.vertical, at});
    }
}

// --- Drawing ---------------------------------------------------------------

void GuideOverlay::Fill(Layer& layer, RECT r, COLORREF color) {
    ::SetDCBrushColor(layer.buffer, color);
    ::FillRect(layer.buffer, &r, static_cast<HBRUSH>(::GetStockObject(DC_BRUSH)));
}

void GuideOverlay::DrawLine(Layer& layer, bool horizontal, int at, int from, int to,
                            COLORREF color, LineStyle style) {
    const int width = std::max(1, Px(1));
    const int halo = std::max(1, Px(1));
    auto rect = [&](int a, int b, int grow) {
        return horizontal ? RECT{a, at - grow, b, at + width + grow}
                          : RECT{at - grow, a, at + width + grow, b};
    };
    // A coloured line on each side and the middle in white or black (by app
    // mode): the contrast keeps the line visible on a background of any colour.
    const RECT outer = rect(from, to, halo);
    layer.drawn.push_back(outer);
    Fill(layer, outer, color);

    int on = 0;
    int off = 0;
    switch (style) {
    case LineStyle::Dashed: on = Px(8); off = Px(8); break;
    case LineStyle::Dotted: on = std::max(2, Px(2)); off = std::max(2, Px(3)); break;
    default: break;
    }
    if (on <= 0) {
        Fill(layer, rect(from, to, 0), core_);
        return;
    }
    for (int p = from; p < to; p += on + off) Fill(layer, rect(p, std::min(p + on, to), 0), core_);
}

SIZE GuideOverlay::LabelSize(const std::wstring& text) const {
    SIZE size{};
    ::GetTextExtentPoint32W(crosshair_.buffer, text.c_str(), static_cast<int>(text.size()), &size);
    return SIZE{size.cx + 2 * Px(6), size.cy + 2 * Px(2)};
}

std::wstring GuideOverlay::Amount(int pixels, int total) const {
    if (!options_.percent) return std::to_wstring(pixels);
    const double percent = total > 0 ? 100.0 * pixels / total : 0.0;
    std::wstring text = log::dformat(L"{:.1f}", percent);
    if (text.size() > 2 && text.compare(text.size() - 2, 2, L".0") == 0) text.resize(text.size() - 2);
    return text + L"%";
}

void GuideOverlay::DrawLabel(Layer& layer, const std::wstring& text, POINT centre, COLORREF line,
                             bool filled) {
    const COLORREF back = Visible(options_.labels.back(dark_));
    const COLORREF color = Visible(options_.labels.text(dark_, line));
    const SIZE size = LabelSize(text);
    const int maxX = std::max(0, static_cast<int>(area_.right - area_.left - size.cx));
    const int maxY = std::max(0, static_cast<int>(area_.bottom - area_.top - size.cy));
    RECT r{};
    r.left = std::clamp(static_cast<int>(centre.x - size.cx / 2), 0, maxX);
    r.top = std::clamp(static_cast<int>(centre.y - size.cy / 2), 0, maxY);
    r.right = r.left + size.cx;
    r.bottom = r.top + size.cy;
    layer.drawn.push_back(r);

    HDC dc = layer.buffer;
    const HGDIOBJ brush = ::SelectObject(dc, ::GetStockObject(DC_BRUSH));
    const HGDIOBJ pen = ::SelectObject(dc, ::GetStockObject(DC_PEN));
    ::SetDCBrushColor(dc, filled ? color : back);
    ::SetDCPenColor(dc, color);
    ::RoundRect(dc, r.left, r.top, r.right, r.bottom, Px(8), Px(8));
    ::SelectObject(dc, pen);
    ::SelectObject(dc, brush);

    ::SetTextColor(dc, filled ? back : color);
    ::DrawTextW(dc, text.c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

void GuideOverlay::Erase(Layer& layer) {
    // Take back the previous drawing; it has to be refreshed on screen, too.
    for (const RECT& r : layer.drawn) {
        Fill(layer, r, kKey);
        ::InvalidateRect(layer.hwnd, &r, FALSE);
    }
    layer.drawn.clear();
}

void GuideOverlay::Draw(const Guides& guides, const RECT& frame) {
    if (edges_.buffer) Erase(edges_);
    Erase(crosshair_);

    RECT window = frame;
    ::OffsetRect(&window, -area_.left, -area_.top);
    const int line = std::max(1, Px(1));
    const COLORREF accent = Visible(options_.crosshairLook.color(dark_));
    const int areaW = area_.right - area_.left;
    const int areaH = area_.bottom - area_.top;

    // The user's own guide lines, all of them, below the alignment lines: one
    // the window is aligned with is drawn over again as an edge.
    if (edges_.buffer && options_.showLines) {
        const COLORREF color = Visible(options_.lineLook.color(dark_));
        for (const FixedLine& l : fixed_) {
            const int origin = l.vertical ? edgeArea_.left : edgeArea_.top;
            const int cross = l.vertical ? edgeArea_.top : edgeArea_.left;
            const int lo = l.vertical ? area_.left : area_.top;
            const int hi = l.vertical ? area_.right : area_.bottom;
            const int at = std::clamp(l.at, lo, std::max(lo, hi - line));
            DrawLine(edges_, !l.vertical, at - origin,
                     (l.vertical ? area_.top : area_.left) - cross,
                     (l.vertical ? area_.bottom : area_.right) - cross, color,
                     options_.lineLook.style == LineStyle::Auto ? LineStyle::Dotted
                                                                : options_.lineLook.style);
        }
    }

    for (const AlignLine& a : guides.aligns) {
        Layer& layer = edges_;
        if (!layer.buffer) continue;
        const LineLook& look = options_.edgeLook;
        const int origin = a.vertical ? edgeArea_.left : edgeArea_.top;
        const int cross = a.vertical ? edgeArea_.top : edgeArea_.left;
        // Just outside the edge, where the moving window does not hide it.
        int at = a.kind == AlignKind::LowEdge ? a.at - line : a.at;
        // The edges of the work area themselves: just inside, or it is not seen
        // (or lands on the neighbouring monitor).
        const int lo = a.vertical ? area_.left : area_.top;
        const int hi = a.vertical ? area_.right : area_.bottom;
        if (a.at >= lo && a.at <= hi) at = std::clamp(at, lo, std::max(lo, hi - line));
        const LineStyle style = AlignStyle(look.style, a.offset == 0);
        const COLORREF color = Visible(look.color(dark_));
        const int from = a.from - Px(12);
        const int to = a.to + Px(12);

        if (!own_ || map_.monitors().size() < 2) {
            const int size = a.vertical ? edgeArea_.right - edgeArea_.left : edgeArea_.bottom - edgeArea_.top;
            DrawLine(layer, !a.vertical, std::clamp(at - origin, 0, std::max(0, size - line)),
                     from - cross, to - cross, color, style);
            continue;
        }
        // One piece per monitor, each where the line physically continues on
        // it: the coordinates are those of the moving window's monitor.
        for (const MonitorMap::Monitor& m : map_.monitors()) {
            const RECT r = MonitorMap::Convert(m, *own_, m.rect);
            const int mlo = a.vertical ? r.left : r.top;
            const int mhi = a.vertical ? r.right : r.bottom;
            const int clo = std::max(from, static_cast<int>(a.vertical ? r.top : r.left));
            const int chi = std::min(to, static_cast<int>(a.vertical ? r.bottom : r.right));
            if (at < mlo || at >= mhi || clo >= chi) continue;

            const int lo2 = a.vertical ? m.rect.left : m.rect.top;
            const int hi2 = a.vertical ? m.rect.right : m.rect.bottom;
            const int atM = std::clamp(MonitorMap::Convert(*own_, m, a.vertical, at), lo2,
                                       std::max(lo2, hi2 - line));
            DrawLine(layer, !a.vertical, atM - origin,
                     MonitorMap::Convert(*own_, m, !a.vertical, clo) - cross,
                     MonitorMap::Convert(*own_, m, !a.vertical, chi) - cross, color, style);
        }
    }

    for (const DistanceLine& d : guides.distances) {
        const int origin = d.horizontal ? area_.left : area_.top;
        const int cross = d.horizontal ? area_.top : area_.left;
        const COLORREF color = accent;
        const int at = d.at - cross;
        const int from = d.from - origin;
        const int to = d.to - origin;
        DrawLine(crosshair_, d.horizontal, at, from, to, color, options_.crosshairLook.style);

        // Anchor at the edge of the work area.
        const int half = Px(4);
        const int thick = Px(3);
        const int a = d.edgeAtFrom ? from : to - thick;
        const RECT anchor = d.horizontal ? RECT{a, at - half, a + thick, at + half + line}
                                         : RECT{at - half, a, at + half + line, a + thick};
        crosshair_.drawn.push_back(anchor);
        Fill(crosshair_, anchor, color);
    }
    // Labels last, so that no line crosses a number.
    for (const DistanceLine& d : guides.distances) {
        const std::wstring text = Amount(d.to - d.from, d.horizontal ? areaW : areaH);
        const SIZE size = LabelSize(text);
        const int length = d.horizontal ? size.cx : size.cy;
        const int middle = d.from + (d.to - d.from) / 2;
        POINT centre = d.horizontal ? POINT{middle - area_.left, d.at - area_.top}
                                    : POINT{d.at - area_.left, middle - area_.top};
        // A gap too short for the number: put it beside the window's edge line.
        if (d.to - d.from < length + Px(8)) {
            if (d.horizontal) {
                centre.x = d.edgeAtFrom ? size.cx / 2 : areaW - size.cx / 2;
                centre.y = window.top - size.cy;
            } else {
                centre.y = d.edgeAtFrom ? size.cy / 2 : areaH - size.cy / 2;
                centre.x = window.left - size.cx;
            }
        }
        // The nearer side of each direction: filled, the farther one outlined.
        DrawLabel(crosshair_, text, centre, accent, d.nearest);
    }

    // Position and size, under the lower left corner or above the upper one.
    if (options_.crosshair) {
        const std::wstring info = Amount(window.left, areaW) + L", " + Amount(window.top, areaH) +
                                  L"   " + Amount(frame.right - frame.left, areaW) + L" × " +
                                  Amount(frame.bottom - frame.top, areaH);
        const SIZE size = LabelSize(info);
        const int gap = Px(8);
        int y = window.bottom + gap + size.cy / 2;
        if (y + size.cy / 2 > areaH) y = window.top - gap - size.cy / 2;
        if (y - size.cy / 2 >= 0) DrawLabel(crosshair_, info, POINT{window.left + size.cx / 2, y}, accent, false);
    }

    for (Layer* layer : {&edges_, &crosshair_}) {
        if (!layer->buffer) continue;
        for (const RECT& r : layer->drawn) ::InvalidateRect(layer->hwnd, &r, FALSE);
        ::UpdateWindow(layer->hwnd);
    }
}

LRESULT CALLBACK GuideOverlay::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    const auto* layer = reinterpret_cast<const Layer*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = ::BeginPaint(hwnd, &ps);
        if (layer && layer->buffer) {
            ::BitBlt(dc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right - ps.rcPaint.left,
                     ps.rcPaint.bottom - ps.rcPaint.top, layer->buffer, ps.rcPaint.left,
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
