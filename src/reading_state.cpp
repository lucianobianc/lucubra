#include "reading_state.h"

namespace {
// Marks are stored as {"a": [page, x, y]}.
QVariantMap savedMarks(const QMap<QChar, Mark> &marks)
{
    QVariantMap saved;
    for (auto mark = marks.cbegin(); mark != marks.cend(); ++mark)
        saved.insert(mark.key(), QVariantList{mark->page, mark->position.x(), mark->position.y()});
    return saved;
}
}

QVariantMap ReadingState::toVariant() const
{
    QVariantMap map{
        {"path", path}, {"page", page}, {"scrollPosition", scrollPosition},
        {"theme", theme}, {"zoom", zoom}, {"rotation", rotation}, {"twoPages", twoPages},
        {"outlineVisible", outlineVisible}, {"bookmarksVisible", bookmarksVisible},
    };
    if (!marks.isEmpty()) map.insert("marks", savedMarks(marks));
    return map;
}

ReadingState ReadingState::fromVariant(const QVariantMap &map)
{
    ReadingState state;
    state.path = map.value("path").toString();
    state.page = map.value("page", 0).toInt();
    state.scrollPosition = map.value("scrollPosition").toPoint();
    state.theme = map.value("theme", 0).toInt();
    state.zoom = map.value("zoom", 1.0).toDouble();
    state.rotation = map.value("rotation", 0).toInt();
    state.twoPages = map.value("twoPages", false).toBool();
    state.outlineVisible = map.value("outlineVisible", true).toBool();
    state.bookmarksVisible = map.value("bookmarksVisible", false).toBool();
    const auto marks = map.value("marks").toMap();
    for (auto mark = marks.cbegin(); mark != marks.cend(); ++mark) {
        const auto values = mark.value().toList();
        if (mark.key().size() != 1 || values.size() != 3) continue;
        state.marks.insert(mark.key().front(), {values[0].toInt(), {values[1].toDouble(), values[2].toDouble()}});
    }
    return state;
}
