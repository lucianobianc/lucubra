#pragma once
#include "text_glyph.h"
#include <QImage>
#include <QString>
#include <memory>
#include <poppler-qt6.h>

struct Chapter {
    QString title;
    int page; // Zero-based, like Document::render().
};

class Document {
public:
    bool open(const QString &path, QString &error);
    int pageCount() const;
    QImage render(int page, double zoom) const;
    static QImage renderPage(Poppler::Document *document, int page, double zoom,
        Poppler::Page::ShouldAbortQueryFunc shouldAbort = nullptr, const QVariant &payload = {});
    QSizeF pageSize(int page) const;
    QVector<TextGlyph> textGlyphs(int page) const;
    QList<QRectF> findText(int page, const QString &query) const;
    static QSize rasterSize(QSizeF points, double zoom);
    static QSize displaySize(QSizeF points, double zoom);
    QVector<Poppler::OutlineItem> outline() const;
    QVector<Chapter> chapters() const;
    QString path() const { return path_; }
    QString fingerprint() const { return fingerprint_; }
private:
    std::unique_ptr<Poppler::Document> pdf_;
    QString path_;
    QString fingerprint_;
};
