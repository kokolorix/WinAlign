/**
 * \file Calibration.h
 * \ingroup guides
 * \brief Lining up the monitors by eye, for guides across all of them.
 */
#pragma once

#include "Common.h"

namespace walign {

/**
 * \brief Shows the calibration over all monitors, or brings it to the front.
 *
 * The primary monitor shows two reference lines and their middle. Every monitor beside it gets
 * three lines of its own (above or below it: vertical lines): the middle one moves all,
 * the outer ones spread around it. The user
 * drags them with the mouse, or moves them with the arrow keys, until they continue the
 * reference lines on the desk. From the two pairs follow scale and shift of
 * that monitor (\ref MonitorCalibration). OK or Enter writes them to
 * \c edges.monitors, turns on \c edges.acrossMonitors and posts
 * \ref WM_WALIGN_SETTINGS to \p controller; Cancel or Esc closes without saving.
 *
 * \param instance   Module instance.
 * \param controller Window that reloads the configuration.
 * \return \c false if there is only one monitor, or the window could not be created.
 */
bool ShowCalibration(HINSTANCE instance, HWND controller);

}  // namespace walign
