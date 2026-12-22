/*
 * Device registration: Azure Active Directory join and Windows Hello keys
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

/* The Windows 10 explorer asks these when a user signs in, to decide whether to start the device
 * or PIN setup. The device is never joined to a directory here and there are no Windows Hello
 * keys, so there is nothing to set up. */

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(dsreg);

/***********************************************************************
 *           DsrIsDeviceJoined   (DSREG.@)
 */
HRESULT WINAPI DsrIsDeviceJoined( BOOL *joined, void *unknown )
{
    TRACE( "(%p %p)\n", joined, unknown );
    if (!joined) return E_INVALIDARG;
    *joined = FALSE;
    return S_OK;
}

/***********************************************************************
 *           DsrGetCxhScenarioInfo   (DSREG.@)
 */
HRESULT WINAPI DsrGetCxhScenarioInfo( DWORD scenario, void **info )
{
    FIXME( "(%lu %p) stub\n", scenario, info );
    if (info) *info = NULL;
    return E_NOTIMPL;
}

/***********************************************************************
 *           DsrFreeCxhScenarioInfo   (DSREG.@)
 */
void WINAPI DsrFreeCxhScenarioInfo( void *info )
{
    TRACE( "(%p)\n", info );  /* DsrGetCxhScenarioInfo never returns one */
}

/***********************************************************************
 *           DsrCanCurrentUserResetNgcKey   (DSREG.@)
 */
HRESULT WINAPI DsrCanCurrentUserResetNgcKey( DWORD unknown, BOOL *can_reset, DWORD *reason )
{
    FIXME( "(%lu %p %p) stub\n", unknown, can_reset, reason );
    return E_NOTIMPL;
}

/***********************************************************************
 *           DsrGetCurrentUserNgcProvisionStatus   (DSREG.@)
 */
HRESULT WINAPI DsrGetCurrentUserNgcProvisionStatus( void *status )
{
    FIXME( "(%p) stub\n", status );
    return E_NOTIMPL;
}

/***********************************************************************
 *           NgcNeedProvision   (DSREG.@)
 */
HRESULT WINAPI NgcNeedProvision( BOOL *need )
{
    TRACE( "(%p)\n", need );
    if (!need) return E_INVALIDARG;
    *need = FALSE;
    return S_OK;
}

/***********************************************************************
 *           NgcGetKeyId   (DSREG.@)
 */
HRESULT WINAPI NgcGetKeyId( void *id, DWORD *unknown )
{
    FIXME( "(%p %p) stub\n", id, unknown );
    return E_NOTIMPL;
}

/***********************************************************************
 *           NgcIncrementPinRetryAttempts   (DSREG.@)
 */
HRESULT WINAPI NgcIncrementPinRetryAttempts(void)
{
    FIXME( "() stub\n" );
    return E_NOTIMPL;
}
