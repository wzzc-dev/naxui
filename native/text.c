// Shared text metrics and rendering for the native/GPU backends.
//
// Pango and PangoCairo are loaded with dlopen so NaxUI still builds without
// development headers. Pango gives real font advances (including CJK fallback);
// Cairo's toy text API remains as a last-resort fallback.

#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "glyph_atlas.h"
#include "platform.h"

typedef struct _cairo cairo_t;
typedef struct _cairo_surface cairo_surface_t;
typedef struct _cairo_scaled_font cairo_scaled_font_t;
typedef struct _PangoLayout PangoLayout;
typedef struct _PangoLayoutLine PangoLayoutLine;
typedef struct _PangoFontDescription PangoFontDescription;
typedef struct _PangoFontMap PangoFontMap;
typedef struct _PangoFcFontMap PangoFcFontMap;
typedef struct _PangoAttribute PangoAttribute;
typedef struct _PangoAttrList PangoAttrList;
typedef struct _PangoAttrClass PangoAttrClass;
typedef struct _PangoFont PangoFont;
typedef struct _PangoLanguage PangoLanguage;
typedef struct _PangoLayoutIter PangoLayoutIter;
typedef struct _PangoGlyphGeometry PangoGlyphGeometry;
typedef struct _PangoGlyphVisAttr PangoGlyphVisAttr;
typedef struct _PangoGlyphInfo PangoGlyphInfo;
typedef struct _PangoGlyphString PangoGlyphString;
typedef struct _PangoGlyphItem PangoGlyphItem;
typedef struct _PangoItem PangoItem;
typedef struct _PangoAnalysis PangoAnalysis;
typedef struct _PangoCairoFont PangoCairoFont;
typedef struct _GSList GSList;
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
    unsigned long index;
    double x;
    double y;
} cairo_glyph_t;

typedef struct {
    double x_bearing;
    double y_bearing;
    double width;
    double height;
    double x_advance;
    double y_advance;
} cairo_text_extents_t;

struct _PangoGlyphGeometry {
    int32_t width;
    int32_t x_offset;
    int32_t y_offset;
};

struct _PangoGlyphVisAttr {
    unsigned int is_cluster_start : 1;
    unsigned int is_color : 1;
};

struct _PangoGlyphInfo {
    uint32_t glyph;
    PangoGlyphGeometry geometry;
    PangoGlyphVisAttr attr;
};

struct _PangoGlyphString {
    int num_glyphs;
    PangoGlyphInfo *glyphs;
    int *log_clusters;
    int space;
};

struct _GSList {
    void *data;
    GSList *next;
};

struct _PangoAttrClass {
    int type;
};

struct _PangoAttribute {
    const PangoAttrClass *klass;
    unsigned int start_index;
    unsigned int end_index;
};

struct _PangoAnalysis {
    void *shape_engine;
    void *lang_engine;
    PangoFont *font;
    unsigned char level;
    unsigned char gravity;
    unsigned char flags;
    unsigned char script;
    PangoLanguage *language;
    GSList *extra_attrs;
};

struct _PangoItem {
    int offset;
    int length;
    int num_chars;
    PangoAnalysis analysis;
};

struct _PangoGlyphItem {
    PangoItem *item;
    PangoGlyphString *glyphs;
    int y_offset;
    int start_x_offset;
    int end_x_offset;
};

typedef PangoGlyphItem PangoLayoutRun;

extern cairo_surface_t *cairo_image_surface_create(int format, int width, int height);
extern cairo_surface_t *cairo_image_surface_create_for_data(
    unsigned char *data, int format, int width, int height, int stride);
extern unsigned char *cairo_image_surface_get_data(cairo_surface_t *);
extern int cairo_image_surface_get_stride(cairo_surface_t *);
extern int cairo_format_stride_for_width(int format, int width);
extern int cairo_surface_status(cairo_surface_t *);
extern int cairo_status(cairo_t *);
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
extern void cairo_rectangle(cairo_t *, double, double, double, double);
extern void cairo_clip(cairo_t *);
extern void cairo_set_scaled_font(cairo_t *, cairo_scaled_font_t *);
extern void cairo_show_glyphs(cairo_t *, const cairo_glyph_t *, int);
extern int cairo_scaled_font_status(cairo_scaled_font_t *);
extern void cairo_scaled_font_glyph_extents(
    cairo_scaled_font_t *, const cairo_glyph_t *, int, cairo_text_extents_t *);
extern void cairo_mask_surface(cairo_t *, cairo_surface_t *, double, double);

#define CAIRO_FORMAT_ARGB32 0
#define CAIRO_FORMAT_A8 2
#define CAIRO_STATUS_SUCCESS 0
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
#define PANGO_GRAVITY_SOUTH 0
#define PANGO_ANALYSIS_FLAG_CENTERED_BASELINE (1U << 0)
#define PANGO_SCRIPT_ARABIC 2
#define PANGO_SCRIPT_HEBREW 16
#define PANGO_ATTR_LETTER_SPACING 17
#define PANGO_GLYPH_EMPTY ((uint32_t) 0x0FFFFFFF)
#define PANGO_GLYPH_UNKNOWN_FLAG ((uint32_t) 0x10000000)
#define NUX_TEXT_ATLAS_INITIAL_SIZE 1024
#define NUX_TEXT_ATLAS_MAX_SIZE 4096
#define NUX_TEXT_ATLAS_MAX_GLYPHS 2048
#define NUX_TEXT_ATLAS_MAX_PLACEMENTS 8192
#define NUX_TEXT_ATLAS_MAX_SURFACE 4096
#define NUX_TEXT_ATLAS_MARGIN 8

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

typedef PangoLayoutIter *(*PFN_pango_layout_get_iter)(PangoLayout *);
typedef void (*PFN_pango_layout_iter_free)(PangoLayoutIter *);
typedef PangoLayoutRun *(*PFN_pango_layout_iter_get_run_readonly)(PangoLayoutIter *);
typedef void (*PFN_pango_layout_iter_get_line_extents)(
    PangoLayoutIter *, PangoRectangle *, PangoRectangle *);
typedef int (*PFN_pango_layout_iter_get_baseline)(PangoLayoutIter *);
typedef int (*PFN_pango_layout_iter_next_run)(PangoLayoutIter *);
typedef int (*PFN_pango_layout_iter_next_line)(PangoLayoutIter *);
typedef int (*PFN_pango_glyph_string_get_width)(PangoGlyphString *);
typedef PangoFontDescription *(*PFN_pango_font_describe_with_absolute_size)(PangoFont *);
typedef char *(*PFN_pango_font_description_to_string)(const PangoFontDescription *);
typedef cairo_scaled_font_t *(*PFN_pango_cairo_font_get_scaled_font)(PangoCairoFont *);
typedef void (*PFN_g_free)(void *);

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
static PFN_pango_layout_get_iter pango_layout_get_iter;
static PFN_pango_layout_iter_free pango_layout_iter_free;
static PFN_pango_layout_iter_get_run_readonly pango_layout_iter_get_run_readonly;
static PFN_pango_layout_iter_get_line_extents pango_layout_iter_get_line_extents;
static PFN_pango_layout_iter_get_baseline pango_layout_iter_get_baseline;
static PFN_pango_layout_iter_next_run pango_layout_iter_next_run;
static PFN_pango_layout_iter_next_line pango_layout_iter_next_line;
static PFN_pango_glyph_string_get_width pango_glyph_string_get_width;
static PFN_pango_font_describe_with_absolute_size pango_font_describe_with_absolute_size;
static PFN_pango_font_description_to_string pango_font_description_to_string;
static PFN_pango_cairo_font_get_scaled_font pango_cairo_font_get_scaled_font;
static PFN_g_free g_free;
static int g_text_init_done = 0;
static int g_pango_ready = 0;
static int g_idle_cache_symbols_ready = 0;
static int g_idle_cache_releases = 0;
static int g_glyph_atlas_symbols_done = 0;
static int g_glyph_atlas_symbols_ready = 0;
static int g_fontconfig_init_done = 0;
static int g_fontconfig_ready = 0;
static cairo_surface_t *g_measure_surface = NULL;
static cairo_t *g_measure_cr = NULL;
static nu_glyph_atlas_t *g_text_glyph_atlas = NULL;
static int g_text_glyph_atlas_hits = 0;
static int g_text_glyph_atlas_rasterizations = 0;
static int g_text_glyph_atlas_fallbacks = 0;
static int g_text_glyph_atlas_disabled_calls = 0;
static int g_text_glyph_atlas_idle_destroys = 0;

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

static int load_glyph_atlas_symbols(void) {
    if (g_glyph_atlas_symbols_ready) return 1;
    if (g_glyph_atlas_symbols_done) return 0;
    g_glyph_atlas_symbols_done = 1;
    if (!load_pango()) return 0;
    *(void **) (&pango_layout_get_iter) =
        dlsym(g_pango_lib, "pango_layout_get_iter");
    *(void **) (&pango_layout_iter_free) =
        dlsym(g_pango_lib, "pango_layout_iter_free");
    *(void **) (&pango_layout_iter_get_run_readonly) =
        dlsym(g_pango_lib, "pango_layout_iter_get_run_readonly");
    *(void **) (&pango_layout_iter_get_line_extents) =
        dlsym(g_pango_lib, "pango_layout_iter_get_line_extents");
    *(void **) (&pango_layout_iter_get_baseline) =
        dlsym(g_pango_lib, "pango_layout_iter_get_baseline");
    *(void **) (&pango_layout_iter_next_run) =
        dlsym(g_pango_lib, "pango_layout_iter_next_run");
    *(void **) (&pango_layout_iter_next_line) =
        dlsym(g_pango_lib, "pango_layout_iter_next_line");
    *(void **) (&pango_glyph_string_get_width) =
        dlsym(g_pango_lib, "pango_glyph_string_get_width");
    *(void **) (&pango_font_describe_with_absolute_size) =
        dlsym(g_pango_lib, "pango_font_describe_with_absolute_size");
    *(void **) (&pango_font_description_to_string) =
        dlsym(g_pango_lib, "pango_font_description_to_string");
    *(void **) (&pango_cairo_font_get_scaled_font) =
        dlsym(g_pangocairo_lib, "pango_cairo_font_get_scaled_font");
    *(void **) (&g_free) = dlsym(g_gobject_lib, "g_free");
    if (!pango_layout_get_iter || !pango_layout_iter_free ||
        !pango_layout_iter_get_run_readonly ||
        !pango_layout_iter_get_line_extents ||
        !pango_layout_iter_get_baseline ||
        !pango_layout_iter_next_run ||
        !pango_layout_iter_next_line ||
        !pango_glyph_string_get_width ||
        !pango_font_describe_with_absolute_size ||
        !pango_font_description_to_string ||
        !pango_cairo_font_get_scaled_font || !g_free) {
        return 0;
    }
    g_glyph_atlas_symbols_ready = 1;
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

static int text_glyph_atlas_enabled(void) {
    const char *value = getenv("NAXUI_TEXT_GLYPH_ATLAS");
    // Opt-in only: the atlas is a parity-proven accelerator, not the default
    // raster path. Unset, "0" and any other value keep the layout path.
    return value && strcmp(value, "1") == 0;
}

static uint64_t text_glyph_hash_string(const char *text) {
    uint64_t hash = 1469598103934665603ULL;
    const unsigned char *cursor = (const unsigned char *) text;
    while (cursor && *cursor != 0) {
        hash ^= (uint64_t) *cursor;
        hash *= 1099511628211ULL;
        cursor++;
    }
    return hash;
}

static uint64_t text_glyph_hash_mix(uint64_t hash, uint32_t value) {
    hash ^= (uint64_t) value;
    hash *= 1099511628211ULL;
    hash ^= hash >> 32;
    return hash;
}

static int text_glyph_run_supported(const PangoLayoutRun *run) {
    const PangoAnalysis *analysis;
    const GSList *link;
    int glyph_index;
    if (!run || !run->item || !run->glyphs) return 0;
    analysis = &run->item->analysis;
    if (!analysis->font) return 0;
    if (analysis->gravity != PANGO_GRAVITY_SOUTH) return 0;
    if (analysis->flags & PANGO_ANALYSIS_FLAG_CENTERED_BASELINE) return 0;
    // Arabic and Hebrew runs shape into contextual ligatures whose
    // per-glyph Cairo rasterization differs from the whole-layout render
    // by a few subpixel coverage values. Keep them on the layout path
    // (the caller falls back wholesale) until ligature-aware placement
    // parity is proven.
    if (analysis->script == PANGO_SCRIPT_ARABIC ||
        analysis->script == PANGO_SCRIPT_HEBREW) return 0;
    for (link = analysis->extra_attrs; link; link = link->next) {
        const PangoAttribute *attribute =
            (const PangoAttribute *) link->data;
        if (!attribute || !attribute->klass ||
            attribute->klass->type != PANGO_ATTR_LETTER_SPACING) {
            return 0;
        }
    }
    if (run->glyphs->num_glyphs < 0) return 0;
    if (run->glyphs->num_glyphs > 0 && !run->glyphs->glyphs) return 0;
    for (glyph_index = 0; glyph_index < run->glyphs->num_glyphs;
         glyph_index++) {
        const PangoGlyphInfo *glyph = &run->glyphs->glyphs[glyph_index];
        if (glyph->glyph == PANGO_GLYPH_EMPTY) continue;
        if (glyph->glyph & PANGO_GLYPH_UNKNOWN_FLAG) return 0;
        if (glyph->attr.is_color) return 0;
    }
    return 1;
}

typedef struct {
    cairo_scaled_font_t *scaled_font;
    uint32_t glyph;
    int rem_x;
    int rem_y;
    // The whole run, so the target glyph is rasterized as part of one
    // cairo_show_glyphs batch, exactly as pango_cairo_show_layout draws it.
    // Single-glyph rasterization can differ from the batch by a few
    // subpixel coverage values (Cairo applies run-level hinting).
    const PangoGlyphString *run_glyphs;
    int target_index;
    int64_t run_x_units;
    int64_t run_y_units;
    int64_t origin_x_units;
    int64_t origin_y_units;
    int rasterized;
    int failed;
} text_glyph_request_t;

static int text_glyph_rasterization_fail(text_glyph_request_t *request) {
    if (request) request->failed = 1;
    return 0;
}

static int rasterize_text_glyph(void *user, int scale, unsigned char **pixels,
                                int *width, int *height, float *quad_x,
                                float *quad_y, float *quad_width,
                                float *quad_height) {
    text_glyph_request_t *request = (text_glyph_request_t *) user;
    cairo_glyph_t probe_glyph;
    cairo_text_extents_t extents;
    cairo_glyph_t *batch_glyphs = NULL;
    int64_t target_pen_x_units;
    int64_t target_pen_y_units;
    int64_t target_anchor_x;
    int64_t target_anchor_y;
    double target_fraction_x;
    double target_fraction_y;
    double target_ink_left;
    double target_ink_top;
    double target_ink_right;
    double target_ink_bottom;
    int target_min_x;
    int target_min_y;
    int target_max_x;
    int target_max_y;
    int64_t run_min_pen_x;
    int64_t run_min_pen_y;
    int64_t run_max_pen_x;
    int64_t run_max_pen_y;
    int64_t run_anchor_min_x;
    int64_t run_anchor_min_y;
    int64_t run_anchor_max_x;
    int64_t run_anchor_max_y;
    int margin_x;
    int margin_y;
    int run_left_offset;
    int run_top_offset;
    int64_t batch_pen_x_units;
    int64_t batch_pen_y_units;
    int x_position;
    int surface_width;
    int surface_height;
    int crop_min_pixel_x;
    int crop_min_pixel_y;
    int crop_max_pixel_x;
    int crop_max_pixel_y;
    int crop_width;
    int crop_height;
    int stride;
    int pixel_x;
    int pixel_y;
    int glyph_index;
    cairo_surface_t *surface;
    cairo_t *cairo_context;
    unsigned char *source_data;
    unsigned char *cropped_pixels;
    unsigned char *destination;
    if (!pixels) return 0;
    *pixels = NULL;
    *width = 0;
    *height = 0;
    *quad_x = 0.0f;
    *quad_y = 0.0f;
    *quad_width = 0.0f;
    *quad_height = 0.0f;
    if (!request || !request->scaled_font || !width || !height ||
        !quad_x || !quad_y || !quad_width || !quad_height || scale != 1) {
        return text_glyph_rasterization_fail(request);
    }
    if (cairo_scaled_font_status(request->scaled_font) != CAIRO_STATUS_SUCCESS) {
        return text_glyph_rasterization_fail(request);
    }
    if (!request->run_glyphs || !request->run_glyphs->glyphs ||
        request->target_index < 0 ||
        request->target_index >= request->run_glyphs->num_glyphs) {
        return text_glyph_rasterization_fail(request);
    }
    if (request->run_glyphs->num_glyphs <= 0 ||
        request->run_glyphs->num_glyphs > NUX_TEXT_ATLAS_MAX_PLACEMENTS) {
        return text_glyph_rasterization_fail(request);
    }
    probe_glyph.index = (unsigned long) request->glyph;
    probe_glyph.x = 0.0;
    probe_glyph.y = 0.0;
    cairo_scaled_font_glyph_extents(request->scaled_font, &probe_glyph, 1,
                                    &extents);
    if (cairo_scaled_font_status(request->scaled_font) != CAIRO_STATUS_SUCCESS) {
        return text_glyph_rasterization_fail(request);
    }
    // Target pen position in bitmap units (origin-subtracted), computed the
    // same way the caller places it, so the crop anchor matches exactly.
    x_position = 0;
    for (glyph_index = 0; glyph_index < request->target_index; glyph_index++) {
        x_position += request->run_glyphs->glyphs[glyph_index].geometry.width;
    }
    target_pen_x_units = request->run_x_units + (int64_t) x_position +
                         (int64_t) request->run_glyphs->glyphs[request->target_index].geometry.x_offset -
                         request->origin_x_units;
    target_pen_y_units = request->run_y_units +
                         (int64_t) request->run_glyphs->glyphs[request->target_index].geometry.y_offset -
                         request->origin_y_units;
    target_anchor_x = floor_pango_units(target_pen_x_units);
    target_anchor_y = floor_pango_units(target_pen_y_units);
    target_fraction_x = (double) (target_pen_x_units -
                                  target_anchor_x * PANGO_SCALE_INT) / PANGO_SCALE;
    target_fraction_y = (double) (target_pen_y_units -
                                  target_anchor_y * PANGO_SCALE_INT) / PANGO_SCALE;
    target_ink_left = target_fraction_x + extents.x_bearing;
    target_ink_top = target_fraction_y + extents.y_bearing;
    target_ink_right = target_ink_left + extents.width;
    target_ink_bottom = target_ink_top + extents.height;
    if (!isfinite(target_ink_left) || !isfinite(target_ink_top) ||
        !isfinite(target_ink_right) || !isfinite(target_ink_bottom) ||
        extents.width < 0.0 || extents.height < 0.0 ||
        target_ink_left < -100000.0 || target_ink_right > 100000.0 ||
        target_ink_top < -100000.0 || target_ink_bottom > 100000.0) {
        return text_glyph_rasterization_fail(request);
    }
    target_min_x = (int) floor(target_ink_left);
    target_min_y = (int) floor(target_ink_top);
    target_max_x = (int) ceil(target_ink_right);
    target_max_y = (int) ceil(target_ink_bottom);
    // Bounds of every run pen (fractional parts included via anchors), so
    // the batch surface covers the whole run with margin on every side.
    run_min_pen_x = INT64_MAX;
    run_min_pen_y = INT64_MAX;
    run_max_pen_x = INT64_MIN;
    run_max_pen_y = INT64_MIN;
    x_position = 0;
    for (glyph_index = 0; glyph_index < request->run_glyphs->num_glyphs;
         glyph_index++) {
        const PangoGlyphInfo *run_glyph =
            &request->run_glyphs->glyphs[glyph_index];
        int64_t pen_x = request->run_x_units + (int64_t) x_position +
                        (int64_t) run_glyph->geometry.x_offset -
                        request->origin_x_units;
        int64_t pen_y = request->run_y_units +
                        (int64_t) run_glyph->geometry.y_offset -
                        request->origin_y_units;
        if (pen_x < run_min_pen_x) run_min_pen_x = pen_x;
        if (pen_y < run_min_pen_y) run_min_pen_y = pen_y;
        if (pen_x > run_max_pen_x) run_max_pen_x = pen_x;
        if (pen_y > run_max_pen_y) run_max_pen_y = pen_y;
        x_position += run_glyph->geometry.width;
    }
    run_anchor_min_x = floor_pango_units(run_min_pen_x);
    run_anchor_min_y = floor_pango_units(run_min_pen_y);
    run_anchor_max_x = floor_pango_units(run_max_pen_x);
    run_anchor_max_y = floor_pango_units(run_max_pen_y);
    // Widen the surface for every glyph's ink box, not just the target's:
    // neighbours' ink extends well past their pens, and the pen-floor
    // partition below only reproduces the batch if no ink is clipped.
    {
        int64_t widen_x_position = 0;
        int64_t widen_pen_x;
        int64_t widen_pen_y;
        int64_t widen_anchor_x;
        int64_t widen_anchor_y;
        double widen_frac_x;
        double widen_frac_y;
        int widen_min_x;
        int widen_min_y;
        int widen_max_x;
        int widen_max_y;
        for (glyph_index = 0; glyph_index < request->run_glyphs->num_glyphs;
             glyph_index++) {
            const PangoGlyphInfo *run_glyph =
                &request->run_glyphs->glyphs[glyph_index];
            cairo_glyph_t widen_glyph;
            cairo_text_extents_t widen_extents;
            widen_glyph.index = (unsigned long) run_glyph->glyph;
            widen_glyph.x = 0.0;
            widen_glyph.y = 0.0;
            cairo_scaled_font_glyph_extents(request->scaled_font, &widen_glyph,
                                            1, &widen_extents);
            if (cairo_scaled_font_status(request->scaled_font) !=
                CAIRO_STATUS_SUCCESS) {
                return text_glyph_rasterization_fail(request);
            }
            widen_pen_x = request->run_x_units + widen_x_position +
                          (int64_t) run_glyph->geometry.x_offset -
                          request->origin_x_units;
            widen_pen_y = request->run_y_units +
                          (int64_t) run_glyph->geometry.y_offset -
                          request->origin_y_units;
            widen_anchor_x = floor_pango_units(widen_pen_x);
            widen_anchor_y = floor_pango_units(widen_pen_y);
            widen_frac_x = (double) (widen_pen_x -
                                     widen_anchor_x * PANGO_SCALE_INT) /
                           PANGO_SCALE;
            widen_frac_y = (double) (widen_pen_y -
                                     widen_anchor_y * PANGO_SCALE_INT) /
                           PANGO_SCALE;
            widen_min_x = (int) floor(widen_frac_x + widen_extents.x_bearing);
            widen_min_y = (int) floor(widen_frac_y + widen_extents.y_bearing);
            widen_max_x = (int) ceil(widen_frac_x + widen_extents.x_bearing +
                                     widen_extents.width);
            widen_max_y = (int) ceil(widen_frac_y + widen_extents.y_bearing +
                                     widen_extents.height);
            if (widen_anchor_x + widen_min_x < run_anchor_min_x) {
                run_anchor_min_x = widen_anchor_x + widen_min_x;
            }
            if (widen_anchor_x + widen_max_x > run_anchor_max_x) {
                run_anchor_max_x = widen_anchor_x + widen_max_x;
            }
            if (widen_anchor_y + widen_min_y < run_anchor_min_y) {
                run_anchor_min_y = widen_anchor_y + widen_min_y;
            }
            if (widen_anchor_y + widen_max_y > run_anchor_max_y) {
                run_anchor_max_y = widen_anchor_y + widen_max_y;
            }
            widen_x_position += run_glyph->geometry.width;
        }
    }
    (void) target_min_x;
    (void) target_min_y;
    (void) target_max_x;
    (void) target_max_y;
    if (run_anchor_min_x < INT32_MIN || run_anchor_max_x > INT32_MAX ||
        run_anchor_min_y < INT32_MIN || run_anchor_max_y > INT32_MAX) {
        return text_glyph_rasterization_fail(request);
    }
    margin_x = NUX_TEXT_ATLAS_MARGIN;
    margin_y = NUX_TEXT_ATLAS_MARGIN;
    surface_width = (int) (run_anchor_max_x - run_anchor_min_x) + 1 +
                    2 * margin_x;
    surface_height = (int) (run_anchor_max_y - run_anchor_min_y) + 1 +
                     2 * margin_y;
    if (surface_width < 16) surface_width = 16;
    if (surface_height < 16) surface_height = 16;
    if (surface_width > NUX_TEXT_ATLAS_MAX_SURFACE ||
        surface_height > NUX_TEXT_ATLAS_MAX_SURFACE) {
        return text_glyph_rasterization_fail(request);
    }
    run_left_offset = (int) (run_anchor_min_x - run_anchor_min_x) + margin_x;
    run_top_offset = (int) (run_anchor_min_y - run_anchor_min_y) + margin_y;
    batch_glyphs = (cairo_glyph_t *) calloc(
        (size_t) request->run_glyphs->num_glyphs, sizeof(*batch_glyphs));
    if (!batch_glyphs) return text_glyph_rasterization_fail(request);
    x_position = 0;
    for (glyph_index = 0; glyph_index < request->run_glyphs->num_glyphs;
         glyph_index++) {
        const PangoGlyphInfo *run_glyph =
            &request->run_glyphs->glyphs[glyph_index];
        batch_pen_x_units = request->run_x_units + (int64_t) x_position +
                            (int64_t) run_glyph->geometry.x_offset -
                            request->origin_x_units;
        batch_pen_y_units = request->run_y_units +
                            (int64_t) run_glyph->geometry.y_offset -
                            request->origin_y_units;
        batch_glyphs[glyph_index].index = (unsigned long) run_glyph->glyph;
        batch_glyphs[glyph_index].x =
            margin_x + (double) (batch_pen_x_units -
                                 run_anchor_min_x * PANGO_SCALE_INT) / PANGO_SCALE;
        batch_glyphs[glyph_index].y =
            margin_y + (double) (batch_pen_y_units -
                                 run_anchor_min_y * PANGO_SCALE_INT) / PANGO_SCALE;
        x_position += run_glyph->geometry.width;
    }
    (void) run_left_offset;
    (void) run_top_offset;
    surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, surface_width,
                                         surface_height);
    if (!surface || cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        free(batch_glyphs);
        if (surface) cairo_surface_destroy(surface);
        return text_glyph_rasterization_fail(request);
    }
    cairo_context = cairo_create(surface);
    if (!cairo_context || cairo_status(cairo_context) != CAIRO_STATUS_SUCCESS) {
        free(batch_glyphs);
        if (cairo_context) cairo_destroy(cairo_context);
        cairo_surface_destroy(surface);
        return text_glyph_rasterization_fail(request);
    }
    cairo_set_source_rgba(cairo_context, 0.0, 0.0, 0.0, 0.0);
    cairo_paint(cairo_context);
    cairo_set_source_rgba(cairo_context, 1.0, 1.0, 1.0, 1.0);
    cairo_set_scaled_font(cairo_context, request->scaled_font);
    cairo_show_glyphs(cairo_context, batch_glyphs,
                      request->run_glyphs->num_glyphs);
    free(batch_glyphs);
    batch_glyphs = NULL;
    cairo_surface_flush(surface);
    if (cairo_status(cairo_context) != CAIRO_STATUS_SUCCESS ||
        cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        cairo_destroy(cairo_context);
        cairo_surface_destroy(surface);
        return text_glyph_rasterization_fail(request);
    }
    source_data = cairo_image_surface_get_data(surface);
    stride = cairo_image_surface_get_stride(surface);
    if (!source_data || stride < surface_width * 4) {
        cairo_destroy(cairo_context);
        cairo_surface_destroy(surface);
        return text_glyph_rasterization_fail(request);
    }
    // Crop window: the pen-floor partition of the batch surface, so the
    // slices are disjoint and every batch pixel is painted exactly once.
    // The y window stays the target's ink box; x slices are disjoint, so
    // vertical overlap between glyphs cannot double-paint.
    {
        int prev_boundary = 0;
        int next_boundary = surface_width;
        int prev_pen_x_units;
        int next_pen_x_units;
        int prev_x_position;
        int next_x_position;
        int idx;
        prev_x_position = 0;
        next_x_position = 0;
        for (idx = 0; idx < request->target_index; idx++) {
            prev_x_position += request->run_glyphs->glyphs[idx].geometry.width;
        }
        prev_pen_x_units = request->run_x_units + (int64_t) prev_x_position +
                           (int64_t) request->run_glyphs->glyphs[request->target_index].geometry.x_offset -
                           request->origin_x_units;
        if (request->target_index > 0) {
            prev_boundary = margin_x +
                            (int) floor((double) (prev_pen_x_units -
                                                  run_anchor_min_x * PANGO_SCALE_INT) /
                                         PANGO_SCALE);
        }
        for (idx = 0; idx <= request->target_index; idx++) {
            next_x_position += request->run_glyphs->glyphs[idx].geometry.width;
        }
        next_pen_x_units = request->run_x_units + (int64_t) next_x_position +
                           (int64_t) request->run_glyphs->glyphs[request->target_index + 1 < request->run_glyphs->num_glyphs ? request->target_index + 1 : request->target_index].geometry.x_offset -
                           request->origin_x_units;
        if (request->target_index + 1 < request->run_glyphs->num_glyphs) {
            next_boundary = margin_x +
                            (int) floor((double) (next_pen_x_units -
                                                  run_anchor_min_x * PANGO_SCALE_INT) /
                                         PANGO_SCALE);
        }
        crop_min_pixel_x = prev_boundary;
        crop_max_pixel_x = next_boundary;
    }
    // The y window spans the whole surface: x slices are disjoint, so
    // vertical overlap between slices cannot double-paint, and hinting can
    // push ink a pixel past the nominal ink box.
    crop_min_pixel_y = 0;
    crop_max_pixel_y = surface_height;
    if (crop_min_pixel_x < 0 || crop_min_pixel_y < 0 ||
        crop_max_pixel_x > surface_width || crop_max_pixel_y > surface_height) {
        cairo_destroy(cairo_context);
        cairo_surface_destroy(surface);
        return text_glyph_rasterization_fail(request);
    }
    // Trim empty rows/columns inside the window.
    {
        int trim_min_x = crop_max_pixel_x;
        int trim_min_y = crop_max_pixel_y;
        int trim_max_x = -1;
        int trim_max_y = -1;
        for (pixel_y = crop_min_pixel_y; pixel_y < crop_max_pixel_y; pixel_y++) {
            const unsigned char *row =
                source_data + (size_t) pixel_y * (size_t) stride;
            for (pixel_x = crop_min_pixel_x; pixel_x < crop_max_pixel_x;
                 pixel_x++) {
                if (row[(size_t) pixel_x * 4U + 3U] != 0) {
                    if (pixel_x < trim_min_x) trim_min_x = pixel_x;
                    if (pixel_x > trim_max_x) trim_max_x = pixel_x;
                    if (pixel_y < trim_min_y) trim_min_y = pixel_y;
                    if (pixel_y > trim_max_y) trim_max_y = pixel_y;
                }
            }
        }
        if (trim_max_x < trim_min_x || trim_max_y < trim_min_y) {
            cropped_pixels = (unsigned char *) calloc(1, 1);
            if (!cropped_pixels) {
                cairo_destroy(cairo_context);
                cairo_surface_destroy(surface);
                return text_glyph_rasterization_fail(request);
            }
            cairo_destroy(cairo_context);
            cairo_surface_destroy(surface);
            *pixels = cropped_pixels;
            *width = 1;
            *height = 1;
            *quad_x = 0.0f;
            *quad_y = 0.0f;
            *quad_width = 0.0f;
            *quad_height = 0.0f;
            request->rasterized = 1;
            g_text_glyph_atlas_rasterizations += 1;
            return 1;
        }
        crop_min_pixel_x = trim_min_x;
        crop_min_pixel_y = trim_min_y;
        crop_max_pixel_x = trim_max_x + 1;
        crop_max_pixel_y = trim_max_y + 1;
    }
    if (crop_max_pixel_x - crop_min_pixel_x < 1 ||
        crop_max_pixel_y - crop_min_pixel_y < 1) {
        cropped_pixels = (unsigned char *) calloc(1, 1);
        if (!cropped_pixels) {
            cairo_destroy(cairo_context);
            cairo_surface_destroy(surface);
            return text_glyph_rasterization_fail(request);
        }
        cairo_destroy(cairo_context);
        cairo_surface_destroy(surface);
        *pixels = cropped_pixels;
        *width = 1;
        *height = 1;
        *quad_x = 0.0f;
        *quad_y = 0.0f;
        *quad_width = 0.0f;
        *quad_height = 0.0f;
        request->rasterized = 1;
        g_text_glyph_atlas_rasterizations += 1;
        return 1;
    }
    crop_width = crop_max_pixel_x - crop_min_pixel_x;
    crop_height = crop_max_pixel_y - crop_min_pixel_y;
    cropped_pixels = (unsigned char *) malloc((size_t) crop_width *
                                              (size_t) crop_height);
    if (!cropped_pixels) {
        cairo_destroy(cairo_context);
        cairo_surface_destroy(surface);
        return text_glyph_rasterization_fail(request);
    }
    for (pixel_y = 0; pixel_y < crop_height; pixel_y++) {
        const unsigned char *row = source_data +
            (size_t) (crop_min_pixel_y + pixel_y) * (size_t) stride;
        destination = cropped_pixels +
            (size_t) pixel_y * (size_t) crop_width;
        for (pixel_x = 0; pixel_x < crop_width; pixel_x++) {
            destination[pixel_x] =
                row[(size_t) (crop_min_pixel_x + pixel_x) * 4U + 3U];
        }
    }
    cairo_destroy(cairo_context);
    cairo_surface_destroy(surface);
    *pixels = cropped_pixels;
    *width = crop_width;
    *height = crop_height;
    *quad_x = (float) (crop_min_pixel_x - margin_x -
                       (int) (target_anchor_x - run_anchor_min_x));
    *quad_y = (float) (crop_min_pixel_y - margin_y -
                       (int) (target_anchor_y - run_anchor_min_y));
    *quad_width = (float) crop_width;
    *quad_height = (float) crop_height;
    request->rasterized = 1;
    g_text_glyph_atlas_rasterizations += 1;
    return 1;
}

typedef struct {
    int atlas_x;
    int atlas_y;
    int width;
    int height;
    int target_x;
    int target_y;
} text_glyph_placement_t;

typedef struct {
    text_glyph_placement_t *items;
    int count;
    int capacity;
} text_glyph_placements_t;

static void text_glyph_placements_free(text_glyph_placements_t *placements) {
    if (!placements) return;
    free(placements->items);
    placements->items = NULL;
    placements->count = 0;
    placements->capacity = 0;
}

static int text_glyph_placements_push(text_glyph_placements_t *placements,
                                      const text_glyph_placement_t *placement) {
    int next_capacity;
    text_glyph_placement_t *next_items;
    if (!placements || !placement) return 0;
    if (placements->count >= NUX_TEXT_ATLAS_MAX_PLACEMENTS) return 0;
    if (placements->count >= placements->capacity) {
        next_capacity =
            placements->capacity == 0 ? 64 : placements->capacity * 2;
        if (next_capacity > NUX_TEXT_ATLAS_MAX_PLACEMENTS) {
            next_capacity = NUX_TEXT_ATLAS_MAX_PLACEMENTS;
        }
        next_items = (text_glyph_placement_t *) malloc(
            (size_t) next_capacity * sizeof(*next_items));
        if (!next_items) return 0;
        if (placements->items && placements->count > 0) {
            memcpy(next_items, placements->items,
                   (size_t) placements->count * sizeof(*next_items));
        }
        free(placements->items);
        placements->items = next_items;
        placements->capacity = next_capacity;
    }
    placements->items[placements->count] = *placement;
    placements->count++;
    return 1;
}

static int text_glyph_atlas_compose(const text_glyph_placements_t *placements,
                                    int width, int height,
                                    unsigned char **coverage_out) {
    nu_glyph_atlas_t *atlas = g_text_glyph_atlas;
    const unsigned char *atlas_pixels;
    int atlas_width;
    int atlas_height;
    int atlas_stride;
    unsigned char *atlas_buffer = NULL;
    cairo_surface_t *atlas_surface = NULL;
    cairo_surface_t *target_surface = NULL;
    cairo_t *target_context = NULL;
    unsigned char *target_data;
    int target_stride;
    unsigned char *coverage;
    int row_index;
    int placement_index;
    if (!placements || !coverage_out || width < 1 || height < 1 || !atlas) {
        return 0;
    }
    *coverage_out = NULL;
    if (placements->count == 0) {
        coverage = (unsigned char *) calloc(
            (size_t) width * (size_t) height, 1);
        if (!coverage) return 0;
        *coverage_out = coverage;
        return 1;
    }
    atlas_pixels = nu_glyph_atlas_pixels(atlas);
    atlas_width = nu_glyph_atlas_width(atlas);
    atlas_height = nu_glyph_atlas_height(atlas);
    if (!atlas_pixels || atlas_width < 1 || atlas_height < 1) return 0;
    atlas_stride = cairo_format_stride_for_width(CAIRO_FORMAT_A8, atlas_width);
    if (atlas_stride < atlas_width) return 0;
    atlas_buffer = (unsigned char *) calloc(
        (size_t) atlas_stride * (size_t) atlas_height, 1);
    if (!atlas_buffer) return 0;
    for (row_index = 0; row_index < atlas_height; row_index++) {
        memcpy(atlas_buffer + (size_t) row_index * (size_t) atlas_stride,
               atlas_pixels + (size_t) row_index * (size_t) atlas_width,
               (size_t) atlas_width);
    }
    atlas_surface = cairo_image_surface_create_for_data(
        atlas_buffer, CAIRO_FORMAT_A8, atlas_width, atlas_height, atlas_stride);
    if (!atlas_surface ||
        cairo_surface_status(atlas_surface) != CAIRO_STATUS_SUCCESS) {
        goto fail;
    }
    cairo_surface_mark_dirty(atlas_surface);
    target_surface = cairo_image_surface_create(CAIRO_FORMAT_A8, width, height);
    if (!target_surface ||
        cairo_surface_status(target_surface) != CAIRO_STATUS_SUCCESS) {
        goto fail;
    }
    target_context = cairo_create(target_surface);
    if (!target_context ||
        cairo_status(target_context) != CAIRO_STATUS_SUCCESS) {
        goto fail;
    }
    cairo_set_source_rgba(target_context, 0.0, 0.0, 0.0, 0.0);
    cairo_paint(target_context);
    for (placement_index = 0; placement_index < placements->count;
         placement_index++) {
        const text_glyph_placement_t *placement =
            &placements->items[placement_index];
        int64_t right = (int64_t) placement->target_x + placement->width;
        int64_t bottom = (int64_t) placement->target_y + placement->height;
        if (placement->width < 1 || placement->height < 1 ||
            placement->target_x >= width || placement->target_y >= height ||
            right <= 0 || bottom <= 0) {
            continue;
        }
        cairo_save(target_context);
        cairo_rectangle(target_context, placement->target_x,
                        placement->target_y, placement->width,
                        placement->height);
        cairo_clip(target_context);
        cairo_set_source_rgba(target_context, 1.0, 1.0, 1.0, 1.0);
        cairo_mask_surface(
            target_context, atlas_surface,
            (double) placement->target_x - (double) placement->atlas_x,
            (double) placement->target_y - (double) placement->atlas_y);
        cairo_restore(target_context);
    }
    cairo_surface_flush(target_surface);
    if (cairo_status(target_context) != CAIRO_STATUS_SUCCESS ||
        cairo_surface_status(target_surface) != CAIRO_STATUS_SUCCESS) {
        goto fail;
    }
    target_data = cairo_image_surface_get_data(target_surface);
    target_stride = cairo_image_surface_get_stride(target_surface);
    if (!target_data || target_stride < width) goto fail;
    coverage = (unsigned char *) malloc((size_t) width * (size_t) height);
    if (!coverage) goto fail;
    for (row_index = 0; row_index < height; row_index++) {
        memcpy(coverage + (size_t) row_index * (size_t) width,
               target_data + (size_t) row_index * (size_t) target_stride,
               (size_t) width);
    }
    cairo_destroy(target_context);
    cairo_surface_destroy(target_surface);
    cairo_surface_destroy(atlas_surface);
    free(atlas_buffer);
    *coverage_out = coverage;
    return 1;
fail:
    if (target_context) cairo_destroy(target_context);
    if (target_surface) cairo_surface_destroy(target_surface);
    if (atlas_surface) cairo_surface_destroy(atlas_surface);
    free(atlas_buffer);
    return 0;
}

static int text_glyph_atlas_bitmap(const char *text, int size, int weight,
                                   int italic, const char *family,
                                   int spacing_milli, int width, int height,
                                   int baseline, int origin_x, int origin_y,
                                   naxui_text_bitmap_t *out) {
    PangoLayout *layout = NULL;
    PangoLayoutIter *iterator = NULL;
    text_glyph_placements_t placements = { NULL, 0, 0 };
    unsigned char *coverage = NULL;
    int more_lines = 1;
    int glyph_occurrences = 0;
    if (!text_glyph_atlas_enabled()) {
        g_text_glyph_atlas_disabled_calls += 1;
        return 0;
    }
    if (!load_glyph_atlas_symbols() || !ensure_measure_context()) {
        goto fallback;
    }
    if (!g_text_glyph_atlas) {
        g_text_glyph_atlas = nu_glyph_atlas_create(
            NUX_TEXT_ATLAS_INITIAL_SIZE, NUX_TEXT_ATLAS_INITIAL_SIZE,
            NUX_TEXT_ATLAS_MAX_SIZE, 1);
        if (!g_text_glyph_atlas) goto fallback;
    }
    layout = make_layout(g_measure_cr, text, size, weight, italic, family,
                         spacing_milli);
    if (!layout) goto fallback;
    iterator = pango_layout_get_iter(layout);
    if (!iterator) goto fallback;
    while (more_lines) {
        PangoRectangle line_rect;
        int line_baseline;
        int x_offset = 0;
        PangoLayoutRun *run;
        pango_layout_iter_get_line_extents(iterator, NULL, &line_rect);
        line_baseline = pango_layout_iter_get_baseline(iterator);
        run = pango_layout_iter_get_run_readonly(iterator);
        while (run) {
            const PangoAnalysis *analysis;
            PangoFontDescription *description;
            char *font_name;
            uint64_t font_hash;
            cairo_scaled_font_t *scaled_font;
            int glyph_string_width;
            int64_t run_x_units;
            int64_t run_y_units;
            int x_position = 0;
            int glyph_index;
            if (!text_glyph_run_supported(run)) goto fallback;
            analysis = &run->item->analysis;
            description =
                pango_font_describe_with_absolute_size(analysis->font);
            if (!description) goto fallback;
            font_name = pango_font_description_to_string(description);
            pango_font_description_free(description);
            if (!font_name || !font_name[0]) {
                if (font_name) g_free(font_name);
                goto fallback;
            }
            font_hash = text_glyph_hash_string(font_name);
            g_free(font_name);
            scaled_font = pango_cairo_font_get_scaled_font(
                (PangoCairoFont *) analysis->font);
            if (!scaled_font) goto fallback;
            glyph_string_width = pango_glyph_string_get_width(run->glyphs);
            if (glyph_string_width < 0) goto fallback;
            run_x_units = (int64_t) line_rect.x + (int64_t) x_offset +
                          (int64_t) run->start_x_offset;
            run_y_units = (int64_t) line_baseline - (int64_t) run->y_offset;
            // The batch render depends on the whole run, so the cache key
            // must capture the run's glyph sequence and advances. A slice
            // rendered for one run is not valid for another run.
            uint64_t run_hash = 1469598103934665603ULL;
            {
                int run_index;
                for (run_index = 0; run_index < run->glyphs->num_glyphs;
                     run_index++) {
                    const PangoGlyphInfo *run_glyph =
                        &run->glyphs->glyphs[run_index];
                    run_hash = text_glyph_hash_mix(run_hash, run_glyph->glyph);
                    run_hash = text_glyph_hash_mix(
                        run_hash, (uint32_t) run_glyph->geometry.width);
                    run_hash = text_glyph_hash_mix(
                        run_hash, (uint32_t) run_glyph->geometry.x_offset);
                    run_hash = text_glyph_hash_mix(
                        run_hash, (uint32_t) run_glyph->geometry.y_offset);
                }
            }
            for (glyph_index = 0; glyph_index < run->glyphs->num_glyphs;
                 glyph_index++) {
                const PangoGlyphInfo *glyph =
                    &run->glyphs->glyphs[glyph_index];
                if (glyph->glyph != PANGO_GLYPH_EMPTY) {
                    int64_t pen_x_units;
                    int64_t pen_y_units;
                    int64_t bitmap_x_units;
                    int64_t bitmap_y_units;
                    int anchor_x;
                    int anchor_y;
                    int rem_x;
                    int rem_y;
                    uint64_t key;
                    text_glyph_request_t request;
                    nu_glyph_atlas_entry_t entry;
                    int count_before;
                    int quad_x;
                    int quad_y;
                    int64_t target_x;
                    int64_t target_y;
                    int64_t target_right;
                    int64_t target_bottom;
                    text_glyph_placement_t placement;
                    if (glyph_occurrences >= NUX_TEXT_ATLAS_MAX_PLACEMENTS) {
                        goto fallback;
                    }
                    glyph_occurrences += 1;
                    if (nu_glyph_atlas_glyph_count(g_text_glyph_atlas) >=
                        NUX_TEXT_ATLAS_MAX_GLYPHS) {
                        goto fallback;
                    }
                    pen_x_units = run_x_units + (int64_t) x_position +
                                  (int64_t) glyph->geometry.x_offset;
                    pen_y_units =
                        run_y_units + (int64_t) glyph->geometry.y_offset;
                    bitmap_x_units =
                        pen_x_units - (int64_t) origin_x * PANGO_SCALE_INT;
                    bitmap_y_units =
                        pen_y_units - (int64_t) origin_y * PANGO_SCALE_INT;
                    if (bitmap_x_units <
                            (int64_t) INT32_MIN * PANGO_SCALE_INT ||
                        bitmap_x_units >
                            (int64_t) INT32_MAX * PANGO_SCALE_INT ||
                        bitmap_y_units <
                            (int64_t) INT32_MIN * PANGO_SCALE_INT ||
                        bitmap_y_units >
                            (int64_t) INT32_MAX * PANGO_SCALE_INT) {
                        goto fallback;
                    }
                    anchor_x = floor_pango_units(bitmap_x_units);
                    anchor_y = floor_pango_units(bitmap_y_units);
                    rem_x = (int) (bitmap_x_units -
                                   (int64_t) anchor_x * PANGO_SCALE_INT);
                    rem_y = (int) (bitmap_y_units -
                                   (int64_t) anchor_y * PANGO_SCALE_INT);
                    if (rem_x < 0 || rem_x >= PANGO_SCALE_INT ||
                        rem_y < 0 || rem_y >= PANGO_SCALE_INT) {
                        goto fallback;
                    }
                    key = text_glyph_hash_mix(font_hash, glyph->glyph);
                    key = text_glyph_hash_mix(key, (uint32_t) rem_x);
                    key = text_glyph_hash_mix(key, (uint32_t) rem_y);
                    key = text_glyph_hash_mix(key, (uint32_t) run_hash);
                    key = text_glyph_hash_mix(key, (uint32_t) (run_hash >> 32));
                    // The pen-floor partition slice captures ink from the
                    // previous glyph that falls in the column, so slices
                    // are only valid for this glyph's position in the run.
                    key = text_glyph_hash_mix(key, (uint32_t) glyph_index);
                    memset(&request, 0, sizeof(request));
                    request.scaled_font = scaled_font;
                    request.glyph = glyph->glyph;
                    request.rem_x = rem_x;
                    request.rem_y = rem_y;
                    request.run_glyphs = run->glyphs;
                    request.target_index = glyph_index;
                    request.run_x_units = run_x_units;
                    request.run_y_units = run_y_units;
                    request.origin_x_units = (int64_t) origin_x * PANGO_SCALE_INT;
                    request.origin_y_units = (int64_t) origin_y * PANGO_SCALE_INT;
                    memset(&entry, 0, sizeof(entry));
                    count_before =
                        nu_glyph_atlas_glyph_count(g_text_glyph_atlas);
                    if (!nu_glyph_atlas_ensure(
                            g_text_glyph_atlas, key, &request,
                            rasterize_text_glyph, &entry)) {
                        if (!request.rasterized || request.failed) {
                            goto fallback;
                        }
                        if (!nu_glyph_atlas_grow(g_text_glyph_atlas)) {
                            goto fallback;
                        }
                        memset(&request, 0, sizeof(request));
                        request.scaled_font = scaled_font;
                        request.glyph = glyph->glyph;
                        request.rem_x = rem_x;
                        request.rem_y = rem_y;
                        request.run_glyphs = run->glyphs;
                        request.target_index = glyph_index;
                        request.run_x_units = run_x_units;
                        request.run_y_units = run_y_units;
                        request.origin_x_units = (int64_t) origin_x * PANGO_SCALE_INT;
                        request.origin_y_units = (int64_t) origin_y * PANGO_SCALE_INT;
                        count_before =
                            nu_glyph_atlas_glyph_count(g_text_glyph_atlas);
                        if (!nu_glyph_atlas_ensure(
                                g_text_glyph_atlas, key, &request,
                                rasterize_text_glyph, &entry)) {
                            goto fallback;
                        }
                    }
                    if (!request.rasterized && !request.failed &&
                        nu_glyph_atlas_glyph_count(g_text_glyph_atlas) ==
                            count_before) {
                        g_text_glyph_atlas_hits += 1;
                    }
                    if (entry.quad_width > 0.0f && entry.quad_height > 0.0f) {
                        if (!isfinite(entry.quad_x) ||
                            !isfinite(entry.quad_y) ||
                            !isfinite(entry.quad_width) ||
                            !isfinite(entry.quad_height)) {
                            goto fallback;
                        }
                        quad_x = (int) entry.quad_x;
                        quad_y = (int) entry.quad_y;
                        target_x = (int64_t) anchor_x + (int64_t) quad_x;
                        target_y = (int64_t) anchor_y + (int64_t) quad_y;
                        target_right = target_x + (int64_t) entry.width;
                        target_bottom = target_y + (int64_t) entry.height;
                        if (entry.width < 1 || entry.height < 1 ||
                            target_x < INT32_MIN || target_x > INT32_MAX ||
                            target_y < INT32_MIN || target_y > INT32_MAX ||
                            target_right < INT32_MIN ||
                            target_right > INT32_MAX ||
                            target_bottom < INT32_MIN ||
                            target_bottom > INT32_MAX) {
                            goto fallback;
                        }
                        placement.atlas_x = entry.x;
                        placement.atlas_y = entry.y;
                        placement.width = entry.width;
                        placement.height = entry.height;
                        placement.target_x = (int) target_x;
                        placement.target_y = (int) target_y;
                        if (!text_glyph_placements_push(&placements,
                                                        &placement)) {
                            goto fallback;
                        }
                    }
                }
                x_position += glyph->geometry.width;
            }
            x_offset += glyph_string_width + run->end_x_offset;
            if (!pango_layout_iter_next_run(iterator)) break;
            run = pango_layout_iter_get_run_readonly(iterator);
        }
        more_lines = pango_layout_iter_next_line(iterator);
    }
    pango_layout_iter_free(iterator);
    iterator = NULL;
    g_object_unref(layout);
    layout = NULL;
    if (!text_glyph_atlas_compose(&placements, width, height, &coverage)) {
        goto fallback;
    }
    out->width = width;
    out->height = height;
    out->baseline = baseline;
    out->origin_x = origin_x;
    out->origin_y = origin_y;
    out->coverage = coverage;
    coverage = NULL;
    text_glyph_placements_free(&placements);
    return 1;
fallback:
    free(coverage);
    text_glyph_placements_free(&placements);
    if (iterator) pango_layout_iter_free(iterator);
    if (layout) g_object_unref(layout);
    g_text_glyph_atlas_fallbacks += 1;
    return 0;
}

int ntx_text_glyph_atlas_enabled(void) {
    return text_glyph_atlas_enabled();
}

int ntx_text_glyph_atlas_hits(void) {
    return g_text_glyph_atlas_hits;
}

int ntx_text_glyph_atlas_rasterizations(void) {
    return g_text_glyph_atlas_rasterizations;
}

int ntx_text_glyph_atlas_fallbacks(void) {
    return g_text_glyph_atlas_fallbacks;
}

int ntx_text_glyph_atlas_glyphs(void) {
    return nu_glyph_atlas_glyph_count(g_text_glyph_atlas);
}

int ntx_text_glyph_atlas_disabled_calls(void) {
    return g_text_glyph_atlas_disabled_calls;
}

int ntx_text_glyph_atlas_idle_destroys(void) {
    return g_text_glyph_atlas_idle_destroys;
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
        // The atlas re-derives placements from its own layout and only fills
        // `out` on success, so a failure here falls through to the direct
        // layout raster below with `layout` still owned by this frame.
        if (text_glyph_atlas_bitmap(text, size, weight, italic, family,
                                    spacing_milli, width, height, baseline,
                                    origin_x, origin_y, out)) {
            g_object_unref(layout);
            return 1;
        }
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
    if (text_glyph_atlas_bitmap(text, size, weight, italic, family,
                                spacing_milli, width, height, baseline,
                                origin_x, origin_y, out)) {
        return 1;
    }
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
    if (g_text_glyph_atlas) {
        nu_glyph_atlas_destroy(g_text_glyph_atlas);
        g_text_glyph_atlas = NULL;
        g_text_glyph_atlas_idle_destroys += 1;
        released = 1;
    }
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
