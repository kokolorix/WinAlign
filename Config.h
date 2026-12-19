/**
 * \file Config.h
 * \ingroup config
 * \brief User configuration from \c %APPDATA%\\WinAlign\\config.jsonc.
 */
#pragma once

#include "Common.h"
#include "MonitorMap.h"

namespace walign {

/// Light or dark for WinAlign's own windows, menus and guides.
enum class ThemeMode {
    System,  ///< Follow "Choose your default app mode" in Windows.
    Light,   ///< Always light.
    Dark,    ///< Always dark.
};

/// How a guide line is drawn.
enum class LineStyle {
    Auto,    ///< Edges only: dashed while an alignment is close, solid when it is exact.
    Solid,   ///< Solid.
    Dashed,  ///< Dashed.
    Dotted,  ///< Dotted.
};

/// Colours, opacity and style of one kind of guide.
struct LineLook {
    COLORREF  light = RGB(28, 111, 232);  ///< Colour of the lines in the light theme.
    COLORREF  dark = RGB(28, 111, 232);   ///< Colour of the lines in the dark theme.
    int       opacity = 100;              ///< 10 to 100 percent.
    LineStyle style = LineStyle::Solid;   ///< Line style.

    /// \return The colour for the light or the dark theme.
    COLORREF color(bool darkTheme) const { return darkTheme ? dark : light; }
};

/// Colours of the value boxes on the crosshair, per theme.
struct LabelLook {
    COLORREF backLight = RGB(255, 255, 255);  ///< Background in the light theme.
    COLORREF backDark = RGB(32, 32, 32);      ///< Background in the dark theme.
    COLORREF textLight = CLR_INVALID;         ///< Text and border; \c CLR_INVALID: the line colour.
    COLORREF textDark = CLR_INVALID;          ///< The same in the dark theme.

    /// \return The background for the light or the dark theme.
    COLORREF back(bool darkTheme) const { return darkTheme ? backDark : backLight; }
    /// \return Text colour for the theme, or \p line if it follows the lines.
    COLORREF text(bool darkTheme, COLORREF line) const {
        const COLORREF c = darkTheme ? textDark : textLight;
        return c == CLR_INVALID ? line : c;
    }
};

/**
 * \brief A guide line of the user's own, one entry of \c guideLines.lines.
 *
 * Windows align with it and snap to it like to the edge of another window.
 * The position counts from the left or the top of the monitor, in pixels or
 * in percent of its width or height.
 */
struct GuideLine {
    std::wstring monitor;    ///< \ref MonitorId of its monitor; empty: on every monitor.
    bool   vertical = true;  ///< \c "x": a vertical line; \c "y": a horizontal one.
    double value = 0.0;      ///< Pixels, or percent if \ref percent.
    bool   percent = false;  ///< \ref value is in percent, written as \c "50%".

    /**
     * \brief Where the line lies on a monitor.
     * \param bounds Bounds of the monitor in the virtual screen.
     * \return x of a vertical line, y of a horizontal one, in screen pixels.
     */
    int At(const RECT& bounds) const;

    /// \return Whether the line is drawn on the monitor with id \p id.
    bool On(const std::wstring& id) const { return monitor.empty() || monitor == id; }
};

/// The complete user configuration.
struct Config {
    ThemeMode theme = ThemeMode::System;  ///< \c "theme": \c "system", \c "light" or \c "dark".
    bool showGuides = true;   ///< Crosshair: distances to the work area, position and size.
    bool showAlignment = true;///< Edges: alignment lines with the work area and other windows.
    LineLook crosshair;       ///< Look of the crosshair, \c "crosshair" in the file.
    bool     percent = false; ///< Distances, position and size in percent of the work area.
    LabelLook labels;         ///< Value boxes on the crosshair, \c "labels".
    LineLook edges{RGB(28, 111, 232), RGB(28, 111, 232), 100, LineStyle::Auto};  ///< Look of the edges, \c "edges".
    int      toleranceDip = 8;///< An edge this close counts as aligned, and snaps (0 to 50).
    bool acrossMonitors = false; ///< \c "edges.acrossMonitors": align with windows on all monitors.
    std::vector<MonitorCalibration> monitors;  ///< \c "edges.monitors": written by the calibration.
    bool showLines = true;    ///< \c "guideLines.show": draw the own guide lines while a window moves.
    LineLook lineLook{RGB(247, 99, 12), RGB(247, 99, 12), 100, LineStyle::Dotted};  ///< \c "guideLines": their look.
    std::vector<GuideLine> lines;  ///< \c "guideLines.lines": written by \ref ShowGuideLineEditor, or by hand.
    bool snap = true;         ///< Snap a window to a close edge when the movement ends.
    bool logToFile = false;   ///< Also write the debug log to \c %APPDATA%\\WinAlign\\WinAlign.exe-Debug.log.
    bool watchConfig = true;  ///< Reload automatically as soon as the file is saved.
    bool checkForUpdates = true;  ///< Ask GitHub for a newer release now and then, see Updater.h.

    std::wstring path;        ///< Full path of the configuration file.
    std::wstring error;       ///< Error text if the file could not be read.

    /// \return \c true if an error occurred during the last load.
    bool hasError() const { return !error.empty(); }
};

/**
 * \brief The JSON text of \c guideLines.lines, as the editor writes it.
 * \param lines The lines.
 * \return An array literal for \ref ConfigStore::Write, one line per entry.
 */
std::wstring GuideLinesLiteral(const std::vector<GuideLine>& lines);

/**
 * \brief One value the settings window changes in the file.
 *
 * See \ref walign::json::SetValue for how \ref path and \ref literal are read.
 */
struct ConfigEdit {
    std::vector<std::wstring> path;  ///< Keys from the root down, e.g. {"logToFile"}.
    std::wstring literal;            ///< New value as JSON text, e.g. \c true or \c 10.
};

/**
 * \brief Loads and holds the user configuration.
 *
 * On first start a commented template is created. If the file is malformed the
 * last good values stay in effect - the defaults at program start - and
 * Config::error holds the reason.
 */
class ConfigStore {
public:
    /// \return The process-wide instance.
    static ConfigStore& Instance();

    /**
     * \brief Re-reads the configuration file.
     *
     * Creates directory and template if they do not exist yet.
     *
     * \return \c true if the file was read without errors.
     */
    bool Reload();

    /// \return The most recently loaded configuration.
    const Config& current() const { return config_; }

    /**
     * \brief Determines the path of the configuration file.
     * \return \c %APPDATA%\\WinAlign\\config.jsonc, or empty on error.
     */
    static std::wstring FilePath();

    /// Opens the configuration file in the default editor; creates it if it is missing.
    void OpenInEditor() const;

    /**
     * \brief Writes values into the configuration file.
     *
     * Only the characters of the changed values are touched; comments,
     * layout and every other value stay exactly as the user left them (see
     * \ref walign::json::SetValue). A missing file is created from the template
     * first. A file that does not parse is left alone and the parse error is
     * returned instead.
     *
     * Does not reload: the caller does, or the ConfigWatcher sees the save.
     *
     * \param[in]  edits The changes, applied in order.
     * \param[out] error Reason on failure; may be \c nullptr.
     * \return \c true if the file was written.
     */
    bool Write(const std::vector<ConfigEdit>& edits, std::wstring* error) const;

private:
    /**
     * \brief Parses JSONC text that has already been read.
     * \param text Contents of the file.
     * \param[out] out Target structure; on errors its values remain.
     * \return \c true if the text was error-free.
     */
    static bool ParseInto(const std::wstring& text, Config& out);

    Config config_;  ///< Currently effective configuration.
};

}  // namespace walign
