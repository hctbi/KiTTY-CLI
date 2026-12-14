#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <sys/select.h>
#include <sys/ioctl.h>
#include <wchar.h>
#include <wctype.h>
#include <errno.h>
#include <termios.h>
#include <vterm.h>
#include "popup.h"
/* Curses uses its own output stream: screen switching belongs to the app,
 * not to each individual menu. Device output still goes directly to stdout. */
static char ui_escape[64];
static size_t ui_escape_len;
static FILE *ui_stream;
static struct termios ui_input;
static void terminal_write(const char *data,size_t len) {
    while(len) { ssize_t n=write(1,data,len); if(n<0) { if(errno==EINTR) continue; break; } data+=n; len-=n; }
}
static ssize_t ui_write(void *cookie,const char *data,size_t len) {
    (void)cookie;
    for(size_t i=0;i<len;i++) {
        char c=data[i];
        if(!ui_escape_len && c!=27) { terminal_write(&c,1); continue; }
        ui_escape[ui_escape_len++]=c;
        if(ui_escape_len==1) continue;
        if(ui_escape_len==2 && c=='[') continue;
        if(ui_escape[1]=='[' && !(c>='@' && c<='~') && ui_escape_len<sizeof ui_escape-1) continue;
        ui_escape[ui_escape_len]=0;
        if(strcmp(ui_escape,"\033[?1049h") && strcmp(ui_escape,"\033[?1049l") &&
           strcmp(ui_escape,"\033[?1047h") && strcmp(ui_escape,"\033[?1047l") &&
           strcmp(ui_escape,"\033[?47h") && strcmp(ui_escape,"\033[?47l")) terminal_write(ui_escape,ui_escape_len);
        ui_escape_len=0;
    }
    return len;
}
void popup_initialize(void) {
    static SCREEN *screen;
    tcgetattr(0,&ui_input);
    if(!screen) {
        /* newterm needs a real file descriptor. Drain its private stream
         * synchronously at refresh/input boundaries so no UI bytes race
         * with the device screen renderer. */
        ui_stream=tmpfile();
        if(!ui_stream) exit(1);
        screen=newterm(NULL,ui_stream,stdin);
        if(!screen) { fclose(ui_stream); exit(1); }
    }
    set_term(screen);
}
static void popup_flush(void) {
    if(!ui_stream) return;
    fflush(ui_stream);
    rewind(ui_stream);
    char data[4096]; size_t n;
    while((n=fread(data,1,sizeof data,ui_stream))>0) ui_write(NULL,data,n);
    ftruncate(fileno(ui_stream),0);
    rewind(ui_stream);
}
enum { HISTORY_LINES=2000 };
typedef struct { VTermScreenCell *cells; int cols; } HistoryLine;
struct TerminalView {
    VTerm *term;
    VTermScreen *screen;
    int (*clickable_ip)(const char *);
    int fd, history_start, history_count, scroll;
    int selection_start, selection_end, selecting;
    wchar_t search[128];
    int search_length, match_row, match_col;
    HistoryLine history[HISTORY_LINES];
};

static int history_push(int cols,const VTermScreenCell *cells,void *context) {
    TerminalView *view=context;
    if(cols<=0) return 0;
    VTermScreenCell *snapshot=malloc((size_t)cols*sizeof *snapshot);
    if(!snapshot) return 0;
    memcpy(snapshot,cells,(size_t)cols*sizeof *snapshot);
    int index=(view->history_start+view->history_count)%HISTORY_LINES;
    free(view->history[index].cells);
    view->history[index]=(HistoryLine){snapshot,cols};
    if(view->history_count==HISTORY_LINES) {
        view->history_start=(index+1)%HISTORY_LINES;
        if(view->match_row>=0) view->match_row--;
    }
    else view->history_count++;
    if(view->scroll && view->scroll<view->history_count) view->scroll++;
    return 1;
}

static const VTermScreenCallbacks history_callbacks={.sb_pushline=history_push};

void view_scroll(TerminalView *view,int lines) {
    if(!view) return;
    view_selection_clear(view);
    view->scroll+=lines;
    if(view->scroll<0) view->scroll=0;
    if(view->scroll>view->history_count) view->scroll=view->history_count;
}

static int absolute_cell(TerminalView *view,int row,int col,VTermScreenCell *cell) {
    if(row>=view->history_count)
        return vterm_screen_get_cell(view->screen,(VTermPos){row-view->history_count,col},cell);
    if(row<0) return 0;
    int index=(view->history_start+row)%HISTORY_LINES;
    HistoryLine *line=&view->history[index];
    if(col>=line->cols) return 0;
    *cell=line->cells[col];
    return 1;
}

static int visible_cell(TerminalView *view,int row,int col,VTermScreenCell *cell) {
    return absolute_cell(view,row+view->history_count-view->scroll,col,cell);
}

/* Return the column after a literal match, skipping wide-cell continuation. */
static int match_end(TerminalView *view,int row,int col,int cols) {
    int position=0;
    while(position<view->search_length && col<cols) {
        VTermScreenCell cell={0};
        if(!absolute_cell(view,row,col,&cell) || cell.chars[0]==UINT32_MAX) return -1;
        if(!cell.chars[0]) cell.chars[0]=' ';
        for(int i=0;i<VTERM_MAX_CHARS_PER_CELL && cell.chars[i] &&
                    position<view->search_length;i++)
            if(towlower((wint_t)cell.chars[i])!=towlower(view->search[position++])) return -1;
        col+=cell.width==2?2:1;
    }
    return position==view->search_length?col:-1;
}

int view_search(TerminalView *view,const char *query,int direction) {
    if(!view) return 0;
    if(query) {
        size_t length=mbstowcs(view->search,query,sizeof view->search/sizeof *view->search);
        view->search_length=length==(size_t)-1?0:(int)length;
        view->match_row=-1;
        if(!*query) { view->scroll=0; return 1; }
    }
    if(!view->search_length) return 0;
    int rows,cols;
    vterm_get_size(view->term,&rows,&cols);
    int total=(view->history_count+rows)*cols;
    int start=view->match_row>=0?view->match_row*cols+view->match_col:
        (direction>0?view->history_count*cols-1:(view->history_count+rows)*cols);
    for(int i=1;i<=total;i++) {
        int position=(start+i*direction+total)%total;
        int row=position/cols, col=position%cols;
        if(match_end(view,row,col,cols)<0) continue;
        view->match_row=row;
        view->match_col=col;
        view_selection_clear(view);
        view->scroll=view->history_count-row+rows/2;
        if(view->scroll<0) view->scroll=0;
        if(view->scroll>view->history_count) view->scroll=view->history_count;
        return 1;
    }
    return 0;
}

static void style_search_match(TerminalView *view,int row,int col,int cols,
                               int *end,VTermScreenCell *cell) {
    if(!view->search_length) return;
    int absolute=row+view->history_count-view->scroll;
    if(col>=*end) *end=match_end(view,absolute,col,cols);
    if(col<*end) {
        cell->attrs.underline=1;
        if(absolute==view->match_row && col>=view->match_col &&
           col<view->match_col+view->search_length) cell->attrs.bold=1;
        vterm_color_indexed(&cell->fg,3);
    }
}

static TerminalView *active;
static WINDOW *window;
static int cancelled, popup_rows, popup_cols;
static const char *tab_header,*tab_destination;
static int active_left,active_right;

static uint32_t char_at(TerminalView *view,int row,int col) {
    VTermScreenCell cell={0};
    return visible_cell(view,row,col,&cell)?cell.chars[0]:0;
}

static int ip_character(uint32_t c) {
    return c=='.' || (c>='0' && c<='9');
}

int view_ip_at(TerminalView *view,int row,int col,char ip[16]) {
    if(!view || row<0 || col<0) return 0;
    int rows,cols;
    vterm_get_size(view->term,&rows,&cols);
    if(row>=rows || col>=cols || !ip_character(char_at(view,row,col))) return 0;
    int first=col,last=col+1;
    while(first>0 && ip_character(char_at(view,row,first-1))) first--;
    while(last<cols && ip_character(char_at(view,row,last))) last++;
    if(last-first>15) return 0;
    for(int i=first;i<last;i++) ip[i-first]=(char)char_at(view,row,i);
    ip[last-first]=0;
    return 1;
}

static void style_clickable_ip(TerminalView *view,int row,int col,int *end,VTermScreenCell *cell) {
    if(!view->clickable_ip) return;
    if(col>=*end && ip_character(cell->chars[0]) &&
       (col==0 || !ip_character(char_at(view,row,col-1)))) {
        char ip[16];
        if(view_ip_at(view,row,col,ip) && view->clickable_ip(ip))
            *end=col+(int)strlen(ip);
    }
    if(col<*end) {
        vterm_color_indexed(&cell->fg,6);
        cell->attrs.bold=1;
        cell->attrs.reverse=0;
    }
}

static int terminal_colour(VTermColor colour) {
    if(VTERM_COLOR_IS_DEFAULT_FG(&colour) || VTERM_COLOR_IS_DEFAULT_BG(&colour)) return -1;
    if(VTERM_COLOR_IS_INDEXED(&colour)) return colour.indexed.idx % 8;
    return (colour.rgb.red>127?1:0)|(colour.rgb.green>127?2:0)|(colour.rgb.blue>127?4:0);
}
static void terminal_reply(const char *data,size_t length,void *context) {
    TerminalView *view=context;
    if(view->fd<0) return;
    while(length) {
        ssize_t written=write(view->fd,data,length);
        if(written<0 && errno==EINTR) continue;
        if(written<=0) return;
        data+=written;
        length-=written;
    }
}
TerminalView *view_new(int fd,int rows,int cols,int (*clickable_ip)(const char *)) {
    TerminalView *v=calloc(1,sizeof *v);
    if(!v) return NULL;
    v->term=vterm_new(rows>0?rows:24,cols>0?cols:80);
    if(!v->term) { free(v); return NULL; }
    v->clickable_ip=clickable_ip;
    v->match_row=-1;
    v->fd=fd; vterm_output_set_callback(v->term,terminal_reply,v);
    vterm_set_utf8(v->term,1);
    v->screen=vterm_obtain_screen(v->term);
    vterm_screen_enable_altscreen(v->screen,1);
    vterm_screen_reset(v->screen,1);
    vterm_screen_set_callbacks(v->screen,&history_callbacks,v);
    return v;
}
void view_free(TerminalView *v) { if(v) { for(int i=0;i<HISTORY_LINES;i++) free(v->history[i].cells); vterm_free(v->term); free(v); } }
void view_feed(TerminalView *v,const char *data,size_t len) { if(v) vterm_input_write(v->term,data,len); }
void view_resize(TerminalView *v,int rows,int cols) {
    if(!v || rows<=0 || cols<=0) return;
    int old_rows,old_cols;
    vterm_get_size(v->term,&old_rows,&old_cols);
    if(rows==old_rows && cols==old_cols) return;
    view_selection_clear(v);
    v->match_row=-1;
    vterm_set_size(v->term,rows,cols);
}
static void background(void) {
    if(!active) return;
    int rows,cols; vterm_get_size(active->term,&rows,&cols);
    werase(stdscr);
    attr_t border=A_BOLD;
    if(has_colors() && COLOR_PAIRS>81) border|=COLOR_PAIR(73);
    wattron(stdscr,border);
    box(stdscr,0,0);
    wattroff(stdscr,border);
    for(int col=1;tab_header && tab_header[col-1] && col<getmaxx(stdscr)-1;col++) {
        int selected=col+1>=active_left && col+1<=active_right;
        attr_t style=selected?A_BOLD:border;
        if(selected && has_colors() && COLOR_PAIRS>82) style|=COLOR_PAIR(82);
        mvwaddch(stdscr,0,col,(unsigned char)tab_header[col-1]|style);
    }
    int destination_width=tab_destination?strlen(tab_destination):0;
    int destination_col=getmaxx(stdscr)-destination_width-1;
    if(destination_width && destination_col>(int)strlen(tab_header)+1) {
        attr_t accent=A_BOLD;
        if(has_colors() && COLOR_PAIRS>82) accent|=COLOR_PAIR(82);
        wattron(stdscr,accent);
        mvwaddnstr(stdscr,0,destination_col,tab_destination,destination_width);
        wattroff(stdscr,accent);
    }
    for(int y=0;y<rows && y+2<getmaxy(stdscr);y++) {
        int ip_end=0, search_end=0;
        for(int x=0;x<cols && x+2<getmaxx(stdscr);x++) {
            VTermScreenCell cell;
            if(!visible_cell(active,y,x,&cell) || cell.chars[0]==UINT32_MAX) continue;
            style_clickable_ip(active,y,x,&ip_end,&cell);
            style_search_match(active,y,x,cols,&search_end,&cell);
            wchar_t chars[VTERM_MAX_CHARS_PER_CELL+1]={0};
            for(int i=0;i<VTERM_MAX_CHARS_PER_CELL;i++) chars[i]=(wchar_t)cell.chars[i];
            if(!chars[0]) chars[0]=' ';
            cchar_t wc;
            attr_t attr=(cell.attrs.bold?A_BOLD:0)|(cell.attrs.underline?A_UNDERLINE:0)|(cell.attrs.reverse?A_REVERSE:0);
            int fg=terminal_colour(cell.fg), bg=terminal_colour(cell.bg);
            short pair=has_colors() && COLOR_PAIRS>81 ? (short)(1+(fg+1)*9+bg+1) : 0;
            setcchar(&wc,chars,attr,pair,NULL); mvwadd_wch(stdscr,y+1,x+1,&wc);
            if(cell.width==2) x++;
        }
    }
    wnoutrefresh(stdscr);
}
void popup_begin(TerminalView *v,const char *header,const char *destination,int left,int right) {
    active=v;
    cancelled=0;
    tab_header=header;
    tab_destination=destination;
    active_left=left;
    active_right=right;
}
WINDOW *popup_window(void) {
    /* The curses output stream is private; apply input modes to the real tty. */
    struct termios input=ui_input;
    input.c_lflag &= ~(ICANON|ECHO);
    input.c_cc[VMIN]=1; input.c_cc[VTIME]=0;
    tcsetattr(0,TCSANOW,&input);
    if(!active) { window=stdscr; return window; }
    if(has_colors()) {
        start_color(); use_default_colors();
        if(COLOR_PAIRS>81) for(int fg=-1;fg<8;fg++) for(int bg=-1;bg<8;bg++)
            init_pair(1+(fg+1)*9+bg+1,fg,bg);
    }
    /* The session handles resize signals outside curses. Synchronize the
     * curses dimensions before placing the window so its first key read
     * doesn't dismiss a freshly opened popup. */
    struct winsize current;
    if(ioctl(0,TIOCGWINSZ,&current)==0 && current.ws_row && current.ws_col &&
       (current.ws_row!=getmaxy(stdscr) || current.ws_col!=getmaxx(stdscr)))
        resizeterm(current.ws_row,current.ws_col);
    return popup_dimensions(16,72);
}
static WINDOW *popup_place(int height,int width,int footer) {
    if(!active || cancelled) return window;
    int rows=getmaxy(stdscr), cols=getmaxx(stdscr);
    popup_rows=rows; popup_cols=cols;
    int h=rows<height?rows:height, w=cols<width?cols:width;
    int row=footer && rows>2?rows-h-1:(rows-h)/2;
    WINDOW *replacement=newwin(h,w,row,(cols-w)/2);
    if(!replacement) { if(!window) window=stdscr; return window; }
    if(window && window!=stdscr) delwin(window);
    window=replacement;
    background();
    keypad(window,TRUE);
    return window;
}
WINDOW *popup_dimensions(int height,int width) { return popup_place(height,width,0); }
WINDOW *popup_footer(void) { return popup_place(1,getmaxx(stdscr)-2,1); }

static int (*pump_sessions)(void);
void popup_set_pump(int (*pump)(void)) { pump_sessions=pump; }
void view_set_fd(TerminalView *view,int fd) { if(view) view->fd=fd; }

int popup_getch(void) {
    wrefresh(window);
    popup_flush();
    if(!active) {
        if(pump_sessions) pump_sessions();
        wtimeout(window,50);
        int key=wgetch(window);
        popup_flush();
        return key;
    }
    if(cancelled) return 27;
    struct winsize current;
    if(ioctl(0,TIOCGWINSZ,&current)==0 && current.ws_row && current.ws_col &&
       (current.ws_row!=getmaxy(stdscr) || current.ws_col!=getmaxx(stdscr))) {
        if(current.ws_row>2) current.ws_row-=2;
        if(current.ws_col>2) current.ws_col-=2;
        view_resize(active,current.ws_row,current.ws_col);
        if(active->fd>=0) ioctl(active->fd,TIOCSWINSZ,&current);
        resizeterm(current.ws_row+2,current.ws_col+2);
        cancelled=1;
        return 27;
    }
    wtimeout(window,50);
    while(1) {
        if(pump_sessions && pump_sessions()) { background(); touchwin(window); }
        wnoutrefresh(window); doupdate(); popup_flush();
        int key=wgetch(window);
        popup_flush();
        if(key==KEY_RESIZE) {
            struct winsize size;
            if(ioctl(0,TIOCGWINSZ,&size)==0 &&
               size.ws_row==popup_rows && size.ws_col==popup_cols)
                return ERR;
            cancelled=1;
            if(ioctl(0,TIOCGWINSZ,&size)==0) {
                if(size.ws_row>2) size.ws_row-=2;
                if(size.ws_col>2) size.ws_col-=2;
                view_resize(active,size.ws_row,size.ws_col);
                if(active->fd>=0) ioctl(active->fd,TIOCSWINSZ,&size);
            }
            return 27; /* Close cleanly; reopen at the new dimensions. */
        }
        if(key!=ERR) return key;
        /* Let signal handlers unwind the caller even while the remote end is idle. */
        return ERR;
    }
}
void popup_end(void) {
    if(window && window!=stdscr) delwin(window);
    window=NULL; active=NULL; tab_header=NULL; tab_destination=NULL; endwin(); popup_flush();
    tcsetattr(0,TCSANOW,&ui_input);
}
static void emit_colour(char *buffer,size_t size,VTermColor colour,int background_colour) {
    if(VTERM_COLOR_IS_DEFAULT_FG(&colour) || VTERM_COLOR_IS_DEFAULT_BG(&colour))
        snprintf(buffer,size,";%d",background_colour?49:39);
    else if(VTERM_COLOR_IS_INDEXED(&colour) && colour.indexed.idx<8)
        snprintf(buffer,size,";%d",(background_colour?40:30)+colour.indexed.idx);
    else if(VTERM_COLOR_IS_INDEXED(&colour))
        snprintf(buffer,size,";%d;5;%d",background_colour?48:38,colour.indexed.idx);
    else snprintf(buffer,size,";%d;2;%d;%d;%d",background_colour?48:38,colour.rgb.red,colour.rgb.green,colour.rgb.blue);
}
static void emit_style(VTermScreenCell cell,void (*consume)(void *,const char *,int),void *ctx) {
    char foreground[64],background_colour[64],style[256];
    emit_colour(foreground,sizeof foreground,cell.fg,0);
    emit_colour(background_colour,sizeof background_colour,cell.bg,1);
    int n=snprintf(style,sizeof style,"\033[0%s%s%s%s%s%s%sm",
        cell.attrs.bold?";1":"",cell.attrs.italic?";3":"",cell.attrs.underline?";4":"",
        cell.attrs.blink?";5":"",cell.attrs.reverse?";7":"",foreground,background_colour);
    consume(ctx,style,n);
}
static void emit_character(uint32_t ch,void (*consume)(void *,const char *,int),void *ctx) {
    char bytes[4]; int n;
    if(ch<0x80) { bytes[0]=ch; n=1; }
    else if(ch<0x800) { bytes[0]=0xc0|(ch>>6); bytes[1]=0x80|(ch&63); n=2; }
    else if(ch<0x10000) { bytes[0]=0xe0|(ch>>12); bytes[1]=0x80|((ch>>6)&63); bytes[2]=0x80|(ch&63); n=3; }
    else { bytes[0]=0xf0|(ch>>18); bytes[1]=0x80|((ch>>12)&63); bytes[2]=0x80|((ch>>6)&63); bytes[3]=0x80|(ch&63); n=4; }
    consume(ctx,bytes,n);
}
static int selection_position(TerminalView *view,int row,int col) {
    int rows,cols;
    vterm_get_size(view->term,&rows,&cols);
    row=row<0?0:row>=rows?rows-1:row;
    col=col<0?0:col>=cols?cols-1:col;
    VTermScreenCell cell;
    if(col>0 && visible_cell(view,row,col,&cell) && cell.chars[0]==UINT32_MAX) col--;
    return row*cols+col;
}

void view_selection_start(TerminalView *view,int row,int col) {
    if(!view) return;
    view->selecting=1;
    view->selection_start=view->selection_end=selection_position(view,row,col);
}

void view_selection_move(TerminalView *view,int row,int col) {
    if(view && view->selecting) view->selection_end=selection_position(view,row,col);
}

void view_selection_clear(TerminalView *view) {
    if(view) view->selecting=0;
}

static int selected_cell(const TerminalView *view,int position) {
    int start=view->selection_start,end=view->selection_end;
    return view->selecting && start!=end &&
        ((position>=start && position<=end) || (position>=end && position<=start));
}

typedef struct { char *text; size_t length,capacity; int overflow; } SelectionText;
static void append_selection(void *context,const char *bytes,int length) {
    SelectionText *text=context;
    if((size_t)length>text->capacity-text->length) { text->overflow=1; return; }
    memcpy(text->text+text->length,bytes,length);
    text->length+=length;
}

size_t view_selection_copy(TerminalView *view,char *buffer,size_t capacity) {
    if(!view || !view->selecting || view->selection_start==view->selection_end) return 0;
    int rows,cols;
    vterm_get_size(view->term,&rows,&cols);
    int first=view->selection_start,last=view->selection_end;
    if(first>last) { int swap=first; first=last; last=swap; }
    SelectionText text={.text=buffer,.capacity=capacity};
    size_t line_start=0;
    for(int position=first;position<=last && !text.overflow;position++) {
        int col=position%cols;
        VTermScreenCell cell={0};
        if(!visible_cell(view,position/cols,col,&cell) || !cell.chars[0])
            append_selection(&text," ",1);
        else if(cell.chars[0]!=UINT32_MAX)
            for(int i=0;i<VTERM_MAX_CHARS_PER_CELL && cell.chars[i];i++)
                emit_character(cell.chars[i],append_selection,&text);
        if(col==cols-1 || position==last) {
            while(text.length>line_start && buffer[text.length-1]==' ') text.length--;
            if(position!=last) append_selection(&text,"\n",1);
            line_start=text.length;
        }
    }
    return text.overflow?0:text.length;
}

void view_present(TerminalView *v,void (*consume)(void *,const char *,int),void *ctx) {
    if(!v) return;
    /* Overwrite the viewport in place so the frame stays visible while typing. */
    const char *reset="\033[0m\033[r\033[?6l\033[?7l\033[?25l";
    consume(ctx,reset,strlen(reset));
    int rows,cols; vterm_get_size(v->term,&rows,&cols);
    VTermScreenCell previous={0}; int has_style=0;
    for(int row=0;row<rows;row++) {
        char position[48]; int n=snprintf(position,sizeof position,"\033[%d;2H",row+2);
        consume(ctx,position,n);
        int ip_end=0, search_end=0;
        for(int col=0;col<cols;col++) {
            VTermScreenCell cell={0};
            if(!visible_cell(v,row,col,&cell) || (cell.width==2 && col==cols-1)) {
                /* History may be narrower than the current viewport. */
                memset(&cell,0,sizeof cell);
                cell.fg.type=VTERM_COLOR_DEFAULT_FG;
                cell.bg.type=VTERM_COLOR_DEFAULT_BG;
            }
            if(cell.chars[0]==UINT32_MAX) continue;
            style_clickable_ip(v,row,col,&ip_end,&cell);
            style_search_match(v,row,col,cols,&search_end,&cell);
            if(selected_cell(v,row*cols+col) ||
               (cell.width==2 && selected_cell(v,row*cols+col+1)))
                cell.attrs.reverse=!cell.attrs.reverse;
            if(!has_style || memcmp(&previous.attrs,&cell.attrs,sizeof cell.attrs) ||
               memcmp(&previous.fg,&cell.fg,sizeof cell.fg) || memcmp(&previous.bg,&cell.bg,sizeof cell.bg)) {
                emit_style(cell,consume,ctx); previous=cell; has_style=1;
            }
            if(!cell.chars[0]) emit_character(' ',consume,ctx);
            else for(int i=0;i<VTERM_MAX_CHARS_PER_CELL && cell.chars[i];i++) emit_character(cell.chars[i],consume,ctx);
            if(cell.width==2) col++;
        }
    }
    VTermState *state=vterm_obtain_state(v->term);
    VTermPos cursor; vterm_state_get_cursorpos(state,&cursor);
    VTermScreenCell pen={0}; VTermValue attr;
    if(vterm_state_get_penattr(state,VTERM_ATTR_BOLD,&attr)) pen.attrs.bold=attr.boolean;
    if(vterm_state_get_penattr(state,VTERM_ATTR_ITALIC,&attr)) pen.attrs.italic=attr.boolean;
    if(vterm_state_get_penattr(state,VTERM_ATTR_UNDERLINE,&attr)) pen.attrs.underline=attr.number;
    if(vterm_state_get_penattr(state,VTERM_ATTR_REVERSE,&attr)) pen.attrs.reverse=attr.boolean;
    if(vterm_state_get_penattr(state,VTERM_ATTR_FOREGROUND,&attr)) pen.fg=attr.color;
    if(vterm_state_get_penattr(state,VTERM_ATTR_BACKGROUND,&attr)) pen.bg=attr.color;
    emit_style(pen,consume,ctx);
    char finish[80]; int n=snprintf(finish,sizeof finish,"\033[?7h\033[%d;%dH\033[?25%c",cursor.row+2,cursor.col+2,v->scroll?'l':'h');
    consume(ctx,finish,n);
}
void view_replay(TerminalView *v,void (*consume)(void *,const char *,int),void *ctx) {
    if(!v) return;
    /* Queued bytes have already updated the virtual screen. */
    view_present(v,consume,ctx);
}
