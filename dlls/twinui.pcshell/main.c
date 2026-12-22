/*
 * Immersive shell services for a Windows 10 explorer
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

/* On Windows this DLL runs the immersive shell inside explorer. The Windows 10 explorer creates
 * the "immersive shell builder" at its start, and later asks the class ImmersiveShell for the
 * services behind its Start button. None of these interfaces is documented; what is here follows
 * from the calls that explorer makes, and methods that it doesn't need for the button return
 * E_NOTIMPL. */

#define COBJMACROS
#include "private.h"
#include "objbase.h"
#include "servprov.h"
#include "rpcproxy.h"
#include "initguid.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(twinui);

DEFINE_GUID(CLSID_ImmersiveShellBuilder, 0xc71c41f1,0xddad,0x42dc,0xa8,0xfc,0xf5,0xbf,0xc6,0x1d,0xf9,0x57);
DEFINE_GUID(IID_IImmersiveShellBuilder, 0x1c56b3e4,0xe6ea,0x4ced,0x8a,0x74,0x73,0xb7,0x2c,0x6b,0xd4,0x35);
DEFINE_GUID(CLSID_ImmersiveShell, 0xc2f03a33,0x21f5,0x47fa,0xb4,0xbb,0x15,0x63,0x62,0xa2,0xf2,0x39);
DEFINE_GUID(SID_ImmersiveLauncher, 0x6f86e01c,0xc649,0x4d61,0xbe,0x23,0xf1,0x32,0x2d,0xde,0xca,0x9d);
DEFINE_GUID(IID_IImmersiveLauncher, 0xd8d60399,0xa0f1,0xf987,0x55,0x51,0x32,0x1f,0xd1,0xb4,0x98,0x64);
DEFINE_GUID(IID_IImmersiveLauncherCortana, 0x5ef7890f,0x319b,0x4259,0x8d,0x0f,0x36,0xe5,0xff,0x09,0x16,0xce);
DEFINE_GUID(SID_ImmersiveMonitorService, 0x47094e3a,0x0cf2,0x430f,0x80,0x6f,0xcf,0x9e,0x4f,0x0f,0x12,0xdd);
DEFINE_GUID(IID_IImmersiveMonitorService, 0x4d4c1e64,0xe410,0x4faa,0xba,0xfa,0x59,0xca,0x06,0x9b,0xfe,0xc2);
DEFINE_GUID(IID_IImmersiveMonitor, 0x880b26f8,0x9197,0x43d0,0x80,0x45,0x87,0x02,0xd0,0xd7,0x20,0x00);
DEFINE_GUID(IID_ILauncherTipContextMenu, 0xb8c1db5f,0xcbb3,0x48bc,0xaf,0xd9,0xce,0x6b,0x88,0x0c,0x79,0xed);

HINSTANCE twinui_instance;

/* All objects are static and may be used by any thread, so they have no reference counts and share
 * a free threaded marshaler. The first member is always the interface. */

struct object
{
    const void *vtbl;
    const GUID *iid;
    struct object *other;    /* a second interface of the same object */
    BOOL secondary;          /* this is the second one */
};

static IUnknown *marshaler;

static HRESULT WINAPI object_QueryInterface( struct object *object, REFIID iid, void **out )
{
    TRACE( "(%p, %s, %p)\n", object, debugstr_guid(iid), out );

    if (IsEqualGUID( iid, object->iid ))
    {
        *out = object;
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IUnknown ))
    {
        *out = object->secondary ? object->other : object;
        return S_OK;
    }
    if (object->other && IsEqualGUID( iid, object->other->iid ))
    {
        *out = object->other;
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IMarshal ) && marshaler) return IUnknown_QueryInterface( marshaler, iid, out );
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI object_AddRef( struct object *object )
{
    return 2;
}

static ULONG WINAPI object_Release( struct object *object )
{
    return 1;
}

/* for methods that explorer doesn't need; the calling convention allows any arguments */
static HRESULT WINAPI object_not_implemented( struct object *object )
{
    TRACE( "(%p)\n", object );
    return E_NOTIMPL;
}

#define OBJECT_METHODS (void *)object_QueryInterface, (void *)object_AddRef, (void *)object_Release
#define NOT_IMPLEMENTED (void *)object_not_implemented

/* IImmersiveMonitor */

static HRESULT WINAPI monitor_GetHandle( struct object *object, HMONITOR *handle )
{
    *handle = MonitorFromWindow( start_menu_tray(), MONITOR_DEFAULTTOPRIMARY );
    return S_OK;
}

static const void *const monitor_vtbl[16] =
{
    OBJECT_METHODS, NOT_IMPLEMENTED, NOT_IMPLEMENTED, (void *)monitor_GetHandle, NOT_IMPLEMENTED,
    NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED,
    NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED
};
static struct object monitor = { monitor_vtbl, &IID_IImmersiveMonitor };

/* ILauncherTipContextMenu: the menu of the right mouse button */

static HRESULT WINAPI context_menu_Show( struct object *object, const POINT *pt )
{
    TRACE( "(%s)\n", wine_dbgstr_point(pt) );
    start_menu_context( *pt );
    return S_OK;
}

static const void *const context_menu_vtbl[8] =
{
    OBJECT_METHODS, (void *)context_menu_Show, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED,
    NOT_IMPLEMENTED
};
static struct object context_menu = { context_menu_vtbl, &IID_ILauncherTipContextMenu };

/* IImmersiveMonitorService */

static HRESULT WINAPI monitor_service_QueryService( struct object *object, HWND hwnd, REFGUID service,
                                                    REFIID iid, void **out )
{
    TRACE( "(%p, %s, %s, %p)\n", hwnd, debugstr_guid(service), debugstr_guid(iid), out );

    if (IsEqualGUID( iid, monitor.iid )) return object_QueryInterface( &monitor, iid, out );
    if (IsEqualGUID( iid, context_menu.iid )) return object_QueryInterface( &context_menu, iid, out );
    *out = NULL;
    return E_NOINTERFACE;
}

static const void *const monitor_service_vtbl[24] =
{
    OBJECT_METHODS, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED,
    NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, (void *)monitor_service_QueryService,
    NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED,
    NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED
};
static struct object monitor_service = { monitor_service_vtbl, &IID_IImmersiveMonitorService };

/* IImmersiveLauncher: the Start menu */

static HRESULT WINAPI launcher_IsVisible( struct object *object, BOOL *visible )
{
    *visible = start_menu_visible();
    return S_OK;
}

static HRESULT WINAPI launcher_ShowStartView( struct object *object, DWORD method, DWORD flags )
{
    TRACE( "(%lu, %#lx)\n", method, flags );
    start_menu_toggle();
    return S_OK;
}

static HRESULT WINAPI launcher_ConnectToMonitor( struct object *object, struct object *mon )
{
    return S_OK;
}

static HRESULT WINAPI launcher_GetMonitor( struct object *object, struct object **mon )
{
    *mon = &monitor;
    return S_OK;
}

static HRESULT WINAPI launcher_Dismiss( struct object *object )
{
    start_menu_close();
    return S_OK;
}

static const void *const launcher_vtbl[24] =
{
    OBJECT_METHODS, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, (void *)launcher_Dismiss,
    (void *)launcher_IsVisible, (void *)launcher_ShowStartView, NOT_IMPLEMENTED,
    (void *)launcher_ConnectToMonitor, (void *)launcher_GetMonitor,
    NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED,
    NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED
};

/* IImmersiveLauncherCortana: what the search box of the taskbar opens */

static HRESULT WINAPI search_SetPosition( struct object *object, const RECT *box, const RECT *area )
{
    return S_OK;
}

static HRESULT WINAPI search_Show( struct object *object, void *args )
{
    TRACE( "\n" );
    start_menu_search();
    return S_OK;
}

static HRESULT WINAPI search_Hide( struct object *object )
{
    start_menu_close();
    return S_OK;
}

static HRESULT WINAPI search_IsVisible( struct object *object, BOOL *visible )
{
    *visible = FALSE;  /* it is the Start menu, see launcher_IsVisible() */
    return S_OK;
}

static struct object launcher;

static const void *const search_vtbl[16] =
{
    OBJECT_METHODS, (void *)search_SetPosition, (void *)search_Show, (void *)search_Hide, NOT_IMPLEMENTED,
    (void *)search_IsVisible, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED,
    NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED, NOT_IMPLEMENTED
};
static struct object search = { search_vtbl, &IID_IImmersiveLauncherCortana, &launcher, TRUE };
static struct object launcher = { launcher_vtbl, &IID_IImmersiveLauncher, &search };

/* ImmersiveShell */

static HRESULT WINAPI shell_QueryService( struct object *object, REFGUID service, REFIID iid, void **out )
{
    TRACE( "(%s, %s, %p)\n", debugstr_guid(service), debugstr_guid(iid), out );

    *out = NULL;
    if (IsEqualGUID( service, &SID_ImmersiveLauncher )) return object_QueryInterface( &launcher, iid, out );
    if (IsEqualGUID( service, &SID_ImmersiveMonitorService ))
        return object_QueryInterface( &monitor_service, iid, out );
    return E_NOINTERFACE;
}

static const void *const shell_vtbl[4] = { OBJECT_METHODS, (void *)shell_QueryService };
static struct object shell = { shell_vtbl, &IID_IServiceProvider };

IUnknown *immersive_shell(void)
{
    return (IUnknown *)&shell;
}

/* IImmersiveShellController */

static HRESULT WINAPI controller_Start( struct object *object )
{
    TRACE( "\n" );
    return S_OK;
}

static HRESULT WINAPI controller_Stop( struct object *object )
{
    TRACE( "\n" );
    return S_OK;
}

static const void *const controller_vtbl[8] =
{
    OBJECT_METHODS, (void *)controller_Start, (void *)controller_Stop, NOT_IMPLEMENTED, NOT_IMPLEMENTED,
    NOT_IMPLEMENTED
};
static struct object controller = { controller_vtbl, &IID_IUnknown };

static HRESULT start_immersive_shell(void);

/* IImmersiveShellBuilder */

static HRESULT WINAPI builder_CreateImmersiveShellController( struct object *object, struct object **out )
{
    HRESULT hr;

    TRACE( "(%p)\n", out );
    *out = NULL;
    if (FAILED(hr = start_menu_init()) || FAILED(hr = start_immersive_shell())) return hr;
    *out = &controller;
    return S_OK;
}

static const void *const builder_vtbl[4] = { OBJECT_METHODS, (void *)builder_CreateImmersiveShellController };
static struct object builder = { builder_vtbl, &IID_IImmersiveShellBuilder };

/* class factories */

struct factory
{
    IClassFactory IClassFactory_iface;
    struct object *object;
};

static HRESULT WINAPI factory_QueryInterface( IClassFactory *iface, REFIID iid, void **out )
{
    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IClassFactory ))
    {
        *out = iface;
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IMarshal ) && marshaler) return IUnknown_QueryInterface( marshaler, iid, out );
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI factory_AddRef( IClassFactory *iface )
{
    return 2;
}

static ULONG WINAPI factory_Release( IClassFactory *iface )
{
    return 1;
}

static HRESULT WINAPI factory_CreateInstance( IClassFactory *iface, IUnknown *outer, REFIID iid, void **out )
{
    struct factory *factory = CONTAINING_RECORD( iface, struct factory, IClassFactory_iface );

    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    return object_QueryInterface( factory->object, iid, out );
}

static HRESULT WINAPI factory_LockServer( IClassFactory *iface, BOOL lock )
{
    return S_OK;
}

static const IClassFactoryVtbl factory_vtbl =
{
    factory_QueryInterface,
    factory_AddRef,
    factory_Release,
    factory_CreateInstance,
    factory_LockServer
};

static struct factory builder_factory = { { &factory_vtbl }, &builder };
static struct factory shell_factory = { { &factory_vtbl }, &shell };

/* Explorer asks for ImmersiveShell as a local server, although it runs in explorer itself. The class
 * lives in the multithreaded apartment, so that the calls don't wait for the thread of the menu. */
static DWORD CALLBACK shell_thread( void *event )
{
    DWORD cookie;
    HRESULT hr;

    CoInitializeEx( NULL, COINIT_MULTITHREADED );
    CoCreateFreeThreadedMarshaler( NULL, &marshaler );
    hr = CoRegisterClassObject( &CLSID_ImmersiveShell, (IUnknown *)&shell_factory.IClassFactory_iface,
                                CLSCTX_LOCAL_SERVER, REGCLS_MULTI_SEPARATE, &cookie );
    if (FAILED(hr)) ERR( "failed to register, hr %#lx\n", hr );
    SetEvent( event );
    if (SUCCEEDED(hr)) Sleep( INFINITE );  /* keeps the apartment */
    CoUninitialize();
    return hr;
}

static HRESULT start_immersive_shell(void)
{
    static HANDLE thread;
    HANDLE event;

    if (thread) return S_OK;
    if (!(event = CreateEventW( NULL, TRUE, FALSE, NULL ))) return HRESULT_FROM_WIN32( GetLastError() );
    if (!(thread = CreateThread( NULL, 0, shell_thread, event, 0, NULL )))
    {
        CloseHandle( event );
        return HRESULT_FROM_WIN32( GetLastError() );
    }
    WaitForSingleObject( event, 10000 );
    /* the thread may still use the event after a timeout */
    return S_OK;
}

HRESULT WINAPI DllGetClassObject( REFCLSID clsid, REFIID iid, void **out )
{
    TRACE( "(%s, %s, %p)\n", debugstr_guid(clsid), debugstr_guid(iid), out );

    if (IsEqualGUID( clsid, &CLSID_ImmersiveShellBuilder ))
        return IClassFactory_QueryInterface( &builder_factory.IClassFactory_iface, iid, out );
    *out = NULL;
    return CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT WINAPI DllCanUnloadNow(void)
{
    return S_FALSE;
}

BOOL WINAPI DllMain( HINSTANCE instance, DWORD reason, void *reserved )
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        twinui_instance = instance;
        DisableThreadLibraryCalls( instance );
    }
    return TRUE;
}
