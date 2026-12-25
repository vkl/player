#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdarg.h>
#include <pthread.h> 
#include <unistd.h>
#include <termios.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "cli.h"
#include "avahi.h"
#include "ssdp.h"

#define HELP "Select DLNA: d, Conn dev: c, Disconn dev: x, Play/Pause: p " \
    "Status: m, Quit:q"

#define KEY_UP   0x41
#define KEY_DOWN 0x42
#define KEY_ESC  0x1B

extern int efd;

static int height;
static int log_height;
static int log_row;
static int width;
static char **log_buffer;
static struct Info info;
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;

static int add_log(const char *format, va_list args);
static void print_help();
static void select_dlna_device();
static void select_chromedevice();
static void clear_interactive();
static void update_status(const char *status);

void
print_log(const char *format, ...)
{
    va_list args;
    va_start(args, format);

    pthread_mutex_lock(&log_mutex);
    if (log_buffer == NULL || log_height <= 0 || width <= 1) {
        vfprintf(stderr, format, args);
        pthread_mutex_unlock(&log_mutex);
        va_end(args);
        return;
    }

    int pos = add_log(format, args);
    if (pos < 0) {
        vfprintf(stderr, format, args);
        pthread_mutex_unlock(&log_mutex);
        va_end(args);
        return;
    }
    for (int i = 0; i < log_height; i++) {
        printf("\e[%d;1H\e[2K%s", log_row + i,
            log_buffer[pos]);
        pos = (pos - 1) < 0 ? (log_height - 1) : (pos - 1);
    }
    fflush(stdout);
    pthread_mutex_unlock(&log_mutex);
    va_end(args);
}

static int
add_log(const char *format, va_list args)
{
    static int idx = 0;
    time_t now = time(NULL);
    struct tm local_time;
    if (now == (time_t)-1 || localtime_r(&now, &local_time) == NULL) {
        return -1;
    }
    if (width <= 1) {
        return -1;
    }
    if (log_buffer == NULL || log_height <= 0 || log_buffer[idx] == NULL) {
        return -1;
    }
    size_t prefix_length = strftime(log_buffer[idx], (size_t)width,
        "[%Y-%m-%d %H:%M:%S] ", &local_time);
    if (prefix_length == 0) {
        return -1;
    }
    vsnprintf(log_buffer[idx] + prefix_length,
        (size_t)width - prefix_length, format, args);
    int ret = idx;
    idx = (idx + 1) % log_height;
    return ret;
}

void *
interactive(void *arg)
{
    uint64_t signal = 0;
    int i;
    struct termios old_termios_p;
    struct termios new_termios_p;
    struct winsize ws;
    char **new_log_buffer = NULL;
    char **old_log_buffer;
    int new_log_height = 0;
    int old_log_height;
    char key = '\0';

    info.n_chdev = 0;
    info.n_dldev = 0;
    info.sel_chdev = -1;
    info.chromecast_device = NULL;
    info.dlna_device = NULL;

    tcgetattr(STDIN_FILENO, &old_termios_p);
    new_termios_p = old_termios_p;
    cfmakeraw(&new_termios_p);
    tcsetattr(STDIN_FILENO, TCSANOW, &new_termios_p);
    /* hide cursor, clear screen */
    printf("\e[?25l\e[2J\e[H");
    fflush(stdout);

    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == -1) {
        error("ioctl\n\r");
        goto done;
    }

    int new_height = ws.ws_row;
    int new_width = ws.ws_col;
    new_log_height = (new_height < 4) ? 4 : (int)(new_height * 0.25);
    int new_log_row = (new_height < 4) ? 0 : (new_height - new_log_height);
    new_log_buffer = calloc((size_t)new_log_height, sizeof(char *));
    if (new_log_buffer == NULL) {
        error("memory error\n\r");
        goto done;
    }
    for (i = 0; i < new_log_height; i++) {
        new_log_buffer[i] = calloc((size_t)new_width, sizeof(char));
        if (new_log_buffer[i] == NULL) {
            error("memory error\n\r");
            goto done;
        }
    }

    pthread_mutex_lock(&log_mutex);
    height = new_height;
    width = new_width;
    log_height = new_log_height;
    log_row = new_log_row;
    log_buffer = new_log_buffer;
    pthread_mutex_unlock(&log_mutex);
    new_log_buffer = NULL;

    print_help();

    for (;;) {
        if (read (0, &key, 1) != 1)
        {
            fprintf (stderr, "read() failed\n");
            goto done;
        }
        switch (key) {
            /* connect */
            case 'c':
                select_chromedevice();
                continue;
            /* connect */
            case 'd':
                select_dlna_device();
                continue;
            /* quit */
            case 'q':
                goto done;
                break;
        }
signal:
        signal = (uint64_t)key;
        write(efd, &signal, sizeof(signal));
    }

done:
    signal = (uint64_t)key;
    write(efd, &signal, sizeof(signal));
    printf("\e[2J\e[H\e[?25h");
    tcsetattr(0, TCSANOW, &old_termios_p);
    if (new_log_buffer != NULL) {
        for (i = 0; i < new_log_height; i++) {
            free(new_log_buffer[i]);
        }
        free(new_log_buffer);
    }

    pthread_mutex_lock(&log_mutex);
    old_log_buffer = log_buffer;
    old_log_height = log_height;
    log_buffer = NULL;
    log_height = 0;
    width = 0;
    pthread_mutex_unlock(&log_mutex);

    for (i = 0; i < old_log_height; i++) {
        free(old_log_buffer[i]);
    }
    free(old_log_buffer);
    return NULL;
}

static void
print_help()
{
    printf("\e[H");
    printf("\e[1;1H\e[7m%-*.*s\e[0m", width, width, HELP);
    fflush(stdout);
}

static void
select_dlna_device()
{
    const struct Device *dev = get_dlna_device();
    char key[3] = {0};
    int n = 0;
    int s = 0;
    uint64_t signal;
    while (dev) {
        assert(n >= 0);
        printf("\e[%d;3H\e[2K%s", n + 3, dev->name);
        fflush(stdout);
        dev = dev->next;
        n++;
    }

    if (n == 0) {
        return;
    }

    printf("\033[3;1H\u25B6");
    fflush(stdout);

    for (;;) {
        if (read (0, &key, 3) < 1) {
            error("read() failed\n\r");
            continue;
        }
        if ((key[0] == '\n') || (key[0] == '\r')) {
            clear_interactive();
            signal = (uint64_t)((0xAAAA << 8) | (s & 0xF));
            debug("Connecting to DLNA device [%6X]\n\r", signal);
            write(efd, &signal, sizeof(signal));
            break;
        } else if (key[2] == KEY_UP) {
            printf("\033[%d;1H ", s + 3);
            s = (s - 1) < 0 ? 0 : (s - 1);
            printf("\e[%d;1H\u25B6", s + 3);
            fflush(stdout);
        } else if (key[2] == KEY_DOWN) {
            printf("\033[%d;1H ", s + 3);
            s = (s + 1) >= n ? s : (s + 1);
            printf("\e[%d;1H\u25B6", s + 3);
            fflush(stdout);
        } else if (key[0] == KEY_ESC) {
            clear_interactive();
            break;
        } else {
            debug("%x %x %x\n\r", key[0], key[1], key[2]);
        }
        key[2] = '\0';
    }
}

static void
select_chromedevice()
{
    const struct ChromecastDevice *dev = get_chromecast_device();
    char key[3] = {0};
    int n = 0;
    int s = 0;
    uint64_t signal;
    while (dev) {
        assert(n >= 0);
        printf("\e[%d;3H\e[2K%s", n + 3, dev->name);
        fflush(stdout);
        dev = dev->next;
        n++;
    }

    if (n == 0) {
        return;
    }

    printf("\033[3;1H\u25B6");
    fflush(stdout);

    for (;;) {
        if (read (0, &key, 3) < 1) {
            error("read() failed\n\r");
            continue;
        }
        if ((key[0] == '\n') || (key[0] == '\r')) {
            info.sel_chdev = s;
            clear_interactive();
            signal = (uint64_t)((0xFFFF << 8) | (s & 0xF));
            info("Connecting to device [%6X]\n\r", signal);
            write(efd, &signal, sizeof(signal));
            break;
        } else if (key[2] == KEY_UP) {
            printf("\033[%d;1H ", s + 3);
            s = (s - 1) < 0 ? 0 : (s - 1);
            printf("\e[%d;1H\u25B6", s + 3);
            fflush(stdout);
        } else if (key[2] == KEY_DOWN) {
            printf("\033[%d;1H ", s + 3);
            s = (s + 1) >= n ? s : (s + 1);
            printf("\e[%d;1H\u25B6", s + 3);
            fflush(stdout);
        } else if (key[0] == KEY_ESC) {
            clear_interactive();
            break;
        } else {
            debug("%x %x %x\n\r", key[0], key[1], key[2]);
        }
        key[2] = '\0';
    }
}

void
print_device_cb()
{
    info.n_chdev++;
    update_status("");
}

void
print_dlna_cb()
{
    info.n_dldev++;
    update_status("");
}

void
set_connected_chdev(void)
{
    info.connected_chdev = info.sel_chdev;
    const struct ChromecastDevice *dev = 
        get_chromecast_device_by_id(info.connected_chdev);
    update_status(dev->name);
}

static void
update_status(const char *status)
{
    if (status == NULL) {
        return;
    }
    printf("\e[2;1HChromecast devices: [%d] DLNA devices: [%d] %s",
        info.n_chdev, info.n_dldev, status);
    fflush(stdout);
}

static void
clear_interactive()
{
    for (int y = 3; y < (height - log_height); y++) {
        printf("\e[%d;1H\e[2K", y);
    }
    fflush(stdout);
}
