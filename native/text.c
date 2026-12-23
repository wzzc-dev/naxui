// Shared text metrics and rendering for the native/GPU backends.
//
// Pango and PangoCairo are loaded with dlopen so NaxUI still builds without
// development headers. Pango gives real font advances (including CJK fallback);
// Cairo's toy text API remains as a last-resort fallback.

#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"

typedef struct _cairo cairo_t;
typedef struct _cairo_surface cairo_surface_t;
typedef struct _PangoLayout PangoLayout;
typedef struct _PangoLayoutLine PangoLayoutLine;
typedef struct _PangoFontDescription PangoFontDescription;
typedef struct _PangoFontMap PangoFontMap;
typedef struct _PangoFcFontMap PangoFcFontMap;
typedef struct _PangoAttribute PangoAttribute;
typedef struct _PangoAttrList PangoAttrList;
typedef struct _FcConfig FcConfig;
typedef struct _FcPattern FcPattern;
typedef struct _FcObjectSet FcObjectSet;
typedef unsigned char FcChar8;

// Set by the Linux shim. Weak so standalone text probes can still link;
// an absent symbol means no GTK consumer is sharing fontconfig.
extern int nu_gtk_backend_active(void) __attribute__((weak));

typedef struct {
    int nfont;
    int sfont;
    FcPattern **fonts;
} FcFontSet;

typedef struct {
    int x;
    int y;
    int width;
    int height;
} PangoRectangle;

typedef struct {
    double x_bearing;
    double y_bearing;
    double width;
    double height;
    double x_advance;
    double y_advance;
} cairo_text_extents_t;

extern cairo_surface_t *cairo_image_surface_create(int format, int width, int height);
extern unsigned char *cairo_image_surface_get_data(cairo_surface_t *);
extern int cairo_image_surface_get_stride(cairo_surface_t *);
extern cairo_t *cairo_create(cairo_surface_t *);
extern void cairo_destroy(cairo_t *);
extern void cairo_surface_destroy(cairo_surface_t *);
extern void cairo_surface_flush(cairo_surface_t *);
extern void cairo_surface_mark_dirty(cairo_surface_t *);
extern void cairo_save(cairo_t *);
extern void cairo_restore(cairo_t *);
extern void cairo_set_source_rgba(cairo_t *, double, double, double, double);
extern void cairo_paint(cairo_t *);
extern void cairo_move_to(cairo_t *, double, double);
extern void cairo_show_text(cairo_t *, const char *);
extern void cairo_select_font_face(cairo_t *, const char *, int, int);
extern void cairo_set_font_size(cairo_t *, double);
extern void cairo_text_extents(cairo_t *, const char *, cairo_text_extents_t *);

#define CAIRO_FORMAT_ARGB32 0
#define CAIRO_FONT_WEIGHT_NORMAL 0
#define CAIRO_FONT_WEIGHT_BOLD 1
#define CAIRO_FONT_SLANT_NORMAL 0
#define CAIRO_FONT_SLANT_ITALIC 2
#define PANGO_SCALE 1024.0
#define PANGO_SCALE_INT 1024
#define PANGO_WEIGHT_NORMAL 400
#define PANGO_WEIGHT_BOLD 700
#define PANGO_STYLE_NORMAL 0
#define PANGO_STYLE_ITALIC 2

typedef PangoFontDescription *(*PFN_pango_font_description_new)(void);
typedef void (*PFN_pango_font_description_set_family)(PangoFontDescription *, const char *);
typedef void (*PFN_pango_font_description_set_absolute_size)(PangoFontDescription *, double);
typedef void (*PFN_pango_font_description_set_weight)(PangoFontDescription *, int);
typedef void (*PFN_pango_font_description_set_style)(PangoFontDescription *, int);
typedef void (*PFN_pango_font_description_free)(PangoFontDescription *);
typedef PangoLayout *(*PFN_pango_cairo_create_layout)(cairo_t *);
typedef void (*PFN_pango_layout_set_text)(PangoLayout *, const char *, int);
typedef void (*PFN_pango_layout_set_font_description)(PangoLayout *, PangoFontDescription *);
typedef void (*PFN_pango_layout_set_attributes)(PangoLayout *, PangoAttrList *);
typedef void (*PFN_pango_layout_get_extents)(PangoLayout *, PangoRectangle *, PangoRectangle *);
typedef PangoLayoutLine *(*PFN_pango_layout_get_line)(PangoLayout *, int);
typedef void (*PFN_pango_layout_line_get_extents)(PangoLayoutLine *, PangoRectangle *, PangoRectangle *);
typedef void (*PFN_pango_cairo_show_layout)(cairo_t *, PangoLayout *);
typedef PangoAttrList *(*PFN_pango_attr_list_new)(void);
typedef void (*PFN_pango_attr_list_insert)(PangoAttrList *, PangoAttribute *);
typedef PangoAttribute *(*PFN_pango_attr_letter_spacing_new)(int);
typedef void (*PFN_pango_attr_list_unref)(PangoAttrList *);
typedef PangoFontMap *(*PFN_pango_cairo_font_map_get_default)(void);
typedef void (*PFN_pango_fc_font_map_cache_clear)(PangoFcFontMap *);
typedef void (*PFN_pango_fc_font_map_shutdown)(PangoFcFontMap *);
typedef void (*PFN_pango_cairo_font_map_set_default)(void *);
typedef void (*PFN_g_object_unref)(void *);
typedef int (*PFN_FcInit)(void);
typedef int (*PFN_FcFini)(void);
typedef FcPattern *(*PFN_FcPatternCreate)(void);
typedef int (*PFN_FcPatternAddBool)(FcPattern *, const char *, int);
typedef FcObjectSet *(*PFN_FcObjectSetCreate)(void);
typedef int (*PFN_FcObjectSetAdd)(FcObjectSet *, const char *);
typedef FcFontSet *(*PFN_FcFontList)(FcConfig *, FcPattern *, FcObjectSet *);
typedef int (*PFN_FcPatternGetString)(FcPattern *, const char *, int, FcChar8 **);
typedef void (*PFN_FcFontSetDestroy)(FcFontSet *);
typedef void (*PFN_FcObjectSetDestroy)(FcObjectSet *);
typedef void (*PFN_FcPatternDestroy)(FcPattern *);

static void *g_pango_lib = NULL;
static void *g_pangocairo_lib = NULL;
static void *g_gobject_lib = NULL;
static void *g_fontconfig_lib = NULL;
static PFN_pango_font_description_new pango_font_description_new;
static PFN_pango_font_description_set_family pango_font_description_set_family;
static PFN_pango_font_description_set_absolute_size pango_font_description_set_absolute_size;
static PFN_pango_font_description_set_weight pango_font_description_set_weight;
static PFN_pango_font_description_set_style pango_font_description_set_style;
static PFN_pango_font_description_free pango_font_description_free;
static PFN_pango_cairo_create_layout pango_cairo_create_layout;
static PFN_pango_layout_set_text pango_layout_set_text;
static PFN_pango_layout_set_font_description pango_layout_set_font_description;
static PFN_pango_layout_set_attributes pango_layout_set_attributes;
static PFN_pango_layout_get_extents pango_layout_get_extents;
static PFN_pango_layout_get_line pango_layout_get_line;
static PFN_pango_layout_line_get_extents pango_layout_line_get_extents;
static PFN_pango_cairo_show_layout pango_cairo_show_layout;
static PFN_pango_attr_list_new pango_attr_list_new;
static PFN_pango_attr_list_insert pango_attr_list_insert;
static PFN_pango_attr_letter_spacing_new pango_attr_letter_spacing_new;
static PFN_pango_attr_list_unref pango_attr_list_unref;
static PFN_pango_cairo_font_map_get_default pango_cairo_font_map_get_default;
static PFN_pango_fc_font_map_cache_clear pango_fc_font_map_cache_clear;
static PFN_pango_fc_font_map_shutdown pango_fc_font_map_shutdown;
static PFN_pango_cairo_font_map_set_default pango_cairo_font_map_set_default;
static PFN_g_object_unref g_object_unref;
static PFN_FcInit fc_init;
static PFN_FcFini fc_fini;
static PFN_FcPatternCreate fc_pattern_create;
static PFN_FcPatternAddBool fc_pattern_add_bool;
static PFN_FcObjectSetCreate fc_object_set_create;
static PFN_FcObjectSetAdd fc_object_set_add;
static PFN_FcFontList fc_font_list;
static PFN_FcPatternGetString fc_pattern_get_string;
static PFN_FcFontSetDestroy fc_font_set_destroy;
static PFN_FcObjectSetDestroy fc_object_set_destroy;
static PFN_FcPatternDestroy fc_pattern_destroy;
static int g_text_init_done = 0;
static int g_pango_ready = 0;
static int g_idle_cache_symbols_ready = 0;
static int g_idle_cache_releases = 0;
static int g_fontconfig_init_done = 0;
static int g_fontconfig_ready = 0;
static cairo_surface_t *g_measure_surface = NULL;
static cairo_t *g_measure_cr = NULL;

#define NUX_BASE_FONT_FAMILY "Noto Sans CJK SC"
#define NUX_COLOR_EMOJI_PROBE "\xF0\x9F\x98\x80"

enum {
    NUX_COLOR_EMOJI_UNAVAILABLE = 0,
    NUX_COLOR_EMOJI_MONOCHROME,
    NUX_COLOR_EMOJI_FALLBACK,
    NUX_COLOR_EMOJI_COLOR,
};

static char g_font_family[640] = NUX_BASE_FONT_FAMILY;
static char g_color_emoji_family[256] = "";
static char g_color_emoji_file[512] = "";
static int g_color_detect_done = 0;
static int g_color_probed = 0;
static int g_color_state = NUX_COLOR_EMOJI_UNAVAILABLE;
static int g_color_logged = 0;

static int load_pango(void) {
    if (g_text_init_done) return g_pango_ready;
    g_text_init_done = 1;
    g_pangocairo_lib = dlopen("libpangocairo-1.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    g_pango_lib = dlopen("libpango-1.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    g_gobject_lib = dlopen("libgobject-2.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    if (!g_pangocairo_lib || !g_pango_lib || !g_gobject_lib) return 0;

#define LOAD(lib, var, sym) \
    do { *(void **) (&var) = dlsym(lib, sym); if (!var) return 0; } while (0)
    LOAD(g_pango_lib, pango_font_description_new, "pango_font_description_new");
    LOAD(g_pango_lib, pango_font_description_set_family,
         "pango_font_description_set_family");
    LOAD(g_pango_lib, pango_font_description_set_absolute_size,
         "pango_font_description_set_absolute_size");
    LOAD(g_pango_lib, pango_font_description_set_weight,
         "pango_font_description_set_weight");
    LOAD(g_pango_lib, pango_font_description_set_style,
         "pango_font_description_set_style");
    LOAD(g_pango_lib, pango_font_description_free, "pango_font_description_free");
    LOAD(g_pangocairo_lib, pango_cairo_create_layout, "pango_cairo_create_layout");
    LOAD(g_pango_lib, pango_layout_set_text, "pango_layout_set_text");
    LOAD(g_pango_lib, pango_layout_set_font_description,
         "pango_layout_set_font_description");
    LOAD(g_pango_lib, pango_layout_set_attributes,
         "pango_layout_set_attributes");
    LOAD(g_pango_lib, pango_layout_get_extents, "pango_layout_get_extents");
    LOAD(g_pango_lib, pango_layout_get_line, "pango_layout_get_line");
    LOAD(g_pango_lib, pango_layout_line_get_extents,
         "pango_layout_line_get_extents");
    LOAD(g_pangocairo_lib, pango_cairo_show_layout, "pango_cairo_show_layout");
    LOAD(g_pango_lib, pango_attr_list_new, "pango_attr_list_new");
    LOAD(g_pango_lib, pango_attr_list_insert, "pango_attr_list_insert");
    LOAD(g_pango_lib, pango_attr_letter_spacing_new,
         "pango_attr_letter_spacing_new");
    LOAD(g_pango_lib, pango_attr_list_unref, "pango_attr_list_unref");
    LOAD(g_gobject_lib, g_object_unref, "g_object_unref");
#undef LOAD
    g_pango_ready = 1;
    return 1;
}

static int load_fontconfig(void) {
    if (g_fontconfig_ready) return 1;
    if (g_fontconfig_init_done) return 0;
    g_fontconfig_init_done = 1;
    g_fontconfig_lib = dlopen("libfontconfig.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!g_fontconfig_lib) return 0;

#define LOAD_FC(var, sym) \
    do { *(void **) (&var) = dlsym(g_fontconfig_lib, sym); if (!var) return 0; } while (0)
    LOAD_FC(fc_init, "FcInit");
    LOAD_FC(fc_fini, "FcFini");
    LOAD_FC(fc_pattern_create, "FcPatternCreate");
    LOAD_FC(fc_pattern_add_bool, "FcPatternAddBool");
    LOAD_FC(fc_object_set_create, "FcObjectSetCreate");
    LOAD_FC(fc_object_set_add, "FcObjectSetAdd");
    LOAD_FC(fc_font_list, "FcFontList");
    LOAD_FC(fc_pattern_get_string, "FcPatternGetString");
    LOAD_FC(fc_font_set_destroy, "FcFontSetDestroy");
    LOAD_FC(fc_object_set_destroy, "FcObjectSetDestroy");
    LOAD_FC(fc_pattern_destroy, "FcPatternDestroy");
#undef LOAD_FC
    if (!fc_init()) return 0;
    g_fontconfig_ready = 1;
    return 1;
}

static int load_idle_cache_symbols(void) {
    if (g_idle_cache_symbols_ready) return 1;
    if (!load_pango()) return 0;
    *(void **) (&pango_cairo_font_map_get_default) =
        dlsym(g_pangocairo_lib, "pango_cairo_font_map_get_default");
    *(void **) (&pango_fc_font_map_cache_clear) =
        dlsym(g_pangocairo_lib, "pango_fc_font_map_cache_clear");
    *(void **) (&pango_fc_font_map_shutdown) =
        dlsym(g_pangocairo_lib, "pango_fc_font_map_shutdown");
    *(void **) (&pango_cairo_font_map_set_default) =
        dlsym(g_pangocairo_lib, "pango_cairo_font_map_set_default");
    if (!pango_cairo_font_map_get_default || !pango_fc_font_map_cache_clear) {
        return 0;
    }
    g_idle_cache_symbols_ready = 1;
    return 1;
}

static int choose_color_emoji_font(void) {
    if (!load_fontconfig()) return 0;
    FcPattern *pattern = fc_pattern_create();
    FcObjectSet *objects = fc_object_set_create();
    if (!pattern || !objects) {
        if (objects) fc_object_set_destroy(objects);
        if (pattern) fc_pattern_destroy(pattern);
        return 0;
    }
    if (!fc_pattern_add_bool(pattern, "color", 1) ||
        !fc_object_set_add(objects, "family") ||
        !fc_object_set_add(objects, "file")) {
        fc_object_set_destroy(objects);
        fc_pattern_destroy(pattern);
        return 0;
    }
    FcFontSet *fonts = fc_font_list(NULL, pattern, objects);
    int chosen = -1;
    if (fonts) {
        for (int i = 0; i < fonts->nfont; ++i) {
            FcChar8 *family = NULL;
            if (fc_pattern_get_string(fonts->fonts[i], "family", 0, &family) != 0 ||
                !family || !family[0]) {
                continue;
            }
            if (chosen < 0) chosen = i;
            const char *name = (const char *) family;
            if (strcmp(name, "Noto Color Emoji") == 0 ||
                strcmp(name, "Segoe UI Emoji") == 0 ||
                strcmp(name, "Apple Color Emoji") == 0 ||
                strstr(name, "Emoji") != NULL) {
                chosen = i;
                break;
            }
        }
        if (chosen >= 0) {
            FcChar8 *family = NULL;
            FcChar8 *file = NULL;
            fc_pattern_get_string(fonts->fonts[chosen], "family", 0, &family);
            fc_pattern_get_string(fonts->fonts[chosen], "file", 0, &file);
            if (family) {
                snprintf(g_color_emoji_family, sizeof(g_color_emoji_family), "%s",
                         (const char *) family);
            }
            if (file) {
                snprintf(g_color_emoji_file, sizeof(g_color_emoji_file), "%s",
                         (const char *) file);
            }
        }
        fc_font_set_destroy(fonts);
    }
    fc_object_set_destroy(objects);
    fc_pattern_destroy(pattern);
    return chosen >= 0;
}

static void select_font_family(void) {
    if (g_color_emoji_family[0]) {
        snprintf(g_font_family, sizeof(g_font_family), "%s,%s",
                 NUX_BASE_FONT_FAMILY, g_color_emoji_family);
    } else {
        snprintf(g_font_family, sizeof(g_font_family), "%s",
                 NUX_BASE_FONT_FAMILY);
    }
}

static void init_color_emoji(void) {
    if (g_color_detect_done) return;
    g_color_detect_done = 1;
    if (!load_pango()) {
        g_color_state = NUX_COLOR_EMOJI_UNAVAILABLE;
        select_font_family();
        return;
    }
    if (!choose_color_emoji_font()) {
        g_color_state = NUX_COLOR_EMOJI_MONOCHROME;
        select_font_family();
        return;
    }
    g_color_state = NUX_COLOR_EMOJI_FALLBACK;
    select_font_family();
}

static int ensure_measure_context(void) {
    if (g_measure_cr) return 1;
    g_measure_surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    if (!g_measure_surface) return 0;
    g_measure_cr = cairo_create(g_measure_surface);
    return g_measure_cr != NULL;
}

// Weight is the CSS integer scale, which is also the scale Pango uses, so the
// value goes straight through; 0 and anything under regular falls back to 400.
static int pango_weight(int weight) {
    if (weight < 100 || weight > 900) return PANGO_WEIGHT_NORMAL;
    return weight;
}

static int cairo_is_bold(int weight) {
    return weight >= 600;
}

static PangoLayout *make_layout_raw(cairo_t *cr, const char *text, int size,
                                    int bold, int italic, const char *family,
                                    int spacing_milli) {
    if (!cr || !text || size <= 0) return NULL;
    PangoFontDescription *desc = pango_font_description_new();
    if (!desc) return NULL;
    pango_font_description_set_family(
        desc, (family && family[0]) ? family : g_font_family);
    pango_font_description_set_absolute_size(desc, size * PANGO_SCALE);
    pango_font_description_set_weight(desc, pango_weight(bold));
    pango_font_description_set_style(desc, italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);
    PangoLayout *layout = pango_cairo_create_layout(cr);
    if (!layout) {
        pango_font_description_free(desc);
        return NULL;
    }
    pango_layout_set_font_description(layout, desc);
    pango_layout_set_text(layout, text, -1);
    if (spacing_milli != 0) {
        PangoAttrList *attrs = pango_attr_list_new();
        if (attrs) {
            PangoAttribute *attr = pango_attr_letter_spacing_new(
                spacing_milli * (int) PANGO_SCALE / 1000);
            if (attr) {
                pango_attr_list_insert(attrs, attr);
                pango_layout_set_attributes(layout, attrs);
            }
            pango_attr_list_unref(attrs);
        }
    }
    pango_font_description_free(desc);
    return layout;
}

static void layout_extents(PangoLayout *layout, int *width, int *height);
static int layout_cap_metrics(PangoLayout *layout, int *cap, int *offset);

static int probe_color_emoji(void) {
    const char *text = NUX_COLOR_EMOJI_PROBE;
    if (!ensure_measure_context()) return 0;
    PangoLayout *layout = make_layout_raw(g_measure_cr, text, 64, 0, 0, NULL, 0);
    if (!layout) return 0;
    int width = 0;
    int height = 0;
    layout_extents(layout, &width, &height);
    int ow = width + 4;
    int oh = height + 4;
    if (ow < 8) ow = 8;
    if (oh < 8) oh = 8;
    cairo_surface_t *surface =
        cairo_image_surface_create(CAIRO_FORMAT_ARGB32, ow, oh);
    cairo_t *cr = surface ? cairo_create(surface) : NULL;
    int saturated = 0;
    if (surface && cr) {
        cairo_set_source_rgba(cr, 0, 0, 0, 0);
        cairo_paint(cr);
        cairo_set_source_rgba(cr, 1, 1, 1, 1);
        cairo_move_to(cr, 2, 2);
        pango_cairo_show_layout(cr, layout);
        cairo_surface_flush(surface);
        unsigned char *data =
            (unsigned char *) cairo_image_surface_get_data(surface);
        int stride = cairo_image_surface_get_stride(surface);
        if (data) {
            for (int y = 0; y < oh; ++y) {
                for (int x = 0; x < ow; ++x) {
                    int offset = y * stride + x * 4;
                    int blue = data[offset + 0];
                    int green = data[offset + 1];
                    int red = data[offset + 2];
                    int alpha = data[offset + 3];
                    int high = red > green ? red : green;
                    if (blue > high) high = blue;
                    int low = red < green ? red : green;
                    if (blue < low) low = blue;
                    if (alpha > 0 && high > 64 && high - low > 24) saturated += 1;
                }
            }
        }
    }
    if (cr) cairo_destroy(cr);
    if (surface) cairo_surface_destroy(surface);
    g_object_unref(layout);
    return saturated >= 32;
}

static const char *color_state_name(int state) {
    switch (state) {
        case NUX_COLOR_EMOJI_COLOR:
            return "color";
        case NUX_COLOR_EMOJI_FALLBACK:
            return "fallback";
        case NUX_COLOR_EMOJI_MONOCHROME:
            return "monochrome";
        default:
            return "unavailable";
    }
}

static void log_color_emoji_state(int state) {
    if (g_color_logged) return;
    g_color_logged = 1;
    fprintf(stderr,
            "native: color-emoji state=%s font=\"%s\" file=\"%s\"\n",
            color_state_name(state), g_color_emoji_family,
            g_color_emoji_file);
}

const char *ntx_color_emoji_state(void) {
    init_color_emoji();
    if (!g_color_probed) {
        g_color_probed = 1;
        if (g_color_state == NUX_COLOR_EMOJI_FALLBACK &&
            probe_color_emoji()) {
            g_color_state = NUX_COLOR_EMOJI_COLOR;
        }
        log_color_emoji_state(g_color_state);
    }
    return color_state_name(g_color_state);
}

const char *ntx_color_emoji_font(void) {
    (void) ntx_color_emoji_state();
    return g_color_emoji_family;
}

const char *ntx_color_emoji_font_path(void) {
    (void) ntx_color_emoji_state();
    return g_color_emoji_file;
}

static PangoLayout *make_layout(cairo_t *cr, const char *text, int size, int bold,
                                int italic, const char *family, int spacing_milli) {
    if (!cr || !text || size <= 0 || !load_pango()) return NULL;
    (void) ntx_color_emoji_state();
    return make_layout_raw(cr, text, size, bold, italic, family, spacing_milli);
}

static void layout_extents(PangoLayout *layout, int *width, int *height) {
    PangoRectangle ink;
    PangoRectangle logical;
    pango_layout_get_extents(layout, &ink, &logical);
    *width = (logical.width + (int) PANGO_SCALE - 1) / (int) PANGO_SCALE;
    *height = (logical.height + (int) PANGO_SCALE - 1) / (int) PANGO_SCALE;
    if (*width < 1) *width = 1;
    if (*height < 1) *height = 1;
}

static int layout_metrics(PangoLayout *layout, int *ascent, int *descent) {
    PangoRectangle ink;
    PangoRectangle logical;
    int scale = (int) PANGO_SCALE;
    // Layout extents are anchored at the top of the layout (logical.y == 0);
    // line extents are anchored on the baseline and carry the ascent.
    PangoLayoutLine *line = pango_layout_get_line(layout, 0);
    if (line) {
        pango_layout_line_get_extents(line, &ink, &logical);
    } else {
        pango_layout_get_extents(layout, &ink, &logical);
    }
    *ascent = (-logical.y + scale - 1) / scale;
    *descent = (logical.height + logical.y + scale - 1) / scale;
    if (*ascent < 0) *ascent = 0;
    if (*descent < 0) *descent = 0;
    if (*ascent == 0 && *descent == 0) return 0;
    return 1;
}

static int ntx_measure_text_impl_ex(const char *text, int size, int bold, int italic,
                                    const char *family, int spacing_milli) {
    if (!text || size <= 0) return 0;
    if (load_pango() && ensure_measure_context()) {
        PangoLayout *layout = make_layout(
            g_measure_cr, text, size, bold, italic, family, spacing_milli);
        if (layout) {
            int width = 0;
            int height = 0;
            layout_extents(layout, &width, &height);
            g_object_unref(layout);
            return width;
        }
    }
    if (!ensure_measure_context()) return 0;
    cairo_select_font_face(g_measure_cr,
                           (family && family[0]) ? family : "Noto Sans CJK SC",
                           italic ? CAIRO_FONT_SLANT_ITALIC : CAIRO_FONT_SLANT_NORMAL,
                           cairo_is_bold(bold) ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(g_measure_cr, size);
    cairo_text_extents_t extents;
    cairo_text_extents(g_measure_cr, text, &extents);
    if (extents.width <= 0) return 0;
    int width = (int) (extents.x_advance + 0.5);
    if (spacing_milli != 0) {
        width += (int) strlen(text) * spacing_milli / 1000;
    }
    return width;
}

static int ntx_measure_text_impl(const char *text, int size, int bold, int italic) {
    return ntx_measure_text_impl_ex(text, size, bold, italic, NULL, 0);
}

int ntx_measure_text(const char *text, int size, int bold) {
    return ntx_measure_text_impl(text, size, bold, 0);
}

int nu_measure_text(const char *text, int size, int bold) {
    return ntx_measure_text(text, size, bold);
}

int nu_measure_text_ex(const char *text, int size, int weight, int italic,
                       int selector, const char *family, int spacing_milli) {
    if (selector == 0) {
        return ntx_measure_text_impl_ex(
            text, size, weight, italic, family, spacing_milli);
    }
    if (selector != 1 && selector != 2 && selector != 3 && selector != 4) return -1;
    if (size <= 0) return -1;
    if (selector == 3 || selector == 4) {
        if (load_pango() && ensure_measure_context()) {
            PangoLayout *probe = make_layout(
                g_measure_cr, "H", size, weight, italic, family, spacing_milli);
            if (probe) {
                int cap = 0;
                int offset = 0;
                int ok = layout_cap_metrics(probe, &cap, &offset);
                g_object_unref(probe);
                if (!ok) return -1;
                return selector == 3 ? cap : offset;
            }
        }
        return -1;
    }
    if (!text || !text[0]) return -1;
    if (load_pango() && ensure_measure_context()) {
        PangoLayout *layout = make_layout(
            g_measure_cr, text, size, weight, italic, family, spacing_milli);
        if (layout) {
            int ascent = 0;
            int descent = 0;
            int ok = layout_metrics(layout, &ascent, &descent);
            g_object_unref(layout);
            if (!ok) return -1;
            return selector == 1 ? ascent : descent;
        }
    }
    return -1;
}

int nu_measure_text_styled(const char *text, int size, int bold, int italic,
                           int selector) {
    if (selector == 0) return ntx_measure_text_impl(text, size, bold, italic);
    if (selector != 1 && selector != 2) return -1;
    if (!text || !text[0] || size <= 0) return -1;
    if (load_pango() && ensure_measure_context()) {
        PangoLayout *layout = make_layout(
            g_measure_cr, text, size, bold, italic, NULL, 0);
        if (layout) {
            int ascent = 0;
            int descent = 0;
            int ok = layout_metrics(layout, &ascent, &descent);
            g_object_unref(layout);
            if (!ok) return -1;
            return selector == 1 ? ascent : descent;
        }
    }
    return -1;
}

// The cap box is a property of the font, not of the string: selector 3 is the
// height of an uppercase stem and selector 4 is the distance from the top of
// the line box the renderer draws from down to the top of that stem. Pango
// exposes no cap metric, so both come from the ink box of "H" on the same
// layout the renderer draws from, and both are rounded to whole pixels.
static int layout_cap_metrics(PangoLayout *layout, int *cap, int *offset) {
    PangoRectangle ink;
    PangoRectangle logical;
    int scale = (int) PANGO_SCALE;
    pango_layout_get_extents(layout, &ink, &logical);
    if (ink.height <= 0) return 0;
    *cap = (ink.height + scale / 2) / scale;
    *offset = (ink.y - logical.y + scale / 2) / scale;
    if (*offset < 0) *offset = 0;
    if (*cap < 1) return 0;
    return 1;
}

int nu_measure_text_metric(const char *text, int size, int bold, int selector) {
    if (selector == 0) return ntx_measure_text(text, size, bold);
    if (selector != 1 && selector != 2 && selector != 3 && selector != 4) return -1;
    if (size <= 0) return -1;
    // The cap selectors answer before the empty-text guard: the glyph shape
    // does not change the font, so any string resolves the same cap box.
    if (selector == 3 || selector == 4) {
        if (load_pango() && ensure_measure_context()) {
            PangoLayout *probe =
                make_layout(g_measure_cr, "H", size, bold, 0, NULL, 0);
            if (probe) {
                int cap = 0;
                int offset = 0;
                int ok = layout_cap_metrics(probe, &cap, &offset);
                g_object_unref(probe);
                if (!ok) return -1;
                return selector == 3 ? cap : offset;
            }
        }
        return -1;
    }
    if (!text || !text[0]) return -1;
    if (load_pango() && ensure_measure_context()) {
        PangoLayout *layout =
            make_layout(g_measure_cr, text, size, bold, 0, NULL, 0);
        if (layout) {
            int ascent = 0;
            int descent = 0;
            int ok = layout_metrics(layout, &ascent, &descent);
            g_object_unref(layout);
            if (!ok) return -1;
            return selector == 1 ? ascent : descent;
        }
    }
    // Real font metrics are required for BASELINE. Do not invent a ratio when
    // Pango is unavailable; core falls back to START for this row.
    return -1;
}

static int ntx_draw_text_impl_ex(cairo_t *cr, const char *text, int x, int y,
                                 int size, int bold, int italic, int rgb,
                                 int alpha, const char *family,
                                 int spacing_milli) {
    if (!cr || !text || size <= 0) return 0;
    double r = ((rgb >> 16) & 255) / 255.0;
    double g = ((rgb >> 8) & 255) / 255.0;
    double b = (rgb & 255) / 255.0;
    cairo_set_source_rgba(cr, r, g, b, alpha / 255.0);
    if (load_pango()) {
        PangoLayout *layout = make_layout(
            cr, text, size, bold, italic, family, spacing_milli);
        if (layout) {
            cairo_move_to(cr, x, y);
            pango_cairo_show_layout(cr, layout);
            g_object_unref(layout);
            return 1;
        }
    }
    // Cairo's toy text API has no letter-spacing control. Do not silently
    // render tracked text with a different layout; let the caller fall back.
    if (spacing_milli != 0) return 0;
    cairo_select_font_face(cr, (family && family[0]) ? family : "Noto Sans CJK SC",
                           italic ? CAIRO_FONT_SLANT_ITALIC : CAIRO_FONT_SLANT_NORMAL,
                           cairo_is_bold(bold) ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size);
    cairo_move_to(cr, x, y + size * 0.84);
    cairo_show_text(cr, text);
    return 1;
}

static void ntx_draw_text_impl(cairo_t *cr, const char *text, int x, int y,
                               int size, int bold, int italic, int rgb, int alpha) {
    (void) ntx_draw_text_impl_ex(
        cr, text, x, y, size, bold, italic, rgb, alpha, NULL, 0);
}

void ntx_draw_text(cairo_t *cr, const char *text, int x, int y, int size, int bold,
                   int rgb, int alpha) {
    ntx_draw_text_impl(cr, text, x, y, size, bold, 0, rgb, alpha);
}

void ntx_draw_text_styled(cairo_t *cr, const char *text, int x, int y, int size,
                          int bold, int italic, int rgb, int alpha) {
    ntx_draw_text_impl(cr, text, x, y, size, bold, italic, rgb, alpha);
}

int ntx_draw_text_styled_ex(cairo_t *cr, const char *text, int x, int y, int size,
                            int bold, int italic, int rgb, int alpha,
                            const char *family, int spacing_milli) {
    return ntx_draw_text_impl_ex(
        cr, text, x, y, size, bold, italic, rgb, alpha, family, spacing_milli);
}

typedef struct {
    int logical_right;
    int logical_bottom;
    int ink_left;
    int ink_right;
    int ink_top;
    int ink_bottom;
} text_bitmap_extents_t;

static int floor_pango_units(int64_t units) {
    if (units >= 0) return (int) (units / PANGO_SCALE_INT);
    return (int) -((-units + PANGO_SCALE_INT - 1) / PANGO_SCALE_INT);
}

static int ceil_pango_units(int64_t units) {
    if (units >= 0) {
        return (int) ((units + PANGO_SCALE_INT - 1) / PANGO_SCALE_INT);
    }
    return (int) -((-units) / PANGO_SCALE_INT);
}

static int text_bitmap_extents(const char *text, int size, int weight,
                               int italic, const char *family,
                               int spacing_milli,
                               text_bitmap_extents_t *out) {
    PangoRectangle ink;
    PangoRectangle logical;
    PangoLayout *layout;
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!load_pango() || !ensure_measure_context()) return 0;
    layout = make_layout(
        g_measure_cr, text, size, weight, italic, family, spacing_milli);
    if (!layout) return 0;
    pango_layout_get_extents(layout, &ink, &logical);
    out->logical_right = ceil_pango_units((int64_t) logical.x + logical.width);
    out->logical_bottom = ceil_pango_units((int64_t) logical.y + logical.height);
    out->ink_left = floor_pango_units(ink.x);
    out->ink_right = ceil_pango_units((int64_t) ink.x + ink.width);
    out->ink_top = floor_pango_units(ink.y);
    out->ink_bottom = ceil_pango_units((int64_t) ink.y + ink.height);
    g_object_unref(layout);
    return 1;
}

static int text_bitmap_measure_layout(PangoLayout *layout, int *width,
                                      int *ascent, int *descent,
                                      text_bitmap_extents_t *out) {
    PangoRectangle ink;
    PangoRectangle logical;
    PangoRectangle line_ink;
    PangoRectangle line_logical;
    PangoLayoutLine *line;
    int scale = PANGO_SCALE_INT;
    if (!layout || !width || !ascent || !descent || !out) return 0;
    pango_layout_get_extents(layout, &ink, &logical);
    *width = (logical.width + scale - 1) / scale;
    if (*width < 1) *width = 1;
    line = pango_layout_get_line(layout, 0);
    if (line) {
        pango_layout_line_get_extents(line, &line_ink, &line_logical);
    } else {
        line_logical = logical;
    }
    *ascent = (-line_logical.y + scale - 1) / scale;
    *descent =
        (line_logical.height + line_logical.y + scale - 1) / scale;
    if (*ascent < 0) *ascent = 0;
    if (*descent < 0) *descent = 0;
    out->logical_right = ceil_pango_units((int64_t) logical.x + logical.width);
    out->logical_bottom = ceil_pango_units((int64_t) logical.y + logical.height);
    out->ink_left = floor_pango_units(ink.x);
    out->ink_right = ceil_pango_units((int64_t) ink.x + ink.width);
    out->ink_top = floor_pango_units(ink.y);
    out->ink_bottom = ceil_pango_units((int64_t) ink.y + ink.height);
    return 1;
}

int nu_text_bitmap_ex(const char *text, int size, int weight, int italic,
                      const char *family, int spacing_milli,
                      naxui_text_bitmap_t *out) {
    cairo_surface_t *surface;
    cairo_t *cr;
    unsigned char *data;
    unsigned char *coverage;
    int stride;
    int width;
    int ascent;
    int descent;
    int height;
    int baseline;
    int origin_x;
    int origin_y;
    int logical_width;
    int base_height;
    int px;
    int py;
    text_bitmap_extents_t extents;
    PangoLayout *layout = NULL;
    if (!out) return 0;
    out->width = 0;
    out->height = 0;
    out->baseline = 0;
    out->origin_x = 0;
    out->origin_y = 0;
    out->coverage = NULL;
    if (!text || !text[0] || size <= 0 || size > 1024) return 0;
    if (load_pango() && ensure_measure_context()) {
        layout = make_layout(
            g_measure_cr, text, size, weight, italic, family,
            spacing_milli);
    }
    if (layout) {
        if (!text_bitmap_measure_layout(
                layout, &width, &ascent, &descent, &extents) ||
            width <= 0 || ascent <= 0 || descent < 0) {
            g_object_unref(layout);
            return 0;
        }
        if (width > 8191) width = 8191;
        logical_width = width + 1;
        base_height = ascent + descent + 2;
        origin_x = extents.ink_left < 0 ? extents.ink_left : 0;
        origin_y = extents.ink_top < 0 ? extents.ink_top : 0;
        if (extents.logical_right > logical_width) {
            logical_width = extents.logical_right;
        }
        if (extents.ink_right > logical_width) {
            logical_width = extents.ink_right;
        }
        if (extents.logical_bottom > base_height) {
            base_height = extents.logical_bottom;
        }
        if (extents.ink_bottom > base_height) {
            base_height = extents.ink_bottom;
        }
        width = logical_width - origin_x;
        height = base_height - origin_y;
        if (width < 1 || height < 1 ||
            (int64_t) width * height > 16777216) {
            g_object_unref(layout);
            return 0;
        }
        baseline = ascent - origin_y;
        surface =
            cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
        cr = surface ? cairo_create(surface) : NULL;
        if (!surface || !cr) {
            if (cr) cairo_destroy(cr);
            if (surface) cairo_surface_destroy(surface);
            g_object_unref(layout);
            return 0;
        }
        cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.0);
        cairo_paint(cr);
        cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 1.0);
        cairo_move_to(cr, -origin_x, -origin_y);
        pango_cairo_show_layout(cr, layout);
        cairo_surface_flush(surface);
        data = cairo_image_surface_get_data(surface);
        stride = cairo_image_surface_get_stride(surface);
        if (!data || stride < width * 4) {
            cairo_destroy(cr);
            cairo_surface_destroy(surface);
            g_object_unref(layout);
            return 0;
        }
        coverage =
            (unsigned char *) malloc((size_t) width * (size_t) height);
        if (!coverage) {
            cairo_destroy(cr);
            cairo_surface_destroy(surface);
            g_object_unref(layout);
            return 0;
        }
        for (py = 0; py < height; py++) {
            const unsigned char *row =
                data + (size_t) py * (size_t) stride;
            for (px = 0; px < width; px++) {
                uint32_t pixel;
                memcpy(&pixel, row + (size_t) px * 4U, sizeof(pixel));
                coverage[(size_t) py * (size_t) width + (size_t) px] =
                    (unsigned char) ((pixel >> 24) & 0xFFU);
            }
        }
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
        g_object_unref(layout);
        out->width = width;
        out->height = height;
        out->baseline = baseline;
        out->origin_x = origin_x;
        out->origin_y = origin_y;
        out->coverage = coverage;
        return 1;
    }
    width = nu_measure_text_ex(
        text, size, weight, italic, 0, family, spacing_milli);
    ascent = nu_measure_text_ex(
        text, size, weight, italic, 1, family, spacing_milli);
    descent = nu_measure_text_ex(
        text, size, weight, italic, 2, family, spacing_milli);
    if (width <= 0 || ascent <= 0 || descent < 0) return 0;
    if (width > 8191) width = 8191;
    logical_width = width + 1;
    base_height = ascent + descent + 2;
    origin_x = 0;
    origin_y = 0;
    height = base_height;
    // Pango ink can overhang its logical advance, especially for bold italic
    // glyphs. Keep the line-box origin stable and carry negative overhang in
    // origin_x/origin_y instead of clipping it at the bitmap edge.
    if (text_bitmap_extents(
        text, size, weight, italic, family, spacing_milli, &extents)) {
        if (extents.ink_left < 0) origin_x = extents.ink_left;
        if (extents.ink_top < 0) origin_y = extents.ink_top;
        if (extents.logical_right > logical_width) {
            logical_width = extents.logical_right;
        }
        if (extents.ink_right > logical_width) {
            logical_width = extents.ink_right;
        }
        if (extents.logical_bottom > base_height) {
            base_height = extents.logical_bottom;
        }
        if (extents.ink_bottom > base_height) {
            base_height = extents.ink_bottom;
        }
    }
    width = logical_width - origin_x;
    height = base_height - origin_y;
    if (width < 1 || height < 1 || (int64_t) width * height > 16777216) return 0;
    baseline = ascent - origin_y;
    surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    if (!surface) return 0;
    cr = cairo_create(surface);
    if (!cr) {
        cairo_surface_destroy(surface);
        return 0;
    }
    cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.0);
    cairo_paint(cr);
    // Pango treats the Cairo current point as the line-box top, which matches
    // the core canvas contract. Negative ink overhang shifts the bitmap pixel
    // origin while preserving that line-box origin.
    if (ntx_draw_text_impl_ex(
        cr, text, -origin_x, -origin_y, size, weight, italic, 0xFFFFFF, 255,
        family, spacing_milli) == 0) {
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
        return 0;
    }
    cairo_surface_flush(surface);
    data = cairo_image_surface_get_data(surface);
    stride = cairo_image_surface_get_stride(surface);
    if (!data || stride < width * 4) {
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
        return 0;
    }
    coverage = (unsigned char *) malloc((size_t) width * (size_t) height);
    if (!coverage) {
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
        return 0;
    }
    for (py = 0; py < height; py++) {
        const unsigned char *row = data + (size_t) py * (size_t) stride;
        for (px = 0; px < width; px++) {
            uint32_t pixel;
            memcpy(&pixel, row + (size_t) px * 4U, sizeof(pixel));
            coverage[(size_t) py * (size_t) width + (size_t) px] =
                (unsigned char) ((pixel >> 24) & 0xFFU);
        }
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    out->width = width;
    out->height = height;
    out->baseline = baseline;
    out->origin_x = origin_x;
    out->origin_y = origin_y;
    out->coverage = coverage;
    return 1;
}

int nu_text_bitmap(const char *text, int size, int weight, int italic,
                   naxui_text_bitmap_t *out) {
    return nu_text_bitmap_ex(text, size, weight, italic, NULL, 0, out);
}

void nu_text_bitmap_free(naxui_text_bitmap_t *bitmap) {
    if (!bitmap) return;
    free(bitmap->coverage);
    bitmap->width = 0;
    bitmap->height = 0;
    bitmap->baseline = 0;
    bitmap->origin_x = 0;
    bitmap->origin_y = 0;
    bitmap->coverage = NULL;
}

// Render one text run to a premultiplied RGBA image for the GL texture cache.
// The returned buffer is owned by the caller.
int ntx_render_text_styled_ex(const char *text, int size, int bold, int italic,
                              int rgb, int alpha, const char *family,
                              int spacing_milli, unsigned char **pixels,
                              int *out_w, int *out_h) {
    *pixels = NULL;
    *out_w = 0;
    *out_h = 0;
    if (!text || text[0] == 0 || size <= 0 || alpha <= 0) return 0;
    if (!load_pango() || !ensure_measure_context()) return 0;

    PangoLayout *probe = make_layout(
        g_measure_cr, text, size, bold, italic, family, spacing_milli);
    if (!probe) return 0;
    int width = 0;
    int height = 0;
    layout_extents(probe, &width, &height);
    g_object_unref(probe);
    if (width > 4096) width = 4096;
    if (height > 512) height = 512;
    int pad = 2;
    int ow = width + pad * 2;
    int oh = height + pad * 2;
    unsigned char *buf = (unsigned char *) calloc((size_t) ow * oh * 4, 1);
    if (!buf) return 0;
    cairo_surface_t *surface =
        cairo_image_surface_create(CAIRO_FORMAT_ARGB32, ow, oh);
    if (!surface) {
        free(buf);
        return 0;
    }
    cairo_surface_mark_dirty(surface);
    cairo_t *cr = cairo_create(surface);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    (void) ntx_draw_text_impl_ex(
        cr, text, pad, pad, size, bold, italic, rgb, alpha, family,
        spacing_milli);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    unsigned char *src = (unsigned char *) cairo_image_surface_get_data(surface);
    if (src) memcpy(buf, src, (size_t) ow * oh * 4);
    cairo_surface_destroy(surface);
    for (int i = 0; i < ow * oh; ++i) {
        unsigned char b = buf[i * 4];
        buf[i * 4] = buf[i * 4 + 2];
        buf[i * 4 + 2] = b;
    }
    *pixels = buf;
    *out_w = ow;
    *out_h = oh;
    return 1;
}

int ntx_render_text_styled(const char *text, int size, int bold, int italic,
                           int rgb, int alpha, unsigned char **pixels,
                           int *out_w, int *out_h) {
    return ntx_render_text_styled_ex(
        text, size, bold, italic, rgb, alpha, NULL, 0, pixels, out_w, out_h);
}

int ntx_render_text(const char *text, int size, int bold, int rgb, int alpha,
                    unsigned char **pixels, int *out_w, int *out_h) {
    return ntx_render_text_styled(text, size, bold, 0, rgb, alpha, pixels,
                                  out_w, out_h);
}

// Release text caches that are only useful while a paint is active. Callers
// must first destroy Cairo contexts and Pango layouts that may still reference
// the cached faces. The next measure or paint recreates them lazily.
int ntx_release_idle_text_caches(void) {
    int released = 0;
    if (g_measure_cr) {
        cairo_destroy(g_measure_cr);
        g_measure_cr = NULL;
        released = 1;
    }
    if (g_measure_surface) {
        cairo_surface_destroy(g_measure_surface);
        g_measure_surface = NULL;
        released = 1;
    }
    if (load_idle_cache_symbols()) {
        PangoFontMap *font_map = pango_cairo_font_map_get_default();
        if (font_map) {
            pango_fc_font_map_cache_clear((PangoFcFontMap *) font_map);
            released = 1;
            const char *shutdown = getenv("NAXUI_IDLE_PANGO_SHUTDOWN");
            if (pango_fc_font_map_shutdown && shutdown &&
                strcmp(shutdown, "1") == 0) {
                // Measurement-only: Pango documents shutdown for finalize.
                pango_fc_font_map_shutdown((PangoFcFontMap *) font_map);
            }
        }
        const char *map_release = getenv("NAXUI_IDLE_PANGO_MAP_RELEASE");
        if (pango_cairo_font_map_set_default && map_release &&
            strcmp(map_release, "1") == 0) {
            // Drop the default font map so face/stream caches are freed. The
            // next measure or paint creates a fresh map lazily.
            pango_cairo_font_map_set_default(NULL);
            released = 1;
        }
        const char *fc_release = getenv("NAXUI_IDLE_FONTCONFIG_RELEASE");
        int gtk_active = nu_gtk_backend_active && nu_gtk_backend_active();
        int release_fontconfig = !gtk_active;
        if (fc_release && strcmp(fc_release, "0") == 0) {
            release_fontconfig = 0;
        }
        if (gtk_active) {
            // GTK owns fontconfig's config and caches for its own Pango and
            // icon paths; the shim may not finalize a shared global.
            release_fontconfig = 0;
        }
        if (release_fontconfig && fc_fini) {
            // Drop fontconfig's config and caches at idle. The next
            // FcConfigGetCurrent() reinitializes fontconfig on demand;
            // NAXUI_IDLE_FONTCONFIG_REINIT=1 forces that immediately so the
            // rebuild cost and residency can be measured.
            fc_fini();
            const char *fc_reinit = getenv("NAXUI_IDLE_FONTCONFIG_REINIT");
            if (fc_reinit && strcmp(fc_reinit, "1") == 0 && fc_init) {
                fc_init();
            }
            released = 1;
        }
    }
    if (released) g_idle_cache_releases += 1;
    return released;
}

int ntx_idle_text_cache_releases(void) {
    return g_idle_cache_releases;
}
