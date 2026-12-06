#include "reader_window.h"
#include "link_hints.h"
#include "reader_panels.h"
#include "reader_search.h"
#include "tabbed_reader_window.h"
#include <QAction>
#include <QStatusBar>
#include <algorithm>

namespace {
// Most commands repeat as often as the count says; no count means once.
int times(int count) { return std::max(1, count); }
}

// Every keyboard command of the reader. The help and the hints shown while a
// sequence such as g is pending are generated from this table, so a binding added
// here is documented there as well. A number typed before a command is its count:
// "5j" scrolls five steps and "42G" goes to page 42.
void ReaderWindow::createKeymap()
{
    auto &keys = keymap_;

    keys.beginSection(QStringLiteral("Files and tabs"));
    keys.add("o", "Enter a document path. Tab completes files and folders.", [this] { promptOpen(); }).noRepeat();
    keys.add("gr", "List recent documents", [this] { showRecentFiles(); }).withHint("recents");
    keys.add("gs", "Restore the last session", [this] { tabs_.restoreLastSession(); }).withHint("restore");
    keys.addCounted("gt", "Next tab; with a count, go to that tab, as in 3gt", [this](int count) {
        if (count > 0) selectTabNumber(count);
        else if (tabs_.tabCount() > 0) tabs_.selectTab((tabs_.currentTab() + 1) % tabs_.tabCount());
    }).withHint("next tab");
    keys.addCounted("gT", "Previous tab; with a count, go back that many tabs", [this](int count) {
        const int tabs = tabs_.tabCount();
        if (tabs > 0) tabs_.selectTab(((tabs_.currentTab() - times(count)) % tabs + tabs) % tabs);
    }).withHint("previous tab");
    for (int digit = 0; digit <= 9; ++digit) {
        const int tab = digit == 0 ? 10 : digit;
        auto &binding = keys.add(QStringLiteral("<A-%1>").arg(digit), "Switch to tabs 1–10",
            [this, tab] { selectTabNumber(tab); }).allowWhileEditing();
        if (digit == 1) binding.shownAs("Alt+1–9, Alt+0");
        else binding.hideFromHelp();
    }
    keys.addCounted("x", "Close the current tab; with a count, close that tab, as in 3x", [this](int count) {
        if (count == 0 && tabs_.tabCount() > 0) tabs_.closeTab(tabs_.currentTab());
        else if (count > tabs_.tabCount()) statusBar()->showMessage(QStringLiteral("There is no tab %1.").arg(count), 3000);
        else if (count > 0) tabs_.closeTab(count - 1);
    }).noRepeat();
    keys.add("X", "Reopen the last closed tab", [this] { tabs_.reopenClosedTab(); }).noRepeat();
    keys.add("<S-Tab>", "Show or hide the tab bar", [this] { tabs_.toggleTabBar(); }).noRepeat();
    keys.add("qq", "Quit", [this] { window()->close(); }).withHint("quit");
    keys.add("ZZ", "Save annotations and quit", [this] {
        if (saveAnnotations(true)) window()->close();
    }).withHint("save and quit");
    keys.add("?", "Show this guide", [this] { showHelp(); });

    keys.beginSection(QStringLiteral("Navigation"));
    // Holding a scroll key keeps scrolling smoothly until it is released, so
    // the keyboard's auto-repeat is ignored.
    keys.addCounted("j", "Scroll down; hold to keep scrolling", [this](int count) {
        view_->scrollSteps(0, times(count), true);
    }).noRepeat();
    keys.addCounted("k", "Scroll up; hold to keep scrolling", [this](int count) {
        view_->scrollSteps(0, -times(count), true);
    }).noRepeat();
    keys.addCounted("h", "Scroll left; hold to keep scrolling", [this](int count) {
        view_->scrollSteps(-times(count), 0, true);
    }).noRepeat();
    keys.addCounted("l", "Scroll right; hold to keep scrolling", [this](int count) {
        view_->scrollSteps(times(count), 0, true);
    }).noRepeat();
    keys.addCounted("d", "Scroll down half a screen", [this](int count) {
        view_->scrollSmoothly({0, times(count) * view_->viewport()->height() / 2});
    });
    keys.addCounted("u", "Scroll up half a screen", [this](int count) {
        view_->scrollSmoothly({0, -times(count) * view_->viewport()->height() / 2});
    });
    // In two-page view these move by pairs of pages.
    keys.addCounted("<Space>", "Next page", [this](int count) { movePages(times(count)); }).requireDocument();
    keys.addCounted("<S-Space>", "Previous page", [this](int count) { movePages(-times(count)); }).requireDocument();
    keys.addCounted("gg", "First page; with a count, go to that page", [this](int count) {
        showPage(count > 0 ? std::min(count, document_.pageCount()) - 1 : 0);
    }).withHint("first page");
    keys.addCounted("G", "End of the document; with a count, go to that page, as in 42G", [this](int count) {
        if (count > 0) showPage(std::min(count, document_.pageCount()) - 1);
        else showPage(document_.pageCount() - 1, true);
    });
    keys.addCounted("J", "Next outline section", [this](int count) {
        for (int i = 0; i < times(count) && moveSection(true); ++i) {}
    });
    keys.addCounted("K", "Previous outline section", [this](int count) {
        for (int i = 0; i < times(count) && moveSection(false); ++i) {}
    });
    keys.addCounted("L", "Next chapter", [this](int count) {
        for (int i = 0; i < times(count) && moveChapter(true); ++i) {}
    });
    keys.addCounted("H", "Previous chapter", [this](int count) {
        for (int i = 0; i < times(count) && moveChapter(false); ++i) {}
    });
    keys.add("f", "Show link hints; type a hint to follow its link", [this] { showLinkHints(); }).requireDocument();
    keys.add("''", "Return to the position before the last jump", [this] { view_->toggleJumpPosition(); })
        .requireDocument().noRepeat().withHint("previous position");
    for (QChar letter = 'a'; letter <= 'z'; letter = QChar(letter.unicode() + 1)) {
        auto &set = keys.add(QStringLiteral("m") + letter, "Mark this position with a letter",
            [this, letter] { setMark(letter); }).requireDocument().withHint("mark this position");
        if (letter == 'a') set.shownAs("m + a–z");
        else set.hideFromHelp();
    }
    for (QChar letter = 'a'; letter <= 'z'; letter = QChar(letter.unicode() + 1)) {
        auto &jump = keys.add(QStringLiteral("'") + letter, "Go to the position marked with that letter",
            [this, letter] { jumpToMark(letter); }).requireDocument().withHint("go to mark");
        if (letter == 'a') jump.shownAs("' + a–z");
        else jump.hideFromHelp();
    }
    keys.add("/", "Find text", [this] { beginFind(); });
    keys.addCounted("n", "Next match", [this](int count) {
        if (search_->isActive()) search_->moveMatch(times(count));
    });
    keys.addCounted("N", "Previous match", [this](int count) {
        if (search_->isActive()) search_->moveMatch(-times(count));
    });
    keys.addCounted("p", "Previous match", [this](int count) {
        if (search_->isActive()) search_->moveMatch(-times(count));
    }).hideFromHelp();

    keys.beginSection(QStringLiteral("Panels"));
    keys.add("<Tab>", "Show and focus the outline, or hide it when focused", [this] {
        togglePanel(outline_);
    }).requireDocument();
    keys.add("B", "Show and focus the bookmarks, or hide them when focused", [this] {
        togglePanel(bookmarks_);
    }).requireDocument();

    keys.beginSection(QStringLiteral("View"));
    keys.addCounted("+", "Zoom in", [this](int count) { setZoom(zoom_ + times(count) * DocumentView::ZoomStep); })
        .shownAs("+ or =");
    keys.addCounted("=", "Zoom in", [this](int count) { setZoom(zoom_ + times(count) * DocumentView::ZoomStep); })
        .hideFromHelp();
    keys.addCounted("-", "Zoom out", [this](int count) { setZoom(zoom_ - times(count) * DocumentView::ZoomStep); });
    keys.add("z", "Enter a zoom percentage (50–600%)", [this] {
        promptNumber(QStringLiteral("Zoom percentage"), qRound(DocumentView::MinimumZoom * 100),
            qRound(DocumentView::MaximumZoom * 100), QStringLiteral("zoom percentage"),
            [this](int percent) { setZoom(percent / 100.0); view_->setFocus(); },
            QString::number(qRound(zoom_ * 100)));
    });
    keys.add("s", "Switch between single pages and two pages side by side, with the cover alone",
        [this] { twoPageAction_->setChecked(!twoPageAction_->isChecked()); });
    keys.addCounted("r", "Rotate clockwise", [this](int count) { view_->rotatePages(times(count)); });
    keys.addCounted("R", "Rotate counterclockwise", [this](int count) { view_->rotatePages(-times(count)); });
    keys.add("t", "Next theme", [this] { applyTheme((readingTheme_ + 1) % ThemeCount); });
    keys.add("T", "Choose a theme: light, dark, sepia or burgundy", [this] { promptTheme(); });

    keys.beginSection(QStringLiteral("Bookmarks and annotations"));
    keys.add("b", "Add a bookmark with an optional title", [this] { promptBookmark(); }).noRepeat();
    for (int digit = 0; digit <= 9; ++digit) {
        const int id = digit == 0 ? 10 : digit;
        auto &binding = keys.add(QStringLiteral("<C-%1>").arg(digit), "Jump to bookmarks 1–10",
            [this, id] { jumpToBookmark(id); }).requireDocument();
        if (digit == 1) binding.shownAs("Ctrl+1–9, Ctrl+0");
        else binding.hideFromHelp();
    }
    keys.add("a", "Open the annotation toolbox", [this] {
        showAnnotationTools(view_->viewport()->mapToGlobal(view_->viewport()->rect().center()));
    });
}

void ReaderWindow::selectTabNumber(int number)
{
    if (number < 1 || number > tabs_.tabCount())
        statusBar()->showMessage(QStringLiteral("There is no tab %1.").arg(number), 3000);
    else tabs_.selectTab(number - 1);
}

void ReaderWindow::movePages(int rows)
{
    int page = page_;
    for (int i = 0; i < std::abs(rows); ++i) {
        const int next = view_->adjacentPage(page, rows > 0 ? 1 : -1);
        if (next < 0) break;
        page = next;
    }
    if (page != page_) showPage(page);
}

void ReaderWindow::setMark(QChar letter)
{
    marks_.insert(letter, {page_, view_->bookmarkPosition(page_)});
    statusBar()->showMessage(QStringLiteral("Mark %1 set.").arg(letter), 2000);
}

void ReaderWindow::jumpToMark(QChar letter)
{
    const auto mark = marks_.constFind(letter);
    if (mark == marks_.cend()) statusBar()->showMessage(QStringLiteral("Mark %1 is not set.").arg(letter), 3000);
    else view_->goToBookmark(mark->page, mark->position);
}

void ReaderWindow::showLinkHints()
{
    if (!hints_->begin(document_)) statusBar()->showMessage(QStringLiteral("No links in view."), 3000);
}
