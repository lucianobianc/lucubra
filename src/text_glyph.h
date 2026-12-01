#pragma once
#include <QRectF>
#include <QString>

struct TextGlyph {
    QRectF bounds; // Fractions of the unrotated page.
    QString text;
    QChar separatorAfter;
};
