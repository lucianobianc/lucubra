#include "document.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <cmath>

bool Document::open(const QString &path, QString &error)
{
    auto candidate = Poppler::Document::load(path);
    if (!candidate || candidate->isLocked() || candidate->numPages() == 0) {
        error = QStringLiteral("Could not open the PDF. Check that it is valid and does not require a password.");
        return false;
    }
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) {
        error = QStringLiteral("Could not read the document.");
        return false;
    }
    candidate->setRenderHint(Poppler::Document::Antialiasing);
    candidate->setRenderHint(Poppler::Document::TextAntialiasing);
    pdf_ = std::move(candidate);
    path_ = QFileInfo(path).canonicalFilePath();
    fingerprint_ = QString::fromLatin1(hash.result().toHex());
    return true;
}

int Document::pageCount() const { return pdf_ ? pdf_->numPages() : 0; }

QImage Document::render(int index, double zoom) const
{
    return renderPage(pdf_.get(), index, zoom);
}

QImage Document::renderPage(Poppler::Document *document, int index, double zoom,
    Poppler::Page::ShouldAbortQueryFunc shouldAbort, const QVariant &payload)
{
    if (!document || index < 0 || index >= document->numPages()) return {};
    auto page = document->page(index);
    if (!page) return {};
    const QSize size = rasterSize(page->pageSizeF(), zoom);
    const QSizeF points = page->pageSizeF();
    if (points.isEmpty()) return {};
    const double dpi = std::min(size.width() * 72 / points.width(), size.height() * 72 / points.height());
    return page->renderToImage(dpi, dpi, -1, -1, -1, -1, Poppler::Page::Rotate0,
        nullptr, nullptr, shouldAbort, payload);
}

QSizeF Document::pageSize(int index) const
{
    if (!pdf_ || index < 0 || index >= pageCount()) return {};
    const auto page = pdf_->page(index);
    return page ? page->pageSizeF() : QSizeF{};
}

QVector<TextGlyph> Document::textGlyphs(int index) const
{
    if (!pdf_ || index < 0 || index >= pageCount()) return {};
    const auto page = pdf_->page(index);
    if (!page || page->pageSizeF().isEmpty()) return {};

    const QSizeF size = page->pageSizeF();
    QVector<TextGlyph> glyphs;
    const auto boxes = page->textList();
    const Poppler::TextBox *previous = nullptr;
    for (const auto &box : boxes) {
        const QString text = box->text();
        if (text.isEmpty()) continue;
        const QRectF word = box->boundingBox();
        if (previous) {
            const QRectF prior = previous->boundingBox();
            const bool newLine = std::abs(word.center().y() - prior.center().y()) >
                std::max(word.height(), prior.height()) / 2;
            if (newLine) glyphs.last().separatorAfter = QLatin1Char('\n');
            else if (previous->hasSpaceAfter()) glyphs.last().separatorAfter = QLatin1Char(' ');
        }
        for (qsizetype offset = 0, character = 0; offset < text.size(); ++character) {
            const int length = text.at(offset).isHighSurrogate() && offset + 1 < text.size() &&
                text.at(offset + 1).isLowSurrogate() ? 2 : 1;
            QRectF bounds = box->charBoundingBox(character);
            if (bounds.isEmpty()) bounds = word;
            bounds = QRectF(bounds.x() / size.width(), bounds.y() / size.height(),
                bounds.width() / size.width(), bounds.height() / size.height());
            glyphs.append({bounds, text.mid(offset, length), {}});
            offset += length;
        }
        previous = box.get();
    }
    return glyphs;
}

QList<QRectF> Document::findText(int index, const QString &query) const
{
    if (!pdf_ || index < 0 || index >= pageCount() || query.isEmpty()) return {};
    const auto page = pdf_->page(index);
    if (!page || page->pageSizeF().isEmpty()) return {};
    const auto size = page->pageSizeF();
    auto matches = page->search(query, Poppler::Page::IgnoreCase);
    for (auto &rect : matches) {
        rect = QRectF(rect.x() / size.width(), rect.y() / size.height(),
            rect.width() / size.width(), rect.height() / size.height());
    }
    return matches;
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

QVector<Poppler::OutlineItem> Document::outline() const
{
    return pdf_ ? pdf_->outline() : QVector<Poppler::OutlineItem>{};
}

namespace {
// Some outlines use a non-clickable top-level heading to group chapter sections.
// In that case, use the first local page destination in that heading's subtree.
int firstChapterPage(const Poppler::OutlineItem &entry, int pageCount)
{
    const auto destination = entry.destination();
    if (destination && entry.externalFileName().isEmpty() && entry.uri().isEmpty()) {
        const int page = destination->pageNumber() - 1;
        if (page >= 0 && page < pageCount) return page;
    }
    for (const auto &child : entry.children()) {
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
        if (page >= 0) chapters.append({entry.name(), page});
    }
    return chapters;
}
