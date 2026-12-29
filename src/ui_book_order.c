/* Make a book → Articles and order. The first page holds the choices: the
 * order (six), the grouping (seven), and, when grouped, what the group
 * names become in the book. Under them, and on the pages after, the
 * book's articles in its order, with their groups' names: each row has a
 * star (the article is on the cover), its title, its source and date, and
 * arrows that move it one place inside its group (the order then becomes
 * "As arranged"). */
#include "ui_internal.h"

#include "book.h"
#include "export.h"
#include "icons.h"
#include "store.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int page;
/* Where each page's list starts: an item is a group's name (pos -1 - g) or
 * an article (its position in the book). */
static int first_item[64];
static int npages = 1;

static const str_id sort_names[BS_COUNT] = {S_SORT_CHOSEN, S_SORT_NEWEST, S_SORT_OLDEST,
                                            S_SORT_SOURCE, S_SORT_TITLE,  S_SORT_SHORTEST};
static const str_id group_names[BG_COUNT] = {S_GROUP_NONE,  S_GROUP_TAG,   S_GROUP_SOURCE, S_GROUP_DAY,
                                             S_GROUP_WEEK, S_GROUP_MONTH, S_GROUP_LANG};
static const str_id chapter_names[BC_COUNT] = {S_CH_PAGES, S_CH_CONTENTS, S_CH_NONE};

static void enter(void) { page = 0; }

static int row_h(void) { return px(150); }
static int head_h(void) { return text_line_height(FS.label) + px(34); }

static int label(const char *s, int y)
{
    const int m = px(40), w = ui_W - 2 * m;
    return text_draw_simple(s, FS.label, TFONT_BOLD, mx(m, w), y, w, 1, align_start(), GFX_BLACK) + px(14);
}

/* The choices; returns their height. */
static int choices(int y, int draw)
{
    int y0 = y, bh = px(78);
    int sort = book_arranged_by_hand() ? -1 : store_book_sort();
    if (draw) {
        y += label(tr(S_BOOK_SORT), y);
        y += draw_segmented_grid(y, sort_names, BS_COUNT, 3, sort, ACT_BOOK_SORT, bh) + px(26);
        y += label(tr(S_BOOK_GROUP), y);
        y += draw_segmented_grid(y, group_names, BG_COUNT, 4, store_book_group(), ACT_BOOK_GROUP, bh) + px(26);
        if (store_book_group() != BG_NONE) {
            y += label(tr(S_BOOK_CHAPTERS), y);
            y += draw_segmented_grid(y, chapter_names, BC_COUNT, 3, store_book_chapters(), ACT_BOOK_CHAPTERS, bh) +
                 px(26);
        }
        const int m = px(40), w = ui_W - 2 * m;
        y += text_draw_simple(tr(S_BOOK_ORDER_HINT), FS.small, TFONT_REGULAR, mx(m, w), y, w, 2, align_start(),
                              GFX_DARK) +
             px(16);
        return y - y0;
    }
    int lab = text_line_height(FS.label) + px(14), gap = px(12);
    y += lab + 2 * bh + gap + px(26);
    y += lab + 2 * bh + gap + px(26);
    if (store_book_group() != BG_NONE)
        y += lab + bh + px(26);
    y += 2 * text_line_height(FS.small) + px(16);
    return y - y0;
}

/* An arrow button: a triangle pointing up or down in a framed square. */
static void arrow(int x, int y, int s, int up, int enabled, action_t act, int param)
{
    gfx_frame(x, y, s, s, px(2), enabled ? GFX_BLACK : GFX_LIGHT);
    int cx = x + s / 2, cy = y + s / 2, r = s / 4;
    uint8_t c = enabled ? GFX_BLACK : GFX_LIGHT;
    if (up)
        gfx_triangle(cx - r, cy + r / 2, cx + r, cy + r / 2, cx, cy - r * 3 / 4, c);
    else
        gfx_triangle(cx - r, cy - r / 2, cx + r, cy - r / 2, cx, cy + r * 3 / 4, c);
    if (enabled)
        hit_add(x, y, s, s, act, param);
}

static void article_row(int pos, int k, int y, int h, int can_up, int can_down)
{
    const article_t *a = store_article(k);
    if (!a)
        return;
    const int m = px(40), w = ui_W - 2 * m, star = px(56), ab = px(76), gap = px(20);
    int starred = book_starred(k);
    int sx = mx(m, star);
    icon_draw(starred ? ICON_STAR : ICON_STAR_OUTLINE, sx, y + (h - star) / 2, star, GFX_BLACK);
    hit_add(mx(m - px(20), star + px(40)), y, star + px(40), h, ACT_BOOK_STAR, k);
    int ax = m + w - 2 * ab - px(12);
    arrow(mx(ax, ab), y + (h - ab) / 2, ab, 1, can_up, ACT_BOOK_UP, pos);
    arrow(mx(ax + ab + px(12), ab), y + (h - ab) / 2, ab, 0, can_down, ACT_BOOK_DOWN, pos);
    int tx = m + star + gap, tw = ax - gap - tx;
    int ty = y + px(18);
    ty += text_draw_simple(a->title && *a->title ? a->title : "", FS.button, TFONT_BOLD, mx(tx, tw), ty, tw, 2,
                           align_start(), GFX_BLACK) +
          px(6);
    char date[64], line[300];
    format_date(a->date, date, sizeof(date));
    snprintf(line, sizeof(line), "%s  \xC2\xB7  %s", a->source_name ? a->source_name : "", date);
    if (ty + text_line_height(FS.small) <= y + h - px(8))
        text_draw_simple(line, FS.small, TFONT_REGULAR, mx(tx, tw), ty, tw, 1, align_start(), GFX_DARK);
}

static void draw(void)
{
    draw_header(tr(S_BOOK_ORDER_TITLE), 1, NULL);
    const int m = px(40), pager_h = px(84), pager_y = ui_H - pager_h - px(16);
    int top = px(116) + px(24);
    int out[BOOK_MAX_ARTICLES];
    book_groups_t g;
    int n = book_view(out, &g);

    /* the items: group names and articles, laid out into pages */
    int items[BOOK_MAX_ARTICLES * 2], ni = 0;
    for (int i = 0; i < n; i++) {
        if (g.n && book_group_of(&g, i) >= 0 && g.start[book_group_of(&g, i)] == i)
            items[ni++] = -1 - book_group_of(&g, i);
        items[ni++] = i;
    }
    npages = 0;
    int y = top + choices(top, 0), it = 0;
    first_item[npages++] = 0;
    while (it < ni) {
        int ih = items[it] < 0 ? head_h() : row_h();
        if (items[it] < 0 && it + 1 < ni) /* a group name stays with its first article */
            ih += row_h();
        if (y + ih > pager_y && y > top && npages < 64) {
            first_item[npages++] = it;
            y = top;
            continue;
        }
        y += items[it] < 0 ? head_h() : row_h();
        it++;
    }
    first_item[npages] = ni;
    if (page >= npages)
        page = npages - 1;

    y = top;
    if (page == 0)
        y += choices(top, 1);
    for (it = first_item[page]; it < first_item[page + 1]; it++) {
        if (items[it] < 0) {
            int gi = -1 - items[it], w = ui_W - 2 * m;
            gfx_hline(m, y + px(10), w, px(3), GFX_BLACK);
            text_draw_simple(g.name[gi], FS.label, TFONT_BOLD, mx(m, w), y + px(22), w, 1, align_start(),
                             GFX_BLACK);
            y += head_h();
            continue;
        }
        int pos = items[it], gi = book_group_of(&g, pos);
        int gs = gi >= 0 ? g.start[gi] : 0, ge = gi >= 0 && gi + 1 < g.n ? g.start[gi + 1] : n;
        article_row(pos, out[pos], y, row_h(), pos > gs, pos + 1 < ge);
        if (it + 1 < first_item[page + 1] && items[it + 1] >= 0)
            gfx_hline(m, y + row_h() - 1, ui_W - 2 * m, px(2), GFX_LIGHT);
        y += row_h();
    }
    book_groups_free(&g);
    gfx_hline(m, pager_y, ui_W - 2 * m, px(2), GFX_GRAY);
    draw_pager(pager_y + px(2), pager_h - px(2), page, npages);
}

static void set_order(int sort, int group, int chapters)
{
    store_set_book_order(sort, group, chapters);
    store_save_settings();
    ui_refresh_screen(0);
}

static void action(action_t a, int param)
{
    switch (a) {
    case ACT_BOOK_SORT:
        book_restore_chosen();
        set_order(param, store_book_group(), store_book_chapters());
        break;
    case ACT_BOOK_GROUP:
        set_order(store_book_sort(), param, store_book_chapters());
        break;
    case ACT_BOOK_CHAPTERS:
        set_order(store_book_sort(), store_book_group(), param);
        break;
    case ACT_BOOK_STAR:
        book_toggle_star(param);
        ui_refresh_screen(0);
        break;
    case ACT_BOOK_UP:
    case ACT_BOOK_DOWN:
        book_move_at(param, a == ACT_BOOK_UP ? -1 : 1);
        ui_refresh_screen(0);
        break;
    default:
        break;
    }
}

static void page_turn(int delta)
{
    int p = page + delta;
    if (p < 0 || p >= npages)
        return;
    page = p;
    ui_refresh_screen(0);
}

const screen_t screen_book_order = {enter, draw, action, page_turn};
