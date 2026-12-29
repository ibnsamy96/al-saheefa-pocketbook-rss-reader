/* Make a book → Preview: the book's pages as they will be in the PDF, one
 * at a time, large. Laid out once when the page opens (with progress) and
 * kept while it is open; turning pages only draws. Jumps to the cover, the
 * contents and the next article; Make book at the bottom. */
#include "ui_internal.h"

#include "export.h"
#include "store.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>

static book_preview_t *pv;
static book_bufs_t *bufs;
static int page;
static int box_w, box_h; /* the page's box it was laid out for */

static void drop(void)
{
    export_book_preview_free(pv);
    pv = NULL;
    if (bufs) {
        book_bufs_free(bufs);
        free(bufs);
        bufs = NULL;
    }
}

static void on_progress(int k, int n, void *ud)
{
    (void)ud;
    char buf[96];
    snprintf(buf, sizeof(buf), tr(S_BOOK_LAYING_OUT), k + 1, n);
    ui_progress(tr(S_BOOK_PREVIEW), buf, k, n);
}

static void layout(void)
{
    const int bar_h = px(124), jump_h = px(96), top = px(116) + px(16);
    box_w = ui_W - 2 * px(40);
    box_h = ui_H - bar_h - jump_h - px(24) - px(16) - top;
    bufs = malloc(sizeof(*bufs));
    if (!bufs)
        return;
    export_book_t b = book_export(bufs);
    if (b.n == 0)
        return;
    export_opts_t o = export_saved_opts();
    pv = export_book_preview_new(&b, &o, box_w, box_h, b.n > 3 ? on_progress : NULL, NULL);
}

static void enter(void)
{
    drop();
    page = 0;
    layout();
}

static void draw(void)
{
    /* opened again from below (Article pages changed the look): lay out again */
    if (!pv && !bufs)
        layout();
    int pages = export_book_preview_pages(pv);
    char sub[64] = "";
    if (pages)
        snprintf(sub, sizeof(sub), tr(S_BOOK_PREVIEW_PAGE), page + 1, pages);
    draw_header(tr(S_BOOK_PREVIEW), 1, sub);
    const int m = px(40), bar_h = px(124), bar_y = ui_H - bar_h, jump_h = px(96), top = px(116) + px(16);
    if (!pv) {
        draw_centered_text(tr(S_SELECT_ARTICLES_FIRST), top, bar_y - top, FS.summary, GFX_DARK);
        return;
    }
    export_book_preview_draw(pv, page, m, top);
    /* the jumps: the cover, the contents, the next article */
    static const str_id jumps[3] = {S_BOOK_COVER, S_CONTENTS, S_NEXT_ARTICLE};
    int k = -1, kind = export_book_preview_kind(pv, page, &k);
    int cur = kind == BP_COVER ? 0 : kind == BP_CONTENTS ? 1 : -1;
    int jy = bar_y - jump_h - px(12);
    draw_segmented(jy, jumps, 3, cur, ACT_BP_JUMP);
    gfx_hline(0, bar_y, ui_W, px(4), GFX_BLACK);
    int half = (ui_W - 2 * m - px(20)) / 2;
    if (page > 0)
        draw_button(m, bar_y + px(16), half / 2 - px(10), bar_h - px(32), i18n_rtl() ? "\xE2\x80\xBA" : "\xE2\x80\xB9",
                    BTN_OUTLINE, ACT_PAGE_PREV, 0);
    if (page < pages - 1)
        draw_button(m + half / 2 + px(10), bar_y + px(16), half / 2 - px(10), bar_h - px(32),
                    i18n_rtl() ? "\xE2\x80\xB9" : "\xE2\x80\xBA", BTN_OUTLINE, ACT_PAGE_NEXT, 0);
    draw_button(m + half + px(20), bar_y + px(16), ui_W - 2 * m - half - px(20), bar_h - px(32), tr(S_BOOK_MAKE),
                BTN_FILLED, ACT_BOOK_MAKE, 0);
}

static void go(int p)
{
    int pages = export_book_preview_pages(pv);
    if (p < 0 || p >= pages || p == page)
        return;
    page = p;
    ui_refresh_screen(0);
}

static void action(action_t a, int param)
{
    switch (a) {
    case ACT_BP_JUMP: {
        int pages = export_book_preview_pages(pv), k = -1;
        if (param == 0) {
            go(0);
        } else if (param == 1) {
            for (int p = 0; p < pages; p++)
                if (export_book_preview_kind(pv, p, NULL) == BP_CONTENTS) {
                    go(p);
                    break;
                }
        } else {
            int cur_k = -1, cur = export_book_preview_kind(pv, page, &cur_k);
            for (int p = page + 1; p < pages; p++) {
                int kind = export_book_preview_kind(pv, p, &k);
                if ((kind == BP_ARTICLE || kind == BP_CHAPTER) &&
                    (cur != BP_ARTICLE || k != cur_k || kind == BP_CHAPTER)) {
                    go(p);
                    break;
                }
            }
        }
        break;
    }
    case ACT_BOOK_MAKE:
        drop(); /* its font and layouts go before the PDF is made */
        book_make_now();
        break;
    default:
        break;
    }
}

int book_preview_page_count(void) { return export_book_preview_pages(pv); }

static void page_turn(int delta) { go(page + delta); }

const screen_t screen_book_preview = {enter, draw, action, page_turn};

/* Leaving the preview frees it (ui.c calls this when a screen is left). */
void book_preview_leave(void) { drop(); }
