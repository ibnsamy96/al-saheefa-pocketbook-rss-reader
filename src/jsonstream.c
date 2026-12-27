#include "jsonstream.h"

#include "util.h"

#include "cJSON.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define JS_CHUNK (64 * 1024) /* bytes read at a time */
#define JS_DEPTH 512         /* nesting inside one value */
#define JS_KEY_MAX 4096      /* a key, with its quotes */

enum { ST_KEY_FIRST, ST_KEY_NEXT, ST_VALUE, ST_ARRAY, ST_DONE };

struct jstream {
    FILE *f;
    char *buf;
    size_t cap, pos, end; /* the bytes not read yet are buf[pos..end) */
    long long base;       /* where buf[0] is in the file */
    size_t peak;
    int eof, err;
    int state;     /* ST_*: what the next call expects */
    int arr_first; /* in an array, before its first element */
};

static int fail(jstream_t *s)
{
    s->err = 1;
    return -1;
}

/* Reads more of the file after buf[end], first dropping what is before
 * buf[keep] (pos moves with the bytes it points at; keep <= pos). Returns
 * how many bytes came, 0 at the end of the file or on an error. */
static size_t more(jstream_t *s, size_t keep)
{
    if (s->eof || s->err)
        return 0;
    if (keep > 0) {
        memmove(s->buf, s->buf + keep, s->end - keep);
        s->base += (long long)keep;
        s->pos -= keep;
        s->end -= keep;
    }
    if (s->cap - s->end < JS_CHUNK) {
        size_t ncap = s->cap ? s->cap : JS_CHUNK;
        while (ncap - s->end < JS_CHUNK)
            ncap *= 2;
        char *nb = realloc(s->buf, ncap);
        if (!nb) {
            s->err = 1;
            return 0;
        }
        s->buf = nb;
        s->cap = ncap;
        if (ncap > s->peak)
            s->peak = ncap;
    }
    size_t n = fread(s->buf + s->end, 1, JS_CHUNK, s->f);
    if (n == 0) {
        if (ferror(s->f))
            s->err = 1;
        s->eof = 1;
    }
    s->end += n;
    return n;
}

/* The next byte that isn't a space (not taken), or -1 at the end of the file. */
static int next_char(jstream_t *s)
{
    for (;;) {
        if (s->pos == s->end && !more(s, s->pos))
            return -1;
        unsigned char c = (unsigned char)s->buf[s->pos];
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r')
            return c;
        s->pos++;
    }
}

static int literal_char(unsigned char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '+' || c == '-' ||
           c == '.';
}

/* Finds the end of the value at pos: a string, an object, an array or a
 * literal (a number, true, false, null). With keep, the value stays in the
 * buffer from pos and *len gets its length (at most max); without, the bytes
 * are dropped as they are passed and pos ends after the value. 0 or -1. */
static int scan(jstream_t *s, int keep, size_t max, size_t *len)
{
    int c = next_char(s);
    if (c < 0)
        return fail(s);
    char stack[JS_DEPTH];
    int depth = 0, in_str = 0, esc = 0;
    int literal = c != '{' && c != '[' && c != '"';
    if (literal && !literal_char((unsigned char)c))
        return fail(s);
    size_t i = s->pos;
    for (;;) {
        if (i == s->end) {
            if (!keep)
                s->pos = i; /* nothing before it is needed */
            size_t off = i - s->pos;
            if (!more(s, s->pos))
                return fail(s); /* cut off: a value is always followed by , } or ] */
            i = s->pos + off;
        }
        if (keep && i - s->pos >= max)
            return fail(s);
        unsigned char ch = (unsigned char)s->buf[i];
        if (literal) {
            if (ch == ',' || ch == '}' || ch == ']' || ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r')
                break;
            if (!literal_char(ch))
                return fail(s);
            i++;
            continue;
        }
        i++;
        if (in_str) {
            if (esc)
                esc = 0;
            else if (ch == '\\')
                esc = 1;
            else if (ch == '"') {
                in_str = 0;
                if (depth == 0)
                    break;
            } else if (ch < 0x20) {
                return fail(s); /* control characters are escaped in JSON */
            }
            continue;
        }
        if (ch == '"') {
            in_str = 1;
        } else if (ch == '{' || ch == '[') {
            if (depth >= JS_DEPTH)
                return fail(s);
            stack[depth++] = ch == '{' ? '}' : ']';
        } else if (ch == '}' || ch == ']') {
            if (depth == 0 || stack[depth - 1] != (char)ch)
                return fail(s);
            if (--depth == 0)
                break;
        }
    }
    if (keep) {
        *len = i - s->pos;
    } else {
        s->pos = i;
        if (len)
            *len = 0;
    }
    return 0;
}

static int take(jstream_t *s, char **text, size_t *len, size_t max)
{
    size_t n;
    if (scan(s, 1, max, &n))
        return -1;
    char *t = xstrndup(s->buf + s->pos, n);
    if (!t)
        return fail(s);
    s->pos += n;
    *text = t;
    if (len)
        *len = n;
    return 0;
}

jstream_t *jstream_open(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    jstream_t *s = calloc(1, sizeof(*s));
    if (!s) {
        fclose(f);
        return NULL;
    }
    s->f = f;
    s->state = ST_KEY_FIRST;
    if (!more(s, 0)) {
        jstream_close(s);
        return NULL;
    }
    if (s->end >= 3 && (unsigned char)s->buf[0] == 0xEF && (unsigned char)s->buf[1] == 0xBB &&
        (unsigned char)s->buf[2] == 0xBF)
        s->pos = 3;
    if (next_char(s) != '{') {
        jstream_close(s);
        return NULL;
    }
    s->pos++;
    return s;
}

void jstream_close(jstream_t *s)
{
    if (!s)
        return;
    if (s->f)
        fclose(s->f);
    free(s->buf);
    free(s);
}

static int array_step(jstream_t *s, char **text, size_t *len, size_t max, int skip)
{
    if (s->err || s->state != ST_ARRAY)
        return fail(s);
    int c = next_char(s);
    if (c == ']') {
        s->pos++;
        s->state = ST_KEY_NEXT;
        return 0;
    }
    if (!s->arr_first) {
        if (c != ',')
            return fail(s);
        s->pos++;
        if (next_char(s) == ']')
            return fail(s); /* a comma before the end */
    }
    s->arr_first = 0;
    if (skip)
        return scan(s, 0, 0, NULL) ? -1 : 1;
    return take(s, text, len, max) ? -1 : 1;
}

int jstream_next_key(jstream_t *s, char **key)
{
    *key = NULL;
    if (s->err)
        return -1;
    if (s->state == ST_DONE)
        return 0;
    if (s->state == ST_VALUE && jstream_skip(s))
        return -1;
    if (s->state == ST_ARRAY) {
        int r;
        while ((r = array_step(s, NULL, NULL, 0, 1)) == 1)
            ;
        if (r < 0)
            return -1;
    }
    int c = next_char(s);
    if (s->state == ST_KEY_NEXT) {
        if (c == ',') {
            s->pos++;
            c = next_char(s);
            if (c != '"')
                return fail(s);
        } else if (c != '}') {
            return fail(s);
        }
    } else if (c != '"' && c != '}') {
        return fail(s);
    }
    if (c == '}') {
        s->pos++;
        if (next_char(s) >= 0 || s->err)
            return fail(s); /* something after the object */
        s->state = ST_DONE;
        return 0;
    }
    size_t n;
    if (scan(s, 1, JS_KEY_MAX, &n))
        return -1;
    cJSON *k = cJSON_ParseWithLength(s->buf + s->pos, n);
    s->pos += n;
    if (!cJSON_IsString(k) || !(*key = xstrdup(k->valuestring))) {
        cJSON_Delete(k);
        return fail(s);
    }
    cJSON_Delete(k);
    if (next_char(s) != ':') {
        free(*key);
        *key = NULL;
        return fail(s);
    }
    s->pos++;
    s->state = ST_VALUE;
    return 1;
}

int jstream_value(jstream_t *s, char **text, size_t *len, size_t max)
{
    *text = NULL;
    if (s->err || s->state != ST_VALUE)
        return fail(s);
    if (take(s, text, len, max))
        return -1;
    s->state = ST_KEY_NEXT;
    return 0;
}

int jstream_skip(jstream_t *s)
{
    if (s->err || s->state != ST_VALUE)
        return fail(s);
    if (scan(s, 0, 0, NULL))
        return -1;
    s->state = ST_KEY_NEXT;
    return 0;
}

int jstream_array_begin(jstream_t *s)
{
    if (s->err || s->state != ST_VALUE || next_char(s) != '[')
        return fail(s);
    s->pos++;
    s->state = ST_ARRAY;
    s->arr_first = 1;
    return 0;
}

int jstream_array_next(jstream_t *s, char **text, size_t *len, size_t max)
{
    *text = NULL;
    return array_step(s, text, len, max, 0);
}

long long jstream_offset(const jstream_t *s) { return s->base + (long long)s->pos; }
size_t jstream_buffer_peak(const jstream_t *s) { return s->peak; }
