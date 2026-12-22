// Compile-time backend descriptor.
//
// Linux (GTK3), Windows (Win32 + GDI), and macOS (Cocoa + Metal present with a
// CoreGraphics fallback) have target-machine runtime evidence. The portable
// entry is a scaffold that keeps the Nax API/link surface stable and reports
// itself as not runtime-verified.

#include "platform.h"
#include <stddef.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#if !defined(NAXUI_PORTABLE)
#include "image.h"
#endif

enum {
    NU_RENDER_SELECTION_AUTO = 0,
    NU_RENDER_SELECTION_REFERENCE = 1,
    NU_RENDER_SELECTION_SOFT = 2,
    NU_RENDER_SELECTION_INVALID = 3
};

static int naxui_render_selection(void) {
    const char *value = getenv("NAXUI_RENDER_BACKEND");
    if (!value || value[0] == '\0' || strcmp(value, "auto") == 0) {
        return NU_RENDER_SELECTION_AUTO;
    }
    if (strcmp(value, "reference") == 0) {
        return NU_RENDER_SELECTION_REFERENCE;
    }
    if (strcmp(value, "soft") == 0) {
        return NU_RENDER_SELECTION_SOFT;
    }
    return NU_RENDER_SELECTION_INVALID;
}

#if defined(__linux__) && !defined(NAXUI_PORTABLE)
int nu_linux_render_prepare_window(void);
int nu_linux_render_prepare_snapshot(int width, int height);
int nu_linux_render_accept_window(int id);
int nu_linux_render_active(void);
const char *nu_linux_render_name(void);
const char *nu_linux_render_reason(void);
int nu_linux_render_window_active(int id);
int nu_linux_render_window_verified(int id);
int nu_linux_render_window_ready(int id);
int nu_linux_soft_frame_upload(const uint32_t *pixels, int64_t width,
                               int64_t height);
int nu_linux_soft_frame_upload_region(const uint32_t *pixels, int64_t width,
                                      int64_t height,
                                      const nu_present_rect_t *rects,
                                      int64_t count);
int nu_linux_soft_region_capability(void);
int nu_linux_soft_partial_transfer_frames(void);
int nu_linux_soft_partial_present_frames(void);
int nu_linux_soft_snapshot_end(const uint32_t *pixels, int64_t width,
                               int64_t height, const char *path);

int nu_render_backend_prepare_window(void) {
    int selection = naxui_render_selection();
    if (selection == NU_RENDER_SELECTION_INVALID) return 0;
    if (selection == NU_RENDER_SELECTION_SOFT) {
        return nu_linux_render_prepare_window();
    }
    return 1;
}

int nu_render_backend_prepare_snapshot(int width, int height) {
    int selection = naxui_render_selection();
    if (selection == NU_RENDER_SELECTION_INVALID) return -1;
    if (selection != NU_RENDER_SELECTION_SOFT) return 0;
    return nu_linux_render_prepare_snapshot(width, height);
}

int nu_render_backend_accept_window(int id) {
    int selection = naxui_render_selection();
    if (selection == NU_RENDER_SELECTION_INVALID) return 0;
    if (selection == NU_RENDER_SELECTION_SOFT) {
        return nu_linux_render_accept_window(id);
    }
    return 1;
}

int nu_render_backend_window_active(int id) {
    if (naxui_render_selection() != NU_RENDER_SELECTION_SOFT) return 0;
    return nu_linux_render_window_active(id);
}

int nu_render_backend_window_verified(int id) {
    if (naxui_render_selection() != NU_RENDER_SELECTION_SOFT) return 0;
    return nu_linux_render_window_verified(id);
}

int nu_render_backend_window_ready(int id) {
    if (naxui_render_selection() != NU_RENDER_SELECTION_SOFT) return 0;
    return nu_linux_render_window_ready(id);
}

int nu_render_backend_active(void) {
    int selection = naxui_render_selection();
    if (selection != NU_RENDER_SELECTION_SOFT) return 0;
    return nu_linux_render_active();
}

const char *nu_render_backend_name(void) {
    int selection = naxui_render_selection();
    if (selection == NU_RENDER_SELECTION_INVALID) {
        return "fail-closed";
    }
    if (selection == NU_RENDER_SELECTION_AUTO ||
        selection == NU_RENDER_SELECTION_REFERENCE) {
        return "reference";
    }
    return nu_linux_render_name();
}

const char *nu_render_backend_reason(void) {
    int selection = naxui_render_selection();
    if (selection == NU_RENDER_SELECTION_INVALID) {
        return "invalid-render-backend";
    }
    if (selection == NU_RENDER_SELECTION_AUTO) return "auto-default";
    if (selection == NU_RENDER_SELECTION_REFERENCE) {
        return "reference-explicit";
    }
    return nu_linux_render_reason();
}

int nu_soft_region_capability(void) {
    int selection = naxui_render_selection();
    if (selection == NU_RENDER_SELECTION_INVALID ||
        selection != NU_RENDER_SELECTION_SOFT) {
        return 0;
    }
    return nu_linux_soft_region_capability();
}

int nu_render_backend_soft_partial_transfer_frames(void) {
    if (naxui_render_selection() != NU_RENDER_SELECTION_SOFT) return 0;
    return nu_linux_soft_partial_transfer_frames();
}

int nu_render_backend_soft_partial_present_frames(void) {
    if (naxui_render_selection() != NU_RENDER_SELECTION_SOFT) return 0;
    return nu_linux_soft_partial_present_frames();
}

int nu_render_backend_soft_selected(void) {
    return naxui_render_selection() == NU_RENDER_SELECTION_SOFT;
}

int nu_render_backend_invalid_selected(void) {
    return naxui_render_selection() == NU_RENDER_SELECTION_INVALID;
}

int nu_soft_frame_upload(const uint32_t *pixels, int64_t width,
                         int64_t height) {
    if (naxui_render_selection() != NU_RENDER_SELECTION_SOFT) return 0;
    return nu_linux_soft_frame_upload(pixels, width, height);
}

int nu_soft_frame_upload_region(const uint32_t *pixels, int64_t width,
                                int64_t height,
                                const nu_present_rect_t *rects,
                                int64_t count) {
    if (naxui_render_selection() != NU_RENDER_SELECTION_SOFT) return 0;
    return nu_linux_soft_frame_upload_region(pixels, width, height, rects,
                                             count);
}

int nu_snapshot_soft_end(const uint32_t *pixels, int64_t width, int64_t height,
                         const char *path) {
    if (naxui_render_selection() != NU_RENDER_SELECTION_SOFT) return -1;
    return nu_linux_soft_snapshot_end(pixels, width, height, path);
}
#else
int nu_render_backend_prepare_window(void) {
    int selection = naxui_render_selection();
    if (selection == NU_RENDER_SELECTION_INVALID ||
        selection == NU_RENDER_SELECTION_SOFT) {
        return 0;
    }
    return 1;
}

int nu_render_backend_prepare_snapshot(int width, int height) {
    (void) width;
    (void) height;
    int selection = naxui_render_selection();
    if (selection == NU_RENDER_SELECTION_INVALID ||
        selection == NU_RENDER_SELECTION_SOFT) {
        return -1;
    }
    return 0;
}

int nu_render_backend_accept_window(int id) {
    (void) id;
    return nu_render_backend_prepare_window();
}

int nu_render_backend_window_active(int id) {
    (void) id;
    return 0;
}

int nu_render_backend_window_verified(int id) {
    (void) id;
    return 0;
}

int nu_render_backend_window_ready(int id) {
    (void) id;
    return 0;
}

int nu_render_backend_active(void) {
    return 0;
}

const char *nu_render_backend_name(void) {
    int selection = naxui_render_selection();
    if (selection == NU_RENDER_SELECTION_INVALID ||
        selection == NU_RENDER_SELECTION_SOFT) {
        return "fail-closed";
    }
    return "reference";
}

const char *nu_render_backend_reason(void) {
    int selection = naxui_render_selection();
    if (selection == NU_RENDER_SELECTION_INVALID) {
        return "invalid-render-backend";
    }
    if (selection == NU_RENDER_SELECTION_SOFT) {
        return "soft-cpu-unavailable";
    }
    if (selection == NU_RENDER_SELECTION_REFERENCE) {
        return "reference-explicit";
    }
    return "auto-default";
}

int nu_soft_region_capability(void) {
    return 0;
}

int nu_render_backend_soft_partial_transfer_frames(void) {
    return 0;
}

int nu_render_backend_soft_partial_present_frames(void) {
    return 0;
}

int nu_soft_frame_upload(const uint32_t *pixels, int64_t width,
                         int64_t height) {
    (void) pixels;
    (void) width;
    (void) height;
    return 0;
}

int nu_soft_frame_upload_region(const uint32_t *pixels, int64_t width,
                                int64_t height,
                                const nu_present_rect_t *rects,
                                int64_t count) {
    (void) pixels;
    (void) width;
    (void) height;
    (void) rects;
    (void) count;
    return 0;
}

int nu_snapshot_soft_end(const uint32_t *pixels, int64_t width, int64_t height,
                         const char *path) {
    (void) pixels;
    (void) width;
    (void) height;
    (void) path;
    return -1;
}

int nu_render_backend_soft_selected(void) {
    return naxui_render_selection() == NU_RENDER_SELECTION_SOFT;
}

int nu_render_backend_invalid_selected(void) {
    return naxui_render_selection() == NU_RENDER_SELECTION_INVALID;
}
#endif

void nu_rect(int x, int y, int width, int height, int rgb, int alpha, int radius);
void nu_stroke(int x, int y, int width, int height, int rgb, int alpha,
               int radius, int border);
void nu_text(int x, int y, const char *text, int size, int bold, int rgb, int alpha);

// Fixed-width records written by core/virtual_paint.n.
typedef struct {
    int32_t kind, x, y, w, h, radius, border, rgb, alpha, size, bold, text_offset;
} nu_paint_command_t;

void nu_replay_paint(const nu_paint_command_t *commands, int64_t count,
                     const char *text, int64_t x, int64_t y) {
    for (int64_t i = 0; i < count; i++) {
        const nu_paint_command_t *c = &commands[i];
        int left = (int)(x + c->x);
        int top = (int)(y + c->y);
        switch (c->kind) {
            case 1:
                nu_rect(left, top, c->w, c->h, c->rgb, c->alpha, c->radius);
                break;
            case 2:
                nu_stroke(left, top, c->w, c->h, c->rgb, c->alpha, c->radius, c->border);
                break;
            case 3:
                nu_text(left, top, text + c->text_offset, c->size, c->bold, c->rgb, c->alpha);
                break;
        }
    }
}
static _Atomic uint64_t nu_view_revision;
static _Atomic uint64_t nu_full_view_revision;
static _Atomic uint32_t nu_paint_frames;
static _Atomic uint64_t nu_image_revision;
#if !defined(NAXUI_PORTABLE)
static _Atomic int nu_image_wakeup_installed;
#endif
void nu_post_wake(void);
#if defined(__APPLE__) && !defined(NAXUI_PORTABLE)
void nu_post_paint_wake(void);
#endif

#if !defined(NAXUI_PORTABLE)
static void nu_image_completed(void *user) {
    (void) user;
    atomic_fetch_add_explicit(&nu_image_revision, 1, memory_order_release);
#if defined(__APPLE__)
    nu_post_paint_wake();
#endif
}

void nu_image_wakeup_install(void) {
    if (atomic_load_explicit(&nu_image_wakeup_installed,
                             memory_order_acquire)) return;
    /* Do not latch before registration succeeds: worker startup is retryable,
     * and image draw calls invoke this again before each prefetch/acquire. */
    if (!naxui_image_async_set_wakeup(nu_image_completed, NULL)) return;
    atomic_store_explicit(&nu_image_wakeup_installed, 1,
                          memory_order_release);
}
#else
void nu_image_wakeup_install(void) {}
#endif

uint64_t nu_image_version(void) {
    return atomic_load_explicit(&nu_image_revision, memory_order_acquire);
}

#if !defined(NAXUI_PORTABLE)
uint64_t nu_asset_version(void) {
    return naxui_image_asset_version();
}

int nu_asset_poll(void) {
    return naxui_image_cache_check();
}

uint64_t nu_svg_asset_version(void) {
    return naxui_svg_asset_version();
}

int nu_svg_asset_poll(void) {
    return naxui_svg_asset_check();
}

void nu_svg_asset_track(const char *path) {
    naxui_svg_asset_track(path);
}
#else
uint64_t nu_asset_version(void) {
    return 0;
}

int nu_asset_poll(void) {
    return 0;
}

uint64_t nu_svg_asset_version(void) {
    return 0;
}

int nu_svg_asset_poll(void) {
    return 0;
}

void nu_svg_asset_track(const char *path) {
    (void) path;
}
#endif

void nu_wake_views(void) {
    atomic_fetch_add_explicit(&nu_view_revision, 1, memory_order_release);
#if defined(__APPLE__) && !defined(NAXUI_PORTABLE)
    nu_post_wake();
#endif
}

void nu_request_paint_frame(int64_t window_id) {
    if (window_id < 0 || window_id >= 16) return;
    uint32_t bit = UINT32_C(1) << window_id;
    uint32_t previous = atomic_fetch_or_explicit(&nu_paint_frames, bit, memory_order_release);
    if (previous & bit) return;
#if defined(__APPLE__) && !defined(NAXUI_PORTABLE)
    nu_post_paint_wake();
#endif
}

int nu_paint_frames_pending(void) {
    return atomic_load_explicit(&nu_paint_frames, memory_order_acquire) != 0;
}

uint32_t nu_take_paint_frames(void) {
    if (!atomic_load_explicit(&nu_paint_frames, memory_order_relaxed)) return 0;
    return atomic_exchange_explicit(&nu_paint_frames, 0, memory_order_acquire);
}

void nu_invalidate_view(void) {
    atomic_fetch_add_explicit(&nu_full_view_revision, 1, memory_order_release);
    nu_wake_views();
}

uint64_t nu_view_version(void) {
    return atomic_load_explicit(&nu_view_revision, memory_order_acquire);
}

uint64_t nu_full_view_version(void) {
    return atomic_load_explicit(&nu_full_view_revision, memory_order_acquire);
}

int nu_compact_a11y(void) {
#if defined(__APPLE__) && !defined(NAXUI_PORTABLE)
    return 1;
#else
    return 0;
#endif
}

#if !defined(__APPLE__) || defined(NAXUI_PORTABLE)
int nu_list_stage(const void *frame) { (void)frame; return 0; }
int nu_list_has_tile(int64_t tile) { (void)tile; return 0; }
int nu_list_begin_tile(void) { return 0; }
int nu_list_end_tile(int64_t tile, int64_t valid) { (void)tile; (void)valid; return 0; }
int nu_list_finish(void) { return 0; }
int nu_decimal_values(const void *grid, const void *values, int64_t count) {
    (void)grid; (void)values; (void)count; return 0;
}
int nu_decimal_stage(const void *frame, const void *values) { (void)frame; (void)values; return 0; }

void nu_ax_record(const void *record, int64_t depth) { (void)record; (void)depth; }
void nu_ax_commit(void) {}

int nu_fitting_text_width(const char *text, int length, int size, int bold, int width) {
    return -1;
}

const int *nu_wrap_text(const char *text, int length, int size, int bold,
                        int width, int *count) {
    (void)text;
    (void)length;
    (void)size;
    (void)bold;
    (void)width;
    *count = 0;
    return NULL;
}

int nu_measure_wrapped_text(const char *text, int length, int size, int bold, int width,
                            int *count) {
    nu_wrap_text(text, length, size, bold, width, count);
    return 0;
}

int nu_draw_wrapped_text(const char *text, int length, const void *paint) {
    (void)text;
    (void)length;
    (void)paint;
    return 0;
}

int nu_wait_idle(int timeout_ms) {
    (void)timeout_ms;
    return 0;
}
#endif

#if !defined(__linux__) || defined(NAXUI_PORTABLE)
// native/native.n is shared by every native target. Linux provides the real
// Pango-backed styled text ABI in text.c and shim.c; the other targets keep
// their legacy behavior and only need link-compatible entry points here.
int nu_measure_text_ex(const char *text, int size, int weight, int italic,
                       int selector, const char *family, int spacing) {
    (void)text;
    (void)size;
    (void)weight;
    (void)italic;
    (void)selector;
    (void)family;
    (void)spacing;
    return -1;
}

int nu_text_styled_ex(int x, int y, const char *text, int size, int weight,
                      int italic, int rgb, int alpha, const char *family,
                      int spacing) {
    (void)x;
    (void)y;
    (void)text;
    (void)size;
    (void)weight;
    (void)italic;
    (void)rgb;
    (void)alpha;
    (void)family;
    (void)spacing;
    return 0;
}

#if defined(_WIN32) || defined(NAXUI_PORTABLE)
int nu_text_bitmap_ex(const char *text, int size, int weight, int italic,
                      const char *family, int spacing_milli,
                      naxui_text_bitmap_t *out) {
    (void)text;
    (void)size;
    (void)weight;
    (void)italic;
    (void)family;
    (void)spacing_milli;
    if (out) {
        out->width = 0;
        out->height = 0;
        out->baseline = 0;
        out->origin_x = 0;
        out->origin_y = 0;
        out->coverage = NULL;
    }
    return 0;
}

int nu_text_bitmap(const char *text, int size, int weight, int italic,
                   naxui_text_bitmap_t *out) {
    return nu_text_bitmap_ex(text, size, weight, italic, NULL, 0, out);
}

void nu_text_bitmap_free(naxui_text_bitmap_t *bitmap) {
    if (!bitmap) return;
    bitmap->width = 0;
    bitmap->height = 0;
    bitmap->baseline = 0;
    bitmap->origin_x = 0;
    bitmap->origin_y = 0;
    bitmap->coverage = NULL;
}
#endif
#endif

#if defined(NAXUI_PORTABLE)

int naxui_soft_image_load(const char *path, unsigned int **pixels,
                          int *width, int *height) {
    (void)path;
    if (pixels != NULL) *pixels = NULL;
    if (width != NULL) *width = 0;
    if (height != NULL) *height = 0;
    return 0;
}

void naxui_soft_image_free(unsigned int *pixels) {
    (void)pixels;
}

const char *nu_backend_name(void) {
    return "portable-stub";
}

int nu_backend_runtime_verified(void) {
    return 0;
}

#elif defined(__linux__)

const char *nu_linux_active_backend_name(void);
int nu_linux_backend_runtime_verified(void);

const char *nu_backend_name(void) {
    return nu_linux_active_backend_name();
}

int nu_backend_runtime_verified(void) {
    return nu_linux_backend_runtime_verified();
}

#elif defined(__APPLE__)

const char *nu_backend_name(void) {
    return "macos-cocoa-metal-coregraphics";
}

int nu_backend_runtime_verified(void) {
    return 1;
}

#elif defined(_WIN32)

const char *nu_win32_active_backend_name(void);

const char *nu_backend_name(void) {
    return nu_win32_active_backend_name();
}

int nu_backend_runtime_verified(void) {
    return 1;
}

#else

const char *nu_backend_name(void) {
    return "portable-stub";
}

int nu_backend_runtime_verified(void) {
    return 0;
}

#endif

#if defined(__linux__) && !defined(NAXUI_PORTABLE)

const char *ntx_color_emoji_state(void);
const char *ntx_color_emoji_font(void);
const char *ntx_color_emoji_font_path(void);

const char *nu_color_emoji_state(void) {
    return ntx_color_emoji_state();
}

const char *nu_color_emoji_font(void) {
    return ntx_color_emoji_font();
}

const char *nu_color_emoji_font_path(void) {
    return ntx_color_emoji_font_path();
}

#elif defined(__APPLE__)

const char *nu_color_emoji_state(void) {
    return "color";
}

const char *nu_color_emoji_font(void) {
    return "Apple Color Emoji";
}

const char *nu_color_emoji_font_path(void) {
    return "";
}

#else

const char *nu_color_emoji_state(void) {
    return "unavailable";
}

const char *nu_color_emoji_font(void) {
    return "";
}

const char *nu_color_emoji_font_path(void) {
    return "";
}

#endif
