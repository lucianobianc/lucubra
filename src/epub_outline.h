#pragma once
#include "document.h"
#include "mupdf_compat.h"

QVector<OutlineEntry> readEpubOutline(fz_context *context, fz_document *document,
    const QString &path, int pageCount);
