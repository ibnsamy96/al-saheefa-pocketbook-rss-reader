/* lan_api: the phone page and its API over the store (Remote control).
 *
 * Every path starts with /<token>/; anything else is 404. The page itself
 * (web/phone.html, built into the app), the app's fonts, and JSON calls that
 * make the same changes as the app's screens: sources (srcedit.c), words,
 * tags, and Check feeds with downloads (remote_job.c). Sources are named by
 * their link, words by their text, tags by their id: never by a place in a
 * list. */
#ifndef LAN_API_H
#define LAN_API_H

#include "lan.h"

#include <stdint.h>
#include <time.h>

/* The token in every path (copied, at most 32 characters). */
void lan_api_set_token(const char *token);
/* The folder with the app's fonts (IBMPlexSansArabic-*.ttf, brand/). */
void lan_api_set_fonts(const char *dir);
/* The reader's colors now: background, text, then the dark, gray and light
 * tones between them (0xRRGGBB). */
void lan_api_set_theme(const uint32_t colors[5]);
/* Called after each change with a line for the reader's screen (already in
 * the app's language), and whether the news list must be built again. */
void lan_api_set_notify(void (*fn)(const char *line, int sources_changed));

/* The lan_handler_t. ud is unused. */
void lan_api_handle(const lan_request_t *rq, lan_response_t *rs, void *ud);
/* Call often on the main thread: a check or download that has ended gets
 * its line on the reader (through the notify function). */
void lan_api_tick(void);
/* When the last request with the token came (0: none yet). */
time_t lan_api_last_request(void);

#endif
