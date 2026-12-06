#include "prompt_bar.h"
#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QStatusBar>
#include <utility>

PromptBar::PromptBar(QStatusBar *bar) : QObject(bar), bar_(bar)
{
    input_ = new QLineEdit(bar);
    input_->setObjectName("actionInput");
    input_->hide();
    input_->installEventFilter(this);
    bar->addPermanentWidget(input_, 1);
    connect(input_, &QLineEdit::returnPressed, this, [this] {
        // Keep a copy: the callback may start another prompt, which replaces request_.
        const auto accept = request_.accept;
        if (active_ && accept) accept(input_->text().trimmed());
    });
    connect(input_, &QLineEdit::textChanged, this, [this] { completionPrefixEnd_ = -1; });
    connect(input_, &QLineEdit::cursorPositionChanged, this, [this] { completionPrefixEnd_ = -1; });
}

void PromptBar::begin(Request request)
{
    if (!active_) previousFocus_ = QApplication::focusWidget();
    request_ = std::move(request);
    active_ = true;
    completionPrefixEnd_ = -1;
    bar_->clearMessage();
    input_->setText(request_.text);
    input_->setPlaceholderText(request_.hint + QStringLiteral(" · Enter to confirm · Esc to cancel"));
    input_->setAccessibleName(request_.hint);
    input_->show();
    input_->setFocus();
    input_->selectAll();
}

void PromptBar::finish()
{
    if (!active_) return;
    active_ = false;
    input_->hide();
    input_->clear();
    completionPrefixEnd_ = -1;
    emit finished(std::exchange(previousFocus_, nullptr));
}

void PromptBar::showError(const QString &message)
{
    bar_->showMessage(message, 5000);
    if (active_) input_->selectAll();
}

void PromptBar::setText(const QString &text)
{
    input_->setText(text);
}

bool PromptBar::eventFilter(QObject *object, QEvent *event)
{
    if (object == input_ && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Tab && key->modifiers() == Qt::NoModifier) {
            complete();
            return true;
        }
    }
    return QObject::eventFilter(object, event);
}

void PromptBar::complete()
{
    const auto text = input_->text();
    if (!request_.complete || input_->cursorPosition() != text.size()) return;
    // Repeated Tab presses cycle through the candidates for the text typed before the first one.
    const bool cycling = completionPrefixEnd_ >= 0;
    const auto prefix = cycling ? text.left(completionPrefixEnd_) : text;
    const auto candidates = request_.complete(prefix);
    if (candidates.isEmpty()) return;
    const auto current = cycling ? candidates.indexOf(text) : -1;
    input_->setText(candidates[(current + 1) % candidates.size()]);
    completionPrefixEnd_ = candidates.size() > 1 ? prefix.size() : -1;
}
