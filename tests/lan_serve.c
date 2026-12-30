/* lan_serve: the phone page (Remote control) on the PC, over a data folder
 * (for trying the page in a browser and for its screenshots).
 *   lan_serve <data-dir> <fonts-dir> <en|ar> <bg-rrggbb> <fg-rrggbb> [port]
 * The token is "demo1234": http://127.0.0.1:<port>/demo1234/
 * LAN_DEMO_TAGS=1: two tags, a source turned off, a maximum.
 * LAN_DEMO_FEEDS=<base url>: sources at <base>/a.xml, b.xml and c.xml (a local
 * server), the others turned off, a followed and a muted word. */
#include "i18n.h"
#include "lan.h"
#include "lan_api.h"
#include "net.h"
#include "remote_job.h"
#include "srcedit.h"
#include "store.h"
#include "tags.h"

#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct job_arg {
    void (*fn)(void *);
    void *ud;
};
static void *job_thread(void *p)
{
    struct job_arg a = *(struct job_arg *)p;
    free(p);
    a.fn(a.ud);
    return NULL;
}
/* A check or download from the page: on a thread, as on the reader. */
static int run_async(void (*fn)(void *), void *ud)
{
    struct job_arg *a = malloc(sizeof(*a));
    pthread_t t;
    if (!a)
        return -1;
    a->fn = fn;
    a->ud = ud;
    if (pthread_create(&t, NULL, job_thread, a)) {
        free(a);
        return -1;
    }
    pthread_detach(t);
    return 0;
}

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
    const char *feeds = getenv("LAN_DEMO_FEEDS");
    if (feeds) {
        for (int i = 0; i < store_source_count(); i++)
            store_set_source_disabled(i, 1);
        static const char *const names[2][3] = {{"Harbor Daily", "Signal & Noise", "Field Notes"},
                                                {"\xD8\xB5\xD8\xAD\xD9\x8A\xD9\x81\xD8\xA9 \xD8\xA7\xD9\x84\xD9\x85\xD9\x8A\xD9\x86\xD8\xA7\xD8\xA1",
                                                 "\xD8\xA5\xD8\xB4\xD8\xA7\xD8\xB1\xD8\xA9",
                                                 "\xD8\xAF\xD9\x81\xD8\xAA\xD8\xB1 \xD8\xA7\xD9\x84\xD8\xAD\xD9\x82\xD9\x84"}};
        int ar = i18n_lang() == LANG_AR;
        for (int k = 0; k < 3; k++) {
            char url[300];
            snprintf(url, sizeof(url), "%s/%s%c.xml", feeds, ar ? "ar-" : "", 'a' + k);
            srcedit_add(names[ar][k], url, 0, 0);
        }
        store_save_sources();
        if (!store_words_count(KW_SUGGEST))
            store_add_word(KW_SUGGEST, ar ? "\xD8\xA7\xD9\x84\xD9\x85\xD9\x86\xD8\xA7\xD8\xAE" : "climate");
        if (!store_words_count(KW_EXCLUDE))
            store_add_word(KW_EXCLUDE, ar ? "\xD8\xA7\xD9\x84\xD8\xAF\xD9\x88\xD8\xB1\xD9\x8A" : "league");
        store_save_settings();
    }
    if (net_init("assets/cacert.pem"))
        fprintf(stderr, "lan_serve: no network, checks will fail\n");
    remote_job_set_runner(run_async);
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
    while (!quit) {
        lan_poll(100);
        lan_api_tick();
    }
    /* As the reader when the page closes: a check or download stops, what
     * was downloaded stays. */
    lan_stop();
    remote_job_stop_wait(5000);
    lan_api_tick();
    remote_job_drop();
    net_shutdown();
    store_shutdown();
    return 0;
}
