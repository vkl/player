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

extern int efd;

static int height;
static int log_height;
static int log_row;
static int width;
static char **log_buffer;

static int add_log(const char *format, va_list args);

void
print_log(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    if (add_log(format, args) < 0) {
        va_end(args);
        return;
    }
    for (int i = 0; i < log_height; i++) {
        printf("\e[%d;1H%s",
            log_row + i, log_buffer[i]);
    }
    va_end(args);
}

void
print_status(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    printf("\e[2;1H");
    vprintf(format, args);
    fflush(stdout);
    va_end(args);
}

static int
add_log(const char *format, va_list args)
{
    static int idx = 0;
    time_t now = time(NULL);
    struct tm local_time;
    if (now == (time_t)-1 || localtime_r(&now, &local_time) == NULL) {
        fprintf(stderr, "Failed to get local time for log entry\n");
        return -1;
    }
    if (width <= 1) {
        fprintf(stderr, "Cannot format log entry: terminal width is too small\n");
        return -1;
    }
    size_t prefix_length = strftime(log_buffer[idx], (size_t)width,
        "[%Y-%m-%d %H:%M:%S] ", &local_time);
    if (prefix_length == 0) {
        fprintf(stderr, "Failed to format timestamp for log entry\n");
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
    char key;
    bool wait_n = false;

    tcgetattr(STDIN_FILENO, &old_termios_p);
    new_termios_p = old_termios_p;
    cfmakeraw(&new_termios_p);
    tcsetattr(STDIN_FILENO, TCSANOW, &new_termios_p);
    /* hide cursor, clear screen */
    printf("\e[?25l\e[2J\e[H");
    fflush(stdout);

    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == -1) {
        perror("ioctl");
        goto done;
    }

    height = ws.ws_row;
    width = ws.ws_col;
    log_height = (height < 4) ? 4 : (int)(height * 0.25);
    log_row = (height < 4) ? 0 : (height - log_height);
    log_buffer = malloc(log_height * sizeof(char *));
    if (log_buffer == NULL) {
        fprintf(stderr, "memory error\n\r");
        goto done;
    }
    for (i = 0; i < log_height; i++) {
        log_buffer[i] = malloc(width);
        if (log_buffer[i] == NULL) {
            fprintf(stderr, "memory error\n\r");
            goto done;
        }
    }

    for (;;) {
        if (read (0, &key, 1) != 1)
        {
            fprintf (stderr, "read() failed\n");
            goto done;
        }
        if ((wait_n) && (key >= '0') && (key <= '9')) {
            switch (key) {
                case '0':
                case '1':
                case '2':
                case '3':
                case '4':
                case '5':
                case '6':
                case '7':
                case '8':
                case '9':
                    printf("%c\n\r", key);
                    wait_n = false;
                    goto signal;
                default:
                    break;
            }
            continue;
        }
        switch (key) {
            /* connect */
            case 'c':
                printf("select chromecast: ");
                fflush(stdout);
                wait_n = true;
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
    for (i = 0; i < log_height; i++) {
        if (log_buffer[i] != NULL) {
            free(log_buffer[i]);
            log_buffer[i] = NULL;
        }
    }
    free(log_buffer);
    log_buffer = NULL;
    return NULL;
}

