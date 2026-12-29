#include "appicon.h"

#include "cJSON.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <math.h>

/* ---- the drawing: the website's journal as thin line art on a 32-unit
 * grid, like the reader's own app icons (the firmware 6 "Line" theme). Its
 * size and lines were measured from the reader's Notes and Apps icons beside
 * it: a square about 15 units (57 px at 122) with nearly square corners, and
 * lines about 0.65 units (2.5 px). Selected, the reader's icons are a black
 * circle with the drawing in white; the focused icon is that.
 *
 * The shapes below are given on that first grid; the icon draws them 1.1 times
 * larger (a 16.5-unit square) centered a unit below the middle, so the drawing
 * is as big as Notes and Apps and as near its name. The circle is 1.5 times the
 * square across, as Notes' is (it was nearly the whole icon). */

#define STROKE 0.65
#define SCALE 1.1      /* the drawing's size on the icon */
#define CENTER_Y 17.0  /* its center on the icon (x: 16) */
#define CIRCLE_R 12.4  /* the selected circle, on the icon */

/* Distance from (x, y) to the outline of a rounded rectangle (negative
 * inside, positive outside). */
static double rrect_dist(double x, double y, double x0, double y0, double w, double h, double r)
{
    double cx = x0 + w / 2, cy = y0 + h / 2;
    double qx = fabs(x - cx) - (w / 2 - r), qy = fabs(y - cy) - (h / 2 - r);
    double ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    double in = qx > qy ? qx : qy;
    return sqrt(ox * ox + oy * oy) + (in < 0 ? in : 0) - r;
}

/* Distance from (x, y) to the segment a-b. */
static double seg_dist(double x, double y, double ax, double ay, double bx, double by)
{
    double dx = bx - ax, dy = by - ay, l = dx * dx + dy * dy;
    double t = l > 0 ? ((x - ax) * dx + (y - ay) * dy) / l : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    double px = ax + t * dx - x, py = ay + t * dy - y;
    return sqrt(px * px + py * py);
}

static int in_triangle(double x, double y, const double *p)
{
    double d1 = (x - p[2]) * (p[1] - p[3]) - (p[0] - p[2]) * (y - p[3]);
    double d2 = (x - p[4]) * (p[3] - p[5]) - (p[2] - p[4]) * (y - p[5]);
    double d3 = (x - p[0]) * (p[5] - p[1]) - (p[4] - p[0]) * (y - p[1]);
    int neg = d1 < 0 || d2 < 0 || d3 < 0, pos = d1 > 0 || d2 > 0 || d3 > 0;
    return !(neg && pos);
}

/* 1 where the drawing has ink. */
static int ink(double x, double y)
{
    const double h = STROKE / SCALE / 2;
    if (fabs(rrect_dist(x, y, 8.5, 8.5, 15, 15, 0.35)) <= h) /* the page: a square */
        return 1;
    if (fabs(rrect_dist(x, y, 10.7, 10.7, 10.6, 2.1, 0.15)) <= h) /* the masthead */
        return 1;
    for (int i = 0; i < 3; i++) /* three lines of text */
        if (seg_dist(x, y, 10.8, 15.6 + i * 2.5, 13.9, 15.6 + i * 2.5) <= h)
            return 1;
    if (fabs(rrect_dist(x, y, 15.4, 14.7, 5.9, 6.6, 0.15)) <= h) /* the picture */
        return 1;
    static const double hill[6] = {16.4, 20.4, 18.35, 17.6, 20.3, 20.4};
    return in_triangle(x, y, hill);
}

void appicon_draw(uint8_t *px, int size, int focused)
{
    const int ss = 4; /* 4 x 4 samples a pixel, averaged */
    for (int py = 0; py < size; py++)
        for (int pxl = 0; pxl < size; pxl++) {
            int white = 0;
            for (int sy = 0; sy < ss; sy++)
                for (int sx = 0; sx < ss; sx++) {
                    double x = (pxl + (sx + 0.5) / ss) * 32.0 / size, y = (py + (sy + 0.5) / ss) * 32.0 / size;
                    int v = !ink(16 + (x - 16) / SCALE, 16 + (y - CENTER_Y) / SCALE);
                    if (focused && (x - 16) * (x - 16) + (y - CENTER_Y) * (y - CENTER_Y) <= CIRCLE_R * CIRCLE_R)
                        v = !v; /* the circle: black, the drawing white */
                    white += v;
                }
            px[py * size + pxl] = (uint8_t)((white * 255 + ss * ss / 2) / (ss * ss));
        }
}

/* ---- BMP */

static void put16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void put32(unsigned char *p, unsigned long v)
{
    put16(p, (unsigned)(v & 0xFFFF));
    put16(p + 2, (unsigned)(v >> 16));
}

unsigned char *appicon_bmp(const uint8_t *px, int w, int h, size_t *len)
{
    size_t stride = ((size_t)w + 3) & ~(size_t)3, head = 14 + 40 + 256 * 4, n = head + stride * (size_t)h;
    unsigned char *b = calloc(1, n);
    if (!b)
        return NULL;
    b[0] = 'B';
    b[1] = 'M';
    put32(b + 2, n);
    put32(b + 10, head);
    put32(b + 14, 40);
    put32(b + 18, (unsigned long)w);
    put32(b + 22, (unsigned long)h); /* positive: rows from the bottom */
    put16(b + 26, 1);
    put16(b + 28, 8);
    put32(b + 34, stride * (size_t)h);
    put32(b + 38, 2835); /* 72 dpi */
    put32(b + 42, 2835);
    put32(b + 46, 256);
    for (int i = 0; i < 256; i++) {
        unsigned char *e = b + 54 + i * 4;
        e[0] = e[1] = e[2] = (unsigned char)i;
    }
    for (int y = 0; y < h; y++)
        memcpy(b + head + stride * (size_t)(h - 1 - y), px + (size_t)y * (size_t)w, (size_t)w);
    *len = n;
    return b;
}

/* ---- view.json */

/* Sets obj[key] to the string v; 1 if it changed. */
static int set_str(cJSON *obj, const char *key, const char *v)
{
    cJSON *cur = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsString(cur) && !strcmp(cur->valuestring, v))
        return 0;
    cJSON *s = cJSON_CreateString(v);
    if (!s)
        return 0;
    if (cur)
        cJSON_ReplaceItemInObjectCaseSensitive(obj, key, s);
    else
        cJSON_AddItemToObject(obj, key, s);
    return 1;
}

static int in_apps(const cJSON *group)
{
    const cJSON *apps = cJSON_GetObjectItemCaseSensitive(group, "apps"), *a;
    cJSON_ArrayForEach(a, apps)
    {
        if (cJSON_IsString(a) && !strcmp(a->valuestring, APPICON_KEY))
            return 1;
    }
    return 0;
}

char *appicon_merge(const char *json, const char *path, const char *title, const char *icon, const char *focused)
{
    cJSON *root = json ? cJSON_Parse(json) : NULL;
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return NULL;
    }
    int changed = 0;
    cJSON *apps = cJSON_GetObjectItemCaseSensitive(root, "applications");
    if (!apps) {
        apps = cJSON_AddObjectToObject(root, "applications");
        changed = 1;
    }
    if (!cJSON_IsObject(apps)) { /* not the layout this was made for: leave it */
        cJSON_Delete(root);
        return NULL;
    }
    cJSON *e = cJSON_GetObjectItemCaseSensitive(apps, APPICON_KEY);
    if (e && !cJSON_IsObject(e)) {
        cJSON_DeleteItemFromObjectCaseSensitive(apps, APPICON_KEY);
        e = NULL;
    }
    if (!e) {
        e = cJSON_CreateObject();
        if (!e) {
            cJSON_Delete(root);
            return NULL;
        }
        /* Before the firmware's "_comment", where guides put their apps. */
        cJSON *comment = cJSON_GetObjectItemCaseSensitive(apps, "_comment");
        if (comment) {
            int at = 0;
            for (cJSON *c = apps->child; c && c != comment; c = c->next)
                at++;
            e->string = strdup(APPICON_KEY);
            if (!e->string || !cJSON_InsertItemInArray(apps, at, e)) {
                cJSON_Delete(e);
                cJSON_Delete(root);
                return NULL;
            }
        } else {
            cJSON_AddItemToObject(apps, APPICON_KEY, e);
        }
        changed = 1;
    }
    changed |= set_str(e, "path", path);
    changed |= set_str(e, "title", title);
    changed |= set_str(e, "icon", icon);
    changed |= set_str(e, "focused_icon", focused);

    cJSON *view = cJSON_GetObjectItemCaseSensitive(root, "view");
    cJSON *groups = view ? cJSON_GetObjectItemCaseSensitive(view, "groups") : NULL;
    if (cJSON_IsArray(groups) && cJSON_GetArraySize(groups) > 0) {
        int listed = 0;
        cJSON *g, *general = NULL, *first = NULL;
        cJSON_ArrayForEach(g, groups)
        {
            if (!cJSON_IsObject(g))
                continue;
            listed |= in_apps(g);
            if (!first)
                first = g;
            const cJSON *t = cJSON_GetObjectItemCaseSensitive(g, "title");
            if (!general && cJSON_IsString(t) && !strcmp(t->valuestring, "@General"))
                general = g;
        }
        cJSON *into = general ? general : first;
        if (!listed && into) {
            cJSON *list = cJSON_GetObjectItemCaseSensitive(into, "apps");
            if (!list)
                list = cJSON_AddArrayToObject(into, "apps");
            if (cJSON_IsArray(list)) {
                cJSON_AddItemToArray(list, cJSON_CreateString(APPICON_KEY));
                changed = 1;
            }
        }
    }
    char *out = changed ? cJSON_Print(root) : NULL;
    cJSON_Delete(root);
    if (out) { /* a text file ends with a line ending */
        size_t n = strlen(out);
        char *o2 = realloc(out, n + 2);
        if (o2) {
            out = o2;
            out[n] = '\n';
            out[n + 1] = 0;
        }
    }
    return out;
}

/* Writes data to path unless the file already holds it; 1 written, 0 the
 * same, -1 failed. */
static int write_if_different(const char *path, const void *data, size_t len)
{
    size_t old_len = 0;
    char *old = file_read(path, &old_len);
    int same = old && old_len == len && !memcmp(old, data, len);
    free(old);
    if (same)
        return 0;
    return file_write_safe(path, data, len) ? -1 : 1;
}

appicon_result_t appicon_update(const char *lang, const char *view_path, const char *icon_dir, const char *app_path)
{
    size_t len = 0;
    char *view = file_read(view_path, &len);
    if (!view)
        return APPICON_NO_VIEW;
    if (strlen(view) != len) {
        free(view);
        return APPICON_BAD_VIEW;
    }
    char icon[1100], focused[1100];
    snprintf(icon, sizeof(icon), "%s/al-saheefa.bmp", icon_dir);
    snprintf(focused, sizeof(focused), "%s/al-saheefa_f.bmp", icon_dir);
    const char *title = lang && !strncmp(lang, "ar", 2) ? "\xD8\xA7\xD9\x84\xD8\xB5\xD8\xAD\xD9\x8A\xD9\x81\xD8\xA9"
                                                        : "Al-Saheefa";
    char *out = appicon_merge(view, app_path, title, icon, focused);
    if (!out) {
        cJSON *probe = cJSON_Parse(view);
        int ok = cJSON_IsObject(probe);
        cJSON_Delete(probe);
        if (!ok) {
            free(view);
            return APPICON_BAD_VIEW;
        }
    }
    int wrote = 0;
    /* The icons first: the entry never points at missing files. */
    if (mkdir_p(icon_dir) && !file_exists(icon_dir)) {
        free(view);
        free(out);
        return APPICON_FAILED;
    }
    uint8_t px[APPICON_SIZE * APPICON_SIZE];
    for (int f = 0; f < 2; f++) {
        appicon_draw(px, APPICON_SIZE, f);
        size_t n = 0;
        unsigned char *bmp = appicon_bmp(px, APPICON_SIZE, APPICON_SIZE, &n);
        int rc = bmp ? write_if_different(f ? focused : icon, bmp, n) : -1;
        free(bmp);
        if (rc < 0) {
            free(view);
            free(out);
            return APPICON_FAILED;
        }
        wrote |= rc;
    }
    if (out) {
        char backup[1200];
        snprintf(backup, sizeof(backup), "%s.before-al-saheefa", view_path);
        if (!file_exists(backup) && file_write_safe(backup, view, len)) {
            free(view);
            free(out);
            return APPICON_FAILED;
        }
        int rc = file_write_safe(view_path, out, strlen(out));
        free(out);
        if (rc) {
            free(view);
            return APPICON_FAILED;
        }
        wrote = 1;
    }
    free(view);
    return wrote ? APPICON_WRITTEN : APPICON_UNCHANGED;
}

const char *appicon_result_name(appicon_result_t r)
{
    switch (r) {
    case APPICON_UNCHANGED: return "already set";
    case APPICON_WRITTEN: return "written";
    case APPICON_NO_VIEW: return "no view.json (the reader doesn't use one): nothing done";
    case APPICON_BAD_VIEW: return "view.json is not a JSON object: left alone";
    default: return "cannot write";
    }
}
