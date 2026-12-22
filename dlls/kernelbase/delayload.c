/*
 * Delay-loaded functions that are missing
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

/* A module can delay the loading of a DLL until it calls a function in it. When the DLL or the
 * function doesn't exist, the loader calls DelayLoadFailureHook(). Windows doesn't end the process
 * for the optional parts of the system: the caller gets a function that returns an error, and
 * goes on without the part. That is only possible when the kind of error is known, so there is a
 * list. It has the functions that the shell of Windows 10 imports and Wine doesn't have; the
 * kinds follow from the documentation, and from what the callers do with the results. */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "winternl.h"
#include "wine/exception.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(module);

#ifndef __i386__  /* the called function cleans up the stack there, and has to know the arguments */

enum failure
{
    FAIL_HRESULT,
    FAIL_NTSTATUS,
    FAIL_WIN32,            /* returns an error code */
    FAIL_NOT_IMPLEMENTED,  /* returns this error code, which the caller expects */
    FAIL_ZERO,             /* FALSE, NULL, or no result; sets the last error */
    FAIL_MINUS_ONE,        /* INVALID_HANDLE_VALUE, INSTALLSTATE_UNKNOWN; sets the last error */
    FAIL_TRUE,             /* TRUE means that a check has nothing against it */
};

static LONG_PTR WINAPI return_hresult(void)
{
    return HRESULT_FROM_WIN32( ERROR_PROC_NOT_FOUND );
}

static LONG_PTR WINAPI return_ntstatus(void)
{
    return STATUS_ENTRYPOINT_NOT_FOUND;
}

static LONG_PTR WINAPI return_win32(void)
{
    return ERROR_PROC_NOT_FOUND;
}

static LONG_PTR WINAPI return_not_implemented(void)
{
    return ERROR_CALL_NOT_IMPLEMENTED;
}

static LONG_PTR WINAPI return_zero(void)
{
    SetLastError( ERROR_PROC_NOT_FOUND );
    return 0;
}

static LONG_PTR WINAPI return_minus_one(void)
{
    SetLastError( ERROR_PROC_NOT_FOUND );
    return -1;
}

static LONG_PTR WINAPI return_true(void)
{
    return TRUE;
}

static void *const failure_functions[] =
{
    return_hresult,
    return_ntstatus,
    return_win32,
    return_not_implemented,
    return_zero,
    return_minus_one,
    return_true,
};

struct optional_function
{
    const char *name;
    enum failure failure;
};

/* sorted by name */
static const struct optional_function optional_functions[] =
{
    { "AppIDFreeAttributeString", FAIL_ZERO },
    { "AppXFreeMemory", FAIL_ZERO },
    { "AppXGetPackageCapabilities", FAIL_HRESULT },
    { "AppXGetPackageSid", FAIL_HRESULT },
    { "ApphelpCheckExe", FAIL_TRUE },
    { "AttachVirtualDisk", FAIL_WIN32 },
    { "Bcp47IsValid", FAIL_HRESULT },
    { "CfAbortOperation", FAIL_HRESULT },
    { "CfLockProperties", FAIL_HRESULT },
    { "CfQueryProgress", FAIL_HRESULT },
    { "CfRegisterSyncRoot", FAIL_HRESULT },
    { "CfRetrieveProperties", FAIL_HRESULT },
    { "CfSetPinState", FAIL_HRESULT },
    { "CfStoreProperties", FAIL_HRESULT },
    { "CfUnlockProperties", FAIL_HRESULT },
    { "CfUnregisterSyncRoot", FAIL_HRESULT },
    { "CflFreeBuffer", FAIL_ZERO },
    { "CflGetScenarioData", FAIL_HRESULT },
    { "CheckApplicationInCurrentPackage", FAIL_HRESULT },
    { "CheckTokenCapability", FAIL_ZERO },
    { "CloseState", FAIL_ZERO },
    { "CouldMultiUserAppsBehaviorBePossibleForPackage", FAIL_HRESULT },
    { "CpmcGetContainerId", FAIL_ZERO },
    { "DSCreateSharedFileToken", FAIL_HRESULT },
    { "DSFreeString", FAIL_ZERO },
    { "DSGetSharedFileName", FAIL_HRESULT },
    { "DSGetSharingTokenInformation", FAIL_HRESULT },
    { "DSRemoveSharingToken", FAIL_HRESULT },
    { "DUI70_ElementDestroy", FAIL_ZERO },
    { "DUI70_ElementSetAccRole", FAIL_ZERO },
    { "DUI70_ElementSetAccessible", FAIL_ZERO },
    { "DUI70_ElementSetContentAlign", FAIL_ZERO },
    { "DUI70_ElementSetContentString", FAIL_ZERO },
    { "DUI70_ElementSetID", FAIL_ZERO },
    { "DUI70_RichTextCreate", FAIL_HRESULT },
    { "DUI70_RichTextSetConstrainLayout", FAIL_ZERO },
    { "DavFlushFile", FAIL_WIN32 },
    { "DavGetHTTPFromUNCPath", FAIL_WIN32 },
    { "DavGetUNCFromHTTPPath", FAIL_WIN32 },
    { "DevCreateObjectQueryFromId", FAIL_HRESULT },
    { "DevObjCreateDeviceInfoList", FAIL_MINUS_ONE },
    { "DevObjDestroyDeviceInfoList", FAIL_ZERO },
    { "DevObjEnumDeviceInfo", FAIL_ZERO },
    { "DevObjEnumDeviceInterfaces", FAIL_ZERO },
    { "DevObjGetClassDevs", FAIL_ZERO },
    { "DevObjGetDeviceInterfaceDetail", FAIL_ZERO },
    { "DevObjGetDeviceProperty", FAIL_ZERO },
    { "DevObjOpenDeviceInfo", FAIL_ZERO },
    { "DevObjOpenDeviceInterface", FAIL_ZERO },
    { "DevSetObjectProperties", FAIL_HRESULT },
    { "DidAppSurviveOSUpgradeForUser", FAIL_HRESULT },
    { "DsGetDcNameW", FAIL_WIN32 },
    { "DuplicateEncryptionInfoFile", FAIL_WIN32 },
    { "EdpAllowFileAccessForProcess", FAIL_HRESULT },
    { "EdpAuditLogApplicationGenerated", FAIL_HRESULT },
    { "EdpAuditLogDataCopied", FAIL_HRESULT },
    { "EdpPlatform_ShowDialog", FAIL_HRESULT },
    { "EdpPlatform_ShowUI", FAIL_HRESULT },
    { "EdpSetCredServiceInfo", FAIL_HRESULT },
    { "EdpUnprotectFile", FAIL_WIN32 },
    { "EdpWriteLogSiteLearningEvents", FAIL_HRESULT },
    { "EfsClientDecryptFile", FAIL_WIN32 },
    { "EfsClientFreeKeyInfo", FAIL_ZERO },
    { "EfsClientGetKeyInfo", FAIL_WIN32 },
    { "EfsDetail", FAIL_ZERO },
    { "EfsUIUtilPromptForPinDialog", FAIL_HRESULT },
    { "EfsUIUtilSelectCard", FAIL_HRESULT },
    { "EfsUtilGetCurrentKey", FAIL_WIN32 },
    { "EncryptedFileKeyInfo", FAIL_WIN32 },
    { "EnterpriseDataGetStatus", FAIL_HRESULT },
    { "EnterpriseDataProtect", FAIL_HRESULT },
    { "EnumEnabledLayoutOrTipPrivate", FAIL_HRESULT },
    { "FetchLanguageOverlayPackageForFirstLogon", FAIL_HRESULT },
    { "FormatApplicationUserModelId", FAIL_WIN32 },
    { "FreeEncryptedFileKeyInfo", FAIL_ZERO },
    { "FreeEncryptionCertificateHashList", FAIL_ZERO },
    { "FreeIdentityProtectorList", FAIL_ZERO },
    { "GetAppInventory", FAIL_HRESULT },
    { "GetCompositionEditionForVirtualEdition", FAIL_HRESULT },
    { "GetDefaultScaleFactor", FAIL_ZERO },
    { "GetEnterpriseIdForNetworkPath", FAIL_HRESULT },
    { "GetInheritanceSourceW", FAIL_WIN32 },
    { "GetMediaComponentPackageInfo", FAIL_HRESULT },
    { "GetMediaExtensionCommunicationFactory", FAIL_HRESULT },
    { "GetOverlayFilePath", FAIL_WIN32 },
    { "GetPackageExecutionContextForPackageByFullName", FAIL_HRESULT },
    { "GetPackageFamilyNameFromProgId", FAIL_HRESULT },
    { "GetPackageFullNameFromToken", FAIL_WIN32 },
    { "GetPackageStatusForUser", FAIL_WIN32 },
    { "GetPublisherCacheFolder", FAIL_ZERO },
    { "GetSharedLocalFolder", FAIL_ZERO },
    { "GetStateSettingsFolder", FAIL_ZERO },
    { "GetSystemDefaultPackageForFileExtension", FAIL_HRESULT },
    { "GetVirtualDiskPhysicalPath", FAIL_WIN32 },
    { "InstallLayoutOrTip", FAIL_ZERO },
    { "IsDolbyLicenseCheckSkippedOnCurrentPlatform", FAIL_ZERO },
    { "IsFileSupportedByWDAG", FAIL_ZERO },
    { "IsFileTrustedEx", FAIL_HRESULT },
    { "IsLicenseValidForPackage", FAIL_HRESULT },
    { "IsWDAGEnabledForApps", FAIL_HRESULT },
    { "IsWDAGEnabledForEdge", FAIL_HRESULT },
    { "LoadProfileExtender", FAIL_HRESULT },
    { "LogonUserExExW", FAIL_ZERO },
    { "LsaLookupClose", FAIL_NTSTATUS },
    { "LsaLookupFreeMemory", FAIL_NTSTATUS },
    { "LsaLookupGetDomainInfo", FAIL_NTSTATUS },
    { "LsaLookupOpenLocalPolicy", FAIL_NTSTATUS },
    { "MakeAbsoluteSD2", FAIL_ZERO },
    { "MappingFreePropertyBag", FAIL_HRESULT },
    { "MappingGetServices", FAIL_HRESULT },
    { "MappingRecognizeText", FAIL_HRESULT },
    { "NdfCloseIncident", FAIL_HRESULT },
    { "NdfCreateWebIncident", FAIL_HRESULT },
    { "NdfExecuteDiagnosis", FAIL_HRESULT },
    { "NetConnectionEnum", FAIL_WIN32 },
    { "NetShareSetInfo", FAIL_WIN32 },
    { "NetpDomainJoinLicensingCheck", FAIL_WIN32 },
    { "NetpwNameValidate", FAIL_WIN32 },
    { "NetworkIsolationDiagnoseConnectFailureAndGetInfo", FAIL_HRESULT },
    { "NetworkIsolationGetEnterpriseId", FAIL_WIN32 },
    { "NotifyUILanguageChange", FAIL_ZERO },
    { "OfflineFilesQueryStatus", FAIL_WIN32 },
    { "OfflineFilesQueryStatusEx", FAIL_WIN32 },
    { "OfflineFilesStart", FAIL_WIN32 },
    { "PackageSidFromFamilyName", FAIL_HRESULT },
    { "PowerReadACValue", FAIL_WIN32 },
    { "PowerReadDCValueIndex", FAIL_WIN32 },
    { "ProtectFileToIdentity", FAIL_HRESULT },
    { "PsmQueryBackgroundActivationType", FAIL_HRESULT },
    { "QueryIdentityProtectors", FAIL_HRESULT },
    { "QueryUserToken", FAIL_ZERO },
    { "QueryUsersOnEncryptedFile", FAIL_WIN32 },
    { "QueryWin32SubsystemHost", FAIL_ZERO },
    { "RecordDiagnosticsError", FAIL_HRESULT },
    { "ResetStoragePolicySettings", FAIL_HRESULT },
    { "RoGetBufferMarshaler", FAIL_HRESULT },
    { "RoReportCapabilityCheckFailure", FAIL_HRESULT },
    { "RpcBindingBind", FAIL_WIN32 },
    { "RpcBindingCreateW", FAIL_WIN32 },
    { "SHGetKnownFolderPath_Extension", FAIL_HRESULT },
    { "SHKnownFolderFromCSIDL_Extension", FAIL_HRESULT },
    { "SRCacheContext_Close", FAIL_ZERO },
    { "SRCacheContext_EnumerateData", FAIL_HRESULT },
    { "SRCacheContext_GetField_UInt32", FAIL_HRESULT },
    { "SRCacheContext_Open", FAIL_HRESULT },
    { "SRCacheManager_Close", FAIL_ZERO },
    { "SRCacheManager_Open", FAIL_HRESULT },
    { "SRCache_AllocStringBuffer", FAIL_ZERO },
    { "SRCache_Free", FAIL_ZERO },
    { "SRDictionaryToPropertySet", FAIL_HRESULT },
    { "SafeOpenPromptForShellExec", FAIL_NOT_IMPLEMENTED },
    { "SaferGetLevelInformation", FAIL_ZERO },
    { "SaferRecordEventLogEntry", FAIL_ZERO },
    { "SamCloseHandle", FAIL_NTSTATUS },
    { "SamConnect", FAIL_NTSTATUS },
    { "SamDeleteUser", FAIL_NTSTATUS },
    { "SamEnumerateUsersInDomain2", FAIL_NTSTATUS },
    { "SamFreeMemory", FAIL_NTSTATUS },
    { "SamLookupNamesInDomain2", FAIL_NTSTATUS },
    { "SamOpenDomain", FAIL_NTSTATUS },
    { "SamOpenUser", FAIL_NTSTATUS },
    { "SamQueryInformationUser", FAIL_NTSTATUS },
    { "SamRidToSid", FAIL_NTSTATUS },
    { "SebCreateKnownFoldersChangedEvent", FAIL_NTSTATUS },
    { "SebCreateOEMPreInstallEvent", FAIL_NTSTATUS },
    { "SebDeleteEvent", FAIL_NTSTATUS },
    { "SebSignalOEMPreInstallEvent", FAIL_NTSTATUS },
    { "SetStoragePolicySettings", FAIL_HRESULT },
    { "SharedLocalIsEnabled", FAIL_ZERO },
    { "SrpGetAllowedEnterprises", FAIL_HRESULT },
    { "SrpGetAppxFqbnFromPackageFullName", FAIL_HRESULT },
    { "SrpInheritEnterpriseContext", FAIL_HRESULT },
    { "SrpIsTokenService", FAIL_HRESULT },
    { "SrpRestoreEnterpriseContext", FAIL_ZERO },
    { "SspiValidateAuthIdentity", FAIL_WIN32 },
    { "TextInputHostGetCurrent", FAIL_HRESULT },
    { "TriggerStoragePolicies", FAIL_HRESULT },
    { "TryGetHrtfProcessingLimits", FAIL_HRESULT },
    { "UMgrEnumerateSessionUsers", FAIL_HRESULT },
    { "UMgrFreeSessionUsers", FAIL_ZERO },
    { "UMgrGetConstrainedUserToken", FAIL_HRESULT },
    { "UMgrOpenProcessHandleForAccess", FAIL_HRESULT },
    { "UMgrOpenProcessTokenForQuery", FAIL_HRESULT },
    { "UMgrQueryUserContext", FAIL_HRESULT },
    { "UMgrQueryUserToken", FAIL_HRESULT },
    { "UiaProviderForNonClient", FAIL_HRESULT },
    { "UnloadProfileExtender", FAIL_ZERO },
    { "WGIGetCurrentInputLanguage", FAIL_HRESULT },
    { "WGIGetDefaultInputMethodForLanguage", FAIL_HRESULT },
    { "WGIIsImeScript", FAIL_ZERO },
    { "WGIUpdateGlobalSpellerKey", FAIL_HRESULT },
    { "WNetFormatNetworkNameW", FAIL_WIN32 },
    { "WNetGetConnection3W", FAIL_WIN32 },
    { "WNetGetProviderTypeW", FAIL_WIN32 },
    { "WNetRestoreSingleConnectionW", FAIL_WIN32 },
    { "WPDeveloperAppAllowed", FAIL_ZERO },
    { "WTGetSignatureInfo", FAIL_HRESULT },
};

static const struct
{
    const char *dll;       /* API sets without the version */
    WORD ordinal;
    enum failure failure;
}
optional_ordinals[] =
{
    { "devmgr.dll", 20, FAIL_ZERO },
    { "dwmapi.dll", 106, FAIL_HRESULT },
    { "dwmapi.dll", 131, FAIL_HRESULT },
    { "ext-ms-win-ntuser-private", 2529, FAIL_ZERO },
    { "iertutil.dll", 765, FAIL_HRESULT },
    { "iertutil.dll", 774, FAIL_ZERO },
    { "iertutil.dll", 775, FAIL_ZERO },
    { "iertutil.dll", 779, FAIL_ZERO },
    { "iertutil.dll", 781, FAIL_ZERO },
    { "msiltcfg.dll", 3, FAIL_ZERO },
    { "msiltcfg.dll", 6, FAIL_MINUS_ONE },
    { "shdocvw.dll", 141, FAIL_ZERO },
    { "shdocvw.dll", 160, FAIL_ZERO },
    { "comctl32.dll", 381, FAIL_HRESULT },
    { "urlmon.dll", 103, FAIL_HRESULT },
    { "urlmon.dll", 104, FAIL_HRESULT },
    { "urlmon.dll", 105, FAIL_HRESULT },
    { "urlmon.dll", 503, FAIL_HRESULT },
    { "urlmon.dll", 504, FAIL_HRESULT },
};

static int __cdecl compare_function( const void *key, const void *entry )
{
    return strcmp( key, ((const struct optional_function *)entry)->name );
}

static FARPROC get_failure_function( const char *dll, const char *function )
{
    const struct optional_function *entry;
    unsigned int i;

    if (!IS_INTRESOURCE(function))
    {
        entry = bsearch( function, optional_functions, ARRAY_SIZE(optional_functions),
                         sizeof(*optional_functions), compare_function );
        return entry ? failure_functions[entry->failure] : NULL;
    }
    for (i = 0; i < ARRAY_SIZE(optional_ordinals); i++)
        if (optional_ordinals[i].ordinal == LOWORD(function) &&
            !_strnicmp( optional_ordinals[i].dll, dll, strlen( optional_ordinals[i].dll )))
            return failure_functions[optional_ordinals[i].failure];
    return NULL;
}

#else

static FARPROC get_failure_function( const char *dll, const char *function )
{
    return NULL;
}

#endif

/***********************************************************************
 *	DelayLoadFailureHook   (kernelbase.@)
 */
FARPROC WINAPI DECLSPEC_HOTPATCH DelayLoadFailureHook( LPCSTR name, LPCSTR function )
{
    ULONG_PTR args[2];
    FARPROC ret;

    if ((ret = get_failure_function( name, function )))
    {
        if (IS_INTRESOURCE(function)) FIXME( "%s.%u is missing, it will fail\n", name, LOWORD(function) );
        else FIXME( "%s.%s is missing, it will fail\n", name, function );
        return ret;
    }

    if ((ULONG_PTR)function >> 16)
        ERR( "failed to delay load %s.%s\n", name, function );
    else
        ERR( "failed to delay load %s.%u\n", name, LOWORD(function) );
    args[0] = (ULONG_PTR)name;
    args[1] = (ULONG_PTR)function;
    RaiseException( EXCEPTION_WINE_STUB, EXCEPTION_NONCONTINUABLE, 2, args );
    return NULL;
}
