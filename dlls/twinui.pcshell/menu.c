/*
 * Start menu for a Windows 10 explorer
 *
 * Copyright 2026 Andrew Selkirk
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

/* The menu lists the programs of the Start Menu folders. It has its own thread, so a slow program
 * start or a damaged shortcut doesn't stop the taskbar. */

#define COBJMACROS
#include "private.h"
#include "shlobj.h"
#include "shlwapi.h"
#include "shellapi.h"
#include "commctrl.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(twinui);

/* sizes for 96 dpi */
#define RAIL_WIDTH     48
#define LIST_WIDTH     312
#define MENU_HEIGHT    600
#define SEARCH_HEIGHT  48
#define ROW_HEIGHT     40
#define HEADER_HEIGHT  34
#define ICON_SIZE      32
#define SCROLL_WIDTH   12

#define COLOR_LIST     RGB( 31, 31, 31 )
#define COLOR_RAIL     RGB( 24, 24, 24 )
#define COLOR_SEARCH   RGB( 45, 45, 45 )
#define COLOR_HOT      RGB( 62, 62, 62 )
#define COLOR_THUMB    RGB( 120, 120, 120 )
#define COLOR_TEXT_    RGB( 255, 255, 255 )
#define COLOR_DIM      RGB( 165, 165, 165 )

#define WM_TRAY_LAUNCHER_STATE  (WM_USER + 443)  /* explorer: the Start menu opened or closed */
#define TRAY_COMMAND_RUN        401

#define WM_MENU_TOGGLE   (WM_APP + 1)
#define WM_MENU_CONTEXT  (WM_APP + 2)
#define WM_MENU_SEARCH   (WM_APP + 3)

#define HOTKEY_CTRL_ESC  1

struct item
{
    WCHAR *name;
    WCHAR *path;          /* NULL for folders */
    struct item *first;   /* contents of a folder, sorted */
    struct item *next;
    int icon;
    BOOL open;
};

enum row_type { ROW_HEADER, ROW_ITEM, ROW_RUN, ROW_NOTHING };

struct row
{
    enum row_type type;
    struct item *item;
    WCHAR letter;
    int depth;
    int y;
};

enum command
{
    CMD_NONE,
    CMD_USER,
    CMD_DOCUMENTS,
    CMD_THIS_PC,
    CMD_RUN,
    CMD_SETTINGS,
    CMD_POWER,
    CMD_CLOSE_DESKTOP,
    CMD_TASKMGR,
    CMD_CMD,
    CMD_PROGRAMS,
    CMD_SEARCH,
};

/* the buttons at the left: the first ones are at the top, the others at the bottom */
static const struct
{
    enum command command;
    WCHAR glyph;          /* in Segoe MDL2 Assets */
    const WCHAR *text;
    BOOL bottom;
}
rail[] =
{
    { CMD_USER,      0xe77b, L"User folder",   TRUE },
    { CMD_DOCUMENTS, 0xe8a5, L"Documents",     TRUE },
    { CMD_THIS_PC,   0xe977, L"This PC",       TRUE },
    { CMD_RUN,       0xe756, L"Run...",        TRUE },
    { CMD_SETTINGS,  0xe713, L"Control Panel", TRUE },
    { CMD_POWER,     0xe7e8, L"Power",         TRUE },
};

static HWND menu_hwnd;
static HWND tooltip;
static struct item root;
static struct row *rows;
static unsigned int row_count, row_size;
static int content_height, scroll_pos;
static int hot_row = -1, hot_button = -1;
static WCHAR filter[128];
static HIMAGELIST icons;
static HFONT text_font, letter_font, glyph_font;
static UINT dpi = 96;
static BOOL tracking, dragging;
static int drag_offset;
static DWORD closed_by_button;    /* time of a click on the Start button that closed the menu */

static int scale( int size )
{
    return MulDiv( size, dpi, 96 );
}

HWND start_menu_tray(void)
{
    return FindWindowW( L"Shell_TrayWnd", NULL );
}

BOOL start_menu_visible(void)
{
    return menu_hwnd && IsWindowVisible( menu_hwnd );
}

/* list of programs */

static void free_items( struct item *item )
{
    struct item *next;

    for (; item; item = next)
    {
        next = item->next;
        free_items( item->first );
        free( item->name );
        free( item->path );
        free( item );
    }
}

static int compare_names( const WCHAR *a, const WCHAR *b )
{
    return CompareStringW( LOCALE_USER_DEFAULT, NORM_IGNORECASE, a, -1, b, -1 ) - CSTR_EQUAL;
}

/* find or add an item with this name; programs of the same name are only listed once */
static struct item *add_item( struct item *folder, const WCHAR *name, const WCHAR *path )
{
    struct item *item, **ptr;
    int cmp = 1;

    for (ptr = &folder->first; *ptr; ptr = &(*ptr)->next)
        if ((cmp = compare_names( (*ptr)->name, name )) >= 0) break;
    if (*ptr && !cmp && !(*ptr)->path == !path) return *ptr;

    if (!(item = calloc( 1, sizeof(*item) ))) return NULL;
    item->name = wcsdup( name );
    if (path) item->path = wcsdup( path );
    if (!item->name || (path && !item->path))
    {
        free( item->name );
        free( item->path );
        free( item );
        return NULL;
    }
    item->icon = -1;
    item->next = *ptr;
    *ptr = item;
    return item;
}

static void add_folder( struct item *folder, const WCHAR *dir, int depth )
{
    WCHAR path[MAX_PATH], name[MAX_PATH];
    WIN32_FIND_DATAW data;
    struct item *item;
    HANDLE find;

    if (wcslen( dir ) + 3 > ARRAY_SIZE(path) || depth > 8) return;
    swprintf( path, ARRAY_SIZE(path), L"%s\\*", dir );
    if ((find = FindFirstFileW( path, &data )) == INVALID_HANDLE_VALUE) return;
    do
    {
        if (data.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) continue;
        if (data.cFileName[0] == '.' || !wcsicmp( data.cFileName, L"desktop.ini" )) continue;
        if (wcslen( dir ) + wcslen( data.cFileName ) + 2 > ARRAY_SIZE(path)) continue;
        swprintf( path, ARRAY_SIZE(path), L"%s\\%s", dir, data.cFileName );

        lstrcpynW( name, data.cFileName, ARRAY_SIZE(name) );
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if ((item = add_item( folder, name, NULL ))) add_folder( item, path, depth + 1 );
        }
        else
        {
            const WCHAR *ext = PathFindExtensionW( name );
            if (!wcsicmp( ext, L".lnk" ) || !wcsicmp( ext, L".url" ) || !wcsicmp( ext, L".pif" ) ||
                !wcsicmp( ext, L".exe" ))
                PathRemoveExtensionW( name );
            add_item( folder, name, path );
        }
    } while (FindNextFileW( find, &data ));
    FindClose( find );
}

static void remove_empty_folders( struct item *folder )
{
    struct item *item, **ptr = &folder->first;

    while ((item = *ptr))
    {
        if (!item->path) remove_empty_folders( item );
        if (item->path || item->first) ptr = &item->next;
        else
        {
            *ptr = item->next;
            item->next = NULL;
            free_items( item );
        }
    }
}

static void load_items(void)
{
    static const int folders[] = { CSIDL_PROGRAMS, CSIDL_COMMON_PROGRAMS };
    WCHAR path[MAX_PATH];
    unsigned int i;

    free_items( root.first );
    root.first = NULL;
    for (i = 0; i < ARRAY_SIZE(folders); i++)
        if (!SHGetFolderPathW( NULL, folders[i], NULL, 0, path )) add_folder( &root, path, 0 );
    remove_empty_folders( &root );
}

static int get_icon( struct item *item )
{
    SHFILEINFOW info;
    HIMAGELIST list;

    if (item->icon != -1) return item->icon;
    if (item->path) list = (HIMAGELIST)SHGetFileInfoW( item->path, 0, &info, sizeof(info), SHGFI_SYSICONINDEX );
    else list = (HIMAGELIST)SHGetFileInfoW( L"folder", FILE_ATTRIBUTE_DIRECTORY, &info, sizeof(info),
                                            SHGFI_SYSICONINDEX | SHGFI_USEFILEATTRIBUTES );
    if (!list) return item->icon = -2;
    icons = list;
    return item->icon = info.iIcon;
}

/* rows of the list */

static int row_height( const struct row *row )
{
    return scale( row->type == ROW_HEADER ? HEADER_HEIGHT : ROW_HEIGHT );
}

static void add_row( enum row_type type, struct item *item, WCHAR letter, int depth )
{
    struct row *row;

    if (row_count == row_size)
    {
        unsigned int size = max( 64, row_size * 2 );
        struct row *new_rows = realloc( rows, size * sizeof(*rows) );
        if (!new_rows) return;
        rows = new_rows;
        row_size = size;
    }
    row = &rows[row_count++];
    row->type = type;
    row->item = item;
    row->letter = letter;
    row->depth = depth;
    row->y = content_height;
    content_height += row_height( row );
}

static WCHAR get_letter( const WCHAR *name )
{
    WCHAR c = name[0];

    CharUpperBuffW( &c, 1 );
    if (IsCharAlphaW( c )) return c;
    return '#';
}

static void add_open_folder( struct item *folder, int depth )
{
    struct item *item;

    for (item = folder->first; item; item = item->next)
    {
        add_row( ROW_ITEM, item, 0, depth );
        if (!item->path && item->open) add_open_folder( item, depth + 1 );
    }
}

/* programs with a word that starts with the text come first */
static BOOL matches( const WCHAR *name, BOOL start )
{
    const WCHAR *p = name;

    while ((p = StrStrIW( p, filter )))
    {
        if ((p == name || !IsCharAlphaNumericW( p[-1] )) == start) return TRUE;
        if (start) p++;
        else return FALSE;
    }
    return FALSE;
}

static void add_matches( struct item *folder, BOOL start )
{
    struct item *item;

    for (item = folder->first; item; item = item->next)
    {
        if (!item->path) add_matches( item, start );
        else if (matches( item->name, start )) add_row( ROW_ITEM, item, 0, 0 );
    }
}

static int view_height(void)
{
    RECT rect;

    GetClientRect( menu_hwnd, &rect );
    return rect.bottom - scale( SEARCH_HEIGHT );
}

static void set_scroll( int pos )
{
    pos = min( pos, content_height - view_height() );
    scroll_pos = max( pos, 0 );
    InvalidateRect( menu_hwnd, NULL, FALSE );
}

static BOOL is_selectable( int row )
{
    return row >= 0 && row < row_count && (rows[row].type == ROW_ITEM || rows[row].type == ROW_RUN);
}

static void build_rows(void)
{
    struct item *item;
    WCHAR letter = 0;

    row_count = 0;
    content_height = 0;
    hot_row = -1;
    if (filter[0])
    {
        add_matches( &root, TRUE );
        add_matches( &root, FALSE );
        add_row( ROW_RUN, NULL, 0, 0 );
        hot_row = 0;
    }
    else for (item = root.first; item; item = item->next)
    {
        if (get_letter( item->name ) != letter) add_row( ROW_HEADER, NULL, letter = get_letter( item->name ), 0 );
        add_row( ROW_ITEM, item, 0, 0 );
        if (!item->path && item->open) add_open_folder( item, 1 );
    }
    if (!row_count) add_row( ROW_NOTHING, NULL, 0, 0 );
    set_scroll( scroll_pos );
}

static void show_row( int row )
{
    if (rows[row].y < scroll_pos) set_scroll( rows[row].y );
    else if (rows[row].y + row_height( &rows[row] ) > scroll_pos + view_height())
        set_scroll( rows[row].y + row_height( &rows[row] ) - view_height() );
}

/* opening and closing */

static void close_menu(void)
{
    if (!start_menu_visible()) return;
    ShowWindow( menu_hwnd, SW_HIDE );
    PostMessageW( start_menu_tray(), WM_TRAY_LAUNCHER_STATE, FALSE, 0 );
}

static BOOL cursor_on_start_button(void)
{
    HWND button = FindWindowExW( start_menu_tray(), NULL, L"Start", NULL );
    RECT rect;
    POINT pt;

    return button && GetWindowRect( button, &rect ) && GetCursorPos( &pt ) && PtInRect( &rect, pt );
}

static void create_fonts(void)
{
    LOGFONTW font = { .lfWeight = FW_NORMAL, .lfCharSet = DEFAULT_CHARSET, .lfQuality = CLEARTYPE_QUALITY };

    if (text_font) DeleteObject( text_font );
    if (letter_font) DeleteObject( letter_font );
    if (glyph_font) DeleteObject( glyph_font );
    wcscpy( font.lfFaceName, L"Segoe UI" );
    font.lfHeight = -scale( 15 );
    text_font = CreateFontIndirectW( &font );
    font.lfHeight = -scale( 14 );
    letter_font = CreateFontIndirectW( &font );
    wcscpy( font.lfFaceName, L"Segoe MDL2 Assets" );
    font.lfHeight = -scale( 16 );
    glyph_font = CreateFontIndirectW( &font );
}

static RECT get_button_rect( unsigned int button )
{
    unsigned int i, below = 0, above = 0;
    int size = scale( RAIL_WIDTH );
    RECT rect;

    for (i = 0; i < ARRAY_SIZE(rail); i++)
    {
        if (i > button && rail[i].bottom) below++;
        if (i < button && !rail[i].bottom) above++;
    }
    GetClientRect( menu_hwnd, &rect );
    rect.right = size;
    if (rail[button].bottom) rect.top = rect.bottom - (below + 1) * size;
    else rect.top = above * size;
    rect.bottom = rect.top + size;
    return rect;
}

static void open_menu(void)
{
    HWND tray = start_menu_tray();
    MONITORINFO info = { sizeof(info) };
    RECT bar, area;
    int width, height, x, y;
    unsigned int i;

    GetMonitorInfoW( MonitorFromWindow( tray, MONITOR_DEFAULTTOPRIMARY ), &info );
    area = info.rcMonitor;
    if (GetWindowRect( tray, &bar ))
    {
        BOOL horizontal = bar.right - bar.left >= bar.bottom - bar.top;
        if (horizontal && bar.top > area.top) area.bottom = bar.top;
        else if (horizontal) area.top = bar.bottom;
        else if (bar.left > area.left) area.right = bar.left;
        else area.left = bar.right;
    }
    dpi = GetDpiForWindow( menu_hwnd );
    create_fonts();
    width = scale( RAIL_WIDTH + LIST_WIDTH );
    height = min( scale( MENU_HEIGHT ), area.bottom - area.top );
    x = area.left;
    y = area.top > info.rcMonitor.top ? area.top : area.bottom - height;
    if (area.right < info.rcMonitor.right) x = area.right - width;

    load_items();
    filter[0] = 0;
    scroll_pos = 0;
    hot_button = -1;
    SetWindowPos( menu_hwnd, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE );
    build_rows();
    for (i = 0; i < ARRAY_SIZE(rail); i++)
    {
        TTTOOLINFOW tool = { sizeof(tool), 0, menu_hwnd, i, get_button_rect( i ) };
        SendMessageW( tooltip, TTM_NEWTOOLRECTW, 0, (LPARAM)&tool );
    }
    ShowWindow( menu_hwnd, SW_SHOW );
    SetForegroundWindow( menu_hwnd );
    SetFocus( menu_hwnd );
    PostMessageW( tray, WM_TRAY_LAUNCHER_STATE, TRUE, 0 );
}

static void toggle_menu(void)
{
    /* the button press took the activation away, which closed the menu already */
    if (closed_by_button && GetTickCount() - closed_by_button < 1000)
    {
        closed_by_button = 0;
        return;
    }
    closed_by_button = 0;
    if (start_menu_visible()) close_menu();
    else open_menu();
}

/* commands */

static void execute( const WCHAR *file, const WCHAR *args )
{
    WCHAR dir[MAX_PATH];
    SHELLEXECUTEINFOW info = { sizeof(info) };

    info.nShow = SW_SHOWNORMAL;
    info.lpFile = file;
    info.lpParameters = args;
    /* a shortcut has its own directory */
    if (!SHGetFolderPathW( NULL, CSIDL_PROFILE, NULL, 0, dir )) info.lpDirectory = dir;
    TRACE( "%s %s\n", debugstr_w(file), debugstr_w(args) );
    ShellExecuteExW( &info );
}

static void open_folder( int csidl )
{
    SHELLEXECUTEINFOW info = { sizeof(info) };
    ITEMIDLIST *pidl;

    if (FAILED(SHGetFolderLocation( NULL, csidl, NULL, 0, &pidl ))) return;
    info.fMask = SEE_MASK_IDLIST;
    info.nShow = SW_SHOWNORMAL;
    info.lpIDList = pidl;
    ShellExecuteExW( &info );
    CoTaskMemFree( pidl );
}

static void show_popup( POINT pt, UINT flags, const enum command *commands, unsigned int count );

static void run_command( enum command command )
{
    static const enum command power[] = { CMD_CLOSE_DESKTOP };

    if (command != CMD_POWER && command != CMD_SEARCH) close_menu();
    switch (command)
    {
    case CMD_USER:      open_folder( CSIDL_PROFILE ); break;
    case CMD_DOCUMENTS: open_folder( CSIDL_PERSONAL ); break;
    case CMD_THIS_PC:   open_folder( CSIDL_DRIVES ); break;
    case CMD_RUN:       PostMessageW( start_menu_tray(), WM_COMMAND, TRAY_COMMAND_RUN, 0 ); break;
    case CMD_SETTINGS:  execute( L"shell:::{26EE0668-A00A-44D7-9371-BEB064C98683}", NULL ); break; /* Control Panel */
    case CMD_PROGRAMS:  execute( L"control.exe", L"appwiz.cpl" ); break;
    case CMD_TASKMGR:   execute( L"taskmgr.exe", NULL ); break;
    case CMD_CMD:       execute( L"cmd.exe", NULL ); break;
    case CMD_SEARCH:    if (!start_menu_visible()) open_menu(); break;
    case CMD_POWER:
    {
        RECT rect = get_button_rect( ARRAY_SIZE(rail) - 1 );
        POINT pt = { rect.left, rect.top };
        ClientToScreen( menu_hwnd, &pt );
        show_popup( pt, TPM_BOTTOMALIGN, power, ARRAY_SIZE(power) );
        break;
    }
    case CMD_CLOSE_DESKTOP:
        /* asks the programs to end, like signing out of Windows */
        ExitWindowsEx( EWX_LOGOFF, 0 );
        break;
    case CMD_NONE:
        break;
    }
}

static const WCHAR *get_command_text( enum command command )
{
    unsigned int i;

    switch (command)
    {
    case CMD_CLOSE_DESKTOP: return L"&Close the desktop";
    case CMD_TASKMGR:       return L"&Task Manager";
    case CMD_CMD:           return L"&Command Prompt";
    case CMD_PROGRAMS:      return L"&Add or remove programs";
    case CMD_SEARCH:        return L"&Search";
    default: break;
    }
    for (i = 0; i < ARRAY_SIZE(rail); i++) if (rail[i].command == command) return rail[i].text;
    return L"";
}

static void show_popup( POINT pt, UINT flags, const enum command *commands, unsigned int count )
{
    HMENU popup = CreatePopupMenu();
    enum command command;
    unsigned int i;

    for (i = 0; i < count; i++)
    {
        if (commands[i]) AppendMenuW( popup, MF_STRING, commands[i], get_command_text( commands[i] ));
        else AppendMenuW( popup, MF_SEPARATOR, 0, NULL );
    }
    command = TrackPopupMenu( popup, flags | TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, menu_hwnd, NULL );
    DestroyMenu( popup );
    if (command) run_command( command );
}

/* ILauncherTipContextMenu as in Windows' twinui.dll; main.c has the object that explorer calls */
typedef struct launcher_menu { const struct launcher_menu_vtbl *lpVtbl; } launcher_menu;
struct launcher_menu_vtbl
{
    HRESULT (WINAPI *QueryInterface)( launcher_menu *, REFIID, void ** );
    ULONG (WINAPI *AddRef)( launcher_menu * );
    ULONG (WINAPI *Release)( launcher_menu * );
    HRESULT (WINAPI *Show)( launcher_menu *, const POINT * );
};

/* the menu of Windows' own twinui.dll, if it is there */
static launcher_menu *get_native_context_menu(void)
{
    static const CLSID clsid = {0x51d1268c, 0xd0a5, 0x47cc, {0xa5, 0x14, 0x54, 0x7f, 0x34, 0x6f, 0x45, 0xe8}};
    static const IID iid = {0xb8c1db5f, 0xcbb3, 0x48bc, {0xaf, 0xd9, 0xce, 0x6b, 0x88, 0x0c, 0x79, 0xed}};
    static launcher_menu *native;
    IObjectWithSite *site;
    HRESULT hr;

    if (native) return native;
    if (FAILED( hr = CoCreateInstance( &clsid, NULL, CLSCTX_INPROC_SERVER, &iid, (void **)&native )))
    {
        TRACE( "no menu of Windows, %#lx\n", hr );
        return NULL;
    }
    if (SUCCEEDED( hr = IUnknown_QueryInterface( (IUnknown *)native, &IID_IObjectWithSite, (void **)&site )))
    {
        hr = IObjectWithSite_SetSite( site, immersive_shell() );
        IObjectWithSite_Release( site );
    }
    TRACE( "menu %p, site %#lx\n", native, hr );
    return native;
}

static BOOL show_native_context_menu( POINT pt )
{
    launcher_menu *native = get_native_context_menu();
    HRESULT hr;

    if (!native) return FALSE;
    hr = native->lpVtbl->Show( native, &pt );
    /* E_PENDING: it opens as soon as its entries are read; it also fails when the user closes it without a choice */
    TRACE( "Windows' menu returned %#lx\n", hr );
    return TRUE;
}

static void show_context_menu( POINT pt )
{
    static const enum command commands[] =
    {
        CMD_PROGRAMS, CMD_TASKMGR, CMD_CMD, CMD_NONE,
        CMD_SETTINGS, CMD_THIS_PC, CMD_SEARCH, CMD_RUN, CMD_NONE,
        CMD_CLOSE_DESKTOP
    };

    close_menu();
    if (show_native_context_menu( pt )) return;
    SetForegroundWindow( menu_hwnd );
    show_popup( pt, TPM_BOTTOMALIGN, commands, ARRAY_SIZE(commands) );
}

static void run_text(void)
{
    WCHAR *text = wcsdup( filter ), *args;

    if (!text) return;
    close_menu();
    args = PathGetArgsW( text );
    PathRemoveArgsW( text );
    PathUnquoteSpacesW( text );
    execute( text, *args ? args : NULL );
    free( text );
}

static void activate_row( int row )
{
    struct item *item;

    if (!is_selectable( row )) return;
    item = rows[row].item;
    if (rows[row].type == ROW_RUN) run_text();
    else if (item->path)
    {
        close_menu();
        execute( item->path, NULL );
    }
    else
    {
        item->open = !item->open;
        build_rows();
        hot_row = row;
        if (item->open)
        {
            struct item *child;
            int last = row;
            for (child = item->first; child; child = child->next) last++;
            show_row( min( last, row_count - 1 ));
            show_row( row );
        }
    }
}

/* drawing */

static void fill( HDC hdc, const RECT *rect, COLORREF color )
{
    SetDCBrushColor( hdc, color );
    FillRect( hdc, rect, GetStockObject( DC_BRUSH ) );
}

static void draw_glyph( HDC hdc, RECT *rect, WCHAR glyph, COLORREF color )
{
    SelectObject( hdc, glyph_font );
    SetTextColor( hdc, color );
    DrawTextW( hdc, &glyph, 1, rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX );
}

static void draw_text( HDC hdc, RECT *rect, const WCHAR *text, HFONT font, COLORREF color )
{
    SelectObject( hdc, font );
    SetTextColor( hdc, color );
    DrawTextW( hdc, text, -1, rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS );
}

static void draw_row( HDC hdc, int index, RECT rect )
{
    struct row *row = &rows[index];
    WCHAR buffer[160];
    RECT part;

    if (index == hot_row && is_selectable( index )) fill( hdc, &rect, COLOR_HOT );
    rect.left += scale( 12 + 24 * row->depth );
    rect.right -= scale( SCROLL_WIDTH );

    switch (row->type)
    {
    case ROW_HEADER:
        buffer[0] = row->letter;
        buffer[1] = 0;
        rect.left += scale( 6 );
        draw_text( hdc, &rect, buffer, letter_font, COLOR_DIM );
        break;

    case ROW_NOTHING:
        draw_text( hdc, &rect, L"No programs installed", text_font, COLOR_DIM );
        break;

    case ROW_RUN:
        part = rect;
        part.right = part.left + scale( ICON_SIZE );
        draw_glyph( hdc, &part, 0xe756, COLOR_TEXT_ );
        rect.left = part.right + scale( 12 );
        swprintf( buffer, ARRAY_SIZE(buffer), L"Run \x201c%s\x201d", filter );
        draw_text( hdc, &rect, buffer, text_font, COLOR_TEXT_ );
        break;

    case ROW_ITEM:
        if (get_icon( row->item ) >= 0)
        {
            int cx, cy;
            ImageList_GetIconSize( icons, &cx, &cy );
            ImageList_Draw( icons, row->item->icon, hdc, rect.left + (scale( ICON_SIZE ) - cx) / 2,
                            (rect.top + rect.bottom - cy) / 2, ILD_TRANSPARENT );
        }
        if (!row->item->path)
        {
            part = rect;
            part.left = part.right - scale( 28 );
            draw_glyph( hdc, &part, row->item->open ? 0xe70e : 0xe70d, COLOR_DIM );
            rect.right = part.left;
        }
        rect.left += scale( ICON_SIZE + 12 );
        draw_text( hdc, &rect, row->item->name, text_font, COLOR_TEXT_ );
        break;
    }
}

static BOOL get_thumb( RECT *rect )
{
    int view = view_height(), size;

    if (content_height <= view) return FALSE;
    GetClientRect( menu_hwnd, rect );
    size = max( MulDiv( view, view, content_height ), scale( 32 ));
    rect->left = rect->right - scale( SCROLL_WIDTH );
    rect->top = scale( SEARCH_HEIGHT ) + MulDiv( scroll_pos, view - size, content_height - view );
    rect->bottom = rect->top + size;
    return TRUE;
}

static void paint( HDC hdc )
{
    RECT client, rect, caret;
    unsigned int i;

    GetClientRect( menu_hwnd, &client );
    fill( hdc, &client, COLOR_LIST );
    SetBkMode( hdc, TRANSPARENT );

    for (i = 0; i < row_count; i++)
    {
        SetRect( &rect, scale( RAIL_WIDTH ), rows[i].y - scroll_pos + scale( SEARCH_HEIGHT ), client.right, 0 );
        rect.bottom = rect.top + row_height( &rows[i] );
        if (rect.bottom <= scale( SEARCH_HEIGHT ) || rect.top >= client.bottom) continue;
        draw_row( hdc, i, rect );
    }

    SetRect( &rect, scale( RAIL_WIDTH ), 0, client.right, scale( SEARCH_HEIGHT ) );
    fill( hdc, &rect, COLOR_LIST );
    InflateRect( &rect, -scale( 8 ), -scale( 7 ) );
    fill( hdc, &rect, COLOR_SEARCH );
    rect.right = rect.left + scale( 34 );
    draw_glyph( hdc, &rect, 0xe721, COLOR_DIM );
    rect.left = rect.right + scale( 4 );
    rect.right = client.right - scale( 14 );
    /* the text, or a hint, and the caret */
    SetRect( &caret, rect.left, rect.top, rect.left + 1, rect.bottom );
    if (filter[0])
    {
        SIZE size;
        draw_text( hdc, &rect, filter, text_font, COLOR_TEXT_ );
        GetTextExtentPoint32W( hdc, filter, wcslen( filter ), &size );
        OffsetRect( &caret, min( size.cx + 1, rect.right - rect.left ), 0 );
    }
    else
    {
        rect.left += scale( 4 );
        draw_text( hdc, &rect, L"Type to search", text_font, COLOR_DIM );
    }
    InflateRect( &caret, 0, -scale( 8 ) );
    fill( hdc, &caret, COLOR_TEXT_ );

    SetRect( &rect, 0, 0, scale( RAIL_WIDTH ), client.bottom );
    fill( hdc, &rect, COLOR_RAIL );
    for (i = 0; i < ARRAY_SIZE(rail); i++)
    {
        rect = get_button_rect( i );
        if (i == hot_button) fill( hdc, &rect, COLOR_HOT );
        draw_glyph( hdc, &rect, rail[i].glyph, COLOR_TEXT_ );
    }

    if (get_thumb( &rect ))
    {
        rect.left = rect.right - scale( dragging ? 8 : 4 );
        fill( hdc, &rect, COLOR_THUMB );
    }
}

/* input */

static int row_from_point( int x, int y )
{
    unsigned int i;

    if (x < scale( RAIL_WIDTH ) || y < scale( SEARCH_HEIGHT )) return -1;
    y += scroll_pos - scale( SEARCH_HEIGHT );
    for (i = 0; i < row_count; i++)
        if (y >= rows[i].y && y < rows[i].y + row_height( &rows[i] )) return is_selectable( i ) ? i : -1;
    return -1;
}

static int button_from_point( int x, int y )
{
    POINT pt = { x, y };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(rail); i++)
    {
        RECT rect = get_button_rect( i );
        if (PtInRect( &rect, pt )) return i;
    }
    return -1;
}

static void set_hot( int row, int button )
{
    if (row == hot_row && button == hot_button) return;
    hot_row = row;
    hot_button = button;
    InvalidateRect( menu_hwnd, NULL, FALSE );
}

static void move_selection( int step )
{
    int row = hot_row;

    if (row < 0 && step < 0) row = row_count;
    do row += step; while (row >= 0 && row < row_count && !is_selectable( row ));
    if (!is_selectable( row )) return;
    set_hot( row, -1 );
    show_row( row );
}

static BOOL on_key( WPARAM key )
{
    BOOL is_folder = is_selectable( hot_row ) && rows[hot_row].item && !rows[hot_row].item->path;
    int i, count = max( 1, view_height() / scale( ROW_HEIGHT ) - 1 );

    switch (key)
    {
    case VK_DOWN:   move_selection( 1 ); return TRUE;
    case VK_UP:     move_selection( -1 ); return TRUE;
    case VK_NEXT:   for (i = 0; i < count; i++) move_selection( 1 ); return TRUE;
    case VK_PRIOR:  for (i = 0; i < count; i++) move_selection( -1 ); return TRUE;
    case VK_HOME:   hot_row = -1; move_selection( 1 ); set_scroll( 0 ); return TRUE;
    case VK_END:    hot_row = -1; move_selection( -1 ); return TRUE;
    case VK_RIGHT:  if (is_folder && !rows[hot_row].item->open) activate_row( hot_row ); return TRUE;
    case VK_LEFT:   if (is_folder && rows[hot_row].item->open) activate_row( hot_row ); return TRUE;
    }
    return FALSE;
}

static void on_char( WCHAR c )
{
    size_t len = wcslen( filter );

    switch (c)
    {
    case VK_ESCAPE:
        if (!len)
        {
            close_menu();
            return;
        }
        filter[0] = 0;
        break;
    case VK_BACK:
        if (!len) return;
        filter[len - 1] = 0;
        break;
    case VK_RETURN:
        activate_row( hot_row );
        return;
    default:
        if (c < ' ' || c == 0x7f || len + 1 >= ARRAY_SIZE(filter) || (c == ' ' && !len)) return;
        filter[len] = c;
        filter[len + 1] = 0;
        break;
    }
    scroll_pos = 0;
    build_rows();
}

static LRESULT CALLBACK menu_proc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
{
    switch (msg)
    {
    case WM_MENU_TOGGLE:
        toggle_menu();
        return 0;

    case WM_MENU_CONTEXT:
    {
        POINT pt = { (int)wparam, (int)lparam };
        show_context_menu( pt );
        return 0;
    }

    case WM_MENU_SEARCH:
        if (!start_menu_visible()) open_menu();
        return 0;

    case WM_HOTKEY:
        toggle_menu();
        return 0;

    case WM_ACTIVATE:
        if (LOWORD(wparam) == WA_INACTIVE && start_menu_visible())
        {
            if (cursor_on_start_button() && GetKeyState( VK_LBUTTON ) < 0) closed_by_button = GetTickCount() | 1;
            close_menu();
        }
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        RECT rect;
        HDC hdc = BeginPaint( hwnd, &ps ), mem = CreateCompatibleDC( hdc );
        HBITMAP bitmap;

        GetClientRect( hwnd, &rect );
        if ((bitmap = CreateCompatibleBitmap( hdc, rect.right, rect.bottom )))
        {
            HGDIOBJ old = SelectObject( mem, bitmap ), font = GetCurrentObject( mem, OBJ_FONT );
            paint( mem );
            BitBlt( hdc, 0, 0, rect.right, rect.bottom, mem, 0, 0, SRCCOPY );
            SelectObject( mem, font );
            SelectObject( mem, old );
            DeleteObject( bitmap );
        }
        DeleteDC( mem );
        EndPaint( hwnd, &ps );
        return 0;
    }

    case WM_MOUSEMOVE:
    {
        int x = (short)LOWORD(lparam), y = (short)HIWORD(lparam);

        if (!tracking)
        {
            TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, hwnd };
            tracking = TrackMouseEvent( &track );
        }
        if (dragging)
        {
            RECT thumb;
            if (get_thumb( &thumb ))
            {
                int range = view_height() - (thumb.bottom - thumb.top);
                if (range > 0) set_scroll( MulDiv( y - drag_offset - scale( SEARCH_HEIGHT ),
                                                   content_height - view_height(), range ));
            }
        }
        else set_hot( row_from_point( x, y ), button_from_point( x, y ));
        return 0;
    }

    case WM_MOUSELEAVE:
        tracking = FALSE;
        if (!filter[0]) set_hot( -1, -1 );
        return 0;

    case WM_LBUTTONDOWN:
    {
        POINT pt = { (short)LOWORD(lparam), (short)HIWORD(lparam) };
        RECT thumb;

        if (get_thumb( &thumb ) && PtInRect( &thumb, pt ))
        {
            dragging = TRUE;
            drag_offset = pt.y - thumb.top;
            SetCapture( hwnd );
        }
        return 0;
    }

    case WM_CAPTURECHANGED:
        dragging = FALSE;
        return 0;

    case WM_LBUTTONUP:
    {
        int x = (short)LOWORD(lparam), y = (short)HIWORD(lparam), button;

        if (dragging)
        {
            ReleaseCapture();
            InvalidateRect( hwnd, NULL, FALSE );
        }
        else if ((button = button_from_point( x, y )) != -1) run_command( rail[button].command );
        else activate_row( row_from_point( x, y ));
        return 0;
    }

    case WM_MOUSEWHEEL:
        set_scroll( scroll_pos - MulDiv( GET_WHEEL_DELTA_WPARAM(wparam), scale( 3 * ROW_HEIGHT ), WHEEL_DELTA ));
        return 0;

    case WM_KEYDOWN:
        if (on_key( wparam )) return 0;
        break;

    case WM_CHAR:
        on_char( wparam );
        return 0;

    case WM_CLOSE:
        close_menu();
        return 0;
    }
    return DefWindowProcW( hwnd, msg, wparam, lparam );
}

static DWORD CALLBACK menu_thread( void *event )
{
    WNDCLASSEXW class = { sizeof(class), CS_DROPSHADOW, menu_proc };
    unsigned int i;
    MSG msg;

    OleInitialize( NULL );
    class.hInstance = twinui_instance;
    class.hCursor = LoadCursorW( NULL, (const WCHAR *)IDC_ARROW );
    class.lpszClassName = L"WineStartMenu";
    RegisterClassExW( &class );
    menu_hwnd = CreateWindowExW( WS_EX_TOOLWINDOW | WS_EX_TOPMOST, class.lpszClassName, L"Start", WS_POPUP,
                                 0, 0, 1, 1, NULL, NULL, twinui_instance, NULL );
    tooltip = CreateWindowExW( WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_ALWAYSTIP, 0, 0, 0, 0,
                               menu_hwnd, NULL, twinui_instance, NULL );
    for (i = 0; i < ARRAY_SIZE(rail); i++)
    {
        TTTOOLINFOW tool = { sizeof(tool), TTF_SUBCLASS, menu_hwnd, i };
        tool.lpszText = (WCHAR *)rail[i].text;
        SendMessageW( tooltip, TTM_ADDTOOLW, 0, (LPARAM)&tool );
    }
    RegisterHotKey( menu_hwnd, HOTKEY_CTRL_ESC, MOD_CONTROL, VK_ESCAPE );
    SetEvent( event );

    while (GetMessageW( &msg, NULL, 0, 0 ))
    {
        TranslateMessage( &msg );
        DispatchMessageW( &msg );
    }
    OleUninitialize();
    return 0;
}

HRESULT start_menu_init(void)
{
    static HANDLE thread;
    HANDLE event;

    if (thread) return S_OK;
    if (!(event = CreateEventW( NULL, TRUE, FALSE, NULL ))) return HRESULT_FROM_WIN32( GetLastError() );
    if (!(thread = CreateThread( NULL, 0, menu_thread, event, 0, NULL )))
    {
        CloseHandle( event );
        return HRESULT_FROM_WIN32( GetLastError() );
    }
    WaitForSingleObject( event, 10000 );
    /* the thread may still use the event after a timeout */
    return S_OK;
}

void start_menu_toggle(void)
{
    /* the thread that got the click may give the activation away */
    AllowSetForegroundWindow( GetCurrentProcessId() );
    PostMessageW( menu_hwnd, WM_MENU_TOGGLE, 0, 0 );
}

void start_menu_search(void)
{
    AllowSetForegroundWindow( GetCurrentProcessId() );
    PostMessageW( menu_hwnd, WM_MENU_SEARCH, 0, 0 );
}

void start_menu_close(void)
{
    PostMessageW( menu_hwnd, WM_CLOSE, 0, 0 );
}

void start_menu_context( POINT pt )
{
    PostMessageW( menu_hwnd, WM_MENU_CONTEXT, pt.x, pt.y );
}
