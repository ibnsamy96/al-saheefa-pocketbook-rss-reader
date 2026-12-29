/* From your phone: the request parser, the API on the store (as the app's
 * screens change it), and the real socket: started, served, stopped, with
 * nothing left open. */
#include "cJSON.h"
#include "check.h"
#include "i18n.h"
#include "lan.h"
#include "lan_api.h"
#include "srcedit.h"
#include "store.h"
#include "tags.h"
#include "util.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static char *tmpdir(void)
{
    static char d[64];
    snprintf(d, sizeof(d), "/tmp/pbrss-lan-XXXXXX");
    return mkdtemp(d) ? d : NULL;
}

/* ---- the parser */

static int parse(const char *s, lan_request_t *rq) { return lan_parse(s, strlen(s), rq); }

static void test_parse(void)
{
    lan_request_t rq;
    CHECK(parse("GET /abc/api/state?x=1 HTTP/1.1\r\nHost: r\r\n\r\n", &rq) == 1);
    CHECK_STR(rq.method, "GET");
    CHECK_STR(rq.path, "/abc/api/state");
    CHECK_STR(rq.query, "x=1");
    CHECK(rq.body_len == 0);
    /* Not all there yet. */
    CHECK(parse("GET / HTTP/1.1\r\nHost: r\r\n", &rq) == 0);
    CHECK(parse("POST /a HTTP/1.1\r\nContent-Length: 10\r\n\r\n12345", &rq) == 0);
    CHECK(parse("POST /a HTTP/1.1\r\ncontent-length: 5\r\n\r\n12345", &rq) == 1);
    CHECK(rq.body_len == 5 && !memcmp(rq.body, "12345", 5));
    /* Refused. */
    CHECK(parse("BREW /a HTTP/1.1\r\n\r\n", &rq) == 501);
    CHECK(parse("GET a HTTP/1.1\r\n\r\n", &rq) == 400);
    CHECK(parse("GET /a SPDY\r\n\r\n", &rq) == 400);
    CHECK(parse("POST /a HTTP/1.1\r\nContent-Length: 999999999\r\n\r\n", &rq) == 413);
    CHECK(parse("POST /a HTTP/1.1\r\nContent-Length: -3\r\n\r\n", &rq) == 400);
    CHECK(parse("POST /a HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", &rq) == 411);
    char *big = malloc(LAN_MAX_HEAD + 100);
    memset(big, 'a', LAN_MAX_HEAD + 99);
    memcpy(big, "GET /", 5);
    big[LAN_MAX_HEAD + 99] = 0;
    CHECK(parse(big, &rq) == 431); /* headers that never end */
    free(big);
    char tok[9], tok2[9];
    lan_token(tok, 8);
    lan_token(tok2, 8);
    CHECK(strlen(tok) == 8 && strcmp(tok, tok2));
}

/* ---- the API */

static lan_response_t rs;
static int notified, notified_changed;

static void on_notify(const char *line, int changed)
{
    (void)line;
    notified++;
    notified_changed += changed;
}

static void call(const char *method, const char *path, const char *body)
{
    if (!rs.body_static)
        free(rs.body);
    memset(&rs, 0, sizeof(rs));
    lan_request_t rq;
    memset(&rq, 0, sizeof(rq));
    snprintf(rq.method, sizeof(rq.method), "%s", method);
    snprintf(rq.path, sizeof(rq.path), "%s", path);
    rq.body = body;
    rq.body_len = body ? strlen(body) : 0;
    lan_api_handle(&rq, &rs, NULL);
}

/* The reply as JSON (freed by the next call). */
static cJSON *reply;
static cJSON *post(const char *api, const char *body)
{
    char path[128];
    snprintf(path, sizeof(path), "/tok3n/api/%s", api);
    call("POST", path, body);
    cJSON_Delete(reply);
    reply = rs.status == 200 ? cJSON_ParseWithLength(rs.body, rs.len) : NULL;
    return reply;
}

static int ok(void) { return reply && cJSON_IsTrue(cJSON_GetObjectItem(reply, "ok")); }
static const char *msg(void)
{
    const cJSON *m = reply ? cJSON_GetObjectItem(reply, "msg") : NULL;
    return cJSON_IsString(m) ? m->valuestring : "";
}
static const char *ask_kind(int i)
{
    const cJSON *a = reply ? cJSON_GetArrayItem(cJSON_GetObjectItem(reply, "ask"), i) : NULL;
    const cJSON *k = a ? cJSON_GetObjectItem(a, "kind") : NULL;
    return cJSON_IsString(k) ? k->valuestring : "";
}

static void add_articles(const char *src, int n)
{
    for (int i = 0; i < n; i++) {
        article_t a;
        memset(&a, 0, sizeof(a));
        char seed[64];
        snprintf(seed, sizeof(seed), "%s-%d", src, i);
        hash_hex(seed, a.id);
        a.source_url = (char *)src;
        a.source_name = "S";
        a.title = seed;
        a.link = "https://x/";
        a.summary = "s";
        a.date = 1700000000 + i;
        a.words = -1;
        store_add_article(&a, "body");
    }
}

static void test_api(const char *dir)
{
    CHECK(store_init(dir) == 0);
    lan_api_set_token("tok3n");
    lan_api_set_fonts("fonts"); /* run from the repo (ctest) */
    lan_api_set_notify(on_notify);
    uint32_t th[5] = {0xE2F0E4, 0x1E4630, 0x5D7D67, 0x9FB8A4, 0xD2E4D5};
    lan_api_set_theme(th);

    /* The token guards everything. */
    call("GET", "/", NULL);
    CHECK(rs.status == 404);
    call("GET", "/wrong/api/state", NULL);
    CHECK(rs.status == 404);
    call("GET", "/tok3nX/", NULL);
    CHECK(rs.status == 404);
    CHECK(lan_api_last_request() == 0);
    call("GET", "/tok3n/", NULL);
    CHECK(rs.status == 200 && rs.len > 20 && strstr(rs.type, "text/html"));
    CHECK(lan_api_last_request() > 0);
    call("GET", "/tok3n/font/text.ttf", NULL);
    CHECK(rs.status == 200 && rs.len > 10000 && rs.cache);
    call("GET", "/tok3n/font/brand-arabic.ttf", NULL);
    CHECK(rs.status == 200);
    call("GET", "/tok3n/font/../../etc/passwd", NULL);
    CHECK(rs.status == 404);
    call("GET", "/tok3n/api/add", NULL);
    CHECK(rs.status == 405);
    post("add", "not json");
    CHECK(rs.status == 400);
    post("nothing", "{}");
    CHECK(rs.status == 404);

    /* Add, as the form. */
    int id = 0;
    CHECK(tags_add("World", TAG_GREEN, &id) == TAG_OK);
    post("add", "{\"name\":\"\",\"url\":\"ftp://x\"}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_INVALID_URL));
    post("add", "{\"name\":\"A\",\"url\":\"https://a.example/rss\",\"max\":99999}");
    CHECK(!ok() && store_source_count() == 0);
    char body[512];
    snprintf(body, sizeof(body), "{\"name\":\" A \",\"url\":\" https://a.example/rss \",\"tag\":%d,\"max\":5}", id);
    post("add", body);
    CHECK(ok());
    CHECK_STR(msg(), tr(S_SOURCE_ADDED));
    CHECK(store_source_count() == 1 && !strcmp(store_source(0)->name, "A") && store_source(0)->tag == id &&
          store_source(0)->max_articles == 5);
    post("add", "{\"name\":\"\",\"url\":\"https://a.example/rss\"}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_SOURCE_EXISTS));
    post("add", "{\"name\":\"\",\"url\":\"https://b.example/feed\"}"); /* no name: the host */
    CHECK(ok() && store_source_count() == 2 && !strcmp(store_source(1)->name, "b.example"));
    CHECK(notified == 2 && notified_changed == 2);

    /* Saved to disk at once. */
    char p[1100];
    store_path(p, sizeof(p), "sources.json");
    char *txt = file_read(p, NULL);
    CHECK(txt && strstr(txt, "b.example/feed"));
    free(txt);

    /* State. */
    call("GET", "/tok3n/api/state", NULL);
    cJSON *st = cJSON_ParseWithLength(rs.body, rs.len);
    CHECK(st && cJSON_GetArraySize(cJSON_GetObjectItem(st, "sources")) == 2);
    CHECK(st && cJSON_GetArraySize(cJSON_GetObjectItem(st, "tags")) == 1);
    CHECK_STR(cJSON_GetStringValue(cJSON_GetObjectItem(cJSON_GetObjectItem(st, "theme"), "bg")), "#E2F0E4");
    CHECK_STR(cJSON_GetStringValue(cJSON_GetObjectItem(cJSON_GetObjectItem(st, "s"), "hotspot")),
              tr(S_PHONE_HOTSPOT));
    cJSON_Delete(st);

    /* Update: by link, with the app's questions. */
    add_articles("https://b.example/feed", 6);
    snprintf(body, sizeof(body),
             "{\"url\":\"https://b.example/feed\",\"name\":\"B\",\"newUrl\":\"https://b.example/feed\",\"tag\":%d,"
             "\"max\":2}",
             id);
    post("update", body);
    CHECK(ok() && !strcmp(store_source(1)->name, "B") && store_source(1)->tag == id &&
          store_source(1)->max_articles == 2);
    CHECK_STR(ask_kind(0), "tag");
    CHECK_STR(ask_kind(1), "max");
    CHECK(srcedit_untagged(1, id) == 6);
    snprintf(body, sizeof(body), "{\"kind\":\"tag\",\"url\":\"https://b.example/feed\",\"tag\":%d,\"yes\":true}", id);
    post("answer", body);
    CHECK(ok() && srcedit_untagged(1, id) == 0);
    CHECK(store_source_articles("https://b.example/feed", NULL) == 6);
    post("answer", "{\"kind\":\"max\",\"url\":\"https://b.example/feed\",\"yes\":false}"); /* Later */
    CHECK(store_source_articles("https://b.example/feed", NULL) == 6);
    post("answer", "{\"kind\":\"max\",\"url\":\"https://b.example/feed\",\"yes\":true}");
    CHECK(store_source_articles("https://b.example/feed", NULL) <= 6); /* hand-tagged ones stay */
    post("update", "{\"url\":\"https://gone.example/\",\"name\":\"X\"}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_PHONE_GONE));
    post("update", "{\"url\":\"https://b.example/feed\",\"newUrl\":\"https://a.example/rss\"}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_SOURCE_EXISTS));

    /* On and off. */
    post("switch", "{\"url\":\"https://a.example/rss\",\"on\":false}");
    CHECK(ok() && store_source(0)->disabled);
    post("switch", "{\"url\":\"https://a.example/rss\",\"on\":true}");
    CHECK(ok() && !store_source(0)->disabled);

    /* Import: JSON, OPML with folders (asked first), an invalid file. */
    post("import", "{\"text\":\"{\\\"sources\\\":[{\\\"url\\\":\\\"https://c.example/rss\\\",\\\"name\\\":\\\"C\\\"},"
                   "{\\\"url\\\":\\\"https://a.example/rss\\\"}]}\"}");
    CHECK(ok() && store_source_count() == 3);
    const char *opml = "{\"text\":\"<?xml version=\\\"1.0\\\"?><opml version=\\\"2.0\\\"><body>"
                       "<outline text=\\\"Tech\\\"><outline text=\\\"D\\\" xmlUrl=\\\"https://d.example/rss\\\"/>"
                       "</outline></body></opml>\",\"folders\":\"%s\"}";
    snprintf(body, sizeof(body), opml, "ask");
    post("import", body);
    CHECK(ok() && store_source_count() == 3);
    CHECK_STR(ask_kind(0), "folders");
    snprintf(body, sizeof(body), opml, "yes");
    post("import", body);
    CHECK(ok() && store_source_count() == 4 && store_source(3)->tag != 0);
    post("import", "{\"text\":\"<html>no</html>\"}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_OPML_INVALID));
    post("import", "{\"text\":\"[1,2]\"}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_FILE_INVALID));
    store_path(p, sizeof(p), "phone-upload.tmp");
    CHECK(access(p, F_OK) != 0); /* the upload's file is gone */

    /* Delete: with or without articles, an empty choice. */
    post("delete", "{\"urls\":[]}");
    CHECK(!ok());
    post("delete", "{\"urls\":[\"https://b.example/feed\"],\"keep\":true}");
    CHECK(ok() && store_source_count() == 3 && store_source_index("https://b.example/feed") < 0);
    CHECK(store_source_articles("https://b.example/feed", NULL) > 0); /* kept */
    post("delete", "{\"urls\":[\"https://c.example/rss\",\"https://d.example/rss\"]}");
    CHECK(ok() && store_source_count() == 1);
    post("delete", "{\"urls\":[\"https://c.example/rss\"]}");
    CHECK(!ok());

    cJSON_Delete(reply);
    reply = NULL;
    if (!rs.body_static)
        free(rs.body);
    memset(&rs, 0, sizeof(rs));
    store_shutdown();
}

/* ---- the socket */

static int open_fds(void)
{
    int n = 0;
    DIR *d = opendir("/proc/self/fd");
    if (!d)
        return -1;
    while (readdir(d))
        n++;
    closedir(d);
    return n;
}

static void handler(const lan_request_t *rq, lan_response_t *r, void *ud)
{
    (void)ud;
    lan_reply(r, 200, "text/plain", strcmp(rq->path, "/hi") ? "?" : "hello");
}

/* Sends req to the server and returns what came back (in buf). */
static int exchange(int port, const char *req, char *buf, size_t n)
{
    int c = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(c, (struct sockaddr *)&a, sizeof(a))) {
        close(c);
        return -1;
    }
    if (*req && send(c, req, strlen(req), 0) < 0) {
        close(c);
        return -1;
    }
    CHECK(lan_poll(1000) == 1); /* the server answers (or gives up on a cut request) */
    size_t got = 0;
    ssize_t r;
    while (got + 1 < n && (r = recv(c, buf + got, n - got - 1, 0)) > 0)
        got += (size_t)r;
    buf[got] = 0;
    close(c);
    return (int)got;
}

static void test_socket(void)
{
    int before = open_fds();
    CHECK(lan_poll(0) == -1); /* not running */
    int port = lan_start(LAN_PORT + 100, handler, NULL);
    CHECK(port >= LAN_PORT + 100 && lan_running() && lan_port() == port);
    char buf[4096];
    CHECK(exchange(port, "GET /hi HTTP/1.1\r\nHost: x\r\n\r\n", buf, sizeof(buf)) > 0);
    CHECK(strstr(buf, "HTTP/1.1 200") && strstr(buf, "Connection: close") && strstr(buf, "\r\n\r\nhello"));
    CHECK(exchange(port, "GARBAGE\r\n\r\n", buf, sizeof(buf)) > 0);
    CHECK(strstr(buf, "HTTP/1.1 400") != NULL);
    CHECK(lan_poll(0) == 0); /* nobody waiting */

    /* A second server on the same first port takes the next one. */
    int fd2 = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)port);
    CHECK(bind(fd2, (struct sockaddr *)&a, sizeof(a)) != 0); /* taken */
    close(fd2);

    lan_stop();
    lan_stop(); /* again: nothing happens */
    CHECK(!lan_running() && lan_port() == 0);
    CHECK(open_fds() == before); /* nothing left open */
    int c = socket(AF_INET, SOCK_STREAM, 0);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(connect(c, (struct sockaddr *)&a, sizeof(a)) != 0); /* closed */
    close(c);
    /* Started again on the same port at once. */
    CHECK(lan_start(port, handler, NULL) == port);
    CHECK(exchange(port, "GET /hi HTTP/1.0\r\n\r\n", buf, sizeof(buf)) > 0 && strstr(buf, "hello"));
    lan_stop();
    CHECK(open_fds() == before);
    char ip[64];
    if (lan_local_ip(ip, sizeof(ip)) == 0)
        CHECK(strchr(ip, '.') != NULL);
}

int main(void)
{
    test_parse();
    char *d;
    char cmd[128];
    if ((d = tmpdir())) {
        test_api(d);
        snprintf(cmd, sizeof(cmd), "rm -rf '%s'", d);
        if (system(cmd)) {
        }
    }
    test_socket();
    CHECK_DONE();
}
