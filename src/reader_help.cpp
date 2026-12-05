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
<h2>Open documents and run commands</h2>
<ul>
<li><b>o</b> or <code>:open</code> opens the file picker. MuPDF builds also open EPUB books.
Use <b>j / k</b> to move, <b>h / l</b> to go up or enter a folder, and <b>Enter</b> to open.
Use <code>:open "file path.pdf"</code> to open by path. <code>:o</code> works too.
Press <b>Tab</b> after the command and a space to complete a file or folder.</li>
<li><code>:recents</code> lists recent documents. Use <b>j</b> and <b>k</b> to move,
<b>Enter</b> to open, <b>1–9</b> for direct access, or <code>:1</code> through <code>:15</code> followed by Enter.
These shortcuts also work on the start screen.</li>
<li>Use <code>:restore</code> or select <b>0: Restore last session</b> in the start screen’s recent list. The active document loads first. Other restored documents load when you select their tabs.</li>
<li>Each document opens in a tab. Use <b>Alt+1–9</b>, <b>Alt+0</b> for tab 10, or <code>:tab 12</code>
to switch. <b>Shift+Tab</b> or <code>:tabs</code> hides or shows the tab bar. Press <b>x</b> or use
<code>:tabclose</code> to close the active tab, or use <code>:tabclose 3</code> to close tab 3. <b>Shift+X</b> reopens the last closed tab with its reading settings.</li>
<li>Type <b>:</b> to enter a command, <b>Tab</b> to complete or cycle through matches,
<b>Enter</b> to run it, and <b>Esc</b> to cancel. <code>:q</code> or <code>:quit</code> closes the reader.</li>
</ul>
<h2>Navigate a document</h2>
<ul>
<li><b>h j k l</b> scroll left, down, up, and right. <b>d / u</b> scroll half a screen.</li>
<li><b>Space / Shift+Space</b> go to the next or previous page. <b>gg / G</b> go to the first page or the end.
<b>''</b> swaps the current position with the position before the last jump, including the offset within the page.
<code>:12</code>, <code>:#12</code>, <code>:p 12</code>, or <code>:page 12</code> go to page 12.</li>
<li><b>Tab</b> toggles the outline while reading. <b>J / K</b> jump to the next or previous outline section, including subsections on the same page. <b>H / L</b> go to the previous or next chapter start.
<code>:chapter</code> lists chapters. Add <code>3</code>, <code>next</code>, or <code>prev</code> to jump.
<code>:c</code> is shorthand for <code>:chapter</code>.</li>
<li><code>:outline</code> and <code>:bookmarks</code> toggle the side panels without moving focus away from the document.
Use <b>j / k</b> to move in focused lists,
<b>h / l</b> to collapse or expand the outline, and <b>hjkl</b> to move between toolbox controls.
Press <b>Enter</b> to activate and <b>x</b> to close a popup.</li>
<li>In navigation mode, click a link to follow a reference or footnote. Web links open in the system browser.
Use <code>:links</code> to choose a link on the current page with <b>j/k</b>, a number, or <b>Enter</b>.
Use <b>''</b> to return to your previous reading position.</li>
<li>In navigation mode, drag across text on a page to select it. Press <b>Ctrl+C</b> to copy.</li>
<li>Press <b>/</b> or choose <b>Find text…</b> in the toolbox. Type a phrase and press <b>Enter</b> to search.
In find mode, <b>n / p</b> move to the next or previous match and <b>Esc</b> exits.</li>
</ul>
<h2>Change the view</h2>
<ul>
<li><b>+ / −</b> or <b>Ctrl + mouse wheel</b> zooms in or out.
Use <code>:zoom 150%</code> or <code>:z 150</code> to set a percentage.</li>
<li><b>1 / 2</b> or <code>:single</code> / <code>:double</code> switches between one and two pages.</li>
<li><b>r / R</b> or <code>:rotate right</code> / <code>:rotate left</code> rotates 90° clockwise or counterclockwise.
<code>:rotate</code> also rotates clockwise. Both directions are available in the toolbox.</li>
<li><b>t</b> cycles reading modes. Use <code>:theme light</code>, <code>:theme dark</code>,
<code>:theme sepia</code>, or <code>:theme burgundy</code> to choose a mode. <code>:t</code> works too.</li>
</ul>
<h2>Bookmarks</h2>
<ul>
<li>Press <b>b</b> or choose <b>Add bookmark…</b> in the toolbox to enter a bookmark title in the bottom bar.
Press <b>Enter</b> to save or <b>Esc</b> to cancel. The title is optional.
Use <code>:b [name]</code> or <code>:bookmark [name]</code> to save directly.</li>
<li>Click <b>Bookmarks</b> in the toolbox, press <b>Ctrl+Tab</b>, or use <code>:bookmarks</code> to toggle the panel.
Double-click a bookmark or press <b>Enter</b> to jump to its position.
Use <b>Ctrl+1–9</b> or <b>Ctrl+0</b> for bookmark 10. Use <code>:gb 3</code> / <code>:gbookmark 3</code>
to jump by any number, or <code>:gb</code> to focus the list.</li>
<li>Right-click a bookmark to rename or delete it. The commands are
<code>:rb 3</code> / <code>:rbookmark 3</code> and <code>:db 3</code> / <code>:dbookmark 3</code>.
Bookmark numbers are preserved when you delete another bookmark.</li>
</ul>
<h2>Annotate</h2>
<ul>
<li><b>Right-click</b> or press <b>a</b> for the toolbox. Hover over an icon for its name.
<b>Esc</b> returns to navigation.</li>
<li>Select document text and click <b>Highlight</b> to mark the selection. With no selection, drag with
<b>Highlight</b> to mark a rectangle. Drag with <b>Draw</b> or <b>Text</b> to add a stroke or text box.
Click or drag with the eraser.
<b>Ctrl+Z</b> undoes the last annotation change.</li>
<li>Annotations and bookmarks are stored alongside the document in <code>&lt;document&gt;.lucubra.json</code>.
Use <b>Ctrl+S</b>, <code>:save</code>, or <code>:write</code> to save and <code>:wq</code> to save and quit.
<code>:s</code> and <code>:w</code> also save.</li>
</ul>)"));
    layout->addWidget(guide);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    guide->setFocus();
    dialog.exec();
}
