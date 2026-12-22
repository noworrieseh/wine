/*
 * The part of the immersive shell that a Windows 10 explorer uses for its Start button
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

#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "unknwn.h"

extern HINSTANCE twinui_instance;

extern HRESULT start_menu_init(void);
extern void start_menu_toggle(void);
extern void start_menu_search(void);
extern void start_menu_close(void);
extern void start_menu_context( POINT pt );
extern BOOL start_menu_visible(void);
extern HWND start_menu_tray(void);
extern IUnknown *immersive_shell(void);
