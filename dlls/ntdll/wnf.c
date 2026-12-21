/*
 * Windows Notification Facility (WNF), user-mode side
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

/*
 * Model: every state name exists and holds no data (change stamp 0).
 * Subscriptions succeed but never fire; published data is dropped.
 * That is what a component sees on Windows before anything publishes.
 */

#include <stdarg.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winternl.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wnf);

typedef ULONGLONG WNF_STATE_NAME;   /* two ULONGs, passed by value */
typedef ULONG WNF_CHANGE_STAMP;
typedef GUID WNF_TYPE_ID;

typedef NTSTATUS (WINAPI *WNF_USER_CALLBACK)( WNF_STATE_NAME name, WNF_CHANGE_STAMP stamp,
                                              WNF_TYPE_ID *type, void *context,
                                              const void *buffer, ULONG size );

struct wnf_subscription
{
    WNF_STATE_NAME name;
};

/***********************************************************************
 *              NtQueryWnfStateData   (NTDLL.@)
 *              ZwQueryWnfStateData   (NTDLL.@)
 */
NTSTATUS WINAPI NtQueryWnfStateData( const WNF_STATE_NAME *name, const WNF_TYPE_ID *type,
                                     const void *scope, WNF_CHANGE_STAMP *stamp,
                                     void *buffer, ULONG *size )
{
    TRACE( "(%s, %p, %p, %p, %p, %p)\n", name ? wine_dbgstr_longlong( *name ) : "(null)",
           type, scope, stamp, buffer, size );

    if (!name || !stamp || !size) return STATUS_INVALID_PARAMETER;
    *stamp = 0;
    *size = 0;
    return STATUS_SUCCESS;
}

/***********************************************************************
 *              RtlQueryWnfStateData   (NTDLL.@)
 */
NTSTATUS WINAPI RtlQueryWnfStateData( WNF_CHANGE_STAMP *stamp, WNF_STATE_NAME name,
                                      WNF_USER_CALLBACK callback, void *context, WNF_TYPE_ID *type )
{
    TRACE( "(%p, %s, %p, %p, %p)\n", stamp, wine_dbgstr_longlong( name ), callback, context, type );

    if (stamp) *stamp = 0;
    if (!callback) return STATUS_SUCCESS;
    return callback( name, 0, type, context, NULL, 0 );
}

/***********************************************************************
 *              RtlPublishWnfStateData   (NTDLL.@)
 */
NTSTATUS WINAPI RtlPublishWnfStateData( WNF_STATE_NAME name, const WNF_TYPE_ID *type,
                                        const void *buffer, ULONG size, const void *scope )
{
    TRACE( "(%s, %p, %p, %lu, %p): dropped\n", wine_dbgstr_longlong( name ), type, buffer, size, scope );
    return STATUS_SUCCESS;
}

/***********************************************************************
 *              RtlSubscribeWnfStateChangeNotification   (NTDLL.@)
 */
NTSTATUS WINAPI RtlSubscribeWnfStateChangeNotification( void **subscription, WNF_STATE_NAME name,
                                                        WNF_CHANGE_STAMP stamp, WNF_USER_CALLBACK callback,
                                                        void *context, const WNF_TYPE_ID *type,
                                                        ULONG group, ULONG flags )
{
    struct wnf_subscription *sub;

    TRACE( "(%p, %s, %lu, %p, %p, %p, %lu, %#lx)\n", subscription, wine_dbgstr_longlong( name ),
           stamp, callback, context, type, group, flags );

    if (!subscription) return STATUS_INVALID_PARAMETER;
    if (!(sub = RtlAllocateHeap( GetProcessHeap(), 0, sizeof(*sub) ))) return STATUS_NO_MEMORY;
    sub->name = name;
    *subscription = sub;
    return STATUS_SUCCESS;
}

/***********************************************************************
 *              RtlUnsubscribeWnfStateChangeNotification   (NTDLL.@)
 */
NTSTATUS WINAPI RtlUnsubscribeWnfStateChangeNotification( void *subscription )
{
    TRACE( "(%p)\n", subscription );

    RtlFreeHeap( GetProcessHeap(), 0, subscription );
    return STATUS_SUCCESS;
}

/***********************************************************************
 *              RtlUnsubscribeWnfNotificationWaitForCompletion   (NTDLL.@)
 */
NTSTATUS WINAPI RtlUnsubscribeWnfNotificationWaitForCompletion( void *subscription )
{
    return RtlUnsubscribeWnfStateChangeNotification( subscription );
}

/***********************************************************************
 *              RtlEqualWnfChangeStamps   (NTDLL.@)
 */
BOOLEAN WINAPI RtlEqualWnfChangeStamps( WNF_CHANGE_STAMP stamp1, WNF_CHANGE_STAMP stamp2 )
{
    return stamp1 == stamp2;
}

/***********************************************************************
 *              NtUpdateWnfStateData   (NTDLL.@)
 *              ZwUpdateWnfStateData   (NTDLL.@)
 */
NTSTATUS WINAPI NtUpdateWnfStateData( const WNF_STATE_NAME *name, const void *buffer, ULONG size,
                                      const WNF_TYPE_ID *type, const void *scope, WNF_CHANGE_STAMP stamp,
                                      ULONG check_stamp )
{
    if (!name) return STATUS_INVALID_PARAMETER;
    return RtlPublishWnfStateData( *name, type, buffer, size, scope );
}

/***********************************************************************
 *              RtlQueryWnfMetaNotification   (NTDLL.@)
 */
NTSTATUS WINAPI RtlQueryWnfMetaNotification( WNF_STATE_NAME name, ULONG info, const void *scope,
                                             void *buffer, ULONG size )
{
    TRACE( "(%s, %lu, %p, %p, %lu)\n", wine_dbgstr_longlong( name ), info, scope, buffer, size );
    return STATUS_NOT_SUPPORTED;
}

/***********************************************************************
 *              RtlWaitForWnfMetaNotification   (NTDLL.@)
 */
NTSTATUS WINAPI RtlWaitForWnfMetaNotification( WNF_STATE_NAME name, ULONG info, const void *scope,
                                               void *callback, void *context )
{
    TRACE( "(%s, %lu, %p, %p, %p)\n", wine_dbgstr_longlong( name ), info, scope, callback, context );
    return STATUS_NOT_SUPPORTED;
}
