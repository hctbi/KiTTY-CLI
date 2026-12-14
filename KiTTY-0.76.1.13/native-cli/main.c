#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <pty.h>
#include <arpa/inet.h>
#include <locale.h>
#include <poll.h>
#include <wchar.h>
#include "putty.h"
#include "terminal.h"
#include "kitty_syntax.h"
#include <ncurses.h>
#include "popup.h"
static WINDOW *ui;

extern int kitty_backend_main(int, char **);
const optionalrgb optionalrgb_none = {0, 0, 0, 0};
#define LIMIT 64
typedef struct { char name[80], host[256], user[80], port[8], key[512]; } ProfileV1;
typedef struct { char magic[8], user[80]; int menu_key, save_key, colour, count; ProfileV1 profiles[LIMIT]; } ConfigV1;
typedef struct { char name[80], host[256], user[80], port[8], key[512], password[256]; } Profile;
enum { CREDENTIAL_LIMIT=16 };
typedef struct { char name[80], user[80], password[256]; } Credentials;
typedef struct {
    char magic[8], user[80];
    int menu_key, save_key, colour, count;
    Profile profiles[LIMIT];
    char password[256];
    int search_key, recent_count;
    Profile recent[20];
    unsigned syntax_disabled;
    int credential_count, credential_active;
    Credentials credentials[CREDENTIAL_LIMIT];
    char ip_patterns[256];
    struct { char group[64]; unsigned char favorite; } saved_meta[LIMIT];
} Config;
static Config cfg;
static const char default_ip_patterns[]="*.*.255.*, *.*.0.*, *.*.199.*";
static char configfile[1100], self[1024], notice[256];

static volatile sig_atomic_t resized;
static volatile sig_atomic_t quitting;
static struct termios application_termios;
static pid_t application_owner;
static const char extended_keys_on[]="\033[>1u\033[>4;1m\033[?1002h\033[?1006h";
static int extended_keys_enabled;
static const char extended_keys_off[]="\033[<u\033[>4;0m\033[?1002l\033[?1006l";
static void application_leave(void) {
    if(getpid()!=application_owner) return;
    const char *leave="\033[0m\033[r\033[?25h\033[?1049l";
    (void)write(1,leave,strlen(leave));
    tcsetattr(0,TCSANOW,&application_termios);
}
static void stop(int sig) { (void)sig; quitting=1; }
static void copy(char *dst, const char *src, size_t n) { snprintf(dst,n,"%s",src); }
static char frame[32768];
static size_t frame_length;
static int drawing_frame;
static void write_terminal(const char *data,size_t len) {
    while(len) {
        ssize_t n=write(1,data,len);
        if(n<0 && errno==EINTR) continue;
        if(n<=0) break;
        data+=n; len-=n;
    }
}
static void writebytes(const void *data,size_t len) {
    if(!drawing_frame) { write_terminal(data,len); return; }
    if(len>sizeof frame-frame_length) {
        write_terminal(frame,frame_length);
        frame_length=0;
    }
    if(len>sizeof frame) write_terminal(data,len);
    else { memcpy(frame+frame_length,data,len); frame_length+=len; }
}
static void session_keys(int enabled) {
    if(extended_keys_enabled==enabled) return;
    extended_keys_enabled=enabled;
    if(enabled) writebytes(extended_keys_on,sizeof extended_keys_on-1);
    else writebytes(extended_keys_off,sizeof extended_keys_off-1);
}
static int capture_command(char *const args[],char *result,size_t size) {
    int descriptors[2]; if(pipe(descriptors)) return -1;
    pid_t pid=fork();
    if(pid<0) { close(descriptors[0]); close(descriptors[1]); return -1; }
    if(!pid) {
        dup2(descriptors[1],1);
        int null=open("/dev/null",O_WRONLY); if(null>=0) { dup2(null,2); close(null); }
        close(descriptors[0]); close(descriptors[1]);
        execvp(args[0],args); _exit(127);
    }
    close(descriptors[1]); size_t used=0; char buffer[1024]; ssize_t n;
    while((n=read(descriptors[0],buffer,sizeof buffer))!=0) {
        if(n<0) { if(errno==EINTR) continue; break; }
        for(ssize_t i=0;i<n && used+1<size;i++) result[used++]=buffer[i];
    }
    close(descriptors[0]); if(size) result[used]=0;
    int status=0; while(waitpid(pid,&status,0)<0) if(errno!=EINTR) return -1;
    return WIFEXITED(status)?WEXITSTATUS(status):-1;
}
static void send_to_session(int fd,const char *data,size_t length) {
    while(length) {
        ssize_t sent=write(fd,data,length);
        if(sent<0 && errno==EINTR && !quitting) continue;
        if(sent<=0) break;
        data+=sent;
        length-=sent;
    }
}

static void clipboard_paste(int fd) {
    char *wayland[]={"wl-paste","--no-newline",NULL};
    char *x11[]={"xclip","-selection","clipboard","-out",NULL};
    char *windows[]={"powershell.exe","-NoProfile","-NonInteractive","-Command",
                     "[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false); [Console]::Write((Get-Clipboard -Raw))",NULL};
    char *tmux[]={"tmux","save-buffer","-",NULL};
    char **providers[]={getenv("WAYLAND_DISPLAY")?wayland:NULL,getenv("DISPLAY")?x11:NULL,
                       getenv("WSL_DISTRO_NAME")?windows:NULL,getenv("TMUX")?tmux:NULL};
    char text[65537];
    for(size_t i=0;i<sizeof providers/sizeof *providers;i++) {
        if(!providers[i] || capture_command(providers[i],text,sizeof text)!=0) continue;
        size_t length=strlen(text);
        if(!length) return;
        if(length==sizeof text-1) break;
        size_t out=0;
        for(size_t j=0;j<length;j++) {
            if(text[j]=='\r' && j+1<length && text[j+1]=='\n') continue;
            text[out++]=text[j]=='\n'?'\r':text[j];
        }
        send_to_session(fd,text,out);
        return;
    }
    writebytes("\a",1);
}

static void configure_tmux_shortcut(void) {
    if(cfg.menu_key!=10 || !getenv("TMUX")) return;
    char binding[4096], normalized[4096];
    char *list[]={"tmux","list-keys","-T","root","C-j",NULL};
    if(capture_command(list,binding,sizeof binding)!=0) return;
    if(strstr(binding,"#{m/r:^(kty|kitty-cli)$,#{pane_current_command}}")) return;
    size_t used=0;
    for(size_t i=0;binding[i] && used+1<sizeof normalized;i++) {
        if(isspace((unsigned char)binding[i])) {
            if(used && normalized[used-1]!=' ') normalized[used++]=' ';
        } else normalized[used++]=binding[i];
    }
    if(used && normalized[used-1]==' ') used--;
    normalized[used]=0;
    /* Replace only the known pane-navigation binding. Other user commands
     * remain untouched. The condition preserves navigation outside KiTTY. */
    if(strcmp(normalized,"bind-key -T root C-j select-pane -D") &&
       strcmp(normalized,"bind-key -n C-j select-pane -D")) {
        copy(notice,"tmux captura Ctrl+J; existe outro comando associado a essa tecla.",sizeof notice);
        return;
    }
    char *bind[]={"tmux","bind-key","-T","root","C-j","if-shell","-F",
        "#{m/r:^(kty|kitty-cli)$,#{pane_current_command}}","send-keys C-j","select-pane -D",NULL};
    if(capture_command(bind,binding,sizeof binding)!=0)
        copy(notice,"Não foi possível liberar Ctrl+J no tmux.",sizeof notice);
}
static void initconfig(void) {
    const char *base=getenv("XDG_CONFIG_HOME"), *home=getenv("HOME");
    char dir[1024]; int legacy_shortcuts=0;
    memset(&cfg,0,sizeof cfg); memcpy(cfg.magic,"KITCLI3",8); cfg.search_key=6; cfg.menu_key=10; cfg.save_key=19; cfg.colour=1;
    copy(cfg.ip_patterns,default_ip_patterns,sizeof cfg.ip_patterns);
    if(base && base[0]=='/') snprintf(dir,sizeof dir,"%s/kitty-cli",base);
    else snprintf(dir,sizeof dir,"%s/.config/kitty-cli",home?home:".");
    /* mkdir the XDG parent as well for a fresh home directory. */
    char parent[1024]; copy(parent,dir,sizeof parent); char *slash=strrchr(parent,'/'); if(slash) { *slash=0; mkdir(parent,0700); }
    mkdir(dir,0700); snprintf(configfile,sizeof configfile,"%s/native.dat",dir);
    FILE *f=fopen(configfile,"rb");
    if(f) {
        Config loaded={0};
        size_t bytes=fread(&loaded,1,sizeof loaded,f);
        if((bytes==sizeof loaded || bytes==offsetof(Config,saved_meta) || bytes==offsetof(Config,ip_patterns) || bytes==offsetof(Config,credential_count) || bytes==offsetof(Config,syntax_disabled)) && (!memcmp(loaded.magic,"KITCLI2",8) || !memcmp(loaded.magic,"KITCLI3",8)) &&
           loaded.count>=0 && loaded.count<=LIMIT && loaded.recent_count>=0 && loaded.recent_count<=20 &&
           loaded.menu_key>0 && loaded.menu_key<32 && loaded.save_key>0 && loaded.save_key<32 &&
           loaded.search_key>0 && loaded.search_key<32 && loaded.menu_key!=loaded.save_key &&
           loaded.search_key!=loaded.menu_key && loaded.search_key!=loaded.save_key) {
            legacy_shortcuts=!memcmp(loaded.magic,"KITCLI2",8);
            cfg=loaded;
            if(bytes<offsetof(Config,saved_meta)) copy(cfg.ip_patterns,default_ip_patterns,sizeof cfg.ip_patterns);
        } else if(bytes==sizeof(ConfigV1) && !memcmp(loaded.magic,"KITCLI1",8)) {
            ConfigV1 old; memcpy(&old,&loaded,sizeof old);
            if(old.count>=0 && old.count<=LIMIT) {
                legacy_shortcuts=1;
                memcpy(cfg.user,old.user,sizeof cfg.user);
                cfg.colour=old.colour; cfg.count=old.count;
                if(old.menu_key>0 && old.menu_key<32 && old.save_key>0 && old.save_key<32 && old.menu_key!=old.save_key) {
                    cfg.menu_key=old.menu_key; cfg.save_key=old.save_key;
                    if(cfg.search_key==cfg.menu_key || cfg.search_key==cfg.save_key) {
                        for(int k=1;k<32;k++) if(k!=cfg.menu_key && k!=cfg.save_key) { cfg.search_key=k; break; }
                    }
                }
                for(int i=0;i<cfg.count;i++) memcpy(&cfg.profiles[i],&old.profiles[i],sizeof(ProfileV1));
            }
        }
        fclose(f);
    }
    /* Migrate the previous default while preserving custom shortcuts. */
    if(legacy_shortcuts && cfg.menu_key==29) {
        if(cfg.save_key==10) cfg.save_key=29;
        if(cfg.search_key==10) cfg.search_key=29;
        cfg.menu_key=10;
    }
    memcpy(cfg.magic,"KITCLI3",8);
    cfg.user[79]=cfg.password[255]=0;
    for(int i=0;i<cfg.count;i++) cfg.saved_meta[i].group[63]=0;
    cfg.ip_patterns[sizeof cfg.ip_patterns-1]=0;
    if(cfg.credential_count<0 || cfg.credential_count>CREDENTIAL_LIMIT) cfg.credential_count=0;
    if(cfg.credential_active<0 || cfg.credential_active>=cfg.credential_count+2)
        cfg.credential_active=0;
    for(int i=0;i<cfg.credential_count;i++) {
        Credentials *c=&cfg.credentials[i];
        c->name[79]=c->user[79]=c->password[255]=0;
    }
    for(int i=0;i<cfg.count+cfg.recent_count;i++) {
        Profile *p=i<cfg.count?&cfg.profiles[i]:&cfg.recent[i-cfg.count];
        p->name[79]=p->host[255]=p->user[79]=p->port[7]=p->key[511]=p->password[255]=0;
    }
}
static void persist(void) {
    char temp[1200]; snprintf(temp,sizeof temp,"%s.XXXXXX",configfile); int fd=mkstemp(temp);
    if(fd<0) { copy(notice,"Falha ao salvar configurações.",sizeof notice); return; }
    FILE *f=fdopen(fd,"wb"); if(!f) { close(fd); unlink(temp); return; }
    int ok=fwrite(&cfg,1,sizeof cfg,f)==sizeof cfg; if(fclose(f)) ok=0;
    if(!ok || rename(temp,configfile)) { unlink(temp); copy(notice,"Falha ao salvar configurações.",sizeof notice); }
}
static int menu_keypress(void) {
    int key=popup_getch();
    if(key==24) { quitting=1; return 27; }
    return key;
}
static attr_t accent, border_style;
static void ui_begin(void) {
    popup_initialize();
    set_escdelay(25);
    cbreak();
    noecho();
    keypad(stdscr,TRUE);
    curs_set(0);
    ui=popup_window();
    accent=A_BOLD;
    border_style=A_BOLD;
    if(has_colors() && start_color()==OK && use_default_colors()==OK) {
        if(COLOR_PAIRS>82 && init_pair(82,COLOR_CYAN,-1)==OK)
            accent|=COLOR_PAIR(82);
        if(COLOR_PAIRS>83 && init_pair(83,COLOR_WHITE,-1)==OK)
            border_style|=COLOR_PAIR(83);
    }
}
static void ui_text(int row,int col,const char *text,attr_t style) {
    int width=getmaxx(ui)-col-1;
    if(row<0 || row>=getmaxy(ui) || width<=0) return;
    wattron(ui,style);
    mvwaddnstr(ui,row,col,text,width);
    wattroff(ui,style);
}
static void title(const char *text) {
    werase(ui);
    if(getmaxy(ui)>2 && getmaxx(ui)>2) {
        wattron(ui,border_style);
        box(ui,0,0);
        wattroff(ui,border_style);
    }
    ui_text(1,2,">_",accent);
    ui_text(1,5,text,A_BOLD);
}
static void menu_item(int row,const char *label,int selected) {
    if(selected) ui_text(row,2,"›",accent);
    ui_text(row,5,label,selected?accent:A_NORMAL);
}
static void menu_hint(const char *hint) {
    ui_text(getmaxy(ui)-2,2,hint,A_DIM);
}
static int choose_expandable(const char *heading,const char **items,int count,
                             int group,const char **children,int child_count) {
    int current=0, expanded=0;
    while(!quitting) {
        title(heading);
        int rows=getmaxy(ui)-6;
        if(rows<1) rows=1;
        int top=current>=rows?current-rows+1:0;
        int total=count+(expanded?child_count:0);
        for(int i=top;i<total && i<top+rows;i++) {
            const char *label;
            if(expanded && i==group) label="Abas ⌄";
            else if(expanded && i>group && i<=group+child_count) label=children[i-group-1];
            else label=items[i-(expanded && i>group?child_count:0)];
            menu_item(3+i-top,label,i==current);
        }
        menu_hint("↑↓ / j k  navegar    ↵ / espaço  selecionar    esc  voltar");
        wrefresh(ui);
        int ch=menu_keypress();
        if(quitting) return -1;
        if(ch==27) {
            if(!expanded) return -1;
            expanded=0;
            current=group;
        }
        if((ch==KEY_UP || ch=='k') && current>0) current--;
        if((ch==KEY_DOWN || ch=='j') && current<total-1) current++;
        if(ch=='g') current=0;
        if(ch=='G') current=total-1;
        if(ch=='\n' || ch=='\r' || ch==KEY_ENTER || ch==' ') {
            if(current==group) {
                expanded=!expanded;
                if(expanded) current++;
            } else if(expanded && current>group && current<=group+child_count)
                return count+current-group-1;
            else return current-(expanded && current>group?child_count:0);
        }
    }
    return -1;
}
static int choose(const char *heading,const char **items,int count) {
    return choose_expandable(heading,items,count,-1,NULL,0);
}
static const char *credential_name(int profile);

static void show_connection_profile(int profile) {
    char label[120];
    snprintf(label,sizeof label,"Tab · %s",credential_name(profile));
    mvwhline(ui,2,1,' ',getmaxx(ui)-2);
    ui_text(2,2,label,A_DIM);
}

static int ui_readline(char *value, int max, int secret, int *profile) {
    int row,col; getyx(ui,row,col);
    int len=0; value[0]=0;
    while(!quitting) {
        int ch=menu_keypress();
        if(ch==ERR) continue;
        if(ch==27) return ERR;
        if(profile && (ch=='\t' || ch==KEY_BTAB)) {
            int count=cfg.credential_count+2;
            *profile=(*profile+count+(ch=='\t'?1:-1))%count;
            show_connection_profile(*profile);
        }
        if(ch=='\n' || ch=='\r' || ch==KEY_ENTER) return OK;
        if(ch==KEY_BACKSPACE || ch==127 || ch==8) { if(len) value[--len]=0; }
        else if(ch>=32 && ch<=255 && len<max) { value[len++]=ch; value[len]=0; }
        int clear_width=getmaxx(ui)-col-1;
        if(clear_width>0) mvwhline(ui,row,col,' ',clear_width);
        wmove(ui,row,col);
        int available=getmaxx(ui)-col-2;
        if(available>0 && !secret) waddnstr(ui,value+(len>available?len-available:0),available);
        wrefresh(ui);
    }
    return ERR;
}
static void search_history(TerminalView *view) {
    ui=popup_footer();
    if(getmaxx(ui)<5) return;
    const char *prompt=" / ";
    curs_set(1);
    while(!quitting) {
        char query[128];
        werase(ui);
        const char *label=getmaxx(ui)>20?prompt:" / ";
        ui_text(0,0,label,accent);
        wmove(ui,0,strlen(label));
        if(ui_readline(query,sizeof query-1,0,NULL)!=OK ||
           view_search(view,query,-1)) break;
        prompt=" Sem resultado / ";
    }
    curs_set(0);
}

static int field(const char *label, char *value, int size) {
    char input[512]; title(label); mvwprintw(ui,4,2,"Atual: %.*s",getmaxx(ui)>10?getmaxx(ui)-10:1,value); mvwprintw(ui,6,2,"Novo valor (Enter mantém; - limpa): "); noecho(); curs_set(1); int result=ui_readline(input,size-1<511?size-1:511,0,NULL); noecho(); curs_set(0);
    if(result==ERR) return 0;
    if(!strcmp(input,"-")) value[0]=0;
    else if(*input) copy(value,input,size);
    return 1;
}
static int password_field(const char *label, char *value, int size) {
    char input[256]={0};
    title(label);
    mvwprintw(ui,4,2,"Senha: %s",*value?"salva":"não configurada");
    mvwprintw(ui,6,2,"Nova senha (oculta; Enter mantém; - remove): ");
    noecho(); curs_set(1);
    int result=ui_readline(input,size-1,1,NULL);
    curs_set(0);
    if(result!=ERR) {
        if(!strcmp(input,"-")) value[0]=0;
        else if(*input) copy(value,input,size);
    }
    smemclr(input,sizeof input);
    return result!=ERR;
}
static int valid_profile(Profile *p) {
    char *end; long port=strtol(p->port,&end,10);
    if(!*p->host || p->host[0]=='-' || strchr(p->host,' ') || port<1 || port>65535 || *end) { copy(notice,"Endereço ou porta inválidos.",sizeof notice); return 0; } return 1;
}
static Profile profile_defaults(int profile) {
    Profile p={0};
    if(profile!=1) {
        const Credentials *c=profile>=2?&cfg.credentials[profile-2]:NULL;
        copy(p.user,c?c->user:cfg.user,sizeof p.user);
        copy(p.password,c?c->password:cfg.password,sizeof p.password);
    }
    copy(p.port,"22",sizeof p.port);
    return p;
}

static Profile blank(void) { return profile_defaults(cfg.credential_active); }

static const char *credential_name(int profile) {
    if(profile==0) return "Padrão";
    if(profile==1) return "Sem credenciais";
    return cfg.credentials[profile-2].name;
}

static void credentials_menu(void) {
    while(!quitting) {
        const char *items[CREDENTIAL_LIMIT+1]={"Adicionar perfil"};
        for(int i=0;i<cfg.credential_count;i++) items[i+1]=cfg.credentials[i].name;
        int selected=choose("Perfis de credenciais",items,cfg.credential_count+1);
        if(selected<0) return;
        int index=selected-1;
        if(index>=0) {
            const char *actions[]={"Usar perfil","Editar","Excluir","Voltar"};
            int choice=choose(cfg.credentials[index].name,actions,4);
            if(choice==0) { cfg.credential_active=index+2; persist(); return; }
            if(choice==2) {
                const char *confirm[]={"Cancelar","Excluir perfil"};
                if(choose("Excluir perfil?",confirm,2)==1) {
                    memmove(cfg.credentials+index,cfg.credentials+index+1,
                            (cfg.credential_count-index-1)*sizeof(Credentials));
                    cfg.credential_count--;
                    smemclr(&cfg.credentials[cfg.credential_count],sizeof(Credentials));
                    if(cfg.credential_active==index+2) cfg.credential_active=0;
                    else if(cfg.credential_active>index+2) cfg.credential_active--;
                    persist();
                }
            }
            if(choice!=1) continue;
        } else if(cfg.credential_count==CREDENTIAL_LIMIT) {
            const char *back[]={"Voltar"};
            choose("Limite de 16 perfis",back,1);
            continue;
        }
        Credentials edited={0};
        if(index>=0) edited=cfg.credentials[index];
        if(field("Nome do perfil",edited.name,sizeof edited.name) && *edited.name &&
           field("Usuário do perfil",edited.user,sizeof edited.user) &&
           password_field("Senha do perfil",edited.password,sizeof edited.password)) {
            if(index<0) index=cfg.credential_count++;
            cfg.credentials[index]=edited;
            persist();
        }
        smemclr(&edited,sizeof edited);
    }
}
static int edit_profile(Profile *p) {
    field("Endereço ou nome do servidor",p->host,sizeof p->host); field("Usuário",p->user,sizeof p->user); password_field("Senha da sessão",p->password,sizeof p->password); field("Porta SSH",p->port,sizeof p->port); field("Chave privada PPK (opcional)",p->key,sizeof p->key); return valid_profile(p);
}
static void save_profile(Profile p) {
    field("Nome da sessão",p.name,sizeof p.name); if(!*p.name) copy(p.name,p.host,sizeof p.name);
    for(int i=0;i<cfg.count;i++) if(!strcmp(cfg.profiles[i].name,p.name)) { cfg.profiles[i]=p; persist(); return; }
    if(cfg.count<LIMIT) { memset(&cfg.saved_meta[cfg.count],0,sizeof cfg.saved_meta[0]); cfg.profiles[cfg.count++]=p; persist(); } else copy(notice,"Limite de 64 sessões atingido.",sizeof notice);
}
static int parse_shortcut(const char *text) {
    char normalized[32]; size_t n=0;
    for(;*text;text++) {
        if(isspace((unsigned char)*text)) continue;
        if(n+1>=sizeof normalized) return 0;
        normalized[n++]=toupper((unsigned char)*text);
    }
    normalized[n]=0;
    const char *key=normalized;
    if(!strncmp(key,"CTRL+",5)) key+=5;
    else if(*key=='^') key++;
    if(strlen(key)!=1) return 0;
    if((*key>='A' && *key<='Z') || *key==']') return *key-64;
    return 0;
}
static void edit_shortcut(int *target) {
    char text[32]="", message[128]="";
    int len=0, done=0;
    /* Capture real Ctrl combinations without turning Ctrl+C into SIGINT. */
    struct termios previous_input, shortcut_input;
    tcgetattr(0,&previous_input); shortcut_input=previous_input; cfmakeraw(&shortcut_input);
    raw(); nonl(); noecho(); curs_set(1);
    tcsetattr(0,TCSANOW,&shortcut_input);
    while(!quitting && !done) {
        title("Alterar atalho");
        mvwprintw(ui,4,2,"Atual: Ctrl+%c",*target+64);
        mvwprintw(ui,6,2,"Digite J, Ctrl+J ou ^J; ou pressione o atalho.");
        mvwprintw(ui,7,2,"Enter mantém; Esc cancela.");
        mvwprintw(ui,9,2,"Atalho: %s",text);
        if(*message) mvwprintw(ui,11,2,"%.*s",getmaxx(ui)-4,message);
        wmove(ui,9,10+len); wrefresh(ui);
        int ch=menu_keypress(), candidate=0;
        if(ch==ERR) continue;
        if(ch==27) break;
        if(ch=='\r' || ch==KEY_ENTER || (ch=='\n' && len)) {
            if(!len) break;
            candidate=parse_shortcut(text);
        } else if(ch==KEY_BACKSPACE || ch==127 || ch==8) {
            if(len) text[--len]=0;
            continue;
        } else if(ch>0 && ch<32) candidate=ch;
        else if(ch>=32 && ch<=126) {
            if(len<(int)sizeof text-1) { text[len++]=ch; text[len]=0; }
            continue;
        } else continue;
        if(!candidate) copy(message,"Formato inválido. Exemplo: Ctrl+J.",sizeof message);
        else if(candidate==24) copy(message,"Ctrl+X é reservado para sair.",sizeof message);
        else if(candidate==17) copy(message,"Ctrl+Q é reservado para fechar a aba ativa.",sizeof message);
        else if((target!=&cfg.menu_key && candidate==cfg.menu_key) ||
                (target!=&cfg.save_key && candidate==cfg.save_key) ||
                (target!=&cfg.search_key && candidate==cfg.search_key))
            copy(message,"Atalho já utilizado por outra função.",sizeof message);
        else { *target=candidate; done=1; }
        if(!done) { len=0; text[0]=0; }
    }
    noraw(); cbreak(); nl(); noecho(); curs_set(0);
    tcsetattr(0,TCSANOW,&previous_input);
}
extern int kitty_syntax_rule_count(void);
extern const char *kitty_syntax_rule_name(int);
extern void kitty_syntax_highlight_mask(termchar *,int,unsigned);

static void syntax_menu(void) {
    while(!quitting) {
        int count=kitty_syntax_rule_count();
        char labels[32][80];
        const char *items[33]={"Realce geral"};
        snprintf(labels[0],sizeof labels[0],"[%c] Realce geral",cfg.colour?'x':' ');
        items[0]=labels[0];
        for(int i=0;i<count;i++) {
            snprintf(labels[i+1],sizeof labels[i+1],"[%c] %s",
                     cfg.syntax_disabled&(1u<<i)?' ':'x',kitty_syntax_rule_name(i));
            items[i+1]=labels[i+1];
        }
        int option=choose("Realce",items,count+1);
        if(option<0) return;
        if(option==0) cfg.colour=!cfg.colour;
        else cfg.syntax_disabled^=1u<<(option-1);
        persist();
    }
}

/* Returns -1 for malformed lists, 0 for no match and 1 for a match. */
static int match_ip_patterns(const char *patterns,const unsigned char *address) {
    int matched=0;
    const char *cursor=patterns;
    while(isspace((unsigned char)*cursor)) cursor++;
    while(*cursor) {
        int same=1;
        for(int octet=0;octet<4;octet++) {
            if(*cursor=='*') cursor++;
            else {
                int number=0,digits=0;
                while(*cursor>='0' && *cursor<='9') {
                    if(++digits>3) return -1;
                    number=number*10+(*cursor++-'0');
                }
                if(!digits || number>255) return -1;
                if(address && address[octet]!=number) same=0;
            }
            if(octet<3) {
                if(*cursor!='.') return -1;
                cursor++;
            }
        }
        matched|=same;
        while(isspace((unsigned char)*cursor)) cursor++;
        if(!*cursor) break;
        if(*cursor++!=',') return -1;
        while(isspace((unsigned char)*cursor)) cursor++;
        if(!*cursor) return -1;
    }
    return matched;
}

static int allowed_ip(const char *ip) {
    struct in_addr address;
    return inet_pton(AF_INET,ip,&address)==1 &&
        match_ip_patterns(cfg.ip_patterns,(const unsigned char *)&address)==1;
}

static void configure_ip_patterns(void) {
    char patterns[sizeof cfg.ip_patterns];
    copy(patterns,cfg.ip_patterns,sizeof patterns);
    if(!field("IPs clicáveis (ex.: 10.*.199.*, 172.16.*.*)",patterns,sizeof patterns)) return;
    if(match_ip_patterns(patterns,NULL)<0) {
        const char *back[]={"Voltar"};
        choose("Faixa inválida. Use quatro octetos ou * e separe por vírgulas.",back,1);
        return;
    }
    copy(cfg.ip_patterns,patterns,sizeof cfg.ip_patterns);
}

static void settings(void) {
    while(1) {
        char user[120],menu[120],save[120],search[120],colour[120];
        snprintf(user,sizeof user,"Usuário padrão: %s",*cfg.user?cfg.user:"(nenhum)");
        snprintf(menu,sizeof menu,"Voltar ao menu: Ctrl+%c",cfg.menu_key+64);
        snprintf(save,sizeof save,"Salvar sessão: Ctrl+%c",cfg.save_key+64);
        snprintf(search,sizeof search,"Abrir busca: Ctrl+%c",cfg.search_key+64);
        snprintf(colour,sizeof colour,"Realce de sintaxe: %s",cfg.colour?"ligado":"desligado");
        const char *items[]={user,"Senha padrão (entrada oculta)",menu,save,search,colour,"Perfis de credenciais","IPs clicáveis","Voltar"};
        int n=choose("Configurações",items,9);
        if(n<0 || n==8) return;
        if(n==0) field("Usuário padrão",cfg.user,sizeof cfg.user);
        if(n==1) password_field("Senha padrão",cfg.password,sizeof cfg.password);
        if(n==5) syntax_menu();
        if(n==6) credentials_menu();
        if(n==7) configure_ip_patterns();
        if(n>=2 && n<=4) {
            edit_shortcut(n==2?&cfg.menu_key:n==3?&cfg.save_key:&cfg.search_key);
        }
        persist();
        configure_tmux_shortcut();
    }
}
static int saved_list(Profile *p,int favorites_only,const char *filter,const char *group) {
    while(!quitting) {
        const char *items[LIMIT];
        char labels[LIMIT][440];
        int indices[LIMIT],count=0;
        for(int favorite=1;favorite>=0;favorite--) {
            if(!favorite && favorites_only) break;
            for(int i=0;i<cfg.count;i++) {
                const Profile *profile=&cfg.profiles[i];
                const char *name=cfg.saved_meta[i].group;
                if(!!cfg.saved_meta[i].favorite!=favorite) continue;
                if(group && strcmp(group,name)) continue;
                if(filter && !strcasestr(profile->name,filter) &&
                   !strcasestr(profile->host,filter) && !strcasestr(name,filter)) continue;
                snprintf(labels[count],sizeof labels[count],"%s%s%s%s — %s",
                         favorite?"★ ":"",name,*name?" / ":"",profile->name,profile->host);
                items[count]=labels[count];
                indices[count++]=i;
            }
        }
        if(!count) {
            const char *back[]={"Voltar"};
            choose("Nenhuma sessão encontrada",back,1);
            return 0;
        }
        int selected=choose("Sessões salvas",items,count);
        if(selected<0) return 0;
        int index=indices[selected];
        const char *actions[]={"Conectar","Editar","Excluir","Voltar",
            cfg.saved_meta[index].favorite?"Remover dos favoritos":"Marcar como favorito","Definir grupo"};
        int action=choose(cfg.profiles[index].name,actions,6);
        if(action==0) { *p=cfg.profiles[index]; return 1; }
        if(action==1) {
            Profile edited=cfg.profiles[index];
            if(edit_profile(&edited)) { cfg.profiles[index]=edited; persist(); }
        } else if(action==2) {
            const char *confirm[]={"Cancelar","Excluir sessão"};
            if(choose("Confirmar exclusão",confirm,2)==1) {
                int remaining=cfg.count-index-1;
                memmove(cfg.profiles+index,cfg.profiles+index+1,remaining*sizeof(Profile));
                memmove(cfg.saved_meta+index,cfg.saved_meta+index+1,remaining*sizeof cfg.saved_meta[0]);
                cfg.count--;
                smemclr(&cfg.profiles[cfg.count],sizeof(Profile));
                memset(&cfg.saved_meta[cfg.count],0,sizeof cfg.saved_meta[0]);
                persist();
            }
        } else if(action==4) {
            cfg.saved_meta[index].favorite=!cfg.saved_meta[index].favorite;
            persist();
        } else if(action==5 && field("Grupo da sessão",cfg.saved_meta[index].group,
                                    sizeof cfg.saved_meta[index].group)) persist();
    }
    return 0;
}

static int saved_groups(Profile *p) {
    const char *groups[LIMIT+1], *labels[LIMIT+1];
    int count=0;
    for(int i=0;i<cfg.count;i++) {
        const char *group=cfg.saved_meta[i].group;
        int j=0;
        while(j<count && strcmp(groups[j],group)) j++;
        if(j==count) {
            groups[count]=group;
            labels[count++]=*group?group:"Sem grupo";
        }
    }
    if(!count) return saved_list(p,0,NULL,NULL);
    int selected=choose("Grupos",labels,count);
    if(selected<0) return 0;
    char group[64];
    copy(group,groups[selected],sizeof group);
    return saved_list(p,0,NULL,group);
}
static int recent_sessions(Profile *p) {
    if(!cfg.recent_count) { copy(notice,"Nenhuma conexão recente.",sizeof notice); return 0; }
    const char *items[20]; char labels[20][380];
    for(int i=0;i<cfg.recent_count;i++) {
        snprintf(labels[i],sizeof labels[i],"%s — %s",cfg.recent[i].name,cfg.recent[i].host);
        items[i]=labels[i];
    }
    int n=choose("Conexões recentes",items,cfg.recent_count);
    if(n<0) return 0;
    const char *actions[]={"Conectar","Salvar como sessão","Voltar"};
    int action=choose(cfg.recent[n].host,actions,3);
    if(action==0) {
        *p=cfg.recent[n];
        Profile defaults=blank();
        if(cfg.credential_active!=1 && !strcmp(p->user,defaults.user))
            copy(p->password,defaults.password,sizeof p->password);
        smemclr(&defaults,sizeof defaults);
        return 1;
    }
    if(action==1) save_profile(cfg.recent[n]);
    return 0;
}
static int saved(Profile *p) {
    while(!quitting) {
        const char *items[]={"Listar sessões salvas","Adicionar manualmente","Conexões recentes",
                             "Favoritos","Grupos","Buscar sessão","Voltar"};
        int n=choose("Sessões salvas",items,7);
        if(n<0 || n==6) return 0;
        if(n==0 && saved_list(p,0,NULL,NULL)) return 1;
        if(n==1) { Profile created=blank(); if(edit_profile(&created)) save_profile(created); }
        if(n==2 && recent_sessions(p)) return 1;
        if(n==3 && saved_list(p,1,NULL,NULL)) return 1;
        if(n==4 && saved_groups(p)) return 1;
        if(n==5) {
            char filter[128]="";
            if(field("Buscar por nome, IP ou grupo",filter,sizeof filter) &&
               saved_list(p,0,filter,NULL)) return 1;
        }
    }
    return 0;
}
static void remember(Profile p) {
    /* History records connection attempts, never passwords. */
    memset(p.password,0,sizeof p.password);
    int found=-1;
    for(int i=0;i<cfg.recent_count;i++)
        if(!strcmp(cfg.recent[i].host,p.host) && !strcmp(cfg.recent[i].user,p.user) && !strcmp(cfg.recent[i].port,p.port)) { found=i; break; }
    if(found>=0) { memmove(cfg.recent+found,cfg.recent+found+1,(cfg.recent_count-found-1)*sizeof(Profile)); cfg.recent_count--; }
    if(cfg.recent_count==20) cfg.recent_count--;
    memmove(cfg.recent+1,cfg.recent,cfg.recent_count*sizeof(Profile));
    cfg.recent[0]=p; cfg.recent_count++;
    persist();
}
static int tab_count;

enum { HOME_CONNECT_IP=4, HOME_RESUME, HOME_CLOSE_ALL };

static int main_menu(char *query, size_t size) {
    const char *items[]={"Nova conexão","Sessões salvas","Configurações / usuário / atalhos","Sair","Retomar conexão","Fechar todas as conexões"};
    int last=tab_count?5:3;
    int current=tab_count?4:0; query[0]=0;
    while(!quitting) {
        title("Conexões — busca rápida");
        wchar_t label[80];
        size_t length=mbstowcs(label,credential_name(cfg.credential_active),79);
        if(length!=(size_t)-1) {
            label[length]=L'\0';
            int width=wcswidth(label,length);
            int columns=getmaxx(ui);
            while(width>columns-4 && length) width=wcswidth(label,--length);
            if(width>0) {
                int column=columns-width-2;
                int row=column>=28?1:2;
                wattron(ui,A_DIM);
                mvwaddnwstr(ui,row,column,label,length);
                wattroff(ui,A_DIM);
            }
        }
        ui_text(3,2,"›",accent);
        ui_text(3,5,*query?query:"Digite um IP para conectar",*query?A_NORMAL:A_DIM);
        for(int i=0;i<=last;i++) menu_item(5+i,items[i],!*query && i==current);
        if(*notice) ui_text(getmaxy(ui)-3,2,notice,A_BOLD);
        menu_hint(*query?"↵ / espaço  conectar    Tab  perfil    esc  limpar":"↑↓ / j k  navegar    ↵ / espaço  selecionar    Tab  perfil");
        wrefresh(ui);
        int ch=menu_keypress(); size_t len=strlen(query);
        if(ch==27) { if(len) query[0]=0; else return -1; }
        else if(ch=='\t' || ch==KEY_BTAB) {
            int count=cfg.credential_count+2;
            cfg.credential_active=(cfg.credential_active+count+(ch=='\t'?1:-1))%count;
            persist();
        }
        else if((ch==KEY_UP || ch=='k') && current>0) current--;
        else if((ch==KEY_DOWN || ch=='j') && current<last) current++;
        else if(ch==KEY_BACKSPACE || ch==127 || ch==8) { if(len) query[len-1]=0; }
        else if(ch=='g') current=0;
        else if(ch=='G') current=last;
        else if(ch=='\n' || ch=='\r' || ch==KEY_ENTER || ch==' ') return len?HOME_CONNECT_IP:current>=4?current+1:current;
        else if((ch=='.' || (ch>='0'&&ch<='9')) && len+1<size) { query[len]=ch; query[len+1]=0; }
    }
    return -1;
}
/* The custom KiTTY renderer is reused on plain text cells. Escape sequences pass through. */
typedef struct { char text[4096], escape[4096], sgr[4096], ip[80], ips[100][16]; int len,esc,escmode,iplen,nips,screen_switch, silent; } Output;
static void ip_flush(Output *o) {
    o->ip[o->iplen]=0;
    o->iplen=0;
    if(!allowed_ip(o->ip)) return;
    for(int i=0;i<o->nips;i++) if(!strcmp(o->ips[i],o->ip)) return;
    if(o->nips==100) {
        memmove(o->ips,o->ips+1,99*sizeof o->ips[0]);
        o->nips--;
    }
    copy(o->ips[o->nips++],o->ip,sizeof o->ips[0]);
}
static void flush_text(Output *o) {
    if(!o->len) return;
    if(o->silent) { o->len=0; return; }
    termchar cells[4096]; memset(cells,0,sizeof cells); for(int i=0;i<o->len;i++) { cells[i].chr=(unsigned char)o->text[i]; cells[i].attr=ATTR_DEFAULT; }
    if(cfg.colour) kitty_syntax_highlight_mask(cells,o->len,cfg.syntax_disabled);
    unsigned long previous=ATTR_DEFAULT;
    for(int i=0;i<o->len;i++) { unsigned long style=cells[i].attr; if(style!=previous) { writebytes("\033[0m",4); writebytes(o->sgr,strlen(o->sgr)); if(style!=ATTR_DEFAULT) { unsigned long color=(style&ATTR_FGMASK)>>ATTR_FGSHIFT; char seq[40]; int n=snprintf(seq,sizeof seq,"\033[%d;%lum",style&ATTR_BOLD?1:22,(color<8?30:90)+(color%8)); writebytes(seq,n); } previous=style; } writebytes(o->text+i,1); }
    if(previous!=ATTR_DEFAULT) { writebytes("\033[0m",4); writebytes(o->sgr,strlen(o->sgr)); } o->len=0;
}
static void output(Output *o, const char *data, int len) {
    for(int i=0;i<len;i++) { unsigned char c=data[i];
        if(o->escmode) { if(o->esc<(int)sizeof(o->escape)-1) o->escape[o->esc++]=c;
            int finished=0; if(o->escmode==1) { if(c=='[') o->escmode=2; else if(c==']'||c=='P'||c=='^'||c=='_') o->escmode=3; else if(c>=0x20&&c<=0x2f) o->escmode=4; else finished=1; }
            else if(o->escmode==2) finished=c>=0x40&&c<=0x7e;
            else if(o->escmode==3) finished=c==7 || (c=='\\'&&o->esc>1&&o->escape[o->esc-2]==27);
            else finished=c>=0x30;
            if(finished || o->esc==(int)sizeof(o->escape)-1) { o->escape[o->esc]=0; if(o->escape[1]=='['&&c=='m') { if(o->escape[2]=='m'||o->escape[2]=='0') o->sgr[0]=0; if(strlen(o->sgr)+o->esc<sizeof o->sgr) strcat(o->sgr,o->escape); } if(!strcmp(o->escape,"\033[?1049h") || !strcmp(o->escape,"\033[?1049l") ||
                    !strcmp(o->escape,"\033[?1047h") || !strcmp(o->escape,"\033[?1047l") ||
                    !strcmp(o->escape,"\033[?47h") || !strcmp(o->escape,"\033[?47l")) o->screen_switch=1;
                else if(!o->silent) writebytes(o->escape,o->esc);
                o->esc=o->escmode=0; } continue;
        }
        if(c==27) { flush_text(o); o->escape[0]=c; o->esc=1; o->escmode=1; continue; }
        if(isdigit(c)||c=='.') { if(o->iplen<78) o->ip[o->iplen++]=c; } else ip_flush(o);
        o->text[o->len++]=c; if(o->len==(int)sizeof o->text || c=='\n' || c=='\r') flush_text(o);
    }
}
static void replay_output(void *ctx,const char *data,int len) { output(ctx,data,len); }
static int pick_ip(Output *o, Profile *p) {
    char query[80]="";
    int profile=cfg.credential_active;
    ui=popup_dimensions(4,40);
    werase(ui);
    if(getmaxy(ui)<4 || getmaxx(ui)<22) return 0;
    wattron(ui,border_style);
    box(ui,0,0);
    wattroff(ui,border_style);
    ui_text(1,2,"Alterar conexão",accent);
    show_connection_profile(profile);
    wmove(ui,1,19);
    curs_set(1);
    int result=ui_readline(query,sizeof query-1,0,&profile);
    curs_set(0);
    if(result!=OK) return 0;
    struct in_addr addr; if(inet_pton(AF_INET,query,&addr)==1) { *p=profile_defaults(profile); copy(p->host,query,sizeof p->host); return 1; }
    const char *items[100]; for(int i=o->nips-1,n=0;i>=0;i--) if(allowed_ip(o->ips[i]) && strstr(o->ips[i],query)) items[n++]=o->ips[i];
    int n=0; for(int i=o->nips-1;i>=0;i--) if(allowed_ip(o->ips[i]) && strstr(o->ips[i],query)) n++;
    if(!n) { copy(notice,"Nenhum IP encontrado para a busca.",sizeof notice); return 0; }
    ui=popup_dimensions(16,72);
    int pick=choose("IPs encontrados",items,n); if(pick<0) return 0; *p=profile_defaults(profile); copy(p->host,items[pick],sizeof p->host); return 1;
}
static void on_resize(int sig) { (void)sig; resized=1; }
#define TAB_LIMIT 16
typedef struct {
    Profile profile;
    int fd, finished_normally;
    pid_t pid;
    int unread;
    TerminalView *view;
    Output output;
} SessionTab;
static SessionTab *tabs[TAB_LIMIT];
static int active_tab;
static int tab_left[TAB_LIMIT], tab_right[TAB_LIMIT];
static char tab_header[TAB_LIMIT*7+1], tab_destination[52];

static void close_tab(int index) {
    SessionTab *tab=tabs[index];
    view_free(tab->view);
    if(tab->fd>=0) close(tab->fd);
    if(tab->pid>0) {
        kill(tab->pid,SIGHUP);
        while(waitpid(tab->pid,NULL,0)<0 && errno==EINTR) {}
    }
    smemclr(&tab->profile,sizeof tab->profile);
    free(tab);
    memmove(tabs+index,tabs+index+1,(tab_count-index-1)*sizeof *tabs);
    tab_count--;
    if(active_tab>index || active_tab==tab_count) active_tab--;
}

static int confirm_close_all(const char *heading) {
    const char *actions[]={"Cancelar","Fechar todas"};
    return choose(heading,actions,2)==1;
}

static void close_all_connections(void) {
    while(tab_count) close_tab(tab_count-1);
    copy(notice,"Todas as conexões foram fechadas.",sizeof notice);
}

static int start_tab_backend(SessionTab *tab,Profile p,struct winsize size,
                             const struct termios *original) {
    int master;
    struct termios child_mode=*original;
    fflush(NULL);
    pid_t pid=forkpty(&master,NULL,&child_mode,&size);
    if(pid<0) return 0;
    if(!pid) { for(int i=0;i<tab_count;i++) if(tabs[i]->fd>=0) close(tabs[i]->fd);
        signal(SIGINT,SIG_DFL); signal(SIGTERM,SIG_DFL); char *args[16]; int n=0; args[n++]=self; args[n++]="-ssh"; args[n++]="-t"; args[n++]="-no-antispoof"; args[n++]="-P"; args[n++]=p.port; if(*p.user) { args[n++]="-l"; args[n++]=p.user; } if(*p.key) { args[n++]="-i"; args[n++]=p.key; } if(*p.password) { args[n++]="-pw"; args[n++]=p.password; } args[n++]=p.host; args[n]=NULL; exit(kitty_backend_main(n,args)); }
    tab->fd=master;
    tab->pid=pid;
    tab->finished_normally=0;
    return 1;
}

static int receive_tab(SessionTab *tab) {
    char data[4096];
    ssize_t length=read(tab->fd,data,sizeof data);
    if(length<0 && (errno==EINTR || errno==EAGAIN)) return 0;
    if(length<=0) {
        close(tab->fd);
        tab->fd=-1;
        view_set_fd(tab->view,-1);
        int status;
        pid_t result;
        do { result=waitpid(tab->pid,&status,0); } while(result<0 && errno==EINTR);
        tab->pid=0;
        tab->finished_normally=result>0 && WIFEXITED(status) && WEXITSTATUS(status)==0;
        if(!tab->finished_normally) {
            const char message[]="\r\nConexão interrompida. Ctrl+J → Reconectar.\r\n";
            view_feed(tab->view,message,sizeof message-1);
        }
    } else {
        view_feed(tab->view,data,(size_t)length);
        output(&tab->output,data,(int)length);
    }
    return 1;
}

static int pump_menu_sessions(void) {
    struct pollfd ready[TAB_LIMIT];
    for(int i=0;i<tab_count;i++) ready[i]=(struct pollfd){.fd=tabs[i]->fd,.events=POLLIN};
    if(poll(ready,tab_count,0)<=0) return 0;
    int changed=0;
    for(int i=0;i<tab_count;i++) {
        if(!ready[i].revents || !receive_tab(tabs[i])) continue;
        if(i==active_tab) changed=1;
        else tabs[i]->unread=1;
    }
    return changed;
}

static void open_tab(Profile p, struct winsize size, const struct termios *original) {
    if(tab_count==TAB_LIMIT) { copy(notice,"Limite de 16 abas.",sizeof notice); return; }
    /* Unix Plink substitutes the system login when -l is omitted. */
    if(!*p.user) {
        ui_begin();
        int confirmed=field("Usuário SSH",p.user,sizeof p.user);
        popup_end();
        if(!confirmed || !*p.user || quitting) return;
    }
    SessionTab *tab=calloc(1,sizeof *tab);
    if(!tab) return;
    if(!start_tab_backend(tab,p,size,original)) { free(tab); return; }
    tab->profile=p;
    tab->view=view_new(tab->fd,size.ws_row,size.ws_col,allowed_ip);
    tab->output.silent=1;
    active_tab=tab_count;
    tabs[tab_count++]=tab;
    remember(p);
}

static void draw_tab(struct winsize size) {
    SessionTab *tab=tabs[active_tab];
    tab->unread=0;
    Output drawing={0};
    drawing_frame=1;
    view_present(tab->view,replay_output,&drawing);
    flush_text(&drawing);
    const char *bar="\0337\033[?7l\033[1;1H\033[1;37m┌";
    writebytes(bar,strlen(bar));
    int remaining=size.ws_col;
    memset(tab_right,0,sizeof tab_right);
    size_t header_length=0;
    for(int index=0;index<tab_count && remaining>2;index++) {
        char label[16];
        int length=snprintf(label,sizeof label,"%d%s",index+1,
                            tabs[index]->unread?"*":" ");
        if(length+2+(index>0)>remaining) break;
        if(index>0) {
            writebytes(" ",1);
            tab_header[header_length++]=' ';
            remaining--;
        }
        writebytes("\033[0;37m[",8);
        if(index==active_tab) writebytes("\033[1;36m",7);
        else writebytes("\033[0;2m",6);
        writebytes(label,length);
        writebytes("\033[0;37m]",8);
        tab_header[header_length++]='[';
        memcpy(tab_header+header_length,label,length);
        header_length+=length;
        tab_header[header_length++]=']';
        tab_left[index]=2+size.ws_col-remaining;
        remaining-=length+2;
        tab_right[index]=1+size.ws_col-remaining;
    }
    const Profile *profile=&tab->profile;
    const char *name=*profile->name?profile->name:profile->host;
    tab_header[header_length]=0;
    tab_destination[0]=0;
    if(remaining>5) {
        int max_name=remaining-4;
        if(max_name>48) max_name=48;
        snprintf(tab_destination,sizeof tab_destination," %.*s ",max_name,tab->fd<0?"Desconectada / Ctrl+J":name);
        for(char *c=tab_destination;*c;c++)
            if((unsigned char)*c<32 || (unsigned char)*c>=127) *c='?';
        remaining-=strlen(tab_destination);
    }
    writebytes("\033[0;37m",7);
    while(remaining-->0) writebytes("─",3);
    if(*tab_destination) {
        writebytes("\033[1;36m",7);
        writebytes(tab_destination,strlen(tab_destination));
        writebytes("\033[0;37m",7);
    }
    writebytes("┐",3);
    for(int row=2;row<=size.ws_row+1;row++) {
        char edges[64];
        int length=snprintf(edges,sizeof edges,"\033[%d;1H│\033[%d;%dH│",
                            row,row,size.ws_col+2);
        writebytes(edges,length);
    }
    char bottom[32];
    int length=snprintf(bottom,sizeof bottom,"\033[%d;1H└",size.ws_row+2);
    writebytes(bottom,length);
    for(int col=0;col<size.ws_col;col++) writebytes("─",3);
    const char *finish="┘\033[?7h\0338";
    writebytes(finish,strlen(finish));
    drawing_frame=0;
    write_terminal(frame,frame_length);
    frame_length=0;
}

/* CSI u and xterm modifyOtherKeys encode modifiers explicitly. */
static int decode_modified_key(const char *input,int expected_modifier) {
    int code, modifier, end=0;
    if(sscanf(input,"\033[%6d;%3du%n",&code,&modifier,&end)!=2 || !end || input[end]) {
        end=0;
        modifier=1;
        if(sscanf(input,"\033[%6du%n",&code,&end)!=1 || !end || input[end]) {
            end=0;
            if(sscanf(input,"\033[27;%3d;%6d~%n",&modifier,&code,&end)!=2 || !end || input[end])
                return -1;
        }
    }
    /* Num Lock and Caps Lock do not change the meaning of local shortcuts. */
    if(modifier<1 || modifier>256) return -1;
    return ((modifier-1)&~(64|128))==expected_modifier-1?code:-1;
}

static int decode_keypad(const char *input) {
    static const char keys[]="0123456789./*-+\r=,";
    int code=decode_modified_key(input,1);
    if(code<57399 || code>57416) return -1;
    return keys[code-57399];
}

static size_t read_session_key(char *input,size_t capacity) {
    size_t length=0;
    while(length+1<capacity) {
        if(length) {
            fd_set ready;
            FD_ZERO(&ready);
            FD_SET(0,&ready);
            struct timeval wait={0,25000};
            if(select(1,&ready,NULL,NULL,&wait)<=0) break;
        }
        if(read(0,input+length,1)!=1) break;
        length++;
        if(input[0]!=27 || (length==2 && input[1]!='[')) break;
        if(length>2 && input[length-1]>='@' && input[length-1]<='~') break;
    }
    input[length]=0;
    return length;
}

static int store_clipboard(char *const args[],const char *text,size_t length) {
    FILE *input=tmpfile();
    if(!input) return 0;
    if(fwrite(text,1,length,input)!=length || fflush(input) || fseek(input,0,SEEK_SET)) {
        fclose(input);
        return 0;
    }
    pid_t pid=fork();
    if(pid==0) {
        if(dup2(fileno(input),0)<0) _exit(127);
        close(fileno(input));
        int null=open("/dev/null",O_WRONLY);
        if(null>=0) { dup2(null,1); dup2(null,2); close(null); }
        execvp(args[0],args);
        _exit(127);
    }
    fclose(input);
    if(pid<0) return 0;
    int status;
    while(waitpid(pid,&status,0)<0) if(errno!=EINTR) return 0;
    return WIFEXITED(status) && WEXITSTATUS(status)==0;
}

static void copy_selection(TerminalView *view) {
    char text[65536];
    size_t length=view_selection_copy(view,text,sizeof text);
    if(!length) return;
    char *wayland[]={"wl-copy",NULL};
    char *x11[]={"xclip","-selection","clipboard","-in",NULL};
    char *tmux[]={"tmux","load-buffer","-w","-",NULL};
    if((getenv("WAYLAND_DISPLAY") && store_clipboard(wayland,text,length)) ||
       (getenv("DISPLAY") && store_clipboard(x11,text,length)) ||
       (getenv("TMUX") && store_clipboard(tmux,text,length))) return;
    static const char base64[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char encoded[4*((sizeof text+2)/3)];
    size_t used=0;
    for(size_t i=0;i<length;i+=3) {
        unsigned value=(unsigned char)text[i]<<16;
        if(i+1<length) value|=(unsigned char)text[i+1]<<8;
        if(i+2<length) value|=(unsigned char)text[i+2];
        encoded[used++]=base64[value>>18];
        encoded[used++]=base64[(value>>12)&63];
        encoded[used++]=i+1<length?base64[(value>>6)&63]:'=';
        encoded[used++]=i+2<length?base64[value&63]:'=';
    }
    writebytes("\033]52;c;",7);
    writebytes(encoded,used);
    writebytes("\a",1);
}

static int handle_session_mouse(const char *input,char clicked_ip[16]) {
    unsigned button,x,y;
    char event;
    int end=0;
    if(sscanf(input,"\033[<%3u;%5u;%5u%c%n",&button,&x,&y,&event,&end)!=4 ||
       !end || input[end] || (event!='M' && event!='m')) return 0;
    static TerminalView *drag_view;
    static unsigned press_x,press_y;
    static int moved;
    TerminalView *view=tabs[active_tab]->view;
    if(event=='m') {
        if((button&3)==0 && drag_view==view) {
            view_selection_move(view,(int)y-2,(int)x-2);
            if(!moved && x==press_x && y==press_y &&
               view_ip_at(view,(int)y-2,(int)x-2,clicked_ip) && !allowed_ip(clicked_ip))
                clicked_ip[0]=0;
            else if(moved || x!=press_x || y!=press_y)
                copy_selection(view);
            drag_view=NULL;
        }
        return 1;
    }
    if(button&32) {
        if((button&3)==0 && drag_view==view) {
            if(x!=press_x || y!=press_y) moved=1;
            view_selection_move(view,(int)y-2,(int)x-2);
        }
        return 1;
    }
    if(button==64 || button==65)
        view_scroll(tabs[active_tab]->view,button==64?3:-3);
    else if(button==2 && y>1) {
        view_scroll(tabs[active_tab]->view,-2000);
        if(tabs[active_tab]->fd>=0) clipboard_paste(tabs[active_tab]->fd);
    } else if(button==0 && y>1) {
        drag_view=view;
        press_x=x; press_y=y; moved=0;
        view_selection_start(view,(int)y-2,(int)x-2);
    } else if(button==0 && y==1) {
        drag_view=NULL;
        for(int i=0;i<tab_count;i++) {
            if(x>=(unsigned)tab_left[i] && x<=(unsigned)tab_right[i]) {
                active_tab=i;
                break;
            }
        }
    }
    return 1;
}

static void run_session(Profile p) {
    struct termios original, raw;
    struct winsize size={.ws_row=24,.ws_col=80};
    if(tcgetattr(0,&original)<0) return;
    ioctl(0,TIOCGWINSZ,&size);
    size.ws_row=size.ws_row>2?size.ws_row-2:size.ws_row?1:22;
    size.ws_col=size.ws_col>2?size.ws_col-2:size.ws_col?1:78;
    if(*p.host) open_tab(p,size,&original);
    resized=1;
    raw=original;
    cfmakeraw(&raw);
    tcsetattr(0,TCSANOW,&raw);
    void (*oldhandler)(int)=signal(SIGWINCH,on_resize);
    if(tab_count) { session_keys(1); draw_tab(size); }
    while(tab_count && !quitting) {
        int redraw=0;
        if(resized) {
            struct winsize measured;
            if(ioctl(0,TIOCGWINSZ,&measured)==0 && measured.ws_row>2 && measured.ws_col>2) {
                size=measured;
                size.ws_row-=2;
                size.ws_col-=2;
                for(int i=0;i<tab_count;i++) {
                    if(tabs[i]->fd>=0) ioctl(tabs[i]->fd,TIOCSWINSZ,&size);
                    view_resize(tabs[i]->view,size.ws_row,size.ws_col);
                }
            }
            resized=0;
            redraw=1;
        }
        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(0,&ready);
        int highest=0;
        for(int i=0;i<tab_count;i++) {
            if(tabs[i]->fd<0) continue;
            FD_SET(tabs[i]->fd,&ready);
            if(tabs[i]->fd>highest) highest=tabs[i]->fd;
        }
        struct timeval timeout={0,50000};
        int result=select(highest+1,&ready,NULL,NULL,&timeout);
        if(result<0) { if(errno==EINTR) continue; break; }
        for(int i=tab_count-1;i>=0;i--) {
            SessionTab *tab=tabs[i];
            if(tab->fd>=0 && FD_ISSET(tab->fd,&ready) && receive_tab(tab)) {
                if(i==active_tab || !tab->unread) redraw=1;
                if(i!=active_tab) tab->unread=1;
            }
            if(tab->finished_normally) { close_tab(i); redraw=1; }

        }
        if(!tab_count) break;
        if(FD_ISSET(0,&ready)) {
            if(redraw) draw_tab(size);
            redraw=0;
            char input[32];
            size_t length=read_session_key(input,sizeof input);
            if(!length) break;
            char clicked_ip[16]="";
            if(handle_session_mouse(input,clicked_ip)) {
                if(*clicked_ip && tab_count<TAB_LIMIT) {
                    Profile next=blank();
                    copy(next.host,clicked_ip,sizeof next.host);
                    session_keys(0);
                    tcsetattr(0,TCSANOW,&original);
                    open_tab(next,size,&original);
                    if(quitting) break;
                    tcsetattr(0,TCSANOW,&raw);
                    session_keys(1);
                }
                draw_tab(size);
                continue;
            }
            int alt=-1;
            if(length==2 && input[0]==27) alt=(unsigned char)input[1];
            else if(length>2) alt=decode_modified_key(input,3);
            if(alt=='m') break;
            if(alt=='n' || alt=='p') {
                if(!view_search(tabs[active_tab]->view,NULL,alt=='n'?1:-1)) writebytes("\a",1);
                draw_tab(size);
                continue;
            }
            if(alt=='h' || alt=='l') {
                active_tab=(active_tab+tab_count+(alt=='h'?-1:1))%tab_count;
                draw_tab(size);
                continue;
            }
            if(alt>='1' && alt<='9') {
                int index=alt-'1';
                if(index<tab_count) { active_tab=index; draw_tab(size); }
                continue;
            }
            int control=length>2?decode_modified_key(input,5):-1;
            int keypad_key=length>2?decode_keypad(input):-1;
            unsigned char key=keypad_key>=0?keypad_key:(unsigned char)input[0];
            if(control>='A' && control<='Z') key=control-'A'+1;
            else if(control>='a' && control<='z') key=control-'a'+1;
            int single=length==1 || key!=(unsigned char)input[0];
            if(single && key==24) { quitting=1; break; }
            if(single && key==17) {
                close_tab(active_tab);
                if(tab_count) draw_tab(size);
                continue;
            }
            SessionTab *tab=tabs[active_tab];
            if(alt=='/' || (single && (key==cfg.menu_key || key==cfg.search_key || key==cfg.save_key))) {
                session_keys(0);
                tcsetattr(0,TCSANOW,&original);
                popup_begin(tab->view,tab_header,tab_destination,tab_left[active_tab],tab_right[active_tab]);
                ui_begin();
                Profile next=blank();
                int connect=0, close_current=0, close_all=0, home=0,reconnect=0;
                if(alt=='/') search_history(tab->view);
                else if(key==cfg.search_key) connect=pick_ip(&tab->output,&next);
                else if(key==cfg.save_key) save_profile(tab->profile);
                else {
                    const char *items[]={"Alterar conexão","Abas ›","Sessões salvas",
                                         "Salvar sessão","Configurações","Menu principal","Reconectar"};
                    const char *actions[]={
                        tab_count==TAB_LIMIT?"  Nova aba (limite atingido)":"  Nova aba",
                        "  Trocar aba","  Fechar aba","  Fechar todas as abas"};
                    int count=tab->fd<0?7:6;
                    int choice=choose_expandable("Sessão ativa",items,count,1,actions,4);
                    if(choice>=count) choice=7+(choice-count);
                    switch(choice) {
                    case 0: connect=pick_ip(&tab->output,&next); break;
                    case 6: reconnect=1; break;
                    case 7: if(tab_count<TAB_LIMIT) connect=edit_profile(&next); break;
                    case 8: {
                            const char *names[TAB_LIMIT];
                            char labels[TAB_LIMIT][384];
                            for(int i=0;i<tab_count;i++) {
                                const Profile *profile=&tabs[i]->profile;
                                snprintf(labels[i],sizeof labels[i],"%d%s %s%s%s",i+1,
                                         tabs[i]->unread?"*":"",profile->name,
                                         *profile->name?" — ":"",profile->host);
                                names[i]=labels[i];
                            }
                            int selection=choose("Trocar aba",names,tab_count);
                            if(selection>=0) active_tab=selection;
                        break;
                    }
                    case 9: close_current=1; break;
                    case 10: close_all=confirm_close_all("Fechar todas as abas?"); break;
                    case 2: connect=saved(&next); break;
                    case 3: save_profile(tab->profile); break;
                    case 4: settings(); break;
                    case 5: home=1; break;
                    }
                }
                popup_end();
                if(quitting || home) break;
                if(close_all) { close_all_connections(); break; }
                if(reconnect && tab->fd<0) {
                    if(start_tab_backend(tab,tab->profile,size,&original)) {
                        view_set_fd(tab->view,tab->fd);
                        const char message[]="\r\nReconectando…\r\n";
                        view_feed(tab->view,message,sizeof message-1);
                    } else {
                        const char message[]="\r\nNão foi possível iniciar a reconexão.\r\n";
                        view_feed(tab->view,message,sizeof message-1);
                    }
                }
                if(close_current) close_tab(active_tab);
                else if(connect) open_tab(next,size,&original);
                session_keys(1);
                tcsetattr(0,TCSANOW,&raw);
                resized=1;
                redraw=1;
            } else {
                if(single) { input[0]=key; length=1; }
                view_scroll(tab->view,-2000);
                if(tab->fd>=0) send_to_session(tab->fd,input,length);
                redraw=1;
            }
        }
        if(tab_count && redraw) draw_tab(size);
    }
    session_keys(0);
    tcsetattr(0,TCSANOW,&original);
    signal(SIGWINCH,oldhandler);
}
int main(int argc,char **argv) {
    setlocale(LC_ALL,""); copy(self,argv[0],sizeof self);
    if(argc>1 && !strcmp(argv[1],"--backend")) return kitty_backend_main(argc-1,argv+1);
    if(argc>1 && !strcmp(argv[1],"--version")) { puts("KiTTY CLI native 0.1 — KiTTY/PuTTY 0.76 backend"); return 0; }
    if(argc>1 && !strcmp(argv[1],"--self-test")) {
        if(decode_keypad("\033[57401;129u")!='2' ||
           decode_keypad("\033[57400;129u")!='1' ||
           decode_keypad("\033[57414u")!='\r' ||
           decode_keypad("\033[57409;193u")!='.' ||
           decode_modified_key("\033[106;133u",5)!='j') return 1;
        if(parse_shortcut("Ctrl+J")!=10 || parse_shortcut(" ctrl + j ")!=10 ||
           parse_shortcut("J")!=10 || parse_shortcut("^J")!=10 ||
           parse_shortcut("Ctrl+]")!=29 || parse_shortcut("Ctrl+JJ")!=0) return 1;
        termchar cells[32]; memset(cells,0,sizeof cells); const char *sample="ERROR up Gi1/0/1 Duplex";
        for(size_t i=0;i<strlen(sample);i++) { cells[i].chr=sample[i]; cells[i].attr=ATTR_DEFAULT; }
        kitty_syntax_highlight(cells,strlen(sample));
        if((cells[0].attr&ATTR_FGMASK)!=(OSC4_COLOUR_red_bold<<ATTR_FGSHIFT) ||
           (cells[6].attr&ATTR_FGMASK)!=(OSC4_COLOUR_green<<ATTR_FGSHIFT) ||
           (cells[9].attr&ATTR_FGMASK)!=(OSC4_COLOUR_cyan<<ATTR_FGSHIFT) || cells[17].attr!=ATTR_DEFAULT) return 1;
        for(size_t i=0;i<strlen(sample);i++) cells[i].attr=ATTR_DEFAULT;
        kitty_syntax_highlight_mask(cells,strlen(sample),1u | (1u<<(kitty_syntax_rule_count()-1)));
        if(cells[0].attr!=ATTR_DEFAULT || cells[9].attr!=ATTR_DEFAULT ||
           (cells[6].attr&ATTR_FGMASK)!=(OSC4_COLOUR_green<<ATTR_FGSHIFT)) return 1;
        copy(cfg.ip_patterns,default_ip_patterns,sizeof cfg.ip_patterns);
        if(!allowed_ip("10.2.199.5") || allowed_ip("10.2.42.5") ||
           match_ip_patterns("10.*.256.*",NULL)!=-1) return 1;
        copy(cfg.ip_patterns,"10.23.*.*, 172.16.10.*",sizeof cfg.ip_patterns);
        if(!allowed_ip("10.23.42.5") || allowed_ip("10.24.42.5")) return 1;
        copy(cfg.ip_patterns,default_ip_patterns,sizeof cfg.ip_patterns);
        const char *ports="ten1/1/1/1 twe1/1/1";
        memset(cells,0,sizeof cells);
        for(size_t i=0;i<strlen(ports);i++) { cells[i].chr=ports[i]; cells[i].attr=ATTR_DEFAULT; }
        kitty_syntax_highlight(cells,strlen(ports));
        if((cells[0].attr&ATTR_FGMASK)!=OSC4_COLOUR_cyan ||
           (cells[11].attr&ATTR_FGMASK)!=OSC4_COLOUR_cyan) return 1;
        Output o={0}; const char *ips[]={"10.1.0.1","10.1.199.1","10.1.255.1","10.1.2.1","999.1.0.1"};
        for(int i=0;i<5;i++) { copy(o.ip,ips[i],sizeof o.ip); o.iplen=strlen(o.ip); ip_flush(&o); }
        if(o.nips!=3) return 1;
        puts("OK: regras originais KiTTY e faixas IPv4 0/199/255"); return 0;
    }
    if(argc==2 && !strcmp(argv[1],"--help")) {
        puts("Uso: kty [IPv4] | kty --session NOME\n"
             "Alt+1…9: selecionar aba | Alt+h/l: aba anterior/próxima | Alt+m: menu principal | Alt+/: buscar texto | Alt+n/p: próxima/anterior | Ctrl+Q: fechar aba | Ctrl+X: sair");
        return 0;
    }
    if(!isatty(0)||!isatty(1)) { fputs("Execute kitty-cli em um terminal interativo.\n",stderr); return 1; }
    initconfig();
    Profile initial=blank();
    if(argc==3 && !strcmp(argv[1],"--session")) {
        for(int i=0;i<cfg.count;i++) {
            if(!strcmp(cfg.profiles[i].name,argv[2])) {
                initial=cfg.profiles[i];
                break;
            }
        }
        if(!*initial.host) {
            fputs("Sessão salva não encontrada. Use o nome exato.\n",stderr);
            return 1;
        }
    } else if(argc==2) {
        struct in_addr address;
        if(inet_pton(AF_INET,argv[1],&address)!=1) {
            fputs("Informe um IPv4 válido ou consulte kty --help.\n",stderr);
            return 1;
        }
        copy(initial.host,argv[1],sizeof initial.host);
    } else if(argc!=1) {
        fputs("Argumentos inválidos. Consulte kty --help.\n",stderr);
        return 1;
    }
    configure_tmux_shortcut();
    struct sigaction sa; memset(&sa,0,sizeof sa); sa.sa_handler=stop; sigaction(SIGTERM,&sa,NULL); sigaction(SIGINT,&sa,NULL);
    tcgetattr(0,&application_termios);
    application_owner=getpid();
    writebytes("\033[?1049h",8);
    atexit(application_leave);
    popup_set_pump(pump_menu_sessions);
    if(*initial.host) run_session(initial);
    while(!quitting) { ui_begin(); char query[80]; int a=main_menu(query,sizeof query); notice[0]=0; Profile p=blank(); int connect=0; if(a==0 && edit_profile(&p)) { const char *actions[]={"Conectar","Salvar e conectar","Salvar sem conectar","Cancelar"}; int action=choose("Nova sessão",actions,4); if(action==1 || action==2) save_profile(p); connect=action==0 || action==1; } if(a==HOME_CONNECT_IP) { struct in_addr address; if(inet_pton(AF_INET,query,&address)==1) { copy(p.host,query,sizeof p.host); connect=1; } else copy(notice,"Digite um IPv4 completo válido.",sizeof notice); } if(a==1) connect=saved(&p); if(a==2) settings();
        if(a==HOME_CLOSE_ALL && confirm_close_all("Fechar todas as conexões?"))
            close_all_connections();
        popup_end(); if(a<0||a==3) break; if(connect) run_session(p); else if(a==HOME_RESUME) run_session((Profile){0}); }
    while(tab_count) close_tab(tab_count-1);
    return 0;
}
