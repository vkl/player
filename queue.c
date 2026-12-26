
#include <stdlib.h>

#include "queue.h"

void
queue_data(struct Queue *queue, void *data)
{
    if (data == NULL) {
        return;
    }
    if (queue->head == NULL) {
        queue->head = malloc(sizeof(struct QueueNode));
        queue->head->data = data;
        queue->head->next = NULL;
        queue->tail = queue->head;
    } else {
        queue->tail->next = malloc(sizeof(struct QueueNode));
        queue->tail = queue->tail->next;
        queue->tail->data = data;
        queue->tail->next = NULL;
    }
    queue->count++;
}
    
void *
dequeue_data(struct Queue *queue)
{
    struct QueueNode *node = queue->head;
    if (node == NULL)
        return NULL;

    void *data = node->data;
    queue->head = node->next;
    if (queue->head == NULL) {
        queue->tail = NULL;
    }
    free(node);
    queue->count--;
    return data;
}
