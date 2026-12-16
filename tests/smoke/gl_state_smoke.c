#include "platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void nu_image_wakeup_install(void) {}

int ntx_render_text(const char *text, int size, int bold, int rgb, int alpha,
                    unsigned char **pixels, int *out_w, int *out_h) {
    (void) text;
    (void) size;
    (void) bold;
    (void) rgb;
    (void) alpha;
    if (pixels) *pixels = NULL;
    if (out_w) *out_w = 0;
    if (out_h) *out_h = 0;
    return 0;
}

int ntx_render_text_styled(const char *text, int size, int bold, int italic,
                           int rgb, int alpha, unsigned char **pixels,
                           int *out_w, int *out_h) {
    (void) italic;
    return ntx_render_text(text, size, bold, rgb, alpha, pixels, out_w, out_h);
}

int ntx_render_text_styled_ex(const char *text, int size, int bold,
                              int italic, int rgb, int alpha,
                              const char *family, int spacing,
                              unsigned char **pixels, int *out_w,
                              int *out_h) {
    (void) family;
    (void) spacing;
    return ntx_render_text_styled(text, size, bold, italic, rgb, alpha, pixels,
                                  out_w, out_h);
}

void ng_rect(int x, int y, int w, int h, int rgb, int alpha, int radius);
int ng_text_styled_ex(int x, int y, const char *text, int size, int bold,
                      int italic, int rgb, int alpha, const char *family,
                      int spacing);
int ng_image(int x, int y, int w, int h, const char *path, int opacity);
int ng_select_window(int id);

int ng_test_open_window(int id, int w, int h);
int ng_test_close_window(int id);
int ng_test_reserve_text_cache(int id, int slots);
int ng_test_reserve_image_cache(int id, int slots);
int ng_test_window_active(int id);
int ng_test_window_shape_count(int id);
int ng_test_window_text_count(int id);
int ng_test_window_image_count(int id);
int ng_test_window_state_bytes(int id);

int nu_gl_active_window_count(void);
int nu_gl_state_bytes(void);
int nu_gl_text_cache_bytes(void);
int nu_gl_image_cache_bytes(void);
int nu_gl_cache_slot_bytes(void);

static const unsigned char k_png[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
    0x01, 0x03, 0x00, 0x00, 0x00, 0x25, 0xdb, 0x56, 0xca, 0x00, 0x00, 0x00,
    0x20, 0x63, 0x48, 0x52, 0x4d, 0x00, 0x00, 0x7a, 0x26, 0x00, 0x00, 0x80,
    0x84, 0x00, 0x00, 0xfa, 0x00, 0x00, 0x00, 0x80, 0xe8, 0x00, 0x00, 0x75,
    0x30, 0x00, 0x00, 0xea, 0x60, 0x00, 0x00, 0x3a, 0x98, 0x00, 0x00, 0x17,
    0x70, 0x9c, 0xba, 0x51, 0x3c, 0x00, 0x00, 0x00, 0x06, 0x50, 0x4c, 0x54,
    0x45, 0xff, 0x00, 0x00, 0xff, 0xff, 0xff, 0x41, 0x1d, 0x34, 0x11, 0x00,
    0x00, 0x00, 0x01, 0x62, 0x4b, 0x47, 0x44, 0x01, 0xff, 0x02, 0x2d, 0xde,
    0x00, 0x00, 0x00, 0x07, 0x74, 0x49, 0x4d, 0x45, 0x07, 0xea, 0x0c, 0x0b,
    0x12, 0x18, 0x38, 0xdc, 0x41, 0xaf, 0x9d, 0x00, 0x00, 0x00, 0x0a, 0x49,
    0x44, 0x41, 0x54, 0x08, 0xd7, 0x63, 0x60, 0x00, 0x00, 0x00, 0x02, 0x00,
    0x01, 0xe2, 0x21, 0xbc, 0x33, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e,
    0x44, 0xae, 0x42, 0x60, 0x82,
};

static int failures;

static void check(int condition, const char *message) {
    if (condition) return;
    fprintf(stderr, "FAIL: %s\n", message);
    failures += 1;
}

static int write_png(const char *path) {
    FILE *file = fopen(path, "wb");
    if (!file) return 0;
    size_t written = fwrite(k_png, 1, sizeof(k_png), file);
    int ok = fclose(file) == 0;
    return ok && written == sizeof(k_png);
}

int main(void) {
    char png[256];
    snprintf(png, sizeof(png), "/tmp/naxui-gl-state-%ld.png", (long) getpid());
    if (!write_png(png)) {
        fprintf(stderr, "FAIL: could not write %s\n", png);
        return 2;
    }

    check(nu_gl_active_window_count() == 0, "no active windows at start");
    check(nu_gl_state_bytes() == 0, "no state bytes at start");
    check(nu_gl_text_cache_bytes() == 0, "no text cache bytes at start");
    check(nu_gl_image_cache_bytes() == 0, "no image cache bytes at start");

    check(ng_test_open_window(0, 320, 240) == 1, "open window 0");
    int one_window_bytes = ng_test_window_state_bytes(0);
    check(one_window_bytes > 0, "window 0 allocated state");
    check(nu_gl_state_bytes() == one_window_bytes, "one window state total");
    check(nu_gl_active_window_count() == 1, "one active window");

    check(ng_test_open_window(1, 320, 240) == 1, "open window 1");
    check(ng_test_window_state_bytes(1) == one_window_bytes,
          "window 1 state size matches window 0");
    check(nu_gl_state_bytes() == one_window_bytes * 2,
          "two window state total");
    check(nu_gl_active_window_count() == 2, "two active windows");

    check(ng_select_window(0) == 1, "select window 0");
    check(nu_gl_cache_slot_bytes() == 0,
          "cache slot bytes are live, not inline");
    ng_rect(0, 0, 10, 10, 0xffffff, 255, 0);
    check(ng_text_styled_ex(0, 0, "window zero", 12, 0, 0, 0xffffff, 255,
                            "", 0) == 1,
          "queue text on window 0");
    check(ng_image(0, 0, 10, 10, png, 255) == 1, "queue image on window 0");
    check(ng_test_window_shape_count(0) == 1, "window 0 shape count");
    check(ng_test_window_text_count(0) == 1, "window 0 text count");
    check(ng_test_window_image_count(0) == 1, "window 0 image count");

    check(ng_select_window(1) == 1, "select window 1");
    ng_rect(0, 0, 20, 20, 0x00ff00, 255, 0);
    ng_rect(20, 20, 20, 20, 0x0000ff, 255, 0);
    check(ng_text_styled_ex(0, 0, "window one", 12, 0, 0, 0xffffff, 255,
                            "", 0) == 1,
          "queue first text on window 1");
    check(ng_text_styled_ex(0, 20, "window one again", 12, 0, 0, 0xffffff,
                            255, "", 0) == 1,
          "queue second text on window 1");
    check(ng_test_window_shape_count(1) == 2, "window 1 shape count");
    check(ng_test_window_text_count(1) == 2, "window 1 text count");

    check(ng_test_close_window(0) == 1, "close window 0");
    check(nu_gl_active_window_count() == 1, "one active window after close");
    check(nu_gl_state_bytes() == one_window_bytes,
          "closing window 0 releases its state bytes");
    check(ng_test_window_state_bytes(0) == 0, "closed window state bytes zero");
    check(ng_test_window_active(0) == 0, "closed window inactive");
    check(ng_test_window_shape_count(1) == 2,
          "window 1 shapes survive window 0 close");
    check(ng_test_window_text_count(1) == 2,
          "window 1 texts survive window 0 close");
    check(ng_test_window_active(1) == 1, "window 1 stays active");

    check(ng_select_window(1) == 1, "reselect window 1");
    ng_rect(40, 40, 10, 10, 0xff0000, 255, 0);
    check(ng_test_window_shape_count(1) == 3,
          "window 1 still queues after window 0 close");
    check(nu_gl_state_bytes() == one_window_bytes,
          "queueing window 1 does not restore window 0 state");

    check(ng_test_close_window(1) == 1, "close window 1");
    check(nu_gl_state_bytes() == 0, "all state bytes released");
    check(nu_gl_active_window_count() == 0, "no active windows at end");
    check(nu_gl_cache_slot_bytes() == 0, "no current window cache bytes");
    check(ng_test_close_window(15) == 1, "closing an unused slot is a no-op");
    check(ng_select_window(0) == 1, "select closed window 0");
    ng_rect(0, 0, 1, 1, 0xffffff, 255, 0);
    check(ng_test_window_shape_count(0) == 0,
          "inactive window queue calls are null-safe");

    check(ng_test_open_window(0, 320, 240) == 1, "reopen window 0");
    check(ng_test_open_window(1, 320, 240) == 1, "reopen window 1");
    check(ng_test_reserve_text_cache(0, 256) == 256,
          "window 0 reserves the text maximum");
    check(ng_test_reserve_text_cache(1, 256) == 256,
          "window 1 reserves the text maximum");
    check(ng_test_open_window(2, 320, 240) == 1, "open third window");
    check(ng_test_reserve_text_cache(2, 256) == 0,
          "text budget caps a third full cache");
    check(ng_test_reserve_image_cache(0, 32) == 32,
          "window 0 reserves the image maximum");
    check(ng_test_reserve_image_cache(1, 32) == 32,
          "window 1 reserves the image maximum");
    check(ng_test_reserve_image_cache(2, 32) == 0,
          "image budget caps a third full cache");
    check(ng_select_window(0) == 1, "select window 0 for cache bytes");
    check(nu_gl_cache_slot_bytes() > 0,
          "current window reports live cache bytes");
    int text_total = nu_gl_text_cache_bytes();
    int image_total = nu_gl_image_cache_bytes();
    check(text_total > 0 && image_total > 0, "process cache totals reserved");

    check(ng_test_close_window(1) == 1, "close window 1 to return budget");
    check(ng_test_reserve_text_cache(2, 256) == 256,
          "text budget is returned on close");
    check(ng_test_reserve_image_cache(2, 32) == 32,
          "image budget is returned on close");
    check(nu_gl_text_cache_bytes() == text_total,
          "text cache total stays within budget after reallocation");
    check(nu_gl_image_cache_bytes() == image_total,
          "image cache total stays within budget after reallocation");

    check(ng_test_close_window(0) == 1, "close window 0 after budget test");
    check(ng_test_close_window(2) == 1, "close window 2 after budget test");
    check(nu_gl_state_bytes() == 0, "budget test state fully released");
    check(nu_gl_text_cache_bytes() == 0, "text cache budget fully returned");
    check(nu_gl_image_cache_bytes() == 0, "image cache budget fully returned");

    remove(png);
    printf("gl_state state=ok active=%d\n", nu_gl_active_window_count());
    printf("gl_state two_windows_bytes=%d text_max=%d image_max=%d\n",
           one_window_bytes, text_total, image_total);
    return failures ? 1 : 0;
}
