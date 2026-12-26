#ifndef _QUEUE_H
#define _QUEUE_H

#include <stdlib.h>

struct QueueNode {
    void *data;
    struct QueueNode *next;
};

struct Queue {
    struct QueueNode *head;
    struct QueueNode *tail;
    size_t count;
};

void queue_data(struct Queue *queue, void *data);
void *dequeue_data(struct Queue *queue);

#endif