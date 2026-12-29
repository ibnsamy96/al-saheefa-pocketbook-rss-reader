#include "lan.h"

#include "util.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

static int listen_fd = -1, client_fd = -1, port_ = 0;
static lan_handler_t handler_;
static void *handler_ud;

/* ---- parsing */

static const char *find_head_end(const char *buf, size_t len)
{
    for (size_t i = 0; i + 3 < len; i++)
        if (buf[i] == '\r' && buf[i + 1] == '\n' && buf[i + 2] == '\r' && buf[i + 3] == '\n')
            return buf + i + 4;
    return NULL;
}

int lan_parse(const char *buf, size_t len, lan_request_t *rq)
{
    memset(rq, 0, sizeof(*rq));
    const char *end = find_head_end(buf, len);
    if (!end)
        return len >= LAN_MAX_HEAD ? 431 : 0;
    size_t head = (size_t)(end - buf);
    if (head > LAN_MAX_HEAD)
        return 431;

    /* The request line: METHOD SP target SP HTTP/x.y */
    const char *sp1 = memchr(buf, ' ', head);
    if (!sp1 || sp1 == buf || (size_t)(sp1 - buf) >= sizeof(rq->method))
        return 400;
    memcpy(rq->method, buf, (size_t)(sp1 - buf));
    const char *target = sp1 + 1;
    const char *sp2 = memchr(target, ' ', head - (size_t)(target - buf));
    const char *eol = memchr(buf, '\r', head);
    if (!sp2 || !eol || sp2 > eol || target[0] != '/')
        return 400;
    if (strncmp(sp2 + 1, "HTTP/1.", 7))
        return 400;
    const char *q = memchr(target, '?', (size_t)(sp2 - target));
    const char *pend = q ? q : sp2;
    if ((size_t)(pend - target) >= sizeof(rq->path))
        return 414;
    memcpy(rq->path, target, (size_t)(pend - target));
    if (q) {
        size_t ql = (size_t)(sp2 - q - 1);
        if (ql >= sizeof(rq->query))
            return 414;
        memcpy(rq->query, q + 1, ql);
    }
    if (strcmp(rq->method, "GET") && strcmp(rq->method, "POST") && strcmp(rq->method, "HEAD"))
        return 501;

    /* Headers: only the body's length matters. */
    long clen = 0;
    int chunked = 0;
    for (const char *l = eol + 2; l < end - 2;) {
        const char *le = memchr(l, '\r', (size_t)(end - l));
        if (!le)
            break;
        size_t ll = (size_t)(le - l);
        if (ll > 15 && !strncasecmp(l, "Content-Length:", 15)) {
            char num[24] = "";
            size_t k = 15;
            while (k < ll && l[k] == ' ')
                k++;
            size_t nl = ll - k < sizeof(num) - 1 ? ll - k : sizeof(num) - 1;
            memcpy(num, l + k, nl);
            char *e;
            clen = strtol(num, &e, 10);
            if (e == num || clen < 0)
                return 400;
        } else if (ll > 18 && !strncasecmp(l, "Transfer-Encoding:", 18)) {
            chunked = 1;
        }
        l = le + 2;
    }
    if (chunked)
        return 411; /* the page always sends a length */
    if (clen > LAN_MAX_BODY)
        return 413;
    if (len - head < (size_t)clen)
        return 0;
    rq->body = end;
    rq->body_len = (size_t)clen;
    return 1;
}

/* ---- the socket */

int lan_running(void) { return listen_fd >= 0; }
int lan_port(void) { return lan_running() ? port_ : 0; }

void lan_stop(void)
{
    if (client_fd >= 0) {
        close(client_fd);
        client_fd = -1;
    }
    if (listen_fd >= 0) {
        close(listen_fd);
        listen_fd = -1;
    }
    port_ = 0;
    handler_ = NULL;
    handler_ud = NULL;
}

int lan_start(int first, lan_handler_t handler, void *ud)
{
    lan_stop();
    for (int k = 0; k < LAN_PORT_TRIES; k++) {
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0)
            return -1;
        int one = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        struct sockaddr_in a;
        memset(&a, 0, sizeof(a));
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        a.sin_port = htons((unsigned short)(first + k));
        if (bind(fd, (struct sockaddr *)&a, sizeof(a)) == 0 && listen(fd, 4) == 0) {
            fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
            listen_fd = fd;
            port_ = first + k;
            handler_ = handler;
            handler_ud = ud;
            return port_;
        }
        close(fd);
    }
    return -1;
}

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void send_all(int fd, const char *p, size_t n)
{
    long deadline = now_ms() + 10000;
    while (n > 0) {
        ssize_t w = send(fd, p, n, MSG_NOSIGNAL);
        if (w > 0) {
            p += w;
            n -= (size_t)w;
            continue;
        }
        if (w < 0 && errno == EINTR)
            continue;
        if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            long left = deadline - now_ms();
            struct pollfd pf = {fd, POLLOUT, 0};
            if (left <= 0 || poll(&pf, 1, (int)left) <= 0)
                return;
            continue;
        }
        return;
    }
}

static const char *status_text(int s)
{
    switch (s) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 408: return "Request Timeout";
    case 411: return "Length Required";
    case 413: return "Payload Too Large";
    case 414: return "URI Too Long";
    case 431: return "Request Header Fields Too Large";
    case 501: return "Not Implemented";
    default: return "Error";
    }
}

static void respond(int fd, lan_response_t *rs, int head_only)
{
    char h[512];
    int n = snprintf(h, sizeof(h),
                     "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
                     "Cache-Control: %s\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n"
                     "Connection: close\r\n\r\n",
                     rs->status, status_text(rs->status), rs->type ? rs->type : "text/plain; charset=utf-8",
                     rs->len, rs->cache ? "max-age=86400" : "no-store");
    send_all(fd, h, (size_t)n);
    if (!head_only && rs->body && rs->len)
        send_all(fd, rs->body, rs->len);
}

static void free_response(lan_response_t *rs)
{
    if (!rs->body_static)
        free(rs->body);
    rs->body = NULL;
}

static void error_reply(int fd, int status)
{
    lan_response_t rs = {status, "text/plain; charset=utf-8", (char *)status_text(status), 0, 1, 0};
    rs.len = strlen(rs.body);
    respond(fd, &rs, 0);
}

/* Reads one request from client_fd and answers it. */
static void serve_client(void)
{
    size_t cap = 16384, len = 0;
    char *buf = malloc(cap);
    long deadline = now_ms() + LAN_READ_MS;
    int st = 0;
    lan_request_t rq;
    while (buf) {
        st = lan_parse(buf, len, &rq);
        if (st)
            break;
        long left = deadline - now_ms();
        struct pollfd pf = {client_fd, POLLIN, 0};
        if (left <= 0 || poll(&pf, 1, (int)left) <= 0) {
            st = 408;
            break;
        }
        if (len + 1 >= cap) {
            size_t nc = cap * 2;
            if (nc > LAN_MAX_HEAD + LAN_MAX_BODY + 16)
                nc = LAN_MAX_HEAD + LAN_MAX_BODY + 16;
            if (nc <= cap) {
                st = 413;
                break;
            }
            char *nb = realloc(buf, nc);
            if (!nb) {
                st = 413;
                break;
            }
            buf = nb;
            cap = nc;
        }
        ssize_t r = recv(client_fd, buf + len, cap - len - 1, 0);
        if (r < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
            continue;
        if (r <= 0) {
            st = -1; /* the phone went away */
            break;
        }
        len += (size_t)r;
    }
    if (!buf) {
        error_reply(client_fd, 413);
    } else if (st == 1 && handler_) {
        lan_response_t rs = {404, NULL, NULL, 0, 0, 0};
        handler_(&rq, &rs, handler_ud);
        respond(client_fd, &rs, !strcmp(rq.method, "HEAD"));
        free_response(&rs);
    } else if (st > 1) {
        error_reply(client_fd, st);
    }
    free(buf);
}

int lan_poll(int wait_ms)
{
    if (listen_fd < 0)
        return -1;
    if (wait_ms > 0) {
        struct pollfd pf = {listen_fd, POLLIN, 0};
        if (poll(&pf, 1, wait_ms) <= 0)
            return 0;
    }
    int fd = accept(listen_fd, NULL, NULL);
    if (fd < 0)
        return 0;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    client_fd = fd;
    serve_client();
    /* The handler may have stopped the server (and closed client_fd). */
    if (client_fd >= 0) {
        shutdown(client_fd, SHUT_WR);
        close(client_fd);
        client_fd = -1;
    }
    return 1;
}

/* ---- helpers */

int lan_local_ip(char *buf, size_t n)
{
    struct ifaddrs *ifa = NULL;
    if (getifaddrs(&ifa) != 0)
        return -1;
    int found = -1;
    /* Wi-Fi first (wlan*, eth* on the PC), then any other interface that is up. */
    for (int pass = 0; pass < 2 && found; pass++)
        for (struct ifaddrs *i = ifa; i && found; i = i->ifa_next) {
            if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP) ||
                (i->ifa_flags & IFF_LOOPBACK))
                continue;
            if (pass == 0 && strncmp(i->ifa_name, "wlan", 4) && strncmp(i->ifa_name, "eth", 3))
                continue;
            struct sockaddr_in *a = (struct sockaddr_in *)i->ifa_addr;
            if (inet_ntop(AF_INET, &a->sin_addr, buf, (socklen_t)n))
                found = 0;
        }
    freeifaddrs(ifa);
    return found;
}

void lan_token(char *out, int n)
{
    static const char set[] = "abcdefghijkmnpqrstuvwxyz23456789"; /* no look-alikes */
    unsigned char r[64];
    if (n > (int)sizeof(r))
        n = (int)sizeof(r);
    FILE *f = fopen("/dev/urandom", "rb");
    size_t got = f ? fread(r, 1, (size_t)n, f) : 0;
    if (f)
        fclose(f);
    if (got < (size_t)n) { /* no urandom: the clock, still different each time */
        unsigned long s = (unsigned long)time(NULL) ^ (unsigned long)now_ms() * 2654435761u;
        for (int i = 0; i < n; i++) {
            s = s * 1103515245u + 12345u;
            r[i] = (unsigned char)(s >> 16);
        }
    }
    for (int i = 0; i < n; i++)
        out[i] = set[r[i] % (sizeof(set) - 1)];
    out[n] = 0;
}

void lan_reply(lan_response_t *rs, int status, const char *type, const char *body)
{
    if (!rs->body_static)
        free(rs->body);
    rs->status = status;
    rs->type = type;
    rs->body = xstrdup(body ? body : "");
    rs->len = strlen(rs->body);
    rs->body_static = 0;
}
