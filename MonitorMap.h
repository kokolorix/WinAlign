/**
 * \file MonitorMap.h
 * \ingroup guides
 * \brief Where a pixel of one monitor physically lies next to the pixels of another.
 */
#pragma once

#include "Common.h"

namespace walign {

/**
 * \brief Calibration of one monitor against the primary one, \c edges.monitors in the file.
 *
 * Windows places the monitors side by side in pixels. With different pixel
 * densities, or screens that stand higher or lower than the arrangement in
 * the display settings says, a line that is straight in pixels is broken on
 * the desk. A calibrated monitor maps its pixels onto those of the primary
 * monitor as they lie physically:
 *
 * <code>primary = scale * (pixel - origin) + origin + shift</code>
 *
 * per axis, with \c origin the upper left corner of the monitor in the
 * virtual screen. Uncalibrated, \c scale is 1 and \c shift 0: the pixels are
 * taken as Windows arranges them.
 */
struct MonitorCalibration {
    std::wstring id;      ///< \ref MonitorId of the monitor.
    double scale = 1.0;   ///< Primary pixels per pixel of this monitor.
    double shiftX = 0.0;  ///< Shift in primary pixels, horizontally.
    double shiftY = 0.0;  ///< Shift in primary pixels, vertically.
};

/**
 * \brief A name of a monitor that stays the same across restarts and rearrangements.
 *
 * The device interface name of the monitor, which holds the model and the
 * port, without the characters that would need escaping as a JSON key.
 * \param device \c szDevice of \c MONITORINFOEXW, e.g. <code>\\\\.\\DISPLAY1</code>.
 * \return The id; \p device itself if Windows names no monitor for it.
 */
std::wstring MonitorId(const wchar_t* device);

/// The monitors as they are now, with their calibrations.
class MonitorMap {
public:
    /// One monitor.
    struct Monitor {
        HMONITOR     handle = nullptr;  ///< The monitor.
        RECT         rect{};            ///< Its bounds in the virtual screen.
        bool         primary = false;   ///< The primary monitor.
        std::wstring id;                ///< \ref MonitorId.
        double       scale = 1.0;       ///< See \ref MonitorCalibration.
        double       shiftX = 0.0;      ///< See \ref MonitorCalibration.
        double       shiftY = 0.0;      ///< See \ref MonitorCalibration.
    };

    /**
     * \brief Enumerates the monitors.
     * \param calibrations The calibrations from the file; a monitor without one stays as it is.
     * \return The map.
     */
    static MonitorMap Current(const std::vector<MonitorCalibration>& calibrations);

    /// \return All monitors.
    const std::vector<Monitor>& monitors() const { return monitors_; }

    /// \return The monitor \p r lies on mostly, or the nearest one; \c nullptr if there is none.
    const Monitor* Find(const RECT& r) const;

    /// \return The monitor with this handle, or \c nullptr.
    const Monitor* Find(HMONITOR handle) const;

    /// \return Whether any monitor is calibrated at all.
    bool calibrated() const;

    /// \return Coordinate \p v of \p m on axis \p x in primary pixels.
    static double ToPrimary(const Monitor& m, bool x, double v);

    /// \return The coordinate of \p m on axis \p x at \p primary pixels; inverse of \ref ToPrimary.
    static double FromPrimary(const Monitor& m, bool x, double primary);

    /// \return Coordinate \p v of \p from on axis \p x, expressed in the pixels of \p to.
    static int Convert(const Monitor& from, const Monitor& to, bool x, int v);

    /// \return Rectangle \p r on \p from, expressed in the pixels of \p to.
    static RECT Convert(const Monitor& from, const Monitor& to, const RECT& r);

private:
    std::vector<Monitor> monitors_;
};

}  // namespace walign
