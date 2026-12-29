/* appicon: the app's icon (and title) on the reader's Applications screen.
 *
 * PocketBook firmware 6 builds that screen from
 * /mnt/ext1/system/config/desktop/view.json when the file exists: an entry
 * "U_<name>" in "applications" gives a user app its path, title, icon and
 * focused icon (8-bit BMP files, at most 128 px), and the key must be in the
 * "apps" of one of "view"."groups". This is not documented by PocketBook;
 * it is how KOReader's icon is installed (MobileRead wiki, "Pocketbook
 * Configuration"; guides tested on firmware 6.8 and 6.10).
 *
 * At each start the app draws its icon (the website's journal as thin line
 * art, like the reader's own icons; focused: white lines in a black circle,
 * as the reader shows a selected icon) into two BMP files, and
 * makes sure view.json has its entry. It never makes view.json, keeps one
 * copy of it from before its first change, and leaves a file that is not
 * valid JSON alone. The icon shows after the reader restarts. */
#ifndef APPICON_H
#define APPICON_H

#include <stddef.h>
#include <stdint.h>

#define APPICON_SIZE 122 /* the reader's own app icons are 122 px */
#define APPICON_KEY "U_rssreader"

/* Draws the icon into px (size x size grays, 0 black): black lines on
 * white; focused: white lines in a black circle. */
void appicon_draw(uint8_t *px, int size, int focused);

/* An uncompressed 8-bit BMP (gray palette, rows bottom-up) of px. Caller
 * frees; NULL if out of memory. */
unsigned char *appicon_bmp(const uint8_t *px, int w, int h, size_t *len);

/* The new text of view.json with the app's entry (path, title and the two
 * icons) and the key in a group ("@General", else the first), or NULL when
 * nothing changes or json isn't a JSON object. Everything else is kept.
 * Caller frees. */
char *appicon_merge(const char *json, const char *path, const char *title, const char *icon, const char *focused);

typedef enum {
    APPICON_UNCHANGED = 0, /* already there */
    APPICON_WRITTEN,       /* the icons or view.json were written */
    APPICON_NO_VIEW,       /* no view.json: nothing done */
    APPICON_BAD_VIEW,      /* view.json isn't a JSON object: left alone */
    APPICON_FAILED,        /* cannot write */
} appicon_result_t;

/* Writes the icons into icon_dir (al-saheefa.bmp, al-saheefa_f.bmp) when
 * they are missing or different, then merges view_path. The title follows
 * lang (an "ar…" language: الصحيفة). */
appicon_result_t appicon_update(const char *lang, const char *view_path, const char *icon_dir, const char *app_path);
const char *appicon_result_name(appicon_result_t r);

#endif
