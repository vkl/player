#include <linux/limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <avahi-client/client.h>
#include <avahi-client/lookup.h>
#include <avahi-common/simple-watch.h>
#include <avahi-common/malloc.h>
#include <avahi-common/error.h>

#include "cli.h"
#include "avahi.h"

#define AVAHI_RESOURCE_TYPE "_googlecast._tcp"

static void resolve_callback(
    AvahiServiceResolver *r,
    AVAHI_GCC_UNUSED AvahiIfIndex interface,
    AVAHI_GCC_UNUSED AvahiProtocol protocol,
    AvahiResolverEvent event,
    const char *name,
    const char *type,
    const char *domain,
    const char *host_name,
    const AvahiAddress *address,
    uint16_t port,
    AvahiStringList *txt,
    AvahiLookupResultFlags flags,
    AVAHI_GCC_UNUSED void* userdata);
static void client_callback(AvahiClient *c, AvahiClientState state,
    AVAHI_GCC_UNUSED void * userdata);
static void browse_callback(
    AvahiServiceBrowser *b,
    AvahiIfIndex interface,
    AvahiProtocol protocol,
    AvahiBrowserEvent event,
    const char *name,
    const char *type,
    const char *domain,
    AVAHI_GCC_UNUSED AvahiLookupResultFlags flags,
    void* userdata);

static void add_chromecast_device(const char *host, const char *address,
    const uint16_t port, const char *txt);
static void deinit_chromecast_device();

static AvahiSimplePoll *simple_poll = NULL;
static AvahiClient *client = NULL;
static AvahiServiceBrowser *sb = NULL;

static struct ChromecastDevice *chromecast_device;

static event_cb add_device_event_cb;

void
poll_avahi_client()
{
    if (simple_poll == NULL) {
        goto out;
    }
    avahi_simple_poll_iterate(simple_poll, 100);
out:
    return;
}

void
deinit_avahi_client()
{
    if (sb) {
        avahi_service_browser_free(sb);
        sb = NULL;
    }
    if (client) {
        avahi_client_free(client);
        client = NULL;
    }
    if (simple_poll) {
        avahi_simple_poll_free(simple_poll);
        simple_poll = NULL;
    }
    deinit_chromecast_device();
}

void
init_avahi_client(event_cb cb)
{
    int error;

    add_device_event_cb = cb;

    /* Allocate main loop object */
    if (!(simple_poll = avahi_simple_poll_new())) {
        error("Failed to create simple poll object.\n\r");
        goto fail;
    }
    /* Allocate a new client */
    client = avahi_client_new(avahi_simple_poll_get(simple_poll),
        0,
        client_callback,
        NULL, &error);
    /* Check wether creating the client object succeeded */
    if (!client) {
        error("Failed to create client: %s\n\r",
            avahi_strerror(error));
        goto fail;
    }
    /* Create the service browser */
    if (!(sb = avahi_service_browser_new(client,
            AVAHI_IF_UNSPEC,
            AVAHI_PROTO_INET,
            AVAHI_RESOURCE_TYPE,
            NULL,
            0,
            browse_callback,
            client))) {
        error("Failed to create service browser: %s\n\r",
            avahi_strerror(avahi_client_errno(client)));
        goto fail;
    }
    goto done;

fail:
    deinit_avahi_client();
done:
    return;
}

static void
browse_callback(
    AvahiServiceBrowser *b,
    AvahiIfIndex interface,
    AvahiProtocol protocol,
    AvahiBrowserEvent event,
    const char *name,
    const char *type,
    const char *domain,
    AVAHI_GCC_UNUSED AvahiLookupResultFlags flags,
    void* userdata)
{
    AvahiClient *c = userdata;
    assert(b);
    /* 
     * Called whenever a new services becomes available
     * on the LAN or is removed from the LAN
     */
    switch (event) {
        case AVAHI_BROWSER_FAILURE:
            error("(Browser) %s\n\r",
                avahi_strerror(avahi_client_errno(
                    avahi_service_browser_get_client(b))));
            // avahi_simple_poll_quit(simple_poll);
            return;
        case AVAHI_BROWSER_NEW:
            // error("(Browser) NEW: service '%s'"
            //     " of type '%s' in domain '%s'\n", name, type, domain);
            /* We ignore the returned resolver object. In the callback
               function we free it. If the server is terminated before
               the callback function is called the server will free
               the resolver for us. */
            if (!(avahi_service_resolver_new(c, interface,
                        protocol, name, type, domain,
                        AVAHI_PROTO_UNSPEC, 0,
                        resolve_callback, c)))
                error("Failed to resolve service '%s': %s\n\r",
                        name, avahi_strerror(avahi_client_errno(c)));
            break;
        case AVAHI_BROWSER_REMOVE:
            // error("(Browser) REMOVE: service"
            //     " '%s' of type '%s' in domain '%s'\n", name, type, domain);
            break;
        case AVAHI_BROWSER_ALL_FOR_NOW:
        case AVAHI_BROWSER_CACHE_EXHAUSTED:
            // error("(Browser) %s\n",
            //     event == AVAHI_BROWSER_CACHE_EXHAUSTED ?
            //         "CACHE_EXHAUSTED" : "ALL_FOR_NOW");
            break;
    }
}

static void
client_callback(AvahiClient *c, AvahiClientState state,
    AVAHI_GCC_UNUSED void * userdata)
{
    assert(c);
    /* Called whenever the client or server state changes */
    if (state == AVAHI_CLIENT_FAILURE) {
        error("Server connection failure: %s\n\r",
            avahi_strerror(avahi_client_errno(c)));
        avahi_simple_poll_quit(simple_poll);
    }
}

static void
resolve_callback(
    AvahiServiceResolver *r,
    AVAHI_GCC_UNUSED AvahiIfIndex interface,
    AVAHI_GCC_UNUSED AvahiProtocol protocol,
    AvahiResolverEvent event,
    const char *name,
    const char *type,
    const char *domain,
    const char *host_name,
    const AvahiAddress *address,
    uint16_t port,
    AvahiStringList *txt,
    AvahiLookupResultFlags flags,
    AVAHI_GCC_UNUSED void* userdata)
{
    assert(r);
    /* Called whenever a service has been resolved successfully or timed out */
    switch (event) {
        case AVAHI_RESOLVER_FAILURE:
            error("(Resolver) Failed to resolve"
                "service '%s' of type '%s' in domain '%s': %s\n\r",
                name, type, domain,
                avahi_strerror(avahi_client_errno(
                    avahi_service_resolver_get_client(r))));
            break;
        case AVAHI_RESOLVER_FOUND: {
            char a[AVAHI_ADDRESS_STR_MAX], *t;
            avahi_address_snprint(a, sizeof(a), address);
            t = avahi_string_list_to_string(txt);
            add_chromecast_device(host_name, a, port, t);
            avahi_free(t);
        }
    }
    avahi_service_resolver_free(r);
}

static void
deinit_chromecast_device()
{
    struct ChromecastDevice *current = chromecast_device;
    struct ChromecastDevice *tmp;
    while (current != NULL) {
        tmp = current->next;
        free(current);
        current = tmp;
    }
}


static void
add_chromecast_device(const char *host, const char *address,
    const uint16_t port, const char *txt)
{
    struct ChromecastDevice **slot = &chromecast_device;
    int id = 0, sz = 0;
    char *start, *stop;

    while (*slot != NULL) {
        struct ChromecastDevice *current = *slot;

        if (strcmp(current->host, host) == 0) {
            info("update chromcast device [%d]: %s %s %u\n\r",
                current->id, current->host, current->address, current->port);
            snprintf(current->address, sizeof(current->address), "%s", address);
            snprintf(current->txt, sizeof(current->txt), "%s", txt);
            current->port = port;

            start = strstr(txt, "fn=");
            if (start == NULL) {
                goto out;
            }
            stop = strstr(start, "\"");
            if (start == NULL) {
                goto out;
            }
            sz = stop - start - 3;
            if (sz <= 0) {
                goto out;
            }
            snprintf(current->name, sizeof(current->name),
                "%.*s", sz, start + 3);
            goto out;
        }

        id = current->id + 1;
        slot = &current->next;
    }

    struct ChromecastDevice *device = calloc(1, sizeof(*device));
    if (device == NULL) {
        error("memory error ChromecastDevice\n\r");
        goto out;
    }

    device->id = id;
    snprintf(device->host, sizeof(device->host), "%s", host);
    snprintf(device->address, sizeof(device->address), "%s", address);
    snprintf(device->txt, sizeof(device->txt), "%s", txt);
    start = strstr(txt, "fn=");
    if (start == NULL) {
        goto done;
    }
    stop = strstr(start, "\"");
    if (start == NULL) {
        goto done;
    }
    sz = stop - start - 3;
    if (sz <= 0) {
        goto done;
    }
    snprintf(device->name, sizeof(device->name),
        "%.*s", sz, start + 3);

done:
    device->port = port;
    *slot = device;
    info("add chromcast device [%d]: %s %s %s %u\n\r",
        device->id, device->name, device->host, device->address, device->port);
    info("%s\n\r", device->txt);
    if (add_device_event_cb != NULL) {
        add_device_event_cb();
    }

out:
    return;
}

const struct ChromecastDevice *
get_chromecast_device_by_id(int id)
{
    struct ChromecastDevice *current = chromecast_device;
    struct ChromecastDevice *ret = NULL;
    while (current != NULL) {
        if (current->id == id) {
            ret = current;
            goto out;
        }
        current = current->next;
    }
out:
    return ret;
}

const struct ChromecastDevice *
get_chromecast_device()
{
    return chromecast_device;
}
