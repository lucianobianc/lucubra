#pragma once
#include "reading_state.h"
#include <QHash>
#include <QMainWindow>
#include <QVector>
#include <optional>

class ReaderWindow;
class QStackedWidget;
class QTabBar;

// The main window: a tab bar over one ReaderWindow per open document, or the start screen.
class TabbedReaderWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit TabbedReaderWindow(QWidget *parent = nullptr);
    bool openDocument(const QString &path, bool reportOpenError = true);
    int tabCount() const;
    int currentTab() const;
    bool isCurrent(const ReaderWindow *reader) const;
    bool selectTab(int index, bool reportOpenError = true);
    void closeTab(int index);
    void reopenClosedTab();
    void toggleTabBar();
    bool hasLastSession() const;
    void restoreLastSession();
    // Shows the reader's theme around the tab bar when the reader is current.
    void updateTheme(const ReaderWindow &reader);

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    // A tab whose document loads when the tab is first selected.
    struct PendingTab {
        QString path;
        std::optional<ReadingState> state; // Restored after loading, when known.
    };
    ReaderWindow *readerAt(int index) const;
    ReaderWindow *currentReader() const;
    int documentTab(const QString &path) const;
    int addPendingTab(const QString &path, std::optional<ReadingState> state);
    void discardTab(int index, bool reportOpenError = true);
    ReadingState readingState(const ReaderWindow *reader) const;
    void saveSession() const;
    void updateTabBar();
    void showWelcome();

    QTabBar *bar_;
    QStackedWidget *readers_;
    bool tabBarEnabled_ = true;
    QHash<const ReaderWindow *, PendingTab> pendingTabs_;
    QVector<ReadingState> closedTabs_;
};
