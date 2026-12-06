#pragma once
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

class QKeyEvent;

// Names a key press the way bindings spell it. Keys that type a character use
// that character ("j", "G", "?"). Other keys use a name in angle brackets, with
// C- for Ctrl, A- for Alt and S- for Shift: "<Space>", "<S-Tab>", "<C-1>", "<A-0>".
// Brackets are "[" and "]", "{" and "}" with Shift, and "<C-[>" and "<C-]>" with Ctrl.
// Returns an empty string for modifier keys alone and for keys with no binding name.
QString keyName(const QKeyEvent &event);

// Turns binding keys into readable text for the help, such as "<C-Tab>" into "Ctrl+Tab".
QString keyLabel(const QString &keys);

// A table of key bindings. Bindings may be sequences of several keys, such as
// "gg"; the keymap then waits for the rest of the sequence.
class Keymap {
public:
    struct Binding {
        QStringList sequence;
        QString section;
        QString description; // Shown in the help.
        QString hint;        // Shown while the rest of the sequence is awaited.
        QString label;       // Replaces the keys in the help.
        std::function<void()> action;
        bool needsDocument = false;
        bool worksWhileEditing = false;
        bool repeats = true;
        bool hidden = false;

        Binding &requireDocument() { needsDocument = true; return *this; }
        Binding &allowWhileEditing() { worksWhileEditing = true; return *this; }
        Binding &noRepeat() { repeats = false; return *this; }
        Binding &withHint(const QString &text) { hint = text; return *this; }
        Binding &shownAs(const QString &text) { label = text; return *this; }
        Binding &hideFromHelp() { hidden = true; return *this; }
    };

    struct Context {
        bool hasDocument = false;
        bool editing = false;    // A text field has focus.
        bool autoRepeat = false; // The key is held down.
    };

    enum class Result {
        Unbound,  // No binding uses the key; let the focused widget have it.
        Pending,  // The key starts or continues a sequence.
        Handled,  // The key completed a binding, or was deliberately ignored.
        Invalid,  // The key does not continue the pending sequence, which is dropped.
    };

    struct Press {
        Result result;
        std::function<void()> action; // Set when a binding should run.
    };

    // Bindings added after this call belong to the named help section.
    void beginSection(const QString &name) { section_ = name; }
    Binding &add(const QString &keys, const QString &description, std::function<void()> action);

    Press press(const QString &key, const Context &context);
    void cancel() { pending_.clear(); }
    bool isPending() const { return !pending_.isEmpty(); }
    QString pendingKeys() const { return pending_.join(QString{}); }
    // Lists the keys that may follow the pending ones, for the status bar.
    QString pendingHint() const;
    const QVector<Binding> &bindings() const { return bindings_; }

private:
    QVector<Binding> bindings_;
    QStringList pending_;
    QString section_;
};
