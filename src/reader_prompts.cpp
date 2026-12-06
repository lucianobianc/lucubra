#include "reader_window.h"
#include "prompt_bar.h"
#include "reader_search.h"
#include "tabbed_reader_window.h"
#include <QDir>
#include <QFileInfo>
#include <QLineEdit>
#include <QMenu>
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

// Folders and supported documents whose names start with the typed path.
// Each candidate keeps the opening quote, if any, and closes it after a file name.
QStringList openPathCandidates(const QString &argument)
{
    const auto quote = pathQuote(argument);
    const QString openingQuote = quote.isNull() ? QString{} : QString(quote);
    const auto path = QDir::fromNativeSeparators(unquotedPath(argument));
    if (path == "~") return {openingQuote + "~/"};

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
    return candidates;
}
}

void ReaderWindow::beginPrompt(const QString &hint, const QString &text,
    std::function<void(const QString &)> accept, std::function<QStringList(const QString &)> complete)
{
    cancelKeySequence();
    search_->input()->hide();
    prompt_->begin({hint, text, std::move(accept), std::move(complete)});
}

bool ReaderWindow::requireDocument()
{
    if (document_.pageCount() > 0) return true;
    showError(QStringLiteral("Open a document first."));
    return false;
}

void ReaderWindow::showError(const QString &message)
{
    prompt_->showError(message);
}

void ReaderWindow::promptOpen()
{
    beginPrompt(QStringLiteral("Open path · Tab to complete"), {}, [this](const QString &value) {
        auto path = QDir::fromNativeSeparators(unquotedPath(value));
        if (path.isEmpty()) {
            showError(QStringLiteral("Enter a document path."));
            return;
        }
        const auto resolved = expandHome(path);
        if (QFileInfo(resolved).isDir()) {
            // Enter on a folder continues typing inside it.
            if (!path.endsWith('/')) path += '/';
            const auto quote = pathQuote(value);
            prompt_->setText((quote.isNull() ? QString{} : QString(quote)) + path);
            return;
        }
        if (openDocument(resolved, false)) prompt_->finish();
        else showError(QStringLiteral("Could not open document: %1").arg(path));
    }, openPathCandidates);
}

void ReaderWindow::promptNumber(const QString &hint, int minimum, int maximum, const QString &kind,
    std::function<void(int)> accept, const QString &text)
{
    if (!requireDocument()) return;
    beginPrompt(hint, text, [=](QString value) {
        // A percent sign is allowed, so a zoom can be typed as 150%.
        if (value.startsWith('%')) value.remove(0, 1);
        else if (value.endsWith('%')) value.chop(1);
        bool valid = false;
        const int number = value.toInt(&valid);
        if (!valid || number < minimum || number > maximum) {
            showError(maximum < minimum ? QStringLiteral("No %1 is available.").arg(kind) :
                QStringLiteral("Enter a %1 from %2 to %3.").arg(kind).arg(minimum).arg(maximum));
            return;
        }
        prompt_->finish();
        accept(number);
    });
}

void ReaderWindow::promptTheme()
{
    beginPrompt(QStringLiteral("Theme: light, dark, sepia, burgundy · Tab to complete"),
        ReadingModes[readingTheme_], [this](const QString &value) {
            const int theme = ReadingModes.indexOf(value.toLower());
            if (theme < 0) {
                showError(QStringLiteral("Choose light, dark, sepia or burgundy."));
                return;
            }
            applyTheme(theme);
            prompt_->finish();
        }, [](const QString &prefix) {
            auto matches = ReadingModes;
            matches.removeIf([&](const QString &name) { return !name.startsWith(prefix, Qt::CaseInsensitive); });
            return matches;
        });
}

void ReaderWindow::promptBookmark()
{
    if (document_.pageCount() == 0) return;
    if (!annotationsLoaded_) {
        statusBar()->showMessage(QStringLiteral("Annotations are still loading."), 3000);
        return;
    }
    if (!annotationsWritable_) {
        statusBar()->showMessage(QStringLiteral("The bookmark file is protected."), 4000);
        return;
    }
    annotationMenu_->hide();
    beginPrompt(QStringLiteral("Bookmark title (optional)"), {}, [this](const QString &value) {
        if (!annotationsWritable_) {
            showError(QStringLiteral("The bookmark file is protected."));
            return;
        }
        prompt_->finish();
        if (!addBookmark(value)) statusBar()->showMessage(QStringLiteral("No more bookmark numbers are available."), 4000);
    });
}

void ReaderWindow::promptBookmarkRename(int id)
{
    const auto *mark = bookmarkById(id);
    if (!mark || !annotationsWritable_) return;
    beginPrompt(QStringLiteral("Bookmark title"), mark->name, [this, id](const QString &value) {
        auto *mark = bookmarkById(id);
        if (!mark || !annotationsWritable_) {
            showError(QStringLiteral("Bookmark unavailable or protected."));
            return;
        }
        mark->name = value;
        updateBookmarksList();
        dirty_ = true;
        saveAnnotations();
        prompt_->finish();
    });
}

void ReaderWindow::beginFind()
{
    prompt_->finish();
    search_->begin();
}
