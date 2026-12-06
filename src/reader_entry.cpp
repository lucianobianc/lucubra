#include "reader_window.h"
#include "reader_search.h"
#include "tabbed_reader_window.h"
#include <QAction>
#include <QDir>
#include <QDockWidget>
#include <QFileInfo>
#include <QLineEdit>
#include <QApplication>
#include <QStatusBar>

namespace {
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
        entry_->setText(text.left(start) + openingQuote + "~/");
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
        if (!name.startsWith(prefix) || (!file.isDir() && !Document::supportsFile(name))) continue;
        QString candidate = openingQuote + directory + name;
        if (file.isDir()) candidate += '/';
        else if (!quote.isNull()) candidate += quote;
        candidates.append(candidate);
    }
    if (candidates.isEmpty()) return;

    const auto current = cycling ? candidates.indexOf(text.mid(start)) : -1;
    const auto &completion = candidates[(current + 1) % candidates.size()];
    entry_->setText(text.left(start) + completion);
    completionPrefixEnd_ = candidates.size() > 1 ? end : -1;
}

void ReaderWindow::entryError(const QString &message)
{
    statusBar()->showMessage(message, 5000);
    if (entry_->isVisible()) entry_->selectAll();
}

void ReaderWindow::beginEntry(Entry purpose, int bookmarkId)
{
    if (purpose != Entry::Open && purpose != Entry::Theme && document_.pageCount() == 0) {
        entryError(QStringLiteral("Open a document first."));
        return;
    }
    clearPrefix();
    statusBar()->clearMessage();
    entryReturnFocus_ = QApplication::focusWidget();
    entryPurpose_ = purpose;
    entryBookmarkId_ = bookmarkId;
    bookmarkTitle_->hide();
    search_->input()->hide();
    entry_->clear();
    QString hint;
    switch (purpose) {
    case Entry::Open: hint = QStringLiteral("Open path · Tab to complete"); break;
    case Entry::Zoom:
        hint = QStringLiteral("Zoom percentage");
        entry_->setText(QString::number(qRound(zoom_ * 100)));
        break;
    case Entry::Page: hint = QStringLiteral("Page number (1–%1)").arg(document_.pageCount()); break;
    case Entry::Bookmark: hint = QStringLiteral("Bookmark number"); break;
    case Entry::Tab: hint = QStringLiteral("Tab number"); break;
    case Entry::CloseTab: hint = QStringLiteral("Close tab number"); break;
    case Entry::Chapter: hint = QStringLiteral("Chapter number (1–%1)").arg(chapters_.size()); break;
    case Entry::RenameBookmark:
        hint = QStringLiteral("Bookmark title");
        if (auto *mark = bookmarkById(bookmarkId)) entry_->setText(mark->name);
        break;
    case Entry::Theme:
        hint = QStringLiteral("Theme: light, dark, sepia, burgundy · Tab to complete");
        entry_->setText(ReadingModes[readingTheme_]);
        break;
    case Entry::None: return;
    }
    entry_->setPlaceholderText(hint + QStringLiteral(" · Enter to confirm · Esc to cancel"));
    entry_->setAccessibleName(hint);
    entry_->show();
    entry_->setFocus();
    entry_->selectAll();
}

void ReaderWindow::finishEntry()
{
    if (entryPurpose_ == Entry::None) return;
    entry_->hide();
    entry_->clear();
    entryPurpose_ = Entry::None;
    completionPrefixEnd_ = -1;
    updateStatus();
    const auto previousFocus = entryReturnFocus_;
    entryReturnFocus_.clear();
    if (tabs_ && !tabs_->isCurrent(this)) return;
    if (previousFocus && previousFocus->isVisible() && previousFocus != entry_)
        previousFocus->setFocus();
    else focusReader();
}

void ReaderWindow::beginFind()
{
    finishEntry();
    bookmarkTitle_->hide();
    search_->begin();
}

void ReaderWindow::completeEntry()
{
    const auto text = entry_->text();
    if (entry_->cursorPosition() != text.size()) return;
    if (entryPurpose_ == Entry::Open) {
        completeOpenPath(text, 0);
    } else if (entryPurpose_ == Entry::Theme) {
        const auto end = completionPrefixEnd_ < 0 ? text.size() : completionPrefixEnd_;
        const auto prefix = text.left(end);
        auto matches = ReadingModes;
        matches.removeIf([&](const QString &name) { return !name.startsWith(prefix, Qt::CaseInsensitive); });
        if (matches.isEmpty()) return;
        const int current = matches.indexOf(text);
        entry_->setText(matches[(current + 1) % matches.size()]);
        completionPrefixEnd_ = end;
    }
}

void ReaderWindow::submitEntry()
{
    const auto purpose = entryPurpose_;
    auto value = entry_->text().trimmed();
    if (purpose == Entry::None) return;
    statusBar()->clearMessage();
    if (purpose == Entry::Open) {
        auto path = QDir::fromNativeSeparators(unquotedPath(value));
        const auto resolved = expandHome(path);
        if (path.isEmpty()) { entryError(QStringLiteral("Enter a document path.")); return; }
        if (QFileInfo(resolved).isDir()) {
            if (!path.endsWith('/')) path += '/';
            const auto quote = pathQuote(value);
            entry_->setText((quote.isNull() ? QString{} : QString(quote)) + path);
            return;
        }
        if (openDocument(resolved, false)) finishEntry();
        else entryError(QStringLiteral("Could not open document: %1").arg(path));
        return;
    }
    if (purpose == Entry::Theme) {
        const int theme = ReadingModes.indexOf(value.toLower());
        if (theme < 0) { entryError(QStringLiteral("Choose light, dark, sepia or burgundy.")); return; }
        applyTheme(theme);
        finishEntry();
        return;
    }
    if (purpose == Entry::RenameBookmark) {
        auto *mark = bookmarkById(entryBookmarkId_);
        if (!mark || !annotationsWritable_) { entryError(QStringLiteral("Bookmark unavailable or protected.")); return; }
        mark->name = value;
        updateBookmarksList();
        dirty_ = true;
        saveAnnotations();
        finishEntry();
        return;
    }
    if (purpose == Entry::Zoom) {
        if (value.startsWith('%')) value.remove(0, 1);
        else if (value.endsWith('%')) value.chop(1);
    }
    bool valid = false;
    const int number = value.toInt(&valid);
    int minimum = 1;
    int maximum = 0;
    QString kind;
    switch (purpose) {
    case Entry::Zoom: minimum = qRound(DocumentView::MinimumZoom * 100); maximum = qRound(DocumentView::MaximumZoom * 100); kind = "zoom percentage"; break;
    case Entry::Page: maximum = document_.pageCount(); kind = "page number"; break;
    case Entry::Bookmark:
        if (!valid || !bookmarkById(number)) { entryError(QStringLiteral("Enter an existing bookmark number.")); return; }
        break;
    case Entry::Tab:
    case Entry::CloseTab: maximum = tabs_ ? tabs_->tabCount() : 0; kind = "tab number"; break;
    case Entry::Chapter: maximum = chapters_.size(); kind = "chapter number"; break;
    default: return;
    }
    if (purpose != Entry::Bookmark && (!valid || number < minimum || number > maximum)) {
        entryError(maximum < minimum ? QStringLiteral("No %1 is available.").arg(kind) :
            QStringLiteral("Enter a %1 from %2 to %3.").arg(kind).arg(minimum).arg(maximum));
        return;
    }
    finishEntry();
    switch (purpose) {
    case Entry::Zoom: setZoom(number / 100.0); break;
    case Entry::Page: showPage(number - 1); break;
    case Entry::Bookmark: jumpToBookmark(number); break;
    case Entry::Tab: tabs_->selectTab(number - 1); return;
    case Entry::CloseTab: tabs_->closeTab(number - 1); return;
    case Entry::Chapter: showPage(chapters_[number - 1].page); break;
    default: break;
    }
    view_->setFocus();
}

void ReaderWindow::clearPrefix()
{
    if (pendingPrefix_.isNull()) return;
    pendingPrefix_ = {};
    statusBar()->clearMessage();
}

void ReaderWindow::startPrefix(QChar prefix)
{
    pendingPrefix_ = prefix;
    if (prefix == 'g') statusBar()->showMessage(QStringLiteral("g: g first page · p page · b bookmark · t tab · x close tab · c chapter · r recents · s restore · l links · Esc cancel"));
    else if (prefix == 'f') statusBar()->showMessage(QStringLiteral("f: o focus outline · b focus bookmarks · Esc cancel"));
    else statusBar()->showMessage(QStringLiteral("Z: Z save and quit · Esc cancel"));
}

bool ReaderWindow::handlePrefix(const QString &text)
{
    const auto prefix = pendingPrefix_;
    clearPrefix();
    if (prefix == 'g') {
        if (text == "g") showPage(0);
        else if (text == "p") beginEntry(Entry::Page);
        else if (text == "b") beginEntry(Entry::Bookmark);
        else if (text == "t") beginEntry(Entry::Tab);
        else if (text == "x") beginEntry(Entry::CloseTab);
        else if (text == "c") beginEntry(Entry::Chapter);
        else if (text == "r") showRecentFiles();
        else if (text == "s" && tabs_) tabs_->restoreLastSession();
        else if (text == "l") showLinks();
    } else if (prefix == 'f') {
        auto *panel = text == "o" ? outlineDock_ : text == "b" ? bookmarksDock_ : nullptr;
        if (panel && document_.pageCount() > 0 && panel->toggleViewAction()->isEnabled()) {
            panel->show();
            panel->widget()->setFocus();
        } else if (text == "o") entryError(QStringLiteral("This document has no outline."));
    } else if (prefix == 'Z' && text == "Z") {
        if (saveAnnotations(true)) window()->close();
    }
    return true;
}
