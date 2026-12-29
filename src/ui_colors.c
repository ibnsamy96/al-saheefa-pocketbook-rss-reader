/* Settings > Appearance > Custom colors: the papers (five a row) and the
 * text colors (four a row), each a swatch with its name. Swatches show
 * their real color on color readers and their gray on the others; the
 * chosen one is framed thick. A warning shows when the pair is hard to
 * read. Every change applies at once. */
#include "icons.h"
#include "prefs.h"
#include "store.h"
#include "ui_internal.h"

#include <stdlib.h>
#include <string.h>

static const str_id bg_names[PREFS_BG_COLORS] = {S_C_WHITE, S_C_CREAM,    S_C_SEPIA, S_C_MINT,  S_C_LBLUE,
                                                 S_C_ROSE,  S_C_LAVENDER, S_C_LGRAY, S_C_DGRAY, S_C_BLACK};
static const str_id fg_names[PREFS_FG_COLORS] = {S_C_BLACK,  S_C_DGRAY,    S_C_BROWN, S_C_NAVY,
                                                 S_C_DGREEN, S_C_BURGUNDY, S_C_LGRAY, S_C_WHITE};

const char *ui_color_name(int fg, uint32_t rgb)
{
    const uint32_t *list = fg ? prefs_fg_colors : prefs_bg_colors;
    int n = fg ? PREFS_FG_COLORS : PREFS_BG_COLORS;
    for (int i = 0; i < n; i++)
        if (list[i] == rgb)
            return tr(fg ? fg_names[i] : bg_names[i]);
    return tr(S_THEME_CUSTOM); /* a gray from an older version that is not in the list */
}

/* A swatch: its gray drawn as a picture (the theme's mapping leaves it
 * alone), and its color for color screens. */
void ui_swatch(int x, int y, int w, int h, uint32_t rgb)
{
    uint8_t *buf = malloc((size_t)w * h);
    if (!buf)
        return;
    memset(buf, prefs_rgb_gray(rgb), (size_t)w * h);
    draw_gray(x, y, w, h, buf);
    free(buf);
    gfx_color_rect(x, y, w, h, rgb);
}

/* A grid of swatches; returns its height. */
static int draw_grid(int y, const uint32_t *list, const str_id *names, int n, int cols, uint32_t cur, action_t act)
{
    const int m = px(48), w = ui_W - 2 * m, s = px(70);
    int cw = w / cols, lh = text_line_height(FS.small), rh = s + px(12) + 2 * lh + px(22);
    for (int i = 0; i < n; i++) {
        int cx = m + (i % cols) * cw, ry = y + (i / cols) * rh, sx = mx(cx + (cw - s) / 2, s);
        int on = list[i] == cur;
        ui_swatch(sx, ry, s, s, list[i]);
        /* the frame stays outside the swatch, so its color shows whole */
        gfx_frame(sx - px(on ? 9 : 2), ry - px(on ? 9 : 2), s + px(on ? 18 : 4), s + px(on ? 18 : 4),
                  px(on ? 5 : 2), GFX_BLACK);
        text_draw_simple(tr(names[i]), FS.small, on ? TFONT_BOLD : TFONT_REGULAR, mx(cx, cw), ry + s + px(14), cw,
                         2, TALIGN_CENTER, on ? GFX_BLACK : GFX_DARK);
        hit_add(mx(cx, cw), ry - px(10), cw, rh, act, i);
    }
    return ((n + cols - 1) / cols) * rh;
}

static void draw_label(const char *text, int y)
{
    const int m = px(48);
    text_draw_simple(text, FS.label, TFONT_BOLD, mx(m, ui_W - 2 * m), y, ui_W - 2 * m, 1, align_start(), GFX_DARK);
}

static void draw(void)
{
    draw_header(tr(S_THEME_CUSTOM), 1, NULL);
    const int m = px(48), w = ui_W - 2 * m;
    int y = px(116) + px(34);
    draw_label(tr(S_BACKGROUND), y);
    y += text_line_height(FS.label) + px(26);
    y += draw_grid(y, prefs_bg_colors, bg_names, PREFS_BG_COLORS, 5, prefs_custom_bg_rgb(), ACT_CUSTOM_BG);
    y += px(10);
    draw_label(tr(S_TEXT_COLOR), y);
    y += text_line_height(FS.label) + px(26);
    y += draw_grid(y, prefs_fg_colors, fg_names, PREFS_FG_COLORS, 4, prefs_custom_fg_rgb(), ACT_CUSTOM_FG);
    y += px(6);
    if (!prefs_rgb_readable(prefs_custom_bg_rgb(), prefs_custom_fg_rgb())) {
        const int is = px(36);
        icon_draw(ICON_WARNING, mx(m, is), y, is, GFX_BLACK);
        y += text_draw_simple(tr(S_COLORS_CLOSE_NOTE), FS.meta, TFONT_BOLD, mx(m + is + px(16), w - is - px(16)), y,
                              w - is - px(16), 2, align_start(), GFX_BLACK);
        y += px(18);
    }
    if (!gfx_color_screen())
        text_draw_simple(tr(S_COLORS_HINT), FS.meta, TFONT_REGULAR, mx(m, w), y, w, 3, align_start(), GFX_DARK);
}

static void action(action_t a, int param)
{
    switch (a) {
    case ACT_CUSTOM_BG:
    case ACT_CUSTOM_FG: {
        uint32_t bg = prefs_custom_bg_rgb(), fg = prefs_custom_fg_rgb();
        if (a == ACT_CUSTOM_BG && param >= 0 && param < PREFS_BG_COLORS)
            bg = prefs_bg_colors[param];
        else if (a == ACT_CUSTOM_FG && param >= 0 && param < PREFS_FG_COLORS)
            fg = prefs_fg_colors[param];
        if (prefs_set_custom_rgb(bg, fg)) {
            ui_message(tr(S_COLORS_SAME));
            break;
        }
        if (prefs_theme_mode() != THEME_CUSTOM)
            prefs_set_theme_mode(THEME_CUSTOM);
        ui_apply_theme();
        store_save_settings();
        ui_refresh_screen(1);
        if (!prefs_rgb_readable(bg, fg))
            ui_message(tr(S_COLORS_CLOSE_WARN)); /* applied all the same */
        break;
    }
    default:
        break;
    }
}

const screen_t screen_colors = {NULL, draw, action, NULL};
