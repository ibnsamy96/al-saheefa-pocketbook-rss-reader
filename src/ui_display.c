/* Settings > Appearance: the colors (follow the device, light, dark or a
 * custom background and text) and the reading modes (presets of the
 * Reading values). Every change applies at once. */
#include "icons.h"
#include "platform.h"
#include "prefs.h"
#include "store.h"
#include "ui_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void draw_label(const char *text, int y)
{
    const int m = px(48);
    text_draw_simple(text, FS.label, TFONT_BOLD, mx(m, ui_W - 2 * m), y, ui_W - 2 * m, 1, align_start(), GFX_DARK);
}

/* The reading modes: options that can be combined, as check rows; none
 * ticked is the standard look. Custom (values changed in Reading) is a row
 * that opens Reading. */
static int draw_modes(int y)
{
    const int m = px(48), w = ui_W - 2 * m;
    int flags = prefs_reading_flags();
    y += text_draw_simple(tr(S_RM_HINT), FS.meta, TFONT_REGULAR, mx(m, w), y, w, 2, align_start(), GFX_DARK);
    y += px(4);
    static const str_id name[] = {S_RM_CONTRAST, S_RM_EASY, S_RM_LARGE};
    static const str_id desc[] = {S_RM_CONTRAST_D, S_RM_EASY_D, S_RM_LARGE_D};
    for (int i = 0; i < 3; i++)
        y += draw_check_row_desc(y, tr(name[i]), tr(desc[i]), flags != RF_CUSTOM && (flags & (1 << i)),
                                 ACT_READING_MODE, 1 << i);
    if (flags == RF_CUSTOM) {
        /* A filled band: the values were changed by hand. */
        int lt = text_line_height(FS.button), ld = text_line_height(FS.meta), h = lt + ld + px(40);
        y += px(10);
        gfx_frame(mx(m, w), y, w, h, px(4), GFX_BLACK);
        text_draw_simple(tr(S_RM_CUSTOM), FS.button, TFONT_BOLD, mx(m + px(24), w - px(48)), y + px(14), w - px(48),
                         1, align_start(), GFX_BLACK);
        text_draw_simple(tr(S_RM_CUSTOM_D), FS.meta, TFONT_REGULAR, mx(m + px(24), w - px(48)), y + px(20) + lt,
                         w - px(48), 2, align_start(), GFX_DARK);
        hit_add(mx(m, w), y, w, h, ACT_GOTO, SCR_READING);
        y += h;
    }
    return y;
}

static void draw(void)
{
    draw_header(tr(S_APPEARANCE), 1, NULL);
    const int m = px(48), w = ui_W - 2 * m;
    int y = px(116) + px(34);

    draw_label(tr(S_COLORS), y);
    y += text_line_height(FS.label) + px(16);
    {
        static const str_id names[] = {S_THEME_DEVICE, S_THEME_LIGHT, S_THEME_DARK, S_THEME_CUSTOM};
        int bh = px(92), gap = px(18), bw = (w - gap) / 2;
        theme_mode_t cur = prefs_theme_mode();
        for (int i = 0; i < 4; i++) {
            int bx = m + (i % 2) * (bw + gap), by = y + (i / 2) * (bh + gap);
            draw_button(bx, by, bw, bh, tr(names[i]), (int)cur == i ? BTN_FILLED : BTN_OUTLINE, ACT_THEME, i);
        }
        y += 2 * bh + gap + px(22);
        if (cur == THEME_DEVICE) {
            y += text_draw_simple(tr(platform_device_dark() ? S_DEVICE_NOW_DARK : S_DEVICE_NOW_LIGHT), FS.meta,
                                  TFONT_REGULAR, mx(m, w), y, w, 2, align_start(), GFX_DARK);
            y += px(18);
        } else if (cur == THEME_CUSTOM) {
            /* The colors chosen, as two swatches, and a row to their page. */
            char sum[160];
            snprintf(sum, sizeof(sum), tr(S_COLORS_SUMMARY), tr(S_BACKGROUND), ui_color_name(0, prefs_custom_bg_rgb()),
                     tr(S_TEXT_COLOR), ui_color_name(1, prefs_custom_fg_rgb()));
            int rh = px(118), s = px(44);
            draw_nav_row(y, rh, -1, tr(S_THEME_CUSTOM), sum, ACT_GOTO, SCR_COLORS);
            /* the two swatches before the chevron */
            int sx = ui_W - m - px(60) - 2 * s - px(12), sy = y + (rh - s) / 2;
            ui_swatch(mx(sx, s), sy, s, s, prefs_custom_bg_rgb());
            gfx_frame(mx(sx, s) - px(2), sy - px(2), s + px(4), s + px(4), px(2), GFX_BLACK);
            ui_swatch(mx(sx + s + px(12), s), sy, s, s, prefs_custom_fg_rgb());
            gfx_frame(mx(sx + s + px(12), s) - px(2), sy - px(2), s + px(4), s + px(4), px(2), GFX_BLACK);
            y += rh + px(18);
        }
    }
    y += draw_check_row(y, tr(S_INVERT_PICTURES), prefs_invert_pictures(), ACT_INVERT_PICS, 0);
    y += px(26);

    draw_label(tr(S_READING_MODE), y);
    y += text_line_height(FS.label) + px(4);
    draw_modes(y);
}

static void apply(int full)
{
    ui_apply_reading();
    ui_apply_theme();
    store_save_settings();
    ui_refresh_screen(full);
}

static void action(action_t a, int param)
{
    switch (a) {
    case ACT_THEME:
        if (param == THEME_CUSTOM && prefs_theme_mode() != THEME_CUSTOM) {
            /* Custom: the colors at once, then their page */
            prefs_set_theme_mode(THEME_CUSTOM);
            ui_apply_theme();
            store_save_settings();
            ui_goto(SCR_COLORS);
            break;
        }
        prefs_set_theme_mode((theme_mode_t)param);
        apply(1);
        break;
    case ACT_INVERT_PICS:
        prefs_set_invert_pictures(!prefs_invert_pictures());
        apply(0);
        break;
    case ACT_READING_MODE:
    {
        /* Tick or untick one mode; from Custom, start from the standard look. */
        int f = prefs_reading_flags();
        prefs_set_reading_flags(f == RF_CUSTOM ? param : f ^ param);
        apply(1);
    }
        break;
    case ACT_GOTO:
        ui_goto((screen_id)param);
        break;
    default:
        break;
    }
}

const screen_t screen_display = {NULL, draw, action, NULL};
