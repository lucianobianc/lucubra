#pragma once
#include <QColor>
#include <QIcon>

enum class ReaderIcon {
    Navigate, Highlight, Draw, Text, Eraser, Color, Undo, Save, Outline, Help,
    Light, Dark, Sepia, Burgundy, ThinStroke, MediumStroke, ThickStroke, Recents, TwoPages,
    Bookmarks, AddBookmark, Find, RotateRight, RotateLeft
};

// Original vector artwork, distributed under the project's GPL-3.0-or-later license.
QIcon readerIcon(ReaderIcon icon, QColor foreground);
