#ifndef _ITEMS_H
#define _ITEMS_H

#include <stdlib.h>

#define MAX_STR_LEN 256

struct Content {
    char name[MAX_STR_LEN];
    void *data;
};

struct ItemsContainer {
    struct Content **content;
    size_t size;
    size_t capacity;
};

#endif