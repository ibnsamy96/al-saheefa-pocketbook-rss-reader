/* Shared by the parts of the phone page's API (lan_api.c and lan_*.c). */
#ifndef LAN_API_INT_H
#define LAN_API_INT_H

#include "cJSON.h"
#include "i18n.h"
#include "lan.h"

#include <stdint.h>

void lapi_reply_json(lan_response_t *rs, cJSON *o);
cJSON *lapi_result(int ok, const char *msg);
void lapi_reply_result(lan_response_t *rs, int ok, const char *msg);
/* A question the app would ask next, for the page to ask. */
void lapi_add_ask(cJSON *o, const char *kind, const char *url, int tag, const char *text, const char *no,
                  const char *yes, const char *cancel);
void lapi_hex(char out[8], uint32_t c);

const char *lapi_str(const cJSON *o, const char *k);
int lapi_int(const cJSON *o, const char *k, int def);
int lapi_bool(const cJSON *o, const char *k, int def);

/* A line for the reader's screen: fmt with s, or with n when s is NULL. */
void lapi_notify(int changed, str_id fmt, const char *s, int n);
void lapi_notify_line(const char *line, int changed);

/* Each part: 1 when it knew the call. */
int lan_sources_post(const char *call, const cJSON *in, lan_response_t *rs);
void lan_sources_state(cJSON *o);
int lan_words_post(const char *call, const cJSON *in, lan_response_t *rs);
void lan_words_state(cJSON *o);
int lan_tags_post(const char *call, const cJSON *in, lan_response_t *rs);
void lan_tags_state(cJSON *o);
void lan_tags_strings(cJSON *o);
int lan_check_post(const char *call, const cJSON *in, lan_response_t *rs);
void lan_check_job(lan_response_t *rs);
void lan_check_headlines(lan_response_t *rs);
/* A job that has just ended: its line on the reader, and its leftovers
 * applied (a stopped download's answer). */
void lan_check_settle(void);

#endif
