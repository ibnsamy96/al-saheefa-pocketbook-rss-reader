/* srcedit: changes to the sources as the app's screens make them, with the
 * saving each one needs. Manage sources, the source form, Add sources and the
 * phone page (lan_api.c) all use these, so they behave the same. No drawing. */
#ifndef SRCEDIT_H
#define SRCEDIT_H

#include "srcfile.h"
#include "store.h"

#include <stddef.h>

/* Adds a source (name empty: the link's host) with its tag (0: none) and
 * maximum (0: no limit), and saves. SRC_INVALID for a link that isn't one. */
src_result srcedit_add(const char *name, const char *url, int tag, int max);
/* Changes source i's name and link (a new link drops the old one's
 * articles) and saves. SRC_ADDED also when nothing changed. */
src_result srcedit_rename(int i, const char *name, const char *url);
/* Source i's articles that don't have tag (0 when tag is 0). */
int srcedit_untagged(int i, int tag);
/* Removes the sources with these links, keeping their articles or not, and
 * saves. Returns how many were removed. */
int srcedit_delete(const char *const *urls, int n, int keep_articles);
/* Deletes the articles over the sources' maximums now, and saves. */
void srcedit_prune(void);

/* Reads a sources file the way Add sources does: an app backup gives only
 * its sources (*from_backup 1), else a JSON or OPML sources file. Returns
 * the entries read, or -1 (not that kind of file). */
int srcedit_read_file(const char *path, int opml, srcfile_t *f, int *from_backup);
/* Adds what was read (folders as tags or not), saves, frees f. *skipped and
 * *new_tags as store_import_sources. Returns how many were added. */
int srcedit_import(srcfile_t *f, int use_folders, int *skipped, int *new_tags);
/* What happened, as Add sources says it ("Added 3, skipped 1." ...). */
void srcedit_import_message(char *msg, size_t size, int added, int skipped, int new_tags, int from_backup);

#endif
