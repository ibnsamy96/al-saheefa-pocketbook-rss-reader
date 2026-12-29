#include "prefs.h"

#include "cJSON.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Standard values: title body list summ meta ui  line para margin align letter word bold */
static const reading_prefs_t standard = {100, 100, 100, 100, 100, 100, 108, 100, 100, ALIGN_START, 0, 0, 0};

reading_prefs_t prefs_flags_values(int flags)
{
    reading_prefs_t r = standard;
    if (flags < 0)
        flags = 0;
    if (flags & RF_LARGE) { /* bigger text everywhere, with room for it */
        r.title = 140;
        r.body = 140;
        r.list_title = 130;
        r.summary = 130;
        r.meta = 125;
        r.ui = 120;
        r.line = 150;
        r.para = 130;
        r.margin = 110;
    }
    if (flags & RF_EASY) { /* space between lines, words and letters */
        if (!(flags & RF_LARGE))
            r.body = 104;
        r.line = 165;
        r.para = 140;
        r.margin = 160;
        r.letter = 6;
        r.word = 35;
    }
    if (flags & RF_CONTRAST) { /* bolder letters */
        r.bold = 1;
        if (r.line < 112)
            r.line = 112;
    }
    return r;
}

static theme_mode_t s_theme;
static uint32_t s_bg, s_fg; /* 0xRRGGBB */
static int s_invert_pics;
static reading_prefs_t s_reading;
static int s_flags; /* RF_* bits, or RF_CUSTOM */
static int s_zen;
static int s_code_wrap; /* long lines of code wrap in articles (else they scroll) */
static int s_tips; /* one-time tips already shown (bits) */
static notes_view_t s_notes_view;
static notes_export_prefs_t s_nexp;

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void prefs_defaults(void)
{
    s_theme = THEME_DEVICE;
    s_bg = 0xFFFFFF;
    s_fg = 0x000000;
    s_invert_pics = 0;
    s_reading = standard;
    s_flags = 0;
    s_zen = 0; /* the tips seen are kept: not a display choice */
    s_code_wrap = 0;
    s_notes_view = NOTES_BY_ARTICLE;
    s_nexp.format = NEXP_PDF;
    s_nexp.group = NGROUP_ARTICLE;
    s_nexp.newest = 1;
    s_nexp.include = NINC_NOTES | NINC_QUOTES | NINC_DATES | NINC_SOURCE;
}

static void sanitize(reading_prefs_t *r)
{
    r->title = clampi(r->title, READ_SIZE_MIN, READ_SIZE_MAX);
    r->body = clampi(r->body, READ_SIZE_MIN, READ_SIZE_MAX);
    r->list_title = clampi(r->list_title, READ_SIZE_MIN, READ_SIZE_MAX);
    r->summary = clampi(r->summary, READ_SIZE_MIN, READ_SIZE_MAX);
    r->meta = clampi(r->meta, READ_SIZE_MIN, READ_SIZE_MAX);
    r->ui = clampi(r->ui, READ_SIZE_MIN, 160);
    r->line = clampi(r->line, 100, 220);
    r->para = clampi(r->para, 0, 300);
    r->margin = clampi(r->margin, 50, 250);
    r->align = r->align == ALIGN_JUSTIFY ? ALIGN_JUSTIFY : ALIGN_START;
    r->letter = clampi(r->letter, 0, 15);
    r->word = clampi(r->word, 0, 100);
    r->bold = r->bold ? 1 : 0;
}

static int match_flags(const reading_prefs_t *r)
{
    for (int f = 0; f <= RF_ALL; f++) {
        reading_prefs_t v = prefs_flags_values(f);
        if (!memcmp(r, &v, sizeof(*r)))
            return f;
    }
    return RF_CUSTOM;
}

static int ji(const cJSON *o, const char *k, int def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? (int)v->valuedouble : def;
}

static const char *js(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

static const char *theme_names[] = {"device", "light", "dark", "custom"};

void prefs_load(const cJSON *root)
{
    prefs_defaults();
    const cJSON *t = cJSON_GetObjectItemCaseSensitive(root, "theme");
    if (cJSON_IsObject(t)) {
        const char *m = js(t, "mode");
        for (int i = 0; m && i < 4; i++)
            if (!strcmp(m, theme_names[i]))
                s_theme = (theme_mode_t)i;
        /* The colors (2.7.0); before them, only the grays. */
        int bg = clampi(ji(t, "bg", 255), 0, 255), fg = clampi(ji(t, "fg", 0), 0, 255);
        int bgc = ji(t, "bg_rgb", -1), fgc = ji(t, "fg_rgb", -1);
        uint32_t b = bgc >= 0 ? (uint32_t)bgc & 0xFFFFFF : (uint32_t)bg * 0x010101u;
        uint32_t f = fgc >= 0 ? (uint32_t)fgc & 0xFFFFFF : (uint32_t)fg * 0x010101u;
        prefs_set_custom_rgb(b, f); /* the same color twice would hide everything: kept as before */
        s_invert_pics = ji(t, "invert_pictures", 0) ? 1 : 0;
    }
    const cJSON *r = cJSON_GetObjectItemCaseSensitive(root, "reading");
    if (cJSON_IsObject(r)) {
        reading_prefs_t v = standard;
        v.title = ji(r, "title", v.title);
        v.body = ji(r, "body", v.body);
        v.list_title = ji(r, "list_title", v.list_title);
        v.summary = ji(r, "summary", v.summary);
        v.meta = ji(r, "meta", v.meta);
        v.ui = ji(r, "ui", v.ui);
        v.line = ji(r, "line", v.line);
        v.para = ji(r, "para", v.para);
        v.margin = ji(r, "margin", v.margin);
        v.align = ji(r, "align", v.align);
        v.letter = ji(r, "letter", v.letter);
        v.word = ji(r, "word", v.word);
        v.bold = ji(r, "bold", v.bold);
        sanitize(&v);
        s_reading = v;
        s_flags = match_flags(&v);
    }
    s_zen = ji(root, "zen", 0) ? 1 : 0;
    s_code_wrap = ji(root, "code_wrap", 0) ? 1 : 0;
    s_tips = ji(root, "tips", 0);
    const char *nv = js(root, "notes_view");
    s_notes_view = nv && !strcmp(nv, "all") ? NOTES_ALL : NOTES_BY_ARTICLE;
    const cJSON *ne = cJSON_GetObjectItemCaseSensitive(root, "notes_export");
    if (cJSON_IsObject(ne)) {
        notes_export_prefs_t e = s_nexp;
        e.format = ji(ne, "format", e.format);
        e.group = ji(ne, "group", e.group);
        e.newest = ji(ne, "newest", e.newest);
        e.include = ji(ne, "include", e.include);
        prefs_set_notes_export(&e);
    }
}

void prefs_save(cJSON *root)
{
    cJSON *t = cJSON_AddObjectToObject(root, "theme");
    cJSON_AddStringToObject(t, "mode", theme_names[s_theme]);
    cJSON_AddNumberToObject(t, "bg", prefs_rgb_gray(s_bg)); /* for versions before 2.7.0 */
    cJSON_AddNumberToObject(t, "fg", prefs_rgb_gray(s_fg));
    cJSON_AddNumberToObject(t, "bg_rgb", (double)s_bg);
    cJSON_AddNumberToObject(t, "fg_rgb", (double)s_fg);
    if (s_invert_pics)
        cJSON_AddNumberToObject(t, "invert_pictures", 1);
    {
        /* For information only: the values decide the modes when loading. */
        char rm[48] = "";
        static const char *const names[] = {"contrast", "easy", "large"};
        if (s_flags == RF_CUSTOM)
            snprintf(rm, sizeof(rm), "custom");
        else if (!s_flags)
            snprintf(rm, sizeof(rm), "standard");
        for (int i = 0; s_flags > 0 && i < 3; i++)
            if (s_flags & (1 << i)) {
                size_t k = strlen(rm);
                snprintf(rm + k, sizeof(rm) - k, "%s%s", k ? "+" : "", names[i]);
            }
        cJSON_AddStringToObject(root, "reading_mode", rm);
    }
    cJSON *r = cJSON_AddObjectToObject(root, "reading");
    cJSON_AddNumberToObject(r, "title", s_reading.title);
    cJSON_AddNumberToObject(r, "body", s_reading.body);
    cJSON_AddNumberToObject(r, "list_title", s_reading.list_title);
    cJSON_AddNumberToObject(r, "summary", s_reading.summary);
    cJSON_AddNumberToObject(r, "meta", s_reading.meta);
    cJSON_AddNumberToObject(r, "ui", s_reading.ui);
    cJSON_AddNumberToObject(r, "line", s_reading.line);
    cJSON_AddNumberToObject(r, "para", s_reading.para);
    cJSON_AddNumberToObject(r, "margin", s_reading.margin);
    cJSON_AddNumberToObject(r, "align", s_reading.align);
    cJSON_AddNumberToObject(r, "letter", s_reading.letter);
    cJSON_AddNumberToObject(r, "word", s_reading.word);
    cJSON_AddNumberToObject(r, "bold", s_reading.bold);
    cJSON_AddNumberToObject(root, "zen", s_zen);
    cJSON_AddNumberToObject(root, "code_wrap", s_code_wrap);
    if (s_tips)
        cJSON_AddNumberToObject(root, "tips", s_tips);
    cJSON_AddStringToObject(root, "notes_view", s_notes_view == NOTES_ALL ? "all" : "article");
    cJSON *ne = cJSON_AddObjectToObject(root, "notes_export");
    cJSON_AddNumberToObject(ne, "format", s_nexp.format);
    cJSON_AddNumberToObject(ne, "group", s_nexp.group);
    cJSON_AddNumberToObject(ne, "newest", s_nexp.newest);
    cJSON_AddNumberToObject(ne, "include", s_nexp.include);
}

theme_mode_t prefs_theme_mode(void) { return s_theme; }
void prefs_set_theme_mode(theme_mode_t m) { s_theme = m <= THEME_CUSTOM ? m : THEME_DEVICE; }
/* Soft colors, which color e-ink shows well, and the four grays of
 * earlier versions (white, light gray, dark gray, black), so settings made
 * then are still in the lists. */
const uint32_t prefs_bg_colors[PREFS_BG_COLORS] = {
    0xFFFFFF, /* white */
    0xF7F1E3, /* cream */
    0xF1E4C8, /* sepia */
    0xE2F0E4, /* mint */
    0xE1EBF5, /* light blue */
    0xF5E3E3, /* rose */
    0xECE6F4, /* lavender */
    0xCCCCCC, /* light gray */
    0x444444, /* dark gray */
    0x000000, /* black */
};
const uint32_t prefs_fg_colors[PREFS_FG_COLORS] = {
    0x000000, /* black */
    0x444444, /* dark gray */
    0x4A3524, /* brown */
    0x1F3355, /* navy */
    0x1E4630, /* dark green */
    0x5A1E2A, /* burgundy */
    0xCCCCCC, /* light gray */
    0xFFFFFF, /* white */
};

int prefs_rgb_gray(uint32_t c)
{
    int r = (int)(c >> 16 & 255), g = (int)(c >> 8 & 255), b = (int)(c & 255);
    return (r * 299 + g * 587 + b * 114 + 500) / 1000;
}

/* Relative luminance (sRGB, WCAG 2). */
static double rel_lum(uint32_t c)
{
    double v[3];
    for (int i = 0; i < 3; i++) {
        double s = (double)(c >> (16 - 8 * i) & 255) / 255.0;
        v[i] = s <= 0.03928 ? s / 12.92 : pow((s + 0.055) / 1.055, 2.4);
    }
    return 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2];
}

int prefs_rgb_readable(uint32_t bg, uint32_t fg)
{
    double a = rel_lum(bg), b = rel_lum(fg);
    double hi = a > b ? a : b, lo = a > b ? b : a;
    return (hi + 0.05) / (lo + 0.05) >= 4.5;
}

int prefs_custom_bg(void) { return prefs_rgb_gray(s_bg); }
int prefs_custom_fg(void) { return prefs_rgb_gray(s_fg); }
uint32_t prefs_custom_bg_rgb(void) { return s_bg; }
uint32_t prefs_custom_fg_rgb(void) { return s_fg; }

int prefs_set_custom_rgb(uint32_t bg, uint32_t fg)
{
    bg &= 0xFFFFFF;
    fg &= 0xFFFFFF;
    if (bg == fg)
        return -1;
    s_bg = bg;
    s_fg = fg;
    return 0;
}

int prefs_colors_readable(int bg, int fg)
{
    return prefs_rgb_readable((uint32_t)clampi(bg, 0, 255) * 0x010101u, (uint32_t)clampi(fg, 0, 255) * 0x010101u);
}

int prefs_set_custom_colors(int bg, int fg)
{
    return prefs_set_custom_rgb((uint32_t)clampi(bg, 0, 255) * 0x010101u, (uint32_t)clampi(fg, 0, 255) * 0x010101u);
}
int prefs_invert_pictures(void) { return s_invert_pics; }
void prefs_set_invert_pictures(int on) { s_invert_pics = on ? 1 : 0; }

const reading_prefs_t *prefs_reading(void) { return &s_reading; }
const reading_prefs_t *prefs_reading_defaults(void) { return &standard; }
void prefs_set_reading(const reading_prefs_t *r)
{
    reading_prefs_t v = *r;
    sanitize(&v);
    s_reading = v;
    s_flags = match_flags(&v);
}
int prefs_reading_flags(void) { return s_flags; }
void prefs_set_reading_flags(int flags)
{
    s_reading = prefs_flags_values(flags & RF_ALL);
    s_flags = flags & RF_ALL;
}

int prefs_zen(void) { return s_zen; }
void prefs_set_zen(int on) { s_zen = on ? 1 : 0; }
int prefs_code_wrap(void) { return s_code_wrap; }
void prefs_set_code_wrap(int on) { s_code_wrap = on ? 1 : 0; }
int prefs_tip_seen(int bit) { return (s_tips & bit) != 0; }
void prefs_set_tip_seen(int bit) { s_tips |= bit; }
void prefs_set_tips(int bits) { s_tips = bits; }
notes_view_t prefs_notes_view(void) { return s_notes_view; }
void prefs_set_notes_view(notes_view_t v) { s_notes_view = v == NOTES_ALL ? NOTES_ALL : NOTES_BY_ARTICLE; }
const notes_export_prefs_t *prefs_notes_export(void) { return &s_nexp; }
void prefs_set_notes_export(const notes_export_prefs_t *e)
{
    s_nexp.format = clampi(e->format, 0, NEXP_FORMATS - 1);
    s_nexp.group = clampi(e->group, 0, NGROUP_COUNT - 1);
    s_nexp.newest = e->newest ? 1 : 0;
    s_nexp.include = e->include & (NINC_NOTES | NINC_QUOTES | NINC_DATES | NINC_SOURCE);
    if (!(s_nexp.include & (NINC_NOTES | NINC_QUOTES)))
        s_nexp.include |= NINC_QUOTES; /* something to export */
}
