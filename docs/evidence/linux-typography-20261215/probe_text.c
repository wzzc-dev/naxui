#include <stdio.h>
#include <stdlib.h>

typedef struct _cairo cairo_t;
typedef struct _cairo_surface cairo_surface_t;

extern cairo_surface_t *cairo_image_surface_create(int format, int width, int height);
extern unsigned char *cairo_image_surface_get_data(cairo_surface_t *surface);
extern int cairo_image_surface_get_stride(cairo_surface_t *surface);
extern cairo_t *cairo_create(cairo_surface_t *surface);
extern void cairo_destroy(cairo_t *cr);
extern void cairo_surface_destroy(cairo_surface_t *surface);
extern void cairo_surface_flush(cairo_surface_t *surface);
extern void cairo_set_source_rgba(cairo_t *cr, double r, double g, double b, double a);
extern void cairo_paint(cairo_t *cr);

int nu_measure_text_ex(const char *text, int size, int weight, int italic,
                       int selector, const char *family, int spacing_milli);
int ntx_render_text_styled_ex(const char *text, int size, int bold, int italic,
                              int rgb, int alpha, const char *family,
                              int spacing_milli, unsigned char **pixels,
                              int *out_w, int *out_h);
int ntx_draw_text_styled_ex(cairo_t *cr, const char *text, int x, int y, int size,
                            int bold, int italic, int rgb, int alpha,
                            const char *family, int spacing_milli);

static int count_alpha(const unsigned char *pixels, int width, int height) {
    int count = 0;
    for (int i = 0; i < width * height; ++i) {
        if (pixels[i * 4 + 3] != 0) count += 1;
    }
    return count;
}

int main(void) {
    const char *text = "Typography parity 123";
    int plain = nu_measure_text_ex(text, 28, 400, 0, 0, "", 0);
    int mono = nu_measure_text_ex(text, 28, 400, 0, 0, "DejaVu Sans Mono", 0);
    int tracked = nu_measure_text_ex(text, 28, 400, 0, 0, "", 2500);
    int mono_tracked =
        nu_measure_text_ex(text, 28, 400, 0, 0, "DejaVu Sans Mono", 2500);
    int ascent = nu_measure_text_ex(text, 28, 400, 0, 1, "DejaVu Sans Mono", 0);
    int descent = nu_measure_text_ex(text, 28, 400, 0, 2, "DejaVu Sans Mono", 0);
    int cap = nu_measure_text_ex("", 28, 400, 0, 3, "DejaVu Sans Mono", 0);
    int cap_offset = nu_measure_text_ex("", 28, 400, 0, 4, "DejaVu Sans Mono", 0);

    unsigned char *plain_pixels = NULL;
    unsigned char *tracked_pixels = NULL;
    int plain_w = 0;
    int plain_h = 0;
    int tracked_w = 0;
    int tracked_h = 0;
    int plain_tex =
        ntx_render_text_styled_ex(text, 28, 400, 0, 0x203040, 255, "", 0,
                                  &plain_pixels, &plain_w, &plain_h);
    int tracked_tex =
        ntx_render_text_styled_ex(text, 28, 400, 0, 0x203040, 255, "", 2500,
                                  &tracked_pixels, &tracked_w, &tracked_h);

    cairo_surface_t *surface = cairo_image_surface_create(0, 640, 96);
    cairo_t *cr = surface ? cairo_create(surface) : NULL;
    int draw_ok = 0;
    int draw_ink = 0;
    if (surface && cr) {
        cairo_set_source_rgba(cr, 0, 0, 0, 0);
        cairo_paint(cr);
        draw_ok = ntx_draw_text_styled_ex(
            cr, text, 8, 8, 28, 700, 0, 0x203040, 255,
            "DejaVu Sans Mono", 2500);
        cairo_surface_flush(surface);
        unsigned char *data = cairo_image_surface_get_data(surface);
        int stride = cairo_image_surface_get_stride(surface);
        if (data) {
            for (int y = 0; y < 96; ++y) {
                for (int x = 0; x < 640; ++x) {
                    if (data[y * stride + x * 4 + 3] != 0) draw_ink += 1;
                }
            }
        }
    }
    if (cr) cairo_destroy(cr);
    if (surface) cairo_surface_destroy(surface);

    int plain_ink = plain_pixels ? count_alpha(plain_pixels, plain_w, plain_h) : 0;
    int tracked_ink =
        tracked_pixels ? count_alpha(tracked_pixels, tracked_w, tracked_h) : 0;

    printf("plain_w=%d\n", plain);
    printf("mono_w=%d\n", mono);
    printf("tracked_w=%d\n", tracked);
    printf("mono_tracked_w=%d\n", mono_tracked);
    printf("ascent=%d\n", ascent);
    printf("descent=%d\n", descent);
    printf("cap=%d\n", cap);
    printf("cap_offset=%d\n", cap_offset);
    printf("plain_tex=%d plain_tex_w=%d plain_tex_h=%d plain_ink=%d\n",
           plain_tex, plain_w, plain_h, plain_ink);
    printf("tracked_tex=%d tracked_tex_w=%d tracked_tex_h=%d tracked_ink=%d\n",
           tracked_tex, tracked_w, tracked_h, tracked_ink);
    printf("draw_ok=%d draw_ink=%d\n", draw_ok, draw_ink);

    free(plain_pixels);
    free(tracked_pixels);

    int failed = 0;
    if (plain <= 0) failed = 1;
    if (mono == plain) failed = 1;
    if (tracked <= plain) failed = 1;
    if (mono_tracked <= mono) failed = 1;
    if (ascent <= 0 || descent <= 0 || cap <= 0 || cap_offset < 0) failed = 1;
    if (!plain_tex || plain_w <= 0 || plain_ink <= 0) failed = 1;
    if (!tracked_tex || tracked_w <= plain_w || tracked_ink <= 0) failed = 1;
    if (draw_ok != 1 || draw_ink <= 0) failed = 1;
    if (failed) {
        fprintf(stderr, "PROBE FAILED: family or spacing had no measurable effect\n");
        return 1;
    }
    printf("PROBE PASS\n");
    return 0;
}
