/* Settings > Backup: everything in the app saved to one file, and a backup
 * restored. backup.c does the work; this is the section, the progress box,
 * the question before a restore and the messages after. */
#include "backup.h"
#include "notes.h"
#include "store.h"
#include "ui_internal.h"

#include <stdio.h>
#include <string.h>

/* "850 KB", "12.4 MB". */
static void format_size(long long bytes, char *buf, size_t n)
{
    if (bytes < 1000 * 1024) {
        snprintf(buf, n, tr(S_SIZE_KB), (int)((bytes + 1023) / 1024));
        return;
    }
    char num[32];
    snprintf(num, sizeof(num), "%.1f", (double)bytes / 1048576.0);
    snprintf(buf, n, tr(S_SIZE_MB), num);
}

typedef struct {
    str_id title;
    int shown; /* the percentage last drawn */
} progress_t;

/* e-ink redraws are slow: the box changes every 2%, and at the end. */
static void on_progress(int done, int total, void *ud)
{
    progress_t *p = ud;
    int pct = total > 0 ? (int)((long long)done * 100 / total) : 100;
    if (pct - p->shown < 2 && done != total)
        return;
    p->shown = pct;
    char line[96];
    snprintf(line, sizeof(line), tr(S_BOOK_PROGRESS), done, total);
    ui_progress(tr(p->title), line, done, total);
}

const char *backup_summary(void)
{
    static char sum[160];
    char date[64];
    if (store_last_backup() <= 0)
        return tr(S_SUM_BACKUP_NONE);
    format_date(store_last_backup(), date, sizeof(date));
    snprintf(sum, sizeof(sum), tr(S_SUM_BACKUP_LAST), date);
    return sum;
}

void backup_section_draw(int y)
{
    const int m = px(48), w = ui_W - 2 * m, bh = px(100);
    y += text_draw_simple(tr(S_BACKUP_INTRO), FS.summary, TFONT_REGULAR, mx(m, w), y, w, 6, align_start(),
                          GFX_BLACK);
    y += px(18);
    y += text_draw_simple(backup_summary(), FS.meta, TFONT_BOLD, mx(m, w), y, w, 1, align_start(), GFX_DARK);
    y += px(44);
    draw_button(m, y, w, bh, tr(S_BACKUP_NOW), BTN_FILLED, ACT_BACKUP_NOW, 0);
    y += bh + px(16);
    y += text_draw_simple(tr(S_BACKUP_NOW_NOTE), FS.meta, TFONT_REGULAR, mx(m, w), y, w, 3, align_start(), GFX_DARK);
    y += px(48);
    draw_button(m, y, w, bh, tr(S_RESTORE), BTN_OUTLINE, ACT_RESTORE, 0);
    y += bh + px(16);
    y += text_draw_simple(tr(S_RESTORE_NOTE), FS.meta, TFONT_REGULAR, mx(m, w), y, w, 3, align_start(), GFX_DARK);
    /* Reset, apart from the rest under a rule. */
    y += px(40);
    gfx_hline(m, y, w, px(2), GFX_GRAY);
    y += px(40);
    draw_button(m, y, w, bh, tr(S_APP_RESET), BTN_OUTLINE, ACT_APP_RESET, 0);
    y += bh + px(16);
    text_draw_simple(tr(S_APP_RESET_D), FS.meta, TFONT_REGULAR, mx(m, w), y, w, 3, align_start(), GFX_DARK);
}

static void backup_done(int yes, void *ud);

/* Makes a backup; its message then calls then(…) when closed (NULL: none). */
static void backup_make(confirm_fn then)
{
    char path[1024];
    ui_dated_path(path, sizeof(path), "Al-Saheefa-backup", "json");
    progress_t p = {S_BACKING_UP, -100};
    ui_progress(tr(S_BACKING_UP), tr(S_GETTING_READY), 0, 0);
    backup_info_t info;
    backup_result_t r = backup_write(path, &info, on_progress, &p);
    char msg[1600], size[64];
    if (r == BACKUP_OK) {
        format_size(info.bytes, size, sizeof(size));
        snprintf(msg, sizeof(msg), tr(S_BACKUP_SAVED), size, info.sources, info.articles, info.notes, path);
    } else if (r == BACKUP_NO_SPACE) {
        format_size(info.need, size, sizeof(size));
        snprintf(msg, sizeof(msg), tr(S_BACKUP_NO_SPACE), size);
    } else {
        snprintf(msg, sizeof(msg), "%s", tr(S_EXPORT_FAILED));
    }
    if (then && r == BACKUP_OK)
        ui_message_then(msg, then, NULL);
    else
        ui_message(msg);
}

void backup_now(void) { backup_make(NULL); }

/* ---- Reset the app */

static void reset_now(int yes, void *ud)
{
    (void)ud;
    if (!yes)
        return;
    int library_was_visible = store_library_visible();
    ui_progress(tr(S_APP_RESET), tr(S_GETTING_READY), 0, 0);
    if (store_reset()) {
        ui_message(tr(S_APP_RESET_FAILED));
        return;
    }
    ui_after_restore(library_was_visible); /* English, the default theme and font, the list */
    guide_on_start();                      /* a first start: the language, then the tour */
}

static void reset_answer(int choice, void *ud)
{
    (void)ud;
    if (choice == 2)
        ui_choice(tr(S_APP_RESET_SURE), tr(S_CANCEL), tr(S_RESET), reset_now, NULL);
    else if (choice == 1)
        backup_make(backup_done);
}

static void backup_done(int yes, void *ud)
{
    (void)yes;
    (void)ud;
    app_reset_ask(); /* the backup is made: ask again */
}

void app_reset_ask(void) { ui_choice3(tr(S_APP_RESET_ASK), tr(S_APP_RESET_BACKUP), tr(S_RESET), reset_answer, NULL); }


/* ---- restoring */

static char restore_path[1024];

static void restore_failed(backup_result_t r, const backup_info_t *info)
{
    char msg[800], size[64];
    switch (r) {
    case BACKUP_NEWER:
        snprintf(msg, sizeof(msg), tr(S_RESTORE_NEWER), info->version);
        break;
    case BACKUP_DAMAGED:
        snprintf(msg, sizeof(msg), "%s", tr(S_RESTORE_DAMAGED));
        break;
    case BACKUP_NOT_BACKUP:
        snprintf(msg, sizeof(msg), "%s", tr(S_RESTORE_NOT_BACKUP));
        break;
    case BACKUP_NO_SPACE:
        format_size(info->need, size, sizeof(size));
        snprintf(msg, sizeof(msg), tr(S_RESTORE_NO_SPACE), size);
        break;
    default:
        snprintf(msg, sizeof(msg), "%s", tr(S_RESTORE_FAILED));
        break;
    }
    ui_message(msg);
}

static void on_restore(int yes, void *ud)
{
    (void)ud;
    if (!yes)
        return;
    int library_was_visible = store_library_visible();
    progress_t p = {S_RESTORING, -100};
    ui_progress(tr(S_RESTORING), tr(S_GETTING_READY), 0, 0);
    backup_info_t info;
    backup_result_t r = backup_restore(restore_path, &info, on_progress, &p);
    if (r != BACKUP_OK) {
        restore_failed(r, &info);
        return;
    }
    ui_after_restore(library_was_visible); /* the list, in the restored language and theme */
    char msg[400];
    snprintf(msg, sizeof(msg), tr(S_RESTORED), store_source_count(), store_article_count(), notes_count());
    ui_message_full(msg);
}

void backup_restore_ask(const char *path)
{
    backup_info_t info;
    backup_result_t r = backup_peek(path, &info);
    if (r != BACKUP_OK) {
        restore_failed(r, &info);
        return;
    }
    snprintf(restore_path, sizeof(restore_path), "%s", path);
    char date[64], msg[1200];
    format_date(info.created, date, sizeof(date));
    snprintf(msg, sizeof(msg), tr(S_RESTORE_Q), date, info.version, info.sources, info.articles, info.notes);
    ui_choice(msg, tr(S_CANCEL), tr(S_RESTORE_BTN), on_restore, NULL);
}
