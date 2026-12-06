#include "reader_window.h"
#include "reader_popups.h"
#include "reader_search.h"
#include "tabbed_reader_window.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDockWidget>
#include <QFrame>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QLabel>
#include <QMenu>
#include <QScrollBar>
#include <QTextBrowser>
#include <QToolButton>
#include <QTreeWidget>
#include <QStatusBar>
using namespace ReaderPopups;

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
            if (modal->property("numberedPicker").toBool()) {
                auto *list = modal->findChild<QListWidget *>();
                auto *index = modal->findChild<QLineEdit *>();
                if (escape && index->isVisible()) {
                    index->hide();
                    modal->findChild<QLabel *>("pickerStatus")->hide();
                    list->setFocus();
                    return true;
                }
                if (!editing && !modified) {
                    if (handleNumberedNavigation(list, text)) return true;
                    if (text == "g" && list->count() > 0) {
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
    if (escape && !pendingPrefix_.isNull()) {
        clearPrefix();
        return true;
    }
    if (focusedPanel && (escape || closeWithX)) {
        if (closeWithX) focusedPanel->hide();
        view_->setFocus();
        return true;
    }
    if (escape && bookmarkTitle_->isVisible()) {
        bookmarkTitle_->hide();
        bookmarkTitle_->clear();
        focusReader();
        return true;
    }
    if (escape && entry_->isVisible()) {
        statusBar()->clearMessage();
        finishEntry();
        return true;
    }
    if (escape && search_->isActive()) {
        search_->stop();
        focusReader();
        return true;
    }
    if (escape && !view_->selectedText().isEmpty()) {
        view_->clearTextSelection();
        return true;
    }
    if (escape) {
        annotationMenu_->hide();
        entry_->hide();
        search_->stop();
        view_->clearTextSelection();
        navigateAction_->trigger();
        clearPrefix();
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
        if (!editing && !modified && (key->key() == Qt::Key_Backtab ||
                (key->key() == Qt::Key_Tab && modifiers == Qt::ShiftModifier))) {
            if (!key->isAutoRepeat()) tabs_->toggleTabBar();
            return true;
        }
    }
    if (object == entry_ && key->key() == Qt::Key_Tab && key->modifiers() == Qt::NoModifier) {
        completeEntry();
        return true;
    }
    // Shift may report braces; Ctrl may report a control character instead of text.
    const bool leftBracket = key->key() == Qt::Key_BracketLeft || key->key() == Qt::Key_BraceLeft || text == "[" || text == "{";
    const bool rightBracket = key->key() == Qt::Key_BracketRight || key->key() == Qt::Key_BraceRight || text == "]" || text == "}";
    if (!editing && pendingPrefix_.isNull() && (leftBracket || rightBracket) &&
        (modifiers == Qt::NoModifier || modifiers == Qt::ShiftModifier || modifiers == Qt::ControlModifier)) {
        const auto control = modifiers == Qt::ControlModifier ? FilterControl::Saturation :
            (modifiers == Qt::ShiftModifier || key->key() == Qt::Key_BraceLeft || key->key() == Qt::Key_BraceRight)
                ? FilterControl::Contrast : FilterControl::Intensity;
        adjustFilter(control, leftBracket ? -10 : 10);
        return true;
    }
    if (editing || modified) return false;
    if (!pendingPrefix_.isNull() && key->key() != Qt::Key_Shift) {
        if (key->isAutoRepeat()) return true;
        const auto continuation = key->key() == Qt::Key_Z && key->modifiers().testFlag(Qt::ShiftModifier)
            ? QStringLiteral("Z") : text;
        return handlePrefix(continuation);
    }
    if (focusedPanel == bookmarksDock_ && (text == "r" || text == "d")) {
        if (const auto *item = bookmarksList_->currentItem()) editBookmark(item->data(Qt::UserRole).toInt(), text == "d");
        return true;
    }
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
    if (key->key() == Qt::Key_Space && !focusedPanel && document_.pageCount() > 0) {
        clearPrefix();
        showPage(page_ + (key->modifiers().testFlag(Qt::ShiftModifier) ? -1 : 1));
        return true;
    }
    if (uppercase(Qt::Key_J, "J") || uppercase(Qt::Key_K, "K")) {
        clearPrefix();
        moveSection(uppercase(Qt::Key_J, "J"));
        return true;
    }
    if (uppercase(Qt::Key_H, "H") || uppercase(Qt::Key_L, "L")) {
        clearPrefix();
        moveChapter(uppercase(Qt::Key_L, "L"));
        return true;
    }
    if (uppercase(Qt::Key_G, "G")) {
        clearPrefix();
        showPage(document_.pageCount() - 1, true);
        return true;
    }
    if (text == "g" || text == "f" || uppercase(Qt::Key_Z, "Z")) {
        if (!key->isAutoRepeat()) startPrefix(uppercase(Qt::Key_Z, "Z") ? QChar('Z') : text.front());
        return true;
    }
    if (text == "/") beginFind();
    else if (search_->isActive() && (text == "n" || text == "p")) search_->moveMatch(text == "n" ? 1 : -1);
    else if (text == "j") scrollVertical(48);
    else if (text == "k") scrollVertical(-48);
    else if (text == "d") scrollVertical(scroll_->viewport()->height() / 2);
    else if (text == "u") scrollVertical(-scroll_->viewport()->height() / 2);
    else if (text == "h") scroll_->horizontalScrollBar()->setValue(scroll_->horizontalScrollBar()->value() - 48);
    else if (text == "l") scroll_->horizontalScrollBar()->setValue(scroll_->horizontalScrollBar()->value() + 48);
    else if (text == "+" || text == "=") setZoom(zoom_ + DocumentView::ZoomStep);
    else if (text == "-") setZoom(zoom_ - DocumentView::ZoomStep);
    else if (text == "1" || text == "2") twoPageAction_->setChecked(text == "2");
    else if (uppercase(Qt::Key_R, "R")) view_->rotatePages(-1);
    else if (text == "r") view_->rotatePages(1);
    else if (text == "a") showAnnotationTools(scroll_->viewport()->mapToGlobal(scroll_->viewport()->rect().center()));
    else if (text == "o") { if (!key->isAutoRepeat()) beginEntry(Entry::Open); }
    else if (text == "z") beginEntry(Entry::Zoom);
    else if (text == "q") { if (!key->isAutoRepeat()) window()->close(); }
    else if (text == "b") { if (!key->isAutoRepeat()) promptBookmark(); }
    else if (uppercase(Qt::Key_T, "T")) beginEntry(Entry::Theme);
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

void ReaderWindow::focusReader()
{
    clearPrefix();
    pendingQuote_ = false;
    if (bookmarkTitle_->isVisible()) bookmarkTitle_->setFocus();
    else if (entry_->isVisible()) entry_->setFocus();
    else if (search_->input()->isVisible()) search_->input()->setFocus();
    else if (document_.pageCount() > 0) view_->setFocus();
    else if (welcomeRecentList_) welcomeRecentList_->setFocus();
}
