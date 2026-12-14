#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "cjson/cJSON.h"
#include "cast_control.h"

static void free_media_data(struct MessageData *data, size_t count);

int
init_media(const char *path, struct MessageData **data, size_t *count)
{
    int ret = -1;
    char *text = NULL;
    FILE *fd = NULL;
    cJSON *json = NULL;
    struct MessageData *parsedData = NULL;
    size_t parsedCount = 0;

    if (data == NULL || count == NULL) {
        fprintf(stderr, "Media output pointers must not be NULL\n");
        return -1;
    }
    *data = NULL;
    *count = 0;

    fd = fopen(path, "rb");
    if (fd == NULL) {
        fprintf(stderr, "Failed to open media file: %s\n", path);
        goto out;
    }

    if (fseek(fd, 0, SEEK_END) != 0) {
        fprintf(stderr, "Failed to seek to end of media file: %s\n", path);
        goto out;
    }
    long fileSize = ftell(fd);
    if (fileSize < 0) {
        fprintf(stderr, "Failed to get size of media file: %s\n", path);
        goto out;
    }
    size_t fsz = (size_t)fileSize;
    if (fseek(fd, 0, SEEK_SET) != 0) {
        fprintf(stderr, "Failed to seek to start of media file: %s\n", path);
        goto out;
    }

    text = malloc(fsz + 1);
    if (text == NULL) {
        fprintf(stderr, "Failed to allocate memory for media file: %s\n", path);
        goto out;
    }
    size_t bytes_read = fread(text, 1, (size_t)fsz, fd);
    if (bytes_read != (size_t)fsz) {
        fprintf(stderr, "Failed to read media file: %s\n", path);
        goto out;
    }
    text[fsz] = '\0';
    json = cJSON_Parse(text);
    if (json == NULL) {
        const char *error_ptr = cJSON_GetErrorPtr();
        if (error_ptr != NULL) {
            fprintf(stderr, "Error parsing media file: %s\n", error_ptr);
        }
        goto out;
    }
    if (!cJSON_IsArray(json)) {
        fprintf(stderr, "Media file root must be an array: %s\n", path);
        goto out;
    }

    int arrayCount = cJSON_GetArraySize(json);
    if (arrayCount <= 0) {
        fprintf(stderr, "Media file has no playlists: %s\n", path);
        goto out;
    }
    parsedCount = (size_t)arrayCount;
    parsedData = calloc(parsedCount, sizeof(*parsedData));
    if (parsedData == NULL) {
        fprintf(stderr, "Failed to allocate playlist data\n");
        goto out;
    }

    for (size_t i = 0; i < parsedCount; i++) {
        cJSON *playlist = cJSON_GetArrayItem(json, i);
        cJSON *entries = cJSON_GetObjectItemCaseSensitive(playlist, "data");
        if (!cJSON_IsObject(playlist) || !cJSON_IsArray(entries)) {
            fprintf(stderr, "Invalid playlist format: 'data' is not an array\n");
            goto out;
        }
        int n = cJSON_GetArraySize(entries);
        if (n <= 0 || n > UINT16_MAX) {
            fprintf(stderr, "Invalid media item count in playlist %zu\n", i);
            goto out;
        }
        parsedData[i].size = (uint16_t)n;
        parsedData[i].items = calloc((size_t)n, sizeof(*parsedData[i].items));
        if (parsedData[i].items == NULL) {
            fprintf(stderr, "Failed to allocate media items for playlist %zu\n", i);
            goto out;
        }
        for (int j = 0; j < n; j++) {
            cJSON *entry = cJSON_GetArrayItem(entries, j);
            if (!cJSON_IsObject(entry)) {
                fprintf(stderr, "Invalid media item in playlist %zu\n", i);
                goto out;
            }
            parsedData[i].items[j] = cJSON_PrintUnformatted(entry);
            if (parsedData[i].items[j] == NULL) {
                fprintf(stderr, "Failed to serialize media item in playlist %zu\n", i);
                goto out;
            }
        }
    }

    *data = parsedData;
    *count = parsedCount;
    parsedData = NULL;
    ret = 0;

out:
    free(text);
    if (fd != NULL) {
        fclose(fd);
    }
    cJSON_Delete(json);
    free_media_data(parsedData, parsedCount);
    return ret;
}

void
deinit_media(struct MessageData **data, size_t count)
{
    if (data == NULL || *data == NULL) {
        return;
    }

    free_media_data(*data, count);
    *data = NULL;
}

static void
free_media_data(struct MessageData *data, size_t count)
{
    if (data == NULL) {
        return;
    }

    for (size_t i = 0; i < count; i++) {
        if (data[i].items != NULL) {
            for (uint16_t j = 0; j < data[i].size; j++) {
                cJSON_free(data[i].items[j]);
            }
        }
        free(data[i].items);
    }
    free(data);
}
