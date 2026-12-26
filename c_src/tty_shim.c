#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

static struct termios g_saved_termios;
static int g_has_saved_termios = 0;
static int g_in_alt_screen = 0;
static int g_atexit_registered = 0;

static volatile sig_atomic_t g_sig_exit = 0;
static volatile sig_atomic_t g_sig_winch = 0;

static void hud_write_all(int fd, const char *buf, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        off += (size_t)n;
    }
}

static void hud_on_exit_sig(int signo) {
    (void)signo;
    g_sig_exit = 1;
}

static void hud_on_winch_sig(int signo) {
    (void)signo;
    g_sig_winch = 1;
}

void hud_tty_restore(void) {
    if (g_in_alt_screen) {
        static const char seq[] = "\x1b[?25h\x1b[?1049l";
        hud_write_all(STDOUT_FILENO, seq, sizeof(seq) - 1);
        g_in_alt_screen = 0;
    }
    if (g_has_saved_termios) {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_saved_termios);
        g_has_saved_termios = 0;
    }
}

static void hud_tty_restore_atexit(void) {
    hud_tty_restore();
}

int32_t hud_tty_enter_raw(void) {
    g_sig_exit = 0;
    g_sig_winch = 0;

    if (!g_atexit_registered) {
        atexit(hud_tty_restore_atexit);
        g_atexit_registered = 1;
    }

    struct sigaction sa_exit;
    sa_exit.sa_handler = hud_on_exit_sig;
    sigemptyset(&sa_exit.sa_mask);
    sa_exit.sa_flags = 0;
    sigaction(SIGINT, &sa_exit, NULL);
    sigaction(SIGTERM, &sa_exit, NULL);

    struct sigaction sa_winch;
    sa_winch.sa_handler = hud_on_winch_sig;
    sigemptyset(&sa_winch.sa_mask);
    sa_winch.sa_flags = 0;
    sigaction(SIGWINCH, &sa_winch, NULL);

    if (isatty(STDIN_FILENO)) {
        if (tcgetattr(STDIN_FILENO, &g_saved_termios) == 0) {
            struct termios raw = g_saved_termios;
            raw.c_lflag &= (tcflag_t)~(ICANON | ECHO | ISIG | IEXTEN);
            raw.c_iflag &= (tcflag_t)~(IXON | ICRNL);
            raw.c_cc[VMIN] = 0;
            raw.c_cc[VTIME] = 0;
            if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == 0) {
                g_has_saved_termios = 1;
            }
        }
    }

    if (isatty(STDOUT_FILENO)) {
        static const char seq[] = "\x1b[?1049h\x1b[?25l";
        hud_write_all(STDOUT_FILENO, seq, sizeof(seq) - 1);
        g_in_alt_screen = 1;
    }

    return g_has_saved_termios ? 0 : 1;
}

int32_t hud_tty_cols(void) {
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) {
        return (int32_t)ws.ws_col;
    }
    if (ioctl(STDIN_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) {
        return (int32_t)ws.ws_col;
    }
    if (ioctl(STDERR_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) {
        return (int32_t)ws.ws_col;
    }
    return 80;
}

int32_t hud_tty_rows(void) {
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_row > 0) {
        return (int32_t)ws.ws_row;
    }
    if (ioctl(STDIN_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_row > 0) {
        return (int32_t)ws.ws_row;
    }
    return 24;
}

int32_t hud_tty_is_stdout_tty(void) {
    return isatty(STDOUT_FILENO) ? 1 : 0;
}

uint32_t hud_tty_get_uid(void) {
    return (uint32_t)getuid();
}

/*
 * Sleeps in kernel poll(2) waiting for stdin input or timeout_ms.
 * Returns:
 *   0       = timeout elapsed (1 Hz tick)
 *   1..255  = ASCII byte read from stdin
 *  -2       = SIGINT / SIGTERM / EOF / hangup (exit cleanly)
 *  -3       = SIGWINCH (terminal resized; redraw)
 */
int32_t hud_tty_poll_key(int32_t timeout_ms) {
    if (g_sig_exit) {
        return -2;
    }
    if (g_sig_winch) {
        g_sig_winch = 0;
        return -3;
    }

    int wait_ms = timeout_ms < 0 ? 0 : timeout_ms;
    struct pollfd pfd;
    pfd.fd = STDIN_FILENO;
    pfd.events = POLLIN;
    pfd.revents = 0;

    int rc = poll(&pfd, 1, wait_ms);
    if (rc < 0) {
        if (errno == EINTR) {
            if (g_sig_exit) {
                return -2;
            }
            if (g_sig_winch) {
                g_sig_winch = 0;
                return -3;
            }
            return 0;
        }
        return -2;
    }
    if (rc == 0) {
        if (g_sig_exit) {
            return -2;
        }
        if (g_sig_winch) {
            g_sig_winch = 0;
            return -3;
        }
        return 0;
    }
    if (pfd.revents & (POLLHUP | POLLERR | POLLNVAL)) {
        return -2;
    }
    if (pfd.revents & POLLIN) {
        unsigned char ch = 0;
        ssize_t n = read(STDIN_FILENO, &ch, 1);
        if (n <= 0) {
            return -2;
        }
        return (int32_t)ch;
    }
    return 0;
}
