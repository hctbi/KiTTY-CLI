/* Only linked by test_sessions.sh: no networking or production behavior. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <termios.h>
#include <sys/select.h>
#include <errno.h>
int kitty_backend_main(int argc, char **argv) {
    const char *host=argv[argc-1], *password="", *user="";
    for(int i=1;i+1<argc;i++) {
        if(!strcmp(argv[i],"-pw")) password=argv[++i];
        else if(!strcmp(argv[i],"-l")) user=argv[++i];
    }
    int direct=0;
    for(int i=1;i<argc;i++) if(!strcmp(argv[i],"-no-antispoof")) direct=1;
    if(!direct) return 2;
    struct termios raw;
    tcgetattr(0,&raw); cfmakeraw(&raw); tcsetattr(0,TCSANOW,&raw);
    printf("\r\nBACKEND:%s USER:%s AUTH:%s\r\n10.1.199.42 up\r\n",host,user,!strcmp(password,"senha-de-teste")?"yes":"no");
    printf("START:direct\r\n");
    fflush(stdout);
    printf("\0337\033[1;1HBACKGROUND_SSH_VISIBLE\0338"); fflush(stdout);
    char c; int tick=0, paste=0, burst=0;
    while(1) {
        fd_set fds; FD_ZERO(&fds); FD_SET(0,&fds); struct timeval timeout={0,400000};
        int ready=select(1,&fds,NULL,NULL,&timeout);
        if(ready==0 && burst && !--burst) {
            for(int i=0;i<2500;i++) puts("\rBACKGROUND_BURST_________________________");
            fflush(stdout);
            const char *directory=getenv("XDG_CONFIG_HOME");
            if(directory) {
                char path[1024];
                snprintf(path,sizeof path,"%s/burst-complete",directory);
                FILE *completed=fopen(path,"w");
                if(completed) fclose(completed);
            }
        }
        if(ready==0) { printf("\0337\033[1;32HREMOTE_TICK:%d\0338",++tick); fflush(stdout); continue; }
        if(ready<0 && errno==EINTR) continue;
        if(ready<0 || read(0,&c,1)!=1) break;
        if(paste) {
            static const char sample[]="um\rdois\r";
            if(c!=sample[paste-1]) break;
            if(++paste==(int)sizeof sample) { puts("\rPASTE_OK\r"); fflush(stdout); paste=0; }
            continue;
        }
        if(c=='v') { burst=3; continue; }
        if(c=='d') { puts("\rBEFORE_DISCONNECT\r"); fflush(stdout); return 2; }
        if(c=='p') { paste=1; continue; }
        if(c=='s') {
            for(int i=0;i<45;i++) printf("\r\nHISTORY_LINE_%02d",i);
            fflush(stdout);
        }
        if(c=='a') { printf("\033[?1049h\033[H\033[2JREMOTE_ALTERNATE"); fflush(stdout); }
        if(c=='b') { printf("\033[?1049l"); fflush(stdout); }
        if(c=='\n'||c=='\r') break;
    }
    return 0;
}
