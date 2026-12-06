#pragma once
#include <QMap>
#include <QPoint>
#include <QPointF>
#include <QString>
#include <QVariantMap>

// A position set with m and a letter, like a bookmark kept only with the tab.
struct Mark {
    int page;
    QPointF position; // Fractions of the page, as for bookmarks.
};

// Everything needed to reopen a document where and how it was being read.
struct ReadingState {
    QString path;
    int page = 0;
    QPoint scrollPosition;
    int theme = 0;
    double zoom = 1;
    int rotation = 0; // Quarter turns clockwise.
    bool twoPages = false;
    bool outlineVisible = true;
    bool bookmarksVisible = false;
    QMap<QChar, Mark> marks;

    // The map format is stored in the settings for session restore.
    QVariantMap toVariant() const;
    static ReadingState fromVariant(const QVariantMap &map);
};
