#ifndef _TLS_H
#define _TLS_H

#include <openssl/ssl.h>

typedef void (*wait_connection_cb)(void);

void wait_for_activity(SSL *ssl, int write);
int handle_io_failure(SSL *ssl, int res);
SSL *create_ssl_connection(BIO **bio, const char *hostname);
BIO *create_socket_bio(const char *hostname,
    const char *port, int family);
void deinit_ssl_connection(SSL *ssl);

#endif
