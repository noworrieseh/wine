/*
 * Misc USER functions
 *
 * Copyright 1995 Thomas Sandford
 * Copyright 1997 Marcus Meissner
 * Copyright 1998 Turchanov Sergey
 * Copyright 2019 Micah N Gorrell for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdarg.h>
#include <string.h>

#include "windef.h"
#include "wine/windef16.h"
#include "winbase.h"
#include "wingdi.h"
#include "controls.h"
#include "imm.h"
#include "user_private.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(win);

BOOL WINAPI ImmSetActiveContext(HWND, HIMC, BOOL);

#define IMM_INIT_MAGIC 0x19650412
static LRESULT (WINAPI *imm_ime_wnd_proc)( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, BOOL ansi);

/* USER signal proc flags and codes */
/* See UserSignalProc for comments */
#define USIG_FLAGS_WIN32          0x0001
#define USIG_FLAGS_GUI            0x0002
#define USIG_FLAGS_FEEDBACK       0x0004
#define USIG_FLAGS_FAULT          0x0008

#define USIG_DLL_UNLOAD_WIN16     0x0001
#define USIG_DLL_UNLOAD_WIN32     0x0002
#define USIG_FAULT_DIALOG_PUSH    0x0003
#define USIG_FAULT_DIALOG_POP     0x0004
#define USIG_DLL_UNLOAD_ORPHANS   0x0005
#define USIG_THREAD_INIT          0x0010
#define USIG_THREAD_EXIT          0x0020
#define USIG_PROCESS_CREATE       0x0100
#define USIG_PROCESS_INIT         0x0200
#define USIG_PROCESS_EXIT         0x0300
#define USIG_PROCESS_DESTROY      0x0400
#define USIG_PROCESS_RUNNING      0x0500
#define USIG_PROCESS_LOADED       0x0600

/***********************************************************************
 *		SignalProc32 (USER.391)
 *		UserSignalProc (USER32.@)
 *
 * The exact meaning of the USER signals is undocumented, but this
 * should cover the basic idea:
 *
 * USIG_DLL_UNLOAD_WIN16
 *     This is sent when a 16-bit module is unloaded.
 *
 * USIG_DLL_UNLOAD_WIN32
 *     This is sent when a 32-bit module is unloaded.
 *
 * USIG_DLL_UNLOAD_ORPHANS
 *     This is sent after the last Win3.1 module is unloaded,
 *     to allow removal of orphaned menus.
 *
 * USIG_FAULT_DIALOG_PUSH
 * USIG_FAULT_DIALOG_POP
 *     These are called to allow USER to prepare for displaying a
 *     fault dialog, even though the fault might have happened while
 *     inside a USER critical section.
 *
 * USIG_THREAD_INIT
 *     This is called from the context of a new thread, as soon as it
 *     has started to run.
 *
 * USIG_THREAD_EXIT
 *     This is called, still in its context, just before a thread is
 *     about to terminate.
 *
 * USIG_PROCESS_CREATE
 *     This is called, in the parent process context, after a new process
 *     has been created.
 *
 * USIG_PROCESS_INIT
 *     This is called in the new process context, just after the main thread
 *     has started execution (after the main thread's USIG_THREAD_INIT has
 *     been sent).
 *
 * USIG_PROCESS_LOADED
 *     This is called after the executable file has been loaded into the
 *     new process context.
 *
 * USIG_PROCESS_RUNNING
 *     This is called immediately before the main entry point is called.
 *
 * USIG_PROCESS_EXIT
 *     This is called in the context of a process that is about to
 *     terminate (but before the last thread's USIG_THREAD_EXIT has
 *     been sent).
 *
 * USIG_PROCESS_DESTROY
 *     This is called after a process has terminated.
 *
 *
 * The meaning of the dwFlags bits is as follows:
 *
 * USIG_FLAGS_WIN32
 *     Current process is 32-bit.
 *
 * USIG_FLAGS_GUI
 *     Current process is a (Win32) GUI process.
 *
 * USIG_FLAGS_FEEDBACK
 *     Current process needs 'feedback' (determined from the STARTUPINFO
 *     flags STARTF_FORCEONFEEDBACK / STARTF_FORCEOFFFEEDBACK).
 *
 * USIG_FLAGS_FAULT
 *     The signal is being sent due to a fault.
 */
WORD WINAPI UserSignalProc( UINT uCode, DWORD dwThreadOrProcessID,
                            DWORD dwFlags, HMODULE16 hModule )
{
    FIXME("(%04x, %08lx, %04lx, %04x)\n",
          uCode, dwThreadOrProcessID, dwFlags, hModule );
    /* FIXME: Should chain to GdiSignalProc now. */
    return 0;
}


/**********************************************************************
 * SetLastErrorEx [USER32.@]
 *
 * Sets the last-error code.
 *
 * RETURNS
 *    None.
 */
void WINAPI SetLastErrorEx(
    DWORD error, /* [in] Per-thread error code */
    DWORD type)  /* [in] Error type */
{
    TRACE("(0x%08lx, 0x%08lx)\n", error,type);
    switch(type) {
        case 0:
            break;
        case SLE_ERROR:
        case SLE_MINORERROR:
        case SLE_WARNING:
            /* Fall through for now */
        default:
            FIXME("(error=%08lx, type=%08lx): Unhandled type\n", error,type);
            break;
    }
    SetLastError( error );
}

/******************************************************************************
 * GetAltTabInfoA [USER32.@]
 */
BOOL WINAPI GetAltTabInfoA(HWND hwnd, int iItem, PALTTABINFO pati, LPSTR pszItemText, UINT cchItemText)
{
    FIXME("(%p, 0x%08x, %p, %p, 0x%08x)\n", hwnd, iItem, pati, pszItemText, cchItemText);
    return FALSE;
}

/******************************************************************************
 * GetAltTabInfoW [USER32.@]
 */
BOOL WINAPI GetAltTabInfoW(HWND hwnd, int iItem, PALTTABINFO pati, LPWSTR pszItemText, UINT cchItemText)
{
    FIXME("(%p, 0x%08x, %p, %p, 0x%08x)\n", hwnd, iItem, pati, pszItemText, cchItemText);
    return FALSE;
}

/******************************************************************************
 * SetDebugErrorLevel [USER32.@]
 * Sets the minimum error level for generating debugging events
 *
 * PARAMS
 *    dwLevel [I] Debugging error level
 *
 * RETURNS
 *    Nothing.
 */
VOID WINAPI SetDebugErrorLevel( DWORD dwLevel )
{
    FIXME("(%ld): stub\n", dwLevel);
}


/***********************************************************************
 *		SetWindowStationUser (USER32.@)
 */
DWORD WINAPI SetWindowStationUser(DWORD x1,DWORD x2)
{
    FIXME("(0x%08lx,0x%08lx),stub!\n",x1,x2);
    return 1;
}

/***********************************************************************
 *		RegisterLogonProcess (USER32.@)
 */
DWORD WINAPI RegisterLogonProcess(HANDLE hprocess,BOOL x)
{
    FIXME("(%p,%d),stub!\n",hprocess,x);
    return 1;
}

/***********************************************************************
 *		SetLogonNotifyWindow (USER32.@)
 */
DWORD WINAPI SetLogonNotifyWindow(HWINSTA hwinsta,HWND hwnd)
{
    FIXME("(%p,%p),stub!\n",hwinsta,hwnd);
    return 1;
}

/***********************************************************************
 *		RegisterSystemThread (USER32.@)
 */
void WINAPI RegisterSystemThread(DWORD flags, DWORD reserved)
{
    FIXME("(%08lx, %08lx)\n", flags, reserved);
}

/***********************************************************************
 *           RegisterTasklist   			[USER32.@]
 */
DWORD WINAPI RegisterTasklist (DWORD x)
{
    FIXME("0x%08lx\n",x);
    return TRUE;
}

/***********************************************************************
 *           GetAppCompatFlags   (USER32.@)
 */
DWORD WINAPI GetAppCompatFlags( HTASK hTask )
{
    FIXME("(%p) stub\n", hTask);
    return 0;
}

/***********************************************************************
 *           GetAppCompatFlags2   (USER32.@)
 */
DWORD WINAPI GetAppCompatFlags2( HTASK hTask )
{
    FIXME("(%p) stub\n", hTask);
    return 0;
}


/***********************************************************************
 *           AlignRects   (USER32.@)
 */
BOOL WINAPI AlignRects(LPRECT rect, DWORD b, DWORD c, DWORD d)
{
    FIXME("(%p, %ld, %ld, %ld): stub\n", rect, b, c, d);
    if (rect)
        FIXME("rect: %s\n", wine_dbgstr_rect(rect));
    /* Calls OffsetRect */
    return FALSE;
}


/***********************************************************************
 *		LoadLocalFonts (USER32.@)
 */
VOID WINAPI LoadLocalFonts(VOID)
{
    /* are loaded. */
    return;
}


/***********************************************************************
 *		User32InitializeImmEntryTable
 */
BOOL WINAPI User32InitializeImmEntryTable(DWORD magic)
{
    HMODULE imm32 = GetModuleHandleW(L"imm32.dll");

    TRACE("(%lx)\n", magic);

    if (!imm32 || magic != IMM_INIT_MAGIC)
        return FALSE;

    if (imm_ime_wnd_proc)
        return TRUE;

    /* this part is not compatible with native imm32.dll */
    imm_ime_wnd_proc = (void*)GetProcAddress(imm32, "__wine_ime_wnd_proc");
    if (!imm_ime_wnd_proc)
        FIXME("native imm32.dll not supported\n");
    return TRUE;
}

/**********************************************************************
 * WINNLSGetIMEHotkey [USER32.@]
 *
 */
UINT WINAPI WINNLSGetIMEHotkey(HWND hwnd)
{
    FIXME("hwnd %p: stub!\n", hwnd);
    return 0; /* unknown */
}

/**********************************************************************
 * WINNLSEnableIME [USER32.@]
 *
 */
BOOL WINAPI WINNLSEnableIME(HWND hwnd, BOOL enable)
{
    FIXME("hwnd %p enable %d: stub!\n", hwnd, enable);
    return TRUE; /* success (?) */
}

/**********************************************************************
 * WINNLSGetEnableStatus [USER32.@]
 *
 */
BOOL WINAPI WINNLSGetEnableStatus(HWND hwnd)
{
    FIXME("hwnd %p: stub!\n", hwnd);
    return TRUE; /* success (?) */
}

/**********************************************************************
 * SendIMEMessageExA [USER32.@]
 *
 */
LRESULT WINAPI SendIMEMessageExA(HWND hwnd, LPARAM lparam)
{
  FIXME("(%p,%Ix): stub\n", hwnd, lparam);
  SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
  return 0;
}

/**********************************************************************
 * SendIMEMessageExW [USER32.@]
 *
 */
LRESULT WINAPI SendIMEMessageExW(HWND hwnd, LPARAM lparam)
{
  FIXME("(%p,%Ix): stub\n", hwnd, lparam);
  SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
  return 0;
}

/**********************************************************************
 * DisableProcessWindowsGhosting [USER32.@]
 *
 */
VOID WINAPI DisableProcessWindowsGhosting(VOID)
{
  FIXME(": stub\n");
  SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
  return;
}

/**********************************************************************
 * UserHandleGrantAccess [USER32.@]
 *
 */
BOOL WINAPI UserHandleGrantAccess(HANDLE handle, HANDLE job, BOOL grant)
{
    FIXME("(%p,%p,%d): stub\n", handle, job, grant);
    return TRUE;
}

/**********************************************************************
 * RegisterPowerSettingNotification [USER32.@]
 */
HPOWERNOTIFY WINAPI RegisterPowerSettingNotification(HANDLE recipient, const GUID *guid, DWORD flags)
{
    FIXME("(%p,%s,%lx): stub\n", recipient, debugstr_guid(guid), flags);
    return (HPOWERNOTIFY)0xdeadbeef;
}

/**********************************************************************
 * UnregisterPowerSettingNotification [USER32.@]
 */
BOOL WINAPI UnregisterPowerSettingNotification(HPOWERNOTIFY handle)
{
    FIXME("(%p): stub\n", handle);
    return TRUE;
}

/**********************************************************************
 * RegisterSuspendResumeNotification (USER32.@)
 */
HPOWERNOTIFY WINAPI RegisterSuspendResumeNotification(HANDLE recipient, DWORD flags)
{
    FIXME("%p, %#lx: stub.\n", recipient, flags);
    return (HPOWERNOTIFY)0xdeadbeef;
}

/**********************************************************************
 * UnregisterSuspendResumeNotification (USER32.@)
 */
BOOL WINAPI UnregisterSuspendResumeNotification(HPOWERNOTIFY handle)
{
    FIXME("%p: stub.\n", handle);
    return TRUE;
}

/**********************************************************************
 * IsImmersiveProcess [USER32.@]
 */
BOOL WINAPI IsImmersiveProcess( HANDLE process )
{
    FIXME("(%p): stub\n", process);
    return FALSE;
}

/**********************************************************************
 * IsWindowRedirectedForPrint [USER32.@]
 */
BOOL WINAPI IsWindowRedirectedForPrint( HWND hwnd )
{
    FIXME("(%p): stub\n", hwnd);
    return FALSE;
}

/**********************************************************************
 * RegisterPointerDeviceNotifications [USER32.@]
 */
BOOL WINAPI RegisterPointerDeviceNotifications(HWND hwnd, BOOL notifyrange)
{
    FIXME("(%p %d): stub\n", hwnd, notifyrange);
    return TRUE;
}

/**********************************************************************
 * GetPointerDevices [USER32.@]
 */
BOOL WINAPI GetPointerDevices(UINT32 *device_count, POINTER_DEVICE_INFO *devices)
{
    FIXME("(%p %p): partial stub\n", device_count, devices);

    if (!device_count)
        return FALSE;

    if (devices)
        return FALSE;

    *device_count = 0;
    return TRUE;
}

/**********************************************************************
 * RegisterTouchHitTestingWindow [USER32.@]
 */
BOOL WINAPI RegisterTouchHitTestingWindow(HWND hwnd, ULONG value)
{
    FIXME("(%p %ld): stub\n", hwnd, value);
    return TRUE;
}

/**********************************************************************
 * EvaluateProximityToRect [USER32.@]
 */
BOOL WINAPI EvaluateProximityToRect(const RECT *box,
                                    const TOUCH_HIT_TESTING_INPUT *input,
                                    TOUCH_HIT_TESTING_PROXIMITY_EVALUATION *proximity)
{
    FIXME("(%p,%p,%p): stub\n", box, input, proximity);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

/**********************************************************************
 * PackTouchHitTestingProximityEvaluation [USER32.@]
 */
LRESULT WINAPI PackTouchHitTestingProximityEvaluation(const TOUCH_HIT_TESTING_INPUT *input,
                                                      const TOUCH_HIT_TESTING_PROXIMITY_EVALUATION *proximity)
{
    FIXME("(%p,%p): stub\n", input, proximity);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return 0;
}

BOOL WINAPI GetPointerInfo(UINT32 id, POINTER_INFO *info)
{
    UINT32 count = 1;

    TRACE( "id %d, info %p\n", id, info );

    return NtUserGetPointerInfoList( id, PT_POINTER, 0, 0, sizeof(*info), &count, &count, info );
}

BOOL WINAPI GetPointerInfoHistory( UINT32 id, UINT32 *count, POINTER_INFO *info )
{
    UINT32 pointers = 1;

    TRACE( "id %u, count %p, info %p\n", id, count, info );

    return NtUserGetPointerInfoList( id, PT_POINTER, 0, 0, sizeof(*info), count, &pointers, info );
}

BOOL WINAPI GetPointerFrameInfo( UINT32 id, UINT32 *count, POINTER_INFO *info )
{
    UINT32 entries = 1;

    TRACE( "id %u, count %p, info %p\n", id, count, info );

    return NtUserGetPointerInfoList( id, PT_POINTER, 0, 0, sizeof(*info), &entries, count, info );
}

BOOL WINAPI GetPointerFrameInfoHistory( UINT32 id, UINT32 *entries, UINT32 *pointers, POINTER_INFO *info )
{
    TRACE( "id %u, entries %p, pointers %p, info %p\n", id, entries, pointers, info );

    return NtUserGetPointerInfoList( id, PT_POINTER, 0, 0, sizeof(*info), entries, pointers, info );
}

LRESULT WINAPI ImeWndProcA( HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam )
{
    if (!imm_ime_wnd_proc) return DefWindowProcA(hwnd, msg, wParam, lParam);
    return imm_ime_wnd_proc( hwnd, msg, wParam, lParam, TRUE );
}

LRESULT WINAPI ImeWndProcW( HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam )
{
    if (!imm_ime_wnd_proc) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return imm_ime_wnd_proc( hwnd, msg, wParam, lParam, FALSE );
}


/*
 * Private shell entry points that Windows 10's native explorer imports by
 * ordinal. Wine has no win32k shell bookkeeping behind them, so they report
 * the plain desktop case.
 */

/**********************************************************************
 *              SetChildWindowNoActivate (USER32.2005)
 */
BOOL WINAPI SetChildWindowNoActivate( HWND hwnd )
{
    FIXME( "%p: stub\n", hwnd );

    if (!IsWindow( hwnd ))
    {
        SetLastError( ERROR_INVALID_WINDOW_HANDLE );
        return FALSE;
    }
    if (hwnd == GetDesktopWindow() || NtUserGetAncestor( hwnd, GA_PARENT ) == GetDesktopWindow())
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    return TRUE;
}

/**********************************************************************
 *              GetProcessUIContextInformation (USER32.2521)
 */
BOOL WINAPI GetProcessUIContextInformation( HANDLE process, DWORD *info )
{
    TRACE( "%p, %p\n", process, info );

    if (!info)
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    info[0] = 0;  /* PROCESS_UICONTEXT_DESKTOP */
    info[1] = 0;  /* flags */
    return TRUE;
}

/**********************************************************************
 *              SetBrokeredForeground (USER32.2522)
 *
 * Fails like this on Windows for the windows of ordinary programs.
 */
BOOL WINAPI SetBrokeredForeground( HWND hwnd )
{
    TRACE( "%p\n", hwnd );
    SetLastError( ERROR_INVALID_PARAMETER );
    return FALSE;
}

/**********************************************************************
 *              EnableMouseInputForCursorSuppression (USER32.2519)
 *
 * Mouse input can be turned off while the pointer is hidden, before the desktop is ready. Here
 * it is always on; explorer turns it on when the user's session has started.
 */
BOOL WINAPI EnableMouseInputForCursorSuppression( BOOL enable )
{
    TRACE( "%d\n", enable );
    return enable;
}

/**********************************************************************
 *              IsMouseInputEnabled (USER32.2520)
 */
BOOL WINAPI IsMouseInputEnabled(void)
{
    TRACE( "\n" );
    return TRUE;
}

/**********************************************************************
 *              IsShellFrameWindow (USER32.2573)
 */
BOOL WINAPI IsShellFrameWindow( HWND hwnd )
{
    TRACE( "%p\n", hwnd );
    return FALSE;
}

/**********************************************************************
 *              IsShellManagedWindow (USER32.2574)
 */
BOOL WINAPI IsShellManagedWindow( HWND hwnd )
{
    TRACE( "%p\n", hwnd );
    return FALSE;
}

/**********************************************************************
 *              EnableWindowResizeOptimization (USER32.2611)
 */
BOOL WINAPI EnableWindowResizeOptimization( HWND hwnd, BOOL enable )
{
    TRACE( "%p, %d\n", hwnd, enable );
    return TRUE;
}

static const WCHAR shell_change_notify_prop[] = L"__wine_shell_change_notify_window";

/**********************************************************************
 *              SetShellChangeNotifyWindow (USER32.@)
 *
 * Registers the window that receives shell change notifications for the whole desktop.
 */
BOOL WINAPI SetShellChangeNotifyWindow( HWND hwnd )
{
    TRACE( "%p\n", hwnd );
    return SetPropW( GetDesktopWindow(), shell_change_notify_prop, hwnd );
}

/**********************************************************************
 *              GetShellChangeNotifyWindow (USER32.@)
 */
HWND WINAPI GetShellChangeNotifyWindow(void)
{
    HWND hwnd = GetPropW( GetDesktopWindow(), shell_change_notify_prop );

    if (hwnd && !IsWindow( hwnd )) hwnd = 0;
    TRACE( "returning %p\n", hwnd );
    return hwnd;
}

/**********************************************************************
 *              GhostWindowFromHungWindow (USER32.@)
 *
 * Windows shows a ghost copy in place of a window that stopped responding. Wine doesn't, so no
 * window has one or is one.
 */
HWND WINAPI GhostWindowFromHungWindow( HWND hwnd )
{
    TRACE( "%p\n", hwnd );
    return 0;
}

/**********************************************************************
 *              HungWindowFromGhostWindow (USER32.@)
 */
HWND WINAPI HungWindowFromGhostWindow( HWND hwnd )
{
    TRACE( "%p\n", hwnd );
    return 0;
}

/**********************************************************************
 *              GetWindowProcessHandle (USER32.@)
 */
HANDLE WINAPI GetWindowProcessHandle( HWND hwnd, DWORD access )
{
    DWORD pid;

    TRACE( "%p %#lx\n", hwnd, access );
    if (!GetWindowThreadProcessId( hwnd, &pid )) return 0;
    return OpenProcess( access, FALSE, pid );
}

/**********************************************************************
 *              IsSETEnabled (USER32.@)
 *
 * Shutdown event tracker: ask for the reason of a shutdown.
 */
BOOL WINAPI IsSETEnabled(void)
{
    return FALSE;
}

/**********************************************************************
 *              InjectKeyboardInput (USER32.@)
 */
BOOL WINAPI InjectKeyboardInput( const void *input, int count )
{
    FIXME( "%p %d: stub\n", input, count );
    SetLastError( ERROR_CALL_NOT_IMPLEMENTED );
    return FALSE;
}

/**********************************************************************
 *              InjectMouseInput (USER32.@)
 */
BOOL WINAPI InjectMouseInput( const void *input, int count )
{
    FIXME( "%p %d: stub\n", input, count );
    SetLastError( ERROR_CALL_NOT_IMPLEMENTED );
    return FALSE;
}

/**********************************************************************
 *              GetWindowFeedbackSetting (USER32.@)
 *
 * Touch and pen input has no visual feedback here, so there are no settings to keep.
 */
BOOL WINAPI GetWindowFeedbackSetting( HWND hwnd, FEEDBACK_TYPE type, DWORD flags, UINT32 *size, void *config )
{
    TRACE( "%p %d %#lx %p %p\n", hwnd, type, flags, size, config );
    return FALSE;  /* not configured */
}

/**********************************************************************
 *              SetWindowFeedbackSetting (USER32.@)
 */
BOOL WINAPI SetWindowFeedbackSetting( HWND hwnd, FEEDBACK_TYPE type, DWORD flags, UINT32 size, const void *config )
{
    TRACE( "%p %d %#lx %u %p\n", hwnd, type, flags, size, config );
    if (IsWindow( hwnd )) return TRUE;
    SetLastError( ERROR_INVALID_WINDOW_HANDLE );
    return FALSE;
}

/**********************************************************************
 *              GetDialogDpiChangeBehavior (USER32.@)
 */
DIALOG_DPI_CHANGE_BEHAVIORS WINAPI GetDialogDpiChangeBehavior( HWND hwnd )
{
    DIALOGINFO *info;

    TRACE( "%p\n", hwnd );

    if (!IsWindow( hwnd ))
    {
        SetLastError( ERROR_INVALID_WINDOW_HANDLE );
        return DDC_DEFAULT;
    }
    if (!(info = DIALOG_get_info( hwnd, FALSE )))
    {
        SetLastError( ERROR_WINDOW_NOT_DIALOG );
        return DDC_DEFAULT;
    }
    return info->dpi_behavior;
}

/**********************************************************************
 *              SetDialogDpiChangeBehavior (USER32.@)
 *
 * FIXME: the flags are only stored, dialogs don't respond to dpi changes yet.
 */
BOOL WINAPI SetDialogDpiChangeBehavior( HWND hwnd, DIALOG_DPI_CHANGE_BEHAVIORS mask,
                                        DIALOG_DPI_CHANGE_BEHAVIORS values )
{
    static const UINT all_flags = DDC_DISABLE_ALL | DDC_DISABLE_RESIZE | DDC_DISABLE_CONTROL_RELAYOUT;
    DIALOGINFO *info;
    DWORD pid;

    TRACE( "%p %#x %#x\n", hwnd, mask, values );

    if (!GetWindowThreadProcessId( hwnd, &pid ))
    {
        SetLastError( ERROR_INVALID_WINDOW_HANDLE );
        return FALSE;
    }
    if (pid != GetCurrentProcessId())
    {
        SetLastError( ERROR_ACCESS_DENIED );
        return FALSE;
    }
    if (!(info = DIALOG_get_info( hwnd, FALSE )))
    {
        SetLastError( ERROR_WINDOW_NOT_DIALOG );
        return FALSE;
    }
    info->dpi_behavior = (info->dpi_behavior & ~mask) | (values & mask & all_flags);
    return TRUE;
}

/* move a popup along one axis so that it doesn't cover the excluded range; prefer the nearest side */
static BOOL avoid_range( LONG *pos, LONG size, LONG low, LONG high, LONG excl_low, LONG excl_high )
{
    BOOL before = excl_low - size >= low, after = excl_high + size <= high;

    if (before && after) before = *pos - (excl_low - size) < excl_high - *pos;
    if (before) *pos = excl_low - size;
    else if (after) *pos = excl_high;
    else return FALSE;
    return TRUE;
}

/**********************************************************************
 *              CalculatePopupWindowPosition (USER32.@)
 */
BOOL WINAPI CalculatePopupWindowPosition( const POINT *anchor, const SIZE *size, UINT flags,
                                          RECT *exclude, RECT *popup )
{
    MONITORINFO info = { sizeof(info) };
    RECT area, rect, dummy;
    LONG x, y;

    if (!anchor || !size || !popup)
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    TRACE( "anchor %s size %ldx%ld flags %#x exclude %s\n", wine_dbgstr_point( anchor ),
           size->cx, size->cy, flags, wine_dbgstr_rect( exclude ));

    if (!GetMonitorInfoW( MonitorFromPoint( *anchor, MONITOR_DEFAULTTONEAREST ), &info )) return FALSE;
    area = (flags & TPM_WORKAREA) ? info.rcWork : info.rcMonitor;

    x = anchor->x;
    if (flags & TPM_CENTERALIGN) x -= size->cx / 2;
    else if (flags & TPM_RIGHTALIGN) x -= size->cx;
    y = anchor->y;
    if (flags & TPM_VCENTERALIGN) y -= size->cy / 2;
    else if (flags & TPM_BOTTOMALIGN) y -= size->cy;

    x = max( min( x, area.right - size->cx ), area.left );
    y = max( min( y, area.bottom - size->cy ), area.top );

    SetRect( &rect, x, y, x + size->cx, y + size->cy );
    if (exclude && IntersectRect( &dummy, &rect, exclude ))
    {
        if (flags & TPM_VERTICAL)
        {
            if (!avoid_range( &y, size->cy, area.top, area.bottom, exclude->top, exclude->bottom ))
                avoid_range( &x, size->cx, area.left, area.right, exclude->left, exclude->right );
        }
        else
        {
            if (!avoid_range( &x, size->cx, area.left, area.right, exclude->left, exclude->right ))
                avoid_range( &y, size->cy, area.top, area.bottom, exclude->top, exclude->bottom );
        }
    }
    SetRect( popup, x, y, x + size->cx, y + size->cy );
    TRACE( "returning %s\n", wine_dbgstr_rect( popup ));
    return TRUE;
}

/*
 * Z-order bands. Windows keeps shell surfaces (desktop, taskbar, immersive UI)
 * in separate z-order bands. Wine has a single band: windows are created
 * normally and every window reports the desktop band.
 */
#define ZBID_DESKTOP 1

/**********************************************************************
 *              CreateWindowInBandEx (USER32.@)
 */
HWND WINAPI CreateWindowInBandEx( DWORD ex_style, const WCHAR *class_name, const WCHAR *window_name,
                                  DWORD style, INT x, INT y, INT width, INT height, HWND parent,
                                  HMENU menu, HINSTANCE instance, void *params, DWORD band,
                                  DWORD type_flags )
{
    TRACE( "band %lu, type flags %#lx\n", band, type_flags );
    return CreateWindowExW( ex_style, class_name, window_name, style, x, y, width, height,
                            parent, menu, instance, params );
}

/**********************************************************************
 *              CreateWindowInBand (USER32.@)
 */
HWND WINAPI CreateWindowInBand( DWORD ex_style, const WCHAR *class_name, const WCHAR *window_name,
                                DWORD style, INT x, INT y, INT width, INT height, HWND parent,
                                HMENU menu, HINSTANCE instance, void *params, DWORD band )
{
    return CreateWindowInBandEx( ex_style, class_name, window_name, style, x, y, width, height,
                                 parent, menu, instance, params, band, 0 );
}

/**********************************************************************
 *              GetWindowBand (USER32.@)
 */
BOOL WINAPI GetWindowBand( HWND hwnd, DWORD *band )
{
    TRACE( "%p, %p\n", hwnd, band );

    if (!IsWindow( hwnd ) || !band)
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    *band = ZBID_DESKTOP;
    return TRUE;
}

/**********************************************************************
 *              SetWindowBand (USER32.@)
 */
BOOL WINAPI SetWindowBand( HWND hwnd, HWND insert_after, DWORD band )
{
    TRACE( "%p, %p, %lu\n", hwnd, insert_after, band );
    return IsWindow( hwnd );
}

/**********************************************************************
 *              IsWindowGdiScaledX (USER32.2635)
 */
BOOL WINAPI IsWindowGdiScaledX( HWND hwnd )
{
    TRACE( "%p\n", hwnd );
    return FALSE;
}

/**********************************************************************
 *              GetDialogBaseUnits96 (USER32.2700)
 */
LONG WINAPI GetDialogBaseUnits96(void)
{
    return GetDialogBaseUnits();
}

/**********************************************************************
 *              IsNonClientDpiScalingEnabled (USER32.2703)
 */
BOOL WINAPI IsNonClientDpiScalingEnabled( HWND hwnd )
{
    TRACE( "%p\n", hwnd );
    return FALSE;
}

/**********************************************************************
 *              EnableChildWindowDpiMessage (USER32.2704)
 */
BOOL WINAPI EnableChildWindowDpiMessage( HWND hwnd, BOOL enable )
{
    TRACE( "%p, %d\n", hwnd, enable );
    return TRUE;
}

/**********************************************************************
 *              IsWindowBroadcastingDpiToChildren (USER32.2706)
 */
BOOL WINAPI IsWindowBroadcastingDpiToChildren( HWND hwnd )
{
    TRACE( "%p\n", hwnd );
    return FALSE;
}

/**********************************************************************
 *              GetWindowDPI (USER32.2707)
 */
UINT WINAPI GetWindowDPI( HWND hwnd )
{
    return GetDpiForWindow( hwnd );
}

/**********************************************************************
 *              EnableWindowGDIScaledDpiMessage (USER32.2709)
 */
BOOL WINAPI EnableWindowGDIScaledDpiMessage( HWND hwnd, BOOL enable )
{
    TRACE( "%p, %d\n", hwnd, enable );
    return TRUE;
}

/**********************************************************************
 *              GetOemCheckboxSize (USER32.2714)
 *
 * Returns the size of the OEM check-box bitmap, scaled for dpi.
 */
SIZE WINAPI GetOemCheckboxSize( UINT dpi )
{
    SIZE size;

    if (!dpi || dpi > 1000) dpi = 96;
    size.cx = size.cy = MulDiv( 13, dpi, 96 );
    return size;
}

/**********************************************************************
 *              DrawFrame (USER32.@)
 */
BOOL WINAPI DrawFrame( HDC hdc, const RECT *rect, int width, DWORD flags )
{
    /* a system color shifted by 3, and whether to invert the frame instead of filling it */
    DWORD rop = (flags & 1) ? PATINVERT : PATCOPY;
    int cx = rect->right - rect->left, cy = rect->bottom - rect->top;
    HBRUSH brush;

    TRACE( "%p, %s, %d, %#lx\n", hdc, wine_dbgstr_rect( rect ), width, flags );

    if (!(brush = SelectObject( hdc, GetSysColorBrush( flags >> 3 )))) return FALSE;
    PatBlt( hdc, rect->left, rect->top, cx, width, rop );
    PatBlt( hdc, rect->left, rect->bottom - width, cx, width, rop );
    PatBlt( hdc, rect->left, rect->top + width, width, cy - 2 * width, rop );
    PatBlt( hdc, rect->right - width, rect->top + width, width, cy - 2 * width, rop );
    SelectObject( hdc, brush );
    return TRUE;
}

/**********************************************************************
 *              MBToWCSEx (USER32.@)
 */
int WINAPI MBToWCSEx( WORD codepage, const char *str, int len, WCHAR **wstr, int wlen, BOOL alloc )
{
    if (!codepage) codepage = CP_ACP;
    if (len == -1) len = strlen( str ) + 1;
    if (alloc)
    {
        wlen = MultiByteToWideChar( codepage, 0, str, len, NULL, 0 );
        if (!(*wstr = HeapAlloc( GetProcessHeap(), 0, (wlen + 1) * sizeof(WCHAR) ))) return 0;
    }
    else if (!*wstr) return 0;
    return MultiByteToWideChar( codepage, 0, str, len, *wstr, wlen );
}

/**********************************************************************
 *              IsTopLevelWindow (USER32.@)
 */
BOOL WINAPI IsTopLevelWindow( HWND hwnd )
{
    return IsWindow( hwnd ) && NtUserGetAncestor( hwnd, GA_PARENT ) == GetDesktopWindow();
}

/**********************************************************************
 *              InheritWindowMonitor (USER32.@)
 */
BOOL WINAPI InheritWindowMonitor( HWND hwnd, HWND from )
{
    DWORD pid;

    FIXME( "%p, %p: stub\n", hwnd, from );

    if (!GetWindowThreadProcessId( hwnd, &pid ) || (from && !IsWindow( from )))
    {
        SetLastError( ERROR_INVALID_WINDOW_HANDLE );
        return FALSE;
    }
    if (pid != GetCurrentProcessId())
    {
        SetLastError( ERROR_ACCESS_DENIED );
        return FALSE;
    }
    return TRUE;
}

/**********************************************************************
 *              IsThreadDesktopComposited (USER32.@)
 */
BOOL WINAPI IsThreadDesktopComposited(void)
{
    RTL_OSVERSIONINFOEXW version = {.dwOSVersionInfoSize = sizeof(version)};

    TRACE( "\n" );

    /* the same answer as DwmIsCompositionEnabled() in dwmapi */
    if (RtlGetVersion( &version )) return FALSE;
    return version.dwMajorVersion > 6 || (version.dwMajorVersion == 6 && version.dwMinorVersion >= 3);
}

/* touch, gesture and GDI-scaling ordinals of the native shell: none of it exists here */
#define USER_FALSE_STUB(name) BOOL WINAPI name(void) { TRACE( "\n" ); return FALSE; }
USER_FALSE_STUB(SendTouchFrame)
USER_FALSE_STUB(SendGesture)
USER_FALSE_STUB(PromotePointer)
USER_FALSE_STUB(RegisterNaturalInputHandler)
USER_FALSE_STUB(GetHimetricScaleFactorFromPixelLocation)
USER_FALSE_STUB(IsCurrentProcessGdiScaledX)
USER_FALSE_STUB(GetCurrentDpiInfoForWindow)
USER_FALSE_STUB(DownlevelTouchpad)

/**********************************************************************
 *              SetProcessInteractionFlags (USER32.2595)
 */
BOOL WINAPI SetProcessInteractionFlags( DWORD flags )
{
    TRACE( "%#lx\n", flags );
    return TRUE;
}

/**********************************************************************
 *              EndTask (USER32.@)
 */
BOOL WINAPI EndTask( HWND hwnd, BOOL shutdown, BOOL force )
{
    DWORD pid;
    HANDLE process;

    TRACE( "%p, %d, %d\n", hwnd, shutdown, force );
    if (!force) return PostMessageW( hwnd, WM_CLOSE, 0, 0 );
    if (!GetWindowThreadProcessId( hwnd, &pid )) return FALSE;
    if (!(process = OpenProcess( PROCESS_TERMINATE, FALSE, pid ))) return FALSE;
    TerminateProcess( process, 0 );
    CloseHandle( process );
    return TRUE;
}

/**********************************************************************
 * GetPointerDevice [USER32.@]
 */
BOOL WINAPI GetPointerDevice( HANDLE device, POINTER_DEVICE_INFO *info )
{
    FIXME( "(%p %p): stub\n", device, info );
    SetLastError( ERROR_CALL_NOT_IMPLEMENTED );
    return FALSE;
}

/**********************************************************************
 * GetPointerCursorId [USER32.@]
 */
BOOL WINAPI GetPointerCursorId( UINT32 id, UINT32 *cursor )
{
    FIXME( "(%u %p): stub\n", id, cursor );
    SetLastError( ERROR_CALL_NOT_IMPLEMENTED );
    return FALSE;
}

/**********************************************************************
 * IsOneCoreTransformMode [USER32.@]
 */
BOOL WINAPI IsOneCoreTransformMode(void)
{
    return FALSE;
}

/**********************************************************************
 * GetOwnerTransformedMonitorRect [USER32.2559]
 */
BOOL WINAPI GetOwnerTransformedMonitorRect( HWND hwnd, HMONITOR monitor, BOOL work, RECT *rect )
{
    MONITORINFO info = {.cbSize = sizeof(info)};

    TRACE( "%p %p %d %p\n", hwnd, monitor, work, rect );

    /* FIXME: the rectangle isn't scaled to the DPI of the window */
    if (!GetMonitorInfoW( monitor, &info )) return FALSE;
    *rect = work ? info.rcWork : info.rcMonitor;
    return TRUE;
}

/**********************************************************************
 * IsWindowInDestroy [USER32.@]
 */
BOOL WINAPI IsWindowInDestroy( HWND hwnd )
{
    TRACE( "%p\n", hwnd );

    /* FIXME: a window whose WM_DESTROY is being handled counts too */
    return !IsWindow( hwnd );
}

/**********************************************************************
 * GetTouchValidationStatus [USER32.2517]
 *
 * The System page of the Control Panel asks for it, to describe a touch screen. 1 is a special case there.
 */
UINT WINAPI GetTouchValidationStatus( HWND hwnd )
{
    TRACE( "(%p)\n", hwnd );
    return 0;
}

#ifdef _WIN64  /* the parameters aren't known */

/**********************************************************************
 * GetPointerDeviceInputSpace [USER32.@]
 */
BOOL WINAPI GetPointerDeviceInputSpace(void)
{
    SetLastError( ERROR_CALL_NOT_IMPLEMENTED );
    return FALSE;
}

/**********************************************************************
 * InputSpaceRegionFromPoint [USER32.@]
 */
BOOL WINAPI InputSpaceRegionFromPoint(void)
{
    SetLastError( ERROR_CALL_NOT_IMPLEMENTED );
    return FALSE;
}

/**********************************************************************
 * ReportInertia [USER32.@]
 */
BOOL WINAPI ReportInertia(void)
{
    return TRUE;
}

#endif
