# Lucubra

A desktop PDF reader with Vim-style controls, tabs, text search and selection,
reading themes, and annotations.

## Download

Get the Windows x64 ZIP, Debian 13 amd64 package, Linux x86_64 AppImage, or
source archive from [GitHub Releases](https://github.com/lucianobianc/pdf_reader/releases).

On Windows, extract the ZIP and run `lucubra.exe`. On Debian, install the
`.deb` with `sudo apt install ./lucubra_0.1.0_amd64.deb`. On Linux, make the
AppImage executable and run it.

## Use

Open a PDF with Ctrl+O or `:open`. Press `?` for the full shortcut guide, or
right-click a page for the toolbox. Annotations are saved alongside the PDF
in a `.lucubra.json` file.
Existing Nightreader annotations and recent files are carried over.

## Build

Install a C++17 compiler, CMake, Ninja, pkg-config, Qt 6, and Poppler's Qt 6
development package. Run `make test` to build and test, then `make install`
to install in `~/.local`.

The **Release packages** workflow builds downloadable artifacts on demand.
A tag matching the CMake version, such as `v0.1.0`, also attaches them to a
draft release.

[GPL v2](LICENSE)
