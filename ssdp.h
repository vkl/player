#ifndef SSDP_H
#define SSDP_H

#include <stdint.h>
#include <limits.h>

#include "cli.h"

struct Service {
    char type[NAME_MAX];
    char id[NAME_MAX];
    char url[PATH_MAX];
    char ctrlUrl[PATH_MAX];
    char eventSubUrl[PATH_MAX];
    struct Service *next;
};

struct Device {
    int id;
    char name[NAME_MAX];
    char presentationURL[PATH_MAX];
    struct Service *service;
    struct Device *next;
};

int discover_services(int fd);
void stop_discover_services(int fd);
int start_discover_services(event_cb cb);
int get_service_data(char *location);
int get_service_data_xml(int fd);
void deinit_device();
const struct Device *get_dlna_device();
const struct Device *get_dlna_device_by_id(int id);

#endif /* SSDP_H */