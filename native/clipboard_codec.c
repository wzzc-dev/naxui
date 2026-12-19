#include "clipboard_codec.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ascii_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' ||
           c == '\f' || c == '\v';
}

int nu_clipboard_codec_utf8_valid(const char *s, int len) {
    int at = 0;
    if (!s || len < 0) return 0;
    while (at < len) {
        unsigned char first = (unsigned char) s[at];
        int width;
        unsigned int codepoint;
        int i;
        if (first == 0) return 0;
        if (first < 0x80) {
            at += 1;
            continue;
        }
        if (first >= 0xc2 && first <= 0xdf) {
            width = 2;
            codepoint = (unsigned int) (first & 0x1f);
        } else if (first >= 0xe0 && first <= 0xef) {
            width = 3;
            codepoint = (unsigned int) (first & 0x0f);
        } else if (first >= 0xf0 && first <= 0xf4) {
            width = 4;
            codepoint = (unsigned int) (first & 0x07);
        } else {
            return 0;
        }
        if (at > len - width) return 0;
        for (i = 1; i < width; i++) {
            unsigned char next = (unsigned char) s[at + i];
            if ((next & 0xc0) != 0x80) return 0;
            codepoint = (codepoint << 6) | (unsigned int) (next & 0x3f);
        }
        if ((width == 2 && codepoint < 0x80) ||
            (width == 3 && codepoint < 0x800) ||
            (width == 4 && codepoint < 0x10000)) {
            return 0;
        }
        if (codepoint >= 0xd800 && codepoint <= 0xdfff) return 0;
        if (codepoint > 0x10ffff) return 0;
        at += width;
    }
    return 1;
}

int nu_clipboard_codec_bounded_len(const char *s, int max, int *len) {
    int i;
    if (!s || !len || max < 0) return NU_CLIPBOARD_ERR_INVALID;
    for (i = 0; i <= max; i++) {
        if (s[i] == 0) {
            *len = i;
            return NU_CLIPBOARD_OK;
        }
    }
    *len = max;
    return NU_CLIPBOARD_ERR_TOO_LARGE;
}

typedef struct {
    char *out;
    int cap;
    int len;
    int last;
    int pending_space;
} text_sink_t;

static void sink_byte(text_sink_t *sink, unsigned char byte) {
    if (sink->out && sink->cap > 0 && sink->len < sink->cap - 1) {
        sink->out[sink->len] = (char) byte;
    }
    sink->len += 1;
    sink->last = (int) byte;
}

static void sink_space(text_sink_t *sink) {
    if (sink->len > 0) sink->pending_space = 1;
}

static void sink_newline(text_sink_t *sink) {
    sink->pending_space = 0;
    if (sink->len > 0 && sink->last != '\n') sink_byte(sink, '\n');
}

static void sink_utf8(text_sink_t *sink, unsigned int codepoint) {
    if (codepoint == '\n' || codepoint == '\r') {
        sink_newline(sink);
        return;
    }
    if (codepoint == 0 || codepoint == '\t' || codepoint == 0x0b ||
        codepoint == 0x0c || codepoint == 0x20 || codepoint == 0xa0) {
        sink_space(sink);
        return;
    }
    if (codepoint < 0x20 || (codepoint >= 0x7f && codepoint < 0xa0)) return;
    if (sink->pending_space) {
        sink_byte(sink, ' ');
        sink->pending_space = 0;
    }
    if (codepoint < 0x80) {
        sink_byte(sink, (unsigned char) codepoint);
    } else if (codepoint < 0x800) {
        sink_byte(sink, (unsigned char) (0xc0 | (codepoint >> 6)));
        sink_byte(sink, (unsigned char) (0x80 | (codepoint & 0x3f)));
    } else if (codepoint < 0x10000) {
        sink_byte(sink, (unsigned char) (0xe0 | (codepoint >> 12)));
        sink_byte(sink, (unsigned char) (0x80 | ((codepoint >> 6) & 0x3f)));
        sink_byte(sink, (unsigned char) (0x80 | (codepoint & 0x3f)));
    } else {
        sink_byte(sink, (unsigned char) (0xf0 | (codepoint >> 18)));
        sink_byte(sink, (unsigned char) (0x80 | ((codepoint >> 12) & 0x3f)));
        sink_byte(sink, (unsigned char) (0x80 | ((codepoint >> 6) & 0x3f)));
        sink_byte(sink, (unsigned char) (0x80 | (codepoint & 0x3f)));
    }
}

static void sink_text_byte(text_sink_t *sink, unsigned char byte) {
    if (ascii_space(byte)) {
        sink_space(sink);
        return;
    }
    if (sink->pending_space) {
        sink_byte(sink, ' ');
        sink->pending_space = 0;
    }
    sink_byte(sink, byte);
}

static int ascii_equal_ci(const char *a, int alen, const char *b) {
    int i;
    for (i = 0; i < alen && b[i]; i++) {
        char x = a[i];
        char y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char) (x + ('a' - 'A'));
        if (y >= 'A' && y <= 'Z') y = (char) (y + ('a' - 'A'));
        if (x != y) return 0;
    }
    return i == alen && b[i] == 0;
}

static int tag_is_block(const char *name, int len) {
    static const char *const blocks[] = {
        "address", "article", "aside", "blockquote", "br", "dd", "div",
        "dl", "dt", "footer", "h1", "h2", "h3", "h4", "h5", "h6",
        "header", "hr", "li", "main", "nav", "ol", "p", "pre", "section",
        "table", "td", "th", "tr", "ul"
    };
    int i;
    for (i = 0; i < (int) (sizeof(blocks) / sizeof(blocks[0])); i++) {
        if (ascii_equal_ci(name, len, blocks[i])) return 1;
    }
    return 0;
}

static int tag_is_skipped_content(const char *name, int len) {
    return ascii_equal_ci(name, len, "script") ||
           ascii_equal_ci(name, len, "style");
}

static const char *find_bytes(const char *data, int len, int from,
                              const char *needle, int needle_len) {
    int i;
    if (!data || needle_len <= 0 || from < 0) return NULL;
    for (i = from; i <= len - needle_len; i++) {
        if (memcmp(data + i, needle, (size_t) needle_len) == 0) {
            return data + i;
        }
    }
    return NULL;
}

static int tag_end(const char *html, int len, int start) {
    int quote = 0;
    int at;
    for (at = start; at < len; at++) {
        char c = html[at];
        if (quote) {
            if (c == quote) quote = 0;
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '>') {
            return at;
        }
    }
    return -1;
}

static int named_entity(const char *name, int len, unsigned int *codepoint) {
    struct entity_t {
        const char *name;
        unsigned int value;
    };
    static const struct entity_t entities[] = {
        {"amp", 0x26}, {"apos", 0x27}, {"gt", 0x3e}, {"lt", 0x3c},
        {"nbsp", 0x20}, {"quot", 0x22}, {"copy", 0xa9}, {"reg", 0xae},
        {"ndash", 0x2013}, {"mdash", 0x2014}, {"hellip", 0x2026}
    };
    int i;
    for (i = 0; i < (int) (sizeof(entities) / sizeof(entities[0])); i++) {
        if (ascii_equal_ci(name, len, entities[i].name)) {
            *codepoint = entities[i].value;
            return 1;
        }
    }
    return 0;
}

static int decode_entity(const char *html, int len, int at, int *consumed,
                         unsigned int *codepoint) {
    int end = at + 1;
    int i;
    while (end < len && end - at <= 32 && html[end] != ';') end++;
    if (end >= len || html[end] != ';') return 0;
    if (end - at <= 2) return 0;
    if (html[at + 1] == '#') {
        unsigned int value = 0;
        int digits = 0;
        int base = 10;
        i = at + 2;
        if (i < end && (html[i] == 'x' || html[i] == 'X')) {
            base = 16;
            i++;
        }
        for (; i < end; i++) {
            int digit;
            char c = html[i];
            if (c >= '0' && c <= '9') {
                digit = c - '0';
            } else if (base == 16 && c >= 'a' && c <= 'f') {
                digit = c - 'a' + 10;
            } else if (base == 16 && c >= 'A' && c <= 'F') {
                digit = c - 'A' + 10;
            } else {
                return 0;
            }
            if (digits >= 8) return 0;
            value = value * (unsigned int) base + (unsigned int) digit;
            digits++;
        }
        if (digits == 0) return 0;
        if (value == 0 || value > 0x10ffff ||
            (value >= 0xd800 && value <= 0xdfff)) {
            value = 0xfffd;
        }
        *codepoint = value;
        *consumed = end - at + 1;
        return 1;
    }
    if (!named_entity(html + at + 1, end - at - 1, codepoint)) return 0;
    *consumed = end - at + 1;
    return 1;
}

int nu_clipboard_codec_html_to_text(const char *html, int len,
                                    char *out, int cap, int *out_len) {
    text_sink_t sink;
    int at = 0;
    if (!html || len < 0 || !out_len || cap < 0) {
        return NU_CLIPBOARD_ERR_INVALID;
    }
    sink.out = out;
    sink.cap = cap;
    sink.len = 0;
    sink.last = 0;
    sink.pending_space = 0;
    while (at < len) {
        char c = html[at];
        if (c == '<') {
            if (at + 3 < len && html[at + 1] == '!' &&
                html[at + 2] == '-' && html[at + 3] == '-') {
                const char *end = find_bytes(html, len, at + 4, "-->", 3);
                at = end ? (int) (end - html) + 3 : len;
                continue;
            }
            if (at + 1 < len && (html[at + 1] == '!' || html[at + 1] == '?')) {
                int end = tag_end(html, len, at + 2);
                at = end < 0 ? len : end + 1;
                continue;
            }
            int end = tag_end(html, len, at + 1);
            int name_at = at + 1;
            int closing = 0;
            int name_end;
            if (end < 0) {
                sink_text_byte(&sink, (unsigned char) c);
                at++;
                continue;
            }
            while (name_at < end && ascii_space((unsigned char) html[name_at])) {
                name_at++;
            }
            if (name_at < end && html[name_at] == '/') {
                closing = 1;
                name_at++;
                while (name_at < end &&
                       ascii_space((unsigned char) html[name_at])) {
                    name_at++;
                }
            }
            name_end = name_at;
            while (name_end < end) {
                char n = html[name_end];
                if (!((n >= 'a' && n <= 'z') || (n >= 'A' && n <= 'Z') ||
                      (n >= '0' && n <= '9'))) {
                    break;
                }
                name_end++;
            }
            if (name_end > name_at) {
                if (tag_is_block(html + name_at, name_end - name_at)) {
                    sink_newline(&sink);
                } else if (!closing &&
                           tag_is_skipped_content(html + name_at,
                                                  name_end - name_at)) {
                    const char *close = NULL;
                    if (ascii_equal_ci(html + name_at, name_end - name_at,
                                       "script")) {
                        close = find_bytes(html, len, end + 1, "</script", 8);
                    } else {
                        close = find_bytes(html, len, end + 1, "</style", 7);
                    }
                    at = close ? (int) (close - html) : len;
                    continue;
                }
            }
            at = end + 1;
            continue;
        }
        if (c == '&') {
            int consumed = 0;
            unsigned int codepoint = 0;
            if (decode_entity(html, len, at, &consumed, &codepoint)) {
                sink_utf8(&sink, codepoint);
                at += consumed;
                continue;
            }
        }
        sink_text_byte(&sink, (unsigned char) c);
        at++;
    }
    if (sink.len > 0 && sink.last == '\n') sink.len--;
    *out_len = sink.len;
    if (out && cap > 0) out[sink.len < cap ? sink.len : cap - 1] = 0;
    if (out && sink.len >= cap) return NU_CLIPBOARD_ERR_BUFFER;
    return NU_CLIPBOARD_OK;
}

static int next_non_space(const char *s, int len, int at) {
    while (at < len && ascii_space((unsigned char) s[at])) at++;
    return at;
}

int nu_clipboard_codec_text_equivalent(const char *html, int html_len,
                                       const char *text, int text_len) {
    char *derived;
    int derived_len = 0;
    int i;
    int j;
    int equal = 1;
    int status;
    if (!html || !text || html_len < 0 || text_len < 0) return 0;
    derived = (char *) malloc((size_t) html_len + 1U);
    if (!derived) return 0;
    status = nu_clipboard_codec_html_to_text(html, html_len, derived,
                                             html_len + 1, &derived_len);
    if (status != NU_CLIPBOARD_OK) {
        free(derived);
        return 0;
    }
    i = 0;
    j = 0;
    while (1) {
        i = next_non_space(derived, derived_len, i);
        j = next_non_space(text, text_len, j);
        if (i >= derived_len || j >= text_len) {
            equal = i >= derived_len && j >= text_len;
            break;
        }
        if (derived[i] != text[j]) {
            equal = 0;
            break;
        }
        i++;
        j++;
    }
    free(derived);
    return equal;
}

static int cf_html_offset(const char *data, int len, const char *key,
                          int *value) {
    int search = len < 4096 ? len : 4096;
    int key_len = (int) strlen(key);
    int at;
    for (at = 0; at <= search - key_len; at++) {
        int cursor;
        int digits = 0;
        int parsed = 0;
        if (memcmp(data + at, key, (size_t) key_len) != 0) continue;
        cursor = at + key_len;
        if (cursor >= search || data[cursor] != ':') continue;
        cursor++;
        while (cursor < search &&
               (data[cursor] == ' ' || data[cursor] == '\t')) {
            cursor++;
        }
        while (cursor < search && data[cursor] >= '0' && data[cursor] <= '9') {
            int digit = data[cursor] - '0';
            if (digits >= 10) return 0;
            if (parsed > (INT_MAX - digit) / 10) return 0;
            parsed = parsed * 10 + digit;
            digits++;
            cursor++;
        }
        if (digits == 0) return 0;
        *value = parsed;
        return 1;
    }
    return 0;
}

int nu_clipboard_codec_cf_html_encode(const char *html, int len,
                                      char *out, int cap, int *out_len) {
    static const char *const prefix = "<html>\r\n<body>\r\n<!--StartFragment-->";
    static const char *const suffix = "<!--EndFragment-->\r\n</body>\r\n</html>";
    char header[128];
    int header_len;
    int start_html = 0;
    int start_fragment;
    int end_fragment;
    int end_html;
    int total;
    if (!html || len < 0 || !out_len) return NU_CLIPBOARD_ERR_INVALID;
    header_len = snprintf(header, sizeof(header),
                          "Version:0.9\r\n"
                          "StartHTML:%010d\r\n"
                          "EndHTML:%010d\r\n"
                          "StartFragment:%010d\r\n"
                          "EndFragment:%010d\r\n",
                          start_html, start_html, start_html, start_html);
    if (header_len < 0 || header_len >= (int) sizeof(header)) {
        return NU_CLIPBOARD_ERR_INVALID;
    }
    start_html = header_len;
    start_fragment = start_html + (int) strlen(prefix);
    end_fragment = start_fragment + len;
    end_html = end_fragment + (int) strlen(suffix);
    header_len = snprintf(header, sizeof(header),
                          "Version:0.9\r\n"
                          "StartHTML:%010d\r\n"
                          "EndHTML:%010d\r\n"
                          "StartFragment:%010d\r\n"
                          "EndFragment:%010d\r\n",
                          start_html, end_html, start_fragment, end_fragment);
    if (header_len != start_html) return NU_CLIPBOARD_ERR_INVALID;
    total = header_len + (int) strlen(prefix) + len + (int) strlen(suffix);
    *out_len = total;
    if (!out) return NU_CLIPBOARD_OK;
    if (cap < total + 1) return NU_CLIPBOARD_ERR_BUFFER;
    memcpy(out, header, (size_t) header_len);
    memcpy(out + header_len, prefix, strlen(prefix));
    memcpy(out + header_len + strlen(prefix), html, (size_t) len);
    memcpy(out + header_len + strlen(prefix) + len, suffix, strlen(suffix));
    out[total] = 0;
    return NU_CLIPBOARD_OK;
}

int nu_clipboard_codec_cf_html_decode(const char *data, int len,
                                      char *out, int cap, int *out_len) {
    static const char *const open_marker = "<!--StartFragment-->";
    static const char *const close_marker = "<!--EndFragment-->";
    int start_fragment = -1;
    int end_fragment = -1;
    int from = 0;
    int to;
    int required;
    if (!data || len <= 0 || !out_len || cap < 0) {
        return NU_CLIPBOARD_ERR_INVALID;
    }
    if (cf_html_offset(data, len, "StartFragment", &start_fragment) &&
        cf_html_offset(data, len, "EndFragment", &end_fragment) &&
        start_fragment >= 0 && end_fragment >= start_fragment &&
        end_fragment <= len) {
        from = start_fragment;
        to = end_fragment;
    } else {
        const char *open = find_bytes(data, len, 0, open_marker,
                                      (int) strlen(open_marker));
        const char *close;
        if (!open) return NU_CLIPBOARD_ERR_INVALID;
        close = find_bytes(data, len,
                           (int) (open - data) + (int) strlen(open_marker),
                           close_marker, (int) strlen(close_marker));
        if (!close) return NU_CLIPBOARD_ERR_INVALID;
        from = (int) (open - data) + (int) strlen(open_marker);
        to = (int) (close - data);
    }
    if (to < from) return NU_CLIPBOARD_ERR_INVALID;
    required = to - from;
    *out_len = required;
    if (!out) return NU_CLIPBOARD_OK;
    if (cap < required + 1) return NU_CLIPBOARD_ERR_BUFFER;
    memcpy(out, data + from, (size_t) required);
    out[required] = 0;
    return NU_CLIPBOARD_OK;
}
