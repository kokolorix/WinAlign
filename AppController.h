/**
 * \file AppController.h
 * \ingroup app
 * \brief Control window, tray icon and configuration handling.
 */
#pragma once

#include "Common.h"
#include "ConfigWatcher.h"
#include "GuideOverlay.h"
#include "MoveWatcher.h"

namespace walign {

/**
 * \brief Owns the invisible control window and everything attached to it.
 *
 * The tray icon, its menu, the configuration watcher and the settings window
 * all report to this one window, so every reaction runs on the UI thread.
 */
class AppController {
public:
    /// \return The process-wide instance.
    static AppController& Instance();

    /**
     * \brief Creates the control window, loads the configuration and adds the tray icon.
     * \param instance Module instance.
     * \return \c false if the control window could not be created.
     */
    bool Init(HINSTANCE instance);

    /// Stops the watcher, removes the tray icon and destroys the window.
    void Shutdown();

    /**
     * \brief Runs the message loop until the program is ended.
     * \return Process exit code.
     */
    int RunMessageLoop();

    /// Opens the settings window as soon as the message loop runs.
    void ShowSettings();

    /**
     * \brief Asks an instance that is already running to open its settings window.
     * \return \c false if no running instance was found.
     */
    static bool ShowSettingsOfRunningInstance();

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    bool HandleCommand(UINT command);

    void AddTrayIcon();
    void RemoveTrayIcon();
    void ShowTrayMenu();

    /**
     * \brief Shows a balloon at the tray icon.
     * \param title Title line.
     * \param text  Body.
     * \param error \c true shows the error symbol.
     */
    void ShowTrayBalloon(const wchar_t* title, const std::wstring& text, bool error) const;

    /// Announces a newer release; a click on the balloon opens the update dialog.
    void ShowUpdateBalloon();

    /**
     * \brief Reloads the configuration and applies it.
     * \param quiet \c true reports success in the log only, not as a balloon.
     */
    void ReloadConfig(bool quiet);

    /// Puts the loaded configuration into effect.
    void ApplyConfig();

    /**
     * \brief Pauses or resumes WinAlign, as the "Paused" entry of the tray menu does.
     *
     * Paused, the movement hook is removed: no guides, no snapping, and
     * nothing is watched until it is resumed. The state is not saved; every
     * start begins unpaused, as in MinFlyout.
     * \param paused \c true pauses.
     */
    void SetPaused(bool paused);

    /// Switches \c edges.acrossMonitors in the file, as the tray menu entry does.
    void ToggleAcrossMonitors();

    void BeginMove(HWND window);
    void EndMove(bool snap);

    void OpenLogFile();

    /// Copies the configuration file to the settings share, see SettingsBackup.h.
    void BackupConfiguration();

    /// Opens the settings share and the local configuration folder in Beyond Compare.
    void CompareConfiguration();
    void ShowAbout();

    HINSTANCE     instance_ = nullptr;
    HWND          hwnd_ = nullptr;          ///< The control window.
    HICON         appIcon_ = nullptr;       ///< Large icon.
    HICON         trayIcon_ = nullptr;      ///< Small icon for the notification area.
    UINT          taskbarCreatedMsg_ = 0;   ///< Broadcast of a restarted Explorer.
    ULONGLONG     quietReloadUntil_ = 0;    ///< Until then a file change is our own echo.
    bool          paused_ = false;          ///< Guides and snapping paused from the tray menu.
    mutable bool  updateBalloon_ = false;   ///< The balloon showing is the one of ShowUpdateBalloon.
    ConfigWatcher watcher_;                 ///< Reports saves of the configuration file.
    MoveWatcher   mover_;                   ///< Reports window movements.
    GuideOverlay  guides_;                  ///< Draws the guides.
};

}  // namespace walign
