/**
 * \file MoveWatcher.h
 * \ingroup guides
 * \brief Notices when any window on the desktop is moved or resized.
 */
#pragma once

#include "Common.h"

namespace walign {

/**
 * \brief Reports window movements to the control window.
 *
 * Windows brackets the modal loop in which a window is moved or resized - with
 * mouse, touch, pen or keyboard - by \c EVENT_SYSTEM_MOVESIZESTART and
 * \c EVENT_SYSTEM_MOVESIZEEND. Both hooks are \c WINEVENT_OUTOFCONTEXT: nothing
 * is loaded into other processes, the callbacks arrive on the message loop of
 * the thread that called \ref Start.
 *
 * \c EVENT_OBJECT_LOCATIONCHANGE fires for every caret and every cursor on the
 * desktop, so it is only hooked during a movement and only for the thread of
 * the moving window.
 *
 * | Message               | \c lParam | Meaning                       |
 * |-----------------------|-----------|-------------------------------|
 * | \ref WM_WALIGN_MOVESTART | window | a movement has begun          |
 * | \ref WM_WALIGN_MOVE      | window | the window is somewhere else  |
 * | \ref WM_WALIGN_MOVEEND   | window | the movement is over          |
 */
class MoveWatcher {
public:
    MoveWatcher() = default;

    /// Removes the hooks.
    ~MoveWatcher();

    MoveWatcher(const MoveWatcher&) = delete;
    MoveWatcher& operator=(const MoveWatcher&) = delete;

    /**
     * \brief Installs the hook; a no-op if it is installed already.
     * \param owner Window that receives the messages. Its thread must be the caller.
     * \return \c false if the hook could not be installed.
     */
    bool Start(HWND owner);

    /// Removes the hooks. Safe to call more than once.
    void Stop();

    /**
     * \brief Allows the next \ref WM_WALIGN_MOVE to be posted.
     *
     * At most one is in the queue, so a slow frame never causes a backlog.
     */
    void AckMove() { movePending_ = false; }

    /**
     * \brief Tells whether a window is still inside its move/size loop.
     *
     * The end event can stay away, e.g. when the process is killed.
     *
     * \param window The window.
     */
    static bool IsMoving(HWND window);

private:
    static void CALLBACK EventProc(HWINEVENTHOOK hook, DWORD event, HWND window, LONG object,
                                   LONG child, DWORD thread, DWORD time);
    void OnEvent(DWORD event, HWND window);
    void UnhookLocation();

    static MoveWatcher* instance_;             ///< Target of \ref EventProc.

    HWND          owner_ = nullptr;            ///< Receives the messages.
    HWINEVENTHOOK moveHook_ = nullptr;         ///< Start and end of a movement.
    HWINEVENTHOOK locationHook_ = nullptr;     ///< Steps of the current movement.
    HWND          window_ = nullptr;           ///< The window being moved.
    bool          movePending_ = false;        ///< A move message is in the queue.
};

}  // namespace walign
