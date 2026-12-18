#include <arpa/inet.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/poll.h>
#include <time.h>
#include <unistd.h>

#include "avahi.h"
#include "cast_control.h"
#include "cli.h"
#include "media.h"
#include "tls.h"
#include "ssdp.h"

#define MAX_CAST_FRAME_SIZE (16U * 1024U * 1024U)
#define MAX_CAST_BUFFER_SIZE (MAX_CAST_FRAME_SIZE + 4096U)
#define WAIT_FOR_TYPE_TIMEOUT_MS 5000
#define POLL_FD 4

int efd;

static void
usage()
{
    fprintf(stderr, "Usage: player <hostname> <port> --data <url>\n");
    fprintf(stderr, "  <hostname> - The hostname or IP address of the Cast device\n");
    fprintf(stderr, "  <port>     - The port number of the Cast device\n");
    fprintf(stderr, "  --data     - The URL of the media to play\n");
}

int
main(int argc, char *argv[])
{
    // if (argc != 5) {
    //     usage();
    //     return EXIT_FAILURE;
    // }

    // const char *hostname = NULL; //argv[1];
    // const char *port = NULL; //argv[2];
    const struct ChromecastDevice *current_device = NULL;

    // if (strcmp(argv[3], "--data") != 0) {
        // usage();
        // return EXIT_FAILURE;
    // }
    // const char *data_url = argv[4];

    BIO *bio = NULL;
    SSL *ssl = NULL;
    int res = EXIT_FAILURE;
    int ret;
    int timeout_connection = 5;
    efd = eventfd(0, 0);
    pthread_t interactive_id = 0;
    struct MessageItem *msgItem = NULL;
    struct MessageQueueItem *msgQueueItem = NULL;
    struct MessageQueueItem *curr;
    struct MessageQueueItem *tmp;
    uint8_t *rxbuf = NULL;
    size_t rxlen = 0;
    size_t rxcap = 0;
    struct MessageData *data = NULL;
    size_t written;
    uint8_t buf[4096];
    size_t readbytes;
    struct pollfd fds[POLL_FD];
    int sock, ssdp_sock;
    size_t mediacount = 0;
    struct timespec connectStart;

    // init_media(data_url, &data, &mediacount);
    // if (data == NULL) {
    //     fprintf(stderr, "Failed to initialize media data\n\r");
    //     goto end;
    // }

    pthread_create(&interactive_id, NULL, interactive, NULL);


    // sleep(1);

    // print_log("this is the 1st log\n\r");
    // sleep(1);
    // print_log("this is the 2st log\n\r");
    // sleep(1);
    // print_log("this is the 3st log\n\r");
    // sleep(1);
    // print_log("this is the 4st log\n\r");
    // sleep(1);
    // print_log("this is the 5st log\n\r");
    // sleep(1);
    // print_log("this is the 6st log\n\r");
    // sleep(1);
    // print_log("this is the 7st log\n\r");
    // sleep(1);
    // print_log("this is the 8st log\n\r");
    // sleep(1);
    // print_log("this is the 9st log\n\r");
    // sleep(1);
    // print_log("this is the 10st log\n\r");
    // sleep(1);
    // print_log("this is the 11st log\n\r");
    // sleep(1);
    // print_log("this is the 12st log\n\r");
    // sleep(1);
    // print_log("this is the 13st log\n\r");
    // sleep(1);
    // print_log("this is the 14st log\n\r");
    // sleep(1);
    // print_log("this is the 15st log\n\r");
    // sleep(1);
    // print_log("this is the 16st log\n\r");
    // sleep(1);
    // print_log("this is the 17st log\n\r");
    // sleep(1);
    // print_log("this is the 18st log\n\r");
    // sleep(1);
    // print_log("this is the 19st log\n\r");
    // sleep(1);
    // print_log("this is the 20st log\n\r");
    // sleep(1);

    // goto end;
    bio = NULL; // create_socket_bio(hostname, port, AF_INET);
    sock = -1; // bio == NULL ? -1 : BIO_get_fd(bio, NULL);
    clock_gettime(CLOCK_MONOTONIC, &connectStart);
    ssdp_sock = start_discover_services();
    fds[0].fd = sock;
    fds[0].events = bio == NULL ? 0 : POLLIN | POLLOUT;
    fds[1].fd = efd;
    fds[1].events = POLLIN;
    fds[2].fd = ssdp_sock;
    fds[2].events = POLLIN;
    fds[3].fd = -1;
    fds[3].events = POLLIN;

    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    long long elapsed = 0;
    struct CastState cs = {
        .senderId = DEFAULT_SOURCE_ID,
        .appId = APPMEDIA,
        .requestId = 1
    };
    strcpy(cs.receiverId, DEFAULT_DESTINATION_ID);

    enum CastMessageType waitForType = NONE;
    uint16_t waitForRequestId = 0;
    enum CastMessageType lastType = NONE;
    struct timespec waitStart;

    init_avahi_client();

    for (;;) {
        bool receivedWaitForType = false;

        int pollResult = poll(fds, 4, 500);
        if (pollResult == -1) {
            fprintf(stderr, "poll error\n\r");
            goto end;
        }

        poll_avahi_client();

        if ((ssl == NULL) && (bio != NULL) && (current_device != NULL) &&
                (fds[0].revents & (POLLOUT | POLLERR | POLLHUP | POLLNVAL))) {
            print_log("Socket ready for writing...\n\r");
            print_log("SSL is not connected yet. Attempting to create SSL connection...\n\r");
            ssl = create_ssl_connection(&bio, current_device->address);
            if (ssl == NULL) {
                fprintf(stderr, "Failed to create SSL connection\n\r");
                fds[0].fd = -1;
                fds[0].events = 0;
                clock_gettime(CLOCK_MONOTONIC, &connectStart);
            } else {
                print_log("SSL connection established successfully\n\r");
                fds[0].events = POLLIN;
                queueMessage(&msgQueueItem, CONNECT, NULL, NONE);
                queueMessage(&msgQueueItem, LAUNCH, NULL, RECEIVER_STATUS);
                queueMessage(&msgQueueItem, CONNECT, NULL, NONE);
                queueMessage(&msgQueueItem, GET_MEDIA_STATUS, NULL, NONE);
            }
        }

        if (ssl != NULL && (fds[0].revents & POLLIN)) {
            if (SSL_read_ex(ssl, buf, sizeof(buf), &readbytes) <= 0) {
                continue;
            }

            if (readbytes > MAX_CAST_BUFFER_SIZE - rxlen) {
                fprintf(stderr, "Cast receive buffer exceeded its limit\n\r");
                goto end;
            }

            size_t required = rxlen + readbytes;
            if (required > rxcap) {
                size_t newcap = rxcap == 0 ? sizeof(buf) : rxcap;
                while (newcap < required) {
                    if (newcap > MAX_CAST_BUFFER_SIZE / 2) {
                        newcap = MAX_CAST_BUFFER_SIZE;
                        break;
                    }
                    newcap *= 2;
                }
                uint8_t *newbuf = realloc(rxbuf, newcap);
                if (newbuf == NULL) {
                    fprintf(stderr, "Failed to reallocate Cast receive buffer\n\r");
                    goto end;
                }
                rxbuf = newbuf;
                rxcap = newcap;
            }
            memcpy(rxbuf + rxlen, buf, readbytes);
            rxlen = required;

            while (rxlen >= 4) {
                uint32_t frameLen = ((uint32_t)rxbuf[0] << 24) |
                        ((uint32_t)rxbuf[1] << 16) |
                        ((uint32_t)rxbuf[2] << 8) | (uint32_t)rxbuf[3];
                if (frameLen > MAX_CAST_FRAME_SIZE) {
                    fprintf(stderr, "Cast frame exceeds the maximum size\n\r");
                    goto end;
                }
                size_t frameSize = (size_t)frameLen + 4;
                if (rxlen < frameSize) {
                    break;
                }

                lastType = processData(&msgQueueItem, &msgItem, &cs, rxbuf, frameSize);
                if (waitForType != NONE && lastType == waitForType &&
                        cs.lastResponseRequestId == waitForRequestId) {
                    receivedWaitForType = true;
                }
                memmove(rxbuf, rxbuf + frameSize, rxlen - frameSize);
                rxlen -= frameSize;
            }
        }

        if (waitForType != NONE) {
            if (receivedWaitForType) {
                waitForType = NONE;
            } else {
                long long waitElapsed =
                        ((end.tv_sec - waitStart.tv_sec) * 1000) +
                        ((end.tv_nsec - waitStart.tv_nsec) / 1e6);
                if (waitElapsed >= WAIT_FOR_TYPE_TIMEOUT_MS) {
                    fprintf(stderr, "Timed out waiting for %s; continuing queued commands\n\r",
                            TYPE_TO_STR(waitForType));
                    waitForType = NONE;
                }
            }
        }

        if (ssl != NULL && (fds[0].revents & POLLOUT) && waitForType == NONE) {
            waitForType = sendMessage(&msgQueueItem, &msgItem, &cs);
            if (waitForType != NONE) {
                if (msgItem != NULL) {
                    waitForRequestId = msgItem->requestId;
                    clock_gettime(CLOCK_MONOTONIC, &waitStart);
                } else {
                    waitForType = NONE;
                }
            }
            if (msgItem != NULL) {
                SSL_write_ex(ssl, msgItem->msg, msgItem->msgLen, &written);
                free(msgItem->msg);
                free(msgItem);
                msgItem = NULL;
            }
            fds[0].events &= ~POLLOUT;
        }

        /* Handle user input. */
        if (fds[1].revents & POLLIN) {
            uint64_t signal = 0;
            read(efd, &signal, sizeof(signal));
            if (signal == (char)'q') {
                goto end;
            }
            // if (ssl == NULL) {
                // printf("SSL is not connected yet. Cannot process user input.\n\r");
                // continue;
            // }
            switch (signal) {
                case (char)'x':
                    queueMessage(&msgQueueItem, CLOSE, NULL, NONE);
                    queueMessage(&msgQueueItem, GET_STATUS, NULL, NONE);
                    break;
                // case (char)'c':
                //     queueMessage(&msgQueueItem, CONNECT, NULL, NONE);
                //     queueMessage(&msgQueueItem, LAUNCH, NULL, RECEIVER_STATUS);
                //     queueMessage(&msgQueueItem, CONNECT, NULL, NONE);
                //     queueMessage(&msgQueueItem, GET_MEDIA_STATUS, NULL, NONE);
                //     break;
                case (char)'s':
                    queueMessage(&msgQueueItem, STOP, NULL, NONE);
                    break;
                case (char)'i':
                    queueMessage(&msgQueueItem, QUEUE_NEXT, NULL, NONE);
                    break;
                case (char)'o':
                    queueMessage(&msgQueueItem, QUEUE_PREV, NULL, NONE);
                    break;
                case (char)'p':
                    if (cs.mediaStatus.playerState == PLAYING) {
                        queueMessage(&msgQueueItem, PAUSE, NULL, NONE);
                    } else if (cs.mediaStatus.playerState == PAUSED) {
                        queueMessage(&msgQueueItem, PLAY, NULL, NONE);
                    }
                    break;
                case (char)'m':
                    queueMessage(&msgQueueItem, GET_MEDIA_STATUS, NULL, NONE);
                    break;
                case (char)'+':
                    cs.mediaStatus.volume.level += 0.05;
                    queueMessage(&msgQueueItem, SET_VOLUME, NULL, NONE);
                    break;
                case (char)'-':
                    cs.mediaStatus.volume.level -= 0.05;
                    queueMessage(&msgQueueItem, SET_VOLUME, NULL, NONE);
                    break;
                default:
                    if (signal >= '0' && signal <= '9') {
                        current_device = get_chromecast_device((char)signal - '0');
                        if (current_device == NULL) {
                            print_log("no such chromecast device [%c]\n\r", (unsigned char)signal);
                        } else {
                            print_log("select chromcast device: %s\n\r", current_device->address);
                        }
                    }
                    // if (signal >= '0' && signal <= '9') {
                    //     if (data == NULL) {
                    //         fprintf(stderr, "Media data is not initialized\n\r");
                    //         break;
                    //     }
                    //     size_t index = (size_t)((char)signal - '0');
                    //     if (index >= mediacount) {
                    //         fprintf(stderr,
                    //                 "Invalid media index: %c\n\r", (char)signal);
                    //         break;
                    //     }
                    //     struct MessageData *selectedData = &data[index];
                    //     queueMessage(&msgQueueItem, LOAD,
                    //             selectedData,
                    //             (selectedData->size > 1) ? MEDIA_STATUS : NONE);
                    //     if (selectedData->size > 1) {
                    //         printf("Queueing additional media items for index: %c\n\r", (char)signal);
                    //         queueMessage(&msgQueueItem,
                    //                 QUEUE_INSERT,
                    //                 selectedData, NONE);
                    //     }
                    // }
                    break;
            }
        }

        if (fds[2].revents & POLLIN) {
            // printf("Received SSDP event, discovering services...\n\r");
            fds[3].fd = discover_services(ssdp_sock);
            // fds[3].fd = get_service_data(0);
        }

        if (fds[3].revents & POLLIN) {
            // printf("Receive service XML\n\r");
            if (!get_service_data_xml(fds[3].fd)) {
                fds[3].fd = -1;
            }
        }

        if ((ssl == NULL) && (current_device != NULL)) {
            clock_gettime(CLOCK_MONOTONIC, &end);
            elapsed = ((end.tv_sec - connectStart.tv_sec) * 1000) +
                    ((end.tv_nsec - connectStart.tv_nsec) / 1e6);
            if (elapsed >= timeout_connection * 1000LL) {
                if (bio != NULL) {
                    BIO_free(bio);
                }
                char port[10];
                snprintf(port, 10, "%d", current_device->port);
                bio = create_socket_bio(current_device->address,
                    port, AF_INET);
                sock = bio == NULL ? -1 : BIO_get_fd(bio, NULL);
                fds[0].fd = sock;
                fds[0].events = bio == NULL ? 0 : POLLIN | POLLOUT;
                clock_gettime(CLOCK_MONOTONIC, &connectStart);
            }
            continue;
        }

        if (ssl != NULL) {
            /* Send a heartbeat every four seconds. */
            clock_gettime(CLOCK_MONOTONIC, &end);
            elapsed = ((end.tv_sec - start.tv_sec) * 1000) +
                    ((end.tv_nsec - start.tv_nsec) / 1e6);
            if (elapsed >= 4000) {
                queueMessage(&msgQueueItem, PING, NULL, NONE);
                clock_gettime(CLOCK_MONOTONIC, &start);
            }
        }

        /* Enable socket writes while messages are queued. */
        if (msgQueueItem != NULL && waitForType == NONE) {
            fds[0].events |= POLLOUT;
        } else {
            fds[0].events &= ~POLLOUT;
        }
    }

    if (SSL_get_error(ssl, 0) != SSL_ERROR_ZERO_RETURN) {
        fprintf(stderr, "Failed reading remaining data\n\r");
        goto end;
    }

    ret = SSL_shutdown(ssl);
    if (ret < 1) {
        fprintf(stderr, "Error shutting down\n\r");
        goto end;
    }

    res = EXIT_SUCCESS;

end:
    free(rxbuf);
    curr = msgQueueItem;    
    while (curr) {
        tmp = curr;
        curr = curr->next;
        free(tmp);
    }
    deinit_avahi_client();
    stop_discover_services(ssdp_sock);
    deinit_ssl_connection(ssl);
    BIO_free(bio);
    deinit_media(&data, mediacount);
    deinit_device();
    pthread_join(interactive_id, NULL);
    return res;
}
