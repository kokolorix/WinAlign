/**
 * \file MonitorMap.cpp
 * \ingroup guides
 * \brief Implementation of \ref walign::MonitorMap.
 */
#include "pch.h"

#include "MonitorMap.h"

#include <algorithm>
#include <cmath>

namespace walign {

std::wstring MonitorId(const wchar_t* device) {
    DISPLAY_DEVICEW dd{};
    dd.cb = sizeof(dd);
    if (!::EnumDisplayDevicesW(device, 0, &dd, EDD_GET_DEVICE_INTERFACE_NAME) || !dd.DeviceID[0]) {
        return device;
    }
    // \\?\DISPLAY#DEL41A8#5&2c7a6b2&0&UID4353#{e6f07b5f-...}: the part between
    // the prefix and the interface class names the monitor and its port.
    std::wstring id = dd.DeviceID;
    if (id.rfind(L"\\\\?\\", 0) == 0) id.erase(0, 4);
    const size_t guid = id.rfind(L"#{");
    if (guid != std::wstring::npos) id.resize(guid);
    for (wchar_t& c : id) {
        if (c == L'\\' || c == L'"' || c < 0x20) c = L'_';
    }
    return id;
}

MonitorMap MonitorMap::Current(const std::vector<MonitorCalibration>& calibrations) {
    struct Search {
        const std::vector<MonitorCalibration>* calibrations;
        std::vector<Monitor> found;
    } search{&calibrations, {}};

    ::EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR handle, HDC, LPRECT, LPARAM param) -> BOOL {
            auto& s = *reinterpret_cast<Search*>(param);
            MONITORINFOEXW info{};
            info.cbSize = sizeof(info);
            if (!::GetMonitorInfoW(handle, &info)) return TRUE;
            Monitor m;
            m.handle = handle;
            m.rect = info.rcMonitor;
            m.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
            m.id = MonitorId(info.szDevice);
            // The primary monitor is the reference; it has no calibration.
            if (!m.primary) {
                for (const MonitorCalibration& c : *s.calibrations) {
                    if (c.id != m.id) continue;
                    m.scale = c.scale;
                    m.shiftX = c.shiftX;
                    m.shiftY = c.shiftY;
                }
            }
            s.found.push_back(std::move(m));
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));

    MonitorMap map;
    map.monitors_ = std::move(search.found);
    return map;
}

const MonitorMap::Monitor* MonitorMap::Find(HMONITOR handle) const {
    for (const Monitor& m : monitors_) {
        if (m.handle == handle) return &m;
    }
    return nullptr;
}

const MonitorMap::Monitor* MonitorMap::Find(const RECT& r) const {
    return Find(::MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST));
}

bool MonitorMap::calibrated() const {
    return std::any_of(monitors_.begin(), monitors_.end(), [](const Monitor& m) {
        return m.scale != 1.0 || m.shiftX != 0.0 || m.shiftY != 0.0;
    });
}

double MonitorMap::ToPrimary(const Monitor& m, bool x, double v) {
    const double origin = x ? m.rect.left : m.rect.top;
    return m.scale * (v - origin) + origin + (x ? m.shiftX : m.shiftY);
}

double MonitorMap::FromPrimary(const Monitor& m, bool x, double primary) {
    const double origin = x ? m.rect.left : m.rect.top;
    const double scale = m.scale > 0.0 ? m.scale : 1.0;
    return (primary - origin - (x ? m.shiftX : m.shiftY)) / scale + origin;
}

int MonitorMap::Convert(const Monitor& from, const Monitor& to, bool x, int v) {
    if (&from == &to) return v;
    return static_cast<int>(std::lround(FromPrimary(to, x, ToPrimary(from, x, v))));
}

RECT MonitorMap::Convert(const Monitor& from, const Monitor& to, const RECT& r) {
    return RECT{Convert(from, to, true, r.left), Convert(from, to, false, r.top),
                Convert(from, to, true, r.right), Convert(from, to, false, r.bottom)};
}

}  // namespace walign
