/* Followed words and muted words (Settings → Sources and words). A headline
 * with a followed word stands out when feeds are checked, and can start
 * ticked (one check row, with an example headline); one with a muted word
 * is hidden. Internally they are the suggested (KW_SUGGEST) and excluded
 * (KW_EXCLUDE) words. */
#include "icons.h"
#include "platform.h"
#include "store.h"
#include "ui_internal.h"

#include <stdio.h>
#include <string.h>


static int page, pages_n = 1;
static int chip_rows(void);
static kw_kind_t kind = KW_SUGGEST;

static void enter(void) { page = 0; }

void keywords_open(int k)
{
    kind = k == KW_EXCLUDE ? KW_EXCLUDE : KW_SUGGEST;
    ui_goto(SCR_KEYWORDS);
}

/* ---- word chips, flowing in the reading direction */

static int chip_w(const char *word)
{
    int w = text_width(word, FS.button, TFONT_REGULAR) + px(100);
    int maxw = ui_W - 2 * px(48);
    return w > maxw ? maxw : w;
}

/* Lays out chips from word first; returns the index after the last that fits.
 * With draw set, draws them at y. */
static int chips_page(int first, int y, int draw)
{
    const int m = px(48), ch = px(76), gap = px(18);
    int lx = m, row = 0, i = first;
    for (; i < store_words_count(kind); i++) {
        const char *word = store_word(kind, i);
        int w = chip_w(word);
        if (lx + w > ui_W - m && lx > m) {
            row++;
            lx = m;
        }
        if (row >= chip_rows())
            break;
        if (draw) {
            int cy = y + row * (ch + gap), x = mx(lx, w);
            gfx_fill(x, cy, w, ch, GFX_WHITE);
            gfx_frame(x, cy, w, ch, px(3), GFX_BLACK);
            int lh = text_line_height(FS.button), xs = px(28);
            text_draw_simple(word, FS.button, TFONT_REGULAR, mx(lx + px(22), w - px(90)), cy + (ch - lh) / 2,
                             w - px(90), 1, align_start(), GFX_BLACK);
            icon_draw(ICON_CROSS, mx(lx + w - px(22) - xs, xs), cy + (ch - xs) / 2, xs, GFX_BLACK);
            hit_add(x, cy, w, ch, ACT_KEYWORD_REMOVE, i);
        }
        lx += w + gap;
    }
    return i;
}

static int page_start(int p)
{
    int first = 0;
    for (int k = 0; k < p && first < store_words_count(kind); k++)
        first = chips_page(first, 0, 0);
    return first;
}

static void count_pages(void)
{
    pages_n = 1;
    int first = chips_page(0, 0, 0);
    while (first < store_words_count(kind)) {
        first = chips_page(first, 0, 0);
        pages_n++;
    }
    if (page >= pages_n)
        page = pages_n - 1;
}

/* ---- followed words: tick them or not, and how a headline looks */

static int draw_followed_choice(int y)
{
    const int m = px(48), w = ui_W - 2 * m;
    gfx_hline(mx(m, w), y, w, px(2), GFX_LIGHT);
    y += px(8);
    int tick = store_suggest_mode() == SUGGEST_TICK;
    y += draw_check_row_desc(y, tr(S_TICK_FOR_ME), tr(S_TICK_FOR_ME_D), tick, ACT_SUGGEST_MODE,
                             tick ? SUGGEST_HIGHLIGHT : SUGGEST_TICK);
    y += px(18);
    text_draw_simple(tr(S_EX_LABEL), FS.meta, TFONT_BOLD, mx(m, w), y, w, 1, align_start(), GFX_DARK);
    y += text_line_height(FS.meta) + px(10);
    /* One headline with the first word, as the headlines page shows it. */
    const char *word = store_words_count(kind) ? store_word(kind, 0) : tr(S_EX_WORD);
    char match[200];
    snprintf(match, sizeof(match), tr(S_EX_MATCH), word);
    int rh = px(150);
    gfx_frame(mx(m, w), y, w, rh, px(2), GFX_GRAY);
    headline_row_draw(m + px(8), w - px(16), y, rh, match, tr(S_EX_META), tick, 1, 0, 0, ACT_NONE, 0);
    return y + rh;
}

static int chip_rows(void) { return kind == KW_EXCLUDE ? 6 : 4; }

static void draw(void)
{
    char count[48];
    snprintf(count, sizeof(count), tr(S_KEYWORDS_N), store_words_count(kind));
    int ex = kind == KW_EXCLUDE;
    draw_header(tr(ex ? S_EXCLUDED_WORDS : S_SUGGEST_TITLE), 1, count);
    const int m = px(48), w = ui_W - 2 * m;
    int y = px(116) + px(26);
    y += text_draw_simple(tr(ex ? S_EXCLUDE_INTRO : S_SUGGEST_INTRO), FS.meta, TFONT_REGULAR, mx(m, w), y, w, 5,
                          align_start(), GFX_DARK);
    y += px(26);

    /* Words, then Add word. */
    count_pages();
    const int ch = px(76), gap = px(18);
    if (!store_words_count(kind)) {
        y += text_draw_simple(tr(ex ? S_NO_MUTED : S_NO_FOLLOWED), FS.button, TFONT_REGULAR, mx(m, w), y + px(8), w,
                              2, align_start(), GFX_DARK) +
             px(28);
    } else {
        int first = page_start(page), last = chips_page(first, y, 1);
        /* The rows used on this page (all of them when there are more pages). */
        int rows = pages_n > 1 ? chip_rows() : 1;
        if (pages_n == 1) {
            int lx = m, r = 0;
            for (int i = first; i < last; i++) {
                int cw = chip_w(store_word(kind, i));
                if (lx + cw > ui_W - m && lx > m) {
                    r++;
                    lx = m;
                }
                lx += cw + gap;
            }
            rows = r + 1;
        }
        y += rows * ch + (rows - 1) * gap + px(24);
    }
    int bh = px(96);
    if (pages_n > 1) {
        /* Small pager for the words, next to Add word. */
        int pw = px(300);
        draw_button(m, y, w - pw - px(20), bh, tr(S_ADD_WORD), BTN_OUTLINE, ACT_KEYWORD_ADD, 0);
        char pg[32];
        snprintf(pg, sizeof(pg), tr(S_PAGE_OF), page + 1, pages_n);
        int lx = m + w - pw;
        draw_button(lx, y, px(90), bh, i18n_rtl() ? "\xE2\x80\xBA" : "\xE2\x80\xB9", BTN_PLAIN, ACT_PAGE_PREV, 0);
        text_draw_dir(pg, FS.button, TFONT_REGULAR, mx(lx + px(90), pw - px(180)),
                      y + (bh - text_line_height(FS.button)) / 2, pw - px(180), 1, TALIGN_CENTER, GFX_BLACK, TDIR_LTR);
        draw_button(lx + pw - px(90), y, px(90), bh, i18n_rtl() ? "\xE2\x80\xB9" : "\xE2\x80\xBA", BTN_PLAIN,
                    ACT_PAGE_NEXT, 0);
    } else {
        draw_button(m, y, w, bh, tr(S_ADD_WORD), BTN_OUTLINE, ACT_KEYWORD_ADD, 0);
    }
    y += bh + px(36);
    if (!ex)
        draw_followed_choice(y);
}

static void on_word(const char *text, void *ud)
{
    (void)ud;
    if (!text || !*text)
        return;
    if (store_words_count(kind) >= STORE_MAX_KEYWORDS) {
        ui_message(tr(S_WORDS_FULL));
        return;
    }
    if (!store_add_word(kind, text)) {
        /* Only spaces add nothing silently; a repeated word says so. */
        int blank = 1;
        for (const char *p = text; *p && blank; p++)
            blank = *p == ' ' || *p == '\t' || *p == '\n';
        if (!blank)
            ui_message(tr(S_WORD_EXISTS));
        return;
    }
    store_save_settings();
    count_pages();
    page = pages_n - 1; /* show the new word */
    ui_refresh_screen(0);
}

void keywords_add_word(const char *text) { on_word(text, NULL); }

static void action(action_t a, int param)
{
    switch (a) {
    case ACT_KEYWORD_ADD:
        platform_text_input(tr(S_WORD_TITLE), "", 60, 0, on_word, NULL);
        break;
    case ACT_KEYWORD_REMOVE:
        store_remove_word(kind, param);
        store_save_settings();
        ui_refresh_screen(0);
        break;
    case ACT_SUGGEST_MODE:
        store_set_suggest_mode((suggest_mode_t)param);
        store_save_settings();
        ui_refresh_screen(0);
        break;
    case ACT_PAGE_PREV:
    case ACT_PAGE_NEXT: {
        int p = page + (a == ACT_PAGE_NEXT ? 1 : -1);
        if (p >= 0 && p < pages_n) {
            page = p;
            ui_refresh_screen(0);
        }
        break;
    }
    default:
        break;
    }
}

static void page_turn(int delta) { action(delta > 0 ? ACT_PAGE_NEXT : ACT_PAGE_PREV, 0); }

const screen_t screen_keywords = {enter, draw, action, page_turn};
