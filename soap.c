#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <netinet/in.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <limits.h>

#include "cli.h"
#include "soap.h"
#include "xml/xml.h"

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

#define REQUEST_CNT 5000
#define MAX_BUFF_SZ 8192
#define STACK_SIZE 128
#define MAX_STR_LEN 256

#define SOAP_BODY \
    "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">" \
    "<s:Body><u:Browse xmlns:u=\"%s\">" \
    "<ObjectID>0</ObjectID>" \
    "<BrowseFlag>BrowseDirectChildren</BrowseFlag>" \
    "<Filter>*</Filter>" \
    "<StartingIndex>0</StartingIndex>" \
    "<RequestedCount>%d</RequestedCount>" \
    "<SortCriteria></SortCriteria>" \
    "</u:Browse>" \
    "</s:Body>" \
    "</s:Envelope>"

#define SOAP_REQUEST \
    "POST %s HTTP/1.1\r\n" \
    "Host: %s:%d\r\n" \
    "Content-Type: text/xml; charset=\"utf-8\"\r\n" \
    "SOAPAction: \"%s#Browse\"\r\n" \
    "User-Agent: UPnP/1.0\r\n" \
    "Content-Length: %zu\r\n" \
    "\r\n" \
    "%s"

struct DlnaContent {
    char title[MAX_STR_LEN];
    char id[MAX_STR_LEN];
    char parent_id[MAX_STR_LEN];
    char restricted[MAX_STR_LEN];
    char class[MAX_STR_LEN];
};

struct DlnaContentContainer {
    struct DlnaContent **content;
    size_t size; 
    size_t capacity;
};

static struct DlnaContentContainer *container;

static void parse_soap_xml(const char *content, int content_len);
static void traverse(struct xml_node *root, const char *node_name,
    unsigned char **result);
static void parse_content(struct xml_node *root,
    struct DlnaContentContainer **container);
static void xml_unescape(char *result);
static int init_dlna_container(struct DlnaContentContainer **container,
    size_t capacity);
static void deinit_dlna_container(struct DlnaContentContainer **container);

int
send_soap_request(const struct Device *dev)
{
    int fd = -1;
    char *body = NULL;
    char *request = NULL;
    const struct Service *service;
    const char *control_url;
    const char service_prefix[] =
        "urn:schemas-upnp-org:service:ContentDirectory:";
    struct sockaddr_in addr = {0};

    if (dev == NULL) {
        error("Device is NULL\n\r");
        goto out;
    }

    service = dev->service;
    while (service != NULL &&
            strncmp(service->type, service_prefix,
                sizeof(service_prefix) - 1) != 0) {
        service = service->next;
    }
    if (service == NULL || service->ctrlUrl[0] == '\0') {
        error("ContentDirectory service or control URL is unavailable\n\r");
        goto out;
    }

    control_url = service->ctrlUrl;
    if (control_url[0] != '/') {
        error("Unsupported ContentDirectory control URL: %s\n\r",
            control_url);
        goto out;
    }

    debug("Sending request to device: %s\n\r", dev->name);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(dev->port);

    if (inet_pton(AF_INET, dev->ipaddr, &addr.sin_addr) != 1) {
        error("Invalid IPv4 address: %s\n\r", dev->ipaddr);
        goto out;
    }

    int body_size = snprintf(NULL, 0, SOAP_BODY, service->type, REQUEST_CNT);
    if (body_size < 0) {
        error("Could not format SOAP body\n\r");
        goto out;
    }
    body = malloc((size_t)body_size + 1);
    if (body == NULL) {
        error("Could not allocate SOAP body\n\r");
        goto out;
    }
    snprintf(body, (size_t)body_size + 1, SOAP_BODY,
        service->type, REQUEST_CNT);

    int request_size = snprintf(NULL, 0, SOAP_REQUEST,
        control_url, dev->ipaddr, dev->port, service->type,
        (size_t)body_size, body);
    if (request_size < 0) {
        error("Could not format SOAP request\n\r");
        goto out;
    }
    request = malloc((size_t)request_size + 1);
    if (request == NULL) {
        error("Could not allocate SOAP request\n\r");
        goto out;
    }
    snprintf(request, (size_t)request_size + 1, SOAP_REQUEST,
        control_url, dev->ipaddr, dev->port, service->type,
        (size_t)body_size, body);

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

    size_t request_length = (size_t)request_size;
    size_t sent = 0;
    while (sent < request_length) {
        ssize_t rc = send(fd, request + sent, request_length - sent, 0);
        if (rc <= 0) {
            error("send error\n\r");
            close(fd);
            fd = -1;
            goto out;
        }
        sent += (size_t)rc;
    }

out:
    free(body);
    free(request);
    return fd;
}

int
parse_soap_response(int fd, struct Device **dev)
{
    int ret = -1;
    static unsigned char receivebuffer[MAX_BUFF_SZ];
    static size_t bf_s = 0;

    if (*dev == NULL) {
        error("Device is NULL\n\r");
        goto out;
    }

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
    debug("SOAP body length: %lu\n\r", body_len);
    parse_soap_xml((char *)body, body_len);
    bf_s = 0;
    ret = 0;

out:
    return ret;
}

static void
parse_soap_xml(const char *content, int content_len)
{
    struct xml_node *root;
    struct xml_document *xml_doc = NULL;
    unsigned char *result = NULL;
    int i;

    if (init_dlna_container(&container, 10) < 0) {
        goto out;
    }

    if (strncmp("<?xml", content, strlen("<?xml")) == 0) {
        char *tmp = strstr((char *)content, "?>");
        if (tmp == NULL) {
            goto out;
        }
        tmp += 2;
        size_t skipped = (size_t)((unsigned char *)tmp - (unsigned char *)content);
        if (skipped > content_len) {
            goto out;
        }
        content_len -= skipped;
        content = (char *)tmp;
    }

    xml_doc = xml_parse_document((unsigned char *)content,
        content_len);
    if (xml_doc == NULL) {
        error("SOAP: XML parse error: %10s\n\r", content);
        goto out;
    }
    root = xml_document_root(xml_doc);
    if (root == NULL) {
        error("SOAP: XML root error: %10s\n\r", content);
        goto out;
    }
    traverse(root, "Result", &result);

    xml_doc = xml_parse_document(result,
        strlen((char *)result));
    if (xml_doc == NULL) {
        error("SOAP: XML parse error: %10s\n\r", result);
        goto out;
    }
    root = xml_document_root(xml_doc);
    if (root == NULL) {
        error("SOAP: XML root error: %10s\n\r", result);
        goto out;
    }
    parse_content(root, &container);
    for (i = 0; i < container->size; i++) {
        debug("%s %s %s\n\r", (char*)(container->content[i])->title,
            (char*)(container->content[i])->id,
            (char*)(container->content[i])->parent_id);
    }

out:
    deinit_dlna_container(&container);
    free(result);
    if (xml_doc != NULL) {
        xml_document_free(xml_doc, false);
    }
    return;
}

static void
traverse(struct xml_node *root, const char *node_name,
    unsigned char **result)
{
    struct xml_node *stack[STACK_SIZE];
    size_t top = 0;

    if (!root)
        return;

    stack[top++] = root;

    while (top > 0) {
        struct xml_node *node = stack[--top];
        uint8_t *name = xml_easy_name(node);
        if (strcmp(node_name, (const char *)name) == 0) {
            *result = xml_easy_content(node);
            xml_unescape((char *)*result);
        }
        free(name);

        size_t count = xml_node_children(node);

        while (count > 0) {
            struct xml_node *child =
                xml_node_child(node, --count);

            if (child && top < STACK_SIZE)
                stack[top++] = child;
        }
    }

out:
    return;
}

/* XML unescape mapping:
 * &quot;	"
 * &lt;	    <
 * &gt;	    >
 * &amp;	&
 * &apos;	'
 */
static void
xml_unescape(char *result)
{
    if (result == NULL) {
        return;
    }
    char *s = malloc(strlen(result) + 1);
    char *ptr = result;
    int i = 0;
    while (*ptr != '\0') {
        if (*ptr == '&') {
            if (strncmp(ptr, "&quot;", 6) == 0) {
                s[i] = '"';
                ptr += 6;
                i++;
                continue;
            } else if (strncmp(ptr, "&lt;", 4) == 0) {
                s[i] = '<';
                ptr += 4;
                i++;
                continue;
            } else if (strncmp(ptr, "&gt;", 4) == 0) {
                s[i] = '>';
                ptr += 4;
                i++;
                continue;
            } else if (strncmp(ptr, "&amp;", 5) == 0) {
                s[i] = '&';
                ptr += 5;
                i++;
                continue;
            } else if (strncmp(ptr, "&apos;", 6) == 0) {
                s[i] = '\'';
                ptr += 6;
                i++;
                continue;
            }
        }
        s[i] = *ptr;
        ptr++;
        i++;
    }
    s[i] = '\0';
    strcpy(result, s);
    free(s);
}

static void
parse_content(struct xml_node *root,
    struct DlnaContentContainer **container)
{
    struct xml_node *stack[STACK_SIZE];
    size_t top = 0;
    uint8_t tmp[MAX_STR_LEN];
    int idx = -1;

    if (!root)
        return;

    stack[top++] = root;

    while (top > 0) {
        struct xml_node *node = stack[--top];
        uint8_t *name = xml_easy_name(node);
        if (strcmp("container", (const char *)name) == 0) {
            (*container)->size++; idx++;
            int a = xml_node_attributes(node);
            for (size_t j = 0; j < a; j++) {
                struct xml_string *attr_name = xml_node_attribute_name(node, j);
                struct xml_string *attr_value = xml_node_attribute_content(node, j);
                size_t attr_value_len = xml_string_length(attr_value);
                size_t l = MIN(attr_value_len, MAX_STR_LEN - 1);

                xml_string_copy(attr_name, tmp, MAX_STR_LEN);

                if (strncmp((const char *)tmp, "id", sizeof("id") - 1) == 0) {

                    xml_string_copy(attr_value,
                        (uint8_t*)((*container)->content[idx])->id, l);
                        (*container)->content[idx]->id[l] = '\0';

                } else if (strncmp((const char *)tmp, "parentID", sizeof("parentID") - 1) == 0) {

                    xml_string_copy(attr_value,
                        (uint8_t*)((*container)->content[idx])->parent_id, l);
                        (*container)->content[idx]->parent_id[l] = '\0';

                } else if (strncmp((const char *)tmp, "restricted", sizeof("restricted") - 1) == 0) {

                    xml_string_copy(attr_value,
                        (uint8_t*)((*container)->content[idx])->restricted, l);
                        (*container)->content[idx]->restricted[l] = '\0';

                }
            }
        } else if ((strcmp("dc:title", (const char *)name) == 0) &&
                ((*container)->size > 0) && (idx >= 0)) {
            uint8_t *node_content = xml_easy_content(node);
            strncpy(((*container)->content[idx])->title,
                (char*)node_content, MAX_STR_LEN - 1);
            ((*container)->content[idx])->title[MAX_STR_LEN - 1] = '\0';
            free(node_content);
        }
        free(name);

        size_t count = xml_node_children(node);

        while (count > 0) {
            struct xml_node *child =
                xml_node_child(node, --count);

            if (child && top < STACK_SIZE)
                stack[top++] = child;
        }
    }

out:
    return;
}

int
init_dlna_container(struct DlnaContentContainer **container,
    size_t capacity)
{
    int ret = -1, i;
    *container = malloc(sizeof(struct DlnaContentContainer));
    if (*container == NULL) {
        perror("memory error\n\r");
        goto out;
    }

    (*container)->capacity = capacity;
    (*container)->size = 0;
    (*container)->content = malloc(capacity * sizeof((*(*container)->content)));
    for (i = 0; i < capacity; i++) {
        (*container)->content[i] = malloc(sizeof(*(*(*container)->content)));
        if ((*container)->content[i] == NULL) {
            perror("memory error\n\r");
            goto out;
        }
    }
    ret = 0;

out:
    return ret;
}

static void
deinit_dlna_container(struct DlnaContentContainer **container)
{
    int i;
    for (i = 0; i < (*container)->capacity; i++) {
        if ((*container)->content[i] != NULL) {
            free((*container)->content[i]);
            (*container)->content[i] = NULL;
        }
    }
    free((*container)->content);
    free(*container);
}