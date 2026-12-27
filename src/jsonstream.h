/* jsonstream: reads a JSON file too big to load whole (a backup with its
 * pictures), one member of its top-level object at a time, and one element at
 * a time of a member that is an array. Each piece comes back as JSON text for
 * cJSON_ParseWithLength, so only one piece is in memory, whatever the size of
 * the file. The pieces are checked only for what finding their end needs
 * (strings, escapes, nesting); cJSON checks the rest when they are parsed. */
#ifndef JSONSTREAM_H
#define JSONSTREAM_H

#include <stddef.h>

typedef struct jstream jstream_t;

/* Opens path, which must hold one JSON object (a UTF-8 BOM is skipped). NULL
 * if it can't be opened or doesn't start with '{'. */
jstream_t *jstream_open(const char *path);
void jstream_close(jstream_t *s);

/* The next member's key (malloc'd, unescaped): 1; 0 after the last member,
 * when nothing but spaces follows the object; -1 when the file is cut off or
 * isn't JSON (then every later call fails too). After 1, read the value with
 * one of jstream_value, jstream_skip or jstream_array_begin; a value left
 * unread, or an array left half read, is skipped. */
int jstream_next_key(jstream_t *s, char **key);
/* The value as JSON text: malloc'd, NUL-terminated, *len without the NUL.
 * A value longer than max bytes is an error. Returns 0 or -1. */
int jstream_value(jstream_t *s, char **text, size_t *len, size_t max);
/* Skips the value, keeping none of it in memory. 0 or -1. */
int jstream_skip(jstream_t *s);
/* The value is an array (0), to read element by element; -1 if it isn't. */
int jstream_array_begin(jstream_t *s);
/* The array's next element, as jstream_value gives a value: 1; 0 after the
 * last element; -1 on an error. */
int jstream_array_next(jstream_t *s, char **text, size_t *len, size_t max);

/* How far into the file the reading is, in bytes (for progress). */
long long jstream_offset(const jstream_t *s);
/* The most memory the read buffer took, in bytes: about the largest piece
 * read, whatever the size of the file (tests check it). */
size_t jstream_buffer_peak(const jstream_t *s);

#endif
