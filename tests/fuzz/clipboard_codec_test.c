#include "clipboard.h"
#include "clipboard_codec.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures;

#define CHECK(condition)                                                       \
    do {                                                                       \
        if (!(condition)) {                                                    \
            fprintf(stderr, "clipboard: check failed at %s:%d: %s\n",          \
                    __FILE__, __LINE__, #condition);                           \
            g_failures++;                                                      \
        }                                                                      \
    } while (0)

static void test_utf8(void) {
    static const char *const valid[] = {
        "",
        "plain ascii",
        "\xe4\xb8\xad\xe6\x96\x87",
        "\xf0\x9f\x98\x80"
    };
    static const char invalid_byte[] = {'a', 0, 'b'};
    static const char overlong2[] = {(char) 0xc0, (char) 0x80, 0};
    static const char overlong3[] = {(char) 0xe0, (char) 0x80, (char) 0x80, 0};
    static const char overlong4[] = {(char) 0xf0, (char) 0x80, (char) 0x80,
                                     (char) 0x80, 0};
    static const char surrogate[] = {(char) 0xed, (char) 0xa0, (char) 0x80, 0};
    static const char above_max[] = {(char) 0xf4, (char) 0x90, (char) 0x80,
                                     (char) 0x80, 0};
    static const char truncated[] = {(char) 0xe2, (char) 0x82, 0};
    static const char orphan[] = {(char) 0x80, 0};
    int i;
    int len = 0;
    for (i = 0; i < (int) (sizeof(valid) / sizeof(valid[0])); i++) {
        CHECK(nu_clipboard_codec_utf8_valid(valid[i],
                                            (int) strlen(valid[i])));
    }
    CHECK(nu_clipboard_codec_utf8_valid(invalid_byte, 3) == 0);
    CHECK(nu_clipboard_codec_utf8_valid(overlong2, 2) == 0);
    CHECK(nu_clipboard_codec_utf8_valid(overlong3, 3) == 0);
    CHECK(nu_clipboard_codec_utf8_valid(overlong4, 4) == 0);
    CHECK(nu_clipboard_codec_utf8_valid(surrogate, 3) == 0);
    CHECK(nu_clipboard_codec_utf8_valid(above_max, 4) == 0);
    CHECK(nu_clipboard_codec_utf8_valid(truncated, 2) == 0);
    CHECK(nu_clipboard_codec_utf8_valid(orphan, 1) == 0);
    CHECK(nu_clipboard_codec_bounded_len("abc", 3, &len) == 0 && len == 3);
    CHECK(nu_clipboard_codec_bounded_len("abcd", 3, &len) ==
          NU_CLIPBOARD_ERR_TOO_LARGE);
    CHECK(nu_clipboard_codec_bounded_len("", 0, &len) == 0 && len == 0);
}

static void expect_text(const char *html, const char *expected) {
    int required = -1;
    int length = -1;
    char *out;
    int status;
    status = nu_clipboard_codec_html_to_text(html, (int) strlen(html), NULL, 0,
                                             &required);
    CHECK(status == 0);
    CHECK(required == (int) strlen(expected));
    out = (char *) malloc((size_t) required + 1U);
    CHECK(out != NULL);
    if (!out) return;
    status = nu_clipboard_codec_html_to_text(html, (int) strlen(html), out,
                                             required + 1, &length);
    CHECK(status == 0);
    CHECK(length == required);
    CHECK(strcmp(out, expected) == 0);
    free(out);
}

static void test_html_to_text(void) {
    int required = 0;
    int length = 0;
    char small[4];
    expect_text("<p>Hello <b>world</b>&amp;!</p>", "Hello world&!");
    expect_text("<div>a</div><div>b</div>", "a\nb");
    expect_text("<br>a<br>b", "a\nb");
    expect_text("<script>bad()</script>ok", "ok");
    expect_text("<style>.x{}</style>ok", "ok");
    expect_text("one&nbsp;two &lt;three&gt;", "one two <three>");
    expect_text("&#x4e2d;&#25991;", "\xe4\xb8\xad\xe6\x96\x87");
    expect_text("&bogus;", "&bogus;");
    expect_text("a<!-- hidden -->b", "ab");
    CHECK(nu_clipboard_codec_html_to_text("<p>x</p>", 8, NULL, 0,
                                          &required) == 0);
    CHECK(required == 1);
    CHECK(nu_clipboard_codec_html_to_text("<p>x</p>", 8, small, 1,
                                          &length) ==
          NU_CLIPBOARD_ERR_BUFFER);
    CHECK(length == 1);
}

static void test_equivalence(void) {
    const char html[] = "<p>Hello <b>world</b></p>";
    CHECK(nu_clipboard_codec_text_equivalent(html, (int) strlen(html),
                                             " Hello\nworld ", 13));
    CHECK(!nu_clipboard_codec_text_equivalent(html, (int) strlen(html),
                                              "Hello", 5));
    CHECK(nu_clipboard_codec_text_equivalent("<b></b>", 7, "", 0));
    CHECK(nu_clipboard_codec_text_equivalent("<p>a b</p>", 10, "ab", 2));
    CHECK(!nu_clipboard_codec_text_equivalent("<p>a b</p>", 10, "ax", 2));
}

static long cf_header_value(const char *value, const char *key) {
    const char *at = strstr(value, key);
    if (!at) return -1;
    at += strlen(key);
    if (*at != ':') return -1;
    return strtol(at + 1, NULL, 10);
}

static void test_cf_html(void) {
    const char *html = "<b>rich</b> &amp; text";
    int html_len = (int) strlen(html);
    int required = 0;
    int decoded_len = 0;
    int status;
    char *encoded;
    char *decoded;
    status = nu_clipboard_codec_cf_html_encode(html, html_len, NULL, 0,
                                               &required);
    CHECK(status == 0);
    CHECK(required > html_len);
    encoded = (char *) malloc((size_t) required + 1U);
    CHECK(encoded != NULL);
    if (!encoded) return;
    status = nu_clipboard_codec_cf_html_encode(html, html_len, encoded,
                                               required + 1, &decoded_len);
    CHECK(status == 0);
    if (status != 0) {
        free(encoded);
        return;
    }
    CHECK(decoded_len == required);
    CHECK((long) required == cf_header_value(encoded, "EndHTML"));
    {
        static const char prefix[] =
            "<html>\r\n<body>\r\n<!--StartFragment-->";
        long start_html = cf_header_value(encoded, "StartHTML");
        CHECK(start_html > 0);
        CHECK(start_html + (long) sizeof(prefix) - 1 <= (long) required);
        CHECK(strncmp(encoded + start_html, prefix, sizeof(prefix) - 1) == 0);
    }
    CHECK(cf_header_value(encoded, "StartFragment") >
          cf_header_value(encoded, "StartHTML"));
    CHECK(cf_header_value(encoded, "EndFragment") -
          cf_header_value(encoded, "StartFragment") == html_len);
    status = nu_clipboard_codec_cf_html_decode(encoded, required, NULL, 0,
                                               &decoded_len);
    CHECK(status == 0);
    CHECK(decoded_len == html_len);
    decoded = (char *) malloc((size_t) decoded_len + 1U);
    CHECK(decoded != NULL);
    if (!decoded) {
        free(encoded);
        return;
    }
    status = nu_clipboard_codec_cf_html_decode(encoded, required, decoded,
                                               decoded_len + 1, &decoded_len);
    CHECK(status == 0);
    CHECK(decoded_len == html_len);
    CHECK(strcmp(decoded, html) == 0);
    decoded[0] = 0;
    status = nu_clipboard_codec_cf_html_decode(encoded, required, decoded, 3,
                                               &decoded_len);
    CHECK(status == NU_CLIPBOARD_ERR_BUFFER);
    CHECK(decoded_len == html_len);
    status = nu_clipboard_codec_cf_html_decode("no markers", 10, decoded,
                                               decoded_len + 1, &decoded_len);
    CHECK(status == NU_CLIPBOARD_ERR_INVALID);
    {
        const char bare[] =
            "<html><!--StartFragment--><b>x</b><!--EndFragment--></html>";
        status = nu_clipboard_codec_cf_html_decode(bare, (int) strlen(bare),
                                                   decoded,
                                                   (int) sizeof("<b>x</b>"),
                                                   &decoded_len);
        CHECK(status == 0);
        CHECK(decoded_len == 8);
        CHECK(strcmp(decoded, "<b>x</b>") == 0);
    }
    free(decoded);
    free(encoded);
}

static void test_transactions(void) {
    int formats;
    const char *value;
    char *oversized;
    CHECK(nu_clipboard_version() == NU_CLIPBOARD_ABI_VERSION);
    CHECK(nu_clipboard_text_size() == NU_CLIPBOARD_ERR_STATE);
    CHECK(nu_clipboard_add_text("without begin") == NU_CLIPBOARD_ERR_STATE);
    CHECK(nu_clipboard_begin() == 0);
    CHECK(nu_clipboard_begin() == NU_CLIPBOARD_ERR_STATE);
    CHECK(nu_clipboard_add_text("") == NU_CLIPBOARD_ERR_INVALID);
    CHECK(nu_clipboard_add_text("hello") == 0);
    CHECK(nu_clipboard_add_text("again") == NU_CLIPBOARD_ERR_STATE);
    CHECK(nu_clipboard_commit() == 0);
    formats = nu_clipboard_formats();
    CHECK(formats == NU_CLIPBOARD_FORMAT_TEXT);
    CHECK(nu_clipboard_text_size() == 5);
    CHECK(nu_clipboard_html_size() == 0);
    value = nu_clipboard_read_text();
    CHECK(value != NULL && strcmp(value, "hello") == 0);
    CHECK(nu_clipboard_read_html() == NULL);
    CHECK(nu_clipboard_release() == 0);
    CHECK(nu_clipboard_text_size() == NU_CLIPBOARD_ERR_STATE);
    CHECK(nu_clipboard_begin() == 0);
    CHECK(nu_clipboard_add_html("<p>rich <b>text</b></p>") == 0);
    CHECK(nu_clipboard_commit() == 0);
    formats = nu_clipboard_formats();
    CHECK(formats == (NU_CLIPBOARD_FORMAT_TEXT | NU_CLIPBOARD_FORMAT_HTML));
    value = nu_clipboard_read_text();
    CHECK(value != NULL && strcmp(value, "rich text") == 0);
    value = nu_clipboard_read_html();
    CHECK(value != NULL && strcmp(value, "<p>rich <b>text</b></p>") == 0);
    CHECK(nu_clipboard_release() == 0);
    CHECK(nu_clipboard_begin() == 0);
    CHECK(nu_clipboard_add_text("bad fallback") == 0);
    CHECK(nu_clipboard_add_html("<p>different</p>") == 0);
    CHECK(nu_clipboard_commit() == NU_CLIPBOARD_ERR_INVALID);
    CHECK(nu_clipboard_begin() == NU_CLIPBOARD_ERR_STATE);
    nu_clipboard_abort();
    CHECK(nu_clipboard_commit() == NU_CLIPBOARD_ERR_STATE);
    oversized = (char *) malloc((size_t) NU_CLIPBOARD_TEXT_MAX + 2U);
    CHECK(oversized != NULL);
    if (oversized) {
        memset(oversized, 'x', (size_t) NU_CLIPBOARD_TEXT_MAX + 1U);
        oversized[NU_CLIPBOARD_TEXT_MAX + 1U] = 0;
        CHECK(nu_clipboard_add_text(oversized) ==
              NU_CLIPBOARD_ERR_TOO_LARGE);
        free(oversized);
    }
    CHECK(nu_clipboard_begin() == 0);
    CHECK(nu_clipboard_add_text("discarded") == 0);
    CHECK(nu_clipboard_release() == 0);
    CHECK(nu_clipboard_commit() == NU_CLIPBOARD_ERR_STATE);
}

int main(void) {
    test_utf8();
    test_html_to_text();
    test_equivalence();
    test_cf_html();
    test_transactions();
    if (g_failures != 0) {
        fprintf(stderr, "clipboard tests failed: %d checks\n", g_failures);
        return 1;
    }
    printf("clipboard codec/transaction tests passed\n");
    return 0;
}
