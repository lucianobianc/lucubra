#pragma once
#include <QStringList>

// The most recently opened documents, newest first.
QStringList recentFiles();
void rememberRecentFile(const QString &path);
