#pragma once
#include "text_glyph.h"
#include <QImage>
#include <QMetaType>
#include <QString>
#include <QUrl>
#include <memory>
#include <QVector>
class DocumentEngine;

struct OutlineEntry {
    QString title;
    int page = -1; // Local zero-based destination, or -1 for a non-navigable entry.
    double top = 0; // Fraction of the page height.
    QVector<OutlineEntry> children;
};

struct DocumentLink {
    QRectF bounds; // Normalized source rectangle.
    int page = -1; // Internal destination, or -1 for an external URL.
    QPointF position;
    QUrl url;
};

struct Chapter {
    QString title;
    int page; // Zero-based, like Document::render().
};

class Document {
public:
    Document();
    ~Document();
    bool open(const QString &path, QString &error);
    static bool supportsEpub();
    static bool supportsFile(const QString &path);
    int pageCount() const;
    QImage render(int page, double zoom) const;
    QSizeF pageSize(int page) const;
    QVector<TextGlyph> textGlyphs(int page) const;
    QVector<DocumentLink> links(int page) const;
    QList<QRectF> findText(int page, const QString &query) const;
    static QSize rasterSize(QSizeF points, double zoom);
    static QSize displaySize(QSizeF points, double zoom);
    QVector<OutlineEntry> outline() const;
    QVector<Chapter> chapters() const;
    QString path() const { return path_; }
    QString fingerprint() const { return fingerprint_; }
private:
    std::unique_ptr<DocumentEngine> engine_;
    QString path_;
    QString fingerprint_;
};

Q_DECLARE_METATYPE(DocumentLink)
