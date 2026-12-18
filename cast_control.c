#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <arpa/inet.h>

#include "cjson/cJSON.h"
#include "proto/cast_channel.pb-c.h"

#include "cast_message.h"
#include "cast_control.h"

#include "cli.h"

enum CastMessageType
processData(struct MessageQueueItem **msgQueueItem,
        struct MessageItem **msgItem, struct CastState *cs,
        uint8_t *buf, size_t buflen)
{
    enum CastMessageType retval = NONE;
    Api__CastMessage *cast_msg = NULL;
    cJSON *payload = NULL;
    if (buf == NULL || cs == NULL || buflen < 4) {
        fprintf(stderr, "Ignoring incomplete Cast frame\n");
        return retval;
    }

    uint32_t len = ((uint32_t)buf[0] << 24) | ((uint32_t)buf[1] << 16) |
            ((uint32_t)buf[2] << 8) | (uint32_t)buf[3];
    if ((size_t)len != buflen - 4) {
        fprintf(stderr, "Ignoring Cast frame with invalid length\n");
        return retval;
    }

    cast_msg = api__cast_message__unpack(NULL, len, &buf[4]);
    if (cast_msg == NULL || cast_msg->payload_utf8 == NULL) {
        fprintf(stderr, "Ignoring invalid Cast protobuf message\n");
        goto done;
    }

    print_log("%s %s -> %s\n\r",
            cast_msg->source_id ? cast_msg->source_id : "",
            cast_msg->payload_utf8,
            cast_msg->destination_id ? cast_msg->destination_id : "");
    payload = cJSON_Parse(cast_msg->payload_utf8);
    if (payload == NULL)
    {
        const char *error_ptr = cJSON_GetErrorPtr();
        if (error_ptr != NULL)
        {
            fprintf(stderr, "Error before: %s\n", error_ptr);
        }
        goto done;
    }
    if (!cJSON_IsObject(payload)) {
        fprintf(stderr, "Ignoring Cast payload that is not a JSON object\n");
        goto done;
    }

    const cJSON *type = cJSON_GetObjectItemCaseSensitive(payload, "type");
    if (!cJSON_IsString(type)) {
        fprintf(stderr, "Ignoring Cast payload without a string type\n");
        goto done;
    }
    const cJSON *requestId = cJSON_GetObjectItemCaseSensitive(payload, "requestId");
    cs->lastResponseRequestId = cJSON_IsNumber(requestId) ?
            (uint16_t)requestId->valueint : 0;
    
    if (strcmp(type->valuestring, "PING") == 0) {
        retval = PING;
        queueMessage(msgQueueItem, PONG, NULL, NONE);

    } else if (strcmp(type->valuestring, "RECEIVER_STATUS") == 0) {
        const cJSON *status = cJSON_GetObjectItemCaseSensitive(payload, "status");
        const cJSON *volume = cJSON_GetObjectItemCaseSensitive(status, "volume");
        const cJSON *volumeLevel = cJSON_GetObjectItemCaseSensitive(volume, "level");
        if (!cJSON_IsObject(status) || !cJSON_IsObject(volume) ||
                !cJSON_IsNumber(volumeLevel)) {
            fprintf(stderr, "Ignoring invalid RECEIVER_STATUS payload\n");
            goto done;
        }
        cs->mediaStatus.volume.level = (float)volumeLevel->valuedouble;
        retval = RECEIVER_STATUS;

        const cJSON *apps = cJSON_GetObjectItemCaseSensitive(status, "applications");
        const cJSON *app = cJSON_IsArray(apps) ? cJSON_GetArrayItem(apps, 0) : NULL;
        const cJSON *sessionId = cJSON_GetObjectItemCaseSensitive(app, "sessionId");
        if (cJSON_IsString(sessionId)) {
            size_t sessionIdLen = strlen(sessionId->valuestring);
            if (sessionIdLen >= sizeof(cs->receiverId)) {
                fprintf(stderr, "Ignoring oversized Cast session ID\n");
            } else {
                memcpy(cs->receiverId, sessionId->valuestring, sessionIdLen + 1);
            }
        }
    } else if (strcmp(type->valuestring, "MEDIA_STATUS") == 0) {
        const cJSON *status = cJSON_GetObjectItemCaseSensitive(payload, "status");
        if (!cJSON_IsArray(status)) {
            fprintf(stderr, "Ignoring invalid MEDIA_STATUS payload\n");
            goto done;
        }
        const cJSON *stat = cJSON_GetArrayItem(status, 0);
        if (stat == NULL) {
            cs->mediaStatus.mediaSessionId = 0;
            retval = MEDIA_STATUS;
            goto done;
        }
        const cJSON *playerState = cJSON_GetObjectItemCaseSensitive(stat, "playerState");
        const cJSON *mediaSessionId = cJSON_GetObjectItemCaseSensitive(stat, "mediaSessionId");
        if (!cJSON_IsObject(stat) || !cJSON_IsString(playerState) ||
                !cJSON_IsNumber(mediaSessionId)) {
            fprintf(stderr, "Ignoring invalid MEDIA_STATUS entry\n");
            goto done;
        }

        if (strcmp(playerState->valuestring, "BUFFERING") == 0) {
            cs->mediaStatus.playerState = BUFFERING;
        } else if (strcmp(playerState->valuestring, "IDLE") == 0) {
            cs->mediaStatus.playerState = IDLE;
        } else if (strcmp(playerState->valuestring, "PAUSED") == 0) {
            cs->mediaStatus.playerState = PAUSED;
        } else if (strcmp(playerState->valuestring, "PLAYING") == 0) {
            cs->mediaStatus.playerState = PLAYING;
        }

        cs->mediaStatus.mediaSessionId = mediaSessionId->valueint;
        retval = MEDIA_STATUS;
    } else if (strcmp(type->valuestring, "CLOSE") == 0) {
        retval = CLOSE;
        strcpy(cs->receiverId, DEFAULT_DESTINATION_ID);
        cs->requestId = 1;
    }

done:
    if (cast_msg != NULL)
        api__cast_message__free_unpacked(cast_msg, NULL);
    cJSON_Delete(payload);
    return retval;
}

enum CastMessageType 
sendMessage(struct MessageQueueItem **msgQueueItem, struct MessageItem **msgItem, struct CastState *cs)
{
    
    enum CastMessageType retval = NONE;

    if ((*msgQueueItem) == NULL) return retval;
    *msgItem = NULL;

    Api__CastMessage cast_msg = API__CAST_MESSAGE__INIT;
    cast_msg.source_id = DEFAULT_SOURCE_ID;
    size_t n;
    uint16_t requestId = cs->requestId;

    switch ((*msgQueueItem)->type) {
    case PING:
        cast_msg.namespace_ = HEARTBEAT_NS;
        cast_msg.payload_utf8 = strdup(PING_PAYLOAD);
        cast_msg.destination_id = DEFAULT_DESTINATION_ID;
        break;
    case PONG:
        cast_msg.namespace_ = HEARTBEAT_NS;
        cast_msg.payload_utf8 = strdup(PONG_PAYLOAD);
        cast_msg.destination_id = DEFAULT_DESTINATION_ID;
        break;
    case CONNECT:
        cast_msg.namespace_ = CONNECTION_NS;
        cast_msg.payload_utf8 = strdup(CONNECT_PAYLOAD);
        cast_msg.destination_id = cs->receiverId;
        cs->requestId++;
        break;
    case GET_STATUS:
        cast_msg.namespace_ = RECEIVER_NS;
        n = snprintf(NULL, 0, GET_STATUS_PAYLOAD, cs->requestId);
        cast_msg.destination_id = cs->receiverId;
        cast_msg.payload_utf8 = malloc(n+1);
        sprintf(cast_msg.payload_utf8, GET_STATUS_PAYLOAD, cs->requestId);
        cs->requestId++;
        break;
    case GET_MEDIA_STATUS:
        cast_msg.namespace_ = MEDIA_NS;
        if (cs->mediaStatus.mediaSessionId > 0) {
            n = snprintf(NULL, 0, MEDIA_STATUS_PAYLOAD, cs->requestId, cs->mediaStatus.mediaSessionId);
            cast_msg.destination_id = cs->receiverId;
            cast_msg.payload_utf8 = malloc(n+1);
            sprintf(cast_msg.payload_utf8, MEDIA_STATUS_PAYLOAD, cs->requestId, cs->mediaStatus.mediaSessionId);
        } else {
            n = snprintf(NULL, 0, GET_STATUS_PAYLOAD, cs->requestId);
            cast_msg.destination_id = cs->receiverId;
            cast_msg.payload_utf8 = malloc(n+1);
            sprintf(cast_msg.payload_utf8, GET_STATUS_PAYLOAD, cs->requestId);
        }
        cs->requestId++;
        break;
    case LAUNCH:
        cast_msg.namespace_ = RECEIVER_NS;
        n = snprintf(NULL, 0, LAUNCH_PAYLOAD, cs->requestId, cs->appId);
        cast_msg.destination_id = cs->receiverId;
        cast_msg.payload_utf8 = malloc(n+1);
        sprintf(cast_msg.payload_utf8, LAUNCH_PAYLOAD, cs->requestId, cs->appId);
        cs->requestId++;
        break;
    case CLOSE:
        cast_msg.namespace_ = CONNECTION_NS;
        cast_msg.destination_id = cs->receiverId;
        cast_msg.payload_utf8 = strdup(CLOSE_PAYLOAD);
        cs->requestId++;
        break;
    case LOAD:
        if ((*msgQueueItem)->data == NULL ||
                (*msgQueueItem)->data->size == 0 ||
                (*msgQueueItem)->data->items == NULL ||
                (*msgQueueItem)->data->items[0] == NULL) {
            fprintf(stderr, "Discarding LOAD with no media item\n");
            goto discard;
        }
        cast_msg.namespace_ = MEDIA_NS;
        n = snprintf(NULL, 0, LOAD_PAYLOAD, cs->requestId, (*msgQueueItem)->data->items[0]);
        cast_msg.destination_id = cs->receiverId;
        cast_msg.payload_utf8 = malloc(n+1);
        sprintf(cast_msg.payload_utf8, LOAD_PAYLOAD, cs->requestId, (*msgQueueItem)->data->items[0]);
        cs->requestId++;
        break;
    case QUEUE_INSERT:
        if ((*msgQueueItem)->data == NULL ||
                (*msgQueueItem)->data->size < 2 ||
                (*msgQueueItem)->data->items == NULL) {
            fprintf(stderr, "Discarding QUEUE_INSERT with fewer than two media items\n");
            goto discard;
        }
        cast_msg.namespace_ = MEDIA_NS;
        char *mediaItem = NULL;
        for (int i = 1; i < (*msgQueueItem)->data->size; i++) {
            if ((*msgQueueItem)->data->items[i] == NULL) {
                fprintf(stderr, "Discarding QUEUE_INSERT with a missing media item\n");
                free(mediaItem);
                goto discard;
            }
            n = snprintf(NULL, 0, MEDIA_ITEM, (*msgQueueItem)->data->items[i], "true", 0, 0);
            if (mediaItem == NULL) {
                mediaItem = malloc(n+1);
                if (mediaItem == NULL) {
                    fprintf(stderr, "Failed to allocate queue media item\n");
                    goto discard;
                }
                snprintf(mediaItem, n+1, MEDIA_ITEM,
                        (*msgQueueItem)->data->items[i], "true", 0, 0);
            } else {
                size_t mediaItemLen = strlen(mediaItem);
                char *tmp = malloc(mediaItemLen + n + 2);
                char *newItem = malloc(n+1);
                if (tmp == NULL || newItem == NULL) {
                    fprintf(stderr, "Failed to allocate queue media items\n");
                    free(tmp);
                    free(newItem);
                    free(mediaItem);
                    goto discard;
                }
                snprintf(newItem, n+1, MEDIA_ITEM,
                        (*msgQueueItem)->data->items[i], "true", 0, 0);
                snprintf(tmp, mediaItemLen + n + 2, "%s,%s",
                        mediaItem, newItem);
                free(mediaItem);
                free(newItem);
                mediaItem = tmp;
            }
        }
        n = snprintf(NULL, 0, QUEUE_INSERT_PAYLOAD,
                cs->requestId, mediaItem, cs->mediaStatus.mediaSessionId, 0, "true");
        cast_msg.destination_id = cs->receiverId;
        cast_msg.payload_utf8 = malloc(n+1);
        sprintf(cast_msg.payload_utf8, QUEUE_INSERT_PAYLOAD,
                cs->requestId, mediaItem, cs->mediaStatus.mediaSessionId, 0, "true");
        cs->requestId++;
        free(mediaItem);
        break;
    case STOP:
        cast_msg.namespace_ = MEDIA_NS;
        n = snprintf(NULL, 0, STOP_PAYLOAD, cs->requestId, cs->mediaStatus.mediaSessionId);
        cast_msg.destination_id = cs->receiverId;
        cast_msg.payload_utf8 = malloc(n+1);
        sprintf(cast_msg.payload_utf8, STOP_PAYLOAD, cs->requestId, cs->mediaStatus.mediaSessionId);
        cs->requestId++;
        break;
    case PAUSE:
        cast_msg.namespace_ = MEDIA_NS;
        n = snprintf(NULL, 0, PAUSE_PAYLOAD, cs->requestId, cs->mediaStatus.mediaSessionId);
        cast_msg.destination_id = cs->receiverId;
        cast_msg.payload_utf8 = malloc(n+1);
        sprintf(cast_msg.payload_utf8, PAUSE_PAYLOAD, cs->requestId, cs->mediaStatus.mediaSessionId);
        cs->requestId++;
        break;
    case PLAY:
        cast_msg.namespace_ = MEDIA_NS;
        n = snprintf(NULL, 0, PLAY_PAYLOAD, cs->requestId, cs->mediaStatus.mediaSessionId);
        cast_msg.destination_id = cs->receiverId;
        cast_msg.payload_utf8 = malloc(n+1);
        sprintf(cast_msg.payload_utf8, PLAY_PAYLOAD, cs->requestId, cs->mediaStatus.mediaSessionId);
        cs->requestId++;
        break;
    case SET_VOLUME:
        cast_msg.namespace_ = RECEIVER_NS;
        n = snprintf(NULL, 0, SET_VOLUME_PAYLOAD, cs->requestId,
                (float)(cs->mediaStatus.volume.level));
        cast_msg.destination_id = DEFAULT_DESTINATION_ID;
        cast_msg.payload_utf8 = malloc(n+1);
        sprintf(cast_msg.payload_utf8, SET_VOLUME_PAYLOAD, cs->requestId,
            (float)(cs->mediaStatus.volume.level));
        cs->requestId++;
        break;
    case QUEUE_NEXT:
        cast_msg.namespace_ = MEDIA_NS;
        n = snprintf(NULL, 0, QUEUE_NEXT_PAYLOAD, cs->requestId,
                cs->mediaStatus.mediaSessionId);
        cast_msg.destination_id = cs->receiverId;
        cast_msg.payload_utf8 = malloc(n+1);
        sprintf(cast_msg.payload_utf8, QUEUE_NEXT_PAYLOAD, cs->requestId,
                cs->mediaStatus.mediaSessionId);
        cs->requestId++;
        break;
    case QUEUE_PREV:
        cast_msg.namespace_ = MEDIA_NS;
        n = snprintf(NULL, 0, QUEUE_PREV_PAYLOAD, cs->requestId,
                cs->mediaStatus.mediaSessionId);
        cast_msg.destination_id = cs->receiverId;
        cast_msg.payload_utf8 = malloc(n+1);
        sprintf(cast_msg.payload_utf8, QUEUE_PREV_PAYLOAD, cs->requestId,
                cs->mediaStatus.mediaSessionId);
        cs->requestId++;
        break;
    default:
        break;
    }
    cast_msg.protocol_version = API__CAST_MESSAGE__PROTOCOL_VERSION__CASTV2_1_0;
    cast_msg.payload_type = API__CAST_MESSAGE__PAYLOAD_TYPE__STRING;
    print_log("%s -> %s %s\n\r", cast_msg.source_id, cast_msg.destination_id, cast_msg.payload_utf8);
    size_t size = api__cast_message__get_packed_size(&cast_msg);
   
    (*msgItem) = (struct MessageItem*)calloc(1, sizeof(struct MessageItem));
    if ((*msgItem) == NULL) {
        fprintf(stderr, "calloc error for MessageItem\n\r");
        goto end;
    }
    (*msgItem)->type = (*msgQueueItem)->type;
    (*msgItem)->requestId = requestId;
    (*msgItem)->msg = malloc(size+4);
    if ((*msgItem)->msg == NULL) {
        fprintf(stderr, "malloc error for MessageItem->msg\n\r");
        goto end;
    }
    *(uint32_t*)((*msgItem))->msg = htonl(size);
    api__cast_message__pack(&cast_msg, &((*msgItem))->msg[4]);
    (*msgItem)->msgLen = size+4;
    retval = (*msgQueueItem)->waitFor;
discard:
    if ((*msgQueueItem)->next != NULL) {
        struct MessageQueueItem *tmp = (*msgQueueItem)->next;
        free((*msgQueueItem));
        (*msgQueueItem) = tmp;
    } else {
        free((*msgQueueItem));
        (*msgQueueItem) = NULL;
    }
end:
    free(cast_msg.payload_utf8);
    return retval;
}

void
queueMessage(struct MessageQueueItem **item, enum CastMessageType msgType,
        struct MessageData *data, enum CastMessageType waitFor)
{
    if (*item == NULL) {
        (*item) = (struct MessageQueueItem*)calloc(1, sizeof(struct MessageQueueItem));
        if ((*item) == NULL) {
            fprintf(stderr, "calloc error for MessageQueueItem\n\r");
            return;
        }
        (*item)->type = msgType;
        (*item)->waitFor = waitFor;
        if (data != NULL)
            (*item)->data = data;
        (*item)->next = NULL;
    } else {
        struct MessageQueueItem *tmp = (*item);
        while(tmp->next != NULL) {
            tmp = tmp->next;
        }
        tmp->next = (struct MessageQueueItem*)calloc(1, sizeof(struct MessageQueueItem));
        if (tmp->next == NULL) {
            fprintf(stderr, "calloc error for MessageQueueItem->next\n\r");
            return;
        }
        tmp->next->type = msgType;
        tmp->next->waitFor = waitFor;
        if (data != NULL)
            tmp->next->data = data;
        tmp->next->next = NULL;
    }
    print_log("Queued message of type %d\n\r", msgType);
}

