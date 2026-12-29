/* The backup: base64 for its pictures, the streaming JSON reader, and a
 * whole backup written and restored. */
#include "backup.h"
#include "check.h"
#include "gfx.h"
#include "img.h"
#include "jsonstream.h"
#include "notes.h"
#include "prefs.h"
#include "stats.h"
#include "store.h"
#include "tags.h"
#include "util.h"

#include "cJSON.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char tdir[] = "/tmp/rssbackupXXXXXX";

static const char *tpath(const char *name)
{
    static char p[2][256];
    static int k;
    k ^= 1;
    snprintf(p[k], sizeof(p[k]), "%s/%s", tdir, name);
    return p[k];
}

static void put(const char *name, const char *text, size_t len)
{
    FILE *f = fopen(tpath(name), "wb");
    if (f) {
        fwrite(text, 1, len, f);
        fclose(f);
    }
}

static void test_base64(void)
{
    /* RFC 4648 test vectors. */
    static const char *const plain[] = {"", "f", "fo", "foo", "foob", "fooba", "foobar"};
    static const char *const coded[] = {"", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"};
    char out[64];
    unsigned char back[64];
    for (int i = 0; i < 7; i++) {
        size_t n = strlen(plain[i]);
        CHECK(b64_encoded_len(n) == strlen(coded[i]));
        size_t k = b64_encode((const unsigned char *)plain[i], n, out);
        out[k] = 0;
        CHECK_STR(out, coded[i]);
        long d = b64_decode(coded[i], strlen(coded[i]), back);
        CHECK(d == (long)n && memcmp(back, plain[i], n) == 0);
    }

    /* Every byte value, at every length up to a few blocks, whole or in pieces
     * of 3 (as the backup writes pictures). */
    unsigned char bin[300];
    for (int i = 0; i < 300; i++)
        bin[i] = (unsigned char)(i * 7 + 3);
    char *enc = malloc(b64_encoded_len(300) + 1);
    unsigned char *dec = malloc(300);
    for (size_t n = 0; n <= 300; n++) {
        size_t k = b64_encode(bin, n, enc);
        CHECK(k == b64_encoded_len(n));
        size_t k2 = 0;
        char *enc2 = malloc(b64_encoded_len(n) + 1);
        for (size_t at = 0; at < n; at += 9)
            k2 += b64_encode(bin + at, n - at < 9 ? n - at : 9, enc2 + k2);
        CHECK(k2 == k && memcmp(enc, enc2, k) == 0);
        free(enc2);
        CHECK(b64_decode(enc, k, dec) == (long)n && memcmp(dec, bin, n) == 0);
    }
    unsigned char all[256];
    for (int i = 0; i < 256; i++)
        all[i] = (unsigned char)i;
    size_t k = b64_encode(all, 256, enc);
    CHECK(b64_decode(enc, k, dec) == 256 && memcmp(dec, all, 256) == 0);
    free(enc);
    free(dec);

    /* Not base64. */
    CHECK(b64_decode("Zm9", 3, back) == -1);       /* length */
    CHECK(b64_decode("Zm9v\n", 5, back) == -1);    /* a line break */
    CHECK(b64_decode("Zm 9", 4, back) == -1);      /* a space */
    CHECK(b64_decode("Zg==Zm9v", 8, back) == -1);  /* padding in the middle */
    CHECK(b64_decode("Z===", 4, back) == -1);      /* too much padding */
    CHECK(b64_decode("====", 4, back) == -1);
    CHECK(b64_decode("Zm=v", 4, back) == -1);      /* padding before data */
    CHECK(b64_decode("Zm9-", 4, back) == -1);      /* the URL alphabet */
    CHECK(b64_decode("Zm9\xC3", 4, back) == -1);
}

/* Reads every member, and the elements of arrays, to the end. Returns what
 * the last call returned: 0 for a whole, valid object, -1 for an error. Counts
 * members and elements read. */
static int read_all(const char *path, int *members, int *elements)
{
    *members = *elements = 0;
    jstream_t *s = jstream_open(path);
    if (!s)
        return -2;
    char *key, *text;
    int r;
    while ((r = jstream_next_key(s, &key)) == 1) {
        (*members)++;
        if (!strcmp(key, "arr")) {
            if (jstream_array_begin(s) == 0) {
                int e;
                while ((e = jstream_array_next(s, &text, NULL, 1 << 20)) == 1) {
                    (*elements)++;
                    free(text);
                }
            }
        } else if (jstream_value(s, &text, NULL, 1 << 20) == 0) {
            free(text);
        }
        free(key);
    }
    jstream_close(s);
    return r;
}

static const char DOC[] = "{\"a\":1,\"b\":\"x\\\"}{[\\\\\",\"c\":{\"d\":[1,{\"e\":\"]\"}],\"f\":true},"
                          "\"k\\u00e9y\":-2.5e3,\"arr\":[{\"k\":\"v1\"},{\"k\":\"v2\"},3,\"s\",[1,[2]],null],"
                          "\"z\":null}";

static void test_stream(void)
{
    put("doc.json", DOC, strlen(DOC));
    jstream_t *s = jstream_open(tpath("doc.json"));
    CHECK(s != NULL);
    char *key = NULL, *text = NULL;
    size_t len = 0;
    CHECK(jstream_next_key(s, &key) == 1);
    CHECK_STR(key, "a");
    free(key);
    CHECK(jstream_value(s, &text, &len, 100) == 0 && len == 1);
    CHECK_STR(text, "1");
    free(text);
    CHECK(jstream_next_key(s, &key) == 1);
    CHECK_STR(key, "b");
    free(key);
    CHECK(jstream_value(s, &text, &len, 100) == 0);
    cJSON *v = cJSON_Parse(text);
    CHECK(cJSON_IsString(v) && !strcmp(v->valuestring, "x\"}{[\\"));
    cJSON_Delete(v);
    free(text);
    CHECK(jstream_next_key(s, &key) == 1);
    CHECK_STR(key, "c");
    free(key);
    CHECK(jstream_value(s, &text, &len, 100) == 0);
    v = cJSON_Parse(text);
    CHECK(cJSON_IsObject(v) && cJSON_IsTrue(cJSON_GetObjectItem(v, "f")) &&
          cJSON_GetArraySize(cJSON_GetObjectItem(v, "d")) == 2);
    cJSON_Delete(v);
    free(text);
    CHECK(jstream_next_key(s, &key) == 1);
    CHECK_STR(key, "k\xC3\xA9y"); /* the key is unescaped */
    free(key);
    CHECK(jstream_value(s, &text, &len, 100) == 0);
    CHECK_STR(text, "-2.5e3");
    free(text);
    CHECK(jstream_next_key(s, &key) == 1);
    CHECK_STR(key, "arr");
    free(key);
    CHECK(jstream_array_begin(s) == 0);
    static const char *const want[] = {"{\"k\":\"v1\"}", "{\"k\":\"v2\"}", "3", "\"s\"", "[1,[2]]", "null"};
    for (int i = 0; i < 6; i++) {
        CHECK(jstream_array_next(s, &text, &len, 100) == 1);
        CHECK_STR(text, want[i]);
        free(text);
    }
    CHECK(jstream_array_next(s, &text, &len, 100) == 0);
    CHECK(jstream_next_key(s, &key) == 1);
    CHECK_STR(key, "z");
    free(key);
    CHECK(jstream_next_key(s, &key) == 0); /* null, not read, is skipped */
    CHECK(jstream_next_key(s, &key) == 0);
    CHECK(jstream_offset(s) == (long long)strlen(DOC));
    jstream_close(s);

    /* Pretty-printed, with a BOM: the same members. */
    cJSON *doc = cJSON_Parse(DOC);
    char *pretty = cJSON_Print(doc);
    char *bom = malloc(strlen(pretty) + 8);
    sprintf(bom, "\xEF\xBB\xBF%s\n\n", pretty);
    put("pretty.json", bom, strlen(bom));
    int members, elements;
    CHECK(read_all(tpath("pretty.json"), &members, &elements) == 0 && members == 6 && elements == 6);
    free(bom);
    free(pretty);
    cJSON_Delete(doc);

    /* Skipping: a value, and the rest of an array left half read. */
    s = jstream_open(tpath("doc.json"));
    int seen = 0;
    while (jstream_next_key(s, &key) == 1) {
        if (!strcmp(key, "c"))
            CHECK(jstream_skip(s) == 0);
        if (!strcmp(key, "arr")) {
            CHECK(jstream_array_begin(s) == 0);
            CHECK(jstream_array_next(s, &text, &len, 100) == 1);
            free(text);
        }
        if (!strcmp(key, "z"))
            seen = 1;
        free(key);
    }
    CHECK(seen);
    jstream_close(s);

    /* Every shorter piece of the document is cut off: never read as whole. */
    for (size_t n = 0; n < strlen(DOC); n++) {
        put("cut.json", DOC, n);
        int r = read_all(tpath("cut.json"), &members, &elements);
        if (r == 0)
            fprintf(stderr, "cut at %zu read as whole\n", n);
        CHECK(r != 0);
    }

    /* Not JSON, or not what was asked for. */
    static const char *const bad[] = {
        "{\"a\":1} x",        /* after the object */
        "{\"a\":1}}",
        "{\"a\":[1,2}",       /* nesting that doesn't match */
        "{\"a\":{\"b\":1]}",
        "{\"a\":\"open",     /* a string not closed */
        "{\"a\" 1}",          /* no colon */
        "{\"a\":1 \"b\":2}", /* no comma */
        "{\"a\":1,}",         /* a comma before the end */
        "{\"arr\":[1,]}",
        "{\"arr\":[,1]}",
        "{\"a\":\"line\nbreak\"}", /* a raw control character */
        "{\"a\":@}",
        "{a:1}",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        put("bad.json", bad[i], strlen(bad[i]));
        int r = read_all(tpath("bad.json"), &members, &elements);
        if (r != -1)
            fprintf(stderr, "bad %zu: %d\n", i, r);
        CHECK(r == -1);
    }
    put("arr.json", "[1,2]", 5);
    CHECK(jstream_open(tpath("arr.json")) == NULL);
    put("empty.json", "", 0);
    CHECK(jstream_open(tpath("empty.json")) == NULL);
    CHECK(jstream_open(tpath("missing.json")) == NULL);
    put("e.json", " { } \n", 6);
    CHECK(read_all(tpath("e.json"), &members, &elements) == 0 && members == 0);

    /* A value over the limit; and asking for an array where there is none. */
    s = jstream_open(tpath("doc.json"));
    CHECK(jstream_next_key(s, &key) == 1);
    free(key);
    CHECK(jstream_next_key(s, &key) == 1); /* "a" not read: skipped */
    free(key);
    CHECK(jstream_value(s, &text, &len, 5) == -1 && text == NULL);
    CHECK(jstream_next_key(s, &key) == -1); /* and it stays failed */
    jstream_close(s);
    s = jstream_open(tpath("doc.json"));
    CHECK(jstream_next_key(s, &key) == 1);
    free(key);
    CHECK(jstream_array_begin(s) == -1);
    jstream_close(s);
}

/* Elements far bigger than one read, many of them: each comes back whole,
 * and the buffer stays the size of about one element. */
static void test_stream_big(void)
{
    const size_t big = 300 * 1024;
    const int count = 40; /* 12 MB in all */
    FILE *f = fopen(tpath("big.json"), "wb");
    fputs("{\"head\":{\"n\":40},\n \"arr\" : [", f);
    char *chunk = malloc(big);
    for (int e = 0; e < count; e++) {
        for (size_t i = 0; i < big; i++)
            chunk[i] = (char)('A' + (i * 31 + (size_t)e) % 26);
        fprintf(f, "%s{\"i\":%d,\"s\":\"", e ? ",\n" : "", e);
        fwrite(chunk, 1, big, f);
        fputs("\"}", f);
    }
    fputs("],\"tail\":\"}\"}", f);
    fclose(f);

    jstream_t *s = jstream_open(tpath("big.json"));
    char *key, *text;
    size_t len;
    int got = 0, ok = 1;
    while (jstream_next_key(s, &key) == 1) {
        if (!strcmp(key, "arr")) {
            CHECK(jstream_array_begin(s) == 0);
            while (jstream_array_next(s, &text, &len, 1 << 20) == 1) {
                cJSON *v = cJSON_ParseWithLength(text, len);
                const cJSON *str = cJSON_GetObjectItem(v, "s");
                for (size_t i = 0; i < big; i++)
                    chunk[i] = (char)('A' + (i * 31 + (size_t)got) % 26);
                ok &= cJSON_GetObjectItem(v, "i")->valueint == got && cJSON_IsString(str) &&
                      strlen(str->valuestring) == big && memcmp(str->valuestring, chunk, big) == 0;
                cJSON_Delete(v);
                free(text);
                got++;
            }
        } else {
            CHECK(jstream_value(s, &text, &len, 1 << 20) == 0);
            free(text);
        }
        free(key);
    }
    CHECK(got == count && ok);
    CHECK(jstream_next_key(s, &key) == 0);
    size_t peak = jstream_buffer_peak(s);
    if (peak > 2 * (big + 64 * 1024))
        fprintf(stderr, "buffer peak %zu for elements of %zu\n", peak, big);
    CHECK(peak <= 2 * (big + 64 * 1024));
    jstream_close(s);

    /* Skipping the big array keeps none of it. */
    s = jstream_open(tpath("big.json"));
    while (jstream_next_key(s, &key) == 1) {
        if (!strcmp(key, "arr"))
            CHECK(jstream_skip(s) == 0);
        free(key);
    }
    CHECK(jstream_buffer_peak(s) <= 128 * 1024);
    jstream_close(s);

    /* An element over the limit fails instead of growing the buffer. */
    s = jstream_open(tpath("big.json"));
    CHECK(jstream_next_key(s, &key) == 1);
    free(key);
    CHECK(jstream_skip(s) == 0);
    CHECK(jstream_next_key(s, &key) == 1 && jstream_array_begin(s) == 0);
    free(key);
    CHECK(jstream_array_next(s, &text, &len, 100 * 1024) == -1);
    CHECK(jstream_buffer_peak(s) <= 4 * 100 * 1024);
    jstream_close(s);
    free(chunk);
}

/* ------------------------------------------------------------ backup and restore */

static const char *const DATA_FILES[] = {"settings.json", "sources.json", "tags.json",   "notes.json",
                                         "reading.json",  "seen.json",    "deleted.json", "articles/index.json"};
#define NDATA ((int)(sizeof(DATA_FILES) / sizeof(DATA_FILES[0])))

static char *read_rel(const char *dir, const char *rel, size_t *len)
{
    char p[700];
    snprintf(p, sizeof(p), "%s/%s", dir, rel);
    return file_read(p, len);
}

/* A data file as JSON, without the settings that a restore sets itself. */
static cJSON *load_rel(const char *dir, const char *rel)
{
    char *t = read_rel(dir, rel, NULL);
    cJSON *v = t ? cJSON_Parse(t) : NULL;
    free(t);
    cJSON_DeleteItemFromObject(v, "last_version");
    cJSON_DeleteItemFromObject(v, "last_backup");
    return v;
}

/* 1 if the two folders' data files hold the same JSON. */
static int same_data(const char *a, const char *b)
{
    int same = 1;
    for (int i = 0; i < NDATA; i++) {
        cJSON *x = load_rel(a, DATA_FILES[i]), *y = load_rel(b, DATA_FILES[i]);
        if (!x || !y || !cJSON_Compare(x, y, 1)) {
            char *tx = x ? cJSON_PrintUnformatted(x) : NULL, *ty = y ? cJSON_PrintUnformatted(y) : NULL;
            fprintf(stderr, "%s differs:\n  %.600s\n  %.600s\n", DATA_FILES[i], tx ? tx : "(none)", ty ? ty : "(none)");
            free(tx);
            free(ty);
            same = 0;
        }
        cJSON_Delete(x);
        cJSON_Delete(y);
    }
    return same;
}

/* 1 if both folders have the file, with the same bytes. */
static int same_file(const char *a, const char *b, const char *rel)
{
    size_t la, lb;
    char *x = read_rel(a, rel, &la), *y = read_rel(b, rel, &lb);
    int same = x && y && la == lb && memcmp(x, y, la) == 0;
    if (!same)
        fprintf(stderr, "%s differs or is missing\n", rel);
    free(x);
    free(y);
    return same;
}

/* A picture, drawn and stored as an article's picture (k < 0) or as picture
 * k of its text. */
static void give_picture(const char *dir, const char *id, int k, int shade)
{
    gfx_clear(GFX_WHITE);
    gfx_fill(0, 120, 200, 80, (uint8_t)shade);
    gfx_circle(150 - k * 10, 50, 30, 0, GFX_DARK);
    char png[700];
    snprintf(png, sizeof(png), "%s/../pic.png", dir);
    CHECK(gfx_save_png(png) == 0);
    size_t len;
    char *data = file_read(png, &len);
    if (k < 0) {
        CHECK(data && img_process(id, (const unsigned char *)data, len) == 0);
        store_set_has_image(id, 1);
    } else {
        CHECK(data && img_process_inline(id, k, (const unsigned char *)data, len) == 0);
    }
    free(data);
    unlink(png);
}

static void add_article(const char *id, const char *src, const char *srcname, const char *title, const char *body,
                        int64_t date)
{
    article_t a;
    memset(&a, 0, sizeof(a));
    snprintf(a.id, sizeof(a.id), "%s", id);
    a.source_url = (char *)src;
    a.source_name = (char *)srcname;
    a.title = (char *)title;
    a.link = "https://example.org/a";
    a.summary = (char *)body;
    a.date = date;
    a.fetched = date + 60;
    CHECK(store_add_article(&a, body) == 0);
}

#define SRC1 "https://pitchside.example/rss.xml"
#define SRC2 "https://madar.example/ar/rss.xml"
#define SRC3 "https://quiet.example/feed"
#define ID1 "0a1b2c3d4e5f6071"
#define ID2 "1a1b2c3d4e5f6072"
#define ID3 "2a1b2c3d4e5f6073"
#define IDX "3a1b2c3d4e5f6074" /* deleted */

/* A store with something of everything a backup holds. */
static void fill_store(const char *dir)
{
    CHECK(store_init(dir) == 0);
    int sport = 0, science = 0;
    CHECK(tags_add("Sport", TAG_GREEN, &sport) == TAG_OK);
    CHECK(tags_add("\xD8\xB9\xD9\x84\xD9\x88\xD9\x85", TAG_BLUE, &science) == TAG_OK); /* علوم */
    CHECK(store_add_source("Pitchside", SRC1) == SRC_ADDED);
    CHECK(store_add_source("\xD8\xA7\xD9\x84\xD9\x85\xD8\xAF\xD8\xA7\xD8\xB1", SRC2) == SRC_ADDED);
    CHECK(store_add_source("Quiet \"blog\"", SRC3) == SRC_ADDED);
    store_set_source_tag(0, sport);
    store_set_source_max(0, 40);
    store_set_source_tag(1, science);
    store_set_source_disabled(2, 1);

    add_article(ID1, SRC1, "Pitchside", "A late goal", "The match.\n\x1E" "0\nSecond half.\n\x1E" "2\nThe end.", 1798000000);
    add_article(ID2, SRC2, "\xD8\xA7\xD9\x84\xD9\x85\xD8\xAF\xD8\xA7\xD8\xB1", "\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7",
                "\xD9\x86\xD8\xB5 \"\xD9\x85\xD9\x82\xD8\xA7\xD9\x84\xD8\xA9\" \\ \t tab", 1798100000);
    add_article(ID3, SRC3, "Quiet", "Kept for later", "One paragraph.", 1797900000);
    add_article(IDX, SRC3, "Quiet", "Deleted one", "Gone.", 1797800000);
    give_picture(dir, ID1, -1, GFX_GRAY);
    give_picture(dir, ID1, 0, GFX_LIGHT);
    give_picture(dir, ID1, 2, GFX_DARK);
    give_picture(dir, ID3, -1, GFX_LIGHT);
    char *del[] = {IDX};
    store_delete_articles(del, 1);

    int i1 = store_find_article(ID1), i2 = store_find_article(ID2), i3 = store_find_article(ID3);
    store_set_read(i1, 1);
    store_set_starred(i3, 1);
    store_set_position(i2, 12, 40);
    store_set_last_read(i2, 1798200000);
    CHECK(store_article_set_tag(i3, science, 1) == 1);
    CHECK(notes_add(ID1, 0, 10, "The match.", "A note, with \"quotes\".") >= 0);
    CHECK(notes_add(ID2, 0, 2, "\xD9\x86\xD8\xB5", NULL) >= 0);
    stats_page_view(ID1, SRC1, 120, (time_t)1798200000);
    stats_opened(ID1, SRC1, "Source one", (time_t)1798200000);
    stats_finished(ID1, SRC1, "Title one", 300, (time_t)1798200100);
    store_seen_mark("4a1b2c3d4e5f6075", SRC1);
    store_seen_mark("5a1b2c3d4e5f6076", SRC2);

    store_set_lang(LANG_AR);
    prefs_set_theme_mode(THEME_DARK);
    prefs_set_invert_pictures(1);
    reading_prefs_t rp = *prefs_reading();
    rp.body = 130;
    rp.line = 160;
    rp.align = ALIGN_JUSTIFY;
    prefs_set_reading(&rp);
    prefs_set_zen(1);
    prefs_set_code_wrap(1);
    prefs_set_tips(TIP_HOLD);
    const char *only[] = {SRC2};
    store_set_filter(FILTER_READ_UNREAD, only, 1);
    store_set_filter_star(FILTER_STAR_ONLY);
    store_add_word(KW_SUGGEST, "goal");
    store_add_word(KW_EXCLUDE, "\xD8\xA5\xD8\xB9\xD9\x84\xD8\xA7\xD9\x86"); /* إعلان */
    store_set_suggest_mode(SUGGEST_TICK);
    store_set_pdf_style(2, 1);
    store_set_pdf_page(hf_from_bits(PDF_HEAD_ALL, PDF_FOOT_PAGE) | HF_PLACE(HF_WORDS, HF_HEAD) | HF_RULES, PDF_HL_NOTES);
    store_set_book_cover(4);
    store_set_library_visible(1); /* pictures and texts as .jpg and .txt */
    CHECK(store_save_all() == 0);
}

static int progress_calls, progress_last, progress_total, progress_bad;
static void on_progress(int done, int total, void *ud)
{
    (void)ud;
    progress_calls++;
    progress_bad |= done != progress_last + 1 || done > total;
    progress_last = done;
    progress_total = total;
}

static void test_backup_restore(void)
{
    char a[300], b[300], c[300], d[300], file[300];
    snprintf(a, sizeof(a), "%s/a", tdir);
    snprintf(b, sizeof(b), "%s/b", tdir);
    snprintf(c, sizeof(c), "%s/c", tdir);
    snprintf(d, sizeof(d), "%s/d", tdir);
    snprintf(file, sizeof(file), "%s/Al-Saheefa-backup.json", tdir);
    CHECK(mkdir_p(a) == 0 && mkdir_p(b) == 0 && mkdir_p(c) == 0 && mkdir_p(d) == 0);
    CHECK(gfx_init(240, 200) == 0);

    fill_store(a);
    backup_info_t info;
    progress_calls = progress_last = 0;
    CHECK(backup_write(file, &info, on_progress, NULL) == BACKUP_OK);
    CHECK(info.articles == 3 && info.sources == 3 && info.tags == 2 && info.notes == 2 && info.bytes > 0);
    CHECK(progress_calls == 3 && progress_total == 3 && !progress_bad);
    CHECK(store_last_backup() == info.created && info.created > 0);
    char tmp[320];
    snprintf(tmp, sizeof(tmp), "%s.tmp", file);
    CHECK(!file_exists(tmp));
    store_shutdown();

    /* The file: JSON, the header first, every picture in it. */
    size_t flen;
    char *txt = file_read(file, &flen);
    cJSON *doc = txt ? cJSON_Parse(txt) : NULL;
    CHECK(doc != NULL);
    CHECK(txt && !strncmp(txt, "{\"app\":\"Al-Saheefa\",\"backup\":1,", 29));
    const cJSON *arts = cJSON_GetObjectItem(doc, "articles");
    CHECK(cJSON_GetArraySize(arts) == 3);
    const cJSON *first = cJSON_GetArrayItem(arts, 0); /* newest first: the Arabic one */
    CHECK(first && !strcmp(cJSON_GetObjectItem(first, "id")->valuestring, ID2));
    const cJSON *withpics = cJSON_GetArrayItem(arts, 1);
    CHECK(cJSON_IsString(cJSON_GetObjectItem(withpics, "picture")));
    CHECK(cJSON_GetArraySize(cJSON_GetObjectItem(withpics, "pictures")) == 2);
    CHECK(cJSON_IsString(cJSON_GetObjectItem(withpics, "text")));
    const cJSON *src0 = cJSON_GetArrayItem(cJSON_GetObjectItem(doc, "sources"), 0);
    CHECK(src0 && cJSON_IsString(cJSON_GetObjectItem(src0, "tag")) &&
          !strcmp(cJSON_GetObjectItem(src0, "tag")->valuestring, "Sport"));
    cJSON_Delete(doc);
    free(txt);

    backup_info_t peek;
    CHECK(backup_peek(file, &peek) == BACKUP_OK);
    CHECK(peek.format == 1 && peek.articles == 3 && peek.sources == 3 && peek.tags == 2 && peek.notes == 2 &&
          peek.created == info.created && peek.bytes == info.bytes && !strcmp(peek.version, APP_VERSION));

    /* Into an empty app (a new reader): the same data, texts and pictures. */
    CHECK(store_init(b) == 0);
    progress_calls = progress_last = 0;
    CHECK(backup_restore(file, NULL, on_progress, NULL) == BACKUP_OK);
    CHECK(progress_calls == 3 && !progress_bad);
    CHECK(store_article_count() == 3 && store_source_count() == 3 && tags_count() == 2 && notes_count() == 2);
    CHECK(store_lang() == LANG_AR && prefs_theme_mode() == THEME_DARK && store_library_visible() == 1);
    CHECK(store_last_backup() == info.created && !strcmp(store_last_version(), APP_VERSION));
    CHECK(store_is_deleted(IDX));
    CHECK(store_seen("5a1b2c3d4e5f6076"));
    {
        const article_t *x1 = store_article(store_find_article(ID1)), *x2 = store_article(store_find_article(ID2)),
                        *x3 = store_article(store_find_article(ID3));
        CHECK(x1 && x1->read && x1->has_image && x2 && x2->pos == 12 && x2->progress == 40 &&
              x2->last_read == 1798200000 && !x2->has_image && x3 && x3->starred && x3->ntags == 1);
        const source_t *s0 = store_source(0);
        CHECK(s0 && s0->tag == tags_find("Sport") && s0->max_articles == 40 && store_source(2)->disabled);
        CHECK(store_filter_read() == FILTER_READ_UNREAD && store_filter_star() == FILTER_STAR_ONLY &&
              store_suggest_mode() == SUGGEST_TICK && store_book_cover() == 4 &&
              store_pdf_hf() == (hf_from_bits(PDF_HEAD_ALL, PDF_FOOT_PAGE) | HF_PLACE(HF_WORDS, HF_HEAD) | HF_RULES) && prefs_zen() && prefs_code_wrap());
        char *body = store_load_body(ID2);
        CHECK(body && strstr(body, "\t tab"));
        free(body);
    }
    store_shutdown();
    CHECK(same_data(a, b));
    static const char *const files[] = {"articles/" ID1 ".txt", "articles/" ID2 ".txt", "articles/" ID3 ".txt",
                                        "images/" ID1 ".jpg",   "images/" ID1 "_0.jpg", "images/" ID1 "_2.jpg",
                                        "images/" ID3 ".jpg"};
    for (int i = 0; i < 7; i++)
        CHECK(same_file(a, b, files[i]));
    char p[700];
    snprintf(p, sizeof(p), "%s/images/" ID1 ".thumb", b);
    CHECK(file_exists(p));
    snprintf(p, sizeof(p), "%s/images/" ID3 ".thumb", b);
    CHECK(file_exists(p));
    snprintf(p, sizeof(p), "%s/articles/" IDX ".txt", b);
    CHECK(!file_exists(p));
    /* What the store loads and saves again is still the same. */
    CHECK(store_init(b) == 0);
    CHECK(store_save_all() == 0);
    store_shutdown();
    CHECK(same_data(a, b));

    /* Over an app with other data: everything is the backup's afterwards, and
     * the other articles' files are gone. */
    CHECK(store_init(c) == 0);
    CHECK(store_add_source("Other", "https://other.example/rss") == SRC_ADDED);
    add_article("6a1b2c3d4e5f6077", "https://other.example/rss", "Other", "Other", "Other text.", 1798300000);
    give_picture(c, "6a1b2c3d4e5f6077", -1, GFX_GRAY);
    CHECK(notes_add("6a1b2c3d4e5f6077", 0, 5, "Other", "mine") >= 0);
    CHECK(store_save_all() == 0);
    CHECK(backup_restore(file, NULL, NULL, NULL) == BACKUP_OK);
    CHECK(store_find_article("6a1b2c3d4e5f6077") < 0 && store_source_index("https://other.example/rss") < 0);
    CHECK(notes_count() == 2 && notes_find("6a1b2c3d4e5f6077") < 0);
    store_shutdown();
    CHECK(same_data(a, c));
    snprintf(p, sizeof(p), "%s/articles/6a1b2c3d4e5f6077.rsa", c);
    CHECK(!file_exists(p));
    snprintf(p, sizeof(p), "%s/images/6a1b2c3d4e5f6077.rsp", c);
    CHECK(!file_exists(p));
    snprintf(p, sizeof(p), "%s/images/6a1b2c3d4e5f6077.thumb", c);
    CHECK(!file_exists(p));
    snprintf(p, sizeof(p), "%s/sources.json.bak", c); /* the files before the restore */
    char *bak = file_read(p, NULL);
    CHECK(bak && strstr(bak, "other.example"));
    free(bak);

    /* A damaged or cut-off file changes nothing. */
    CHECK(store_init(d) == 0);
    CHECK(store_add_source("Mine", "https://mine.example/rss") == SRC_ADDED);
    add_article("7a1b2c3d4e5f6078", "https://mine.example/rss", "Mine", "Mine", "My text.", 1798300000);
    CHECK(store_save_all() == 0);
    char *before[NDATA];
    size_t before_len[NDATA];
    for (int i = 0; i < NDATA; i++)
        before[i] = read_rel(d, DATA_FILES[i], &before_len[i]);
    txt = file_read(file, &flen);
    char cut[320];
    snprintf(cut, sizeof(cut), "%s/cut.json", tdir);
    const size_t cuts[] = {flen * 7 / 10, flen - 3, 60, 400};
    for (int k = 0; k < 4; k++) {
        CHECK(file_write(cut, txt, cuts[k]) == 0);
        backup_result_t r = backup_restore(cut, NULL, NULL, NULL);
        if (r != BACKUP_DAMAGED && r != BACKUP_NOT_BACKUP)
            fprintf(stderr, "cut at %zu: %d\n", cuts[k], r);
        CHECK(r == BACKUP_DAMAGED || (cuts[k] < 100 && r == BACKUP_NOT_BACKUP));
        CHECK(store_article_count() == 1 && store_source_count() == 1 && tags_count() == 0);
        for (int i = 0; i < NDATA; i++) {
            size_t n;
            char *now = read_rel(d, DATA_FILES[i], &n);
            CHECK(now && before[i] && n == before_len[i] && !memcmp(now, before[i], n));
            free(now);
            char t2[700];
            snprintf(t2, sizeof(t2), "%s/%s.tmp", d, DATA_FILES[i]);
            CHECK(!file_exists(t2));
        }
        snprintf(p, sizeof(p), "%s/articles/" ID1 ".rsa", d);
        CHECK(!file_exists(p));
        snprintf(p, sizeof(p), "%s/images/" ID1 ".rsp", d);
        CHECK(!file_exists(p));
    }
    /* Valid JSON with a broken article in it. */
    {
        /* The last "articles": the reading statistics have one too. */
        const char *art = NULL;
        for (const char *q = txt; (q = strstr(q, "\"articles\":[")); q++)
            art = q;
        CHECK(art != NULL);
        size_t at = (size_t)(art - txt) + strlen("\"articles\":[");
        strbuf sb;
        sb_init(&sb);
        sb_append(&sb, txt, at);
        sb_puts(&sb, "\"not an article\",");
        sb_puts(&sb, txt + at);
        CHECK(file_write(cut, sb.s, sb.len) == 0);
        sb_free(&sb);
        CHECK(backup_restore(cut, NULL, NULL, NULL) == BACKUP_DAMAGED);
        CHECK(store_article_count() == 1);
    }
    for (int i = 0; i < NDATA; i++)
        free(before[i]);

    /* Not a backup, or a newer one: refused before anything is written. */
    char other[320];
    snprintf(other, sizeof(other), "%s/other.json", tdir);
    const char *notbackup[] = {
        "{\"sources\":[{\"name\":\"A\",\"url\":\"https://a.example/rss\"}]}",
        "{\"app\":\"Another app\",\"backup\":1,\"articles\":[]}",
        "{\"backup\":1,\"app\":\"Al-Saheefa\",\"articles\":[]}", /* not starting with the name */
        "{\"app\":\"Al-Saheefa\",\"articles\":[]}",
        "{\"app\":\"Al-Saheefa\",\"backup\":0}",
        "[1,2,3]",
        "not json",
    };
    for (size_t i = 0; i < sizeof(notbackup) / sizeof(notbackup[0]); i++) {
        CHECK(file_write(other, notbackup[i], strlen(notbackup[i])) == 0);
        CHECK(backup_peek(other, NULL) == BACKUP_NOT_BACKUP);
        CHECK(backup_restore(other, NULL, NULL, NULL) == BACKUP_NOT_BACKUP);
    }
    CHECK(backup_peek(cut, NULL) == BACKUP_OK); /* the header is whole */
    snprintf(p, sizeof(p), "%s/missing.json", tdir);
    CHECK(backup_peek(p, NULL) == BACKUP_NOT_BACKUP);
    const char *newer = "{\"app\":\"Al-Saheefa\",\"backup\":2,\"version\":\"9.0.0\",\"created\":1,"
                        "\"contents\":{},\"sources\":[{\"url\":\"https://n.example/rss\",\"tag\":\"X\"}],\"articles\":[]}";
    CHECK(file_write(other, newer, strlen(newer)) == 0);
    backup_info_t ni;
    CHECK(backup_peek(other, &ni) == BACKUP_NEWER && ni.format == 2 && !strcmp(ni.version, "9.0.0"));
    CHECK(backup_restore(other, NULL, NULL, NULL) == BACKUP_NEWER);
    CHECK(store_article_count() == 1 && store_source_count() == 1);
    srcfile_t sf;
    CHECK(backup_read_sources(other, &sf) == 1); /* its sources can still be added */
    srcfile_free(&sf);
    store_shutdown();

    /* The sources of a backup, as Add sources reads them. */
    CHECK(backup_read_sources(file, &sf) == 3);
    CHECK(sf.n == 3 && sf.nfolders == 2 && !strcmp(sf.items[0].folder, "Sport") && sf.items[0].max == 40 &&
          sf.items[2].disabled);
    srcfile_free(&sf);
    snprintf(other, sizeof(other), "%s/other.json", tdir);
    CHECK(file_write(other, notbackup[0], strlen(notbackup[0])) == 0);
    CHECK(backup_read_sources(other, &sf) == -1); /* a sources file is read as one, not here */
    free(txt);

    /* A backup with only its header: the app becomes empty. Article ids that
     * aren't ids, and picture numbers out of range, write nothing. */
    const char *tiny = "{\"app\":\"Al-Saheefa\",\"backup\":1,\"articles\":["
                       "{\"id\":\"../../../etc/pass\",\"source_url\":\"https://x.example/\",\"text\":\"x\"},"
                       "{\"id\":\"8a1b2c3d4e5f6079\",\"source_url\":\"https://x.example/\",\"title\":\"T\",\"text\":\"Hi\","
                       "\"picture\":\"not base64!\",\"has_image\":true,\"pictures\":{\"100\":\"QUJD\",\"x\":\"QUJD\",\"7\":\"QUJD\"}}"
                       "]}";
    CHECK(file_write(other, tiny, strlen(tiny)) == 0);
    CHECK(store_init(d) == 0);
    CHECK(backup_restore(other, NULL, NULL, NULL) == BACKUP_OK);
    CHECK(store_source_count() == 0 && tags_count() == 0 && notes_count() == 0 && store_article_count() == 1);
    CHECK(store_article(0) && !store_article(0)->has_image);
    CHECK(!strcmp(store_last_version(), APP_VERSION) && store_last_backup() == 0);
    store_shutdown();
    snprintf(p, sizeof(p), "%s/images/8a1b2c3d4e5f6079_7.rsp", d);
    CHECK(file_exists(p));
    snprintf(p, sizeof(p), "%s/images/8a1b2c3d4e5f6079_100.rsp", d);
    CHECK(!file_exists(p));
    snprintf(p, sizeof(p), "%s/images/8a1b2c3d4e5f6079.rsp", d);
    CHECK(!file_exists(p));
    snprintf(p, sizeof(p), "%s/../etc", tdir);
    CHECK(!file_exists(p));
    snprintf(p, sizeof(p), "%s/articles/7a1b2c3d4e5f6078.rsa", d); /* the app's article before */
    CHECK(!file_exists(p));
}

int main(void)
{
    if (!mkdtemp(tdir))
        return 1;
    test_base64();
    test_stream();
    test_stream_big();
    test_backup_restore();
    char cmd[300];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", tdir);
    if (system(cmd) != 0)
        fprintf(stderr, "could not remove %s\n", tdir);
    CHECK_DONE();
}
