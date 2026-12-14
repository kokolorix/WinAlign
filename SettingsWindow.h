/**
 * \file SettingsWindow.h
 * \ingroup ui
 * \brief The settings window, built after the Windows 11 Settings app.
 *
 * Navigation on the left, the settings of the chosen page as cards on the
 * right: toggle switches and buttons. The window sits on the Mica backdrop where Windows offers it
 * (Windows 11 22H2 and later), has rounded corners, takes the accent colour
 * and follows the light or dark app mode, also when it is switched while the
 * window is open.
 *
 * Everything is drawn with Direct2D and DirectWrite, both part of Windows, so
 * there is no dependency on WinUI or the Windows App SDK.
 *
 * The configuration file stays the only place the settings live. Every change
 * is written into it at once - the way Windows Settings has no OK button - and
 * only the characters of that one value change; comments and layout stay (see
 * \ref walign::ConfigStore::Write).
 */
#pragma once

#include "Common.h"

namespace walign {

/**
 * \brief Opens the settings window, or brings it to the front if it is open.
 *
 * \param instance   Module instance (window class, icon).
 * \param controller Window that receives \ref WM_WALIGN_SETTINGS after every
 *                   change written to the file, so it reloads.
 */
void ShowSettingsWindow(HINSTANCE instance, HWND controller);

/**
 * \brief Tells an open settings window that the configuration was reloaded.
 *
 * It then shows the values as they are now in effect - after a change from
 * the window itself as well as after the user edited the file by hand. A no-op
 * when the window is not open.
 */
void SettingsWindowConfigReloaded();

}  // namespace walign
