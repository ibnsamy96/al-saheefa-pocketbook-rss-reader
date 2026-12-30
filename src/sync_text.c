/* The progress overlay's words for a line (ui_refresh.c, and the phone page
 * through lan_check.c). */
#include "i18n.h"
#include "sync.h"

#include <stdio.h>
#include <string.h>

const char *sync_error_text(sync_error_t e)
{
    switch (e) {
    case SE_NO_INTERNET: return tr(S_ERR_NO_INTERNET);
    case SE_TIMEOUT: return tr(S_ERR_TIMEOUT);
    case SE_NOT_FOUND: return tr(S_ERR_NOT_FOUND);
    case SE_INVALID_FEED: return tr(S_ERR_INVALID_FEED);
    case SE_SERVER: return tr(S_ERR_SERVER);
    default: return tr(S_ERR_UNKNOWN);
    }
}

void sync_row_text(const sync_row_t *r, int removed, char *buf, size_t n)
{
    if (removed) {
        snprintf(buf, n, "%s", tr(S_ST_REMOVED));
        return;
    }
    switch (r->state) {
    case SS_WAITING: snprintf(buf, n, "%s", tr(S_ST_WAITING)); break;
    case SS_FEED: snprintf(buf, n, "%s", tr(S_ST_LOADING_FEED)); break;
    case SS_ARTICLES: snprintf(buf, n, tr(S_ST_N_OF_M), r->done, r->total); break;
    case SS_DONE: snprintf(buf, n, tr(S_ST_N_OF_M), r->total, r->total); break;
    case SS_HEADLINES: snprintf(buf, n, tr(S_ST_HEADLINES), r->total, r->done); break;
    case SS_NO_NEW: snprintf(buf, n, "%s", tr(S_ST_NO_NEW)); break;
    case SS_PARTIAL: snprintf(buf, n, tr(S_ST_N_OF_M), r->ok, r->total); break;
    case SS_FAILED: snprintf(buf, n, "%s", sync_error_text(r->error)); break;
    case SS_SKIPPED:
        snprintf(buf, n, "%s", tr(S_ST_SKIPPED));
        if (r->done > 0) { /* cancelled half-way: say how far it got */
            size_t k = strlen(buf);
            snprintf(buf + k, n - k, "  \xC2\xB7  ");
            k = strlen(buf);
            snprintf(buf + k, n - k, tr(S_ST_N_OF_M), r->done, r->total);
        }
        break;
    }
}
