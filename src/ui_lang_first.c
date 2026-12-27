/* The first start: before the tour, the reader chooses the app's language.
 * Both names of the app, the question in both languages, and two large
 * buttons; the reader's own language is the filled one. The Back key keeps
 * English. Skipped when no font has Arabic letters (src/ui_guide.c). */
#include "brand.h"
#include "platform.h"
#include "store.h"
#include "ui_internal.h"

#include <string.h>

static void draw(void)
{
    const int m = px(72), w = ui_W - 2 * m;
    const char *rl = platform_reader_lang();
    int ar_hint = rl && !strncmp(rl, "ar", 2);
    /* The names, between rules, then the question in both languages. */
    int y = ui_H / 2 - px(520);
    gfx_hline(m, y, w, px(6), GFX_BLACK);
    y += px(6) + px(4);
    gfx_hline(m, y, w, px(2), GFX_BLACK);
    y += px(2) + px(30);
    y += brand_draw(BRAND_NAME_AR, px(120), m, y, w, TALIGN_CENTER, GFX_BLACK);
    y += brand_draw(BRAND_NAME_EN, px(66), m, y, w, TALIGN_CENTER, GFX_BLACK);
    y += px(28);
    gfx_hline(m, y, w, px(2), GFX_BLACK);
    y += px(80);
    /* Each line in its own language, whatever the interface language is. */
    y += text_draw_dir("Choose your language", FS.header, TFONT_BOLD, m, y, w, 1, TALIGN_CENTER, GFX_BLACK,
                       TDIR_LTR);
    y += px(10);
    y += text_draw_dir("\xD8\xA7\xD8\xAE\xD8\xAA\xD8\xB1 \xD9\x84\xD8\xBA\xD8\xAA\xD9\x83" /* اختر لغتك */, FS.header,
                       TFONT_BOLD, m, y, w, 1, TALIGN_CENTER, GFX_BLACK, TDIR_RTL);
    y += px(70);
    const int bh = px(130), gap = px(36);
    draw_button(m, y, w, bh, "English", ar_hint ? BTN_OUTLINE : BTN_FILLED, ACT_LANG_FIRST, LANG_EN);
    y += bh + gap;
    draw_button(m, y, w, bh, "\xD8\xA7\xD9\x84\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A\xD8\xA9" /* العربية */,
                ar_hint ? BTN_FILLED : BTN_OUTLINE, ACT_LANG_FIRST, LANG_AR);
    y += bh + px(40);
    text_draw_dir("You can change it later in Settings.", FS.meta, TFONT_REGULAR, m, y, w, 1, TALIGN_CENTER,
                  GFX_DARK, TDIR_LTR);
    y += text_line_height(FS.meta) + px(6);
    text_draw_dir("\xD9\x8A\xD9\x85\xD9\x83\xD9\x86\xD9\x83 \xD8\xAA\xD8\xBA\xD9\x8A\xD9\x8A\xD8\xB1\xD9\x87\xD8\xA7 "
                  "\xD9\x84\xD8\xA7\xD8\xAD\xD9\x82\xD9\x8B\xD8\xA7 \xD9\x85\xD9\x86 \xD8\xA7\xD9\x84\xD8\xA5\xD8\xB9"
                  "\xD8\xAF\xD8\xA7\xD8\xAF\xD8\xA7\xD8\xAA." /* يمكنك تغييرها لاحقًا من الإعدادات. */,
                  FS.meta, TFONT_REGULAR, m, y, w, 1, TALIGN_CENTER, GFX_DARK, TDIR_RTL);
}

void lang_first_choose(lang_t lang)
{
    store_set_lang(lang);
    store_save_settings();
    ui_apply_font_and_language();
    ui_open_screen(SCR_LIST);
    guide_start_welcome();
    ui_refresh_screen(1);
}

static void action(action_t a, int param)
{
    if (a == ACT_LANG_FIRST)
        lang_first_choose(param == LANG_AR ? LANG_AR : LANG_EN);
}

const screen_t screen_lang_first = {NULL, draw, action, NULL};
