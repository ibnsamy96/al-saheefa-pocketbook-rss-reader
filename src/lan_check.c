/* The phone page's Check feeds (Remote control): start a check, follow it,
 * pick headlines, download them, stop. The work is remote_job.c's; the
 * words are the progress overlay's (sync_row_text). */
#include "lan_api_int.h"
#include "remote_job.h"
#include "store.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cancel_sent;

static const char *state_key(sync_state_t s)
{
    static const char *const k[] = {"waiting", "feed",  "articles", "done",   "headlines",
                                    "nonew",   "partial", "failed", "skipped"};
    return (unsigned)s < sizeof(k) / sizeof(k[0]) ? k[s] : "waiting";
}

/* A stopped download taken back: what this line had downloaded is gone. */
static int row_removed(const sync_row_t *r)
{
    int n;
    return remote_job_stop_outcome(&n) == JOB_STOP_REMOVED &&
           (r->state == SS_DONE || r->state == SS_PARTIAL || (r->state == SS_SKIPPED && r->done > 0));
}

/* The overlay's first summary line. */
static void summary(char *buf, size_t n, const sync_result_t *res)
{
    int count;
    job_stop_t out = remote_job_stop_outcome(&count);
    if (remote_job_kind() == JOB_CHECK)
        snprintf(buf, n, tr(S_HEADLINES_FOUND), res->headlines, res->new_headlines);
    else if (out == JOB_STOP_KEPT)
        snprintf(buf, n, tr(S_STOPPED_KEPT), count);
    else if (out == JOB_STOP_REMOVED)
        snprintf(buf, n, tr(S_STOPPED_REMOVED), count);
    else
        snprintf(buf, n, tr(S_NEW_ARTICLES), res->new_articles);
}

void lan_check_settle(void)
{
    int k = remote_job_settle();
    if (k == JOB_NONE)
        return;
    sync_row_t *rows;
    int n, finished;
    sync_result_t res;
    remote_job_status(&rows, &n, &finished, &res);
    free(rows);
    char line[300];
    summary(line, sizeof(line), &res);
    lapi_notify_line(line, k == JOB_DOWNLOAD); /* new articles: the list again */
}

/* GET api/job */
void lan_check_job(lan_response_t *rs)
{
    lan_check_settle();
    sync_row_t *rows;
    int n, finished;
    sync_result_t res;
    remote_job_status(&rows, &n, &finished, &res);
    job_kind_t kind = remote_job_kind();
    int running = remote_job_running();
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "kind", kind == JOB_CHECK ? "check" : kind == JOB_DOWNLOAD ? "download" : "");
    cJSON_AddBoolToObject(o, "running", running);
    cJSON_AddBoolToObject(o, "finished", !running && kind != JOB_NONE);
    cJSON_AddBoolToObject(o, "stopping", running && cancel_sent);
    cJSON_AddStringToObject(o, "title", !running && kind != JOB_NONE ? tr(S_REFRESH_FINISHED)
                                        : kind == JOB_DOWNLOAD     ? tr(S_DOWNLOADING)
                                                                   : tr(S_REFRESHING));
    int done_rows = 0, offline = n > 0;
    cJSON *a = cJSON_AddArrayToObject(o, "rows");
    for (int i = 0; i < n; i++) {
        char text[200];
        int removed = row_removed(&rows[i]);
        sync_row_text(&rows[i], removed, text, sizeof(text));
        cJSON *e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "name", rows[i].name ? rows[i].name : "");
        cJSON_AddStringToObject(e, "state", removed ? "removed" : state_key(rows[i].state));
        cJSON_AddStringToObject(e, "text", text);
        cJSON_AddItemToArray(a, e);
        done_rows += rows[i].state >= SS_DONE;
        offline &= rows[i].state == SS_FAILED && rows[i].error == SE_NO_INTERNET;
    }
    char count[40];
    snprintf(count, sizeof(count), "%d / %d", done_rows, n);
    cJSON_AddStringToObject(o, "count", count);
    if (!running && kind != JOB_NONE) {
        char l1[200], l2[300];
        summary(l1, sizeof(l1), &res);
        snprintf(l2, sizeof(l2), tr(S_SOURCES_SUMMARY), res.ok_sources, res.partial_sources, res.failed_sources);
        cJSON_AddStringToObject(o, "summary", l1);
        cJSON_AddStringToObject(o, "sourcesSummary", l2);
        if (offline)
            cJSON_AddStringToObject(o, "msg", tr(S_NO_CONNECTION));
        cJSON_AddNumberToObject(o, "headlines", kind == JOB_CHECK ? remote_job_headlines()->n : 0);
    }
    free(rows);
    lapi_reply_json(rs, o);
}

/* GET api/headlines: the last check's, grouped by source; now seen. */
void lan_check_headlines(lan_response_t *rs)
{
    lan_check_settle();
    cJSON *o = cJSON_CreateObject();
    cJSON *groups = cJSON_AddArrayToObject(o, "sources");
    cJSON *items = cJSON_AddArrayToObject(o, "items");
    const headlines_t *hl = remote_job_headlines();
    if (remote_job_kind() == JOB_CHECK && !remote_job_running()) {
        const char *last = NULL;
        int g = -1;
        for (int i = 0; i < hl->n; i++) {
            const headline_t *h = &hl->items[i];
            if (!last || strcmp(last, h->source_url)) {
                last = h->source_url;
                g++;
                cJSON_AddItemToArray(groups, cJSON_CreateString(h->source_name ? h->source_name : ""));
            }
            cJSON *e = cJSON_CreateObject();
            cJSON_AddStringToObject(e, "id", h->id);
            cJSON_AddNumberToObject(e, "src", g);
            cJSON_AddStringToObject(e, "title", h->title && *h->title ? h->title : "-");
            cJSON_AddNumberToObject(e, "date", (double)h->date);
            cJSON_AddBoolToObject(e, "new", h->is_new);
            cJSON_AddBoolToObject(e, "suggested", h->suggested);
            cJSON_AddBoolToObject(e, "excluded", h->excluded);
            cJSON_AddBoolToObject(e, "picked", h->picked && !h->excluded);
            cJSON_AddItemToArray(items, e);
        }
        remote_job_headlines_shown();
    }
    lapi_reply_json(rs, o);
}

/* POST api/check/start {} */
static void post_start(lan_response_t *rs)
{
    if (store_source_count() == 0) {
        lapi_reply_result(rs, 0, tr(S_NO_SOURCES));
        return;
    }
    if (store_enabled_source_count() == 0) {
        lapi_reply_result(rs, 0, tr(S_ALL_DISABLED));
        return;
    }
    cancel_sent = 0;
    if (remote_job_start_check() != 0) {
        lapi_reply_result(rs, 0, tr(S_PHONE_BUSY));
        return;
    }
    lapi_reply_result(rs, 1, NULL);
}

/* POST api/download {ids: [...]} */
static void post_download(const cJSON *in, lan_response_t *rs)
{
    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(in, "ids");
    int n = cJSON_IsArray(arr) ? cJSON_GetArraySize(arr) : 0;
    const char **ids = calloc(n > 0 ? (size_t)n : 1, sizeof(char *));
    if (!ids) {
        lapi_reply_result(rs, 0, NULL);
        return;
    }
    int k = 0;
    const cJSON *v;
    if (n > 0)
        cJSON_ArrayForEach(v, arr) if (cJSON_IsString(v)) ids[k++] = v->valuestring;
    cancel_sent = 0;
    int r = remote_job_start_download(ids, k);
    free(ids);
    if (r == -2)
        lapi_reply_result(rs, 0, tr(S_TICK_HEADLINES_FIRST));
    else if (r != 0)
        lapi_reply_result(rs, 0, tr(S_PHONE_BUSY));
    else
        lapi_reply_result(rs, 1, NULL);
}

/* POST api/job/stop {remove}: remove is the answer to "keep or remove the
 * articles downloaded so far?" (downloads only). */
static void post_stop(const cJSON *in, lan_response_t *rs)
{
    if (remote_job_running()) {
        cancel_sent = 1;
        remote_job_cancel(lapi_bool(in, "remove", 0));
    }
    lapi_reply_result(rs, 1, NULL);
}

int lan_check_post(const char *call, const cJSON *in, lan_response_t *rs)
{
    if (!strcmp(call, "check/start"))
        post_start(rs);
    else if (!strcmp(call, "download"))
        post_download(in, rs);
    else if (!strcmp(call, "job/stop"))
        post_stop(in, rs);
    else
        return 0;
    return 1;
}
