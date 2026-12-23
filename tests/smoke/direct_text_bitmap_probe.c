#include "platform.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct _cairo cairo_t;
typedef struct _cairo_surface cairo_surface_t;

extern cairo_surface_t *cairo_image_surface_create(int format, int width,
                                                   int height);
extern unsigned char *cairo_image_surface_get_data(cairo_surface_t *surface);
extern int cairo_image_surface_get_stride(cairo_surface_t *surface);
extern cairo_t *cairo_create(cairo_surface_t *surface);
extern void cairo_destroy(cairo_t *cr);
extern void cairo_surface_destroy(cairo_surface_t *surface);
extern void cairo_surface_flush(cairo_surface_t *surface);
extern void cairo_set_source_rgba(cairo_t *cr, double r, double g, double b,
                                  double a);
extern void cairo_paint(cairo_t *cr);

extern int nu_measure_text_ex(const char *text, int size, int weight,
                              int italic, int selector, const char *family,
                              int spacing_milli);
extern int ntx_draw_text_styled_ex(cairo_t *cr, const char *text, int x, int y,
                                   int size, int bold, int italic, int rgb,
                                   int alpha, const char *family,
                                   int spacing_milli);

extern int ntx_text_glyph_atlas_enabled(void);
extern int ntx_text_glyph_atlas_hits(void);
extern int ntx_text_glyph_atlas_rasterizations(void);
extern int ntx_text_glyph_atlas_fallbacks(void);
extern int ntx_text_glyph_atlas_glyphs(void);
extern int ntx_text_glyph_atlas_disabled_calls(void);
extern int ntx_text_glyph_atlas_idle_destroys(void);

#define CAIRO_FORMAT_ARGB32 0
#define REFERENCE_PAD 32

typedef struct {
    const char *label;
    const char *text;
    int size;
    int weight;
    int italic;
    const char *family;
    int spacing_milli;
} fixture_t;

static int failures;

static void check(int condition, const char *label, const char *message) {
    if (condition) return;
    fprintf(stderr, "FAIL: %s: %s\n", label, message);
    failures += 1;
}

static int run_fixture(const fixture_t *fixture) {
    naxui_text_bitmap_t bitmap;
    cairo_surface_t *surface;
    cairo_t *cr;
    unsigned char *data;
    int stride;
    int ref_width;
    int ref_height;
    int mismatches = 0;
    int escaped = 0;
    int first_mismatch_x = -1;
    int first_mismatch_y = -1;
    int first_escaped_x = -1;
    int first_escaped_y = -1;
    int ink = 0;
    int partial = 0;
    int px;
    int py;
    int measured_width;
    int measured_ascent;
    int measured_descent;
    memset(&bitmap, 0, sizeof(bitmap));
    int ok = nu_text_bitmap_ex(
        fixture->text, fixture->size, fixture->weight, fixture->italic,
        fixture->family, fixture->spacing_milli, &bitmap);
    check(ok == 1, fixture->label, "nu_text_bitmap_ex returned 0");
    if (!ok) return 0;
    check(bitmap.coverage != NULL, fixture->label, "coverage is null");
    check(bitmap.width > 0 && bitmap.height > 0, fixture->label,
          "bitmap dimensions are not positive");
    check(bitmap.origin_x <= 0 && bitmap.origin_y <= 0, fixture->label,
          "line-box origin is not signed non-positive");
    check(bitmap.baseline >= 0 && bitmap.baseline < bitmap.height,
          fixture->label, "baseline is outside the bitmap");
    if (!bitmap.coverage || bitmap.width <= 0 || bitmap.height <= 0) {
        nu_text_bitmap_free(&bitmap);
        return 0;
    }
    size_t pixels = (size_t) bitmap.width * (size_t) bitmap.height;
    size_t index;
    for (index = 0; index < pixels; index++) {
        unsigned char value = bitmap.coverage[index];
        if (value != 0) ink++;
        if (value != 0 && value != 255) partial++;
    }
    check(ink > 0, fixture->label, "coverage bitmap is empty");

    measured_width = nu_measure_text_ex(
        fixture->text, fixture->size, fixture->weight, fixture->italic, 0,
        fixture->family, fixture->spacing_milli);
    measured_ascent = nu_measure_text_ex(
        fixture->text, fixture->size, fixture->weight, fixture->italic, 1,
        fixture->family, fixture->spacing_milli);
    measured_descent = nu_measure_text_ex(
        fixture->text, fixture->size, fixture->weight, fixture->italic, 2,
        fixture->family, fixture->spacing_milli);
    check(measured_width > 0, fixture->label, "measurement width is invalid");
    check(measured_ascent > 0 && measured_descent >= 0, fixture->label,
          "measurement baseline metrics are invalid");
    check(bitmap.baseline == measured_ascent - bitmap.origin_y,
          fixture->label, "baseline disagrees with measured ascent");
    check(bitmap.width >= measured_width + 1 - bitmap.origin_x,
          fixture->label, "width clipped the measured logical advance");
    check(bitmap.height >= measured_ascent + measured_descent + 2 -
                          bitmap.origin_y,
          fixture->label, "height clipped measured ascent and descent");

    ref_width = bitmap.width + REFERENCE_PAD * 2;
    ref_height = bitmap.height + REFERENCE_PAD * 2;
    surface =
        cairo_image_surface_create(CAIRO_FORMAT_ARGB32, ref_width, ref_height);
    cr = surface ? cairo_create(surface) : NULL;
    check(surface != NULL && cr != NULL, fixture->label,
          "reference Cairo surface creation failed");
    if (!surface || !cr) {
        if (cr) cairo_destroy(cr);
        if (surface) cairo_surface_destroy(surface);
        nu_text_bitmap_free(&bitmap);
        return 0;
    }
    cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.0);
    cairo_paint(cr);
    int draw_ok = ntx_draw_text_styled_ex(
        cr, fixture->text, REFERENCE_PAD - bitmap.origin_x,
        REFERENCE_PAD - bitmap.origin_y, fixture->size, fixture->weight,
        fixture->italic, 0xFFFFFF, 255, fixture->family,
        fixture->spacing_milli);
    check(draw_ok == 1, fixture->label, "reference direct draw failed");
    cairo_surface_flush(surface);
    data = cairo_image_surface_get_data(surface);
    stride = cairo_image_surface_get_stride(surface);
    check(data != NULL && stride >= ref_width * 4, fixture->label,
          "reference surface data is invalid");
    if (draw_ok == 1 && data && stride >= ref_width * 4) {
        for (py = 0; py < ref_height; py++) {
            const unsigned char *row =
                data + (size_t) py * (size_t) stride;
            for (px = 0; px < ref_width; px++) {
                uint32_t pixel;
                memcpy(&pixel, row + (size_t) px * 4U, sizeof(pixel));
                int alpha = (int) ((pixel >> 24) & 0xFFU);
                int inside =
                    px >= REFERENCE_PAD && px < REFERENCE_PAD + bitmap.width &&
                    py >= REFERENCE_PAD && py < REFERENCE_PAD + bitmap.height;
                if (inside) {
                    unsigned char expected =
                        bitmap.coverage[
                            (size_t) (py - REFERENCE_PAD) *
                                (size_t) bitmap.width +
                            (size_t) (px - REFERENCE_PAD)];
                    if (alpha != expected) {
                        if (mismatches == 0) {
                            first_mismatch_x = px - REFERENCE_PAD;
                            first_mismatch_y = py - REFERENCE_PAD;
                        }
                        mismatches++;
                    }
                } else if (alpha != 0) {
                    if (escaped == 0) {
                        first_escaped_x = px;
                        first_escaped_y = py;
                    }
                    escaped++;
                }
            }
        }
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    printf("direct-text-bitmap case=%s ok=%d width=%d height=%d baseline=%d origin=%d,%d ink=%d partial=%d mismatches=%d escaped=%d\n",
           fixture->label, ok, bitmap.width, bitmap.height, bitmap.baseline,
           bitmap.origin_x, bitmap.origin_y, ink, partial, mismatches,
           escaped);
    check(mismatches == 0, fixture->label, "bitmap diverged from direct draw");
    check(escaped == 0, fixture->label,
          "bitmap clipped ink outside its signed origin bounds");
    if (mismatches != 0) {
        fprintf(stderr, "first mismatch at %d,%d\n",
                first_mismatch_x, first_mismatch_y);
    }
    if (escaped != 0) {
        fprintf(stderr, "first escaped ink at %d,%d\n",
                first_escaped_x, first_escaped_y);
    }
    nu_text_bitmap_free(&bitmap);
    return ok == 1 && mismatches == 0 && escaped == 0;
}

static void run_invalid_case(const char *label, const char *text, int size) {
    naxui_text_bitmap_t bitmap;
    unsigned char dummy = 0;
    memset(&bitmap, 0x5A, sizeof(bitmap));
    bitmap.coverage = &dummy;
    int ok = nu_text_bitmap_ex(text, size, 400, 0, NULL, 0, &bitmap);
    printf("direct-text-bitmap invalid=%s ok=%d width=%d height=%d baseline=%d origin=%d,%d coverage=%s\n",
           label, ok, bitmap.width, bitmap.height, bitmap.baseline,
           bitmap.origin_x, bitmap.origin_y,
           bitmap.coverage ? "non-null" : "null");
    check(ok == 0, label, "invalid input succeeded");
    check(bitmap.width == 0 && bitmap.height == 0 && bitmap.baseline == 0 &&
              bitmap.origin_x == 0 && bitmap.origin_y == 0 &&
              bitmap.coverage == NULL,
          label, "fail-closed result did not zero every field");
}

static void run_null_out(void) {
    int ok = nu_text_bitmap_ex("Nax", 16, 400, 0, NULL, 0, NULL);
    printf("direct-text-bitmap invalid=null-out ok=%d\n", ok);
    check(ok == 0, "null-out", "null bitmap output succeeded");
}

static void run_wrapper_parity(void) {
    naxui_text_bitmap_t plain;
    naxui_text_bitmap_t explicit;
    memset(&plain, 0, sizeof(plain));
    memset(&explicit, 0, sizeof(explicit));
    int ok_plain =
        nu_text_bitmap("NaxUI renderer", 28, 400, 0, &plain);
    int ok_explicit = nu_text_bitmap_ex(
        "NaxUI renderer", 28, 400, 0, NULL, 0, &explicit);
    int same = ok_plain == 1 && ok_explicit == 1 &&
               plain.width == explicit.width &&
               plain.height == explicit.height &&
               plain.baseline == explicit.baseline &&
               plain.origin_x == explicit.origin_x &&
               plain.origin_y == explicit.origin_y &&
               plain.coverage != NULL && explicit.coverage != NULL &&
               memcmp(plain.coverage, explicit.coverage,
                      (size_t) plain.width * (size_t) plain.height) == 0;
    printf("direct-text-bitmap wrapper_parity=%d\n", same);
    check(same, "wrapper-parity", "nu_text_bitmap diverged from _ex");
    nu_text_bitmap_free(&plain);
    nu_text_bitmap_free(&explicit);
}

int main(void) {
    // Capture counters from a disabled run first: with the atlas off, every
    // bitmap must come from the layout path and the counters must stay at
    // their (zero) baseline.
    int disabled_calls_before = ntx_text_glyph_atlas_disabled_calls();
    int hits_before = ntx_text_glyph_atlas_hits();
    int raster_before = ntx_text_glyph_atlas_rasterizations();
    int fallbacks_before = ntx_text_glyph_atlas_fallbacks();
    int glyphs_before = ntx_text_glyph_atlas_glyphs();
    int idle_before = ntx_text_glyph_atlas_idle_destroys();
    static const fixture_t fixtures[] = {
        {
            "plain16", "The quick brown fox jumps over the lazy dog 0123456789",
            16, 400, 0, NULL, 0,
        },
        {
            "cjk16", "\xE4\xBD\xA0\xE5\xA5\xBD\xE4\xB8\x96\xE7\x95\x8C\xEF\xBC\x8C"
                     "NaxUI \xE6\x96\x87\xE6\x9C\xAC\xE6\xB8\xB2\xE6\x9F\x93\xE4\xB8\x8E"
                     "\xE5\xAD\x97\xE5\xBD\xA2\xE7\xBC\x93\xE5\xAD\x98\xE6\xB5\x8B\xE8\xAF\x95 12345",
            16, 400, 0, NULL, 0,
        },
        {
            "bolditalic48", "Bold italic gyjpqQ",
            48, 700, 1, NULL, 0,
        },
        {
            "bolditalic96_j", "j",
            96, 700, 1, NULL, 0,
        },
        {
            "multiline16", "Typography parity 123\nSecond styled line with descenders gyjpQ",
            16, 400, 0, NULL, 0,
        },
        {
            "rtl16", "\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7 "
                     "\xD8\xA8\xD8\xA7\xD9\x84\xD8\xB9\xD8\xA7\xD9\x84\xD9\x85 "
                     "NaxUI 2026",
            16, 400, 0, NULL, 0,
        },
        {
            "combining24", "e\xCC\x81 a\xCC\x88 cafe\xCC\x81",
            24, 400, 0, NULL, 0,
        },
        {
            "controls20", "alpha\tbeta\ngamma\r\ndelta",
            20, 400, 0, NULL, 0,
        },
        {
            "mono24", "NaxUI renderer 1234567890",
            24, 400, 0, "DejaVu Sans Mono", 0,
        },
        {
            "tracked28", "NaxUI renderer",
            28, 400, 0, "Noto Sans CJK SC", 2500,
        },
        {
            "mono_tracked28", "NaxUI renderer",
            28, 700, 1, "DejaVu Sans Mono", 1200,
        },
    };
    size_t index;
    for (index = 0; index < sizeof(fixtures) / sizeof(fixtures[0]); index++) {
        (void) run_fixture(&fixtures[index]);
    }
    run_invalid_case("empty", "", 16);
    run_invalid_case("null-text", NULL, 16);
    run_invalid_case("zero-size", "Nax", 0);
    run_invalid_case("oversize", "Nax", 1025);
    run_null_out();
    run_wrapper_parity();
    if (!getenv("NAXUI_TEXT_GLYPH_ATLAS")) {
        check(!ntx_text_glyph_atlas_enabled(),
              "atlas-default-off",
              "glyph atlas is enabled without NAXUI_TEXT_GLYPH_ATLAS=1");
        check(ntx_text_glyph_atlas_hits() == hits_before &&
                  ntx_text_glyph_atlas_rasterizations() == raster_before &&
                  ntx_text_glyph_atlas_fallbacks() == fallbacks_before &&
                  ntx_text_glyph_atlas_glyphs() == glyphs_before &&
                  ntx_text_glyph_atlas_idle_destroys() == idle_before,
              "atlas-default-off", "atlas counters moved while disabled");
        check(ntx_text_glyph_atlas_disabled_calls() > disabled_calls_before,
              "atlas-default-off", "disabled atlas was never consulted");
    }
    printf("direct-text-bitmap SUMMARY failures=%d cases=%zu\n",
           failures, sizeof(fixtures) / sizeof(fixtures[0]));
    return failures == 0 ? 0 : 1;
}
