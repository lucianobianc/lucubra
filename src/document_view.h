#pragma once
#include "document.h"
#include "page_canvas.h"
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
    void goToPage(int page, bool bottom = false);
    void toggleJumpPosition();
    void setZoom(double zoom);
    void setTwoPageView(bool enabled);
    void rotatePages(int quarterTurns);
    int rotation() const { return quarterTurns_; }
    void restorePosition(int page, QPoint scrollPosition);
    QPointF bookmarkPosition(int page) const;
    void goToBookmark(int page, QPointF position);
    void setTheme(PageCanvas::Theme theme);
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
signals:
    void currentPageChanged(int page);
    void zoomRequested(double steps);
    void annotationCreated(const Annotation &mark);
    void textBoxRequested(const Annotation &box);
    void annotationEraseRequested(int index);
    void annotationToolsRequested(QPoint globalPosition);
    void renderFailed();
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
    void updateVisiblePages();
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
    double zoom_ = 1;
    int quarterTurns_ = 0;
    PageCanvas::Theme theme_ = PageCanvas::Theme::Light;
    PageCanvas::Tool tool_ = PageCanvas::Tool::Navigate;
    QColor color_ = QColor("#e5b93f");
    double penWidth_ = 0.004;
    int currentPage_ = -1;
    bool positioning_ = false;
    bool twoPageView_ = false;
};
