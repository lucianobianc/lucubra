#include "reader_window.h"
#include "prompt_bar.h"
#include "reader_panels.h"
#include "reader_search.h"
#include "recent_files.h"
#include "tabbed_reader_window.h"
#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDockWidget>
#include <QDesktopServices>
#include <QFileInfo>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTreeWidget>
#include <algorithm>

ReaderWindow::ReaderWindow(QWidget *parent) : ReaderWindow(nullptr, parent, true)
{
}

ReaderWindow::ReaderWindow(TabbedReaderWindow *tabs, QWidget *parent, bool showWelcome)
    : QMainWindow(parent), tabs_(tabs), filters_(savedThemeFilters())
{
    if (tabs_) setWindowFlags(Qt::Widget);
    setWindowTitle(QStringLiteral("Lucubra — Document reader"));
    resize(1100, 800);
    view_ = new DocumentView(this);
    centralPages_ = new QStackedWidget(this);
    setCentralWidget(centralPages_);
    centralPages_->addWidget(view_);

    outline_ = new OutlinePanel(this);
    addDockWidget(Qt::LeftDockWidgetArea, outline_);
    connect(outline_, &OutlinePanel::locationActivated, this, [this](OutlineLocation location) {
        view_->goToBookmark(location.page, {0, location.top});
    });
    bookmarks_ = new BookmarksPanel(this);
    addDockWidget(Qt::RightDockWidgetArea, bookmarks_);
    connect(bookmarks_, &BookmarksPanel::bookmarkActivated, this, &ReaderWindow::jumpToBookmark);
    connect(bookmarks_, &BookmarksPanel::renameRequested, this, &ReaderWindow::promptBookmarkRename);
    connect(bookmarks_, &BookmarksPanel::removeRequested, this, &ReaderWindow::removeBookmark);

    createActions();
    createAnnotationTools();
    createKeymap();
    if (showWelcome) createWelcomePage();
    prompt_ = new PromptBar(statusBar());
    connect(prompt_, &PromptBar::finished, this, [this](QWidget *previousFocus) {
        updateStatus();
        if (tabs_ && !tabs_->isCurrent(this)) return;
        if (previousFocus && previousFocus->isVisible() && previousFocus != prompt_->input())
            previousFocus->setFocus();
        else focusReader();
    });
    search_ = new ReaderSearch(document_, view_, statusBar());
    position_ = new QLabel(QStringLiteral("Open a document with o · ? for help"), this);
    statusBar()->addPermanentWidget(position_);

    connect(view_, &DocumentView::zoomRequested, this, [this](double steps) {
        setZoom(zoom_ + steps * DocumentView::ZoomStep);
    });
    connect(view_, &DocumentView::annotationCreated, this, &ReaderWindow::addAnnotation);
    connect(view_, &DocumentView::annotationEraseRequested, this, &ReaderWindow::eraseAnnotation);
    connect(view_, &DocumentView::textBoxRequested, this, [this](Annotation box) {
        if (!annotationsWritable_) return;
        bool accepted = false;
        const QString text = QInputDialog::getMultiLineText(this, QStringLiteral("Text box"),
            QStringLiteral("Text (up to 10,000 characters):"), {}, &accepted);
        if (!accepted || text.trimmed().isEmpty()) return;
        if (text.size() > 10000) {
            QMessageBox::warning(this, QStringLiteral("Text box"), QStringLiteral("The text exceeds the 10,000 character limit."));
            return;
        }
        box.text = text;
        addAnnotation(box);
    });
    connect(view_, &DocumentView::currentPageChanged, this, [this](int page) {
        page_ = page;
        updateOutlineHighlight();
        updateStatus();
    });
    connect(view_, &DocumentView::externalLinkRequested, this, [this](const QUrl &url) {
        if (!QDesktopServices::openUrl(url))
            statusBar()->showMessage(QStringLiteral("Could not open the link."), 5000);
    });
    connect(view_, &DocumentView::renderFailed, this, [this] {
        statusBar()->showMessage(QStringLiteral("Could not render this page."), 5000);
    });
    connect(view_, &DocumentView::annotationToolsRequested, this, &ReaderWindow::showAnnotationTools);
    connect(&annotationWatcher_, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (annotationWatcher_.files().isEmpty()) refreshAnnotations();
    });
    connect(&annotationWatcher_, &QFileSystemWatcher::fileChanged, this, &ReaderWindow::refreshAnnotations);
    connect(view_->verticalScrollBar(), &QScrollBar::valueChanged, this, &ReaderWindow::updateOutlineHighlight);
    connect(view_->horizontalScrollBar(), &QScrollBar::valueChanged, this, &ReaderWindow::updateOutlineHighlight);
    // With tabs, the tabbed window passes key presses to the current tab.
    if (!tabs_) qApp->installEventFilter(this);
}

bool ReaderWindow::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::KeyPress && handleKey(object, static_cast<QKeyEvent *>(event)))
        return true;
    if (event->type() == QEvent::KeyRelease) handleKeyRelease(static_cast<QKeyEvent *>(event));
    return QMainWindow::eventFilter(object, event);
}

bool ReaderWindow::openDocument(const QString &path, bool reportOpenError)
{
    return tabs_ ? tabs_->openDocument(path, reportOpenError) : loadDocument(path, reportOpenError);
}

bool ReaderWindow::loadDocument(const QString &path, bool reportOpenError)
{
    if (!confirmUnsavedChanges()) return false;
    QString error;
    if (!document_.open(path, error)) {
        if (reportOpenError) QMessageBox::warning(this, QStringLiteral("Open document"), error);
        return false;
    }
    prompt_->finish();
    search_->stop();
    search_->input()->clear();
    dirty_ = false;
    history_.clear();
    annotationsWritable_ = annotations_.load(document_.path(), document_.fingerprint(), document_.pageCount(), error);
    // Older versions stored sidecars next to the path used to open a symlink.
    const auto alias = QFileInfo(path).absoluteFilePath();
    if (annotationsWritable_ && alias != document_.path() && !QFileInfo::exists(document_.path() + ".lucubra.json")
        && annotations_.items.isEmpty() && annotations_.bookmarks.isEmpty() && annotations_.nextBookmarkId == 1) {
        annotationsWritable_ = annotations_.load(alias, document_.fingerprint(), document_.pageCount(), error);
    }
    savedAnnotations_ = annotations_;
    const auto watched = annotationWatcher_.directories() + annotationWatcher_.files();
    if (!watched.isEmpty()) annotationWatcher_.removePaths(watched);
    annotationWatcher_.addPath(QFileInfo(document_.path()).absolutePath());
    if (QFileInfo::exists(document_.path() + ".lucubra.json"))
        annotationWatcher_.addPath(document_.path() + ".lucubra.json");
    updateBookmarksList();
    setAnnotationsWritable(annotationsWritable_);
    navigateAction_->trigger();
    if (!annotationsWritable_) QMessageBox::warning(this, QStringLiteral("Protected annotations"), error);
    chapters_ = document_.chapters();
    outline_->setOutline(document_.outline(), document_.pageCount());
    setWindowTitle(QFileInfo(path).fileName() + " — Lucubra");
    centralPages_->setCurrentWidget(view_);
    view_->setAnnotations(annotations_.items);
    view_->setDocument(&document_);
    showPage(0);
    rememberRecentFile(document_.path());
    return true;
}

void ReaderWindow::setAnnotationsWritable(bool writable)
{
    annotationsWritable_ = writable;
    for (auto *action : annotationActions_) action->setEnabled(writable);
    strokeSelector_->setEnabled(writable);
    bookmarks_->setEditable(writable);
}

ReadingState ReaderWindow::readingState() const
{
    ReadingState state;
    state.path = document_.path();
    state.page = page_;
    state.scrollPosition = {view_->horizontalScrollBar()->value(), view_->verticalScrollBar()->value()};
    state.theme = readingTheme_;
    state.zoom = zoom_;
    state.rotation = view_->rotation();
    state.twoPages = twoPageAction_->isChecked();
    state.outlineVisible = !outline_->isHidden();
    state.bookmarksVisible = !bookmarks_->isHidden();
    state.filters = filters_;
    return state;
}

void ReaderWindow::restoreReadingState(const ReadingState &state)
{
    if (state.filters) filters_ = *state.filters;
    applyTheme(state.theme);
    twoPageAction_->setChecked(state.twoPages);
    setZoom(state.zoom);
    const int rotation = state.rotation - view_->rotation();
    if (rotation != 0) view_->rotatePages(rotation);
    outline_->setVisible(state.outlineVisible && outline_->hasOutline());
    bookmarks_->setVisible(state.bookmarksVisible);
    layout()->activate();
    view_->restorePosition(qBound(0, state.page, document_.pageCount() - 1), state.scrollPosition);
}

void ReaderWindow::setRenderingEnabled(bool enabled)
{
    view_->setRenderingEnabled(enabled);
}

void ReaderWindow::refreshAnnotations()
{
    const auto path = document_.path() + ".lucubra.json";
    if (!QFileInfo(path).isFile()) return;
    if (!annotationWatcher_.files().contains(path)) annotationWatcher_.addPath(path);
    if (dirty_) return;
    AnnotationStore latest;
    QString error;
    const bool writable = latest.load(document_.path(), document_.fingerprint(), document_.pageCount(), error);
    if (!writable) statusBar()->showMessage(error);
    if (writable == annotationsWritable_ && latest.items == annotations_.items &&
        latest.bookmarks == annotations_.bookmarks && latest.nextBookmarkId == annotations_.nextBookmarkId) return;
    setAnnotationsWritable(writable);
    if (!writable) return;
    annotations_ = std::move(latest);
    savedAnnotations_ = annotations_;
    history_.clear();
    view_->setAnnotations(annotations_.items);
    updateBookmarksList();
}

void ReaderWindow::updateStatus()
{
    if (document_.pageCount() == 0) {
        position_->setText(QStringLiteral("Open a document with o · ? for help"));
        return;
    }
    QString status = QStringLiteral("Page %1 / %2 · %3%")
        .arg(page_ + 1).arg(document_.pageCount()).arg(qRound(zoom_ * 100));
    if (dirty_) status += QStringLiteral(" · unsaved annotations");
    position_->setText(status);
}

bool ReaderWindow::saveAnnotations(bool force)
{
    if (!dirty_ && !force) return true;
    if (document_.pageCount() == 0) {
        statusBar()->showMessage(QStringLiteral("Open a document before saving annotations."));
        return false;
    }
    if (!annotationsWritable_) {
        statusBar()->showMessage(QStringLiteral("Annotations cannot be saved for this document."));
        return false;
    }
    QString error;
    bool changed = false;
    const bool saved = annotations_.saveMerged(document_.path(), document_.fingerprint(),
        document_.pageCount(), savedAnnotations_, changed, error);
    if (saved && changed) {
        history_.clear();
        updateBookmarksList();
        view_->setAnnotations(annotations_.items);
    }
    if (saved) {
        savedAnnotations_ = annotations_;
        dirty_ = false;
        statusBar()->clearMessage();
    } else {
        statusBar()->showMessage(QStringLiteral("Could not save annotations. ") + error + QStringLiteral(" — Press Ctrl+S to retry."));
    }
    updateStatus();
    return saved;
}

bool ReaderWindow::confirmUnsavedChanges()
{
    saveAnnotations();
    if (!dirty_) return true;
    return QMessageBox::warning(this, QStringLiteral("Unsaved annotations"),
        QStringLiteral("Could not save annotations for %1. Discard changes?").arg(QFileInfo(document_.path()).fileName()),
        QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Discard;
}

void ReaderWindow::closeEvent(QCloseEvent *event)
{
    if (confirmUnsavedChanges()) event->accept();
    else event->ignore();
}

void ReaderWindow::addAnnotation(const Annotation &mark)
{
    if (!annotationsWritable_) return;
    history_.append({mark, int(annotations_.items.size()), true});
    annotations_.items.append(mark);
    view_->setAnnotations(annotations_.items);
    dirty_ = true;
    saveAnnotations();
}

void ReaderWindow::eraseAnnotation(int index)
{
    if (!annotationsWritable_ || index < 0 || index >= annotations_.items.size()) return;
    history_.append({annotations_.items[index], index, false});
    annotations_.items.removeAt(index);
    view_->setAnnotations(annotations_.items);
    dirty_ = true;
    saveAnnotations();
}

void ReaderWindow::undo()
{
    if (!annotationsWritable_ || history_.isEmpty()) return;
    const auto edit = history_.takeLast();
    if (edit.added) annotations_.items.removeAt(edit.index);
    else annotations_.items.insert(edit.index, edit.mark);
    view_->setAnnotations(annotations_.items);
    dirty_ = true;
    saveAnnotations();
    if (edit.mark.page != page_) showPage(edit.mark.page);
}
