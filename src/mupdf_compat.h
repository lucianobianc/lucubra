#pragma once
// Lets the MuPDF backend build with MuPDF 1.23 and newer. The rest of the
// backend uses the 1.24 API; this header supplies what 1.23 lacks.
#include <mupdf/fitz.h>

#if FZ_VERSION_MAJOR < 1 || (FZ_VERSION_MAJOR == 1 && FZ_VERSION_MINOR < 23)
#error "The MuPDF backend requires MuPDF 1.23 or newer"
#endif

#if FZ_VERSION_MAJOR == 1 && FZ_VERSION_MINOR < 24
#include <vector>

// MuPDF 1.23 prints errors when they are thrown, so there is nothing left to report.
inline void fz_report_error(fz_context *) {}

#define FZ_ERROR_FORMAT FZ_ERROR_SYNTAX

// Calls the callback once per match with the quads that make up that match,
// like the 1.24 function of the same name.
typedef int (fz_search_callback_fn)(fz_context *ctx, void *opaque, int quadCount, fz_quad *quads);

inline int fz_search_stext_page_cb(fz_context *ctx, fz_stext_page *text, const char *needle,
    fz_search_callback_fn *callback, void *opaque)
{
    constexpr int MaximumQuads = 4096;
    std::vector<fz_quad> quads(MaximumQuads);
    std::vector<int> matchStarts(MaximumQuads);
    const int count = fz_search_stext_page(ctx, text, needle, matchStarts.data(), quads.data(), MaximumQuads);
    int matches = 0;
    for (int first = 0; first < count;) {
        int last = first + 1;
        while (last < count && !matchStarts[last]) ++last;
        ++matches;
        if (callback(ctx, opaque, last - first, &quads[first])) break;
        first = last;
    }
    return matches;
}
#endif
