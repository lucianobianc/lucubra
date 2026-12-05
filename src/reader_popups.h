#pragma once
#include <QFileDialog>

class QAbstractItemView;
class QGridLayout;
class QLabel;
class QListWidget;
class QVBoxLayout;

namespace ReaderPopups {
constexpr int RestoreSessionRole = Qt::UserRole + 1;
int firstListNumber(const QListWidget *list);
void activateListNumber(QListWidget *list, int number);
bool handleNumberedNavigation(QListWidget *list, const QString &text);
void addPickerIndex(QDialog &dialog, QVBoxLayout *layout, QListWidget *list,
    QLabel *status, const QString &name);
int navigationArrow(const QString &text);
void sendNavigationArrow(QWidget *target, int arrow);
void moveToolboxFocus(QGridLayout *layout, int arrow);

class DocumentPicker : public QFileDialog {
public:
    DocumentPicker(QWidget *parent, bool multiple);
    QAbstractItemView *fileView() const;
    bool handleKey(int key, int arrow, QWidget *focus);
};
}
