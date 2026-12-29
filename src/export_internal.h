/* export internals shared by export.c and export_cover.c: the page layout
 * and the drawing that goes to a PDF or to the screen. */
#ifndef EXPORT_INTERNAL_H
#define EXPORT_INTERNAL_H

#include "export.h"
#include "pdf.h"
#include "store.h"
#include "text.h"

typedef struct {
    double w, h;   /* page, points */
    double margin; /* points */
    double title, meta, body; /* font sizes, points */
    int spacing;   /* body line spacing, percent */
    int images;
} tpl_t;

enum { B_TEXT, B_IMAGE, B_RULE, B_CODE }; /* B_CODE: text in a box, lines always wrapped */

typedef struct {
    int kind;
    text_layout_t *l;
    text_align_t align;
    int color; /* TC_* */
    int img;   /* picture number, -1 for the article's main picture */
    int w, h;  /* pictures and rules, layout units */
    int gap;   /* space before the block, unless it starts a page */
    int body;  /* 1: the article's own text, starting at code point base of it */
    int base;
    char *src;  /* B_CODE: its text (continued lines are marked) */
    char *lang; /* B_CODE: its language ("" none) */
} blk_t;

/* A highlight of the article, in its text's code points. */
typedef struct {
    int start, end;
    int note; /* its index in notes_get when it has a note, else -1 */
    int num;  /* the note's number, in the margin and in the list after the
                 article (PDF_HL_NOTES); 0: none */
} mark_t;

typedef struct {
    int b, line;
} row_t;

typedef struct {
    const tpl_t *t;
    int theme;
    double u; /* layout units per point */
    int pw, ph, m, cw;
    const article_t *a;
    blk_t *blk;
    int nb;
    row_t *rows;
    int nr;
    int *pfirst; /* first row of each page; pfirst[npages] = nr */
    int npages;
    /* output: a PDF, or the screen at (ox, oy) */
    pdf_t *pdf;
    int ox, oy;
    unsigned faces_done; /* bit per text face declared to the PDF */
    /* header and footer (HF_*), highlights (PDF_HL_*) */
    int hf, highlights;
    int rtl; /* the article's direction: its start side is on the right */
    /* the header's and footer's texts, [0 header, 1 footer][0 start, 1 end],
     * without the page number (added per page); NULL: nothing there.
     * hfn: how many items each holds. */
    char *hft[2][2];
    int hfn[2][2];
    const char *book_name; /* in a book */
    mark_t *marks;
    int nmarks;
    /* in a book: page numbers alone, counted from the cover; the
     * article's first page is page_base (from 0) */
    int book, page_base;
} doc_t;

/* Layout units for a size in points. */
int exp_U(const doc_t *d, double pt);
uint32_t exp_rgb(const doc_t *d, int which);
/* Drawing in layout units, to the PDF or to the screen (as gray). */
void exp_fill(doc_t *d, int x, int y, int w, int h, uint32_t rgb);
void exp_frame(doc_t *d, int x, int y, int w, int h, int t, uint32_t rgb);
void exp_line(doc_t *d, int x0, int y0, int x1, int y1, int t, uint32_t rgb);
/* A filled polygon of n points (x, y pairs), at most EXP_POLY_MAX; any
 * simple shape (a star too): its edges must not cross. */
#define EXP_POLY_MAX 48
void exp_poly(doc_t *d, const int *xy, int n, uint32_t rgb);
void exp_text(doc_t *d, text_layout_t *l, int x, int y, int w, text_align_t align, uint32_t rgb);
/* The largest size from big down to small at which s needs at most
 * max_lines lines of width w (at small, cut to max_lines). brand: the app
 * name's fonts (Literata, Rakkas) when loaded. */
text_layout_t *exp_fit(doc_t *d, const char *s, double big, double small, font_style_t st, int w, int max_lines,
                       int brand);
/* An article's main picture filling the box (cut to it). 0 if drawn. */
int exp_picture_fill(doc_t *d, const article_t *a, int x, int y, int w, int h);
/* The same for a JPEG file. */
int exp_jpeg_fill(doc_t *d, const char *path, int x, int y, int w, int h);
/* 1 if an article's main picture can be drawn. */
int exp_has_picture(const article_t *a);

/* export_cover.c: a book's cover, filling the page. */
void exp_draw_cover(doc_t *d, const export_book_t *b);

#endif
