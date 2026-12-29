#include "book.h"

#include "i18n.h"
#include "store.h"
#include "tags.h"
#include "text.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

static int64_t when(const article_t *a) { return a->date ? a->date : a->fetched; }

static const char *title_of(const article_t *a) { return a->title ? a->title : ""; }
static const char *source_of(const article_t *a) { return a->source_name ? a->source_name : ""; }

typedef struct {
    int idx, pos; /* the article, and its place in the chosen order */
    book_sort_t sort;
} item_t;

static int cmp_items(const item_t *x, const item_t *y)
{
    const article_t *a = store_article(x->idx), *b = store_article(y->idx);
    int c = 0;
    if (a && b)
        switch (x->sort) {
        case BS_NEWEST:
            c = when(a) < when(b) ? 1 : when(a) > when(b) ? -1 : 0;
            break;
        case BS_OLDEST:
            c = when(a) < when(b) ? -1 : when(a) > when(b) ? 1 : 0;
            break;
        case BS_SOURCE:
            c = strcasecmp(source_of(a), source_of(b));
            break;
        case BS_TITLE:
            c = strcasecmp(title_of(a), title_of(b));
            break;
        case BS_SHORTEST: {
            int wa = a->words < 0 ? 1 << 30 : a->words, wb = b->words < 0 ? 1 << 30 : b->words;
            c = wa < wb ? -1 : wa > wb;
            break;
        }
        default:
            break;
        }
    return c ? c : x->pos - y->pos; /* stable */
}

static int cmp_qsort(const void *x, const void *y) { return cmp_items(x, y); }

/* The local day, as a number of days, of t. */
static long day_of(int64_t t, struct tm *tm)
{
    time_t tt = (time_t)t;
    localtime_r(&tt, tm);
    return (long)tm->tm_year * 400 + tm->tm_yday;
}

/* The group's key (for telling groups apart) and name of article a. */
static void group_key(const article_t *a, book_group_t group, char *key, size_t kn, char *name, size_t nn)
{
    struct tm tm;
    key[0] = name[0] = 0;
    if (!a)
        return;
    switch (group) {
    case BG_TAG: {
        const tag_t *t = a->ntags ? tags_by_id(a->tags[0]) : NULL;
        snprintf(key, kn, "%d", t ? t->id : 0);
        snprintf(name, nn, "%s", t ? t->name : tr(S_BOOK_GROUP_OTHER));
        break;
    }
    case BG_SOURCE:
        snprintf(key, kn, "%s", a->source_url ? a->source_url : source_of(a));
        snprintf(name, nn, "%s", *source_of(a) ? source_of(a) : tr(S_BOOK_GROUP_OTHER));
        break;
    case BG_DAY:
        snprintf(key, kn, "%ld", day_of(when(a), &tm));
        snprintf(name, nn, "%d %s %d", tm.tm_mday, tr_month_full(tm.tm_mon), tm.tm_year + 1900);
        break;
    case BG_WEEK: {
        /* The week from Monday: its first day names it. */
        day_of(when(a), &tm);
        int back = (tm.tm_wday + 6) % 7;
        time_t monday = (time_t)when(a) - (time_t)back * 86400;
        struct tm mt;
        localtime_r(&monday, &mt);
        snprintf(key, kn, "%d-%d", mt.tm_year, mt.tm_yday);
        char day[64];
        snprintf(day, sizeof(day), "%d %s %d", mt.tm_mday, tr_month_full(mt.tm_mon), mt.tm_year + 1900);
        snprintf(name, nn, tr(S_BOOK_GROUP_WEEK), day);
        break;
    }
    case BG_MONTH:
        day_of(when(a), &tm);
        snprintf(key, kn, "%d-%d", tm.tm_year, tm.tm_mon);
        snprintf(name, nn, "%s %d", tr_month_full(tm.tm_mon), tm.tm_year + 1900);
        break;
    case BG_LANG: {
        int ar = text_is_rtl(*title_of(a) ? title_of(a) : a->summary ? a->summary : "");
        snprintf(key, kn, "%d", ar);
        snprintf(name, nn, "%s", tr(ar ? S_BOOK_GROUP_ARABIC : S_BOOK_GROUP_OTHER_LANG));
        break;
    }
    default:
        break;
    }
}

void book_arrange(const int *chosen, int n, book_sort_t sort, book_group_t group, int *out, book_groups_t *g)
{
    if (g)
        memset(g, 0, sizeof(*g));
    if (n <= 0)
        return;
    item_t *it = malloc(sizeof(item_t) * (size_t)n);
    if (!it) {
        memcpy(out, chosen, sizeof(int) * (size_t)n);
        return;
    }
    for (int i = 0; i < n; i++)
        it[i] = (item_t){chosen[i], i, sort};
    if (sort != BS_CHOSEN)
        qsort(it, (size_t)n, sizeof(item_t), cmp_qsort);
    if (group == BG_NONE || !g) {
        for (int i = 0; i < n; i++)
            out[i] = it[i].idx;
        free(it);
        return;
    }
    /* Each article's group, numbered in the order the groups first come. */
    char (*keys)[BOOK_GROUP_NAME] = malloc(sizeof(*keys) * (size_t)n);
    char (*names)[BOOK_GROUP_NAME] = malloc(sizeof(*names) * (size_t)n);
    int *gid = malloc(sizeof(int) * (size_t)n), ng = 0;
    if (!keys || !names || !gid) {
        for (int i = 0; i < n; i++)
            out[i] = it[i].idx;
        free(keys), free(names), free(gid), free(it);
        return;
    }
    for (int i = 0; i < n; i++) {
        char key[BOOK_GROUP_NAME], name[BOOK_GROUP_NAME];
        group_key(store_article(it[i].idx), group, key, sizeof(key), name, sizeof(name));
        int k = 0;
        while (k < ng && strcmp(keys[k], key))
            k++;
        if (k == ng) {
            memcpy(keys[ng], key, sizeof(key));
            memcpy(names[ng], name, sizeof(name));
            ng++;
        }
        gid[i] = k;
    }
    g->n = ng;
    g->start = malloc(sizeof(int) * (size_t)(ng + 1));
    g->name = malloc(sizeof(*g->name) * (size_t)ng);
    int o = 0;
    for (int k = 0; k < ng; k++) {
        if (g->start)
            g->start[k] = o;
        if (g->name)
            memcpy(g->name[k], names[k], sizeof(names[k]));
        for (int i = 0; i < n; i++)
            if (gid[i] == k)
                out[o++] = it[i].idx;
    }
    if (g->start)
        g->start[ng] = n;
    if (!g->start || !g->name)
        book_groups_free(g);
    free(keys), free(names), free(gid), free(it);
}

void book_groups_free(book_groups_t *g)
{
    if (!g)
        return;
    free(g->start);
    free(g->name);
    memset(g, 0, sizeof(*g));
}

int book_group_of(const book_groups_t *g, int i)
{
    if (!g || g->n <= 0 || !g->start)
        return -1;
    for (int k = 0; k < g->n; k++)
        if (i >= g->start[k] && i < g->start[k + 1])
            return k;
    return -1;
}

int book_move(int *out, int n, const book_groups_t *g, int i, int dir)
{
    int j = i + (dir < 0 ? -1 : 1);
    if (i < 0 || i >= n || j < 0 || j >= n || book_group_of(g, i) != book_group_of(g, j))
        return i;
    int t = out[i];
    out[i] = out[j];
    out[j] = t;
    return j;
}
