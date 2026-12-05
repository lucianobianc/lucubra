#include "epub_outline.h"
#include <QDir>
#include <QUrl>
#include <QXmlStreamReader>
#include <algorithm>
#include <cmath>

namespace {
class EpubArchive {
public:
    EpubArchive(fz_context *context, const QString &path) : context_(context)
    {
        const auto name = path.toUtf8();
        fz_try(context_) { archive_ = fz_open_archive(context_, name.constData()); }
        fz_catch(context_) { fz_report_error(context_); }
    }
    EpubArchive(const EpubArchive &) = delete;
    EpubArchive &operator=(const EpubArchive &) = delete;
    ~EpubArchive() { fz_drop_archive(context_, archive_); }

    QByteArray read(const QString &path) const
    {
        if (!archive_) return {};
        const auto name = path.toUtf8();
        fz_buffer *buffer = nullptr;
        fz_var(buffer);
        QByteArray data;
        fz_try(context_) {
            buffer = fz_read_archive_entry(context_, archive_, name.constData());
            unsigned char *bytes = nullptr;
            const auto size = fz_buffer_storage(context_, buffer, &bytes);
            data = QByteArray(reinterpret_cast<const char *>(bytes), qsizetype(size));
        }
        fz_always(context_) { fz_drop_buffer(context_, buffer); }
        fz_catch(context_) { fz_report_error(context_); return {}; }
        return data;
    }
private:
    fz_context *context_;
    fz_archive *archive_ = nullptr;
};

struct NavigationItem {
    QString title;
    QString target;
    QVector<NavigationItem> children;
};

QString resolveArchiveLink(const QString &base, const QString &href)
{
    const auto url = QUrl(base).resolved(QUrl(href));
    if (!url.isRelative()) return {};
    auto path = QDir::cleanPath(url.path(QUrl::FullyDecoded));
    if (path.startsWith('/')) path.remove(0, 1);
    const auto fragment = url.fragment(QUrl::FullyDecoded);
    return fragment.isEmpty() ? path : path + '#' + fragment;
}

QVector<NavigationItem> readList(QXmlStreamReader &xml, const QString &base)
{
    QVector<NavigationItem> items;
    while (xml.readNextStartElement()) {
        if (xml.name() != u"li") { xml.skipCurrentElement(); continue; }
        NavigationItem item;
        while (xml.readNextStartElement()) {
            if (xml.name() == u"a" || xml.name() == u"span") {
                const auto href = xml.attributes().value("href").toString();
                if (!href.isEmpty()) item.target = resolveArchiveLink(base, href);
                item.title = xml.readElementText(QXmlStreamReader::IncludeChildElements).simplified();
            } else if (xml.name() == u"ol") {
                item.children = readList(xml, base);
            } else xml.skipCurrentElement();
        }
        if (!item.title.isEmpty() || !item.children.isEmpty()) items.append(item);
    }
    return items;
}

QVector<NavigationItem> readNavigation(const EpubArchive &archive)
{
    QXmlStreamReader container(archive.read("META-INF/container.xml"));
    QString package;
    while (!container.atEnd()) {
        container.readNext();
        if (container.isStartElement() && container.name() == u"rootfile") {
            package = container.attributes().value("full-path").toString();
            break;
        }
    }
    if (package.isEmpty()) return {};
    QXmlStreamReader manifest(archive.read(package));
    QString navigation;
    while (!manifest.atEnd()) {
        manifest.readNext();
        if (manifest.isStartElement() && manifest.name() == u"item" &&
            manifest.attributes().value("properties").toString().split(' ', Qt::SkipEmptyParts).contains("nav")) {
            navigation = resolveArchiveLink(package, manifest.attributes().value("href").toString());
            break;
        }
    }
    if (navigation.isEmpty()) return {};
    QXmlStreamReader xml(archive.read(navigation));
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement() || xml.name() != u"nav") continue;
        const auto types = xml.attributes().value("http://www.idpf.org/2007/ops", "type").toString();
        const auto role = xml.attributes().value("role");
        if (!types.split(' ', Qt::SkipEmptyParts).contains("toc") && role != u"doc-toc") continue;
        while (xml.readNextStartElement()) {
            if (xml.name() == u"ol") {
                const auto items = readList(xml, navigation);
                return xml.hasError() ? QVector<NavigationItem>{} : items;
            }
            xml.skipCurrentElement();
        }
    }
    return {};
}

QVector<OutlineEntry> resolveItems(fz_context *ctx, fz_document *document,
    const QVector<NavigationItem> &items, int pageCount)
{
    QVector<OutlineEntry> result;
    for (const auto &item : items) {
        OutlineEntry entry;
        entry.title = item.title;
        const auto target = item.target.toUtf8();
        fz_page *destinationPage = nullptr;
        fz_var(destinationPage);
        fz_try(ctx) {
            if (!target.isEmpty()) {
                const auto destination = fz_resolve_link_dest(ctx, document, target.constData());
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
        fz_catch(ctx) { fz_report_error(ctx); entry.page = -1; }
        entry.children = resolveItems(ctx, document, item.children, pageCount);
        result.append(entry);
    }
    return result;
}
}

QVector<OutlineEntry> readEpubOutline(fz_context *context, fz_document *document,
    const QString &path, int pageCount)
{
    const EpubArchive archive(context, path);
    return resolveItems(context, document, readNavigation(archive), pageCount);
}
