#pragma once
#include <QElapsedTimer>
#include <QObject>
#include <QPointF>
#include <QTimer>

class QAbstractScrollArea;

// Animates keyboard scrolling. A step eases out over about a tenth of a second.
// While its key is held, scrolling then continues at a steady speed until the
// key is released, instead of following the keyboard's jerky auto-repeat.
class SmoothScroller : public QObject {
    Q_OBJECT
public:
    explicit SmoothScroller(QAbstractScrollArea *area);
    // Scrolls by the distance in pixels. With holdable set, the scrolling
    // continues in the same direction until release() is called.
    void scrollBy(QPointF distance, bool holdable);
    void release();
    void stop();
    bool isScrolling() const { return timer_.isActive(); }

private:
    void advance();
    bool scrolledElsewhere() const;

    QAbstractScrollArea *area_;
    QTimer timer_;
    QElapsedTimer sincePress_;
    QElapsedTimer sinceFrame_;
    QPointF position_;  // Exact position, as scroll bars only hold whole pixels.
    QPointF remaining_; // Distance of the current steps still to cover.
    QPointF velocity_;  // Pixels per millisecond while the key is held.
    bool held_ = false;
};
