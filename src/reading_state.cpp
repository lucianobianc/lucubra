#include "reading_state.h"
#include <QSettings>
#include <QVariantList>

namespace {
// Settings keys, and session keys holding one value per theme.
constexpr auto IntensityKey = "filterIntensity";
constexpr auto ContrastKey = "filterContrast";
constexpr auto SaturationKey = "filterSaturation";
constexpr auto IntensitiesKey = "filterIntensities";
constexpr auto ContrastsKey = "filterContrasts";
constexpr auto SaturationsKey = "filterSaturations";

QString themeKey(const char *key, int theme)
{
    return QStringLiteral("%1/%2").arg(QLatin1String(key)).arg(theme);
}

QVariantList perTheme(const ThemeFilters &filters, int FilterSettings::*value)
{
    QVariantList values;
    for (const auto &filter : filters) values.append(filter.*value);
    return values;
}

void readPerTheme(const QVariantMap &map, const char *key, ThemeFilters &filters, int FilterSettings::*value)
{
    const auto values = map.value(QLatin1String(key)).toList();
    for (int theme = 1; theme < values.size() && theme < int(filters.size()); ++theme)
        filters[theme].*value = values[theme].toInt();
}
}

FilterSettings FilterSettings::bounded() const
{
    return {qBound(0, intensity, 100), qBound(0, contrast, 200), qBound(0, saturation, 200)};
}

ThemeFilters savedThemeFilters()
{
    QSettings settings;
    ThemeFilters filters;
    for (int theme = 1; theme < int(filters.size()); ++theme) {
        filters[theme] = FilterSettings{
            settings.value(themeKey(IntensityKey, theme), 100).toInt(),
            settings.value(themeKey(ContrastKey, theme), 100).toInt(),
            settings.value(themeKey(SaturationKey, theme), 100).toInt(),
        }.bounded();
    }
    return filters;
}

void saveThemeFilter(int theme, const FilterSettings &filter)
{
    QSettings settings;
    settings.setValue(themeKey(IntensityKey, theme), filter.intensity);
    settings.setValue(themeKey(ContrastKey, theme), filter.contrast);
    settings.setValue(themeKey(SaturationKey, theme), filter.saturation);
}

QVariantMap ReadingState::toVariant() const
{
    QVariantMap map{
        {"path", path}, {"page", page}, {"scrollPosition", scrollPosition},
        {"theme", theme}, {"zoom", zoom}, {"rotation", rotation}, {"twoPages", twoPages},
        {"outlineVisible", outlineVisible}, {"bookmarksVisible", bookmarksVisible},
    };
    if (filters) {
        map.insert(IntensitiesKey, perTheme(*filters, &FilterSettings::intensity));
        map.insert(ContrastsKey, perTheme(*filters, &FilterSettings::contrast));
        map.insert(SaturationsKey, perTheme(*filters, &FilterSettings::saturation));
    }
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
    if (map.contains(IntensitiesKey) || map.contains(ContrastsKey) || map.contains(SaturationsKey)) {
        // Older sessions record only some of the filters; the others keep their saved values.
        auto filters = savedThemeFilters();
        readPerTheme(map, IntensitiesKey, filters, &FilterSettings::intensity);
        readPerTheme(map, ContrastsKey, filters, &FilterSettings::contrast);
        readPerTheme(map, SaturationsKey, filters, &FilterSettings::saturation);
        for (auto &filter : filters) filter = filter.bounded();
        state.filters = filters;
    }
    return state;
}
