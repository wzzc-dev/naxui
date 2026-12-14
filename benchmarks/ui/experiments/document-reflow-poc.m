// Build with build-naxui-macos.sh. The Nax document, window and painter stay in use.
#define nu_wrap_text document_standard_wrap
#define nu_measure_wrapped_text document_standard_measure
#define nu_draw_wrapped_text document_standard_draw
#define nu_text document_standard_text
#include "../naxui-frames.m"
#undef nu_wrap_text
#undef nu_measure_wrapped_text
#undef nu_draw_wrapped_text
#undef nu_text

enum { document_cache_slots = 64, document_max_bytes = 640 };
static double document_boundary_margin = 0.05;

#ifdef NAXUI_BENCH_DOCUMENT_DIRECT
typedef struct {
    uint16_t end;
    uint16_t min_width;
    uint16_t max_width;
} document_line_interval_t;

static bool document_reuse_intervals;
static unsigned document_interval_hits;
#endif

typedef struct {
    uint64_t hash;
    int length;
    bool supported;
    char text[document_max_bytes];
    double starts[document_max_bytes];
    double ends[document_max_bytes + 1];
#ifdef NAXUI_BENCH_DOCUMENT_DIRECT
    CGGlyph glyphs[document_max_bytes];
    CGFloat ascent;
    document_line_interval_t intervals[document_max_bytes];
#endif
    int last_width;
    int break_count;
    int breaks[NU_WRAP_MAX_LINES];
} document_metrics_t;

static document_metrics_t document_cache[document_cache_slots];
static double document_isolated_widths[128];
static bool document_configured;
static bool document_candidate;
static bool document_verify;
static bool document_cull;
static unsigned document_wraps;
static unsigned document_reflows;
static unsigned document_boundary_checks;
static unsigned document_prepared;
static unsigned document_skipped_lines;

static bool document_prepare_metrics(document_metrics_t *entry) {
    for (int i = 0; i < entry->length; i++) {
        char c = entry->text[i];
        if (c != ' ' && (c < 'a' || c > 'z')) return false;
    }

    CTLineRef line = nui_shape_line(entry->text, (size_t)entry->length, 13, 0, 0);
    if (!line) return false;
    CFArrayRef runs = CTLineGetGlyphRuns(line);
    CTRunRef run = CFArrayGetCount(runs) == 1 ? CFArrayGetValueAtIndex(runs, 0) : NULL;
    bool supported = run && CTRunGetGlyphCount(run) == entry->length &&
        !(CTRunGetStatus(run) & (kCTRunStatusRightToLeft | kCTRunStatusNonMonotonic));
    if (supported) {
        CGPoint positions[document_max_bytes];
        CFIndex indices[document_max_bytes];
        CTRunGetPositions(run, CFRangeMake(0, 0), positions);
        CTRunGetStringIndices(run, CFRangeMake(0, 0), indices);
#ifdef NAXUI_BENCH_DOCUMENT_DIRECT
        CTRunGetGlyphs(run, CFRangeMake(0, 0), entry->glyphs);
        CTLineGetTypographicBounds(line, &entry->ascent, NULL, NULL);
#endif
        for (int i = 0; i < entry->length; i++) {
            if (indices[i] != i || positions[i].y != 0) {
                supported = false;
                break;
            }
            unsigned char c = (unsigned char)entry->text[i];
            if (document_isolated_widths[c] == 0) {
                CTLineRef isolated = nui_shape_line(entry->text + i, 1, 13, 0, 0);
                if (!isolated) {
                    supported = false;
                    break;
                }
                document_isolated_widths[c] = CTLineGetTypographicBounds(isolated, NULL, NULL, NULL);
                CFRelease(isolated);
            }
            entry->starts[i] = positions[i].x;
            entry->ends[i + 1] = positions[i].x + document_isolated_widths[c];
            if (entry->ends[i + 1] <= entry->ends[i]) {
                supported = false;
                break;
            }
        }
    }
    CFRelease(line);
    return supported;
}

static document_metrics_t *document_metrics(const char *text, int length) {
    uint64_t hash = nui_hash_mix(1469598103934665603ULL, text, (size_t)length);
    size_t slot = hash % document_cache_slots;
    for (int i = 0; i < document_cache_slots; i++, slot = (slot + 1) % document_cache_slots) {
        document_metrics_t *entry = &document_cache[slot];
        if (entry->length == 0) {
            entry->hash = hash;
            entry->length = length;
            memcpy(entry->text, text, (size_t)length);
            entry->supported = document_prepare_metrics(entry);
            if (entry->supported) document_prepared++;
            return entry->supported ? entry : NULL;
        }
        if (entry->hash == hash && entry->length == length &&
            memcmp(entry->text, text, (size_t)length) == 0)
            return entry->supported ? entry : NULL;
    }
    return NULL;
}

static bool document_fits(document_metrics_t *entry, int start, int end, int width,
                          nu_typesetter_cache_t **typesetter) {
    double estimated = entry->ends[end] - entry->starts[start];
    // Shape the exact slice close to a break. The paragraph positions can include
    // spacing from the following character, so use the isolated last advance.
    if (fabs(estimated - width) > document_boundary_margin) return estimated <= width;
    if (!*typesetter)
        *typesetter = nui_typesetter_for(entry->text, entry->length, 13, 0);
    if (!*typesetter) return estimated <= width;
    document_boundary_checks++;
    nu_wrap_candidate_t candidate = nui_wrap_candidate(*typesetter, start, end);
    if (candidate.line) CFRelease(candidate.line);
    return candidate.width <= width;
}

static int document_line_end(document_metrics_t *entry, int start, int width,
                             nu_typesetter_cache_t **typesetter) {
    double origin = entry->starts[start];
    double limit = origin + width;
    int lo = start + 1;
    int hi = entry->length;
#ifdef NAXUI_BENCH_DOCUMENT_DIRECT
    document_line_interval_t *interval = &entry->intervals[start];
    if (document_reuse_intervals && interval->end) {
        if (width >= interval->min_width && width <= interval->max_width) {
            document_interval_hits++;
            return interval->end;
        }
        if (width < interval->min_width) hi = interval->end;
        else lo = interval->end;
    }
#endif
    while (lo < hi) {
        int mid = lo + (hi - lo + 1) / 2;
        if (entry->ends[mid] <= limit) lo = mid;
        else hi = mid - 1;
    }
    int end = lo;
    while (end > start + 1 && !document_fits(entry, start, end, width, typesetter)) end--;
    while (end < entry->length && document_fits(entry, start, end + 1, width, typesetter)) end++;
#ifdef NAXUI_BENCH_DOCUMENT_DIRECT
    if (document_reuse_intervals) {
        // At integer widths outside the boundary margin the estimate decides
        // the break. The current width has already been checked explicitly.
        int min_width = (int)floor(entry->ends[end] - origin + document_boundary_margin) + 1;
        int max_width = end == entry->length ? 1000 :
            (int)ceil(entry->ends[end + 1] - origin - document_boundary_margin) - 1;
        *interval = (document_line_interval_t){end, MIN(width, min_width), MAX(width, max_width)};
    }
#endif
    return end;
}

static int document_wrap(document_metrics_t *entry, int width) {
    if (entry->last_width == width) return entry->break_count;
    document_reflows++;
    int start = 0;
    int count = 0;
    nu_typesetter_cache_t *typesetter = NULL;
    while (start < entry->length && count < NU_WRAP_MAX_LINES) {
        int end = document_line_end(entry, start, width, &typesetter);
        entry->breaks[count++] = end;
        start = end;
    }
    entry->last_width = width;
    entry->break_count = start == entry->length ? count : 0;
    return entry->break_count;
}

static void document_check_breaks(document_metrics_t *entry, int width) {
    int expected_count;
    const int *expected = document_standard_wrap(entry->text, entry->length, 13, 0,
                                                  width, &expected_count);
    if (!expected || expected_count != entry->break_count ||
        memcmp(expected, entry->breaks, (size_t)expected_count * sizeof(int)) != 0) {
        fprintf(stderr, "Document breaks differ for width %d, length %d\n",
                width, entry->length);
        for (int i = 0; i < MAX(expected_count, entry->break_count); i++)
            fprintf(stderr, "line %d expected=%d actual=%d\n", i,
                    i < expected_count ? expected[i] : -1,
                    i < entry->break_count ? entry->breaks[i] : -1);
        exit(1);
    }
}

static void document_report(void) {
    printf("DOCUMENT_WRAP prepared=%u wraps=%u reflows=%u boundary_checks=%u skipped_lines=%u\n",
           document_prepared, document_wraps, document_reflows, document_boundary_checks,
           document_skipped_lines);
#ifdef NAXUI_BENCH_DOCUMENT_DIRECT
    if (document_reuse_intervals) printf("DOCUMENT_INTERVALS hits=%u\n", document_interval_hits);
    printf("DOCUMENT_BOUNDARY margin=%.6f\n", document_boundary_margin);
#endif
}

static void document_configure(void) {
    if (document_configured) return;
    document_configured = true;
    const char *mode = getenv("NAXUI_BENCH_DOCUMENT_REFLOW");
    if (!mode) return;
    document_verify = strcmp(mode, "verify") == 0;
    document_cull = strcmp(mode, "cull") == 0 || strcmp(mode, "both") == 0;
    document_candidate = strcmp(mode, "reflow") == 0 || strcmp(mode, "both") == 0 ||
        document_verify;
    if (!document_candidate && !document_cull) {
        fputs("Unknown document POC mode\n", stderr);
        exit(1);
    }
    atexit(document_report);
}

const int *nu_wrap_text(const char *text, int length, int size, int bold,
                        int width, int *count) {
    document_configure();
    if (!document_candidate || length <= 64 || length >= document_max_bytes ||
        size != 13 || bold || width < 100 || width > 1000)
        return document_standard_wrap(text, length, size, bold, width, count);
    document_metrics_t *entry = document_metrics(text, length);
    if (!entry) return document_standard_wrap(text, length, size, bold, width, count);
    int result = document_wrap(entry, width);
    if (!result) return document_standard_wrap(text, length, size, bold, width, count);
    document_wraps++;
    if (document_verify) document_check_breaks(entry, width);
    *count = result;
    return entry->breaks;
}

int nu_measure_wrapped_text(const char *text, int length, int size, int bold, int width,
                            int *count) {
    document_configure();
    if (!document_candidate) return document_standard_measure(text, length, size, bold, width, count);
    nu_wrap_text(text, length, size, bold, width, count);
    return *count ? nu_measure_text(text, size, bold) : 0;
}

int nu_draw_wrapped_text(const char *text, int length, const nu_paragraph_paint_t *paint) {
    document_configure();
    if (document_candidate || document_cull) return 0;
    return document_standard_draw(text, length, paint);
}

void nu_text(int x, int y, const char *text, int size, int bold, int rgb, int alpha) {
    document_configure();
    if (document_cull && size == 13 && !bold) {
        CGRect clip = nui_current_clip();
        int margin = 2 * size;
        if (y - margin >= CGRectGetMaxY(clip) || y + margin <= CGRectGetMinY(clip)) {
            document_skipped_lines++;
            return;
        }
    }
    document_standard_text(x, y, text, size, bold, rgb, alpha);
}

#ifdef NAXUI_BENCH_DOCUMENT_DIRECT
#include "document-reflow-direct.inc"
#endif
