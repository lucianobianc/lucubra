#include "document_engine.h"
#include "epub_outline.h"
#include <QFileInfo>
#include <mupdf/fitz.h>
#include <mupdf/pdf.h>
#include <algorithm>
#include <cmath>

#if FZ_VERSION_MAJOR < 1 || (FZ_VERSION_MAJOR == 1 && FZ_VERSION_MINOR < 25)
#error "The MuPDF backend requires MuPDF 1.25 or newer"
#endif

struct DocumentEngine::Impl {
    fz_context *context = nullptr;
    fz_document *document = nullptr;
    int pages = 0;
    QString epubPath;

    ~Impl()
    {
        if (context) {
            fz_drop_document(context, document);
            fz_drop_context(context);
        }
    }
};

namespace {
QRectF normalizedRect(fz_rect rect, fz_rect page)
{
    return {(rect.x0 - page.x0) / (page.x1 - page.x0), (rect.y0 - page.y0) / (page.y1 - page.y0),
        (rect.x1 - rect.x0) / (page.x1 - page.x0), (rect.y1 - rect.y0) / (page.y1 - page.y0)};
}

struct SearchResults {
    QList<QRectF> matches;
    fz_rect bounds;
};

int appendSearchHit(fz_context *, void *opaque, int count, fz_quad *quads)
{
    auto &results = *static_cast<SearchResults *>(opaque);
    fz_rect rect = fz_empty_rect;
    for (int i = 0; i < count; ++i) rect = fz_union_rect(rect, fz_rect_from_quad(quads[i]));
    if (count) results.matches.append(normalizedRect(rect, results.bounds));
    return 0;
}

// MuPDF may repair a broken page reference into page zero. Validate the
// original destination so a damaged outline cannot become a spurious jump.
void validatePdfDestination(fz_context *ctx, pdf_document *document, pdf_obj *item)
{
    auto *destination = pdf_dict_get(ctx, item, PDF_NAME(Dest));
    if (!destination) {
        auto *action = pdf_dict_get(ctx, item, PDF_NAME(A));
        if (pdf_name_eq(ctx, pdf_dict_get(ctx, action, PDF_NAME(S)), PDF_NAME(GoTo)))
            destination = pdf_dict_get(ctx, action, PDF_NAME(D));
    }
    if (pdf_is_name(ctx, destination) || pdf_is_string(ctx, destination))
        destination = pdf_lookup_dest(ctx, document, destination);
    if (pdf_is_dict(ctx, destination)) destination = pdf_dict_get(ctx, destination, PDF_NAME(D));
    if (!pdf_is_array(ctx, destination))
        fz_throw(ctx, FZ_ERROR_FORMAT, "Invalid outline destination");
    auto *target = pdf_array_get(ctx, destination, 0);
    if (pdf_is_indirect(ctx, target)) {
        if (!pdf_is_dict(ctx, target))
            fz_throw(ctx, FZ_ERROR_FORMAT, "Invalid outline page reference");
        pdf_lookup_page_number(ctx, document, target);
    }
}

QVector<OutlineEntry> convertOutline(fz_context *ctx, fz_document *document,
    const fz_outline *outline, int pageCount, pdf_document *pdf, pdf_obj *rawItem)
{
    QVector<OutlineEntry> entries;
    for (auto *item = outline; item; item = item->next) {
        OutlineEntry entry;
        entry.title = QString::fromUtf8(item->title ? item->title : "");
        fz_page *destinationPage = nullptr;
        pdf_obj *rawChild = nullptr;
        pdf_obj *rawNext = nullptr;
        fz_var(destinationPage);
        fz_var(rawChild);
        fz_var(rawNext);
        fz_try(ctx) {
            if (rawItem) {
                rawChild = pdf_dict_get(ctx, rawItem, PDF_NAME(First));
                rawNext = pdf_dict_get(ctx, rawItem, PDF_NAME(Next));
            }
            if (item->uri && !fz_is_external_link(ctx, item->uri)) {
                if (pdf && rawItem) validatePdfDestination(ctx, pdf, rawItem);
                const auto destination = fz_resolve_link_dest(ctx, document, item->uri);
                const int page = fz_page_number_from_location(ctx, document, destination.loc);
                if (page >= 0 && page < pageCount) {
                    entry.page = page;
                    destinationPage = fz_load_page(ctx, document, page);
                    const auto bounds = fz_bound_page(ctx, destinationPage);
                    if (std::isfinite(destination.y) && bounds.y1 > bounds.y0)
                        entry.top = std::clamp(double((destination.y - bounds.y0) / (bounds.y1 - bounds.y0)), 0.0, 1.0);
                }
            }
        }
        fz_always(ctx) { fz_drop_page(ctx, destinationPage); }
        fz_catch(ctx) {
            fz_report_error(ctx);
            entry.page = -1;
            entry.top = 0;
        }
        entry.children = convertOutline(ctx, document, item->down, pageCount, pdf, rawChild);
        rawItem = rawNext;
        entries.append(entry);
    }
    return entries;
}
}

DocumentEngine::DocumentEngine(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
DocumentEngine::~DocumentEngine() = default;
bool DocumentEngine::supportsEpub() { return true; }

std::unique_ptr<DocumentEngine> DocumentEngine::open(const QString &path)
{
    auto impl = std::make_unique<Impl>();
    if (QFileInfo(path).suffix().compare("epub", Qt::CaseInsensitive) == 0) impl->epubPath = path;
    impl->context = fz_new_context(nullptr, nullptr, 64 * 1024 * 1024);
    if (!impl->context) return {};
    auto *ctx = impl->context;
    const auto encoded = path.toUtf8();
    fz_try(ctx) {
        fz_register_document_handlers(ctx);
        impl->document = fz_open_document(ctx, encoded.constData());
        if (!fz_needs_password(ctx, impl->document)) {
            // Keep pagination identical in the UI, worker and later sessions.
            // Zoom scales these pages without changing the underlying layout.
            if (fz_is_document_reflowable(ctx, impl->document))
                fz_layout_document(ctx, impl->document, 450, 600, 12);
            impl->pages = fz_count_pages(ctx, impl->document);
        }
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        return {};
    }
    if (impl->pages <= 0) return {};
    return std::unique_ptr<DocumentEngine>(new DocumentEngine(std::move(impl)));
}

int DocumentEngine::pageCount() const { return impl_->pages; }

QSizeF DocumentEngine::pageSize(int index) const
{
    if (index < 0 || index >= pageCount()) return {};
    auto *ctx = impl_->context;
    fz_page *page = nullptr;
    fz_rect bounds = fz_empty_rect;
    fz_var(page);
    fz_var(bounds);
    fz_try(ctx) {
        page = fz_load_page(ctx, impl_->document, index);
        bounds = fz_bound_page(ctx, page);
    }
    fz_always(ctx) { fz_drop_page(ctx, page); }
    fz_catch(ctx) { fz_report_error(ctx); return {}; }
    return {bounds.x1 - bounds.x0, bounds.y1 - bounds.y0};
}

QImage DocumentEngine::render(int index, double zoom, const std::function<bool()> &shouldAbort) const
{
    if (index < 0 || index >= pageCount() || (shouldAbort && shouldAbort())) return {};
    auto *ctx = impl_->context;
    fz_page *page = nullptr;
    fz_pixmap *pixmap = nullptr;
    QImage image;
    fz_var(page);
    fz_var(pixmap);
    fz_try(ctx) {
        page = fz_load_page(ctx, impl_->document, index);
        const auto bounds = fz_bound_page(ctx, page);
        const QSizeF points(bounds.x1 - bounds.x0, bounds.y1 - bounds.y0);
        if (!points.isEmpty()) {
            const QSize pixels = Document::rasterSize(points, zoom);
            const double scale = std::min(pixels.width() / points.width(), pixels.height() / points.height());
            pixmap = fz_new_pixmap_from_page(ctx, page, fz_scale(scale, scale), fz_device_rgb(ctx), 0);
            image = QImage(fz_pixmap_samples(ctx, pixmap), fz_pixmap_width(ctx, pixmap),
                fz_pixmap_height(ctx, pixmap), fz_pixmap_stride(ctx, pixmap), QImage::Format_RGB888)
                .convertToFormat(QImage::Format_RGB32);
        }
    }
    fz_always(ctx) {
        fz_drop_pixmap(ctx, pixmap);
        fz_drop_page(ctx, page);
    }
    fz_catch(ctx) { fz_report_error(ctx); return {}; }
    return shouldAbort && shouldAbort() ? QImage{} : image;
}

QVector<TextGlyph> DocumentEngine::textGlyphs(int index) const
{
    if (index < 0 || index >= pageCount()) return {};
    auto *ctx = impl_->context;
    fz_stext_page *text = nullptr;
    fz_var(text);
    fz_try(ctx) {
        text = fz_new_stext_page_from_page_number(ctx, impl_->document, index, nullptr);
    }
    fz_catch(ctx) { fz_report_error(ctx); return {}; }
    QVector<TextGlyph> glyphs;
    for (auto *block = text->first_block; block; block = block->next) {
        if (block->type != FZ_STEXT_BLOCK_TEXT) continue;
        for (auto *line = block->u.t.first_line; line; line = line->next) {
            for (auto *character = line->first_char; character; character = character->next) {
                const char32_t codepoint = character->c;
                if (QChar::isSpace(codepoint)) {
                    if (!glyphs.isEmpty() && glyphs.last().separatorAfter.isNull())
                        glyphs.last().separatorAfter = QLatin1Char(' ');
                    continue;
                }
                glyphs.append({normalizedRect(fz_rect_from_quad(character->quad), text->mediabox),
                    QString::fromUcs4(&codepoint, 1), {}});
            }
            if (!glyphs.isEmpty()) glyphs.last().separatorAfter = QLatin1Char('\n');
        }
    }
    fz_drop_stext_page(ctx, text);
    return glyphs;
}

QList<QRectF> DocumentEngine::findText(int index, const QString &query) const
{
    if (index < 0 || index >= pageCount() || query.isEmpty()) return {};
    auto *ctx = impl_->context;
    fz_stext_page *text = nullptr;
    fz_var(text);
    SearchResults results;
    const auto needle = query.toUtf8();
    fz_try(ctx) {
        text = fz_new_stext_page_from_page_number(ctx, impl_->document, index, nullptr);
        results.bounds = text->mediabox;
        fz_search_stext_page_cb(ctx, text, needle.constData(), appendSearchHit, &results);
    }
    fz_always(ctx) { fz_drop_stext_page(ctx, text); }
    fz_catch(ctx) { fz_report_error(ctx); return {}; }
    return results.matches;
}

QVector<OutlineEntry> DocumentEngine::outline() const
{
    auto *ctx = impl_->context;
    if (!impl_->epubPath.isEmpty()) {
        const auto navigation = readEpubOutline(ctx, impl_->document, impl_->epubPath, pageCount());
        if (!navigation.isEmpty()) return navigation;
    }
    fz_outline *outline = nullptr;
    fz_var(outline);
    pdf_document *pdf = nullptr;
    pdf_obj *rawOutline = nullptr;
    fz_var(pdf);
    fz_var(rawOutline);
    fz_try(ctx) {
        outline = fz_load_outline(ctx, impl_->document);
        pdf = pdf_specifics(ctx, impl_->document);
        if (pdf) rawOutline = pdf_dict_getp(ctx, pdf_trailer(ctx, pdf), "Root/Outlines/First");
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        fz_drop_outline(ctx, outline);
        return {};
    }
    const auto entries = convertOutline(ctx, impl_->document, outline, pageCount(), pdf, rawOutline);
    fz_drop_outline(ctx, outline);
    return entries;
}

QVector<DocumentLink> DocumentEngine::links(int index) const
{
    if (index < 0 || index >= pageCount()) return {};
    auto *ctx = impl_->context;
    fz_page *page = nullptr;
    fz_link *links = nullptr;
    fz_var(page);
    fz_var(links);
    fz_rect bounds = fz_empty_rect;
    fz_var(bounds);
    fz_try(ctx) {
        page = fz_load_page(ctx, impl_->document, index);
        bounds = fz_bound_page(ctx, page);
        links = fz_load_links(ctx, page);
    }
    fz_always(ctx) { fz_drop_page(ctx, page); }
    fz_catch(ctx) { fz_report_error(ctx); fz_drop_link(ctx, links); return {}; }
    QVector<DocumentLink> result;
    for (auto *source = links; source; source = source->next) {
        if (!source->uri) continue;
        DocumentLink link;
        link.bounds = normalizedRect(source->rect, bounds);
        fz_page *destinationPage = nullptr;
        fz_var(destinationPage);
        fz_try(ctx) {
            if (fz_is_external_link(ctx, source->uri)) {
                link.url = QUrl(QString::fromUtf8(source->uri));
            } else {
                const auto destination = fz_resolve_link_dest(ctx, impl_->document, source->uri);
                const int target = fz_page_number_from_location(ctx, impl_->document, destination.loc);
                if (target >= 0 && target < pageCount()) {
                    destinationPage = fz_load_page(ctx, impl_->document, target);
                    const auto targetBounds = fz_bound_page(ctx, destinationPage);
                    link.page = target;
                    link.position = {
                        std::isfinite(destination.x) && targetBounds.x1 > targetBounds.x0
                            ? std::clamp(double((destination.x - targetBounds.x0) / (targetBounds.x1 - targetBounds.x0)), 0.0, 1.0) : 0,
                        std::isfinite(destination.y) && targetBounds.y1 > targetBounds.y0
                            ? std::clamp(double((destination.y - targetBounds.y0) / (targetBounds.y1 - targetBounds.y0)), 0.0, 1.0) : 0
                    };
                }
            }
        }
        fz_always(ctx) { fz_drop_page(ctx, destinationPage); }
        fz_catch(ctx) { fz_report_error(ctx); link.page = -1; }
        if (link.page >= 0) result.append(link);
        else if (link.url.isValid() && QStringList{"http", "https", "mailto"}.contains(link.url.scheme()))
            result.append(link);
    }
    fz_drop_link(ctx, links);
    return result;
}
