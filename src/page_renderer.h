#pragma once
#include "page_canvas.h"
#include <QObject>
#include <QThreadPool>
#include <atomic>
#include <memory>

class PageRenderer : public QObject {
    Q_OBJECT
public:
    explicit PageRenderer(QObject *parent = nullptr);
    ~PageRenderer() override;
    void setDocument(const QString &path);
    void cancel();
    void request(int page, double zoom, PageCanvas::Theme theme, QImage original = {}, QVector<DocumentLink> links = {}, int intensity = 100, int contrast = 100, int saturation = 100);
signals:
    void finished(int page, PageCanvas::Theme theme,
        QImage original, QImage display, bool cancelled, QVector<DocumentLink> links);
private:
    struct Session;
    std::shared_ptr<Session> session_;
    std::atomic<quint64> generation_{0};
    QThreadPool pool_;
};
