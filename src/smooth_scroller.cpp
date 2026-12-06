#include "smooth_scroller.h"
#include <QAbstractScrollArea>
#include <QScrollBar>
#include <QWidget>
#include <algorithm>
#include <cmath>

namespace {
constexpr int FrameInterval = 16;     // Milliseconds, about 60 frames per second.
constexpr double EaseTime = 30;       // Milliseconds for a step to cover about 63% of its distance.
constexpr double StepDuration = 100;  // A held key covers one step in this many milliseconds.
constexpr double HoldDelay = 150;     // Holding longer than a tap starts continuous scrolling.

double sign(double value) { return value > 0 ? 1 : value < 0 ? -1 : 0; }
}

SmoothScroller::SmoothScroller(QAbstractScrollArea *area) : QObject(area), area_(area)
{
    timer_.setInterval(FrameInterval);
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_, &QTimer::timeout, this, &SmoothScroller::advance);
}

void SmoothScroller::scrollBy(QPointF distance, bool holdable)
{
    if (!timer_.isActive() || scrolledElsewhere()) {
        position_ = QPointF(area_->horizontalScrollBar()->value(), area_->verticalScrollBar()->value());
        remaining_ = {};
    }
    // A new direction replaces the old steps instead of adding to them.
    if (sign(distance.x()) * sign(remaining_.x()) < 0) remaining_.setX(0);
    if (sign(distance.y()) * sign(remaining_.y()) < 0) remaining_.setY(0);
    remaining_ += distance;
    held_ = holdable;
    velocity_ = holdable ? distance / StepDuration : QPointF{};
    sincePress_.start();
    sinceFrame_.start();
    timer_.start();
}

void SmoothScroller::release()
{
    held_ = false;
}

void SmoothScroller::stop()
{
    timer_.stop();
    remaining_ = {};
    held_ = false;
}

bool SmoothScroller::scrolledElsewhere() const
{
    // Something else moved the view, such as a jump to another page.
    return area_->horizontalScrollBar()->value() != qRound(position_.x()) ||
        area_->verticalScrollBar()->value() != qRound(position_.y());
}

void SmoothScroller::advance()
{
    if (scrolledElsewhere() || !area_->window()->isActiveWindow()) {
        stop();
        return;
    }
    const double elapsed = std::min<double>(sinceFrame_.restart(), 4 * FrameInterval);
    const QPointF eased = remaining_ * (1 - std::exp(-elapsed / EaseTime));
    remaining_ -= eased;
    QPointF movement = eased;
    if (held_ && sincePress_.elapsed() > HoldDelay) movement += velocity_ * elapsed;

    auto *horizontal = area_->horizontalScrollBar();
    auto *vertical = area_->verticalScrollBar();
    position_ += movement;
    position_.setX(std::clamp<double>(position_.x(), horizontal->minimum(), horizontal->maximum()));
    position_.setY(std::clamp<double>(position_.y(), vertical->minimum(), vertical->maximum()));
    horizontal->setValue(qRound(position_.x()));
    vertical->setValue(qRound(position_.y()));

    const bool stepsDone = std::abs(remaining_.x()) < 0.5 && std::abs(remaining_.y()) < 0.5;
    if (stepsDone && !held_) {
        // Land exactly on the target instead of stopping just short of it.
        position_ += remaining_;
        horizontal->setValue(qRound(position_.x()));
        vertical->setValue(qRound(position_.y()));
        stop();
    }
}
