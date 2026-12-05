#pragma once
#include "document.h"
#include <functional>

// Exactly one implementation is selected at build time.
class DocumentEngine {
public:
    static bool supportsEpub();
    static std::unique_ptr<DocumentEngine> open(const QString &path);
    ~DocumentEngine();
    int pageCount() const;
    QSizeF pageSize(int page) const;
    QImage render(int page, double zoom, const std::function<bool()> &shouldAbort = {}) const;
    QVector<TextGlyph> textGlyphs(int page) const;
    QVector<DocumentLink> links(int page) const;
    QList<QRectF> findText(int page, const QString &query) const;
    QVector<OutlineEntry> outline() const;
private:
    struct Impl;
    explicit DocumentEngine(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};
