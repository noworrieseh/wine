/*
 * View services: objects that a process offers for itself or for a window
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

#include "private.h"
#include "winuser.h"
#include "wine/list.h"

WINE_DEFAULT_DEBUG_CHANNEL(twinapi);

/* These functions are exported by ordinal only. Windows shares the services
 * between processes; here only the process that registered one finds it. */

struct service
{
    struct list entry;
    HWND hwnd;      /* 0 for an application service */
    GUID id;
    DWORD cookie;   /* in the global interface table, to use the object from any apartment */
};

static struct list services = LIST_INIT( services );

static CRITICAL_SECTION services_cs;
static CRITICAL_SECTION_DEBUG services_cs_debug =
{
    0, 0, &services_cs,
    { &services_cs_debug.ProcessLocksList, &services_cs_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": services_cs") }
};
static CRITICAL_SECTION services_cs = { &services_cs_debug, -1, 0, 0, 0, 0 };

static const GUID clsid_global_interface_table =
    {0x00000323, 0x0000, 0x0000, {0xc0,0x00, 0x00,0x00,0x00,0x00,0x00,0x46}};

BOOL WINAPI GetWindowBand( HWND hwnd, DWORD *band );

static HRESULT get_interface_table( IGlobalInterfaceTable **table )
{
    return CoCreateInstance( &clsid_global_interface_table, NULL, CLSCTX_INPROC_SERVER,
                             &IID_IGlobalInterfaceTable, (void **)table );
}

/* services_cs must be held */
static struct service *find_service( HWND hwnd, REFGUID id )
{
    struct service *service;

    LIST_FOR_EACH_ENTRY( service, &services, struct service, entry )
        if (service->hwnd == hwnd && IsEqualGUID( &service->id, id )) return service;
    return NULL;
}

/* remove the services of a window, or only one of them; or those of destroyed windows */
static UINT remove_services( HWND hwnd, const GUID *id, BOOL destroyed )
{
    struct list removed = LIST_INIT( removed );
    struct service *service, *next;
    IGlobalInterfaceTable *table;
    UINT count = 0;

    EnterCriticalSection( &services_cs );
    LIST_FOR_EACH_ENTRY_SAFE( service, next, &services, struct service, entry )
    {
        if (destroyed ? (!service->hwnd || IsWindow( service->hwnd ))
                      : (service->hwnd != hwnd || (id && !IsEqualGUID( &service->id, id )))) continue;
        list_remove( &service->entry );
        list_add_tail( &removed, &service->entry );
        count++;
    }
    LeaveCriticalSection( &services_cs );
    if (!count) return 0;

    /* releases the objects: not while holding the lock */
    if (FAILED(get_interface_table( &table ))) table = NULL;
    LIST_FOR_EACH_ENTRY_SAFE( service, next, &removed, struct service, entry )
    {
        if (table) IGlobalInterfaceTable_RevokeInterfaceFromGlobal( table, service->cookie );
        free( service );
    }
    if (table) IGlobalInterfaceTable_Release( table );
    return count;
}

static HRESULT register_service( HWND hwnd, REFGUID id, IUnknown *unk )
{
    IGlobalInterfaceTable *table;
    struct service *service;
    HRESULT hr;

    if (!unk) return E_INVALIDARG;
    remove_services( 0, NULL, TRUE );

    if (!(service = calloc( 1, sizeof(*service) ))) return E_OUTOFMEMORY;
    service->hwnd = hwnd;
    service->id = *id;
    if (SUCCEEDED(hr = get_interface_table( &table )))
    {
        hr = IGlobalInterfaceTable_RegisterInterfaceInGlobal( table, unk, &IID_IUnknown, &service->cookie );
        IGlobalInterfaceTable_Release( table );
    }
    if (FAILED(hr))
    {
        WARN( "failed to register %s, hr %#lx\n", debugstr_guid( id ), hr );
        free( service );
        return hr;
    }

    remove_services( hwnd, id, FALSE );
    EnterCriticalSection( &services_cs );
    list_add_tail( &services, &service->entry );
    LeaveCriticalSection( &services_cs );
    return S_OK;
}

static HRESULT query_service( HWND hwnd, REFGUID id, REFIID iid, void **out )
{
    IGlobalInterfaceTable *table;
    struct service *service;
    DWORD cookie = 0;
    IUnknown *unk;
    HRESULT hr;

    *out = NULL;
    EnterCriticalSection( &services_cs );
    if ((service = find_service( hwnd, id ))) cookie = service->cookie;
    LeaveCriticalSection( &services_cs );
    if (!service) return REGDB_E_IIDNOTREG;

    if (FAILED(hr = get_interface_table( &table ))) return hr;
    hr = IGlobalInterfaceTable_GetInterfaceFromGlobal( table, cookie, &IID_IUnknown, (void **)&unk );
    IGlobalInterfaceTable_Release( table );
    if (FAILED(hr)) return hr;
    hr = IUnknown_QueryInterface( unk, iid, out );
    IUnknown_Release( unk );
    return hr;
}

static HRESULT is_service_supported( HWND hwnd, REFGUID id )
{
    HRESULT hr;

    EnterCriticalSection( &services_cs );
    hr = find_service( hwnd, id ) ? S_OK : REGDB_E_IIDNOTREG;
    LeaveCriticalSection( &services_cs );
    return hr;
}

/***********************************************************************
 *           CoreRegisterApplicationService (twinapi.appcore.1)
 */
HRESULT WINAPI CoreRegisterApplicationService( REFGUID id, IUnknown *unk )
{
    TRACE( "%s %p\n", debugstr_guid( id ), unk );
    return register_service( 0, id, unk );
}

/***********************************************************************
 *           CoreQueryApplicationService (twinapi.appcore.2)
 */
HRESULT WINAPI CoreQueryApplicationService( DWORD pid, REFGUID id, REFIID iid, void **out )
{
    TRACE( "%#lx %s %s %p\n", pid, debugstr_guid( id ), debugstr_guid( iid ), out );
    *out = NULL;
    if (pid != GetCurrentProcessId()) return REGDB_E_IIDNOTREG;
    return query_service( 0, id, iid, out );
}

/***********************************************************************
 *           CoreIsApplicationServiceSupported (twinapi.appcore.3)
 */
HRESULT WINAPI CoreIsApplicationServiceSupported( DWORD pid, REFGUID id )
{
    TRACE( "%#lx %s\n", pid, debugstr_guid( id ) );
    if (pid != GetCurrentProcessId()) return REGDB_E_IIDNOTREG;
    return is_service_supported( 0, id );
}

/***********************************************************************
 *           CoreUnregisterApplicationService (twinapi.appcore.4)
 */
HRESULT WINAPI CoreUnregisterApplicationService( REFGUID id )
{
    TRACE( "%s\n", debugstr_guid( id ) );
    return remove_services( 0, id, FALSE ) ? S_OK : REGDB_E_IIDNOTREG;
}

/***********************************************************************
 *           CoreUnregisterAllApplicationServices (twinapi.appcore.5)
 */
HRESULT WINAPI CoreUnregisterAllApplicationServices(void)
{
    TRACE( "\n" );
    remove_services( 0, NULL, FALSE );
    return S_OK;
}

/***********************************************************************
 *           CoreRegisterWindowService (twinapi.appcore.6)
 */
HRESULT WINAPI CoreRegisterWindowService( HWND hwnd, REFGUID id, IUnknown *unk )
{
    TRACE( "%p %s %p\n", hwnd, debugstr_guid( id ), unk );
    if (!IsWindow( hwnd )) return HRESULT_FROM_WIN32( ERROR_INVALID_WINDOW_HANDLE );
    return register_service( hwnd, id, unk );
}

/***********************************************************************
 *           CoreQueryWindowService (twinapi.appcore.7)
 */
HRESULT WINAPI CoreQueryWindowService( HWND hwnd, REFGUID id, REFIID iid, void **out )
{
    TRACE( "%p %s %s %p\n", hwnd, debugstr_guid( id ), debugstr_guid( iid ), out );
    *out = NULL;
    if (!hwnd) return REGDB_E_IIDNOTREG;
    return query_service( hwnd, id, iid, out );
}

/***********************************************************************
 *           CoreIsWindowServiceSupported (twinapi.appcore.8)
 */
HRESULT WINAPI CoreIsWindowServiceSupported( HWND hwnd, REFGUID id )
{
    TRACE( "%p %s\n", hwnd, debugstr_guid( id ) );
    if (!hwnd) return REGDB_E_IIDNOTREG;
    return is_service_supported( hwnd, id );
}

/***********************************************************************
 *           CoreUnregisterWindowService (twinapi.appcore.9)
 */
HRESULT WINAPI CoreUnregisterWindowService( HWND hwnd, REFGUID id )
{
    TRACE( "%p %s\n", hwnd, debugstr_guid( id ) );
    if (!hwnd) return HRESULT_FROM_WIN32( ERROR_INVALID_WINDOW_HANDLE );
    return remove_services( hwnd, id, FALSE ) ? S_OK : REGDB_E_IIDNOTREG;
}

/***********************************************************************
 *           CoreUnregisterAllWindowServices (twinapi.appcore.10)
 */
HRESULT WINAPI CoreUnregisterAllWindowServices( HWND hwnd )
{
    TRACE( "%p\n", hwnd );
    if (!hwnd) return HRESULT_FROM_WIN32( ERROR_INVALID_WINDOW_HANDLE );
    remove_services( hwnd, NULL, FALSE );
    return S_OK;
}

/***********************************************************************
 *           CoreEnumWindowServices (twinapi.appcore.11)
 */
HRESULT WINAPI CoreEnumWindowServices( HWND hwnd, UINT *count, GUID **ids )
{
    struct service *service;
    HRESULT hr = S_OK;
    UINT n = 0;

    TRACE( "%p %p %p\n", hwnd, count, ids );

    *count = 0;
    *ids = NULL;
    if (!hwnd) return HRESULT_FROM_WIN32( ERROR_INVALID_WINDOW_HANDLE );

    EnterCriticalSection( &services_cs );
    LIST_FOR_EACH_ENTRY( service, &services, struct service, entry ) if (service->hwnd == hwnd) n++;
    if (n && !(*ids = CoTaskMemAlloc( n * sizeof(**ids) ))) hr = E_OUTOFMEMORY;
    else LIST_FOR_EACH_ENTRY( service, &services, struct service, entry )
        if (service->hwnd == hwnd) (*ids)[(*count)++] = service->id;
    LeaveCriticalSection( &services_cs );
    return hr;
}

/***********************************************************************
 *           IsImmersiveWindow (twinapi.appcore.12)
 */
BOOL WINAPI IsImmersiveWindow( HWND hwnd )
{
    DWORD band;

    TRACE( "%p\n", hwnd );
    if (!GetWindowBand( hwnd, &band )) return FALSE;
    SetLastError( 0 );
    return band >= 8 && band <= 11;
}
