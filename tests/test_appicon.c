/* The app's icon on the Applications screen: the drawing, the BMP, and the
 * entry merged into view.json (src/appicon.c). */
#include "appicon.h"
#include "cJSON.h"
#include "check.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define APP "/mnt/ext1/applications/rssreader.app"
#define ICON "/mnt/ext1/system/icons/al-saheefa.bmp"
#define FOCUSED "/mnt/ext1/system/icons/al-saheefa_f.bmp"

static const char *const VIEW =
    "{\n\t\"version\": \"5\",\n\t\"applications\": {\n"
    "\t\t\"U_koreader\": {\"path\": \"/mnt/ext1/applications/koreader.app\", \"title\": \"KOReader\"},\n"
    "\t\t\"_comment\": [\"Fields - application key id\"]\n\t},\n"
    "\t\"view\": {\"groups\": [{\"title\": \"@Games\", \"apps\": []},\n"
    "\t\t{\"title\": \"@General\", \"sort\": \"title\", \"apps\": [\"PB_Library\", \"U_koreader\"]}]}\n}\n";

static unsigned px_at(const uint8_t *px, int size, double gx, double gy)
{
    return px[(int)(gy * size / 32) * size + (int)(gx * size / 32)];
}

/* A point of the drawing, given on its own grid (a 15-unit square at 8.5),
 * on the icon: 1.1 times larger, centered at (16, 17). */
static int at(const uint8_t *px, double ox, double oy)
{
    return px_at(px, APPICON_SIZE, 16 + (ox - 16) * 1.1, 17 + (oy - 16) * 1.1);
}

static void test_draw(void)
{
    uint8_t px[APPICON_SIZE * APPICON_SIZE], fx[APPICON_SIZE * APPICON_SIZE];
    appicon_draw(px, APPICON_SIZE, 0);
    appicon_draw(fx, APPICON_SIZE, 1);
    /* Line art (32-unit grid): mostly white, thin black outlines. */
    int dark = 0;
    for (int i = 0; i < APPICON_SIZE * APPICON_SIZE; i++)
        dark += px[i] < 128;
    CHECK(dark > APPICON_SIZE * APPICON_SIZE / 40 && dark < APPICON_SIZE * APPICON_SIZE / 8); /* light */
    /* Square, as the reader's icons: as wide as it is tall, sharp corners. */
    CHECK(at(px, 8.5, 8.5) < 96 && at(px, 23.5, 23.5) < 96);
    CHECK(at(px, 16, 23.5) < 64 && at(px, 23.5, 16) < 64);
    CHECK(at(px, 16, 25) == 255 && at(px, 25, 16) == 255);
    CHECK(px_at(px, APPICON_SIZE, 1, 1) == 255);   /* around it */
    CHECK(at(px, 8.5, 16) < 64);  /* the square's outline */
    CHECK(at(px, 9.6, 16) == 255); /* inside the square */
    CHECK(at(px, 16, 10.7) < 64); /* the masthead's outline */
    CHECK(at(px, 16, 11.75) == 255); /* inside the masthead */
    CHECK(at(px, 12, 15.6) < 64); /* a line of text */
    CHECK(at(px, 12, 16.85) == 255); /* between lines */
    CHECK(at(px, 18.35, 19.6) < 64); /* the hill in the picture */
    CHECK(at(px, 18.35, 16.2) == 255); /* the picture's sky */
    /* Focused: the reader's selected look, white lines in a black circle
     * 1.5 times the square across (radius 12.4 around (16, 17)), as Notes'. */
    CHECK(px_at(fx, APPICON_SIZE, 0.5, 0.5) == 255); /* a corner, outside the circle */
    CHECK(px_at(fx, APPICON_SIZE, 16, 5.2) == 0);    /* the circle's top */
    CHECK(px_at(fx, APPICON_SIZE, 16, 4) == 255);    /* above it: no longer nearly the whole icon */
    CHECK(px_at(fx, APPICON_SIZE, 3, 17) == 255);    /* beside it */
    CHECK(px_at(fx, APPICON_SIZE, 16, 28.8) == 0);   /* its bottom */
    CHECK(at(fx, 9.6, 16) == 0);                     /* inside the square */
    CHECK(at(fx, 8.5, 16) > 192);                    /* the outline, white */
    CHECK(at(fx, 8.5, 8.5) > 128 && at(fx, 23.5, 23.5) > 128); /* the square's corners stay in the circle */
}

static void test_bmp(void)
{
    uint8_t px[5 * 2] = {0, 10, 20, 30, 40, 50, 60, 70, 80, 90};
    size_t n = 0;
    unsigned char *b = appicon_bmp(px, 5, 2, &n);
    CHECK(b && n == 14 + 40 + 1024 + 8 * 2);
    if (!b)
        return;
    CHECK(b[0] == 'B' && b[1] == 'M' && b[28] == 8 && b[18] == 5 && b[22] == 2); /* 8 bits, 5 x 2 */
    CHECK(b[10] + 256 * b[11] == 14 + 40 + 1024);                                 /* pixels after the palette */
    CHECK(b[54 + 4 * 200] == 200 && b[54 + 4 * 200 + 2] == 200);                  /* a gray palette */
    const unsigned char *rows = b + 14 + 40 + 1024;
    CHECK(rows[0] == 50 && rows[4] == 90 && rows[5] == 0); /* bottom row first, padded to 8 */
    CHECK(rows[8] == 0 && rows[12] == 40);
    free(b);
}

static const cJSON *entry(const cJSON *root) { return cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(root, "applications"), APPICON_KEY); }

static void test_merge(void)
{
    char *out = appicon_merge(VIEW, APP, "Al-Saheefa", ICON, FOCUSED);
    CHECK(out != NULL);
    cJSON *root = cJSON_Parse(out);
    CHECK(cJSON_IsObject(root));
    const cJSON *e = entry(root);
    CHECK(e && !strcmp(cJSON_GetObjectItem(e, "path")->valuestring, APP) &&
          !strcmp(cJSON_GetObjectItem(e, "title")->valuestring, "Al-Saheefa") &&
          !strcmp(cJSON_GetObjectItem(e, "icon")->valuestring, ICON) &&
          !strcmp(cJSON_GetObjectItem(e, "focused_icon")->valuestring, FOCUSED));
    /* Before the firmware's comment; KOReader and the version kept. */
    const cJSON *apps = cJSON_GetObjectItemCaseSensitive(root, "applications");
    CHECK(apps->child && !strcmp(apps->child->string, "U_koreader") && apps->child->next == e &&
          !strcmp(e->next->string, "_comment"));
    CHECK(!strcmp(cJSON_GetObjectItem(root, "version")->valuestring, "5"));
    /* Listed in @General (not the first group), after what was there. */
    const cJSON *groups = cJSON_GetObjectItem(cJSON_GetObjectItem(root, "view"), "groups");
    const cJSON *games = cJSON_GetArrayItem(groups, 0), *general = cJSON_GetArrayItem(groups, 1);
    CHECK(cJSON_GetArraySize(cJSON_GetObjectItem(games, "apps")) == 0);
    const cJSON *list = cJSON_GetObjectItem(general, "apps");
    CHECK(cJSON_GetArraySize(list) == 3 && !strcmp(cJSON_GetArrayItem(list, 2)->valuestring, APPICON_KEY));
    CHECK(out[strlen(out) - 1] == '\n');
    cJSON_Delete(root);

    /* Again: nothing to change. Another title (the language): only it changes. */
    CHECK(appicon_merge(out, APP, "Al-Saheefa", ICON, FOCUSED) == NULL);
    char *ar = appicon_merge(out, APP, "\xD8\xA7\xD9\x84\xD8\xB5\xD8\xAD\xD9\x8A\xD9\x81\xD8\xA9", ICON, FOCUSED);
    CHECK(ar && strstr(ar, "\xD8\xA7\xD9\x84\xD8\xB5\xD8\xAD\xD9\x8A\xD9\x81\xD8\xA9"));
    root = ar ? cJSON_Parse(ar) : NULL;
    list = cJSON_GetObjectItem(cJSON_GetArrayItem(cJSON_GetObjectItem(cJSON_GetObjectItem(root, "view"), "groups"), 1),
                               "apps");
    CHECK(cJSON_GetArraySize(list) == 3); /* not listed twice */
    cJSON_Delete(root);
    free(ar);
    free(out);

    /* No @General: the first group. No groups: only the entry. */
    out = appicon_merge("{\"applications\":{},\"view\":{\"groups\":[{\"title\":\"Mine\"}]}}", APP, "A", ICON, FOCUSED);
    CHECK(out && strstr(out, "\"apps\":\t[\"" APPICON_KEY "\"]"));
    free(out);
    out = appicon_merge("{\"version\":\"5\"}", APP, "A", ICON, FOCUSED);
    CHECK(out && strstr(out, APPICON_KEY) && !strstr(out, "groups"));
    free(out);
    /* Not JSON, not an object, applications not an object: left alone. */
    CHECK(appicon_merge("{\"applications\": {", APP, "A", ICON, FOCUSED) == NULL);
    CHECK(appicon_merge("[1, 2]", APP, "A", ICON, FOCUSED) == NULL);
    CHECK(appicon_merge("{\"applications\": []}", APP, "A", ICON, FOCUSED) == NULL);
}

static void test_update(void)
{
    char dir[] = "/tmp/pbrss-icon-XXXXXX";
    if (!mkdtemp(dir))
        return;
    char view[200], icons[200], backup[250], icon[250];
    snprintf(view, sizeof(view), "%s/view.json", dir);
    snprintf(icons, sizeof(icons), "%s/icons", dir);
    snprintf(backup, sizeof(backup), "%s.before-al-saheefa", view);
    snprintf(icon, sizeof(icon), "%s/al-saheefa.bmp", icons);
    /* No view.json: nothing made. */
    CHECK(appicon_update("en", view, icons, APP) == APPICON_NO_VIEW);
    CHECK(!file_exists(view) && !file_exists(icon));
    /* Not JSON: left alone, no icons. */
    CHECK(file_write(view, "not json", 8) == 0);
    CHECK(appicon_update("en", view, icons, APP) == APPICON_BAD_VIEW);
    size_t n = 0;
    char *s = file_read(view, &n);
    CHECK(s && !strcmp(s, "not json") && !file_exists(icon));
    free(s);
    /* A real one: icons, a backup of the old file, the entry. */
    CHECK(file_write(view, VIEW, strlen(VIEW)) == 0);
    CHECK(appicon_update("ar", view, icons, APP) == APPICON_WRITTEN);
    s = file_read(icon, &n);
    CHECK(s && n == 14 + 40 + 1024 + 124 * APPICON_SIZE && s[0] == 'B');
    free(s);
    s = file_read(backup, &n);
    CHECK(s && !strcmp(s, VIEW));
    free(s);
    s = file_read(view, &n);
    CHECK(s && strstr(s, APPICON_KEY) && strstr(s, "\xD8\xA7\xD9\x84\xD8\xB5\xD8\xAD\xD9\x8A\xD9\x81\xD8\xA9") &&
          strstr(s, icon));
    free(s);
    /* Again: nothing; in English: the title changes, the first backup stays. */
    CHECK(appicon_update("ar", view, icons, APP) == APPICON_UNCHANGED);
    CHECK(appicon_update("en", view, icons, APP) == APPICON_WRITTEN);
    s = file_read(backup, &n);
    CHECK(s && !strcmp(s, VIEW));
    free(s);
    char cmd[300];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", dir);
    CHECK(system(cmd) == 0);
}

int main(void)
{
    test_draw();
    test_bmp();
    test_merge();
    test_update();
    CHECK_DONE();
}
