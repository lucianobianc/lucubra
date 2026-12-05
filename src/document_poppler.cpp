#include "document_engine.h"
#include <poppler-qt6.h>
#include <QVariant>
#include <algorithm>
#include <cmath>

struct DocumentEngine::Impl {
    std::unique_ptr<Poppler::Document> pdf;
};

namespace {
bool abortRender(const QVariant &payload)
{
    return (*reinterpret_cast<const std::function<bool()> *>(payload.value<quintptr>()))();
}

QVector<OutlineEntry> convertOutline(const QVector<Poppler::OutlineItem> &items, int pageCount)
{
    QVector<OutlineEntry> result;
    for (const auto &item : items) {
        OutlineEntry entry;
        entry.title = item.name();
        const auto destination = item.destination();
        if (destination && item.externalFileName().isEmpty() && item.uri().isEmpty()) {
            const int page = destination->pageNumber() - 1;
            if (page >= 0 && page < pageCount) {
                entry.page = page;
                entry.top = destination->isChangeTop() ? std::clamp(destination->top(), 0.0, 1.0) : 0;
            }
        }
        entry.children = convertOutline(item.children(), pageCount);
        result.append(entry);
    }
    return result;
}
}

DocumentEngine::DocumentEngine(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
DocumentEngine::~DocumentEngine() = default;
bool DocumentEngine::supportsEpub() { return false; }

std::unique_ptr<DocumentEngine> DocumentEngine::open(const QString &path)
{
    auto impl = std::make_unique<Impl>();
    impl->pdf = Poppler::Document::load(path);
    if (!impl->pdf || impl->pdf->isLocked() || impl->pdf->numPages() == 0) return {};
    impl->pdf->setRenderHint(Poppler::Document::Antialiasing);
    impl->pdf->setRenderHint(Poppler::Document::TextAntialiasing);
    return std::unique_ptr<DocumentEngine>(new DocumentEngine(std::move(impl)));
}

int DocumentEngine::pageCount() const { return impl_->pdf->numPages(); }

QImage DocumentEngine::render(int index, double zoom, const std::function<bool()> &shouldAbort) const
{
    auto *document = impl_->pdf.get();
    if (!document || index < 0 || index >= document->numPages()) return {};
    auto page = document->page(index);
    if (!page) return {};
    const QSize size = Document::rasterSize(page->pageSizeF(), zoom);
    const QSizeF points = page->pageSizeF();
    if (points.isEmpty()) return {};
    const double dpi = std::min(size.width() * 72 / points.width(), size.height() * 72 / points.height());
    return page->renderToImage(dpi, dpi, -1, -1, -1, -1, Poppler::Page::Rotate0,
        nullptr, nullptr, shouldAbort ? abortRender : nullptr,
        QVariant::fromValue(reinterpret_cast<quintptr>(&shouldAbort)));
}

QSizeF DocumentEngine::pageSize(int index) const
{
    if (!impl_->pdf || index < 0 || index >= pageCount()) return {};
    const auto page = impl_->pdf->page(index);
    return page ? page->pageSizeF() : QSizeF{};
}

QVector<TextGlyph> DocumentEngine::textGlyphs(int index) const
{
    if (!impl_->pdf || index < 0 || index >= pageCount()) return {};
    const auto page = impl_->pdf->page(index);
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

QList<QRectF> DocumentEngine::findText(int index, const QString &query) const
{
    if (!impl_->pdf || index < 0 || index >= pageCount() || query.isEmpty()) return {};
    const auto page = impl_->pdf->page(index);
    if (!page || page->pageSizeF().isEmpty()) return {};
    const auto size = page->pageSizeF();
    auto matches = page->search(query, Poppler::Page::IgnoreCase);
    for (auto &rect : matches) {
        rect = QRectF(rect.x() / size.width(), rect.y() / size.height(),
            rect.width() / size.width(), rect.height() / size.height());
    }
    return matches;
}

QVector<OutlineEntry> DocumentEngine::outline() const
{
    return convertOutline(impl_->pdf->outline(), pageCount());
}

QVector<DocumentLink> DocumentEngine::links(int index) const
{
    if (index < 0 || index >= pageCount()) return {};
    const auto page = impl_->pdf->page(index);
    if (!page) return {};
    QVector<DocumentLink> result;
    for (const auto &source : page->links()) {
        DocumentLink link;
        link.bounds = source->linkArea();
        if (source->linkType() == Poppler::Link::Goto) {
            const auto *target = static_cast<const Poppler::LinkGoto *>(source.get());
            if (target->isExternal()) continue;
            const auto destination = target->destination();
            link.page = destination.pageNumber() - 1;
            link.position = {destination.isChangeLeft() ? destination.left() : 0,
                destination.isChangeTop() ? destination.top() : 0};
        } else if (source->linkType() == Poppler::Link::Browse) {
            link.url = QUrl(static_cast<const Poppler::LinkBrowse *>(source.get())->url());
        } else continue;
        if (link.page >= 0 && link.page < pageCount()) result.append(link);
        else if (link.url.isValid() && QStringList{"http", "https", "mailto"}.contains(link.url.scheme()))
            result.append(link);
    }
    return result;
}
