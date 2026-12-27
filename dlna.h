#ifndef DLNA_H
#define DLNA_H

#include "ssdp.h"

struct Service {
    char type[NAME_MAX];
    char id[NAME_MAX];
    char url[PATH_MAX];
    char ctrlUrl[PATH_MAX];
    char eventSubUrl[PATH_MAX];
    struct Service *next;
};

struct DlnaDevice {
    int id;
    char ipaddr[INET6_ADDRSTRLEN];
    uint16_t port;
    char resource[PATH_MAX];
    char name[NAME_MAX];
    char presentationURL[PATH_MAX];
    struct Service *service;
};

int get_service_data(struct DeviceLocation *dev);
int get_service_data_xml(int fd, const struct DeviceLocation *location);

#endif /* DLNA_H */