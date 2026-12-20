// Write a deterministic opaque solid-color RGB PNG for runtime asset tests.

#include <png.h>

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int parse_int(const char *text, int minimum, int maximum, int *out) {
    char *end = NULL;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' ||
        value < minimum || value > maximum) {
        return 0;
    }
    *out = (int) value;
    return 1;
}

static void usage(const char *argv0) {
    fprintf(stderr,
            "usage: %s <out.png> <width> <height> <r> <g> <b>\n",
            argv0);
}

int main(int argc, char **argv) {
    if (argc != 7) {
        usage(argv[0]);
        return 2;
    }
    int width = 0, height = 0, red = 0, green = 0, blue = 0;
    if (!parse_int(argv[2], 1, 4096, &width) ||
        !parse_int(argv[3], 1, 4096, &height) ||
        !parse_int(argv[4], 0, 255, &red) ||
        !parse_int(argv[5], 0, 255, &green) ||
        !parse_int(argv[6], 0, 255, &blue)) {
        fprintf(stderr,
                "png_solid_write: expected dimensions 1..4096 and colors 0..255\n");
        return 2;
    }
    size_t row_bytes = (size_t) width * 3U;
    if (row_bytes == 0 || row_bytes > SIZE_MAX / (size_t) height) {
        fprintf(stderr, "png_solid_write: image size overflow\n");
        return 2;
    }

    FILE *fp = fopen(argv[1], "wb");
    if (!fp) {
        fprintf(stderr, "png_solid_write: cannot open %s\n", argv[1]);
        return 1;
    }
    png_structp png = png_create_write_struct(
        PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png ? png_create_info_struct(png) : NULL;
    unsigned char *row = (unsigned char *) malloc(row_bytes);
    if (!png || !info || !row) {
        fprintf(stderr, "png_solid_write: failed to initialize libpng\n");
        if (png) png_destroy_write_struct(&png, info ? &info : NULL);
        free(row);
        fclose(fp);
        return 1;
    }
    if (setjmp(png_jmpbuf(png))) {
        fprintf(stderr, "png_solid_write: failed to encode %s\n", argv[1]);
        png_destroy_write_struct(&png, &info);
        free(row);
        fclose(fp);
        return 1;
    }

    for (int x = 0; x < width; ++x) {
        row[x * 3 + 0] = (unsigned char) red;
        row[x * 3 + 1] = (unsigned char) green;
        row[x * 3 + 2] = (unsigned char) blue;
    }
    png_init_io(png, fp);
    png_set_IHDR(png, info, (png_uint_32) width, (png_uint_32) height, 8,
                 PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    for (int y = 0; y < height; ++y) {
        png_write_row(png, row);
    }
    png_write_end(png, NULL);
    png_destroy_write_struct(&png, &info);
    free(row);
    if (fclose(fp) != 0) {
        fprintf(stderr, "png_solid_write: cannot close %s\n", argv[1]);
        return 1;
    }
    return 0;
}
