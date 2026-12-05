#include "reader_window.h"
#include "reader_popups.h"
#include "tabbed_reader_window.h"
#include <QAbstractItemView>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QSettings>
#include <QStackedWidget>
#include <QVBoxLayout>
using namespace ReaderPopups;

namespace {
constexpr auto RecentFilesKey = "recentFiles";
constexpr int RecentFilesLimit = 15;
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

}

void ReaderWindow::openFilePicker()
{
    annotationMenu_->hide();
    DocumentPicker dialog(this, tabs_ != nullptr);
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
    auto *title = new QLabel(QStringLiteral("Recent documents"), panel);
    auto headingFont = title->font();
    headingFont.setBold(true);
    title->setFont(headingFont);
    content->addWidget(title);

    const auto paths = recentFiles();
    if (paths.isEmpty() && !canRestore) {
        content->addWidget(new QLabel(QStringLiteral("No recently opened documents."), panel));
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
    dialog.setWindowTitle(QStringLiteral("Recent documents"));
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
    status->setText(QStringLiteral("No recently opened documents."));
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
