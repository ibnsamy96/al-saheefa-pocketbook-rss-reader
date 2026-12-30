# Al-Saheefa · الصحيفة

**Al-Saheefa** (الصحيفة, said *as-sa-HEE-fa*: Arabic for "the newspaper") is a simple
news reader (RSS and Atom) for the PocketBook 632 (Touch HD 3). It has full Arabic
support, an Arabic or English interface, offline reading with all of an article's
pictures, a headlines page to pick what to download, followed and muted words, search, filters,
read marks, reading times, your choice of font, PDF export, a full backup in one file,
and a QR code to open any article on your phone. Before version 2.0.0 it was called RSS Reader.

The name remembers the Arabic newspapers that carried the awakening of the 19th century
and the struggles for independence of the 20th. The app tells their story in
Settings → About & help → **What is Al-Saheefa?**

## What it does

- **Headlines first**: Check feeds shows each source's new headlines; download only the
  ones you want, with their full text and pictures, for reading offline.
- **Arabic and English**: the whole interface in either language, right-to-left done
  properly, and Arabic text shaped and joined in every font.
- **Reading your way**: your choice of font, sizes and spacing, light, dark or custom
  colors (in real color on color readers), and reading modes for high contrast, easy
  reading and large print.
- **Highlights and notes**: select text in an article to highlight it and add a note;
  see them all in Notes and export them.
- **Tags, filters and search**: tag articles and sources, filter the list, and search
  every downloaded article.
- **Remote control**: from your phone's browser on the same Wi-Fi (or the phone's
  hotspot), manage sources, followed and muted words and tags, check feeds and download
  the headlines you pick.
- **Books**: tick articles and make one PDF book, with eight cover designs in nine
  colors, chapters, contents and a preview of every page.
- **PDF export** of any article, with templates, colors, a header and a footer.
- **A full backup** in one file, a statistics page, a QR code to open any article on
  your phone, and updates from inside the app.

| The news list | القائمة | An article | مقالة |
| --- | --- | --- | --- |
| <img src="screenshots/list-en.png" width="200"> | <img src="screenshots/list-ar.png" width="200"> | <img src="screenshots/article-en.png" width="200"> | <img src="screenshots/article-ar.png" width="200"> |

| Highlights and notes | Make a book: the cover | معاينة الكتاب | Custom colors on a color reader |
| --- | --- | --- | --- |
| <img src="screenshots/highlights-en.png" width="200"> | <img src="screenshots/book-cover-en.png" width="200"> | <img src="screenshots/book-preview-ar.png" width="200"> | <img src="screenshots/custom-colors-color-en.png" width="200"> |

**More screenshots** of every screen, in English and Arabic, are in
[docs/screenshots.md](docs/screenshots.md).

## Install

Download `al-saheefa-pocketbook.zip` from the newest release on the
[Releases page](https://github.com/ibnsamy96/al-saheefa-pocketbook-rss-reader/releases). That is all
you need. The release also has `al-saheefa-debug.zip`, which is only for reporting a problem
(see [Troubleshooting](docs/guide.md#troubleshooting)). (Before 2.0.0 they were `rssreader-pocketbook.zip` and
`rssreader-debug.zip`.)

1. Connect the reader to a computer by USB. It shows up as a drive.
2. Unzip `al-saheefa-pocketbook.zip` on the computer. Copy everything inside it into the
   **`applications`** folder on the reader. Don't copy the zip file itself, because the
   reader cannot open it.
   ```
   applications/rssreader.app            the app
   applications/rssreader/               the app's font, sample sources file, licenses, your data
   ```
3. Eject the reader. The app appears in the Applications menu as **Rssreader** at
   first. Once it has run, and the reader has restarted, it is called **Al-Saheefa**
   (**الصحيفة** when the reader is in Arabic; see [The name and icon in the Applications menu](docs/guide.md#the-name-and-icon-in-the-applications-menu)).

The files keep their names from before 2.0.0 (`rssreader.app`, the `rssreader` folder),
so updates from every earlier version keep working and your data stays where it is.

To update, use **Settings → Check for updates** (see Updating below), or copy the new
files over the old ones. Your sources and articles are kept either way.
To uninstall, delete `rssreader.app`, the `rssreader` folder and, if you installed it,
`rssreader-debug.app`.

## Use

The app starts with two feeds, **بي بي سي عربي** (BBC News in Arabic) and **BBC News**.
Tap **Check feeds** to see their headlines and download the ones you want, then tap an
article to read it. On the first start the app asks for your language and shows a short
guide to its buttons (see it again in Settings → **How to use**).

The bottom bar has **Check feeds**, **Select** (pick articles to mark, star, tag, delete
or make a book), **Notes** and **Settings**. The top bar has the Library, tags,
filters and search.

**The full guide**, screen by screen (the news list, filters, tags, reading, highlights,
statistics, PDF export, books, sources, settings, fonts, backup, your data and
troubleshooting), is in [docs/guide.md](docs/guide.md).

### Updating

**Settings → Check for updates** connects to Wi-Fi and looks for a newer release. If
there is one, it shows what's new; **Update** downloads only the files that changed and
installs them. If anything goes wrong, or you cancel, nothing is changed. Your
settings, sources and articles are kept. More in
[docs/guide.md](docs/guide.md#updating).

## Known limitations

- **No Copy button for links.** PocketBook's app toolkit (InkView) has no clipboard,
  and no other app on the reader could paste a link anyway. The share screen shows a
  QR code and the link as text instead.
- Fonts in TrueType Collection files (`.ttc`) are not listed, and a font's italic
  version is not used.
- Search finds the words exactly as typed, after the spelling folding above. It
  doesn't handle other word forms (for example, singular and plural).
- Typing uses the reader's own keyboard. How Arabic looks while you type depends on
  the firmware, but the saved text displays correctly in the app.
- WebP pictures are not supported (JPEG, PNG, GIF and BMP are).
- Downloading many articles can take a minute or more, because each article's full
  page is downloaded for offline reading.
- At most 12 pictures per article are downloaded. Very small pictures (icons) are
  skipped.
- Text taken from web pages may sometimes include a stray line. If the page can't be
  downloaded, only the feed's short summary is shown.
- Feeds that need a login or JavaScript are not supported.
- Code inside a sentence (a word in a code font on the web page) is shown in the
  sentence's own font; only code blocks get the code font and the box. Code has no
  syntax colors.
- Portrait orientation only.

## For developers

- [docs/guide.md](docs/guide.md): the full guide to every screen.
- [docs/screenshots.md](docs/screenshots.md): screenshots of every screen.
- [docs/building.md](docs/building.md): building, packaging, PC tools and tests.
- [docs/architecture.md](docs/architecture.md): code layout, data files and design notes.
- [docs/device-testing.md](docs/device-testing.md): on-device checklist and debugging.
- [docs/releasing.md](docs/releasing.md): versions, releases and how in-app updates work.

## License

The app is released under the [MIT License](LICENSE).

It includes the projects below. Their copyright and license notices are in
[`packaging/NOTICES`](packaging/NOTICES), which is installed on the reader as
`rssreader/licenses/NOTICES`.

- cJSON (MIT), stb_image (public domain / MIT), HarfBuzz (MIT), and the QR Code
  generator by Project Nayuki (MIT). Their sources are in `third_party/`.
- On the reader, the app is linked with the PocketBook SDK's GNU FriBidi (LGPL 2.1),
  Expat (MIT) and FreeType (FreeType License). All of the app's source and build
  scripts are here, so you can rebuild it against another FriBidi (see
  [docs/building.md](docs/building.md)).
- The font IBM Plex Sans Arabic (SIL Open Font License 1.1, [`fonts/OFL.txt`](fonts/OFL.txt)),
  installed as `rssreader/fonts/`, with its license as
  `rssreader/licenses/OFL-IBM-Plex-Sans-Arabic`.
- The fonts of the app's name, both under the SIL Open Font License 1.1, installed in
  `rssreader/fonts/brand/`: [Literata](https://github.com/googlefonts/literata) 36pt
  Bold for the English name ([`fonts/brand/OFL-Literata.txt`](fonts/brand/OFL-Literata.txt))
  and [Rakkas](https://github.com/zeynepakay/Rakkas) for the Arabic name
  ([`fonts/brand/OFL-Rakkas.txt`](fonts/brand/OFL-Rakkas.txt)). Their licenses are
  installed as `rssreader/licenses/OFL-Literata` and `OFL-Rakkas`.

On the reader, the license files (`LICENSE`, `NOTICES` and the fonts' licenses) have no
extension, so the Library doesn't list them. Read them in **Settings → About & help →
Licenses**.
