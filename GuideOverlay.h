/**
 * \file GuideOverlay.h
 * \ingroup guides
 * \brief Draws the guides on the desktop while a window is moved.
 */
#pragma once

#include "Common.h"
#include "Config.h"
#include "GuideGeometry.h"
#include "MonitorMap.h"

namespace walign {

/// What happens during and after a movement.
struct GuideOptions {
    bool crosshair = true;  ///< Draw the distances, position and size; centre alignments need it, too.
    bool align = true;      ///< Draw the alignment lines at the edges.
    bool snap = true;       ///< Move the window onto a close alignment at the end.
    LineLook crosshairLook; ///< Colour, opacity and style of the crosshair.
    LineLook edgeLook{RGB(28, 111, 232), RGB(28, 111, 232), 100, LineStyle::Auto};  ///< The same for the edges.
    LabelLook labels;       ///< Colours of the value boxes.
    bool percent = false;   ///< Distances, position and size in percent of the work area.
    int  toleranceDip = 8;  ///< An edge this close counts as aligned, and snaps.
    bool acrossMonitors = false;  ///< Also align with windows on the other monitors, lines across them.
    std::vector<MonitorCalibration> calibrations;  ///< How the monitors physically lie, for \ref acrossMonitors.
    std::vector<GuideLine> lines;  ///< The user's own guide lines; windows align with and snap to them.
    bool showLines = true;  ///< Draw \ref lines on the monitor of the moving window, in \ref lineLook.
    LineLook lineLook{RGB(247, 99, 12), RGB(247, 99, 12), 100, LineStyle::Dotted};  ///< Colour and style of \ref lines.

    /// \return \c true if anything is drawn at all.
    bool draws() const { return crosshair || align || (showLines && !lines.empty()); }
};

/**
 * \brief See-through windows over the work area, right behind the moving one.
 *
 * Two of them, one for the crosshair and one for the edges, so that each has
 * its own opacity (\c LWA_ALPHA applies to a whole window). Every pixel in the
 * key colour is transparent (\c LWA_COLORKEY), and \c WS_EX_TRANSPARENT lets
 * mouse and touch pass, so nothing here can interrupt the movement. The
 * overlays sit directly below the moving window in the z-order, the crosshair
 * above the edges: the lines cross the desktop and the other windows, never
 * the one the user is holding.
 *
 * Painting goes through a buffer, and only what was or is now drawn is
 * refreshed - a few lines instead of a whole screen.
 *
 * With \ref GuideOptions::acrossMonitors the windows on all monitors count,
 * and the edges overlay spans all of them, so that a line runs from the
 * moving window across the gap to one on the next monitor. The crosshair stays
 * on the monitor of the moving window; its distances are to that work area.
 * Where the monitors are calibrated (\ref MonitorCalibration), the other
 * windows are taken where they physically lie next to the moving one, and each
 * monitor gets its own piece of a line, at the height where it continues there.
 *
 * The user's own guide lines (\ref GuideLine) count on the monitor of the
 * moving window. They are drawn on the edges overlay, below the alignment
 * lines, and count for the alignment and the snapping like the other windows.
 */
class GuideOverlay {
public:
    GuideOverlay() = default;

    /// Destroys the window.
    ~GuideOverlay();

    GuideOverlay(const GuideOverlay&) = delete;
    GuideOverlay& operator=(const GuideOverlay&) = delete;

    /**
     * \brief Creates the window, hidden.
     * \param instance Module instance.
     * \return \c false on failure.
     */
    bool Create(HINSTANCE instance);

    /// Destroys the window and the drawing resources.
    void Destroy();

    /**
     * \brief Shows the guides for a window that begins to move.
     * \param window  The moving window.
     * \param options What to draw, and whether to snap.
     */
    void Begin(HWND window, const GuideOptions& options);

    /// Follows the window to where it is now.
    void Update();

    /// Hides the guides.
    void End();

    /**
     * \brief Puts the window onto the alignments it is close to.
     *
     * To be called when the movement is over, before \ref End. During the
     * movement the window's own program sets the position with every step, so
     * anything done from here would only make it flicker.
     *
     * Does nothing while Ctrl is held, or if Windows has maximized or docked
     * the window at the edge of the screen.
     */
    void Snap();

    /// \return The window being moved, or \c nullptr.
    HWND target() const { return target_; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    /// One see-through window and what is drawn on it.
    struct Layer {
        HWND    hwnd = nullptr;        ///< The overlay.
        HDC     buffer = nullptr;      ///< Memory DC, size of the area the overlay covers.
        HBITMAP bitmap = nullptr;      ///< Its bitmap.
        HGDIOBJ oldBitmap = nullptr;   ///< Bitmap to put back.
        HGDIOBJ oldFont = nullptr;     ///< Font to put back.
        std::vector<RECT> drawn;       ///< What the buffer holds, overlay coordinates.
    };

    bool MoveToMonitor(HMONITOR monitor);
    void ShowLayer(Layer& layer, bool shown, const RECT& bounds);
    bool CreateBuffer(Layer& layer, int width, int height);
    void CollectWindows();
    void CollectLines(const RECT& monitor, const std::wstring& id);
    bool ShowsLines() const { return options_.showLines && !fixed_.empty(); }
    void Draw(const Guides& guides, const RECT& frame);
    void Erase(Layer& layer);
    void DrawLine(Layer& layer, bool horizontal, int at, int from, int to, COLORREF color,
                  LineStyle style);
    void DrawLabel(Layer& layer, const std::wstring& text, POINT centre, COLORREF line,
                   bool filled);
    SIZE LabelSize(const std::wstring& text) const;
    std::wstring Amount(int pixels, int total) const;
    void Fill(Layer& layer, RECT r, COLORREF color);
    static void ReleaseLayer(Layer& layer);
    void ReleaseBuffer();
    int  Px(int dip) const { return ::MulDiv(dip, static_cast<int>(dpi_), 96); }

    Layer    edges_;                ///< The edges, below the crosshair.
    Layer    crosshair_;            ///< Distances and labels.
    HWND     target_ = nullptr;     ///< The moving window.
    GuideOptions options_;          ///< What to do for this movement.
    HMONITOR monitor_ = nullptr;    ///< Monitor the overlay covers.
    RECT     area_{};               ///< Its work area, which the crosshair overlay fills.
    RECT     edgeArea_{};           ///< What the edges overlay fills: \ref area_, or all monitors.
    UINT     dpi_ = 96;             ///< Its DPI.
    RECT     start_{};              ///< Frame when the movement began.
    RECT     frame_{};              ///< Frame of the last drawing.
    std::vector<RECT> others_;      ///< Frames of the windows to align with, in the pixels of \ref monitor_.
    std::vector<FixedLine> fixed_;  ///< The user's guide lines on \ref monitor_, inside \ref area_.
    MonitorMap map_;                ///< All monitors, with \ref GuideOptions::acrossMonitors only.
    const MonitorMap::Monitor* own_ = nullptr;  ///< \ref monitor_ in \ref map_, or \c nullptr.

    HFONT    font_ = nullptr;       ///< Label font for \ref dpi_, in both buffers.
    bool     dark_ = false;         ///< The dark theme is in effect for this movement.
    COLORREF core_ = RGB(0, 0, 0);  ///< Middle of the lines: white in the dark theme, black in the light one.
};

}  // namespace walign
