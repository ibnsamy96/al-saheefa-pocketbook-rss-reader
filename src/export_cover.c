/* A book's cover, in eight designs, drawn to the PDF or to the screen (the
 * cards of the Make a book screen) in the book's colors:
 *   Front page  the name as a newspaper's masthead, the first headlines;
 *   Frame       the name centred in a double frame;
 *   Block       the name reversed out of a block of color (or of the
 *               picture from the reader's storage);
 *   Minimal     the name low on the page under a short rule;
 *   Pattern     a tiling of eight-pointed stars (or the chosen picture)
 *               around a framed panel;
 *   Picture     the cover's picture, the name under it (Block when there
 *               is none);
 *   Magazine    the picture over the whole page, the name as a masthead on
 *               a band, cover lines in a panel at the bottom;
 *   Comic       halftone dots, a title box, panels with thick borders (the
 *               picture, then the articles' titles as captions), an issue
 *               number in a burst.
 * Each carries the app's name in its own font where it fits the design. */
#include "export_internal.h"

#include "brand.h"
#include "i18n.h"
#include "store.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

typedef struct {
    const char *name;
    char count[64], month[80], today[80], sub[200];
    int rtl; /* the name's direction */
} info_t;

static void info_make(info_t *in, const export_book_t *b)
{
    in->name = b->name && *b->name ? b->name : tr(S_BOOK_SELECTED);
    in->rtl = text_is_rtl(in->name);
    tr_articles(b->n, in->count, sizeof(in->count));
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    snprintf(in->month, sizeof(in->month), "%s %d", tr_month_full(tm.tm_mon), tm.tm_year + 1900);
    snprintf(in->today, sizeof(in->today), "%d %s %d", tm.tm_mday, tr_month_full(tm.tm_mon), tm.tm_year + 1900);
    snprintf(in->sub, sizeof(in->sub), "%s  \xC2\xB7  %s", in->count, in->month);
}

static uint32_t mix(uint32_t a, uint32_t b, double t)
{
    uint32_t r = 0;
    for (int s = 0; s <= 16; s += 8) {
        double ca = (a >> s) & 255, cb = (b >> s) & 255;
        r |= (uint32_t)lround(ca + (cb - ca) * t) << s;
    }
    return r;
}

static int lines_h(text_layout_t *l) { return l ? text_layout_height(l, 0, text_layout_lines(l)) : 0; }

static text_align_t start_of(int rtl) { return rtl ? TALIGN_RIGHT : TALIGN_LEFT; }
static text_align_t end_of(int rtl) { return rtl ? TALIGN_LEFT : TALIGN_RIGHT; }

/* Lays out, draws and frees; returns the height drawn. */
static int put(doc_t *d, text_layout_t *l, int x, int y, int w, text_align_t al, uint32_t c)
{
    if (!l)
        return 0;
    exp_text(d, l, x, y, w, al, c);
    int h = lines_h(l);
    text_layout_free(l);
    return h;
}

static text_layout_t *line_of(doc_t *d, const char *s, double pt, font_style_t st, int w, int max_lines,
                              text_dir_t dir)
{
    return s && *s ? text_layout(s, exp_U(d, pt), st, w, max_lines, dir, 112) : NULL;
}

static text_dir_t ui_dir(void) { return i18n_rtl() ? TDIR_RTL : TDIR_LTR; }

/* An eight-pointed star (a square and the same square turned 45 degrees). */
static void star(doc_t *d, int cx, int cy, int r, uint32_t c)
{
    int a = (int)lround(r * 0.7071);
    int sq[8] = {cx - a, cy - a, cx + a, cy - a, cx + a, cy + a, cx - a, cy + a};
    int dm[8] = {cx, cy - r, cx + r, cy, cx, cy + r, cx - r, cy};
    exp_poly(d, sq, 4, c);
    exp_poly(d, dm, 4, c);
}

/* A small diamond, the frame's ornament. */
static void diamond(doc_t *d, int cx, int cy, int r, uint32_t c)
{
    int dm[8] = {cx, cy - r, cx + r, cy, cx, cy + r, cx - r, cy};
    exp_poly(d, dm, 4, c);
}

/* The name and the line under it (and an ornament above), centred as a
 * block between top and bottom. */
static void centred_name(doc_t *d, const info_t *in, int x, int w, int top, int bottom, double big, double small,
                         int max_lines, int ornament)
{
    const tpl_t *t = d->t;
    uint32_t text = exp_rgb(d, TC_TEXT), sec = exp_rgb(d, TC_SECONDARY), acc = exp_rgb(d, TC_ACCENT);
    text_layout_t *name = exp_fit(d, in->name, big, small, TFONT_BOLD, w, max_lines, 0);
    text_layout_t *sub = line_of(d, in->sub, t->meta * 1.15, TFONT_REGULAR, w, 2, ui_dir());
    int orn = ornament ? exp_U(d, 7) : 0, gap = exp_U(d, t->body * 1.1);
    int total = (orn ? orn + gap : 0) + lines_h(name) + gap + exp_U(d, 1) + gap + lines_h(sub);
    int y = top + (bottom - top - total) / 2;
    int cx = x + w / 2;
    if (orn) {
        int rw = w / 6;
        diamond(d, cx, y + orn / 2, orn / 2, acc);
        exp_line(d, cx - orn - rw, y + orn / 2, cx - orn, y + orn / 2, exp_U(d, 0.8), acc);
        exp_line(d, cx + orn, y + orn / 2, cx + orn + rw, y + orn / 2, exp_U(d, 0.8), acc);
        y += orn + gap;
    }
    y += put(d, name, x, y, w, TALIGN_CENTER, text) + gap;
    exp_line(d, cx - w / 10, y, cx + w / 10, y, exp_U(d, 1), acc);
    y += exp_U(d, 1) + gap;
    put(d, sub, x, y, w, TALIGN_CENTER, sec);
}

/* The k-th article the cover shows (the chosen ones, else the book's
 * first), or NULL. */
static const article_t *nth_article(const export_book_t *b, int k)
{
    if (b->cover_articles && b->ncover > 0)
        return k < b->ncover ? store_article(b->cover_articles[k]) : NULL;
    return k < b->n ? store_article(b->articles[k]) : NULL;
}

/* How many articles the cover can show. */
static int cover_count(const export_book_t *b)
{
    return b->cover_articles && b->ncover > 0 ? b->ncover : b->n;
}

/* The first article with a picture: the cover's articles first. */
static const article_t *picture_article(const export_book_t *b)
{
    for (int k = 0; k < cover_count(b); k++) {
        const article_t *a = nth_article(b, k);
        if (a && exp_has_picture(a))
            return a;
    }
    for (int k = 0; k < b->n; k++) {
        const article_t *a = store_article(b->articles[k]);
        if (a && exp_has_picture(a))
            return a;
    }
    return NULL;
}

/* The cover's picture filling the box: the chosen file, the first article
 * picture, or none (-1). */
static int cover_picture_fill(doc_t *d, const export_book_t *b, int x, int y, int w, int h)
{
    if (b->pic_mode == BOOK_PIC_NONE)
        return -1;
    if (b->pic_mode == BOOK_PIC_FILE)
        return b->pic_path ? exp_jpeg_fill(d, b->pic_path, x, y, w, h) : -1;
    return exp_picture_fill(d, picture_article(b), x, y, w, h);
}

/* The app's name, small, in its own font (the interface language's name),
 * in the box; returns its height. */
static int credit(doc_t *d, int x, int y, int w, text_align_t al, double pt, uint32_t c)
{
    text_layout_t *l = brand_layout(BRAND_UI, exp_U(d, pt), w);
    return put(d, l, x, y, w, al, c);
}

static int credit_h(doc_t *d, double pt)
{
    text_layout_t *l = brand_layout(BRAND_UI, exp_U(d, pt), 100000);
    int h = lines_h(l);
    text_layout_free(l);
    return h;
}

/* Its width, with room for the name's swashes past their advance (Rakkas). */
static int credit_w(doc_t *d, double pt) { return brand_width(BRAND_UI, exp_U(d, pt)) * 6 / 5 + 2; }

static const char *title_of(const article_t *a)
{
    return a->title && *a->title ? a->title : a->source_name ? a->source_name : "";
}

/* A headline: the title (its own direction), its source, and the start of
 * its summary when there is room (up to sum_lines). Returns the height, or
 * 0 if the title and source do not fit above bottom. */
static int headline(doc_t *d, const article_t *a, int x, int y, int w, double size, int max_lines, int sum_lines,
                    int bottom)
{
    const tpl_t *t = d->t;
    const char *title = title_of(a);
    int rtl = text_is_rtl(title);
    text_layout_t *tl = line_of(d, title, size, TFONT_BOLD, w, max_lines, TDIR_AUTO);
    text_layout_t *sl = line_of(d, a->source_name, t->meta, TFONT_REGULAR, w, 1, TDIR_AUTO);
    int gap = exp_U(d, t->meta * 0.35);
    int h = lines_h(tl) + gap + lines_h(sl);
    if (!tl || y + h > bottom) {
        text_layout_free(tl);
        text_layout_free(sl);
        return 0;
    }
    text_layout_t *ml = sum_lines > 0 ? line_of(d, a->summary, t->body * 0.9, TFONT_REGULAR, w, sum_lines, TDIR_AUTO)
                                      : NULL;
    int mh = ml ? exp_U(d, t->body * 0.4) + lines_h(ml) : 0;
    if (ml && y + h + mh > bottom) {
        text_layout_free(ml);
        ml = NULL;
        mh = 0;
    }
    y += put(d, tl, x, y, w, start_of(rtl), exp_rgb(d, TC_TEXT)) + gap;
    y += put(d, sl, x, y, w, start_of(rtl), exp_rgb(d, TC_SECONDARY));
    if (ml)
        put(d, ml, x, y + exp_U(d, t->body * 0.4), w, start_of(text_is_rtl(a->summary)), exp_rgb(d, TC_TEXT));
    return h + mh;
}

static void cover_front(doc_t *d, const export_book_t *b, const info_t *in)
{
    const tpl_t *t = d->t;
    const int m = d->m, cw = d->cw, thin = exp_U(d, 0.6) > 0 ? exp_U(d, 0.6) : 1;
    uint32_t text = exp_rgb(d, TC_TEXT), sec = exp_rgb(d, TC_SECONDARY);
    int y = m;
    exp_fill(d, m, y, cw, thin, text);
    y += thin + exp_U(d, t->body * 0.5);
    /* the masthead: on one line when the name fits at a good size */
    text_layout_t *mast = NULL;
    for (double sz = t->w * 0.13; sz >= t->w * 0.075 && !mast; sz *= 0.92) {
        if (text_brand_begin(TBRAND_BOTH) != 0)
            break;
        int fits = text_width(in->name, exp_U(d, sz), TFONT_REGULAR) <= cw;
        text_brand_end();
        if (fits)
            mast = exp_fit(d, in->name, sz, sz, TFONT_BOLD, cw, 1, 1);
    }
    if (!mast)
        mast = exp_fit(d, in->name, t->w * 0.12, t->w * 0.06, TFONT_BOLD, cw, 2, 1);
    y += put(d, mast, m, y, cw, TALIGN_CENTER, text) + exp_U(d, t->body * 0.4);
    int thick = exp_U(d, 2.2);
    exp_fill(d, m, y, cw, thick, text);
    y += thick + exp_U(d, 1.4);
    exp_fill(d, m, y, cw, thin, text);
    y += thin + exp_U(d, t->meta * 0.5);
    /* the dateline: today's date at the start, the count at the end */
    int half = cw / 2 - exp_U(d, 4);
    text_layout_t *dl = line_of(d, in->today, t->meta, TFONT_REGULAR, half, 1, ui_dir());
    text_layout_t *cl = line_of(d, in->count, t->meta, TFONT_REGULAR, half, 1, ui_dir());
    int rtl = i18n_rtl(), lh = lines_h(dl) > lines_h(cl) ? lines_h(dl) : lines_h(cl);
    put(d, dl, rtl ? m + cw - half : m, y, half, start_of(rtl), sec);
    put(d, cl, rtl ? m : m + cw - half, y, half, end_of(rtl), sec);
    /* the app's name between them, like a newspaper's edition line */
    int ch = credit_h(d, t->meta * 1.1);
    credit(d, m + cw / 3, y + lh / 2 - ch / 2, cw / 3, TALIGN_CENTER, t->meta * 1.1, text);
    y += lh + exp_U(d, t->meta * 0.5);
    exp_fill(d, m, y, cw, thin, text);
    y += thin + exp_U(d, t->body * 1.2);

    const int bottom = d->ph - m;
    const article_t *a = nth_article(b, 0);
    if (a) {
        int h = headline(d, a, m, y, cw, t->title * 1.05, 4, 4, bottom);
        y += h + exp_U(d, t->body * 1.2);
    }
    /* two columns under the lead, a rule between them */
    int gap = exp_U(d, t->body * 1.4), colw = (cw - gap) / 2, top = y, ybot = y;
    exp_fill(d, m, y - exp_U(d, t->body * 0.6), cw, thin, sec);
    for (int col = 0; col < 2; col++) {
        /* the first column at the name's start side */
        int x = (col == 0) == (in->rtl != 0) ? m + cw - colw : m;
        int cy = top;
        for (int k = 1 + col; k < cover_count(b) && k < 7; k += 2) {
            const article_t *x_a = nth_article(b, k);
            if (!x_a)
                continue;
            int h = headline(d, x_a, x, cy, colw, t->body * 1.1, 4, 5, bottom);
            if (!h)
                break;
            cy += h + exp_U(d, t->body * 1.2);
        }
        if (cy > ybot)
            ybot = cy;
    }
    if (ybot > top && cover_count(b) > 2)
        exp_line(d, m + cw / 2, top, m + cw / 2, ybot - exp_U(d, t->body * 1.2), thin, sec);
}

static void cover_frame(doc_t *d, const info_t *in)
{
    const tpl_t *t = d->t;
    uint32_t acc = exp_rgb(d, TC_ACCENT);
    int out = exp_U(d, t->w * 0.05), thick = exp_U(d, 2.4), gap = exp_U(d, 3), thin = exp_U(d, 0.7);
    exp_frame(d, out, out, d->pw - 2 * out, d->ph - 2 * out, thick, acc);
    int in2 = out + thick + gap;
    exp_frame(d, in2, in2, d->pw - 2 * in2, d->ph - 2 * in2, thin > 0 ? thin : 1, acc);
    int pad = in2 + exp_U(d, t->w * 0.06);
    double cp = t->meta * 1.2;
    int ch = credit_h(d, cp), cy = d->ph - in2 - exp_U(d, t->h * 0.035) - ch;
    centred_name(d, in, pad, d->pw - 2 * pad, in2, cy - exp_U(d, t->h * 0.02), t->w * 0.1, t->w * 0.055, 4, 1);
    credit(d, pad, cy, d->pw - 2 * pad, TALIGN_CENTER, cp, acc);
}

static void cover_block(doc_t *d, const export_book_t *b, const info_t *in)
{
    const tpl_t *t = d->t;
    const int m = d->m, cw = d->cw;
    int bh = d->ph * 60 / 100;
    uint32_t acc = exp_rgb(d, TC_ACCENT), bg = exp_rgb(d, TC_BACKGROUND);
    exp_fill(d, 0, 0, d->pw, bh, acc);
    text_layout_t *name = exp_fit(d, in->name, t->w * 0.11, t->w * 0.06, TFONT_BOLD, cw, 4, 0);
    int ny = bh - m - lines_h(name);
    double cp = t->meta * 1.15;
    int ch = credit_h(d, cp), cw2 = credit_w(d, cp), tag = exp_U(d, t->meta * 0.6);
    if (b->pic_mode == BOOK_PIC_FILE && cover_picture_fill(d, b, 0, 0, d->pw, bh) == 0) {
        /* the chosen picture fills the block; the name and the app's name
         * keep a band of the block's color under them */
        exp_fill(d, 0, ny - exp_U(d, t->body * 1.2), d->pw, bh - ny + exp_U(d, t->body * 1.2), acc);
        int tx = in->rtl ? m : m + cw - cw2 - 2 * tag;
        exp_fill(d, tx, m - tag, cw2 + 2 * tag, ch + 2 * tag, acc);
    }
    put(d, name, m, ny, cw, start_of(in->rtl), bg);
    credit(d, m, m, cw, end_of(in->rtl), cp, bg);
    int y = bh + exp_U(d, t->body * 1.6);
    text_layout_t *sub = line_of(d, in->sub, t->meta * 1.15, TFONT_BOLD, cw, 2, ui_dir());
    y += put(d, sub, m, y, cw, start_of(i18n_rtl()), exp_rgb(d, TC_ACCENT)) + exp_U(d, t->body * 1.1);
    for (int k = 0; k < cover_count(b) && k < 4; k++) {
        const article_t *a = nth_article(b, k);
        if (!a)
            continue;
        const char *title = title_of(a);
        text_layout_t *l = line_of(d, title, t->body, TFONT_REGULAR, cw, 1, TDIR_AUTO);
        if (!l || y + lines_h(l) > d->ph - m) {
            text_layout_free(l);
            break;
        }
        y += put(d, l, m, y, cw, start_of(text_is_rtl(title)), exp_rgb(d, TC_TEXT)) + exp_U(d, t->body * 0.5);
    }
}

static void cover_minimal(doc_t *d, const info_t *in)
{
    const tpl_t *t = d->t;
    const int m = d->m, cw = d->cw;
    int y = d->ph * 50 / 100, rw = cw / 5, rh = exp_U(d, 3);
    exp_fill(d, in->rtl ? m + cw - rw : m, y, rw, rh, exp_rgb(d, TC_ACCENT));
    y += rh + exp_U(d, t->body * 1.4);
    text_layout_t *name = exp_fit(d, in->name, t->w * 0.095, t->w * 0.055, TFONT_BOLD, cw, 5, 0);
    y += put(d, name, m, y, cw, start_of(in->rtl), exp_rgb(d, TC_TEXT)) + exp_U(d, t->body * 0.9);
    text_layout_t *sub = line_of(d, in->sub, t->meta * 1.1, TFONT_REGULAR, cw, 2, ui_dir());
    put(d, sub, m, y, cw, start_of(i18n_rtl()), exp_rgb(d, TC_SECONDARY));
    double cp = t->meta * 1.2;
    credit(d, m, d->ph - m - credit_h(d, cp), cw, start_of(in->rtl), cp, exp_rgb(d, TC_SECONDARY));
}

static void cover_pattern(doc_t *d, const export_book_t *b, const info_t *in)
{
    const tpl_t *t = d->t;
    uint32_t bg = exp_rgb(d, TC_BACKGROUND), acc = exp_rgb(d, TC_ACCENT);
    uint32_t ink = mix(bg, acc, 0.2);
    int r = d->pw / 13, sx = r * 26 / 10, sy = r * 26 / 10;
    if (b->pic_mode != BOOK_PIC_FILE || cover_picture_fill(d, b, 0, 0, d->pw, d->ph) != 0)
        for (int row = 0, y = 0; y - r < d->ph; row++, y += sy)
            for (int x = row % 2 ? sx / 2 : 0; x - r < d->pw; x += sx)
                star(d, x, y, r, ink);
    /* the panel: the page's middle, framed */
    int pm = exp_U(d, t->w * 0.1), pw = d->pw - 2 * pm, ph = d->ph * 46 / 100, py = (d->ph - ph) / 2;
    exp_fill(d, pm, py, pw, ph, bg);
    int thick = exp_U(d, 1.8), gap = exp_U(d, 2.5);
    exp_frame(d, pm, py, pw, ph, thick, acc);
    int i2 = thick + gap;
    exp_frame(d, pm + i2, py + i2, pw - 2 * i2, ph - 2 * i2, exp_U(d, 0.6) > 0 ? exp_U(d, 0.6) : 1, acc);
    int pad = i2 + exp_U(d, t->w * 0.04);
    double cp = t->meta * 1.1;
    int ch = credit_h(d, cp), cy = py + ph - i2 - exp_U(d, t->body * 0.8) - ch;
    centred_name(d, in, pm + pad, pw - 2 * pad, py + i2, cy, t->w * 0.085, t->w * 0.05, 4, 1);
    credit(d, pm + pad, cy, pw - 2 * pad, TALIGN_CENTER, cp, acc);
}

static int cover_picture(doc_t *d, const export_book_t *b, const info_t *in)
{
    const tpl_t *t = d->t;
    int ph = d->ph * 58 / 100;
    if (cover_picture_fill(d, b, 0, 0, d->pw, ph))
        return -1;
    const int m = d->m, cw = d->cw;
    int y = ph + exp_U(d, t->body * 1.6), rw = cw / 6, rh = exp_U(d, 2.4);
    exp_fill(d, in->rtl ? m + cw - rw : m, y, rw, rh, exp_rgb(d, TC_ACCENT));
    y += rh + exp_U(d, t->body * 1.1);
    text_layout_t *name = exp_fit(d, in->name, t->w * 0.09, t->w * 0.05, TFONT_BOLD, cw, 3, 0);
    y += put(d, name, m, y, cw, start_of(in->rtl), exp_rgb(d, TC_TEXT)) + exp_U(d, t->body * 0.8);
    text_layout_t *sub = line_of(d, in->sub, t->meta * 1.1, TFONT_REGULAR, cw, 2, ui_dir());
    put(d, sub, m, y, cw, start_of(i18n_rtl()), exp_rgb(d, TC_SECONDARY));
    double cp = t->meta * 1.2;
    credit(d, m, d->ph - m - credit_h(d, cp), cw, start_of(in->rtl), cp, exp_rgb(d, TC_SECONDARY));
    return 0;
}

/* A small filled circle (an octagon at this size). */
static void dot(doc_t *d, int cx, int cy, int r, uint32_t c)
{
    if (r <= 0)
        return;
    int xy[16];
    for (int i = 0; i < 8; i++) {
        double a = i * M_PI / 4 + M_PI / 8;
        xy[2 * i] = cx + (int)lround(r * cos(a));
        xy[2 * i + 1] = cy + (int)lround(r * sin(a));
    }
    exp_poly(d, xy, 8, c);
}

/* A burst: n spikes (at most 24) around a middle, as one star shape. */
static void burst(doc_t *d, int cx, int cy, int r_in, int r_out, int n, uint32_t c)
{
    int xy[2 * EXP_POLY_MAX];
    if (n > EXP_POLY_MAX / 2)
        n = EXP_POLY_MAX / 2;
    for (int i = 0; i < 2 * n; i++) {
        double a = i * M_PI / n;
        int r = i % 2 ? r_out : r_in;
        xy[2 * i] = cx + (int)lround(r * cos(a));
        xy[2 * i + 1] = cy + (int)lround(r * sin(a));
    }
    exp_poly(d, xy, 2 * n, c);
}

static void cover_magazine(doc_t *d, const export_book_t *b, const info_t *in)
{
    const tpl_t *t = d->t;
    const int m = d->m, cw = d->cw;
    uint32_t bg = exp_rgb(d, TC_BACKGROUND), text = exp_rgb(d, TC_TEXT), acc = exp_rgb(d, TC_ACCENT),
             sec = exp_rgb(d, TC_SECONDARY);
    /* the picture over the whole page, else a tone of the accent with dots */
    if (cover_picture_fill(d, b, 0, 0, d->pw, d->ph) != 0) {
        exp_fill(d, 0, 0, d->pw, d->ph, mix(bg, acc, 0.3));
        int step = d->pw / 16;
        for (int y = step / 2, row = 0; y < d->ph; y += step, row++)
            for (int x = row % 2 ? step : step / 2; x < d->pw; x += step)
                dot(d, x, y, step * (2 + (y * 4 / d->ph)) / 14, mix(bg, acc, 0.45));
    }
    /* the masthead: the name on a band, in the name's own fonts */
    text_layout_t *mast = NULL;
    for (double sz = t->w * 0.15; sz >= t->w * 0.08 && !mast; sz *= 0.92) {
        if (text_brand_begin(TBRAND_BOTH) != 0)
            break;
        int fits = text_width(in->name, exp_U(d, sz), TFONT_REGULAR) <= cw;
        text_brand_end();
        if (fits)
            mast = exp_fit(d, in->name, sz, sz, TFONT_BOLD, cw, 1, 1);
    }
    if (!mast)
        mast = exp_fit(d, in->name, t->w * 0.11, t->w * 0.06, TFONT_BOLD, cw, 2, 1);
    double cp = t->meta * 1.05;
    int ch = credit_h(d, cp), pad = exp_U(d, t->body * 0.7);
    int band = pad + ch + exp_U(d, t->meta * 0.3) + lines_h(mast) + pad;
    exp_fill(d, 0, 0, d->pw, band, acc);
    credit(d, m, pad, cw, end_of(in->rtl), cp, bg);
    put(d, mast, m, pad + ch + exp_U(d, t->meta * 0.3), cw, TALIGN_CENTER, bg);
    /* cover lines in a panel at the bottom, then the date and count */
    text_layout_t *lines[3] = {0};
    int lrtl[3] = {0}, nl = 0, total = 0, lw = cw - exp_U(d, t->body * 1.2);
    for (int k = 0; k < cover_count(b) && nl < 3; k++) {
        const article_t *a = nth_article(b, k);
        if (!a)
            continue;
        lines[nl] = line_of(d, title_of(a), t->body * 1.25, TFONT_BOLD, lw, 2, TDIR_AUTO);
        lrtl[nl] = text_is_rtl(title_of(a));
        if (lines[nl])
            total += lines_h(lines[nl++]) + exp_U(d, t->body * 0.7);
    }
    text_layout_t *sub = line_of(d, in->sub, t->meta * 1.1, TFONT_REGULAR, cw, 1, ui_dir());
    int panel = pad + total + lines_h(sub) + pad;
    int py = d->ph - panel;
    exp_fill(d, 0, py, d->pw, panel, bg);
    exp_fill(d, 0, py, d->pw, exp_U(d, 1.6), acc);
    int y = py + pad;
    for (int i = 0; i < nl; i++) {
        int rtl = lrtl[i];
        int bw = exp_U(d, t->body * 0.5), lh = lines_h(lines[i]);
        exp_fill(d, rtl ? m + cw - bw : m, y + exp_U(d, t->body * 0.25), bw, lh - exp_U(d, t->body * 0.5), acc);
        put(d, lines[i], rtl ? m : m + cw - lw, y, lw, start_of(rtl), text);
        y += lh + exp_U(d, t->body * 0.7);
    }
    put(d, sub, m, y, cw, start_of(i18n_rtl()), sec);
}

static void cover_comic(doc_t *d, const export_book_t *b, const info_t *in)
{
    const tpl_t *t = d->t;
    const int m = d->m, cw = d->cw;
    uint32_t bg = exp_rgb(d, TC_BACKGROUND), text = exp_rgb(d, TC_TEXT), acc = exp_rgb(d, TC_ACCENT);
    uint32_t tone = mix(bg, acc, 0.22);
    /* halftone dots, larger towards the bottom */
    int step = d->pw / 22;
    for (int y = step / 2, row = 0; y < d->ph; y += step, row++)
        for (int x = row % 2 ? step : step / 2; x < d->pw; x += step)
            dot(d, x, y, step * (2 + y * 3 / d->ph) / 11, tone);
    const int line = exp_U(d, 2.6) > 0 ? exp_U(d, 2.6) : 2, gut = exp_U(d, t->body * 0.8);
    /* the title box, its border thick, the name bold */
    int th = d->ph * 21 / 100, ty = m;
    exp_fill(d, m, ty, cw, th, bg);
    exp_frame(d, m, ty, cw, th, line, text);
    int ip = exp_U(d, t->body * 0.9), bw2 = th * 70 / 100;
    int nx = in->rtl ? m + ip + bw2 / 2 : m + ip, nw = cw - 2 * ip - bw2 / 2;
    text_layout_t *name = exp_fit(d, in->name, t->w * 0.1, t->w * 0.055, TFONT_BOLD, nw, 2, 0);
    put(d, name, nx, ty + (th - lines_h(name)) / 2, nw, start_of(in->rtl), text);
    /* the issue number in a burst over the box's end corner */
    int bx = in->rtl ? m + bw2 / 3 : m + cw - bw2 / 3, by = ty + th - bw2 / 3;
    burst(d, bx, by, bw2 * 36 / 100, bw2 / 2, 14, acc);
    char no[48];
    snprintf(no, sizeof(no), tr(S_BOOK_ISSUE), b->n);
    text_layout_t *nl = line_of(d, no, t->body * 1.05, TFONT_BOLD, bw2 * 7 / 10, 2, ui_dir());
    put(d, nl, bx - bw2 * 35 / 100, by - lines_h(nl) / 2, bw2 * 7 / 10, TALIGN_CENTER, bg);
    /* panels: a large one with the picture, then two with captions */
    double cp = t->meta * 1.1;
    int ch = credit_h(d, cp), cpad = exp_U(d, t->meta * 0.5);
    int top = ty + th + gut, bottom = d->ph - m - ch - 2 * cpad - gut;
    int big = (bottom - top - gut) * 58 / 100, small = bottom - top - gut - big;
    exp_fill(d, m, top, cw, big, mix(bg, acc, 0.12));
    if (cover_picture_fill(d, b, m, top, cw, big) != 0)
        burst(d, m + cw / 2, top + big / 2, big / 4, big / 2 - gut, 18, mix(bg, acc, 0.3));
    exp_frame(d, m, top, cw, big, line, text);
    int sw = (cw - gut) / 2, sy = top + big + gut;
    for (int k = 0; k < 3; k++) {
        const article_t *a = nth_article(b, k);
        int x, y, w, h;
        if (k == 0) { /* a caption box over the big panel's start corner */
            w = cw * 60 / 100;
            x = in->rtl ? m + cw - w - line : m + line;
            y = top + line;
            h = 0;
        } else {
            w = sw;
            x = (k == 1) == (in->rtl != 0) ? m + cw - sw : m;
            y = sy;
            h = small;
            exp_fill(d, x, y, w, h, bg);
        }
        if (a) {
            int p = exp_U(d, t->body * 0.6);
            text_layout_t *l = line_of(d, title_of(a), t->body * 1.1, TFONT_BOLD, w - 2 * p, k ? 6 : 3, TDIR_AUTO);
            int lh = lines_h(l);
            int rtl = text_is_rtl(title_of(a));
            if (k == 0) {
                exp_fill(d, x, y, w, lh + 2 * p, bg);
                exp_frame(d, x, y, w, lh + 2 * p, line / 2 > 0 ? line / 2 : 1, text);
                put(d, l, x + p, y + p, w - 2 * p, start_of(rtl), text);
            } else {
                put(d, l, x + p, y + (h - lh) / 2, w - 2 * p, start_of(rtl), text);
            }
        }
        if (k && !a) /* no article for it: a burst, as comics fill a quiet panel */
            burst(d, x + w / 2, y + h / 2, (w < h ? w : h) / 6, (w < h ? w : h) * 2 / 5, 12, tone);
        if (k)
            exp_frame(d, x, y, w, h, line, text);
    }
    /* the app's name as the publisher's badge at the bottom end corner */
    int cw2 = credit_w(d, cp) + 2 * cpad, cx = in->rtl ? m : m + cw - cw2, cy = d->ph - m - ch - 2 * cpad;
    exp_fill(d, cx, cy, cw2, ch + 2 * cpad, text);
    credit(d, cx + cpad, cy + cpad, cw2 - 2 * cpad, TALIGN_CENTER, cp, bg);
}

void exp_draw_cover(doc_t *d, const export_book_t *b)
{
    info_t in;
    info_make(&in, b);
    exp_fill(d, 0, 0, d->pw, d->ph, exp_rgb(d, TC_BACKGROUND));
    switch (b->cover) {
    case COVER_FRONT:
        cover_front(d, b, &in);
        break;
    case COVER_FRAME:
        cover_frame(d, &in);
        break;
    case COVER_MINIMAL:
        cover_minimal(d, &in);
        break;
    case COVER_PATTERN:
        cover_pattern(d, b, &in);
        break;
    case COVER_MAGAZINE:
        cover_magazine(d, b, &in);
        break;
    case COVER_COMIC:
        cover_comic(d, b, &in);
        break;
    case COVER_PICTURE:
        if (cover_picture(d, b, &in) == 0)
            break;
        exp_fill(d, 0, 0, d->pw, d->ph, exp_rgb(d, TC_BACKGROUND));
        cover_block(d, b, &in);
        break;
    default:
        cover_block(d, b, &in);
        break;
    }
}
