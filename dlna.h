#ifndef DLNA_H
#define DLNA_H

#include "ssdp.h"

struct DlnaDevice {
    int id;
    char ipaddr[INET6_ADDRSTRLEN];
    uint16_t port;
    char resource[PATH_MAX];
    char name[NAME_MAX];
    char presentationURL[PATH_MAX];
    // enum DeviceStatus status;
    // struct Service *service;
};

int get_service_data(struct DeviceLocation *dev);
// int get_service_data_xml(int fd, struct Device **dev);
int get_service_data_xml(int fd);

#endif /* DLNA_H */