#include "reader_window.h"
#include "reader_search.h"
#include "reader_popups.h"
#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDockWidget>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QStatusBar>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <iterator>
#include <limits>
using namespace ReaderPopups;

void ReaderWindow::createOutlinePanel()
{
    outlineDock_ = new QDockWidget(QStringLiteral("Document outline"), this);
    outlineDock_->setObjectName("outlineDock");
    outlineTree_ = new QTreeWidget(outlineDock_);
    outlineTree_->setHeaderHidden(true);
    outlineTree_->setMinimumWidth(220);
    outlineDock_->setWidget(outlineTree_);
    addDockWidget(Qt::LeftDockWidgetArea, outlineDock_);
    outlineDock_->hide();
    outlineDock_->toggleViewAction()->setEnabled(false);
    const auto jumpToItem = [this](QTreeWidgetItem *item) {
        const int destination = item->data(0, Qt::UserRole).toInt();
        if (destination >= 0) view_->goToBookmark(destination, {0, item->data(0, Qt::UserRole + 1).toDouble()});
    };
    connect(outlineTree_, &QTreeWidget::itemActivated, this, jumpToItem);
    connect(outlineTree_, &QTreeWidget::itemClicked, this, jumpToItem);
}

void ReaderWindow::populateOutline()
{
    activeOutlineItem_ = nullptr;
    outlineByPage_.clear();
    outlineTree_->clear();
    std::function<void(const QVector<OutlineEntry> &, QTreeWidgetItem *, int)> append;
    append = [&](const auto &items, QTreeWidgetItem *parent, int depth) {
        for (const auto &entry : items) {
            auto *item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(outlineTree_);
            item->setText(0, entry.title);
            const int page = entry.page;
            if (page >= 0 && page < document_.pageCount()) {
                item->setData(0, Qt::UserRole, page);
                const double top = entry.top;
                item->setData(0, Qt::UserRole + 1, top);
                const auto key = qMakePair(page, top);
                const auto previous = outlineByPage_.constFind(key);
                // A subsection is more specific when it starts on the same page as its chapter.
                if (previous == outlineByPage_.cend() || previous.value().first < depth)
                    outlineByPage_.insert(key, {depth, item});
            } else {
                item->setData(0, Qt::UserRole, -1);
                item->setFlags(item->flags() & ~Qt::ItemIsSelectable);
            }
            append(entry.children, item, depth + 1);
        }
    };
    append(document_.outline(), nullptr, 0);
    const bool hasOutline = outlineTree_->topLevelItemCount() > 0;
    outlineDock_->toggleViewAction()->setEnabled(hasOutline);
    outlineDock_->setVisible(hasOutline);
    if (hasOutline) outlineTree_->expandToDepth(0);
}

void ReaderWindow::highlightOutlinePage(int page)
{
    const auto &destinations = outlineByPage_;
    const auto next = destinations.upperBound({page, view_->bookmarkPosition(page).y() + 0.001});
    auto *item = next == destinations.cbegin() ? nullptr : std::prev(next).value().second;
    if (activeOutlineItem_ != item) {
        if (activeOutlineItem_) {
            for (int role : {Qt::FontRole, Qt::BackgroundRole, Qt::ForegroundRole})
                activeOutlineItem_->setData(0, role, {});
        }
        activeOutlineItem_ = item;
        outlineTree_->setCurrentItem(item, 0, QItemSelectionModel::Clear);
        if (item) {
            auto font = outlineTree_->font();
            font.setBold(true);
            item->setFont(0, font);
            for (auto *parent = item->parent(); parent; parent = parent->parent()) parent->setExpanded(true);
            outlineTree_->scrollToItem(item);
        }
    }
    if (item) {
        // Use explicit brushes so the reading position stays visible when the PDF has focus.
        const auto colors = outlineTree_->palette();
        item->setBackground(0, colors.brush(QPalette::Active, QPalette::Highlight));
        item->setForeground(0, colors.brush(QPalette::Active, QPalette::HighlightedText));
    }
}

void ReaderWindow::createBookmarksPanel()
{
    bookmarksDock_ = new QDockWidget(QStringLiteral("Bookmarks"), this);
    bookmarksDock_->setObjectName("bookmarksDock");
    bookmarksList_ = new QListWidget(bookmarksDock_);
    bookmarksList_->setObjectName("bookmarksList");
    bookmarksList_->setAccessibleName(bookmarksDock_->windowTitle());
    bookmarksList_->setContextMenuPolicy(Qt::CustomContextMenu);
    bookmarksDock_->setWidget(bookmarksList_);
    addDockWidget(Qt::RightDockWidgetArea, bookmarksDock_);
    bookmarksDock_->hide();
    connect(bookmarksList_, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        jumpToBookmark(item->data(Qt::UserRole).toInt());
    });
    connect(bookmarksList_, &QListWidget::customContextMenuRequested, this, [this](const QPoint &point) {
        const auto *item = bookmarksList_->itemAt(point);
        if (!item || !annotationsWritable_) return;
        const int id = item->data(Qt::UserRole).toInt();
        QMenu menu(this);
        menu.setObjectName("bookmarkContextMenu");
        const auto *rename = menu.addAction(QStringLiteral("Rename…"));
        const auto *remove = menu.addAction(QStringLiteral("Delete"));
        const auto *chosen = menu.exec(bookmarksList_->viewport()->mapToGlobal(point));
        if (chosen == rename || chosen == remove) editBookmark(id, chosen == remove);
    });
}

void ReaderWindow::togglePanel(QDockWidget *panel)
{
    auto *previousFocus = QApplication::focusWidget();
    const bool show = panel->isHidden();
    panel->setVisible(show);
    if (previousFocus && previousFocus->isVisible()) previousFocus->setFocus();
    else focusReader();
}

void ReaderWindow::updateBookmarksList()
{
    const auto *current = bookmarksList_->currentItem();
    const int selected = current ? current->data(Qt::UserRole).toInt() : -1;
    bookmarksList_->clear();
    for (const auto &mark : annotations_.bookmarks) {
        const auto page = QStringLiteral("Page %1").arg(mark.page + 1);
        const auto title = mark.name.isEmpty() ? page : QStringLiteral("%1 (%2)").arg(mark.name, page);
        auto *item = new QListWidgetItem(QStringLiteral("%1: %2").arg(mark.id).arg(title), bookmarksList_);
        item->setData(Qt::UserRole, mark.id);
        if (mark.id == selected) bookmarksList_->setCurrentItem(item);
    }
    if (!bookmarksList_->currentItem() && bookmarksList_->count() > 0) bookmarksList_->setCurrentRow(0);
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

void ReaderWindow::editBookmark(int id, bool remove)
{
    if (!annotationsWritable_) return;
    auto *mark = bookmarkById(id);
    if (!mark) return;
    if (remove) {
        annotations_.bookmarks.removeIf([id](const Bookmark &bookmark) { return bookmark.id == id; });
    } else {
        bool accepted = false;
        const auto name = QInputDialog::getText(this, QStringLiteral("Rename bookmark"),
            QStringLiteral("Name"), QLineEdit::Normal, mark->name, &accepted).trimmed();
        if (!accepted || name == mark->name) return;
        mark->name = name;
    }
    updateBookmarksList();
    dirty_ = true;
    saveAnnotations();
}

void ReaderWindow::promptBookmark()
{
    if (document_.pageCount() == 0) return;
    if (!annotationsWritable_) {
        statusBar()->showMessage(QStringLiteral("The bookmark file is protected."), 4000);
        return;
    }
    annotationMenu_->hide();
    command_->hide();
    search_->input()->hide();
    bookmarkTitle_->clear();
    bookmarkTitle_->show();
    bookmarkTitle_->setFocus();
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

bool ReaderWindow::executeBookmarkCommand(const QString &name, const QString &argument)
{
    const bool create = name == "b" || name == "bookmark";
    const bool jump = name == "gb" || name == "gbookmark";
    const bool remove = name == "db" || name == "dbookmark";
    const bool rename = name == "rb" || name == "rbookmark";
    if (!create && !jump && !remove && !rename) return false;
    if (document_.pageCount() == 0) {
        commandError(QStringLiteral("Open a document to use bookmarks."));
    } else if (!jump && !annotationsWritable_) {
        commandError(QStringLiteral("The bookmark file is protected."));
    } else if (create) {
        if (!addBookmark(argument)) {
            commandError(QStringLiteral("No more bookmark numbers are available."));
            return true;
        }
        command_->hide();
        view_->setFocus();
    } else if (jump && argument.isEmpty()) {
        command_->hide();
        bookmarksDock_->show();
        bookmarksList_->setFocus();
    } else {
        const int id = argument.toInt();
        if (!bookmarkById(id)) {
            commandError(QStringLiteral("Enter an existing bookmark number."));
            return true;
        }
        command_->hide();
        if (jump) jumpToBookmark(id);
        else {
            editBookmark(id, remove);
            view_->setFocus();
        }
    }
    return true;
}

void ReaderWindow::showChapterList()
{
    if (chapters_.isEmpty()) {
        commandError(QStringLiteral("This document has no navigable chapters."));
        return;
    }
    command_->hide();
    QDialog dialog(this);
    dialog.setObjectName("chapterDialog");
    dialog.setWindowTitle(QStringLiteral("Chapters"));
    dialog.resize(520, 360);
    auto *layout = new QVBoxLayout(&dialog);
    auto *list = new QListWidget(&dialog);
    list->setObjectName("chapterList");
    int current = 0;
    int currentStart = -1;
    for (int i = 0; i < chapters_.size(); ++i) {
        const auto &chapter = chapters_[i];
        list->addItem(QStringLiteral("%1: %2 — page %3").arg(i + 1).arg(chapter.title).arg(chapter.page + 1));
        if (chapter.page <= page_ && chapter.page > currentStart) {
            current = i;
            currentStart = chapter.page;
        }
    }
    list->setCurrentRow(current);
    layout->addWidget(list);
    auto *status = new QLabel(&dialog);
    status->hide();
    layout->addWidget(status);
    connect(list, &QListWidget::currentItemChanged, status, &QWidget::hide);
    addPickerIndex(dialog, layout, list, status, QStringLiteral("chapterIndex"));
    connect(list, &QListWidget::itemActivated, &dialog, &QDialog::accept);
    list->setFocus();
    if (dialog.exec() == QDialog::Accepted && list->currentRow() >= 0)
        showPage(chapters_[list->currentRow()].page);
    else scroll_->setFocus();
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
    if (outlineByPage_.isEmpty()) {
        position_->setText(QStringLiteral("This document has no navigable sections."));
        return false;
    }
    // Match the outline indicator's tolerance for destinations rounded to pixels.
    const double top = view_->bookmarkPosition(page_).y();
    auto destination = forward ? outlineByPage_.upperBound({page_, top + 0.001})
                               : outlineByPage_.lowerBound({page_, top - 0.001});
    if (!forward && destination != outlineByPage_.cbegin()) --destination;
    else if (!forward || destination == outlineByPage_.cend()) {
        position_->setText(forward ? QStringLiteral("No next section.") : QStringLiteral("No previous section."));
        return false;
    }
    view_->goToBookmark(destination.key().first, {0, destination.key().second});
    return true;
}

void ReaderWindow::showLinks()
{
    if (document_.pageCount() == 0) { commandError(QStringLiteral("Open a document first.")); return; }
    const auto links = document_.links(page_);
    if (links.isEmpty()) { commandError(QStringLiteral("This page has no supported links.")); return; }
    command_->hide();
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
