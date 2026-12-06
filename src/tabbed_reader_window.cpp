#include "tabbed_reader_window.h"
#include "reader_window.h"
#include "recent_files.h"
#include <QApplication>
#include <QCloseEvent>
#include <QAction>
#include <QDockWidget>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLayout>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabBar>
#include <QTextBoundaryFinder>
#include <QVBoxLayout>

namespace {
constexpr auto SessionKey = "lastSession";
QString documentIdentity(const QString &path)
{
    const QFileInfo file(path);
    const QString canonical = file.canonicalFilePath();
    return canonical.isEmpty() ? file.absoluteFilePath() : canonical;
}

QString shortTitle(const QString &title)
{
    QTextBoundaryFinder characters(QTextBoundaryFinder::Grapheme, title);
    qsizetype prefix = 0;
    for (int i = 0; i < 25; ++i) {
        if (characters.toNextBoundary() < 0) return title;
        if (i == 23) prefix = characters.position();
    }
    return characters.toNextBoundary() < 0 ? title : title.left(prefix) + QChar(0x2026);
}
}

TabbedReaderWindow::TabbedReaderWindow(QWidget *parent) : QMainWindow(parent)
{
    resize(1100, 800);
    auto *body = new QWidget(this);
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    bar_ = new QTabBar(body);
    bar_->setObjectName("documentTabs");
    bar_->setAccessibleName(QStringLiteral("Open documents"));
    bar_->setExpanding(false);
    bar_->setUsesScrollButtons(true);
    bar_->setElideMode(Qt::ElideNone);
    bar_->setTabsClosable(true);
    layout->addWidget(bar_);
    readers_ = new QStackedWidget(body);
    readers_->setObjectName("documentReaders");
    layout->addWidget(readers_, 1);
    setCentralWidget(body);
    connect(bar_, &QTabBar::currentChanged, this, [this](int index) { selectTab(index); });
    connect(bar_, &QTabBar::tabCloseRequested, this, &TabbedReaderWindow::closeTab);
    showWelcome();
    updateTabBar();
    qApp->installEventFilter(this);
}

// One filter for the whole application passes keys to the current reader.
bool TabbedReaderWindow::eventFilter(QObject *object, QEvent *event)
{
    auto *reader = currentReader();
    if (reader && event->type() == QEvent::KeyPress && reader->handleKey(object, static_cast<QKeyEvent *>(event)))
        return true;
    if (reader && event->type() == QEvent::KeyRelease) reader->handleKeyRelease(static_cast<QKeyEvent *>(event));
    return QMainWindow::eventFilter(object, event);
}

int TabbedReaderWindow::tabCount() const { return bar_->count(); }
int TabbedReaderWindow::currentTab() const { return bar_->currentIndex(); }
bool TabbedReaderWindow::isCurrent(const ReaderWindow *reader) const { return readers_->currentWidget() == reader; }

// The start screen is the first widget, so tab index n is widget n + 1.
ReaderWindow *TabbedReaderWindow::readerAt(int index) const
{
    return static_cast<ReaderWindow *>(readers_->widget(index + 1));
}

ReaderWindow *TabbedReaderWindow::currentReader() const
{
    return static_cast<ReaderWindow *>(readers_->currentWidget());
}

bool TabbedReaderWindow::openDocument(const QString &path, bool reportOpenError)
{
    const int index = addPendingTab(path, std::nullopt);
    const bool alreadyLoaded = !pendingTabs_.contains(readerAt(index));
    if (!selectTab(index, reportOpenError)) return false;
    if (alreadyLoaded) rememberRecentFile(currentReader()->documentPath());
    return true;
}

int TabbedReaderWindow::documentTab(const QString &path) const
{
    const auto identity = documentIdentity(path);
    for (int index = 0; index < tabCount(); ++index)
        if (bar_->tabData(index).toString() == identity) return index;
    return -1;
}

int TabbedReaderWindow::addPendingTab(const QString &path, std::optional<ReadingState> state)
{
    const int existing = documentTab(path);
    if (existing >= 0) return existing;
    const auto identity = documentIdentity(path);
    auto *reader = new ReaderWindow(*this, readers_, false);
    reader->setRenderingEnabled(false);
    readers_->addWidget(reader);
    pendingTabs_.insert(reader, {path, std::move(state)});
    const QSignalBlocker blocker(bar_);
    const int index = bar_->addTab(QString{});
    bar_->setTabData(index, identity);
    bar_->setTabToolTip(index, QFileInfo(path).fileName());
    updateTabBar();
    return index;
}

bool TabbedReaderWindow::hasLastSession() const
{
    return !QSettings().value(SessionKey).toMap().value("tabs").toList().isEmpty();
}

void TabbedReaderWindow::restoreLastSession()
{
    const auto session = QSettings().value(SessionKey).toMap();
    const auto savedTabs = session.value("tabs").toList();
    if (tabCount() == 0) tabBarEnabled_ = session.value("tabBarEnabled", true).toBool();
    const int savedActive = session.value("activeTab", 0).toInt();
    int firstRestored = -1;
    int active = -1;
    int failed = 0;
    for (qsizetype i = 0; i < savedTabs.size(); ++i) {
        const auto tab = ReadingState::fromVariant(savedTabs[i].toMap());
        if (tab.path.isEmpty() || (documentTab(tab.path) < 0 && !QFileInfo(tab.path).isFile())) {
            ++failed;
            continue;
        }
        const int index = addPendingTab(tab.path, tab);
        if (firstRestored < 0) firstRestored = index;
        if (i == savedActive) active = index;
    }
    if (firstRestored >= 0 && !selectTab(active >= 0 ? active : firstRestored, false)) ++failed;
    auto *reader = currentReader();
    if (failed > 0)
        reader->statusBar()->showMessage(QStringLiteral("Could not reopen %1 document(s) from the last session.").arg(failed), 6000);
    else if (savedTabs.isEmpty())
        reader->statusBar()->showMessage(QStringLiteral("No saved session."), 4000);
    reader->focusReader();
}

void TabbedReaderWindow::saveSession() const
{
    if (tabCount() == 0) return;
    QVariantList savedTabs;
    for (int index = 0; index < tabCount(); ++index)
        savedTabs.append(readingState(readerAt(index)).toVariant());
    QSettings().setValue(SessionKey, QVariantMap{
        {"tabs", savedTabs}, {"activeTab", currentTab()}, {"tabBarEnabled", tabBarEnabled_}
    });
}

ReadingState TabbedReaderWindow::readingState(const ReaderWindow *reader) const
{
    const auto pending = pendingTabs_.constFind(reader);
    if (pending == pendingTabs_.cend()) return reader->readingState();
    if (pending->state) return *pending->state;
    ReadingState state;
    state.path = pending->path;
    return state;
}

void TabbedReaderWindow::reopenClosedTab()
{
    if (closedTabs_.isEmpty()) return;
    const auto state = closedTabs_.last();
    const int index = addPendingTab(state.path, state);
    const bool alreadyLoaded = !pendingTabs_.contains(readerAt(index));
    if (selectTab(index)) {
        if (alreadyLoaded) rememberRecentFile(currentReader()->documentPath());
        closedTabs_.removeLast();
    }
}

bool TabbedReaderWindow::selectTab(int index, bool reportOpenError)
{
    if (index < 0 || index >= tabCount()) return false;
    auto *reader = readerAt(index);
    const auto pending = pendingTabs_.constFind(reader);
    const bool isPending = pending != pendingTabs_.cend();
    const auto state = isPending ? pending->state : std::nullopt;
    if (isPending && !reader->loadDocument(pending->path, reportOpenError)) {
        discardTab(index, reportOpenError);
        return false;
    }
    const QSignalBlocker blocker(bar_);
    bar_->setCurrentIndex(index);
    readers_->setCurrentWidget(reader);
    layout()->activate();
    centralWidget()->layout()->activate();
    if (state) reader->restoreReadingState(*state);
    pendingTabs_.remove(reader);
    updateTheme(*reader);
    reader->updateToolIcons(reader->palette().color(QPalette::WindowText));
    setWindowTitle(reader->windowTitle());
    reader->focusReader();
    reader->setRenderingEnabled(true);
    return true;
}

void TabbedReaderWindow::closeTab(int index)
{
    if (index < 0 || index >= tabCount()) return;
    auto *reader = readerAt(index);
    if (!reader->confirmUnsavedChanges()) return;
    closedTabs_.append(readingState(reader));
    discardTab(index);
}

void TabbedReaderWindow::discardTab(int index, bool reportOpenError)
{
    auto *reader = readerAt(index);
    pendingTabs_.remove(reader);
    const int current = currentTab();
    {
        const QSignalBlocker blocker(bar_);
        bar_->removeTab(index);
    }
    readers_->removeWidget(reader);
    reader->deleteLater();
    if (tabCount() == 0) {
        showWelcome();
    } else {
        const int next = index < current ? current - 1 : current;
        selectTab(qMin(next, tabCount() - 1), reportOpenError);
    }
    updateTabBar();
}

void TabbedReaderWindow::showWelcome()
{
    if (auto *old = readers_->widget(0)) {
        readers_->removeWidget(old);
        old->deleteLater();
    }
    auto *welcome = new ReaderWindow(*this, readers_, true);
    readers_->insertWidget(0, welcome);
    readers_->setCurrentWidget(welcome);
    setPalette(QPalette{});
    welcome->updateToolIcons(welcome->palette().color(QPalette::WindowText));
    setWindowTitle(welcome->windowTitle());
    welcome->focusReader();
}

void TabbedReaderWindow::updateTheme(const ReaderWindow &reader)
{
    if (isCurrent(&reader)) setPalette(reader.themePalette());
}

void TabbedReaderWindow::toggleTabBar()
{
    if (tabCount() < 2) return;
    tabBarEnabled_ = !tabBarEnabled_;
    updateTabBar();
}

void TabbedReaderWindow::updateTabBar()
{
    for (int index = 0; index < tabCount(); ++index) {
        auto title = shortTitle(bar_->tabToolTip(index));
        title.replace('&', "&&");
        bar_->setTabText(index, QStringLiteral("%1: %2").arg(index + 1).arg(title));
    }
    bar_->setVisible(tabBarEnabled_ && tabCount() > 1);
}

void TabbedReaderWindow::closeEvent(QCloseEvent *event)
{
    for (int index = 0; index < tabCount(); ++index) {
        if (!readerAt(index)->confirmUnsavedChanges()) {
            event->ignore();
            selectTab(index);
            return;
        }
    }
    saveSession();
    event->accept();
}
