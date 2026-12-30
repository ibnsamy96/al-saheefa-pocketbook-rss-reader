/* The phone page's followed and muted words (Remote control), as the words
 * screens do them (ui_keywords.c). Words are named by their text. */
#include "lan_api_int.h"
#include "store.h"

#include <stdio.h>
#include <string.h>

static int kind_of(const cJSON *in, kw_kind_t *k)
{
    const char *s = lapi_str(in, "kind");
    if (!s)
        return 0;
    if (!strcmp(s, "followed"))
        *k = KW_SUGGEST;
    else if (!strcmp(s, "muted"))
        *k = KW_EXCLUDE;
    else
        return 0;
    return 1;
}

/* POST api/words/add {kind, word} */
static void post_add(const cJSON *in, lan_response_t *rs)
{
    kw_kind_t k;
    const char *w = lapi_str(in, "word");
    if (!kind_of(in, &k) || !w) {
        lapi_reply_result(rs, 0, NULL);
        return;
    }
    int blank = 1;
    for (const char *p = w; *p && blank; p++)
        blank = *p == ' ' || *p == '\t' || *p == '\n' || *p == '\r';
    if (blank) { /* only spaces add nothing, silently, as on the reader */
        lapi_reply_result(rs, 1, NULL);
        return;
    }
    if (store_words_count(k) >= STORE_MAX_KEYWORDS) {
        lapi_reply_result(rs, 0, tr(S_WORDS_FULL));
        return;
    }
    if (!store_add_word(k, w)) {
        lapi_reply_result(rs, 0, tr(S_WORD_EXISTS));
        return;
    }
    store_save_settings();
    lapi_notify(0, k == KW_SUGGEST ? S_PHONE_LOG_FOLLOW : S_PHONE_LOG_MUTE, store_word(k, store_words_count(k) - 1),
                0);
    lapi_reply_result(rs, 1, NULL);
}

/* POST api/words/remove {kind, word} */
static void post_remove(const cJSON *in, lan_response_t *rs)
{
    kw_kind_t k;
    const char *w = lapi_str(in, "word");
    if (!kind_of(in, &k) || !w) {
        lapi_reply_result(rs, 0, NULL);
        return;
    }
    for (int i = 0; i < store_words_count(k); i++)
        if (!strcmp(store_word(k, i), w)) {
            char was[200];
            snprintf(was, sizeof(was), "%s", w);
            store_remove_word(k, i);
            store_save_settings();
            lapi_notify(0, S_PHONE_LOG_UNWORD, was, 0);
            break;
        }
    lapi_reply_result(rs, 1, NULL); /* already gone: the same */
}

/* POST api/words/mode {tick} */
static void post_mode(const cJSON *in, lan_response_t *rs)
{
    store_set_suggest_mode(lapi_bool(in, "tick", 0) ? SUGGEST_TICK : SUGGEST_HIGHLIGHT);
    store_save_settings();
    lapi_reply_result(rs, 1, NULL);
}

int lan_words_post(const char *call, const cJSON *in, lan_response_t *rs)
{
    if (!strcmp(call, "words/add"))
        post_add(in, rs);
    else if (!strcmp(call, "words/remove"))
        post_remove(in, rs);
    else if (!strcmp(call, "words/mode"))
        post_mode(in, rs);
    else
        return 0;
    return 1;
}

void lan_words_state(cJSON *o)
{
    static const char *const names[KW_KINDS] = {"followed", "muted"};
    cJSON *w = cJSON_AddObjectToObject(o, "words");
    for (int k = 0; k < KW_KINDS; k++) {
        cJSON *a = cJSON_AddArrayToObject(w, names[k]);
        for (int i = 0; i < store_words_count((kw_kind_t)k); i++)
            cJSON_AddItemToArray(a, cJSON_CreateString(store_word((kw_kind_t)k, i)));
    }
    cJSON_AddBoolToObject(w, "tick", store_suggest_mode() == SUGGEST_TICK);
    cJSON_AddNumberToObject(w, "max", STORE_MAX_KEYWORDS);
}
