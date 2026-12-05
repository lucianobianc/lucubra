#include "reader_search.h"
#include "document.h"
#include "document_view.h"
#include <QLabel>
#include <QLineEdit>
#include <QStatusBar>
#include <algorithm>

ReaderSearch::ReaderSearch(const Document &document, DocumentView *view, QStatusBar *bar)
    : QObject(bar), document_(document), view_(view)
{
    input_ = new QLineEdit(bar);
    input_->setObjectName("findInput");
    input_->setAccessibleName(QStringLiteral("Find text in document"));
    input_->setPlaceholderText(QStringLiteral("Find text · Enter to search · Esc to exit"));
    input_->hide();
    bar->addPermanentWidget(input_, 1);
    status_ = new QLabel(bar);
    status_->setObjectName("findStatus");
    status_->hide();
    bar->addPermanentWidget(status_);
    connect(input_, &QLineEdit::returnPressed, this, &ReaderSearch::submit);
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, &ReaderSearch::scanPage);
}

void ReaderSearch::begin()
{
    if (document_.pageCount() == 0) return;
    stop();
    active_ = true;
    input_->show();
    input_->setFocus();
    input_->selectAll();
}

void ReaderSearch::submit()
{
    const auto query = input_->text().trimmed();
    input_->hide();
    view_->setFocus();
    if (query.isEmpty()) {
        stop();
        return;
    }
    input_->setText(query);
    startPage_ = view_->currentPage();
    nextPage_ = 0;
    status_->setText(QStringLiteral("Searching… · Esc to cancel"));
    status_->show();
    timer_.start(0);
}

void ReaderSearch::scanPage()
{
    const int count = document_.pageCount();
    const int page = (startPage_ + nextPage_) % count;
    const bool first = matches_.isEmpty();
    for (const auto &bounds : document_.findText(page, input_->text()))
        matches_.append({page, bounds});
    ++nextPage_;
    if (first && !matches_.isEmpty()) {
        match_ = 0;
        if (page == startPage_) {
            const double top = view_->bookmarkPosition(page).y();
            const auto visible = std::find_if(matches_.cbegin(), matches_.cend(),
                [top](const Match &match) { return match.bounds.bottom() >= top; });
            if (visible != matches_.cend()) match_ = visible - matches_.cbegin();
        }
        showMatch();
    }
    if (nextPage_ < count) {
        if (match_ >= 0)
            status_->setText(QStringLiteral("Match %1 of %2 found so far · n/p · Esc")
                .arg(match_ + 1).arg(matches_.size()));
        timer_.start(0);
    } else if (matches_.isEmpty()) {
        status_->setText(QStringLiteral("No matches · / to search again · Esc to exit"));
    } else {
        const auto split = std::find_if(matches_.begin(), matches_.end(),
            [this](const Match &match) { return match.page < startPage_; });
        const auto offset = split - matches_.begin();
        std::rotate(matches_.begin(), split, matches_.end());
        match_ = (match_ + matches_.size() - offset) % matches_.size();
        status_->setText(QStringLiteral("Match %1 of %2 · n/p · Esc")
            .arg(match_ + 1).arg(matches_.size()));
    }
}

void ReaderSearch::moveMatch(int direction)
{
    if (match_ < 0) return;
    const auto count = matches_.size();
    match_ = (match_ + direction + count) % count;
    showMatch();
}

void ReaderSearch::showMatch()
{
    const auto &match = matches_[match_];
    view_->revealSearchMatch(match.page, match.bounds);
    const auto label = nextPage_ < document_.pageCount()
        ? QStringLiteral("Match %1 of %2 found so far · n/p · Esc")
        : QStringLiteral("Match %1 of %2 · n/p · Esc");
    status_->setText(label.arg(match_ + 1).arg(matches_.size()));
}

void ReaderSearch::stop()
{
    timer_.stop();
    active_ = false;
    matches_.clear();
    match_ = -1;
    input_->hide();
    status_->hide();
    view_->clearSearchHighlight();
}
