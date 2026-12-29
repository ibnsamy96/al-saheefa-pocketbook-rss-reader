/* 1.4 data: stars, reading position, excluded words, preferences, notes and
 * reading statistics. */
#include "cJSON.h"
#include "export.h"
#include "check.h"
#include "notes.h"
#include "prefs.h"
#include "stats.h"
#include "store.h"
#include "tags.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static article_t mk(const char *seed, const char *src, int64_t date)
{
    article_t a;
    memset(&a, 0, sizeof(a));
    hash_hex(seed, a.id);
    a.source_url = (char *)src;
    a.source_name = "S";
    a.title = (char *)seed;
    a.link = "https://x/";
    a.summary = "sum";
    a.date = date;
    a.words = -1;
    return a;
}

static void test_articles(const char *dir)
{
    CHECK(store_init(dir) == 0);
    const char *src = "https://a.example/rss";
    CHECK(store_add_source("A", src) == SRC_ADDED);
    for (int i = 0; i < 6; i++) {
        char seed[16];
        snprintf(seed, sizeof(seed), "art%d", i);
        article_t a = mk(seed, src, 1000 + i);
        CHECK(store_add_article(&a, "one two three") == 0);
    }
    /* Newest first: index 5 is art0, the oldest. */
    int oldest = store_article_count() - 1;
    store_set_starred(oldest, 1);
    store_set_position(0, 120, 40);
    store_set_position(0, 30, 20); /* progress keeps the furthest */
    store_set_last_read(0, 5555);
    store_set_read(1, 1);
    CHECK(store_article(0)->pos == 30 && store_article(0)->progress == 40);
    CHECK(store_article(1)->progress == 100);
    store_set_read(1, 0);
    CHECK(store_article(1)->progress == 100); /* unread keeps the position */
    char starred_id[17];
    memcpy(starred_id, store_article(oldest)->id, 17);
    /* Star filter */
    store_set_filter_star(FILTER_STAR_ONLY);
    CHECK(store_filter_active());
    CHECK(store_article_matches(oldest) && !store_article_matches(0));
    store_set_filter_star(FILTER_STAR_NOT);
    CHECK(!store_article_matches(oldest) && store_article_matches(0));
    store_save_index();
    store_save_sources();
    store_save_settings();
    store_shutdown();
    CHECK(store_init(dir) == 0);
    CHECK(store_filter_star() == FILTER_STAR_NOT);
    store_set_filter_star(FILTER_STAR_ALL);
    CHECK(!store_filter_active());
    int k = store_find_article(starred_id);
    CHECK(k >= 0 && store_article(k)->starred);
    CHECK(store_article(0)->pos == 30 && store_article(0)->progress == 40 && store_article(0)->last_read == 5555);
    /* Pruning to 2 per source keeps the starred one too, without counting it. */
    store_set_source_max(0, 2);
    store_prune();
    CHECK(store_article_count() == 3);
    CHECK(store_find_article(starred_id) >= 0);
    store_shutdown();
}

static void test_excluded(const char *dir)
{
    CHECK(store_init(dir) == 0);
    CHECK(store_words_count(KW_EXCLUDE) == 0);
    CHECK(store_add_word(KW_EXCLUDE, " Football ") == 1);
    CHECK(store_add_word(KW_EXCLUDE, "football") == 0);
    CHECK(store_add_word(KW_SUGGEST, "football") == 1); /* separate lists */
    CHECK(store_title_excluded("FOOTBALL scores"));
    CHECK(!store_title_excluded("Weather"));
    /* Arabic: كرة القدم, matched with hamza and diacritics folded */
    CHECK(store_add_word(KW_EXCLUDE, "\xD8\xA7\xD9\x84\xD8\xA3\xD9\x87\xD9\x84\xD9\x8A") == 1); /* الأهلي */
    CHECK(store_title_excluded("\xD9\x81\xD9\x88\xD8\xB2 \xD8\xA7\xD9\x84\xD8\xA7\xD9\x87\xD9\x84\xD9\x8A")); /* فوز الاهلي */
    store_save_settings();
    store_shutdown();
    CHECK(store_words_count(KW_EXCLUDE) == 0);
    CHECK(store_init(dir) == 0);
    CHECK(store_words_count(KW_EXCLUDE) == 2 && store_words_count(KW_SUGGEST) == 1);
    CHECK_STR(store_word(KW_EXCLUDE, 0), "Football");
    store_remove_word(KW_EXCLUDE, 0);
    CHECK(!store_title_excluded("football"));
    store_shutdown();
}

static void test_prefs(const char *dir)
{
    CHECK(store_init(dir) == 0);
    /* Defaults (also for 1.3 settings without these keys) */
    CHECK(prefs_theme_mode() == THEME_DEVICE && prefs_reading_flags() == 0);
    CHECK(prefs_reading()->body == 100 && prefs_reading()->align == ALIGN_START);
    CHECK(!prefs_zen() && prefs_notes_view() == NOTES_BY_ARTICLE);
    CHECK(prefs_set_custom_colors(200, 200) == -1); /* the same gray: nothing visible */
    CHECK(prefs_set_custom_colors(255, 0xCC) == 0);  /* close: allowed, with a warning */
    CHECK(prefs_custom_bg() == 255 && prefs_custom_fg() == 0xCC && !prefs_colors_readable(255, 0xCC));
    CHECK(prefs_set_custom_colors(0, 0xDD) == 0);
    prefs_set_theme_mode(THEME_CUSTOM);
    /* Each mode alone has the values it had when modes were exclusive (2.4.0). */
    {
        static const reading_prefs_t old[4] = {
            {100, 100, 100, 100, 100, 100, 108, 100, 100, ALIGN_START, 0, 0, 0},
            {100, 100, 100, 100, 100, 100, 112, 100, 100, ALIGN_START, 0, 0, 1},
            {100, 104, 100, 100, 100, 100, 165, 140, 160, ALIGN_START, 6, 35, 0},
            {140, 140, 130, 130, 125, 120, 150, 130, 110, ALIGN_START, 0, 0, 0}};
        static const int fl[4] = {0, RF_CONTRAST, RF_EASY, RF_LARGE};
        for (int i = 0; i < 4; i++) {
            reading_prefs_t v = prefs_flags_values(fl[i]);
            CHECK(!memcmp(&v, &old[i], sizeof(v)));
            prefs_set_reading(&old[i]); /* saved 2.4.0 values keep their mode */
            CHECK(prefs_reading_flags() == fl[i]);
        }
    }
    prefs_set_reading_flags(RF_EASY);
    CHECK(prefs_reading()->line == 165 && prefs_reading()->word == 35);
    reading_prefs_t r = *prefs_reading();
    r.body = 120;
    prefs_set_reading(&r);
    CHECK(prefs_reading_flags() == RF_CUSTOM);
    /* Combined: large sizes, easy spacing, bold letters; found again from the values. */
    prefs_set_reading_flags(RF_LARGE | RF_EASY | RF_CONTRAST);
    CHECK(prefs_reading()->body == 140 && prefs_reading()->line == 165 && prefs_reading()->bold == 1);
    CHECK(prefs_reading()->letter == 6 && prefs_reading()->title == 140);
    r = *prefs_reading();
    prefs_set_reading(&r);
    CHECK(prefs_reading_flags() == (RF_LARGE | RF_EASY | RF_CONTRAST));
    prefs_set_reading_flags(RF_LARGE | RF_CONTRAST);
    CHECK(prefs_reading()->line == 150 && prefs_reading()->bold == 1 && prefs_reading_flags() == (RF_LARGE | RF_CONTRAST));
    for (int f = 0; f <= RF_ALL; f++) /* every combination is different */
        for (int g = f + 1; g <= RF_ALL; g++) {
            reading_prefs_t a = prefs_flags_values(f), b = prefs_flags_values(g);
            CHECK(memcmp(&a, &b, sizeof(a)) != 0);
        }
    r = prefs_flags_values(RF_LARGE);
    prefs_set_reading(&r);
    CHECK(prefs_reading_flags() == RF_LARGE); /* values equal to a mode are that mode */
    r.body = 9999;
    r.line = 1;
    prefs_set_reading(&r);
    CHECK(prefs_reading()->body == READ_SIZE_MAX && prefs_reading()->line == 100);
    prefs_set_zen(1);
    prefs_set_notes_view(NOTES_ALL);
    notes_export_prefs_t e = {NEXP_MD, NGROUP_DATE, 0, 0};
    prefs_set_notes_export(&e);
    CHECK(prefs_notes_export()->include == NINC_QUOTES); /* never nothing */
    store_save_settings();
    store_shutdown();
    CHECK(prefs_theme_mode() == THEME_DEVICE);
    CHECK(store_init(dir) == 0);
    CHECK(prefs_theme_mode() == THEME_CUSTOM && prefs_custom_bg() == 0 && prefs_custom_fg() == 0xDD);
    CHECK(prefs_reading()->body == READ_SIZE_MAX && prefs_reading_flags() == RF_CUSTOM);
    CHECK(prefs_zen() && prefs_notes_view() == NOTES_ALL);
    CHECK(prefs_notes_export()->format == NEXP_MD && prefs_notes_export()->group == NGROUP_DATE);
    /* The colors (2.7.0): kept as colors, with their grays for older versions. */
    CHECK(prefs_set_custom_rgb(0xE2F0E4, 0x1E4630) == 0 && prefs_custom_bg() == 234);
    CHECK(prefs_set_custom_rgb(0x1F3355, 0x1F3355) == -1);
    CHECK(prefs_rgb_readable(0xE2F0E4, 0x1E4630) && prefs_rgb_readable(0xF1E4C8, 0x4A3524));
    CHECK(!prefs_rgb_readable(0xFFFFFF, 0xCCCCCC) && !prefs_rgb_readable(0x444444, 0x000000));
    for (int i = 0; i < PREFS_BG_COLORS; i++) /* each paper has a readable text color */
    {
        int ok = 0;
        for (int j = 0; j < PREFS_FG_COLORS; j++)
            ok |= prefs_rgb_readable(prefs_bg_colors[i], prefs_fg_colors[j]);
        CHECK(ok);
    }
    store_save_settings();
    store_shutdown();
    CHECK(store_init(dir) == 0);
    CHECK(prefs_custom_bg_rgb() == 0xE2F0E4 && prefs_custom_fg_rgb() == 0x1E4630);
    store_shutdown();
    {
        /* Settings from before 2.7.0: grays only, read as gray colors. */
        char path[1100];
        snprintf(path, sizeof(path), "%s/settings.json", dir);
        CHECK(file_write_safe(path, "{\"theme\":{\"mode\":\"custom\",\"bg\":204,\"fg\":68}}", 44) == 0);
        CHECK(store_init(dir) == 0);
        CHECK(prefs_custom_bg_rgb() == 0xCCCCCC && prefs_custom_fg_rgb() == 0x444444 && prefs_custom_bg() == 204);
        store_shutdown();
    }
}

/* export.c saves files there; only the text exports are tested here. */
const char *platform_storage_root(void);
const char *platform_storage_root(void) { return "/tmp"; }

static void test_notes(const char *dir)
{
    CHECK(store_init(dir) == 0);
    const char *src = "https://n.example/rss";
    store_add_source("N", src);
    article_t a = mk("noted", src, 2000);
    a.title = "A noted article";
    CHECK(store_add_article(&a, "Hello wonderful world") == 0);
    CHECK(notes_add(a.id, 6, 15, "wonderful", NULL) == 0);
    CHECK(notes_add(a.id, 0, 5, "Hello", "a greeting") == 1);
    CHECK(notes_add(a.id, 5, 5, "x", NULL) == -1);     /* empty range */
    CHECK(notes_add("0000000000000000", 0, 1, "x", NULL) == -1); /* unknown article */
    CHECK(notes_add(a.id, 0, 1, "", NULL) == -1);
    int wn;
    CHECK(notes_count_for(a.id, &wn) == 2 && wn == 1);
    const note_t *n = notes_get(1);
    CHECK_STR(n->note, "a greeting");
    CHECK(n->created > 0 && n->edited == 0);
    CHECK_STR(n->article_title, "A noted article");
    notes_set_note(0, "  ");
    CHECK(notes_get(0)->note != NULL); /* kept as typed (trimmed by the UI) */
    notes_set_note(0, "");
    CHECK(notes_get(0)->note == NULL && notes_get(0)->edited > 0);
    char id1[17];
    memcpy(id1, notes_get(1)->id, 17);
    CHECK(strcmp(notes_get(0)->id, id1) != 0);
    /* Text and Markdown exports: in text order inside an article, with the
     * parts asked for. */
    {
        int all[2] = {0, 1};
        char *md = export_notes_text(all, 2, 1, NGROUP_ARTICLE, 1, NINC_QUOTES | NINC_NOTES | NINC_SOURCE);
        CHECK(md && strstr(md, "## A noted article") && strstr(md, "> Hello") && strstr(md, "> wonderful"));
        CHECK(md && strstr(md, "> Hello") < strstr(md, "> wonderful"));
        CHECK(md && strstr(md, "a greeting") && strstr(md, "<https://"));
        free(md);
        char *txt = export_notes_text(all, 2, 0, NGROUP_NONE, 1, NINC_NOTES);
        CHECK(txt && !strstr(txt, "wonderful") && strstr(txt, "a greeting") && !strstr(txt, "=="));
        free(txt);
    }
    CHECK(notes_save() == 0);
    /* Deleting the article keeps its notes. */
    char *ids[1] = {a.id};
    store_delete_articles(ids, 1);
    CHECK(notes_count() == 2 && notes_article_deleted(notes_get(0)));
    store_shutdown();
    CHECK(notes_count() == 0);
    CHECK(store_init(dir) == 0);
    CHECK(notes_count() == 2);
    int k = notes_find(id1);
    CHECK(k >= 0 && !strcmp(notes_get(k)->quote, "Hello") && notes_get(k)->start == 0 && notes_get(k)->end == 5);
    CHECK_STR(notes_get(k)->article_title, "A noted article");
    CHECK(notes_article_deleted(notes_get(k)));
    notes_remove(k);
    CHECK(notes_count() == 1 && notes_find(id1) < 0);
    notes_remove(7);
    CHECK(notes_count() == 1);
    store_shutdown();
}

static time_t at(int y, int m, int d, int h)
{
    struct tm tm;
    memset(&tm, 0, sizeof(tm));
    tm.tm_year = y - 1900;
    tm.tm_mon = m - 1;
    tm.tm_mday = d;
    tm.tm_hour = h;
    tm.tm_isdst = -1;
    return mktime(&tm);
}

static void test_stats(const char *dir)
{
    CHECK(store_init(dir) == 0);
    stats_summary_t s;
    time_t now = at(2026, 12, 24, 21);
    stats_compute(&s, now);
    CHECK(s.total_sec == 0 && s.streak == 0 && s.wpm == 0);
    /* Read on Dec 20, 21 (a two-day run), then 23 and 24 (the current streak). */
    stats_page_view("aaaaaaaaaaaaaaaa", "srcA", 120, at(2026, 12, 20, 8));
    stats_page_view("aaaaaaaaaaaaaaaa", "srcA", 9999, at(2026, 12, 21, 8)); /* capped */
    stats_page_view("bbbbbbbbbbbbbbbb", "srcB", 60, at(2026, 12, 23, 22));
    stats_page_view("bbbbbbbbbbbbbbbb", "srcB", 240, at(2026, 12, 24, 22));
    stats_opened("aaaaaaaaaaaaaaaa", "srcA", "Source A", at(2026, 12, 20, 8));
    stats_opened("bbbbbbbbbbbbbbbb", "srcB", "Source B", at(2026, 12, 23, 22));
    stats_finished("aaaaaaaaaaaaaaaa", "srcA", "Long read", 840, at(2026, 12, 21, 9));
    stats_finished("aaaaaaaaaaaaaaaa", "srcA", "Long read", 9999, at(2026, 12, 22, 9)); /* once only */
    stats_page_view("aaaaaaaaaaaaaaaa", "srcA", 0, now); /* nothing */
    stats_downloaded(5, 2, at(2026, 12, 24, 7));
    stats_deleted(3);
    stats_compute(&s, now);
    CHECK(s.total_sec == 120 + STATS_PAGE_CAP + 60 + 240);
    CHECK(s.today_sec == 240);
    CHECK(s.week_sec == s.total_sec);
    CHECK(s.reading_days == 4 && s.streak == 2 && s.best_streak == 2);
    CHECK(s.last14[13] == 240 && s.last14[12] == 60 && s.last14[11] == 0 && s.last14[9] == 120);
    CHECK(s.hours[8] == 120 + STATS_PAGE_CAP && s.hours[22] == 300);
    CHECK(s.opened == 2 && s.finished == 1);
    CHECK(s.words_read == 840 && s.wpm == 840 * 60 / (120 + STATS_PAGE_CAP));
    CHECK(s.longest_words == 840 && !strcmp(s.longest_id, "aaaaaaaaaaaaaaaa"));
    CHECK(s.longest_title && !strcmp(s.longest_title, "Long read"));
    CHECK(stats_source_count() == 2 && !strcmp(stats_source_label("srcA"), "Source A"));
    stats_source_name("srcB", "Source B renamed");
    CHECK(!strcmp(stats_source_label("srcB"), "Source B renamed"));
    CHECK(stats_source_label("nowhere") == NULL);
    CHECK(s.downloaded == 5 && s.suggested_downloaded == 2 && s.deleted == 3 && s.downloads12[11] == 5);
    CHECK(stats_source_seconds("srcB") == 300 && stats_source_finished("srcA") == 1);
    CHECK(stats_article_seconds("bbbbbbbbbbbbbbbb") == 300);
    /* A week later without reading: the streak is gone, the best stays. */
    stats_compute(&s, at(2027, 1, 2, 12));
    CHECK(s.streak == 0 && s.best_streak == 2 && s.week_sec == 0);
    CHECK(stats_save() == 0);
    store_shutdown();
    CHECK(store_init(dir) == 0);
    stats_compute(&s, now);
    CHECK(s.total_sec == 120 + STATS_PAGE_CAP + 60 + 240 && s.streak == 2 && s.finished == 1 && s.deleted == 3);
    CHECK(s.weekdays[4] == 240); /* Dec 24 2026 is a Thursday */
    /* Kept across a restart: names, the longest title. */
    CHECK(s.longest_title && !strcmp(s.longest_title, "Long read"));
    CHECK(!strcmp(stats_source_label("srcB"), "Source B renamed"));
    /* The log's cap: old articles fold into their source; totals don't shrink. */
    int fin0 = s.finished;
    int64_t words0 = s.words_read;
    for (int i = 0; i < 3100; i++) {
        char id[17];
        snprintf(id, sizeof(id), "c%015d", i);
        stats_page_view(id, "srcC", 10, at(2026, 12, 24, 10));
        if (i < 50)
            stats_finished(id, "srcC", NULL, 100, at(2026, 12, 24, 10));
    }
    CHECK(stats_source_seconds("srcC") == 31000 && stats_source_finished("srcC") == 50);
    CHECK(stats_source_seconds("srcA") == 120 + STATS_PAGE_CAP && stats_source_finished("srcA") == 1);
    stats_compute(&s, now);
    CHECK(s.finished == fin0 + 50 && s.words_read == words0 + 5000);
    CHECK(s.longest_words == 840); /* srcA's article left the log, still the longest */
    CHECK(stats_save() == 0);
    store_shutdown();
    CHECK(store_init(dir) == 0);
    CHECK(stats_source_seconds("srcC") == 31000 && stats_source_finished("srcA") == 1);
    stats_compute(&s, now);
    CHECK(s.finished == fin0 + 50 && s.longest_title && !strcmp(s.longest_title, "Long read"));
    store_shutdown();
}

static char *tmpdir(void)
{
    static char d[64];
    snprintf(d, sizeof(d), "/tmp/pbrss-data-XXXXXX");
    return mkdtemp(d) ? d : NULL;
}

static void test_tags(const char *dir)
{
    CHECK(store_init(dir) == 0);
    CHECK(tags_count() == 0);
    int football = 0, news = 0, x = 0;
    CHECK(tags_add("  Football ", TAG_GREEN, &football) == TAG_OK && football == 1);
    CHECK(tags_add("football", TAG_RED, &x) == TAG_DUPLICATE);
    CHECK(tags_add("   ", TAG_RED, &x) == TAG_EMPTY);
    CHECK(tags_add("\xD8\xA3\xD8\xAE\xD8\xA8\xD8\xA7\xD8\xB1", TAG_BLUE, &news) == TAG_OK); /* أخبار */
    CHECK(tags_add("\xD8\xA7\xD8\xAE\xD8\xA8\xD8\xA7\xD8\xB1", TAG_BLUE, &x) == TAG_DUPLICATE); /* اخبار */
    CHECK_STR(tags_by_id(football)->name, "Football");
    CHECK(tags_rename(football, "Sport") == TAG_OK && !strcmp(tags_by_id(football)->name, "Sport"));
    CHECK(tags_rename(football, "\xD8\xA7\xD8\xAE\xD8\xA8\xD8\xA7\xD8\xB1") == TAG_DUPLICATE);
    CHECK(tags_set_color(news, TAG_TEAL) == TAG_OK);
    char longname[200];
    memset(longname, 'a', 60);
    longname[60] = 0;
    int lid = 0;
    CHECK(tags_add(longname, TAG_GRAY, &lid) == TAG_OK && strlen(tags_by_id(lid)->name) == TAG_NAME_MAX);
    tags_delete(lid);
    for (int i = tags_count(); i < TAGS_MAX; i++) {
        char nm[16];
        snprintf(nm, sizeof(nm), "t%d", i);
        CHECK(tags_add(nm, TAG_GRAY, &x) == TAG_OK);
    }
    CHECK(tags_add("one more", TAG_GRAY, &x) == TAG_TOO_MANY);
    while (tags_count() > 2) /* keep Sport and news */
        for (int i = 0; i < tags_count(); i++)
            if (tags_get(i)->id != football && tags_get(i)->id != news) {
                tags_delete(tags_get(i)->id);
                break;
            }
    CHECK(tag_color_from_key("teal") == TAG_TEAL && tag_color_from_key("nope") == TAG_GRAY);

    /* Articles and sources. */
    const char *src = "https://t.example/rss", *src2 = "https://u.example/rss";
    store_add_source("T", src);
    store_add_source("U", src2);
    article_t a = mk("tagged-1", src, 1000), b = mk("tagged-2", src, 2000), c = mk("other", src2, 3000);
    CHECK(store_add_article(&a, "x") == 0 && store_add_article(&b, "y") == 0);
    int ia = store_find_article(a.id);
    CHECK(store_article_set_tag(ia, football, 1) == 1);
    CHECK(store_article_set_tag(ia, football, 1) == 0); /* already */
    CHECK(store_article_set_tag(ia, news, 1) == 1 && store_article(ia)->ntags == 2);
    CHECK(store_tag_article_count(football) == 1);
    /* A source's tag: new articles get it; existing ones only when asked. */
    store_set_source_tag(1, news);
    CHECK(store_add_article(&c, "z") == 0);
    CHECK(store_article_has_tag(store_find_article(c.id), news));
    CHECK(!store_article_has_tag(store_find_article(b.id), news));
    CHECK(store_tag_source_articles(src, news) == 1); /* b; a had it */
    CHECK(store_article_has_tag(store_find_article(b.id), news));
    store_set_source_tag(0, 999); /* no such tag */
    CHECK(store_source(0)->tag == 0);
    /* Filters: any of, No tag, with the other filters. */
    int ib = store_find_article(b.id), ic = store_find_article(c.id);
    store_article_set_tag(ib, news, 0);
    int ft[1] = {football};
    store_set_filter_tags(ft, 1, 0);
    CHECK(store_filter_active() && store_article_matches(store_find_article(a.id)) && !store_article_matches(ic));
    store_set_filter_tags(ft, 1, 1);
    CHECK(store_article_matches(ib) && !store_article_matches(ic));
    store_set_filter(FILTER_READ_UNREAD, NULL, 0);
    store_set_read(store_find_article(a.id), 1);
    CHECK(!store_article_matches(store_find_article(a.id)));
    store_set_filter(FILTER_READ_ALL, NULL, 0);
    CHECK(tags_save() == 0 && store_save_index() == 0 && store_save_sources() == 0 && store_save_settings() == 0);
    store_shutdown();

    /* Everything comes back. */
    CHECK(store_init(dir) == 0);
    CHECK(tags_count() == 2 && tags_by_id(news) && tags_by_id(news)->color == TAG_TEAL);
    CHECK(store_article_has_tag(store_find_article(a.id), football));
    CHECK(store_source(1)->tag == news);
    CHECK(store_filter_has_tag(football) && store_filter_untagged());
    /* Deleting a tag takes it off everything; its id isn't reused. */
    tags_delete(football);
    CHECK(!store_article_has_tag(store_find_article(a.id), football) && store_tag_article_count(football) == 0);
    CHECK(!store_filter_has_tag(football) && store_filter_untagged());
    tags_delete(news);
    CHECK(store_source(1)->tag == 0);
    CHECK(tags_add("Fresh", TAG_RED, &x) == TAG_OK && x > news);
    tags_save();
    store_save_index();
    store_shutdown();
    CHECK(store_init(dir) == 0);
    CHECK(tags_count() == 1 && store_article(0)->ntags == 0);
    store_shutdown();
}

/* The user's example: 5 starred, 3 hand-tagged and 2 other articles, a
 * maximum of 10, then 10 newer ones: the 2 others go, 18 stay. Tags from the
 * source don't protect; notes outlive their article. */
static void test_max_articles(const char *dir)
{
    CHECK(store_init(dir) == 0);
    const char *src = "https://m.example/rss";
    CHECK(store_add_source("M", src) == SRC_ADDED);
    int hand = 0, auto_tag = 0;
    CHECK(tags_add("Keep", TAG_RED, &hand) == TAG_OK);
    CHECK(tags_add("Feed", TAG_BLUE, &auto_tag) == TAG_OK);
    store_set_source_tag(0, auto_tag);
    char other_id[17] = "";
    for (int i = 0; i < 10; i++) {
        char seed[16];
        snprintf(seed, sizeof(seed), "old%d", i);
        article_t a = mk(seed, src, 1000 + i);
        CHECK(store_add_article(&a, "text of the article") == 0);
        int k = store_find_article(a.id);
        CHECK(store_article_has_tag(k, auto_tag) && !store_article_hand_tagged(k));
        if (i < 5)
            store_set_starred(k, 1);
        else if (i < 8)
            store_article_set_tag(k, hand, 1);
        else
            memcpy(other_id, a.id, 17);
    }
    CHECK(notes_add(other_id, 0, 4, "text", "a note") >= 0);
    store_set_source_max(0, 10);
    CHECK(store_source_max(0) == 10);
    CHECK(store_source_over_max(0, 10) == 0);
    store_prune();
    CHECK(store_article_count() == 10); /* 2 others, under the maximum */
    for (int i = 0; i < 10; i++) {
        char seed[16];
        snprintf(seed, sizeof(seed), "new%d", i);
        article_t a = mk(seed, src, 5000 + i);
        CHECK(store_add_article(&a, "newer text") == 0);
    }
    CHECK(store_source_over_max(0, 10) == 2);
    store_prune();
    CHECK(store_article_count() == 18);
    CHECK(store_find_article(other_id) < 0);
    CHECK(notes_count() == 1 && notes_article_deleted(notes_get(0)));

    /* Adding the source's tag by hand makes it a hand tag; saved and loaded. */
    int k = store_find_article(mk("new0", src, 0).id);
    store_article_set_tag(k, auto_tag, 1);
    CHECK(store_article_hand_tagged(k));
    store_set_source_max(0, 99999);
    CHECK(store_source_max(0) == STORE_MAX_ARTICLES_LIMIT);
    store_set_source_max(0, 10);
    store_save_index();
    store_save_sources();
    tags_save();
    store_shutdown();
    CHECK(store_init(dir) == 0);
    CHECK(store_source_max(0) == 10);
    k = store_find_article(mk("new0", src, 0).id);
    CHECK(k >= 0 && store_article_hand_tagged(k));
    k = store_find_article(mk("new1", src, 0).id);
    CHECK(k >= 0 && store_article_has_tag(k, auto_tag) && !store_article_hand_tagged(k));
    store_shutdown();

    /* Data saved before 1.6.0 has no auto_tags: the source's own tag counts
     * as automatic, any other tag as added by hand. */
    char p[600];
    snprintf(p, sizeof(p), "%s/articles/index.json", dir);
    char json[1200];
    snprintf(json, sizeof(json),
             "{\"articles\":[{\"id\":\"%s\",\"source_url\":\"%s\",\"title\":\"x\",\"tags\":[%d]},"
             "{\"id\":\"%s\",\"source_url\":\"%s\",\"title\":\"y\",\"tags\":[%d,%d]}]}",
             mk("m1", src, 0).id, src, auto_tag, mk("m2", src, 0).id, src, auto_tag, hand);
    file_write(p, json, strlen(json));
    CHECK(store_init(dir) == 0);
    CHECK(!store_article_hand_tagged(store_find_article(mk("m1", src, 0).id)));
    CHECK(store_article_hand_tagged(store_find_article(mk("m2", src, 0).id)));
    store_shutdown();
}

int main(void)
{
    setenv("TZ", "UTC", 1);
    tzset();
    char *d;
    char cmd[128];
#define RUN(fn)                                                                                    \
    if ((d = tmpdir())) {                                                                          \
        fn(d);                                                                                     \
        snprintf(cmd, sizeof(cmd), "rm -rf '%s'", d);                                              \
        if (system(cmd)) {                                                                         \
        }                                                                                          \
    }
    RUN(test_articles);
    RUN(test_excluded);
    RUN(test_prefs);
    RUN(test_notes);
    RUN(test_stats);
    RUN(test_tags);
    RUN(test_max_articles);
    CHECK_DONE();
}
