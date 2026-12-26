#include <linux/limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <sys/param.h>
#include <string.h>
#include <netinet/in.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <limits.h>

#include "items.h"
#include "cli.h"
#include "ssdp.h"

#define MAX_BUFF_SZ 8192
#define SSDP_PORT 1900
#define SSDP_MCAST_ADDR "239.255.255.250"

#define SSDP_MSEARCH_REQUEST                            \
    "M-SEARCH * HTTP/1.1\r\n"                           \
    "HOST: 239.255.255.250:1900\r\n"                    \
    "MAN: \"ssdp:discover\"\r\n"                        \
    "MX: 5\r\n"                                         \
    "ST: urn:schemas-upnp-org:device:MediaServer:1\r\n" \
    "\r\n"

static struct Device *device;
extern struct ItemsContainer *items_dlnadevice;

static int parse_service_location(char *buf, ssize_t buflen,
    char **location, char **host, char **port, char **resource);
static struct Device *add_device(const char *host, const char *port,
    char *resource);
static struct Device *
    add_dlnadevice(const char *host, const char *port, char *resource);

// int
// discover_services(int fd, struct Device **current_device) {
struct DeviceLocation *
discover_services(int fd) {
    char *location = NULL;
    char *host = NULL;
    char *port = NULL;
    char *resource = NULL;
    static char receivebuffer[MAX_BUFF_SZ];
    struct sockaddr_in local_addr;
    struct DeviceLocation *device_location = NULL;

    memset(&local_addr, 0, sizeof(local_addr));
    getsockname(fd, (struct sockaddr*)&local_addr, (socklen_t[]){sizeof(local_addr)});

    ssize_t n = recvfrom(fd, receivebuffer,
            MAX_BUFF_SZ, 0, (struct sockaddr*)&local_addr,
            (socklen_t[]){sizeof(local_addr)});

    if (n > 0) {
        receivebuffer[n] = '\0';
        if (parse_service_location(receivebuffer,
                MAX_BUFF_SZ, &location,
                &host, &port, &resource) < 0) {
            error( "location error\n\r");
            goto out;
        }
        info("Location: %s, Host: %s, Port: %s, Resource: %s\n\r",
            location, host, port, resource);
        device_location = malloc(sizeof(*device_location));
        if (device_location == NULL) {
            goto out;
        }
        strcpy(device_location->ipaddr, host);
        device_location->port = atoi(port);
        strcpy(device_location->resource, resource);
        // *current_device = add_device(host, port, resource);
        // struct Device *dlna_device = add_dlnadevice(host, port, resource);
        // add_item_container(&items_dlnadevice, dlna_device->ipaddr,
        //     (void*)dlna_device);
        free(location);
        free(host);
        free(port);
        free(resource);
    } else if (n == -1) {
        error("recvfrom error\n\r");
    }

out:
    return device_location;
}

void
stop_discover_services(int fd) {
    close(fd);
}

int
start_discover_services()
{
    int rc;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd == -1) {
        perror("socket");
        goto out;
    }

    struct sockaddr_in local_addr;
    memset(&local_addr, 0, sizeof(local_addr));
    local_addr.sin_family = AF_INET;
    local_addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(fd, (struct sockaddr*)&local_addr,
            sizeof(local_addr)) < 0) {
        perror("bind error");
        close(fd);
        goto out;
    }

    int optval = SOCK_NONBLOCK;
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR,
            (const void *)&optval, sizeof(optval)) < 0) {
        perror("setsockopt reuseaddr");
        close(fd);
        goto out;
    }

    struct sockaddr_in multicast_addr_in;
    memset(&multicast_addr_in, 0, sizeof(multicast_addr_in));
    multicast_addr_in.sin_family = AF_INET;
    multicast_addr_in.sin_addr.s_addr = inet_addr(SSDP_MCAST_ADDR);
    multicast_addr_in.sin_port = htons(SSDP_PORT);

    rc = sendto(fd,
        SSDP_MSEARCH_REQUEST,
        strlen(SSDP_MSEARCH_REQUEST),
        0,
        (struct sockaddr*)&multicast_addr_in,
        sizeof(multicast_addr_in));
    if (rc == -1) {
        perror("sendto error");
        close(fd);
        goto out;
    }

out:
    return fd;
}

struct Device *
get_dlna_device()
{
    return device;
}

int
get_device_cnt()
{
    int count = 0;
    struct Device *curr = device;
    while (curr != NULL) {
        count++;
        curr = curr->next;
    }
    return count;
}

void
deinit_device()
{
    struct Device *curr_device = device;
    struct Device *tmp_device;
    struct Service *curr_service;
    struct Service *tmp_service;
    while (curr_device != NULL) {
        curr_service = curr_device->service;
        while (curr_service != NULL) {
            tmp_service = curr_service->next;
            free(curr_service);
            curr_service = tmp_service;
        }
        tmp_device = curr_device->next;
        free(curr_device);
        curr_device = tmp_device;
    }
}

struct Device *
get_dlna_device_by_id(int id)
{
    struct Device *curr = device;
    while (curr != NULL) {
        if (id == (curr->id & 0xF)) {
            return curr;
        }
        curr = curr->next;
    }
    return NULL;
}

void
queue_device(struct DeviceQueue *device_queue,
    struct Device *device)
{
    if (device == NULL) {
        return;
    }
    if (device_queue->head == NULL) {
        device_queue->head = malloc(sizeof(struct DeviceQueueNode));
        device_queue->head->device = device;
        device_queue->head->next = NULL;
        device_queue->tail = device_queue->head;
    } else {
        device_queue->tail->next = malloc(sizeof(struct DeviceQueueNode));
        device_queue->tail = device_queue->tail->next;
        device_queue->tail->device = device;
        device_queue->tail->next = NULL;
    }
    device_queue->count++;
}
    
struct Device *
dequeue_device(struct DeviceQueue *device_queue)
{
    struct DeviceQueueNode *node = device_queue->head;
    if (node == NULL)
        return NULL;

    struct Device *device = node->device;
    device_queue->head = node->next;
    if (device_queue->head == NULL) {
        device_queue->tail = NULL;
    }
    free(node);
    device_queue->count--;
    return device;
}

/***************************************************************************/

static int
parse_service_location(char *buf, ssize_t buflen, char **location,
    char **host, char **port, char **resource)
{
    int ret = -1;
    char *line = NULL;
    *location = NULL;
    *host = NULL;
    *port = NULL;
    *resource = NULL;
    char *ptr;

    if ((buf == NULL) || (buflen == 0)) {
        goto out;
    }

    line = strtok(buf, "\n");
    while (line != NULL) {
        if ((strncmp("LOCATION: ", line, strlen("LOCATION: ")) == 0) || 
            (strncmp("Location: ", line, strlen("Location: ")) == 0)) {
            int n = strlen("LOCATION: ");
            char *loc = &line[n];
            int m = MIN(NAME_MAX, strlen(loc) - 1);
            *location = malloc(m + 1);
            strncpy(*location, loc, m);
            (*location)[m] = 0;
        }
        line = strtok(NULL, "\n");
    }

    if (*location == NULL) {
        goto out;
    }

    if (strncmp("http://", *location,
            strlen("http://")) != 0) {
        error("Not supported location format\n\r");
        goto out;
    }

    char *token = strtok(&(*location)[strlen("http://")], "/");
    if (token == NULL) {
        error("Not supported location format\n\r");
        goto out;
    }

    if (*port == NULL) {
        ptr = strchr(token, ':');
        if (ptr != NULL) {
            *port = strdup(ptr + 1);
            *host = strndup(token, strlen(token) - strlen(ptr));
        } else {
            *port = strdup("80");
            *host = strdup(token);
        }
    }
    token = strtok(NULL, "\r");
    if (token == NULL) {
        error("Not supported location format\n\r");
        goto out;
    }
    *resource = malloc(strlen(token) + 2);
    sprintf(*resource, "/%s", token);
    ret = 0;

out:
    return ret;
}

static struct Device *
add_device(const char *host, const char *port, char *resource)
{
    int id = 0;
    struct Device **curr = &device;
    while ((*curr) != NULL) {
        id = (*curr)->id + 1;
        if (strcmp(host, (*curr)->ipaddr) == 0) {
            return NULL;
        }
        curr = &(*curr)->next;
    }
    *curr = malloc(sizeof(struct Device));
    if (*curr == NULL) {
        error( "memory error: device\n\r");
        return NULL;
    }
    (*curr)->id = id;
    strncpy((*curr)->ipaddr, host, INET6_ADDRSTRLEN);
    (*curr)->port = atoi(port);
    (*curr)->next = NULL;
    (*curr)->service = NULL;
    strncpy((*curr)->resource, resource, PATH_MAX);
    (*curr)->status = DEVICE_STATUS_UNKNOWN;
    return *curr;
}

static struct Device *
add_dlnadevice(const char *host, const char *port, char *resource)
{
    int id = 0;
    struct Device *device;
    device = malloc(sizeof(struct Device));
    if (device == NULL) {
        error( "memory error: device\n\r");
        goto out;
    }
    device->id = id;
    strncpy(device->ipaddr, host, INET6_ADDRSTRLEN);
    device->port = atoi(port);
    device->next = NULL;
    device->service = NULL;
    strncpy(device->resource, resource, PATH_MAX);
    device->status = DEVICE_STATUS_UNKNOWN;

out:
    return device;
}
