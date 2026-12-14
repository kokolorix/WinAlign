/**
 * \file GuideGeometry.cpp
 * \ingroup guides
 * \brief Implementation of \ref walign::ComputeGuides.
 */
#include "pch.h"

#include "GuideGeometry.h"

#include <algorithm>
#include <cstdlib>

namespace walign {
namespace {

/// A rectangle seen along one axis: \c lo / \c hi on it, \c crossLo / \c crossHi across it.
struct Span {
    int lo, hi, crossLo, crossHi;
    int centre() const { return lo + (hi - lo) / 2; }
};

Span Along(const RECT& r, bool x) {
    return x ? Span{r.left, r.right, r.top, r.bottom} : Span{r.top, r.bottom, r.left, r.right};
}

/// Adds the distances on both sides of the window along one axis.
void AddDistances(const Span& w, const Span& area, bool horizontal, Guides& out) {
    const int at = w.crossLo + (w.crossHi - w.crossLo) / 2;
    // Half the window may hang over the edge; the line then follows the edge.
    const int visible = std::clamp(at, area.crossLo, std::max(area.crossLo, area.crossHi - 1));
    const int before = w.lo - area.lo;
    const int after = area.hi - w.hi;

    if (before > 0) {
        out.distances.push_back({horizontal, visible, area.lo, w.lo, true, after <= 0 || before <= after});
    }
    if (after > 0) {
        out.distances.push_back({horizontal, visible, w.hi, area.hi, false, before <= 0 || after < before});
    }
}

/// Adds the alignments of one axis: edges first, the centre only if no edge matches.
void AddAligns(const Span& w, const Span& area, const std::vector<RECT>& others, bool x,
               int tolerance, Guides& out) {
    auto closest = [&](int edge, AlignKind kind) {
        AlignLine best;
        bool found = false;
        auto consider = [&](int at, const Span& o) {
            const int offset = std::abs(edge - at);
            if (offset > tolerance || (found && offset >= best.offset)) return;
            best = {x, kind, at, std::min(w.crossLo, o.crossLo), std::max(w.crossHi, o.crossHi), offset};
            found = true;
        };
        // The work area first: at the same offset it wins over another window.
        if (kind == AlignKind::LowEdge) consider(area.lo, area);
        if (kind == AlignKind::HighEdge) consider(area.hi, area);
        for (const RECT& r : others) {
            const Span o = Along(r, x);
            if (kind == AlignKind::Centre) {
                consider(o.centre(), o);
            } else {
                consider(o.lo, o);
                consider(o.hi, o);
            }
        }
        if (kind == AlignKind::Centre) consider(area.centre(), area);
        if (found) out.aligns.push_back(best);
        return found;
    };

    const bool low = closest(w.lo, AlignKind::LowEdge);
    const bool high = closest(w.hi, AlignKind::HighEdge);
    if (!low && !high) closest(w.centre(), AlignKind::Centre);
}

}  // namespace

Guides ComputeGuides(const RECT& moving, const RECT& area, const std::vector<RECT>& others,
                     int tolerance) {
    Guides out;
    for (const bool x : {true, false}) {
        const Span w = Along(moving, x);
        const Span a = Along(area, x);
        AddDistances(w, a, x, out);
        AddAligns(w, a, others, x, tolerance, out);
    }
    return out;
}

RECT ComputeSnap(const RECT& start, const RECT& now, const std::vector<AlignLine>& aligns) {
    if (::EqualRect(&start, &now)) return now;

    const bool left = start.left != now.left;
    const bool right = start.right != now.right;
    const bool top = start.top != now.top;
    const bool bottom = start.bottom != now.bottom;
    const bool moved = (left && right) || (top && bottom);

    RECT snapped = now;
    if (!moved) {
        for (const AlignLine& a : aligns) {
            if (a.kind == AlignKind::LowEdge) {
                if (a.vertical && left) snapped.left = a.at;
                if (!a.vertical && top) snapped.top = a.at;
            } else if (a.kind == AlignKind::HighEdge) {
                if (a.vertical && right) snapped.right = a.at;
                if (!a.vertical && bottom) snapped.bottom = a.at;
            }
        }
        return snapped;
    }

    for (const bool x : {true, false}) {
        const AlignLine* best = nullptr;
        for (const AlignLine& a : aligns) {
            if (a.vertical == x && (!best || a.offset < best->offset)) best = &a;
        }
        if (!best) continue;
        const Span w = Along(now, x);
        const int edge = best->kind == AlignKind::LowEdge    ? w.lo
                         : best->kind == AlignKind::HighEdge ? w.hi
                                                             : w.centre();
        ::OffsetRect(&snapped, x ? best->at - edge : 0, x ? 0 : best->at - edge);
    }
    return snapped;
}

}  // namespace walign
