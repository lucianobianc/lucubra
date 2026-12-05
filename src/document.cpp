#include "document.h"
#include "document_engine.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <cmath>

Document::Document() = default;
Document::~Document() = default;

bool Document::supportsEpub() { return DocumentEngine::supportsEpub(); }

bool Document::supportsFile(const QString &path)
{
    const auto suffix = QFileInfo(path).suffix();
    return suffix.compare("pdf", Qt::CaseInsensitive) == 0 ||
        (supportsEpub() && suffix.compare("epub", Qt::CaseInsensitive) == 0);
}

bool Document::open(const QString &path, QString &error)
{
    if (QFileInfo(path).suffix().compare("epub", Qt::CaseInsensitive) == 0 && !supportsEpub()) {
        error = QStringLiteral("EPUB support requires a build with the MuPDF backend.");
        return false;
    }
    auto candidate = DocumentEngine::open(path);
    if (!candidate) {
        error = QStringLiteral("Could not open the document. Check that it is valid and does not require a password or DRM.");
        return false;
    }
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) {
        error = QStringLiteral("Could not read the document.");
        return false;
    }
    engine_ = std::move(candidate);
    path_ = QFileInfo(path).canonicalFilePath();
    fingerprint_ = QString::fromLatin1(hash.result().toHex());
    return true;
}

int Document::pageCount() const { return engine_ ? engine_->pageCount() : 0; }

QImage Document::render(int page, double zoom) const
{
    return engine_ ? engine_->render(page, zoom) : QImage{};
}

QSizeF Document::pageSize(int page) const
{
    return engine_ ? engine_->pageSize(page) : QSizeF{};
}

QVector<TextGlyph> Document::textGlyphs(int page) const
{
    return engine_ ? engine_->textGlyphs(page) : QVector<TextGlyph>{};
}

QVector<DocumentLink> Document::links(int page) const
{
    return engine_ ? engine_->links(page) : QVector<DocumentLink>{};
}

QList<QRectF> Document::findText(int page, const QString &query) const
{
    return engine_ ? engine_->findText(page, query) : QList<QRectF>{};
}

QSize Document::rasterSize(QSizeF points, double zoom)
{
    if (points.isEmpty()) return {1, 1};
    double scale = 96 * zoom / 72;
    const double pixels = points.width() * points.height() * scale * scale;
    if (pixels > 16000000) scale *= std::sqrt(16000000 / pixels);
    return (points * scale).toSize().expandedTo(QSize(1, 1));
}

QSize Document::displaySize(QSizeF points, double zoom)
{
    return (points * (96 * zoom / 72)).toSize().expandedTo(QSize(1, 1));
}

QVector<OutlineEntry> Document::outline() const
{
    return engine_ ? engine_->outline() : QVector<OutlineEntry>{};
}

namespace {
// Some outlines use a non-clickable top-level heading to group chapter sections.
// In that case, use the first local page destination in that heading's subtree.
int firstChapterPage(const OutlineEntry &entry, int pageCount)
{
    if (entry.page >= 0 && entry.page < pageCount) return entry.page;
    for (const auto &child : entry.children) {
        const int page = firstChapterPage(child, pageCount);
        if (page >= 0) return page;
    }
    return -1;
}
}

QVector<Chapter> Document::chapters() const
{
    QVector<Chapter> chapters;
    for (const auto &entry : outline()) {
        const int page = firstChapterPage(entry, pageCount());
        if (page >= 0) chapters.append({entry.title, page});
    }
    return chapters;
}
