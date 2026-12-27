#ifndef SSDP_H
#define SSDP_H

#include <stdint.h>
#include <limits.h>
#include <netinet/in.h>

struct DeviceLocation {
    char ipaddr[INET6_ADDRSTRLEN];
    uint16_t port;
    char resource[PATH_MAX];
};

struct DeviceLocation *discover_services(int fd);
void stop_discover_services(int fd);
int start_discover_services();

#endif /* SSDP_H */