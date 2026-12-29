/* Make a book → Cover: the eight designs as cards (three per row, the
 * chosen one framed thick), then the cover's picture (from an article,
 * from the reader, or none) for the designs that show one, and a line on
 * which articles the chosen design shows. */
#include "ui_internal.h"

#include "export.h"
#include "store.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* How many articles a design lists on the cover (0: none). */
static int cover_shows(int cover)
{
    switch (cover) {
    case COVER_FRONT:
        return 7;
    case COVER_BLOCK:
        return 4;
    case COVER_MAGAZINE:
    case COVER_COMIC:
        return 3;
    default:
        return 0;
    }
}

/* 1 if a design can show a picture. */
static int cover_has_picture(int cover)
{
    return cover == COVER_BLOCK || cover == COVER_PATTERN || cover == COVER_PICTURE || cover == COVER_MAGAZINE ||
           cover == COVER_COMIC;
}

static void draw(void)
{
    draw_header(tr(S_BOOK_COVER), 1, NULL);
    const int m = px(40), gap = px(18), cols = 3, w = ui_W - 2 * m;
    int y = px(116) + px(24);
    book_bufs_t *bu = malloc(sizeof(*bu));
    if (!bu)
        return;
    export_book_t b = book_export(bu);
    int cover = b.cover;

    /* the room under the cards: the picture row and the hints */
    int pic_h = cover_has_picture(cover) ? text_line_height(FS.label) + px(14) + px(84) + px(20) : 0;
    int hint_h = 3 * text_line_height(FS.small) + px(8) + (cover_shows(cover) ? 3 * text_line_height(FS.small) : 0);
    int rows = (COVER_COUNT + cols - 1) / cols;
    int cw = (w - (cols - 1) * gap) / cols;
    int ch = (ui_H - px(30) - hint_h - pic_h - px(30) - y - (rows - 1) * gap) / rows;
    if (ch > cw * 3 / 2)
        ch = cw * 3 / 2;
    int lab = text_line_height(FS.small) + px(16);
    int xs[COVER_COUNT], ys[COVER_COUNT];
    for (int i = 0; i < COVER_COUNT; i++) {
        int lx = m + (i % cols) * (cw + gap);
        xs[i] = mx(lx, cw) + px(10);
        ys[i] = y + (i / cols) * (ch + gap) + px(10);
    }
    export_opts_t o = export_saved_opts();
    if (b.n > 0 && ch > lab + px(60))
        export_cover_previews(&b, &o, xs, ys, cw - px(20), ch - lab - px(14));
    for (int i = 0; i < COVER_COUNT; i++) {
        int lx = m + (i % cols) * (cw + gap), x = mx(lx, cw), cy = y + (i / cols) * (ch + gap);
        text_draw_simple(book_cover_name(i), FS.small, i == cover ? TFONT_BOLD : TFONT_REGULAR, x + px(6),
                         cy + ch - lab + px(4), cw - px(12), 1, TALIGN_CENTER, GFX_BLACK);
        gfx_frame(x, cy, cw, ch, i == cover ? px(6) : px(2), i == cover ? GFX_BLACK : GFX_GRAY);
        hit_add(x, cy, cw, ch, ACT_BOOK_COVER, i);
    }
    y += rows * ch + (rows - 1) * gap + px(30);

    if (cover_has_picture(cover)) {
        y += text_draw_simple(tr(S_BOOK_PIC), FS.label, TFONT_BOLD, mx(m, w), y, w, 1, align_start(), GFX_BLACK) +
             px(14);
        static const str_id pics[3] = {S_PIC_ARTICLE, S_PIC_FILE, S_PIC_NONE};
        y += draw_segmented(y, pics, 3, store_book_pic(), ACT_BOOK_PIC) + px(20);
    }
    char hint[700] = "";
    if (cover_has_picture(cover))
        snprintf(hint, sizeof(hint), "%s", tr(S_BOOK_PIC_HINT));
    if (cover_shows(cover)) {
        size_t l = strlen(hint);
        if (l && l + 1 < sizeof(hint))
            hint[l++] = '\n', hint[l] = 0;
        snprintf(hint + l, sizeof(hint) - l, tr(S_BOOK_COVER_SHOWS), cover_shows(cover));
    }
    if (*hint)
        y += text_draw_simple(hint, FS.small, TFONT_REGULAR, mx(m, w), y, w, 6, align_start(), GFX_DARK) + px(18);
    if (cover_shows(cover)) {
        int bw = text_width(tr(S_BOOK_CHOOSE_ARTICLES), FS.button, TFONT_REGULAR) + px(80), bh = px(84);
        if (bw > w)
            bw = w;
        if (y + bh < ui_H - px(10))
            draw_button(mx(m, bw), y, bw, bh, tr(S_BOOK_CHOOSE_ARTICLES), BTN_OUTLINE, ACT_BOOK_ORDER, 0);
    }
    book_bufs_free(bu);
    free(bu);
}

static void action(action_t a, int param)
{
    switch (a) {
    case ACT_BOOK_COVER:
        if (param < 0 || param >= COVER_COUNT)
            break;
        store_set_book_cover(param);
        store_save_settings();
        ui_refresh_screen(0);
        break;
    case ACT_BOOK_PIC:
        if (param == BOOK_PIC_FILE) {
            files_open(FILES_IMAGE);
            break;
        }
        if (param < 0 || param > BOOK_PIC_NONE)
            break;
        store_set_book_pic(param);
        store_save_settings();
        ui_refresh_screen(0);
        break;
    case ACT_BOOK_ORDER:
        ui_goto(SCR_BOOK_ORDER);
        break;
    default:
        break;
    }
}

const screen_t screen_book_cover = {NULL, draw, action, NULL};
