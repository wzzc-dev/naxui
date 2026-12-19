// Rich clipboard ABI shared by native builds.

#ifndef NAXUI_CLIPBOARD_H
#define NAXUI_CLIPBOARD_H

#ifdef __cplusplus
extern "C" {
#endif

// Bump when an existing declaration changes meaning or is removed. Adding a
// new function or a new format bit is compatible with the current version.
#define NU_CLIPBOARD_ABI_VERSION 1

// Input and snapshot bounds, in UTF-8 bytes. A text value must be NUL
// terminated and contain no embedded U+0000. HTML is also bounded by these
// checks before it reaches a platform pasteboard.
#define NU_CLIPBOARD_TEXT_MAX 1048576
#define NU_CLIPBOARD_HTML_MAX 2097152

// Format bits returned by nu_clipboard_formats(). Text and HTML are the phase
// 1 formats. Files and PNG bits are reserved for phase 2 and must not be
// reported until a backend can round-trip them.
#define NU_CLIPBOARD_FORMAT_TEXT 0x01
#define NU_CLIPBOARD_FORMAT_HTML 0x02
#define NU_CLIPBOARD_FORMAT_FILES 0x04
#define NU_CLIPBOARD_FORMAT_PNG 0x08

// Status codes. Functions that return a format mask or a byte count return a
// negative status on failure. A zero byte count means the format is absent.
#define NU_CLIPBOARD_OK 0
#define NU_CLIPBOARD_ERR_INVALID -1
#define NU_CLIPBOARD_ERR_STATE -2
#define NU_CLIPBOARD_ERR_TOO_LARGE -3
#define NU_CLIPBOARD_ERR_UNSUPPORTED -4
#define NU_CLIPBOARD_ERR_OS -5
#define NU_CLIPBOARD_ERR_EMPTY -6
#define NU_CLIPBOARD_ERR_NOMEM -7
#define NU_CLIPBOARD_ERR_BUFFER -8

int nu_clipboard_version(void);

// Writes use one process-wide transaction. begin() fails with ERR_STATE while
// another transaction is pending. add_text()/add_html() may each be called
// once per transaction; an empty, invalid, oversized, or duplicate format is
// rejected. commit() publishes both formats and, on success, clears the
// pending transaction. On failure the pending values remain available so the
// caller can abort or retry. An HTML-only commit derives a deterministic
// plain-text fallback. When both are supplied, their decoded text must match
// ignoring ASCII whitespace.
int nu_clipboard_begin(void);
int nu_clipboard_commit(void);
void nu_clipboard_abort(void);
int nu_clipboard_add_text(const char *utf8);
int nu_clipboard_add_html(const char *html);

// formats() opens (or replaces) one bounded read snapshot and returns its
// format mask, or a negative status. The snapshot can coexist with a pending
// write. text_size()/html_size() and read_text()/read_html() use that
// snapshot; sizes before formats() fail with ERR_STATE. Returned pointers are
// owned by the clipboard module and are valid until the next formats() or
// release() call. Do not retain them across those calls.
int nu_clipboard_formats(void);
int nu_clipboard_text_size(void);
int nu_clipboard_html_size(void);
const char *nu_clipboard_read_text(void);
const char *nu_clipboard_read_html(void);

// Frees the read snapshot and aborts any pending write transaction. Safe to
// call at any time.
int nu_clipboard_release(void);

#ifdef __cplusplus
}
#endif

#endif
