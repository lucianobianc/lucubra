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

Keys in sequences such as `gp` are pressed one after another. Prefixes show their
available continuations in the bottom bar. Enter confirms input and Esc cancels.

| Keys | Action |
| --- | --- |
| `o` | Enter a document path. Tab completes files and folders. |
| `gr`, `gs`, `0` on the start screen | Recent files, restore session, or restore from the start screen. In recents use j/k, Enter, 1–9, or g followed by a number and Enter. |
| `h` / `j` / `k` / `l`, `d` / `u` | Scroll smoothly, or move half a screen down/up. Hold `hjkl` to keep scrolling. |
| `Space` / `Shift+Space`, `gg` / `G`, `gp` | Next/previous page (or pair of pages in two-page view), first/end, or enter a page number. |
| `J` / `K`, `H` / `L`, `gc` | Next/previous section, previous/next chapter, or enter a chapter number. |
| `gl`, `''` | Choose a link on the current page or return to the position before the last jump. |
| `/`, then `n` / `p` | Find text, then next/previous match. |
| `Tab`, `Ctrl+Tab`, `fo`, `fb` | Toggle outline/bookmarks or focus their lists. Esc returns to the document, x hides the focused panel. |
| `b`, `gb`, `Ctrl+1`–`Ctrl+9`, `Ctrl+0` | Enter an optional bookmark title, enter a bookmark number, or jump to bookmarks 1–10. |
| `r` / `d` in bookmarks | Rename/delete the selected bookmark. |
| `+` / `-`, Ctrl + mouse wheel, `z` | Zoom or enter a percentage (50–600%). |
| `1` / `2`, `r` / `R` | Single/double pages with cover alone, or rotate clockwise/counterclockwise. |
| `t`, `T` | Cycle themes or select light, dark, sepia, or burgundy. Tab completes names. |
| `[`, `]` | Decrease/increase filter intensity by 10% (0% original colors, 100% full filter). Each tab keeps its own values per theme; new tabs start at the defaults. |
| `Shift+[` / `Shift+]`, `Ctrl+[` / `Ctrl+]` | Decrease/increase contrast or saturation (0–200%, 100% neutral). Kept per tab and theme, like intensity. |
| `Alt+1`–`Alt+9`, `Alt+0`, `gt` | Switch tabs 1–10 or enter any tab number. |
| `Shift+Tab`, `x`, `gx`, `Shift+X` | Toggle tab bar, close current/specified tab, or reopen the last closed tab. |
| `Ctrl+C`, `Ctrl+S`, `Ctrl+Z` | Copy selection, save annotations, or undo an annotation change. |
| Right-click, `a`, `?` | Open the toolbox or show the full shortcut guide. |
| `q`, `ZZ` | Quit, or save and quit. |

Annotations are saved alongside the document in a `.lucubra.json` file. Existing
Nightreader annotations and recent files are carried over.

EPUB books use stable pagination. Zoom controls their displayed size, and resizing
the window preserves page numbers, bookmarks, and annotations. The MuPDF build
opens EPUB through the `o` path field, recent files, and the command line.
Advanced EPUB CSS may render with reduced fidelity in MuPDF.

Light keeps the document in its original colors and follows the system theme for the
interface. Dark, Sepia, and Burgundy also theme the interface and tab bar.

## Build

Install a C++17 compiler, CMake, Ninja, pkg-config, Qt 6, and the development
package for your selected document backend (MuPDF 1.23 or newer by default,
`libmupdf-dev` on Debian). Run `make test` to build and test, then `make install`
to install in `~/.local`.

Ubuntu 24.04 ships MuPDF as a static library without its link dependencies. Also install
`libgumbo-dev libharfbuzz-dev libjbig2dec0-dev libjpeg-dev libmujs-dev libopenjp2-7-dev`.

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
