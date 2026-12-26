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
#include "soap.h"
#include "dlna.h"
#include "items.h"
#include "queue.h"

#define MAX_CAST_FRAME_SIZE (16U * 1024U * 1024U)
#define MAX_CAST_BUFFER_SIZE (MAX_CAST_FRAME_SIZE + 4096U)
#define WAIT_FOR_TYPE_TIMEOUT_MS 5000
#define POLL_FD 5

static struct DeviceQueue device_queue;
static struct Queue queue;

struct ItemsContainer *items_chromecast;
struct ItemsContainer *items_dlnadevice;

int efd;

int
main(int argc, char *argv[])
{
    const struct ChromecastDevice *current_device = NULL;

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
    struct Device *curr_dev = NULL;
    struct Device *curr_soap_dev = NULL;
    struct DeviceLocation *curr_dev_loc = NULL;

    init_items_container(&items_chromecast, 10);
    init_items_container(&items_dlnadevice, 10);

    pthread_create(&interactive_id, NULL, interactive, NULL);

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
    fds[4].fd = -1;
    fds[4].events = POLLIN;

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

    init_avahi_client(print_device_cb);

    for (;;) {
        bool receivedWaitForType = false;

        int pollResult = poll(fds, 5, 500);
        if (pollResult == -1) {
            error("poll error\n\r");
            goto end;
        }

        poll_avahi_client();

        if ((ssl == NULL) && (bio != NULL) && (current_device != NULL) &&
                (fds[0].revents & (POLLOUT | POLLERR | POLLHUP | POLLNVAL))) {
            info("Socket ready for writing...\n\r");
            info("SSL is not connected yet. Attempting to create SSL connection...\n\r");
            ssl = create_ssl_connection(&bio, current_device->address);
            if (ssl == NULL) {
                error("Failed to create SSL connection\n\r");
                fds[0].fd = -1;
                fds[0].events = 0;
                clock_gettime(CLOCK_MONOTONIC, &connectStart);
            } else {
                info("SSL connection established successfully\n\r");
                fds[0].events = POLLIN;
                // set_connected_chdev();
                // queueMessage(&msgQueueItem, CONNECT, NULL, NONE);
                // queueMessage(&msgQueueItem, LAUNCH, NULL, RECEIVER_STATUS);
                // queueMessage(&msgQueueItem, CONNECT, NULL, NONE);
                // queueMessage(&msgQueueItem, GET_MEDIA_STATUS, NULL, NONE);
            }
        }

        if (ssl != NULL && (fds[0].revents & POLLIN)) {
            if (SSL_read_ex(ssl, buf, sizeof(buf), &readbytes) <= 0) {
                continue;
            }

            if (readbytes > MAX_CAST_BUFFER_SIZE - rxlen) {
                error("Cast receive buffer exceeded its limit\n\r");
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
                    error("Failed to reallocate Cast receive buffer\n\r");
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
                    error("Cast frame exceeds the maximum size\n\r");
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
                    error("Timed out waiting for %s; continuing queued commands\n\r",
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
                case (char)'u':
                    ssdp_sock = start_discover_services();
                    fds[2].fd = ssdp_sock;
                    break;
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
                    if (((signal >> 8) & 0xFFFF) == 0xFFFF) {
                        if ((items_chromecast->content == NULL) ||
                            (items_chromecast->content[(int)(signal & 0xF)] == NULL)) {
                            break;
                        }
                        current_device = (struct ChromecastDevice*)items_chromecast->content[(int)(signal & 0xF)]->data;
                        if (current_device == NULL) {
                            break;
                        }
                        if (ssl != NULL) {
                            queueMessage(&msgQueueItem, CLOSE, NULL, NONE);
                            deinit_ssl_connection(ssl);
                            ssl = NULL;
                            BIO_free(bio);
                        }
                    } else if (((signal >> 8) & 0xFFFF) == 0xAAAA) {
                        curr_soap_dev = get_dlna_device_by_id((int)(signal & 0xF));
                        if (curr_soap_dev == NULL) {
                            break;
                        }
                        debug("Selected DLNA device: %s\n\r", curr_soap_dev->name);
                        fds[4].fd = send_soap_request(curr_soap_dev);
                    }
                    break;
            }
        }

        /* Multicast SSDP discovery */
        if (fds[2].revents & POLLIN) {
            struct DeviceLocation *device_location = discover_services(ssdp_sock);
            if (device_location == NULL) {
                error("Failed to discover services\n\r");
            } else {
                queue_data(&queue, (void*)device_location);
            }
            // struct Device *new_device = NULL;
            // if (discover_services(ssdp_sock, &new_device) < 0) {
            //     error("Failed to discover services\n\r");
            // } else {
            //     queue_device(&device_queue, new_device);
            // }
        }

        if ((fds[4].revents & POLLIN) && curr_soap_dev) {
            debug("Receiving response for Device: %s\n\r",
                curr_soap_dev ? curr_soap_dev->ipaddr : "unknown");
            int rv = parse_soap_response(fds[4].fd, &curr_soap_dev,
                show_items);
            if (rv < 0) {
                fds[4].fd = -1;
                curr_soap_dev = NULL;
            } else if (rv == 0) {
                debug("SOAP response fully received for Device: %s\n\r",
                    curr_soap_dev ? curr_soap_dev->ipaddr : "unknown");
                curr_soap_dev = NULL;
            }
        }

        /* Receive service XML */
        if ((fds[3].revents & POLLIN) && curr_dev_loc) {
            debug("Receiving service XML for Device: %s\n\r",
                curr_dev_loc ? curr_dev_loc->ipaddr : "unknown");
            int rv = get_service_data_xml(fds[3].fd);
            if (rv < 0) {
                fds[3].fd = -1;
                curr_dev_loc = NULL;
            } else if (rv == 0) {
                print_dlna_cb();
                // debug("Device name: %s\n\r", curr_dev->name);
                curr_dev_loc = NULL;
            }
        }

        /* timer 0.5 sec */
        // clock_gettime(CLOCK_MONOTONIC, &end);
        // elapsed = ((end.tv_sec - start.tv_sec) * 1000) +
        //         ((end.tv_nsec - start.tv_nsec) / 1e6);
        // if ((elapsed >= 500) && (device_queue.count > 0) &&
        //         (curr_dev == NULL)) {
        //     clock_gettime(CLOCK_MONOTONIC, &start);
        //     debug("Non updated devices: %d\n\r", device_queue.count);
        //     curr_dev = dequeue_device(&device_queue);
        //     if (curr_dev != NULL) {
        //         debug("Getting service data for device: %s\n\r", curr_dev->ipaddr);
        //         fds[3].fd = get_service_data(curr_dev);
        //     }
        // }
        clock_gettime(CLOCK_MONOTONIC, &end);
        elapsed = ((end.tv_sec - start.tv_sec) * 1000) +
                ((end.tv_nsec - start.tv_nsec) / 1e6);
        if ((elapsed >= 500) && (queue.count > 0) &&
                (curr_dev_loc == NULL)) {
            clock_gettime(CLOCK_MONOTONIC, &start);
            debug("Non updated devices: %d\n\r", queue.count);
            curr_dev_loc = (struct DeviceLocation*)dequeue_data(&queue);
            if (curr_dev_loc != NULL) {
                debug("Getting service data for device: %s\n\r", curr_dev_loc->ipaddr);
                fds[3].fd = get_service_data(curr_dev_loc);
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
        error("Failed reading remaining data\n\r");
        goto end;
    }

    ret = SSL_shutdown(ssl);
    if (ret < 1) {
        error("Error shutting down\n\r");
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
    deinit_items_container(&items_chromecast);
    deinit_items_container(&items_dlnadevice);
    pthread_join(interactive_id, NULL);
    return res;
}
