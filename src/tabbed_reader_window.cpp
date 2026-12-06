#include "tabbed_reader_window.h"
#include "reader_window.h"
#include <QCloseEvent>
#include <QAction>
#include <QDockWidget>
#include <QFileInfo>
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
}

int TabbedReaderWindow::tabCount() const { return bar_->count(); }
int TabbedReaderWindow::currentTab() const { return bar_->currentIndex(); }
bool TabbedReaderWindow::isCurrent(const ReaderWindow *reader) const { return readers_->currentWidget() == reader; }

ReaderWindow *TabbedReaderWindow::readerAt(int index) const
{
    return static_cast<ReaderWindow *>(readers_->widget(index + 1));
}

bool TabbedReaderWindow::openDocument(const QString &path, bool reportOpenError)
{
    const int index = addPendingTab(path, {});
    const bool alreadyLoaded = !pendingTabs_.contains(readerAt(index));
    if (!selectTab(index, reportOpenError)) return false;
    if (alreadyLoaded) readerAt(currentTab())->rememberRecentFile(readerAt(currentTab())->document_.path());
    return true;
}

int TabbedReaderWindow::documentTab(const QString &path) const
{
    const auto identity = documentIdentity(path);
    for (int index = 0; index < tabCount(); ++index)
        if (bar_->tabData(index).toString() == identity) return index;
    return -1;
}

int TabbedReaderWindow::addPendingTab(const QString &path, const QVariantMap &state)
{
    const int existing = documentTab(path);
    if (existing >= 0) return existing;
    const auto identity = documentIdentity(path);
    auto *reader = new ReaderWindow(readers_, this, false);
    reader->view_->setRenderingEnabled(false);
    readers_->addWidget(reader);
    auto initialState = state;
    initialState.insert("path", path);
    pendingTabs_.insert(reader, initialState);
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
        const auto tab = savedTabs[i].toMap();
        const auto path = tab.value("path").toString();
        if (path.isEmpty() || (documentTab(path) < 0 && !QFileInfo(path).isFile())) {
            ++failed;
            continue;
        }
        const int index = addPendingTab(path, tab);
        if (firstRestored < 0) firstRestored = index;
        if (i == savedActive) active = index;
    }
    if (firstRestored >= 0 && !selectTab(active >= 0 ? active : firstRestored, false)) ++failed;
    auto *reader = static_cast<ReaderWindow *>(readers_->currentWidget());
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
    for (int index = 0; index < tabCount(); ++index) {
        const auto *reader = readerAt(index);
        savedTabs.append(readingState(reader));
    }
    QSettings().setValue(SessionKey, QVariantMap{
        {"tabs", savedTabs}, {"activeTab", currentTab()}, {"tabBarEnabled", tabBarEnabled_}
    });
}

QVariantMap TabbedReaderWindow::readingState(const ReaderWindow *reader) const
{
    const auto pending = pendingTabs_.constFind(reader);
    if (pending != pendingTabs_.cend()) return pending.value();
    const auto *view = reader->view_;
    QVariantList intensities, contrasts, saturations;
    for (int value : reader->filterIntensities_) intensities.append(value);
    for (int value : reader->filterContrasts_) contrasts.append(value);
    for (int value : reader->filterSaturations_) saturations.append(value);
    return {
        {"filterIntensities", intensities}, {"filterContrasts", contrasts}, {"filterSaturations", saturations},
        {"path", reader->document_.path()}, {"page", reader->currentPage()},
        {"scrollPosition", QPoint(view->horizontalScrollBar()->value(), view->verticalScrollBar()->value())},
        {"theme", reader->readingTheme_}, {"zoom", reader->zoom_}, {"rotation", view->rotation()},
        {"twoPages", reader->twoPageAction_->isChecked()}, {"outlineVisible", !reader->outlineDock_->isHidden()},
        {"bookmarksVisible", !reader->bookmarksDock_->isHidden()}
    };
}

void TabbedReaderWindow::restoreReadingState(ReaderWindow *reader, const QVariantMap &tab)
{
    const auto restoreFilter = [&tab](const QString &key, QVector<int> &values, int maximum) {
        const auto saved = tab.value(key).toList();
        for (int i = 1; i < saved.size() && i < values.size(); ++i)
            values[i] = qBound(0, saved[i].toInt(), maximum);
    };
    restoreFilter(QStringLiteral("filterIntensities"), reader->filterIntensities_, 100);
    restoreFilter(QStringLiteral("filterContrasts"), reader->filterContrasts_, 200);
    restoreFilter(QStringLiteral("filterSaturations"), reader->filterSaturations_, 200);
    reader->applyTheme(tab.value("theme", 0).toInt());
    reader->twoPageAction_->setChecked(tab.value("twoPages", false).toBool());
    reader->setZoom(tab.value("zoom", 1.0).toDouble());
    const int rotation = tab.value("rotation", 0).toInt() - reader->view_->rotation();
    if (rotation != 0) reader->view_->rotatePages(rotation);
    reader->outlineDock_->setVisible(tab.value("outlineVisible", true).toBool() &&
        reader->outlineDock_->toggleViewAction()->isEnabled());
    const int page = qBound(0, tab.value("page", 0).toInt(), reader->document_.pageCount() - 1);
    reader->bookmarksDock_->setVisible(tab.value("bookmarksVisible", false).toBool());
    reader->layout()->activate();
    reader->view_->restorePosition(page, tab.value("scrollPosition").toPoint());
}

void TabbedReaderWindow::reopenClosedTab()
{
    if (closedTabs_.isEmpty()) return;
    const auto state = closedTabs_.last();
    const int index = addPendingTab(state.value("path").toString(), state);
    const bool alreadyLoaded = !pendingTabs_.contains(readerAt(index));
    if (selectTab(index)) {
        if (alreadyLoaded) readerAt(currentTab())->rememberRecentFile(readerAt(currentTab())->document_.path());
        closedTabs_.removeLast();
    }
}

bool TabbedReaderWindow::selectTab(int index, bool reportOpenError)
{
    if (index < 0 || index >= tabCount()) return false;
    auto *reader = readerAt(index);
    const auto pending = pendingTabs_.value(reader);
    if (!pending.isEmpty() && !reader->loadDocument(pending.value("path").toString(), reportOpenError)) {
        discardTab(index, reportOpenError);
        return false;
    }
    const QSignalBlocker blocker(bar_);
    bar_->setCurrentIndex(index);
    readers_->setCurrentWidget(reader);
    layout()->activate();
    centralWidget()->layout()->activate();
    if (pending.contains("page")) restoreReadingState(reader, pending);
    pendingTabs_.remove(reader);
    updateTheme(*reader);
    reader->updateToolIcons(reader->palette().color(QPalette::WindowText));
    setWindowTitle(reader->windowTitle());
    reader->focusReader();
    reader->view_->setRenderingEnabled(true);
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
    auto *welcome = new ReaderWindow(readers_, this, true);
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
