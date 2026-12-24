/*
 * Window theming support
 *
 * Copyright 2022 Zhiyi Zhang for CodeWeavers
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

#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "winreg.h"
#include "ntuser.h"
#include "uxthemedll.h"
#include "vssym32.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(uxtheme);

#define WM_POPUPSYSTEMMENU 0x0313

static void uxtheme_draw_menu_button(HTHEME theme, HWND hwnd, HDC hdc, enum NONCLIENT_BUTTON_TYPE type,
                                     RECT rect, BOOL down, BOOL grayed)
{
    int part, state;

    switch (type)
    {
    case MENU_CLOSE_BUTTON:
        part = WP_MDICLOSEBUTTON;
        break;
    case MENU_MIN_BUTTON:
        part = WP_MDIMINBUTTON;
        break;
    case MENU_RESTORE_BUTTON:
        part = WP_MDIRESTOREBUTTON;
        break;
    case MENU_HELP_BUTTON:
        part = WP_MDIHELPBUTTON;
        break;
    /* There is no WP_MDIMAXBUTTON */
    default:
        user_api.pNonClientButtonDraw(hwnd, hdc, type, rect, down, grayed, FALSE);
        return;
    }

    if (grayed)
        state = MINBS_DISABLED;
    else if (down)
        state = MINBS_PUSHED;
    else
        state = MINBS_NORMAL;

    if (IsThemeBackgroundPartiallyTransparent(theme, part, state))
        DrawThemeParentBackground(hwnd, hdc, &rect);
    DrawThemeBackground(theme, hdc, part, state, &rect, NULL);
}

/* Strength of the title and the buttons of an inactive window. It was measured on Windows and is not in the theme. */
#define INACTIVE_PERCENT 40

struct frame_colors
{
    COLORREF back;     /* title bar */
    COLORREF side;     /* the rest of the frame */
    COLORREF text;     /* title and buttons */
    COLORREF border;   /* line around the window */
    BOOL light_text;   /* white title and buttons */
    BOOL high_contrast;
    /* for themes without pictures of the title bar buttons: */
    COLORREF pressed;  /* behind a button that is held down */
    COLORREF close;    /* the same for the close button */
    COLORREF grayed;   /* a disabled button */
};

static BYTE blend_channel(BYTE color, BYTE back, int percent)
{
    return (color * percent + back * (100 - percent)) / 100; /* rounded down, as the title text in Windows */
}

static COLORREF blend_color(COLORREF color, COLORREF back, int percent)
{
    return RGB(blend_channel(GetRValue(color), GetRValue(back), percent),
               blend_channel(GetGValue(color), GetGValue(back), percent),
               blend_channel(GetBValue(color), GetBValue(back), percent));
}

/* the user's settings for the compositor */
static BOOL get_dwm_setting(const WCHAR *name, DWORD *value)
{
    DWORD size = sizeof(*value);

    return !RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", name, RRF_RT_REG_DWORD, NULL, value, &size);
}

/* The user can choose the accent color for title bars and for the line around windows. */
static BOOL is_title_colored(void)
{
    DWORD value;

    return get_dwm_setting(L"ColorPrevalence", &value) && value == 1;
}

static COLORREF get_title_color(BOOL active, COLORREF default_color)
{
    DWORD value;

    /* only a registry setting, usually it doesn't exist */
    if (!active) return get_dwm_setting(L"AccentColorInactive", &value) ? value & 0xffffff : default_color;

    if (get_dwm_setting(L"AccentColor", &value)) return value & 0xffffff;
    if (get_dwm_setting(L"ColorizationColor", &value)) return RGB((value >> 16) & 0xff, (value >> 8) & 0xff, value & 0xff);
    return default_color;
}

/* The user's color, mixed with a light gray. */
static COLORREF get_accent_border_color(void)
{
    COLORREF color = DEFAULT_ACCENT_COLOR;
    DWORD value, balance;

    if (get_dwm_setting(L"ColorizationColor", &value)) color = RGB((value >> 16) & 0xff, (value >> 8) & 0xff, value & 0xff);
    if (!get_dwm_setting(L"ColorizationColorBalance", &balance)) balance = 89;
    if (balance > 100) balance = 80;
#define MIX(c) (((c) * balance + 0xd9 * (100 - balance) + 50) / 100)
    return RGB(MIX(GetRValue(color)), MIX(GetGValue(color)), MIX(GetBValue(color)));
#undef MIX
}

/* Parts of the class DWMWindow. Symbols have four sizes, for 96, 120, 144 and 192 dpi. All are pictures with the
 * states of a button from top to bottom: normal, hot, pushed, disabled. */
enum dwm_window_part
{
    DWMWP_BUTTONACTIVECAPTION      = 3,
    DWMWP_BUTTONACTIVECAPTIONEND   = 5,  /* the button at the left end */
    DWMWP_BUTTONACTIVECLOSE        = 7,
    DWMWP_BUTTONACTIVECLOSEALONE   = 9,
    DWMWP_BUTTONCLOSEGLYPH96       = 11,
    DWMWP_BUTTONMAXGLYPH96         = 19,
    DWMWP_BUTTONMINGLYPH96         = 23,
    DWMWP_BUTTONRESTOREGLYPH96     = 27,
    DWMWP_SMALLBUTTONACTIVECLOSE   = 36,
    DWMWP_SMALLBUTTONCLOSEGLYPH96  = 38,
    DWMWP_TOPFRAME                 = 46, /* states: active, inactive */
    DWMWP_BUTTONCLOSEGLYPH96DARK   = 64, /* for dark windows, that is, light symbols */
    DWMWP_BUTTONMAXGLYPH96DARK     = 72,
    DWMWP_BUTTONMINGLYPH96DARK     = 76,
    DWMWP_BUTTONRESTOREGLYPH96DARK = 80,
    DWMWP_SMALLBUTTONCLOSEGLYPH96DARK = 84,
    DWMWP_BUTTONACTIVECAPTIONDARK    = 88,
    DWMWP_BUTTONACTIVECAPTIONENDDARK = 90,
};

/* With high contrast the theme says which system colors to use */
static BOOL get_high_contrast_colors(HWND hwnd, BOOL active, struct frame_colors *colors)
{
    int state = active ? 1 : 2, index = (state - 1) * 2;
    HTHEME theme;
    BOOL ret;

    if (!(theme = MSSTYLES_OpenHighContrastClass(L"DWMWindow", GetDpiForWindow(hwnd)))) return FALSE;
    memset(colors, 0, sizeof(*colors));
    ret = MSSTYLES_GetHighContrastColor(theme, DWMWP_TOPFRAME, 0, TMT_HC_COLORLIST, TMT_HC_IMAGE, index, &colors->border) &&
          MSSTYLES_GetHighContrastColor(theme, DWMWP_TOPFRAME, 0, TMT_HC_COLORLIST, TMT_HC_IMAGE, index + 1, &colors->back) &&
          MSSTYLES_GetHighContrastColor(theme, DWMWP_TOPFRAME, state, TMT_HC_COLOR, TMT_HC_TEXT, 0, &colors->text);
    colors->side = colors->back;
    colors->text = blend_color(colors->text, colors->back, active ? 100 : INACTIVE_PERCENT);
    colors->high_contrast = TRUE;
    CloseThemeData(theme);
    return ret;
}

/* The only place that knows the colors of frames and title bars. Returns FALSE for system colors.
 *
 * In Windows 10 the compositor draws the frame, and not in system colors. We do the same for themes that were
 * made for it. dwmapi sets the property for a dark window. The buttons are in the theme, see draw_atlas_button.
 *
 * The colors are measured on Windows 10. White, black and 0x2b2b2b don't change with any setting and are not
 * in the theme. The line around a window is translucent there; ours is the result on a medium gray. */
static BOOL get_frame_colors(HWND hwnd, BOOL active, struct frame_colors *colors)
{
    static const COLORREF white = RGB(255, 255, 255), black = RGB(0, 0, 0), dark_inactive = RGB(43, 43, 43);
    static const COLORREF line_light = RGB(69, 69, 69), line_dark = RGB(82, 82, 82), line_inactive = RGB(107, 107, 107);
    static const COLORREF close = RGB(232, 17, 35);
    BOOL dark = !!GetPropW(hwnd, L"__wine_dwm_dark_mode");

    if (GetIsImmersiveColorUsingHighContrast(0))
    {
        if (get_high_contrast_colors(hwnd, active, colors)) return TRUE;
    }
    else if (dark || MSSTYLES_IsCompiledTheme())
    {
        BOOL colored = is_title_colored();

        colors->side = !dark ? white : active ? black : dark_inactive;
        colors->back = colored ? get_title_color(active, colors->side) : colors->side;
        /* text and buttons only depend on the brightness of the title bar */
        colors->light_text = 2 * GetRValue(colors->back) + 5 * GetGValue(colors->back) + GetBValue(colors->back) <= 1024;
        colors->text = blend_color(colors->light_text ? white : black, colors->back, active ? 100 : INACTIVE_PERCENT);
        if (!active) colors->border = line_inactive;
        else if (colored) colors->border = get_accent_border_color();
        else colors->border = dark ? line_dark : line_light;
        colors->pressed = colors->grayed = blend_color(colors->text, colors->back, 20);
        colors->close = blend_color(close, colors->back, 60);
        colors->high_contrast = FALSE;
        return TRUE;
    }

    colors->back = GetSysColor(active ? COLOR_ACTIVECAPTION : COLOR_INACTIVECAPTION);
    colors->text = GetSysColor(active ? COLOR_CAPTIONTEXT : COLOR_INACTIVECAPTIONTEXT);
    colors->border = GetSysColor(active ? COLOR_ACTIVEBORDER : COLOR_INACTIVEBORDER);
    colors->pressed = RGB(GetRValue(colors->back) * 4 / 5, GetGValue(colors->back) * 4 / 5,
                          GetBValue(colors->back) * 4 / 5);
    colors->close = blend_color(close, white, 60);
    colors->grayed = GetSysColor(COLOR_GRAYTEXT);
    colors->side = colors->back;
    colors->light_text = FALSE;
    colors->high_contrast = FALSE;
    return FALSE;
}

/* the color of the title bar of a window, which is visible through some theme parts */
COLORREF get_frame_color(HWND hwnd)
{
    struct frame_colors colors;

    get_frame_colors(hwnd, NtUserIsFrameActive(hwnd), &colors);
    return colors.back;
}

/* the place of a picture for a state in the atlas */
static BOOL get_atlas_rect(HTHEME theme, int part, int state, RECT *rect)
{
    int count = 1, height;

    if (FAILED(GetThemeRect(theme, part, state, TMT_ATLASRECT, rect))) return FALSE;
    GetThemeInt(theme, part, state, TMT_IMAGECOUNT, &count);
    height = (rect->bottom - rect->top) / max(count, 1);
    rect->top += (min(state, count) - 1) * height;
    rect->bottom = rect->top + height;
    return !IsRectEmpty(rect);
}

/* The pictures have transparent edges. Get their size from the picture for the state "hot". */
static void get_transparent_edges(HBITMAP atlas, const RECT *rect, RECT *edges)
{
    int x, y, left = rect->right, top = rect->bottom, right = rect->left, bottom = rect->top;
    const DWORD *row;
    DIBSECTION dib;

    SetRectEmpty(edges);
    if (GetObjectW(atlas, sizeof(dib), &dib) != sizeof(dib) || dib.dsBm.bmBitsPixel != 32) return;
    if (rect->left < 0 || rect->top < 0 || rect->right > dib.dsBm.bmWidth || rect->bottom > dib.dsBm.bmHeight) return;

    for (y = rect->top; y < rect->bottom; y++)
    {
        row = (const DWORD *)dib.dsBm.bmBits + (dib.dsBm.bmHeight - 1 - y) * dib.dsBm.bmWidth;
        for (x = rect->left; x < rect->right; x++)
        {
            if (!(row[x] >> 24)) continue;
            left = min(left, x);
            right = max(right, x + 1);
            top = min(top, y);
            bottom = y + 1;
        }
    }
    if (left < right) SetRect(edges, left - rect->left, top - rect->top, rect->right - right, rect->bottom - bottom);
}

/* draw a part, with corners and edges that aren't stretched */
static void draw_atlas_part(HTHEME theme, HDC hdc, HDC atlas_dc, int part, int state, const RECT *dst, BYTE opacity)
{
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, opacity, AC_SRC_ALPHA};
    int src_x[4], src_y[4], dst_x[4], dst_y[4], x, y;
    MARGINS margins = {0};
    RECT src;

    if (!get_atlas_rect(theme, part, state, &src)) return;
    GetThemeMargins(theme, NULL, part, state, TMT_SIZINGMARGINS, NULL, &margins);

    src_x[0] = src.left;
    src_x[1] = src.left + margins.cxLeftWidth;
    src_x[2] = src.right - margins.cxRightWidth;
    src_x[3] = src.right;
    src_y[0] = src.top;
    src_y[1] = src.top + margins.cyTopHeight;
    src_y[2] = src.bottom - margins.cyBottomHeight;
    src_y[3] = src.bottom;
    dst_x[0] = dst->left;
    dst_x[1] = dst->left + margins.cxLeftWidth;
    dst_x[2] = max(dst_x[1], dst->right - margins.cxRightWidth);
    dst_x[3] = dst->right;
    dst_y[0] = dst->top;
    dst_y[1] = dst->top + margins.cyTopHeight;
    dst_y[2] = max(dst_y[1], dst->bottom - margins.cyBottomHeight);
    dst_y[3] = dst->bottom;

    for (y = 0; y < 3; y++)
        for (x = 0; x < 3; x++)
            if (dst_x[x] < dst_x[x + 1] && dst_y[y] < dst_y[y + 1] && src_x[x] < src_x[x + 1] && src_y[y] < src_y[y + 1])
                GdiAlphaBlend(hdc, dst_x[x], dst_y[y], dst_x[x + 1] - dst_x[x], dst_y[y + 1] - dst_y[y],
                              atlas_dc, src_x[x], src_y[y], src_x[x + 1] - src_x[x], src_y[y + 1] - src_y[y], blend);
}

/* the parts for the background and the symbol of a button */
static BOOL get_button_parts(HWND hwnd, enum NONCLIENT_BUTTON_TYPE type, BOOL dark, BOOL active, int *part, int *glyph)
{
    DWORD style = GetWindowLongW(hwnd, GWL_STYLE);
    int dpi = GetDpiForWindow(hwnd);

    switch (type)
    {
    case WINDOW_CLOSE_BUTTON:
        *part = style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX) ? DWMWP_BUTTONACTIVECLOSE : DWMWP_BUTTONACTIVECLOSEALONE;
        *glyph = dark ? DWMWP_BUTTONCLOSEGLYPH96DARK : DWMWP_BUTTONCLOSEGLYPH96;
        break;
    case WINDOW_SMALL_CLOSE_BUTTON:
        *part = DWMWP_SMALLBUTTONACTIVECLOSE;
        *glyph = dark ? DWMWP_SMALLBUTTONCLOSEGLYPH96DARK : DWMWP_SMALLBUTTONCLOSEGLYPH96;
        break;
    case WINDOW_MIN_BUTTON:
        *part = dark ? DWMWP_BUTTONACTIVECAPTIONENDDARK : DWMWP_BUTTONACTIVECAPTIONEND;
        *glyph = dark ? DWMWP_BUTTONMINGLYPH96DARK : DWMWP_BUTTONMINGLYPH96;
        break;
    case WINDOW_MAX_BUTTON:
        *part = dark ? DWMWP_BUTTONACTIVECAPTIONDARK : DWMWP_BUTTONACTIVECAPTION;
        *glyph = dark ? DWMWP_BUTTONMAXGLYPH96DARK : DWMWP_BUTTONMAXGLYPH96;
        break;
    case WINDOW_RESTORE_BUTTON:
        /* the minimize button of a minimized window becomes this one, too */
        *part = style & WS_MINIMIZE ? DWMWP_BUTTONACTIVECAPTIONEND : DWMWP_BUTTONACTIVECAPTION;
        if (dark) *part += DWMWP_BUTTONACTIVECAPTIONDARK - DWMWP_BUTTONACTIVECAPTION;
        *glyph = dark ? DWMWP_BUTTONRESTOREGLYPH96DARK : DWMWP_BUTTONRESTOREGLYPH96;
        break;
    default:
        return FALSE;
    }
    if (!active) (*part)++; /* the inactive parts follow the active ones */
    *glyph += dpi >= 192 ? 3 : dpi >= 144 ? 2 : dpi >= 120 ? 1 : 0;
    return TRUE;
}

static void center_rect(const RECT *rect, const RECT *src, RECT *dst)
{
    dst->left = (rect->left + rect->right - (src->right - src->left)) / 2;
    dst->top = (rect->top + rect->bottom - (src->bottom - src->top)) / 2;
    dst->right = dst->left + src->right - src->left;
    dst->bottom = dst->top + src->bottom - src->top;
}

/* The bitmap of an atlas can only be selected into one DC at a time */
static SRWLOCK atlas_lock = SRWLOCK_INIT;

/* draw the shape of a part in one color */
static void draw_colored_glyph(HDC hdc, HBITMAP atlas, const RECT *src, const RECT *dst, COLORREF color, int percent)
{
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    BITMAPINFO info = {{sizeof(info.bmiHeader)}};
    int x, y, width = src->right - src->left, height = src->bottom - src->top;
    HGDIOBJ old_bitmap;
    HBITMAP bitmap;
    DWORD *bits;
    DIBSECTION dib;
    HDC mem_dc;

    if (GetObjectW(atlas, sizeof(dib), &dib) != sizeof(dib) || dib.dsBm.bmBitsPixel != 32) return;
    if (src->left < 0 || src->top < 0 || src->right > dib.dsBm.bmWidth || src->bottom > dib.dsBm.bmHeight) return;
    if (!(mem_dc = CreateCompatibleDC(hdc))) return;
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    if ((bitmap = CreateDIBSection(mem_dc, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0)))
    {
        for (y = 0; y < height; y++)
        {
            const DWORD *row = (const DWORD *)dib.dsBm.bmBits + (dib.dsBm.bmHeight - 1 - src->top - y) * dib.dsBm.bmWidth;
            for (x = 0; x < width; x++)
            {
                /* Windows applies the opacity of the picture to the color, too. That shows in disabled symbols. */
                DWORD opacity = row[src->left + x] >> 24, alpha = opacity * percent / 100, part = alpha * opacity / 255;
                bits[y * width + x] = alpha << 24 | GetRValue(color) * part / 255 << 16 |
                                      GetGValue(color) * part / 255 << 8 | GetBValue(color) * part / 255;
            }
        }
        old_bitmap = SelectObject(mem_dc, bitmap);
        GdiAlphaBlend(hdc, dst->left, dst->top, width, height, mem_dc, 0, 0, width, height, blend);
        SelectObject(mem_dc, old_bitmap);
        DeleteObject(bitmap);
    }
    DeleteDC(mem_dc);
}

/* With high contrast only the shape of the symbol comes from a picture, the rest are system colors. */
static BOOL draw_high_contrast_button(HWND hwnd, HDC hdc, enum NONCLIENT_BUTTON_TYPE type, const RECT *rect, int state,
                                      BOOL active, const struct frame_colors *colors)
{
    int part, glyph, percent = active ? 100 : INACTIVE_PERCENT;
    COLORREF edge, inside, symbol;
    HTHEME theme;
    HBITMAP atlas;
    HBRUSH brush;
    RECT src, dst;
    BOOL ret;

    if (!get_button_parts(hwnd, type, FALSE, active, &part, &glyph)) return FALSE;
    if (!(theme = MSSTYLES_OpenHighContrastClass(L"DWMWindow", GetDpiForWindow(hwnd)))) return FALSE;

    AcquireSRWLockExclusive(&atlas_lock);
    ret = (atlas = MSSTYLES_LoadAtlas(theme)) && get_atlas_rect(theme, glyph, state, &src) &&
          MSSTYLES_GetHighContrastColor(theme, part, 0, TMT_HC_COLORLIST, TMT_HC_IMAGE, (state - 1) * 2, &edge) &&
          MSSTYLES_GetHighContrastColor(theme, part, 0, TMT_HC_COLORLIST, TMT_HC_IMAGE, (state - 1) * 2 + 1, &inside) &&
          MSSTYLES_GetHighContrastColor(theme, glyph, 0, TMT_HC_COLORLIST, TMT_HC_GLYPH, state - 1, &symbol);
    if (ret)
    {
        brush = CreateSolidBrush(blend_color(inside, colors->back, percent));
        FillRect(hdc, rect, brush);
        DeleteObject(brush);
        brush = CreateSolidBrush(blend_color(edge, colors->back, percent));
        FrameRect(hdc, rect, brush);
        DeleteObject(brush);
        center_rect(rect, &src, &dst);
        draw_colored_glyph(hdc, atlas, &src, &dst, symbol, percent);
    }
    ReleaseSRWLockExclusive(&atlas_lock);
    CloseThemeData(theme);
    return ret;
}

/* Draw a title bar button with the pictures of the theme. rect is the visible part of the button. Returns FALSE
 * when the theme has none. */
static BOOL draw_atlas_button(HWND hwnd, HDC hdc, enum NONCLIENT_BUTTON_TYPE type, const RECT *rect, BOOL down,
                              BOOL grayed, BOOL active)
{
    int part, glyph, state = grayed ? CBS_DISABLED : down ? CBS_PUSHED : CBS_NORMAL;
    BYTE opacity = active || down ? 255 : 255 * INACTIVE_PERCENT / 100;
    struct frame_colors colors;
    RECT src, edges, dst;
    HGDIOBJ old_bitmap;
    HBITMAP atlas;
    HTHEME theme;
    HBRUSH brush;
    HDC atlas_dc;

    if (!get_frame_colors(hwnd, active, &colors)) return FALSE;
    if (colors.high_contrast) return draw_high_contrast_button(hwnd, hdc, type, rect, state, active || down, &colors);

    if (!get_button_parts(hwnd, type, colors.light_text, active, &part, &glyph)) return FALSE;
    if (!(theme = OpenThemeDataForDpi(NULL, L"DWMWindow", GetDpiForWindow(hwnd)))) return FALSE;
    AcquireSRWLockExclusive(&atlas_lock);
    if (!(atlas = MSSTYLES_LoadAtlas(theme)) || !get_atlas_rect(theme, part, CBS_HOT, &src) ||
            !(atlas_dc = CreateCompatibleDC(hdc)))
    {
        ReleaseSRWLockExclusive(&atlas_lock);
        CloseThemeData(theme);
        return FALSE;
    }
    old_bitmap = SelectObject(atlas_dc, atlas);

    brush = CreateSolidBrush(colors.back);
    FillRect(hdc, rect, brush);
    DeleteObject(brush);

    get_transparent_edges(atlas, &src, &edges);
    SetRect(&dst, rect->left - edges.left, rect->top - edges.top, rect->right + edges.right, rect->bottom + edges.bottom);
    draw_atlas_part(theme, hdc, atlas_dc, part, state, &dst, opacity);

    if (get_atlas_rect(theme, glyph, state, &src))
    {
        center_rect(rect, &src, &dst);
        draw_atlas_part(theme, hdc, atlas_dc, glyph, state, &dst, opacity);
    }

    SelectObject(atlas_dc, old_bitmap);
    DeleteDC(atlas_dc);
    ReleaseSRWLockExclusive(&atlas_lock);
    CloseThemeData(theme);
    return TRUE;
}

/* the flat title bar buttons of Windows 10 */
static void draw_title_button(HWND hwnd, HDC hdc, enum NONCLIENT_BUTTON_TYPE type, const RECT *rect,
                              BOOL down, BOOL grayed, BOOL active)
{
    int size, dpi = GetDpiForWindow(hwnd), x, y, back;
    struct frame_colors colors;
    COLORREF color, back_color;
    HPEN pen, old_pen;
    HBRUSH brush;

    if (draw_atlas_button(hwnd, hdc, type, rect, down, grayed, active)) return;

    get_frame_colors(hwnd, active, &colors);
    back_color = colors.back;
    color = grayed ? colors.grayed : colors.text;

    if (down)
    {
        if (type == WINDOW_CLOSE_BUTTON)
        {
            back_color = colors.close;
            color = RGB(255, 255, 255);
        }
        else back_color = colors.pressed;
    }

    brush = CreateSolidBrush(back_color);
    FillRect(hdc, rect, brush);
    DeleteObject(brush);

    size = MulDiv(10, dpi, 96);
    x = (rect->left + rect->right - size) / 2;
    y = (rect->top + rect->bottom - size) / 2;
    pen = CreatePen(PS_SOLID, max(1, dpi / 96), color);
    old_pen = SelectObject(hdc, pen);
    brush = SelectObject(hdc, GetStockObject(NULL_BRUSH));

    switch (type)
    {
    case WINDOW_CLOSE_BUTTON:
        MoveToEx(hdc, x, y, NULL);
        LineTo(hdc, x + size, y + size);
        MoveToEx(hdc, x, y + size - 1, NULL);
        LineTo(hdc, x + size, y - 1);
        break;
    case WINDOW_MIN_BUTTON:
        MoveToEx(hdc, x, y + size / 2, NULL);
        LineTo(hdc, x + size, y + size / 2);
        break;
    case WINDOW_MAX_BUTTON:
        Rectangle(hdc, x, y, x + size, y + size);
        break;
    case WINDOW_RESTORE_BUTTON:
        back = size / 5;
        Rectangle(hdc, x, y + back, x + size - back, y + size);
        MoveToEx(hdc, x + back, y + back, NULL);
        LineTo(hdc, x + back, y);
        LineTo(hdc, x + size - 1, y);
        LineTo(hdc, x + size - 1, y + size - 1 - back);
        LineTo(hdc, x + size - 1 - back, y + size - 1 - back);
        break;
    default:
        break;
    }

    SelectObject(hdc, brush);
    DeleteObject(SelectObject(hdc, old_pen));
}

/* returns FALSE for a button that win32u has to draw */
BOOL WINAPI UXTHEME_NonClientButtonDraw(HWND hwnd, HDC hdc, enum NONCLIENT_BUTTON_TYPE type,
                                        RECT rect, BOOL down, BOOL grayed, BOOL active)
{
    HTHEME theme;

    if (type == WINDOW_SMALL_CLOSE_BUTTON)
    {
        /* the rectangle is the space for the cross, 11 of 19 pixels */
        int edge = MulDiv(rect.right - rect.left, 4, 11);

        InflateRect(&rect, edge, edge);
        return draw_atlas_button(hwnd, hdc, type, &rect, down, grayed, active);
    }

    theme = OpenThemeDataForDpi(NULL, L"Window", GetDpiForWindow(hwnd));
    if (!theme) return user_api.pNonClientButtonDraw(hwnd, hdc, type, rect, down, grayed, active);

    switch (type)
    {
    case MENU_CLOSE_BUTTON:
    case MENU_MIN_BUTTON:
    case MENU_MAX_BUTTON:
    case MENU_RESTORE_BUTTON:
    case MENU_HELP_BUTTON:
        uxtheme_draw_menu_button(theme, hwnd, hdc, type, rect, down, grayed);
        break;
    case WINDOW_CLOSE_BUTTON:
    case WINDOW_MIN_BUTTON:
    case WINDOW_MAX_BUTTON:
    case WINDOW_RESTORE_BUTTON:
        draw_title_button(hwnd, hdc, type, &rect, down, grayed, active);
        break;
    default:
        break;
    }

    CloseThemeData(theme);
    return TRUE;
}

static HFONT create_caption_font(UINT dpi, BOOL small)
{
    NONCLIENTMETRICSW metrics = {.cbSize = sizeof(metrics)};

    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi);
    return CreateFontIndirectW(small ? &metrics.lfSmCaptionFont : &metrics.lfCaptionFont);
}

static BOOL is_close_disabled(HWND hwnd)
{
    UINT state = GetMenuState(GetSystemMenu(hwnd, FALSE), SC_CLOSE, MF_BYCOMMAND);
    return state == ~0u || (state & (MF_DISABLED | MF_GRAYED));
}

/* a button that the window has; hit is HTCLOSE, HTMAXBUTTON or HTMINBUTTON */
static void draw_window_button(HWND hwnd, HDC hdc, const struct WINDOW_FRAME *frame, int hit, BOOL down)
{
    const RECT *rect = hit == HTCLOSE ? &frame->close : hit == HTMAXBUTTON ? &frame->max : &frame->min;
    enum NONCLIENT_BUTTON_TYPE type;
    BOOL grayed;

    if (IsRectEmpty(rect)) return;
    if (hit == HTCLOSE)
    {
        type = WINDOW_CLOSE_BUTTON;
        grayed = is_close_disabled(hwnd);
    }
    else if (hit == HTMAXBUTTON)
    {
        type = (frame->style & WS_MAXIMIZE) ? WINDOW_RESTORE_BUTTON : WINDOW_MAX_BUTTON;
        grayed = !(frame->style & WS_MAXIMIZEBOX);
    }
    else
    {
        type = (frame->style & WS_MINIMIZE) ? WINDOW_RESTORE_BUTTON : WINDOW_MIN_BUTTON;
        grayed = !(frame->style & WS_MINIMIZEBOX);
    }
    draw_title_button(hwnd, hdc, type, rect, down, grayed, frame->active);
}

/* What is in a title bar: icon, text and buttons. All windows get theirs here. */
static void draw_title_bar(HWND hwnd, HDC hdc, const struct WINDOW_FRAME *frame, HICON icon, UINT dpi,
                           const RECT *title, UINT format)
{
    struct frame_colors colors;
    COLORREF old_color;
    HFONT font, old_font;
    WCHAR text[MAX_PATH];
    RECT rect = *title;

    if (icon) DrawIconEx(hdc, frame->icon.left, frame->icon.top, icon, frame->icon.right - frame->icon.left,
                         frame->icon.bottom - frame->icon.top, 0, NULL, DI_NORMAL);

    /* win32u asks for the small button of a tool window */
    if (!(frame->ex_style & WS_EX_TOOLWINDOW))
    {
        draw_window_button(hwnd, hdc, frame, HTMINBUTTON, FALSE);
        draw_window_button(hwnd, hdc, frame, HTMAXBUTTON, FALSE);
        draw_window_button(hwnd, hdc, frame, HTCLOSE, FALSE);
    }

    get_frame_colors(hwnd, frame->active, &colors);
    font = create_caption_font(dpi, !!(frame->ex_style & WS_EX_TOOLWINDOW));
    old_font = SelectObject(hdc, font);
    old_color = SetTextColor(hdc, colors.text);
    SetBkMode(hdc, TRANSPARENT);
    if (InternalGetWindowText(hwnd, text, ARRAY_SIZE(text)))
        DrawTextW(hdc, text, -1, &rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | format);
    SetTextColor(hdc, old_color);
    DeleteObject(SelectObject(hdc, old_font));
}

static void fill_border(HDC hdc, const RECT *rect, const RECT *inside, int color)
{
    HBRUSH brush = GetSysColorBrush(color);
    RECT side;

    SetRect(&side, rect->left, rect->top, rect->right, inside->top);
    FillRect(hdc, &side, brush);
    SetRect(&side, rect->left, inside->bottom, rect->right, rect->bottom);
    FillRect(hdc, &side, brush);
    SetRect(&side, rect->left, rect->top, inside->left, rect->bottom);
    FillRect(hdc, &side, brush);
    SetRect(&side, inside->right, rect->top, rect->right, rect->bottom);
    FillRect(hdc, &side, brush);
}

/* the line around a window */
static void draw_border_line(HDC hdc, const RECT *rect, const struct frame_colors *colors, DWORD style)
{
    HBRUSH brush;

    /* the frame of a maximized window is outside of the screen */
    if (colors->border == colors->back || (style & WS_MAXIMIZE)) return;
    brush = CreateSolidBrush(colors->border);
    FrameRect(hdc, rect, brush);
    DeleteObject(brush);
}

static struct ribbon_drawing *get_ribbon_drawing(HWND hwnd);

/* the frame and the title bar of a window; win32u calls this when it paints them */
BOOL WINAPI UXTHEME_WindowFrameDraw(HWND hwnd, HDC hdc, HICON icon, const struct WINDOW_FRAME *frame)
{
    const DWORD style = frame->style, ex_style = frame->ex_style;
    struct frame_colors colors;
    RECT caption = frame->caption;
    BOOL gradient = FALSE;
    HTHEME theme;
    HBRUSH brush;
    int color;

    if (!(theme = OpenThemeDataForDpi(NULL, L"Window", GetDpiForWindow(hwnd)))) return FALSE;
    CloseThemeData(theme);

    /* A popup window with only a thin border keeps it in the system color, a dark one too. */
    if (get_frame_colors(hwnd, frame->active, &colors) &&
        ((style & WS_CAPTION) == WS_CAPTION || (style & WS_THICKFRAME)))
    {
        /* everything that isn't the client area */
        brush = CreateSolidBrush(colors.side);
        FillRect(hdc, &frame->window, brush);
        DeleteObject(brush);
        if (colors.back != colors.side && !IsRectEmpty(&caption))
        {
            RECT title = frame->window;

            title.bottom = caption.bottom;
            brush = CreateSolidBrush(colors.back);
            FillRect(hdc, &title, brush);
            DeleteObject(brush);
        }
        draw_border_line(hdc, &frame->window, &colors, style);
    }
    else
    {
        fill_border(hdc, &frame->border, &frame->edge, frame->active ? COLOR_ACTIVEBORDER : COLOR_INACTIVEBORDER);

        if (ex_style & (WS_EX_DLGMODALFRAME | WS_EX_CLIENTEDGE)) color = COLOR_3DFACE;
        else if (ex_style & WS_EX_STATICEDGE) color = COLOR_WINDOWFRAME;
        else if (style & (WS_DLGFRAME | WS_THICKFRAME)) color = COLOR_3DFACE;
        else color = COLOR_WINDOWFRAME;
        fill_border(hdc, &frame->edge, &frame->inside, color);

        if (!IsRectEmpty(&caption))
        {
            /* a line below the title bar */
            RECT line = caption;

            if ((ex_style & (WS_EX_STATICEDGE | WS_EX_CLIENTEDGE | WS_EX_DLGMODALFRAME)) == WS_EX_STATICEDGE)
                color = COLOR_WINDOWFRAME;
            else color = COLOR_3DFACE;
            line.top = line.bottom - 1;
            FillRect(hdc, &line, GetSysColorBrush(color));

            line = caption;
            line.bottom--;
            SystemParametersInfoW(SPI_GETGRADIENTCAPTIONS, 0, &gradient, 0);
            DrawCaptionTempW(hwnd, hdc, &line, 0, 0, NULL, (frame->active ? DC_ACTIVE : 0) | (gradient ? DC_GRADIENT : 0));
        }
    }

    /* the ribbon has its own title bar, see below */
    if (IsRectEmpty(&caption) || get_ribbon_drawing(hwnd)) return TRUE;

    if (icon) caption.left += frame->icon.right - frame->icon.left + 2;
    caption.left += 2;
    caption.bottom--;
    /* the text ends at the first button */
    if (style & WS_SYSMENU)
    {
        if (ex_style & WS_EX_TOOLWINDOW) caption.right -= GetSystemMetrics(SM_CYCAPTION);
        else caption.right = IsRectEmpty(&frame->min) ? frame->close.left : frame->min.left;
    }
    draw_title_bar(hwnd, hdc, frame, icon, GetDpiForSystem(), &caption, 0);
    return TRUE;
}

/* The background of a menu bar. Themes since Vista have a picture for it, before that it was a system color. */
BOOL WINAPI UXTHEME_MenuBarDraw(HWND hwnd, HDC hdc, const RECT *rect, const RECT *clip, BOOL active)
{
    HTHEME theme;
    HRESULT hr;

    if (!MSSTYLES_IsCompiledTheme()) return FALSE;
    if (!(theme = OpenThemeDataForDpi(NULL, L"Menu", GetDpiForWindow(hwnd)))) return FALSE;
    hr = DrawThemeBackground(theme, hdc, MENU_BARBACKGROUND, active ? MB_ACTIVE : MB_INACTIVE, rect, clip);
    CloseThemeData(theme);
    return SUCCEEDED(hr);
}

/* Title bars shared with the Windows ribbon (UIRibbon.dll).
 *
 * The ribbon draws its small toolbar in the title bar of the window. For this it stores an object as
 * a property of the window; the theme engine then lets the client area begin at the top of the window,
 * draws icon, title and buttons there, and asks the object where its parts are and to draw them. */

#define RIBBON_PROPERTY ((const WCHAR *)MAKEINTATOM(0xa91c))
#define RIBBON_SIGNATURE1 0x353de55a
#define RIBBON_SIGNATURE2 0x3b68b4bb

enum ribbon_element
{
    RIBBON_TOOLBAR,
    RIBBON_CONTEXT_TABS,   /* headings above the tabs that depend on the selection */
    RIBBON_ELEMENT_COUNT,
};

struct ribbon_drawing;

struct ribbon_drawing_vtbl
{
    void *(WINAPI *destructor)(struct ribbon_drawing *This, UINT flags);
    /* all positions are relative to the window */
    HRESULT (WINAPI *GetRect)(struct ribbon_drawing *This, enum ribbon_element element, BOOL maximized,
                              const RECT *caption, RECT *rect);
    HRESULT (WINAPI *OnNcPaint)(struct ribbon_drawing *This, enum ribbon_element element, HDC hdc);
    HRESULT (WINAPI *OnNcHitTest)(struct ribbon_drawing *This, enum ribbon_element element, POINT pt, int *hit);
    HRESULT (WINAPI *OnNcMouseEvent)(struct ribbon_drawing *This, enum ribbon_element element, BOOL inside,
                                     UINT msg, WPARAM wparam, POINT pt);
    HRESULT (WINAPI *OnSizeMoveEvent)(struct ribbon_drawing *This, UINT msg);
    HRESULT (WINAPI *OnGetObject)(struct ribbon_drawing *This, HWND hwnd, WPARAM wparam, LPARAM lparam,
                                  LRESULT *result);
    HRESULT (WINAPI *OnCaptionFontChanged)(struct ribbon_drawing *This, HFONT font);
};

struct ribbon_drawing
{
    const struct ribbon_drawing_vtbl *vtbl;
    DECLSPEC_ALIGN(8) UINT signature1;
    DECLSPEC_ALIGN(8) UINT signature2;
};

#define ICON_MARGIN 4

struct ribbon_frame
{
    struct ribbon_drawing *drawing;
    struct WINDOW_FRAME window;   /* only what draw_title_bar() needs */
    int width;         /* of the window */
    int border;        /* resize border */
    int height;        /* of the title bar, with the border */
    RECT caption;      /* what is left between the icon and the buttons */
};

/* win32u decides where the buttons are. Only their height is different, because the title bar begins at the top
 * of the window. */
static void get_ribbon_title_buttons(HWND hwnd, const RECT *window, struct ribbon_frame *frame)
{
    TITLEBARINFOEX info = {.cbSize = sizeof(info)};
    RECT *buttons[] = {&frame->window.close, &frame->window.max, &frame->window.min};
    int i;

    user_api.pDefWindowProc(hwnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)&info, TRUE);
    frame->window.close = info.rgrect[5];
    frame->window.max = info.rgrect[3];
    frame->window.min = info.rgrect[2];
    for (i = 0; i < ARRAY_SIZE(buttons); i++)
    {
        if (IsRectEmpty(buttons[i])) continue;
        OffsetRect(buttons[i], -window->left, -window->top);
        buttons[i]->top = (frame->window.style & WS_MAXIMIZE) ? frame->border : 1;
        buttons[i]->bottom = frame->height - 1;
        frame->caption.right = min(frame->caption.right, buttons[i]->left);
    }
}

/* the object of a window with a ribbon in its title bar */
static struct ribbon_drawing *get_ribbon_drawing(HWND hwnd)
{
    DWORD style = GetWindowLongW(hwnd, GWL_STYLE), pid;
    struct ribbon_drawing *drawing;

    if (!(drawing = GetPropW(hwnd, RIBBON_PROPERTY))) return NULL;
    if (!GetWindowThreadProcessId(hwnd, &pid) || pid != GetCurrentProcessId()) return NULL;
    if (drawing->signature1 != RIBBON_SIGNATURE1 || drawing->signature2 != RIBBON_SIGNATURE2) return NULL;
    if ((style & WS_CAPTION) != WS_CAPTION || (style & (WS_CHILD | WS_MINIMIZE))) return NULL;
    return drawing;
}

static BOOL get_ribbon_frame(HWND hwnd, struct ribbon_frame *frame)
{
    struct ribbon_drawing *drawing;
    RECT rect;
    UINT dpi;

    if (!(drawing = get_ribbon_drawing(hwnd))) return FALSE;

    memset(&frame->window, 0, sizeof(frame->window));
    frame->window.style = GetWindowLongW(hwnd, GWL_STYLE);
    frame->window.active = NtUserIsFrameActive(hwnd);

    dpi = GetDpiForWindow(hwnd);
    GetWindowRect(hwnd, &rect);
    frame->drawing = drawing;
    frame->width = rect.right - rect.left;
    frame->border = GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
    frame->height = GetSystemMetricsForDpi(SM_CYCAPTION, dpi) + frame->border;
    SetRect(&frame->caption, frame->border, 0, frame->width - frame->border, frame->height);
    if (frame->window.style & WS_SYSMENU) frame->caption.left += GetSystemMetricsForDpi(SM_CXSMICON, dpi) + 2 * ICON_MARGIN;
    get_ribbon_title_buttons(hwnd, &rect, frame);
    return TRUE;
}

static BOOL get_ribbon_element_rect(const struct ribbon_frame *frame, enum ribbon_element element, RECT *rect)
{
    return SUCCEEDED(frame->drawing->vtbl->GetRect(frame->drawing, element, !!(frame->window.style & WS_MAXIMIZE),
                                                   &frame->caption, rect));
}

/* returns the hit test code of the element at a position */
static int get_ribbon_element(const struct ribbon_frame *frame, POINT pt, enum ribbon_element *element)
{
    RECT rect;
    int hit;

    for (*element = 0; *element < RIBBON_ELEMENT_COUNT; ++*element)
    {
        if (get_ribbon_element_rect(frame, *element, &rect) && PtInRect(&rect, pt) &&
            SUCCEEDED(frame->drawing->vtbl->OnNcHitTest(frame->drawing, *element, pt, &hit)))
            return hit;
    }
    return 0;
}

static const RECT *get_title_button_rect(const struct ribbon_frame *frame, int hit)
{
    return hit == HTCLOSE ? &frame->window.close : hit == HTMAXBUTTON ? &frame->window.max : &frame->window.min;
}

static BOOL has_title_button(const struct ribbon_frame *frame, int hit)
{
    return !IsRectEmpty(get_title_button_rect(frame, hit));
}

static HICON get_title_icon(HWND hwnd)
{
    HICON icon = (HICON)SendMessageW(hwnd, WM_GETICON, ICON_SMALL2, 0);

    if (!icon) icon = (HICON)SendMessageW(hwnd, WM_GETICON, ICON_BIG, 0);
    if (!icon) icon = (HICON)GetClassLongPtrW(hwnd, GCLP_HICONSM);
    if (!icon) icon = (HICON)GetClassLongPtrW(hwnd, GCLP_HICON);
    return icon;
}

static void draw_ribbon_title_bar(HWND hwnd, struct ribbon_frame *frame)
{
    int top = (frame->window.style & WS_MAXIMIZE) ? frame->border : 0;
    UINT dpi = GetDpiForWindow(hwnd);
    HBITMAP bitmap, old_bitmap;
    RECT rect, title;
    HDC hdc, mem_dc;
    enum ribbon_element element;
    struct frame_colors colors;
    HBRUSH brush;
    int size;

    if (!(frame->window.style & WS_VISIBLE)) return;
    if (!(hdc = GetWindowDC(hwnd))) return;

    mem_dc = CreateCompatibleDC(hdc);
    bitmap = CreateCompatibleBitmap(hdc, frame->width, frame->height);
    old_bitmap = SelectObject(mem_dc, bitmap);

    /* it may have changed since get_ribbon_frame() */
    frame->window.active = NtUserIsFrameActive(hwnd);
    get_frame_colors(hwnd, frame->window.active, &colors);
    brush = CreateSolidBrush(colors.back);
    SetRect(&rect, 0, 0, frame->width, frame->height);
    FillRect(mem_dc, &rect, brush);
    DeleteObject(brush);
    /* the line at the bottom of the window isn't in this picture */
    rect.bottom++;
    draw_border_line(mem_dc, &rect, &colors, frame->window.style);

    frame->drawing->vtbl->OnNcPaint(frame->drawing, RIBBON_TOOLBAR, mem_dc);

    size = GetSystemMetricsForDpi(SM_CXSMICON, dpi);
    SetRect(&frame->window.icon, 0, 0, size, size);
    OffsetRect(&frame->window.icon, frame->border + ICON_MARGIN, (top + frame->height - size) / 2);

    title = frame->caption;
    title.top = top;
    for (element = 0; element < RIBBON_ELEMENT_COUNT; ++element)
    {
        if (get_ribbon_element_rect(frame, element, &rect)) title.left = max(title.left, rect.right);
    }
    title.left += ICON_MARGIN;

    draw_title_bar(hwnd, mem_dc, &frame->window, get_title_icon(hwnd), dpi, &title, DT_END_ELLIPSIS);

    BitBlt(hdc, 0, 0, frame->width, frame->height, mem_dc, 0, 0, SRCCOPY);
    DeleteObject(SelectObject(mem_dc, old_bitmap));
    DeleteDC(mem_dc);
    ReleaseDC(hwnd, hdc);
}

static int ribbon_hit_test(HWND hwnd, const struct ribbon_frame *frame, POINT pt)
{
    int corner = GetSystemMetricsForDpi(SM_CYSIZE, GetDpiForWindow(hwnd));
    static const int buttons[] = {HTCLOSE, HTMAXBUTTON, HTMINBUTTON};
    enum ribbon_element element;
    const RECT *rect;
    int i, hit;

    if ((frame->window.style & (WS_THICKFRAME | WS_MAXIMIZE)) == WS_THICKFRAME &&
        (pt.y < frame->border || pt.x < frame->border || pt.x >= frame->width - frame->border))
    {
        if (pt.x < (pt.y < frame->border ? corner : frame->border)) return HTTOPLEFT;
        if (pt.x >= frame->width - (pt.y < frame->border ? corner : frame->border)) return HTTOPRIGHT;
        return HTTOP;
    }

    for (i = 0; i < ARRAY_SIZE(buttons); ++i)
    {
        if (!has_title_button(frame, buttons[i])) continue;
        rect = get_title_button_rect(frame, buttons[i]);
        if (pt.x >= rect->left && pt.x < rect->right) return buttons[i];
    }

    if ((hit = get_ribbon_element(frame, pt, &element))) return hit;
    if (pt.x < frame->caption.left) return HTSYSMENU;
    return HTCAPTION;
}

/* a click on a title bar button; the default procedure would only see the client area there */
static void track_ribbon_title_button(HWND hwnd, const struct ribbon_frame *frame, int hit, LPARAM lparam)
{
    BOOL down = TRUE, was_down;
    WPARAM command;
    HDC hdc;
    MSG msg;

    if (hit == HTCLOSE && is_close_disabled(hwnd)) return;
    if (hit == HTMINBUTTON && !(frame->window.style & WS_MINIMIZEBOX)) return;
    if (hit == HTMAXBUTTON && !(frame->window.style & WS_MAXIMIZEBOX)) return;

    hdc = GetWindowDC(hwnd);
    SetCapture(hwnd);
    draw_window_button(hwnd, hdc, &frame->window, hit, TRUE);

    while (GetMessageW(&msg, 0, WM_MOUSEFIRST, WM_MOUSELAST) > 0)
    {
        if (CallMsgFilterW(&msg, MSGF_MAX)) continue;
        if (msg.message == WM_LBUTTONUP) break;
        if (msg.message != WM_MOUSEMOVE) continue;

        was_down = down;
        down = SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(msg.pt.x, msg.pt.y)) == hit;
        if (down != was_down) draw_window_button(hwnd, hdc, &frame->window, hit, down);
    }

    if (down) draw_window_button(hwnd, hdc, &frame->window, hit, FALSE);
    ReleaseCapture();
    ReleaseDC(hwnd, hdc);
    if (!down) return;

    if (hit == HTCLOSE) command = SC_CLOSE;
    else if (hit == HTMINBUTTON) command = SC_MINIMIZE;
    else command = (frame->window.style & WS_MAXIMIZE) ? SC_RESTORE : SC_MAXIMIZE;
    SendMessageW(hwnd, WM_SYSCOMMAND, command, lparam);
}

static BOOL ribbon_mouse_event(HWND hwnd, const struct ribbon_frame *frame, UINT msg, WPARAM wparam, LPARAM lparam)
{
    static enum ribbon_element last_element;
    static HWND last_hwnd;
    TRACKMOUSEEVENT track = {.cbSize = sizeof(track)};
    enum ribbon_element element = RIBBON_ELEMENT_COUNT;
    BOOL inside;
    RECT rect;
    POINT pt;

    GetWindowRect(hwnd, &rect);
    if (msg == WM_NCMOUSELEAVE) GetCursorPos(&pt);
    else
    {
        pt.x = (short)LOWORD(lparam);
        pt.y = (short)HIWORD(lparam);
    }
    pt.x -= rect.left;
    pt.y -= rect.top;

    inside = msg != WM_NCMOUSELEAVE && (wparam == HTBORDER || wparam == HTCAPTION) &&
             get_ribbon_element(frame, pt, &element);

    if (last_hwnd == hwnd && (!inside || element != last_element))
    {
        last_hwnd = NULL;
        frame->drawing->vtbl->OnNcMouseEvent(frame->drawing, last_element, FALSE, WM_NCMOUSELEAVE, 0, pt);
    }
    if (!inside) return FALSE;

    if (last_hwnd != hwnd)
    {
        track.dwFlags = TME_LEAVE | TME_NONCLIENT;
        track.hwndTrack = hwnd;
        TrackMouseEvent(&track);
        last_hwnd = hwnd;
        last_element = element;
    }
    return frame->drawing->vtbl->OnNcMouseEvent(frame->drawing, element, TRUE, msg, wparam, pt) == S_OK;
}

/* the first message after the ribbon has registered itself */
static void init_ribbon_frame(HWND hwnd, const struct ribbon_frame *frame)
{
    static const WCHAR propertyW[] = L"ux_ribbon_frame";
    HFONT font;

    if (GetPropW(hwnd, propertyW) == frame->drawing) return;
    SetPropW(hwnd, propertyW, frame->drawing);

    TRACE("%p drawing %p\n", hwnd, frame->drawing);

    font = create_caption_font(GetDpiForWindow(hwnd), FALSE);
    frame->drawing->vtbl->OnCaptionFontChanged(frame->drawing, font);
    DeleteObject(font);
    SetWindowPos(hwnd, 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

LRESULT WINAPI UXTHEME_DefWindowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, BOOL unicode)
{
    struct ribbon_frame frame;
    LRESULT result;
    RECT rect;
    POINT pt;
    int top, i;

    switch (msg)
    {
    case WM_NCCALCSIZE:
    case WM_NCHITTEST:
    case WM_GETTITLEBARINFOEX:
    case WM_NCPAINT:
    case WM_NCACTIVATE:
    case WM_NCMOUSEMOVE:
    case WM_NCMOUSELEAVE:
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONUP:
    case WM_NCLBUTTONDBLCLK:
    case WM_NCRBUTTONDOWN:
    case WM_NCRBUTTONUP:
    case WM_PAINT:
    case WM_ERASEBKGND:
    case WM_SETTEXT:
    case WM_SETICON:
    case WM_ENTERSIZEMOVE:
    case WM_EXITSIZEMOVE:
        if (get_ribbon_frame(hwnd, &frame)) break;
        /* fall through */
    default:
        return user_api.pDefWindowProc(hwnd, msg, wparam, lparam, unicode);
    }

    if (msg != WM_NCCALCSIZE) init_ribbon_frame(hwnd, &frame);

    switch (msg)
    {
    case WM_NCCALCSIZE:
        top = ((RECT *)lparam)->top;
        result = user_api.pDefWindowProc(hwnd, msg, wparam, lparam, unicode);
        ((RECT *)lparam)->top = top;
        return result;

    case WM_NCHITTEST:
        GetWindowRect(hwnd, &rect);
        pt.x = (short)LOWORD(lparam);
        pt.y = (short)HIWORD(lparam);
        if (!PtInRect(&rect, pt) || pt.y >= rect.top + frame.height) break;
        pt.x -= rect.left;
        pt.y -= rect.top;
        return ribbon_hit_test(hwnd, &frame, pt);

    case WM_GETTITLEBARINFOEX:
        if ((result = user_api.pDefWindowProc(hwnd, msg, wparam, lparam, unicode)))
        {
            TITLEBARINFOEX *info = (TITLEBARINFOEX *)lparam;

            GetWindowRect(hwnd, &rect);
            info->rgrect[2] = frame.window.min;
            info->rgrect[3] = frame.window.max;
            info->rgrect[5] = frame.window.close;
            for (i = 2; i < ARRAY_SIZE(info->rgrect); i++)
                if (!IsRectEmpty(&info->rgrect[i])) OffsetRect(&info->rgrect[i], rect.left, rect.top);
        }
        return result;

    case WM_NCPAINT:
    case WM_NCACTIVATE:
    case WM_PAINT:
    case WM_ERASEBKGND:
    case WM_SETTEXT:
    case WM_SETICON:
        result = user_api.pDefWindowProc(hwnd, msg, wparam, lparam, unicode);
        draw_ribbon_title_bar(hwnd, &frame);
        return result;

    case WM_NCMOUSEMOVE:
    case WM_NCMOUSELEAVE:
        ribbon_mouse_event(hwnd, &frame, msg, wparam, lparam);
        break;

    case WM_NCLBUTTONDOWN:
        if (wparam == HTCLOSE || wparam == HTMAXBUTTON || wparam == HTMINBUTTON)
        {
            track_ribbon_title_button(hwnd, &frame, wparam, lparam);
            return 0;
        }
        /* fall through */
    case WM_NCLBUTTONUP:
    case WM_NCLBUTTONDBLCLK:
        if (ribbon_mouse_event(hwnd, &frame, msg, wparam, lparam)) return 0;
        break;

    case WM_NCRBUTTONDOWN:
    case WM_NCRBUTTONUP:
        if (ribbon_mouse_event(hwnd, &frame, msg, wparam, lparam)) return 0;
        if (wparam != HTCAPTION && wparam != HTSYSMENU) break;
        if (msg == WM_NCRBUTTONUP) SendMessageW(hwnd, WM_POPUPSYSTEMMENU, 0, lparam);
        return 0;

    case WM_ENTERSIZEMOVE:
    case WM_EXITSIZEMOVE:
        frame.drawing->vtbl->OnSizeMoveEvent(frame.drawing, msg);
        break;
    }

    return user_api.pDefWindowProc(hwnd, msg, wparam, lparam, unicode);
}
