/**
 * \file GuideGeometry.h
 * \ingroup guides
 * \brief Where the guides of a moving window lie; pure arithmetic, no drawing.
 */
#pragma once

#include "Common.h"

namespace walign {

/// Distance from one side of the moving window to the edge of the work area.
struct DistanceLine {
    bool horizontal = false;  ///< Left or right; otherwise top or bottom.
    int  at = 0;              ///< Fixed coordinate: y of a horizontal line, x of a vertical one.
    int  from = 0;            ///< Smaller end of the line.
    int  to = 0;              ///< Larger end; \c to - \c from is the distance in pixels.
    bool edgeAtFrom = false;  ///< The edge of the work area is at \ref from.
    bool nearest = false;     ///< The closer one of the two sides of this axis.
};

/// What an \ref AlignLine is drawn along.
enum class AlignKind { LowEdge, HighEdge, Centre };

/// Line along an edge the moving window shares, or nearly shares, with another one.
struct AlignLine {
    bool      vertical = false;             ///< \c true for a line of constant x.
    AlignKind kind = AlignKind::LowEdge;    ///< Left/top edge, right/bottom edge or centre.
    int       at = 0;                       ///< x or y of the other window's edge.
    int       from = 0;                     ///< Smaller end, spanning both windows.
    int       to = 0;                       ///< Larger end.
    int       offset = 0;                   ///< Pixels still missing; 0 when aligned exactly.
    bool      own = false;                  ///< Aligned with one of the user's own guide lines.
};

/// One of the user's own guide lines, where it lies on the monitor of the moving window.
struct FixedLine {
    bool vertical = true;  ///< \c true for a line of constant x.
    int  at = 0;           ///< Its x or y in screen pixels.
};

/// Everything there is to draw for one position of the moving window.
struct Guides {
    std::vector<DistanceLine> distances;  ///< Up to four, one per side.
    std::vector<AlignLine>    aligns;     ///< Up to two per axis.
};

/**
 * \brief Computes the guides for one position. All values are screen pixels.
 *
 * Per axis the centre is aligned only if no edge is. While a window is
 * resized, its dragged edges also align with the centres of the other windows
 * and of the work area.
 *
 * \param start     Visible frame when the movement began; tells moving from resizing.
 * \param moving    Visible frame of the moving window.
 * \param area      Work area of its monitor.
 * \param others    Visible frames of the windows to align with.
 * \param lines     The user's own guide lines; each edge and the centre align with them.
 *                  They run across the whole work area. At the same offset the work
 *                  area wins over them, and they win over the other windows.
 * \param tolerance Largest offset at which an alignment is reported.
 */
Guides ComputeGuides(const RECT& start, const RECT& moving, const RECT& area,
                     const std::vector<RECT>& others, const std::vector<FixedLine>& lines,
                     int tolerance);

/**
 * \brief Computes where a window snaps to when the movement ends.
 *
 * A moved window keeps its size and takes the closest alignment of each axis.
 * Of a resized window only the sides that were dragged go to their alignment,
 * which may be the centre of another window.
 * The two are told apart by the frames: resizing never changes both the left
 * and the right, or both the top and the bottom side.
 *
 * \param start  Visible frame when the movement began.
 * \param now    Visible frame at its end.
 * \param aligns The alignments of \p now, see \ref ComputeGuides.
 * \return The frame to snap to; \p now if there is nothing to do, also when
 *         the movement was cancelled, i.e. \p now equals \p start.
 */
RECT ComputeSnap(const RECT& start, const RECT& now, const std::vector<AlignLine>& aligns);

}  // namespace walign
