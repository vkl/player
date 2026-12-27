#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "items.h"

#define MIN(a, b) ((a) < (b) ? (a) : (b))

int
init_items_container(struct ItemsContainer **container,
    size_t capacity)
{
    int ret = -1, i;
    *container = malloc(sizeof(struct ItemsContainer));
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

void
add_item_container(struct ItemsContainer **container,
    const char *name, void *data)
{
    if ((*container == NULL) || (name == NULL) || (data == NULL)) {
        goto out;
    }

    (*container)->size++;
    size_t i = (*container)->size - 1;
    size_t l = MIN(MAX_STR_LEN - 1, strlen(name));
    strncpy((*container)->content[i]->name, name, l);
    (*container)->content[i]->name[l] = '\0';
    (*container)->content[i]->data = data;

out:
    return;
}

void
deinit_items_container(struct ItemsContainer **container)
{
    int i;
    for (i = 0; i < (*container)->capacity; i++) {
        if ((*container)->content[i] != NULL) {
            free((*container)->content[i]->data);
            free((*container)->content[i]);
            (*container)->content[i] = NULL;
        }
    }
    free((*container)->content);
    free(*container);
}