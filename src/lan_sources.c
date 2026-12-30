/* The phone page's sources (Remote control): add, edit, turn on or off,
 * delete, and import a file, as the app's sources screens do (srcedit.c). */
#include "lan_api_int.h"
#include "srcedit.h"
#include "store.h"
#include "tags.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* A maximum as the form takes it: 0 (no limit) to the limit; -1 otherwise. */
static int valid_max(int max) { return max >= 0 && max <= STORE_MAX_ARTICLES_LIMIT ? max : -1; }

static void reply_max_invalid(lan_response_t *rs)
{
    char msg[300];
    snprintf(msg, sizeof(msg), tr(S_MAX_INVALID), STORE_MAX_ARTICLES_LIMIT);
    lapi_reply_result(rs, 0, msg);
}

static const char *src_message(src_result r)
{
    return r == SRC_DUPLICATE ? tr(S_SOURCE_EXISTS) : tr(S_INVALID_URL);
}

/* ---- POST api/add {name, url, tag, max} */

static void post_add(const cJSON *in, lan_response_t *rs)
{
    char url[1024], name[1024];
    snprintf(url, sizeof(url), "%s", lapi_str(in, "url") ? lapi_str(in, "url") : "");
    snprintf(name, sizeof(name), "%s", lapi_str(in, "name") ? lapi_str(in, "name") : "");
    str_trim(url);
    str_trim(name);
    int max = valid_max(lapi_int(in, "max", 0));
    if (max < 0) {
        reply_max_invalid(rs);
        return;
    }
    int tag = lapi_int(in, "tag", 0);
    src_result r = srcedit_add(name, url, tags_by_id(tag) ? tag : 0, max);
    if (r != SRC_ADDED) {
        lapi_reply_result(rs, 0, src_message(r));
        return;
    }
    lapi_notify(1, S_PHONE_LOG_ADDED, store_source(store_source_count() - 1)->name, 0);
    lapi_reply_result(rs, 1, tr(S_SOURCE_ADDED));
}

/* ---- POST api/update {url, name, newUrl, tag, max} */

static void post_update(const cJSON *in, lan_response_t *rs)
{
    const char *url = lapi_str(in, "url");
    int i = url ? store_source_index(url) : -1;
    if (i < 0) {
        lapi_reply_result(rs, 0, tr(S_PHONE_GONE));
        return;
    }
    char nurl[1024], name[1024];
    snprintf(nurl, sizeof(nurl), "%s", lapi_str(in, "newUrl") ? lapi_str(in, "newUrl") : url);
    snprintf(name, sizeof(name), "%s", lapi_str(in, "name") ? lapi_str(in, "name") : store_source(i)->name);
    str_trim(nurl);
    str_trim(name);
    int max = valid_max(lapi_int(in, "max", store_source(i)->max_articles));
    if (max < 0) {
        reply_max_invalid(rs);
        return;
    }
    int tag = lapi_int(in, "tag", store_source(i)->tag);
    if (tag && !tags_by_id(tag))
        tag = 0;

    src_result r = srcedit_rename(i, name, nurl);
    if (r != SRC_ADDED) {
        lapi_reply_result(rs, 0, src_message(r));
        return;
    }
    i = store_source_index(nurl);
    if (i < 0) { /* can't happen: it was just saved */
        lapi_reply_result(rs, 0, tr(S_PHONE_GONE));
        return;
    }
    cJSON *o = lapi_result(1, tr(S_SOURCE_SAVED));
    const source_t *s = store_source(i);
    if (s->tag != tag) { /* as the form's tag picker: saved now, then the question */
        store_set_source_tag(i, tag);
        store_save_sources();
        int untagged = srcedit_untagged(i, tag);
        if (tag && untagged) {
            char q[300];
            snprintf(q, sizeof(q), tr(S_TAG_EXISTING_Q), untagged);
            lapi_add_ask(o, "tag", s->url, tag, q, tr(S_TAG_ONLY_NEW), tr(S_TAG_THEM_TOO), NULL);
        }
    }
    if (s->max_articles != max) { /* as the form's maximum */
        store_set_source_max(i, max);
        store_save_sources();
        int over = store_source_over_max(i, max);
        if (over > 0) {
            char q[600];
            snprintf(q, sizeof(q), tr(S_MAX_OVER_Q), over);
            lapi_add_ask(o, "max", s->url, 0, q, tr(S_LATER), tr(S_MAX_DELETE_NOW), NULL);
        }
    }
    lapi_notify(1, S_PHONE_LOG_SAVED, s->name, 0);
    lapi_reply_json(rs, o);
}

/* ---- POST api/switch {url, on} */

static void post_switch(const cJSON *in, lan_response_t *rs)
{
    const char *url = lapi_str(in, "url");
    int i = url ? store_source_index(url) : -1;
    if (i < 0) {
        lapi_reply_result(rs, 0, tr(S_PHONE_GONE));
        return;
    }
    int on = lapi_bool(in, "on", 1);
    store_set_source_disabled(i, !on);
    store_save_sources();
    lapi_notify(0, on ? S_PHONE_LOG_ON : S_PHONE_LOG_OFF, store_source(i)->name, 0);
    lapi_reply_result(rs, 1, NULL);
}

/* ---- POST api/answer {kind: tag|max, url, tag, yes} */

static void post_answer(const cJSON *in, lan_response_t *rs)
{
    const char *kind = lapi_str(in, "kind"), *url = lapi_str(in, "url");
    int i = url ? store_source_index(url) : -1;
    if (i < 0 || !kind) {
        lapi_reply_result(rs, 0, tr(S_PHONE_GONE));
        return;
    }
    if (!lapi_bool(in, "yes", 0)) {
        lapi_reply_result(rs, 1, NULL);
        return;
    }
    if (!strcmp(kind, "tag")) {
        int tag = lapi_int(in, "tag", 0);
        if (tag && tags_by_id(tag) && store_source(i)->tag == tag) {
            store_tag_source_articles(url, tag);
            store_save_index();
        }
    } else if (!strcmp(kind, "max")) {
        srcedit_prune();
    }
    lapi_notify_line(NULL, 1);
    lapi_reply_result(rs, 1, NULL);
}

/* ---- POST api/delete {urls: [...], keep} */

static void post_delete(const cJSON *in, lan_response_t *rs)
{
    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(in, "urls");
    int n = cJSON_GetArraySize(arr);
    if (!cJSON_IsArray(arr) || n <= 0) {
        lapi_reply_result(rs, 0, tr(S_SELECT_FIRST));
        return;
    }
    const char **urls = calloc((size_t)n, sizeof(char *));
    if (!urls) {
        lapi_reply_result(rs, 0, NULL);
        return;
    }
    int k = 0;
    const cJSON *u;
    cJSON_ArrayForEach(u, arr) if (cJSON_IsString(u)) urls[k++] = u->valuestring;
    int removed = srcedit_delete(urls, k, lapi_bool(in, "keep", 0));
    free(urls);
    if (!removed) {
        lapi_reply_result(rs, 0, tr(S_PHONE_GONE));
        return;
    }
    lapi_notify(1, S_PHONE_LOG_DELETED, NULL, removed);
    lapi_reply_result(rs, 1, NULL);
}

/* ---- POST api/import {kind: json|opml, text, folders: ask|yes|no}
 * As Add sources' two buttons: a JSON file (a sources file, or a backup's
 * sources) or an OPML file, each read only as its kind. */

static void post_import(const cJSON *in, lan_response_t *rs)
{
    const char *text = lapi_str(in, "text");
    const char *folders = lapi_str(in, "folders");
    const char *kind = lapi_str(in, "kind");
    int opml = kind && !strcmp(kind, "opml");
    const char *bad = tr(opml ? S_OPML_INVALID : S_FILE_INVALID);
    if (!text) {
        lapi_reply_result(rs, 0, bad);
        return;
    }
    const char *p = text;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    if (!*p) {
        lapi_reply_result(rs, 0, tr(S_PHONE_EMPTY_FILE));
        return;
    }
    /* Through a file, so a backup is read exactly as Add sources reads it. */
    char path[1100];
    store_path(path, sizeof(path), "phone-upload.tmp");
    if (file_write(path, text, strlen(text))) {
        lapi_reply_result(rs, 0, bad);
        return;
    }
    srcfile_t f;
    int from_backup = 0;
    int n = srcedit_read_file(path, opml, &f, &from_backup);
    unlink(path);
    if (n < 0) {
        lapi_reply_result(rs, 0, bad);
        return;
    }
    int use_folders = 1; /* a JSON file's tags come back */
    if (opml && f.nfolders > 0) {
        if (!folders || !strcmp(folders, "ask")) {
            char q[256];
            snprintf(q, sizeof(q), tr(S_OPML_FOLDERS_Q), n, f.nfolders);
            srcfile_free(&f);
            cJSON *o = lapi_result(1, NULL);
            lapi_add_ask(o, "folders", NULL, 0, q, tr(S_NO), tr(S_YES), tr(S_CANCEL));
            lapi_reply_json(rs, o);
            return;
        }
        use_folders = !strcmp(folders, "yes");
    }
    int skipped = 0, new_tags = 0;
    int added = srcedit_import(&f, use_folders, &skipped, &new_tags);
    char msg[512];
    srcedit_import_message(msg, sizeof(msg), added, skipped, new_tags, from_backup);
    lapi_notify(added > 0, S_PHONE_LOG_FILE, NULL, added);
    lapi_reply_result(rs, 1, msg);
}

int lan_sources_post(const char *call, const cJSON *in, lan_response_t *rs)
{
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
        return 0;
    return 1;
}

void lan_sources_state(cJSON *o)
{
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
}
