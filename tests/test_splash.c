/* The splash draws the app's names before the reader's fonts are scanned:
 * only the name's own fonts are loaded (src/main_device.c, init_app). */
#include "brand.h"
#include "check.h"
#include "gfx.h"
#include "text.h"

static int dark_pixels(int y0, int y1)
{
    const canvas_t *c = gfx_screen();
    int n = 0;
    for (int y = y0; y < y1; y++)
        for (int x = 0; x < c->w; x++)
            n += c->px[y * c->w + x] < 128;
    return n;
}

int main(void)
{
    CHECK(gfx_init(1072, 1448) == 0 && text_init() == 0);
    CHECK(brand_load("fonts/brand") == 0); /* run from the source folder */
    gfx_clear(GFX_WHITE);
    brand_draw_middle(BRAND_NAME_EN, 140, 0, 500, 1072, TALIGN_CENTER, GFX_BLACK);
    brand_draw_middle(BRAND_NAME_AR, 70, 0, 900, 1072, TALIGN_CENTER, GFX_BLACK);
    CHECK(dark_pixels(380, 620) > 5000); /* the Latin name */
    CHECK(dark_pixels(820, 980) > 1000); /* the Arabic name */
    CHECK(dark_pixels(0, 300) == 0);
    CHECK_DONE();
}
