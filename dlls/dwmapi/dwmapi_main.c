/*
 * Dwmapi
 *
 * Copyright 2007 Andras Kovacs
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
 *
 */

#include <stdarg.h>

#include "winternl.h"
#define COBJMACROS
#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "winreg.h"
#include "dwmapi.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(dwmapi);


/**********************************************************************
 *           DwmIsCompositionEnabled         (DWMAPI.@)
 */
HRESULT WINAPI DwmIsCompositionEnabled(BOOL *enabled)
{
    RTL_OSVERSIONINFOEXW version;

    TRACE("%p\n", enabled);

    if (!enabled)
        return E_INVALIDARG;

    *enabled = FALSE;
    version.dwOSVersionInfoSize = sizeof(version);
    if (!RtlGetVersion(&version))
        *enabled = (version.dwMajorVersion > 6 || (version.dwMajorVersion == 6 && version.dwMinorVersion >= 3));

    return S_OK;
}

/**********************************************************************
 *           DwmEnableComposition         (DWMAPI.102)
 */
HRESULT WINAPI DwmEnableComposition(UINT uCompositionAction)
{
    FIXME("(%d) stub\n", uCompositionAction);

    return S_OK;
}

/**********************************************************************
 *           DwmExtendFrameIntoClientArea    (DWMAPI.@)
 */
HRESULT WINAPI DwmExtendFrameIntoClientArea(HWND hwnd, const MARGINS* margins)
{
    FIXME("(%p, %p) stub\n", hwnd, margins);

    return S_OK;
}

/**********************************************************************
 *        DwmInvalidateIconicBitmaps      (DWMAPI.@)
 */
HRESULT WINAPI DwmInvalidateIconicBitmaps(HWND hwnd)
{
    static BOOL once;

    if (!once++) FIXME("(%p) stub\n", hwnd);

    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmSetWindowAttribute         (DWMAPI.@)
 */
HRESULT WINAPI DwmSetWindowAttribute(HWND hwnd, DWORD attributenum, LPCVOID attribute, DWORD size)
{
    /* read by uxtheme, which draws the title bar */
    static const WCHAR dark_mode_propW[] = L"__wine_dwm_dark_mode";
    static BOOL once;
    BOOL enable;

    TRACE("(%p, %lx, %p, %lx)\n", hwnd, attributenum, attribute, size);

    switch (attributenum)
    {
    case DWMWA_USE_IMMERSIVE_DARK_MODE:
        if (!attribute || size < sizeof(enable)) return E_INVALIDARG;
        if (!IsWindow(hwnd)) return E_HANDLE;
        enable = !!*(const BOOL *)attribute;
        if (enable == !!GetPropW(hwnd, dark_mode_propW)) break;
        if (enable) SetPropW(hwnd, dark_mode_propW, ULongToHandle(1));
        else RemovePropW(hwnd, dark_mode_propW);
        RedrawWindow(hwnd, NULL, 0, RDW_INVALIDATE | RDW_FRAME);
        break;

    default:
        if (!once++) FIXME("(%p, %lx, %p, %lx) stub\n", hwnd, attributenum, attribute, size);
        break;
    }

    return S_OK;
}

/**********************************************************************
 *           DwmGetGraphicsStreamClient         (DWMAPI.@)
 */
HRESULT WINAPI DwmGetGraphicsStreamClient(UINT uIndex, UUID *pClientUuid)
{
    FIXME("(%d, %p) stub\n", uIndex, pClientUuid);

    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmGetTransportAttributes         (DWMAPI.@)
 */
HRESULT WINAPI DwmGetTransportAttributes(BOOL *pfIsRemoting, BOOL *pfIsConnected, DWORD *pDwGeneration)
{
    TRACE("(%p, %p, %p)\n", pfIsRemoting, pfIsConnected, pDwGeneration);

    if (!pfIsRemoting || !pfIsConnected || !pDwGeneration) return E_INVALIDARG;

    *pfIsRemoting = !!GetSystemMetrics(SM_REMOTESESSION);
    *pfIsConnected = TRUE;
    *pDwGeneration = 1;  /* changes when the session is connected in another way, which never happens */
    return S_OK;
}

/**********************************************************************
 *           DwmUnregisterThumbnail         (DWMAPI.@)
 */
HRESULT WINAPI DwmUnregisterThumbnail(HTHUMBNAIL thumbnail)
{
    FIXME("(%p) stub\n", thumbnail);

    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmEnableMMCSS         (DWMAPI.@)
 */
HRESULT WINAPI DwmEnableMMCSS(BOOL enableMMCSS)
{
    FIXME("(%d) stub\n", enableMMCSS);

    return S_OK;
}

/**********************************************************************
 *           DwmGetGraphicsStreamTransformHint         (DWMAPI.@)
 */
HRESULT WINAPI DwmGetGraphicsStreamTransformHint(UINT uIndex, MilMatrix3x2D *pTransform)
{
    FIXME("(%d, %p) stub\n", uIndex, pTransform);

    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmEnableBlurBehindWindow         (DWMAPI.@)
 */
HRESULT WINAPI DwmEnableBlurBehindWindow(HWND hWnd, const DWM_BLURBEHIND *pBlurBuf)
{
    TRACE("%p %p\n", hWnd, pBlurBuf);

    if (!pBlurBuf) return E_INVALIDARG;
    TRACE("flags %#lx enable %d region %p\n", pBlurBuf->dwFlags, pBlurBuf->fEnable, pBlurBuf->hRgnBlur);

    /* it's never enabled, so there is nothing to do to disable it */
    if ((pBlurBuf->dwFlags & DWM_BB_ENABLE) && !pBlurBuf->fEnable) return S_OK;

    FIXME("(%p) showing what is behind a window is not supported\n", hWnd);
    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmDefWindowProc         (DWMAPI.@)
 */
BOOL WINAPI DwmDefWindowProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam, LRESULT *plResult)
{
    static int i;

    if (!i++) FIXME("stub\n");

    return FALSE;
}

/**********************************************************************
 *           DwmGetWindowAttribute         (DWMAPI.@)
 */
HRESULT WINAPI DwmGetWindowAttribute(HWND hwnd, DWORD attribute, PVOID pv_attribute, DWORD size)
{
    BOOL enabled = FALSE;
    HRESULT hr;

    TRACE("(%p %ld %p %ld)\n", hwnd, attribute, pv_attribute, size);

    if (DwmIsCompositionEnabled(&enabled) == S_OK && !enabled)
        return E_HANDLE;
    if (!IsWindow(hwnd))
        return E_HANDLE;

    switch (attribute) {
    case DWMWA_EXTENDED_FRAME_BOUNDS:
    {
        RECT *rect = (RECT *)pv_attribute;
        DPI_AWARENESS_CONTEXT context;

        if (!rect)
            return E_INVALIDARG;
        if (size < sizeof(*rect))
            return E_NOT_SUFFICIENT_BUFFER;
        if (GetWindowLongW(hwnd, GWL_STYLE) & WS_CHILD)
            return E_HANDLE;

        /* DWM frame bounds are always in physical coords */
        context = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE);
        if (GetWindowRect(hwnd, rect))
            hr = S_OK;
        else
            hr = HRESULT_FROM_WIN32(GetLastError());

        SetThreadDpiAwarenessContext(context);
        break;
    }
    case DWMWA_CAPTION_BUTTON_BOUNDS:
    {
        TITLEBARINFOEX info = {.cbSize = sizeof(info)};
        RECT *rect = (RECT *)pv_attribute, window;

        if (!rect)
            return E_INVALIDARG;
        if (size < sizeof(*rect))
            return E_NOT_SUFFICIENT_BUFFER;

        /* relative to the window, from its top */
        SetRectEmpty(rect);
        if (SendMessageW(hwnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)&info) && !IsRectEmpty(&info.rgrect[5]) &&
            GetWindowRect(hwnd, &window))
        {
            UnionRect(rect, &info.rgrect[2], &info.rgrect[3]);
            UnionRect(rect, rect, &info.rgrect[5]);
            OffsetRect(rect, -window.left, -window.top);
            rect->top = 0;
        }
        hr = S_OK;
        break;
    }
    case DWMWA_CLOAKED:
        if (!pv_attribute || size < sizeof(DWORD))
            return E_INVALIDARG;

        /* DWMWA_CLOAK isn't supported, so no window is cloaked */
        *(DWORD *)pv_attribute = 0;
        hr = S_OK;
        break;
    default:
        FIXME("attribute %ld not implemented.\n", attribute);
        hr = E_NOTIMPL;
        break;
    }

    return hr;
}

/**********************************************************************
 *           DwmRegisterThumbnail         (DWMAPI.@)
 */
HRESULT WINAPI DwmRegisterThumbnail(HWND dest, HWND src, PHTHUMBNAIL thumbnail_id)
{
    FIXME("(%p %p %p) stub\n", dest, src, thumbnail_id);

    return E_NOTIMPL;
}

static int get_display_frequency(void)
{
    DEVMODEW mode;
    BOOL ret;

    memset(&mode, 0, sizeof(mode));
    mode.dmSize = sizeof(mode);
    ret = EnumDisplaySettingsExW(NULL, ENUM_CURRENT_SETTINGS, &mode, 0);
    if (ret && mode.dmFields & DM_DISPLAYFREQUENCY && mode.dmDisplayFrequency)
    {
        return mode.dmDisplayFrequency;
    }
    else
    {
        WARN("Failed to query display frequency, returning a fallback value.\n");
        return 60;
    }
}

/**********************************************************************
 *           DwmGetCompositionTimingInfo         (DWMAPI.@)
 */
HRESULT WINAPI DwmGetCompositionTimingInfo(HWND hwnd, DWM_TIMING_INFO *info)
{
    LARGE_INTEGER performance_frequency, qpc;
    static int i, display_frequency;

    if (!info)
        return E_INVALIDARG;

    if (info->cbSize != sizeof(DWM_TIMING_INFO))
        return MILERR_MISMATCHED_SIZE;

    if(!i++) FIXME("(%p %p)\n", hwnd, info);

    memset(info, 0, info->cbSize);
    info->cbSize = sizeof(DWM_TIMING_INFO);

    display_frequency = get_display_frequency();
    info->rateRefresh.uiNumerator = display_frequency;
    info->rateRefresh.uiDenominator = 1;
    info->rateCompose.uiNumerator = display_frequency;
    info->rateCompose.uiDenominator = 1;

    QueryPerformanceFrequency(&performance_frequency);
    info->qpcRefreshPeriod = performance_frequency.QuadPart / display_frequency;

    QueryPerformanceCounter(&qpc);
    info->qpcVBlank = (qpc.QuadPart / info->qpcRefreshPeriod) * info->qpcRefreshPeriod;

    return S_OK;
}

/**********************************************************************
 *                  DwmFlush              (DWMAPI.@)
 */
HRESULT WINAPI DwmFlush(void)
{
    LARGE_INTEGER qpf, qpc, delay;
    LONG64 qpc_refresh_period;
    int display_frequency;
    static BOOL once;

    if (!once++)
        FIXME("stub.\n");
    else
        TRACE("stub.\n");

    display_frequency = get_display_frequency();
    NtQueryPerformanceCounter(&qpc, &qpf);
    qpc_refresh_period = qpf.QuadPart / display_frequency;
    delay.QuadPart = (qpc.QuadPart - ((qpc.QuadPart + qpc_refresh_period - 1) / qpc_refresh_period) * qpc_refresh_period)
            * 10000000 / qpf.QuadPart;
    NtDelayExecution(FALSE, &delay);

    return S_OK;
}

/**********************************************************************
 *           DwmAttachMilContent         (DWMAPI.@)
 */
HRESULT WINAPI DwmAttachMilContent(HWND hwnd)
{
    FIXME("(%p) stub\n", hwnd);
    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmDetachMilContent         (DWMAPI.@)
 */
HRESULT WINAPI DwmDetachMilContent(HWND hwnd)
{
    FIXME("(%p) stub\n", hwnd);
    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmUpdateThumbnailProperties         (DWMAPI.@)
 */
HRESULT WINAPI DwmUpdateThumbnailProperties(HTHUMBNAIL thumbnail, const DWM_THUMBNAIL_PROPERTIES *props)
{
    FIXME("(%p, %p) stub\n", thumbnail, props);
    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmSetPresentParameters         (DWMAPI.@)
 */
HRESULT WINAPI DwmSetPresentParameters(HWND hwnd, DWM_PRESENT_PARAMETERS *params)
{
    FIXME("(%p %p) stub\n", hwnd, params);
    return S_OK;
};

/**********************************************************************
 *           DwmSetIconicLivePreviewBitmap         (DWMAPI.@)
 */
HRESULT WINAPI DwmSetIconicLivePreviewBitmap(HWND hwnd, HBITMAP hbmp, POINT *pos, DWORD flags)
{
    FIXME("(%p %p %p %lx) stub\n", hwnd, hbmp, pos, flags);
    return S_OK;
};

/**********************************************************************
 *           DwmSetIconicThumbnail         (DWMAPI.@)
 */
HRESULT WINAPI DwmSetIconicThumbnail(HWND hwnd, HBITMAP hbmp, DWORD flags)
{
    FIXME("(%p %p %lx) stub\n", hwnd, hbmp, flags);
    return S_OK;
};

struct colorization_params
{
    DWORD color;
    DWORD afterglow;
    DWORD color_balance;
    DWORD afterglow_balance;
    DWORD blur_balance;
    DWORD glass_attribute;
    BOOL opaque;
};

/* uxtheme, not in a header */
HRESULT WINAPI GetDefaultColorPreference(COLORREF preference[2]);

static const WCHAR dwm_key[] = L"Software\\Microsoft\\Windows\\DWM";

/* where the user's colors are stored, in the order of the structure */
static const WCHAR * const colorization_values[] =
{
    L"ColorizationColor", L"ColorizationAfterglow", L"ColorizationColorBalance", L"ColorizationAfterglowBalance",
    L"ColorizationBlurBalance", L"ColorizationGlassAttribute", L"ColorizationOpaqueBlend",
};

/**********************************************************************
 *           DwmpGetColorizationParameters         (DWMAPI.@)
 */
HRESULT WINAPI DwmpGetColorizationParameters(struct colorization_params *params)
{
    static const struct colorization_params defaults = { 0, 0, 8, 43, 49, 0, FALSE };
    COLORREF default_colors[2]; /* for Start and the accent color */
    unsigned int i;

    TRACE("(%p)\n", params);

    *params = defaults;
    if (RegGetValueW(HKEY_CURRENT_USER, dwm_key, L"ColorizationColor", RRF_RT_REG_DWORD, NULL, NULL, NULL) &&
        SUCCEEDED(GetDefaultColorPreference(default_colors)))
    {
        params->color = params->afterglow = 0xc4000000 | GetRValue(default_colors[1]) << 16 |
                                            GetGValue(default_colors[1]) << 8 | GetBValue(default_colors[1]);
    }
    for (i = 0; i < ARRAY_SIZE(colorization_values); i++)
    {
        DWORD value, size = sizeof(value);

        if (!RegGetValueW(HKEY_CURRENT_USER, dwm_key, colorization_values[i], RRF_RT_REG_DWORD, NULL, &value, &size))
            ((DWORD *)params)[i] = value;
    }
    return S_OK;
}

/**********************************************************************
 *           DwmGetColorizationColor      (DWMAPI.@)
 */
HRESULT WINAPI DwmGetColorizationColor(DWORD *colorization, BOOL *opaque_blend)
{
    struct colorization_params params;

    TRACE("(%p, %p)\n", colorization, opaque_blend);

    if (!colorization || !opaque_blend) return E_INVALIDARG;

    DwmpGetColorizationParameters(&params);
    *colorization = params.color;
    *opaque_blend = params.opaque;
    return S_OK;
}

/**********************************************************************
 *           DwmpSetColorizationParameters         (DWMAPI.131)
 */
HRESULT WINAPI DwmpSetColorizationParameters(const struct colorization_params *params, DWORD unknown)
{
    unsigned int i;

    TRACE("(%p %#lx)\n", params, unknown);

    for (i = 0; i < ARRAY_SIZE(colorization_values); i++)
        RegSetKeyValueW(HKEY_CURRENT_USER, dwm_key, colorization_values[i], REG_DWORD, (const DWORD *)params + i, sizeof(DWORD));
    SendNotifyMessageW(HWND_BROADCAST, WM_DWMCOLORIZATIONCOLORCHANGED, params->color, params->opaque);
    return S_OK;
}

/**********************************************************************
 *           DwmpIsCompositionCapable         (DWMAPI.106)
 *
 * The first result is probably about the session, the second about the display.
 */
HRESULT WINAPI DwmpIsCompositionCapable(BOOL *session, BOOL *display)
{
    TRACE("(%p %p)\n", session, display);

    if (session) *session = TRUE;
    if (display) *display = TRUE;
    return S_OK;
}

/**********************************************************************
 *           DwmpGetGlobalState         (DWMAPI.107)
 */
HRESULT WINAPI DwmpGetGlobalState(void *state)
{
    FIXME("(%p) stub\n", state);
    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmShowContact         (DWMAPI.@)
 */
HRESULT WINAPI DwmShowContact(DWORD pointer_id, enum DWM_SHOWCONTACT showcontact)
{
    FIXME("pointer_id %#lx, showcontact %#x stub\n", pointer_id, showcontact);
    return S_OK;
}

/*
 * Private DWM entry points that Windows 10's native shell imports by ordinal:
 * window transitions, thumbnails, live preview and accent blur. None of these
 * effects is implemented. Composition itself is on (DwmIsCompositionEnabled),
 * so they don't fail with DWM_E_COMPOSITIONDISABLED.
 */

/**********************************************************************
 *           DwmpActivateLivePreview (DWMAPI.113)
 */
HRESULT WINAPI DwmpActivateLivePreview(void)
{
    TRACE("\n");
    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmpQueryThumbnailType (DWMAPI.114)
 */
HRESULT WINAPI DwmpQueryThumbnailType(void)
{
    TRACE("\n");
    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmpRegisterThumbnail (DWMAPI.124)
 */
HRESULT WINAPI DwmpRegisterThumbnail(void)
{
    TRACE("\n");
    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmpBeginTransitionRequest (DWMAPI.138)
 */
HRESULT WINAPI DwmpBeginTransitionRequest(void)
{
    TRACE("\n");
    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmpTransitionWindow (DWMAPI.139)
 */
HRESULT WINAPI DwmpTransitionWindow(void)
{
    TRACE("\n");
    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmpEndTransitionRequest (DWMAPI.140)
 */
HRESULT WINAPI DwmpEndTransitionRequest(void)
{
    TRACE("\n");
    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmpTransitionWindowWithRects (DWMAPI.141)
 */
HRESULT WINAPI DwmpTransitionWindowWithRects(void)
{
    TRACE("\n");
    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmpUpdateAccentBlurRect (DWMAPI.159)
 */
HRESULT WINAPI DwmpUpdateAccentBlurRect(void)
{
    TRACE("\n");
    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmRenderGesture         (DWMAPI.@)
 */
HRESULT WINAPI DwmRenderGesture(int type, UINT count, const DWORD *ids, const POINT *points)
{
    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmTetherContact         (DWMAPI.@)
 */
HRESULT WINAPI DwmTetherContact(DWORD id, BOOL enable, POINT pt)
{
    return E_NOTIMPL;
}

/**********************************************************************
 *           DwmGetUnmetTabRequirements         (DWMAPI.@)
 */
HRESULT WINAPI DwmGetUnmetTabRequirements(HWND hwnd, enum DWM_TAB_WINDOW_REQUIREMENTS *requirements)
{
    TRACE("%p %p\n", hwnd, requirements);

    if (!requirements) return E_INVALIDARG;
    /* the system has no window tabs */
    *requirements = DWMTWR_IMPLEMENTED_BY_SYSTEM;
    return S_OK;
}

/* stubs for the native Windows 10 shell; signatures not modelled */
/***********************************************************************
 *      DwmQueryThumbnailSourceSize
 */
LONG WINAPI DwmQueryThumbnailSourceSize(void)
{
    FIXME("stub\n");
    return E_NOTIMPL;
}
