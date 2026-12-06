#include "reader_panels.h"
#include "reader_popups.h"
#include <QAction>
#include <QApplication>
#include <QListWidget>
#include <QMenu>
#include <QTreeWidget>
#include <functional>
#include <iterator>

namespace {
// Destinations are rounded to pixels, so positions this close count as the same place.
constexpr double PositionTolerance = 0.001;
}

bool ReaderPanel::hasFocusWithin() const
{
    const auto *focus = QApplication::focusWidget();
    return focus && widget() && (focus == widget() || widget()->isAncestorOf(focus));
}

void ReaderPanel::showAndFocus()
{
    show();
    widget()->setFocus();
}

OutlinePanel::OutlinePanel(QWidget *parent) : ReaderPanel(QStringLiteral("Document outline"), parent)
{
    setObjectName("outlineDock");
    tree_ = new QTreeWidget(this);
    tree_->setObjectName("documentOutline");
    tree_->setHeaderHidden(true);
    tree_->setMinimumWidth(220);
    setWidget(tree_);
    hide();
    toggleViewAction()->setEnabled(false);
    const auto activate = [this](QTreeWidgetItem *item) {
        const int page = item->data(0, Qt::UserRole).toInt();
        if (page >= 0) emit locationActivated({page, item->data(0, Qt::UserRole + 1).toDouble()});
    };
    connect(tree_, &QTreeWidget::itemActivated, this, activate);
    connect(tree_, &QTreeWidget::itemClicked, this, activate);
}

void OutlinePanel::setOutline(const QVector<OutlineEntry> &outline, int pageCount)
{
    activeItem_ = nullptr;
    sections_.clear();
    tree_->clear();
    std::function<void(const QVector<OutlineEntry> &, QTreeWidgetItem *, int)> append;
    append = [&](const QVector<OutlineEntry> &entries, QTreeWidgetItem *parent, int depth) {
        for (const auto &entry : entries) {
            auto *item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree_);
            item->setText(0, entry.title);
            if (entry.page >= 0 && entry.page < pageCount) {
                item->setData(0, Qt::UserRole, entry.page);
                item->setData(0, Qt::UserRole + 1, entry.top);
                const SectionKey key(entry.page, entry.top);
                const auto previous = sections_.constFind(key);
                // A subsection is more specific when it starts at the same place as its chapter.
                if (previous == sections_.cend() || previous->depth < depth)
                    sections_.insert(key, {depth, item});
            } else {
                item->setData(0, Qt::UserRole, -1);
                item->setFlags(item->flags() & ~Qt::ItemIsSelectable);
            }
            append(entry.children, item, depth + 1);
        }
    };
    append(outline, nullptr, 0);
    hasOutline_ = tree_->topLevelItemCount() > 0;
    toggleViewAction()->setEnabled(hasOutline_);
    setVisible(hasOutline_);
    if (hasOutline_) tree_->expandToDepth(0);
}

void OutlinePanel::highlight(OutlineLocation reading)
{
    const auto next = sections_.upperBound({reading.page, reading.top + PositionTolerance});
    auto *item = next == sections_.cbegin() ? nullptr : std::prev(next)->item;
    if (activeItem_ != item) {
        if (activeItem_) {
            for (int role : {Qt::FontRole, Qt::BackgroundRole, Qt::ForegroundRole})
                activeItem_->setData(0, role, {});
        }
        activeItem_ = item;
        tree_->setCurrentItem(item, 0, QItemSelectionModel::Clear);
        if (item) {
            auto font = tree_->font();
            font.setBold(true);
            item->setFont(0, font);
            for (auto *parent = item->parent(); parent; parent = parent->parent()) parent->setExpanded(true);
            tree_->scrollToItem(item);
        }
    }
    if (item) {
        // Use explicit brushes so the reading position stays visible when the document has focus.
        const auto colors = tree_->palette();
        item->setBackground(0, colors.brush(QPalette::Active, QPalette::Highlight));
        item->setForeground(0, colors.brush(QPalette::Active, QPalette::HighlightedText));
    }
}

std::optional<OutlineLocation> OutlinePanel::nextSection(OutlineLocation reading) const
{
    const auto next = sections_.upperBound({reading.page, reading.top + PositionTolerance});
    if (next == sections_.cend()) return std::nullopt;
    return OutlineLocation{next.key().first, next.key().second};
}

std::optional<OutlineLocation> OutlinePanel::previousSection(OutlineLocation reading) const
{
    const auto current = sections_.lowerBound({reading.page, reading.top - PositionTolerance});
    if (current == sections_.cbegin()) return std::nullopt;
    const auto previous = std::prev(current);
    return OutlineLocation{previous.key().first, previous.key().second};
}

bool OutlinePanel::handleKey(const QString &key)
{
    const int arrow = ReaderPopups::navigationArrow(key);
    if (!arrow) return false;
    ReaderPopups::sendNavigationArrow(tree_, arrow);
    return true;
}

BookmarksPanel::BookmarksPanel(QWidget *parent) : ReaderPanel(QStringLiteral("Bookmarks"), parent)
{
    setObjectName("bookmarksDock");
    list_ = new QListWidget(this);
    list_->setObjectName("bookmarksList");
    list_->setAccessibleName(windowTitle());
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    setWidget(list_);
    hide();
    connect(list_, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        emit bookmarkActivated(item->data(Qt::UserRole).toInt());
    });
    connect(list_, &QListWidget::customContextMenuRequested, this, [this](const QPoint &point) {
        const auto *item = list_->itemAt(point);
        if (!item || !editable_) return;
        const int id = item->data(Qt::UserRole).toInt();
        QMenu menu(this);
        menu.setObjectName("bookmarkContextMenu");
        const auto *rename = menu.addAction(QStringLiteral("Rename…"));
        const auto *remove = menu.addAction(QStringLiteral("Delete"));
        const auto *chosen = menu.exec(list_->viewport()->mapToGlobal(point));
        if (chosen == rename) emit renameRequested(id);
        else if (chosen == remove) emit removeRequested(id);
    });
}

void BookmarksPanel::setBookmarks(const QVector<Bookmark> &bookmarks)
{
    const int selected = currentId();
    list_->clear();
    for (const auto &mark : bookmarks) {
        const auto page = QStringLiteral("Page %1").arg(mark.page + 1);
        const auto title = mark.name.isEmpty() ? page : QStringLiteral("%1 (%2)").arg(mark.name, page);
        auto *item = new QListWidgetItem(QStringLiteral("%1: %2").arg(mark.id).arg(title), list_);
        item->setData(Qt::UserRole, mark.id);
        if (mark.id == selected) list_->setCurrentItem(item);
    }
    if (!list_->currentItem() && list_->count() > 0) list_->setCurrentRow(0);
}

int BookmarksPanel::currentId() const
{
    const auto *item = list_->currentItem();
    return item ? item->data(Qt::UserRole).toInt() : -1;
}

bool BookmarksPanel::handleKey(const QString &key)
{
    if (key == "r" || key == "d") {
        const int id = currentId();
        if (id >= 0 && key == "r") emit renameRequested(id);
        else if (id >= 0) emit removeRequested(id);
        return true;
    }
    const int arrow = ReaderPopups::navigationArrow(key);
    if (!arrow) return false;
    // A list has no columns, so h and l do nothing.
    if (arrow == Qt::Key_Up || arrow == Qt::Key_Down) ReaderPopups::sendNavigationArrow(list_, arrow);
    return true;
}
