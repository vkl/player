#ifndef SSDP_H
#define SSDP_H

#include <stdint.h>
#include <limits.h>
#include <netinet/in.h>

#include "cli.h"

enum DeviceStatus {
    DEVICE_STATUS_UNKNOWN,
    DEVICE_STATUS_ONLINE,
    DEVICE_STATUS_OFFLINE
};

struct Service {
    char type[NAME_MAX];
    char id[NAME_MAX];
    char url[PATH_MAX];
    char ctrlUrl[PATH_MAX];
    char eventSubUrl[PATH_MAX];
    struct Service *next;
};

struct DeviceLocation {
    char ipaddr[INET6_ADDRSTRLEN];
    uint16_t port;
    char resource[PATH_MAX];
};

struct Device {
    int id;
    char ipaddr[INET6_ADDRSTRLEN];
    uint16_t port;
    char resource[PATH_MAX];
    char name[NAME_MAX];
    char presentationURL[PATH_MAX];
    enum DeviceStatus status;
    struct Service *service;
    struct Device *next;
};

struct DeviceQueueNode {
    struct Device *device;
    struct DeviceQueueNode *next;
};

struct DeviceQueue {
    struct DeviceQueueNode *head;
    struct DeviceQueueNode *tail;
    size_t count;
};

// int discover_services(int fd, struct Device **current_device);
struct DeviceLocation *discover_services(int fd);
void stop_discover_services(int fd);
int start_discover_services();
int get_device_cnt();
void queue_device(struct DeviceQueue *device_queue,
    struct Device *device);
struct Device *dequeue_device(struct DeviceQueue *device_queue);
struct Device *get_dlna_device();
struct Device *get_dlna_device_by_id(int id);
void deinit_device();
struct DeviceQueue *get_device_queue();

#endif /* SSDP_H */