#include "dlna.h"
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

#include "xml/xml.h"

#include "ssdp.h"
#include "cli.h"
#include "items.h"

#define MAX_SERVICE 2
#define MAX_BUFF_SZ 8192
#define HTTP_PORT 80
#define HTTP_REQUEST \
    "GET %s HTTP/1.1\r\n" \
    "Host: %s\r\n" \
    "Connection: close\r\n" \
    "\r\n" \
    "\r\n"

extern struct ItemsContainer *items_dlnadevice;    

// static void parse_service_data_xml(unsigned char *xml, size_t len,
//     struct Device **dev);
static void parse_service_list(struct xml_node *node, struct Device **dev);
static void parse_service_data_xml(unsigned char *xml, size_t len);
static inline void copy_content(char *dst, size_t len,
    struct xml_node *node);
static struct Service *add_service(struct Device **dev);

// int
// get_service_data(struct Device *dev)
int
get_service_data(struct DeviceLocation *dev)
{
    int rs, fd = -1;
    char *resource = NULL;
    char *request = NULL; 
    struct sockaddr_in addr = {0};

    if (dev == NULL) {
        error("Device is NULL\n\r");
        goto out;
    }

    addr.sin_family = AF_INET;
    addr.sin_port = htons(dev->port);

    if (inet_pton(AF_INET, dev->ipaddr, &addr.sin_addr) != 1) {
        error("Invalid IPv4 address: %s\n\r", dev->ipaddr);
        goto out;
    }

    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        error("Could not create socket for %s:%d\n\r", dev->ipaddr, dev->port);
        goto out;
    }

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == -1) {
        close(fd);
        fd = -1;
        error( "Could not connect to %s:%d\n\r", dev->ipaddr, dev->port);
        goto out;
    }

    rs = snprintf(NULL, 0, HTTP_REQUEST, dev->resource, dev->ipaddr);
    request = malloc(rs + 1);
    sprintf(request, HTTP_REQUEST, dev->resource, dev->ipaddr);

    int rc = send(fd, request, strlen(request), 0);
    if (rc == -1) {
        error("send error to %s:%d\n\r", dev->ipaddr, dev->port);
        close(fd);
        fd = -1;
        goto out;
    }

    info("Sent HTTP request to %s:%d%s\n\r", dev->ipaddr, dev->port, dev->resource);
    // dev->status = DEVICE_STATUS_ONLINE;

out:
    free(resource);
    free(request);
    return fd;
}

// int
// get_service_data_xml(int fd, struct Device **dev)
int
get_service_data_xml(int fd)
{
    int ret = -1;
    static unsigned char receivebuffer[MAX_BUFF_SZ];
    static size_t bf_s = 0;

    // if (*dev == NULL) {
    //     error("Device is NULL\n\r");
    //     goto out;
    // }

    ssize_t n = recv(fd, receivebuffer + bf_s,
        sizeof(receivebuffer) - 1 - bf_s, 0);

    if (n > 0) {
        receivebuffer[bf_s + n] = '\0';
        debug("Received %lu bytes: \n\r", n);
        ret = 1;
        bf_s += n;
        goto out;
        
    }
    
    if (n == -1) {
        error("recv error\n\r");
        goto out;
    }

    char *body = strstr((char *)receivebuffer, "\r\n\r\n");
    if (body == NULL) {
        /* Headers are incomplete; receive more data. */
        debug("Headers are incomplete; need more data\n\r");
        goto out;
    }
    body += 4;
    size_t body_len = (size_t)(receivebuffer + bf_s - (unsigned char *)body);
    // parse_service_data_xml((unsigned char*)body, body_len, dev);
    parse_service_data_xml((unsigned char*)body, body_len);
    bf_s = 0;
    ret = 0;

out:
    return ret;
}

static void
parse_service_data_xml(unsigned char *xml, size_t len)
// parse_service_data_xml(unsigned char *xml, size_t len, struct Device **dev)
{
    int i;
    size_t n;
    struct xml_node *node, *root, *curr, *tmp;
    unsigned char *name;
    struct xml_document *xml_doc = NULL;
    struct DlnaDevice *dlna_device = NULL;

    debug("Parse XML data: %lu\n\r", len);

    if (strncmp("<?xml", (char*)xml, strlen("<?xml")) == 0) {
        char *tmp = strstr((char *)xml, "?>");
        if (tmp == NULL) {
            goto out;
        }
        tmp += 2;
        size_t skipped = (size_t)((unsigned char *)tmp - xml);
        if (skipped > len) {
            goto out;
        }
        len -= skipped;
        xml = (unsigned char *)tmp;
    }

    xml_doc = xml_parse_document(xml, len);
    if (xml_doc == NULL) {
        error("XML parse error: %10s\n\r", xml);
        goto out;
    }
    debug("XML parsed\n\r");

    root = xml_document_root(xml_doc);
    if (root == NULL) {
        error("XML root error: %10s\n\r", xml);
        goto out;
    }

    debug("XML root\n\r");

    curr = root;
    dlna_device = malloc(sizeof(*dlna_device));
    if (dlna_device == NULL) {
        goto out;
    }

    while (curr != NULL) {
        tmp = curr;
        n = xml_node_children(curr);
        for (i = 0; i < n; i++) {
            node = xml_node_child(curr, i);
            if (node == NULL) {
                continue;
            }
            name = xml_easy_name(node);
            if (name == NULL) {
                continue ;
            }
            // debug("Tag name: %s\n\r", name);
            if (strcmp("device", (char *)name) == 0) {
                curr = node;
                free(name);
                debug("Found device node\n\r");
                break;
            }
            
            if (strcmp("friendlyName", (char *)name) == 0) {
                // debug("Parsing friendlyName for device: %s\n\r", dlna_device->ipaddr);
                copy_content(dlna_device->name,
                    sizeof(dlna_device->name), node);
            } else if (strcmp("presentationURL", (char *)name) == 0) {
                copy_content(dlna_device->presentationURL,
                sizeof(dlna_device->presentationURL), node);
            } else if (strcmp("serviceList", (char *)name) == 0) {
                free(name);
                // parse_service_list(node, dev);
                break;
            }
            free(name);
        }
        if (tmp == curr) {
            break;
        }
    }

    add_item_container(&items_dlnadevice, dlna_device->name,
        (void*)dlna_device);

out:
    if (xml_doc != NULL) {
        xml_document_free(xml_doc, false);
    }
    return;
}

static void
parse_service_list(struct xml_node *node, struct Device **dev)
{
    if ((dev == NULL) || (node == NULL)) {
        goto out;
    }

    int n = xml_node_children(node);
    struct xml_node *child;
    unsigned char *name;
    struct Service *curr_service;
    struct xml_node *service_child;
    
    for (int i = 0; i < n; i++) {
        child = xml_node_child(node, i);
        if (child == NULL) {
            continue;
        }
        name = xml_easy_name(child);
        if (name == NULL) {
            continue;
        }
        if (strcmp("service", (char*)name) != 0) {
            free(name);
            continue;
        }
        free(name);
        curr_service = add_service(dev);
        if (curr_service == NULL) {
            continue;
        }

        int m = xml_node_children(child);
        for (int j = 0; j < m; j++) {
            service_child = xml_node_child(child, j);
            name = xml_easy_name(service_child);
            if (strcmp("serviceType", (char *)name) == 0) {
                copy_content(curr_service->type,
                sizeof(curr_service->type), service_child);
            } else if (strcmp("serviceId", (char *)name) == 0) {
                copy_content(curr_service->id,
                    sizeof(curr_service->id), service_child);
            } else if (strcmp("SCPDURL", (char *)name) == 0) {
                copy_content(curr_service->url,
                    sizeof(curr_service->url), service_child);
            } else if (strcmp("controlURL", (char *)name) == 0) {
                copy_content(curr_service->ctrlUrl,
                    sizeof(curr_service->ctrlUrl), service_child);
            } else if (strcmp("eventSubURL", (char *)name) == 0) {
                copy_content(curr_service->eventSubUrl,
                    sizeof(curr_service->eventSubUrl), service_child);
            }
            free(name);
        }
    }

out:
    return;
}

static inline void
copy_content(char *dst, size_t len, struct xml_node *node)
{
    size_t l = xml_string_length(xml_node_content(node));
    xml_string_copy(xml_node_content(node),
            (unsigned char*)dst, len);
    dst[(len < l) ? (len - 1) : l] = 0;
}

static struct Service *
add_service(struct Device **dev)
{
    if (*dev == NULL) {
        goto out;
    }
    struct Service **curr = &(*dev)->service;
    while ((*curr) != NULL) {
        curr = &(*curr)->next;
    }
    *curr = malloc(sizeof(struct Service));
    if (*curr == NULL) {
        goto out;
    }
    (*curr)->next = NULL;

out:
    return (*curr);
}
