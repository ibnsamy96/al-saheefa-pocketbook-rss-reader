/* Make a book: the articles chosen on the home screen as one PDF. The
 * book's name (typed, or one of a few suggestions), then three tiles that
 * open their own pages: the cover (ui_book_cover.c: eight designs and the
 * cover's picture), the articles (ui_book_order.c: order, groups and the
 * articles on the cover) and the article pages (the export screen's
 * choices). Preview (ui_book_preview.c) shows the book's pages; Make book
 * writes it, with progress, then the Saved message. The book's state lives
 * here: its articles by id, their order, and the ones on the cover. */
#include "book.h"
#include "export.h"
#include "fonts.h"
#include "img.h"
#include "icons.h"
#include "platform.h"
#include "store.h"
#include "tags.h"
#include "ui_internal.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static char (*ids)[17]; /* the articles, by id (indexes move when articles are added), in the order
                          chosen, or as arranged by hand */
static int nids, nchosen;
static char (*chosen)[17]; /* the order they were chosen in */
static char (*stars)[17]; /* the articles on the cover */
static int nstars;
static int by_hand; /* the order was arranged by hand: "As arranged" */
static char name[200];
#define MAX_SUGGEST 4
static char suggest[MAX_SUGGEST][200];
static int nsuggest;

static const str_id cover_names_[COVER_COUNT] = {S_COVER_FRONT,   S_COVER_FRAME,   S_COVER_BLOCK,
                                                S_COVER_MINIMAL, S_COVER_PATTERN, S_COVER_PICTURE,
                                                S_COVER_MAGAZINE, S_COVER_COMIC};

/* The articles that are still there, as indexes; returns how many. */
static int resolve(int *idx)
{
    int n = 0;
    for (int i = 0; i < nids; i++) {
        int k = store_find_article(ids[i]);
        if (k >= 0)
            idx[n++] = k;
    }
    return n;
}

static void add_suggestion(const char *s)
{
    if (!s || !*s || nsuggest == MAX_SUGGEST)
        return;
    for (int i = 0; i < nsuggest; i++)
        if (!strcmp(suggest[i], s))
            return;
    snprintf(suggest[nsuggest++], sizeof(suggest[0]), "%s", s);
}

/* Names to tap: a tag every article has, their one source, "Selected
 * articles" and "Reading, <this month>". */
static void make_suggestions(const int *idx, int n)
{
    nsuggest = 0;
    const article_t *a0 = n ? store_article(idx[0]) : NULL;
    for (int t = 0; a0 && t < a0->ntags; t++) {
        int all = 1;
        for (int k = 1; k < n && all; k++)
            all = store_article_has_tag(idx[k], a0->tags[t]);
        const tag_t *tag = all ? tags_by_id(a0->tags[t]) : NULL;
        if (tag)
            add_suggestion(tag->name);
    }
    int same_source = a0 && a0->source_name && *a0->source_name;
    for (int k = 1; k < n && same_source; k++) {
        const article_t *a = store_article(idx[k]);
        same_source = a && a->source_name && !strcmp(a->source_name, a0->source_name);
    }
    if (same_source)
        add_suggestion(a0->source_name);
    char month[200];
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    snprintf(month, sizeof(month), tr(S_BOOK_READING), tr_month_full(tm.tm_mon), tm.tm_year + 1900);
    add_suggestion(month);
    add_suggestion(tr(S_BOOK_SELECTED));
}

const char *book_cover_name(int cover) { return tr(cover_names_[cover >= 0 && cover < COVER_COUNT ? cover : 0]); }

/* ---- the book's state */

int book_view(int *out, book_groups_t *g)
{
    int idx[BOOK_MAX_ARTICLES];
    int n = resolve(idx);
    book_arrange(idx, n, (book_sort_t)store_book_sort(), (book_group_t)store_book_group(), out, g);
    return n;
}

int book_starred(int article_index)
{
    const article_t *a = store_article(article_index);
    for (int i = 0; a && i < nstars; i++)
        if (!strcmp(stars[i], a->id))
            return 1;
    return 0;
}

void book_toggle_star(int article_index)
{
    const article_t *a = store_article(article_index);
    if (!a || !stars)
        return;
    for (int i = 0; i < nstars; i++)
        if (!strcmp(stars[i], a->id)) {
            memmove(stars[i], stars[i + 1], sizeof(stars[0]) * (size_t)(nstars - i - 1));
            nstars--;
            return;
        }
    if (nstars < BOOK_MAX_ARTICLES)
        memcpy(stars[nstars++], a->id, 17);
}

int book_star_count(void)
{
    int n = 0;
    for (int i = 0; i < nstars; i++)
        n += store_find_article(stars[i]) >= 0;
    return n;
}

void book_restore_chosen(void)
{
    if (!by_hand || !chosen)
        return;
    memcpy(ids, chosen, sizeof(ids[0]) * (size_t)nchosen);
    nids = nchosen;
    by_hand = 0;
}

int book_arranged_by_hand(void) { return by_hand && store_book_sort() == BS_CHOSEN; }

void book_move_at(int pos, int dir)
{
    int out[BOOK_MAX_ARTICLES];
    book_groups_t g;
    int n = book_view(out, &g);
    int to = book_move(out, n, &g, pos, dir);
    book_groups_free(&g);
    if (to == pos)
        return;
    /* the book's order is now this one, kept as chosen */
    nids = 0;
    for (int i = 0; i < n; i++) {
        const article_t *a = store_article(out[i]);
        if (a)
            memcpy(ids[nids++], a->id, 17);
    }
    by_hand = 1;
    store_set_book_order(BS_CHOSEN, store_book_group(), store_book_chapters());
    store_save_settings();
}

static void cover_pic_path(char *buf, size_t n) { store_path(buf, n, "book_cover.jpg"); }

export_book_t book_export(book_bufs_t *bu)
{
    memset(&bu->groups, 0, sizeof(bu->groups));
    int n = book_view(bu->articles, &bu->groups);
    int nc = 0;
    for (int i = 0; i < n; i++) /* the starred ones, in the book's order */
        if (book_starred(bu->articles[i]))
            bu->cover[nc++] = bu->articles[i];
    cover_pic_path(bu->pic, sizeof(bu->pic));
    int pic = store_book_pic();
    if (pic == BOOK_PIC_FILE && !file_exists(bu->pic))
        pic = BOOK_PIC_ARTICLE;
    export_book_t b = {.name = name,
                       .cover = store_book_cover(),
                       .articles = bu->articles,
                       .n = n,
                       .group_start = bu->groups.start,
                       .group_name = (const char(*)[120])bu->groups.name,
                       .ngroups = bu->groups.n,
                       .chapters = store_book_chapters(),
                       .cover_articles = nc ? bu->cover : NULL,
                       .ncover = nc,
                       .pic_mode = pic,
                       .pic_path = bu->pic};
    return b;
}

void book_bufs_free(book_bufs_t *bu) { book_groups_free(&bu->groups); }

void book_picture_picked(const char *path)
{
    size_t len;
    char *data = file_read(path, &len);
    char out[1100];
    cover_pic_path(out, sizeof(out));
    int rc = data ? img_save_picture((const unsigned char *)data, len, out, 1600) : -1;
    free(data);
    if (rc) {
        ui_message(tr(S_PICTURE_BAD));
        return;
    }
    store_set_book_pic(BOOK_PIC_FILE);
    store_save_settings();
    ui_go_back(); /* to the cover page */
}

void book_open(const int *articles, int n)
{
    free(ids);
    free(chosen);
    free(stars);
    ids = chosen = stars = NULL;
    nids = nchosen = nstars = 0;
    by_hand = 0;
    if (n > BOOK_MAX_ARTICLES)
        n = BOOK_MAX_ARTICLES;
    if (n <= 0 || !(ids = malloc(sizeof(*ids) * (size_t)n)) || !(stars = malloc(sizeof(*stars) * BOOK_MAX_ARTICLES)) ||
        !(chosen = malloc(sizeof(*chosen) * (size_t)n)))
        return;
    for (int i = 0; i < n; i++) {
        const article_t *a = store_article(articles[i]);
        if (a)
            memcpy(ids[nids++], a->id, 17);
    }
    memcpy(chosen, ids, sizeof(ids[0]) * (size_t)nids);
    nchosen = nids;
    make_suggestions(articles, n);
    snprintf(name, sizeof(name), "%s", nsuggest ? suggest[0] : tr(S_BOOK_SELECTED));
    ui_goto(SCR_BOOK);
}

static int label(const char *s, int y)
{
    const int m = px(40), w = ui_W - 2 * m;
    return text_draw_simple(s, FS.label, TFONT_BOLD, mx(m, w), y, w, 1, align_start(), GFX_BLACK) + px(14);
}

/* The suggestions as small outlined buttons, wrapping; returns the height. */
static int chips(int y)
{
    const int m = px(40), gap = px(14), h = px(70), pad = px(24);
    int lx = m, rows = nsuggest ? 1 : 0;
    for (int i = 0; i < nsuggest; i++) {
        int w = text_width(suggest[i], FS.small + px(2), TFONT_REGULAR) + 2 * pad;
        if (w > ui_W - 2 * m)
            w = ui_W - 2 * m;
        if (lx > m && lx + w > ui_W - m) {
            lx = m;
            y += h + gap;
            rows++;
        }
        int x = mx(lx, w), cur = !strcmp(name, suggest[i]);
        gfx_fill(x, y, w, h, cur ? GFX_BLACK : GFX_WHITE);
        gfx_frame(x, y, w, h, px(2), cur ? GFX_BLACK : GFX_DARK);
        int lh = text_line_height(FS.small + px(2));
        text_draw_simple(suggest[i], FS.small + px(2), TFONT_REGULAR, x + pad, y + (h - lh) / 2, w - 2 * pad, 1,
                         TALIGN_CENTER, cur ? GFX_WHITE : GFX_BLACK);
        hit_add(x, y, w, h, ACT_BOOK_SUGGEST, i);
        lx += w + gap;
    }
    return rows ? rows * h + (rows - 1) * gap : 0;
}

static const char *font_label(void)
{
    const char *r = store_pdf_font_regular();
    if (!r || !*r) {
        static char autoname[160];
        snprintf(autoname, sizeof(autoname), tr(S_FONT_AUTO), fonts_auto_name());
        return autoname;
    }
    const char *fam = store_pdf_font_family();
    return fam && *fam ? fam : r;
}

/* The cover tile: the chosen cover small at the start, its name and what
 * it shows, a chevron. */
static void cover_tile(int y, int h)
{
    const int m = px(40), w = ui_W - 2 * m, pad = px(20), cs = px(26);
    int cw = (h - 2 * pad) * 3 / 4;
    book_bufs_t bu;
    export_book_t b = book_export(&bu);
    export_opts_t o = export_saved_opts();
    if (b.n > 0)
        export_cover_preview(&b, &o, mx(m + pad, cw), y + pad, cw, h - 2 * pad);
    int tx = m + pad + cw + px(28), tw = w - (tx - m) - pad - cs - px(16);
    int ty = y + px(22);
    ty += text_draw_simple(tr(S_BOOK_COVER), FS.button, TFONT_BOLD, mx(tx, tw), ty, tw, 1, align_start(), GFX_BLACK) +
          px(10);
    char sum[600];
    static const str_id pics[3] = {S_BOOK_PIC_SUM_ARTICLE, S_BOOK_PIC_SUM_FILE, S_BOOK_PIC_SUM_NONE};
    char on[128];
    int stars_n = book_star_count();
    if (stars_n)
        snprintf(on, sizeof(on), tr(S_BOOK_ON_COVER), stars_n);
    else
        snprintf(on, sizeof(on), "%s", tr(S_BOOK_ON_COVER_FIRST));
    snprintf(sum, sizeof(sum), "%s\n%s\n%s", book_cover_name(b.cover), tr(pics[b.pic_mode]), on);
    text_draw_simple(sum, FS.small + px(1), TFONT_REGULAR, mx(tx, tw), ty, tw, 4, align_start(), GFX_DARK);
    draw_chevron_forward(m + w - pad - cs, y + (h - cs) / 2, cs, GFX_BLACK);
    gfx_frame(m, y, w, h, px(2), GFX_BLACK);
    hit_add(m, y, w, h, ACT_BOOK_COVER_PAGE, 0);
    book_bufs_free(&bu);
}

static const str_id sort_names[BS_COUNT] = {S_SORT_CHOSEN, S_SORT_NEWEST, S_SORT_OLDEST,
                                            S_SORT_SOURCE, S_SORT_TITLE,  S_SORT_SHORTEST};
static const str_id group_names[BG_COUNT] = {S_GROUP_NONE,  S_GROUP_TAG,   S_GROUP_SOURCE, S_GROUP_DAY,
                                             S_GROUP_WEEK, S_GROUP_MONTH, S_GROUP_LANG};
static const str_id chapter_names[BC_COUNT] = {S_CH_PAGES, S_CH_CONTENTS, S_CH_NONE};

static void draw(void)
{
    static const str_id tpl_names[EXP_TEMPLATE_COUNT] = {S_TPL_EREADER, S_TPL_A4, S_TPL_LARGE, S_TPL_TEXT};
    static const str_id theme_names[THEME_COUNT] = {S_THEME_CLASSIC, S_THEME_SEPIA, S_THEME_NIGHT, S_THEME_BLUE};
    int idx[BOOK_MAX_ARTICLES];
    int n = resolve(idx);
    char count[64];
    tr_articles(n, count, sizeof(count));
    draw_header(tr(S_BOOK_TITLE), 1, count);
    const int m = px(40), bar_h = px(124), bar_y = ui_H - bar_h;
    int y = px(116) + px(26);

    /* The name: a field that opens the keyboard, then the suggestions. */
    y += label(tr(S_BOOK_NAME), y);
    const int fh = px(92), fw = ui_W - 2 * m, cs = px(40);
    gfx_frame(m, y, fw, fh, px(3), GFX_BLACK);
    int lh = text_line_height(FS.button), tw = fw - px(56) - cs - px(20);
    text_draw_simple(name, FS.button, TFONT_BOLD, mx(m + px(28), tw), y + (fh - lh) / 2, tw, 1, align_start(),
                     GFX_BLACK);
    icon_draw(ICON_PEN, mx(m + fw - px(28) - cs, cs), y + (fh - cs) / 2, cs, GFX_BLACK);
    hit_add(m, y, fw, fh, ACT_BOOK_NAME, 0);
    y += fh + px(18);
    y += chips(y) + px(34);

    /* The three tiles, sharing the room above the bar. */
    const int gap = px(22), tile_h = tile_height_1() + text_line_height(FS.small + px(1));
    int cover_h = bar_y - px(26) - y - 2 * (tile_h + gap);
    if (cover_h > px(420))
        cover_h = px(420);
    cover_tile(y, cover_h);
    y += cover_h + gap;

    char value[600];
    snprintf(value, sizeof(value), "%s  \xC2\xB7  %s", count,
             tr(book_arranged_by_hand() ? S_SORT_CUSTOM : sort_names[store_book_sort()]));
    if (store_book_group() != BG_NONE) {
        char gs[200];
        snprintf(gs, sizeof(gs), tr(S_BOOK_GROUP_SUM), tr(group_names[store_book_group()]));
        size_t l = strlen(value);
        snprintf(value + l, sizeof(value) - l, "\n%s  \xC2\xB7  %s", gs, tr(chapter_names[store_book_chapters()]));
    }
    draw_link_tile(m, y, ui_W - 2 * m, tile_h, tr(S_BOOK_ORDER_TITLE), value, ACT_BOOK_ORDER);
    y += tile_h + gap;

    /* The article pages: the export screen's choices. */
    snprintf(value, sizeof(value), "%s  \xC2\xB7  %s  \xC2\xB7  %s", tr(tpl_names[store_pdf_template() % 4]),
             tr(theme_names[store_pdf_theme() % 4]), font_label());
    char sum[1200];
    pdf_page_summary(sum, sizeof(sum));
    char *hl = strrchr(sum, '\n'); /* its last line: the highlights */
    size_t vl = strlen(value);
    if (hl && vl < sizeof(value))
        snprintf(value + vl, sizeof(value) - vl, "\n%s", hl + 1);
    draw_link_tile(m, y, ui_W - 2 * m, tile_h, tr(S_BOOK_PAGES), value, ACT_BOOK_PAGES);

    gfx_hline(0, bar_y, ui_W, px(4), GFX_BLACK);
    int half = (ui_W - 2 * m - px(20)) / 2;
    draw_button(m, bar_y + px(16), half, bar_h - px(32), tr(S_BOOK_PREVIEW), BTN_OUTLINE, ACT_BOOK_PREVIEW, 0);
    draw_button(m + half + px(20), bar_y + px(16), ui_W - 2 * m - half - px(20), bar_h - px(32), tr(S_BOOK_MAKE),
                BTN_FILLED, ACT_BOOK_MAKE, 0);
}

static void on_name(const char *text, void *ud)
{
    (void)ud;
    if (text) {
        char t[sizeof(name)];
        snprintf(t, sizeof(t), "%s", text);
        str_trim(t);
        if (*t)
            snprintf(name, sizeof(name), "%s", t);
    }
    ui_refresh_screen(0);
}

static char saved_path[1500];

static void open_saved(int yes, void *ud)
{
    (void)ud;
    if (yes && platform_open_file(saved_path) != 0)
        ui_message(tr(S_PDF_OPEN_FAILED));
}

static void on_progress(int k, int n, void *ud)
{
    (void)ud;
    char line[128];
    snprintf(line, sizeof(line), tr(S_BOOK_PROGRESS), k + 1, n);
    ui_progress(tr(S_BOOK_TITLE), line, k, n);
}

void book_make_now(void)
{
    book_bufs_t *bu = malloc(sizeof(*bu));
    if (!bu)
        return;
    export_book_t b = book_export(bu);
    if (b.n == 0) {
        book_bufs_free(bu);
        free(bu);
        ui_message(tr(S_SELECT_ARTICLES_FIRST));
        return;
    }
    export_opts_t o = export_saved_opts();
    ui_progress(tr(S_BOOK_TITLE), tr(S_EXPORTING), 0, b.n);
    int rc = export_book(&b, &o, on_progress, NULL, saved_path, sizeof(saved_path));
    book_bufs_free(bu);
    free(bu);
    if (rc < 0) {
        ui_message(tr(S_BOOK_FAILED));
        return;
    }
    platform_library_scan();
    const char *file = strrchr(saved_path, '/');
    char msg[2048];
    snprintf(msg, sizeof(msg), tr(S_PDF_SAVED), file ? file + 1 : saved_path);
    size_t l = strlen(msg);
    if (rc == 1 && l < sizeof(msg))
        l += snprintf(msg + l, sizeof(msg) - l, "\n\n%s", tr(S_PDF_FONT_FALLBACK));
    if (l < sizeof(msg))
        snprintf(msg + l, sizeof(msg) - l, "\n\n%s", tr(S_PDF_LIBRARY_NOTE));
    ui_choice(msg, tr(S_CLOSE), tr(S_PDF_OPEN), open_saved, NULL);
}

static void action(action_t a, int param)
{
    switch (a) {
    case ACT_BOOK_NAME:
        platform_text_input(tr(S_BOOK_NAME), name, (int)sizeof(name) - 1, 0, on_name, NULL);
        break;
    case ACT_BOOK_SUGGEST:
        if (param >= 0 && param < nsuggest) {
            snprintf(name, sizeof(name), "%s", suggest[param]);
            ui_refresh_screen(0);
        }
        break;
    case ACT_BOOK_COVER_PAGE:
        ui_goto(SCR_BOOK_COVER);
        break;
    case ACT_BOOK_ORDER:
        ui_goto(SCR_BOOK_ORDER);
        break;
    case ACT_BOOK_PREVIEW:
        ui_goto(SCR_BOOK_PREVIEW);
        break;
    case ACT_BOOK_PAGES: {
        int k = nids ? store_find_article(ids[0]) : -1;
        if (k >= 0)
            export_open_for_book(k);
        break;
    }
    case ACT_BOOK_MAKE:
        book_make_now();
        break;
    default:
        break;
    }
}

const screen_t screen_book = {NULL, draw, action, NULL};
