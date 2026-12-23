/*
 * Copyright 2020 Nikolay Sivov for CodeWeavers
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

#include "windef.h"
#include "winbase.h"
#include "objidl.h"
#include "dxgi.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(dcomp);

HRESULT WINAPI DCompositionCreateDevice(IDXGIDevice *dxgi_device, REFIID iid, void **device)
{
    FIXME("%p, %s, %p.\n", dxgi_device, debugstr_guid(iid), device);

    return E_NOTIMPL;
}

HRESULT WINAPI DCompositionCreateDevice2(IUnknown *rendering_device, REFIID iid, void **device)
{
    FIXME("%p, %s, %p.\n", rendering_device, debugstr_guid(iid), device);

    return E_NOTIMPL;
}

HRESULT WINAPI DCompositionCreateDevice3(IUnknown *rendering_device, REFIID iid, void **device)
{
    FIXME("%p, %s, %p.\n", rendering_device, debugstr_guid(iid), device);

    return E_NOTIMPL;
}

/*
 * dcomp ordinals 1043-1048 forward to win32k composition system calls on
 * Windows. These are not implemented, so they report the calls as unsupported.
 */

/***********************************************************************
 *           CompositionSetDropTarget (DCOMP.1043)
 */
LONG WINAPI CompositionSetDropTarget(void)
{
    TRACE("\n");
    return 0xc00000bb; /* STATUS_NOT_SUPPORTED */
}

/***********************************************************************
 *           CreateImplicitCompositionInputSink (DCOMP.1044)
 */
LONG WINAPI CreateImplicitCompositionInputSink(void)
{
    TRACE("\n");
    return 0xc00000bb; /* STATUS_NOT_SUPPORTED */
}

/***********************************************************************
 *           DCompositionCommitSynchronizationObject (DCOMP.1045)
 */
LONG WINAPI DCompositionCommitSynchronizationObject(void)
{
    TRACE("\n");
    return 0xc00000bb; /* STATUS_NOT_SUPPORTED */
}

/***********************************************************************
 *           DCompositionGetFrameStatistics (DCOMP.1046)
 */
LONG WINAPI DCompositionGetFrameStatistics(void)
{
    TRACE("\n");
    return 0xc00000bb; /* STATUS_NOT_SUPPORTED */
}

/***********************************************************************
 *           DCompositionGetMaterialProperty (DCOMP.1047)
 */
LONG WINAPI DCompositionGetMaterialProperty(void)
{
    TRACE("\n");
    return 0xc00000bb; /* STATUS_NOT_SUPPORTED */
}

/***********************************************************************
 *           DCompositionSetMaterialProperty (DCOMP.1048)
 */
LONG WINAPI DCompositionSetMaterialProperty(void)
{
    TRACE("\n");
    return 0xc00000bb; /* STATUS_NOT_SUPPORTED */
}
