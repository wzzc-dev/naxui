// Platform/backend capability contract shared by native builds.

#ifndef NAXUI_PLATFORM_H
#define NAXUI_PLATFORM_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#include "clipboard.h"

const char *nu_backend_name(void);
int nu_backend_runtime_verified(void);
// Whether the backend's draw target keeps the previous frame between paints.
// Callers may use this to decide between a damaged replay and a full clear.
int nu_present_preserves_frame(void);

// Presenter identity and rationale for the active native transport.
const char *nu_present_backend_name(void);
const char *nu_present_backend_reason(void);

// Opt-in renderer selection. `NAXUI_RENDER_BACKEND=auto|reference` preserves
// the existing platform paths. `soft` is accepted only on Linux GTK3 GL and
// X11 Cairo; unsupported hosts, selectors, scales and window layouts fail
// closed. The native layer owns the final decision: Nax only queries it.
int nu_render_backend_prepare_window(void);
int nu_render_backend_accept_window(int id);
int nu_render_backend_window_active(int id);
int nu_render_backend_window_verified(int id);
// Whether the accepted soft transport can safely participate in retained
// damage presentation. GTK reports readiness after the transfer is queued,
// before the asynchronous render callback completes; callback failure clears
// readiness and wakes the native presenter to repaint a complete frame.
int nu_render_backend_window_ready(int id);
// Returns 1 for an accepted soft offscreen snapshot, 0 for the reference
// snapshot path, and -1 for an invalid/unsupported selector.
int nu_render_backend_prepare_snapshot(int width, int height);
int nu_render_backend_active(void);
const char *nu_render_backend_name(void);
const char *nu_render_backend_reason(void);
// Completed soft-window partial transfers: 0 none, 1 transfer only, 2 transfer
// plus partial present. GTK retains the CPU frame, uploads damaged rectangles
// into one texture, and scissors the full-quad draw to those rectangles
// (capability 2); GtkGLArea still composites the retained widget surface.
// X11 Cairo copies damaged rectangles into its retained surface and advances
// the damaged clip (capability 2).
int nu_soft_region_capability(void);
int nu_render_backend_soft_partial_transfer_frames(void);
int nu_render_backend_soft_partial_present_frames(void);

// Internal selector queries for platform backends. They keep selection policy
// in platform.c while shim.c applies the host-specific fail-closed checks.
int nu_render_backend_soft_selected(void);
int nu_render_backend_invalid_selected(void);

// One damaged rectangle in window-logical coordinates. Nax `int` is a signed
// 64-bit integer, so this layout matches core/damage.n `damage_rect_t`
// directly when passed as an array (no Nax-side copy).
typedef struct {
    int64_t x, y, w, h;
} nu_present_rect_t;

// Upload one complete premultiplied ARGB frame into the active soft window
// transport. Dimensions must match the host window exactly. The upload is a
// full-frame transfer. Returns 0 on invalid dimensions, allocation failure,
// or an unsupported host.
int nu_soft_frame_upload(const uint32_t *pixels, int64_t width, int64_t height);

// Upload a complete CPU frame while transferring only the supplied damage
// rectangles when the retained backend state is valid. `pixels` always carries
// the complete frame so the CPU shadow stays authoritative. Invalid rectangles,
// unavailable partial support, resize/expose invalidation, or more than three
// unique rectangles force a complete-frame upload. Returns 1 when either a
// partial or full transfer was accepted, and 0 on failure.
int nu_soft_frame_upload_region(const uint32_t *pixels, int64_t width,
                                int64_t height,
                                const nu_present_rect_t *rects,
                                int64_t count);

// Encode a soft CPU premultiplied ARGB surface directly to PNG. The reference
// snapshot contract uses Cairo and must never silently draw the pixels.
int nu_snapshot_soft_end(const uint32_t *pixels, int64_t width, int64_t height,
                         const char *path);

// Present the whole retained frame. Returns 1 when the backend submitted or
// retained a complete frame, 0 when it could not (including a missing window
// or a failed GPU/device present). Callers use 0 to invalidate retained skip
// state and force the next frame to repaint the target.
int nu_present(void);

// Present only the given rectangles (at most three; the core damage region
// cap). A null/empty list is the same as nu_present(). Backends without a
// retained partial-present path may forward to nu_present(); callers must
// only pass rectangles that were painted this frame. The return value has the
// same success meaning as nu_present().
int nu_present_region(const nu_present_rect_t *rects, int64_t count);

// Top-down coverage bitmap for one shaped text run. The platform text stack
// shapes and rasterizes the run; the soft renderer composites the bitmap and
// applies its own clip/affine stack. `origin_x`/`origin_y` are signed pixel
// offsets from the line-box top, preserving ink that overhangs left/up;
// `baseline` records the baseline row inside `coverage` as metadata.
typedef struct {
    int width;
    int height;
    int baseline;
    int origin_x;
    int origin_y;
    unsigned char *coverage;
} naxui_text_bitmap_t;

// Rasterize `text` at `size`/`weight` to an antialiased coverage bitmap.
// Returns 1 on success and fills every field; 0 fails closed and zeroes the
// bitmap. On success the caller owns `coverage` and must pass the bitmap to
// nu_text_bitmap_free().
int nu_text_bitmap_ex(const char *text, int size, int weight, int italic,
                      const char *family, int spacing_milli,
                      naxui_text_bitmap_t *out);
int nu_text_bitmap(const char *text, int size, int weight, int italic,
                   naxui_text_bitmap_t *out);
void nu_text_bitmap_free(naxui_text_bitmap_t *bitmap);

// Installs the process-wide async-image completion hook exactly once after
// worker startup succeeds. The hook advances nu_image_version() and, on macOS,
// posts a paint wake; Linux/Windows observe the revision from their
// non-blocking native loop instead. The latch is set only after successful
// registration, so image draw paths call this again before prefetch/acquire
// and retry a failed worker-start registration.
void nu_image_wakeup_install(void);
uint64_t nu_image_version(void);

// Color emoji capability selected by the native text stack. The state is one
// of "color", "fallback", "monochrome", or "unavailable". `font` is the
// family selected for color glyphs (empty when none was found), and
// `font_path` is the fontconfig-reported file for runtime evidence.
const char *nu_color_emoji_state(void);
const char *nu_color_emoji_font(void);
const char *nu_color_emoji_font_path(void);

// Multi-window lifecycle. Window ids are stable, caller-assigned indices in
// [0, 15]. id 0 is the compatibility window used by nu_open(). Returning 1
// means the real OS window now exists; a backend must not report success for a
// window it did not create.
int nu_window_open(int id, int width, int height, const char *title);
int nu_window_close(int id);
int nu_window_focus(int id);
int nu_window_count(void);
int nu_window_exists(int id);
int nu_select_window(int id);
const char *nu_window_title(int id);
int nu_window_set_title(int id, const char *title);
int nu_window_width(int id);
int nu_window_height(int id);

// Renderer primitive queue diagnostics. Resource ids are stable ABI. Counts
// are process-wide and cumulative; they are not reset when a frame is cleared.
// The first overflow for each resource writes one stderr line, and a process
// exit summary is emitted only when at least one primitive was dropped.
#define NAXUI_DROP_SHAPES 0
#define NAXUI_DROP_TEXTS 1
#define NAXUI_DROP_IMAGES 2
#define NAXUI_DROP_CLIPS 3
#define NAXUI_DROP_RESOURCE_COUNT 4

unsigned long ng_drop_count(int resource);
int ng_drop_capacity(int resource);
const char *ng_drop_resource_name(int resource);
void ng_drop_print(void);

unsigned long nu_gpu_drop_count(int resource);
int nu_gpu_drop_capacity(int resource);
const char *nu_gpu_drop_resource_name(int resource);
void nu_gpu_drop_print(void);

// Window presentation state. Mode values are stable ABI. A backend returns 0
// from a setter when it cannot apply the request; callers must not treat that
// as success. Position is in logical screen pixels with a top-left origin.
#define NU_WINDOW_MODE_RESTORED 0
#define NU_WINDOW_MODE_MAXIMIZED 1
#define NU_WINDOW_MODE_MINIMIZED 2
#define NU_WINDOW_MODE_FULLSCREEN 3

int nu_window_set_mode(int id, int mode);
int nu_window_mode(int id);
int nu_window_set_position(int id, int x, int y);
int nu_window_position_known(int id);
int nu_window_position_x(int id);
int nu_window_position_y(int id);
int nu_window_set_borderless(int id, int borderless);
int nu_window_borderless(int id);

// Monitor and DPI enumeration. Coordinates use a top-left origin. GTK and
// Cocoa report logical/application points; the per-monitor DPI-aware Win32
// path reports physical pixels and exposes the exact DPI separately.
// `scale_milli` is the platform scale factor times 1000 (1000 = 1x, 1500 =
// 1.5x, 2000 = 2x). Work areas exclude reserved desktop UI where the platform
// exposes it. A backend that cannot enumerate monitors returns 0 from
// nu_monitor_count(); callers must fail closed rather than invent a monitor.
// `refresh_milli_hz` is the monitor refresh rate times 1000; 0 means the
// backend cannot determine it. Invalid indices return 0 and
// nu_monitor_primary() returns -1.
#define NU_MONITOR_MAX 16
int nu_monitor_count(void);
int nu_monitor_primary(void);
int nu_monitor_x(int index);
int nu_monitor_y(int index);
int nu_monitor_width(int index);
int nu_monitor_height(int index);
int nu_monitor_work_x(int index);
int nu_monitor_work_y(int index);
int nu_monitor_work_width(int index);
int nu_monitor_work_height(int index);
int nu_monitor_scale_milli(int index);
int nu_monitor_refresh_milli_hz(int index);
int nu_window_monitor(int id);
int nu_window_scale_milli(int id);
#if defined(_WIN32)
int nu_monitor_dpi(int index);
int nu_window_dpi(int id);
#endif

int nu_event_window(void);
int nu_event_key(void);
int nu_event_shift(void);
int nu_event_ctrl(void);
int nu_event_alt(void);
int nu_event_meta(void);
int nu_event_repeat(void);
void nu_quit(void);

// Desktop shell services.  Service ids are stable across backends.
#define NU_DESKTOP_SERVICE_MENU 0
#define NU_DESKTOP_SERVICE_DIALOG 1
#define NU_DESKTOP_SERVICE_NOTIFICATION 2
#define NU_DESKTOP_SERVICE_HOTKEY 3
#define NU_DESKTOP_SERVICE_TRAY 4
#define NU_DESKTOP_SERVICE_DEEP_LINK 5
#define NU_DESKTOP_SERVICE_RECENT_DOCUMENTS 6
#define NU_DESKTOP_SERVICE_START_AT_LOGIN 7
#define NU_DESKTOP_SERVICE_SINGLE_INSTANCE 8
#define NU_DESKTOP_SERVICE_RELAUNCH 9
#define NU_DESKTOP_SERVICE_DOCK_MENU 10

// Menu kinds.
#define NU_DESKTOP_MENU_BAR 0
#define NU_DESKTOP_MENU_CONTEXT 1
#define NU_DESKTOP_MENU_TRAY 2
#define NU_DESKTOP_MENU_DOCK 3

int nu_desktop_supported(int service);
const char *nu_desktop_blocker(int service);

// The model is a tab-separated, depth-prefixed tree.  Returning 1 means the
// native menu was installed; 0 means the service is unsupported or the model
// was invalid.  Callers must not treat 0 as a silent success.
int nu_desktop_set_menu(int menu_kind, const char *model);
int nu_desktop_popup_context_menu(int x, int y);

int nu_desktop_open_file(const char *title, const char *extensions);
int nu_desktop_save_file(const char *title, const char *default_name,
                         const char *extensions);
const char *nu_desktop_last_path(void);
int nu_desktop_message(int kind, const char *title, const char *message,
                       const char *buttons);
int nu_desktop_message_result(void);

int nu_desktop_notify(const char *title, const char *body);

int nu_desktop_hotkey_register(int primary, int ctrl, int alt, int shift,
                               int command, int key_code, int token);
int nu_desktop_hotkey_unregister(int token);
int nu_desktop_hotkey_count(void);

// Tray / menu-bar.  The model uses the same tab-separated menu format as
// nu_desktop_set_menu.  Returning 1 means a real platform tray item exists.
// Tray menu callbacks use the normal desktop event path (event code 11) and
// carry the active window id; native Show/Hide/Quit items use reserved tags
// -1/-2/-3.  Show/hide/focus take an explicit window id and fail for a missing
// window instead of silently targeting id 0.
int nu_desktop_tray_supported(void);
const char *nu_desktop_tray_blocker(void);
int nu_desktop_set_tray(const char *model);
int nu_desktop_clear_tray(void);
int nu_desktop_tray_active(void);
int nu_desktop_tray_show(int id);
int nu_desktop_tray_hide(int id);
int nu_desktop_tray_focus(int id);
int nu_desktop_tray_quit(void);

// Deep links.  take returns the next validated naxui: URL and clears it from
// the backend queue; an empty string means no pending link.  A link received
// while a window exists is also surfaced as event code 14.  Raw binaries
// without a bundle URL identity fail closed.
int nu_desktop_deep_link_supported(void);
const char *nu_desktop_deep_link_blocker(void);
const char *nu_desktop_take_deep_link(void);

// Recent documents.  Implementations must use the real OS recent-documents
// store; a Nax-only in-memory list is not a successful platform feature.
int nu_desktop_recent_documents_supported(void);
const char *nu_desktop_recent_documents_blocker(void);
int nu_desktop_note_recent_document(const char *path);
const char *nu_desktop_recent_documents(void);
int nu_desktop_clear_recent_documents(void);

// Start at login.  Enabling/disabling must be idempotent and reflect the real
// per-user OS registration state.
int nu_desktop_start_at_login_supported(void);
const char *nu_desktop_start_at_login_blocker(void);
int nu_desktop_start_at_login_enabled(void);
int nu_desktop_set_start_at_login(int enabled);

// Single instance and launch handoff. `nu_desktop_single_instance_start`
// returns error, primary, or secondary. The identity argument is optional;
// when empty the backend derives a bundle identifier, or a hash of the raw
// executable path. Secondary processes must forward every pending launch
// request with nu_desktop_single_instance_handoff, wait for the bounded ACK,
// and then exit 0. Open-file payloads are always absolute .naxdoc paths.
#define NU_DESKTOP_SINGLE_INSTANCE_ERROR 0
#define NU_DESKTOP_SINGLE_INSTANCE_PRIMARY 1
#define NU_DESKTOP_SINGLE_INSTANCE_SECONDARY 2
#define NU_DESKTOP_HANDOFF_ACTIVATE 0
#define NU_DESKTOP_HANDOFF_OPEN_FILE 1
#define NU_DESKTOP_HANDOFF_OPEN_URL 2

int nu_desktop_single_instance_supported(void);
const char *nu_desktop_single_instance_blocker(void);
int nu_desktop_single_instance_start(const char *identity);
const char *nu_desktop_single_instance_state(void);
int nu_desktop_single_instance_handoff(int kind, const char *value);
const char *nu_desktop_take_open_file(void);
const char *nu_desktop_open_file_error(void);
int nu_desktop_open_file_pending(void);
const char *nu_desktop_take_activate(void);
int nu_desktop_activate_pending(void);

// Quit interception. The Nax layer arms the guard only while documents are
// dirty. A guarded terminate returns NSTerminateCancel, queues event 22 once,
// and stays alive until the Nax layer explicitly allows or cancels the pending
// request. Force-kill and system forced termination cannot be intercepted.
int nu_desktop_set_quit_guard(int armed);
int nu_desktop_quit_guard_armed(void);
int nu_desktop_quit_request(void);
int nu_desktop_quit_pending(void);
int nu_desktop_quit_allow(void);
int nu_desktop_quit_cancel_pending(void);

// Relaunch accepts a newline-separated argument list. The backend waits for
// the current PID to exit before starting the replacement and must not leave
// two primary instances running. Returns 1 after the helper is scheduled and
// termination is requested; 0 fails closed with relaunch_blocker().
int nu_desktop_relaunch(const char *arguments);
const char *nu_desktop_relaunch_blocker(void);

// Native Dock menu. The model uses the same tab-separated format and callback
// tokens as other menus. macOS exposes it through applicationDockMenu:.
int nu_desktop_dock_menu_supported(void);
const char *nu_desktop_dock_menu_blocker(void);

// Native event codes shared with the Nax event loop.
// Modifier contract: ctrl is the Control key; meta is the platform Meta key
// (Super/Mod4, macOS Command, or Windows Win). repeat is true only for an
// auto-repeated key-down and always false for key-up.
#define NU_EVENT_DEEP_LINK 14
#define NU_EVENT_QUIT 15
#define NU_EVENT_POINTER_MOVE 16
#define NU_EVENT_POINTER_LEAVE 17
#define NU_EVENT_POINTER_BLUR 18
#define NU_EVENT_OPEN_FILE 19
#define NU_EVENT_OPEN_URL 20
#define NU_EVENT_ACTIVATE 21
#define NU_EVENT_QUIT_CANCEL 22
#define NU_EVENT_KEY_UP 23

#ifdef __cplusplus
}
#endif

#endif
