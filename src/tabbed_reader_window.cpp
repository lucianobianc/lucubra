#include "tabbed_reader_window.h"
#include "reader_window.h"
#include <QCloseEvent>
#include <QAction>
#include <QDockWidget>
#include <QFileInfo>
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
    bar_->setAccessibleName(QStringLiteral("Open PDFs"));
    bar_->setExpanding(false);
    bar_->setUsesScrollButtons(true);
    bar_->setElideMode(Qt::ElideNone);
    bar_->setTabsClosable(true);
    layout->addWidget(bar_);
    readers_ = new QStackedWidget(body);
    readers_->setObjectName("documentReaders");
    layout->addWidget(readers_, 1);
    setCentralWidget(body);
    connect(bar_, &QTabBar::currentChanged, this, &TabbedReaderWindow::selectTab);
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

bool TabbedReaderWindow::openDocument(const QString &path)
{
    return openDocument(path, true);
}

bool TabbedReaderWindow::openDocument(const QString &path, bool reportOpenError)
{
    const auto identity = documentIdentity(path);
    for (int index = 0; index < tabCount(); ++index) {
        if (bar_->tabData(index).toString() == identity) {
            selectTab(index);
            readerAt(index)->rememberRecentFile(readerAt(index)->document_.path());
            return true;
        }
    }

    auto *reader = new ReaderWindow(readers_, this, false);
    if (!reader->loadDocument(path, reportOpenError)) {
        reader->deleteLater();
        return false;
    }
    readers_->addWidget(reader);
    const int index = bar_->addTab(QString{});
    bar_->setTabData(index, identity);
    bar_->setTabToolTip(index, QFileInfo(reader->document_.path()).fileName());
    updateTabBar();
    selectTab(index);
    return true;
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
        const int oldCount = tabCount();
        const auto path = tab.value("path").toString();
        if (path.isEmpty() || !openDocument(path, false)) {
            ++failed;
            continue;
        }
        const int index = currentTab();
        if (firstRestored < 0) firstRestored = index;
        if (i == savedActive) active = index;
        if (tabCount() == oldCount) continue;

        restoreReadingState(readerAt(index), tab);
    }
    selectTab(active >= 0 ? active : firstRestored);
    auto *reader = static_cast<ReaderWindow *>(readers_->currentWidget());
    if (failed > 0)
        reader->statusBar()->showMessage(QStringLiteral("Could not reopen %1 PDF(s) from the last session.").arg(failed), 6000);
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
    const auto *view = reader->view_;
    return {
        {"path", reader->document_.path()}, {"page", reader->currentPage()},
        {"scrollPosition", QPoint(view->horizontalScrollBar()->value(), view->verticalScrollBar()->value())},
        {"theme", reader->readingTheme_}, {"zoom", reader->zoom_}, {"rotation", view->rotation()},
        {"twoPages", reader->twoPageAction_->isChecked()}, {"outlineVisible", !reader->outlineDock_->isHidden()},
        {"bookmarksVisible", !reader->bookmarksDock_->isHidden()}
    };
}

void TabbedReaderWindow::restoreReadingState(ReaderWindow *reader, const QVariantMap &tab)
{
    reader->applyTheme(tab.value("theme", 0).toInt());
    reader->twoPageAction_->setChecked(tab.value("twoPages", false).toBool());
    reader->setZoom(tab.value("zoom", 1.0).toDouble());
    const int rotation = tab.value("rotation", 0).toInt();
    if (rotation != 0) reader->view_->rotatePages(rotation);
    reader->outlineDock_->setVisible(tab.value("outlineVisible", true).toBool() &&
        reader->outlineDock_->toggleViewAction()->isEnabled());
    const int page = qBound(0, tab.value("page", 0).toInt(), reader->document_.pageCount() - 1);
    reader->bookmarksDock_->setVisible(tab.value("bookmarksVisible", false).toBool());
    reader->view_->restorePosition(page, tab.value("scrollPosition").toPoint());
}

void TabbedReaderWindow::reopenClosedTab()
{
    if (closedTabs_.isEmpty()) return;
    const auto state = closedTabs_.last();
    const int oldCount = tabCount();
    if (!openDocument(state.value("path").toString())) return;
    closedTabs_.removeLast();
    if (tabCount() > oldCount) restoreReadingState(readerAt(currentTab()), state);
}

void TabbedReaderWindow::selectTab(int index)
{
    if (index < 0 || index >= tabCount()) return;
    const QSignalBlocker blocker(bar_);
    bar_->setCurrentIndex(index);
    auto *reader = readerAt(index);
    readers_->setCurrentWidget(reader);
    updateTheme(*reader);
    reader->updateToolIcons(reader->palette().color(QPalette::WindowText));
    setWindowTitle(reader->windowTitle());
    reader->focusReader();
}

void TabbedReaderWindow::closeTab(int index)
{
    if (index < 0 || index >= tabCount()) return;
    auto *reader = readerAt(index);
    if (!reader->confirmUnsavedChanges()) return;
    closedTabs_.append(readingState(reader));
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
        selectTab(qMin(next, tabCount() - 1));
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
