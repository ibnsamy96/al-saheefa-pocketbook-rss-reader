#include "backup.h"

#include "img.h"
#include "jsonstream.h"
#include "notes.h"
#include "search.h"
#include "store.h"
#include "tags.h"
#include "util.h"
#include "version.h"

#include "cJSON.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#define APP_NAME "Al-Saheefa"
#define PIECE_MAX (32 << 20)  /* the most one member, or one article with its pictures, may take */
#define B64_IN (48 * 1024)    /* bytes of a picture encoded at a time: a multiple of 3 */
#define PICTURE_K_MAX 99      /* pictures in an article's text are numbered from 0 */

static const char *jstr(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

/* Free bytes in the file system of dir; -1 when unknown (then nothing is refused). */
static long long free_bytes(const char *dir)
{
    struct statvfs v;
    if (statvfs(dir, &v) != 0)
        return -1;
    return (long long)v.f_bavail * (long long)v.f_frsize;
}

static int ends_with(const char *s, const char *suffix)
{
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && strcmp(s + a - b, suffix) == 0;
}

/* Bytes of the files in a folder of the data folder (thumbnails left out). */
static long long folder_bytes(const char *rel)
{
    char dir[1024], p[1400];
    store_path(dir, sizeof(dir), rel);
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    long long total = 0;
    struct dirent *e;
    struct stat st;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.' || ends_with(e->d_name, ".thumb"))
            continue;
        snprintf(p, sizeof(p), "%s/%s", dir, e->d_name);
        if (stat(p, &st) == 0 && S_ISREG(st.st_mode))
            total += (long long)st.st_size;
    }
    closedir(d);
    return total;
}

/* ------------------------------------------------------------ writing */

typedef struct {
    FILE *f;
    int err, no_space;
} out_t;

/* The file system is full, or the user's share of it. */
static int no_space_errno(void) { return errno == ENOSPC || errno == EDQUOT; }

static void put(out_t *o, const char *s, size_t n)
{
    if (o->err || !n)
        return;
    if (fwrite(s, 1, n, o->f) != n) {
        o->err = 1;
        o->no_space = no_space_errno();
    }
}

static void put_str(out_t *o, const char *s) { put(o, s, strlen(s)); }

/* ,"key":value, with fallback (JSON text) when there is no value. */
static void put_member(out_t *o, const char *key, const cJSON *v, const char *fallback)
{
    put_str(o, ",\"");
    put_str(o, key);
    put_str(o, "\":");
    char *t = v ? cJSON_PrintUnformatted(v) : NULL;
    if (v && !t)
        o->err = 1;
    put_str(o, t ? t : fallback);
    free(t);
}

/* A file as a base64 JSON string, read and encoded a piece at a time. -1 if
 * it can't be opened (then nothing is written). */
static int put_file_b64(out_t *o, const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    unsigned char *in = malloc(B64_IN);
    char *enc = malloc(b64_encoded_len(B64_IN));
    if (!in || !enc) {
        o->err = 1;
    } else {
        put_str(o, "\"");
        size_t n;
        while (!o->err && (n = fread(in, 1, B64_IN, f)) > 0)
            put(o, enc, b64_encode(in, n, enc));
        if (ferror(f))
            o->err = 1;
        put_str(o, "\"");
    }
    free(in);
    free(enc);
    fclose(f);
    return 0;
}

/* The numbers of the pictures in an article's text (its lines "\x1E<k>"),
 * each once. */
static int picture_keys(const char *body, int keys[PICTURE_K_MAX + 1])
{
    int n = 0;
    for (const char *p = body; p && *p;) {
        const char *e = strchr(p, '\n');
        if (*p == '\x1E') {
            int k = atoi(p + 1), dup = 0;
            for (int i = 0; i < n && !dup; i++)
                dup = keys[i] == k;
            if (!dup && k >= 0 && k <= PICTURE_K_MAX)
                keys[n++] = k;
        }
        p = e ? e + 1 : NULL;
    }
    return n;
}

/* One article: its index entry with "text", then its pictures, written
 * straight from their files. */
static void put_article(out_t *o, cJSON *entry, int first)
{
    const char *id = jstr(entry, "id");
    char *body = id ? store_load_body(id) : NULL;
    if (body)
        cJSON_AddStringToObject(entry, "text", body);
    char *t = cJSON_PrintUnformatted(entry);
    if (!t) {
        o->err = 1;
        free(body);
        return;
    }
    if (!first)
        put_str(o, ",");
    put(o, t, strlen(t) - 1); /* without its closing brace */
    free(t);
    char path[1100];
    if (id && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(entry, "has_image"))) {
        store_picture_path(path, sizeof(path), id, -1);
        if (file_exists(path)) {
            put_str(o, ",\"picture\":");
            put_file_b64(o, path);
        }
    }
    int keys[PICTURE_K_MAX + 1], nk = id ? picture_keys(body, keys) : 0, open = 0;
    for (int i = 0; i < nk; i++) {
        store_picture_path(path, sizeof(path), id, keys[i]);
        if (!file_exists(path))
            continue;
        char k[48];
        snprintf(k, sizeof(k), "%s\"%d\":", open ? "," : ",\"pictures\":{", keys[i]);
        put_str(o, k);
        open = 1;
        put_file_b64(o, path);
    }
    if (open)
        put_str(o, "}");
    put_str(o, "}");
    free(body);
}

/* A data file's array member ("notes" of notes.json…), detached, or NULL. */
static cJSON *file_array(const char *rel, const char *name)
{
    cJSON *root = store_json_load(rel);
    cJSON *arr = cJSON_DetachItemFromObjectCaseSensitive(root, name);
    cJSON_Delete(root);
    if (!cJSON_IsArray(arr)) {
        cJSON_Delete(arr);
        return NULL;
    }
    return arr;
}

backup_result_t backup_write(const char *path, backup_info_t *info, backup_progress_fn cb, void *ud)
{
    backup_info_t inf;
    memset(&inf, 0, sizeof(inf));
    if (info)
        *info = inf;
    if (store_save_all())
        return BACKUP_FAILED;

    /* Pictures grow by a third in base64; the text a little. */
    char dir[1024];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash)
        *slash = 0;
    long long data = folder_bytes("articles") + folder_bytes("images");
    static const char *const files[] = {"settings.json", "tags.json", "notes.json", "reading.json", "seen.json",
                                        "deleted.json"};
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        char p[1100];
        struct stat st;
        store_path(p, sizeof(p), files[i]);
        if (stat(p, &st) == 0)
            data += (long long)st.st_size;
    }
    long long need = data * 7 / 5 + (1 << 20), fr = free_bytes(slash ? dir : ".");
    if (fr >= 0 && fr < need) {
        inf.need = need;
        if (info)
            *info = inf;
        return BACKUP_NO_SPACE;
    }

    cJSON *index = store_json_load("articles/index.json");
    cJSON *arts = cJSON_GetObjectItemCaseSensitive(index, "articles");
    inf.format = BACKUP_FORMAT;
    snprintf(inf.version, sizeof(inf.version), "%s", APP_VERSION);
    inf.created = (int64_t)time(NULL);
    inf.sources = store_source_count();
    inf.tags = tags_count();
    inf.articles = cJSON_IsArray(arts) ? cJSON_GetArraySize(arts) : 0;
    inf.notes = notes_count();

    char tmp[1100];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    out_t o = {fopen(tmp, "wb"), 0, 0};
    if (!o.f) {
        cJSON_Delete(index);
        return BACKUP_FAILED;
    }
    setvbuf(o.f, NULL, _IOFBF, 64 * 1024);

    cJSON *head = cJSON_CreateObject();
    cJSON_AddStringToObject(head, "app", APP_NAME);
    cJSON_AddNumberToObject(head, "backup", BACKUP_FORMAT);
    cJSON_AddStringToObject(head, "version", APP_VERSION);
    cJSON_AddNumberToObject(head, "created", (double)inf.created);
    cJSON *c = cJSON_AddObjectToObject(head, "contents");
    cJSON_AddNumberToObject(c, "sources", inf.sources);
    cJSON_AddNumberToObject(c, "tags", inf.tags);
    cJSON_AddNumberToObject(c, "articles", inf.articles);
    cJSON_AddNumberToObject(c, "notes", inf.notes);
    char *ht = cJSON_PrintUnformatted(head);
    cJSON_Delete(head);
    if (ht)
        put(&o, ht, strlen(ht) - 1); /* the members follow */
    else
        o.err = 1;
    free(ht);

    cJSON *v = store_json_load("settings.json");
    put_member(&o, "settings", v, "{}");
    cJSON_Delete(v);
    v = store_json_load("tags.json");
    put_member(&o, "tags", v, "{\"tags\":[]}");
    cJSON_Delete(v);
    {
        srcfile_t f;
        store_sources_file(&f);
        char *txt = srcfile_write_json(&f);
        srcfile_free(&f);
        cJSON *sj = txt ? cJSON_Parse(txt) : NULL;
        free(txt);
        put_member(&o, "sources", cJSON_GetObjectItemCaseSensitive(sj, "sources"), "[]");
        cJSON_Delete(sj);
    }
    v = file_array("notes.json", "notes");
    put_member(&o, "notes", v, "[]");
    cJSON_Delete(v);
    v = store_json_load("reading.json");
    put_member(&o, "reading", v, "{}");
    cJSON_Delete(v);
    v = file_array("seen.json", "seen");
    put_member(&o, "seen", v, "[]");
    cJSON_Delete(v);
    v = file_array("deleted.json", "deleted");
    put_member(&o, "deleted", v, "[]");
    cJSON_Delete(v);

    put_str(&o, ",\"articles\":[");
    int done = 0;
    cJSON *e;
    cJSON_ArrayForEach(e, arts)
    {
        if (o.err)
            break;
        put_article(&o, e, done == 0);
        done++;
        if (cb)
            cb(done, inf.articles, ud);
    }
    put_str(&o, "]}\n");
    cJSON_Delete(index);

    if (!o.err && (fflush(o.f) != 0 || fsync(fileno(o.f)) != 0)) {
        o.err = 1;
        o.no_space = no_space_errno();
    }
    if (fclose(o.f) != 0 && !o.err) {
        o.err = 1;
        o.no_space = no_space_errno();
    }
    if (o.err || rename(tmp, path) != 0) {
        unlink(tmp);
        if (o.no_space)
            inf.need = need;
        if (info)
            *info = inf;
        return o.no_space ? BACKUP_NO_SPACE : BACKUP_FAILED;
    }
    struct stat st;
    if (stat(path, &st) == 0)
        inf.bytes = (long long)st.st_size;
    store_set_last_backup(inf.created);
    store_save_settings();
    if (info)
        *info = inf;
    return BACKUP_OK;
}

/* ------------------------------------------------------------ reading */

backup_result_t backup_peek(const char *path, backup_info_t *info)
{
    backup_info_t inf;
    memset(&inf, 0, sizeof(inf));
    struct stat st;
    if (stat(path, &st) == 0)
        inf.bytes = (long long)st.st_size;
    jstream_t *s = jstream_open(path);
    backup_result_t res = BACKUP_NOT_BACKUP;
    if (s) {
        int k, first = 1, app = 0, format = 0, version = 0, created = 0, contents = 0;
        char *key;
        while ((k = jstream_next_key(s, &key)) == 1) {
            int is_app = !strcmp(key, "app"), is_format = !strcmp(key, "backup"), is_version = !strcmp(key, "version"),
                is_created = !strcmp(key, "created"), is_contents = !strcmp(key, "contents");
            int stop = !strcmp(key, "articles") || (first && !is_app);
            first = 0;
            free(key);
            if (stop)
                break;
            if (!is_app && !is_format && !is_version && !is_created && !is_contents) {
                if (jstream_skip(s))
                    k = -1;
                if (k < 0)
                    break;
                continue;
            }
            char *text;
            size_t len;
            if (jstream_value(s, &text, &len, 1 << 16)) {
                k = -1;
                break;
            }
            cJSON *v = cJSON_ParseWithLength(text, len);
            free(text);
            if (is_app) {
                app = cJSON_IsString(v) && !strcmp(v->valuestring, APP_NAME);
            } else if (is_format && cJSON_IsNumber(v)) {
                inf.format = (int)v->valuedouble;
                format = 1;
            } else if (is_version && cJSON_IsString(v)) {
                snprintf(inf.version, sizeof(inf.version), "%s", v->valuestring);
                version = 1;
            } else if (is_created && cJSON_IsNumber(v)) {
                inf.created = (int64_t)v->valuedouble;
                created = 1;
            } else if (is_contents && cJSON_IsObject(v)) {
                const cJSON *n;
                if (cJSON_IsNumber(n = cJSON_GetObjectItemCaseSensitive(v, "sources")))
                    inf.sources = n->valueint;
                if (cJSON_IsNumber(n = cJSON_GetObjectItemCaseSensitive(v, "tags")))
                    inf.tags = n->valueint;
                if (cJSON_IsNumber(n = cJSON_GetObjectItemCaseSensitive(v, "articles")))
                    inf.articles = n->valueint;
                if (cJSON_IsNumber(n = cJSON_GetObjectItemCaseSensitive(v, "notes")))
                    inf.notes = n->valueint;
                contents = 1;
            }
            cJSON_Delete(v);
            if (!app || (format && version && created && contents))
                break;
        }
        jstream_close(s);
        if (!app || (k >= 0 && !format))
            res = BACKUP_NOT_BACKUP;
        else if (k < 0)
            res = BACKUP_DAMAGED;
        else if (inf.format > BACKUP_FORMAT)
            res = BACKUP_NEWER;
        else if (inf.format < 1)
            res = BACKUP_NOT_BACKUP;
        else
            res = BACKUP_OK;
    }
    if (info)
        *info = inf;
    return res;
}

int backup_read_sources(const char *path, srcfile_t *out)
{
    memset(out, 0, sizeof(*out));
    backup_result_t r = backup_peek(path, NULL);
    if (r != BACKUP_OK && r != BACKUP_NEWER)
        return -1;
    jstream_t *s = jstream_open(path);
    if (!s)
        return -1;
    int k, n = -2;
    char *key;
    while (n == -2 && (k = jstream_next_key(s, &key)) == 1) {
        int is_sources = !strcmp(key, "sources"), stop = !strcmp(key, "articles");
        free(key);
        if (stop)
            break;
        if (!is_sources) {
            if (jstream_skip(s))
                n = -1;
            continue;
        }
        char *text;
        size_t len;
        if (jstream_value(s, &text, &len, PIECE_MAX)) {
            n = -1;
            break;
        }
        strbuf b;
        sb_init(&b);
        sb_puts(&b, "{\"sources\":");
        sb_append(&b, text, len);
        sb_puts(&b, "}");
        free(text);
        n = b.s ? srcfile_read_json(b.s, b.len, out) : -1;
        sb_free(&b);
    }
    if (n == -2 && k >= 0)
        n = 0; /* a backup without sources */
    jstream_close(s);
    return n < 0 ? -1 : n;
}

/* ------------------------------------------------------------ restoring */

/* 16 lowercase hex digits, as store.c makes article ids. They become file
 * names, so nothing else is let through. */
static int valid_id(const char *id)
{
    if (!id || strlen(id) != 16)
        return 0;
    for (int i = 0; i < 16; i++)
        if (!((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'a' && id[i] <= 'f')))
            return 0;
    return 1;
}

typedef struct {
    cJSON *index; /* the articles' entries, without their text and pictures */
    int failed;   /* a file could not be written */
} restore_t;

/* Decodes a base64 picture into *bin (malloc'd). Its length, or -1. */
static long decode_picture(const cJSON *v, unsigned char **bin)
{
    *bin = NULL;
    if (!cJSON_IsString(v))
        return -1;
    size_t n = strlen(v->valuestring);
    *bin = malloc(n / 4 * 3 + 3);
    long k = *bin ? b64_decode(v->valuestring, n, *bin) : -1;
    if (k <= 0) {
        free(*bin);
        *bin = NULL;
        return -1;
    }
    return k;
}

/* Writes an article's text and pictures (and its thumbnail), and keeps its
 * entry for the index. Takes a. */
static void restore_article(restore_t *r, cJSON *a)
{
    const char *id = jstr(a, "id");
    if (!valid_id(id)) {
        cJSON_Delete(a);
        return;
    }
    const char *text = jstr(a, "text");
    if (text && store_write_body(id, text))
        r->failed = 1;
    char path[1100];
    unsigned char *bin;
    long n = decode_picture(cJSON_GetObjectItemCaseSensitive(a, "picture"), &bin);
    int has_image = 0;
    if (n > 0) {
        store_picture_path(path, sizeof(path), id, -1);
        if (file_write(path, bin, (size_t)n))
            r->failed = 1;
        else
            has_image = img_make_thumb(id, bin, (size_t)n) == 0;
        free(bin);
    }
    const cJSON *p;
    cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(a, "pictures"))
    {
        const char *ks = p->string;
        int k = 0, ok = ks && *ks && strlen(ks) <= 2;
        for (const char *q = ks; ok && *q; q++) {
            ok = *q >= '0' && *q <= '9';
            k = k * 10 + (*q - '0');
        }
        if (!ok || k > PICTURE_K_MAX || (n = decode_picture(p, &bin)) <= 0)
            continue;
        store_picture_path(path, sizeof(path), id, k);
        if (file_write(path, bin, (size_t)n))
            r->failed = 1;
        free(bin);
    }
    cJSON_DeleteItemFromObjectCaseSensitive(a, "text");
    cJSON_DeleteItemFromObjectCaseSensitive(a, "picture");
    cJSON_DeleteItemFromObjectCaseSensitive(a, "pictures");
    cJSON_DeleteItemFromObjectCaseSensitive(a, "has_image");
    if (has_image)
        cJSON_AddTrueToObject(a, "has_image");
    cJSON_AddItemToArray(r->index, a);
}

/* The id of the backup's tag with this name, or 0. */
static int tag_id_named(const cJSON *tags, const char *name)
{
    char *want = search_normalize(name);
    int id = 0;
    const cJSON *t;
    cJSON_ArrayForEach(t, cJSON_GetObjectItemCaseSensitive(tags, "tags"))
    {
        const cJSON *tid = cJSON_GetObjectItemCaseSensitive(t, "id");
        const char *tn = jstr(t, "name");
        char *have = tn ? search_normalize(tn) : NULL;
        if (want && have && !strcmp(want, have) && cJSON_IsNumber(tid))
            id = (int)tid->valuedouble;
        free(have);
        if (id)
            break;
    }
    free(want);
    return id;
}

/* sources.json from the backup's sources (tag names become the ids of the
 * backup's tags). */
static cJSON *sources_file(const cJSON *sources, const cJSON *tags)
{
    cJSON *root = cJSON_CreateObject();
    cJSON *arr = cJSON_AddArrayToObject(root, "sources");
    const cJSON *it;
    cJSON_ArrayForEach(it, sources)
    {
        const char *url = jstr(it, "url"), *name = jstr(it, "name");
        if (!url)
            continue;
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "name", name ? name : "");
        cJSON_AddStringToObject(o, "url", url);
        if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(it, "disabled")))
            cJSON_AddTrueToObject(o, "disabled");
        const cJSON *tg = cJSON_GetObjectItemCaseSensitive(it, "tag");
        int id = cJSON_IsString(tg) ? tag_id_named(tags, tg->valuestring) : 0;
        if (id > 0)
            cJSON_AddNumberToObject(o, "tag", id);
        const cJSON *mx = cJSON_GetObjectItemCaseSensitive(it, "max");
        if (cJSON_IsNumber(mx) && mx->valuedouble >= 1)
            cJSON_AddNumberToObject(o, "max", mx->valuedouble > STORE_MAX_ARTICLES_LIMIT ? STORE_MAX_ARTICLES_LIMIT
                                                                                            : (int)mx->valuedouble);
        cJSON_AddItemToArray(arr, o);
    }
    return root;
}

/* {"<name>": arr} (an empty array when arr is not one). Takes arr. */
static cJSON *wrap_array(const char *name, cJSON *arr)
{
    cJSON *root = cJSON_CreateObject();
    if (!cJSON_IsArray(arr)) {
        cJSON_Delete(arr);
        arr = cJSON_CreateArray();
    }
    cJSON_AddItemToObject(root, name, arr);
    return root;
}

enum { M_SETTINGS, M_TAGS, M_SOURCES, M_NOTES, M_READING, M_SEEN, M_DELETED, M_COUNT };
static const char *const member_names[M_COUNT] = {"settings", "tags", "sources", "notes",
                                                  "reading",  "seen", "deleted"};

backup_result_t backup_restore(const char *path, backup_info_t *info, backup_progress_fn cb, void *ud)
{
    backup_info_t inf;
    backup_result_t res = backup_peek(path, &inf);
    if (info)
        *info = inf;
    if (res != BACKUP_OK)
        return res;
    /* The texts and pictures are written next to the old ones, which go at the end. */
    long long need = inf.bytes * 4 / 5 + (long long)inf.articles * 32 * 1024 + (4 << 20);
    long long fr = free_bytes(store_dir());
    if (fr >= 0 && fr < need) {
        inf.need = need;
        if (info)
            *info = inf;
        return BACKUP_NO_SPACE;
    }

    jstream_t *s = jstream_open(path);
    if (!s)
        return BACKUP_FAILED;
    cJSON *m[M_COUNT] = {0};
    restore_t r = {cJSON_CreateArray(), 0};
    int done = 0, bad = !r.index, k = 0;
    char *key;
    while (!bad && !r.failed && (k = jstream_next_key(s, &key)) == 1) {
        int which = -1;
        for (int i = 0; i < M_COUNT; i++)
            if (!strcmp(key, member_names[i]))
                which = i;
        if (!strcmp(key, "articles")) {
            int e = jstream_array_begin(s) ? -1 : 1;
            while (!bad && !r.failed && e == 1) {
                char *text;
                size_t len;
                if ((e = jstream_array_next(s, &text, &len, PIECE_MAX)) != 1)
                    break;
                cJSON *a = cJSON_ParseWithLength(text, len);
                free(text);
                if (!cJSON_IsObject(a)) {
                    cJSON_Delete(a);
                    bad = 1;
                    break;
                }
                restore_article(&r, a);
                done++;
                if (cb)
                    cb(done, inf.articles > done ? inf.articles : done, ud);
            }
            if (e < 0)
                bad = 1;
        } else if (which >= 0 && !m[which]) {
            char *text;
            size_t len;
            if (jstream_value(s, &text, &len, PIECE_MAX)) {
                bad = 1;
            } else {
                m[which] = cJSON_ParseWithLength(text, len);
                free(text);
                bad = !m[which];
            }
        } else if (jstream_skip(s)) {
            bad = 1;
        }
        free(key);
    }
    if (k < 0)
        bad = 1;
    jstream_close(s);

    /* The data files, all written (flushed) before any of them is put in place. */
    static const char *const files[] = {"tags.json", "sources.json", "settings.json", "notes.json",
                                        "reading.json", "seen.json", "deleted.json", "articles/index.json"};
    enum { NFILES = sizeof(files) / sizeof(files[0]) };
    cJSON *roots[NFILES] = {0};
    int staged = 0;
    if (!bad && !r.failed) {
        if (!cJSON_IsObject(m[M_TAGS])) {
            cJSON_Delete(m[M_TAGS]);
            m[M_TAGS] = cJSON_CreateObject();
        }
        if (!cJSON_IsObject(m[M_SETTINGS])) {
            cJSON_Delete(m[M_SETTINGS]);
            m[M_SETTINGS] = cJSON_CreateObject();
        }
        if (!cJSON_IsObject(m[M_READING])) {
            cJSON_Delete(m[M_READING]);
            m[M_READING] = cJSON_CreateObject();
        }
        /* This version has already shown its What's new; the backup is the last one made. */
        cJSON_DeleteItemFromObjectCaseSensitive(m[M_SETTINGS], "last_version");
        cJSON_AddStringToObject(m[M_SETTINGS], "last_version", APP_VERSION);
        cJSON_DeleteItemFromObjectCaseSensitive(m[M_SETTINGS], "last_backup");
        if (inf.created > 0)
            cJSON_AddNumberToObject(m[M_SETTINGS], "last_backup", (double)inf.created);
        roots[0] = m[M_TAGS];
        roots[1] = sources_file(m[M_SOURCES], m[M_TAGS]);
        roots[2] = m[M_SETTINGS];
        roots[3] = wrap_array("notes", m[M_NOTES]);
        roots[4] = m[M_READING];
        roots[5] = wrap_array("seen", m[M_SEEN]);
        roots[6] = wrap_array("deleted", m[M_DELETED]);
        roots[7] = wrap_array("articles", r.index);
        m[M_TAGS] = m[M_SETTINGS] = m[M_READING] = m[M_NOTES] = m[M_SEEN] = m[M_DELETED] = NULL;
        r.index = NULL;
        for (; staged < NFILES; staged++) {
            char *txt = cJSON_PrintUnformatted(roots[staged]);
            char p[1100];
            store_path(p, sizeof(p), files[staged]);
            int rc = txt ? file_stage(p, txt, strlen(txt)) : -1;
            free(txt);
            if (rc) {
                r.failed = 1;
                break;
            }
        }
    }
    for (int i = 0; i < NFILES; i++)
        cJSON_Delete(roots[i]);
    for (int i = 0; i < M_COUNT; i++)
        cJSON_Delete(m[i]);
    cJSON_Delete(r.index);

    if (bad || r.failed) {
        for (int i = 0; i < staged; i++) {
            char p[1100];
            store_path(p, sizeof(p), files[i]);
            strcat(p, ".tmp");
            unlink(p);
        }
        store_delete_orphans(); /* the texts and pictures written so far */
        if (bad)
            return BACKUP_DAMAGED;
        fr = free_bytes(store_dir());
        if (fr >= 0 && fr < (8 << 20)) {
            inf.need = need;
            if (info)
                *info = inf;
            return BACKUP_NO_SPACE;
        }
        return BACKUP_FAILED;
    }
    for (int i = 0; i < NFILES; i++) {
        char p[1100];
        store_path(p, sizeof(p), files[i]);
        if (file_commit(p))
            fprintf(stderr, "backup: %s could not be put in place\n", files[i]);
    }

    char dir[1024];
    snprintf(dir, sizeof(dir), "%s", store_dir());
    store_shutdown();
    if (store_init(dir)) /* the files are in place: the next start reads them */
        fprintf(stderr, "backup: the data folder could not be opened again\n");
    else
        store_delete_orphans(); /* the articles that were here before */
    return BACKUP_OK;
}
