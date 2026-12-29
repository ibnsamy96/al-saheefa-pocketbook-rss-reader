#include "lan_api.h"

#include "cJSON.h"
#include "i18n.h"
#include "srcedit.h"
#include "store.h"
#include "tags.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* The page, from web/phone.html (made by cmake/embed.cmake). */
extern const char phone_html[];
extern const unsigned long phone_html_len;

static char token_[40];
static char fonts_dir[1100];
static uint32_t theme_[5] = {0xFFFFFF, 0x000000, 0x555555, 0xAAAAAA, 0xDDDDDD};
static void (*notify_)(const char *, int);
static time_t last_request;

void lan_api_set_token(const char *token) { snprintf(token_, sizeof(token_), "%s", token ? token : ""); }
void lan_api_set_fonts(const char *dir) { snprintf(fonts_dir, sizeof(fonts_dir), "%s", dir ? dir : ""); }
void lan_api_set_theme(const uint32_t colors[5]) { memcpy(theme_, colors, sizeof(theme_)); }
void lan_api_set_notify(void (*fn)(const char *line, int sources_changed)) { notify_ = fn; }
time_t lan_api_last_request(void) { return last_request; }

static void notify(int changed, str_id fmt, const char *s, int n)
{
    if (!notify_)
        return;
    char line[600];
    if (s)
        snprintf(line, sizeof(line), tr(fmt), s);
    else
        snprintf(line, sizeof(line), tr(fmt), n);
    notify_(line, changed);
}

/* ---- the page's strings: the app's own words, by a short name */

static const struct {
    const char *key;
    str_id id;
} page_strings[] = {
    {"title", S_PHONE},
    {"lead", S_PHONE_LEAD},
    {"sources", S_SOURCES},
    {"noSources", S_NO_SOURCES},
    {"add", S_ADD},
    {"addSource", S_ADD_SOURCE},
    {"addSources", S_ADD_SOURCES},
    {"addHint", S_ADD_ONE_HINT},
    {"many", S_PHONE_MANY},
    {"manyHint", S_PHONE_MANY_HINT},
    {"file", S_PHONE_FILE},
    {"fileHint", S_PHONE_FILE_HINT},
    {"chooseFile", S_CHOOSE_FILE},
    {"name", S_SOURCE_NAME},
    {"url", S_FEED_URL},
    {"tag", S_TAG_ROW},
    {"noTag", S_TAG_NONE},
    {"max", S_MAX_ROW},
    {"noLimit", S_MAX_NONE},
    {"details", S_SOURCE_DETAILS},
    {"saved", S_SAVED_ARTICLES},
    {"latest", S_LATEST},
    {"maxShort", S_MAX_SHORT},
    {"off", S_SOURCE_OFF},
    {"on", S_PHONE_ON},
    {"save", S_SAVE},
    {"cancel", S_CANCEL},
    {"delete", S_DELETE},
    {"deleteSources", S_DELETE_SOURCES},
    {"deleteQ", S_DELETE_SOURCE_Q},
    {"deleteNQ", S_DELETE_N_Q},
    {"delKeepQ", S_DEL_KEEP_Q},
    {"delWith", S_DEL_WITH},
    {"delKeep", S_DEL_KEEP},
    {"selectAll", S_SELECT_ALL},
    {"selected", S_SELECTED_N},
    {"selectFirst", S_SELECT_FIRST},
    {"invalidUrl", S_INVALID_URL},
    {"maxInvalid", S_MAX_INVALID},
    {"ok", S_OK},
    {"done", S_DONE},
    {"back", S_BACK},
    {"lost", S_PHONE_LOST},
    {"hotspot", S_PHONE_HOTSPOT},
};

/* ---- replies */

static void reply_json(lan_response_t *rs, cJSON *o)
{
    char *t = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    lan_reply(rs, 200, "application/json; charset=utf-8", t ? t : "{}");
    free(t);
}

static cJSON *result(int ok, const char *msg)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", ok);
    if (msg)
        cJSON_AddStringToObject(o, "msg", msg);
    return o;
}

static void reply_result(lan_response_t *rs, int ok, const char *msg) { reply_json(rs, result(ok, msg)); }

/* A question the app would ask next, for the page to ask. */
static void add_ask(cJSON *o, const char *kind, const char *url, int tag, const char *text, const char *no,
                    const char *yes, const char *cancel)
{
    cJSON *a = cJSON_GetObjectItemCaseSensitive(o, "ask");
    if (!a)
        a = cJSON_AddArrayToObject(o, "ask");
    cJSON *q = cJSON_CreateObject();
    cJSON_AddStringToObject(q, "kind", kind);
    if (url)
        cJSON_AddStringToObject(q, "url", url);
    cJSON_AddNumberToObject(q, "tag", tag);
    cJSON_AddStringToObject(q, "text", text);
    cJSON_AddStringToObject(q, "no", no);
    cJSON_AddStringToObject(q, "yes", yes);
    if (cancel)
        cJSON_AddStringToObject(q, "cancel", cancel);
    cJSON_AddItemToArray(a, q);
}

static void hex(char out[8], uint32_t c) { snprintf(out, 8, "#%06X", (unsigned)(c & 0xFFFFFF)); }

/* ---- GET api/state */

static void get_state(lan_response_t *rs)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "lang", i18n_code(i18n_lang()));
    cJSON_AddBoolToObject(o, "rtl", i18n_rtl());
    cJSON_AddNumberToObject(o, "maxLimit", STORE_MAX_ARTICLES_LIMIT);
    cJSON *th = cJSON_AddObjectToObject(o, "theme");
    static const char *const tn[5] = {"bg", "ink", "dark", "gray", "light"};
    for (int i = 0; i < 5; i++) {
        char h[8];
        hex(h, theme_[i]);
        cJSON_AddStringToObject(th, tn[i], h);
    }
    cJSON *src = cJSON_AddArrayToObject(o, "sources");
    for (int i = 0; i < store_source_count(); i++) {
        const source_t *s = store_source(i);
        cJSON *e = cJSON_CreateObject();
        int64_t newest = 0;
        cJSON_AddStringToObject(e, "name", s->name);
        cJSON_AddStringToObject(e, "url", s->url);
        cJSON_AddNumberToObject(e, "tag", tags_by_id(s->tag) ? s->tag : 0);
        cJSON_AddNumberToObject(e, "max", s->max_articles);
        cJSON_AddBoolToObject(e, "off", s->disabled);
        cJSON_AddNumberToObject(e, "articles", store_source_articles(s->url, &newest));
        cJSON_AddNumberToObject(e, "latest", (double)newest);
        cJSON_AddItemToArray(src, e);
    }
    cJSON *tg = cJSON_AddArrayToObject(o, "tags");
    for (int i = 0; i < tags_count(); i++) {
        const tag_t *t = tags_get(i);
        cJSON *e = cJSON_CreateObject();
        char h[8];
        hex(h, tag_color_rgb(t->color));
        cJSON_AddNumberToObject(e, "id", t->id);
        cJSON_AddStringToObject(e, "name", t->name);
        cJSON_AddStringToObject(e, "color", h);
        cJSON_AddItemToArray(tg, e);
    }
    cJSON *st = cJSON_AddObjectToObject(o, "s");
    for (size_t i = 0; i < sizeof(page_strings) / sizeof(page_strings[0]); i++)
        cJSON_AddStringToObject(st, page_strings[i].key, tr(page_strings[i].id));
    reply_json(rs, o);
}

/* ---- request fields */

static const char *field_str(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

static int field_int(const cJSON *o, const char *k, int def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? (int)v->valuedouble : def;
}

static int field_bool(const cJSON *o, const char *k, int def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsBool(v) ? cJSON_IsTrue(v) : def;
}

/* A maximum as the form takes it: 0 (no limit) to the limit; -1 otherwise. */
static int valid_max(int max) { return max >= 0 && max <= STORE_MAX_ARTICLES_LIMIT ? max : -1; }

static void reply_max_invalid(lan_response_t *rs)
{
    char msg[300];
    snprintf(msg, sizeof(msg), tr(S_MAX_INVALID), STORE_MAX_ARTICLES_LIMIT);
    reply_result(rs, 0, msg);
}

static const char *src_message(src_result r)
{
    return r == SRC_DUPLICATE ? tr(S_SOURCE_EXISTS) : tr(S_INVALID_URL);
}

/* ---- POST api/add {name, url, tag, max} */

static void post_add(const cJSON *in, lan_response_t *rs)
{
    char url[1024], name[1024];
    snprintf(url, sizeof(url), "%s", field_str(in, "url") ? field_str(in, "url") : "");
    snprintf(name, sizeof(name), "%s", field_str(in, "name") ? field_str(in, "name") : "");
    str_trim(url);
    str_trim(name);
    int max = valid_max(field_int(in, "max", 0));
    if (max < 0) {
        reply_max_invalid(rs);
        return;
    }
    int tag = field_int(in, "tag", 0);
    src_result r = srcedit_add(name, url, tags_by_id(tag) ? tag : 0, max);
    if (r != SRC_ADDED) {
        reply_result(rs, 0, src_message(r));
        return;
    }
    notify(1, S_PHONE_LOG_ADDED, store_source(store_source_count() - 1)->name, 0);
    reply_result(rs, 1, tr(S_SOURCE_ADDED));
}

/* ---- POST api/update {url, name, newUrl, tag, max} */

static void post_update(const cJSON *in, lan_response_t *rs)
{
    const char *url = field_str(in, "url");
    int i = url ? store_source_index(url) : -1;
    if (i < 0) {
        reply_result(rs, 0, tr(S_PHONE_GONE));
        return;
    }
    char nurl[1024], name[1024];
    snprintf(nurl, sizeof(nurl), "%s", field_str(in, "newUrl") ? field_str(in, "newUrl") : url);
    snprintf(name, sizeof(name), "%s", field_str(in, "name") ? field_str(in, "name") : store_source(i)->name);
    str_trim(nurl);
    str_trim(name);
    int max = valid_max(field_int(in, "max", store_source(i)->max_articles));
    if (max < 0) {
        reply_max_invalid(rs);
        return;
    }
    int tag = field_int(in, "tag", store_source(i)->tag);
    if (tag && !tags_by_id(tag))
        tag = 0;

    src_result r = srcedit_rename(i, name, nurl);
    if (r != SRC_ADDED) {
        reply_result(rs, 0, src_message(r));
        return;
    }
    i = store_source_index(nurl);
    if (i < 0) { /* can't happen: it was just saved */
        reply_result(rs, 0, tr(S_PHONE_GONE));
        return;
    }
    cJSON *o = result(1, tr(S_SOURCE_SAVED));
    const source_t *s = store_source(i);
    if (s->tag != tag) { /* as the form's tag picker: saved now, then the question */
        store_set_source_tag(i, tag);
        store_save_sources();
        int untagged = srcedit_untagged(i, tag);
        if (tag && untagged) {
            char q[300];
            snprintf(q, sizeof(q), tr(S_TAG_EXISTING_Q), untagged);
            add_ask(o, "tag", s->url, tag, q, tr(S_TAG_ONLY_NEW), tr(S_TAG_THEM_TOO), NULL);
        }
    }
    if (s->max_articles != max) { /* as the form's maximum */
        store_set_source_max(i, max);
        store_save_sources();
        int over = store_source_over_max(i, max);
        if (over > 0) {
            char q[600];
            snprintf(q, sizeof(q), tr(S_MAX_OVER_Q), over);
            add_ask(o, "max", s->url, 0, q, tr(S_LATER), tr(S_MAX_DELETE_NOW), NULL);
        }
    }
    notify(1, S_PHONE_LOG_SAVED, s->name, 0);
    reply_json(rs, o);
}

/* ---- POST api/switch {url, on} */

static void post_switch(const cJSON *in, lan_response_t *rs)
{
    const char *url = field_str(in, "url");
    int i = url ? store_source_index(url) : -1;
    if (i < 0) {
        reply_result(rs, 0, tr(S_PHONE_GONE));
        return;
    }
    int on = field_bool(in, "on", 1);
    store_set_source_disabled(i, !on);
    store_save_sources();
    notify(0, on ? S_PHONE_LOG_ON : S_PHONE_LOG_OFF, store_source(i)->name, 0);
    reply_result(rs, 1, NULL);
}

/* ---- POST api/answer {kind: tag|max, url, tag, yes} */

static void post_answer(const cJSON *in, lan_response_t *rs)
{
    const char *kind = field_str(in, "kind"), *url = field_str(in, "url");
    int i = url ? store_source_index(url) : -1;
    if (i < 0 || !kind) {
        reply_result(rs, 0, tr(S_PHONE_GONE));
        return;
    }
    if (!field_bool(in, "yes", 0)) {
        reply_result(rs, 1, NULL);
        return;
    }
    if (!strcmp(kind, "tag")) {
        int tag = field_int(in, "tag", 0);
        if (tag && tags_by_id(tag) && store_source(i)->tag == tag) {
            store_tag_source_articles(url, tag);
            store_save_index();
        }
    } else if (!strcmp(kind, "max")) {
        srcedit_prune();
    }
    if (notify_)
        notify_(NULL, 1);
    reply_result(rs, 1, NULL);
}

/* ---- POST api/delete {urls: [...], keep} */

static void post_delete(const cJSON *in, lan_response_t *rs)
{
    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(in, "urls");
    int n = cJSON_GetArraySize(arr);
    if (!cJSON_IsArray(arr) || n <= 0) {
        reply_result(rs, 0, tr(S_SELECT_FIRST));
        return;
    }
    const char **urls = calloc((size_t)n, sizeof(char *));
    if (!urls) {
        reply_result(rs, 0, NULL);
        return;
    }
    int k = 0;
    const cJSON *u;
    cJSON_ArrayForEach(u, arr) if (cJSON_IsString(u)) urls[k++] = u->valuestring;
    int removed = srcedit_delete(urls, k, field_bool(in, "keep", 0));
    free(urls);
    if (!removed) {
        reply_result(rs, 0, tr(S_PHONE_GONE));
        return;
    }
    notify(1, S_PHONE_LOG_DELETED, NULL, removed);
    reply_result(rs, 1, NULL);
}

/* ---- POST api/import {text, folders: ask|yes|no} */

static void post_import(const cJSON *in, lan_response_t *rs)
{
    const char *text = field_str(in, "text");
    const char *folders = field_str(in, "folders");
    if (!text) {
        reply_result(rs, 0, tr(S_FILE_INVALID));
        return;
    }
    const char *p = text;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || (unsigned char)*p == 0xEF ||
           (unsigned char)*p == 0xBB || (unsigned char)*p == 0xBF)
        p++;
    int opml = *p == '<';
    /* Through a file, so a backup is read exactly as Add sources reads it. */
    char path[1100];
    store_path(path, sizeof(path), "phone-upload.tmp");
    if (file_write(path, text, strlen(text))) {
        reply_result(rs, 0, tr(S_FILE_INVALID));
        return;
    }
    srcfile_t f;
    int from_backup = 0;
    int n = srcedit_read_file(path, opml, &f, &from_backup);
    unlink(path);
    if (n < 0) {
        reply_result(rs, 0, tr(opml ? S_OPML_INVALID : S_FILE_INVALID));
        return;
    }
    int use_folders = 1; /* a JSON file's tags come back */
    if (opml && f.nfolders > 0) {
        if (!folders || !strcmp(folders, "ask")) {
            char q[256];
            snprintf(q, sizeof(q), tr(S_OPML_FOLDERS_Q), n, f.nfolders);
            srcfile_free(&f);
            cJSON *o = result(1, NULL);
            add_ask(o, "folders", NULL, 0, q, tr(S_NO), tr(S_YES), tr(S_CANCEL));
            reply_json(rs, o);
            return;
        }
        use_folders = !strcmp(folders, "yes");
    }
    int skipped = 0, new_tags = 0;
    int added = srcedit_import(&f, use_folders, &skipped, &new_tags);
    char msg[512];
    srcedit_import_message(msg, sizeof(msg), added, skipped, new_tags, from_backup);
    notify(added > 0, S_PHONE_LOG_FILE, NULL, added);
    reply_result(rs, 1, msg);
}

/* ---- fonts */

static void get_font(const char *name, lan_response_t *rs)
{
    static const struct {
        const char *name, *file;
    } fonts[] = {
        {"brand-latin.ttf", "brand/Literata36pt-Bold.ttf"},
        {"brand-arabic.ttf", "brand/Rakkas-Regular.ttf"},
        {"text.ttf", "IBMPlexSansArabic-Regular.ttf"},
        {"text-bold.ttf", "IBMPlexSansArabic-Bold.ttf"},
    };
    for (size_t i = 0; i < sizeof(fonts) / sizeof(fonts[0]); i++)
        if (!strcmp(name, fonts[i].name)) {
            char path[1300];
            snprintf(path, sizeof(path), "%s/%s", fonts_dir, fonts[i].file);
            size_t len = 0;
            char *data = file_read(path, &len);
            if (!data)
                break;
            if (!rs->body_static)
                free(rs->body);
            rs->status = 200;
            rs->type = "font/ttf";
            rs->body = data;
            rs->len = len;
            rs->body_static = 0;
            rs->cache = 1;
            return;
        }
    lan_reply(rs, 404, "text/plain; charset=utf-8", "Not Found");
}

/* ---- the router */

void lan_api_handle(const lan_request_t *rq, lan_response_t *rs, void *ud)
{
    (void)ud;
    size_t tl = strlen(token_);
    const char *p = rq->path;
    if (!tl || p[0] != '/' || strncmp(p + 1, token_, tl) || (p[1 + tl] != 0 && p[1 + tl] != '/')) {
        lan_reply(rs, 404, "text/plain; charset=utf-8", "Not Found");
        return;
    }
    last_request = time(NULL);
    const char *sub = p + 1 + tl;
    if (*sub == '/')
        sub++;
    int get = !strcmp(rq->method, "GET") || !strcmp(rq->method, "HEAD");

    if (get && *sub == 0) {
        rs->status = 200;
        rs->type = "text/html; charset=utf-8";
        rs->body = (char *)phone_html;
        rs->len = phone_html_len;
        rs->body_static = 1;
        return;
    }
    if (get && !strncmp(sub, "font/", 5)) {
        get_font(sub + 5, rs);
        return;
    }
    if (get && !strcmp(sub, "api/state")) {
        get_state(rs);
        return;
    }
    if (!strncmp(sub, "api/", 4) && strcmp(rq->method, "POST")) {
        lan_reply(rs, 405, "text/plain; charset=utf-8", "Method Not Allowed");
        return;
    }
    if (strncmp(sub, "api/", 4)) {
        lan_reply(rs, 404, "text/plain; charset=utf-8", "Not Found");
        return;
    }
    cJSON *in = cJSON_ParseWithLength(rq->body ? rq->body : "", rq->body_len);
    if (!cJSON_IsObject(in)) {
        cJSON_Delete(in);
        lan_reply(rs, 400, "text/plain; charset=utf-8", "Bad Request");
        return;
    }
    const char *call = sub + 4;
    if (!strcmp(call, "add"))
        post_add(in, rs);
    else if (!strcmp(call, "update"))
        post_update(in, rs);
    else if (!strcmp(call, "switch"))
        post_switch(in, rs);
    else if (!strcmp(call, "answer"))
        post_answer(in, rs);
    else if (!strcmp(call, "delete"))
        post_delete(in, rs);
    else if (!strcmp(call, "import"))
        post_import(in, rs);
    else
        lan_reply(rs, 404, "text/plain; charset=utf-8", "Not Found");
    cJSON_Delete(in);
}
