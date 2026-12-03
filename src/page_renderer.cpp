#include "page_renderer.h"
#include "document.h"
#include <QMetaObject>
#include <QRunnable>
#include <QVariant>

struct PageRenderer::Session {
    QString path;
    // This Poppler instance is accessed only by the serial rendering worker.
    std::unique_ptr<Poppler::Document> document;
};

namespace {
struct Cancellation {
    const std::atomic<quint64> &generation;
    quint64 expected;
    bool cancelled() const { return generation.load() != expected; }
};

bool shouldAbort(const QVariant &payload)
{
    return reinterpret_cast<const Cancellation *>(payload.value<quintptr>())->cancelled();
}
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

void PageRenderer::request(int page, double zoom, PageCanvas::Theme theme, QImage original)
{
    const auto generation = generation_.load();
    const auto session = session_;
    pool_.start(QRunnable::create([this, session, generation, page, zoom, theme, original = std::move(original)]() mutable {
        const Cancellation cancellation{generation_, generation};
        QImage display;
        if (!cancellation.cancelled()) {
            if (original.isNull()) {
                if (!session->document) {
                    session->document = Poppler::Document::load(session->path);
                    if (session->document) {
                        session->document->setRenderHint(Poppler::Document::Antialiasing);
                        session->document->setRenderHint(Poppler::Document::TextAntialiasing);
                    }
                }
                if (!cancellation.cancelled())
                    original = Document::renderPage(session->document.get(), page, zoom,
                        shouldAbort, QVariant::fromValue(reinterpret_cast<quintptr>(&cancellation)));
            }
            if (!cancellation.cancelled())
                display = PageCanvas::applyTheme(original, theme, [&cancellation] { return cancellation.cancelled(); });
        }
        QMetaObject::invokeMethod(this,
            [this, generation, page, theme, original = std::move(original), display = std::move(display)] {
                emit finished(page, theme, original, display, generation_.load() != generation);
            }, Qt::QueuedConnection);
    }));
}
