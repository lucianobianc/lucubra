#pragma once
#include "annotations.h"
#include "text_glyph.h"
#include <QWidget>
#include <QImage>
#include <QTransform>
#include <optional>
#include <functional>

class PageCanvas : public QWidget {
    Q_OBJECT
public:
    enum class Tool { Navigate, Highlight, Ink, Text, Eraser };
    enum class Theme { Light, Dark, Sepia, Burgundy };
    explicit PageCanvas(QWidget *parent = nullptr);
    void setPage(QImage image, int page);
    void preparePage(int page, QSize size, int quarterTurns = 0);
    void setImage(QImage image);
    void releaseImage();
    const QImage &originalImage() const { return original_; }
    void setRenderedImages(QImage original, QImage display, Theme theme);
    bool hasImage() const { return !original_.isNull(); }
    bool isDrawing() const { return drawing_; }
    int pageNumber() const { return page_; }
    void setTheme(Theme theme);
    void setTool(Tool tool);
    void setColor(QColor color) { color_ = color; }
    void setPenWidth(double width) { penWidth_ = width; }
    void setAnnotations(QVector<Annotation> marks);
    void setTextGlyphs(QVector<TextGlyph> glyphs);
    void clearTextSelection();
    QString selectedText() const;
    std::optional<Annotation> selectionHighlight() const;
    void setSearchHighlight(QRectF bounds);
    QRectF mapPageRect(QRectF bounds) const;
    QPointF normalized(const QPointF &point, bool clampToPage = true) const;
    static QImage applyTheme(const QImage &source, Theme theme,
        const std::function<bool()> &shouldAbort = {});
signals:
    void pageActivated(int page);
    void textSelectionRequested();
    void annotationCreated(const Annotation &mark);
    void textBoxRequested(const Annotation &box);
    void annotationEraseRequested(int index);
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
private:
    void eraseAt(QPointF point);
    QTransform pageTransform() const;
    QRectF pagePixels(QRectF bounds) const;
    int nearestGlyph(QPointF point, double maximumDistance) const;
    void extendTextSelection(QPointF point);
    void paintAnnotation(QPainter &painter, const Annotation &mark) const;
    QImage original_, display_;
    QVector<Annotation> marks_;
    QVector<TextGlyph> glyphs_;
    QRectF searchHighlight_;
    QPointF selectionStart_;
    int selectionAnchor_ = -1;
    int selectionEnd_ = -1;
    bool selectingText_ = false;
    Annotation draft_;
    Theme theme_ = Theme::Light;
    Tool tool_ = Tool::Navigate;
    QColor color_ = QColor("#e5b93f");
    double penWidth_ = 0.004;
    int page_ = 0;
    int quarterTurns_ = 0;
    QSize pageSize_{1, 1};
    bool drawing_ = false;
};
