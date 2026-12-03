#include "annotations.h"
#include <QFile>
#include <QLockFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>

bool AnnotationStore::load(const QString &path, const QString &fingerprint, int pageCount, QString &error)
{
    items.clear();
    bookmarks.clear();
    nextBookmarkId = 1;
    QFile file(path + ".lucubra.json");
    // Read annotations from earlier versions when no file with the current name exists.
    // Saving always uses the current name and leaves the legacy file intact.
    if (!file.exists()) file.setFileName(path + ".nightreader.json");
    if (!file.exists()) file.setFileName(path + ".vireo.json");
    if (!file.exists()) return true;
    if (!file.open(QIODevice::ReadOnly) || file.size() > 32 * 1024 * 1024) {
        error = QStringLiteral("Could not read the annotation file (limit: 32 MB).");
        return false;
    }
    QJsonParseError parseError;
    const auto json = QJsonDocument::fromJson(file.readAll(), &parseError);
    const auto root = json.object();
    if (parseError.error != QJsonParseError::NoError || root["version"].toInt() != 1 ||
        root["sha256"].toString() != fingerprint || !root["annotations"].isArray()) {
        error = QStringLiteral("The annotation file is invalid or belongs to another PDF. It will not be overwritten.");
        return false;
    }
    QVector<Annotation> loaded;
    for (const auto &value : root["annotations"].toArray()) {
        const auto object = value.toObject();
        Annotation mark;
        mark.page = object["page"].toInt(-1);
        const auto kind = object["kind"].toString();
        mark.kind = kind == "highlight" ? Annotation::Kind::Highlight :
            kind == "text-highlight" ? Annotation::Kind::TextHighlight :
            kind == "text" ? Annotation::Kind::Text : Annotation::Kind::Ink;
        mark.text = object["text"].toString();
        mark.color = QColor(object["color"].toString());
        mark.width = object["width"].toDouble(-1);
        bool valid = object["points"].isArray() && mark.page >= 0 && mark.page < pageCount &&
            (kind == "highlight" || kind == "text-highlight" || kind == "ink" || kind == "text") && mark.color.isValid() &&
            std::isfinite(mark.width) && mark.width > 0 && mark.width <= 0.1;
        for (const auto &pointValue : object["points"].toArray()) {
            const auto point = pointValue.toArray();
            const double x = point.size() == 2 ? point[0].toDouble(-1) : -1;
            const double y = point.size() == 2 ? point[1].toDouble(-1) : -1;
            valid = valid && x >= 0 && x <= 1 && y >= 0 && y <= 1;
            mark.points.append({x, y});
        }
        const bool validPointCount = mark.kind == Annotation::Kind::Ink ? mark.points.size() >= 2 :
            mark.kind == Annotation::Kind::TextHighlight ? mark.points.size() >= 2 && mark.points.size() % 2 == 0 :
            mark.points.size() == 2;
        valid = valid && validPointCount
            && (mark.kind != Annotation::Kind::Text || (!mark.text.trimmed().isEmpty() && mark.text.size() <= 10000));
        if (!valid) {
            error = QStringLiteral("The annotations contain invalid data. The file will not be overwritten.");
            return false;
        }
        loaded.append(mark);
    }
    QVector<Bookmark> loadedBookmarks;
    QSet<int> ids;
    int minimumNextId = 1;
    if (root.contains("bookmarks") && !root["bookmarks"].isArray()) {
        error = QStringLiteral("The bookmark list is invalid. The file will not be overwritten.");
        return false;
    }
    for (const auto &value : root["bookmarks"].toArray()) {
        const auto mark = value.toObject();
        const int id = mark["id"].toInt(-1);
        const int page = mark["page"].toInt(-1);
        const double x = mark["x"].toDouble(-1);
        const double y = mark["y"].toDouble(-1);
        if (id < 1 || id == std::numeric_limits<int>::max() || ids.contains(id) ||
            page < 0 || page >= pageCount || !(x >= 0 && x <= 1 && y >= 0 && y <= 1) ||
            !mark["name"].isString()) {
            error = QStringLiteral("The bookmarks contain invalid data. The file will not be overwritten.");
            return false;
        }
        ids.insert(id);
        minimumNextId = std::max(minimumNextId, id + 1);
        loadedBookmarks.append({id, page, {x, y}, mark["name"].toString()});
    }
    const int nextId = root.contains("nextBookmarkId") ? root["nextBookmarkId"].toInt(-1) : minimumNextId;
    if (nextId < minimumNextId) {
        error = QStringLiteral("The bookmark numbering is invalid. The file will not be overwritten.");
        return false;
    }
    items = std::move(loaded);
    bookmarks = std::move(loadedBookmarks);
    nextBookmarkId = nextId;
    return true;
}

bool AnnotationStore::save(const QString &path, const QString &fingerprint, QString &error) const
{
    QJsonArray marks;
    for (const auto &mark : items) {
        QJsonArray points;
        for (const auto &point : mark.points) points.append(QJsonArray{point.x(), point.y()});
        marks.append(QJsonObject{{"page", mark.page},
            {"kind", mark.kind == Annotation::Kind::Highlight ? "highlight" :
                mark.kind == Annotation::Kind::TextHighlight ? "text-highlight" :
                mark.kind == Annotation::Kind::Text ? "text" : "ink"},
            {"text", mark.text}, {"color", mark.color.name(QColor::HexArgb)}, {"width", mark.width}, {"points", points}});
    }
    QSaveFile file(path + ".lucubra.json");
    QJsonArray savedBookmarks;
    for (const auto &mark : bookmarks) {
        savedBookmarks.append(QJsonObject{{"id", mark.id}, {"page", mark.page}, {"x", mark.position.x()},
            {"y", mark.position.y()}, {"name", mark.name}});
    }
    const QByteArray data = QJsonDocument(QJsonObject{{"version", 1}, {"sha256", fingerprint},
        {"annotations", marks}, {"bookmarks", savedBookmarks}, {"nextBookmarkId", nextBookmarkId}}).toJson();
    if (data.size() > 32 * 1024 * 1024) {
        error = QStringLiteral("Could not save annotations: ") + QStringLiteral("The annotation file exceeds the 32 MB limit.");
        return false;
    }
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        error = QStringLiteral("Could not save annotations: ") + file.errorString();
        return false;
    }
    return true;
}

bool AnnotationStore::saveMerged(const QString &path, const QString &fingerprint, int pageCount,
    const AnnotationStore &base, bool &changed, QString &error)
{
    QLockFile lock(path + ".lucubra.lock");
    if (!lock.tryLock(250)) {
        error = QStringLiteral("Could not lock the annotation file.");
        return false;
    }
    AnnotationStore merged;
    if (!merged.load(path, fingerprint, pageCount, error)) return false;
    changed = QFile::exists(path + ".lucubra.json") && (merged.items != base.items ||
        merged.bookmarks != base.bookmarks || merged.nextBookmarkId != base.nextBookmarkId);
    if (!changed) return save(path, fingerprint, error);
    // Replay local edits onto the latest committed snapshot under the writer lock.
    auto additions = this->items;
    for (const auto &old : base.items)
        if (!additions.removeOne(old)) merged.items.removeOne(old);
    merged.items += additions;
    for (const auto &old : base.bookmarks) {
        const auto sameId = [id = old.id](const Bookmark &m) { return m.id == id; };
        const auto local = std::find_if(this->bookmarks.cbegin(), this->bookmarks.cend(), sameId);
        if (local == this->bookmarks.cend()) merged.bookmarks.removeIf(sameId);
        else if (local->name != old.name) {
            auto remote = std::find_if(merged.bookmarks.begin(), merged.bookmarks.end(), sameId);
            if (remote != merged.bookmarks.end()) remote->name = local->name;
        }
    }
    for (auto mark : this->bookmarks) {
        if (mark.id < base.nextBookmarkId) continue;
        if (merged.nextBookmarkId == std::numeric_limits<int>::max()) {
            error = QStringLiteral("No more bookmark numbers are available.");
            return false;
        }
        mark.id = merged.nextBookmarkId++;
        merged.bookmarks.append(mark);
    }
    if (!merged.save(path, fingerprint, error)) return false;
    *this = std::move(merged);
    return true;
}
