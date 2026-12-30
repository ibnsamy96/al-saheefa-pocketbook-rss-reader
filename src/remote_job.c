#include "remote_job.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int (*runner)(void (*fn)(void *), void *ud);
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int running;   /* guarded by lock: the worker clears it */
static int ended;     /* the worker has ended and remote_job_settle hasn't seen it yet */
static job_kind_t kind;
static sync_status_t *st;
static headlines_t hl;
static int shown;     /* the check's headlines were marked seen */
static int stop_choice; /* a stopped download: 0 none asked, 1 keep, 2 remove */
static job_stop_t stop_outcome;
static int stop_count;

void remote_job_set_runner(int (*run)(void (*fn)(void *), void *ud)) { runner = run; }

int remote_job_running(void)
{
    pthread_mutex_lock(&lock);
    int r = running;
    pthread_mutex_unlock(&lock);
    return r;
}

job_kind_t remote_job_kind(void) { return kind; }

static void worker(void *ud)
{
    (void)ud;
    sync_result_t res;
    if (kind == JOB_CHECK)
        sync_check(st, &hl, &res);
    else
        sync_download(st, &hl, &res);
    pthread_mutex_lock(&lock);
    running = 0;
    ended = 1;
    pthread_mutex_unlock(&lock);
}

static void run(void)
{
    stop_choice = 0;
    stop_outcome = JOB_STOP_NONE;
    stop_count = 0;
    pthread_mutex_lock(&lock);
    running = 1;
    ended = 0;
    pthread_mutex_unlock(&lock);
    if (!runner || runner(worker, NULL) != 0)
        worker(NULL); /* no thread: to the end, here */
}

void remote_job_drop(void)
{
    if (remote_job_running())
        return;
    headlines_free(&hl);
    sync_status_free(st);
    st = NULL;
    kind = JOB_NONE;
    shown = 0;
    stop_choice = 0;
    stop_outcome = JOB_STOP_NONE;
    stop_count = 0;
    pthread_mutex_lock(&lock);
    ended = 0;
    pthread_mutex_unlock(&lock);
}

int remote_job_start_check(void)
{
    if (remote_job_running())
        return -1;
    remote_job_settle();
    remote_job_drop();
    st = sync_status_new();
    if (!st)
        return -1;
    kind = JOB_CHECK;
    run();
    return 0;
}

int remote_job_start_download(const char *const *ids, int n)
{
    if (remote_job_running())
        return -1;
    remote_job_settle();
    if (kind != JOB_CHECK || !hl.n)
        return -2;
    int picked = 0;
    for (int i = 0; i < hl.n; i++) {
        hl.items[i].picked = 0;
        for (int k = 0; k < n && !hl.items[i].picked; k++)
            if (ids[k] && !strcmp(ids[k], hl.items[i].id))
                hl.items[i].picked = 1;
        picked += hl.items[i].picked;
    }
    if (!picked)
        return -2;
    sync_status_t *dl = sync_status_new_download(&hl);
    if (!dl)
        return -1;
    sync_status_free(st);
    st = dl;
    kind = JOB_DOWNLOAD;
    run();
    return 0;
}

unsigned remote_job_status(sync_row_t **rows, int *nrows, int *finished, sync_result_t *res)
{
    if (!st) {
        *rows = NULL;
        *nrows = 0;
        *finished = 0;
        memset(res, 0, sizeof(*res));
        return 0;
    }
    unsigned v = sync_status_get(st, rows, nrows, finished, res);
    /* The worker may still be finishing after the status says so. */
    if (remote_job_running())
        *finished = 0;
    return v * 4u + (unsigned)stop_outcome + (*finished ? 0x80000000u : 0);
}

void remote_job_cancel(int remove)
{
    if (!remote_job_running() || !st)
        return;
    sync_status_cancel(st);
    if (kind == JOB_DOWNLOAD && !stop_choice)
        stop_choice = remove ? 2 : 1;
}

job_stop_t remote_job_stop_outcome(int *count)
{
    if (count)
        *count = stop_count;
    return stop_outcome;
}

int remote_job_settle(void)
{
    pthread_mutex_lock(&lock);
    int just = !running && ended;
    if (just)
        ended = 0;
    pthread_mutex_unlock(&lock);
    if (!just)
        return 0;
    if (kind == JOB_DOWNLOAD && stop_choice) {
        stop_count = sync_stopped_download(&hl, stop_choice == 2);
        stop_outcome = stop_choice == 2 ? JOB_STOP_REMOVED : JOB_STOP_KEPT;
    }
    return (int)kind;
}

headlines_t *remote_job_headlines(void) { return &hl; }

void remote_job_headlines_shown(void)
{
    if (shown || kind != JOB_CHECK || remote_job_running() || !hl.n)
        return;
    shown = 1;
    headlines_mark_seen(&hl);
}

int remote_job_stop_wait(int timeout_ms)
{
    remote_job_cancel(0);
    struct timespec ts = {0, 20 * 1000000L};
    for (int waited = 0; remote_job_running() && waited < timeout_ms; waited += 20)
        nanosleep(&ts, NULL);
    remote_job_settle();
    return remote_job_running() ? -1 : 0;
}
