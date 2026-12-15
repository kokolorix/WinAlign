/**
 * \file GuideOverlay.h
 * \ingroup guides
 * \brief Draws the guides on the desktop while a window is moved.
 */
#pragma once

#include "Common.h"
#include "GuideGeometry.h"

namespace walign {

/// What happens during and after a movement.
struct GuideOptions {
    bool crosshair = true;  ///< Draw the distances, position, size and centre alignments.
    bool align = true;      ///< Draw the alignment lines at the edges.
    bool snap = true;       ///< Move the window onto a close alignment at the end.

    /// \return \c true if anything is drawn at all.
    bool draws() const { return crosshair || align; }
};

/**
 * \brief A see-through window over the work area, right behind the moving one.
 *
 * Every pixel in the key colour is transparent (\c LWA_COLORKEY), and
 * \c WS_EX_TRANSPARENT lets mouse and touch pass, so nothing here can interrupt
 * the movement. The overlay sits directly below the moving window in the
 * z-order: the lines cross the desktop and the other windows, never the one
 * the user is holding.
 *
 * Painting goes through a buffer, and only what was or is now drawn is
 * refreshed - a few lines instead of a whole screen.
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

    bool MoveToMonitor(HMONITOR monitor);
    void CollectWindows();
    void Draw(const Guides& guides, const RECT& frame);
    void DrawLine(bool horizontal, int at, int from, int to, COLORREF color, bool dashed);
    void DrawLabel(const std::wstring& text, POINT centre, COLORREF color);
    SIZE LabelSize(const std::wstring& text) const;
    void Fill(RECT r, COLORREF color);
    void ReleaseBuffer();
    int  Px(int dip) const { return ::MulDiv(dip, static_cast<int>(dpi_), 96); }

    HWND     hwnd_ = nullptr;       ///< The overlay.
    HWND     target_ = nullptr;     ///< The moving window.
    GuideOptions options_;          ///< What to do for this movement.
    HMONITOR monitor_ = nullptr;    ///< Monitor the overlay covers.
    RECT     area_{};               ///< Its work area, which the overlay fills.
    UINT     dpi_ = 96;             ///< Its DPI.
    RECT     start_{};              ///< Frame when the movement began.
    RECT     frame_{};              ///< Frame of the last drawing.
    std::vector<RECT> others_;      ///< Frames of the windows to align with.

    HDC      buffer_ = nullptr;     ///< Memory DC, size of \ref area_.
    HBITMAP  bitmap_ = nullptr;     ///< Its bitmap.
    HGDIOBJ  oldBitmap_ = nullptr;  ///< Bitmap to put back.
    HGDIOBJ  oldFont_ = nullptr;    ///< Font to put back.
    HFONT    font_ = nullptr;       ///< Label font for \ref dpi_.
    std::vector<RECT> drawn_;       ///< What the buffer holds, overlay coordinates.
};

}  // namespace walign
