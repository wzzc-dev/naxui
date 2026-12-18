#include <stdio.h>

#include "../../native/win32_dpi.h"

static int g_failures;

static void expect_int(const char *name, int got, int want) {
    if (got != want) {
        fprintf(stderr, "FAIL %s: got %d want %d\n", name, got, want);
        g_failures++;
    }
}

int main(void) {
    int x;
    int y;
    int w;
    int h;

    expect_int("div positive", naxui_dpi_div_round(3, 1, 2), 2);
    expect_int("div negative", naxui_dpi_div_round(-3, 1, 2), -2);
    expect_int("div zero denominator", naxui_dpi_div_round(3, 1, 0), 0);

    expect_int("scale 96", naxui_dpi_scale_milli(96), 1000);
    expect_int("scale 120", naxui_dpi_scale_milli(120), 1250);
    expect_int("scale 144", naxui_dpi_scale_milli(144), 1500);
    expect_int("scale 168", naxui_dpi_scale_milli(168), 1750);
    expect_int("scale 192", naxui_dpi_scale_milli(192), 2000);
    expect_int("scale missing dpi", naxui_dpi_scale_milli(0), 1000);
    expect_int("scale negative dpi", naxui_dpi_scale_milli(-120), 1000);

    expect_int("physical 240 at 144", naxui_dpi_physical_to_logical(240, 144),
               160);
    expect_int("logical 160 at 144", naxui_dpi_logical_to_physical(160, 144),
               240);
    expect_int("physical 1501 at 144",
               naxui_dpi_physical_to_logical(1501, 144), 1001);
    expect_int("logical 1001 at 144",
               naxui_dpi_logical_to_physical(1001, 144), 1502);
    expect_int("logical 101 at 144",
               naxui_dpi_logical_to_physical(101, 144), 152);
    expect_int("physical 151 at 144",
               naxui_dpi_physical_to_logical(151, 144), 101);
    expect_int("physical 0 at 192",
               naxui_dpi_physical_to_logical(0, 192), 0);
    expect_int("logical 0 at 192",
               naxui_dpi_logical_to_physical(0, 192), 0);
    expect_int("negative logical at 144",
               naxui_dpi_logical_to_physical(-101, 144), -152);
    expect_int("negative physical at 144",
               naxui_dpi_physical_to_logical(-151, 144), -101);
    expect_int("missing dpi physical",
               naxui_dpi_physical_to_logical(120, 0), 120);
    expect_int("missing dpi logical",
               naxui_dpi_logical_to_physical(120, 0), 120);
    expect_int("damage left floor at 120",
               naxui_dpi_logical_to_physical_floor(2, 120), 2);
    expect_int("damage right ceil at 120",
               naxui_dpi_logical_to_physical_ceil(3, 120), 4);
    expect_int("damage left floor at 144",
               naxui_dpi_logical_to_physical_floor(1, 144), 1);
    expect_int("damage right ceil at 144",
               naxui_dpi_logical_to_physical_ceil(2, 144), 3);
    expect_int("damage negative floor at 144",
               naxui_dpi_logical_to_physical_floor(-1, 144), -2);
    expect_int("damage negative ceil at 144",
               naxui_dpi_logical_to_physical_ceil(-1, 144), -1);
    naxui_dpi_damage_rect_to_physical(2, 0, 1, 1, 120, &x, &y, &w, &h);
    expect_int("damage x at 120", x, 2);
    expect_int("damage y at 120", y, 0);
    expect_int("damage w at 120", w, 2);
    expect_int("damage h at 120", h, 2);
    naxui_dpi_damage_rect_to_physical(1, 0, 1, 1, 144, &x, &y, &w, &h);
    expect_int("damage x at 144", x, 1);
    expect_int("damage y at 144", y, 0);
    expect_int("damage w at 144", w, 2);
    expect_int("damage h at 144", h, 2);

    if (g_failures != 0) {
        fprintf(stderr, "win_dpi_smoke: %d failure(s)\n", g_failures);
        return 1;
    }
    puts("win_dpi_smoke: all DPI math checks passed");
    return 0;
}
