#ifndef _ITEMS_H
#define _ITEMS_H

#include <stdint.h>
#include <stdlib.h>

#define MAX_STR_LEN 256

struct Foobar {
    char host[MAX_STR_LEN];
    uint16_t port;
};

struct Content {
    char name[MAX_STR_LEN];
    void *data;
};

struct ItemsContainer {
    struct Content **content;
    size_t size;
    size_t capacity;
};

int init_items_container(struct ItemsContainer **container, size_t capacity);
void deinit_items_container(struct ItemsContainer **container);
void add_item_container(struct ItemsContainer **container,
    const char *name, void *data);

#endif