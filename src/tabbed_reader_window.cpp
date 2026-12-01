#include "tabbed_reader_window.h"
#include "reader_window.h"
#include <QCloseEvent>
#include <QFileInfo>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTabBar>
#include <QTextBoundaryFinder>
#include <QVBoxLayout>

namespace {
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
    const auto identity = documentIdentity(path);
    for (int index = 0; index < tabCount(); ++index) {
        if (bar_->tabData(index).toString() == identity) {
            selectTab(index);
            readerAt(index)->rememberRecentFile(readerAt(index)->document_.path());
            return true;
        }
    }

    auto *reader = new ReaderWindow(readers_, this, false);
    if (!reader->loadDocument(path)) {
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
    event->accept();
}
