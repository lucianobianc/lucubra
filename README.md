# Lucubra

<img width="1269" height="1016" alt="image" src="https://github.com/user-attachments/assets/1eba0745-e9b7-4299-a3ab-5c7eada30c52" />


A desktop document reader with Vi-style controls, tabs, text search and selection,
reading themes, and annotations.

## Download

Get the Windows x64 ZIP, Debian 13 amd64 package, Linux x86_64 AppImage, or
source archive from [GitHub Releases](https://github.com/lucianobianc/lucubra/releases).

On Windows, extract the ZIP and run `lucubra.exe`. On Debian, install the
`.deb` with `sudo apt install ./lucubra_0.1.0_amd64.deb`. On Linux, make the
AppImage executable and run it.

## Use

| Command or shortcut | Action |
| --- | --- |
| `o`, `:open` | Open the file picker. Use `j`/`k` to move and `h`/`l` to navigate folders. Use `:open path` to open a document directly. |
| `:links` | Choose a link on the current page with `j/k` and Enter. Click links in navigation mode or use `''` to return after a jump. |
| `:recents` | List recently opened documents. |
| `0` on the start screen, `:restore` | Reopen the last session with each document’s reading settings. Other documents load when you select their tabs. |
| `:b [name]`, `:gb 3` | Bookmark the current position or jump to bookmark 3. |
| `b` | Open a bookmark title field in the bottom bar. Enter saves and Esc cancels. |
| `Ctrl+1`–`Ctrl+9`, `Ctrl+0` | Jump to bookmark 1–9 or 10. |
| `Ctrl+Tab`, `:rb 3`, `:db 3` | Toggle bookmarks, rename bookmark 3, or delete it. |
| `:outline`, `:bookmarks` | Toggle the outline or bookmarks panel. |
| `h` / `j` / `k` / `l` | Scroll left, down, up, or right. |
| `''` | Toggle between the current reading position and the position before the last jump. |
| `Space` / `Shift+Space`, `:12` | Go to the next page, previous page, or page 12. |
| `J` / `K`, `H` / `L` | Jump to the next/previous outline section or previous/next chapter. |
| `/`, then `n` / `p` | Find text, then go to the next or previous match. |
| `Tab` | Toggle the outline while reading or autocomplete in the command field. |
| `+` / `-`, Ctrl + mouse wheel | Zoom in or out. |
| `:zoom 150%`, `:z 150` | Set zoom to a percentage from 50% to 600%. |
| `1` / `2`, `r` / `R`, `t` | Switch page layout, rotate, or cycle reading themes. |
| `Alt+1`–`Alt+9`, `:tab 3` | Switch PDF tabs. |
| `Shift+Tab`, `:tabs` | Toggle the tab bar. |
| `x`, `:q` | Close the focused popup, panel, or PDF tab, or quit Lucubra with `:q`. |
| `Shift+X` | Reopen the last closed PDF tab with its reading settings. |
| `Ctrl+C`, `Ctrl+S` | Copy selected text or save annotations. |
| Right-click, `?` | Open the toolbox or show the full shortcut guide. |

Annotations are saved alongside the document in a `.lucubra.json` file. Existing
Nightreader annotations and recent files are carried over.

EPUB books use stable pagination. Zoom controls their displayed size, and resizing
the window preserves page numbers, bookmarks, and annotations. The MuPDF build
opens EPUB through the file picker, `:open`, recent files, and the command line.
Advanced EPUB CSS may render with reduced fidelity in MuPDF.

Light keeps the document in its original colors and follows the system theme for the
interface. Dark, Sepia, and Burgundy also theme the interface and tab bar.

## Build

Install a C++17 compiler, CMake, Ninja, pkg-config, Qt 6, and the development
package for your selected document backend (MuPDF 1.25 or newer by default,
`libmupdf-dev` on Debian). Run `make test` to build and test, then `make install`
to install in `~/.local`.

The document backend is selected at build time. MuPDF is the default.
For an existing build directory, select it explicitly if Poppler was previously cached.

```sh
make test BUILD_DIR=build-mupdf CMAKE_ARGS="-DLUCUBRA_PDF_BACKEND=mupdf"
make install BUILD_DIR=build-mupdf CMAKE_ARGS="-DLUCUBRA_PDF_BACKEND=mupdf"
```

Install Poppler's Qt 6 development package and use `-DLUCUBRA_PDF_BACKEND=poppler`
to select Poppler explicitly. Each build
links only its selected backend. MuPDF builds support PDF and DRM-free EPUB. Poppler builds support PDF.
MuPDF is available under AGPLv3 or a commercial license. Builds using its AGPL
version combine GPLv3 and AGPLv3 code under section 13 of both licenses and must
meet the AGPLv3 requirements for the combination.

The **Release packages** workflow builds downloadable artifacts on demand.
A tag matching the CMake version, such as `v0.1.0`, also attaches them to a
draft release.

Lucubra is licensed under the [GNU General Public License](LICENSE), either
version 3 or, at your option, any later version (`GPL-3.0-or-later`).
