/*
 * MACDRV windowing driver
 *
 * Copyright 1993, 1994, 1995, 1996, 2001 Alexandre Julliard
 * Copyright 1993 David Metcalfe
 * Copyright 1995, 1996 Alex Korobka
 * Copyright 2011, 2012, 2013 Ken Thomases for CodeWeavers Inc.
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

#if 0
#pragma makedep unix
#endif

#include "config.h"
#include "macdrv.h"

#include <IOKit/pwr_mgt/IOPMLib.h>

WINE_DEFAULT_DEBUG_CHANNEL(macdrv);


static pthread_mutex_t win_data_mutex;
static CFMutableDictionaryRef win_datas;

static unsigned int activate_on_focus_time;


/* per-monitor DPI aware NtUserSetWindowPos call */
static BOOL set_window_pos(HWND hwnd, HWND after, INT x, INT y, INT cx, INT cy, UINT flags)
{
    UINT context = NtUserSetThreadDpiAwarenessContext(NTUSER_DPI_PER_MONITOR_AWARE_V2);
    BOOL ret = NtUserSetWindowPos(hwnd, after, x, y, cx, cy, flags);
    NtUserSetThreadDpiAwarenessContext(context);
    return ret;
}


static struct macdrv_window_features get_window_features_for_style(DWORD style, DWORD ex_style, BOOL shaped)
{
    struct macdrv_window_features wf = {0};

    if (ex_style & WS_EX_NOACTIVATE) wf.prevents_app_activation = TRUE;

    if ((style & WS_CAPTION) == WS_CAPTION && !(ex_style & WS_EX_LAYERED))
    {
        wf.shadow = TRUE;
        if (!shaped)
        {
            wf.title_bar = TRUE;
            if (style & WS_SYSMENU) wf.close_button = TRUE;
            if (style & WS_MINIMIZEBOX) wf.minimize_button = TRUE;
            if (style & WS_MAXIMIZEBOX) wf.maximize_button = TRUE;
            if (ex_style & WS_EX_TOOLWINDOW) wf.utility = TRUE;
        }
    }
    if (style & WS_THICKFRAME)
    {
        wf.shadow = TRUE;
        if (!shaped) wf.resizable = TRUE;
    }
    else if (ex_style & WS_EX_DLGMODALFRAME) wf.shadow = TRUE;
    else if ((style & (WS_DLGFRAME|WS_BORDER)) == WS_DLGFRAME) wf.shadow = TRUE;

    return wf;
}

/* virtual desktop mode (explorer /desktop=name,WxH): the desktop window gets
 * its own Cocoa window, the "desktop host", sized to the virtual screen. */
static BOOL virtual_desktop;
static UINT virtual_desktop_width, virtual_desktop_height;
static WineWindow *desktop_host_window;  /* set once the host exists */
static HWND desktop_host_hwnd;
static CGPoint desktop_host_origin;      /* host content origin, Wine screen coordinates */
static CFMutableDictionaryRef remote_views;  /* hwnd -> WineDesktopChildView for other processes' windows */
static int remote_desktop = -1;          /* in other processes: is the desktop hosted? -1 if unknown */

/* set on the desktop window by the process hosting it */
static const WCHAR desktop_host_propW[] =
    {'_','_','w','i','n','e','_','m','a','c','_','d','e','s','k','t','o','p','_','h','o','s','t',0};


/***********************************************************************
 *              in_remote_virtual_desktop
 *
 * Return TRUE in a process whose desktop is hosted by another process (the
 * explorer running the virtual desktop).
 */
static BOOL in_remote_virtual_desktop(void)
{
    if (desktop_host_window) return FALSE;
    if (remote_desktop < 0)
        remote_desktop = NtUserGetProp(NtUserGetDesktopWindow(), desktop_host_propW) != 0;
    return remote_desktop > 0;
}

bool macdrv_in_remote_virtual_desktop(void)
{
    return in_remote_virtual_desktop();
}


/***********************************************************************
 *              macdrv_map_desktop_host_input
 *
 * Convert an absolute mouse position reported for the desktop host window
 * from Wine screen coordinates to virtual desktop coordinates, and replace
 * *hwnd with the hosted top-level window under that point (or keep the
 * desktop window).  wineserver uses that window's desktop as the input
 * desktop, and win32u then finds the child under the point.  Can be called
 * from the Cocoa main thread.
 *
 * While a button is held, everything goes to the window where it was pressed,
 * as macOS does for separate windows.  Otherwise a window that is dragged
 * loses the mouse as soon as the pointer gets ahead of it.
 *
 * When the foreground thread has captured the mouse, it goes to the window
 * with the capture: wineserver only looks at the capture of the thread that
 * owns the window we pass.  Without this, a click on a window of another
 * thread doesn't close an open menu.
 */
bool macdrv_map_desktop_host_input(HWND *hwnd, UINT flags, int *x, int *y)
{
    static const UINT button_down = MOUSEEVENTF_LEFTDOWN | MOUSEEVENTF_RIGHTDOWN | MOUSEEVENTF_MIDDLEDOWN | MOUSEEVENTF_XDOWN;
    static const UINT button_up = MOUSEEVENTF_LEFTUP | MOUSEEVENTF_RIGHTUP | MOUSEEVENTF_MIDDLEUP | MOUSEEVENTF_XUP;
    static HWND pressed_hwnd;
    static UINT pressed;  /* MOUSEEVENTF_*DOWN flags of the buttons that are held */
    WineWindow *host = desktop_host_window;
    GUITHREADINFO info = { .cbSize = sizeof(info) };
    HWND hit;

    if (!host || !desktop_host_hwnd || *hwnd != desktop_host_hwnd) return false;

    *x -= desktop_host_origin.x;
    *y -= desktop_host_origin.y;
    if ((flags & button_down) && !(pressed & ~flags)) pressed = 0; /* in case we missed a release */
    if (pressed && NtUserIsWindow(pressed_hwnd)) *hwnd = pressed_hwnd;
    else if (NtUserGetGUIThreadInfo(0, &info) && info.hwndCapture)
    {
        *hwnd = info.hwndCapture;
        if (flags & button_down) pressed_hwnd = *hwnd;
    }
    else
    {
        if ((hit = macdrv_desktop_child_view_hwnd_at_point(host, CGPointMake(*x, *y)))) *hwnd = hit;
        if (flags & button_down) pressed_hwnd = *hwnd;
    }

    pressed |= flags & button_down;
    pressed &= ~((flags & button_up) >> 1);
    return true;
}


/***********************************************************************
 *              macdrv_is_virtual_desktop
 *
 * Return TRUE if this process created a virtual desktop and hosts it.
 */
bool macdrv_is_virtual_desktop(void)
{
    return virtual_desktop;
}


/***********************************************************************
 *              macdrv_forward_cursor_to_desktop_host
 *
 * In a process whose desktop is hosted by another process, send a cursor
 * change to the host.  System cursors go by name, in a global atom; other
 * cursors are shown as the arrow for now.  Returns false if not hosted.
 */
bool macdrv_forward_cursor_to_desktop_host(CFStringRef name, bool hidden)
{
    static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    static CFMutableDictionaryRef atoms;  /* cursor name -> atom, so that each is added once */
    RTL_ATOM atom = 0;

    if (!in_remote_virtual_desktop()) return false;

    if (!hidden)
    {
        CFNumberRef number;
        int value;

        if (!name) name = CFSTR("arrowCursor");

        pthread_mutex_lock(&mutex);
        if (!atoms) atoms = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks,
                                                      &kCFTypeDictionaryValueCallBacks);
        if ((number = CFDictionaryGetValue(atoms, name)) && CFNumberGetValue(number, kCFNumberIntType, &value))
            atom = value;
        else
        {
            WCHAR buffer[64];
            CFIndex len = min(CFStringGetLength(name), ARRAY_SIZE(buffer));

            CFStringGetCharacters(name, CFRangeMake(0, len), (UniChar *)buffer);
            if (!NtAddAtom(buffer, len * sizeof(WCHAR), &atom))
            {
                value = atom;
                number = CFNumberCreate(NULL, kCFNumberIntType, &value);
                CFDictionarySetValue(atoms, name, number);
                CFRelease(number);
            }
        }
        pthread_mutex_unlock(&mutex);
        if (!atom) return true;
    }

    NtUserPostMessage(NtUserGetDesktopWindow(), WM_MACDRV_DESKTOP_SET_CURSOR, hidden, atom);
    return true;
}


/**********************************************************************
 *              set_cursor_from_remote
 *
 * In the desktop process: show a cursor that a client process set.
 */
static void set_cursor_from_remote(BOOL hidden, RTL_ATOM atom)
{
    char buffer[sizeof(ATOM_BASIC_INFORMATION) + 64 * sizeof(WCHAR)];
    ATOM_BASIC_INFORMATION *info = (ATOM_BASIC_INFORMATION *)buffer;
    CFStringRef name;

    if (hidden)
    {
        macdrv_set_cursor(NULL, NULL);
        return;
    }
    if (NtQueryInformationAtom(atom, AtomBasicInformation, info, sizeof(buffer), NULL)) return;
    name = CFStringCreateWithCharacters(NULL, (UniChar *)info->Name, info->NameLength / sizeof(WCHAR));
    TRACE("cursor %s\n", debugstr_cf(name));
    macdrv_set_cursor(name, NULL);
    CFRelease(name);
}


/***********************************************************************
 *              macdrv_is_desktop_host
 *
 * Return TRUE if this process shows a virtual desktop in its host window.
 */
bool macdrv_is_desktop_host(void)
{
    return desktop_host_window != NULL;
}


/***********************************************************************
 *              CreateDesktop   (MACDRV.@)
 *
 * Called by win32u when explorer creates a named desktop with a size.
 * The host window itself is created along with the desktop window's
 * driver data, in macdrv_create_win_data().
 */
BOOL macdrv_CreateDesktop(const WCHAR *name, UINT width, UINT height)
{
    TRACE("%s %ux%u\n", debugstr_w(name), width, height);

    if (!width || !height) return FALSE;

    virtual_desktop = TRUE;
    virtual_desktop_width = width;
    virtual_desktop_height = height;
    return TRUE;
}


/***********************************************************************
 *              get_main_display_rect
 *
 * The main display, in Wine screen coordinates (pixels in Retina mode).
 */
static CGRect get_main_display_rect(void)
{
    return cgrect_win_from_mac(CGDisplayBounds(CGMainDisplayID()));
}


/***********************************************************************
 *              is_desktop_host_fullscreen
 *
 * A virtual desktop the size of the main display is shown in a macOS full
 * screen Space: there its content area is exactly the display.
 */
static BOOL is_desktop_host_fullscreen(const RECT *visible)
{
    CGRect main_rect = get_main_display_rect();

    return visible->right - visible->left == CGRectGetWidth(main_rect) &&
           visible->bottom - visible->top == CGRectGetHeight(main_rect);
}


/***********************************************************************
 *              get_desktop_host_features
 */
static struct macdrv_window_features get_desktop_host_features(const RECT *visible)
{
    struct macdrv_window_features wf = {0};

    wf.title_bar = TRUE;
    wf.close_button = TRUE;
    wf.minimize_button = TRUE;
    wf.shadow = TRUE;
    /* a maximize box without a resizable frame gives the green full screen
     * button but no resizing by dragging; losing it leaves full screen */
    if (is_desktop_host_fullscreen(visible)) wf.maximize_button = TRUE;
    return wf;
}


/***********************************************************************
 *              get_desktop_host_frame
 *
 * The host window keeps the virtual desktop's size but is placed by the
 * user, not by Wine: start it centered on the main display.
 */
static CGRect get_desktop_host_frame(const RECT *visible)
{
    CGRect main_rect = get_main_display_rect();
    CGFloat width = max(1, visible->right - visible->left);
    CGFloat height = max(1, visible->bottom - visible->top);

    if (is_desktop_host_fullscreen(visible)) return main_rect;
    return CGRectMake(floor(CGRectGetMidX(main_rect) - width / 2),
                      floor(CGRectGetMidY(main_rect) - height / 2),
                      width, height);
}


/***********************************************************************
 *              get_cocoa_window_features
 */
static struct macdrv_window_features get_cocoa_window_features(struct macdrv_win_data *data, DWORD style, DWORD ex_style)
{
    struct macdrv_window_features wf = {0};

    if (ex_style & WS_EX_NOACTIVATE) wf.prevents_app_activation = TRUE;
    if (EqualRect(&data->rects.window, &data->rects.visible)) return wf;

    return get_window_features_for_style(style, ex_style, data->shaped);
}


/*******************************************************************
 *              can_window_become_foreground
 *
 * Check if the specified window can become the foreground/key
 * window.
 */
static inline BOOL can_window_become_foreground(HWND hwnd)
{
    LONG style = NtUserGetWindowLongW(hwnd, GWL_STYLE);

    if (!(style & WS_VISIBLE)) return FALSE;
    if ((style & (WS_POPUP|WS_CHILD)) == WS_CHILD) return FALSE;
    if (hwnd == NtUserGetDesktopWindow()) return FALSE;
    return !(style & WS_DISABLED);
}


/***********************************************************************
 *              get_cocoa_window_state
 */
static void get_cocoa_window_state(struct macdrv_win_data *data,
                                   DWORD style, DWORD ex_style,
                                   struct macdrv_window_state* state)
{
    memset(state, 0, sizeof(*state));
    state->disabled = (style & WS_DISABLED) != 0;
    state->no_foreground = !can_window_become_foreground(data->hwnd);
    state->floating = (ex_style & WS_EX_TOPMOST) != 0;
    state->excluded_by_expose = state->excluded_by_cycle =
        (!(ex_style & WS_EX_APPWINDOW) &&
         (NtUserGetWindowRelative(data->hwnd, GW_OWNER) || (ex_style & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE))));
    if (IsRectEmpty(&data->rects.window))
        state->excluded_by_expose = TRUE;
    state->minimized = (style & WS_MINIMIZE) != 0;
    state->minimized_valid = state->minimized != data->minimized;
    state->maximized = (style & WS_MAXIMIZE) != 0;
}


/***********************************************************************
 *              constrain_window_frame
 *
 * Alter a window frame rectangle to fit within a) Cocoa's documented
 * limits, and b) sane sizes, like twice the desktop rect.
 */
static void constrain_window_frame(CGPoint* origin, CGSize* size)
{
    CGRect desktop_rect = macdrv_get_desktop_rect();
    int max_width, max_height;

    max_width = min(32000, 2 * CGRectGetWidth(desktop_rect));
    max_height = min(32000, 2 * CGRectGetHeight(desktop_rect));

    if (origin)
    {
        if (origin->x < -16000) origin->x = -16000;
        if (origin->y < -16000) origin->y = -16000;
        if (origin->x > 16000) origin->x = 16000;
        if (origin->y > 16000) origin->y = 16000;
    }
    if (size)
    {
        if (size->width > max_width) size->width = max_width;
        if (size->height > max_height) size->height = max_height;
    }
}


/***********************************************************************
 *              alloc_win_data
 */
static struct macdrv_win_data *alloc_win_data(HWND hwnd)
{
    struct macdrv_win_data *data;

    if ((data = calloc(1, sizeof(*data))))
    {
        data->hwnd = hwnd;
        pthread_mutex_lock(&win_data_mutex);
        if (!win_datas)
            win_datas = CFDictionaryCreateMutable(NULL, 0, NULL, NULL);
        CFDictionarySetValue(win_datas, hwnd, data);
    }
    return data;
}


/***********************************************************************
 *              get_win_data
 *
 * Lock and return the data structure associated with a window.
 */
struct macdrv_win_data *get_win_data(HWND hwnd)
{
    struct macdrv_win_data *data;

    if (!hwnd) return NULL;
    pthread_mutex_lock(&win_data_mutex);
    if (win_datas && (data = (struct macdrv_win_data*)CFDictionaryGetValue(win_datas, hwnd)))
        return data;
    pthread_mutex_unlock(&win_data_mutex);
    return NULL;
}


/***********************************************************************
 *              release_win_data
 *
 * Release the data returned by get_win_data.
 */
void release_win_data(struct macdrv_win_data *data)
{
    if (data) pthread_mutex_unlock(&win_data_mutex);
}


/***********************************************************************
 *              hide_client_view
 *
 * Hide the view that a client surface was drawn to, when the window is drawn with its window
 * surface again. Window surfaces are also flushed with the win32u user lock held, and other
 * threads take that one while they hold win_data_mutex. Waiting for the mutex here could
 * deadlock: when it's taken, let the thread of the window do this later.
 */
void hide_client_view(HWND hwnd)
{
    struct macdrv_win_data *data;

    if (pthread_mutex_trylock(&win_data_mutex))
    {
        NtUserPostMessage(hwnd, WM_MACDRV_HIDE_CLIENT_VIEW, 0, 0);
        return;
    }
    if (win_datas && (data = (struct macdrv_win_data*)CFDictionaryGetValue(win_datas, hwnd)) && data->client_view)
    {
        macdrv_set_view_hidden(data->client_view, TRUE);
        data->client_view = NULL;
    }
    pthread_mutex_unlock(&win_data_mutex);
}


/***********************************************************************
 *              macdrv_get_cocoa_window
 *
 * Return the Mac window associated with the full area of a window
 */
WineWindow *macdrv_get_cocoa_window(HWND hwnd, bool require_on_screen)
{
    struct macdrv_win_data *data = get_win_data(hwnd);
    WineWindow *ret = NULL;
    if (data && (data->on_screen || !require_on_screen))
        ret = data->cocoa_window;
    release_win_data(data);
    return ret;
}


/***********************************************************************
 *              set_cocoa_window_properties
 *
 * Set the window properties for a Cocoa window based on its Windows
 * properties.
 */
static void set_cocoa_window_properties(struct macdrv_win_data *data)
{
    DWORD style, ex_style;
    HWND owner;
    WineWindow *owner_win;
    struct macdrv_window_features wf;
    struct macdrv_window_state state;

    if (data->desktop_host)
    {
        wf = get_desktop_host_features(&data->rects.visible);
        macdrv_set_cocoa_window_features(data->cocoa_window, &wf);
        memset(&state, 0, sizeof(state));
        /* the host takes key status; keyboard input is routed to the focus by wineserver */
        macdrv_set_cocoa_window_state(data->cocoa_window, &state);
        return;
    }

    style = NtUserGetWindowLongW(data->hwnd, GWL_STYLE);
    ex_style = NtUserGetWindowLongW(data->hwnd, GWL_EXSTYLE);

    owner = NtUserGetWindowRelative(data->hwnd, GW_OWNER);
    if (owner)
        owner = NtUserGetAncestor(owner, GA_ROOT);
    owner_win = macdrv_get_cocoa_window(owner, TRUE);
    macdrv_set_cocoa_parent_window(data->cocoa_window, owner_win);

    wf = get_cocoa_window_features(data, style, ex_style);
    macdrv_set_cocoa_window_features(data->cocoa_window, &wf);

    get_cocoa_window_state(data, style, ex_style, &state);
    macdrv_set_cocoa_window_state(data->cocoa_window, &state);
    if (state.minimized_valid)
        data->minimized = state.minimized;
}


/***********************************************************************
 *              sync_window_region
 *
 * Update the window region.
 */
static void sync_window_region(struct macdrv_win_data *data, HRGN win_region)
{
    if (!data->cocoa_window) return;

    if (IsRectEmpty(&data->rects.window))  /* set an empty shape */
    {
        data->shaped = FALSE;
        TRACE("win %p/%p setting empty shape for zero-sized window\n", data->hwnd, data->cocoa_window);
        macdrv_set_window_shape(data->cocoa_window, &CGRectZero, 1);
        return;
    }

    /* use surface shape instead */
    macdrv_set_window_shape(data->cocoa_window, NULL, 0);
}


/***********************************************************************
 *              sync_window_opacity
 */
static void sync_window_opacity(struct macdrv_win_data *data, BYTE alpha,
                                BOOL per_pixel_alpha, DWORD flags)
{
    CGFloat opacity = 1.0;

    if (flags & LWA_ALPHA) opacity = alpha / 255.0;

    TRACE("setting window %p/%p alpha to %g\n", data->hwnd, data->cocoa_window, opacity);
    macdrv_set_window_alpha(data->cocoa_window, opacity);

    if (!data->per_pixel_alpha != !per_pixel_alpha)
    {
        TRACE("setting window %p/%p per-pixel-alpha to %d\n", data->hwnd, data->cocoa_window, per_pixel_alpha);
        macdrv_window_use_per_pixel_alpha(data->cocoa_window, per_pixel_alpha);
        data->per_pixel_alpha = per_pixel_alpha;
    }
}


/***********************************************************************
 *              sync_window_min_max_info
 */
static void sync_window_min_max_info(HWND hwnd)
{
    LONG style = NtUserGetWindowLongW(hwnd, GWL_STYLE);
    LONG exstyle = NtUserGetWindowLongW(hwnd, GWL_EXSTYLE);
    UINT dpi = NtUserGetWinMonitorDpi(hwnd, MDT_RAW_DPI);
    RECT win_rect, primary_monitor_rect;
    MINMAXINFO minmax;
    LONG adjustedStyle;
    INT xinc, yinc;
    WINDOWPLACEMENT wpl;
    HMONITOR monitor;
    struct macdrv_win_data *data;
    BOOL menu;

    TRACE("win %p\n", hwnd);

    if (!macdrv_get_cocoa_window(hwnd, FALSE)) return;

    NtUserGetWindowRect(hwnd, &win_rect, dpi);
    minmax.ptReserved.x = win_rect.left;
    minmax.ptReserved.y = win_rect.top;

    if ((style & WS_CAPTION) == WS_CAPTION)
        adjustedStyle = style & ~WS_BORDER; /* WS_CAPTION = WS_DLGFRAME | WS_BORDER */
    else
        adjustedStyle = style;

    primary_monitor_rect.left = primary_monitor_rect.top = 0;
    primary_monitor_rect.right = NtUserGetSystemMetrics(SM_CXSCREEN);
    primary_monitor_rect.bottom = NtUserGetSystemMetrics(SM_CYSCREEN);
    menu = ((style & WS_POPUP) && NtUserGetWindowLongPtrW(hwnd, GWLP_ID));
    NtUserAdjustWindowRect(&primary_monitor_rect, adjustedStyle, menu, exstyle, dpi);

    xinc = -primary_monitor_rect.left;
    yinc = -primary_monitor_rect.top;

    minmax.ptMaxSize.x = primary_monitor_rect.right - primary_monitor_rect.left;
    minmax.ptMaxSize.y = primary_monitor_rect.bottom - primary_monitor_rect.top;
    minmax.ptMaxPosition.x = -xinc;
    minmax.ptMaxPosition.y = -yinc;
    if (style & (WS_DLGFRAME | WS_BORDER))
    {
        minmax.ptMinTrackSize.x = NtUserGetSystemMetrics(SM_CXMINTRACK);
        minmax.ptMinTrackSize.y = NtUserGetSystemMetrics(SM_CYMINTRACK);
    }
    else
    {
        minmax.ptMinTrackSize.x = 2 * xinc;
        minmax.ptMinTrackSize.y = 2 * yinc;
    }
    minmax.ptMaxTrackSize.x = NtUserGetSystemMetrics(SM_CXMAXTRACK);
    minmax.ptMaxTrackSize.y = NtUserGetSystemMetrics(SM_CYMAXTRACK);

    wpl.length = sizeof(wpl);
    if (NtUserGetWindowPlacement(hwnd, &wpl) && (wpl.ptMaxPosition.x != -1 || wpl.ptMaxPosition.y != -1))
    {
        minmax.ptMaxPosition = wpl.ptMaxPosition;

        /* Convert from GetWindowPlacement's workspace coordinates to screen coordinates. */
        minmax.ptMaxPosition.x -= wpl.rcNormalPosition.left - win_rect.left;
        minmax.ptMaxPosition.y -= wpl.rcNormalPosition.top - win_rect.top;
    }

    TRACE("initial ptMaxSize %s ptMaxPosition %s ptMinTrackSize %s ptMaxTrackSize %s\n", wine_dbgstr_point(&minmax.ptMaxSize),
          wine_dbgstr_point(&minmax.ptMaxPosition), wine_dbgstr_point(&minmax.ptMinTrackSize), wine_dbgstr_point(&minmax.ptMaxTrackSize));

    send_message(hwnd, WM_GETMINMAXINFO, 0, (LPARAM)&minmax);

    TRACE("app's ptMaxSize %s ptMaxPosition %s ptMinTrackSize %s ptMaxTrackSize %s\n", wine_dbgstr_point(&minmax.ptMaxSize),
          wine_dbgstr_point(&minmax.ptMaxPosition), wine_dbgstr_point(&minmax.ptMinTrackSize), wine_dbgstr_point(&minmax.ptMaxTrackSize));

    /* if the app didn't change the values, adapt them for the window's monitor */
    if ((monitor = NtUserMonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY)))
    {
        MONITORINFO mon_info;
        RECT monitor_rect;

        mon_info.cbSize = sizeof(mon_info);
        NtUserGetMonitorInfo(monitor, &mon_info);

        if ((style & WS_MAXIMIZEBOX) && ((style & WS_CAPTION) == WS_CAPTION || !(style & WS_POPUP)))
            monitor_rect = mon_info.rcWork;
        else
            monitor_rect = mon_info.rcMonitor;

        if (minmax.ptMaxSize.x == primary_monitor_rect.right - primary_monitor_rect.left &&
            minmax.ptMaxSize.y == primary_monitor_rect.bottom - primary_monitor_rect.top)
        {
            minmax.ptMaxSize.x = (monitor_rect.right - monitor_rect.left) + 2 * xinc;
            minmax.ptMaxSize.y = (monitor_rect.bottom - monitor_rect.top) + 2 * yinc;
        }
        if (minmax.ptMaxPosition.x == -xinc && minmax.ptMaxPosition.y == -yinc)
        {
            minmax.ptMaxPosition.x = monitor_rect.left - xinc;
            minmax.ptMaxPosition.y = monitor_rect.top - yinc;
        }
    }

    minmax.ptMaxTrackSize.x = max(minmax.ptMaxTrackSize.x, minmax.ptMinTrackSize.x);
    minmax.ptMaxTrackSize.y = max(minmax.ptMaxTrackSize.y, minmax.ptMinTrackSize.y);

    TRACE("adjusted ptMaxSize %s ptMaxPosition %s ptMinTrackSize %s ptMaxTrackSize %s\n", wine_dbgstr_point(&minmax.ptMaxSize),
          wine_dbgstr_point(&minmax.ptMaxPosition), wine_dbgstr_point(&minmax.ptMinTrackSize), wine_dbgstr_point(&minmax.ptMaxTrackSize));

    if ((data = get_win_data(hwnd)) && data->cocoa_window)
    {
        RECT min_rect, max_rect;
        CGSize min_size, max_size;

        SetRect(&min_rect, 0, 0, minmax.ptMinTrackSize.x, minmax.ptMinTrackSize.y);
        min_rect = visible_rect_from_window(&data->rects, min_rect);
        min_size = CGSizeMake(min_rect.right - min_rect.left, min_rect.bottom - min_rect.top);

        if (minmax.ptMaxTrackSize.x == NtUserGetSystemMetrics(SM_CXMAXTRACK) &&
            minmax.ptMaxTrackSize.y == NtUserGetSystemMetrics(SM_CYMAXTRACK))
            max_size = CGSizeMake(CGFLOAT_MAX, CGFLOAT_MAX);
        else
        {
            SetRect(&max_rect, 0, 0, minmax.ptMaxTrackSize.x, minmax.ptMaxTrackSize.y);
            max_rect = visible_rect_from_window(&data->rects, max_rect);
            max_size = CGSizeMake(max_rect.right - max_rect.left, max_rect.bottom - max_rect.top);
        }

        constrain_window_frame(NULL, &max_size);

        TRACE("min_size (%g,%g) max_size (%g,%g)\n", min_size.width, min_size.height, max_size.width, max_size.height);
        macdrv_set_window_min_max_sizes(data->cocoa_window, min_size, max_size);
    }

    release_win_data(data);
}


/**********************************************************************
 *              create_cocoa_window
 *
 * Create the whole Mac window for a given window
 */
static void create_cocoa_window(struct macdrv_win_data *data)
{
    struct macdrv_thread_data *thread_data = macdrv_init_thread_data();
    WCHAR text[1024];
    struct macdrv_window_features wf;
    CGRect frame;
    DWORD style, ex_style;
    HRGN win_rgn;
    COLORREF key;
    BYTE alpha;
    DWORD layered_flags;

    if ((win_rgn = NtGdiCreateRectRgn(0, 0, 0, 0)) &&
        NtUserGetWindowRgnEx(data->hwnd, win_rgn, 0) == ERROR)
    {
        NtGdiDeleteObjectApp(win_rgn);
        win_rgn = 0;
    }
    data->shaped = (win_rgn != 0);

    style = NtUserGetWindowLongW(data->hwnd, GWL_STYLE);
    ex_style = NtUserGetWindowLongW(data->hwnd, GWL_EXSTYLE);

    wf = get_cocoa_window_features(data, style, ex_style);

    frame = cgrect_from_rect(data->rects.visible);
    constrain_window_frame(&frame.origin, &frame.size);
    if (frame.size.width < 1 || frame.size.height < 1)
        frame.size.width = frame.size.height = 1;

    TRACE("creating %p window %s whole %s client %s\n", data->hwnd, wine_dbgstr_rect(&data->rects.window),
          wine_dbgstr_rect(&data->rects.visible), wine_dbgstr_rect(&data->rects.client));

    data->cocoa_window = macdrv_create_cocoa_window(&wf, frame, data->hwnd, thread_data->queue);
    if (!data->cocoa_window) goto done;

    set_cocoa_window_properties(data);

    /* set the window text */
    if (!NtUserInternalGetWindowText(data->hwnd, text, ARRAY_SIZE(text))) text[0] = 0;
    macdrv_set_cocoa_window_title(data->cocoa_window, text, wcslen(text));

    /* set the window region */
    if (win_rgn || IsRectEmpty(&data->rects.window)) sync_window_region(data, win_rgn);

    /* set the window opacity */
    if (!NtUserGetLayeredWindowAttributes(data->hwnd, &key, &alpha, &layered_flags)) layered_flags = 0;
    sync_window_opacity(data, alpha, FALSE, layered_flags);

done:
    if (win_rgn) NtGdiDeleteObjectApp(win_rgn);
}


/**********************************************************************
 *              destroy_cocoa_window
 *
 * Destroy the whole Mac window for a given window.
 */
static void destroy_cocoa_window(struct macdrv_win_data *data)
{
    if (!data->cocoa_window) return;

    TRACE("win %p Cocoa win %p\n", data->hwnd, data->cocoa_window);

    macdrv_destroy_cocoa_window(data->cocoa_window);
    data->cocoa_window = 0;
    data->on_screen = FALSE;
}


/**********************************************************************
 *              set_main_thread_desktop
 *
 * Runs on the Cocoa main thread, which reports input and app activation
 * and looks up windows such as the clipboard manager.  In the process
 * hosting a virtual desktop it must use that desktop, not the one the
 * process started on, or merely looking would create the latter.
 */
static void set_main_thread_desktop(void *arg)
{
    HDESK desktop = arg;

    if (!NtUserSetThreadDesktop(desktop))
        WARN("failed to move the main thread to desktop %p\n", desktop);
    else
        TRACE("main thread now on desktop %p\n", desktop);
}


/**********************************************************************
 *              create_desktop_host
 *
 * Create the Cocoa window that shows the desktop window in virtual
 * desktop mode.  It is an ordinary WineWindow whose hwnd is the desktop
 * window, so the desktop's window surface and title flow through the
 * usual paths.
 */
static void create_desktop_host(struct macdrv_win_data *data)
{
    struct macdrv_thread_data *thread_data = macdrv_init_thread_data();
    struct macdrv_window_features wf = get_desktop_host_features(&data->rects.visible);
    CGRect frame = get_desktop_host_frame(&data->rects.visible);
    WCHAR text[1024];

    TRACE("creating desktop host for %p, frame %s\n", data->hwnd, wine_dbgstr_cgrect(frame));

    data->cocoa_window = macdrv_create_cocoa_window(&wf, frame, data->hwnd, thread_data->queue);
    if (!data->cocoa_window)
    {
        ERR("failed to create the virtual desktop host window\n");
        return;
    }
    data->desktop_host = TRUE;
    desktop_host_window = data->cocoa_window;
    desktop_host_hwnd = data->hwnd;
    desktop_host_origin = frame.origin;
    NtUserSetProp(data->hwnd, desktop_host_propW, (HANDLE)1);
    macdrv_call_on_main_thread(set_main_thread_desktop, NtUserGetThreadDesktop(GetCurrentThreadId()));

    set_cocoa_window_properties(data);

    if (!NtUserInternalGetWindowText(data->hwnd, text, ARRAY_SIZE(text))) text[0] = 0;
    macdrv_set_cocoa_window_title(data->cocoa_window, text, wcslen(text));
}


/**********************************************************************
 *              create_desktop_child_view
 *
 * In virtual desktop mode, top-level windows are views in the host.
 */
static void create_desktop_child_view(struct macdrv_win_data *data)
{
    data->desktop_view = macdrv_create_desktop_child_view(desktop_host_window, data->hwnd);
    if (!data->desktop_view) return;
    macdrv_set_desktop_child_view_rect(data->desktop_view, cgrect_from_rect(data->rects.visible));
    TRACE("win %p view %p rect %s\n", data->hwnd, data->desktop_view, wine_dbgstr_rect(&data->rects.visible));
}


/**********************************************************************
 *              sync_desktop_view_order
 *
 * Restack the hosted views to match Wine's z-order of top-level windows.
 */
static void sync_desktop_view_order(void)
{
    WineDesktopChildView *views[512];
    unsigned int count = 0, i;
    HWND hwnd;

    if (!desktop_host_window) return;

    /* GW_CHILD of the desktop is the topmost window */
    for (hwnd = NtUserGetWindowRelative(NtUserGetDesktopWindow(), GW_CHILD);
         hwnd && count < ARRAY_SIZE(views);
         hwnd = NtUserGetWindowRelative(hwnd, GW_HWNDNEXT))
    {
        struct macdrv_win_data *data = get_win_data(hwnd);
        WineDesktopChildView *view = data ? data->desktop_view : NULL;
        release_win_data(data);

        if (!view && remote_views)
        {
            pthread_mutex_lock(&win_data_mutex);
            view = (WineDesktopChildView *)CFDictionaryGetValue(remote_views, hwnd);
            pthread_mutex_unlock(&win_data_mutex);
        }
        if (view) views[count++] = view;
    }

    /* reverse into bottom-to-top order */
    for (i = 0; i < count / 2; i++)
    {
        WineDesktopChildView *tmp = views[i];
        views[i] = views[count - 1 - i];
        views[count - 1 - i] = tmp;
    }
    macdrv_order_desktop_child_views(desktop_host_window, views, count);
}


/**********************************************************************
 *              create_remote_desktop_layer
 *
 * In a process whose desktop is hosted elsewhere: export a layer for a
 * top-level window and tell the host about it.
 */
static void create_remote_desktop_layer(struct macdrv_win_data *data)
{
    unsigned int context_id = 0;

    macdrv_init_thread_data();  /* as for a Cocoa window: the thread gets an event queue */
    data->remote_layer = macdrv_create_remote_desktop_layer(&context_id);
    if (!data->remote_layer)
    {
        WARN("failed to export a layer for %p\n", data->hwnd);
        return;
    }
    macdrv_set_remote_desktop_layer_size(data->remote_layer,
        CGSizeMake(data->rects.visible.right - data->rects.visible.left,
                   data->rects.visible.bottom - data->rects.visible.top));
    TRACE("win %p remote layer %p context %u\n", data->hwnd, data->remote_layer, context_id);
    NtUserPostMessage(NtUserGetDesktopWindow(), WM_MACDRV_DESKTOP_ADD_REMOTE, (WPARAM)data->hwnd, context_id);
}


static void remove_desktop_remote_view(HWND hwnd);

/**********************************************************************
 *              update_desktop_remote_view
 *
 * In the desktop process: bring the view of another process's window in
 * line with the window's current state, read from the server.
 */
static void update_desktop_remote_view(HWND hwnd)
{
    WineDesktopChildView *view = NULL;
    DWORD style;
    RECT rect;
    BOOL visible;

    if (!remote_views) return;
    pthread_mutex_lock(&win_data_mutex);
    view = (WineDesktopChildView *)CFDictionaryGetValue(remote_views, hwnd);
    pthread_mutex_unlock(&win_data_mutex);
    if (!view) return;

    if (!NtUserGetWindowRect(hwnd, &rect, NtUserGetWinMonitorDpi(hwnd, MDT_DEFAULT)))
    {
        /* the window is gone; its process may have died without telling us */
        remove_desktop_remote_view(hwnd);
        return;
    }
    style = NtUserGetWindowLongW(hwnd, GWL_STYLE);
    visible = (style & (WS_VISIBLE | WS_MINIMIZE)) == WS_VISIBLE;

    TRACE("win %p view %p rect %s visible %d\n", hwnd, view, wine_dbgstr_rect(&rect), visible);
    macdrv_set_desktop_child_view_rect(view, cgrect_from_rect(rect));
    macdrv_set_desktop_child_view_hidden(view, !visible);
    sync_desktop_view_order();
}


/**********************************************************************
 *              remove_desktop_remote_view
 */
static void remove_desktop_remote_view(HWND hwnd)
{
    WineDesktopChildView *view = NULL;

    if (!remote_views) return;
    pthread_mutex_lock(&win_data_mutex);
    if ((view = (WineDesktopChildView *)CFDictionaryGetValue(remote_views, hwnd)))
        CFDictionaryRemoveValue(remote_views, hwnd);
    pthread_mutex_unlock(&win_data_mutex);

    TRACE("win %p view %p\n", hwnd, view);
    if (view) macdrv_destroy_desktop_child_view(view);
}


/**********************************************************************
 *              add_desktop_remote_view
 */
static void add_desktop_remote_view(HWND hwnd, unsigned int context_id)
{
    WineDesktopChildView *view;

    if (!desktop_host_window || !context_id) return;

    remove_desktop_remote_view(hwnd);
    if (!(view = macdrv_create_desktop_remote_view(desktop_host_window, hwnd, context_id))) return;

    pthread_mutex_lock(&win_data_mutex);
    if (!remote_views) remote_views = CFDictionaryCreateMutable(NULL, 0, NULL, NULL);
    CFDictionarySetValue(remote_views, hwnd, view);
    pthread_mutex_unlock(&win_data_mutex);

    TRACE("win %p view %p context %u\n", hwnd, view, context_id);
    update_desktop_remote_view(hwnd);
}


/**********************************************************************
 *              create_top_level_window
 *
 * Give a window that is (now) a child of the desktop its Mac representation.
 */
static void create_top_level_window(struct macdrv_win_data *data)
{
    if (desktop_host_window) create_desktop_child_view(data);
    else if (in_remote_virtual_desktop()) create_remote_desktop_layer(data);
    else create_cocoa_window(data);
}


/**********************************************************************
 *              destroy_top_level_window
 */
static void destroy_top_level_window(struct macdrv_win_data *data)
{
    destroy_cocoa_window(data);
    if (data->desktop_view)
    {
        macdrv_destroy_desktop_child_view(data->desktop_view);
        data->desktop_view = NULL;
    }
    if (data->remote_layer)
    {
        NtUserPostMessage(NtUserGetDesktopWindow(), WM_MACDRV_DESKTOP_REMOVE_REMOTE, (WPARAM)data->hwnd, 0);
        macdrv_destroy_remote_desktop_layer(data->remote_layer);
        data->remote_layer = NULL;
    }
    data->on_screen = FALSE;
}


/***********************************************************************
 *              macdrv_create_win_data
 *
 * Create a Mac data window structure for an existing window.
 */
static struct macdrv_win_data *macdrv_create_win_data(HWND hwnd, const struct window_rects *rects)
{
    struct macdrv_win_data *data;
    HWND parent;

    if (NtUserGetWindowThread(hwnd, NULL) != GetCurrentThreadId()) return NULL;

    if (!(parent = NtUserGetAncestor(hwnd, GA_PARENT)))  /* desktop */
    {
        macdrv_init_thread_data();
        if (!virtual_desktop || hwnd != NtUserGetDesktopWindow()) return NULL;
        if (NtUserGetProp(hwnd, desktop_host_propW))
        {
            /* another explorer already hosts this desktop: be one of its clients */
            TRACE("desktop %p is hosted by another process\n", hwnd);
            virtual_desktop = FALSE;
            return NULL;
        }

        if (!(data = alloc_win_data(hwnd))) return NULL;
        data->rects = *rects;
        create_desktop_host(data);
        TRACE("desktop %p/%p window %s\n", hwnd, data->cocoa_window, wine_dbgstr_rect(&data->rects.window));
        return data;
    }

    if (!(data = alloc_win_data(hwnd))) return NULL;
    data->rects = *rects;

    if (parent == NtUserGetDesktopWindow())
        create_top_level_window(data);

    TRACE("win %p/%p window %s whole %s client %s\n",
           hwnd, data->cocoa_window, wine_dbgstr_rect(&data->rects.window),
           wine_dbgstr_rect(&data->rects.visible), wine_dbgstr_rect(&data->rects.client));
    return data;
}


/**********************************************************************
 *              is_owned_by
 */
static BOOL is_owned_by(HWND hwnd, HWND maybe_owner)
{
    while (1)
    {
        HWND hwnd2 = NtUserGetWindowRelative(hwnd, GW_OWNER);
        if (!hwnd2)
            hwnd2 = NtUserGetAncestor(hwnd, GA_ROOT);
        if (!hwnd2 || hwnd2 == hwnd)
            break;
        if (hwnd2 == maybe_owner)
            return TRUE;
        hwnd = hwnd2;
    }

    return FALSE;
}


/**********************************************************************
 *              is_all_the_way_front
 */
static BOOL is_all_the_way_front(HWND hwnd)
{
    BOOL topmost = (NtUserGetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    HWND prev = hwnd;

    while ((prev = NtUserGetWindowRelative(prev, GW_HWNDPREV)))
    {
        if (!topmost && (NtUserGetWindowLongW(prev, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0)
            return TRUE;
        if (!is_owned_by(prev, hwnd))
            return FALSE;
    }

    return TRUE;
}


/***********************************************************************
 *              set_focus
 */
static void set_focus(HWND hwnd, BOOL raise)
{
    struct macdrv_win_data *data;

    if (!(hwnd = NtUserGetAncestor(hwnd, GA_ROOT))) return;

    if (raise && hwnd == NtUserGetForegroundWindow() && hwnd != NtUserGetDesktopWindow() && !is_all_the_way_front(hwnd))
        NtUserSetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);

    if (!(data = get_win_data(hwnd))) return;

    if (data->cocoa_window && data->on_screen)
    {
        BOOL activate = activate_on_focus_time && (NtGetTickCount() - activate_on_focus_time < 2000);
        /* Set Mac focus */
        macdrv_give_cocoa_window_focus(data->cocoa_window, activate);
        activate_on_focus_time = 0;
    }

    release_win_data(data);
}

/***********************************************************************
 *              show_window
 */
static void show_window(struct macdrv_win_data *data)
{
    HWND prev = NULL;
    HWND next = NULL;
    WineWindow *prev_window = NULL;
    WineWindow *next_window = NULL;
    BOOL activate = FALSE;
    GUITHREADINFO info;

    /* find window that this one must be after */
    prev = NtUserGetWindowRelative(data->hwnd, GW_HWNDPREV);
    while (prev && !((NtUserGetWindowLongW(prev, GWL_STYLE) & (WS_VISIBLE | WS_MINIMIZE)) == WS_VISIBLE &&
                     (prev_window = macdrv_get_cocoa_window(prev, TRUE))))
        prev = NtUserGetWindowRelative(prev, GW_HWNDPREV);
    if (!prev_window)
    {
        /* find window that this one must be before */
        next = NtUserGetWindowRelative(data->hwnd, GW_HWNDNEXT);
        while (next && !((NtUserGetWindowLongW(next, GWL_STYLE) & (WS_VISIBLE | WS_MINIMIZE)) == WS_VISIBLE &&
                         (next_window = macdrv_get_cocoa_window(next, TRUE))))
            next = NtUserGetWindowRelative(next, GW_HWNDNEXT);
    }

    TRACE("win %p/%p below %p/%p above %p/%p\n",
          data->hwnd, data->cocoa_window, prev, prev_window, next, next_window);

    if (!prev_window)
        activate = activate_on_focus_time && (NtGetTickCount() - activate_on_focus_time < 2000);
    macdrv_order_cocoa_window(data->cocoa_window, prev_window, next_window, activate);
    data->on_screen = TRUE;

    info.cbSize = sizeof(info);
    if (NtUserGetGUIThreadInfo(NtUserGetWindowThread(data->hwnd, NULL), &info) && info.hwndFocus &&
        (data->hwnd == info.hwndFocus || NtUserIsChild(data->hwnd, info.hwndFocus)))
        set_focus(info.hwndFocus, FALSE);
    if (activate)
        activate_on_focus_time = 0;
}


/***********************************************************************
 *              hide_window
 */
static void hide_window(struct macdrv_win_data *data)
{
    TRACE("win %p/%p\n", data->hwnd, data->cocoa_window);

    if (data->cocoa_window)
        macdrv_hide_cocoa_window(data->cocoa_window);
    data->on_screen = FALSE;
}


/***********************************************************************
 *              get_region_data
 *
 * Calls GetRegionData on the given region and converts the rectangle
 * array to CGRect format. The returned buffer must be freed by caller.
 * If hdc_lptodp is not 0, the rectangles are converted through LPtoDP.
 */
RGNDATA *get_region_data(HRGN hrgn, HDC hdc_lptodp)
{
    RGNDATA *data;
    DWORD size;
    int i;
    RECT *rect;
    CGRect *cgrect;

    if (!hrgn || !(size = NtGdiGetRegionData(hrgn, 0, NULL))) return NULL;
    if (sizeof(CGRect) > sizeof(RECT))
    {
        /* add extra size for CGRect array */
        int count = (size - sizeof(RGNDATAHEADER)) / sizeof(RECT);
        size += count * (sizeof(CGRect) - sizeof(RECT));
    }
    if (!(data = malloc(size))) return NULL;
    if (!NtGdiGetRegionData(hrgn, size, data))
    {
        free(data);
        return NULL;
    }

    rect = (RECT *)data->Buffer;
    cgrect = (CGRect *)data->Buffer;
    if (hdc_lptodp)  /* map to device coordinates */
    {
        NtGdiTransformPoints(hdc_lptodp, (POINT *)rect, (POINT *)rect,
                             data->rdh.nCount * 2, NtGdiLPtoDP);
        for (i = 0; i < data->rdh.nCount; i++)
        {
            if (rect[i].right < rect[i].left)
            {
                INT tmp = rect[i].right;
                rect[i].right = rect[i].left;
                rect[i].left = tmp;
            }
            if (rect[i].bottom < rect[i].top)
            {
                INT tmp = rect[i].bottom;
                rect[i].bottom = rect[i].top;
                rect[i].top = tmp;
            }
        }
    }

    if (sizeof(CGRect) > sizeof(RECT))
    {
        /* need to start from the end */
        for (i = data->rdh.nCount-1; i >= 0; i--)
            cgrect[i] = cgrect_from_rect(rect[i]);
    }
    else
    {
        for (i = 0; i < data->rdh.nCount; i++)
            cgrect[i] = cgrect_from_rect(rect[i]);
    }
    return data;
}


/***********************************************************************
 *              sync_window_position
 *
 * Synchronize the Mac window position with the Windows one
 */
static void sync_window_position(struct macdrv_win_data *data, UINT swp_flags, const struct window_rects *old_rects)
{
    CGRect frame = cgrect_from_rect(data->rects.visible);

    if (data->desktop_host)
    {
        CGRect host_frame;

        /* the user places the host; when the desktop changes size (startup,
         * display mode changes) center it again on the main display */
        macdrv_get_cocoa_window_frame(data->cocoa_window, &host_frame);
        if (!data->on_screen || !CGSizeEqualToSize(host_frame.size, frame.size))
        {
            host_frame = get_desktop_host_frame(&data->rects.visible);
            /* the frame comes and goes as the desktop enters or leaves full screen */
            set_cocoa_window_properties(data);
            /* the desktop changed size: have explorer paint the background
             * over the whole new area, or the uncovered part stays black */
            if (data->on_screen)
                NtUserRedrawWindow(data->hwnd, NULL, 0, RDW_INVALIDATE | RDW_ERASE);
        }
        constrain_window_frame(NULL, &host_frame.size);
        if (host_frame.size.width < 1 || host_frame.size.height < 1)
            host_frame.size.width = host_frame.size.height = 1;
        macdrv_set_cocoa_window_frame(data->cocoa_window, &host_frame);
        desktop_host_origin = host_frame.origin;
        /* decide on full screen once the size has settled (explorer resizes the
         * desktop more than once while starting) */
        if (data->on_screen) NtUserPostMessage(data->hwnd, WM_MACDRV_DESKTOP_SYNC_FULLSCREEN, 0, 0);
        TRACE("desktop %p/%p rect %s host frame %s\n", data->hwnd, data->cocoa_window,
              wine_dbgstr_rect(&data->rects.visible), wine_dbgstr_cgrect(host_frame));
        return;
    }

    if (data->cocoa_window)
    {
        if (data->minimized) return;

        constrain_window_frame(&frame.origin, &frame.size);
        if (frame.size.width < 1 || frame.size.height < 1)
            frame.size.width = frame.size.height = 1;

        macdrv_set_cocoa_window_frame(data->cocoa_window, &frame);
    }

    if (old_rects &&
        (IsRectEmpty(&old_rects->window) != IsRectEmpty(&data->rects.window) ||
         old_rects->window.left - old_rects->visible.left != data->rects.window.left - data->rects.visible.left ||
         old_rects->window.top - old_rects->visible.top != data->rects.window.top - data->rects.visible.top))
        sync_window_region(data, (HRGN)1);

    TRACE("win %p/%p whole_rect %s frame %s\n", data->hwnd, data->cocoa_window,
          wine_dbgstr_rect(&data->rects.visible), wine_dbgstr_cgrect(frame));

    if (data->cocoa_window && data->on_screen && (!(swp_flags & SWP_NOZORDER) || (swp_flags & SWP_SHOWWINDOW)))
        show_window(data);
}


/**********************************************************************
 *              activate_on_following_focus
 */
void activate_on_following_focus(void)
{
    activate_on_focus_time = NtGetTickCount();
    if (!activate_on_focus_time) activate_on_focus_time = 1;
}


/***********************************************************************
 *              set_app_icon
 */
static void set_app_icon(void)
{
    CFArrayRef images = create_app_icon_images();
    if (images)
    {
        macdrv_set_application_icon(images);
        CFRelease(images);
    }
}


/**********************************************************************
 *		        set_capture_window_for_move
 */
static BOOL set_capture_window_for_move(HWND hwnd)
{
    HWND previous = 0;
    BOOL ret;

    SERVER_START_REQ(set_capture_window)
    {
        req->handle = wine_server_user_handle(hwnd);
        req->flags  = CAPTURE_MOVESIZE;
        if ((ret = !wine_server_call_err(req)))
        {
            previous = wine_server_ptr_handle(reply->previous);
            hwnd = wine_server_ptr_handle(reply->full_handle);
        }
    }
    SERVER_END_REQ;

    if (ret)
    {
        macdrv_SetCapture(NtUserGetAncestor(hwnd, GA_ROOT), GUI_INMOVESIZE, NtUserGetAncestor(previous, GA_ROOT));

        if (previous && previous != hwnd)
            send_message(previous, WM_CAPTURECHANGED, 0, (LPARAM)hwnd);
    }
    return ret;
}


static HMONITOR monitor_from_point(POINT pt, UINT flags)
{
    RECT rect;

    SetRect(&rect, pt.x, pt.y, pt.x + 1, pt.y + 1);
    return NtUserMonitorFromRect(&rect, flags);
}


/***********************************************************************
 *              move_window
 *
 * Based on user32's WINPOS_SysCommandSizeMove() specialized just for
 * moving top-level windows and enforcing Mac-style constraints like
 * keeping the top of the window within the work area.
 */
static LRESULT move_window(HWND hwnd, WPARAM wparam)
{
    UINT dpi = NtUserGetWinMonitorDpi(hwnd, MDT_DEFAULT);
    MSG msg;
    RECT origRect, movedRect, desktopRect;
    int hittest = (int)(wparam & 0x0f);
    POINT capturePoint;
    LONG style = NtUserGetWindowLongW(hwnd, GWL_STYLE);
    BOOL moved = FALSE;
    DWORD dwPoint = NtUserGetMessagePos();
    INT captionHeight;
    HMONITOR mon = 0;
    MONITORINFO info;

    if ((style & (WS_MINIMIZE | WS_MAXIMIZE)) || !IsWindowVisible(hwnd)) return -1;
    if (hittest && hittest != HTCAPTION) return -1;

    capturePoint.x = (short)LOWORD(dwPoint);
    capturePoint.y = (short)HIWORD(dwPoint);
    NtUserClipCursor(NULL);

    TRACE("hwnd %p hittest %d, pos %d,%d\n", hwnd, hittest, capturePoint.x, capturePoint.y);

    origRect.left = origRect.right = origRect.top = origRect.bottom = 0;
    if (NtUserAdjustWindowRect(&origRect, style, FALSE, NtUserGetWindowLongW(hwnd, GWL_EXSTYLE), dpi))
        captionHeight = -origRect.top;
    else
        captionHeight = 0;

    NtUserGetWindowRect(hwnd, &origRect, NtUserGetWinMonitorDpi(hwnd, MDT_DEFAULT));
    movedRect = origRect;

    if (!hittest)
    {
        /* Move pointer to the center of the caption */
        RECT rect = origRect;

        /* Note: to be exactly centered we should take the different types
         * of border into account, but it shouldn't make more than a few pixels
         * of difference so let's not bother with that */
        rect.top += NtUserGetSystemMetrics(SM_CYBORDER);
        if (style & WS_SYSMENU)
            rect.left += NtUserGetSystemMetrics(SM_CXSIZE) + 1;
        if (style & WS_MINIMIZEBOX)
            rect.right -= NtUserGetSystemMetrics(SM_CXSIZE) + 1;
        if (style & WS_MAXIMIZEBOX)
            rect.right -= NtUserGetSystemMetrics(SM_CXSIZE) + 1;
        capturePoint.x = (rect.right + rect.left) / 2;
        capturePoint.y = rect.top + NtUserGetSystemMetrics(SM_CYSIZE)/2;

        NtUserSetCursorPos(capturePoint.x, capturePoint.y);
        send_message(hwnd, WM_SETCURSOR, (WPARAM)hwnd, MAKELONG(HTCAPTION, WM_MOUSEMOVE));
    }

    desktopRect = rect_from_cgrect(macdrv_get_desktop_rect());
    mon = monitor_from_point(capturePoint, MONITOR_DEFAULTTONEAREST);
    info.cbSize = sizeof(info);
    if (mon && !NtUserGetMonitorInfo(mon, &info))
        mon = 0;

    /* repaint the window before moving it around */
    NtUserRedrawWindow(hwnd, NULL, 0, RDW_UPDATENOW | RDW_ALLCHILDREN);

    send_message(hwnd, WM_ENTERSIZEMOVE, 0, 0);
    set_capture_window_for_move(hwnd);

    while(1)
    {
        POINT pt;
        int dx = 0, dy = 0;
        HMONITOR newmon;

        if (!NtUserGetMessage(&msg, 0, 0, 0)) break;
        if (NtUserCallMsgFilter(&msg, MSGF_SIZE)) continue;

        /* Exit on button-up, Return, or Esc */
        if (msg.message == WM_LBUTTONUP ||
            (msg.message == WM_KEYDOWN && (msg.wParam == VK_RETURN || msg.wParam == VK_ESCAPE)))
            break;

        if (msg.message != WM_KEYDOWN && msg.message != WM_MOUSEMOVE)
        {
            NtUserTranslateMessage(&msg, 0);
            NtUserDispatchMessage(&msg);
            continue;  /* We are not interested in other messages */
        }

        pt = msg.pt;

        if (msg.message == WM_KEYDOWN) switch(msg.wParam)
        {
        case VK_UP:    pt.y -= 8; break;
        case VK_DOWN:  pt.y += 8; break;
        case VK_LEFT:  pt.x -= 8; break;
        case VK_RIGHT: pt.x += 8; break;
        }

        pt.x = max(pt.x, desktopRect.left);
        pt.x = min(pt.x, desktopRect.right - 1);
        pt.y = max(pt.y, desktopRect.top);
        pt.y = min(pt.y, desktopRect.bottom - 1);

        if ((newmon = monitor_from_point(pt, MONITOR_DEFAULTTONULL)) && newmon != mon)
        {
            if (NtUserGetMonitorInfo(newmon, &info))
                mon = newmon;
            else
                mon = 0;
        }

        if (mon)
        {
            /* wineserver clips the cursor position to the virtual desktop rect but,
               if the display configuration is non-rectangular, that could still
               leave the logical cursor position outside of any display.  The window
               could keep moving as you push the cursor against a display edge, even
               though the visible cursor doesn't keep moving. The following keeps
               the window movement in sync with the visible cursor. */
            pt.x = max(pt.x, info.rcMonitor.left);
            pt.x = min(pt.x, info.rcMonitor.right - 1);
            pt.y = max(pt.y, info.rcMonitor.top);
            pt.y = min(pt.y, info.rcMonitor.bottom - 1);

            /* Assuming that dx will be calculated below as pt.x - capturePoint.x,
               dy will be pt.y - capturePoint.y, and movedRect will be offset by those,
               we want to enforce these constraints:
                    movedRect.left + dx < info.rcWork.right
                    movedRect.right + dx > info.rcWork.left
                    movedRect.top + captionHeight + dy < info.rcWork.bottom
                    movedRect.bottom + dy > info.rcWork.top
                    movedRect.top + dy >= info.rcWork.top
               The first four keep at least one edge barely in the work area.
               The last keeps the top (i.e. the title bar) in the work area.
               The fourth is redundant with the last, so can be ignored.

               Substituting for dx and dy and rearranging gives us...
             */
            pt.x = min(pt.x, info.rcWork.right - 1 + capturePoint.x - movedRect.left);
            pt.x = max(pt.x, info.rcWork.left + 1 + capturePoint.x - movedRect.right);
            pt.y = min(pt.y, info.rcWork.bottom - 1 + capturePoint.y - movedRect.top - captionHeight);
            pt.y = max(pt.y, info.rcWork.top + capturePoint.y - movedRect.top);
        }

        dx = pt.x - capturePoint.x;
        dy = pt.y - capturePoint.y;

        if (dx || dy)
        {
            moved = TRUE;

            if (msg.message == WM_KEYDOWN) NtUserSetCursorPos(pt.x, pt.y);
            else
            {
                OffsetRect(&movedRect, dx, dy);
                capturePoint = pt;

                send_message(hwnd, WM_MOVING, 0, (LPARAM)&movedRect);
                set_window_pos(hwnd, 0, movedRect.left, movedRect.top, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOZORDER);
            }
        }
    }

    set_capture_window_for_move(0);

    send_message(hwnd, WM_EXITSIZEMOVE, 0, 0);
    send_message(hwnd, WM_SETVISIBLE, TRUE, 0L);

    /* if the move is canceled, restore the previous position */
    if (moved && msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE)
    {
        set_window_pos(hwnd, 0, origRect.left, origRect.top, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOZORDER);
    }

    return 0;
}


/***********************************************************************
 *              perform_inactive_window_command
 */
static void perform_inactive_window_command(HWND hwnd, WORD command, WORD hittest)
{
    LRESULT ma;

    TRACE("win %p command 0x%04x hittest 0x%04x\n", hwnd, command, hittest);

    ma = send_message(hwnd, WM_MOUSEACTIVATE, (WPARAM)NtUserGetAncestor(hwnd, GA_ROOT),
                      MAKELPARAM(hittest, WM_NCLBUTTONDOWN));
    switch (ma)
    {
        case MA_NOACTIVATEANDEAT:
        case MA_ACTIVATEANDEAT:
            TRACE("not changing win %p mouse-activate result %ld\n", hwnd, ma);
            return;
        case MA_NOACTIVATE:
            break;
        case MA_ACTIVATE:
        case 0:
            NtUserSetActiveWindow(hwnd);
            break;
        default:
            WARN("unknown WM_MOUSEACTIVATE code %ld\n", ma);
            break;
    }

    TRACE("changing win %p\n", hwnd);
    NtUserPostMessage(hwnd, WM_SYSCOMMAND, command, 0);
}


/***********************************************************************
 *              perform_window_command
 */
static void perform_window_command(HWND hwnd, unsigned int style_any, unsigned int style_none, WORD command, WORD hittest)
{
    unsigned int style;

    TRACE("win %p style_any 0x%08x style_none 0x%08x command 0x%04x hittest 0x%04x\n",
          hwnd, style_any, style_none, command, hittest);

    style = NtUserGetWindowLongW(hwnd, GWL_STYLE);
    if ((style_any && !(style & style_any)) || (style & (WS_DISABLED | style_none)))
    {
        TRACE("not changing win %p style 0x%08x\n", hwnd, style);
        return;
    }

    if (get_active_window(NtUserGetWindowThread(hwnd, NULL)) != hwnd)
    {
        NtUserPostMessage(hwnd, WM_MACDRV_INACTIVE_WINDOW_COMMAND, command, hittest);
        return;
    }

    TRACE("changing win %p\n", hwnd);
    NtUserPostMessage(hwnd, WM_SYSCOMMAND, command, 0);
}

/* remove the layer of a hosted window's OpenGL client surface */
static void remove_hosted_gl_layer(struct macdrv_client_surface *surface)
{
    struct macdrv_win_data *data;
    IOSurfaceRef frame;

    if ((frame = InterlockedExchangePointer((void **)&surface->hosted_frame, NULL))) CFRelease(frame);
    if (!(data = get_win_data(surface->client.toplevel))) return;
    if (data->remote_layer) macdrv_remote_desktop_layer_remove_gl_surface(data->remote_layer, surface);
    release_win_data(data);
}

static void macdrv_client_surface_destroy(struct client_surface *client)
{
    struct macdrv_client_surface *surface = impl_from_client_surface(client);

    TRACE("%s\n", debugstr_client_surface(client));

    if (surface->metal_swapchain) macdrv_destroy_swapchain(surface->metal_swapchain);
    remove_hosted_gl_layer(surface);
}

static void macdrv_client_surface_detach(struct client_surface *client)
{
    struct macdrv_client_surface *surface = impl_from_client_surface(client);

    TRACE("%s\n", debugstr_client_surface(client));

    remove_hosted_gl_layer(surface);

    if (surface->cocoa_view)
    {
        struct macdrv_win_data *data;

        if ((data = get_win_data(client->hwnd)))
        {
            if (data->client_view == surface->cocoa_view)
                data->client_view = NULL;
            release_win_data(data);
        }

        macdrv_dispose_view(surface->cocoa_view);
    }
}

static void macdrv_client_surface_update(struct client_surface *client)
{
    struct macdrv_client_surface *surface = impl_from_client_surface(client);
    HWND hwnd = client->hwnd, toplevel = client->toplevel;
    struct macdrv_win_data *data;

    TRACE("%s\n", debugstr_client_surface(client));

    if (!(data = get_win_data(toplevel))) return;
    macdrv_set_view_frame(surface->cocoa_view, cgrect_from_rect(client->monitor_rect));
    if (data->desktop_view && toplevel == hwnd)
    {
        /* a window drawn inside the virtual desktop host of this process */
        macdrv_set_view_superview(surface->cocoa_view, (WineContentView *)data->desktop_view, NULL, NULL, NULL);
    }
    else if (data->remote_layer)
    {
        /* a window shown by another process's virtual desktop host: OpenGL draws offscreen
         * and presents IOSurfaces (see macdrv_client_surface_present), move their layer */
        if (!surface->metal_swapchain)
            macdrv_remote_desktop_layer_set_gl_surface(data->remote_layer, surface, NULL,
                                                       cgrect_from_rect(client->monitor_rect));
    }
    else
        macdrv_set_view_superview(surface->cocoa_view, toplevel == hwnd ? NULL : data->client_view, data->cocoa_window, NULL, NULL);
    release_win_data(data);
}

static void macdrv_client_surface_present(struct client_surface *client, HDC hdc)
{
    struct macdrv_client_surface *surface = impl_from_client_surface(client);
    struct macdrv_win_data *data;
    IOSurfaceRef frame;

    TRACE("%s\n", debugstr_client_surface(client));

    if ((frame = InterlockedExchangePointer((void **)&surface->hosted_frame, NULL)))
    {
        if ((data = get_win_data(client->toplevel)))
        {
            if (data->remote_layer)
                macdrv_remote_desktop_layer_set_gl_surface(data->remote_layer, surface, frame,
                                                           cgrect_from_rect(client->monitor_rect));
            release_win_data(data);
        }
        CFRelease(frame);
        return;
    }

    if (!(data = get_win_data(surface->client.hwnd))) return;
    if (data->client_view != surface->cocoa_view)
    {
        if (data->client_view) macdrv_set_view_hidden(data->client_view, TRUE);
        macdrv_set_view_hidden(surface->cocoa_view, FALSE);
        data->client_view = surface->cocoa_view;
    }
    release_win_data(data);
}

static const struct client_surface_funcs macdrv_client_surface_funcs =
{
    .size = sizeof(struct macdrv_client_surface),
    .destroy = macdrv_client_surface_destroy,
    .detach = macdrv_client_surface_detach,
    .update = macdrv_client_surface_update,
    .present = macdrv_client_surface_present,
};

struct macdrv_client_surface *impl_from_client_surface(struct client_surface *client)
{
    assert(client->funcs == &macdrv_client_surface_funcs);
    return CONTAINING_RECORD(client, struct macdrv_client_surface, client);
}

struct client_surface *macdrv_CreateClientSurface(HWND hwnd, int pixel_format, BOOL raw)
{
    struct macdrv_client_surface *surface;

    surface = client_surface_create(&macdrv_client_surface_funcs, hwnd, pixel_format, raw);
    surface->cocoa_view = macdrv_create_view(cgrect_from_rect(surface->client.monitor_rect));
    macdrv_set_view_hidden(surface->cocoa_view, TRUE);

    if (surface)
    {
        macdrv_client_surface_update(&surface->client);
        macdrv_client_surface_present(&surface->client, 0);
    }

    return &surface->client;
}

/***********************************************************************
 *              macdrv_client_surface_set_hosted_frame
 *
 * Called from the render thread with the IOSurface an OpenGL drawable of a
 * hosted window has just finished, for the next present to show.
 */
void macdrv_client_surface_set_hosted_frame(struct macdrv_client_surface *surface, IOSurfaceRef frame)
{
    IOSurfaceRef previous;

    CFRetain(frame);
    if ((previous = InterlockedExchangePointer((void **)&surface->hosted_frame, frame))) CFRelease(previous);
}

bool macdrv_client_surface_acquire_metal_swapchain(struct macdrv_client_surface *surface)
{
    HWND hwnd = surface->client.hwnd;
    struct macdrv_win_data *data;

    if (surface->metal_swapchain) return true;

    if ((data = get_win_data(hwnd)) && !data->desktop_view && !data->remote_layer)
    {
        release_win_data(data);
        surface->metal_swapchain = macdrv_create_view_swapchain(surface->cocoa_view);
    }
    else if (data)
    {
        /* a window drawn inside a virtual desktop host: export the swapchain's
         * layer and host it next to the window surface (WM_MACDRV_CREATE_REMOTE_LAYER) */
        RECT rect;

        release_win_data(data);
        if (!NtUserGetClientRect(hwnd, &rect, NtUserGetWinMonitorDpi(hwnd, MDT_RAW_DPI))) return false;
        TRACE("hosted window %p: offscreen swapchain %s\n", hwnd, wine_dbgstr_rect(&rect));
        surface->metal_swapchain = macdrv_create_offscreen_swapchain(hwnd, cgrect_from_rect(rect));
    }
    else
    {
        RECT rect;

        if (NtUserGetAncestor(hwnd, GA_ROOT) != hwnd)
        {
            FIXME("Cross-process child window Metal swapchains are not implemented\n");
            return false;
        }

        if (!NtUserGetClientRect(hwnd, &rect, NtUserGetWinMonitorDpi(hwnd, MDT_RAW_DPI))) return false;
        surface->metal_swapchain = macdrv_create_offscreen_swapchain(hwnd, cgrect_from_rect(rect));
    }

    return surface->metal_swapchain != NULL;
}

/**********************************************************************
 *              SetDesktopWindow   (MACDRV.@)
 */
void macdrv_SetDesktopWindow(HWND hwnd)
{
    static pthread_once_t app_icon_once = PTHREAD_ONCE_INIT;
    unsigned int width, height;

    TRACE("%p\n", hwnd);

    /* retrieve the real size of the desktop */
    SERVER_START_REQ(get_window_rectangles)
    {
        req->handle = wine_server_user_handle(hwnd);
        req->relative = COORDS_CLIENT;
        wine_server_call(req);
        width  = reply->window.right;
        height = reply->window.bottom;
    }
    SERVER_END_REQ;

    if (!width && !height)  /* not initialized yet */
    {
        CGRect rect = virtual_desktop ? CGRectMake(0, 0, virtual_desktop_width, virtual_desktop_height)
                                      : macdrv_get_desktop_rect();

        SERVER_START_REQ(set_window_pos)
        {
            req->handle        = wine_server_user_handle(hwnd);
            req->previous      = 0;
            req->swp_flags     = SWP_NOZORDER;
            req->window.left   = CGRectGetMinX(rect);
            req->window.top    = CGRectGetMinY(rect);
            req->window.right  = CGRectGetMaxX(rect);
            req->window.bottom = CGRectGetMaxY(rect);
            req->client        = req->window;
            wine_server_call(req);
        }
        SERVER_END_REQ;
    }

    pthread_once(&app_icon_once, set_app_icon);
}

#define WM_WINE_NOTIFY_ACTIVITY WM_USER

LRESULT macdrv_DesktopWindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_WINE_NOTIFY_ACTIVITY:
    {
        /* This wakes from display sleep, but doesn't affect the screen saver. */
        static IOPMAssertionID assertion;
        IOPMAssertionDeclareUserActivity(CFSTR("Wine user input"), kIOPMUserActiveLocal, &assertion);

        /* This prevents the screen saver, but doesn't wake from display sleep. */
        /* It's deprecated, but there's no better alternative. */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        UpdateSystemActivity(UsrActivity);
#pragma clang diagnostic pop
        break;
    }
    }
    return NtUserMessageCall(hwnd, msg, wp, lp, 0, NtUserDefWindowProc, FALSE);
}

/***********************************************************************
 *              DestroyWindow   (MACDRV.@)
 */
void macdrv_DestroyWindow(HWND hwnd)
{
    struct macdrv_win_data *data;

    TRACE("%p\n", hwnd);

    if (!(data = get_win_data(hwnd))) return;

    if (data->drag_event) NtSetEvent(data->drag_event, NULL);

    destroy_top_level_window(data);
    if (data->desktop_host)
    {
        desktop_host_window = NULL;
        desktop_host_hwnd = 0;
    }

    CFDictionaryRemoveValue(win_datas, hwnd);
    release_win_data(data);
    free(data);
}


/*****************************************************************
 *              ActivateWindow   (MACDRV.@)
 *
 * Set the Mac active window.
 */
void macdrv_ActivateWindow(HWND hwnd, HWND previous)
{
    struct macdrv_thread_data *thread_data = macdrv_thread_data();

    TRACE("%p\n", hwnd);

    /* in a virtual desktop the driver is the window manager: raise the
     * newly active top-level window, as a Mac window would be */
    if (hwnd && (desktop_host_window || in_remote_virtual_desktop()) &&
        NtUserGetAncestor(hwnd, GA_PARENT) == NtUserGetDesktopWindow())
    {
        TRACE("raising %p\n", hwnd);
        NtUserSetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    if (!thread_data) return;
    thread_data->dead_key_state = 0;
    set_focus(hwnd, TRUE);
}


/***********************************************************************
 *              SetLayeredWindowAttributes  (MACDRV.@)
 *
 * Set transparency attributes for a layered window.
 */
void macdrv_SetLayeredWindowAttributes(HWND hwnd, COLORREF key, BYTE alpha, DWORD flags)
{
    struct macdrv_win_data *data = get_win_data(hwnd);

    TRACE("hwnd %p key %#08x alpha %#02x flags %x\n", hwnd, key, alpha, flags);

    if (data)
    {
        data->layered = TRUE;
        data->ulw_layered = FALSE;
        if (data->cocoa_window)
        {
            sync_window_opacity(data, alpha, FALSE, flags);
            /* since layered attributes are now set, can now show the window */
            if ((NtUserGetWindowLongW(hwnd, GWL_STYLE) & WS_VISIBLE) && !data->on_screen)
                show_window(data);
        }
        release_win_data(data);
    }
    else
        FIXME("setting layered attributes on window %p of other process not supported\n", hwnd);
}


/*****************************************************************
 *              SetParent   (MACDRV.@)
 */
void macdrv_SetParent(HWND hwnd, HWND parent, HWND old_parent)
{
    struct macdrv_win_data *data;

    TRACE("%p, %p, %p\n", hwnd, parent, old_parent);

    if (parent == old_parent) return;
    if (!(data = get_win_data(hwnd))) return;

    if (parent != NtUserGetDesktopWindow()) /* a child window */
    {
        if (old_parent == NtUserGetDesktopWindow())
        {
            /* destroy the old Mac window */
            destroy_top_level_window(data);
        }
    }
    else  /* new top level window */
    {
        create_top_level_window(data);
    }
    release_win_data(data);
}


/***********************************************************************
 *              SetWindowRgn  (MACDRV.@)
 *
 * Assign specified region to window (for non-rectangular windows)
 */
void macdrv_SetWindowRgn(HWND hwnd, HRGN hrgn, BOOL redraw)
{
    struct macdrv_win_data *data;

    TRACE("%p, %p, %d\n", hwnd, hrgn, redraw);

    if ((data = get_win_data(hwnd)))
    {
        sync_window_region(data, hrgn);
        release_win_data(data);
    }
    else
    {
        DWORD procid;

        NtUserGetWindowThread(hwnd, &procid);
        if (procid != GetCurrentProcessId())
            send_message(hwnd, WM_MACDRV_SET_WIN_REGION, 0, 0);
    }
}


/***********************************************************************
 *              SetWindowStyle   (MACDRV.@)
 *
 * Update the state of the Cocoa window to reflect a style change
 */
void macdrv_SetWindowStyle(HWND hwnd, INT offset, STYLESTRUCT *style)
{
    struct macdrv_win_data *data;

    TRACE("hwnd %p offset %d styleOld 0x%08x styleNew 0x%08x\n", hwnd, offset, style->styleOld, style->styleNew);

    if (hwnd == NtUserGetDesktopWindow()) return;
    if (!(data = get_win_data(hwnd))) return;

    if (data->cocoa_window)
    {
        DWORD changed = style->styleNew ^ style->styleOld;

        set_cocoa_window_properties(data);

        if (offset == GWL_EXSTYLE && (changed & WS_EX_LAYERED)) /* changing WS_EX_LAYERED resets attributes */
        {
            data->layered = FALSE;
            data->ulw_layered = FALSE;
            sync_window_opacity(data, 0, FALSE, 0);
        }

        if (offset == GWL_EXSTYLE && (changed & WS_EX_LAYOUTRTL))
            sync_window_region(data, (HRGN)1);
    }

    release_win_data(data);
}


/*****************************************************************
 *              SetWindowText   (MACDRV.@)
 */
void macdrv_SetWindowText(HWND hwnd, LPCWSTR text)
{
    WineWindow *win;

    TRACE("%p, %s\n", hwnd, debugstr_w(text));

    if ((win = macdrv_get_cocoa_window(hwnd, FALSE)))
        macdrv_set_cocoa_window_title(win, text, wcslen(text));
}


/* check if a minimized window should be hidden (i.e. moved off-screen): in a virtual desktop, when
 * the taskbar is active */
static BOOL hide_desktop_icon(HWND hwnd)
{
    static const WCHAR trayW[] = {'S','h','e','l','l','_','T','r','a','y','W','n','d',0};
    UNICODE_STRING str = RTL_CONSTANT_STRING(trayW);

    if (!desktop_host_window && !in_remote_virtual_desktop()) return FALSE;
    if (NtUserGetAncestor(hwnd, GA_PARENT) != NtUserGetDesktopWindow()) return FALSE;
    return NtUserIsWindowVisible(NtUserFindWindowEx(0, 0, &str, NULL, 0));
}


/***********************************************************************
 *              ShowWindow   (MACDRV.@)
 */
UINT macdrv_ShowWindow(HWND hwnd, INT cmd, RECT *rect, UINT swp)
{
    struct macdrv_thread_data *thread_data = macdrv_thread_data();
    BOOL minimized = !!(NtUserGetWindowLongW(hwnd, GWL_STYLE) & WS_MINIMIZE);
    BOOL hide_icon = minimized && hide_desktop_icon(hwnd);
    struct macdrv_win_data *data = get_win_data(hwnd);
    CGRect frame;

    TRACE("win %p/%p cmd %d at %s flags %08x\n",
          hwnd, data ? data->cocoa_window : NULL, cmd, wine_dbgstr_rect(rect), swp);

    if (!hide_icon && (!data || !data->cocoa_window)) goto done;
    if (minimized)
    {
        if (rect->left != -32000 || rect->top != -32000)
        {
            OffsetRect(rect, -32000 - rect->left, -32000 - rect->top);
            swp &= ~(SWP_NOMOVE | SWP_NOCLIENTMOVE);
        }
        goto done;
    }
    if (!data->on_screen) goto done;

    /* only fetch the new rectangle if the ShowWindow was a result of an external event */

    if (!thread_data->current_event || thread_data->current_event->window != data->cocoa_window)
        goto done;

    if (thread_data->current_event->type != WINDOW_FRAME_CHANGED &&
        thread_data->current_event->type != WINDOW_DID_UNMINIMIZE)
        goto done;

    macdrv_get_cocoa_window_frame(data->cocoa_window, &frame);
    *rect = rect_from_cgrect(frame);
    *rect = window_rect_from_visible(&data->rects, *rect);
    TRACE("rect %s -> %s\n", wine_dbgstr_cgrect(frame), wine_dbgstr_rect(rect));
    swp &= ~(SWP_NOMOVE | SWP_NOCLIENTMOVE | SWP_NOSIZE | SWP_NOCLIENTSIZE);

done:
    release_win_data(data);
    return swp;
}


/***********************************************************************
 *              SysCommand   (MACDRV.@)
 *
 * Perform WM_SYSCOMMAND handling.
 */
LRESULT macdrv_SysCommand(HWND hwnd, WPARAM wparam, LPARAM lparam, const POINT *pos)
{
    struct macdrv_win_data *data;
    LRESULT ret = -1;
    WPARAM command = wparam & 0xfff0;

    TRACE("%p, %x, %lx\n", hwnd, (unsigned)wparam, lparam);

    if (!(data = get_win_data(hwnd))) goto done;
    if (!data->cocoa_window || !data->on_screen) goto done;

    /* prevent a simple ALT press+release from activating the system menu,
       as that can get confusing */
    if (command == SC_KEYMENU && !(WCHAR)lparam &&
        !NtUserGetWindowLongPtrW(hwnd, GWLP_ID) &&
        (NtUserGetWindowLongW(hwnd, GWL_STYLE) & WS_SYSMENU))
    {
        TRACE("ignoring SC_KEYMENU wp %lx lp %lx\n", (unsigned long)wparam, lparam);
        ret = 0;
    }

    if (command == SC_MOVE)
    {
        release_win_data(data);
        return move_window(hwnd, wparam);
    }

done:
    release_win_data(data);
    return ret;
}


/***********************************************************************
 *              UpdateLayeredWindow   (MACDRV.@)
 */
void macdrv_UpdateLayeredWindow(HWND hwnd, BYTE alpha, UINT flags)
{
    struct macdrv_win_data *data;

    if ((data = get_win_data(hwnd)))
    {
        /* Since layered attributes are now set, can now show the window */
        if (data->cocoa_window && !data->on_screen && NtUserGetWindowLongW(hwnd, GWL_STYLE) & WS_VISIBLE)
            show_window(data);

        /* The ULW flags are a superset of the LWA flags. */
        sync_window_opacity(data, alpha, TRUE, flags);
        release_win_data(data);
    }
}


/**********************************************************************
 *              WindowMessage   (MACDRV.@)
 */
LRESULT macdrv_WindowMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    struct macdrv_win_data *data;

    TRACE("%p, %u, %u, %lu\n", hwnd, msg, (unsigned)wp, lp);

    switch(msg)
    {
    case WM_MACDRV_HIDE_CLIENT_VIEW:
        hide_client_view(hwnd);
        return 0;
    case WM_MACDRV_DESKTOP_ADD_REMOTE:
        if (hwnd == desktop_host_hwnd) add_desktop_remote_view((HWND)wp, (unsigned int)lp);
        return 0;
    case WM_MACDRV_DESKTOP_UPDATE_REMOTE:
        if (hwnd == desktop_host_hwnd) update_desktop_remote_view((HWND)wp);
        return 0;
    case WM_MACDRV_DESKTOP_REMOVE_REMOTE:
        if (hwnd == desktop_host_hwnd) remove_desktop_remote_view((HWND)wp);
        return 0;
    case WM_MACDRV_DESKTOP_SET_CURSOR:
        if (hwnd == desktop_host_hwnd) set_cursor_from_remote(wp, lp);
        return 0;
    case WM_MACDRV_DESKTOP_SYNC_FULLSCREEN:
        if (hwnd == desktop_host_hwnd && (data = get_win_data(hwnd)))
        {
            WineWindow *host = data->on_screen ? data->cocoa_window : NULL;
            BOOL fullscreen = is_desktop_host_fullscreen(&data->rects.visible);

            release_win_data(data);
            /* leaving full screen happens when the host loses its maximize box */
            TRACE("desktop host %p fullscreen %d\n", host, fullscreen);
            if (host && fullscreen) macdrv_enter_cocoa_window_fullscreen(host);
        }
        return 0;
    case WM_MACDRV_DESKTOP_MINIMIZE_HOST:
        if (hwnd == desktop_host_hwnd && (data = get_win_data(hwnd)))
        {
            struct macdrv_window_state state = {0};
            WineWindow *host = data->cocoa_window;

            TRACE("minimizing desktop host %p\n", host);
            data->minimized = TRUE;
            release_win_data(data);

            state.minimized = TRUE;
            state.minimized_valid = TRUE;
            macdrv_set_cocoa_window_state(host, &state);
        }
        return 0;
    case WM_MACDRV_SET_WIN_REGION:
        if ((data = get_win_data(hwnd)))
        {
            sync_window_region(data, (HRGN)1);
            release_win_data(data);
        }
        return 0;
    case WM_MACDRV_ACTIVATE_ON_FOLLOWING_FOCUS:
        activate_on_following_focus();
        TRACE("WM_MACDRV_ACTIVATE_ON_FOLLOWING_FOCUS time %u\n", activate_on_focus_time);
        return 0;
    case WM_MACDRV_INACTIVE_WINDOW_COMMAND:
        perform_inactive_window_command(hwnd, wp, lp);
        return 0;
    case WM_MACDRV_CREATE_REMOTE_LAYER:
        if ((data = get_win_data(hwnd)))
        {
            TRACE("WM_MACDRV_CREATE_REMOTE_LAYER context_id %u\n", (unsigned int)lp);
            if (data->desktop_view || data->remote_layer)
            {
                /* the client area, relative to the hosted window's visible rect */
                RECT client = data->rects.client;
                OffsetRect(&client, -data->rects.visible.left, -data->rects.visible.top);
                if (data->desktop_view)
                    macdrv_desktop_child_view_add_layer_host(data->desktop_view, (unsigned int)lp, cgrect_from_rect(client));
                else
                    macdrv_remote_desktop_layer_add_layer_host(data->remote_layer, (unsigned int)lp, cgrect_from_rect(client));
            }
            else if (data->cocoa_window) macdrv_window_create_ca_layer_host_view(data->cocoa_window, (unsigned int)lp);
            release_win_data(data);
        }
        return 0;
    case WM_MACDRV_RELEASE_REMOTE_LAYER:
        if ((data = get_win_data(hwnd)))
        {
            TRACE("WM_MACDRV_RELEASE_REMOTE_LAYER context_id %u\n", (unsigned int)lp);
            if (data->desktop_view)
                macdrv_desktop_child_view_remove_layer_host(data->desktop_view, (unsigned int)lp);
            else if (data->remote_layer)
                macdrv_remote_desktop_layer_remove_layer_host(data->remote_layer, (unsigned int)lp);
            else if (data->cocoa_window) macdrv_window_release_ca_layer_host_view(data->cocoa_window, (unsigned int)lp);
            release_win_data(data);
        }
        return 0;
    }

    FIXME("unrecognized window msg %x hwnd %p wp %lx lp %lx\n", msg, hwnd, (unsigned long)wp, lp);
    return 0;
}


void macdrv_create_remote_layer(void* hwnd_ptr, unsigned int context_id)
{
    NtUserPostMessage((HWND)hwnd_ptr, WM_MACDRV_CREATE_REMOTE_LAYER, 0, context_id);
}


void macdrv_release_remote_layer(void* hwnd_ptr, unsigned int context_id)
{
    NtUserPostMessage((HWND)hwnd_ptr, WM_MACDRV_RELEASE_REMOTE_LAYER, 0, context_id);
}


/***********************************************************************
 *              WindowPosChanging   (MACDRV.@)
 */
BOOL macdrv_WindowPosChanging(HWND hwnd, UINT swp_flags, BOOL shaped, const struct window_rects *rects)
{
    struct macdrv_win_data *data = get_win_data(hwnd);
    BOOL ret = FALSE;

    TRACE("hwnd %p, swp_flags %04x, shaped %u, rects %s\n", hwnd, swp_flags, shaped, debugstr_window_rects(rects));

    if (!data && !(data = macdrv_create_win_data(hwnd, rects))) return FALSE; /* use default surface */
    data->shaped = shaped;

    ret = data->cocoa_window || data->desktop_view || data->remote_layer; /* use default surface if we don't have a window */
    release_win_data(data);

    return ret;
}


/***********************************************************************
 *      GetWindowStyleMasks   (X11DRV.@)
 */
BOOL macdrv_GetWindowStyleMasks(HWND hwnd, UINT style, UINT ex_style, UINT *style_mask, UINT *ex_style_mask)
{
    struct macdrv_window_features wf = get_window_features_for_style(style, ex_style, FALSE);

    *style_mask = *ex_style_mask = 0;

    /* windows hosted in a virtual desktop have no Cocoa frame: win32u draws it */
    if (desktop_host_window || in_remote_virtual_desktop()) return TRUE;
    if (wf.title_bar)
    {
        *style_mask |= WS_CAPTION;
        *ex_style_mask |= WS_EX_TOOLWINDOW;
    }
    if (wf.shadow)
    {
        *style_mask |= WS_DLGFRAME | WS_THICKFRAME;
        *ex_style_mask |= WS_EX_DLGMODALFRAME;
    }

    return TRUE;
}


/***********************************************************************
 *              WindowPosChanged   (MACDRV.@)
 */
void macdrv_WindowPosChanged(HWND hwnd, HWND insert_after, HWND owner_hint, UINT swp_flags,
                             const struct window_rects *new_rects, struct window_surface *surface)
{
    BOOL fullscreen = swp_flags & WINE_SWP_FULLSCREEN;
    struct macdrv_thread_data *thread_data;
    struct macdrv_win_data *data;
    unsigned int new_style = NtUserGetWindowLongW(hwnd, GWL_STYLE);
    struct window_rects old_rects;

    if (!(data = get_win_data(hwnd))) return;

    thread_data = macdrv_thread_data();

    old_rects = data->rects;
    data->rects = *new_rects;

    TRACE("win %p/%p new_rects %s style %08x flags %08x surface %p\n", hwnd, data->cocoa_window,
          debugstr_window_rects(new_rects), new_style, swp_flags, surface);

    if (data->remote_layer)
    {
        macdrv_set_remote_desktop_layer_size(data->remote_layer,
            CGSizeMake(new_rects->visible.right - new_rects->visible.left,
                       new_rects->visible.bottom - new_rects->visible.top));
        release_win_data(data);
        NtUserPostMessage(NtUserGetDesktopWindow(), WM_MACDRV_DESKTOP_UPDATE_REMOTE, (WPARAM)hwnd, 0);
        return;
    }

    if (data->desktop_view)
    {
        BOOL visible = (new_style & (WS_VISIBLE | WS_MINIMIZE)) == WS_VISIBLE;
        BOOL restack = visible && (!data->on_screen || !(swp_flags & SWP_NOZORDER));

        macdrv_set_desktop_child_view_rect(data->desktop_view, cgrect_from_rect(new_rects->visible));
        if (visible != data->on_screen)
        {
            macdrv_set_desktop_child_view_hidden(data->desktop_view, !visible);
            data->on_screen = visible;
        }
        release_win_data(data);
        if (restack) sync_desktop_view_order();
        return;
    }

    if (!data->cocoa_window) goto done;

    if (data->on_screen)
    {
        if ((swp_flags & SWP_HIDEWINDOW) && !(new_style & WS_VISIBLE))
            hide_window(data);
    }

    /* check if we are currently processing an event relevant to this window */
    if (!thread_data || !thread_data->current_event ||
        !data->cocoa_window || thread_data->current_event->window != data->cocoa_window ||
        (thread_data->current_event->type != WINDOW_FRAME_CHANGED &&
         thread_data->current_event->type != WINDOW_DID_UNMINIMIZE))
    {
        sync_window_position(data, swp_flags, &old_rects);
        if (data->cocoa_window)
            set_cocoa_window_properties(data);
    }

    if (new_style & WS_VISIBLE)
    {
        if (data->cocoa_window)
        {
            if (!data->on_screen || (swp_flags & (SWP_FRAMECHANGED|SWP_STATECHANGED)))
                set_cocoa_window_properties(data);

            /* layered windows are not shown until their attributes are set */
            if (!data->on_screen &&
                (data->layered || !(NtUserGetWindowLongW( hwnd, GWL_EXSTYLE ) & WS_EX_LAYERED)))
            {
                show_window(data);
                if (data->desktop_host) NtUserPostMessage(hwnd, WM_MACDRV_DESKTOP_SYNC_FULLSCREEN, 0, 0);
            }
        }
    }

    if (!data->desktop_host && (fullscreen || fullscreen != data->fullscreen))
    {
        CGRect rect = (fullscreen && !EqualRect(&data->rects.window, &data->rects.visible)) ? cgrect_from_rect(data->rects.window) : CGRectZero;
        macdrv_set_window_mask(data->cocoa_window, rect);
        data->fullscreen = fullscreen;
    }

done:
    release_win_data(data);
}


/***********************************************************************
 *              macdrv_window_close_requested
 *
 * Handler for WINDOW_CLOSE_REQUESTED events.
 */
void macdrv_window_close_requested(HWND hwnd)
{
    HMENU sysmenu;

    if (virtual_desktop && hwnd == NtUserGetDesktopWindow())
    {
        /* closing the host ends the desktop; explorer handles SC_CLOSE with ExitWindows */
        TRACE("closing virtual desktop %p\n", hwnd);
        NtUserPostMessage(hwnd, WM_SYSCOMMAND, SC_CLOSE, 0);
        return;
    }

    if (NtUserGetClassLongW(hwnd, GCL_STYLE) & CS_NOCLOSE)
    {
        TRACE("not closing win %p class style CS_NOCLOSE\n", hwnd);
        return;
    }

    sysmenu = NtUserGetSystemMenu(hwnd, FALSE);
    if (sysmenu)
    {
        UINT state = NtUserThunkedMenuItemInfo(sysmenu, SC_CLOSE, MF_BYCOMMAND,
                                               NtUserGetMenuState, NULL, NULL);
        if (state == 0xFFFFFFFF || (state & (MF_DISABLED | MF_GRAYED)))
        {
            TRACE("not closing win %p menu state 0x%08x\n", hwnd, state);
            return;
        }
    }

    perform_window_command(hwnd, 0, 0, SC_CLOSE, HTCLOSE);
}


/***********************************************************************
 *              macdrv_window_frame_changed
 *
 * Handler for WINDOW_FRAME_CHANGED events.
 */
void macdrv_window_frame_changed(HWND hwnd, const macdrv_event *event)
{
    struct macdrv_win_data *data;
    RECT rect;
    UINT flags = SWP_NOACTIVATE | SWP_NOZORDER;
    int width, height;
    BOOL being_dragged;

    if (!hwnd) return;
    if (!(data = get_win_data(hwnd))) return;
    if (data->desktop_host)
    {
        CGRect frame = event->window_frame_changed.frame;
        desktop_host_origin = frame.origin;
        TRACE("desktop host moved to %s\n", wine_dbgstr_cgrect(frame));
    }
    if (!data->on_screen || data->minimized || data->desktop_host)
    {
        release_win_data(data);
        return;
    }

    /* Get geometry */

    TRACE("win %p/%p new Cocoa frame %s fullscreen %d in_resize %d\n", hwnd, data->cocoa_window,
          wine_dbgstr_cgrect(event->window_frame_changed.frame),
          event->window_frame_changed.fullscreen, event->window_frame_changed.in_resize);

    rect = rect_from_cgrect(event->window_frame_changed.frame);
    rect = window_rect_from_visible(&data->rects, rect);
    width = rect.right - rect.left;
    height = rect.bottom - rect.top;

    if (data->rects.window.left == rect.left && data->rects.window.top == rect.top)
        flags |= SWP_NOMOVE;
    else
        TRACE("%p moving from (%d,%d) to (%d,%d)\n", hwnd, data->rects.window.left,
              data->rects.window.top, rect.left, rect.top);

    if ((data->rects.window.right - data->rects.window.left == width &&
         data->rects.window.bottom - data->rects.window.top == height) ||
        (IsRectEmpty(&data->rects.window) && width == 1 && height == 1))
        flags |= SWP_NOSIZE;
    else
        TRACE("%p resizing from (%dx%d) to (%dx%d)\n", hwnd, data->rects.window.right - data->rects.window.left,
              data->rects.window.bottom - data->rects.window.top, width, height);

    being_dragged = data->drag_event != NULL;
    release_win_data(data);

    if (event->window_frame_changed.fullscreen)
        flags |= SWP_NOSENDCHANGING;
    if (!(flags & SWP_NOSIZE) || !(flags & SWP_NOMOVE))
    {
        bool send_sizemove = !event->window_frame_changed.in_resize && !being_dragged && !event->window_frame_changed.skip_size_move_loop;
        if (send_sizemove)
            send_message(hwnd, WM_ENTERSIZEMOVE, 0, 0);
        NtUserSetRawWindowPos(hwnd, rect, flags, FALSE);
        if (send_sizemove)
            send_message(hwnd, WM_EXITSIZEMOVE, 0, 0);
    }
}


/***********************************************************************
 *              macdrv_window_got_focus
 */
bool macdrv_window_got_focus(HWND hwnd)
{
    unsigned int style = NtUserGetWindowLongW(hwnd, GWL_STYLE);

    if (!hwnd) return false;
    if (desktop_host_hwnd && hwnd == desktop_host_hwnd) return true;

    TRACE("win %p enabled %d visible %d style %08x fg %p\n",
          hwnd, NtUserIsWindowEnabled(hwnd), NtUserIsWindowVisible(hwnd), style,
          NtUserGetForegroundWindow());

    if (!can_window_become_foreground(hwnd))
    {
        TRACE("win %p rejecting focus\n", hwnd);
        return false;
    }

    if (!(style & WS_MINIMIZE))
    {
        TRACE("setting foreground window to %p\n", hwnd);
        NtUserSetForegroundWindowInternal(hwnd);
    }

    return true;
}


/***********************************************************************
 *              macdrv_window_lost_focus
 */
void macdrv_window_lost_focus(HWND hwnd)
{
    HWND foreground = NtUserGetForegroundWindow();
    unsigned int style = NtUserGetWindowLongW(hwnd, GWL_STYLE);

    if (!hwnd) return;

    TRACE("win %p style %08x fg %p\n", hwnd, style, foreground);

    if (hwnd == foreground && (style & (WS_VISIBLE | WS_MINIMIZE)) == WS_VISIBLE)
    {
        send_notify_message(hwnd, WM_CANCELMODE, 0, 0);
        NtUserSetForegroundWindowInternal(NtUserGetDesktopWindow());
    }
}


/***********************************************************************
 *              macdrv_window_maximize_requested
 *
 * Handle a maximize request from Cocoa.
 */
void macdrv_window_maximize_requested(HWND hwnd)
{
    perform_window_command(hwnd, WS_MAXIMIZEBOX, WS_MAXIMIZE, SC_MAXIMIZE, HTMAXBUTTON);
}


/***********************************************************************
 *              macdrv_window_minimize_requested
 *
 * Handle a minimize request from Cocoa.
 */
void macdrv_window_minimize_requested(HWND hwnd)
{
    /* called from the Cocoa main thread: the desktop host is minimized by
     * the desktop's own thread, as a Mac window; Wine's windows are untouched */
    if (desktop_host_hwnd && hwnd == desktop_host_hwnd)
    {
        NtUserPostMessage(hwnd, WM_MACDRV_DESKTOP_MINIMIZE_HOST, 0, 0);
        return;
    }

    perform_window_command(hwnd, WS_MINIMIZEBOX, WS_MINIMIZE, SC_MINIMIZE, HTMINBUTTON);
}


/***********************************************************************
 *              macdrv_window_did_unminimize
 *
 * Handler for WINDOW_DID_UNMINIMIZE events.
 */
void macdrv_window_did_unminimize(HWND hwnd)
{
    struct macdrv_win_data *data;
    unsigned int style;

    TRACE("win %p\n", hwnd);

    if (!(data = get_win_data(hwnd))) return;
    if (!data->minimized) goto done;

    style = NtUserGetWindowLongW(hwnd, GWL_STYLE);

    data->minimized = FALSE;
    if ((style & (WS_MINIMIZE | WS_VISIBLE)) == (WS_MINIMIZE | WS_VISIBLE))
    {
        TRACE("restoring win %p/%p\n", hwnd, data->cocoa_window);
        release_win_data(data);
        if (can_window_become_foreground(hwnd))
            NtUserSetForegroundWindowInternal(hwnd);
        NtUserSetActiveWindow(hwnd);
        send_message(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0);
        return;
    }

    TRACE("not restoring win %p/%p style %08x\n", hwnd, data->cocoa_window, style);

done:
    release_win_data(data);
}


/***********************************************************************
 *              macdrv_window_brought_forward
 *
 * Handler for WINDOW_BROUGHT_FORWARD events.
 */
void macdrv_window_brought_forward(HWND hwnd)
{
    TRACE("win %p\n", hwnd);
    if (desktop_host_hwnd && hwnd == desktop_host_hwnd) return;  /* Wine z-order is inside the host */
    NtUserSetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}


/***********************************************************************
 *              macdrv_window_resize_ended
 *
 * Handler for WINDOW_RESIZE_ENDED events.
 */
void macdrv_window_resize_ended(HWND hwnd)
{
    TRACE("hwnd %p\n", hwnd);
    send_message(hwnd, WM_EXITSIZEMOVE, 0, 0);
}


/***********************************************************************
 *              macdrv_window_restore_requested
 *
 * Handler for WINDOW_RESTORE_REQUESTED events.  This is specifically
 * for restoring from maximized, not from minimized.
 */
void macdrv_window_restore_requested(HWND hwnd, const macdrv_event *event)
{
    if (event->window_restore_requested.keep_frame && hwnd)
    {
        DWORD style = NtUserGetWindowLongW(hwnd, GWL_STYLE);
        struct macdrv_win_data *data;

        if ((style & WS_MAXIMIZE) && (style & WS_VISIBLE) && (data = get_win_data(hwnd)))
        {
            RECT rect = rect_from_cgrect(event->window_restore_requested.frame);
            rect = window_rect_from_visible(&data->rects, rect);
            release_win_data(data);

            NtUserSetRawWindowPos(hwnd, rect, 0, TRUE);
        }
    }

    perform_window_command(hwnd, WS_MAXIMIZE, 0, SC_RESTORE, HTMAXBUTTON);
}


/***********************************************************************
 *              macdrv_window_drag_begin
 *
 * Handler for WINDOW_DRAG_BEGIN events.
 */
void macdrv_window_drag_begin(HWND hwnd, const macdrv_event *event)
{
    DWORD style = NtUserGetWindowLongW(hwnd, GWL_STYLE);
    struct macdrv_win_data *data;
    HANDLE drag_event = NULL;
    OBJECT_ATTRIBUTES attr;
    BOOL loop = TRUE;
    MSG msg;

    TRACE("win %p\n", hwnd);

    /* Cocoa moves the desktop host by itself; there is no Wine window to move */
    if (desktop_host_hwnd && hwnd == desktop_host_hwnd) return;
    if (style & (WS_DISABLED | WS_MAXIMIZE | WS_MINIMIZE)) return;
    if (!(style & WS_VISIBLE)) return;

    if (!(data = get_win_data(hwnd))) return;
    if (data->drag_event) goto done;

    InitializeObjectAttributes(&attr, NULL, OBJ_OPENIF, NULL, NULL);
    if (NtCreateEvent(&drag_event, EVENT_ALL_ACCESS, &attr, NotificationEvent, FALSE)) goto done;

    data->drag_event = drag_event;
    release_win_data(data);

    if (!event->window_drag_begin.no_activate && can_window_become_foreground(hwnd) &&
        NtUserGetForegroundWindow() != hwnd)
    {
        /* ask whether the window wants to be activated */
        LRESULT ma = send_message(hwnd, WM_MOUSEACTIVATE, (WPARAM)NtUserGetAncestor(hwnd, GA_ROOT),
                                  MAKELONG(HTCAPTION, WM_LBUTTONDOWN));
        if (ma != MA_NOACTIVATEANDEAT && ma != MA_NOACTIVATE)
        {
            TRACE("setting foreground window to %p\n", hwnd);
            NtUserSetForegroundWindowInternal(hwnd);
        }
    }

    NtUserClipCursor(NULL);
    send_message(hwnd, WM_ENTERSIZEMOVE, 0, 0);
    NtUserReleaseCapture();

    while (loop)
    {
        while (!NtUserPeekMessage(&msg, 0, 0, 0, PM_REMOVE))
        {
            DWORD result = NtUserMsgWaitForMultipleObjectsEx(1, &drag_event, INFINITE, QS_ALLINPUT,
                                                             MWMO_INPUTAVAILABLE);
            if (result == WAIT_OBJECT_0)
            {
                loop = FALSE;
                break;
            }
        }
        if (!loop)
            break;

        if (msg.message == WM_QUIT)
            break;

        if (!NtUserCallMsgFilter(&msg, MSGF_SIZE) && msg.message != WM_KEYDOWN &&
            msg.message != WM_MOUSEMOVE && msg.message != WM_LBUTTONDOWN && msg.message != WM_LBUTTONUP)
        {
            NtUserTranslateMessage(&msg, 0);
            NtUserDispatchMessage(&msg);
        }
    }

    send_message(hwnd, WM_EXITSIZEMOVE, 0, 0);

    TRACE("done\n");

    if ((data = get_win_data(hwnd)))
        data->drag_event = NULL;

done:
    release_win_data(data);
    if (drag_event) NtClose(drag_event);
}


/***********************************************************************
 *              macdrv_window_drag_end
 *
 * Handler for WINDOW_DRAG_END events.
 */
void macdrv_window_drag_end(HWND hwnd)
{
    struct macdrv_win_data *data;

    TRACE("win %p\n", hwnd);

    if (!(data = get_win_data(hwnd))) return;
    if (data->drag_event)
        NtSetEvent(data->drag_event, NULL);
    release_win_data(data);
}


/***********************************************************************
 *              macdrv_reassert_window_position
 *
 * Handler for REASSERT_WINDOW_POSITION events.
 */
void macdrv_reassert_window_position(HWND hwnd)
{
    struct macdrv_win_data *data = get_win_data(hwnd);
    if (data)
    {
        if (data->cocoa_window && data->on_screen)
            sync_window_position(data, SWP_NOZORDER | SWP_NOACTIVATE, NULL);
        release_win_data(data);
    }
}


/***********************************************************************
 *              macdrv_app_quit_requested
 *
 * Handler for APP_QUIT_REQUESTED events.
 */
void macdrv_app_quit_requested(const macdrv_event *event)
{
    struct app_quit_request_params params = {.dispatch = {.callback = app_quit_request_callback}};
    void *ret_ptr;
    ULONG ret_len;

    TRACE("reason %d\n", event->app_quit_requested.reason);

    if (event->app_quit_requested.reason == QUIT_REASON_LOGOUT)
        params.flags = ENDSESSION_LOGOFF;

    KeUserDispatchCallback(&params.dispatch, sizeof(params), &ret_ptr, &ret_len);
}


/***********************************************************************
 *              query_resize_size
 *
 * Handler for QUERY_RESIZE_SIZE query.
 */
bool query_resize_size(HWND hwnd, macdrv_query *query)
{
    struct macdrv_win_data *data = get_win_data(hwnd);
    RECT rect;
    int corner;
    bool ret = false;

    if (!data) return false;

    rect = rect_from_cgrect(query->resize_size.rect);
    rect = window_rect_from_visible(&data->rects, rect);

    if (query->resize_size.from_left)
    {
        if (query->resize_size.from_top)
            corner = WMSZ_TOPLEFT;
        else
            corner = WMSZ_BOTTOMLEFT;
    }
    else if (query->resize_size.from_top)
        corner = WMSZ_TOPRIGHT;
    else
        corner = WMSZ_BOTTOMRIGHT;

    if (send_message(hwnd, WM_SIZING, corner, (LPARAM)&rect))
    {
        rect = visible_rect_from_window(&data->rects, rect);
        query->resize_size.rect = cgrect_from_rect(rect);
        ret = true;
    }

    release_win_data(data);
    return ret;
}


/***********************************************************************
 *              query_resize_start
 *
 * Handler for QUERY_RESIZE_START query.
 */
bool query_resize_start(HWND hwnd)
{
    TRACE("hwnd %p\n", hwnd);

    NtUserClipCursor(NULL);

    sync_window_min_max_info(hwnd);
    send_message(hwnd, WM_ENTERSIZEMOVE, 0, 0);

    return true;
}


/***********************************************************************
 *              query_min_max_info
 *
 * Handler for QUERY_MIN_MAX_INFO query.
 */
bool query_min_max_info(HWND hwnd)
{
    TRACE("hwnd %p\n", hwnd);
    sync_window_min_max_info(hwnd);
    return true;
}


/***********************************************************************
 *              init_win_context
 */
void init_win_context(void)
{
    pthread_mutexattr_t attr;

    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&win_data_mutex, &attr);
    pthread_mutexattr_destroy(&attr);
}
