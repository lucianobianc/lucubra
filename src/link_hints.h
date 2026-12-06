#pragma once
#include "document.h"
#include <QWidget>

class DocumentView;

// Vimium-style link hints: a short label over every link in view. Typing a
// label follows its link. Labels use home-row letters and all have the same
// length, so no label is the beginning of another.
class LinkHints : public QWidget {
    Q_OBJECT
public:
    explicit LinkHints(DocumentView *view);
    // Labels the links on the visible part of the pages. Returns false when there are none.
    bool begin(const Document &document);
    void cancel();
    bool isActive() const { return isVisible(); }
    // Handles a key name from keyName() while active: a letter, "<BS>" or "<Esc>".
    void handleKey(const QString &key);
signals:
    void linkChosen(const DocumentLink &link);
protected:
    void paintEvent(QPaintEvent *event) override;
private:
    struct Hint {
        QString label;
        QRect bounds; // The link, in viewport coordinates.
        DocumentLink link;
    };
    static QStringList labels(int count);
    DocumentView *view_;
    QVector<Hint> hints_;
    QString typed_;
};
