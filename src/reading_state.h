#pragma once
#include <QPoint>
#include <QString>
#include <QVariantMap>
#include <array>
#include <optional>

// Color adjustments for one reading theme, in percent.
struct FilterSettings {
    int intensity = 100;  // 0 shows original colors, 100 the full theme.
    int contrast = 100;   // 0–200, 100 is neutral.
    int saturation = 100; // 0–200, 100 is neutral.
    FilterSettings bounded() const;
};

// One entry per reading theme, in the order of PageCanvas::Theme. Light keeps the
// original colors, so its entry is never used. Each tab has its own filters, and a
// new tab starts from the defaults.
using ThemeFilters = std::array<FilterSettings, 4>;

// Everything needed to reopen a document where and how it was being read.
struct ReadingState {
    QString path;
    int page = 0;
    QPoint scrollPosition;
    int theme = 0;
    double zoom = 1;
    int rotation = 0; // Quarter turns clockwise.
    bool twoPages = false;
    bool outlineVisible = true;
    bool bookmarksVisible = false;
    // Missing when a saved session did not record filters; the defaults apply then.
    std::optional<ThemeFilters> filters;

    // The map format is stored in the settings for session restore.
    QVariantMap toVariant() const;
    static ReadingState fromVariant(const QVariantMap &map);
};
