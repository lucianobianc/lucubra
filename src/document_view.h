#pragma once
#include "document.h"
#include "page_canvas.h"
#include "page_renderer.h"
#include "smooth_scroller.h"
#include <QHash>
#include <QSet>
#include <QScrollArea>
#include <QTimer>

// Lays out every page but only keeps raster images near the viewport in memory.
class DocumentView : public QScrollArea {
    Q_OBJECT
public:
    explicit DocumentView(QWidget *parent = nullptr);
    static constexpr double MinimumZoom = 0.5;
    static constexpr double MaximumZoom = 6.0;
    static constexpr double ZoomStep = 0.25;
    void setDocument(const Document *document);
    void setRenderingEnabled(bool enabled);
    void goToPage(int page, bool bottom = false);
    // The first page of the next or previous row, so two-page view moves by pairs.
    // Returns -1 when there is no such row.
    int adjacentPage(int page, int direction) const;
    // Keyboard scrolling by a number of steps. A step covers the same part of the
    // page at every zoom. With holdable set, scrolling continues until releaseScroll().
    void scrollSteps(int horizontal, int vertical, bool holdable);
    void scrollSmoothly(QPoint distance);
    void releaseScroll() { scroller_.release(); }
    bool isScrolling() const { return scroller_.isScrolling(); }
    void toggleJumpPosition();
    void followLink(const DocumentLink &link);
    void setZoom(double zoom);
    void setTwoPageView(bool enabled);
    void rotatePages(int quarterTurns);
    int rotation() const { return quarterTurns_; }
    void restorePosition(int page, QPoint scrollPosition);
    QPointF bookmarkPosition(int page) const;
    void goToBookmark(int page, QPointF position);
    void setTheme(PageCanvas::Theme theme, int intensity = 100, int contrast = 100, int saturation = 100);
    int filterIntensity() const { return intensity_; }
    int filterContrast() const { return contrast_; }
    int filterSaturation() const { return saturation_; }
    void setTool(PageCanvas::Tool tool);
    void setColor(QColor color);
    void setPenWidth(double width);
    void setAnnotations(QVector<Annotation> marks);
    QString selectedText() const;
    void clearTextSelection();
    void revealSearchMatch(int page, QRectF bounds);
    void clearSearchHighlight();
    int currentPage() const { return currentPage_; }
    PageCanvas *pageCanvas(int page) const;
    bool isRendering() const { return pendingPage_ >= 0 || renderTimer_.isActive(); }
signals:
    void currentPageChanged(int page);
    void zoomRequested(double steps);
    void annotationCreated(const Annotation &mark);
    void textBoxRequested(const Annotation &box);
    void annotationEraseRequested(int index);
    void annotationToolsRequested(QPoint globalPosition);
    void renderFailed();
    void externalLinkRequested(QUrl url);
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
private:
    struct ReadingPosition {
        int page;
        QPointF offset;
    };
    ReadingPosition readingPosition() const;
    void rememberJump(const ReadingPosition &origin);
    std::optional<ReadingPosition> previousJump_;
    void layoutPages();
    void relayoutAtCurrentPage();
    void revealPageHorizontally(const PageCanvas *canvas);
    QVector<int> visiblePages() const;
    void updateVisiblePages();
    struct PageRow {
        int first;
        int count;
        int width;
        int height;
        int top = 0;
    };
    struct RenderState {
        QSize size;
        PageCanvas::Theme theme;
        int intensity;
        int contrast;
        int saturation;
    };
    QVector<PageRow> rows_;
    QHash<int, RenderState> rendered_;
    QSet<int> failedPages_;
    PageRenderer renderer_;
    SmoothScroller scroller_;
    int pendingPage_ = -1;
    int pendingIntensity_ = 100;
    int pendingContrast_ = 100;
    int pendingSaturation_ = 100;
    QSize pendingSize_;
    PageCanvas::Theme pendingTheme_ = PageCanvas::Theme::Light;
    void updateCurrentPage();
    void setCurrentPage(int page);
    QWidget *pagesWidget_;
    PageCanvas *textSelectionPage_ = nullptr;
    PageCanvas *searchHighlightPage_ = nullptr;
    const Document *document_ = nullptr;
    QVector<PageCanvas *> pages_;
    QVector<QSizeF> pageSizes_;
    QVector<Annotation> marks_;
    QTimer renderTimer_;
    int intensity_ = 100;
    int contrast_ = 100;
    int saturation_ = 100;
    double zoom_ = 1;
    int quarterTurns_ = 0;
    PageCanvas::Theme theme_ = PageCanvas::Theme::Light;
    PageCanvas::Tool tool_ = PageCanvas::Tool::Navigate;
    QColor color_ = QColor("#e5b93f");
    double penWidth_ = 0.004;
    int currentPage_ = -1;
    bool renderingEnabled_ = true;
    bool positioning_ = false;
    bool twoPageView_ = false;
};
