#ifndef _CLI_H
#define _CLI_H

typedef void (*event_cb) ();
typedef void (*select_cb) (int i);
typedef void (*show_items_cb) (const void*);

#define info(...) \
    print_log("INFO: " __VA_ARGS__)

#define debug(...) \
    print_log("DEBUG: " __VA_ARGS__)

#define error(...) \
    print_log("ERROR: " __VA_ARGS__)

struct Info {
    const struct ChromecastDevice *chromecast_device;
    const struct Device *dlna_device;
    int n_chdev;
    int n_dldev;
    int sel_chdev;
    int connected_chdev;
};

void *interactive(void *arg);
void print_log(const char *format, ...);
void print_device_cb();
void print_dlna_cb();
void set_connected_chdev(void);
void show_items(const void*);

#endif

