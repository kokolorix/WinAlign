/**
 * \file Common.h
 * \ingroup app
 * \brief Shared messages, command IDs and small helpers.
 */
#pragma once

#include "framework.h"

#include <windowsx.h>

#include <string>
#include <vector>

/// Namespace of all WinAlign components.
namespace walign {

/// Application-internal window messages of the controller.
enum : UINT {
    WM_WALIGN_TRAY     = WM_APP + 1,  ///< Notification from the tray icon.
    WM_WALIGN_CONFIG   = WM_APP + 2,  ///< Configuration file was saved (posted by the ConfigWatcher).
    WM_WALIGN_SETTINGS = WM_APP + 3,  ///< The settings window wrote the configuration file.
    WM_WALIGN_MOVESTART = WM_APP + 4, ///< A window begins to move (\c lParam = HWND, see MoveWatcher).
    WM_WALIGN_MOVE      = WM_APP + 5, ///< The moving window is somewhere else (\c lParam = HWND).
    WM_WALIGN_MOVEEND   = WM_APP + 6, ///< The movement is over (\c lParam = HWND).
};

/** \name Commands of the controller (\c WM_COMMAND)
 *
 *  Sent by the tray menu, and by the buttons of the settings window.
 *  @{ */
constexpr UINT kCmdSettings      = 100;  ///< Open the settings window.
constexpr UINT kCmdOpenConfig    = 101;  ///< Open the configuration file.
constexpr UINT kCmdReloadConfig  = 102;  ///< Reload the configuration file.
constexpr UINT kCmdOpenLog       = 103;  ///< Open the log file.
constexpr UINT kCmdOpenLogFolder = 104;  ///< Show the log file in Explorer.
constexpr UINT kCmdAbout         = 105;  ///< Show the About dialog.
constexpr UINT kCmdExit          = 106;  ///< End the program.
constexpr UINT kCmdBackupConfig  = 107;  ///< Copy the configuration to the settings share.
constexpr UINT kCmdCompareConfig = 108;  ///< Diff the settings share against this machine.
constexpr UINT kCmdPause         = 109;  ///< Pause or resume guides and snapping.
constexpr UINT kCmdAcrossMonitors = 110; ///< Switch \c edges.acrossMonitors in the configuration.
constexpr UINT kCmdCalibrate     = 111;  ///< Line up the monitors, see Calibration.h.
constexpr UINT kCmdEditLines     = 112;  ///< Place the own guide lines, see GuideLineEditor.h.
constexpr UINT kCmdUpdates       = 113;  ///< Open the update dialog, see Updater.h.
/** @} */

/// Timeout in milliseconds for \c SendMessageTimeout to foreign windows.
constexpr UINT kSendTimeoutMs = 60;

/**
 * \brief Determines the DPI of one of our own windows.
 * \param hwnd Window.
 * \return DPI value, never 0.
 */
UINT WindowDpi(HWND hwnd);

/**
 * \brief Determines the DPI of the monitor under a screen point.
 * \param pt Point in screen coordinates.
 * \return DPI value, never 0.
 */
UINT DpiForPoint(POINT pt);

/**
 * \brief Puts a dialog in the middle of the screen the pointer is on.
 *
 * The owner of our dialogs is the invisible control window in the corner of
 * the primary screen, and centring on it would put the dialog wherever that
 * happens to be rather than where the user just clicked the tray icon.
 *
 * \param dialog The dialog.
 */
void CentreOnPointerScreen(HWND dialog);

}  // namespace walign
