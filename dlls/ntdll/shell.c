/*
 * Undocumented functions that the shell of Windows 10 uses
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

#include <stdarg.h>
#include <string.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winternl.h"
#include "ntdll_misc.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(ntdll);

typedef struct
{
    void  *Buffer;
    void  *StaticBuffer;
    SIZE_T Size;
    SIZE_T StaticSize;
    SIZE_T ReservedForAllocatedSize;
    void  *ReservedForIMalloc;
} RTL_BUFFER;

typedef struct
{
    UNICODE_STRING String;
    RTL_BUFFER     ByteBuffer;
    WCHAR          MinimumStaticBufferForTerminalNul;
} RTL_UNICODE_STRING_BUFFER;

#define RTL_SKIP_BUFFER_COPY  0x00000001

/***********************************************************************
 *           RtlpEnsureBufferSize   (NTDLL.@)
 */
NTSTATUS WINAPI RtlpEnsureBufferSize( ULONG flags, RTL_BUFFER *buffer, SIZE_T size )
{
    void *ptr;

    TRACE( "(%#lx, %p, %Iu)\n", flags, buffer, size );

    if (!buffer || (flags & ~RTL_SKIP_BUFFER_COPY)) return STATUS_INVALID_PARAMETER;
    if (size <= buffer->Size) return STATUS_SUCCESS;

    if (!buffer->Buffer && buffer->StaticBuffer && size <= buffer->StaticSize)
    {
        buffer->Buffer = buffer->StaticBuffer;
        buffer->Size = size;
        return STATUS_SUCCESS;
    }
    if (!(ptr = RtlAllocateHeap( GetProcessHeap(), 0, size ))) return STATUS_NO_MEMORY;
    if (buffer->Buffer)
    {
        if (!(flags & RTL_SKIP_BUFFER_COPY)) memcpy( ptr, buffer->Buffer, buffer->Size );
        if (buffer->Buffer != buffer->StaticBuffer) RtlFreeHeap( GetProcessHeap(), 0, buffer->Buffer );
    }
    buffer->Buffer = ptr;
    buffer->Size = size;
    return STATUS_SUCCESS;
}

/***********************************************************************
 *           RtlNtPathNameToDosPathName   (NTDLL.@)
 *
 * Removes the NT prefix of a path in place.
 */
NTSTATUS WINAPI RtlNtPathNameToDosPathName( ULONG flags, RTL_UNICODE_STRING_BUFFER *path,
                                            ULONG *disposition, WCHAR **file_part )
{
    enum { AMBIGUOUS = 1, UNC, DRIVE, ALREADY_DOS };
    ULONG type = AMBIGUOUS, len, skip = 0;
    WCHAR *str;

    TRACE( "(%#lx, %s, %p, %p)\n", flags, path ? debugstr_us(&path->String) : "(null)", disposition, file_part );

    if (disposition) *disposition = 0;
    if (file_part) *file_part = NULL;
    if (flags || !path) return STATUS_INVALID_PARAMETER;

    str = path->String.Buffer;
    len = path->String.Length / sizeof(WCHAR);
    if (len >= 4 && !wcsncmp( str, L"\\??\\", 4 ))
    {
        if (len >= 8 && !wcsnicmp( str + 4, L"UNC\\", 4 ))
        {
            type = UNC;
            skip = 6;
            str[6] = '\\';   /* the second one is str[7] */
        }
        else if (len >= 6 && str[5] == ':')
        {
            type = DRIVE;
            skip = 4;
        }
    }
    else if ((len >= 2 && str[1] == ':') || (len >= 2 && str[0] == '\\' && str[1] == '\\')) type = ALREADY_DOS;

    if (skip)
    {
        len -= skip;
        memmove( str, str + skip, len * sizeof(WCHAR) );
        str[len] = 0;
        path->String.Length = len * sizeof(WCHAR);
    }
    if (disposition) *disposition = type;
    if (file_part && len)
    {
        WCHAR *p = str + len;
        while (p > str && p[-1] != '\\' && p[-1] != '/') p--;
        if (p < str + len) *file_part = p;
    }
    return STATUS_SUCCESS;
}

/***********************************************************************
 *           RtlSetEnvironmentVar   (NTDLL.@)
 */
NTSTATUS WINAPI RtlSetEnvironmentVar( WCHAR **env, const WCHAR *name, SIZE_T name_len,
                                      const WCHAR *value, SIZE_T value_len )
{
    UNICODE_STRING name_str, value_str;

    if (name_len > 0x7fff || value_len > 0x7fff) return STATUS_INVALID_PARAMETER;
    name_str.Buffer = (WCHAR *)name;
    name_str.Length = name_str.MaximumLength = name_len * sizeof(WCHAR);
    value_str.Buffer = (WCHAR *)value;
    value_str.Length = value_str.MaximumLength = value_len * sizeof(WCHAR);
    return RtlSetEnvironmentVariable( env, &name_str, value ? &value_str : NULL );
}

/***********************************************************************
 *           LdrResSearchResource   (NTDLL.@)
 */
NTSTATUS WINAPI LdrResSearchResource( void *module, const ULONG_PTR *ids, ULONG count, ULONG flags,
                                      void **resource, ULONG_PTR *size, WCHAR *language, ULONG *language_len )
{
    const IMAGE_RESOURCE_DATA_ENTRY *entry;
    LDR_RESOURCE_INFO info;
    NTSTATUS status;
    void *ptr;
    ULONG len;

    TRACE( "(%p, %p, %lu, %#lx, %p, %p, %p, %p)\n", module, ids, count, flags, resource, size,
           language, language_len );

    if (!module || !ids || count < 2) return STATUS_INVALID_PARAMETER;
    info.Type = ids[0];
    info.Name = ids[1];
    info.Language = count > 2 ? ids[2] : 0;
    if ((status = LdrFindResource_U( module, &info, 3, &entry ))) return status;
    if ((status = LdrAccessResource( module, entry, &ptr, &len ))) return status;
    if (resource) *resource = ptr;
    if (size) *size = len;
    if (language && language_len && *language_len) *language = 0;
    if (language_len) *language_len = 0;
    return STATUS_SUCCESS;
}

/***********************************************************************
 *           RtlReportExceptionEx   (NTDLL.@)
 */
NTSTATUS WINAPI RtlReportExceptionEx( EXCEPTION_RECORD *rec, CONTEXT *context, ULONG flags, LARGE_INTEGER *timeout )
{
    FIXME( "(%p, %p, %#lx, %p): stub\n", rec, context, flags, timeout );
    return STATUS_NOT_IMPLEMENTED;
}

/***********************************************************************
 *           EtwCheckCoverage   (NTDLL.@)
 */
BOOLEAN WINAPI EtwCheckCoverage( const char *tag )
{
    return FALSE;
}

/***********************************************************************
 *           RtlGetAppContainerSidType   (NTDLL.@)
 */
NTSTATUS WINAPI RtlGetAppContainerSidType( PSID sid, ULONG *type )
{
    TRACE( "(%p, %p)\n", sid, type );

    if (!type) return STATUS_INVALID_PARAMETER;
    *type = 0;  /* not an app container */
    return STATUS_SUCCESS;
}

/***********************************************************************
 *           RtlGetAppContainerParent   (NTDLL.@)
 */
NTSTATUS WINAPI RtlGetAppContainerParent( PSID sid, PSID *parent )
{
    TRACE( "(%p, %p)\n", sid, parent );

    if (parent) *parent = NULL;
    return STATUS_INVALID_PARAMETER;
}

/***********************************************************************
 *           RtlSetProxiedProcessId   (NTDLL.@)
 *
 * For processes that act for another one; returns the previous value.
 */
ULONG WINAPI RtlSetProxiedProcessId( ULONG pid )
{
    TRACE( "(%#lx)\n", pid );
    return 0;
}

/* The kernel can store in a file with which trust its signature was checked. Nothing here does. */

/***********************************************************************
 *           NtGetCachedSigningLevel   (NTDLL.@)
 *           ZwGetCachedSigningLevel   (NTDLL.@)
 */
NTSTATUS WINAPI NtGetCachedSigningLevel( HANDLE file, ULONG *flags, BYTE *level, BYTE *thumbprint,
                                         ULONG *thumbprint_size, ULONG *algorithm )
{
    TRACE( "(%p)\n", file );
    return STATUS_NOT_FOUND;
}

/***********************************************************************
 *           NtSetCachedSigningLevel   (NTDLL.@)
 *           ZwSetCachedSigningLevel   (NTDLL.@)
 */
NTSTATUS WINAPI NtSetCachedSigningLevel( ULONG flags, BYTE level, HANDLE *files, ULONG count, HANDLE target )
{
    TRACE( "(%#lx, %u, %p, %lu, %p)\n", flags, level, files, count, target );
    return STATUS_NOT_SUPPORTED;
}

/***********************************************************************
 *           NtCompareSigningLevels   (NTDLL.@)
 *           ZwCompareSigningLevels   (NTDLL.@)
 */
NTSTATUS WINAPI NtCompareSigningLevels( BYTE first, BYTE second )
{
    TRACE( "(%u, %u)\n", first, second );
    return first >= second ? STATUS_SUCCESS : STATUS_INVALID_IMAGE_HASH;
}

/***********************************************************************
 *           NtQuerySecurityAttributesToken   (NTDLL.@)
 *           ZwQuerySecurityAttributesToken   (NTDLL.@)
 */
NTSTATUS WINAPI NtQuerySecurityAttributesToken( HANDLE token, UNICODE_STRING *attributes, ULONG count,
                                                void *buffer, ULONG size, ULONG *ret_size )
{
    TRACE( "(%p, %p, %lu, %p, %lu, %p)\n", token, attributes, count, buffer, size, ret_size );

    if (ret_size) *ret_size = 0;
    return STATUS_NOT_FOUND;
}
