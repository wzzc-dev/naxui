// Count PNG pixels matching a colour inside a rectangle. This gives runtime
// smoke tests reliable evidence for anti-aliased text and 2px focus rings
// where a single sampled pixel is ambiguous.

#include <png.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int parse_hex(const char *text, int *r, int *g, int *b) {
    if (text[0] == '#') text += 1;
    return sscanf(text, "%2x%2x%2x", r, g, b) == 3;
}

static int parse_rect(const char *text, int *x, int *y, int *w, int *h) {
    return sscanf(text, "%d,%d,%d,%d", x, y, w, h) == 4;
}

static void usage(const char *argv0) {
    fprintf(stderr,
            "usage: %s <png> <x,y,w,h> <#rrggbb> <tolerance> <min-pixels> "
            "<max-pixels|-> [alpha] [over-hex]\n",
            argv0);
}

int main(int argc, char **argv) {
    if (argc < 7) {
        usage(argv[0]);
        return 2;
    }
    const char *path = argv[1];
    int x = 0, y = 0, w = 0, h = 0;
    if (!parse_rect(argv[2], &x, &y, &w, &h)) {
        fprintf(stderr, "png_region_probe: bad rect %s\n", argv[2]);
        return 2;
    }
    int er = 0, eg = 0, eb = 0;
    if (!parse_hex(argv[3], &er, &eg, &eb)) {
        fprintf(stderr, "png_region_probe: bad colour %s\n", argv[3]);
        return 2;
    }
    int tolerance = atoi(argv[4]);
    long min_pixels = atol(argv[5]);
    long max_pixels = -1;
    if (strcmp(argv[6], "-") != 0) max_pixels = atol(argv[6]);
    int alpha = -1;
    int over_r = 0, over_g = 0, over_b = 0;
    if (argc > 7) alpha = atoi(argv[7]);
    if (argc > 8 && !parse_hex(argv[8], &over_r, &over_g, &over_b)) {
        fprintf(stderr, "png_region_probe: bad background %s\n", argv[8]);
        return 2;
    }
    if (alpha >= 0) {
        if (alpha > 255) alpha = 255;
        er = (er * alpha + over_r * (255 - alpha) + 127) / 255;
        eg = (eg * alpha + over_g * (255 - alpha) + 127) / 255;
        eb = (eb * alpha + over_b * (255 - alpha) + 127) / 255;
    }
    if (tolerance < 0) tolerance = 0;

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        fprintf(stderr, "png_region_probe: cannot open %s\n", path);
        return 2;
    }
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png ? png_create_info_struct(png) : NULL;
    if (!png || !info) {
        if (png) png_destroy_read_struct(&png, info ? &info : NULL, NULL);
        fclose(fp);
        return 2;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        fprintf(stderr, "png_region_probe: failed to read %s\n", path);
        return 2;
    }
    png_init_io(png, fp);
    png_read_info(png, info);
    int width = (int) png_get_image_width(png, info);
    int height = (int) png_get_image_height(png, info);
    int color_type = png_get_color_type(png, info);
    int bit_depth = png_get_bit_depth(png, info);
    if (color_type == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (bit_depth == 16) png_set_strip_16(png);
    if (color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png);
    }
    png_read_update_info(png, info);

    int channels = png_get_channels(png, info);
    if (channels < 3) {
        fprintf(stderr, "png_region_probe: unsupported channel count %d\n", channels);
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        return 2;
    }

    size_t row_bytes = png_get_rowbytes(png, info);
    unsigned char *row = (unsigned char *) malloc(row_bytes);
    if (!row) {
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        return 2;
    }
    long matched = 0;
    long closest_distance = -1;
    int closest_r = 0, closest_g = 0, closest_b = 0;
    for (int py = 0; py < height; ++py) {
        png_read_row(png, row, NULL);
        if (py < y || py >= y + h) continue;
        for (int px = 0; px < width; ++px) {
            if (px < x || px >= x + w) continue;
            const unsigned char *p = row + (size_t) px * (size_t) channels;
            int dr = abs((int) p[0] - er);
            int dg = abs((int) p[1] - eg);
            int db = abs((int) p[2] - eb);
            int distance = dr > dg ? (dr > db ? dr : db) : (dg > db ? dg : db);
            if (closest_distance < 0 || distance < closest_distance) {
                closest_distance = distance;
                closest_r = p[0];
                closest_g = p[1];
                closest_b = p[2];
            }
            if (distance <= tolerance) matched += 1;
        }
    }
    free(row);
    png_destroy_read_struct(&png, &info, NULL);
    fclose(fp);

    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > width || y + h > height) {
        fprintf(stderr,
                "png_region_probe: rect %d,%d,%d,%d exceeds image %dx%d\n",
                x, y, w, h, width, height);
        return 2;
    }
    printf("expected=#%02x%02x%02x matched=%ld tolerance=%d "
           "closest=#%02x%02x%02x distance=%ld\n",
           er, eg, eb, matched, tolerance,
           closest_r, closest_g, closest_b, closest_distance);
    if (matched < min_pixels) {
        fprintf(stderr, "png_region_probe: matched %ld < %ld\n", matched, min_pixels);
        return 1;
    }
    if (max_pixels >= 0 && matched > max_pixels) {
        fprintf(stderr, "png_region_probe: matched %ld > %ld\n", matched, max_pixels);
        return 1;
    }
    return 0;
}
