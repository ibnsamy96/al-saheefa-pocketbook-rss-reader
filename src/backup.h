/* backup: one JSON file with everything in the app, and restoring one.
 *
 * A backup holds the sources and tags, every article with its text and
 * pictures, the highlights and notes, all settings, the reading statistics,
 * the headlines already seen and the articles deleted. Its members, in this
 * order (the app's name first, so a file is known for a backup at once, and
 * the articles last, so everything else is read before them):
 *   "app":"Al-Saheefa", "backup":<format>, "version", "created",
 *   "contents":{"sources","tags","articles","notes"} (counts),
 *   "settings", "tags", "reading": the data files' own JSON;
 *   "notes", "seen", "deleted": the arrays of notes.json, seen.json, deleted.json;
 *   "sources": as in a sources file (srcfile.h), with tag names;
 *   "articles": each article's entry of articles/index.json with "text" (its
 *   text file), "picture" (its picture, base64 JPEG) and "pictures" (the
 *   pictures in its text by number: {"3":"<base64>"}).
 * Thumbnails are made again from the pictures. The file is written and read
 * one article at a time (jsonstream.h), so its size doesn't matter. */
#ifndef BACKUP_H
#define BACKUP_H

#include "srcfile.h"

#include <stdint.h>

/* The format this version writes; it reads this one and the ones before. */
#define BACKUP_FORMAT 1

typedef enum {
    BACKUP_OK = 0,
    BACKUP_NO_SPACE,     /* not enough free space for the file, or for what it holds */
    BACKUP_FAILED,       /* a file could not be read or written */
    BACKUP_NOT_BACKUP,   /* not an Al-Saheefa backup */
    BACKUP_NEWER,        /* made in a format of a newer version */
    BACKUP_DAMAGED,      /* not JSON, or cut off */
} backup_result_t;

typedef struct {
    int format;
    char version[32]; /* the app version that made it */
    int64_t created;
    int sources, tags, articles, notes;
    long long bytes; /* the file's size */
    long long need;  /* with BACKUP_NO_SPACE: bytes needed */
} backup_info_t;

/* Called after each article: done of total. */
typedef void (*backup_progress_fn)(int done, int total, void *ud);

/* Saves every data file, then writes everything to path (as path.tmp, put in
 * place at the end; nothing is left behind when it fails). info (may be NULL)
 * gets what the file holds and its size. */
backup_result_t backup_write(const char *path, backup_info_t *info, backup_progress_fn cb, void *ud);

/* Reads a backup's header: BACKUP_OK, NOT_BACKUP, NEWER or DAMAGED. The file
 * must start with "app"; the rest of the header comes before "articles". */
backup_result_t backup_peek(const char *path, backup_info_t *info);

/* Replaces everything in the app with the backup, after checking its header
 * and the free space: writes each article's text and pictures, and only
 * when the whole file has been read, the data files (the old ones are kept as
 * .bak); then reloads the store (store_init) and deletes the old articles'
 * files. A damaged or cut-off file changes nothing: the store is as before.
 * The interface (language, font, theme) is the caller's to apply. info (may
 * be NULL) gets the header. */
backup_result_t backup_restore(const char *path, backup_info_t *info, backup_progress_fn cb, void *ud);

/* A backup's sources, as srcfile_read_json reads a sources file (Add sources
 * adds them). Returns how many, or -1 if path is not a readable backup. */
int backup_read_sources(const char *path, srcfile_t *out);

#endif
