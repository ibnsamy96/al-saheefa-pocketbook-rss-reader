/* Host tool: runs a real refresh into a data folder.
 * Usage: refresh_cli <data_dir> [--import FILE] [--add NAME URL]... [--cancel-after SECONDS]
 *        refresh_cli <data_dir> --backup FILE | --restore FILE
 * --import adds the sources of a JSON or OPML file once (folders become tags).
 * --cancel-after presses Cancel from another thread, like the overlay does.
 * --backup and --restore make or restore a full backup instead of a refresh,
 * and print how long it took and the most memory the process used. */
#include "backup.h"
#include "img.h"
#include "net.h"
#include "srcfile.h"
#include "store.h"
#include "sync.h"
#include "tags.h"
#include "util.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

static const char *state_names[] = {"waiting", "loading feed", "articles", "done", "headlines", "no new", "partly done",
                                     "failed", "skipped"};
static const char *error_names[] = {"", "no internet", "timeout", "not found", "invalid feed", "server error",
                                    "unknown error"};

static sync_status_t *st;
static int cancel_after = -1;

static void *canceller(void *ud)
{
    (void)ud;
    sleep((unsigned)cancel_after);
    printf("-- cancel --\n");
    sync_status_cancel(st);
    return NULL;
}

static double seconds(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

/* The most memory the process has used so far, in KB. */
static long peak_kb(void)
{
    struct rusage u;
    getrusage(RUSAGE_SELF, &u);
    return u.ru_maxrss;
}

static int backup_cmd(const char *what, const char *path)
{
    int restore = !strcmp(what, "--restore");
    long before = peak_kb();
    double t = seconds();
    backup_info_t info;
    backup_result_t r = restore ? backup_restore(path, &info, NULL, NULL) : backup_write(path, &info, NULL, NULL);
    printf("%s %s: result %d (0 is OK), %d sources, %d tags, %d articles, %d notes, %lld bytes, in %.2f s; "
           "peak memory %ld KB (%ld KB before)\n",
           restore ? "restore" : "backup", path, (int)r, info.sources, info.tags, info.articles, info.notes,
           info.bytes, seconds() - t, peak_kb(), before);
    if (restore)
        printf("now: %d sources, %d tags, %d articles\n", store_source_count(), tags_count(), store_article_count());
    return r == BACKUP_OK ? 0 : 1;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s <data_dir> [--import FILE] [--add NAME URL] [--cancel-after S]...\n"
                        "       %s <data_dir> --backup FILE | --restore FILE\n",
                argv[0], argv[0]);
        return 2;
    }
    if (argc == 4 && (!strcmp(argv[2], "--backup") || !strcmp(argv[2], "--restore"))) {
        if (store_init(argv[1]))
            return 1;
        int rc = backup_cmd(argv[2], argv[3]);
        store_shutdown();
        return rc;
    }
    if (store_init(argv[1]) || net_init("assets/cacert.pem"))
        return 1;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--import") == 0 && i + 1 < argc) {
            const char *path = argv[++i];
            size_t len;
            char *txt = file_read(path, &len);
            srcfile_t f;
            int n = -1;
            if (txt && (n = srcfile_read_json(txt, len, &f)) < 0)
                n = srcfile_read_opml(txt, len, &f);
            free(txt);
            if (n < 0) {
                printf("import %s: not a sources file\n", path);
                continue;
            }
            int skipped, made;
            int added = store_import_sources(&f, 1, &skipped, &made);
            srcfile_free(&f);
            if (made)
                tags_save();
            printf("import %s: %d sources, added %d, skipped %d, new tags %d\n", path, n, added, skipped, made);
        } else if (strcmp(argv[i], "--add") == 0 && i + 2 < argc) {
            printf("add %s: %d\n", argv[i + 1], store_add_source(argv[i + 1], argv[i + 2]));
            i += 2;
        } else if (strcmp(argv[i], "--cancel-after") == 0 && i + 1 < argc) {
            cancel_after = atoi(argv[++i]);
        }
    }
    store_save_sources();
    time_t t0 = time(NULL);
    sync_result_t r;
    st = sync_status_new();
    pthread_t th;
    if (cancel_after >= 0)
        pthread_create(&th, NULL, canceller, NULL);
    int rc = sync_run(st, &r);
    if (cancel_after >= 0)
        pthread_join(th, NULL);
    sync_row_t *rows;
    int nrows, finished;
    sync_status_get(st, &rows, &nrows, &finished, NULL);
    for (int i = 0; i < nrows; i++)
        printf("line %d: %-28s %-12s %d/%d ok=%d %s\n", i, rows[i].name,
               state_names[rows[i].state], rows[i].done, rows[i].total, rows[i].ok, error_names[rows[i].error]);
    free(rows);
    sync_status_free(st);
    printf("rc=%d new=%d ok=%d partial=%d failed=%d skipped=%d in %lds; total articles=%d sources=%d\n", rc,
           r.new_articles, r.ok_sources, r.partial_sources, r.failed_sources, r.skipped_sources, (long)(time(NULL) - t0), store_article_count(), store_source_count());
    int with_img = 0;
    for (int i = 0; i < store_article_count(); i++)
        with_img += store_article(i)->has_image;
    printf("articles with images: %d\n", with_img);
    for (int i = 0; i < store_article_count() && i < 5; i++) {
        const article_t *a = store_article(i);
        char *body = store_load_body(a->id);
        printf("- %s | %s | img=%d | body=%zu bytes\n  %s\n", a->source_name, a->title, a->has_image,
               body ? strlen(body) : 0, a->summary);
        free(body);
    }
    net_shutdown();
    store_shutdown();
    return rc ? 1 : 0;
}
