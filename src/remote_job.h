/* remote_job: Check feeds and downloads started from the phone page
 * (Remote control).
 *
 * One job at a time: a check (sync_check), whose headlines stay here for the
 * phone to pick from, or a download of the picked ones (sync_download). The
 * job runs through the runner the app sets (a worker thread on the reader);
 * while it runs the store belongs to it, so the page's other calls wait
 * (lan_api answers "busy").
 *
 * Everything here is called on the app's main thread, except what the
 * runner runs. */
#ifndef REMOTE_JOB_H
#define REMOTE_JOB_H

#include "sync.h"

typedef enum { JOB_NONE = 0, JOB_CHECK, JOB_DOWNLOAD } job_kind_t;

/* How a stopped download ended. */
typedef enum { JOB_STOP_NONE = 0, JOB_STOP_KEPT, JOB_STOP_REMOVED } job_stop_t;

/* Runs fn(ud) in the background and returns 0, or returns -1 (then the job
 * runs here, to the end). Without a runner, jobs run here. */
void remote_job_set_runner(int (*run)(void (*fn)(void *), void *ud));

/* Starts a check. 0, or -1 when a job is still running. The last check's
 * headlines are dropped. */
int remote_job_start_check(void);
/* Downloads the last check's headlines with these ids (the others are not
 * picked). 0; -1 busy; -2 none of them is a headline of the last check. */
int remote_job_start_download(const char *const *ids, int n);

/* 1 while the worker runs. */
int remote_job_running(void);
job_kind_t remote_job_kind(void);
/* The job's lines and outcome, as sync_status_get (rows: malloc'd, may be
 * NULL when there is no job). Returns a number that changes with them. */
unsigned remote_job_status(sync_row_t **rows, int *nrows, int *finished, sync_result_t *res);
/* Stop the job. For a download, remove says what happens to the articles
 * saved so far once it has stopped: kept (0) or taken back (1). */
void remote_job_cancel(int remove);
/* After a stopped download: kept or removed, and how many. */
job_stop_t remote_job_stop_outcome(int *count);
/* Applies what waits for the worker to end (a stopped download's answer).
 * Returns the kind of job that has just ended (JOB_DOWNLOAD: the articles
 * changed), or JOB_NONE. */
int remote_job_settle(void);

/* The last check's headlines (n 0 when none). Valid until the next start or
 * remote_job_drop. */
headlines_t *remote_job_headlines(void);
/* Marks the headlines seen, once per check (the headlines page does it when
 * it opens). */
void remote_job_headlines_shown(void);

/* Stops a running job, keeping what was saved, and waits up to timeout_ms
 * for it to end. Returns 0 when nothing runs any more. */
int remote_job_stop_wait(int timeout_ms);
/* Frees the headlines and status (only when nothing runs). */
void remote_job_drop(void);

#endif
