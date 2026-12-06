#include "reader_window.h"
#include "reader_search.h"
#include "tabbed_reader_window.h"
#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDockWidget>
#include <QDesktopServices>
#include <QFileInfo>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QScrollBar>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTreeWidget>
#include <algorithm>

ReaderWindow::ReaderWindow(QWidget *parent) : ReaderWindow(parent, nullptr, true)
{
}

ReaderWindow::ReaderWindow(QWidget *parent, TabbedReaderWindow *tabs, bool showWelcome)
    : QMainWindow(parent), tabs_(tabs)
{
    for (int i = 1; i < filterIntensities_.size(); ++i) {
        filterIntensities_[i] = qBound(0, QSettings().value(QStringLiteral("filterIntensity/%1").arg(i), 100).toInt(), 100);
        filterContrasts_[i] = qBound(0, QSettings().value(QStringLiteral("filterContrast/%1").arg(i), 100).toInt(), 200);
        filterSaturations_[i] = qBound(0, QSettings().value(QStringLiteral("filterSaturation/%1").arg(i), 100).toInt(), 200);
    }
    if (tabs_) setWindowFlags(Qt::Widget);
    setWindowTitle(QStringLiteral("Lucubra — Document reader"));
    resize(1100, 800);
    view_ = new DocumentView(this);
    scroll_ = view_;
    centralPages_ = new QStackedWidget(this);
    setCentralWidget(centralPages_);
    centralPages_->addWidget(view_);
    createOutlinePanel();
    createBookmarksPanel();
    createActions();
    createAnnotationTools();
    if (showWelcome) createWelcomePage();
    entry_ = new QLineEdit(this);
    entry_->setObjectName("actionInput");
    entry_->hide();
    statusBar()->addPermanentWidget(entry_, 1);
    search_ = new ReaderSearch(document_, view_, statusBar());
    bookmarkTitle_ = new QLineEdit(this);
    bookmarkTitle_->setObjectName("bookmarkTitle");
    bookmarkTitle_->setAccessibleName(QStringLiteral("Bookmark title"));
    bookmarkTitle_->setPlaceholderText(QStringLiteral("Bookmark title (optional) · Enter to save · Esc to cancel"));
    bookmarkTitle_->hide();
    statusBar()->addPermanentWidget(bookmarkTitle_, 1);
    connect(bookmarkTitle_, &QLineEdit::returnPressed, this, [this] {
        if (!annotationsWritable_) {
            statusBar()->showMessage(QStringLiteral("The bookmark file is protected."), 4000);
            return;
        }
        if (!addBookmark(bookmarkTitle_->text())) {
            statusBar()->showMessage(QStringLiteral("No more bookmark numbers are available."), 4000);
            return;
        }
        bookmarkTitle_->hide();
        bookmarkTitle_->clear();
        focusReader();
    });
    position_ = new QLabel(QStringLiteral("Open a document with o · ? for help"), this);
    statusBar()->addPermanentWidget(position_);
    connect(entry_, &QLineEdit::returnPressed, this, &ReaderWindow::submitEntry);
    connect(entry_, &QLineEdit::textChanged, this, [this] { completionPrefixEnd_ = -1; });
    connect(entry_, &QLineEdit::cursorPositionChanged, this, [this] { completionPrefixEnd_ = -1; });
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
        highlightOutlinePage(page);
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
    connect(view_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { highlightOutlinePage(page_); });
    connect(view_->horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] { highlightOutlinePage(page_); });
    qApp->installEventFilter(this);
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
    bookmarkTitle_->hide();
    bookmarkTitle_->clear();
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
    for (auto *action : annotationActions_) action->setEnabled(annotationsWritable_);
    strokeSelector_->setEnabled(annotationsWritable_);
    navigateAction_->trigger();
    if (!annotationsWritable_) QMessageBox::warning(this, QStringLiteral("Protected annotations"), error);
    chapters_ = document_.chapters();
    populateOutline();
    setWindowTitle(QFileInfo(path).fileName() + " — Lucubra");
    centralPages_->setCurrentWidget(view_);
    view_->setAnnotations(annotations_.items);
    view_->setDocument(&document_);
    showPage(0);
    rememberRecentFile(document_.path());
    return true;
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
    annotationsWritable_ = writable;
    for (auto *action : annotationActions_) action->setEnabled(writable);
    strokeSelector_->setEnabled(writable);
    if (!writable) return;
    annotations_ = std::move(latest);
    savedAnnotations_ = annotations_;
    history_.clear();
    view_->setAnnotations(annotations_.items);
    updateBookmarksList();
}

void ReaderWindow::showPage(int page, bool bottom)
{
    view_->goToPage(page, bottom);
}

void ReaderWindow::scrollVertical(int amount)
{
    auto *bar = scroll_->verticalScrollBar();
    bar->setValue(bar->value() + amount);
}

void ReaderWindow::setZoom(double zoom)
{
    zoom_ = std::clamp(zoom, DocumentView::MinimumZoom, DocumentView::MaximumZoom);
    view_->setZoom(zoom_);
    updateStatus();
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
