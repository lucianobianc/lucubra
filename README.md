# Lucubra

<img width="1269" height="1016" alt="Lucubra showing a document with its outline" src="https://github.com/user-attachments/assets/1eba0745-e9b7-4299-a3ab-5c7eada30c52" />

A PDF and EPUB reader driven by the keyboard, with keys inspired by Vi and Vimium.
It has tabs, text search, link hints, reading themes, bookmarks and annotations.

## Install

Download the Windows ZIP, Debian package or Linux AppImage from
[Releases](https://github.com/lucianobianc/lucubra/releases).

- **Windows:** extract the ZIP and run `lucubra.exe`.
- **Debian:** `sudo apt install ./lucubra_*_amd64.deb`
- **Other Linux:** make the AppImage executable and run it.

## Keys

Press `?` in the app for the full list, or see `man lucubra`. Keys such as `gg` are
pressed one after another, and the bottom bar shows what may follow. A number typed
first is a count: `5j` scrolls five steps, `42G` goes to page 42 and `3gt` to tab 3.
`Esc` or `Ctrl+[` cancels.

| Keys | Action |
| --- | --- |
| `j` `k` `h` `l`, `d` `u` | Scroll, or move half a screen |
| `Space`, `Shift+Space` | Next or previous page (a pair of pages in two-page view) |
| `gg` or `Home`, `G` or `End` | First page or end; with a count, that page |
| `0` | Center the page horizontally |
| `J` `K`, `L` `H` | Next or previous section, next or previous chapter |
| `f` | Link hints: type the letters shown over a link to follow it |
| `''` | Back to the position before the last jump |
| `m` + letter, `'` + letter | Mark a position, return to it |
| `/`, `n` `N` | Find text, next or previous match |
| `Tab`, `B` | Show and focus the outline or bookmarks; again to hide |
| `b`, `Ctrl+1`–`Ctrl+0` | Add a bookmark, jump to bookmarks 1–10 |
| `+` `-`, `z` | Zoom, or type a percentage |
| `s`, `r` `R` | Single or two-page view, rotate |
| `t`, `T` | Next theme, or choose light, dark, sepia or burgundy |
| `o`, `gr`, `gs` | Open a file, recent files, restore the last session |
| `gt` `gT`, `Alt+1`–`Alt+0` | Next or previous tab, tabs 1–10 |
| `x`, `X`, `Shift+Tab` | Close a tab, reopen the last closed tab, show the tab bar |
| `a`, right-click | Annotation tools: highlight, draw, text and eraser |
| `qq`, `ZZ` | Quit, or save annotations and quit |

Bookmarks and annotations are saved next to the document in
`<document>.lucubra.json`; the document itself is never changed.

## Build

Install a C++17 compiler, CMake, Ninja, pkg-config, Qt 6 and MuPDF 1.23 or newer
(`qt6-base-dev libmupdf-dev` on Debian). On Ubuntu 24.04, also install
`libgumbo-dev libharfbuzz-dev libjbig2dec0-dev libjpeg-dev libmujs-dev libopenjp2-7-dev`.

```sh
make test      # build and run the tests
make install   # install in ~/.local
```

To build with Poppler instead of MuPDF, which reads PDF only, install Poppler's Qt 6
package (`libpoppler-qt6-dev`) and add `CMAKE_ARGS="-DLUCUBRA_PDF_BACKEND=poppler"`.

## License

Lucubra is licensed under the [GNU General Public License](LICENSE), version 3 or
later. Builds with MuPDF use its AGPLv3 version: they combine GPLv3 and AGPLv3 code
under section 13 of both licenses and must meet the AGPLv3 requirements.
