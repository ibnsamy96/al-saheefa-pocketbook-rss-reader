#include "srcedit.h"

#include "backup.h"
#include "i18n.h"
#include "tags.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void save_changed(void)
{
    store_save_sources();
    store_save_settings();
    store_save_index();
}

src_result srcedit_add(const char *name, const char *url, int tag, int max)
{
    if (!url || !url_is_valid(url))
        return SRC_INVALID;
    src_result r = store_add_source(name ? name : "", url);
    if (r != SRC_ADDED)
        return r;
    int i = store_source_count() - 1;
    if (tag && tags_by_id(tag))
        store_set_source_tag(i, tag);
    store_set_source_max(i, max);
    save_changed();
    return SRC_ADDED;
}

src_result srcedit_rename(int i, const char *name, const char *url)
{
    const source_t *s = store_source(i);
    if (!s)
        return SRC_INVALID;
    if (!url || !url_is_valid(url))
        return SRC_INVALID;
    if (!strcmp(s->name, name ? name : "") && !strcmp(s->url, url))
        return SRC_ADDED; /* nothing changed */
    src_result r = store_update_source(i, name ? name : "", url);
    if (r == SRC_ADDED)
        save_changed();
    return r;
}

int srcedit_untagged(int i, int tag)
{
    const source_t *s = store_source(i);
    int n = 0;
    for (int k = 0; s && tag && k < store_article_count(); k++)
        if (!strcmp(store_article(k)->source_url, s->url) && !store_article_has_tag(k, tag))
            n++;
    return n;
}

int srcedit_delete(const char *const *urls, int n, int keep_articles)
{
    int removed = 0;
    for (int i = store_source_count() - 1; i >= 0; i--) {
        const source_t *s = store_source(i);
        for (int k = 0; k < n; k++)
            if (urls[k] && !strcmp(s->url, urls[k])) {
                store_remove_source(i, keep_articles);
                removed++;
                break;
            }
    }
    if (removed) {
        store_save_sources();
        store_save_settings();
        store_prune();
        store_save_index();
    }
    return removed;
}

void srcedit_prune(void)
{
    store_prune();
    store_save_index();
}

int srcedit_read_file(const char *path, int opml, srcfile_t *f, int *from_backup)
{
    int n = -1;
    backup_result_t b = opml ? BACKUP_NOT_BACKUP : backup_peek(path, NULL);
    *from_backup = 0;
    if (b == BACKUP_OK || b == BACKUP_NEWER) {
        n = backup_read_sources(path, f); /* the rest of a backup stays out */
        *from_backup = n >= 0;
    } else if (b == BACKUP_NOT_BACKUP) {
        size_t len;
        char *txt = file_read(path, &len);
        if (txt)
            n = opml ? srcfile_read_opml(txt, len, f) : srcfile_read_json(txt, len, f);
        free(txt);
    }
    return n;
}

int srcedit_import(srcfile_t *f, int use_folders, int *skipped, int *new_tags)
{
    int sk = 0, nt = 0;
    int added = store_import_sources(f, use_folders, &sk, &nt);
    srcfile_free(f);
    if (added)
        store_save_sources();
    if (nt)
        tags_save();
    if (skipped)
        *skipped = sk;
    if (new_tags)
        *new_tags = nt;
    return added;
}

static void append_line(char *buf, size_t size, const char *line)
{
    size_t k = strlen(buf);
    if (k < size)
        snprintf(buf + k, size - k, "\n%s", line);
}

void srcedit_import_message(char *msg, size_t size, int added, int skipped, int new_tags, int from_backup)
{
    char line[128];
    snprintf(msg, size, tr(S_ADDED_SKIPPED), added, skipped);
    if (new_tags) {
        snprintf(line, sizeof(line), tr(S_NEW_TAGS), new_tags);
        append_line(msg, size, line);
    }
    if (added)
        append_line(msg, size, tr(S_TAP_REFRESH));
    if (from_backup)
        append_line(msg, size, tr(S_BACKUP_SOURCES_ADDED));
}
