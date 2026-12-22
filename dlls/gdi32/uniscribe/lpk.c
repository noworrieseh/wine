/*
 * Text layout for the edit control of comctl32 version 6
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
 *
 * Notes:
 * The native comctl32 lays out, measures and draws the text of its edit
 * control through LpkEditControl, a table of functions that it looks up in
 * lpk or gdi32, and it doesn't check whether the table exists. Neither the
 * table nor the data of the control that the functions get are documented,
 * so only the parts that are needed here are declared.
 */

#include <stdarg.h>
#include <stdlib.h>

#include "windef.h"
#include "winbase.h"
#include "winerror.h"
#include "wingdi.h"
#include "winuser.h"
#include "winnls.h"
#include "usp10.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(lpk);

/* data of an edit control, only the first part */
struct edit
{
    HANDLE      text;
    UINT        alloc_len;
    UINT        max_len;
    UINT        len;
    UINT        line_count;
    UINT        sel_start;
    UINT        sel_end;
    UINT        caret;
    UINT        caret_line;
    UINT        first_visible;       /* line, or character in a single line control */
    UINT        visible_lines;
    INT         x_offset;            /* horizontal scroll position in pixels */
    UINT        password_char;
    INT         password_width;
    HWND        hwnd;
    void       *unknown1;
    RECT        format_rect;
    HWND        parent;
    POINT       prev_mouse;
    UINT        prev_keys;
    UINT        flags;
    UINT        flags2;
    WORD        unknown2;
    WORD        char_size;           /* always sizeof(WCHAR) */
    UINT       *line_starts;
    UINT        format;              /* ES_LEFT, ES_CENTER or ES_RIGHT */
    void       *word_break_proc;
    INT         max_width;
    void       *undo[4];
    HFONT       font;
    INT         ave_char_width;
    INT         line_height;
    INT         overhang;
    INT         sys_char_width;
    INT         sys_char_height;
    HWND        listbox;
    INT        *tab_stops;           /* number of tab stops, then their positions in pixels */
    void       *char_widths;
    BYTE        charset;
    UINT        unknown3[4];
    INT         left_margin;
    INT         right_margin;
};

#ifdef _WIN64
C_ASSERT( offsetof( struct edit, len ) == 0x10 );
C_ASSERT( offsetof( struct edit, hwnd ) == 0x40 );
C_ASSERT( offsetof( struct edit, format_rect ) == 0x50 );
C_ASSERT( offsetof( struct edit, flags ) == 0x74 );
C_ASSERT( offsetof( struct edit, line_starts ) == 0x80 );
C_ASSERT( offsetof( struct edit, format ) == 0x88 );
C_ASSERT( offsetof( struct edit, font ) == 0xc0 );
C_ASSERT( offsetof( struct edit, line_height ) == 0xcc );
C_ASSERT( offsetof( struct edit, tab_stops ) == 0xe8 );
C_ASSERT( offsetof( struct edit, left_margin ) == 0x10c );
#endif

#define EDIT_FLAG_FOCUSED    0x0008
#define EDIT_FLAG_NOHIDESEL  0x0800

#define CLUSTER_CONTEXT 32  /* characters before a position that can matter for its cluster */

struct layout
{
    SCRIPT_STRING_ANALYSIS ssa;
    int                    len;
    int                    width;
};

static BOOL is_blank( WCHAR ch )
{
    return ch == ' ' || ch == '\t';
}

/* lay out a line of text, or the characters that are shown for a password */
static void layout_init( struct layout *layout, const struct edit *edit, HDC hdc, const WCHAR *text, int len )
{
    SCRIPT_CONTROL control = {0};
    SCRIPT_STATE state = {0};
    INT default_tab = max( edit->ave_char_width, 1 ) * 8;
    SCRIPT_TABDEF tabdef = { 1, 4 /* pixels */, &default_tab, 0 };
    WCHAR *password = NULL;
    const SIZE *size;
    HRESULT hr;
    int i;

    layout->ssa = NULL;
    layout->len = max( len, 0 );
    layout->width = 0;
    if (!hdc || len <= 0) return;

    if (edit->password_char)
    {
        if (!(password = malloc( len * sizeof(WCHAR) ))) return;
        for (i = 0; i < len; i++) password[i] = edit->password_char;
        text = password;
    }
    if (edit->tab_stops && edit->tab_stops[0] > 0)
    {
        tabdef.cTabStops = edit->tab_stops[0];
        tabdef.pTabStops = edit->tab_stops + 1;
    }

    hr = ScriptStringAnalyse( hdc, text, len, len * 3 / 2 + 16, -1, SSA_LINK | SSA_FALLBACK | SSA_GLYPHS | SSA_TAB,
                              0, &control, &state, NULL, &tabdef, NULL, &layout->ssa );
    if (FAILED(hr))
    {
        WARN( "failed to analyse %s, hr %#lx\n", debugstr_wn( text, len ), hr );
        layout->ssa = NULL;
    }
    else if ((size = ScriptString_pSize( layout->ssa ))) layout->width = size->cx;
    free( password );
}

static void layout_free( struct layout *layout )
{
    if (layout->ssa) ScriptStringFree( &layout->ssa );
}

/* position of the caret in front of a character, relative to the start of the text */
static int layout_get_x( struct layout *layout, int pos )
{
    int x = 0;

    if (!layout->ssa || pos < 0) return 0;
    if (pos < layout->len) ScriptStringCPtoX( layout->ssa, pos, FALSE, &x );
    else ScriptStringCPtoX( layout->ssa, layout->len - 1, TRUE, &x );
    return x;
}

/* client coordinate of the start of the text */
static int get_text_left( const struct edit *edit, int width )
{
    int space = edit->format_rect.right - edit->format_rect.left - width;
    int x = edit->format_rect.left - edit->x_offset;

    if (space <= 0) return x;
    if (edit->format == ES_CENTER) return x + space / 2;
    if (edit->format == ES_RIGHT) return x + space;
    return x;
}

/* logical attributes of the character at a position, with enough text around it */
static SCRIPT_LOGATTR get_char_attributes( const WCHAR *text, UINT len, UINT pos )
{
    UINT start = pos > CLUSTER_CONTEXT ? pos - CLUSTER_CONTEXT : 0;
    UINT end = min( len, pos + CLUSTER_CONTEXT );
    SCRIPT_LOGATTR ret = { .fCharStop = 1 };
    const SCRIPT_LOGATTR *attr;
    SCRIPT_STRING_ANALYSIS ssa;

    if (IS_LOW_SURROGATE( text[start] ) && start < pos) start++;
    if (FAILED( ScriptStringAnalyse( NULL, text + start, end - start, 0, -1, SSA_BREAK, 0,
                                     NULL, NULL, NULL, NULL, NULL, &ssa ))) return ret;
    if ((attr = ScriptString_pLogAttr( ssa ))) ret = attr[pos - start];
    ScriptStringFree( &ssa );
    return ret;
}

/* check if the caret can be in front of a character */
static BOOL is_caret_stop( const WCHAR *text, UINT len, UINT pos )
{
    if (!pos || pos >= len) return TRUE;
    /* line ends are \r\n, or \r\r\n where a line was wrapped */
    if (text[pos] == '\n' && text[pos - 1] == '\r') return FALSE;
    if (text[pos] == '\r' && text[pos - 1] == '\r' && pos + 1 < len && text[pos + 1] == '\n') return FALSE;
    if (IS_SURROGATE_PAIR( text[pos - 1], text[pos] )) return FALSE;
    if (text[pos] < 0x300) return TRUE;  /* first combining character */
    return get_char_attributes( text, len, pos ).fCharStop;
}

/* check if a word starts at a position; the blanks behind a word belong to it */
static BOOL is_word_start( const WCHAR *text, UINT len, UINT pos )
{
    if (!pos || pos >= len) return TRUE;
    if (!is_caret_stop( text, len, pos )) return FALSE;
    if (text[pos] == '\r' || text[pos] == '\n') return TRUE;
    if (text[pos - 1] == '\r' || text[pos - 1] == '\n') return TRUE;
    if (is_blank( text[pos] )) return FALSE;
    if (is_blank( text[pos - 1] )) return TRUE;
    /* scripts that don't separate words with blanks */
    if (text[pos] >= 0xe00 && text[pos - 1] >= 0xe00) return get_char_attributes( text, len, pos ).fSoftBreak;
    return FALSE;
}

static BOOL WINAPI edit_create( struct edit *edit, HWND hwnd )
{
    TRACE( "%p %p\n", edit, hwnd );
    return TRUE;
}

static int WINAPI edit_ich_to_x( struct edit *edit, HDC hdc, const WCHAR *text, UINT len, UINT pos )
{
    struct layout layout;
    int x;

    layout_init( &layout, edit, hdc, text, len );
    x = get_text_left( edit, layout.width ) + layout_get_x( &layout, min( pos, len ));
    layout_free( &layout );
    TRACE( "%p %s pos %u: %d\n", edit, edit->password_char ? "password" : debugstr_wn( text, len ), pos, x );
    return x;
}

static UINT WINAPI edit_x_to_ich( struct edit *edit, HDC hdc, const WCHAR *text, UINT len, int x )
{
    struct layout layout;
    int pos = 0, trailing = 0;

    layout_init( &layout, edit, hdc, text, len );
    x -= get_text_left( edit, layout.width );
    if (layout.ssa)
    {
        if (x >= layout.width) pos = len;
        else if (x > 0 && ScriptStringXtoCP( layout.ssa, x, &pos, &trailing ) == S_OK) pos += trailing;
        pos = min( max( pos, 0 ), (int)len );
    }
    layout_free( &layout );
    TRACE( "%p len %u x %d: %d\n", edit, len, x, pos );
    return pos;
}

static UINT WINAPI edit_len_in_width( struct edit *edit, HDC hdc, const WCHAR *text, UINT len, int width )
{
    struct layout layout;
    UINT count = 0;
    int *widths, x = 0;

    if (width <= 0 || !len) return 0;
    len = min( len, width + 1 );  /* the rest of a long paragraph can't fit */

    layout_init( &layout, edit, hdc, text, len );
    if (!layout.ssa || layout.width <= width) count = len;
    else if ((widths = malloc( len * sizeof(*widths) )))
    {
        if (ScriptStringGetLogicalWidths( layout.ssa, widths ) == S_OK)
        {
            while (count < len && x + widths[count] <= width) x += widths[count++];
            while (count && !is_caret_stop( text, len, count )) count--;
        }
        free( widths );
    }
    layout_free( &layout );
    TRACE( "%p len %u width %d: %u\n", edit, len, width, count );
    return count;
}

static int WINAPI edit_get_line_width( struct edit *edit, HDC hdc, const WCHAR *text, UINT len )
{
    struct layout layout;

    layout_init( &layout, edit, hdc, text, len );
    layout_free( &layout );
    return layout.width;
}

static void WINAPI edit_draw_text( struct edit *edit, HDC hdc, const WCHAR *text, UINT len,
                                   int sel_start, int sel_end, int y )
{
    struct layout layout;
    RECT rect;
    int saved;

    TRACE( "%p %p %s sel %d-%d y %d\n", edit, hdc, edit->password_char ? "password" : debugstr_wn( text, len ),
           sel_start, sel_end, y );

    SetRect( &rect, edit->format_rect.left - edit->left_margin, y,
             edit->format_rect.right + edit->right_margin, y + edit->line_height );

    /* behind transparent text the caller has already drawn the background */
    if (GetBkMode( hdc ) == OPAQUE) ExtTextOutW( hdc, 0, 0, ETO_OPAQUE, &rect, NULL, 0, NULL );

    if (!(edit->flags & (EDIT_FLAG_FOCUSED | EDIT_FLAG_NOHIDESEL))) sel_start = sel_end = 0;
    sel_start = min( max( sel_start, 0 ), (int)len );
    sel_end = min( max( sel_end, 0 ), (int)len );

    layout_init( &layout, edit, hdc, text, len );
    if (layout.ssa)
    {
        saved = SaveDC( hdc );
        IntersectClipRect( hdc, rect.left, rect.top, rect.right, rect.bottom );
        ScriptStringOut( layout.ssa, get_text_left( edit, layout.width ), y, 0, NULL, sel_start, sel_end, FALSE );
        RestoreDC( hdc, saved );
    }
    layout_free( &layout );
}

/* scroll the text of a single line control so that the caret can be seen */
static BOOL WINAPI edit_hscroll( struct edit *edit, HDC hdc, const WCHAR *text )
{
    int space = edit->format_rect.right - edit->format_rect.left;
    int x, offset = edit->x_offset, first = 0, trailing = 0;
    struct layout layout;

    layout_init( &layout, edit, hdc, text, edit->len );
    if (layout.width <= space || space <= 0) offset = 0;
    else
    {
        x = layout_get_x( &layout, min( edit->caret, edit->len ));
        if (x < offset) offset = x - space / 4;
        else if (x > offset + space) offset = x - space + space / 4;
        offset = max( 0, min( offset, layout.width - space + 1 ));
        if (offset) ScriptStringXtoCP( layout.ssa, offset, &first, &trailing );
    }
    layout_free( &layout );

    TRACE( "%p caret %u: %d -> %d\n", edit, edit->caret, edit->x_offset, offset );
    edit->first_visible = max( first, 0 );
    if (offset == edit->x_offset) return FALSE;
    edit->x_offset = offset;
    return TRUE;
}

static UINT WINAPI edit_move_selection( struct edit *edit, HDC hdc, const WCHAR *text, UINT pos, BOOL backward )
{
    UINT len = edit->len;

    if (backward)
    {
        if (pos) do pos--; while (!is_caret_stop( text, len, pos ));
    }
    else if (pos < len)
    {
        do pos++; while (!is_caret_stop( text, len, pos ));
    }
    return pos;
}

static BOOL WINAPI edit_verify_text( struct edit *edit, HDC hdc, const WCHAR *text, UINT pos,
                                     const WCHAR *insert, UINT insert_len )
{
    return TRUE;
}

static void WINAPI edit_next_word( struct edit *edit, HDC hdc, const WCHAR *text, UINT pos, BOOL left,
                                   UINT *word_start, UINT *word_end )
{
    UINT start = min( pos, edit->len ), end;

    if (left && start) start--;
    while (!is_word_start( text, edit->len, start )) start--;
    end = min( start + 1, edit->len );
    while (!is_word_start( text, edit->len, end )) end++;

    TRACE( "%p pos %u left %d: %u-%u\n", edit, pos, left, start, end );
    if (word_start) *word_start = start;
    if (word_end) *word_end = end;
}

static void WINAPI edit_set_menu( struct edit *edit, HMENU menu )
{
    /* the commands for the reading order and Unicode control characters stay disabled */
    TRACE( "%p %p\n", edit, menu );
}

static int WINAPI edit_process_menu( struct edit *edit, UINT cmd )
{
    TRACE( "%p %#x\n", edit, cmd );
    return 0;
}

static BOOL WINAPI edit_create_caret( struct edit *edit, HDC hdc, int width, int height, UINT hkl )
{
    TRACE( "%p %dx%d\n", edit, width, height );
    return CreateCaret( edit->hwnd, NULL, width, height );
}

static UINT WINAPI edit_adjust_caret( struct edit *edit, HDC hdc, const WCHAR *text, UINT pos )
{
    while (!is_caret_stop( text, edit->len, pos )) pos++;
    return pos;
}

/***********************************************************************
 *           LpkEditControl    (GDI32.@)
 */
const void * const LpkEditControl[14] =
{
    edit_create,
    edit_ich_to_x,
    edit_x_to_ich,
    edit_len_in_width,
    edit_get_line_width,
    edit_draw_text,
    edit_hscroll,
    edit_move_selection,
    edit_verify_text,
    edit_next_word,
    edit_set_menu,
    edit_process_menu,
    edit_create_caret,
    edit_adjust_caret,
};
