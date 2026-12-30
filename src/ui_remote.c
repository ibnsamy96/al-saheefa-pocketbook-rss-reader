/* Remote control (the home bar): a small web page on the local network where
 * a phone manages sources, words and tags, checks feeds and downloads the
 * headlines it picks (lan.c, lan_api.c, remote_job.c, web/phone.html).
 *
 * The page runs only while this screen is open. Leaving the screen, the app
 * going to the background or closing, Wi-Fi going away, or 15 minutes with
 * nothing from the phone all stop it: the socket is closed, a check or
 * download from the phone stops (what was downloaded stays), and the reader
 * may sleep again. Wi-Fi itself is left on, as after Check feeds. */
#include "lan.h"
#include "lan_api.h"
#include "platform.h"
#include "prefs.h"
#include "remote_job.h"
#include "store.h"
#include "ui.h"
#include "ui_internal.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define TICK_MS 150
#define IDLE_S (15 * 60)
#define LOG_LINES 4

static int running;
static char address[96];      /* http://ip:port/token/ */
static str_id why = S_COUNT;  /* why it stopped (S_COUNT: by the user or not yet started) */
static time_t started, ip_checked;
static char log_[LOG_LINES][160];
static int nlog;
static const char *fixed_ip; /* tests: a made-up address, and no server */
static char job_line[160];   /* a check or download from the phone, while it runs */
static const char *fixed_job; /* tests: a job line, without a job */
static time_t job_drawn;
static int stopping;

static void tick(void);

/* The reader's colors as the page shows them: background, text and the
 * three tones between them, as the screen mixes them (ui_apply_theme). */
static void theme_colors(uint32_t out[5])
{
    uint32_t bg, fg;
    if (prefs_theme_mode() == THEME_CUSTOM) {
        bg = prefs_custom_bg_rgb();
        fg = prefs_custom_fg_rgb();
    } else {
        int b, f;
        ui_theme_colors(&b, &f);
        bg = (uint32_t)b * 0x010101u;
        fg = (uint32_t)f * 0x010101u;
    }
    static const int tone[3] = {GFX_DARK, GFX_GRAY, GFX_LIGHT};
    out[0] = bg;
    out[1] = fg;
    for (int t = 0; t < 3; t++) {
        uint32_t o = 0;
        for (int sh = 16; sh >= 0; sh -= 8) {
            int f = (int)(fg >> sh & 255), k = (int)(bg >> sh & 255);
            o |= (uint32_t)(f + (k - f) * tone[t] / 255) << sh;
        }
        out[2 + t] = o;
    }
}

static void add_log(const char *line)
{
    if (nlog == LOG_LINES) {
        memmove(log_[0], log_[1], sizeof(log_[0]) * (LOG_LINES - 1));
        nlog--;
    }
    snprintf(log_[nlog++], sizeof(log_[0]), "%s", line);
}

/* A change came from the phone. */
static void on_change(const char *line, int sources_changed)
{
    if (line)
        add_log(line);
    if (sources_changed)
        list_reset();
    if (!stopping && ui_current() == SCR_REMOTE && !ui_dialog_active())
        ui_refresh_screen(0);
}

static void stop(str_id reason)
{
    if (!running)
        return;
    lan_stop();
    running = 0;
    why = reason;
    /* A check or download from the phone stops with the page; what was
     * downloaded stays. Its line goes to the log; then its headlines go. */
    stopping = 1;
    if (remote_job_running() && remote_job_stop_wait(5000) != 0)
        fprintf(stderr, "rssreader: phone page: the check didn't stop in time\n");
    lan_api_tick();
    remote_job_drop();
    stopping = 0;
    job_line[0] = 0;
    platform_keep_awake(0);
    fprintf(stderr, "rssreader: phone page stopped (%s)\n",
            reason == S_PHONE_WHY_IDLE   ? "idle"
            : reason == S_PHONE_WHY_WIFI ? "wifi lost"
            : reason == S_PHONE_WHY_AWAY ? "app left"
                                         : "stopped");
}

static void start(void)
{
    stop(S_COUNT);
    why = S_COUNT;
    address[0] = 0;
    char ip[64];
    if (fixed_ip) { /* screenshots: no network, no server */
        snprintf(address, sizeof(address), "http://%s:%d/k7q2mx9a/", fixed_ip, LAN_PORT);
        running = 1;
        return;
    }
    if (platform_connect() != 0) {
        why = S_NO_CONNECTION;
        return;
    }
    if (lan_local_ip(ip, sizeof(ip)) != 0) {
        why = S_PHONE_NO_IP;
        return;
    }
    char token[9], fonts[1100], probe[1200];
    lan_token(token, 8);
    lan_api_set_token(token);
    /* The app's own fonts (installed next to the app, as the reader uses them). */
    snprintf(fonts, sizeof(fonts), "%s/fonts", store_dir());
    lan_api_set_fonts(fonts);
    snprintf(probe, sizeof(probe), "%s/IBMPlexSansArabic-Regular.ttf", fonts);
    if (!file_exists(probe))
        fprintf(stderr, "rssreader: phone page: no fonts in %s, the phone uses its own\n", fonts);
    uint32_t colors[5];
    theme_colors(colors);
    lan_api_set_theme(colors);
    lan_api_set_notify(on_change);
    remote_job_set_runner(platform_run_async);
    int port = lan_start(LAN_PORT, lan_api_handle, NULL);
    if (port < 0) {
        why = S_PHONE_NO_PORT;
        fprintf(stderr, "rssreader: phone page: no free port from %d\n", LAN_PORT);
        return;
    }
    snprintf(address, sizeof(address), "http://%s:%d/%s/", ip, port, token);
    running = 1;
    started = ip_checked = time(NULL);
    platform_keep_awake(1);
    fprintf(stderr, "rssreader: phone page at %s:%d\n", ip, port);
    platform_timer(TICK_MS, tick);
}

/* "Checking feeds: 3 / 8" while a check or download from the phone runs;
 * redrawn when it changes, at most once a second (e-ink). */
static void update_job_line(void)
{
    char line[160] = "";
    if (remote_job_running()) {
        sync_row_t *rows;
        int n, finished, done = 0;
        sync_result_t res;
        remote_job_status(&rows, &n, &finished, &res);
        for (int i = 0; i < n; i++)
            done += rows[i].state >= SS_DONE;
        free(rows);
        snprintf(line, sizeof(line), "%s: %d / %d",
                 tr(remote_job_kind() == JOB_DOWNLOAD ? S_DOWNLOADING : S_REFRESHING), done, n);
    }
    time_t now = time(NULL);
    if (strcmp(line, job_line) && (now != job_drawn || !line[0])) {
        snprintf(job_line, sizeof(job_line), "%s", line);
        job_drawn = now;
        if (ui_current() == SCR_REMOTE && !ui_dialog_active())
            ui_refresh_screen(0);
    }
}

static void tick(void)
{
    if (!running || fixed_ip)
        return;
    if (ui_current() != SCR_REMOTE) { /* left without remote_leave: never keep it open */
        stop(S_COUNT);
        return;
    }
    for (int k = 0; k < 4 && running && lan_poll(0) == 1; k++)
        ;
    if (!running)
        return;
    lan_api_tick();
    update_job_line();
    time_t now = time(NULL), last = lan_api_last_request();
    if (now - (last > started ? last : started) >= IDLE_S) {
        stop(S_PHONE_WHY_IDLE);
        ui_refresh_screen(1);
        return;
    }
    if (now - ip_checked >= 5) {
        char ip[64];
        ip_checked = now;
        if (lan_local_ip(ip, sizeof(ip)) != 0 || !strstr(address, ip)) {
            stop(S_PHONE_WHY_WIFI);
            ui_refresh_screen(1);
            return;
        }
    }
    platform_timer(TICK_MS, tick);
}

void remote_leave(void) { stop(S_COUNT); }

void remote_network_lost(void)
{
    if (!running)
        return;
    stop(S_PHONE_WHY_WIFI);
    if (ui_current() == SCR_REMOTE)
        ui_refresh_screen(1);
}

void ui_network_lost(void) { remote_network_lost(); }

void remote_app_away(void)
{
    if (running)
        stop(S_PHONE_WHY_AWAY);
}

int remote_running(void) { return running; }

void remote_test_address(const char *ip) { fixed_ip = ip; }

void remote_test_stop(str_id reason)
{
    running = 0;
    why = reason;
}

void remote_test_log(const char *line) { add_log(line); }

void remote_test_job(const char *line) { fixed_job = line; }

/* ---- the screen */

static void enter(void)
{
    nlog = 0;
    start();
}

static int paragraph(const char *t, int y, int size, font_style_t st, uint8_t c, int lines)
{
    const int m = px(56), w = ui_W - 2 * m;
    return y + text_draw_simple(t, size, st, mx(m, w), y, w, lines, align_start(), c);
}

static void draw(void)
{
    draw_header(tr(S_PHONE), 1, NULL);
    const int m = px(56), w = ui_W - 2 * m, bh = px(110);
    int y = px(116) + px(30);
    int by = ui_H - px(50) - bh;

    if (running) {
        int side = draw_qr_code(address, y, px(470));
        y += (side > 0 ? side : 0) + px(18);
        /* The address, to type: always left to right, large. */
        y += text_draw_dir(address, FS.field, TFONT_BOLD, mx(m, w), y, w, 2, TALIGN_CENTER, GFX_BLACK, TDIR_LTR);
        y += px(30);
        static const str_id steps[3] = {S_PHONE_STEP1, S_PHONE_STEP2, S_PHONE_STEP3};
        for (int i = 0; i < 3; i++) {
            char line[400];
            snprintf(line, sizeof(line), "%d.  %s", i + 1, tr(steps[i]));
            y = paragraph(line, y, FS.small + px(1), TFONT_REGULAR, GFX_BLACK, 2) + px(8);
        }
    } else {
        y += px(40);
        y = paragraph(tr(S_PHONE_STOPPED), y, FS.title_list, TFONT_BOLD, GFX_BLACK, 2) + px(16);
        if (why != S_COUNT)
            y = paragraph(tr(why), y, FS.summary, TFONT_REGULAR, GFX_DARK, 3) + px(16);
        y += px(24);
    }

    /* The hotspot note, in a frame. */
    y += px(14);
    {
        const int pad = px(24);
        int th = text_line_height(FS.small + px(1)) * 3;
        text_layout_t *l = text_layout(tr(S_PHONE_HOTSPOT), FS.small + px(1), TFONT_REGULAR, w - 2 * pad, 5, TDIR_AUTO, 100);
        if (l) {
            th = text_layout_height(l, 0, text_layout_lines(l));
            text_layout_free(l);
        }
        gfx_frame(m, y, w, th + 2 * pad, px(3), GFX_BLACK);
        text_draw_simple(tr(S_PHONE_HOTSPOT), FS.small + px(1), TFONT_REGULAR, mx(m + pad, w - 2 * pad), y + pad,
                         w - 2 * pad, 5, align_start(), GFX_BLACK);
        y += th + 2 * pad + px(28);
    }

    if (running) {
        y = paragraph(tr(S_PHONE_CHANGES), y, FS.label, TFONT_BOLD, GFX_DARK, 1) + px(8);
        const char *job = fixed_job ? fixed_job : job_line;
        if (*job)
            y = paragraph(job, y, FS.small + px(1), TFONT_BOLD, GFX_BLACK, 1) + px(6);
        if (!nlog && !*job)
            paragraph(tr(S_PHONE_NONE_YET), y, FS.small + px(1), TFONT_REGULAR, GFX_DARK, 1);
        int lh = text_line_height(FS.small + px(1)) + px(6);
        for (int i = nlog - 1; i >= 0 && y + lh <= by - px(70); i--)
            y = paragraph(log_[i], y, FS.small + px(1), TFONT_REGULAR, GFX_BLACK, 1) + px(6);
        text_draw_simple(tr(S_PHONE_AWAKE), FS.small, TFONT_REGULAR, mx(m, w), by - px(62), w, 2, align_start(),
                         GFX_DARK);
    }
    draw_button(m, by, w, bh, tr(running ? S_STOP : S_PHONE_START), running ? BTN_OUTLINE : BTN_FILLED,
                ACT_FORM_OK, 0);
}

static void action(action_t a, int param)
{
    (void)param;
    if (a != ACT_FORM_OK)
        return;
    if (running)
        stop(S_COUNT);
    else
        start();
    ui_refresh_screen(1);
}

const screen_t screen_remote = {enter, draw, action, NULL};
