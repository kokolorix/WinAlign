/**
 * \file Config.cpp
 * \ingroup config
 * \brief Loading, creating and evaluating the configuration file.
 */
#include "pch.h"

#include "Config.h"

#include <shlobj.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cwchar>

#include "Json.h"
#include "JsonEdit.h"

namespace walign {
namespace {

/// Folder name below \c %APPDATA%.
constexpr const wchar_t* kFolderName = L"WinAlign";
/// File name of the configuration.
constexpr const wchar_t* kFileName = L"config.jsonc";

/// Commented template written on the first run.
constexpr const char* kTemplate =
    "// WinAlign - configuration\n"
    "//\n"
    "// This file is JSONC: comments (// and /* */) and trailing commas are\n"
    "// allowed. Saving the file applies the changes right away; the tray menu\n"
    "// command \"Reload configuration\" does the same by hand.\n"
    "{\n"
    "  // Light or dark for the settings window, the tray menu and the guides:\n"
    "  // \"system\" follows the app mode chosen in Windows, \"light\", \"dark\".\n"
    "  \"theme\": \"system\",\n"
    "\n"
    "  // Crosshair: while a window is moved or resized, show its distance to the\n"
    "  // edges of the screen, its position and its size.\n"
    "  \"showGuides\": true,\n"
    "\n"
    "  // Edges: while a window is moved or resized, show a line where one of its\n"
    "  // edges meets the edge of the screen or of another window: dashed when it\n"
    "  // is close, solid when it fits exactly. Independent of the crosshair.\n"
    "  \"showAlignment\": true,\n"
    "\n"
    "  // Look of the crosshair. colorLight, colorDark: \"#RRGGBB\" for the light\n"
    "  // and the dark theme; opacity: 10 to 100 (percent); style: \"solid\",\n"
    "  // \"dashed\" or \"dotted\"; units of the distances, position and size:\n"
    "  // \"px\" or \"percent\" of the work area.\n"
    "  \"crosshair\": {\n"
    "    \"colorLight\": \"#1C6FE8\",\n"
    "    \"colorDark\": \"#1C6FE8\",\n"
    "    \"opacity\": 100,\n"
    "    \"style\": \"solid\",\n"
    "    \"units\": \"px\",\n"
    "  },\n"
    "\n"
    "  // The boxes with the values on the crosshair, per theme: background and\n"
    "  // text (with the border) as \"#RRGGBB\"; text \"auto\" takes the line colour.\n"
    "  \"labels\": {\n"
    "    \"backgroundLight\": \"#FFFFFF\",\n"
    "    \"textLight\": \"auto\",\n"
    "    \"backgroundDark\": \"#202020\",\n"
    "    \"textDark\": \"auto\",\n"
    "  },\n"
    "\n"
    "  // Look of the edges, as above; style \"auto\" is dashed while an edge is\n"
    "  // close and solid when it fits exactly. tolerance: how close an edge has to\n"
    "  // be to count as aligned and to snap, in pixels at 100 % scaling (0 to 50).\n"
    "  // acrossMonitors: also align with the windows on the other monitors, with\n"
    "  // lines across the gap between them; also in the tray menu. Where the\n"
    "  // monitors differ in pixel density or stand higher or lower, \"Calibrate\n"
    "  // monitors\" in the tray menu writes \"monitors\" here.\n"
    "  \"edges\": {\n"
    "    \"colorLight\": \"#1C6FE8\",\n"
    "    \"colorDark\": \"#1C6FE8\",\n"
    "    \"opacity\": 100,\n"
    "    \"style\": \"auto\",\n"
    "    \"tolerance\": 8,\n"
    "    \"acrossMonitors\": false,\n"
    "  },\n"
    "\n"
    "  // Guide lines of your own: windows align with them and snap to them like to\n"
    "  // the edge of another window. \"Edit guide lines\" in the tray menu places\n"
    "  // them with the mouse. show: draw them while a window is moved; colorLight,\n"
    "  // colorDark, style as above (their opacity is that of the edges). lines:\n"
    "  // one entry per line, \"x\" for a vertical and \"y\" for a horizontal one,\n"
    "  // in pixels from the left or top of the monitor or in percent (\"50%\");\n"
    "  // \"monitor\" names the monitor, without it the line is on every monitor.\n"
    "  \"guideLines\": {\n"
    "    \"show\": true,\n"
    "    \"colorLight\": \"#F7630C\",\n"
    "    \"colorDark\": \"#F7630C\",\n"
    "    \"style\": \"dotted\",\n"
    "    \"lines\": [],\n"
    "  },\n"
    "\n"
    "  // When the window is released close to such a line, put it exactly there.\n"
    "  // Hold Ctrl while releasing it to leave it where it is.\n"
    "  \"snap\": true,\n"
    "\n"
    "  // Write the debug log to WinAlign.exe-Debug.log next to this file. The log always\n"
    "  // goes to the debugger output; this adds the file (rotated at 8 MB).\n"
    "  \"logToFile\": false,\n"
    "\n"
    "  // Watch this file and reload it as soon as it is saved. Turn it off if\n"
    "  // %APPDATA% lives on a network share that reports no changes.\n"
    "  \"watchConfig\": true,\n"
    "\n"
    "  // Ask GitHub a minute after the start and then every six hours whether a\n"
    "  // newer release is out, and offer it at the tray icon. Nothing is installed\n"
    "  // without being asked; \"Check for updates...\" in the tray menu works either way.\n"
    "  \"checkForUpdates\": true,\n"
    "\n"
    "}\n";

/**
 * \brief Reads a colour written as \c "#RRGGBB".
 * \param text     The text from the file.
 * \param fallback Returned if \p text is not such a colour.
 * \return The colour.
 */
COLORREF ParseColor(const std::wstring& text, COLORREF fallback) {
    if (text.size() != 7 || text[0] != L'#') return fallback;
    unsigned value = 0;
    for (size_t i = 1; i < text.size(); ++i) {
        const wchar_t c = text[i];
        unsigned digit = 0;
        if (c >= L'0' && c <= L'9') digit = c - L'0';
        else if (c >= L'a' && c <= L'f') digit = c - L'a' + 10;
        else if (c >= L'A' && c <= L'F') digit = c - L'A' + 10;
        else return fallback;
        value = value * 16 + digit;
    }
    return RGB((value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF);
}

/**
 * \brief Reads colours, \c opacity and \c style of one kind of guide.
 * \param object   The \c "crosshair" or \c "edges" object.
 * \param fallback Defaults for missing or unusable values.
 * \param autoOk   \c true if \c "auto" is a valid style.
 * \return The look.
 */
LineLook ReadLook(const json::Value& object, const LineLook& fallback, bool autoOk) {
    LineLook look;
    // "color" alone, as written by earlier versions, counts for both themes.
    const std::wstring both = object.text(L"color");
    look.light = ParseColor(object.text(L"colorLight", both.c_str()), fallback.light);
    look.dark = ParseColor(object.text(L"colorDark", both.c_str()), fallback.dark);
    look.opacity = std::clamp(
        static_cast<int>(std::lround(object.number(L"opacity", fallback.opacity))), 10, 100);
    const std::wstring style = object.text(L"style");
    look.style = style == L"solid"            ? LineStyle::Solid
                 : style == L"dashed"         ? LineStyle::Dashed
                 : style == L"dotted"         ? LineStyle::Dotted
                 : style == L"auto" && autoOk ? LineStyle::Auto
                                              : fallback.style;
    return look;
}

/**
 * \brief Reads one entry of \c guideLines.lines.
 * \param      entry <code>{ "x": 960 }</code>, <code>{ "y": "50%", "monitor": "..." }</code>.
 * \param[out] out   The line.
 * \return \c false if the entry names no usable position.
 */
bool ReadGuideLine(const json::Value& entry, GuideLine& out) {
    if (!entry.is(json::Value::Type::Object)) return false;
    const json::Value* at = entry.find(L"x");
    out.vertical = at != nullptr;
    if (!at) at = entry.find(L"y");
    if (!at) return false;
    out.monitor = entry.text(L"monitor");
    if (at->is(json::Value::Type::Number)) {
        out.value = at->asNumber();
        out.percent = false;
        return true;
    }
    // "50%", "33.3 %"
    std::wstring text = at->asString();
    while (!text.empty() && (text.back() == L' ' || text.back() == L'%')) {
        out.percent = out.percent || text.back() == L'%';
        text.pop_back();
    }
    wchar_t* end = nullptr;
    out.value = std::wcstod(text.c_str(), &end);
    if (text.empty() || !end || *end != L'\0' || !out.percent) return false;
    out.value = std::clamp(out.value, 0.0, 100.0);
    return true;
}

/**
 * \brief Converts UTF-8 bytes into a \c std::wstring.
 * \param bytes Input (a BOM is skipped).
 * \return The converted string.
 */
std::wstring Utf8ToWide(const std::string& bytes) {
    size_t offset = 0;
    if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
        static_cast<unsigned char>(bytes[1]) == 0xBB &&
        static_cast<unsigned char>(bytes[2]) == 0xBF) {
        offset = 3;  // BOM
    }
    const int len = static_cast<int>(bytes.size() - offset);
    if (len <= 0) return std::wstring();

    const int needed = ::MultiByteToWideChar(CP_UTF8, 0, bytes.data() + offset, len, nullptr, 0);
    if (needed <= 0) return std::wstring();

    std::wstring out(static_cast<size_t>(needed), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, bytes.data() + offset, len, out.data(), needed);
    return out;
}

/**
 * \brief Converts a \c std::wstring into UTF-8 bytes.
 * \param text Input.
 * \return The converted bytes, without a BOM.
 */
std::string WideToUtf8(const std::wstring& text) {
    if (text.empty()) return std::string();
    const int len = static_cast<int>(text.size());
    const int needed =
        ::WideCharToMultiByte(CP_UTF8, 0, text.data(), len, nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return std::string();
    std::string out(static_cast<size_t>(needed), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, text.data(), len, out.data(), needed, nullptr, nullptr);
    return out;
}

/**
 * \brief Reads a file completely as bytes.
 * \param[in]  path File path.
 * \param[out] out  File contents.
 * \return \c true on success.
 */
bool ReadWholeFile(const std::wstring& path, std::string& out) {
    HANDLE file = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER size{};
    if (!::GetFileSizeEx(file, &size) || size.QuadPart > (8 << 20)) {
        ::CloseHandle(file);
        return false;
    }

    out.resize(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    const BOOL ok = out.empty() ||
                    ::ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &read, nullptr);
    ::CloseHandle(file);
    if (!ok) return false;
    out.resize(read);
    return true;
}

/**
 * \brief Writes bytes to a file (overwriting existing contents).
 * \param path  File path.
 * \param bytes Contents to write.
 * \param size  Number of bytes in \p bytes.
 * \return \c true on success.
 */
bool WriteWholeFile(const std::wstring& path, const char* bytes, size_t size) {
    HANDLE file = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                                CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    const DWORD length = static_cast<DWORD>(size);
    DWORD written = 0;
    const BOOL ok = ::WriteFile(file, bytes, length, &written, nullptr);
    ::CloseHandle(file);
    return ok && written == length;
}

/// The same for a NUL-terminated string such as the template.
bool WriteWholeFile(const std::wstring& path, const char* bytes) {
    return WriteWholeFile(path, bytes, static_cast<size_t>(::lstrlenA(bytes)));
}

}  // namespace

int GuideLine::At(const RECT& bounds) const {
    const int lo = vertical ? bounds.left : bounds.top;
    const int size = vertical ? bounds.right - bounds.left : bounds.bottom - bounds.top;
    const double offset = percent ? value * size / 100.0 : value;
    return lo + static_cast<int>(std::lround(offset));
}

std::wstring GuideLinesLiteral(const std::vector<GuideLine>& lines) {
    if (lines.empty()) return L"[]";
    std::wstring out = L"[";
    for (const GuideLine& l : lines) {
        out += L"\n  { ";
        out += l.vertical ? L"\"x\": " : L"\"y\": ";
        out += l.percent ? json::Quote(json::NumberLiteral(l.value, 2) + L"%")
                         : json::NumberLiteral(l.value, 0);
        if (!l.monitor.empty()) out += L", \"monitor\": " + json::Quote(l.monitor);
        out += L" },";
    }
    out += L"\n]";
    return out;
}

ConfigStore& ConfigStore::Instance() {
    static ConfigStore instance;
    return instance;
}

std::wstring ConfigStore::FilePath() {
    PWSTR appData = nullptr;
    if (FAILED(::SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData))) {
        return std::wstring();
    }
    std::wstring path(appData);
    ::CoTaskMemFree(appData);

    path += L'\\';
    path += kFolderName;
    ::CreateDirectoryW(path.c_str(), nullptr);  // usually exists already

    path += L'\\';
    path += kFileName;
    return path;
}

bool ConfigStore::Reload() {
    // A file that cannot be read keeps the last good values. Falling back to
    // the defaults would switch the log file off just when the error is logged.
    Config fresh = config_;
    fresh.error.clear();
    fresh.path = FilePath();

    if (fresh.path.empty()) {
        fresh.error = L"Could not determine the %APPDATA% folder.";
        config_ = std::move(fresh);
        return false;
    }

    if (::GetFileAttributesW(fresh.path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        // First run, or the file was deleted: start over with the template.
        const std::wstring path = fresh.path;
        fresh = Config{};
        fresh.path = path;
        if (!WriteWholeFile(fresh.path, kTemplate)) {
            fresh.error = L"Could not create the configuration file.";
        }
        config_ = std::move(fresh);
        return !config_.hasError();
    }

    std::string bytes;
    if (!ReadWholeFile(fresh.path, bytes)) {
        fresh.error = L"Could not read the configuration file.";
        config_ = std::move(fresh);
        return false;
    }

    ParseInto(Utf8ToWide(bytes), fresh);
    config_ = std::move(fresh);
    return !config_.hasError();
}

bool ConfigStore::ParseInto(const std::wstring& text, Config& out) {
    json::ParseResult result;
    const json::Value root = json::Parse(text, result);

    if (!result.ok) {
        wchar_t buffer[256] = {};
        ::swprintf(buffer, ARRAYSIZE(buffer), L"Line %zu, column %zu: %s",
                   result.line, result.column, result.message.c_str());
        out.error = buffer;
        return false;  // the previous values stay in place
    }
    if (!root.is(json::Value::Type::Object)) {
        out.error = L"The configuration must be a JSON object.";
        return false;
    }

    const std::wstring theme = root.text(L"theme", L"system");
    out.theme = theme == L"light" ? ThemeMode::Light
                : theme == L"dark" ? ThemeMode::Dark
                                   : ThemeMode::System;
    out.showGuides = root.boolean(L"showGuides", true);
    out.showAlignment = root.boolean(L"showAlignment", true);

    const json::Value empty = json::Value::MakeObject({});
    const json::Value* crosshair = root.find(L"crosshair");
    if (!crosshair || !crosshair->is(json::Value::Type::Object)) crosshair = &empty;
    out.crosshair = ReadLook(*crosshair, Config{}.crosshair, false);
    out.percent = crosshair->text(L"units", L"px") == L"percent";

    const json::Value* labels = root.find(L"labels");
    if (!labels || !labels->is(json::Value::Type::Object)) labels = &empty;
    const LabelLook defaults;
    out.labels.backLight = ParseColor(labels->text(L"backgroundLight"), defaults.backLight);
    out.labels.backDark = ParseColor(labels->text(L"backgroundDark"), defaults.backDark);
    out.labels.textLight = ParseColor(labels->text(L"textLight"), defaults.textLight);
    out.labels.textDark = ParseColor(labels->text(L"textDark"), defaults.textDark);

    const json::Value* edges = root.find(L"edges");
    if (!edges || !edges->is(json::Value::Type::Object)) edges = &empty;
    out.edges = ReadLook(*edges, Config{}.edges, true);
    out.toleranceDip = std::clamp(
        static_cast<int>(std::lround(edges->number(L"tolerance", Config{}.toleranceDip))), 0, 50);
    out.acrossMonitors = edges->boolean(L"acrossMonitors", false);
    out.monitors.clear();
    if (const json::Value* monitors = edges->find(L"monitors")) {
        for (const auto& [id, m] : monitors->members()) {
            if (!m.is(json::Value::Type::Object)) continue;
            MonitorCalibration c;
            c.id = id;
            c.scale = std::clamp(m.number(L"scale", 1.0), 0.25, 4.0);
            c.shiftX = m.number(L"shiftX", 0.0);
            c.shiftY = m.number(L"shiftY", 0.0);
            out.monitors.push_back(std::move(c));
        }
    }

    const json::Value* guideLines = root.find(L"guideLines");
    if (!guideLines || !guideLines->is(json::Value::Type::Object)) guideLines = &empty;
    out.showLines = guideLines->boolean(L"show", true);
    out.lineLook = ReadLook(*guideLines, Config{}.lineLook, false);
    out.lines.clear();
    if (const json::Value* lines = guideLines->find(L"lines")) {
        for (const json::Value& l : lines->elements()) {
            GuideLine line;
            if (ReadGuideLine(l, line)) out.lines.push_back(std::move(line));
        }
    }

    out.snap = root.boolean(L"snap", true);
    out.logToFile = root.boolean(L"logToFile", false);
    out.watchConfig = root.boolean(L"watchConfig", true);
    out.checkForUpdates = root.boolean(L"checkForUpdates", true);
    return true;
}

void ConfigStore::OpenInEditor() const {
    std::wstring path = config_.path.empty() ? FilePath() : config_.path;
    if (path.empty()) return;

    if (::GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        WriteWholeFile(path, kTemplate);
    }
    ::ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

bool ConfigStore::Write(const std::vector<ConfigEdit>& edits, std::wstring* error) const {
    const std::wstring path = config_.path.empty() ? FilePath() : config_.path;
    if (path.empty()) {
        if (error) *error = L"Could not determine the %APPDATA% folder.";
        return false;
    }

    std::string bytes;
    if (::GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        bytes = kTemplate;
    } else if (!ReadWholeFile(path, bytes)) {
        if (error) *error = L"Could not read the configuration file.";
        return false;
    }

    // A BOM the user's editor wrote stays; Utf8ToWide drops it while reading.
    const bool bom = bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
                     static_cast<unsigned char>(bytes[1]) == 0xBB &&
                     static_cast<unsigned char>(bytes[2]) == 0xBF;

    std::wstring text = Utf8ToWide(bytes);
    for (const ConfigEdit& edit : edits) {
        if (!json::SetValue(text, edit.path, edit.literal, error)) return false;
    }

    std::string out = bom ? std::string("\xEF\xBB\xBF") : std::string();
    out += WideToUtf8(text);
    if (!WriteWholeFile(path, out.data(), out.size())) {
        if (error) *error = L"Could not write the configuration file.";
        return false;
    }
    return true;
}

}  // namespace walign
