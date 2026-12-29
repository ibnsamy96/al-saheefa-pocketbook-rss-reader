/* PDF export > Header, footer and highlights, in two tabs:
 *   Header and footer  each item (title, source, dates, page number, app
 *                      name, website, book name, reading time, words) off,
 *                      in the header or in the footer; the header on the
 *                      first page too; rules under and over them;
 *   Highlights         off, shown, or shown with their notes.
 * Each change is saved at once. */
#include "store.h"
#include "ui_internal.h"

#include <stdio.h>
#include <string.h>

/* The items, in the order of the rows. */
static const hf_item_t items[HF_COUNT] = {HF_TITLE, HF_SOURCE, HF_DATE, HF_BOOK,  HF_PAGE,
                                          HF_APP,   HF_SITE,   HF_EXPORTED, HF_TIME, HF_WORDS};
static const str_id item_names[HF_COUNT] = {S_HF_TITLE, S_HF_SOURCE,   S_HF_DATE, S_HF_BOOK, S_HF_PAGE,
                                            S_HF_APP,   S_HF_SITE,     S_HF_EXPORTED, S_HF_TIME, S_HF_WORDS};
static const str_id place_names[3] = {S_HF_OFF, S_HF_IN_HEAD, S_HF_IN_FOOT};
static const str_id hl_names[3] = {S_HL_OFF, S_HL_SHOW, S_HL_NOTES};
static const str_id hl_hints[3] = {S_HL_OFF_HINT, S_HL_SHOW_HINT, S_HL_NOTES_HINT};
static int tab;

/* "Header: Article title, Source" from the items placed there. */
static void parts_line(char *buf, size_t n, str_id fmt, int hf, int place)
{
    char list[400] = "";
    for (int i = 0; i < HF_COUNT; i++) {
        size_t l = strlen(list);
        if (hf_place(hf, items[i]) == place && l < sizeof(list))
            snprintf(list + l, sizeof(list) - l, "%s%s", l ? tr(S_LIST_SEP) : "", tr(item_names[i]));
    }
    snprintf(buf, n, tr(fmt), list[0] ? list : tr(S_NOTHING));
}

void pdf_page_summary(char *buf, size_t n)
{
    char head[500], foot[500];
    parts_line(head, sizeof(head), S_PDF_HEADER_SUM, store_pdf_hf(), HF_HEAD);
    parts_line(foot, sizeof(foot), S_PDF_FOOTER_SUM, store_pdf_hf(), HF_FOOT);
    char hl[200];
    snprintf(hl, sizeof(hl), tr(S_PDF_HL_SUM), tr(hl_names[store_pdf_highlights()]));
    snprintf(buf, n, "%s\n%s\n%s", head, foot, hl);
}

/* An item's row: its name at the start, Off / Header / Footer at the end. */
static int item_row(int y, int i, int place)
{
    const int m = px(40), w = ui_W - 2 * m, rh = px(94), bw = px(158), bh = px(70);
    int segw = 3 * bw - 2 * px(3), lw = w - segw - px(20);
    int fs = FS.summary, lines = text_width(tr(item_names[i]), fs, TFONT_REGULAR) > lw ? 2 : 1;
    int lh = text_line_height(fs) * lines;
    text_draw_simple(tr(item_names[i]), fs, TFONT_REGULAR, mx(m, lw), y + (rh - lh) / 2, lw, 2, align_start(),
                     GFX_BLACK);
    for (int k = 0; k < 3; k++)
        draw_button(m + w - segw + k * (bw - px(3)), y + (rh - bh) / 2, bw, bh, tr(place_names[k]),
                    k == place ? BTN_FILLED : BTN_OUTLINE, ACT_PDF_HF, i * 4 + k);
    gfx_hline(m, y + rh - px(1), w, px(1), GFX_GRAY);
    return rh;
}

static void draw(void)
{
    draw_header(tr(S_PDF_PAGE_TITLE), 1, NULL);
    const int m = px(40), w = ui_W - 2 * m;
    int y = px(116) + px(22);
    int th = px(80), half = w / 2;
    draw_button(m, y, half, th, tr(S_TAB_HF), tab == 0 ? BTN_FILLED : BTN_OUTLINE, ACT_PDF_TAB, 0);
    draw_button(m + half - px(3), y, w - half + px(3), th, tr(S_TAB_HL), tab == 1 ? BTN_FILLED : BTN_OUTLINE,
                ACT_PDF_TAB, 1);
    y += th + px(16);
    int hf = store_pdf_hf();
    if (tab == 0) {
        for (int i = 0; i < HF_COUNT; i++)
            y += item_row(y, i, hf_place(hf, items[i]));
        y += px(8);
        y += draw_check_row_desc(y, tr(S_HF_FIRST), tr(S_HF_FIRST_D), (hf & HF_FIRST_PAGE) != 0, ACT_PDF_HF_FLAG,
                                 HF_FIRST_PAGE);
        draw_check_row(y, tr(S_HF_RULES), (hf & HF_RULES) != 0, ACT_PDF_HF_FLAG, HF_RULES);
    } else {
        int hl = store_pdf_highlights();
        y += px(14);
        y += draw_segmented(y, hl_names, 3, hl, ACT_PDF_HL) + px(20);
        text_draw_simple(tr(hl_hints[hl]), FS.small + px(1), TFONT_REGULAR, mx(m, w), y, w, 3, align_start(),
                         GFX_DARK);
    }
}

static void enter(void) { tab = 0; }

static void action(action_t a, int param)
{
    int hf = store_pdf_hf(), hl = store_pdf_highlights();
    if (a == ACT_PDF_TAB) {
        tab = param ? 1 : 0;
        ui_refresh_screen(0);
        return;
    }
    if (a == ACT_PDF_HF && param >= 0 && param / 4 < HF_COUNT)
        hf = hf_set(hf, items[param / 4], param % 4);
    else if (a == ACT_PDF_HF_FLAG)
        hf ^= param & (HF_FIRST_PAGE | HF_RULES);
    else if (a == ACT_PDF_HL)
        hl = param;
    else
        return;
    store_set_pdf_page(hf, hl);
    store_save_settings();
    ui_refresh_screen(0);
}

const screen_t screen_pdf_page = {enter, draw, action, NULL};
