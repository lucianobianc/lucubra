#include "reader_popups.h"
#include "document.h"
#include <QAbstractItemView>
#include <QApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <limits>

namespace ReaderPopups {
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
    dialog.setProperty("numberedPicker", true);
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

DocumentPicker::DocumentPicker(QWidget *parent, bool multiple) : QFileDialog(parent)
{
    setOption(QFileDialog::DontUseNativeDialog);
    setWindowTitle(QStringLiteral("Open document"));
    setFileMode(multiple ? QFileDialog::ExistingFiles : QFileDialog::ExistingFile);
    setNameFilter(Document::supportsEpub()
        ? QStringLiteral("PDF and EPUB documents (*.pdf *.epub)")
        : QStringLiteral("PDF documents (*.pdf)"));
    if (auto *buttons = findChild<QDialogButtonBox *>()) buttons->hide();
}

QAbstractItemView *DocumentPicker::fileView() const
{
    return findChild<QAbstractItemView *>(viewMode() == QFileDialog::List ? "listView" : "treeView");
}

bool DocumentPicker::handleKey(int key, int arrow, QWidget *focus)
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
}
