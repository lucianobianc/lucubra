#pragma once
#include "annotations.h"
#include "document.h"
#include <QDockWidget>
#include <QMap>
#include <optional>

class QListWidget;
class QTreeWidget;
class QTreeWidgetItem;

// A side panel whose list can take keyboard focus.
class ReaderPanel : public QDockWidget {
    Q_OBJECT
public:
    using QDockWidget::QDockWidget;
    bool hasFocusWithin() const;
    void showAndFocus();
    // Handles a key while the panel has focus. Returns false to let the reader handle it.
    virtual bool handleKey(const QString &key) = 0;
};

// A place in the document: a page and a position from the top, as a fraction of the page.
struct OutlineLocation {
    int page;
    double top;
};

// The document outline, which also marks the section being read.
class OutlinePanel : public ReaderPanel {
    Q_OBJECT
public:
    explicit OutlinePanel(QWidget *parent);
    void setOutline(const QVector<OutlineEntry> &outline, int pageCount);
    bool hasOutline() const { return hasOutline_; }
    bool hasSections() const { return !sections_.isEmpty(); }
    void highlight(OutlineLocation reading);
    std::optional<OutlineLocation> nextSection(OutlineLocation reading) const;
    std::optional<OutlineLocation> previousSection(OutlineLocation reading) const;
    bool handleKey(const QString &key) override;
signals:
    void locationActivated(OutlineLocation location);
private:
    using SectionKey = QPair<int, double>; // Page and top, ordered by position in the document.
    struct Section {
        int depth;
        QTreeWidgetItem *item;
    };
    QTreeWidget *tree_;
    QTreeWidgetItem *activeItem_ = nullptr;
    QMap<SectionKey, Section> sections_;
    bool hasOutline_ = false;
};

// The numbered bookmark list. Editing is requested through signals.
class BookmarksPanel : public ReaderPanel {
    Q_OBJECT
public:
    explicit BookmarksPanel(QWidget *parent);
    void setBookmarks(const QVector<Bookmark> &bookmarks);
    void setEditable(bool editable) { editable_ = editable; }
    bool handleKey(const QString &key) override;
signals:
    void bookmarkActivated(int id);
    void renameRequested(int id);
    void removeRequested(int id);
private:
    int currentId() const;
    QListWidget *list_;
    bool editable_ = true;
};
