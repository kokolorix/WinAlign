/**
 * \file MoveWatcher.cpp
 * \ingroup guides
 * \brief Implementation of \ref walign::MoveWatcher.
 */
#include "pch.h"

#include "MoveWatcher.h"

#include "Log.h"

namespace walign {

MoveWatcher* MoveWatcher::instance_ = nullptr;

MoveWatcher::~MoveWatcher() {
    Stop();
}

bool MoveWatcher::Start(HWND owner) {
    if (moveHook_) return true;

    owner_ = owner;
    instance_ = this;
    moveHook_ = ::SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZEEND, nullptr,
                                  &MoveWatcher::EventProc, 0, 0, WINEVENT_OUTOFCONTEXT);
    if (!moveHook_) {
        instance_ = nullptr;
        return false;
    }
    WRITE_INFO_LOG(L"Watching window movements");
    return true;
}

void MoveWatcher::Stop() {
    UnhookLocation();
    if (!moveHook_) return;
    ::UnhookWinEvent(moveHook_);
    moveHook_ = nullptr;
    instance_ = nullptr;
    WRITE_INFO_LOG(L"Window movements are no longer watched");
}

void MoveWatcher::UnhookLocation() {
    if (locationHook_) ::UnhookWinEvent(locationHook_);
    locationHook_ = nullptr;
    window_ = nullptr;
    movePending_ = false;
}

bool MoveWatcher::IsMoving(HWND window) {
    GUITHREADINFO info{};
    info.cbSize = sizeof(info);
    const DWORD thread = ::GetWindowThreadProcessId(window, nullptr);
    return thread != 0 && ::GetGUIThreadInfo(thread, &info) &&
           (info.flags & GUI_INMOVESIZE) != 0;
}

void CALLBACK MoveWatcher::EventProc(HWINEVENTHOOK, DWORD event, HWND window, LONG object,
                                     LONG child, DWORD, DWORD) {
    if (instance_ && window && object == OBJID_WINDOW && child == CHILDID_SELF) {
        instance_->OnEvent(event, window);
    }
}

void MoveWatcher::OnEvent(DWORD event, HWND window) {
    switch (event) {
    case EVENT_SYSTEM_MOVESIZESTART: {
        // Child windows (MDI, docking panes) are moved inside their parent.
        if (::GetAncestor(window, GA_ROOT) != window) return;
        UnhookLocation();

        DWORD process = 0;
        const DWORD thread = ::GetWindowThreadProcessId(window, &process);
        window_ = window;
        locationHook_ = ::SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE,
                                          nullptr, &MoveWatcher::EventProc, process, thread,
                                          WINEVENT_OUTOFCONTEXT);
        if (!locationHook_) {
            WRITE_WARNING_LOG(L"Movement cannot be followed", log::Describe(window));
        }
        ::PostMessageW(owner_, WM_WALIGN_MOVESTART, 0, reinterpret_cast<LPARAM>(window));
        break;
    }
    case EVENT_OBJECT_LOCATIONCHANGE:
        if (window == window_ && !movePending_) {
            movePending_ =
                ::PostMessageW(owner_, WM_WALIGN_MOVE, 0, reinterpret_cast<LPARAM>(window)) != FALSE;
        }
        break;
    case EVENT_SYSTEM_MOVESIZEEND:
        if (window == window_) {
            UnhookLocation();
            ::PostMessageW(owner_, WM_WALIGN_MOVEEND, 0, reinterpret_cast<LPARAM>(window));
        }
        break;
    default:
        break;
    }
}

}  // namespace walign
