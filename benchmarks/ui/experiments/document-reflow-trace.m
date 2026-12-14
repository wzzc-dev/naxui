#include <CoreText/CoreText.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static uint64_t suggest_calls, shape_calls, suggest_cpu, shape_cpu;

static bool document_measured_frame(void);

static void document_report_coretext(void) {
    printf("CORETEXT suggest_calls=%llu suggest_cpu_ns=%llu shape_calls=%llu shape_cpu_ns=%llu\n",
           (unsigned long long)suggest_calls, (unsigned long long)suggest_cpu,
           (unsigned long long)shape_calls, (unsigned long long)shape_cpu);
}

static CFIndex document_suggest(CTTypesetterRef typesetter, CFIndex start, double width) {
    if (!document_measured_frame()) return CTTypesetterSuggestClusterBreak(typesetter, start, width);
    if (!suggest_calls && !shape_calls) atexit(document_report_coretext);
    suggest_calls++;
    uint64_t start_cpu = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
    CFIndex count = CTTypesetterSuggestClusterBreak(typesetter, start, width);
    suggest_cpu += clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - start_cpu;
    return count;
}

static CTLineRef document_shape(CFAttributedStringRef text) {
    if (!document_measured_frame()) return CTLineCreateWithAttributedString(text);
    if (!suggest_calls && !shape_calls) atexit(document_report_coretext);
    shape_calls++;
    uint64_t start_cpu = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
    CTLineRef line = CTLineCreateWithAttributedString(text);
    shape_cpu += clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - start_cpu;
    return line;
}

#define CTTypesetterSuggestClusterBreak document_suggest
#define CTLineCreateWithAttributedString document_shape
#include "../naxui-frames.m"
#undef CTTypesetterSuggestClusterBreak
#undef CTLineCreateWithAttributedString

static bool document_measured_frame(void) {
    return report_cpu && g_metal_frames >= warmup_frames &&
        g_metal_frames < warmup_frames + measured_frames;
}
