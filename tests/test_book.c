/* A book's order: sorts, groups, moving inside a group. */
#include "book.h"
#include "check.h"
#include "i18n.h"
#include "store.h"
#include "tags.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DAY 86400
#define T0 1798761600 /* Friday 1 Jan 2027, 00:00 UTC */

static void add(const char *id, const char *title, const char *source, int64_t date, const char *body)
{
    article_t a;
    memset(&a, 0, sizeof(a));
    snprintf(a.id, sizeof(a.id), "%s", id);
    char url[100];
    snprintf(url, sizeof(url), "https://%s.example/feed", source);
    a.source_url = url;
    a.source_name = (char *)source;
    a.title = (char *)title;
    a.link = "https://example.com/x";
    a.summary = "";
    a.date = date;
    CHECK(store_add_article(&a, body) == 0);
}

static int pos_of(const int *out, int n, int idx)
{
    for (int i = 0; i < n; i++)
        if (out[i] == idx)
            return i;
    return -1;
}

int main(void)
{
    char dir[] = "/tmp/pbrss-book-XXXXXX";
    if (!mkdtemp(dir))
        return 1;
    setenv("TZ", "UTC", 1);
    CHECK(store_init(dir) == 0);
    /* a: Mon 4 Jan, b: Fri 1 Jan, c: Tue 5 Jan, d: Fri 1 Jan (Arabic), e: 2 Feb */
    add("000000000000000a", "Bananas", "Zeta", T0 + 3 * DAY, "one two three four");
    add("000000000000000b", "apples", "Alpha", T0 + 3600, "one two");
    add("000000000000000c", "Cherries", "Zeta", T0 + 4 * DAY, "one two three four five six");
    add("000000000000000d", "\xD8\xAA\xD9\x85\xD8\xB1" /* تمر */, "Alpha", T0 + 7200, "one");
    add("000000000000000e", "Dates", "Mid", T0 + 32 * DAY, "one two three");
    /* Indexes move as articles are added: found once all are in. */
    int a = store_find_article("000000000000000a"), b = store_find_article("000000000000000b"),
        c = store_find_article("000000000000000c"), d = store_find_article("000000000000000d"),
        e = store_find_article("000000000000000e");
    int tag;
    CHECK(tags_add("Fruit", TAG_RED, &tag) == TAG_OK);
    store_article_set_tag(c, tag, 1);
    store_article_set_tag(e, tag, 1);
    int chosen[5] = {a, b, c, d, e}, out[5];

    book_arrange(chosen, 5, BS_CHOSEN, BG_NONE, out, NULL);
    CHECK(!memcmp(out, chosen, sizeof(out)));
    book_arrange(chosen, 5, BS_NEWEST, BG_NONE, out, NULL);
    CHECK(out[0] == e && out[1] == c && out[2] == a && out[3] == d && out[4] == b);
    book_arrange(chosen, 5, BS_OLDEST, BG_NONE, out, NULL);
    CHECK(out[0] == b && out[1] == d && out[4] == e);
    book_arrange(chosen, 5, BS_SOURCE, BG_NONE, out, NULL);
    CHECK(out[0] == b && out[1] == d && out[2] == e && out[3] == a && out[4] == c); /* stable in a source */
    book_arrange(chosen, 5, BS_TITLE, BG_NONE, out, NULL);
    CHECK(out[0] == b && out[1] == a && out[2] == c && out[3] == e); /* case ignored */
    book_arrange(chosen, 5, BS_SHORTEST, BG_NONE, out, NULL);
    CHECK(out[0] == d && out[1] == b && out[2] == e && out[3] == a && out[4] == c);

    book_groups_t g;
    /* By source, as chosen: Zeta first (a comes first), then Alpha, then Mid. */
    book_arrange(chosen, 5, BS_CHOSEN, BG_SOURCE, out, &g);
    CHECK(g.n == 3);
    CHECK_STR(g.name[0], "Zeta");
    CHECK_STR(g.name[1], "Alpha");
    CHECK_STR(g.name[2], "Mid");
    CHECK(g.start[0] == 0 && g.start[1] == 2 && g.start[2] == 4 && g.start[3] == 5);
    CHECK(out[0] == a && out[1] == c && out[2] == b && out[3] == d && out[4] == e);
    CHECK(book_group_of(&g, 3) == 1);
    /* Moving stays inside the group. */
    CHECK(book_move(out, 5, &g, 1, 1) == 1); /* c is Zeta's last */
    CHECK(book_move(out, 5, &g, 3, -1) == 2);
    CHECK(out[2] == d && out[3] == b);
    CHECK(book_move(out, 5, &g, 0, -1) == 0);
    book_groups_free(&g);

    /* By tag: the first tag, "Other" without one; newest first inside. */
    book_arrange(chosen, 5, BS_NEWEST, BG_TAG, out, &g);
    CHECK(g.n == 2);
    CHECK_STR(g.name[0], "Fruit");
    CHECK_STR(g.name[1], "Other");
    CHECK(out[0] == e && out[1] == c && out[2] == a && out[3] == d && out[4] == b);
    book_groups_free(&g);

    /* By day, week (from Monday) and month. */
    book_arrange(chosen, 5, BS_OLDEST, BG_DAY, out, &g);
    CHECK(g.n == 4);
    CHECK_STR(g.name[0], "1 January 2027");
    book_groups_free(&g);
    book_arrange(chosen, 5, BS_OLDEST, BG_WEEK, out, &g);
    CHECK(g.n == 3);
    CHECK_STR(g.name[0], "Week of 28 December 2026");
    CHECK_STR(g.name[1], "Week of 4 January 2027");
    CHECK(pos_of(out, 5, a) < pos_of(out, 5, c));
    book_groups_free(&g);
    book_arrange(chosen, 5, BS_OLDEST, BG_MONTH, out, &g);
    CHECK(g.n == 2);
    CHECK_STR(g.name[1], "February 2027");
    CHECK(out[4] == e);
    book_groups_free(&g);

    /* By language. */
    book_arrange(chosen, 5, BS_CHOSEN, BG_LANG, out, &g);
    CHECK(g.n == 2);
    CHECK_STR(g.name[0], "In other languages");
    CHECK_STR(g.name[1], "In Arabic");
    CHECK(out[4] == d);
    book_groups_free(&g);

    /* No grouping: no groups. */
    book_arrange(chosen, 5, BS_TITLE, BG_NONE, out, &g);
    CHECK(g.n == 0 && book_group_of(&g, 0) == -1);
    store_shutdown();
    char cmd[200];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s'", dir);
    if (system(cmd)) {
    }
    CHECK_DONE();
}
