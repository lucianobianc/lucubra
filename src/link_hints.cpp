#include "link_hints.h"
#include "document_view.h"
#include <QPainter>

namespace {
// Vimium's default hint characters: the home row first, then nearby keys.
const QString HintCharacters = QStringLiteral("sadfjklewcmpgh");
}

LinkHints::LinkHints(DocumentView *view) : QWidget(view->viewport()), view_(view)
{
    setObjectName("linkHints");
    setAttribute(Qt::WA_TransparentForMouseEvents);
    hide();
}

QStringList LinkHints::labels(int count)
{
    int length = 1;
    for (int capacity = HintCharacters.size(); capacity < count; capacity *= HintCharacters.size()) ++length;
    QStringList labels;
    for (int number = 0; number < count; ++number) {
        QString label;
        for (int i = 0, rest = number; i < length; ++i, rest /= HintCharacters.size())
            label.prepend(HintCharacters[rest % HintCharacters.size()]);
        labels.append(label);
    }
    return labels;
}

bool LinkHints::begin(const Document &document)
{
    cancel();
    const QRect visible = view_->viewport()->rect();
    QVector<Hint> found;
    for (int page : view_->visiblePages()) {
        const auto *canvas = view_->pageCanvas(page);
        for (const auto &link : document.links(page)) {
            const QRect bounds = canvas->mapPageRect(link.bounds).toAlignedRect()
                .translated(canvas->mapTo(view_->viewport(), QPoint{}));
            if (bounds.intersects(visible)) found.append({{}, bounds, link});
        }
    }
    if (found.isEmpty()) return false;
    const auto names = labels(found.size());
    for (int i = 0; i < found.size(); ++i) found[i].label = names[i];
    hints_ = found;
    setGeometry(visible);
    raise();
    show();
    return true;
}

void LinkHints::cancel()
{
    hide();
    hints_.clear();
    typed_.clear();
}

void LinkHints::handleKey(const QString &key)
{
    if (key == "<Esc>") {
        cancel();
        return;
    }
    if (key == "<BS>") {
        typed_.chop(1);
        update();
        return;
    }
    const auto typed = typed_ + key.toLower();
    QVector<Hint> matches;
    for (const auto &hint : hints_)
        if (hint.label.startsWith(typed)) matches.append(hint);
    if (matches.isEmpty()) return; // A key that matches no label is ignored.
    if (matches.size() == 1 && matches.first().label == typed) {
        const auto link = matches.first().link;
        cancel();
        emit linkChosen(link);
        return;
    }
    typed_ = typed;
    update();
}

void LinkHints::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    auto font = painter.font();
    font.setBold(true);
    font.setPixelSize(12);
    painter.setFont(font);
    const QFontMetrics metrics(font);
    for (const auto &hint : hints_) {
        if (!hint.label.startsWith(typed_)) continue;
        const QString remaining = hint.label.mid(typed_.size());
        const QRect box(hint.bounds.topLeft(), QSize(metrics.horizontalAdvance(hint.label) + 6, metrics.height() + 2));
        painter.setPen(QColor("#c38a22"));
        painter.setBrush(QColor("#ffd76e"));
        painter.drawRect(box);
        // Letters already typed are dimmed.
        painter.setPen(QColor("#9a7a3a"));
        painter.drawText(box.adjusted(3, 1, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, typed_);
        painter.setPen(Qt::black);
        painter.drawText(box.adjusted(3 + metrics.horizontalAdvance(typed_), 1, 0, 0),
            Qt::AlignLeft | Qt::AlignVCenter, remaining);
    }
}
