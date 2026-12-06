#include "reader_window.h"
#include "prompt_bar.h"
#include "reader_panels.h"
#include "reader_popups.h"
#include <QApplication>
#include <QDialog>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QScrollBar>
#include <QStatusBar>
#include <QVBoxLayout>
#include <algorithm>
#include <limits>
using namespace ReaderPopups;

void ReaderWindow::showPage(int page, bool bottom)
{
    view_->goToPage(page, bottom);
}

void ReaderWindow::scrollVertical(int amount)
{
    auto *bar = view_->verticalScrollBar();
    bar->setValue(bar->value() + amount);
}

void ReaderWindow::scrollHorizontal(int amount)
{
    auto *bar = view_->horizontalScrollBar();
    bar->setValue(bar->value() + amount);
}

void ReaderWindow::setZoom(double zoom)
{
    zoom_ = std::clamp(zoom, DocumentView::MinimumZoom, DocumentView::MaximumZoom);
    view_->setZoom(zoom_);
    updateStatus();
}

void ReaderWindow::togglePanel(ReaderPanel *panel)
{
    auto *previousFocus = QApplication::focusWidget();
    panel->setVisible(panel->isHidden());
    if (previousFocus && previousFocus->isVisible()) previousFocus->setFocus();
    else focusReader();
}

void ReaderWindow::focusPanel(ReaderPanel *panel)
{
    if (document_.pageCount() == 0) return;
    if (panel == outline_ && !outline_->hasOutline()) {
        showError(QStringLiteral("This document has no outline."));
        return;
    }
    panel->showAndFocus();
}

void ReaderWindow::updateOutlineHighlight()
{
    outline_->highlight({page_, view_->bookmarkPosition(page_).y()});
}

void ReaderWindow::updateBookmarksList()
{
    bookmarks_->setBookmarks(annotations_.bookmarks);
}

Bookmark *ReaderWindow::bookmarkById(int id)
{
    auto &bookmarks = annotations_.bookmarks;
    const auto found = std::find_if(bookmarks.begin(), bookmarks.end(), [id](const Bookmark &mark) { return mark.id == id; });
    return found == bookmarks.end() ? nullptr : &*found;
}

void ReaderWindow::jumpToBookmark(int id)
{
    if (const auto *mark = bookmarkById(id)) view_->goToBookmark(mark->page, mark->position);
}

void ReaderWindow::removeBookmark(int id)
{
    if (!annotationsWritable_ || !bookmarkById(id)) return;
    annotations_.bookmarks.removeIf([id](const Bookmark &bookmark) { return bookmark.id == id; });
    updateBookmarksList();
    dirty_ = true;
    saveAnnotations();
}

bool ReaderWindow::addBookmark(const QString &name)
{
    if (annotations_.nextBookmarkId == std::numeric_limits<int>::max()) return false;
    const int id = annotations_.nextBookmarkId++;
    annotations_.bookmarks.append({id, page_, view_->bookmarkPosition(page_), name.trimmed()});
    updateBookmarksList();
    dirty_ = true;
    if (saveAnnotations()) statusBar()->showMessage(QStringLiteral("Bookmark %1 saved.").arg(annotations_.bookmarks.last().id), 3000);
    return true;
}

bool ReaderWindow::moveChapter(bool forward)
{
    if (chapters_.isEmpty()) {
        position_->setText(QStringLiteral("This document has no navigable chapters."));
        return false;
    }
    int destination = -1;
    for (const auto &chapter : chapters_) {
        // Find the closest chapter start in the requested direction. Duplicate
        // or out-of-order outline destinations must not cause navigation loops.
        if (forward && chapter.page > page_ && (destination < 0 || chapter.page < destination))
            destination = chapter.page;
        if (!forward && chapter.page < page_ && chapter.page > destination)
            destination = chapter.page;
    }
    if (destination < 0) {
        position_->setText(forward ? QStringLiteral("No next chapter.") : QStringLiteral("No previous chapter."));
        return false;
    }
    showPage(destination);
    return true;
}

bool ReaderWindow::moveSection(bool forward)
{
    if (!outline_->hasSections()) {
        position_->setText(QStringLiteral("This document has no navigable sections."));
        return false;
    }
    const OutlineLocation reading{page_, view_->bookmarkPosition(page_).y()};
    const auto destination = forward ? outline_->nextSection(reading) : outline_->previousSection(reading);
    if (!destination) {
        position_->setText(forward ? QStringLiteral("No next section.") : QStringLiteral("No previous section."));
        return false;
    }
    view_->goToBookmark(destination->page, {0, destination->top});
    return true;
}

void ReaderWindow::showLinks()
{
    if (!requireDocument()) return;
    const auto links = document_.links(page_);
    if (links.isEmpty()) { showError(QStringLiteral("This page has no supported links.")); return; }
    prompt_->finish();
    annotationMenu_->hide();
    QDialog dialog(this);
    dialog.setObjectName("linksDialog");
    dialog.setWindowTitle(QStringLiteral("Links on page %1").arg(page_ + 1));
    dialog.resize(600, 360);
    auto *layout = new QVBoxLayout(&dialog);
    auto *list = new QListWidget(&dialog);
    list->setObjectName("linksList");
    list->setAccessibleName(dialog.windowTitle());
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setTextElideMode(Qt::ElideMiddle);
    const auto glyphs = document_.textGlyphs(page_);
    for (const auto &link : links) {
        QString title;
        for (const auto &glyph : glyphs) {
            if (!link.bounds.contains(glyph.bounds.center())) continue;
            title += glyph.text;
            if (!glyph.separatorAfter.isNull()) title += glyph.separatorAfter;
        }
        title = title.simplified();
        const auto destination = link.page >= 0 ? QStringLiteral("Page %1").arg(link.page + 1) : link.url.toDisplayString();
        const auto caption = title.isEmpty() ? destination : QStringLiteral("%1 — %2").arg(title, destination);
        auto *item = new QListWidgetItem(QStringLiteral("%1: %2").arg(list->count() + 1).arg(caption), list);
        item->setToolTip(destination);
    }
    list->setCurrentRow(0);
    layout->addWidget(list);
    auto *status = new QLabel(&dialog);
    status->hide();
    layout->addWidget(status);
    addPickerIndex(dialog, layout, list, status, QStringLiteral("linkIndex"));
    connect(list, &QListWidget::itemActivated, &dialog, &QDialog::accept);
    list->setFocus();
    if (dialog.exec() == QDialog::Accepted && list->currentRow() >= 0)
        view_->followLink(links[list->currentRow()]);
    view_->setFocus();
}
