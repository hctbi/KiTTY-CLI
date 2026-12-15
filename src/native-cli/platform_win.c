#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef NTDDI_VERSION
#define NTDDI_VERSION 0x0A000006
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#include <direct.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <wchar.h>
#include <locale.h>
#include "platform.h"

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
#ifndef DISABLE_NEWLINE_AUTO_WRAP
#define DISABLE_NEWLINE_AUTO_WRAP 0x0008
#endif
#ifndef ENABLE_EXTENDED_FLAGS
#define ENABLE_EXTENDED_FLAGS 0x0080
#endif
#ifndef ENABLE_QUICK_EDIT_MODE
#define ENABLE_QUICK_EDIT_MODE 0x0040
#endif
#ifndef PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE
#define PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE 0x00020016
#endif

struct KtySession {
    HPCON hpc;
    HANDLE hProcess;
    HANDLE hInWrite;
    HANDLE hOutRead;
    HANDLE hThread;
    CRITICAL_SECTION lock;
    char *buf;
    size_t buf_len;
    size_t buf_cap;
    int eof;
    int exit_code;
    int closed;
};

static HANDLE g_stdin;
static HANDLE g_stdout;
static HANDLE g_session_event;
static DWORD g_orig_in_mode;
static DWORD g_orig_out_mode;
static UINT g_orig_in_cp;
static UINT g_orig_out_cp;
static int g_initialized;
static volatile LONG g_quitting;
static volatile LONG g_resized;
static int g_last_rows, g_last_cols;
static DWORD g_prev_mouse_buttons;

/* Queued translated session key/mouse sequence */
static char g_pending_key[64];
static size_t g_pending_key_len;

static BOOL WINAPI console_ctrl_handler(DWORD ctrl_type) {
    switch (ctrl_type) {
    case CTRL_CLOSE_EVENT:
    case CTRL_LOGOFF_EVENT:
    case CTRL_SHUTDOWN_EVENT:
        InterlockedExchange(&g_quitting, 1);
        if (g_session_event) SetEvent(g_session_event);
        return TRUE;
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
        /* Handled as raw key input during sessions/menus. */
        return TRUE;
    default:
        return FALSE;
    }
}

int plat_is_interactive(void) {
    DWORD mode = 0;
    HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE hout = GetStdHandle(STD_OUTPUT_HANDLE);
    return hin != INVALID_HANDLE_VALUE && hout != INVALID_HANDLE_VALUE &&
           GetConsoleMode(hin, &mode) && GetConsoleMode(hout, &mode);
}

void plat_write_stdout(const char *data, size_t len) {
    HANDLE hout = g_stdout ? g_stdout : GetStdHandle(STD_OUTPUT_HANDLE);
    while (len) {
        DWORD written = 0;
        if (!WriteFile(hout, data, (DWORD)(len > 32768 ? 32768 : len), &written, NULL) || !written)
            break;
        data += written;
        len -= written;
    }
}

void plat_leave(void) {
    if (!g_initialized) return;
    g_initialized = 0;
    const char *leave = "\033[0m\033[r\033[?25h\033[?1049l";
    plat_write_stdout(leave, strlen(leave));
    SetConsoleMode(g_stdin, g_orig_in_mode);
    SetConsoleMode(g_stdout, g_orig_out_mode);
    SetConsoleCP(g_orig_in_cp);
    SetConsoleOutputCP(g_orig_out_cp);
    if (g_session_event) { CloseHandle(g_session_event); g_session_event = NULL; }
}

void plat_init(void) {
    setlocale(LC_ALL, ".UTF8");
    g_stdin = GetStdHandle(STD_INPUT_HANDLE);
    g_stdout = GetStdHandle(STD_OUTPUT_HANDLE);
    g_orig_in_cp = GetConsoleCP();
    g_orig_out_cp = GetConsoleOutputCP();
    GetConsoleMode(g_stdin, &g_orig_in_mode);
    GetConsoleMode(g_stdout, &g_orig_out_mode);
    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleMode(g_stdout, g_orig_out_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING | DISABLE_NEWLINE_AUTO_WRAP);
    SetConsoleMode(g_stdin, ENABLE_WINDOW_INPUT | ENABLE_EXTENDED_FLAGS);
    SetConsoleCtrlHandler(console_ctrl_handler, TRUE);
    g_session_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_initialized = 1;
    plat_write_stdout("\033[?1049h", 8);
    atexit(plat_leave);
}

int plat_quitting(void) { return InterlockedCompareExchange(&g_quitting, 0, 0) != 0; }
void plat_request_quit(void) {
    InterlockedExchange(&g_quitting, 1);
    if (g_session_event) SetEvent(g_session_event);
}
int plat_resized(void) {
    KtySize sz = plat_terminal_size();
    if (g_last_rows && (sz.rows != g_last_rows || sz.cols != g_last_cols)) {
        InterlockedExchange(&g_resized, 1);
    }
    return InterlockedCompareExchange(&g_resized, 0, 0) != 0;
}
void plat_clear_resized(void) {
    KtySize sz = plat_terminal_size();
    g_last_rows = sz.rows;
    g_last_cols = sz.cols;
    InterlockedExchange(&g_resized, 0);
}
void plat_mark_resized(void) {
    InterlockedExchange(&g_resized, 1);
    if (g_session_event) SetEvent(g_session_event);
}

KtySize plat_terminal_size(void) {
    CONSOLE_SCREEN_BUFFER_INFO info;
    HANDLE hout = g_stdout ? g_stdout : GetStdHandle(STD_OUTPUT_HANDLE);
    if (GetConsoleScreenBufferInfo(hout, &info)) {
        int cols = info.srWindow.Right - info.srWindow.Left + 1;
        int rows = info.srWindow.Bottom - info.srWindow.Top + 1;
        if (rows > 0 && cols > 0) return (KtySize){ rows, cols };
    }
    return (KtySize){ 24, 80 };
}

void plat_enter_session_mode(void) {
    g_prev_mouse_buttons = 0;
    g_pending_key_len = 0;
    SetConsoleMode(g_stdin, ENABLE_WINDOW_INPUT | ENABLE_MOUSE_INPUT | ENABLE_EXTENDED_FLAGS);
}

void plat_leave_session_mode(void) {
    g_prev_mouse_buttons = 0;
    g_pending_key_len = 0;
    SetConsoleMode(g_stdin, ENABLE_WINDOW_INPUT | ENABLE_EXTENDED_FLAGS);
}

void plat_enter_shortcut_mode(void) {
    SetConsoleMode(g_stdin, ENABLE_WINDOW_INPUT | ENABLE_EXTENDED_FLAGS);
}

void plat_leave_shortcut_mode(void) {
    SetConsoleMode(g_stdin, ENABLE_WINDOW_INPUT | ENABLE_EXTENDED_FLAGS);
}

int plat_config_path(char *path, size_t size) {
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *appdata = getenv("APPDATA");
    const char *profile = getenv("USERPROFILE");
    char dir[1024];
    if (xdg && *xdg) snprintf(dir, sizeof dir, "%s\\kitty-cli", xdg);
    else if (appdata && *appdata) snprintf(dir, sizeof dir, "%s\\kitty-cli", appdata);
    else if (profile && *profile) snprintf(dir, sizeof dir, "%s\\.config\\kitty-cli", profile);
    else snprintf(dir, sizeof dir, ".\\kitty-cli");

    char parent[1024];
    snprintf(parent, sizeof parent, "%s", dir);
    char *sep = strrchr(parent, '\\');
    char *sep2 = strrchr(parent, '/');
    if (sep2 && (!sep || sep2 > sep)) sep = sep2;
    if (sep) { *sep = 0; _mkdir(parent); }
    _mkdir(dir);
    snprintf(path, size, "%s\\native.dat", dir);
    return 1;
}

int plat_save_atomic(const char *path, const void *data, size_t len) {
    char temp[1200];
    snprintf(temp, sizeof temp, "%s.%lu.tmp", path, (unsigned long)GetCurrentProcessId());
    FILE *f = fopen(temp, "wb");
    if (!f) return 0;
    int ok = fwrite(data, 1, len, f) == len;
    if (fclose(f)) ok = 0;
    if (!ok || !MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileA(temp);
        return 0;
    }
    return 1;
}

static const char dpapi_magic[8] = "KTYDPAPI";
static const char dpapi_entropy[] = "KiTTY-CLI-native-dat-v1";

size_t plat_config_load(const char *path, void *buf, size_t cap, int *was_legacy_plain) {
    if (was_legacy_plain) *was_legacy_plain = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return 0; }
    long fsize = ftell(f);
    if (fsize <= 0 || fsize > 4 * 1024 * 1024) { fclose(f); return 0; }
    rewind(f);
    unsigned char *raw = (unsigned char *)malloc((size_t)fsize);
    if (!raw) { fclose(f); return 0; }
    size_t read_n = fread(raw, 1, (size_t)fsize, f);
    fclose(f);
    if (read_n != (size_t)fsize) {
        SecureZeroMemory(raw, (size_t)fsize);
        free(raw);
        return 0;
    }
    if (read_n > sizeof dpapi_magic && memcmp(raw, dpapi_magic, sizeof dpapi_magic) == 0) {
        DATA_BLOB in_blob = { (DWORD)(read_n - sizeof dpapi_magic), raw + sizeof dpapi_magic };
        DATA_BLOB ent_blob = { (DWORD)(sizeof dpapi_entropy - 1), (BYTE *)dpapi_entropy };
        DATA_BLOB out_blob = { 0, NULL };
        size_t out_len = 0;
        if (CryptUnprotectData(&in_blob, NULL, &ent_blob, NULL, NULL,
                               CRYPTPROTECT_UI_FORBIDDEN, &out_blob)) {
            out_len = out_blob.cbData <= cap ? (size_t)out_blob.cbData : cap;
            memcpy(buf, out_blob.pbData, out_len);
            SecureZeroMemory(out_blob.pbData, out_blob.cbData);
            LocalFree(out_blob.pbData);
        }
        SecureZeroMemory(raw, read_n);
        free(raw);
        return out_len;
    }
    /* Legacy unencrypted native.dat: load transparently and flag for re-encryption. */
    size_t copy_n = read_n <= cap ? read_n : cap;
    memcpy(buf, raw, copy_n);
    SecureZeroMemory(raw, read_n);
    free(raw);
    if (was_legacy_plain) *was_legacy_plain = 1;
    return copy_n;
}

int plat_config_save(const char *path, const void *data, size_t len) {
    DATA_BLOB in_blob = { (DWORD)len, (BYTE *)data };
    DATA_BLOB ent_blob = { (DWORD)(sizeof dpapi_entropy - 1), (BYTE *)dpapi_entropy };
    DATA_BLOB out_blob = { 0, NULL };
    if (!CryptProtectData(&in_blob, L"KiTTY CLI Config", &ent_blob, NULL, NULL,
                          CRYPTPROTECT_UI_FORBIDDEN, &out_blob))
        return 0;
    size_t total = sizeof dpapi_magic + (size_t)out_blob.cbData;
    unsigned char *wrapped = (unsigned char *)malloc(total);
    if (!wrapped) {
        LocalFree(out_blob.pbData);
        return 0;
    }
    memcpy(wrapped, dpapi_magic, sizeof dpapi_magic);
    memcpy(wrapped + sizeof dpapi_magic, out_blob.pbData, out_blob.cbData);
    LocalFree(out_blob.pbData);
    int ok = plat_save_atomic(path, wrapped, total);
    free(wrapped);
    return ok;
}

int plat_parse_ipv4(const char *ip, unsigned char out[4]) {
    if (!ip || !*ip) return 0;
    unsigned char octets[4];
    const char *p = ip;
    for (int i = 0; i < 4; i++) {
        if (*p < '0' || *p > '9') return 0;
        if (*p == '0' && p[1] >= '0' && p[1] <= '9') return 0;
        int val = 0, digits = 0;
        while (*p >= '0' && *p <= '9') {
            if (++digits > 3) return 0;
            val = val * 10 + (*p++ - '0');
        }
        if (val > 255) return 0;
        octets[i] = (unsigned char)val;
        if (i < 3) {
            if (*p != '.') return 0;
            p++;
        }
    }
    if (*p != 0) return 0;
    if (out) memcpy(out, octets, 4);
    return 1;
}

const char *plat_strcasestr(const char *haystack, const char *needle) {
    if (!*needle) return haystack;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i]))
            i++;
        if (i == nlen) return p;
    }
    return NULL;
}

int plat_wcswidth(const wchar_t *s, size_t n) {
    int width = 0;
    for (size_t i = 0; i < n && s[i]; i++) {
        wchar_t c = s[i];
        if (c < 32 || c == 127) continue;
        /* Combining marks have zero width; CJK/wide glyphs have width 2. */
        if ((c >= 0x0300 && c <= 0x036F) || (c >= 0xFE20 && c <= 0xFE2F)) continue;
        if ((c >= 0x1100 && c <= 0x115F) || (c >= 0x2E80 && c <= 0xA4CF) ||
            (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0xF900 && c <= 0xFAFF) ||
            (c >= 0xFE10 && c <= 0xFE6F) || (c >= 0xFF00 && c <= 0xFF60))
            width += 2;
        else width += 1;
    }
    return width;
}

size_t plat_clipboard_read(char *out, size_t capacity) {
    if (!out || capacity < 2) return 0;
    out[0] = 0;
    if (!OpenClipboard(NULL)) return 0;
    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    size_t result = 0;
    if (hData) {
        const wchar_t *wtext = (const wchar_t *)GlobalLock(hData);
        if (wtext) {
            int n = WideCharToMultiByte(CP_UTF8, 0, wtext, -1, out, (int)capacity, NULL, NULL);
            if (n > 0) result = (size_t)(n - 1);
            else {
                out[0] = 0;
                result = 0;
            }
            GlobalUnlock(hData);
        }
    }
    CloseClipboard();
    return result;
}

int plat_clipboard_write(const char *text, size_t len) {
    if (!text || !len) return 0;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, text, (int)len, NULL, 0);
    if (wlen <= 0) return 0;
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, (size_t)(wlen + 1) * sizeof(wchar_t));
    if (!hMem) return 0;
    wchar_t *wbuf = (wchar_t *)GlobalLock(hMem);
    if (!wbuf) { GlobalFree(hMem); return 0; }
    MultiByteToWideChar(CP_UTF8, 0, text, (int)len, wbuf, wlen);
    wbuf[wlen] = 0;
    GlobalUnlock(hMem);
    if (!OpenClipboard(NULL)) { GlobalFree(hMem); return 0; }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, hMem)) {
        CloseClipboard();
        GlobalFree(hMem);
        return 0;
    }
    CloseClipboard();
    return 1;
}

void plat_configure_tmux(int menu_key, char *notice, size_t notice_size) {
    (void)menu_key;
    (void)notice;
    (void)notice_size;
}

static DWORD WINAPI session_reader_thread(LPVOID param) {
    KtySession *s = (KtySession *)param;
    char tmp[4096];
    for (;;) {
        DWORD n = 0;
        BOOL ok = ReadFile(s->hOutRead, tmp, sizeof tmp, &n, NULL);
        if (!ok || n == 0) break;
        EnterCriticalSection(&s->lock);
        if (s->buf_len + n > s->buf_cap) {
            size_t new_cap = s->buf_cap ? s->buf_cap * 2 : 16384;
            while (new_cap < s->buf_len + n) new_cap *= 2;
            char *nb = (char *)realloc(s->buf, new_cap);
            if (nb) {
                s->buf = nb;
                s->buf_cap = new_cap;
            }
        }
        if (s->buf_len + n <= s->buf_cap) {
            memcpy(s->buf + s->buf_len, tmp, n);
            s->buf_len += n;
        }
        LeaveCriticalSection(&s->lock);
        if (g_session_event) SetEvent(g_session_event);
    }
    DWORD code = 1;
    if (s->hProcess) {
        WaitForSingleObject(s->hProcess, 2000);
        GetExitCodeProcess(s->hProcess, &code);
    }
    EnterCriticalSection(&s->lock);
    s->eof = 1;
    s->exit_code = (int)code;
    LeaveCriticalSection(&s->lock);
    if (g_session_event) SetEvent(g_session_event);
    return 0;
}

static void append_quoted_arg(wchar_t *dst, size_t cap, size_t *pos, const char *utf8) {
    if (*pos > 0 && *pos + 1 < cap) dst[(*pos)++] = L' ';
    wchar_t wtmp[1024];
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wtmp, 1024);
    if (n <= 0) return;
    if (*pos + 1 < cap) dst[(*pos)++] = L'"';
    for (int i = 0; wtmp[i] && *pos + 2 < cap; i++) {
        if (wtmp[i] == L'"') dst[(*pos)++] = L'\\';
        dst[(*pos)++] = wtmp[i];
    }
    if (*pos + 1 < cap) dst[(*pos)++] = L'"';
    dst[*pos] = 0;
}

static wchar_t *build_env_with_password(const char *password) {
    if (!password || !*password) return NULL;
    wchar_t *orig = GetEnvironmentStringsW();
    if (!orig) return NULL;
    size_t orig_len = 0;
    while (orig[orig_len] || orig[orig_len + 1]) orig_len++;
    orig_len += 1; /* include first terminating null */

    wchar_t wpw[512];
    int pw_len = MultiByteToWideChar(CP_UTF8, 0, password, -1, wpw, 512);
    if (pw_len <= 0) { FreeEnvironmentStringsW(orig); return NULL; }
    const wchar_t *prefix = L"KITTY_CLI_PW=";
    size_t prefix_len = wcslen(prefix);
    size_t total = orig_len + prefix_len + (size_t)pw_len + 2;
    wchar_t *block = (wchar_t *)calloc(total, sizeof(wchar_t));
    if (!block) { FreeEnvironmentStringsW(orig); return NULL; }

    /* Copy existing env entries, skipping any previous KITTY_CLI_PW= */
    size_t out = 0;
    const wchar_t *p = orig;
    while (*p) {
        size_t elen = wcslen(p);
        if (_wcsnicmp(p, prefix, prefix_len) != 0) {
            memcpy(block + out, p, (elen + 1) * sizeof(wchar_t));
            out += elen + 1;
        }
        p += elen + 1;
    }
    memcpy(block + out, prefix, prefix_len * sizeof(wchar_t));
    out += prefix_len;
    memcpy(block + out, wpw, (size_t)pw_len * sizeof(wchar_t));
    out += (size_t)pw_len;
    block[out] = 0;
    SecureZeroMemory(wpw, sizeof wpw);
    FreeEnvironmentStringsW(orig);
    return block;
}

KtySession *plat_session_start(const char *self_path, const char *host,
                               const char *port, const char *user,
                               const char *key, const char *password,
                               int rows, int cols) {
    (void)self_path;
    wchar_t exe_path[MAX_PATH];
    if (!GetModuleFileNameW(NULL, exe_path, MAX_PATH)) return NULL;

    HANDLE hInRead = NULL, hInWrite = NULL;
    HANDLE hOutRead = NULL, hOutWrite = NULL;
    if (!CreatePipe(&hInRead, &hInWrite, NULL, 0)) return NULL;
    if (!CreatePipe(&hOutRead, &hOutWrite, NULL, 0)) {
        CloseHandle(hInRead); CloseHandle(hInWrite);
        return NULL;
    }

    COORD size = { (SHORT)(cols > 0 ? cols : 80), (SHORT)(rows > 0 ? rows : 24) };
    HPCON hpc = NULL;
    HRESULT hr = CreatePseudoConsole(size, hInRead, hOutWrite, 0, &hpc);
    if (FAILED(hr)) {
        CloseHandle(hInRead); CloseHandle(hInWrite);
        CloseHandle(hOutRead); CloseHandle(hOutWrite);
        return NULL;
    }

    SIZE_T attr_size = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &attr_size);
    LPPROC_THREAD_ATTRIBUTE_LIST attr_list = (LPPROC_THREAD_ATTRIBUTE_LIST)malloc(attr_size);
    if (!attr_list || !InitializeProcThreadAttributeList(attr_list, 1, 0, &attr_size) ||
        !UpdateProcThreadAttribute(attr_list, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                                   hpc, sizeof(hpc), NULL, NULL)) {
        free(attr_list);
        ClosePseudoConsole(hpc);
        CloseHandle(hInRead); CloseHandle(hInWrite);
        CloseHandle(hOutRead); CloseHandle(hOutWrite);
        return NULL;
    }

    wchar_t cmd[4096];
    size_t pos = 0;
    cmd[0] = 0;
    /* Quote exe_path */
    pos += (size_t)swprintf(cmd, 4096, L"\"%ls\"", exe_path);
    append_quoted_arg(cmd, 4096, &pos, "--backend");
    append_quoted_arg(cmd, 4096, &pos, "-ssh");
    append_quoted_arg(cmd, 4096, &pos, "-t");
    append_quoted_arg(cmd, 4096, &pos, "-no-antispoof");
    append_quoted_arg(cmd, 4096, &pos, "-P");
    append_quoted_arg(cmd, 4096, &pos, port && *port ? port : "22");
    if (user && *user) {
        append_quoted_arg(cmd, 4096, &pos, "-l");
        append_quoted_arg(cmd, 4096, &pos, user);
    }
    if (key && *key) {
        append_quoted_arg(cmd, 4096, &pos, "-i");
        append_quoted_arg(cmd, 4096, &pos, key);
    }
    append_quoted_arg(cmd, 4096, &pos, host);

    STARTUPINFOEXW si;
    memset(&si, 0, sizeof si);
    si.StartupInfo.cb = sizeof si;
    si.lpAttributeList = attr_list;

    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof pi);

    wchar_t *env_block = build_env_with_password(password);
    DWORD flags = EXTENDED_STARTUPINFO_PRESENT | (env_block ? CREATE_UNICODE_ENVIRONMENT : 0);
    BOOL ok = CreateProcessW(exe_path, cmd, NULL, NULL, FALSE, flags, env_block, NULL,
                             &si.StartupInfo, &pi);
    if (env_block) {
        SecureZeroMemory(env_block, 1024);
        free(env_block);
    }
    DeleteProcThreadAttributeList(attr_list);
    free(attr_list);
    /* ConPTY owns its ends now; closing them here lets ReadFile see EOF on exit. */
    CloseHandle(hInRead);
    CloseHandle(hOutWrite);

    if (!ok) {
        ClosePseudoConsole(hpc);
        CloseHandle(hInWrite);
        CloseHandle(hOutRead);
        return NULL;
    }
    CloseHandle(pi.hThread);

    KtySession *s = (KtySession *)calloc(1, sizeof *s);
    if (!s) {
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hProcess);
        ClosePseudoConsole(hpc);
        CloseHandle(hInWrite);
        CloseHandle(hOutRead);
        return NULL;
    }
    s->hpc = hpc;
    s->hProcess = pi.hProcess;
    s->hInWrite = hInWrite;
    s->hOutRead = hOutRead;
    InitializeCriticalSection(&s->lock);
    s->hThread = CreateThread(NULL, 0, session_reader_thread, s, 0, NULL);
    return s;
}

void plat_session_resize(KtySession *s, int rows, int cols) {
    if (!s || !s->hpc || s->closed) return;
    COORD size = { (SHORT)(cols > 0 ? cols : 80), (SHORT)(rows > 0 ? rows : 24) };
    ResizePseudoConsole(s->hpc, size);
}

void plat_session_write(KtySession *s, const char *data, size_t len) {
    if (!s || !s->hInWrite || s->closed) return;
    while (len) {
        DWORD written = 0;
        if (!WriteFile(s->hInWrite, data, (DWORD)(len > 4096 ? 4096 : len), &written, NULL) || !written)
            break;
        data += written;
        len -= written;
    }
}

int plat_session_read(KtySession *s, char *buf, size_t cap, int *finished_normally) {
    if (!s || s->closed) return -1;
    EnterCriticalSection(&s->lock);
    if (s->buf_len > 0) {
        size_t take = s->buf_len < cap ? s->buf_len : cap;
        memcpy(buf, s->buf, take);
        if (take < s->buf_len) memmove(s->buf, s->buf + take, s->buf_len - take);
        s->buf_len -= take;
        LeaveCriticalSection(&s->lock);
        return (int)take;
    }
    int is_eof = s->eof;
    int code = s->exit_code;
    LeaveCriticalSection(&s->lock);
    if (is_eof) {
        if (finished_normally) *finished_normally = (code == 0);
        return -1;
    }
    return 0;
}

void plat_session_close(KtySession *s) {
    if (!s) return;
    s->closed = 1;
    if (s->hpc) { ClosePseudoConsole(s->hpc); s->hpc = NULL; }
    if (s->hInWrite) { CloseHandle(s->hInWrite); s->hInWrite = NULL; }
    if (s->hProcess) {
        if (WaitForSingleObject(s->hProcess, 300) == WAIT_TIMEOUT)
            TerminateProcess(s->hProcess, 1);
    }
    if (s->hThread) {
        WaitForSingleObject(s->hThread, 1000);
        CloseHandle(s->hThread);
        s->hThread = NULL;
    }
    if (s->hOutRead) { CloseHandle(s->hOutRead); s->hOutRead = NULL; }
    if (s->hProcess) { CloseHandle(s->hProcess); s->hProcess = NULL; }
    DeleteCriticalSection(&s->lock);
    free(s->buf);
    free(s);
}

int plat_session_poll_ready(KtySession *s) {
    if (!s || s->closed) return 0;
    EnterCriticalSection(&s->lock);
    int ready = (s->buf_len > 0 || s->eof);
    LeaveCriticalSection(&s->lock);
    return ready;
}

/* Translate a Win32 INPUT_RECORD into VT100/SGR-mouse bytes matching Unix main.c */
static size_t translate_console_event(const INPUT_RECORD *rec, char *out, size_t cap) {
    if (rec->EventType == WINDOW_BUFFER_SIZE_EVENT) {
        plat_mark_resized();
        return 0;
    }
    if (rec->EventType == MOUSE_EVENT) {
        const MOUSE_EVENT_RECORD *m = &rec->Event.MouseEvent;
        unsigned x = (unsigned)(m->dwMousePosition.X + 1);
        unsigned y = (unsigned)(m->dwMousePosition.Y + 1);
        if (m->dwEventFlags == MOUSE_WHEELED) {
            short delta = (short)HIWORD(m->dwButtonState);
            int btn = delta > 0 ? 64 : 65;
            return (size_t)snprintf(out, cap, "\033[<%d;%u;%uM", btn, x, y);
        }
        DWORD buttons = m->dwButtonState;
        DWORD prev = g_prev_mouse_buttons;
        g_prev_mouse_buttons = buttons;
        if (m->dwEventFlags == MOUSE_MOVED) {
            if (buttons & FROM_LEFT_1ST_BUTTON_PRESSED)
                return (size_t)snprintf(out, cap, "\033[<32;%u;%uM", x, y);
            return 0;
        }
        if ((buttons & FROM_LEFT_1ST_BUTTON_PRESSED) && !(prev & FROM_LEFT_1ST_BUTTON_PRESSED))
            return (size_t)snprintf(out, cap, "\033[<0;%u;%uM", x, y);
        if (!(buttons & FROM_LEFT_1ST_BUTTON_PRESSED) && (prev & FROM_LEFT_1ST_BUTTON_PRESSED))
            return (size_t)snprintf(out, cap, "\033[<0;%u;%um", x, y);
        if ((buttons & RIGHTMOST_BUTTON_PRESSED) && !(prev & RIGHTMOST_BUTTON_PRESSED))
            return (size_t)snprintf(out, cap, "\033[<2;%u;%uM", x, y);
        return 0;
    }
    if (rec->EventType != KEY_EVENT || !rec->Event.KeyEvent.bKeyDown) return 0;

    const KEY_EVENT_RECORD *k = &rec->Event.KeyEvent;
    WORD vk = k->wVirtualKeyCode;
    DWORD st = k->dwControlKeyState;
    int ctrl = (st & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
    int alt = (st & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) != 0;
    int shift = (st & SHIFT_PRESSED) != 0;
    wchar_t wc = k->uChar.UnicodeChar;

    /* AltGr on international keyboards sets RIGHT_ALT + LEFT_CTRL simultaneously. */
    if ((st & RIGHT_ALT_PRESSED) && (st & LEFT_CTRL_PRESSED) && wc >= 32) {
        ctrl = 0;
        alt = 0;
    }

    /* Special navigation and function keys */
    const char *seq = NULL;
    switch (vk) {
    case VK_UP:     seq = "\033[A"; break;
    case VK_DOWN:   seq = "\033[B"; break;
    case VK_RIGHT:  seq = "\033[C"; break;
    case VK_LEFT:   seq = "\033[D"; break;
    case VK_HOME:   seq = "\033[H"; break;
    case VK_END:    seq = "\033[F"; break;
    case VK_PRIOR:  seq = "\033[5~"; break;
    case VK_NEXT:   seq = "\033[6~"; break;
    case VK_INSERT: seq = "\033[2~"; break;
    case VK_DELETE: seq = "\033[3~"; break;
    case VK_F1:     seq = "\033OP"; break;
    case VK_F2:     seq = "\033OQ"; break;
    case VK_F3:     seq = "\033OR"; break;
    case VK_F4:     seq = "\033OS"; break;
    case VK_F5:     seq = "\033[15~"; break;
    case VK_F6:     seq = "\033[17~"; break;
    case VK_F7:     seq = "\033[18~"; break;
    case VK_F8:     seq = "\033[19~"; break;
    case VK_F9:     seq = "\033[20~"; break;
    case VK_F10:    seq = "\033[21~"; break;
    case VK_F11:    seq = "\033[23~"; break;
    case VK_F12:    seq = "\033[24~"; break;
    case VK_TAB:    seq = shift ? "\033[Z" : "\t"; break;
    case VK_BACK:   seq = "\x7f"; break;
    case VK_RETURN: seq = "\r"; break;
    case VK_ESCAPE: seq = "\033"; break;
    default: break;
    }
    if (seq) {
        size_t n = strlen(seq);
        if (n < cap) { memcpy(out, seq, n + 1); return n; }
        return 0;
    }

    /* Alt + key (used for Alt+1..9, Alt+h/l, Alt+m, Alt+/, Alt+n/p) */
    if (alt && !ctrl) {
        char ch = 0;
        if (wc >= 32 && wc < 127) ch = (char)tolower((int)wc);
        else if (vk >= '0' && vk <= '9') ch = (char)vk;
        else if (vk >= 'A' && vk <= 'Z') ch = (char)('a' + (vk - 'A'));
        else if (vk == VK_OEM_2 || vk == VK_DIVIDE) ch = '/';
        if (ch && cap >= 3) {
            out[0] = 27;
            out[1] = ch;
            out[2] = 0;
            return 2;
        }
        return 0;
    }

    /* Ctrl + A..Z or Ctrl+] */
    if (ctrl && !alt) {
        if (vk >= 'A' && vk <= 'Z') {
            out[0] = (char)(vk - 'A' + 1);
            out[1] = 0;
            return 1;
        }
        if (vk == VK_OEM_6 || wc == 29) {
            out[0] = 29;
            out[1] = 0;
            return 1;
        }
        if (wc > 0 && wc < 32) {
            out[0] = (char)wc;
            out[1] = 0;
            return 1;
        }
        return 0;
    }

    /* Printable Unicode character -> UTF-8 */
    if (wc >= 32 || wc == '\t' || wc == '\r' || wc == '\n') {
        int n = WideCharToMultiByte(CP_UTF8, 0, &wc, 1, out, (int)(cap - 1), NULL, NULL);
        if (n > 0) { out[n] = 0; return (size_t)n; }
    }
    return 0;
}

static int drain_console_for_session_event(void) {
    if (g_pending_key_len > 0) return 1;
    DWORD avail = 0;
    while (GetNumberOfConsoleInputEvents(g_stdin, &avail) && avail > 0) {
        INPUT_RECORD rec;
        DWORD read_n = 0;
        if (!ReadConsoleInputW(g_stdin, &rec, 1, &read_n) || !read_n) break;
        size_t n = translate_console_event(&rec, g_pending_key, sizeof g_pending_key);
        if (n > 0) {
            g_pending_key_len = n;
            return 1;
        }
    }
    return 0;
}

int plat_session_wait(KtySession **sessions, int count, int timeout_ms, int *stdin_ready) {
    if (stdin_ready) *stdin_ready = 0;
    if (plat_quitting() || plat_resized()) return 0;

    for (int i = 0; i < count; i++) {
        if (plat_session_poll_ready(sessions[i])) return 1;
    }
    if (drain_console_for_session_event()) {
        if (stdin_ready) *stdin_ready = 1;
        return 1;
    }

    HANDLE handles[2] = { g_stdin, g_session_event };
    DWORD r = WaitForMultipleObjects(2, handles, FALSE, (DWORD)timeout_ms);
    if (r == WAIT_TIMEOUT) return 0;
    if (r == WAIT_OBJECT_0) {
        if (drain_console_for_session_event()) {
            if (stdin_ready) *stdin_ready = 1;
            return 1;
        }
        return 0;
    }
    if (r == WAIT_OBJECT_0 + 1) return 1;
    return 0;
}

size_t plat_read_session_key(char *buf, size_t cap) {
    if (g_pending_key_len > 0) {
        size_t n = g_pending_key_len < cap - 1 ? g_pending_key_len : cap - 1;
        memcpy(buf, g_pending_key, n);
        buf[n] = 0;
        g_pending_key_len = 0;
        return n;
    }
    if (drain_console_for_session_event()) {
        size_t n = g_pending_key_len < cap - 1 ? g_pending_key_len : cap - 1;
        memcpy(buf, g_pending_key, n);
        buf[n] = 0;
        g_pending_key_len = 0;
        return n;
    }
    return 0;
}

int plat_run_backend(int argc, char **argv, int (*backend_main)(int, char **)) {
    char pw[256] = {0};
    DWORD pw_len = GetEnvironmentVariableA("KITTY_CLI_PW", pw, sizeof pw);
    if (pw_len > 0 && pw_len < sizeof pw) {
        SetEnvironmentVariableA("KITTY_CLI_PW", NULL);
        char **args = (char **)calloc((size_t)argc + 3, sizeof(char *));
        if (!args) {
            SecureZeroMemory(pw, sizeof pw);
            return 1;
        }
        int n = 0;
        args[n++] = argv[0];
        args[n++] = "-pw";
        args[n++] = pw;
        for (int i = 1; i < argc; i++) args[n++] = argv[i];
        args[n] = NULL;
        int rc = backend_main(n, args);
        SecureZeroMemory(pw, sizeof pw);
        free(args);
        return rc;
    }
    return backend_main(argc, argv);
}
