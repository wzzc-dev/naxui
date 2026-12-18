// Platform hooks used by clipboard.c. Every linked backend must implement
// both functions in the same commit.

#ifndef NAXUI_CLIPBOARD_BACKEND_H
#define NAXUI_CLIPBOARD_BACKEND_H

#include "clipboard.h"

#ifdef __cplusplus
extern "C" {
#endif

// Publishes the requested formats to the platform pasteboard. Absent formats
// are passed as NULL with a zero length. Inputs are valid UTF-8 and within the
// public bounds. The backend must copy them before returning.
int nu_clipboard_backend_publish(const char *text, int text_len,
                                 const char *html, int html_len);

// Reads the platform pasteboard into caller-owned buffers. A buffer has room
// for cap bytes including its trailing NUL. On success, *text_len and
// *html_len are set to the copied byte counts (zero means absent) and the
// buffers are NUL terminated. A backend that cannot represent a format must
// leave its length at zero rather than inventing content. Oversized or
// untranslatable OS values fail closed with a negative NU_CLIPBOARD_ERR_*
// status.
int nu_clipboard_backend_read(char *text, int text_cap, int *text_len,
                              char *html, int html_cap, int *html_len);

#ifdef __cplusplus
}
#endif

#endif
