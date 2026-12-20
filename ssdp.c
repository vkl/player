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

#include "cli.h"
#include "ssdp.h"

#define SSDP_PORT 1900
#define SSDP_MCAST_ADDR "239.255.255.250"
#define HTTP_PORT 80

#define SSDP_MSEARCH_REQUEST                            \
    "M-SEARCH * HTTP/1.1\r\n"                           \
    "HOST: 239.255.255.250:1900\r\n"                    \
    "MAN: \"ssdp:discover\"\r\n"                        \
    "MX: 5\r\n"                                         \
    "ST: urn:schemas-upnp-org:device:MediaServer:1\r\n" \
    "\r\n"

#define HTTP_REQUEST \
    "GET %s HTTP/1.1\r\n" \
    "Host: %s\r\n" \
    "Connection: close\r\n" \
    "\r\n" \
    "\r\n"

#define MAX_SERVICE 2
#define MAX_BUFF_SZ 8192

static struct Device *device;

static char *parse_service_location(char *buf, ssize_t buflen);
static void parse_service_data_xml(unsigned char *xml, size_t len);
static void parse_service_list(struct xml_node *node, struct Device *dev);
static inline void copy_content(char *dst, size_t len,
    struct xml_node *node);
static struct Device *add_device();
static struct Service *add_service(struct Device **dev);

static event_cb add_device_event_cb;

const struct Device *
get_dlna_device()
{
    return device;
}

int
discover_services(int fd) {
    int service_fd = -1;
    char *location = NULL;
    static char receivebuffer[MAX_BUFF_SZ];
    struct sockaddr_in local_addr;
    memset(&local_addr, 0, sizeof(local_addr));

    // info("Discover service...\n\r");

    getsockname(fd, (struct sockaddr*)&local_addr, (socklen_t[]){sizeof(local_addr)});

    ssize_t n = recvfrom(fd, receivebuffer,
            MAX_BUFF_SZ, 0, (struct sockaddr*)&local_addr,
            (socklen_t[]){sizeof(local_addr)});

    if (n > 0) {
        receivebuffer[n] = '\0';  // Null-terminate the received data
        // info("Discover service received: %s\n\r", receivebuffer);
        location = parse_service_location(receivebuffer, MAX_BUFF_SZ);
        if (location == NULL) {
            error( "location error\n\r");
            goto out;
        }
        info("Location: %s\n\r", location);
        service_fd = get_service_data(location);
        free(location);
    } else if (n == -1) {
        perror("recvfrom error");
    }

out:
    return service_fd;
}

void
stop_discover_services(int fd) {
    close(fd);
}

int
start_discover_services(event_cb cb)
{
    int rc;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd == -1) {
        perror("socket");
        goto out;
    }

    add_device_event_cb = cb;
    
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

static char *
parse_service_location(char *buf, ssize_t buflen)
{
    char *line = NULL;
    char *location = NULL;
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
            location = malloc(m + 1);
            strncpy(location, loc, m);
            location[m] = 0;
        }
        line = strtok(NULL, "\n");
    }

out:
    return location;
}

int
get_service_data(char *location)
{
    struct addrinfo  hints;
    struct addrinfo  *result, *rp;
    int s, fd = -1;
    char *host = NULL;
    char *port = NULL;
    char *resource = NULL;
    char *ptr = NULL;
    char *request = NULL; 

    if (location == NULL) {
        info("Wrong location\n\r");
        goto out;
    }

    if (strncmp("http://", location,
            strlen("http://")) != 0) {
        info("Not supported location format\n\r");
        goto out;
    }

    char *token = strtok(&location[strlen("http://")], "/");
    if (token == NULL) {
        info("Not supported location format\n\r");
        goto out;
    }

    if (port == NULL) {
        ptr = strchr(token, ':');
        if (ptr != NULL) {
            port = strdup(ptr + 1);
            host = strndup(token, strlen(token) - strlen(ptr));
        } else {
            port = strdup("80");
            host = strdup(token);
        }
    }
    token = strtok(NULL, "\r");
    if (token == NULL) {
        info("Not supported location format\n\r");
        goto out;
    }
    resource = malloc(strlen(token) + 2);
    sprintf(resource, "/%s", token);

    // info("host: %s port: %s resource: %s\n\r", host, port, resource);

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;    /* Allow IPv4 or IPv6 */
    hints.ai_socktype = SOCK_STREAM; /* HTTP uses TCP */
    hints.ai_flags = 0;
    hints.ai_protocol = 0;          /* Any protocol */

    s = getaddrinfo(host, port, &hints, &result);
    if (s != 0) {
        error( "getaddrinfo: %s\n\r", gai_strerror(s));
        goto out;
    }

    for (rp = result; rp != NULL; rp = rp->ai_next) {
        fd = socket(rp->ai_family, rp->ai_socktype,
                    rp->ai_protocol);
        if (fd == -1)
            continue;

        if (connect(fd, rp->ai_addr, rp->ai_addrlen) != -1)
            break;

        close(fd);
    }

    freeaddrinfo(result);

    if (rp == NULL) {
        error( "Could not connect\n\r");
        goto out;
    }

    int rs = snprintf(NULL, 0, HTTP_REQUEST, resource, host);
    request = malloc(rs + 1);
    sprintf(request, HTTP_REQUEST, resource, host);

    int rc = send(fd,
        request,
        strlen(request),
        0);
    if (rc == -1) {
        perror("send error");
        close(fd);
        fd = -1;
        goto out;
    }

out:
    free(host);
    free(port);
    free(resource);
    free(request);
    return fd;
}

int
get_service_data_xml(int fd)
{
    int ret = 0;
    static unsigned char receivebuffer[MAX_BUFF_SZ];
    static size_t bf_s = 0;
    ssize_t n = recv(fd, receivebuffer + bf_s,
        sizeof(receivebuffer) - 1 - bf_s, 0);

    if (n > 0) {
        receivebuffer[bf_s + n] = '\0';
        // info("Received %lu bytes: \n\r", n);
        ret = 1;
        bf_s += n;
        goto out;
    }
    
    if (n == -1) {
        perror("recv error\n\r");
        goto out;
    }

    char *body = strstr((char *)receivebuffer, "\r\n\r\n");
    if (body == NULL) {
        /* Headers are incomplete; receive more data. */
        goto out;
    }
    body += 4;
    size_t body_len = (size_t)(receivebuffer + bf_s - (unsigned char *)body);
    parse_service_data_xml((unsigned char*)body, body_len);
    bf_s = 0;
    
out:
    return ret;
}

static void
parse_service_data_xml(unsigned char *xml, size_t len)
{
    int i;
    size_t n;
    struct xml_node *node, *root, *curr, *tmp;
    unsigned char *name;
    struct xml_document *xml_doc = NULL;
    struct Device *curr_device = NULL;

    // info("Parse XML data: %lu\n\r", len);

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
        info("XML parse error: %10s\n\r", xml);
        goto out;
    }
    // info("XML parsed\n\r");

    root = xml_document_root(xml_doc);
    if (root == NULL) {
        info("XML root error: %10s\n\r", xml);
        goto out;
    }

    // info("XML root\n\r");

    curr = root;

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
            // info("Tag name: %s\n\r", name);
            if (strcmp("device", (char *)name) == 0) {
                curr = node;
                free(name);
                curr_device = add_device();
                if (curr_device == NULL) {
                    goto out;
                }
                // info("Add new device\n\r");
                break;
            }
            
            if (curr_device != NULL) {
                if (strcmp("friendlyName", (char *)name) == 0) {
                    copy_content(curr_device->name,
                        sizeof(curr_device->name), node);
                } else if (strcmp("presentationURL", (char *)name) == 0) {
                    copy_content(curr_device->presentationURL,
                    sizeof(curr_device->presentationURL), node);
                } else if (strcmp("serviceList", (char *)name) == 0) {
                    free(name);
                    parse_service_list(node, curr_device);
                    break;
                }
            }

            free(name);
        }
        if (tmp == curr) {
            break;
        }
    }

out:
    if (xml_doc != NULL) {
        xml_document_free(xml_doc, false);
    }
    if (curr_device != NULL) {
        info("Add device: %s %s\n\r", curr_device->name, curr_device->presentationURL);
        if (add_device_event_cb != NULL) {
            add_device_event_cb();
        }
        // struct Service *service = device->service;
        // while (service != NULL) {
        //     info(" Service: \n\r");
        //     info("\t%s\n\r", service->type);
        //     info("\t%s\n\r", service->id);
        //     info("\t%s\n\r", service->url);
        //     info("\t%s\n\r", service->ctrlUrl);
        //     info("\t%s\n\r", service->eventSubUrl);
        //     service = service->next;
        // }
    }
    // info("Complete service data XML\n\r");
    return;
}

static void
parse_service_list(struct xml_node *node, struct Device *dev)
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
        curr_service = add_service(&dev);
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

struct Device *
add_device()
{
    // info("Add new device\n\r");
    int id = 0;
    struct Device **curr = &device;
    while ((*curr) != NULL) {
        id = (*curr)->id + 1;
        curr = &(*curr)->next;
    }
    *curr = malloc(sizeof(struct Device));
    if (*curr == NULL) {
        error( "memory error: device\n\r");
        goto out;
    }
    (*curr)->id = id;
    (*curr)->next = NULL;
    (*curr)->service = NULL;

out:
    // info("Added new device %p\n\r", (*curr));
    return *curr;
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

const struct Device *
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