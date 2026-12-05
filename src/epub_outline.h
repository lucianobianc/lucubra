#pragma once
#include "document.h"
#include <mupdf/fitz.h>

QVector<OutlineEntry> readEpubOutline(fz_context *context, fz_document *document,
    const QString &path, int pageCount);
