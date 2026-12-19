// Shared clipboard validation and conversion helpers.

#ifndef NAXUI_CLIPBOARD_CODEC_H
#define NAXUI_CLIPBOARD_CODEC_H

#include "clipboard.h"

#ifdef __cplusplus
extern "C" {
#endif

// Strict UTF-8: rejects overlong forms, surrogates, values above U+10FFFF,
// truncated sequences, bad continuations, and embedded U+0000.
int nu_clipboard_codec_utf8_valid(const char *s, int len);

// Returns the NUL-terminated byte length, failing with ERR_TOO_LARGE when no
// terminator appears at or before max bytes.
int nu_clipboard_codec_bounded_len(const char *s, int max, int *len);

// Converts an HTML fragment to deterministic plain text. Out may be NULL to
// query the required length. cap includes the trailing NUL. The function
// returns ERR_BUFFER when out is non-NULL and cap is too small; *out_len is
// still set to the required byte count.
int nu_clipboard_codec_html_to_text(const char *html, int len,
                                    char *out, int cap, int *out_len);

// Compares HTML-derived text with a supplied plain-text fallback, ignoring
// ASCII whitespace.
int nu_clipboard_codec_text_equivalent(const char *html, int html_len,
                                       const char *text, int text_len);

// Encodes/decodes the Windows CF_HTML envelope. The fragment is raw UTF-8
// HTML. Out may be NULL to query the required length; out_len excludes NUL.
int nu_clipboard_codec_cf_html_encode(const char *html, int len,
                                      char *out, int cap, int *out_len);
int nu_clipboard_codec_cf_html_decode(const char *data, int len,
                                      char *out, int cap, int *out_len);

#ifdef __cplusplus
}
#endif

#endif
