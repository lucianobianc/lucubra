#pragma once
#include <QMainWindow>
#include <QHash>
#include <QVariantMap>
#include <QVector>

class ReaderWindow;
class QStackedWidget;
class QTabBar;

class TabbedReaderWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit TabbedReaderWindow(QWidget *parent = nullptr);
    bool openDocument(const QString &path, bool reportOpenError = true);
protected:
    void closeEvent(QCloseEvent *event) override;
private:
    friend class ReaderWindow;
    int tabCount() const;
    int currentTab() const;
    bool isCurrent(const ReaderWindow *reader) const;
    int documentTab(const QString &path) const;
    int addPendingTab(const QString &path, const QVariantMap &state);
    bool hasLastSession() const;
    void restoreLastSession();
    void saveSession() const;
    ReaderWindow *readerAt(int index) const;
    bool selectTab(int index, bool reportOpenError = true);
    void closeTab(int index);
    void discardTab(int index, bool reportOpenError = true);
    void reopenClosedTab();
    QVariantMap readingState(const ReaderWindow *reader) const;
    void restoreReadingState(ReaderWindow *reader, const QVariantMap &state);
    QVector<QVariantMap> closedTabs_;
    void toggleTabBar();
    void updateTabBar();
    void updateTheme(const ReaderWindow &reader);
    void showWelcome();

    QTabBar *bar_;
    QStackedWidget *readers_;
    bool tabBarEnabled_ = true;
    QHash<const ReaderWindow *, QVariantMap> pendingTabs_;
};
