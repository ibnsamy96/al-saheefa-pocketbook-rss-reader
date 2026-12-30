/* Remote control: the request parser, the API on the store (as the app's
 * screens change it: sources, words, tags, Check feeds from the phone), and
 * the real socket: started, served, stopped, with nothing left open. */
#include "cJSON.h"
#include "check.h"
#include "i18n.h"
#include "lan.h"
#include "lan_api.h"
#include "net.h"
#include "remote_job.h"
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

static int status_reply(const char *method, const char *api)
{
    char path[128];
    snprintf(path, sizeof(path), "/tok3n/api/%s", api);
    call(method, path, method[0] == 'P' ? "{}" : NULL);
    cJSON_Delete(reply);
    reply = cJSON_ParseWithLength(rs.body ? rs.body : "", rs.len);
    return rs.status;
}

static const char *reply_str(const char *k) { return cJSON_GetStringValue(cJSON_GetObjectItem(reply, k)); }

/* Followed and muted words, as the words screens. */
static void test_words(void)
{
    post("words/add", "{\"kind\":\"followed\",\"word\":\"climate\"}");
    CHECK(ok() && store_words_count(KW_SUGGEST) == 1 && !strcmp(store_word(KW_SUGGEST, 0), "climate"));
    post("words/add", "{\"kind\":\"followed\",\"word\":\"Climate\"}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_WORD_EXISTS));
    post("words/add", "{\"kind\":\"followed\",\"word\":\"  \"}"); /* nothing, silently */
    CHECK(ok() && store_words_count(KW_SUGGEST) == 1);
    post("words/add", "{\"kind\":\"muted\",\"word\":\"sport\"}");
    CHECK(ok() && store_words_count(KW_EXCLUDE) == 1);
    post("words/add", "{\"kind\":\"other\",\"word\":\"x\"}");
    CHECK(!ok());
    for (int i = 0; store_words_count(KW_EXCLUDE) < STORE_MAX_KEYWORDS; i++) {
        char w[80];
        snprintf(w, sizeof(w), "{\"kind\":\"muted\",\"word\":\"w%d\"}", i);
        post("words/add", w);
    }
    post("words/add", "{\"kind\":\"muted\",\"word\":\"one more\"}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_WORDS_FULL));
    post("words/remove", "{\"kind\":\"muted\",\"word\":\"sport\"}");
    CHECK(ok() && store_words_count(KW_EXCLUDE) == STORE_MAX_KEYWORDS - 1);
    post("words/remove", "{\"kind\":\"muted\",\"word\":\"sport\"}"); /* already gone */
    CHECK(ok() && store_words_count(KW_EXCLUDE) == STORE_MAX_KEYWORDS - 1);
    post("words/mode", "{\"tick\":true}");
    CHECK(ok() && store_suggest_mode() == SUGGEST_TICK);
    post("words/mode", "{\"tick\":false}");
    CHECK(ok() && store_suggest_mode() == SUGGEST_HIGHLIGHT);
    while (store_words_count(KW_EXCLUDE))
        store_remove_word(KW_EXCLUDE, 0);
}

/* Tags, as the tag screens. */
static void test_tags(void)
{
    char body[256];
    post("tags/save", "{\"id\":0,\"name\":\" Gadgets \",\"color\":5}");
    CHECK(ok());
    int id = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(reply, "id"));
    CHECK(tags_by_id(id) && !strcmp(tags_by_id(id)->name, "Gadgets") && tags_by_id(id)->color == TAG_BLUE);
    post("tags/save", "{\"id\":0,\"name\":\"gadgets\",\"color\":1}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_TAG_DUP));
    post("tags/save", "{\"id\":0,\"name\":\"  \",\"color\":1}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_TAG_EMPTY_NAME));
    snprintf(body, sizeof(body), "{\"id\":%d,\"name\":\"Science\",\"color\":3}", id);
    post("tags/save", body);
    CHECK(ok() && !strcmp(tags_by_id(id)->name, "Science") && tags_by_id(id)->color == TAG_GREEN);
    post("tags/save", "{\"id\":99999,\"name\":\"X\",\"color\":3}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_PHONE_TAG_GONE));
    /* Delete: off the sources too. */
    store_set_source_tag(0, id);
    snprintf(body, sizeof(body), "{\"id\":%d}", id);
    post("tags/delete", body);
    CHECK(ok() && !tags_by_id(id) && store_source(0)->tag != id);
    post("tags/delete", body);
    CHECK(ok());
    /* Full. */
    while (tags_count() < TAGS_MAX) {
        snprintf(body, sizeof(body), "{\"id\":0,\"name\":\"t%d\",\"color\":0}", tags_count());
        post("tags/save", body);
    }
    post("tags/save", "{\"id\":0,\"name\":\"one more\",\"color\":0}");
    CHECK(!ok());
    char full[200];
    snprintf(full, sizeof(full), tr(S_TAG_FULL), TAGS_MAX);
    CHECK_STR(msg(), full);
    for (int i = tags_count() - 1; i >= 0; i--)
        if (!strncmp(tags_get(i)->name, "t", 1) && strcmp(tags_get(i)->name, "Tech"))
            tags_delete(tags_get(i)->id);
}

/* A runner that holds the job until the test runs it: "busy" can be seen. */
static void (*held_fn)(void *);
static void *held_ud;
static int hold(void (*fn)(void *), void *ud)
{
    held_fn = fn;
    held_ud = ud;
    return 0;
}

/* Check feeds from the phone, against a source on a closed port (fails at
 * once, as with no internet). */
static void test_check(void)
{
    CHECK(net_init("assets/cacert.pem") == 0);
    for (int i = 0; i < store_source_count(); i++)
        store_set_source_disabled(i, 1);
    post("check/start", "{}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_ALL_DISABLED));
    post("add", "{\"name\":\"Local\",\"url\":\"http://127.0.0.1:1/feed\"}");
    CHECK(ok());

    remote_job_set_runner(hold);
    int before = notified;
    post("check/start", "{}");
    CHECK(ok() && remote_job_running() && held_fn);
    CHECK(status_reply("GET", "state") == 409 && cJSON_IsTrue(cJSON_GetObjectItem(reply, "busy")));
    CHECK_STR(reply_str("msg"), tr(S_PHONE_BUSY));
    CHECK(status_reply("POST", "add") == 409);
    CHECK(status_reply("POST", "check/start") == 409);
    CHECK(status_reply("GET", "strings") == 200);
    CHECK(status_reply("GET", "job") == 200 && cJSON_IsTrue(cJSON_GetObjectItem(reply, "running")));
    CHECK_STR(reply_str("kind"), "check");
    held_fn(held_ud); /* the worker, to its end */
    held_fn = NULL;
    CHECK(!remote_job_running());
    CHECK(status_reply("GET", "job") == 200 && cJSON_IsTrue(cJSON_GetObjectItem(reply, "finished")));
    CHECK(notified == before + 1); /* the reader's line, once */
    const cJSON *row = cJSON_GetArrayItem(cJSON_GetObjectItem(reply, "rows"), 0);
    CHECK(cJSON_GetArraySize(cJSON_GetObjectItem(reply, "rows")) == 1);
    CHECK_STR(cJSON_GetStringValue(cJSON_GetObjectItem(row, "state")), "failed");
    CHECK_STR(cJSON_GetStringValue(cJSON_GetObjectItem(row, "text")), tr(S_ERR_NO_INTERNET));
    CHECK_STR(reply_str("msg"), tr(S_NO_CONNECTION));
    CHECK(status_reply("GET", "headlines") == 200 &&
          cJSON_GetArraySize(cJSON_GetObjectItem(reply, "items")) == 0);
    post("download", "{\"ids\":[\"0123456789abcdef\"]}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_TICK_HEADLINES_FIRST));
    post("job/stop", "{\"remove\":true}"); /* nothing runs: nothing to stop */
    CHECK(ok());
    CHECK(status_reply("GET", "state") == 200);

    /* Stopped (the page closed) while running: nothing left running. */
    post("check/start", "{}");
    CHECK(ok() && remote_job_running());
    remote_job_cancel(0);
    held_fn(held_ud);
    held_fn = NULL;
    CHECK(remote_job_stop_wait(1000) == 0 && !remote_job_running());
    remote_job_drop();
    CHECK(status_reply("GET", "job") == 200 && !cJSON_IsTrue(cJSON_GetObjectItem(reply, "finished")));
    remote_job_set_runner(NULL);
    net_shutdown();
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

    /* State, and the words that never change. */
    call("GET", "/tok3n/api/state", NULL);
    cJSON *st = cJSON_ParseWithLength(rs.body, rs.len);
    CHECK(st && cJSON_GetArraySize(cJSON_GetObjectItem(st, "sources")) == 2);
    CHECK(st && cJSON_GetArraySize(cJSON_GetObjectItem(st, "tags")) == 1);
    CHECK(st && cJSON_IsObject(cJSON_GetObjectItem(st, "words")));
    cJSON_Delete(st);
    call("GET", "/tok3n/api/strings", NULL);
    st = cJSON_ParseWithLength(rs.body, rs.len);
    CHECK_STR(cJSON_GetStringValue(cJSON_GetObjectItem(cJSON_GetObjectItem(st, "theme"), "bg")), "#E2F0E4");
    CHECK_STR(cJSON_GetStringValue(cJSON_GetObjectItem(cJSON_GetObjectItem(st, "s"), "busy")), tr(S_PHONE_BUSY));
    CHECK(cJSON_GetArraySize(cJSON_GetObjectItem(st, "colors")) == TAG_COLORS);
    CHECK(!cJSON_GetObjectItem(cJSON_GetObjectItem(st, "s"), "hotspot")); /* the reader's only */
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

    /* Import, as Add sources' two buttons: JSON, OPML with folders (asked
     * first), each read only as its kind, and files that are none. */
    post("import", "{\"kind\":\"json\",\"text\":\"{\\\"sources\\\":[{\\\"url\\\":\\\"https://c.example/rss\\\",\\\"name\\\":\\\"C\\\"},"
                   "{\\\"url\\\":\\\"https://a.example/rss\\\"}]}\"}");
    CHECK(ok() && store_source_count() == 3);
    const char *opml = "{\"kind\":\"opml\",\"text\":\"<?xml version=\\\"1.0\\\"?><opml version=\\\"2.0\\\"><body>"
                       "<outline text=\\\"Tech\\\"><outline text=\\\"D\\\" xmlUrl=\\\"https://d.example/rss\\\"/>"
                       "</outline></body></opml>\",\"folders\":\"%s\"}";
    snprintf(body, sizeof(body), opml, "ask");
    post("import", body);
    CHECK(ok() && store_source_count() == 3);
    CHECK_STR(ask_kind(0), "folders");
    snprintf(body, sizeof(body), opml, "yes");
    post("import", body);
    CHECK(ok() && store_source_count() == 4 && store_source(3)->tag != 0);
    post("import", "{\"kind\":\"opml\",\"text\":\"<html>no</html>\"}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_OPML_INVALID));
    post("import", "{\"kind\":\"json\",\"text\":\"[1,2]\"}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_FILE_INVALID));
    snprintf(body, sizeof(body), opml, "yes"); /* an OPML file through the JSON button */
    memcpy(strstr(body, "opml\""), "json", 4);
    post("import", body);
    CHECK(!ok() && store_source_count() == 4);
    CHECK_STR(msg(), tr(S_FILE_INVALID));
    post("import", "{\"kind\":\"opml\",\"text\":\"{\\\"sources\\\":[]}\"}"); /* and JSON through OPML */
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_OPML_INVALID));
    post("import", "{\"kind\":\"json\",\"text\":\" \\n \"}");
    CHECK(!ok());
    CHECK_STR(msg(), tr(S_PHONE_EMPTY_FILE));
    post("import", "{\"kind\":\"json\"}");
    CHECK(!ok());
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

    test_words();
    test_tags();
    test_check();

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
