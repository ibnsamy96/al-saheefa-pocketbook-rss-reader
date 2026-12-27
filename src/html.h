/* html: a small, forgiving HTML-to-text converter.
 *
 * Output is plain UTF-8 text with one paragraph per line ('\n').
 * Scripts, styles, navigation, forms, asides and elements whose class or id
 * look like ads/sharing/related links are dropped.
 */
#ifndef HTML_H
#define HTML_H

#include <stddef.h>

/* Image marker: a paragraph that starts with this byte stands for a picture.
 * html_*_imgs output "\x1E<url>"; after html_take_images it is "\x1E<n>". */
#define HTML_IMG_MARK '\x1E'
/* A code block (<pre>): a line "\x1C<language>" (the language may be empty),
 * the code's lines as they are (spaces kept, tabs as 4 spaces), then a line
 * "\x1D". Code lines never start with a marker byte. */
#define HTML_CODE_START '\x1C'
#define HTML_CODE_END '\x1D'

/* Converts an HTML fragment (e.g. feed content) to text. */
char *html_to_text(const char *html, size_t len);
/* Same, with a marker paragraph where each picture is. */
char *html_to_text_imgs(const char *html, size_t len);

/* Extracts the main article text from a full web page. Prefers the content
 * of itemprop="articleBody", then the largest <article>, then <main>, then
 * the whole body, and drops short boilerplate lines. */
char *html_extract_article(const char *html, size_t len);
char *html_extract_article_imgs(const char *html, size_t len);

/* Resolves the marker URLs in *text against base, keeps at most max distinct
 * valid ones, and rewrites their markers as "\x1E<index>" (others are
 * dropped). *urls gets a malloc'd array of the URLs. Returns their count. */
int html_take_images(char **text, const char *base, int max, char ***urls);
/* Text without marker paragraphs (malloc'd): pictures and the first and
 * last lines of code blocks; keep_code 0 also drops the code itself. */
char *html_plain_text(const char *text, int keep_code);
/* html_plain_text(text, 1). */
char *html_strip_images(const char *text);
/* How a code block's language is shown: the usual name of known ones
 * ("py" -> "Python"), others with a capital first letter, "" for plain
 * text. Returns a static buffer or a constant. */
const char *html_code_lang_name(const char *lang);
/* 1 if the line at p (a line start) is a marker: a picture or a code
 * block's first or last line. */
int html_marker_line(const char *p);
/* Characters of text, not counting marker paragraphs. */
int html_text_chars(const char *text);

/* First usable <img> in the HTML (resolved against base), or for full pages
 * the og:image meta tag. Returns malloc'd URL or NULL. */
char *html_find_image(const char *html, size_t len, const char *base);

/* Code point of a named HTML entity (without '&' and ';'), or 0. */
unsigned html_entity_lookup(const char *name, size_t len);

/* Decodes entities and strips tags from a short string (titles). */
char *html_clean_inline(const char *s);

#endif
