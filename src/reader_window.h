#pragma once
#include "annotations.h"
#include "document.h"
#include "document_view.h"
#include "icons.h"
#include "keymap.h"
#include "reading_state.h"
#include <QFileSystemWatcher>
#include <QMainWindow>

class BookmarksPanel;
class LinkHints;
class OutlinePanel;
class PromptBar;
class QComboBox;
class QKeyEvent;
class QLabel;
class QListWidget;
class QMenu;
class QStackedWidget;
class ReaderPanel;
class ReaderSearch;
class TabbedReaderWindow;

// Reads one document: the page view, its panels, the bottom bar and keyboard commands.
// A TabbedReaderWindow holds one per tab, plus one for the start screen.
class ReaderWindow : public QMainWindow {
    Q_OBJECT
public:
    // A tab of the given window, or its start screen when showWelcome is true.
    ReaderWindow(TabbedReaderWindow &tabs, QWidget *parent, bool showWelcome);

    // Opens the document in a tab, reusing the tab that already shows it.
    bool openDocument(const QString &path, bool reportOpenError = true);
    // Opens the document in this tab.
    bool loadDocument(const QString &path, bool reportOpenError = true);
    QString documentPath() const { return document_.path(); }
    int readingTheme() const { return readingTheme_; }
    int currentPage() const { return page_; } // Zero-based internally; one-based in the UI.

    ReadingState readingState() const;
    void restoreReadingState(const ReadingState &state);
    void setRenderingEnabled(bool enabled);
    bool confirmUnsavedChanges();
    void focusReader();
    QPalette themePalette() const;
    void updateToolIcons(QColor foreground);

    // Handles a key press anywhere in the application while this tab is current.
    // Returns true when consumed.
    bool handleKey(QObject *receiver, QKeyEvent *key);
    // Ends scrolling started by a held key.
    void handleKeyRelease(QKeyEvent *key);

private:
    // Keyboard: the keymap table in reader_commands.cpp, routing in reader_input.cpp
    void createKeymap();
    void selectTabNumber(int number);
    void movePages(int rows);
    void setMark(QChar letter);
    void jumpToMark(QChar letter);
    void showLinkHints();
    bool handlePopupKey(QWidget *popup, const QString &key, bool escape, bool editing, bool autoRepeat);
    bool handleDialogKey(QWidget *dialog, const QString &key, bool escape, bool editing);
    bool handleEscape();
    ReaderPanel *focusedPanel() const;
    void cancelKeySequence();

    // Prompts in the bottom bar (reader_prompts.cpp)
    void beginPrompt(const QString &hint, const QString &text,
        std::function<void(const QString &)> accept,
        std::function<QStringList(const QString &)> complete = {});
    bool requireDocument();
    void promptOpen();
    void promptNumber(const QString &hint, int minimum, int maximum, const QString &kind,
        std::function<void(int)> accept, const QString &text = {});
    void promptTheme();
    void promptBookmark();
    void promptBookmarkRename(int id);
    void showError(const QString &message);
    void beginFind();

    // Start screen and dialogs (reader_files.cpp, reader_help.cpp)
    void createWelcomePage();
    void showRecentFiles();
    void populateRecentList(QListWidget *list, const QStringList &paths);
    void showHelp();

    // Annotation tools and appearance (reader_tools.cpp)
    void createActions();
    void createAnnotationTools();
    void showAnnotationTools(QPoint globalPosition);
    void applyTheme(int index);

    // Navigation, panels and bookmarks (reader_navigation.cpp)
    void showPage(int page, bool bottom = false);
    void setZoom(double zoom);
    bool moveChapter(bool forward);
    bool moveSection(bool forward);
    void updateOutlineHighlight();
    void togglePanel(ReaderPanel *panel);
    void jumpToBookmark(int id);
    void updateBookmarksList();
    void removeBookmark(int id);
    bool addBookmark(const QString &name);
    Bookmark *bookmarkById(int id);

    // Annotation storage (reader_window.cpp)
    void startLoadingAnnotations(const QString &openedPath);
    void loadAnnotations(const QString &openedPath, const QString &fingerprint);
    void updateStatus();
    bool saveAnnotations(bool force = false);
    void refreshAnnotations();
    void setAnnotationsWritable(bool writable);
    void undo();
    void addAnnotation(const Annotation &mark);
    void eraseAnnotation(int index);

    Document document_;
    TabbedReaderWindow &tabs_;
    AnnotationStore annotations_;
    AnnotationStore savedAnnotations_;
    QFileSystemWatcher annotationWatcher_;
    QVector<Chapter> chapters_;
    Keymap keymap_;
    DocumentView *view_;
    QStackedWidget *centralPages_;
    QListWidget *welcomeRecentList_ = nullptr;
    OutlinePanel *outline_;
    BookmarksPanel *bookmarks_;
    PromptBar *prompt_;
    LinkHints *hints_;
    ReaderSearch *search_;
    QLabel *position_;
    QMenu *annotationMenu_;
    QComboBox *strokeSelector_;
    QVector<QAction *> annotationActions_;
    QVector<QPair<QAction *, ReaderIcon>> iconActions_;
    QAction *navigateAction_;
    QAction *twoPageAction_;
    QColor toolIconForeground_;
    QColor annotationColor_ = QColor("#e5b93f");
    static constexpr int ThemeCount = 4; // Light, dark, sepia and burgundy, as in PageCanvas::Theme.
    int readingTheme_ = 0;
    int page_ = 0;
    double zoom_ = 1.0;
    QMap<QChar, Mark> marks_;
    // Files at least this large are hashed in the background, as hashing takes about
    // 50 ms for 8 MB and would otherwise freeze the window.
    static constexpr qint64 BackgroundFingerprintSize = 8 * 1024 * 1024;
    QString fingerprint_; // Empty until hashed, or when the file cannot be read.
    bool annotationsLoaded_ = false;
    bool annotationsWritable_ = true;
    bool dirty_ = false;
    struct AnnotationEdit {
        Annotation mark;
        int index;
        bool added;
    };
    QVector<AnnotationEdit> history_;
};
