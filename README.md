# Nightreader

A desktop PDF reader with vi-style navigation, annotations, and night reading modes.

- Scroll continuously through pages and navigate chapters from the keyboard.
- Read in light, dark, sepia, or burgundy mode.
- Add highlights, freehand drawings, and text boxes in your choice of color.
- Browse the document outline in a collapsible sidebar.
- Save annotations separately, keeping the original PDF untouched.

## Build and run

Requires a C++17 compiler, CMake 3.20 or later, Qt 6.2 or later, Poppler's Qt 6
bindings, and pkg-config.

On Debian / Ubuntu:

```sh
sudo apt install build-essential cmake ninja-build pkg-config qt6-base-dev libpoppler-qt6-dev
```

On FreeBSD:

```sh
sudo pkg install cmake ninja pkgconf qt6-base poppler-qt6
```

From the repository directory:

```sh
make
make install
~/.local/bin/nightreader document.pdf
```

Builds are tested on Linux. FreeBSD builds have not been verified yet.

Installation defaults to `~/.local`, without requiring root. To use another path:

```sh
make install PREFIX=/your/install/path
```

Use `make clean` to remove build outputs. It leaves installed files in place.
You can also build, install, and clean in one step: `make install clean`.

## Desktop integration

After `make install`, Nightreader appears in application menus and launchers such
as XFCE's App Finder. It is also available under **Open With** for PDF files.

To use it as your default PDF reader, select Nightreader in your file manager's
**Open With** settings, or run:

```sh
xdg-mime default nightreader.desktop application/pdf
```

The launcher works without adding `~/.local/bin` to your `PATH`. If you install
with a custom `PREFIX`, its `share` directory must be in `XDG_DATA_DIRS` for menus
to find the application.

## Keyboard navigation

| Key | Action |
| --- | --- |
| `h`, `j`, `k`, `l` | Scroll left, down, up, right |
| `J`, `K` | Next / previous page |
| `H`, `L` | Previous / next chapter start |
| `d`, `u` | Scroll half a screen down / up |
| `gg`, `G` | First page / end of last page |
| `Tab` | Show or hide the document outline |
| Right-click or `a` | Open annotation tools |
| `t` | Cycle through reading modes |
| `Esc` | Cancel a command or return to navigation |
| `+`, `-`, Ctrl + mouse wheel | Zoom in / out (50–600%) |
| `1`, `2` | Switch to single-page or two-page view |
| `r`, `R` | Rotate the document view 90° clockwise / counterclockwise |
| `Ctrl+O` | Open a PDF |
| `Ctrl+C` | Copy selected PDF text |
| `/`, `n`, `p` | Open find mode, then go to the next or previous match |
| `Ctrl+S` | Save annotations |
| `Ctrl+Z` | Undo an annotation change |
| `Alt+1`–`Alt+9`, `Alt+0` | Switch to tab 1–9 or tab 10 |
| `Shift+Tab` | Hide or show the tab bar when multiple PDFs are open |
| `x` | Close the current PDF tab |
| `?` | Show help |

Pages appear one below the other, so you can see the end of one and the beginning
of the next together. Use the mouse wheel or `j`/`k` to scroll continuously.
`J` and `K` jump to the next or previous page.

In navigation mode, drag across text on a page to select it and press Ctrl+C
to copy it. Selection works within one page at a time and requires a text layer
in the PDF.

Press `/`, type a query, and press Enter to find text throughout the PDF.
Search ignores case and highlights the active match. In find mode, `n` and
`p` cycle through matches, `/` starts a new search, and Esc returns to reading.
Each tab keeps its own search.

In two-page view, the cover stays on its own and the remaining pages appear in
continuous rows of 2–3, 4–5, and so on. Use **Two-page view** in the right-click
toolbox or switch with `1` and `2`.

Start Nightreader without a PDF to see the most recently opened files. Click a
file to reopen it, or use Ctrl+O to browse. While reading, right-click
a page for **Open recent…**. The recent-files dialog also opens
with `:recents`. In either list, use `j` and `k` to move down and up, or press
`1`–`9` to open a numbered entry immediately. For any entry through 15, type
its number after `:` and press Enter. Double-click a file or press Enter on the
selected row to open it from the dialog. Esc closes the dialog.

Each PDF opens in its own tab and keeps its place and view settings. Opening
an already open PDF activates its tab. The bar appears at the top when at
least two tabs are open. Click a title to switch or its × to close. The
numbered titles show up to 25 characters, with the full title on hover. Tab
shortcuts also work with the bar hidden. Closing the last tab returns to
recent PDFs.

The outline sidebar opens automatically only when the PDF has an outline.
Chapters follow the first level of the document outline. From within a chapter,
`H` returns to its beginning; press it again to reach the preceding chapter.
Subsections are accessible through the sidebar. Chapter navigation requires a
PDF with an outline.

### Commands

Press Tab while typing a command to complete its name or a supported keyword
argument. Press Tab again to cycle through matches, and Enter to run the command.

Type `:` to enter a command, then press Enter to run it or Esc to cancel.
Page and chapter numbers start at 1.

| Command | Action |
| --- | --- |
| `:o`, `:open` | Open the file picker |
| `:o document.pdf`, `:open document.pdf` | Open a PDF by path |
| `:recents` | Choose a recently opened PDF |
| `:tab 3` | Switch to tab 3 |
| `:tabclose`, `:tabclose 3` | Close the current tab or tab 3 |
| `:single`, `:double` | Switch to single-page or two-page view |
| `:rotate`, `:rotate right` | Rotate the document view 90° clockwise |
| `:rotate left` | Rotate the document view 90° counterclockwise |
| `:s`, `:save`, `:w`, `:write` | Save annotations |
| `:wq` | Save annotations and close the reader |
| `:q`, `:quit` | Close the reader |
| `:h`, `:help` | Show help |
| `:t`, `:theme` | Cycle through reading modes |
| `:t dark`, `:theme dark` | Choose a reading mode |
| `:12`, `:#12`, `:p 12`, `:page 12` | Go to page 12 |
| `:c`, `:chapter` | Open the chapter list |
| `:c 3`, `:chapter 3` | Go to chapter 3 |
| `:c next`, `:chapter next` | Go to the next chapter |
| `:c prev`, `:chapter prev` | Go to the previous chapter start |

After `:o ` or `:open `, press Tab to complete a PDF or directory path. Tab
cycles through matches. Press Enter on a directory to continue completing
inside it, or Enter on a PDF to open it. Paths may be absolute, relative to
the working directory, or start with `~/`. You can quote paths with spaces,
for example `:open "my documents/book.pdf"`.

In the chapter list, use the arrow keys to choose a chapter and Enter to open it.
Esc closes the list.

## Reading modes

Press `t` to cycle through **Light**, **Dark**, **Sepia**, and **Burgundy**.
To choose directly, use `:theme light`, `:theme dark`, `:theme sepia`, or
`:theme burgundy`. Reading modes are also available in the right-click toolbox.

The filter applies to the whole page, including photos and figures. Annotations
keep their selected colors.

## Annotations

Right-click on a page to open the floating toolbox. Its buttons use icons; hover
over one to see its name. Choose a tool, color, and stroke thickness, then return
to the document to annotate. You can also open the toolbox with `a`.

- **Highlight:** drag a rectangle over the area to highlight.
- **Draw:** draw with the mouse and choose a stroke thickness.
- **Text:** drag a box, enter your text, and confirm. Text wraps within the box.
- **Eraser:** click or drag over a highlight, drawing, or text box to remove it.
- **Navigate:** return to reading. You can also press Esc.

The eraser removes an entire annotation at a time. Use Ctrl+Z to undo an addition
or removal. Text boxes cannot yet be edited or resized; erase and recreate them
to make changes. Undo history resets when you close the document.

Annotations save automatically to `document.pdf.nightreader.json` beside the PDF.
Keep both files together when moving or sharing your notes. You need write access
to that directory. If saving fails, the status bar shows the error; Ctrl+S retries.
Nightreader warns before you leave a document with unsaved changes. `:wq` keeps
the reader open if saving fails.

## Current limitations

- Password-protected PDFs are not supported.
- Highlights cover rectangular areas rather than following selected text.
- Large or complex pages may pause the interface while rendering.
- Editing the same annotation file in multiple windows is not supported.

## Development

Nightreader uses C++17, Qt 6, and Poppler. To run the tests after building:

```sh
make test
```

Tests run without a desktop session. Common build options:

```sh
make BUILD_TYPE=Debug
make JOBS=4
make BUILD_TESTING=OFF
```

`make install DESTDIR=/tmp/package PREFIX=/usr/local` installs into a staging
directory for packaging. GNU make and FreeBSD make are supported.

## License

[GNU GPL v2](LICENSE).
