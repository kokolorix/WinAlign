/**
 * \file WinAlign.cpp
 * \ingroup app
 * \brief Entry point: single instance and message loop.
 */
#include "pch.h"

#include <shellapi.h>

#include "AppController.h"
#include "Log.h"
#include "Updater.h"

namespace {

/**
 * \brief Looks for the switch that opens the settings window.
 *
 * Accepted as \c /settings, \c -settings or \c --settings, in any case.
 *
 * \return \c true if the command line holds it.
 */
bool HasSettingsSwitch() {
    int count = 0;
    LPWSTR* args = ::CommandLineToArgvW(::GetCommandLineW(), &count);
    if (!args) return false;
    bool found = false;
    for (int i = 1; i < count && !found; ++i) {
        const wchar_t* a = args[i];
        if (*a == L'/' || *a == L'-') ++a;
        if (*a == L'-' && args[i][0] == L'-') ++a;
        found = ::lstrcmpiW(a, L"settings") == 0;
    }
    ::LocalFree(args);
    return found;
}

}  // namespace

/**
 * \brief Application entry point.
 *
 * Uses a named mutex to make sure only a single instance runs, and hands off
 * to \ref walign::AppController. DPI awareness comes from WinAlign.manifest.
 *
 * \param instance Module instance.
 *
 * With \c --updated \<pid\> (see Updater.h) it first waits for the process
 * it replaces to end.
 *
 * With \c /settings on the command line the settings window opens at start, or,
 * if WinAlign is already running, in the running instance.
 *
 * The previous instance and show state are not used.
 *
 * \return Process exit code.
 */
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    walign::log::NameCurrentThread(L"UI");
    // Started by an update: wait until the old process has ended and released the mutex.
    walign::updater::HandleStartup();
    const bool settings = HasSettingsSwitch();

    HANDLE single = ::CreateMutexW(nullptr, TRUE, L"Local\\WinAlign.SingleInstance");
    if (!single || ::GetLastError() == ERROR_ALREADY_EXISTS) {
        if (settings && walign::AppController::ShowSettingsOfRunningInstance()) {
            WRITE_INFO_LOG(L"Second instance handed /settings to the running one");
            if (single) ::CloseHandle(single);
            return 0;
        }
        WRITE_WARNING_LOG(L"Second instance rejected");
        ::MessageBoxW(nullptr, L"WinAlign is already running.", L"WinAlign",
                      MB_ICONINFORMATION | MB_OK);
        if (single) ::CloseHandle(single);
        return 0;
    }

    walign::AppController& app = walign::AppController::Instance();
    if (!app.Init(instance)) {
        WRITE_ERROR_LOG(L"Initialization failed, exiting");
        app.Shutdown();
        walign::log::Shutdown();
        ::MessageBoxW(nullptr, L"Initialization failed.", L"WinAlign", MB_ICONERROR | MB_OK);
        return 1;
    }

    if (settings) app.ShowSettings();
    const int result = app.RunMessageLoop();
    app.Shutdown();
    WRITE_INFO_LOG(walign::log::dformat(L"Exit code {}", result));
    walign::log::Shutdown();  // the file is written by a background thread: flush it
    ::ReleaseMutex(single);
    ::CloseHandle(single);
    return result;
}
