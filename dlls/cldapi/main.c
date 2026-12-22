/*
 * Copyright 2026 Louis Lenders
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

#include "windef.h"
#include "cfapi.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(cldapi);

/* CF_PLACEHOLDER_STATE */
#define CF_PLACEHOLDER_STATE_NO_STATES   0x00
#define CF_PLACEHOLDER_STATE_PLACEHOLDER 0x01
#define CF_PLACEHOLDER_STATE_IN_SYNC     0x08
#define CF_PLACEHOLDER_STATE_PARTIAL     0x10

HRESULT WINAPI CfGetPlaceholderInfo(HANDLE h, CF_PLACEHOLDER_INFO_CLASS info, void *buf, DWORD len, DWORD *retlen)
{
    FIXME("%p %d %p %lu %p: stub\n", h, info, buf, len, retlen);

    return E_NOTIMPL;
}

HRESULT WINAPI CfGetPlatformInfo(CF_PLATFORM_INFO *info)
{
    FIXME("%p\n", info);

    return E_NOTIMPL;
}

/***********************************************************************
 *      CfOpenProgressEvent (cldapi.@)
 *
 * Opens the cloud files filter's progress event. There is no filter driver.
 */
HRESULT WINAPI CfOpenProgressEvent( HANDLE *event )
{
    TRACE( "%p\n", event );

    if (!event) return E_POINTER;
    *event = NULL;
    return HRESULT_FROM_WIN32( ERROR_NOT_SUPPORTED );
}

/* files that the Unix side keeps in a cloud are the only placeholders; ntdll sets this attribute for
 * those that aren't downloaded */
static DWORD get_placeholder_state( DWORD attributes )
{
    if (!(attributes & FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS)) return CF_PLACEHOLDER_STATE_NO_STATES;
    return CF_PLACEHOLDER_STATE_PLACEHOLDER | CF_PLACEHOLDER_STATE_IN_SYNC | CF_PLACEHOLDER_STATE_PARTIAL;
}

/***********************************************************************
 *      CfGetPlaceholderStateFromAttributeTag (cldapi.@)
 */
DWORD WINAPI CfGetPlaceholderStateFromAttributeTag( DWORD attributes, ULONG reparse_tag )
{
    TRACE( "%#lx, %#lx\n", attributes, reparse_tag );
    return get_placeholder_state( attributes );
}

/***********************************************************************
 *      CfGetLastSyncStatus (cldapi.@)
 */
HRESULT WINAPI CfGetLastSyncStatus( HANDLE file, void **status )
{
    FIXME( "%p, %p: stub\n", file, status );
    if (status) *status = NULL;
    return HRESULT_FROM_WIN32( ERROR_NOT_SUPPORTED );
}

/***********************************************************************
 *      CfHydratePlaceholder (cldapi.@)
 */
HRESULT WINAPI CfHydratePlaceholder( HANDLE file, LONGLONG offset, LONGLONG length, DWORD flags, void *overlapped )
{
    FIXME( "%p, %s, %s, %#lx, %p: stub\n", file, wine_dbgstr_longlong(offset), wine_dbgstr_longlong(length), flags, overlapped );
    return HRESULT_FROM_WIN32( ERROR_NOT_SUPPORTED );
}

/***********************************************************************
 *      CfGetPlaceholderStateFromFindData (cldapi.@)
 */
DWORD WINAPI CfGetPlaceholderStateFromFindData( const WIN32_FIND_DATAW *data )
{
    TRACE( "%p\n", data );
    return get_placeholder_state( data->dwFileAttributes );
}

/***********************************************************************
 *      CfGetSyncRootInfoByHandle (cldapi.@)
 *
 * No directory is a cloud sync root.
 */
HRESULT WINAPI CfGetSyncRootInfoByHandle( HANDLE file, DWORD class, void *info, DWORD len, DWORD *ret_len )
{
    TRACE( "%p, %lu, %p, %lu, %p\n", file, class, info, len, ret_len );
    if (ret_len) *ret_len = 0;
    return HRESULT_FROM_WIN32( ERROR_CLOUD_FILE_NOT_UNDER_SYNC_ROOT );
}

/***********************************************************************
 *      CfGetSyncRootInfoByPath (cldapi.@)
 */
HRESULT WINAPI CfGetSyncRootInfoByPath( const WCHAR *path, DWORD class, void *info, DWORD len, DWORD *ret_len )
{
    TRACE( "%s, %lu, %p, %lu, %p\n", debugstr_w(path), class, info, len, ret_len );
    if (ret_len) *ret_len = 0;
    return HRESULT_FROM_WIN32( ERROR_CLOUD_FILE_NOT_UNDER_SYNC_ROOT );
}
