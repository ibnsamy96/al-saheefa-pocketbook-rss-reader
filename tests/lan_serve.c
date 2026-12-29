/* lan_serve: the phone page on the PC, over a data folder (for trying the
 * page in a browser and for its screenshots).
 *   lan_serve <data-dir> <fonts-dir> <en|ar> <bg-rrggbb> <fg-rrggbb> [port]
 * The token is "demo1234": http://127.0.0.1:<port>/demo1234/ */
#include "i18n.h"
#include "lan.h"
#include "lan_api.h"
#include "store.h"
#include "tags.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

static volatile sig_atomic_t quit;
static void on_signal(int s) { (void)s; quit = 1; }

static void on_change(const char *line, int changed)
{
    printf("change: %s%s\n", line ? line : "(answer)", changed ? " [sources]" : "");
    fflush(stdout);
}

int main(int argc, char **argv)
{
    if (argc < 6) {
        fprintf(stderr, "usage: lan_serve <data-dir> <fonts-dir> <en|ar> <bg> <fg> [port]\n");
        return 2;
    }
    i18n_set_lang(i18n_from_code(argv[3]));
    if (store_init(argv[1])) {
        fprintf(stderr, "lan_serve: can't open %s\n", argv[1]);
        return 1;
    }
    if (getenv("LAN_DEMO_TAGS") && tags_count() == 0 && store_source_count() >= 3) {
        /* Screenshots: two tags, a source turned off, a maximum. */
        int a = 0, b = 0;
        int ar = i18n_lang() == LANG_AR;
        tags_add(ar ? "العالم" : "World", TAG_BLUE, &a);
        tags_add(ar ? "تقنية" : "Tech", TAG_GREEN, &b);
        tags_save();
        store_set_source_tag(0, a);
        store_set_source_tag(1, b);
        store_set_source_max(1, 50);
        store_set_source_disabled(2, 1);
        store_save_sources();
    }
    uint32_t bg = (uint32_t)strtoul(argv[4], NULL, 16), fg = (uint32_t)strtoul(argv[5], NULL, 16);
    static const int tone[3] = {0x55, 0xAA, 0xDD}; /* GFX_DARK, GFX_GRAY, GFX_LIGHT */
    uint32_t c[5] = {bg, fg, 0, 0, 0};
    for (int t = 0; t < 3; t++)
        for (int sh = 16; sh >= 0; sh -= 8) {
            int f = (int)(fg >> sh & 255), k = (int)(bg >> sh & 255);
            c[2 + t] |= (uint32_t)(f + (k - f) * tone[t] / 255) << sh;
        }
    lan_api_set_theme(c);
    lan_api_set_token("demo1234");
    lan_api_set_fonts(argv[2]);
    lan_api_set_notify(on_change);
    int port = lan_start(argc > 6 ? atoi(argv[6]) : LAN_PORT, lan_api_handle, NULL);
    if (port < 0) {
        fprintf(stderr, "lan_serve: no free port\n");
        return 1;
    }
    printf("http://127.0.0.1:%d/demo1234/\n", port);
    fflush(stdout);
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    while (!quit)
        lan_poll(500);
    lan_stop();
    store_shutdown();
    return 0;
}
