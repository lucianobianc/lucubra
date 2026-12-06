#include "reader_window.h"
#include "prompt_bar.h"
#include "reader_panels.h"
#include "reader_search.h"
#include "tabbed_reader_window.h"
#include <QAction>
#include <QMenu>

// Every keyboard command of the reader. The help and the hints shown while a
// sequence such as g is pending are generated from this table, so a binding added
// here is documented there as well.
void ReaderWindow::createKeymap()
{
    auto &keys = keymap_;

    keys.beginSection(QStringLiteral("Files and tabs"));
    keys.add("o", "Enter a document path. Tab completes files and folders.", [this] { promptOpen(); }).noRepeat();
    keys.add("gr", "List recent documents", [this] { showRecentFiles(); }).withHint("recents");
    if (tabs_) {
        keys.add("gs", "Restore the last session", [this] { tabs_->restoreLastSession(); }).withHint("restore");
        for (int digit = 0; digit <= 9; ++digit) {
            const int tab = digit == 0 ? 9 : digit - 1;
            auto &binding = keys.add(QStringLiteral("<A-%1>").arg(digit), "Switch to tabs 1–10",
                [this, tab] { tabs_->selectTab(tab); }).allowWhileEditing();
            if (digit == 1) binding.shownAs("Alt+1–9, Alt+0");
            else binding.hideFromHelp();
        }
        keys.add("gt", "Enter a tab number", [this] {
            promptNumber(QStringLiteral("Tab number"), 1, tabs_->tabCount(), QStringLiteral("tab number"),
                [this](int tab) { tabs_->selectTab(tab - 1); });
        }).withHint("tab");
        keys.add("x", "Close the current tab", [this] {
            if (tabs_->tabCount() > 0) tabs_->closeTab(tabs_->currentTab());
        }).noRepeat();
        keys.add("gx", "Enter the number of a tab to close", [this] {
            promptNumber(QStringLiteral("Close tab number"), 1, tabs_->tabCount(), QStringLiteral("tab number"),
                [this](int tab) { tabs_->closeTab(tab - 1); });
        }).withHint("close tab");
        keys.add("X", "Reopen the last closed tab", [this] { tabs_->reopenClosedTab(); }).noRepeat();
        keys.add("<S-Tab>", "Show or hide the tab bar", [this] { tabs_->toggleTabBar(); }).noRepeat();
    }
    keys.add("q", "Quit", [this] { window()->close(); }).noRepeat();
    keys.add("ZZ", "Save annotations and quit", [this] {
        if (saveAnnotations(true)) window()->close();
    }).withHint("save and quit");
    keys.add("?", "Show this guide", [this] { showHelp(); });

    keys.beginSection(QStringLiteral("Navigation"));
    // Holding a scroll key keeps scrolling smoothly until it is released, so
    // the keyboard's auto-repeat is ignored.
    keys.add("j", "Scroll down; hold to keep scrolling", [this] { view_->scrollSteps(0, 1, true); }).noRepeat();
    keys.add("k", "Scroll up; hold to keep scrolling", [this] { view_->scrollSteps(0, -1, true); }).noRepeat();
    keys.add("h", "Scroll left; hold to keep scrolling", [this] { view_->scrollSteps(-1, 0, true); }).noRepeat();
    keys.add("l", "Scroll right; hold to keep scrolling", [this] { view_->scrollSteps(1, 0, true); }).noRepeat();
    keys.add("d", "Scroll down half a screen", [this] { view_->scrollSmoothly({0, view_->viewport()->height() / 2}); });
    keys.add("u", "Scroll up half a screen", [this] { view_->scrollSmoothly({0, -view_->viewport()->height() / 2}); });
    // In two-page view these move by pairs of pages.
    keys.add("<Space>", "Next page", [this] { showPage(view_->adjacentPage(page_, 1)); }).requireDocument();
    keys.add("<S-Space>", "Previous page", [this] { showPage(view_->adjacentPage(page_, -1)); }).requireDocument();
    keys.add("gg", "First page", [this] { showPage(0); }).withHint("first page");
    keys.add("G", "End of the document", [this] { showPage(document_.pageCount() - 1, true); });
    keys.add("gp", "Enter a page number", [this] {
        promptNumber(QStringLiteral("Page number (1–%1)").arg(document_.pageCount()), 1, document_.pageCount(),
            QStringLiteral("page number"), [this](int page) { showPage(page - 1); view_->setFocus(); });
    }).withHint("page");
    keys.add("J", "Next outline section", [this] { moveSection(true); });
    keys.add("K", "Previous outline section", [this] { moveSection(false); });
    keys.add("L", "Next chapter", [this] { moveChapter(true); });
    keys.add("H", "Previous chapter", [this] { moveChapter(false); });
    keys.add("gc", "Enter a chapter number", [this] {
        promptNumber(QStringLiteral("Chapter number (1–%1)").arg(chapters_.size()), 1, chapters_.size(),
            QStringLiteral("chapter number"), [this](int chapter) {
                showPage(chapters_[chapter - 1].page);
                view_->setFocus();
            });
    }).withHint("chapter");
    keys.add("''", "Return to the position before the last jump", [this] { view_->toggleJumpPosition(); })
        .requireDocument().noRepeat().withHint("previous position");
    keys.add("gl", "Choose a link on the current page", [this] { showLinks(); }).withHint("links");
    keys.add("/", "Find text", [this] { beginFind(); });
    keys.add("n", "Next match", [this] { if (search_->isActive()) search_->moveMatch(1); });
    keys.add("p", "Previous match", [this] { if (search_->isActive()) search_->moveMatch(-1); });

    keys.beginSection(QStringLiteral("Panels"));
    keys.add("<Tab>", "Show or hide the outline", [this] {
        if (outline_->hasOutline()) togglePanel(outline_);
    }).requireDocument();
    keys.add("<C-Tab>", "Show or hide the bookmarks", [this] { togglePanel(bookmarks_); })
        .requireDocument().allowWhileEditing();
    keys.add("fo", "Focus the outline", [this] { focusPanel(outline_); }).withHint("focus outline");
    keys.add("fb", "Focus the bookmarks", [this] { focusPanel(bookmarks_); }).withHint("focus bookmarks");

    keys.beginSection(QStringLiteral("View"));
    keys.add("+", "Zoom in", [this] { setZoom(zoom_ + DocumentView::ZoomStep); }).shownAs("+ or =");
    keys.add("=", "Zoom in", [this] { setZoom(zoom_ + DocumentView::ZoomStep); }).hideFromHelp();
    keys.add("-", "Zoom out", [this] { setZoom(zoom_ - DocumentView::ZoomStep); });
    keys.add("z", "Enter a zoom percentage (50–600%)", [this] {
        promptNumber(QStringLiteral("Zoom percentage"), qRound(DocumentView::MinimumZoom * 100),
            qRound(DocumentView::MaximumZoom * 100), QStringLiteral("zoom percentage"),
            [this](int percent) { setZoom(percent / 100.0); view_->setFocus(); },
            QString::number(qRound(zoom_ * 100)));
    });
    keys.add("1", "Single pages", [this] { twoPageAction_->setChecked(false); });
    keys.add("2", "Two pages side by side, with the cover alone", [this] { twoPageAction_->setChecked(true); });
    keys.add("r", "Rotate clockwise", [this] { view_->rotatePages(1); });
    keys.add("R", "Rotate counterclockwise", [this] { view_->rotatePages(-1); });
    keys.add("t", "Next theme", [this] { applyTheme((readingTheme_ + 1) % int(filters_.size())); });
    keys.add("T", "Choose a theme: light, dark, sepia or burgundy", [this] { promptTheme(); });
    keys.add("[", "Decrease the filter intensity", [this] { adjustFilter(FilterControl::Intensity, -10); });
    keys.add("]", "Increase the filter intensity", [this] { adjustFilter(FilterControl::Intensity, 10); });
    keys.add("{", "Decrease the contrast", [this] { adjustFilter(FilterControl::Contrast, -10); }).shownAs("Shift+[");
    keys.add("}", "Increase the contrast", [this] { adjustFilter(FilterControl::Contrast, 10); }).shownAs("Shift+]");
    keys.add("<C-[>", "Decrease the saturation", [this] { adjustFilter(FilterControl::Saturation, -10); });
    keys.add("<C-]>", "Increase the saturation", [this] { adjustFilter(FilterControl::Saturation, 10); });

    keys.beginSection(QStringLiteral("Bookmarks and annotations"));
    keys.add("b", "Add a bookmark with an optional title", [this] { promptBookmark(); }).noRepeat();
    keys.add("gb", "Enter a bookmark number", [this] {
        if (!requireDocument()) return;
        beginPrompt(QStringLiteral("Bookmark number"), {}, [this](const QString &value) {
            bool valid = false;
            const int id = value.toInt(&valid);
            if (!valid || !bookmarkById(id)) {
                showError(QStringLiteral("Enter an existing bookmark number."));
                return;
            }
            prompt_->finish();
            jumpToBookmark(id);
            view_->setFocus();
        });
    }).withHint("bookmark");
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
