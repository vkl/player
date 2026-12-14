#include <stdio.h>
#include <sys/socket.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <unistd.h>

#include "tls.h"

static int print_err(const char *str, size_t len, void *u);

SSL *
create_ssl_connection(BIO **bio, const char *hostname)
{
    SSL_CTX *ctx = NULL;
    SSL *ssl = NULL;
    int timeout_connection = 5;
    int ret;

    if (bio == NULL || *bio == NULL) {
        fprintf(stderr, "Cannot create SSL connection without a BIO\n\r");
        return NULL;
    }

    ctx = SSL_CTX_new(TLS_client_method());
    if (ctx == NULL) {
        fprintf(stderr, "Failed to create the SSL_CTX\n\r");
        goto err;
    }

    SSL_CTX_set_verify(ctx, SSL_VERIFY_NONE, NULL);

    if (!SSL_CTX_set_default_verify_paths(ctx)) {
        fprintf(stderr, "Failed to set the default trusted certificate store\n\r");
        goto err;
    }

    if (!SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION)) {
        fprintf(stderr, "Failed to set the minimum TLS protocol version\n\r");
        goto err;
    }

    ssl = SSL_new(ctx);
    if (ssl == NULL) {
        fprintf(stderr, "Failed to create the SSL object\n\r");
        goto err;
    }

    SSL_set_bio(ssl, *bio, *bio);
    *bio = NULL;

    if (!SSL_set_tlsext_host_name(ssl, hostname)) {
        fprintf(stderr, "Failed to set the SNI hostname\n\r");
        goto err;
    }

    if (!SSL_set1_host(ssl, hostname)) {
        fprintf(stderr, "Failed to set the certificate verification hostname\n\r");
        goto err;
    }

    while ((ret = SSL_connect(ssl)) != 1) {
        if (handle_io_failure(ssl, ret) == 1) {
            continue; /* Retry */
        }
        printf("Failed to connect to server\n\r");
        goto err; /* Cannot retry: error */
    }

    goto out;

err:
    ERR_print_errors_cb(print_err, NULL);
    SSL_free(ssl);
    if (*bio != NULL) {
        BIO_free(*bio);
        *bio = NULL;
    }
    SSL_CTX_free(ctx);
    ssl = NULL;

out:

    return ssl;
}

void
deinit_ssl_connection(SSL *ssl)
{
    if (ssl == NULL) {
        return;
    }
    SSL_shutdown(ssl);
    SSL_CTX *ctx = SSL_get_SSL_CTX(ssl);
    SSL_free(ssl);
    SSL_CTX_free(ctx);
}

BIO *
create_socket_bio(const char *hostname, const char *port, int family)
{
    BIO *bio = NULL;
    int sock = -1;
    BIO_ADDRINFO *res;
    const BIO_ADDRINFO *ai = NULL;
    int ret;
    char host_port[strlen(hostname) + strlen(port) + 2];
    sprintf(host_port, "%s:%s", hostname, port);

    /*
     * Lookup IP address info for the server.
     */
    if (!BIO_lookup_ex(hostname, port,
                BIO_LOOKUP_CLIENT, family,
                SOCK_STREAM, 0,
                       &res)) {
        fprintf(stderr, "BIO_lookup_ex failed\n\r");
        ret = -1;
        goto out;
    }
    BIO_ADDRINFO_free(res);

    bio = BIO_new_connect(host_port);
    if (bio == NULL) {
        fprintf(stderr, "Failed to create connect BIO\n\r");
        goto out;
    }
    BIO_set_nbio(bio, 1);

    while ((ret = BIO_do_connect(bio)) <= 0) {
        // if (BIO_should_retry(bio)) {
        //     continue; /* Retry */
        // }
        if (ret <= 0) {
            fprintf(stderr, "BIO_do_connect failed\n\r");
            goto out;
        }
    }

out:
    return bio;
}

/* Helper function to create a BIO connected to the server */
BIO *
create_socket_bio2(const char *hostname, const char *port, int family)
{
    int sock = -1;
    BIO_ADDRINFO *res;
    const BIO_ADDRINFO *ai = NULL;
    BIO *bio;

    /*
     * Lookup IP address info for the server.
     */
    if (!BIO_lookup_ex(hostname, port,
                BIO_LOOKUP_CLIENT, family,
                SOCK_STREAM, 0,
                       &res))
        return NULL;

    /*
     * Loop through all the possible addresses for the server and find one
     * we can connect to.
     */
    for (ai = res; ai != NULL; ai = BIO_ADDRINFO_next(ai)) {
        /*
         * Create a TCP socket. We could equally use non-OpenSSL calls such
         * as "socket" here for this and the subsequent connect and close
         * functions. But for portability reasons and also so that we get
         * errors on the OpenSSL stack in the event of a failure we use
         * OpenSSL's versions of these functions.
         */
        sock = BIO_socket(BIO_ADDRINFO_family(ai),
                SOCK_STREAM, 0,
                BIO_SOCK_NONBLOCK);
        if (sock == -1)
            continue;

        /* Connect the socket to the server's address */
        if (!BIO_connect(sock, BIO_ADDRINFO_address(ai),
                BIO_SOCK_NODELAY)) {
            BIO_closesocket(sock);
            sock = -1;
            continue;
        }

        /* Set to nonblocking mode */
        if (!BIO_socket_nbio(sock, 1)) {
            sock = -1;
            continue;
        }

        /* We have a connected socket so break out of the loop */
        break;
    }

    /* Free the address information resources we allocated earlier */
    BIO_ADDRINFO_free(res);

    /* If sock is -1 then we've been unable to connect to the server */
    if (sock == -1)
        return NULL;

    /* Create a BIO to wrap the socket */
    bio = BIO_new(BIO_s_socket());
    if (bio == NULL) {
        BIO_closesocket(sock);
        return NULL;
    }

    /*
     * Associate the newly created BIO with the underlying socket. By
     * passing BIO_CLOSE here the socket will be automatically closed when
     * the BIO is freed. Alternatively you can use BIO_NOCLOSE, in which
     * case you must close the socket explicitly when it is no longer
     * needed.
     */
    BIO_set_fd(bio, sock, BIO_CLOSE);

    return bio;
}

void
wait_for_activity(SSL *ssl, int write)
{
    fd_set fds;
    int width, sock;

    /* Get hold of the underlying file descriptor for the socket */
    sock = SSL_get_fd(ssl);

    FD_ZERO(&fds);
    FD_SET(sock, &fds);
    width = sock + 1;

    /*
     * Wait until the socket is writeable or readable. We use select here
     * for the sake of simplicity and portability, but you could equally use
     * poll/epoll or similar functions
     *
     * NOTE: For the purposes of this demonstration code this effectively
     * makes this demo block until it has something more useful to do. In a
     * real application you probably want to go and do other work here (e.g.
     * update a GUI, or service other connections).
     *
     * Let's say for example that you want to update the progress counter on
     * a GUI every 100ms. One way to do that would be to add a 100ms timeout
     * in the last parameter to "select" below. Then, when select returns,
     * you check if it did so because of activity on the file descriptors or
     * because of the timeout. If it is due to the timeout then update the
     * GUI and then restart the "select".
     */
    if (write)
        select(width, NULL, &fds, NULL, NULL);
    else
        select(width, &fds, NULL, NULL, NULL);
}

int
handle_io_failure(SSL *ssl, int res)
{
    switch (SSL_get_error(ssl, res)) {
    case SSL_ERROR_WANT_READ:
        /* Temporary failure. Wait until we can read and try again */
        wait_for_activity(ssl, 0);
        return 1;

    case SSL_ERROR_WANT_WRITE:
        /* Temporary failure. Wait until we can write and try again */
        wait_for_activity(ssl, 1);
        return 1;

    case SSL_ERROR_ZERO_RETURN:
        /* EOF */
        return 0;

    case SSL_ERROR_SYSCALL:
        return -1;

    case SSL_ERROR_SSL:
        /*
        * If the failure is due to a verification error we can get more
        * information about it from SSL_get_verify_result().
        */
        if (SSL_get_verify_result(ssl) != X509_V_OK)
            printf("Verify error: %s\n\r",
                X509_verify_cert_error_string(SSL_get_verify_result(ssl)));
        return -1;

    default:
        return -1;
    }
}

static int
print_err(const char *msg, size_t sz, void *arg)
{
    fprintf(stderr, "\r%s\r", msg);
    return 0;
}
