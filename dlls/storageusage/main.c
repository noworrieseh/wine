/*
 * Storage usage and Storage Sense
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

/* The Windows 10 explorer checks the free disk space every few minutes and asks here how much is
 * reserved for updates, and whether Storage Sense may clean up. Neither exists here. */

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(storageusage);

/***********************************************************************
 *           OpenStorageTypeSearch   (STORAGEUSAGE.@)
 */
HRESULT WINAPI OpenStorageTypeSearch( void **search )
{
    TRACE( "(%p)\n", search );
    if (search) *search = NULL;
    return E_NOTIMPL;
}

/***********************************************************************
 *           SelectStorageVolumeEx   (STORAGEUSAGE.@)
 */
HRESULT WINAPI SelectStorageVolumeEx( void *search, DWORD unknown1, DWORD unknown2, DWORD unknown3,
                                      void *unknown4, DWORD unknown5, void *unknown6, void *unknown7 )
{
    FIXME( "(%p) stub\n", search );
    return E_NOTIMPL;
}

/***********************************************************************
 *           FindNextStorageTypeEx   (STORAGEUSAGE.@)
 */
HRESULT WINAPI FindNextStorageTypeEx( void *search, DWORD type, const WCHAR *name, void *unknown1,
                                      void *unknown2, void *unknown3 )
{
    FIXME( "(%p %lu %s) stub\n", search, type, debugstr_w(name) );
    return E_NOTIMPL;
}

/***********************************************************************
 *           CloseFindStorageSearch   (STORAGEUSAGE.@)
 */
HRESULT WINAPI CloseFindStorageSearch( void **search )
{
    TRACE( "(%p)\n", search );
    return S_OK;  /* never opened */
}

/***********************************************************************
 *           TriggerStorageCleanup   (STORAGEUSAGE.@)
 */
HRESULT WINAPI TriggerStorageCleanup( void *params )
{
    FIXME( "(%p) stub\n", params );
    return E_NOTIMPL;
}

/***********************************************************************
 *           GetStoragePolicySettings   (STORAGEUSAGE.@)
 */
HRESULT WINAPI GetStoragePolicySettings( DWORD unknown, DWORD policy, DWORD *value )
{
    TRACE( "(%lu %lu %p)\n", unknown, policy, value );
    return E_NOTIMPL;
}
