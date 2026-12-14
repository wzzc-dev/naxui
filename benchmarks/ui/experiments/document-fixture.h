#ifndef NAXUI_BENCH_DOCUMENT_FIXTURE_H
#define NAXUI_BENCH_DOCUMENT_FIXTURE_H

#include <stdint.h>
#include <string.h>

enum { document_paragraphs = 40, document_fixture_bytes = 700 };

// Matches the Nax and MyGo document workload.
static void document_fixture(char *out, uint32_t seed) {
    static const char *const words[] = {
        "window", "button", "layout", "render", "scroll", "update", "shadow", "cursor",
        "memory", "thread", "signal", "bitmap", "stroke", "column", "editor", "kernel",
        "packet", "vector", "syntax", "buffer", "format", "cipher", "socket", "module",
        "branch", "commit", "server", "client", "screen", "pointer", "display", "palette",
    };
    int length = 0;
    for (int i = 0; i < 70; i++) {
        seed = seed * 1103515245u + 12345u;
        const char *word = words[(seed >> 16) % 32];
        if (i != 0) out[length++] = ' ';
        size_t bytes = strlen(word);
        memcpy(out + length, word, bytes);
        length += (int)bytes;
    }
    out[length] = '\0';
}

#endif
