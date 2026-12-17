#include "keymap.h"
#include <QKeyEvent>

namespace {
constexpr int MaximumCountDigits = 4; // Up to 9999, enough for any page or tab.

QString namedKey(int key)
{
    switch (key) {
    case Qt::Key_Space: return QStringLiteral("Space");
    case Qt::Key_Tab: return QStringLiteral("Tab");
    case Qt::Key_Return:
    case Qt::Key_Enter: return QStringLiteral("CR");
    case Qt::Key_Escape: return QStringLiteral("Esc");
    case Qt::Key_Backspace: return QStringLiteral("BS");
    case Qt::Key_Home: return QStringLiteral("Home");
    case Qt::Key_End: return QStringLiteral("End");
    default: return {};
    }
}

bool isModifierKey(int key)
{
    return key == Qt::Key_Shift || key == Qt::Key_Control || key == Qt::Key_Alt ||
        key == Qt::Key_Meta || key == Qt::Key_AltGr;
}

QStringList splitKeys(const QString &keys)
{
    QStringList sequence;
    for (qsizetype i = 0; i < keys.size(); ++i) {
        const auto end = keys[i] == '<' ? keys.indexOf('>', i) : -1;
        if (end > i + 1) {
            sequence.append(keys.mid(i, end - i + 1));
            i = end;
        } else {
            sequence.append(keys[i]);
        }
    }
    return sequence;
}

bool startsWith(const QStringList &sequence, const QStringList &prefix)
{
    return sequence.size() > prefix.size() && sequence.mid(0, prefix.size()) == prefix;
}
}

QString keyName(const QKeyEvent &event)
{
    const int key = event.key();
    const auto modifiers = event.modifiers() & ~Qt::KeypadModifier;
    const auto text = event.text();
    if (isModifierKey(key) || modifiers.testFlag(Qt::MetaModifier)) return {};
    const bool shift = modifiers.testFlag(Qt::ShiftModifier);
    const bool control = modifiers.testFlag(Qt::ControlModifier);
    const bool alt = modifiers.testFlag(Qt::AltModifier);

    // Shift may report braces, and Ctrl may report a control character instead of text.
    const bool left = key == Qt::Key_BracketLeft || key == Qt::Key_BraceLeft || text == "[" || text == "{";
    const bool right = key == Qt::Key_BracketRight || key == Qt::Key_BraceRight || text == "]" || text == "}";
    if ((left || right) && !alt && !(control && shift)) {
        if (control) return left ? QStringLiteral("<C-[>") : QStringLiteral("<C-]>");
        const bool brace = shift || key == Qt::Key_BraceLeft || key == Qt::Key_BraceRight;
        return brace ? (left ? QStringLiteral("{") : QStringLiteral("}"))
                     : (left ? QStringLiteral("[") : QStringLiteral("]"));
    }

    QString prefix;
    if (control) prefix += QStringLiteral("C-");
    if (alt) prefix += QStringLiteral("A-");
    if (key == Qt::Key_Backtab) return QStringLiteral("<%1S-Tab>").arg(prefix);
    if (const auto name = namedKey(key); !name.isEmpty())
        return QStringLiteral("<%1%2%3>").arg(prefix, shift ? QStringLiteral("S-") : QString{}, name);
    const bool letter = key >= Qt::Key_A && key <= Qt::Key_Z;
    const bool digit = key >= Qt::Key_0 && key <= Qt::Key_9;
    if (control || alt) {
        if (!letter && !digit) return {};
        const QChar character = letter ? QChar(key).toLower() : QChar(key);
        return QStringLiteral("<%1%2%3>").arg(prefix, shift ? QStringLiteral("S-") : QString{}, character);
    }
    // Some platforms deliver lowercase text with Shift, so trust the key code for letters.
    if (letter && shift) return QString(QChar(key));
    if (text.size() == 1 && text[0].isPrint()) return text;
    return {};
}

QString keyLabel(const QString &keys)
{
    QStringList labels;
    for (auto key : splitKeys(keys)) {
        if (key.size() < 3 || !key.startsWith('<')) {
            labels.append(key);
            continue;
        }
        key = key.mid(1, key.size() - 2);
        key.replace(QStringLiteral("C-"), QStringLiteral("Ctrl+"));
        key.replace(QStringLiteral("A-"), QStringLiteral("Alt+"));
        key.replace(QStringLiteral("S-"), QStringLiteral("Shift+"));
        key.replace(QStringLiteral("CR"), QStringLiteral("Enter"));
        labels.append(key);
    }
    return labels.join(QString{});
}

Keymap::Binding &Keymap::add(const QString &keys, const QString &description, std::function<void()> action)
{
    return addCounted(keys, description, [action = std::move(action)](int) { action(); });
}

Keymap::Binding &Keymap::addCounted(const QString &keys, const QString &description, std::function<void(int count)> action)
{
    Binding binding;
    binding.sequence = splitKeys(keys);
    binding.section = section_;
    binding.description = description;
    binding.action = std::move(action);
    bindings_.append(binding);
    return bindings_.last();
}

Keymap::Press Keymap::press(const QString &key, const Context &context)
{
    // While typing, only bindings meant for text fields apply, and only as single keys.
    if (context.editing) {
        for (const auto &binding : bindings_) {
            if (binding.worksWhileEditing && binding.sequence == QStringList{key} &&
                    (!binding.needsDocument || context.hasDocument))
                return {Result::Handled, [action = binding.action] { action(0); }};
        }
        return {Result::Unbound, {}};
    }

    // Digits before a sequence form a count; 0 only continues one.
    const bool digit = key.size() == 1 && key[0].isDigit() && (key != "0" || !count_.isEmpty());
    if (digit && pending_.isEmpty()) {
        if (!context.autoRepeat && count_.size() < MaximumCountDigits) count_ += key;
        return {Result::Pending, {}};
    }

    const auto sequence = pending_ + QStringList{key};
    const Binding *exact = nullptr;
    bool longer = false;
    for (const auto &binding : bindings_) {
        if (binding.needsDocument && !context.hasDocument) continue;
        if (binding.sequence == sequence) exact = &binding;
        else if (startsWith(binding.sequence, sequence)) longer = true;
    }
    // A held key never builds a sequence.
    if (context.autoRepeat && (isPending() || longer)) return {Result::Handled, {}};
    const bool wasPending = isPending();
    if (exact) {
        const int count = count_.toInt();
        cancel();
        if (context.autoRepeat && !exact->repeats) return {Result::Handled, {}};
        return {Result::Handled, [action = exact->action, count] { action(count); }};
    }
    if (longer) {
        pending_ = sequence;
        return {Result::Pending, {}};
    }
    cancel();
    return {wasPending ? Result::Invalid : Result::Unbound, {}};
}

QString Keymap::pendingHint() const
{
    if (pending_.isEmpty()) return count_ + QStringLiteral(": count for the next command · Esc cancel");
    // Neighboring continuations with the same text are shown as a range, such as "a–z mark".
    struct Continuation {
        QString first, last, text;
    };
    QVector<Continuation> continuations;
    for (const auto &binding : bindings_) {
        if (!startsWith(binding.sequence, pending_)) continue;
        const auto rest = binding.sequence.mid(pending_.size()).join(QString{});
        const auto text = binding.hint.isEmpty() ? binding.description : binding.hint;
        if (!continuations.isEmpty() && continuations.last().text == text) continuations.last().last = rest;
        else continuations.append({rest, rest, text});
    }
    QStringList parts;
    for (const auto &continuation : continuations) {
        const auto keys = continuation.first == continuation.last ? continuation.first
            : continuation.first + QChar(0x2013) + continuation.last;
        parts.append(keys + ' ' + continuation.text);
    }
    parts.append(QStringLiteral("Esc cancel"));
    return pendingKeys() + QStringLiteral(": ") + parts.join(QStringLiteral(" · "));
}
