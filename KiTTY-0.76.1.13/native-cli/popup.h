#ifndef KTY_POPUP_H
#define KTY_POPUP_H
#include <stddef.h>
#include <wchar.h>
#include "platform.h"

#ifdef _WIN32
typedef struct KtyWindow WINDOW;
typedef unsigned int attr_t;
enum {
    ERR = -1,
    OK = 0,
    A_NORMAL = 0,
    A_BOLD = 1u << 0,
    A_DIM = 1u << 1,
    A_CYAN = 1u << 2,
    A_WHITE = 1u << 3,
    KEY_UP = 259,
    KEY_DOWN = 258,
    KEY_BACKSPACE = 263,
    KEY_ENTER = 343,
    KEY_BTAB = 353
};
int getmaxy(const WINDOW *w);
int getmaxx(const WINDOW *w);
void kty_getyx(const WINDOW *w, int *y, int *x);
#define getyx(w, y, x) kty_getyx((w), &(y), &(x))
int werase(WINDOW *w);
int wmove(WINDOW *w, int y, int x);
int wrefresh(WINDOW *w);
int wattron(WINDOW *w, attr_t a);
int wattroff(WINDOW *w, attr_t a);
int box(WINDOW *w, int verch, int horch);
int mvwaddnstr(WINDOW *w, int y, int x, const char *s, int n);
int waddnstr(WINDOW *w, const char *s, int n);
int mvwaddnwstr(WINDOW *w, int y, int x, const wchar_t *s, int n);
int mvwhline(WINDOW *w, int y, int x, int ch, int n);
int mvwprintw(WINDOW *w, int y, int x, const char *fmt, ...);
int curs_set(int visibility);
static inline int noecho(void) { return OK; }
static inline int cbreak(void) { return OK; }
static inline int raw(void) { return OK; }
static inline int noraw(void) { return OK; }
static inline int nl(void) { return OK; }
static inline int nonl(void) { return OK; }
#else
#include <ncurses.h>
#endif

typedef struct TerminalView TerminalView;
void popup_set_pump(int (*pump)(void));
void view_set_session(TerminalView *view, KtySession *session);
void popup_initialize(void);
TerminalView *view_new(KtySession *session, int rows, int cols, int (*clickable_ip)(const char *));
void view_free(TerminalView *view);
void view_feed(TerminalView *view, const char *data, size_t len);
int view_ip_at(TerminalView *view, int row, int col, char ip[16]);
void view_selection_start(TerminalView *view, int row, int col);
void view_selection_move(TerminalView *view, int row, int col);
void view_selection_clear(TerminalView *view);
size_t view_selection_copy(TerminalView *view, char *text, size_t capacity);
int view_search(TerminalView *view, const char *query, int direction);
void view_scroll(TerminalView *view, int lines);
void view_resize(TerminalView *view, int rows, int cols);
void view_present(TerminalView *view, void (*consume)(void *, const char *, int), void *ctx);
void popup_begin(TerminalView *view, const char *header, const char *destination, int active_left, int active_right);
WINDOW *popup_window(void);
WINDOW *popup_footer(void);
WINDOW *popup_dimensions(int height, int width);
int popup_getch(void);
void popup_end(void);
void view_replay(TerminalView *view, void (*consume)(void *, const char *, int), void *ctx);
#endif
