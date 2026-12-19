/**
 * \file SettingsWindow.cpp
 * \ingroup ui
 * \brief Implementation of the settings window.
 *
 * One window, no child controls: navigation, cards, switches and buttons are
 * drawn with Direct2D and hit-tested by hand. Native child controls would not
 * sit on the Mica backdrop - GDI knows no alpha, so they would punch opaque
 * holes into it - and the WinUI ones need the Windows App SDK.
 *
 * All coordinates below are DIPs (1/96 inch); the render target is told the
 * window's DPI, and mouse positions are converted on the way in.
 */
#include "pch.h"

#include "SettingsWindow.h"

#include <commdlg.h>
#include <d2d1.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "AboutDialog.h"
#include "Config.h"
#include "DarkMode.h"
#include "JsonEdit.h"
#include "Log.h"
#include "Resource.h"
#include "SettingsBackup.h"

#pragma comment(lib, "comdlg32.lib")  // ChooseColor

namespace walign {
namespace {

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

/// Owning pointer for a COM interface; enough for what this file needs.
template <typename T>
class Com {
public:
    Com() = default;
    ~Com() { Reset(); }
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;

    T* operator->() const { return p_; }
    T* get() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }

    /// Releases the current pointer and returns the slot for an out parameter.
    T** put() {
        Reset();
        return &p_;
    }

    void Reset() {
        if (p_) p_->Release();
        p_ = nullptr;
    }

private:
    T* p_ = nullptr;
};

/// Window class of the settings window.
constexpr const wchar_t* kClassName = L"WinAlignSettings";

/// Initial client size and the smallest one, in DIPs.
constexpr float kInitialWidth = 1000.0f;
constexpr float kInitialHeight = 720.0f;
constexpr float kMinWidth = 680.0f;
constexpr float kMinHeight = 460.0f;

/** \name Layout, in DIPs, after the WinUI 3 Settings design
 *  \{ */
constexpr float kNavWidth = 296.0f;       ///< Width of the navigation pane.
constexpr float kNavTop = 64.0f;          ///< First navigation item.
constexpr float kNavItemHeight = 36.0f;   ///< Height of a navigation item.
constexpr float kNavItemGap = 4.0f;       ///< Space between navigation items.
constexpr float kNavMargin = 12.0f;       ///< Left and right inset of the items.
constexpr float kNavBottom = 12.0f;       ///< Space below the Exit item at the foot of the pane.
constexpr float kContentPad = 40.0f;      ///< Left and right padding of the page.
constexpr float kContentMaxWidth = 1000.0f;  ///< Cards do not grow past this.
constexpr float kTitleTop = 20.0f;        ///< Top of the page title.
constexpr float kTitleHeight = 44.0f;     ///< Height of the page title row.
constexpr float kCardsTop = 84.0f;        ///< Top of the first card (before scrolling).
constexpr float kCardHeight = 68.0f;      ///< Card with a description.
constexpr float kCardHeightShort = 54.0f; ///< Card with a title only.
constexpr float kCardGap = 4.0f;          ///< Space between cards.
constexpr float kCardPad = 18.0f;         ///< Inner left and right padding of a card.
constexpr float kHeaderGap = 30.0f;       ///< Space above a group heading.
constexpr float kHeaderHeight = 30.0f;    ///< Height of a group heading.
constexpr float kRadius = 4.0f;           ///< Corner radius of cards and controls.
constexpr float kControlHeight = 32.0f;   ///< Height of drop-downs and buttons.
constexpr float kToggleWidth = 40.0f;     ///< Toggle switch track.
constexpr float kToggleHeight = 20.0f;
constexpr float kChoiceWidth = 220.0f;    ///< Drop-down button of a choice.
constexpr float kSwatchSize = 16.0f;      ///< Colour square in a colour choice.
constexpr float kWheelStep = 48.0f;       ///< Scroll distance of one wheel notch.
/** \} */

/// Timer that picks up the answer of the settings share probe, see SettingsBackup.h.
constexpr UINT_PTR kTimerBackup = 1;
/// How often that timer looks. It only reads the stored answer, it never asks the drive.
constexpr UINT kBackupPollMs = 1000;

/// \c DWMWA_USE_IMMERSIVE_DARK_MODE; 19 before Windows 10 20H1.
constexpr DWORD kDwmDarkMode = 20;
constexpr DWORD kDwmDarkModeOld = 19;
/// \c DWMWA_WINDOW_CORNER_PREFERENCE and \c DWMWCP_ROUND (Windows 11).
constexpr DWORD kDwmCornerPreference = 33;
constexpr DWORD kDwmCornerRound = 2;
/// \c DWMWA_SYSTEMBACKDROP_TYPE and \c DWMSBT_MAINWINDOW (Mica), 22H2+.
constexpr DWORD kDwmBackdropType = 38;
constexpr DWORD kDwmBackdropMica = 2;
/// First build with \c DWMWA_SYSTEMBACKDROP_TYPE.
constexpr DWORD kBuildBackdrop = 22621;

/// The real Windows build number (\c GetVersionEx lies without a manifest entry).
DWORD WindowsBuild() {
    using Fn = void(WINAPI*)(DWORD*, DWORD*, DWORD*);
    HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll");
    auto fn = ntdll ? reinterpret_cast<Fn>(reinterpret_cast<void*>(
                          ::GetProcAddress(ntdll, "RtlGetNtVersionNumbers")))
                    : nullptr;
    if (!fn) return 0;
    DWORD major = 0, minor = 0, build = 0;
    fn(&major, &minor, &build);
    return major >= 10 ? (build & 0x0FFFFFFF) : 0;
}

/// \return A colour from 0-255 components and an opacity 0-1.
D2D1_COLOR_F Rgba(int r, int g, int b, float a = 1.0f) {
    return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a);
}

/// \return White or black at opacity \p a.
D2D1_COLOR_F White(float a) { return Rgba(255, 255, 255, a); }
D2D1_COLOR_F Black(float a) { return Rgba(0, 0, 0, a); }

/// \return \p r shrunk by \p d on every side.
D2D1_RECT_F Inset(const D2D1_RECT_F& r, float d) {
    return D2D1::RectF(r.left + d, r.top + d, r.right - d, r.bottom - d);
}

/// \return \c true if \p pt lies in \p r.
bool Contains(const D2D1_RECT_F& r, D2D1_POINT_2F pt) {
    return pt.x >= r.left && pt.x < r.right && pt.y >= r.top && pt.y < r.bottom;
}

// ---------------------------------------------------------------------------
// Theme
// ---------------------------------------------------------------------------

bool HighContrast();

/**
 * \brief Puts a window on the Mica backdrop and rounds its corners.
 *
 * Mica is a Windows 11 22H2 attribute; before that the window keeps the solid
 * background of the Settings app. Extending the frame is what lets the
 * backdrop show through the transparent client pixels.
 *
 * \return \c true if the client area is to be painted transparent.
 */
bool SetBackdrop(HWND window) {
    bool mica = false;
    if (WindowsBuild() >= kBuildBackdrop && !HighContrast()) {
        const DWORD type = kDwmBackdropMica;
        if (SUCCEEDED(::DwmSetWindowAttribute(window, kDwmBackdropType, &type, sizeof(type)))) {
            const MARGINS margins{-1, -1, -1, -1};
            mica = SUCCEEDED(::DwmExtendFrameIntoClientArea(window, &margins));
        }
    }
    const DWORD corner = kDwmCornerRound;
    ::DwmSetWindowAttribute(window, kDwmCornerPreference, &corner, sizeof(corner));
    return mica;
}

/// Draws the title bar of \p window light or dark.
void SetDarkTitle(HWND window, bool darkMode) {
    const BOOL dark = darkMode ? TRUE : FALSE;
    if (FAILED(::DwmSetWindowAttribute(window, kDwmDarkMode, &dark, sizeof(dark)))) {
        ::DwmSetWindowAttribute(window, kDwmDarkModeOld, &dark, sizeof(dark));
    }
}

/**
 * \brief The colours of one app mode.
 *
 * The values are the WinUI 3 theme resources (Fluent 2) the Settings app is
 * drawn with: mostly white or black at a low opacity, so that the backdrop
 * shows through and tints them.
 */
struct Theme {
    bool dark = false;
    D2D1_COLOR_F background;       ///< Solid background where there is no Mica.
    D2D1_COLOR_F text;             ///< TextFillColorPrimary.
    D2D1_COLOR_F textSecondary;    ///< TextFillColorSecondary.
    D2D1_COLOR_F textDisabled;     ///< TextFillColorDisabled.
    D2D1_COLOR_F card;             ///< CardBackgroundFillColorDefault.
    D2D1_COLOR_F cardHover;        ///< Card under the pointer.
    D2D1_COLOR_F cardStroke;       ///< CardStrokeColorDefault.
    D2D1_COLOR_F control;          ///< ControlFillColorDefault.
    D2D1_COLOR_F controlHover;     ///< ControlFillColorSecondary.
    D2D1_COLOR_F controlPressed;   ///< ControlFillColorTertiary.
    D2D1_COLOR_F controlStroke;    ///< ControlStrokeColorDefault.
    D2D1_COLOR_F controlStrokeBottom;  ///< The darker bottom edge of a control.
    D2D1_COLOR_F strongStroke;     ///< ControlStrongStrokeColorDefault (switch off).
    D2D1_COLOR_F knobOff;          ///< Knob of a switch that is off.
    D2D1_COLOR_F subtleHover;      ///< SubtleFillColorSecondary (navigation hover).
    D2D1_COLOR_F subtleSelected;   ///< Selected navigation item.
    D2D1_COLOR_F accent;           ///< Accent colour as WinUI uses it in this mode.
    D2D1_COLOR_F accentHover;      ///< Accent under the pointer.
    D2D1_COLOR_F onAccent;         ///< Text and knob on the accent.
    D2D1_COLOR_F errorBack;        ///< InfoBar background, severity error.
    D2D1_COLOR_F errorIcon;        ///< InfoBar icon, severity error.
    D2D1_COLOR_F focus;            ///< Keyboard focus ring.
};

/**
 * \brief Reads one entry of the accent palette Windows derives from the accent.
 *
 * \c AccentPalette holds eight RGBA entries: Light3, Light2, Light1, the
 * accent itself, Dark1, Dark2, Dark3 and one unused.
 */
bool AccentPaletteEntry(int index, D2D1_COLOR_F& out) {
    BYTE palette[32] = {};
    DWORD size = sizeof(palette);
    if (::RegGetValueW(HKEY_CURRENT_USER,
                       L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                       L"AccentPalette", RRF_RT_REG_BINARY, nullptr, palette,
                       &size) != ERROR_SUCCESS ||
        size < 32) {
        return false;
    }
    const BYTE* e = palette + index * 4;
    out = Rgba(e[0], e[1], e[2]);
    return true;
}

/// Builds the theme for the current app mode and accent colour.
Theme MakeTheme(bool dark) {
    Theme t;
    t.dark = dark;
    if (dark) {
        t.background = Rgba(0x20, 0x20, 0x20);
        t.text = White(1.0f);
        t.textSecondary = White(0.786f);
        t.textDisabled = White(0.3628f);
        t.card = White(0.0512f);
        t.cardHover = White(0.0837f);
        t.cardStroke = Black(0.10f);
        t.control = White(0.0605f);
        t.controlHover = White(0.0837f);
        t.controlPressed = White(0.0326f);
        t.controlStroke = White(0.0698f);
        t.controlStrokeBottom = White(0.0930f);
        t.strongStroke = White(0.5442f);
        t.knobOff = White(0.786f);
        t.subtleHover = White(0.0419f);
        t.subtleSelected = White(0.0605f);
        t.accent = Rgba(0x60, 0xCD, 0xFF);  // default AccentLight2
        AccentPaletteEntry(1, t.accent);
        t.onAccent = Black(1.0f);
        t.errorBack = Rgba(0x44, 0x27, 0x26);
        t.errorIcon = Rgba(0xFF, 0x99, 0xA4);
        t.focus = White(1.0f);
    } else {
        t.background = Rgba(0xF3, 0xF3, 0xF3);
        t.text = Black(0.8956f);
        t.textSecondary = Black(0.6063f);
        t.textDisabled = Black(0.3614f);
        t.card = White(0.70f);
        t.cardHover = Rgba(0xF9, 0xF9, 0xF9, 0.50f);
        t.cardStroke = Black(0.0578f);
        t.control = White(0.70f);
        t.controlHover = Rgba(0xF9, 0xF9, 0xF9, 0.50f);
        t.controlPressed = Rgba(0xF9, 0xF9, 0xF9, 0.30f);
        t.controlStroke = Black(0.0578f);
        t.controlStrokeBottom = Black(0.1622f);
        t.strongStroke = Black(0.4458f);
        t.knobOff = Black(0.6063f);
        t.subtleHover = Black(0.0241f);
        t.subtleSelected = Black(0.0373f);
        t.accent = Rgba(0x00, 0x5F, 0xB8);  // default AccentDark1
        AccentPaletteEntry(4, t.accent);
        t.onAccent = White(1.0f);
        t.errorBack = Rgba(0xFD, 0xE7, 0xE9);
        t.errorIcon = Rgba(0xC4, 0x2B, 0x1C);
        t.focus = Black(0.8956f);
    }
    t.accentHover = t.accent;
    t.accentHover.a = 0.9f;
    return t;
}

/// \return \c true if Windows apps are set to dark (same source as DarkMode).
bool AppsDark() { return darkmode::IsDark(); }

/// \return \c true while high contrast is on; then the system colours rule.
bool HighContrast() {
    HIGHCONTRASTW hc{};
    hc.cbSize = sizeof(hc);
    return ::SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) &&
           (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

// ---------------------------------------------------------------------------
// The settings model
// ---------------------------------------------------------------------------

/// What a card holds on its right side.
enum class Kind {
    Header,  ///< Not a card: a group heading.
    Toggle,  ///< On/off switch.
    Action,  ///< A button that does something other than change a value.
    Choice,  ///< A drop-down button with a menu of values.
};

/// One value a \ref Kind::Choice offers.
struct Option {
    std::wstring label;    ///< Shown in the menu and on the button.
    std::wstring literal;  ///< Written to the file, as JSON text.
};

/// Actions of \ref Kind::Action cards.
enum class ActionId { None, OpenFile, OpenLog, OpenLogFolder, About, Backup, Compare, Calibrate, EditLines, Updates };

/// One card (or heading) of a page.
struct Item {
    Kind kind = Kind::Toggle;
    std::wstring title;
    std::wstring description;
    std::vector<std::wstring> path;  ///< Key path in the file.
    ActionId action = ActionId::None;
    std::wstring button;             ///< Caption of an Action button.

    std::vector<Option> options;     ///< Values of a Choice.
    bool color = false;              ///< A Choice of colours: swatch and "Custom colour".
    std::wstring suffix;             ///< Unit shown after a value that is not among the options.

    // Current state.
    bool on = false;                 ///< Toggle.
    std::wstring literal;            ///< Choice: the value in the file, as JSON text.

    // Layout of the last paint, in page coordinates (scrolling not applied).
    D2D1_RECT_F card{};
    D2D1_RECT_F control{};
};

/// A page of the navigation.
struct Page {
    std::wstring name;
    wchar_t glyph = 0;               ///< Segoe Fluent Icons / MDL2 Assets code point.
    std::vector<Item> items;
};

Item Header(const wchar_t* title) {
    Item i;
    i.kind = Kind::Header;
    i.title = title;
    return i;
}

Item Toggle(const wchar_t* title, const wchar_t* description,
            std::vector<std::wstring> path) {
    Item i;
    i.kind = Kind::Toggle;
    i.title = title;
    i.description = description;
    i.path = std::move(path);
    return i;
}

Item Action(const wchar_t* title, const wchar_t* description, ActionId action,
            const wchar_t* button) {
    Item i;
    i.kind = Kind::Action;
    i.title = title;
    i.description = description;
    i.action = action;
    i.button = button;
    return i;
}

Item Choice(const wchar_t* title, const wchar_t* description, std::vector<std::wstring> path,
            std::vector<Option> options, const wchar_t* suffix = L"") {
    Item i;
    i.kind = Kind::Choice;
    i.title = title;
    i.description = description;
    i.path = std::move(path);
    i.options = std::move(options);
    i.suffix = suffix;
    return i;
}

/// \return \p c as \c "#RRGGBB".
std::wstring HexColor(COLORREF c) {
    wchar_t text[8] = {};
    ::swprintf(text, ARRAYSIZE(text), L"#%02X%02X%02X", GetRValue(c), GetGValue(c), GetBValue(c));
    return text;
}

/// Reads a colour literal written by \ref HexColor; \c CLR_INVALID if it is none.
COLORREF ColorOf(const std::wstring& literal) {
    if (literal.size() != 9 || literal[0] != L'"' || literal[1] != L'#' || literal[8] != L'"') {
        return CLR_INVALID;
    }
    unsigned value = 0;
    for (size_t i = 2; i < 8; ++i) {
        const wchar_t c = literal[i];
        unsigned digit = 0;
        if (c >= L'0' && c <= L'9') digit = c - L'0';
        else if (c >= L'a' && c <= L'f') digit = c - L'a' + 10;
        else if (c >= L'A' && c <= L'F') digit = c - L'A' + 10;
        else return CLR_INVALID;
        value = value * 16 + digit;
    }
    return RGB((value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF);
}

/// A named colour of a colour menu.
struct NamedColor {
    const wchar_t* name;
    COLORREF color;
};

/// Colours for lines and text.
const std::vector<NamedColor>& LineColors() {
    static const std::vector<NamedColor> colors = {
        {L"Blue", RGB(0x1C, 0x6F, 0xE8)},   {L"Cyan", RGB(0x00, 0xB7, 0xEB)},
        {L"Green", RGB(0x10, 0x89, 0x3E)},  {L"Lime", RGB(0x9A, 0xE0, 0x00)},
        {L"Yellow", RGB(0xFF, 0xE6, 0x00)}, {L"Gold", RGB(0xFF, 0xB9, 0x00)},
        {L"Orange", RGB(0xF7, 0x63, 0x0C)}, {L"Red", RGB(0xE8, 0x11, 0x23)},
        {L"Magenta", RGB(0xE3, 0x00, 0x8C)}, {L"Purple", RGB(0x87, 0x64, 0xB8)},
        {L"Gray", RGB(0x70, 0x70, 0x70)},   {L"Black", RGB(0x00, 0x00, 0x00)},
        {L"White", RGB(0xFF, 0xFF, 0xFF)},
    };
    return colors;
}

/// Colours for the background of the value boxes.
const std::vector<NamedColor>& BackColors() {
    static const std::vector<NamedColor> colors = {
        {L"White", RGB(0xFF, 0xFF, 0xFF)},      {L"Light gray", RGB(0xF3, 0xF3, 0xF3)},
        {L"Gray", RGB(0x70, 0x70, 0x70)},       {L"Dark gray", RGB(0x20, 0x20, 0x20)},
        {L"Black", RGB(0x00, 0x00, 0x00)},
    };
    return colors;
}

/// The literal of "like the lines" for the text of the value boxes.
constexpr const wchar_t* kAutoLiteral = L"\"auto\"";

/**
 * \brief Paints a colour square for a menu item.
 * \param color The colour.
 * \param size  Edge length in pixels.
 * \return A 32 bpp bitmap with alpha that the caller deletes, or \c nullptr.
 */
HBITMAP MakeSwatch(COLORREF color, int size) {
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;  // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = ::CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap || !bits) return bitmap;

    // Opaque, so premultiplied and straight alpha are the same. A grey border
    // keeps white and black visible on either menu background.
    const DWORD fill = 0xFF000000u | (GetRValue(color) << 16) | (GetGValue(color) << 8) | GetBValue(color);
    const DWORD border = 0xFF808080u;
    auto* px = static_cast<DWORD*>(bits);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const bool edge = x == 0 || y == 0 || x == size - 1 || y == size - 1;
            px[y * size + x] = edge ? border : fill;
        }
    }
    return bitmap;
}

Item ColorChoice(const wchar_t* title, const wchar_t* description, std::vector<std::wstring> path,
                 const std::vector<NamedColor>& colors, bool likeLines = false) {
    std::vector<Option> options;
    if (likeLines) options.push_back({L"Like the lines", kAutoLiteral});
    for (const NamedColor& c : colors) options.push_back({c.name, json::Quote(HexColor(c.color))});
    Item i = Choice(title, description, std::move(path), std::move(options));
    i.color = true;
    return i;
}

Item OpacityChoice(std::vector<std::wstring> path) {
    std::vector<Option> options;
    for (const int p : {100, 90, 75, 60, 50, 40, 25}) {
        options.push_back({std::to_wstring(p) + L" %", std::to_wstring(p)});
    }
    return Choice(L"Opacity", L"Lower lets the desktop show through", std::move(path),
                  std::move(options), L" %");
}

/// Builds the pages.
std::vector<Page> BuildPages() {
    std::vector<Page> pages;

    {
        Page p{L"Guides", 0xECC6, {}};
        p.items.push_back(Header(L"While a window is moved or resized"));
        p.items.push_back(Toggle(L"Show crosshair",
                                 L"Distance to the edges of the screen, position and size",
                                 {L"showGuides"}));
        p.items.push_back(Toggle(L"Show edges",
                                 L"A line where edges meet the screen or other windows: dashed when close, solid when exact",
                                 {L"showAlignment"}));
        std::vector<Option> tolerance{{L"Exact only", L"0"}};
        for (const int px : {2, 4, 6, 8, 10, 12, 16, 20, 24}) {
            tolerance.push_back({std::to_wstring(px) + L" px", std::to_wstring(px)});
        }
        p.items.push_back(Choice(L"Alignment tolerance",
                                 L"How close an edge has to be to count as aligned and to snap",
                                 {L"edges", L"tolerance"}, std::move(tolerance), L" px"));
        p.items.push_back(Toggle(L"Edges across all monitors",
                                 L"Also align with windows on the other monitors; also in the tray menu",
                                 {L"edges", L"acrossMonitors"}));
        p.items.push_back(Action(L"Calibrate monitors",
                                 L"For monitors with different pixel density, or that stand higher or lower",
                                 ActionId::Calibrate, L"Calibrate"));
        p.items.push_back(Header(L"Guide lines"));
        p.items.push_back(Toggle(L"Show guide lines",
                                 L"Your own lines, drawn while a window is moved; windows align with them either way",
                                 {L"guideLines", L"show"}));
        p.items.push_back(Action(L"Edit guide lines",
                                 L"Place, move and remove them with the mouse, on every monitor; also in the tray menu",
                                 ActionId::EditLines, L"Edit"));
        p.items.push_back(Header(L"When it is released"));
        p.items.push_back(Toggle(L"Snap to close edges",
                                 L"Edges of the screen and of other windows; hold Ctrl to skip",
                                 {L"snap"}));
        pages.push_back(std::move(p));
    }
    {
        Page p{L"Appearance", 0xE790, {}};
        p.items.push_back(Header(L"Theme"));
        p.items.push_back(Choice(L"App theme", L"Settings window, tray menu and guides",
                                 {L"theme"},
                                 {{L"Use system setting", L"\"system\""},
                                  {L"Light", L"\"light\""},
                                  {L"Dark", L"\"dark\""}}));
        p.items.push_back(Header(L"Crosshair"));
        p.items.push_back(ColorChoice(L"Colour in the light theme", L"Lines and values",
                                      {L"crosshair", L"colorLight"}, LineColors()));
        p.items.push_back(ColorChoice(L"Colour in the dark theme", L"Lines and values",
                                      {L"crosshair", L"colorDark"}, LineColors()));
        p.items.push_back(OpacityChoice({L"crosshair", L"opacity"}));
        p.items.push_back(Choice(L"Line style", L"Distances to the edges of the screen",
                                 {L"crosshair", L"style"},
                                 {{L"Solid", L"\"solid\""},
                                  {L"Dashed", L"\"dashed\""},
                                  {L"Dotted", L"\"dotted\""}}));
        p.items.push_back(Choice(L"Units", L"Distances, position and size",
                                 {L"crosshair", L"units"},
                                 {{L"Pixels", L"\"px\""},
                                  {L"Percent of the screen", L"\"percent\""}}));
        p.items.push_back(Header(L"Value boxes"));
        p.items.push_back(ColorChoice(L"Background in the light theme", L"The boxes with the distances, position and size",
                                      {L"labels", L"backgroundLight"}, BackColors()));
        p.items.push_back(ColorChoice(L"Text in the light theme", L"Text and border",
                                      {L"labels", L"textLight"}, LineColors(), true));
        p.items.push_back(ColorChoice(L"Background in the dark theme", L"The boxes with the distances, position and size",
                                      {L"labels", L"backgroundDark"}, BackColors()));
        p.items.push_back(ColorChoice(L"Text in the dark theme", L"Text and border",
                                      {L"labels", L"textDark"}, LineColors(), true));
        p.items.push_back(Header(L"Edges"));
        p.items.push_back(ColorChoice(L"Colour in the light theme", L"Alignment lines",
                                      {L"edges", L"colorLight"}, LineColors()));
        p.items.push_back(ColorChoice(L"Colour in the dark theme", L"Alignment lines",
                                      {L"edges", L"colorDark"}, LineColors()));
        p.items.push_back(OpacityChoice({L"edges", L"opacity"}));
        p.items.push_back(Choice(L"Line style", L"Of the alignment lines",
                                 {L"edges", L"style"},
                                 {{L"Dashed when close, solid when exact", L"\"auto\""},
                                  {L"Solid", L"\"solid\""},
                                  {L"Dashed", L"\"dashed\""},
                                  {L"Dotted", L"\"dotted\""}}));
        p.items.push_back(Header(L"Guide lines"));
        p.items.push_back(ColorChoice(L"Colour in the light theme", L"Your own guide lines",
                                      {L"guideLines", L"colorLight"}, LineColors()));
        p.items.push_back(ColorChoice(L"Colour in the dark theme", L"Your own guide lines",
                                      {L"guideLines", L"colorDark"}, LineColors()));
        p.items.push_back(Choice(L"Line style", L"Their opacity is that of the edges",
                                 {L"guideLines", L"style"},
                                 {{L"Solid", L"\"solid\""},
                                  {L"Dashed", L"\"dashed\""},
                                  {L"Dotted", L"\"dotted\""}}));
        pages.push_back(std::move(p));
    }
    {
        Page p{L"General", 0xE713, {}};
        p.items.push_back(Header(L"Configuration file"));
        p.items.push_back(Toggle(L"Reload when the file is saved",
                                 L"Turn off if the file lives on a share that reports no changes",
                                 {L"watchConfig"}));
        p.items.push_back(Action(L"Open the configuration file",
                                 L"Everything on these pages lives there, with comments on every setting",
                                 ActionId::OpenFile, L"Open file"));
        // The same two entries as in the tray menu. The descriptions are
        // filled in by LoadBackupState, they depend on what the probe found.
        p.items.push_back(Header(L"Backup"));
        p.items.push_back(Action(L"Back up the configuration", L"", ActionId::Backup, L"Back up"));
        p.items.push_back(Action(L"Compare with the backup", L"", ActionId::Compare, L"Compare"));
        p.items.push_back(Header(L"Updates"));
        p.items.push_back(Toggle(L"Check for updates",
                                 L"Asks GitHub for a newer release a minute after the start and every six hours",
                                 {L"checkForUpdates"}));
        p.items.push_back(Action(L"Look for a newer release", L"Installs it on request and restarts WinAlign",
                                 ActionId::Updates, L"Check now"));
        pages.push_back(std::move(p));
    }
    {
        Page p{L"Troubleshooting", 0xE90F, {}};
        p.items.push_back(Header(L"Log"));
        p.items.push_back(Toggle(L"Write the log to a file",
                                 L"WinAlign.exe-Debug.log next to the configuration file",
                                 {L"logToFile"}));
        p.items.push_back(Action(L"Open the log", L"In LogViewer, where it is installed",
                                 ActionId::OpenLog, L"Open log"));
        p.items.push_back(Action(L"Show the log in Explorer", L"The folder also holds the previous log",
                                 ActionId::OpenLogFolder, L"Open folder"));
        pages.push_back(std::move(p));
    }
    {
        Page p{L"About", 0xE946, {}};
        Item about = Action(L"WinAlign", L"", ActionId::About, L"Details");
        about.description = std::wstring(L"Version ") + VersionString() + L"  -  " + CommitDescription();
        p.items.push_back(std::move(about));
        p.items.push_back(Action(L"Updates", L"Looks for a newer release on GitHub, installs it on request",
                                 ActionId::Updates, L"Check now"));
        pages.push_back(std::move(p));
    }
    return pages;
}

/// \return The switch behind \p path in \p c.
bool CurrentValue(const Config& c, const std::vector<std::wstring>& path) {
    const std::wstring& key = path.back();
    if (key == L"showGuides") return c.showGuides;
    if (key == L"showAlignment") return c.showAlignment;
    if (key == L"snap") return c.snap;
    if (key == L"acrossMonitors") return c.acrossMonitors;
    if (key == L"show" && path.front() == L"guideLines") return c.showLines;
    if (key == L"watchConfig") return c.watchConfig;
    if (key == L"logToFile") return c.logToFile;
    if (key == L"checkForUpdates") return c.checkForUpdates;
    return false;
}

/// \return The JSON text of a style.
std::wstring StyleLiteral(LineStyle style) {
    switch (style) {
    case LineStyle::Auto:   return L"\"auto\"";
    case LineStyle::Dashed: return L"\"dashed\"";
    case LineStyle::Dotted: return L"\"dotted\"";
    default:                return L"\"solid\"";
    }
}

/// \return The value behind \p path in \p c as JSON text, for a Choice.
std::wstring CurrentLiteral(const Config& c, const std::vector<std::wstring>& path) {
    if (path.size() == 1 && path[0] == L"theme") {
        return c.theme == ThemeMode::Light ? L"\"light\""
               : c.theme == ThemeMode::Dark ? L"\"dark\""
                                            : L"\"system\"";
    }
    if (path.size() != 2) return std::wstring();
    const std::wstring& key = path[1];
    if (path[0] == L"labels") {
        auto literal = [](COLORREF color) {
            return color == CLR_INVALID ? std::wstring(kAutoLiteral) : json::Quote(HexColor(color));
        };
        if (key == L"backgroundLight") return literal(c.labels.backLight);
        if (key == L"backgroundDark") return literal(c.labels.backDark);
        if (key == L"textLight") return literal(c.labels.textLight);
        if (key == L"textDark") return literal(c.labels.textDark);
        return std::wstring();
    }
    const bool cross = path[0] == L"crosshair";
    const LineLook& look = cross ? c.crosshair : path[0] == L"guideLines" ? c.lineLook : c.edges;
    if (key == L"colorLight") return json::Quote(HexColor(look.light));
    if (key == L"colorDark") return json::Quote(HexColor(look.dark));
    if (key == L"opacity") return std::to_wstring(look.opacity);
    if (key == L"style") return StyleLiteral(look.style);
    if (key == L"units") return c.percent ? L"\"percent\"" : L"\"px\"";
    if (key == L"tolerance") return std::to_wstring(c.toleranceDip);
    return std::wstring();
}

/// \return What the button of a Choice shows.
std::wstring ChoiceText(const Item& item) {
    for (const Option& o : item.options) {
        if (o.literal == item.literal) return o.label;
    }
    // A value typed into the file that the menu does not offer.
    std::wstring text = item.literal;
    if (text.size() >= 2 && text.front() == L'"' && text.back() == L'"') {
        text = text.substr(1, text.size() - 2);
    }
    return text + item.suffix;
}

// ---------------------------------------------------------------------------
// The window
// ---------------------------------------------------------------------------

/// What the pointer or the keyboard focus is on.
struct Target {
    enum Type {
        None, Nav, Control, InfoButton,
        Exit,  ///< The Exit item at the foot of the navigation pane.
    } type = None;
    int index = -1;

    bool operator==(const Target& o) const { return type == o.type && index == o.index; }
    bool operator!=(const Target& o) const { return !(*this == o); }
};

class SettingsWindow {
public:
    static SettingsWindow& Instance() {
        static SettingsWindow window;
        return window;
    }

    void Show(HINSTANCE instance, HWND controller);
    void ConfigReloaded();

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    bool CreateDeviceIndependent();
    bool CreateTarget();
    void DiscardTarget();
    IDWriteTextFormat* MakeFormat(const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight,
                                  bool trim);
    std::wstring PickFamily(std::initializer_list<const wchar_t*> candidates) const;

    void ApplyTheme();
    void ApplyBackdrop();
    void LoadValues();
    bool LoadBackupState();

    void Layout();
    void Paint();
    void PaintNav();
    void PaintNavItem(const D2D1_RECT_F& r, wchar_t glyph, const std::wstring& name,
                      const Target& self, bool selected);
    D2D1_RECT_F ExitRect() const;
    void PaintPage();
    void PaintCard(Item& item, bool enabled, const Target& self);
    void PaintToggle(const Item& item, bool enabled, bool hover, bool pressed);
    void PaintButton(const D2D1_RECT_F& r, const std::wstring& text, bool enabled, bool hover,
                     bool pressed);
    void PaintChoice(const Item& item, const D2D1_RECT_F& r, bool enabled, bool hover,
                     bool pressed);
    void PaintFocus(const D2D1_RECT_F& r, float radius);

    void FillRound(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& c);
    void StrokeRound(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& c, float width = 1.0f);
    void Text(const std::wstring& s, IDWriteTextFormat* format, const D2D1_RECT_F& r,
              const D2D1_COLOR_F& c);
    float TextWidth(const std::wstring& s, IDWriteTextFormat* format);

    D2D1_POINT_2F ToDip(LPARAM lParam) const;
    Target HitTest(D2D1_POINT_2F pt) const;
    bool IsEnabled(const Item& item) const;
    void SetHover(const Target& t);
    void Activate(const Target& t);
    void SelectPage(int page);
    void ScrollBy(float dy);
    void ScrollIntoView(const Item& item);
    std::vector<Target> FocusOrder() const;
    void MoveFocus(bool forward);
    bool OnKey(WPARAM vk, bool system);

    void SetToggle(int index, bool on);
    void OpenChoice(int index);
    bool PickColor(COLORREF& color);
    bool WriteValue(const Item& item, const std::wstring& literal);
    void RunAction(ActionId action);

    void Invalidate() const {
        if (hwnd_) ::InvalidateRect(hwnd_, nullptr, FALSE);
    }

    HINSTANCE instance_ = nullptr;
    HWND controller_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    bool mica_ = false;
    Theme theme_;

    Com<ID2D1Factory> d2d_;
    Com<IDWriteFactory> dwrite_;
    Com<ID2D1HwndRenderTarget> target_;
    Com<ID2D1SolidColorBrush> brush_;
    Com<IDWriteTextFormat> fmtTitle_;
    Com<IDWriteTextFormat> fmtBody_;
    Com<IDWriteTextFormat> fmtBodyStrong_;
    Com<IDWriteTextFormat> fmtCaption_;
    Com<IDWriteTextFormat> fmtIcon_;
    Com<IDWriteTextFormat> fmtGlyph_;     ///< Small icons, such as the drop-down chevron.
    Com<IDWriteTextFormat> fmtAppName_;

    std::vector<Page> pages_;
    int page_ = 0;
    float scroll_ = 0.0f;
    float contentHeight_ = 0.0f;
    D2D1_SIZE_F size_{};

    Target hover_;
    Target pressed_;
    Target focus_;
    bool focusVisible_ = false;
    bool trackingLeave_ = false;
    bool panning_ = false;        ///< A touch pan is scrolling the page.
    LONG panLastY_ = 0;           ///< Last pan position, screen pixels.

    std::wstring fileError_;       ///< The file does not parse; nothing can be written.
    std::wstring writeError_;      ///< The last write failed.
    D2D1_RECT_F infoButton_{};     ///< "Open file" of the InfoBar, page coordinates.
    BackupAvailability backup_{};  ///< What the backup items were last set up for.
};

void SettingsWindow::Show(HINSTANCE instance, HWND controller) {
    if (hwnd_) {
        if (::IsIconic(hwnd_)) ::ShowWindow(hwnd_, SW_RESTORE);
        ::SetForegroundWindow(hwnd_);
        return;
    }
    instance_ = instance;
    controller_ = controller;

    if (!CreateDeviceIndependent()) return;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &SettingsWindow::WndProc;
        wc.hInstance = instance;
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        wc.hIcon = static_cast<HICON>(::LoadImageW(instance, MAKEINTRESOURCEW(IDI_APPICON),
                                                   IMAGE_ICON, 0, 0, LR_DEFAULTSIZE));
        wc.hIconSm = static_cast<HICON>(::LoadImageW(
            instance, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
            ::GetSystemMetrics(SM_CXSMICON), ::GetSystemMetrics(SM_CYSMICON), 0));
        if (!::RegisterClassExW(&wc)) {
            WRITE_ERROR_LOG(L"Settings window class could not be registered",
                            log::dformat(L"error {}", ::GetLastError()));
            return;
        }
        registered = true;
    }

    pages_ = BuildPages();
    page_ = 0;
    scroll_ = 0.0f;
    hover_ = pressed_ = focus_ = Target{};
    focusVisible_ = false;
    LoadValues();

    // Size for the screen the pointer is on, centred there - the tray icon
    // was just clicked, so that is where the user is looking.
    POINT pt{};
    ::GetCursorPos(&pt);
    const UINT dpi = DpiForPoint(pt);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    ::GetMonitorInfoW(::MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi);
    const RECT& work = mi.rcWork;

    RECT frame{0, 0, MulDiv(static_cast<int>(kInitialWidth), dpi, 96),
               MulDiv(static_cast<int>(kInitialHeight), dpi, 96)};
    ::AdjustWindowRectEx(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0);
    const int w = std::min<int>(frame.right - frame.left, work.right - work.left);
    const int h = std::min<int>(frame.bottom - frame.top, work.bottom - work.top);

    hwnd_ = ::CreateWindowExW(WS_EX_APPWINDOW, kClassName, L"WinAlign Settings",
                              WS_OVERLAPPEDWINDOW,
                              work.left + std::max(0L, ((work.right - work.left) - w) / 2),
                              work.top + std::max(0L, ((work.bottom - work.top) - h) / 2), w, h,
                              nullptr, nullptr, instance, this);
    if (!hwnd_) {
        WRITE_ERROR_LOG(L"Settings window could not be created",
                        log::dformat(L"error {}", ::GetLastError()));
        return;
    }

    dpi_ = WindowDpi(hwnd_);

    // A finger dragging up or down scrolls the page. Without this Windows
    // only pans with a finger when the pan starts sideways first, and a
    // custom-painted window without scroll bars gets no legacy scrolling.
    GESTURECONFIG pan{GID_PAN,
                      GC_PAN | GC_PAN_WITH_SINGLE_FINGER_VERTICALLY | GC_PAN_WITH_INERTIA,
                      GC_PAN_WITH_SINGLE_FINGER_HORIZONTALLY | GC_PAN_WITH_GUTTER};
    ::SetGestureConfig(hwnd_, 0, 1, &pan, sizeof(GESTURECONFIG));
    ApplyBackdrop();
    ApplyTheme();
    darkmode::AllowForWindow(hwnd_);  // the menus of the drop-downs

    // Ask once more whether the share is there; the timer picks the answer up
    // when the worker has it, so opening the window never waits for the drive.
    RefreshBackupStatus();
    ::SetTimer(hwnd_, kTimerBackup, kBackupPollMs, nullptr);

    ::ShowWindow(hwnd_, SW_SHOWNORMAL);
    ::SetForegroundWindow(hwnd_);
    WRITE_INFO_LOG(L"Settings window opened",
                   log::dformat(L"{}, {}", mica_ ? L"Mica" : L"solid background",
                                theme_.dark ? L"dark" : L"light"));
}

void SettingsWindow::ConfigReloaded() {
    if (!hwnd_) return;
    LoadValues();
    ApplyTheme();  // the theme may have been switched
    Invalidate();
}

// --- Resources -------------------------------------------------------------

bool SettingsWindow::CreateDeviceIndependent() {
    if (d2d_ && dwrite_) return true;

    HRESULT hr = ::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory),
                                     nullptr, reinterpret_cast<void**>(d2d_.put()));
    if (SUCCEEDED(hr)) {
        hr = ::DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.put()));
    }
    if (FAILED(hr)) {
        WRITE_ERROR_LOG(L"Direct2D / DirectWrite not available, no settings window",
                        log::dformat(L"hr 0x{:08X}", static_cast<unsigned>(hr)));
        d2d_.Reset();
        dwrite_.Reset();
        return false;
    }

    // Windows 11 draws its UI in Segoe UI Variable and its icons from Segoe
    // Fluent Icons; Windows 10 has Segoe UI and Segoe MDL2 Assets, with the
    // same code points for the icons used here.
    const std::wstring text = PickFamily({L"Segoe UI Variable Text", L"Segoe UI"});
    const std::wstring display = PickFamily({L"Segoe UI Variable Display", L"Segoe UI"});
    const std::wstring icons = PickFamily({L"Segoe Fluent Icons", L"Segoe MDL2 Assets"});

    *fmtTitle_.put() = MakeFormat(display.c_str(), 28.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, true);
    *fmtBody_.put() = MakeFormat(text.c_str(), 14.0f, DWRITE_FONT_WEIGHT_NORMAL, true);
    *fmtBodyStrong_.put() = MakeFormat(text.c_str(), 14.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, true);
    *fmtCaption_.put() = MakeFormat(text.c_str(), 12.0f, DWRITE_FONT_WEIGHT_NORMAL, true);
    *fmtIcon_.put() = MakeFormat(icons.c_str(), 16.0f, DWRITE_FONT_WEIGHT_NORMAL, false);
    *fmtGlyph_.put() = MakeFormat(icons.c_str(), 12.0f, DWRITE_FONT_WEIGHT_NORMAL, false);
    *fmtAppName_.put() = MakeFormat(text.c_str(), 12.0f, DWRITE_FONT_WEIGHT_NORMAL, true);

    if (!fmtTitle_ || !fmtBody_ || !fmtBodyStrong_ || !fmtCaption_ || !fmtIcon_ || !fmtGlyph_ ||
        !fmtAppName_) {
        WRITE_ERROR_LOG(L"Text formats for the settings window could not be created");
        dwrite_.Reset();
        return false;
    }
    return true;
}

std::wstring SettingsWindow::PickFamily(std::initializer_list<const wchar_t*> candidates) const {
    Com<IDWriteFontCollection> fonts;
    if (SUCCEEDED(dwrite_->GetSystemFontCollection(fonts.put(), FALSE))) {
        for (const wchar_t* name : candidates) {
            UINT32 index = 0;
            BOOL exists = FALSE;
            if (SUCCEEDED(fonts->FindFamilyName(name, &index, &exists)) && exists) return name;
        }
    }
    return *(candidates.end() - 1);
}

IDWriteTextFormat* SettingsWindow::MakeFormat(const wchar_t* family, float size,
                                              DWRITE_FONT_WEIGHT weight, bool trim) {
    IDWriteTextFormat* format = nullptr;
    if (FAILED(dwrite_->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                         DWRITE_FONT_STRETCH_NORMAL, size, L"en-us",
                                         &format))) {
        return nullptr;
    }
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (trim) {
        // Long descriptions end in an ellipsis instead of running under the control.
        IDWriteInlineObject* ellipsis = nullptr;
        if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(format, &ellipsis))) {
            DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            format->SetTrimming(&trimming, ellipsis);
            ellipsis->Release();
        }
    }
    return format;
}

bool SettingsWindow::CreateTarget() {
    if (target_) return true;

    RECT rc{};
    ::GetClientRect(hwnd_, &rc);
    const D2D1_SIZE_U pixels = D2D1::SizeU(static_cast<UINT32>(rc.right - rc.left),
                                           static_cast<UINT32>(rc.bottom - rc.top));

    // Premultiplied alpha: whatever stays transparent shows the Mica backdrop.
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        static_cast<float>(dpi_), static_cast<float>(dpi_));
    const HRESULT hr = d2d_->CreateHwndRenderTarget(
        props, D2D1::HwndRenderTargetProperties(hwnd_, pixels), target_.put());
    if (FAILED(hr)) {
        WRITE_ERROR_LOG(L"Render target for the settings window failed",
                        log::dformat(L"hr 0x{:08X}", static_cast<unsigned>(hr)));
        return false;
    }
    // ClearType needs an opaque background to blend against; Mica is not one.
    target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    target_->CreateSolidColorBrush(theme_.text, brush_.put());
    return static_cast<bool>(brush_);
}

void SettingsWindow::DiscardTarget() {
    brush_.Reset();
    target_.Reset();
}

// --- Theme -----------------------------------------------------------------

void SettingsWindow::ApplyBackdrop() {
    mica_ = SetBackdrop(hwnd_);
}

void SettingsWindow::ApplyTheme() {
    theme_ = MakeTheme(AppsDark() && !HighContrast());
    SetDarkTitle(hwnd_, theme_.dark);
    Invalidate();
}

// --- Values ----------------------------------------------------------------

void SettingsWindow::LoadValues() {
    const Config& config = ConfigStore::Instance().current();
    fileError_ = config.error;

    for (Page& page : pages_) {
        for (Item& item : page.items) {
            if (item.kind == Kind::Toggle) item.on = CurrentValue(config, item.path);
            if (item.kind == Kind::Choice) item.literal = CurrentLiteral(config, item.path);
        }
    }
    backup_ = BackupStatus();
    LoadBackupState();
}

bool SettingsWindow::LoadBackupState() {
    const BackupAvailability now = BackupStatus();
    const bool changed = now.folder != backup_.folder || now.comparer != backup_.comparer;
    backup_ = now;

    const std::wstring file = BackupFileName();
    for (Page& page : pages_) {
        for (Item& item : page.items) {
            if (item.action == ActionId::Backup) {
                item.description = backup_.folder
                    ? L"As " + (file.empty() ? std::wstring(L"<computer>.config.jsonc") : file) +
                          L" in " + BackupFolder()
                    : std::wstring(kSettingsRoot) + L" is not reachable";
            } else if (item.action == ActionId::Compare) {
                item.description = !backup_.folder ? std::wstring(kSettingsRoot) + L" is not reachable"
                                   : backup_.comparer
                                       ? L"Opens " + BackupFolder() + L" against this computer in Beyond Compare"
                                       : std::wstring(L"Beyond Compare 5 is not installed");
            }
        }
    }
    return changed;
}

bool SettingsWindow::WriteValue(const Item& item, const std::wstring& literal) {
    std::wstring error;
    if (!ConfigStore::Instance().Write({ConfigEdit{item.path, literal}}, &error)) {
        writeError_ = error;
        WRITE_WARNING_LOG(L"Setting could not be written", error);
        Invalidate();
        return false;
    }
    writeError_.clear();
    WRITE_INFO_LOG(L"Setting written", item.title + L" = " + literal);
    if (controller_) ::PostMessageW(controller_, WM_WALIGN_SETTINGS, 0, 0);
    return true;
}

void SettingsWindow::SetToggle(int index, bool on) {
    Item& item = pages_[page_].items[static_cast<size_t>(index)];
    if (item.on == on) return;
    if (WriteValue(item, on ? L"true" : L"false")) item.on = on;
    Invalidate();
}

void SettingsWindow::OpenChoice(int index) {
    Item& item = pages_[page_].items[static_cast<size_t>(index)];
    constexpr UINT kCustom = 1000;

    HMENU menu = ::CreatePopupMenu();
    if (!menu) return;
    std::vector<HBITMAP> swatches;
    const int swatchPx = ::MulDiv(16, static_cast<int>(dpi_), 96);
    for (size_t i = 0; i < item.options.size(); ++i) {
        const bool selected = item.options[i].literal == item.literal;
        const UINT id = static_cast<UINT>(i + 1);
        ::AppendMenuW(menu, MF_STRING | (selected ? MF_CHECKED : 0), id,
                      item.options[i].label.c_str());
        const COLORREF c = item.color ? ColorOf(item.options[i].literal) : CLR_INVALID;
        if (c == CLR_INVALID) continue;
        if (HBITMAP swatch = MakeSwatch(c, swatchPx)) {
            MENUITEMINFOW mii{};
            mii.cbSize = sizeof(mii);
            mii.fMask = MIIM_BITMAP;
            mii.hbmpItem = swatch;
            ::SetMenuItemInfoW(menu, id, FALSE, &mii);
            swatches.push_back(swatch);
        }
    }
    if (item.color) {
        ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        ::AppendMenuW(menu, MF_STRING, kCustom, L"Custom colour...");
    }

    // Right under the button, as a ComboBox opens.
    const float scale = static_cast<float>(dpi_) / 96.0f;
    POINT pt{static_cast<LONG>(std::lround(item.control.left * scale)),
             static_cast<LONG>(std::lround((item.control.bottom - scroll_) * scale))};
    ::ClientToScreen(hwnd_, &pt);
    const UINT picked = static_cast<UINT>(::TrackPopupMenuEx(
        menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_LEFTBUTTON, pt.x,
        pt.y, hwnd_, nullptr));
    ::DestroyMenu(menu);
    for (HBITMAP swatch : swatches) ::DeleteObject(swatch);

    std::wstring literal;
    if (picked == kCustom) {
        COLORREF color = ColorOf(item.literal);
        if (!PickColor(color)) return;
        literal = json::Quote(HexColor(color));
    } else if (picked >= 1 && picked <= item.options.size()) {
        literal = item.options[picked - 1].literal;
    } else {
        return;  // cancelled
    }
    if (literal != item.literal && WriteValue(item, literal)) item.literal = literal;
    Invalidate();
}

bool SettingsWindow::PickColor(COLORREF& color) {
    static COLORREF custom[16] = {};  // the dialog's own row of custom colours, for this run
    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = hwnd_;
    cc.rgbResult = color == CLR_INVALID ? RGB(0x1C, 0x6F, 0xE8) : color;
    cc.lpCustColors = custom;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (!::ChooseColorW(&cc)) return false;
    color = cc.rgbResult;
    return true;
}

void SettingsWindow::RunAction(ActionId action) {
    switch (action) {
    case ActionId::OpenFile:
        ConfigStore::Instance().OpenInEditor();
        break;
    // The controller has the tray balloon for "no log file yet" and the like.
    case ActionId::OpenLog:
        ::PostMessageW(controller_, WM_COMMAND, kCmdOpenLog, 0);
        break;
    case ActionId::OpenLogFolder:
        ::PostMessageW(controller_, WM_COMMAND, kCmdOpenLogFolder, 0);
        break;
    case ActionId::About:
        ::PostMessageW(controller_, WM_COMMAND, kCmdAbout, 0);
        break;
    // The same as in the tray menu; the controller reports in a balloon.
    case ActionId::Backup:
        ::PostMessageW(controller_, WM_COMMAND, kCmdBackupConfig, 0);
        break;
    case ActionId::Compare:
        ::PostMessageW(controller_, WM_COMMAND, kCmdCompareConfig, 0);
        break;
    case ActionId::Calibrate:
        ::PostMessageW(controller_, WM_COMMAND, kCmdCalibrate, 0);
        break;
    case ActionId::EditLines:
        ::PostMessageW(controller_, WM_COMMAND, kCmdEditLines, 0);
        break;
    case ActionId::Updates:
        ::PostMessageW(controller_, WM_COMMAND, kCmdUpdates, 0);
        break;
    default:
        break;
    }
}

// --- Layout ----------------------------------------------------------------

bool SettingsWindow::IsEnabled(const Item& item) const {
    // Backup and comparison only where they can work, as in the tray menu.
    if (item.action == ActionId::Backup) return backup_.folder;
    if (item.action == ActionId::Compare) return backup_.folder && backup_.comparer;
    // A file that does not parse cannot be written either.
    return fileError_.empty() || item.kind == Kind::Action;
}

void SettingsWindow::Layout() {
    Page& page = pages_[page_];
    const float left = kNavWidth + kContentPad - 16.0f;
    const float right = std::min(size_.width - kContentPad, left + kContentMaxWidth);
    float y = kCardsTop;

    // The InfoBar, when there is something to report.
    if (!fileError_.empty() || !writeError_.empty()) {
        infoButton_ = D2D1::RectF(right - 16.0f - 96.0f, y + 14.0f, right - 16.0f, y + 14.0f + kControlHeight);
        y += 60.0f + 12.0f;
    } else {
        infoButton_ = D2D1::RectF();
    }

    bool first = true;
    for (Item& item : page.items) {
        if (item.kind == Kind::Header) {
            if (!first) y += kHeaderGap - kCardGap;
            item.card = D2D1::RectF(left, y, right, y + kHeaderHeight);
            y += kHeaderHeight;
            first = false;
            continue;
        }
        first = false;

        const float h = item.description.empty() ? kCardHeightShort : kCardHeight;
        item.card = D2D1::RectF(left, y, right, y + h);
        const float cy = y + h / 2.0f;
        const float cr = right - kCardPad;

        switch (item.kind) {
        case Kind::Toggle: {
            // "On" / "Off" sits left of the switch, as in Windows Settings.
            const float label = std::max(TextWidth(L"On", fmtBody_.get()),
                                         TextWidth(L"Off", fmtBody_.get()));
            item.control = D2D1::RectF(cr - kToggleWidth - 12.0f - label, cy - kControlHeight / 2,
                                       cr, cy + kControlHeight / 2);
            break;
        }
        case Kind::Action: {
            const float w = std::max(96.0f, TextWidth(item.button, fmtBody_.get()) + 24.0f);
            item.control = D2D1::RectF(cr - w, cy - kControlHeight / 2, cr, cy + kControlHeight / 2);
            break;
        }
        case Kind::Choice: {
            const float w = std::max(kChoiceWidth, TextWidth(ChoiceText(item), fmtBody_.get()) + 64.0f);
            item.control = D2D1::RectF(cr - w, cy - kControlHeight / 2, cr, cy + kControlHeight / 2);
            break;
        }
        default:
            break;
        }
        y += h + kCardGap;
    }
    contentHeight_ = y + 32.0f;
    const float maxScroll = std::max(0.0f, contentHeight_ - size_.height);
    scroll_ = std::clamp(scroll_, 0.0f, maxScroll);
}

// --- Painting --------------------------------------------------------------

void SettingsWindow::FillRound(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& c) {
    brush_->SetColor(c);
    target_->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush_.get());
}

void SettingsWindow::StrokeRound(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& c,
                                 float width) {
    brush_->SetColor(c);
    // Half a pixel inwards, so a 1 DIP line stays inside the shape.
    target_->DrawRoundedRectangle(D2D1::RoundedRect(Inset(r, width / 2.0f), radius, radius),
                                  brush_.get(), width);
}

void SettingsWindow::Text(const std::wstring& s, IDWriteTextFormat* format,
                          const D2D1_RECT_F& r, const D2D1_COLOR_F& c) {
    brush_->SetColor(c);
    target_->DrawText(s.c_str(), static_cast<UINT32>(s.size()), format, r, brush_.get(),
                      D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

float SettingsWindow::TextWidth(const std::wstring& s, IDWriteTextFormat* format) {
    Com<IDWriteTextLayout> layout;
    if (FAILED(dwrite_->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), format,
                                         10000.0f, 100.0f, layout.put()))) {
        return 0.0f;
    }
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    return std::ceil(m.widthIncludingTrailingWhitespace);
}

void SettingsWindow::PaintFocus(const D2D1_RECT_F& r, float radius) {
    // The WinUI focus visual: a 2 DIP ring just outside the control.
    StrokeRound(Inset(r, -3.0f), radius + 3.0f, theme_.focus, 2.0f);
}

void SettingsWindow::Paint() {
    if (!CreateTarget()) return;

    target_->BeginDraw();
    target_->SetTransform(D2D1::Matrix3x2F::Identity());
    target_->Clear(mica_ ? D2D1::ColorF(0, 0, 0, 0) : theme_.background);

    size_ = target_->GetSize();
    Layout();
    PaintPage();
    PaintNav();

    const HRESULT hr = target_->EndDraw();
    if (hr == static_cast<HRESULT>(D2DERR_RECREATE_TARGET)) {
        DiscardTarget();
        Invalidate();
    }
}

void SettingsWindow::PaintNav() {
    // App name in the corner, where Windows Settings shows the account.
    Text(L"WinAlign", fmtBodyStrong_.get(),
         D2D1::RectF(kNavMargin + 16.0f, 14.0f, kNavWidth, 34.0f), theme_.text);
    Text(L"Settings", fmtAppName_.get(), D2D1::RectF(kNavMargin + 16.0f, 32.0f, kNavWidth, 50.0f),
         theme_.textSecondary);

    for (size_t i = 0; i < pages_.size(); ++i) {
        const float y = kNavTop + static_cast<float>(i) * (kNavItemHeight + kNavItemGap);
        const D2D1_RECT_F r = D2D1::RectF(kNavMargin, y, kNavWidth - kNavMargin, y + kNavItemHeight);
        PaintNavItem(r, pages_[i].glyph, pages_[i].name, Target{Target::Nav, static_cast<int>(i)},
                     static_cast<int>(i) == page_);
    }

    // Exit sits apart at the foot of the pane, below a divider, where it
    // cannot be mistaken for a page.
    const D2D1_RECT_F exit = ExitRect();
    brush_->SetColor(theme_.cardStroke);
    target_->DrawLine(D2D1::Point2F(kNavMargin, exit.top - 8.0f),
                      D2D1::Point2F(kNavWidth - kNavMargin, exit.top - 8.0f), brush_.get(), 1.0f);
    PaintNavItem(exit, 0xE7E8 /* PowerButton */, L"Exit", Target{Target::Exit, 0}, false);
}

D2D1_RECT_F SettingsWindow::ExitRect() const {
    // Never above the last page item, however small the window gets.
    const float lastPage = kNavTop + static_cast<float>(pages_.size()) * (kNavItemHeight + kNavItemGap);
    const float top = std::max(size_.height - kNavBottom - kNavItemHeight, lastPage + 16.0f);
    return D2D1::RectF(kNavMargin, top, kNavWidth - kNavMargin, top + kNavItemHeight);
}

void SettingsWindow::PaintNavItem(const D2D1_RECT_F& r, wchar_t glyph, const std::wstring& name,
                                  const Target& self, bool selected) {
    if (selected) {
        FillRound(r, kRadius, hover_ == self ? theme_.subtleHover : theme_.subtleSelected);
        // The accent pill on the left edge of the selected item.
        FillRound(D2D1::RectF(r.left, r.top + 10.0f, r.left + 3.0f, r.bottom - 10.0f),
                  1.5f, theme_.accent);
    } else if (pressed_ == self) {
        FillRound(r, kRadius, theme_.subtleSelected);
    } else if (hover_ == self) {
        FillRound(r, kRadius, theme_.subtleHover);
    }

    const wchar_t text[2] = {glyph, 0};
    Text(text, fmtIcon_.get(), D2D1::RectF(r.left + 16.0f, r.top, r.left + 36.0f, r.bottom),
         theme_.text);
    Text(name, fmtBody_.get(), D2D1::RectF(r.left + 48.0f, r.top, r.right - 8.0f, r.bottom),
         theme_.text);

    if (focusVisible_ && focus_ == self) PaintFocus(r, kRadius);
}

void SettingsWindow::PaintToggle(const Item& item, bool enabled, bool hover, bool pressed) {
    const D2D1_RECT_F& c = item.control;
    const bool on = item.on;
    const float top = (c.top + c.bottom) / 2.0f - kToggleHeight / 2.0f - scroll_;
    const D2D1_RECT_F track = D2D1::RectF(c.right - kToggleWidth, top, c.right, top + kToggleHeight);
    const float r = kToggleHeight / 2.0f;

    // "On" / "Off" right next to the switch, as in Windows Settings.
    const std::wstring label = on ? L"On" : L"Off";
    const float labelW = TextWidth(label, fmtBody_.get());
    Text(label, fmtBody_.get(),
         D2D1::RectF(track.left - 12.0f - labelW, c.top - scroll_, track.left - 12.0f + 1.0f,
                     c.bottom - scroll_),
         enabled ? theme_.text : theme_.textDisabled);

    // The knob grows a little under the pointer and stretches towards the
    // middle while pressed.
    const bool live = enabled && (hover || pressed);
    const float knobH = live ? 14.0f : 12.0f;
    const float knobW = enabled && pressed ? 17.0f : knobH;
    const float cy = top + r;

    if (on) {
        FillRound(track, r, enabled ? (hover ? theme_.accentHover : theme_.accent) : theme_.textDisabled);
        const float right = track.right - r + knobH / 2.0f;
        FillRound(D2D1::RectF(right - knobW, cy - knobH / 2.0f, right, cy + knobH / 2.0f),
                  knobH / 2.0f, theme_.onAccent);
    } else {
        if (hover && enabled) FillRound(track, r, theme_.controlHover);
        StrokeRound(track, r, enabled ? theme_.strongStroke : theme_.textDisabled);
        const float left = track.left + r - knobH / 2.0f;
        FillRound(D2D1::RectF(left, cy - knobH / 2.0f, left + knobW, cy + knobH / 2.0f),
                  knobH / 2.0f, enabled ? theme_.knobOff : theme_.textDisabled);
    }
}

void SettingsWindow::PaintButton(const D2D1_RECT_F& r, const std::wstring& text, bool enabled,
                                 bool hover, bool pressed) {
    const D2D1_COLOR_F fill = !enabled ? theme_.controlPressed
                              : pressed ? theme_.controlPressed
                              : hover   ? theme_.controlHover
                                        : theme_.control;
    FillRound(r, kRadius, fill);
    StrokeRound(r, kRadius, theme_.controlStroke);
    if (enabled && !pressed) {
        // The slightly darker bottom edge that gives WinUI controls their depth.
        target_->PushAxisAlignedClip(D2D1::RectF(r.left, r.bottom - 1.0f, r.right, r.bottom),
                                     D2D1_ANTIALIAS_MODE_ALIASED);
        StrokeRound(r, kRadius, theme_.controlStrokeBottom);
        target_->PopAxisAlignedClip();
    }
    const D2D1_COLOR_F textColor = enabled ? (pressed ? theme_.textSecondary : theme_.text)
                                           : theme_.textDisabled;
    Text(text, fmtBody_.get(), D2D1::RectF(r.left + 12.0f, r.top, r.right - 12.0f, r.bottom), textColor);
}

void SettingsWindow::PaintChoice(const Item& item, const D2D1_RECT_F& r, bool enabled,
                                 bool hover, bool pressed) {
    PaintButton(r, std::wstring(), enabled, hover, pressed);
    float textLeft = r.left + 12.0f;
    if (item.color) {
        const COLORREF c = ColorOf(item.literal);
        if (c != CLR_INVALID) {
            const float top = (r.top + r.bottom - kSwatchSize) / 2.0f;
            const D2D1_RECT_F swatch =
                D2D1::RectF(textLeft, top, textLeft + kSwatchSize, top + kSwatchSize);
            FillRound(swatch, 2.0f, Rgba(GetRValue(c), GetGValue(c), GetBValue(c), enabled ? 1.0f : 0.4f));
            StrokeRound(swatch, 2.0f, theme_.controlStrokeBottom);
            textLeft += kSwatchSize + 8.0f;
        }
    }
    const D2D1_COLOR_F color = enabled ? theme_.text : theme_.textDisabled;
    Text(ChoiceText(item), fmtBody_.get(), D2D1::RectF(textLeft, r.top, r.right - 36.0f, r.bottom), color);
    // ChevronDown, as on a WinUI ComboBox.
    Text(L"\xE70D", fmtGlyph_.get(), D2D1::RectF(r.right - 28.0f, r.top, r.right - 8.0f, r.bottom),
         enabled ? theme_.textSecondary : theme_.textDisabled);
}

void SettingsWindow::PaintCard(Item& item, bool enabled, const Target& self) {
    const D2D1_RECT_F card = D2D1::RectF(item.card.left, item.card.top - scroll_, item.card.right,
                                         item.card.bottom - scroll_);
    const bool hover = hover_ == self;
    const bool pressed = pressed_ == self;

    FillRound(card, kRadius, theme_.card);
    StrokeRound(card, kRadius, theme_.cardStroke);

    const D2D1_RECT_F control = D2D1::RectF(item.control.left, item.control.top - scroll_,
                                            item.control.right, item.control.bottom - scroll_);
    const float textRight = control.left - 16.0f;
    const D2D1_COLOR_F titleColor = enabled ? theme_.text : theme_.textDisabled;
    const D2D1_COLOR_F descColor = enabled ? theme_.textSecondary : theme_.textDisabled;

    if (item.description.empty()) {
        Text(item.title, fmtBody_.get(),
             D2D1::RectF(card.left + kCardPad, card.top, textRight, card.bottom), titleColor);
    } else {
        const float mid = (card.top + card.bottom) / 2.0f;
        Text(item.title, fmtBody_.get(),
             D2D1::RectF(card.left + kCardPad, mid - 20.0f, textRight, mid), titleColor);
        Text(item.description, fmtCaption_.get(),
             D2D1::RectF(card.left + kCardPad, mid, textRight, mid + 18.0f), descColor);
    }

    switch (item.kind) {
    case Kind::Toggle:
        PaintToggle(item, enabled, hover, pressed);
        break;
    case Kind::Action:
        PaintButton(control, item.button, enabled, hover, pressed);
        break;
    case Kind::Choice:
        PaintChoice(item, control, enabled, hover, pressed);
        break;
    default:
        break;
    }

    if (focusVisible_ && focus_ == self) {
        if (item.kind == Kind::Toggle) {
            const float top = (control.top + control.bottom) / 2.0f - kToggleHeight / 2.0f;
            PaintFocus(D2D1::RectF(control.right - kToggleWidth, top, control.right,
                                   top + kToggleHeight),
                       kToggleHeight / 2.0f);
        } else {
            PaintFocus(control, kRadius);
        }
    }
}

void SettingsWindow::PaintPage() {
    Page& page = pages_[page_];

    // Title stays put; the cards scroll underneath it.
    const float left = kNavWidth + kContentPad - 16.0f;
    Text(page.name, fmtTitle_.get(),
         D2D1::RectF(left, kTitleTop, size_.width - kContentPad, kTitleTop + kTitleHeight),
         theme_.text);

    const D2D1_RECT_F clip = D2D1::RectF(kNavWidth - 8.0f, kCardsTop - 12.0f, size_.width, size_.height);
    target_->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_ALIASED);

    if (!fileError_.empty() || !writeError_.empty()) {
        // InfoBar, severity error.
        const float right = infoButton_.right + 16.0f;
        const D2D1_RECT_F bar = D2D1::RectF(left, kCardsTop - scroll_, right, kCardsTop + 60.0f - scroll_);
        FillRound(bar, kRadius, theme_.errorBack);
        StrokeRound(bar, kRadius, theme_.cardStroke);
        Text(L"\xEA39", fmtIcon_.get(),
             D2D1::RectF(bar.left + 16.0f, bar.top, bar.left + 36.0f, bar.bottom), theme_.errorIcon);
        const D2D1_RECT_F button = D2D1::RectF(infoButton_.left, infoButton_.top - scroll_,
                                               infoButton_.right, infoButton_.bottom - scroll_);
        const std::wstring title = fileError_.empty() ? L"The setting could not be saved"
                                                      : L"The configuration file has an error";
        const std::wstring detail = fileError_.empty() ? writeError_
                                                       : fileError_ + L" - fix it in the file to change settings here.";
        const float mid = (bar.top + bar.bottom) / 2.0f;
        Text(title, fmtBodyStrong_.get(), D2D1::RectF(bar.left + 48.0f, mid - 20.0f, button.left - 12.0f, mid),
             theme_.text);
        Text(detail, fmtCaption_.get(), D2D1::RectF(bar.left + 48.0f, mid, button.left - 12.0f, mid + 18.0f),
             theme_.text);
        const Target self{Target::InfoButton, 0};
        PaintButton(button, L"Open file", true, hover_ == self, pressed_ == self);
        if (focusVisible_ && focus_ == self) PaintFocus(button, kRadius);
    }

    for (size_t i = 0; i < page.items.size(); ++i) {
        Item& item = page.items[i];
        if (item.card.bottom - scroll_ < clip.top || item.card.top - scroll_ > size_.height) continue;
        if (item.kind == Kind::Header) {
            Text(item.title, fmtBodyStrong_.get(),
                 D2D1::RectF(item.card.left + 2.0f, item.card.top - scroll_, item.card.right,
                             item.card.bottom - scroll_ - 4.0f),
                 theme_.text);
            continue;
        }
        PaintCard(item, IsEnabled(item), Target{Target::Control, static_cast<int>(i)});
    }

    target_->PopAxisAlignedClip();

    // A thin scroll indicator when the page is taller than the window.
    const float viewport = size_.height - kCardsTop;
    const float range = contentHeight_ - kCardsTop;
    if (range > viewport + 1.0f) {
        const float trackTop = kCardsTop;
        const float trackH = viewport - 8.0f;
        const float thumbH = std::max(32.0f, trackH * viewport / range);
        const float maxScroll = contentHeight_ - size_.height;
        const float thumbTop = trackTop + (trackH - thumbH) * (scroll_ / maxScroll);
        FillRound(D2D1::RectF(size_.width - 7.0f, thumbTop, size_.width - 4.0f, thumbTop + thumbH),
                  1.5f, theme_.textSecondary);
    }
}


// --- Input -----------------------------------------------------------------

D2D1_POINT_2F SettingsWindow::ToDip(LPARAM lParam) const {
    const float scale = 96.0f / static_cast<float>(dpi_);
    return D2D1::Point2F(static_cast<float>(GET_X_LPARAM(lParam)) * scale,
                         static_cast<float>(GET_Y_LPARAM(lParam)) * scale);
}

Target SettingsWindow::HitTest(D2D1_POINT_2F pt) const {
    if (pt.x < kNavWidth) {
        for (size_t i = 0; i < pages_.size(); ++i) {
            const float y = kNavTop + static_cast<float>(i) * (kNavItemHeight + kNavItemGap);
            if (Contains(D2D1::RectF(kNavMargin, y, kNavWidth - kNavMargin, y + kNavItemHeight), pt)) {
                return Target{Target::Nav, static_cast<int>(i)};
            }
        }
        if (Contains(ExitRect(), pt)) return Target{Target::Exit, 0};
        return Target{};
    }
    if (pt.y < kCardsTop - 12.0f) return Target{};

    const D2D1_POINT_2F page = D2D1::Point2F(pt.x, pt.y + scroll_);
    if ((!fileError_.empty() || !writeError_.empty()) && Contains(infoButton_, page)) {
        return Target{Target::InfoButton, 0};
    }
    const auto& items = pages_[page_].items;
    for (size_t i = 0; i < items.size(); ++i) {
        const Item& item = items[i];
        if (item.kind == Kind::Header || !IsEnabled(item)) continue;
        if (Contains(Inset(item.control, -2.0f), page)) {
            return Target{Target::Control, static_cast<int>(i)};
        }
    }
    return Target{};
}

void SettingsWindow::SetHover(const Target& t) {
    if (t == hover_) return;
    hover_ = t;
    Invalidate();
}

void SettingsWindow::SelectPage(int page) {
    if (page < 0 || page >= static_cast<int>(pages_.size())) return;
    if (page != page_) {
        page_ = page;
        scroll_ = 0.0f;
    }
    Invalidate();
}

void SettingsWindow::Activate(const Target& t) {
    switch (t.type) {
    case Target::Nav:
        SelectPage(t.index);
        break;
    case Target::InfoButton:
        ConfigStore::Instance().OpenInEditor();
        break;
    case Target::Exit:
        // The same as Exit in the tray menu.
        ::PostMessageW(controller_, WM_COMMAND, kCmdExit, 0);
        break;
    case Target::Control: {
        Item& item = pages_[page_].items[static_cast<size_t>(t.index)];
        if (!IsEnabled(item)) break;
        if (item.kind == Kind::Toggle) SetToggle(t.index, !item.on);
        if (item.kind == Kind::Action) RunAction(item.action);
        if (item.kind == Kind::Choice) OpenChoice(t.index);
        break;
    }
    default:
        break;
    }
}

void SettingsWindow::ScrollBy(float dy) {
    const float maxScroll = std::max(0.0f, contentHeight_ - size_.height);
    const float next = std::clamp(scroll_ + dy, 0.0f, maxScroll);
    if (next != scroll_) {
        scroll_ = next;
        Invalidate();
    }
}

void SettingsWindow::ScrollIntoView(const Item& item) {
    if (item.card.top - scroll_ < kCardsTop) {
        ScrollBy(item.card.top - kCardsTop - scroll_);
    } else if (item.card.bottom - scroll_ > size_.height - 8.0f) {
        ScrollBy(item.card.bottom - (size_.height - 8.0f) - scroll_);
    }
}

std::vector<Target> SettingsWindow::FocusOrder() const {
    // Like NavigationView: the selected navigation item is one tab stop,
    // the arrow keys move within the list; then every control of the page.
    std::vector<Target> order;
    order.push_back(Target{Target::Nav, page_});
    if (!fileError_.empty() || !writeError_.empty()) order.push_back(Target{Target::InfoButton, 0});
    const auto& items = pages_[page_].items;
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].kind != Kind::Header && IsEnabled(items[i])) {
            order.push_back(Target{Target::Control, static_cast<int>(i)});
        }
    }
    order.push_back(Target{Target::Exit, 0});
    return order;
}

void SettingsWindow::MoveFocus(bool forward) {
    const std::vector<Target> order = FocusOrder();
    if (order.empty()) return;
    Target current = focus_;
    if (current.type == Target::Nav) current.index = page_;
    auto it = std::find(order.begin(), order.end(), current);
    size_t pos = 0;
    if (it == order.end()) {
        pos = forward ? 0 : order.size() - 1;
    } else {
        const size_t at = static_cast<size_t>(it - order.begin());
        pos = forward ? (at + 1) % order.size() : (at + order.size() - 1) % order.size();
    }
    focus_ = order[pos];
    focusVisible_ = true;
    if (focus_.type == Target::Control) {
        ScrollIntoView(pages_[page_].items[static_cast<size_t>(focus_.index)]);
    }
    Invalidate();
}

bool SettingsWindow::OnKey(WPARAM vk, bool system) {
    if (system) return false;

    switch (vk) {
    case VK_TAB:
        MoveFocus((::GetKeyState(VK_SHIFT) & 0x8000) == 0);
        return true;
    case VK_UP:
    case VK_DOWN:
        if (focus_.type == Target::Nav) {
            const int next = page_ + (vk == VK_DOWN ? 1 : -1);
            if (next >= 0 && next < static_cast<int>(pages_.size())) {
                SelectPage(next);
                focus_ = Target{Target::Nav, page_};
                focusVisible_ = true;
            }
        } else {
            MoveFocus(vk == VK_DOWN);
        }
        return true;
    case VK_SPACE:
    case VK_RETURN:
        if (focus_.type != Target::None) {
            focusVisible_ = true;
            Activate(focus_);
        }
        return true;
    case VK_PRIOR: ScrollBy(-(size_.height - kCardsTop) * 0.9f); return true;
    case VK_NEXT:  ScrollBy((size_.height - kCardsTop) * 0.9f); return true;
    case VK_HOME:  ScrollBy(-contentHeight_); return true;
    case VK_END:   ScrollBy(contentHeight_); return true;
    case VK_ESCAPE:
        ::DestroyWindow(hwnd_);
        return true;
    default:
        return false;
    }
}

// --- Window procedure ------------------------------------------------------

LRESULT CALLBACK SettingsWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<SettingsWindow*>(cs->lpCreateParams);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<SettingsWindow*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return ::DefWindowProcW(hwnd, msg, wParam, lParam);
    if (msg == WM_NCDESTROY) {
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return ::DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return self->Handle(hwnd, msg, wParam, lParam);
}

LRESULT SettingsWindow::Handle(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        ::BeginPaint(hwnd_, &ps);
        Paint();
        ::EndPaint(hwnd_, &ps);
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;  // Direct2D paints everything

    case WM_SIZE:
        if (target_) {
            target_->Resize(D2D1::SizeU(LOWORD(lParam), HIWORD(lParam)));
        }
        Invalidate();
        return 0;

    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
        RECT frame{0, 0, MulDiv(static_cast<int>(kMinWidth), dpi_, 96),
                   MulDiv(static_cast<int>(kMinHeight), dpi_, 96)};
        ::AdjustWindowRectEx(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0);
        info->ptMinTrackSize.x = frame.right - frame.left;
        info->ptMinTrackSize.y = frame.bottom - frame.top;
        return 0;
    }

    case WM_DPICHANGED: {
        dpi_ = HIWORD(wParam);
        if (target_) target_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
        const auto* suggested = reinterpret_cast<const RECT*>(lParam);
        ::SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
                       suggested->right - suggested->left, suggested->bottom - suggested->top,
                       SWP_NOZORDER | SWP_NOACTIVATE);
        Invalidate();
        return 0;
    }

    case WM_SETTINGCHANGE:
        // Light/dark app mode switched while the window is open.
        if (lParam && ::lstrcmpiW(reinterpret_cast<const wchar_t*>(lParam), L"ImmersiveColorSet") == 0) {
            ApplyTheme();
        }
        return 0;

    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE:
        // High contrast on or off: the backdrop goes or comes back.
        ApplyBackdrop();
        ApplyTheme();
        return 0;

    case WM_DWMCOLORIZATIONCOLORCHANGED:
        ApplyTheme();  // new accent colour
        return 0;

    case WM_MOUSEMOVE: {
        if (!trackingLeave_) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
            trackingLeave_ = ::TrackMouseEvent(&tme) != FALSE;
        }
        SetHover(HitTest(ToDip(lParam)));
        return 0;
    }

    case WM_MOUSELEAVE:
        trackingLeave_ = false;
        SetHover(Target{});
        return 0;

    case WM_LBUTTONDOWN: {
        const Target t = HitTest(ToDip(lParam));
        focusVisible_ = false;
        pressed_ = t;
        if (t.type != Target::None) {
            focus_ = t;
            ::SetCapture(hwnd_);
        }
        Invalidate();
        return 0;
    }

    case WM_LBUTTONUP: {
        // Read the pressed target before releasing the capture: ReleaseCapture
        // sends WM_CAPTURECHANGED synchronously, and that clears pressed_.
        const Target was = pressed_;
        pressed_ = Target{};
        if (::GetCapture() == hwnd_) ::ReleaseCapture();
        const Target t = HitTest(ToDip(lParam));
        Invalidate();
        if (t.type != Target::None && t == was) Activate(t);
        return 0;
    }

    case WM_CAPTURECHANGED:
        if (pressed_.type != Target::None) {
            pressed_ = Target{};
            Invalidate();
        }
        return 0;

    case WM_GESTURE: {
        GESTUREINFO gi{};
        gi.cbSize = sizeof(gi);
        const HGESTUREINFO handle = reinterpret_cast<HGESTUREINFO>(lParam);
        if (!::GetGestureInfo(handle, &gi) || gi.dwID != GID_PAN) break;
        if (gi.dwFlags & GF_BEGIN) {
            panning_ = true;
            panLastY_ = gi.ptsLocation.y;
            // The finger that started the pan may have pressed something first;
            // a scroll is not a click.
            pressed_ = Target{};
            if (::GetCapture() == hwnd_) ::ReleaseCapture();
            SetHover(Target{});
        } else if (panning_) {
            // Inertia keeps sending pan messages after the finger is gone.
            const LONG dy = gi.ptsLocation.y - panLastY_;
            panLastY_ = gi.ptsLocation.y;
            if (dy != 0) ScrollBy(-static_cast<float>(dy) * 96.0f / static_cast<float>(dpi_));
        }
        if (gi.dwFlags & GF_END) panning_ = false;
        ::CloseGestureInfoHandle(handle);
        return 0;
    }

    case WM_MOUSEWHEEL:
        ScrollBy(-static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA * kWheelStep);
        // The content moved under the pointer.
        {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ::ScreenToClient(hwnd_, &pt);
            SetHover(HitTest(ToDip(MAKELPARAM(pt.x, pt.y))));
        }
        return 0;

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (OnKey(wParam, msg == WM_SYSKEYDOWN)) return 0;
        break;

    case WM_GETDLGCODE:
        return DLGC_WANTALLKEYS;

    case WM_TIMER:
        if (wParam == kTimerBackup) {
            if (LoadBackupState()) {
                // A backup item may have lost the focus it can no longer take.
                if (focus_.type == Target::Control &&
                    !IsEnabled(pages_[page_].items[static_cast<size_t>(focus_.index)])) {
                    focus_ = Target{};
                }
                Invalidate();
            }
            return 0;
        }
        break;

    case WM_ACTIVATE:
        // Back from somewhere else: the share may have been mounted meanwhile.
        if (LOWORD(wParam) != WA_INACTIVE) RefreshBackupStatus();
        break;

    case WM_DESTROY:
        ::KillTimer(hwnd_, kTimerBackup);
        DiscardTarget();
        hwnd_ = nullptr;
            writeError_.clear();
        WRITE_INFO_LOG(L"Settings window closed");
        return 0;

    default:
        break;
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

void ShowSettingsWindow(HINSTANCE instance, HWND controller) {
    SettingsWindow::Instance().Show(instance, controller);
}

void SettingsWindowConfigReloaded() {
    SettingsWindow::Instance().ConfigReloaded();
}

}  // namespace walign
