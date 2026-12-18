#ifndef NAXUI_WIN32_DPI_H
#define NAXUI_WIN32_DPI_H

// Pure Win32 DPI math shared by native/win32.c and the deterministic smoke
// test. Coordinates in NaxUI are logical 96-DPI pixels; Win32 monitor/window
// APIs report device pixels on a per-monitor-DPI-aware process.

#define NAXUI_DPI_BASE 96

static inline int naxui_dpi_div_round(int value, int numerator, int denominator) {
    long long scaled;
    if (denominator <= 0) return 0;
    scaled = (long long) value * (long long) numerator;
    if (scaled >= 0) {
        return (int) ((scaled + (long long) denominator / 2) /
                      (long long) denominator);
    }
    return (int) (-(((-scaled) + (long long) denominator / 2) /
                    (long long) denominator));
}

static inline int naxui_dpi_scale_milli(int dpi) {
    if (dpi <= 0) dpi = NAXUI_DPI_BASE;
    return naxui_dpi_div_round(dpi, 1000, NAXUI_DPI_BASE);
}

static inline int naxui_dpi_physical_to_logical(int physical, int dpi) {
    if (dpi <= 0) dpi = NAXUI_DPI_BASE;
    return naxui_dpi_div_round(physical, NAXUI_DPI_BASE, dpi);
}

static inline int naxui_dpi_logical_to_physical(int logical, int dpi) {
    if (dpi <= 0) dpi = NAXUI_DPI_BASE;
    return naxui_dpi_div_round(logical, dpi, NAXUI_DPI_BASE);
}

static inline int naxui_dpi_div_floor(int value, int numerator, int denominator) {
    long long scaled;
    long long quotient;
    long long remainder;
    if (denominator <= 0) return 0;
    scaled = (long long) value * (long long) numerator;
    quotient = scaled / (long long) denominator;
    remainder = scaled % (long long) denominator;
    if (remainder < 0) quotient -= 1;
    return (int) quotient;
}

static inline int naxui_dpi_div_ceil(int value, int numerator, int denominator) {
    long long scaled;
    long long quotient;
    long long remainder;
    if (denominator <= 0) return 0;
    scaled = (long long) value * (long long) numerator;
    quotient = scaled / (long long) denominator;
    remainder = scaled % (long long) denominator;
    if (remainder > 0) quotient += 1;
    return (int) quotient;
}

static inline int naxui_dpi_logical_to_physical_floor(int logical, int dpi) {
    if (dpi <= 0) dpi = NAXUI_DPI_BASE;
    return naxui_dpi_div_floor(logical, dpi, NAXUI_DPI_BASE);
}

static inline int naxui_dpi_logical_to_physical_ceil(int logical, int dpi) {
    if (dpi <= 0) dpi = NAXUI_DPI_BASE;
    return naxui_dpi_div_ceil(logical, dpi, NAXUI_DPI_BASE);
}

static inline void naxui_dpi_damage_rect_to_physical(int x, int y,
                                                     int width, int height,
                                                     int dpi, int *out_x,
                                                     int *out_y, int *out_w,
                                                     int *out_h) {
    int left = naxui_dpi_logical_to_physical_floor(x, dpi);
    int top = naxui_dpi_logical_to_physical_floor(y, dpi);
    int right = naxui_dpi_logical_to_physical_ceil(x + width, dpi);
    int bottom = naxui_dpi_logical_to_physical_ceil(y + height, dpi);
    if (out_x) *out_x = left;
    if (out_y) *out_y = top;
    if (out_w) *out_w = right - left;
    if (out_h) *out_h = bottom - top;
}

#endif
