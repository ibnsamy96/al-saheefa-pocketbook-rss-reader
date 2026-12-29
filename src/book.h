/* book: the order of a book's articles. They are sorted (as chosen, newest
 * or oldest first, by source, by title, shortest first), then gathered in
 * groups (by tag, source, day, week, month or language) in the order each
 * group first comes; inside a group they keep the sorted order. The groups'
 * names become chapters, or headings in the contents, or nothing, as the
 * book's maker chooses. Pure: tested in tests/test_book.c. */
#ifndef BOOK_H
#define BOOK_H

typedef enum { BS_CHOSEN = 0, BS_NEWEST, BS_OLDEST, BS_SOURCE, BS_TITLE, BS_SHORTEST, BS_COUNT } book_sort_t;
typedef enum { BG_NONE = 0, BG_TAG, BG_SOURCE, BG_DAY, BG_WEEK, BG_MONTH, BG_LANG, BG_COUNT } book_group_t;
/* What a group's name is in the book. */
typedef enum { BC_PAGES = 0, BC_CONTENTS, BC_NONE, BC_COUNT } book_chapters_t;

#define BOOK_GROUP_NAME 120

typedef struct {
    int n;                         /* groups (0 without grouping) */
    int *start;                    /* group k is out[start[k]] .. out[start[k + 1] - 1] */
    char (*name)[BOOK_GROUP_NAME]; /* its name */
} book_groups_t;

/* Arranges the n article indexes (store_article) of chosen, in that order,
 * into out (n ints). g (may be NULL) gets the groups; free with
 * book_groups_free. Articles that are gone are kept where they are. */
void book_arrange(const int *chosen, int n, book_sort_t sort, book_group_t group, int *out, book_groups_t *g);
void book_groups_free(book_groups_t *g);

/* The group (0..g->n-1) of position i of out, or -1. */
int book_group_of(const book_groups_t *g, int i);

/* Moves out[i] one place earlier (dir -1) or later (1) inside its group;
 * returns the new position, or i if it can't move. */
int book_move(int *out, int n, const book_groups_t *g, int i, int dir);

#endif
