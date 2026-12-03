#pragma once
#include "annotations.h"
#include "document.h"
#include "document_view.h"
#include "icons.h"
#include <QElapsedTimer>
#include <QMainWindow>
#include <QMap>
#include <QTimer>
#include <QFileSystemWatcher>

class QCloseEvent;
class QDockWidget;
class QLabel;
class QLineEdit;
class QListWidget;
class QScrollArea;
class QStackedWidget;
class QMenu;
class QComboBox;
class QTreeWidget;
class QTreeWidgetItem;
class TabbedReaderWindow;

class ReaderWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit ReaderWindow(QWidget *parent = nullptr);
    bool openDocument(const QString &path);
    int currentPage() const { return page_; } // Zero-based internally; one-based in the UI.
protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
private:
    friend class TabbedReaderWindow;
    ReaderWindow(QWidget *parent, TabbedReaderWindow *tabs, bool showWelcome);
    bool loadDocument(const QString &path, bool reportOpenError = true);
    void focusReader();
    void createActions();
    void createAnnotationTools();
    void createWelcomePage();
    void showAnnotationTools(QPoint globalPosition);
    void applyTheme(int index);
    QPalette themePalette() const;
    void updateToolIcons(QColor foreground);
    void openFilePicker();
    void showRecentFiles();
    void populateRecentList(QListWidget *list, const QStringList &paths);
    void rememberRecentFile(const QString &path);
    void showPage(int page, bool bottom = false);
    void scrollVertical(int amount);
    void setZoom(double zoom);
    void populateOutline();
    void highlightOutlinePage(int page);
    void createBookmarksPanel();
    void updateBookmarksList();
    void togglePanel(QDockWidget *panel);
    void jumpToBookmark(int id);
    void editBookmark(int id, bool remove);
    bool addBookmark(const QString &name);
    void promptBookmark();
    Bookmark *bookmarkById(int id);
    bool executeBookmarkCommand(const QString &name, const QString &argument);
    void updateStatus();
    bool saveAnnotations(bool force = false);
    bool confirmUnsavedChanges();
    void undo();
    void addAnnotation(const Annotation &mark);
    void eraseAnnotation(int index);
    void executeCommand();
    void completeCommand();
    void completeOpenPath(const QString &text, qsizetype start);
    void showChapterList();
    bool moveChapter(bool forward);
    void commandError(const QString &message);
    void beginFind();
    void submitFind();
    void scanFindPage();
    void moveFindMatch(int direction);
    void showFindMatch();
    void stopFind();
    Document document_;
    TabbedReaderWindow *tabs_ = nullptr;
    AnnotationStore annotations_;
    AnnotationStore savedAnnotations_;
    QFileSystemWatcher annotationWatcher_;
    void refreshAnnotations();
    QVector<Chapter> chapters_;
    DocumentView *view_;
    QScrollArea *scroll_;
    QStackedWidget *centralPages_;
    QListWidget *welcomeRecentList_ = nullptr;
    QDockWidget *outlineDock_;
    QTreeWidget *outlineTree_;
    QDockWidget *bookmarksDock_;
    QListWidget *bookmarksList_;
    QTreeWidgetItem *activeOutlineItem_ = nullptr;
    QMap<QPair<int, double>, QPair<int, QTreeWidgetItem *>> outlineByPage_;
    QMenu *annotationMenu_;
    QComboBox *themeSelector_;
    QComboBox *strokeSelector_;
    QVector<QAction *> annotationActions_;
    QVector<QPair<QAction *, ReaderIcon>> iconActions_;
    QColor toolIconForeground_;
    QColor annotationColor_ = QColor("#e5b93f");
    int readingTheme_ = 0;
    QLineEdit *command_;
    qsizetype completionPrefixEnd_ = -1;
    QLabel *position_;
    QLineEdit *findInput_;
    QLabel *findStatus_;
    QTimer findTimer_;
    struct FindMatch {
        int page;
        QRectF bounds;
    };
    QVector<FindMatch> findMatches_;
    qsizetype findMatch_ = -1;
    int nextFindPage_ = 0;
    int findStartPage_ = 0;
    bool findMode_ = false;
    QAction *navigateAction_;
    QAction *recentsAction_;
    QAction *twoPageAction_;
    QAction *helpAction_;
    int page_ = 0;
    double zoom_ = 1.0;
    bool annotationsWritable_ = true;
    bool dirty_ = false;
    QElapsedTimer pendingG_;
    bool pendingQuote_ = false;
    struct AnnotationEdit {
        Annotation mark;
        int index;
        bool added;
    };
    QVector<AnnotationEdit> history_;
};
