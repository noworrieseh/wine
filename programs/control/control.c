/*
 *   Start a control panel applet or open the control panel window
 *
 *   Copyright (C) 1998 by Marcel Baur <mbaur@g26.ethz.ch>
 *   Copyright 2010 Detlef Riekenberg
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

#define WIN32_LEAN_AND_MEAN

#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(control);

extern void WINAPI Control_RunDLLW(HWND hWnd, HINSTANCE hInst, LPCWSTR cmd, DWORD nCmdShow);

static void launch(LPCWSTR what)
{
  Control_RunDLLW(GetDesktopWindow(), 0, what, SW_SHOW);
  ExitProcess(0);
}

/* run a command line, which is freed */
static void run_command( WCHAR *cmd )
{
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;

    TRACE( "%s\n", debugstr_w(cmd) );
    if (CreateProcessW( NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi ))
    {
        AllowSetForegroundWindow( pi.dwProcessId );
        CloseHandle( pi.hThread );
        CloseHandle( pi.hProcess );
    }
    else WARN( "failed to start %s, error %lu\n", debugstr_w(cmd), GetLastError() );
    free( cmd );
}

/* get a string, with environment variables expanded */
static WCHAR *get_reg_string( HKEY root, const WCHAR *key, const WCHAR *value )
{
    DWORD size = 0;
    WCHAR *str;

    if (RegGetValueW( root, key, value, RRF_RT_REG_SZ, NULL, NULL, &size ) || size <= sizeof(WCHAR)) return NULL;
    if (!(str = malloc( size ))) return NULL;
    if (!RegGetValueW( root, key, value, RRF_RT_REG_SZ, NULL, str, &size )) return str;
    free( str );
    return NULL;
}

/* open one of the shell's Control Panel items by its canonical name, see "Executing Control Panel Items" in the SDK */
static BOOL open_item( const WCHAR *name, const WCHAR *page )
{
    static const WCHAR items[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\ControlPanel\\NameSpace";
    /* All Control Panel Items; some items, like Fonts, can't be opened without it */
    static const WCHAR all_items[] = L"shell:::{26EE0668-A00A-44D7-9371-BEB064C98683}\\0\\::";
    static const WCHAR winlogon[] = L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon";
    WCHAR clsid[40], key[80], *str, *cmd;
    DWORD i, len;
    BOOL found = FALSE;
    size_t size;
    HKEY hkey;

    if (RegOpenKeyExW( HKEY_LOCAL_MACHINE, items, 0, KEY_READ, &hkey )) return FALSE;
    for (i = 0; !found; i++)
    {
        LSTATUS ret;

        len = ARRAY_SIZE(clsid);
        if ((ret = RegEnumKeyExW( hkey, i, clsid, &len, NULL, NULL, NULL, NULL )) == ERROR_MORE_DATA) continue;
        if (ret) break;
        swprintf( key, ARRAY_SIZE(key), L"CLSID\\%s", clsid );
        if ((str = get_reg_string( HKEY_CLASSES_ROOT, key, L"System.ApplicationName" )))
            found = !wcsicmp( str, name );
        free( str );
    }
    RegCloseKey( hkey );
    if (!found) return FALSE;

    /* some items are commands */
    wcscat( key, L"\\Shell\\Open\\Command" );
    if ((cmd = get_reg_string( HKEY_CLASSES_ROOT, key, NULL )))
    {
        run_command( cmd );
        return TRUE;
    }

    /* the others are pages of the shell */
    if (!(str = get_reg_string( HKEY_LOCAL_MACHINE, winlogon, L"Shell" ))) str = wcsdup( L"explorer.exe" );
    size = wcslen( str ) + wcslen( clsid ) + (page ? wcslen( page ) : 0) + ARRAY_SIZE(all_items) + ARRAY_SIZE(L" \\");
    if ((cmd = malloc( size * sizeof(WCHAR) )))
    {
        swprintf( cmd, size, L"%s %s%s%s%s", str, all_items, clsid, page ? L"\\" : L"", page ? page : L"" );
        run_command( cmd );
    }
    free( str );
    return TRUE;
}

/* control.exe /name <canonical name> [/page <page>] */
static BOOL open_by_name( const WCHAR *cmdline )
{
    const WCHAR *name = NULL, *page = NULL;
    BOOL ret = FALSE;
    WCHAR **argv;
    int i, argc;

    if (!(argv = CommandLineToArgvW( cmdline, &argc ))) return FALSE;
    for (i = 0; i + 1 < argc; i += 2)
    {
        if (!wcsicmp( argv[i], L"/name" )) name = argv[i + 1];
        else if (!wcsicmp( argv[i], L"/page" )) page = argv[i + 1];
    }
    if (name)
    {
        if (!open_item( name, page )) FIXME( "no item %s\n", debugstr_w(name) );
        ret = TRUE;
    }
    LocalFree( argv );
    return ret;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpszCmdLine, INT nCmdShow)
{
    InitCommonControls();

    /* no parameters - pop up whole "Control Panel" by default */
    if (!*lpszCmdLine) {
        launch(lpszCmdLine);
    }

    if (open_by_name( lpszCmdLine )) return 0;
    if (!lstrcmpiW(lpszCmdLine, L"SYSTEM") && open_item( L"Microsoft.System", NULL )) return 0;
    if (!lstrcmpiW(lpszCmdLine, L"FONTS") && open_item( L"Microsoft.Fonts", NULL )) return 0;

    /* check for optional parameter */
    if (!lstrcmpiW(lpszCmdLine, L"COLOR"))
        launch(L"desk.cpl,,2");
    if (!lstrcmpiW(lpszCmdLine, L"DATE/TIME"))
        launch(L"timedate.cpl");
    if (!lstrcmpiW(lpszCmdLine, L"DESKTOP"))
        launch(L"desk.cpl");
    if (!lstrcmpiW(lpszCmdLine, L"INTERNATIONAL"))
        launch(L"intl.cpl");
    if (!lstrcmpiW(lpszCmdLine, L"KEYBOARD"))
        launch(L"main.cpl @1");
    if (!lstrcmpiW(lpszCmdLine, L"MOUSE"))
        launch(L"main.cpl");
    if (!lstrcmpiW(lpszCmdLine, L"PORTS"))
        launch(L"sysdm.cpl,,1");
    if (!lstrcmpiW(lpszCmdLine, L"PRINTERS"))
        launch(L"main.cpl @2");

    /* try to launch if a .cpl file is given directly */
    launch(lpszCmdLine);
    return 0;
}
