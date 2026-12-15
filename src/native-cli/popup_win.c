#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdarg.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <vterm.h>
#include "popup.h"

/* ---------------- Lightweight VT100/UTF-8 Window ---------------- */

typedef struct {
    wchar_t ch;
    attr_t attr;
} UiCell;

struct KtyWindow {
    int top, left, rows, cols;
    int cur_y, cur_x;
    attr_t cur_attr;
    UiCell *cells;
};

static WINDOW *g_screen;
static WINDOW *g_window;
static int g_cursor_visible;

static WINDOW *win_create(int rows, int cols, int top, int left) {
    if (rows < 1) rows = 1;
    if (cols < 1) cols = 1;
    WINDOW *w = (WINDOW *)calloc(1, sizeof *w);
    if (!w) return NULL;
    w->top = top;
    w->left = left;
    w->rows = rows;
    w->cols = cols;
    w->cells = (UiCell *)calloc((size_t)rows * (size_t)cols, sizeof(UiCell));
    if (!w->cells) { free(w); return NULL; }
    for (int i = 0; i < rows * cols; i++) w->cells[i].ch = L' ';
    return w;
}

static void win_destroy(WINDOW *w) {
    if (!w) return;
    free(w->cells);
    free(w);
}

static void win_resize_inplace(WINDOW *w, int rows, int cols, int top, int left) {
    if (!w) return;
    if (rows < 1) rows = 1;
    if (cols < 1) cols = 1;
    UiCell *cells = (UiCell *)calloc((size_t)rows * (size_t)cols, sizeof(UiCell));
    if (!cells) return;
    for (int i = 0; i < rows * cols; i++) cells[i].ch = L' ';
    free(w->cells);
    w->cells = cells;
    w->rows = rows;
    w->cols = cols;
    w->top = top;
    w->left = left;
    if (w->cur_y >= rows) w->cur_y = rows - 1;
    if (w->cur_x >= cols) w->cur_x = cols - 1;
    if (w->cur_y < 0) w->cur_y = 0;
    if (w->cur_x < 0) w->cur_x = 0;
}

int getmaxy(const WINDOW *w) { return w ? w->rows : 0; }
int getmaxx(const WINDOW *w) { return w ? w->cols : 0; }
void kty_getyx(const WINDOW *w, int *y, int *x) {
    if (y) *y = w ? w->cur_y : 0;
    if (x) *x = w ? w->cur_x : 0;
}

int werase(WINDOW *w) {
    if (!w) return ERR;
    for (int i = 0; i < w->rows * w->cols; i++) {
        w->cells[i].ch = L' ';
        w->cells[i].attr = A_NORMAL;
    }
    w->cur_y = 0;
    w->cur_x = 0;
    return OK;
}

int wmove(WINDOW *w, int y, int x) {
    if (!w) return ERR;
    if (y < 0) y = 0;
    if (y >= w->rows) y = w->rows - 1;
    if (x < 0) x = 0;
    if (x >= w->cols) x = w->cols - 1;
    w->cur_y = y;
    w->cur_x = x;
    return OK;
}

int wattron(WINDOW *w, attr_t a) { if (w) w->cur_attr |= a; return OK; }
int wattroff(WINDOW *w, attr_t a) { if (w) w->cur_attr &= ~a; return OK; }
int curs_set(int visibility) { g_cursor_visible = visibility != 0; return OK; }

static void win_put_cell(WINDOW *w, int y, int x, wchar_t ch, attr_t attr) {
    if (!w || y < 0 || y >= w->rows || x < 0 || x >= w->cols) return;
    w->cells[y * w->cols + x].ch = ch;
    w->cells[y * w->cols + x].attr = attr;
}

int box(WINDOW *w, int verch, int horch) {
    (void)verch; (void)horch;
    if (!w || w->rows < 2 || w->cols < 2) return ERR;
    attr_t a = w->cur_attr;
    win_put_cell(w, 0, 0, 0x250C, a); /* ┌ */
    win_put_cell(w, 0, w->cols - 1, 0x2510, a); /* ┐ */
    win_put_cell(w, w->rows - 1, 0, 0x2514, a); /* └ */
    win_put_cell(w, w->rows - 1, w->cols - 1, 0x2518, a); /* ┘ */
    for (int x = 1; x < w->cols - 1; x++) {
        win_put_cell(w, 0, x, 0x2500, a); /* ─ */
        win_put_cell(w, w->rows - 1, x, 0x2500, a);
    }
    for (int y = 1; y < w->rows - 1; y++) {
        win_put_cell(w, y, 0, 0x2502, a); /* │ */
        win_put_cell(w, y, w->cols - 1, 0x2502, a);
    }
    return OK;
}

int mvwhline(WINDOW *w, int y, int x, int ch, int n) {
    if (!w || y < 0 || y >= w->rows) return ERR;
    for (int i = 0; i < n && x + i < w->cols; i++) {
        if (x + i >= 0) win_put_cell(w, y, x + i, (wchar_t)ch, w->cur_attr);
    }
    return OK;
}

int mvwaddnwstr(WINDOW *w, int y, int x, const wchar_t *s, int n) {
    if (!w || !s || y < 0 || y >= w->rows) return ERR;
    w->cur_y = y;
    w->cur_x = x;
    for (int i = 0; (n < 0 || i < n) && s[i]; i++) {
        if (w->cur_x >= w->cols) break;
        if (w->cur_x >= 0) win_put_cell(w, y, w->cur_x, s[i], w->cur_attr);
        w->cur_x++;
    }
    if (w->cur_x >= w->cols) w->cur_x = w->cols - 1;
    return OK;
}

int waddnstr(WINDOW *w, const char *s, int n) {
    if (!w || !s) return ERR;
    size_t slen = strlen(s);
    if (n >= 0 && (size_t)n < slen) slen = (size_t)n;
    if (slen == 0) return OK;
    wchar_t wbuf[1024];
    int wn = MultiByteToWideChar(CP_UTF8, 0, s, (int)slen, wbuf, 1023);
    if (wn <= 0) return OK;
    wbuf[wn] = 0;
    return mvwaddnwstr(w, w->cur_y, w->cur_x, wbuf, wn);
}

int mvwaddnstr(WINDOW *w, int y, int x, const char *s, int n) {
    if (!w) return ERR;
    w->cur_y = y;
    w->cur_x = x;
    return waddnstr(w, s, n);
}

int mvwprintw(WINDOW *w, int y, int x, const char *fmt, ...) {
    if (!w || !fmt) return ERR;
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    return mvwaddnstr(w, y, x, buf, (int)strlen(buf));
}

/* ---------------- TerminalView (libvterm) ---------------- */

enum { HISTORY_LINES = 2000 };
typedef struct { VTermScreenCell *cells; int cols; } HistoryLine;
struct TerminalView {
    VTerm *term;
    VTermScreen *screen;
    int (*clickable_ip)(const char *);
    KtySession *session;
    int history_start, history_count, scroll;
    int selection_start, selection_end, selecting;
    wchar_t search[128];
    int search_length, match_row, match_col;
    HistoryLine history[HISTORY_LINES];
};

static int history_push(int cols, const VTermScreenCell *cells, void *context) {
    TerminalView *view = (TerminalView *)context;
    if (cols <= 0) return 0;
    VTermScreenCell *snapshot = (VTermScreenCell *)malloc((size_t)cols * sizeof *snapshot);
    if (!snapshot) return 0;
    memcpy(snapshot, cells, (size_t)cols * sizeof *snapshot);
    int index = (view->history_start + view->history_count) % HISTORY_LINES;
    free(view->history[index].cells);
    view->history[index] = (HistoryLine){ snapshot, cols };
    if (view->history_count == HISTORY_LINES) {
        view->history_start = (index + 1) % HISTORY_LINES;
        if (view->match_row >= 0) view->match_row--;
    } else view->history_count++;
    if (view->scroll && view->scroll < view->history_count) view->scroll++;
    return 1;
}

static const VTermScreenCallbacks history_callbacks = { .sb_pushline = history_push };

void view_scroll(TerminalView *view, int lines) {
    if (!view) return;
    view_selection_clear(view);
    view->scroll += lines;
    if (view->scroll < 0) view->scroll = 0;
    if (view->scroll > view->history_count) view->scroll = view->history_count;
}

static int absolute_cell(TerminalView *view, int row, int col, VTermScreenCell *cell) {
    if (row >= view->history_count)
        return vterm_screen_get_cell(view->screen, (VTermPos){ row - view->history_count, col }, cell);
    if (row < 0) return 0;
    int index = (view->history_start + row) % HISTORY_LINES;
    HistoryLine *line = &view->history[index];
    if (col >= line->cols) return 0;
    *cell = line->cells[col];
    return 1;
}

static int visible_cell(TerminalView *view, int row, int col, VTermScreenCell *cell) {
    return absolute_cell(view, row + view->history_count - view->scroll, col, cell);
}

static int match_end(TerminalView *view, int row, int col, int cols) {
    int position = 0;
    while (position < view->search_length && col < cols) {
        VTermScreenCell cell = {0};
        if (!absolute_cell(view, row, col, &cell) || cell.chars[0] == UINT32_MAX) return -1;
        if (!cell.chars[0]) cell.chars[0] = ' ';
        for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && cell.chars[i] &&
                        position < view->search_length; i++)
            if (towlower((wint_t)cell.chars[i]) != towlower(view->search[position++])) return -1;
        col += cell.width == 2 ? 2 : 1;
    }
    return position == view->search_length ? col : -1;
}

int view_search(TerminalView *view, const char *query, int direction) {
    if (!view) return 0;
    if (query) {
        int wn = MultiByteToWideChar(CP_UTF8, 0, query, -1, view->search,
                                     (int)(sizeof view->search / sizeof *view->search));
        view->search_length = wn > 0 ? wn - 1 : 0;
        view->match_row = -1;
        if (!*query) { view->scroll = 0; return 1; }
    }
    if (!view->search_length) return 0;
    int rows, cols;
    vterm_get_size(view->term, &rows, &cols);
    int total = (view->history_count + rows) * cols;
    int start = view->match_row >= 0 ? view->match_row * cols + view->match_col :
        (direction > 0 ? view->history_count * cols - 1 : (view->history_count + rows) * cols);
    for (int i = 1; i <= total; i++) {
        int position = (start + i * direction + total) % total;
        int row = position / cols, col = position % cols;
        if (match_end(view, row, col, cols) < 0) continue;
        view->match_row = row;
        view->match_col = col;
        view_selection_clear(view);
        view->scroll = view->history_count - row + rows / 2;
        if (view->scroll < 0) view->scroll = 0;
        if (view->scroll > view->history_count) view->scroll = view->history_count;
        return 1;
    }
    return 0;
}

static void style_search_match(TerminalView *view, int row, int col, int cols,
                               int *end, VTermScreenCell *cell) {
    if (!view->search_length) return;
    int absolute = row + view->history_count - view->scroll;
    if (col >= *end) *end = match_end(view, absolute, col, cols);
    if (col < *end) {
        cell->attrs.underline = 1;
        if (absolute == view->match_row && col >= view->match_col &&
            col < view->match_col + view->search_length) cell->attrs.bold = 1;
        vterm_color_indexed(&cell->fg, 3);
    }
}

static uint32_t char_at(TerminalView *view, int row, int col) {
    VTermScreenCell cell = {0};
    return visible_cell(view, row, col, &cell) ? cell.chars[0] : 0;
}

static int ip_character(uint32_t c) { return c == '.' || (c >= '0' && c <= '9'); }

int view_ip_at(TerminalView *view, int row, int col, char ip[16]) {
    if (!view || row < 0 || col < 0) return 0;
    int rows, cols;
    vterm_get_size(view->term, &rows, &cols);
    if (row >= rows || col >= cols || !ip_character(char_at(view, row, col))) return 0;
    int first = col, last = col + 1;
    while (first > 0 && ip_character(char_at(view, row, first - 1))) first--;
    while (last < cols && ip_character(char_at(view, row, last))) last++;
    if (last - first > 15) return 0;
    for (int i = first; i < last; i++) ip[i - first] = (char)char_at(view, row, i);
    ip[last - first] = 0;
    return 1;
}

static void style_clickable_ip(TerminalView *view, int row, int col, int *end, VTermScreenCell *cell) {
    if (!view->clickable_ip) return;
    if (col >= *end && ip_character(cell->chars[0]) &&
        (col == 0 || !ip_character(char_at(view, row, col - 1)))) {
        char ip[16];
        if (view_ip_at(view, row, col, ip) && view->clickable_ip(ip))
            *end = col + (int)strlen(ip);
    }
    if (col < *end) {
        vterm_color_indexed(&cell->fg, 6);
        cell->attrs.bold = 1;
        cell->attrs.reverse = 0;
    }
}

static void terminal_reply(const char *data, size_t length, void *context) {
    TerminalView *view = (TerminalView *)context;
    if (view->session) plat_session_write(view->session, data, length);
}

TerminalView *view_new(KtySession *session, int rows, int cols, int (*clickable_ip)(const char *)) {
    TerminalView *v = (TerminalView *)calloc(1, sizeof *v);
    if (!v) return NULL;
    v->term = vterm_new(rows > 0 ? rows : 24, cols > 0 ? cols : 80);
    if (!v->term) { free(v); return NULL; }
    v->clickable_ip = clickable_ip;
    v->match_row = -1;
    v->session = session;
    vterm_output_set_callback(v->term, terminal_reply, v);
    vterm_set_utf8(v->term, 1);
    v->screen = vterm_obtain_screen(v->term);
    vterm_screen_enable_altscreen(v->screen, 1);
    vterm_screen_reset(v->screen, 1);
    vterm_screen_set_callbacks(v->screen, &history_callbacks, v);
    return v;
}

void view_free(TerminalView *v) {
    if (v) {
        for (int i = 0; i < HISTORY_LINES; i++) free(v->history[i].cells);
        vterm_free(v->term);
        free(v);
    }
}

void view_feed(TerminalView *v, const char *data, size_t len) {
    if (v) vterm_input_write(v->term, data, len);
}

void view_resize(TerminalView *v, int rows, int cols) {
    if (!v || rows <= 0 || cols <= 0) return;
    int old_rows, old_cols;
    vterm_get_size(v->term, &old_rows, &old_cols);
    if (rows == old_rows && cols == old_cols) return;
    view_selection_clear(v);
    v->match_row = -1;
    vterm_set_size(v->term, rows, cols);
}

void view_set_session(TerminalView *view, KtySession *session) {
    if (view) view->session = session;
}

static void emit_colour(char *buffer, size_t size, VTermColor colour, int background_colour) {
    if (VTERM_COLOR_IS_DEFAULT_FG(&colour) || VTERM_COLOR_IS_DEFAULT_BG(&colour))
        snprintf(buffer, size, ";%d", background_colour ? 49 : 39);
    else if (VTERM_COLOR_IS_INDEXED(&colour) && colour.indexed.idx < 8)
        snprintf(buffer, size, ";%d", (background_colour ? 40 : 30) + colour.indexed.idx);
    else if (VTERM_COLOR_IS_INDEXED(&colour))
        snprintf(buffer, size, ";%d;5;%d", background_colour ? 48 : 38, colour.indexed.idx);
    else snprintf(buffer, size, ";%d;2;%d;%d;%d", background_colour ? 48 : 38,
                  colour.rgb.red, colour.rgb.green, colour.rgb.blue);
}

static void emit_style(VTermScreenCell cell, void (*consume)(void *, const char *, int), void *ctx) {
    char foreground[64], background_colour[64], style[256];
    emit_colour(foreground, sizeof foreground, cell.fg, 0);
    emit_colour(background_colour, sizeof background_colour, cell.bg, 1);
    int n = snprintf(style, sizeof style, "\033[0%s%s%s%s%s%s%sm",
        cell.attrs.bold ? ";1" : "", cell.attrs.italic ? ";3" : "", cell.attrs.underline ? ";4" : "",
        cell.attrs.blink ? ";5" : "", cell.attrs.reverse ? ";7" : "", foreground, background_colour);
    consume(ctx, style, n);
}

static void emit_character(uint32_t ch, void (*consume)(void *, const char *, int), void *ctx) {
    char bytes[4];
    int n;
    if (ch < 0x80) { bytes[0] = (char)ch; n = 1; }
    else if (ch < 0x800) { bytes[0] = (char)(0xc0 | (ch >> 6)); bytes[1] = (char)(0x80 | (ch & 63)); n = 2; }
    else if (ch < 0x10000) { bytes[0] = (char)(0xe0 | (ch >> 12)); bytes[1] = (char)(0x80 | ((ch >> 6) & 63)); bytes[2] = (char)(0x80 | (ch & 63)); n = 3; }
    else { bytes[0] = (char)(0xf0 | (ch >> 18)); bytes[1] = (char)(0x80 | ((ch >> 12) & 63)); bytes[2] = (char)(0x80 | ((ch >> 6) & 63)); bytes[3] = (char)(0x80 | (ch & 63)); n = 4; }
    consume(ctx, bytes, n);
}

static int selection_position(TerminalView *view, int row, int col) {
    int rows, cols;
    vterm_get_size(view->term, &rows, &cols);
    row = row < 0 ? 0 : row >= rows ? rows - 1 : row;
    col = col < 0 ? 0 : col >= cols ? cols - 1 : col;
    VTermScreenCell cell;
    if (col > 0 && visible_cell(view, row, col, &cell) && cell.chars[0] == UINT32_MAX) col--;
    return row * cols + col;
}

void view_selection_start(TerminalView *view, int row, int col) {
    if (!view) return;
    view->selecting = 1;
    view->selection_start = view->selection_end = selection_position(view, row, col);
}

void view_selection_move(TerminalView *view, int row, int col) {
    if (view && view->selecting) view->selection_end = selection_position(view, row, col);
}

void view_selection_clear(TerminalView *view) { if (view) view->selecting = 0; }

static int selected_cell(const TerminalView *view, int position) {
    int start = view->selection_start, end = view->selection_end;
    return view->selecting && start != end &&
        ((position >= start && position <= end) || (position >= end && position <= start));
}

typedef struct { char *text; size_t length, capacity; int overflow; } SelectionText;
static void append_selection(void *context, const char *bytes, int length) {
    SelectionText *text = (SelectionText *)context;
    if ((size_t)length > text->capacity - text->length) { text->overflow = 1; return; }
    memcpy(text->text + text->length, bytes, (size_t)length);
    text->length += (size_t)length;
}

size_t view_selection_copy(TerminalView *view, char *buffer, size_t capacity) {
    if (!view || !view->selecting || view->selection_start == view->selection_end) return 0;
    int rows, cols;
    vterm_get_size(view->term, &rows, &cols);
    int first = view->selection_start, last = view->selection_end;
    if (first > last) { int swap = first; first = last; last = swap; }
    SelectionText text = { .text = buffer, .capacity = capacity };
    size_t line_start = 0;
    for (int position = first; position <= last && !text.overflow; position++) {
        int col = position % cols;
        VTermScreenCell cell = {0};
        if (!visible_cell(view, position / cols, col, &cell) || !cell.chars[0])
            append_selection(&text, " ", 1);
        else if (cell.chars[0] != UINT32_MAX)
            for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && cell.chars[i]; i++)
                emit_character(cell.chars[i], append_selection, &text);
        if (col == cols - 1 || position == last) {
            while (text.length > line_start && buffer[text.length - 1] == ' ') text.length--;
            if (position != last) append_selection(&text, "\n", 1);
            line_start = text.length;
        }
    }
    return text.overflow ? 0 : text.length;
}

void view_present(TerminalView *v, void (*consume)(void *, const char *, int), void *ctx) {
    if (!v) return;
    const char *reset = "\033[0m\033[r\033[?6l\033[?7l\033[?25l";
    consume(ctx, reset, (int)strlen(reset));
    int rows, cols;
    vterm_get_size(v->term, &rows, &cols);
    VTermScreenCell previous = {0};
    int has_style = 0;
    for (int row = 0; row < rows; row++) {
        char position[48];
        int n = snprintf(position, sizeof position, "\033[%d;2H", row + 2);
        consume(ctx, position, n);
        int ip_end = 0, search_end = 0;
        for (int col = 0; col < cols; col++) {
            VTermScreenCell cell = {0};
            if (!visible_cell(v, row, col, &cell) || (cell.width == 2 && col == cols - 1)) {
                memset(&cell, 0, sizeof cell);
                cell.fg.type = VTERM_COLOR_DEFAULT_FG;
                cell.bg.type = VTERM_COLOR_DEFAULT_BG;
            }
            if (cell.chars[0] == UINT32_MAX) continue;
            style_clickable_ip(v, row, col, &ip_end, &cell);
            style_search_match(v, row, col, cols, &search_end, &cell);
            if (selected_cell(v, row * cols + col) ||
                (cell.width == 2 && selected_cell(v, row * cols + col + 1)))
                cell.attrs.reverse = !cell.attrs.reverse;
            if (!has_style || memcmp(&previous.attrs, &cell.attrs, sizeof cell.attrs) ||
                memcmp(&previous.fg, &cell.fg, sizeof cell.fg) || memcmp(&previous.bg, &cell.bg, sizeof cell.bg)) {
                emit_style(cell, consume, ctx);
                previous = cell;
                has_style = 1;
            }
            if (!cell.chars[0]) emit_character(' ', consume, ctx);
            else for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && cell.chars[i]; i++)
                emit_character(cell.chars[i], consume, ctx);
            if (cell.width == 2) col++;
        }
    }
    VTermState *state = vterm_obtain_state(v->term);
    VTermPos cursor;
    vterm_state_get_cursorpos(state, &cursor);
    VTermScreenCell pen = {0};
    VTermValue attr;
    if (vterm_state_get_penattr(state, VTERM_ATTR_BOLD, &attr)) pen.attrs.bold = attr.boolean;
    if (vterm_state_get_penattr(state, VTERM_ATTR_ITALIC, &attr)) pen.attrs.italic = attr.boolean;
    if (vterm_state_get_penattr(state, VTERM_ATTR_UNDERLINE, &attr)) pen.attrs.underline = attr.number;
    if (vterm_state_get_penattr(state, VTERM_ATTR_REVERSE, &attr)) pen.attrs.reverse = attr.boolean;
    if (vterm_state_get_penattr(state, VTERM_ATTR_FOREGROUND, &attr)) pen.fg = attr.color;
    if (vterm_state_get_penattr(state, VTERM_ATTR_BACKGROUND, &attr)) pen.bg = attr.color;
    emit_style(pen, consume, ctx);
    char finish[80];
    int n = snprintf(finish, sizeof finish, "\033[?7h\033[%d;%dH\033[?25%c",
                     cursor.row + 2, cursor.col + 2, v->scroll ? 'l' : 'h');
    consume(ctx, finish, n);
}

void view_replay(TerminalView *v, void (*consume)(void *, const char *, int), void *ctx) {
    if (v) view_present(v, consume, ctx);
}

/* ---------------- Popup & Menu Renderer (VT100) ---------------- */

static TerminalView *g_active;
static int g_cancelled;
static int g_popup_rows, g_popup_cols;
static const char *g_tab_header, *g_tab_destination;
static int g_active_left, g_active_right;
static int (*g_pump_sessions)(void);

void popup_set_pump(int (*pump)(void)) { g_pump_sessions = pump; }

typedef struct { char *data; size_t len, cap; } OutBuf;
static void out_append(void *ctx, const char *s, int n) {
    OutBuf *b = (OutBuf *)ctx;
    if (n <= 0) return;
    if (b->len + (size_t)n > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 32768;
        while (nc < b->len + (size_t)n) nc *= 2;
        char *p = (char *)realloc(b->data, nc);
        if (!p) return;
        b->data = p;
        b->cap = nc;
    }
    memcpy(b->data + b->len, s, (size_t)n);
    b->len += (size_t)n;
}
static void out_str(OutBuf *b, const char *s) { out_append(b, s, (int)strlen(s)); }

static void render_background(OutBuf *b) {
    if (!g_active) return;
    KtySize sz = plat_terminal_size();
    view_present(g_active, out_append, b);
    /* Top border with tab bar and destination */
    out_str(b, "\033[0;1;37m\033[?7l\033[1;1H┌");
    int inner_cols = sz.cols > 2 ? sz.cols - 2 : 1;
    int col = 0;
    if (g_tab_header) {
        for (int i = 0; g_tab_header[i] && col < inner_cols; i++, col++) {
            int selected = (col + 2 >= g_active_left && col + 2 <= g_active_right);
            if (selected) out_str(b, "\033[1;36m");
            else out_str(b, "\033[0;37m");
            out_append(b, &g_tab_header[i], 1);
        }
    }
    int dest_len = g_tab_destination ? (int)strlen(g_tab_destination) : 0;
    int dest_start = inner_cols - dest_len;
    out_str(b, "\033[0;37m");
    while (col < inner_cols && (!dest_len || col < dest_start)) {
        out_str(b, "─");
        col++;
    }
    if (dest_len && dest_start > 0 && col == dest_start) {
        out_str(b, "\033[1;36m");
        out_append(b, g_tab_destination, dest_len);
        out_str(b, "\033[0;37m");
    }
    out_str(b, "┐");
    for (int r = 2; r < sz.rows; r++) {
        char edge[48];
        int n = snprintf(edge, sizeof edge, "\033[%d;1H│\033[%d;%dH│", r, r, sz.cols);
        out_append(b, edge, n);
    }
    char bot[32];
    int n = snprintf(bot, sizeof bot, "\033[%d;1H└", sz.rows);
    out_append(b, bot, n);
    for (int c = 0; c < inner_cols; c++) out_str(b, "─");
    out_str(b, "┘");
}

static void emit_ui_attr(OutBuf *b, attr_t a) {
    char seq[32] = "\033[0";
    if (a & A_BOLD) strcat(seq, ";1");
    if (a & A_DIM) strcat(seq, ";2");
    if (a & A_CYAN) strcat(seq, ";36");
    else if (a & A_WHITE) strcat(seq, ";37");
    strcat(seq, "m");
    out_str(b, seq);
}

int wrefresh(WINDOW *w) {
    if (!w) return ERR;
    KtySize sz = plat_terminal_size();
    OutBuf b = {0};
    out_str(&b, "\033[?25l\033[?7l");
    if (g_active) render_background(&b);
    else out_str(&b, "\033[0m\033[2J");

    attr_t last_attr = (attr_t)-1;
    for (int y = 0; y < w->rows && w->top + y < sz.rows; y++) {
        if (w->top + y < 0) continue;
        char pos[32];
        int n = snprintf(pos, sizeof pos, "\033[%d;%dH", w->top + y + 1, w->left + 1);
        out_append(&b, pos, n);
        for (int x = 0; x < w->cols && w->left + x < sz.cols; x++) {
            if (w->left + x < 0) continue;
            UiCell c = w->cells[y * w->cols + x];
            if (c.attr != last_attr) {
                emit_ui_attr(&b, c.attr);
                last_attr = c.attr;
            }
            emit_character(c.ch ? (uint32_t)c.ch : (uint32_t)' ', out_append, &b);
        }
    }
    out_str(&b, "\033[0m\033[?7h");
    if (g_cursor_visible) {
        int cy = w->top + w->cur_y + 1;
        int cx = w->left + w->cur_x + 1;
        if (cy < 1) cy = 1;
        if (cy > sz.rows) cy = sz.rows;
        if (cx < 1) cx = 1;
        if (cx > sz.cols) cx = sz.cols;
        char cur[48];
        int n = snprintf(cur, sizeof cur, "\033[%d;%dH\033[?25h", cy, cx);
        out_append(&b, cur, n);
    }
    plat_write_stdout(b.data, b.len);
    free(b.data);
    return OK;
}

void popup_initialize(void) {
    KtySize sz = plat_terminal_size();
    if (!g_screen) {
        g_screen = win_create(sz.rows, sz.cols, 0, 0);
    } else if (g_screen->rows != sz.rows || g_screen->cols != sz.cols) {
        /* Resize in place so callers holding `ui == g_screen` never get a dangling pointer. */
        win_resize_inplace(g_screen, sz.rows, sz.cols, 0, 0);
    }
}

void popup_begin(TerminalView *v, const char *header, const char *destination, int left, int right) {
    g_active = v;
    g_cancelled = 0;
    g_tab_header = header;
    g_tab_destination = destination;
    g_active_left = left;
    g_active_right = right;
}

static WINDOW *popup_place(int height, int width, int footer) {
    if (!g_active || g_cancelled) return g_window ? g_window : g_screen;
    KtySize sz = plat_terminal_size();
    g_popup_rows = sz.rows;
    g_popup_cols = sz.cols;
    int h = sz.rows < height ? sz.rows : height;
    int w = sz.cols < width ? sz.cols : width;
    int row = footer && sz.rows > 2 ? sz.rows - h - 1 : (sz.rows - h) / 2;
    int col = (sz.cols - w) / 2;
    WINDOW *replacement = win_create(h, w, row, col);
    if (!replacement) return g_window ? g_window : g_screen;
    if (g_window && g_window != g_screen) win_destroy(g_window);
    g_window = replacement;
    return g_window;
}

WINDOW *popup_window(void) {
    popup_initialize();
    if (!g_active) {
        g_window = g_screen;
        return g_window;
    }
    return popup_dimensions(16, 72);
}

WINDOW *popup_dimensions(int height, int width) { return popup_place(height, width, 0); }
WINDOW *popup_footer(void) {
    KtySize sz = plat_terminal_size();
    return popup_place(1, sz.cols > 2 ? sz.cols - 2 : 1, 1);
}

static int read_menu_key_once(int timeout_ms) {
    HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
    DWORD wait = WaitForSingleObject(hin, (DWORD)timeout_ms);
    if (wait != WAIT_OBJECT_0) return ERR;
    DWORD avail = 0;
    while (GetNumberOfConsoleInputEvents(hin, &avail) && avail > 0) {
        INPUT_RECORD rec;
        DWORD n = 0;
        if (!ReadConsoleInputW(hin, &rec, 1, &n) || !n) break;
        if (rec.EventType == WINDOW_BUFFER_SIZE_EVENT) {
            plat_mark_resized();
            return ERR;
        }
        if (rec.EventType != KEY_EVENT || !rec.Event.KeyEvent.bKeyDown) continue;
        const KEY_EVENT_RECORD *k = &rec.Event.KeyEvent;
        WORD vk = k->wVirtualKeyCode;
        DWORD st = k->dwControlKeyState;
        int ctrl = (st & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
        int alt = (st & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) != 0;
        int shift = (st & SHIFT_PRESSED) != 0;
        wchar_t wc = k->uChar.UnicodeChar;
        if ((st & RIGHT_ALT_PRESSED) && (st & LEFT_CTRL_PRESSED) && wc >= 32) {
            ctrl = 0; alt = 0;
        }
        if (vk == VK_UP) return KEY_UP;
        if (vk == VK_DOWN) return KEY_DOWN;
        if (vk == VK_RETURN) return '\r';
        if (vk == VK_ESCAPE) return 27;
        if (vk == VK_BACK) return KEY_BACKSPACE;
        if (vk == VK_TAB) return shift ? KEY_BTAB : '\t';
        if (ctrl && !alt) {
            if (vk >= 'A' && vk <= 'Z') return (int)(vk - 'A' + 1);
            if (vk == VK_OEM_6 || wc == 29) return 29;
            if (wc > 0 && wc < 32) return (int)wc;
        }
        if (wc >= 32 && wc <= 255) return (int)wc;
    }
    return ERR;
}

int popup_getch(void) {
    if (!g_active) {
        if (g_pump_sessions) g_pump_sessions();
        KtySize cur = plat_terminal_size();
        if (plat_resized() || (g_screen && (cur.rows != g_screen->rows || cur.cols != g_screen->cols))) {
            plat_clear_resized();
            popup_initialize();
            g_window = g_screen;
            return ERR;
        }
        if (g_window) wrefresh(g_window);
        int key = read_menu_key_once(50);
        cur = plat_terminal_size();
        if (plat_resized() || (g_screen && (cur.rows != g_screen->rows || cur.cols != g_screen->cols))) {
            plat_clear_resized();
            popup_initialize();
            g_window = g_screen;
        }
        return key;
    }
    if (g_window) wrefresh(g_window);
    if (g_cancelled) return 27;
    KtySize cur = plat_terminal_size();
    if (cur.rows != g_popup_rows || cur.cols != g_popup_cols || plat_resized()) {
        plat_clear_resized();
        int vr = cur.rows > 2 ? cur.rows - 2 : 1;
        int vc = cur.cols > 2 ? cur.cols - 2 : 1;
        view_resize(g_active, vr, vc);
        if (g_active->session) plat_session_resize(g_active->session, vr, vc);
        g_cancelled = 1;
        return 27;
    }
    if (g_pump_sessions && g_pump_sessions()) {
        if (g_window) wrefresh(g_window);
    }
    int key = read_menu_key_once(50);
    cur = plat_terminal_size();
    if (cur.rows != g_popup_rows || cur.cols != g_popup_cols || plat_resized()) {
        plat_clear_resized();
        int vr = cur.rows > 2 ? cur.rows - 2 : 1;
        int vc = cur.cols > 2 ? cur.cols - 2 : 1;
        view_resize(g_active, vr, vc);
        if (g_active->session) plat_session_resize(g_active->session, vr, vc);
        g_cancelled = 1;
        return 27;
    }
    return key;
}

void popup_end(void) {
    if (g_window && g_window != g_screen) win_destroy(g_window);
    g_window = NULL;
    g_active = NULL;
    g_tab_header = NULL;
    g_tab_destination = NULL;
    g_cursor_visible = 0;
}
