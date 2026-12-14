/**
 * \file Log.h
 * \ingroup app
 * \brief Debug logging: WRITE_DEBUG_LOG and friends.
 *
 * The macros expand to a functor that carries level, function, file and line,
 * so the call site stays short:
 *
 * \code{.cpp}
 * WRITE_INFO_LOG(L"Configuration loaded");
 * WRITE_DEBUG_LOG(L"Windows enumerated", elapsed.ElapsedMs());        // with duration
 * WRITE_WARNING_LOG(L"Config rejected", config.error);           // with detail
 * WRITE_ERROR_LOG(L"SetWindowPos failed", detail, elapsed.ElapsedMs());
 * \endcode
 *
 * Logging is compiled in when \c _DEBUG or \c _RELEASE_WITH_DEBUG_LOG is
 * defined. Otherwise the macros swallow their arguments without evaluating
 * them; see the disabled branch at the bottom of this file.
 *
 * Every line is tab separated, has exactly ten columns and never leaves one
 * empty ("-" stands in), so the file can be read by a log viewer or pasted
 * into a spreadsheet as it is:
 *
 * ```
 * time  process  thread  level  duration  message  function  file(line)  detail  callstack
 * ```
 *
 * The process column names the program an operation acted on - "7744 (notepad)"
 * for a statement whose detail is \ref walign::log::Describe, otherwise WinAlign
 * itself, "1234 (WinAlign)". The thread column reads "5678" or,
 * for a thread named with \ref walign::log::NameCurrentThread, "5678 (UI)" -
 * the same spelling as ClipWatch.
 *
 * The call stack (file only) is laid out as in ClipWatch: one frame per
 * "N  # Module  Symbol  File(Line)", the frames separated by a bare carriage
 * return inside a quoted field, which is what LogViewer splits on.
 *
 * Writing the file is asynchronous: a log statement captures the call stack
 * and queues the line; one background thread resolves the symbols and writes
 * the file in batches. \ref walign::log::Shutdown flushes the queue on exit.
 */
#pragma once

#include "Common.h"

#include <format>
#include <string_view>

namespace walign::log {

/**
 * \brief Thin wrapper around \c std::format that always yields a wide string.
 *
 * Exists so call sites read the same everywhere and the formatting library can
 * be swapped in one place.
 *
 * \param fmt  Format string.
 * \param args Arguments for the placeholders.
 * \return The formatted string.
 */
template <class... Args>
std::wstring dformat(std::wformat_string<Args...> fmt, Args&&... args) {
    return std::format(fmt, std::forward<Args>(args)...);
}

/**
 * \brief Writes one finished line to all active sinks.
 *
 * Always goes to \c OutputDebugStringW, right away on the calling thread.
 * When \ref walign::log::SetFileLogging enabled the file, the line and the
 * caller's stack are also queued for the background writer; the call does not
 * wait for the file. Thread-safe - the UI thread and the config watcher both log.
 *
 * \param line Line to write (without a trailing newline).
 */
void writeDebugLog(const std::wstring& line);

/**
 * \brief Switches file logging on or off.
 *
 * The file lives next to the configuration in
 * \c %APPDATA%\\WinAlign\\WinAlign.exe-Debug.log and is rotated to \c WinAlign.exe-Debug1.log once it
 * exceeds eight megabytes. Switching on starts the background writer thread;
 * switching off writes out everything still queued and ends the thread.
 *
 * \param enabled \c true also writes to the file.
 */
void SetFileLogging(bool enabled);

/**
 * \brief Gives the calling thread a name for the thread column ("1234 (UI)").
 *
 * Uses \c SetThreadDescription where available, so debuggers show the name as
 * well. Call it before the thread's first log statement: the column is built
 * once per thread.
 *
 * \param name Short name of the thread.
 */
void NameCurrentThread(const wchar_t* name);

/**
 * \brief Flushes the queued lines and stops the background writer.
 *
 * Call once at the end of the program, after the last log statement that
 * should still reach the file. Lines logged afterwards only go to the
 * debugger output. Safe to call when file logging was never on.
 */
void Shutdown();

/// \return Full path of the log file (empty if \c %APPDATA% is unavailable).
std::wstring FilePath();

/**
 * \brief Opens the log file for reading.
 *
 * Prefers "LogViewer" (found on the PATH with \c where.exe, which reads the
 * PATH afresh from the registry), then LogViewPlus, which understands the
 * tab separated columns; falls back to Excel and finally to whatever is
 * associated with \c .log.
 *
 * \param owner Owner window for any shell UI.
 * \return \c true when a program was started. \c false also when there is no
 *         log file yet - check \ref FilePath first to tell the cases apart.
 */
bool OpenLog(HWND owner);

/**
 * \brief Opens the log folder in Explorer, with the log file selected.
 * \param owner Owner window for any shell UI.
 * \return \c true when Explorer was started.
 */
bool OpenLogFolder(HWND owner);

/**
 * \brief A foreign window as the log shows it: detail text plus process.
 *
 * Passed as the detail of a log statement, \c text goes into the Detail
 * column and \c process into the Prozess column, so that column names the
 * program the operation acted on.
 */
struct WindowDescription {
    std::wstring text;     ///< "'Untitled - Notepad' [Notepad]" - title and class.
    std::wstring process;  ///< "7744 (notepad)" - pid and program of the window.
};

/**
 * \brief Describes a foreign window for the detail and process columns.
 *
 * Title and class are what identify a window when reading a log; the
 * process (pid and program, "7744 (notepad)") goes into its own column,
 * where LogViewer can filter and sort by it.
 *
 * \param window Window to describe (may be invalid).
 * \return Description; pass it as the detail of a \c WRITE_*_LOG statement.
 */
WindowDescription Describe(HWND window);

/**
 * \brief Stopwatch for the duration overloads.
 *
 * Uses the performance counter, so short operations such as the caption probe
 * are measured accurately rather than in 16 ms ticks.
 */
class Stopwatch {
public:
    /// Starts the measurement.
    Stopwatch();

    /// \return Milliseconds since construction, rounded to the nearest integer.
    int ElapsedMs() const;

private:
    LONGLONG start_ = 0;  ///< Performance counter at construction.
};

/**
 * \brief Carries the call site and formats the final line.
 *
 * One instance is created per log statement by the \c WRITE_*_LOG macros.
 * Function and file come from the preprocessor as narrow literals and are only
 * widened when a line is actually written.
 */
struct Writer {
    const wchar_t* level;     ///< DEBUG, INFO, WARNING or ERROR - names log viewers recognise.
    const char*    function;  ///< \c __FUNCTION__ of the call site.
    const char*    file;      ///< \c __FILE__ of the call site.
    int            line;      ///< \c __LINE__ of the call site.

    /**
     * \brief Logs a message.
     * \param msg Message text.
     */
    void operator()(std::wstring_view msg) const;

    /**
     * \brief Logs a message with a measured duration.
     * \param msg        Message text.
     * \param durationMs Duration in milliseconds.
     */
    void operator()(std::wstring_view msg, int durationMs) const;

    /**
     * \brief Logs a message with additional detail.
     * \param msg    Message text.
     * \param detail Detail column, e.g. a window title or an error text.
     */
    void operator()(std::wstring_view msg, std::wstring_view detail) const;

    /**
     * \brief Logs a message with detail and duration.
     * \param msg        Message text.
     * \param detail     Detail column.
     * \param durationMs Duration in milliseconds.
     */
    void operator()(std::wstring_view msg, std::wstring_view detail, int durationMs) const;

    /**
     * \brief Logs an operation on a foreign window.
     *
     * The Prozess column names the window's process instead of WinAlign.
     *
     * \param msg    Message text.
     * \param window The window, from \ref walign::log::Describe.
     */
    void operator()(std::wstring_view msg, const WindowDescription& window) const;

    /**
     * \brief Logs an operation on a foreign window, with duration.
     * \param msg        Message text.
     * \param window     The window, from \ref walign::log::Describe.
     * \param durationMs Duration in milliseconds.
     */
    void operator()(std::wstring_view msg, const WindowDescription& window, int durationMs) const;
};

/**
 * \brief Accepts any arguments and does nothing.
 *
 * Used only inside the discarded branch of the disabled macros, so that the
 * arguments still count as used and keep compiling.
 *
 * \param args Arguments of the log statement; ignored.
 */
template <class... Args>
inline void Discard(const Args&... args) { (void)sizeof...(args); }

}  // namespace walign::log

// ---------------------------------------------------------------------------
// The macros themselves
// ---------------------------------------------------------------------------
#if defined(_DEBUG) || defined(_RELEASE_WITH_DEBUG_LOG)

/// Logs at level DEBUG; call it like a function, see \ref walign::log::Writer.
#define WRITE_DEBUG_LOG   ::walign::log::Writer{L"DEBUG",   __FUNCTION__, __FILE__, __LINE__}
/// Logs at level INFO; call it like a function, see \ref walign::log::Writer.
#define WRITE_INFO_LOG    ::walign::log::Writer{L"INFO",    __FUNCTION__, __FILE__, __LINE__}
/// Logs at level WARNING; call it like a function, see \ref walign::log::Writer.
#define WRITE_WARNING_LOG ::walign::log::Writer{L"WARNING", __FUNCTION__, __FILE__, __LINE__}
/// Logs at level ERROR; call it like a function, see \ref walign::log::Writer.
#define WRITE_ERROR_LOG   ::walign::log::Writer{L"ERROR",   __FUNCTION__, __FILE__, __LINE__}

#else

// Variadic, so every overload (message, +detail, +duration) still compiles.
// "if constexpr (false)" discards the statement: nothing is evaluated at run
// time, yet the arguments are still type-checked and count as used - no
// "unreferenced local variable" warnings, and the logging code cannot rot.
/// Discards a log statement without evaluating its arguments.
#define WALIGN_LOG_DISCARD(...)                                   \
    do {                                                        \
        if constexpr (false) {                                  \
            ::walign::log::Discard(__VA_ARGS__);                  \
        }                                                       \
    } while (false)

/// Disabled counterpart of the DEBUG macro.
#define WRITE_DEBUG_LOG(...)   WALIGN_LOG_DISCARD(__VA_ARGS__)
/// Disabled counterpart of the INFO macro.
#define WRITE_INFO_LOG(...)    WALIGN_LOG_DISCARD(__VA_ARGS__)
/// Disabled counterpart of the WARNING macro.
#define WRITE_WARNING_LOG(...) WALIGN_LOG_DISCARD(__VA_ARGS__)
/// Disabled counterpart of the ERROR macro.
#define WRITE_ERROR_LOG(...)   WALIGN_LOG_DISCARD(__VA_ARGS__)

#endif  // _DEBUG || _RELEASE_WITH_DEBUG_LOG
