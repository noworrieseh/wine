/*
 * Copyright 2014 Sebastian Lackner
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
#include "winerror.h"

#include "slpublic.h"
#include "slerror.h"

#include <wine/test.h>

static void test_SLGetWindowsInformationDWORD(void)
{
    DWORD value;
    HRESULT res;

    res = SLGetWindowsInformationDWORD(L"Nonexistent-License-Value", NULL);
    ok(res == E_INVALIDARG, "expected E_INVALIDARG, got %08lx\n", res);

    res = SLGetWindowsInformationDWORD(NULL, &value);
    ok(res == E_INVALIDARG, "expected E_INVALIDARG, got %08lx\n", res);

    value = 0xdeadbeef;
    res = SLGetWindowsInformationDWORD(L"Nonexistent-License-Value", &value);
    ok(res == SL_E_VALUE_NOT_FOUND, "expected SL_E_VALUE_NOT_FOUND, got %08lx\n", res);
    ok(value == 0xdeadbeef, "expected value = 0xdeadbeef, got %lu\n", value);

    value = 0xdeadbeef;
    res = SLGetWindowsInformationDWORD(L"", &value);
    ok(res == SL_E_RIGHT_NOT_GRANTED || broken(res == 0xd000000d) /* Win 8 */,
       "expected SL_E_RIGHT_NOT_GRANTED, got %08lx\n", res);
    ok(value == 0xdeadbeef, "expected value = 0xdeadbeef, got %lu\n", value);

    value = 0xdeadbeef;
    res = SLGetWindowsInformationDWORD(L"Kernel-MUI-Language-Allowed", &value);
    ok(res == SL_E_DATATYPE_MISMATCHED, "expected SL_E_DATATYPE_MISMATCHED, got %08lx\n", res);
    ok(value == 0xdeadbeef, "expected value = 0xdeadbeef, got %lu\n", value);

    value = 0xdeadbeef;
    res = SLGetWindowsInformationDWORD(L"Kernel-MUI-Number-Allowed", &value);
    ok(res == S_OK, "expected S_OK, got %lu\n", res);
    ok(value != 0xdeadbeef, "expected value != 0xdeadbeef\n");
}


static void test_SLRegisterWindowsEvent(void)
{
    static const WCHAR policy_changed[] = L"msft:rm/event/policychanged";
    HRESULT (WINAPI *pSLRegisterWindowsEvent)( const WCHAR *, HANDLE );
    HRESULT (WINAPI *pSLUnregisterWindowsEvent)( const WCHAR *, HANDLE );
    HANDLE event;
    HRESULT hr;

    pSLRegisterWindowsEvent = (void *)GetProcAddress( LoadLibraryW( L"slc.dll" ), "SLRegisterWindowsEvent" );
    pSLUnregisterWindowsEvent = (void *)GetProcAddress( GetModuleHandleW( L"slc.dll" ), "SLUnregisterWindowsEvent" );
    if (!pSLRegisterWindowsEvent)
    {
        win_skip( "SLRegisterWindowsEvent is missing\n" );
        return;
    }

    event = CreateEventW( NULL, FALSE, FALSE, NULL );
    hr = pSLRegisterWindowsEvent( NULL, event );
    ok( hr == E_INVALIDARG, "got %#lx\n", hr );
    hr = pSLRegisterWindowsEvent( policy_changed, NULL );
    ok( hr == E_INVALIDARG, "got %#lx\n", hr );
    hr = pSLRegisterWindowsEvent( policy_changed, event );
    todo_wine ok( hr == S_OK, "got %#lx\n", hr );
    hr = pSLUnregisterWindowsEvent( policy_changed, event );
    todo_wine ok( hr == S_OK, "got %#lx\n", hr );
    CloseHandle( event );
}

static void test_SLRegisterEvent(void)
{
    static const WCHAR state_changed[] = L"msft:rm/event/licensingstatechanged";
    static const GUID windows = {0x55c92734, 0xd682, 0x4d71, {0x98, 0x3e, 0xd6, 0xec, 0x3f, 0x16, 0x05, 0x9f}};
    HRESULT (WINAPI *pSLRegisterEvent)( void *, const WCHAR *, const GUID *, HANDLE );
    HRESULT (WINAPI *pSLUnregisterEvent)( void *, const WCHAR *, const GUID *, HANDLE );
    HRESULT (WINAPI *pSLIsWindowsGenuineLocal)( DWORD * );
    HMODULE module = GetModuleHandleW( L"slc.dll" );
    HANDLE event;
    DWORD state;
    HRESULT hr;

    pSLRegisterEvent = (void *)GetProcAddress( module, "SLRegisterEvent" );
    pSLUnregisterEvent = (void *)GetProcAddress( module, "SLUnregisterEvent" );
    pSLIsWindowsGenuineLocal = (void *)GetProcAddress( module, "SLIsWindowsGenuineLocal" );
    if (!pSLRegisterEvent || !pSLIsWindowsGenuineLocal)
    {
        win_skip( "SLRegisterEvent is missing\n" );
        return;
    }

    event = CreateEventW( NULL, FALSE, FALSE, NULL );
    hr = pSLRegisterEvent( NULL, NULL, &windows, event );
    ok( hr == E_INVALIDARG, "got %#lx\n", hr );
    hr = pSLRegisterEvent( NULL, state_changed, NULL, event );
    ok( hr == E_INVALIDARG, "got %#lx\n", hr );
    hr = pSLRegisterEvent( NULL, state_changed, &windows, NULL );
    ok( hr == E_INVALIDARG, "got %#lx\n", hr );
    hr = pSLRegisterEvent( NULL, state_changed, &windows, event );
    todo_wine ok( hr == S_OK, "got %#lx\n", hr );
    hr = pSLUnregisterEvent( NULL, NULL, &windows, event );
    ok( hr == E_INVALIDARG, "got %#lx\n", hr );
    hr = pSLUnregisterEvent( NULL, state_changed, &windows, NULL );
    ok( hr == E_INVALIDARG, "got %#lx\n", hr );
    hr = pSLUnregisterEvent( NULL, state_changed, &windows, event );
    todo_wine ok( hr == S_OK, "got %#lx\n", hr );
    CloseHandle( event );

    hr = pSLIsWindowsGenuineLocal( NULL );
    ok( hr == E_INVALIDARG, "got %#lx\n", hr );
    state = 0xdeadbeef;
    hr = pSLIsWindowsGenuineLocal( &state );
    todo_wine ok( hr == S_OK, "got %#lx\n", hr );
    if (hr == S_OK) ok( state <= 3, "got %lu\n", state );
    else ok( state == 0xdeadbeef, "got %lu\n", state );
}

START_TEST(slc)
{
    test_SLGetWindowsInformationDWORD();
    test_SLRegisterWindowsEvent();
    test_SLRegisterEvent();
}
