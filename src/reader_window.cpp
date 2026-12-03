#include "reader_window.h"
#include "tabbed_reader_window.h"
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QDockWidget>
#include <QDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QVBoxLayout>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QKeyEvent>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>
#include <QMenu>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QToolButton>
#include <QWidgetAction>
#include <QSignalBlocker>
#include <QRegularExpression>
#include <QDir>
#include <QTreeWidget>
#include <QTextBrowser>
#include <algorithm>
#include <functional>
#include <iterator>
#include <limits>

namespace {
constexpr auto RecentFilesKey = "recentFiles";
constexpr int RecentFilesLimit = 15;
const QStringList ReadingModes = {"light", "dark", "sepia", "burgundy"};

QChar pathQuote(const QString &argument)
{
    if (argument.startsWith(QLatin1Char('"')) || argument.startsWith(QLatin1Char('\''))) return argument.front();
    return {};
}

QString unquotedPath(QString argument)
{
    const auto quote = pathQuote(argument);
    if (!quote.isNull()) {
        argument.remove(0, 1);
        if (argument.endsWith(quote)) argument.chop(1);
    }
    return argument;
}

QString expandHome(QString path)
{
    if (path == "~") return QDir::homePath();
    if (path.startsWith("~/")) path.replace(0, 1, QDir::homePath());
    return path;
}

QStringList recentFiles()
{
    QSettings settings;
    if (settings.contains(RecentFilesKey))
        return settings.value(RecentFilesKey).toStringList();

    const QSettings legacy(QSettings::defaultFormat(), QSettings::UserScope,
        QStringLiteral("Nightreader"), QStringLiteral("Nightreader"));
    const auto paths = legacy.value(RecentFilesKey).toStringList().mid(0, RecentFilesLimit);
    if (!paths.isEmpty()) settings.setValue(RecentFilesKey, paths);
    return paths;
}

constexpr int RestoreSessionRole = Qt::UserRole + 1;

int firstListNumber(const QListWidget *list)
{
    const auto *first = list->item(0);
    return first && first->data(RestoreSessionRole).toBool() ? 0 : 1;
}

void activateListNumber(QListWidget *list, int number)
{
    const int row = number - firstListNumber(list);
    if (row < 0 || row >= list->count()) return;
    list->setCurrentRow(row);
    emit list->itemActivated(list->currentItem());
}

bool handleNumberedNavigation(QListWidget *list, const QString &text)
{
    if (text == "j" || text == "k") {
        if (list->count() > 0) {
            list->setFocus();
            list->setCurrentRow(std::clamp(list->currentRow() + (text == "j" ? 1 : -1), 0, list->count() - 1));
        }
        return true;
    }
    if (text.size() == 1 && text >= (firstListNumber(list) == 0 ? "0" : "1") && text <= "9") {
        activateListNumber(list, text.toInt());
        return true;
    }
    return false;
}

void addPickerIndex(QDialog &dialog, QVBoxLayout *layout, QListWidget *list, QLabel *status, const QString &name)
{
    status->setObjectName("pickerStatus");
    auto *index = new QLineEdit(&dialog);
    index->setObjectName(name);
    const auto hint = QStringLiteral("Number (1–%1)").arg(list->count());
    index->setPlaceholderText(hint);
    index->setAccessibleName(hint);
    index->hide();
    layout->addWidget(index);
    QObject::connect(index, &QLineEdit::returnPressed, &dialog, [index, status, list, hint] {
        const int number = index->text().toInt();
        if (number < 1 || number > list->count()) {
            status->setText(hint);
            status->show();
            index->selectAll();
            return;
        }
        status->hide();
        index->hide();
        list->setFocus();
        activateListNumber(list, number);
    });
}

int navigationArrow(const QString &text)
{
    if (text == "h") return Qt::Key_Left;
    if (text == "j") return Qt::Key_Down;
    if (text == "k") return Qt::Key_Up;
    if (text == "l") return Qt::Key_Right;
    return 0;
}

void sendNavigationArrow(QWidget *target, int arrow)
{
    QKeyEvent event(QEvent::KeyPress, arrow, Qt::NoModifier);
    QApplication::sendEvent(target, &event);
}

class PdfPicker : public QFileDialog {
public:
    PdfPicker(QWidget *parent, bool multiple) : QFileDialog(parent)
    {
        setOption(QFileDialog::DontUseNativeDialog);
        setWindowTitle(QStringLiteral("Open PDF"));
        setFileMode(multiple ? QFileDialog::ExistingFiles : QFileDialog::ExistingFile);
        setNameFilter(QStringLiteral("PDF documents (*.pdf)"));
        if (auto *buttons = findChild<QDialogButtonBox *>()) buttons->hide();
    }

    QAbstractItemView *fileView() const
    {
        return findChild<QAbstractItemView *>(viewMode() == QFileDialog::List ? "listView" : "treeView");
    }

    bool handleKey(int key, int arrow, QWidget *focus)
    {
        auto *view = fileView();
        const bool onFiles = view && focus && (focus == view || view->isAncestorOf(focus));
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            if (onFiles) {
                const QFileInfo entry(view->currentIndex().data(QFileSystemModel::FilePathRole).toString());
                if (entry.isDir()) setDirectory(entry.absoluteFilePath());
                else accept();
                return true;
            }
            if (focus && focus == findChild<QLineEdit *>("fileNameEdit")) {
                accept();
                return true;
            }
        }
        if (!onFiles || !arrow) return false;
        if (arrow == Qt::Key_Left) {
            auto parent = directory();
            if (parent.cdUp()) setDirectory(parent);
        } else if (arrow == Qt::Key_Right) {
            const QFileInfo entry(view->currentIndex().data(QFileSystemModel::FilePathRole).toString());
            if (entry.isDir()) setDirectory(entry.absoluteFilePath());
        } else {
            sendNavigationArrow(view, arrow);
        }
        return true;
    }
};

void moveToolboxFocus(QGridLayout *layout, int arrow)
{
    auto *focus = QApplication::focusWidget();
    const int current = arrow ? layout->indexOf(focus) : -1;
    int row = 0, column = 0, rows = 0, columns = 0;
    if (current >= 0) layout->getItemPosition(current, &row, &column, &rows, &columns);
    QWidget *next = nullptr;
    int nearest = std::numeric_limits<int>::max();
    for (int i = 0; i < layout->count(); ++i) {
        auto *widget = layout->itemAt(i)->widget();
        if (!widget || !widget->isEnabled()) continue;
        int r, c, rs, cs;
        layout->getItemPosition(i, &r, &c, &rs, &cs);
        const int dx = c - column, dy = r - row;
        const bool vertical = arrow == Qt::Key_Up || arrow == Qt::Key_Down;
        const int major = vertical ? dy : dx;
        const int minor = vertical ? dx : dy;
        const bool backwards = arrow == Qt::Key_Up || arrow == Qt::Key_Left;
        if (current >= 0 && (backwards ? major >= 0 : major <= 0)) continue;
        const int distance = std::abs(major) + 10 * std::abs(minor);
        if (distance < nearest) { nearest = distance; next = widget; }
    }
    if (next) next->setFocus();
}
}

ReaderWindow::ReaderWindow(QWidget *parent) : ReaderWindow(parent, nullptr, true)
{
}

ReaderWindow::ReaderWindow(QWidget *parent, TabbedReaderWindow *tabs, bool showWelcome)
    : QMainWindow(parent), tabs_(tabs)
{
    if (tabs_) setWindowFlags(Qt::Widget);
    setWindowTitle(QStringLiteral("Lucubra — PDF reader"));
    resize(1100, 800);
    view_ = new DocumentView(this);
    scroll_ = view_;
    centralPages_ = new QStackedWidget(this);
    setCentralWidget(centralPages_);
    centralPages_->addWidget(view_);
    outlineDock_ = new QDockWidget(QStringLiteral("Document outline"), this);
    outlineDock_->setObjectName("outlineDock");
    outlineTree_ = new QTreeWidget(outlineDock_);
    outlineTree_->setHeaderHidden(true);
    outlineTree_->setMinimumWidth(220);
    outlineDock_->setWidget(outlineTree_);
    addDockWidget(Qt::LeftDockWidgetArea, outlineDock_);
    outlineDock_->hide();
    outlineDock_->toggleViewAction()->setEnabled(false);
    connect(outlineTree_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) {
        const int destination = item->data(0, Qt::UserRole).toInt();
        if (destination >= 0) view_->goToBookmark(destination, {0, item->data(0, Qt::UserRole + 1).toDouble()});
    });
    connect(outlineTree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item) {
        const int destination = item->data(0, Qt::UserRole).toInt();
        if (destination >= 0) view_->goToBookmark(destination, {0, item->data(0, Qt::UserRole + 1).toDouble()});
    });
    createBookmarksPanel();
    createActions();
    createAnnotationTools();
    if (showWelcome) createWelcomePage();
    command_ = new QLineEdit(this);
    command_->setObjectName("pageCommand");
    command_->setPlaceholderText(QStringLiteral(":page 123 · :chapter 3 · :c to list chapters · Esc to cancel"));
    command_->hide();
    statusBar()->addPermanentWidget(command_, 1);
    findInput_ = new QLineEdit(this);
    findInput_->setObjectName("findInput");
    findInput_->setAccessibleName(QStringLiteral("Find text in PDF"));
    findInput_->setPlaceholderText(QStringLiteral("Find text · Enter to search · Esc to exit"));
    findInput_->hide();
    statusBar()->addPermanentWidget(findInput_, 1);
    findStatus_ = new QLabel(this);
    findStatus_->setObjectName("findStatus");
    findStatus_->hide();
    statusBar()->addPermanentWidget(findStatus_);
    position_ = new QLabel(QStringLiteral("Open a PDF with o or :open · :help for help"), this);
    statusBar()->addPermanentWidget(position_);
    connect(command_, &QLineEdit::returnPressed, this, &ReaderWindow::executeCommand);
    connect(command_, &QLineEdit::textChanged, this, [this] { completionPrefixEnd_ = -1; });
    connect(command_, &QLineEdit::cursorPositionChanged, this, [this] { completionPrefixEnd_ = -1; });
    connect(findInput_, &QLineEdit::returnPressed, this, &ReaderWindow::submitFind);
    findTimer_.setSingleShot(true);
    connect(&findTimer_, &QTimer::timeout, this, &ReaderWindow::scanFindPage);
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

void ReaderWindow::createActions()
{
    auto *copy = new QAction(QStringLiteral("Copy selected text"), view_);
    copy->setShortcut(QKeySequence::Copy);
    copy->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    view_->addAction(copy);
    connect(copy, &QAction::triggered, this, [this] {
        const auto text = view_->selectedText();
        if (!text.isEmpty()) QApplication::clipboard()->setText(text);
    });
    recentsAction_ = new QAction(QStringLiteral("Open recent…"), this);
    connect(recentsAction_, &QAction::triggered, this, &ReaderWindow::showRecentFiles);
    twoPageAction_ = new QAction(QStringLiteral("Two-page view"), this);
    twoPageAction_->setCheckable(true);
    connect(twoPageAction_, &QAction::toggled, view_, &DocumentView::setTwoPageView);
    connect(twoPageAction_, &QAction::triggered, this, [this] { annotationMenu_->hide(); });
    helpAction_ = new QAction(QStringLiteral("Help [?]"), this);
    addAction(helpAction_);
    connect(helpAction_, &QAction::triggered, this, [this] {
        annotationMenu_->hide();
        QDialog dialog(this);
        dialog.setWindowTitle(QStringLiteral("Using Lucubra"));
        dialog.resize(680, 600);
        auto *layout = new QVBoxLayout(&dialog);
        auto *guide = new QTextBrowser(&dialog);
        guide->setHtml(QStringLiteral(R"(
<h2>Open PDFs and run commands</h2>
<ul>
<li><b>o</b> or <code>:open</code> opens the file picker.
Use <b>j / k</b> to move, <b>h / l</b> to go up or enter a folder, and <b>Enter</b> to open.
Use <code>:open "file path.pdf"</code> to open by path. <code>:o</code> works too.
Press <b>Tab</b> after the command and a space to complete a file or folder.</li>
<li><code>:recents</code> lists recent PDFs. Use <b>j</b> and <b>k</b> to move,
<b>Enter</b> to open, <b>1–9</b> for direct access, or <code>:1</code> through <code>:15</code> followed by Enter.
These shortcuts also work on the start screen.</li>
<li>Use <code>:restore</code> or select <b>0: Restore last session</b> in the start screen’s recent list.</li>
<li>Each PDF opens in a tab. Use <b>Alt+1–9</b>, <b>Alt+0</b> for tab 10, or <code>:tab 12</code>
to switch. <b>Shift+Tab</b> or <code>:tabs</code> hides or shows the tab bar. Press <b>x</b> or use
<code>:tabclose</code> to close the active tab, or use <code>:tabclose 3</code> to close tab 3. <b>Shift+X</b> reopens the last closed tab with its reading settings.</li>
<li>Type <b>:</b> to enter a command, <b>Tab</b> to complete or cycle through matches,
<b>Enter</b> to run it, and <b>Esc</b> to cancel. <code>:q</code> or <code>:quit</code> closes the reader.</li>
</ul>
<h2>Navigate a PDF</h2>
<ul>
<li><b>h j k l</b> scroll left, down, up, and right. <b>d / u</b> scroll half a screen.</li>
<li><b>J / K</b> go to the next or previous page. <b>gg / G</b> go to the first page or the end.
<b>''</b> swaps the current position with the position before the last jump, including the offset within the page.
<code>:12</code>, <code>:#12</code>, <code>:p 12</code>, or <code>:page 12</code> go to page 12.</li>
<li><b>Tab</b> toggles the outline while reading. <b>H / L</b> go to the previous or next chapter start.
<code>:chapter</code> lists chapters. Add <code>3</code>, <code>next</code>, or <code>prev</code> to jump.
<code>:c</code> is shorthand for <code>:chapter</code>.</li>
<li><code>:outline</code> and <code>:bookmarks</code> toggle the side panels without moving focus away from the PDF.
Use <b>j / k</b> to move in focused lists,
<b>h / l</b> to collapse or expand the outline, and <b>hjkl</b> to move between toolbox controls.
Press <b>Enter</b> to activate and <b>x</b> to close a popup.</li>
<li>In navigation mode, drag across text on a page to select it. Press <b>Ctrl+C</b> to copy.</li>
<li>Press <b>/</b> or choose <b>Find text…</b> in the toolbox. Type a phrase and press <b>Enter</b> to search.
In find mode, <b>n / p</b> move to the next or previous match and <b>Esc</b> exits.</li>
</ul>
<h2>Change the view</h2>
<ul>
<li><b>+ / −</b> or <b>Ctrl + mouse wheel</b> zooms in or out.
Use <code>:zoom 150%</code> or <code>:z 150</code> to set a percentage.</li>
<li><b>1 / 2</b> or <code>:single</code> / <code>:double</code> switches between one and two pages.</li>
<li><b>r / R</b> or <code>:rotate right</code> / <code>:rotate left</code> rotates 90° clockwise or counterclockwise.
<code>:rotate</code> also rotates clockwise. Both directions are available in the toolbox.</li>
<li><b>t</b> cycles reading modes. Use <code>:theme light</code>, <code>:theme dark</code>,
<code>:theme sepia</code>, or <code>:theme burgundy</code> to choose a mode. <code>:t</code> works too.</li>
</ul>
<h2>Bookmarks</h2>
<ul>
<li>Press <b>b</b> or choose <b>Add bookmark…</b> in the toolbox to name a bookmark.
Press <b>Enter</b> to save or <b>Esc</b> to cancel. The title is optional.
Use <code>:b [name]</code> or <code>:bookmark [name]</code> to save directly.</li>
<li>Click <b>Bookmarks</b> in the toolbox, press <b>Ctrl+Tab</b>, or use <code>:bookmarks</code> to toggle the panel.
Double-click a bookmark or press <b>Enter</b> to jump to its position.
Use <b>Ctrl+1–9</b> or <b>Ctrl+0</b> for bookmark 10. Use <code>:gb 3</code> / <code>:gbookmark 3</code>
to jump by any number, or <code>:gb</code> to focus the list.</li>
<li>Right-click a bookmark to rename or delete it. The commands are
<code>:rb 3</code> / <code>:rbookmark 3</code> and <code>:db 3</code> / <code>:dbookmark 3</code>.
Bookmark numbers are preserved when you delete another bookmark.</li>
</ul>
<h2>Annotate</h2>
<ul>
<li><b>Right-click</b> or press <b>a</b> for the toolbox. Hover over an icon for its name.
<b>Esc</b> returns to navigation.</li>
<li>Select PDF text and click <b>Highlight</b> to mark the selection. With no selection, drag with
<b>Highlight</b> to mark a rectangle. Drag with <b>Draw</b> or <b>Text</b> to add a stroke or text box.
Click or drag with the eraser.
<b>Ctrl+Z</b> undoes the last annotation change.</li>
<li>Annotations and bookmarks are stored alongside the PDF in <code>&lt;PDF&gt;.lucubra.json</code>.
Use <b>Ctrl+S</b>, <code>:save</code>, or <code>:write</code> to save and <code>:wq</code> to save and quit.
<code>:s</code> and <code>:w</code> also save.</li>
</ul>)"));
        layout->addWidget(guide);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        guide->setFocus();
        dialog.exec();
    });
}

void ReaderWindow::createAnnotationTools()
{
    annotationMenu_ = new QMenu(this);
    annotationMenu_->setObjectName("annotationMenu");
    auto *body = new QFrame(annotationMenu_);
    body->setObjectName("annotationToolbox");
    auto *layout = new QGridLayout(body);
    layout->setContentsMargins(8, 8, 8, 8);
    auto addButton = [this, body, layout](QAction *action, ReaderIcon icon, int row, int column) {
        iconActions_.append({action, icon});
        auto *button = new QToolButton(body);
        button->setDefaultAction(action);
        button->setAutoRaise(true);
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setIconSize(QSize(24, 24));
        button->setMinimumSize(38, 38);
        button->setFocusPolicy(Qt::StrongFocus);
        button->setAccessibleName(action->text());
        layout->addWidget(button, row, column);
    };
    auto *tools = new QActionGroup(this);
    auto addTool = [this, tools, addButton](const QString &label, PageCanvas::Tool tool,
                       ReaderIcon icon, int row, int column) {
        auto *action = new QAction(label, this);
        action->setCheckable(true);
        tools->addAction(action);
        addAction(action);
        addButton(action, icon, row, column);
        if (tool != PageCanvas::Tool::Navigate) annotationActions_.append(action);
        connect(action, &QAction::triggered, this, [this, tool] {
            annotationMenu_->hide();
            view_->setTool(tool);
            scroll_->setFocus();
        });
        return action;
    };
    navigateAction_ = addTool(QStringLiteral("Navigate [Esc]"), PageCanvas::Tool::Navigate, ReaderIcon::Navigate, 1, 0);
    navigateAction_->setChecked(true);
    addTool(QStringLiteral("Highlight"), PageCanvas::Tool::Highlight, ReaderIcon::Highlight, 1, 1);
    addTool(QStringLiteral("Draw"), PageCanvas::Tool::Ink, ReaderIcon::Draw, 1, 2);
    addTool(QStringLiteral("Text"), PageCanvas::Tool::Text, ReaderIcon::Text, 1, 3);
    addTool(QStringLiteral("Eraser"), PageCanvas::Tool::Eraser, ReaderIcon::Eraser, 1, 4);
    auto *color = new QAction(QStringLiteral("Color…"), this);
    addButton(color, ReaderIcon::Color, 2, 0);
    annotationActions_.append(color);
    connect(color, &QAction::triggered, this, [this] {
        annotationMenu_->hide();
        const auto selected = QColorDialog::getColor(annotationColor_, this, QStringLiteral("Annotation color"));
        if (selected.isValid()) { annotationColor_ = selected; view_->setColor(selected); }
    });
    strokeSelector_ = new QComboBox(body);
    strokeSelector_->setObjectName("strokeWidth");
    for (const auto &name : {QStringLiteral("Thin stroke"), QStringLiteral("Medium stroke"), QStringLiteral("Thick stroke")}) {
        strokeSelector_->addItem(QString{});
        const int index = strokeSelector_->count() - 1;
        strokeSelector_->setItemData(index, name, Qt::ToolTipRole);
        strokeSelector_->setItemData(index, name, Qt::AccessibleTextRole);
    }
    strokeSelector_->setAccessibleName(QStringLiteral("Stroke thickness"));
    strokeSelector_->setToolTip(QStringLiteral("Stroke thickness"));
    strokeSelector_->setIconSize(QSize(24, 24));
    strokeSelector_->setCurrentIndex(1);
    layout->addWidget(strokeSelector_, 2, 1, 1, 2);
    connect(strokeSelector_, &QComboBox::currentIndexChanged, this, [this](int index) {
        view_->setPenWidth(index == 0 ? 0.002 : index == 1 ? 0.004 : 0.008);
        const auto name = strokeSelector_->itemData(index, Qt::AccessibleTextRole).toString();
        strokeSelector_->setToolTip(name);
        strokeSelector_->setAccessibleDescription(name);
    });
    auto *undoAction = new QAction(QStringLiteral("Undo"), this);
    undoAction->setShortcut(QKeySequence::Undo);
    addAction(undoAction);
    addButton(undoAction, ReaderIcon::Undo, 2, 3);
    annotationActions_.append(undoAction);
    connect(undoAction, &QAction::triggered, this, [this] { annotationMenu_->hide(); undo(); });
    auto *save = new QAction(QStringLiteral("Save"), this);
    save->setShortcut(QKeySequence::Save);
    addAction(save);
    addButton(save, ReaderIcon::Save, 2, 4);
    annotationActions_.append(save);
    connect(save, &QAction::triggered, this, [this] { annotationMenu_->hide(); saveAnnotations(true); });
    themeSelector_ = new QComboBox(body);
    themeSelector_->setObjectName("readingTheme");
    for (const auto &name : {QStringLiteral("Light"), QStringLiteral("Dark"), QStringLiteral("Sepia"), QStringLiteral("Burgundy")}) {
        themeSelector_->addItem(QString{});
        const int index = themeSelector_->count() - 1;
        themeSelector_->setItemData(index, name, Qt::ToolTipRole);
        themeSelector_->setItemData(index, name, Qt::AccessibleTextRole);
    }
    themeSelector_->setAccessibleName(QStringLiteral("Reading mode"));
    themeSelector_->setToolTip(QStringLiteral("Reading mode"));
    themeSelector_->setIconSize(QSize(24, 24));
    layout->addWidget(themeSelector_, 0, 3);
    connect(themeSelector_, &QComboBox::currentIndexChanged, this, &ReaderWindow::applyTheme);
    auto *outline = outlineDock_->toggleViewAction();
    outline->setText(QStringLiteral("Outline [Tab]"));
    addButton(recentsAction_, ReaderIcon::Recents, 0, 0);
    addButton(outline, ReaderIcon::Outline, 0, 1);
    addButton(twoPageAction_, ReaderIcon::TwoPages, 0, 2);
    addButton(helpAction_, ReaderIcon::Help, 0, 4);
    auto *bookmarks = new QAction(QStringLiteral("Bookmarks [Ctrl+Tab]"), this);
    addButton(bookmarks, ReaderIcon::Bookmarks, 3, 0);
    connect(bookmarks, &QAction::triggered, this, [this] {
        annotationMenu_->hide();
        togglePanel(bookmarksDock_);
        focusReader();
    });
    auto *add = new QAction(QStringLiteral("Add bookmark…"), this);
    addButton(add, ReaderIcon::AddBookmark, 3, 1);
    annotationActions_.append(add);
    connect(add, &QAction::triggered, this, &ReaderWindow::promptBookmark);
    auto *find = new QAction(QStringLiteral("Find text… [/]"), this);
    addButton(find, ReaderIcon::Find, 3, 2);
    connect(find, &QAction::triggered, this, [this] {
        annotationMenu_->hide();
        beginFind();
    });
    const auto addRotation = [this, addButton](const QString &title, ReaderIcon icon, int column, int turns) {
        auto *action = new QAction(title, this);
        addButton(action, icon, 3, column);
        connect(action, &QAction::triggered, this, [this, turns] {
            annotationMenu_->hide();
            view_->rotatePages(turns);
            focusReader();
        });
    };
    addRotation(QStringLiteral("Rotate clockwise [r]"), ReaderIcon::RotateRight, 3, 1);
    addRotation(QStringLiteral("Rotate counterclockwise [R]"), ReaderIcon::RotateLeft, 4, -1);
    auto *contents = new QWidgetAction(annotationMenu_);
    contents->setDefaultWidget(body);
    annotationMenu_->addAction(contents);
    updateToolIcons(palette().color(QPalette::WindowText));
}

void ReaderWindow::showAnnotationTools(QPoint globalPosition)
{
    if (document_.pageCount() == 0) return;
    annotationMenu_->popup(globalPosition);
    auto *body = annotationMenu_->findChild<QFrame *>("annotationToolbox");
    moveToolboxFocus(qobject_cast<QGridLayout *>(body->layout()), 0);
}

void ReaderWindow::applyTheme(int index)
{
    if (index < 0 || index > 3) return;
    readingTheme_ = index;
    view_->setTheme(static_cast<PageCanvas::Theme>(index));
    const QSignalBlocker blocker(themeSelector_);
    themeSelector_->setCurrentIndex(index);
    const auto modeName = themeSelector_->itemData(index, Qt::AccessibleTextRole).toString();
    themeSelector_->setToolTip(modeName);
    themeSelector_->setAccessibleDescription(modeName);
    const auto colors = themePalette();
    if (tabs_) tabs_->updateTheme(*this);
    setPalette(colors);
    annotationMenu_->setPalette(colors);
    scroll_->viewport()->setPalette(colors);
    highlightOutlinePage(page_);
    updateToolIcons(palette().color(QPalette::WindowText));
}

QPalette ReaderWindow::themePalette() const
{
    if (readingTheme_ == 0) return {};
    const QColor backgrounds[] = {QColor("#17191e"), QColor("#d4c3a3"), QColor("#21141d")};
    const QColor foregrounds[] = {QColor("#dadde3"), QColor("#463627"), QColor("#e4bcc5")};
    const QColor background = backgrounds[readingTheme_ - 1];
    const QColor foreground = foregrounds[readingTheme_ - 1];
    QPalette colors;
    for (auto role : {QPalette::Window, QPalette::Base, QPalette::Button, QPalette::ToolTipBase})
        colors.setColor(role, background);
    colors.setColor(QPalette::AlternateBase, background.lighter(110));
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText})
        colors.setColor(role, foreground);
    colors.setColor(QPalette::Light, background.lighter(130));
    colors.setColor(QPalette::Midlight, background.lighter(115));
    colors.setColor(QPalette::Mid, background.darker(115));
    colors.setColor(QPalette::Dark, background.darker(145));
    colors.setColor(QPalette::Shadow, background.darker(180));
    colors.setColor(QPalette::Highlight, QColor("#335f92"));
    colors.setColor(QPalette::HighlightedText, Qt::white);
    auto placeholder = foreground;
    placeholder.setAlpha(170);
    colors.setColor(QPalette::PlaceholderText, placeholder);
    return colors;
}

void ReaderWindow::updateToolIcons(QColor foreground)
{
    if (toolIconForeground_ == foreground) return;
    toolIconForeground_ = foreground;
    for (const auto &entry : iconActions_) entry.first->setIcon(readerIcon(entry.second, foreground));
    const ReaderIcon modes[] = {ReaderIcon::Light, ReaderIcon::Dark, ReaderIcon::Sepia, ReaderIcon::Burgundy};
    for (int i = 0; i < 4; ++i) themeSelector_->setItemIcon(i, readerIcon(modes[i], foreground));
    const ReaderIcon strokes[] = {ReaderIcon::ThinStroke, ReaderIcon::MediumStroke, ReaderIcon::ThickStroke};
    for (int i = 0; i < 3; ++i) strokeSelector_->setItemIcon(i, readerIcon(strokes[i], foreground));
}

void ReaderWindow::openFilePicker()
{
    annotationMenu_->hide();
    PdfPicker dialog(this, tabs_ != nullptr);
    QTimer::singleShot(0, &dialog, [&dialog] {
        if (auto *view = dialog.fileView()) view->setFocus();
    });
    if (dialog.exec() == QDialog::Accepted) {
        for (const auto &path : dialog.selectedFiles()) openDocument(path);
    }
    if (!tabs_ || tabs_->isCurrent(this)) focusReader();
}

void ReaderWindow::populateRecentList(QListWidget *list, const QStringList &paths)
{
    list->setSpacing(3);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setTextElideMode(Qt::ElideMiddle);
    for (const auto &path : paths.mid(0, RecentFilesLimit)) {
        const QFileInfo file(path);
        auto *item = new QListWidgetItem(QStringLiteral("%1: %2\n%3")
            .arg(list->count() + 1).arg(file.fileName(), QDir::toNativeSeparators(file.absolutePath())), list);
        item->setData(Qt::UserRole, path);
        item->setToolTip(QDir::toNativeSeparators(path));
    }
    if (list->count()) list->setCurrentRow(0);
}

void ReaderWindow::createWelcomePage()
{
    auto *page = new QWidget(centralPages_);
    auto *layout = new QHBoxLayout(page);
    layout->setContentsMargins(24, 32, 24, 24);
    auto *panel = new QWidget(page);
    panel->setMaximumWidth(680);
    panel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    layout->addStretch();
    layout->addWidget(panel, 1);
    layout->addStretch();
    auto *content = new QVBoxLayout(panel);
    const bool canRestore = tabs_ && tabs_->hasLastSession();
    auto *title = new QLabel(QStringLiteral("Recent PDFs"), panel);
    auto headingFont = title->font();
    headingFont.setBold(true);
    title->setFont(headingFont);
    content->addWidget(title);

    const auto paths = recentFiles();
    if (paths.isEmpty() && !canRestore) {
        content->addWidget(new QLabel(QStringLiteral("No recently opened PDFs."), panel));
        content->addStretch();
    } else {
        auto *list = new QListWidget(panel);
        welcomeRecentList_ = list;
        list->setObjectName("welcomeRecentList");
        list->setAccessibleName(title->text());
        populateRecentList(list, paths);
        if (canRestore) {
            auto *restore = new QListWidgetItem(QStringLiteral("0: Restore last session"));
            restore->setData(RestoreSessionRole, true);
            list->insertItem(0, restore);
            list->setCurrentRow(0);
        }
        content->addWidget(list, 1);
        const auto openItem = [this](QListWidgetItem *item) {
            if (centralPages_->currentWidget() == view_ || (tabs_ && !tabs_->isCurrent(this))) return;
            if (item->data(RestoreSessionRole).toBool()) tabs_->restoreLastSession();
            else openDocument(item->data(Qt::UserRole).toString());
        };
        connect(list, &QListWidget::itemClicked, this, openItem);
        connect(list, &QListWidget::itemActivated, this, openItem);
    }
    centralPages_->addWidget(page);
    centralPages_->setCurrentWidget(page);
    if (welcomeRecentList_) welcomeRecentList_->setFocus();
}

void ReaderWindow::showRecentFiles()
{
    annotationMenu_->hide();
    QDialog dialog(this);
    dialog.setObjectName("recentFilesDialog");
    dialog.setWindowTitle(QStringLiteral("Recent PDFs"));
    dialog.resize(600, 420);
    auto *layout = new QVBoxLayout(&dialog);
    auto *list = new QListWidget(&dialog);
    list->setObjectName("recentFilesList");
    list->setAccessibleName(dialog.windowTitle());
    populateRecentList(list, recentFiles());
    layout->addWidget(list);
    auto *status = new QLabel(&dialog);
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    status->setVisible(list->count() == 0);
    status->setText(QStringLiteral("No recently opened PDFs."));
    layout->addWidget(status);
    connect(list, &QListWidget::currentItemChanged, status, &QWidget::hide);

    addPickerIndex(dialog, layout, list, status, QStringLiteral("recentFileIndex"));

    connect(list, &QListWidget::itemActivated, &dialog, [this, &dialog, status](QListWidgetItem *item) {
        const auto path = item->data(Qt::UserRole).toString();
        if (!QFileInfo(path).isFile()) {
            status->setText(QStringLiteral("File is unavailable: %1").arg(QDir::toNativeSeparators(path)));
            status->show();
        } else if (openDocument(path)) {
            dialog.accept();
        }
    });
    list->setFocus();
    dialog.exec();
    if (!tabs_ || tabs_->isCurrent(this)) focusReader();
}

void ReaderWindow::rememberRecentFile(const QString &path)
{
    auto paths = recentFiles();
    paths.removeAll(path);
    paths.prepend(path);
    QSettings().setValue(RecentFilesKey, paths.mid(0, RecentFilesLimit));
}

bool ReaderWindow::openDocument(const QString &path)
{
    return tabs_ ? tabs_->openDocument(path) : loadDocument(path);
}

bool ReaderWindow::loadDocument(const QString &path, bool reportOpenError)
{
    if (!confirmUnsavedChanges()) return false;
    QString error;
    if (!document_.open(path, error)) {
        if (reportOpenError) QMessageBox::warning(this, QStringLiteral("Open PDF"), error);
        return false;
    }
    stopFind();
    findInput_->clear();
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

void ReaderWindow::focusReader()
{
    pendingG_.invalidate();
    pendingQuote_ = false;
    if (command_->isVisible()) command_->setFocus();
    else if (findInput_->isVisible()) findInput_->setFocus();
    else if (document_.pageCount() > 0) view_->setFocus();
    else if (welcomeRecentList_) welcomeRecentList_->setFocus();
}

void ReaderWindow::populateOutline()
{
    activeOutlineItem_ = nullptr;
    outlineByPage_.clear();
    outlineTree_->clear();
    std::function<void(const QVector<Poppler::OutlineItem> &, QTreeWidgetItem *, int)> append;
    append = [&](const auto &items, QTreeWidgetItem *parent, int depth) {
        for (const auto &entry : items) {
            auto *item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(outlineTree_);
            item->setText(0, entry.name());
            const auto destination = entry.destination();
            const int page = destination && entry.externalFileName().isEmpty() && entry.uri().isEmpty()
                ? destination->pageNumber() - 1 : -1;
            if (page >= 0 && page < document_.pageCount()) {
                item->setData(0, Qt::UserRole, page);
                const double top = destination->isChangeTop() ? std::clamp(destination->top(), 0.0, 1.0) : 0.0;
                item->setData(0, Qt::UserRole + 1, top);
                const auto key = qMakePair(page, top);
                const auto previous = outlineByPage_.constFind(key);
                // A subsection is more specific when it starts on the same page as its chapter.
                if (previous == outlineByPage_.cend() || previous.value().first < depth)
                    outlineByPage_.insert(key, {depth, item});
            } else {
                item->setData(0, Qt::UserRole, -1);
                item->setFlags(item->flags() & ~Qt::ItemIsSelectable);
            }
            if (entry.hasChildren()) append(entry.children(), item, depth + 1);
        }
    };
    append(document_.outline(), nullptr, 0);
    const bool hasOutline = outlineTree_->topLevelItemCount() > 0;
    outlineDock_->toggleViewAction()->setEnabled(hasOutline);
    outlineDock_->setVisible(hasOutline);
    if (hasOutline) outlineTree_->expandToDepth(0);
}

void ReaderWindow::highlightOutlinePage(int page)
{
    const auto &destinations = outlineByPage_;
    const auto next = destinations.upperBound({page, view_->bookmarkPosition(page).y() + 0.001});
    auto *item = next == destinations.cbegin() ? nullptr : std::prev(next).value().second;
    if (activeOutlineItem_ != item) {
        if (activeOutlineItem_) {
            for (int role : {Qt::FontRole, Qt::BackgroundRole, Qt::ForegroundRole})
                activeOutlineItem_->setData(0, role, {});
        }
        activeOutlineItem_ = item;
        outlineTree_->setCurrentItem(item, 0, QItemSelectionModel::Clear);
        if (item) {
            auto font = outlineTree_->font();
            font.setBold(true);
            item->setFont(0, font);
            for (auto *parent = item->parent(); parent; parent = parent->parent()) parent->setExpanded(true);
            outlineTree_->scrollToItem(item);
        }
    }
    if (item) {
        // Use explicit brushes so the reading position stays visible when the PDF has focus.
        const auto colors = outlineTree_->palette();
        item->setBackground(0, colors.brush(QPalette::Active, QPalette::Highlight));
        item->setForeground(0, colors.brush(QPalette::Active, QPalette::HighlightedText));
    }
}

void ReaderWindow::createBookmarksPanel()
{
    bookmarksDock_ = new QDockWidget(QStringLiteral("Bookmarks"), this);
    bookmarksDock_->setObjectName("bookmarksDock");
    bookmarksList_ = new QListWidget(bookmarksDock_);
    bookmarksList_->setObjectName("bookmarksList");
    bookmarksList_->setAccessibleName(bookmarksDock_->windowTitle());
    bookmarksList_->setContextMenuPolicy(Qt::CustomContextMenu);
    bookmarksDock_->setWidget(bookmarksList_);
    addDockWidget(Qt::RightDockWidgetArea, bookmarksDock_);
    bookmarksDock_->hide();
    connect(bookmarksList_, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        jumpToBookmark(item->data(Qt::UserRole).toInt());
    });
    connect(bookmarksList_, &QListWidget::customContextMenuRequested, this, [this](const QPoint &point) {
        const auto *item = bookmarksList_->itemAt(point);
        if (!item || !annotationsWritable_) return;
        const int id = item->data(Qt::UserRole).toInt();
        QMenu menu(this);
        menu.setObjectName("bookmarkContextMenu");
        const auto *rename = menu.addAction(QStringLiteral("Rename…"));
        const auto *remove = menu.addAction(QStringLiteral("Delete"));
        const auto *chosen = menu.exec(bookmarksList_->viewport()->mapToGlobal(point));
        if (chosen == rename || chosen == remove) editBookmark(id, chosen == remove);
    });
}

void ReaderWindow::togglePanel(QDockWidget *panel)
{
    auto *previousFocus = QApplication::focusWidget();
    const bool show = panel->isHidden();
    panel->setVisible(show);
    if (previousFocus && previousFocus->isVisible()) previousFocus->setFocus();
    else focusReader();
}

void ReaderWindow::updateBookmarksList()
{
    const auto *current = bookmarksList_->currentItem();
    const int selected = current ? current->data(Qt::UserRole).toInt() : -1;
    bookmarksList_->clear();
    for (const auto &mark : annotations_.bookmarks) {
        const auto page = QStringLiteral("Page %1").arg(mark.page + 1);
        const auto title = mark.name.isEmpty() ? page : QStringLiteral("%1 (%2)").arg(mark.name, page);
        auto *item = new QListWidgetItem(QStringLiteral("%1: %2").arg(mark.id).arg(title), bookmarksList_);
        item->setData(Qt::UserRole, mark.id);
        if (mark.id == selected) bookmarksList_->setCurrentItem(item);
    }
    if (!bookmarksList_->currentItem() && bookmarksList_->count() > 0) bookmarksList_->setCurrentRow(0);
}

Bookmark *ReaderWindow::bookmarkById(int id)
{
    auto &bookmarks = annotations_.bookmarks;
    const auto found = std::find_if(bookmarks.begin(), bookmarks.end(), [id](const Bookmark &mark) { return mark.id == id; });
    return found == bookmarks.end() ? nullptr : &*found;
}

void ReaderWindow::jumpToBookmark(int id)
{
    if (const auto *mark = bookmarkById(id)) view_->goToBookmark(mark->page, mark->position);
}

void ReaderWindow::editBookmark(int id, bool remove)
{
    if (!annotationsWritable_) return;
    auto *mark = bookmarkById(id);
    if (!mark) return;
    if (remove) {
        annotations_.bookmarks.removeIf([id](const Bookmark &bookmark) { return bookmark.id == id; });
    } else {
        bool accepted = false;
        const auto name = QInputDialog::getText(this, QStringLiteral("Rename bookmark"),
            QStringLiteral("Name"), QLineEdit::Normal, mark->name, &accepted).trimmed();
        if (!accepted || name == mark->name) return;
        mark->name = name;
    }
    updateBookmarksList();
    dirty_ = true;
    saveAnnotations();
}

void ReaderWindow::promptBookmark()
{
    if (document_.pageCount() == 0) return;
    if (!annotationsWritable_) {
        statusBar()->showMessage(QStringLiteral("The bookmark file is protected."), 4000);
        return;
    }
    annotationMenu_->hide();
    QDialog dialog(this);
    dialog.setObjectName("addBookmarkDialog");
    dialog.setWindowTitle(QStringLiteral("Add bookmark"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *title = new QLineEdit(&dialog);
    title->setObjectName("bookmarkTitle");
    title->setMinimumWidth(320);
    title->setAccessibleName(QStringLiteral("Bookmark title"));
    title->setPlaceholderText(QStringLiteral("Title (optional)"));
    layout->addWidget(title);
    connect(title, &QLineEdit::returnPressed, &dialog, &QDialog::accept);
    title->setFocus();
    if (dialog.exec() == QDialog::Accepted && !addBookmark(title->text()))
        statusBar()->showMessage(QStringLiteral("No more bookmark numbers are available."), 4000);
    focusReader();
}

bool ReaderWindow::addBookmark(const QString &name)
{
    if (annotations_.nextBookmarkId == std::numeric_limits<int>::max()) return false;
    const int id = annotations_.nextBookmarkId++;
    annotations_.bookmarks.append({id, page_, view_->bookmarkPosition(page_), name.trimmed()});
    updateBookmarksList();
    dirty_ = true;
    if (saveAnnotations()) statusBar()->showMessage(QStringLiteral("Bookmark %1 saved.").arg(annotations_.bookmarks.last().id), 3000);
    return true;
}

bool ReaderWindow::executeBookmarkCommand(const QString &name, const QString &argument)
{
    const bool create = name == "b" || name == "bookmark";
    const bool jump = name == "gb" || name == "gbookmark";
    const bool remove = name == "db" || name == "dbookmark";
    const bool rename = name == "rb" || name == "rbookmark";
    if (!create && !jump && !remove && !rename) return false;
    if (document_.pageCount() == 0) {
        commandError(QStringLiteral("Open a PDF to use bookmarks."));
    } else if (!jump && !annotationsWritable_) {
        commandError(QStringLiteral("The bookmark file is protected."));
    } else if (create) {
        if (!addBookmark(argument)) {
            commandError(QStringLiteral("No more bookmark numbers are available."));
            return true;
        }
        command_->hide();
        view_->setFocus();
    } else if (jump && argument.isEmpty()) {
        command_->hide();
        bookmarksDock_->show();
        bookmarksList_->setFocus();
    } else {
        const int id = argument.toInt();
        if (!bookmarkById(id)) {
            commandError(QStringLiteral("Enter an existing bookmark number."));
            return true;
        }
        command_->hide();
        if (jump) jumpToBookmark(id);
        else {
            editBookmark(id, remove);
            view_->setFocus();
        }
    }
    return true;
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
        position_->setText(QStringLiteral("Open a PDF with o or :open · :help for help"));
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
        statusBar()->showMessage(QStringLiteral("Open a PDF before saving annotations."));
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
        statusBar()->showMessage(QStringLiteral("Could not save annotations. ") + error + QStringLiteral(" — Press Ctrl+S or use :write to retry."));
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

void ReaderWindow::commandError(const QString &message)
{
    position_->setText(message);
    command_->selectAll();
}

void ReaderWindow::beginFind()
{
    if (document_.pageCount() == 0) return;
    stopFind();
    findMode_ = true;
    findInput_->show();
    findInput_->setFocus();
    findInput_->selectAll();
}

void ReaderWindow::submitFind()
{
    const auto query = findInput_->text().trimmed();
    findInput_->hide();
    view_->setFocus();
    if (query.isEmpty()) {
        stopFind();
        return;
    }
    findInput_->setText(query);
    findStartPage_ = view_->currentPage();
    nextFindPage_ = 0;
    findStatus_->setText(QStringLiteral("Searching… · Esc to cancel"));
    findStatus_->show();
    findTimer_.start(0);
}

void ReaderWindow::scanFindPage()
{
    const int count = document_.pageCount();
    const int page = (findStartPage_ + nextFindPage_) % count;
    const bool first = findMatches_.isEmpty();
    for (const auto &bounds : document_.findText(page, findInput_->text()))
        findMatches_.append({page, bounds});
    ++nextFindPage_;
    if (first && !findMatches_.isEmpty()) {
        findMatch_ = 0;
        if (page == findStartPage_) {
            const double top = view_->bookmarkPosition(page).y();
            const auto visible = std::find_if(findMatches_.cbegin(), findMatches_.cend(),
                [top](const FindMatch &match) { return match.bounds.bottom() >= top; });
            if (visible != findMatches_.cend()) findMatch_ = visible - findMatches_.cbegin();
        }
        showFindMatch();
    }
    if (nextFindPage_ < count) {
        if (findMatch_ >= 0)
            findStatus_->setText(QStringLiteral("Match %1 of %2 found so far · n/p · Esc")
                .arg(findMatch_ + 1).arg(findMatches_.size()));
        findTimer_.start(0);
    } else if (findMatches_.isEmpty()) {
        findStatus_->setText(QStringLiteral("No matches · / to search again · Esc to exit"));
    } else {
        const auto split = std::find_if(findMatches_.begin(), findMatches_.end(),
            [this](const FindMatch &match) { return match.page < findStartPage_; });
        const auto offset = split - findMatches_.begin();
        std::rotate(findMatches_.begin(), split, findMatches_.end());
        findMatch_ = (findMatch_ + findMatches_.size() - offset) % findMatches_.size();
        findStatus_->setText(QStringLiteral("Match %1 of %2 · n/p · Esc")
            .arg(findMatch_ + 1).arg(findMatches_.size()));
    }
}

void ReaderWindow::moveFindMatch(int direction)
{
    if (findMatch_ < 0) return;
    const auto count = findMatches_.size();
    findMatch_ = (findMatch_ + direction + count) % count;
    showFindMatch();
}

void ReaderWindow::showFindMatch()
{
    const auto &match = findMatches_[findMatch_];
    view_->revealSearchMatch(match.page, match.bounds);
    const auto label = nextFindPage_ < document_.pageCount()
        ? QStringLiteral("Match %1 of %2 found so far · n/p · Esc")
        : QStringLiteral("Match %1 of %2 · n/p · Esc");
    findStatus_->setText(label.arg(findMatch_ + 1).arg(findMatches_.size()));
}

void ReaderWindow::stopFind()
{
    findTimer_.stop();
    findMode_ = false;
    findMatches_.clear();
    findMatch_ = -1;
    findInput_->hide();
    findStatus_->hide();
    view_->clearSearchHighlight();
}

void ReaderWindow::showChapterList()
{
    if (chapters_.isEmpty()) {
        commandError(QStringLiteral("This PDF has no navigable chapters."));
        return;
    }
    command_->hide();
    QDialog dialog(this);
    dialog.setObjectName("chapterDialog");
    dialog.setWindowTitle(QStringLiteral("Chapters"));
    dialog.resize(520, 360);
    auto *layout = new QVBoxLayout(&dialog);
    auto *list = new QListWidget(&dialog);
    list->setObjectName("chapterList");
    int current = 0;
    int currentStart = -1;
    for (int i = 0; i < chapters_.size(); ++i) {
        const auto &chapter = chapters_[i];
        list->addItem(QStringLiteral("%1: %2 — page %3").arg(i + 1).arg(chapter.title).arg(chapter.page + 1));
        if (chapter.page <= page_ && chapter.page > currentStart) {
            current = i;
            currentStart = chapter.page;
        }
    }
    list->setCurrentRow(current);
    layout->addWidget(list);
    auto *status = new QLabel(&dialog);
    status->hide();
    layout->addWidget(status);
    connect(list, &QListWidget::currentItemChanged, status, &QWidget::hide);
    addPickerIndex(dialog, layout, list, status, QStringLiteral("chapterIndex"));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Open | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(list, &QListWidget::itemActivated, &dialog, &QDialog::accept);
    list->setFocus();
    if (dialog.exec() == QDialog::Accepted && list->currentRow() >= 0)
        showPage(chapters_[list->currentRow()].page);
    else scroll_->setFocus();
}

bool ReaderWindow::moveChapter(bool forward)
{
    if (chapters_.isEmpty()) {
        position_->setText(QStringLiteral("This PDF has no navigable chapters."));
        return false;
    }
    int destination = -1;
    for (const auto &chapter : chapters_) {
        // Find the closest chapter start in the requested direction. Duplicate
        // or out-of-order outline destinations must not cause navigation loops.
        if (forward && chapter.page > page_ && (destination < 0 || chapter.page < destination))
            destination = chapter.page;
        if (!forward && chapter.page < page_ && chapter.page > destination)
            destination = chapter.page;
    }
    if (destination < 0) {
        position_->setText(forward ? QStringLiteral("No next chapter.") : QStringLiteral("No previous chapter."));
        return false;
    }
    showPage(destination);
    return true;
}

void ReaderWindow::completeCommand()
{
    const QString text = command_->text();
    if (command_->cursorPosition() != text.size()) return;
    static const QRegularExpression openInput(QStringLiteral(R"(^\s*:?\s*(?:open|o)\s+(.*)$)"));
    const auto pathMatch = openInput.match(text);
    if (pathMatch.hasMatch()) {
        completeOpenPath(text, pathMatch.capturedStart(1));
        return;
    }

    static const QRegularExpression input(
        QStringLiteral(R"(^(\s*:?\s*)(\S*)(?:(\s+)(\S*))?$)"));
    const auto match = input.match(text);
    if (!match.hasMatch()) return;
    const bool completingArgument = match.capturedStart(3) >= 0;
    QStringList candidates;
    if (!completingArgument) {
        candidates = {"bookmark", "bookmarks", "chapter", "dbookmark", "double", "gbookmark", "help", "open", "outline", "page", "quit",
            "recents", "restore", "rotate", "rbookmark", "save", "single", "tab", "tabclose", "tabs", "theme", "wq", "write",
            "zoom", "b", "c", "db", "gb", "h", "o", "p", "q", "rb", "s", "t", "w", "z"};
    } else {
        const auto name = match.captured(2);
        if (name == "rotate") candidates = {"right", "left"};
        else if (name == "theme" || name == "t") candidates = ReadingModes;
        else if (name == "chapter" || name == "c") candidates = {"next", "prev"};
    }
    const qsizetype start = match.capturedStart(completingArgument ? 4 : 2);
    const bool cycling = completionPrefixEnd_ >= start;
    const qsizetype end = cycling ? completionPrefixEnd_ : text.size();
    const auto prefix = text.mid(start, end - start);
    candidates.removeIf([&prefix](const QString &candidate) {
        return !candidate.startsWith(prefix);
    });
    if (candidates.isEmpty()) return;

    const auto current = candidates.indexOf(text.mid(start));
    const auto &completion = candidates[(current + 1) % candidates.size()];
    command_->setText(text.left(start) + completion);
    completionPrefixEnd_ = end;
}

void ReaderWindow::completeOpenPath(const QString &text, qsizetype start)
{
    const bool cycling = completionPrefixEnd_ >= start;
    const auto end = cycling ? completionPrefixEnd_ : text.size();
    const auto argument = text.mid(start, end - start);
    const auto quote = pathQuote(argument);
    const auto path = QDir::fromNativeSeparators(unquotedPath(argument));
    const QString openingQuote = quote.isNull() ? QString{} : QString(quote);
    if (path == "~") {
        command_->setText(text.left(start) + openingQuote + "~/");
        return;
    }

    const qsizetype filenameStart = path.lastIndexOf('/') + 1;
    const auto directory = path.left(filenameStart);
    const auto prefix = path.mid(filenameStart);
    auto filters = QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot;
    if (prefix.startsWith('.')) filters |= QDir::Hidden;
    const QDir parent(directory.isEmpty() ? QDir::currentPath() : expandHome(directory));
    QStringList candidates;
    for (const auto &file : parent.entryInfoList(filters, QDir::DirsFirst | QDir::Name)) {
        const auto name = file.fileName();
        if (!name.startsWith(prefix) || (!file.isDir() && !name.endsWith(".pdf", Qt::CaseInsensitive))) continue;
        QString candidate = openingQuote + directory + name;
        if (file.isDir()) candidate += '/';
        else if (!quote.isNull()) candidate += quote;
        candidates.append(candidate);
    }
    if (candidates.isEmpty()) return;

    const auto current = cycling ? candidates.indexOf(text.mid(start)) : -1;
    const auto &completion = candidates[(current + 1) % candidates.size()];
    command_->setText(text.left(start) + completion);
    completionPrefixEnd_ = candidates.size() > 1 ? end : -1;
}

void ReaderWindow::executeCommand()
{
    QString value = command_->text().trimmed();
    if (value.startsWith(':')) value.remove(0, 1);
    value = value.trimmed();
    const qsizetype separator = value.indexOf(QRegularExpression("\\s"));
    const QString name = separator < 0 ? value : value.left(separator);
    const QString argument = separator < 0 ? QString{} : value.mid(separator).trimmed();
    if (tabs_ && name == "tabs") {
        if (!argument.isEmpty()) { commandError(QStringLiteral("Usage: :tabs")); return; }
        command_->hide();
        tabs_->toggleTabBar();
        focusReader();
        return;
    }
    if (name == "outline" || name == "bookmarks") {
        if (!argument.isEmpty()) { commandError(QStringLiteral("Usage: :%1").arg(name)); return; }
        if (document_.pageCount() == 0) { commandError(QStringLiteral("Open a PDF first.")); return; }
        auto *panel = name == "outline" ? outlineDock_ : bookmarksDock_;
        if (!panel->toggleViewAction()->isEnabled()) {
            commandError(QStringLiteral("This PDF has no outline."));
            return;
        }
        command_->hide();
        view_->setFocus();
        togglePanel(panel);
        return;
    }
    if (executeBookmarkCommand(name, argument)) return;
    if (tabs_ && name == "restore") {
        if (!argument.isEmpty()) { commandError(QStringLiteral("Usage: :restore")); return; }
        command_->hide();
        tabs_->restoreLastSession();
        return;
    }
    if (tabs_ && (name == "tab" || name == "tabclose")) {
        const bool closing = name == "tabclose";
        const int number = closing && argument.isEmpty() ? tabs_->currentTab() + 1 : argument.toInt();
        if (tabs_->tabCount() == 0) {
            commandError(QStringLiteral("No PDF tabs are open."));
            return;
        }
        if (number < 1 || number > tabs_->tabCount()) {
            commandError(QStringLiteral("Enter a tab number from 1 to %1.").arg(tabs_->tabCount()));
            return;
        }
        command_->hide();
        if (closing) tabs_->closeTab(number - 1);
        else tabs_->selectTab(number - 1);
        return;
    }
    if (document_.pageCount() == 0 && welcomeRecentList_) {
        bool isNumber = false;
        const int number = value.toInt(&isNumber);
        if (isNumber) {
            const int first = firstListNumber(welcomeRecentList_);
            const int last = first + welcomeRecentList_->count() - 1;
            if (number < first || number > last) {
                commandError(QStringLiteral("Enter a number from %1 to %2.").arg(first).arg(last));
                return;
            }
            command_->hide();
            welcomeRecentList_->setFocus();
            activateListNumber(welcomeRecentList_, number);
            if (document_.pageCount() == 0) updateStatus();
            return;
        }
    }
    if (name == "z" || name == "zoom") {
        if (document_.pageCount() == 0) { commandError(QStringLiteral("Open a PDF first.")); return; }
        QString percentage = argument;
        if (percentage.startsWith('%')) percentage.remove(0, 1);
        else if (percentage.endsWith('%')) percentage.chop(1);
        bool valid = false;
        const int value = percentage.toInt(&valid);
        const int minimum = qRound(DocumentView::MinimumZoom * 100);
        const int maximum = qRound(DocumentView::MaximumZoom * 100);
        if (!valid || value < minimum || value > maximum) {
            commandError(QStringLiteral("Enter a zoom percentage from %1 to %2.").arg(minimum).arg(maximum));
            return;
        }
        command_->hide();
        setZoom(value / 100.0);
        view_->setFocus();
        return;
    }
    if (name == "rotate") {
        if (!argument.isEmpty() && argument != "right" && argument != "left") {
            commandError(QStringLiteral("Usage: :rotate [right|left]"));
            return;
        }
        command_->hide();
        view_->rotatePages(argument == "left" ? -1 : 1);
        if (document_.pageCount() > 0) view_->setFocus();
        return;
    }
    if (name == "single" || name == "double") {
        if (!argument.isEmpty()) {
            commandError(QStringLiteral("Usage: :single or :double"));
            return;
        }
        command_->hide();
        twoPageAction_->setChecked(name == "double");
        if (document_.pageCount() > 0) view_->setFocus();
        return;
    }
    if (name == "recents") {
        if (!argument.isEmpty()) { commandError(QStringLiteral("Usage: :recents")); return; }
        command_->hide();
        recentsAction_->trigger();
        return;
    }
    if (name == "o" || name == "open") {
        if (argument.isEmpty()) {
            command_->hide();
            openFilePicker();
            return;
        }
        auto path = QDir::fromNativeSeparators(unquotedPath(argument));
        const auto resolved = expandHome(path);
        if (QFileInfo(resolved).isDir()) {
            if (!path.endsWith('/')) path += '/';
            const auto quote = pathQuote(argument);
            const QString openingQuote = quote.isNull() ? QString{} : QString(quote);
            command_->setText(QStringLiteral(":%1 %2%3").arg(name, openingQuote, path));
            completionPrefixEnd_ = -1;
            return;
        }
        if (openDocument(resolved)) {
            command_->hide();
            if (!tabs_ || tabs_->isCurrent(this)) focusReader();
        }
        return;
    }
    if (name == "s" || name == "save" || name == "w" || name == "write" || name == "wq") {
        if (!argument.isEmpty()) {
            commandError(QStringLiteral("Usage: :save, :write or :wq (no path)."));
            return;
        }
        if (!saveAnnotations(true)) {
            command_->selectAll();
            return;
        }
        command_->hide();
        if (name == "wq") window()->close();
        else statusBar()->showMessage(QStringLiteral("Annotations saved."), 3000);
        return;
    }
    if (name == "q" || name == "quit") {
        if (!argument.isEmpty()) { commandError(QStringLiteral("Usage: :q or :quit")); return; }
        command_->hide();
        window()->close();
        return;
    }
    if (name == "h" || name == "help") {
        command_->hide();
        helpAction_->trigger();
        return;
    }
    if (name == "t" || name == "theme") {
        const int theme = ReadingModes.indexOf(argument);
        if (!argument.isEmpty() && theme < 0) {
            commandError(QStringLiteral("Reading modes: light, dark, sepia, burgundy."));
            return;
        }
        command_->hide();
        applyTheme(argument.isEmpty() ? (readingTheme_ + 1) % 4 : theme);
        return;
    }
    if (name == "c" || name == "chapter") {
        if (argument.isEmpty()) {
            showChapterList();
            return;
        }
        if (argument == "next" || argument == "prev") {
            if (moveChapter(argument == "next")) command_->hide();
            else command_->selectAll();
            return;
        }
        bool valid;
        const int chapter = argument.toInt(&valid);
        if (!valid || chapter < 1 || chapter > chapters_.size()) {
            commandError(chapters_.isEmpty() ? QStringLiteral("This PDF has no navigable chapters.") :
                QStringLiteral("Invalid chapter. Enter a number from 1 to %1.").arg(chapters_.size()));
            return;
        }
        command_->hide();
        showPage(chapters_[chapter - 1].page);
        return;
    }
    if (name == "p" || name == "page") value = argument;
    if (value.startsWith('#')) value.remove(0, 1);
    bool valid;
    const int page = value.toInt(&valid);
    if (!valid || page < 1 || page > document_.pageCount()) {
        commandError(QStringLiteral("Invalid page. Enter a number from 1 to %1.").arg(document_.pageCount()));
        return;
    }
    command_->hide();
    showPage(page - 1);
}

bool ReaderWindow::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() != QEvent::KeyPress)
        return QMainWindow::eventFilter(object, event);
    auto *key = static_cast<QKeyEvent *>(event);
    const bool secondQuote = pendingQuote_;
    if (key->key() != Qt::Key_Shift) pendingQuote_ = false;
    auto *focus = QApplication::focusWidget();
    auto *textEdit = qobject_cast<QTextEdit *>(focus);
    const bool editing = qobject_cast<QLineEdit *>(object) || qobject_cast<QLineEdit *>(focus) ||
        (textEdit && !textEdit->isReadOnly());
    const bool modified = key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    const auto text = key->text();
    const int arrow = modified || key->modifiers().testFlag(Qt::ShiftModifier) ? 0 : navigationArrow(text);
    const bool escape = key->key() == Qt::Key_Escape;
    const bool closeWithX = !modified && text == "x" && !key->isAutoRepeat();
    if (auto *popup = QApplication::activePopupWidget()) {
        bool owned = false;
        for (auto *parent = static_cast<QObject *>(popup); parent; parent = parent->parent()) {
            if (parent == this) { owned = true; break; }
        }
        if (!owned) return false;
        if ((closeWithX && !editing) || (escape && popup == annotationMenu_)) {
            popup->close();
            return true;
        }
        if (popup == annotationMenu_) {
            if (arrow) {
                moveToolboxFocus(qobject_cast<QGridLayout *>(annotationMenu_->findChild<QFrame *>("annotationToolbox")->layout()), arrow);
                return true;
            }
            if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
                if (auto *button = qobject_cast<QToolButton *>(focus)) { button->click(); return true; }
                if (auto *combo = qobject_cast<QComboBox *>(focus)) { combo->showPopup(); return true; }
            }
        } else if (arrow && !editing) {
            sendNavigationArrow(qobject_cast<QMenu *>(popup) || !focus ? popup : focus, arrow);
            return true;
        }
        return false;
    }
    if (auto *modal = QApplication::activeModalWidget()) {
        if (modal->parentWidget() == this) {
            if (auto *picker = dynamic_cast<PdfPicker *>(modal); picker && !modified &&
                picker->handleKey(key->key(), editing ? 0 : arrow, focus))
                return true;
            const bool recent = modal->objectName() == "recentFilesDialog";
            const bool chapters = modal->objectName() == "chapterDialog";
            if (recent || chapters) {
                auto *list = modal->findChild<QListWidget *>(recent ? "recentFilesList" : "chapterList");
                auto *index = modal->findChild<QLineEdit *>(recent ? "recentFileIndex" : "chapterIndex");
                if (escape && index->isVisible()) {
                    index->hide();
                    modal->findChild<QLabel *>("pickerStatus")->hide();
                    list->setFocus();
                    return true;
                }
                if (!editing && !modified) {
                    if (handleNumberedNavigation(list, text)) return true;
                    if (text == ":" && list->count() > 0) {
                        index->clear();
                        index->show();
                        index->setFocus();
                        return true;
                    }
                }
            }
            if (closeWithX && !editing) {
                modal->close();
                return true;
            }
            if (arrow && !editing) {
                if (auto *guide = modal->findChild<QTextBrowser *>()) {
                    sendNavigationArrow(guide, arrow);
                    return true;
                }
            }
        }
        return QMainWindow::eventFilter(object, event);
    }
    if (!window()->isActiveWindow() || (tabs_ && !tabs_->isCurrent(this)))
        return QMainWindow::eventFilter(object, event);
    auto *focusedPanel = focus == outlineTree_ || focus == outlineTree_->viewport() ? outlineDock_ :
        focus == bookmarksList_ || focus == bookmarksList_->viewport() ? bookmarksDock_ : nullptr;
    if (focusedPanel && (escape || closeWithX)) {
        if (closeWithX) focusedPanel->hide();
        view_->setFocus();
        return true;
    }
    if (escape && command_->isVisible()) {
        command_->hide();
        updateStatus();
        focusReader();
        return true;
    }
    if (escape && findMode_) {
        stopFind();
        focusReader();
        return true;
    }
    if (escape && !view_->selectedText().isEmpty()) {
        view_->clearTextSelection();
        return true;
    }
    if (escape) {
        annotationMenu_->hide();
        command_->hide();
        stopFind();
        view_->clearTextSelection();
        navigateAction_->trigger();
        pendingG_.invalidate();
        if (document_.pageCount() > 0) scroll_->setFocus();
        return true;
    }
    if (document_.pageCount() > 0 && key->key() == Qt::Key_Tab && key->modifiers() == Qt::ControlModifier) {
        togglePanel(bookmarksDock_);
        return true;
    }
    const auto modifiers = key->modifiers() & ~Qt::KeypadModifier;
    if (!editing && document_.pageCount() > 0 && modifiers == Qt::ControlModifier &&
        key->key() >= Qt::Key_0 && key->key() <= Qt::Key_9) {
        const int digit = key->key() - Qt::Key_0;
        jumpToBookmark(digit == 0 ? 10 : digit);
        return true;
    }
    if (tabs_) {
        if (modifiers == Qt::AltModifier && key->key() >= Qt::Key_0 && key->key() <= Qt::Key_9) {
            const int digit = key->key() - Qt::Key_0;
            tabs_->selectTab(digit == 0 ? 9 : digit - 1);
            return true;
        }
        if (!modified && (key->key() == Qt::Key_Backtab ||
                (key->key() == Qt::Key_Tab && modifiers == Qt::ShiftModifier))) {
            if (!key->isAutoRepeat()) tabs_->toggleTabBar();
            return true;
        }
    }
    if (object == command_ && key->key() == Qt::Key_Tab && key->modifiers() == Qt::NoModifier) {
        completeCommand();
        return true;
    }
    if (editing || modified) return false;
    if (text == "'" && !focusedPanel && document_.pageCount() > 0) {
        if (!key->isAutoRepeat()) {
            pendingQuote_ = !secondQuote;
            if (secondQuote) view_->toggleJumpPosition();
        }
        return true;
    }
    if (focusedPanel && arrow) {
        if (focusedPanel == outlineDock_ || arrow == Qt::Key_Up || arrow == Qt::Key_Down)
            sendNavigationArrow(focusedPanel->widget(), arrow);
        return true;
    }
    if (tabs_ && (text == "X" ||
            (key->key() == Qt::Key_X && key->modifiers().testFlag(Qt::ShiftModifier)))) {
        if (!key->isAutoRepeat()) tabs_->reopenClosedTab();
        return true;
    }
    if (tabs_ && key->text() == "x" && tabs_->tabCount() > 0) {
        if (!key->isAutoRepeat()) tabs_->closeTab(tabs_->currentTab());
        return true;
    }
    if (welcomeRecentList_ && welcomeRecentList_->isVisible() && handleNumberedNavigation(welcomeRecentList_, key->text()))
        return true;
    // Check shifted keys before lowercase commands. Some platforms deliver
    // lowercase event text with Shift, so also inspect the physical key code.
    const auto uppercase = [key, &text](int code, const QString &letter) {
        return text == letter || (key->key() == code && key->modifiers().testFlag(Qt::ShiftModifier));
    };
    if (uppercase(Qt::Key_J, "J") || uppercase(Qt::Key_K, "K")) {
        pendingG_.invalidate();
        showPage(page_ + (uppercase(Qt::Key_J, "J") ? 1 : -1));
        return true;
    }
    if (uppercase(Qt::Key_H, "H") || uppercase(Qt::Key_L, "L")) {
        pendingG_.invalidate();
        moveChapter(uppercase(Qt::Key_L, "L"));
        return true;
    }
    if (uppercase(Qt::Key_G, "G")) {
        pendingG_.invalidate();
        showPage(document_.pageCount() - 1, true);
        return true;
    }
    if (text == "g") {
        if (pendingG_.isValid() && pendingG_.elapsed() < 800) { showPage(0); pendingG_.invalidate(); }
        else pendingG_.start();
        return true;
    }
    pendingG_.invalidate();
    if (text == "/") beginFind();
    else if (findMode_ && (text == "n" || text == "p")) moveFindMatch(text == "n" ? 1 : -1);
    else if (text == "j") scrollVertical(48);
    else if (text == "k") scrollVertical(-48);
    else if (text == "d") scrollVertical(scroll_->viewport()->height() / 2);
    else if (text == "u") scrollVertical(-scroll_->viewport()->height() / 2);
    else if (text == "h") scroll_->horizontalScrollBar()->setValue(scroll_->horizontalScrollBar()->value() - 48);
    else if (text == "l") scroll_->horizontalScrollBar()->setValue(scroll_->horizontalScrollBar()->value() + 48);
    else if (text == ":") { command_->setText(":"); command_->show(); command_->setFocus(); }
    else if (text == "+" || text == "=") setZoom(zoom_ + DocumentView::ZoomStep);
    else if (text == "-") setZoom(zoom_ - DocumentView::ZoomStep);
    else if (text == "1" || text == "2") twoPageAction_->setChecked(text == "2");
    else if (uppercase(Qt::Key_R, "R")) view_->rotatePages(-1);
    else if (text == "r") view_->rotatePages(1);
    else if (text == "a") showAnnotationTools(scroll_->viewport()->mapToGlobal(scroll_->viewport()->rect().center()));
    else if (text == "o") { if (!key->isAutoRepeat()) openFilePicker(); }
    else if (text == "b") { if (!key->isAutoRepeat()) promptBookmark(); }
    else if (text == "t") applyTheme((readingTheme_ + 1) % 4);
    else if (key->key() == Qt::Key_Tab) {
        if (document_.pageCount() == 0) return false;
        if (outlineDock_->toggleViewAction()->isEnabled())
            togglePanel(outlineDock_);
    }
    else if (text == "?") {
        helpAction_->trigger();
    } else return false;
    return true;
}
