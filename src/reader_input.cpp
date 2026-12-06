#include "reader_window.h"
#include "link_hints.h"
#include "prompt_bar.h"
#include "reader_panels.h"
#include "reader_popups.h"
#include "reader_search.h"
#include "tabbed_reader_window.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QStatusBar>
#include <QTextBrowser>
#include <QTextEdit>
#include <QToolButton>
using namespace ReaderPopups;

// Decides who gets a key press, in this order: an open popup or dialog, Esc,
// a focused side panel, the start screen list, and finally the keymap.
bool ReaderWindow::handleKey(QObject *receiver, QKeyEvent *key)
{
    auto *focus = QApplication::focusWidget();
    auto *textEdit = qobject_cast<QTextEdit *>(focus);
    const bool editing = qobject_cast<QLineEdit *>(receiver) || qobject_cast<QLineEdit *>(focus) ||
        (textEdit && !textEdit->isReadOnly());
    const auto name = keyName(*key);
    // As in Vi, Ctrl+[ is Esc everywhere, including fields, lists and dialogs.
    if (name == "<C-[>") {
        QKeyEvent escapeKey(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(focus ? static_cast<QObject *>(focus) : receiver, &escapeKey);
        return true;
    }
    const bool escape = key->key() == Qt::Key_Escape;
    if (auto *popup = QApplication::activePopupWidget())
        return handlePopupKey(popup, name, escape, editing, key->isAutoRepeat());
    if (auto *dialog = QApplication::activeModalWidget())
        return dialog->parentWidget() == this && handleDialogKey(dialog, name, escape, editing);
    if (!window()->isActiveWindow() || !tabs_.isCurrent(this)) return false;
    if (hints_->isActive()) {
        if (!name.isEmpty()) hints_->handleKey(name);
        return !name.isEmpty();
    }
    if (escape) return handleEscape();
    if (name.isEmpty()) return false; // A modifier alone, which must not end a sequence.

    if (auto *panel = focusedPanel(); panel && !keymap_.isPending() && !editing) {
        if (name == "x" && !key->isAutoRepeat()) {
            panel->hide();
            view_->setFocus();
            return true;
        }
        if (panel->handleKey(name)) return true;
    }
    if (welcomeRecentList_ && welcomeRecentList_->isVisible() && !keymap_.isPending() && !editing &&
            handleNumberedNavigation(welcomeRecentList_, name))
        return true;

    const auto pendingKeys = keymap_.pendingKeys();
    const auto press = keymap_.press(name, {document_.pageCount() > 0, editing, key->isAutoRepeat()});
    switch (press.result) {
    case Keymap::Result::Unbound:
        return false;
    case Keymap::Result::Pending:
        statusBar()->showMessage(keymap_.pendingHint());
        return true;
    case Keymap::Result::Invalid:
        statusBar()->showMessage(QStringLiteral("Unknown keys: %1%2").arg(pendingKeys, name), 3000);
        return true;
    case Keymap::Result::Handled:
        if (!pendingKeys.isEmpty() && !keymap_.isPending()) statusBar()->clearMessage();
        if (press.action) press.action();
        return true;
    }
    return false;
}

void ReaderWindow::handleKeyRelease(QKeyEvent *key)
{
    // Holding a key also sends repeated releases; only the last one ends the hold.
    if (!key->isAutoRepeat() && !keyName(*key).isEmpty()) view_->releaseScroll();
}

bool ReaderWindow::handlePopupKey(QWidget *popup, const QString &key, bool escape, bool editing, bool autoRepeat)
{
    bool owned = false;
    for (auto *parent = static_cast<QObject *>(popup); parent; parent = parent->parent()) {
        if (parent == this) { owned = true; break; }
    }
    if (!owned) return false;
    // A held x from closing a tab must not also close the popup.
    if ((key == "x" && !editing && !autoRepeat) || (escape && popup == annotationMenu_)) {
        popup->close();
        return true;
    }
    auto *focus = QApplication::focusWidget();
    const int arrow = navigationArrow(key);
    if (popup == annotationMenu_) {
        if (arrow) {
            auto *toolbox = annotationMenu_->findChild<QFrame *>("annotationToolbox");
            moveToolboxFocus(qobject_cast<QGridLayout *>(toolbox->layout()), arrow);
            return true;
        }
        if (key == "<CR>") {
            if (auto *button = qobject_cast<QToolButton *>(focus)) { button->click(); return true; }
            if (auto *combo = qobject_cast<QComboBox *>(focus)) { combo->showPopup(); return true; }
        }
    } else if (arrow && !editing) {
        sendNavigationArrow(qobject_cast<QMenu *>(popup) || !focus ? popup : focus, arrow);
        return true;
    }
    return false;
}

bool ReaderWindow::handleDialogKey(QWidget *dialog, const QString &key, bool escape, bool editing)
{
    // Numbered pickers: recent documents and links.
    if (dialog->property("numberedPicker").toBool()) {
        auto *list = dialog->findChild<QListWidget *>();
        auto *index = dialog->findChild<QLineEdit *>();
        if (escape && index->isVisible()) {
            index->hide();
            dialog->findChild<QLabel *>("pickerStatus")->hide();
            list->setFocus();
            return true;
        }
        if (!editing) {
            if (handleNumberedNavigation(list, key)) return true;
            if (key == "g" && list->count() > 0) {
                index->clear();
                index->show();
                index->setFocus();
                return true;
            }
        }
    }
    if (key == "x" && !editing) {
        dialog->close();
        return true;
    }
    if (const int arrow = navigationArrow(key); arrow && !editing) {
        if (auto *guide = dialog->findChild<QTextBrowser *>()) {
            sendNavigationArrow(guide, arrow);
            return true;
        }
    }
    return false;
}

// Esc undoes the innermost interaction only.
bool ReaderWindow::handleEscape()
{
    if (keymap_.isPending()) {
        cancelKeySequence();
    } else if (focusedPanel()) {
        view_->setFocus();
    } else if (prompt_->isActive()) {
        statusBar()->clearMessage();
        prompt_->finish();
    } else if (search_->isActive()) {
        search_->stop();
        focusReader();
    } else if (!view_->selectedText().isEmpty()) {
        view_->clearTextSelection();
    } else {
        annotationMenu_->hide();
        navigateAction_->trigger();
        if (document_.pageCount() > 0) view_->setFocus();
    }
    return true;
}

ReaderPanel *ReaderWindow::focusedPanel() const
{
    if (outline_->hasFocusWithin()) return outline_;
    if (bookmarks_->hasFocusWithin()) return bookmarks_;
    return nullptr;
}

void ReaderWindow::cancelKeySequence()
{
    if (!keymap_.isPending()) return;
    keymap_.cancel();
    statusBar()->clearMessage();
}

void ReaderWindow::focusReader()
{
    cancelKeySequence();
    if (prompt_->isActive()) prompt_->input()->setFocus();
    else if (search_->input()->isVisible()) search_->input()->setFocus();
    else if (document_.pageCount() > 0) view_->setFocus();
    else if (welcomeRecentList_) welcomeRecentList_->setFocus();
}
