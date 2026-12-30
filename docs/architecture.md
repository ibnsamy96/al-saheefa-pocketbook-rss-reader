# Architecture

Plain C99 on the PocketBook SDK (InkView). One source tree builds both the device app
and PC tools that render the same screens to PNG.

## Code layout

| File | Purpose |
| --- | --- |
| `src/text.c` | text engine: FriBidi (bidi levels) + own L2 reordering + HarfBuzz shaping + FreeType rendering, line breaking, ellipsis, font fallback; a sink that receives positioned glyphs instead (PDF) |
| `src/brand.c` | the app's name (Al-Saheefa, الصحيفة) drawn in its own fonts: Literata for the English name, Rakkas for the Arabic name (see The name below) |
| `src/applabel.c` | the name on the reader's Applications screen: adds the app's lines to `system/language/<lang>.txt` (see The name below) |
| `src/appicon.c` | the icon on the same screen: draws it as 8-bit BMPs and adds the app to `system/config/desktop/view.json` (see The name below) |
| `src/pdf.c` | small PDF writer: embedded Type0 fonts, ToUnicode, ActualText, JPEG pictures, Flate (zlib); each page compressed as it ends; links, bookmarks (outlines), moving pages, lines, shapes and clipping |
| `src/export.c` | PDF page templates and colour themes, page layout drawn to a PDF or to the screen (preview of any page); header and footer (each item placed by `hf`: `header_footer_texts` joins each side's items, `hf_line` adds the page number and the rules); the article's highlights as bands under the text, their notes numbered in the margin and listed after the article; notes export (PDF, text, Markdown); books: the contents (with links), bookmarks and page numbers across the book, and the cover previews |
| `src/export_cover.c` | the eight book covers (Front page, Frame, Block, Minimal, Pattern, Picture, Magazine, Comic), each with the app's name in its own font (`credit`), drawn to a PDF or to the screen with the drawing functions `export.c` shares through `export_internal.h` |
| `src/book.c` | a book's order: the sorts, the groups (tag, source, day, week, month, language) and moving an article inside its group; pure, tested in `test_book` |
| `src/prefs.c` | display and reading choices: theme and colors, reading modes (`RF_*` bits composed over the standard values by `prefs_flags_values`; the saved values decide the modes, any other values are Custom) and values, zen, one-time tips, notes view and export choices (saved in `settings.json`) |
| `src/notes.c` | highlights and notes (`notes.json`), kept when their article is deleted |
| `src/tags.c` | the user's tags (`tags.json`): names, colors, ids never reused; the 10-color palette with each color's gray tone and pattern |
| `src/ui_tags.c` | Tags page, a tag's articles, the tag editor, and the tag picker (one article, several, or a source) |
| `src/stats.c` | reading statistics (`reading.json`): page views, opened/finished, per day, hour and weekday; the summary the Statistics page draws |
| `src/update.c` | in-app update from GitHub Releases: `update.json`, version compare, checked download and replace (see releasing.md) |
| `src/sha256.c` | SHA-256 for update checks |
| `src/whatsnew.c` | each version's "What's new" bullets (EN/AR), shown once after an update |
| `src/version.h` | `APP_VERSION` (from `VERSION`) and the releases URL |
| `src/fonts.c` | font registry: scans the reader's font folders, groups TTF/OTF files into families, finds Arabic support, picks Automatic |
| `src/search.c` | text folding (case, Arabic letter variants, tashkeel) and article search |
| `src/gfx.c` | 8-bit canvas, shown via InkView `DrawBitmap` + partial/full updates (saved as PNG on the PC); anti-aliased lines, circles, triangles |
| `src/icons.c` | icons drawn with gfx shapes (status icons, search, share, tag) |
| `src/feed.c` | RSS 2.0 / RDF / Atom parser (expat), dates, images (media:*, enclosure) |
| `src/xml.c` | what feeds and OPML files share before expat reads them: a BOM and spaces skipped, HTML entities and bare `&` rewritten, single-byte charsets (`charset.c`) |
| `src/srcfile.c` | sources files, read and written: the app's JSON (with each source's tag name, maximum and on/off) and OPML (feeds at any depth, folders from the outlines around them; written with one folder per tag). Pure functions: the store imports and exports through them |
| `src/html.c` | HTML to text, main-article extraction, og:image discovery, picture markers and their URLs |
| `src/charset.c`, `charset_tables.c` | windows-1256, ISO-8859-6, windows-1252 to UTF-8 (the code-page tables are in `charset_tables.c`) |
| `src/util.c` | strings, URLs, hashing, dates, base64; file helpers: `file_write` (temp file and rename, for bodies and pictures) and `file_write_safe` (also fsync and a `.bak` of the previous version, for the JSON data files), split in `file_stage` and `file_commit` for files that change together |
| `src/jsonstream.c` | reads a JSON object too big to load whole, one member at a time, and an array member one element at a time, through a 64 KB buffer: string escapes and nesting tracked, a size limit per value, a cut-off file or trailing content is an error |
| `src/backup.c` | the full backup (see Backup below): `backup_write` streams every data file and each article with its text and pictures into one JSON file, `backup_peek` reads its header, `backup_restore` reads it one article at a time and replaces the data only once the whole file was read, `backup_read_sources` gives Add sources its sources |
| `src/datafiles.h` | the one list of the user's data files and folders, used by the updater's cleanup (never removes them) and the file picker (never lists them) |
| `src/net.c` | libcurl downloads (one reused handle, retry on timeout), failure reasons, abort flag, Wi-Fi connect |
| `src/img.c` | picture decoding (stb_image), list thumbnails, article picture and pictures in the text |
| `src/store.c` | settings (with suggested words), sources (with the on/off flag), seen headlines, article index and read marks, deleted-article tombstones, per-source maximum (`store_prune`), hand and automatic tags, `.bak` fallback and the damaged-data guard, sources import and export through `srcfile.c` (`store_import_sources`: folders as tags when asked) |
| `src/sync.c` | Check feeds: step 1 `sync_check` (feeds → headlines), step 2 `sync_download` (full text, pictures of the picked ones); `sync_download_one` (one deleted article again, from a note); status table shared with the overlay |
| `src/i18n.c` | English and Arabic string tables |
| `src/ui.c` | screen stack, Menu key (home), hit testing, dialogs, progress, header with icon buttons, shared article row, RTL mirroring helpers |
| `src/ui_lang_first.c` | the first start: the two names, "Choose your language" in both languages, English / العربية (the reader's language filled; Back keeps English), then the tour |
| `src/ui_list.c`, `ui_article.c` | news list with select mode and book picking (Book in the header: Cancel and Next); paginated article with pictures, read and star toggles, zen, the saved position, highlights, hold-and-drag selection and its bar |
| `src/ui_qr.c` | a text as a QR code (selection or note), cut to what one code holds; `qr_show_link` for a link |
| `src/ui_note.c` | one highlight: quote, note, times, Open in article, Edit, QR, Delete; for a deleted article Download again and Link as QR |
| `src/ui_notes.c` | Notes: by article or all, search, filter panel, select, delete |
| `src/ui_notes_export.c` | notes export screen: file type, grouping, order, what to include, PDF look |
| `src/ui_stats.c` | Statistics page: Overview, Time, Sources and Habits tabs with bar charts |
| `src/ui_display.c`, `ui_reading.c` | Appearance (theme, custom colors, reading mode) and Reading (font, sizes, spacing, preview) |
| `src/ui_search.c` | search results |
| `src/ui_share.c` | share panel: QR code (`third_party/qrcodegen`), link, Export PDF |
| `src/ui_export.c` | PDF export screen: templates, themes, font, preview; also a book's article pages (Done instead of Export) |
| `src/ui_book.c` | Make a book: the name (typed or suggested), the Cover, Articles and order, and Article pages tiles, Preview and Make book; the book's state (its articles by id, the order chosen and arranged, the stars) and `book_export`, which fills an `export_book_t` for the PDF, the preview and the covers |
| `src/ui_book_cover.c`, `ui_book_order.c`, `ui_book_preview.c` | the book's Cover page (the eight cards, the cover's picture), Articles and order (order, groups, group names, stars and arrows, paged) and Preview (one page large, laid out once on entry and freed on leaving) |
| `src/ui_refresh.c` | Check feeds overlay (checking or downloading): worker thread, timer, per-line partial updates, cancel; owns the headlines of the last check |
| `src/ui_headlines.c` | headlines page: groups per source, ticks, search, Download selected/all; the shared headline row (also drawn as the example on the followed-words page) |
| `src/ui_keywords.c` | followed words (the suggested words, `KW_SUGGEST`) and muted words (`KW_EXCLUDE`): word chips, Add word; for followed words the Tick them for me check row (`suggest` tick or highlight) with an example headline |
| `src/ui_report.c` | "Debug report" screen shown by `rssreader.app --report-saved <file>` (run by rssreader-debug.app) |
| `src/ui_filters.c` | filter panel over the home list (read status, sources, Reset/Apply); the list shows a view of the store indices that pass `store_article_matches` |
| `src/ui_guide.c` | guide overlay: callouts pointing at the screens' real tap areas (`hit_rect`) over a faded screen; the first-start tour (opening with a welcome card that shows the name) and the "What's new" card |
| `src/ui_fonts.c` | font list with previews (for the app, or for PDFs), "How to add a font" page |
| `src/ui_sources.c` | manage sources: on/off switches, delete mode, export |
| `src/ui_form.c` | source details (add/edit/delete), Add sources page (Add source, Import a JSON file, Import an OPML file) |
| `src/srcedit.c` | changes to the sources as the screens make them, with their saving (add, rename, delete, read and import a sources file): shared by the form, Manage sources, Add sources and the phone page |
| `src/lan.c` | Remote control: a very small HTTP server (one listening socket, polled on the UI thread, one request per connection) and the request parser |
| `src/lan_api.c` | the phone page (`web/phone.html`, built in by `cmake/embed.cmake`), the app's fonts for it, the page's strings and state, and the router of its JSON API (the "busy" answer while a job runs); `lan_api_int.h` has the helpers the API files share |
| `src/lan_sources.c` | the API over the sources: add, update, switch, answer, delete, import (a JSON or an OPML file, as its button asks) |
| `src/lan_words.c` | the API over the followed and muted words and the followed words' tick mode |
| `src/lan_tags.c` | the API over the tags: save (new, rename, color) and delete |
| `src/lan_check.c` | the API for Check feeds from the phone: start a check, the job's progress and headlines, download the picked ones, stop (keep or remove) |
| `src/remote_job.c` | the phone's check or download: one job at a time on a worker thread, its headlines, stopping it and waiting for it when the page stops |
| `src/sync_text.c` | the words for a source's line (state, counts, error) and the error texts, shared by the Check feeds overlay, the headlines page and the phone page |
| `src/ui_remote.c` | Remote control (the phone at the top of the news list): the QR code and address, the hotspot note, the changes and the job's progress line, Stop and Start again, and every reason the page stops |
| `src/ui_files.c` | file picker (`files_open`): sources files (`.json` up to 2 MB, backups of any size) or OPML files (`.opml`, `.xml`) for Add sources, or the backups for Settings → Backup; each shown with its folder's name (Main folder, Download folder, the app's folder, SD card), a backup also with its date and articles. Picking a sources file imports it once (`store_import_sources`; from a backup only its sources), asking first whether an OPML file's folders become tags; picking a backup asks before restoring it |
| `src/ui_backup.c` | Settings → Backup and reset: the section, Back up now with a progress box (redrawn every 2%), the question before a restore (date, version, counts), the restore, the messages, and Reset the app (two questions, Back up first, then `store_reset`, `ui_after_restore` and `guide_on_start`, which sees a first start) |
| `src/ui_settings.c` | the settings hub and its small sections: Language (with the no-Arabic-font notice), Sources and words, Device Library, Backup (drawn by `ui_backup.c`), About & help (a masthead with both names) |
| `src/ui_story.c` | About & help → What is Al-Saheefa?: the story of the name and the newspapers, in pages that never split a newspaper's entry |
| `src/ui_licenses.c` | About & help → Licenses: the list, and one license file reflowed into pages (rules, headings, wrapped lines joined) |
| `src/main_device.c` | InkView event loop, touch/keys, keyboard, platform hooks |
| `src/platform.h` | services the UI needs from the device (or the PC test driver) |

## Data files

Stored in `applications/rssreader/` (the folder next to the binary, found through
`/proc/self/exe`):

| Path | Contents |
| --- | --- |
| `settings.json` | language, `library_visible` (0/1), `last_version`, `last_backup` (when the last backup was made, absent = never), font (`{"family","regular","bold"}` file paths, absent = Automatic), `pdf` (`{"template","theme","font","hf","header","footer","highlights","cover","cover_pic","book_sort","book_group","book_chapters"}`, font absent = the app's font; hf = `{"title","source","date","page","app","site","exported","book","time","words"}` each 0 off, 1 header, 2 footer, plus `"first_page"` and `"rules"` 0/1, absent = title and source in the header, page and app in the footer; header and footer = the same as bits for versions before 2.6.0 (header: title 1, source 2, date 4; footer: page number 1, app name 2, site 4, export date 8), read only when hf is absent; highlights 0 off, 1 shown, 2 shown with the notes; cover = the book cover, 0 Front page, 1 Frame, 2 Block, 3 Minimal, 4 Pattern, 5 Picture, 6 Magazine, 7 Comic; cover_pic = its picture, 0 from an article, 1 `book_cover.jpg` in the data folder, 2 none; book_sort, book_group and book_chapters = the `BS_*`, `BG_*` and `BC_*` values of `book.h`), `filter` (`{"read":0 all/1 unread/2 read,"star","sources":[urls],"tags":[tag ids],"untagged":true}`, absent = no filters; an article passes the tag part if it has any of the tags, or no tag with `untagged`), `keywords` (`[words]`, at most 50), `suggest` (`"highlight"` or `"tick"`), `excluded` (`[words]`), `theme` (`{"mode":"device|light|dark|custom","bg","fg","invert_pictures"}`), `reading` (sizes, spacing, margin, align; the mode is worked out from the values), `zen`, `tips` (bits of one-time tips shown), `notes_view` (`"article"`/`"all"`), `notes_export` (`{"format","group","newest","include"}`) |
| `notes.json` | `{"notes":[{"id","article_id","article_title","source_name","link","quote","note","start","end","created","edited"}]}`; `start`/`end` are character offsets in the article text (all text blocks in order). The title and quote are copies, so a note outlives its article. After a Download again, `notes_reanchor` moves each highlight whose quote is no longer at `start`/`end` to where the quote is found |
| `tags.json` | `{"next":7,"tags":[{"id":3,"name":"Sport","color":"green"}]}`, at most 50; names are unique after `search_normalize`; `next` keeps ids from being reused. Colors: red, orange, yellow, green, teal, blue, purple, pink, brown, gray |
| `reading.json` | reading statistics: per day (seconds, pages, opened, finished, words), per article (the last 3000), per hour and weekday; `sources` (`url`, the last known `name`, and the totals `sec`, `finished`, `words`, `fin_sec`, `timed` of its articles that left the per-article log, so a source's numbers survive the cap and its removal); `longest` (`id`, `title`, `words`), kept when the article is deleted. One page view counts at most 5 minutes |
| `sources.json` | `{"sources":[{"name","url","disabled","tag","max"}]}`, `"disabled":true` = turned off (not checked, articles kept), `tag` = the tag id its new articles get (`store_add_article` adds it), `max` = most articles kept (absent = no limit, at most 9999). An exported JSON names the tag instead (`srcfile.c`) |
| `seen.json` | headlines already shown on the headlines page `{"seen":[{"id","src"}]}`; the others are marked New. Ids a feed no longer has are dropped when that feed was read without error |
| `deleted.json` | tombstones of deleted articles `[{"id","source_url","time"}]`, kept 90 days or until the source is removed |
| `articles/index.json` | article metadata (with `"read":true`; `"kept":true` for articles kept when their source was deleted, never pruned; `"words"`, counted when saved or the first time shown; `"starred"`, never pruned; `"pos"`, the character offset of the page left, and `"progress"`, 0–100; `"tags"`, up to 8 tag ids; `"auto_tags"`, those of them that came from the source (`store_add_article`, "Tag them too"), which don't protect the article; adding one by hand drops it from the list. Data from before 1.6.0 has no `auto_tags`: the source's own tag counts as automatic), newest first. Ids of tags that no longer exist are dropped when loading |
| `articles/<id>.rsa` | article text, paragraphs separated by `\n`; a paragraph `\x1E<k>` stands for picture k; a code block is a line `\x1C<language>`, its lines as they are, and a line `\x1D` |
| `images/<id>.thumb` | 168×168 grayscale list thumbnail (raw, "PBT1" header) |
| `images/<id>.rsp` | grayscale article picture (JPEG), at most 960×640 |
| `images/<id>_<k>.rsp` | grayscale picture k of the text (JPEG), at most 960×1200 |
| `run.log` | stderr of the last run (copied into the debug report) |

- Bodies and pictures use the made-up extensions `.rsa` and `.rsp`, so the reader's
  Library doesn't list them. With **Show downloaded articles in the Library** on, they are
  `.txt` and `.jpg` instead. `store_apply_library_visibility` renames the files at start
  and when the setting changes; all paths come from `body_path` and `store_picture_path`.
- After the Library setting changes and after a PDF export, `platform_library_scan` asks
  the reader to rescan its files: `SendEventTo(OTHERTASKS, EVT_STARTSCAN, 0, 0)`, the
  same request the Pergamo OPDS app sends. The result is logged in `run.log` ("library
  scan requested, rc N"); the notes still tell how to rescan by hand if it does nothing.
- Article ids are the first 16 hex characters of FNV-1a 64 over
  `source_url|guid` (or the link, or the title).
- After every download, `store_prune` deletes the articles of deleted sources (unless
  kept) and, for each source with a maximum (`max_articles`, 0 = no limit, the default),
  its oldest articles beyond it. Protected articles (`store_article_protected`: starred,
  with a hand-added tag, or kept) are never deleted and not counted. Then it deletes
  orphaned files. `sync_check` offers at most `min(50, max)` headlines per feed.
- JSON data files are saved with `file_write_safe`: temp file, fsync, the old file
  renamed to `<name>.bak`, the temp file renamed into place, fsync of the folder.
  `load_json` falls back to the `.bak`. When a file exists but neither copy parses, it
  is renamed `<name>.broken`, `store_data_damaged()` turns on, and pruning, orphan
  cleanup and the first-start defaults are skipped for that session; the guide shows a
  message instead of the tour.
- The app saves the reading position and statistics on `EVT_BACKGROUND` too
  (`ui_app_background`), since the reader may be turned off while it is in the background.
- If `sources.json` doesn't exist, the defaults (BBC News in Arabic, بي بي سي عربي, and
  BBC News) are written. Up to 2.4.0 the Arabic default was Al Jazeera; readers that have
  it keep it. If the user deletes them, they are not re-added.

## Sources

- Every source is the user's own: typed with Add source, or added once from a file
  (Choose file: `srcfile_read_json`, then `store_import_sources`, which skips links
  already there).
- Export asks OPML or JSON (`ui_do_export`). OPML writes every source to
  `/mnt/ext1/Al-Saheefa-sources-<date>.opml` (`store_export_sources`); JSON makes the
  full backup (see Backup). Up to 2.3.0 JSON wrote only the sources, in the format
  `store_export_sources` still writes for `SOURCES_JSON`.
- Up to 2.0.0 sources files could also be synced: `sync_files` and `ignored` in
  `settings.json` (`import_url` before that), `sync` (or `"imported":true`) on the
  sources. They are no longer read: when a file still has them, `store_init` saves both
  files again without them (`s_old_sync`), and those sources stay as the user's own.

## Remote control

`ui_remote.c` connects Wi-Fi (`platform_connect`), finds the reader's IPv4 address
(`lan_local_ip`: `getifaddrs`, Wi-Fi interfaces first), makes an 8-character token from
`/dev/urandom` and starts `lan_start(8642)` (the next 9 ports if it is taken). The QR
code holds `http://<ip>:<port>/<token>/`. Every path must start with the token, or the
answer is 404, so only someone who sees the reader's screen can open the page.

- **The server has no threads.** `lan_poll` runs from `platform_timer` every 150 ms on
  the UI thread, serves at most a few waiting connections, and each handler changes the
  store like a screen does. `platform_timer` keeps one slot per callback (up to 4), so
  this timer and the Check feeds overlay's don't replace each other. A request must arrive within 3 s, with headers under 8 KB and a body under
  8 MB (a backup's sources); it is answered with `Connection: close` and closed.
- **The API** (cJSON): `GET api/strings` (the theme's colors, the language, the page's
  strings, the tag colors, all from the app's tables) and `GET api/state` (sources, words,
  tags); `POST api/add`, `update`, `switch`, `answer`, `delete` and `import` (`kind`:
  `json` or `opml`) in `lan_sources.c`; `words/add`, `words/remove`, `words/mode` in
  `lan_words.c`; `tags/save`, `tags/delete` in `lan_tags.c`; `check/start`, `GET job`,
  `GET headlines`, `download {ids}` and `job/stop {remove}` in `lan_check.c`. Sources are
  named by link and words by the word, so a page that is out of date can't change the wrong one. `update` returns the
  questions the form would ask next (`ask`: tag the old articles, delete over the
  maximum); the page asks them and sends `answer`. `import` writes the text to
  `phone-upload.tmp` and reads it with `srcedit_read_file`, exactly as Add sources reads
  a file (a backup gives only its sources), then deletes it; OPML with folders is
  answered with the folders question first.
- **Jobs** (`remote_job.c`): a check or download from the phone runs `sync_check` or
  `sync_download` on a worker (`platform_run_async`), like the overlay. While it runs the
  store belongs to the worker: every call except `GET api/strings`, `GET api/job` and
  `job/stop` answers 409 busy, and the page shows the job. `lan_check_settle` (on each
  request and each tick) sees a job end and writes its line. The headlines live only as
  long as the page; `GET headlines` marks them seen (`headlines_mark_seen`). Stopping the
  page cancels the job and waits for it (`remote_job_stop_wait`, 5 s): a check's
  headlines are dropped, a download keeps what it saved. `ui_shutdown` waits for it too.
- **The page** (`web/phone.html`) is one file with inline CSS and JS, no outside
  requests; fonts come from `font/` (the app's IBM Plex Sans Arabic, Literata and Rakkas).
  Its colors are the reader's: the background and text, and the dark, gray and light
  tones mixed between them as `ui_apply_theme` does. Values are put in with
  `textContent` or escaped. Each view has a hash address (`#/sources/add`, `#/check`, …)
  set with `pushState`; `popstate` draws the address, so the browser's Back and Forward
  work and a reload stays on the view. Files are checked on the phone first (the button's
  extension, empty, over 8 MB, unreadable). There is no masthead footer or hotspot box:
  those are on the reader.
- **Stopping** (`lan_stop`: closes the listening socket and a connection being served)
  happens on Stop, on leaving the screen (`leaving()` and `ui_go_back` in `ui.c`), in
  `ui_app_background`, in `ui_shutdown`, on `EVT_NET_DISCONNECTED` or the address
  disappearing (checked every 5 s), and after 15 minutes without a request.
  `platform_keep_awake` (`SetAutoPowerOff`) is on only while it runs. Wi-Fi is left on.
  `run.log` has the start and each stop with its reason.
- **Tests**: `test_lan` (the parser, every API call on a data folder (sources, words,
  tags, a check against a closed port with busy answers and stop), a real socket on
  localhost: served, stopped, no file descriptor left, started again on the same port).
  `lan_serve` serves a data folder on the PC for trying the page in a browser, with a
  worker thread for jobs; `LAN_DEMO_FEEDS=<base>` adds three feeds at that address.

## Backup

A backup (`Al-Saheefa-backup-<date>.json` in the main folder) is one JSON object:

```json
{"app":"Al-Saheefa","backup":1,"version":"2.4.0","created":1798848000,
 "contents":{"sources":12,"tags":5,"articles":340,"notes":48},
 "settings":{...settings.json...}, "tags":{...tags.json...},
 "sources":[{"name","url","tag":"<tag name>","max","disabled"}],
 "notes":[...], "reading":{...reading.json...}, "seen":[...], "deleted":[...],
 "articles":[{...its articles/index.json entry..., "text":"...",
              "picture":"<base64>", "pictures":{"3":"<base64>"}}]}
```

- The header comes first and must start with `"app":"Al-Saheefa"`, so `backup_peek`
  reads it (for the picker and the question) without reading the rest. `backup` is the
  format; a higher one is refused (`BACKUP_NEWER`), and Add sources can still take its
  sources. `articles` is last.
- Every member except `sources` is the data file's own JSON, so a restore writes the
  files back and the usual loaders check them. `sources` is in the sources-file format
  (tag names, not ids), so `srcfile_read_json` reads it too.
- Thumbnails are not in the file: `img_make_thumb` makes them again from the article
  picture. Fonts are not in it (a missing font falls back to Automatic).
- Writing (`backup_write`): `store_save_all`, then a free-space check (data × 1.4 + 1 MB),
  then `<file>.tmp` through a 64 KB buffer. Each article's entry and text go through
  cJSON; its pictures (the hero, and the `\x1E<k>` lines of its text) are read and
  base64-encoded 48 KB at a time straight into the file. Then fsync and rename. Peak
  memory is about one article (a 500-article backup of 163 MB used under 4 MB more than
  the app at rest on the PC).
- Restoring (`backup_restore`), in one pass with `jsonstream.c`: the small members are
  kept; each article is written as it is read (its id must be 16 hex digits and picture
  numbers 0 to 99, since they become file names; `has_image` only if its picture was
  written and a thumbnail made). Only when the whole file was read are the eight JSON
  files written, all of them first (`file_stage`: `<name>.tmp`, fsync) and then put in
  place (`file_commit`: old file to `.bak`). `last_version` becomes this version (no
  What's new) and `last_backup` the backup's date. Then the store is loaded again and
  the files of the articles that were there before are deleted (`store_delete_orphans`).
  A damaged or cut-off file, or a failed write, changes no JSON file and deletes the
  article files written so far.
- After a restore the UI applies the font and language (`ui_apply_font_and_language`,
  the same as at start), drops the headlines of the last check, resets to the list
  with the restored sizes and theme (`ui_init`), and asks for a Library scan if the
  Library setting changed (`ui_after_restore`).
- `refresh_cli <data_dir> --backup FILE` and `--restore FILE` do the same on the PC and
  print the time and the peak memory.
- Reset the app (`store_reset`): the store is shut down, the eight JSON files and
  their `.bak`, `.tmp` and `.broken` copies are deleted (a missing file with a `.bak`
  would otherwise be loaded from it), the store is opened again (empty index, so
  `store_delete_orphans` deletes every text and picture) and the default sources are
  added. Nothing else in the folder is touched. `settings.json` is then missing, so
  `guide_on_start` sees a first start. Tested in `test_store` and ui_shots.

## Read marks and deleting articles

- `article_t.read` is saved in the index; the list, the article header and the
  end-of-article box change it.
- `store_delete_articles` deletes the text and every `images/<id>*` file, and records a
  tombstone in `deleted.json` (in the data folder root, because `articles/` is cleaned
  of unknown files). Check feeds skips tombstoned ids, so deleted articles are not offered again.

## Code in the text

- `html.c` keeps a `<pre>` as it is (`add_code`): tags dropped (`<br>` is a new line),
  entities decoded, tabs as 4 spaces, trailing spaces and blank first and last lines
  trimmed. It is one paragraph `\x1C<language>\n<lines>\n\x1D`, never dropped as short.
  The language comes from `data-lang`/`data-language`, or a class `language-x`,
  `lang-x`, `highlight-source-x` or `brush: x`, on the `<pre>` or its first `<code>`;
  `html_code_lang_name` gives the name shown ("py" → Python). Inline `<code>` stays in
  its paragraph.
- Word counts, summaries (`html_plain_text(body, 0)`: no code), `html_text_chars` and
  search skip the marker lines; offsets of notes count the code's characters like any
  text.
- The code font (IBM Plex Mono, `rssreader/fonts/mono/`) is its own text role:
  `text_set_mono` loads it, and `text_mono_begin`/`end` make it the main role (letters it
  lacks come from the fallback) for the layouts and the line metrics in between.
- `ui_article.c`: a code block is a block with `code` set, laid out left to right at 85%
  of the body size, 30000 px wide when it doesn't wrap (`prefs_code_wrap`, Reading →
  Long lines of code). `blk_x`/`blk_w` give where its lines are drawn (scrolled by
  `scroll`), and hit testing, selection and highlights use them. `draw_code_rows` draws
  the box, the band (on each page the box is on), ‹ › and the lines clipped to the box;
  `ui_swipe_at` (from `main_device.c`, which knows where the finger went down) lets
  `article_swipe_at` scroll a box instead of turning the page.
- `export.c`: `B_CODE` blocks, always wrapped to the box; `code_row` draws each row's
  slice of the box, the band at its start or at the top of a page, and marks.

## Pictures in the text

- `html.c` keeps a marker paragraph `\x1E<n>` where an `<img>` sits in the extracted
  content, and returns the picture URLs: the widest `srcset` entry up to 1280 w, else
  `data-src`, `data-lazy-src`, `data-original`, `src`. Pictures under 100 px (by their
  attributes), `data:` URIs and duplicates are skipped.
- Downloading an article fetches up to 12 pictures (`img_process_inline`). The first becomes the
  article picture if there is none; a picture equal to the article picture is dropped;
  a marker whose picture can't be used is removed. A failed download makes the source
  partly done.
- The article screen splits the text at markers into text and picture blocks and
  paginates rows (text lines and pictures); a picture that doesn't fit moves to the
  next page. Summaries and search ignore markers.

## UI

- Every screen is a `screen_t {enter, draw, action, page}`. Hit regions are rebuilt on
  every draw and matched last-added first.
- All layout uses logical x, mirrored with `mx()` in Arabic. Swipes and page keys are
  mirrored too.
- Article text and per-article metadata follow the article's own direction. The date
  inside metadata is wrapped in a directional embedding, so it never splits.
- A full e-ink refresh is forced after 6 partial updates.
- **Themes**: screens always draw with the usual grays. When the canvas goes to the
  screen, a 256-entry table maps each gray between the chosen background and text
  colors; rectangles drawn by `gfx_blit` (pictures) use a second table that keeps their
  tones (or inverts them, by choice). See `gfx_set_palette`.
- **Colors on color readers** (2.7.0): the custom colors are kept as 0xRRGGBB
  (`theme.bg_rgb`/`fg_rgb` in settings, from the lists `prefs_bg_colors` and
  `prefs_fg_colors`), with their grays (luminance) still in `theme.bg`/`fg` for older
  versions and gray screens. `ui_apply_theme` also gives `gfx_set_palette_rgb` a
  256-entry table from the text color to the background color (with the High contrast
  curve); only Custom colors has one. `gfx_color_screen()` is `GetHardwareDepth() > 8`,
  found once (the host has no color screen unless the tests call
  `gfx_set_color_screen`). When both hold, `gfx_update` sends a 24-bit `ibitmap`
  (R, G, B a pixel) made by `gfx_output_region_rgb`: the table for the canvas,
  pictures in their gray, color rectangles in their color; otherwise the 8-bit path
  is unchanged. Readable pairs: 4.5:1 contrast (`prefs_rgb_readable`, WCAG).
  `UI_SHOTS_THEMES=1 build-host/ui_shots …` shoots the main screens again in five
  color pairs, as color and gray readers show them.
- **PDF colors**: `THEMES` in `export.c`, nine sets (background, text, secondary,
  accent, highlight). The first four keep their numbers from 1.x; Cream, Mint, Rose,
  Lavender and Slate (2.7.0) match the screen's custom colors. `test_export` checks
  each set's contrast and makes every cover design in every set. On screen they are a
  row of swatches (`ui_theme_row`), drawn in gray and recorded as color rectangles.
- **Selection**: the device sends a hold (`EVT_POINTERLONG`/`HOLD`) only when the finger
  stayed near where it went down; `ui_hold`, `ui_drag` and `ui_release` reach the article
  page. `text_layout_hit` and `text_layout_range_rects` map points to characters and
  back, bidi included. While dragging, only the band of changed lines is redrawn with
  the fast black-and-white update, at most every 60 ms; the release does a normal
  partial update to bring back the grays. Highlight tap areas are added after the page
  tap zones, so they win.
- **Tag colors**: `tag_swatch` draws a tag's gray pattern with `gfx_blit`, so it keeps
  its tones in every theme, and records the rectangle with `gfx_color_rect`. On the
  device, `gfx_update` paints recorded rectangles with `FillArea(x, y, w, h, 0xRRGGBB)`
  after `DrawBitmap` when `GetHardwareDepth()` is more than 8 (color screens); the
  632 reports 8 and keeps the pattern. Anything filled over a recorded rectangle removes
  it, and `gfx_clear` clears them. `gfx_save_png_color` (host) writes the screen as a
  color reader would show it. `run.log` records the screen depth at start.
- **Tag chips** (`tag_chip`) are mirrored like the rest of the interface; under an
  article's meta line and in list rows they flow in the article's direction.

## Fonts

- The app ships IBM Plex Sans Arabic (Regular, Bold) in `rssreader/fonts/`
  (`FONT_BUNDLED`, scanned first), with its license in `rssreader/licenses/` (see
  Licenses below). It was dropped in 1.3.0 for the reader's own fonts
  and brought back in 1.4.1: some readers have fonts whose cmap and GSUB claim Arabic
  but whose glyphs are boxes, which the scan can't detect. Then the reader's folders, in priority order: `/mnt/ext1/system/fonts`
  (InkView's `USERFONTDIR`, where users add fonts), `/mnt/ext2/system/fonts` (SD card),
  `/ebrmain/fonts` (`SYSTEMFONTDIR`, firmware fonts). A family found twice keeps the first.
- `fonts_scan` opens each file with `FT_New_Face` (header only), skips files without a
  Unicode charmap or without Latin/Arabic letters, and picks per family the face closest
  to weight 400 (regular) and to 700 (bold, from OS/2 `usWeightClass`). A family has
  **Arabic** when its regular face has ا ب ل م ي ه and a GSUB table (HarfBuzz needs it to
  join the letters).
- **Automatic** (`pick_auto`, the first entry of the list, `FONT_AUTO`): the fallback is
  the app's own font when it is there; otherwise the best family with Arabic and Latin (names preferred: Noto Sans Arabic (UI), Noto
  Naskh Arabic, DejaVu Sans, …; then a real bold face). With no such family it is the best
  Arabic-only family plus the best Latin family as the main font, or the best Latin family
  alone. `fonts_apply` hands it to `text.c`; `settings.json` without a font means
  Automatic. `run.log` names the pick.
- **No font with Arabic** (`fonts_arabic_ok` false): Settings shows a notice in English,
  tapping العربية shows it as a message, and a saved Arabic setting is shown in English
  until a font is found. No usable font at all: the startup error (firmware font).
- `text.c` has five font roles: **main** (the chosen font, or Automatic's main font),
  **fallback** (Automatic's fallback, always loaded), **preview** (font list rows and
  PDF export), and **brand** and **brand Arabic** (the name's fonts, see The name
  below). A face id is role × 2 + style, so there are 10 (`TEXT_MAX_FACES` is 16, the
  most the PDF sink and `pdf.c` take). Glyph and HarfBuzz caches are keyed by face id.
- **Fallback**: each paragraph is split into script runs (HarfBuzz script property;
  common and inherited characters join the run around them). A run uses the main font
  only if it has a glyph for every non-ignorable character, otherwise the fallback. The
  per-character choice is made once per paragraph, so measuring and drawing agree, and
  runs are split by bidi level and font before shaping.
- Line height and ascent are the larger of the main and fallback fonts.
- No bold file: HarfBuzz synthetic bold (`hb_font_set_synthetic_bold`) widens advances
  and FreeType `FT_Outline_EmboldenXY` thickens outlines by the same amount.

## The name

- The app is **Al-Saheefa** (الصحيفة, "the newspaper"); before 2.0.0 it was RSS Reader.
  Its files keep their old names (`rssreader.app`, `rssreader-debug.app`, the
  `rssreader/` folder): the updaters of earlier versions accept only those paths
  (`update_path_ok`), and the user's data stays where it is.
- `brand.h` has the names (`BRAND_EN`, `BRAND_AR`) and the fonts' file names. The
  fonts are in `rssreader/fonts/brand/`: Literata 36pt Bold (the English name) and
  Rakkas (the Arabic name), with their licenses in `rssreader/licenses/`. `fonts_scan`
  only reads the top of each folder, so they are never in the font list (nor is the
  code font in `fonts/mono/`).
- `brand_load` hands both files to `text_set_brand`. `text_brand_begin` swaps the main
  and fallback roles for the brand roles until `text_brand_end`, so a layout made in
  between uses Rakkas for Arabic and Literata for Latin through the usual fallback.
  Without the files (or with only one), the name is drawn in the app font, in bold.
  A layout keeps the line metrics of the fonts it was made with (`font_lh`), so it
  draws in the same place after `text_brand_end`, even before any reading font is
  loaded: the splash is drawn then, and ui_shots draws it that way first and checks
  it matches the splash drawn with every font loaded.
- `brand_draw` draws one name: `BRAND_UI` is the interface language's. The Arabic name
  is drawn 18% larger, so both names look the same size. `brand_draw_middle` centers
  a name on a line; Rakkas's letters sit high, so the Arabic name is moved down by a
  fifth of its size.
- Where it shows: the home header (`HEADER_BRAND`: `draw_header_buttons` draws the
  name instead of a title), About & help (both names between rules, like a newspaper's
  masthead), What is Al-Saheefa? (`ui_story.c`), the welcome card of the first-start
  tour, the PDF producer and font names, the user agent, the startup errors, and the
  file names the app writes (sources export, debug report).
- The story is one string per language (`S_STORY_TEXT`) with a small markup: a blank
  line between paragraphs, `## ` for a heading, `@year|name|text` for a newspaper.
  `ui_story.c` lays it out in blocks, and the pages never end on a heading or a
  newspaper's name, nor split an entry.
- **The Applications screen.** The firmware names a user app after its file
  (`rssreader.app` is "Rssreader"), unless the language file has an `@Rssreader=` line.
  It reads `system/language/<lang>.txt` (InkView's `USERLANGPATH`) on top of its own
  translations (`SYSTEMLANGPATH`, or `/ebrmain/cramfs/language` on firmware 6). At each
  start `applabel_update(currentLang(), …)` makes sure that file has
  `@Rssreader`/`@rssreader` and `@Rssreader-debug`/`@rssreader-debug` (both cases,
  because guides differ) with the name in Arabic for an `ar*` language and in English
  otherwise. `applabel_merge` is a pure function (tested in `test_applabel.c`): it
  keeps every other line and the file's line endings, changes only the app's lines
  before the first `[section]`, and returns NULL when nothing changes, so the file is
  written only then. A file with a NUL byte is left alone (the merge works on text). A missing file is made only when the reader's own file gives the
  language's name for its first line. `run.log` has the result and what
  `GetLangText("@Rssreader")` returns. The new name shows after the reader restarts.
- The icon (`appicon.c`): firmware 6.8+ builds the Applications screen from
  `system/config/desktop/view.json` when it exists. `appicon_update` (next to
  `applabel_update`) does nothing without that file. Otherwise it draws the journal as
  line art in the style of the firmware's "Line" icons (`appicon_draw`: a square about
  15 of 32 units with 0.65-unit lines, both measured from the reader's Notes and Apps
  icons on the device; outlines measured
  by distance, 4×4 samples a pixel; drawn 1.1 times larger a unit below the middle;
  focused: white lines in a black circle 1.5 times the square across, as Notes') into 122 px
  8-bit BMPs
  (`appicon_bmp`: gray palette, rows bottom-up) in `system/icons/` (outside
  `applications/`, where the Library would list them), writing them only when they
  differ. Then `appicon_merge` (pure, cJSON, tested in `test_appicon.c`) sets
  `applications.U_rssreader` (path, title, `icon`, `focused_icon`, absolute paths as in
  the KOReader guides) before the firmware's `_comment`, and lists the key in the
  `@General` group (else the first) if no group has it. It returns NULL when nothing
  changes or the text isn't a JSON object (then the file is left alone). The first
  change keeps `view.json.before-al-saheefa`. `run.log` has the result.

## Licenses

- `rssreader/licenses/` holds `LICENSE` (the app), `NOTICES` (the libraries built into
  it), `OFL-IBM-Plex-Sans-Arabic` (the app font), and `OFL-Literata` and `OFL-Rakkas`
  (the name's fonts, since 2.0.0). They have no extension, because the
  reader's Library lists files by extension and showed the old `fonts/OFL.txt`; before
  1.8.0 `NOTICES` was in the data folder root. Both old paths are in
  `packaging/removed-files.txt`.
- `ui_licenses.c` reads a file when it is opened and reflows it: lines wrapped at about
  75 characters are joined (a line shorter than 55 characters, or one that starts an
  item such as `a)` or `1.`, keeps its break), blank lines separate paragraphs, a line
  of `=`/`-` becomes a rule (never at the bottom of a page), and a short line in
  capitals, or the first line after a rule, becomes a bold heading. The texts are
  English, so they are always left to right; the header and pager follow the interface.
- `scripts/package.sh` refuses to package a file with an extension the Library reads.

## Search

`search_normalize` folds Latin and Latin-1 capitals; أ إ آ ٱ → ا, ة → ه, ى → ي; drops
tashkeel (U+064B–U+065F, U+0670), tatweel and invisible bidi marks; collapses white
space. `search_articles` checks titles and summaries in memory and reads an article's
text file only when those don't match. It is a substring match.

## Check feeds

- **Step 1, `sync_check`**: for each source that is on, downloads and parses the feed
  and keeps, in a `headlines_t` in memory, every item that is not stored and not
  deleted (tombstones): title, link, date, feed content and summary, picture URL. New
  ones (not in `seen.json`) come first in each source. A title containing a suggested
  word (`store_title_suggested`, normalized like search) is *suggested*, and *picked*
  in "tick" mode. The overlay line ends as *N headlines, M new* (`SS_HEADLINES`).
- **The headlines page** (`ui_headlines.c`) shows them grouped by source. Opening it
  records every headline in `seen.json` and prunes, for each feed read without error,
  the ids it no longer has. Back drops the headlines.
- **Step 2, `sync_download`**: a new status table with one line per source with picked
  headlines (`sync_status_new_download`). Each picked item goes through
  `download_item`: page fetch and text extraction when the feed's text is short,
  pictures, `store_add_article`. Prune and save at the end. The feeds are not
  downloaded again.
- `sync_run` does both steps and picks everything (command-line tools).

## The overlay

- `sync_status_t` holds one line per source, guarded by a mutex, with a version
  counter. The worker thread (`platform_run_async`) updates it.
- Per source in step 1: feed (*loading*), then the headline counts; in step 2: `0 of N`,
  then one step per article including its page and pictures. Page or picture download
  failures make it *partly done*; feed failures become a reason via `net_error_t`
  (resolve/connect → can't reach resource, timeout, 404/410 → not found, 5xx → server error) or
  *invalid feed* when parsing finds no items.
- The UI thread polls with a 300 ms InkView timer (`platform_timer`), redraws only the
  changed lines with a partial update each, and changes page to keep the busy line
  visible. While the overlay is up, the screen below is not drawn, because the worker
  is changing the store.
- After step 1, the headlines page opens by itself when no feed failed; otherwise the
  footer has **Show headlines**.
- Cancel sets an atomic flag. curl's progress callback aborts the current transfer, and
  the remaining lines become *skipped*. The index is saved after each source, so
  downloaded articles stay. On app exit, `ui_shutdown` cancels and waits up to 5 s.
- No connection at all is detected before the overlay opens (`platform_connect`), so it
  shows one message.

## PDF export

- `export.c` builds the same block list as the article screen (title, meta, link,
  rule, article picture, text and pictures), paginates it and draws each page through
  two backends: the gfx canvas (preview, scaled into a box) or `pdf.c`.
- Layout for PDFs runs in 1/20 pt units. HarfBuzz positions are unhinted, so widths
  are exact. While a `text_sink_t` is set, `text_draw` hands each glyph (face id, glyph
  id, 26.6 position, size, the characters of its cluster) and each line's logical text
  to the sink instead of rasterizing.
- The PDF font is loaded in the text engine's preview role for the export
  (`text_temp_font_begin`), so the fallback works as on screen. A font file over 8 MB,
  or one that can't be loaded, is replaced by Automatic.
- `pdf.c` embeds each face used as a whole file: TrueType as CIDFontType2/FontFile2,
  CFF OpenType as CIDFontType0/FontFile3 `/OpenType`, Identity-H, `/W` for the glyphs
  used, and a ToUnicode CMap from HarfBuzz clusters. Each line is a `/Span` with
  `/ActualText` (bidi controls removed), so copied Arabic comes out in logical order.
  Synthetic bold uses text render mode 2 with a stroke of 4% of the size.
- Pictures are the stored JPEG files, embedded as they are (DCTDecode); the colour
  space comes from the file's SOF marker. Page streams are Flate-compressed.
- Output: `<storage root>/Articles/<YYYY-MM-DD> <title>.pdf` (`/\:*?"<>|` and control
  characters replaced, title cut to 80 bytes, ` (2)` etc. instead of overwriting).

### Books

- `export_book` writes one PDF: the cover (`export_cover.c`) on page 1, then each
  article from a new page with the article export's options, in a document with
  `book = 1` and `page_base` set, so the footer shows the page number counted from the
  cover (alone, without the total).
- The contents is laid out first (`toc_build`), only to know how many pages it takes:
  the articles' page numbers depend on it. It is drawn after the articles, when their
  pages are known, and `pdf_move_pages` moves its pages to just after the cover. Each
  entry is one `/Link` (`/Dest [page /Fit]`). Bookmarks are Contents, then the groups
  with their articles a level under them (`pdf_outline_at`), or every article when not
  grouped. Links and bookmarks name pages by their final position.
- Groups come from `book_arrange` (`group_start`, `group_name`). With `BC_PAGES` each
  group gets a chapter page (`chapter_page`) before its first article and a heading in
  the contents; `BC_CONTENTS` only the heading; `BC_NONE` neither.
- The preview (`export_book_preview_new`) lays out the same documents as
  `export_book`, at the screen's scale, with the same page numbering, and keeps them:
  a page is drawn on request (cover, contents page, chapter page or an article's page).
  While it lives the PDF's font stays loaded, paused for the app's own text.
  `test_export` checks it has the PDF's pages in the same order, and `ui_shots` that
  the preview and the PDF made after it have as many pages.
- Each page's content stream is compressed as the page ends, so a book of 100 articles
  holds one uncompressed page at a time.
- Between articles the progress callback draws on the screen: the PDF sink is unset
  and the temporary font paused (`text_temp_font_pause`), so the dialog uses the app's
  font and none of it reaches the PDF.
- The covers use vector shapes (`pdf_line`, `pdf_polygon`, `pdf_frame`; `exp_poly`
  fills any simple shape, row by row on the screen) and a picture cropped to fill its
  box (`pdf_clip_begin`): the reader's own picture (`exp_jpeg_fill` on `book_cover.jpg`,
  saved gray and at most 1600 px by `img_save_picture` from a JPEG, PNG, BMP or GIF) or
  the first article picture. Without any picture the Picture cover draws Block. The
  book's name is set in the name's fonts (Literata, with Rakkas for Arabic), and so is
  the app's name on each cover. The eight cards on the Cover page are drawn in one font
  session (`export_cover_previews`).
- Output: `<storage root>/Articles/<book name>.pdf` (same character rules, ` (2)`
  etc. instead of overwriting), with the name as the PDF's title.

## Share

QR codes come from Nayuki's qrcodegen (MIT, v1.8.0, `third_party/qrcodegen`): byte mode,
ECC M (boosted when it fits), whole pixels per module (about 62% of the screen width),
4-module quiet zone. The link is percent-encoded (`net_escape_url`) first. InkView has
no clipboard API, so there is no Copy button.

## TLS notes

- The SDK's libcurl uses **NSS**. NSS can't read PEM bundles without libnsspem, so
  `net.c` uses NSS's built-in roots and sets no CAINFO.
- Current firmware (seen on a PB632: ICU 73, OpenSSL 3) ships a libcurl built with
  **OpenSSL**. The app then uses `rssreader/cacert.pem` as CAINFO, in case the system
  CA store is missing.
- The backend is detected at runtime from `curl_version_info()->ssl_version`.
- Certificate verification is always on.
