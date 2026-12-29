/* lan: a very small HTTP server for the local network (From your phone).
 *
 * One listening socket, polled from the UI thread (lan_poll), one request
 * per connection, answered and closed (Connection: close). No threads, so the
 * handler may change the store like any screen does. lan_stop closes
 * everything; nothing stays open after it. Plain POSIX sockets. */
#ifndef LAN_H
#define LAN_H

#include <stddef.h>

#define LAN_PORT 8642       /* the first port tried; then the next LAN_PORT_TRIES - 1 */
#define LAN_PORT_TRIES 10
#define LAN_MAX_HEAD 8192   /* request line and headers */
#define LAN_MAX_BODY (8 << 20) /* an uploaded sources file or backup */
#define LAN_READ_MS 3000    /* the most time a request may take to arrive */

typedef struct {
    char method[8];
    char path[1024]; /* without the query */
    char query[512]; /* after '?', may be empty */
    const char *body;
    size_t body_len;
} lan_request_t;

typedef struct {
    int status;       /* 200, 404, ... */
    const char *type; /* Content-Type */
    char *body;       /* malloc'd (freed by the server), or a static text with body_static */
    size_t len;
    int body_static;
    int cache;        /* 1: the browser may keep it (fonts) */
} lan_response_t;

typedef void (*lan_handler_t)(const lan_request_t *rq, lan_response_t *rs, void *ud);

/* Parses a request in buf[0..len). Returns 1 when it is whole (rq filled,
 * rq->body pointing into buf), 0 when more bytes are needed, or an HTTP error
 * status (400, 413, 431, 501) when it can't be served. Pure. */
int lan_parse(const char *buf, size_t len, lan_request_t *rq);

/* Starts listening on all addresses, on the first free port from first
 * (LAN_PORT_TRIES tried). Returns the port, or -1. A running server is
 * stopped first. */
int lan_start(int first, lan_handler_t handler, void *ud);
int lan_running(void);
int lan_port(void);
/* Serves at most one waiting connection; waits up to wait_ms for one.
 * Returns 1 if a request was served, 0 if none came, -1 if not running. */
int lan_poll(int wait_ms);
/* Closes the listening socket (and a connection being served). Safe to call
 * any time, again and again. */
void lan_stop(void);

/* The reader's IPv4 address on its network (the first interface that is up
 * and isn't loopback), as text. Returns 0, or -1 when there is none. */
int lan_local_ip(char *buf, size_t n);
/* n random letters and digits (from /dev/urandom) and a NUL. */
void lan_token(char *out, int n);

/* Response helpers: a JSON or text body (copied). */
void lan_reply(lan_response_t *rs, int status, const char *type, const char *body);

#endif
