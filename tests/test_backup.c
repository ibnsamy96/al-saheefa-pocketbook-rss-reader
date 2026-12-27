/* The backup: base64 for its pictures, the streaming JSON reader. */
#include "check.h"
#include "jsonstream.h"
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

int main(void)
{
    if (!mkdtemp(tdir))
        return 1;
    test_base64();
    test_stream();
    test_stream_big();
    char cmd[300];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", tdir);
    if (system(cmd) != 0)
        fprintf(stderr, "could not remove %s\n", tdir);
    CHECK_DONE();
}
