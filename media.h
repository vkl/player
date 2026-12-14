#ifndef _MEDIA_H_
#define _MEDIA_H_

#include "cast_control.h"

char *media1[1] = {
    "{"
    "\"contentId\":\"http://radio.4duk.ru/4duk128.mp3\","
    "\"streamType\":\"BUFFERED\","
    "\"contentType\":\"audio/mp3\""
    "}"
};
char *media2[1] = {
    "{"
    "\"contentId\":\"http://hermitage.hostingradio.ru/hermitage128.mp3\","
    "\"streamType\":\"BUFFERED\","
    "\"contentType\":\"audio/mp3\""
    "}"
};
char *media3[3] = {
    "{"
    "\"contentId\":\"http://192.168.1.33:50002/m/NDLNA/3.m4a\","
    "\"streamType\":\"BUFFERED\","
    "\"contentType\":\"audio/m4a\""
    "}",
    "{"
    "\"contentId\":\"http://192.168.1.33:50002/m/NDLNA/4.m4a\","
    "\"streamType\":\"BUFFERED\","
    "\"contentType\":\"audio/m4a\""
    "}",
    "{"
    "\"contentId\":\"http://192.168.1.33:50002/m/NDLNA/5.m4a\","
    "\"streamType\":\"BUFFERED\","
    "\"contentType\":\"audio/m4a\""
    "}"
};

int init_media(const char *path, struct MessageData **data, size_t *count);
void deinit_media(struct MessageData **data, size_t count);

#endif
