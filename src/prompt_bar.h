#pragma once
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <functional>

class QLineEdit;
class QStatusBar;
class QWidget;

// The single-line input in the bottom bar used for paths, numbers, names and titles.
// Each request describes what to ask and what to do with the answer.
class PromptBar : public QObject {
    Q_OBJECT
public:
    struct Request {
        QString hint;
        QString text; // Initial text, selected so typing replaces it.
        // Receives the trimmed text on Enter. It calls finish() when done, or
        // showError() to keep the prompt open.
        std::function<void(const QString &value)> accept;
        // Optional. Returns the texts that may replace the current text on Tab.
        std::function<QStringList(const QString &prefix)> complete;
    };

    explicit PromptBar(QStatusBar *bar);
    void begin(Request request);
    void finish();
    void showError(const QString &message);
    void setText(const QString &text);
    bool isActive() const { return active_; }
    QLineEdit *input() const { return input_; }

signals:
    // Emitted when the prompt closes, with the widget that had focus before it opened.
    void finished(QWidget *previousFocus);

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void complete();

    QStatusBar *bar_;
    QLineEdit *input_;
    Request request_;
    QPointer<QWidget> previousFocus_;
    qsizetype completionPrefixEnd_ = -1; // Set while Tab cycles through candidates.
    bool active_ = false;
};
