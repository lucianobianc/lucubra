#pragma once
#include <QObject>
#include <QRectF>
#include <QTimer>
#include <QVector>

class Document;
class DocumentView;
class QLineEdit;
class QLabel;
class QStatusBar;

// Owns the search interaction and incremental scan for one document tab.
class ReaderSearch : public QObject {
    Q_OBJECT
public:
    ReaderSearch(const Document &document, DocumentView *view, QStatusBar *bar);
    void begin();
    void stop();
    void moveMatch(int direction);
    bool isActive() const { return active_; }
    QLineEdit *input() const { return input_; }
private:
    void submit();
    void scanPage();
    void showMatch();

    const Document &document_;
    DocumentView *view_;
    QLineEdit *input_;
    QLabel *status_;
    QTimer timer_;
    struct Match {
        int page;
        QRectF bounds;
    };
    QVector<Match> matches_;
    qsizetype match_ = -1;
    int nextPage_ = 0;
    int startPage_ = 0;
    bool active_ = false;
};
