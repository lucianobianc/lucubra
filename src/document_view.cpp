#include "document_view.h"
#include <QResizeEvent>
#include <QScrollBar>
#include <QWheelEvent>
#include <algorithm>

namespace {
constexpr int PageMargin = 18;
constexpr int PageGap = 16;
constexpr int ScrollStep = 48; // Pixels at 100% zoom.
}

DocumentView::DocumentView(QWidget *parent)
    : QScrollArea(parent), renderer_(this), scroller_(this), pagesWidget_(new QWidget)
{
    setObjectName("pageScroll");
    setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    setFocusPolicy(Qt::StrongFocus);
    setWidget(pagesWidget_);
    pagesWidget_->installEventFilter(this);
    renderTimer_.setSingleShot(true);
    connect(&renderTimer_, &QTimer::timeout, this, &DocumentView::updateVisiblePages);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        if (positioning_ || !renderingEnabled_) return;
        updateCurrentPage();
        renderTimer_.start(0);
    });
    connect(&renderer_, &PageRenderer::finished, this,
        [this](int page, PageCanvas::Theme theme, QImage original, QImage display, bool cancelled, QVector<DocumentLink> links) {
            pendingPage_ = -1;
            if (!cancelled) {
                if (original.isNull() || display.isNull()) {
                    failedPages_.insert(page);
                    emit renderFailed();
                } else {
                    pageCanvas(page)->setRenderedImages(std::move(original), std::move(display), theme);
                    pageCanvas(page)->setLinks(std::move(links));
                    rendered_.insert(page, {pendingSize_, theme, pendingIntensity_, pendingContrast_, pendingSaturation_});
                }
            }
            updateVisiblePages();
        });
    viewport()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(viewport(), &QWidget::customContextMenuRequested, this, [this](QPoint point) {
        emit annotationToolsRequested(viewport()->mapToGlobal(point));
    });
}

void DocumentView::setRenderingEnabled(bool enabled)
{
    if (renderingEnabled_ == enabled) return;
    renderingEnabled_ = enabled;
    if (enabled) updateVisiblePages();
    else {
        renderTimer_.stop();
        renderer_.cancel();
    }
}

void DocumentView::setDocument(const Document *document)
{
    renderTimer_.stop();
    renderer_.setDocument(document ? document->path() : QString{});
    rendered_.clear();
    failedPages_.clear();
    scroller_.stop(); // Jumps and relayouts replace keyboard scrolling in progress.
    positioning_ = true;
    textSelectionPage_ = nullptr;
    searchHighlightPage_ = nullptr;
    qDeleteAll(pages_);
    pages_.clear();
    pageSizes_.clear();
    document_ = document;
    quarterTurns_ = 0;
    currentPage_ = -1;
    for (int i = 0; document_ && i < document_->pageCount(); ++i) {
        auto *canvas = new PageCanvas(pagesWidget_);
        canvas->installEventFilter(this);
        pageSizes_.append(document_->pageSize(i));
        canvas->setTheme(theme_);
        canvas->setTool(tool_);
        canvas->setColor(color_);
        canvas->setPenWidth(penWidth_);
        canvas->setAnnotations(marks_);
        canvas->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(canvas, &QWidget::customContextMenuRequested, this, [this, canvas](QPoint point) {
            setCurrentPage(canvas->pageNumber());
            emit annotationToolsRequested(canvas->mapToGlobal(point));
        });
        connect(canvas, &PageCanvas::pageActivated, this, &DocumentView::setCurrentPage);
        connect(canvas, &PageCanvas::linkActivated, this, &DocumentView::followLink);
        connect(canvas, &PageCanvas::textSelectionRequested, this, [this, canvas] {
            setFocus();
            if (textSelectionPage_ == canvas) return;
            clearTextSelection();
            textSelectionPage_ = canvas;
            canvas->setTextGlyphs(document_->textGlyphs(canvas->pageNumber()));
        });
        connect(canvas, &PageCanvas::annotationCreated, this, &DocumentView::annotationCreated);
        connect(canvas, &PageCanvas::textBoxRequested, this, &DocumentView::textBoxRequested);
        connect(canvas, &PageCanvas::annotationEraseRequested, this, &DocumentView::annotationEraseRequested);
        pages_.append(canvas);
    }
    layoutPages();
    positioning_ = false;
    if (!pages_.isEmpty()) goToPage(0);
    previousJump_.reset();
}

void DocumentView::layoutPages()
{
    rows_.clear();
    int widest = 0;
    for (int i = 0; i < pages_.size(); ++i) {
        // Keep the requested page scale even if rendering reaches its pixel limit.
        pages_[i]->preparePage(i, Document::displaySize(pageSizes_[i], zoom_), quarterTurns_);
        const QSize size = pages_[i]->size();
        if (twoPageView_ && i >= 2 && i % 2 == 0) {
            auto &row = rows_.last();
            ++row.count;
            row.width += PageGap + size.width();
            row.height = std::max(row.height, size.height());
        } else {
            rows_.append({i, 1, size.width(), size.height()});
        }
        widest = std::max(widest, rows_.last().width);
    }
    int top = PageMargin;
    for (auto &row : rows_) {
        row.top = top;
        int left = PageMargin + (widest - row.width) / 2;
        for (int i = row.first; i < row.first + row.count; ++i) {
            auto *canvas = pages_[i];
            canvas->move(left, top);
            canvas->show();
            left += canvas->width() + PageGap;
        }
        top += row.height + PageGap;
    }
    pagesWidget_->setFixedSize(std::max(1, widest + 2 * PageMargin),
        std::max(1, top - PageGap + PageMargin));
}

PageCanvas *DocumentView::pageCanvas(int page) const
{
    return page >= 0 && page < pages_.size() ? pages_[page] : nullptr;
}

void DocumentView::goToPage(int page, bool bottom)
{
    auto *canvas = pageCanvas(page);
    if (!canvas) return;
    const auto origin = readingPosition();
    scroller_.stop(); // Jumps and relayouts replace keyboard scrolling in progress.
    positioning_ = true;
    int top = canvas->y();
    if (bottom)
        top = page == pages_.size() - 1 ? verticalScrollBar()->maximum() :
            top + canvas->height() + PageMargin - viewport()->height();
    verticalScrollBar()->setValue(top);
    if (twoPageView_) revealPageHorizontally(canvas);
    positioning_ = false;
    setCurrentPage(page);
    updateVisiblePages();
    rememberJump(origin);
    setFocus();
}

int DocumentView::adjacentPage(int page, int direction) const
{
    const auto row = std::find_if(rows_.cbegin(), rows_.cend(),
        [page](const PageRow &row) { return page >= row.first && page < row.first + row.count; });
    if (row == rows_.cend()) return -1;
    const auto target = (row - rows_.cbegin()) + direction;
    return target >= 0 && target < rows_.size() ? rows_[target].first : -1;
}

void DocumentView::scrollSteps(int horizontal, int vertical, bool holdable)
{
    const double step = ScrollStep * zoom_;
    scroller_.scrollBy(QPointF(horizontal * step, vertical * step), holdable);
}

void DocumentView::scrollSmoothly(QPoint distance)
{
    scroller_.scrollBy(distance, false);
}

void DocumentView::revealPageHorizontally(const PageCanvas *canvas)
{
    auto *bar = horizontalScrollBar();
    const int left = canvas->x();
    const int rightAligned = left + canvas->width() - viewport()->width();
    const auto [minimum, maximum] = std::minmax(left, rightAligned);
    bar->setValue(std::clamp(bar->value(), minimum, maximum));
}

void DocumentView::restorePosition(int page, QPoint scrollPosition)
{
    scroller_.stop(); // Jumps and relayouts replace keyboard scrolling in progress.
    positioning_ = true;
    horizontalScrollBar()->setValue(scrollPosition.x());
    verticalScrollBar()->setValue(scrollPosition.y());
    positioning_ = false;
    setCurrentPage(page);
    updateVisiblePages();
}

QPointF DocumentView::bookmarkPosition(int page) const
{
    const auto *canvas = pageCanvas(page);
    const QPoint scroll(horizontalScrollBar()->value(), verticalScrollBar()->value());
    return canvas ? canvas->normalized(scroll - canvas->pos()) : QPointF{};
}

DocumentView::ReadingPosition DocumentView::readingPosition() const
{
    const auto *canvas = pageCanvas(currentPage_);
    const QPoint scroll(horizontalScrollBar()->value(), verticalScrollBar()->value());
    // Keep offsets outside the page too, including the margin above a page.
    return {currentPage_, canvas ? canvas->normalized(scroll - canvas->pos(), false) : QPointF{}};
}

void DocumentView::rememberJump(const ReadingPosition &origin)
{
    if (origin.page < 0) return;
    const auto current = readingPosition();
    if (origin.page != current.page || origin.offset != current.offset) previousJump_ = origin;
}

void DocumentView::followLink(const DocumentLink &link)
{
    clearTextSelection();
    if (link.page >= 0) goToBookmark(link.page, link.position);
    else if (QStringList{"http", "https", "mailto"}.contains(link.url.scheme())) emit externalLinkRequested(link.url);
}

void DocumentView::toggleJumpPosition()
{
    if (!previousJump_) return;
    const auto target = *previousJump_;
    goToBookmark(target.page, target.offset);
}

void DocumentView::goToBookmark(int page, QPointF position)
{
    const auto *canvas = pageCanvas(page);
    if (!canvas) return;
    const auto origin = readingPosition();
    const auto pixel = canvas->mapPageRect(QRectF(position, QSizeF(0, 0))).topLeft().toPoint();
    restorePosition(page, canvas->pos() + pixel);
    rememberJump(origin);
    setFocus();
}

void DocumentView::setTwoPageView(bool enabled)
{
    if (twoPageView_ == enabled) return;
    twoPageView_ = enabled;
    const auto *anchor = pageCanvas(currentPage_);
    if (!anchor) return;
    const int offset = verticalScrollBar()->value() - anchor->y();
    scroller_.stop(); // Jumps and relayouts replace keyboard scrolling in progress.
    positioning_ = true;
    layoutPages();
    verticalScrollBar()->setValue(anchor->y() + offset);
    revealPageHorizontally(anchor);
    positioning_ = false;
    updateVisiblePages();
}

void DocumentView::setZoom(double zoom)
{
    zoom = std::clamp(zoom, MinimumZoom, MaximumZoom);
    if (zoom_ == zoom) return;
    failedPages_.clear();
    zoom_ = zoom;
    relayoutAtCurrentPage();
}

void DocumentView::rotatePages(int quarterTurns)
{
    if (!document_) return;
    quarterTurns_ = (quarterTurns_ + quarterTurns % 4 + 4) % 4;
    relayoutAtCurrentPage();
}

void DocumentView::relayoutAtCurrentPage()
{
    const auto *anchor = pageCanvas(currentPage_);
    const double relativeTop = anchor ? double(verticalScrollBar()->value() - anchor->y()) / anchor->height() : 0;
    const double horizontalFraction = double(horizontalScrollBar()->value()) / std::max(1, horizontalScrollBar()->maximum());
    scroller_.stop(); // Jumps and relayouts replace keyboard scrolling in progress.
    positioning_ = true;
    layoutPages();
    if (anchor) verticalScrollBar()->setValue(qRound(anchor->y() + relativeTop * anchor->height()));
    horizontalScrollBar()->setValue(qRound(horizontalFraction * horizontalScrollBar()->maximum()));
    if (anchor && twoPageView_) revealPageHorizontally(anchor);
    positioning_ = false;
    updateVisiblePages();
}

QVector<int> DocumentView::visiblePages() const
{
    const int top = verticalScrollBar()->value();
    const int bottom = top + viewport()->height();
    const auto first = std::lower_bound(rows_.cbegin(), rows_.cend(), top,
        [](const PageRow &row, int y) { return row.top + row.height <= y; });
    QVector<int> visible;
    for (auto row = first; row != rows_.cend() && row->top < bottom; ++row) {
        for (int i = row->first; i < row->first + row->count; ++i) {
            if (pages_[i]->y() + pages_[i]->height() > top) visible.append(i);
        }
    }
    return visible;
}

void DocumentView::updateVisiblePages()
{
    if (!renderingEnabled_ || !document_ || pages_.isEmpty()) return;
    auto visible = visiblePages();
    if (visible.isEmpty()) return;
    const int first = std::max(0, visible.first() - 1);
    const int last = std::min(int(pages_.size()) - 1, visible.last() + 1);
    // Only pages with cached images need eviction checks.
    for (auto entry = rendered_.begin(); entry != rendered_.end();) {
        auto *canvas = pages_[entry.key()];
        if ((entry.key() < first || entry.key() > last) && !canvas->isDrawing()) {
            canvas->releaseImage();
            entry = rendered_.erase(entry);
        } else ++entry;
    }
    if (pendingPage_ >= 0) {
        if (pendingPage_ < first || pendingPage_ > last || pendingTheme_ != theme_ || pendingIntensity_ != intensity_ ||
            pendingContrast_ != contrast_ || pendingSaturation_ != saturation_ ||
            pendingSize_ != Document::rasterSize(pageSizes_[pendingPage_], zoom_))
            renderer_.cancel();
        return;
    }
    // Render the active visible page first, then other visible pages, then neighbors.
    if (visible.removeOne(currentPage_)) visible.prepend(currentPage_);
    if (first < visible.first() && !visible.contains(first)) visible.append(first);
    if (!visible.contains(last)) visible.append(last);
    for (int page : visible) {
        const QSize size = Document::rasterSize(pageSizes_[page], zoom_);
        const auto cached = rendered_.constFind(page);
        if (failedPages_.contains(page) ||
            (cached != rendered_.cend() && cached->size == size && cached->theme == theme_ && cached->intensity == intensity_ &&
                cached->contrast == contrast_ && cached->saturation == saturation_))
            continue;
        QImage original;
        if (cached != rendered_.cend() && cached->size == size) original = pages_[page]->originalImage();
        pendingPage_ = page;
        pendingSize_ = size;
        pendingTheme_ = theme_;
        pendingIntensity_ = intensity_;
        pendingContrast_ = contrast_;
        pendingSaturation_ = saturation_;
        renderer_.request(page, zoom_, theme_, std::move(original), pages_[page]->links(), intensity_, contrast_, saturation_);
        return;
    }
}

void DocumentView::setCurrentPage(int page)
{
    if (page == currentPage_ || !pageCanvas(page)) return;
    currentPage_ = page;
    emit currentPageChanged(page);
}

void DocumentView::updateCurrentPage()
{
    const int top = verticalScrollBar()->value();
    const int bottom = top + viewport()->height();
    int bestPage = -1;
    int bestHeight = 0;
    for (int i : visiblePages()) {
        const auto *canvas = pages_[i];
        const int visibleHeight = std::min(bottom, canvas->y() + canvas->height()) - std::max(top, canvas->y());
        if (visibleHeight > bestHeight ||
            (twoPageView_ && visibleHeight > 0 && visibleHeight == bestHeight && i == currentPage_)) {
            bestPage = i;
            bestHeight = visibleHeight;
        }
    }
    if (bestPage >= 0) setCurrentPage(bestPage);
}

void DocumentView::resizeEvent(QResizeEvent *event)
{
    QScrollArea::resizeEvent(event);
    if (!positioning_ && renderingEnabled_) renderTimer_.start(0);
}

void DocumentView::wheelEvent(QWheelEvent *event)
{
    if (!event->modifiers().testFlag(Qt::ControlModifier)) {
        QScrollArea::wheelEvent(event);
        return;
    }

    const int angle = event->angleDelta().y();
    if (angle != 0 && document_) emit zoomRequested(angle / 120.0);
    event->accept();
}

bool DocumentView::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Wheel) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        if (wheel->modifiers().testFlag(Qt::ControlModifier)) {
            wheelEvent(wheel);
            return true;
        }
    }
    return QScrollArea::eventFilter(watched, event);
}

void DocumentView::setTheme(PageCanvas::Theme theme, int intensity, int contrast, int saturation)
{
    intensity = qBound(0, intensity, 100);
    contrast = qBound(0, contrast, 200);
    saturation = qBound(0, saturation, 200);
    if (theme_ == theme && intensity_ == intensity && contrast_ == contrast && saturation_ == saturation) return;
    theme_ = theme;
    intensity_ = intensity;
    contrast_ = contrast;
    saturation_ = saturation;
    failedPages_.clear();
    updateVisiblePages();
}

void DocumentView::setTool(PageCanvas::Tool tool)
{
    const auto highlight = tool == PageCanvas::Tool::Highlight && textSelectionPage_
        ? textSelectionPage_->selectionHighlight() : std::nullopt;
    if (tool != PageCanvas::Tool::Navigate) clearTextSelection();
    tool_ = tool;
    for (auto *canvas : pages_) canvas->setTool(tool);
    if (highlight) emit annotationCreated(*highlight);
}

QString DocumentView::selectedText() const
{
    return textSelectionPage_ ? textSelectionPage_->selectedText() : QString{};
}

void DocumentView::clearTextSelection()
{
    if (!textSelectionPage_) return;
    textSelectionPage_->setTextGlyphs({});
    textSelectionPage_ = nullptr;
}

void DocumentView::revealSearchMatch(int page, QRectF bounds)
{
    auto *canvas = pageCanvas(page);
    if (!canvas) return;
    const auto origin = readingPosition();
    clearSearchHighlight();
    searchHighlightPage_ = canvas;
    canvas->setSearchHighlight(bounds);
    const auto center = canvas->mapPageRect(bounds).center().toPoint() + canvas->pos();
    scroller_.stop(); // Jumps and relayouts replace keyboard scrolling in progress.
    positioning_ = true;
    horizontalScrollBar()->setValue(center.x() - viewport()->width() / 2);
    verticalScrollBar()->setValue(center.y() - viewport()->height() / 2);
    positioning_ = false;
    setCurrentPage(page);
    updateVisiblePages();
    rememberJump(origin);
}

void DocumentView::clearSearchHighlight()
{
    if (!searchHighlightPage_) return;
    searchHighlightPage_->setSearchHighlight({});
    searchHighlightPage_ = nullptr;
}

void DocumentView::setColor(QColor color)
{
    color_ = color;
    for (auto *canvas : pages_) canvas->setColor(color);
}

void DocumentView::setPenWidth(double width)
{
    penWidth_ = width;
    for (auto *canvas : pages_) canvas->setPenWidth(width);
}

void DocumentView::setAnnotations(QVector<Annotation> marks)
{
    marks_ = std::move(marks);
    for (auto *canvas : pages_) canvas->setAnnotations(marks_);
}
