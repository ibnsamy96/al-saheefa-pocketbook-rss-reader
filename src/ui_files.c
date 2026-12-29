/* File picker: files on the reader (main folder, Download, the app's folder,
 * SD card). For Add sources, .json files (sources files, and the sources of
 * a backup) or OPML files (.opml, .xml): picking one adds its sources once;
 * an OPML file with folders first asks whether they become tags. For
 * Settings > Backup, the backups: picking one asks before restoring it. */
#include "backup.h"
#include "datafiles.h"
#include "platform.h"
#include "srcfile.h"
#include "store.h"
#include "tags.h"
#include "ui_internal.h"
#include "util.h"

#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define MAX_FILES 100
#define MAX_FILE_BYTES (2 << 20)

typedef struct {
    char *path;
    char *name;
    str_id where; /* the folder, by its name: Main folder, Download folder… */
    int64_t mtime;
    int64_t created; /* a backup's date, from inside it */
    int articles;    /* and its articles */
} file_entry_t;

static file_entry_t files[MAX_FILES];
static int nfiles, page, per_page = 6;
static files_kind_t kind;
static srcfile_t pending; /* an OPML file read, waiting for the folders answer */
static int has_pending;

static void free_files(void)
{
    for (int i = 0; i < nfiles; i++) {
        free(files[i].path);
        free(files[i].name);
    }
    nfiles = 0;
}

static int ends_with(const char *name, const char *ext)
{
    size_t n = strlen(name), e = strlen(ext);
    return n > e && strcasecmp(name + n - e, ext) == 0;
}

static int wanted_file(const char *name)
{
    if (kind == FILES_IMAGE)
        return ends_with(name, ".jpg") || ends_with(name, ".jpeg") || ends_with(name, ".png") ||
               ends_with(name, ".bmp") || ends_with(name, ".gif");
    return kind == FILES_OPML ? ends_with(name, ".opml") || ends_with(name, ".xml") : ends_with(name, ".json");
}

/* The app's own state files are not sources files. */
static int is_own_file(const char *dir, const char *name)
{
    char a[PATH_MAX], b[PATH_MAX];
    if (!realpath(dir, a) || !realpath(store_dir(), b) || strcmp(a, b) != 0)
        return 0;
    return data_file_name(name) || !strcmp(name, "book_cover.jpg");
}

static void scan_dir(const char *dir, str_id where)
{
    DIR *d = opendir(dir);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d)) && nfiles < MAX_FILES) {
        if (e->d_name[0] == '.' || !wanted_file(e->d_name) || is_own_file(dir, e->d_name))
            continue;
        char path[PATH_MAX];
        int pl = snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        if (pl < 0 || pl >= (int)sizeof(path))
            continue;
        struct stat st;
        if (stat(path, &st) || !S_ISREG(st.st_mode))
            continue;
        /* A backup is listed whatever its size: only its start is read. */
        backup_info_t info;
        memset(&info, 0, sizeof(info));
        int backup = 0;
        if (kind == FILES_BACKUP || (kind == FILES_JSON && st.st_size > MAX_FILE_BYTES))
            backup = backup_peek(path, &info) != BACKUP_NOT_BACKUP;
        if (kind == FILES_IMAGE ? st.st_size > (32 << 20)
            : kind == FILES_BACKUP ? !backup
                                   : st.st_size > MAX_FILE_BYTES && !backup)
            continue;
        files[nfiles].path = xstrdup(path);
        files[nfiles].name = xstrdup(e->d_name);
        files[nfiles].where = where;
        files[nfiles].mtime = (int64_t)st.st_mtime;
        files[nfiles].created = info.created;
        files[nfiles].articles = info.articles;
        nfiles++;
    }
    closedir(d);
}

static int by_mtime_desc(const void *a, const void *b)
{
    const file_entry_t *x = a, *y = b;
    return (x->mtime < y->mtime) - (x->mtime > y->mtime);
}

static void enter(void)
{
    free_files();
    page = 0;
    str_id where[6] = {S_WHERE_MAIN, S_WHERE_DOWNLOAD, S_WHERE_APP, S_WHERE_SD};
    char dirs[6][PATH_MAX], seen[6][PATH_MAX];
    int nd = 0, ns = 0;
    snprintf(dirs[nd++], PATH_MAX, "%s", platform_storage_root());
    snprintf(dirs[nd++], PATH_MAX, "%s/Download", platform_storage_root());
    snprintf(dirs[nd++], PATH_MAX, "%s", store_dir());
    snprintf(dirs[nd++], PATH_MAX, "/mnt/ext2");
    if (kind == FILES_IMAGE) { /* where pictures are kept on the reader */
        where[nd] = S_WHERE_PHOTO;
        snprintf(dirs[nd++], PATH_MAX, "%s/Photo", platform_storage_root());
        where[nd] = S_WHERE_PICTURES;
        snprintf(dirs[nd++], PATH_MAX, "%s/Pictures", platform_storage_root());
    }
    for (int i = 0; i < nd; i++) {
        char real[PATH_MAX];
        if (!realpath(dirs[i], real))
            continue;
        int dup = 0;
        for (int k = 0; k < ns && !dup; k++)
            dup = strcmp(seen[k], real) == 0;
        if (dup)
            continue;
        snprintf(seen[ns++], PATH_MAX, "%s", real);
        scan_dir(dirs[i], where[i]);
    }
    qsort(files, (size_t)nfiles, sizeof(files[0]), by_mtime_desc);
}

static int pages(void) { return nfiles ? (nfiles + per_page - 1) / per_page : 1; }

static void draw(void)
{
    draw_header(tr(kind == FILES_BACKUP  ? S_CHOOSE_BACKUP
                   : kind == FILES_IMAGE ? S_CHOOSE_PICTURE
                                         : S_FILES_TITLE),
                1, NULL);
    const int m = px(40);
    int pager_h = px(84), pager_y = ui_H - pager_h - px(20);
    int list_y = px(116), list_h = pager_y - list_y;
    per_page = list_h / px(150);
    if (per_page < 1)
        per_page = 1;
    int row_h = list_h / per_page;
    if (page >= pages())
        page = pages() - 1;
    if (!nfiles)
        draw_centered_text(tr(kind == FILES_OPML     ? S_NO_OPML_FILES
                              : kind == FILES_BACKUP ? S_NO_BACKUPS
                              : kind == FILES_IMAGE  ? S_NO_PICTURES
                                                     : S_NO_FILES),
                           list_y, list_h, FS.summary + px(4), GFX_DARK);

    int tw = ui_W - 2 * m;
    for (int k = 0; k < per_page; k++) {
        int i = page * per_page + k;
        if (i >= nfiles)
            break;
        int y = list_y + k * row_h;
        hit_add(0, y, ui_W, row_h, ACT_PICK_FILE, i);
        int cy = y + px(26);
        cy += text_draw_simple(files[i].name, FS.title_list, TFONT_BOLD, mx(m, tw), cy, tw, 1, align_start(),
                               GFX_BLACK);
        char date[64], line[260];
        format_date(kind == FILES_BACKUP && files[i].created > 0 ? files[i].created : files[i].mtime, date,
                    sizeof(date));
        snprintf(line, sizeof(line), "%s  \xC2\xB7  %s", tr(files[i].where), date);
        if (kind == FILES_BACKUP) {
            char n[64];
            tr_articles(files[i].articles, n, sizeof(n));
            size_t l = strlen(line);
            snprintf(line + l, sizeof(line) - l, "  \xC2\xB7  %s", n);
        }
        text_draw_simple(line, FS.small, TFONT_REGULAR, mx(m, tw), cy + px(6), tw, 1, align_start(), GFX_DARK);
        if (k < per_page - 1 && i + 1 < nfiles)
            gfx_hline(m, y + row_h - 1, ui_W - 2 * m, px(2), GFX_LIGHT);
    }
    gfx_hline(m, pager_y, ui_W - 2 * m, px(2), GFX_GRAY);
    draw_pager(pager_y + px(2), pager_h - px(2), page, pages());
}

static void append_line(char *buf, size_t size, const char *line)
{
    size_t k = strlen(buf);
    if (k < size)
        snprintf(buf + k, size - k, "\n%s", line);
}

/* Adds what was read (folders as tags or not), goes back to where Add
 * sources was opened from, and says what happened. Frees f. */
static void import_read(srcfile_t *f, int use_folders, int from_backup)
{
    int skipped = 0, new_tags = 0;
    int added = store_import_sources(f, use_folders, &skipped, &new_tags);
    srcfile_free(f);
    if (added)
        store_save_sources();
    if (new_tags)
        tags_save();
    char msg[512], line[128];
    snprintf(msg, sizeof(msg), tr(S_ADDED_SKIPPED), added, skipped);
    if (new_tags) {
        snprintf(line, sizeof(line), tr(S_NEW_TAGS), new_tags);
        append_line(msg, sizeof(msg), line);
    }
    if (added)
        append_line(msg, sizeof(msg), tr(S_TAP_REFRESH));
    if (from_backup)
        append_line(msg, sizeof(msg), tr(S_BACKUP_SOURCES_ADDED));
    ui_go_back_n(2); /* back past Add sources to where it was opened from */
    ui_message(msg);
}

/* The folders question: 2 Yes (folders become tags), 1 No, 0 Cancel (nothing
 * is added and the list stays). */
static void on_folders(int answer, void *ud)
{
    (void)ud;
    if (!has_pending)
        return;
    has_pending = 0;
    if (answer == 0)
        srcfile_free(&pending);
    else
        import_read(&pending, answer == 2, 0);
}

static void pick(int i)
{
    if (i < 0 || i >= nfiles)
        return;
    if (kind == FILES_BACKUP) {
        backup_restore_ask(files[i].path);
        return;
    }
    if (kind == FILES_IMAGE) {
        book_picture_picked(files[i].path);
        return;
    }
    srcfile_t f;
    int n = -1;
    backup_result_t b = kind == FILES_JSON ? backup_peek(files[i].path, NULL) : BACKUP_NOT_BACKUP;
    if (b == BACKUP_OK || b == BACKUP_NEWER) {
        n = backup_read_sources(files[i].path, &f); /* the rest of a backup stays out */
    } else if (b == BACKUP_NOT_BACKUP) {
        size_t len;
        char *txt = file_read(files[i].path, &len);
        if (txt)
            n = kind == FILES_OPML ? srcfile_read_opml(txt, len, &f) : srcfile_read_json(txt, len, &f);
        free(txt);
    }
    if (n < 0) {
        ui_message(tr(kind == FILES_OPML ? S_OPML_INVALID : S_FILE_INVALID));
        return;
    }
    if (kind == FILES_OPML && f.nfolders > 0) {
        if (has_pending)
            srcfile_free(&pending);
        pending = f;
        has_pending = 1;
        char q[256];
        snprintf(q, sizeof(q), tr(S_OPML_FOLDERS_Q), n, f.nfolders);
        ui_choice3(q, tr(S_NO), tr(S_YES), on_folders, NULL);
        return;
    }
    import_read(&f, 1, b != BACKUP_NOT_BACKUP); /* a JSON file's tags come back */
}

int files_listed(void) { return nfiles; }

int files_index_of(const char *path)
{
    for (int i = 0; i < nfiles; i++)
        if (!strcmp(files[i].path, path))
            return i;
    return -1;
}

void files_open(files_kind_t k)
{
    kind = k;
    ui_goto(SCR_FILES);
}

static void action(action_t a, int param)
{
    if (a == ACT_PICK_FILE)
        pick(param);
}

static void page_turn(int delta)
{
    int p = page + delta;
    if (p < 0 || p >= pages())
        return;
    page = p;
    ui_refresh_screen(0);
}

const screen_t screen_files = {enter, draw, action, page_turn};
