/* The phone page's API (Remote control): the page, the app's fonts, its
 * words, and the router to each part (lan_sources.c, lan_words.c,
 * lan_tags.c, lan_check.c). While a check or download from the phone runs,
 * only its progress and Stop answer; the rest says "busy". */
#include "lan_api.h"

#include "lan_api_int.h"
#include "remote_job.h"
#include "store.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
void lan_api_tick(void) { lan_check_settle(); }

void lapi_notify_line(const char *line, int changed)
{
    if (notify_)
        notify_(line, changed);
}

void lapi_notify(int changed, str_id fmt, const char *s, int n)
{
    char line[600];
    if (s)
        snprintf(line, sizeof(line), tr(fmt), s);
    else
        snprintf(line, sizeof(line), tr(fmt), n);
    lapi_notify_line(line, changed);
}

/* ---- the page's strings: the app's own words, by a short name */

static const struct {
    const char *key;
    str_id id;
} page_strings[] = {
    {"title", S_PHONE},
    {"lead", S_PHONE_LEAD},
    {"back", S_BACK},
    {"ok", S_OK},
    {"done", S_DONE},
    {"save", S_SAVE},
    {"cancel", S_CANCEL},
    {"delete", S_DELETE},
    {"close", S_CLOSE},
    {"lost", S_PHONE_LOST},
    {"busy", S_PHONE_BUSY},
    {"net", S_PHONE_NET},
    /* sources */
    {"sources", S_SOURCES},
    {"sourcesD", S_SOURCES_D},
    {"noSources", S_NO_SOURCES},
    {"add", S_ADD},
    {"addSource", S_ADD_SOURCE},
    {"addSources", S_ADD_SOURCES},
    {"addHint", S_ADD_ONE_HINT},
    {"importJson", S_IMPORT_JSON},
    {"importOpml", S_IMPORT_OPML},
    {"jsonHint", S_PHONE_JSON_HINT},
    {"opmlHint", S_PHONE_OPML_HINT},
    {"chooseFile", S_CHOOSE_FILE},
    {"pickJson", S_PHONE_PICK_JSON},
    {"pickOpml", S_PHONE_PICK_OPML},
    {"tooBig", S_PHONE_TOO_BIG},
    {"emptyFile", S_PHONE_EMPTY_FILE},
    {"readFail", S_PHONE_READ_FAIL},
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
    /* words */
    {"followed", S_SUGGESTED_WORDS},
    {"followedD", S_SUGGEST_D},
    {"followedIntro", S_SUGGEST_INTRO},
    {"noFollowed", S_NO_FOLLOWED},
    {"muted", S_EXCLUDED_WORDS},
    {"mutedD", S_EXCLUDE_D},
    {"mutedIntro", S_EXCLUDE_INTRO},
    {"noMuted", S_NO_MUTED},
    {"addWord", S_ADD_WORD},
    {"wordTitle", S_WORD_TITLE},
    {"wordsN", S_KEYWORDS_N},
    {"wordsFull", S_WORDS_FULL},
    {"tickForMe", S_TICK_FOR_ME},
    {"tickForMeD", S_TICK_FOR_ME_D},
    /* tags */
    {"tags", S_TAGS},
    {"tagsD", S_TAGS_D},
    {"tagsN", S_TAGS_COUNT},
    {"tagsEmpty", S_TAGS_EMPTY},
    {"tagNew", S_TAG_NEW},
    {"tagEdit", S_TAG_EDIT},
    {"tagName", S_TAG_NAME},
    {"tagNameTitle", S_TAG_NAME_TITLE},
    {"tagColor", S_TAG_COLOR},
    {"tagColorNote", S_TAG_COLOR_NOTE},
    {"tagPreview", S_TAG_PREVIEW},
    {"tagArticles", S_TAG_ARTICLES_N},
    {"tagDeleteQ", S_TAG_DELETE_Q},
    {"tagFull", S_TAG_FULL},
    {"tagEmptyName", S_TAG_EMPTY_NAME},
    /* check feeds */
    {"check", S_REFRESH},
    {"checkD", S_PHONE_CHECK_D},
    {"stop", S_STOP},
    {"stopping", S_STOPPING},
    {"stopQ", S_STOP_Q},
    {"keepThem", S_KEEP_THEM},
    {"removeThem", S_REMOVE_THEM},
    {"headlines", S_HEADLINES},
    {"newTag", S_NEW_TAG},
    {"mutedTag", S_EXCLUDED_TAG},
    {"hiddenN", S_HL_HIDDEN_N},
    {"show", S_SHOW},
    {"hide", S_HIDE},
    {"search", S_HL_SEARCH_TITLE},
    {"hlNone", S_HL_NONE},
    {"hlResults", S_HL_RESULTS},
    {"downloadN", S_HL_DOWNLOAD_N},
    {"downloadAllN", S_HL_DOWNLOAD_ALL_N},
    {"tickFirst", S_TICK_HEADLINES_FIRST},
    {"discardQ", S_HL_DISCARD_Q},
    {"discard", S_HL_DISCARD},
};

/* ---- replies and request fields */

void lapi_reply_json(lan_response_t *rs, cJSON *o)
{
    char *t = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    lan_reply(rs, 200, "application/json; charset=utf-8", t ? t : "{}");
    free(t);
}

cJSON *lapi_result(int ok, const char *msg)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", ok);
    if (msg)
        cJSON_AddStringToObject(o, "msg", msg);
    return o;
}

void lapi_reply_result(lan_response_t *rs, int ok, const char *msg) { lapi_reply_json(rs, lapi_result(ok, msg)); }

void lapi_add_ask(cJSON *o, const char *kind, const char *url, int tag, const char *text, const char *no,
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

void lapi_hex(char out[8], uint32_t c) { snprintf(out, 8, "#%06X", (unsigned)(c & 0xFFFFFF)); }

const char *lapi_str(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

int lapi_int(const cJSON *o, const char *k, int def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? (int)v->valuedouble : def;
}

int lapi_bool(const cJSON *o, const char *k, int def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsBool(v) ? cJSON_IsTrue(v) : def;
}

/* ---- GET api/strings: what never changes while the page is open (no store) */

static void get_strings(lan_response_t *rs)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "lang", i18n_code(i18n_lang()));
    cJSON_AddBoolToObject(o, "rtl", i18n_rtl());
    cJSON_AddNumberToObject(o, "maxLimit", STORE_MAX_ARTICLES_LIMIT);
    cJSON *th = cJSON_AddObjectToObject(o, "theme");
    static const char *const tn[5] = {"bg", "ink", "dark", "gray", "light"};
    for (int i = 0; i < 5; i++) {
        char h[8];
        lapi_hex(h, theme_[i]);
        cJSON_AddStringToObject(th, tn[i], h);
    }
    lan_tags_strings(o);
    cJSON *st = cJSON_AddObjectToObject(o, "s");
    for (size_t i = 0; i < sizeof(page_strings) / sizeof(page_strings[0]); i++)
        cJSON_AddStringToObject(st, page_strings[i].key, tr(page_strings[i].id));
    lapi_reply_json(rs, o);
}

/* ---- GET api/state: the sources, words and tags now */

static void get_state(lan_response_t *rs)
{
    cJSON *o = cJSON_CreateObject();
    lan_sources_state(o);
    lan_words_state(o);
    lan_tags_state(o);
    lapi_reply_json(rs, o);
}

static void reply_busy(lan_response_t *rs)
{
    cJSON *o = lapi_result(0, tr(S_PHONE_BUSY));
    cJSON_AddBoolToObject(o, "busy", 1);
    char *t = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    lan_reply(rs, 409, "application/json; charset=utf-8", t ? t : "{}");
    free(t);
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
    lan_check_settle();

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
    if (strncmp(sub, "api/", 4)) {
        lan_reply(rs, 404, "text/plain; charset=utf-8", "Not Found");
        return;
    }
    const char *call = sub + 4;
    if (get && !strcmp(call, "strings")) {
        get_strings(rs);
        return;
    }
    if (get && !strcmp(call, "job")) {
        lan_check_job(rs);
        return;
    }
    int busy = remote_job_running();
    if (get) {
        if (busy)
            reply_busy(rs);
        else if (!strcmp(call, "state"))
            get_state(rs);
        else if (!strcmp(call, "headlines"))
            lan_check_headlines(rs);
        else
            lan_reply(rs, 405, "text/plain; charset=utf-8", "Method Not Allowed");
        return;
    }
    if (strcmp(rq->method, "POST")) {
        lan_reply(rs, 405, "text/plain; charset=utf-8", "Method Not Allowed");
        return;
    }
    cJSON *in = cJSON_ParseWithLength(rq->body ? rq->body : "", rq->body_len);
    if (!cJSON_IsObject(in)) {
        cJSON_Delete(in);
        lan_reply(rs, 400, "text/plain; charset=utf-8", "Bad Request");
        return;
    }
    if (busy && strcmp(call, "job/stop"))
        reply_busy(rs);
    else if (!lan_sources_post(call, in, rs) && !lan_words_post(call, in, rs) && !lan_tags_post(call, in, rs) &&
             !lan_check_post(call, in, rs))
        lan_reply(rs, 404, "text/plain; charset=utf-8", "Not Found");
    cJSON_Delete(in);
}
