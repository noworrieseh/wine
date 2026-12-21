/*
 * Copyright 2023 Nikolay Sivov for CodeWeavers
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
#include <stdlib.h>

#include "windef.h"
#include "winbase.h"

#include "wldp.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wldp);

/***********************************************************************
 *      WldpIsDynamicCodePolicyEnabled (wldp.@)
 */
HRESULT WINAPI WldpIsDynamicCodePolicyEnabled(BOOL *is_enabled)
{
    FIXME("%p\n", is_enabled);

    *is_enabled = FALSE;
    return S_OK;
}

/***********************************************************************
 *      WldpGetLockdownPolicy (wldp.@)
 */
HRESULT WINAPI WldpGetLockdownPolicy(WLDP_HOST_INFORMATION *info, DWORD *state, DWORD flags)
{
    FIXME("%p %p %lx\n", info, state, flags);

    *state = WLDP_LOCKDOWN_DEFINED_FLAG;
    if (!info) return HRESULT_FROM_NT(0);
    return S_OK;
}

/***********************************************************************
 *      WldpQueryWindowsLockdownMode (wldp.@)
 */
HRESULT WINAPI WldpQueryWindowsLockdownMode(WLDP_WINDOWS_LOCKDOWN_MODE *lockdown_mode)
{
    FIXME("%p\n", lockdown_mode);

    *lockdown_mode = WLDP_WINDOWS_LOCKDOWN_MODE_UNLOCKED;
    return S_OK;
}

/***********************************************************************
 *      WldpCheckRetailConfiguration (wldp.@)
 */
HRESULT WINAPI WldpCheckRetailConfiguration(void *reserved, BOOL *is_retail, DWORD *unk1, DWORD *unk2)
{
    /* Windows 10 ignores the first parameter and doesn't check the pointers */
    TRACE("%p, %p, %p, %p\n", reserved, is_retail, unk1, unk2);
    *is_retail = TRUE;
    *unk1 = 0;
    *unk2 = 0;
    return S_OK;
}

/***********************************************************************
 *      WldpIsProductionConfiguration (wldp.@)
 */
HRESULT WINAPI WldpIsProductionConfiguration(BOOL *is_production)
{
    TRACE("%p\n", is_production);
    if (!is_production) return E_INVALIDARG;
    *is_production = TRUE;
    return S_OK;
}

/***********************************************************************
 *      WldpIsWcosProductionConfiguration (wldp.@)
 */
HRESULT WINAPI WldpIsWcosProductionConfiguration(BOOL *is_production)
{
    TRACE("%p\n", is_production);
    if (!is_production) return E_INVALIDARG;
    *is_production = FALSE;
    return S_OK;
}

/***********************************************************************
 *      WldpQueryPolicySettingEnabled (wldp.@)
 */
HRESULT WINAPI WldpQueryPolicySettingEnabled(DWORD setting, BOOL *enabled)
{
    TRACE("%lu, %p\n", setting, enabled);
    if (!enabled) return E_INVALIDARG;
    *enabled = FALSE;
    return S_OK;
}

/***********************************************************************
 *      WldpQueryPolicySettingEnabled2 (wldp.@)
 */
HRESULT WINAPI WldpQueryPolicySettingEnabled2(const WCHAR *setting, BOOL *enabled)
{
    TRACE("%s, %p\n", debugstr_w(setting), enabled);
    if (!enabled) return E_INVALIDARG;
    *enabled = FALSE;
    return S_OK;
}

/***********************************************************************
 *      WldpIsClassInApprovedList (wldp.@)
 *
 * No lockdown policy is enforced, so every class is approved.
 */
HRESULT WINAPI WldpIsClassInApprovedList(const CLSID *clsid, const void *host, BOOL *approved, DWORD flags)
{
    TRACE("%s, %p, %p, %#lx\n", debugstr_guid(clsid), host, approved, flags);
    if (!approved) return E_INVALIDARG;
    *approved = TRUE;
    return S_OK;
}

/***********************************************************************
 *      WldpQueryWindowsLockdownRestriction (wldp.@)
 */
HRESULT WINAPI WldpQueryWindowsLockdownRestriction(DWORD *restriction)
{
    TRACE("%p\n", restriction);
    if (!restriction) return E_INVALIDARG;
    *restriction = 0;
    return S_OK;
}
