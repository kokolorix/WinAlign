/**
 * \file Config.cpp
 * \ingroup config
 * \brief Loading, creating and evaluating the configuration file.
 */
#include "pch.h"

#include "Config.h"

#include <shlobj.h>
#include <shellapi.h>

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
    "  // Crosshair: while a window is moved or resized, show its distance to the\n"
    "  // edges of the screen, its position and its size, and a line where its\n"
    "  // centre meets the centre of the screen or of another window.\n"
    "  \"showGuides\": true,\n"
    "\n"
    "  // Edges: while a window is moved or resized, show a line where one of its\n"
    "  // edges meets the edge of the screen or of another window: dashed when it\n"
    "  // is close, solid when it fits exactly. Independent of the crosshair.\n"
    "  \"showAlignment\": true,\n"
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
    "}\n";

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

    out.showGuides = root.boolean(L"showGuides", true);
    out.showAlignment = root.boolean(L"showAlignment", true);
    out.snap = root.boolean(L"snap", true);
    out.logToFile = root.boolean(L"logToFile", false);
    out.watchConfig = root.boolean(L"watchConfig", true);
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
