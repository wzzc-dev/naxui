// Compare the RGB pixels of two PNG images, either across the full image,
// inside one rectangle, or outside one rectangle, or report text ink and
// antialias coverage for one image.
// Alpha is ignored so Cairo ARGB32 and soft premultiplied ARGB encodings can be
// compared on opaque primitive regions without treating alpha-channel byte
// differences as failures.

#include <png.h>

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int width;
    int height;
    int channels;
    size_t row_bytes;
    unsigned char *pixels;
    unsigned char **rows;
} decoded_png_t;

static int parse_rect(const char *text, int *x, int *y, int *w, int *h) {
    int consumed = 0;
    if (sscanf(text, "%d,%d,%d,%d%n", x, y, w, h, &consumed) != 4) {
        return 0;
    }
    return text[consumed] == '\0';
}

static void decoded_png_free(decoded_png_t *image) {
    free(image->rows);
    free(image->pixels);
    memset(image, 0, sizeof(*image));
}

static int decode_png(const char *path, decoded_png_t *out) {
    memset(out, 0, sizeof(*out));

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        fprintf(stderr, "png_rgb_compare: cannot open %s\n", path);
        return 0;
    }
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png ? png_create_info_struct(png) : NULL;
    if (!png || !info) {
        if (png) png_destroy_read_struct(&png, info ? &info : NULL, NULL);
        fclose(fp);
        fprintf(stderr, "png_rgb_compare: cannot initialize libpng for %s\n", path);
        return 0;
    }
    if (setjmp(png_jmpbuf(png))) {
        decoded_png_free(out);
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        fprintf(stderr, "png_rgb_compare: failed to decode %s\n", path);
        return 0;
    }

    png_init_io(png, fp);
    png_read_info(png, info);
    int width = (int) png_get_image_width(png, info);
    int height = (int) png_get_image_height(png, info);
    int color_type = (int) png_get_color_type(png, info);
    int bit_depth = (int) png_get_bit_depth(png, info);
    if (width <= 0 || height <= 0) {
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        fprintf(stderr, "png_rgb_compare: invalid dimensions in %s\n", path);
        return 0;
    }
    if (color_type == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8) {
        png_set_expand_gray_1_2_4_to_8(png);
    }
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (bit_depth == 16) png_set_strip_16(png);
    if (color_type == PNG_COLOR_TYPE_GRAY ||
        color_type == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png);
    }
    png_read_update_info(png, info);

    int channels = (int) png_get_channels(png, info);
    if (channels < 3) {
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        fprintf(stderr, "png_rgb_compare: unsupported channel count %d in %s\n",
                channels, path);
        return 0;
    }
    size_t row_bytes = png_get_rowbytes(png, info);
    if (row_bytes == 0 || (size_t) height > SIZE_MAX / row_bytes ||
        (size_t) height > SIZE_MAX / sizeof(*out->rows)) {
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        fprintf(stderr, "png_rgb_compare: image too large in %s\n", path);
        return 0;
    }
    out->rows = (unsigned char **) malloc((size_t) height * sizeof(*out->rows));
    out->pixels = (unsigned char *) malloc((size_t) height * row_bytes);
    if (!out->rows || !out->pixels) {
        decoded_png_free(out);
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        fprintf(stderr, "png_rgb_compare: out of memory decoding %s\n", path);
        return 0;
    }
    for (int y = 0; y < height; ++y) {
        out->rows[y] = out->pixels + (size_t) y * row_bytes;
    }

    png_read_image(png, out->rows);
    png_read_end(png, NULL);
    out->width = width;
    out->height = height;
    out->channels = channels;
    out->row_bytes = row_bytes;

    png_destroy_read_struct(&png, &info, NULL);
    fclose(fp);
    return 1;
}

static void usage(const char *argv0) {
    fprintf(stderr,
            "usage: %s <left.png> <right.png> [x,y,w,h]\n"
            "       %s --outside <left.png> <right.png> x,y,w,h\n"
            "       %s --coverage <png>\n",
            argv0, argv0, argv0);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        usage(argv[0]);
        return 2;
    }
    if (strcmp(argv[1], "--coverage") == 0) {
        if (argc != 3) {
            usage(argv[0]);
            return 2;
        }
        decoded_png_t image;
        if (!decode_png(argv[2], &image)) return 2;
        long ink = 0;
        long partial = 0;
        for (int py = 0; py < image.height; ++py) {
            const unsigned char *row =
                image.pixels + (size_t) py * image.row_bytes;
            for (int px = 0; px < image.width; ++px) {
                const unsigned char *pixel =
                    row + (size_t) px * (size_t) image.channels;
                unsigned char r = pixel[0];
                unsigned char g = pixel[1];
                unsigned char b = pixel[2];
                if (r != 0 || g != 0 || b != 0) ink += 1;
                if (r > 0 && g > 0 && b > 0 &&
                    (r < 255 || g < 255 || b < 255)) {
                    partial += 1;
                }
            }
        }
        printf("dimensions=%dx%d ink=%ld partial=%ld\n",
               image.width, image.height, ink, partial);
        decoded_png_free(&image);
        return 0;
    }

    int outside_requested = 0;
    const char *left_path = NULL;
    const char *right_path = NULL;
    const char *rect_text = NULL;
    if (strcmp(argv[1], "--outside") == 0) {
        if (argc != 5) {
            usage(argv[0]);
            return 2;
        }
        outside_requested = 1;
        left_path = argv[2];
        right_path = argv[3];
        rect_text = argv[4];
    } else {
        if (argc < 3 || argc > 4) {
            usage(argv[0]);
            return 2;
        }
        left_path = argv[1];
        right_path = argv[2];
        if (argc == 4) {
            rect_text = argv[3];
        }
    }

    int rect_requested = rect_text != NULL;
    int x = 0, y = 0, w = 0, h = 0;
    if (rect_requested &&
        (!parse_rect(rect_text, &x, &y, &w, &h) ||
         x < 0 || y < 0 || w <= 0 || h <= 0)) {
        fprintf(stderr,
                "png_rgb_compare: bad rect %s; expected non-negative x,y and positive w,h\n",
                rect_text);
        return 2;
    }

    decoded_png_t left;
    decoded_png_t right;
    if (!decode_png(left_path, &left)) return 2;
    if (!decode_png(right_path, &right)) {
        decoded_png_free(&left);
        return 2;
    }
    if (left.width != right.width || left.height != right.height) {
        fprintf(stderr,
                "png_rgb_compare: dimension mismatch: %s=%dx%d %s=%dx%d\n",
                left_path, left.width, left.height,
                right_path, right.width, right.height);
        decoded_png_free(&left);
        decoded_png_free(&right);
        return 1;
    }
    if (!rect_requested) {
        x = 0;
        y = 0;
        w = left.width;
        h = left.height;
    }
    if (x > left.width || y > left.height ||
        w > left.width - x || h > left.height - y) {
        fprintf(stderr,
                "png_rgb_compare: rect %d,%d,%d,%d exceeds image %dx%d\n",
                x, y, w, h, left.width, left.height);
        decoded_png_free(&left);
        decoded_png_free(&right);
        return 2;
    }

    long compared = 0;
    long mismatched = 0;
    int first_x = -1;
    int first_y = -1;
    unsigned char first_left_r = 0, first_left_g = 0, first_left_b = 0;
    unsigned char first_right_r = 0, first_right_g = 0, first_right_b = 0;
    for (int py = 0; py < left.height; ++py) {
        const unsigned char *left_row =
            left.pixels + (size_t) py * left.row_bytes;
        const unsigned char *right_row =
            right.pixels + (size_t) py * right.row_bytes;
        for (int px = 0; px < left.width; ++px) {
            int inside = px >= x && px < x + w && py >= y && py < y + h;
            if (outside_requested && inside) continue;
            if (!outside_requested && !inside) continue;
            const unsigned char *lp =
                left_row + (size_t) px * (size_t) left.channels;
            const unsigned char *rp =
                right_row + (size_t) px * (size_t) right.channels;
            compared += 1;
            if (lp[0] == rp[0] && lp[1] == rp[1] && lp[2] == rp[2]) continue;
            mismatched += 1;
            if (first_x < 0) {
                first_x = px;
                first_y = py;
                first_left_r = lp[0];
                first_left_g = lp[1];
                first_left_b = lp[2];
                first_right_r = rp[0];
                first_right_g = rp[1];
                first_right_b = rp[2];
            }
        }
    }

    if (outside_requested) {
        printf("dimensions=%dx%d excluded=%d,%d,%d,%d compared=%ld mismatched=%ld\n",
               left.width, left.height, x, y, w, h, compared, mismatched);
    } else {
        printf("dimensions=%dx%d rect=%d,%d,%d,%d compared=%ld mismatched=%ld\n",
               left.width, left.height, x, y, w, h, compared, mismatched);
    }
    decoded_png_free(&left);
    decoded_png_free(&right);
    if (mismatched != 0) {
        fprintf(stderr,
                "png_rgb_compare: %ld of %ld RGB pixels differ; first at "
                "x=%d y=%d left=#%02x%02x%02x right=#%02x%02x%02x\n",
                mismatched, compared, first_x, first_y,
                first_left_r, first_left_g, first_left_b,
                first_right_r, first_right_g, first_right_b);
        return 1;
    }
    return 0;
}
