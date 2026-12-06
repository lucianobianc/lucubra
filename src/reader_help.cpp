#include "reader_window.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QMenu>
#include <QTextBrowser>
#include <QVBoxLayout>

void ReaderWindow::showHelp()
{
    annotationMenu_->hide();
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Using Lucubra"));
    dialog.resize(680, 600);
    auto *layout = new QVBoxLayout(&dialog);
    auto *guide = new QTextBrowser(&dialog);
    guide->setHtml(QStringLiteral(R"(
<h2>Files and tabs</h2>
<ul>
<li><b>o</b> opens a path field in the bottom bar. <b>Tab</b> completes files and folders,
<b>Enter</b> opens a document or enters a folder, and <b>Esc</b> cancels. Paths may contain spaces,
be relative or absolute, or start with <b>~/</b>. MuPDF builds support PDF and EPUB.</li>
<li><b>gr</b> lists recent documents. Use <b>j/k</b>, <b>Enter</b>, or <b>1–9</b>.
For larger numbers press <b>g</b>, enter a number, then <b>Enter</b>.
On the start screen <b>0</b> restores the last session when available. <b>gs</b> also restores it.
The active document loads first. Other documents load when selected.</li>
<li><b>Alt+1–9</b>, <b>Alt+0</b> (tab 10), or <b>gt</b> followed by a number switches tabs.
<b>x</b> closes the current tab. <b>gx</b> followed by a number closes a specific tab.
<b>Shift+X</b> reopens the last closed tab with its reading settings.
<b>Shift+Tab</b> toggles the tab bar.</li>
<li><b>q</b> quits. <b>ZZ</b> saves and quits when saving succeeds.
<b>?</b> opens this guide.</li>
</ul>
<h2>Navigation and focus</h2>
<ul>
<li><b>h j k l</b> scroll left, down, up, and right. <b>d/u</b> scroll half a screen.</li>
<li><b>Space / Shift+Space</b> go to the next or previous page. <b>gg/G</b> go to the first page or the end.
<b>gp</b> followed by a number goes to a page. <b>''</b> swaps the current position with the position
before the last jump, preserving the offset within the page.</li>
<li><b>J/K</b> jump to the next or previous outline section, including sections on the same page.
<b>H/L</b> go to the previous or next chapter. <b>gc</b> followed by a number goes to a chapter.</li>
<li><b>Tab</b> toggles the outline and <b>Ctrl+Tab</b> toggles bookmarks while preserving reading focus.
<b>fo</b> focuses the outline. <b>fb</b> focuses bookmarks. In focused panels use <b>j/k</b> to move,
<b>h/l</b> to collapse or expand the outline, and <b>Enter</b> to jump.
<b>Esc</b> returns focus to the document. <b>x</b> hides the panel.</li>
<li><b>g</b>, <b>f</b>, and <b>Z</b> show their available continuations in the bottom bar.
Prefixes wait until the next key. <b>Esc</b> cancels the innermost interaction first.</li>
<li>Click a link in navigation mode to follow a reference or footnote. Web links open in the system browser.
<b>gl</b> lists links on the current page with the same navigation as recents.
<b>''</b> returns to the previous reading position.</li>
<li>Drag across text to select it. <b>Ctrl+C</b> copies the selection.</li>
<li><b>/</b> opens the search field. Type a phrase and press <b>Enter</b>.
Matches appear as they are found. In find mode <b>n/p</b> move to the next or previous match.
<b>Esc</b> exits find mode.</li>
</ul>
<h2>View</h2>
<ul>
<li><b>+/−</b> or <b>Ctrl + mouse wheel</b> zooms. <b>z</b> opens a percentage field (50–600%).</li>
<li><b>1/2</b> selects one or two pages, with the cover alone. <b>r/R</b> rotates 90° clockwise or counterclockwise.</li>
<li><b>t</b> cycles themes. <b>T</b> opens direct theme selection: <b>light</b>, <b>dark</b>,
<b>sepia</b>, or <b>burgundy</b>. <b>Tab</b> completes or cycles names.
Light follows the system theme for the interface and preserves original document colors.</li>
<li><b>[/]</b> decrease/increase filter intensity by 10%, from original colors (0%) to the full filter (100%).
Each filter remembers its setting. Light stays unchanged.</li>
<li><b>Shift+[ / Shift+]</b> decrease/increase contrast. <b>Ctrl+[ / Ctrl+]</b> decrease/increase saturation.
Both range from 0% to 200% in steps of 10%, with 100% neutral. Values are saved per filter and in sessions.</li>
</ul>
<h2>Bookmarks and annotations</h2>
<ul>
<li><b>b</b> opens an optional title field.
<b>Enter</b> saves and <b>Esc</b> cancels. All other characters, including x, are literal text.</li>
<li><b>Ctrl+1–9</b>, <b>Ctrl+0</b> (bookmark 10), or <b>gb</b> followed by a number jumps to a bookmark.
Numbers remain stable when another bookmark is deleted.</li>
<li>In the focused bookmarks list, <b>r</b> opens a title field to rename the selected bookmark,
and <b>d</b> deletes it. Right-click also offers Rename and Delete.</li>
<li><b>Right-click</b> on the document or <b>a</b> opens the annotation toolbox.
Hover over icons for their names. Use <b>hjkl</b> and <b>Enter</b> to choose a tool,
and <b>x/Esc</b> to close the toolbox. <b>Esc</b> while reading returns to navigation.</li>
<li>Select document text and choose <b>Highlight</b> to mark the selection.
Without a selection, drag with Highlight to mark a rectangle. Draw adds strokes, Text adds text boxes,
and Eraser removes annotations. <b>Ctrl+Z</b> undoes the last annotation change.</li>
<li>Bookmarks and annotations are saved automatically alongside the document in
<code>&lt;document&gt;.lucubra.json</code>. <b>Ctrl+S</b> saves explicitly or retries after an error.</li>
</ul>)"));
    layout->addWidget(guide);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    guide->setFocus();
    dialog.exec();
}
