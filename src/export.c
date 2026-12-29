#include "export.h"
#include "export_internal.h"

#include "book.h"
#include "gfx.h"
#include "html.h"
#include "i18n.h"
#include "img.h"
#include "notes.h"
#include "prefs.h"
#include "pdf.h"
#include "platform.h"
#include "store.h"
#include "text.h"
#include "util.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

/* ------------------------------------------------------- templates, themes */


static const tpl_t TPL[EXP_TEMPLATE_COUNT] = {
    /* E-reader page: 90 x 120 mm, the shape of a 6" screen */
    {255.1, 340.2, 17, 15, 7, 9.5, 120, 1},
    /* A4 print */
    {595.3, 841.9, 64, 22, 9, 11, 135, 1},
    /* Large print: A5 with big type */
    {419.5, 595.3, 36, 24, 12, 16, 130, 1},
    /* Text only: A5, no pictures */
    {419.5, 595.3, 44, 18, 9, 11, 135, 0},
};

static const uint32_t THEMES[THEME_COUNT][5] = {
    /* background, text,  secondary, accent, highlight */
    {0xFFFFFF, 0x111111, 0x666666, 0x111111, 0xFFE680}, /* Classic */
    {0xF5ECD7, 0x433422, 0x86705A, 0x8B5A2B, 0xEBCF8E}, /* Sepia */
    {0x1B1D21, 0xE4E4E4, 0x9AA0A6, 0xE0B860, 0x5C4B1A}, /* Night */
    {0xFFFFFF, 0x1C1C1C, 0x5B6B7C, 0x1F4E8C, 0xCFE2FF}, /* Blue */
    {0xF7F1E3, 0x2B2B2B, 0x6E665A, 0x7A4E2D, 0xF0DDA0}, /* Cream */
    {0xE2F0E4, 0x1E4630, 0x4D6B57, 0x2E7D4F, 0xBFE3C6}, /* Mint */
    {0xF5E3E3, 0x5A1E2A, 0x845560, 0xA33A4F, 0xF2C4CC}, /* Rose */
    {0xECE6F4, 0x2E2346, 0x655B7A, 0x6A4C9C, 0xD8CCF0}, /* Lavender */
    {0x3A3A3A, 0xEEEEEE, 0xB0B0B0, 0x8FB8DE, 0x4E6A85}, /* Slate */
};

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void export_page_size(int tpl, double *w, double *h)
{
    tpl = clampi(tpl, 0, EXP_TEMPLATE_COUNT - 1);
    *w = TPL[tpl].w;
    *h = TPL[tpl].h;
}

uint32_t export_theme_color(int theme, int which)
{
    return THEMES[clampi(theme, 0, THEME_COUNT - 1)][clampi(which, 0, TC_HIGHLIGHT)];
}

uint8_t export_theme_gray(int theme, int which)
{
    uint32_t c = export_theme_color(theme, which);
    double l = 0.30 * ((c >> 16) & 255) + 0.59 * ((c >> 8) & 255) + 0.11 * (c & 255);
    return (uint8_t)(l + 0.5);
}

/* ------------------------------------------------------------ the document */

static void day_text(int64_t t, char *buf, size_t n);
static void quoted(const char *q, char *buf, size_t n, const char *tail);

static int U(const doc_t *d, double pt) { return (int)lround(pt * d->u); }

static void add_blk(doc_t *d, blk_t b)
{
    blk_t *n = realloc(d->blk, sizeof(blk_t) * (size_t)(d->nb + 1));
    if (!n) {
        text_layout_free(b.l);
        free(b.src);
        free(b.lang);
        return;
    }
    d->blk = n;
    d->blk[d->nb++] = b;
}

static void add_text(doc_t *d, const char *s, size_t len, double size_pt, font_style_t st, int spacing, int max_lines,
                     text_dir_t dir, text_align_t align, int color, int gap, int para_gap)
{
    if (!len)
        return;
    char *t = xstrndup(s, len);
    if (!t)
        return;
    text_layout_t *l = text_layout(t, U(d, size_pt), st, d->cw, max_lines, dir, spacing);
    free(t);
    if (!l)
        return;
    if (text_layout_lines(l) == 0) {
        text_layout_free(l);
        return;
    }
    text_layout_set_paragraph_gap(l, para_gap);
    add_blk(d, (blk_t){B_TEXT, l, align, color, 0, 0, 0, gap, 0, 0, NULL, NULL});
}

/* ---- code: a box with a "Code · Python" band, the code font, lines
 * wrapped to the box (paper can't scroll). */
static double code_pt(const doc_t *d) { return d->t->body * 0.8; }
static int code_pad(const doc_t *d) { return U(d, d->t->body * 0.7); }
static int code_band(const doc_t *d) { return U(d, d->t->meta * 1.9); }

static uint32_t mix_rgb(uint32_t a, uint32_t b, int pct)
{
    uint32_t r = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
        int ca = (int)((a >> sh) & 255), cb = (int)((b >> sh) & 255);
        r |= (uint32_t)(ca + (cb - ca) * pct / 100) << sh;
    }
    return r;
}

static void add_code(doc_t *d, const char *s, size_t len, const char *lang, size_t lang_len, int gap, int base)
{
    char *t = xstrndup(s, len), *lg = xstrndup(lang, lang_len);
    if (!t || !lg) {
        free(t);
        free(lg);
        return;
    }
    text_opts_t o = {0, 0, 0};
    int mono = text_mono_begin() == 0;
    text_layout_t *l = text_layout_ex(t, U(d, code_pt(d)), TFONT_REGULAR, d->cw - 2 * code_pad(d), 0, TDIR_LTR, 125, &o);
    if (mono)
        text_mono_end();
    if (!l || text_layout_lines(l) == 0) {
        text_layout_free(l);
        free(t);
        free(lg);
        return;
    }
    text_layout_set_paragraph_gap(l, 0);
    add_blk(d, (blk_t){B_CODE, l, TALIGN_LEFT, TC_TEXT, 0, 0, 0, gap, 1, base, t, lg});
}

static void picture_path(const article_t *a, int k, char *buf, size_t n)
{
    store_picture_path(buf, n, a->id, k);
}

static void add_picture(doc_t *d, int k, int gap)
{
    char path[1024];
    picture_path(d->a, k, path, sizeof(path));
    int w, h, c;
    if (pdf_jpeg_info(path, &w, &h, &c))
        return;
    /* Natural size at 150 dpi, fitted to the column and the page. */
    double wu = w * 72.0 / 150.0 * d->u, hu = h * 72.0 / 150.0 * d->u;
    double maxh = d->ph - 2 * d->m;
    if (wu > d->cw) {
        hu = hu * d->cw / wu;
        wu = d->cw;
    }
    if (hu > maxh) {
        wu = wu * maxh / hu;
        hu = maxh;
    }
    if (wu < 1 || hu < 1)
        return;
    add_blk(d, (blk_t){B_IMAGE, NULL, TALIGN_CENTER, 0, k, (int)wu, (int)hu, gap, 0, 0, NULL, NULL});
}

/* "Source · 5 March 2025, 14:30" with the year always shown. */
static void meta_text(const article_t *a, int rtl, char *buf, size_t n)
{
    int64_t t = a->date ? a->date : a->fetched;
    const char *src = a->source_name ? a->source_name : "";
    if (t <= 0) {
        snprintf(buf, n, "%s", src);
        return;
    }
    time_t tt = (time_t)t;
    struct tm tm;
    localtime_r(&tt, &tm);
    char date[96];
    snprintf(date, sizeof(date), i18n_rtl() ? "%d %s %d، %02d:%02d" : "%d %s %d, %02d:%02d", tm.tm_mday,
             tr_month(tm.tm_mon), tm.tm_year + 1900, tm.tm_hour, tm.tm_min);
    snprintf(buf, n, "%s%s  \xC2\xB7  %s%s\xE2\x80\xAC", src, rtl ? "\xE2\x80\x8F" : "\xE2\x80\x8E",
             i18n_rtl() ? "\xE2\x80\xAB" : "\xE2\x80\xAA", date);
}

static int cp_count(const char *s, size_t n)
{
    int c = 0;
    for (size_t i = 0; i < n; i++)
        c += ((unsigned char)s[i] & 0xC0) != 0x80;
    return c;
}

/* Marks the text block just added (if any) as the article's text from run on. */
static void mark_body(doc_t *d, int before, const char *body, const char *run)
{
    if (body && d->nb > before) {
        d->blk[d->nb - 1].body = 1;
        d->blk[d->nb - 1].base = cp_count(body, (size_t)(run - body));
    }
}

static int by_start(const void *pa, const void *pb)
{
    const mark_t *a = pa, *b = pb;
    if (a->start != b->start)
        return (a->start > b->start) - (a->start < b->start);
    return (a->end > b->end) - (a->end < b->end);
}

/* The article's highlights in text order. With the notes, those that have
 * one are numbered 1, 2… Returns how many are numbered. */
static int collect_marks(doc_t *d)
{
    int n = 0, numbered = 0;
    for (int i = 0; i < notes_count(); i++)
        n += strcmp(notes_get(i)->article_id, d->a->id) == 0;
    if (!n || !(d->marks = calloc((size_t)n, sizeof(mark_t))))
        return 0;
    for (int i = 0; i < notes_count(); i++) {
        const note_t *x = notes_get(i);
        if (strcmp(x->article_id, d->a->id) == 0 && x->end > x->start)
            d->marks[d->nmarks++] = (mark_t){x->start, x->end, x->note && *x->note ? i : -1, 0};
    }
    qsort(d->marks, (size_t)d->nmarks, sizeof(mark_t), by_start);
    if (d->highlights == PDF_HL_NOTES)
        for (int k = 0; k < d->nmarks; k++)
            if (d->marks[k].note >= 0)
                d->marks[k].num = ++numbered;
    return numbered;
}

/* The items of each side of a line, in the order they are joined; the page
 * number is drawn last, at the end. */
static const hf_item_t hf_start_items[] = {HF_BOOK, HF_TITLE, HF_APP, HF_SITE, HF_EXPORTED};
static const hf_item_t hf_end_items[] = {HF_SOURCE, HF_DATE, HF_TIME, HF_WORDS};

/* Adds part to a side's text: alone as it is, else each part kept in its
 * own direction (RLE or LRE ... PDF) and joined with a dot. */
static void hf_join(char *buf, size_t n, int *count, const char *part)
{
    if (!part || !*part)
        return;
    size_t l = strlen(buf);
    if (*count == 1 && l + 6 < n) { /* the first part, now one of several */
        memmove(buf + 3, buf, l + 1);
        memcpy(buf, text_is_rtl(buf + 3) ? "\xE2\x80\xAB" : "\xE2\x80\xAA", 3);
        strcat(buf, "\xE2\x80\xAC");
        l += 6;
    }
    if (*count == 0)
        snprintf(buf, n, "%s", part);
    else if (l < n)
        snprintf(buf + l, n - l, "  \xC2\xB7  %s%s\xE2\x80\xAC", text_is_rtl(part) ? "\xE2\x80\xAB" : "\xE2\x80\xAA",
                 part);
    (*count)++;
}

/* What the header and footer say (build: the article is known). */
static void header_footer_texts(doc_t *d, const char *title)
{
    const article_t *a = d->a;
    char parts[HF_COUNT][300];
    memset(parts, 0, sizeof(parts));
    int64_t at = a->date ? a->date : a->fetched;
    snprintf(parts[HF_TITLE], sizeof(parts[0]), "%s", title);
    snprintf(parts[HF_SOURCE], sizeof(parts[0]), "%s", a->source_name ? a->source_name : "");
    if (at > 0)
        day_text(at, parts[HF_DATE], sizeof(parts[0]));
    snprintf(parts[HF_APP], sizeof(parts[0]), "%s", tr(S_APP_NAME));
    if (a->link && *a->link && hf_place(d->hf, HF_SITE)) {
        char *h = url_host(a->link);
        snprintf(parts[HF_SITE], sizeof(parts[0]), "%s", h ? h : "");
        free(h);
    }
    day_text((int64_t)time(NULL), parts[HF_EXPORTED], sizeof(parts[0]));
    if (d->book && d->book_name)
        snprintf(parts[HF_BOOK], sizeof(parts[0]), "%s", d->book_name);
    if (hf_place(d->hf, HF_TIME) || hf_place(d->hf, HF_WORDS)) {
        int words = a->words;
        if (words < 0) {
            char *body = store_load_body(a->id);
            words = body ? count_words(body) : 0;
            free(body);
        }
        if (words > 0) {
            char m[64];
            format_minutes(reading_minutes(words), m, sizeof(m));
            snprintf(parts[HF_TIME], sizeof(parts[0]), tr(S_READ_TIME), m);
            format_words(words, parts[HF_WORDS], sizeof(parts[0]));
        }
    }
    for (int line = 0; line < 2; line++)
        for (int side = 0; side < 2; side++) {
            const hf_item_t *items = side ? hf_end_items : hf_start_items;
            int n = side ? (int)(sizeof(hf_end_items) / sizeof(hf_end_items[0]))
                         : (int)(sizeof(hf_start_items) / sizeof(hf_start_items[0]));
            char text[1200] = "";
            int count = 0;
            for (int i = 0; i < n; i++)
                if (hf_place(d->hf, items[i]) == (line ? HF_FOOT : HF_HEAD))
                    hf_join(text, sizeof(text), &count, parts[items[i]]);
            d->hfn[line][side] = count;
            if (count)
                d->hft[line][side] = xstrdup(text);
        }
}

static void doc_geometry(doc_t *d)
{
    d->pw = U(d, d->t->w);
    d->ph = U(d, d->t->h);
    d->m = U(d, d->t->margin);
    d->cw = d->pw - 2 * d->m;
}

static void build(doc_t *d)
{
    const tpl_t *t = d->t;
    const article_t *a = d->a;
    doc_geometry(d);

    const char *title = a->title && *a->title ? a->title : "";
    int rtl = text_is_rtl(*title ? title : a->source_name ? a->source_name : "");
    d->rtl = rtl;
    header_footer_texts(d, title);
    int numbered = d->highlights != PDF_HL_OFF ? collect_marks(d) : 0;
    add_text(d, title, strlen(title), t->title, TFONT_BOLD, 112, 0, TDIR_AUTO, TALIGN_START, TC_ACCENT, 0, 0);
    char meta[600];
    meta_text(a, rtl, meta, sizeof(meta));
    add_text(d, meta, strlen(meta), t->meta, TFONT_REGULAR, 100, 0, rtl ? TDIR_RTL : TDIR_LTR, TALIGN_START,
             TC_SECONDARY, U(d, t->title * 0.4), 0);
    if (a->link && *a->link)
        add_text(d, a->link, strlen(a->link), t->meta * 0.9, TFONT_REGULAR, 110, 2, TDIR_LTR,
                 rtl ? TALIGN_RIGHT : TALIGN_LEFT, TC_SECONDARY, U(d, t->meta * 0.3), 0);
    int rule = U(d, 1.2);
    add_blk(d, (blk_t){B_RULE, NULL, TALIGN_LEFT, TC_ACCENT, 0, d->cw, rule > 0 ? rule : 1, U(d, t->body * 0.9), 0, 0,
                       NULL, NULL});

    int first_gap = U(d, t->body * 1.3), img_gap = U(d, t->body * 1.1), para = U(d, t->body * 0.7);
    if (t->images && a->has_image)
        add_picture(d, -1, first_gap);

    char *body = store_load_body(a->id);
    const char *b = body ? body : tr(S_NO_TEXT);
    const char *run = b;
    int gap = first_gap;
    for (const char *p = b; *p;) {
        const char *e = strchr(p, '\n');
        const char *next = e ? e + 1 : p + strlen(p);
        if (*p == HTML_CODE_START) {
            size_t len = (size_t)(p > run ? p - run - (p[-1] == '\n') : 0);
            int before = d->nb;
            add_text(d, run, len, t->body, TFONT_REGULAR, t->spacing, 0, TDIR_AUTO, TALIGN_START, TC_TEXT, gap, para);
            mark_body(d, before, body, run);
            if (d->nb > before)
                gap = img_gap;
            const char *from = next, *q = next;
            while (*q && *q != HTML_CODE_END) {
                const char *qe = strchr(q, '\n');
                q = qe ? qe + 1 : q + strlen(q);
            }
            size_t clen = (size_t)(q > from ? q - from - (q[-1] == '\n') : 0);
            before = d->nb;
            if (clen)
                add_code(d, from, clen, p + 1, (size_t)((e ? e : next) - p - 1), gap,
                         body ? cp_count(body, (size_t)(from - body)) : 0);
            if (d->nb > before)
                gap = img_gap;
            const char *qe = *q ? strchr(q, '\n') : NULL;
            run = p = qe ? qe + 1 : q + strlen(q);
            continue;
        }
        if (*p == '\x1E') {
            size_t len = (size_t)(p > run ? p - run - (p[-1] == '\n') : 0);
            int before = d->nb;
            add_text(d, run, len, t->body, TFONT_REGULAR, t->spacing, 0, TDIR_AUTO, TALIGN_START, TC_TEXT, gap, para);
            mark_body(d, before, body, run);
            if (d->nb > before)
                gap = img_gap;
            run = next;
            if (t->images) {
                before = d->nb;
                add_picture(d, atoi(p + 1), gap);
                if (d->nb > before)
                    gap = img_gap;
            }
        }
        p = next;
    }
    int before = d->nb;
    add_text(d, run, strlen(run), t->body, TFONT_REGULAR, t->spacing, 0, TDIR_AUTO, TALIGN_START, TC_TEXT, gap, para);
    mark_body(d, before, body, run);
    free(body);

    /* The notes, numbered as in the margin. */
    if (numbered) {
        int r = U(d, 0.6) > 0 ? U(d, 0.6) : 1;
        add_blk(d, (blk_t){B_RULE, NULL, TALIGN_LEFT, TC_SECONDARY, 0, d->cw / 4, r, U(d, t->body * 2.2), 0, 0, NULL,
                           NULL});
        const char *head = tr(S_NOTES);
        add_text(d, head, strlen(head), t->meta * 1.4, TFONT_BOLD, 110, 0, rtl ? TDIR_RTL : TDIR_LTR, TALIGN_START,
                 TC_ACCENT, U(d, t->body * 1.2), 0);
        for (int k = 0; k < d->nmarks; k++) {
            if (!d->marks[k].num)
                continue;
            const note_t *x = notes_get(d->marks[k].note);
            char q[8192], line[8300];
            quoted(x->quote ? x->quote : "", q, sizeof(q), "");
            snprintf(line, sizeof(line), "%d. %s", d->marks[k].num, q);
            add_text(d, line, strlen(line), t->body * 0.92, TFONT_REGULAR, t->spacing, 0, TDIR_AUTO, TALIGN_START,
                     TC_SECONDARY, U(d, t->body * 1.1), 0);
            add_text(d, x->note, strlen(x->note), t->body, TFONT_BOLD, t->spacing, 0, TDIR_AUTO, TALIGN_START,
                     TC_ACCENT, U(d, t->body * 0.35), 0);
        }
    }

    int total = 0;
    for (int i = 0; i < d->nb; i++)
        total += d->blk[i].l ? text_layout_lines(d->blk[i].l) : 1;
    d->rows = calloc(total ? (size_t)total : 1, sizeof(row_t));
    for (int i = 0; d->rows && i < d->nb; i++) {
        int n = d->blk[i].l ? text_layout_lines(d->blk[i].l) : 1;
        for (int l = 0; l < n; l++)
            d->rows[d->nr++] = (row_t){i, l};
    }
}

static int row_height(const doc_t *d, int r, int first)
{
    const blk_t *b = &d->blk[d->rows[r].b];
    int new_block = r == 0 || d->rows[r - 1].b != d->rows[r].b;
    int gap = first || !new_block ? 0 : b->gap;
    if (b->kind == B_CODE) { /* the band on each page it is on; padding at its end */
        int last = d->rows[r].line == text_layout_lines(b->l) - 1;
        return (first || new_block ? gap + code_band(d) + code_pad(d) / 2 : 0) + text_layout_box_height(b->l) +
               (last ? code_pad(d) / 2 : 0);
    }
    if (b->kind != B_TEXT)
        return gap + b->h;
    if (first || new_block)
        return gap + text_layout_height(b->l, d->rows[r].line, 1);
    return text_layout_line_height(b->l, d->rows[r].line);
}

static void paginate(doc_t *d)
{
    int cap = 16;
    d->pfirst = malloc(sizeof(int) * (size_t)cap);
    d->npages = 0;
    if (!d->pfirst)
        return;
    const int avail = d->ph - 2 * d->m;
    int r = 0;
    do {
        if (d->npages + 2 > cap) {
            int *n = realloc(d->pfirst, sizeof(int) * (size_t)(cap * 2));
            if (!n)
                break;
            d->pfirst = n;
            cap *= 2;
        }
        int start = r, h = 0;
        while (r < d->nr) {
            int rh = row_height(d, r, r == start);
            if (h + rh > avail)
                break;
            h += rh;
            r++;
        }
        if (r == start && r < d->nr)
            r++; /* taller than a page: never loop forever */
        d->pfirst[d->npages++] = start;
    } while (r < d->nr && d->npages < 5000);
    d->pfirst[d->npages] = d->nr;
}

static void doc_free(doc_t *d)
{
    for (int i = 0; i < d->nb; i++) {
        text_layout_free(d->blk[i].l);
        free(d->blk[i].src);
        free(d->blk[i].lang);
    }
    free(d->blk);
    free(d->rows);
    free(d->pfirst);
    for (int i = 0; i < 4; i++)
        free(d->hft[i / 2][i % 2]);
    free(d->marks);
}

/* ---------------------------------------------------------------- drawing */

static void set_color(doc_t *d, int which)
{
    if (d->pdf)
        pdf_color(d->pdf, export_theme_color(d->theme, which));
}

static void rect(doc_t *d, int x, int y, int w, int h, int which)
{
    if (d->pdf) {
        set_color(d, which);
        pdf_rect(d->pdf, x / d->u, y / d->u, w / d->u, h / d->u);
    } else {
        gfx_fill(d->ox + x, d->oy + y, w, h, export_theme_gray(d->theme, which));
    }
}

static uint8_t gray_of(uint32_t c)
{
    double l = 0.30 * ((c >> 16) & 255) + 0.59 * ((c >> 8) & 255) + 0.11 * (c & 255);
    return (uint8_t)(l + 0.5);
}

int exp_U(const doc_t *d, double pt) { return U(d, pt); }

uint32_t exp_rgb(const doc_t *d, int which) { return export_theme_color(d->theme, which); }

void exp_fill(doc_t *d, int x, int y, int w, int h, uint32_t rgb)
{
    if (w <= 0 || h <= 0)
        return;
    if (d->pdf) {
        pdf_color(d->pdf, rgb);
        pdf_rect(d->pdf, x / d->u, y / d->u, w / d->u, h / d->u);
    } else {
        gfx_fill(d->ox + x, d->oy + y, w, h, gray_of(rgb));
    }
}

void exp_frame(doc_t *d, int x, int y, int w, int h, int t, uint32_t rgb)
{
    if (t < 1)
        t = 1;
    if (d->pdf) {
        pdf_color(d->pdf, rgb);
        pdf_frame(d->pdf, x / d->u, y / d->u, w / d->u, h / d->u, t / d->u);
    } else {
        gfx_frame(d->ox + x, d->oy + y, w, h, t, gray_of(rgb));
    }
}

void exp_line(doc_t *d, int x0, int y0, int x1, int y1, int t, uint32_t rgb)
{
    if (t < 1)
        t = 1;
    if (d->pdf) {
        pdf_color(d->pdf, rgb);
        pdf_line(d->pdf, x0 / d->u, y0 / d->u, x1 / d->u, y1 / d->u, t / d->u);
    } else if (y0 == y1) {
        gfx_hline(d->ox + (x0 < x1 ? x0 : x1), d->oy + y0 - t / 2, abs(x1 - x0), t, gray_of(rgb));
    } else if (x0 == x1) {
        gfx_vline(d->ox + x0 - t / 2, d->oy + (y0 < y1 ? y0 : y1), abs(y1 - y0), t, gray_of(rgb));
    } else {
        gfx_line(d->ox + x0, d->oy + y0, d->ox + x1, d->oy + y1, t, gray_of(rgb));
    }
}

void exp_poly(doc_t *d, const int *xy, int n, uint32_t rgb)
{
    if (n < 3)
        return;
    if (n > EXP_POLY_MAX)
        n = EXP_POLY_MAX;
    if (d->pdf) {
        double pts[2 * EXP_POLY_MAX];
        for (int i = 0; i < 2 * n; i++)
            pts[i] = xy[i] / d->u;
        pdf_color(d->pdf, rgb);
        pdf_polygon(d->pdf, pts, n);
        return;
    }
    /* on the screen: filled row by row (even-odd), so no seams show */
    uint8_t g = gray_of(rgb);
    int y0 = xy[1], y1 = xy[1];
    for (int i = 1; i < n; i++) {
        if (xy[2 * i + 1] < y0)
            y0 = xy[2 * i + 1];
        if (xy[2 * i + 1] > y1)
            y1 = xy[2 * i + 1];
    }
    for (int y = y0; y < y1; y++) {
        double cy = y + 0.5, xs[EXP_POLY_MAX];
        int nx = 0;
        for (int i = 0; i < n; i++) {
            int j = (i + 1) % n;
            double ay = xy[2 * i + 1], by = xy[2 * j + 1];
            if ((ay <= cy) == (by <= cy))
                continue;
            double ax = xy[2 * i], bx = xy[2 * j];
            xs[nx++] = ax + (cy - ay) * (bx - ax) / (by - ay);
        }
        for (int i = 1; i < nx; i++) /* a few crossings: insertion sort */
            for (int k = i; k > 0 && xs[k] < xs[k - 1]; k--) {
                double t = xs[k];
                xs[k] = xs[k - 1];
                xs[k - 1] = t;
            }
        for (int i = 0; i + 1 < nx; i += 2) {
            int xa = (int)lround(xs[i]), xb = (int)lround(xs[i + 1]);
            if (xb > xa)
                gfx_fill(d->ox + xa, d->oy + y, xb - xa, 1, g);
        }
    }
}

void exp_text(doc_t *d, text_layout_t *l, int x, int y, int w, text_align_t align, uint32_t rgb)
{
    if (!l)
        return;
    if (d->pdf)
        pdf_color(d->pdf, rgb);
    text_draw(l, 0, text_layout_lines(l), d->ox + x, d->oy + y, w, align, gray_of(rgb));
}

text_layout_t *exp_fit(doc_t *d, const char *s, double big, double small, font_style_t st, int w, int max_lines,
                       int brand)
{
    if (!s || !*s || w <= 0)
        return NULL;
    for (double sz = big;; sz *= 0.9) {
        int last = sz <= small;
        if (last)
            sz = small;
        int branded = brand && text_brand_begin(TBRAND_BOTH) == 0;
        /* the name's fonts are drawn as they are: no added weight */
        text_layout_t *l = text_layout(s, U(d, sz), branded ? TFONT_REGULAR : st, w, last ? max_lines : 0,
                                       TDIR_AUTO, branded ? 88 : 108);
        if (branded)
            text_brand_end();
        if (!l || last || text_layout_lines(l) <= max_lines)
            return l;
        text_layout_free(l);
    }
}

int exp_has_picture(const article_t *a)
{
    if (!a || !a->has_image)
        return 0;
    char path[1024];
    int w, h, c;
    store_picture_path(path, sizeof(path), a->id, -1);
    return pdf_jpeg_info(path, &w, &h, &c) == 0 && w > 0 && h > 0;
}

int exp_picture_fill(doc_t *d, const article_t *a, int x, int y, int w, int h)
{
    if (!a)
        return -1;
    char path[1024];
    store_picture_path(path, sizeof(path), a->id, -1);
    return exp_jpeg_fill(d, path, x, y, w, h);
}

int exp_jpeg_fill(doc_t *d, const char *path, int x, int y, int w, int h)
{
    if (!path || w <= 0 || h <= 0)
        return -1;
    if (d->pdf) {
        int iw, ih, c;
        if (pdf_jpeg_info(path, &iw, &ih, &c) || iw <= 0 || ih <= 0)
            return -1;
        double s = fmax((double)w / iw, (double)h / ih);
        double dw = iw * s, dh = ih * s;
        pdf_clip_begin(d->pdf, x / d->u, y / d->u, w / d->u, h / d->u);
        pdf_jpeg(d->pdf, path, (x + (w - dw) / 2) / d->u, (y + (h - dh) / 2) / d->u, dw / d->u, dh / d->u);
        pdf_clip_end(d->pdf);
        return 0;
    }
    gray_t g, sc;
    if (img_load_file(path, &g) != 0)
        return -1;
    int rc = -1;
    if (g.w > 0 && g.h > 0) {
        double s = fmax((double)w / g.w, (double)h / g.h);
        int dw = (int)ceil(g.w * s), dh = (int)ceil(g.h * s);
        if (img_resize(&g, dw, dh, &sc) == 0) {
            gfx_set_clip(d->ox + x, d->oy + y, w, h);
            gfx_blit(d->ox + x + (w - dw) / 2, d->oy + y + (h - dh) / 2, sc.px, sc.w, sc.h, sc.w);
            gfx_set_clip(d->ox, d->oy, d->pw, d->ph); /* back to the page */
            img_free(&sc);
            rc = 0;
        }
    }
    img_free(&g);
    return rc;
}

static void picture(doc_t *d, int k, int x, int y, int w, int h)
{
    if (d->pdf) {
        char path[1024];
        picture_path(d->a, k, path, sizeof(path));
        pdf_jpeg(d->pdf, path, x / d->u, y / d->u, w / d->u, h / d->u);
        return;
    }
    gray_t g, s;
    if ((k < 0 ? img_load_hero(d->a->id, &g) : img_load_inline(d->a->id, k, &g)) != 0)
        return;
    if (img_resize(&g, w, h, &s) == 0) {
        gfx_blit(d->ox + x, d->oy + y, s.px, s.w, s.h, s.w);
        img_free(&s);
    }
    img_free(&g);
}

static void text_line(doc_t *d, const blk_t *b, int line, int y)
{
    set_color(d, b->color);
    text_draw(b->l, line, 1, d->ox + d->m, d->oy + y, d->cw, b->align, export_theme_gray(d->theme, b->color));
}

/* One line of small text in x..x+w of the page, centred on y_mid (an
 * ellipsis when it is longer). */
static void small_text(doc_t *d, const char *s, double size_pt, font_style_t st, text_dir_t dir, int x, int y_mid,
                       int w, text_align_t align, int color)
{
    text_layout_t *l = text_layout(s, U(d, size_pt), st, w, 1, dir, 100);
    if (!l)
        return;
    int lh = text_layout_height(l, 0, 1);
    set_color(d, color);
    text_draw(l, 0, 1, d->ox + x, d->oy + y_mid - lh / 2, w, align, export_theme_gray(d->theme, color));
    text_layout_free(l);
}

/* A header or footer line: start at the article's start side and end at
 * the other, or the one there is in the middle. */
static void side_texts(doc_t *d, const char *start, text_dir_t sdir, const char *end, text_dir_t edir, int y_mid)
{
    const double size = d->t->meta * 0.9;
    if (start && end) {
        int gap = U(d, size * 2), ew = text_width(end, U(d, size), TFONT_REGULAR) + U(d, 1);
        if (ew > d->cw * 45 / 100)
            ew = d->cw * 45 / 100;
        int sw = d->cw - ew - gap;
        small_text(d, start, size, TFONT_REGULAR, sdir, d->rtl ? d->m + d->cw - sw : d->m, y_mid, sw,
                   d->rtl ? TALIGN_RIGHT : TALIGN_LEFT, TC_SECONDARY);
        small_text(d, end, size, TFONT_REGULAR, edir, d->rtl ? d->m : d->m + d->cw - ew, y_mid, ew,
                   d->rtl ? TALIGN_LEFT : TALIGN_RIGHT, TC_SECONDARY);
    } else if (start || end) {
        small_text(d, start ? start : end, size, TFONT_REGULAR, start ? sdir : edir, d->m, y_mid, d->cw,
                   TALIGN_CENTER, TC_SECONDARY);
    }
}

/* One line of the header (0) or footer (1), centred on y_mid; a rule
 * between it and the text when asked. */
static void hf_line(doc_t *d, int line, int pg, int y_mid)
{
    char num[32] = "";
    if (hf_place(d->hf, HF_PAGE) == (line ? HF_FOOT : HF_HEAD)) {
        if (d->book)
            snprintf(num, sizeof(num), "%d", d->page_base + pg + 1);
        else if (d->npages > 1)
            snprintf(num, sizeof(num), "%d / %d", pg + 1, d->npages);
    }
    const char *start = d->hft[line][0];
    char end[1300];
    int en = d->hfn[line][1];
    snprintf(end, sizeof(end), "%s", d->hft[line][1] ? d->hft[line][1] : "");
    if (num[0]) {
        size_t l = strlen(end);
        if (l && l < sizeof(end))
            snprintf(end + l, sizeof(end) - l, "  \xC2\xB7  \xE2\x80\xAA%s\xE2\x80\xAC", num);
        else
            snprintf(end, sizeof(end), "%s", num);
        en++;
    }
    if (!start && !end[0])
        return;
    text_dir_t ldir = (line ? i18n_rtl() : d->rtl) ? TDIR_RTL : TDIR_LTR;
    side_texts(d, start, d->hfn[line][0] > 1 ? ldir : TDIR_AUTO, end[0] ? end : NULL, en > 1 ? ldir : TDIR_AUTO,
               y_mid);
    if (d->hf & HF_RULES) {
        const double size = d->t->meta * 0.9;
        int t = U(d, 0.5) > 0 ? U(d, 0.5) : 1, off = U(d, size * 0.95);
        rect(d, d->m, line ? y_mid - off - t : y_mid + off, d->cw, t, TC_SECONDARY);
    }
}

/* The header (not on an article's first page, where its title is, unless
 * asked) and the footer, centred in the top and bottom margins. */
static void header_footer(doc_t *d, int pg)
{
    if (pg > 0 || (d->hf & HF_FIRST_PAGE))
        hf_line(d, 0, pg, d->m / 2);
    hf_line(d, 1, pg, d->ph - d->m / 2);
}

/* The highlights on one line of the article's text, as bands under it (the
 * line's box is top..top+bh), and the numbers of the notes that end on it in
 * the margin at the line's end. */
static void line_marks(doc_t *d, const blk_t *b, int line, int top, int bh)
{
    const int lx = b->kind == B_CODE ? d->m + code_pad(d) : d->m;
    const int lw = b->kind == B_CODE ? d->cw - 2 * code_pad(d) : d->cw;
    int ls = text_layout_line_start(b->l, line), le = text_layout_line_end(b->l, line);
    char nums[64] = "";
    size_t nl = 0;
    for (int i = 0; i < d->nmarks; i++) {
        const mark_t *m = &d->marks[i];
        int c0 = m->start - b->base, c1 = m->end - b->base;
        if (c1 <= ls || c0 >= le + 1)
            continue;
        int spans[16];
        int n = text_layout_range_rects(b->l, line, c0, c1, lw, b->align, spans, 8);
        for (int k = 0; k < n; k++)
            if (spans[2 * k + 1] > spans[2 * k])
                rect(d, lx + spans[2 * k], top, spans[2 * k + 1] - spans[2 * k], bh, TC_HIGHLIGHT);
        if (m->num && c1 <= le + 1 && nl + 8 < sizeof(nums))
            nl += (size_t)snprintf(nums + nl, sizeof(nums) - nl, "%s%d", nl ? "," : "", m->num);
    }
    int gap = U(d, 2), w = d->m - 2 * gap;
    if (nl && w > 0) {
        int rtl = b->kind == B_CODE ? d->rtl : text_layout_line_rtl(b->l, line);
        small_text(d, nums, d->t->meta * 0.8, TFONT_BOLD, TDIR_LTR, rtl ? gap : d->m + d->cw + gap, top + bh / 2, w,
                   rtl ? TALIGN_RIGHT : TALIGN_LEFT, TC_ACCENT);
    }
}

/* 1 if line i of a code block is the rest of a wrapped line. */
static int code_continues(const blk_t *b, int i)
{
    if (i <= 0)
        return 0;
    int pos = text_layout_line_start(b->l, i), cp = 0;
    const unsigned char *p = (const unsigned char *)b->src, *prev = NULL;
    for (; *p && cp < pos; p++)
        if ((*p & 0xC0) != 0x80) {
            prev = p;
            cp++;
        }
    while (prev && prev > (const unsigned char *)b->src && *prev == ' ')
        prev--;
    return prev && *prev != '\n';
}

/* One row of a code block: its slice of the box (with the band when the box
 * starts, or goes on at the top of a page), then the line. */
static void code_row(doc_t *d, const blk_t *b, int line, int top_of_page, int y, int rh)
{
    uint32_t bg = exp_rgb(d, TC_BACKGROUND), sec = exp_rgb(d, TC_SECONDARY);
    uint32_t fill = mix_rgb(bg, sec, 12), edge = mix_rgb(bg, sec, 45);
    int t = U(d, 0.8) > 0 ? U(d, 0.8) : 1, lh = text_layout_box_height(b->l);
    int last = line == text_layout_lines(b->l) - 1;
    int head = line == 0 || top_of_page;
    int box_top = y + rh - lh - (last ? code_pad(d) / 2 : 0) - (head ? code_band(d) + code_pad(d) / 2 : 0);
    exp_fill(d, d->m, box_top, d->cw, y + rh - box_top, fill);
    exp_fill(d, d->m, box_top, t, y + rh - box_top, edge);
    exp_fill(d, d->m + d->cw - t, box_top, t, y + rh - box_top, edge);
    if (head) {
        exp_fill(d, d->m, box_top, d->cw, t, edge);
        exp_fill(d, d->m, box_top + code_band(d), d->cw, t, edge);
        char lab[96];
        const char *lname = b->lang && *b->lang ? html_code_lang_name(b->lang) : "";
        if (*lname)
            snprintf(lab, sizeof(lab), tr(S_CODE_LANG), lname);
        else
            snprintf(lab, sizeof(lab), "%s", tr(S_CODE));
        small_text(d, lab, d->t->meta * 0.9, TFONT_BOLD, d->rtl ? TDIR_RTL : TDIR_LTR, d->m + code_pad(d),
                   box_top + code_band(d) / 2, d->cw - 2 * code_pad(d), d->rtl ? TALIGN_RIGHT : TALIGN_LEFT,
                   TC_SECONDARY);
    }
    if (last)
        exp_fill(d, d->m, y + rh - t, d->cw, t, edge);
    int ly = y + rh - lh - (last ? code_pad(d) / 2 : 0);
    if (b->body && d->nmarks)
        line_marks(d, b, line, ly, lh);
    if (code_continues(b, line)) { /* the rest of a wrapped line: a short dash in the padding */
        int ms = code_pad(d) / 2;
        exp_fill(d, d->m + (code_pad(d) - ms) / 2, ly + lh / 2, ms, t, edge);
    }
    set_color(d, TC_TEXT);
    int mono = text_mono_begin() == 0; /* the line metrics of the code font */
    text_draw(b->l, line, 1, d->ox + d->m + code_pad(d), d->oy + ly, d->cw - 2 * code_pad(d), TALIGN_LEFT,
              export_theme_gray(d->theme, TC_TEXT));
    if (mono)
        text_mono_end();
}

static void draw_page(doc_t *d, int pg)
{
    rect(d, 0, 0, d->pw, d->ph, TC_BACKGROUND);
    int y = d->m;
    for (int r = d->pfirst[pg]; r < d->pfirst[pg + 1]; r++) {
        int rh = row_height(d, r, r == d->pfirst[pg]);
        const blk_t *b = &d->blk[d->rows[r].b];
        if (b->kind == B_CODE) {
            code_row(d, b, d->rows[r].line, r == d->pfirst[pg], y, rh);
        } else if (b->kind == B_TEXT) {
            int line = d->rows[r].line;
            if (b->body && d->nmarks) {
                int bh = text_layout_box_height(b->l);
                line_marks(d, b, line, y + rh - bh, bh);
            }
            text_line(d, b, line, y + rh - text_layout_height(b->l, line, 1));
        } else if (b->kind == B_IMAGE) {
            picture(d, b->img, d->m + (d->cw - b->w) / 2, y + rh - b->h, b->w, b->h);
        } else {
            rect(d, d->m, y + rh - b->h, b->w, b->h, b->color);
        }
        y += rh;
    }
    header_footer(d, pg);
}

/* ------------------------------------------------------------ PDF text sink */

static void sink_line(void *ud, const uint32_t *text, int n, int rtl, int begin)
{
    (void)rtl;
    doc_t *d = ud;
    if (begin)
        pdf_line_begin(d->pdf, text, n);
    else
        pdf_line_end(d->pdf);
}

static void sink_glyph(void *ud, int face, uint32_t gid, int x, int y, int size, const uint32_t *chars, int nchars)
{
    doc_t *d = ud;
    if (face < 0 || face >= TEXT_MAX_FACES)
        return;
    if (!(d->faces_done & (1u << face))) {
        d->faces_done |= 1u << face;
        pdf_font_t f;
        memset(&f, 0, sizeof(f));
        f.data = text_face_data(face, &f.len, &f.synth_bold);
        if (!f.data || text_face_metrics(face, &f.upem, &f.ascender, &f.descender, f.bbox))
            return;
        f.bold_strength = text_synth_bold_strength();
        pdf_font(d->pdf, face, &f);
    }
    pdf_glyph(d->pdf, face, gid, text_glyph_advance(face, gid), x / 64.0 / d->u, y / 64.0 / d->u, size / d->u, chars,
              nchars);
}

/* ------------------------------------------------------------------ fonts */

#define MAX_FONT_BYTES (8L * 1024 * 1024)

static int usable_file(const char *path)
{
    struct stat st;
    return path && stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= MAX_FONT_BYTES;
}

/* Switches the text engine to the PDF font. Returns 0, or 1 if Automatic
 * font is used instead of the chosen one. */
static int fonts_begin(export_font_t f)
{
    if (!f.regular || !*f.regular) {
        text_temp_font_begin(NULL, NULL);
        return 0;
    }
    if (usable_file(f.regular) &&
        text_temp_font_begin(f.regular, f.bold && usable_file(f.bold) ? f.bold : NULL) == 0)
        return 0;
    text_temp_font_begin(NULL, NULL);
    return 1;
}

/* ------------------------------------------------------------------ public */

export_opts_t export_saved_opts(void)
{
    export_opts_t o = {store_pdf_template(),
                       store_pdf_theme(),
                       {store_pdf_font_regular(), store_pdf_font_bold()},
                       store_pdf_hf(),
                       store_pdf_highlights()};
    return o;
}

static void doc_init(doc_t *d, const export_opts_t *o, const article_t *a)
{
    memset(d, 0, sizeof(*d));
    d->t = &TPL[clampi(o->tpl, 0, EXP_TEMPLATE_COUNT - 1)];
    d->theme = clampi(o->theme, 0, THEME_COUNT - 1);
    d->a = a;
    d->hf = o->hf;
    d->highlights = o->highlights;
}

int export_preview(int article_index, const export_opts_t *o, int page, int x, int y, int w, int h)
{
    const article_t *a = store_article(article_index);
    if (!a)
        return -1;
    doc_t d;
    doc_init(&d, o, a);
    double su = w / d.t->w, sv = h / d.t->h;
    d.u = su < sv ? su : sv;
    fonts_begin(o->font);
    build(&d);
    paginate(&d);
    d.ox = x + (w - d.pw) / 2;
    d.oy = y + (h - d.ph) / 2;
    gfx_set_clip(d.ox, d.oy, d.pw, d.ph);
    if (d.npages > 0)
        draw_page(&d, clampi(page, 0, d.npages - 1));
    gfx_reset_clip();
    gfx_frame(d.ox - 2, d.oy - 2, d.pw + 4, d.ph + 4, 2, GFX_BLACK);
    int pages = d.npages;
    doc_free(&d);
    text_preview_end();
    return pages;
}

void export_file_name(const char *title, int64_t t, char *buf, size_t n)
{
    char date[16] = "";
    if (t > 0) {
        time_t tt = (time_t)t;
        struct tm tm;
        localtime_r(&tt, &tm);
        strftime(date, sizeof(date), "%Y-%m-%d", &tm);
    }
    char clean[256];
    size_t k = 0;
    for (const unsigned char *s = (const unsigned char *)(title ? title : ""); *s && k + 1 < sizeof(clean); s++) {
        unsigned char c = *s;
        if (c < 0x20 || c == 0x7F || strchr("/\\:*?\"<>|", c))
            c = ' ';
        if (c == ' ' && (k == 0 || clean[k - 1] == ' '))
            continue;
        clean[k++] = (char)c;
    }
    clean[k] = 0;
    utf8_truncate(clean, 80);
    k = strlen(clean);
    while (k > 0 && (clean[k - 1] == ' ' || clean[k - 1] == '.'))
        clean[--k] = 0;
    if (!clean[0])
        snprintf(clean, sizeof(clean), "Article");
    if (date[0])
        snprintf(buf, n, "%s %s", date, clean);
    else
        snprintf(buf, n, "%s", clean);
}

int export_pdf(int article_index, const export_opts_t *o, char *out, size_t n)
{
    const article_t *a = store_article(article_index);
    if (!a || n == 0)
        return -1;
    out[0] = 0;
    char dir[1024], name[300], path[1400];
    snprintf(dir, sizeof(dir), "%s/Articles", platform_storage_root());
    if (mkdir_p(dir))
        return -1;
    export_file_name(a->title, a->date ? a->date : a->fetched, name, sizeof(name));
    snprintf(path, sizeof(path), "%s/%s.pdf", dir, name);
    for (int i = 2; file_exists(path) && i < 1000; i++)
        snprintf(path, sizeof(path), "%s/%s (%d).pdf", dir, name, i);

    doc_t d;
    doc_init(&d, o, a);
    d.u = 20; /* 1/20 pt: unhinted layout, exact widths */
    d.pdf = pdf_new();
    if (!d.pdf)
        return -1;
    int fallback = fonts_begin(o->font);
    build(&d);
    paginate(&d);
    text_sink_t sink = {&d, sink_line, sink_glyph};
    text_set_sink(&sink);
    for (int pg = 0; pg < d.npages; pg++) {
        pdf_page_begin(d.pdf, d.t->w, d.t->h);
        draw_page(&d, pg);
        pdf_page_end(d.pdf);
    }
    text_set_sink(NULL);
    int rc = pdf_save(d.pdf, path, a->title ? a->title : "");
    pdf_free(d.pdf);
    doc_free(&d);
    text_preview_end(); /* the font files stay loaded until the PDF is written */
    if (rc)
        return -1;
    snprintf(out, n, "%s", path);
    return fallback;
}

/* ------------------------------------------------------------------ books */

/* The contents: a heading, then one entry per article (its title, its
 * source and date, the page it starts on), never split across pages; with
 * chapters, each group's name before its articles. */
typedef struct {
    text_layout_t *title, *meta;
    int h;    /* with the space after it */
    int page; /* the article's (or chapter's) first page, from 0; -1: missing */
    int head; /* a group's name */
} toc_entry_t;

/* 1 when the book's groups show (chapter pages or headings). */
static int book_grouped(const export_book_t *b)
{
    return b->ngroups > 0 && b->group_start && b->group_name && b->chapters != BC_NONE;
}

/* The group starting at article k, or -1. */
static int group_at(const export_book_t *b, int k)
{
    if (!book_grouped(b))
        return -1;
    for (int g = 0; g < b->ngroups; g++)
        if (b->group_start[g] == k)
            return g;
    return -1;
}

typedef struct {
    toc_entry_t *e;
    int n;
    text_layout_t *head;
    int head_h, numw, rtl;
    int *first; /* first entry of each page; first[npages] = n */
    int npages;
} toc_t;

static int layout_h(text_layout_t *l) { return l ? text_layout_height(l, 0, text_layout_lines(l)) : 0; }

static void toc_build(doc_t *d, toc_t *c, const export_book_t *b)
{
    const tpl_t *t = d->t;
    memset(c, 0, sizeof(*c));
    c->rtl = i18n_rtl();
    text_dir_t dir = c->rtl ? TDIR_RTL : TDIR_LTR;
    c->head = text_layout(tr(S_CONTENTS), U(d, t->title), TFONT_BOLD, d->cw, 1, dir, 110);
    c->head_h = layout_h(c->head) + U(d, t->body * 0.8) + U(d, 1.2) + U(d, t->body * 1.4);
    c->numw = text_width("0000", U(d, t->body), TFONT_BOLD);
    int tw = d->cw - c->numw - U(d, t->body);
    int total = b->n + (book_grouped(b) ? b->ngroups : 0);
    c->e = calloc((size_t)total, sizeof(toc_entry_t));
    c->first = malloc(sizeof(int) * (size_t)(total + 2));
    if (!c->e || !c->first) {
        c->npages = 1;
        return;
    }
    c->n = total;
    for (int k = 0, i = 0; k < b->n; k++, i++) {
        int g = group_at(b, k);
        if (g >= 0) {
            toc_entry_t *h = &c->e[i++];
            h->page = -1;
            h->head = 1;
            h->title = text_layout(b->group_name[g], U(d, t->body * 1.3), TFONT_BOLD, tw, 2, TDIR_AUTO, 112);
            h->h = (i > 1 ? U(d, t->body * 0.8) : 0) + layout_h(h->title) + U(d, t->body * 0.4) + U(d, 0.8) +
                   U(d, t->body * 0.9);
        }
        toc_entry_t *e = &c->e[i];
        e->page = -1;
        const article_t *a = store_article(b->articles[k]);
        if (!a)
            continue;
        const char *title = a->title && *a->title ? a->title : a->source_name ? a->source_name : "";
        e->title = text_layout(title, U(d, t->body * 1.05), TFONT_BOLD, tw, 3, TDIR_AUTO, 112);
        char day[96] = "", meta[700];
        int64_t at = a->date ? a->date : a->fetched;
        if (at > 0)
            day_text(at, day, sizeof(day));
        const char *src = a->source_name ? a->source_name : "";
        if (*src && *day)
            snprintf(meta, sizeof(meta), "%s%s  \xC2\xB7  %s%s\xE2\x80\xAC", src,
                     text_is_rtl(src) ? "\xE2\x80\x8F" : "\xE2\x80\x8E", c->rtl ? "\xE2\x80\xAB" : "\xE2\x80\xAA",
                     day);
        else
            snprintf(meta, sizeof(meta), "%s", *src ? src : day);
        e->meta = meta[0] ? text_layout(meta, U(d, t->meta), TFONT_REGULAR, tw, 1, TDIR_AUTO, 100) : NULL;
        e->h = layout_h(e->title) + U(d, t->meta * 0.3) + layout_h(e->meta) + U(d, t->body * 1.1);
    }
    int avail = d->ph - 2 * d->m, pg = 0, h = c->head_h;
    c->first[0] = 0;
    for (int k = 0; k < c->n; k++) {
        if (h > (pg ? 0 : c->head_h) && h + c->e[k].h > avail) {
            c->first[++pg] = k;
            h = 0;
        }
        h += c->e[k].h;
    }
    c->npages = pg + 1;
    c->first[c->npages] = c->n;
}

/* The entry of article k, and of the group starting at it. */
static toc_entry_t *toc_article(toc_t *c, const export_book_t *b, int k)
{
    int i = k;
    for (int g = 0; book_grouped(b) && g < b->ngroups; g++)
        if (b->group_start[g] <= k)
            i++;
    return i < c->n ? &c->e[i] : NULL;
}

static toc_entry_t *toc_group(toc_t *c, const export_book_t *b, int k)
{
    toc_entry_t *e = toc_article(c, b, k);
    return e && group_at(b, k) >= 0 ? e - 1 : NULL;
}

static void toc_free(toc_t *c)
{
    for (int k = 0; k < c->n; k++) {
        text_layout_free(c->e[k].title);
        text_layout_free(c->e[k].meta);
    }
    free(c->e);
    free(c->first);
    text_layout_free(c->head);
}

static void toc_draw(doc_t *d, toc_t *c, int pg)
{
    const tpl_t *t = d->t;
    rect(d, 0, 0, d->pw, d->ph, TC_BACKGROUND);
    if (!c->first || pg >= c->npages)
        return;
    text_align_t start = c->rtl ? TALIGN_RIGHT : TALIGN_LEFT, end = c->rtl ? TALIGN_LEFT : TALIGN_RIGHT;
    int y = d->m;
    if (pg == 0 && c->head) {
        exp_text(d, c->head, d->m, y, d->cw, start, exp_rgb(d, TC_ACCENT));
        y += layout_h(c->head) + U(d, t->body * 0.8);
        int rule = U(d, 1.2) > 0 ? U(d, 1.2) : 1;
        exp_fill(d, d->m, y, d->cw, rule, exp_rgb(d, TC_ACCENT));
        y += U(d, 1.2) + U(d, t->body * 1.4);
    }
    int tw = d->cw - c->numw - U(d, t->body);
    int tx = c->rtl ? d->m + d->cw - tw : d->m, nx = c->rtl ? d->m : d->m + d->cw - c->numw;
    for (int k = c->first[pg]; k < c->first[pg + 1]; k++) {
        toc_entry_t *e = &c->e[k];
        if (!e->title)
            continue;
        int top = y;
        if (e->head) { /* a group's name, a thin rule under it */
            if (k > c->first[pg])
                y += U(d, t->body * 0.8);
            int hy = y;
            exp_text(d, e->title, d->m, y, d->cw, start, exp_rgb(d, TC_ACCENT));
            y += layout_h(e->title) + U(d, t->body * 0.4);
            exp_fill(d, d->m, y, d->cw, U(d, 0.8) > 0 ? U(d, 0.8) : 1, exp_rgb(d, TC_ACCENT));
            if (d->pdf && e->page >= 0)
                pdf_link(d->pdf, d->m / d->u, hy / d->u, d->cw / d->u, (y - hy) / d->u, e->page);
            y = top + e->h;
            continue;
        }
        exp_text(d, e->title, tx, y, tw, start, exp_rgb(d, TC_TEXT));
        if (e->page >= 0) {
            char num[16];
            snprintf(num, sizeof(num), "%d", e->page + 1);
            text_layout_t *nl = text_layout(num, U(d, t->body * 1.05), TFONT_BOLD, c->numw, 1, TDIR_LTR, 112);
            exp_text(d, nl, nx, y, c->numw, end, exp_rgb(d, TC_ACCENT));
            text_layout_free(nl);
        }
        y += layout_h(e->title) + U(d, t->meta * 0.3);
        if (e->meta) {
            exp_text(d, e->meta, tx, y, tw, start, exp_rgb(d, TC_SECONDARY));
            y += layout_h(e->meta);
        }
        if (d->pdf && e->page >= 0)
            pdf_link(d->pdf, d->m / d->u, top / d->u, d->cw / d->u, (y - top) / d->u, e->page);
        y = top + e->h;
    }
}

/* A chapter's page: its number small, its name large under an accent rule,
 * and how many articles it has. */
static void chapter_page(doc_t *d, const char *name, int num, int count)
{
    const tpl_t *t = d->t;
    rect(d, 0, 0, d->pw, d->ph, TC_BACKGROUND);
    int rtl = i18n_rtl();
    text_align_t start = text_is_rtl(name) ? TALIGN_RIGHT : TALIGN_LEFT;
    char label[64], n[64];
    snprintf(label, sizeof(label), tr(S_BOOK_CHAPTER_N), num);
    tr_articles(count, n, sizeof(n));
    int y = d->ph * 36 / 100;
    text_layout_t *l = text_layout(label, U(d, t->meta * 1.1), TFONT_BOLD, d->cw, 1, rtl ? TDIR_RTL : TDIR_LTR, 110);
    if (l) {
        exp_text(d, l, d->m, y, d->cw, start, exp_rgb(d, TC_SECONDARY));
        y += layout_h(l) + U(d, t->body * 0.6);
        text_layout_free(l);
    }
    int rw = d->cw / 5, rule = U(d, 2.4);
    exp_fill(d, start == TALIGN_RIGHT ? d->m + d->cw - rw : d->m, y, rw, rule, exp_rgb(d, TC_ACCENT));
    y += rule + U(d, t->body * 1.1);
    l = exp_fit(d, name, t->w * 0.085, t->w * 0.05, TFONT_BOLD, d->cw, 4, 0);
    if (l) {
        exp_text(d, l, d->m, y, d->cw, start, exp_rgb(d, TC_TEXT));
        y += layout_h(l) + U(d, t->body * 0.8);
        text_layout_free(l);
    }
    l = text_layout(n, U(d, t->meta * 1.1), TFONT_REGULAR, d->cw, 1, rtl ? TDIR_RTL : TDIR_LTR, 110);
    if (l) {
        exp_text(d, l, d->m, y, d->cw, start, exp_rgb(d, TC_SECONDARY));
        text_layout_free(l);
    }
}

int export_book_has_picture(const export_book_t *b)
{
    if (b && b->pic_mode == BOOK_PIC_FILE && b->pic_path && file_exists(b->pic_path))
        return 1;
    if (b && b->pic_mode == BOOK_PIC_NONE)
        return 0;
    for (int k = 0; b && k < b->n; k++)
        if (exp_has_picture(store_article(b->articles[k])))
            return 1;
    return 0;
}

static void cover_card(const export_book_t *b, const export_opts_t *o, int cover, int x, int y, int w, int h)
{
    doc_t d;
    doc_init(&d, o, NULL);
    double su = w / d.t->w, sv = h / d.t->h;
    d.u = su < sv ? su : sv;
    doc_geometry(&d);
    d.ox = x + (w - d.pw) / 2;
    d.oy = y + (h - d.ph) / 2;
    export_book_t one = *b;
    one.cover = cover;
    gfx_set_clip(d.ox, d.oy, d.pw, d.ph);
    exp_draw_cover(&d, &one);
    gfx_reset_clip();
    gfx_frame(d.ox - 1, d.oy - 1, d.pw + 2, d.ph + 2, 1, GFX_DARK);
    doc_free(&d);
}

void export_cover_previews(const export_book_t *b, const export_opts_t *o, const int *xs, const int *ys, int w,
                           int h)
{
    fonts_begin(o->font);
    for (int i = 0; i < COVER_COUNT; i++)
        cover_card(b, o, i, xs[i], ys[i], w, h);
    text_preview_end();
}

void export_cover_preview(const export_book_t *b, const export_opts_t *o, int x, int y, int w, int h)
{
    fonts_begin(o->font);
    cover_card(b, o, b->cover, x, y, w, h);
    text_preview_end();
}

/* ---- the book's preview */

typedef struct {
    int kind, k, pg; /* BP_*, the article (or chapter's first), the page in it */
} bp_page_t;

struct book_preview {
    export_book_t b;
    export_opts_t o;
    int w, h;
    doc_t base;
    toc_t toc;
    doc_t *docs; /* one per article; npages 0 when it is gone */
    bp_page_t *pages;
    int npages;
};

book_preview_t *export_book_preview_new(const export_book_t *b, const export_opts_t *o, int w, int h,
                                        export_progress_t progress, void *ud)
{
    if (!b || !b->articles || b->n <= 0 || w <= 0 || h <= 0)
        return NULL;
    book_preview_t *p = calloc(1, sizeof(*p));
    if (!p)
        return NULL;
    p->b = *b;
    p->o = *o;
    p->w = w;
    p->h = h;
    p->docs = calloc((size_t)b->n, sizeof(doc_t));
    if (!p->docs) {
        free(p);
        return NULL;
    }
    fonts_begin(o->font);
    doc_init(&p->base, o, NULL);
    double su = w / p->base.t->w, sv = h / p->base.t->h;
    p->base.u = su < sv ? su : sv;
    doc_geometry(&p->base);
    toc_build(&p->base, &p->toc, b);
    int cap = 1 + p->toc.npages + b->n + (book_grouped(b) ? b->ngroups : 0);
    int at = 1 + p->toc.npages; /* the cover, the contents */
    for (int k = 0; k < b->n; k++) {
        if (progress) {
            text_temp_font_pause(1);
            progress(k, b->n, ud);
            text_temp_font_pause(0);
        }
        int g = group_at(b, k);
        if (g >= 0) {
            toc_entry_t *e = toc_group(&p->toc, b, k);
            if (e)
                e->page = at;
            if (b->chapters == BC_PAGES)
                at++;
        }
        const article_t *a = store_article(b->articles[k]);
        if (!a)
            continue;
        doc_t *d = &p->docs[k];
        doc_init(d, o, a);
        d->u = p->base.u;
        d->book = 1;
        d->book_name = b->name;
        d->page_base = at;
        build(d);
        paginate(d);
        toc_entry_t *e = toc_article(&p->toc, b, k);
        if (e)
            e->page = at;
        at += d->npages;
        cap += d->npages;
    }
    p->pages = malloc(sizeof(bp_page_t) * (size_t)cap);
    if (p->pages) {
        int n = 0;
        p->pages[n++] = (bp_page_t){BP_COVER, 0, 0};
        for (int i = 0; i < p->toc.npages; i++)
            p->pages[n++] = (bp_page_t){BP_CONTENTS, 0, i};
        for (int k = 0; k < b->n; k++) {
            if (group_at(b, k) >= 0 && b->chapters == BC_PAGES)
                p->pages[n++] = (bp_page_t){BP_CHAPTER, k, 0};
            for (int i = 0; i < p->docs[k].npages; i++)
                p->pages[n++] = (bp_page_t){BP_ARTICLE, k, i};
        }
        p->npages = n;
    }
    text_temp_font_pause(1); /* the app's own text uses its font until drawing */
    return p;
}

int export_book_preview_pages(const book_preview_t *p) { return p ? p->npages : 0; }

int export_book_preview_kind(const book_preview_t *p, int page, int *k)
{
    if (!p || page < 0 || page >= p->npages)
        return -1;
    if (k)
        *k = p->pages[page].k;
    return p->pages[page].kind;
}

void export_book_preview_draw(book_preview_t *p, int page, int x, int y)
{
    if (!p || p->npages == 0)
        return;
    page = clampi(page, 0, p->npages - 1);
    const bp_page_t *pg = &p->pages[page];
    text_temp_font_pause(0);
    doc_t *d = pg->kind == BP_ARTICLE ? &p->docs[pg->k] : &p->base;
    d->ox = x + (p->w - p->base.pw) / 2;
    d->oy = y + (p->h - p->base.ph) / 2;
    gfx_set_clip(d->ox, d->oy, d->pw, d->ph);
    if (pg->kind == BP_COVER) {
        exp_draw_cover(d, &p->b);
    } else if (pg->kind == BP_CONTENTS) {
        toc_draw(d, &p->toc, pg->pg);
    } else if (pg->kind == BP_CHAPTER) {
        int g = group_at(&p->b, pg->k);
        int end = g + 1 < p->b.ngroups ? p->b.group_start[g + 1] : p->b.n;
        chapter_page(d, g >= 0 ? p->b.group_name[g] : "", g + 1, end - pg->k);
    } else {
        draw_page(d, pg->pg);
    }
    gfx_reset_clip();
    gfx_frame(d->ox - 2, d->oy - 2, d->pw + 4, d->ph + 4, 2, GFX_BLACK);
    text_temp_font_pause(1);
}

void export_book_preview_free(book_preview_t *p)
{
    if (!p)
        return;
    for (int k = 0; k < p->b.n; k++)
        doc_free(&p->docs[k]);
    free(p->docs);
    free(p->pages);
    toc_free(&p->toc);
    doc_free(&p->base);
    free(p);
    text_temp_font_pause(0);
    text_preview_end();
}

int export_book(const export_book_t *b, const export_opts_t *o, export_progress_t progress, void *ud, char *out,
                size_t n)
{
    if (!b || !b->articles || b->n <= 0 || !out || n == 0)
        return -1;
    out[0] = 0;
    const char *bname = b->name && *b->name ? b->name : tr(S_BOOK_SELECTED);
    char dir[1024], name[300], path[1400];
    snprintf(dir, sizeof(dir), "%s/Articles", platform_storage_root());
    if (mkdir_p(dir))
        return -1;
    export_file_name(bname, 0, name, sizeof(name));
    snprintf(path, sizeof(path), "%s/%s.pdf", dir, name);
    for (int i = 2; file_exists(path) && i < 1000; i++)
        snprintf(path, sizeof(path), "%s/%s (%d).pdf", dir, name, i);

    doc_t base;
    doc_init(&base, o, NULL);
    base.u = 20;
    base.pdf = pdf_new();
    if (!base.pdf)
        return -1;
    doc_geometry(&base);
    int fallback = fonts_begin(o->font);
    text_sink_t sink = {&base, sink_line, sink_glyph};
    text_set_sink(&sink);

    pdf_page_begin(base.pdf, base.t->w, base.t->h);
    exp_draw_cover(&base, b);
    pdf_page_end(base.pdf);

    /* The contents is laid out now, for its number of pages, and drawn at
     * the end, when the articles' pages are known; then it moves to just
     * after the cover. */
    toc_t toc;
    toc_build(&base, &toc, b);
    int contents = toc.npages;
    pdf_outline(base.pdf, tr(S_CONTENTS), 1);
    for (int k = 0; k < b->n; k++) {
        if (progress) {
            /* The progress is drawn on the screen, in the app's font. */
            text_set_sink(NULL);
            text_temp_font_pause(1);
            progress(k, b->n, ud);
            text_temp_font_pause(0);
            text_set_sink(&sink);
        }
        int g = group_at(b, k);
        if (g >= 0) { /* the group's chapter page, or its first article */
            toc_entry_t *h = toc_group(&toc, b, k);
            int at = pdf_page_count(base.pdf) + contents;
            if (h)
                h->page = at;
            pdf_outline(base.pdf, b->group_name[g], at);
            if (b->chapters == BC_PAGES) {
                int end = g + 1 < b->ngroups ? b->group_start[g + 1] : b->n;
                pdf_page_begin(base.pdf, base.t->w, base.t->h);
                chapter_page(&base, b->group_name[g], g + 1, end - k);
                pdf_page_end(base.pdf);
            }
        }
        const article_t *a = store_article(b->articles[k]);
        if (!a)
            continue;
        doc_t d;
        doc_init(&d, o, a);
        d.u = 20;
        d.pdf = base.pdf;
        d.book = 1;
        d.book_name = b->name;
        d.page_base = pdf_page_count(base.pdf) + contents;
        build(&d);
        paginate(&d);
        toc_entry_t *te = toc_article(&toc, b, k);
        if (te)
            te->page = d.page_base;
        pdf_outline_at(base.pdf, a->title && *a->title ? a->title : a->source_name, d.page_base,
                       book_grouped(b) ? 1 : 0);
        for (int pg = 0; pg < d.npages; pg++) {
            pdf_page_begin(base.pdf, d.t->w, d.t->h);
            draw_page(&d, pg);
            pdf_page_end(base.pdf);
        }
        doc_free(&d);
    }
    for (int pg = 0; pg < contents; pg++) {
        pdf_page_begin(base.pdf, base.t->w, base.t->h);
        toc_draw(&base, &toc, pg);
        pdf_page_end(base.pdf);
    }
    pdf_move_pages(base.pdf, 1, contents);
    text_set_sink(NULL);
    int rc = pdf_save(base.pdf, path, bname);
    pdf_free(base.pdf);
    toc_free(&toc);
    doc_free(&base);
    text_preview_end(); /* the font files stay loaded until the PDF is written */
    if (rc)
        return -1;
    snprintf(out, n, "%s", path);
    return fallback;
}

/* ------------------------------------------------------------------ notes */

static void note_date(int64_t t, char *buf, size_t n)
{
    time_t tt = (time_t)t;
    struct tm tm;
    localtime_r(&tt, &tm);
    snprintf(buf, n, i18n_rtl() ? "%d %s %d، %02d:%02d" : "%d %s %d, %02d:%02d", tm.tm_mday, tr_month(tm.tm_mon),
             tm.tm_year + 1900, tm.tm_hour, tm.tm_min);
}

static void day_text(int64_t t, char *buf, size_t n)
{
    time_t tt = (time_t)t;
    struct tm tm;
    localtime_r(&tt, &tm);
    snprintf(buf, n, "%d %s %d", tm.tm_mday, tr_month(tm.tm_mon), tm.tm_year + 1900);
}

static int day_of(int64_t t)
{
    time_t tt = (time_t)t;
    struct tm tm;
    localtime_r(&tt, &tm);
    return (tm.tm_year + 1900) * 1000 + tm.tm_yday;
}

/* The quote in quotation marks: curly ones, or « » for Arabic text. */
static void quoted(const char *q, char *buf, size_t n, const char *tail)
{
    int rtl = text_is_rtl(q);
    snprintf(buf, n, "%s%s%s%s", rtl ? "\xC2\xAB" : "\xE2\x80\x9C", q, rtl ? "\xC2\xBB" : "\xE2\x80\x9D", tail);
}

/* Sorting the notes to export. */
static int s_group, s_newest;
static int64_t group_newest(const char *aid, const int *idx, int n)
{
    int64_t best = 0;
    for (int i = 0; i < n; i++) {
        const note_t *x = notes_get(idx[i]);
        if (!strcmp(x->article_id, aid) && (best == 0 || (s_newest ? x->created > best : x->created < best)))
            best = x->created;
    }
    return best;
}
static const int *s_all;
static int s_nall;

static int cmp_export(const void *pa, const void *pb)
{
    const note_t *a = notes_get(*(const int *)pa), *b = notes_get(*(const int *)pb);
    int dir = s_newest ? -1 : 1;
    if (s_group == NGROUP_ARTICLE && strcmp(a->article_id, b->article_id)) {
        int64_t ga = group_newest(a->article_id, s_all, s_nall), gb = group_newest(b->article_id, s_all, s_nall);
        if (ga != gb)
            return (ga < gb ? -1 : 1) * dir;
        return strcmp(a->article_id, b->article_id);
    }
    if (s_group == NGROUP_ARTICLE)
        return a->start - b->start; /* text order inside an article */
    if (s_group == NGROUP_DATE && day_of(a->created) != day_of(b->created))
        return (day_of(a->created) < day_of(b->created) ? -1 : 1) * dir;
    if (a->created != b->created)
        return (a->created < b->created ? -1 : 1) * dir;
    return a->start - b->start;
}

static int *sorted_notes(const int *notes, int n, int group, int newest)
{
    int *idx = malloc(sizeof(int) * (size_t)(n ? n : 1));
    if (!idx)
        return NULL;
    int k = 0;
    for (int i = 0; i < n; i++)
        if (notes[i] >= 0 && notes[i] < notes_count())
            idx[k++] = notes[i];
    s_group = group;
    s_newest = newest;
    s_all = idx;
    s_nall = k;
    qsort(idx, (size_t)k, sizeof(int), cmp_export);
    return idx;
}

/* A growing string. */
typedef struct {
    char *s;
    size_t n, cap;
} sbuf_t;

static void sb_add(sbuf_t *b, const char *t)
{
    size_t l = strlen(t);
    if (b->n + l + 1 > b->cap) {
        size_t nc = (b->cap ? b->cap * 2 : 1024) + l;
        char *ns = realloc(b->s, nc);
        if (!ns)
            return;
        b->s = ns;
        b->cap = nc;
    }
    memcpy(b->s + b->n, t, l + 1);
    b->n += l;
}

/* The heading of the group a note starts (or NULL if it continues one). */
static int new_group(const note_t *prev, const note_t *x, int group)
{
    if (group == NGROUP_NONE)
        return 0;
    if (!prev)
        return 1;
    if (group == NGROUP_ARTICLE)
        return strcmp(prev->article_id, x->article_id) != 0;
    return day_of(prev->created) != day_of(x->created);
}

static void group_title(const note_t *x, int group, char *buf, size_t n)
{
    if (group == NGROUP_DATE) {
        day_text(x->created, buf, n);
        return;
    }
    if (notes_article_deleted(x))
        snprintf(buf, n, "%s (%s)", x->article_title && *x->article_title ? x->article_title : "-",
                 tr(S_DELETED_ARTICLE));
    else
        snprintf(buf, n, "%s", x->article_title && *x->article_title ? x->article_title : "-");
}

char *export_notes_text(const int *notes, int n, int md, int group, int newest, int include)
{
    int *idx = sorted_notes(notes, n, group, newest);
    if (!idx)
        return NULL;
    int k = s_nall;
    sbuf_t b = {0};
    char line[4096], when[96];
    note_date((int64_t)time(NULL), when, sizeof(when));
    snprintf(line, sizeof(line), md ? "# %s\n\n_%s_\n\n" : "%s\n%s\n\n", tr(S_NOTES), when);
    sb_add(&b, line);
    const note_t *prev = NULL;
    for (int i = 0; i < k; i++) {
        const note_t *x = notes_get(idx[i]);
        if (new_group(prev, x, group)) {
            char gt[600];
            group_title(x, group, gt, sizeof(gt));
            if (md)
                snprintf(line, sizeof(line), "## %s\n\n", gt);
            else
                snprintf(line, sizeof(line), "%s== %s ==\n", prev ? "\n" : "", gt);
            sb_add(&b, line);
            if (group == NGROUP_ARTICLE && (include & NINC_SOURCE)) {
                const char *src = x->source_name ? x->source_name : "";
                int has_link = x->link && *x->link;
                if (has_link)
                    snprintf(line, sizeof(line), md ? "*%s* · <%s>\n\n" : "%s · %s\n\n", src, x->link);
                else
                    snprintf(line, sizeof(line), md ? "*%s*\n\n" : "%s\n\n", src);
                sb_add(&b, line);
            } else if (!md) {
                sb_add(&b, "\n");
            }
        } else if (prev) {
            sb_add(&b, md ? "---\n\n" : "\n---\n\n");
        }
        if (include & NINC_QUOTES) {
            if (md)
                snprintf(line, sizeof(line), "> %s\n\n", x->quote);
            else
                quoted(x->quote, line, sizeof(line), "\n");
            sb_add(&b, line);
        }
        if ((include & NINC_NOTES) && x->note) {
            snprintf(line, sizeof(line), md ? "**%s:** %s\n\n" : "%s: %s\n", tr(S_SEL_NOTE), x->note);
            sb_add(&b, line);
        }
        if ((include & NINC_SOURCE) && group != NGROUP_ARTICLE) {
            char gt[600];
            group_title(x, NGROUP_ARTICLE, gt, sizeof(gt));
            snprintf(line, sizeof(line), md ? "*%s · %s*\n\n" : "%s · %s\n", gt, x->source_name ? x->source_name : "");
            sb_add(&b, line);
        }
        if (include & NINC_DATES) {
            char d[96];
            note_date(x->created, d, sizeof(d));
            snprintf(line, sizeof(line), md ? "_%s_\n\n" : "%s\n", d);
            sb_add(&b, line);
        }
        prev = x;
    }
    free(idx);
    if (!b.s)
        sb_add(&b, "");
    return b.s;
}

/* The PDF: the article export's page, with blocks made from the notes. */
static void notes_build(doc_t *d, const int *idx, int k, int group, int include)
{
    const tpl_t *t = d->t;
    d->pw = U(d, t->w);
    d->ph = U(d, t->h);
    d->m = U(d, t->margin);
    d->cw = d->pw - 2 * d->m;
    char when[96];
    note_date((int64_t)time(NULL), when, sizeof(when));
    const char *title = tr(S_NOTES);
    add_text(d, title, strlen(title), t->title, TFONT_BOLD, 112, 0, TDIR_AUTO, TALIGN_START, TC_ACCENT, 0, 0);
    add_text(d, when, strlen(when), t->meta, TFONT_REGULAR, 100, 0, TDIR_AUTO, TALIGN_START, TC_SECONDARY,
             U(d, t->title * 0.4), 0);
    int rule = U(d, 1.2) > 0 ? U(d, 1.2) : 1;
    add_blk(d, (blk_t){B_RULE, NULL, TALIGN_LEFT, TC_ACCENT, 0, d->cw, rule, U(d, t->body * 0.9), 0, 0, NULL, NULL});
    const note_t *prev = NULL;
    int gap_item = U(d, t->body * 1.4), gap_small = U(d, t->body * 0.4);
    for (int i = 0; i < k; i++) {
        const note_t *x = notes_get(idx[i]);
        int gap = gap_item;
        if (new_group(prev, x, group)) {
            char gt[600];
            group_title(x, group, gt, sizeof(gt));
            add_text(d, gt, strlen(gt), t->meta * 1.5, TFONT_BOLD, 110, 0, TDIR_AUTO, TALIGN_START, TC_ACCENT,
                     prev ? U(d, t->body * 2.2) : U(d, t->body * 1.2), 0);
            if (group == NGROUP_ARTICLE && (include & NINC_SOURCE)) {
                char src[1200];
                snprintf(src, sizeof(src), "%s%s%s", x->source_name ? x->source_name : "",
                         x->link && *x->link ? "  \xC2\xB7  " : "", x->link ? x->link : "");
                add_text(d, src, strlen(src), t->meta * 0.9, TFONT_REGULAR, 105, 2, TDIR_AUTO, TALIGN_START,
                         TC_SECONDARY, gap_small, 0);
            }
            gap = U(d, t->body);
        } else if (prev) {
            int r = U(d, 0.5) > 0 ? U(d, 0.5) : 1;
            add_blk(d, (blk_t){B_RULE, NULL, TALIGN_LEFT, TC_SECONDARY, 0, d->cw / 4, r, gap_item, 0, 0, NULL, NULL});
        }
        if (include & NINC_QUOTES) {
            char q[8192];
            quoted(x->quote, q, sizeof(q), "");
            add_text(d, q, strlen(q), t->body, TFONT_REGULAR, t->spacing, 0, TDIR_AUTO, TALIGN_START, TC_TEXT, gap,
                     0);
            gap = gap_small;
        }
        if ((include & NINC_NOTES) && x->note) {
            add_text(d, x->note, strlen(x->note), t->body, TFONT_BOLD, t->spacing, 0, TDIR_AUTO, TALIGN_START,
                     TC_ACCENT, gap, 0);
            gap = gap_small;
        }
        char line[1500] = "";
        if ((include & NINC_SOURCE) && group != NGROUP_ARTICLE) {
            char gt[600];
            group_title(x, NGROUP_ARTICLE, gt, sizeof(gt));
            snprintf(line, sizeof(line), "%s  \xC2\xB7  %s", gt, x->source_name ? x->source_name : "");
        }
        if (include & NINC_DATES) {
            char dd[96];
            note_date(x->created, dd, sizeof(dd));
            size_t l = strlen(line);
            snprintf(line + l, sizeof(line) - l, "%s%s", l ? "  \xC2\xB7  " : "", dd);
        }
        if (line[0])
            add_text(d, line, strlen(line), t->meta * 0.9, TFONT_REGULAR, 105, 0, TDIR_AUTO, TALIGN_START,
                     TC_SECONDARY, gap, 0);
        prev = x;
    }
    int total = 0;
    for (int i = 0; i < d->nb; i++)
        total += d->blk[i].l ? text_layout_lines(d->blk[i].l) : 1;
    d->rows = calloc(total ? (size_t)total : 1, sizeof(row_t));
    for (int i = 0; d->rows && i < d->nb; i++) {
        int nl = d->blk[i].l ? text_layout_lines(d->blk[i].l) : 1;
        for (int l = 0; l < nl; l++)
            d->rows[d->nr++] = (row_t){i, l};
    }
}

int export_notes(const int *notes, int n, int format, int group, int newest, int include, int tpl, int theme,
                 export_font_t font, char *out, size_t outn)
{
    if (!outn)
        return -1;
    out[0] = 0;
    if (!(include & (NINC_NOTES | NINC_QUOTES)))
        include |= NINC_QUOTES;
    char dir[1024], path[1400], date[16];
    snprintf(dir, sizeof(dir), "%s/Articles", platform_storage_root());
    if (mkdir_p(dir))
        return -1;
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    strftime(date, sizeof(date), "%Y-%m-%d", &tm);
    const char *ext = format == NEXP_TXT ? "txt" : format == NEXP_MD ? "md" : "pdf";
    snprintf(path, sizeof(path), "%s/Notes_%s.%s", dir, date, ext);
    for (int i = 2; file_exists(path) && i < 1000; i++)
        snprintf(path, sizeof(path), "%s/Notes_%s (%d).%s", dir, date, i, ext);

    if (format == NEXP_TXT || format == NEXP_MD) {
        char *t = export_notes_text(notes, n, format == NEXP_MD, group, newest, include);
        if (!t)
            return -1;
        FILE *f = fopen(path, "wb");
        int ok = f && fwrite(t, 1, strlen(t), f) == strlen(t);
        if (f && fclose(f))
            ok = 0;
        free(t);
        if (!ok) {
            remove(path);
            return -1;
        }
        snprintf(out, outn, "%s", path);
        return 0;
    }

    int *idx = sorted_notes(notes, n, group, newest);
    if (!idx)
        return -1;
    int k = s_nall;
    doc_t d;
    memset(&d, 0, sizeof(d));
    d.t = &TPL[clampi(tpl, 0, EXP_TEMPLATE_COUNT - 1)];
    d.theme = clampi(theme, 0, THEME_COUNT - 1);
    d.hf = HF_PLACE(HF_PAGE, HF_FOOT);
    d.u = 20;
    d.pdf = pdf_new();
    if (!d.pdf) {
        free(idx);
        return -1;
    }
    int fallback = fonts_begin(font);
    notes_build(&d, idx, k, group, include);
    free(idx);
    paginate(&d);
    text_sink_t sink = {&d, sink_line, sink_glyph};
    text_set_sink(&sink);
    for (int pg = 0; pg < d.npages; pg++) {
        pdf_page_begin(d.pdf, d.t->w, d.t->h);
        draw_page(&d, pg);
        pdf_page_end(d.pdf);
    }
    text_set_sink(NULL);
    int rc = pdf_save(d.pdf, path, tr(S_NOTES));
    pdf_free(d.pdf);
    doc_free(&d);
    text_preview_end();
    if (rc)
        return -1;
    snprintf(out, outn, "%s", path);
    return fallback;
}
