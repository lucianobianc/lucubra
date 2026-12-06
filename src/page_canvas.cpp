#include "page_canvas.h"
#include <QMouseEvent>
#include <QApplication>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <array>
#include <limits>
#include <utility>

PageCanvas::PageCanvas(QWidget *parent) : QWidget(parent)
{
    setObjectName("pageCanvas");
    setMouseTracking(true);
    setFixedSize(1, 1);
}

void PageCanvas::setPage(QImage image, int page)
{
    links_.clear();
    preparePage(page, image.isNull() ? QSize(1, 1) : image.size());
    setImage(std::move(image));
}

void PageCanvas::preparePage(int page, QSize size, int quarterTurns)
{
    pressedLink_.reset();
    drawing_ = false;
    selectingText_ = false;
    page_ = page;
    quarterTurns_ = quarterTurns;
    pageSize_ = size.expandedTo(QSize(1, 1));
    setFixedSize(quarterTurns_ % 2 == 0 ? pageSize_ : pageSize_.transposed());
    update();
}

void PageCanvas::setImage(QImage image)
{
    original_ = std::move(image);
    display_ = applyTheme(original_, theme_);
    update();
}

void PageCanvas::setRenderedImages(QImage original, QImage display, Theme theme)
{
    original_ = std::move(original);
    display_ = std::move(display);
    theme_ = theme;
    update();
}

void PageCanvas::releaseImage()
{
    pressedLink_.reset();
    drawing_ = false;
    original_ = {};
    display_ = {};
    update();
}

QImage PageCanvas::applyTheme(const QImage &source, Theme theme, const std::function<bool()> &shouldAbort, int intensity, int contrast, int saturation)
{
    if (source.isNull()) return {};
    auto result = source.convertToFormat(QImage::Format_RGB32);
    intensity = qBound(0, intensity, 100);
    contrast = qBound(0, contrast, 200);
    saturation = qBound(0, saturation, 200);
    if (theme == Theme::Light || (intensity == 0 && contrast == 100 && saturation == 100)) return result;
    const QColor paper = theme == Theme::Dark ? QColor("#202329") :
        theme == Theme::Sepia ? QColor("#ead9b5") : QColor("#301b29");
    const QColor ink = theme == Theme::Dark ? QColor("#dadde3") :
        theme == Theme::Sepia ? QColor("#463627") : QColor("#e4bcc5");
    const auto mappedColor = [&paper, &ink, intensity, contrast, saturation](int red, int green, int blue) {
        const double light = (0.2126 * red + 0.7152 * green + 0.0722 * blue) / 255;
        const auto blend = [intensity, light](int original, int paperChannel, int inkChannel) {
            const int filtered = qRound(inkChannel + light * (paperChannel - inkChannel));
            return (original * (100 - intensity) + filtered * intensity + 50) / 100;
        };
        const int r = blend(red, paper.red(), ink.red());
        const int g = blend(green, paper.green(), ink.green());
        const int b = blend(blue, paper.blue(), ink.blue());
        if (contrast == 100 && saturation == 100) return qRgb(r, g, b);
        const double luminance = 0.2126 * r + 0.7152 * g + 0.0722 * b;
        const auto adjust = [luminance, contrast, saturation](int channel) {
            const double saturated = luminance + (channel - luminance) * saturation / 100.0;
            return qBound(0, qRound(128 + (saturated - 128) * contrast / 100.0), 255);
        };
        return qRgb(adjust(r), adjust(g), adjust(b));
    };
    std::array<QRgb, 256> grayColors;
    for (int i = 0; i < 256; ++i) grayColors[i] = mappedColor(i, i, i);
    // Grayscale text and scanned pages reuse the exact same color mapping.
    for (int y = 0; y < result.height(); ++y) {
        if (shouldAbort && shouldAbort()) return {};
        auto *row = reinterpret_cast<QRgb *>(result.scanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            const int red = qRed(row[x]), green = qGreen(row[x]), blue = qBlue(row[x]);
            row[x] = red == green && green == blue ? grayColors[red] : mappedColor(red, green, blue);
        }
    }
    return result;
}

void PageCanvas::setTheme(Theme theme)
{
    theme_ = theme;
    display_ = applyTheme(original_, theme_);
    update();
}

void PageCanvas::setTool(Tool tool)
{
    pressedLink_.reset();
    drawing_ = false;
    tool_ = tool;
    setToolTip({});
    setCursor(tool == Tool::Navigate ? Qt::ArrowCursor : Qt::CrossCursor);
    update();
}

void PageCanvas::setAnnotations(QVector<Annotation> marks) { marks_ = std::move(marks); update(); }

void PageCanvas::setSearchHighlight(QRectF bounds)
{
    searchHighlight_ = bounds;
    update();
}

QRectF PageCanvas::pagePixels(QRectF bounds) const
{
    return QTransform::fromScale(pageSize_.width(), pageSize_.height()).mapRect(bounds);
}

QRectF PageCanvas::mapPageRect(QRectF bounds) const
{
    return pageTransform().mapRect(pagePixels(bounds));
}

void PageCanvas::setTextGlyphs(QVector<TextGlyph> glyphs)
{
    glyphs_ = std::move(glyphs);
    clearTextSelection();
}

void PageCanvas::clearTextSelection()
{
    selectionAnchor_ = selectionEnd_ = -1;
    selectingText_ = false;
    update();
}

QString PageCanvas::selectedText() const
{
    QString text;
    if (selectionEnd_ < 0) return text;
    const auto [first, last] = std::minmax(selectionAnchor_, selectionEnd_);
    for (int i = first; i <= last; ++i) {
        text += glyphs_[i].text;
        if (i < last && !glyphs_[i].separatorAfter.isNull()) text += glyphs_[i].separatorAfter;
    }
    return text;
}

std::optional<Annotation> PageCanvas::selectionHighlight() const
{
    if (selectionEnd_ < 0) return std::nullopt;
    Annotation mark{page_, Annotation::Kind::TextHighlight, color_, penWidth_, {}, {}};
    const auto [first, last] = std::minmax(selectionAnchor_, selectionEnd_);
    for (int i = first; i <= last; ++i) {
        const QRectF bounds = glyphs_[i].bounds.intersected(QRectF(0, 0, 1, 1));
        if (bounds.isEmpty()) continue;
        mark.points.append(bounds.topLeft());
        mark.points.append(bounds.bottomRight());
    }
    if (mark.points.isEmpty()) return std::nullopt;
    return mark;
}

int PageCanvas::nearestGlyph(QPointF point, double maximumDistance) const
{
    point = pageTransform().inverted().map(point);
    const auto scale = QTransform::fromScale(pageSize_.width(), pageSize_.height());
    double bestDistance = maximumDistance * maximumDistance;
    int nearest = -1;
    for (int i = 0; i < glyphs_.size(); ++i) {
        const QRectF bounds = scale.mapRect(glyphs_[i].bounds);
        const double dx = point.x() - std::clamp(point.x(), bounds.left(), bounds.right());
        const double dy = point.y() - std::clamp(point.y(), bounds.top(), bounds.bottom());
        const double distance = dx * dx + dy * dy;
        if (distance < bestDistance) {
            nearest = i;
            bestDistance = distance;
        }
    }
    return nearest;
}

void PageCanvas::extendTextSelection(QPointF point)
{
    if (selectionEnd_ < 0 && (point - selectionStart_).manhattanLength() < 2) return;
    const int end = nearestGlyph(point, std::numeric_limits<double>::infinity());
    if (end == selectionEnd_) return;
    selectionEnd_ = end;
    update();
}

void PageCanvas::paintAnnotation(QPainter &painter, const Annotation &mark) const
{
    if (mark.page != page_ || mark.points.size() < 2) return;
    auto pixel = [this](QPointF p) { return QPointF(p.x() * pageSize_.width(), p.y() * pageSize_.height()); };
    if (mark.kind == Annotation::Kind::TextHighlight) {
        QPainterPath selection;
        selection.setFillRule(Qt::WindingFill);
        for (int i = 1; i < mark.points.size(); i += 2)
            selection.addRect(QRectF(pixel(mark.points[i - 1]), pixel(mark.points[i])).normalized());
        QColor color = mark.color;
        color.setAlpha(85);
        painter.fillPath(selection, color);
    } else if (mark.kind == Annotation::Kind::Highlight) {
        QColor color = mark.color;
        color.setAlpha(85);
        painter.fillRect(QRectF(pixel(mark.points.first()), pixel(mark.points.last())).normalized(), color);
    } else if (mark.kind == Annotation::Kind::Text) {
        const QRectF box = QRectF(pixel(mark.points.first()), pixel(mark.points.last())).normalized();
        painter.setPen(QPen(mark.color, 1, Qt::DashLine));
        painter.drawRect(box);
        QFont font = painter.font();
        font.setPixelSize(std::max(8, qRound(mark.width * pageSize_.width())));
        painter.setFont(font);
        painter.setPen(mark.color);
        painter.drawText(box.adjusted(4, 4, -4, -4), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, mark.text);
    } else {
        painter.setPen(QPen(mark.color, mark.width * pageSize_.width(), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPainterPath path(pixel(mark.points.first()));
        for (int i = 1; i < mark.points.size(); ++i) path.lineTo(pixel(mark.points[i]));
        painter.drawPath(path);
    }
}

void PageCanvas::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setTransform(pageTransform());
    const QRect pageRect(QPoint{}, pageSize_);
    if (display_.isNull()) painter.fillRect(pageRect, palette().base());
    else painter.drawImage(pageRect, display_);
    for (const auto &mark : marks_) paintAnnotation(painter, mark);
    if (drawing_) paintAnnotation(painter, draft_);
    if (!searchHighlight_.isEmpty()) {
        const QRectF match = pagePixels(searchHighlight_);
        painter.fillRect(match, QColor(255, 190, 50, 125));
        painter.setPen(QColor(204, 121, 15));
        painter.drawRect(match);
    }
    if (selectionEnd_ >= 0) {
        QColor color = palette().highlight().color();
        color.setAlpha(110);
        const auto scale = QTransform::fromScale(pageSize_.width(), pageSize_.height());
        const auto [first, last] = std::minmax(selectionAnchor_, selectionEnd_);
        for (int i = first; i <= last; ++i)
            painter.fillRect(scale.mapRect(glyphs_[i].bounds), color);
    }
}

QTransform PageCanvas::pageTransform() const
{
    QTransform rotation;
    rotation.rotate(90 * quarterTurns_);
    const QRectF bounds = rotation.mapRect(QRectF(QPointF{}, QSizeF(pageSize_)));
    return rotation * QTransform::fromTranslate(-bounds.x(), -bounds.y());
}

QPointF PageCanvas::normalized(const QPointF &point, bool clampToPage) const
{
    const QPointF pagePoint = pageTransform().inverted().map(point);
    if (!clampToPage) return {pagePoint.x() / pageSize_.width(), pagePoint.y() / pageSize_.height()};
    return {std::clamp(pagePoint.x() / pageSize_.width(), 0.0, 1.0),
        std::clamp(pagePoint.y() / pageSize_.height(), 0.0, 1.0)};
}

const DocumentLink *PageCanvas::linkAt(QPointF point) const
{
    const auto normalizedPoint = normalized(point, false);
    for (const auto &link : links_)
        if (link.bounds.contains(normalizedPoint)) return &link;
    return nullptr;
}

void PageCanvas::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton || event->button() == Qt::RightButton) emit pageActivated(page_);
    if (event->button() != Qt::LeftButton || original_.isNull()) return;
    if (tool_ == Tool::Navigate) {
        emit textSelectionRequested();
        clearTextSelection();
        selectionStart_ = event->position();
        if (const auto *link = linkAt(selectionStart_)) pressedLink_ = *link;
        else pressedLink_.reset();
        selectionAnchor_ = nearestGlyph(selectionStart_, 6);
        selectingText_ = selectionAnchor_ >= 0;
        return;
    }
    if (tool_ == Tool::Eraser) { eraseAt(event->position()); return; }
    drawing_ = true;
    draft_ = Annotation{page_, tool_ == Tool::Highlight ? Annotation::Kind::Highlight :
        tool_ == Tool::Text ? Annotation::Kind::Text : Annotation::Kind::Ink,
        color_, tool_ == Tool::Text ? 0.022 : penWidth_,
        {normalized(event->position()), normalized(event->position())}, {}};
    update();
}

void PageCanvas::mouseMoveEvent(QMouseEvent *event)
{
    if (tool_ == Tool::Navigate && event->buttons() == Qt::NoButton) {
        const auto *link = original_.isNull() ? nullptr : linkAt(event->position());
        setCursor(link ? Qt::PointingHandCursor : Qt::ArrowCursor);
        setToolTip(link ? (link->page >= 0 ? QStringLiteral("Page %1").arg(link->page + 1)
            : link->url.toDisplayString()) : QString{});
    }
    if (selectingText_) {
        extendTextSelection(event->position());
        return;
    }
    if (tool_ == Tool::Eraser && event->buttons().testFlag(Qt::LeftButton)) {
        eraseAt(event->position());
        return;
    }
    if (!drawing_) return;
    const QPointF point = normalized(event->position());
    if (draft_.kind != Annotation::Kind::Ink) draft_.points.last() = point;
    else draft_.points.append(point);
    update();
}

void PageCanvas::mouseReleaseEvent(QMouseEvent *event)
{
    if (tool_ == Tool::Navigate && event->button() == Qt::LeftButton) {
        if (selectingText_) extendTextSelection(event->position());
        selectingText_ = false;
        const auto link = std::exchange(pressedLink_, std::nullopt);
        if (link && selectionEnd_ < 0 &&
            (event->position() - selectionStart_).manhattanLength() < QApplication::startDragDistance())
            emit linkActivated(*link);
        return;
    }
    if (!drawing_ || event->button() != Qt::LeftButton) return;
    mouseMoveEvent(event);
    pressedLink_.reset();
    drawing_ = false;
    if (draft_.kind == Annotation::Kind::Ink ||
        (std::abs(draft_.points.first().x() - draft_.points.last().x()) > 0.002 &&
         std::abs(draft_.points.first().y() - draft_.points.last().y()) > 0.002)) {
        if (draft_.kind == Annotation::Kind::Text) emit textBoxRequested(draft_);
        else emit annotationCreated(draft_);
    }
    update();
}

void PageCanvas::eraseAt(QPointF point)
{
    point = pageTransform().inverted().map(point);
    auto pixel = [this](QPointF p) { return QPointF(p.x() * pageSize_.width(), p.y() * pageSize_.height()); };
    // Walk backwards so overlapping annotations are erased from top to bottom.
    for (int i = marks_.size() - 1; i >= 0; --i) {
        const auto &mark = marks_[i];
        if (mark.page != page_ || mark.points.size() < 2) continue;
        bool hit = false;
        if (mark.kind == Annotation::Kind::TextHighlight) {
            for (int j = 1; j < mark.points.size() && !hit; j += 2) {
                hit = QRectF(pixel(mark.points[j - 1]), pixel(mark.points[j])).normalized()
                    .adjusted(-4, -4, 4, 4).contains(point);
            }
        } else if (mark.kind != Annotation::Kind::Ink) {
            hit = QRectF(pixel(mark.points.first()), pixel(mark.points.last())).normalized()
                .adjusted(-4, -4, 4, 4).contains(point);
        } else {
            const double radius = 7 + mark.width * pageSize_.width() / 2;
            for (int j = 1; j < mark.points.size() && !hit; ++j) {
                const QPointF start = pixel(mark.points[j - 1]);
                const QPointF segment = pixel(mark.points[j]) - start;
                const double lengthSquared = QPointF::dotProduct(segment, segment);
                const double t = lengthSquared > 0 ? std::clamp(
                    QPointF::dotProduct(point - start, segment) / lengthSquared, 0.0, 1.0) : 0;
                const QPointF delta = point - (start + t * segment);
                hit = QPointF::dotProduct(delta, delta) <= radius * radius;
            }
        }
        if (hit) { emit annotationEraseRequested(i); return; }
    }
}
