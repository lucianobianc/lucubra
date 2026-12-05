#include "reader_window.h"
#include "reader_popups.h"
#include "tabbed_reader_window.h"
#include <QAction>
#include <QDir>
#include <QDockWidget>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QRegularExpression>
#include <QStatusBar>
using namespace ReaderPopups;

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

void ReaderWindow::commandError(const QString &message)
{
    position_->setText(message);
    command_->selectAll();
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
        candidates = {"bookmark", "bookmarks", "chapter", "dbookmark", "double", "gbookmark", "help", "links", "open", "outline", "page", "quit",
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
        if (!name.startsWith(prefix) || (!file.isDir() && !Document::supportsFile(name))) continue;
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
    if (name == "links") {
        if (!argument.isEmpty()) { commandError(QStringLiteral("Usage: :links")); return; }
        showLinks();
        return;
    }
    if (name == "outline" || name == "bookmarks") {
        if (!argument.isEmpty()) { commandError(QStringLiteral("Usage: :%1").arg(name)); return; }
        if (document_.pageCount() == 0) { commandError(QStringLiteral("Open a document first.")); return; }
        auto *panel = name == "outline" ? outlineDock_ : bookmarksDock_;
        if (!panel->toggleViewAction()->isEnabled()) {
            commandError(QStringLiteral("This document has no outline."));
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
            commandError(QStringLiteral("No document tabs are open."));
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
        if (document_.pageCount() == 0) { commandError(QStringLiteral("Open a document first.")); return; }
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
            commandError(chapters_.isEmpty() ? QStringLiteral("This document has no navigable chapters.") :
                QStringLiteral("Invalid chapter. Enter a number from 1 to %1.").arg(chapters_.size()));
            return;
        }
        command_->hide();
        showPage(chapters_[chapter - 1].page);
        return;
    }
    if (value.isEmpty()) {
        commandError(QStringLiteral("Enter a command or page number. Use :help for help."));
        return;
    }
    const bool pageCommand = name == "p" || name == "page";
    static const QRegularExpression numericInput(QStringLiteral(R"(^[+-]?[0-9])"));
    if (!pageCommand && !value.startsWith('#') && !numericInput.match(value).hasMatch()) {
        commandError(QStringLiteral("Unknown command '%1'. Use :help for help.").arg(name));
        return;
    }
    if (document_.pageCount() == 0) {
        commandError(QStringLiteral("Open a document first."));
        return;
    }
    if (pageCommand) value = argument;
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
