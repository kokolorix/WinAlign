/**
 * \file AppController.cpp
 * \ingroup app
 * \brief Implementation of \ref walign::AppController.
 */
#include "pch.h"

#include "AppController.h"

#include <shellapi.h>

#include "AboutDialog.h"
#include "Calibration.h"
#include "Config.h"
#include "GuideLineEditor.h"
#include "DarkMode.h"
#include "Log.h"
#include "Resource.h"
#include "SettingsBackup.h"
#include "SettingsWindow.h"
#include "Updater.h"

namespace walign {
namespace {

/// Window class of the control window.
constexpr const wchar_t* kClassName = L"WinAlignController";

/// ID of the tray icon.
constexpr UINT kTrayId = 0;

/// Timer that notices a movement whose end was never reported.
constexpr UINT_PTR kTimerMoveAlive = 1;

/// How long after a change from the settings window the watcher's report counts as its echo.
constexpr ULONGLONG kQuietReloadMs = 2000;

/// Registered message with which a second instance asks for the settings window.
UINT ShowSettingsMessage() {
    static const UINT msg = ::RegisterWindowMessageW(L"WinAlign.ShowSettings");
    return msg;
}

}  // namespace

AppController& AppController::Instance() {
    static AppController instance;
    return instance;
}

bool AppController::Init(HINSTANCE instance) {
    instance_ = instance;

    // LoadImage selects the variant that belongs to the requested size from the .ico.
    appIcon_ = static_cast<HICON>(::LoadImageW(
        instance, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
        ::GetSystemMetrics(SM_CXICON), ::GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    trayIcon_ = static_cast<HICON>(::LoadImageW(
        instance, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
        ::GetSystemMetrics(SM_CXSMICON), ::GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &AppController::WndProc;
    wc.hInstance = instance;
    wc.lpszClassName = kClassName;
    wc.hIcon = appIcon_;
    wc.hIconSm = trayIcon_;
    if (!::RegisterClassExW(&wc)) {
        WRITE_ERROR_LOG(L"RegisterClassEx failed", log::dformat(L"error {}", ::GetLastError()));
        return false;
    }

    hwnd_ = ::CreateWindowExW(WS_EX_TOOLWINDOW, kClassName, L"WinAlign", WS_POPUP, 0, 0, 0, 0,
                              nullptr, nullptr, instance, this);
    if (!hwnd_) {
        WRITE_ERROR_LOG(L"CreateWindowEx failed", log::dformat(L"error {}", ::GetLastError()));
        return false;
    }

    // hwnd_ owns the tray menu, so it is the window uxtheme has to see as
    // dark-capable. See DarkMode.h.
    darkmode::Init(hwnd_);

    // Without this the icon is lost for good the first time explorer.exe
    // restarts. The filter matters when we run elevated: UIPI would otherwise
    // drop the broadcast from the medium-integrity Explorer.
    taskbarCreatedMsg_ = ::RegisterWindowMessageW(L"TaskbarCreated");
    if (taskbarCreatedMsg_ != 0) {
        ::ChangeWindowMessageFilterEx(hwnd_, taskbarCreatedMsg_, MSGFLT_ALLOW, nullptr);
    } else {
        WRITE_WARNING_LOG(L"TaskbarCreated could not be registered, the tray icon "
                          L"will not survive an Explorer restart",
                          log::dformat(L"error {}", ::GetLastError()));
    }

    // A second instance started with /settings asks for the settings window.
    // Let it through even when we run elevated and it does not - this message
    // only, not WM_COMMAND, which could end the program.
    if (ShowSettingsMessage() != 0) {
        ::ChangeWindowMessageFilterEx(hwnd_, ShowSettingsMessage(), MSGFLT_ALLOW, nullptr);
    }

    if (!guides_.Create(instance)) {
        WRITE_WARNING_LOG(L"Guide window could not be created",
                          log::dformat(L"error {}", ::GetLastError()));
    }

    ConfigStore::Instance().Reload();  // creates the template on first run
    ApplyConfig();
    AddTrayIcon();

    // Is the settings share there, is Beyond Compare installed? Asked on a
    // worker, so the tray menu has an answer without ever waiting for one.
    RefreshBackupStatus();

    const Config& config = ConfigStore::Instance().current();
    if (config.hasError()) {
        WRITE_WARNING_LOG(L"Configuration not usable, running on defaults", config.error);
        ShowTrayBalloon(L"Configuration error", config.error, true);
    } else {
        WRITE_INFO_LOG(L"Configuration loaded", config.path);
        if (updater::JustUpdated()) {
            ShowTrayBalloon(L"WinAlign updated", std::wstring(L"Now running version ") + VersionString() + L".",
                            false);
        }
    }

    // Asks GitHub for a newer release, see Updater.h. Found in the background,
    // it is announced with a balloon; a click on it opens the update dialog.
    updater::Host host;
    host.owner = hwnd_;
    host.found = [this] { ShowUpdateBalloon(); };
    host.exit = [this] { ::PostMessageW(hwnd_, WM_COMMAND, kCmdExit, 0); };
    updater::Start(std::move(host), config.checkForUpdates);

    WRITE_INFO_LOG(log::dformat(L"WinAlign {} started, {}, build {}", VersionString(),
                                CommitDescription(), BuildStamp()),
                   log::dformat(L"pid {}", ::GetCurrentProcessId()));
    return true;
}

void AppController::Shutdown() {
    WRITE_INFO_LOG(L"Shutting down");
    updater::Stop();
    watcher_.Stop();
    mover_.Stop();
    guides_.Destroy();
    RemoveTrayIcon();
    if (hwnd_) { ::DestroyWindow(hwnd_); hwnd_ = nullptr; }

    // Icons loaded with LoadImage belong to us (no LR_SHARED).
    if (trayIcon_) { ::DestroyIcon(trayIcon_); trayIcon_ = nullptr; }
    if (appIcon_)  { ::DestroyIcon(appIcon_);  appIcon_ = nullptr; }
}

void AppController::ShowSettings() {
    if (hwnd_) ::PostMessageW(hwnd_, WM_COMMAND, kCmdSettings, 0);
}

bool AppController::ShowSettingsOfRunningInstance() {
    const HWND other = ::FindWindowW(kClassName, nullptr);
    if (!other || ShowSettingsMessage() == 0) return false;
    // Only the foreground process may hand the foreground on; that is us,
    // just started from the command line or a shortcut.
    DWORD pid = 0;
    ::GetWindowThreadProcessId(other, &pid);
    if (pid) ::AllowSetForegroundWindow(pid);
    return ::PostMessageW(other, ShowSettingsMessage(), 0, 0) != FALSE;
}

int AppController::RunMessageLoop() {
    MSG msg;
    while (::GetMessageW(&msg, nullptr, 0, 0) > 0) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

// --- Configuration ---------------------------------------------------------

void AppController::ApplyConfig() {
    const Config& config = ConfigStore::Instance().current();
    log::SetFileLogging(config.logToFile);
    darkmode::SetMode(config.theme);
    updater::SetAutomatic(config.checkForUpdates);

    if (paused_ || (!config.showGuides && !config.showAlignment && !config.snap)) {
        EndMove(false);
        mover_.Stop();
    } else if (!mover_.Start(hwnd_)) {
        WRITE_WARNING_LOG(L"Window movements cannot be watched, no guides and no snapping",
                          log::dformat(L"error {}", ::GetLastError()));
    }

    if (!config.watchConfig) {
        watcher_.Stop();
        return;
    }
    // config.path is empty only when %APPDATA% could not be resolved - then
    // there is nothing to watch and the error is already in Config::error.
    if (!watcher_.watching() && !config.path.empty() && !watcher_.Start(hwnd_, config.path)) {
        WRITE_WARNING_LOG(L"Configuration file is not being watched, "
                          L"use the tray menu to reload", config.path);
    }
}

void AppController::ReloadConfig(bool quiet) {
    const bool ok = ConfigStore::Instance().Reload();
    ApplyConfig();

    const Config& config = ConfigStore::Instance().current();
    if (!ok) {
        ShowTrayBalloon(L"Configuration error", config.error, true);
        WRITE_WARNING_LOG(L"Configuration reload failed", config.error);
    } else {
        if (!quiet) ShowTrayBalloon(L"WinAlign", L"Configuration reloaded.", false);
        WRITE_INFO_LOG(L"Configuration reloaded", config.path);
    }
    SettingsWindowConfigReloaded();
}

void AppController::SetPaused(bool paused) {
    if (paused == paused_) return;
    paused_ = paused;
    // ApplyConfig removes the movement hook while paused and puts it back
    // afterwards, as far as the configuration wants it at all.
    ApplyConfig();
    AddTrayIcon();  // the tooltip says whether we are paused
    WRITE_INFO_LOG(paused_ ? L"Paused" : L"Resumed");
}

void AppController::ToggleAcrossMonitors() {
    const bool on = !ConfigStore::Instance().current().acrossMonitors;
    std::wstring error;
    if (!ConfigStore::Instance().Write({{{L"edges", L"acrossMonitors"}, on ? L"true" : L"false"}},
                                       &error)) {
        ShowTrayBalloon(L"Setting not saved", error, true);
        WRITE_WARNING_LOG(L"Edges across all monitors could not be saved", error);
        return;
    }
    // As after a change from the settings window: reload now, the echo stays quiet.
    quietReloadUntil_ = ::GetTickCount64() + kQuietReloadMs;
    ReloadConfig(/*quiet=*/true);
    WRITE_INFO_LOG(on ? L"Edges across all monitors on" : L"Edges across all monitors off");
}

// --- Guides ----------------------------------------------------------------

void AppController::BeginMove(HWND window) {
    WRITE_DEBUG_LOG(L"Window movement started", log::Describe(window));
    const Config& config = ConfigStore::Instance().current();
    GuideOptions options;
    options.crosshair = config.showGuides;
    options.align = config.showAlignment;
    options.snap = config.snap;
    options.crosshairLook = config.crosshair;
    options.edgeLook = config.edges;
    options.labels = config.labels;
    options.percent = config.percent;
    options.toleranceDip = config.toleranceDip;
    options.acrossMonitors = config.acrossMonitors;
    options.calibrations = config.monitors;
    options.lines = config.lines;
    options.showLines = config.showLines;
    options.lineLook = config.lineLook;
    guides_.Begin(window, options);
    ::SetTimer(hwnd_, kTimerMoveAlive, 250, nullptr);
}

void AppController::EndMove(bool snap) {
    ::KillTimer(hwnd_, kTimerMoveAlive);
    if (!guides_.target()) return;
    WRITE_DEBUG_LOG(L"Window movement ended", log::Describe(guides_.target()));
    if (snap) guides_.Snap();
    guides_.End();
}

// --- Tray icon -------------------------------------------------------------

void AppController::AddTrayIcon() {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayId;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_WALIGN_TRAY;
    nid.hIcon = trayIcon_ ? trayIcon_ : ::LoadIconW(nullptr, IDI_APPLICATION);
    // The build stamp answers "am I running what I just built?" at a glance.
    std::wstring tip = std::wstring(L"WinAlign ") + VersionString() + L"  (" + BuildStamp() + L")";
    tip += paused_ ? L"\nPaused" : L"\nDouble click opens the settings";
    ::lstrcpynW(nid.szTip, tip.c_str(), ARRAYSIZE(nid.szTip));

    // NIM_ADD fails if the icon still exists (TaskbarCreated after a DPI
    // change can leave it in place) - then refresh it instead.
    if (!::Shell_NotifyIconW(NIM_ADD, &nid) && !::Shell_NotifyIconW(NIM_MODIFY, &nid)) {
        WRITE_WARNING_LOG(L"Tray icon could not be added",
                          log::dformat(L"error {}", ::GetLastError()));
    }
}

void AppController::RemoveTrayIcon() {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayId;
    ::Shell_NotifyIconW(NIM_DELETE, &nid);
}

void AppController::ShowTrayBalloon(const wchar_t* title, const std::wstring& text,
                                    bool error) const {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayId;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = error ? NIIF_ERROR : NIIF_INFO;
    updateBalloon_ = false;  // a click on this one opens nothing
    ::lstrcpynW(nid.szInfoTitle, title, ARRAYSIZE(nid.szInfoTitle));
    ::lstrcpynW(nid.szInfo, text.c_str(), ARRAYSIZE(nid.szInfo));
    ::Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void AppController::ShowUpdateBalloon() {
    ShowTrayBalloon(L"WinAlign update",
                    L"Version " + updater::AvailableVersion() + L" is available. Click here to install it.",
                    false);
    updateBalloon_ = true;
}

void AppController::ShowTrayMenu() {
    HMENU menu = ::CreatePopupMenu();
    if (!menu) return;

    ::AppendMenuW(menu, MF_STRING | (paused_ ? MF_CHECKED : 0), kCmdPause, L"Paused");
    const Config& config = ConfigStore::Instance().current();
    ::AppendMenuW(menu, MF_STRING | (config.acrossMonitors ? MF_CHECKED : 0) |
                            (config.showAlignment || config.snap ? 0 : MF_GRAYED),
                  kCmdAcrossMonitors, L"Edges across all monitors");
    ::AppendMenuW(menu, MF_STRING | (::GetSystemMetrics(SM_CMONITORS) > 1 ? 0 : MF_GRAYED),
                  kCmdCalibrate, L"Calibrate monitors...");
    ::AppendMenuW(menu, MF_STRING, kCmdEditLines, L"Edit guide lines...");
    ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(menu, MF_STRING, kCmdSettings, L"Settings...");
    ::AppendMenuW(menu, MF_STRING, kCmdOpenConfig, L"Open configuration");
    ::AppendMenuW(menu, MF_STRING, kCmdReloadConfig, L"Reload configuration");

    // Only where they can work. The answer comes from the last probe and is
    // never asked for here - the share is a network drive, and a menu that
    // waits for one to answer is a menu that hangs. See SettingsBackup.h.
    const BackupAvailability backup = BackupStatus();
    if (backup.folder) {
        ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

        const std::wstring file = BackupFileName();
        std::wstring label = L"Back up configuration";
        if (!file.empty()) label += L" as " + file;
        ::AppendMenuW(menu, MF_STRING, kCmdBackupConfig, label.c_str());

        if (backup.comparer) {
            ::AppendMenuW(menu, MF_STRING, kCmdCompareConfig,
                          L"Compare with the backup in Beyond Compare");
        }
    }

    ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(menu, MF_STRING, kCmdOpenLog, L"Open log");
    ::AppendMenuW(menu, MF_STRING, kCmdOpenLogFolder, L"Open log folder");
    ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    const std::wstring update = updater::UpdateAvailable()
                                    ? L"Update to " + updater::AvailableVersion() + L"..."
                                    : std::wstring(L"Check for updates...");
    ::AppendMenuW(menu, MF_STRING, kCmdUpdates, update.c_str());
    ::AppendMenuW(menu, MF_STRING, kCmdAbout, L"About WinAlign...");
    ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(menu, MF_STRING, kCmdExit, L"Exit");

    // Drawn in bold, and it is what a double click on the icon triggers.
    ::SetMenuDefaultItem(menu, kCmdSettings, FALSE);

    POINT pt{};
    ::GetCursorPos(&pt);
    ::SetForegroundWindow(hwnd_);  // so that the menu closes correctly
    ::TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd_, nullptr);
    ::PostMessageW(hwnd_, WM_NULL, 0, 0);
    ::DestroyMenu(menu);

    // For the next time the menu is opened. A share mounted while the
    // application runs therefore shows up on the second open rather than
    // needing a restart, and nobody waits for the drive to answer.
    RefreshBackupStatus();
}

// --- Commands --------------------------------------------------------------

void AppController::OpenLogFile() {
    const std::wstring path = log::FilePath();
    if (path.empty() || ::GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        ShowTrayBalloon(L"No log file yet",
                        L"Turn on \"Write the log to a file\" in the settings.", false);
        return;
    }
    WRITE_DEBUG_LOG(L"Open log", path);
    if (!log::OpenLog(hwnd_)) {
        ShowTrayBalloon(L"WinAlign", L"The log file could not be opened.", true);
    }
}

void AppController::BackupConfiguration() {
    std::wstring target;
    std::wstring error;
    if (SaveConfigurationBackup(target, error)) {
        ShowTrayBalloon(L"Configuration backed up", target, false);
    } else {
        ShowTrayBalloon(L"Backup failed", error, true);
    }
}

void AppController::CompareConfiguration() {
    std::wstring error;
    if (!CompareConfigurationFolders(error)) {
        ShowTrayBalloon(L"Comparison failed", error, true);
    }
}

void AppController::ShowAbout() {
    const std::vector<ShortcutRow> rows = {
        {L"Tray icon", L"Double click", L"Open the settings"},
        {L"Tray icon", L"Right click", L"Menu"},
        {L"Settings window", L"Tab, Shift+Tab", L"Next or previous control"},
        {L"Settings window", L"Up, Down", L"Change the page or the control"},
        {L"Settings window", L"Space, Enter", L"Switch or press"},
        {L"Settings window", L"Esc", L"Close"},
    };
    ShowAboutDialog(instance_, hwnd_, rows);
}

bool AppController::HandleCommand(UINT command) {
    switch (command) {
    case kCmdPause:        SetPaused(!paused_); return true;
    case kCmdAcrossMonitors: ToggleAcrossMonitors(); return true;
    case kCmdCalibrate:
        if (!ShowCalibration(instance_, hwnd_)) {
            ShowTrayBalloon(L"WinAlign", L"There is no monitor beside the primary one to calibrate.", false);
        }
        return true;
    case kCmdEditLines:
        if (!ShowGuideLineEditor(instance_, hwnd_)) {
            ShowTrayBalloon(L"WinAlign", L"The guide line editor could not be opened.", true);
        }
        return true;
    case kCmdSettings:     ShowSettingsWindow(instance_, hwnd_); return true;
    case kCmdOpenConfig:   ConfigStore::Instance().OpenInEditor(); return true;
    case kCmdReloadConfig: ReloadConfig(/*quiet=*/false); return true;
    case kCmdOpenLog:      OpenLogFile(); return true;
    case kCmdOpenLogFolder:
        if (!log::OpenLogFolder(hwnd_)) {
            ShowTrayBalloon(L"WinAlign", L"The log folder could not be opened.", true);
        }
        return true;
    case kCmdBackupConfig: BackupConfiguration(); return true;
    case kCmdCompareConfig: CompareConfiguration(); return true;
    case kCmdAbout:        ShowAbout(); return true;
    case kCmdUpdates:      updater::ShowDialog(instance_, hwnd_); return true;
    case kCmdExit:         ::PostQuitMessage(0); return true;
    default:               return false;
    }
}

// --- Window procedure ------------------------------------------------------

LRESULT CALLBACK AppController::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    auto* self = reinterpret_cast<AppController*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return ::DefWindowProcW(hwnd, msg, wParam, lParam);
    if (msg == WM_NCCREATE) self->hwnd_ = hwnd;
    return self->HandleMessage(msg, wParam, lParam);
}

LRESULT AppController::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    // Registered message, so not a case label. Explorer broadcasts it whenever
    // the taskbar is (re)created; every notification icon is gone at that
    // point and has to be added again by its owner.
    if (taskbarCreatedMsg_ != 0 && msg == taskbarCreatedMsg_) {
        WRITE_INFO_LOG(L"Taskbar recreated, adding the tray icon again");
        AddTrayIcon();
        return 0;
    }
    if (ShowSettingsMessage() != 0 && msg == ShowSettingsMessage()) {
        WRITE_DEBUG_LOG(L"Settings window requested by another instance");
        HandleCommand(kCmdSettings);
        return 0;
    }

    switch (msg) {
    case WM_WALIGN_CONFIG:
        // Shortly after a change from the settings window this is the echo of
        // that change, already reloaded below.
        ReloadConfig(::GetTickCount64() < quietReloadUntil_);
        return 0;

    case WM_WALIGN_SETTINGS:
        // The settings window wrote the file. Reload now rather than waiting
        // for the watcher, which may be switched off; its echo stays quiet.
        quietReloadUntil_ = ::GetTickCount64() + kQuietReloadMs;
        ReloadConfig(/*quiet=*/true);
        return 0;

    case WM_WALIGN_MOVESTART:
        BeginMove(reinterpret_cast<HWND>(lParam));
        return 0;

    case WM_WALIGN_MOVE:
        mover_.AckMove();
        guides_.Update();
        return 0;

    case WM_WALIGN_MOVEEND:
        if (reinterpret_cast<HWND>(lParam) == guides_.target()) EndMove(true);
        return 0;

    case WM_TIMER:
        if (wParam == kTimerMoveAlive && !MoveWatcher::IsMoving(guides_.target())) EndMove(true);
        return 0;

    case WM_WALIGN_TRAY: {
        const UINT event = static_cast<UINT>(LOWORD(lParam));
        if (event == WM_RBUTTONUP || event == WM_CONTEXTMENU) {
            ShowTrayMenu();
        } else if (event == WM_LBUTTONDBLCLK) {
            HandleCommand(kCmdSettings);
        } else if (event == NIN_BALLOONUSERCLICK) {
            if (updateBalloon_) HandleCommand(kCmdUpdates);
            updateBalloon_ = false;
        } else if (event == NIN_BALLOONTIMEOUT) {
            updateBalloon_ = false;
        }
        return 0;
    }

    case WM_COMMAND:
        if (HandleCommand(LOWORD(wParam))) return 0;
        break;

    case WM_SETTINGCHANGE:
        // Light/dark app mode switched: drop the cached menu theme.
        darkmode::OnSettingChange(lParam);
        break;

    case WM_DESTROY:
        ::PostQuitMessage(0);
        return 0;

    default:
        break;
    }
    return ::DefWindowProcW(hwnd_, msg, wParam, lParam);
}

}  // namespace walign
