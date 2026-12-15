#ifndef KTY_PLATFORM_H
#define KTY_PLATFORM_H

#include <stddef.h>
#include <wchar.h>

typedef struct KtySession KtySession;

typedef struct {
    int rows;
    int cols;
} KtySize;

/* Lifecycle, signals, and terminal I/O */
int plat_is_interactive(void);
void plat_init(void);
void plat_leave(void);
int plat_quitting(void);
void plat_request_quit(void);
int plat_resized(void);
void plat_clear_resized(void);
void plat_mark_resized(void);
void plat_write_stdout(const char *data, size_t len);
KtySize plat_terminal_size(void);

/* Session / shortcut input modes */
void plat_enter_session_mode(void);
void plat_leave_session_mode(void);
void plat_enter_shortcut_mode(void);
void plat_leave_shortcut_mode(void);

/* Config & utilities */
int plat_config_path(char *path, size_t size);
int plat_save_atomic(const char *path, const void *data, size_t len);
size_t plat_config_load(const char *path, void *buf, size_t cap, int *was_legacy_plain);
int plat_config_save(const char *path, const void *data, size_t len);
int plat_parse_ipv4(const char *ip, unsigned char out[4]);
const char *plat_strcasestr(const char *haystack, const char *needle);
int plat_wcswidth(const wchar_t *s, size_t n);

/* Clipboard & tmux */
size_t plat_clipboard_read(char *out, size_t capacity);
int plat_clipboard_write(const char *text, size_t len);
void plat_configure_tmux(int menu_key, char *notice, size_t notice_size);

/* Backend SSH sessions */
KtySession *plat_session_start(const char *self_path, const char *host,
                               const char *port, const char *user,
                               const char *key, const char *password,
                               int rows, int cols);
void plat_session_resize(KtySession *session, int rows, int cols);
void plat_session_write(KtySession *session, const char *data, size_t len);
/* Returns >0 bytes read, 0 if none ready, -1 if closed/EOF. */
int plat_session_read(KtySession *session, char *buf, size_t cap,
                      int *finished_normally);
void plat_session_close(KtySession *session);
/* Waits up to timeout_ms for stdin or any session activity.
 * Returns >0 if something is ready, 0 on timeout, -1 on error/interrupt. */
int plat_session_wait(KtySession **sessions, int count, int timeout_ms,
                      int *stdin_ready);
/* Non-blocking check whether a session has readable data or EOF pending. */
int plat_session_poll_ready(KtySession *session);
/* Reads one key or mouse sequence during session mode. */
size_t plat_read_session_key(char *buf, size_t cap);

#ifdef _WIN32
/* On Windows, read password from private env var when launched with --backend. */
int plat_run_backend(int argc, char **argv, int (*backend_main)(int, char **));
#endif

#endif
