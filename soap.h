#ifndef _SOAP_H
#define _SOAP_H

#include "cli.h"
#include "dlna.h"

#define MAX_STR_LEN 256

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

int send_soap_request(const struct DlnaDevice *device);
int parse_soap_response(int fd, struct DlnaDevice **dev, show_items_cb cb);

#endif
