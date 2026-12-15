// Deterministic platform-hook latch regression test.
//
// nu_image_wakeup_install() must not mark the hook installed when worker
// registration fails, and a later production retry must register again.

#include "image.h"
#include "platform.h"

#include <stdio.h>

static int g_install_calls;
static int g_install_result;

int naxui_image_async_set_wakeup(naxui_image_async_wakeup_fn fn, void *user) {
    (void) fn;
    (void) user;
    g_install_calls += 1;
    return g_install_result;
}

int main(void) {
    int failures = 0;

    g_install_result = 0;
    nu_image_wakeup_install();
    if (g_install_calls != 1) {
        fprintf(stderr, "FAIL first install was not attempted\n");
        failures += 1;
    }
    nu_image_wakeup_install();
    if (g_install_calls != 2) {
        fprintf(stderr, "FAIL failed install was latched\n");
        failures += 1;
    }

    g_install_result = 1;
    nu_image_wakeup_install();
    if (g_install_calls != 3) {
        fprintf(stderr, "FAIL successful retry did not register\n");
        failures += 1;
    }
    nu_image_wakeup_install();
    if (g_install_calls != 3) {
        fprintf(stderr, "FAIL successful install was not latched\n");
        failures += 1;
    }

    if (failures != 0) return 1;
    printf("platform-hook: all checks passed\n");
    return 0;
}
