/*
 * Win32 5.1 msstyles theme format
 *
 * Copyright (C) 2003 Kevin Koltzau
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
#include "wingdi.h"
#include "winuser.h"
#include "winnls.h"
#include "vfwmsgs.h"
#include "uxtheme.h"
#include "vssym32.h"

#include <png.h>

#include "msstyles.h"

#include "wine/exception.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(uxtheme);

/***********************************************************************
 * Defines and global variables
 */

static BOOL MSSTYLES_GetNextInteger(LPCWSTR lpStringStart, LPCWSTR lpStringEnd, LPCWSTR *lpValEnd, int *value);
static BOOL MSSTYLES_GetNextLong(LPCWSTR lpStringStart, LPCWSTR lpStringEnd, LPCWSTR *lpValEnd, LONG *value);
static BOOL MSSTYLES_GetNextToken(LPCWSTR lpStringStart, LPCWSTR lpStringEnd, LPCWSTR *lpValEnd, LPWSTR lpBuff, DWORD buffSize);
static void MSSTYLES_ParseThemeIni(PTHEME_FILE tf, BOOL setMetrics);
static void MSSTYLES_ParseCompiledTheme(PTHEME_FILE tf, BOOL setMetrics);
static void parse_app_class_name(LPCWSTR name, LPWSTR app_name, LPWSTR class_name);
static HRESULT MSSTYLES_GetFont (LPCWSTR lpStringStart, LPCWSTR lpStringEnd, LPCWSTR *lpValEnd, LOGFONTW* logfont);

#define MSSTYLES_VERSION 0x0003
#define MSSTYLES_VERSION_COMPILED 0x0004

#define THEME_CLASS_SIGNATURE 0x12bc6d83

static PTHEME_FILE tfActiveTheme;

/***********************************************************************/

/**********************************************************************
 *      MSSTYLES_OpenThemeFile
 *
 * Load and validate a theme
 *
 * PARAMS
 *     lpThemeFile         Path to theme file to load
 *     pszColorName        Color name wanted, can be NULL
 *     pszSizeName         Size name wanted, can be NULL
 *
 * NOTES
 * If pszColorName or pszSizeName are NULL, the default color/size will be used.
 * If one/both are provided, they are validated against valid color/sizes and if
 * a match is not found, the function fails.
 */
HRESULT MSSTYLES_OpenThemeFile(LPCWSTR lpThemeFile, LPCWSTR pszColorName, LPCWSTR pszSizeName, PTHEME_FILE *tf)
{
    HMODULE hTheme;
    HRSRC hrsc;
    HRESULT hr = S_OK;

    WORD version;
    DWORD versize;
    LPWSTR pszColors;
    LPWSTR pszSelectedColor = NULL;
    LPWSTR pszSizes;
    LPWSTR pszSelectedSize = NULL;
    LPWSTR tmp;

    TRACE("Opening %s\n", debugstr_w(lpThemeFile));

    hTheme = LoadLibraryExW(lpThemeFile, NULL, LOAD_LIBRARY_AS_DATAFILE);

    /* Validate that this is really a theme */
    if(!hTheme) {
        hr = HRESULT_FROM_WIN32(GetLastError());
        goto invalid_theme;
    }
    if(!(hrsc = FindResourceW(hTheme, MAKEINTRESOURCEW(1), L"PACKTHEM_VERSION"))) {
        TRACE("No version resource found\n");
        hr = HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);
        goto invalid_theme;
    }
    if((versize = SizeofResource(hTheme, hrsc)) != 2)
    {
        TRACE("Version resource found, but wrong size: %ld\n", versize);
        hr = HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);
        goto invalid_theme;
    }
    version = *(WORD*)LoadResource(hTheme, hrsc);
    if (version == MSSTYLES_VERSION_COMPILED)
    {
        /* There is only one color and size. Their names are those that Windows uses for its default theme. */
        if ((pszColorName && lstrcmpiW(pszColorName, L"NormalColor")) ||
            (pszSizeName && lstrcmpiW(pszSizeName, L"NormalSize")))
        {
            hr = E_PROP_ID_UNSUPPORTED;
            goto invalid_theme;
        }
        *tf = calloc(1, sizeof(THEME_FILE));
        (*tf)->hTheme = hTheme;
        GetFullPathNameW(lpThemeFile, MAX_PATH, (*tf)->szThemeFile, NULL);
        (*tf)->pszAvailColors = (*tf)->pszSelectedColor = (WCHAR *)L"NormalColor\0";
        (*tf)->pszAvailSizes = (*tf)->pszSelectedSize = (WCHAR *)L"NormalSize\0";
        (*tf)->compiled = TRUE;
        (*tf)->refcount = 1;
        return S_OK;
    }
    if(version != MSSTYLES_VERSION)
    {
        TRACE("Version of theme file is unsupported: 0x%04x\n", version);
        hr = HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);
        goto invalid_theme;
    }

    if(!(hrsc = FindResourceW(hTheme, MAKEINTRESOURCEW(1), L"COLORNAMES"))) {
        TRACE("Color names resource not found\n");
        hr = HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);
        goto invalid_theme;
    }
    pszColors = LoadResource(hTheme, hrsc);

    if(!(hrsc = FindResourceW(hTheme, MAKEINTRESOURCEW(1), L"SIZENAMES"))) {
        TRACE("Size names resource not found\n");
        hr = HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);
        goto invalid_theme;
    }
    pszSizes = LoadResource(hTheme, hrsc);

    /* Validate requested color against what's available from the theme */
    if(pszColorName) {
        tmp = pszColors;
        while(*tmp) {
            if(!lstrcmpiW(pszColorName, tmp)) {
                pszSelectedColor = tmp;
                break;
            }
            tmp += lstrlenW(tmp)+1;
        }
    }
    else
        pszSelectedColor = pszColors; /* Use the default color */

    /* Validate requested size against what's available from the theme */
    if(pszSizeName) {
        tmp = pszSizes;
        while(*tmp) {
            if(!lstrcmpiW(pszSizeName, tmp)) {
                pszSelectedSize = tmp;
                break;
            }
            tmp += lstrlenW(tmp)+1;
        }
    }
    else
        pszSelectedSize = pszSizes; /* Use the default size */

    if(!pszSelectedColor || !pszSelectedSize) {
        TRACE("Requested color/size (%s/%s) not found in theme\n",
              debugstr_w(pszColorName), debugstr_w(pszSizeName));
        hr = E_PROP_ID_UNSUPPORTED;
        goto invalid_theme;
    }

    *tf = calloc(1, sizeof(THEME_FILE));
    (*tf)->hTheme = hTheme;
    
    GetFullPathNameW(lpThemeFile, MAX_PATH, (*tf)->szThemeFile, NULL);
    
    (*tf)->pszAvailColors = pszColors;
    (*tf)->pszAvailSizes = pszSizes;
    (*tf)->pszSelectedColor = pszSelectedColor;
    (*tf)->pszSelectedSize = pszSelectedSize;
    (*tf)->refcount = 1;
    return S_OK;

invalid_theme:
    *tf = NULL;
    if(hTheme) FreeLibrary(hTheme);
    return hr;
}

/***********************************************************************
 *      MSSTYLES_CloseThemeFile
 *
 * Close theme file and free resources
 */
void MSSTYLES_CloseThemeFile(PTHEME_FILE tf)
{
    LONG refcount;

    if(tf) {
        refcount = InterlockedDecrement(&tf->refcount);
        if (!refcount)
        {
            if(tf->hTheme) FreeLibrary(tf->hTheme);
            if(tf->classes) {
                while(tf->classes) {
                    PTHEME_CLASS pcls = tf->classes;
                    tf->classes = pcls->next;
                    while(pcls->partstate) {
                        PTHEME_PARTSTATE ps = pcls->partstate;

                        while(ps->properties) {
                            PTHEME_PROPERTY prop = ps->properties;
                            ps->properties = prop->next;
                            free(prop);
                        }

                        pcls->partstate = ps->next;
                        free(ps);
                    }
                    pcls->signature = 0;
                    free(pcls);
                }
            }
            while (tf->images)
            {
                PTHEME_IMAGE img = tf->images;
                tf->images = img->next;
                DeleteObject (img->image);
                free(img);
            }
            while (tf->metrics)
            {
                PTHEME_PROPERTY prop = tf->metrics;
                tf->metrics = prop->next;
                free(prop);
            }
            if (tf->hStrings) FreeLibrary(tf->hStrings);
            free(tf->text);
            free(tf);
        }
    }
}

/* Whether the active theme is one of Windows Vista or later */
BOOL MSSTYLES_IsCompiledTheme(void)
{
    return tfActiveTheme && tfActiveTheme->compiled;
}

/***********************************************************************
 *      MSSTYLES_SetActiveTheme
 *
 * Set the current active theme
 */
HRESULT MSSTYLES_SetActiveTheme(PTHEME_FILE tf, BOOL setMetrics)
{
    if(tfActiveTheme)
        MSSTYLES_CloseThemeFile(tfActiveTheme);
    tfActiveTheme = tf;
    if (tfActiveTheme)
    {
        InterlockedIncrement(&tfActiveTheme->refcount);
        if (!tfActiveTheme->classes)
        {
            if (tfActiveTheme->compiled) MSSTYLES_ParseCompiledTheme(tfActiveTheme, setMetrics);
            else MSSTYLES_ParseThemeIni(tfActiveTheme, setMetrics);
        }
    }
    return S_OK;
}

/***********************************************************************
 *      MSSTYLES_GetThemeIni
 *
 * Retrieves themes.ini from a theme
 */
PUXINI_FILE MSSTYLES_GetThemeIni(PTHEME_FILE tf)
{
    return UXINI_LoadINI(tf->hTheme, L"themes_ini");
}

/***********************************************************************
 *      MSSTYLES_GetThemeDPI
 *
 * Retrieves the DPI from a theme handle when it was opened
 */
UINT MSSTYLES_GetThemeDPI(PTHEME_CLASS tc)
{
    return tc->dpi;
}

/***********************************************************************
 *      MSSTYLES_GetActiveThemeIni
 *
 * Retrieve the ini file for the selected color/style
 */
static PUXINI_FILE MSSTYLES_GetActiveThemeIni(PTHEME_FILE tf)
{
    DWORD dwColorCount = 0;
    DWORD dwSizeCount = 0;
    DWORD dwColorNum = 0;
    DWORD dwSizeNum = 0;
    DWORD i;
    DWORD dwResourceIndex;
    LPWSTR tmp;
    HRSRC hrsc;

    /* Count the number of available colors & styles, and determine the index number
       of the color/style we are interested in
    */
    tmp = tf->pszAvailColors;
    while(*tmp) {
        if(!lstrcmpiW(tf->pszSelectedColor, tmp))
            dwColorNum = dwColorCount;
        tmp += lstrlenW(tmp)+1;
        dwColorCount++;
    }
    tmp = tf->pszAvailSizes;
    while(*tmp) {
        if(!lstrcmpiW(tf->pszSelectedSize, tmp))
            dwSizeNum = dwSizeCount;
        tmp += lstrlenW(tmp)+1;
        dwSizeCount++;
    }

    if(!(hrsc = FindResourceW(tf->hTheme, MAKEINTRESOURCEW(1), L"FILERESNAMES"))) {
        TRACE("FILERESNAMES map not found\n");
        return NULL;
    }
    tmp = LoadResource(tf->hTheme, hrsc);
    dwResourceIndex = (dwSizeCount * dwColorNum) + dwSizeNum;
    for(i=0; i < dwResourceIndex; i++) {
        tmp += lstrlenW(tmp)+1;
    }
    return UXINI_LoadINI(tf->hTheme, tmp);
}


/***********************************************************************
 *      MSSTYLES_ParseIniSectionName
 *
 * Parse an ini section name into its component parts
 * Valid formats are:
 * [classname]
 * [classname(state)]
 * [classname.part]
 * [classname.part(state)]
 * [application::classname]
 * [application::classname(state)]
 * [application::classname.part]
 * [application::classname.part(state)]
 *
 * PARAMS
 *     lpSection           Section name
 *     dwLen               Length of section name
 *     szAppName           Location to store application name
 *     szClassName         Location to store class name
 *     iPartId             Location to store part id
 *     iStateId            Location to store state id
 */
static BOOL MSSTYLES_ParseIniSectionName(LPCWSTR lpSection, DWORD dwLen, LPWSTR szAppName, LPWSTR szClassName, int *iPartId, int *iStateId)
{
    WCHAR sec[255];
    WCHAR part[60] = {'\0'};
    WCHAR state[60] = {'\0'};
    LPWSTR tmp;
    LPWSTR comp;
    lstrcpynW(sec, lpSection, min(dwLen+1, ARRAY_SIZE(sec)));

    *szAppName = 0;
    *szClassName = 0;
    *iPartId = 0;
    *iStateId = 0;
    comp = sec;
    /* Get the application name */
    tmp = wcschr(comp, ':');
    if(tmp) {
        *tmp++ = 0;
        tmp++;
        lstrcpynW(szAppName, comp, MAX_THEME_APP_NAME);
        comp = tmp;
    }

    tmp = wcschr(comp, '.');
    if(tmp) {
        *tmp++ = 0;
        lstrcpynW(szClassName, comp, MAX_THEME_CLASS_NAME);
        comp = tmp;
        /* now get the part & state */
        tmp = wcschr(comp, '(');
        if(tmp) {
            *tmp++ = 0;
            lstrcpynW(part, comp, ARRAY_SIZE(part));
            comp = tmp;
            /* now get the state */
            tmp = wcschr(comp, ')');
            if (!tmp)
                return FALSE;
            *tmp = 0;
            lstrcpynW(state, comp, ARRAY_SIZE(state));
        }
        else {
            lstrcpynW(part, comp, ARRAY_SIZE(part));
        }
    }
    else {
        tmp = wcschr(comp, '(');
        if(tmp) {
            *tmp++ = 0;
            lstrcpynW(szClassName, comp, MAX_THEME_CLASS_NAME);
            comp = tmp;
            /* now get the state */
            tmp = wcschr(comp, ')');
            if (!tmp)
                return FALSE;
            *tmp = 0;
            lstrcpynW(state, comp, ARRAY_SIZE(state));
        }
        else {
            lstrcpynW(szClassName, comp, MAX_THEME_CLASS_NAME);
        }
    }
    if(!*szClassName) return FALSE;
    return MSSTYLES_LookupPartState(szClassName, part[0]?part:NULL, state[0]?state:NULL, iPartId, iStateId);
}

/***********************************************************************
 *      MSSTYLES_FindClass
 *
 * Find a class
 *
 * PARAMS
 *     tf                  Theme file
 *     pszAppName          App name to find
 *     pszClassName        Class name to find
 *
 * RETURNS
 *  The class found, or NULL
 */
static PTHEME_CLASS MSSTYLES_FindClass(PTHEME_FILE tf, LPCWSTR pszAppName, LPCWSTR pszClassName)
{
    PTHEME_CLASS cur = tf->classes;
    while(cur) {
        if(!pszAppName) {
            if(!*cur->szAppName && !lstrcmpiW(pszClassName, cur->szClassName))
                return cur;
        }
        else {
            if(!lstrcmpiW(pszAppName, cur->szAppName) && !lstrcmpiW(pszClassName, cur->szClassName))
                return cur;
        }
        cur = cur->next;
    }
    return NULL;
}

/***********************************************************************
 *      MSSTYLES_AddClass
 *
 * Add a class to a theme file
 *
 * PARAMS
 *     tf                  Theme file
 *     pszAppName          App name to add
 *     pszClassName        Class name to add
 *
 * RETURNS
 *  The class added, or a class previously added with the same name
 */
static PTHEME_CLASS MSSTYLES_AddClass(PTHEME_FILE tf, LPCWSTR pszAppName, LPCWSTR pszClassName)
{
    PTHEME_CLASS cur = MSSTYLES_FindClass(tf, pszAppName, pszClassName);
    if(cur) return cur;

    cur = malloc(sizeof(*cur));
    cur->signature = THEME_CLASS_SIGNATURE;
    cur->refcount = 0;
    cur->hTheme = tf->hTheme;
    lstrcpyW(cur->szAppName, pszAppName);
    lstrcpyW(cur->szClassName, pszClassName);
    cur->next = tf->classes;
    cur->partstate = NULL;
    cur->overrides = NULL;
    tf->classes = cur;
    return cur;
}

/***********************************************************************
 *      MSSTYLES_FindPart
 *
 * Find a part
 *
 * PARAMS
 *     tc                  Class to search
 *     iPartId             Part ID to find
 *
 * RETURNS
 *  The part found, or NULL
 */
PTHEME_PARTSTATE MSSTYLES_FindPart(PTHEME_CLASS tc, int iPartId)
{
    PTHEME_PARTSTATE cur = tc->partstate;

    while (cur)
    {
        if (cur->iPartId == iPartId)
            return cur;

        cur = cur->next;
    }

    if (tc->overrides)
        return MSSTYLES_FindPart(tc->overrides, iPartId);

    return NULL;
}

/***********************************************************************
 *      MSSTYLES_FindPartState
 *
 * Find a part/state
 *
 * PARAMS
 *     tc                  Class to search
 *     iPartId             Part ID to find
 *     iStateId            State ID to find
 *     tcNext              Receives the next class in the override chain
 *
 * RETURNS
 *  The part/state found, or NULL
 */
PTHEME_PARTSTATE MSSTYLES_FindPartState(PTHEME_CLASS tc, int iPartId, int iStateId, PTHEME_CLASS *tcNext)
{
    PTHEME_PARTSTATE cur = tc->partstate;
    while(cur) {
        if(cur->iPartId == iPartId && cur->iStateId == iStateId) {
            if(tcNext) *tcNext = tc->overrides;
            return cur;
        }
        cur = cur->next;
    }
    if(tc->overrides) return MSSTYLES_FindPartState(tc->overrides, iPartId, iStateId, tcNext);
    return NULL;
}

/***********************************************************************
 *      MSSTYLES_AddPartState
 *
 * Add a part/state to a class
 *
 * PARAMS
 *     tc                  Theme class
 *     iPartId             Part ID to add
 *     iStateId            State ID to add
 *
 * RETURNS
 *  The part/state added, or a part/state previously added with the same IDs
 */
static PTHEME_PARTSTATE MSSTYLES_AddPartState(PTHEME_CLASS tc, int iPartId, int iStateId)
{
    PTHEME_PARTSTATE cur = MSSTYLES_FindPartState(tc, iPartId, iStateId, NULL);
    if(cur) return cur;

    cur = malloc(sizeof(*cur));
    cur->iPartId = iPartId;
    cur->iStateId = iStateId;
    cur->properties = NULL;
    cur->next = tc->partstate;
    tc->partstate = cur;
    return cur;
}

/***********************************************************************
 *      MSSTYLES_LFindProperty
 *
 * Find a property within a property list
 *
 * PARAMS
 *     tp                  property list to scan
 *     iPropertyPrimitive  Type of value expected
 *     iPropertyId         ID of the required value
 *
 * RETURNS
 *  The property found, or NULL
 */
static PTHEME_PROPERTY MSSTYLES_LFindProperty(PTHEME_PROPERTY tp, int iPropertyPrimitive, int iPropertyId)
{
    PTHEME_PROPERTY cur = tp;
    while(cur) {
        if(cur->iPropertyId == iPropertyId) {
            if(cur->iPrimitiveType == iPropertyPrimitive) {
                return cur;
            }
            else {
                if(!iPropertyPrimitive)
                    return cur;
                return NULL;
            }
        }
        cur = cur->next;
    }
    return NULL;
}

/***********************************************************************
 *      MSSTYLES_PSFindProperty
 *
 * Find a value within a part/state
 *
 * PARAMS
 *     ps                  Part/state to search
 *     iPropertyPrimitive  Type of value expected
 *     iPropertyId         ID of the required value
 *
 * RETURNS
 *  The property found, or NULL
 */
static inline PTHEME_PROPERTY MSSTYLES_PSFindProperty(PTHEME_PARTSTATE ps, int iPropertyPrimitive, int iPropertyId)
{
    return MSSTYLES_LFindProperty(ps->properties, iPropertyPrimitive, iPropertyId);
}

/***********************************************************************
 *      MSSTYLES_FFindMetric
 *
 * Find a metric property for a theme file
 *
 * PARAMS
 *     tf                  Theme file
 *     iPropertyPrimitive  Type of value expected
 *     iPropertyId         ID of the required value
 *
 * RETURNS
 *  The property found, or NULL
 */
static inline PTHEME_PROPERTY MSSTYLES_FFindMetric(PTHEME_FILE tf, int iPropertyPrimitive, int iPropertyId)
{
    return MSSTYLES_LFindProperty(tf->metrics, iPropertyPrimitive, iPropertyId);
}

/* The system fonts, sizes and colors of a theme file, which needn't be the active one, in the order of the file. Stops
 * and returns S_FALSE when the callback returns FALSE. */
HRESULT MSSTYLES_EnumMetrics(PTHEME_FILE tf, BOOL (*callback)(PTHEME_FILE tf, PTHEME_PROPERTY prop, void *param), void *param)
{
    PTHEME_PROPERTY prop, *props;
    DWORD i, count = 0;

    if (!tf->classes)
    {
        if (tf->compiled) MSSTYLES_ParseCompiledTheme(tf, FALSE);
        else MSSTYLES_ParseThemeIni(tf, FALSE);
    }
    for (prop = tf->metrics; prop; prop = prop->next) count++;
    if (!count) return S_OK;
    if (!(props = malloc(count * sizeof(*props)))) return E_OUTOFMEMORY;
    /* the list starts with the last one */
    for (prop = tf->metrics, i = count; prop; prop = prop->next) props[--i] = prop;
    for (i = 0; i < count; i++) if (!callback(tf, props[i], param)) break;
    free(props);
    return i < count ? S_FALSE : S_OK;
}

/***********************************************************************
 *      MSSTYLES_FindMetric
 *
 * Find a metric property for the current installed theme
 *
 * PARAMS
 *     tf                  Theme file
 *     iPropertyPrimitive  Type of value expected
 *     iPropertyId         ID of the required value
 *
 * RETURNS
 *  The property found, or NULL
 */
PTHEME_PROPERTY MSSTYLES_FindMetric(int iPropertyPrimitive, int iPropertyId)
{
    if(!tfActiveTheme) return NULL;
    return MSSTYLES_FFindMetric(tfActiveTheme, iPropertyPrimitive, iPropertyId);
}

/***********************************************************************
 *      MSSTYLES_AddProperty
 *
 * Add a property to a part/state
 *
 * PARAMS
 *     ps                  Part/state
 *     iPropertyPrimitive  Primitive type of the property
 *     iPropertyId         ID of the property
 *     lpValue             Raw value (non-NULL terminated)
 *     dwValueLen          Length of the value
 *
 * RETURNS
 *  The property added, or a property previously added with the same IDs
 */
static PTHEME_PROPERTY MSSTYLES_AddProperty(PTHEME_PARTSTATE ps, int iPropertyPrimitive, int iPropertyId, LPCWSTR lpValue, DWORD dwValueLen, BOOL isGlobal)
{
    PTHEME_PROPERTY cur = MSSTYLES_PSFindProperty(ps, iPropertyPrimitive, iPropertyId);
    /* Should duplicate properties overwrite the original, or be ignored? */
    if(cur) return cur;

    cur = malloc(sizeof(*cur));
    cur->iPrimitiveType = iPropertyPrimitive;
    cur->iPropertyId = iPropertyId;
    cur->lpValue = lpValue;
    cur->dwValueLen = dwValueLen;

    if(ps->iStateId)
        cur->origin = PO_STATE;
    else if(ps->iPartId)
        cur->origin = PO_PART;
    else if(isGlobal)
        cur->origin = PO_GLOBAL;
    else
        cur->origin = PO_CLASS;

    cur->next = ps->properties;
    ps->properties = cur;
    return cur;
}

/***********************************************************************
 *      MSSTYLES_AddMetric
 *
 * Add a property to a part/state
 *
 * PARAMS
 *     tf                  Theme file
 *     iPropertyPrimitive  Primitive type of the property
 *     iPropertyId         ID of the property
 *     lpValue             Raw value (non-NULL terminated)
 *     dwValueLen          Length of the value
 *
 * RETURNS
 *  The property added, or a property previously added with the same IDs
 */
static PTHEME_PROPERTY MSSTYLES_AddMetric(PTHEME_FILE tf, int iPropertyPrimitive, int iPropertyId, LPCWSTR lpValue, DWORD dwValueLen)
{
    PTHEME_PROPERTY cur = MSSTYLES_FFindMetric(tf, iPropertyPrimitive, iPropertyId);
    /* Should duplicate properties overwrite the original, or be ignored? */
    if(cur) return cur;

    cur = malloc(sizeof(*cur));
    cur->iPrimitiveType = iPropertyPrimitive;
    cur->iPropertyId = iPropertyId;
    cur->lpValue = lpValue;
    cur->dwValueLen = dwValueLen;

    cur->origin = PO_GLOBAL;

    cur->next = tf->metrics;
    tf->metrics = cur;
    return cur;
}

/* Color-related state for theme ini parsing */
struct PARSECOLORSTATE
{
    int colorCount;
    int colorElements[TMT_LASTCOLOR-TMT_FIRSTCOLOR+1];
    COLORREF colorRgb[TMT_LASTCOLOR-TMT_FIRSTCOLOR+1];
    int captionColors;
};

static inline void parse_init_color (struct PARSECOLORSTATE* state)
{
    memset (state, 0, sizeof (*state));
}

static BOOL parse_handle_color_property (struct PARSECOLORSTATE* state, 
                                         int iPropertyId, LPCWSTR lpValue,
                                         DWORD dwValueLen)
{
    int r,g,b;
    LPCWSTR lpValueEnd = lpValue + dwValueLen;
    if(MSSTYLES_GetNextInteger(lpValue, lpValueEnd, &lpValue, &r) &&
    MSSTYLES_GetNextInteger(lpValue, lpValueEnd, &lpValue, &g) &&
    MSSTYLES_GetNextInteger(lpValue, lpValueEnd, &lpValue, &b)) {
	state->colorElements[state->colorCount] = iPropertyId - TMT_FIRSTCOLOR;
	state->colorRgb[state->colorCount++] = RGB(r,g,b);
	switch (iPropertyId)
	{
	  case TMT_ACTIVECAPTION: 
	    state->captionColors |= 0x1; 
	    break;
	  case TMT_INACTIVECAPTION: 
	    state->captionColors |= 0x2; 
	    break;
	  case TMT_GRADIENTACTIVECAPTION: 
	    state->captionColors |= 0x4; 
	    break;
	  case TMT_GRADIENTINACTIVECAPTION: 
	    state->captionColors |= 0x8; 
	    break;
	}
	return TRUE;
    }
    else {
	return FALSE;
    }
}

static void parse_apply_color (struct PARSECOLORSTATE* state)
{
    if (state->colorCount > 0)
	SetSysColors(state->colorCount, state->colorElements, state->colorRgb);
    if (state->captionColors == 0xf)
	SystemParametersInfoW (SPI_SETGRADIENTCAPTIONS, 0, (PVOID)TRUE, 0);
}

/* Non-client-metrics-related state for theme ini parsing */
struct PARSENONCLIENTSTATE
{
    NONCLIENTMETRICSW metrics;
    BOOL metricsDirty;
    LOGFONTW iconTitleFont;
};

static inline void parse_init_nonclient (struct PARSENONCLIENTSTATE* state)
{
    DPI_AWARENESS_CONTEXT old_context;

    old_context = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);

    memset (state, 0, sizeof (*state));
    state->metrics.cbSize = sizeof (NONCLIENTMETRICSW);
    SystemParametersInfoW (SPI_GETNONCLIENTMETRICS, sizeof (NONCLIENTMETRICSW),
        &state->metrics, 0);
    SystemParametersInfoW (SPI_GETICONTITLELOGFONT, sizeof (LOGFONTW),
        &state->iconTitleFont, 0);

    SetThreadDpiAwarenessContext(old_context);
}

static BOOL parse_handle_nonclient_font (struct PARSENONCLIENTSTATE* state, 
                                         int iPropertyId, LPCWSTR lpValue,
                                         DWORD dwValueLen)
{
    LOGFONTW font;
    
    memset (&font, 0, sizeof (font));
    if (SUCCEEDED (MSSTYLES_GetFont (lpValue, lpValue + dwValueLen, &lpValue,
        &font)))
    {
        /* the theme has points; the metrics are set for 96 DPI */
        font.lfHeight = -MulDiv (font.lfHeight, 96, 72);
        switch (iPropertyId)
        {
	  case TMT_CAPTIONFONT:
	      state->metrics.lfCaptionFont = font;
	      state->metricsDirty = TRUE;
	      break;
	  case TMT_SMALLCAPTIONFONT:
	      state->metrics.lfSmCaptionFont = font;
	      state->metricsDirty = TRUE;
	      break;
	  case TMT_MENUFONT:
	      state->metrics.lfMenuFont = font;
	      state->metricsDirty = TRUE;
	      break;
	  case TMT_STATUSFONT:
	      state->metrics.lfStatusFont = font;
	      state->metricsDirty = TRUE;
	      break;
	  case TMT_MSGBOXFONT:
	      state->metrics.lfMessageFont = font;
	      state->metricsDirty = TRUE;
	      break;
	  case TMT_ICONTITLEFONT:
	      state->iconTitleFont = font;
	      state->metricsDirty = TRUE;
	      break;
        }
        return TRUE;
    }
    else
        return FALSE;
}

static BOOL parse_handle_nonclient_size (struct PARSENONCLIENTSTATE* state, 
                                         int iPropertyId, LPCWSTR lpValue,
                                         DWORD dwValueLen)
{
    int size;
    LPCWSTR lpValueEnd = lpValue + dwValueLen;
    if(MSSTYLES_GetNextInteger(lpValue, lpValueEnd, &lpValue, &size)) {
        switch (iPropertyId)
        {
            case TMT_SIZINGBORDERWIDTH:
                state->metrics.iBorderWidth = size;
                state->metricsDirty = TRUE;
                break;
            case TMT_SCROLLBARWIDTH:
                state->metrics.iScrollWidth = size;
                state->metricsDirty = TRUE;
                break;
            case TMT_SCROLLBARHEIGHT:
                state->metrics.iScrollHeight = size;
                state->metricsDirty = TRUE;
                break;
            case TMT_CAPTIONBARWIDTH:
                state->metrics.iCaptionWidth = size;
                state->metricsDirty = TRUE;
                break;
            case TMT_CAPTIONBARHEIGHT:
                state->metrics.iCaptionHeight = size;
                state->metricsDirty = TRUE;
                break;
            case TMT_SMCAPTIONBARWIDTH:
                state->metrics.iSmCaptionWidth = size;
                state->metricsDirty = TRUE;
                break;
            case TMT_SMCAPTIONBARHEIGHT:
                state->metrics.iSmCaptionHeight = size;
                state->metricsDirty = TRUE;
                break;
            case TMT_MENUBARWIDTH:
                state->metrics.iMenuWidth = size;
                state->metricsDirty = TRUE;
                break;
            case TMT_MENUBARHEIGHT:
                state->metrics.iMenuHeight = size;
                state->metricsDirty = TRUE;
                break;
        }
        return TRUE;
    }
    else
        return FALSE;
}

static void parse_apply_nonclient (struct PARSENONCLIENTSTATE* state)
{
    DPI_AWARENESS_CONTEXT old_context;

    if (state->metricsDirty)
    {
        old_context = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
        SystemParametersInfoW (SPI_SETNONCLIENTMETRICS, sizeof (state->metrics),
            &state->metrics, 0);
        SystemParametersInfoW (SPI_SETICONTITLELOGFONT, sizeof (state->iconTitleFont),
            &state->iconTitleFont, 0);
        SetThreadDpiAwarenessContext(old_context);
    }
}

/* Fonts, sizes and the kind of menus; all but the menus are only collected for parse_apply_nonclient */
static void parse_handle_nonclient_metric (struct PARSENONCLIENTSTATE* state, int iPropertyId,
                                           LPCWSTR lpValue, DWORD dwValueLen, BOOL setMetrics)
{
    if (iPropertyId == TMT_FLATMENUS)
    {
        BOOL flatMenus = (*lpValue == 'T') || (*lpValue == 't');
        if (setMetrics) SystemParametersInfoW (SPI_SETFLATMENU, 0, (PVOID)(INT_PTR)flatMenus, 0);
    }
    else if (iPropertyId >= TMT_FIRSTFONT && iPropertyId <= TMT_LASTFONT)
    {
        if (!parse_handle_nonclient_font (state, iPropertyId, lpValue, dwValueLen))
            FIXME("Invalid font value for property %d\n", iPropertyId);
    }
    else if (iPropertyId >= TMT_FIRSTSIZE && iPropertyId <= TMT_LASTSIZE)
    {
        if (!parse_handle_nonclient_size (state, iPropertyId, lpValue, dwValueLen))
            FIXME("Invalid size value for property %d\n", iPropertyId);
    }
}

/***********************************************************************
 *      MSSTYLES_ParseThemeIni
 *
 * Parse the theme ini for the selected color/style
 *
 * PARAMS
 *     tf                  Theme to parse
 */
static void MSSTYLES_ParseThemeIni(PTHEME_FILE tf, BOOL setMetrics)
{
    PTHEME_CLASS cls;
    PTHEME_CLASS globals;
    PTHEME_PARTSTATE ps;
    PUXINI_FILE ini;
    WCHAR szAppName[MAX_THEME_APP_NAME];
    WCHAR szClassName[MAX_THEME_CLASS_NAME];
    WCHAR szPropertyName[MAX_THEME_VALUE_NAME];
    int iPartId;
    int iStateId;
    int iPropertyPrimitive;
    int iPropertyId;
    DWORD dwLen;
    LPCWSTR lpName;
    DWORD dwValueLen;
    LPCWSTR lpValue;

    ini = MSSTYLES_GetActiveThemeIni(tf);

    while((lpName=UXINI_GetNextSection(ini, &dwLen))) {
        if(CompareStringW(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, lpName, dwLen, L"SysMetrics", -1) == CSTR_EQUAL) {
            struct PARSECOLORSTATE colorState;
            struct PARSENONCLIENTSTATE nonClientState;
            
            parse_init_color (&colorState);
            parse_init_nonclient (&nonClientState);

            while((lpName=UXINI_GetNextValue(ini, &dwLen, &lpValue, &dwValueLen))) {
                lstrcpynW(szPropertyName, lpName, min(dwLen+1, ARRAY_SIZE(szPropertyName)));
                if(MSSTYLES_LookupProperty(szPropertyName, &iPropertyPrimitive, &iPropertyId)) {
                    if(iPropertyId >= TMT_FIRSTCOLOR && iPropertyId <= TMT_LASTCOLOR) {
                        if (!parse_handle_color_property (&colorState, iPropertyId, 
                            lpValue, dwValueLen))
                            FIXME("Invalid color value for %s\n", 
                                debugstr_w(szPropertyName)); 
                    }
                    else
                        parse_handle_nonclient_metric (&nonClientState, iPropertyId, lpValue, dwValueLen, setMetrics);
                    /* Catch all metrics, including colors */
                    MSSTYLES_AddMetric(tf, iPropertyPrimitive, iPropertyId, lpValue, dwValueLen);
                }
                else {
                    TRACE("Unknown system metric %s\n", debugstr_w(szPropertyName));
                }
            }
            if (setMetrics) 
            {
                parse_apply_color (&colorState);
		parse_apply_nonclient (&nonClientState);
	    }
            continue;
        }
        if(MSSTYLES_ParseIniSectionName(lpName, dwLen, szAppName, szClassName, &iPartId, &iStateId)) {
            BOOL isGlobal = FALSE;
            if(!lstrcmpiW(szClassName, L"globals")) {
                isGlobal = TRUE;
            }
            cls = MSSTYLES_AddClass(tf, szAppName, szClassName);
            ps = MSSTYLES_AddPartState(cls, iPartId, iStateId);

            while((lpName=UXINI_GetNextValue(ini, &dwLen, &lpValue, &dwValueLen))) {
                lstrcpynW(szPropertyName, lpName, min(dwLen+1, ARRAY_SIZE(szPropertyName)));
                if(MSSTYLES_LookupProperty(szPropertyName, &iPropertyPrimitive, &iPropertyId)) {
                    MSSTYLES_AddProperty(ps, iPropertyPrimitive, iPropertyId, lpValue, dwValueLen, isGlobal);
                }
                else {
                    TRACE("Unknown property %s\n", debugstr_w(szPropertyName));
                }
            }
        }
    }

    /* App/Class combos override values defined by the base class, map these overrides */
    globals = MSSTYLES_FindClass(tf, NULL, L"globals");
    cls = tf->classes;
    while(cls) {
        if(*cls->szAppName) {
            cls->overrides = MSSTYLES_FindClass(tf, NULL, cls->szClassName);
            if(!cls->overrides) {
                TRACE("No overrides found for app %s class %s\n", debugstr_w(cls->szAppName), debugstr_w(cls->szClassName));
            }
            else {
                cls->overrides = globals;
            }
        }
        else {
            /* Everything overrides globals..except globals */
            if(cls != globals) cls->overrides = globals;
        }
        cls = cls->next;
    }
    UXINI_CloseINI(ini);

    if(!tf->classes) {
        ERR("Failed to parse theme ini\n");
    }
}

/* A property in the VARIANT resource of a compiled theme. The data follows, padded to 8 bytes,
 * unless resource_id says where it is. */
struct compiled_property
{
    INT property;
    INT type;
    INT class;
    INT part;
    INT state;
    INT resource_id;
    INT reserved;
    INT size;
};
C_ASSERT(sizeof(struct compiled_property) == 32);

static const void *get_theme_resource(HMODULE module, const WCHAR *type, const WCHAR *name, DWORD *size)
{
    HRSRC rsrc = FindResourceW(module, name, type);

    if (!rsrc) return NULL;
    *size = SizeofResource(module, rsrc);
    return LoadResource(module, rsrc);
}

/* The fonts are strings, in a language file next to the theme. */
static BOOL load_theme_string(PTHEME_FILE tf, UINT id, WCHAR *buffer, int count)
{
    if (LoadStringW(tf->hTheme, id, buffer, count)) return TRUE;
    if (!tf->hStrings)
    {
        WCHAR path[MAX_PATH + LOCALE_NAME_MAX_LENGTH + 8], locale[LOCALE_NAME_MAX_LENGTH];
        const WCHAR *file = wcsrchr(tf->szThemeFile, '\\');
        int i;

        if (!file++) return FALSE;
        for (i = 0; i < 2 && !tf->hStrings; i++)
        {
            if (i || !GetUserDefaultLocaleName(locale, ARRAY_SIZE(locale))) wcscpy(locale, L"en-US");
            swprintf(path, ARRAY_SIZE(path), L"%.*s%s\\%s.mui", (int)(file - tf->szThemeFile), tf->szThemeFile,
                     locale, file);
            tf->hStrings = LoadLibraryExW(path, NULL, LOAD_LIBRARY_AS_DATAFILE);
        }
        if (!tf->hStrings)
        {
            WARN("no strings for %s\n", debugstr_w(tf->szThemeFile));
            return FALSE;
        }
    }
    return LoadStringW(tf->hStrings, id, buffer, count) != 0;
}

static int CALLBACK font_exists_proc(const LOGFONTW *font, const TEXTMETRICW *metrics, DWORD type, LPARAM param)
{
    *(BOOL *)param = TRUE;
    return 0;
}

/* Use the system font when the font of the theme, normally Segoe UI, isn't installed. Another font
 * under that name would be a problem for explorer, which expects certain glyphs in it. */
static void replace_missing_font(WCHAR *value, DWORD count)
{
    static WCHAR last_name[LF_FACESIZE], last_replacement[LF_FACESIZE];
    WCHAR *rest = wcschr(value, ','), attributes[64];
    NONCLIENTMETRICSW metrics = {sizeof(metrics)};
    LOGFONTW font = {.lfCharSet = DEFAULT_CHARSET};
    BOOL exists = FALSE;
    HDC hdc;

    if (!rest || rest - value >= LF_FACESIZE || wcslen(rest) >= ARRAY_SIZE(attributes)) return;
    lstrcpynW(font.lfFaceName, value, rest - value + 1);
    if (lstrcmpiW(font.lfFaceName, last_name))
    {
        hdc = CreateCompatibleDC(NULL);
        EnumFontFamiliesExW(hdc, &font, font_exists_proc, (LPARAM)&exists, 0);
        DeleteDC(hdc);
        wcscpy(last_name, font.lfFaceName);
        wcscpy(last_replacement, font.lfFaceName);
        if (!exists && SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0))
            wcscpy(last_replacement, metrics.lfMessageFont.lfFaceName);
    }
    wcscpy(attributes, rest);
    swprintf(value, count, L"%s%s", last_replacement, attributes);
}

/* Write a property of a compiled theme in the way that a theme ini has it. */
static BOOL format_compiled_property(PTHEME_FILE tf, const struct compiled_property *prop, WCHAR *buffer, DWORD count)
{
    const INT *data = (const INT *)(prop + 1);
    DWORD i, pos, ints = prop->size / sizeof(*data);

    if (prop->resource_id)
    {
        switch (prop->type)
        {
        case TMT_FILENAME:
        case TMT_DISKSTREAM:
            swprintf(buffer, count, L"#%d", prop->resource_id);
            return TRUE;
        case TMT_FONT:
            if (!load_theme_string(tf, prop->resource_id, buffer, count)) return FALSE;
            replace_missing_font(buffer, count);
            return TRUE;
        case TMT_STRING:
        case TMT_RECT:
        case TMT_BOOL:
            return load_theme_string(tf, prop->resource_id, buffer, count);
        default:
            return FALSE;
        }
    }

    switch (prop->type)
    {
    case TMT_BOOL:
        if (!ints) return FALSE;
        wcscpy(buffer, data[0] ? L"true" : L"false");
        return TRUE;
    case TMT_COLOR:
        if (!ints) return FALSE;
        swprintf(buffer, count, L"%u %u %u", GetRValue(data[0]), GetGValue(data[0]), GetBValue(data[0]));
        return TRUE;
    case TMT_STRING:
        lstrcpynW(buffer, (const WCHAR *)data, min(count, prop->size / sizeof(WCHAR) + 1));
        return TRUE;
    case TMT_INTLIST: /* the first one is the number of values */
        if (!ints) return FALSE;
        data++;
        ints--;
        break;
    case TMT_ENUM:
    case TMT_INT:
    case TMT_MARGINS:
    case TMT_SIZE:
    case TMT_POSITION:
    case TMT_RECT:
    case TMT_HC_COLORLIST:
    case TMT_HC_COLOR:
        break;
    default:
        return FALSE;
    }
    if (!ints) return FALSE;
    for (i = pos = 0; i < ints && pos + 14 < count; i++)
        pos += swprintf(buffer + pos, count - pos, i ? L", %d" : L"%d", data[i]);
    return TRUE;
}

/* Whether a size, font or color of the theme becomes one of the system. The color of the desktop is the user's
 * choice. The sizes of borders are for frames that a compositor draws, partly outside of the visible window. */
static BOOL is_applied_metric(int id)
{
    switch (id)
    {
    case TMT_FLATMENUS:
    case TMT_SCROLLBARWIDTH:
    case TMT_SCROLLBARHEIGHT:
    case TMT_CAPTIONBARHEIGHT:
    case TMT_SMCAPTIONBARHEIGHT:
    case TMT_MENUBARWIDTH:
    case TMT_MENUBARHEIGHT:
        return TRUE;
    case TMT_BACKGROUND:
        return FALSE;
    default:
        return (id >= TMT_FIRSTFONT && id <= TMT_LASTFONT) || (id >= TMT_FIRSTCOLOR && id <= TMT_LASTCOLOR);
    }
}

/***********************************************************************
 *      MSSTYLES_ParseCompiledTheme
 *
 * Read the classes and properties of a theme with PACKTHEM_VERSION 4, which
 * Windows has used since Vista. Only tested with the one of Windows 10.
 * These resources are used:
 *  CMAP            names of the classes. The first ones are for documentation, sizes and colors.
 *  BCMAP           count, then for each class after those the one it's based on, or -1
 *  VARIANT/NORMAL  properties, see struct compiled_property
 *  IMAGE           pictures, as PNG
 */
static void MSSTYLES_ParseCompiledTheme(PTHEME_FILE tf, BOOL setMetrics)
{
    struct PARSENONCLIENTSTATE nonclient;
    struct PARSECOLORSTATE colors;
    static const struct compiled_property empty;
    const WCHAR *names, *names_end, *p;
    const char *data, *end;
    const INT *parents;
    DWORD names_size, data_size, parents_size, count = 0, skip = 0, i, used = 0, alloc;
    PTHEME_CLASS *classes, globals = NULL;
    PTHEME_PROPERTY padding;
    WCHAR buffer[4096];
    int padding_size;

    if (!(names = get_theme_resource(tf->hTheme, L"CMAP", L"CMAP", &names_size)) ||
        !(data = get_theme_resource(tf->hTheme, L"VARIANT", L"NORMAL", &data_size)))
    {
        ERR("Resources missing in %s\n", debugstr_w(tf->szThemeFile));
        return;
    }
    names_end = names + names_size / sizeof(WCHAR);
    end = data + data_size;

    /* the names are padded with nulls */
    for (p = names; p < names_end; p += wcsnlen(p, names_end - p) + 1) if (*p) count++;
    if (!(classes = calloc(count, sizeof(*classes)))) return;
    for (p = names, i = 0; p < names_end; p += wcsnlen(p, names_end - p) + 1)
    {
        WCHAR app_name[MAX_THEME_APP_NAME], class_name[MAX_THEME_CLASS_NAME];

        if (!*p) continue;
        parse_app_class_name(p, app_name, class_name);
        classes[i] = MSSTYLES_AddClass(tf, app_name, class_name);
        if (!lstrcmpiW(p, L"globals")) globals = classes[i];
        i++;
    }

    parse_init_nonclient(&nonclient);
    parse_init_color(&colors);
    /* The first round only measures the text. The properties point into it, so it can't grow later. */
    for (alloc = 0;;)
    {
        const char *cur = data;

        while (cur + sizeof(struct compiled_property) <= end)
        {
            const struct compiled_property *prop = (const struct compiled_property *)cur;
            DWORD size = prop->resource_id ? 0 : prop->size, len;

            cur += sizeof(*prop);
            if (size > end - cur) break;
            cur += min((size + 7) & ~7, end - cur);
            if (!memcmp(prop, &empty, sizeof(empty))) continue;
            if (prop->class < 0 || prop->class >= count) continue;
            if (!format_compiled_property(tf, prop, buffer, ARRAY_SIZE(buffer))) continue;

            len = wcslen(buffer);
            if (tf->text)
            {
                WCHAR *value = tf->text + used;

                wcscpy(value, buffer);
                if (!lstrcmpiW(classes[prop->class]->szClassName, L"sysmetrics"))
                {
                    MSSTYLES_AddMetric(tf, prop->type, prop->property, value, len);
                    if (!is_applied_metric(prop->property))
                        ;  /* only for GetThemeSysSize() and so on */
                    else if (prop->property >= TMT_FIRSTCOLOR && prop->property <= TMT_LASTCOLOR)
                        parse_handle_color_property(&colors, prop->property, value, len);
                    else
                        parse_handle_nonclient_metric(&nonclient, prop->property, value, len, setMetrics);
                }
                else
                    MSSTYLES_AddProperty(MSSTYLES_AddPartState(classes[prop->class], prop->part, prop->state),
                                         prop->type, prop->property, value, len, classes[prop->class] == globals);
            }
            used += len + 1;
        }
        if (tf->text) break;
        alloc = used;
        used = 0;
        if (!(tf->text = malloc(alloc * sizeof(WCHAR)))) break;
    }
    if (setMetrics)
    {
        /* Windows adds this border to title bars, too. Our frames don't have it, but title bars get their height. */
        if ((padding = MSSTYLES_FFindMetric(tf, TMT_SIZE, TMT_PADDEDBORDERWIDTH)) &&
            SUCCEEDED(MSSTYLES_GetPropertyInt(padding, &padding_size)))
        {
            nonclient.metrics.iCaptionHeight += padding_size;
            nonclient.metrics.iSmCaptionHeight += padding_size;
        }
        parse_apply_color(&colors);
        parse_apply_nonclient(&nonclient);
    }

    /* only now, because MSSTYLES_AddPartState looks into the overrides */
    if ((parents = get_theme_resource(tf->hTheme, L"BCMAP", L"BCMAP", &parents_size)) &&
        parents_size >= sizeof(*parents) && parents[0] >= 0 && parents[0] <= count &&
        parents_size >= (parents[0] + 1) * sizeof(*parents))
        skip = count - parents[0];
    else
        parents = NULL;
    for (i = 0; i < count; i++)
    {
        PTHEME_CLASS base = globals, cur;

        if (parents && i >= skip && parents[i - skip + 1] >= 0 && parents[i - skip + 1] + skip < count)
            base = classes[parents[i - skip + 1] + skip];
        for (cur = base; cur && cur != classes[i]; cur = cur->overrides) ;
        if (!cur) classes[i]->overrides = base; /* no loops */
    }

    TRACE("%s: %lu classes, %lu characters\n", debugstr_w(tf->szThemeFile), count, alloc);
    free(classes);
}

static void parse_app_class_name(LPCWSTR name, LPWSTR app_name, LPWSTR class_name)
{
    LPCWSTR p;

    app_name[0] = class_name[0] = 0;

    p = wcsstr(name, L"::");
    if (p)
    {
        lstrcpynW(app_name, name, min(p - name + 1, MAX_THEME_APP_NAME));
        p += 2;
        lstrcpynW(class_name, p, min(wcslen(p) + 1, MAX_THEME_CLASS_NAME));
    }
    else
        lstrcpynW(class_name, name, MAX_THEME_CLASS_NAME);
}

/* Find a class, or the class without an application name. A dark window gets the dark
 * version when there is one: DarkMode::Class, or DarkMode_App::Class with an application name. */
static PTHEME_CLASS find_class_for_window(PTHEME_FILE tf, const WCHAR *app_name, const WCHAR *class_name, BOOL dark)
{
    WCHAR dark_name[MAX_THEME_APP_NAME + 16];
    PTHEME_CLASS cls;

    if (app_name && !*app_name) app_name = NULL;
    if (app_name)
    {
        if (dark)
        {
            swprintf(dark_name, ARRAY_SIZE(dark_name), L"DarkMode_%s", app_name);
            if ((cls = MSSTYLES_FindClass(tf, dark_name, class_name))) return cls;
        }
        if ((cls = MSSTYLES_FindClass(tf, app_name, class_name))) return cls;
    }
    else if (dark && (cls = MSSTYLES_FindClass(tf, L"DarkMode", class_name))) return cls;
    return MSSTYLES_FindClass(tf, NULL, class_name);
}

/***********************************************************************
 *      MSSTYLES_OpenThemeClass
 *
 * Open a theme class, uses the current active theme
 *
 * PARAMS
 *     pszAppName          Application name, for theme styles specific
 *                         to a particular application
 *     pszClassList        List of requested classes, semicolon delimited
 *     dpi                 DPI for theme parts
 *     dark                Prefer the dark versions of the classes
 */
PTHEME_CLASS MSSTYLES_OpenThemeClass(LPCWSTR pszAppName, LPCWSTR pszClassList, UINT dpi, BOOL dark)
{
    PTHEME_CLASS cls = NULL;
    WCHAR buf[MAX_THEME_APP_NAME + MAX_THEME_CLASS_NAME];
    WCHAR szAppName[MAX_THEME_APP_NAME];
    WCHAR szClassName[MAX_THEME_CLASS_NAME];
    LPCWSTR start;
    LPCWSTR end;
    DWORD len;

    if(!tfActiveTheme) {
        TRACE("there is no active theme\n");
        return NULL;
    }
    if(!tfActiveTheme->classes) {
	return NULL;
    }

    start = pszClassList;
    while((end = wcschr(start, ';'))) {
        len = end-start;
        lstrcpynW(buf, start, min(len+1, ARRAY_SIZE(buf)));
        start = end+1;

        parse_app_class_name(buf, szAppName, szClassName);

        /* If the window application name is set then fail */
        if (szAppName[0] && pszAppName)
            return NULL;

        cls = find_class_for_window(tfActiveTheme, szAppName[0] ? szAppName : pszAppName, szClassName, dark);

        if(cls) break;
    }
    if(!cls && *start) {
        parse_app_class_name(start, szAppName, szClassName);

        /* If the window application name is set then fail */
        if (szAppName[0] && pszAppName)
            return NULL;

        cls = find_class_for_window(tfActiveTheme, szAppName[0] ? szAppName : pszAppName, szClassName, dark);
    }
    if(cls) {
        TRACE("Opened app %s, class %s from list %s\n", debugstr_w(cls->szAppName), debugstr_w(cls->szClassName), debugstr_w(pszClassList));
	cls->tf = tfActiveTheme;
        InterlockedIncrement(&cls->tf->refcount);
        InterlockedIncrement(&cls->refcount);
        cls->dpi = dpi;
    }
    return cls;
}

/* With high contrast Windows 10 takes the frames of windows from a second theme file, aerolite.msstyles, which is
 * next to the usual one. */
PTHEME_CLASS MSSTYLES_OpenHighContrastClass(const WCHAR *name, UINT dpi)
{
    static SRWLOCK lock = SRWLOCK_INIT;
    static PTHEME_FILE theme;
    static BOOL opened;
    WCHAR path[MAX_PATH], *file;
    PTHEME_CLASS cls = NULL;

    if (!MSSTYLES_IsCompiledTheme()) return NULL;

    AcquireSRWLockExclusive(&lock);
    if (!opened)
    {
        opened = TRUE;
        wcscpy(path, tfActiveTheme->szThemeFile);
        if ((file = wcsrchr(path, '\\')) && file - path + 1 + ARRAY_SIZE(L"aerolite.msstyles") <= ARRAY_SIZE(path))
        {
            wcscpy(file + 1, L"aerolite.msstyles");
            if (SUCCEEDED(MSSTYLES_OpenThemeFile(path, NULL, NULL, &theme)) && theme->compiled)
                MSSTYLES_ParseCompiledTheme(theme, FALSE);
        }
    }
    if (theme && theme->compiled && (cls = MSSTYLES_FindClass(theme, NULL, name)))
    {
        cls->tf = theme;
        InterlockedIncrement(&cls->tf->refcount);
        InterlockedIncrement(&cls->refcount);
        cls->dpi = dpi;
    }
    ReleaseSRWLockExclusive(&lock);
    return cls;
}

BOOL MSSTYLES_GetHighContrastColor(PTHEME_CLASS tc, int part, int state, int type, int property, int index, COLORREF *color)
{
    static const BYTE colors[] =
    {
        COLOR_ACTIVECAPTION, COLOR_CAPTIONTEXT, COLOR_BTNFACE, COLOR_BTNTEXT, COLOR_DESKTOP, COLOR_GRAYTEXT, COLOR_HOTLIGHT,
        COLOR_INACTIVECAPTION, COLOR_INACTIVECAPTIONTEXT, COLOR_HIGHLIGHT, COLOR_HIGHLIGHTTEXT, COLOR_WINDOW, COLOR_WINDOWTEXT,
    };
    PTHEME_PROPERTY prop = MSSTYLES_FindProperty(tc, part, state, type, property);
    const WCHAR *pos, *end;
    int value;

    if (!prop) return FALSE;
    pos = prop->lpValue;
    end = pos + prop->dwValueLen;
    do
    {
        if (!MSSTYLES_GetNextInteger(pos, end, &pos, &value)) return FALSE;
    } while (index--);
    if (value < 0 || value >= ARRAY_SIZE(colors)) return FALSE;
    *color = GetSysColor(colors[value]);
    return TRUE;
}

/***********************************************************************
 *      MSSTYLES_CloseThemeClass
 *
 * Close a theme class
 *
 * PARAMS
 *     tc                  Theme class to close
 *
 * NOTES
 *  The MSSTYLES_CloseThemeFile decreases the refcount of the owning
 *  theme file and cleans it up, if needed.
 */
HRESULT MSSTYLES_CloseThemeClass(PTHEME_CLASS tc)
{
    LONG refcount;

    __TRY
    {
        if (tc->signature != THEME_CLASS_SIGNATURE)
            tc = NULL;
    }
    __EXCEPT_PAGE_FAULT
    {
        tc = NULL;
    }
    __ENDTRY

    if (!tc)
    {
        WARN("Invalid theme class handle\n");
        return E_HANDLE;
    }

    refcount = InterlockedDecrement(&tc->refcount);
    /* Some buggy apps may double free HTHEME handles */
    if (refcount >= 0)
        MSSTYLES_CloseThemeFile(tc->tf);
    return S_OK;
}

/***********************************************************************
 *      MSSTYLES_FindProperty
 *
 * Locate a property in a class. Part and state IDs will be used as a
 * preference, but may be ignored in the attempt to locate the property.
 * Will scan the entire chain of overrides for this class.
 */
PTHEME_PROPERTY MSSTYLES_FindProperty(PTHEME_CLASS tc, int iPartId, int iStateId, int iPropertyPrimitive, int iPropertyId)
{
    PTHEME_CLASS next = tc;
    PTHEME_PARTSTATE ps;
    PTHEME_PROPERTY tp;

    TRACE("(%p, %d, %d, %d)\n", tc, iPartId, iStateId, iPropertyId);

    /* A class of a compiled theme comes before the one it's based on with everything that it has,
     * also with properties of the whole class. */
    if (tc->signature == THEME_CLASS_SIGNATURE && tc->tf->compiled)
    {
        PTHEME_CLASS cls;
        int i;

        for (cls = tc; cls; cls = cls->overrides)
        {
            for (i = 0; i < 3; i++)
            {
                if ((i && !iPartId && !iStateId) || (i == 1 && !iStateId)) continue;
                for (ps = cls->partstate; ps; ps = ps->next)
                {
                    if (ps->iPartId != (i < 2 ? iPartId : 0) || ps->iStateId != (i ? 0 : iStateId)) continue;
                    if ((tp = MSSTYLES_PSFindProperty(ps, iPropertyPrimitive, iPropertyId))) return tp;
                    break;
                }
            }
        }
        TRACE("%s::%s: property %d (type %d) not found\n", debugstr_w(tc->szAppName), debugstr_w(tc->szClassName),
              iPropertyId, iPropertyPrimitive);
        return NULL;
    }

     /* Try and find an exact match on part & state */
    while(next && (ps = MSSTYLES_FindPartState(next, iPartId, iStateId, &next))) {
        if((tp = MSSTYLES_PSFindProperty(ps, iPropertyPrimitive, iPropertyId))) {
            return tp;
        }
    }
    /* If that fails, and we didn't already try it, search for just part */
    if(iStateId != 0)
        iStateId = 0;
    /* As a last ditch attempt..go for just class */
    else if(iPartId != 0)
        iPartId = 0;
    else
        return NULL;

    if((tp = MSSTYLES_FindProperty(tc, iPartId, iStateId, iPropertyPrimitive, iPropertyId)))
        return tp;
    return NULL;
}

/* Prepare a bitmap to be used for alpha blending */
static BOOL prepare_alpha (HBITMAP bmp, BOOL premultiplied, BOOL* hasAlpha, BOOL *hasDefaultTransparentColour)
{
    DIBSECTION dib;
    int n, stride;
    BYTE* p;

    *hasAlpha = FALSE;
    *hasDefaultTransparentColour = FALSE;

    if (!bmp || GetObjectW( bmp, sizeof(dib), &dib ) != sizeof(dib))
        return FALSE;

    if (dib.dsBm.bmBitsPixel <= 8)
    {
        RGBQUAD p[256];
        HDC hdc = CreateCompatibleDC(NULL);
        HBITMAP prev = SelectObject(hdc, bmp);
        UINT count = GetDIBColorTable(hdc, 0, 256, p);

        SelectObject(hdc, prev);
        DeleteDC(hdc);

        for (n = 0; n < count; ++n)
        {
            if (RGB(p[n].rgbRed, p[n].rgbGreen, p[n].rgbBlue) == DEFAULT_TRANSPARENT_COLOR)
            {
                *hasDefaultTransparentColour = TRUE;
                return TRUE;
            }
        }
        return TRUE;
    }

    if (dib.dsBm.bmBitsPixel == 16)
    {
        unsigned short transparent_color;
        int y;

        if (dib.dsBmih.biCompression == BI_RGB)
        {
            transparent_color = 0x7c00 | 0x001f;
        }
        else if (dib.dsBmih.biCompression == BI_BITFIELDS && dib.dsBitfields[0])
        {
            transparent_color = dib.dsBitfields[0] | dib.dsBitfields[2];
        }
        else
        {
            WARN("biCompression %ld, bpp %d not checked for default transparent colour.\n", dib.dsBmih.biCompression, dib.dsBm.bmBitsPixel);
            return TRUE;
        }
        stride = (dib.dsBmih.biWidth * 2 + 3) & ~3;
        p = dib.dsBm.bmBits;
        for (y = 0; y < dib.dsBmih.biHeight; ++y)
        {
            p = (BYTE *)dib.dsBm.bmBits + stride * y;
            for (n = 0; n < dib.dsBmih.biWidth; ++n, p += 2)
            {
                if ((p[0] | (p[1] << 8)) == transparent_color)
                {
                    *hasDefaultTransparentColour = TRUE;
                    return TRUE;
                }
            }
        }
        return TRUE;
    }

    if (dib.dsBmih.biCompression != BI_RGB)
    {
        WARN("biCompression %ld, bpp %d not checked for default transparent colour.\n", dib.dsBmih.biCompression, dib.dsBm.bmBitsPixel);
        return TRUE;
    }

    if (dib.dsBm.bmBitsPixel == 24)
    {
        int y;

        stride = (dib.dsBmih.biWidth * 3 + 3) & ~3;
        p = dib.dsBm.bmBits;
        for (y = 0; y < dib.dsBmih.biHeight; ++y)
        {
            p = (BYTE *)dib.dsBm.bmBits + stride * y;
            for (n = 0; n < dib.dsBmih.biWidth; ++n, p += 3)
            {
                if (RGB(p[0], p[1], p[2]) == DEFAULT_TRANSPARENT_COLOR)
                {
                    *hasDefaultTransparentColour = TRUE;
                    return TRUE;
                }
            }
        }
        return TRUE;
    }

    if (dib.dsBm.bmBitsPixel != 32)
        return TRUE;

    /* If all alpha values are 0xff, don't use alpha blending */
    for (n = 0, p = dib.dsBm.bmBits; n < dib.dsBmih.biWidth * dib.dsBmih.biHeight; n++, p += 4)
    {
        if ((*hasAlpha = (p[3] != 0xff)))
            break;
        if (RGB(p[0], p[1], p[2]) == DEFAULT_TRANSPARENT_COLOR)
            *hasDefaultTransparentColour = TRUE;
    }

    if (!*hasAlpha || premultiplied)
        return TRUE;

    p = dib.dsBm.bmBits;
    n = dib.dsBmih.biHeight * dib.dsBmih.biWidth;
    /* AlphaBlend() wants premultiplied alpha, so do that now */
    while (n-- > 0)
    {
        int a = p[3]+1;
        p[0] = (p[0] * a) >> 8;
        p[1] = (p[1] * a) >> 8;
        p[2] = (p[2] * a) >> 8;
        p += 4;
    }

    return TRUE;
}

/* Load a picture of a compiled theme; name is "#" and the resource id. */
static HBITMAP load_png(HMODULE module, const WCHAR *type, const WCHAR *name)
{
    png_image image = {.version = PNG_IMAGE_VERSION};
    BITMAPINFO info = {{sizeof(info.bmiHeader)}};
    const void *data;
    HBITMAP bitmap;
    DWORD size;
    void *bits;

    if (!(data = get_theme_resource(module, type, MAKEINTRESOURCEW(wcstoul(name + 1, NULL, 10)), &size)) ||
        !png_image_begin_read_from_memory(&image, data, size))
    {
        WARN("can't read picture %s: %s\n", debugstr_w(name), debugstr_a(image.message));
        return 0;
    }
    image.format = PNG_FORMAT_BGRA;
    info.bmiHeader.biWidth = image.width;
    info.bmiHeader.biHeight = image.height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    if ((bitmap = CreateDIBSection(0, &info, DIB_RGB_COLORS, &bits, NULL, 0)) &&
        !png_image_finish_read(&image, NULL, bits, -(int)(image.width * 4), NULL))
    {
        WARN("can't read picture %s: %s\n", debugstr_w(name), debugstr_a(image.message));
        DeleteObject(bitmap);
        bitmap = 0;
    }
    png_image_free(&image);
    return bitmap;
}

HBITMAP MSSTYLES_LoadBitmap (PTHEME_CLASS tc, LPCWSTR lpFilename, BOOL* hasAlpha, BOOL *hasDefaultTransparentColour)
{
    WCHAR szFile[MAX_PATH];
    LPWSTR tmp;
    PTHEME_IMAGE img;
    BOOL has_default;

    lstrcpynW(szFile, lpFilename, ARRAY_SIZE(szFile));
    tmp = szFile;
    do {
        if(*tmp == '\\') *tmp = '_';
        if(*tmp == '/') *tmp = '_';
        if(*tmp == '.') *tmp = '_';
    } while(*tmp++);

    /* Try to locate in list of loaded images */
    img = tc->tf->images;
    while (img)
    {
        if (!img->isAtlas && lstrcmpiW (szFile, img->name) == 0)
        {
            TRACE ("found %p %s: %p\n", img, debugstr_w (img->name), img->image);
            *hasAlpha = img->hasAlpha;
            if (hasDefaultTransparentColour)
                *hasDefaultTransparentColour = img->hasDefaultTransparentColour;
            return img->image;
        }
        img = img->next;
    }
    /* Not found? Load from resources */
    img = calloc(1, sizeof(*img));
    if (tc->tf->compiled) img->image = load_png(tc->hTheme, L"IMAGE", szFile); /* with premultiplied alpha */
    else img->image = LoadImageW(tc->hTheme, szFile, IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
    prepare_alpha (img->image, tc->tf->compiled, hasAlpha, &has_default);
    img->hasAlpha = *hasAlpha;
    img->hasDefaultTransparentColour = has_default;
    if (hasDefaultTransparentColour)
        *hasDefaultTransparentColour = has_default;
    /* ...and stow away for later reuse. */
    lstrcpyW (img->name, szFile);
    img->next = tc->tf->images;
    tc->tf->images = img;
    TRACE ("new %p %s: %p\n", img, debugstr_w (img->name), img->image);
    return img->image;
}

/* The picture with all parts of a class, if it has one; TMT_ATLASRECT is the place of a part in it. Its alpha
 * isn't premultiplied in the file, but in the bitmap. */
HBITMAP MSSTYLES_LoadAtlas(PTHEME_CLASS tc)
{
    BOOL has_alpha, has_default;
    PTHEME_PROPERTY prop;
    PTHEME_IMAGE img;
    WCHAR name[20];

    if (!(prop = MSSTYLES_FindProperty(tc, 0, 0, TMT_DISKSTREAM, TMT_DISKSTREAM))) return 0;
    lstrcpynW(name, prop->lpValue, min(prop->dwValueLen + 1, ARRAY_SIZE(name)));

    for (img = tc->tf->images; img; img = img->next)
        if (img->isAtlas && !wcscmp(img->name, name)) return img->image;

    if (!(img = calloc(1, sizeof(*img)))) return 0;
    img->image = load_png(tc->hTheme, L"STREAM", name);
    prepare_alpha(img->image, FALSE, &has_alpha, &has_default);
    img->isAtlas = TRUE;
    wcscpy(img->name, name);
    img->next = tc->tf->images;
    tc->tf->images = img;
    return img->image;
}

/* The stream is a resource of the theme file, which the caller has opened */
HRESULT MSSTYLES_GetPropertyStream(PTHEME_PROPERTY tp, HMODULE module, void **stream, DWORD *size)
{
    const void *data;

    if (!module) return E_INVALIDARG;
    if (!(data = get_theme_resource(module, L"STREAM", MAKEINTRESOURCEW(wcstoul(tp->lpValue + 1, NULL, 10)), size)))
        return HRESULT_FROM_WIN32(GetLastError());
    *stream = (void *)data;
    return S_OK;
}

static BOOL MSSTYLES_GetNextLong(LPCWSTR lpStringStart, LPCWSTR lpStringEnd, LPCWSTR *lpValEnd, LONG *value)
{
    LPCWSTR cur = lpStringStart;
    LONG total = 0;
    BOOL gotNeg = FALSE;

    while(cur < lpStringEnd && !(*cur >= '0' && *cur <= '9'))
    {
        if (*cur == '-')
            gotNeg = TRUE;
        cur++;
    }
    if(cur >= lpStringEnd) {
        return FALSE;
    }
    while(cur < lpStringEnd && (*cur >= '0' && *cur <= '9')) {
        total = total * 10 + (*cur - '0');
        cur++;
    }
    if(gotNeg) total = -total;
    *value = total;
    if(lpValEnd) *lpValEnd = cur;
    return TRUE;
}

static BOOL MSSTYLES_GetNextInteger(LPCWSTR lpStringStart, LPCWSTR lpStringEnd, LPCWSTR *lpValEnd, int *value)
{
    return MSSTYLES_GetNextLong(lpStringStart, lpStringEnd, lpValEnd, (LONG *)value);
}

static inline BOOL isSpace(WCHAR c)
{
    return c == ' ' || c == '\f' || c == '\n' || c == '\r' || c == '\t' || c == '\v';
}

static BOOL MSSTYLES_GetNextToken(LPCWSTR lpStringStart, LPCWSTR lpStringEnd, LPCWSTR *lpValEnd, LPWSTR lpBuff, DWORD buffSize) {
    LPCWSTR cur = lpStringStart;
    LPCWSTR start;
    LPCWSTR end;

    while(cur < lpStringEnd && (isSpace(*cur) || *cur == ',')) cur++;
    if(cur >= lpStringEnd) {
        return FALSE;
    }
    start = cur;
    while(cur < lpStringEnd && *cur != ',') cur++;
    end = cur;
    while(isSpace(*end)) end--;

    lstrcpynW(lpBuff, start, min(buffSize, end-start+1));

    if(lpValEnd) *lpValEnd = cur;
    return TRUE;
}

/***********************************************************************
 *      MSSTYLES_GetPropertyBool
 *
 * Retrieve a color value for a property 
 */
HRESULT MSSTYLES_GetPropertyBool(PTHEME_PROPERTY tp, BOOL *pfVal)
{
    *pfVal = FALSE;
    if(*tp->lpValue == 't' || *tp->lpValue == 'T')
        *pfVal = TRUE;
    return S_OK;
}

/***********************************************************************
 *      MSSTYLES_GetPropertyColor
 *
 * Retrieve a color value for a property 
 */
HRESULT MSSTYLES_GetPropertyColor(PTHEME_PROPERTY tp, COLORREF *pColor)
{
    LPCWSTR lpEnd;
    LPCWSTR lpCur;
    int red, green, blue;

    lpCur = tp->lpValue;
    lpEnd = tp->lpValue + tp->dwValueLen;

    if(!MSSTYLES_GetNextInteger(lpCur, lpEnd, &lpCur, &red)) {
        TRACE("Could not parse color property\n");
        return E_PROP_ID_UNSUPPORTED;
    }
    if(!MSSTYLES_GetNextInteger(lpCur, lpEnd, &lpCur, &green)) {
        TRACE("Could not parse color property\n");
        return E_PROP_ID_UNSUPPORTED;
    }
    if(!MSSTYLES_GetNextInteger(lpCur, lpEnd, &lpCur, &blue)) {
        TRACE("Could not parse color property\n");
        return E_PROP_ID_UNSUPPORTED;
    }
    *pColor = RGB(red,green,blue);
    return S_OK;
}

/***********************************************************************
 *      MSSTYLES_GetPropertyColor
 *
 * Retrieve a color value for a property 
 */
static HRESULT MSSTYLES_GetFont (LPCWSTR lpCur, LPCWSTR lpEnd,
                                 LPCWSTR *lpValEnd, LOGFONTW* pFont)
{
    int pointSize;
    WCHAR attr[32];

    if(!MSSTYLES_GetNextToken(lpCur, lpEnd, &lpCur, pFont->lfFaceName, LF_FACESIZE)) {
        TRACE("Property is there, but failed to get face name\n");
        *lpValEnd = lpCur;
        return E_PROP_ID_UNSUPPORTED;
    }
    if(!MSSTYLES_GetNextInteger(lpCur, lpEnd, &lpCur, &pointSize)) {
        TRACE("Property is there, but failed to get point size\n");
        *lpValEnd = lpCur;
        return E_PROP_ID_UNSUPPORTED;
    }
    pFont->lfHeight = pointSize;
    pFont->lfWeight = FW_REGULAR;
    pFont->lfCharSet = DEFAULT_CHARSET;
    while(MSSTYLES_GetNextToken(lpCur, lpEnd, &lpCur, attr, ARRAY_SIZE(attr))) {
        if(!lstrcmpiW(L"bold", attr)) pFont->lfWeight = FW_BOLD;
        else if(!lstrcmpiW(L"italic", attr)) pFont->lfItalic = TRUE;
        else if(!lstrcmpiW(L"underline", attr)) pFont->lfUnderline = TRUE;
        else if(!lstrcmpiW(L"strikeout", attr)) pFont->lfStrikeOut = TRUE;
    }
    *lpValEnd = lpCur;
    return S_OK;
}

HRESULT MSSTYLES_GetPropertyFont(PTHEME_PROPERTY tp, HDC hdc, LOGFONTW *pFont)
{
    LPCWSTR lpCur = tp->lpValue;
    LPCWSTR lpEnd = tp->lpValue + tp->dwValueLen;
    HRESULT hr; 

    ZeroMemory(pFont, sizeof(LOGFONTW));
    hr = MSSTYLES_GetFont (lpCur, lpEnd, &lpCur, pFont);
    if (SUCCEEDED (hr))
        pFont->lfHeight = -MulDiv(pFont->lfHeight, GetDeviceCaps(hdc, LOGPIXELSY), 72);

    return hr;
}

/***********************************************************************
 *      MSSTYLES_GetPropertyInt
 *
 * Retrieve an int value for a property 
 */
HRESULT MSSTYLES_GetPropertyInt(PTHEME_PROPERTY tp, int *piVal)
{
    if(!MSSTYLES_GetNextInteger(tp->lpValue, (tp->lpValue + tp->dwValueLen), NULL, piVal)) {
        TRACE("Could not parse int property\n");
        return E_PROP_ID_UNSUPPORTED;
    }
    return S_OK;
}

/***********************************************************************
 *      MSSTYLES_GetPropertyIntList
 *
 * Retrieve an int list value for a property 
 */
HRESULT MSSTYLES_GetPropertyIntList(PTHEME_PROPERTY tp, INTLIST *pIntList)
{
    int i;
    LPCWSTR lpCur = tp->lpValue;
    LPCWSTR lpEnd = tp->lpValue + tp->dwValueLen;

    for(i=0; i < MAX_INTLIST_COUNT; i++) {
        if(!MSSTYLES_GetNextInteger(lpCur, lpEnd, &lpCur, &pIntList->iValues[i]))
            break;
    }
    pIntList->iValueCount = i;
    return S_OK;
}

/***********************************************************************
 *      MSSTYLES_GetPropertyPosition
 *
 * Retrieve a position value for a property 
 */
HRESULT MSSTYLES_GetPropertyPosition(PTHEME_PROPERTY tp, POINT *pPoint)
{
    int x,y;
    LPCWSTR lpCur = tp->lpValue;
    LPCWSTR lpEnd = tp->lpValue + tp->dwValueLen;

    if(!MSSTYLES_GetNextInteger(lpCur, lpEnd, &lpCur, &x)) {
        TRACE("Could not parse position property\n");
        return E_PROP_ID_UNSUPPORTED;
    }
    if(!MSSTYLES_GetNextInteger(lpCur, lpEnd, &lpCur, &y)) {
        TRACE("Could not parse position property\n");
        return E_PROP_ID_UNSUPPORTED;
    }
    pPoint->x = x;
    pPoint->y = y;
    return S_OK;
}

/***********************************************************************
 *      MSSTYLES_GetPropertyString
 *
 * Retrieve a string value for a property 
 */
HRESULT MSSTYLES_GetPropertyString(PTHEME_PROPERTY tp, LPWSTR pszBuff, int cchMaxBuffChars)
{
    lstrcpynW(pszBuff, tp->lpValue, min(tp->dwValueLen+1, cchMaxBuffChars));
    return S_OK;
}

/***********************************************************************
 *      MSSTYLES_GetPropertyRect
 *
 * Retrieve a rect value for a property 
 */
HRESULT MSSTYLES_GetPropertyRect(PTHEME_PROPERTY tp, RECT *pRect)
{
    LPCWSTR lpCur = tp->lpValue;
    LPCWSTR lpEnd = tp->lpValue + tp->dwValueLen;

    MSSTYLES_GetNextLong(lpCur, lpEnd, &lpCur, &pRect->left);
    MSSTYLES_GetNextLong(lpCur, lpEnd, &lpCur, &pRect->top);
    MSSTYLES_GetNextLong(lpCur, lpEnd, &lpCur, &pRect->right);
    if(!MSSTYLES_GetNextLong(lpCur, lpEnd, &lpCur, &pRect->bottom)) {
        TRACE("Could not parse rect property\n");
        return E_PROP_ID_UNSUPPORTED;
    }
    return S_OK;
}

/***********************************************************************
 *      MSSTYLES_GetPropertyMargins
 *
 * Retrieve a margins value for a property 
 */
HRESULT MSSTYLES_GetPropertyMargins(PTHEME_PROPERTY tp, RECT *prc, MARGINS *pMargins)
{
    LPCWSTR lpCur = tp->lpValue;
    LPCWSTR lpEnd = tp->lpValue + tp->dwValueLen;

    MSSTYLES_GetNextInteger(lpCur, lpEnd, &lpCur, &pMargins->cxLeftWidth);
    MSSTYLES_GetNextInteger(lpCur, lpEnd, &lpCur, &pMargins->cxRightWidth);
    MSSTYLES_GetNextInteger(lpCur, lpEnd, &lpCur, &pMargins->cyTopHeight);
    if(!MSSTYLES_GetNextInteger(lpCur, lpEnd, &lpCur, &pMargins->cyBottomHeight)) {
        TRACE("Could not parse margins property\n");
        return E_PROP_ID_UNSUPPORTED;
    }
    return S_OK;
}
