/*
 * Program Compatibility Assistant client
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

/* The Windows 10 shell reports every program that it starts to the Program Compatibility
 * Assistant, which offers other settings when an old program fails. There is no such service. */

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(pcacli);

/***********************************************************************
 *           PcaMonitorProcess2   (PCACLI.@)
 */
BOOL WINAPI PcaMonitorProcess2( HANDLE process, DWORD unknown, const WCHAR *exe, const WCHAR *cmdline,
                                const WCHAR *dir, DWORD flags )
{
    TRACE( "%p %lu %s %s %s %#lx\n", process, unknown, debugstr_w(exe), debugstr_w(cmdline),
           debugstr_w(dir), flags );
    return FALSE;
}
