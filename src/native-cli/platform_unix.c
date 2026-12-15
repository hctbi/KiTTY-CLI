#define _GNU_SOURCE
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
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

extern int kitty_backend_main(int, char **);

struct KtySession {
    int fd;
    pid_t pid;
};

static volatile sig_atomic_t g_resized;
static volatile sig_atomic_t g_quitting;
static struct termios g_application_termios;
static struct termios g_session_original;
static struct termios g_shortcut_previous;
static pid_t g_application_owner;
static int g_extended_keys_enabled;
static void (*g_old_winch)(int);

static const char extended_keys_on[] = "\033[>1u\033[>4;1m\033[?1002h\033[?1006h";
static const char extended_keys_off[] = "\033[<u\033[>4;0m\033[?1002l\033[?1006l";

static void on_stop(int sig) { (void)sig; g_quitting = 1; }
static void on_resize(int sig) { (void)sig; g_resized = 1; }

int plat_is_interactive(void) {
    return isatty(0) && isatty(1);
}

void plat_write_stdout(const char *data, size_t len) {
    while (len) {
        ssize_t n = write(1, data, len);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        data += n;
        len -= (size_t)n;
    }
}

void plat_leave(void) {
    if (getpid() != g_application_owner) return;
    const char *leave = "\033[0m\033[r\033[?25h\033[?1049l";
    (void)write(1, leave, strlen(leave));
    tcsetattr(0, TCSANOW, &g_application_termios);
}

void plat_init(void) {
    setlocale(LC_ALL, "");
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_stop;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    tcgetattr(0, &g_application_termios);
    g_application_owner = getpid();
    plat_write_stdout("\033[?1049h", 8);
    atexit(plat_leave);
}

int plat_quitting(void) { return g_quitting != 0; }
void plat_request_quit(void) { g_quitting = 1; }
int plat_resized(void) { return g_resized != 0; }
void plat_clear_resized(void) { g_resized = 0; }
void plat_mark_resized(void) { g_resized = 1; }

KtySize plat_terminal_size(void) {
    struct winsize ws = { .ws_row = 24, .ws_col = 80 };
    ioctl(0, TIOCGWINSZ, &ws);
    return (KtySize){ ws.ws_row ? ws.ws_row : 24, ws.ws_col ? ws.ws_col : 80 };
}

static void session_keys(int enabled) {
    if (g_extended_keys_enabled == enabled) return;
    g_extended_keys_enabled = enabled;
    if (enabled) plat_write_stdout(extended_keys_on, sizeof extended_keys_on - 1);
    else plat_write_stdout(extended_keys_off, sizeof extended_keys_off - 1);
}

void plat_enter_session_mode(void) {
    tcgetattr(0, &g_session_original);
    struct termios raw = g_session_original;
    cfmakeraw(&raw);
    tcsetattr(0, TCSANOW, &raw);
    g_old_winch = signal(SIGWINCH, on_resize);
    session_keys(1);
}

void plat_leave_session_mode(void) {
    session_keys(0);
    tcsetattr(0, TCSANOW, &g_session_original);
    if (g_old_winch) {
        signal(SIGWINCH, g_old_winch);
        g_old_winch = NULL;
    }
}

void plat_enter_shortcut_mode(void) {
    tcgetattr(0, &g_shortcut_previous);
    struct termios raw = g_shortcut_previous;
    cfmakeraw(&raw);
    tcsetattr(0, TCSANOW, &raw);
}

void plat_leave_shortcut_mode(void) {
    tcsetattr(0, TCSANOW, &g_shortcut_previous);
}

int plat_config_path(char *path, size_t size) {
    const char *base = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    char dir[1024];
    if (base && base[0] == '/') snprintf(dir, sizeof dir, "%s/kitty-cli", base);
    else snprintf(dir, sizeof dir, "%s/.config/kitty-cli", home ? home : ".");
    char parent[1024];
    snprintf(parent, sizeof parent, "%s", dir);
    char *slash = strrchr(parent, '/');
    if (slash) { *slash = 0; mkdir(parent, 0700); }
    mkdir(dir, 0700);
    snprintf(path, size, "%s/native.dat", dir);
    return 1;
}

int plat_save_atomic(const char *path, const void *data, size_t len) {
    char temp[1200];
    snprintf(temp, sizeof temp, "%s.XXXXXX", path);
    int fd = mkstemp(temp);
    if (fd < 0) return 0;
    FILE *f = fdopen(fd, "wb");
    if (!f) { close(fd); unlink(temp); return 0; }
    int ok = fwrite(data, 1, len, f) == len;
    if (fclose(f)) ok = 0;
    if (!ok || rename(temp, path)) { unlink(temp); return 0; }
    return 1;
}

size_t plat_config_load(const char *path, void *buf, size_t cap, int *was_legacy_plain) {
    if (was_legacy_plain) *was_legacy_plain = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    size_t n = fread(buf, 1, cap, f);
    fclose(f);
    return n;
}

int plat_config_save(const char *path, const void *data, size_t len) {
    return plat_save_atomic(path, data, len);
}

int plat_parse_ipv4(const char *ip, unsigned char out[4]) {
    struct in_addr address;
    if (inet_pton(AF_INET, ip, &address) != 1) return 0;
    if (out) memcpy(out, &address, 4);
    return 1;
}

const char *plat_strcasestr(const char *haystack, const char *needle) {
    return strcasestr(haystack, needle);
}

int plat_wcswidth(const wchar_t *s, size_t n) {
    return wcswidth(s, n);
}

static int capture_command(char *const args[], char *result, size_t size) {
    int descriptors[2];
    if (pipe(descriptors)) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(descriptors[0]); close(descriptors[1]); return -1; }
    if (!pid) {
        dup2(descriptors[1], 1);
        int null = open("/dev/null", O_WRONLY);
        if (null >= 0) { dup2(null, 2); close(null); }
        close(descriptors[0]);
        close(descriptors[1]);
        execvp(args[0], args);
        _exit(127);
    }
    close(descriptors[1]);
    size_t used = 0;
    char buffer[1024];
    ssize_t n;
    while ((n = read(descriptors[0], buffer, sizeof buffer)) != 0) {
        if (n < 0) { if (errno == EINTR) continue; break; }
        for (ssize_t i = 0; i < n && used + 1 < size; i++) result[used++] = buffer[i];
    }
    close(descriptors[0]);
    if (size) result[used] = 0;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

size_t plat_clipboard_read(char *out, size_t capacity) {
    char *wayland[] = { "wl-paste", "--no-newline", NULL };
    char *x11[] = { "xclip", "-selection", "clipboard", "-out", NULL };
    char *windows[] = { "powershell.exe", "-NoProfile", "-NonInteractive", "-Command",
        "[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false); [Console]::Write((Get-Clipboard -Raw))", NULL };
    char *tmux[] = { "tmux", "save-buffer", "-", NULL };
    char **providers[] = {
        getenv("WAYLAND_DISPLAY") ? wayland : NULL,
        getenv("DISPLAY") ? x11 : NULL,
        getenv("WSL_DISTRO_NAME") ? windows : NULL,
        getenv("TMUX") ? tmux : NULL
    };
    for (size_t i = 0; i < sizeof providers / sizeof *providers; i++) {
        if (!providers[i] || capture_command(providers[i], out, capacity) != 0) continue;
        return strlen(out);
    }
    return 0;
}

static int store_clipboard(char *const args[], const char *text, size_t length) {
    FILE *input = tmpfile();
    if (!input) return 0;
    if (fwrite(text, 1, length, input) != length || fflush(input) || fseek(input, 0, SEEK_SET)) {
        fclose(input);
        return 0;
    }
    pid_t pid = fork();
    if (pid == 0) {
        if (dup2(fileno(input), 0) < 0) _exit(127);
        close(fileno(input));
        int null = open("/dev/null", O_WRONLY);
        if (null >= 0) { dup2(null, 1); dup2(null, 2); close(null); }
        execvp(args[0], args);
        _exit(127);
    }
    fclose(input);
    if (pid < 0) return 0;
    int status;
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return 0;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

int plat_clipboard_write(const char *text, size_t len) {
    char *wayland[] = { "wl-copy", NULL };
    char *x11[] = { "xclip", "-selection", "clipboard", "-in", NULL };
    char *tmux[] = { "tmux", "load-buffer", "-w", "-", NULL };
    return (getenv("WAYLAND_DISPLAY") && store_clipboard(wayland, text, len)) ||
           (getenv("DISPLAY") && store_clipboard(x11, text, len)) ||
           (getenv("TMUX") && store_clipboard(tmux, text, len));
}

void plat_configure_tmux(int menu_key, char *notice, size_t notice_size) {
    if (menu_key != 10 || !getenv("TMUX")) return;
    char binding[4096], normalized[4096];
    char *list[] = { "tmux", "list-keys", "-T", "root", "C-j", NULL };
    if (capture_command(list, binding, sizeof binding) != 0) return;
    if (strstr(binding, "#{m/r:^(kty|kitty-cli)$,#{pane_current_command}}")) return;
    size_t used = 0;
    for (size_t i = 0; binding[i] && used + 1 < sizeof normalized; i++) {
        if (isspace((unsigned char)binding[i])) {
            if (used && normalized[used - 1] != ' ') normalized[used++] = ' ';
        } else normalized[used++] = binding[i];
    }
    if (used && normalized[used - 1] == ' ') used--;
    normalized[used] = 0;
    if (strcmp(normalized, "bind-key -T root C-j select-pane -D") &&
        strcmp(normalized, "bind-key -n C-j select-pane -D")) {
        snprintf(notice, notice_size, "tmux captura Ctrl+J; existe outro comando associado a essa tecla.");
        return;
    }
    char *bind[] = { "tmux", "bind-key", "-T", "root", "C-j", "if-shell", "-F",
        "#{m/r:^(kty|kitty-cli)$,#{pane_current_command}}", "send-keys C-j", "select-pane -D", NULL };
    if (capture_command(bind, binding, sizeof binding) != 0)
        snprintf(notice, notice_size, "Não foi possível liberar Ctrl+J no tmux.");
}

KtySession *plat_session_start(const char *self_path, const char *host,
                               const char *port, const char *user,
                               const char *key, const char *password,
                               int rows, int cols) {
    struct winsize ws = { .ws_row = (unsigned short)rows, .ws_col = (unsigned short)cols };
    struct termios child_mode = g_application_termios;
    int master = -1;
    fflush(NULL);
    pid_t pid = forkpty(&master, NULL, &child_mode, &ws);
    if (pid < 0) return NULL;
    if (!pid) {
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        char *args[16];
        int n = 0;
        args[n++] = (char *)self_path;
        args[n++] = "-ssh";
        args[n++] = "-t";
        args[n++] = "-no-antispoof";
        args[n++] = "-P";
        args[n++] = (char *)port;
        if (user && *user) { args[n++] = "-l"; args[n++] = (char *)user; }
        if (key && *key) { args[n++] = "-i"; args[n++] = (char *)key; }
        if (password && *password) { args[n++] = "-pw"; args[n++] = (char *)password; }
        args[n++] = (char *)host;
        args[n] = NULL;
        exit(kitty_backend_main(n, args));
    }
    KtySession *s = calloc(1, sizeof *s);
    if (!s) {
        close(master);
        kill(pid, SIGHUP);
        while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
        return NULL;
    }
    s->fd = master;
    s->pid = pid;
    return s;
}

void plat_session_resize(KtySession *s, int rows, int cols) {
    if (!s || s->fd < 0) return;
    struct winsize ws = { .ws_row = (unsigned short)rows, .ws_col = (unsigned short)cols };
    ioctl(s->fd, TIOCSWINSZ, &ws);
}

void plat_session_write(KtySession *s, const char *data, size_t len) {
    if (!s || s->fd < 0) return;
    while (len) {
        ssize_t sent = write(s->fd, data, len);
        if (sent < 0 && errno == EINTR && !g_quitting) continue;
        if (sent <= 0) break;
        data += sent;
        len -= (size_t)sent;
    }
}

int plat_session_read(KtySession *s, char *buf, size_t cap, int *finished_normally) {
    if (!s || s->fd < 0) return -1;
    ssize_t length = read(s->fd, buf, cap);
    if (length < 0 && (errno == EINTR || errno == EAGAIN)) return 0;
    if (length <= 0) {
        close(s->fd);
        s->fd = -1;
        int status = 0;
        pid_t result = 0;
        if (s->pid > 0) {
            do { result = waitpid(s->pid, &status, 0); } while (result < 0 && errno == EINTR);
            s->pid = 0;
        }
        if (finished_normally)
            *finished_normally = (result > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0);
        return -1;
    }
    return (int)length;
}

void plat_session_close(KtySession *s) {
    if (!s) return;
    if (s->fd >= 0) close(s->fd);
    if (s->pid > 0) {
        kill(s->pid, SIGHUP);
        while (waitpid(s->pid, NULL, 0) < 0 && errno == EINTR) {}
    }
    free(s);
}

int plat_session_wait(KtySession **sessions, int count, int timeout_ms, int *stdin_ready) {
    if (stdin_ready) *stdin_ready = 0;
    fd_set ready;
    FD_ZERO(&ready);
    FD_SET(0, &ready);
    int highest = 0;
    for (int i = 0; i < count; i++) {
        if (!sessions[i] || sessions[i]->fd < 0) continue;
        FD_SET(sessions[i]->fd, &ready);
        if (sessions[i]->fd > highest) highest = sessions[i]->fd;
    }
    struct timeval tv = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
    int r = select(highest + 1, &ready, NULL, NULL, &tv);
    if (r < 0) return errno == EINTR ? 0 : -1;
    if (r > 0 && stdin_ready && FD_ISSET(0, &ready)) *stdin_ready = 1;
    return r;
}

int plat_session_poll_ready(KtySession *s) {
    if (!s || s->fd < 0) return 0;
    struct pollfd p = { .fd = s->fd, .events = POLLIN };
    return poll(&p, 1, 0) > 0 && p.revents != 0;
}

size_t plat_read_session_key(char *input, size_t capacity) {
    size_t length = 0;
    while (length + 1 < capacity) {
        if (length) {
            fd_set ready;
            FD_ZERO(&ready);
            FD_SET(0, &ready);
            struct timeval wait = { 0, 25000 };
            if (select(1, &ready, NULL, NULL, &wait) <= 0) break;
        }
        if (read(0, input + length, 1) != 1) break;
        length++;
        if (input[0] != 27 || (length == 2 && input[1] != '[')) break;
        if (length > 2 && input[length - 1] >= '@' && input[length - 1] <= '~') break;
    }
    input[length] = 0;
    return length;
}
