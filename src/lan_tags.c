/* The phone page's tags (Remote control): make, rename, recolor and delete,
 * as the tag screens do (ui_tags.c). */
#include "lan_api_int.h"
#include "store.h"
#include "tags.h"

#include <stdio.h>
#include <string.h>

static const str_id color_names[TAG_COLORS] = {S_COLOR_RED,  S_COLOR_ORANGE, S_COLOR_YELLOW, S_COLOR_GREEN,
                                               S_COLOR_TEAL, S_COLOR_BLUE,   S_COLOR_PURPLE, S_COLOR_PINK,
                                               S_COLOR_BROWN, S_COLOR_GRAY};

static void reply_tag_error(lan_response_t *rs, tag_result_t r)
{
    char msg[200];
    if (r == TAG_TOO_MANY)
        snprintf(msg, sizeof(msg), tr(S_TAG_FULL), TAGS_MAX);
    else if (r == TAG_NOT_FOUND)
        snprintf(msg, sizeof(msg), "%s", tr(S_PHONE_TAG_GONE));
    else
        snprintf(msg, sizeof(msg), "%s", tr(r == TAG_DUPLICATE ? S_TAG_DUP : S_TAG_EMPTY_NAME));
    lapi_reply_result(rs, 0, msg);
}

/* POST api/tags/save {id (0: new), name, color} */
static void post_save(const cJSON *in, lan_response_t *rs)
{
    int id = lapi_int(in, "id", 0), color = lapi_int(in, "color", TAG_GRAY);
    const char *name = lapi_str(in, "name");
    if (color < 0 || color >= TAG_COLORS)
        color = TAG_GRAY;
    tag_result_t r;
    if (id) {
        r = tags_by_id(id) ? tags_rename(id, name ? name : "") : TAG_NOT_FOUND;
        if (r == TAG_OK)
            tags_set_color(id, (tag_color_t)color);
    } else {
        r = tags_add(name ? name : "", (tag_color_t)color, &id);
    }
    if (r != TAG_OK) {
        reply_tag_error(rs, r);
        return;
    }
    tags_save();
    lapi_notify(1, S_PHONE_LOG_TAG, tags_by_id(id)->name, 0);
    cJSON *o = lapi_result(1, NULL);
    cJSON_AddNumberToObject(o, "id", id);
    lapi_reply_json(rs, o);
}

/* POST api/tags/delete {id}: the page asked first (S_TAG_DELETE_Q). */
static void post_delete(const cJSON *in, lan_response_t *rs)
{
    int id = lapi_int(in, "id", 0);
    const tag_t *t = tags_by_id(id);
    if (!t) {
        lapi_reply_result(rs, 1, NULL); /* already gone: the same */
        return;
    }
    char name[200];
    snprintf(name, sizeof(name), "%s", t->name);
    tags_delete(id);
    tags_save();
    store_save_index();
    store_save_sources();
    store_save_settings();
    lapi_notify(1, S_PHONE_LOG_UNTAG, name, 0);
    lapi_reply_result(rs, 1, NULL);
}

int lan_tags_post(const char *call, const cJSON *in, lan_response_t *rs)
{
    if (!strcmp(call, "tags/save"))
        post_save(in, rs);
    else if (!strcmp(call, "tags/delete"))
        post_delete(in, rs);
    else
        return 0;
    return 1;
}

void lan_tags_state(cJSON *o)
{
    cJSON *tg = cJSON_AddArrayToObject(o, "tags");
    for (int i = 0; i < tags_count(); i++) {
        const tag_t *t = tags_get(i);
        cJSON *e = cJSON_CreateObject();
        char h[8];
        lapi_hex(h, tag_color_rgb(t->color));
        cJSON_AddNumberToObject(e, "id", t->id);
        cJSON_AddStringToObject(e, "name", t->name);
        cJSON_AddStringToObject(e, "color", h);
        cJSON_AddNumberToObject(e, "colorIndex", t->color);
        cJSON_AddNumberToObject(e, "articles", store_tag_article_count(t->id));
        cJSON_AddNumberToObject(e, "sources", store_tag_source_count(t->id));
        cJSON_AddItemToArray(tg, e);
    }
    cJSON_AddNumberToObject(o, "tagsMax", TAGS_MAX);
}

/* The ten colors, in the order of the tag form. */
void lan_tags_strings(cJSON *o)
{
    cJSON *a = cJSON_AddArrayToObject(o, "colors");
    for (int c = 0; c < TAG_COLORS; c++) {
        cJSON *e = cJSON_CreateObject();
        char h[8];
        lapi_hex(h, tag_color_rgb((tag_color_t)c));
        cJSON_AddStringToObject(e, "name", tr(color_names[c]));
        cJSON_AddStringToObject(e, "hex", h);
        cJSON_AddItemToArray(a, e);
    }
    cJSON_AddNumberToObject(o, "tagNameMax", TAG_NAME_MAX);
}
