#include "page_renderer.h"
#include "document_engine.h"
#include <QMetaObject>
#include <QRunnable>

struct PageRenderer::Session {
    QString path;
    // This engine instance is accessed only by the serial rendering worker.
    std::unique_ptr<DocumentEngine> document;
};

namespace {
struct Cancellation {
    const std::atomic<quint64> &generation;
    quint64 expected;
    bool cancelled() const { return generation.load() != expected; }
};
}

PageRenderer::PageRenderer(QObject *parent) : QObject(parent)
{
    pool_.setMaxThreadCount(1);
}

PageRenderer::~PageRenderer()
{
    cancel();
    // Tasks may post completions to this object until the running task exits.
    pool_.waitForDone();
}

void PageRenderer::cancel()
{
    ++generation_;
}

void PageRenderer::setDocument(const QString &path)
{
    cancel();
    session_ = std::make_shared<Session>();
    session_->path = path;
}

void PageRenderer::request(int page, double zoom, PageCanvas::Theme theme, QImage original, QVector<DocumentLink> links, int intensity, int contrast, int saturation)
{
    const auto generation = generation_.load();
    const auto session = session_;
    pool_.start(QRunnable::create([this, session, generation, page, zoom, theme, intensity, contrast, saturation, original = std::move(original), links = std::move(links)]() mutable {
        const Cancellation cancellation{generation_, generation};
        QImage display;
        if (!cancellation.cancelled()) {
            if (original.isNull()) {
                if (!session->document) {
                    session->document = DocumentEngine::open(session->path);
                }
                if (!cancellation.cancelled() && session->document) {
                    original = session->document->render(page, zoom, [&cancellation] { return cancellation.cancelled(); });
                    if (!cancellation.cancelled()) links = session->document->links(page);
                }
            }
            if (!cancellation.cancelled())
                display = PageCanvas::applyTheme(original, theme, [&cancellation] { return cancellation.cancelled(); }, intensity, contrast, saturation);
        }
        QMetaObject::invokeMethod(this,
            [this, generation, page, theme, original = std::move(original), display = std::move(display), links = std::move(links)] {
                emit finished(page, theme, original, display, generation_.load() != generation, links);
            }, Qt::QueuedConnection);
    }));
}
