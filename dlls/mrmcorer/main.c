/*
 * Resources of packaged applications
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

/* The Windows 10 shell asks here whether the name of an icon or text is a reference into the
 * resources of a package, for example when a file has no icon. There are no packages. */

#include <stdarg.h>
#include <wchar.h>

#include "windef.h"
#include "winbase.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(mrmcorer);

/***********************************************************************
 *           ResourceManagerQueueIsResourceReference   (MRMCORER.@)
 */
BOOL WINAPI ResourceManagerQueueIsResourceReference( const WCHAR *str )
{
    TRACE( "(%s)\n", debugstr_w(str) );
    if (!str) return FALSE;
    return !wcsncmp( str, L"@{", 2 ) || !wcsnicmp( str, L"ms-resource:", 12 );
}

/***********************************************************************
 *           ResourceManagerQueueGetString   (MRMCORER.@)
 */
HRESULT WINAPI ResourceManagerQueueGetString( const WCHAR *str, const WCHAR *qualifier, const WCHAR *value,
                                              WCHAR *buffer, SIZE_T len, SIZE_T *needed )
{
    FIXME( "(%s %s %s %p %Iu %p) stub\n", debugstr_w(str), debugstr_w(qualifier), debugstr_w(value),
           buffer, len, needed );
    if (needed) *needed = 0;
    if (buffer && len) *buffer = 0;
    return HRESULT_FROM_WIN32( ERROR_MRM_NAMED_RESOURCE_NOT_FOUND );
}
