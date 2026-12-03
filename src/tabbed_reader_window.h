#pragma once
#include <QMainWindow>
#include <QVariantMap>
#include <QVector>

class ReaderWindow;
class QStackedWidget;
class QTabBar;

class TabbedReaderWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit TabbedReaderWindow(QWidget *parent = nullptr);
    bool openDocument(const QString &path);
protected:
    void closeEvent(QCloseEvent *event) override;
private:
    friend class ReaderWindow;
    int tabCount() const;
    int currentTab() const;
    bool isCurrent(const ReaderWindow *reader) const;
    bool openDocument(const QString &path, bool reportOpenError);
    bool hasLastSession() const;
    void restoreLastSession();
    void saveSession() const;
    ReaderWindow *readerAt(int index) const;
    void selectTab(int index);
    void closeTab(int index);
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
};
