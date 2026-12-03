#pragma once
#include <QColor>
#include <QMetaType>
#include <QPointF>
#include <QString>
#include <QVector>

// Coordinates and pen width are fractions of the page, independent of zoom.
struct Annotation {
    enum class Kind { Highlight, Ink, Text, TextHighlight };
    int page = 0;
    Kind kind = Kind::Ink;
    QColor color = QColor("#e5b93f");
    double width = 0.004;
    QVector<QPointF> points;
    QString text;
};

struct Bookmark {
    int id;
    int page;
    QPointF position;
    QString name;
};

inline bool operator==(const Annotation &a, const Annotation &b)
{
    return a.page == b.page && a.kind == b.kind && a.color == b.color &&
        a.width == b.width && a.points == b.points && a.text == b.text;
}

inline bool operator==(const Bookmark &a, const Bookmark &b)
{
    return a.id == b.id && a.page == b.page && a.position == b.position && a.name == b.name;
}

class AnnotationStore {
public:
    QVector<Annotation> items;
    QVector<Bookmark> bookmarks;
    int nextBookmarkId = 1;
    bool load(const QString &pdfPath, const QString &fingerprint, int pageCount, QString &error);
    bool saveMerged(const QString &path, const QString &fingerprint, int pageCount,
        const AnnotationStore &base, bool &changed, QString &error);
    bool save(const QString &pdfPath, const QString &fingerprint, QString &error) const;
};

Q_DECLARE_METATYPE(Annotation)
