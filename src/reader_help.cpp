#include "reader_window.h"
#include <QDialog>
#include <QMenu>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace {
// Keys that work inside lists, fields and the toolbox rather than while reading.
const auto ContextHelp = QStringLiteral(R"(
<h2>In lists, fields and the toolbox</h2>
<ul>
<li>Keys in sequences such as <b>gg</b> are pressed one after another. The bottom bar shows what may follow.
A number typed first is a count: <b>5j</b> scrolls five steps, <b>42G</b> goes to page 42 and <b>3gt</b> to tab 3.
<b>Esc</b> or <b>Ctrl+[</b> cancels the innermost interaction first.</li>
<li>Fields in the bottom bar take any text. <b>Enter</b> confirms, <b>Esc</b> cancels,
and <b>Tab</b> completes paths and theme names.</li>
<li>With link hints shown, type a hint to follow its link. <b>Backspace</b> takes back a letter and <b>Esc</b> hides the hints.</li>
<li>In recent documents, use <b>j/k</b>, <b>Enter</b> or <b>1–9</b>. For larger numbers press <b>g</b>,
enter a number, then <b>Enter</b>. On the start screen <b>0</b> restores the last session.
<b>x</b> closes the list.</li>
<li>In a focused panel, <b>j/k</b> move, <b>h/l</b> collapse or expand the outline, and <b>Enter</b> jumps.
In bookmarks, <b>r</b> renames and <b>d</b> deletes. <b>Esc</b> returns to the document and <b>x</b> hides the panel.</li>
<li>Marks set with <b>m</b> stay with the tab, including in saved sessions and reopened tabs.</li>
<li>In the annotation toolbox, <b>hjkl</b> and <b>Enter</b> choose a tool and <b>x/Esc</b> close it.
Select text and choose <b>Highlight</b> to mark it, or drag with Highlight to mark a rectangle.
<b>Esc</b> while reading returns to navigation.</li>
<li><b>Ctrl+C</b> copies selected text, <b>Ctrl+S</b> saves annotations and <b>Ctrl+Z</b> undoes the last
annotation change. Annotations are saved automatically in <code>&lt;document&gt;.lucubra.json</code>.</li>
<li>Click a link to follow it. Web links open in the system browser.</li>
</ul>)");

QString keyTableHtml(const QVector<Keymap::Binding> &bindings)
{
    // One table for all sections keeps the descriptions aligned.
    QString html = QStringLiteral("<table cellpadding=\"3\">");
    QString section;
    for (const auto &binding : bindings) {
        if (binding.hidden) continue;
        if (binding.section != section) {
            section = binding.section;
            html += QStringLiteral("<tr><td colspan=\"2\"><h2>%1</h2></td></tr>").arg(section.toHtmlEscaped());
        }
        const auto keys = binding.label.isEmpty() ? keyLabel(binding.sequence.join(QString{})) : binding.label;
        html += QStringLiteral("<tr><td><b>%1</b></td><td>%2</td></tr>")
            .arg(keys.toHtmlEscaped(), binding.description.toHtmlEscaped());
    }
    return html + QStringLiteral("</table>");
}
}

void ReaderWindow::showHelp()
{
    annotationMenu_->hide();
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Using Lucubra"));
    dialog.resize(680, 600);
    auto *layout = new QVBoxLayout(&dialog);
    auto *guide = new QTextBrowser(&dialog);
    guide->setHtml(keyTableHtml(keymap_.bindings()) + ContextHelp);
    layout->addWidget(guide);
    guide->setFocus();
    dialog.exec();
}
