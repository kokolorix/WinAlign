/**
 * \file GuideLineEditor.h
 * \ingroup guides
 * \brief Placing the user's own guide lines with the mouse.
 */
#pragma once

#include "Common.h"

namespace walign {

/**
 * \brief Shows the guide line editor over all monitors, or brings it to the front.
 *
 * A dark, see-through layer over every monitor shows the guide lines of
 * \c guideLines.lines where they lie. Everything works with the mouse, a
 * finger or a pen: buttons on the primary monitor add a line where the last
 * tap or click was, delete the selected one, switch its unit and monitor and
 * turn snapping off and on. A double click or double tap adds a vertical line,
 * with Shift a horizontal one; \c V and \c H do the same at the mouse. Fingers
 * and pens come as \c WM_POINTER messages and are handled directly, so a
 * press and hold does not turn into a right click. A line is
 * dragged with the mouse and snaps while it is dragged to the middle, the
 * thirds and the quarters of its monitor, to the edges of the work area and
 * to the edges of the windows behind the layer (Ctrl: freely). Dragged off its
 * monitor, right-clicked or deleted with \c Del it is gone. The selected line
 * moves with the arrow keys (Shift: by 10), \c P switches it between pixels
 * and percent of the monitor, \c A between this monitor and all of them.
 *
 * OK or Enter writes the lines to \c guideLines.lines and posts
 * \ref WM_WALIGN_SETTINGS to \p controller; Cancel or Esc closes without
 * saving.
 *
 * \param instance   Module instance.
 * \param controller Window that reloads the configuration.
 * \return \c false if the window could not be created.
 */
bool ShowGuideLineEditor(HINSTANCE instance, HWND controller);

}  // namespace walign
