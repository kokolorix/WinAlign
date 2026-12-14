/**
 * \file WinAlign.cpp
 * \ingroup app
 * \brief Entry point: single instance and message loop.
 */
#include "pch.h"

#include "AppController.h"
#include "Log.h"

/**
 * \brief Application entry point.
 *
 * Uses a named mutex to make sure only a single instance runs, and hands off
 * to \ref walign::AppController. DPI awareness comes from WinAlign.manifest.
 *
 * \param instance Module instance.
 *
 * The previous instance, command line and show state are not used.
 *
 * \return Process exit code.
 */
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    walign::log::NameCurrentThread(L"UI");

    HANDLE single = ::CreateMutexW(nullptr, TRUE, L"Local\\WinAlign.SingleInstance");
    if (!single || ::GetLastError() == ERROR_ALREADY_EXISTS) {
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

    const int result = app.RunMessageLoop();
    app.Shutdown();
    WRITE_INFO_LOG(walign::log::dformat(L"Exit code {}", result));
    walign::log::Shutdown();  // the file is written by a background thread: flush it
    ::ReleaseMutex(single);
    ::CloseHandle(single);
    return result;
}
