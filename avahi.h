#ifndef _AVAHI_H
#define _AVAHI_H

#include <stdint.h>
#include <stdbool.h>
#include <linux/limits.h>

#include <avahi-client/client.h>
#include <avahi-client/lookup.h>
#include <avahi-common/simple-watch.h>
#include <avahi-common/malloc.h>
#include <avahi-common/error.h>

#include "cli.h"

struct ChromecastDevice {
    int id;
    char host[PATH_MAX];
    char address[AVAHI_ADDRESS_STR_MAX];
    char txt[PATH_MAX];
    char name[PATH_MAX];
    uint16_t port;
    struct ChromecastDevice *next;
};

void init_avahi_client(event_cb cb);
void deinit_avahi_client();
void poll_avahi_client();
char *get_chromecast_addr(int id);
uint16_t get_chromecast_port(int id);
const struct ChromecastDevice *get_chromecast_device_by_id(int id);
const struct ChromecastDevice *get_chromecast_device();

#endif